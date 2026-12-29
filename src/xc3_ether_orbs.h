// SPDX-License-Identifier: GPL-3.0-or-later
// A crash of the original game while collecting ether: main+0x521c60 adds an orb to a list of 8 (0x30 bytes each from +0x10, their number at
// +0x190) without looking whether it is full. A ninth is written over the number, and from then on the game walks memory past the list and
// writes to what it takes for orbs. Here the newest orb ends early and the new one takes its place.
// The fault was found and described by jmars125/xc3-recomp (MIT), in version 2.2.1 of the game.
//   main+0x521d94    x19 = the list, x8 = the number of orbs, which is about to pick the place of the new one.
#pragma once
#include <cstdint>
#include <cstring>

#include "nxrt/abi.h"
#include "nxrt/hooks.h"
#include "nxrt/log.h"

namespace xc3::ether_orbs {

inline constexpr uint64_t kMost = 8, kFirst = 0x10, kSize = 0x30, kNumber = 0x190;

// Makes room in a full list. True when it was full.
inline bool make_room(uint8_t* list) {
    uint64_t n;
    std::memcpy(&n, list + kNumber, 8);
    if (n < kMost) return false;
    uint8_t* const last = list + kFirst + (kMost - 1) * kSize;
    uint64_t effect;
    std::memcpy(&effect, last, 8);
    if (effect) {   // as main+0x392070 lets go of one: it may end (2), nobody holds it (8)
        uint8_t* const state = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(effect)) + 0x87;
        *state = static_cast<uint8_t>((*state | 2) & ~8);
    }
    std::memset(last, 0, 8);
    n = kMost - 1;
    std::memcpy(list + kNumber, &n, 8);
    return true;
}
inline void on_add(::Ctx* c, uint64_t, void*) {
    if (!make_room(reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(c->x[19])))) return;
    c->x[8] = kMost - 1;
    NXLOG_I("xc3", "more than %llu ether orbs at once: the newest one ended early", static_cast<unsigned long long>(kMost));
}

inline void install(uint64_t main_base) { nxrt::hook_add_inline(main_base + 0x521d94, on_add); }

}  // namespace xc3::ether_orbs
