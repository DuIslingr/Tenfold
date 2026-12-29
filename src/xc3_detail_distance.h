// SPDX-License-Identifier: GPL-3.0-or-later
// How far away things keep their detail, and how far away they appear. The game compares a distance with thresholds in several places; the
// numbers come from its tables (/param/devxml, the map files, each model), so they are scaled here where they are used, not in the tables.
//
// [xc3] detail_distance, a factor; view_distance = false is the game's own (1):
//   main+0x3c050    characters, enemies and objects: the distance to the camera (s0) against a model's three thresholds.
//   main+0x3cbcc    the same, once per frame after all objects have a level: at most 10, 30 and 60 of them may have the first, second and
//                   third one, whatever their distance; the rest go one down. The three limits are at sp+0x20 (table LOD +0, +4, +8).
//                   Cutscenes use both, unless a shot sets a level of its own.
//   main+0x1032ff4, 0x1031040   the size on the screen of a character, enemy or object (s0, an area: 1 fills the screen, 16 the most): its parts
//                   and their shadows pick their detail by it. Twice as far away is a quarter of the size, hence the square.
//   main+0x10305c4  the same two areas (s0, s1) against the size below which the game does not ask for a thing's textures (0.001). Which of the
//                   others come first (0.05, main+0x1030788) is left to the game.
//   main+0x10e58f8, 0x10e59e0, 0x10e5ae0, 0x10e5bd4   scenery: squared distances to the tree nodes (first two) and to the instances.
//   main+0x10e6cc8  the same scenery in a later pass; 0x10e7f44, 0x10e813c   the same in the shadow maps. Each picks the detail for itself:
//                   what only the first pass kept would stand there without a shadow.
//   main+0x1041f3c, 0x104353c (nodes), 0x1042858, 0x1043740, 0x1046620 (instances)   a second kind of scenery, kept in a tree of its own.
// [xc3] item_distance, a factor (1 is the game's own):
//   main+0xbfdb90   items to pick up: nearer than s0 (30 m, or 210 for some) the item is a model, beyond it only its glow.
//   main+0xbfdffc   the glow: seen up to s8 (100 m); at least a third farther than the model.
// [xc3] object_distance, a factor (1 is the game's own):
//   main+0x56f4d0   an object placed in the world registers how near the player must be for it to be there (+8 distance, +0xc height) and how far
//                   for it to go again (+0x1c, +0x20): ether channels, corpses, graves and the like. main+0x574b10 registers conversations and
//                   chained events the same way: not scaled, they would start too early. Applies to what is registered from then on.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <cstring>

#include "nxrt/abi.h"
#include "nxrt/config.h"
#include "nxrt/hooks.h"

namespace xc3::detail_distance {

inline float factor(double v, double most = 5.0) { return std::isfinite(v) ? static_cast<float>(std::clamp(v, 1.0, most)) : 1.0f; }

struct Factors { std::atomic<float> detail{1.0f}, items{1.0f}, objects{1.0f}; std::atomic<uint64_t> gen{~0ull}; };
inline Factors g_f;

// The settings, read again when one has changed: these run thousands of times per frame, on several threads.
inline const Factors& factors() {
    if (g_f.gen.load(std::memory_order_acquire) != nxrt::config_generation()) {
        static std::mutex one;                       // two threads at once: the later one must not leave an older value
        std::lock_guard<std::mutex> lock(one);
        const uint64_t gen = nxrt::config_generation();
        const bool on = nxrt::config_get_bool("xc3", "view_distance", true);
        g_f.detail.store(on ? factor(nxrt::config_get_double("xc3", "detail_distance", 2.0)) : 1.0f, std::memory_order_relaxed);
        g_f.items.store(on ? factor(nxrt::config_get_double("xc3", "item_distance", 5.0), 10.0) : 1.0f, std::memory_order_relaxed);
        g_f.objects.store(on ? factor(nxrt::config_get_double("xc3", "object_distance", 1.0)) : 1.0f, std::memory_order_relaxed);
        g_f.gen.store(gen, std::memory_order_release);
    }
    return g_f;
}
inline float detail() { return factors().detail.load(std::memory_order_relaxed); }

template <int V> void nearer(::Ctx* c, uint64_t, void*) { c->v[V].f[0] /= detail(); }
template <int V> void nearer_squared(::Ctx* c, uint64_t, void*) { const float f = detail(); c->v[V].f[0] /= f * f; }
// Before the sum that makes the squared distance, where the code after it is a loop and its first instruction runs once per level.
template <int A, int B> void nearer_sum(::Ctx* c, uint64_t, void*) { const float f = detail(); c->v[A].f[0] /= f * f; c->v[B].f[0] /= f * f; }
// An area on the screen, as if seen from nearer by.
template <int V> void bigger(::Ctx* c, uint64_t, void*) {
    constexpr float kMost = 16.0f;   // the game's value for something the camera is inside of
    float& size = c->v[V].f[0];
    const float f = detail();
    if (size < kMost) size = std::min(size * f * f, kMost);
}
inline void both_bigger(::Ctx* c, uint64_t at, void* user) { bigger<0>(c, at, user); bigger<1>(c, at, user); }
inline float items() { return factors().items.load(std::memory_order_relaxed); }
inline void item_model(::Ctx* c, uint64_t, void*) { c->v[0].f[0] *= items(); }
inline void item_glow(::Ctx* c, uint64_t, void*) { c->v[8].f[0] *= std::max(1.0f, 0.4f * items()); }

// main+0x3cbcc: the limits per level.
inline void on_level_limits(::Ctx* c, uint64_t, void*) {
    uint32_t n[3];
    void* const p = reinterpret_cast<void*>(static_cast<uintptr_t>(c->x[31] + 0x20));
    std::memcpy(n, p, sizeof n);
    for (uint32_t& v : n) v = static_cast<uint32_t>(std::min(static_cast<double>(v) * detail(), 100000.0));
    std::memcpy(p, n, sizeof n);
}

// Entry of main+0x56f4d0(object, description): the description lies in the caller's frame and is only read during the call.
inline constexpr uint32_t kDescription = 0x2c;
inline bool scale_description(uint8_t* d, float f) {
    bool any = false;
    for (const uint32_t block : {4u, 0x18u}) {
        uint32_t type;
        std::memcpy(&type, d + block, 4);
        if (type != 1) continue;           // 1: by distance
        for (const uint32_t at : {block + 4, block + 8}) {
            float v;
            std::memcpy(&v, d + at, 4);
            if (!(v > 0)) continue;
            v *= f;
            std::memcpy(d + at, &v, 4);
            any = true;
        }
    }
    return any;
}
inline int on_register(::Ctx* c, uint64_t, void* main) {
    const float f = factors().objects.load(std::memory_order_relaxed);
    const uint64_t from = c->x[30] - reinterpret_cast<uint64_t>(main);
    if (f == 1.0f || (from >= 0x574b10 && from < 0x574e00)) return 0;
    static thread_local uint8_t copy[kDescription];
    std::memcpy(copy, reinterpret_cast<const void*>(static_cast<uintptr_t>(c->x[1])), sizeof copy);
    if (scale_description(copy, f)) c->x[1] = reinterpret_cast<uint64_t>(copy);
    return 0;
}

inline void install(uint64_t main_base) {
    nxrt::hook_add_inline(main_base + 0x3c050, nearer<0>);
    nxrt::hook_add_inline(main_base + 0x3cbcc, on_level_limits);
    for (const uint32_t at : {0x1032ff4u, 0x1031040u}) nxrt::hook_add_inline(main_base + at, bigger<0>);
    nxrt::hook_add_inline(main_base + 0x10305c4, both_bigger);
    nxrt::hook_add_inline(main_base + 0x10e58f8, nearer_squared<1>);
    nxrt::hook_add_inline(main_base + 0x10e59e0, nearer_squared<0>);
    nxrt::hook_add_inline(main_base + 0x10e5ae0, nearer_squared<0>);
    nxrt::hook_add_inline(main_base + 0x10e5bd4, nearer_squared<0>);
    for (const uint32_t at : {0x10e6cc8u, 0x10e7f44u, 0x10e813cu, 0x1041f3cu, 0x104353cu}) nxrt::hook_add_inline(main_base + at, nearer_squared<1>);
    nxrt::hook_add_inline(main_base + 0x1042858, nearer_squared<0>);
    nxrt::hook_add_inline(main_base + 0x1043740, nearer_sum<1, 0>);
    nxrt::hook_add_inline(main_base + 0x1046620, nearer_sum<2, 1>);
    nxrt::hook_add_inline(main_base + 0xbfdb90, item_model);
    nxrt::hook_add_inline(main_base + 0xbfdffc, item_glow);
    nxrt::hook_add_entry(main_base + 0x56f4d0, on_register, reinterpret_cast<void*>(main_base));
}

}  // namespace xc3::detail_distance
