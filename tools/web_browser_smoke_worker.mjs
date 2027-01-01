/* A contract probe, NOT the website's worker (that site has its own repo).
 * Exercise the public release payload and actual Pyodide browser entrypoint in
 * a real Web Worker. No game data is involved. Keep this small and independent
 * of the separately deployed website UI. */
let runtime = null;
let runtimeUrl = null;
const root = '/e3ds-smoke';
const report = (type, fields = {}) => self.postMessage({type, ...fields});

async function getBytes(url) {
    const response = await fetch(url);
    if (!response.ok) throw new Error(`HTTP ${response.status}: ${url}`);
    return new Uint8Array(await response.arrayBuffer());
}

async function getRuntime(url) {
    if (runtime && runtimeUrl === url) return runtime;
    report('phase', {phase: 'startingPython'});
    const {loadPyodide} = await import(`${url}pyodide.mjs`);
    const candidate = await loadPyodide({indexURL: url});
    await candidate.loadPackage('pillow');
    try { candidate.runPython('import lzma'); }
    catch { await candidate.loadPackage('lzma'); candidate.runPython('import lzma'); }
    // Import the same stdlib and Pillow modules that real generators require.
    candidate.runPython('import zlib, hashlib, zipfile, PIL.Image; assert PIL.Image.new("RGB", (1,1)).size == (1,1)');
    runtime = candidate;
    runtimeUrl = url;
    report('runtime-ready', {version: runtime.version});
    return runtime;
}

function clean(py) {
    // On every build remove the workspace and imported builder code so a later
    // release/variant or error does not leave stale modules or output behind.
    py.runPython(`
import sys, shutil, gc
shutil.rmtree(${JSON.stringify(root)}, ignore_errors=True)
for name in [n for n in sys.modules if n == 'emerald3ds_builder' or n.startswith('emerald3ds_builder.')]:
    del sys.modules[name]
gc.collect()
`);
}

function checkArchive(py) {
    // Verify the actual release ZIP: every declared size/hash, exact entries,
    // matching detached manifest, and no traversal or duplicate member names.
    // Python owns this test-only ZIP ingestion, not the site's JS ZIP parser.
    return py.runPython(`
import hashlib, json, zipfile
from pathlib import Path, PurePosixPath
root = Path(${JSON.stringify(root)})
with zipfile.ZipFile(root / 'payload.zip') as z:
    names = z.namelist()
    assert len(names) == len(set(names)), 'duplicate ZIP member'
    assert all(not PurePosixPath(n).is_absolute() and '..' not in PurePosixPath(n).parts and '\\\\' not in n for n in names), 'unsafe ZIP member'
    manifest_bytes = z.read('web-manifest.json')
    manifest = json.loads(manifest_bytes)
    assert manifest == json.loads((root/'detached.json').read_bytes()), 'detached manifest differs'
    assert manifest['synthetic'] is True, 'only synthetic fixtures allowed'
    declared = {entry['path']: entry for entry in manifest['files']}
    assert len(declared) == len(manifest['files']), 'duplicate manifest path'
    assert set(names) == set(declared) | {'web-manifest.json'}, 'unexpected or missing ZIP entries'
    for name, ref in declared.items():
        data = z.read(name)
        assert len(data) == ref['size'] and hashlib.sha256(data).hexdigest() == ref['sha256'], f'payload hash/size mismatch: {name}'
    # Only verified members are extracted to the worker's in-memory FS.
    z.extractall(root)
str(manifest_bytes, 'utf-8')
`);
}

async function build(message) {
    let py = null;
    let phase = 'network';
    try {
        if (!self.crypto?.subtle || typeof WebAssembly !== 'object') throw new Error('unsupported browser');
        const [payload, detached] = await Promise.all([getBytes(message.payload), getBytes(message.manifest)]);
        phase = 'runtime_load_failed';
        py = await getRuntime(message.runtime);
        clean(py);
        py.FS.mkdirTree(`${root}/rom`);
        py.FS.mkdirTree(`${root}/out`);
        py.FS.writeFile(`${root}/payload.zip`, payload);
        py.FS.writeFile(`${root}/detached.json`, detached);
        phase = 'payload_corrupt';
        const manifest = JSON.parse(checkArchive(py));
        const entry = manifest.entrypoint;
        phase = 'entrypoint';
        py.runPython(`
import sys
p = ${JSON.stringify(`${root}/${entry.pythonPath}`)}
if p not in sys.path:
    sys.path.insert(0, p)
`);
        py.FS.writeFile(`${root}/rom/rom.gba`, new Uint8Array(await message.rom.arrayBuffer()));
        const mod = py.pyimport(entry.module);
        const run = mod[entry.function];
        if (typeof run !== 'function') throw new Error(`${entry.module}.${entry.function} unavailable`);
        let response;
        try {
            const args = [`${root}/rom/rom.gba`, `${root}/payload`, `${root}/out/emerald3ds.pak`,
                (stage, fraction, detail) => report('progress', {stage, fraction, detail}),
                `${root}/web-manifest.json`];
            if (entry.apiVersion >= 2 && message.language) args.push(message.language);
            response = JSON.parse(String(run(...args)));
        } finally { run.destroy?.(); mod.destroy?.(); }
        if (!response.ok) {
            report('error', {phase: 'build', error: response.error, apiVersion: response.apiVersion});
            return;
        }
        // Send actual generated bytes back across the worker boundary. These
        // are synthetic fixture bytes only; Python in the driver verifies pack.
        const pack = py.FS.readFile(`${root}/out/emerald3ds.pak`).slice();
        self.postMessage({type: 'done', response, pack}, [pack.buffer]);
    } catch (error) {
        report('error', {phase, error: {code: phase, message: String(error)}});
    } finally {
        if (py) clean(py);
    }
}

// Serialize the test requests, as the real website sends only one build at a
// time. A failed request must not poison the queue or hang its next request.
let queue = Promise.resolve();
self.addEventListener('message', event => {
    if (event.data?.type === 'build') queue = queue.then(() => build(event.data));
});
report('worker-ready');
