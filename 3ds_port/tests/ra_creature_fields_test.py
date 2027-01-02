#!/usr/bin/env python3
"""Synthetic, ROM-free regressions for canonical creature-field comparisons."""
import itertools
import pathlib
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2]/"tools"))
from ra_creature_fields import decode_party_mon, parse_fields, compare, PARTY_FIELDS
from ra_checkpoint_compare import fingerprint

def fixture(pid):
    blocks=[struct.pack("<HHIBBH",42,0,100,0,70,0),
            struct.pack("<4H4B",1,2,3,4,5,6,7,8),bytes(12),bytes(12)]
    order=tuple(itertools.permutations(range(4)))[pid%24]
    p=b"".join(blocks[i] for i in order)
    b=bytearray(100)
    struct.pack_into("<II",b,0,pid,123)
    struct.pack_into("<H",b,28,sum(struct.unpack("<24H",p))&65535)
    for i,v in enumerate(struct.unpack("<12I",p)):
        struct.pack_into("<I",b,32+4*i,v^pid^123)
    struct.pack_into("<IBBHH",b,80,0,5,0,20,20)
    return bytes(b)

class Reference:
    def __init__(self,base,data):self.base,self.data=base,data
    def read(self,addr,size):
        start=addr-self.base
        if start<0 or start+size>len(self.data):raise ValueError("outside fixture")
        return self.data[start:start+size]

class Tests(unittest.TestCase):
    def test_all_orders(self):
        for pid in range(24):
            with self.subTest(pid=pid):
                d=decode_party_mon(fixture(pid))
                self.assertEqual((d["species"],d["move4"],d["pp4"],d["level"]),(42,4,8,5))
    def test_invalid_checksum(self):
        damaged=bytearray(fixture(0));damaged[32]^=1
        with self.assertRaises(ValueError):decode_party_mon(damaged)
    def test_compare(self):
        expected=decode_party_mon(fixture(0))
        records={("player",0,k):fingerprint(struct.pack("<I",v)) for k,v in expected.items()}
        got=compare(Reference(0x2000000,fixture(23)),{"gPlayerParty":(0x2000000,600)},records)
        self.assertTrue(all(got.values()))
        records["player",0,"level"]=fingerprint(struct.pack("<I",6))
        got=compare(Reference(0x2000000,fixture(23)),{"gPlayerParty":(0x2000000,600)},records)
        self.assertEqual([k for k,v in got.items() if not v],["player:0:level"])
    def test_parser(self):
        with tempfile.TemporaryDirectory() as d:
            p=pathlib.Path(d)/"fields.txt"
            good=["RA_FIELDS 1 test"]+[f"P player 0 {k} 0123456789abcdef" for k in sorted(PARTY_FIELDS)]+["END test"]
            p.write_text("\n".join(good)+"\n")
            self.assertEqual(len(parse_fields(p)[1]),20)
            for lines in (good[:-2]+good[-1:],good[:-1]+[good[1],good[-1]],good[:-1], [good[0],"P player 6 species 0123456789abcdef",good[-1]]):
                p.write_text("\n".join(lines)+"\n")
                with self.assertRaises(ValueError):parse_fields(p)
if __name__=="__main__":unittest.main()
