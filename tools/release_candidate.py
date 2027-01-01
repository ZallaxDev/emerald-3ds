#!/usr/bin/env python3
"""Verify an already-built, ROM-free distribution and release test evidence.

This never builds a ROM, launches a game, publishes a release or downloads
anything. On the maintainer's machine, verify exactly the files to upload and
create a checklist bound to those checksums. After the tests, validate the
completed evidence. The hosted release-candidate job validates the evidence
metadata again and independently reruns automated CI/packaging. Human results
are attestations, not automated hardware measurements.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import stat
import sys
import zipfile
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "builder"))
from emerald3ds_builder.webmanifest import MANIFEST_NAME, PAYLOAD_NAME, validate

CHECKS = {
    "emulator-clean-start": "Supported emulator: clean install, boot, settings and title.",
    "emulator-starter-battle": "Starter intro and repeated wild/trainer battles in classic and voxel modes, with audio.",
    "emulator-render-transitions": "2D/voxel/stereo toggles at normal and all supported fast-forward speeds; map and battle transitions.",
    "emulator-contest": "Complete a contest, receive the ribbon and return to the lobby.",
    "emulator-rayquaza": "Rayquaza intro in 2D and voxel modes; no corruption or freeze.",
    "emulator-save-migration": "Copy a previous-release save and settings, upgrade, load, save, exit, and reload; verify the original backup.",
    "emulator-soak": "At least 30 minutes of representative repeated battles, map transitions, menus and saving; no hangs or increasing memory use.",
    "old-2ds-audio": "Original 2DS/Old 3DS: boot with valid DSP setup, verify sound effects and audio continuity, and confirm missing/failed DSP is nonfatal.",
    "old-3ds-lifecycle": "Old-model 3DS/2DS: suspend/resume or system-menu return, settings, fast-forward, and representative heavy voxel maps.",
    "new-3ds-stereo": "New 3DS family: stereo on/off, voxel/classic switching, battle, suspend/resume and save/reload.",
    "windows-builder": "Clean Windows machine: current builder generates, installs and boots from the candidate release files.",
    "macos-builder": "Clean Apple Silicon macOS: current builder generates and installs the candidate, and installed files boot.",
    "web-builder": "Website local-payload flow with the actual candidate ZIP: build, save output, install and boot; retry a rejected input.",
    "locale-coverage": "All advertised variants boot, show the expected language and select the matching executable and data ABI.",
}
HASH = re.compile(r"[0-9a-f]{64}")
COMMIT = re.compile(r"[0-9a-f]{40}")
VERSION = re.compile(r"[0-9]+\.[0-9]+\.[0-9]+")


class CandidateError(ValueError):
    pass


def require(condition, why):
    if not condition:
        raise CandidateError(why)


def sha_stream(stream):
    digest = hashlib.sha256()
    while block := stream.read(1024 * 1024):
        digest.update(block)
    return digest.hexdigest()


def sha_file(path):
    require(path.is_file() and not path.is_symlink(), f"missing or nonregular asset: {path.name}")
    with path.open("rb") as stream:
        return sha_stream(stream)


def safe_file(name):
    p = PurePosixPath(name)
    return (bool(name) and not p.is_absolute() and "\\" not in name and ":" not in name
            and p.as_posix() == name and all(x not in ("", ".", "..") for x in p.parts)
            and not any(ord(c) < 32 for c in name))


def read_sums(path):
    require(path.is_file() and not path.is_symlink(), "SHA256SUMS.txt is missing or not a regular file")
    records = {}
    for line in path.read_text(encoding="ascii").splitlines():
        match = re.fullmatch(r"([0-9a-f]{64})  (.+)", line)
        require(match is not None, "invalid SHA256SUMS.txt record")
        digest, name = match.groups()
        require(safe_file(name) and name not in records and name != "SHA256SUMS.txt",
                f"unsafe or duplicate checksum path: {name}")
        require("/" not in name or name.startswith("payload/"), f"unexpected nested asset: {name}")
        records[name] = digest
    require(records, "empty SHA256SUMS.txt")
    return records


def zip_files(archive):
    files = {}
    for item in archive.infolist():
        name = item.filename.rstrip("/") if item.is_dir() else item.filename
        require(safe_file(name), f"unsafe ZIP member: {item.filename}")
        require(name not in files, f"duplicate ZIP member: {name}")
        files[name] = item
    return files


def zip_digest(archive, index, name, size=None):
    item = index.get(name)
    require(item is not None and not item.is_dir()
            and not stat.S_ISLNK(item.external_attr >> 16), f"missing or nonregular ZIP file: {name}")
    if size is not None:
        require(item.file_size == size, f"size mismatch: {name}")
    with archive.open(item) as stream:
        return sha_stream(stream)


def verify_dist(dist, version, *, synthetic=False, audit=True):
    """Return the verified attachment hashes, not the game files."""
    require(VERSION.fullmatch(version) or (synthetic and version == "0.0.0-synthetic"),
            "expected a release version like 0.7.0 (without v)")
    sums_path = dist / "SHA256SUMS.txt"
    records = read_sums(sums_path)
    attachments = {name: value for name, value in records.items() if "/" not in name}
    for name, digest in attachments.items():
        require(sha_file(dist / name) == digest, f"asset digest mismatch: {name}")

    require(MANIFEST_NAME in attachments and PAYLOAD_NAME in attachments,
            "missing web manifest or web payload attachment")
    manifest_bytes = (dist / MANIFEST_NAME).read_bytes()
    manifest = validate(json.loads(manifest_bytes))
    require(manifest["releaseVersion"] == version and manifest["releaseTag"] == "v" + version,
            "manifest version/tag does not match the candidate")
    require(bool(manifest.get("synthetic", False)) == synthetic,
            "a synthetic test payload is not a release candidate")

    desktop = {name for name in attachments if name in
               {f"Emerald3DS-v{version}-Windows.zip", f"Emerald3DS-v{version}-macOS.zip"}}
    require(desktop, "no version-matching desktop builder ZIP")
    expected = {MANIFEST_NAME, PAYLOAD_NAME, *desktop}
    required_payload = set()
    for variant in [manifest, *manifest.get("variants", [])]:
        require(variant["recipeRelease"] == "v" + version, "recipe release tag disagrees with candidate")
        for kind in ("threeDsx", "smdh", "recipe"):
            ref = variant["assets"][kind]
            required_payload.add(ref["path"])
            require(records.get(ref["path"]) == ref["sha256"],
                    f"missing or mismatched payload checksum: {ref['path']}")
            if "releaseAsset" in ref:
                name = ref["releaseAsset"]
                # Only the default icon and the declared executable variants
                # have separate attachments; variant SMDHs are inside ZIPs.
                if name is not None:
                    require(safe_file(name) and "/" not in name,
                            "manifest standalone asset is not a filename")
                    require(attachments.get(name) == ref["sha256"], f"standalone disagrees with payload: {name}")
                    expected.add(name)
    forwarder = manifest["assets"].get("ciaForwarder")
    if forwarder:
        name = forwarder["releaseAsset"]
        require(name == "Emerald3DS-Forwarder.cia", "unexpected forwarder attachment")
        expected.add(name)
    require(set(attachments) == expected, f"unexpected/missing release attachments: {sorted(set(attachments) ^ expected)}")
    # Catch leftovers from old builds that a wildcard upload might publish.
    for path in dist.iterdir():
        if (path.name.startswith("Emerald3DS") and path.suffix.lower() in (".zip", ".3dsx", ".smdh", ".cia")
                and path.is_file()):
            require(path.name in attachments, f"stale unlisted release asset: {path.name}")

    payload = {item["path"]: item for item in manifest["files"] if item["path"].startswith("payload/")}
    require(required_payload <= payload.keys(), "manifest lacks variant payload files")
    require(all(name in payload for name in records if name.startswith("payload/")),
            "checksum list references a payload file absent from the web manifest")
    with zipfile.ZipFile(dist / PAYLOAD_NAME) as web:
        members = zip_files(web)
        require(MANIFEST_NAME in members and web.read(MANIFEST_NAME) == manifest_bytes,
                "external and embedded web manifests differ")
        listed = {item["path"] for item in manifest["files"]}
        require({name for name, item in members.items() if not item.is_dir()} == listed | {MANIFEST_NAME},
                "web ZIP members disagree with manifest")
        for item in manifest["files"]:
            name = item["path"]
            require(zip_digest(web, members, name, item["size"]) == item["sha256"],
                    f"web payload checksum mismatch: {name}")
            if name in records:
                require(records[name] == item["sha256"], f"SHA256SUMS disagreement: {name}")
    for name in sorted(desktop):
        with zipfile.ZipFile(dist / name) as archive:
            members = zip_files(archive)
            prefix = name.removesuffix(".zip") + "/"
            # A --skip-exe staging ZIP is not a usable desktop release.
            suffix = ".exe" if name.endswith("-Windows.zip") else ""
            for executable in ("Emerald3DS-Builder", "emerald3ds-builder-cli"):
                path = prefix + executable + suffix
                member = members.get(path)
                require(member is not None and not member.is_dir()
                        and not stat.S_ISLNK(member.external_attr >> 16),
                        f"{name}: missing builder executable {executable + suffix}")
                with archive.open(member) as stream:
                    magic = stream.read(4)
                allowed = (magic.startswith(b"MZ") if suffix else
                           magic in (b"\xcf\xfa\xed\xfe", b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf"))
                require(allowed, f"{name}: unexpected executable format for {executable + suffix}")
            for item in payload.values():
                path = item["path"]
                require(zip_digest(archive, members, prefix + path, item["size"]) == item["sha256"],
                        f"{name}: payload differs from web: {path}")

    if audit:
        # Keep the existing public-content rules authoritative. On the
        # maintainer machine build_release still performs its ROM-aware
        # publication audit; this adds a ROM-free final attachment audit.
        from release_audit import main as audit_main
        for name in sorted(desktop | {PAYLOAD_NAME}):
            args = ["--zip", str(dist / name), "--strict"]
            if name == PAYLOAD_NAME:
                args.append("--web-payload")
            require(audit_main(args) == 0, f"publication audit failed: {name}")
    return attachments, sha_file(sums_path)


def template(commit, version, sums, assets):
    require(COMMIT.fullmatch(commit), "use the exact 40-character source commit")
    return {
        "schemaVersion": 1, "commit": commit, "version": version, "checksumsSha256": sums,
        "attachments": assets, "checks": {
            key: {"description": description, "status": "pending", "testedOn": "", "notes": ""}
            for key, description in CHECKS.items()
        },
    }


def verify_report(report, commit, version, sums, attachments=None):
    require(isinstance(report, dict) and type(report.get("schemaVersion")) is int
            and report["schemaVersion"] == 1, "invalid evidence schema")
    require(COMMIT.fullmatch(commit) and report.get("commit") == commit, "evidence is for another source commit")
    require(VERSION.fullmatch(version) and report.get("version") == version, "evidence is for another version")
    require(HASH.fullmatch(sums) and report.get("checksumsSha256") == sums, "evidence is for other release assets")
    assets = report.get("attachments")
    require(isinstance(assets, dict) and assets, "missing attachment digests")
    require(all(isinstance(k, str) and safe_file(k) and "/" not in k and isinstance(v, str)
                and HASH.fullmatch(v) for k, v in assets.items()), "invalid attachment digest record")
    require({MANIFEST_NAME, PAYLOAD_NAME, "Emerald3DS.3dsx", "Emerald3DS.smdh"} <= assets.keys()
            and bool(assets.keys() & {f"Emerald3DS-v{version}-Windows.zip", f"Emerald3DS-v{version}-macOS.zip"}),
            "evidence omits required release attachments")
    if attachments is not None:
        require(assets == attachments, "evidence attachment list differs from verified files")
    checks = report.get("checks")
    require(isinstance(checks, dict) and set(checks) == set(CHECKS), "missing or unknown release checks")
    for key in CHECKS:
        value = checks[key]
        require(isinstance(value, dict) and value.get("status") == "pass", f"{key}: not passed")
        for field in ("testedOn", "notes"):
            text = value.get(field)
            require(isinstance(text, str) and 0 < len(text.strip()) <= 600, f"{key}: missing {field}")
    return len(checks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    for command in ("prepare", "verify"):
        p = sub.add_parser(command)
        p.add_argument("--dist", type=Path, required=True)
        p.add_argument("--commit", required=True)
        p.add_argument("--version", required=True)
        p.add_argument("--evidence", type=Path, required=True)
    p = sub.add_parser("attestation", help="validate metadata only (hosted workflow; no hardware or artifacts here)")
    p.add_argument("--commit", required=True)
    p.add_argument("--version", required=True)
    p.add_argument("--checksums-sha256", required=True)
    p.add_argument("--evidence", type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command == "attestation":
            count = verify_report(json.loads(args.evidence.read_text()), args.commit, args.version, args.checksums_sha256)
            print(f"Evidence metadata matches candidate; {count} test attestations complete (not independently executed).")
            return
        assets, digest = verify_dist(args.dist, args.version)
        if args.command == "prepare":
            with args.evidence.open("x", encoding="utf-8") as out:
                json.dump(template(args.commit, args.version, digest, assets), out, indent=2)
                out.write("\n")
            print(f"Verified {len(assets)} release attachments, SHA256SUMS SHA-256 {digest}. Fill {len(CHECKS)} test records.")
        else:
            count = verify_report(json.loads(args.evidence.read_text()), args.commit, args.version, digest, assets)
            print(f"Candidate assets verified; {count} test attestations complete. Run hosted release-candidate CI before publication.")
    except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile, RuntimeError) as error:
        parser.exit(1, f"release candidate: {error}\n")


if __name__ == "__main__":
    main()
