// SPDX-License-Identifier: GPL-3.0-or-later
// Title screen, "To DLC" (+). The game plays the button's "push" animation, 50 frames of the menu's 30 a second, and its end signals an event
// whose handler asks "go to Future Redeemed?". Nothing is loaded or checked meanwhile. The event is signalled with the press instead: the
// question opens at once and the animation runs on behind it.
#pragma once
#include <cstdint>
#include <cstring>

#include "nxrt/abi.h"
#include "nxrt/hooks.h"

namespace xc3::title {

inline uint64_t g_main = 0;

inline void call(::Ctx* c, uint32_t offset, uint64_t x0) {
    c->x[0] = x0;
    c->x[30] = g_main + offset;   // only for traces: the call comes back here, not there
    call_indirect(c, g_main + offset);
}

// Entry of main+0xb8c370, the press: x0 the handler, the title screen at +8. The function only calls main+0xb8bb00 (title screen) and returns 1.
inline int on_press(::Ctx* c, uint64_t, void*) {
    const auto rd = [](uint64_t a) { uint64_t v; std::memcpy(&v, reinterpret_cast<const void*>(static_cast<uintptr_t>(a)), sizeof v); return v; };
    const uint64_t title = rd(c->x[0] + 8), lr = c->x[30];
    call(c, 0xb8bb00, title);
    const uint64_t layout = rd(title + 2600);
    if (*reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(layout + 1729)) == 1)   // the button is there: the animation was started
        call(c, 0x5a9420, rd(title + 512));                                              // the event's signal, as the animation's end does it
    c->x[0] = 1;
    c->x[30] = lr;
    return 1;
}

// Entry of main+0x973180, that animation's end: it has been signalled already. A second time could repeat the answer to the question.
inline int on_push_end(::Ctx*, uint64_t, void*) { return 1; }

inline void install(uint64_t main_base) {
    g_main = main_base;
    nxrt::hook_add_entry(main_base + 0xb8c370, on_press);
    nxrt::hook_add_entry(main_base + 0x973180, on_push_end);
}

}  // namespace xc3::title
