// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// One previously unused plane. Only the selected plane can appear in a commit.
// The parent owns the card, test buffer and original property snapshot.
#include <drm/drm_fourcc.h>
#include <stdio.h>
#include <sys/mman.h>
#include "../src/device_route.h"
#include "../src/supervisor.h"
#include "access.h"

enum { FB, CRTC, SX, SY, SW, SH, DX, DY, DW, DH, NPROP };
static const char *const prop_names[NPROP] = {
    "FB_ID","CRTC_ID","SRC_X","SRC_Y","SRC_W","SRC_H","CRTC_X","CRTC_Y","CRTC_W","CRTC_H"
};
typedef struct {
    uint32_t id, props[NPROP];
    uint64_t state[NPROP];
} plane_snapshot;
typedef struct {
    int fd;
    active_path path;
    bool (*route)(int,active_path *);
    uint32_t background, original_fb, handle, fb, width, height, format;
    plane_snapshot idle;
    uint64_t pattern[NPROP];
    bool validated, removed;
    int (*cancelled)(void *);
} lab;

static bool properties(int fd, uint32_t object, uint32_t kind, const char *const *names,
                       unsigned count, uint32_t *ids, uint64_t *values) {
    uint32_t keys[512]={0};
    uint64_t vals[512]={0};
    struct drm_mode_obj_get_properties q={
        .obj_id=object,.obj_type=kind,.count_props=512,
        .props_ptr=(uintptr_t)keys,.prop_values_ptr=(uintptr_t)vals
    };
    if (ioctl(fd,DRM_IOCTL_MODE_OBJ_GETPROPERTIES,&q) || q.count_props>512) return false;
    unsigned found=0;
    memset(ids,0,count*sizeof(*ids));
    for (unsigned i=0;i<q.count_props && found<count;i++) {
        struct drm_mode_get_property p={.prop_id=keys[i]};
        if (ioctl(fd,DRM_IOCTL_MODE_GETPROPERTY,&p)) return false;
        for (unsigned j=0;j<count;j++) {
            if (!strncmp(p.name,names[j],sizeof p.name) && !ids[j]) {
                ids[j]=keys[i]; values[j]=vals[i]; found++;
            }
        }
    }
    return found==count;
}

static bool single(lab *s,uint32_t id,uint32_t kind,const char *name,uint64_t *value) {
    uint32_t prop=0;
    return properties(s->fd,id,kind,&name,1,&prop,value);
}

static bool snapshot(lab *s,uint32_t id,plane_snapshot *p) {
    p->id=id;
    return properties(s->fd,id,DRM_MODE_OBJECT_PLANE,prop_names,NPROP,p->props,p->state);
}

static bool unchanged(lab *s) {
    active_path now;
    struct drm_mode_get_plane p={.plane_id=s->background};
    uint64_t on=0;
    return s->background && s->original_fb && s->route(s->fd,&now) && same_dsi(&s->path,&now) &&
        single(s,now.crtc,DRM_MODE_OBJECT_CRTC,"ACTIVE",&on) && on==1 &&
        !ioctl(s->fd,DRM_IOCTL_MODE_GETPLANE,&p) &&
        p.crtc_id==now.crtc && p.fb_id==s->original_fb;
}

static bool idle_now(lab *s) {
    plane_snapshot p={0};
    return s->idle.id && s->idle.id!=s->background && snapshot(s,s->idle.id,&p) &&
        !p.state[FB] && !p.state[CRTC] && !memcmp(p.props,s->idle.props,sizeof p.props) &&
        !memcmp(p.state,s->idle.state,sizeof p.state);
}

static bool sequence(lab *s) {
    struct drm_crtc_get_sequence a={.crtc_id=s->path.crtc}, b=a;
    if (ioctl(s->fd,DRM_IOCTL_CRTC_GET_SEQUENCE,&a) || !a.active) {
        printf("Vblank unavailable (%s)\n",strerror(errno));
        return false;
    }
    usleep(320000);
    if (ioctl(s->fd,DRM_IOCTL_CRTC_GET_SEQUENCE,&b) || !b.active || b.sequence<=a.sequence ||
        b.sequence_ns<=a.sequence_ns || a.sequence_ns<0) {
        puts("Vblank did not advance reliably");
        return false;
    }
    printf("Live CRTC %u  %llu vblanks / %.1f ms\n",s->path.crtc,
           (unsigned long long)(b.sequence-a.sequence),(b.sequence_ns-a.sequence_ns)/1000000.);
    return true;
}

static bool make_pattern(lab *s) {
    // Small, still, opaque and premultiplied. No modification of a scanned-out buffer.
    static const uint32_t bars[]={0xffdf705a,0xffdda755,0xff72c88b,0xff49b7cd,0xff8175d5,0xffe0e5eb};
    struct drm_mode_create_dumb b={.width=s->width,.height=s->height,.bpp=32};
    if (ioctl(s->fd,DRM_IOCTL_MODE_CREATE_DUMB,&b)) return false;
    s->handle=b.handle;
    if (!b.handle || b.pitch<s->width*4 || b.pitch%4 || b.size>8*1024*1024 ||
        b.size<(uint64_t)b.pitch*s->height) return false;
    struct drm_mode_map_dumb m={.handle=b.handle};
    if (ioctl(s->fd,DRM_IOCTL_MODE_MAP_DUMB,&m) || m.offset>INT64_MAX) return false;
    uint8_t *mem=mmap(NULL,b.size,PROT_READ|PROT_WRITE,MAP_SHARED,s->fd,(off_t)m.offset);
    if (mem==MAP_FAILED) return false;
    for (uint32_t y=0;y<s->height;y++) {
        uint32_t *row=(uint32_t *)(mem+y*b.pitch);
        for (uint32_t x=0;x<s->width;x++)
            row[x]=(x<3 || y<3 || x+3>=s->width || y+3>=s->height)?0xff212737:bars[x*6/s->width];
    }
    if (munmap(mem,b.size)) return false;
    struct drm_mode_fb_cmd2 fb={.width=s->width,.height=s->height,.pixel_format=s->format,
                                .handles={b.handle},.pitches={b.pitch}};
    if (ioctl(s->fd,DRM_IOCTL_MODE_ADDFB2,&fb) || !fb.fb_id) return false;
    s->fb=fb.fb_id;
    printf("ADDFB2 %ux%u %.4s pitch=%u\n",s->width,s->height,(const char *)&s->format,b.pitch);
    return true;
}

static bool drop_pattern(lab *s) {
    // Never remove a framebuffer which may still be on a plane.
    if (s->fb && ioctl(s->fd,DRM_IOCTL_MODE_RMFB,&s->fb)) return false;
    s->fb=0;
    struct drm_mode_destroy_dumb d={.handle=s->handle};
    if (s->handle && ioctl(s->fd,DRM_IOCTL_MODE_DESTROY_DUMB,&d)) return false;
    s->handle=0;
    return true;
}

enum proposal { CHECK_ADD, CHECK_REMOVE, ADD_BARS, REMOVE_BARS };
static bool submit(lab *s,enum proposal op) {
    bool add=op==CHECK_ADD || op==ADD_BARS, test=op==CHECK_ADD || op==CHECK_REMOVE;
    if (!s->idle.id || s->idle.id==s->background || s->idle.state[FB] || s->idle.state[CRTC] ||
        !s->fb || s->pattern[FB]!=s->fb || s->pattern[CRTC]!=s->path.crtc ||
        (!test && !s->validated)) { errno=EINVAL; return false; }
    uint32_t count=NPROP;
    uint64_t ticket=add ? 0x41535401 : 0x41535402;
    struct drm_mode_atomic req={
        .flags=test?DRM_MODE_ATOMIC_TEST_ONLY:DRM_MODE_PAGE_FLIP_EVENT,
        .count_objs=1,.objs_ptr=(uintptr_t)&s->idle.id,.count_props_ptr=(uintptr_t)&count,
        .props_ptr=(uintptr_t)s->idle.props,.prop_values_ptr=(uintptr_t)(add?s->pattern:s->idle.state),
        .user_data=test?0:ticket
    };
    if (ioctl(s->fd,DRM_IOCTL_MODE_ATOMIC,&req)) return false;
    if (test) return true;
    // A blocking commit plus a matching event. A stale add event cannot confirm removal.
    int64_t deadline=millis()+650;
    struct pollfd p={.fd=s->fd,.events=POLLIN};
    for (;;) {
        int64_t left=deadline-millis();
        if (left<=0 || left>650 || poll(&p,1,(int)left)<=0 || !(p.revents&POLLIN)) break;
        char events[4096];
        ssize_t n=read(s->fd,events,sizeof events);
        if (n<=0) break;
        int matched=flip_complete(events,(size_t)n,ticket,s->path.crtc);
        if (matched<0) break;
        if (matched) return true;
    }
    errno=ETIMEDOUT;
    return false;
}

static bool prepare(lab *s) {
    struct drm_set_client_cap cap={.capability=DRM_CLIENT_CAP_ATOMIC,.value=1};
    if (ioctl(s->fd,DRM_IOCTL_SET_CLIENT_CAP,&cap)) {
        printf("Atomic KMS unavailable (%s)\n",strerror(errno)); return false;
    }
    if (!s->route(s->fd,&s->path)) { puts("No unique active internal route"); return false; }
    unsigned w=s->path.mode.hdisplay,h=s->path.mode.vdisplay;
    printf("Route connector=%u encoder=%u crtc=%u  %ux%u @ %u Hz nominal\n",
        s->path.connector,s->path.encoder,s->path.crtc,w,h,s->path.mode.vrefresh);
    if (w<320 || h<320 || s->path.index>=32) return false;
    bool clocks=sequence(s);
    uint32_t ids[256]={0};
    struct drm_mode_get_plane_res res={.plane_id_ptr=(uintptr_t)ids,.count_planes=256};
    if (ioctl(s->fd,DRM_IOCTL_MODE_GETPLANERESOURCES,&res) || res.count_planes>256) return false;
    struct {uint32_t id, format;} free_planes[256];
    unsigned candidates=0;
    for (unsigned i=0;i<res.count_planes;i++) {
        uint32_t formats[256]={0};
        struct drm_mode_get_plane p={.plane_id=ids[i],.count_format_types=256,
                                     .format_type_ptr=(uintptr_t)formats};
        uint64_t type=0;
        if (ioctl(s->fd,DRM_IOCTL_MODE_GETPLANE,&p) || p.count_format_types>256 ||
            !single(s,p.plane_id,DRM_MODE_OBJECT_PLANE,"type",&type)) return false;
        if (!(p.possible_crtcs&(1u<<s->path.index))) continue;
        if (p.crtc_id==s->path.crtc && p.fb_id && type!=2 && (!s->background || type==1)) {
            s->background=p.plane_id;
            s->original_fb=p.fb_id;
        }
        if (type!=0 || p.crtc_id || p.fb_id) continue; // Only an idle overlay, never primary/cursor.
        uint32_t format=0;
        for (unsigned j=0;j<p.count_format_types;j++) {
            if (formats[j]==DRM_FORMAT_XRGB8888) {format=formats[j];break;}
            if (formats[j]==DRM_FORMAT_ARGB8888) format=formats[j];
        }
        if (format) {
            free_planes[candidates].id=p.plane_id;
            free_planes[candidates++].format=format;
        }
    }
    printf("Planes %u  background=%u  free RGB overlays=%u\n",res.count_planes,s->background,candidates);
    if (!s->background || !candidates) return false;
    s->width=(w>768?384:w/2)&~7u; s->height=96;
    for (unsigned i=0;i<candidates;i++) {
        if (!snapshot(s,free_planes[i].id,&s->idle) || s->idle.state[FB] || s->idle.state[CRTC]) continue;
        if (s->format!=free_planes[i].format) {
            if (!drop_pattern(s)) return false;
            s->format=free_planes[i].format;
            if (!make_pattern(s)) {printf("Buffer unavailable (%s)\n",strerror(errno));return false;}
        }
        uint64_t proposal[NPROP]={s->fb,s->path.crtc,0,0,(uint64_t)s->width<<16,(uint64_t)s->height<<16,
                                 ((w-s->width)/2)&~1u,((h-s->height)/2)&~1u,s->width,s->height};
        memcpy(s->pattern,proposal,sizeof proposal);
        if (!submit(s,CHECK_ADD)) {
            int e=errno;
            printf("Atomic TEST_ONLY plane=%u errno=%d (%s)\n",s->idle.id,e,strerror(e));
            if (e==EACCES || e==EPERM || e==EBUSY) {
                explain_refusal(s->fd,s->path.connector,s->path.crtc,s->idle.id,e);
                return false;
            }
            continue;
        }
        if (!submit(s,CHECK_REMOVE)) {
            int e=errno;
            printf("Restore TEST_ONLY plane=%u errno=%d (%s)\n",s->idle.id,e,strerror(e));
            if (e==EACCES || e==EPERM || e==EBUSY)
                explain_refusal(s->fd,s->path.connector,s->path.crtc,s->idle.id,e);
            return false;
        }
        if (!idle_now(s) || !clocks || !unchanged(s)) return false;
        printf("TEST_ONLY add and idle snapshot accepted on plane %u\n",s->idle.id);
        return true;
    }
    return false;
}

// A revoked lease can still be open and a readable plane can belong to another
// client. Check both while the child is alive. Keep driver probes off the
// supervisor's heartbeat and volume-key path.
static bool access_retained(lab *s,bool *known) {
    enum kms_scope scope=query_scope(s->fd,s->path.connector,s->path.crtc,s->idle.id,false);
    if (scope==SCOPE_ROUTE) *known=true;
    // Some drivers do not expose GET_LEASE. Never downgrade a known grant
    // to an unobservable one, or accept a denied or incomplete grant.
    return scope==SCOPE_ROUTE || (scope==SCOPE_UNKNOWN && !*known);
}

static bool bars_attached(lab *s) {
    struct drm_mode_get_plane p={.plane_id=s->idle.id};
    return s->idle.id && s->fb && s->path.crtc &&
        !ioctl(s->fd,DRM_IOCTL_MODE_GETPLANE,&p) && p.plane_id==s->idle.id &&
        p.fb_id==s->fb && p.crtc_id==s->path.crtc;
}

// The child performs the sole display operation. Only the supervisor rolls back.
static int show_worker(int pulse,void *ctx) {
    lab *s=ctx;
    bool known=false;
    if (!s->validated || !access_retained(s,&known) || !unchanged(s) || !idle_now(s) ||
        !submit(s,CHECK_ADD) || (s->cancelled && s->cancelled(s)) ||
        !idle_now(s) || !submit(s,ADD_BARS) || !bars_attached(s)) return 1;
    puts("ADD flip complete. Look for six bars at screen center.");
    int64_t start=millis();
    if (start<0) return 1;
    for (unsigned tick=0;;tick++) {
        int64_t now=millis();
        if (now<start) return 1;
        if (tick%4==0 || now-start>=3000) {
            if (!access_retained(s,&known) || !bars_attached(s)) {
                puts("DRM access or overlay changed. Stopping for recovery.");
                return 1;
            }
        }
        if (now-start>=3000) return 0;
        if (write(pulse,".",1)!=1) return 1;
        usleep(30000);
    }
}

static int restore_plane(void *ctx) {
    lab *s=ctx;
    plane_snapshot p;
    if (!snapshot(s,s->idle.id,&p)) return 1;
    if (p.state[FB]==s->fb && p.state[CRTC]==s->path.crtc) {
        if (!submit(s,CHECK_REMOVE) || !bars_attached(s) || !submit(s,REMOVE_BARS)) {
            puts("Removal not confirmed"); return 1;
        }
        s->removed=true;
        puts("REMOVE flip complete");
    }
    if (!idle_now(s) || !unchanged(s)) {
        puts("State changed. Refusing to overwrite any other plane.");
        return 1;
    }
    puts("Overlay idle. Original background and timing verified.");
    return 0;
}
