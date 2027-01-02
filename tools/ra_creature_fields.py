#!/usr/bin/env python3
"""Compare developer-only creature-field fingerprints against a private
original reference emulator session. No credentials, network, unlocks, or raw
gameplay data in reports. Independently randomized fields may differ."""
from __future__ import annotations

import argparse
import ctypes
import itertools
import json
import re
import struct
from pathlib import Path

from ra_checkpoint_compare import fingerprint
from ra_gba_reference import Reference, read_map


def decode_party_mon(data: bytes) -> dict[str, int]:
    """Decode the original 100-byte Gen III party record; validate checksum."""
    if len(data) != 100:
        raise ValueError("invalid party record length")
    personality, ot = struct.unpack_from("<II", data)
    plain = b"".join(struct.pack("<I", v ^ personality ^ ot)
                     for v in struct.unpack_from("<12I", data, 32))
    if sum(struct.unpack("<24H", plain)) & 0xffff != struct.unpack_from("<H", data, 28)[0]:
        raise ValueError("invalid party record checksum")
    order = tuple(itertools.permutations(range(4)))[personality % 24]
    growth, attacks, _, misc = [
        plain[order.index(i)*12:(order.index(i)+1)*12] for i in range(4)
    ]
    species, held_item, experience, _, friendship = struct.unpack_from("<HHIBB", growth)
    status, level, _, hp, max_hp = struct.unpack_from("<IBBHH", data, 80)
    origin = int.from_bytes(misc[2:4], "little")
    ivs = int.from_bytes(misc[4:8], "little")
    result = dict(species=species, held_item=held_item, experience=experience,
                  friendship=friendship, level=level, status=status, hp=hp,
                  max_hp=max_hp, met_location=misc[1], met_level=origin & 127,
                  pokeball=(origin >> 11) & 15, is_egg=(ivs >> 30) & 1)
    result.update({f"move{i+1}": v for i,v in enumerate(struct.unpack_from("<4H", attacks))})
    result.update({f"pp{i+1}": v for i,v in enumerate(attacks[8:12])})
    return result


BATTLE_FIELDS = {
    "species": (0,2), "moves": (0x0c,8), "pp": (0x24,4), "hp": (0x28,2),
    "level": (0x2a,1), "maxHP": (0x2c,2), "item": (0x2e,2),
    "ability": (0x20,1), "types": (0x21,2), "experience": (0x44,4),
    "status1": (0x4c,4), "status2": (0x50,4), "statStages": (0x18,8),
}
PARTY_FIELDS = {"species","held_item","experience","friendship","level","status",
                "hp","max_hp","met_location","met_level","pokeball","is_egg",
                *(f"move{i}" for i in range(1,5)),*(f"pp{i}" for i in range(1,5))}


def parse_fields(path: Path):
    if path.stat().st_size > 32768:
        raise ValueError("oversized creature checkpoint")
    lines = path.read_text(encoding="ascii").splitlines()
    first = lines[0].split() if lines else []
    if (len(first) != 3 or first[:2] != ["RA_FIELDS","1"]
            or not re.fullmatch(r"[A-Za-z0-9_-]{1,32}",first[2])
            or lines[-1] != "END "+first[2]):
        raise ValueError("invalid creature checkpoint")
    records = {}
    for line in lines[1:-1]:
        parts = line.split()
        if len(parts)==5 and parts[0]=="P" and parts[1] in ("player","enemy"):
            kind,slot,field,hexdigest=parts[1:]
            limit,allowed=6,PARTY_FIELDS
        elif len(parts)==4 and parts[0]=="B":
            slot,field,hexdigest=parts[1:]
            kind,limit,allowed="battle",4,BATTLE_FIELDS
        else:
            raise ValueError("invalid creature record")
        if not slot.isdigit() or not 0<=int(slot)<limit or field not in allowed or not re.fullmatch(r"[0-9a-f]{16}",hexdigest):
            raise ValueError("invalid creature field")
        key=(kind,int(slot),field)
        if key in records:raise ValueError("duplicate creature field")
        records[key]=int(hexdigest,16)
    for kind,slot,_ in records:
        expected=BATTLE_FIELDS if kind=="battle" else PARTY_FIELDS
        if {f for k,s,f in records if k==kind and s==slot}!=set(expected):
            raise ValueError("partial creature slot")
    return first[2],records


def compare(reference,symbols,records):
    result={}
    cache={}
    for (kind,slot,field),h in records.items():
        if kind=="battle":
            base=symbols["gBattleMons"][0]+slot*88
            off,n=BATTLE_FIELDS[field]
            data=reference.read(base+off,n)
        else:
            if (kind,slot) not in cache:
                base=symbols["gPlayerParty" if kind=="player" else "gEnemyParty"][0]+slot*100
                cache[kind,slot]=decode_party_mon(reference.read(base,100))
            data=struct.pack("<I",cache[kind,slot][field])
        result[f"{kind}:{slot}:{field}"]=fingerprint(data)==h
    return result


def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ("fields","core","rom","map-header","save","out"):
        p.add_argument("--"+name,type=Path,required=True)
    p.add_argument("--map",required=True,help="Original map group,number")
    p.add_argument("--steps",type=int,default=250,choices=range(1,601),metavar="1..600")
    args=p.parse_args()
    label,records=parse_fields(args.fields)
    if not records:raise ValueError("no creature fields in checkpoint")
    symbols=read_map(args.map_header)
    target=tuple(map(int,args.map.split(",")))
    if len(target)!=2 or any(not 0<=x<=255 for x in target):raise ValueError("invalid map")
    save=args.save.read_bytes()
    if len(save)!=131072:raise ValueError("expected disposable 128 KiB save")
    best=None
    with Reference(args.core,args.rom) as ref:
        ref.lib.retro_get_memory_size.argtypes=[ctypes.c_uint]
        ref.lib.retro_get_memory_size.restype=ctypes.c_size_t
        ref.lib.retro_get_memory_data.argtypes=[ctypes.c_uint]
        ref.lib.retro_get_memory_data.restype=ctypes.c_void_p
        ptr=ref.lib.retro_get_memory_data(0)
        if not ptr or ref.lib.retro_get_memory_size(0)!=len(save):
            raise ValueError("reference save RAM unavailable")
        ctypes.memmove(ptr,save,len(save))
        for _ in range(args.steps):
            ref.step(1,["a"]);ref.step(23)
            s1=int.from_bytes(ref.read(symbols["gSaveBlock1Ptr"][0],4),"little")
            if not 0x02000000 <= s1 < 0x0203fffa or tuple(ref.read(s1+4,2))!=target:
                continue
            try: values=compare(ref,symbols,records)
            except ValueError: continue
            if best is None or sum(values.values())>best["matched"]:
                best={"checkpoint":label,"reference_frame":ref.frames,
                      "matched":sum(values.values()),"total":len(values),"fields":values}
            if best["matched"]==best["total"]:break
    if best is None:raise ValueError("no comparable original game state")
    args.out.write_text(json.dumps(best,indent=2)+"\n")
    print(json.dumps({k:v for k,v in best.items() if k!="fields"}))


if __name__=="__main__":main()
