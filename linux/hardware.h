#pragma once

#include "../src/clock.h"
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct LinuxReading {
    int celsius = 0;
    std::string source;
};

class LinuxSensors {
public:
    LinuxSensors();
    explicit LinuxSensors(const std::filesystem::path& sysRoot);
    ~LinuxSensors();
    LinuxSensors(const LinuxSensors&) = delete;
    LinuxSensors& operator=(const LinuxSensors&) = delete;

    LinuxReading read(Sensor sensor, const std::string& gpuId = {});
    void reset();
    using Cards = std::vector<std::pair<std::string,std::string>>;
    static Cards cards();
    static Cards cards(const std::filesystem::path& sysRoot);
private:
    struct Active;
    std::filesystem::path root;
    std::unique_ptr<Active> active;
};
