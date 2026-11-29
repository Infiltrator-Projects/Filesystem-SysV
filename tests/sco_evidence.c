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
        printf("SCO candidate: base=%zu block=%u blocks=%u first=%u nfree=%u free=%u\n",base,block,blocks,le32(sb)&65535u,le32(sb+8)&65535u,le32(sb+432));
        dump(sb,512);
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
