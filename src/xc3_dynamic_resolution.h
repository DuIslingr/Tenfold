// SPDX-License-Identifier: GPL-3.0-or-later
// The game's own dynamic resolution. Once a frame (main+0xfccaa0) it compares the GPU load, the last frame's GPU time as a percentage of a
// frame plus 3, with 94: four frames above it and the 3D scene drops one of its five sizes, or two when it is far above; it goes back up after
// 90 good frames. At the bottom it also sets a flag that turns part of the rendering off. The GPU time comes from the console's timestamp
// reports, which this port stamps when its render thread reaches them, so a stall anywhere counts as a slow GPU.
// With [play] dynamic_resolution off (controls.ini [display] dynamic_resolution, the default) the load it reads is always 0: the scene keeps
// its full size, and [upscale] render_quality decides what the upscaler gets.
#pragma once
#include <cstdint>

#include "nxrt/abi.h"
#include "nxrt/config.h"
#include "nxrt/hooks.h"

namespace xc3::dynres {

// Entry of main+0x143cd10, "GPU load in percent" (s0). Its callers are the scaler and the developer overlay's text.
inline int on_gpu_load(::Ctx* c, uint64_t, void*) {
    if (nxrt::config_get_bool("play", "dynamic_resolution", false)) return 0;   // read each frame: the setting is live
    c->v[0].d[0] = 0;
    c->v[0].d[1] = 0;
    return 1;
}

inline void install(uint64_t main_base) { nxrt::hook_add_entry(main_base + 0x143cd10, on_gpu_load); }

}  // namespace xc3::dynres
