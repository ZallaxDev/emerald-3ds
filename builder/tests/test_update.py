"""Desktop updater tests: all releases, executables and interruption faults are synthetic."""
import hashlib
import http.client
import io
import json
import os
import stat
import struct
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from emerald3ds_builder import update as u


class Response(io.BytesIO):
    def __init__(self, data, status=200, headers=None, fail_after=None):
        super().__init__(data)
        self.status = status
        self.headers = headers or {}
        self.fail_after = fail_after

    def read(self, size=-1):
        if self.fail_after is not None:
            partial = super().read(self.fail_after)
            self.fail_after = None
            raise http.client.IncompleteRead(partial)
        return super().read(size)


def description(data, tag="v0.9.0", system="Windows"):
    return u.Asset(tag, system, len(data), hashlib.sha256(data).hexdigest())


def release(asset, digest=True, extra=None):
    a = {"name": asset.name, "browser_download_url": asset.url, "size": asset.size,
         "digest": "sha256:" + asset.digest if digest else None, "state": "uploaded"}
    return {"tag_name": asset.tag, "draft": False, "prerelease": False, "assets": [a, *(extra or [])]}


def zip_bytes(system="Windows", extras=None, omit=None):
    tag = "v0.9.0"
    root = f"Emerald3DS-{tag}-{system}/"
    suffix = ".exe" if system == "Windows" else ""
    files = {
        "Emerald3DS-Builder" + suffix: b"fake executable",
        "emerald3ds-builder-cli" + suffix: b"fake cli",
        "_internal/runtime": b"fake",
        "payload/emerald3ds.recipe": b"fixture recipe",
        "payload/Emerald3DS.3dsx": b"fixture image",
        "payload/Emerald3DS.smdh": b"fixture icon",
    }
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as z:
        for path, data in files.items():
            if path != omit:
                info = zipfile.ZipInfo(root + path)
                info.create_system = 3
                info.external_attr = (stat.S_IFREG | 0o755) << 16
                z.writestr(info, data)
        if extras:
            extras(z, root)
    return out.getvalue()


class UpdateTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.cache = Path(self.tmp.name)

    def test_stable_versions_are_compared_numerically(self):
        self.assertGreater(u.version("v0.10.0"), u.version("0.9.0"))
        for tag in ("v0.9.0-beta", "v01.0.0", "latest", "../../0.9.0"):
            with self.subTest(tag=tag), self.assertRaises(u.UpdateError):
                u.version(tag)

    def test_release_check_and_platform_selection(self):
        a = description(b"zip", "v0.10.0")
        data = release(a)
        opener = lambda *_: Response(json.dumps(data).encode())
        self.assertEqual(u.latest_asset("0.9.0", "Windows", opener), a)
        self.assertIsNone(u.latest_asset("0.10.0", "Windows", opener))
        data["prerelease"] = True
        self.assertIsNone(u.latest_asset("0.9.0", "Windows", opener))
        data["prerelease"] = False
        with self.assertRaisesRegex(u.UpdateError, "no downloadable macOS"):
            u.latest_asset("0.9.0", "macOS", opener)

    def test_checksum_fallback_and_unexpected_url(self):
        a = description(b"zip")
        sums = f"https://github.com/{u.REPO}/releases/download/{a.tag}/SHA256SUMS.txt"
        data = release(a, digest=False, extra=[{"name": "SHA256SUMS.txt", "browser_download_url": sums}])
        def opener(url, _):
            return Response(json.dumps(data).encode() if url == u.LATEST
                            else f"{a.digest}  {a.name}\n".encode())
        self.assertEqual(u.latest_asset("0.6.1", "Windows", opener), a)
        data["assets"][0]["browser_download_url"] = "https://evil.example/file.zip"
        with self.assertRaisesRegex(u.UpdateError, "location"):
            u.latest_asset("0.6.1", "Windows", opener)

    def test_drops_mid_download_and_resumes(self):
        data = b"abcdef" * 100
        a = description(data)
        calls = []
        def opener(url, headers):
            calls.append(headers)
            if len(calls) == 1:
                return Response(data, fail_after=123)
            self.assertEqual(headers["Range"], "bytes=123-")
            return Response(data[123:], 206,
                            {"Content-Range": f"bytes 123-{len(data)-1}/{len(data)}"})
        with patch.object(u.time, "sleep"):
            path = u.download(a, self.cache, lambda *_: None, opener=opener)
        self.assertEqual(path.read_bytes(), data)
        self.assertFalse(list(self.cache.glob("*.part")))
        self.assertEqual(len(calls), 2)

    def test_range_ignored_restarts_instead_of_appending(self):
        data = b"complete"
        a = description(data)
        (self.cache / (a.key + ".part")).write_bytes(b"com")
        def opener(url, headers):
            self.assertEqual(headers["Range"], "bytes=3-")
            return Response(data)
        self.assertEqual(u.download(a, self.cache, lambda *_: None, opener=opener).read_bytes(), data)

    def test_short_download_preserved_for_next_launch(self):
        a = description(b"abcdef")
        def broken(url, headers):
            if not headers:
                return Response(b"ab")
            raise OSError("offline")
        with patch.object(u.time, "sleep"):
            with self.assertRaises(u.UpdateError):
                u.download(a, self.cache, lambda *_: None, opener=broken)
        part = self.cache / (a.key + ".part")
        self.assertEqual(part.read_bytes(), b"ab")
        def recovered(url, headers):
            self.assertEqual(headers["Range"], "bytes=2-")
            return Response(b"cdef", 206, {"Content-Range":"bytes 2-5/6"})
        self.assertEqual(u.download(a, self.cache, lambda *_: None, opener=recovered).read_bytes(), b"abcdef")

    def test_digest_mismatch_and_wrong_range_never_publish(self):
        a = description(b"good")
        with patch.object(u.time, "sleep"):
            with self.assertRaises(u.UpdateError):
                u.download(a, self.cache, lambda *_: None, opener=lambda *_: Response(b"evil"))
        self.assertFalse(list(self.cache.glob("*.zip")))
        self.assertFalse(list(self.cache.glob("*.part")))
        (self.cache / (a.key + ".part")).write_bytes(b"go")
        with patch.object(u.time, "sleep"):
            with self.assertRaises(u.UpdateError):
                u.download(a, self.cache, lambda *_: None, opener=lambda *_:
                           Response(b"od", 206, {"Content-Range": "bytes 1-2/4"}))
        self.assertFalse(list(self.cache.glob("*.zip")))

    def test_cancelled_download_does_not_publish(self):
        a = description(b"abcd")
        cancel = threading.Event()
        cancel.set()
        with self.assertRaises(u.Cancelled):
            u.download(a, self.cache, lambda *_: None, cancel, opener=lambda *_: self.fail("network"))
        self.assertFalse(list(self.cache.glob("*.zip")))

    def extract(self, data, system="Windows"):
        a = description(data, system=system)
        path = self.cache / "fixture.zip"
        path.write_bytes(data)
        stage = self.cache / "stage"
        stage.mkdir()
        root = u.extract_archive(path, stage, a)
        return a, path, root

    def test_full_extraction_reuse_and_extra_or_changed_files(self):
        a, path, root = self.extract(zip_bytes())
        self.assertTrue(u._same_extraction(path, root, a))
        (root / "_internal/runtime").write_bytes(b"HACK")
        self.assertFalse(u._same_extraction(path, root, a))
        (root / "_internal/runtime").write_bytes(b"fake")
        (root / "_internal/extra").write_bytes(b"x")
        self.assertFalse(u._same_extraction(path, root, a))

    def test_missing_builder_payload_is_rejected(self):
        a, _, root = self.extract(zip_bytes(omit="payload/Emerald3DS.3dsx"))
        with self.assertRaisesRegex(u.UpdateError, "Incomplete"):
            u.executables(root, a)

    def test_zip_traversal_and_case_collisions_rejected(self):
        for bad in ("../outside", "payload/../../outside", "PAYLOAD/emerald3ds.recipe",
                    "payload/CON.txt", "payload/x:stream", "payload/emerald3ds.recipe/child"):
            with self.subTest(bad=bad), tempfile.TemporaryDirectory() as folder:
                a = description(b"x")
                archive = Path(folder) / "bad.zip"
                archive.write_bytes(zip_bytes(extras=lambda z, root: z.writestr(root + bad, "bad")))
                stage = Path(folder) / "stage"
                stage.mkdir()
                with self.assertRaises(u.UpdateError):
                    u.extract_archive(archive, stage, a)
                self.assertFalse((Path(folder) / "outside").exists())

    @staticmethod
    def link(z, root, target):
        info = zipfile.ZipInfo(root + "_internal/link")
        info.create_system = 3
        info.external_attr = (stat.S_IFLNK | 0o777) << 16
        z.writestr(info, target)

    @unittest.skipIf(os.name == "nt", "macOS symlinks need Unix permissions")
    def test_mac_links_preserved_and_checked(self):
        a, path, root = self.extract(zip_bytes("macOS", lambda z, r: self.link(z, r, "runtime")), "macOS")
        link = root / "_internal/link"
        self.assertTrue(link.is_symlink())
        self.assertEqual(link.read_bytes(), b"fake")
        self.assertTrue(u._same_extraction(path, root, a))
        self.assertTrue((root / "Emerald3DS-Builder").stat().st_mode & 0o111)

    @unittest.skipIf(os.name == "nt", "macOS symlinks need Unix permissions")
    def test_escaping_symlink_rejected(self):
        with self.assertRaises(u.UpdateError):
            self.extract(zip_bytes("macOS", lambda z, r: self.link(z, r, "../../outside")), "macOS")

    def test_native_binary_architecture(self):
        pe = bytearray(128)
        pe[:2] = b"MZ"
        struct.pack_into("<I", pe, 0x3c, 64)
        pe[64:68] = b"PE\0\0"
        struct.pack_into("<H", pe, 68, 0x8664)
        exe = self.cache / "pe"
        exe.write_bytes(pe)
        self.assertEqual(u._archs(exe, "Windows"), {"x86_64"})
        exe.write_bytes(struct.pack("<II", 0xfeedfacf, 0x0100000c))
        self.assertEqual(u._archs(exe, "macOS"), {"arm64"})
        exe.write_bytes(struct.pack(">II", 0xcafebabe, 2) +
                        struct.pack(">IIIII", 0x01000007, 0, 0, 0, 0) +
                        struct.pack(">IIIII", 0x0100000c, 0, 0, 0, 0))
        self.assertEqual(u._archs(exe, "macOS"), {"x86_64", "arm64"})

    def test_rosetta_can_probe_arm64_builder_but_intel_mac_cannot(self):
        data = zip_bytes("macOS")
        asset = description(data, system="macOS")
        archive = self.cache / "native.zip"
        archive.write_bytes(data)
        stage = self.cache / "stage"
        stage.mkdir()
        root = u.extract_archive(archive, stage, asset)
        for name in ("Emerald3DS-Builder", "emerald3ds-builder-cli"):
            (root / name).write_bytes(struct.pack("<II", 0xfeedfacf, 0x0100000c))
        with patch.object(u.platform, "machine", return_value="x86_64"):
            with patch.object(u, "_rosetta_translated", return_value=False):
                with self.assertRaises(u.UpdateError):
                    u.executables(root, asset)
            with patch.object(u, "_rosetta_translated", return_value=True):
                with patch.object(u.subprocess, "run", return_value=u.subprocess.CompletedProcess(
                        [], 0, stdout="0.9.0", stderr="")) as probe:
                    self.assertEqual(u._probe(root, asset), root / "Emerald3DS-Builder")
                    probe.assert_called_once()
                with patch.object(u.subprocess, "run", return_value=u.subprocess.CompletedProcess(
                        [], 1, stdout="", stderr="cannot execute")):
                    with self.assertRaises(u.UpdateError):
                        u._probe(root, asset)
                self.assertEqual(u._supported_archs("Windows"), {"x86_64"})
        with patch.object(u.platform, "machine", return_value="arm64"):
            self.assertEqual(u.executables(root, asset)[0], root / "Emerald3DS-Builder")

    def test_rosetta_sysctl_checks_current_process_and_handles_missing_flag(self):
        import ctypes
        from unittest.mock import Mock
        library = Mock()

        def result(name, output, size, new, length):
            self.assertEqual(name, b"sysctl.proc_translated")
            ctypes.cast(output, ctypes.POINTER(ctypes.c_int)).contents.value = 1
            return 0

        with patch.object(u.sys, "platform", "darwin"), patch.object(ctypes, "CDLL", return_value=library):
            library.sysctlbyname.side_effect = result
            self.assertTrue(u._rosetta_translated())
            library.sysctlbyname.side_effect = None
            library.sysctlbyname.return_value = -1
            self.assertFalse(u._rosetta_translated())
        with patch.object(u.sys, "platform", "win32"), patch.object(ctypes, "CDLL") as load:
            self.assertFalse(u._rosetta_translated())
            load.assert_not_called()

    def test_offline_first_launch_falls_back_and_cached_update_works(self):
        def offline(*_):
            raise OSError("offline")
        status = lambda *_: None
        find = lambda current, opener: u.find_update(current, "Windows", status, cache=self.cache, opener=opener)[0]
        self.assertIsNone(find("0.6.1", offline))
        data = zip_bytes()
        a = description(data)
        def opener(url, headers):
            return Response(json.dumps(release(a)).encode() if url == u.LATEST else data)
        with patch.object(u, "_probe", side_effect=lambda root, asset: root / "Emerald3DS-Builder.exe"):
            offer = find("0.6.1", opener)
            self.assertEqual(offer, u.Offer(a))
            first, tag, _ = u.prepare(offer, status, cache=self.cache, opener=opener)
            self.assertTrue(first.is_file())
            self.assertEqual(tag, a.tag)
            offer = find("0.6.1", offline)
            self.assertEqual(offer, u.Offer(a, from_cache=True))
            cached, tag, _ = u.prepare(offer, status, cache=self.cache, opener=offline)
            self.assertEqual(cached, first)
            self.assertIsNone(find("0.9.0", offline))
            (self.cache / (a.key + ".zip")).write_bytes(b"damaged")
            self.assertIsNone(find("0.6.1", offline))

    def test_looking_for_an_update_neither_downloads_nor_writes_nor_runs(self):
        a = description(zip_bytes())
        asked = []
        def opener(url, headers):
            asked.append(url)
            return Response(json.dumps(release(a)).encode())
        cache = self.cache / "never-created"
        with patch.object(u.subprocess, "run") as run, patch.object(u.subprocess, "Popen") as popen:
            offer, _ = u.find_update("0.6.1", "Windows", lambda *_: None, cache=cache, opener=opener)
        self.assertEqual(offer, u.Offer(a))
        self.assertEqual(asked, [u.LATEST])
        self.assertFalse(cache.exists())
        run.assert_not_called()
        popen.assert_not_called()

    def test_failed_probe_keeps_current_bundle_and_does_not_publish(self):
        data = zip_bytes()
        a = description(data)
        existing = self.cache / "original"
        existing.write_bytes(b"working")
        with patch.object(u, "_probe", side_effect=u.UpdateError("cannot start")):
            exe, _, _ = u.prepare(u.Offer(a), lambda *_: None, cache=self.cache,
                                  opener=lambda *_: Response(data))
        self.assertIsNone(exe)
        self.assertEqual(existing.read_bytes(), b"working")
        self.assertFalse((self.cache / "latest.json").exists())
        self.assertEqual(list((self.cache / "installed").iterdir()), [])

    def test_non_frozen_builders_and_explicit_payload_stay_pinned(self):
        try:
            from emerald3ds_builder import gui
        except ImportError as exc:
            self.skipTest(f"Tk unavailable: {exc}")
        from unittest.mock import Mock
        root = Mock()
        with patch.object(gui.tk, "Tk", return_value=root), patch.object(gui, "App") as app, \
                patch.object(gui, "StartupUpdate") as startup, patch.object(u, "enabled", return_value=False):
            self.assertEqual(gui.main(), 0)
            app.assert_called_once()
            startup.assert_not_called()
        with patch.object(gui.tk, "Tk", return_value=root), patch.object(gui, "App") as app, \
                patch.object(gui, "StartupUpdate") as startup, patch.object(u, "enabled", return_value=True), \
                patch.object(u, "handoff_marker", return_value=None):
            self.assertEqual(gui.main(payload=Path("pinned")), 0)
            app.assert_called_once()
            startup.assert_not_called()

    def startup(self):
        """A StartupUpdate without a display: its widgets are mocks."""
        try:
            from emerald3ds_builder import gui
        except ImportError as exc:
            self.skipTest(f"Tk unavailable: {exc}")
        from unittest.mock import Mock
        import queue
        dialog = object.__new__(gui.StartupUpdate)
        dialog.root, dialog.payload = Mock(), Mock()
        dialog.events = queue.Queue()
        dialog.cancel = threading.Event()
        dialog.active, dialog.restarting, dialog.offer = True, False, None
        dialog.bar, dialog.frame, dialog.status = Mock(), Mock(), Mock()
        dialog.skip, dialog.agree = Mock(), Mock()
        return gui, dialog

    def test_startup_can_continue_after_offline_check_or_skip(self):
        for manual in (False, True):
            with self.subTest(manual=manual):
                gui, dialog = self.startup()
                with patch.object(gui, "App") as app:
                    if manual:
                        dialog.continue_current()
                        dialog.events.put(("ready", Path("not-launched"), "v0.9.0", ""))
                    else:
                        dialog.events.put(("found", None, "Offline; using current builder"))
                    dialog.poll()
                    # The follower sprites stay on whatever the check said.
                    app.assert_called_once_with(dialog.root, dialog.payload)
                    self.assertTrue(dialog.cancel.is_set())
                    self.assertFalse(dialog.active)

    def test_nothing_happens_to_an_offered_update_without_a_click(self):
        gui, dialog = self.startup()
        offer = u.Offer(description(b"zip"))
        dialog.events.put(("found", offer, "Update available"))
        with patch.object(gui, "App") as app, patch.object(gui.threading, "Thread") as thread, \
                patch.object(u, "prepare") as prepare, patch.object(u, "handoff") as handoff:
            for _ in range(5):
                dialog.poll()
            dialog.agree.grid.assert_called_once()
            dialog.skip.configure.assert_called_with(text="Not now")
            for never in (app, thread, prepare, handoff):
                never.assert_not_called()
            self.assertTrue(dialog.active)
            # "Not now": this builder, and the offer cannot be accepted later.
            dialog.continue_current()
            dialog.accept()
            app.assert_called_once_with(dialog.root, dialog.payload)
            for never in (thread, prepare, handoff):
                never.assert_not_called()

    def test_update_button_prepares_the_offered_asset_once(self):
        gui, dialog = self.startup()
        offer = u.Offer(description(b"zip"))
        dialog.accept()      # nothing offered yet
        dialog.events.put(("found", offer, "Update available"))
        with patch.object(gui.threading, "Thread") as thread, \
                patch.object(u, "prepare", return_value=(None, None, "failed")) as prepare:
            dialog.poll()
            dialog.accept()
            dialog.accept()  # a double click
            thread.assert_called_once()
            self.assertEqual(thread.call_args.kwargs["args"], (offer,))
            prepare.assert_not_called()
            thread.call_args.kwargs["target"](offer)
            self.assertIs(prepare.call_args.args[0], offer)

    def test_offline_followers_never_use_network_and_cli_accepts_flag(self):
        from emerald3ds_builder import followers, cli
        fetcher = followers.default_fetcher(network=False)
        self.assertFalse(fetcher.network)
        with patch.object(cli, "cmd_install", return_value=0) as install:
            self.assertEqual(cli.main(["install", "--rom", "a.gba", "--sd", "sd", "--offline"]), 0)
            self.assertTrue(install.call_args.args[0].offline)
        with patch.object(cli, "cmd_build", return_value=0) as build:
            self.assertEqual(cli.main(["build", "--rom", "a.gba", "--output", "out", "--offline"]), 0)
            self.assertTrue(build.call_args.args[0].offline)

    def promotion_fixture(self, system="Windows"):
        data = zip_bytes(system)
        asset = description(data, system=system)
        cache = self.cache / "cache"
        slot = cache / "installed" / (asset.key + "-test")
        slot.mkdir(parents=True)
        archive = cache / (asset.key + ".zip")
        archive.write_bytes(data)
        source = u.extract_archive(archive, slot, asset)
        u._remember(cache, asset)
        suffix = ".exe" if system == "Windows" else ""
        name = "Emerald3DS-Builder" + suffix
        old = self.cache / f"Emerald3DS-v0.8.0-{system}"
        old.mkdir()
        (old / name).write_bytes(b"old gui")
        (old / ("emerald3ds-builder-cli" + suffix)).write_bytes(b"old cli")
        (old / "_internal").mkdir()
        (old / "payload").mkdir()
        (old / "payload" / "emerald3ds.recipe").write_bytes(b"old recipe")
        request = {"executable": str(old / name), "pid": 1234,
                   "identity": u._identity(old), "exe_identity": u._identity(old / name)}
        return cache, source / name, old, request

    def test_successful_promotion_preserves_original_path_and_rollback(self):
        for system in ("Windows", "macOS"):
            # Separate fixture root for each package platform.
            with self.subTest(system=system), tempfile.TemporaryDirectory() as folder:
                with patch.object(self, "cache", Path(folder).resolve()):
                    cache, running, old, request = self.promotion_fixture(system)
                    with patch.object(u, "_wait_for_exit", return_value=True):
                        status = u.promote_original(request, running, "0.9.0", system, cache)
                    self.assertIn("updated in place", status)
                    self.assertEqual((old / running.name).read_bytes(), b"fake executable")
                    backups = list(old.parent.glob(old.name + ".rollback-*"))
                    self.assertEqual(len(backups), 1)
                    self.assertEqual((backups[0] / running.name).read_bytes(), b"old gui")
                    self.assertEqual((old / "payload" / "emerald3ds.recipe").read_bytes(), b"fixture recipe")

    def test_gui_does_not_start_promotion_before_ready_acknowledgement(self):
        from unittest.mock import Mock
        try:
            from emerald3ds_builder import gui
        except ImportError:
            self.skipTest("Tkinter unavailable")
        root = Mock()
        marker = self.cache / "ready"
        request = {"pid": 123}
        with patch.object(gui.tk, "Tk", return_value=root), patch.object(gui, "App"), \
                patch.object(u, "enabled", return_value=True), \
                patch.object(u, "handoff_marker", return_value=marker), \
                patch.object(u, "take_replacement_request", return_value=request), \
                patch.object(gui.threading, "Thread") as worker, \
                patch.object(u, "signal_ready", side_effect=OSError("ack failed")):
            gui.main()
            worker.assert_not_called()
            root.after_idle.call_args.args[0]()
            worker.assert_not_called()
            root.destroy.assert_called_once()
        root.reset_mock()
        with patch.object(gui.tk, "Tk", return_value=root), patch.object(gui, "App"), \
                patch.object(u, "enabled", return_value=True), \
                patch.object(u, "handoff_marker", return_value=marker), \
                patch.object(u, "take_replacement_request", return_value=request), \
                patch.object(gui.threading, "Thread") as worker, \
                patch.object(u, "signal_ready") as signal:
            gui.main()
            worker.assert_not_called()
            root.after_idle.call_args.args[0]()
            signal.assert_called_once()
            worker.return_value.start.assert_called_once()
            self.assertFalse(worker.call_args.kwargs["daemon"])

    def test_promotion_keeps_original_if_parent_still_running(self):
        cache, running, old, request = self.promotion_fixture()
        with patch.object(u, "_wait_for_exit", return_value=False):
            self.assertIn("unchanged", u.promote_original(request, running, "0.9.0", "Windows", cache))
        self.assertEqual((old / running.name).read_bytes(), b"old gui")

    def test_promotion_does_not_move_user_files_or_unrecognized_directory(self):
        cache, running, old, request = self.promotion_fixture()
        (old / "my-ROM.gba").write_bytes(b"mine")
        with patch.object(u, "_wait_for_exit", return_value=True):
            self.assertIn("unchanged", u.promote_original(request, running, "0.9.0", "Windows", cache))
        self.assertEqual((old / "my-ROM.gba").read_bytes(), b"mine")
        self.assertEqual((old / running.name).read_bytes(), b"old gui")

    def test_promotion_rejects_changed_target_and_tampered_source(self):
        cache, running, old, request = self.promotion_fixture()
        invalid = dict(request, identity=[-1, -1])
        with patch.object(u, "_wait_for_exit", return_value=True):
            self.assertIn("unchanged", u.promote_original(invalid, running, "0.9.0", "Windows", cache))
            running.write_bytes(b"tampered")
            self.assertIn("unchanged", u.promote_original(request, running, "0.9.0", "Windows", cache))
        self.assertEqual((old / running.name).read_bytes(), b"old gui")

    def test_promotion_leaves_one_rollback_and_nobody_elses_files(self):
        cache, running, old, request = self.promotion_fixture()
        def rollback(tail, extra=None):
            path = old.with_name(old.name + ".rollback-" + tail)
            (path / "payload").mkdir(parents=True)
            (path / running.name).write_bytes(b"older gui")
            if extra:
                (path / extra).write_bytes(b"mine")
            return path
        older = rollback("0123456789ab")
        kept = [rollback("aaaaaaaaaaaa", "notes.txt"), rollback("bbbbbbbbbbbb", "payload/my.gba"),
                rollback("my-own-copy")]
        other = old.with_name("Emerald3DS-v0.7.0-Windows.rollback-0123456789ab")
        other.mkdir()
        abandoned = old.with_name(u.SIDE_STAGE + "x1_y2z3a")
        abandoned.mkdir()
        with patch.object(u, "_wait_for_exit", return_value=True):
            self.assertIn("in place", u.promote_original(request, running, "0.9.0", "Windows", cache))
        self.assertFalse(older.exists() or abandoned.exists())
        self.assertTrue(all(p.is_dir() for p in [*kept, other]))
        new = set(old.parent.glob(old.name + ".rollback-*")) - set(kept)
        self.assertEqual([(p / running.name).read_bytes() for p in new], [b"old gui"])
        self.assertFalse(list(old.parent.glob(u.SIDE_STAGE + "*")))

    def test_failed_promotion_keeps_earlier_rollbacks(self):
        cache, running, old, request = self.promotion_fixture()
        older = old.with_name(old.name + ".rollback-0123456789ab")
        older.mkdir()
        with patch.object(u, "_wait_for_exit", return_value=False):
            u.promote_original(request, running, "0.9.0", "Windows", cache)
        self.assertTrue(older.is_dir())

    def cached_versions(self):
        cache = self.cache / "cache"
        slots = {}
        for tag in ("v0.8.0", "v0.9.0", "v0.10.0"):
            key = f"Emerald3DS-{tag}-Windows-" + "a" * 20
            slots[tag] = cache / "installed" / (key + "-test")
            (slots[tag] / "builder").mkdir(parents=True)
            (slots[tag] / "builder" / "gui").write_bytes(b"gui")
            (cache / (key + ".zip")).write_bytes(b"zip")
            (cache / (key + ".part")).write_bytes(b"part")
        (cache / "installed" / ".stage-crash").mkdir()
        (cache / "installed" / "unrelated").mkdir()
        (cache / "latest.json").write_text("{}")
        return cache, slots

    def left(self, cache):
        return {tag for tag in ("v0.8.0", "v0.9.0", "v0.10.0")
                if list(cache.glob(f"Emerald3DS-{tag}-*")) or list(cache.glob(f"installed/Emerald3DS-{tag}-*"))}

    def test_clean_up_keeps_only_what_can_still_be_used(self):
        cache, slots = self.cached_versions()
        u.clean_up(slots["v0.9.0"] / "builder" / "gui", "0.9.0", cache)
        self.assertEqual(self.left(cache), {"v0.9.0", "v0.10.0"})
        # The same version, started from its own folder: its cache is a duplicate.
        u.clean_up(self.cache / "elsewhere" / "gui", "0.9.0", cache)
        self.assertEqual(self.left(cache), {"v0.10.0"})
        self.assertEqual({p.name for p in (cache / "installed").iterdir()},
                         {"unrelated", slots["v0.10.0"].name})
        self.assertTrue((cache / "latest.json").is_file())

    def test_clean_up_without_a_cache_or_under_another_updater(self):
        u.clean_up(self.cache / "gui", "0.9.0", self.cache / "none")
        self.assertFalse((self.cache / "none").exists())
        cache, _ = self.cached_versions()
        with u._lock(cache):
            u.clean_up(self.cache / "gui", "0.9.0", cache)
        self.assertEqual(self.left(cache), {"v0.8.0", "v0.9.0", "v0.10.0"})

    @unittest.skipIf(os.name == "nt", "Windows refuses the rename by itself")
    def test_clean_up_leaves_a_slot_another_builder_runs_from(self):
        cache, slots = self.cached_versions()
        with patch.object(u, "_held", []) as held:
            u.hold_slot(slots["v0.8.0"] / "builder" / "gui", cache)
            u.clean_up(self.cache / "gui", "0.9.0", cache)
            self.assertTrue((slots["v0.8.0"] / "builder" / "gui").is_file())
            held.pop().close()
        u.clean_up(self.cache / "gui", "0.9.0", cache)
        self.assertEqual(self.left(cache), {"v0.10.0"})

    def test_clean_up_leaves_a_slot_that_cannot_be_moved_whole(self):
        cache, slots = self.cached_versions()
        with patch.object(u.os, "rename", side_effect=PermissionError("in use")):
            u.clean_up(self.cache / "gui", "0.9.0", cache)
        self.assertTrue((slots["v0.8.0"] / "builder" / "gui").is_file())

    def test_promotion_rolls_back_if_second_rename_fails(self):
        cache, running, old, request = self.promotion_fixture()
        real_rename = os.rename

        def rename(src, dst):
            if Path(dst) == old and Path(src).name == "Emerald3DS-v0.9.0-Windows":
                raise PermissionError("locked")
            return real_rename(src, dst)

        with patch.object(u, "_wait_for_exit", return_value=True), patch.object(u.os, "rename", side_effect=rename):
            self.assertIn("unchanged", u.promote_original(request, running, "0.9.0", "Windows", cache))
        self.assertEqual((old / running.name).read_bytes(), b"old gui")
        self.assertFalse(list(old.parent.glob(old.name + ".rollback-*")))

    def test_handoff_success_and_failed_child(self):
        from unittest.mock import Mock
        exe = self.cache / "builder.exe"
        child = Mock()
        child.poll.return_value = None
        def ready(*args, **kwargs):
            env = kwargs["env"]
            self.assertEqual(env["PYINSTALLER_RESET_ENVIRONMENT"], "1")
            Path(env[u.HANDOFF]).write_text("v0.9.0")
            return child
        with patch.object(u.subprocess, "Popen", side_effect=ready):
            self.assertTrue(u.handoff(exe, "v0.9.0", self.cache))
        child.terminate.assert_not_called()
        child.poll.return_value = 1
        with patch.object(u.subprocess, "Popen", return_value=child):
            self.assertFalse(u.handoff(exe, "v0.9.0", self.cache))
        with patch.object(u.subprocess, "Popen", side_effect=OSError("cannot execute")):
            self.assertFalse(u.handoff(exe, "v0.9.0", self.cache))


if __name__ == "__main__":
    unittest.main()
