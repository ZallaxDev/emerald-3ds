import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from ra_resolve_denied import guest_address, parse_nm, resolve, parse_log

class CoverageTests(unittest.TestCase):
    def test_address_resolution(self):
        syms = parse_nm("02000010 00000010 B test\n03000010 00000002 b other\n")
        self.assertEqual(guest_address(0x8000), 0x02000000)
        self.assertEqual(guest_address(0x48000), 0x0E000000)
        self.assertEqual(resolve(0x8011, 3, syms), "test+0x1")
        self.assertEqual(resolve(0x801f, 2, syms), "unresolved range")
        self.assertEqual(resolve(0x58000, 1, syms), "outside GBA memory")
        log = "RA preview unmapped: 00008011 size 3\nRA preview unmapped: 00008011 size 3\n"
        self.assertEqual(parse_log(log), [(0x8011, 3)])

    def test_root_fingerprint(self):
        with tempfile.TemporaryDirectory() as d:
            der, header = Path(d) / "test.der", Path(d) / "root.h"
            data = bytes([0x30]) + bytes(127)  # synthetic non-certificate
            der.write_bytes(data)
            cmd = [sys.executable, str(ROOT / "tools/gen_ra_root_header.py"), str(der)]
            self.assertNotEqual(subprocess.run(cmd + ["0" * 64, str(header)], capture_output=True).returncode, 0)
            self.assertFalse(header.exists())
            subprocess.run(cmd + [hashlib.sha256(data).hexdigest(), str(header)], check=True)
            self.assertIn("0x30", header.read_text())

if __name__ == "__main__":
    unittest.main()
