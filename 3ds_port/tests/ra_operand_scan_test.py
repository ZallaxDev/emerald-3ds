"""Host regression against actual pinned rcheevos, not a regex approximation."""
import ast
import copy
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from gen_ra_memory_map import render
from ra_coverage_report import (header_ranges, normalize_ranges, snapshot_maps,
                                contains, report, write_report, fetch_set, parse_scanner)
from gen_ra_memory_map import SYMBOLS

SCANNER = Path(sys.argv.pop(1)).resolve()

def fixture():
    text = (ROOT/"3ds_port/tests/ra_fixture.h").read_text().split("static const char fakeSet[] =")[1].split(";")[0]
    return json.loads("".join(ast.literal_eval(s) for s in re.findall(r'"(?:[^"\\]|\\.)*"', text)))

def data(obj):
    return json.dumps(obj).encode()

HASH = "0123456789abcdef0123456789abcdef"

class OperandCoverageTests(unittest.TestCase):
    def test_fixture_real_parser(self):
        r = report(data(fixture()), SCANNER, [(HASH, [(0x20,4),(0x8010,1)])],
                   None, None, "fixture", HASH)
        self.assertEqual(r["base_core_count"], 3)
        self.assertEqual(r["summary"], {"direct_mapped_in_samples": 1,
                                       "indirect_review": 1, "direct_gap": 1})
        self.assertEqual(r["achievements"][1]["indirect_widths"], [1])
        self.assertEqual(r["achievements"][1]["direct"][0]["address"], "0x00000020")
        self.assertEqual(r["achievements"][1]["direct"][0]["bytes"], 4)
        self.assertEqual(r["achievements"][2]["direct"][0]["address"], "0x00048000")

    def test_no_snapshot_or_union(self):
        r = report(data(fixture()), SCANNER, [], None, None, "fixture", None)
        self.assertEqual(r["summary"], {"not_assessed": 2, "indirect_review": 1})
        r = report(data(fixture()), SCANNER,
                   [(HASH, [(0x8010,1),(0x20,4)]), (HASH, [(0x20,4)])],
                   None, None, "fixture", HASH)
        self.assertEqual(r["achievements"][0]["status"], "direct_gap")
        self.assertEqual(r["achievements"][0]["direct"][0]["snapshots_mapped"], 1)

    def test_multiple_sets_width_alt_and_invalid_suffix(self):
        obj = fixture()
        aa = obj["Sets"][0]["Achievements"]
        a = copy.deepcopy(aa[0])
        a.update({"ID": 4, "MemAddr": "0xW008010=0S0xH008020=1"})
        aa.append(a)
        b = copy.deepcopy(a)
        b.update({"ID": 5, "MemAddr": "0xH008010=7 garbage"})
        aa.append(b)
        new_set = copy.deepcopy(obj["Sets"][0])
        new_set.update({"AchievementSetId": 222, "Title": "Optional", "Type": "specialty",
                        "Achievements": [copy.deepcopy(aa[0])]})
        obj["Sets"].append(new_set)
        r = report(data(obj), SCANNER, [], None, None, "fixture", None)
        self.assertEqual(r["base_core_count"], 5)
        self.assertEqual(len(r["achievements"]), 6)
        wide = r["achievements"][3]
        self.assertEqual([(x["address"], x["bytes"]) for x in wide["direct"]],
                         [("0x00008010",4), ("0x00008020",1)])
        self.assertEqual(r["achievements"][4]["status"], "parse_or_no_memory_review")
        self.assertEqual(r["achievements"][5]["set_type"], 2)

    def test_incomplete_and_overlap_logs(self):
        log = f"""[GAME] RA coverage begin 1 {HASH} 2
[GAME] RA coverage region 1 00008010 00000001
[GAME] RA coverage end 1
[GAME] RA coverage begin 2 {HASH} 2
[GAME] RA coverage region 2 00000020 00000002
[GAME] RA coverage region 2 00000022 00000002
[GAME] RA coverage end 2
[GAME] RA coverage begin 3 {HASH} 2
[GAME] RA coverage region 3 00000020 00000004
[GAME] RA coverage region 3 00000022 00000004
[GAME] RA coverage end 3
[GAME] RA coverage begin 4 {HASH} 1
"""
        snapshots, dropped = snapshot_maps(log)
        self.assertEqual(dropped, 3)
        self.assertEqual(snapshots, [(HASH, [(0x20,4)])])
        self.assertTrue(contains(snapshots[0][1], 0x20,4))
        self.assertFalse(contains(snapshots[0][1], 0x20,5))
        with self.assertRaises(ValueError):
            normalize_ranges([(0x47fff,2)])

    def test_fixed_header_does_not_claim_dynamic_save_data(self):
        symbols = {}
        start = 0x02000000
        for name, size in SYMBOLS.items():
            symbols[name] = (start, size)
            start += size + 16
        h, fixed, dynamic = header_ranges(render(symbols, HASH, verified=True))
        self.assertEqual(h, HASH)
        self.assertTrue(contains(dynamic, 0x8000, 1))
        self.assertFalse(contains(fixed, 0x8000, 1))
        with self.assertRaises(ValueError):
            header_ranges(render(symbols, HASH, verified=False))

    def test_duplicate_achievement_id_and_mixed_hash_rejection(self):
        with self.assertRaises(ValueError):
            parse_scanner("G\t999999\t5\nS\t111\t999999\t0\t2\nA\t111\t1\t3\nA\t111\t1\t3\n")
        with tempfile.TemporaryDirectory() as td:
            p = Path(td)
            (p/"set.json").write_bytes(data(fixture()))
            (p/"map.log").write_text(
                f"RA coverage begin 1 {HASH} 1\nRA coverage region 1 00008010 00000001\nRA coverage end 1\n"
                f"RA coverage begin 2 {'f'*32} 1\nRA coverage region 2 00008010 00000001\nRA coverage end 2\n")
            run = subprocess.run([sys.executable, str(ROOT/"tools/ra_coverage_report.py"),
                                  "--set-json", str(p/"set.json"), "--scanner", str(SCANNER),
                                  "--map-log", str(p/"map.log"), "--out", str(p/"reports")],
                                 capture_output=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertIn(b"mixed or mismatched original ROM hashes", run.stderr)
            self.assertFalse((p/"reports").exists())

    def test_fetch_only_login_and_set_by_hash(self):
        set_body = data(fixture())
        with patch("ra_coverage_report.sys.stdin.isatty", return_value=True), \
             patch("builtins.input", return_value="fixture-user"), \
             patch("ra_coverage_report.getpass.getpass", return_value="fixture-password"), \
             patch("ra_coverage_report.post_ra", side_effect=[
                 (b"fixture-login-response", {"User":"fixture-user", "Token":"fixture-token"}),
                 (set_body, fixture())]) as mock:
            self.assertEqual(fetch_set(HASH), set_body)
            self.assertEqual(mock.call_count, 2)
            self.assertEqual(mock.call_args_list[0].args[0]["r"], "login2")
            self.assertEqual(mock.call_args_list[1].args[0],
                             {"r":"achievementsets", "u":"fixture-user", "t":"fixture-token", "m":HASH})
        with patch("ra_coverage_report.sys.stdin.isatty", return_value=False):
            with self.assertRaises(ValueError):
                fetch_set(HASH)

    def test_output_asserts_no_credentials_or_raw_definition(self):
        obj = fixture()
        obj["Token"] = "fixture-token-do-not-persist"
        obj["Sets"][0]["Achievements"][0]["Title"] = "=1+1"
        r = report(data(obj), SCANNER, [], None, None, "fixture", None)
        with tempfile.TemporaryDirectory() as td:
            p = Path(td)
            write_report(r, p)
            self.assertNotIn("fixture-token", (p/"coverage.json").read_text())
            self.assertNotIn("0xH008010=7", (p/"coverage.json").read_text())
            self.assertIn("'=1+1", (p/"achievements.csv").read_text())
        broken = data({"Success":False,"Error":"fixture"})
        with self.assertRaises((ValueError, subprocess.CalledProcessError)):
            report(broken, SCANNER, [], None, None, "fixture", None)

if __name__ == "__main__":
    unittest.main()
