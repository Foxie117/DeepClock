#ifndef DEEPCLOCK_CONFLICT_TEST
#error Build this test and conflicts.cpp with DEEPCLOCK_CONFLICT_TEST and omit publisher.cpp
#endif

#include "conflicts.h"
#include "publisher.h"
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {
namespace fs = std::filesystem;
using deepcool::Result;

HANDLE childProcess = nullptr;
fs::path childImage;
bool trustFixture = false;
HANDLE closeReceived = nullptr;
unsigned closeCount = 0;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Each run owns a new directory and a corresponding set of local events.
// The parent never needs a window handle, including during failure cleanup.
struct Event {
    HANDLE value;
    Event(const std::wstring& name, bool parent)
        : value(parent ? CreateEventW(nullptr,TRUE,FALSE,name.c_str())
                       : OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE,FALSE,name.c_str())) {
        if (parent && value && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(value);
            value = nullptr;
        }
        check(value != nullptr,"cannot set up private test events");
    }
    ~Event() { CloseHandle(value); }
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
};

struct Events {
    Event ready, received, stop;
    Events(const std::wstring& prefix, bool parent)
        : ready(prefix + L".ready",parent), received(prefix + L".received",parent),
          stop(prefix + L".stop",parent) {}
};

LRESULT CALLBACK ignoreClose(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_CLOSE) {
        ++closeCount;
        SetEvent(closeReceived);
        return 0;
    }
    return DefWindowProcW(window,msg,w,l);
}

int child(const std::wstring& prefix) {
    Events events(prefix,false);
    closeReceived = events.received.value;
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpfnWndProc = ignoreClose;
    cls.lpszClassName = L"Chrome_WidgetWin_1";
    check(RegisterClassW(&cls) != 0,"cannot register test window");
    HWND window = CreateWindowExW(0,cls.lpszClassName,L"DeepCool",WS_OVERLAPPEDWINDOW,
                                   0,0,320,200,nullptr,nullptr,cls.hInstance,nullptr);
    check(window && !IsWindowVisible(window),"cannot create hidden test window");
    SetEvent(events.ready.value);
    const auto deadline = GetTickCount64() + 30000;
    for (;;) {
        const auto now = GetTickCount64();
        if (now >= deadline) return 2;
        const auto result = MsgWaitForMultipleObjectsEx(1,&events.stop.value,
            static_cast<DWORD>(deadline-now),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if (result != WAIT_OBJECT_0 && result != WAIT_OBJECT_0+1) return 2;
        // Drain queued messages even if the parent has already signalled stop.
        MSG msg{};
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            DispatchMessageW(&msg);
            if (GetTickCount64() >= deadline) return 2;
        }
        if (result == WAIT_OBJECT_0) break;
    }
    DestroyWindow(window);
    return closeCount == 1 ? 0 : 3;
}

struct Fixture {
    std::wstring key = L"DeepClockTest-" + std::to_wstring(GetCurrentProcessId()) +
                       L"-" + std::to_wstring(GetTickCount64());
    std::wstring prefix = L"Local\\" + key;
    Events events{prefix,true};
    fs::path directory = fs::absolute(L"build") / key;
    bool copied = false;

    Fixture() { check(fs::create_directory(directory),"cannot reserve a new test directory"); }
    void start(const fs::path& self) {
        childImage = directory / L"DeepCool.exe";
        copied = fs::copy_file(self,childImage);
        check(copied,"cannot copy test fixture");
        std::wstring command = L"\"" + childImage.wstring() + L"\" --child " + prefix;
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi{};
        check(CreateProcessW(childImage.c_str(),command.data(),nullptr,nullptr,FALSE,
              CREATE_NO_WINDOW,nullptr,directory.c_str(),&startup,&pi) != FALSE,"cannot run test fixture");
        childProcess = pi.hProcess;
        CloseHandle(pi.hThread);
        HANDLE wait[]{events.ready.value,childProcess};
        check(WaitForMultipleObjects(2,wait,FALSE,8000) == WAIT_OBJECT_0,"fixture not ready");
    }
    ~Fixture() {
        if (childProcess) {
            SetEvent(events.stop.value);
            WaitForSingleObject(childProcess,5000);
            CloseHandle(childProcess);
            childProcess = nullptr;
        }
        if (copied) DeleteFileW(childImage.c_str());
        RemoveDirectoryW(directory.c_str());
    }
};

void expect(Result actual, Result expected) {
    if (actual != expected) {
        std::fprintf(stderr,"Expected %s, got %s\n",description(expected),description(actual));
        throw std::runtime_error("unexpected conflict state");
    }
}
} // namespace

namespace deepcool {
DWORD onlyTestPid() noexcept {
    if (!childProcess || WaitForSingleObject(childProcess,0) != WAIT_TIMEOUT) return 0;
    return GetProcessId(childProcess);
}
bool signedApplication(const wchar_t* path) noexcept {
    return trustFixture && onlyTestPid() != 0 && path && !_wcsicmp(path,childImage.c_str());
}
} // namespace deepcool

int wmain(int argc, wchar_t** argv) try {
    wchar_t image[32768]{};
    const auto size = GetModuleFileNameW(nullptr,image,_countof(image));
    check(size && size < _countof(image),"cannot locate test binary");
    const fs::path self(image);
    if (self.filename() == L"DeepCool.exe") {
        check(argc == 3 && !wcscmp(argv[1],L"--child"),"invalid fixture invocation");
        return child(argv[2]);
    }
    check(argc == 1,"unexpected arguments");
    Fixture fixture;
    fixture.start(self);
    std::atomic_bool automatic{true};
    expect(deepcool::Scanner{}.scan(automatic),Result::Unverified);
    trustFixture = true;
    automatic = false;
    deepcool::Scanner scanner;
    expect(scanner.scan(automatic),Result::Detected);
    check(WaitForSingleObject(fixture.events.received.value,200) == WAIT_TIMEOUT,
          "untrusted or disabled scan sent WM_CLOSE");
    automatic = true;
    expect(scanner.scan(automatic),Result::Requested);
    check(WaitForSingleObject(fixture.events.received.value,3000) == WAIT_OBJECT_0,
          "fixture did not receive WM_CLOSE");
    expect(scanner.scan(automatic),Result::StillRunning);
    expect(scanner.scan(automatic),Result::StillRunning);
    SetEvent(fixture.events.stop.value);
    check(WaitForSingleObject(childProcess,5000) == WAIT_OBJECT_0,"fixture did not exit");
    DWORD code{};
    check(GetExitCodeProcess(childProcess,&code) && !code,"fixture expected exactly one WM_CLOSE");
    expect(scanner.scan(automatic),Result::Clear);
    std::puts("Conflict handling OK: isolated fixture received exactly one close request");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"Conflict test failed: %s\n",e.what());
    return 1;
}
