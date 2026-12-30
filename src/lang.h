#pragma once

// Only the UI thread reads or changes the display language.
inline bool english = false;

inline const wchar_t* tr(const wchar_t* ru, const wchar_t* en) noexcept {
    return english ? en : ru;
}
