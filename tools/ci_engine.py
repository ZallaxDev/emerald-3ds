"""Small, testable helpers for the CI decision and shared asset fingerprints."""
from __future__ import annotations

import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tomllib

from docker_release import image_spec

# Conservative allowlist: Markdown under docs/ or the ordinary top-level
# documentation. Workflow, license, build and source changes always build.
ROOT_DOCS = {"README.md", "CHANGELOG.md", "CONTRIBUTING.md"}
SPATIAL_FILES = (
    "romfs/voxel/regions.bin",
    "romfs/voxel/signposts.bin",
    "romfs/voxel/buildings.bin",
    "romfs/voxel/windowlights.bin",
    "romfs/voxel/relief.bin",
    "romfs/voxel/trees.rgba5551",
    "romfs/voxel/meshes.bin",
    "romfs/stage/leaves.bin",
)


def documentation_only(paths: list[str]) -> bool:
    return bool(paths) and all(
        p in ROOT_DOCS or (p.startswith("docs/") and p.endswith(".md"))
        for p in paths
    )


def needs_engine_build(event: str, base: str, head: str, *, cwd: Path | None = None) -> bool:
    if event != "pull_request" or not base or not head:
        return True
    # The checkout is the PR merge commit. Compare against its base; do not
    # trust an incomplete file list or mistake a rename for docs-only.
    result = subprocess.run(
        ["git", "diff", "--name-only", "--no-renames", "-z", base, head, "--"],
        cwd=cwd, capture_output=True,
    )
    if result.returncode:
        return True
    paths = [os.fsdecode(p) for p in result.stdout.split(b"\0") if p]
    return not documentation_only(paths)


def release_versions() -> str:
    """GitHub output records for the exact pinned release environment."""
    root = Path(__file__).resolve().parents[1]
    lock = tomllib.loads((root / "upstream.lock").read_text(encoding="utf-8"))
    python = lock["python"]
    tag, args = image_spec(lock)
    version = python["image"].removeprefix("python:").split("-", 1)[0]
    return "\n".join((
        f"python={version}",
        f"pillow={python['pillow']}",
        f"python_image={args['PYTHON_IMAGE']}",
        f"devkit_image={args['DEVKITARM_IMAGE']}",
        f"image_key={tag.split(':', 1)[1]}",
    )) + "\n"


def parallelism(cpus: int, memory_bytes: int) -> tuple[int, int]:
    """Bound make and nested geometry workers by CPU and memory budgets."""
    # Conservatively budget 2 GiB per make slot and 3 GiB per geometry worker.
    gib = 1024 ** 3
    return (max(1, min(8, cpus, memory_bytes // (2 * gib))),
            max(1, min(8, cpus, memory_bytes // (3 * gib))))


def select_geometry_workers(budget: tuple[int, int], requested: str) -> tuple[int, int]:
    """Allow a manual lower worker count without exceeding the safe budget."""
    if requested == "auto":
        return budget
    if requested not in {"1", "2", "3", "4", "6", "8"}:
        raise ValueError("Invalid geometry worker limit")
    workers = int(requested)
    if workers > budget[1]:
        raise ValueError(f"Geometry worker limit {workers} exceeds runner budget {budget[1]}")
    return budget[0], workers


def runner_resources() -> tuple[int, int]:
    cpus = len(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else (os.cpu_count() or 1)
    memory = os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES")
    # Linux containers can see host resources beyond their cgroup allowance.
    try:
        quota, period = Path("/sys/fs/cgroup/cpu.max").read_text().split()
        if quota != "max":
            cpus = min(cpus, max(1, int(quota) // int(period)))
    except (OSError, ValueError):
        pass
    try:
        limit = Path("/sys/fs/cgroup/memory.max").read_text().strip()
        if limit != "max":
            memory = min(memory, int(limit))
    except (OSError, ValueError):
        pass
    return parallelism(cpus, memory)


def spatial_manifest(port: Path) -> str:
    # Do not upload ROMFS bytes, only hashes. Exclude the ABI and link ID
    # (deliberately different between stereo modes / random per link).
    records = []
    for name in SPATIAL_FILES:
        path = port / name
        if not path.is_file() or path.stat().st_size == 0:
            raise ValueError(f"Missing or empty spatial output: {name}")
        with path.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        records.append(f"{digest}  {name}")
    return "\n".join(records) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    changed = commands.add_parser("needs-build")
    changed.add_argument("--event", required=True)
    changed.add_argument("--base", default="")
    changed.add_argument("--head", default="HEAD")
    commands.add_parser("release-versions")
    resources = commands.add_parser("build-resources")
    resources.add_argument("--geometry-workers", default="auto")
    manifest = commands.add_parser("spatial-manifest")
    manifest.add_argument("port", type=Path)
    args = parser.parse_args()
    if args.command == "needs-build":
        print(str(needs_engine_build(args.event, args.base, args.head)).lower())
    elif args.command == "release-versions":
        print(release_versions(), end="")
    elif args.command == "build-resources":
        print(*select_geometry_workers(runner_resources(), args.geometry_workers))
    else:
        print(spatial_manifest(args.port), end="")


if __name__ == "__main__":
    main()
