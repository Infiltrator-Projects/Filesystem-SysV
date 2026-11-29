/* SPDX-License-Identifier: GPL-3.0-or-later
 * New independent Common V2 qualification. The model owns expected
 * contents; the R4 disk oracle reads native bytes, not provider internals.
 */
#define _POSIX_C_SOURCE 200809L
#include <infiltratr/filesystem_module_v2.h>
#include <assert.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SIZE (128u*1024u)
#define BLOCK 1024u
#define NFILE 4u
#define LIMIT 4096u
#define OK(expr) do {int rc_;do {rc_=(expr);if(rc_==IFS_FS_BUSY)sched_yield();}while(rc_==IFS_FS_BUSY);if(rc_!=IFS_FS_OK){fprintf(stderr,"%s:%d: %s -> %d\n",__FILE__,__LINE__,#expr,rc_);abort();}}while(0)
typedef struct {uint8_t *image;uint32_t sector,reads,writes,live,events,fail;const char *option;} Media;
static const IfsFsCoreOpsV2 *core;
static const IfsFsVolumeOpsV2 *vol;
static const IfsFsMetadataOpsV2 *meta;
static const IfsFsAllocationOpsV2 *alloc;
static const IfsFsDefragOpsV2 *defrag;
static int rd(void *p,uint64_t off,void *out,uint32_t n){
    Media *m=p;assert(n&&n<=4096&&!(off%m->sector)&&!(n%m->sector)&&off<=SIZE&&n<=SIZE-off);
    m->reads++;memcpy(out,m->image+off,n);return 0;
}
static int wr(void *p,uint64_t off,const void *in,uint32_t n){
    Media *m=p;assert(n&&n<=4096&&!(off%m->sector)&&!(n%m->sector)&&off<=SIZE&&n<=SIZE-off);
    m->writes++;if(++m->events==m->fail)return -1;memcpy(m->image+off,in,n);return 0;
}
static int flush(void *p){Media *m=p;return ++m->events==m->fail?-1:0;}
static void *allocate(void *p,size_t n){Media *m=p;void *a=malloc(n);if(a)m->live++;return a;}
static void release(void *p,void *a){Media *m=p;assert(a&&m->live);m->live--;free(a);}
static Media medium(unsigned sector,unsigned variant){
    Media m={.image=calloc(1,SIZE),.sector=sector};assert(m.image);
    if(variant==19)m.option="pdp-s5-stateless";
    if(variant==21)m.option="xenix-v7-le";
    if(variant==22)m.option="xenix-v7-be";
    return m;
}
static IfsFsHostRuntimeV2 host(Media *m,int ro){
    IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,.capabilities=IFS_FS_HOST_EXCLUSIVE|
        (ro?IFS_FS_HOST_READ_ONLY:IFS_FS_HOST_DURABLE),.volume_bytes=SIZE,.logical_sector_bytes=m->sector,
        .physical_sector_bytes=m->sector,.maximum_transfer_bytes=4096,.context=m,.read_at=rd,
        .write_at=ro?NULL:wr,.flush=ro?NULL:flush,.allocate=allocate,.release=release};
    if(m->option){h.options_format_id="sysv";h.options_data=m->option;h.options_bytes=(uint32_t)strlen(m->option);}
    return h;
}
static void *mount(IfsFsHostRuntimeV2 *h){
    void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};OK(core->mount(h,&v,&i));assert(v);return v;
}
static void finish(Media *m,void *v){OK(core->unmount(v));assert(!m->live);free(m->image);}
static uint32_t random32(uint32_t *seed){*seed=*seed*1664525u+1013904223u;return *seed^(*seed>>16);}
static void fill(uint8_t *d,unsigned n,uint32_t seed){for(unsigned i=0;i<n;i++)d[i]=(uint8_t)(random32(&seed)>>15);}
static uint64_t length(void *v,const char *p){char name[513];IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=name,.name_capacity=sizeof name};OK(core->stat(v,p,&e));return e.size_bytes;}
static void payload(void *v,const char *p,const uint8_t *data,unsigned n){
    uint8_t *got=malloc(n?n:1);assert(got&&length(v,p)==n);OK(core->read(v,p,0,got,n));assert(!memcmp(got,data,n));free(got);
}
static void check(void *v){uint64_t n=~UINT64_C(0);OK(vol->check(v,0,&n));assert(!n);}
static uint32_t le16(const uint8_t *p){return p[0]|(uint32_t)p[1]<<8;}
static uint32_t le24(const uint8_t *p){return le16(p)|(uint32_t)p[2]<<16;}
static uint32_t le32(const uint8_t *p){return le16(p)|le16(p+2)<<16;}
static unsigned count_free(Media *m,uint8_t free_zone[SIZE/BLOCK]){
    const uint8_t *s=m->image+512,*stack=s+12;unsigned count=le16(s+8),first=le16(s),total=0;
    assert(le32(s+504)==0xfd187e20u&&le32(s+508)==2&&le32(s+4)==SIZE/BLOCK);
    for(;;){
        assert(count<=50);unsigned link=0;
        while(count){
            unsigned b=le32(stack+4*(--count));
            if(!b){assert(!count);link=0;break;}
            assert(b>=first&&b<SIZE/BLOCK&&!free_zone[b]);free_zone[b]=1;total++;link=b;
        }
        if(!link)break;
        const uint8_t *next=m->image+link*BLOCK;count=le16(next);stack=next+4;
    }
    assert(total==le32(s+432));return total;
}
static void native_oracle(Media *m,void *v){
    uint8_t free_zone[SIZE/BLOCK]={0};
    unsigned free_count=count_free(m,free_zone),first=le16(m->image+512);
    IfsFsVolumeInfoV2 info={.structure_bytes=sizeof info};OK(vol->query(v,&info));assert(info.free_bytes==(uint64_t)free_count*BLOCK);
    uint64_t pos=0;while(pos<SIZE){
        IfsFsAllocationRangeV2 r[7];uint32_t n=0;OK(alloc->map(v,pos,r,7,&n));assert(n);
        for(unsigned i=0;i<n;i++){
            assert(r[i].physical_offset==pos&&r[i].length&&r[i].length<=SIZE-pos);
            uint64_t end=pos+r[i].length;
            for(;pos<end;pos+=BLOCK){
                unsigned b=(unsigned)(pos/BLOCK),state=b<first?IFS_FS_SPACE_RESERVED:free_zone[b]?IFS_FS_SPACE_FREE:IFS_FS_SPACE_ALLOCATED;
                assert(r[i].state==state);
            }
            assert(pos==end);
        }
    }
}
typedef struct {unsigned exists,size;uint8_t data[LIMIT];} Model;
static void path(char p[16],unsigned i){snprintf(p,16,"/f%u",i);}
static void model(Media *m,unsigned operations,uint32_t seed){
    IfsFsHostRuntimeV2 h=host(m,0);void *v=mount(&h);
    Model files[NFILE]={0};
    for(unsigned step=0;step<operations;step++){
        unsigned i=random32(&seed)%NFILE,op=random32(&seed)%5;Model *f=&files[i];char p[16];path(p,i);
        if(!f->exists){OK(core->create(v,p,IFS_FS_ENTRY_FILE));f->exists=1;}
        else if(op==0){OK(core->remove(v,p));memset(f,0,sizeof *f);}
        else if(op==1){unsigned n=random32(&seed)%LIMIT;OK(core->truncate(v,p,n));if(n>f->size)memset(f->data+f->size,0,n-f->size);f->size=n;}
        else {
            uint8_t b[197];unsigned n=1+random32(&seed)%sizeof b,off=random32(&seed)%(LIMIT-n);
            fill(b,n,random32(&seed));OK(core->write(v,p,off,b,n));
            if(off>f->size)memset(f->data+f->size,0,off-f->size);
            memcpy(f->data+off,b,n);if(off+n>f->size)f->size=off+n;
        }
        if(step%47==0){
            for(unsigned j=0;j<NFILE;j++)if(files[j].exists){path(p,j);payload(v,p,files[j].data,files[j].size);}
            native_oracle(m,v);
        }
        if(step%193==0){OK(core->unmount(v));assert(!m->live);v=mount(&h);}
    }
    for(unsigned j=0;j<NFILE;j++)if(files[j].exists){char p[16];path(p,j);payload(v,p,files[j].data,files[j].size);}
    native_oracle(m,v);check(v);finish(m,v);
    printf("PASS: %u independent model operations (%u-byte host sectors)\n",operations,m->sector);
}
static void variants(void){
    uint8_t data[713],expected[4096]={0};fill(data,sizeof data,5);memcpy(expected+3383,data,sizeof data);
    for(unsigned variant=1;variant<=32;variant++){
        Media m=medium(variant%2?512:4096,variant);IfsFsHostRuntimeV2 h=host(&m,0);OK(vol->format(&h,variant,NULL,0));
        void *v=mount(&h);OK(core->create(v,"/a",IFS_FS_ENTRY_DIRECTORY));OK(core->create(v,"/a/f",IFS_FS_ENTRY_FILE));
        OK(core->write(v,"/a/f",3383,data,sizeof data));payload(v,"/a/f",expected,sizeof expected);
        OK(meta->hardlink(v,"/a/f","/alias"));payload(v,"/alias",expected,sizeof expected);
        OK(core->rename(v,"/a/f","/a/g"));OK(core->remove(v,"/alias"));OK(core->unmount(v));v=mount(&h);
        payload(v,"/a/g",expected,sizeof expected);OK(core->truncate(v,"/a/g",18));payload(v,"/a/g",expected,18);
        OK(core->remove(v,"/a/g"));OK(core->remove(v,"/a"));check(v);finish(&m,v);
    }
    puts("PASS: all 32 native selectors, sparse contents, directories, hardlinks and remount");
}
static void rename_replacement(void){
    /* Exercise the shared staged namespace path across every selector.
     * Destination hardlinks survive, last links release blocks, empty
     * directories can be replaced, cycles and nonempty targets cannot. */
    for(unsigned variant=1;variant<=32;variant++){
        Media m=medium(variant%2?512:4096,variant);
        IfsFsHostRuntimeV2 h=host(&m,0);OK(vol->format(&h,variant,NULL,0));
        void *v=mount(&h);
        OK(core->create(v,"/src",IFS_FS_ENTRY_DIRECTORY));
        OK(core->create(v,"/dst",IFS_FS_ENTRY_DIRECTORY));
        OK(core->create(v,"/src/a",IFS_FS_ENTRY_FILE));
        OK(core->create(v,"/dst/b",IFS_FS_ENTRY_FILE));
        OK(core->write(v,"/src/a",0,"SOURCE",6));
        OK(core->write(v,"/dst/b",0,"VICTIM",6));
        OK(meta->hardlink(v,"/dst/b","/keep"));
        OK(core->rename(v,"/src/a","/dst/b"));
        payload(v,"/dst/b",(const uint8_t*)"SOURCE",6);
        payload(v,"/keep",(const uint8_t*)"VICTIM",6);
        char name[513];IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=name,.name_capacity=sizeof name};
        assert(core->stat(v,"/src/a",&e)==IFS_FS_NOT_FOUND);
        OK(meta->hardlink(v,"/dst/b","/same"));
        OK(core->rename(v,"/same","/dst/b"));
        payload(v,"/same",(const uint8_t*)"SOURCE",6);
        OK(core->remove(v,"/same"));OK(core->remove(v,"/keep"));
        OK(core->create(v,"/last",IFS_FS_ENTRY_FILE));
        OK(core->write(v,"/last",0,"X",1));
        IfsFsVolumeInfoV2 before={.structure_bytes=sizeof before},after={.structure_bytes=sizeof after};
        OK(vol->query(v,&before));OK(core->rename(v,"/dst/b","/last"));OK(vol->query(v,&after));
        assert(after.free_bytes==before.free_bytes+before.block_bytes);
        payload(v,"/last",(const uint8_t*)"SOURCE",6);
        OK(core->create(v,"/src/sub",IFS_FS_ENTRY_DIRECTORY));
        OK(core->create(v,"/src/sub/f",IFS_FS_ENTRY_FILE));
        OK(core->create(v,"/dst/empty",IFS_FS_ENTRY_DIRECTORY));
        OK(core->rename(v,"/src/sub","/dst/empty"));
        OK(core->stat(v,"/dst/empty/f",&e));
        OK(core->create(v,"/other",IFS_FS_ENTRY_DIRECTORY));
        assert(core->rename(v,"/other","/dst/empty")==IFS_FS_ACCESS);
        assert(core->rename(v,"/last","/other")==IFS_FS_INVALID);
        assert(core->rename(v,"/dst","/dst/empty/cycle")==IFS_FS_INVALID);
        OK(core->create(v,"/empty2",IFS_FS_ENTRY_DIRECTORY));
        OK(core->rename(v,"/other","/empty2"));
        assert(core->stat(v,"/other",&e)==IFS_FS_NOT_FOUND);
        if(variant==18||(variant>=23&&variant<=27)||variant>=29){
            const char *a="/a-very-long-source-name",*b="/a-distinct-long-destination-name";
            OK(core->create(v,a,IFS_FS_ENTRY_FILE));OK(core->write(v,a,0,"L",1));
            OK(core->create(v,b,IFS_FS_ENTRY_FILE));OK(core->rename(v,a,b));
            payload(v,b,(const uint8_t*)"L",1);
            assert(core->stat(v,a,&e)==IFS_FS_NOT_FOUND);
            OK(core->remove(v,b));
        }
        check(v);OK(core->unmount(v));v=mount(&h);check(v);
        payload(v,"/last",(const uint8_t*)"SOURCE",6);
        OK(core->stat(v,"/dst/empty/f",&e));
        finish(&m,v);
    }
    puts("PASS: native POSIX rename replacement across all 32 selectors");
}
/* Independent byte-level S5L directory oracle: original 4.1.1
 * s5l_direnter writes 0xfffe for each complete prefix fragment,
 * and the real inode in the final record. The original superblock
 * header defines the three long-name block-type encodings. */
static void isc_long_names(void){
    for(unsigned variant=30;variant<=32;variant++){
        unsigned block=256u<<(variant-29);
        Media m=medium(512,variant);IfsFsHostRuntimeV2 h=host(&m,0);
        OK(vol->format(&h,variant,NULL,0));assert(le32(m.image+1016)==0xfd187e20u);
        assert(le32(m.image+1020)==(variant-29)*16u);
        void *v=mount(&h);
        char path[515],name[513];
        path[0]='/';for(unsigned i=0;i<512;i++)path[i+1]=(char)('a'+i%26);path[513]=0;
        OK(core->create(v,path,IFS_FS_ENTRY_FILE));OK(core->write(v,path,0,"S5L",3));
        payload(v,path,(const uint8_t*)"S5L",3);
        IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=name,.name_capacity=sizeof name};
        OK(core->stat(v,path,&e));assert(!strcmp(name,path+1));
        /* Root inode 2 occupies the second record of the inode table.
         * Walk direct blocks independently across the name boundary. */
        uint8_t *root=m.image+2*block+64;
        assert(le32(root+8)==(2u+37u)*16u);
        for(unsigned i=0;i<37;i++){
            unsigned off=(2+i)*16u,z=le24(root+12+3*(off/block));
            assert(z&&z<SIZE/block);
            uint8_t *d=m.image+z*block+off%block;
            assert(le16(d)==(i<36?65534u:3u));
            unsigned n=i<36?14u:8u;
            assert(!memcmp(d+2,path+1+14*i,n));
            for(unsigned k=n;k<14;k++)assert(!d[2+k]);
        }
        OK(core->unmount(v));v=mount(&h);payload(v,path,(const uint8_t*)"S5L",3);
        OK(meta->hardlink(v,path,"/alias"));OK(core->rename(v,path,"/replacement"));
        payload(v,"/alias",(const uint8_t*)"S5L",3);payload(v,"/replacement",(const uint8_t*)"S5L",3);
        OK(core->remove(v,"/replacement"));OK(core->remove(v,"/alias"));
        path[513]='x';path[514]=0;assert(core->create(v,path,IFS_FS_ENTRY_FILE)!=IFS_FS_OK);
        check(v);finish(&m,v);
    }
    puts("PASS: ISC S5L 512-byte names, independent continuation bytes and block boundaries");
}
static void sparse_tree(void){
    Media m=medium(512,3);IfsFsHostRuntimeV2 h=host(&m,0);OK(vol->format(&h,3,NULL,0));void *v=mount(&h);
    OK(core->create(v,"/sparse",IFS_FS_ENTRY_FILE));
    const uint64_t locations[]={0,9*BLOCK,10*BLOCK,(10+256)*BLOCK,(10+256+65536)*UINT64_C(1024)};
    uint8_t a[19],b[19];fill(a,sizeof a,71);
    for(unsigned i=0;i<5;i++)OK(core->write(v,"/sparse",locations[i],a,sizeof a));
    OK(core->unmount(v));v=mount(&h);
    for(unsigned i=0;i<5;i++){OK(core->read(v,"/sparse",locations[i],b,sizeof b));assert(!memcmp(a,b,sizeof a));}
    memset(b,1,sizeof b);OK(core->read(v,"/sparse",1234567,b,sizeof b));for(unsigned i=0;i<sizeof b;i++)assert(!b[i]);
    native_oracle(&m,v);OK(core->truncate(v,"/sparse",0));native_oracle(&m,v);check(v);finish(&m,v);
    puts("PASS: direct/single/double/triple indirect boundaries and sparse subtree reclamation");
}
static void metrics(int strict){
    Media m=medium(512,3);IfsFsHostRuntimeV2 h=host(&m,0);OK(vol->format(&h,3,NULL,0));void *v=mount(&h);
    for(unsigned i=0;i<40;i++){char p[16];snprintf(p,sizeof p,"/n%02u",i);OK(core->create(v,p,IFS_FS_ENTRY_FILE));}
    uint8_t a[1024];fill(a,sizeof a,7);OK(core->write(v,"/n39",0,a,sizeof a));
    m.reads=m.writes=0;assert(length(v,"/n39")==sizeof a);unsigned reads=m.reads;
    uint8_t map[SIZE/BLOCK]={0};count_free(&m,map);
    uint8_t *old=malloc(SIZE);assert(old);memcpy(old,m.image,SIZE);
    m.reads=m.writes=0;fill(a,sizeof a,9);OK(core->write(v,"/n39",0,a,sizeof a));
    unsigned mutation_reads=m.reads,mutation_writes=m.writes;
    if(strict){
        assert(reads<=5);
        for(unsigned i=0;i<SIZE/BLOCK;i++)if(map[i])assert(!memcmp(old+i*BLOCK,m.image+i*BLOCK,BLOCK));
    }
    unsigned root=le24(m.image+2*BLOCK+64+12);assert(root>=le16(m.image+512));
    payload(v,"/n39",a,sizeof a);native_oracle(&m,v);check(v);
    free(old);finish(&m,v);
    printf("METRIC: last-name lookup %u reads; unchanged-allocation overwrite %u reads %u writes\n",reads,mutation_reads,mutation_writes);
}

static void maintenance(void){
    Media m=medium(512,3);IfsFsHostRuntimeV2 h=host(&m,0);
    OK(vol->format(&h,3,"NATIVE",0));void *v=mount(&h);
    uint8_t data[3*BLOCK],part[BLOCK];fill(data,sizeof data,136);fill(part,sizeof part,57);
    OK(core->create(v,"/move",IFS_FS_ENTRY_FILE));OK(core->write(v,"/move",0,data,BLOCK));
    OK(core->create(v,"/blocker",IFS_FS_ENTRY_FILE));OK(core->write(v,"/blocker",0,part,BLOCK));
    OK(core->write(v,"/move",BLOCK,data+BLOCK,2*BLOCK));
    OK(meta->hardlink(v,"/move","/alias"));OK(meta->symlink(v,"/link","/alias"));
    char target[32];uint32_t n=0;OK(meta->readlink(v,"/link",target,sizeof target,&n));assert(n==6&&!strcmp(target,"/alias"));
    void *plan=NULL;OK(defrag->plan(v,"/move",0,&plan));assert(plan);
    uint64_t moved=0;OK(defrag->execute(v,plan,&moved));OK(defrag->verify(v,plan));defrag->release_plan(v,plan);
    payload(v,"/move",data,sizeof data);payload(v,"/alias",data,sizeof data);payload(v,"/blocker",part,sizeof part);
    uint64_t errors=0;OK(vol->scrub(v,0,&errors));assert(!errors);native_oracle(&m,v);
    OK(core->unmount(v));v=mount(&h);payload(v,"/alias",data,sizeof data);check(v);
    OK(core->unmount(v));assert(!m.live);
    /* Deliberately invalid native R4 free stack count. Recovery must
     * reconstruct the allocator, even though the in-memory census agrees. */
    m.image[512+8]=51;m.image[512+9]=0;
    uint32_t variant=0;assert(core->probe(&h,&variant)==IFS_FS_CORRUPT);
    v=mount(&h);assert(vol->check(v,0,&errors)==IFS_FS_CORRUPT);
    uint64_t repairs=0;m.fail=m.events+2;
    assert(vol->repair(v,0,&repairs)!=IFS_FS_OK);m.fail=0;
    OK(core->unmount(v));v=mount(&h);OK(vol->repair(v,0,&repairs));assert(repairs);
    native_oracle(&m,v);payload(v,"/alias",data,sizeof data);check(v);finish(&m,v);
    puts("PASS: native relocation, link identity, scrub, interrupted allocator repair and preserved data");
}
static void firmware_reader(void){
    /* Format-free reader qualification uses a byte-authored R4 image.
     * Superblock, inode table, root entries, stack and payload are all
     * provided independently of the production formatter. */
    Media m=medium(512,3);IfsFsHostRuntimeV2 h=host(&m,1);
    uint8_t *s=m.image+512;
    s[0]=3;s[4]=128;s[8]=1;s[12]=5;s[420]=1;s[432]=123;
    /* The native stack starts with a zero sentinel and chains to
     * the next free block. Build the historical stack in reverse. */
    unsigned stack[50]={0},count=1;
    for(unsigned b=127;b>=5;b--){
        if(count==50){uint8_t *p=m.image+b*BLOCK;p[0]=(uint8_t)count;for(unsigned j=0;j<count;j++)p[4+4*j]=(uint8_t)stack[j];count=0;}
        stack[count++]=b;
    }
    s[8]=(uint8_t)count;memset(s+12,0,200);for(unsigned j=0;j<count;j++)s[12+4*j]=(uint8_t)stack[j];
    s[436]=13;s[500]=0x37;s[501]=0x9d;s[502]=0x26;s[503]=0x7c;
    s[504]=0x20;s[505]=0x7e;s[506]=0x18;s[507]=0xfd;s[508]=2;
    uint8_t *inode=m.image+2*BLOCK;
    inode[1]=0x80;inode[2]=1;
    uint8_t *root=inode+64;root[0]=0xed;root[1]=0x41;root[2]=2;root[8]=48;root[12]=3;
    uint8_t *file=root+64;file[0]=0xa4;file[1]=0x81;file[2]=1;file[8]=7;file[12]=4;
    uint8_t *dir=m.image+3*BLOCK;dir[0]=2;dir[2]='.';dir[16]=2;dir[18]='.';dir[19]='.';dir[32]=3;memcpy(dir+34,"fixture",7);
    memcpy(m.image+4*BLOCK,"NATIVE!",7);
    void *v=mount(&h);payload(v,"/fixture",(const uint8_t*)"NATIVE!",7);check(v);
    assert(!m.writes);finish(&m,v);puts("PASS: byte-authored R4 firmware reader and native free-stack census");
}

typedef struct {Media m;uint32_t seed;unsigned operations;} Worker;
static void *worker(void *p){Worker *w=p;model(&w->m,w->operations,w->seed);return NULL;}
int main(int argc,char **argv){
    assert(argc==3);setvbuf(stdout,NULL,_IONBF,0);void *lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);assert(lib);
    IfsFsModuleApiEntryV2 entry=(IfsFsModuleApiEntryV2)dlsym(lib,IFS_FS_COMMON_EXPORT_V2);assert(entry);
    const IfsFsModuleApiV2 *a=entry();assert(ifs_fs_api_v2_valid(a,"sysv"));
    core=(const void*)ifs_fs_group_v2(a,IFS_FS_GROUP_CORE);vol=(const void*)ifs_fs_group_v2(a,IFS_FS_GROUP_VOLUME);
    meta=(const void*)ifs_fs_group_v2(a,IFS_FS_GROUP_METADATA);alloc=(const void*)ifs_fs_group_v2(a,IFS_FS_GROUP_ALLOCATION);
    defrag=(const void*)ifs_fs_group_v2(a,IFS_FS_GROUP_DEFRAG);assert(core&&vol&&meta&&alloc&&defrag);
    if(!strcmp(argv[2],"--firmware"))firmware_reader();
    else if(!strcmp(argv[2],"--check")){assert(core->write);variants();rename_replacement();isc_long_names();sparse_tree();metrics(1);maintenance();}
    else if(!strcmp(argv[2],"--metrics"))metrics(0);
    else if(!strcmp(argv[2],"--stress")){
        for(unsigned i=0;i<4;i++){Media m=medium(i%2?4096:512,3);IfsFsHostRuntimeV2 h=host(&m,0);OK(vol->format(&h,3,NULL,0));model(&m,50000,0xa921f35u+17*i);}
        puts("PASS: 200000 independent model operations");
    }else if(!strcmp(argv[2],"--concurrent")){
        Worker w[8];pthread_t th[8];
        for(unsigned i=0;i<8;i++){w[i]=(Worker){medium(i%2?4096:512,3),0x917a8u+i*19,2000};IfsFsHostRuntimeV2 h=host(&w[i].m,0);OK(vol->format(&h,3,NULL,0));}
        for(unsigned i=0;i<8;i++)assert(!pthread_create(&th[i],NULL,worker,&w[i]));
        for(unsigned i=0;i<8;i++)assert(!pthread_join(th[i],NULL));
        puts("PASS: eight independent concurrent volumes, 16000 operations");
    }else abort();
    assert(!dlclose(lib));return 0;
}
