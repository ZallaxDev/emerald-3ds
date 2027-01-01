"""ROM-free tests for the release-candidate gate, not game/hardware tests."""
import hashlib
import json
import shutil
import sys
import tempfile
import unittest
import warnings
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import build_web_payload
import release_candidate as gate


class ReleaseCandidateTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.root = Path(cls.temp.name)
        source = build_web_payload.make_synthetic(cls.root / "source")
        cls.fixture = cls.root / "fixture"
        cls.fixture.mkdir()
        for key in ("zip", "manifest"):
            shutil.copy2(source[key], cls.fixture)
        cls.version = "0.0.0-synthetic"
        cls.archive = f"Emerald3DS-v{cls.version}-Windows.zip"
        cls.manifest = json.loads(source["manifest"].read_text())
        with zipfile.ZipFile(source["zip"]) as web, zipfile.ZipFile(cls.fixture / cls.archive, "w") as desktop:
            for item in cls.manifest["files"]:
                name = item["path"]
                if name.startswith("payload/"):
                    desktop.writestr(cls.archive.removesuffix(".zip") + "/" + name, web.read(name))
            for exe in ("Emerald3DS-Builder.exe", "emerald3ds-builder-cli.exe"):
                desktop.writestr(cls.archive.removesuffix(".zip") + "/" + exe, b"MZ synthetic fixture")
            for variant in [cls.manifest, *cls.manifest["variants"]]:
                for ref in variant["assets"].values():
                    if isinstance(ref, dict) and ref.get("releaseAsset"):
                        (cls.fixture / ref["releaseAsset"]).write_bytes(web.read(ref["path"]))
        cls.payload_sums = {
            ref["path"]: ref["sha256"]
            for variant in [cls.manifest, *cls.manifest["variants"]]
            for ref in (variant["assets"]["threeDsx"], variant["assets"]["smdh"], variant["assets"]["recipe"])
        }

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def setUp(self):
        self.case = tempfile.TemporaryDirectory()
        self.addCleanup(self.case.cleanup)
        self.dist = Path(self.case.name) / "dist"
        shutil.copytree(self.fixture, self.dist)
        self.write_sums()

    def write_sums(self):
        top = {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
               for p in self.dist.iterdir() if p.is_file() and p.name != "SHA256SUMS.txt"}
        (self.dist / "SHA256SUMS.txt").write_text("".join(
            f"{digest}  {name}\n" for name, digest in sorted({**top, **self.payload_sums}.items())))

    def verify(self):
        # Existing publication-audit checks already test the synthetic web
        # payload; here assert the new cross-asset consistency rules.
        return gate.verify_dist(self.dist, self.version, synthetic=True, audit=False)

    def test_clean_fixture(self):
        assets, digest = gate.verify_dist(self.dist, self.version, synthetic=True, audit=True)
        self.assertIn(self.archive, assets)
        self.assertEqual(len(digest), 64)

    def test_modified_standalone_rehashed_still_fails(self):
        (self.dist / "Emerald3DS-es.3dsx").write_bytes(b"synthetic wrong variant")
        self.write_sums()
        with self.assertRaisesRegex(gate.CandidateError, "standalone disagrees"):
            self.verify()

    def test_desktop_payload_rehashed_still_fails(self):
        path = self.dist / self.archive
        with zipfile.ZipFile(path) as original:
            members = {item.filename: original.read(item) for item in original.infolist()}
        name = self.archive.removesuffix(".zip") + "/payload/Emerald3DS.3dsx"
        members[name] = b"other synthetic executable"
        with zipfile.ZipFile(path, "w") as archive:
            for member, data in members.items():
                archive.writestr(member, data)
        self.write_sums()
        with self.assertRaisesRegex(gate.CandidateError, "size mismatch|payload differs"):
            self.verify()

    def test_missing_builder_executable_rejected(self):
        path = self.dist / self.archive
        with zipfile.ZipFile(path) as original:
            members = {item.filename: original.read(item) for item in original.infolist()
                       if not item.filename.endswith("/Emerald3DS-Builder.exe")}
        with zipfile.ZipFile(path, "w") as archive:
            for member, data in members.items():
                archive.writestr(member, data)
        self.write_sums()
        with self.assertRaisesRegex(gate.CandidateError, "missing builder executable"):
            self.verify()

    def test_external_embedded_manifest_must_match(self):
        path = self.dist / "web-manifest.json"
        path.write_text(path.read_text() + "\n")
        self.write_sums()
        with self.assertRaisesRegex(gate.CandidateError, "embedded web manifests differ"):
            self.verify()

    def test_unlisted_leftover_is_rejected(self):
        (self.dist / "Emerald3DS-v0.0.0-Windows.zip").write_bytes(b"stale")
        with self.assertRaisesRegex(gate.CandidateError, "stale unlisted"):
            self.verify()

    def test_duplicate_checksum_is_rejected(self):
        file = self.dist / "SHA256SUMS.txt"
        file.write_text(file.read_text() + file.read_text().splitlines()[0] + "\n")
        with self.assertRaisesRegex(gate.CandidateError, "duplicate checksum"):
            self.verify()

    def test_unsafe_checksum_is_rejected(self):
        file = self.dist / "SHA256SUMS.txt"
        file.write_text(file.read_text() + "0" * 64 + "  ../other\n")
        with self.assertRaisesRegex(gate.CandidateError, "unsafe"):
            self.verify()

    def test_duplicate_zip_member_is_rejected(self):
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", UserWarning)
            with zipfile.ZipFile(self.dist / "Emerald3DS-WebPayload.zip", "a") as archive:
                archive.writestr("web-manifest.json", b"{}")
        self.write_sums()
        with self.assertRaisesRegex(gate.CandidateError, "duplicate ZIP"):
            self.verify()

    def test_tampered_zip_rejected_before_reading(self):
        path = self.dist / self.archive
        with path.open("ab") as f:
            f.write(b"tampered")
        with self.assertRaisesRegex(gate.CandidateError, "asset digest mismatch"):
            self.verify()

    def test_wrong_release_version_and_synthetic_candidate_rejected(self):
        with self.assertRaisesRegex(gate.CandidateError, "version/tag"):
            gate.verify_dist(self.dist, "0.0.0", audit=False)
        with self.assertRaisesRegex(gate.CandidateError, "expected a release version"):
            gate.verify_dist(self.dist, self.version, audit=False)

    def test_attestations_are_bound_to_commit_and_assets(self):
        commit, version, sums = "a" * 40, "0.7.0", "b" * 64
        assets = {n: "c" * 64 for n in ("Emerald3DS.3dsx", "Emerald3DS.smdh",
                                       "web-manifest.json", "Emerald3DS-WebPayload.zip",
                                       "Emerald3DS-v0.7.0-Windows.zip")}
        record = gate.template(commit, version, sums, assets)
        with self.assertRaisesRegex(gate.CandidateError, "not passed"):
            gate.verify_report(record, commit, version, sums)
        for check in record["checks"].values():
            check.update(status="pass", testedOn="synthetic test fixture", notes="not a real attestation")
        self.assertEqual(gate.verify_report(record, commit, version, sums, assets), len(gate.CHECKS))
        with self.assertRaisesRegex(gate.CandidateError, "another source commit"):
            gate.verify_report(record, "d" * 40, version, sums)
        with self.assertRaisesRegex(gate.CandidateError, "other release assets"):
            gate.verify_report(record, commit, version, "d" * 64)
        with self.assertRaisesRegex(gate.CandidateError, "attachment list differs"):
            gate.verify_report(record, commit, version, sums, {})
        del record["checks"]["emulator-soak"]
        with self.assertRaisesRegex(gate.CandidateError, "missing or unknown"):
            gate.verify_report(record, commit, version, sums)


if __name__ == "__main__":
    unittest.main()
