#pragma once

#include "clock.h"
#include <windows.h>
#include <memory>

class Panel {
public:
    Panel();
    Panel(const Panel&) = delete;
    Panel& operator=(const Panel&) = delete;
    ~Panel();
    DWORD connect();
    void close() noexcept;
    bool ready() const noexcept { return file != INVALID_HANDLE_VALUE; }
    DWORD send(const Report& report) noexcept;
private:
    HANDLE file = INVALID_HANDLE_VALUE;
    struct Transfer;
    std::unique_ptr<Transfer> transfer;
};

struct Card {
    // Zero indicates a readable adapter that cannot be persisted unambiguously.
    std::uint64_t key = 0;
    wchar_t name[128]{};
    int celsius = 0;
};

struct CardList {
    Card cards[16]{};
    unsigned count = 0;
    bool automaticOnly = false;
};

class GraphicsSensor {
public:
    GraphicsSensor() = default;
    GraphicsSensor(const GraphicsSensor&) = delete;
    GraphicsSensor& operator=(const GraphicsSensor&) = delete;
    ~GraphicsSensor() { close(); }
    static CardList list() noexcept;
    int read(std::uint64_t preferred = 0) noexcept;
    void close() noexcept;
    const wchar_t* name() const noexcept { return description; }
private:
    UINT adapter = 0;
    std::uint64_t selected = 0;
    wchar_t description[128]{};
};
