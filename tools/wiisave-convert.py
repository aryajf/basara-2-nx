#!/usr/bin/env python3
"""Ubah data.bin (export save Wii, terenkripsi) menjadi folder data gaya Dolphin.

    python3 tools/wiisave-convert.py data.bin folder-keluaran

Butuh `openssl`. Isi folder keluaran (banner.bin + file save) disalin ke
save_backup/slotN/ di SD lalu Restore dari menu GAME."""
import subprocess, struct, sys, os
KEY="ab01b9d8e1622b08afbad84dbfc2a55d"; IV="216712e6aa1f689f95c5a22324dc6a98"
def dec(data, iv=IV):
    return subprocess.run(["openssl","enc","-d","-aes-128-cbc","-nopad","-K",KEY,"-iv",iv],input=data,capture_output=True,check=True).stdout
b=open(sys.argv[1],"rb").read(); out=sys.argv[2]
hdr=dec(b[:0xF0C0])
tid,bsz=struct.unpack(">QI",hdr[:12]); print("tid %016x banner %d"%(tid,bsz), hdr[0x20:0x24])
os.makedirs(out,exist_ok=True)
open(out+"/banner.bin","wb").write(hdr[0x20:0x20+bsz])
bk=b[0xF0C0:0xF0C0+0x80]; sz,magic,ngid,nfiles,fsz=struct.unpack(">IIIII",bk[:20]); print(hex(sz),hex(magic),"files",nfiles)
at=0xF140
for i in range(nfiles):
    fh=b[at:at+0x80]; m,size,perm,attr,typ=struct.unpack(">IIBBB",fh[:11]); name=fh[11:11+0x45].split(b"\0")[0].decode(); iv=fh[0x50:0x60].hex(); at+=0x80
    print(hex(m),size,typ,name)
    if typ==1:
        padded=(size+0x3f)&~0x3f; d=dec(b[at:at+padded],iv)[:size]; at+=padded
        open(out+"/"+name,"wb").write(d)
