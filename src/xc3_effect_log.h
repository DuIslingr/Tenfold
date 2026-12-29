// SPDX-License-Identifier: GPL-3.0-or-later
// [xc3] effect_log = 1 (default off): what becomes of the game's effects, for "this effect does not show".
//   main+0x391118   a waiting effect was tried: x20 = its entry (number at +0x10, farthest distance at +0x9c), x0 = the effect made, or 0
//   main+0x390cc4   an effect is let go (too far away, or finished)
//   main+0x123897c  an emitter's rate factor (s0); 0 or less: it gives off nothing
//   main+0x1238b3c  an emitter gives off w2 particles
//   main+0x1238c3c  an emitter's living particles (+0xe0)
//   main+0x126e820  a piece is handed to the renderer (x3 = the emitter)
//   main+0x126df50  the same for the pieces that draw particles kept on the graphics card (x0 = the piece); then, per piece,
//   main+0x126e034  the check before drawing (w0 bit 0: held back), main+0x126e070 set up, main+0x126e13c w0 bit 0: to be drawn
// One line per effect made and let go, and every two seconds one line per kind of emitter that did something.
// With the setting off no hook is added.
#pragma once
#include <sys/uio.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <vector>

#include "nxrt/abi.h"
#include "nxrt/config.h"
#include "nxrt/hooks.h"
#include "nxrt/log.h"

namespace xc3::effect_log {

struct Emitter {
    int id = -1;                    // the effect's number, when its owner was recognised
    uint64_t emitted = 0, updates = 0, pieces = 0;
    uint64_t gpu = 0, held = 0, set_up = 0, drawn = 0;    // pieces that draw particles kept on the graphics card
    int live = 0;                   // most alive at once
    float lo = 1e9f, hi = -1e9f;    // rate factor
};
struct Made { uint64_t effect; int id; };

inline std::mutex g_lock;
inline std::map<uint64_t, Emitter> g_kinds;      // by the emitter's data in the effect file
inline std::map<uint64_t, int> g_owner;          // effect system -> number
inline std::map<uint64_t, uint64_t> g_pieces;    // such a piece -> its emitter's data
inline std::set<uint64_t> g_failed;              // entries whose first failed try was logged
inline std::vector<Made> g_made;                 // the last effects made
inline std::chrono::steady_clock::time_point g_last{};

// A field of an object the game itself is reading at that moment.
template <class T> T get(uint64_t at) {
    T v{};
    if (at > 0xffff) std::memcpy(&v, reinterpret_cast<const void*>(at), sizeof v);
    return v;
}
// Memory of unknown length, through the kernel: an address that is not mapped gives false, not a crash.
inline bool read(uint64_t at, void* out, size_t n) {
    iovec l{out, n}, r{reinterpret_cast<void*>(at), n};
    return at && process_vm_readv(getpid(), &l, 1, &r, 1, 0) == static_cast<ssize_t>(n);
}
inline bool points_to(uint64_t from, uint64_t to, size_t words) {
    std::vector<uint64_t> w(words);
    return read(from, w.data(), words * 8) && std::find(w.begin(), w.end(), to) != w.end();
}

inline int owner_of(uint64_t system) {
    if (auto it = g_owner.find(system); it != g_owner.end() && it->second >= 0) return it->second;
    else if (it != g_owner.end()) return -1;     // asked before, and no effect was made since
    int id = -1, looked = 0;
    for (auto m = g_made.rbegin(); m != g_made.rend() && id < 0 && looked < 32; ++m, ++looked)
        if (m->effect == system || points_to(m->effect, system, 64) || points_to(system, m->effect, 160)) id = m->id;
    return g_owner[system] = id;
}

inline Emitter& kind(uint64_t emitter) {
    Emitter& k = g_kinds[get<uint64_t>(emitter + 0xf0)];
    if (k.id < 0 && k.updates % 16 == 0) k.id = owner_of(get<uint64_t>(emitter + 0x30));
    return k;
}

inline void report() {
    const auto now = std::chrono::steady_clock::now();
    if (now - g_last < std::chrono::seconds(2)) return;
    g_last = now;
    for (auto& [data, k] : g_kinds) {
        if (!k.updates && !k.pieces) continue;
        NXLOG_I("xc3", "effects: %d: emitter data %llx type %u/%u: %llu updates, rate %.2f..%.2f, %llu given off, %d alive, %llu pieces to the renderer",
                k.id, static_cast<unsigned long long>(data), get<uint32_t>(data + 0x654), get<uint32_t>(data + 0x658),
                static_cast<unsigned long long>(k.updates), k.lo, k.hi, static_cast<unsigned long long>(k.emitted), k.live,
                static_cast<unsigned long long>(k.pieces));
        if (k.gpu || k.held || k.set_up)
            NXLOG_I("xc3", "effects: %d: emitter data %llx: %llu pieces of GPU particles, %llu held back, %llu set up, %llu to be drawn", k.id,
                    static_cast<unsigned long long>(data), static_cast<unsigned long long>(k.gpu), static_cast<unsigned long long>(k.held),
                    static_cast<unsigned long long>(k.set_up), static_cast<unsigned long long>(k.drawn));
        const int id = k.id;
        k = Emitter{};
        k.id = id;
    }
    std::erase_if(g_kinds, [](const auto& e) { return e.second.id < 0; });
    if (g_owner.size() > 4096) g_owner.clear();
    if (g_pieces.size() > 4096) g_pieces.clear();
}

inline void on_tried(::Ctx* c, uint64_t, void*) {
    const uint64_t e = c->x[20];
    const int id = get<int>(e + 0x10);
    std::lock_guard g(g_lock);
    if (!c->x[0]) {
        if (g_failed.size() < 4096 && g_failed.insert(e ^ (static_cast<uint64_t>(id) << 48)).second)
            NXLOG_I("xc3", "effects: %d could not be made yet (tried again every frame)", id);
        return;
    }
    g_failed.erase(e ^ (static_cast<uint64_t>(id) << 48));
    g_made.push_back({c->x[0], id});
    if (g_made.size() > 512) g_made.erase(g_made.begin(), g_made.begin() + 256);
    std::erase_if(g_owner, [](const auto& o) { return o.second < 0; });
    NXLOG_I("xc3", "effects: %d made at %.1f %.1f %.1f, seen to %.0f", id, get<float>(e + 0x50), get<float>(e + 0x54), get<float>(e + 0x58),
            get<float>(e + 0x9c));
}

inline void on_let_go(::Ctx* c, uint64_t, void*) {
    if (!get<uint64_t>(c->x[20] + 0xb0)) return;
    NXLOG_I("xc3", "effects: %d let go", get<int>(c->x[20] + 0x10));
}

inline void on_factor(::Ctx* c, uint64_t, void*) {
    const float f = c->v[0].f[0];
    std::lock_guard g(g_lock);
    Emitter& k = kind(c->x[19]);
    ++k.updates;
    k.lo = std::min(k.lo, f);
    k.hi = std::max(k.hi, f);
    report();
}
inline void on_emit(::Ctx* c, uint64_t, void*) {
    std::lock_guard g(g_lock);
    kind(c->x[19]).emitted += static_cast<uint32_t>(c->x[2]);
}
inline void on_live(::Ctx* c, uint64_t, void*) {
    std::lock_guard g(g_lock);
    Emitter& k = kind(c->x[19]);
    k.live = std::max(k.live, get<int>(c->x[19] + 0xe0));
}
inline int on_piece(::Ctx* c, uint64_t, void*) {
    std::lock_guard g(g_lock);
    ++kind(c->x[3]).pieces;
    return 0;
}

inline int on_gpu_piece(::Ctx* c, uint64_t, void*) {
    std::lock_guard g(g_lock);
    ++kind(c->x[3]).gpu;
    g_pieces[c->x[0]] = get<uint64_t>(c->x[3] + 0xf0);
    return 0;
}
// Counts something about a piece of GPU particles.
inline void count(uint64_t piece, uint64_t Emitter::* what) {
    std::lock_guard g(g_lock);
    if (auto it = g_pieces.find(piece); it != g_pieces.end()) ++(g_kinds[it->second].*what);
}
inline void on_check(::Ctx* c, uint64_t, void*) { if (c->x[0] & 1) count(c->x[19], &Emitter::held); }
inline int on_set_up(::Ctx* c, uint64_t, void*) { count(c->x[0], &Emitter::set_up); return 0; }
inline void on_drawn(::Ctx* c, uint64_t, void*) { if (c->x[0] & 1) count(c->x[20], &Emitter::drawn); }

inline void install(uint64_t main_base) {
    if (!nxrt::config_get_int("xc3", "effect_log", 0)) return;
    nxrt::hook_add_inline(main_base + 0x391118, on_tried);
    nxrt::hook_add_inline(main_base + 0x390cc4, on_let_go);
    nxrt::hook_add_inline(main_base + 0x123897c, on_factor);
    nxrt::hook_add_inline(main_base + 0x1238b3c, on_emit);
    nxrt::hook_add_inline(main_base + 0x1238c3c, on_live);
    nxrt::hook_add_entry(main_base + 0x126e820, on_piece);
    nxrt::hook_add_entry(main_base + 0x126df50, on_gpu_piece);
    nxrt::hook_add_inline(main_base + 0x126e034, on_check);
    nxrt::hook_add_entry(main_base + 0x126e070, on_set_up);
    nxrt::hook_add_inline(main_base + 0x126e13c, on_drawn);
}

}  // namespace xc3::effect_log
