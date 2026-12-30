#pragma once

#include "clock.h"
#include <windows.h>
#include <string>

namespace prefs {
inline constexpr wchar_t optionsKey[] = L"Software\\DeepClock\\AK620";
inline constexpr wchar_t startupKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr wchar_t startupName[] = L"DeepClockAK620";

inline bool autoClose(HKEY root = HKEY_CURRENT_USER) {
    DWORD choice{}, size = sizeof(choice);
    return RegGetValueW(root,optionsKey,L"CloseDeepCool",RRF_RT_REG_DWORD,nullptr,&choice,&size)
        == ERROR_SUCCESS && choice == 1;
}

inline bool saveAutoClose(bool on, HKEY root = HKEY_CURRENT_USER) {
    const DWORD value = on;
    return RegSetKeyValueW(root,optionsKey,L"CloseDeepCool",REG_DWORD,&value,sizeof(value)) == ERROR_SUCCESS;
}

inline bool logsEnabled(HKEY root = HKEY_CURRENT_USER) {
    DWORD choice{}, size = sizeof(choice);
    return RegGetValueW(root,optionsKey,L"VerboseLog",RRF_RT_REG_DWORD,nullptr,&choice,&size)
        == ERROR_SUCCESS && choice == 1;
}

inline bool saveLogging(bool on, HKEY root = HKEY_CURRENT_USER) {
    const DWORD value = on;
    return RegSetKeyValueW(root,optionsKey,L"VerboseLog",REG_DWORD,&value,sizeof(value)) == ERROR_SUCCESS;
}

inline bool requestCpu(HKEY root = HKEY_CURRENT_USER) {
    DWORD yes{}, size = sizeof(yes);
    return RegGetValueW(root, optionsKey, L"RequestCpu", RRF_RT_REG_DWORD, nullptr,
                        &yes, &size) == ERROR_SUCCESS && yes == 1;
}

inline bool requestCpu(bool enable, HKEY root) {
    const DWORD yes = enable;
    return RegSetKeyValueW(root, optionsKey, L"RequestCpu", REG_DWORD, &yes, sizeof(yes)) == ERROR_SUCCESS;
}

inline Settings load(HKEY root = HKEY_CURRENT_USER) {
    DWORD bits{}, size = sizeof(bits);
    if (RegGetValueW(root, optionsKey, L"Settings", RRF_RT_REG_DWORD, nullptr,
                     &bits, &size) != ERROR_SUCCESS || bits > 5)
        return {};
    Settings result{static_cast<Sensor>(bits / 2), (bits & 1) != 0};
    size = sizeof(result.gpu);
    RegGetValueW(root,optionsKey,L"Gpu",RRF_RT_REG_QWORD,nullptr,&result.gpu,&size);
    return result;
}

inline bool save(Settings settings, HKEY root = HKEY_CURRENT_USER) {
    const DWORD bits = static_cast<DWORD>(settings.sensor) * 2 + settings.twelve;
    return RegSetKeyValueW(root,optionsKey,L"Gpu",REG_QWORD,&settings.gpu,sizeof(settings.gpu)) == ERROR_SUCCESS &&
           RegSetKeyValueW(root, optionsKey, L"Settings", REG_DWORD, &bits, sizeof(bits)) == ERROR_SUCCESS;
}

inline bool useEnglish() {
    DWORD choice{}, size = sizeof(choice);
    if (RegGetValueW(HKEY_CURRENT_USER, optionsKey, L"English", RRF_RT_REG_DWORD, nullptr,
                     &choice, &size) == ERROR_SUCCESS) return choice != 0;
    return PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_RUSSIAN;
}

inline void saveLanguage(bool en) {
    const DWORD value = en;
    RegSetKeyValueW(HKEY_CURRENT_USER,optionsKey,L"English",REG_DWORD,&value,sizeof(value));
}

inline std::wstring command() {
    wchar_t path[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return {};
    return std::wstring(L"\"") + path + L"\" /tray";
}

inline bool startsWithWindows(HKEY root = HKEY_CURRENT_USER) {
    wchar_t value[MAX_PATH + 16]{};
    DWORD size = sizeof(value);
    return RegGetValueW(root, startupKey, startupName, RRF_RT_REG_SZ,
                        nullptr, value, &size) == ERROR_SUCCESS &&
           *value && !_wcsicmp(value, command().c_str());
}

inline bool setStartup(bool enabled, HKEY root = HKEY_CURRENT_USER) {
    if (!enabled) {
        const auto result = RegDeleteKeyValueW(root, startupKey, startupName);
        return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
    }
    const auto value = command();
    if (value.empty() || value.size() >= MAX_PATH) return false;
    return RegSetKeyValueW(root, startupKey, startupName, REG_SZ, value.c_str(),
                   static_cast<DWORD>((value.size()+1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}
} // namespace prefs
