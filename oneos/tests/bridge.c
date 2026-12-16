// SPDX-License-Identifier: GPL-3.0-or-later
// Host checks. No real DRM, touch or phone data.
#define _GNU_SOURCE
#include <assert.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <linux/input.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

enum { DIRECT='d',PAD='p',UP='u',DOWN='v' };
static int fault;
static int fake_read(int fd,unsigned long req,void *out) {
    if (req==DRM_IOCTL_MODE_GETRESOURCES) {
        struct drm_mode_card_res *r=out;
        uint32_t *c=(uint32_t *)(uintptr_t)r->connector_id_ptr;
        uint32_t *a=(uint32_t *)(uintptr_t)r->crtc_id_ptr;
        c[0]=44;c[1]=81;a[0]=11;a[1]=12;a[2]=13;
        r->count_connectors=2;r->count_crtcs=fault==3?33:3;
        return 0;
    }
    if (req==DRM_IOCTL_MODE_GETCONNECTOR) {
        struct drm_mode_get_connector *c=out;
        assert(c->count_modes>0 && c->modes_ptr);
        c->connection=1;
        c->encoder_id=130;
        c->connector_type=(fault==1 || c->connector_id==81)?DRM_MODE_CONNECTOR_DSI:DRM_MODE_CONNECTOR_VIRTUAL;
        // Advertised preference must not override the active controller.
        struct drm_mode_modeinfo *m=(void *)(uintptr_t)c->modes_ptr;
        m->hdisplay=1440;m->vdisplay=3120;m->vrefresh=120;m->type=DRM_MODE_TYPE_PREFERRED;
        return 0;
    }
    if (req==DRM_IOCTL_MODE_GETENCODER) {
        struct drm_mode_get_encoder *e=out;
        assert(e->encoder_id==130);
        e->crtc_id=fault==2?87:13;
        return 0;
    }
    if (req==DRM_IOCTL_MODE_GETCRTC) {
        struct drm_mode_crtc *c=out;
        c->mode_valid=fault!=4;
        c->mode.hdisplay=720;c->mode.vdisplay=1560;c->mode.vrefresh=60;
        return 0;
    }
    char tag;
    assert(pread(fd,&tag,1,0)==1);
    unsigned char *p=out;
    if (req==EVIOCGBIT(EV_KEY,(KEY_MAX+8)/8)) {
        int key=tag==UP?KEY_VOLUMEUP:tag==DOWN?KEY_VOLUMEDOWN:0;
        if (key) p[key/8]|=1u<<(key%8);
        return 0;
    }
    if (req==EVIOCGPROP((INPUT_PROP_MAX+8)/8)) {
        if (tag==DIRECT) p[0]|=1u<<INPUT_PROP_DIRECT;
        return 1;
    }
    if (req==EVIOCSCLOCKID) return 0;
    assert(req==EVIOCGABS(ABS_MT_SLOT) || req==EVIOCGABS(ABS_MT_POSITION_X) ||
           req==EVIOCGABS(ABS_MT_POSITION_Y));
    if (tag==UP || tag==DOWN) return -1;
    struct input_absinfo *axis=out;
    axis->maximum=req==EVIOCGABS(ABS_MT_SLOT)?9:4095;
    return 0;
}
#define ioctl fake_read
#include "../src/input_scan.h"
#include "../src/display_transport.h"
#undef ioctl

static void mock_event(int dir,const char *name,char tag) {
    int fd=openat(dir,name,O_CREAT|O_WRONLY|O_TRUNC,0600);
    assert(fd>=0 && write(fd,&tag,1)==1);
    close(fd);
}

static void test_scan(void) {
    char path[]="/tmp/aster-events-XXXXXX";
    assert(mkdtemp(path));
    int dir=open(path,O_RDONLY|O_DIRECTORY);
    assert(dir>=0);
    mock_event(dir,"event5",PAD);
    mock_event(dir,"event90",DIRECT);
    mock_event(dir,"event17",UP);
    ev_dev_t devs[4];
    assert(!open_evdevs(path,devs,4));
    mock_event(dir,"event103",DOWN);
    for(int pass=0;pass<2;pass++) {
        if (pass) {mock_event(dir,"event90",PAD);mock_event(dir,"event5",DIRECT);}
        int n=open_evdevs(path,devs,4),screens=0;
        assert(n==3);
        for(int i=0;i<n;i++) if(devs[i].kind==EV_TOUCH) {
            char tag;
            assert(pread(devs[i].fd,&tag,1,0)==1 && tag==DIRECT && devs[i].touch.count==10);
            screens++;
        }
        assert(screens==1);
        close_evdevs(devs,n);
    }
    mock_event(dir,"event90",DIRECT);
    assert(!open_evdevs(path,devs,4));
    mock_event(dir,"event90",PAD);mock_event(dir,"event5",PAD);
    assert(!open_evdevs(path,devs,4));
    const char *names[]={"event5","event90","event17","event103"};
    for(unsigned i=0;i<4;i++) assert(unlinkat(dir,names[i],0)==0);
    close(dir);assert(!rmdir(path));
}

static void test_slots(void) {
    touch_router t;
    touch_update out[TOUCH_BATCH];
    reset_touch(&t,10);
#define ABS(c,x) assert(route_touch(&t,EV_ABS,c,x,out)==0)
#define SYNC() route_touch(&t,EV_SYN,SYN_REPORT,0,out)
    ABS(ABS_MT_SLOT,9); ABS(ABS_MT_TRACKING_ID,41); ABS(ABS_MT_POSITION_X,3600);
    assert(SYNC()==1 && out[0].finger==0 && out[0].phase==TOUCH_PHASE_DOWN);
    ABS(ABS_MT_SLOT,77);ABS(ABS_MT_TRACKING_ID,-1);assert(SYNC()==0);
    ABS(ABS_MT_SLOT,9);ABS(ABS_MT_POSITION_Y,35);
    assert(SYNC()==1 && out[0].finger==0 && out[0].phase==TOUCH_PHASE_MOVE);
    ABS(ABS_MT_TRACKING_ID,42);ABS(ABS_MT_POSITION_X,120);
    assert(SYNC()==2 && out[0].phase==TOUCH_PHASE_UP && out[0].x==3600);
    assert(out[1].finger==0 && out[1].phase==TOUCH_PHASE_DOWN && out[1].x==120);
    for (int i=0;i<5;i++) {ABS(ABS_MT_SLOT,i);ABS(ABS_MT_TRACKING_ID,80+i);}
    assert(SYNC()==4 && t.points[4].ignored);
    ABS(ABS_MT_SLOT,9);ABS(ABS_MT_TRACKING_ID,-1);assert(SYNC()==1);
    ABS(ABS_MT_SLOT,4);ABS(ABS_MT_POSITION_X,53);assert(SYNC()==0);
    ABS(ABS_MT_TRACKING_ID,222);assert(SYNC()==1 && out[0].finger==0);
    assert(route_touch(&t,EV_SYN,SYN_DROPPED,0,out)==5);
    for(int i=0;i<5;i++) assert(out[i].phase==TOUCH_PHASE_CANCEL && out[i].finger<5);
    ABS(ABS_MT_TRACKING_ID,70);assert(SYNC()==0);assert(SYNC()==0);
    for(int i=0;i<5;i++) {ABS(ABS_MT_SLOT,i);ABS(ABS_MT_TRACKING_ID,90+i);}
    assert(SYNC()==5);
    for(int i=0;i<5;i++) {ABS(ABS_MT_SLOT,i);ABS(ABS_MT_TRACKING_ID,100+i);}
    assert(SYNC()==TOUCH_BATCH);
#undef ABS
#undef SYNC
}

static void test_view(void) {
    uint32_t src[]={1,2,3,4,77,5,6,7,8,77};
    uint32_t dst[16]={0};
    assert(drm_scale_rgba(src,4,2,5,dst,2,1,2));
    assert(dst[0]==drm_rgba_to_xrgb(6) && dst[1]==drm_rgba_to_xrgb(8));
    assert(!drm_scale_rgba(src,4,2,3,dst,2,1,2));
    assert(!drm_scale_rgba(src,4,2,5,dst,2,1,1));
    assert(drm_scale_rgba(src,4,2,5,dst,4,4,4));
    assert(!dst[0] && dst[4]==drm_rgba_to_xrgb(1) && dst[11]==drm_rgba_to_xrgb(8) && !dst[15]);
    drm_view v=drm_fit(4,2,4,4);
    assert(v.h==2 && v.y==1 && drm_view_coord(.25f,4,v.y,v.h)==0);
    assert(drm_view_coord(.75f,4,v.y,v.h)==1);
    v=drm_fit(1440,3120,720,1560);
    assert(v.w==720 && v.h==1560 && !v.x && !v.y);
}

static void test_events(void) {
    struct DisplayPacket p=display_state(true);
    assert(p.magic==kDisplayShowing && p.a==1 && !p.b && p.c==kDisplayVersion);
    assert(!display_state(false).a && display_state(false).c==kDisplayVersion);
    p=(struct DisplayPacket){kDisplayBuffer,44,0,720,1560};
    assert(display_header(p,false) && !display_header(p,true));
    p=(struct DisplayPacket){kDisplayFrame,44,0,19,kDisplayAcquireFence};
    assert(display_header(p,true) && !display_header(p,false));
    p.d=0;
    assert(display_header(p,false) && !display_header(p,true));
    p=(struct DisplayPacket){kDisplayFrame,0,0,0,0};
    assert(display_header(p,false) && !display_header(p,true));
    struct drm_event_vblank stream[2]={
        {.base={DRM_EVENT_VBLANK,sizeof(stream[0])},.user_data=77,.crtc_id=13},
        {.base={DRM_EVENT_FLIP_COMPLETE,sizeof(stream[0])},.user_data=77,.crtc_id=13}
    };
    assert(flip_complete(stream,sizeof stream,77,13)==1);
    assert(flip_complete(stream,sizeof stream[0],77,13)==0);
    assert(flip_complete(stream,sizeof stream,76,13)==0);
    assert(flip_complete(stream,sizeof stream,77,14)==0);
    assert(flip_complete(stream,sizeof stream-1,77,13)<0);
    assert(flip_complete(stream,1,77,13)<0);
    stream[0].base.length=0;
    assert(flip_complete(stream,sizeof stream,77,13)<0);
}

int main(void) {
    active_path path={0};
    assert(active_dsi(-1,&path));
    assert(path.index==2 && path.crtc==13 && path.connector==81);
    assert(path.mode.hdisplay==720 && path.mode.vdisplay==1560 && path.mode.vrefresh==60);
    active_path another=path;
    assert(same_dsi(&path,&another));
    another.mode.vrefresh=120;assert(!same_dsi(&path,&another));
    another=path;another.encoder++;assert(!same_dsi(&path,&another));
    for(fault=1;fault<=4;fault++)assert(!active_dsi(-1,&another));
    test_scan();test_slots();test_view();test_events();
    puts("Bridge checks passed: active DSI, axis aliases, split buttons, slot lifetime, cancellation, scaling and flip events");
}
