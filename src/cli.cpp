#include "cli.h"
#include "version.h"
#include <charconv>
#include <cstdio>
#include <string_view>

namespace cli {
namespace {
using View = std::string_view;

bool parseGpu(Options& o, View id, bool windows) {
    if (id == "auto") return true;
    if (windows) {
        if (id.starts_with("0x") || id.starts_with("0X")) id.remove_prefix(2);
        if (id.empty() || id.size() > 16) return false;
        const auto end = id.data() + id.size();
        const auto [pos, ec] = std::from_chars(id.data(), end, o.settings.gpu, 16);
        if (ec != std::errc{} || pos != end || !o.settings.gpu) return false;
    } else {
        // Full sysfs PCI address, including domain, slot 00..1f and function 0..7.
        if (id.size() != 12 || id[4] != ':' || id[7] != ':' || id[10] != '.' ||
            id[8] > '1' || id[11] > '7') return false;
        for (unsigned i = 0; i < id.size(); ++i) {
            if (i == 4 || i == 7 || i == 10) continue;
            if (View("0123456789abcdefABCDEF").find(id[i]) == View::npos) return false;
        }
    }
    o.gpuId = id;
    for (char& ch : o.gpuId)
        if (ch >= 'A' && ch <= 'F') ch = static_cast<char>(ch - 'A' + 'a');
    return true;
}

std::string quote(View value) {
    constexpr char hex[] = "0123456789abcdef";
    std::string out = "\"";
    for (const char ch : value) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 32) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            if (ch == '"' || ch == '\\') out += '\\';
            out += ch;
        }
    }
    out += '"';
    return out;
}

std::string nullable(View value) { return value.empty() ? "null" : quote(value); }
std::string temp(int c, bool json) {
    if (c < 1 || c > 125) return json ? "null" : "unavailable";
    return std::to_string(c) + (json ? "" : " C");
}

int output(int code, const std::string& line, FILE* stream = stdout) {
    if (std::fprintf(stream, "%s\n", line.c_str()) < 0 || std::fflush(stream)) return Failure;
    return code;
}

std::string help(bool windows) {
    std::string text = "DeepClock " DEEPCLOCK_VERSION " for AK620 DIGITAL PRO\nUsage: ";
    text += windows ? "DeepClockCLI.exe" : "deepclock";
    text += " [MODE] [OPTIONS]\n\n";
    text += windows ? "Default: --headless\n" : "Default: settings window\n";
    text +=
        "  --check       Check panel access and read the selected sensor without writing\n"
        "  --once        Send one update, then exit\n"
        "  --headless    Run until Ctrl+C, retry disconnected devices automatically\n"
        "  --list-gpus   List GPU IDs and available readings without updating the panel\n";
    if (!windows) text += "  --tray        Start the graphical app in the system tray\n";
    text +=
        "  --help        Show help\n"
        "  --version     Show version\n\n"
        "  --sensor gpu|cpu|off   Temperature source (console default: gpu)\n"
        "  --gpu auto|ID          Choose a GPU from --list-gpus ";
    text += windows ? "(hexadecimal ID)\n" : "(PCI address, e.g. 0000:01:00.0)\n";
    text +=
        "  --12h | --24h          Clock format (console default: 24h)\n"
        "  --json                 JSON output, one object per line (implies console)\n"
        "  --log                  Enable diagnostic logging for this run\n\n"
        "No sensor reading or --sensor off sends 0 C. The clock still runs.\n";
    if (windows) text += "CPU readings require PawnIO. The CLI never prompts for elevation.\n";
    text += "Exit: 0 OK, 1 internal error, 2 arguments, 3 panel, 4 sensor, 5 already running.";
    return text;
}
} // namespace

Options parse(int argc, const char* const* argv, bool windows) {
    Options o;
    // Keep diagnostics machine-readable even for errors before --json.
    for (int i = 1; i < argc; ++i) if (View(argv[i]) == "--json") o.json = true;
    o.mode = windows || o.json ? Mode::Headless : Mode::Gui;
    bool hasMode = false;
    for (int i = 1; i < argc && o.error.empty(); ++i) {
        const View arg(argv[i]);
        if (arg == "--json") continue;
        if (arg == "--log") {
            o.log = true;
            continue;
        }
        if (arg == "--12h" || arg == "--24h") {
            if (o.hasFormat) o.error = "Specify the clock format only once";
            o.settings.twelve = arg == "--12h";
            o.hasFormat = true;
            continue;
        }
        if (arg == "--sensor" || arg == "--gpu") {
            if (++i == argc || View(argv[i]).starts_with("--")) {
                o.error = "Missing value for " + std::string(arg);
                break;
            }
            const View value(argv[i]);
            if (arg == "--sensor") {
                if (o.hasSensor) o.error = "Specify --sensor only once";
                else if (value == "gpu") o.settings.sensor = Sensor::Gpu;
                else if (value == "cpu") o.settings.sensor = Sensor::Cpu;
                else if (value == "off") o.settings.sensor = Sensor::Off;
                else o.error = "Expected --sensor gpu, cpu or off";
                o.hasSensor = true;
            } else {
                if (o.hasGpu) o.error = "Specify --gpu only once";
                else if (!parseGpu(o, value, windows))
                    o.error = "Invalid GPU ID. Use auto or an ID from --list-gpus";
                o.hasGpu = true;
            }
            continue;
        }
        if (arg == "--check") o.mode = Mode::Check;
        else if (arg == "--once") o.mode = Mode::Once;
        else if (arg == "--headless") o.mode = Mode::Headless;
        else if (arg == "--list-gpus") o.mode = Mode::ListGpus;
        else if (arg == "--help" || arg == "-h") o.mode = Mode::Help;
        else if (arg == "--version") o.mode = Mode::Version;
        else if (arg == "--tray" && !windows) o.mode = Mode::Tray;
        else {
            o.error = "Unknown option: " + std::string(arg);
            break;
        }
        if (hasMode) o.error = "Specify a single mode";
        hasMode = true;
    }
    if (!o.error.empty()) return o;
    if (o.hasGpu && o.settings.sensor != Sensor::Gpu) o.error = "--gpu requires the GPU sensor";
    else if (o.mode == Mode::Tray && o.json) o.error = "--tray cannot be combined with --json";
    else if (o.mode == Mode::ListGpus && (o.hasFormat || o.hasGpu || o.hasSensor))
        o.error = "--list-gpus does not accept clock or sensor settings";
    if (o.hasGpu) o.hasSensor = true;
    return o;
}

int printError(const Options& o, int code, const std::string& message) {
    if (o.json) return output(code, "{\"code\":" + std::to_string(code) + ",\"error\":" + quote(message) + "}");
    return output(code, "DeepClock: " + message, stderr);
}

int printInfo(const Options& o, bool windows) {
    if (!o.error.empty()) return printError(o, Usage, o.error + ". See --help.");
    if (o.mode == Mode::Version)
        return output(Ok, o.json ? "{\"code\":0,\"version\":\"" DEEPCLOCK_VERSION "\"}" :
                                  "DeepClock " DEEPCLOCK_VERSION);
    auto text = help(windows);
    return output(Ok, o.json ? "{\"code\":0,\"help\":" + quote(text) + "}" : text);
}

int printGpus(const Options& o, const std::vector<Gpu>& cards) {
    std::string text;
    if (o.json) text = "{\"code\":0,\"gpus\":[";
    else if (cards.empty()) text = "No GPUs detected";
    for (std::size_t i = 0; i < cards.size(); ++i) {
        const auto& card = cards[i];
        if (i) text += o.json ? "," : "\n";
        if (o.json) {
            text += "{\"id\":" + nullable(card.id) + ",\"name\":" + quote(card.name) +
                    ",\"celsius\":" + temp(card.celsius, true) + "}";
        } else {
            text += (card.id.empty() ? "auto only" : card.id) + "\t" +
                    card.name + "\t" + temp(card.celsius, false);
        }
    }
    if (o.json) text += "]}";
    return output(Ok, text);
}

int printSample(const Options& o, const Sample& s) {
    const auto sensor = o.settings.sensor;
    const std::string sensorName = sensor == Sensor::Cpu ? "cpu" : sensor == Sensor::Gpu ? "gpu" : "off";
    const bool present = s.panelError.empty();
    const bool wrote = present && o.mode != Mode::Check;
    const bool disabled = sensor == Sensor::Off;
    const int degrees = disabled ? 0 : s.celsius;
    const bool missing = !disabled && (degrees < 1 || degrees > 125);
    const auto code = !present ? PanelUnavailable : missing ? SensorUnavailable : Ok;
    const std::string error = !missing ? "" : s.sensorError.empty() ? "No sensor reading" : s.sensorError;
    char time[40]{};
    std::snprintf(time, sizeof(time), "%02d:%02d:%02d", displayHour(s.time.hour, o.settings.twelve),
                  s.time.minute, s.time.second);
    if (o.json) {
        std::string text = "{\"code\":" + std::to_string(code) + ",\"time\":" + quote(time);
        text += present ? ",\"panel\":true" : ",\"panel\":false";
        text += wrote ? ",\"written\":true" : ",\"written\":false";
        text += ",\"sensor\":" + quote(sensorName) + ",\"celsius\":" + temp(degrees, true) +
                ",\"source\":" + (disabled ? "null" : nullable(s.source)) +
                ",\"panel_error\":" + nullable(s.panelError) + ",\"sensor_error\":" + nullable(error) + "}";
        return output(code, text);
    }
    std::string text = time;
    text += "  Panel: ";
    text += !present ? s.panelError : wrote ? "updated" : "accessible (no write)";
    text += "  Sensor: " + sensorName;
    if (!disabled) {
        text += " " + (missing ? error : temp(degrees, false));
        if (!s.source.empty()) text += " (" + s.source + ")";
    }
    return output(code, text);
}
} // namespace cli
