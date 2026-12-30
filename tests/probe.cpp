#include "device.h"
#include <cstdio>

int wmain(int argc, wchar_t** argv) {
    GraphicsSensor gpu;
    Panel panel;
    const int value = gpu.read();
    const auto status = panel.connect();
    wprintf(L"GPU %ls = %d C; AK620 PRO open status = %lu\n", gpu.name(), value, status);
    if (status) return 1;
    if (argc == 2 && !wcscmp(argv[1], L"--clock")) {
        for (int i = 0; i < 5; ++i) {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            ClockTime time{now.wHour, now.wMinute, now.wSecond};
            const DWORD err = panel.send(makeReport(time, false, gpu.read()));
            wprintf(L"%02d:%02d:%02d write status = %lu\n", time.hour, time.minute, time.second, err);
            if (err) return 2;
            if (i < 4) Sleep(nextTick(now.wMilliseconds));
        }
    }
    return 0;
}
