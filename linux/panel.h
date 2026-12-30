#pragma once

#include "../src/clock.h"
#include <cstddef>

// Return zero on success or a positive errno value. No writes in probe().
class LinuxPanel {
public:
    LinuxPanel() = default;
    LinuxPanel(const LinuxPanel&) = delete;
    LinuxPanel& operator=(const LinuxPanel&) = delete;
    ~LinuxPanel() { close(); }
    int probe();
    int send(const Report& report);
    void close() noexcept;
    static bool supportsDescriptor(const std::uint8_t* bytes, std::size_t length) noexcept;
private:
    int fd = -1;
};
