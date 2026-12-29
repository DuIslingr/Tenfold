// SPDX-License-Identifier: GPL-3.0-or-later
// Two places where the game's main thread keeps a whole processor core busy while it only waits.
//
//   main+0x1443300  the frame wait: asks the clock again and again until interval x period x 0.997 has passed. It calls the refresh period
//                   (main+0x1455cc0, hooked by xc3_frame_rate.h) on every pass; most of what is left is slept there. The last half
//                   millisecond is still asked, so the frame ends where it did.
//   main+0x147c540  waiting for the job system: is the queue empty of one kind of job (yield at main+0x147c670) or of all (main+0x147c948),
//                   with nothing but a yield between two looks. 20-36 % of the main thread in recordings, each look with atomic operations on
//                   the queue the workers take their jobs from. Short pauses at first, then sleeps of a few microseconds. The third loop of
//                   that function (main+0x147c6e4) runs queued jobs itself and is left alone.
// XC3_BUSY_WAITS=1 leaves both as they were.
#pragma once
#include <cstdint>
#include <cstdlib>
#ifdef __linux__
#include <ctime>
#include <sys/prctl.h>
#endif
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

#include "nxrt/abi.h"
#include "nxrt/hooks.h"

namespace xc3::waits {

inline bool busy() {
    static const bool b = std::getenv("XC3_BUSY_WAITS") != nullptr;
    return b;
}

// How long the frame wait may sleep, in seconds: `elapsed` of `periods` x `period` has passed.
constexpr float kFrameMargin = 0.0005f;
constexpr float frame_sleep(float period, float periods, float elapsed) {
    if (!(elapsed >= 0.0f) || !(period > 0.0f) || !(periods > 0.0f)) return 0.0f;      // false for a NaN as well
    const float left = period * periods * 0.997f - elapsed - kFrameMargin;
    return left > 0.0f && left <= 0.034f ? left : 0.0f;                                  // two frames of 60 at the most
}

// What a pass of the job wait does after `waited` ns of waiting: false = a short pause, true = a short sleep.
constexpr uint64_t kSpinNs = 50'000, kNapNs = 10'000;
constexpr bool naps(uint64_t waited) { return waited >= kSpinNs; }

#ifdef __linux__
inline void sleep_ns(uint64_t ns) {
    static thread_local const int slack = prctl(PR_SET_TIMERSLACK, 1000UL, 0, 0, 0);     // else Linux adds up to 50 us to every sleep
    (void)slack;
    timespec t{static_cast<time_t>(ns / 1'000'000'000), static_cast<long>(ns % 1'000'000'000)};
    clock_nanosleep(CLOCK_MONOTONIC, 0, &t, nullptr);
}
inline uint64_t now_ns() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<uint64_t>(t.tv_sec) * 1'000'000'000 + static_cast<uint64_t>(t.tv_nsec);
}
#endif

// In the hook of main+0x1455cc0, before it returns `period`. x30 tells the frame wait's two calls from the others: x21 = the interval, s8 = elapsed.
inline void on_period(::Ctx* c, float period) {
#ifdef __linux__        // Windows' sleeps are too coarse for this
    const uint32_t from = static_cast<uint32_t>(c->x[30]);      // main is loaded at a multiple of 4 GiB
    float periods = 0.0f;
    if (from == 0x1443394) periods = static_cast<float>(*reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(c->x[21])));
    else if (from == 0x1443410) periods = 2.0f;
    if (periods <= 0.0f || busy()) return;
    if (const float s = frame_sleep(period, periods, c->v[8].f[0]); s > 0.0f) sleep_ns(static_cast<uint64_t>(s * 1e9f));
#else
    (void)c, (void)period;
#endif
}

inline void on_job_wait(::Ctx*, uint64_t, void*) {
    if (busy()) return;
#ifdef __linux__
    static thread_local uint64_t began = 0, last = 0;
    const uint64_t now = now_ns();
    if (now - last > 20'000) began = now;       // the pass before was long ago: a new wait
    if (naps(now - began)) sleep_ns(kNapNs);
    else for (int i = 0; i < 16; ++i) _mm_pause();
    last = now_ns();
#endif
}

inline void install(uint64_t main_base) {
    nxrt::hook_add_inline(main_base + 0x147c670, on_job_wait);
    nxrt::hook_add_inline(main_base + 0x147c948, on_job_wait);
}

}  // namespace xc3::waits
