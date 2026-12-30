#include "gpu_selection.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {
void check(bool pass, const char* name) {
    if (!pass) {
        std::fprintf(stderr,"GPU test failed: %s\n",name);
        std::exit(1);
    }
}

constexpr std::uint64_t board(unsigned bus, unsigned slot = 0, unsigned function = 0) {
    return gpu::pciKey(0x10de,0x2c02,bus,slot,function);
}

struct Sample {
    Card card;
    std::uint64_t bytes;
};

int choose(std::initializer_list<Sample> samples, std::uint64_t preferred = 0) {
    int reading = 0;
    std::uint64_t best = 0;
    for (const auto& s : samples) {
        if (gpu::prefer(s.card,preferred,reading != 0,s.bytes,best)) {
            reading = s.card.celsius;
            best = s.bytes;
        }
    }
    return reading;
}
} // namespace

int main() {
    static_assert(board(1) == 0x10de2c0200000100ULL);
    static_assert(board(1) != board(2) && board(1) != board(1,1));
    static_assert(board(1,1) != board(1,1,1) && board(0,2) != 0);
    static_assert(!board(0) && !board(257) && !board(1,32) && !board(1,1,8));
    static_assert(!board(0xffffffff,0xffff,0xffff));
    static_assert(!gpu::pciKey(0,1,1,0,0) && !gpu::pciKey(1,0,1,0,0));
    static_assert(!gpu::pciKey(0x110de,0x2c02,1,0,0));

    Card a{board(1), L"Same model", 48}, b{board(2), L"Same model", 55};
    Card alias{board(1), L"Display alias", 0}, missing{board(3), L"Unavailable", 0};
    Card anonymousA{0, L"Same model", 41}, anonymousB{0, L"Same model", 62};
    constexpr std::uint64_t GiB = 1ULL << 30;

    CardList list;
    gpu::addToMenu(list,anonymousA);
    gpu::addToMenu(list,anonymousB);
    check(list.automaticOnly && list.count == 0,"anonymous boards stay out of manual selection");
    check(choose({{anonymousA,4*GiB},{anonymousB,12*GiB}}) == 62,
          "both anonymous boards compete in automatic mode");
    check(choose({{anonymousB,0}}) == 62,"missing ID, address and memory size");
    check(choose({{anonymousB,12*GiB}},board(2)) == 0,"no implicit replacement");

    gpu::addToMenu(list,alias);
    gpu::addToMenu(list,b);
    gpu::addToMenu(list,a);
    gpu::addToMenu(list,alias);
    check(list.count == 2 && list.cards[0].key == board(1) && list.cards[0].celsius == 48 &&
          list.cards[1].key == board(2),"merge aliases but preserve identical models in different slots");
    check(choose({{alias,0},{b,16*GiB},{a,8*GiB}},board(1)) == 48,
          "match exact board, skipping unreadable alias");
    check(choose({{a,8*GiB},{b,16*GiB},{missing,24*GiB}}) == 55,
          "automatic selection uses available memory and a valid temperature");
    check(choose({{a,8*GiB},{b,16*GiB},{missing,24*GiB}},board(3)) == 0,
          "unreadable selected board never falls back to another card");
    check(choose({{b,16*GiB},{a,8*GiB}},board(1)) == 48,"stable after enumeration order changes");
    check(choose({{a,16*GiB},{b,16*GiB}}) == 48,"deterministic tie");
    check(choose({}) == 0,"no adapters");
    std::puts("GPU selection OK (missing IDs, PCI addresses, aliases, manual and automatic modes)");
}
