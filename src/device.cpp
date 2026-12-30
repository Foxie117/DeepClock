#include "device.h"
#include "gpu_selection.h"
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <d3dkmthk.h>
#include <memory>
#include <cwchar>

// A timed-out driver can finish cancellation after CloseHandle returns.
// Keep one stable transfer buffer and never queue a second pending write.
struct Panel::Transfer {
    OVERLAPPED operation{};
    Report data{};
    HANDLE completed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    PTP_WAIT cleanup = CreateThreadpoolWait(
        [](PTP_CALLBACK_INSTANCE, void* context, PTP_WAIT, TP_WAIT_RESULT) {
            delete static_cast<Transfer*>(context);
        }, this, nullptr);
    bool cancelling = false;
    ~Transfer() {
        if (completed) CloseHandle(completed);
        if (cleanup) CloseThreadpoolWait(cleanup);
    }
    bool pending() const {
        return cancelling && WaitForSingleObject(completed, 0) != WAIT_OBJECT_0;
    }
};

Panel::Panel() = default;

Panel::~Panel() {
    close();
    if (transfer && transfer->pending()) {
        auto* late = transfer.release();
        SetThreadpoolWait(late->cleanup, late->completed, nullptr);
    }
}

void Panel::close() noexcept {
    if (ready()) CloseHandle(file);
    file = INVALID_HANDLE_VALUE;
}

static bool compatible(HANDLE file) {
    HIDD_ATTRIBUTES attributes{sizeof(HIDD_ATTRIBUTES)};
    if (!HidD_GetAttributes(file, &attributes) ||
        attributes.VendorID != 0x3633 || attributes.ProductID != 0x0012)
        return false;

    PHIDP_PREPARSED_DATA info = nullptr;
    if (!HidD_GetPreparsedData(file, &info)) return false;
    HIDP_CAPS caps{};
    const auto status = HidP_GetCaps(info, &caps);
    HidD_FreePreparsedData(info);
    return status == HIDP_STATUS_SUCCESS && caps.UsagePage == 0xff &&
           caps.Usage == 1 && caps.OutputReportByteLength == Report{}.size();
}

DWORD Panel::connect() {
    close();
    if (!transfer) transfer = std::make_unique<Transfer>();
    if (!transfer->completed || !transfer->cleanup) {
        transfer.reset();
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    if (transfer->pending()) return ERROR_TIMEOUT;
    transfer->cancelling = false;
    GUID hid{};
    HidD_GetHidGuid(&hid);
    ULONG length = 0;
    constexpr auto flags = CM_GET_DEVICE_INTERFACE_LIST_PRESENT;
    if (CM_Get_Device_Interface_List_SizeW(&length, &hid, nullptr, flags) != CR_SUCCESS ||
        length < 2) return ERROR_NOT_FOUND;
    auto paths = std::make_unique<wchar_t[]>(length);
    if (CM_Get_Device_Interface_ListW(&hid, nullptr, paths.get(), length, flags) != CR_SUCCESS)
        return ERROR_RETRY;

    DWORD result = ERROR_NOT_FOUND;
    constexpr wchar_t prefix[] = L"\\\\?\\HID#VID_3633&PID_0012";
    for (auto path = paths.get(); *path; path += wcslen(path) + 1) {
        if (_wcsnicmp(path, prefix, _countof(prefix) - 1) != 0) continue;
        HANDLE candidate = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (candidate == INVALID_HANDLE_VALUE) {
            result = GetLastError();
        } else if (compatible(candidate)) {
            file = candidate;
            return ERROR_SUCCESS;
        } else {
            CloseHandle(candidate);
            result = ERROR_BAD_DEVICE;
        }
    }
    return result;
}

DWORD Panel::send(const Report& report) noexcept {
    if (!ready()) return ERROR_DEVICE_NOT_CONNECTED;
    auto& operation = transfer->operation;
    const HANDLE completed = transfer->completed;
    transfer->data = report;
    operation = {};
    operation.hEvent = completed;
    ResetEvent(completed);
    DWORD written = 0;
    DWORD error = ERROR_SUCCESS;
    if (!WriteFile(file, transfer->data.data(), static_cast<DWORD>(report.size()), &written, &operation)) {
        error = GetLastError();
        if (error == ERROR_IO_PENDING) {
            if (WaitForSingleObject(completed, 450) != WAIT_OBJECT_0) {
                CancelIoEx(file, &operation);
                transfer->cancelling = true;
                error = ERROR_TIMEOUT;
            } else {
                error = GetOverlappedResult(file, &operation, &written, FALSE)
                    ? ERROR_SUCCESS : GetLastError();
            }
        }
    }
    if (!error && written != report.size()) error = ERROR_WRITE_FAULT;
    if (error) close();
    return error;
}

template<class T>
static bool query(UINT handle, KMTQUERYADAPTERINFOTYPE type, T& data) noexcept {
    D3DKMT_QUERYADAPTERINFO info{handle, type, &data, sizeof(T)};
    return D3DKMTQueryAdapterInfo(&info) >= 0;
}

static void releaseAdapter(UINT handle) noexcept {
    D3DKMT_CLOSEADAPTER closeInfo{handle};
    (void)D3DKMTCloseAdapter(&closeInfo);
}

void GraphicsSensor::close() noexcept {
    if (adapter) releaseAdapter(adapter);
    adapter = 0;
    description[0] = 0;
}

static int temperature(UINT handle) noexcept {
    D3DKMT_ADAPTER_PERFDATA data{};
    if (!query(handle, KMTQAITYPE_ADAPTERPERFDATA, data) ||
        data.Temperature < 10 || data.Temperature > 1250) return 0;
    return static_cast<int>((data.Temperature + 5) / 10);
}

static Card describe(UINT handle) noexcept {
    D3DKMT_QUERY_DEVICE_IDS id{};
    D3DKMT_ADAPTERREGISTRYINFO info{};
    Card result;
    // Performance data and identification are independent WDDM queries.
    // Some drivers return temperature but no PCI identity.
    result.celsius = temperature(handle);
    if (query(handle,KMTQAITYPE_PHYSICALADAPTERDEVICEIDS,id)) {
        const auto& ids = id.DeviceIds;
        if (ids.VendorID == 0x1414) return {}; // Microsoft software adapter.
        for (auto type : {KMTQAITYPE_ADAPTERADDRESS_RENDER, KMTQAITYPE_ADAPTERADDRESS}) {
            D3DKMT_ADAPTERADDRESS pci{};
            if (!query(handle,type,pci)) continue;
            result.key = gpu::pciKey(ids.VendorID,ids.DeviceID,pci.BusNumber,
                                     pci.DeviceNumber,pci.FunctionNumber);
            if (result.key) break;
        }
    }
    if (!result.key && !result.celsius) return result;
    if (query(handle,KMTQAITYPE_ADAPTERREGISTRYINFO_RENDER,info) ||
        query(handle,KMTQAITYPE_ADAPTERREGISTRYINFO,info)) {
        info.AdapterString[MAX_PATH - 1] = 0;
        wcsncpy_s(result.name,info.AdapterString,_TRUNCATE);
    }
    if (!result.name[0] && result.key)
        swprintf_s(result.name,L"GPU %04X:%04X",id.DeviceIds.VendorID,id.DeviceIds.DeviceID);
    return result;
}

CardList GraphicsSensor::list() noexcept {
    CardList result;
    D3DKMT_ENUMADAPTERS devices{};
    if (D3DKMTEnumAdapters(&devices) < 0) return result;
    for (UINT i = 0; i < devices.NumAdapters; ++i) {
        const auto candidate = devices.Adapters[i].hAdapter;
        const auto card = describe(candidate);
        releaseAdapter(candidate);
        gpu::addToMenu(result,card);
    }
    return result;
}

int GraphicsSensor::read(std::uint64_t preferred) noexcept {
    if (preferred != selected) close();
    selected = preferred;
    if (adapter) {
        if (const int value = temperature(adapter)) return value;
        close();
    }
    // Same driver interface as Windows GPU performance counters. Prefer the
    // board with the most dedicated memory among adapters reporting a sensor.
    D3DKMT_ENUMADAPTERS devices{};
    if (D3DKMTEnumAdapters(&devices) < 0) return 0;
    ULONGLONG bestSize = 0;
    int result = 0;
    for (UINT i = 0; i < devices.NumAdapters; ++i) {
        const auto candidate = devices.Adapters[i].hAdapter;
        const auto card = describe(candidate);
        D3DKMT_SEGMENTSIZEINFO size{};
        if (!preferred && card.celsius) query(candidate, KMTQAITYPE_GETSEGMENTSIZE, size);
        if (gpu::prefer(card,preferred,adapter != 0,size.DedicatedVideoMemorySize,bestSize)) {
            close();
            adapter = candidate;
            bestSize = size.DedicatedVideoMemorySize;
            result = card.celsius;
            wcscpy_s(description,card.name);
        } else {
            releaseAdapter(candidate);
        }
    }
    return result;
}
