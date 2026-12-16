// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdbool.h>
#include <stdint.h>

// A trial observes only the number of active contacts on each readable node.
// A node is a candidate for this session, never a persistent device ID.
enum tap_result { TAP_WAIT, TAP_READY, TAP_FIRST, TAP_DONE, TAP_AMBIGUOUS, TAP_LOST, TAP_TIMEOUT };
typedef struct {
    int64_t start, last, since;
    unsigned candidate, taps;
    bool ready, pressed;
} touch_trial;

static inline enum tap_result tap_sample(touch_trial *t, int64_t now,
                                         unsigned node, int contacts) {
    if (now < 0 || now < t->last || now < t->start || contacts < 0) return TAP_LOST;
    if (now - t->start >= 15000) return TAP_TIMEOUT;
    t->last = now;
    if (!t->ready) {
        // Ignore the finger used to start the test. Require a quiet baseline.
        if (contacts) t->since = now;
        if (now - t->since < 300) return TAP_WAIT;
        t->ready = true;
        return TAP_READY;
    }
    if (contacts) {
        if (contacts > 1 || !node || (t->candidate && t->candidate != node))
            return TAP_AMBIGUOUS;
        if (!t->pressed) {
            if (t->taps && (now - t->since < 100 || t->taps >= 2)) return TAP_AMBIGUOUS;
            t->candidate = node;
            t->pressed = true;
            t->since = now;
        }
        return TAP_WAIT;
    }
    if (t->pressed) {
        t->pressed = false;
        bool valid = now - t->since >= 30;
        if (valid) t->taps++;
        t->since = now;
        if (valid && t->taps == 1) return TAP_FIRST;
    }
    return t->taps >= 2 && now - t->since >= 250 ? TAP_DONE : TAP_WAIT;
}
