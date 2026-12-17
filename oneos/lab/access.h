// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <drm/drm.h>
#include <drm/drm_mode.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/sysmacros.h>
#include <unistd.h>

// Never authorize a commit from these observations. Only the driver can do that.
// GET_LEASE is read-only and goes through DRM_MASTER on Linux's primary node.
enum kms_scope { SCOPE_UNKNOWN, SCOPE_DENIED, SCOPE_PARTIAL, SCOPE_ROUTE };
static enum kms_scope query_scope(int fd,uint32_t connector,uint32_t crtc,uint32_t plane,bool report) {
    uint32_t ids[1024]={0};
    struct drm_mode_get_lease q={.count_objects=1024,.objects_ptr=(uintptr_t)ids};
    if (ioctl(fd,DRM_IOCTL_MODE_GET_LEASE,&q)) {
        int e=errno;
        if (report) printf("DRM GET_LEASE errno=%d (%s)\n",e,strerror(e));
        return e==EACCES || e==EPERM ? SCOPE_DENIED : SCOPE_UNKNOWN;
    }
    if (q.count_objects>1024) return SCOPE_UNKNOWN;
    bool output=false,controller=false,overlay=false;
    for (uint32_t i=0;i<q.count_objects;i++) {
        output |= ids[i]==connector;
        controller |= ids[i]==crtc;
        overlay |= ids[i]==plane;
    }
    if (report) printf("DRM GET_LEASE objects=%u connector=%d crtc=%d plane=%d\n",
                       q.count_objects,output,controller,overlay);
    return output && controller && overlay ? SCOPE_ROUTE : SCOPE_PARTIAL;
}

static enum kms_scope inspect_scope(int fd,uint32_t connector,uint32_t crtc,uint32_t plane) {
    return query_scope(fd,connector,crtc,plane,true);
}

// Linux 6.1 clients table. Do not log task names, process IDs or authentication values.
// Unknown formats, restricted debugfs or racing rows must not be treated as proof of ownership.
static bool other_master(FILE *table,unsigned card,unsigned self) {
    char row[512];
    if (!fgets(row,sizeof row,table) || !strstr(row,"command") || !strstr(row,"pid") ||
        !strstr(row,"dev") || !strstr(row,"master")) return false;
    for (unsigned i=0;i<512 && fgets(row,sizeof row,table);i++) {
        unsigned pid,dev;
        char master,authenticated;
        if (!strchr(row,'\n') || strlen(row)<=20 ||
            sscanf(row+20,"%u %u %c %c",&pid,&dev,&master,&authenticated)!=4 ||
            (master!='y' && master!='n') || (authenticated!='y' && authenticated!='n')) return false;
        if (dev==card && master=='y' && pid && pid!=self) return true;
    }
    return false;
}

static bool other_master_visible(int fd) {
    struct stat st;
    if (fstat(fd,&st) || !S_ISCHR(st.st_mode)) return false;
    unsigned card=minor(st.st_rdev);
    char path[96];
    snprintf(path,sizeof path,"/sys/kernel/debug/dri/%u/clients",card);
    int clients=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW);
    if (clients<0) return false;
    struct statfs fs;
    if (fstatfs(clients,&fs) || fs.f_type!=DEBUGFS_MAGIC) { close(clients); return false; }
    FILE *table=fdopen(clients,"r");
    if (!table) { close(clients); return false; }
    bool found=other_master(table,card,(unsigned)getpid());
    fclose(table);
    return found;
}

static void explain_refusal(int fd,uint32_t connector,uint32_t crtc,uint32_t plane,int error) {
    if (error==EBUSY) {
        puts("KMS busy. The driver reports a competing operation. Ownership is unknown.");
        return;
    }
    enum kms_scope scope=inspect_scope(fd,connector,crtc,plane);
    if (scope==SCOPE_DENIED) {
        puts("KMS access denied. Both atomic and master-gated requests were refused.");
        if (other_master_visible(fd)) puts("DRM clients: another process reports master=y.");
        else puts("DRM clients: no independent owner confirmation.");
    } else if (scope==SCOPE_ROUTE) {
        puts("KMS route listed. The driver still denied this atomic request.");
    } else if (scope==SCOPE_PARTIAL) {
        puts("KMS route incomplete. The selected objects are not all in this DRM lease.");
    } else {
        puts("KMS access undetermined. The lease query was unavailable.");
    }
    puts("No forced takeover. Keep Android display services running.");
}
