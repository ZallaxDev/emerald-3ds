"""ROM-free tests for the offline comparison tooling and production C bridge."""
import subprocess
import tempfile
import unittest
from pathlib import Path
import sys
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/"tools"))
from gen_ra_memory_map import SYMBOLS, render
from ra_gba_reference import read_map
from ra_checkpoint_compare import DYNAMIC, ROM_MD5, compare, flatten, fingerprint, read_checkpoint
from ra_host_bridge import exercise

def symbols():
    a=0x02010000
    result={}
    for n,s in SYMBOLS.items():
        result[n]=(a,s)
        a+=(s+3)&~3
    return result

class FakeReference:
    def __init__(self, symbols):
        self.ram=bytearray((i*23+17)&255 for i in range(0x40000))
        for allocation,ptr_name,_ in DYNAMIC:
            ptr=symbols[allocation][0]+68
            a,n=symbols[ptr_name]
            self.ram[a-0x02000000:a-0x02000000+n]=ptr.to_bytes(4,"little")
    def read(self,a,n):
        off=a-0x02000000
        if not 0<=off<len(self.ram) or not 0<n<=len(self.ram)-off:
            raise ValueError("outside synthetic reference")
        return bytes(self.ram[off:off+n])

class Tests(unittest.TestCase):
    def setUp(self):
        self.symbols=symbols()
        self.ref=FakeReference(self.symbols)
        self.pointers=tuple(self.symbols[a][0]+12 for a,_,_ in DYNAMIC)
    def test_comparison_relocation_and_mismatch(self):
        p=self.pointers[0]
        actual=self.symbols["gSaveblock1"][0]+68
        regs=[(flatten(p,4),4,fingerprint(self.ref.read(actual,4)))]
        a,n=self.symbols["gSaveBlock1Ptr"]
        regs.append((flatten(a,n),n,fingerprint(p.to_bytes(4,"little"))))
        regs.append((0xADE0,1,0))
        result=compare(self.ref,self.symbols,("check","other",self.pointers,regs))
        self.assertEqual((result["matched"],result["pointer_slots_verified"],result["inactive_minigame_skipped"]),(1,1,1))
        regs[0]=(regs[0][0],4,regs[0][2]^1)
        self.assertEqual(compare(self.ref,self.symbols,("check","other",self.pointers,regs))["mismatched"],1)
        regs[1]=(regs[1][0],4,regs[1][2]^1)
        with self.assertRaisesRegex(ValueError,"pointer fingerprint"):
            compare(self.ref,self.symbols,("check","other",self.pointers,regs))
        with self.assertRaises(ValueError):
            compare(self.ref,self.symbols,("check","other",(1,*self.pointers[1:]),[]))
        with self.assertRaisesRegex(ValueError,"unreviewed"):
            compare(self.ref,self.symbols,("check","other",self.pointers,[(0xADE1,1,0)]))
    def test_checkpoint_file_bounds(self):
        h=f"RA_CHECKPOINT 1 x {ROM_MD5} other 1 "+ " ".join(f"{p:08x}" for p in self.pointers)
        with tempfile.TemporaryDirectory() as d:
            path=Path(d)/"check.txt"
            path.write_text(h+"\nR 0000ade0 00000001 0000000000000000\nEND x 1\n")
            self.assertEqual(read_checkpoint(path)[0],"x")
            path.write_text(h+"\nR 0000ade0 00000001 0000000000000000\n")
            with self.assertRaises(ValueError):
                read_checkpoint(path)
            path.write_text(h.replace("other 1","other 2")+"\nR 0000ade0 00000001 0000000000000000\nR 0000ade0 00000001 0000000000000000\nEND x 2\n")
            with self.assertRaisesRegex(ValueError,"overlapping"):
                read_checkpoint(path)
    def test_native_writer_local_only_and_no_overwrite(self):
        source=(ROOT/"3ds_port/src/3ds_ra_game.c").read_text()
        start=source.index("static void WriteComparisonCheckpoint(")
        end=source.index("\n}\n",start)+3
        writer=source[start:end]
        fixture=r'''#include <stdio.h>
#include <assert.h>
#include "3ds_ra_game.h"
#include "3ds_data_paths.h"
const char *CtrRaGame_Hash(void) { return "605b89b67018abcea91e693a4dd25be3"; }
/* The extracted writer delegates the supplemental creature report; its
 * game-specific decoder is separately covered by ra_creature_fields_test. */
static void WriteComparisonCreatureFields(const CtrRaMemory *map, const char *label) {
    assert(map && map->valid);
    FILE *f = fopen("supplement-called.txt", "ab");
    assert(f);
    fprintf(f, "%s\n", label);
    assert(fclose(f) == 0);
}
'''+writer+r'''
int main(void) {
    CtrRaGameMemory memory = {0};
    CtrRaMemory_Init(&memory.map);
    uint8_t data[] = {1,2,3,4};
    assert(CtrRaMemory_Add(&memory.map, 0x03000000, data, 4));
    assert(CtrRaMemory_AddMinigames(&memory.map, false, 0, 0, false, 0, 0));
    WriteComparisonCheckpoint(&memory);
    return 0;
}
'''
        for preview in (False, True):
            with self.subTest(preview=preview), tempfile.TemporaryDirectory() as d:
                root=Path(d)
                src=root/"writer.c"; src.write_text(fixture)
                exe=root/"writer"
                flags=["-DCTR_RA_PREVIEW=1"] if preview else []
                subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror",*flags,
                                "-I"+str(ROOT/"3ds_port/include"),str(ROOT/"3ds_port/src/3ds_ra_memory.c"),
                                str(src),"-o",str(exe)],check=True)
                name="emerald3ds-ra-preview" if preview else "emerald3ds"
                opposite="emerald3ds" if preview else "emerald3ds-ra-preview"
                sd=root/"sdmc:/3ds"/name; sd.mkdir(parents=True)
                other=root/"sdmc:/3ds"/opposite; other.mkdir(parents=True)
                other_request=other/"ra-checkpoint.request"
                other_request.write_text("do_not_touch\n")
                request=sd/"ra-checkpoint.request"
                request.write_text("fixture\n")
                subprocess.run([str(exe)],cwd=root,check=True)
                output=sd/"ra-checkpoint-fixture.txt"
                self.assertFalse(request.exists())
                cp=read_checkpoint(output)
                self.assertEqual(cp[0],"fixture")
                self.assertEqual(len(cp[3]),5)
                supplement=root/"supplement-called.txt"
                self.assertEqual(supplement.read_text(),"fixture\n")
                old=output.read_bytes()
                request.write_text("fixture\n")
                subprocess.run([str(exe)],cwd=root,check=True)
                self.assertEqual(output.read_bytes(),old)
                self.assertEqual(supplement.read_text(),"fixture\n")
                self.assertTrue(request.exists())
                request.write_text("../unsafe\n")
                subprocess.run([str(exe)],cwd=root,check=True)
                self.assertFalse((sd.parent/"ra-checkpoint-unsafe.txt").exists())
                self.assertEqual(other_request.read_text(),"do_not_touch\n")
                self.assertFalse((other/"ra-checkpoint-do_not_touch.txt").exists())

    def test_map_and_host_bridge(self):
        with tempfile.TemporaryDirectory() as d:
            path=Path(d)/"header.h"
            path.write_text(render(self.symbols,ROM_MD5,reference_checked=True))
            self.assertEqual(read_map(path),self.symbols)
            path.write_text(render(self.symbols,ROM_MD5))
            with self.assertRaises(ValueError):
                read_map(path)
            lib=Path(d)/"bridge.so"
            subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror","-shared","-fPIC",
                            "-I"+str(ROOT/"3ds_port/include"),str(ROOT/"3ds_port/src/3ds_ra_memory.c"),
                            str(ROOT/"tools/ra_host_bridge_probe.c"),"-o",str(lib)],check=True)
            a,_=self.symbols["gPlayerPartyCount"]
            result=exercise(self.ref,self.symbols,lib,[(flatten(a,1),1),(0xADE0,1)])
            self.assertEqual(len(result),2)
            self.assertTrue(all(x["official_direct_reads"]==2 for x in result))

if __name__=="__main__":
    unittest.main()
