// SPDX-License-Identifier: GPL-3.0-or-later
// Fake gralloc and handle transport, real Unix socket packets and pixel checks.
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/socket.h>
enum { AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM=1, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN=2,
       AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN=4, AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE=8 };
typedef struct {
    unsigned width, height, layers, format, stride;
    uint64_t usage;
} AHardwareBuffer_Desc;
typedef struct { AHardwareBuffer_Desc desc; uint32_t pixels[64*73]; } AHardwareBuffer;
static int fault, live;
static AHardwareBuffer *sent;
static int AHardwareBuffer_allocate(const AHardwareBuffer_Desc *desc,AHardwareBuffer **out) {
    if (fault==1) return -1;
    *out=calloc(1,sizeof **out);assert(*out);live++;
    (*out)->desc=*desc;(*out)->desc.stride=fault==2?63:73;
    return 0;
}
static void AHardwareBuffer_describe(AHardwareBuffer *b,AHardwareBuffer_Desc *d) {*d=b->desc;}
static int AHardwareBuffer_lock(AHardwareBuffer *b,uint64_t usage,int fence,void *rect,void **out) {
    assert((b->desc.usage&usage)==usage && fence==-1 && rect==NULL);
    *out=b->pixels;return fault==3?-1:0;
}
static int AHardwareBuffer_unlock(AHardwareBuffer *b,void *fence) {
    assert(!fence && b->pixels[64]==0);
    return fault==4?-1:0;
}
static int AHardwareBuffer_sendHandleToUnixSocket(AHardwareBuffer *b,int fd) {
    sent=b;return fault==5||send(fd,"X",1,0)!=1;
}
static int AHardwareBuffer_recvHandleFromUnixSocket(int fd,AHardwareBuffer **out) {
    char c;
    if (fault==6||recv(fd,&c,1,0)!=1||c!='X')return -1;
    *out=malloc(sizeof **out);assert(*out);live++;
    **out=*sent;
    if (fault==7)(*out)->pixels[63*73+63]^=1;
    if (fault==8)(*out)->desc.width=100;
    return 0;
}
static void AHardwareBuffer_release(AHardwareBuffer *b) {live--;free(b);}
#include "../src/buffer_probe.h"
int main(void) {
    for(fault=0;fault<=8;fault++){
        assert((buffer_worker(-1,NULL)==0)==(fault==0));
        assert(!live);
    }
    puts("Buffer transport checks passed, including padded rows, corrupted pixels and cleanup");
}
