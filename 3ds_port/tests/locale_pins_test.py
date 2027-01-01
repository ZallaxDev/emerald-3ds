#!/usr/bin/env python3
"""Every source the locale catalogs are pinned to is the tree's own: a source
edited without moving its catalogs stops that language's build, hours into a
release. No ROM needed."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tree", type=Path, required=True)
    tree = parser.parse_args().tree.resolve()
    hashes, stale, pins = {}, [], 0
    for path in sorted((tree / "tools/locales").glob("*.json.gz")):
        manifest = json.loads(gzip.decompress(path.read_bytes()))
        for part in ("files", "untranslated"):
            for relative, entry in manifest.get(part, {}).items():
                if relative not in hashes:
                    source = tree / relative
                    hashes[relative] = (hashlib.sha256(source.read_text(encoding="utf-8").encode()).hexdigest()
                                        if source.exists() else None)
                pins += 1
                if hashes[relative] != entry["sha256"]:
                    stale.append("%s (%s): %s" % (path.name, part, relative))
    if stale or not pins:
        raise SystemExit("locale pins: FAIL, move them with tools/rebase_locale_manifests.py:\n  "
                         + "\n  ".join(stale or ["no catalog found"]))
    print("locale pins: PASS (%d pins)" % pins)


if __name__ == "__main__":
    main()
