#pragma once

#include "device.h"

namespace gpu {

// Preserve the existing key format for valid PCI addresses. Missing addresses
// and out-of-range values must not alias a real GPU by truncation. An all-zero
// address is also a common placeholder and cannot reliably identify a board.
constexpr std::uint64_t pciKey(unsigned vendor, unsigned device, unsigned bus,
                               unsigned slot, unsigned function) noexcept {
    if (!vendor || vendor >= 0xffff || !device || device >= 0xffff ||
        bus > 255 || slot > 31 || function > 7 || !(bus || slot || function))
        return 0;
    return (std::uint64_t{vendor} << 48) | (std::uint64_t{device} << 32) |
           (bus << 8) | (slot << 3) | function;
}

// The manual menu contains only stable IDs. Windows can expose render and
// display entries for the same board. Prefer the first one with a reading.
inline void addToMenu(CardList& list, const Card& card) noexcept {
    if (!card.key) {
        if (card.celsius) list.automaticOnly = true;
        return;
    }
    for (unsigned i = 0; i < list.count; ++i) {
        if (list.cards[i].key == card.key) {
            if (!list.cards[i].celsius && card.celsius) list.cards[i] = card;
            return;
        }
    }
    if (list.count < _countof(list.cards)) list.cards[list.count++] = card;
}

// During discovery every anonymous adapter competes individually in auto
// mode. Explicit selections require an exact stable identity, even after wake.
inline bool prefer(const Card& card, std::uint64_t requested, bool haveReading,
                   std::uint64_t bytes, std::uint64_t bestBytes) noexcept {
    if (!card.celsius) return false;
    if (requested) return !haveReading && card.key == requested;
    return !haveReading || bytes > bestBytes;
}

} // namespace gpu
