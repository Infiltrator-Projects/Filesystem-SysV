/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <infiltratr/filesystem_module_v2.h>
#include <assert.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
enum {N=256,MAX=N*2048};
static uint8_t disk[MAX],saved[MAX];
static uint8_t large[8700u*1024u];static unsigned big,B,sector,allocs,fail;
static int fail_write_after=-1;
static void p16(uint8_t *p,uint32_t n){p[big?0:1]=n>>8;p[big?1:0]=n;}
static void p32(uint8_t *p,uint32_t n){p16(p+(big?0:2),n>>16);p16(p+(big?2:0),n);}
static void p24(uint8_t *p,uint32_t n){p[big?0:2]=n>>16;p[1]=n>>8;p[big?2:0]=n;}
static uint8_t *blk(unsigned n){return disk+n*B;}
static void ino(unsigned id,unsigned mode,unsigned bytes,unsigned ptr)
{uint8_t *p=blk(2)+(id-1)*64;p16(p,mode);p16(p+2,1);p16(p+4,123);p16(p+6,456);p32(p+8,bytes);p24(p+12,ptr);}
static void dent(uint8_t *p,unsigned id,const char *name){p16(p,id);memcpy(p+2,name,strlen(name));}
static void fixture(unsigned r4)
{
    memset(disk,0,sizeof disk);uint8_t *sb=disk+512;
    p16(sb,4);p32(sb+(r4?4:2),N);p16(sb+(r4?8:6),2);
    /* Two cached free blocks, followed by a terminal free-list block. */
    p32(sb+(r4?12:8),200);p32(sb+(r4?16:12),201);
    p16(blk(200),2);p32(blk(200)+(r4?4:2),0);p32(blk(200)+(r4?8:6),202);
    p32(sb+(r4?432:426),3);p32(sb+(r4?420:414),r4?1000000000u:300000000u);
    memcpy(sb+(r4?440:432),"SYSV",4);
    p32(sb+500,r4?0x7c269d38u-1000000000u:0xcb096f43u);
    p32(sb+504,0xfd187e20);p32(sb+508,B==512?1:B==1024?2:3);
    ino(2,0040755,7*16,4);ino(3,0100644,10*B+37,5);
    ino(4,0040755,3*16,6);ino(5,0100644,3,7);ino(6,0120777,9,8);
    /* A second file spans the double/triple-indirect boundary without
     * allocating its sparse logical range. The physical tree is tiny. */
    uint32_t fan=B/4, double_at=10+fan, triple_at=double_at+fan*fan;
    ino(7,0100644,triple_at*B+1,0);
    p24(blk(2)+6*64+12+33,11);p32(blk(11),12);p32(blk(12),13);
    p24(blk(2)+6*64+12+36,14);p32(blk(14),15);p32(blk(15),16);p32(blk(16),17);
    blk(13)[0]=0x9b;blk(17)[0]=0x5c;
    /* File has direct data, valid sparse holes, and a single indirect tail. */
    p24(blk(2)+2*64+12+30,9);p32(blk(9),10);
    dent(blk(4),2,".");dent(blk(4)+16,2,"..");dent(blk(4)+32,3,"proof.bin");
    dent(blk(4)+48,4,"dir");dent(blk(4)+64,6,"link");dent(blk(4)+80,5,"abcdefghijklmn");dent(blk(4)+96,7,"deep");
    dent(blk(6),4,".");dent(blk(6)+16,2,"..");dent(blk(6)+32,5,"child");
    memcpy(blk(7),"yes",3);memcpy(blk(8),"proof.bin",9);
    for(unsigned i=0;i<B;++i){blk(5)[i]=(uint8_t)(i*31+7);blk(10)[i]=(uint8_t)(i*17+3);}
    memcpy(saved,disk,sizeof disk);
}
static int rd(void *c,uint64_t off,void *out,uint32_t n)
{(void)c;if(fail||off>sizeof disk||n>sizeof disk-off||off%sector||n%sector)return -1;memcpy(out,disk+off,n);return 0;}
static int wr(void *c,uint64_t off,const void *in,uint32_t n)
{(void)c;if(fail||off>sizeof disk||n>sizeof disk-off||off%sector||n%sector)return -1;
 if(fail_write_after==0)return -1;
 if(fail_write_after>0)fail_write_after--;
 memcpy(disk+off,in,n);return 0;}
static int large_rd(void *c,uint64_t off,void *out,uint32_t n)
{(void)c;if(off>sizeof large||n>sizeof large-off||off%512||n%512)return -1;memcpy(out,large+off,n);return 0;}
static int large_wr(void *c,uint64_t off,const void *in,uint32_t n)
{(void)c;if(off>sizeof large||n>sizeof large-off||off%512||n%512)return -1;
 if(fail_write_after==0)return -1;
 if(fail_write_after>0)fail_write_after--;
 memcpy(large+off,in,n);return 0;}
static int flush(void *c){(void)c;return fail?-1:0;}
static uint64_t clock_now(void *c){(void)c;return UINT64_C(1795910400000000000);}
static void *alloc(void *c,size_t n){(void)c;void *p=malloc(n);if(p)++allocs;return p;}
static void drop(void *c,void *p){(void)c;if(p){assert(allocs);--allocs;free(p);}}
int main(int argc,char **argv)
{
    if(argc==4&&!strcmp(argv[1],"--emit")){
        B=1024;big=0;fixture(1);
        FILE *img=fopen(argv[2],"wb"),*proof=fopen(argv[3],"wb");assert(img&&proof);
        assert(fwrite(disk,1,sizeof disk,img)==sizeof disk);
        assert(fwrite(blk(5),1,B,proof)==B);
        uint8_t empty[2048]={0};
        for(unsigned i=1;i<10;++i)assert(fwrite(empty,1,B,proof)==B);
        assert(fwrite(blk(10),1,37,proof)==37);
        assert(!fclose(img)&&!fclose(proof));return 0;
    }
    assert(argc==2);void *lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!lib){puts(dlerror());return 1;}
    IfsFsModuleApiEntryV2 entry;*(void **)(&entry)=dlsym(lib,IFS_FS_COMMON_EXPORT_V2);assert(entry);
    const IfsFsModuleApiV2 *api=entry();assert(ifs_fs_api_v2_valid(api,"sysv"));
    const IfsFsCoreOpsV2 *core=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_CORE);
    const IfsFsVolumeOpsV2 *vol=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_VOLUME);
    const IfsFsMetadataOpsV2 *meta=(const void *)ifs_fs_group_v2(api,IFS_FS_GROUP_METADATA);
    assert(core&&vol&&meta);
    int hosted=(api->runtime_profiles&IFS_FS_PROFILE_HOSTED)!=0;
    assert(!!core->write==hosted&&!!vol->format==hosted);
    const IfsFsAllocationOpsV2 *allocation=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_ALLOCATION);
    const IfsFsDefragOpsV2 *defrag=(const void*)ifs_fs_group_v2(api,IFS_FS_GROUP_DEFRAG);
    assert(allocation&&allocation->map&&defrag&&defrag->map&&vol->check);
    for(big=0;big<2;++big)for(unsigned r4=0;r4<2;++r4)for(B=512;B<=2048;B*=2){
      fixture(r4);
      for(sector=512;sector<=4096;sector*=8){
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof(h),.capabilities=IFS_FS_HOST_READ_ONLY,
          .volume_bytes=sizeof disk,.logical_sector_bytes=sector,.physical_sector_bytes=sector,.maximum_transfer_bytes=4096,
          .read_at=rd,.allocate=alloc,.release=drop};
        uint32_t variant=0;assert(core->probe(&h,&variant)==0&&variant==(r4?3u:1u)+big&&!allocs);
        void *v=NULL,*other=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        assert(core->mount(&h,&v,&i)==0&&v&&i.total_bytes==N*B&&i.free_bytes==3*B);
        assert(core->mount(&h,&other,&i)==0&&other!=v);
        char name[64];IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=name,.name_capacity=sizeof name};
        assert(core->directory_entry(v,"/",0,&e)==0&&!strcmp(name,"proof.bin"));
        assert(core->directory_entry(v,"/",3,&e)==0&&!strcmp(name,"abcdefghijklmn"));
        assert(core->directory_entry(v,"/",4,&e)==0&&!strcmp(name,"deep"));
        assert(core->directory_entry(v,"/",5,&e)==IFS_FS_END);
        assert(core->stat(v,"/proof.bin",&e)==0&&e.size_bytes==10*B+37);
        unsigned char buf[2048];assert(core->read(v,"/proof.bin",0,buf,B)==0&&!memcmp(buf,blk(5),B));
        memset(buf,255,B);assert(core->read(v,"/proof.bin",B,buf,B)==0);
        for(unsigned j=0;j<B;++j)assert(!buf[j]);
        assert(core->read(v,"/proof.bin",10*B,buf,37)==0&&!memcmp(buf,blk(10),37));
        uint64_t fan=B/4,double_at=10+fan,triple_at=double_at+fan*fan;
        assert(core->read(v,"/deep",double_at*B,buf,1)==0&&buf[0]==0x9b);
        assert(core->read(v,"/deep",triple_at*B,buf,1)==0&&buf[0]==0x5c);
        assert(core->read(v,"/deep",triple_at*B-1,buf,2)==0&&!buf[0]&&buf[1]==0x5c);
        p32(blk(16),14);assert(core->read(v,"/deep",triple_at*B,buf,1)==IFS_FS_CORRUPT);
        memcpy(disk,saved,sizeof disk);
        assert(core->read(v,"/dir/child",0,buf,3)==0&&!memcmp(buf,"yes",3));
        uint32_t n;assert(meta->readlink(v,"/link",name,sizeof name,&n)==0&&n==9&&!strcmp(name,"proof.bin"));
        assert(vol->label(v,name,sizeof name,&n)==0&&n==4&&!strcmp(name,"SYSV"));
        p32(blk(9),9);assert(core->read(v,"/proof.bin",10*B,buf,1)==IFS_FS_CORRUPT);
        p32(blk(9),201);assert(core->read(v,"/proof.bin",10*B,buf,1)==IFS_FS_CORRUPT);
        memcpy(disk,saved,sizeof disk);
        fail=1;assert(core->stat(v,"/",&e)!=0);fail=0;
        assert(core->unmount(v)==0&&core->unmount(v)==IFS_FS_INVALID&&core->unmount(other)==0&&!allocs);
        p32(blk(200)+(r4?8:6),201);assert(core->probe(&h,&variant)==IFS_FS_CORRUPT&&!allocs);
        memcpy(disk,saved,sizeof disk);
        assert(!memcmp(disk,saved,sizeof disk));
      }
    }
    if(hosted)for(unsigned variant=1;variant<=22;variant=variant==17?20:variant+1)for(sector=512;sector<=4096;sector*=8){
        memset(disk,0,sizeof(disk));B=variant<=4?1024:variant<=8?512:variant<=12?2048:variant<=15||variant>=20?512:1024;
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof(h),
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
          .logical_sector_bytes=sector,.physical_sector_bytes=sector,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
        if(variant>=21){
            h.options_format_id="sysv";h.options_data=variant==21?"xenix-v7-le":"xenix-v7-be";h.options_bytes=11;
        }
        const char *initial_label=variant==15?"noname":"NATIVE";
        const char *new_label=variant==15?"xxxxx ":"MUTATE";
        assert(vol->format(&h,variant,initial_label,0)==0);
        if(variant==20){
            const uint8_t *sb=disk+512;
            const uint8_t signature[]={0,0x2b,0x55,0x44,0,0,0,1};
            assert(!memcmp(sb+496,signature,sizeof signature)&&sb[444]==0x46);
            assert(!memcmp(sb+432,"NATIVE",6));
        }
        if(variant>=21)assert(disk[512+440]==0x46&&!memcmp(disk+512+428,"NATIVE",6));
        uint32_t detected=0;assert(core->probe(&h,&detected)==0&&detected==(variant>=20?variant-3:variant<=12?(variant-1)%4+1:variant-8));
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        assert(core->mount(&h,&v,&i)==0&&v&&i.block_bytes==B);
        uint64_t initial=i.free_bytes,errors=99;
        assert(vol->check(v,0,&errors)==0&&!errors);
        assert(vol->set_label(v,new_label)==0);
        char label[8];uint32_t labelbytes;
        assert(vol->label(v,label,sizeof(label),&labelbytes)==0&&labelbytes==6&&!strcmp(label,new_label));
        assert(core->create(v,"/dir",IFS_FS_ENTRY_DIRECTORY)==0);
        assert(core->create(v,"/dev",IFS_FS_ENTRY_CHAR_DEVICE)==0);
        IfsFsDeviceNumberV2 device={12,34};uint32_t device_bytes=0;
        assert(meta->set_xattr(v,"/dev",IFS_FS_DEVICE_PROPERTY,&device,sizeof(device),0)==0);
        device=(IfsFsDeviceNumberV2){0};
        assert(meta->get_xattr(v,"/dev",IFS_FS_DEVICE_PROPERTY,&device,sizeof(device),&device_bytes)==0&&device_bytes==sizeof(device)&&device.major_number==12&&device.minor_number==34);
        assert(core->rename(v,"/dev","/dev2")==0);
        assert(meta->hardlink(v,"/dev2","/devicealias")==0);
        assert(core->remove(v,"/dev2")==0);
        assert(meta->get_xattr(v,"/devicealias",IFS_FS_DEVICE_PROPERTY,&device,sizeof(device),&device_bytes)==0&&device.major_number==12&&device.minor_number==34);
        assert(core->remove(v,"/devicealias")==0);
        assert(core->create(v,"/fifo",IFS_FS_ENTRY_FIFO)==0);
        assert(core->remove(v,"/fifo")==0);
        assert(vol->scrub(v,0,&errors)==0&&!errors);
        assert(core->create(v,"/dir/file",IFS_FS_ENTRY_FILE)==0);
        IfsFsMetadataV2 metadata={.structure_bytes=sizeof(metadata),.mask=IFS_FS_META_SET_MODE|IFS_FS_META_SET_TIMES,
          .mode=0100600,.owner=42,.group=123,.accessed_ns=INT64_C(1700000000000000000),
          .modified_ns=INT64_C(1700000001000000000),.changed_ns=INT64_C(1700000002000000000)};
        assert(meta->set(v,"/dir/file",&metadata)==0);
        assert(meta->get(v,"/dir/file",&metadata)==0&&metadata.mode==0100600&&metadata.owner==42&&metadata.group==123&&
          metadata.accessed_ns==INT64_C(1700000000000000000)&&metadata.modified_ns==INT64_C(1700000001000000000)&&metadata.changed_ns==INT64_C(1700000002000000000));
        assert(core->create(v,"/dir/file",IFS_FS_ENTRY_FILE)==IFS_FS_EXISTS);
        uint8_t data[2048],out[2048];for(unsigned j=0;j<sizeof(data);j++)data[j]=(uint8_t)(j*17u+5);
        assert(core->write(v,"/dir/file",0,data,sizeof(data))==0);
        assert(core->read(v,"/dir/file",0,out,sizeof(out))==0&&!memcmp(data,out,sizeof(out)));
        assert(meta->hardlink(v,"/dir/file","/alias")==0);
        assert(meta->symlink(v,"/symlink","/dir/file")==0);
        char target[32];uint32_t targetbytes;
        assert(meta->readlink(v,"/symlink",target,sizeof(target),&targetbytes)==0&&targetbytes==9&&!strcmp(target,"/dir/file"));
        assert(core->read(v,"/alias",0,out,sizeof(out))==0&&!memcmp(data,out,sizeof(out)));
        assert(core->remove(v,"/symlink")==0&&core->remove(v,"/alias")==0);
        assert(core->create(v,"/frag",IFS_FS_ENTRY_FILE)==0);
        assert(core->create(v,"/filler",IFS_FS_ENTRY_FILE)==0);
        for(unsigned j=0;j<12;j++){
            assert(core->write(v,"/frag",(uint64_t)j*B,data,B)==0);
            assert(core->write(v,"/filler",(uint64_t)j*B,data,B)==0);
        }
        IfsFsExtentV2 extents[20];uint32_t count;
        assert(defrag->map(v,"/frag",0,extents,20,&count)==0&&count>1);
        void *plan=NULL;uint64_t moved=0;
        assert(defrag->plan(v,"/frag",0,&plan)==0&&plan);
        assert(defrag->execute(v,plan,&moved)==0&&moved==12u*B);
        assert(defrag->verify(v,plan)==0);defrag->release_plan(v,plan);
        assert(defrag->map(v,"/frag",0,extents,20,&count)==0&&count==1);
        for(unsigned j=0;j<12;j++)assert(core->read(v,"/frag",(uint64_t)j*B,out,B)==0&&!memcmp(data,out,B));
        assert(core->remove(v,"/frag")==0&&core->remove(v,"/filler")==0);
        assert(core->create(v,"/sparse",IFS_FS_ENTRY_FILE)==0);
        assert(core->create(v,"/filler",IFS_FS_ENTRY_FILE)==0);
        assert(core->truncate(v,"/sparse",12u*B+1)==0);
        assert(core->write(v,"/sparse",0,"A",1)==0);
        assert(core->write(v,"/filler",0,"F",1)==0);
        assert(core->write(v,"/sparse",12u*B,"B",1)==0);
        assert(vol->query(v,&i)==0);uint64_t sparse_free=i.free_bytes;
        assert(meta->hardlink(v,"/sparse","/sparsealias")==0);
        assert(defrag->plan(v,"/",0,&plan)==0&&plan);
        assert(defrag->execute(v,plan,&moved)==0&&moved==B+1u);
        assert(defrag->verify(v,plan)==0);defrag->release_plan(v,plan);
        assert(defrag->map(v,"/sparse",0,extents,20,&count)==0&&count==3);
        assert(extents[0].length==B&&!extents[0].flags);
        assert(extents[1].logical_offset==B&&extents[1].length==11u*B&&extents[1].flags==IFS_FS_EXTENT_HOLE&&!extents[1].physical_offset);
        assert(extents[2].logical_offset==12u*B&&extents[2].physical_offset==extents[0].physical_offset+B&&extents[2].length==1);
        assert(vol->query(v,&i)==0&&i.free_bytes==sparse_free);
        assert(core->read(v,"/sparse",0,out,B)==0&&out[0]=='A');
        assert(core->read(v,"/sparse",B,out,B)==0);for(unsigned j=0;j<B;j++)assert(!out[j]);
        assert(core->read(v,"/sparse",12u*B,out,1)==0&&out[0]=='B');
        assert(core->read(v,"/sparsealias",12u*B,out,1)==0&&out[0]=='B');
        assert(core->remove(v,"/sparsealias")==0);
        assert(core->remove(v,"/sparse")==0&&core->remove(v,"/filler")==0);
        uint64_t single=10u*B,double_at=(10u+B/4u)*B,triple_at=(10u+B/4u+(B/4u)*(B/4u))*B;
        assert(core->write(v,"/dir/file",single+3,"S",1)==0);
        assert(core->write(v,"/dir/file",double_at+5,"D",1)==0);
        assert(core->write(v,"/dir/file",triple_at+7,"T",1)==0);
        assert(core->read(v,"/dir/file",single,out,4)==0&&!out[0]&&!out[1]&&!out[2]&&out[3]=='S');
        assert(core->read(v,"/dir/file",double_at+5,out,1)==0&&out[0]=='D');
        assert(core->read(v,"/dir/file",triple_at+7,out,1)==0&&out[0]=='T');
        assert(vol->check(v,0,&errors)==0&&!errors);
        assert(core->truncate(v,"/dir/file",1027)==0);
        assert(core->truncate(v,"/dir/file",4096)==0);
        assert(core->read(v,"/dir/file",1024,out,2048)==0&&!memcmp(out,data+1024,3));
        for(unsigned j=3;j<sizeof(out);j++)assert(!out[j]);
        assert(core->rename(v,"/dir/file","/moved")==0);
        assert(core->remove(v,"/dir")==0);
        assert(core->create(v,"/a",IFS_FS_ENTRY_DIRECTORY)==0);
        assert(core->create(v,"/a/b",IFS_FS_ENTRY_DIRECTORY)==0);
        assert(core->rename(v,"/a","/a/b/c")==IFS_FS_INVALID);
        assert(core->rename(v,"/a/b","/b")==0);
        assert(core->remove(v,"/a")==0&&core->remove(v,"/b")==0);
        assert(core->unmount(v)==0&&!allocs);
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(vol->label(v,label,sizeof(label),&labelbytes)==0&&!strcmp(label,new_label));
        assert(meta->get(v,"/moved",&metadata)==0&&metadata.mode==0100600&&metadata.owner==42&&metadata.group==123);
        assert(core->read(v,"/moved",0,out,1027)==0&&!memcmp(out,data,1027));
        /* Interrupt immediately after durable dirty publication. No
         * committed inode or data changes are yet visible. A new mount
         * must reconstruct ownership and require explicit repair. */
        fail_write_after=1;
        assert(core->write(v,"/moved",0,"X",1)==IFS_FS_IO_ERROR);
        fail_write_after=-1;
        assert(core->unmount(v)==0&&!allocs);
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(vol->check(v,0,&errors)==IFS_FS_CORRUPT&&errors==1);
        assert(core->write(v,"/moved",0,"X",1)==IFS_FS_BUSY);
        uint64_t repairs=0;
        assert(vol->repair(v,0,&repairs)==0&&repairs==1);
        assert(vol->check(v,0,&errors)==0&&!errors);
        assert(core->read(v,"/moved",0,out,1027)==0&&!memcmp(out,data,1027));
        assert(core->remove(v,"/moved")==0);
        assert(vol->check(v,0,&errors)==0&&!errors);
        assert(vol->query(v,&i)==0&&i.free_bytes==initial);
        uint64_t at=0,freebytes=0;uint32_t n;IfsFsAllocationRangeV2 runs[4];
        while(at<h.volume_bytes){
            assert(allocation->map(v,at,runs,4,&n)==0&&n);
            for(unsigned j=0;j<n;j++){assert(runs[j].physical_offset==at&&runs[j].length&&runs[j].state!=IFS_FS_SPACE_UNKNOWN);at+=runs[j].length;if(runs[j].state==IFS_FS_SPACE_FREE)freebytes+=runs[j].length;}
        }
        assert(allocation->map(v,at,runs,4,&n)==IFS_FS_END&&!n&&freebytes==initial);
        assert(core->unmount(v)==0&&!allocs);
    }
    /* Explicit pre-signature PDP System V must retain its own tail. */
    if(hosted){
        memset(disk,0,sizeof disk);sector=512;B=512;
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
          .logical_sector_bytes=512,.physical_sector_bytes=512,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
        assert(vol->format(&h,19,"PDP",0)==IFS_FS_UNSUPPORTED);
        h.options_format_id="sysv";h.options_data="pdp-s5-stateless";h.options_bytes=16;
        assert(!vol->format(&h,19,"PDP",0));
        uint32_t variant=0;assert(!core->probe(&h,&variant)&&variant==16);
        IfsFsVolumeInfoV2 info={.structure_bytes=sizeof info};void *v=NULL;
        assert(!core->mount(&h,&v,&info)&&info.block_bytes==512);
        assert(!core->create(v,"/proof",IFS_FS_ENTRY_FILE));
        assert(!core->write(v,"/proof",0,"PDP",3));
        assert(!core->unmount(v));
        assert(!core->mount(&h,&v,&info));char buf[3];uint64_t errors=99;
        assert(!core->read(v,"/proof",0,buf,3)&&!memcmp(buf,"PDP",3));
        assert(!vol->check(v,0,&errors)&&!errors);
        assert(!core->unmount(v)&&!allocs);
    }
    /* Native SCO ES51K names: all six endian/block combinations. */
    if(hosted)for(unsigned format=18;format<=27;format=format==18?23:format+1)for(sector=512;sector<=4096;sector*=8){
        memset(disk,0,sizeof disk);B=format==18||format==25?1024:format<=24?512:2048;
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof(h),
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
          .logical_sector_bytes=sector,.physical_sector_bytes=sector,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
        assert(vol->format(&h,format,"ES51K",0)==0);
        uint32_t variant=0;assert(core->probe(&h,&variant)==0&&variant==10u+(format==24||format==25||format==27));
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        assert(core->mount(&h,&v,&i)==0&&v&&i.max_name_bytes==255&&i.block_bytes==B);
        char path[257],other[257],name[256],buf[8];path[0]='/';other[0]='/';
        for(unsigned j=1;j<=255;j++)path[j]=(char)('a'+j%26);
        path[256]=0;memcpy(other,path,sizeof path);other[255]='Z';
        assert(core->create(v,path,IFS_FS_ENTRY_FILE)==0);
        assert(core->write(v,path,0,"EXTENDED",8)==0);
        assert(core->create(v,other,IFS_FS_ENTRY_FILE)==0);
        IfsFsEntryV2 e={.structure_bytes=sizeof e,.name=name,.name_capacity=sizeof name};
        assert(core->directory_entry(v,"/",0,&e)==0&&e.name_bytes==255&&!strcmp(name,path+1));
        assert(core->directory_entry(v,"/",1,&e)==0&&e.name_bytes==255&&!strcmp(name,other+1));
        assert(core->rename(v,path,"/short")==0);
        assert(core->read(v,"/short",0,buf,8)==0&&!memcmp(buf,"EXTENDED",8));
        assert(core->stat(v,path,&e)==IFS_FS_NOT_FOUND);
        assert(core->rename(v,"/short",path)==0);
        assert(meta->hardlink(v,path,"/another_long_alias_with_multiple_chunks")==0);
        assert(core->remove(v,path)==0);
        assert(core->unmount(v)==0&&!allocs);
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(core->read(v,"/another_long_alias_with_multiple_chunks",0,buf,8)==0&&!memcmp(buf,"EXTENDED",8));
        assert(core->stat(v,other,&e)==0&&e.name_bytes==255);
        assert(core->remove(v,other)==0);
        assert(core->remove(v,"/another_long_alias_with_multiple_chunks")==0);
        uint64_t errors;assert(vol->check(v,0,&errors)==0&&!errors);
        assert(core->unmount(v)==0&&!allocs);
    }
    /* Generate a conventional native volume, shift it by the documented
     * whole-track prefix, then prove that physical maps and writes remain
     * partition-relative and never overwrite that prefix. */
    if(hosted)for(unsigned shift=9;shift<=18;shift+=shift==9?6:3){
        unsigned prefix=shift*1024u;sector=512;
        memset(disk,0,sizeof disk);
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof(h),
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE|IFS_FS_HOST_CLOCK,.volume_bytes=sizeof disk-prefix,
          .logical_sector_bytes=sector,.physical_sector_bytes=sector,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop,
          .monotonic_ns=clock_now,.realtime_ns=clock_now};
        assert(vol->format(&h,3,"SHIFT",0)==0);
        memmove(disk+prefix,disk,sizeof disk-prefix);memset(disk,0xa6,prefix);
        h.volume_bytes=sizeof disk;
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        uint32_t variant=0;assert(core->probe(&h,&variant)==0&&variant==3);
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(core->create(v,"/track.bin",IFS_FS_ENTRY_FILE)==0);
        assert(core->write(v,"/track.bin",0,"TRACK",5)==0);
        IfsFsMetadataV2 m={.structure_bytes=sizeof m};
        assert(meta->get(v,"/track.bin",&m)==0&&m.accessed_ns==(int64_t)clock_now(NULL)&&m.modified_ns==(int64_t)clock_now(NULL)&&m.changed_ns==(int64_t)clock_now(NULL));
        IfsFsExtentV2 e[2];uint32_t n;
        assert(defrag->map(v,"/track.bin",0,e,2,&n)==0&&n==1&&e[0].physical_offset>=prefix&&!memcmp(disk+e[0].physical_offset,"TRACK",5));
        IfsFsAllocationRangeV2 range[1];assert(allocation->map(v,0,range,1,&n)==0&&n==1&&range[0].state==IFS_FS_SPACE_RESERVED&&range[0].length>=prefix);
        assert(core->unmount(v)==0&&!allocs);
        for(unsigned j=0;j<prefix;j++)assert(disk[j]==0xa6);
        assert(core->mount(&h,&v,&i)==0&&v);
        char out[5];assert(core->read(v,"/track.bin",0,out,5)==0&&!memcmp(out,"TRACK",5));
        uint64_t errors;assert(vol->check(v,0,&errors)==0&&!errors);
        assert(core->unmount(v)==0&&!allocs);
    }
    if(hosted)for(big=0;big<2;big++){
        sector=512;memset(disk,0,sizeof disk);
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof(h),
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
          .logical_sector_bytes=sector,.physical_sector_bytes=sector,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
        assert(vol->format(&h,3+big,"ACTIVE",0)==0);
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};uint64_t repaired;
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(core->create(v,"/proof",IFS_FS_ENTRY_FILE)==0);
        assert(core->write(v,"/proof",0,"proof",5)==0);
        assert(core->unmount(v)==0&&!allocs);
        for(unsigned form=0;form<2;form++){
            p32(disk+512+500,form?0x5e72d81au-1000000000u:0x5e72d81au);
            assert(core->mount(&h,&v,&i)==0&&v);
            assert(core->write(v,"/proof",0,"X",1)==IFS_FS_BUSY);
            assert(vol->repair(v,0,&repaired)==0&&repaired==1);
            char out[5];assert(core->read(v,"/proof",0,out,5)==0&&!memcmp(out,"proof",5));
            assert(core->unmount(v)==0&&!allocs);
        }
        p32(disk+512+500,0xbadbc14bu);uint32_t variant=99;
        assert(core->probe(&h,&variant)==IFS_FS_UNSUPPORTED&&!variant&&!allocs);
    }
    /* A clean state is not proof of a sound allocator. Recover the
     * free chain from the independently checked inode graph, and refuse
     * a duplicate namespace even when every inode has the right link count. */
    if(hosted)for(big=0;big<2;big++){
        sector=512;B=1024;memset(disk,0,sizeof disk);
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof(h),
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
          .logical_sector_bytes=sector,.physical_sector_bytes=sector,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
        assert(vol->format(&h,3+big,"REPAIR",0)==0);
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(core->create(v,"/first",IFS_FS_ENTRY_FILE)==0);
        assert(core->write(v,"/first",0,"PRESERVE",8)==0);
        assert(core->create(v,"/other",IFS_FS_ENTRY_FILE)==0);
        assert(vol->query(v,&i)==0);
        uint64_t freebytes=i.free_bytes;
        assert(core->unmount(v)==0&&!allocs);
        memcpy(saved,disk,sizeof disk);
        p16(disk+512+8,51);
        uint32_t variant=99;
        assert(core->probe(&h,&variant)==IFS_FS_CORRUPT&&!variant&&!allocs);
        assert(core->mount(&h,&v,&i)==0&&v);
        uint64_t repaired=0,errors=0;
        assert(vol->check(v,0,&errors)==IFS_FS_CORRUPT&&errors==1);
        assert(core->write(v,"/first",0,"X",1)==IFS_FS_BUSY);
        /* Crash after dirty marker publication, before the rebuild. */
        fail_write_after=1;
        assert(vol->repair(v,0,&repaired)==IFS_FS_IO_ERROR&&!repaired);
        fail_write_after=-1;
        assert(core->unmount(v)==0&&!allocs);
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(vol->repair(v,0,&repaired)==0&&repaired==1);
        assert(vol->check(v,0,&errors)==0&&!errors);
        char out[8];assert(core->read(v,"/first",0,out,8)==0&&!memcmp(out,"PRESERVE",8));
        assert(vol->query(v,&i)==0&&i.free_bytes==freebytes);
        assert(core->unmount(v)==0&&!allocs);
        assert(core->probe(&h,&variant)==0&&variant==3+big);
        /* Positive incorrect link counts are repairable only where the
         * complete directory graph establishes the actual reference count. */
        memcpy(disk,saved,sizeof disk);
        p16(disk+2*B+64+2,7); /* root */
        p16(disk+2*B+128+2,5); /* first regular file */
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(vol->check(v,0,&errors)==IFS_FS_CORRUPT&&errors==1);
        assert(vol->repair(v,0,&repaired)==0&&repaired==3);
        assert(vol->check(v,0,&errors)==0&&!errors);
        assert(core->read(v,"/first",0,out,8)==0&&!memcmp(out,"PRESERVE",8));
        assert(core->unmount(v)==0&&!allocs);
        /* A live but unreachable inode must not be discarded as free. */
        memcpy(disk,saved,sizeof disk);
        unsigned root_block=2+(sizeof disk/B)/32;
        memset(disk+root_block*B+2*16,0,16); /* first: inode 3, with data */
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(vol->check(v,0,&errors)==IFS_FS_CORRUPT&&errors==1);
        assert(vol->repair(v,0,&repaired)==0&&repaired==2);
        assert(vol->check(v,0,&errors)==0&&!errors);
        assert(core->read(v,"/#00003.00000",0,out,8)==0&&!memcmp(out,"PRESERVE",8));
        assert(core->unmount(v)==0&&!allocs);
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(core->read(v,"/#00003.00000",0,out,8)==0&&!memcmp(out,"PRESERVE",8));
        assert(core->unmount(v)==0&&!allocs);
        /* Byte-authored duplicate names without cross-linked blocks. */
        memcpy(disk,saved,sizeof disk);
        unsigned first_data=2+(sizeof disk/B)/32;
        uint8_t *root=disk+first_data*B;
        assert(!memcmp(root+2*16+2,"first",5)&&!memcmp(root+3*16+2,"other",5));
        memcpy(root+3*16+2,root+2*16+2,14);
        assert(core->mount(&h,&v,&i)==IFS_FS_CORRUPT&&!v&&!allocs);
    }
    /* Independently damage a directory entry and nested dotdot record. */
    if(hosted)for(big=0;big<2;big++){
        sector=512;B=1024;memset(disk,0,sizeof disk);
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof(h),
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
          .logical_sector_bytes=sector,.physical_sector_bytes=sector,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
        assert(vol->format(&h,3+big,"TREE",0)==0);
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(core->create(v,"/tree",IFS_FS_ENTRY_DIRECTORY)==0);
        assert(core->create(v,"/tree/nested",IFS_FS_ENTRY_DIRECTORY)==0);
        assert(core->create(v,"/tree/nested/data",IFS_FS_ENTRY_FILE)==0);
        assert(core->write(v,"/tree/nested/data",0,"PRESERVE",8)==0);
        assert(core->unmount(v)==0&&!allocs);
        unsigned root_block=2+(sizeof disk/B)/32;
        uint8_t *ptr=disk+2*B+3*64+12;
        unsigned nested_block=((unsigned)ptr[big?0:2]<<16)|((unsigned)ptr[1]<<8)|ptr[big?2:0];
        assert(nested_block>root_block&&nested_block<sizeof disk/B);
        assert(!memcmp(blk(root_block)+34,"tree",4));
        memset(blk(root_block)+32,0,16);
        p16(blk(nested_block)+16,2);
        uint64_t repaired=0,errors=0;
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(vol->check(v,0,&errors)==IFS_FS_CORRUPT);
        assert(vol->repair(v,0,&repaired)==0&&repaired>=3);
        assert(vol->check(v,0,&errors)==0&&!errors);
        assert(core->unmount(v)==0&&!allocs);
        assert(core->mount(&h,&v,&i)==0&&v);
        char out[8];
        assert(core->read(v,"/#00003.00000/nested/data",0,out,8)==0&&!memcmp(out,"PRESERVE",8));
        assert(vol->check(v,0,&errors)==0&&!errors);
        assert(core->unmount(v)==0&&!allocs);
    }
    /* POSIX names permit a literal backslash byte. Exercise both
     * ordinary and extended directories without host path normalization. */
    if(hosted)for(unsigned selector=3;selector<=18;selector+=15){
        memset(disk,0,sizeof disk);B=1024;sector=512;big=0;
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
          .logical_sector_bytes=512,.physical_sector_bytes=512,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
        assert(!vol->format(&h,selector,"NAMES",0));
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        assert(!core->mount(&h,&v,&i));
        assert(!core->create(v,"/a\\\\b",IFS_FS_ENTRY_FILE));
        assert(!core->write(v,"/a\\\\b",0,"X",1));
        assert(!core->rename(v,"/a\\\\b","/c\\\\d"));
        assert(!core->unmount(v)&&!allocs);
        assert(!core->mount(&h,&v,&i));
        char ch;assert(!core->read(v,"/c\\\\d",0,&ch,1)&&ch=='X');
        assert(!core->remove(v,"/c\\\\d"));
        uint64_t errors=99;assert(!vol->check(v,0,&errors)&&!errors);
        assert(!core->create(v,"/.ilog0000",IFS_FS_ENTRY_FILE));
        assert(!core->create(v,"/.slog0000",IFS_FS_ENTRY_FILE));
        assert(!core->write(v,"/.ilog0000",0,"LOG",3));
        assert(!core->unmount(v)&&!allocs);
        /* Independent byte-authored log references using the offsets
         * observed on original OpenServer media. No replay is claimed. */
        p32(disk+512+476,3);p32(disk+512+484,4);
        memcpy(saved,disk,sizeof disk);
        assert(core->mount(&h,&v,&i)==IFS_FS_UNSUPPORTED&&!v&&!allocs);
        assert(!memcmp(saved,disk,sizeof disk));
        h.capabilities=IFS_FS_HOST_READ_ONLY;h.write_at=NULL;h.flush=NULL;
        assert(!core->mount(&h,&v,&i));
        char log[3];assert(!core->read(v,"/.ilog0000",0,log,3)&&!memcmp(log,"LOG",3));
        assert(!core->unmount(v)&&!allocs);
        assert(!memcmp(saved,disk,sizeof disk));
        h.capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE;h.write_at=wr;h.flush=flush;
        p32(disk+512+500,0x5e72d81au);
        memcpy(saved,disk,sizeof disk);
        assert(core->mount(&h,&v,&i)==IFS_FS_UNSUPPORTED&&!v&&!allocs);
        assert(!memcmp(saved,disk,sizeof disk));
    }
    /* All five documented SCO cluster settings round-trip through
     * the format options. Invalid values must not change a byte. */
    if(hosted){
        const char *opts[]={"sco-cluster=1","sco-cluster=2","sco-cluster=4","sco-cluster=8","sco-cluster=16"};
        for(unsigned j=0;j<5;j++){
            memset(disk,0,sizeof disk);sector=512;B=1024;big=0;
            IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,
              .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
              .logical_sector_bytes=512,.physical_sector_bytes=512,.maximum_transfer_bytes=4096,
              .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop,
              .options_format_id="sysv",.options_data=opts[j],.options_bytes=(uint32_t)strlen(opts[j])};
            assert(!vol->format(&h,29,"CLUST",0)&&disk[512+452]==(1u<<j));
            h.options_format_id=NULL;h.options_data=NULL;h.options_bytes=0;
            void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
            assert(!core->mount(&h,&v,&i));uint64_t before=i.free_bytes,errors=0;
            assert(!core->create(v,"/nearby",IFS_FS_ENTRY_FILE));
            uint8_t data[4096];memset(data,0x5a,sizeof data);
            assert(!core->write(v,"/nearby",0,data,sizeof data));
            assert(!core->unmount(v)&&!allocs);
            assert(!core->mount(&h,&v,&i)&&i.free_bytes==before-sizeof data);
            uint8_t out[4096];assert(!core->read(v,"/nearby",0,out,sizeof out)&&!memcmp(data,out,sizeof data));
            assert(!core->remove(v,"/nearby")&&!vol->check(v,0,&errors)&&!errors);
            assert(!core->unmount(v)&&!allocs);
            memcpy(saved,disk,sizeof disk);h.options_format_id="sysv";
            h.options_data="sco-cluster=3";h.options_bytes=13;
            assert(vol->format(&h,29,"INVALID",0)==IFS_FS_INVALID&&!memcmp(saved,disk,sizeof disk));
        }
    }
    /* Verified single-map SCO layout: exact independent bitmap census,
     * reserve map/list zones, native mutation, remount and repair. */
    if(hosted)for(unsigned format=28;format<=29;format++){
        memset(disk,0,sizeof disk);B=1024;big=0;sector=512;
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
          .logical_sector_bytes=sector,.physical_sector_bytes=sector,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
        assert(!vol->format(&h,format,"SCO",0));
        uint8_t *sb=disk+512;
        unsigned first=sb[0]|sb[1]<<8;
        assert(sb[8]==255&&sb[9]==255&&sb[452]==16);
        assert(sb[12]==first+1&&sb[464]==first&&blk(first+1)[0]==first);
        assert((blk(first)[0]&7)==0);
        uint32_t detected=0;assert(!core->probe(&h,&detected)&&detected==(format==28?12u:14u));
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        assert(!core->mount(&h,&v,&i));
        uint64_t initial=i.free_bytes,errors=0;
        assert(initial==(sizeof disk/B-first-3)*B);
        assert(!vol->check(v,0,&errors)&&!errors);
        const char *path=format==29?"/long-native-eafs-file":"/native";
        assert(!core->create(v,path,IFS_FS_ENTRY_FILE));
        assert(!core->write(v,path,0,"BITMAP",6));
        assert(!core->unmount(v)&&!allocs);
        assert(!core->mount(&h,&v,&i)&&i.free_bytes==initial-B);
        char out[6];assert(!core->read(v,path,0,out,6)&&!memcmp(out,"BITMAP",6));
        assert(!vol->check(v,0,&errors)&&!errors);
        assert(!core->remove(v,path));
        assert(!vol->query(v,&i)&&i.free_bytes==initial);
        assert(!core->unmount(v)&&!allocs);
        /* Exercise real relocation on the bitmap allocator, including
         * data verification, persisted ownership and interrupted writes. */
        assert(!core->mount(&h,&v,&i));
        assert(!core->create(v,"/frag",IFS_FS_ENTRY_FILE));
        assert(!core->create(v,"/filler",IFS_FS_ENTRY_FILE));
        uint8_t payload[1024],actual[1024];
        for(unsigned j=0;j<B;j++)payload[j]=(uint8_t)(j*17u+5u);
        for(unsigned j=0;j<12;j++){
            assert(!core->write(v,"/frag",(uint64_t)j*B,payload,B));
            assert(!core->write(v,"/filler",(uint64_t)j*B,payload,B));
        }
        IfsFsExtentV2 extents[20];uint32_t count=0;
        assert(!defrag->map(v,"/frag",0,extents,20,&count)&&count>1);
        void *plan=NULL;uint64_t moved=0;
        assert(!defrag->plan(v,"/frag",0,&plan)&&plan);
        assert(!defrag->execute(v,plan,&moved)&&moved==12u*B);
        assert(!defrag->verify(v,plan));defrag->release_plan(v,plan);
        assert(!defrag->map(v,"/frag",0,extents,20,&count)&&count==1);
        assert(!core->unmount(v)&&!allocs);
        assert(!core->mount(&h,&v,&i));
        for(unsigned j=0;j<12;j++)assert(!core->read(v,"/frag",(uint64_t)j*B,actual,B)&&!memcmp(payload,actual,B));
        fail_write_after=1;
        assert(core->write(v,"/frag",0,"X",1)==IFS_FS_IO_ERROR);
        fail_write_after=-1;
        assert(!core->unmount(v)&&!allocs);
        assert(!core->mount(&h,&v,&i));
        assert(vol->check(v,0,&errors)==IFS_FS_CORRUPT&&errors==1);
        uint64_t recovery=0;assert(!vol->repair(v,0,&recovery)&&recovery==1);
        assert(!core->read(v,"/frag",0,actual,B)&&!memcmp(payload,actual,B));
        assert(!core->remove(v,"/frag")&&!core->remove(v,"/filler"));
        assert(!vol->check(v,0,&errors)&&!errors);
        assert(!vol->query(v,&i)&&i.free_bytes==initial);
        assert(!core->unmount(v)&&!allocs);
        /* Corrupt one free bit into the reserved bitmap zone. Repair
         * must reconstruct the original exact bitmap from ownership. */
        blk(first)[0]|=1;
        assert(!core->mount(&h,&v,&i));
        uint64_t repaired=0;assert(!vol->repair(v,0,&repaired)&&repaired==1);
        assert(!vol->check(v,0,&errors)&&!errors);
        assert(!core->unmount(v)&&!allocs&&!(blk(first)[0]&1));
        /* A logging inode is not safe to mutate using the classic
         * transaction path. The original layout can still be read. */
        p32(sb+476,24);
        assert(core->mount(&h,&v,&i)==IFS_FS_UNSUPPORTED&&!v&&!allocs);
        h.capabilities=IFS_FS_HOST_READ_ONLY;h.write_at=NULL;h.flush=NULL;
        assert(!core->mount(&h,&v,&i)&&!vol->check(v,0,&errors)&&!errors);
        assert(!core->unmount(v)&&!allocs);
    }
    /* AFS/EAFS native directory and data layout, with opaque bitmap.
     * These are namespace fixtures, not fabricated bitmap qualification. */
    if(hosted)for(unsigned extended=0;extended<2;extended++){
        memset(disk,0,sizeof disk);sector=512;B=1024;big=0;
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof(h),
          .capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE,.volume_bytes=sizeof disk,
          .logical_sector_bytes=sector,.physical_sector_bytes=sector,.maximum_transfer_bytes=4096,
          .read_at=rd,.write_at=wr,.flush=flush,.allocate=alloc,.release=drop};
        assert(vol->format(&h,extended?18:3,"SCO",0)==0);
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        const char *path=extended?"/long-native-eafs-file":"/afs-file";
        assert(core->mount(&h,&v,&i)==0&&v);
        assert(core->create(v,path,IFS_FS_ENTRY_FILE)==0);
        assert(core->write(v,path,0,"SCO-PROOF",9)==0);
        assert(core->unmount(v)==0&&!allocs);
        p16(disk+512+8,65535);
        /* Opaque bytes must never be interpreted as the SysV chain. */
        memset(disk+512+12,0xa5,200);
        memcpy(saved,disk,sizeof disk);
        uint32_t variant=0;
        assert(core->probe(&h,&variant)==0&&variant==(extended?14u:12u));
        assert(core->mount(&h,&v,&i)==IFS_FS_UNSUPPORTED&&!v&&!allocs);
        h.capabilities=IFS_FS_HOST_READ_ONLY;h.write_at=NULL;h.flush=NULL;
        assert(core->mount(&h,&v,&i)==0&&v);
        char out[9];assert(core->read(v,path,0,out,9)==0&&!memcmp(out,"SCO-PROOF",9));
        uint64_t errors=99;assert(vol->check(v,0,&errors)==IFS_FS_UNSUPPORTED);
        void *plan=NULL;assert(defrag->plan(v,path,0,&plan)==IFS_FS_UNSUPPORTED&&!plan);
        uint64_t at=0;unsigned unknown=0;IfsFsAllocationRangeV2 ranges[8];uint32_t n;
        while(at<h.volume_bytes){
            assert(allocation->map(v,at,ranges,8,&n)==0&&n);
            for(unsigned j=0;j<n;j++){
                assert(ranges[j].state!=IFS_FS_SPACE_FREE);
                if(ranges[j].state==IFS_FS_SPACE_UNKNOWN)unknown=1;
                at+=ranges[j].length;
            }
        }
        assert(unknown&&core->unmount(v)==0&&!allocs&&!memcmp(saved,disk,sizeof disk));
    }
    /* Independently byte-authored two-map extension of the verified
     * list encoding. This is a structural fixture, not an original SCO
     * interoperability claim. Test page-boundary mapping, reserved
     * blocks, tail bits, duplicate pointers and cross-page mutation. */
    {
        memset(large,0,sizeof large);big=0;
        const unsigned first=10,blocks=8700,root=13;
        uint8_t *sb=large+512;
        p16(sb,first);p32(sb+4,blocks);p16(sb+8,65535);p32(sb+12,11);
        p32(sb+420,1000000000u);p32(sb+432,blocks-root-1);
        p16(sb+436,126);p32(sb+452,16);p32(sb+456,1);p32(sb+460,first);
        p32(sb+464,10);p32(sb+468,1);p32(sb+500,0x7c269d38u-1000000000u);
        p32(sb+504,0xfd187e21u);p32(sb+508,2);
        uint8_t *ino=large+2048;p16(ino,0100000u);
        ino+=64;p16(ino,0040755u);p16(ino+2,2);p32(ino+8,32);p24(ino+12,root);
        dent(large+root*1024,2,".");dent(large+root*1024+16,2,"..");
        p32(large+11*1024,10);p32(large+11*1024+4,12);
        for(unsigned z=root+1;z<blocks;z++){
            unsigned bit=z-first,page=bit/8192;
            bit%=8192;large[(page?12:10)*1024+bit/8]|=(uint8_t)(1u<<(bit%8));
        }
        IfsFsHostRuntimeV2 h={.abi_version=2,.structure_bytes=sizeof h,
          .capabilities=IFS_FS_HOST_READ_ONLY,.volume_bytes=sizeof large,
          .logical_sector_bytes=512,.physical_sector_bytes=512,.maximum_transfer_bytes=4096,
          .read_at=large_rd,.allocate=alloc,.release=drop};
        uint32_t detected=0;assert(!core->probe(&h,&detected)&&detected==14);
        void *v=NULL;IfsFsVolumeInfoV2 i={.structure_bytes=sizeof i};
        assert(!core->mount(&h,&v,&i)&&i.free_bytes==(uint64_t)(blocks-root-1)*1024);
        uint64_t errors=99;assert(!vol->check(v,0,&errors)&&!errors);
        uint64_t at=0,freebytes=0;IfsFsAllocationRangeV2 ranges[8];uint32_t n;
        while(at<h.volume_bytes){
            assert(!allocation->map(v,at,ranges,8,&n)&&n);
            for(unsigned j=0;j<n;j++){
                assert(ranges[j].state!=IFS_FS_SPACE_UNKNOWN&&ranges[j].physical_offset==at);
                at+=ranges[j].length;
                if(ranges[j].state==IFS_FS_SPACE_FREE)freebytes+=ranges[j].length;
            }
        }
        assert(freebytes==i.free_bytes&&!core->unmount(v)&&!allocs);
        if(hosted){
            h.capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE;h.write_at=large_wr;h.flush=flush;
            assert(!core->mount(&h,&v,&i));
            const uint64_t initial=i.free_bytes;
            assert(!core->create(v,"/native-multi-map-file",IFS_FS_ENTRY_FILE));
            assert(!core->write(v,"/native-multi-map-file",0,"MAP",3));
            assert(!core->unmount(v)&&!allocs);
            assert(!core->mount(&h,&v,&i)&&i.free_bytes==initial-1024);
            char data[3];assert(!core->read(v,"/native-multi-map-file",0,data,3)&&!memcmp(data,"MAP",3));
            assert(!core->remove(v,"/native-multi-map-file"));
            assert(!vol->query(v,&i)&&i.free_bytes==initial);
            assert(!core->unmount(v)&&!allocs);
            h.capabilities=IFS_FS_HOST_READ_ONLY;h.write_at=NULL;h.flush=NULL;
        }
        p32(large+11*1024+4,10);
        assert(core->probe(&h,&detected)==IFS_FS_CORRUPT&&!detected&&!allocs);
        p32(large+11*1024+4,12);
        large[12*1024+1023]=128;
        assert(core->probe(&h,&detected)==IFS_FS_CORRUPT&&!detected&&!allocs);
        large[12*1024+1023]=0;
        assert(!core->probe(&h,&detected)&&detected==14&&!allocs);
        if(hosted){
            h.capabilities=IFS_FS_HOST_EXCLUSIVE|IFS_FS_HOST_DURABLE;h.write_at=large_wr;h.flush=flush;
            /* Formatting also emits all bitmap pages, with the final
             * partial page zero beyond the last data zone. */
            assert(!vol->format(&h,29,"MULTI",0));
            assert(!core->probe(&h,&detected)&&detected==14);
            assert(!core->mount(&h,&v,&i)&&!vol->check(v,0,&errors)&&!errors);
            unsigned start=large[512]|large[513]<<8;
            unsigned maps=(blocks-start+8191)/8192;
            assert(maps==2);
            assert(!core->create(v,"/native",IFS_FS_ENTRY_FILE));
            fail_write_after=1;
            assert(core->write(v,"/native",0,"X",1)==IFS_FS_IO_ERROR);
            fail_write_after=-1;
            assert(!core->unmount(v)&&!allocs);
            assert(!core->mount(&h,&v,&i));
            uint64_t repaired=0;assert(!vol->repair(v,0,&repaired)&&repaired==1);
            assert(!vol->check(v,0,&errors)&&!errors);
            assert(!core->unmount(v)&&!allocs);
        }
    }
    puts("SysV R2/R4, endian, geometry, free-chain, sparse and indirect reads and native mutations PASS");dlclose(lib);return 0;
}
