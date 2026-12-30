#include "app.h"
#include "hardware.h"
#include "panel.h"
#include "../src/diagnostics.h"
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;
using namespace std::chrono;
volatile std::sig_atomic_t stopping = 0;
void stopSignal(int) { stopping = 1; }

fs::path configDir() {
    const char* dir = std::getenv("XDG_CONFIG_HOME");
    if (dir && *dir == '/') return dir;
    const char* home = std::getenv("HOME");
    if (home && *home == '/') return fs::path(home) / ".config";
    return {};
}

Options readOptions() {
    Options out;
    const char* locale = std::getenv("LC_ALL");
    if (!locale || !*locale) locale = std::getenv("LC_MESSAGES");
    if (!locale || !*locale) locale = std::getenv("LANG");
    out.english = !locale || std::strncmp(locale, "ru", 2) != 0;
    auto base = configDir();
    if (base.empty()) return out;
    std::ifstream input(base / "deepclock/settings");
    std::string line;
    while (std::getline(input, line)) {
        if (line == "sensor=cpu") out.sensor = Sensor::Cpu;
        else if (line == "sensor=off") out.sensor = Sensor::Off;
        else if (line == "hours=12") out.twelve = true;
        else if (line == "language=ru") out.english = false;
        else if (line == "language=en") out.english = true;
        else if (line == "log=1") out.logging = true;
        else if (line.starts_with("gpu=") && line.size() == 16 &&
                 line.find_first_not_of("0123456789abcdefABCDEF:.",4) == std::string::npos)
            out.gpu = line.substr(4);
    }
    return out;
}

bool saveFile(const fs::path& path, const std::string& data) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) return false;
    auto name = path.string() + ".XXXXXX";
    const auto fd = mkstemp(name.data());
    if (fd < 0) return false;
    bool ok = ::write(fd, data.data(), data.size()) == static_cast<ssize_t>(data.size());
    if (::close(fd)) ok = false;
    if (ok && ::rename(name.c_str(), path.c_str()) == 0) return true;
    ::unlink(name.c_str());
    return false;
}

std::string desktopEntry() {
    std::error_code ec;
    const auto path = fs::read_symlink("/proc/self/exe",ec).string();
    if (ec || path.empty() || path.find_first_of("\n\r\t") != std::string::npos) return {};
    std::string escaped;
    for (char c : path) {
        if (c == '%') escaped += '%';
        if (c == '"' || c == '$' || c == '\x60' || c == '\\') escaped += "\\\\";
        if (c == '\\') escaped += '\\';
        escaped += c;
    }
    return "[Desktop Entry]\nType=Application\nName=DeepClock\nTerminal=false\n"
           "Icon=preferences-system-time\nExec=\"" + escaped + "\" --tray\n";
}

long long bootMs() {
    timespec t{};
    clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}
} // namespace

struct App::State {
    std::mutex guard;
    std::condition_variable cv, output;
    Options settings = readOptions();
    bool savedLogging = settings.logging;
    Live current{EINPROGRESS,0,{}, {},false};
    int socket = -1;
    bool done = false, change = true, reopen = true, updated = false;
    long long zeroUntil = 0;
    std::thread worker;

    void loop() {
        LinuxPanel panel;
        LinuxSensors sensors;
        LinuxReading reading;
        long long previous = 0, due = 0;
        int delay = 1000;
        Options last;
        while (true) {
            Options next;
            Live sample;
            bool reset;
            auto now = bootMs();
            {
                std::unique_lock lock(guard);
                if (done) return;
                next = settings;
                reset = reopen || (previous && now - previous > 12000);
                sample.zeroTest = zeroUntil > now;
                change = reopen = false;
            }
            if (reset) {
                diagnostics::write("reconnect","elapsed_ms=%lld",previous ? now-previous : 0LL);
                panel.close();
                delay = 1000;
            }
            if (reset || last.sensor != next.sensor || last.gpu != next.gpu) {
                sensors.reset();
                reading = {};
                due = 0;
            }
            previous = now;
            last = next;
            diagnostics::sampleResources();
            sample.error = panel.probe();
            if (!sample.error && now >= due) {
                if (next.sensor != Sensor::Off) reading = sensors.read(next.sensor,next.gpu);
                diagnostics::write("sensor","mode=%d temperature=%d gpu=%s",int(next.sensor),
                                   reading.celsius,next.gpu.empty() ? "auto" : "manual");
                due = now + (reading.celsius ? 1900 : 4900);
            }
            timespec ts{};
            clock_gettime(CLOCK_REALTIME,&ts);
            std::tm local{};
            localtime_r(&ts.tv_sec,&local);
            sample.time = {local.tm_hour,local.tm_min,std::min(local.tm_sec,59)};
            if (!sample.error) {
                auto report = makeReport(sample.time,next.twelve,sample.zeroTest ? 0 : reading.celsius);
                sample.error = panel.send(report);
                diagnostics::frame(report);
            }
            clock_gettime(CLOCK_REALTIME,&ts);
            int ms = static_cast<int>(nextTick(static_cast<unsigned>(ts.tv_nsec / 1000000)));
            if (sample.error) {
                ms = delay;
                delay = std::min(delay * 2,8000);
                sensors.reset();
                reading = {};
                due = 0;
            } else {
                sample.celsius = reading.celsius;
                sample.source = reading.source;
                delay = 1000;
            }
            diagnostics::write("usb","errno=%d next_ms=%d elapsed_ms=%lld local=%02d:%02d:%02d clock=%d zero_test=%d sensor=%d celsius=%d",
                               sample.error,ms,bootMs()-now,sample.time.hour,sample.time.minute,sample.time.second,
                               next.twelve ? 12 : 24,int(sample.zeroTest),
                               int(next.sensor),sample.celsius);
            std::unique_lock lock(guard);
            current = std::move(sample);
            updated = true;
            output.notify_all();
            cv.wait_for(lock,milliseconds(ms),[&]{return done || change;});
        }
    }
};

App::App() : state(std::make_unique<State>()) {
    std::signal(SIGINT,stopSignal);
    std::signal(SIGTERM,stopSignal);
}
App::~App() {
    {
        std::lock_guard lock(state->guard);
        state->done = true;
    }
    state->cv.notify_all();
    if (state->worker.joinable()) state->worker.join();
    if (state->socket >= 0) close(state->socket);
}

// Linux abstract socket: one clock per user. Re-launch asks the tray app
// to show its settings. No PID files, shell commands or network listeners.
bool App::acquire(bool show) {
    state->socket = socket(AF_UNIX,SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK,0);
    if (state->socket == -1) return false;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const auto key = "deepclock.ak620." + std::to_string(getuid());
    std::memcpy(addr.sun_path+1,key.data(),key.size());
    const auto size = static_cast<socklen_t>(offsetof(sockaddr_un,sun_path)+1+key.size());
    auto dest = reinterpret_cast<sockaddr*>(&addr);
    if (bind(state->socket,dest,size)==0) return true;
    const auto failure = errno;
    if (failure == EADDRINUSE && show)
        sendto(state->socket,"S",1,MSG_DONTWAIT,dest,size);
    errno = failure;
    return false;
}
bool App::takeShow() {
    char value = 0;
    return recv(state->socket,&value,1,MSG_DONTWAIT)==1 && value=='S';
}
void App::start(const Options& values) {
    state->settings = values;
    state->worker = std::thread(&State::loop,state.get());
}
Options App::options() const {
    std::lock_guard lock(state->guard);
    return state->settings;
}
Live App::live() const {
    std::lock_guard lock(state->guard);
    return state->current;
}
bool App::apply(const Options& options) {
    if (!diagnostics::enable(options.logging)) return false;
    const auto dir = configDir();
    // A one-run --log override must not become permanent on unrelated GUI changes.
    const bool logPreference = options.logging == this->options().logging ?
                               state->savedLogging : options.logging;
    const char* source = options.sensor == Sensor::Cpu ? "cpu" :
                         options.sensor == Sensor::Off ? "off" : "gpu";
    std::string data = std::string("sensor=") + source + "\nhours=" + (options.twelve ? "12" : "24")
        + "\nlanguage=" + (options.english ? "en" : "ru") + "\nlog=" + (logPreference ? "1" : "0")
        + "\ngpu=" + options.gpu + "\n";
    if (dir.empty() || !saveFile(dir/"deepclock/settings",data)) {
        diagnostics::enable(this->options().logging);
        return false;
    }
    {
        std::lock_guard lock(state->guard);
        if (options.sensor != state->settings.sensor) state->zeroUntil = 0;
        state->settings = options;
        state->savedLogging = logPreference;
        state->change = true;
    }
    state->cv.notify_all();
    diagnostics::write("settings","sensor=%s format=%d",source,options.twelve ? 12 : 24);
    return true;
}
bool App::autostart() const {
    auto root = configDir();
    if (root.empty()) return false;
    const auto entry = desktopEntry();
    std::ifstream file(root/"autostart/DeepClock.desktop");
    if (!file || entry.empty()) return false;
    return std::string(std::istreambuf_iterator<char>(file),{}) == entry;
}
bool App::setAutostart(bool on) {
    auto root = configDir();
    if (root.empty()) return false;
    auto file = root/"autostart/DeepClock.desktop";
    if (!on) return unlink(file.c_str()) == 0 || errno == ENOENT;
    const auto data = desktopEntry();
    return !data.empty() && saveFile(file,data);
}
void App::reconnect() {
    std::lock_guard lock(state->guard);
    state->change = state->reopen = true;
    state->cv.notify_all();
}
void App::testZero() {
    std::lock_guard lock(state->guard);
    auto now = bootMs();
    state->zeroUntil = state->zeroUntil > now ? 0 : now+10000;
    state->change = true;
    state->cv.notify_all();
}
bool App::shouldStop() const { return stopping != 0; }
void App::waitForChange() {
    std::unique_lock lock(state->guard);
    while (!state->updated && !shouldStop()) state->output.wait_for(lock,milliseconds(250));
    state->updated = false;
}
