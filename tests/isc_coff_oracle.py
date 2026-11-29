# SPDX-License-Identifier: GPL-3.0-or-later
"""Test-only bounded i386 COFF oracle. The original code is data in
Unicorn, never executed natively. System calls are virtualized to
in-memory stdin/stdout and a fixed heap; no host file access is exposed.
"""
import pathlib
import struct
import sys
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_ESP, UC_X86_REG_EAX, UC_X86_REG_EIP, UC_X86_REG_EFLAGS

def u16(b, p):
    return struct.unpack_from("<H", b, p)[0]

def u32(b, p):
    return struct.unpack_from("<I", b, p)[0]

def p32(v):
    return struct.pack("<I", v & 0xffffffff)

def run(binary, input_bytes, argv, disk=None, prototype=None):
    assert u16(binary, 0) == 0x14c
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(0, 0x04000000)
    n, opt = u16(binary, 2), u16(binary, 16)
    entry = u32(binary, 36)
    assert 0 < entry < 0x04000000 and n <= 16 and opt >= 28
    end = 0
    for j in range(n):
        off = 20 + opt + 40*j
        name = binary[off:off+8].split(b"\0")[0]
        addr, size, src = (u32(binary, off+k) for k in (12,16,20))
        if name not in (b".text", b".data", b".bss"):
            continue
        assert addr + size < 0x03000000
        end = max(end, addr+size)
        if src and name != b".bss":
            assert src+size <= len(binary)
            uc.mem_write(addr, binary[src:src+size])
    sp = 0x03f00000
    pointers = []
    for a in reversed(argv):
        raw = a.encode()+b"\0"
        sp -= len(raw)
        uc.mem_write(sp,raw)
        pointers.insert(0,sp)
    sp &= ~15
    words = [len(argv)] + pointers + [0,0]
    sp -= 4*len(words)
    uc.mem_write(sp,b"".join(map(p32,words)))
    uc.reg_write(UC_X86_REG_ESP,sp)
    uc.reg_write(UC_X86_REG_EFLAGS,0x202)
    state = {"offset":0,"stdout":bytearray(),"stderr":bytearray(),"done":False,"exit":None,
             "brk":(end+4095)&~4095,"calls":[],"diskoff":0,"protooff":0}
    def result(v,err=False):
        uc.reg_write(UC_X86_REG_EAX,v&0xffffffff)
        flags = uc.reg_read(UC_X86_REG_EFLAGS)
        uc.reg_write(UC_X86_REG_EFLAGS,(flags|1) if err else (flags&~1))
    def hook(u,addr,size,_):
        # SVR3 user-mode calls enter through call gate 7. The caller's
        # return address precedes the arguments on the user stack.
        code=bytes(u.mem_read(addr,min(size,7)))
        if not (len(code)==7 and code[0]==0x9a and code[5:]==b"\x07\x00"):
            return
        num=u.reg_read(UC_X86_REG_EAX)&0xff
        esp=u.reg_read(UC_X86_REG_ESP)
        args=struct.unpack("<IIII",u.mem_read(esp+4,16))
        if len(state["calls"])<60:state["calls"].append((num,args[:3]))
        u.reg_write(UC_X86_REG_EIP,addr+7)
        a,b,c=args[:3]
        if num==1:
            state["done"]=True;state["exit"]=a;u.emu_stop()
        elif num==3 and a in (5,6) and disk is not None:
            buf=disk if a==5 else (prototype or b"")
            poskey="diskoff" if a==5 else "protooff"
            pos=state[poskey];data=bytes(buf[pos:pos+min(c,1<<20)])
            if data:u.mem_write(b,data)
            state[poskey]+=len(data);result(len(data))
        elif num==3 and a in (0,3):
            data=input_bytes[state["offset"]:state["offset"]+min(c,1<<20)]
            if data:u.mem_write(b,data)
            state["offset"]+=len(data);result(len(data))
        elif num==4 and a==5 and disk is not None:
            pos=state["diskoff"]
            if c>1<<20 or pos+c>len(disk):result(28,True)
            else:disk[pos:pos+c]=u.mem_read(b,c);state["diskoff"]+=c;result(c)
        elif num==4 and a in (1,2,4):
            if c>1<<20:raise RuntimeError("oversized virtual write")
            out=state["stderr"] if a==2 else state["stdout"]
            if len(out)+c>8<<20:raise RuntimeError("oversized output")
            out.extend(u.mem_read(b,c));result(c)
        elif num==5:
            # Map only explicitly supplied virtual input and output
            # names. The host filesystem is never accessed.
            name=bytes(u.mem_read(a,256)).split(b"\0")[0]
            if disk is not None and name in (b"disk",b"/dev/disk"):state["diskoff"]=0;result(5)
            elif prototype is not None and name==b"prototype":state["protooff"]=0;result(6)
            elif name in (b"output",b"input") and b&3:result(4)
            elif name in (b"input",b"input.lzw"):state["offset"]=0;result(3)
            else:result(2,True)
        elif num==6:result(0)
        elif num==8:
            name=bytes(u.mem_read(a,256)).split(b"\0")[0]
            if disk is not None and name in (b"disk",b"/dev/disk"):state["diskoff"]=0;result(5)
            else:result(4)
        elif num==17:
            if a>=state["brk"] and a<0x03000000:state["brk"]=a;result(0)
            elif a==0:result(state["brk"])
            else:result(12,True)
        elif num==19 and a in (5,6) and disk is not None:
            poskey="diskoff" if a==5 else "protooff"
            total=len(disk) if a==5 else len(prototype or b"")
            offset=b if b<2**31 else b-2**32
            pos=offset+(0 if c==0 else state[poskey] if c==1 else total)
            if 0<=pos<=total:state[poskey]=pos;result(pos)
            else:result(22,True)
        elif num==19 and a in (0,3):
            offset=b if b<2**31 else b-2**32
            pos=offset+(0 if c==0 else state["offset"] if c==1 else len(input_bytes))
            if 0<=pos<=len(input_bytes):state["offset"]=pos;result(pos)
            else:result(22,True)
        elif num==105 and a in (0,1):
            # ISC libc selects its SVR3/POSIX personality; our virtual
            # syscall interface already implements the required subset.
            result(0)
        elif num==105:
            # Machine-dependent optional features are absent in this
            # isolated guest. Do not execute any host feature probes.
            result(22,True)
        elif num in (48,54):result(0 if num==48 else 25,num==54)
        elif num in (20,24,47):result(1)
        elif num in (18,28):
            # Return a zeroed historical stat record for virtual streams
            # only, identifying them as regular files of the known size.
            if num==28 and a not in (0,1,2,3,4,5,6):result(9,True)
            else:
                stat=bytearray(32);struct.pack_into("<H",stat,4,0x81a4)
                size=len(input_bytes) if a in (0,3) else len(state["stdout"])
                if disk is not None:
                    name=bytes(u.mem_read(a,256)).split(b"\0")[0] if num==18 else b""
                    if a==5 or name in (b"disk",b"/dev/disk"):size=len(disk)
                    if a==6 or name==b"prototype":size=len(prototype or b"")
                struct.pack_into("<I",stat,16,size)
                u.mem_write(b,bytes(stat));result(0)
        elif num==33:result(0)
        elif num==13:result(0)
        elif num==43:result(0)
        elif num==41:result(4)
        else:raise RuntimeError(f"unsupported virtual syscall {num} at {addr:x}")
    uc.hook_add(UC_HOOK_CODE,hook)
    try:uc.emu_start(entry,0,count=20000000)
    except Exception as e:print("ISC emulator:",str(e),"EIP",hex(uc.reg_read(UC_X86_REG_EIP)))
    print("ISC oracle args",argv,"exit",state["exit"],"consumed",state["offset"],"out",len(state["stdout"]),"calls",state["calls"],"stderr",bytes(state["stderr"][:300]))
    return bytes(state["stdout"]) if state["done"] and state["exit"]==0 else b""

def main():
    root=pathlib.Path(sys.argv[1])
    objects=list(root.glob("*.bin"))
    dec=next((p for p in objects if p.stat().st_size==6464 and p.read_bytes()[:4]==b"\x4c\x01\x04\x00"),None)
    if not dec:raise RuntimeError("original decompressor not recovered")
    # Source media inode numbers fixed by the pinned original image.
    for suffix in ("-358.bin","-354.bin","-360.bin","-357.bin","-133.bin"):
        for p in objects:
            if not p.name.endswith(suffix):continue
            data=p.read_bytes()
            if len(data)<16 or u32(data,0)>8<<20 or u32(data,0)<len(data):continue
            if suffix=="-133.bin" and u32(data,0)!=0x7145:continue
            if suffix=="-358.bin" and u32(data,0)!=1202:continue
            if suffix=="-354.bin" and u32(data,0)!=3203:continue
            print("ISC decode candidate",p.name,len(data),"expected",u32(data,0))
            for argv in (["fromlzwin"],["fromlzwin","input"],["fromlzwin","input","output"]):
                out=run(dec.read_bytes(),data,argv)
                if len(out)==u32(data,0):
                    target=p.with_suffix(".decoded")
                    target.write_bytes(out)
                    print("ISC verified decoded size",p.name,len(out),"prefix",out[:24].hex())
                    if suffix in ("-358.bin","-354.bin"):
                        # Header structure facts only; do not import
                        # proprietary source text into the provider.
                        for line in out.decode("ascii","replace").splitlines():
                            if any(x in line.lower() for x in ("struct","define","d_","s_type","s_magic","short","char","long","ino_t","ushort","direct")):
                                print("ISC HEADER FACT",line)
                    break
    # Inspect the exact original S5L kernel object, not the S5XI header.
    import subprocess
    for q in root.glob("*-133.decoded"):
        b=q.read_bytes()
        if len(b)!=0x7145:continue
        print("ISC DRIVER",q.name,b[:20].hex())
        n,opt=u16(b,2),u16(b,16)
        sym,count=u32(b,8),u32(b,12)
        st=sym+18*count
        sections=[]
        for j in range(n):
            h=20+opt+40*j
            sections.append((b[h:h+8].split(b"\0")[0],u32(b,h+12),u32(b,h+16),u32(b,h+20)))
        symbols=[]
        i=0
        while i<count:
            p=sym+i*18
            if u32(b,p)==0:
                a=st+u32(b,p+4)
                name=b[a:b.index(b"\0",a)].decode("ascii","replace")
            else:name=b[p:p+8].split(b"\0")[0].decode("ascii","replace")
            val,sec=u32(b,p+8),u16(b,p+12)
            if sec and sec<=n and sections[sec-1][0]==b".text":symbols.append((val,name,sec))
            i+=1+b[p+17]
        print("ISC DRIVER SYMBOLS",symbols)
        for val,name,sec in symbols:
            if not any(x in name.lower() for x in ("dir","name","search","enter","lookup","long","slot")):continue
            _,base,size,off=sections[sec-1]
            stop=min((v for v,k,c in symbols if c==sec and v>val),default=base+size)
            if stop<=val or stop-val>12000:continue
            f=root/"s5l-text.tmp"
            f.write_bytes(b[off:off+size])
            print("ISC DRIVER ROUTINE",name,hex(val),hex(stop))
            print(subprocess.check_output(["objdump","-D","-b","binary","-m","i386","--adjust-vma="+str(base),"--start-address="+str(val),"--stop-address="+str(stop),str(f)],text=True))
    # The original formatter was recovered from the core disk. Query
    # its own command syntax, then use only a disposable virtual disk.
    for q in root.glob("*.decoded"):
        b=q.read_bytes()
        if len(b)!=14820 or b[:2]!=b"\x4c\x01":continue
        print("ISC mkfs string facts")
        import re
        for a in re.findall(rb"[ -~]{5,}",b):
            if any(k in a.lower() for k in (b"usage",b"mkfs",b"s5l",b"prototype",b"long",b"block",b"special")):
                print(a[:200].decode("ascii"))
        run(b,b"",["mkfs"])
        proto=b"/dev/null\n256 32\nd--755 0 0\nshort ---644 0 0 input\nlong-name-from-original-isc-format ---644 0 0 input\n$\n"
        for args in (["mkfs","-L","disk","prototype"],["mkfs","-l","disk","prototype"],["mkfs","-b","1024","disk","prototype"],["mkfs","disk","prototype"],["S5Lmkfs","disk","prototype"]):
            disk=bytearray(256*1024)
            run(b,b"PROOF",args,disk,proto)
            if u32(disk,1016)==0xfd187e20:
                print("ISC original mkfs generated",args,"type",hex(u32(disk,1020)),"first",u16(disk,512))
                (root/("original-"+str(u32(disk,1020))+".img")).write_bytes(disk)
                block=256<<(u32(disk,1020)>>4 if u32(disk,1020)>=16 else u32(disk,1020))
                ino=disk[2*block+64:2*block+128]
                zone=int.from_bytes(ino[12:15],"little")
                size=u32(ino,8)
                if 0<zone<len(disk)//block:print("ISC original root",size,bytes(disk[zone*block:zone*block+min(size,1024)]).hex())
    for p in objects:
        if p.name.endswith(("-324.bin","-352.bin")) and p.read_bytes().startswith(b"/*"):
            print("ISC plain header",p.name)
            for line in p.read_text(errors="replace").splitlines():
                if any(x in line.lower() for x in ("struct","define","d_","short","char","long","ino_t","ushort","direct")):print("ISC HEADER FACT",line)
if __name__=="__main__":main()
