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
    assert(argc==4);
    int pdp=!strcmp(argv[3],"pdp"),sco=!strcmp(argv[3],"sco");assert(pdp||sco||!strcmp(argv[3],"xenix"));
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
    assert(!rc&&variant==(sco?14u:pdp?16u:8u));
    void *v=NULL;IfsFsVolumeInfoV2 info={.structure_bytes=sizeof info};
    rc=core->mount(&h,&v,&info);printf("mount=%d block=%u free=%llu\n",rc,info.block_bytes,(unsigned long long)info.free_bytes);
    assert(!rc&&v&&info.block_bytes==(pdp?512u:1024u));
    if(!rc){
        char name[256];uint32_t bytes;
        rc=vol->label(v,name,sizeof name,&bytes);printf("label=%d %s\n",rc,name);
        assert(!rc);if(!sco)assert(!strcmp(name,pdp?"root":"mnt"));
        for(unsigned i=0;i<1000;i++){
            IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=name,.name_capacity=sizeof name};
            rc=core->directory_entry(v,"/",i,&e);if(rc)break;
            printf("root %s type=%u size=%llu\n",name,e.type,(unsigned long long)e.size_bytes);
        }
        uint64_t errors=0;rc=vol->check(v,0,&errors);
        printf("check=%d errors=%llu\n",rc,(unsigned long long)errors);
        assert(!rc&&!errors);
        if(sco){
            assert(info.free_bytes==515u*1024u);
            const IfsFsAllocationOpsV2 *a=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_ALLOCATION);
            uint64_t at=0,freebytes=0;IfsFsAllocationRangeV2 ranges[16];
            while(at<h.volume_bytes){uint32_t n=0;assert(!a->map(v,at,ranges,16,&n)&&n);
                for(unsigned j=0;j<n;j++){assert(ranges[j].physical_offset==at&&ranges[j].length&&ranges[j].state!=IFS_FS_SPACE_UNKNOWN);at+=ranges[j].length;if(ranges[j].state==IFS_FS_SPACE_FREE)freebytes+=ranges[j].length;}}
            assert(freebytes==info.free_bytes);
        }
        assert(!core->unmount(v));
    }
    assert(!close(fd));fd=open(argv[2],O_RDWR);assert(fd>=0);
    h.capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE;h.write_at=wr;h.flush=flush;
    if(sco){assert(core->mount(&h,&v,&info)==IFS_FS_UNSUPPORTED&&!v);puts("Original SCO EAFS bitmap and namespace check PASS; logged writes refused");assert(!close(fd)&&!dlclose(lib));return 0;}
    uint8_t device_info[8],after[8];
    if(pdp){
        assert(core->mount(&h,&v,&info)==IFS_FS_UNSUPPORTED&&!v);
        h.options_format_id="sysv";h.options_data="pdp-s5-stateless";
        h.options_bytes=16;
        assert(!rd(&fd,512+418,device_info,sizeof device_info));
    }
    rc=core->mount(&h,&v,&info);printf("exclusive mount=%d\n",rc);
    assert(!rc&&v);
    uint64_t errors=0,initial=info.free_bytes;
    assert(!vol->check(v,0,&errors)&&!errors);
    const char *original=pdp?"/unixrpht":"/xenix";
    char name[256];IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=name,.name_capacity=sizeof name};
    assert(!core->stat(v,original,&e)&&e.size_bytes==(pdp?67336u:369088u));
    uint8_t before[4096],data[4096],actual[4096];
    assert(!core->read(v,original,0,before,sizeof before));
    for(unsigned i=0;i<sizeof data;i++)data[i]=(uint8_t)(i*31u+i/17u);
    assert(!core->create(v,"/nativeproof",IFS_FS_ENTRY_FILE));
    assert(!core->write(v,"/nativeproof",0,data,sizeof data));
    assert(!core->unmount(v));
    assert(!core->mount(&h,&v,&info)&&v);
    assert(!core->read(v,"/nativeproof",0,actual,sizeof actual)&&!memcmp(actual,data,sizeof actual));
    assert(!core->read(v,original,0,actual,sizeof actual)&&!memcmp(actual,before,sizeof actual));
    assert(!core->remove(v,"/nativeproof"));
    assert(!vol->check(v,0,&errors)&&!errors);
    assert(!vol->query(v,&info)&&info.free_bytes==initial);
    assert(!core->unmount(v));
    if(pdp)assert(!rd(&fd,512+418,after,sizeof after)&&!memcmp(after,device_info,sizeof after));
    puts("Archived native media read/write/remount/allocator check PASS");
    assert(!close(fd)&&!dlclose(lib));return 0;
}
