#!/usr/bin/env python3
"""Portable preview path and packaging regressions using synthetic files only."""
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from build_ra_private_preview import APP, SUPPORTED, install_private, validate_pack, validate_stage
from emerald3ds_builder import pak
from ra_native_game_runner_test import fake_engine

SRC = ROOT / "3ds_port/src"
INC = ROOT / "3ds_port/include"
# Parse comments and string literals separately to avoid mistaking a path in
# documentation for a runtime write. All normal/preview filesystem literals
# must go through the shared directory macros, including debug paths.
tokens = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"', re.S)
unscoped = []
for subtree in (SRC, INC):
    for path in subtree.rglob("*"):
        if path.suffix not in (".c", ".h", ".inc") or path.name == "3ds_data_paths.h":
            continue
        for token in tokens.findall(path.read_text(encoding="utf-8")):
            if token.startswith('"') and ("/3ds/emerald3ds/" in token or
                                        token == '"sdmc:/3ds/emerald3ds"'):
                unscoped.append((str(path.relative_to(ROOT)), token))
assert not unscoped, f"Unscoped normal installation paths: {unscoped}"

compat = (SRC / "3ds_compat.c").read_text()
migration = re.search(r"static void MigrateOldSave\(void\)\n\{.*?\n\}", compat, re.S)
assert migration and "#if CTR_DATA_LEGACY_SAVE_MIGRATION" in migration.group()
defs = re.search(r'#define CTR_SAVE_PATH[^\n]*\n.*?#define CTR_OLD_SAVE_PATH[^\n]*\n#endif', compat, re.S)
assert defs
with tempfile.TemporaryDirectory(prefix="ra-preview-isolation-") as dirname:
    tmp = Path(dirname)
    c = tmp / "test.c"
    c.write_text('#include <stdio.h>\n#include <errno.h>\n#include <string.h>\n#include <assert.h>\n'
                 '#include "3ds_data_paths.h"\n#define CtrLog_Write(...) ((void)0)\n'
                 + defs.group() + '\nstatic const char *sSavePath;\n' + migration.group()
                 + '\nint main(void){MigrateOldSave();assert(!strcmp(sSavePath,CTR_SAVE_PATH));return 0;}\n')
    for preview in (False, True):
        root = tmp / ("preview" if preview else "ordinary")
        legacy = root / "sdmc:/3ds/pokeemerald/pokeemerald.sav"
        normal = root / "sdmc:/3ds/emerald3ds/emerald3ds.sav"
        isolated = root / "sdmc:/3ds/emerald3ds-ra-preview/emerald3ds.sav"
        for path in (legacy, normal, isolated):
            path.parent.mkdir(parents=True, exist_ok=True)
        legacy.write_bytes(b"legacy fixture")
        if preview:
            normal.write_bytes(b"normal fixture")
        exe = tmp / ("preview-test" if preview else "normal-test")
        cc = ["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-I" + str(INC)]
        if preview:
            cc.append("-DCTR_RA_PREVIEW=1")
        subprocess.run([*cc, str(c), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], cwd=root, check=True)
        if preview:
            assert legacy.read_bytes() == b"legacy fixture"
            assert normal.read_bytes() == b"normal fixture"
            assert not isolated.exists()
        else:
            assert not legacy.exists() and normal.read_bytes() == b"legacy fixture"

    stage = tmp / "engine"
    (stage / "engine").mkdir(parents=True)
    (stage / "engine/abi.bin").write_bytes(struct.pack("<I", 42))
    (stage / "engine/build_id.bin").write_bytes(b"fixture")
    (stage / "boot.txt").write_bytes(b"fixture")
    classification = tmp / "classification.txt"
    classification.write_text("engine   engine/abi.bin\nengine   engine/build_id.bin\nengine   boot.txt\n")
    assert validate_stage(stage, classification) == 42
    source = tmp / "private.pak"
    pak.write_pak(source, [("maps/fixture.bin", b"authored synthetic data")], 42, SUPPORTED)
    assert validate_pack(source, 42) == 1
    engine = tmp / "preview.3dsx"
    engine.write_bytes(fake_engine(42, preview=True))
    out = tmp / "private-install"
    install_private(engine, source, 42, out)
    assert (out / "3ds" / APP / "emerald3ds.pak").read_bytes() == source.read_bytes()
    assert (out / "3ds" / APP / "debug.txt").is_file()
    assert not (out / "3ds" / "emerald3ds").exists()
    ordinary = tmp / "ordinary.3dsx"
    ordinary.write_bytes(fake_engine(42))
    for action in (lambda: validate_pack(source, 43),
                   lambda: install_private(ordinary, source, 42, tmp / "wrong-engine"),
                   lambda: install_private(engine, source, 42, out)):
        try:
            action()
        except (ValueError, FileExistsError):
            pass
        else:
            raise AssertionError("accepted wrong ABI or existing private output")
    bad = tmp / "bad.pak"
    raw = bytearray(source.read_bytes())
    # Payload begins at the offset encoded by the header.
    payload = struct.unpack_from("<Q", raw, 48)[0]
    raw[payload] ^= 1
    bad.write_bytes(raw)
    try:
        install_private(engine, bad, 42, tmp / "corrupt-install")
    except pak.PakError:
        assert not (tmp / "corrupt-install").exists()
    else:
        raise AssertionError("accepted corrupt pack")
    (stage / "data.embedded").write_text("embedded")
    classification.write_text(classification.read_text() + "data data.embedded\n")
    try:
        validate_stage(stage, classification)
    except ValueError:
        pass
    else:
        raise AssertionError("accepted embedded game data")
print("Preview isolation: normal migration, private save preservation, local pack validation and engine-only staging passed")
