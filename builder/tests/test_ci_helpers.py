"""CI policy, immutable image inputs and shared-spatial checksum regressions."""
from pathlib import Path
import copy
import os
import shutil
import subprocess
import sys
import tempfile
import tomllib
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from ci_engine import documentation_only, needs_engine_build, spatial_manifest, SPATIAL_FILES, parallelism, select_geometry_workers
from ci_host_tools import TOOLS, restore, save
from docker_release import image_spec


class ChangesTests(unittest.TestCase):
    def test_documentation_allowlist(self):
        self.assertTrue(documentation_only(["README.md", "docs/nested/details.md"]))
        for paths in ([], ["3ds_port/README.md"], ["docs/benchmark.json"],
                      ["README.md", "tools/ci_engine.py"], [".github/workflows/ci.yml"],
                      ["LICENSE-PORT.md"], ["upstream.lock"]):
            with self.subTest(paths=paths):
                self.assertFalse(documentation_only(paths))

    def test_real_git_diff_and_fail_closed(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)

            def git(*args):
                return subprocess.check_output(["git", *args], cwd=root, text=True).strip()

            git("init", "-q")
            git("config", "user.name", "CI fixture")
            git("config", "user.email", "fixture@example.test")
            (root / "code.c").write_text("int x;\n", encoding="utf-8")
            (root / "README.md").write_text("Before\n", encoding="utf-8")
            git("add", ".")
            git("commit", "-qm", "base")
            base = git("rev-parse", "HEAD")
            (root / "README.md").write_text("After\n", encoding="utf-8")
            git("add", ".")
            git("commit", "-qm", "docs")
            self.assertFalse(needs_engine_build("pull_request", base, "HEAD", cwd=root))
            self.assertTrue(needs_engine_build("push", base, "HEAD", cwd=root))
            self.assertTrue(needs_engine_build("pull_request", "missing", "HEAD", cwd=root))
            (root / "docs").mkdir()
            git("mv", "code.c", "docs/example.md")
            git("commit", "-qm", "rename source")
            self.assertTrue(needs_engine_build("pull_request", base, "HEAD", cwd=root))


class ImageTests(unittest.TestCase):
    def test_both_patch_pins_are_immutable_and_distinct(self):
        lock = tomllib.loads((ROOT / "upstream.lock").read_text(encoding="utf-8"))
        tags = []
        for version in ("3.15.2", "3.15.3"):
            pin = copy.deepcopy(lock)
            pin["python"]["image"] = f"python:{version}-slim-bookworm"
            tag, args = image_spec(pin)
            tags.append(tag)
            self.assertRegex(args["PYTHON_IMAGE"], rf"python:{version}-slim-bookworm@sha256:[0-9a-f]{{64}}$")
            self.assertRegex(args["DEVKITARM_IMAGE"], r"@sha256:[0-9a-f]{64}$")
        self.assertNotEqual(*tags)

    def test_release_versions_cli_without_checkout_on_pythonpath(self):
        # Match the hosted CI entry point without relying on the test process's
        # imports or inherited PYTHONPATH (or even the repository working dir).
        env = dict(os.environ)
        env.pop("PYTHONPATH", None)
        with tempfile.TemporaryDirectory() as temp:
            output = subprocess.check_output(
                [sys.executable, str(ROOT / "tools" / "ci_engine.py"), "release-versions"],
                cwd=temp, env=env, text=True,
            )
        fields = dict(line.split("=", 1) for line in output.splitlines())
        lock = tomllib.loads((ROOT / "upstream.lock").read_text(encoding="utf-8"))
        tag, args = image_spec(lock)
        self.assertEqual(fields, {
            "python": lock["python"]["image"].removeprefix("python:").split("-", 1)[0],
            "pillow": lock["python"]["pillow"],
            "python_image": args["PYTHON_IMAGE"],
            "devkit_image": args["DEVKITARM_IMAGE"],
            "image_key": tag.split(":", 1)[1],
        })

    def test_unknown_digest_fails_closed(self):
        lock = tomllib.loads((ROOT / "upstream.lock").read_text(encoding="utf-8"))
        lock["python"]["image"] = "python:unreviewed"
        with self.assertRaisesRegex(ValueError, "Python image digest"):
            image_spec(lock)


@unittest.skipUnless(os.name == "posix" and shutil.which("bash"), "requires Bash")
class CompilerCacheTests(unittest.TestCase):
    def test_only_direct_port_source_compiles_are_cached(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            bin_dir = root / "devkitARM" / "bin"
            bin_dir.mkdir(parents=True)
            port = root / "3ds_port"
            port.mkdir()
            compiler = bin_dir / "arm-none-eabi-gcc"
            cache = bin_dir / "ccache"
            compiler.write_text("#!/bin/sh\necho compiler\n", encoding="utf-8")
            cache.write_text("#!/bin/sh\necho cache\n", encoding="utf-8")
            compiler.chmod(0o755)
            cache.chmod(0o755)
            env = dict(os.environ, DEVKITARM=str(bin_dir.parent),
                       PATH=str(bin_dir) + os.pathsep + os.environ["PATH"])

            def run(args, cwd=port):
                return subprocess.check_output(
                    ["bash", str(ROOT / "tools" / "ci_ccache_gcc.sh"), *args],
                    cwd=cwd, env=env, text=True,
                ).strip()

            self.assertEqual(run(["-c", "src/3ds_data.c", "-o", "build/data.o"]), "cache")
            self.assertEqual(run(["-c", "build/generated.c", "-o", "build/gen.o"]), "compiler")
            self.assertEqual(run(["-x", "c", "-c", "-", "-o", "build/upstream.o"]), "compiler")
            self.assertEqual(run(["-E", "src/3ds_data.c"]), "compiler")
            self.assertEqual(run(["-c", "src/upstream.c"], cwd=root), "compiler")
            profile = root / "compiler.tsv"
            env["CI_COMPILER_PROFILE_PATH"] = str(profile)
            self.assertEqual(run(["-c", "src/3ds_data.c", "-o", "build/data.o"]), "cache")
            self.assertEqual(run(["-E", "src/upstream.c"], cwd=root), "compiler")
            self.assertEqual(run(["-x", "c", "-c", "-", "-o", "build/upstream.o"], cwd=root), "compiler")
            self.assertEqual(run(["-c", "build/generated.c", "-o", "build/gen.o"]), "compiler")
            self.assertEqual(run(["build/data.o", "-o", "out.elf"]), "compiler")
            rows = [line.split("\t") for line in profile.read_text().splitlines()]
            self.assertEqual([row[0] for row in rows], [
                "port cacheable compile", "upstream preprocessing", "upstream stdin compile",
                "other compile", "other compiler/link",
            ])
            self.assertTrue(all(int(row[1]) >= 0 and row[2] == "0" for row in rows))
            compiler.write_text("#!/bin/sh\necho failure >&2\nexit 9\n", encoding="utf-8")
            result = subprocess.run(
                ["bash", str(ROOT / "tools" / "ci_ccache_gcc.sh"), "-c", "build/generated.c"],
                cwd=port, env=env, text=True, capture_output=True,
            )
            self.assertEqual(result.returncode, 9)
            self.assertEqual(result.stderr.strip(), "failure")
            self.assertTrue(profile.read_text().splitlines()[-1].endswith("\t9"))



class HostToolsCacheTests(unittest.TestCase):
    def test_exact_host_tool_set_restore_and_reject_corruption(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            tree = root / "upstream"
            cache = root / "cache"
            for name in TOOLS:
                dest = tree / "tools" / name / name
                dest.parent.mkdir(parents=True)
                dest.write_bytes(name.encode())
            self.assertFalse(restore(cache, tree))
            save(cache, tree)
            self.assertEqual({p.name for p in cache.iterdir()}, set(TOOLS) | {"SHA256SUMS"})
            for name in TOOLS:
                (tree / "tools" / name / name).unlink()
            self.assertTrue(restore(cache, tree))
            for name in TOOLS:
                dest = tree / "tools" / name / name
                self.assertEqual(dest.read_bytes(), name.encode())
                dest.unlink()
            (cache / TOOLS[-1]).write_bytes(b"corrupt")
            self.assertFalse(restore(cache, tree))
            self.assertFalse(any((tree / "tools" / n / n).exists() for n in TOOLS))


class ResourceTests(unittest.TestCase):
    def test_parallelism_respects_cpu_memory_and_caps(self):
        gib = 1024 ** 3
        self.assertEqual(parallelism(4, 16 * gib), (4, 4))
        self.assertEqual(parallelism(8, 6 * gib), (3, 2))
        self.assertEqual(parallelism(32, 128 * gib), (8, 8))
        self.assertEqual(parallelism(1, gib), (1, 1))
        self.assertEqual(select_geometry_workers((4, 4), "auto"), (4, 4))
        self.assertEqual(select_geometry_workers((4, 4), "2"), (4, 2))
        with self.assertRaisesRegex(ValueError, "exceeds runner budget"):
            select_geometry_workers((4, 3), "4")
        with self.assertRaisesRegex(ValueError, "Invalid"):
            select_geometry_workers((4, 4), "0")


    @unittest.skipUnless(os.name == "posix" and shutil.which("bash"), "requires Bash")
    def test_profile_preserves_exit_status_and_stdio(self):
        with tempfile.TemporaryDirectory() as temp:
            profile = Path(temp) / "profile.tsv"
            env = dict(os.environ, CI_PROFILE_PATH=str(profile))
            result = subprocess.run(
                ["bash", str(ROOT / "tools" / "ci_profile_python.sh"),
                 "-c", "import sys; print('out'); print('err', file=sys.stderr); sys.exit(7)"],
                capture_output=True, text=True, env=env,
            )
            self.assertEqual(result.returncode, 7)
            self.assertEqual(result.stdout.strip(), "out")
            self.assertEqual(result.stderr.strip(), "err")
            name, milliseconds, status = profile.read_text().strip().split("\t")
            self.assertEqual(name, "-c")
            self.assertGreaterEqual(int(milliseconds), 0)
            self.assertEqual(status, "7")


class SpatialManifestTests(unittest.TestCase):
    def test_manifest_detects_drift_and_missing_output(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for name in SPATIAL_FILES:
                target = root / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(b"synthetic " + name.encode())
            baseline = spatial_manifest(root)
            self.assertEqual(len(baseline.splitlines()), len(SPATIAL_FILES))
            (root / SPATIAL_FILES[0]).write_bytes(b"changed")
            self.assertNotEqual(baseline, spatial_manifest(root))
            (root / SPATIAL_FILES[0]).unlink()
            with self.assertRaisesRegex(ValueError, "Missing or empty"):
                spatial_manifest(root)


if __name__ == "__main__":
    unittest.main()
