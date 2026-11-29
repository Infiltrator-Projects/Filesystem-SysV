/* SPDX-License-Identifier: GPL-3.0-or-later
 * Sparse test-only backing device for a native multi-list bitmap.
 * No kernel filesystem is used to interpret the volume. The host file
 * simply transports sectors; validate the raw metadata independently. */
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#include <infiltratr/filesystem_module_v2.h>
#include <assert.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
enum { BLOCKS=2102000, B=1024 };
static int rd(void *c,uint64_t off,void *p,uint32_t n)
{return pread(*(int*)c,p,n,(off_t)off)==(ssize_t)n?0:-1;}
static int wr(void *c,uint64_t off,const void *p,uint32_t n)
{return pwrite(*(int*)c,p,n,(off_t)off)==(ssize_t)n?0:-1;}
static int flush(void *c){return fsync(*(int*)c);}
static void *alloc(void *c,size_t n){(void)c;return malloc(n);}
static void drop(void *c,void *p){(void)c;free(p);}
static uint32_t u32(const uint8_t *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
int main(int argc,char **argv)
{
    assert(argc==2);
    void *lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);assert(lib);
    IfsFsModuleApiEntryV2 entry;*(void**)(&entry)=dlsym(lib,IFS_FS_COMMON_EXPORT_V2);assert(entry);
    const IfsFsModuleApiV2 *api=entry();assert(ifs_fs_api_v2_valid(api,"sysv"));
    const IfsFsCoreOpsV2 *core=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_CORE);
    const IfsFsVolumeOpsV2 *vol=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_VOLUME);
    const IfsFsAllocationOpsV2 *allocation=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_ALLOCATION);
    FILE *f=tmpfile();assert(f);int fd=fileno(f);
    assert(!ftruncate(fd,(off_t)BLOCKS*B));
    IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,
       .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,
       .volume_bytes=(uint64_t)BLOCKS*B,.logical_sector_bytes=512,.physical_sector_bytes=512,
       .maximum_transfer_bytes=4096,.context=&fd,.read_at=rd,.write_at=wr,.flush=flush,
       .allocate=alloc,.release=drop};
    assert(!vol->format(&h,29,"MULTI",0));
    uint8_t sb[512],list[B],map[B];
    assert(!rd(&fd,512,sb,sizeof sb)&&u32(sb+468)==2);
    uint32_t first=sb[0]|(uint32_t)sb[1]<<8;
    uint32_t count=(BLOCKS-first+8191u)/8192u;
    assert(count==257&&u32(sb+12)!=u32(sb+16));
    assert(!rd(&fd,(uint64_t)u32(sb+16)*B,list,B));
    uint32_t tail=u32(list);assert(tail>=first&&tail<BLOCKS&&tail!=u32(sb+16));
    for(unsigned i=4;i<B;i++)assert(!list[i]);
    assert(!rd(&fd,(uint64_t)tail*B,map,B));
    uint32_t used=BLOCKS-first-256u*8192u;assert(used&&used<8192);
    for(uint32_t i=0;i<8192;i++)assert(!!(map[i/8]&(1u<<(i%8)))==(i<used));
    void *v=NULL;IfsFsVolumeInfoV2 info={.structure_bytes=sizeof info};
    assert(!core->mount(&h,&v,&info));
    uint64_t freebytes=info.free_bytes,errors=0;
    assert(!vol->check(v,0,&errors)&&!errors);
    IfsFsAllocationRangeV2 range[2];uint32_t n=0;
    assert(!allocation->map(v,(uint64_t)(BLOCKS-1)*B,range,2,&n)&&n==1&&range[0].state==IFS_FS_SPACE_FREE);
    assert(!core->create(v,"/multi-list-proof",IFS_FS_ENTRY_FILE));
    assert(!core->write(v,"/multi-list-proof",0,"PROOF",5));
    assert(!core->unmount(v));assert(!core->mount(&h,&v,&info)&&info.free_bytes==freebytes-B);
    char out[5];assert(!core->read(v,"/multi-list-proof",0,out,5)&&!memcmp(out,"PROOF",5));
    assert(!core->remove(v,"/multi-list-proof")&&!vol->check(v,0,&errors)&&!errors);
    assert(!vol->query(v,&info)&&info.free_bytes==freebytes);
    assert(!core->unmount(v));
    /* A duplicate map-list pointer can never pass ownership validation. */
    memcpy(sb+16,sb+12,4);assert(!wr(&fd,512,sb,sizeof sb));
    uint32_t detected=0;assert(core->probe(&h,&detected)==IFS_FS_CORRUPT&&!detected);
    assert(!fclose(f)&&!dlclose(lib));puts("SCO multi-list native structural qualification PASS");
    return 0;
}
