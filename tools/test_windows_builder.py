"""Build, audit and run the native Windows package with synthetic inputs.

    python tools/test_windows_builder.py [--keep DIR]

--keep leaves the tested builder (its executables, no payload) in DIR: a release
made on another system completes its Windows ZIP with it.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

from build_release import GENERATORS, PORT, bundle_builder, local_closure, write_builder_zip
from build_web_payload import make_synthetic
from release_audit import main as audit
from emerald3ds_builder import __version__, update


def main() -> None:
    if sys.platform != "win32":
        raise SystemExit("Run this smoke test on Windows")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--keep", type=Path)
    args = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="emerald3ds-windows-") as tmp:
        root = Path(tmp).resolve()
        fixture = make_synthetic(root / "fixture")
        release = root / f"Emerald3DS-v{__version__}-Windows"
        shutil.copytree(fixture["payload"], release / "payload")
        _, external = local_closure(PORT / "scripts", GENERATORS)
        bundle_builder(release, external, "Windows")
        archive = root / (release.name + ".zip")
        write_builder_zip(release, archive, "Windows")
        if audit(["--zip", str(archive), "--strict", "--rom", str(fixture["rom"])]):
            raise SystemExit("The Windows archive failed the strict audit")
        extracted = root / "extracted"
        with zipfile.ZipFile(archive) as zf:
            zf.extractall(extracted)
        installed = extracted / release.name
        cli = installed / "emerald3ds-builder-cli.exe"
        gui = installed / "Emerald3DS-Builder.exe"
        subprocess.run([cli, "--help"], cwd=root, check=True, timeout=60)
        # Exercise the updater's real extraction and native version probe too.
        # Keep the original platform extraction checks above.
        asset = update.Asset("v" + __version__, "Windows", archive.stat().st_size,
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
        original_gui = installed / "Emerald3DS-Builder.exe"
        request = {"executable": str(original_gui), "pid": finished.pid,
                    "identity": update._identity(installed),
                    "exe_identity": update._identity(original_gui)}
        status = update.promote_original(request, updated / original_gui.name,
                                         __version__, "Windows", cache)
        if "updated in place" not in status:
            raise SystemExit("Native in-place promotion failed: " + status)
        if len(list(installed.parent.glob(installed.name + ".rollback-*"))) != 1:
            raise SystemExit("Native rollback copy missing")
        update._probe(installed, asset)

        # Verify that both frozen entry points load their own payload, Tcl
        # and Pillow, including the windowed executable's no-stdout path.
        probe = root / "check_builder.py"
        marker = root / "probe.ok"
        probe.write_text(
            "import tkinter\n"
            "from pathlib import Path\n"
            "from PIL import Image\n"
            "from emerald3ds_builder.build import default_payload\n"
            "from emerald3ds_builder import update\n"
            "assert update.enabled()\n"
            "assert tkinter.Tcl().eval('info patchlevel')\n"
            "assert Image.new('RGB', (1, 1)).tobytes() == bytes(3)\n"
            "assert (default_payload() / 'emerald3ds.recipe').is_file()\n"
            "Path('probe.ok').write_text('ok', encoding='utf-8')\n",
            encoding="utf-8",
        )
        for exe in (cli, gui):
            marker.unlink(missing_ok=True)
            subprocess.run([exe, "--run-script", probe], cwd=root, check=True, timeout=60)
            if marker.read_text(encoding="utf-8") != "ok":
                raise SystemExit(f"Probe failed for {exe.name}")
        # The ordinary CLI deliberately refuses fake ROMs. Only the test
        # passes its synthetic recipe's SHA explicitly to the existing
        # checker and then exercises the frozen pack writer and subprocess
        # generator, without relaxing the production ROM validation.
        pack_probe = root / "build_synthetic.py"
        pack_probe.write_text(
            "from pathlib import Path\n"
            "from emerald3ds_builder.build import Payload, build_pack, default_payload\n"
            "from emerald3ds_builder.recipe import Recipe\n"
            "from emerald3ds_builder.rom import load_rom\n"
            "from emerald3ds_builder.pak import PakReader\n"
            "payload = Payload(default_payload())\n"
            "recipe = Recipe.load(default_payload() / 'emerald3ds.recipe')\n"
            "source = Path('fixture/synthetic-rom.bin')\n"
            "rom = load_rom(source, supported=(recipe.rom_sha1,))\n"
            "build_pack(source, payload, Path('synthetic.pak'), rom=rom, runner='subprocess', follower_fetcher=False)\n"
            "with PakReader(Path('synthetic.pak')) as reader:\n"
            "    assert reader.read('data/synthetic_fill.bin') == bytes([0x5A]) * 512\n"
            "    assert reader.verify() > 0\n",
            encoding="utf-8",
        )
        subprocess.run([cli, "--run-script", pack_probe], cwd=root, check=True, timeout=180)
        subprocess.run([cli, "verify", "--pak", root / "synthetic.pak"], cwd=root, check=True, timeout=60)
        if args.keep:
            shutil.copytree(installed, args.keep, ignore=shutil.ignore_patterns("payload"))
        print("The extracted Windows builders loaded Tcl and Pillow and built and verified a synthetic pack.")


if __name__ == "__main__":
    main()
