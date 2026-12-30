#pragma once

#include <windows.h>

inline constexpr wchar_t windowClass[] = L"DeepClock.AK620.Main";
inline constexpr UINT WM_CPU_READING = WM_APP + 2;
inline constexpr wchar_t cookieName[] = L"DeepClock.CpuSession";

int sensorProcess(const wchar_t* args);

class SensorHelper {
public:
    bool launch(HWND parent);
    void stop(HWND parent);
    bool active() const;
    bool accepts(WPARAM id) const { return cookie && cookie == id; }
private:
    DWORD cookie = 0;
    HANDLE child = nullptr;
};
