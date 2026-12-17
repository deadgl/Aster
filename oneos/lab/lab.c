// SPDX-License-Identifier: GPL-3.0-or-later
// Executed only by the separately installed KMS Lab. No arbitrary path or device arguments.
#define _GNU_SOURCE
#include <dirent.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "overlay.h"
#include "../src/recovery.h"

static volatile sig_atomic_t interrupted;
static void request_stop(int n) { (void)n; interrupted=1; }
static int keys[64], nkeys;
static bool readable_keys(bool *up,bool *down) {
    *up=*down=false;
    for (int i=0;i<nkeys;i++) {
        unsigned char b[(KEY_MAX+8)/8]={0};
        if (ioctl(keys[i],EVIOCGKEY(sizeof b),b)<0) return false;
        *up |= (b[KEY_VOLUMEUP/8]>>(KEY_VOLUMEUP%8))&1;
        *down |= (b[KEY_VOLUMEDOWN/8]>>(KEY_VOLUMEDOWN%8))&1;
    }
    return nkeys>0;
}

static bool numbered(const char *name,const char *prefix) {
    size_t length=strlen(prefix);
    return !strncmp(name,prefix,length) && name[length] &&
           strspn(name+length,"0123456789")==strlen(name+length);
}

static bool find_keys(void) {
    DIR *d=opendir("/dev/input");
    if (!d) return false;
    bool up=false,down=false;
    struct dirent *e;
    while ((e=readdir(d))) {
        if (!numbered(e->d_name,"event")) continue;
        int fd=openat(dirfd(d),e->d_name,O_RDONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
        if (fd<0) continue;
        unsigned char b[(KEY_MAX+8)/8]={0};
        if (ioctl(fd,EVIOCGBIT(EV_KEY,sizeof b),b)>=0) {
            bool u=(b[KEY_VOLUMEUP/8]>>(KEY_VOLUMEUP%8))&1;
            bool v=(b[KEY_VOLUMEDOWN/8]>>(KEY_VOLUMEDOWN%8))&1;
            if ((u || v) && nkeys<64) {
                up|=u; down|=v;
                keys[nkeys++]=fd;
                continue;
            }
        }
        close(fd);
    }
    closedir(d);
    bool a,b;
    printf("Volume devices %d  up=%d down=%d\n",nkeys,up,down);
    return up && down && readable_keys(&a,&b);
}

static int card(void) {
    DIR *d=opendir("/dev/dri");
    if (!d) return -1;
    struct dirent *e;
    int chosen=-1;
    while ((e=readdir(d))) {
        if (!numbered(e->d_name,"card")) continue;
        int fd=openat(dirfd(d),e->d_name,O_RDWR|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW);
        if (fd<0) { printf("%s unavailable (%s)\n",e->d_name,strerror(errno));continue; }
        struct stat st;
        active_path path;
        if (fstat(fd,&st) || !S_ISCHR(st.st_mode) || !active_dsi(fd,&path)) {
            close(fd); continue;
        }
        if (chosen>=0) {
            close(chosen); close(fd); chosen=-1;
            puts("Multiple active cards. Refusing to guess.");
            break;
        }
        printf("Internal DSI on %s\n",e->d_name);
        chosen=fd;
    }
    closedir(d);
    return chosen;
}

static bool client_gone(void) {
    struct pollfd p={.fd=STDIN_FILENO,.events=POLLIN};
    // No additional input is expected after the one-byte start acknowledgement.
    return interrupted || poll(&p,1,0)!=0;
}

static bool acknowledge(void) {
    struct pollfd p={.fd=STDIN_FILENO,.events=POLLIN};
    char c=0;
    puts("Waiting for foreground app");
    return poll(&p,1,3500)==1 && p.revents==POLLIN && read(0,&c,1)==1 && c=='Y';
}

static int emergency(void *ctx) {
    (void)ctx;
    bool up,down;
    if (client_gone() || !readable_keys(&up,&down)) return -1;
    return up && down;
}

static bool arm(void) {
    puts("Release volume buttons. Hold both for 1.5 s, then let go. 15 s limit.");
    int64_t start=millis();
    chord_t sample={0};
    while (start>=0 && millis()-start<15000) {
        bool up,down;
        if (client_gone() || !readable_keys(&up,&down)) return false;
        if (sample.passed) {
            if (!up && !down) return true;
        } else if (chord_sample(&sample,millis(),true,up,down)) {
            puts("Release both now. Press both again to stop.");
        }
        usleep(15000);
    }
    return false;
}

static int test(bool show) {
    if (getuid()!=0 || geteuid()!=0) {
        puts("Existing root permission required for the separate lab.");
        return 2;
    }
    if (!acknowledge()) return 3;
    puts("Android root verified (uid=0, euid=0). DRM access checked separately.");
    bool buttons=find_keys();
    lab state={.fd=card(),.route=active_dsi,.cancelled=emergency};
    if (state.fd<0) {puts("No single accessible active DSI panel");return 4;}
    char name[64]={0};
    struct drm_version driver={.name_len=sizeof(name)-1,.name=name};
    if (!ioctl(state.fd,DRM_IOCTL_VERSION,&driver) && driver.name_len && driver.name_len<sizeof name &&
        strspn(name,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")==driver.name_len)
        printf("DRM driver %s %d.%d.%d\n",name,driver.version_major,driver.version_minor,driver.version_patchlevel);
    bool eligible=prepare(&state) && buttons && !client_gone();
    int result=5;
    bool can_free=true;
    if (!eligible) {
        puts("BLOCKED. No display commit sent.");
    } else if (!show) {
        result=0;
    } else if (arm() && !emergency(&state) && unchanged(&state) && idle_now(&state) &&
               submit(&state,CHECK_ADD) && submit(&state,CHECK_REMOVE)) {
        state.validated=true;
        session_t trial={&state,show_worker,emergency,restore_plane,4800,1350};
        enum outcome reason=supervise(&trial);
        if (reason==RESTORE_FAILED) {
            can_free=false;
            puts("STOP. Restore unverified. Do not repeat.");
            result=8;
        } else if (reason==NORMAL_EXIT && state.removed) {
            result=0;
        } else {
            printf("Stopped by guard (%d). Original state checked.\n",reason);
            result=7;
        }
    } else puts("Cancelled or display changed. No visible commit sent.");
    if (can_free && !drop_pattern(&state)) {puts("Buffer cleanup failed");result=8;}
    if (close(state.fd)) result=8;
    if (!result) puts(show?"KMS FLIPS VERIFIED":"KMS CHECK READY");
    return result;
}

int main(int argc,char **argv) {
    if (argc!=2 || (strcmp(argv[1],"--check") && strcmp(argv[1],"--show"))) return 2;
    setbuf(stdout,NULL);
    signal(SIGPIPE,SIG_IGN);
    signal(SIGINT,request_stop);
    signal(SIGTERM,request_stop);
    signal(SIGHUP,request_stop);
    int rc=test(!strcmp(argv[1],"--show"));
    while (nkeys) close(keys[--nkeys]);
    return rc;
}
