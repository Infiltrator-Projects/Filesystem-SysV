/* SPDX-License-Identifier: GPL-3.0-or-later
 * Test-only reader of historical i386 COFF symbols and .text section.
 * Extracts data for analysis; never executes original object code. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t u16(const unsigned char *p){return p[0]|(uint32_t)p[1]<<8;}
static uint32_t u32(const unsigned char *p){return u16(p)|u16(p+2)<<16;}
static const char *name(const unsigned char *p,const unsigned char *str,size_t n,char out[9])
{
    if(u32(p)==0){
        uint32_t off=u32(p+4);
        if(off<4||off>=n||!memchr(str+off,0,n-off))return "";
        return (const char *)str+off;
    }
    memcpy(out,p,8);out[8]=0;return out;
}
int main(int argc,char **argv)
{
    if(argc!=3)return 1;
    FILE *f=fopen(argv[1],"rb");if(!f)return 1;
    if(fseek(f,0,SEEK_END))return 1;
    long end=ftell(f);if(end<20||end>16*1024*1024)return 1;
    rewind(f);size_t n=(size_t)end;unsigned char *p=malloc(n);if(!p)return 1;
    if(fread(p,1,n,f)!=n||fclose(f))return 1;
    if(u16(p)!=0x14c)return 1;
    uint32_t sections=u16(p+2),sym=u32(p+8),count=u32(p+12),opt=u16(p+16);
    if(!sections||sections>32||20+opt+40*sections>n||sym>n||count>(n-sym)/18)return 1;
    size_t stroff=sym+count*18u;if(stroff+4>n)return 1;
    const unsigned char *str=p+stroff;uint32_t strbytes=u32(str);
    if(strbytes>n-stroff||strbytes<4)return 1;
    uint32_t textsec=0,base=0,bytes=0,off=0;
    for(unsigned j=0;j<sections;j++){
        const unsigned char *h=p+20+opt+j*40;
        if(!memcmp(h,".text",5)){textsec=j+1;base=u32(h+12);bytes=u32(h+16);off=u32(h+20);break;}
    }
    if(!textsec||off>n||bytes>n-off||!bytes)return 1;
    f=fopen(argv[2],"wb");if(!f)return 1;
    if(fwrite(p+off,1,bytes,f)!=bytes||fclose(f))return 1;
    printf("TEXT %u 0x%x 0x%x 0x%x\n",textsec,base,bytes,off);
    for(uint32_t i=0;i<count;){
        const unsigned char *q=p+sym+18*i;char buf[9];
        const char *s=name(q,str,strbytes,buf);
        uint32_t val=u32(q+8),sec=u16(q+12);
        if(strstr(s,"s5l")||strstr(s,"S5L")){
            printf("SYMBOL %s 0x%x section=%u type=%x\n",s,val,sec,u16(q+14));
            if(sec==textsec&&val>=base&&val-base<bytes){
                uint32_t stop=base+bytes;
                for(uint32_t j=0;j<count;){
                    const unsigned char *z=p+sym+j*18;
                    uint32_t other=u32(z+8);
                    if(u16(z+12)==textsec&&other>val&&other<stop)stop=other;
                    j+=1u+z[17];
                }
                if(stop-val>2048)stop=val+2048;
                printf("RANGE %s 0x%x 0x%x 0x%x\n",s,val,stop,base);
            }
        }
        i+=1u+q[17];
    }
    free(p);return 0;
}
