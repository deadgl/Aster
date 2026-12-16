// SPDX-License-Identifier: GPL-3.0-or-later
// Only read interfaces. No mode setting, evdev grabs, property writes or service commands.
#define _GNU_SOURCE
#include <dirent.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/system_properties.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#include "recovery.h"
#include "supervisor.h"
#include "route_probe.h"
#include "buffer_probe.h"
#include <sched.h>
#include <sys/mount.h>
#include <sys/stat.h>

#define BIT(buf,n) (((buf)[(n)/8] >> ((n)%8)) & 1)
static int keys[64], nkeys;
static preflight_t state;
static bool line(const char *root,const char *name,const char *leaf,char *out,size_t len) {
    char path[PATH_MAX]; snprintf(path,sizeof path,"%s/%s/%s",root,name,leaf);
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    if(fd<0)return false;
    ssize_t n=read(fd,out,len-1); close(fd);
    if(n<=0)return false;
    out[n]=0;out[strcspn(out,"\r\n")]=0;
    return true;
}
static void inventory(const char *dir,const char *prefix,const char *attr,const char *val) {
    DIR *d=opendir(dir);
    if(!d){printf("%s unavailable (%s)\n",dir,strerror(errno));return;}
    struct dirent *e; int count=0;
    while((e=readdir(d))&&count<128) {
        if(e->d_name[0]=='.'||strncmp(e->d_name,prefix,strlen(prefix)))continue;
        char type[128],value[128],path[PATH_MAX],canonical[PATH_MAX];
        if(!line(dir,e->d_name,attr,type,sizeof type))continue;
        if(!line(dir,e->d_name,val,value,sizeof value))strcpy(value,"unreadable");
        printf("%s %s=%s %s=%s\n",e->d_name,attr,type,val,value);count++;
        if(!strcmp(val,"max_brightness")){
            snprintf(path,sizeof path,"%s/%s",dir,e->d_name);
            if(realpath(path,canonical))printf("  %s\n",canonical);
        }
    }
    if(!count)printf("%s no readable entries\n",dir);
    closedir(d);
}
static void drm_card(int fd,const char *name,route_probe *route) {
    if(route)report_caps(fd,name);
    uint32_t connectors[64]={0};
    struct drm_mode_card_res r={.count_connectors=64,.connector_id_ptr=(uintptr_t)connectors};
    if(ioctl(fd,DRM_IOCTL_MODE_GETRESOURCES,&r)||r.count_connectors>64){
        puts("  DRM topology unavailable");return;
    }
    printf("  connectors=%u crtcs=%u\n",r.count_connectors,r.count_crtcs);
    for(uint32_t i=0;i<r.count_connectors;i++) {
        // A nonzero count avoids requesting a hotplug reprobe.
        struct drm_mode_modeinfo modes[256]={0};
        struct drm_mode_get_connector c={.connector_id=connectors[i],.count_modes=256,.modes_ptr=(uintptr_t)modes};
        if(ioctl(fd,DRM_IOCTL_MODE_GETCONNECTOR,&c)||c.count_modes>256)continue;
        printf("  id=%u type=%u encoder=%u connected=%d\n",c.connector_id,c.connector_type,c.encoder_id,c.connection==1);
        if(c.connection!=1||c.connector_type!=DRM_MODE_CONNECTOR_DSI)continue;
        if(route)report_controller(route,fd,name,&c);
        for(uint32_t j=0;j<c.count_modes;j++) {
            const struct drm_mode_modeinfo *m=&modes[j];
            printf("  DSI %ux%u %u Hz%s\n",m->hdisplay,m->vdisplay,m->vrefresh,
                   (m->type&DRM_MODE_TYPE_PREFERRED)?" preferred":"");
            if(m->hdisplay&&m->vdisplay&&m->vrefresh)state.internal_panel=true;
        }
    }
}
static void nodes(const char *dir,bool input,route_probe *route) {
    DIR *d=opendir(dir);
    if(!d){printf("%s unavailable (%s)\n",dir,strerror(errno));return;}
    struct dirent *e;
    while((e=readdir(d))) {
        const char *s=e->d_name;
        if(input?strncmp(s,"event",5)!=0:(strncmp(s,"card",4)&&strncmp(s,"renderD",7)))continue;
        int fd=openat(dirfd(d),s,O_RDONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
        if(fd<0){
            if(input&&route)route->incomplete=true;
            printf("%s/%s %s\n",dir,s,strerror(errno));continue;
        }
        if(!input){
            printf("%s/%s readable\n",dir,s);
            if(!strncmp(s,"card",4))drm_card(fd,s,route);
        } else {
            unsigned char k[(KEY_MAX+8)/8]={0};
            struct input_absinfo x={0},y={0};
            bool touch=ioctl(fd,EVIOCGABS(ABS_MT_POSITION_X),&x)==0 &&
                       ioctl(fd,EVIOCGABS(ABS_MT_POSITION_Y),&y)==0 && x.maximum>x.minimum && y.maximum>y.minimum;
            if(touch){
                printf("%s touch x=%d..%d y=%d..%d\n",s,x.minimum,x.maximum,y.minimum,y.maximum);
                if(route)add_contact_source(route,fd,s);
            }
            if(ioctl(fd,EVIOCGBIT(EV_KEY,sizeof k),k)>=0) {
                if(BIT(k,KEY_POWER))printf("%s power key\n",s);
                if((BIT(k,KEY_VOLUMEUP)||BIT(k,KEY_VOLUMEDOWN))&&nkeys<64) {
                    printf("%s volume up=%d down=%d\n",s,BIT(k,KEY_VOLUMEUP),BIT(k,KEY_VOLUMEDOWN));
                    keys[nkeys++]=fd;continue;
                }
            }
        }
        close(fd);
    }
    closedir(d);
}
static void property(void *cookie,const char *name,const char *value,uint32_t serial) {
    (void)serial;(void)cookie;
    if(!strncmp(name,"init.svc.",9)&&(strstr(name,"composer")||strstr(name,"surfaceflinger")||
        strstr(name,"thermal")||strstr(name,"audio")))printf("%s=%s\n",name,value);
}
static void each(const prop_info *info,void *cookie) {__system_property_read_callback(info,property,cookie);}
static int check_keys(void *ctx) {
    bool up=false,down=false;
    for(int i=0;i<nkeys;i++) {
        unsigned char bits[(KEY_MAX+8)/8]={0};
        if(ioctl(keys[i],EVIOCGKEY(sizeof bits),bits)<0)return -1;
        up|=BIT(bits,KEY_VOLUMEUP);down|=BIT(bits,KEY_VOLUMEDOWN);
    }
    return chord_sample(ctx,millis(),true,up,down)?1:0;
}
static int close_keys(void *unused) {
    (void)unused;
    int error=0;
    while(nkeys)if(close(keys[--nkeys]))error=1;
    return error;
}
static bool validate_chord(void) {
    if(!nkeys)return false;
    puts("Rehearsal only. Release both volume keys, then hold both for 1.5 s. Timeout 15 s.");
    fflush(stdout);
    chord_t sample={0};
    session_t s={&sample,pulse_worker,check_keys,close_keys,15000,1200};
    enum outcome result=supervise(&s);
    printf("Rehearsal result=%d (1 means both keys stopped the test worker)\n",result);
    return result==RETURN_KEYS;
}
// Only executed in a disposable child on an explicit --check-namespace.
// Nothing is mounted over an existing path. This sets propagation to private
// inside the new namespace and verifies that the parent kept its old one.
static int isolate(int fd,void *arg) {
    (void)fd;
    const struct stat *original=arg;
    struct stat ns;
    if(geteuid()!=0||unshare(CLONE_NEWNS)||stat("/proc/self/ns/mnt",&ns)||
        ns.st_ino==original->st_ino)return 1;
    return mount(NULL,"/",NULL,MS_PRIVATE|MS_REC,NULL);
}
static int original_namespace(void *arg) {
    const struct stat *original=arg;
    struct stat ns;
    return stat("/proc/self/ns/mnt",&ns)||ns.st_ino!=original->st_ino||ns.st_dev!=original->st_dev;
}
static int check_namespace(void) {
    struct stat original;
    if(geteuid()!=0||stat("/proc/self/ns/mnt",&original)) {
        puts("Namespace check unavailable. It requires an existing root session.");
        return 4;
    }
    session_t s={&original,isolate,NULL,original_namespace,3500,3000};
    bool ok=supervise(&s)==NORMAL_EXIT;
    puts(ok?"Private namespace verified, child exited.":"Namespace check failed.");
    return ok?0:4;
}
int main(int argc,char **argv){
    if(argc==2&&!strcmp(argv[1],"--check-buffer"))return check_buffer();
    if(argc==2&&!strcmp(argv[1],"--check-namespace"))return check_namespace();
    const bool chord=argc==2&&!strcmp(argv[1],"--check-chord");
    const bool trial=argc==2&&!strcmp(argv[1],"--check-route");
    if(argc!=1&&!chord&&!trial){puts("Usage: aster-probe [--check-chord | --check-namespace | --check-route | --check-buffer]");return 2;}
    route_probe route={0};
    struct utsname uts; if(!uname(&uts))printf("Kernel %s %s\n",uts.release,uts.machine);
    const char *props[]={"ro.product.model","ro.soc.model","ro.hardware.egl","ro.hardware.vulkan","ro.build.version.release"};
    for(size_t i=0;i<sizeof props/sizeof *props;i++){char v[PROP_VALUE_MAX]={0};if(__system_property_get(props[i],v)>0)printf("%s=%s\n",props[i],v);}
    state.root=geteuid()==0;
    printf("uid=%u kgsl=%s PAL library=%s\n",getuid(),access("/dev/kgsl-3d0",R_OK)?"not readable":"readable",
        access("/vendor/lib64/libpalclient.so",R_OK)?"not readable":"present, ABI unknown");
    nodes("/dev/dri",false,trial?&route:NULL);
    nodes("/dev/input",true,trial?&route:NULL);
    if(!trial){
        inventory("/sys/class/backlight","","brightness","max_brightness");
        inventory("/sys/class/power_supply","","type","capacity");
        inventory("/sys/class/thermal","thermal_zone","type","temp");
        __system_property_foreach(each,NULL);
    }
    inventory("/sys/class/lcd","","vrr","vrr_lfd");
    if(chord)state.chord=validate_chord();
    close_keys(NULL);
    bool observed=trial&&finish_route(&route);
    if(trial)printf("Route trial: %s\n",observed?"observed":"inconclusive");
    printf("Return chord: %s\n",!chord?"not tested":state.chord?"observed":"not verified");
    printf("Direct KMS: %s. No handoff or restore attempted.\n",may_transition(&state)?"eligible":"BLOCKED");
    if(trial&&!observed)return 5;
    return chord&&!state.chord?3:0;
}
