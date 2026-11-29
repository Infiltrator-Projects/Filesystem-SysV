/* SPDX-License-Identifier: GPL-3.0-or-later
 * Forensic read-only extractor for original ISC installation media.
 * No part of this tool is linked into the production filesystem.
 * Only bounded original inode extents and plausible COFF file
 * headers are copied to the disposable evidence directory. */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t u16(const unsigned char *p){return p[0]|(uint32_t)p[1]<<8;}
static uint32_t u24(const unsigned char *p){return u16(p)|(uint32_t)p[2]<<16;}
static uint32_t u32(const unsigned char *p){return u16(p)|u16(p+2)<<16;}
static int has(const unsigned char *p,size_t n,const char *needle)
{
    size_t l=strlen(needle);
    for(size_t i=0;i+l<=n;i++)if(!memcmp(p+i,needle,l))return 1;
    return 0;
}
static void save(const char *prefix,unsigned id,const unsigned char *p,size_t n)
{
    char out[512];int len=snprintf(out,sizeof out,"%s-%u.bin",prefix,id);
    if(len<0||(size_t)len>=sizeof out)return;
    FILE *f=fopen(out,"wb");if(!f)return;
    if(fwrite(p,1,n,f)!=n)fprintf(stderr,"short evidence write\n");
    fclose(f);
}
static uint32_t zone(const unsigned char *p,uint32_t blocks,uint32_t b,uint32_t first,
                     const unsigned char *ino,uint32_t i)
{
    if(i<10)return u24(ino+12+3*i);
    i-=10;uint32_t fan=b/4,span=fan;
    unsigned depth=1;
    while(depth<3&&i>=span){i-=span;span*=fan;depth++;}
    if(i>=span)return 0;
    uint32_t z=u24(ino+12+3*(9+depth));
    while(depth--){
        if(z<first||z>=blocks)return 0;
        span/=fan;z=u32(p+(size_t)z*b+(i/span)*4);i%=span;
    }
    return z;
}
static void fs(const unsigned char *p,size_t n,const char *prefix,size_t base)
{
    const unsigned char *sb=p+512;
    uint32_t first=u16(sb),blocks=u32(sb+4),type=u32(sb+508);
    unsigned long_names=type==0x10||type==0x20||type==0x30;
    if(long_names)type>>=4;
    if(type<1||type>3)return;
    uint32_t b=256u<<type;
    if(first<3||first>=blocks||blocks>n/b||(first-2)>65535u/(b/64))return;
    printf("ISC filesystem base=%zu magic=%08x type=%u first=%u blocks=%u S5L=%u\n",base,u32(sb+504),u32(sb+508),first,blocks,long_names);
    unsigned dirs=0;
    /* Locate the original installed utility and header names from
     * directory records before extracting the associated inode. */
    unsigned char selected[65536]={0};
    if(n<=2u*1024u*1024u&&!long_names)for(uint32_t id=2;id<=(first-2)*b/64;id++){
        const unsigned char *ino=p+2*b+(id-1)*64;
        uint32_t len=u32(ino+8);
        if((u16(ino)&0170000u)!=0040000u||len>n)continue;
        for(uint32_t off=0;off+16<=len;off+=16){
            uint32_t z=zone(p,blocks,b,first,ino,off/b);
            if(z<first||z>=blocks)break;
            const unsigned char *d=p+(size_t)z*b+off%b;uint32_t child=u16(d);
            char name[15];memcpy(name,d+2,14);name[14]=0;
            if(!child)continue;
            if(id==131||id==359||id==355||strstr(name,".lzw")||strstr(name,"fromlzw")||strstr(name,"tolzw")||
               strstr(name,"dir.h")||strstr(name,"filsys")||strstr(name,"s5l")){
                selected[child]=1;
                if(id==131||id==359||id==355||strstr(name,"dir.h")||strstr(name,"fromlzw")||strstr(name,"mkfs")||
                   strstr(name,"fsdb")||strstr(name,"filsys")||strstr(name,"s5l"))
                    printf("ISC targeted entry %u %s parent=%u\n",child,name,id);
            }
        }
    }
    for(uint32_t id=1;id<=(first-2)*b/64;id++){
        const unsigned char *ino=p+2*b+(id-1)*64;
        uint32_t mode=u16(ino)&0170000u,len=u32(ino+8);
        if(mode!=0100000u&&mode!=0040000u)continue;
        if(!len||len>n||len>8u*1024u*1024u)continue;
        unsigned char *data=calloc(1,len);if(!data)return;
        int ok=1;
        for(uint32_t off=0;off<len;off+=b){
            uint32_t z=zone(p,blocks,b,first,ino,off/b),take=len-off;
            if(take>b)take=b;
            if(z<first||z>=blocks){ok=0;break;}
            memcpy(data+off,p+(size_t)z*b,take);
        }
        if(ok&&mode==0040000u&&!long_names&&n<=2u*1024u*1024u){
            for(uint32_t off=0;off+16<=len;off+=16){
                uint32_t child=u16(data+off);
                if(child)printf("ISC floppy entry parent=%u inode=%u name=%.14s\n",id,child,data+off+2);
            }
        }
        if(ok&&mode==0100000u&&selected[id]){
            save(prefix,id,data,len);
            printf("ISC targeted inode %u size=%u prefix=",id,len);
            for(unsigned k=0;k<len&&k<24;k++)printf("%02x",data[k]);
            puts("");
        }
        if(ok&&mode==0100000u&&n<=2u*1024u*1024u&&len>3&&
           data[0]==0x1f&&(data[1]==0x9d||data[1]==0x8b)){
            printf("ISC compressed inode %u size=%u magic=%04x\n",id,len,u16(data));
            save(prefix,id,data,len);
        }
        if(ok&&(has(data,len,"s5l")||has(data,len,"S5L")||has(data,len,"S51K"))){
            printf("ISC inode %u mode=%o size=%u signature=%04x\n",id,mode,len,u16(data));
            save(prefix,id,data,len);
        }
        if(ok&&mode==0040000u&&(id==2||(long_names&&dirs<12))){
            unsigned limit=long_names?1024:128;
            printf("ISC directory inode=%u size=%u first %u bytes:\n",id,len,limit);
            for(unsigned j=0;j<len&&j<limit;j++){
                if(j%32==0)printf("%04x: ",j);
                printf("%02x",data[j]);if(j%32==31||j+1==len||j+1==limit)puts("");
            }
            dirs++;
        }
        free(data);
    }
}
int main(int argc,char **argv)
{
    if(argc!=3)return 1;
    int fd=open(argv[1],O_RDONLY);if(fd<0)return 1;
    struct stat st;if(fstat(fd,&st)||st.st_size<1024||
       (uint64_t)st.st_size>UINT64_C(1200)*1024*1024){close(fd);return 1;}
    size_t n=(size_t)st.st_size;
    const unsigned char *p=mmap(NULL,n,PROT_READ,MAP_PRIVATE,fd,0);
    close(fd);if(p==MAP_FAILED)return 1;
    for(size_t i=0;i+1024<=n;i+=512){
        uint32_t magic=u32(p+i+1016);
        if((magic&0xffffff00u)==0xfd187e00u)fs(p+i,n-i,argv[2],i);
    }
    if(n>64u*1024u*1024u){munmap((void*)p,n);return 0;}
    /* Original boot media may carry uncompressed i386 COFF images
     * outside the filesystem. Check the header and bounded sections. */
    for(size_t i=0;i+20<n;i+=512){
        const unsigned char *q=p+i;
        if(u16(q)!=0x14c)continue;
        uint32_t sections=u16(q+2),sym=u32(q+8),count=u32(q+12),opt=u16(q+16);
        if(!sections||sections>32||opt>256||20+opt+sections*40>n-i)continue;
        size_t len=20+opt+sections*40;
        for(unsigned j=0;j<sections;j++){
            const unsigned char *h=q+20+opt+j*40;
            uint32_t off=u32(h+20),size=u32(h+16);
            if(off&&off<=n-i&&size<=n-i-off&&off+size>len)len=off+size;
        }
        if(sym&&sym<n-i&&count<100000&&count*18u<n-i-sym){
            size_t e=sym+count*18u;
            if(e+4<=n-i&&u32(q+e)<=n-i-e&&e+u32(q+e)>len)len=e+u32(q+e);
        }
        if(has(q,len,"s5l")||has(q,len,"S5L")){
            printf("ISC COFF candidate offset=%zu size=%zu sections=%u symbols=%u\n",i,len,sections,count);
            save(argv[2],1000000u+(unsigned)i,q,len);
        }
    }
    munmap((void*)p,n);return 0;
}
