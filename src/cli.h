#pragma once

#include "clock.h"
#include <string>
#include <vector>

namespace cli {
enum class Mode { Gui, Tray, Check, Once, ListGpus, Headless, Help, Version };
enum ExitCode : int { Ok = 0, Failure = 1, Usage = 2, PanelUnavailable = 3, SensorUnavailable = 4, Busy = 5 };

struct Options {
    Mode mode = Mode::Gui;
    Settings settings{};
    std::string gpuId; // Empty means auto. Windows also uses settings.gpu.
    bool json = false;
    bool log = false;
    bool hasSensor = false, hasFormat = false, hasGpu = false;
    std::string error;
};

struct Gpu {
    std::string id, name;
    int celsius = 0;
};

struct Sample {
    ClockTime time{}; // Local 24-hour time, converted on output.
    int celsius = 0;
    std::string source, panelError, sensorError;
};

Options parse(int argc, const char* const* argv, bool windows = false);
int printInfo(const Options& options, bool windows = false);
int printGpus(const Options& options, const std::vector<Gpu>& cards);
int printSample(const Options& options, const Sample& sample);
int printError(const Options& options, int code, const std::string& message);
} // namespace cli
