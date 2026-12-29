// SPDX-License-Identifier: GPL-3.0-or-later
// [xc3] shadow_resolution: how many times wider and higher than in the game (1024 x 1024) the sun's shadow maps are, 1 to 3. Read once, when
// the game lays out the memory of its render targets, so a change applies the next time it starts.
//
//   main+0x108de48   the layout asks for the memory size of one map (w2, w3 = 1024). There are 31 of them in the pool: 9 frames of 3 distances,
//                    3 for the shadow mask and a spare; all offsets, and the size of the pool, follow from this one.
//   main+0x1083da8, 0x1083ea0, 0x1083fa0   once per frame and distance: w9 = the size the scene's parameters ask for (4 x 256). When it
//                    differs from the map's, the game makes the maps anew; everything that draws or reads them takes the size from there.
//
// The pool is 2.1 GB in the game; 2x adds 0.4, 3x adds 1.0. It comes from the game's main heap, which grows until the process has used its
// 10.5 GiB; the most seen in play was 7.6.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cmath>

#include "nxrt/abi.h"
#include "nxrt/config.h"
#include "nxrt/hooks.h"
#include "nxrt/log.h"

namespace xc3::shadow_resolution {

inline constexpr uint32_t kGameSize = 1024;
inline constexpr uint32_t kMost = 3;        // the pool's offsets are 32 bits wide

inline uint32_t factor(double v) { return std::isfinite(v) ? static_cast<uint32_t>(std::clamp(v, 1.0, static_cast<double>(kMost))) : 1u; }
inline uint32_t factor() {
    static const uint32_t f = factor(nxrt::config_get_double("xc3", "shadow_resolution", 2.0));
    return f;
}

inline void map_memory(::Ctx* c, uint64_t, void*) {
    if (static_cast<uint32_t>(c->x[2]) != kGameSize || static_cast<uint32_t>(c->x[3]) != kGameSize) return;
    c->x[2] = c->x[3] = kGameSize * factor();
    NXLOG_I("xc3", "shadow maps: %u x %u", kGameSize * factor(), kGameSize * factor());
}
// Never more than the memory was laid out for, whatever a scene asks for.
inline void map_size(::Ctx* c, uint64_t, void*) {
    const uint32_t size = static_cast<uint32_t>(c->x[9]);
    if (size && size <= kGameSize) c->x[9] = size * factor();
}

inline void install(uint64_t main_base) {
    if (factor() == 1) return;
    nxrt::hook_add_inline(main_base + 0x108de48, map_memory);
    for (const uint32_t at : {0x1083da8u, 0x1083ea0u, 0x1083fa0u}) nxrt::hook_add_inline(main_base + at, map_size);
}

}  // namespace xc3::shadow_resolution
