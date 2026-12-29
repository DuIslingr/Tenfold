// SPDX-License-Identifier: GPL-3.0-or-later
// From Aionios Native (Puddz), xc3/src/xc3_nav_line.cpp.
// xc3_nav_line: the line on the ground that leads to an objective jumped sideways for one picture ([xc3] steady_nav_line).
//
// The line is a model whose bones the game places along the route, 2 m apart, 30 times a second. The renderer draws the
// pictures in between as a blend of the last two updates (0x710105e000), bone by bone. When the party has passed the first
// point it is taken off and the others move up by one: bone 5 is then where bone 6 was. The picture in between has every
// point halfway to its neighbour, which cuts the corners of the route and shifts the pattern on it, and the next picture is
// right again. At 30 pictures a second there is no picture in between.
//
// Here such an update is taken as it is. The function is reached through a vtable, so it is wrapped in the function table
// and no lifter site is needed.
#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

#include "nxrt/abi.h"
#include "nxrt/config.h"
#include "nxrt/dispatch.h"
#include "nxrt/log.h"
#include <cmath>

namespace xc3::nav_line {
constexpr int kFewest = 3, kMost = 256;   // points of a line
constexpr float kFarthestGap = 4.0f;      // metres between two neighbours (the game places them 2 m apart)
constexpr float kMoved = 0.5f;            // a point that moves this far within one update (1/30 s) is another point

struct State {                 // one update of a model's hand-placed bones
    const float* pos;          // four floats a bone
    const float* rot;          // a quaternion a bone
    const float* scale;        // four floats a bone
    const int16_t* placed;     // 1: placed by the game, below 0: not used
};

inline float gap(const float* a, const float* b) {
    const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}

// How many points the line has, 0 when the model is no such line: bones placed one after the other from the first, none
// of them turned or scaled, each a short way from the last. A character's or an object's bones are turned.
inline int points(const State& s, int bones) {
    if (bones < kFewest || bones > kMost) return 0;
    int n = 0;
    for (; n < bones && s.placed[n] == 1; ++n) {
        const float *r = s.rot + 4 * n, *k = s.scale + 4 * n;
        if (r[0] != 0.0f || r[1] != 0.0f || r[2] != 0.0f || r[3] != 1.0f) return 0;
        if (k[0] != 1.0f || k[1] != 1.0f || k[2] != 1.0f) return 0;
        if (n && !(gap(s.pos + 4 * n, s.pos + 4 * (n - 1)) <= kFarthestGap)) return 0;
    }
    if (n < kFewest) return 0;
    for (int i = n; i < bones; ++i)
        if (s.placed[i] >= 0) return 0;
    return n;
}

// The points are paired by their number, so once the first one is passed and taken off, each is paired with its neighbour.
inline bool other_points(const State& older, const State& newer, int bones) {
    const int a = points(older, bones);
    if (!a) return false;
    const int b = points(newer, bones);
    if (!b) return false;
    if (a != b) return true;
    for (int i = 0; i < a; ++i)
        if (gap(older.pos + 4 * i, newer.pos + 4 * i) > kMoved) return true;
    return false;
}

constexpr const char* kTag = "xc3";
constexpr uint64_t kBlend = 0x710105e000ull;   // (older state, out, newer state), s0 = how far from older to newer
constexpr uint64_t kPos = 0x18, kRot = 0x20, kScale = 0x28, kPlaced = 0x30, kBones = 0x44;

inline nxrt::GuestFn g_orig = nullptr;

template <typename T> inline T rd(uint64_t at) { T v; std::memcpy(&v, reinterpret_cast<const void*>(static_cast<uintptr_t>(at)), sizeof v); return v; }

inline bool read(uint64_t at, State& s) {
    s.pos = rd<const float*>(at + kPos);
    s.rot = rd<const float*>(at + kRot);
    s.scale = rd<const float*>(at + kScale);
    s.placed = rd<const int16_t*>(at + kPlaced);
    return s.pos && s.rot && s.scale && s.placed;
}

inline void blend(Ctx* c) {
    const uint64_t older = c->x[0], newer = c->x[2];
    float t;
    std::memcpy(&t, &c->v[0], sizeof t);
    const uint32_t bones = rd<uint32_t>(older + kBones);
    if (t > 0.0f && t < 1.0f && bones && bones <= kMost && bones == rd<uint32_t>(newer + kBones)) {
        State a, b;
        if (read(older, a) && read(newer, b) && other_points(a, b, static_cast<int>(bones))) {
            const float one = 1.0f;
            std::memcpy(&c->v[0], &one, sizeof one);
            static std::atomic<bool> said{false};
            if (!said.exchange(true)) NXLOG_I(kTag, "navigation line: an update with other points is not blended (%u bones)", bones);
        }
    }
    g_orig(c);
}

inline void install(uint64_t main_base) {
    if (!nxrt::config_get_bool("xc3", "steady_nav_line", true)) {
        NXLOG_I(kTag, "navigation line: left to the game ([xc3] steady_nav_line = false)");
        return;
    }
    const uint64_t at = main_base + (kBlend - 0x7100000000ull);
    g_orig = nxrt::fn_lookup(at);
    if (!g_orig) { NXLOG_W(kTag, "navigation line: no lifted function at 0x%llx, left to the game", static_cast<unsigned long long>(at)); return; }
    nxrt::fn_register(at, blend);
}

}  // namespace xc3::nav_line
