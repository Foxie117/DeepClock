#pragma once

#include "clock.h"
#include <windows.h>
#include <mutex>
#include <thread>

constexpr UINT WM_CLOCK_TICK = WM_APP + 1;

struct Status {
    Sensor sensor = Sensor::Gpu;
    DWORD error = ERROR_IO_PENDING;
    ClockTime time{};
    int celsius = 0;
    int cpuError = 0;
    bool zeroTest = false;
    wchar_t source[128]{};
};

// Keep trying after resume even if the device takes longer than Windows to wake.
struct Retry {
    ULONGLONG due = 0;
    DWORD delay = 1000;
    void failed(ULONGLONG now) noexcept {
        due = now + delay;
        delay = delay < 8000 ? delay * 2 : 8000;
    }
};

enum class Change { Apply, Reopen, Suspend };

class Worker {
public:
    void start(HWND target, Settings initial, HANDLE tickEvent = nullptr);
    void update(Settings options, Change change = Change::Apply);
    void submitCpu(int value);
    void testZero(bool enable);
    Status status();
    void stop();
    ~Worker() { stop(); }
private:
    void loop(HWND target);
    std::mutex guard;
    Settings settings{};
    Status current{};
    bool done = false;
    bool reopen = false;
    bool suspend = false;
    ULONGLONG sampleTime = 0;
    int cpuValue = 0;
    ULONGLONG zeroUntil = 0;
    HANDLE wake = nullptr;
    HANDLE tick = nullptr; // Optional borrowed event, owned by console caller.
    std::thread thread;
};
