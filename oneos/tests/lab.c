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
static int fake(int fd,unsigned long op,void *arg) {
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
