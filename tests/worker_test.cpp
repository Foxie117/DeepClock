// Link only with worker.cpp and user32.lib. The real worker and timer run here,
// but device writes and sensor reads terminate at the test doubles below.
#include "worker.h"
#include "device.h"
#include "cpu.h"
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>

namespace {
constexpr std::uint64_t secondCard = 0x1002000100000200;
std::atomic<int> unavailable{1}, opens{}, closes{}, writes{}, gpuReads{}, cpuReads{};
std::atomic<DWORD> nextFailure{};
std::atomic<int> selectedTemp{62}, lastTemp{-1}, lastSecond{-1};

void check(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "Worker test FAILED: %s (opens=%d, writes=%d, last temperature=%d)\n",
                 message, opens.load(), writes.load(), lastTemp.load());
    std::exit(1);
}

template<typename Predicate>
void expect(const char* message, Predicate ready, ULONGLONG timeout = 3000) {
    const auto start = GetTickCount64();
    while (!ready()) {
        check(GetTickCount64() - start < timeout, message);
        Sleep(15);
    }
    std::printf("OK  %s\n", message);
}
} // namespace

struct Panel::Transfer {};
Panel::Panel() = default;
Panel::~Panel() { close(); }
DWORD Panel::connect() {
    if (unavailable > 0) {
        --unavailable;
        return ERROR_NOT_FOUND;
    }
    ++opens;
    file = reinterpret_cast<HANDLE>(this);
    return ERROR_SUCCESS;
}

void Panel::close() noexcept {
    if (ready()) ++closes;
    file = INVALID_HANDLE_VALUE;
}

DWORD Panel::send(const Report& report) noexcept {
    check(ready(), "write with a closed panel");
    if (const auto error = nextFailure.exchange(ERROR_SUCCESS)) {
        close();
        return error;
    }
    check(report[0] == 0x10 && report[19] == 0x16, "invalid report header or trailer");
    std::uint32_t bits = 0;
    for (int i = 11; i <= 14; ++i) bits = (bits << 8) | report[i];
    const float temp = std::bit_cast<float>(bits);
    check(temp >= 0 && temp <= 125, "invalid temperature on the wire");
    lastTemp = static_cast<int>(temp);
    lastSecond = (report[16] * 256 + report[17]) / 100;
    ++writes;
    return ERROR_SUCCESS;
}

void GraphicsSensor::close() noexcept {}
int GraphicsSensor::read(std::uint64_t key) noexcept {
    ++gpuReads;
    check(!key || key == secondCard, "unexpected GPU key");
    return key ? selectedTemp.load() : 58;
}

void CpuSensor::close() noexcept {}
int CpuSensor::read() noexcept {
    ++cpuReads;
    return -2; // Missing PawnIO.
}
const wchar_t* CpuSensor::label() noexcept { return L"CPU"; }

int main() {
    Settings settings;
    Worker worker;
    worker.start(nullptr, settings);
    const auto offline = [&] { return worker.status().error == ERROR_NOT_FOUND; };
    const auto online = [&] {
        const auto s = worker.status();
        return !s.error && s.celsius == 58 && lastTemp == 58;
    };
    expect("USB absent at startup", offline);
    check(!writes && !gpuReads && !cpuReads, "polled hardware before connecting");
    expect("startup retry connects and sends GPU temperature", online);

    nextFailure = ERROR_TIMEOUT;
    expect("write timeout clears stale status", [&] {
        const auto s = worker.status();
        return s.error == ERROR_TIMEOUT && !s.celsius && !s.source[0];
    });
    expect("automatic reopen after a failed write", online);

    const int closed = closes;
    worker.update(settings, Change::Suspend);
    expect("suspend releases the panel", [&] { return closes > closed; });
    unavailable = 2;
    worker.update(settings, Change::Reopen);
    expect("panel still unavailable at resume", offline);
    expect("late USB device recovers after two retries", online, 6000);

    settings.sensor = Sensor::Cpu;
    worker.update(settings);
    expect("no stale GPU data when PawnIO is missing", [&] {
        const auto s = worker.status();
        return !s.error && s.cpuError == -2 && !s.celsius && lastTemp == 0;
    });
    const int second = lastSecond;
    expect("seconds advance without a CPU reading", [&] { return lastSecond != second; });
    worker.submitCpu(51);
    expect("CPU helper supplies a live reading", [&] {
        const auto s = worker.status();
        return !s.cpuError && s.celsius == 51 && lastTemp == 51;
    });

    settings.sensor = Sensor::Off;
    worker.update(settings);
    expect("Hide clears the temperature", [&] {
        return !worker.status().celsius && lastTemp == 0;
    });
    const int polls = gpuReads + cpuReads;
    const int before = writes;
    worker.submitCpu(74); // Late message from a helper shutting down.
    expect("clock keeps sending in Hide mode", [&] { return writes >= before + 2; }, 4000);
    check(lastTemp == 0 && gpuReads + cpuReads == polls, "Hide polled or displayed a sensor");

    settings.sensor = Sensor::Gpu;
    settings.gpu = secondCard;
    worker.update(settings);
    expect("explicit GPU selection", [&] { return worker.status().celsius == 62 && lastTemp == 62; });

    const auto start = GetTickCount64();
    worker.testZero(true);
    expect("zero test overrides the transmitted value", [&] {
        return worker.status().zeroTest && lastTemp == 0;
    });
    selectedTemp = 64;
    expect("zero test continues to sample the selected GPU", [&] {
        const auto s = worker.status();
        return s.zeroTest && s.celsius == 64 && lastTemp == 0;
    }, 5000);
    expect("zero test restores the latest reading automatically", [&] {
        return !worker.status().zeroTest && lastTemp == 64;
    }, 12500);
    check(GetTickCount64() - start >= 9900, "zero test ended too early");
    worker.testZero(true);
    expect("a second zero test starts", [&] { return worker.status().zeroTest && lastTemp == 0; });
    worker.testZero(false);
    expect("manual cancellation restores the selected GPU", [&] {
        return !worker.status().zeroTest && lastTemp == 64;
    });
    worker.stop();
    check(opens == closes, "unbalanced panel opens and closes");
    std::puts("Worker integration tests passed without physical hardware.");
}
