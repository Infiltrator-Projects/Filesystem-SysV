/* SPDX-License-Identifier: GPL-3.0-or-later
 * Independent V7 disk exchange: adapted original Unix kernel code is
 * linked ONLY into this test executable. The production provider remains
 * a Common V2 shared object with no dependency on the oracle.
 */
#define _POSIX_C_SOURCE 200809L
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#include <dlfcn.h>
#include <infiltratr/filesystem_module_v2.h>
#include "v7fs.h"
#include "dskio.h"
enum { BLOCKS=1024, BYTES=BLOCKS*512, LENGTH=8193 };
static uint8_t proof[LENGTH], actual[LENGTH];
static int rd(void *c,uint64_t at,void *p,uint32_t n)
{return pread(*(int*)c,p,n,(off_t)at)==(ssize_t)n?0:-1;}
static int wr(void *c,uint64_t at,const void *p,uint32_t n)
{return pwrite(*(int*)c,p,n,(off_t)at)==(ssize_t)n?0:-1;}
static int flush(void *c){return fsync(*(int*)c);}
static void *alloc(void *c,size_t n){(void)c;return malloc(n);}
static void drop(void *c,void *p){(void)c;free(p);}
static void oracle_open(const char *path,int create)
{
    fprintf(stderr,"oracle open %s create=%d\n",path,create);
    assert(dsk_open(path,BLOCKS,0,create,1,0)==0);
    fprintf(stderr,"oracle disk opened\n");
    if(create){struct v7fs_flparams interleave={.m=3,.n=50};assert(v7fs_mkfs(BLOCKS,40,&interleave)==0);}
    fprintf(stderr,"oracle initialize\n");
    assert(v7fs_init(0)==0);
    fprintf(stderr,"oracle initialized\n");
    assert(v7fs_setreuid(0,0)==0&&v7fs_setregid(0,0)==0);
}
static void oracle_write(const char *path)
{
    /* Upstream v7fs_open uses a lookup-only namei for O_CREAT;
     * use the original kernel mknod path to establish the parent inode. */
    assert(v7fs_mknod(path,0644,0)==0);
    int fd=v7fs_open(path,O_WRONLY,0);assert(fd>=0);
    assert(v7fs_write(fd,proof,LENGTH)==LENGTH);
    assert(v7fs_close(fd)==0);
}
static void oracle_read(const char *path)
{
    int fd=v7fs_open(path,O_RDONLY,0);assert(fd>=0);
    assert(v7fs_read(fd,actual,LENGTH)==LENGTH&&!memcmp(proof,actual,LENGTH));
    assert(v7fs_read(fd,actual,1)==0&&v7fs_close(fd)==0);
}
static void oracle_close(void){assert(v7fs_shutdown()==0&&dsk_close()==0);}
int main(int argc,char **argv)
{
    assert(argc==4);
    for(unsigned i=0;i<LENGTH;i++)proof[i]=(uint8_t)(i*31u+i/17u);
    void *library=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);assert(library);
    IfsFsModuleApiEntryV2 entry;*(void**)(&entry)=dlsym(library,IFS_FS_COMMON_EXPORT_V2);assert(entry);
    const IfsFsModuleApiV2 *api=entry();assert(ifs_fs_api_v2_valid(api,"sysv"));
    const IfsFsCoreOpsV2 *core=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_CORE);
    const IfsFsVolumeOpsV2 *vol=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_VOLUME);
    assert(core&&vol);
    oracle_open(argv[2],1);fprintf(stderr,"oracle write foreign\n");oracle_write("/foreign");oracle_close();
    int fd=open(argv[2],O_RDWR);assert(fd>=0);
    IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof(h),
        .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=BYTES,
        .logical_sector_bytes=512,.physical_sector_bytes=512,.maximum_transfer_bytes=4096,
        .context=&fd,.read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
    uint32_t variant=0;int rc=core->probe(&h,&variant);
    fprintf(stderr,"original V7 image probe=%d variant=%u\n",rc,variant);assert(!rc&&variant==6);
    void *v=NULL;IfsFsVolumeInfoV2 info={.structure_bytes=sizeof(info)};
    assert(core->mount(&h,&v,&info)==0&&v);
    assert(core->read(v,"/foreign",0,actual,LENGTH)==0&&!memcmp(proof,actual,LENGTH));
    assert(core->create(v,"/native",IFS_FS_ENTRY_FILE)==0);
    assert(core->write(v,"/native",0,proof,LENGTH)==0);
    uint64_t errors=99;assert(vol->check(v,0,&errors)==0&&!errors);
    assert(core->unmount(v)==0&&close(fd)==0);
    oracle_open(argv[2],0);oracle_read("/foreign");oracle_read("/native");oracle_close();
    fd=open(argv[3],O_RDWR|O_CREAT|O_TRUNC,0600);assert(fd>=0&&!ftruncate(fd,BYTES));
    assert(vol->format(&h,14,"V7",0)==0);
    assert(core->mount(&h,&v,&info)==0&&v);
    assert(core->create(v,"/native",IFS_FS_ENTRY_FILE)==0);
    assert(core->write(v,"/native",0,proof,LENGTH)==0);
    assert(core->unmount(v)==0&&close(fd)==0);
    oracle_open(argv[3],0);oracle_read("/native");oracle_write("/foreign");oracle_close();
    fd=open(argv[3],O_RDWR);assert(fd>=0);
    assert(core->mount(&h,&v,&info)==0&&v);
    assert(core->read(v,"/foreign",0,actual,LENGTH)==0&&!memcmp(proof,actual,LENGTH));
    assert(vol->check(v,0,&errors)==0&&!errors);
    assert(core->unmount(v)==0&&close(fd)==0&&!dlclose(library));
    puts("Independent original V7 PDP read/write exchange PASS");
    return 0;
}
