#include "cli.h"
#include "cpu.h"
#include "device.h"
#include "diagnostics.h"
#include "worker.h"
#include <cstdio>

namespace {
struct Handle {
    HANDLE value;
    explicit Handle(HANDLE handle) : value(handle) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value) CloseHandle(value); }
};

std::string utf8(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
    result.pop_back();
    return result;
}

std::string panelError(DWORD error) {
    switch (error) {
    case ERROR_SUCCESS: return {};
    case ERROR_NOT_FOUND: return "AK620 DIGITAL PRO not found";
    case ERROR_BAD_DEVICE: return "Incompatible HID interface";
    case ERROR_ACCESS_DENIED: return "USB access denied";
    case ERROR_SHARING_VIOLATION: return "USB display in use";
    case ERROR_TIMEOUT: return "USB write timed out";
    default: return "USB error " + std::to_string(error);
    }
}

std::string cpuError(int code) {
    switch (code) {
    case -1: return "PawnIO access denied. CPU mode may need an administrator console";
    case -2: return "PawnIO driver not found";
    case -3: return "Unsupported CPU";
    default: return "CPU temperature unavailable";
    }
}

int listGpus(const cli::Options& o) {
    const auto list = GraphicsSensor::list();
    std::vector<cli::Gpu> cards;
    for (unsigned i = 0; i < list.count; ++i) {
        const auto& card = list.cards[i];
        diagnostics::write("gpu","index=%u celsius=%d",i,card.celsius);
        char id[17]{};
        std::snprintf(id, sizeof(id), "%016llx", static_cast<unsigned long long>(card.key));
        cards.push_back({id, utf8(card.name), card.celsius});
    }
    if (list.automaticOnly) cards.push_back({{}, "GPU without a stable PCI ID", 0});
    return cli::printGpus(o, cards);
}

int probe(const cli::Options& o) {
    Panel panel;
    DWORD error = panel.connect();
    cli::Sample s;
    int cpuStatus = 0;
    if (o.settings.sensor == Sensor::Cpu) {
        CpuSensor cpu;
        const int value = cpu.read();
        if (value > 0) s.celsius = value;
        else {
            cpuStatus = value;
            s.sensorError = cpuError(value);
        }
        s.source = utf8(CpuSensor::label());
    } else if (o.settings.sensor == Sensor::Gpu) {
        GraphicsSensor gpu;
        s.celsius = gpu.read(o.settings.gpu);
        s.source = utf8(gpu.name());
    }
    SYSTEMTIME wall{};
    GetLocalTime(&wall);
    s.time = {wall.wHour, wall.wMinute, wall.wSecond};
    if (!error && o.mode == cli::Mode::Once) {
        const auto report = makeReport(s.time, o.settings.twelve, s.celsius);
        diagnostics::frame(report);
        error = panel.send(report);
    }
    s.panelError = panelError(error);
    diagnostics::write("cli", "usb=%lu celsius=%d cpu_error=%d", error, s.celsius, cpuStatus);
    return cli::printSample(o, s);
}

// Console callbacks run on a system thread. Signal shutdown and let the main
// thread stop the worker and release the singleton in that order.
SRWLOCK controlLock = SRWLOCK_INIT;
HANDLE stopEvent = nullptr;
BOOL WINAPI control(DWORD signal) {
    if (signal != CTRL_C_EVENT && signal != CTRL_BREAK_EVENT) return FALSE;
    AcquireSRWLockShared(&controlLock);
    if (stopEvent) SetEvent(stopEvent);
    ReleaseSRWLockShared(&controlLock);
    return TRUE;
}

struct ControlHandler {
    explicit ControlHandler(HANDLE event) {
        stopEvent = event;
        installed = SetConsoleCtrlHandler(control, TRUE) != FALSE;
    }
    ~ControlHandler() {
        if (installed) SetConsoleCtrlHandler(control, FALSE);
        AcquireSRWLockExclusive(&controlLock);
        stopEvent = nullptr;
        ReleaseSRWLockExclusive(&controlLock);
    }
    bool installed;
};

int headless(const cli::Options& o) {
    Handle stop(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    Handle tick(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    if (!stop.value || !tick.value)
        return cli::printError(o, cli::Failure, "Cannot create console events");
    ControlHandler handler(stop.value);
    if (!handler.installed) return cli::printError(o, cli::Failure, "Cannot set Ctrl+C handler");
    Worker worker;
    worker.start(nullptr, o.settings, tick.value);
    HANDLE events[]{stop.value, tick.value};
    Status last;
    bool first = true;
    for (;;) {
        const auto event = WaitForMultipleObjects(2, events, FALSE, INFINITE);
        if (event == WAIT_OBJECT_0) break;
        if (event != WAIT_OBJECT_0 + 1)
            return cli::printError(o, cli::Failure, "Console event wait failed");
        const auto s = worker.status();
        // JSON consumers get each update. Keep unattended human logs compact.
        if (!o.json && !first && last.error == s.error && last.cpuError == s.cpuError &&
            (last.celsius > 0) == (s.celsius > 0)) continue;
        first = false;
        last = s;
        cli::Sample sample{s.time, s.celsius, utf8(s.source), panelError(s.error), {}};
        if (s.cpuError) sample.sensorError = cpuError(s.cpuError);
        if (cli::printSample(o, sample) == cli::Failure) return cli::Failure;
    }
    worker.stop();
    diagnostics::write("cli", "stopped");
    return cli::Ok;
}

int run(const cli::Options& o) {
    if (!o.error.empty() || o.mode == cli::Mode::Help || o.mode == cli::Mode::Version)
        return cli::printInfo(o, true);
    if (o.log && !diagnostics::enable(true))
        return cli::printError(o, cli::Failure, "Cannot open log file");
    diagnostics::write("cli", "windows mode=%d sensor=%d clock=%d gpu=%s", int(o.mode),
                       int(o.settings.sensor),o.settings.twelve ? 12 : 24,o.settings.gpu ? "manual" : "auto");
    if (o.mode == cli::Mode::ListGpus) return listGpus(o);
    if (o.mode == cli::Mode::Check) return probe(o);

    // Keep --check and --list-gpus available alongside an active GUI or CLI.
    Handle instance(CreateMutexW(nullptr, FALSE, L"Local\\DeepClock.AK620.Tray"));
    const DWORD result = GetLastError();
    if (result == ERROR_ALREADY_EXISTS || result == ERROR_ACCESS_DENIED)
        return cli::printError(o, cli::Busy, "DeepClock is already running. Exit it before writing");
    if (!instance.value) return cli::printError(o, cli::Failure, "Cannot acquire the display lock");
    return o.mode == cli::Mode::Once ? probe(o) : headless(o);
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    cli::Options options;
    try {
        std::vector<std::string> arguments;
        for (int i = 0; i < argc; ++i) arguments.push_back(utf8(argv[i]));
        std::vector<const char*> pointers;
        for (const auto& arg : arguments) pointers.push_back(arg.c_str());
        options = cli::parse(argc, pointers.data(), true);
        const int result = run(options);
        diagnostics::write("exit","code=%d",result);
        diagnostics::enable(false);
        return result;
    } catch (...) {
        return cli::printError(options, cli::Failure, "Could not run DeepClock");
    }
}
