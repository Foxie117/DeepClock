#include "../src/cpu.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace {
void check(bool passed, const char* message) {
    if (!passed) {
        std::fprintf(stderr, "cpu_test failed: %s\n", message);
        std::exit(1);
    }
}
}

int main(int argc, char** argv) {
    check(FindResourceW(nullptr, MAKEINTRESOURCEW(201), RT_RCDATA) != nullptr,
          "embedded AMDFamily17 module");
    check(FindResourceW(nullptr, MAKEINTRESOURCEW(203), RT_RCDATA) != nullptr,
          "embedded IntelMSR module");
    check(CpuSensor::label() && *CpuSensor::label(), "CPU display label");
    constexpr unsigned range = 1u << 19;
    constexpr unsigned tj = 3u << 16;
    constexpr unsigned raw = (73u * 8) << 21;
    check(CpuSensor::decode(raw) == 73, "Tctl");
    check(CpuSensor::decode(raw | range) == 24, "RangeSel");
    check(CpuSensor::decode(raw | tj) == 24, "TjSel");
    check(CpuSensor::decode(raw | tj | range) == 24, "shift once");
    check(CpuSensor::decode(raw | (1u << 16)) == 73, "TjSel bit 0");
    check(CpuSensor::decode(raw | (2u << 16)) == 73, "TjSel bit 1");
    check(CpuSensor::decode(raw | range, 20) == 4, "Tdie correction");
    check(CpuSensor::decode(0) == -4, "no data");
    check(CpuSensor::decode(0xffffffff) == -4, "no PCI response");
    check(CpuSensor::decode(range) == -4, "negative reading");
    check(CpuSensor::decode(1001u << 21) == -4, "above range");
    for (unsigned i = 8; i <= 1000; ++i) {
        int expected = static_cast<int>((i + 4) / 8);
        check(CpuSensor::decode(i << 21) == expected, "normal range and rounding");
        check(CpuSensor::decode(((i + 392) << 21) | range) == expected, "shifted range");
    }

    check(CpuSensor::modelOffset(0x17, "AMD Ryzen 5 1600X") == 20, "1600X");
    check(CpuSensor::modelOffset(0x17, "AMD Ryzen 7 1700X") == 20, "1700X");
    check(CpuSensor::modelOffset(0x17, "AMD Ryzen 7 1800X") == 20, "1800X");
    check(CpuSensor::modelOffset(0x17, "AMD Ryzen 7 2700X") == 10, "2700X");
    check(CpuSensor::modelOffset(0x17, "AMD Ryzen Threadripper 1950X") == 27, "1950X");
    check(CpuSensor::modelOffset(0x17, "AMD Ryzen Threadripper 2990WX") == 27, "2990WX");
    check(CpuSensor::modelOffset(0x17, "AMD Ryzen 7 3700X") == 0, "3700X");
    check(CpuSensor::modelOffset(0x1a, "AMD Ryzen 7 9800X3D") == 0, "9800X3D");

    constexpr unsigned valid = 1u << 31;
    constexpr unsigned target = 100u << 16;
    constexpr unsigned status = valid | (55u << 16);
    check(CpuSensor::decodeIntel(target, status) == 45, "Intel CPU package");
    check(CpuSensor::decodeIntel(target | (9u << 24), status | 0x20u) == 45, "ignore unrelated bits");
    check(CpuSensor::decodeIntel(target, valid) == 100, "zero distance to TjMax");
    check(CpuSensor::decodeIntel(target, status & ~valid) == -4, "invalid digital readout");
    check(CpuSensor::decodeIntel(0, status) == -4, "absent Intel target");
    check(CpuSensor::decodeIntel(255u << 16, status) == -4, "bad Intel target");
    check(CpuSensor::decodeIntel(target, valid | target) == -4, "zero degrees");
    check(CpuSensor::decodeIntel(target, 0xffffffff) == -4, "invalid package status");
    for (unsigned limit = 40; limit <= 125; ++limit) {
        for (unsigned dist = 0; dist < limit; ++dist) {
            check(CpuSensor::decodeIntel(limit << 16, valid | (dist << 16)) ==
                  static_cast<int>(limit - dist), "Intel package range");
        }
    }
    std::puts("Ryzen and Intel package temperature decoders OK");

    // Explicit, optional integration test with current user permissions only.
    if (argc == 2 && std::strcmp(argv[1], "--probe") == 0) {
        CpuSensor sensor;
        int first = sensor.read();
        sensor.close();
        sensor.close();
        int second = sensor.read();
        std::printf("PawnIO before/after reopen: %d / %d\n", first, second);
        return (first < 1 || second < 1) ? 1 : 0;
    }
}
