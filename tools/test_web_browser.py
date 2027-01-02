#!/usr/bin/env python3
"""ROM-free browser integration test for the published web-payload contract.

The UI/production worker is maintained in the separate website repository.
This test deliberately uses a tiny test worker but the real release ZIP,
real Pyodide runtime, Pillow, and the ZIP's actual Python builder entrypoint.

    python -m pip install playwright==1.62.0
    python -m playwright install --with-deps chromium
    python tools/test_web_browser.py

Use --runtime-dir for a cached copy of the six verified runtime files (the
folder is not modified), and --browser-path for an existing Chromium binary.
No ROMs, game assets, or real release packages are fetched or built.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import functools
import hashlib
import http.server
import json
import mimetypes
from pathlib import Path
import shutil
import sys
import tempfile
import threading
import time
import urllib.request
import zipfile

from build_web_payload import make_synthetic

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "builder"))
from emerald3ds_builder import pak, web  # noqa: E402

# Runtime used by the live website when this probe was introduced. Pin the
# actual CDN files, not the host Python interpreter. See Pyodide's release
# lock for the Pillow artifact. Bump version and all hashes together when the
# website changes runtime; do not introduce an unpinned "latest" download.
RUNTIME = "https://cdn.jsdelivr.net/pyodide/v314.0.7/full/"
RUNTIME_FILES = {
    "pyodide.mjs": "6f1d60f7bf529beb300f0f47983c921d3982363640ba20af0e38efdddbc66109",
    "pyodide.asm.mjs": "f7cdc8ece80678ceb712f8e65ebe6d3a83203a180c399865f49612a051693635",
    "pyodide.asm.wasm": "cc36e3cab04fdfc9a63ff13eb52eae2b911bf46c025cc7b281f394bd3de1d5e6",
    "python_stdlib.zip": "fa1957e5777068fc4f7437f96d860ae2fbe9c19732ba06c84e004ec16dd7dd7a",
    "pyodide-lock.json": "5dc2fc119108bc148c7457dc86e7675b5c87e1cafd420b9c34c1eaef7b36c010",
    "pillow-12.2.0-cp314-cp314-pyemscripten_2026_0_wasm32.whl":
        "e29838b7a756e4ee0f27a9cfa9a387ee0dfa2e9dd44be2dd595130b9f9d93ac3",
}


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def runtime_file(destination: Path, cache: Path | None, entry: tuple[str, str]) -> None:
    name, expected = entry
    path = destination / name
    if cache:
        source = cache / name
        if digest(source) != expected:
            raise RuntimeError(f"Invalid cached runtime file: {source}")
        shutil.copyfile(source, path)
        return
    for attempt in range(3):
        try:
            with urllib.request.urlopen(RUNTIME + name, timeout=30) as response, path.open("wb") as stream:
                # Individual files are all under 10 MiB; bound even a bad CDN
                # response to avoid unbounded consumption of the CI runner.
                remaining = 32 * 1024 * 1024
                while data := response.read(256 * 1024):
                    remaining -= len(data)
                    if remaining < 0:
                        raise RuntimeError(f"Oversized runtime file: {name}")
                    stream.write(data)
            if digest(path) != expected:
                raise RuntimeError(f"Pyodide runtime checksum mismatch: {name}")
            return
        except OSError:
            if attempt == 2:
                raise
            time.sleep(attempt + 1)


def stage_runtime(destination: Path, cache: Path | None) -> None:
    destination.mkdir()
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        list(pool.map(functools.partial(runtime_file, destination, cache), RUNTIME_FILES.items()))


class LocalHandler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def end_headers(self):
        # Model the website's CSP while serving the pinned runtime locally.
        self.send_header("Content-Security-Policy", "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; "
                         "worker-src 'self' blob:; connect-src 'self'; object-src 'none'")
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()


def altered_zip(source: Path, target: Path, *, manifest: dict | None = None, corrupt: bool = False,
                replacements: dict[str, bytes] | None = None) -> None:
    with zipfile.ZipFile(source) as src, zipfile.ZipFile(target, "w", zipfile.ZIP_DEFLATED) as dst:
        for name in src.namelist():
            data = (replacements or {}).get(name, src.read(name))
            if manifest is not None and name == "web-manifest.json":
                data = json.dumps(manifest).encode()
            if corrupt and name == "payload/Emerald3DS.smdh":
                data += b"bad synthetic test"
            dst.writestr(name, data)


START = """async () => {
    window.worker = new Worker('/web_browser_smoke_worker.mjs', {type:'module'});
    await new Promise((resolve, reject) => {
        const timer = setTimeout(() => reject(new Error('worker startup timed out')), 30000);
        window.worker.addEventListener('message', function ready(e) {
            if (e.data.type !== 'worker-ready') return;
            clearTimeout(timer); window.worker.removeEventListener('message', ready); resolve();
        });
        window.worker.addEventListener('error', e => {clearTimeout(timer); reject(new Error(e.message));}, {once:true});
    });
}"""

RUN = """async ({rom, payload, manifest, runtime, language}) => {
    const source = await fetch(rom);
    if (!source.ok) throw new Error(`fixture ROM HTTP ${source.status}`);
    const file = new File([await source.arrayBuffer()], 'synthetic.gba');
    return await new Promise((resolve, reject) => {
        const messages = [];
        const timer = setTimeout(() => finish(new Error('build worker timed out')), 90000);
        function finish(err, result) {
            clearTimeout(timer);
            window.worker.removeEventListener('message', onMessage);
            window.worker.removeEventListener('error', onError);
            if (err) reject(err); else resolve(result);
        }
        function onError(e) {finish(new Error(e.message || 'worker crashed'));}
        function onMessage(e) {
            const message = e.data;
            if (message.type === 'done' || message.type === 'error') {
                if (message.pack) message.pack = Array.from(message.pack);
                finish(null, {message, messages});
            } else messages.push(message);
        }
        window.worker.addEventListener('message', onMessage);
        window.worker.addEventListener('error', onError);
        window.worker.postMessage({type:'build', rom:file, payload, manifest, runtime, language});
    });
}"""


def verify_pack(result: dict, expected: dict, host_pack: bytes, output: Path) -> bytes:
    reply = result["message"]
    assert reply["type"] == "done", result
    body = reply["response"]
    assert body["ok"] and body["apiVersion"] == 2 and body["result"]["abi"] == expected["dataAbi"], body
    progress = [m for m in result["messages"] if m["type"] == "progress"]
    assert progress[0]["stage"] == "rom" and progress[-1]["stage"] == "verify", progress
    assert {m["stage"] for m in progress} == {"rom", "data", "scenery", "verify"}, progress
    fractions = [m["fraction"] for m in progress]
    assert fractions == sorted(fractions) and fractions[0] == 0 and fractions[-1] == 1, progress
    assert any("(1/" in m["detail"] for m in progress if m["stage"] == "scenery"), progress
    data = bytes(reply["pack"])
    assert data == host_pack, "WebAssembly and host builder packs differ"
    output.write_bytes(data)
    with pak.PakReader(output) as reader:
        assert reader.verify() == 3
        assert f"{reader.abi:08x}" == expected["dataAbi"]
        assert reader.rom_sha1.hex() == expected["rom"]["sha1"]
    return data


def expect_error(result: dict, code: str) -> None:
    assert result["message"]["type"] == "error" and result["message"]["error"]["code"] == code, result
    assert "pack" not in result["message"], result


def smoke(root: Path, runtime_cache: Path | None, browser_path: str | None) -> None:
    from playwright.sync_api import sync_playwright

    fixture = make_synthetic(root / "fixture")
    manifest = json.loads(fixture["manifest"].read_bytes())
    (root / "index.html").write_text("<!doctype html><title>Emerald3DS browser contract probe</title>")
    shutil.copyfile(ROOT / "tools/web_browser_smoke_worker.mjs", root / "web_browser_smoke_worker.mjs")
    (root / "fixture/noise.gba").write_bytes(b"invalid test data" * 256)
    altered_zip(fixture["zip"], root / "fixture/corrupt.zip", corrupt=True)
    wrong = json.loads(fixture["manifest"].read_bytes())
    wrong["releaseTag"] = "detached-mismatch"
    (root / "fixture/mismatch.json").write_text(json.dumps(wrong))
    wrong = json.loads(fixture["manifest"].read_bytes())
    wrong["dataAbi"] = "00000001"
    altered_zip(fixture["zip"], root / "fixture/wrong-abi.zip", manifest=wrong)
    (root / "fixture/wrong-abi.json").write_text(json.dumps(wrong))
    wrong = json.loads(fixture["manifest"].read_bytes())
    wrong["schemaVersion"] = 999
    altered_zip(fixture["zip"], root / "fixture/wrong-schema.zip", manifest=wrong)
    (root / "fixture/wrong-schema.json").write_text(json.dumps(wrong))
    # A generator can still fail after a valid startup and fully verified ZIP:
    # exercise that actual Python failure path and ensure the worker can retry.
    broken_generator = b'raise RuntimeError("synthetic generator failure")\n'
    generator_path = "payload/voxelgen/scripts/gen_intro_margins.py"
    broken = json.loads(fixture["manifest"].read_bytes())
    [ref] = [entry for entry in broken["files"] if entry["path"] == generator_path]
    ref.update(size=len(broken_generator), sha256=hashlib.sha256(broken_generator).hexdigest())
    altered_zip(fixture["zip"], root / "fixture/broken-generator.zip", manifest=broken,
                replacements={generator_path: broken_generator})
    (root / "fixture/broken-generator.json").write_text(json.dumps(broken))

    # Host reference is generated with the same synthetic archive's Python
    # entrypoint and real in-process generator; compare actual pack bytes.
    host = {}
    for locale, rom in (("en", fixture["rom"]), ("es", fixture["rom_es"])):
        path = root / f"host-{locale}.pak"
        answer = json.loads(web.run_web_build(str(rom), str(fixture["payload"]), str(path), None,
                                              str(fixture["manifest"]), locale))
        assert answer["ok"], answer
        host[locale] = path.read_bytes()
    stage_runtime(root / "runtime", runtime_cache)
    mimetypes.add_type("text/javascript", ".mjs")
    mimetypes.add_type("application/wasm", ".wasm")
    handler = functools.partial(LocalHandler, directory=str(root))
    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        origin = f"http://127.0.0.1:{server.server_port}"
        try:
            with sync_playwright() as playwright:
                browser = playwright.chromium.launch(headless=True, executable_path=browser_path)
                context = browser.new_context()
                blocked = []

                def route(request_route):
                    request = request_route.request
                    if request.url.startswith(origin + "/") and request.method == "GET":
                        request_route.continue_()
                    else:
                        blocked.append((request.method, request.url))
                        request_route.abort()

                context.route("**/*", route)
                page = context.new_page()
                page.goto(origin + "/index.html")
                page.evaluate(START)
                defaults = {"rom": "/fixture/synthetic-rom.bin", "payload": "/fixture/Emerald3DS-WebPayload.zip",
                            "manifest": "/fixture/web-manifest.json", "runtime": origin + "/runtime/",
                            "language": "en"}

                def build(**options):
                    return page.evaluate(RUN, defaults | options)

                expect_error(build(payload="/fixture/missing.zip"), "network")
                expect_error(build(runtime=origin + "/missing-runtime/"), "runtime_load_failed")
                first = build()
                assert len([m for m in first["messages"] if m["type"] == "runtime-ready"]) == 1, first
                en = dict(rom=manifest["supportedRoms"][0], dataAbi=manifest["dataAbi"])
                verify_pack(first, en, host["en"], root / "browser-en.pak")
                expect_error(build(rom="/fixture/noise.gba"), "rom_unsupported")
                expect_error(build(language="es"), "rom_mismatch")
                expect_error(build(payload="/fixture/corrupt.zip"), "payload_corrupt")
                expect_error(build(manifest="/fixture/mismatch.json"), "payload_corrupt")
                expect_error(build(payload="/fixture/wrong-abi.zip", manifest="/fixture/wrong-abi.json"), "abi_mismatch")
                expect_error(build(payload="/fixture/wrong-schema.zip", manifest="/fixture/wrong-schema.json"), "manifest_invalid")
                expect_error(build(payload="/fixture/broken-generator.zip", manifest="/fixture/broken-generator.json"), "generator_failed")
                second = build(rom="/fixture/synthetic-rom-es.bin", language="es")
                verify_pack(second, manifest["variants"][0], host["es"], root / "browser-es.pak")
                third = build()
                verify_pack(third, en, host["en"], root / "browser-retry.pak")
                for result in (second, third):
                    assert not any(m["type"] == "runtime-ready" for m in result["messages"]), result
                assert not blocked, f"Unexpected browser network request: {blocked}"
                browser.close()
        finally:
            server.shutdown()
            worker.join(timeout=5)
    print("Browser smoke passed: real WASM worker startup, 3 verified builds, 9 failure/retry cases, progress and exact host pack parity.")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime-dir", type=Path)
    parser.add_argument("--browser-path")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="e3ds-web-smoke-") as directory:
        smoke(Path(directory), args.runtime_dir, args.browser_path)


if __name__ == "__main__":
    main()
