#include "conflicts.h"
#include "publisher.h"
#include <tlhelp32.h>
#include <algorithm>
#include <cwchar>

namespace deepcool {
#ifdef DEEPCLOCK_CONFLICT_TEST
DWORD onlyTestPid() noexcept;
#endif

namespace {
struct Handle {
    HANDLE value;
    explicit Handle(HANDLE h = nullptr) : value(h) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

bool applicationName(const wchar_t* name) {
    return !_wcsicmp(name,L"DeepCool.exe") || !_wcsicmp(name,L"DeepCreative.exe");
}

bool sameUser(HANDLE process) {
    Handle token, self;
    if (!OpenProcessToken(process,TOKEN_QUERY,&token.value) ||
        !OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&self.value)) return false;
    alignas(TOKEN_USER) BYTE a[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]{};
    alignas(TOKEN_USER) BYTE b[sizeof(a)]{};
    DWORD size{};
    return GetTokenInformation(token.value,TokenUser,a,sizeof(a),&size) &&
           GetTokenInformation(self.value,TokenUser,b,sizeof(b),&size) &&
           EqualSid(reinterpret_cast<TOKEN_USER*>(a)->User.Sid,reinterpret_cast<TOKEN_USER*>(b)->User.Sid);
}

bool verified(HANDLE process) {
    std::vector<wchar_t> path(32768);
    DWORD length = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process,0,path.data(),&length)) return false;
    const auto name = wcsrchr(path.data(),L'\\');
    if (!name || !applicationName(name+1)) return false;
    return signedApplication(path.data());
}

struct Window {
    DWORD pid;
    HWND match = nullptr;
    bool ambiguous = false;
};

BOOL CALLBACK findWindow(HWND hwnd, LPARAM context) {
    auto& candidate = *reinterpret_cast<Window*>(context);
    DWORD owner{};
    GetWindowThreadProcessId(hwnd,&owner);
    if (owner != candidate.pid || GetWindow(hwnd,GW_OWNER) ||
        (GetWindowLongPtrW(hwnd,GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) return TRUE;
    // Include a hidden tray window, but never an updater, dialog or utility window.
    wchar_t type[64]{};
    if (!GetClassNameW(hwnd,type,_countof(type)) || !_wcsicmp(type,L"#32770") ||
        !_wcsicmp(type,L"ConsoleWindowClass")) return TRUE;
    wchar_t title[96]{};
    if (!GetWindowTextW(hwnd,title,_countof(title))) return TRUE;
    if (_wcsicmp(title,L"DeepCool") && _wcsicmp(title,L"DeepCreative") &&
        _wcsicmp(title,L"DeepCool DIGITAL") && _wcsicmp(title,L"DeepCool-DIGITAL")) return TRUE;
    if (candidate.match) candidate.ambiguous = true;
    candidate.match = hwnd;
    return TRUE;
}
}

const char* description(Result result) noexcept {
    switch (result) {
    case Result::Clear: return "clear";
    case Result::Detected: return "detected";
    case Result::Unverified: return "unverified";
    case Result::NoWindow: return "no_main_window";
    case Result::Requested: return "close_requested";
    case Result::StillRunning: return "still_running";
    case Result::Blocked: return "close_blocked";
    case Result::Failed: return "scan_failed";
    }
    return "unknown";
}

Result Scanner::scan(const std::atomic_bool& automatic) noexcept {
    try {
        DWORD session{};
        if (!ProcessIdToSessionId(GetCurrentProcessId(),&session)) return Result::Failed;
        Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
        if (snapshot.value == INVALID_HANDLE_VALUE) return Result::Failed;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        if (!Process32FirstW(snapshot.value,&entry)) return Result::Failed;
        struct Candidate { DWORD pid, parent; };
        std::vector<Candidate> apps;
        do {
#ifdef DEEPCLOCK_CONFLICT_TEST
            if (entry.th32ProcessID != onlyTestPid()) continue;
#endif
            if (entry.th32ProcessID == GetCurrentProcessId() || !applicationName(entry.szExeFile)) continue;
            DWORD targetSession{};
            if (ProcessIdToSessionId(entry.th32ProcessID,&targetSession) && session == targetSession)
                apps.push_back({entry.th32ProcessID,entry.th32ParentProcessID});
        } while (Process32NextW(snapshot.value,&entry));
        if (GetLastError() != ERROR_NO_MORE_FILES) return Result::Failed;
        std::vector<Entry> next;
        Result result = Result::Clear;
        for (auto app : apps) {
            // Electron runs several helpers from the same signed executable.
            if (std::any_of(apps.begin(),apps.end(),[&](auto p) {return p.pid == app.parent;})) continue;
            Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,FALSE,app.pid));
            FILETIME created{},exited{},kernel{},user{};
            if (!process.value || !sameUser(process.value) ||
                !GetProcessTimes(process.value,&created,&exited,&kernel,&user)) {
                if (result == Result::Clear) result = Result::Unverified;
                continue;
            }
            const auto prior = std::find_if(previous.begin(),previous.end(),[&](const Entry& e) {
                return e.pid == app.pid && CompareFileTime(&e.created,&created) == 0;
            });
            // Cache per process lifetime, never by file name. Recheck trust if
            // automatic closing is newly enabled for a running application.
            const bool allowed = automatic.load();
            Entry current{app.pid,created,false,false};
            if (prior != previous.end()) current = *prior;
            else current.verified = verified(process.value);
            if (WaitForSingleObject(process.value,0) != WAIT_TIMEOUT) continue;
            auto& record = next.emplace_back(current);
            if (!record.verified) {
                if (result == Result::Clear) result = Result::Unverified;
                continue;
            }
            if (!allowed || !automatic.load()) {
                result = Result::Detected;
                continue;
            }
            if (record.attempted) {
                if (result != Result::Requested) result = Result::StillRunning;
                continue;
            }
            Window window{app.pid};
            if (!EnumWindows(findWindow,reinterpret_cast<LPARAM>(&window)) ||
                !window.match || window.ambiguous) {
                if (result != Result::Requested) result = Result::NoWindow;
                continue;
            }
            if (prior != previous.end() && !verified(process.value)) {
                record.verified = false;
                if (result == Result::Clear) result = Result::Unverified;
                continue;
            }
            Window recheck{app.pid};
            findWindow(window.match,reinterpret_cast<LPARAM>(&recheck));
            if (!recheck.match || !automatic.load() ||
                WaitForSingleObject(process.value,0) != WAIT_TIMEOUT) continue;
            record.attempted = true;
            if (PostMessageW(window.match,WM_CLOSE,0,0)) result = Result::Requested;
            else if (result != Result::Requested) result = Result::Blocked;
        }
        previous.swap(next);
        return result;
    } catch (...) { return Result::Failed; }
}
}
