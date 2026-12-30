#include "app.h"
#include "hardware.h"
#include "panel.h"
#include "../src/cli.h"
#include "../src/diagnostics.h"
#include <algorithm>
#include <cerrno>
#include <ctime>
#include <system_error>

namespace {
std::string panelError(int error) {
    switch (error) {
    case 0: return {};
    case EACCES:
    case EPERM: return "Access denied. Check the udev rule for 3633:0012";
    case ENODEV: return "AK620 DIGITAL PRO (3633:0012) not found";
    case EPROTO: return "Unsupported HID descriptor";
    default: return std::generic_category().message(error);
    }
}

int probe(const cli::Options& o) {
    LinuxPanel panel;
    int error = panel.probe();
    LinuxSensors sensors;
    const auto reading = sensors.read(o.settings.sensor, o.gpuId);
    const auto now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    cli::Sample sample{{local.tm_hour, local.tm_min, std::min(local.tm_sec,59)},
                       reading.celsius, reading.source, {}, {}};
    if (!error && o.mode == cli::Mode::Once) {
        const auto report = makeReport(sample.time, o.settings.twelve, sample.celsius);
        error = panel.send(report);
        diagnostics::frame(report);
    }
    diagnostics::write("cli","errno=%d celsius=%d local=%02d:%02d:%02d",
                       error,sample.celsius,sample.time.hour,sample.time.minute,sample.time.second);
    sample.panelError = panelError(error);
    return cli::printSample(o, sample);
}

int run(const cli::Options& o) {
    using cli::Mode;
    if (!o.error.empty() || o.mode == Mode::Help || o.mode == Mode::Version)
        return cli::printInfo(o);
    const bool gui = o.mode == Mode::Gui || o.mode == Mode::Tray;
    App app;
    Options settings = gui ? app.options() : Options{};
    if (o.hasFormat) settings.twelve = o.settings.twelve;
    if (o.hasSensor) settings.sensor = o.settings.sensor;
    if (o.hasGpu) settings.gpu = o.gpuId;
    settings.logging = settings.logging || o.log;
    if (settings.logging && !diagnostics::enable(true)) {
        if (!gui || o.log) return cli::printError(o, cli::Failure, "Cannot open log file");
        settings.logging = false;
    }
    diagnostics::write("start", "linux mode=%d sensor=%d clock=%d gpu=%s",
                       int(o.mode),int(settings.sensor),settings.twelve ? 12 : 24,
                       settings.gpu.empty() ? "auto" : "manual");
    if (o.mode == Mode::ListGpus) {
        LinuxSensors sensors;
        std::vector<cli::Gpu> gpus;
        for (const auto& [id, name] : LinuxSensors::cards()) {
            auto reading = sensors.read(Sensor::Gpu,id);
            gpus.push_back({id,name,reading.celsius});
            diagnostics::write("gpu","index=%zu celsius=%d",gpus.size()-1,reading.celsius);
        }
        return cli::printGpus(o,gpus);
    }
    if (o.mode == Mode::Check) return probe(o);
    if (!app.acquire(gui)) {
        if (errno == EADDRINUSE)
            return cli::printError(o, cli::Busy, "DeepClock is already running. Exit it before writing");
        return cli::printError(o, cli::Failure, "Cannot acquire the display lock");
    }
    if (o.mode == Mode::Once) return probe(o);
    if (gui) {
        if (runDesktop(app, o.mode == Mode::Tray, settings) < 0)
            return cli::printError(o, cli::Failure, "GTK 3 or graphical session unavailable. Use --headless");
        return cli::Ok;
    }
    app.start(settings);
    Live last;
    bool first = true;
    while (!app.shouldStop()) {
        app.waitForChange();
        if (app.shouldStop()) break;
        const auto s = app.live();
        if (!o.json && !first && last.error == s.error && (last.celsius > 0) == (s.celsius > 0)) continue;
        last = s;
        first = false;
        if (cli::printSample(o,{s.time,s.celsius,s.source,panelError(s.error),{}}) == cli::Failure)
            return cli::Failure;
    }
    return cli::Ok;
}
} // namespace

int main(int argc, char** argv) {
    cli::Options options;
    try {
        options = cli::parse(argc, argv);
        const int result = run(options);
        diagnostics::write("exit","code=%d",result);
        diagnostics::enable(false);
        return result;
    } catch (...) {
        return cli::printError(options,cli::Failure,"Could not run DeepClock");
    }
}
