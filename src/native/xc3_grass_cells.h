// SPDX-License-Identifier: GPL-3.0-or-later
// From Aionios Native (github.com/Puddz/Aionios-Native, xc3/src), GPL-3.0-or-later. Attached by scripts/native_units.py.
#pragma once
#include <nxrecomp/cxx.h>
#include <atomic>
#include <cstdint>

// Grass cells form long linked lists. The count and next link are usually at
// the same addresses, in the same order, as last frame. Ask the CPU for those
// cache lines early. A saved address is only an x86 prefetch hint, never a
// load: the game still reads every live link and decides what to draw.
class Xc3GrassPrefetch {
    static constexpr unsigned capacity = 32768, lead = 32;
    static inline uint64_t cells[capacity]{};
    static inline unsigned previous = 0;
    static inline std::atomic_flag busy = ATOMIC_FLAG_INIT;
    // The game normally has one walker. A concurrent or recursive walk just
    // skips the hints. Avoid a large thread-local array on every game thread.
    const bool owner = !busy.test_and_set(std::memory_order_acquire);
    unsigned count = 0;

public:
    Xc3GrassPrefetch() = default;
    Xc3GrassPrefetch(const Xc3GrassPrefetch&) = delete;
    ~Xc3GrassPrefetch() {
        if (owner) {
            previous = count;
            busy.clear(std::memory_order_release);
        }
    }

    void visit(uint64_t cell) {
        if (!owner || count == capacity) return;
        const unsigned i = count++;
        cells[i] = cell;
        if (i + lead >= previous) return;
        const uint64_t next = cells[i + lead];
        __builtin_prefetch(reinterpret_cast<const void*>(next));
        __builtin_prefetch(reinterpret_cast<const void*>(next + 40));
    }
};

// These six calls in the second grass instance builder use a byte-sized
// rotation. The game supplies both the angle and its exact trigonometric
// result. The index spaces the angles apart, but a hit still requires all
// input bits to match, including the sign of zero.
template<bool Cosine>
static NX_INLINE void xc3_grass_trig(Ctx* c, void (*original)(Ctx *__restrict)) {
    const float angle = c->v[0].f[0];
    if (!(angle >= 0.0f && angle < 8.0f)) {
        original(c);
        return;
    }
    struct Entry {
        uint64_t fpcr;
        uint32_t bits, result;
        bool valid;
    };
    static thread_local Entry table[512]{};
    auto& e = table[static_cast<unsigned>(angle * 64.0f)];
    const uint32_t bits = c->v[0].w[0];
    if (e.valid && e.bits == bits && e.fpcr == c->fpcr) {
        vlow32(&c->v[0], e.result);
        return;
    }
    const uint64_t fpcr = c->fpcr;
    const uint64_t fpsr = c->fpsr;
    original(c);
    if (fpcr == c->fpcr && fpsr == c->fpsr)
        e = {fpcr, bits, c->v[0].w[0], true};
}
