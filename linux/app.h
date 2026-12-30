#pragma once

#include "../src/clock.h"
#include <memory>
#include <string>

struct Options {
    Sensor sensor = Sensor::Gpu;
    bool twelve = false;
    bool english = true;
    std::string gpu;
    bool logging = false;
};

struct Live {
    int error = 0;
    int celsius = 0;
    ClockTime time{};
    std::string source;
    bool zeroTest = false;
};

class App {
public:
    App();
    ~App();
    bool acquire(bool show = true);
    void start(const Options& values);
    Options options() const;
    Live live() const;
    bool apply(const Options&);
    bool autostart() const;
    bool setAutostart(bool);
    void reconnect();
    void testZero();
    bool shouldStop() const;
    bool takeShow();
    void waitForChange();
private:
    struct State;
    std::unique_ptr<State> state;
};

int runDesktop(App& app, bool tray, const Options& settings);
