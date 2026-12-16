// SPDX-License-Identifier: GPL-3.0-or-later
// OneOS iDroid — Native Zero-Copy DRM/KMS + evdev Display & Input Bridge
//
// Connects directly to:
//  1. gpu-host's zero-copy display link (@idroid-display, kernel/display_link.h):
//     receives AHardwareBuffer RGBA_8888 swapchain frames + GPU sync fences and
//     scans them out to an explicitly selected internal DSI device via PRIME DMA-BUF + ADDFB2
//     (with automatic dumb-FB fallback if ADDFB2 is unsupported).
//  2. ikernel's panel link (127.0.0.1:27042, kernel/hostlink.h):
//     sends native multitouch (direct type-B input with monotonic timestamps)
//     and hardware volume keys.
//  3. Exits cleanly on Vol+ + Vol- chord (>= 1500 ms) so a validated supervisor
//     can request display restoration.

#define _GNU_SOURCE
#include <android/hardware_buffer.h>
#include <arpa/inet.h>
#include <drm/drm.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "display_transport.h"
#include "drm_util.h"
#include "input_scan.h"

/* Android native_handle_t layout (stable ABI from cutils/native_handle.h) */
typedef struct native_handle {
    int version;
    int numFds;
    int numInts;
    int data[];
} native_handle_t;

extern const native_handle_t *AHardwareBuffer_getNativeHandle(const AHardwareBuffer *buffer);

static volatile sig_atomic_t g_stop = 0;

static void on_sig(int s) {
    (void)s;
    g_stop = 1;
}

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint64_t now_ms(void) {
    return now_ns() / 1000000ULL;
}

static int xioctl(int fd, unsigned long req, void *arg) {
    int r;
    do {
        r = ioctl(fd, req, arg);
    } while (r == -1 && errno == EINTR);
    return r;
}

static int xioctl_warn(int fd, unsigned long req, void *arg, const char *label) {
    int r = xioctl(fd, req, arg);
    if (r < 0) {
        fprintf(stderr, "[oneos-ios-drm] WARN: %s failed (%s)\n", label, strerror(errno));
    }
    return r;
}

static void send_pkt_checked(int fd, const void *buf, size_t len, const char *label) {
    if (fd < 0) return;
    ssize_t n = send(fd, buf, len, MSG_NOSIGNAL);
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EPIPE && errno != ECONNRESET) {
        fprintf(stderr, "[oneos-ios-drm] WARN: %s send failed (%s)\n", label, strerror(errno));
    } else if (n >= 0 && (size_t)n != len) {
        fprintf(stderr, "[oneos-ios-drm] WARN: %s short send (%zd/%zu)\n", label, n, len);
    }
}

/* ==================== DRM/KMS ==================== */

typedef struct {
    uint32_t handle;
    uint32_t fb_id;
    uint32_t pitch;
    uint64_t size;
    uint32_t *map;
} dumb_buf_t;

typedef struct {
    uint64_t id;
    AHardwareBuffer *ahb;
    uint32_t w, h, stride;
    uint32_t gem_handle;
    uint32_t fb_id;
    bool zero_copy;
} ahb_slot_t;

#define MAX_AHB_SLOTS 16

typedef struct {
    int fd;
    uint32_t conn_id;
    uint32_t crtc_id;
    uint32_t crtc_idx;
    uint32_t plane_id;
    bool atomic, use_in_fence, supports_ubwc_mod;
    uint32_t prop_plane_fb_id;
    uint32_t prop_plane_in_fence_fd;
    uint64_t ticket;
    struct drm_mode_modeinfo mode;
    uint32_t w, h;
    drm_view view;
    dumb_buf_t dumb[2];
    int dumb_idx;
    ahb_slot_t slots[MAX_AHB_SLOTS];
    int nslots;
} kms_t;

/* Look up a DRM property by name.
 * Returns 0 on match (*prop_id_out set), -ENOENT if absent, or -errno (< 0) on ioctl/alloc failure. */
static int drm_find_prop(int fd, uint32_t obj_id, uint32_t obj_type,
                         const char *want, uint32_t *prop_id_out, uint64_t *val_out) {
    if (!prop_id_out || !want) return -EINVAL;
    *prop_id_out = 0;
    struct drm_mode_obj_get_properties op = {.obj_id = obj_id, .obj_type = obj_type};
    if (xioctl(fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &op) < 0) return -errno;
    if (!op.count_props) return -ENOENT;
    uint32_t *pids = calloc(op.count_props, sizeof(uint32_t));
    uint64_t *pvals = calloc(op.count_props, sizeof(uint64_t));
    if (!pids || !pvals) {
        fprintf(stderr, "[oneos-ios-drm] WARN: drm_find_prop(%s) allocation failed\n", want);
        free(pids);
        free(pvals);
        return -ENOMEM;
    }
    const uint32_t capacity = op.count_props;
    int rc = -ENOENT;
    op.props_ptr = (uint64_t)(uintptr_t)pids;
    op.prop_values_ptr = (uint64_t)(uintptr_t)pvals;
    if (xioctl(fd, DRM_IOCTL_MODE_OBJ_GETPROPERTIES, &op) < 0) {
        rc = -errno;
    } else if (op.count_props > capacity) {
        rc = -EAGAIN;
    } else {
        for (uint32_t i = 0; i < op.count_props; i++) {
            struct drm_mode_get_property gp = {.prop_id = pids[i]};
            if (xioctl(fd, DRM_IOCTL_MODE_GETPROPERTY, &gp) == 0 && !strcmp(gp.name, want)) {
                *prop_id_out = pids[i];
                if (val_out) *val_out = pvals[i];
                rc = 0;
                break;
            }
        }
    }
    free(pids);
    free(pvals);
    return rc;
}

static bool drm_plane_has_modifier(int fd, uint32_t plane_id, uint64_t want_mod) {
    uint32_t prop_id = 0;
    uint64_t blob_id = 0;
    if (drm_find_prop(fd, plane_id, DRM_MODE_OBJECT_PLANE, "IN_FORMATS", &prop_id, &blob_id) != 0 || !blob_id)
        return false;
    struct drm_mode_get_blob blob = {.blob_id = (uint32_t)blob_id};
    if (xioctl(fd, DRM_IOCTL_MODE_GETPROPBLOB, &blob) < 0 || blob.length < sizeof(struct drm_format_modifier_blob))
        return false;
    uint32_t alloc_len = blob.length;
    uint8_t *buf = calloc(1, alloc_len);
    if (!buf) return false;
    blob.data = (uint64_t)(uintptr_t)buf;
    bool hit = false;
    if (xioctl(fd, DRM_IOCTL_MODE_GETPROPBLOB, &blob) == 0 &&
        blob.length >= sizeof(struct drm_format_modifier_blob)) {
        uint32_t valid_len = blob.length < alloc_len ? blob.length : alloc_len;
        struct drm_format_modifier_blob *hdr = (struct drm_format_modifier_blob *)buf;
        if (hdr->modifiers_offset <= valid_len &&
            (uint64_t)hdr->count_modifiers * sizeof(struct drm_format_modifier) <=
                (uint64_t)(valid_len - hdr->modifiers_offset)) {
            struct drm_format_modifier *mods = (struct drm_format_modifier *)(buf + hdr->modifiers_offset);
            for (uint32_t m = 0; m < hdr->count_modifiers; m++) {
                if (mods[m].modifier == want_mod) { hit = true; break; }
            }
        }
    }
    free(buf);
    return hit;
}

// Test the primary plane without setting MODE_ID, changing power state or
// sending a black frame. A rejected atomic request must not trigger a modeset.
static bool plane_test(kms_t *k, uint32_t fb_id) {
    uint32_t count=1;
    uint64_t value=fb_id;
    struct drm_mode_atomic request={
        .flags=DRM_MODE_ATOMIC_TEST_ONLY, .count_objs=1,
        .objs_ptr=(uintptr_t)&k->plane_id, .count_props_ptr=(uintptr_t)&count,
        .props_ptr=(uintptr_t)&k->prop_plane_fb_id, .prop_values_ptr=(uintptr_t)&value
    };
    return fb_id && xioctl(k->fd,DRM_IOCTL_MODE_ATOMIC,&request)==0;
}

static int kms_atomic_init(kms_t *k) {
    struct drm_set_client_cap cap_u = {DRM_CLIENT_CAP_UNIVERSAL_PLANES, 1};
    struct drm_set_client_cap cap_a = {DRM_CLIENT_CAP_ATOMIC, 1};
    if (xioctl(k->fd, DRM_IOCTL_SET_CLIENT_CAP, &cap_u) < 0 ||
        xioctl(k->fd, DRM_IOCTL_SET_CLIENT_CAP, &cap_a) < 0) {
        return -1;
    }

    uint32_t prop=0;
    uint64_t active=0;
    if (drm_find_prop(k->fd,k->crtc_id,DRM_MODE_OBJECT_CRTC,"ACTIVE",&prop,&active) || active!=1)
        return -1;
    uint32_t planes[256]={0};
    struct drm_mode_get_plane_res pr={.plane_id_ptr=(uintptr_t)planes,.count_planes=256};
    if (xioctl(k->fd, DRM_IOCTL_MODE_GETPLANERESOURCES, &pr)<0 || pr.count_planes>256) return -1;
    for (uint32_t i=0;i<pr.count_planes;i++) {
        struct drm_mode_get_plane pl={.plane_id=planes[i]};
        if (xioctl(k->fd,DRM_IOCTL_MODE_GETPLANE,&pl)<0) return -1;
        if (pl.crtc_id!=k->crtc_id || !(pl.possible_crtcs & (1u<<k->crtc_idx))) continue;
        uint64_t type=0;
        if (drm_find_prop(k->fd,pl.plane_id,DRM_MODE_OBJECT_PLANE,"type",&prop,&type)) return -1;
        if (type!=ONEOS_DRM_PLANE_TYPE_PRIMARY) continue;
        if (k->plane_id) return -1;
        k->plane_id=pl.plane_id;
    }
    if (!k->plane_id) return -1;

    // A framebuffer-only commit is valid here only for a full-screen plane.
    const struct { const char *name; uint64_t expected; } geometry[]={
        {"SRC_X",0},{"SRC_Y",0},{"SRC_W",(uint64_t)k->w<<16},{"SRC_H",(uint64_t)k->h<<16},
        {"CRTC_X",0},{"CRTC_Y",0},{"CRTC_W",k->w},{"CRTC_H",k->h}
    };
    for (size_t i=0;i<sizeof geometry / sizeof *geometry;i++) {
        uint64_t value=0;
        if (drm_find_prop(k->fd,k->plane_id,DRM_MODE_OBJECT_PLANE,geometry[i].name,&prop,&value)
                || value!=geometry[i].expected) return -1;
    }
    if (drm_find_prop(k->fd,k->plane_id,DRM_MODE_OBJECT_PLANE,"FB_ID",&k->prop_plane_fb_id,NULL)
            || !k->prop_plane_fb_id || !plane_test(k,k->dumb[0].fb_id)) return -1;
    (void)drm_find_prop(k->fd,k->plane_id,DRM_MODE_OBJECT_PLANE,"IN_FENCE_FD",&k->prop_plane_in_fence_fd,NULL);
    k->supports_ubwc_mod=drm_plane_has_modifier(k->fd,k->plane_id,ONEOS_DRM_MOD_QCOM_COMPRESSED);
    k->atomic = true;
    /* Hardware IN_FENCE_FD is opt-in (ONEOS_DRM_IN_FENCE=1); waiting the GPU fence before
     * committing prevents partial-frame flicker on Qualcomm SDE CMD-mode panels. */
    k->use_in_fence = (k->prop_plane_in_fence_fd != 0 && getenv("ONEOS_DRM_IN_FENCE") != NULL);
    return 0;
}

static void dumb_destroy(int fd, dumb_buf_t *b) {
    if (b->map) munmap(b->map, b->size);
    if (b->fb_id) xioctl_warn(fd, DRM_IOCTL_MODE_RMFB, &b->fb_id, "RMFB(dumb)");
    if (b->handle) {
        struct drm_mode_destroy_dumb dreq = {.handle = b->handle};
        xioctl_warn(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq, "DESTROY_DUMB");
    }
    memset(b, 0, sizeof(*b));
}

static int dumb_create(int fd, uint32_t w, uint32_t h, dumb_buf_t *b) {
    memset(b, 0, sizeof(*b));
    struct drm_mode_create_dumb creq = {0};
    creq.width = w;
    creq.height = h;
    creq.bpp = 32;
    if (xioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0) return -1;
    b->handle = creq.handle;
    b->pitch = creq.pitch;
    b->size = creq.size;
    if ((b->pitch & 3) || b->pitch/4 < w || b->size < (uint64_t)b->pitch*h) {
        dumb_destroy(fd,b);
        return -1;
    }

    struct drm_mode_fb_cmd fb = {0};
    fb.width = w;
    fb.height = h;
    fb.pitch = b->pitch;
    fb.bpp = 32;
    fb.depth = 24;
    fb.handle = b->handle;
    if (xioctl(fd, DRM_IOCTL_MODE_ADDFB, &fb) < 0) {
        dumb_destroy(fd, b);
        return -1;
    }
    b->fb_id = fb.fb_id;

    struct drm_mode_map_dumb mreq = {.handle = b->handle};
    if (xioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0) {
        dumb_destroy(fd, b);
        return -1;
    }
    b->map = mmap(NULL, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, mreq.offset);
    if (b->map == MAP_FAILED) {
        b->map = NULL;
        dumb_destroy(fd, b);
        return -1;
    }
    memset(b->map, 0, b->size);
    return 0;
}

static void ahb_slots_clear(kms_t *k) {
    for (int i = 0; i < k->nslots; i++) {
        if (k->slots[i].fb_id) xioctl_warn(k->fd, DRM_IOCTL_MODE_RMFB, &k->slots[i].fb_id, "RMFB(ahb)");
        if (k->slots[i].gem_handle) {
            struct drm_gem_close gc = {.handle = k->slots[i].gem_handle};
            xioctl_warn(k->fd, DRM_IOCTL_GEM_CLOSE, &gc, "GEM_CLOSE(ahb)");
        }
        if (k->slots[i].ahb) AHardwareBuffer_release(k->slots[i].ahb);
    }
    memset(k->slots, 0, sizeof(k->slots));
    k->nslots = 0;
}

static int kms_init(kms_t *k, const char *dev_path) {
    memset(k, 0, sizeof(*k));
    k->fd = open(dev_path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (k->fd < 0) {
        perror(dev_path);
        return -1;
    }
    active_path original;
    if (!active_dsi(k->fd,&original)) {
        fprintf(stderr,"[oneos-ios-drm] No unambiguous active DSI controller\n");
        close(k->fd); k->fd=-1; return -1;
    }
    int master_ok = 0;
    for (int tries = 0; tries < 20; tries++) {
        if (xioctl(k->fd, DRM_IOCTL_SET_MASTER, NULL) == 0) {
            master_ok = 1;
            break;
        }
        usleep(50000);
    }
    if (!master_ok) {
        fprintf(stderr, "[oneos-ios-drm] ERROR: DRM_IOCTL_SET_MASTER failed (%s) — is SurfaceFlinger/composer still holding master?\n",
                strerror(errno));
        close(k->fd);
        k->fd = -1;
        return -1;
    }

    active_path current;
    if (!active_dsi(k->fd,&current) || !same_dsi(&original,&current)) {
        fprintf(stderr,"[oneos-ios-drm] Display route changed during initialization\n");
        goto fail;
    }
    k->conn_id=current.connector;
    k->crtc_id=current.crtc;
    k->crtc_idx=current.index;
    k->mode=current.mode;
    k->w=k->mode.hdisplay;
    k->h=k->mode.vdisplay;

    if (dumb_create(k->fd, k->w, k->h, &k->dumb[0]) < 0 ||
        dumb_create(k->fd, k->w, k->h, &k->dumb[1]) < 0) {
        fprintf(stderr, "[oneos-ios-drm] ERROR: dumb FB creation failed\n");
        goto fail;
    }

    if (kms_atomic_init(k) < 0) {
        fprintf(stderr,"[oneos-ios-drm] Active plane did not pass validation\n");
        goto fail;
    }
    fprintf(stderr, "[oneos-ios-drm] Active DRM output: conn=%u crtc=%u plane=%u mode=%ux%u@%uHz atomic=%d in_fence=%d ubwc_mod=%d\n",
            k->conn_id, k->crtc_id, k->plane_id, k->w, k->h, k->mode.vrefresh,
            k->atomic ? 1 : 0, k->prop_plane_in_fence_fd ? 1 : 0, k->supports_ubwc_mod ? 1 : 0);
    return 0;

fail:
    dumb_destroy(k->fd, &k->dumb[0]);
    dumb_destroy(k->fd, &k->dumb[1]);
    xioctl_warn(k->fd, DRM_IOCTL_DROP_MASTER, NULL, "DROP_MASTER(init fail)");
    close(k->fd);
    k->fd = -1;
    return -1;
}

/* Present fb_id, taking ownership of in_fence_fd (always closes it if >= 0).
 * Returns 1 for a pending flip, 0 for synchronous completion and -1 on failure. */
static int kms_flip_fb(kms_t *k, uint32_t fb_id, int in_fence_fd, bool use_event) {
    if (in_fence_fd >= 0 && !(k->atomic && k->use_in_fence)) {
        struct pollfd fp = {in_fence_fd, POLLIN, 0};
        int ready=poll(&fp,1,ONEOS_FENCE_WAIT_MS);
        close(in_fence_fd);
        in_fence_fd=-1;
        if (ready!=1 || fp.revents!=POLLIN) return -1;
    }

    if (k->atomic && k->plane_id && k->prop_plane_fb_id) {
        uint32_t objs[1] = {k->plane_id};
        uint32_t props[2];
        uint64_t vals[2];
        uint32_t nprops = 0;
        props[nprops] = k->prop_plane_fb_id;
        vals[nprops++] = fb_id;
        if (in_fence_fd >= 0 && k->use_in_fence) {
            props[nprops] = k->prop_plane_in_fence_fd;
            vals[nprops++] = (uint64_t)in_fence_fd;
        }
        uint32_t counts[1] = {nprops};
        struct drm_mode_atomic req = {0};
        req.flags = use_event ? (DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT) : 0;
        if (use_event) req.user_data=++k->ticket;
        req.count_objs = 1;
        req.objs_ptr = (uint64_t)(uintptr_t)objs;
        req.count_props_ptr = (uint64_t)(uintptr_t)counts;
        req.props_ptr = (uint64_t)(uintptr_t)props;
        req.prop_values_ptr = (uint64_t)(uintptr_t)vals;
        int rc = xioctl(k->fd, DRM_IOCTL_MODE_ATOMIC, &req);
        if (rc == 0) {
            if (in_fence_fd >= 0) close(in_fence_fd);
            return use_event ? 1 : 0;
        }
    }
    if (in_fence_fd>=0) close(in_fence_fd);
    return -1;
}

static bool kms_present_fb(kms_t *k, uint32_t fb_id) {
    return kms_flip_fb(k, fb_id, -1, false)==0;
}

static void kms_close(kms_t *k) {
    if (k->fd >= 0) {
        ahb_slots_clear(k);
        dumb_destroy(k->fd, &k->dumb[0]);
        dumb_destroy(k->fd, &k->dumb[1]);
        xioctl_warn(k->fd, DRM_IOCTL_DROP_MASTER, NULL, "DROP_MASTER(close)");
        close(k->fd);
        k->fd = -1;
    }
}

static ahb_slot_t *kms_register_ahb(kms_t *k, uint64_t id, AHardwareBuffer *ahb,
                                    uint32_t width,uint32_t height) {
    AHardwareBuffer_Desc desc = {0};
    AHardwareBuffer_describe(ahb, &desc);
    if (!id || !desc.width || !desc.height || desc.width!=width || desc.height!=height || desc.layers!=1 ||
        desc.format!=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM ||
        (desc.usage & AHARDWAREBUFFER_USAGE_PROTECTED_CONTENT)) {
        AHardwareBuffer_release(ahb);
        return NULL;
    }

    ahb_slot_t *s = NULL;
    for (int i = 0; i < k->nslots; i++) {
        if (k->slots[i].id == id) { s = &k->slots[i]; break; }
    }
    if (!s) {
        if (k->nslots >= MAX_AHB_SLOTS) {
            fprintf(stderr, "[oneos-ios-drm] WARN: AHB slot table full\n");
            AHardwareBuffer_release(ahb);
            return NULL;
        }
        s = &k->slots[k->nslots++];
    } else {
        // An ID is registered once per connection. Never remove an active FB.
        AHardwareBuffer_release(ahb);
        return NULL;
    }

    s->id = id;
    s->ahb = ahb;
    s->w = desc.width;
    s->h = desc.height;
    s->stride = desc.stride;

    const native_handle_t *nh = AHardwareBuffer_getNativeHandle(ahb);
    if (nh && nh->numFds >= 1 && nh->data[0] >= 0 && desc.width == k->w && desc.height == k->h &&
        desc.stride>=desc.width && desc.stride<=UINT32_MAX/4) {
        struct drm_prime_handle prime = {.fd = nh->data[0]};
        if (xioctl(k->fd, DRM_IOCTL_PRIME_FD_TO_HANDLE, &prime) == 0) {
            s->gem_handle = prime.handle;
            struct drm_mode_fb_cmd2 cmd = {0};
            cmd.width = desc.width;
            cmd.height = desc.height;
            /* AIMAGE_FORMAT_RGBA_8888 (R,G,B,A) -> DRM_FORMAT_XBGR8888 (linear) */
            cmd.pixel_format = DRM_FORMAT_XBGR8888;
            cmd.handles[0] = prime.handle;
            cmd.pitches[0] = desc.stride * 4;
            cmd.offsets[0] = 0;
            if (xioctl(k->fd, DRM_IOCTL_MODE_ADDFB2, &cmd) == 0) {
                if (!plane_test(k,cmd.fb_id)) {
                    xioctl_warn(k->fd,DRM_IOCTL_MODE_RMFB,&cmd.fb_id,"RMFB(test rejected)");
                    return s;
                }
                s->fb_id = cmd.fb_id;
                s->zero_copy = true;
                fprintf(stderr, "[oneos-ios-drm] Zero-copy linear PRIME FB id=%llu %ux%u stride=%u fb=%u\n",
                        (unsigned long long)id, desc.width, desc.height, desc.stride, s->fb_id);
                return s;
            }
            fprintf(stderr, "[oneos-ios-drm] Linear ADDFB2 failed (%s), falling back to CPU blit\n", strerror(errno));
        }
    }
    fprintf(stderr, "[oneos-ios-drm] Registered AHB id=%llu %ux%u stride=%u (fallback path)\n",
            (unsigned long long)id, desc.width, desc.height, desc.stride);
    return s;
}

static bool kms_present_ahb(kms_t *k, ahb_slot_t *s) {
    if (s->zero_copy && s->fb_id) {
        return kms_present_fb(k, s->fb_id);
    }
    // Vendor allocations can be tiled. Only use a mapper-provided CPU
    // view with explicit byte strides, never mmap a guessed linear layout.
    int32_t bpp=0,pitch=0;
    void *src=NULL;
    if (AHardwareBuffer_lockAndGetInfo(s->ahb,AHARDWAREBUFFER_USAGE_CPU_READ_RARELY,
                                       -1,NULL,&src,&bpp,&pitch)) return false;
    int back=1-k->dumb_idx;
    dumb_buf_t *db=&k->dumb[back];
    bool ok=bpp==4 && pitch>0 && !(pitch&3) &&
        drm_scale_rgba(src,s->w,s->h,(uint32_t)pitch/4,db->map,k->w,k->h,db->pitch/4);
    if (AHardwareBuffer_unlock(s->ahb,NULL) || !ok || !kms_present_fb(k,db->fb_id)) return false;
    k->view=drm_fit(s->w,s->h,k->w,k->h);
    k->dumb_idx = back;
    return true;
}

/* ==================== @idroid-display listener ==================== */

static int display_listen(void) {
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct sockaddr_un sa = {0};
    sa.sun_family = AF_UNIX;
    size_t n = strlen(IDROID_DISPLAY_LINK_NAME);
    memcpy(sa.sun_path + 1, IDROID_DISPLAY_LINK_NAME, n);
    socklen_t len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + n);
    if (bind(fd, (struct sockaddr *)&sa, len) < 0) {
        perror("bind @idroid-display");
        close(fd);
        return -1;
    }
    if (listen(fd, 4) < 0) {
        perror("listen @idroid-display");
        close(fd);
        return -1;
    }
    return fd;
}

static void display_send_pkt(int fd, uint32_t magic, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    struct DisplayPacket p = {magic, a, b, c, d};
    if (send(fd,&p,sizeof p,MSG_NOSIGNAL)!=(ssize_t)sizeof p) g_stop=2;
}

static bool display_showing(int fd,bool visible) {
    struct DisplayPacket p=display_state(visible);
    return send(fd,&p,sizeof p,MSG_NOSIGNAL)==(ssize_t)sizeof p;
}

/* ==================== hostlink TCP client (touch + keys) ==================== */

static int hostlink_connect(const char *host, int port) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    int one = 1;
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        fprintf(stderr, "[oneos-ios-drm] WARN: invalid hostlink address '%s'\n", host);
        close(fd);
        return -1;
    }
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        fprintf(stderr, "[oneos-ios-drm] WARN: hostlink O_NONBLOCK failed (%s)\n", strerror(errno));
    }
    /* Tell ikernel not to send GPU-rendered frames over TCP ('IDNP', 1) */
    uint32_t idnp[5];
    drm_hostlink_pack_nopanel(idnp, 1u);
    send_pkt_checked(fd, idnp, sizeof(idnp), "hostlink(IDNP)");
    fprintf(stderr, "[oneos-ios-drm] Connected hostlink %s:%d\n", host, port);
    return fd;
}

static void hostlink_send_time(int fd, uint64_t tns) {
    uint32_t pkt[5];
    drm_hostlink_pack_time(pkt, tns);
    send_pkt_checked(fd, pkt, sizeof(pkt), "hostlink(IDTM)");
}

static void hostlink_send_touch(int fd, uint32_t finger, uint32_t phase, float x, float y) {
    uint32_t pkt[5];
    drm_hostlink_pack_touch(pkt, finger, phase, x, y);
    send_pkt_checked(fd, pkt, sizeof(pkt), "hostlink(IDTC)");
}

static void hostlink_send_key(int fd, uint32_t page, uint32_t usage, uint32_t down) {
    uint32_t pkt[5];
    drm_hostlink_pack_key(pkt, page, usage, down);
    send_pkt_checked(fd, pkt, sizeof(pkt), "hostlink(IDKY)");
}

/* ==================== Event-loop state & handlers ==================== */

typedef struct {
    kms_t kms;
    int listen_fd;
    int disp_fd;
    int host_fd;
    int panel_port;
    ev_dev_t evdevs[MAX_EVDEVS];
    int nev;

    uint32_t prev_shown_seq;
    uint32_t shown_seq;
    uint32_t inflight_seq;
    bool flip_pending;
    uint64_t flip_sent_ms;

    ahb_slot_t *queued_slot;
    uint32_t queued_seq;
    int queued_fence_fd;

    uint64_t last_host_try;
    uint64_t last_evdev_reopen;
    bool evdev_needs_reopen;
    bool guest_panel_on;
    bool blank_pending;

    bool vol_up;
    bool vol_down;
    bool chord_active;
    uint64_t chord_start;

    uint64_t frames;
    uint64_t fps_t0;
} bridge_state_t;

static void bridge_reset_display(bridge_state_t *st) {
    if (st->disp_fd >= 0) {
        close(st->disp_fd);
        st->disp_fd = -1;
    }
    ahb_slots_clear(&st->kms);
    if (st->queued_fence_fd >= 0) {
        close(st->queued_fence_fd);
        st->queued_fence_fd = -1;
    }
    st->prev_shown_seq = 0;
    st->shown_seq = 0;
    st->inflight_seq = 0;
    st->queued_slot = NULL;
    st->queued_seq = 0;
    st->flip_pending = false;
}

static void bridge_blank_panel(bridge_state_t *st) {
    int back=1-st->kms.dumb_idx;
    dumb_buf_t *blank=&st->kms.dumb[back];
    memset(blank->map,0,blank->size);
    if (kms_flip_fb(&st->kms, blank->fb_id, -1, true) == 1) {
        st->kms.dumb_idx=back;
        st->flip_pending = true;
        st->flip_sent_ms = now_ms();
        st->inflight_seq = 0;
    } else g_stop=2;
}

/* Present slot `s` with frame sequence `seq`, taking ownership of `fence_fd`. */
static void bridge_present_slot(bridge_state_t *st, ahb_slot_t *s, uint32_t seq, int fence_fd) {
    if (s->zero_copy && s->fb_id) {
        int result=kms_flip_fb(&st->kms,s->fb_id,fence_fd,true);
        if (result<0) {
            display_send_pkt(st->disp_fd,kDisplayReleased,seq,0,0,0);
            g_stop=2;
            return;
        }
        st->kms.view=drm_fit(s->w,s->h,st->kms.w,st->kms.h);
        if (result==1) {
            st->flip_pending = true;
            st->flip_sent_ms = now_ms();
            st->inflight_seq = seq;
        } else {
            if (st->shown_seq) display_send_pkt(st->disp_fd, kDisplayReleased, st->shown_seq, 0, 0, 0);
            st->shown_seq = seq;
            st->frames++;
        }
        return;
    }
    if (fence_fd >= 0) {
        struct pollfd fp = {fence_fd, POLLIN, 0};
        int ready=poll(&fp,1,ONEOS_FENCE_WAIT_MS);
        close(fence_fd);
        if (ready!=1 || fp.revents!=POLLIN) {
            display_send_pkt(st->disp_fd,kDisplayReleased,seq,0,0,0);
            g_stop=2;
            return;
        }
    }
    if (kms_present_ahb(&st->kms, s)) {
        if (st->shown_seq) display_send_pkt(st->disp_fd, kDisplayReleased, st->shown_seq, 0, 0, 0);
        st->shown_seq = seq;
        st->frames++;
    } else {
        /* Stop on an unsupported layout or failed commit. */
        g_stop=2;
        display_send_pkt(st->disp_fd, kDisplayReleased, seq, 0, 0, 0);
    }
}

static void bridge_handle_flip_done(bridge_state_t *st) {
    st->flip_pending = false;
    /* Keep a 1-frame release delay so Turnip never overwrites a buffer while
     * Qualcomm SDE CMD-mode panel DMA is still finishing scanout. */
    if (st->prev_shown_seq) display_send_pkt(st->disp_fd, kDisplayReleased, st->prev_shown_seq, 0, 0, 0);
    st->prev_shown_seq = st->shown_seq;
    st->shown_seq = st->inflight_seq;
    st->inflight_seq = 0;
    st->frames++;

    uint64_t t = now_ms();
    if (t - st->fps_t0 >= ONEOS_FPS_LOG_MS) {
        fprintf(stderr, "[oneos-ios-drm] %.1f fps (%llu frames, %s)\n",
                st->frames * 1000.0 / (t - st->fps_t0), (unsigned long long)st->frames,
                st->kms.atomic ? (st->kms.use_in_fence ? "atomic+in_fence" : "atomic+fence_wait") : "async_flip=1");
        st->frames = 0;
        st->fps_t0 = t;
    }

    if (!st->guest_panel_on && st->blank_pending) {
        st->blank_pending = false;
        bridge_blank_panel(st);
        return;
    }
    if (!st->queued_slot) return;

    ahb_slot_t *qs = st->queued_slot;
    uint32_t qseq = st->queued_seq;
    int qfence = st->queued_fence_fd;
    st->queued_slot = NULL;
    st->queued_seq = 0;
    st->queued_fence_fd = -1;
    bridge_present_slot(st, qs, qseq, qfence);
}

static void bridge_handle_display_msg(bridge_state_t *st) {
    struct DisplayPacket p = {0};
    struct iovec iov = {&p, sizeof(p)};
    _Alignas(struct cmsghdr) char cbuf[CMSG_SPACE(sizeof(int) * 4)] = {0};
    struct msghdr msg = {0};
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cbuf;
    msg.msg_controllen = sizeof(cbuf);

    ssize_t n = recvmsg(st->disp_fd, &msg, MSG_CMSG_CLOEXEC);
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;

    int fence_fd = -1;
    bool bad_packet=(msg.msg_flags & (MSG_TRUNC|MSG_CTRUNC))!=0;
    for (struct cmsghdr *cm = n>0?CMSG_FIRSTHDR(&msg):NULL; cm; cm = CMSG_NXTHDR(&msg, cm)) {
        if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS) {
            if (cm->cmsg_len<CMSG_LEN(sizeof(int))) {bad_packet=true;break;}
            size_t count=(cm->cmsg_len-CMSG_LEN(0))/sizeof(int);
            for (size_t i=0;i<count;i++) {
                int fd;
                memcpy(&fd,CMSG_DATA(cm)+i*sizeof(fd),sizeof fd);
                if (fence_fd>=0) {close(fd);bad_packet=true;}
                else fence_fd=fd;
            }
        }
    }
    if (bad_packet || n != (ssize_t)sizeof(p) || !display_header(p,fence_fd>=0)) {
        if (fence_fd >= 0) close(fence_fd);
        fprintf(stderr, "[oneos-ios-drm] @idroid-display lost or malformed\n");
        g_stop=2;
        return;
    }
    if (p.magic == kDisplayBuffer) {
        if (fence_fd >= 0) close(fence_fd);
        uint64_t id = (uint64_t)p.a | ((uint64_t)p.b << 32);
        struct pollfd bp = {st->disp_fd, POLLIN, 0};
        AHardwareBuffer *ahb = NULL;
        if (poll(&bp, 1, ONEOS_AHB_WAIT_MS) > 0 && (bp.revents & POLLIN) &&
            AHardwareBuffer_recvHandleFromUnixSocket(st->disp_fd, &ahb) == 0 && ahb) {
            if (!kms_register_ahb(&st->kms, id, ahb, p.c, p.d)) g_stop=2;
        } else {
            fprintf(stderr, "[oneos-ios-drm] AHardwareBuffer_recvHandleFromUnixSocket timed out or failed\n");
            g_stop=2;
        }
        return;
    }
    uint64_t id = (uint64_t)p.a | ((uint64_t)p.b << 32);
    if (!id) return;
    uint32_t seq = p.c;
    if (!st->guest_panel_on) {
        if (fence_fd >= 0) close(fence_fd);
        display_send_pkt(st->disp_fd, kDisplayReleased, seq, 0, 0, 0);
        return;
    }

    ahb_slot_t *s = NULL;
    for (int i = 0; i < st->kms.nslots; i++) {
        if (st->kms.slots[i].id == id) { s = &st->kms.slots[i]; break; }
    }
    if (!s) {
        if (fence_fd >= 0) close(fence_fd);
        g_stop=2;
        return;
    }
    if (st->flip_pending) {
        if (st->queued_seq) display_send_pkt(st->disp_fd, kDisplayReleased, st->queued_seq, 0, 0, 0);
        if (st->queued_fence_fd >= 0) close(st->queued_fence_fd);
        st->queued_slot = s;
        st->queued_seq = seq;
        st->queued_fence_fd = fence_fd;
        return;
    }
    bridge_present_slot(st, s, seq, fence_fd);
}

static void bridge_handle_hostlink_rx(bridge_state_t *st) {
    uint8_t drain[4096];
    ssize_t r = recv(st->host_fd, drain, sizeof(drain), 0);
    if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) {
        close(st->host_fd);
        st->host_fd = -1;
        return;
    }
    bool new_on = st->guest_panel_on;
    if (r <= 0 || !drm_hostlink_scan_power(drain, (size_t)r, &new_on) || new_on == st->guest_panel_on) {
        return;
    }
    st->guest_panel_on = new_on;
    fprintf(stderr, "[oneos-ios-drm] Guest display power -> %s\n", st->guest_panel_on ? "ON" : "OFF");
    if (st->guest_panel_on) {
        st->blank_pending = false;
        return;
    }
    /* Flip pure-black OLED framebuffer so every pixel turns off. */
    if (st->queued_seq) {
        display_send_pkt(st->disp_fd, kDisplayReleased, st->queued_seq, 0, 0, 0);
        st->queued_seq = 0;
    }
    if (st->queued_fence_fd >= 0) { close(st->queued_fence_fd); st->queued_fence_fd = -1; }
    st->queued_slot = NULL;
    if (st->flip_pending) {
        st->blank_pending = true;
    } else {
        bridge_blank_panel(st);
    }
}

static void bridge_handle_key_event(bridge_state_t *st, const struct input_event *ev) {
    if (ev->code == KEY_VOLUMEUP || ev->code == KEY_VOLUMEDOWN) {
        bool down = (ev->value != 0);
        if (ev->code == KEY_VOLUMEUP) st->vol_up = down;
        else st->vol_down = down;

        if (st->vol_up && st->vol_down) {
            if (!st->chord_active) {
                hostlink_send_key(st->host_fd, HID_PAGE_CONSUMER, HID_USAGE_VOL_UP, 0);
                hostlink_send_key(st->host_fd, HID_PAGE_CONSUMER, HID_USAGE_VOL_DOWN, 0);
                st->chord_active = true;
                st->chord_start = now_ms();
            }
        } else if (st->chord_active) {
            st->chord_start = 0;
            if (!st->vol_up && !st->vol_down) st->chord_active = false;
        } else {
            uint32_t usage = (ev->code == KEY_VOLUMEUP) ? HID_USAGE_VOL_UP : HID_USAGE_VOL_DOWN;
            hostlink_send_key(st->host_fd, HID_PAGE_CONSUMER, usage, down ? 1u : 0u);
        }
    } else if (ev->code == KEY_POWER) {
        hostlink_send_key(st->host_fd, HID_PAGE_CONSUMER, HID_USAGE_POWER, ev->value ? 1u : 0u);
    }
}

static void bridge_handle_touch_event(bridge_state_t *st, ev_dev_t *e, const struct input_event *ev) {
    if (ev->type == EV_KEY && ev->code == KEY_WAKEUP && ev->value == 1) {
        if (e->wake_gesture && !st->guest_panel_on) {
            hostlink_send_key(st->host_fd, HID_PAGE_CONSUMER, HID_USAGE_POWER, 1u);
            hostlink_send_key(st->host_fd, HID_PAGE_CONSUMER, HID_USAGE_POWER, 0u);
            fprintf(stderr, "[oneos-ios-drm] Hardware touch KEY_WAKEUP -> guest wake\n");
        }
        return;
    }
    touch_update batch[TOUCH_BATCH];
    int n=route_touch(&e->touch,ev->type,ev->code,ev->value,batch);
    if (!n) return;
    uint64_t ns=e->mono_clock ? (uint64_t)ev->time.tv_sec*1000000000ull+
                                (uint64_t)ev->time.tv_usec*1000ull : 0;
    hostlink_send_time(st->host_fd,ns?ns:now_ns());
    for (int i=0;i<n;i++) {
        const touch_update *u=&batch[i];
        float x=drm_norm_coord(u->x,e->min_x,e->max_x);
        float y=drm_norm_coord(u->y,e->min_y,e->max_y);
        const drm_view *v=&st->kms.view;
        x=drm_view_coord(x,st->kms.w,v->x,v->w);
        y=drm_view_coord(y,st->kms.h,v->y,v->h);
        if (u->phase==TOUCH_PHASE_DOWN) { x=drm_snap_edge(x); y=drm_snap_edge(y); }
        hostlink_send_touch(st->host_fd,u->finger,u->phase,x,y);
    }
}

static void bridge_handle_evdev(bridge_state_t *st, ev_dev_t *e) {
    struct input_event ev;
    ssize_t r;
    while ((r = read(e->fd, &ev, sizeof(ev))) == (ssize_t)sizeof(ev)) {
        if (ev.type == EV_KEY && ev.code!=KEY_WAKEUP) bridge_handle_key_event(st, &ev);
        else if (e->kind == EV_TOUCH) bridge_handle_touch_event(st, e, &ev);
    }
    if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) {
        st->evdev_needs_reopen = true;
    }
}

int main(int argc, char **argv) {
    drm_cli_opts_t opts;
    if (drm_parse_args(argc, argv, &opts) != 0) {
        fprintf(stderr, "Usage: %s [--drm /dev/dri/card0] [--port 1..65535]\n", argv[0]);
        return 2;
    }

    if (!opts.drm_dev) return 2;
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGPIPE, SIG_IGN);


    bridge_state_t st = {0};
    st.listen_fd = -1;
    st.disp_fd = -1;
    st.host_fd = -1;
    st.queued_fence_fd = -1;
    st.panel_port = opts.panel_port;
    st.guest_panel_on = true;
    st.fps_t0 = now_ms();

    st.nev = open_evdevs("/dev/input",st.evdevs,MAX_EVDEVS);
    if (!st.nev) {
        fprintf(stderr,"[oneos-ios-drm] Direct touch or volume buttons unavailable\n");
        return 1;
    }
    st.listen_fd = display_listen();
    if (st.listen_fd<0 || kms_init(&st.kms,opts.drm_dev)<0) {
        if (st.listen_fd>=0) close(st.listen_fd);
        close_evdevs(st.evdevs,st.nev);
        return 1;
    }

    while (!g_stop) {
        uint64_t tnow = now_ms();
        if (st.evdev_needs_reopen && (tnow - st.last_evdev_reopen >= ONEOS_EVDEV_REOPEN_MS)) {
            st.last_evdev_reopen = tnow;
            st.evdev_needs_reopen = false;
            const struct input_event drop={.type=EV_SYN,.code=SYN_DROPPED};
            for (int i=0;i<st.nev;i++) if (st.evdevs[i].kind==EV_TOUCH)
                bridge_handle_touch_event(&st,&st.evdevs[i],&drop);
            close_evdevs(st.evdevs, st.nev);
            st.vol_up = false; st.vol_down = false; st.chord_active = false; st.chord_start = 0;
            st.nev = open_evdevs("/dev/input",st.evdevs,MAX_EVDEVS);
            if (st.nev == 0) {g_stop=2;break;}
            fprintf(stderr, "[oneos-ios-drm] Re-scanned evdev input nodes (%d active)\n", st.nev);
        }
        if (st.host_fd < 0 && tnow - st.last_host_try >= ONEOS_HOST_RETRY_MS) {
            st.last_host_try = tnow;
            st.host_fd = hostlink_connect("127.0.0.1", st.panel_port);
        }

        struct pollfd pfds[MAX_EVDEVS + 4];
        int np = 0;
        int idx_listen = np; pfds[np++] = (struct pollfd){st.listen_fd, POLLIN, 0};
        int idx_drm = -1;
        if (st.flip_pending) { idx_drm = np; pfds[np++] = (struct pollfd){st.kms.fd, POLLIN, 0}; }
        int idx_disp = -1;
        if (st.disp_fd >= 0) { idx_disp = np; pfds[np++] = (struct pollfd){st.disp_fd, POLLIN, 0}; }
        int idx_host = -1;
        if (st.host_fd >= 0) { idx_host = np; pfds[np++] = (struct pollfd){st.host_fd, POLLIN, 0}; }
        int ev_base = np;
        for (int i = 0; i < st.nev; i++) pfds[np++] = (struct pollfd){st.evdevs[i].fd, POLLIN, 0};

        int rc = poll(pfds, (nfds_t)np, ONEOS_POLL_TIMEOUT_MS);
        if (rc<0) {
            if (errno==EINTR) continue;
            g_stop=2;
            break;
        }

        if (idx_drm>=0) {
            short rev=pfds[idx_drm].revents;
            int done=(rev & (POLLERR|POLLHUP|POLLNVAL))?-1:0;
            if (!done && (rev & POLLIN)) {
                char events[512];
                ssize_t r=read(st.kms.fd,events,sizeof events);
                if (r>0) done=flip_complete(events,(size_t)r,st.kms.ticket,st.kms.crtc_id);
                else if (!r || (errno!=EAGAIN && errno!=EINTR)) done=-1;
            }
            if (done<0 || (!done && now_ms()-st.flip_sent_ms>=ONEOS_FLIP_TIMEOUT_MS)) {
                fprintf(stderr,"[oneos-ios-drm] Unconfirmed page flip, stopping\n");
                g_stop=2;
                break;
            }
            if (done) {
                bridge_handle_flip_done(&st);
                if (g_stop) break;
            }
        }

        if (pfds[idx_listen].revents & POLLIN) {
            int c = accept4(st.listen_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
            if (c>=0) {
                // Do not accept buffers from another Android UID or replace a live peer.
                struct ucred cred={0};
                socklen_t len=sizeof cred;
                if (st.disp_fd>=0 || getsockopt(c,SOL_SOCKET,SO_PEERCRED,&cred,&len) ||
                    len!=sizeof cred || cred.uid!=geteuid()) {
                    close(c); c=-1;
                }
            }
            if (c >= 0) {
                bridge_reset_display(&st);
                st.disp_fd = c;
                if (!display_showing(st.disp_fd,true)) {g_stop=2;break;}
                fprintf(stderr, "[oneos-ios-drm] Connected @idroid-display client\n");
            }
        }
        if (idx_disp >= 0 && (pfds[idx_disp].revents & (POLLIN | POLLERR | POLLHUP))) {
            bridge_handle_display_msg(&st);
            if (g_stop) break;
        }
        if (idx_host >= 0 && (pfds[idx_host].revents & (POLLIN | POLLERR | POLLHUP))) {
            bridge_handle_hostlink_rx(&st);
        }
        for (int i = 0; i < st.nev; i++) {
            short rev = pfds[ev_base + i].revents;
            if (rev & (POLLERR | POLLHUP | POLLNVAL)) st.evdev_needs_reopen = true;
            else if (rev & POLLIN) bridge_handle_evdev(&st, &st.evdevs[i]);
        }
        if (st.chord_start && (now_ms() - st.chord_start >= ONEOS_ESCAPE_CHORD_MS)) {
            fprintf(stderr, "[oneos-ios-drm] Vol+ + Vol- held 1.5s -> stopping bridge\n");
            g_stop = 1;
        }
    }

    if (st.disp_fd >= 0) (void)display_showing(st.disp_fd,false);
    bridge_reset_display(&st);
    if (st.host_fd >= 0) close(st.host_fd);
    close(st.listen_fd);
    close_evdevs(st.evdevs, st.nev);
    kms_close(&st.kms);
    return g_stop==2?EXIT_FAILURE:EXIT_SUCCESS;
}
