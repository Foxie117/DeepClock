#include "diagnostics.h"
#include "version.h"
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <mutex>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#include <shlobj.h>
#include <share.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace diagnostics {
namespace fs = std::filesystem;
namespace {
std::atomic_bool active{false};
std::atomic<long long> nextSample{0};
std::mutex guard;
fs::path location;
#ifdef DEEPCLOCK_LOG_TEST
constexpr std::uintmax_t limit = 2048;
fs::path fakeFolder;
#else
constexpr std::uintmax_t limit = 2 * 1024 * 1024;
#endif

bool append(const char* line, std::size_t n) {
    const auto current = location / "deepclock.log";
    std::error_code ec;
    const auto size = fs::file_size(current, ec);
    if (!ec && size + n > limit) {
        const auto previous = location / "deepclock.1.log";
        const auto oldest = location / "deepclock.2.log";
        if (fs::exists(previous)) {
            if (fs::is_regular_file(oldest)) fs::remove(oldest);
            fs::rename(previous, oldest);
        }
        fs::rename(current, previous);
    }
#ifdef _WIN32
    FILE* out = _wfsopen(current.c_str(), L"ab", _SH_DENYNO);
    if (!out) return false;
    const auto written = std::fwrite(line, 1, n, out);
    return std::fclose(out) == 0 && written == n;
#else
    const int fd = ::open(current.c_str(), O_WRONLY | O_APPEND | O_CREAT |
                          O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd < 0) return false;
    struct stat s{};
    const bool success = fstat(fd, &s) == 0 && S_ISREG(s.st_mode) && s.st_uid == geteuid() &&
        s.st_nlink == 1 && ::write(fd, line, n) == static_cast<ssize_t>(n);
    ::close(fd);
    return success;
#endif
}
}

fs::path folder() {
#ifdef DEEPCLOCK_LOG_TEST
    return fakeFolder;
#elif defined(_WIN32)
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw))) return {};
    fs::path base(raw);
    CoTaskMemFree(raw);
    return base / "DeepClock" / "Logs";
#else
    const char* state = std::getenv("XDG_STATE_HOME");
    if (state && *state == '/') return fs::path(state) / "deepclock/logs";
    const char* home = std::getenv("HOME");
    if (home && *home == '/') return fs::path(home) / ".local/state/deepclock/logs";
    return {};
#endif
}

#ifdef DEEPCLOCK_LOG_TEST
bool useTestFolder(const fs::path& path) noexcept {
    if (active || path.empty()) return false;
    fakeFolder = path;
    return true;
}
#endif

bool enabled() noexcept { return active.load(std::memory_order_relaxed); }

bool enable(bool on) noexcept {
    try {
        if (on == enabled()) return true;
        if (!on) write("session", "logging stopped");
        {
            std::lock_guard lock(guard);
            active = false;
            if (!on) return true;
            location = folder();
            if (location.empty()) return false;
            fs::create_directories(location);
            nextSample = 0;
            active = true;
        }
        write("session", "DeepClock " DEEPCLOCK_VERSION " verbose logging enabled");
        return enabled();
    } catch (...) {
        active = false;
        return false;
    }
}

void write(const char* topic, const char* format, ...) noexcept {
    if (!enabled()) return;
    char message[640]{};
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    try {
        std::lock_guard lock(guard);
        if (!active) return;
        const auto now = std::chrono::system_clock::now();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        const std::time_t t = static_cast<std::time_t>(ms / 1000);
        std::tm utc{};
#ifdef _WIN32
        gmtime_s(&utc, &t);
        const auto pid = GetCurrentProcessId();
#else
        gmtime_r(&t, &utc);
        const auto pid = getpid();
#endif
        char date[32]{}, line[820]{};
        std::strftime(date,sizeof(date),"%Y-%m-%dT%H:%M:%S",&utc);
        int n = std::snprintf(line, sizeof(line), "%s.%03dZ [%lu] %s %s\n", date,
            static_cast<int>(ms % 1000),static_cast<unsigned long>(pid),topic,message);
        if (n <= 0 || static_cast<std::size_t>(n) >= sizeof(line) ||
            !append(line,static_cast<std::size_t>(n))) active = false;
    } catch (...) { active = false; }
}

void sampleResources() noexcept {
    if (!enabled()) return;
    using namespace std::chrono;
    const auto now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    if (now < nextSample) return;
    nextSample = now + 60000;
#ifdef _WIN32
    FILETIME start{}, end{}, kernel{}, user{};
    DWORD handles = 0;
    PROCESS_MEMORY_COUNTERS_EX memory{};
    const auto process = GetCurrentProcess();
    if (!GetProcessTimes(process,&start,&end,&kernel,&user) ||
        !GetProcessHandleCount(process,&handles) ||
        !K32GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),
                                 sizeof(memory))) return;
    const auto ticks = [](FILETIME t) {
        return (static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
    };
    write("resources","cpu_ms=%llu working_set_kib=%zu private_kib=%zu handles=%lu",
          (ticks(kernel)+ticks(user))/10000,memory.WorkingSetSize/1024,memory.PrivateUsage/1024,handles);
#else
    timespec cpu{};
    const long page = sysconf(_SC_PAGESIZE);
    if (page <= 0 || clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&cpu)) return;
    FILE* statm = std::fopen("/proc/self/statm","re");
    if (!statm) return;
    unsigned long total = 0, resident = 0;
    const auto fields = std::fscanf(statm,"%lu %lu",&total,&resident);
    std::fclose(statm);
    if (fields == 2)
        write("resources","cpu_ms=%lld rss_kib=%lu virtual_kib=%lu",
              cpu.tv_sec*1000LL+cpu.tv_nsec/1000000,resident*page/1024,total*page/1024);
#endif
}

void frame(const Report& report) noexcept {
    if (!enabled()) return;
    constexpr char hex[] = "0123456789ABCDEF";
    char out[64*3]{};
    for (std::size_t i=0; i<report.size(); ++i) {
        out[i*3] = hex[report[i] >> 4];
        out[i*3+1] = hex[report[i] & 15];
        if (i+1 < report.size()) out[i*3+2] = ' ';
    }
    write("usb.tx", "%s",out);
}
}
