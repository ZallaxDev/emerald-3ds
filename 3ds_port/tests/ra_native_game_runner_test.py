"""ROM-free launch preflight checks. All miniature headers are invented."""
import struct
import sys
import tempfile
import unittest
import zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from ra_native_game_runner import engine_info, pack_info, preflight, MARKER, PREVIEW_MARKER
from ra_gba_reference import ROM_SHA1

def fake_engine(abi,diagnostic=True,preview=False):
    code=(PREVIEW_MARKER if preview else MARKER) if diagnostic else b"not a diagnostic"
    root=struct.pack("<6I",0,0xffffffff,24,0xffffffff,0xffffffff,0)
    dn="engine".encode("utf-16le")
    directory=root+struct.pack("<6I",0,0xffffffff,0xffffffff,0,0xffffffff,len(dn))+dn
    name="abi.bin".encode("utf-16le")
    files=struct.pack("<IIQQII",24,0xffffffff,0,4,0xffffffff,len(name))+name
    while len(files)%4:files+=b"\0"
    hsize=40;dm_off=hsize;fm_off=dm_off+len(directory);fd_off=fm_off+len(files)
    romfs=struct.pack("<10I",hsize,hsize,0,dm_off,len(directory),fm_off,0,fm_off,len(files),fd_off)+directory+files+struct.pack("<I",abi)
    hdr=struct.pack("<4sHH9I",b"3DSX",44,8,0,0,len(code),0,0,0,0,0,44+len(code))
    return hdr+code+romfs

def fake_pack(abi,sha=ROM_SHA1):
    # Unrelated synthetic index bytes only. No payload or original game data.
    index=bytes(40)
    prefix=struct.pack("<8sII20sIQQI",b"EM3DPAK\0",1,abi,bytes.fromhex(sha),1,64,104,zlib.crc32(index))
    return prefix+struct.pack("<I",zlib.crc32(prefix))+index

class TestPreflight(unittest.TestCase):
    def test_match_mismatch_and_no_diagnostic(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);engine=root/"e.3dsx";pack=root/"p.pak"
            engine.write_bytes(fake_engine(0x12345678));pack.write_bytes(fake_pack(0x12345678))
            self.assertTrue(engine_info(engine)["diagnostic_marker"])
            self.assertEqual(pack_info(pack)["entries"],1)
            self.assertEqual(preflight(engine,pack)[0]["abi"],"12345678")
            pack.write_bytes(fake_pack(1))
            with self.assertRaisesRegex(ValueError,"does not match"):
                preflight(engine,pack)
            pack.write_bytes(fake_pack(0x12345678));engine.write_bytes(fake_engine(0x12345678,False))
            with self.assertRaisesRegex(ValueError,"lacks"):
                preflight(engine,pack)
    def test_preview_isolation(self):
        with tempfile.TemporaryDirectory() as d:
            engine=Path(d)/"preview.3dsx"
            engine.write_bytes(fake_engine(42,preview=True))
            info=engine_info(engine)
            self.assertTrue(info["preview_marker"])
            self.assertEqual(info["data_dir"],"3ds/emerald3ds-ra-preview")
            self.assertFalse(info["embedded_data"])
            engine.write_bytes(fake_engine(42))
            self.assertFalse(engine_info(engine)["preview_marker"])
            self.assertEqual(engine_info(engine)["data_dir"],"3ds/emerald3ds")
    def test_reject_truncated_and_bad_crc(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d);engine=root/"e.3dsx";pack=root/"p.pak"
            engine.write_bytes(fake_engine(2)[:-1])
            with self.assertRaises(ValueError):engine_info(engine)
            pack.write_bytes(fake_pack(2,"0"*40))
            with self.assertRaisesRegex(ValueError,"supported clean"):
                pack_info(pack)
            b=bytearray(fake_pack(2));b[-1]^=1;pack.write_bytes(b)
            with self.assertRaisesRegex(ValueError,"index checksum"):
                pack_info(pack)
            pack.write_bytes(fake_pack(2)[:40])
            with self.assertRaises(ValueError):pack_info(pack)

if __name__=="__main__":unittest.main()
