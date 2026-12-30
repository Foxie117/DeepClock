#pragma once

#include <array>
#include <bit>
#include <cstdint>

enum class Sensor : unsigned { Gpu, Cpu, Off };

struct Settings {
    Sensor sensor = Sensor::Gpu;
    bool twelve = false;
    std::uint64_t gpu = 0;  // 0 selects the best available adapter.
};

struct ClockTime {
    int hour;
    int minute;
    int second;
};

constexpr int displayHour(int hour, bool twelve) noexcept {
    return twelve ? (hour + 11) % 12 + 1 : hour;
}

// AK620 DIGITAL PRO, USB 3633:0012. Output report includes the HID report ID.
// See https://github.com/Nortank12/deepcool-digital-linux/issues/31
using Report = std::array<std::uint8_t, 64>;
constexpr Report makeReport(ClockTime time, bool twelve, int celsius) noexcept {
    Report data{0x10, 0x68, 0x01, 0x04, 0x0d, 0x01, 0x02, 0x08};
    data[9] = static_cast<std::uint8_t>(time.minute);  // Watts, big-endian.
    // Byte 10 = Celsius. Firmware has no known separate blanking flag.
    const auto temp = std::bit_cast<std::uint32_t>(
        static_cast<float>(celsius > 0 && celsius <= 125 ? celsius : 0));
    for (int i = 0; i < 4; ++i)
        data[11 + i] = static_cast<std::uint8_t>(temp >> (24 - 8 * i));
    data[15] = static_cast<std::uint8_t>(displayHour(time.hour, twelve));
    const auto mhz = time.second * 100; // Displayed in GHz with one decimal place.
    data[16] = static_cast<std::uint8_t>(mhz >> 8);
    data[17] = static_cast<std::uint8_t>(mhz);
    for (int i = 1; i <= 17; ++i)
        data[18] = static_cast<std::uint8_t>(data[18] + data[i]);
    data[19] = 0x16;
    return data;
}

constexpr unsigned nextTick(unsigned milliseconds) noexcept {
    // Target just after the boundary. Re-sync to wall time on every wakeup.
    return 1000 - milliseconds + 3;
}
