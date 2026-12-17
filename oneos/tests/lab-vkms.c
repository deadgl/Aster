// SPDX-License-Identifier: GPL-3.0-or-later
// VM-only integration fixture. This file is never linked into either Android package.
#define _GNU_SOURCE
#include <assert.h>
#include <stdlib.h>
#include "../lab/overlay.h"

static bool virtual_path(int fd,active_path *a) {
    struct drm_mode_modeinfo modes[128];
    uint32_t connector=0,crtc=0;
    struct drm_mode_card_res r={.count_connectors=1,.connector_id_ptr=(uintptr_t)&connector,
                                .count_crtcs=1,.crtc_id_ptr=(uintptr_t)&crtc};
    if (ioctl(fd,DRM_IOCTL_MODE_GETRESOURCES,&r) || r.count_connectors!=1 || r.count_crtcs!=1) return false;
    struct drm_mode_get_connector c={.connector_id=connector,.count_modes=128,.modes_ptr=(uintptr_t)modes};
    struct drm_mode_crtc state;
    if (ioctl(fd,DRM_IOCTL_MODE_GETCONNECTOR,&c) || c.connector_type!=DRM_MODE_CONNECTOR_VIRTUAL ||
        !read_controller(fd,c.encoder_id,&state) || state.crtc_id!=crtc) return false;
    *a=(active_path){connector,c.encoder_id,crtc,0,state.mode};
    return true;
}

static int crash_after_add(int pulse,void *ctx) {
    (void)pulse;
    lab *s=ctx;
    if (!submit(s,ADD_BARS)) _exit(42);
    raise(SIGKILL);
    return 1;
}

static int stall_after_add(int pulse,void *ctx) {
    (void)pulse;
    if (!submit(ctx,ADD_BARS)) return 1;
    for (;;) pause();
}

static int run_forever(int pulse,void *ctx) {
    if (!submit(ctx,ADD_BARS)) return 1;
    return pulse_worker(pulse,NULL);
}

static int stop_after_add(void *ctx) {
    lab *s=ctx;
    struct drm_mode_get_plane p={.plane_id=s->idle.id};
    return ioctl(s->fd,DRM_IOCTL_MODE_GETPLANE,&p)?-1:p.fb_id==s->fb;
}

int main(void) {
    setbuf(stdout,NULL);
    int fd=open("/dev/dri/card0",O_RDWR|O_CLOEXEC|O_NONBLOCK);
    assert(fd>=0);
    char name[32]={0};
    struct drm_version driver={.name_len=sizeof(name)-1,.name=name};
    if (ioctl(fd,DRM_IOCTL_VERSION,&driver) || driver.name_len!=4 || strcmp(name,"vkms")) return 77;
    uint32_t connector=0,crtc=0;
    struct drm_mode_card_res r={.count_connectors=1,.connector_id_ptr=(uintptr_t)&connector,
                                .count_crtcs=1,.crtc_id_ptr=(uintptr_t)&crtc};
    assert(!ioctl(fd,DRM_IOCTL_MODE_GETRESOURCES,&r) && r.count_connectors==1 && r.count_crtcs==1);
    struct drm_mode_modeinfo modes[128];
    struct drm_mode_get_connector c={.connector_id=connector,.count_modes=128,.modes_ptr=(uintptr_t)modes};
    assert(!ioctl(fd,DRM_IOCTL_MODE_GETCONNECTOR,&c) && c.connector_type==DRM_MODE_CONNECTOR_VIRTUAL &&
           c.count_modes>0 && c.count_modes<=128);
    unsigned i=0;
    while (i<c.count_modes && modes[i].hdisplay!=800) i++;
    assert(i<c.count_modes);
    lab background={.fd=fd,.width=modes[i].hdisplay,.height=modes[i].vdisplay,.format=DRM_FORMAT_XRGB8888};
    assert(make_pattern(&background));
    struct drm_mode_crtc output={.set_connectors_ptr=(uintptr_t)&connector,.count_connectors=1,.crtc_id=crtc,
                                 .fb_id=background.fb,.mode_valid=1,.mode=modes[i]};
    assert(!ioctl(fd,DRM_IOCTL_MODE_SETCRTC,&output));
    lab other={.fd=open("/dev/dri/card0",O_RDWR|O_CLOEXEC|O_NONBLOCK),.route=virtual_path};
    assert(other.fd>=0 && !prepare(&other) && other.fb && !other.validated);
    assert(inspect_scope(other.fd,connector,crtc,other.idle.id)==SCOPE_DENIED);
    assert(drop_pattern(&other));
    close(other.fd);
    puts("VKMS non-master refused");
    lab test={.fd=fd,.route=virtual_path};
    assert(prepare(&test) && test.original_fb==background.fb);
    assert(inspect_scope(test.fd,connector,crtc,test.idle.id)==SCOPE_ROUTE);
    assert(!submit(&test,ADD_BARS));
    test.validated=true;
    session_t t={&test,show_worker,NULL,restore_plane,5500,1600};
    assert(supervise(&t)==NORMAL_EXIT && test.removed && idle_now(&test) && unchanged(&test));
    test.removed=false;
    t.check=stop_after_add;
    assert(supervise(&t)==RETURN_KEYS && test.removed && idle_now(&test) && unchanged(&test));
    test.removed=false;
    t.worker=crash_after_add; t.check=NULL;
    assert(supervise(&t)==CHILD_FAILED && test.removed && idle_now(&test) && unchanged(&test));
    test.removed=false;
    t.worker=stall_after_add; t.pulse_ms=500;
    assert(supervise(&t)==HEARTBEAT_LOST && test.removed && idle_now(&test) && unchanged(&test));
    test.removed=false;
    t.worker=run_forever; t.timeout_ms=900;
    assert(supervise(&t)==DEADLINE && test.removed && idle_now(&test) && unchanged(&test));
    assert(drop_pattern(&test));
    close(fd);
    puts("VKMS PASS normal, early stop, worker crash, frozen worker and hard deadline");
    return 0;
}
