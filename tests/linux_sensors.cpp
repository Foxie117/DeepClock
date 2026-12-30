#include "../linux/hardware.h"
#include "../linux/panel.h"
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using Path = fs::path;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void put(const Path& file, const std::string& value) {
    fs::create_directories(file.parent_path());
    std::ofstream out(file);
    out << value << '\n';
    check(static_cast<bool>(out),"cannot write fixture");
}

struct FakeSys {
    Path root;
    FakeSys() {
        std::string pattern=(fs::temp_directory_path()/"deepclock-XXXXXX").string();
        const char* created=::mkdtemp(pattern.data());
        check(created!=nullptr,"cannot create fixture");
        root=fs::absolute(created);
    }
    ~FakeSys() {
        std::error_code ec;
        fs::remove_all(root,ec);
    }
    Path gpu(const std::string& index, const std::string& address,
             const std::string& vendor, const std::string& chip) {
        auto pci=root/"devices/pci0000:00"/address;
        auto hwmon=pci/"hwmon"/("hwmon"+index);
        auto card=root/"class/drm"/("card"+index);
        put(pci/"vendor",vendor);
        put(pci/"uevent","PCI_SLOT_NAME="+address);
        put(hwmon/"name",chip);
        fs::create_directories(card);
        fs::create_directories(root/"class/hwmon");
        fs::create_directory_symlink(pci,card/"device");
        fs::create_directory_symlink(pci,hwmon/"device");
        fs::create_directory_symlink(hwmon,root/"class/hwmon"/("hwmon"+index));
        return hwmon;
    }
};

void testCpu() {
    FakeSys sys;
    LinuxSensors reader(sys.root);
    check(!reader.read(Sensor::Cpu).celsius,"missing hwmon");
    const auto hwmon=sys.root/"class/hwmon";
    put(hwmon/"hwmon0/name","acpitz");
    put(hwmon/"hwmon0/temp1_input","85000");
    const auto amd=hwmon/"hwmon1";
    put(amd/"name","k10temp");
    put(amd/"temp1_label","Tctl");
    put(amd/"temp1_input","60120");
    put(amd/"temp2_label","Tdie");
    put(amd/"temp2_input","55500");
    put(amd/"temp3_label","Tccd1");
    put(amd/"temp3_input","70000");
    check(reader.read(Sensor::Cpu).celsius==56,"prefer AMD Tdie and round");
    put(amd/"temp2_input","59720");
    check(reader.read(Sensor::Cpu).celsius==60,"cached path reads fresh values");
    put(amd/"temp2_input","92500x");
    put(amd/"temp1_input","63000");
    check(reader.read(Sensor::Cpu).celsius==63,"invalid Tdie falls back to Tctl");
    put(amd/"temp1_input","126000");
    check(!reader.read(Sensor::Cpu).celsius,"reject out of range, CCD and ACPI");
    fs::remove_all(amd);
    const auto intel=hwmon/"hwmon2";
    put(intel/"name","coretemp");
    put(intel/"temp1_label","Package id 0");
    put(intel/"temp1_input","50000");
    put(intel/"temp2_label","Core 0");
    put(intel/"temp2_input","80000");
    check(reader.read(Sensor::Cpu).celsius==50,"Intel package");
    check(!reader.read(Sensor::Off).celsius,"no temperature in off mode");
    for (const char* bad : {"", "0", "-1", "999999999999999999999999", "50123x"}) {
        put(intel/"temp1_input",bad);
        check(!reader.read(Sensor::Cpu).celsius,"invalid temperatures");
    }
}

void testGpu() {
    FakeSys sys;
    LinuxSensors reader(sys.root);
    const std::string first="0000:01:00.0", second="0000:02:00.0";
    const auto a=sys.gpu("0",first,"0x1002","amdgpu");
    const auto b=sys.gpu("1",second,"0x1002","amdgpu");
    put(a/"temp1_input","80000");
    put(a/"temp1_label","mem");
    put(a/"temp2_input","45000");
    put(a/"temp2_label","edge");
    put(b/"temp1_input","54000");
    put(b/"temp1_label","edge");
    const auto cards=LinuxSensors::cards(sys.root);
    check(cards.size()==2 && cards[0].first==first && cards[1].first==second,"unique PCI addresses");
    check(reader.read(Sensor::Gpu,first).celsius==45,"edge instead of VRAM");
    check(reader.read(Sensor::Gpu,second).celsius==54,"switch by PCI ID");
    check(!reader.read(Sensor::Gpu,"card1").celsius,"DRM numbers are not stable selections");
    check(reader.read(Sensor::Gpu,second).celsius==54,"restore selected card");
    fs::remove(b/"temp1_input");
    check(!reader.read(Sensor::Gpu,second).celsius,"no substitution after unplug");
    check(reader.read(Sensor::Gpu).celsius==45,"automatic fallback");
    put(b/"temp1_input","57000");
    check(reader.read(Sensor::Gpu,second).celsius==57,"sensor rediscovery");
    put(b/"device/uevent","PCI_SLOT_NAME=0000:0a:00.0");
    check(!reader.read(Sensor::Gpu,second).celsius,"cached file now reports a different PCI address");
    check(reader.read(Sensor::Gpu,"0000:0A:00.0").celsius==57,"case-insensitive PCI address");
    put(b/"device/uevent","PCI_SLOT_NAME="+second);
    for (const char* driver : {"i915","xe","nouveau"}) {
        put(b/"name",driver);
        fs::remove(b/"temp1_label");
        reader.reset();
        check(reader.read(Sensor::Gpu,second).celsius==57,"unlabeled temp1 on GPU");
    }
    put(b/"name","xe");
    put(b/"temp1_label","vram");
    put(b/"temp2_label","pkg");
    put(b/"temp2_input","48000");
    reader.reset();
    check(reader.read(Sensor::Gpu,second).celsius==48,"xe package instead of VRAM");
    const auto nv=sys.root/"bus/pci/devices/0000:03:00.0";
    put(nv/"vendor","0x10de");
    put(nv/"class","0x030000");
    check(LinuxSensors::cards(sys.root).size()==3,"NVIDIA without DRM");
    check(!reader.read(Sensor::Gpu,"0000:03:00.0").celsius,"isolated fixture never queries native NVML");
}

void testDescriptor() {
    constexpr std::array<std::uint8_t,16> good{
        0x06,0xff,0x00,0x09,0x01,0xa1,0x01,0x85,0x10,0x75,8,0x95,63,0x91,2,0xc0
    };
    auto accepted=[](const auto& data) {
        return LinuxPanel::supportsDescriptor(data.data(),data.size());
    };
    check(accepted(good),"panel HID descriptor");
    for (unsigned index : {1u,4u,6u,8u,10u,12u,13u,15u}) {
        auto bad=good;
        bad[index]=0;
        check(!accepted(bad),"reject wrong HID collection, report ID, length or missing output");
    }
    for (std::size_t n=0; n<good.size(); ++n)
        check(!LinuxPanel::supportsDescriptor(good.data(),n),"reject truncated descriptors");
}
} // namespace

int main() try {
    testCpu();
    testGpu();
    testDescriptor();
    std::cout << "Linux hwmon, GPU selection and HID descriptor tests passed\n";
} catch (const std::exception& e) {
    std::cerr << "linux_sensors failed: " << e.what() << '\n';
    return 1;
}
