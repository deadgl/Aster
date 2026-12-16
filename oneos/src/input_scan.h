// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <dirent.h>
#include <fcntl.h>
#include <time.h>
#include <unistd.h>
#include "device_route.h"
#include "touch_router.h"

#define MAX_EVDEVS 24
typedef enum { EV_NONE = 0, EV_TOUCH, EV_KEYS } ev_kind_t;
typedef struct {
    int fd;
    ev_kind_t kind;
    bool mono_clock, wake_gesture;
    int32_t min_x, max_x, min_y, max_y;
    touch_router touch;
} ev_dev_t;

static inline void close_evdevs(ev_dev_t *devs, int nev) {
    for (int i=0;i<nev;i++) {
        if (devs[i].fd>=0) close(devs[i].fd);
        devs[i].fd=-1;
    }
}
static inline bool test_bit(const uint8_t *bits, int bit) {
    return (bits[bit/8] & (1u<<(bit%8))) != 0;
}

// The volume buttons may be split across devices. Require a single
// direct multitouch source with valid axes and type-B slots.
static inline int open_evdevs(const char *dir,ev_dev_t *devs,int capacity) {
    DIR *d=opendir(dir);
    if (!d) return 0;
    int n=0;
    bool touch=false,up=false,down=false,ok=true;
    struct dirent *de;
    while ((de=readdir(d))) {
        const char *s=de->d_name;
        if (strncmp(s,"event",5) || !s[5] || s[5+strspn(s+5,"0123456789")]) continue;
        int fd=openat(dirfd(d),s,O_RDONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
        if (fd<0) {ok=false;break;}
        unsigned char k[(KEY_MAX+8)/8]={0};
        if (ioctl(fd,EVIOCGBIT(EV_KEY,sizeof k),k)<0) memset(k,0,sizeof k);
        bool vu=test_bit(k,KEY_VOLUMEUP), vd=test_bit(k,KEY_VOLUMEDOWN);
        struct input_absinfo x={0},y={0},slot={0};
        bool mt=ioctl(fd,EVIOCGABS(ABS_MT_POSITION_X),&x)==0 &&
                ioctl(fd,EVIOCGABS(ABS_MT_POSITION_Y),&y)==0;
        int direct=mt?direct_touch(fd):0;
        if (direct<0 || (direct && (touch || x.minimum>=x.maximum || y.minimum>=y.maximum ||
            ioctl(fd,EVIOCGABS(ABS_MT_SLOT),&slot) || slot.minimum!=0 ||
            slot.maximum<0 || slot.maximum>=MAX_TOUCH_SLOTS))) {
            close(fd);ok=false;break;
        }
        if (!direct && !vu && !vd && !test_bit(k,KEY_POWER)) {close(fd);continue;}
        if (n>=capacity) {close(fd);ok=false;break;}
        ev_dev_t *e=&devs[n++];
        *e=(ev_dev_t){.fd=fd,.kind=direct?EV_TOUCH:EV_KEYS};
        if (direct) {
            touch=true;
            e->min_x=x.minimum;e->max_x=x.maximum;
            e->min_y=y.minimum;e->max_y=y.maximum;
            reset_touch(&e->touch,slot.maximum+1);
            e->touch.slot=slot.value>=0 && slot.value<=slot.maximum?slot.value:-1;
            int clk=CLOCK_MONOTONIC;
            e->mono_clock=ioctl(fd,EVIOCSCLOCKID,&clk)==0;
            const char *wake=getenv("ONEOS_TOUCH_WAKE");
            e->wake_gesture=(!wake || strcmp(wake,"0")) && test_bit(k,KEY_WAKEUP);
        }
        up|=vu; down|=vd;
    }
    closedir(d);
    if (!ok || !touch || !up || !down) {
        close_evdevs(devs,n);
        return 0;
    }
    return n;
}
