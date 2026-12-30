#define _CRT_RAND_S
#include "helper.h"
#include "cpu.h"
#include <shellapi.h>
#include <cwchar>
#include <cstdlib>

bool SensorHelper::active() const {
    return child && WaitForSingleObject(child, 0) == WAIT_TIMEOUT;
}

void SensorHelper::stop(HWND parent) {
    RemovePropW(parent, cookieName);
    cookie = 0;
    if (child) CloseHandle(child);
    child = nullptr;
}

bool SensorHelper::launch(HWND parent) {
    if (active()) return true;
    stop(parent);
    wchar_t path[MAX_PATH]{}, parameters[90]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    unsigned token{};
    if (rand_s(&token)) return false;
    cookie = token | 1;
    if (!SetPropW(parent, cookieName, ULongToHandle(cookie))) return false;
    swprintf_s(parameters, L"/sensor %llu %lu", reinterpret_cast<UINT_PTR>(parent), cookie);
    SHELLEXECUTEINFOW exec{sizeof(exec)};
    exec.hwnd = parent;
    exec.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    exec.lpVerb = L"runas";
    exec.lpFile = path;
    exec.lpParameters = parameters;
    exec.nShow = SW_HIDE;
    if (!ShellExecuteExW(&exec) || !exec.hProcess) {
        stop(parent);
        return false;
    }
    child = exec.hProcess;
    return true;
}

// The elevated process has no UI, no settings and no command channel. Its
// only operation is a fixed CPU temperature read. It exits with its parent.
int sensorProcess(const wchar_t* args) {
    UINT_PTR handle{};
    DWORD cookie{};
    if (swscanf_s(args, L"/sensor %llu %lu", &handle, &cookie) != 2 || !cookie) return 1;
    const auto window = reinterpret_cast<HWND>(handle);
    DWORD pid = 0;
    wchar_t cls[64]{};
    if (!GetWindowThreadProcessId(window, &pid) || !pid ||
        !GetClassNameW(window, cls, _countof(cls)) || wcscmp(cls, windowClass)) return 1;
    HANDLE parent = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
    if (!parent) return 1;
    wchar_t path[MAX_PATH]{}, other[MAX_PATH]{};
    DWORD size = MAX_PATH;
    const DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!len || len >= MAX_PATH ||
        !QueryFullProcessImageNameW(parent, 0, other, &size) || _wcsicmp(path, other)) {
        CloseHandle(parent);
        return 1;
    }
    CpuSensor sensor;
    ULONGLONG previous = 0;
    while (GetPropW(window, cookieName) == ULongToHandle(cookie)) {
        const auto now = GetTickCount64();
        if (previous && now - previous > 5000) sensor.close();
        previous = now;
        const int celsius = sensor.read();
        if (!PostMessageW(window, WM_CPU_READING, cookie, celsius)) break;
        if (celsius == -1 || celsius == -2 || celsius == -3) break;
        if (WaitForSingleObject(parent, 2000) != WAIT_TIMEOUT) break;
    }
    CloseHandle(parent);
    return 0;
}
