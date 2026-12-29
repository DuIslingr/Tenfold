// SPDX-License-Identifier: GPL-3.0-or-later
// Frame rates above 60. The Switch 2 Edition runs at 60 (or 30) and takes that from three places, which must agree:
//   main+0x1455cc0  the display's refresh period, 1/60 s (vtable slot +0xc8 of the graphics object). The main loop's frame wait lasts
//                   interval x period (the interval is 1 at 60 fps and 2 at 30), and the length of a nominal frame is the same product.
//   main+0x10cc4    the frame step: rate = 60 / interval, nominal step = 1 / rate. The game moves by the time that really passed, kept
//                   between the nominal step and 1/15 s, so a rate that is not reached still plays at the right speed.
//   main+0x1b089a0  the rate as a number, 30 or 60. Its ~100 readers ask "30 or more?" or divide by it.
//   main+0x10d08    the same step in the cutscenes made for it (event kinds 2 and 3): always the nominal one, however long the frame took.
//                   At 60 that costs nothing, but a PC that makes 95 frames of a wanted 120 played them at 0.8 of the speed, behind their sound.
//                   Above 60 the step follows the time that passed; at a held rate it stays the nominal one.
// The menus have their own copy of the frame step (main+0x1149600) with the 1/60 written into it: above 60 fps they would run too fast.
//
// At any rate, 60 too:
//   main+0xff7604 (s1), 0xff76e0 (s1), 0xff7d34 (s0)   the light changes to a new place's over some seconds: 1 / what is left, the part to go in
//                   this frame. What is left counts time (renderer+0x4adc) and the part counts frames, so the change jumps and then creeps.
//
// The rate follows the settings menu's frame limit ([display] fps_limit) while the game runs: a limit up to 60 leaves the game at 60, one
// above it gives 90 or 120. It changes at the frame step only, on the game's main thread, so every part of a frame sees the same one.
// [play] max_fps is the highest rate (game::Info::max_fps: 120); 60 leaves the game as it was.
#pragma once
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "nxrt/abi.h"
#include "nxrt/config.h"
#include "nxrt/frame_limiter.h"
#include "nxrt/game.h"
#include "nxrt/hooks.h"
#include "nxrt/log.h"
#include "nxrt/monolith/frame_rate.h"
#include "nxrt/play.h"
#include "nxrt/services_api.h"
#include "xc3_waits.h"

namespace xc3::frame_rate {

// The game's rate for a frame limit (0 = none). 30 divides all three, which the menus' scrolling needs (rate / 30 as a whole number).
constexpr int rate_for_limit(double limit, int top) {
    int want = 120;
    if (limit > 0 && limit <= 60.5) want = 60;
    else if (limit > 0 && limit <= 90.5) want = 90;
    if (top < 90) return 60;
    return top < 120 && want > 90 ? 90 : want;
}

inline std::atomic<int> g_rate{60};
inline uint64_t g_rate_var = 0;

inline float step() { return 1.0f / static_cast<float>(g_rate.load(std::memory_order_relaxed)); }

// Entry of main+0x1455cc0: the refresh period (s0).
inline int on_period(::Ctx* c, uint64_t, void*) {
    c->v[0].d[0] = 0;
    c->v[0].d[1] = 0;
    c->v[0].f[0] = step();
    waits::on_period(c, step());
    return 1;
}

// main+0x10cc4, w8 = 60 / interval. Once per frame, before anything of the frame moves.
inline void on_frame_step(::Ctx* c, uint64_t, void*) {
    static const int top = static_cast<int>(nxrt::config_get_int("play", "max_fps", nxrt::game::info().max_fps));
    const bool at_60 = static_cast<uint32_t>(c->x[8]) == 60;     // else the game runs at 30 by its own choice: two periods of 1/60 a frame
    const nxrt::FrameLimiter* lim = nxrt::play::limiter();
    const int rate = at_60 && lim ? rate_for_limit(lim->target_fps(), top) : 60;
    if (rate != g_rate.load(std::memory_order_relaxed)) {
        g_rate.store(rate, std::memory_order_relaxed);
        if (at_60) std::memcpy(reinterpret_cast<void*>(g_rate_var), &rate, 4);
        nxrt::set_present_interval_hz(rate);
        nxrt::services::viapi::set_display_vsync_hz(rate);
        NXLOG_I("xc3", "game rate -> %d fps (step %.2f ms)", rate, 1000.0 / rate);
    }
    if (at_60) c->x[8] = static_cast<uint32_t>(rate);
}

// main+0x1149688, w8 = the bits of 1/60: the shortest step the menus take.
inline void on_menu_step(::Ctx* c, uint64_t, void*) { c->x[8] = std::bit_cast<uint32_t>(step()); }

// The step of a cutscene frame. `lag`: how far the cutscene is behind the time that passed. A quarter of it is made up per frame, so a rate
// below the wanted one plays evenly and at the right speed, and the jitter of a held rate does not show.
struct CutsceneClock {
    static constexpr float kLongest = 1.0f / 15;     // the game's own limit for a frame; a load must not make the scene jump
    float lag = 0;
    float next(float nominal, float passed) {
        const float took = passed > 0 ? (passed < kLongest ? passed : kLongest) : nominal;      // false for a NaN as well
        lag += took - nominal;
        const float most = 4 * (kLongest - nominal);        // what a steady 15 fps needs
        lag = lag < -nominal ? -nominal : lag > most ? most : lag;
        const float extra = lag / 4;
        lag -= extra;
        const float s = nominal + extra;
        return s < kLongest ? s : kLongest;
    }
};
inline CutsceneClock g_cutscene;

// main+0x10d08, about to store the step: s0 = it, s1 = the nominal one, w8 = the flags (bit 2 = the fixed step was asked for).
// The time is measured from here to here: the game's own number (main+0x147b9c0) is taken before the frame ends.
inline void on_cutscene_step(::Ctx* c, uint64_t, void*) {
    using clock = std::chrono::steady_clock;
    static const bool off = std::getenv("XC3_FIXED_CUTSCENE_STEP") != nullptr;
    static clock::time_point last{};
    const clock::time_point now = clock::now();
    const float passed = std::chrono::duration<float>(now - last).count();
    last = now;
    if (off || !(c->x[8] & 4) || g_rate.load(std::memory_order_relaxed) <= 60) {
        g_cutscene.lag = 0;
        return;
    }
    c->v[0].f[0] = g_cutscene.next(c->v[1].f[0], passed);
}

// x19 = the scene's lights, +0x30 the renderer.
template <int V> void on_light(::Ctx* c, uint64_t, void*) {
    uint64_t renderer;
    float now;
    std::memcpy(&renderer, reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(c->x[19])) + 0x30, sizeof renderer);
    std::memcpy(&now, reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(renderer)) + 0x4adc, sizeof now);
    c->v[V].f[0] = nxrt::monolith::frame_rate::part_of_rest(c->v[V].f[0], now);
}

inline void install(uint64_t main_base) {
    for (const uint32_t at : {0xff7604u, 0xff76e0u}) nxrt::hook_add_inline(main_base + at, on_light<1>);
    nxrt::hook_add_inline(main_base + 0xff7d34, on_light<0>);
    g_rate_var = main_base + 0x1b089a0;
    nxrt::hook_add_entry(main_base + 0x1455cc0, on_period);
    nxrt::hook_add_inline(main_base + 0x10cc4, on_frame_step);
    nxrt::hook_add_inline(main_base + 0x10d08, on_cutscene_step);
    nxrt::hook_add_inline(main_base + 0x1149688, on_menu_step);
}

}  // namespace xc3::frame_rate
