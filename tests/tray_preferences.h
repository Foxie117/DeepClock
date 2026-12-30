#pragma once

// Only linked into DeepClockCheck.exe. All state is local to this process.
#include "clock.h"
#include <windows.h>
namespace prefs {
inline bool startup = false;
inline bool en = true;
inline bool autoClose() { return false; }
inline bool saveAutoClose(bool) { return false; }
inline bool logsEnabled() { return false; }
inline bool saveLogging(bool) { return true; }
inline Settings load() { return {}; }
inline bool save(Settings) { return true; }
inline bool useEnglish() { return en; }
inline void saveLanguage(bool value) { en = value; }
inline bool requestCpu() { return false; }
inline void requestCpu(bool, HKEY) {}
inline bool startsWithWindows() { return startup; }
inline bool setStartup(bool enabled) { startup = enabled; return true; }
}
