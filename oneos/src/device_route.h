// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <linux/input.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>

// A read can contain unrelated DRM events. A timeout, a stale completion or
// a vblank alone cannot authorize reuse of the previous scanout buffer.
static inline int flip_complete(const void *events,size_t bytes,uint64_t ticket,uint32_t crtc) {
    const unsigned char *p=events;
    int matched=0;
    if (!p || !bytes || !ticket || !crtc) return -1;
    while (bytes) {
        struct drm_event h;
        if (bytes<sizeof h) return -1;
        memcpy(&h,p,sizeof h);
        if (h.length<sizeof h || h.length>bytes) return -1;
        if (h.type==DRM_EVENT_FLIP_COMPLETE) {
            struct drm_event_vblank flip;
            if (h.length<sizeof flip) return -1;
            memcpy(&flip,p,sizeof flip);
            if (flip.user_data==ticket && flip.crtc_id==crtc) matched=1;
        }
        bytes-=h.length;
        p+=h.length;
    }
    return matched;
}

// These queries are also used by the standalone, read-only probe. A device
// number, name, axis range or enumeration order is not a touchscreen identity.
static inline int direct_touch(int fd) {
    unsigned char props[(INPUT_PROP_MAX+8)/8]={0};
    if (ioctl(fd,EVIOCGPROP(sizeof props),props)<0) return -1;
    return !!(props[INPUT_PROP_DIRECT/8] & (1u<<(INPUT_PROP_DIRECT%8)));
}

static inline bool read_controller(int fd,uint32_t encoder,struct drm_mode_crtc *out) {
    struct drm_mode_get_encoder e={.encoder_id=encoder};
    *out=(struct drm_mode_crtc){0};
    if (!encoder || ioctl(fd,DRM_IOCTL_MODE_GETENCODER,&e) ||
        e.encoder_id!=encoder || !e.crtc_id) return false;
    out->crtc_id=e.crtc_id;
    return !ioctl(fd,DRM_IOCTL_MODE_GETCRTC,out) && out->crtc_id==e.crtc_id &&
           out->mode_valid && out->mode.hdisplay && out->mode.vdisplay;
}

typedef struct {
    uint32_t connector, encoder, crtc, index;
    struct drm_mode_modeinfo mode;
} active_path;

// Read the mode in use, not the highest advertised mode. Do not ask the
// connector to reprobe, pick a spare CRTC or guess its position in the mask.
static inline bool active_dsi(int fd,active_path *out) {
    uint32_t connectors[64]={0},crtcs[32]={0};
    struct drm_mode_card_res res={
        .count_connectors=64, .connector_id_ptr=(uintptr_t)connectors,
        .count_crtcs=32, .crtc_id_ptr=(uintptr_t)crtcs
    };
    active_path found={0};
    if (ioctl(fd,DRM_IOCTL_MODE_GETRESOURCES,&res) ||
        res.count_connectors>64 || res.count_crtcs>32) return false;
    for (uint32_t i=0;i<res.count_connectors;i++) {
        struct drm_mode_modeinfo ignore={0};
        struct drm_mode_get_connector c={
            .connector_id=connectors[i], .count_modes=1, .modes_ptr=(uintptr_t)&ignore
        };
        if (!connectors[i] || ioctl(fd,DRM_IOCTL_MODE_GETCONNECTOR,&c) ||
            c.connector_id!=connectors[i]) return false;
        if (c.connection!=1 || c.connector_type!=DRM_MODE_CONNECTOR_DSI) continue;
        struct drm_mode_crtc controller;
        if (found.connector || !read_controller(fd,c.encoder_id,&controller)) return false;
        uint32_t idx=0;
        while (idx<res.count_crtcs && crtcs[idx]!=controller.crtc_id) idx++;
        if (idx==res.count_crtcs) return false;
        found=(active_path){c.connector_id,c.encoder_id,controller.crtc_id,idx,controller.mode};
    }
    if (!found.connector) return false;
    *out=found;
    return true;
}

static inline bool same_dsi(const active_path *a,const active_path *b) {
    const struct drm_mode_modeinfo *x=&a->mode,*y=&b->mode;
    return a->connector==b->connector && a->encoder==b->encoder &&
        a->crtc==b->crtc && a->index==b->index &&
        x->hdisplay==y->hdisplay && x->vdisplay==y->vdisplay &&
        x->clock==y->clock && x->vrefresh==y->vrefresh && x->flags==y->flags &&
        x->hsync_start==y->hsync_start && x->hsync_end==y->hsync_end &&
        x->vsync_start==y->vsync_start && x->vsync_end==y->vsync_end &&
        x->htotal==y->htotal && x->vtotal==y->vtotal &&
        x->hskew==y->hskew && x->vscan==y->vscan;
}
