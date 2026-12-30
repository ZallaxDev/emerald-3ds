"""Cache only pinned upstream host-tool executables, never game objects/assets."""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import shutil

TOOLS = ("bin2c", "gbafix", "gbagfx", "jsonproc", "mapjson", "mid2agb",
         "preproc", "ramscrgen", "rsfont", "scaninc", "wav2agb")


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def manifest(cache: Path) -> str:
    records = []
    for name in TOOLS:
        path = cache / name
        if not path.is_file() or path.is_symlink() or not path.stat().st_size:
            raise ValueError(f"Missing or invalid host tool: {name}")
        records.append(f"{digest(path)}  {name}\n")
    return "".join(records)


def restore(cache: Path, tree: Path) -> bool:
    # Validate the entire set before copying anything. A missed or corrupt
    # cache is only an optimization miss; normal make tools still runs.
    try:
        expected = (cache / "SHA256SUMS").read_text(encoding="ascii")
        if manifest(cache) != expected:
            raise ValueError("host-tool checksum mismatch")
    except (OSError, ValueError):
        return False
    for name in TOOLS:
        shutil.copyfile(cache / name, tree / "tools" / name / name)
        (tree / "tools" / name / name).chmod(0o755)
    return True


def save(cache: Path, tree: Path) -> None:
    cache.mkdir(parents=True, exist_ok=True)
    for name in TOOLS:
        path = tree / "tools" / name / name
        if not path.is_file() or path.is_symlink() or not path.stat().st_size:
            raise ValueError(f"Missing built host tool: {name}")
        shutil.copyfile(path, cache / name)
    (cache / "SHA256SUMS").write_text(manifest(cache), encoding="ascii")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("operation", choices=("restore", "save"))
    parser.add_argument("cache", type=Path)
    parser.add_argument("tree", type=Path)
    args = parser.parse_args()
    if args.operation == "restore":
        print("Host-tool cache: " + ("verified hit" if restore(args.cache, args.tree) else "miss; compiling normally"))
    else:
        save(args.cache, args.tree)
        print("Host-tool cache: manifest saved")


if __name__ == "__main__":
    main()
