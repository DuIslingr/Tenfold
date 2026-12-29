// SPDX-License-Identifier: GPL-3.0-or-later
// From Aionios Native (github.com/Puddz/Aionios-Native, xc3/src/xc3_film.cpp), GPL-3.0-or-later.
#pragma once
// xc3_film: tells the runtime when the game looks for a film's picture ([media] film_pace).
//
// The game's movie thread keeps two pictures and names the last finished one. Once a frame 0x7100f93ec0 looks which one that is and sets up
// the job that copies it into the frame's own memory. That function is reached through a vtable, so it is wrapped in the function table and
// no lifter site is needed.
#include <cstdint>

#include "nxrt/abi.h"
#include "nxrt/dispatch.h"
#include "nxrt/log.h"
#include "nxrt/video_codec.h"

namespace xc3_film {
nxrt::GuestFn g_look = nullptr;
void look(Ctx* c) {
    if (c->x[5] & 1) nxrt::media::film_picture_taken();   // without the flag it returns at once
    g_look(c);
}

inline void install(uint64_t main_base) {
    const uint64_t at = main_base + 0xf93ec0;
    g_look = nxrt::fn_lookup(at);
    if (g_look) nxrt::fn_register(at, look);
    else NXLOG_W("xc3", "film: no lifted function at 0x%llx", static_cast<unsigned long long>(at));
}
}  // namespace xc3_film
