// SPDX-License-Identifier: GPL-3.0-or-later
// The game's graphics settings (/monolib/shader/lib_nx.bin), changed while it runs: nxrt/monolith/graphics_config.h with this game's places.
// The file is read by main+0xfe7360, called from 0xfe7080; a view's copy is made by main+0x1079000; the scene, the weather and the time of day
// write theirs into it in main+0x1008a80.
#pragma once
#include <iterator>

#include "nxrt/monolith/graphics_config.h"
#include "xc3_graphics_rows.h"

namespace xc3::graphics_config {

inline constexpr nxrt::monolith::graphics_config::Layout kLayout = {
    .section = "xc3", .rows = kRows, .places = kPlaces, .count = kCount, .groups = kGroups, .group_count = std::size(kGroups),
    .note = "# Xenoblade Chronicles 3: changes to the game's graphics settings. The settings menu writes this file (tab \"Advanced\").\n"
            "# It can also be edited here: the game takes changes over within a second or two while it runs. Only what differs from the game's own\n"
            "# value is needed. The menu writes the whole file anew, so keep notes of your own in another file.\n"
            "#     name  type = value(s)          int: 0 off, 1 on    float: a number    vec3, vec4: colours, red green blue (alpha), 1 = full\n"
            "#     ... always                     also when it is the game's own value: scenes can then not change it\n"
            "# If the game does not start any more: delete this file, or put  graphics_config = false  under [xc3] in nxrt.ini.\n",
    .manager = 0x70, .view = 0x4e60, .views = 0x1a8,
    .read = 0xfe7124, .read_has_manager = true, .new_view = 0xfec038, .new_view_reg = 22, .new_view_offset = 0x88,
    .prepare = 0xfee220, .after_scene = 0xfee3f8, .after_scene_view = 0};

inline void install(uint64_t main_base) { nxrt::monolith::graphics_config::install(main_base, kLayout); }

}  // namespace xc3::graphics_config
