/* SPDX-License-Identifier: GPL-3.0-or-later
 * Independent System V Release 2 / Release 4 filesystem reader.
 * On-disk references: Linux v6.12 include/linux/sysv_fs.h, and the
 * retained fs/sysv superblock, inode, free-list and indirect-tree layouts.
 * No Linux VFS calls or external filesystem code; Common V2 host only.
 * Initial profile accepts clean, conventional 14-byte-name volumes at
 * partition offset zero. No guessing for signatureless V7 or SCO EAFS.
 */
#include <infiltratr/filesystem_module_v2.h>
#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
enum { MAX_BLOCK=2048,INODE=64,DIRENT=16,SHORT_NAME=14,SCO_NAME=255,MAX_NAME=512,SLOTS=8,
       MAX_DIR_ENTRIES=262144,MAX_ZONES=0xffffff,FREE_CACHE=100 };
#define MAGIC UINT32_C(0xfd187e20)
#define SCO_EXT_MAGIC UINT32_C(0xfd187e21)
#define XENIX_MAGIC UINT32_C(0x002b5544)
#define SYSV_ACTIVE UINT32_C(0x5e72d81a)
#define SYSV_BAD UINT32_C(0xcb096f43)
#define SYSV_BAD_BLOCK UINT32_C(0xbadbc14b)
#define SYSV_OK UINT32_C(0x7c269d38)
enum {SYSV_R2,SYSV_R4,SYSV_XENIX,SYSV_COHERENT,SYSV_V7,SYSV_PDP_S5,SYSV_XENIX_TANDY,SYSV_XENIX_V7};
typedef struct {unsigned fsize,nfree,free,ninode,inodes,time,tfree,tinode,label,cache,chunk,dirty,bytes;} Layout;
/* Native offsets derived from the packed historical superblock layouts.
 * R4 aligns the 32-bit fields to four bytes; the other formats use two.
 * V7 counters are advisory, unlike the System V on-disk free totals. */
static const Layout layouts[]={
 {2,6,8,208,210,414,426,430,432,50,2,500,512},
 {4,8,12,212,216,420,432,436,440,50,4,500,512},
 {2,6,8,408,410,614,618,622,632,100,2,644,1024},
 {2,6,8,264,266,470,474,478,484,64,2,468,512},
 {2,6,8,208,210,414,418,422,428,50,2,412,512},
 /* Pre-signature PDP System V: s_dinfo[4] precedes free totals. */
 {2,6,8,208,210,414,426,430,432,50,2,412,512},
 /* Tandy 68000 Xenix 3.x: 512-byte blocks, 50 cached zones,
  * free totals before device info, clean byte after the pack name.
  * Historical filsys layout: retro-fuse Xenix Filesystem Comparison. */
 {2,6,8,208,210,414,418,422,432,50,2,444,512},
 /* Early TRS/Altos Xenix: V7 superblock fields followed by s_clean.
  * Explicit selection is required because V7 has no signature. */
 {2,6,8,208,210,414,418,422,428,50,2,440,512}
};
typedef struct {uint64_t bytes;uint32_t ptr[13];uint32_t type;} Tree;
typedef struct {Tree tree;uint32_t id,mode,uid,gid,type;} Node;
typedef struct {
    IfsFsHostRuntimeV2 host;
    uint32_t block,blocks,inodes,first,free_blocks,variant;
    unsigned be,r4,flavor,extended,isc_long,bitmap_unknown,bitmap_readonly;
    uint32_t bitmap_block,bitmap_count,bitmap_list_count,bitmap_cluster;
    uint32_t bitmap_lists[50],*bitmap_zones;
    uint8_t *bitmap_reserved_map;
    uint64_t super_at,prefix;
    uint8_t *free_map,*owned;
    unsigned stale,recovery;
    uint64_t revision;
    void *plan;
    char label[7];
    uintptr_t token;
} Volume;
typedef struct {Node node;uint32_t length;char name[MAX_NAME+1];} Entry;
static Volume slots[SLOTS];
static uintptr_t generation;
static atomic_flag gate=ATOMIC_FLAG_INIT;
static int enter(void){return !atomic_flag_test_and_set_explicit(&gate,memory_order_acquire);}
static int leave(int rc){atomic_flag_clear_explicit(&gate,memory_order_release);return rc;}
static void copy(void *d,const void *s,size_t n){uint8_t *o=d;const uint8_t *p=s;while(n--)*o++=*p++;}
static void zero(void *d,size_t n){uint8_t *p=d;while(n--)*p++=0;}
static int same(const void *a,const void *b,size_t n)
{const uint8_t *p=a,*q=b;while(n--)if(*p++!=*q++)return 0;return 1;}
static int same_string(const char *a,const char *b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
static uint32_t u16(const uint8_t *p,unsigned be){return be==1?((uint32_t)p[0]<<8|p[1]):((uint32_t)p[1]<<8|p[0]);}
static uint32_t u32(const uint8_t *p,unsigned be){return be?u16(p,be)<<16|u16(p+2,be):u16(p+2,be)<<16|u16(p,be);}
static uint32_t u24(const uint8_t *p,unsigned be)
{return be==2?((uint32_t)p[0]<<16|((uint32_t)p[2]<<8)|p[1]):be==1?((uint32_t)p[0]<<16|((uint32_t)p[1]<<8)|p[2]):((uint32_t)p[2]<<16|((uint32_t)p[1]<<8)|p[0]);}
static int rd(const Volume *v,uint64_t off,void *p,uint32_t n)
{return ifs_fs_host_read_bytes_v2(&v->host,v->prefix+off,p,n);}
static int cancel(const Volume *v){return v->host.cancelled&&v->host.cancelled(v->host.context);}
static int free_zone(const Volume *v,uint32_t b)
{return v->free_map&&(v->free_map[b/8]&(1u<<(b%8)));}
static int bitmap_reserved(const Volume *v,uint32_t b)
{
    return v->bitmap_reserved_map&&b<v->blocks&&
        (v->bitmap_reserved_map[b/8]&(1u<<(b%8)));
}
static int usable(const Volume *v,uint32_t b)
{return b>=v->first&&b<v->blocks&&!bitmap_reserved(v,b)&&!free_zone(v,b);}
static void bitmap_dispose(Volume *v)
{
    if(v->bitmap_zones)v->host.release(v->host.context,v->bitmap_zones);
    if(v->bitmap_reserved_map)v->host.release(v->host.context,v->bitmap_reserved_map);
    v->bitmap_zones=NULL;v->bitmap_reserved_map=NULL;
    v->bitmap_block=v->bitmap_count=v->bitmap_list_count=0;
}
static void dispose(Volume *v)
{if(v->free_map)v->host.release(v->host.context,v->free_map);if(v->owned)v->host.release(v->host.context,v->owned);bitmap_dispose(v);zero(v,sizeof(*v));}
static unsigned name_limit(const Volume *v){return v->isc_long?MAX_NAME:v->extended?SCO_NAME:SHORT_NAME;}
/* ISC S5L driver s5l_direnter and s5l_lookup use the same 16-byte
 * record geometry as classic S5, with 0xfffe on each nonterminal
 * 14-byte fragment. SCO uses the distinct 0xffff continuation. */
static unsigned continuation(const Volume *v){return v->isc_long?65534u:v->extended?65535u:0u;}
static unsigned inode_limit(const Volume *v){return v->isc_long?65533u:v->extended?65534u:65535u;}
static int signed_super(const uint8_t *sb,unsigned be)
{uint32_t m=u32(sb+504,be);return m==MAGIC||m==SCO_EXT_MAGIC;}
static int tandy_super(const uint8_t *sb)
{return u32(sb+496,1)==XENIX_MAGIC&&u32(sb+500,1)==1;}
#ifndef IFS_BOOT_FIRMWARE
static int xenix_clean_byte(unsigned flavor)
{return flavor==SYSV_XENIX||flavor==SYSV_XENIX_TANDY||flavor==SYSV_XENIX_V7;}
#endif
static int tree_valid(const Volume *v,const Tree *t)
{
    uint64_t fan=v->block/4,cap=10+fan+fan*fan+fan*fan*fan;
    return (t->bytes+v->block-1)/v->block<=cap;
}
/* Direct, single, double and triple indirect mappings. Zero pointers
 * represent genuine sparse regular-file holes, never missing directory
 * or symlink metadata. Every nonzero pointer is checked against the
 * actual free-list map, and repeated indirect blocks are rejected. */
static int physical_run(const Volume *v,const Tree *t,uint64_t logical,uint32_t *out,uint64_t *span_out)
{
    if(!tree_valid(v,t)||logical>=(t->bytes+v->block-1)/v->block)return IFS_FS_CORRUPT;
    *span_out=1;
    uint32_t fan=v->block/4,b=0,seen[3];unsigned depth=0;
    uint64_t divisor=1;
    if(logical<10)b=t->ptr[logical];
    else{
        logical-=10;uint64_t span=fan;
        for(depth=1;depth<=3;++depth){
            if(logical<span)break;
            logical-=span;span*=fan;
        }
        if(depth>3)return IFS_FS_CORRUPT;
        b=t->ptr[9+depth];divisor=span;
    }
    uint8_t data[MAX_BLOCK];
    for(unsigned i=0;;++i){
        if(!b){if(t->type!=IFS_FS_ENTRY_FILE)return IFS_FS_CORRUPT;*out=0;*span_out=divisor-logical%divisor;return IFS_FS_OK;}
        if(!usable(v,b))return IFS_FS_CORRUPT;
        for(unsigned j=0;j<i;++j)if(seen[j]==b)return IFS_FS_CORRUPT;
        if(i==depth){*out=b;return IFS_FS_OK;}
        seen[i]=b;if(cancel(v))return IFS_FS_BUSY;
        int rc=rd(v,(uint64_t)b*v->block,data,v->block);if(rc)return rc;
        divisor/=fan;uint64_t idx=logical/divisor;logical%=divisor;
        if(idx>=fan)return IFS_FS_CORRUPT;
        b=u32(data+4*idx,v->be);
    }
}
static int physical(const Volume *v,const Tree *t,uint64_t logical,uint32_t *out)
{uint64_t span;return physical_run(v,t,logical,out,&span);}
/* Operation-local block cursor: no cross-operation cache or stale mount
 * state. Repeated directory and inode records share a single native block
 * read. The logical address is checked before resolving its physical block. */
typedef struct {uint64_t key;unsigned valid;uint8_t bytes[MAX_BLOCK];} ReadCursor;
static int cursor_read(const Volume *v,ReadCursor *c,uint64_t at,const Tree *tree,void *out,uint32_t n)
{
    uint64_t key=at/v->block;unsigned skip=(unsigned)(at%v->block);
    if(n>v->block-skip)return IFS_FS_INVALID;
    if(!c->valid||c->key!=key){
        uint32_t b;int rc=IFS_FS_OK;
        if(tree){rc=physical(v,tree,key,&b);if(rc)return rc;if(!b)return IFS_FS_CORRUPT;}
        else {if(key>=v->blocks)return IFS_FS_CORRUPT;b=(uint32_t)key;}
        rc=rd(v,(uint64_t)b*v->block,c->bytes,v->block);if(rc){c->valid=0;return rc;}
        c->key=key;c->valid=1;
    }
    copy(out,c->bytes+skip,n);return IFS_FS_OK;
}
static int tree_read(const Volume *v,const Tree *t,uint64_t at,void *out,uint32_t n)
{
    if((!out&&n)||at>t->bytes||n>t->bytes-at)return IFS_FS_INVALID;
    uint8_t *p=out;
    while(n){
        if(cancel(v))return IFS_FS_BUSY;
        uint32_t b,skip=(uint32_t)(at%v->block),chunk=v->block-skip;
        if(chunk>n)chunk=n;
        int rc=physical(v,t,at/v->block,&b);if(rc)return rc;
        if(b){rc=rd(v,(uint64_t)b*v->block+skip,p,chunk);if(rc)return rc;}
        else zero(p,chunk);
        p+=chunk;at+=chunk;n-=chunk;
    }
    return IFS_FS_OK;
}
/* SCO ES51K directory extension uses an inode marker 0xffff for
 * each nonterminal 14-byte name chunk; the terminal slot supplies the
 * actual inode. See the 1997 sco_fs announcement and SCO fsdb(ADM).
 * A free entry never terminates a pending name. */
static int dir_record(const Volume *v,const Tree *tree,ReadCursor *cursor,uint64_t *pos,
                      uint32_t *id,char name[MAX_NAME+1],uint32_t *len)
{
    *len=0;*id=0;
    while(*pos<tree->bytes){
        uint8_t raw[DIRENT];int rc=cursor_read(v,cursor,*pos,tree,raw,DIRENT);if(rc)return rc;
        *pos+=DIRENT;uint32_t child=u16(raw,v->be);
        if(!child){if(*len)return IFS_FS_CORRUPT;name[0]=0;return IFS_FS_OK;}
        unsigned n=0;while(n<SHORT_NAME&&raw[n+2])n++;
        if(!n||n>name_limit(v)-*len)return IFS_FS_CORRUPT;
        for(unsigned j=0;j<n;j++)if(raw[2+j]=='/')return IFS_FS_CORRUPT;
        copy(name+*len,raw+2,n);*len+=n;
        if(child==continuation(v)){
            if(n!=SHORT_NAME||*len==name_limit(v))return IFS_FS_CORRUPT;
            continue;
        }
        if(child<2||child>v->inodes||child>inode_limit(v))return IFS_FS_CORRUPT;
        name[*len]=0;*id=child;return IFS_FS_OK;
    }
    return *len?IFS_FS_CORRUPT:IFS_FS_END;
}
static int inode(const Volume *v,uint32_t id,Node *out)
{
    if(!id||id>v->inodes)return IFS_FS_CORRUPT;
    uint8_t raw[INODE];int rc=rd(v,(uint64_t)2*v->block+(uint64_t)(id-1)*INODE,raw,INODE);if(rc)return rc;
    Node n={.id=id,.mode=u16(raw,v->be),.uid=u16(raw+4,v->be),.gid=u16(raw+6,v->be)};
    if(!u16(raw+2,v->be))return IFS_FS_CORRUPT;
    n.tree.bytes=u32(raw+8,v->be);
    for(unsigned i=0;i<13;++i)n.tree.ptr[i]=u24(raw+12+3*i,v->be);
    switch(n.mode&0170000u){
    case 0040000u:n.type=IFS_FS_ENTRY_DIRECTORY;break;
    case 0100000u:n.type=IFS_FS_ENTRY_FILE;break;
    case 0120000u:n.type=IFS_FS_ENTRY_LINK;break;
    case 0020000u:n.type=IFS_FS_ENTRY_CHAR_DEVICE;break;
    case 0060000u:n.type=IFS_FS_ENTRY_BLOCK_DEVICE;break;
    case 0010000u:n.type=IFS_FS_ENTRY_FIFO;break;
    case 0140000u:n.type=IFS_FS_ENTRY_SOCKET;break;
    default:return IFS_FS_UNSUPPORTED;
    }
    n.tree.type=n.type;
    if(n.type>=IFS_FS_ENTRY_CHAR_DEVICE){n.tree.bytes=0;zero(n.tree.ptr,sizeof(n.tree.ptr));}
    if(!tree_valid(v,&n.tree)||(n.type==IFS_FS_ENTRY_DIRECTORY&&n.tree.bytes%DIRENT))return IFS_FS_CORRUPT;
    *out=n;return IFS_FS_OK;
}
static int root_check(const Volume *v)
{
    Node root;int rc=inode(v,2,&root);if(rc)return rc;
    if(root.type!=IFS_FS_ENTRY_DIRECTORY||root.tree.bytes<2*DIRENT)return IFS_FS_CORRUPT;
    uint8_t data[2*DIRENT];rc=tree_read(v,&root.tree,0,data,sizeof(data));if(rc)return rc;
    if(u16(data,v->be)!=2||u16(data+DIRENT,v->be)!=2||
       !same(data+2,".\0",2)||!same(data+DIRENT+2,"..\0",3))return IFS_FS_CORRUPT;
    return IFS_FS_OK;
}
/* The superblock free cache is a stack. The last entry popped is the
 * next cache block, itself free. Validate the complete chain and exact
 * advertised count, refusing cycles, duplicate blocks and invalid zones. */
/* SCO OpenServer native 1KiB, single-map AFS/EAFS profile. The pinned
 * independent EAFS boot image contains a list block pointing to the
 * bitmap, which is indexed relative to s_firstblk (the first data zone).
 * A one bit means free. Its 515 set bits match the independently walked
 * inode graph with zero overlaps or missing zones. Admit only this
 * fully classified geometry; never infer multi-map or journal formats.
 * A nonzero logging inode/transaction/version tail forces read-only. */
/* Allocate only bounded metadata arrays; membership in the reserved
 * zone map is constant-time even for a full 24-bit-address volume. */
static int bitmap_setup(Volume *v,uint32_t count,uint32_t lists)
{
    if(!count||!lists||lists>50)return IFS_FS_UNSUPPORTED;
    v->bitmap_zones=v->host.allocate(v->host.context,(size_t)count*sizeof(uint32_t));
    v->bitmap_reserved_map=v->host.allocate(v->host.context,(v->blocks+7u)/8);
    if(!v->bitmap_zones||!v->bitmap_reserved_map){bitmap_dispose(v);return IFS_FS_NO_MEMORY;}
    zero(v->bitmap_reserved_map,(v->blocks+7u)/8);
    v->bitmap_count=count;v->bitmap_list_count=lists;
    return IFS_FS_OK;
}
static int bitmap_reserve(Volume *v,uint32_t z)
{
    if(z<v->first||z>=v->blocks||bitmap_reserved(v,z))return IFS_FS_CORRUPT;
    v->bitmap_reserved_map[z/8]|=(uint8_t)(1u<<(z%8));return IFS_FS_OK;
}
static int sco_bitmap_geometry(Volume *v,const uint8_t *sb)
{
    uint32_t cluster=u32(sb+452,0);
    if(v->be||v->block!=1024||!cluster||cluster>16||
       (cluster&(cluster-1))||u32(sb+456,0)!=1)return IFS_FS_UNSUPPORTED;
    uint32_t span=v->block*8u,per=v->block/4u;
    uint32_t count=(v->blocks-v->first+span-1u)/span,lists=(count+per-1u)/per;
    if(!lists||lists>50||u32(sb+468,0)!=lists)return IFS_FS_UNSUPPORTED;
    uint32_t map=u32(sb+464,0);
    if(u32(sb+460,0)!=v->first||map<v->first||map>=v->blocks)return IFS_FS_CORRUPT;
    for(unsigned i=12+lists*4u;i<212;i+=4)if(u32(sb+i,0))return IFS_FS_UNSUPPORTED;
    int rc=bitmap_setup(v,count,lists);if(rc)return rc;
    /* The observed single-list structure stores pointers in s_free and
     * the list block itself stores the bitmap-page addresses. Extend
     * that indexing by the exact required list count. No alternative
     * interpretation is accepted: every pointer is unique and every
     * data zone must reconcile against the independent inode census.
     * Multi-list layout remains foreign-media qualification pending. */
    for(uint32_t i=0;i<lists;i++){
        uint32_t z=u32(sb+12+4*i,0);rc=bitmap_reserve(v,z);
        if(rc)goto fail;
        v->bitmap_lists[i]=z;
    }
    uint8_t raw[MAX_BLOCK];uint32_t page=0;
    for(uint32_t i=0;i<lists;i++){
        if(cancel(v)){rc=IFS_FS_BUSY;goto fail;}
        rc=rd(v,(uint64_t)v->bitmap_lists[i]*v->block,raw,v->block);
        if(rc)goto fail;
        for(uint32_t j=0;j<per;j++){
            uint32_t z=u32(raw+4*j,0);
            if(page==count){if(z){rc=IFS_FS_UNSUPPORTED;goto fail;}continue;}
            rc=bitmap_reserve(v,z);if(rc)goto fail;
            v->bitmap_zones[page++]=z;
        }
    }
    if(page!=count||v->bitmap_zones[0]!=map){rc=IFS_FS_CORRUPT;goto fail;}
    v->bitmap_block=map;v->bitmap_cluster=cluster;v->bitmap_unknown=0;
    for(unsigned i=472;i<500;i+=4)if(u32(sb+i,0))v->bitmap_readonly=1;
    return IFS_FS_OK;
fail:
    bitmap_dispose(v);return rc;
}
static int sco_bitmap_load(Volume *v)
{
    uint8_t raw[MAX_BLOCK];uint32_t total=0,span=v->block*8u;
    for(uint32_t page=0;page<v->bitmap_count;page++){
        if(cancel(v))return IFS_FS_BUSY;
        int rc=rd(v,(uint64_t)v->bitmap_zones[page]*v->block,raw,v->block);
        if(rc)return rc;
        for(uint32_t bit=0;bit<span;bit++)if(raw[bit/8]&(1u<<(bit%8))){
            uint32_t relative=page*span+bit;
            if(relative>=v->blocks-v->first)return IFS_FS_CORRUPT;
            uint32_t z=v->first+relative;
            if(bitmap_reserved(v,z))return IFS_FS_CORRUPT;
            v->free_map[z/8]|=(uint8_t)(1u<<(z%8));total++;
        }
    }
    return total==v->free_blocks?IFS_FS_OK:IFS_FS_CORRUPT;
}
static int load_free(Volume *v,const uint8_t *sb)
{
    size_t bytes=(v->blocks+7u)/8;
    v->free_map=v->host.allocate(v->host.context,bytes);
    if(!v->free_map)return IFS_FS_NO_MEMORY;
    zero(v->free_map,bytes);
    if(v->bitmap_block)return sco_bitmap_load(v);
    const Layout *l=&layouts[v->flavor];
    unsigned off=l->free,count=u16(sb+l->nfree,v->be);
    const uint8_t *p=sb+off;uint8_t raw[MAX_BLOCK];uint32_t total=0;
    for(;;){
        if(cancel(v))return IFS_FS_BUSY;
        if(count>l->cache)return IFS_FS_CORRUPT;
        uint32_t next=0;
        while(count){
            uint32_t b=u32(p+4*(--count),v->be);
            if(!b){if(count)return IFS_FS_CORRUPT;next=0;break;}
            if(!usable(v,b)||total>=v->blocks-v->first||
               (v->flavor!=SYSV_V7&&total>=v->free_blocks))return IFS_FS_CORRUPT;
            v->free_map[b/8]|=(uint8_t)(1u<<(b%8));++total;next=b;
        }
        if(!next)break;
        int rc=rd(v,(uint64_t)next*v->block,raw,v->block);if(rc)return rc;
        count=u16(raw,v->be);p=raw+l->chunk;
    }
    if(v->flavor==SYSV_V7){v->free_blocks=total;return IFS_FS_OK;}
    return total==v->free_blocks?IFS_FS_OK:IFS_FS_CORRUPT;
}
/* Walk each nonzero direct and indirect pointer exactly once, even for
 * huge sparse files. The ownership bitmap detects cross-inode aliases
 * as well as cycles and claims on allocator-owned blocks. */
static int claim(Volume *v,uint32_t b,unsigned depth,uint64_t valid)
{
    if(!b)return IFS_FS_OK;
    if(!valid||!usable(v,b)||(v->owned[b/8]&(1u<<(b%8))))return IFS_FS_CORRUPT;
    v->owned[b/8]|=(uint8_t)(1u<<(b%8));
    if(!depth)return IFS_FS_OK;
    if(cancel(v))return IFS_FS_BUSY;
    uint8_t data[MAX_BLOCK];int rc=rd(v,(uint64_t)b*v->block,data,v->block);if(rc)return rc;
    uint32_t fan=v->block/4;uint64_t span=1;
    for(unsigned j=1;j<depth;j++)span*=fan;
    for(unsigned i=0;i<fan;i++){
        uint32_t child=u32(data+4*i,v->be);
        uint64_t off=(uint64_t)i*span,n=valid>off?valid-off:0;
        if(n>span)n=span;
        rc=claim(v,child,depth-1,n);if(rc)return rc;
    }
    return IFS_FS_OK;
}
static int scan_ownership(Volume *v,unsigned strict)
{
    size_t bytes=(v->blocks+7u)/8;
    if(!v->owned){v->owned=v->host.allocate(v->host.context,bytes);if(!v->owned)return IFS_FS_NO_MEMORY;}
    zero(v->owned,bytes);
    ReadCursor cursor={0};
    for(uint32_t id=1;id<=v->inodes;id++){
        if(cancel(v))return IFS_FS_BUSY;
        uint8_t raw[INODE];int rc=cursor_read(v,&cursor,(uint64_t)2*v->block+(uint64_t)(id-1)*INODE,NULL,raw,INODE);if(rc)return rc;
        uint32_t mode=u16(raw,v->be),links=u16(raw+2,v->be);
        if(!mode&&!links)continue;
        /* The original V7 mkfs creates inode 1 as IFREG with zero
         * links: it is the reserved bad-block inode, not an orphan. */
        if(!mode||(!links&&!(id==1&&(mode&0170000u)==0100000u)))return IFS_FS_CORRUPT;
        unsigned type=mode&0170000u;
        /* Device nodes store an encoded device number, not block
         * addresses. FIFO/socket inodes do not own file data. */
        if(type==0020000u||type==0060000u||type==0010000u||type==0140000u)continue;
        if(type!=0100000u&&type!=0040000u&&type!=0120000u)return IFS_FS_UNSUPPORTED;
        uint64_t remaining=((uint64_t)u32(raw+8,v->be)+v->block-1)/v->block;
        uint64_t fan=v->block/4,span=1;
        for(unsigned i=0;i<13;i++){
            unsigned depth=i<10?0:i-9;
            if(depth)span*=fan;
            uint64_t count=remaining<span?remaining:span;
            uint32_t ptr=u24(raw+12+3*i,v->be);
            rc=claim(v,ptr,depth,count);if(rc)return rc;
            remaining-=count;
        }
        if(remaining)return IFS_FS_CORRUPT;
    }
    if(strict)for(uint32_t b=v->first;b<v->blocks;b++)
        if(!bitmap_reserved(v,b)&&!free_zone(v,b)&&!(v->owned[b/8]&(1u<<(b%8))))return IFS_FS_CORRUPT;
    return IFS_FS_OK;
}
/* Independently count every native directory reference, including dot
 * and dotdot. A writable volume must not contain an orphan, inconsistent
 * link count, multiple directory parents, or a directory parent cycle.
 * This is distinct from block ownership, which cannot detect namespace
 * corruption even when every data block is allocated exactly once. */
typedef struct {uint32_t refs,parent,dotdot;uint16_t mode,links;} Namespace;
typedef struct {uint64_t offset;uint32_t hash;} NameSlot;
static uint32_t name_hash(const char *name,uint32_t n)
{
    uint32_t h=2166136261u;
    for(uint32_t i=0;i<n;i++){h^=(uint8_t)name[i];h*=16777619u;}
    return h;
}
static int unique_name(Volume *v,const Tree *tree,NameSlot *table,size_t cap,
                       uint64_t offset,const char *name,uint32_t n)
{
    uint32_t hash=name_hash(name,n);
    size_t i=hash&(cap-1);
    while(table[i].offset){
        if(table[i].hash==hash){
            uint64_t pos=table[i].offset-1;
            char old[MAX_NAME+1];uint32_t id,len;
            ReadCursor collision={0};int rc=dir_record(v,tree,&collision,&pos,&id,old,&len);if(rc)return rc;
            if(id&&len==n&&same(old,name,n))return IFS_FS_CORRUPT;
        }
        i=(i+1)&(cap-1);
    }
    table[i]=(NameSlot){offset+1,hash};
    return IFS_FS_OK;
}
static int namespace_graph(Volume *v,int repair_counts,uint16_t *counts,uint8_t *orphans,uint32_t *parent_fix)
{
    size_t bytes=((size_t)v->inodes+1)*sizeof(Namespace);
    Namespace *ns=v->host.allocate(v->host.context,bytes);
    if(!ns)return IFS_FS_NO_MEMORY;
    zero(ns,bytes);int rc=IFS_FS_OK;NameSlot *names=NULL;
    ReadCursor inode_cursor={0};
    for(uint32_t id=2;id<=v->inodes;id++){
        uint8_t raw[INODE];rc=cursor_read(v,&inode_cursor,(uint64_t)2*v->block+(uint64_t)(id-1)*INODE,NULL,raw,INODE);if(rc)goto done;
        ns[id].mode=(uint16_t)u16(raw,v->be);ns[id].links=(uint16_t)u16(raw+2,v->be);
    }
    for(uint32_t id=2;id<=v->inodes;id++){
        if((ns[id].mode&0170000u)!=0040000u)continue;
        Node dir;rc=inode(v,id,&dir);if(rc)goto done;
        unsigned dots=0,parents=0;
        if(dir.tree.bytes/DIRENT>MAX_DIR_ENTRIES){rc=IFS_FS_UNSUPPORTED;goto done;}
        size_t cap=4;while(cap<2*(dir.tree.bytes/DIRENT))cap*=2;
        names=v->host.allocate(v->host.context,cap*sizeof(*names));
        if(!names){rc=IFS_FS_NO_MEMORY;goto done;}
        zero(names,cap*sizeof(*names));ReadCursor cursor={0};
        for(uint64_t at=0;at<dir.tree.bytes;){
            uint64_t offset=at;
            if(cancel(v)){rc=IFS_FS_BUSY;goto done;}
            char name[MAX_NAME+1];uint32_t child,n;
            rc=dir_record(v,&dir.tree,&cursor,&at,&child,name,&n);if(rc)goto done;
            if(!child)continue;
            rc=unique_name(v,&dir.tree,names,cap,offset,name,n);if(rc)goto done;
            if(!ns[child].mode||!ns[child].links||
               ns[child].refs==UINT32_MAX){rc=IFS_FS_CORRUPT;goto done;}
            ns[child].refs++;
            if(n==1&&name[0]=='.'){
                if(++dots!=1||child!=id){rc=IFS_FS_CORRUPT;goto done;}
            } else if(n==2&&same(name,"..",2)){
                if(++parents!=1||(ns[child].mode&0170000u)!=0040000u){rc=IFS_FS_CORRUPT;goto done;}
                ns[id].dotdot=child;
            } else if((ns[child].mode&0170000u)==0040000u){
                if(child==2||ns[child].parent){rc=IFS_FS_CORRUPT;goto done;}
                ns[child].parent=id;
            }
        }
        v->host.release(v->host.context,names);names=NULL;
        if(dots!=1||parents!=1){rc=IFS_FS_CORRUPT;goto done;}
    }
    if(ns[2].dotdot!=2||ns[2].parent){rc=IFS_FS_CORRUPT;goto done;}
    /* The unique ordinary directory entry proves a parent independently
     * of dotdot. Reattach disconnected acyclic subtrees under root and
     * adjust the reference census before publishing any changes.
     * Multiple parents, duplicate names and cycles remain hard errors. */
    for(uint32_t id=3;id<=v->inodes;id++){
        if((ns[id].mode&0170000u)!=0040000u)continue;
        if(!ns[id].parent){
            if(!repair_counts){rc=IFS_FS_CORRUPT;goto done;}
            ns[id].parent=2;
            if(orphans)orphans[id]=2;
            ns[id].refs++;
        }
        if(ns[id].parent!=ns[id].dotdot){
            if(!repair_counts||!ns[id].dotdot||!ns[ns[id].dotdot].refs){
                rc=IFS_FS_CORRUPT;goto done;
            }
            ns[ns[id].dotdot].refs--;
            ns[ns[id].parent].refs++;
            if(parent_fix)parent_fix[id]=ns[id].parent;
        }
    }
    for(uint32_t id=2;id<=v->inodes;id++){
        if(ns[id].refs!=ns[id].links){
            if(!repair_counts||ns[id].refs>65535u||!ns[id].links){rc=IFS_FS_CORRUPT;goto done;}
            if(!ns[id].refs){
                if(id<=2||(ns[id].mode&0170000u)!=0100000u){rc=IFS_FS_CORRUPT;goto done;}
                if(orphans)orphans[id]=1;
                if(counts)counts[id]=1;
                continue;
            }
        }
        if(counts)counts[id]=(uint16_t)ns[id].refs;
        if(id==2||(ns[id].mode&0170000u)!=0040000u)continue;
        uint32_t parent=id;
        for(uint32_t depth=0;parent!=2;depth++){
            if(depth>=v->inodes||parent<2||parent>v->inodes||!ns[parent].parent){
                rc=IFS_FS_CORRUPT;goto done;
            }
            parent=ns[parent].parent;
        }
    }
done:
    if(names)v->host.release(v->host.context,names);
    v->host.release(v->host.context,ns);return rc;
}
static int check_namespace(Volume *v){return namespace_graph(v,0,NULL,NULL,NULL);}
/* SCO supports intent logging on classic S51K as well as AFS/EAFS.
 * Its log inode is recorded in the superblock and may appear in the
 * raw root directory even when hidden by the original OS. Recognize
 * the observed inode references without assigning unproven semantics
 * to the transaction records. Never run classic allocator recovery
 * over a recognized log-bearing filesystem. */
static int sco_classic_log_guard(Volume *v,const uint8_t *sb)
{
    if(!v->r4||v->be||v->block!=1024||v->bitmap_unknown)return IFS_FS_OK;
    uint32_t ilog=u32(sb+476,0),slog=u32(sb+484,0);
    if(v->extended){
        for(unsigned i=472;i<500;i+=4)if(u32(sb+i,0)){v->bitmap_readonly=1;break;}
        return IFS_FS_OK;
    }
    if((ilog<3||ilog>v->inodes)&&(slog<3||slog>v->inodes))return IFS_FS_OK;
    Node root;int rc=inode(v,2,&root);if(rc)return rc;
    if(root.type!=IFS_FS_ENTRY_DIRECTORY)return IFS_FS_CORRUPT;
    if(root.tree.bytes/DIRENT>MAX_DIR_ENTRIES)return IFS_FS_UNSUPPORTED;
    ReadCursor cursor={0};
    for(uint64_t at=0;at<root.tree.bytes;){
        char name[MAX_NAME+1];uint32_t id,len;
        rc=dir_record(v,&root.tree,&cursor,&at,&id,name,&len);if(rc)return rc;
        if(id>=3&&len==9&&((id==ilog&&same(name,".ilog0000",9))||
                           (id==slog&&same(name,".slog0000",9)))){
            v->bitmap_readonly=1;return IFS_FS_OK;
        }
    }
    return IFS_FS_OK;
}
static int load_layout(Volume *v,const uint8_t *sb,int strict,int allow_allocator_repair)
{
    const Layout *l=&layouts[v->flavor];
    v->first=u16(sb,v->be);v->blocks=u32(sb+l->fsize,v->be);
    v->free_blocks=u32(sb+l->tfree,v->be);
    if(v->blocks>MAX_ZONES||v->first<=2||v->first>=v->blocks||
       v->prefix>v->host.volume_bytes||v->blocks>(v->host.volume_bytes-v->prefix)/v->block)
        return IFS_FS_CORRUPT;
    uint64_t inodes=(uint64_t)(v->first-2)*v->block/INODE;
    if(inodes>inode_limit(v)||inodes<2)return IFS_FS_CORRUPT;
    v->inodes=(uint32_t)inodes;copy(v->label,sb+l->label,6);
    int rc=sco_classic_log_guard(v,sb);if(rc)return rc;
    if(v->bitmap_readonly&&v->recovery)return IFS_FS_UNSUPPORTED;
    if(v->bitmap_unknown){
        rc=sco_bitmap_geometry(v,sb);
        if(rc!=IFS_FS_OK&&rc!=IFS_FS_UNSUPPORTED)return rc;
        if(v->recovery&&(v->bitmap_unknown||v->bitmap_readonly))return IFS_FS_UNSUPPORTED;
    }
    if(v->bitmap_unknown){
        /* SCO AFS/EAFS preserves the R4 inode and directory encodings.
         * The original bitmap is not a chained free list. The reader
         * validates ownership without declaring unowned zones free:
         * bitmap and any unrecognized metadata must remain untouched. */
        if(v->free_blocks>v->blocks-v->first)return IFS_FS_CORRUPT;
        rc=scan_ownership(v,0);if(!rc)rc=root_check(v);
        if(!rc)rc=check_namespace(v);
        return rc;
    }
    if(!v->recovery){
        if((v->flavor!=SYSV_V7&&(v->free_blocks>v->blocks-v->first||
            u16(sb+l->tinode,v->be)>inodes))||u16(sb+l->ninode,v->be)>100)
            rc=IFS_FS_CORRUPT;
        else{
            rc=load_free(v,sb);if(!rc)rc=root_check(v);
            if(!rc&&(strict||allow_allocator_repair||v->bitmap_block))rc=scan_ownership(v,1);
            if(!rc&&(strict||allow_allocator_repair||v->bitmap_block))rc=check_namespace(v);
        }
        if(rc!=IFS_FS_CORRUPT||!allow_allocator_repair||v->bitmap_readonly)return rc;
        /* A signed clean volume can have damaged allocator metadata.
         * Only explicit writable mounts may attempt recovery, never probe.
         * The full independent graph must be consistent before rebuilding. */
        v->recovery=1;
        if(v->free_map){v->host.release(v->host.context,v->free_map);v->free_map=NULL;}
    }
    if(v->recovery){
        size_t mapbytes=(v->blocks+7u)/8;
        v->free_map=v->host.allocate(v->host.context,mapbytes);
        if(!v->free_map)return IFS_FS_NO_MEMORY;
        zero(v->free_map,mapbytes);
        rc=scan_ownership(v,0);
        if(!rc)rc=root_check(v);
        if(!rc)rc=namespace_graph(v,allow_allocator_repair,NULL,NULL,NULL);
        if(!rc){
            v->free_blocks=0;
            for(uint32_t b=v->first;b<v->blocks;b++)if(!bitmap_reserved(v,b)&&!(v->owned[b/8]&(1u<<(b%8)))){
                v->free_map[b/8]|=(uint8_t)(1u<<(b%8));v->free_blocks++;
            }
        }
    }
    return rc;
}
/* The original PDP System V and V7 share unsigned inode geometry but
 * differ in the superblock tail. Explicit selection is mandatory for
 * writing a pre-signature S5 image; never overwrite its device info
 * using the V7 layout. The option is an exact, bounded byte string. */
static int pdp_s5_option(const IfsFsHostRuntimeV2 *h)
{
    static const char option[]="pdp-s5-stateless";
    return h->structure_bytes>=IFS_FS_HOST_V2_OPTIONS_BYTES&&h->options_format_id&&
        same_string(h->options_format_id,"sysv")&&h->options_data&&
        h->options_bytes==sizeof(option)-1&&same(h->options_data,option,sizeof(option)-1);
}
/* Explicit selection protects signatureless V7 and early Xenix
 * from accidentally writing each other's distinct clean-state byte. */
static int early_xenix_option(const IfsFsHostRuntimeV2 *h)
{
    static const char le[]="xenix-v7-le",be[]="xenix-v7-be";
    if(h->structure_bytes<IFS_FS_HOST_V2_OPTIONS_BYTES||!h->options_format_id||
       !same_string(h->options_format_id,"sysv")||!h->options_data||
       h->options_bytes!=sizeof(le)-1)return -1;
    if(same(h->options_data,le,sizeof(le)-1))return 0;
    if(same(h->options_data,be,sizeof(be)-1))return 1;
    return -1;
}
static int discover(const IfsFsHostRuntimeV2 *h,Volume *out,int allow_allocator_repair)
{
    if(!ifs_fs_host_v2_valid(h))return IFS_FS_INVALID;
    Volume v={0};size_t n=h->structure_bytes;if(n>sizeof(v.host))n=sizeof(v.host);
    copy(&v.host,h,n);v.host.structure_bytes=(uint32_t)n;
    if(h->volume_bytes<1024)return IFS_FS_NOT_FOUND;
    uint8_t sb[1024];v.super_at=512;
    int rc=rd(&v,512,sb,512);if(rc)return rc;
    if(pdp_s5_option(h)){
        if(u32(sb+504,2)||u32(sb+508,2)||sb[412]>1)return IFS_FS_UNSUPPORTED;
        v.be=2;v.block=512;v.flavor=SYSV_PDP_S5;v.variant=16;v.recovery=sb[412]!=0;
        rc=load_layout(&v,sb,1,allow_allocator_repair);
        if(rc){dispose(&v);return rc;}
        *out=v;return IFS_FS_OK;
    }
    int early=early_xenix_option(h);
    if(early>=0){
        if(signed_super(sb,0)||signed_super(sb,1)||tandy_super(sb)||
           (sb[440]!=0x46&&sb[440]!=0))return IFS_FS_UNSUPPORTED;
        v.be=(unsigned)early;v.block=512;v.flavor=SYSV_XENIX_V7;v.variant=18u+v.be;
        v.recovery=sb[440]!=0x46;
        rc=load_layout(&v,sb,1,allow_allocator_repair);
        if(rc){dispose(&v);return rc;}
        *out=v;return IFS_FS_OK;
    }
    /* Historical System V floppy/track offsets: scan only documented
     * placements and require an unambiguous signed superblock. */
    if(!signed_super(sb,0)&&!signed_super(sb,1)&&!tandy_super(sb)){
        static const uint32_t prefixes[]={9u*1024u,15u*1024u,18u*1024u};
        uint8_t candidate[512];unsigned matches=0;
        for(unsigned i=0;i<3;i++){
            uint64_t off=prefixes[i];
            if(off+1024u>h->volume_bytes)continue;
            rc=ifs_fs_host_read_bytes_v2(h,off+512u,candidate,512);if(rc)return rc;
            if(signed_super(candidate,0)||signed_super(candidate,1)){
                if(++matches>1)return IFS_FS_UNSUPPORTED;
                v.prefix=off;copy(sb,candidate,512);
            }
        }
    }
    if(signed_super(sb,0)||signed_super(sb,1)){
        v.be=signed_super(sb,0)?0:1;
        v.extended=u32(sb+504,v.be)==SCO_EXT_MAGIC;
        v.bitmap_unknown=u16(sb+8,v.be)==65535u;
        uint32_t type=u32(sb+508,v.be),state=u32(sb+500,v.be);
        if(type==0x10u||type==0x20u||type==0x30u){
            if(v.be||v.extended||v.bitmap_unknown)return IFS_FS_UNSUPPORTED;
            v.isc_long=1;type>>=4;
        }
        if(type<1||type>3)return IFS_FS_UNSUPPORTED;
        v.block=256u<<type;
        uint32_t stamp=u32(sb+420,v.be);
        int r2=state==SYSV_BAD,r4=state==SYSV_OK-stamp;
        /* R2 uses the same literal that R4 uses for a bad root. A
         * recognized R4 bad-block mark is not an allocator-only repair:
         * no bad-block data is silently discarded. Active states are
         * accepted only under the recovery graph validation below. */
        if(state==SYSV_BAD_BLOCK||state+stamp==SYSV_BAD_BLOCK)return IFS_FS_UNSUPPORTED;
        if(r2==r4){
            if(r2)return IFS_FS_UNSUPPORTED;
            if(state==SYSV_ACTIVE||state+stamp==SYSV_ACTIVE){v.recovery=1;r4=1;}
            else if(state==0){v.recovery=1;r4=v.extended||v.isc_long||stamp>=315532800u;}
            else if(state+stamp==SYSV_BAD){v.recovery=1;r4=1;}
            else return IFS_FS_UNSUPPORTED;
        }
        if(v.bitmap_unknown&&!r4)return IFS_FS_UNSUPPORTED;
        if((v.extended||v.isc_long)&&!r4)return IFS_FS_UNSUPPORTED;
        v.r4=(unsigned)r4;v.flavor=r4?SYSV_R4:SYSV_R2;
        v.variant=v.isc_long?20u:v.bitmap_unknown?(v.extended?14u:12u)+v.be:v.extended?10u+v.be:(r4?3u:1u)+v.be;
        rc=load_layout(&v,sb,v.prefix!=0,allow_allocator_repair);
    }else if(tandy_super(sb)){
        v.be=1;v.block=512;v.flavor=SYSV_XENIX_TANDY;v.variant=17;
        v.recovery=sb[layouts[v.flavor].dirty]!=0x46;
        rc=load_layout(&v,sb,1,allow_allocator_repair);
    }else if((same(sb+484,"noname",6)||same(sb+484,"xxxxx ",6))&&
             (same(sb+490,"nopack",6)||same(sb+490,"xxxxx\n",6))){
        v.flavor=SYSV_COHERENT;v.be=2;v.block=512;v.variant=7;
        v.recovery=sb[layouts[v.flavor].dirty]!=0;
        rc=load_layout(&v,sb,1,allow_allocator_repair);
    }else{
        uint8_t xenix[1024];int found=0;
        if(h->volume_bytes>=2048){
            rc=rd(&v,1024,xenix,sizeof(xenix));if(rc)return rc;
            found=u32(xenix+1016,0)==XENIX_MAGIC||u32(xenix+1016,1)==XENIX_MAGIC;
        }
        if(found){
            v.be=u32(xenix+1016,0)==XENIX_MAGIC?0:1;
            /* The 1KiB superblock at byte 1024 must not overlap the
             * inode table. Only 1KiB blocks are unambiguous here. */
            if(u32(xenix+1020,v.be)!=2)return IFS_FS_UNSUPPORTED;
            v.flavor=SYSV_XENIX;v.super_at=1024;v.block=1024;v.variant=8+v.be;
            v.recovery=xenix[644]!=0x46;
            rc=load_layout(&v,xenix,1,allow_allocator_repair);
        }else{
            /* V7 lacks a signature. Require a unique complete native
             * ownership and namespace graph in exactly one byte order.
             * Never choose the first superficially plausible decoder. */
            Volume winner={0};unsigned matches=0;
            for(unsigned order=0;order<=2;order+=2){
                Volume candidate=v;candidate.be=order;candidate.block=512;
                candidate.flavor=SYSV_V7;candidate.variant=order?6:5;
                candidate.recovery=sb[layouts[SYSV_V7].dirty]!=0;
                if(sb[layouts[SYSV_V7].dirty]>1)continue;
                /* Explicit repair remains separate from discovery; a
                 * unique complete graph is required even on dirty V7. */
                int trial=load_layout(&candidate,sb,1,0);
                if(!trial){matches++;if(matches==1)winner=candidate;else dispose(&candidate);}
                else{dispose(&candidate);if(trial==IFS_FS_NO_MEMORY||trial==IFS_FS_IO_ERROR||trial==IFS_FS_BUSY){
                    if(matches)dispose(&winner);
                    return trial;
                }}
            }
            if(matches!=1){if(matches)dispose(&winner);return matches?IFS_FS_UNSUPPORTED:IFS_FS_NOT_FOUND;}
            if(sb[440]==0x46&&allow_allocator_repair){dispose(&winner);return IFS_FS_UNSUPPORTED;}
            /* A positive exact S5 total plus an impossible V7 total is
             * evidence of the older S5 tail, not a license to guess on
             * mutation. Expose the verified read-only S5 interpretation;
             * a writer must select the explicit configuration above. */
            if(winner.be==2&&u32(sb+504,2)==0&&u32(sb+508,2)==0&&
               winner.free_blocks&&u32(sb+426,2)==winner.free_blocks&&
               u32(sb+418,2)>winner.blocks&&u16(sb+430,2)<=winner.inodes){
                if(!(h->capabilities&IFS_FS_HOST_READ_ONLY)&&allow_allocator_repair){dispose(&winner);return IFS_FS_UNSUPPORTED;}
                winner.flavor=SYSV_PDP_S5;winner.variant=16;copy(winner.label,sb+432,6);
            }
            *out=winner;return IFS_FS_OK;
        }
    }
    if(rc){dispose(&v);return rc;}
    *out=v;return IFS_FS_OK;
}
static Volume *mounted(void *p)
{if(p)for(unsigned i=0;i<SLOTS;++i)if(slots[i].token==(uintptr_t)p&&!slots[i].stale)return &slots[i];return NULL;}
static void info(const Volume *v,IfsFsVolumeInfoV2 *o)
{*o=(IfsFsVolumeInfoV2){.structure_bytes=sizeof(*o),.variant=v->variant,.max_name_bytes=name_limit(v),
.block_bytes=v->block,.total_bytes=(uint64_t)v->blocks*v->block,.free_bytes=(uint64_t)v->free_blocks*v->block};}
static int probe_impl(const IfsFsHostRuntimeV2 *h,uint32_t *variant)
{if(!variant)return IFS_FS_INVALID;*variant=0;Volume v={0};int rc=discover(h,&v,0);if(!rc)*variant=v.variant;dispose(&v);return rc;}
static int mount_impl(const IfsFsHostRuntimeV2 *h,void **out,IfsFsVolumeInfoV2 *o)
{
    if(!out||!o||o->structure_bytes<sizeof(*o))return IFS_FS_INVALID;
    *out=NULL;if(!ifs_fs_host_v2_valid(h))return IFS_FS_INVALID;
#ifdef IFS_BOOT_FIRMWARE
    if(!(h->capabilities&IFS_FS_HOST_READ_ONLY))return IFS_FS_ACCESS;
#endif
    unsigned i=0;while(i<SLOTS&&slots[i].token)++i;
    if(i==SLOTS||generation==UINTPTR_MAX)return IFS_FS_BUSY;
    int rc=discover(h,&slots[i],!(h->capabilities&IFS_FS_HOST_READ_ONLY));if(rc)return rc;
    if((slots[i].bitmap_unknown||slots[i].bitmap_readonly)&&!(h->capabilities&IFS_FS_HOST_READ_ONLY)){dispose(&slots[i]);return IFS_FS_UNSUPPORTED;}
    if(slots[i].recovery&&(h->capabilities&IFS_FS_HOST_READ_ONLY)){dispose(&slots[i]);return IFS_FS_UNSUPPORTED;}
    if(!(h->capabilities&IFS_FS_HOST_READ_ONLY)){
        rc=scan_ownership(&slots[i],1);if(!rc)rc=namespace_graph(&slots[i],slots[i].recovery,NULL,NULL,NULL);
        if(rc){dispose(&slots[i]);return rc;}
    }
    slots[i].token=++generation;*out=(void *)slots[i].token;info(&slots[i],o);return IFS_FS_OK;
}
static int unmount_impl(void *p)
{if(p)for(unsigned i=0;i<SLOTS;i++)if(slots[i].token==(uintptr_t)p){if(slots[i].plan)return IFS_FS_BUSY;dispose(&slots[i]);return IFS_FS_OK;}return IFS_FS_INVALID;}
static int child(const Volume *v,const Node *dir,const char *name,uint32_t length,uint32_t index,Entry *out)
{
    if(dir->type!=IFS_FS_ENTRY_DIRECTORY)return IFS_FS_NOT_FOUND;
    if(dir->tree.bytes/DIRENT>MAX_DIR_ENTRIES)return IFS_FS_UNSUPPORTED;
    int found=0;Entry result;ReadCursor cursor={0};
    for(uint64_t at=0;at<dir->tree.bytes;){
        Entry e;uint32_t id,n;
        int rc=dir_record(v,&dir->tree,&cursor,&at,&id,e.name,&n);if(rc)return rc;
        if(!id)continue;
        e.length=n;
        if((n==1&&e.name[0]=='.')||(n==2&&same(e.name,"..",2)))continue;
        if(name?(length==n&&same(name,e.name,n)):index==0){
            if(found&&name)return IFS_FS_CORRUPT;
            rc=inode(v,id,&e.node);if(rc)return rc;
            if(e.node.type==IFS_FS_ENTRY_DIRECTORY&&id==dir->id)return IFS_FS_CORRUPT;
            result=e;found=1;if(!name){*out=result;return IFS_FS_OK;}
        }
        if(!name&&index)--index;
    }
    if(!found)return name?IFS_FS_NOT_FOUND:IFS_FS_END;
    *out=result;return IFS_FS_OK;
}
static int resolve(const Volume *v,const char *path,Entry *out)
{
    if(!path||*path!='/')return IFS_FS_INVALID;
    Entry e={.length=1,.name="/"};int rc=inode(v,2,&e.node);if(rc)return rc;
    ++path;
    for(unsigned depth=0;*path;++depth){
        if(depth>=256)return IFS_FS_INVALID;
        uint32_t n=0;while(n<=name_limit(v)&&path[n]&&path[n]!='/')++n;
        if(!n||n>name_limit(v)||(n==1&&path[0]=='.')||(n==2&&same(path,"..",2)))return IFS_FS_INVALID;
        Node dir=e.node;rc=child(v,&dir,path,n,0,&e);if(rc)return rc;
        path+=n;if(*path=='/'){++path;if(!*path)return IFS_FS_INVALID;}
    }
    *out=e;return IFS_FS_OK;
}
static int emit(const Entry *e,IfsFsEntryV2 *o)
{
    if(!o||o->structure_bytes<sizeof(*o)||!o->name)return IFS_FS_INVALID;
    if(o->name_capacity<=e->length)return IFS_FS_NO_SPACE;
    char *name=o->name;uint32_t cap=o->name_capacity;
    *o=(IfsFsEntryV2){.structure_bytes=sizeof(*o),.type=e->node.type,.size_bytes=e->node.tree.bytes,
      .name=name,.name_capacity=cap,.name_bytes=e->length};
    copy(name,e->name,e->length+1);return IFS_FS_OK;
}
static int stat_impl(void *p,const char *path,IfsFsEntryV2 *o)
{Volume *v=mounted(p);if(!v)return IFS_FS_INVALID;Entry e;int rc=resolve(v,path,&e);return rc?rc:emit(&e,o);}
static int list_impl(void *p,const char *path,uint32_t i,IfsFsEntryV2 *o)
{Volume *v=mounted(p);if(!v)return IFS_FS_INVALID;Entry dir,e;int rc=resolve(v,path,&dir);if(!rc)rc=child(v,&dir.node,NULL,0,i,&e);return rc?rc:emit(&e,o);}
static int read_impl(void *p,const char *path,uint64_t at,void *out,uint32_t n)
{Volume *v=mounted(p);if(!v)return IFS_FS_INVALID;Entry e;int rc=resolve(v,path,&e);if(rc)return rc;return e.node.type==IFS_FS_ENTRY_FILE?tree_read(v,&e.node.tree,at,out,n):IFS_FS_UNSUPPORTED;}
static int readlink_impl(void *p,const char *path,char *out,uint32_t cap,uint32_t *n)
{
    if(!n)return IFS_FS_INVALID;
    *n=0;Volume *v=mounted(p);if(!v||!out)return IFS_FS_INVALID;
    Entry e;int rc=resolve(v,path,&e);if(rc)return rc;
    if(e.node.type!=IFS_FS_ENTRY_LINK)return IFS_FS_INVALID;
    if(!e.node.tree.bytes||e.node.tree.bytes>=cap||e.node.tree.bytes>4095)return IFS_FS_NO_SPACE;
    uint32_t len=(uint32_t)e.node.tree.bytes;
    char target[4096];rc=tree_read(v,&e.node.tree,0,target,len);if(rc)return rc;
    for(uint32_t i=0;i<len;++i)if(!target[i])return IFS_FS_CORRUPT;
    copy(out,target,len);out[len]=0;*n=len;return IFS_FS_OK;
}
static int query_impl(void *p,IfsFsVolumeInfoV2 *o)
{Volume *v=mounted(p);if(!v||!o||o->structure_bytes<sizeof(*o))return IFS_FS_INVALID;info(v,o);return IFS_FS_OK;}
static int metadata_impl(void *p,const char *path,IfsFsMetadataV2 *o)
{
    Volume *v=mounted(p);if(!v||!o||o->structure_bytes<sizeof(*o))return IFS_FS_INVALID;
    Entry e;int rc=resolve(v,path,&e);if(rc)return rc;
    uint8_t raw[INODE];rc=rd(v,(uint64_t)2*v->block+(uint64_t)(e.node.id-1)*INODE,raw,INODE);if(rc)return rc;
    *o=(IfsFsMetadataV2){.structure_bytes=sizeof(*o),.mask=IFS_FS_META_GET_MODE|IFS_FS_META_GET_TIMES,
       .mode=e.node.mode,.owner=e.node.uid,.group=e.node.gid,
       .accessed_ns=(int64_t)u32(raw+52,v->be)*INT64_C(1000000000),
       .modified_ns=(int64_t)u32(raw+56,v->be)*INT64_C(1000000000),
       .changed_ns=(int64_t)u32(raw+60,v->be)*INT64_C(1000000000)};return IFS_FS_OK;
}
static int label_impl(void *p,char *out,uint32_t cap,uint32_t *n)
{
    if(!n)return IFS_FS_INVALID;
    *n=0;Volume *v=mounted(p);if(!v||!out)return IFS_FS_INVALID;
    uint32_t len=0;while(len<6&&v->label[len])++len;
    if(cap<=len)return IFS_FS_NO_SPACE;
    copy(out,v->label,len);out[len]=0;*n=len;return IFS_FS_OK;
}
static int check_impl(void *p,uint32_t flags,uint64_t *errors)
{
    Volume *v=mounted(p);if(!v||!errors||flags)return IFS_FS_INVALID;
    *errors=0;if(v->bitmap_unknown)return IFS_FS_UNSUPPORTED;
    if(v->recovery){*errors=1;return IFS_FS_CORRUPT;}
    int rc=scan_ownership(v,1);if(!rc)rc=check_namespace(v);
    if(rc==IFS_FS_CORRUPT)*errors=1;
    return rc;
}
static unsigned zone_state(Volume *v,uint64_t at,uint64_t *end)
{
    uint64_t limit=v->prefix+(uint64_t)v->blocks*v->block;
    if(at<v->prefix){*end=v->prefix;return IFS_FS_SPACE_RESERVED;}
    if(at>=limit){*end=v->host.volume_bytes;return IFS_FS_SPACE_RESERVED;}
    uint32_t b=(uint32_t)((at-v->prefix)/v->block);*end=v->prefix+(uint64_t)(b+1)*v->block;
    if(b<v->first||bitmap_reserved(v,b))return IFS_FS_SPACE_RESERVED;
    if(free_zone(v,b))return IFS_FS_SPACE_FREE;
    if(v->owned[b/8]&(1u<<(b%8)))return IFS_FS_SPACE_ALLOCATED;
    return IFS_FS_SPACE_UNKNOWN;
}
static int allocation_impl(void *p,uint64_t at,IfsFsAllocationRangeV2 *out,uint32_t cap,uint32_t *written)
{
    if(!written)return IFS_FS_INVALID;
    *written=0;Volume *v=mounted(p);
    if(!v||!out||!cap||at>v->host.volume_bytes)return IFS_FS_INVALID;
    if(at==v->host.volume_bytes)return IFS_FS_END;
    int rc=scan_ownership(v,0);if(rc)return rc;
    while(at<v->host.volume_bytes&&*written<cap){
        uint64_t end;unsigned state=zone_state(v,at,&end);
        while(end<v->host.volume_bytes){
            uint64_t next;if(zone_state(v,end,&next)!=state)break;end=next;
        }
        out[(*written)++]=(IfsFsAllocationRangeV2){at,end-at,state,0};at=end;
    }
    return IFS_FS_OK;
}
static int map_impl(void *p,const char *path,uint64_t first,IfsFsExtentV2 *out,uint32_t cap,uint32_t *written)
{
    if(!written)return IFS_FS_INVALID;
    *written=0;Volume *v=mounted(p);if(!v||!out||!cap)return IFS_FS_INVALID;
    Entry e;int rc=resolve(v,path,&e);if(rc)return rc;
    if(e.node.type!=IFS_FS_ENTRY_FILE)return IFS_FS_UNSUPPORTED;
    uint64_t count=(e.node.tree.bytes+v->block-1)/v->block,index=0;
    for(uint64_t i=0;i<count&&*written<cap;){
        uint32_t b;uint64_t span;rc=physical_run(v,&e.node.tree,i,&b,&span);if(rc){*written=0;return rc;}
        uint64_t j=i+span;if(j>count)j=count;
        for(;j<count;){
            uint32_t next;rc=physical_run(v,&e.node.tree,j,&next,&span);if(rc){*written=0;return rc;}
            if(b?(!next||next!=b+j-i):next!=0)break;
            j+=span;if(j>count)j=count;
        }
        if(index++>=first){
            uint64_t end=j*v->block;if(end>e.node.tree.bytes)end=e.node.tree.bytes;
            out[(*written)++]=(IfsFsExtentV2){i*v->block,b?v->prefix+(uint64_t)b*v->block:0,end-i*v->block,b?0:IFS_FS_EXTENT_HOLE,0};
        }
        i=j;
    }
    return *written?IFS_FS_OK:IFS_FS_END;
}
static int device_get_impl(void *handle,const char *path,const char *key,
                           void *data,uint32_t cap,uint32_t *bytes)
{
    if(!bytes)return IFS_FS_INVALID;
    *bytes=0;Volume *v=mounted(handle);if(!v||!key)return IFS_FS_INVALID;
    if(!same_string(key,IFS_FS_DEVICE_PROPERTY))return IFS_FS_NOT_FOUND;
    Entry e;int rc=resolve(v,path,&e);if(rc)return rc;
    if(e.node.type!=IFS_FS_ENTRY_CHAR_DEVICE&&e.node.type!=IFS_FS_ENTRY_BLOCK_DEVICE)return IFS_FS_UNSUPPORTED;
    if(!data||cap<sizeof(IfsFsDeviceNumberV2))return IFS_FS_NO_SPACE;
    uint8_t raw[INODE];rc=rd(v,(uint64_t)2*v->block+(uint64_t)(e.node.id-1)*INODE,raw,INODE);if(rc)return rc;
    uint32_t d=u24(raw+12,v->be);if(d>65535)return IFS_FS_CORRUPT;
    IfsFsDeviceNumberV2 dev={d>>8,d&255};copy(data,&dev,sizeof(dev));*bytes=sizeof(dev);return IFS_FS_OK;
}
static int scrub_impl(void *handle,uint32_t flags,uint64_t *errors)
{
    Volume *v=mounted(handle);if(!v||!errors||flags)return IFS_FS_INVALID;
    int rc=check_impl(handle,0,errors);if(rc)return rc;
    uint8_t data[MAX_BLOCK];
    for(uint32_t b=v->first;b<v->blocks;b++)if(v->owned[b/8]&(1u<<(b%8))){
        if(cancel(v))return IFS_FS_BUSY;
        rc=rd(v,(uint64_t)b*v->block,data,v->block);if(rc){*errors=1;return rc;}
    }
    return IFS_FS_OK;
}
#ifndef IFS_BOOT_FIRMWARE
static void p16(uint8_t *p,uint32_t n,unsigned be){p[be==1?0:1]=(uint8_t)(n>>8);p[be==1?1:0]=(uint8_t)n;}
static void p32(uint8_t *p,uint32_t n,unsigned be){p16(p+(be?0:2),n>>16,be);p16(p+(be?2:0),n,be);}
static void p24(uint8_t *p,uint32_t n,unsigned be){if(be==2){p[0]=(uint8_t)(n>>16);p[1]=(uint8_t)n;p[2]=(uint8_t)(n>>8);}
 else{p[be?0:2]=(uint8_t)(n>>16);p[1]=(uint8_t)(n>>8);p[be?2:0]=(uint8_t)n;}}
static int wr(const Volume *v,uint64_t at,const void *p,uint32_t n)
{return ifs_fs_host_write_bytes_v2(&v->host,v->prefix+at,p,n);}
static int flush(const Volume *v){return v->host.flush(v->host.context)?IFS_FS_IO_ERROR:IFS_FS_OK;}
/* Rebuild the canonical stacked free-list cache: when the cache fills,
 * the next free zone stores the previous cache and becomes its successor.
 * The terminal zero entry is not itself a free block. */
static int build_free(Volume *v,uint8_t *sb)
{
    if(v->bitmap_block){
        if(!v->bitmap_count||v->bitmap_readonly)return IFS_FS_UNSUPPORTED;
        uint8_t raw[MAX_BLOCK];uint32_t total=0,span=v->block*8u;
        /* Preserve the physical list and the native allocation metadata.
         * Each page covers a disjoint relative data-zone interval.
         * Publish the clean superblock only after all pages are durable. */
        for(uint32_t page=0;page<v->bitmap_count;page++){
            if(cancel(v))return IFS_FS_BUSY;
            zero(raw,v->block);
            uint32_t base=v->first+page*span,end=base+span;
            if(end>v->blocks)end=v->blocks;
            for(uint32_t b=base;b<end;b++)if(free_zone(v,b)){
                if(bitmap_reserved(v,b))return IFS_FS_CORRUPT;
                uint32_t bit=b-base;raw[bit/8]|=(uint8_t)(1u<<(bit%8));total++;
            }
            int rc=wr(v,(uint64_t)v->bitmap_zones[page]*v->block,raw,v->block);
            if(rc)return rc;
        }
        p32(sb+432,total,0);v->free_blocks=total;
        return IFS_FS_OK;
    }
    uint8_t cache[FREE_CACHE*4],raw[MAX_BLOCK];zero(cache,sizeof(cache));
    const Layout *l=&layouts[v->flavor];
    unsigned count=v->flavor==SYSV_COHERENT?0:1;uint32_t total=0;
    for(uint32_t b=v->blocks;b>v->first;){
        --b;if(!free_zone(v,b))continue;
        if(count==l->cache||(!count&&!total)){
            zero(raw,v->block);p16(raw,count,v->be);copy(raw+l->chunk,cache,count*4);
            int rc=wr(v,(uint64_t)b*v->block,raw,v->block);if(rc)return rc;
            zero(cache,sizeof(cache));count=0;
        }
        p32(cache+4*count++,b,v->be);total++;
    }
    p16(sb+l->nfree,count,v->be);
    copy(sb+l->free,cache,l->cache*4u);
    p32(sb+l->tfree,total,v->be);v->free_blocks=total;
    return IFS_FS_OK;
}
/* Native SysV metadata has no journal. Stage all changed blocks in
 * memory and mark the native superblock dirty durably before writing any
 * allocation or inode changes. On interruption refuse further access;
 * never describe an interrupted transaction as a clean volume. */
typedef struct Change {struct Change *next;uint32_t b;uint8_t bytes[];} Change;
typedef struct {Volume *v;Change *head;uint8_t *free;uint8_t sb[1024];} Tx;
static uint64_t inode_at(Volume *v,uint32_t id){return (uint64_t)2*v->block+(uint64_t)(id-1)*INODE;}
static int tx_begin(Volume *v,Tx *t)
{
    zero(t,sizeof(*t));t->v=v;
    if(!v)return IFS_FS_INVALID;
    if(v->host.capabilities&IFS_FS_HOST_READ_ONLY)return IFS_FS_ACCESS;
    if(v->recovery)return IFS_FS_BUSY;
    int rc=scan_ownership(v,1);if(!rc)rc=check_namespace(v);if(rc)return rc;
    rc=rd(v,v->super_at,t->sb,layouts[v->flavor].bytes);if(rc)return rc;
    size_t n=(v->blocks+7u)/8;t->free=v->host.allocate(v->host.context,n);
    if(!t->free)return IFS_FS_NO_MEMORY;
    copy(t->free,v->free_map,n);return IFS_FS_OK;
}
static void tx_end(Tx *t)
{
    if(!t->v)return;
    while(t->head){Change *p=t->head;t->head=p->next;t->v->host.release(t->v->host.context,p);}
    if(t->free)t->v->host.release(t->v->host.context,t->free);
}
static Change *tx_find(const Tx *t,uint32_t b)
{for(Change *p=t->head;p;p=p->next)if(p->b==b)return p;return NULL;}
static int tx_get(Tx *t,uint32_t b,uint8_t **out)
{
    Volume *v=t->v;
    if(b<2||b>=v->blocks)return IFS_FS_CORRUPT;
    Change *p=tx_find(t,b);if(p){*out=p->bytes;return IFS_FS_OK;}
    p=v->host.allocate(v->host.context,sizeof(*p)+v->block);if(!p)return IFS_FS_NO_MEMORY;
    int rc=rd(v,(uint64_t)b*v->block,p->bytes,v->block);
    if(rc){v->host.release(v->host.context,p);return rc;}
    p->b=b;p->next=t->head;t->head=p;*out=p->bytes;return IFS_FS_OK;
}
static int tx_raw_inode(Tx *t,uint32_t id,uint8_t **raw)
{
    Volume *v=t->v;if(!id||id>v->inodes)return IFS_FS_CORRUPT;
    uint64_t at=inode_at(v,id);uint8_t *p;
    int rc=tx_get(t,(uint32_t)(at/v->block),&p);if(!rc)*raw=p+at%v->block;return rc;
}
static int tx_is_free(Tx *t,uint32_t b){return t->free[b/8]&(1u<<(b%8));}
static int tx_allocate_range(Tx *t,uint32_t first,uint32_t end,uint32_t *out)
{
    Volume *v=t->v;
    for(uint32_t b=first;b<end;b++)if(tx_is_free(t,b)){
        if(bitmap_reserved(v,b))return IFS_FS_CORRUPT;
        uint8_t *p;int rc=tx_get(t,b,&p);if(rc)return rc;
        zero(p,v->block);t->free[b/8]&=(uint8_t)~(1u<<(b%8));*out=b;return IFS_FS_OK;
    }
    return IFS_FS_NO_SPACE;
}
static int tx_allocate(Tx *t,uint32_t *out)
{return tx_allocate_range(t,t->v->first,t->v->blocks,out);}
/* SCO mkfs(ADM) documents allocation clusters of 1, 2, 4, 8 or
 * 16 blocks. A cluster is a locality preference, not a unit of
 * ownership. Prefer the remaining free blocks in the preceding data
 * block's cluster, then search subsequent clusters and wrap once.
 * The physical bitmap remains exact at individual-block granularity. */
static int tx_allocate_near(Tx *t,uint32_t hint,uint32_t *out)
{
    Volume *v=t->v;uint32_t size=v->bitmap_cluster;
    if(!size||hint<v->first||hint>=v->blocks)return tx_allocate(t,out);
    uint32_t first=v->first+((hint-v->first)/size)*size,end=first+size;
    if(end>v->blocks)end=v->blocks;
    int rc=tx_allocate_range(t,hint+1,end,out);if(rc!=IFS_FS_NO_SPACE)return rc;
    rc=tx_allocate_range(t,first,hint,out);if(rc!=IFS_FS_NO_SPACE)return rc;
    rc=tx_allocate_range(t,end,v->blocks,out);if(rc!=IFS_FS_NO_SPACE)return rc;
    return tx_allocate_range(t,v->first,first,out);
}
static int tx_pointer(Tx *t,uint8_t *raw,uint64_t logical,int create,uint32_t *out)
{
    Volume *v=t->v;uint32_t fan=v->block/4;unsigned depth=0,idx;
    uint32_t hint=0;
    /* Read the preceding logical pointer from the same staged inode.
     * Looking up a hole never allocates storage. Classic free-list
     * profiles deliberately retain their existing allocation policy. */
    if(create&&v->bitmap_cluster&&logical){
        int rc=tx_pointer(t,raw,logical-1,0,&hint);if(rc)return rc;
    }
    uint64_t span=1;
    if(logical<10)idx=(unsigned)logical;
    else{
        logical-=10;
        for(depth=1;depth<=3;depth++){span*=fan;if(logical<span)break;logical-=span;}
        if(depth>3)return IFS_FS_NO_SPACE;
        idx=9+depth;
    }
    uint8_t *field=raw+12+3*idx;uint32_t b=u24(field,v->be);
    if(!b&&create){int rc=tx_allocate_near(t,hint,&b);if(rc)return rc;p24(field,b,v->be);}
    for(unsigned i=0;b&&i<depth;i++){
        if(b<v->first||b>=v->blocks||tx_is_free(t,b))return IFS_FS_CORRUPT;
        uint8_t *p;int rc=tx_get(t,b,&p);if(rc)return rc;
        span/=fan;unsigned j=(unsigned)(logical/span);logical%=span;
        uint32_t parent=b;
        field=p+4*j;b=u32(field,v->be);
        if(!b&&create){rc=tx_allocate_near(t,hint?hint:parent,&b);if(rc)return rc;p32(field,b,v->be);}
    }
    if(b&&(b<v->first||b>=v->blocks||tx_is_free(t,b)))return IFS_FS_CORRUPT;
    *out=b;return IFS_FS_OK;
}
static int tx_put(Tx *t,uint8_t *raw,uint64_t at,const void *src,uint32_t n)
{
    Volume *v=t->v;const uint8_t *p=src;
    while(n){
        uint32_t b,skip=(uint32_t)(at%v->block),chunk=v->block-skip;
        if(chunk>n)chunk=n;
        int rc=tx_pointer(t,raw,at/v->block,1,&b);if(rc)return rc;
        uint8_t *block;rc=tx_get(t,b,&block);if(rc)return rc;
        copy(block+skip,p,chunk);at+=chunk;p+=chunk;n-=chunk;
    }
    return IFS_FS_OK;
}
static int tx_prune(Tx *t,uint32_t *b,unsigned depth,uint64_t keep)
{
    if(!*b)return IFS_FS_OK;
    Volume *v=t->v;
    if(*b<v->first||*b>=v->blocks||tx_is_free(t,*b))return IFS_FS_CORRUPT;
    if(depth){
        uint64_t span=1;uint32_t fan=v->block/4;
        for(unsigned i=1;i<depth;i++)span*=fan;
        if(keep>=span*fan)return IFS_FS_OK;
        uint8_t *p;int rc=tx_get(t,*b,&p);if(rc)return rc;
        unsigned nonempty=0;
        for(unsigned i=0;i<fan;i++){
            uint32_t child=u32(p+4*i,v->be);uint64_t offset=(uint64_t)i*span;
            uint64_t n=keep>offset?keep-offset:0;
            if(n>span)n=span;
            rc=tx_prune(t,&child,depth-1,n);if(rc)return rc;
            p32(p+4*i,child,v->be);nonempty|=child!=0;
        }
        if(nonempty)return IFS_FS_OK;
    }else if(keep)return IFS_FS_OK;
    t->free[*b/8]|=(uint8_t)(1u<<(*b%8));*b=0;return IFS_FS_OK;
}
static int tx_resize(Tx *t,uint8_t *raw,uint64_t size)
{
    Volume *v=t->v;
    if(size>UINT32_MAX)return IFS_FS_NO_SPACE;
    uint64_t old=u32(raw+8,v->be),keep=(size+v->block-1)/v->block;
    Tree geom={.bytes=size};if(!tree_valid(v,&geom))return IFS_FS_NO_SPACE;
    if(size<old){
        uint64_t span=1,fan=v->block/4;
        for(unsigned i=0;i<13;i++){
            unsigned depth=i<10?0:i-9;if(depth)span*=fan;
            uint64_t n=keep<span?keep:span;uint32_t b=u24(raw+12+3*i,v->be);
            int rc=tx_prune(t,&b,depth,n);if(rc)return rc;
            p24(raw+12+3*i,b,v->be);keep-=n;
        }
    }
    uint64_t boundary=size<old?size:old;
    if(boundary%v->block&&old!=size){
        uint32_t b;int rc=tx_pointer(t,raw,boundary/v->block,0,&b);if(rc)return rc;
        if(b){uint8_t *p;rc=tx_get(t,b,&p);if(rc)return rc;zero(p+boundary%v->block,v->block-boundary%v->block);}
    }
    p32(raw+8,(uint32_t)size,v->be);return IFS_FS_OK;
}
static int touch(Volume *v,uint8_t *raw,unsigned mask)
{
    if(!v->host.realtime_ns)return IFS_FS_OK;
    uint64_t now=v->host.realtime_ns(v->host.context)/UINT64_C(1000000000);
    if(now>UINT32_MAX)return IFS_FS_INVALID;
    for(unsigned i=0;i<3;i++)if(mask&(1u<<i))p32(raw+52+i*4,(uint32_t)now,v->be);
    return IFS_FS_OK;
}
static int tx_commit(Tx *t)
{
    Volume *v=t->v;
    /* Rebuild the inode cache from the proposed inode table, not from a
     * stale s_ninode count. Staging reads remain non-destructive. */
    const Layout *l=&layouts[v->flavor];
    uint32_t total=0,n=0;unsigned off=l->inodes;
    zero(t->sb+off,200);ReadCursor cursor={0};
    for(uint32_t id=3;id<=v->inodes;id++){
        uint8_t stored[INODE],*raw=stored;uint64_t at=inode_at(v,id);
        Change *p=tx_find(t,(uint32_t)(at/v->block));
        if(p)raw=p->bytes+at%v->block;
        else {int rc=cursor_read(v,&cursor,at,NULL,stored,INODE);if(rc)return rc;}
        if(!u16(raw,v->be)&&!u16(raw+2,v->be)){total++;if(n<100)p16(t->sb+off+2*n++,id,v->be);}
    }
    p16(t->sb+l->ninode,n,v->be);p16(t->sb+l->tinode,total,v->be);
    if(v->host.realtime_ns&&v->flavor!=SYSV_R2){
        uint64_t now=v->host.realtime_ns(v->host.context)/UINT64_C(1000000000);
        if(now>UINT32_MAX)return IFS_FS_INVALID;
        p32(t->sb+l->time,(uint32_t)now,v->be);
        if(v->r4)p32(t->sb+l->dirty,UINT32_C(0x7c269d38)-(uint32_t)now,v->be);
    }
    uint8_t dirty[1024];int rc=rd(v,v->super_at,dirty,l->bytes);if(rc)return rc;
    if(v->flavor<=SYSV_R4)p32(dirty+l->dirty,v->r4?SYSV_ACTIVE:0,v->be);
    else dirty[l->dirty]=(uint8_t)(xenix_clean_byte(v->flavor)?0:1);
    v->stale=1;
    rc=wr(v,v->super_at,dirty,l->bytes);if(!rc)rc=flush(v);if(rc)return rc;
    /* Newly allocated data must be durable before existing pointers
     * can reference it. The dirty marker protects the old free chain. */
    for(Change *p=t->head;p;p=p->next)if(p->b>=v->first&&free_zone(v,p->b)&&!tx_is_free(t,p->b)){
        rc=wr(v,(uint64_t)p->b*v->block,p->bytes,v->block);if(rc)return rc;
    }
    rc=flush(v);if(rc)return rc;
    for(Change *p=t->head;p;p=p->next){
        if(p->b>=v->first&&(tx_is_free(t,p->b)||free_zone(v,p->b)))continue;
        rc=wr(v,(uint64_t)p->b*v->block,p->bytes,v->block);if(rc)return rc;
    }
    /* An overwrite, rename or metadata-only operation often changes no
     * allocation. Retain the native free stack and every link block in
     * that case; rebuilding it would add unnecessary writes and failure
     * windows. The pre/post ownership checks remain mandatory. */
    int allocation_changed=v->recovery||!same(v->free_map,t->free,(v->blocks+7u)/8u);
    uint8_t *old=v->free_map;v->free_map=t->free;t->free=old;
    if(allocation_changed)rc=build_free(v,t->sb);
    if(!rc)rc=flush(v);
    if(!rc)rc=scan_ownership(v,1);
    if(!rc)rc=check_namespace(v);
    if(!rc)rc=wr(v,v->super_at,t->sb,l->bytes);
    if(!rc)rc=flush(v);
    if(!rc){v->stale=0;v->revision++;copy(v->label,t->sb+l->label,6);}
    return rc;
}
static int mutate_data(void *handle,const char *path,uint64_t at,const void *src,uint32_t n,int trunc)
{
    Volume *v=mounted(handle);if(!v)return IFS_FS_INVALID;
    Entry e;int rc=resolve(v,path,&e);if(rc)return rc;
    if(e.node.type!=IFS_FS_ENTRY_FILE)return IFS_FS_UNSUPPORTED;
    if((n&&!src)||at>UINT32_MAX||n>UINT32_MAX-at)return IFS_FS_INVALID;
    if(!trunc&&!n)return IFS_FS_OK;
    Tx t;rc=tx_begin(v,&t);if(rc){tx_end(&t);return rc;}
    uint8_t *raw;rc=tx_raw_inode(&t,e.node.id,&raw);
    uint64_t size=trunc?at:(at+n>e.node.tree.bytes?at+n:e.node.tree.bytes);
    if(!rc)rc=tx_resize(&t,raw,size);
    if(!rc&&!trunc)rc=tx_put(&t,raw,at,src,n);
    if(!rc)rc=touch(v,raw,6);
    if(!rc)rc=tx_commit(&t);
    tx_end(&t);return rc;
}
static int parent_path(Volume *v,const char *path,Entry *parent,const char **name,uint32_t *len)
{
    if(!path||*path!='/')return IFS_FS_INVALID;
    const char *base=path;for(const char *p=path;*p;p++)if(*p=='/')base=p+1;
    unsigned n=0;while(base[n]){if(n==name_limit(v))return IFS_FS_INVALID;n++;}
    if(!n||(n==1&&base[0]=='.')||(n==2&&same(base,"..",2)))return IFS_FS_INVALID;
    size_t prefix=(size_t)(base-path);char *p=v->host.allocate(v->host.context,prefix+1);
    if(!p)return IFS_FS_NO_MEMORY;
    copy(p,path,prefix);p[prefix==1?1:prefix-1]=0;
    int rc=resolve(v,p,parent);v->host.release(v->host.context,p);
    if(rc)return rc;
    if(parent->node.type!=IFS_FS_ENTRY_DIRECTORY)return IFS_FS_INVALID;
    *name=base;*len=n;return IFS_FS_OK;
}
static unsigned name_slots(uint32_t len){return len?(len+SHORT_NAME-1u)/SHORT_NAME:1u;}
static int dir_slot(Volume *v,Node *dir,const char *name,uint32_t len,uint64_t *at,uint32_t *id)
{
    *id=0;*at=dir->tree.bytes;uint64_t free_at=*at,run_at=0;
    unsigned need=name_slots(len),run=0;ReadCursor cursor={0};
    for(uint64_t pos=0;pos<dir->tree.bytes;){
        uint64_t start=pos;uint32_t childid,n;char actual[MAX_NAME+1];
        int rc=dir_record(v,&dir->tree,&cursor,&pos,&childid,actual,&n);if(rc)return rc;
        if(!childid){
            if(!run)run_at=start;
            if(++run>=need&&free_at==dir->tree.bytes)free_at=run_at;
            continue;
        }
        run=0;
        if(n==len&&same(actual,name,n)){
            if(*id)return IFS_FS_CORRUPT;
            *id=childid;*at=start;
        }
    }
    if(!*id)*at=free_at==dir->tree.bytes&&run?run_at:free_at;
    return IFS_FS_OK;
}
static int tx_dent(Tx *t,uint8_t *dir,uint64_t at,uint32_t id,const char *name,uint32_t n)
{
    Volume *v=t->v;
    if(n>name_limit(v)||(id&&!name)||(id>inode_limit(v)))return IFS_FS_INVALID;
    unsigned slots=name_slots(n);
    uint64_t end=at+(uint64_t)slots*DIRENT,size=u32(dir+8,v->be);
    int rc=IFS_FS_OK;if(end>size)rc=tx_resize(t,dir,end);
    for(unsigned i=0;!rc&&i<slots;i++){
        uint8_t raw[DIRENT];zero(raw,sizeof(raw));
        if(id){
            unsigned chunk=n-i*SHORT_NAME;if(chunk>SHORT_NAME)chunk=SHORT_NAME;
            p16(raw,i+1u<slots?continuation(v):id,v->be);
            copy(raw+2,name+i*SHORT_NAME,chunk);
        }
        rc=tx_put(t,dir,at+(uint64_t)i*DIRENT,raw,DIRENT);
    }
    return rc;
}
static int tx_new_inode(Tx *t,uint32_t *id,uint8_t **raw)
{
    Volume *v=t->v;ReadCursor cursor={0};
    /* Consult the validated staged overlay first. Read-only candidate
     * scans must not stage or rewrite already occupied inode blocks. */
    for(uint32_t i=3;i<=v->inodes;i++){
        uint64_t at=inode_at(v,i);uint8_t stored[INODE],*candidate=stored;
        Change *p=tx_find(t,(uint32_t)(at/v->block));
        if(p)candidate=p->bytes+at%v->block;
        else {int rc=cursor_read(v,&cursor,at,NULL,stored,INODE);if(rc)return rc;}
        if(!u16(candidate,v->be)&&!u16(candidate+2,v->be)){
            int rc=tx_raw_inode(t,i,raw);if(rc)return rc;
            *id=i;zero(*raw,INODE);return IFS_FS_OK;
        }
    }
    return IFS_FS_NO_SPACE;
}
/* Conventional R2/R4 S5 follows the same 126-link interoperability
 * ceiling as Linux sysv's SYSV_LINK_MAX, including directory parent
 * references. Preserve the existing wider behavior of other profiles. */
static unsigned directory_link_limit(const Volume *v)
{
    return v->flavor<=SYSV_R4&&!v->extended&&!v->isc_long&&!v->bitmap_block?126u:65535u;
}
static int create_node(void *handle,const char *path,uint32_t type,const char *target)
{
    Volume *v=mounted(handle);if(!v)return IFS_FS_INVALID;
    if(type<IFS_FS_ENTRY_FILE||type>IFS_FS_ENTRY_SOCKET||
       (v->bitmap_block&&!v->extended&&type==IFS_FS_ENTRY_LINK))return IFS_FS_UNSUPPORTED;
    unsigned targetlen=0;
    if(type==IFS_FS_ENTRY_LINK){if(!target)return IFS_FS_INVALID;while(target[targetlen]&&targetlen<4096)targetlen++;if(!targetlen||targetlen==4096)return IFS_FS_INVALID;}
    Entry parent;const char *name;uint32_t len,id;uint64_t at;
    int rc=parent_path(v,path,&parent,&name,&len);if(rc)return rc;
    rc=dir_slot(v,&parent.node,name,len,&at,&id);if(rc)return rc;if(id)return IFS_FS_EXISTS;
    Tx t;rc=tx_begin(v,&t);if(rc){tx_end(&t);return rc;}
    uint8_t *raw,*dir;
    rc=tx_raw_inode(&t,parent.node.id,&dir);
    if(!rc)rc=tx_new_inode(&t,&id,&raw);
    if(!rc){
        int directory=type==IFS_FS_ENTRY_DIRECTORY;
        static const uint16_t modes[]={0,0100644u,0040755u,0120777u,0020600u,0060600u,0010600u,0140600u};
        p16(raw,modes[type],v->be);p16(raw+2,directory?2:1,v->be);
        p16(raw+4,parent.node.uid,v->be);p16(raw+6,parent.node.gid,v->be);
        if(directory){
            uint32_t links=u16(dir+2,v->be);if(links>=directory_link_limit(v))rc=IFS_FS_NO_SPACE;
            else{p16(dir+2,links+1,v->be);rc=tx_dent(&t,raw,0,id,".",1);}
            if(!rc)rc=tx_dent(&t,raw,DIRENT,parent.node.id,"..",2);
        }
        if(!rc&&targetlen){rc=tx_resize(&t,raw,targetlen);if(!rc)rc=tx_put(&t,raw,0,target,targetlen);}
        if(!rc)rc=tx_dent(&t,dir,at,id,name,len);
        if(!rc)rc=touch(v,raw,7);
        if(!rc)rc=touch(v,dir,6);
        if(!rc)rc=tx_commit(&t);
    }
    tx_end(&t);return rc;
}
/* Drop exactly one namespace reference in the staged transaction.
 * For directories the caller must establish emptiness before staging.
 * The parent link count and the victim allocation are changed together
 * with the directory slot; no independent remove transaction is used. */
static int tx_drop_reference(Tx *t,const Node *node,uint8_t *parent)
{
    Volume *v=t->v;uint8_t *raw;
    int rc=tx_raw_inode(t,node->id,&raw);if(rc)return rc;
    uint32_t links=u16(raw+2,v->be);
    int directory=node->type==IFS_FS_ENTRY_DIRECTORY;
    if(!links||(directory&&links!=2))return IFS_FS_CORRUPT;
    if(directory||links==1){
        if(node->type<IFS_FS_ENTRY_CHAR_DEVICE){rc=tx_resize(t,raw,0);if(rc)return rc;}
        zero(raw,INODE);
        if(directory){
            uint32_t n=u16(parent+2,v->be);
            if(n<3)return IFS_FS_CORRUPT;
            p16(parent+2,n-1,v->be);
        }
        return IFS_FS_OK;
    }
    p16(raw+2,links-1,v->be);return touch(v,raw,4);
}
static int remove_impl(void *handle,const char *path)
{
    Volume *v=mounted(handle);if(!v)return IFS_FS_INVALID;
    Entry parent,e;const char *name;uint32_t len,id;uint64_t at;
    int rc=parent_path(v,path,&parent,&name,&len);if(rc)return rc;
    rc=dir_slot(v,&parent.node,name,len,&at,&id);if(rc)return rc;if(!id)return IFS_FS_NOT_FOUND;
    rc=inode(v,id,&e.node);if(rc)return rc;
    int directory=e.node.type==IFS_FS_ENTRY_DIRECTORY;
    if(directory){
        rc=child(v,&e.node,NULL,0,0,&e);
        if(rc!=IFS_FS_END)return rc==IFS_FS_OK?IFS_FS_ACCESS:rc;
    }
    Tx t;rc=tx_begin(v,&t);if(rc){tx_end(&t);return rc;}
    uint8_t *dir;rc=tx_raw_inode(&t,parent.node.id,&dir);
    if(!rc)rc=tx_drop_reference(&t,&e.node,dir);
    if(!rc)rc=tx_dent(&t,dir,at,0,NULL,len);
    if(!rc)rc=touch(v,dir,6);
    if(!rc)rc=tx_commit(&t);
    tx_end(&t);return rc;
}
static int rename_impl(void *handle,const char *oldpath,const char *newpath)
{
    Volume *v=mounted(handle);if(!v)return IFS_FS_INVALID;
    Entry src,dst;const char *old,*name;uint32_t olen,len,id,other;uint64_t a,b;
    int rc=parent_path(v,oldpath,&src,&old,&olen);if(rc)return rc;
    rc=parent_path(v,newpath,&dst,&name,&len);if(rc)return rc;
    rc=dir_slot(v,&src.node,old,olen,&a,&id);if(rc)return rc;if(!id)return IFS_FS_NOT_FOUND;
    rc=dir_slot(v,&dst.node,name,len,&b,&other);if(rc)return rc;
    if(other==id)return IFS_FS_OK;
    Node node,victim={0};rc=inode(v,id,&node);if(rc)return rc;
    if(other){
        rc=inode(v,other,&victim);if(rc)return rc;
        if((node.type==IFS_FS_ENTRY_DIRECTORY)!=(victim.type==IFS_FS_ENTRY_DIRECTORY))
            return IFS_FS_INVALID;
        if(victim.type==IFS_FS_ENTRY_DIRECTORY){
            Entry child_entry;
            rc=child(v,&victim,NULL,0,0,&child_entry);
            if(rc!=IFS_FS_END)return rc==IFS_FS_OK?IFS_FS_ACCESS:rc;
        }
    }
    if(node.type==IFS_FS_ENTRY_DIRECTORY&&src.node.id!=dst.node.id){
        /* Follow actual parent entries; a cycle must not be introduced. */
        uint32_t current=dst.node.id;
        for(unsigned depth=0;;depth++){
            if(current==id)return IFS_FS_INVALID;
            if(current==2)break;
            if(depth>=v->inodes)return IFS_FS_CORRUPT;
            Node p;uint8_t raw[DIRENT];rc=inode(v,current,&p);if(rc)return rc;
            rc=tree_read(v,&p.tree,DIRENT,raw,DIRENT);if(rc)return rc;
            if(!same(raw+2,"..\0",3))return IFS_FS_CORRUPT;
            current=u16(raw,v->be);
        }
    }
    Tx t;rc=tx_begin(v,&t);if(rc){tx_end(&t);return rc;}
    uint8_t *s,*d;rc=tx_raw_inode(&t,src.node.id,&s);if(!rc)rc=tx_raw_inode(&t,dst.node.id,&d);
    if(!rc&&other)rc=tx_drop_reference(&t,&victim,d);
    /* Replacement must use the destination's existing slot, including
     * all continuation entries. Only an absent destination may reuse
     * the source's slot for a shorter same-directory name. */
    if(!rc&&!other&&src.node.id==dst.node.id&&name_slots(len)<=name_slots(olen)){
        rc=tx_dent(&t,s,a,0,NULL,olen);if(!rc)rc=tx_dent(&t,s,a,id,name,len);
    }else if(!rc){
        rc=tx_dent(&t,d,b,id,name,len);if(!rc)rc=tx_dent(&t,s,a,0,NULL,olen);
        if(!rc&&node.type==IFS_FS_ENTRY_DIRECTORY&&src.node.id!=dst.node.id){
            uint32_t sl=u16(s+2,v->be),dl=u16(d+2,v->be);uint8_t *raw;
            if(sl<3||dl<2)rc=IFS_FS_CORRUPT;
            else if(dl>=directory_link_limit(v)&&!other)rc=IFS_FS_NO_SPACE;
            else if(dl==65535u)rc=IFS_FS_NO_SPACE;
            else{p16(s+2,sl-1,v->be);p16(d+2,dl+1,v->be);rc=tx_raw_inode(&t,id,&raw);}
            if(!rc)rc=tx_dent(&t,raw,DIRENT,dst.node.id,"..",2);
        }
    }
    if(!rc){uint8_t *raw;rc=tx_raw_inode(&t,id,&raw);if(!rc)rc=touch(v,raw,4);}
    if(!rc)rc=touch(v,s,6);
    if(!rc&&s!=d)rc=touch(v,d,6);
    if(!rc)rc=tx_commit(&t);
    tx_end(&t);return rc;
}
static int create_impl(void *h,const char *path,uint32_t type)
{return type==IFS_FS_ENTRY_LINK?IFS_FS_UNSUPPORTED:create_node(h,path,type,NULL);}
static int symlink_impl(void *h,const char *path,const char *target)
{return create_node(h,path,IFS_FS_ENTRY_LINK,target);}
static int hardlink_impl(void *handle,const char *existing,const char *path)
{
    Volume *v=mounted(handle);if(!v)return IFS_FS_INVALID;
    Entry e,parent;int rc=resolve(v,existing,&e);if(rc)return rc;
    if(e.node.type==IFS_FS_ENTRY_DIRECTORY)return IFS_FS_UNSUPPORTED;
    const char *name;uint32_t len,id;uint64_t at;
    rc=parent_path(v,path,&parent,&name,&len);if(rc)return rc;
    rc=dir_slot(v,&parent.node,name,len,&at,&id);if(rc)return rc;if(id)return IFS_FS_EXISTS;
    Tx t;rc=tx_begin(v,&t);if(rc){tx_end(&t);return rc;}
    uint8_t *raw,*dir;rc=tx_raw_inode(&t,e.node.id,&raw);
    if(!rc)rc=tx_raw_inode(&t,parent.node.id,&dir);
    if(!rc){
        uint32_t links=u16(raw+2,v->be);
        if(links>=126)rc=IFS_FS_NO_SPACE;
        else{p16(raw+2,links+1,v->be);rc=tx_dent(&t,dir,at,e.node.id,name,len);}
    }
    if(!rc)rc=touch(v,raw,4);
    if(!rc)rc=touch(v,dir,6);
    if(!rc)rc=tx_commit(&t);
    tx_end(&t);return rc;
}
static int set_label_impl(void *handle,const char *label)
{
    Volume *v=mounted(handle);if(!v||!label)return IFS_FS_INVALID;
    unsigned n=0;while(label[n]&&n<7)n++;if(n>6)return IFS_FS_INVALID;
    Tx t;int rc=tx_begin(v,&t);if(rc){tx_end(&t);return rc;}
    unsigned off=layouts[v->flavor].label;
    if(v->flavor==SYSV_COHERENT&&!(n==6&&(same(label,"noname",6)||same(label,"xxxxx ",6)))){tx_end(&t);return IFS_FS_UNSUPPORTED;}
    zero(t.sb+off,6);copy(t.sb+off,label,n);
    rc=tx_commit(&t);tx_end(&t);return rc;
}
static int sync_impl(void *handle)
{
    Volume *v=mounted(handle);if(!v)return IFS_FS_INVALID;
    return (v->host.capabilities&IFS_FS_HOST_READ_ONLY)?IFS_FS_OK:flush(v);
}
typedef struct {uint32_t logical,old;} RelocBlock;
typedef struct {unsigned kind;uint64_t revision;uint32_t id,size,blocks,start;unsigned done;RelocBlock entries[];} Plan;
static int plan_node(Volume *v,Node node,void **out,const uint8_t *free_map)
{
    *out=NULL;int rc;
    if(node.type!=IFS_FS_ENTRY_FILE)return IFS_FS_UNSUPPORTED;
    Entry e={.node=node};
    uint64_t logical=(e.node.tree.bytes+v->block-1)/v->block;
    uint32_t count=0,start=0;unsigned fragmented=0;
    for(uint64_t i=0;i<logical;){
        uint32_t b;uint64_t span;rc=physical_run(v,&e.node.tree,i,&b,&span);if(rc)return rc;
        if(b){if(!count)start=b;else if(b!=start+count)fragmented=1;count++;}
        i+=span;
    }
    if(fragmented){
        start=0;uint32_t run=0;
        for(uint32_t b=v->first;b<v->blocks;b++){
            if(!(free_map[b/8]&(1u<<(b%8))))run=0;else if(++run==count){start=b+1-run;break;}
        }
        if(!start)return IFS_FS_NO_SPACE;
    }
    if(count>(SIZE_MAX-sizeof(Plan))/(sizeof(RelocBlock)+v->block))return IFS_FS_NO_MEMORY;
    Plan *p=v->host.allocate(v->host.context,sizeof(*p)+(size_t)count*(sizeof(RelocBlock)+v->block));
    if(!p)return IFS_FS_NO_MEMORY;
    *p=(Plan){.revision=v->revision,.id=e.node.id,.size=(uint32_t)e.node.tree.bytes,
      .blocks=count,.start=start,.done=!fragmented};
    uint8_t *data=(uint8_t*)(p->entries+count);uint32_t rank=0;
    for(uint64_t i=0;i<logical;){
        uint32_t b;uint64_t span;rc=physical_run(v,&e.node.tree,i,&b,&span);if(rc)break;
        if(b){
            if(rank>=count){rc=IFS_FS_CORRUPT;break;}
            p->entries[rank]=(RelocBlock){(uint32_t)i,b};
            uint64_t n=p->size-i*v->block;if(n>v->block)n=v->block;
            uint8_t *dest=data+(size_t)rank*v->block;zero(dest,v->block);
            rc=rd(v,(uint64_t)b*v->block,dest,(uint32_t)n);if(rc)break;
            rank++;
        }
        i+=span;
    }
    if(rc||rank!=count){v->host.release(v->host.context,p);return rc?rc:IFS_FS_CORRUPT;}
    v->plan=p;*out=p;return IFS_FS_OK;
}
/* Reserve all contiguous data blocks before building the indirect tree.
 * The ordinary allocator may use other free blocks for pointer metadata,
 * but cannot consume a reserved destination data block. */
static int tx_reloc_pointer(Tx *t,uint8_t *raw,uint64_t logical,uint32_t target)
{
    Volume *v=t->v;uint32_t fan=v->block/4;unsigned depth=0,idx;uint64_t span=1;
    if(logical<10)idx=(unsigned)logical;
    else{
        logical-=10;
        for(depth=1;depth<=3;depth++){span*=fan;if(logical<span)break;logical-=span;}
        if(depth>3)return IFS_FS_NO_SPACE;
        idx=9+depth;
    }
    uint8_t *field=raw+12+3*idx;
    if(!depth){p24(field,target,v->be);return IFS_FS_OK;}
    uint32_t b=u24(field,v->be);int rc;
    if(!b){rc=tx_allocate(t,&b);if(rc)return rc;p24(field,b,v->be);}
    for(unsigned level=0;level<depth;level++){
        uint8_t *p;rc=tx_get(t,b,&p);if(rc)return rc;
        span/=fan;unsigned j=(unsigned)(logical/span);logical%=span;field=p+4*j;
        if(level+1==depth){p32(field,target,v->be);return IFS_FS_OK;}
        b=u32(field,v->be);
        if(!b){rc=tx_allocate(t,&b);if(rc)return rc;p32(field,b,v->be);}
    }
    return IFS_FS_CORRUPT;
}
static int execute_one_impl(void *handle,void *plan,uint64_t *moved)
{
    if(!moved)return IFS_FS_INVALID;
    *moved=0;Volume *v=mounted(handle);
    if(!v||!plan||v->plan!=plan)return IFS_FS_INVALID;
    if(v->host.capabilities&IFS_FS_HOST_READ_ONLY)return IFS_FS_ACCESS;
    Plan *p=plan;if(p->revision!=v->revision)return IFS_FS_BUSY;
    if(p->done)return IFS_FS_OK;
    Tx t;int rc=tx_begin(v,&t);if(rc){tx_end(&t);return rc;}
    uint8_t *raw;rc=tx_raw_inode(&t,p->id,&raw);
    if(!rc)for(uint32_t i=0;i<p->blocks;i++){
        uint32_t b=p->start+i;
        if(b>=v->blocks||!free_zone(v,b)){rc=IFS_FS_BUSY;break;}
        t.free[b/8]&=(uint8_t)~(1u<<(b%8));
    }
    uint8_t *proof=(uint8_t*)(p->entries+p->blocks);uint64_t total=0;
    if(!rc)for(uint32_t i=0;i<p->blocks;i++){
        uint32_t b=p->start+i,logical=p->entries[i].logical,old;
        rc=tx_pointer(&t,raw,logical,0,&old);if(rc)break;
        if(old!=p->entries[i].old||!old){rc=IFS_FS_CORRUPT;break;}
        uint8_t *data;rc=tx_get(&t,b,&data);if(rc)break;
        copy(data,proof+(size_t)i*v->block,v->block);
        rc=tx_reloc_pointer(&t,raw,logical,b);if(rc)break;
        t.free[old/8]|=(uint8_t)(1u<<(old%8));
        uint64_t n=p->size-(uint64_t)logical*v->block;if(n>v->block)n=v->block;
        total+=n;
    }
    if(!rc)rc=tx_commit(&t);
    if(!rc){p->revision=v->revision;p->done=1;*moved=total;}
    tx_end(&t);return rc;
}
static int verify_one_impl(void *handle,void *plan)
{
    Volume *v=mounted(handle);if(!v||!plan||v->plan!=plan)return IFS_FS_INVALID;
    Plan *p=plan;if(!p->done||p->revision!=v->revision)return IFS_FS_BUSY;
    Node n;int rc=inode(v,p->id,&n);if(rc)return rc;
    if(n.tree.bytes!=p->size)return IFS_FS_CORRUPT;
    uint8_t data[MAX_BLOCK];const uint8_t *proof=(const uint8_t*)(p->entries+p->blocks);
    uint64_t logical=(n.tree.bytes+v->block-1)/v->block;uint32_t rank=0;
    for(uint64_t i=0;i<logical;){
        uint32_t b;uint64_t span;rc=physical_run(v,&n.tree,i,&b,&span);if(rc)return rc;
        if(b){
            if(rank>=p->blocks||p->entries[rank].logical!=i||b!=p->start+rank)return IFS_FS_CORRUPT;
            uint64_t len=p->size-i*v->block;if(len>v->block)len=v->block;
            rc=rd(v,(uint64_t)b*v->block,data,(uint32_t)len);if(rc)return rc;
            if(!same(data,proof+(size_t)rank*v->block,(size_t)len))return IFS_FS_CORRUPT;
            rank++;
        }else if(rank<p->blocks&&p->entries[rank].logical<i+span)return IFS_FS_CORRUPT;
        i+=span;
    }
    return rank==p->blocks?IFS_FS_OK:IFS_FS_CORRUPT;
}
typedef struct {unsigned kind,count,done;uint64_t revision;Plan *files[];} VolumePlan;
static void free_volume_plan(Volume *v,VolumePlan *p)
{
    for(unsigned i=0;i<p->count;i++)v->host.release(v->host.context,p->files[i]);
    v->host.release(v->host.context,p);
}
static int plan_impl(void *handle,const char *path,uint32_t policy,void **out)
{
    if(!out)return IFS_FS_INVALID;
    *out=NULL;Volume *v=mounted(handle);if(!v||!path||policy)return IFS_FS_INVALID;
    if(v->plan)return IFS_FS_BUSY;
    if(v->bitmap_unknown)return IFS_FS_UNSUPPORTED;
    int rc=scan_ownership(v,1);if(rc)return rc;
    if(path[0]!='/'||path[1]){
        Entry e;rc=resolve(v,path,&e);if(rc)return rc;
        return plan_node(v,e.node,out,v->free_map);
    }
    rc=check_namespace(v);if(rc)return rc;
    if(v->recovery)return IFS_FS_BUSY;
    VolumePlan *p=v->host.allocate(v->host.context,sizeof(*p)+(size_t)v->inodes*sizeof(Plan*));
    size_t bytes=(v->blocks+7u)/8;
    uint8_t *free_map=v->host.allocate(v->host.context,bytes);
    if(!p||!free_map){
        if(p)v->host.release(v->host.context,p);
        if(free_map)v->host.release(v->host.context,free_map);
        return IFS_FS_NO_MEMORY;
    }
    zero(p,sizeof(*p));p->kind=1;p->revision=v->revision;copy(free_map,v->free_map,bytes);
    /* Enumerate unique inodes, not paths; hardlinked data is relocated once. */
    for(uint32_t id=3;id<=v->inodes;id++){
        if(cancel(v)){rc=IFS_FS_BUSY;break;}
        uint8_t raw[INODE];rc=rd(v,inode_at(v,id),raw,INODE);if(rc)break;
        if((u16(raw,v->be)&0170000u)!=0100000u)continue;
        Node node;rc=inode(v,id,&node);if(rc)break;
        void *one=NULL;rc=plan_node(v,node,&one,free_map);if(rc)break;
        Plan *file=one;v->plan=NULL;
        if(file->done){v->host.release(v->host.context,file);continue;}
        p->files[p->count++]=file;
        for(uint32_t k=0;k<file->blocks;k++){
            uint32_t b=file->entries[k].old;free_map[b/8]|=(uint8_t)(1u<<(b%8));
            b=file->start+k;free_map[b/8]&=(uint8_t)~(1u<<(b%8));
        }
    }
    v->host.release(v->host.context,free_map);
    if(rc){free_volume_plan(v,p);return rc;}
    v->plan=p;*out=p;return IFS_FS_OK;
}
static int execute_impl(void *handle,void *plan,uint64_t *moved)
{
    if(!moved)return IFS_FS_INVALID;
    *moved=0;Volume *v=mounted(handle);if(!v||!plan||v->plan!=plan)return IFS_FS_INVALID;
    if(!*(const unsigned*)plan)return execute_one_impl(handle,plan,moved);
    VolumePlan *p=plan;if(p->revision!=v->revision)return IFS_FS_BUSY;
    if(v->host.capabilities&IFS_FS_HOST_READ_ONLY)return IFS_FS_ACCESS;
    while(p->done<p->count){
        Plan *one=p->files[p->done];one->revision=v->revision;v->plan=one;
        uint64_t n=0;int rc=execute_one_impl(handle,one,&n);
        if(!rc)rc=verify_one_impl(handle,one);
        v->plan=p;p->revision=v->revision;*moved+=n;
        if(rc)return rc;
        p->done++;
    }
    return IFS_FS_OK;
}
static int verify_impl(void *handle,void *plan)
{
    Volume *v=mounted(handle);if(!v||!plan||v->plan!=plan)return IFS_FS_INVALID;
    if(!*(const unsigned*)plan)return verify_one_impl(handle,plan);
    VolumePlan *p=plan;if(p->revision!=v->revision||p->done!=p->count)return IFS_FS_BUSY;
    for(unsigned i=0;i<p->count;i++){
        Plan *one=p->files[i];one->revision=v->revision;v->plan=one;
        int rc=verify_one_impl(handle,one);v->plan=p;if(rc)return rc;
    }
    return check_namespace(v);
}
static void release_plan(void *handle,void *plan)
{
    if(!enter())return;
    for(unsigned i=0;i<SLOTS;i++)if(slots[i].token==(uintptr_t)handle&&plan&&slots[i].plan==plan){
        slots[i].plan=NULL;
        if(*(const unsigned*)plan)free_volume_plan(&slots[i],plan);
        else slots[i].host.release(slots[i].host.context,plan);
        break;
    }
    leave(IFS_FS_OK);
}
/* Explicit repair only: recover a complete, internally consistent inode
 * and namespace graph after an interrupted allocator publication. Never
 * choose a winner for duplicate blocks, orphaned names or broken links. */
/* Reconnect regular inodes under lost+found (or root) and uniquely
 * owned acyclic directory subtrees under root. Repair dotdot from the
 * independently established parent graph. No inode is erased. Stage
 * all changes before the original native dirty-state transaction. */
static void recovery_name(char name[14],uint32_t id,uint32_t suffix)
{
    name[0]='#';
    for(unsigned j=0;j<5;j++){name[5-j]=(char)('0'+id%10u);id/=10u;}
    name[6]='.';
    for(unsigned j=0;j<5;j++){name[11-j]=(char)('0'+suffix%10u);suffix/=10u;}
    name[12]=0;
}
static int repair_impl(void *handle,uint32_t flags,uint64_t *repairs)
{
    if(!repairs||flags)return IFS_FS_INVALID;
    *repairs=0;Volume *v=mounted(handle);if(!v)return IFS_FS_INVALID;
    if(v->host.capabilities&IFS_FS_HOST_READ_ONLY)return IFS_FS_ACCESS;
    if(!v->recovery){uint64_t errors;return check_impl(handle,0,&errors);}
    int rc=scan_ownership(v,1);if(rc)return rc;
    size_t count=(size_t)v->inodes+1,bytes=count*sizeof(uint16_t);
    uint16_t *counts=v->host.allocate(v->host.context,bytes);
    uint8_t *orphans=v->host.allocate(v->host.context,count);
    uint32_t *parent_fix=v->host.allocate(v->host.context,count*sizeof(*parent_fix));
    if(!counts||!orphans||!parent_fix){
        if(counts)v->host.release(v->host.context,counts);
        if(orphans)v->host.release(v->host.context,orphans);
        if(parent_fix)v->host.release(v->host.context,parent_fix);
        return IFS_FS_NO_MEMORY;
    }
    zero(counts,bytes);zero(orphans,count);zero(parent_fix,count*sizeof(*parent_fix));
    Tx t={.v=v};
    rc=namespace_graph(v,1,counts,orphans,parent_fix);if(rc)goto done;
    const Layout *l=&layouts[v->flavor];
    rc=rd(v,v->super_at,t.sb,l->bytes);if(rc)goto done;
    t.free=v->host.allocate(v->host.context,(v->blocks+7u)/8);
    if(!t.free){rc=IFS_FS_NO_MEMORY;goto done;}
    copy(t.free,v->free_map,(v->blocks+7u)/8);
    /* The transaction reads a dirty or damaged original superblock.
     * Its staged final image must carry the original format's clean state. */
    if(v->flavor<=SYSV_R4)p32(t.sb+l->dirty,v->r4?SYSV_OK-u32(t.sb+l->time,v->be):SYSV_BAD,v->be);
    else t.sb[l->dirty]=(uint8_t)(xenix_clean_byte(v->flavor)?0x46:0);
    uint64_t corrected=0;
    for(uint32_t id=2;!rc&&id<=v->inodes;id++){
        if(cancel(v)){rc=IFS_FS_BUSY;break;}
        if(!counts[id])continue;
        uint8_t stored[INODE];rc=rd(v,inode_at(v,id),stored,INODE);if(rc)break;
        if(u16(stored+2,v->be)!=counts[id]){
            uint8_t *raw;rc=tx_raw_inode(&t,id,&raw);if(rc)break;
            p16(raw+2,counts[id],v->be);corrected++;
        }
        if(parent_fix[id]){
            Node node;uint64_t offset;uint32_t old_parent;uint8_t *raw;
            rc=inode(v,id,&node);
            if(!rc)rc=dir_slot(v,&node,"..",2,&offset,&old_parent);
            if(!rc&&!old_parent)rc=IFS_FS_CORRUPT;
            if(!rc)rc=tx_raw_inode(&t,id,&raw);
            if(!rc)rc=tx_dent(&t,raw,offset,parent_fix[id],"..",2);
            if(!rc)rc=touch(v,raw,6);
            if(rc)break;
            corrected++;
        }
        if(!orphans[id])continue;
        Node destination={0};uint8_t *dir;
        if(orphans[id]==2)rc=inode(v,2,&destination);
        else{
            Entry entry;
            rc=resolve(v,"/lost+found",&entry);
            if(rc==IFS_FS_OK&&entry.node.type==IFS_FS_ENTRY_DIRECTORY)destination=entry.node;
            else if(rc==IFS_FS_NOT_FOUND||rc==IFS_FS_OK)rc=inode(v,2,&destination);
        }
        if(rc)break;
        rc=tx_raw_inode(&t,destination.id,&dir);if(rc)break;
        /* Append to the staged directory, not a reused slot found in
         * the old directory. Generated names are unique per inode.
         * Existing names are checked before choosing the suffix. */
        char name[14];uint64_t unused;uint32_t existing=0;
        for(uint32_t suffix=0;suffix<100000u;suffix++){
            recovery_name(name,id,suffix);
            rc=dir_slot(v,&destination,name,12,&unused,&existing);if(rc||!existing)break;
        }
        if(rc)break;
        if(existing){rc=IFS_FS_NO_SPACE;break;}
        uint32_t at=u32(dir+8,v->be);
        if(at/DIRENT>=MAX_DIR_ENTRIES){rc=IFS_FS_NO_SPACE;break;}
        rc=tx_dent(&t,dir,at,id,name,12);
        if(!rc)rc=touch(v,dir,6);
        if(!rc)corrected++;
    }
    if(!rc)rc=tx_commit(&t);
    if(!rc){v->recovery=0;*repairs=1+corrected;}
done:
    tx_end(&t);
    v->host.release(v->host.context,parent_fix);
    v->host.release(v->host.context,orphans);
    v->host.release(v->host.context,counts);
    return rc;
}
/* The classic inode stores three unsigned seconds-since-epoch values.
 * ctime is the inode change time, not a separate birth-time field. */
static int time_seconds(int64_t ns,uint32_t *seconds)
{
    if(ns<0||(uint64_t)ns/UINT64_C(1000000000)>UINT32_MAX)return IFS_FS_INVALID;
    *seconds=(uint32_t)(ns/INT64_C(1000000000));return IFS_FS_OK;
}
static int device_set_impl(void *handle,const char *path,const char *key,
                           const void *data,uint32_t bytes,uint32_t flags)
{
    Volume *v=mounted(handle);if(!v||!key||!data||bytes!=sizeof(IfsFsDeviceNumberV2)||flags)return IFS_FS_INVALID;
    if(!same_string(key,IFS_FS_DEVICE_PROPERTY))return IFS_FS_NOT_FOUND;
    Entry e;int rc=resolve(v,path,&e);if(rc)return rc;
    if(e.node.type!=IFS_FS_ENTRY_CHAR_DEVICE&&e.node.type!=IFS_FS_ENTRY_BLOCK_DEVICE)return IFS_FS_UNSUPPORTED;
    IfsFsDeviceNumberV2 dev;copy(&dev,data,sizeof(dev));
    if(dev.major_number>255||dev.minor_number>255)return IFS_FS_INVALID;
    Tx t;rc=tx_begin(v,&t);if(rc){tx_end(&t);return rc;}
    uint8_t *raw;rc=tx_raw_inode(&t,e.node.id,&raw);
    if(!rc){p24(raw+12,(dev.major_number<<8)|dev.minor_number,v->be);rc=touch(v,raw,4);}
    if(!rc)rc=tx_commit(&t);
    tx_end(&t);return rc;
}
static int set_metadata_impl(void *handle,const char *path,const IfsFsMetadataV2 *m)
{
    Volume *v=mounted(handle);if(!v||!m||m->structure_bytes<sizeof(*m)||!m->mask||
        (m->mask&~(IFS_FS_META_SET_MODE|IFS_FS_META_SET_TIMES)))return IFS_FS_INVALID;
    Entry e;int rc=resolve(v,path,&e);if(rc)return rc;
    uint32_t atime=0,mtime=0,ctime=0;
    if(m->mask&IFS_FS_META_SET_MODE){
        if((m->mode&0170000u)!=(e.node.mode&0170000u)||m->mode>UINT16_MAX||
           m->owner>UINT16_MAX||m->group>UINT16_MAX||m->attributes)return IFS_FS_UNSUPPORTED;
    }
    if(m->mask&IFS_FS_META_SET_TIMES){
        if(m->created_ns)return IFS_FS_UNSUPPORTED;
        rc=time_seconds(m->accessed_ns,&atime);
        if(!rc)rc=time_seconds(m->modified_ns,&mtime);
        if(!rc)rc=time_seconds(m->changed_ns,&ctime);
        if(rc)return rc;
    }
    Tx t;rc=tx_begin(v,&t);if(rc){tx_end(&t);return rc;}
    uint8_t *raw;rc=tx_raw_inode(&t,e.node.id,&raw);
    if(!rc){
        if(m->mask&IFS_FS_META_SET_MODE){
            p16(raw,m->mode,v->be);p16(raw+4,m->owner,v->be);p16(raw+6,m->group,v->be);
        }
        if(m->mask&IFS_FS_META_SET_TIMES){
            p32(raw+52,atime,v->be);p32(raw+56,mtime,v->be);p32(raw+60,ctime,v->be);
        }
        rc=tx_commit(&t);
    }
    tx_end(&t);return rc;
}
/* The Common V2 options blob is bounded and deliberately text-exact;
 * no locale-dependent number parser or hidden global configuration. */
static int sco_cluster_option(const IfsFsHostRuntimeV2 *h,uint32_t *cluster)
{
    const void *data=NULL;uint32_t bytes=0;
    int rc=ifs_fs_host_options_v2(h,"sysv",&data,&bytes);
    if(rc==IFS_FS_NOT_FOUND){*cluster=16;return IFS_FS_OK;}
    if(rc)return rc;
    static const char prefix[]="sco-cluster=";
    if(bytes<sizeof(prefix)||!same(data,prefix,sizeof(prefix)-1))return IFS_FS_INVALID;
    const uint8_t *p=data;
    if(bytes==sizeof(prefix)&&
       (p[sizeof(prefix)-1]=='1'||p[sizeof(prefix)-1]=='2'||
        p[sizeof(prefix)-1]=='4'||p[sizeof(prefix)-1]=='8')){
        *cluster=p[sizeof(prefix)-1]-'0';return IFS_FS_OK;
    }
    if(bytes==sizeof(prefix)+1&&same(p+sizeof(prefix)-1,"16",2)){
        *cluster=16;return IFS_FS_OK;
    }
    return IFS_FS_INVALID;
}
static int format_impl(const IfsFsHostRuntimeV2 *h,uint32_t variant,const char *label,uint32_t flags)
{
    if(!ifs_fs_host_v2_valid(h)||flags)return IFS_FS_INVALID;
    if(h->capabilities&IFS_FS_HOST_READ_ONLY)return IFS_FS_ACCESS;
    if(variant<1||variant>32)return IFS_FS_UNSUPPORTED;
    if(variant==19&&!pdp_s5_option(h))return IFS_FS_UNSUPPORTED;
    if(variant>=21&&variant<=22&&early_xenix_option(h)!=(int)(variant-21))return IFS_FS_UNSUPPORTED;
    /* Preserve existing 1..4 formatting selectors; 5..8 select 512-byte
     * blocks and 9..12 select 2048-byte blocks. Probe identity remains
     * the release/byte-order variant, with block size in volume info. */
    unsigned bitmap=variant==28||variant==29,isc_long=variant>=30;uint32_t cluster=16;
    if(bitmap){int rc=sco_cluster_option(h,&cluster);if(rc)return rc;}
    unsigned flavor,order,extended=variant==18||(variant>=23&&variant<=27)||variant==29;
    uint32_t block;
    if(variant<=12){block=variant<=4?1024u:variant<=8?512u:2048u;
        variant=(variant-1u)%4u+1u;flavor=variant>=3?SYSV_R4:SYSV_R2;order=(variant-1u)%2;}
    else if(variant<=15){block=512;flavor=variant==15?SYSV_COHERENT:SYSV_V7;order=variant==13?0:2;}
    else if(variant==19){block=512;flavor=SYSV_PDP_S5;order=2;}
    else if(variant==20){block=512;flavor=SYSV_XENIX_TANDY;order=1;}
    else if(variant>=21&&variant<=22){block=512;flavor=SYSV_XENIX_V7;order=variant-21;}
    else if(isc_long){block=256u<<(variant-29u);flavor=SYSV_R4;order=0;}
    else if(bitmap){block=1024;flavor=SYSV_R4;order=0;}
    else if(extended){
        /* 18 preserves the released 1KiB little-endian selector. The
         * remaining five ES51K geometries use the same native long
         * directory slot representation and classic R4 free chain. */
        block=variant==18||variant==25?1024:variant<=24?512:2048;
        flavor=SYSV_R4;order=variant==24||variant==25||variant==27;
    }
    else{block=1024;flavor=SYSV_XENIX;order=variant-16u;}
    
    if(h->volume_bytes%block||h->volume_bytes/block<32||h->volume_bytes/block>MAX_ZONES)return IFS_FS_INVALID;
    unsigned len=0;if(label)while(label[len]&&len<7)len++;
    if(len>6)return IFS_FS_INVALID;
    if(flavor==SYSV_COHERENT&&len&&!(len==6&&(same(label,"noname",6)||same(label,"xxxxx ",6))))return IFS_FS_UNSUPPORTED;
    for(unsigned i=0;i<SLOTS;i++)if(slots[i].token)return IFS_FS_BUSY;
    Volume v={.host=*h,.block=block,.blocks=(uint32_t)(h->volume_bytes/block),
        .be=order,.r4=flavor==SYSV_R4,.flavor=flavor,.extended=extended,.isc_long=isc_long,.super_at=flavor==SYSV_XENIX?1024:512};
    const Layout *l=&layouts[flavor];
    uint32_t inode_blocks=v.blocks/32;
    if(!inode_blocks)inode_blocks=1;
    uint32_t max_inode_blocks=inode_limit(&v)/(block/INODE);
    if(inode_blocks>max_inode_blocks)inode_blocks=max_inode_blocks;
    v.first=2+inode_blocks;v.inodes=inode_blocks*(block/INODE);
    uint32_t root_block=v.first;
    if(bitmap){
        uint32_t span=block*8u,per=block/4u;
        uint32_t count=(v.blocks-v.first+span-1u)/span,lists=(count+per-1u)/per;
        if(v.blocks-v.first<=count+lists)return IFS_FS_UNSUPPORTED;
        int brc=bitmap_setup(&v,count,lists);if(brc)return brc;
        /* Preserve the released one-list geometry: first map, all list
         * blocks, remaining maps, and then the root directory. */
        v.bitmap_block=v.first;v.bitmap_cluster=cluster;
        for(uint32_t i=0;i<lists;i++){
            v.bitmap_lists[i]=v.first+1u+i;
            brc=bitmap_reserve(&v,v.bitmap_lists[i]);if(brc){dispose(&v);return brc;}
        }
        for(uint32_t i=0;i<count;i++){
            v.bitmap_zones[i]=v.first+i+(i?lists:0u);
            brc=bitmap_reserve(&v,v.bitmap_zones[i]);if(brc){dispose(&v);return brc;}
        }
        root_block=v.first+count+lists;
    }
    v.free_map=h->allocate(h->context,(v.blocks+7u)/8);
    if(!v.free_map){dispose(&v);return IFS_FS_NO_MEMORY;}
    zero(v.free_map,(v.blocks+7u)/8);
    for(uint32_t b=root_block+1;b<v.blocks;b++)v.free_map[b/8]|=(uint8_t)(1u<<(b%8));
    uint8_t sb[1024],data[MAX_BLOCK];zero(sb,sizeof(sb));zero(data,sizeof(data));
    /* Remove a previous conventional SysV identity before creating
     * the larger Xenix superblock at its own native location. */
    int rc=wr(&v,512,sb,512);
    if(!rc)rc=wr(&v,v.super_at,sb,l->bytes);
    if(!rc)rc=flush(&v);
    for(uint32_t b=2;!rc&&b<v.first;b++){
        zero(data,v.block);
        if(b==2){
            /* Inode 1 is the reserved bad-block inode; root is inode 2. */
            p16(data,0100000u,v.be);p16(data+2,(v.flavor==SYSV_V7||v.flavor==SYSV_PDP_S5||v.flavor==SYSV_XENIX_V7||bitmap)?0:1,v.be);
            uint8_t *root=data+INODE;p16(root,0040755u,v.be);p16(root+2,2,v.be);
            p32(root+8,2*DIRENT,v.be);p24(root+12,root_block,v.be);
        }
        rc=wr(&v,(uint64_t)b*v.block,data,v.block);
    }
    if(!rc){
        zero(data,v.block);p16(data,2,v.be);data[2]='.';
        p16(data+DIRENT,2,v.be);data[DIRENT+2]='.';data[DIRENT+3]='.';
        rc=wr(&v,(uint64_t)root_block*v.block,data,v.block);
    }
    if(!rc&&bitmap){
        /* Emit one pointer per reserved list block in the superblock,
         * and one pointer per page in those list blocks. */
        uint32_t page=0,per=v.block/4u;
        p16(sb+8,65535,0);
        for(uint32_t i=0;!rc&&i<v.bitmap_list_count;i++){
            zero(data,v.block);
            for(uint32_t j=0;j<per&&page<v.bitmap_count;j++,page++)
                p32(data+j*4u,v.bitmap_zones[page],0);
            rc=wr(&v,(uint64_t)v.bitmap_lists[i]*v.block,data,v.block);
            p32(sb+12+i*4u,v.bitmap_lists[i],0);
        }
        p16(sb+424,1,0);p16(sb+426,400,0);
        p32(sb+452,v.bitmap_cluster,0);p32(sb+456,1,0);p32(sb+460,v.first,0);
        p32(sb+464,v.bitmap_block,0);p32(sb+468,v.bitmap_list_count,0);
    }
    if(!rc)rc=build_free(&v,sb);
    if(!rc)rc=flush(&v);
    if(!rc){
        p16(sb,v.first,v.be);p32(sb+l->fsize,v.blocks,v.be);
        unsigned n=v.inodes-2<100?v.inodes-2:100;
        p16(sb+l->ninode,n,v.be);
        for(unsigned i=0;i<n;i++)p16(sb+l->inodes+2*i,i+3,v.be);
        p16(sb+l->tinode,v.inodes-2,v.be);
        if(label)copy(sb+l->label,label,len);
        if(flavor==SYSV_COHERENT){if(!len)copy(sb+l->label,"noname",6);copy(sb+l->label+6,"nopack",6);}
        uint32_t now=v.r4?1000000000u:300000000u;
        p32(sb+l->time,now,v.be);
        if(flavor<=SYSV_R4){
            p32(sb+l->dirty,v.r4?UINT32_C(0x7c269d38)-now:UINT32_C(0xcb096f43),v.be);
            p32(sb+504,extended?SCO_EXT_MAGIC:MAGIC,v.be);p32(sb+508,(block==512?1u:block==1024?2u:3u)<<(isc_long?4:0),v.be);
        }else if(flavor==SYSV_XENIX){sb[l->dirty]=0x46;p32(sb+1016,XENIX_MAGIC,v.be);p32(sb+1020,2,v.be);}
        else if(flavor==SYSV_XENIX_TANDY){sb[l->dirty]=0x46;p32(sb+496,XENIX_MAGIC,v.be);p32(sb+500,1,v.be);}
        else if(flavor==SYSV_XENIX_V7)sb[l->dirty]=0x46;
        rc=wr(&v,v.super_at,sb,l->bytes);if(!rc)rc=flush(&v);
    }
    dispose(&v);return rc;
}
static int profile(IfsFsFormatProfileV2 *p)
{
    if(!p||p->structure_bytes<sizeof(*p))return IFS_FS_INVALID;
    *p=(IfsFsFormatProfileV2){.structure_bytes=sizeof(*p),
      .flags=IFS_FS_FORMAT_ACCEPTS_LABEL|IFS_FS_FORMAT_REQUIRE_CHECK,.format_variant=3,.probe_variant=3,
      .exact_block_bytes=1024,.layout=IFS_FS_LAYOUT_MULTI_EXTENT,.minimum_bytes=32768,
      .recommended_bytes=1048576,.maximum_bytes=(uint64_t)MAX_ZONES*1024};
    return IFS_FS_OK;
}
static const IfsFsFormatProfileOpsV2 format_profile={
 .header={2,sizeof(IfsFsFormatProfileOpsV2),IFS_FS_GROUP_FORMAT_PROFILE,0,IFS_FS_FORMAT_PROFILE_DEFAULT},.get_default=profile};
#endif
#define WRAP(name,args,call) static int name args{if(!enter())return IFS_FS_BUSY;return leave(call);}
WRAP(probe,(const IfsFsHostRuntimeV2 *h,uint32_t *v),probe_impl(h,v))
WRAP(device_get,(void *h,const char *p,const char *k,void *d,uint32_t c,uint32_t *n),device_get_impl(h,p,k,d,c,n))
WRAP(scrub,(void *h,uint32_t f,uint64_t *e),scrub_impl(h,f,e))
WRAP(mount,(const IfsFsHostRuntimeV2 *h,void **p,IfsFsVolumeInfoV2 *o),mount_impl(h,p,o))
WRAP(unmount,(void *p),unmount_impl(p))
WRAP(stat_path,(void *p,const char *s,IfsFsEntryV2 *o),stat_impl(p,s,o))
WRAP(list_path,(void *p,const char *s,uint32_t i,IfsFsEntryV2 *o),list_impl(p,s,i,o))
WRAP(read_path,(void *p,const char *s,uint64_t a,void *b,uint32_t n),read_impl(p,s,a,b,n))
WRAP(readlink_path,(void *p,const char *s,char *b,uint32_t c,uint32_t *n),readlink_impl(p,s,b,c,n))
WRAP(query,(void *p,IfsFsVolumeInfoV2 *o),query_impl(p,o))
WRAP(metadata,(void *p,const char *s,IfsFsMetadataV2 *o),metadata_impl(p,s,o))
WRAP(label_path,(void *p,char *s,uint32_t c,uint32_t *n),label_impl(p,s,c,n))
WRAP(check,(void *p,uint32_t f,uint64_t *e),check_impl(p,f,e))
WRAP(allocation,(void *p,uint64_t at,IfsFsAllocationRangeV2 *o,uint32_t c,uint32_t *n),allocation_impl(p,at,o,c,n))
WRAP(map,(void *p,const char *s,uint64_t f,IfsFsExtentV2 *o,uint32_t c,uint32_t *n),map_impl(p,s,f,o,c,n))
#ifndef IFS_BOOT_FIRMWARE
WRAP(format,(const IfsFsHostRuntimeV2 *h,uint32_t v,const char *l,uint32_t f),format_impl(h,v,l,f))
WRAP(write_path,(void *p,const char *s,uint64_t a,const void *b,uint32_t n),mutate_data(p,s,a,b,n,0))
WRAP(truncate_path,(void *p,const char *s,uint64_t a),mutate_data(p,s,a,NULL,0,1))
WRAP(create_path,(void *p,const char *s,uint32_t t),create_impl(p,s,t))
WRAP(remove_path,(void *p,const char *s),remove_impl(p,s))
WRAP(rename_path,(void *p,const char *s,const char *d),rename_impl(p,s,d))
WRAP(device_set,(void *h,const char *p,const char *k,const void *d,uint32_t n,uint32_t f),device_set_impl(h,p,k,d,n,f))
WRAP(set_metadata,(void *p,const char *s,const IfsFsMetadataV2 *m),set_metadata_impl(p,s,m))
WRAP(symlink_path,(void *p,const char *s,const char *t),symlink_impl(p,s,t))
WRAP(hardlink_path,(void *p,const char *s,const char *t),hardlink_impl(p,s,t))
WRAP(set_label,(void *p,const char *s),set_label_impl(p,s))
WRAP(sync_volume,(void *p),sync_impl(p))
WRAP(repair_volume,(void *p,uint32_t f,uint64_t *n),repair_impl(p,f,n))
WRAP(plan_file,(void *p,const char *s,uint32_t pol,void **o),plan_impl(p,s,pol,o))
WRAP(execute,(void *p,void *pl,uint64_t *m),execute_impl(p,pl,m))
WRAP(verify,(void *p,void *pl),verify_impl(p,pl))
#endif
static const IfsFsCoreOpsV2 core={
 .header={2,sizeof(core),IFS_FS_GROUP_CORE,0,IFS_FS_CORE_PROBE|IFS_FS_CORE_MOUNT|IFS_FS_CORE_STAT|IFS_FS_CORE_LIST|IFS_FS_CORE_READ
#ifndef IFS_BOOT_FIRMWARE
 |IFS_FS_CORE_WRITE|IFS_FS_CORE_CREATE|IFS_FS_CORE_REMOVE|IFS_FS_CORE_RENAME|IFS_FS_CORE_TRUNCATE
#endif
 },
 .probe=probe,.mount=mount,.unmount=unmount,.stat=stat_path,.directory_entry=list_path,.read=read_path
#ifndef IFS_BOOT_FIRMWARE
 ,.write=write_path,.truncate=truncate_path,.create=create_path,.remove=remove_path,.rename=rename_path
#endif
 };
static const IfsFsVolumeOpsV2 volume={.header={2,sizeof(volume),IFS_FS_GROUP_VOLUME,0,IFS_FS_VOLUME_QUERY|IFS_FS_VOLUME_LABEL_GET|IFS_FS_VOLUME_CHECK|IFS_FS_VOLUME_SCRUB
#ifndef IFS_BOOT_FIRMWARE
 |IFS_FS_VOLUME_FORMAT|IFS_FS_VOLUME_SYNC|IFS_FS_VOLUME_LABEL_SET|IFS_FS_VOLUME_REPAIR
#endif
 },.query=query,.label=label_path,.check=check,.scrub=scrub
#ifndef IFS_BOOT_FIRMWARE
 ,.format=format,.sync=sync_volume,.set_label=set_label,.repair=repair_volume
#endif
 };
static const IfsFsAllocationOpsV2 allocation_ops={.header={2,sizeof(allocation_ops),IFS_FS_GROUP_ALLOCATION,0,IFS_FS_ALLOCATION_MAP},.map=allocation};
static const IfsFsDefragOpsV2 defrag_ops={.header={2,sizeof(defrag_ops),IFS_FS_GROUP_DEFRAG,0,IFS_FS_DEFRAG_MAP
#ifndef IFS_BOOT_FIRMWARE
 |IFS_FS_DEFRAG_PLAN|IFS_FS_DEFRAG_EXECUTE|IFS_FS_DEFRAG_VERIFY|IFS_FS_DEFRAG_RECOVER
#endif
 },.map=map
#ifndef IFS_BOOT_FIRMWARE
 ,.plan=plan_file,.execute=execute,.verify=verify,.release_plan=release_plan,.recover=repair_volume
#endif
 };
static const IfsFsMetadataOpsV2 meta={.header={2,sizeof(meta),IFS_FS_GROUP_METADATA,0,IFS_FS_META_GET_MODE|IFS_FS_META_GET_TIMES|IFS_FS_META_READLINK|IFS_FS_META_GET_XATTR
#ifndef IFS_BOOT_FIRMWARE
 |IFS_FS_META_SYMLINK|IFS_FS_META_HARDLINK|IFS_FS_META_SET_MODE|IFS_FS_META_SET_TIMES|IFS_FS_META_SET_XATTR
#endif
 },.get=metadata,.get_xattr=device_get,.readlink=readlink_path
#ifndef IFS_BOOT_FIRMWARE
 ,.symlink=symlink_path,.hardlink=hardlink_path,.set=set_metadata,.set_xattr=device_set
#endif
 };
static const IfsFsGroupHeaderV2 *group(uint32_t id,uint32_t lo,uint32_t hi)
{if(lo>2||hi<2)return NULL;if(id==IFS_FS_GROUP_CORE)return &core.header;if(id==IFS_FS_GROUP_VOLUME)return &volume.header;if(id==IFS_FS_GROUP_METADATA)return &meta.header;if(id==IFS_FS_GROUP_ALLOCATION)return &allocation_ops.header;if(id==IFS_FS_GROUP_DEFRAG)return &defrag_ops.header;
#ifndef IFS_BOOT_FIRMWARE
 if(id==IFS_FS_GROUP_FORMAT_PROFILE)return &format_profile.header;
#endif
 return NULL;}
static const IfsFsModuleApiV2 api={.abi_version=2,.structure_bytes=sizeof(api),.format_id="sysv",
#ifdef IFS_BOOT_FIRMWARE
 .runtime_profiles=IFS_FS_PROFILE_FREESTANDING|IFS_FS_PROFILE_FIRMWARE,
#else
 .runtime_profiles=IFS_FS_PROFILE_HOSTED,
#endif
 .group_mask=IFS_FS_GROUP_BIT(IFS_FS_GROUP_CORE)|IFS_FS_GROUP_BIT(IFS_FS_GROUP_VOLUME)|IFS_FS_GROUP_BIT(IFS_FS_GROUP_METADATA)|IFS_FS_GROUP_BIT(IFS_FS_GROUP_ALLOCATION)|IFS_FS_GROUP_BIT(IFS_FS_GROUP_DEFRAG)
#ifndef IFS_BOOT_FIRMWARE
 |IFS_FS_GROUP_BIT(IFS_FS_GROUP_FORMAT_PROFILE)
#endif
 ,.query_group=group};
__attribute__((visibility("default")))const IfsFsModuleApiV2 *infiltrator_filesystem_api_v2(void){return &api;}
