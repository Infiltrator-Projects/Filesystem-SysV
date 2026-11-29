/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <assert.h>
#include <dlfcn.h>
#include <infiltratr/filesystem_module_v2.h>
static int rd(void *c,uint64_t at,void *p,uint32_t n)
{return pread(*(int*)c,p,n,(off_t)at)==(ssize_t)n?0:-1;}
static int wr(void *c,uint64_t at,const void *p,uint32_t n)
{return pwrite(*(int*)c,p,n,(off_t)at)==(ssize_t)n?0:-1;}
static int flush(void *c){return fsync(*(int*)c);}
static void *alloc(void *c,size_t n){(void)c;return malloc(n);}
static void drop(void *c,void *p){(void)c;free(p);}
int main(int argc,char **argv)
{
    assert(argc==3);
    void *lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);assert(lib);
    IfsFsModuleApiEntryV2 entry;*(void**)(&entry)=dlsym(lib,IFS_FS_COMMON_EXPORT_V2);assert(entry);
    const IfsFsModuleApiV2 *api=entry();assert(ifs_fs_api_v2_valid(api,"sysv"));
    const IfsFsCoreOpsV2 *core=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_CORE);
    const IfsFsVolumeOpsV2 *vol=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_VOLUME);
    int fd=open(argv[2],O_RDONLY);assert(fd>=0);struct stat st;assert(!fstat(fd,&st));
    IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,
        .capabilities=IFS_FS_HOST_READ_ONLY,.volume_bytes=(uint64_t)st.st_size,
        .logical_sector_bytes=512,.physical_sector_bytes=512,.maximum_transfer_bytes=4096,
        .context=&fd,.read_at=rd,.allocate=alloc,.release=drop};
    uint32_t variant=0;int rc=core->probe(&h,&variant);
    printf("%s probe=%d variant=%u\n",argv[2],rc,variant);
    void *v=NULL;IfsFsVolumeInfoV2 info={.structure_bytes=sizeof info};
    rc=core->mount(&h,&v,&info);printf("mount=%d block=%u free=%llu\n",rc,info.block_bytes,(unsigned long long)info.free_bytes);
    if(!rc){
        char name[256];uint32_t bytes;
        rc=vol->label(v,name,sizeof name,&bytes);printf("label=%d %s\n",rc,name);
        for(unsigned i=0;i<1000;i++){
            IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=name,.name_capacity=sizeof name};
            rc=core->directory_entry(v,"/",i,&e);if(rc)break;
            printf("root %s type=%u size=%llu\n",name,e.type,(unsigned long long)e.size_bytes);
        }
        uint64_t errors=0;rc=vol->check(v,0,&errors);
        printf("check=%d errors=%llu\n",rc,(unsigned long long)errors);
        assert(!core->unmount(v));
    }
    assert(!close(fd));fd=open(argv[2],O_RDWR);assert(fd>=0);
    h.capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE;h.write_at=wr;h.flush=flush;
    rc=core->mount(&h,&v,&info);printf("exclusive mount=%d\n",rc);
    if(!rc){
        uint64_t errors=0;rc=vol->check(v,0,&errors);printf("exclusive check=%d errors=%llu\n",rc,(unsigned long long)errors);
        assert(!core->unmount(v));
    }
    assert(!close(fd)&&!dlclose(lib));return 0;
}
