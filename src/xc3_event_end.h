// SPDX-License-Identifier: GPL-3.0-or-later
// Events that stay on their last picture. The event player (main+0x394e60) adds the frame's step to the event's time, and two checks wait
// until that time, plus 0.001 s, has passed the event's end plus 1/30 s:
//   main+0x399748   the loop that plays the tracks (main+0x399540)
//   main+0x399904   the last check of a frame (main+0x3998c0)
// Every frame first sets the time back to the end (main+0x395760), so one step has to cover the whole 1/30 s. The Switch 1 version always
// steps that much. At 60 fps and more a step does not, and the event waits until one frame happens to take that long.
// Here the margin is the event's own step (player+0x58) when that is shorter. A paused event (step 0) keeps waiting, as before.
//
// Cause and remedy found by imforever89-create for the Switch 1 version, from jmars125/xc3-recomp (MIT, commit d4ab360).
// [xc3] event_end = false puts the game's own margin back.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

#include "nxrt/abi.h"
#include "nxrt/config.h"
#include "nxrt/hooks.h"
#include "nxrt/log.h"

namespace xc3::event_end {

// `step`: false for a NaN, 0 and less.
constexpr float margin(float original, float step) { return step > 0 && step < original ? step : original; }

constexpr float kMargin = 1.0f / 30;
constexpr float kTolerance = 0.001f;
constexpr bool ends(float end, float step) { return end + step + kTolerance >= end + margin(kMargin, step); }
static_assert(ends(12.5f, 1.0f / 30) && ends(12.5f, 1.0f / 60) && ends(12.5f, 1.0f / 90) && ends(12.5f, 1.0f / 120) && ends(300.0f, 1.0f / 120));
static_assert(margin(kMargin, 0) == kMargin && margin(kMargin, -1) == kMargin && margin(kMargin, 1.0f / 15) == kMargin);

// About to add s1, the margin, to s0, the event's end. x20 (tracks) or x19 (last check) = the player.
inline void apply(::Ctx* c, uint64_t player) {
    float step;
    std::memcpy(&step, reinterpret_cast<const void*>(player + 0x58), 4);
    c->v[1].f[0] = margin(c->v[1].f[0], step);
}

inline void on_tracks(::Ctx* c, uint64_t, void*) { apply(c, c->x[20]); }
inline void on_last_check(::Ctx* c, uint64_t, void*) { apply(c, c->x[19]); }

inline void install(uint64_t main_base) {
    if (!nxrt::config_get_bool("xc3", "event_end", true)) {
        NXLOG_I("xc3", "event end: the game's own margin ([xc3] event_end = false)");
        return;
    }
    nxrt::hook_add_inline(main_base + 0x399748, on_tracks);
    nxrt::hook_add_inline(main_base + 0x399904, on_last_check);
}

}  // namespace xc3::event_end
