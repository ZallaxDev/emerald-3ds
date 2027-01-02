#!/usr/bin/env python3
"""Offline RA operand and mapping audit. Never evaluates game memory or awards
anything. Online set retrieval, if explicitly chosen, is read-only and uses
a password entered locally (never written to disk)."""
from __future__ import annotations

import argparse
from collections import Counter
import csv
import getpass
import hashlib
import json
import platform
from pathlib import Path
import re
import ssl
import subprocess
import sys
import tempfile
import urllib.error
import urllib.parse
import urllib.request

from gen_ra_memory_map import ROM_SHA1, SYMBOLS, ram_offset

MAX_BODY = 4 * 1024 * 1024
MAX_LOG = 32 * 1024 * 1024
MAX_REGIONS = 128
RAM_LIMIT = 0x48000
RA_URL = "https://retroachievements.org/dorequest.php"
RA_AGENT = f"Emerald3DS/0.1.0-preview.1 ({platform.system() or 'Unknown OS'}) audit/1"
RELOCATABLE = {"gSaveblock1", "gSaveblock2", "gPokemonStorage"}
ROOT = Path(__file__).resolve().parents[1]

def bounded_read(path, limit):
    with path.open("rb") as f:
        data = f.read(limit + 1)
    if not data or len(data) > limit:
        raise ValueError(f"empty or oversized input: {path.name}")
    return data

def normalize_ranges(ranges):
    ordered = sorted(ranges)
    result = []
    for address, size in ordered:
        if not (0 <= address < RAM_LIMIT and 0 < size <= RAM_LIMIT-address):
            raise ValueError("invalid map range")
        if result and address < result[-1][0] + result[-1][1]:
            raise ValueError("overlapping map ranges")
        if result and address == result[-1][0] + result[-1][1]:
            start, old_size = result[-1]
            result[-1] = (start, old_size + size)
        else:
            result.append((address, size))
    return result

def contains(ranges, address, size):
    return any(start <= address and 0 < size <= start + length - address
               for start, length in ranges)

def snapshot_maps(text):
    """Discard incomplete snapshots, including missing lines in the log.
    Never combine ranges belonging to different relocations."""
    snapshots, dropped = [], 0
    current = None
    for line in text.splitlines():
        begin = re.search(r"RA coverage begin (\d+) ([0-9a-fA-F]{32}) (\d+)\s*$", line)
        region = re.search(r"RA coverage region (\d+) ([0-9a-fA-F]{8}) ([0-9a-fA-F]{8})\s*$", line)
        end = re.search(r"RA coverage end (\d+)\s*$", line)
        if begin:
            if current:
                dropped += 1
            number, hash_, count = begin.groups()
            current = [number, hash_.lower(), int(count), []]
        elif current and region and region[1] == current[0]:
            if len(current[3]) < MAX_REGIONS + 1:
                current[3].append((int(region[2], 16), int(region[3], 16)))
        elif current and end and end[1] == current[0]:
            try:
                if not (0 < current[2] <= MAX_REGIONS and current[2] == len(current[3])):
                    raise ValueError("wrong range count")
                snapshots.append((current[1], normalize_ranges(current[3])))
            except ValueError:
                dropped += 1
            current = None
    if current:
        dropped += 1
    return snapshots, dropped

def header_ranges(text):
    # Only a matching verified original map can supply fixed regions.
    # Dynamic save allocations are NOT mapped wholesale.
    if not re.search(r"^#define RA_MAP_IS_VERIFIED 1$", text, re.M):
        raise ValueError("map header must come from the verified ROM/ELF generator")
    md5 = re.search(r'^#define RA_ROM_MD5 "([0-9a-fA-F]{32})"$', text, re.M)
    if md5 is None:
        raise ValueError("missing original ROM MD5")
    fixed, dynamic = [], []
    for symbol, expected in SYMBOLS.items():
        a = re.findall(rf"^#define RA_ADDR_{symbol} 0x([0-9a-fA-F]+)u$", text, re.M)
        s = re.findall(rf"^#define RA_SIZE_{symbol} 0x([0-9a-fA-F]+)u$", text, re.M)
        if len(a) != 1 or len(s) != 1 or int(s[0], 16) != expected:
            raise ValueError(f"invalid original symbol: {symbol}")
        item = (ram_offset(int(a[0], 16), expected), expected)
        (dynamic if symbol in RELOCATABLE else fixed).append(item)
    normalize_ranges(fixed + dynamic)  # all original symbols must not overlap
    return md5[1].lower(), normalize_ranges(fixed), normalize_ranges(dynamic)

class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None

def post_ra(fields):
    if fields.get("r") not in {"login2", "achievementsets"}:
        raise ValueError("not a read-only preview operation")
    request = urllib.request.Request(RA_URL, data=urllib.parse.urlencode(fields).encode(),
                                     headers={"User-Agent": RA_AGENT,
                                              "Content-Type": "application/x-www-form-urlencoded",
                                              "Accept-Encoding": "identity"})
    opener = urllib.request.build_opener(NoRedirect, urllib.request.HTTPSHandler(context=ssl.create_default_context()))
    try:
        with opener.open(request, timeout=30) as response:
            if response.status != 200 or response.url != RA_URL:
                raise ValueError("unexpected RA response")
            body = response.read(MAX_BODY+1)
    except (OSError, urllib.error.URLError):
        raise ValueError("RA request failed; check connection or account locally") from None
    if not body or len(body) > MAX_BODY:
        raise ValueError("empty or oversized RA response")
    try:
        parsed = json.loads(body)
    except (ValueError, UnicodeDecodeError):
        raise ValueError("RA did not return valid JSON") from None
    if not isinstance(parsed, dict) or parsed.get("Success") is not True:
        raise ValueError("RA refused the request; no data was saved")
    return body, parsed

def fetch_set(rom_md5):
    """Interactive only: do not accept passwords via argv, env or file."""
    if not sys.stdin.isatty():
        raise ValueError("live fetch requires an interactive terminal")
    user = input("RetroAchievements username: ").strip()
    password = getpass.getpass("RetroAchievements password: ")
    if not user or not password:
        raise ValueError("cancelled")
    try:
        _, login = post_ra({"r": "login2", "u": user, "p": password})
    finally:
        del password
    token = login.get("Token")
    user = login.get("User")
    if not isinstance(token, str) or not token or not isinstance(user, str) or not user:
        raise ValueError("RA did not return login credentials")
    try:
        body, _ = post_ra({"r": "achievementsets", "u": user, "t": token, "m": rom_md5})
        return body
    finally:
        del token, login

def build_scanner(rc_dir, output, cc):
    src = rc_dir / "src"
    files = [src/"rc_compat.c", src/"rc_util.c", src/"rc_version.c", src/"rhash/md5.c"]
    files += sorted((src/"rcheevos").glob("*.c")) + sorted((src/"rapi").glob("*.c"))
    subprocess.run([cc, "-std=gnu99", "-O2", "-I"+str(rc_dir/"include"),
                    "-I"+str(src/"rcheevos"), "-pthread", str(ROOT/"tools/ra_operand_scan.c"),
                    *map(str, files), "-lm", "-o", str(output)], check=True, timeout=180)

def parse_scanner(text):
    game = None
    sets, achievements = {}, {}
    for line in text.splitlines():
        kind, *p = line.split("\t")
        if kind == "G" and game is None:
            game = tuple(map(int, p))
        elif kind == "S" and len(p) == 4:
            sid, gid, set_type, count = map(int, p)
            if sid in sets:
                raise ValueError("duplicate set ID")
            sets[sid] = (gid, set_type, count)
        elif kind == "A" and len(p) == 3:
            sid, aid, category = map(int, p)
            if (sid, aid) in achievements or sid not in sets:
                raise ValueError("invalid achievement ID")
            achievements[sid, aid] = {"category": category, "direct": set(), "indirect": [],
                                       "parse_error": False}
        elif kind in {"D", "I", "E"}:
            key = tuple(map(int, p[:2]))
            item = achievements[key]
            if kind == "D" and len(p) == 4:
                address, size = int(p[2], 16), int(p[3])
                if size not in {1,2,4} or address < 0 or address > 0xffffffff:
                    raise ValueError("invalid scan operand")
                item["direct"].add((address, size))
            elif kind == "I" and len(p) == 3:
                size = int(p[2])
                if size not in {1,2,4}:
                    raise ValueError("invalid indirect width")
                item["indirect"].append(size)
            elif kind == "E" and len(p) == 2:
                item["parse_error"] = True
            else:
                raise ValueError("unexpected scan record")
        else:
            raise ValueError("unexpected scan record")
    if not game or len(game) != 2 or game[1] != 5:
        raise ValueError("not a GBA set")
    for sid, (_, _, count) in sets.items():
        if sum(key[0] == sid for key in achievements) != count:
            raise ValueError("incomplete scanner output")
    return game, sets, achievements

def report(body, scanner, snapshots, fixed, dynamic, source, expected_hash):
    raw = json.loads(body)
    if not isinstance(raw, dict) or raw.get("Success") is not True or not isinstance(raw.get("Sets"), list):
        raise ValueError("not a successful achievementsets response")
    proc = subprocess.run([str(scanner)], input=body, capture_output=True, check=True, timeout=60)
    game, sets, scan = parse_scanner(proc.stdout.decode("ascii"))
    metadata = {}
    set_titles = {}
    for subset in raw["Sets"]:
        sid = subset["AchievementSetId"]
        set_titles[sid] = subset.get("Title") or raw["Title"]
        for achievement in subset["Achievements"]:
            key = (sid, achievement["ID"])
            if key in metadata:
                raise ValueError("duplicate input achievement")
            metadata[key] = achievement
    if set(scan) != set(metadata) or set(sets) != set(set_titles):
        raise ValueError("input and parsed achievement IDs differ")
    rows = []
    possible = normalize_ranges(fixed + dynamic) if fixed is not None else None
    for (sid, aid), item in sorted(scan.items()):
        a = metadata[sid, aid]
        direct = []
        for address, size in sorted(item["direct"]):
            if snapshots:
                matched = sum(contains(regions, address, size) for _, regions in snapshots)
                status = "sampled_mapped" if matched == len(snapshots) else "sampled_gap"
            elif fixed is not None:
                matched = None
                status = ("fixed_mapped" if contains(fixed, address, size) else
                          "relocation_review" if contains(possible, address, size) else "fixed_gap")
            else:
                matched, status = None, "not_assessed"
            direct.append({"address": f"0x{address:08X}", "bytes": size,
                           "status": status, "snapshots_mapped": matched})
        gaps = sum(d["status"] in {"sampled_gap", "fixed_gap"} for d in direct)
        relocation = sum(d["status"] == "relocation_review" for d in direct)
        if item["parse_error"] or (not direct and not item["indirect"]):
            state = "parse_or_no_memory_review"
        elif gaps:
            state = "direct_gap"
        elif item["indirect"]:
            state = "indirect_review"
        elif relocation:
            state = "relocation_review"
        elif snapshots:
            state = "direct_mapped_in_samples"
        elif fixed is not None:
            state = "direct_fixed_mapped"
        else:
            state = "not_assessed"
        rows.append({"set_id": sid, "set_title": set_titles[sid], "set_type": sets[sid][1],
                     "achievement_id": aid, "title": a["Title"], "category": item["category"],
                     "definition_sha256": hashlib.sha256(a["MemAddr"].encode()).hexdigest(),
                     "status": state, "direct_gaps": gaps,
                     "indirect_widths": item["indirect"], "direct": direct})
    return {"game_id": game[0], "game_title": raw["Title"], "input_source": source,
            "expected_original_rom_md5": expected_hash, "set_response_sha256": hashlib.sha256(body).hexdigest(),
            "snapshot_count": len(snapshots), "fixed_map_available": fixed is not None,
            "base_core_count": sum(r["set_type"] == 0 and r["category"] == 3 for r in rows),
            "summary": dict(Counter(r["status"] for r in rows)), "achievements": rows,
            "limitations": "Static coverage only; no values or trigger behavior verified. Dynamic reads always require runtime comparison. Local JSON provenance is not verified."}

def write_report(result, directory):
    directory.mkdir(parents=True, exist_ok=True)
    (directory/"coverage.json").write_text(json.dumps(result, indent=2, ensure_ascii=False)+"\n", encoding="utf-8")
    # Escape spreadsheet formula prefixes in externally supplied titles.
    safe = lambda s: "'" + s if isinstance(s, str) and s.lstrip().startswith(("=","+","-","@")) or isinstance(s, str) and s.startswith(("\t","\r","\n")) else s
    with (directory/"achievements.csv").open("w", newline="", encoding="utf-8") as f, \
         (directory/"operands.csv").open("w", newline="", encoding="utf-8") as g:
        aw = csv.writer(f)
        ow = csv.writer(g)
        aw.writerow(["Set ID","Set","Achievement ID","Achievement","Category","Coverage","Direct reads","Direct gaps","Indirect reads","Definition SHA256"])
        ow.writerow(["Set ID","Achievement ID","Kind","Address","Bytes","Coverage","Snapshots mapped"])
        for row in result["achievements"]:
            sid, aid = row["set_id"], row["achievement_id"]
            aw.writerow([sid, safe(row["set_title"]), aid, safe(row["title"]), row["category"],
                         row["status"], len(row["direct"]), row["direct_gaps"], len(row["indirect_widths"]),
                         row["definition_sha256"]])
            for operand in row["direct"]:
                ow.writerow([sid, aid, "direct", operand["address"], operand["bytes"],
                             operand["status"], operand["snapshots_mapped"]])
            for width in row["indirect_widths"]:
                ow.writerow([sid, aid, "indirect", "", width, "runtime_review", ""])

def main():
    p = argparse.ArgumentParser(description=__doc__)
    src = p.add_mutually_exclusive_group(required=True)
    src.add_argument("--set-json", type=Path, help="local authentic achievementsets response")
    src.add_argument("--fetch", action="store_true", help="explicit authenticated read-only fetch")
    identity = p.add_mutually_exclusive_group()
    identity.add_argument("--rom", type=Path, help="verify clean original English ROM locally")
    identity.add_argument("--game-hash", help="official original GBA hash for inventory only; no ROM-file verification")
    p.add_argument("--map-header", type=Path, help="verified original symbol header (fixed coverage only)")
    p.add_argument("--map-log", type=Path, help="developer diagnostic log with complete map snapshots")
    exe = p.add_mutually_exclusive_group(required=True)
    exe.add_argument("--scanner", type=Path, help="already compiled pinned host scanner")
    exe.add_argument("--rcheevos", type=Path, help="verified pinned rcheevos source directory")
    p.add_argument("--cc", default="cc")
    p.add_argument("--out", type=Path, required=True)
    args = p.parse_args()
    try:
        expected = None
        hash_provenance = "none"
        if args.game_hash:
            if not re.fullmatch(r"[0-9a-fA-F]{32}", args.game_hash):
                raise ValueError("expected a 32-hex-character GBA ROM MD5")
            expected = args.game_hash.lower()
            hash_provenance = "tester-supplied hash; no original file verified"
        if args.rom:
            rom = bounded_read(args.rom, 16*1024*1024)
            if len(rom) != 16*1024*1024 or hashlib.sha1(rom).hexdigest() != ROM_SHA1:
                raise ValueError("clean English Emerald ROM mismatch")
            expected = hashlib.md5(rom, usedforsecurity=False).hexdigest()
            del rom
            hash_provenance = "verified original ROM file"
        fixed = dynamic = None
        if args.map_header:
            h, fixed, dynamic = header_ranges(bounded_read(args.map_header, 65536).decode("ascii"))
            if expected and expected != h:
                raise ValueError("ROM and map header hash differ")
            expected = h
            if not args.rom: hash_provenance = "verified-map header supplied by tester"
        snapshots, dropped = [], 0
        if args.map_log:
            snapshots, dropped = snapshot_maps(bounded_read(args.map_log, MAX_LOG).decode(errors="replace"))
            if not snapshots:
                raise ValueError("no complete valid map snapshots in log")
            hashes = {h for h, _ in snapshots}
            if len(hashes) != 1 or expected and expected not in hashes:
                raise ValueError("mixed or mismatched original ROM hashes in log")
            expected = next(iter(hashes))
            if not args.rom and not args.map_header: hash_provenance = "diagnostic snapshot metadata"
        if args.fetch:
            if not expected or not (args.rom or args.game_hash or args.map_header):
                raise ValueError("--fetch requires --rom, --game-hash or verified --map-header")
            body = fetch_set(expected)
            source = ("live authenticated fetch by verified original ROM hash" if args.rom else
                      "live authenticated fetch by supplied original game hash; ROM file unverified")
        else:
            body = bounded_read(args.set_json, MAX_BODY)
            source = "local JSON supplied by tester; provenance unverified"
        with tempfile.TemporaryDirectory() as tmp:
            scanner = args.scanner
            if scanner is None:
                scanner = Path(tmp)/"ra_operand_scan"
                build_scanner(args.rcheevos, scanner, args.cc)
            result = report(body, scanner.resolve(), snapshots, fixed, dynamic, source, expected)
        result["incomplete_snapshots_discarded"] = dropped
        result["hash_provenance"] = hash_provenance
        write_report(result, args.out)
        print(f"{result['game_title']}: {len(result['achievements'])} achievements ({result['base_core_count']} base core).")
        for status, count in sorted(result["summary"].items()):
            print(f"  {status}: {count}")
        print(f"Complete snapshots: {len(snapshots)}; incomplete discarded: {dropped}")
        print("Static coverage only. No achievements submitted; no game memory values tested.")
        return 0
    except (ValueError, KeyError, TypeError, OSError, subprocess.SubprocessError) as exc:
        # Do not print subprocess input/response bodies, which may contain
        # unexpected upstream fields. Generic diagnostic for parser failures.
        if isinstance(exc, subprocess.CalledProcessError):
            p.exit(1, "Coverage scanner/build failed; check pinned source and valid GBA set.\n")
        p.exit(1, f"Coverage audit failed: {exc}\n")
if __name__ == "__main__":
    raise SystemExit(main())
