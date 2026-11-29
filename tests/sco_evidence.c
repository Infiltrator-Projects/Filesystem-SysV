/* SPDX-License-Identifier: GPL-3.0-or-later
 * Read-only format evidence collector. Never linked into the provider.
 * Candidate superblocks are identified by the documented SCO signature
 * at byte 504, then reported verbatim along with referenced data blocks.
 * This is evidence collection, not filesystem qualification. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t le32(const unsigned char *p)
{return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static void dump(const unsigned char *p,size_t n)
{
    for(size_t i=0;i<n;i++){
        if(i%32==0)printf("%04zx: ",i);
        printf("%02x",p[i]);
        if(i%32==31||i+1==n)puts("");
    }
}
static unsigned char owned[65536];
static unsigned bad;
static void walk(const unsigned char *p,uint32_t blocks,uint32_t block,uint32_t first,uint32_t z,unsigned depth)
{
    if(!z)return;
    if(z<first||z>=blocks||owned[z]){bad++;return;}
    owned[z]=1;
    if(depth)for(unsigned i=0;i<block/4;i++)
        walk(p,blocks,block,first,le32(p+(size_t)z*block+i*4),depth-1);
}
static void compare(const unsigned char *p,const unsigned char *sb,uint32_t blocks,uint32_t block)
{
    uint32_t first=le32(sb)&65535u, list=le32(sb+12), map=le32(sb+464),cl=le32(sb+452);
    if(blocks>65536||first<3||first>=blocks||list>=blocks||map>=blocks||!cl)return;
    for(uint32_t z=0;z<blocks;z++)owned[z]=z<first;
    bad=0;
    for(uint32_t id=1;id<=(first-2)*block/64;id++){
        const unsigned char *ino=p+2*block+(id-1)*64;
        unsigned mode=(ino[0]|ino[1]<<8)&0170000u;
        if(mode!=0100000u&&mode!=0040000u&&mode!=0120000u)continue;
        printf("inode %u mode=%o links=%u size=%u first=%u\n",id,mode,ino[2]|ino[3]<<8,le32(ino+8),le32(ino+12)&0xffffffu);
        for(unsigned i=0;i<13;i++)walk(p,blocks,block,first,le32(ino+12+3*i)&0xffffffu,i<10?0:i-9);
    }
    owned[list]=owned[map]=1;
    printf("bitmap comparison: duplicate/invalid claims=%u list=%u map=%u cluster=%u\n",bad,list,map,cl);
    for(unsigned origin=0;origin<=first+2;origin++){
        unsigned marked=0,conflicts=0,missing=0;
        for(uint32_t z=first;z<blocks;z++){
            uint32_t bit=z>=origin?z-origin:UINT32_MAX;
            unsigned freebit=bit<block*8u&&((p[(size_t)map*block+bit/8]>>(bit%8))&1);
            if(freebit)marked++;
            if(freebit&&owned[z])conflicts++;
            if(!freebit&&!owned[z])missing++;
        }
        printf("origin %u free=%u overlaps=%u unclassified=%u\n",origin,marked,conflicts,missing);
    }
}
int main(int argc,char **argv)
{
    if(argc!=2)return 1;
    FILE *f=fopen(argv[1],"rb");if(!f)return 1;
    if(fseek(f,0,SEEK_END))return 1;
    long end=ftell(f);if(end<1024||end>64*1024*1024)return 1;
    rewind(f);size_t bytes=(size_t)end;
    unsigned char *p=malloc(bytes);if(!p)return 1;
    if(fread(p,1,bytes,f)!=bytes||fclose(f)){free(p);return 1;}
    unsigned found=0;
    for(size_t off=512;off+512<=bytes;off+=512){
        const unsigned char *sb=p+off;
        uint32_t magic=le32(sb+504);
        if(magic!=0xfd187e20u&&magic!=0xfd187e21u)continue;
        uint32_t type=le32(sb+508);
        if(type<1||type>3)continue;
        uint32_t block=256u<<type;
        size_t base=off-512;
        uint32_t blocks=le32(sb+4);
        if(!blocks||blocks>(bytes-base)/block)continue;
        found++;
        compare(p+base,sb,blocks,block);
        printf("SCO candidate: base=%zu block=%u blocks=%u first=%u nfree=%u free=%u\n",base,block,blocks,le32(sb)&65535u,le32(sb+8)&65535u,le32(sb+432));
        dump(sb,512);
        /* SCO documentation identifies the root intent-log file, but
         * not its record encoding. Dump the candidate inode descriptors
         * and bounded direct-block contents without interpreting them
         * as committed or replayable transactions. */
        uint32_t ninodes=((le32(sb)&65535u)-2)*block/64;
        for(unsigned field=472;field<500;field+=4){
            uint32_t id=le32(sb+field);
            if(id<3||id>ninodes)continue;
            const unsigned char *ino=p+base+2*block+(id-1)*64;
            if(((ino[0]|ino[1]<<8)&0170000u)!=0100000u)continue;
            printf("SCO log candidate field=%u inode=%u size=%u\n",field,id,le32(ino+8));
            dump(ino,64);
            for(unsigned i=0;i<10;i++){
                uint32_t z=le32(ino+12+3*i)&0xffffffu;
                if(z<(le32(sb)&65535u)||z>=blocks)continue;
                printf("SCO log candidate inode=%u direct=%u zone=%u\n",id,i,z);
                dump(p+base+(size_t)z*block,block);
            }
        }
        /* SCO's published filsys header places the FFS cluster fields
         * after fname/fpack. Record all candidate references without
         * assuming which are disk addresses or bitmap contents. */
        for(unsigned i=452;i<=468;i+=4){
            uint32_t z=le32(sb+i);
            printf("field %u = %u\n",i,z);
            if(z&&z<blocks){printf("candidate zone %u\n",z);dump(p+base+(size_t)z*block,block);}
        }
        printf("first data zones\n");
        uint32_t first=le32(sb)&65535u;
        for(uint32_t z=first;z<blocks&&z-first<4;z++){
            printf("zone %u\n",z);dump(p+base+(size_t)z*block,block);
        }
        printf("last zones\n");
        for(uint32_t z=blocks>4?blocks-4:0;z<blocks;z++){
            printf("zone %u\n",z);dump(p+base+(size_t)z*block,block);
        }
    }
    printf("SCO candidates: %u\n",found);free(p);return found?0:1;
}
