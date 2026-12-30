#pragma once

#include <windows.h>
#include <atomic>
#include <vector>

namespace deepcool {
enum class Result { Clear, Detected, Unverified, NoWindow, Requested, StillRunning, Blocked, Failed };
const char* description(Result result) noexcept;

// Use a single scanner from serialized background work. Hold no handles between scans.
class Scanner {
    struct Entry {
        DWORD pid;
        FILETIME created;
        bool verified;
        bool attempted;
    };
    std::vector<Entry> previous;
public:
    Result scan(const std::atomic_bool& automatic) noexcept;
};
}
