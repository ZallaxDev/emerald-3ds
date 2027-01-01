#!/usr/bin/env python3
"""ROM-free test inputs for the standalone native probe file protocol."""
import argparse
import struct
import subprocess
import tempfile
from pathlib import Path
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from ra_checkpoint_compare import fingerprint

def fixture():
    data = bytearray(b"RAPROBE1" + struct.pack("<I",2))
    for shift in (0,124):
        raw=bytes((i*17+3)&255 for i in range(256))
        regions=[(0x02010000+shift,raw),(0x03000004,b"abcd")]
        reads=[(0x18000+shift,256,fingerprint(raw)),
               (0x18000+shift+60,4,fingerprint(raw[60:64])),
               (4,4,fingerprint(b"abcd")),
               (0xADE0,1,fingerprint(bytes(1))),
               (0xADEE,2,fingerprint(bytes(2))),
               (0xAE43,1,fingerprint(bytes(1))),
               (0xAE5C,2,fingerprint(bytes(2)))]
        data+=struct.pack("<III",len(regions),len(reads),shift)
        for addr,b in regions: data+=struct.pack("<II",addr,len(b))+b
        for addr,n,h in reads: data+=struct.pack("<IIQ",addr,n,h)
    return bytes(data)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--fixture",type=Path,help="write synthetic, distributable test vectors")
    args=p.parse_args()
    data=fixture()
    if args.fixture:
        args.fixture.parent.mkdir(parents=True,exist_ok=True)
        args.fixture.write_bytes(data)
    with tempfile.TemporaryDirectory() as tmp:
        tmp=Path(tmp)
        exe=tmp/"probe"
        subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror",
                        "-I"+str(ROOT/"3ds_port/include"),str(ROOT/"3ds_port/src/3ds_ra_memory.c"),
                        str(ROOT/"tools/ra_native_probe.c"),"-o",str(exe)],check=True)
        inp,out=tmp/"input.bin",tmp/"result.txt"
        inp.write_bytes(data)
        subprocess.run([str(exe),str(inp),str(out)],check=True)
        assert out.read_text().startswith("PASS cases=2/2 reads=14")
        for invalid in (data[:-1],data+b"x",data[:8]+struct.pack("<I",17)+data[12:],
                        data[:-8]+bytes(8)):
            inp.write_bytes(invalid)
            result=subprocess.run([str(exe),str(inp),str(out)])
            assert result.returncode!=0 and "FAIL" in out.read_text()
    print("Native probe protocol: synthetic passes and malformed fixture rejection passed.")

if __name__=="__main__":
    main()
