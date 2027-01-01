"""Build, audit and run a native macOS builder using a synthetic payload."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from build_release import GENERATORS, PORT, bundle_builder, local_closure, write_builder_zip
from build_web_payload import make_synthetic
from release_audit import main as audit
from emerald3ds_builder import __version__, update


def main() -> None:
    if sys.platform != "darwin":
        raise SystemExit("Run this smoke test on macOS")
    with tempfile.TemporaryDirectory(prefix="emerald3ds-macos-") as tmp:
        root = Path(tmp).resolve()
        fixture = make_synthetic(root / "fixture")
        release = root / f"Emerald3DS-v{__version__}-macOS"
        shutil.copytree(fixture["payload"], release / "payload")
        _, external = local_closure(PORT / "scripts", GENERATORS)
        bundle_builder(release, external, "macOS")
        archive = root / (release.name + ".zip")
        write_builder_zip(release, archive, "macOS")
        if audit(["--zip", str(archive), "--strict", "--rom", str(fixture["rom"])]):
            raise SystemExit("The macOS archive failed the strict audit")

        extracted = root / "extracted"
        subprocess.run(["/usr/bin/unzip", "-q", archive, "-d", extracted], check=True)
        installed = extracted / release.name
        for link in (path for path in release.rglob("*") if path.is_symlink()):
            copied = installed / link.relative_to(release)
            if not copied.is_symlink() or copied.readlink() != link.readlink() or not copied.exists():
                raise SystemExit(f"Runtime symlink did not survive extraction: {link.name}")

        # Exercise the updater's real extraction and native version probe too.
        # Keep the original platform extraction checks above.
        asset = update.Asset("v" + __version__, "macOS", archive.stat().st_size,
                             update._sha256(archive))
        cache = root / "update-cache"
        staged = cache / "installed" / (asset.key + "-smoke")
        staged.mkdir(parents=True)
        updated = update.extract_archive(archive, staged, asset)
        if not update._same_extraction(archive, updated, asset):
            raise SystemExit("Updater extraction differs from the verified archive")
        update._probe(updated, asset)

        # Verify same-path promotion using a real frozen package. The original
        # process is represented by a completed native child; GUI readiness
        # itself is exercised separately by the updater's handoff tests.
        shutil.copy2(archive, cache / (asset.key + ".zip"))
        update._remember(cache, asset)
        finished = subprocess.Popen([sys.executable, "-c", "pass"])
        finished.wait(timeout=15)
        original_gui = installed / "Emerald3DS-Builder"
        request = {"executable": str(original_gui), "pid": finished.pid,
                    "identity": update._identity(installed),
                    "exe_identity": update._identity(original_gui)}
        status = update.promote_original(request, updated / original_gui.name,
                                         __version__, "macOS", cache)
        if "updated in place" not in status:
            raise SystemExit("Native in-place promotion failed: " + status)
        if len(list(installed.parent.glob(installed.name + ".rollback-*"))) != 1:
            raise SystemExit("Native rollback copy missing")
        update._probe(installed, asset)

        probe = root / "check_builder.py"
        probe.write_text(
            "import tkinter\n"
            "from PIL import Image\n"
            "from emerald3ds_builder.build import default_payload\n"
            "from emerald3ds_builder import update\n"
            "assert update.enabled()\n"
            "assert tkinter.Tcl().eval('info patchlevel')\n"
            "assert Image.new('RGB', (1, 1)).tobytes() == bytes(3)\n"
            "assert (default_payload() / 'emerald3ds.recipe').is_file()\n",
            encoding="utf-8",
        )
        subprocess.run([installed / "emerald3ds-builder-cli", "--help"], cwd=root, check=True)
        for exe in ("emerald3ds-builder-cli", "Emerald3DS-Builder"):
            subprocess.run([installed / exe, "--run-script", probe], cwd=root, check=True)
        print("The extracted macOS builders found their payload and loaded Tcl and Pillow.")


if __name__ == "__main__":
    main()
