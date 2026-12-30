#pragma once

#include <cstdint>
#include <windows.h>

// One owner/thread. Read only the processor temperature through installed PawnIO.
class CpuSensor {
public:
    CpuSensor() = default;
    CpuSensor(const CpuSensor&) = delete;
    CpuSensor& operator=(const CpuSensor&) = delete;
    ~CpuSensor() { close(); }

    // 1..125 °C, -1 access denied, -2 missing PawnIO, -3 unsupported CPU,
    // -4 temporary failure / invalid reading. No UAC or driver setup here.
    int read() noexcept;
    void close() noexcept;

    static const wchar_t* label() noexcept;
    static int decodeIntel(std::uint32_t target, std::uint32_t status) noexcept;
    static int decode(std::uint32_t raw, int offset = 0) noexcept;
    static int modelOffset(unsigned family, const char* brand) noexcept;

private:
    int connect() noexcept;
    using Execute = HRESULT (WINAPI*)(HANDLE, PCSTR, const ULONG64*, SIZE_T,
                                      PULONG64, SIZE_T, PSIZE_T);
    using Close = HRESULT (WINAPI*)(HANDLE);
    HMODULE library = nullptr;
    HANDLE device = nullptr;
    HANDLE pci = nullptr;
    Execute execute = nullptr;
    Close release = nullptr;
    std::uint32_t intelTarget = 0;
};
