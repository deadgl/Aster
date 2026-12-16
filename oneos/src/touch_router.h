// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <linux/input.h>
#include "drm_util.h"

// kernel/iokit.cpp touch_from_host accepts IDs 0..4. Linux slot numbers may
// be much higher even when just one finger is touching the screen.
enum { GUEST_FINGERS=5, MAX_TOUCH_SLOTS=64, TOUCH_BATCH=2*GUEST_FINGERS };
typedef struct {
    int tid, sent_tid, finger, x, y, last_x, last_y;
    bool dirty, ignored;
} touch_point;
typedef struct {
    int slot, count;
    bool dropped;
    touch_point points[MAX_TOUCH_SLOTS];
} touch_router;
typedef struct { unsigned finger,phase; int x,y; } touch_update;

static inline void reset_touch(touch_router *t,int count) {
    *t=(touch_router){.count=count>0 && count<=MAX_TOUCH_SLOTS ? count : 0};
    for (int i=0;i<t->count;i++)
        t->points[i]=(touch_point){.tid=-1,.sent_tid=-1,.finger=-1};
}

static inline int cancel_touch(touch_router *t,touch_update out[TOUCH_BATCH]) {
    int n=0;
    for (int i=0;i<t->count;i++) {
        touch_point *p=&t->points[i];
        if (p->finger>=0)
            out[n++]=(touch_update){(unsigned)p->finger,TOUCH_PHASE_CANCEL,p->last_x,p->last_y};
    }
    reset_touch(t,t->count);
    return n;
}

static inline int route_touch(touch_router *t,unsigned type,unsigned code,int value,
                              touch_update out[TOUCH_BATCH]) {
    if (type==EV_SYN && code==SYN_DROPPED) {
        int n=cancel_touch(t,out);
        t->dropped=true;
        return n;
    }
    if (t->dropped) {
        if (type==EV_SYN && code==SYN_REPORT) t->dropped=false;
        return 0;
    }
    if (type==EV_ABS) {
        if (code==ABS_MT_SLOT) {
            t->slot=(value>=0 && value<t->count)?value:-1;
        } else if (t->slot>=0 && t->slot<t->count) {
            touch_point *p=&t->points[t->slot];
            if (code==ABS_MT_TRACKING_ID) {
                if (p->tid!=value) p->ignored=false;
                p->tid=value;
            } else if (code==ABS_MT_POSITION_X) p->x=value;
            else if (code==ABS_MT_POSITION_Y) p->y=value;
            else return 0;
            p->dirty=true;
        }
        return 0;
    }
    if (type!=EV_SYN || code!=SYN_REPORT) return 0;
    int n=0;
    bool used[GUEST_FINGERS]={0};
    // Send releases before assigning IDs, independent of slot order.
    for (int i=0;i<t->count;i++) {
        touch_point *p=&t->points[i];
        if (p->finger<0) continue;
        if (p->sent_tid!=p->tid) {
            out[n++]=(touch_update){(unsigned)p->finger,TOUCH_PHASE_UP,p->last_x,p->last_y};
            p->finger=-1;
        } else used[p->finger]=true;
    }
    for (int i=0;i<t->count;i++) {
        touch_point *p=&t->points[i];
        if (!p->dirty) continue;
        p->dirty=false;
        if (p->tid<0 || p->ignored) continue;
        unsigned phase=TOUCH_PHASE_MOVE;
        if (p->finger<0) {
            int f=0;
            while (f<GUEST_FINGERS && used[f]) f++;
            // Do not start a sixth contact halfway through its motion.
            if (f==GUEST_FINGERS) {p->ignored=true;continue;}
            p->finger=f;
            p->sent_tid=p->tid;
            used[f]=true;
            phase=TOUCH_PHASE_DOWN;
        }
        p->last_x=p->x;
        p->last_y=p->y;
        out[n++]=(touch_update){(unsigned)p->finger,phase,p->x,p->y};
    }
    return n;
}
