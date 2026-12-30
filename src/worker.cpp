#include "worker.h"
#include "cpu.h"
#include "device.h"
#include "diagnostics.h"
#include <stdexcept>

void Worker::start(HWND target, Settings initial, HANDLE tickEvent) {
    settings = initial;
    tick = tickEvent;
    wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!wake) throw std::runtime_error("CreateEvent");
    thread = std::thread(&Worker::loop, this, target);
}

void Worker::update(Settings options, Change change) {
    diagnostics::write("settings", "change=%d sensor=%d clock=%d gpu=%s",
                       int(change), int(options.sensor), options.twelve ? 12 : 24, options.gpu ? "manual" : "auto");
    std::lock_guard lock(guard);
    if (settings.sensor != options.sensor || change == Change::Suspend)
        zeroUntil = 0;
    settings = options;
    if (options.sensor != Sensor::Cpu || change == Change::Suspend)
        sampleTime = 0;
    if (change != Change::Apply) {
        reopen = true;
        suspend = change == Change::Suspend;
    }
    SetEvent(wake);
}

void Worker::testZero(bool enable) {
    diagnostics::write("test", "zero=%d duration_ms=10000", int(enable));
    std::lock_guard lock(guard);
    zeroUntil = enable ? GetTickCount64() + 10000 : 0;
    SetEvent(wake);
}

void Worker::submitCpu(int value) {
    std::lock_guard lock(guard);
    if (settings.sensor != Sensor::Cpu) return;
    if (!sampleTime || (value > 0) != (cpuValue > 0)) SetEvent(wake);
    sampleTime = GetTickCount64();
    cpuValue = value;
}

Status Worker::status() {
    std::lock_guard lock(guard);
    return current;
}

void Worker::stop() {
    if (thread.joinable()) {
        {
            std::lock_guard lock(guard);
            done = true;
        }
        SetEvent(wake);
        thread.join();
    }
    if (wake) CloseHandle(wake);
    wake = nullptr;
}

void Worker::loop(HWND target) {
    Panel panel;
    GraphicsSensor gpu;
    CpuSensor cpu;
    Status s;
    Retry retry;
    Sensor last = Sensor::Off;
    std::uint64_t lastGpu = 0;
    ULONGLONG sampleDue = 0, previous = 0;
    for (;;) {
        Settings options;
        bool reset, pause;
        int remote = 0;
        {
            std::lock_guard lock(guard);
            if (done) return;
            options = settings;
            s.sensor = options.sensor;
            s.zeroTest = GetTickCount64() < zeroUntil;
            if (sampleTime && GetTickCount64() - sampleTime < 6500) remote = cpuValue;
            reset = reopen;
            pause = suspend;
            reopen = suspend = false;
        }
        const auto now = GetTickCount64();
        diagnostics::sampleResources();
        // Catch missed power broadcasts, e.g. after a long scheduling gap.
        if (reset || (previous && now - previous > 12000)) {
            diagnostics::write("reconnect", "requested=%d suspend=%d elapsed_ms=%llu",
                               int(reset),int(pause),previous ? now-previous : 0ULL);
            panel.close();
            gpu.close();
            cpu.close();
            retry = {};
            sampleDue = 0;
        }
        previous = now;
        if (pause) {
            // A cancelled suspend may not be followed by a resume notification.
            WaitForSingleObject(wake, 3000);
            continue;
        }
        if (!panel.ready() && now >= retry.due) {
            s.error = panel.connect();
            diagnostics::write("usb.open", "vid=3633 pid=0012 win32=%lu retry_ms=%lu",
                               s.error, s.error ? retry.delay : 0UL);
            if (s.error) retry.failed(now);
        }
        if (options.sensor != last || options.gpu != lastGpu || !panel.ready()) {
            gpu.close();
            cpu.close();
            last = options.sensor;
            lastGpu = options.gpu;
            sampleDue = 0;
            s.celsius = 0;
            s.cpuError = 0;
            s.source[0] = 0;
        }
        if (panel.ready() && (now >= sampleDue || remote)) {
            if (last == Sensor::Cpu) {
                const int value = remote ? remote : cpu.read();
                s.celsius = value > 0 && value <= 125 ? value : 0;
                s.cpuError = s.celsius ? 0 : value;
                wcscpy_s(s.source, CpuSensor::label());
            } else if (last == Sensor::Gpu) {
                s.celsius = gpu.read(options.gpu);
                wcscpy_s(s.source, gpu.name());
            }
            sampleDue = remote ? 0 : now + (s.celsius ? 1900 : 4900);
            diagnostics::write("sensor", "mode=%d celsius=%d cpu_error=%d helper=%d gpu=%s",
                               int(last),s.celsius,s.cpuError,int(remote != 0),options.gpu ? "manual" : "auto");
        }

        SYSTEMTIME wall{};
        GetLocalTime(&wall);
        s.time = {wall.wHour, wall.wMinute, wall.wSecond};
        if (panel.ready()) {
            const auto report = makeReport(s.time, options.twelve, s.zeroTest ? 0 : s.celsius);
            const auto started = GetTickCount64();
            s.error = panel.send(report);
            diagnostics::frame(report);
            diagnostics::write("usb.write", "local=%02d:%02d:%02d format=%d celsius=%d zero_test=%d win32=%lu elapsed_ms=%llu retry_ms=%lu",
                s.time.hour,s.time.minute,s.time.second,options.twelve ? 12 : 24,s.celsius,int(s.zeroTest),
                s.error,GetTickCount64()-started, s.error ? retry.delay : 0UL);
            if (s.error) {
                retry.failed(now);
                s.celsius = 0;
                s.source[0] = 0;
                sampleDue = 0;
            } else retry = {};
        }
        bool notify = false;
        {
            std::lock_guard lock(guard);
            notify = current.sensor != s.sensor || current.error != s.error ||
                     current.cpuError != s.cpuError || current.zeroTest != s.zeroTest ||
                     (current.celsius > 0) != (s.celsius > 0);
            current = s;
        }
        if (tick) SetEvent(tick);
        if (target && (notify || IsWindowVisible(target)))
            PostMessageW(target, WM_CLOCK_TICK, 0, 0);

        SYSTEMTIME after{};
        GetLocalTime(&after);
        DWORD wait = wall.wSecond == after.wSecond ? nextTick(after.wMilliseconds) : 1;
        if (!panel.ready()) {
            const auto retryTick = GetTickCount64();
            wait = retry.due > retryTick ? static_cast<DWORD>(retry.due - retryTick) : 1;
        }
        WaitForSingleObject(wake, wait);
    }
}
