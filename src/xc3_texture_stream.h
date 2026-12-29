// SPDX-License-Identifier: GPL-3.0-or-later
// The game's texture streamer. A model is shown with small textures first; the full-size ones follow, one per object at a time, and each takes
// two frames. How many objects may do that in the same frame is limited for the console: by the bytes moved per frame (1 MiB, 2 MiB when its
// memory is not fragmented, 16 MiB on a loading screen) and by 12 file reads at a time (20 for the small textures). That is a second or more
// of blurred characters at each opening of the main menu, when the disk and the GPU could deliver them in a few frames.
// [xc3] texture_stream_mb is the limit per frame here, with 20 reads; 0 leaves the game's. Textures that belong to no object have a step of their
// own (main+0xfd99b0, 10 reads) with the same limit.
//
// The two frames per texture are not for the read, which is done in one: the step that waits for it (main+0xfd8b90) also keeps the small
// texture until the GPU has stopped using it, and only then lets the object begin its next one. Here that small texture goes to a list and is
// given back a frame later than the game would, and the object goes on as soon as its read is done.
//
// The streamer (*(main+0x1b401e8)): +0x5a4 limit of this round, +0x5a8 bytes so far. The step that moves memory blocks together to undo
// fragmentation shares both. It sets the limit again before it looks at it (main+0xfd3500), so it keeps the game's.
#pragma once
#include <cstdint>
#include <cstring>

#include "nxrt/abi.h"
#include "nxrt/config.h"
#include "nxrt/hooks.h"

namespace xc3::texstream {

inline uint32_t g_limit = 0;

// Entry of main+0xfd8760, an object's step "begin the next full-size texture", and of main+0xfd99b0, the same for a texture of its own.
inline int on_next_texture(::Ctx*, uint64_t, void* manager) {
    const uint64_t m = *static_cast<const uint64_t*>(manager);
    if (!m) return 0;
    uint32_t& limit = *reinterpret_cast<uint32_t*>(m + 0x5a4);
    if (limit < g_limit) limit = g_limit;
    return 0;
}
// Entry of main+0xfd54e0(streamer, small), "is there room for another read". The list has 20 places; bit 0 of w1 allows all of them.
inline int on_read_room(::Ctx* c, uint64_t, void*) {
    c->x[1] |= 1;
    return 0;
}

// A texture's memory (its descriptor): +0x18 data, +0x20 size, +0x24 flags. Bit 0: in use; bit 5: not to be moved, which the step that begins
// a texture sets on the one it replaces; bit 11: being moved, which then is the owner of the memory.
struct Old { uint64_t manager, block, data; uint32_t size, round; };
inline constexpr uint32_t kMax = 256, kKeepRounds = 2;
inline Old g_old[kMax];          // the streamer's thread only
inline uint32_t g_old_n = 0, g_round = 0;
inline uint64_t g_free = 0;      // main+0xfd4ed0(streamer, block)

template <class T> T rd(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
inline bool may_free(uint32_t flags) { return (flags & 0x821) == 0x21; }

// Entry of main+0xfd8b90(object), "the texture that is being read": +0x40 the one it replaces, +0x50 rounds waited (signed 8 bits).
inline int on_wait_texture(::Ctx* c, uint64_t, void* manager) {
    const uint64_t obj = c->x[0], m = rd<uint64_t>(reinterpret_cast<uint64_t>(manager)), block = rd<uint64_t>(obj + 0x40);
    if (!m || !block || g_old_n == kMax || !may_free(rd<uint32_t>(block + 0x24))) return 0;
    g_old[g_old_n++] = {m, block, rd<uint64_t>(block + 0x18), rd<uint32_t>(block + 0x20), g_round};
    std::memset(reinterpret_cast<void*>(obj + 0x40), 0, 8);
    *reinterpret_cast<uint8_t*>(obj + 0x50) = 2;   // waited long enough: only the read is left
    return 0;
}
// Entry of main+0xfd2cc0(streamer), the first step of every round. (main+0xfd3060, after the objects' steps, only runs in rounds that move memory:
// with the list given back there it filled up after 256 textures, and from then on every texture took the game's two frames again.)
inline int on_round(::Ctx* c, uint64_t, void*) {
    ++g_round;
    uint32_t kept = 0;
    for (uint32_t i = 0; i < g_old_n; ++i) {
        const Old o = g_old[i];
        if (o.manager == c->x[0] && g_round - o.round <= kKeepRounds) { g_old[kept++] = o; continue; }
        // Its memory was set up anew in the meantime (another streamer, or another texture there): nothing to give back.
        if (o.manager != c->x[0] || !may_free(rd<uint32_t>(o.block + 0x24)) || rd<uint64_t>(o.block + 0x18) != o.data || rd<uint32_t>(o.block + 0x20) != o.size)
            continue;
        const ::Ctx saved = *c;
        c->x[1] = o.block;
        call_indirect(c, g_free);
        *c = saved;
    }
    g_old_n = kept;
    return 0;
}

inline void install(uint64_t main_base) {
    int64_t mb = nxrt::config_get_int("xc3", "texture_stream_mb", 16);
    if (mb <= 0) return;
    if (mb > 256) mb = 256;
    g_limit = static_cast<uint32_t>(mb) << 20;
    nxrt::hook_add_entry(main_base + 0xfd8760, on_next_texture, reinterpret_cast<void*>(main_base + 0x1b401e8));
    nxrt::hook_add_entry(main_base + 0xfd54e0, on_read_room);
    g_free = main_base + 0xfd4ed0;
    nxrt::hook_add_entry(main_base + 0xfd8b90, on_wait_texture, reinterpret_cast<void*>(main_base + 0x1b401e8));
    nxrt::hook_add_entry(main_base + 0xfd2cc0, on_round);
    nxrt::hook_add_entry(main_base + 0xfd99b0, on_next_texture, reinterpret_cast<void*>(main_base + 0x1b401e8));
}

}  // namespace xc3::texstream
