#include "cpu.h"
#include <intrin.h>
#include <shlobj.h>
#include <strsafe.h>
#include <bit>
#include <cstring>

namespace {
constexpr WORD amdModule = 201, intelModule = 203;

struct Processor {
    WORD resource = 0;
    int offset = 0;
};

Processor identify() noexcept {
#if defined(_M_X64)
    int regs[4];
    __cpuid(regs, 0);
    if (regs[0] < 1) return {};
    // CPUID.0 vendor in EBX, EDX, ECX. Check MSR, DTS and package thermal
    // management support before trying Intel's two temperature MSRs.
    if (regs[1] == 0x756e6547 && regs[3] == 0x49656e69 && regs[2] == 0x6c65746e) {
        if (regs[0] < 6) return {};
        __cpuid(regs, 1);
        if (!(regs[3] & (1 << 5))) return {};
        __cpuidex(regs, 6, 0);
        constexpr int required = (1 << 0) | (1 << 6);
        if ((regs[0] & required) != required) return {};
        return {intelModule};
    }
    if (regs[1] != 0x68747541 || regs[3] != 0x69746e65 || regs[2] != 0x444d4163)
        return {};
    __cpuid(regs, 1);
    const auto signature = static_cast<unsigned>(regs[0]);
    if (((signature >> 8) & 0xf) != 0xf) return {};
    const unsigned family = 0xf + ((signature >> 20) & 0xff);
    if (family == 0x19 || family == 0x1a) return {amdModule};
    if (family == 0x17) {
        __cpuid(regs, static_cast<int>(0x80000000u));
        if (static_cast<unsigned>(regs[0]) < 0x80000004u) return {};
        char brand[49]{};
        for (int i = 0; i < 3; ++i) {
            __cpuid(regs, static_cast<int>(0x80000002u) + i);
            std::memcpy(brand + i * 16, regs, 16);
        }
        return {amdModule, CpuSensor::modelOffset(family, brand)};
    }
#endif
    return {};
}

const Processor& processor() noexcept {
    static const Processor cpu = identify();
    return cpu;
}

int classify(HRESULT result) noexcept {
    if (result == E_ACCESSDENIED || result == HRESULT_FROM_WIN32(ERROR_PRIVILEGE_NOT_HELD))
        return -1;
    if (result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
        result == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) ||
        result == HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND)) return -2;
    if (result == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED)) return -3;
    return -4;
}
}  // namespace

const wchar_t* CpuSensor::label() noexcept {
    switch (processor().resource) {
        case amdModule: return L"AMD Ryzen  ·  Tctl / Tdie";
        case intelModule: return L"Intel  ·  CPU Package";
        default: return L"CPU";
    }
}

// Intel SDM Vol. 3B, Package Level Thermal Management. Require a valid
// readout (bit 31), as in Linux coretemp and LibreHardwareMonitor's IntelCpu.
// The delta is relative to TjMax, not the configurable throttling offset.
int CpuSensor::decodeIntel(std::uint32_t target, std::uint32_t status) noexcept {
    const int limit = (target >> 16) & 0xff;
    if (limit < 40 || limit > 125 || !(status & (1u << 31))) return -4;
    const int degrees = limit - static_cast<int>((status >> 16) & 0xff);
    return degrees > 0 ? degrees : -4;
}

// SMN 0x59800. Bits 31:21 store eighths of a degree. RangeSel or TjSel=3
// shifts the origin to -49 °C. Only some early Zen CPUs bias Tctl over Tdie.
// Reference: https://github.com/torvalds/linux/blob/master/drivers/hwmon/k10temp.c
int CpuSensor::decode(std::uint32_t raw, int offset) noexcept {
    if (offset < 0 || offset > 27) return -4;
    const bool shifted = (raw & (1u << 19)) || ((raw >> 16) & 3u) == 3;
    const int eighths = static_cast<int>(raw >> 21) - 8 * (offset + (shifted ? 49 : 0));
    if (eighths < 8 || eighths > 125 * 8) return -4;
    return (eighths + 4) / 8;
}

int CpuSensor::modelOffset(unsigned family, const char* brand) noexcept {
    if (family != 0x17 || !brand) return 0;
    if (std::strstr(brand, "Ryzen 5 1600X") || std::strstr(brand, "Ryzen 7 1700X") ||
        std::strstr(brand, "Ryzen 7 1800X")) return 20;
    if (std::strstr(brand, "Ryzen 7 2700X")) return 10;
    if (std::strstr(brand, "Ryzen Threadripper 19") ||
        std::strstr(brand, "Ryzen Threadripper 29")) return 27;
    return 0;
}

int CpuSensor::connect() noexcept {
    if (!processor().resource) return -3;

    // Use only the system installation. Never search PATH, CWD or the EXE folder.
    PWSTR folder = nullptr;
    HRESULT result = SHGetKnownFolderPath(FOLDERID_ProgramFiles, KF_FLAG_DEFAULT, nullptr, &folder);
    wchar_t path[MAX_PATH]{};
    if (SUCCEEDED(result))
        result = StringCchPrintfW(path, _countof(path), L"%s\\PawnIO\\PawnIOLib.dll", folder);
    CoTaskMemFree(folder);
    if (FAILED(result) || path[1] != L':' || path[2] != L'\\') return -4;
    library = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return classify(HRESULT_FROM_WIN32(GetLastError()));

    using Open = HRESULT (WINAPI*)(PHANDLE);
    using Load = HRESULT (WINAPI*)(HANDLE, const UCHAR*, SIZE_T);
    const auto open = std::bit_cast<Open>(GetProcAddress(library, "pawnio_open"));
    const auto load = std::bit_cast<Load>(GetProcAddress(library, "pawnio_load"));
    execute = std::bit_cast<Execute>(GetProcAddress(library, "pawnio_execute"));
    release = std::bit_cast<Close>(GetProcAddress(library, "pawnio_close"));
    if (!open || !load || !execute || !release) return -4;

    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(processor().resource), RT_RCDATA);
    if (!resource) return -4;
    const auto bytes = SizeofResource(nullptr, resource);
    const auto image = LoadResource(nullptr, resource);
    const auto module = image ? static_cast<const UCHAR*>(LockResource(image)) : nullptr;
    if (!bytes || !module) return -4;

    result = open(&device);
    if (FAILED(result)) return classify(result);
    result = load(device, module, bytes);
    if (FAILED(result)) return classify(result);

    if (processor().resource == intelModule) {
        // Cache IA32_TEMPERATURE_TARGET only for this open session. After
        // resume, reconnecting samples it again. No per-core polling.
        constexpr ULONG64 address = 0x1a2;
        ULONG64 value = 0;
        SIZE_T count = 0;
        result = execute(device, "ioctl_read_msr", &address, 1, &value, 1, &count);
        if (FAILED(result) || count != 1) return classify(result);
        intelTarget = static_cast<std::uint32_t>(value);
        const auto limit = (intelTarget >> 16) & 0xff;
        return limit >= 40 && limit <= 125 ? 0 : -4;
    }
    pci = CreateMutexExW(nullptr, L"Global\\Access_PCI", 0, SYNCHRONIZE | MUTEX_MODIFY_STATE);
    return pci ? 0 : classify(HRESULT_FROM_WIN32(GetLastError()));
}

void CpuSensor::close() noexcept {
    if (pci) CloseHandle(pci);
    if (device) release(device);
    if (library) FreeLibrary(library);
    pci = device = nullptr;
    library = nullptr;
    execute = nullptr;
    release = nullptr;
    intelTarget = 0;
}

int CpuSensor::read() noexcept {
    if (!device) {
        if (int error = connect()) {
            close();
            return error;
        }
    }

    if (processor().resource == intelModule) {
        constexpr ULONG64 address = 0x1b1;  // IA32_PACKAGE_THERM_STATUS
        ULONG64 status = 0;
        SIZE_T count = 0;
        const HRESULT result = execute(device, "ioctl_read_msr", &address, 1, &status, 1, &count);
        if (FAILED(result) || count != 1) {
            close();
            return classify(result);
        }
        return decodeIntel(intelTarget, static_cast<std::uint32_t>(status));
    }

    // Global\Access_PCI serializes the index/data pair with other monitoring tools.
    const DWORD wait = WaitForSingleObject(pci, 25);
    if (wait == WAIT_TIMEOUT) return -4;
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
        close();
        return -4;
    }
    constexpr ULONG64 address = 0x00059800;
    ULONG64 data = 0;
    SIZE_T count = 0;
    const HRESULT result = execute(device, "ioctl_read_smn", &address, 1, &data, 1, &count);
    const BOOL released = ReleaseMutex(pci);
    if (!released || FAILED(result) || count != 1) {
        close();
        return classify(result);
    }
    return decode(static_cast<std::uint32_t>(data), processor().offset);
}
