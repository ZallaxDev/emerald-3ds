#!/usr/bin/env python3
"""Isolated, offline native Emerald3DS checkpoint launch.

Uses an existing, authorized diagnostic 3DSX and matching local data pack.
Never downloads, builds, extracts, or distributes game data, and never
connects to RetroAchievements. Audio/video are discarded.
"""
from __future__ import annotations

import argparse
import json
import re
import shutil
import struct
import zlib
from pathlib import Path

from ra_checkpoint_compare import read_checkpoint
from ra_gba_reference import ROM_SHA1, BUTTONS

PAK_HEADER = struct.Struct("<8sII20sIQQII")
MARKER = b"sdmc:/3ds/emerald3ds/ra-checkpoint.request"
PREVIEW_MARKER = b"sdmc:/3ds/emerald3ds-ra-preview/ra-checkpoint.request"


def _read(f, offset, size, filesize):
    if offset < 0 or size < 0 or offset > filesize or size > filesize-offset:
        raise ValueError("truncated input")
    f.seek(offset)
    data=f.read(size)
    if len(data)!=size:
        raise ValueError("short read")
    return data


def engine_info(path):
    """Read only engine code metadata, ROMFS metadata, and 4-byte ABI."""
    size=path.stat().st_size
    with path.open("rb") as f:
        header=_read(f,0,44,size)
        magic,header_size,reloc_size,version,flags,code,rodata,data,bss,smdh_off,smdh_size,romfs=struct.unpack("<4sHH9I",header)
        if magic!=b"3DSX" or header_size<44 or reloc_size<8 or not 44<=romfs<=size-40:
            raise ValueError("missing 3DSX extended header or ROMFS")
        # A diagnostic build contains a unique literal path only compiled with
        # CTR_RA_DIAGNOSTIC. This is a capability hint, not authenticity proof.
        if romfs>64*1024*1024:
            raise ValueError("unexpected engine metadata size")
        code_bytes=_read(f,0,romfs,size)
        old_marker=MARKER in code_bytes
        preview_marker=PREVIEW_MARKER in code_bytes
        if old_marker and preview_marker:
            raise ValueError("ambiguous diagnostic installation marker")
        diagnostic=old_marker or preview_marker
        fields=struct.unpack("<10I",_read(f,romfs,40,size))
        hsize,dh_off,dh_size,dm_off,dm_size,fh_off,fh_size,fm_off,fm_size,fd_off=fields
        if hsize!=40 or dm_size>2*1024*1024 or fm_size>8*1024*1024:
            raise ValueError("invalid ROMFS metadata")
        dirs=_read(f,romfs+dm_off,dm_size,size)
        files=_read(f,romfs+fm_off,fm_size,size)
        entries=[]
        embedded_data=False
        pos=0
        while pos<len(files):
            if pos+32>len(files):raise ValueError("truncated file table")
            parent,sibling,offset,n,hash_sibling,nlen=struct.unpack_from("<IIQQII",files,pos)
            if nlen%2 or pos+32+nlen>len(files):raise ValueError("invalid filename")
            name=files[pos+32:pos+32+nlen].decode("utf-16le")
            if name=="data.embedded":
                embedded_data=True
            if name=="abi.bin":
                if parent+24>len(dirs):raise ValueError("invalid ABI parent directory")
                p,_,_,_,_,dn=struct.unpack_from("<6I",dirs,parent)
                if parent+24+dn>len(dirs) or dn%2:
                    raise ValueError("invalid ABI parent directory name")
                dirname=dirs[parent+24:parent+24+dn].decode("utf-16le")
                if dirname=="engine" and p==0 and n==4:
                    entries.append(struct.unpack("<I",_read(f,romfs+fd_off+offset,4,size))[0])
            pos+=(32+nlen+3)&~3
        if pos!=len(files) or len(entries)!=1:
            raise ValueError("expected one engine/abi.bin")
        return {"abi":f"{entries[0]:08x}","diagnostic_marker":diagnostic,
                "preview_marker":preview_marker,"embedded_data":embedded_data,
                "data_dir":"3ds/emerald3ds-ra-preview" if preview_marker else "3ds/emerald3ds"}


def pack_info(path):
    """Read just the pack header and index metadata, never payload bytes."""
    size=path.stat().st_size
    with path.open("rb") as f:
        h=_read(f,0,PAK_HEADER.size,size)
        magic,schema,abi,sha,count,index_off,data_off,index_crc,hcrc=PAK_HEADER.unpack(h)
        if magic!=b"EM3DPAK\0" or schema!=1 or zlib.crc32(h[:60])!=hcrc:
            raise ValueError("invalid pack header")
        if sha.hex()!=ROM_SHA1:
            raise ValueError("pack is not from the supported clean English ROM")
        if not 0<count<=1<<20 or not 64<=index_off<=data_off<=size or count*40>data_off-index_off:
            raise ValueError("invalid pack index bounds")
        idx=_read(f,index_off,count*40,size)
        if zlib.crc32(idx)!=index_crc:
            raise ValueError("invalid pack index checksum")
        return {"abi":f"{abi:08x}","entries":count,"rom_sha1":sha.hex()}


def preflight(engine,pack):
    e,p=engine_info(engine),pack_info(pack)
    if e["abi"]!=p["abi"]:
        raise ValueError(f"engine ABI {e['abi']} does not match pack ABI {p['abi']}")
    if not e["diagnostic_marker"]:
        raise ValueError("engine lacks the checkpoint diagnostic")
    return e,p


def run(core,engine,pack,script,outdir):
    from ra_3ds_probe_runner import AzaharSession
    e,p=preflight(engine,pack)
    steps=json.loads(script.read_text())
    if not isinstance(steps,list) or not 0<len(steps)<=1000:
        raise ValueError("invalid input script")
    outdir.mkdir(mode=0o700,parents=True,exist_ok=False)
    results=[]
    with AzaharSession(core) as session:
        app=session.sd/e["data_dir"]
        app.mkdir(parents=True)
        # Copy only the user-supplied, already existing pack into isolated
        # emulator storage; no asset extraction or conversion takes place.
        shutil.copyfile(pack,app/"emerald3ds.pak")
        (app/"emerald3ds.pak").chmod(0o600)
        session.load(engine)
        for step in steps:
            count,release,repeat=step["frames"],step.get("release",0),step.get("repeat",1)
            if (not isinstance(count,int) or not isinstance(release,int) or not isinstance(repeat,int)
                or not 1<=count<=60000 or not 0<=release<=60000 or not 1<=repeat<=1000
                or session.frames+(count+release)*repeat>200000):
                raise ValueError("invalid native input step")
            for b in step.get("buttons",[]):
                if b not in BUTTONS:raise ValueError("unknown button")
            for _ in range(repeat):
                session.step(count,step.get("buttons",[]))
                if release: session.step(release)
            if "checkpoint" not in step:
                continue
            label=step["checkpoint"]
            if not re.fullmatch(r"[A-Za-z0-9_-]{1,32}",label):
                raise ValueError("invalid checkpoint label")
            marker=app/"ra-checkpoint.request"
            result=app/f"ra-checkpoint-{label}.txt"
            dest=outdir/result.name
            if marker.exists() or result.exists() or dest.exists():
                raise ValueError("duplicate or unresolved native checkpoint")
            marker.write_text(label+"\n",encoding="ascii")
            requested=session.frames
            for _ in range(12):
                session.step(120)
                if result.exists():
                    cp=read_checkpoint(result)
                    if cp[0]!=label:
                        raise ValueError("native checkpoint label mismatch")
                    shutil.copyfile(result,dest);dest.chmod(0o600)
                    results.append({"checkpoint":label,"requested_frame":requested,
                                    "observed_frame":session.frames,"regions":len(cp[3]),
                                    "scene":cp[1]})
                    break
            else:
                raise ValueError(f"no valid native checkpoint for {label}; game state or diagnostic unavailable")
    return {"engine_abi":e["abi"],"pack_entries":p["entries"],"checkpoints":results}


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine",type=Path,required=True)
    parser.add_argument("--pack",type=Path)
    parser.add_argument("--core",type=Path)
    parser.add_argument("--script",type=Path)
    parser.add_argument("--outdir",type=Path)
    parser.add_argument("--info-only",action="store_true")
    args=parser.parse_args()
    if args.info_only:
        print(json.dumps(engine_info(args.engine),indent=2))
        if args.pack:
            print(json.dumps(pack_info(args.pack),indent=2))
    else:
        if not all((args.pack,args.core,args.script,args.outdir)):
            parser.error("launch needs --pack --core --script --outdir")
        print(json.dumps(run(args.core,args.engine,args.pack,args.script,args.outdir),indent=2))
