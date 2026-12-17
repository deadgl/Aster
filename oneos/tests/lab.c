// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <assert.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <sys/ioctl.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include "../src/supervisor.h"

static unsigned writes,checks;
static int deny;
static int lease_error;
static uint32_t live_plane=160,live_fb=30,live_crtc=201;
static int fake(int fd,unsigned long op,void *arg) {
    if (op==DRM_IOCTL_MODE_GETPLANE) {
        struct drm_mode_get_plane *p=arg;
        assert(fd==21 && p->plane_id==160);
        p->plane_id=live_plane;
        p->crtc_id=live_crtc;
        p->fb_id=live_fb;
        return 0;
    }
    if (op==DRM_IOCTL_MODE_GET_LEASE) {
        assert(fd==21);
        if (lease_error) {errno=lease_error;return -1;}
        struct drm_mode_get_lease *lease=arg;
        assert(lease->count_objects>=3 && lease->objects_ptr);
        uint32_t ids[]={68,201,160};
        lease->count_objects=3;
        memcpy((void *)(uintptr_t)lease->objects_ptr,ids,sizeof ids);
        return 0;
    }
    assert(fd==21 && op==DRM_IOCTL_MODE_ATOMIC);
    struct drm_mode_atomic *q=arg;
    assert(q->count_objs==1 && *(uint32_t *)(uintptr_t)q->objs_ptr==95);
    assert(*(uint32_t *)(uintptr_t)q->count_props_ptr==10);
    uint32_t *props=(uint32_t *)(uintptr_t)q->props_ptr;
    for (unsigned i=0;i<10;i++) assert(props[i]==200+i);
    uint64_t *values=(uint64_t *)(uintptr_t)q->prop_values_ptr;
    assert((values[0]==30 && values[1]==92) || (!values[0] && !values[1]));
    if (q->flags==DRM_MODE_ATOMIC_TEST_ONLY) {
        checks++;
        if (!deny) return 0;
        errno=EACCES;return -1;
    }
    assert(q->flags==DRM_MODE_PAGE_FLIP_EVENT && q->user_data);
    writes++;
    errno=EIO;return -1;
}
#define ioctl fake
#include "../lab/overlay.h"
#undef ioctl
int main(void) {
    assert(inspect_scope(21,68,201,160)==SCOPE_ROUTE);
    assert(inspect_scope(21,68,201,161)==SCOPE_PARTIAL);
    lease_error=EACCES;
    assert(inspect_scope(21,68,201,160)==SCOPE_DENIED);
    lease_error=ENOTTY;
    assert(inspect_scope(21,68,201,160)==SCOPE_UNKNOWN);
    lab watch={.fd=21,.path={.connector=68,.crtc=201},.idle={.id=160},.fb=30};
    bool known=false;
    assert(access_retained(&watch,&known) && !known);
    lease_error=EPERM;
    assert(!access_retained(&watch,&known));
    lease_error=0;
    watch.idle.id=144;
    assert(!access_retained(&watch,&known));
    watch.idle.id=160;
    assert(access_retained(&watch,&known) && known && bars_attached(&watch));
    lease_error=EACCES;
    assert(!access_retained(&watch,&known) && bars_attached(&watch));
    lease_error=EIO;
    assert(!access_retained(&watch,&known));
    live_fb=31;
    assert(!bars_attached(&watch));
    live_fb=30; live_crtc=202;
    assert(!bars_attached(&watch));
    live_crtc=201; live_plane=144;
    assert(!bars_attached(&watch));
    char table[]="             command   pid dev master a   uid      magic\n"
                 "         test client  1234   3   y    y  1000          0\n";
    FILE *stream=fmemopen(table,sizeof table-1,"r");
    assert(stream && other_master(stream,3,42));
    rewind(stream);
    assert(!other_master(stream,3,1234));
    rewind(stream);
    assert(!other_master(stream,2,42));
    fclose(stream);
    assert(!writes && !checks);
    lab s={.fd=21,.path={.crtc=92},.background=17,.fb=30,.idle={.id=95},.pattern={30,92}};
    for (unsigned i=0;i<NPROP;i++) s.idle.props[i]=200+i;
    assert(!submit(&s,ADD_BARS) && !submit(&s,REMOVE_BARS));
    deny=1;
    assert(!submit(&s,CHECK_ADD) && errno==EACCES && !writes && !s.validated);
    deny=0;
    assert(submit(&s,CHECK_ADD) && submit(&s,CHECK_REMOVE) && checks==3 && !writes);
    s.validated=true;
    s.idle.id=s.background; assert(!submit(&s,ADD_BARS));
    s.idle.id=95; s.idle.state[FB]=1; assert(!submit(&s,ADD_BARS));
    s.idle.state[FB]=0; s.idle.state[CRTC]=1; assert(!submit(&s,ADD_BARS));
    s.idle.state[CRTC]=0; s.pattern[FB]=40; assert(!submit(&s,ADD_BARS));
    s.pattern[FB]=30; s.pattern[CRTC]=28; assert(!submit(&s,ADD_BARS));
    s.pattern[CRTC]=92;
    assert(!writes && !submit(&s,ADD_BARS) && !submit(&s,REMOVE_BARS) && writes==2);
    (void)prepare; (void)restore_plane;
    s.validated=false;
    assert(show_worker(-1,&s)==1 && writes==2);
    puts("KMS Lab atomic property and denial guards passed");
}
