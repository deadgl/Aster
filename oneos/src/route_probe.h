// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "supervisor.h"
#include "touch_trial.h"
#include "device_route.h"

enum { MAX_SOURCES = 16, MAX_CONTACTS = 64 };
typedef struct {
    int fd, slots, direct;
    char node[32];
} contact_source;
typedef struct {
    contact_source sources[MAX_SOURCES];
    int count;
    bool incomplete;
    unsigned panels, active;
} route_probe;

// All DRM descriptors belong to the read-only inventory. Never request master,
// change client capabilities, read framebuffer contents or perform a commit.
static inline void report_caps(int fd, const char *card) {
    struct drm_get_cap caps[] = {
        {.capability=DRM_CAP_PRIME}, {.capability=DRM_CAP_DUMB_BUFFER},
        {.capability=DRM_CAP_ADDFB2_MODIFIERS}
    };
    const char *labels[] = {"prime_import", "dumb_buffer", "modifiers"};
    printf("DRM caps %s",card);
    for (unsigned i=0; i<sizeof caps/sizeof *caps; i++) {
        if (ioctl(fd, DRM_IOCTL_GET_CAP, &caps[i])) printf(" %s=unknown",labels[i]);
        else printf(" %s=%d",labels[i],i==0 ? !!(caps[i].value&DRM_PRIME_CAP_IMPORT) : !!caps[i].value);
    }
    putchar('\n');
}

static inline void report_controller(route_probe *r, int fd, const char *card,
                                     const struct drm_mode_get_connector *c) {
    struct drm_mode_crtc crtc;
    r->panels++;
    printf("DSI route %s connector=%u encoder=%u",card,c->connector_id,c->encoder_id);
    bool active=read_controller(fd,c->encoder_id,&crtc);
    if (!crtc.crtc_id) {
        puts(" crtc=unknown");
        return;
    }
    printf(" crtc=%u",crtc.crtc_id);
    if (!active) {
        puts(" mode=unknown");
        return;
    }
    printf(" mode=%ux%u",crtc.mode.hdisplay,crtc.mode.vdisplay);
    if (crtc.mode.vrefresh) printf(" nominal_hz=%u\n",crtc.mode.vrefresh);
    else puts(" nominal_hz=unknown");
    r->active++;
}

static inline void add_contact_source(route_probe *r,int fd,const char *node) {
    struct input_absinfo slot={0};
    int direct=direct_touch(fd);
    if (r->count>=MAX_SOURCES || strlen(node)>=sizeof r->sources[0].node ||
        ioctl(fd,EVIOCGABS(ABS_MT_SLOT),&slot) || slot.minimum!=0 ||
        slot.maximum<0 || slot.maximum>=MAX_CONTACTS) {
        r->incomplete=true;
        printf("Touch source %s slots=unknown\n",node);
        return;
    }
    int copy=fcntl(fd,F_DUPFD_CLOEXEC,3);
    if (copy<0) {r->incomplete=true;return;}
    contact_source *s=&r->sources[r->count++];
    s->fd=copy;
    s->direct=direct;
    s->slots=slot.maximum+1;
    memcpy(s->node,node,strlen(node)+1);
    printf("Touch source %s slots=%d direct=%s\n",node,s->slots,direct<0?"unknown":direct?"1":"0");
}

// Do not read the evdev event stream. Poll only tracking-slot occupancy.
// No coordinates, tracking IDs, names, pressure or timestamps enter the log.
static inline int contacts_now(const contact_source *s) {
    int32_t slots[MAX_CONTACTS+1];
    slots[0]=ABS_MT_TRACKING_ID;
    for (int i=1;i<=s->slots;i++) slots[i]=-2;
    size_t bytes=(size_t)(s->slots+1)*sizeof slots[0];
    if (ioctl(s->fd,EVIOCGMTSLOTS(bytes),slots)<0) return -1;
    int count=0;
    for (int i=1;i<=s->slots;i++) {
        if (slots[i]<-1) return -1;
        if (slots[i]>=0) count++;
    }
    return count;
}

static inline bool try_touch(route_probe *r) {
    if (!r->count || r->incomplete) {
        puts("Touch trial: incomplete inventory");
        return false;
    }
    puts("Release the screen. Wait for READY. Timeout 15 s.");
    fflush(stdout);
    int64_t start=millis();
    touch_trial t={.last=start,.start=start,.since=start};
    for (;;) {
        int total=0;
        unsigned source=0;
        for (int i=0;i<r->count;i++) {
            int n=contacts_now(&r->sources[i]);
            if (n<0) {total=-1;break;}
            if (n) source=(unsigned)i+1;
            total+=n;
        }
        switch (tap_sample(&t,millis(),source,total)) {
            case TAP_READY:
                puts("READY. Tap a blank area once, then lift your finger.");
                fflush(stdout);
                break;
            case TAP_FIRST:
                puts("Tap once more, then lift your finger.");
                fflush(stdout);
                break;
            case TAP_DONE:
                printf("Touch trial: observed %s\n",r->sources[t.candidate-1].node);
                if (r->sources[t.candidate-1].direct!=1) {
                    puts("Touch source is not confirmed as direct.");
                    return false;
                }
                return true;
            case TAP_LOST: puts("Touch trial: unavailable");return false;
            case TAP_TIMEOUT: puts("Touch trial: timeout");return false;
            case TAP_AMBIGUOUS: puts("Touch trial: ambiguous");return false;
            case TAP_WAIT: break;
        }
        usleep(10000);
    }
}

static inline bool finish_route(route_probe *r) {
    bool ok=try_touch(r);
    int direct=0;
    for (int i=0;i<r->count;i++) {
        if (r->sources[i].direct<0) ok=false;
        if (r->sources[i].direct==1) direct++;
    }
    while (r->count) close(r->sources[--r->count].fd);
    return ok && direct==1 && r->panels==1 && r->active==1;
}
