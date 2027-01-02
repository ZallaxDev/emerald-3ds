#!/usr/bin/env python3
"""Offline mGBA/libretro reference RAM reader. No audio, video, networking,
RetroAchievements login, or save export. Only user-supplied clean ROM.
"""
from __future__ import annotations

import argparse
import ctypes as C
import hashlib
import json
from pathlib import Path
import re
import tempfile
import zipfile
import os
import struct

ROM_SHA1 = "f3ae088181bf583e55daf962a92bb46f4f1d07b7"
ROM_MD5 = "605b89b67018abcea91e693a4dd25be3"
RAM = {0x03000000: 0x8000, 0x02000000: 0x40000}
BUTTONS = {"b": 0, "select": 2, "start": 3, "up": 4, "down": 5,
           "left": 6, "right": 7, "a": 8, "l": 10, "r": 11}
ENV = C.CFUNCTYPE(C.c_bool, C.c_uint, C.c_void_p)
VIDEO = C.CFUNCTYPE(None, C.c_void_p, C.c_uint, C.c_uint, C.c_size_t)
AUDIO = C.CFUNCTYPE(None, C.c_int16, C.c_int16)
BATCH = C.CFUNCTYPE(C.c_size_t, C.c_void_p, C.c_size_t)
POLL = C.CFUNCTYPE(None)
INPUT = C.CFUNCTYPE(C.c_int16, C.c_uint, C.c_uint, C.c_uint, C.c_uint)

class MemoryDescriptor(C.Structure):
    _fields_ = [("flags", C.c_uint64), ("ptr", C.c_void_p),
                ("offset", C.c_size_t), ("start", C.c_size_t),
                ("select", C.c_size_t), ("disconnect", C.c_size_t),
                ("len", C.c_size_t), ("addrspace", C.c_char_p)]

class MemoryMap(C.Structure):
    _fields_ = [("descriptors", C.POINTER(MemoryDescriptor)),
                ("num_descriptors", C.c_uint)]

class GameInfo(C.Structure):
    _fields_ = [("path", C.c_char_p), ("data", C.c_void_p),
                ("size", C.c_size_t), ("meta", C.c_char_p)]

class CoreInfo(C.Structure):
    _fields_ = [("library_name", C.c_char_p), ("library_version", C.c_char_p),
                ("valid_extensions", C.c_char_p), ("need_fullpath", C.c_bool),
                ("block_extract", C.c_bool)]

class Reference:
    def __init__(self, core: Path, rom: Path):
        self.work = tempfile.TemporaryDirectory(prefix="ra-reference-")
        self.directory = self.work.name.encode()
        self.maps = {}
        self.keys = set()
        self.frames = 0
        self.loaded = False
        self.initialized = False
        self.error = None
        self.rom = rom.read_bytes()
        if (len(self.rom) != 16 * 1024 * 1024
                or hashlib.sha1(self.rom).hexdigest() != ROM_SHA1
                or hashlib.md5(self.rom, usedforsecurity=False).hexdigest() != ROM_MD5):
            self.work.cleanup()
            raise ValueError("only the supported clean English ROM is accepted")
        self.lib = C.CDLL(str(core.resolve()))
        self._callbacks = [ENV(self._environment), VIDEO(lambda *_: None),
                           AUDIO(lambda *_: None), BATCH(lambda _, n: n),
                           POLL(lambda: None), INPUT(self._input)]
        setters = ["retro_set_environment", "retro_set_video_refresh",
                   "retro_set_audio_sample", "retro_set_audio_sample_batch",
                   "retro_set_input_poll", "retro_set_input_state"]
        for name, cb in zip(setters, self._callbacks):
            fn = getattr(self.lib, name)
            fn.argtypes, fn.restype = [type(cb)], None
            fn(cb)
        self.lib.retro_api_version.restype = C.c_uint
        if self.lib.retro_api_version() != 1:
            raise ValueError("unsupported libretro API")
        self.lib.retro_get_system_info.argtypes = [C.POINTER(CoreInfo)]
        ci = CoreInfo()
        self.lib.retro_get_system_info(C.byref(ci))
        if not ci.library_name or ci.library_name.lower() != b"mgba":
            raise ValueError("expected mGBA core")
        if ci.need_fullpath:
            raise ValueError("core must accept an in-memory ROM")
        self.core_version = ci.library_version.decode("ascii", "replace")
        for name in ["retro_init", "retro_deinit", "retro_run", "retro_reset", "retro_unload_game"]:
            fn = getattr(self.lib, name)
            fn.argtypes, fn.restype = [], None
        self.lib.retro_load_game.argtypes = [C.POINTER(GameInfo)]
        self.lib.retro_load_game.restype = C.c_bool
        self.rom_buffer = C.create_string_buffer(self.rom)
        try:
            self.lib.retro_init()
            self.initialized = True
            info = GameInfo(b"reference.gba", C.cast(self.rom_buffer, C.c_void_p),
                            len(self.rom), None)
            self.loaded = self.lib.retro_load_game(C.byref(info))
            if not self.loaded or set(self.maps) != set(RAM) or self.error:
                raise ValueError(self.error or "core did not expose both work-RAM ranges")
        except BaseException:
            self.close()
            raise

    def _environment(self, command, data):
        try:
            if command == (36 | 0x10000):  # SET_MEMORY_MAPS
                maps = C.cast(data, C.POINTER(MemoryMap)).contents
                if maps.num_descriptors > 128:
                    raise ValueError("invalid memory descriptor count")
                candidate = {}
                for n in range(maps.num_descriptors):
                    d = maps.descriptors[n]
                    if d.start not in RAM:
                        continue
                    if d.start in candidate or d.len != RAM[d.start] or not d.ptr or d.offset:
                        raise ValueError("unexpected work-RAM descriptor")
                    candidate[d.start] = d.ptr
                self.maps = candidate
                return True
            if command in (9, 31):  # private temporary system/save directories
                C.cast(data, C.POINTER(C.c_char_p))[0] = self.directory
                return True
            if command in (3, 17, 42 | 0x10000):
                if data and command != (42 | 0x10000):
                    C.cast(data, C.POINTER(C.c_bool))[0] = False
                return True
            if command == (47 | 0x10000):  # request no video/audio
                C.cast(data, C.POINTER(C.c_uint))[0] = 0
                return True
            if command == 52:  # legacy options API
                C.cast(data, C.POINTER(C.c_uint))[0] = 0
                return True
            return command == 10  # ignore pixel format, discard video
        except Exception as exc:
            self.error = str(exc)
            return False

    def _input(self, port, device, index, button):
        if port or device != 1 or index:
            return 0
        if button == 256:
            return sum(1 << b for b in self.keys)
        return int(button in self.keys)

    def step(self, frames: int, buttons=()):
        if not 1 <= frames <= 60000 or not self.loaded:
            raise ValueError("invalid step")
        self.keys = {BUTTONS[b] for b in buttons}
        try:
            for _ in range(frames):
                self.lib.retro_run()
                self.frames += 1
                if self.error:
                    raise ValueError(self.error)
        finally:
            self.keys.clear()

    def read(self, guest: int, count: int) -> bytes:
        for base, size in RAM.items():
            offset = guest - base
            if 0 <= offset < size and 0 < count <= size - offset:
                return C.string_at(self.maps[base] + offset, count)
        raise ValueError("reference read outside work RAM")

    def close(self):
        if self.loaded:
            self.lib.retro_unload_game()
            self.loaded = False
        if self.initialized:
            self.lib.retro_deinit()
            self.initialized = False
        self.maps.clear()
        self.work.cleanup()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


def read_map(path):
    from gen_ra_memory_map import SYMBOLS, ram_offset
    s = path.read_text(encoding="ascii")
    expected_hash = re.search(r'^#define RA_ROM_MD5 "([0-9a-f]{32})"$', s, re.M)
    if not expected_hash or expected_hash[1] != ROM_MD5:
        raise ValueError("wrong original identity")
    if not re.search(r'^#define RA_MAP_IS_(?:VERIFIED|REFERENCE_CHECKED) 1$', s, re.M):
        raise ValueError("reference map must be checked")
    result = {}
    for name, size in SYMBOLS.items():
        a = re.findall(rf"^#define RA_ADDR_{name} 0x([0-9a-f]+)u$", s, re.M)
        n = re.findall(rf"^#define RA_SIZE_{name} 0x([0-9a-f]+)u$", s, re.M)
        if len(a) != 1 or len(n) != 1 or int(n[0], 16) != size:
            raise ValueError(f"invalid map symbol: {name}")
        addr = int(a[0], 16)
        ram_offset(addr, size)
        result[name] = (addr, size)
    return result


def load_direct_audit(path):
    # Reuse the previous read-only report; no login or raw definitions.
    with zipfile.ZipFile(path) as z:
        f = z.getinfo("coverage.json")
        if f.file_size > 4 * 1024 * 1024:
            raise ValueError("oversized coverage report")
        report = json.loads(z.read(f))
    if report.get("expected_original_rom_md5") != ROM_MD5:
        raise ValueError("coverage report has wrong original identity")
    from ra_checkpoint_compare import guest
    operands = []
    for a in report["achievements"]:
        if a["set_type"] != 0 or a["category"] != 3:
            continue
        for d in a["direct"]:
            addr, n = int(d["address"], 16), int(d["bytes"])
            guest(addr,n)
            if n not in (1,2,4):
                raise ValueError("unexpected direct read width")
            operands.append((addr,n))
    if not operands or len(operands) > 10000:
        raise ValueError("invalid official operand inventory")
    return operands


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--core", type=Path, required=True)
    p.add_argument("--rom", type=Path, required=True)
    p.add_argument("--map", type=Path, required=True)
    p.add_argument("--script", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--native-checkpoint", type=Path, action="append", default=[],
                   help="local native digest checkpoint; labels must match script")
    p.add_argument("--audit-zip", type=Path, help="previous private real-set audit, for offline direct-read replay")
    p.add_argument("--code-notes-json", type=Path,
                   help="optional previously retrieved public RA code notes for indirect-address probes")
    p.add_argument("--native-probe-fixture", type=Path,
                   help="write private reviewed RAM vectors for the ROM-free 3DS bridge tester (never upload)")
    p.add_argument("--host-bridge-library", type=Path,
                   help="optional host-only bridge smoke test (not actual native gameplay)")
    args = p.parse_args()
    symbols = read_map(args.map)
    script = json.loads(args.script.read_text())
    if not isinstance(script, list) or len(script) > 1000:
        p.error("invalid reference input script")
    from ra_checkpoint_compare import read_checkpoint, compare
    templates = {}
    for path in args.native_checkpoint:
        cp = read_checkpoint(path)
        if cp[0] in templates:
            p.error("duplicate native checkpoint label")
        templates[cp[0]] = cp
    direct_reads = load_direct_audit(args.audit_zip) if args.audit_zip else []
    from ra_host_bridge import note_probes
    probes = note_probes(args.code_notes_json) if args.code_notes_json else []
    if (args.audit_zip or args.code_notes_json or args.native_probe_fixture) and not args.host_bridge_library:
        p.error("operand/notes replay requires --host-bridge-library")
    native_cases = [] if args.native_probe_fixture else None
    checkpoints = []
    with Reference(args.core, args.rom) as ref:
        for step in script:
            repeat = step.get("repeat", 1)
            release = step.get("release", 0)
            if not isinstance(repeat, int) or not 1 <= repeat <= 1000 or not 0 <= release <= 60000:
                p.error("invalid repeated input step")
            if ref.frames + repeat * (step["frames"] + release) > 200000:
                p.error("reference script exceeds frame budget")
            for _ in range(repeat):
                ref.step(step["frames"], step.get("buttons", []))
                if release:
                    ref.step(release)
            if step.get("checkpoint"):
                # Only explicit fixed scalar and pointer metadata; no save or ROM dump.
                row = {"checkpoint": step["checkpoint"], "frame": ref.frames}
                for name in ["sPlayTimeCounterState", "gSaveBlock1Ptr", "gSaveBlock2Ptr",
                             "gPokemonStoragePtr", "gPlayerPartyCount", "gEnemyPartyCount",
                             "gBattleOutcome"]:
                    a,n = symbols[name]
                    row[name] = int.from_bytes(ref.read(a,n),"little")
                if row["checkpoint"] in templates:
                    row["native_comparison"] = compare(ref, symbols, templates.pop(row["checkpoint"]))
                if args.host_bridge_library:
                    from ra_host_bridge import exercise
                    # This is a structural test using observed reference state
                    # with synthetic native allocation relocation. It is NOT a
                    # native emulator/hardware gameplay trace.
                    row["host_bridge_smoke"] = exercise(ref, symbols, args.host_bridge_library, direct_reads, probes, native_cases)
                checkpoints.append(row)
        if templates:
            p.error("unmatched native checkpoint labels")
        result = {"core": ref.core_version, "rom_md5": ROM_MD5, "checkpoints": checkpoints}
    if args.native_probe_fixture:
        if not 0 < len(native_cases) <= 16:
            p.error("native fixture must have 1–16 cases")
        data = bytearray(b"RAPROBE1" + struct.pack("<I", len(native_cases)))
        for shift, regions, reads in native_cases:
            if not 0 < len(regions) <= 124 or not 0 < len(reads) <= 2048 or sum(len(b) for _,b in regions) > 128*1024:
                p.error("native fixture exceeds bounds")
            data += struct.pack("<III",len(regions),len(reads),shift)
            for addr,b in regions:
                data += struct.pack("<II",addr,len(b))+b
            for addr,n,h in reads:
                data += struct.pack("<IIQ",addr,n,h)
        fd = os.open(args.native_probe_fixture, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "wb") as out:
            out.write(data)
    args.out.write_text(json.dumps(result, indent=2) + "\n")
    print(f"{len(checkpoints)} offline reference checkpoints, no media or account access.")
