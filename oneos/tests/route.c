// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <assert.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <linux/input.h>
#include <stdint.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "../src/supervisor.h"

// Unexpected requests, including display writes or evdev grabs, fail the test.
static int failure, secondary, mirror, registered;
static int64_t clock_ms;
static int fake_ioctl(int fd, unsigned long op, void *arg) {
    if (op==DRM_IOCTL_GET_CAP) {
        struct drm_get_cap *c=arg;
        c->value=c->capability==DRM_CAP_PRIME?DRM_PRIME_CAP_IMPORT:1;
        return 0;
    }
    if (op==DRM_IOCTL_MODE_GETENCODER) {
        struct drm_mode_get_encoder *e=arg;
        assert(e->encoder_id==123);
        e->crtc_id=77;
        return failure==1 ? -1 : 0;
    }
    if (op==DRM_IOCTL_MODE_GETCRTC) {
        struct drm_mode_crtc *c=arg;
        assert(c->crtc_id==77);
        c->mode_valid=failure!=3;
        c->mode.hdisplay=1234; c->mode.vdisplay=2345;
        c->mode.vrefresh=80;
        return failure==2 ? -1 : 0;
    }
    if (op==EVIOCGPROP((INPUT_PROP_MAX+8)/8)) {
        registered++;
        if (failure==6 || (failure!=7 && registered==2))
            ((unsigned char*)arg)[0]=1<<INPUT_PROP_DIRECT;
        return 1;
    }
    if (op==EVIOCGABS(ABS_MT_SLOT)) {
        ((struct input_absinfo*)arg)->maximum=failure==4?100:9;
        return 0;
    }
    assert(op==EVIOCGMTSLOTS(11*sizeof(int32_t)));
    int32_t *slots=arg;
    assert(slots[0]==ABS_MT_TRACKING_ID);
    if (failure==5 && clock_ms>400) return -1;
    for(int i=1;i<=10;i++) slots[i]=-1;
    if ((mirror || fd==secondary) && ((clock_ms>=450 && clock_ms<540) ||
                                     (clock_ms>=910 && clock_ms<1010))) slots[4]=20;
    return 0;
}
static int64_t fake_clock(void) {return clock_ms;}
static int delay(unsigned us) {clock_ms+=us/1000;return 0;}
#define ioctl fake_ioctl
#define millis fake_clock
#define usleep delay
#include "../src/route_probe.h"

static void simulated_trial(int error,bool duplicate,bool expected) {
    route_probe r={0};
    int fd=open("/dev/null",O_RDONLY|O_CLOEXEC);
    assert(fd>=0);
    clock_ms=0;failure=error;mirror=duplicate;registered=0;
    add_contact_source(&r,fd,"event43");
    add_contact_source(&r,fd,"event2");
    close(fd);
    secondary=r.count==2?r.sources[1].fd:-1;
    r.panels=r.active=1;
    assert(finish_route(&r)==expected && r.count==0);
    if (secondary>=0) assert(fcntl(secondary,F_GETFD)==-1 && errno==EBADF);
}

int main(void) {
    struct drm_mode_get_connector c={.encoder_id=123,.connector_id=913};
    report_caps(-1,"card9");
    for(failure=0;failure<=3;failure++) {
        route_probe r={0};
        report_controller(&r,-1,"card9",&c);
        assert(r.active==(failure==0) && r.panels==1);
    }
    simulated_trial(0,false,true);
    simulated_trial(0,true,false);
    simulated_trial(4,false,false);
    simulated_trial(5,false,false);
    simulated_trial(6,false,false);
    simulated_trial(7,false,false);
    touch_trial t={0};
    assert(tap_sample(&t,300,1,1)==TAP_WAIT);
    assert(tap_sample(&t,600,0,0)==TAP_READY);
    assert(tap_sample(&t,610,2,1)==TAP_WAIT);
    assert(tap_sample(&t,700,0,0)==TAP_FIRST);
    assert(tap_sample(&t,950,1,1)==TAP_AMBIGUOUS);
    assert(tap_sample(&t,940,2,1)==TAP_LOST);
    assert(tap_sample(&t,15000,0,0)==TAP_TIMEOUT);
    puts("Read-only route checks passed");
}
