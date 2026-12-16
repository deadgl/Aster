// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdbool.h>
#include "../../kernel/display_link.h"

// gpu/host/display_out.hpp requires the protocol version in word c.
// The bridge waits for completion itself, so it sends no release fence.
static inline struct DisplayPacket display_state(bool visible) {
    return (struct DisplayPacket){kDisplayShowing,visible,0,kDisplayVersion,0};
}

static inline bool display_header(struct DisplayPacket p,bool has_fd) {
    bool buffer=p.a || p.b;
    if (p.magic==kDisplayBuffer) return buffer && p.c && p.d && !has_fd;
    if (p.magic!=kDisplayFrame) return false;
    if (!buffer) return !p.c && !p.d && !has_fd; // hide the GPU layer
    return p.c && !(p.d & ~(kDisplayAcquireFence|kDisplayReleaseFences)) &&
        has_fd==!!(p.d & kDisplayAcquireFence);
}
