// SPDX-License-Identifier: GPL-3.0-or-later
// The game's renderer worker ("firehawk renderer", main+0x2dc60) waits on an event for its jobs. Its constructor (main+0x2d780) makes that event
// already signalled, starts the thread and only then clears the event. A thread that is running before the clear takes the signal and works on
// a job that is not there: a read of 0x724 at main+0x2ef70, seen once in eight starts. On the console the order holds by its scheduling; the
// game's other workers clear the event before they start the thread. Made not signalled, the event has from the start the state the constructor
// leaves it in.
#pragma once
#include <cstdint>

#include "nxrt/abi.h"

namespace xc3 {

// Entry of main+0xfa34e0: event object x0, manual clear x1, signalled at the start x2.
inline int worker_event_hook(::Ctx* c, uint64_t, void*) {
    constexpr uint32_t kFromWorker = 0x2d818;   // where the constructor's call returns to; main is loaded at a multiple of 4 GiB
    if (static_cast<uint32_t>(c->x[30]) == kFromWorker) c->x[2] = 0;
    return 0;
}

}  // namespace xc3
