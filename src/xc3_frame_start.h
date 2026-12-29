// SPDX-License-Identifier: GPL-3.0-or-later
// Where a frame of the game starts, on its main thread. main+0x1443300 is the framework's frame wait: once per loop it waits until a frame's
// time has passed since the last one. After it the game reads its input and steps, so play mode's frame tick goes there: with a low latency
// mode on, it holds the frame until the earlier ones are far enough along and tells the driver (Anti-Lag, Reflex) that the input is read now.
// With low latency off the tick waits for nothing ([latency] pace = present, set in xc3_boot.cpp: the frame limiter stays in the present).
#pragma once
#include <cstdint>

#include "nxrt/abi.h"
#include "nxrt/hooks.h"
#include "nxrt/play.h"

namespace xc3::frame_start {

inline int on_frame_wait(::Ctx* c, uint64_t addr, void*) {
    static thread_local bool inside = false;
    if (inside) return 0;     // the call below: run the game's own wait
    inside = true;
    call_indirect(c, addr);
    inside = false;
    nxrt::play::frame_boundary_tick();
    return 1;
}

inline void install(uint64_t main_base) { nxrt::hook_add_entry(main_base + 0x1443300, on_frame_wait); }

}  // namespace xc3::frame_start
