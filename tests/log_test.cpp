#include "diagnostics.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>

#ifndef DEEPCLOCK_LOG_TEST
#error Build this test and diagnostics.cpp with DEEPCLOCK_LOG_TEST
#endif

namespace {
namespace fs = std::filesystem;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct TestDirectory {
    fs::path root;
    TestDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() / ("deepclock-log-test-" + std::to_string(stamp));
        check(fs::create_directory(root), "could not create a fresh test directory");
    }
    ~TestDirectory() {
        diagnostics::enable(false);
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

std::map<std::string, std::string> snapshot(const fs::path& folder) {
    std::map<std::string, std::string> files;
    for (const auto& entry : fs::directory_iterator(folder)) {
        check(entry.is_regular_file(), "unexpected entry in log directory");
        check(entry.file_size() > 0 && entry.file_size() <= 2048, "file outside test size limit");
        std::ifstream in(entry.path(), std::ios::binary);
        check(in.is_open(), "could not open log");
        std::string contents{std::istreambuf_iterator<char>(in), {}};
        check(contents.size() == entry.file_size() && contents.back() == '\n', "partial record");
        files.emplace(entry.path().filename().string(), contents);
    }
    return files;
}
} // namespace

int main() try {
    namespace log = diagnostics;
    TestDirectory temp;
    const auto folder = temp.root / "logs";
    check(!log::enabled() && log::useTestFolder(folder), "logging must start disabled");
    Report report{0x00, 0x01, 0x0A, 0x10, 0x7F, 0x80, 0xAB, 0xFF};
    report.back() = 0xFE;
    log::write("test", "before enable");
    log::frame(report);
    check(fs::is_empty(temp.root), "disabled logger created files or directories");

    check(log::enable(true) && log::enabled(), "could not enable logging");
    check(!log::useTestFolder(temp.root), "active log directory changed");
    log::frame(report);
    const auto first = snapshot(folder);
    check(first.size() == 1, "unexpected files after enabling");
    std::string expected = "usb.tx 00 01 0A 10 7F 80 AB FF";
    for (std::size_t i = 8; i + 1 < report.size(); ++i) expected += " 00";
    expected += " FE\n";
    check(first.at("deepclock.log").ends_with(expected), "incorrect USB report hex");

    // At 2 KiB the initial session and frame leave space for two records.
    // Each subsequent file holds three. Write enough to evict old backups.
    const std::string payload(600, 'x');
    for (int i = 0; i < 32; ++i) {
        log::write("test", "record %02d %s", i, payload.c_str());
        check(log::enabled(), "logging stopped during rotation");
    }
    const auto rotated = snapshot(folder);
    check(rotated.size() == 3, "expected exactly three log files");
    int number = 23;
    for (const auto* name : {"deepclock.2.log", "deepclock.1.log", "deepclock.log"}) {
        const auto& file = rotated.at(name);
        std::size_t pos = 0;
        for (int i = 0; i < 3; ++i) {
            const auto line = "test record " + std::to_string(number++) + " " + payload + "\n";
            const auto start = file.find(line, pos);
            check(start != std::string::npos, "lost or misordered records after rotation");
            pos = start + line.size();
        }
        check(pos == file.size(), "unexpected trailing data");
    }

    check(log::enable(false) && !log::enabled(), "could not turn off logging");
    const auto stopped = snapshot(folder);
    log::write("test", "after disable");
    log::frame(report);
    check(snapshot(folder) == stopped, "disabled logger changed log files");

    // A regular file in place of a directory fails even as root or administrator.
    check(log::useTestFolder(folder / "deepclock.log" / "invalid"), "cannot set test path");
    check(!log::enable(true) && !log::enabled(), "accepted invalid directory");
    check(snapshot(folder) == stopped, "failed enable damaged previous logs");
    check(log::useTestFolder(folder) && log::enable(true), "could not recover after failure");
    check(log::enable(false), "failed final shutdown");
    std::puts("Logging, USB hex, rotation, opt-out and path error tests passed.");
} catch (const std::exception& e) {
    std::fprintf(stderr, "Log test failed: %s\n", e.what());
    return 1;
}
