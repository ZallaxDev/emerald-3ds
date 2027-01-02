"""Best-effort desktop builder updates, independent of the ROM and SD card.

Looking for a release (find_update) only reads its metadata. Downloading,
starting and replacing (prepare, handoff, promote_original) happen only after
the player has pressed Update in the window.

A release is one complete, checksum-verified native ZIP. Updates are staged
side by side in per-user application data. After a successful GUI handoff,
a dedicated extracted release folder can be replaced, preserving a rollback
copy. Neither a running bundle nor an installed game is modified.

Each package is some 300 MB, so nothing outlives its use: clean_up() empties the
cache of what the running builder has overtaken, and a new replacement drops
the rollback copies of earlier ones, leaving one.
"""
from __future__ import annotations

import hashlib
import http.client
import json
import os
import platform
import re
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import time
import unicodedata
import urllib.error
import urllib.parse
import urllib.request
import uuid
import zipfile
from contextlib import contextmanager
from dataclasses import asdict, dataclass
from pathlib import Path, PurePosixPath

REPO = "ZallaxDev/emerald-3ds"
LATEST = f"https://api.github.com/repos/{REPO}/releases/latest"
MAX_METADATA = 2 * 1024 * 1024
MAX_ARCHIVE = 2 * 1024 ** 3
MAX_EXPANDED = 4 * 1024 ** 3
MAX_FILES = 100_000
CHUNK = 256 * 1024
TIMEOUT = 8
ATTEMPTS = 3
READY_TIMEOUT = 60     # a first start can wait for an antivirus to read it all
HANDOFF = "EMERALD3DS_UPDATE_HANDOFF"
REPLACE_HANDOFF = "EMERALD3DS_UPDATE_REPLACE"
VERSION_RE = re.compile(r"v?(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)\Z")
DIGEST_RE = re.compile(r"[0-9a-f]{64}\Z")
HOSTS = {"api.github.com", "github.com", "objects.githubusercontent.com",
         "release-assets.githubusercontent.com", "github-releases.githubusercontent.com"}


class UpdateError(Exception):
    pass


class Cancelled(UpdateError):
    pass


def version(value: str) -> tuple[int, int, int]:
    match = VERSION_RE.fullmatch(value) if isinstance(value, str) else None
    if not match:
        raise UpdateError("Not a stable X.Y.Z release")
    return tuple(int(x) for x in match.groups())


def native_platform() -> str | None:
    return {"win32": "Windows", "darwin": "macOS"}.get(sys.platform)


def enabled() -> bool:
    return bool(getattr(sys, "frozen", False) and native_platform())


def cache_root() -> Path:
    if sys.platform == "win32":
        base = Path(os.environ.get("LOCALAPPDATA") or Path.home() / "AppData" / "Local")
    else:
        base = Path.home() / "Library" / "Application Support"
    return base / "Emerald3DS" / "BuilderUpdates"


def _safe_url(url: str) -> bool:
    try:
        u = urllib.parse.urlsplit(url)
        return (u.scheme == "https" and u.hostname in HOSTS
                and u.port in (None, 443) and not u.username and not u.password)
    except (TypeError, ValueError):
        return False


class _HTTPSRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if not _safe_url(newurl):
            raise UpdateError("Unexpected update download redirect")
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def open_url(url: str, headers: dict | None = None):
    if not _safe_url(url):
        raise UpdateError("Unexpected update URL")
    request = urllib.request.Request(
        url, headers={"User-Agent": "Emerald3DS-Builder", "Accept-Encoding": "identity",
                      **(headers or {})})
    return urllib.request.build_opener(_HTTPSRedirect()).open(request, timeout=TIMEOUT)


def _read(url: str, opener=open_url, headers=None) -> bytes:
    with opener(url, headers or {}) as response:
        data = response.read(MAX_METADATA + 1)
    if len(data) > MAX_METADATA:
        raise UpdateError("Release metadata is too large")
    return data


def _asset_url(asset: dict, tag: str, name: str) -> str:
    expected = f"https://github.com/{REPO}/releases/download/{tag}/{name}"
    if asset.get("browser_download_url") != expected:
        raise UpdateError("Unexpected release asset location")
    return expected


@dataclass(frozen=True)
class Asset:
    tag: str
    system: str
    size: int
    digest: str

    def __post_init__(self):
        if (not isinstance(self.tag, str) or not self.tag.startswith("v")
                or not VERSION_RE.fullmatch(self.tag) or self.system not in ("Windows", "macOS")
                or type(self.size) is not int or not 0 < self.size <= MAX_ARCHIVE
                or not isinstance(self.digest, str) or not DIGEST_RE.fullmatch(self.digest)):
            raise UpdateError("Invalid release asset metadata")

    @property
    def folder(self) -> str:
        return f"Emerald3DS-{self.tag}-{self.system}"

    @property
    def name(self) -> str:
        return self.folder + ".zip"

    @property
    def url(self) -> str:
        return f"https://github.com/{REPO}/releases/download/{self.tag}/{self.name}"

    @property
    def key(self) -> str:
        return f"{self.folder}-{self.digest[:20]}"


def latest_asset(current: str, system: str, opener=open_url) -> Asset | None:
    release = json.loads(_read(LATEST, opener, {"Accept": "application/vnd.github+json"}))
    tag = release["tag_name"]
    if release.get("draft") or release.get("prerelease") or version(tag) <= version(current):
        return None
    name = f"Emerald3DS-{tag}-{system}.zip"
    assets = release.get("assets", [])
    matches = [a for a in assets if a.get("name") == name and a.get("state", "uploaded") == "uploaded"]
    if len(matches) != 1:
        raise UpdateError(f"{tag} has no downloadable {system} builder")
    asset = matches[0]
    _asset_url(asset, tag, name)
    digest = asset.get("digest")
    if digest:
        if not isinstance(digest, str) or not digest.startswith("sha256:"):
            raise UpdateError("Unsupported release checksum")
        digest = digest.removeprefix("sha256:")
    else:
        sums = [a for a in assets if a.get("name") == "SHA256SUMS.txt"]
        if len(sums) != 1:
            raise UpdateError("No SHA-256 checksum for the builder")
        content = _read(_asset_url(sums[0], tag, "SHA256SUMS.txt"), opener).decode("ascii")
        found = []
        for line in content.splitlines():
            fields = line.split(maxsplit=1)
            if len(fields) == 2 and fields[1].lstrip("*") == name:
                found.append(fields[0].lower())
        if len(found) != 1:
            raise UpdateError("No unique SHA-256 checksum for the builder")
        digest = found[0]
    return Asset(tag, system, asset["size"], digest)


def _cancel(cancel) -> None:
    if cancel is not None and cancel.is_set():
        raise Cancelled("Update skipped")


def _sha256(path: Path, cancel=None) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(CHUNK):
            _cancel(cancel)
            digest.update(chunk)
    return digest.hexdigest()


def _valid_archive(path: Path, asset: Asset, cancel=None) -> bool:
    return (path.is_file() and not path.is_symlink() and path.stat().st_size == asset.size
            and _sha256(path, cancel) == asset.digest)


def download(asset: Asset, cache: Path, progress, cancel=None, opener=open_url) -> Path:
    """Resume by byte offset; never promote a partial or unverified archive."""
    dest = cache / (asset.key + ".zip")
    part = cache / (asset.key + ".part")
    if _valid_archive(dest, asset, cancel):
        return dest
    dest.unlink(missing_ok=True)
    for attempt in range(ATTEMPTS):
        _cancel(cancel)
        if part.is_symlink():
            raise UpdateError("Unsafe partial download")
        start = part.stat().st_size if part.exists() else 0
        if start > asset.size:
            part.unlink()
            start = 0
        try:
            if start < asset.size:
                headers = {"Range": f"bytes={start}-"} if start else {}
                with opener(asset.url, headers) as response:
                    status = response.status
                    if response.headers.get("Content-Encoding", "identity").lower() != "identity":
                        raise UpdateError("Unexpected archive content encoding")
                    if status == 206:
                        m = re.fullmatch(r"bytes (\d+)-(\d+)/(\d+)",
                                         response.headers.get("Content-Range", ""))
                        if (not start or not m or tuple(map(int, m.groups())) !=
                                (start, asset.size - 1, asset.size)):
                            # Do not append anything with a mismatched range.
                            part.unlink(missing_ok=True)
                            raise UpdateError("Server returned an invalid download range")
                    elif status == 200:
                        start = 0  # Range ignored or remote asset changed: replace the partial.
                    else:
                        raise UpdateError("Unexpected download response")
                    remaining = asset.size - start
                    length = response.headers.get("Content-Length")
                    if length is not None and int(length) != remaining:
                        raise UpdateError("Unexpected archive length")
                    with part.open("ab" if start else "wb") as f:
                        count = start
                        while True:
                            _cancel(cancel)
                            try:
                                chunk = response.read(CHUNK)
                            except http.client.IncompleteRead as exc:
                                if count + len(exc.partial) <= asset.size:
                                    f.write(exc.partial)
                                raise
                            if not chunk:
                                break
                            count += len(chunk)
                            if count > asset.size:
                                raise UpdateError("Archive exceeds the expected size")
                            f.write(chunk)
                            progress(f"Downloading {asset.tag}", count / asset.size)
                        f.flush()
                        os.fsync(f.fileno())
                if part.stat().st_size != asset.size:
                    raise UpdateError("Download ended early")
            progress("Verifying downloaded builder", None)
            if not _valid_archive(part, asset, cancel):
                part.unlink(missing_ok=True)
                raise UpdateError("Builder SHA-256 did not match; discarding the download")
            os.replace(part, dest)
            return dest
        except Cancelled:
            raise
        except (OSError, http.client.HTTPException, UpdateError, ValueError) as exc:
            if attempt == ATTEMPTS - 1:
                raise UpdateError("Update download failed; retry next launch: " + str(exc)) from exc
            _cancel(cancel)
            if cancel is not None:
                cancel.wait(0.25 * (attempt + 1))
            else:
                time.sleep(0.25 * (attempt + 1))
    raise AssertionError("unreachable")


def _parts(name: str) -> tuple[str, ...]:
    raw = name.rstrip("/").split("/")
    if (not name or name.startswith("/") or "\\" in name or any(
            not p or p in (".", "..") or p[-1] in " ." or
            any(ch in p for ch in ':<>|?*"\0') or any(ord(ch) < 32 for ch in p) or
            p.split(".")[0].upper() in {"CON", "PRN", "AUX", "NUL", *(f"COM{i}" for i in range(1, 10)),
                                        *(f"LPT{i}" for i in range(1, 10))}
            for p in raw)):
        raise UpdateError("Unsafe archive path")
    return tuple(raw)


def _key(parts):
    return tuple(unicodedata.normalize("NFC", p).casefold() for p in parts)


def _entries(zf: zipfile.ZipFile, asset: Asset):
    infos = zf.infolist()
    if len(infos) > MAX_FILES or sum(i.file_size for i in infos) > MAX_EXPANDED:
        raise UpdateError("Builder archive exceeds extraction limits")
    entries = {}
    aliases = {}
    for info in infos:
        parts = _parts(info.filename)
        if parts[0] != asset.folder:
            raise UpdateError("Builder ZIP has an unexpected root directory")
        mode = info.external_attr >> 16
        kind = stat.S_IFMT(mode)
        if info.is_dir():
            if kind not in (0, stat.S_IFDIR):
                raise UpdateError("Invalid archive directory")
            kind = stat.S_IFDIR
        elif kind not in (0, stat.S_IFREG, stat.S_IFLNK):
            raise UpdateError("Special archive file not permitted")
        elif kind == stat.S_IFLNK and asset.system != "macOS":
            raise UpdateError("Unexpected link in Windows archive")
        for depth in range(1, len(parts) + 1):
            prefix = parts[:depth]
            folded = _key(prefix)
            if folded in aliases and aliases[folded] != prefix:
                raise UpdateError("Ambiguous archive path")
            aliases[folded] = prefix
        if parts in entries:
            raise UpdateError("Duplicate archive entry")
        entries[parts] = (info, kind, mode)
    for parts in entries:
        for i in range(1, len(parts)):
            if parts[:i] in entries and entries[parts[:i]][1] != stat.S_IFDIR:
                raise UpdateError("Archive entry is nested beneath a non-directory")
    return entries


def _link_target(zf, info, parts):
    if info.file_size > 4096:
        raise UpdateError("Oversized archive symlink")
    target = os.fsdecode(zf.read(info))
    if not target or PurePosixPath(target).is_absolute() or "\\" in target or ":" in target or "\0" in target:
        raise UpdateError("Unsafe archive symlink")
    # Resolve lexically first; resolve actual link chains after all are created.
    stack = list(parts[:-1])
    for piece in target.split("/"):
        if piece in ("", "."):
            continue
        if piece == "..":
            if len(stack) <= 1:
                raise UpdateError("Archive symlink escapes the builder")
            stack.pop()
        else:
            _parts(piece)
            stack.append(piece)
    return target


def extract_archive(archive: Path, stage: Path, asset: Asset, cancel=None) -> Path:
    """Extract into a new empty directory, including safe macOS framework links."""
    if not stage.is_dir() or any(stage.iterdir()):
        raise UpdateError("Extraction needs an empty staging directory")
    links = []
    with zipfile.ZipFile(archive) as zf:
        entries = _entries(zf, asset)
        for parts, (info, kind, mode) in entries.items():
            _cancel(cancel)
            output = stage.joinpath(*parts)
            if kind == stat.S_IFDIR:
                output.mkdir(parents=True, exist_ok=True)
            elif kind == stat.S_IFLNK:
                links.append((output, _link_target(zf, info, parts)))
            else:
                output.parent.mkdir(parents=True, exist_ok=True)
                # Reading to EOF verifies the ZIP member's CRC and size.
                with zf.open(info) as source, output.open("xb") as dest:
                    while chunk := source.read(CHUNK):
                        _cancel(cancel)
                        dest.write(chunk)
                    dest.flush()
                    os.fsync(dest.fileno())
                if output.stat().st_size != info.file_size:
                    raise UpdateError("An extracted file is incomplete")
                if asset.system == "macOS":
                    output.chmod(0o755 if mode & 0o111 else 0o644)
        for path, target in links:
            _cancel(cancel)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.symlink_to(target)
        root = (stage / asset.folder).resolve(strict=True)
        for path, _ in links:
            if not path.resolve(strict=True).is_relative_to(root):
                raise UpdateError("Archive symlink escapes the builder")
    return root


def _archs(exe: Path, system: str) -> set[str]:
    """Reject incompatible native packages before starting their executables."""
    with exe.open("rb") as f:
        h = f.read(8)
        if system == "Windows" and h[:2] == b"MZ":
            f.seek(0x3c)
            offset, = struct.unpack("<I", f.read(4))
            f.seek(offset)
            if f.read(4) != b"PE\0\0":
                return set()
            cpu, = struct.unpack("<H", f.read(2))
            return { {0x8664: "x86_64", 0xAA64: "arm64", 0x14C: "x86"}.get(cpu, "") }
        if system == "macOS":
            magic = h[:4]
            little = magic in (b"\xce\xfa\xed\xfe", b"\xcf\xfa\xed\xfe",
                               b"\xbe\xba\xfe\xca", b"\xbf\xba\xfe\xca")
            endian = "<" if little else ">"
            names = {0x01000007: "x86_64", 0x0100000C: "arm64", 7: "x86"}
            if magic in (b"\xce\xfa\xed\xfe", b"\xcf\xfa\xed\xfe", b"\xfe\xed\xfa\xce", b"\xfe\xed\xfa\xcf"):
                return {names.get(struct.unpack_from(endian + "I", h, 4)[0], "")}
            if magic in (b"\xca\xfe\xba\xbe", b"\xca\xfe\xba\xbf", b"\xbe\xba\xfe\xca", b"\xbf\xba\xfe\xca"):
                count = struct.unpack_from(endian + "I", h, 4)[0]
                stride = 32 if magic in (b"\xca\xfe\xba\xbf", b"\xbf\xba\xfe\xca") else 20
                if count > 32:
                    return set()
                result = set()
                for _ in range(count):
                    entry = f.read(stride)
                    result.add(names.get(struct.unpack_from(endian + "I", entry)[0], ""))
                return result
    return set()


def _rosetta_translated() -> bool:
    """Ask macOS about this process, not the architecture it reports."""
    if sys.platform != "darwin":
        return False
    import ctypes
    try:
        # Apple's documented sysctl.proc_translated check. Query in-process:
        # launching a separate sysctl binary could report its own translation.
        sysctl = ctypes.CDLL(None, use_errno=True).sysctlbyname
        sysctl.argtypes = (ctypes.c_char_p, ctypes.c_void_p,
                           ctypes.POINTER(ctypes.c_size_t), ctypes.c_void_p,
                           ctypes.c_size_t)
        sysctl.restype = ctypes.c_int
        translated = ctypes.c_int()
        size = ctypes.c_size_t(ctypes.sizeof(translated))
        return (sysctl(b"sysctl.proc_translated", ctypes.byref(translated),
                       ctypes.byref(size), None, 0) == 0
                and size.value == ctypes.sizeof(translated)
                and translated.value == 1)
    except (OSError, AttributeError):
        return False


def _supported_archs(system: str) -> set[str]:
    machine = platform.machine().lower()
    machine = {"amd64": "x86_64", "aarch64": "arm64", "i386": "x86", "i686": "x86"}.get(machine, machine)
    supported = {machine}
    if system == "macOS" and machine == "x86_64" and _rosetta_translated():
        # An Intel builder under Rosetta can launch an arm64 successor as a
        # separate native process. The actual CLI/GUI probe remains mandatory.
        supported.add("arm64")
    return supported


def executables(root: Path, asset: Asset) -> tuple[Path, Path]:
    suffix = ".exe" if asset.system == "Windows" else ""
    gui = root / ("Emerald3DS-Builder" + suffix)
    cli = root / ("emerald3ds-builder-cli" + suffix)
    for path in (gui, cli, root / "payload" / "emerald3ds.recipe",
                 root / "payload" / "Emerald3DS.3dsx", root / "payload" / "Emerald3DS.smdh"):
        if not path.is_file() or path.is_symlink():
            raise UpdateError("Incomplete builder package: " + path.name)
    supported = _supported_archs(asset.system)
    if any(not supported.intersection(_archs(path, asset.system)) for path in (gui, cli)):
        raise UpdateError("This builder package is not compatible with this computer")
    return gui, cli


def _environment() -> dict:
    env = os.environ.copy()
    # A new frozen executable must initialise its own PyInstaller runtime.
    env["PYINSTALLER_RESET_ENVIRONMENT"] = "1"
    env.pop(HANDOFF, None)
    env.pop(REPLACE_HANDOFF, None)
    return env


@contextmanager
def _native_launch_environment():
    """Do not inherit the old PyInstaller bundle's Windows DLL search path."""
    if sys.platform != "win32":
        yield
        return
    import ctypes
    kernel = ctypes.windll.kernel32
    length = kernel.GetDllDirectoryW(0, None)
    previous = ctypes.create_unicode_buffer(length + 1)
    if length:
        kernel.GetDllDirectoryW(len(previous), previous)
    kernel.SetDllDirectoryW(None)
    try:
        yield
    finally:
        kernel.SetDllDirectoryW(previous.value if length else None)


def _probe(root: Path, asset: Asset):
    gui, cli = executables(root, asset)
    with _native_launch_environment():
        result = subprocess.run([str(cli), "--version"], cwd=root, env=_environment(),
                                capture_output=True, text=True, timeout=READY_TIMEOUT,
                                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    if result.returncode != 0 or version(result.stdout.strip()) != version(asset.tag):
        raise UpdateError("The downloaded builder does not report the expected version")
    return gui


@contextmanager
def _lock(cache: Path):
    cache.mkdir(parents=True, exist_ok=True)
    with (cache / "update.lock").open("a+b") as f:
        f.seek(0)
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(f.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield


IN_USE = ".in-use"
# Names that only this module creates, for directories it may always delete.
STAGE = ".stage-"                           # in the cache
SIDE_STAGE = ".emerald3ds-update-"          # beside a replaced folder
KEY_RE = re.compile(r"Emerald3DS-(v\d+\.\d+\.\d+)-(?:Windows|macOS)-[0-9a-f]{20}")
_held = []      # open for as long as this process runs


def _slot(executable: Path, cache: Path) -> Path | None:
    """The cache slot this executable runs from, if it runs from one."""
    installs = (cache / "installed").resolve()
    path = executable.resolve()
    return installs / path.relative_to(installs).parts[0] if path.is_relative_to(installs) else None


def hold_slot(executable: Path, cache: Path):
    """Keep other builders from deleting the slot this one runs from. Windows
    already refuses to move a directory with open programs; macOS does not."""
    slot = _slot(executable, cache)
    if slot is None or os.name == "nt":
        return
    import fcntl
    f = (slot / IN_USE).open("a+b")
    try:
        fcntl.flock(f.fileno(), fcntl.LOCK_SH | fcntl.LOCK_NB)
    except OSError:
        f.close()
        raise
    _held.append(f)


def _retire(path: Path, prefix: str) -> Path | None:
    """Move a directory aside in one step, so that it is never half deleted
    under a program using it. None if it is in use or cannot be moved."""
    trash = path.with_name(prefix + uuid.uuid4().hex)
    try:
        if os.name != "nt" and (path / IN_USE).is_file():
            import fcntl
            with (path / IN_USE).open("a+b") as f:
                fcntl.flock(f.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
                os.rename(path, trash)
        else:
            os.rename(path, trash)
        return trash
    except OSError:
        return None


def clean_up(executable: Path, current: str, cache: Path):
    """Delete the cached packages this builder no longer needs; never raises.

    Newer ones stay: an old builder that could not be replaced starts them
    offline. This version's own stay only while it runs from the cache.
    """
    trash = []
    try:
        installs = cache / "installed"
        if not cache.is_dir() or cache.is_symlink() or installs.is_symlink():
            return
        own = _slot(executable, cache)

        def overtaken(name: str) -> bool:
            match = KEY_RE.match(name)
            if match is None:
                return False
            found, mine = version(match[1]), version(current)
            return found < mine or (found == mine and own is None)

        with _lock(cache):
            for path in cache.iterdir():
                if path.suffix in (".zip", ".part") and overtaken(path.name):
                    try:
                        path.unlink()
                    except OSError:
                        pass
            for path in installs.iterdir() if installs.is_dir() else ():
                if path.is_symlink() or not path.is_dir():
                    continue
                if path.name.startswith(STAGE):
                    # Left by an interrupted run: a live one holds the lock.
                    trash.append(path)
                elif overtaken(path.name) and path.resolve() != own:
                    trash.append(_retire(path, STAGE))
    except (OSError, ValueError, UpdateError):
        pass
    # Outside the lock: this is the slow part, and Update must not wait for it.
    for path in trash:
        if path is not None:
            shutil.rmtree(path, ignore_errors=True)


def _drop_older_rollbacks(root: Path, newest: Path, system: str):
    """After a replacement, keep only the copy it has just made. One holding
    anything that no release has is somebody's, and stays."""
    suffix = ".exe" if system == "Windows" else ""
    name = re.compile(re.escape(root.name) + r"\.rollback-[0-9a-f]{12}")
    for path in list(root.parent.iterdir()):
        if path.is_symlink() or not path.is_dir() or path == newest:
            continue
        if re.fullmatch(re.escape(SIDE_STAGE) + r"[0-9a-z_]+", path.name):
            shutil.rmtree(path, ignore_errors=True)
        elif (name.fullmatch(path.name) and _only_release_files(path, suffix)
                and not any(p.suffix.lower() in (".gba", ".sav", ".zip") for p in path.rglob("*"))):
            trash = _retire(path, SIDE_STAGE)
            if trash is not None:
                shutil.rmtree(trash, ignore_errors=True)


def _remember(cache: Path, asset: Asset):
    temp = cache / ("latest-" + uuid.uuid4().hex + ".tmp")
    try:
        with temp.open("x", encoding="utf-8") as f:
            json.dump(asdict(asset), f)
            f.flush()
            os.fsync(f.fileno())
        os.replace(temp, cache / "latest.json")
    finally:
        temp.unlink(missing_ok=True)


def _cached_asset(cache: Path, current: str, system: str) -> Asset | None:
    try:
        with (cache / "latest.json").open("r", encoding="utf-8") as f:
            raw = f.read(4097)
        if len(raw) > 4096:
            return None
        asset = Asset(**json.loads(raw))
        if asset.system == system and version(asset.tag) > version(current):
            return asset
    except (OSError, ValueError, TypeError, AttributeError, UpdateError):
        pass
    return None


def _same_extraction(archive: Path, root: Path, asset: Asset, cancel=None) -> bool:
    """Recheck every file and symlink before reusing an extracted bundle."""
    try:
        if root.is_symlink() or not root.is_dir():
            return False
        with zipfile.ZipFile(archive) as zf:
            entries = _entries(zf, asset)
            expected = set()
            for parts, (info, kind, mode) in entries.items():
                _cancel(cancel)
                path = root.parent.joinpath(*parts)
                for i in range(1, len(parts) + 1):
                    expected.add(root.parent.joinpath(*parts[:i]))
                if any(parent.is_symlink() for parent in path.parents if parent.is_relative_to(root)):
                    return False
                if kind == stat.S_IFDIR:
                    if not path.is_dir() or path.is_symlink():
                        return False
                elif kind == stat.S_IFLNK:
                    if (not path.is_symlink() or os.readlink(path) != _link_target(zf, info, parts)
                            or not path.resolve(strict=True).is_relative_to(root.resolve())):
                        return False
                else:
                    if path.is_symlink() or not path.is_file() or path.stat().st_size != info.file_size:
                        return False
                    if asset.system == "macOS" and mode & 0o111 and not path.stat().st_mode & 0o111:
                        return False
                    with path.open("rb") as local, zf.open(info) as source:
                        while chunk := source.read(CHUNK):
                            _cancel(cancel)
                            if local.read(len(chunk)) != chunk:
                                return False
                        if local.read(1):
                            return False
            # Extra files could interfere with runtime imports; don't use them.
            return set(root.rglob("*")) | {root} == expected
    except Cancelled:
        raise
    except (OSError, RuntimeError, ValueError, zipfile.BadZipFile, UpdateError):
        return False


@dataclass(frozen=True)
class Offer:
    """A newer builder found by find_update(). Nothing of it is downloaded,
    started or replaced until the player agrees and it goes to prepare()."""
    asset: Asset
    from_cache: bool = False     # offline, but an earlier run verified it


def find_update(current: str, system: str, progress, cancel=None, cache=None,
                opener=open_url) -> tuple[Offer | None, str]:
    """Only look: read the release's metadata and say whether there is
    something to offer. Writes nothing and runs nothing; never raises."""
    cache = cache if cache is not None else cache_root()
    try:
        progress("Checking for a newer builder", None)
        try:
            asset = latest_asset(current, system, opener)
        except Exception as exc:
            _cancel(cancel)
            asset = _cached_asset(cache, current, system)
            if asset is None:
                return None, f"Using the current builder ({exc})"
            if not _valid_archive(cache / (asset.key + ".zip"), asset, cancel):
                return None, "Offline or update unavailable; using the current builder"
            return Offer(asset, from_cache=True), "Update available"
        if asset is None:
            return None, "Builder is up to date"
        return Offer(asset), "Update available"
    except Cancelled:
        return None, "Update skipped; using the current builder"
    except Exception as exc:
        return None, f"Update unavailable; using the current builder ({exc})"


def prepare(offer: Offer, progress, cancel=None, cache=None, opener=open_url):
    """Return (new executable, release tag, status), or (None, None, status).

    Call it only with an offer the player has accepted: this downloads the
    package and runs it once. What is installed is exactly the asset that was
    offered (tag, size and SHA-256). No network or archive failure is fatal to
    the current builder; the current package remains untouched.
    """
    cache = cache if cache is not None else cache_root()
    asset, from_cache = offer.asset, offer.from_cache
    try:
        with _lock(cache):
            _cancel(cancel)
            if from_cache:
                archive = cache / (asset.key + ".zip")
                if not _valid_archive(archive, asset, cancel):
                    return None, None, "Offline or update unavailable; using the current builder"
            else:
                archive = download(asset, cache, progress, cancel, opener)
            _cancel(cancel)
            progress(f"Preparing {asset.tag}", None)
            installs = cache / "installed"
            installs.mkdir(exist_ok=True)
            # All completed installs are immutable. If one is damaged, never
            # overwrite it (another process could be running from it).
            for slot in sorted(installs.glob(asset.key + "-*")):
                if not slot.is_symlink() and _same_extraction(archive, slot / asset.folder, asset, cancel):
                    gui = _probe(slot / asset.folder, asset)
                    _remember(cache, asset)
                    return gui, asset.tag, "Cached update ready" if from_cache else "Update ready"
            stage = Path(tempfile.mkdtemp(prefix=STAGE, dir=installs))
            try:
                root = extract_archive(archive, stage, asset, cancel)
                _cancel(cancel)
                gui = _probe(root, asset)
                _cancel(cancel)
                slot = installs / (asset.key + "-" + uuid.uuid4().hex)
                os.replace(stage, slot)
                _remember(cache, asset)
                return slot / asset.folder / gui.name, asset.tag, "Cached update ready" if from_cache else "Update ready"
            finally:
                if stage.exists():
                    shutil.rmtree(stage, ignore_errors=True)
    except Cancelled:
        return None, None, "Update skipped; using the current builder"
    except Exception as exc:
        # Includes a corrupt archive, disk errors, failed native probe or
        # another updater holding the lock. No change to the old package.
        return None, None, f"Update unavailable; using the current builder ({exc})"


def handoff(executable: Path, tag: str, cache=None) -> bool:
    """Start the verified new GUI and wait for it to report readiness.

    If it cannot initialise, terminate only our child and leave the current
    GUI available. The child skips a duplicate update check once.
    """
    cache = cache if cache is not None else cache_root()
    with tempfile.TemporaryDirectory(prefix="handoff-", dir=cache) as folder:
        marker = Path(folder) / "ready"
        env = _environment()
        env[HANDOFF] = str(marker)
        request = replacement_request(cache)
        if request is not None:
            env[REPLACE_HANDOFF] = json.dumps(request)
        child = None
        ready = False
        try:
            with _native_launch_environment():
                child = subprocess.Popen([str(executable)], cwd=executable.parent, env=env)
            deadline = time.monotonic() + READY_TIMEOUT
            while time.monotonic() < deadline:
                if marker.is_file() and marker.read_text(encoding="utf-8").strip() == tag:
                    ready = True
                    return True
                if child.poll() is not None:
                    return False
                time.sleep(.1)
            return False
        except OSError:
            return False
        finally:
            if child is not None and not ready and child.poll() is None:
                child.terminate()
                try:
                    child.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait()


def handoff_marker() -> Path | None:
    raw = os.environ.pop(HANDOFF, "")
    if not raw:
        return None
    marker = Path(raw)
    root = cache_root().resolve()
    if (marker.name == "ready" and marker.parent.name.startswith("handoff-")
            and marker.parent.parent.resolve() == root and not marker.parent.is_symlink()
            and marker.parent.is_dir()):
        return marker
    return None


def signal_ready(marker: Path, current: str):
    with marker.open("x", encoding="utf-8") as f:
        f.write("v" + current.removeprefix("v"))


# In-place promotion is deliberately restricted to a dedicated extracted
# release directory. Never rename Desktop, Downloads, an arbitrary directory,
# a symlink, a mounted volume, or a cache slot. Keep the old package intact.
def _only_release_files(root: Path, suffix: str) -> bool:
    permitted = {"Emerald3DS-Builder" + suffix, "emerald3ds-builder-cli" + suffix, "_internal",
                 "payload", "README.txt", "LICENSES", ".DS_Store", "desktop.ini"}
    return set(p.name for p in root.iterdir()) <= permitted


def _release_directory(executable: Path, system: str, cache: Path) -> Path | None:
    suffix = ".exe" if system == "Windows" else ""
    root = executable.parent
    if (executable.name != "Emerald3DS-Builder" + suffix
            or not re.fullmatch(r"Emerald3DS-v[0-9]+\.[0-9]+\.[0-9]+-" + system, root.name)
            or root.is_symlink() or executable.is_symlink()
            or root.resolve() != root.absolute()
            or root.resolve().is_relative_to(cache.resolve()) or root.is_mount()):
        return None
    if not _only_release_files(root, suffix):
        return None
    if not (executable.is_file()
            and (root / ("emerald3ds-builder-cli" + suffix)).is_file()
            and (root / "_internal").is_dir()
            and (root / "payload" / "emerald3ds.recipe").is_file()):
        return None
    return root


def _identity(path: Path) -> list[int]:
    info = path.stat()
    return [info.st_dev, info.st_ino]


def replacement_request(cache: Path):
    if not enabled():
        return None
    try:
        exe = Path(sys.executable)
        root = _release_directory(exe, native_platform(), cache)
        if root is not None:
            return {"executable": str(exe), "pid": os.getpid(),
                    "identity": _identity(root), "exe_identity": _identity(exe)}
    except OSError:
        pass
    return None


def take_replacement_request():
    raw = os.environ.pop(REPLACE_HANDOFF, "")
    try:
        return json.loads(raw) if raw else None
    except ValueError:
        return None


def _wait_for_exit(pid: int, timeout: float = 45) -> bool:
    """Wait outside the old process, especially for Windows loaded DLLs."""
    if type(pid) is not int or pid <= 0 or pid == os.getpid():
        return False
    if sys.platform == "win32":
        import ctypes
        from ctypes import wintypes
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
        kernel.OpenProcess.restype = wintypes.HANDLE
        kernel.WaitForSingleObject.argtypes = (wintypes.HANDLE, wintypes.DWORD)
        kernel.WaitForSingleObject.restype = wintypes.DWORD
        kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
        handle = kernel.OpenProcess(0x00100000, False, pid)  # SYNCHRONIZE
        if not handle:
            return ctypes.get_last_error() == 87  # no such process
        try:
            return kernel.WaitForSingleObject(handle, int(timeout * 1000)) == 0
        finally:
            kernel.CloseHandle(handle)
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            return True
        except OSError:
            return False
        time.sleep(.1)
    return False


def promote_original(request, running: Path, current: str, system: str, cache: Path) -> str:
    """Called only by the new GUI after its ready acknowledgement.

    A verified cache copy remains usable regardless of the outcome. Stage the
    complete new folder on the original volume, then swap only with the old
    process gone. A sibling rollback copy is retained even on successful swaps;
    the copies of earlier swaps are then deleted.
    """
    fallback = "Updated builder is running from the cache; original folder unchanged."
    try:
        if not isinstance(request, dict):
            return fallback
        exe = Path(request["executable"])
        root = _release_directory(exe, system, cache)
        if root is None or not _wait_for_exit(request["pid"]):
            return fallback
        with _lock(cache):
            # A second updater may already have replaced this folder.
            def unchanged():
                return (_release_directory(exe, system, cache) == root
                        and _identity(root) == request["identity"]
                        and _identity(exe) == request["exe_identity"])
            if not unchanged():
                return fallback
            asset = _cached_asset(cache, "0.0.0", system)
            if asset is None or version(asset.tag) != version(current):
                return fallback
            archive = cache / (asset.key + ".zip")
            source = running.parent
            if (running.name != exe.name or source.name != asset.folder
                    or not source.resolve().is_relative_to((cache / "installed").resolve())
                    or not _valid_archive(archive, asset)
                    or not _same_extraction(archive, source, asset)):
                return fallback
            # Staging beside the target avoids cross-volume rename failures.
            stage = Path(tempfile.mkdtemp(prefix=SIDE_STAGE, dir=root.parent))
            backup = root.with_name(root.name + ".rollback-" + uuid.uuid4().hex[:12])
            try:
                replacement = extract_archive(archive, stage, asset)
                if not _same_extraction(archive, replacement, asset) or not unchanged():
                    return fallback
                # Preserve all old files, including locally modified payloads,
                # by renaming, never recursively deleting, the original.
                os.rename(root, backup)
                try:
                    os.rename(replacement, root)
                except OSError:
                    try:
                        os.rename(backup, root)
                    except OSError:
                        return f"Updated builder is running. Original retained at {backup}."
                    return fallback
                try:
                    _drop_older_rollbacks(root, backup, system)
                except OSError:
                    pass
                return "Builder updated in place. Previous version retained beside it for rollback."
            finally:
                shutil.rmtree(stage, ignore_errors=True)
    except (OSError, ValueError, TypeError, KeyError, UpdateError, RuntimeError, zipfile.BadZipFile):
        return fallback
