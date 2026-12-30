#include "hardware.h"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <dlfcn.h>
#include <fstream>
#include <map>
#include <string_view>
#include <sys/stat.h>

namespace {
namespace fs = std::filesystem;
using Path = fs::path;
using View = std::string_view;

// Each sysfs attribute is a single, short, kernel-generated line.
std::string line(const Path& file) {
    std::ifstream input(file);
    std::string value;
    std::getline(input,value);
    return value;
}

bool numbered(View name, View prefix) {
    return name.starts_with(prefix) && name.size() > prefix.size() &&
           name.find_first_not_of("0123456789",prefix.size()) == View::npos;
}

// Discovery can race PCI removal, driver restarts or resume. Skip unreadable
// entries, then try discovery again on the next sample if no sensor worked.
std::vector<Path> entries(const Path& directory, View prefix, View suffix = {}) {
    std::vector<Path> paths;
    std::error_code ec;
    for (fs::directory_iterator it(directory,ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().string();
        if (name.ends_with(suffix) && numbered(View(name).substr(0,name.size()-suffix.size()),prefix))
            paths.push_back(it->path());
    }
    std::sort(paths.begin(),paths.end());
    return paths;
}

std::string normalizePci(std::string id) {
    if (id.size()!=12 || id[4]!=':' || id[7]!=':' || id[10]!='.') return {};
    for (unsigned i=0; i<id.size(); ++i) {
        if (i==4 || i==7 || i==10) continue;
        const auto ch = static_cast<unsigned char>(id[i]);
        if (!std::isxdigit(ch)) return {};
        id[i] = static_cast<char>(std::tolower(ch));
    }
    if (id[8]>'1' || id[11]>'7') return {};
    return id;
}

std::string pciAddress(const Path& device) {
    std::ifstream uevent(device/"uevent");
    std::string value;
    while (std::getline(uevent,value))
        if (value.starts_with("PCI_SLOT_NAME=")) return normalizePci(value.substr(14));
    std::error_code ec;
    const Path actual = fs::canonical(device,ec);
    if (ec) return {};
    return normalizePci(actual.filename().string());
}

std::string hwmonAddress(const Path& dir) {
    auto id = pciAddress(dir/"device");
    if (id.empty() && dir.parent_path().filename()=="hwmon")
        id = normalizePci(dir.parent_path().parent_path().filename().string());
    return id;
}

struct Channel {
    Path input; // Empty only for NVML.
    std::string id;
    std::string name;
    int priority;
};

std::string vendorName(View vendor) {
    if (vendor=="0x1002" || vendor=="amdgpu") return "AMD";
    if (vendor=="0x8086" || vendor=="i915" || vendor=="xe") return "Intel";
    if (vendor=="0x10de" || vendor=="nouveau" || vendor=="nvidia") return "NVIDIA";
    return {};
}

using Inventory = std::map<std::string,std::string>;

Inventory discoverCards(const Path& root) {
    Inventory inventory;
    for (const auto& entry : entries(root/"class/drm","card")) {
        const auto device = entry/"device";
        const auto id = pciAddress(device);
        const auto vendor = vendorName(line(device/"vendor"));
        if (!id.empty() && !vendor.empty()) inventory[id]=vendor;
    }
    // The proprietary driver can provide NVML even without a DRM card node.
    std::error_code ec;
    for (fs::directory_iterator it(root/"bus/pci/devices",ec), end; !ec && it!=end; it.increment(ec)) {
        const auto& device = it->path();
        const auto id = normalizePci(device.filename().string());
        if (!id.empty() && !inventory.contains(id) && line(device/"class").starts_with("0x03") &&
            line(device/"vendor")=="0x10de") inventory[id]="NVIDIA";
    }
    return inventory;
}

int priority(View chip, View label, bool first) {
    if (chip=="k10temp") {
        if (label=="Tdie") return 0;
        if (label=="Tctl") return 1;
    } else if (chip=="coretemp") {
        if (label.starts_with("Package")) return 0;
    } else {
        if (label=="edge" || label=="GPU" || label=="gpu" || label=="package" ||
            label=="pkg" || label=="Package") return 0;
    }
    // Never use a CCD, individual core, memory or hotspot channel as the die.
    return first && label.empty() ? 2 : -1;
}

std::vector<Channel> discover(const Path& root, Sensor sensor, Inventory& cards) {
    std::vector<Channel> options;
    if (sensor==Sensor::Gpu) cards = discoverCards(root);
    for (const auto& hwmon : entries(root/"class/hwmon","hwmon")) {
        std::error_code ec;
        const auto dir = fs::canonical(hwmon,ec);
        if (ec) continue;
        const auto chip = line(dir/"name");
        std::string id;
        if (sensor==Sensor::Cpu) {
            if (chip!="k10temp" && chip!="coretemp") continue;
        } else {
            const auto vendor = vendorName(chip);
            if (vendor.empty()) continue;
            id = hwmonAddress(dir);
            if (!id.empty()) cards.try_emplace(id,vendor);
        }
        for (const auto& input : entries(dir,"temp","_input")) {
            const auto file = input.filename().string();
            const auto label = line(dir/(file.substr(0,file.size()-5)+"label"));
            const int rank = priority(chip,label,file=="temp1_input");
            if (rank<0) continue;
            auto name = chip + (label.empty() ? "" : " " + label);
            if (!id.empty()) name += " [" + id + "]";
            options.push_back({input,id,name,rank});
        }
    }
    // Prefer a usable hwmon channel to waking another GPU via NVML.
    for (const auto& [id,vendor] : cards)
        if (vendor=="NVIDIA") options.push_back({{},id,vendor+" ["+id+"]",3});
    std::stable_sort(options.begin(),options.end(),[](const Channel& left,const Channel& right) {
        return left.priority < right.priority;
    });
    return options;
}

int readTemperature(const Path& input) {
    const auto text = line(input);
    int milli = 0;
    const auto* end = text.data()+text.size();
    const auto [pos,ec] = std::from_chars(text.data(),end,milli);
    if (ec!=std::errc{} || pos!=end || milli<1000 || milli>125000) return 0;
    return (milli+500)/1000;
}

// Bind only documented NVML entry points. Never use an ordinal to identify
// a specific GPU, as NVIDIA driver indices may change after a restart.
class Nvml {
    using Init = int (*)();
    using Lookup = int (*)(const char*,void**);
    using Temperature = int (*)(void*,unsigned,unsigned*);
    void* library = nullptr;
    Init shutdown = nullptr;
    Temperature temperature = nullptr;
    void* gpu = nullptr;
    bool initialized = false;
public:
    Nvml() = default;
    Nvml(const Nvml&) = delete;
    Nvml& operator=(const Nvml&) = delete;
    ~Nvml() {
        if (initialized) shutdown();
        if (library) dlclose(library);
    }
    bool open(const std::string& id) {
        library=dlopen("libnvidia-ml.so.1",RTLD_NOW | RTLD_LOCAL);
        if (!library) return false;
        auto init=reinterpret_cast<Init>(dlsym(library,"nvmlInit_v2"));
        shutdown=reinterpret_cast<Init>(dlsym(library,"nvmlShutdown"));
        auto lookup=reinterpret_cast<Lookup>(dlsym(library,"nvmlDeviceGetHandleByPciBusId_v2"));
        temperature=reinterpret_cast<Temperature>(dlsym(library,"nvmlDeviceGetTemperature"));
        if (!init || !shutdown || !lookup || !temperature || init()!=0) return false;
        initialized=true;
        return lookup(("0000"+id).c_str(),&gpu)==0 && gpu;
    }
    int read() const {
        unsigned value = 0;
        return temperature(gpu,0,&value)==0 && value>0 && value<=125 ? static_cast<int>(value) : 0;
    }
};
} // namespace

struct LinuxSensors::Active {
    Sensor mode;
    std::string requested;
    Channel source;
    Nvml nvml;
    struct stat identity{};

    int sample() const {
        if (source.input.empty()) return nvml.read();
        // A hwmon index may be reused by an unrelated device after hotplug.
        // Do not keep reading a different sensor at the same path.
        struct stat now{};
        if (::stat(source.input.c_str(),&now) || now.st_dev!=identity.st_dev ||
            now.st_ino!=identity.st_ino) return 0;
        if (!requested.empty() && hwmonAddress(source.input.parent_path())!=requested) return 0;
        return readTemperature(source.input);
    }
};

LinuxSensors::LinuxSensors() : LinuxSensors("/sys") {}
LinuxSensors::LinuxSensors(const Path& sysRoot) : root(sysRoot) {}
LinuxSensors::~LinuxSensors() = default;
void LinuxSensors::reset() { active.reset(); }

LinuxReading LinuxSensors::read(Sensor sensor, const std::string& gpuId) {
    std::string requested;
    if (sensor==Sensor::Gpu && !gpuId.empty()) {
        requested=normalizePci(gpuId);
        if (requested.empty()) {
            reset();
            return {};
        }
    }
    if (active && active->mode==sensor && active->requested==requested) {
        if (const int t = active->sample()) return {t,active->source.name};
    }
    reset();
    if (sensor==Sensor::Off) return {};
    Inventory cards;
    for (const auto& source : discover(root,sensor,cards)) {
        if (!requested.empty() && requested!=source.id) continue;
        auto next = std::make_unique<Active>();
        next->mode=sensor;
        next->requested=requested;
        next->source=source;
        if (source.input.empty()) {
            if (root!="/sys" || !next->nvml.open(source.id)) continue;
        } else if (::stat(source.input.c_str(),&next->identity)) continue;
        if (const int t=next->sample()) {
            active=std::move(next);
            return {t,source.name};
        }
    }
    return {};
}

LinuxSensors::Cards LinuxSensors::cards() { return cards("/sys"); }
LinuxSensors::Cards LinuxSensors::cards(const Path& sysRoot) {
    Inventory devices;
    discover(sysRoot,Sensor::Gpu,devices);
    Cards result;
    for (const auto& [id,vendor] : devices)
        result.emplace_back(id,vendor+" ["+id+"]");
    return result;
}
