#define _POSIX_C_SOURCE 200809L
#include "progress.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { SAVE_BYTES=40, FINISHED=1, THIRD_PERSON=2, BRANCH_SHIFT=2, BRANCH_MASK=12 };
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static void put32(uint8_t *p,uint32_t n) {
    for (unsigned i=0;i<4;i++)p[i]=(uint8_t)(n>>(8*i));
}
static uint32_t digest(const uint8_t *p,size_t count) {
    uint32_t h=2166136261u;
    for (size_t n=0;n<count;n++)h=(h^p[n])*16777619u;
    return h;
}
int progress_read(const char *path,const Valley *world,Walker *walker) {
    FILE *f=fopen(path,"rb");
    if(!f)return errno==ENOENT?0:-1;
    uint8_t b[SAVE_BYTES];
    const int ok=fread(b,1,sizeof b,f)==sizeof b&&fgetc(f)==EOF&&!ferror(f);
    fclose(f);
    if(!ok || memcmp(b,"ATP1",4) || get32(b+36)!=digest(b,36))return -1;
    float data[7];
    for(unsigned i=0;i<7;i++){
        const uint32_t bits=get32(b+4+4*i);
        memcpy(&data[i],&bits,4);
        if(!isfinite(data[i]))return -1;
    }
    const uint32_t flags=get32(b+32);
    if(flags&~(uint32_t)(THIRD_PERSON|FINISHED|BRANCH_MASK))return -1;
    const float x=data[0],z=data[1],mark=data[2],passed=data[3];
    const unsigned branch=(flags&BRANCH_MASK)>>BRANCH_SHIFT;
    if(branch>BRANCH_COUNT || (branch
        ? !walker_restore_branch(walker,world,branch,x,z,mark,passed)
        : !walker_restore(walker,world,x,z,mark,passed,flags&FINISHED)))return -1;
    walker->yaw=remainderf(data[4],6.2831853f);
    walker->pitch=clampf(data[5],-1.09f,1.09f);
    walker->heading=remainderf(data[6],6.2831853f);
    walker->third_person=!!(flags&THIRD_PERSON);
    return 1;
}
int progress_write(const char *path,const Walker *walker) {
    uint8_t b[SAVE_BYTES]={ 'A','T','P','1' };
    if(walker->branch>BRANCH_COUNT){errno=EINVAL;return 0;}
    const float data[]={walker->foot.x,walker->foot.z,walker->branch?walker->branch_mark:walker->mark,walker->progress,
        walker->yaw,walker->pitch,walker->heading};
    for(unsigned i=0;i<7;i++){
        if(!isfinite(data[i])){errno=EINVAL;return 0;}
        uint32_t bits;
        memcpy(&bits,&data[i],4);
        put32(b+4+4*i,bits);
    }
    put32(b+32,(walker->finished?FINISHED:0)|(walker->third_person?THIRD_PERSON:0)|(walker->branch<<BRANCH_SHIFT));
    put32(b+36,digest(b,36));
    char pending[256];
    const int length=snprintf(pending,sizeof pending,"%s.tmp.XXXXXX",path);
    if(length<0||(size_t)length>=sizeof pending){errno=ENAMETOOLONG;return 0;}
    const int fd=mkstemp(pending);
    if(fd<0)return 0;
    FILE *f=fdopen(fd,"wb");
    if(!f){const int cause=errno;close(fd);unlink(pending);errno=cause;return 0;}
    int ok=fwrite(b,1,sizeof b,f)==sizeof b&&fflush(f)==0;
    if(ok&&fsync(fd)!=0&&errno!=ENOSYS&&errno!=ENOTSUP)ok=0;
    int cause=ok?0:errno;
    if(fclose(f)!=0){if(ok)cause=errno;ok=0;}
    // Both names are in the same project directory. Never truncate the
    // previous checkpoint, even if CCD kills the process mid-write.
    if(ok&&rename(pending,path)==0)return 1;
    if(!cause)cause=errno;
    unlink(pending);errno=cause?cause:EIO;return 0;
}
