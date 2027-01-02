#!/usr/bin/env python3
"""Build an isolated, read-only preview using an existing local prepared tree.

No downloads or bootstrap, no ROM or game data publication, and no use of
normal SD installation paths. The caller supplies an existing authorized
prepared source/data tree and a matching private data pack created locally.
"""
from __future__ import annotations
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import tomllib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "builder"))
from emerald3ds_builder import pak
from ra_native_game_runner import engine_info

APP = "emerald3ds-ra-preview"
SUPPORTED = bytes.fromhex("f3ae088181bf583e55daf962a92bb46f4f1d07b7")


def validate_stage(stage: Path, classification: Path) -> int:
    entries = {}
    for line in classification.read_text(encoding="utf-8").splitlines():
        kind, name = line.split(maxsplit=1)
        if kind != "engine" or name in entries or name == "data.embedded":
            raise ValueError("Preview RomFS contains non-engine or duplicate entries")
        entries[name] = kind
    paths = {x.relative_to(stage).as_posix() for x in stage.rglob("*") if x.is_file()}
    if paths != set(entries):
        raise ValueError("Preview RomFS manifest differs from actual staged files")
    if not {"engine/abi.bin", "engine/build_id.bin", "boot.txt"} <= paths:
        raise ValueError("Preview RomFS is missing required engine metadata")
    blob = (stage / "engine/abi.bin").read_bytes()
    if len(blob) != 4:
        raise ValueError("Invalid engine ABI")
    abi, = struct.unpack("<I", blob)
    if not abi:
        raise ValueError("Invalid zero engine ABI")
    return abi


def validate_pack(path: Path, abi: int) -> int:
    # Only read a user-supplied local pack. No download, publication or
    # extraction of its payloads. Validate every CRC before copying locally.
    with pak.PakReader(path) as reader:
        if reader.rom_sha1 != SUPPORTED or reader.abi != abi:
            raise ValueError("Local pack does not match this English preview engine ABI")
        return reader.verify()


def install_private(engine: Path, pack: Path, abi: int, out: Path) -> None:
    if out.exists():
        raise FileExistsError("Choose a new private output directory")
    if not engine.is_file() or engine.stat().st_size < 32:
        raise ValueError("Preview engine file is missing or incomplete")
    info = engine_info(engine)
    if not info["preview_marker"] or info["embedded_data"] or int(info["abi"], 16) != abi:
        raise ValueError("Engine is not an isolated, engine-only preview with the expected ABI")
    count = validate_pack(pack, abi)
    out.parent.mkdir(parents=True, exist_ok=True)
    # Stage atomically on the destination filesystem. Never address /3ds/
    # on the installed card or overwrite an existing user directory.
    temp = Path(tempfile.mkdtemp(prefix=".ra-preview-", dir=out.parent))
    try:
        app = temp / "3ds" / APP
        app.mkdir(parents=True)
        shutil.copy2(engine, app / (APP + ".3dsx"))
        local_pack = app / "emerald3ds.pak"
        shutil.copy2(pack, local_pack)
        if validate_pack(local_pack, abi) != count:
            raise ValueError("Copied private pack could not be verified")
        (app / "debug.txt").write_text("", encoding="ascii")
        (temp / "README.txt").write_text(
            "Private read-only RA test. Copy only the emerald3ds-ra-preview folder "
            "under 3ds/ to your SD card. Do not replace an existing installation. "
            "No achievement awards are sent. Keep the personal data pack private.\n"
            f"Engine ABI: {abi:08x}; verified pack entries: {count}\n",
            encoding="utf-8")
        if out.exists():
            raise FileExistsError("Private output already exists")
        temp.rename(out)
    finally:
        if temp.exists():
            shutil.rmtree(temp)


def prepared_tree(tree: Path) -> None:
    lock = tomllib.loads((ROOT / "upstream.lock").read_text(encoding="utf-8"))
    expected = lock["pokeemerald"]["commit"]
    actual = subprocess.check_output(["git", "-C", str(tree), "rev-parse", "HEAD"], text=True).strip()
    if actual != expected:
        raise ValueError("Prepared source uses the wrong pinned upstream commit")
    digest = hashlib.sha256()
    for patch in sorted((ROOT / "patches/pokeemerald").glob("*.patch")):
        digest.update(patch.name.encode())
        digest.update(patch.read_bytes())
    marker = tree / ".emerald3ds-patches"
    if not marker.is_file() or marker.read_text().strip() != digest.hexdigest():
        raise ValueError("Prepared source is missing this revision's exact patch marker")
    # Existing local authorized files only. A caller prepares this tree
    # independently; this script deliberately never fetches upstream data.
    if not (tree / "3ds_port").is_dir():
        raise ValueError("Prepared source tree is missing its port overlay")
    # No remote operation: overlay only code from the existing checkout.
    sys.path.insert(0, str(ROOT / "tools"))
    from bootstrap import sync_overlay
    sync_overlay(tree)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for arg in ("tree", "rom", "reference-elf", "rcheevos", "monocypher", "tls-prefix", "ca", "pack", "out"):
        ap.add_argument("--" + arg, type=Path, required=True)
    ap.add_argument("--ca-sha256", required=True)
    ap.add_argument("--reference-symbols-only", action="store_true",
                    help="Diagnostic-only metadata ELF; never a release map")
    ap.add_argument("--jobs", type=int, default=4)
    args = ap.parse_args()
    if args.jobs < 1 or args.jobs > 32:
        ap.error("--jobs must be between 1 and 32")
    for arg in ("tree", "rom", "reference_elf", "rcheevos", "monocypher", "tls_prefix", "ca", "pack", "out"):
        setattr(args, arg, getattr(args, arg).resolve())
    if args.out.exists():
        ap.error("--out must not already exist")
    if pak.sha1_of(args.rom) != SUPPORTED:
        ap.error("Only the supported original English ROM may be used")
    if hashlib.sha256(args.ca.read_bytes()).hexdigest() != args.ca_sha256.lower():
        ap.error("CA bundle fingerprint mismatch")
    prepared_tree(args.tree)
    port = args.tree / "3ds_port"
    if not (args.tls_prefix / "ra-tls-versions.txt").is_file():
        ap.error("Build the explicitly pinned TLS prefix first")
    old_umask = os.umask(0o077)
    try:
        with tempfile.TemporaryDirectory(prefix="ra-local-map-") as directory:
            map_path = Path(directory) / "map.h"
            cmd = [sys.executable, str(ROOT / "tools/gen_ra_memory_map.py"),
                   "--rom", str(args.rom), "--elf", str(args.reference_elf), "--out", str(map_path)]
            if args.reference_symbols_only:
                cmd.append("--reference-symbols-only")
            subprocess.run(cmd, check=True)
            flags = {"EMBED_DATA": "0", "DATA_BACKEND": "3", "PORT_LANG": "en",
                     "CTR_RA_PROFILE": "1", "CTR_RA_DIAGNOSTIC_MAP": str(map_path),
                     "CTR_RA_PREVIEW_DIR": str(args.rcheevos), "CTR_RA_VAULT_DIR": str(args.monocypher),
                     "CTR_RA_TLS_PREFIX": str(args.tls_prefix), "CTR_RA_ROOT_DER": str(args.ca),
                     "CTR_RA_ROOT_SHA256": args.ca_sha256.lower(), "PYTHON": sys.executable}
            subprocess.run(["make", "-C", str(port), "-j" + str(args.jobs),
                            "ra-preview-package", *[f"{k}={v}" for k,v in flags.items()]], check=True)
            dist = port / "dist/ra-preview"
            abi = validate_stage(port / "build/romfs_ra_preview", dist / "staging-classification.txt")
            install_private(dist / (APP + ".3dsx"), args.pack, abi, args.out)
    finally:
        os.umask(old_umask)
    print("Private preview staged successfully (do not upload the personal pack).")


if __name__ == "__main__":
    main()
