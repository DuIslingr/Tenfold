// SPDX-License-Identifier: GPL-3.0-or-later
// A wider picture (nxrt/monolith/wide.h): where the cameras, the UI's pieces and its masks are worked out.
#pragma once
#include "nxrt/monolith/wide.h"

namespace xc3::wide {
inline constexpr nxrt::monolith::wide::Row kRows[] = {
    {0x114f560, 21, 19}, {0x1153d98, 21, 19}, {0x1155f68, 0, 19}, {0x1156238, 8, 20}, {0x1156438, 8, 0}, {0x11566e0, 8, 0}, {0x115688c, 8, 19},
    {0x1156b48, 8, 20}, {0x1156d40, 8, 20}, {0x1156fcc, 8, 20}, {0x1157224, 8, 0}, {0x1157498, 8, 0}, {0x1157708, 8, 0}, {0x115a920, 20, 19},
    {0x1162f9c, 21, 19},
};
inline constexpr uint16_t kMatrices[] = {0x5d0, 0x610, 0x650, 0x690, 0x710};

inline float screen_width(const ::Ctx* c) {   // the UI (x22) has the width for each kind of target the piece (x19) may be drawn into
    const uint64_t kind = nxrt::monolith::wide::read<uint8_t>(c->x[19] + 0x126) & 0xf;
    return nxrt::monolith::wide::read<float>(c->x[22] + 0x7b8 + kind * 4);
}
inline constexpr nxrt::monolith::wide::Places kPlaces = {
    .camera = 0xfccf94, .camera_reg = 4, .culling = 0x1468bcc,
    .ui_cameras = 0x1174a98, .matrices = kMatrices, .matrix_count = 5, .tilted_camera = 0x1174d34,
    .rows = kRows, .row_count = sizeof kRows / sizeof kRows[0], .picture_file = 0x118,
    .clip = 0x11624d8, .clip_piece = 19, .clip_at = 0x570, .screen_width = screen_width,
    .mask = 0x1162908, .mask_at = 0, .save_picture = 0x108d19c};
inline void install(uint64_t main_base) { nxrt::monolith::wide::install(main_base, "xc3", kPlaces); }
inline constexpr nxrt::play::GameChoice kRow = nxrt::monolith::wide::row("xc3");
}  // namespace xc3::wide
