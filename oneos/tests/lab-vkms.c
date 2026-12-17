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

// Only the VM creates a lease. Its original controller stays alive and holds
// the pre-grant snapshot independently of the worker under test.
typedef struct {
    lab *owner, guest;
    uint32_t lessee;
    int64_t observed;
    bool revoked, recovered;
} grant_trial;

static int granted_worker(int pulse,void *ctx) {
    grant_trial *t=ctx;
    if (close(t->owner->fd)) return 1;
    return show_worker(pulse,&t->guest);
}

static int watch_grant(void *ctx) {
    grant_trial *t=ctx;
    if (t->revoked || !bars_attached(&t->guest)) return 0;
    if (!t->lessee) return 1; // Early stop with an intact grant.
    if (!t->observed) t->observed=millis();
    if (millis()-t->observed<250) return 0;
    struct drm_mode_revoke_lease revoke={.lessee_id=t->lessee};
    assert(!ioctl(t->owner->fd,DRM_IOCTL_MODE_REVOKE_LEASE,&revoke));
    t->revoked=true;
    return 0; // The worker must notice the loss without a cancellation signal.
}

static int recover_grant(void *ctx) {
    grant_trial *t=ctx;
    if (!t->revoked) return restore_plane(&t->guest);
    assert(inspect_scope(t->guest.fd,t->guest.path.connector,t->guest.path.crtc,
                         t->guest.idle.id)!=SCOPE_ROUTE);
    assert(!submit(&t->guest,CHECK_ADD));
    assert(restore_plane(&t->guest)!=0);
    // Revocation did not remove the overlay. Only restore our own pattern
    // from the VM owner's original snapshot, before closing the guest fd.
    lab backup=*t->owner;
    backup.fb=t->guest.fb;
    backup.pattern[FB]=backup.fb;
    assert(unchanged(&backup) && bars_attached(&backup));
    assert(restore_plane(&backup)==0 && backup.removed);
    t->recovered=true;
    return 0;
}

static void exercise_lease(lab *owner) {
    uint32_t objects[]={owner->idle.id,owner->path.connector,owner->path.crtc,owner->background};
    struct drm_mode_create_lease req={.object_ids=(uintptr_t)objects,.object_count=1,
                                      .flags=O_CLOEXEC|O_NONBLOCK};
    assert(ioctl(owner->fd,DRM_IOCTL_MODE_CREATE_LEASE,&req)==-1 && errno==EINVAL);
    puts("VKMS overlay-only lease refused");
    req.object_count=4;
    assert(!ioctl(owner->fd,DRM_IOCTL_MODE_CREATE_LEASE,&req) && req.lessee_id);
    grant_trial t={.owner=owner,.guest={.fd=(int)req.fd,.route=virtual_path}};
    lab *g=&t.guest;
    assert(prepare(g) && same_dsi(&g->path,&owner->path));
    assert(g->background==owner->background && g->original_fb==owner->original_fb &&
           g->idle.id==owner->idle.id && g->fb!=owner->fb);
    assert(inspect_scope(g->fd,g->path.connector,g->path.crtc,g->idle.id)==SCOPE_ROUTE);
    g->validated=true;
    session_t trial={&t,granted_worker,watch_grant,recover_grant,2500,1350};
    assert(supervise(&trial)==RETURN_KEYS && g->removed && idle_now(owner) && unchanged(owner));
    puts("VKMS granted overlay added and removed");
    g->removed=false;
    t.lessee=req.lessee_id;
    assert(supervise(&trial)==CHILD_FAILED && t.revoked && !g->removed && t.recovered);
    assert(idle_now(owner) && unchanged(owner));
    assert(drop_pattern(g) && !close(g->fd));
    puts("VKMS live revocation detected and original owner restored the display");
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
    exercise_lease(&test);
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
