#include "cli.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {
using Args = std::initializer_list<const char*>;
cli::Options parse(Args args, bool windows = false) {
    std::vector<const char*> argv{"deepclock"};
    argv.insert(argv.end(), args);
    return cli::parse(static_cast<int>(argv.size()), argv.data(), windows);
}

void check(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "CLI test failed: %s\n", message);
        std::exit(1);
    }
}

void reject(Args args, bool windows = false) {
    if (!parse(args, windows).error.empty()) return;
    std::fprintf(stderr, "Expected rejection:");
    for (auto arg : args) std::fprintf(stderr, " %s", arg);
    std::exit(1);
}
}

int main() {
    using cli::Mode;
    const auto linuxDefault = parse({});
    check(linuxDefault.mode == Mode::Gui && !linuxDefault.log && !linuxDefault.hasSensor &&
          !linuxDefault.hasFormat && !linuxDefault.hasGpu, "Linux defaults");
    const auto winDefault = parse({}, true);
    check(winDefault.mode == Mode::Headless && winDefault.settings.sensor == Sensor::Gpu &&
          !winDefault.settings.twelve && !winDefault.json && !winDefault.log, "Windows defaults");
    check(parse({"--tray", "--log"}).mode == Mode::Tray, "tray");
    check(parse({"--log"}).mode == Mode::Gui, "log alone preserves Linux GUI");
    check(parse({"--json"}).mode == Mode::Headless, "JSON implies console");

    for (const bool win : {false,true}) {
        const auto run = parse({"--12h","--log","--json","--headless","--sensor","cpu"}, win);
        check(run.mode == Mode::Headless && run.settings.sensor == Sensor::Cpu &&
              run.hasSensor && run.hasFormat && run.settings.twelve && run.json && run.log &&
              run.error.empty(), "headless CPU");
        const auto once = parse({"--once","--sensor","off","--24h"},win);
        check(once.mode == Mode::Once && !once.settings.twelve && once.hasFormat &&
              once.settings.sensor == Sensor::Off && once.error.empty(), "one frame, temperature off");
        const auto gpu = parse({"--gpu","auto","--check","--sensor","gpu"},win);
        check(gpu.mode == Mode::Check && gpu.hasGpu && gpu.hasSensor && gpu.gpuId.empty() &&
              !gpu.settings.gpu && gpu.error.empty(), "GPU auto override");
        check(parse({"--list-gpus","--json"},win).mode == Mode::ListGpus, "list GPUs");
        check(parse({"--version","--json"},win).mode == Mode::Version, "version");
        check(parse({"--help"},win).mode == Mode::Help, "help");
        const auto bad = parse({"--unknown","--json"},win);
        check(!bad.error.empty() && bad.json, "JSON errors independent of flag order");
        reject({"--gpu"},win);
        reject({"--sensor","--once"},win);
        reject({"--sensor","unknown"},win);
        reject({"--sensor","cpu","--gpu","auto"},win);
        reject({"--gpu","auto","--sensor","off"},win);
        reject({"--gpu","auto","--gpu","auto"},win);
        reject({"--sensor","gpu","--sensor","off"},win);
        reject({"--check","--once"},win);
        reject({"--check","--headless"},win);
        reject({"--list-gpus","--12h"},win);
        reject({"--12h","--24h"},win);
        reject({"--log","on"},win);
    }
    const auto pci = parse({"--gpu","FABC:0F:1C.7"});
    check(pci.gpuId == "fabc:0f:1c.7" && pci.hasSensor && pci.error.empty(), "PCI address");
    const auto id = parse({"--gpu","0x10DE2C0200000100"},true);
    check(id.gpuId == "10de2c0200000100" && id.settings.gpu == 0x10de2c0200000100ULL &&
          id.error.empty(), "Windows hex GPU ID");
    reject({"--tray","--json"});
    reject({"--tray"},true);
    for (const auto* invalid : {"0","0x","-1","12g","10000000000000000","0000:01:00.0"})
        reject({"--gpu",invalid},true);
    for (const auto* invalid : {"","0","0000:0X:00.0","0000:00:20.0","0000:00:10.8","01:00.0",
                                "0000:01:00.0x","/tmp/gpu","10de2c0200000100"})
        reject({"--gpu",invalid});

    // Exercise JSON escaping and error precedence without touching a device.
    auto options = parse({"--json","--check","--12h"});
    cli::Sample sample{{23,45,59},52,"GPU \"name\"\\slot\n",{},{}};
    check(cli::printSample(options,sample) == 0,"valid check");
    check(cli::printGpus(options,{{"abc","Name\tA",52},{"","unknown",0}}) == 0,"list");
    sample.celsius = 0;
    options.mode = Mode::Once;
    check(cli::printSample(options,sample) == 4,"missing sensor, write succeeds");
    sample.panelError = "USB unavailable";
    check(cli::printSample(options,sample) == 3,"panel error has priority");
    options.settings.sensor = Sensor::Off;
    sample.panelError.clear();
    check(cli::printSample(options,sample) == 0,"off never requires a sensor");
    std::puts("CLI mode, option, adapter ID and exit code tests passed.");
}
