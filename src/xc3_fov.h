// SPDX-License-Identifier: GPL-3.0-or-later
// Field of view (nxrt/monolith/fov.h): where the cameras that circle a character hand on their angle. The game has three of one design, each with
// its own angle at +0xc4 and the one for this frame at +0xb4. The first in its list is the normal one; when the other two are used is not known.
#pragma once
#include "nxrt/monolith/fov.h"

namespace xc3::fov {
inline constexpr uint32_t kPlaces[] = {0x2bae7c, 0x2b7534, 0x2c3b18};
inline void install(uint64_t main_base) { nxrt::monolith::fov::install(main_base, "xc3", kPlaces); }
inline constexpr nxrt::play::GameChoice kRow = nxrt::monolith::fov::row("xc3");
}  // namespace xc3::fov
