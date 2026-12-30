#pragma once

#include "clock.h"
#include <filesystem>

namespace diagnostics {
bool enable(bool on) noexcept;
bool enabled() noexcept;
void write(const char* topic, const char* format, ...) noexcept;
void frame(const Report& report) noexcept;
void sampleResources() noexcept;
std::filesystem::path folder();
#ifdef DEEPCLOCK_LOG_TEST
bool useTestFolder(const std::filesystem::path& path) noexcept;
#endif
}
