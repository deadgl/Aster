// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifdef __ANDROID__
#include <android/hardware_buffer.h>
#endif
#include <stdbool.h>
#include <sys/socket.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../kernel/display_link.h"
#include "supervisor.h"

// Only the worker's own CPU-readable RGBA image crosses this unnamed socket
// pair. No DRM descriptors, panels, other apps' buffers or listeners.
static inline bool test_pixels(AHardwareBuffer *buffer, bool write_image) {
    AHardwareBuffer_Desc d={0};
    AHardwareBuffer_describe(buffer,&d);
    if (d.format!=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM || d.layers!=1 ||
        d.width!=64 || d.height!=64 || d.stride<d.width || d.stride>4096) return false;
    void *ptr=NULL;
    uint64_t usage=write_image?AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN:AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
    if (AHardwareBuffer_lock(buffer,usage,-1,NULL,&ptr)) return false;
    uint32_t *pixels=ptr;
    bool ok=ptr!=NULL;
    for (unsigned y=0;ok&&y<d.height;y++) for (unsigned x=0;x<d.width;x++) {
        uint32_t expected=0xff530000u | (y<<8) | x;
        if (write_image) pixels[y*d.stride+x]=expected;
        else if (pixels[y*d.stride+x]!=expected) {ok=false;break;}
    }
    return !AHardwareBuffer_unlock(buffer,NULL) && ok;
}

static inline bool transfer_header(int src,int dst,struct DisplayPacket p) {
    struct DisplayPacket received={0};
    return send(src,&p,sizeof p,MSG_NOSIGNAL)==(ssize_t)sizeof p &&
        recv(dst,&received,sizeof received,MSG_TRUNC)==(ssize_t)sizeof received &&
        !memcmp(&p,&received,sizeof p);
}

static inline int buffer_worker(int pulse, void *unused) {
    (void)pulse;(void)unused;
    int pair[2];
    if (socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK|SOCK_CLOEXEC,0,pair)) return 1;
    const AHardwareBuffer_Desc desc={
        .width=64,.height=64,.layers=1,.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
        .usage=AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN|AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN|
               AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE
    };
    AHardwareBuffer *src=NULL,*dst=NULL;
    bool ok=!AHardwareBuffer_allocate(&desc,&src) && src && test_pixels(src,true) &&
        transfer_header(pair[0],pair[1],(struct DisplayPacket){kDisplayBuffer,1,0,64,64}) &&
        !AHardwareBuffer_sendHandleToUnixSocket(src,pair[0]) &&
        !AHardwareBuffer_recvHandleFromUnixSocket(pair[1],&dst) && dst &&
        transfer_header(pair[0],pair[1],(struct DisplayPacket){kDisplayFrame,1,0,1,0}) &&
        test_pixels(dst,false) &&
        transfer_header(pair[1],pair[0],(struct DisplayPacket){kDisplayReleased,1,0,0,0});
    if (dst) AHardwareBuffer_release(dst);
    if (src) AHardwareBuffer_release(src);
    close(pair[0]);close(pair[1]);
    return ok?0:1;
}
static inline int buffer_cleanup(void *unused) {(void)unused;return 0;}
static inline int check_buffer(void) {
    if (!getuid() || !geteuid()) {
        puts("Buffer trial: run without root");
        return 6;
    }
    const session_t test={NULL,buffer_worker,NULL,buffer_cleanup,5000,5000};
    enum outcome result=supervise(&test);
    puts(result==NORMAL_EXIT?"Buffer trial: RGBA round trip verified":"Buffer trial: inconclusive");
    return result==NORMAL_EXIT?0:6;
}
