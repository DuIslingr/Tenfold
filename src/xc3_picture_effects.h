// SPDX-License-Identifier: GPL-3.0-or-later
// Off switches for four effects of the game's picture. All on by default (the game's own picture); they apply live.
//
// [xc3] depth_of_field = false       the blur in front of and behind what the camera looks at
//   main+0x1086714, 0x108671c        w9 = a wish for the effect (scene, then menu); with neither, the game takes it down itself.
// [xc3] motion_blur = false          the blur of what moves, and of the picture when the camera turns
//   main+0x107a0b0                   "is motion blur on?" (scene parameters +0x239)
// [xc3] chromatic_aberration = false the colour fringes towards the edges of the picture
//   main+0x107a390                   "is chromatic aberration on?" (scene parameters +0x659)
// [xc3] outlines = false             the dark lines around characters
//   They are parts of the models with a material of their own. The functions in kDraws each draw one part of a model; for an outline they
//   return at once. Outline materials have flags 0x2101001 or 0x2109001 (+4) and blend mode 6 (+0x2d); nothing else in the game's models has.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <cstring>

#include "nxrt/abi.h"
#include "nxrt/config.h"
#include "nxrt/hooks.h"
#include "nxrt/log.h"

namespace xc3::picture_effects {

enum Effect : uint32_t { kDepthOfField = 1, kMotionBlur = 2, kAberration = 4, kOutlines = 8 };

inline std::atomic<uint32_t> g_off{0};
inline std::atomic<uint64_t> g_gen{~0ull};
inline std::atomic<uint32_t> g_logged{0};        // draw functions whose first skipped outline was logged

// The settings, read again when one has changed: outlines asks for every part drawn.
inline bool off(Effect e) {
    if (g_gen.load(std::memory_order_acquire) != nxrt::config_generation()) {
        static std::mutex one;                       // two threads at once: the later one must not leave an older value
        std::lock_guard<std::mutex> lock(one);
        const uint64_t gen = nxrt::config_generation();
        uint32_t v = 0;
        if (!nxrt::config_get_bool("xc3", "depth_of_field", true)) v |= kDepthOfField;
        if (!nxrt::config_get_bool("xc3", "motion_blur", true)) v |= kMotionBlur;
        if (!nxrt::config_get_bool("xc3", "chromatic_aberration", true)) v |= kAberration;
        if (!nxrt::config_get_bool("xc3", "outlines", true)) v |= kOutlines;
        g_off.store(v, std::memory_order_relaxed);
        g_gen.store(gen, std::memory_order_release);
    }
    return g_off.load(std::memory_order_relaxed) & e;
}

inline void no_depth_of_field(::Ctx* c, uint64_t, void*) {
    if (off(kDepthOfField)) c->x[9] = 0;
}
template <Effect E> int answer_no(::Ctx* c, uint64_t, void*) {
    if (!off(E)) return 0;
    c->x[0] = 0;
    return 1;
}

inline constexpr uint32_t kMaterialSize = 0x74;
inline bool is_outline(const uint8_t* material) {
    uint32_t flags;
    std::memcpy(&flags, material + 4, 4);
    return (flags & ~0x8000u) == 0x2101001 && material[0x2d] == 6;
}

template <class T> T at(uint64_t p) {
    T v;
    std::memcpy(&v, reinterpret_cast<const void*>(static_cast<uintptr_t>(p)), sizeof v);
    return v;
}
// How a draw function is told what to draw.
enum class Args : uint8_t {
    Part,        // x0 = drawer, x1 = part
    Entry,       // x0 = drawer, x1 = list entry, whose first word is the part
    Material,    // x3 = material
};
struct Draw { uint32_t entry; Args args; };
inline constexpr Draw kDraws[] = {
    {0x1015480, Args::Part},  {0x101af60, Args::Part},  {0x101c760, Args::Part},  {0x10197d0, Args::Part},
    {0x10199c0, Args::Part},  {0x1015c90, Args::Entry}, {0x10176a0, Args::Entry}, {0x10179e0, Args::Entry},
    {0x1018a60, Args::Entry}, {0x1018d70, Args::Entry}, {0x1052da0, Args::Material},
};

// The material of what is about to be drawn, found the way each function itself finds it.
inline uint64_t material_of(const ::Ctx* c, Args args) {
    if (args == Args::Material) return c->x[3];
    const uint64_t part = args == Args::Entry ? at<uint64_t>(c->x[1]) : c->x[1];
    const uint64_t model = at<uint64_t>(c->x[0] + 0x30);
    return at<uint64_t>(model + 0x28) + uint64_t{at<uint16_t>(part + 0xe)} * kMaterialSize;
}
inline int on_draw(::Ctx* c, uint64_t, void* which) {
    if (!off(kOutlines)) return 0;
    const Draw& d = *static_cast<const Draw*>(which);
    if (!is_outline(reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(material_of(c, d.args))))) return 0;
    const uint32_t bit = 1u << (&d - kDraws);
    if (!(g_logged.load(std::memory_order_relaxed) & bit) && !(g_logged.fetch_or(bit) & bit))
        NXLOG_I("xc3", "outlines off: parts drawn by main+0x%x are left out", d.entry);
    return 1;
}

inline void install(uint64_t main_base) {
    nxrt::hook_add_inline(main_base + 0x1086714, no_depth_of_field);
    nxrt::hook_add_inline(main_base + 0x108671c, no_depth_of_field);
    nxrt::hook_add_entry(main_base + 0x107a0b0, answer_no<kMotionBlur>);
    nxrt::hook_add_entry(main_base + 0x107a390, answer_no<kAberration>);
    for (const Draw& d : kDraws) nxrt::hook_add_entry(main_base + d.entry, on_draw, const_cast<Draw*>(&d));
}

}  // namespace xc3::picture_effects
