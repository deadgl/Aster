// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool released, holding, passed;
    int64_t start;
} chord_t;

// Require a baseline release and both keys held continuously, independent of
// auto-repeat. A lost device invalidates the entire observation.
static inline bool chord_sample(chord_t *c, int64_t now, bool valid, bool up, bool down) {
    if (!valid || (c->holding && now < c->start)) { *c=(chord_t){0}; return false; }
    if (!up && !down) c->released=true;
    if (!up || !down) { c->holding=false; return false; }
    if (!c->released) return false;
    if (!c->holding) { c->holding=true; c->start=now; }
    return c->passed=(now-c->start>=1500);
}

typedef struct {
    bool root, internal_panel, compositor_handoff, linear_buffer, touch, chord,
         audio_route, thermal_monitor, original_state, restore_verified, private_mounts;
} preflight_t;

static inline bool may_transition(const preflight_t *p) {
    return p->root && p->internal_panel && p->compositor_handoff && p->linear_buffer &&
           p->touch && p->chord && p->audio_route && p->thermal_monitor &&
           p->original_state && p->restore_verified && p->private_mounts;
}
