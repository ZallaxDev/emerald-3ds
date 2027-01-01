# Releasing

A release is a set of assets attached to a GitHub release. None of them ever
contains a ROM, a data pack or anything extracted from the game.

| Asset | For |
|---|---|
| `Emerald3DS-vX.Y.Z-Windows.zip` | the Windows builder: builder, engine-only 3DSX, recipe, `README.txt`, `LICENSES/` |
| `Emerald3DS.3dsx`, `Emerald3DS.smdh` | quick update of the executable when the data ABI did not change |
| `Emerald3DS-es.3dsx` | the same for the Spanish variant (installed as `Emerald3DS.3dsx`) |
| `Emerald3DS-fr.3dsx` | the same for the French variant (installed as `Emerald3DS.3dsx`) |
| `Emerald3DS-it.3dsx` | the same for the Italian variant (installed as `Emerald3DS.3dsx`) |
| `Emerald3DS-ja.3dsx` | the same for the Japanese variant (installed as `Emerald3DS.3dsx`) |
| `Emerald3DS-Forwarder.cia` | optional HOME Menu shortcut that starts the installed 3DSX (Luma3DS) |
| `Emerald3DS-WebPayload.zip` | the web builder (website): payload, builder package, licences, `web-manifest.json` |
| `web-manifest.json` | the same manifest on its own, read by the website without downloading the payload |
| `SHA256SUMS.txt` | SHA-256 of every asset above |

The website (separate repository) discovers each new release through the
GitHub API and uses these assets as they are: publishing the release is all it
takes for the site and its web builder to offer the new version. The contract
between the two is `builder/emerald3ds_builder/webmanifest.py`; keep asset
names as they are, or bump the manifest's `schemaVersion` together with the
website.

## Release checklist (with the website)

The website (`ZallaxDev/emerald-3ds-website`) builds the game in the player's
browser from the assets of the **latest published release**. Since the
release after v0.1.2 every release must follow this list; skipping a step
leaves the site without a web builder or without Quick Update for that
version.

1. **Code and version.** `main` holds the last release and `dev` the work
   since: merge `dev` into `main` for a release (a hotfix is made on `main`
   and merged back into `dev`). The release is made from `main` with the
   web-payload tooling merged (`builder/emerald3ds_builder/web.py`, `webmanifest.py`,
   `tools/build_web_payload.py`). Set the version in
   `builder/emerald3ds_builder/__init__.py` (`__version__`),
   `builder/pyproject.toml` and the placeholder of
   `.github/ISSUE_TEMPLATE/bug_report.yml`, and move `## Unreleased` in
   `CHANGELOG.md` to `## X.Y.Z — YYYY-MM-DD` (the site links changelog
   headings to releases by that version).
2. **Build all assets** with `tools/build_release.py` (see *Steps* below).
   `dist/` must then contain exactly:

   | File | Used by the site for |
   |---|---|
   | `Emerald3DS-WebPayload.zip` | the web builder (downloaded by the browser) |
   | `web-manifest.json` | knowing, without downloading the payload, that the release can be built on the web, which ROM it accepts, its data ABI |
   | `Emerald3DS.3dsx` | Quick Update (path 2: players who keep their `emerald3ds.pak`) |
   | `Emerald3DS.smdh` | listed with the 3DSX |
   | `Emerald3DS-es.3dsx` | Quick Update of the Spanish variant (offered after the local pack check) |
   | `Emerald3DS-fr.3dsx` | Quick Update of the French variant (offered after the local pack check) |
   | `Emerald3DS-ja.3dsx` | Quick Update of the Japanese variant (offered after the local pack check) |
   | `Emerald3DS-Forwarder.cia` | the HOME Menu forwarder (download and FBI QR code) |
   | `Emerald3DS-vX.Y.Z-Windows.zip` | Windows standalone builder and desktop updater |
   | `Emerald3DS-vX.Y.Z-macOS.zip` | macOS standalone builder and desktop updater, when built |
   | `SHA256SUMS.txt` | checksums of everything above |

   The native updater uses the exact platform ZIP name, stable release tag,
   asset byte length, and SHA-256 (GitHub's asset digest, or the matching
   entry in `SHA256SUMS.txt`). Build the native Windows and macOS packages on
   their supported target architectures and attach both if providing desktop
   updates on both platforms. If building on separate hosts, copy both ZIPs
   into the final publication directory and regenerate or merge the checksum
   entries so each published asset has exactly one matching digest. Never
   reuse a desktop ZIP from an earlier tag or attach a web-payload ZIP as
   a native updater. Missing matching assets leave the player's old builder usable.
   Never rename these files: the site recognises assets by name. The
   manifest's `releaseTag` must equal the Git tag (`vX.Y.Z`), which
   `build_release.py` guarantees.
3. **Audit** (already run by `build_release.py`; to repeat it):
   `python tools/release_audit.py --zip dist/Emerald3DS-WebPayload.zip --strict --web-payload`.
4. **Test before publishing**, with the real ROM:
   - Desktop ZIPs: clean target machines, build, install, boot, and verify a
     prior updater-enabled builder can move to the new package. Also test
     launching offline and interrupting the download before retrying. Confirm
     the original executable path opens the new version after successful
     GUI handoff, and a failed or locked replacement preserves the old folder.
   - Web builder: open the website's `/build?payload=local` (local
     `npm run dev` or any deployed copy of the site), choose
     `dist/Emerald3DS-WebPayload.zip` and the ROM, build, copy the ZIP to the SD
     card and boot the game. Use the payload from `dist/`, not the synthetic
     test payload.
   - The builders do not run the voxel generators: `build_release.py` ran
     them (`tools/voxel_precompile.py`, below) and the recipe carries their
     files as programs. To test the generators' own path as well
     (`build_pack(..., precompiled_ok=False)`), once per change to the voxel
     generators: compare the packs of both runners (they must be
     byte-identical):

     ```
     python -c "import sys; sys.path.insert(0, 'builder'); from pathlib import Path; \
     from emerald3ds_builder.build import Payload, build_pack; \
     p = Payload(Path('dist/Emerald3DS-vX.Y.Z-Windows/payload')); \
     build_pack(Path('baserom.gba'), p, Path('/tmp/pre.pak')); \
     build_pack(Path('baserom.gba'), p, Path('/tmp/sub.pak'), precompiled_ok=False); \
     build_pack(Path('baserom.gba'), p, Path('/tmp/inp.pak'), runner='inprocess', precompiled_ok=False)"
     cmp /tmp/pre.pak /tmp/sub.pak && cmp /tmp/sub.pak /tmp/inp.pak
     ```
5. **Require release-candidate verification before publishing.** In the
   maintainer's checkout at the exact candidate commit, after assembling
   all official release assets, run:

   ```sh
   python tools/release_candidate.py prepare --dist dist --version X.Y.Z \
       --commit "$(git rev-parse HEAD)" --evidence candidate-evidence.json
   ```

   This verifies the final SHA256SUMS, stand-alone executables, detached and
   embedded web manifest, builder ZIP executables, variant payloads, public
   ZIP audit, and byte-for-byte agreement between the desktop and web
   payloads. It refuses stale, missing or mixed-release attachments.
   Clean out old release-shaped assets; if combining builder ZIPs from
   multiple platform runs, list their final attachment hashes in the
   checksums file before testing. Do not include local ROMs, packs or saves.

   Fill each evidence record with `status: "pass"`, the actual emulator or
   device/build environment in `testedOn`, and a short result in `notes`.
   The template describes the specific tests: clean boot, starter battles,
   transitions at supported speeds, Contest and Rayquaza regressions,
   save migration, a 30-minute gameplay soak, original 2DS/Old 3DS audio
   and lifecycle, New 3DS stereo, Windows/macOS and web installation,
   and every advertised language. On real devices review the existing
   allocation peak/failure and pacing logs at the same scenes; synthetic
   host peaks are not physical-memory or FPS guarantees.

   ```sh
   python tools/release_candidate.py verify --dist dist --version X.Y.Z \
       --commit "$(git rev-parse HEAD)" --evidence candidate-evidence.json
   ```

   Run **Release candidate verification** in GitHub Actions on that
   exact commit, with the version, checksums SHA-256 printed by prepare,
   and completed evidence JSON (metadata only). It reruns the full usual CI
   plus extended bounded sanitizer trials and both native builders in
   parallel; it must succeed, including the final **Release candidate checks**
   job. A failed or skipped required job is not green. The human entries
   are attestations, not measurements made by hosted runners. Never upload
   private ROMs, saves, logs containing personal data or firmware. The
   workflow does not publish releases or generate game data.

6. **Publish the GitHub release**: tag `vX.Y.Z`, **published** (drafts are
   invisible to the site), not marked pre-release unless it really is one (a
   pre-release is not offered as the latest version while a normal release
   exists). Attach every file of step 2, for example:

   ```
   gh release create vX.Y.Z --title "Beta X.Y.Z" --notes-file notes.md \
       dist/Emerald3DS-WebPayload.zip dist/web-manifest.json \
       dist/Emerald3DS.3dsx dist/Emerald3DS.smdh dist/Emerald3DS-es.3dsx \
       dist/Emerald3DS-fr.3dsx \
       dist/Emerald3DS-Forwarder.cia \
       dist/Emerald3DS-vX.Y.Z-Windows.zip dist/SHA256SUMS.txt
   ```

   The release notes' bullet lists become the highlights on the site's home
   page.
7. **Check the website** (within 5 minutes, its cache time):
   `/api/releases/latest` shows the new tag with `"manifestStatus": "ok"`,
   `"capabilities": {"webBuilder": true, "standalone3dsx": true, ...}` and a
   `quickUpdate` status; `/build` offers only the ROM picker; a real build on
   the deployed site boots.

### Quick Update (path 2)

The site offers "download only `Emerald3DS.3dsx`" to players of the previous
release when both releases' `web-manifest.json` have the same `dataAbi` and
`packSchema`. The data ABI is computed from the pack contents, so it changes by
itself whenever a release changes the game data: nothing to set by hand, just
always attach `web-manifest.json`. Consequences:

- First release with a web payload: v0.1.2 has no manifest, so the site cannot
  prove compatibility; it offers players a local check of their own
  `emerald3ds.pak` header instead (or the full build).
- From then on, a release that keeps the data gets a direct 3DSX download; one
  that changes it sends everyone to the web builder. The game itself also
  refuses an incompatible pack on start-up.
- The direct download is the English `Emerald3DS.3dsx`. Players of another
  language check their own `emerald3ds.pak`: its header names the ROM it was
  built from, the site compares it with that language's `dataAbi` and offers
  its executable (`Emerald3DS-es.3dsx`, `Emerald3DS-fr.3dsx`, `Emerald3DS-it.3dsx`,
  `Emerald3DS-de.3dsx`, `Emerald3DS-ja.3dsx` or `Emerald3DS-pt.3dsx`, saved as
  `Emerald3DS.3dsx`). An English and a Portuguese pack come from the same ROM:
  the site tells them apart by the pack's data ABI.

## Languages

One release covers every language: there is never a release per language.
The 3DS executable cannot be shared (the game data it links against differs
in size between languages, so each has its own data ABI), but everything else
is: `payload/` holds the English executable and recipe plus the voxel
generators, and `payload/es/` (resp. `payload/fr/`, `payload/it/`,
`payload/de/`, `payload/ja/`, `payload/pt/`) the Spanish (resp. French,
Italian, German, Japanese, Brazilian Portuguese) executable and recipe. The
builders (Windows and web) pick the variant whose recipe was made from the
player's ROM; `web-manifest.json` describes the English one at its top level
and the others in `variants` (a site that predates it ignores them and stays
English-only).

Portuguese has no cartridge: it is a fan translation built from the English
ROM (docs/PORTUGUESE.md), so the English ROM makes two variants and only the
game language the player chooses tells them apart. Its variant lists the
English ROM with `"language": "pt"`; the manifest's `entrypoint.apiVersion`
is 2, whose `run_web_build` takes that language as a sixth argument (the site
asks for the language before the ROM). The Windows builder shows a *Game
language* choice when the ROM makes more than one, and its command line takes
`--language pt`. Without a language the ROM's own language is built (English
for the English ROM), as before.

`build_release.py --spanish-rom <clean BPES ROM> --french-rom <clean BPEF ROM>
--italian-rom <clean BPEI ROM> --japanese-rom <clean BPEJ ROM>`
adds the localized variants: each copies this tree's sources (every file Git
does not ignore) to `build/release-es` (resp. `build/release-fr`,
`build/release-it`, `build/release-ja`), localizes them with
`tools/localize_spanish.py` (docs/SPANISH.md), `tools/localize_french.py`
(docs/FRENCH.md), `tools/localize_italian.py` (docs/ITALIAN.md) or
`tools/localize_japanese.py` (docs/JAPANESE.md), builds the engine there and
writes its recipe with the symbol names of `build/spanish-reference.s` (resp.
`build/french-reference.s`, `build/italian-reference.s`,
`build/japanese-reference.s`). `--german-rom <clean BPED ROM>` adds German
the same way (`build/release-de`, docs/GERMAN.md).

`--portuguese` adds the Brazilian Portuguese translation: `build/release-pt`
is localized with `tools/localize_portuguese.py` (the catalogs of
`tools/locales/pt_br/`, no ROM), built with `PORT_LANG=pt_br`, and its recipe
is made from the English ROM with the English game's ELF. The translated texts
are in no ROM, so they are literals of that recipe; `gen_recipe.py
--translation tools/locales/pt_br` encodes the catalog's texts as the game
holds them and counts the literal bytes inside them as *translation* (the
project's own writing, already published in `tools/locales/`) rather than
unexplained (a whole short text, such as a 3-letter name, only where a
string starts). A family of objects (`gEasyChatWordsByLetter_*`) holding, all
together, only 16-bit values the original family holds, in another order,
counts as *reordered*: the EASY CHAT word lists, sorted for the Portuguese
words. Everything else stays held to `--max-literal` and
`--max-game-literal`, so nothing of the game can hide behind the translation.

Without these options the release is English-only, as before.

## Prerequisites (maintainer machine)

- Python of the version `upstream.lock` names under `[python]`, with
  the Pillow version pinned there, to run `build_release.py`: the voxel data
  depends on the interpreter, so the release refuses any other and makes
  `make` run the generators with the same one (`PYTHON=` is set for it).
  `tools/docker_release.py` brings all of it (see *Release environment*).

- A tree from `tools/bootstrap.py --make` (or the maintainer's workspace).
- The supported ROM, and, for each localized variant, that language's clean
  ROM (BPES, BPEF, BPEI, BPED, BPEJ). Portuguese needs no other ROM. The recipe generator also needs the ELF of the
  original game built from the same
  pinned upstream (`make` in the upstream tree's root produces
  `pokeemerald.elf`): its symbol table says
  where each table lives in the ROM. A localized variant uses its own reference
  symbols file instead (`build/<language>-reference.s`, staged by the
  localization script).
- PyInstaller (`pip install pyinstaller`).
- For the forwarder CIA: [makerom](https://github.com/3DSGuy/Project_CTR/releases)
  and [bannertool](https://github.com/diasurgical/bannertool/releases), on
  `PATH` or in `3ds_port/tools-bin/` (ignored by Git). Without them, pass
  `--skip-cia` (the release then has no forwarder).

## Release environment (Docker)

The voxel data a release ships as precompiled programs depends on the
interpreter that made it (docs/VOXEL_PRECOMPILE.md), and the recipe on the
toolchain. `tools/docker_release.py` makes the release in one pinned
environment, from scratch, on Linux, macOS or WSL with Docker:

```
python tools/docker_release.py --rom baserom.gba \
    --spanish-rom esmeralda.gba --french-rom emeraude.gba --italian-rom smeraldo.gba \
    --german-rom smaragd.gba --japanese-rom emerald-ja.gba --portuguese --skip-cia
```

- a fresh tree (`build/release-tree`, `tools/bootstrap.py`);
- the image `tools/release_env/Dockerfile`, from `upstream.lock`: devkitARM by
  digest (`[devkitarm]`), Python by tag **and** the immutable index digest
  (`[python.image_digests]`), Pillow by version (`[python]`);
- the original game's ELF built in it (`build/gba-elf`: the pinned
  pokeemerald, unpatched, with the pinned agbcc, `[agbcc]`), checked to
  rebuild the supported ROM byte for byte;
- in the container, offline: `make tools generated`, then
  `tools/build_release.py` (every step below, the voxel precompile included)
  with `--skip-exe`; options it does not know go to `build_release.py`.
  The assets are copied to `dist/`.

PyInstaller makes an executable for the system it runs on, so the Windows
builder's `.exe` is not made there: make the release on Windows as below
(native devkitPro and the Python version in `upstream.lock`) when the
Windows ZIP is wanted, or attach the Docker release's other assets and the
Windows ZIP of a native run of the same commit (its data is the same: same
pins, and `voxel_precompile.py` proves it against the recipe).

## Steps

```
python tools/build_release.py --version 0.1.0 --rom baserom.gba \
    --gba-elf build/upstream/pokeemerald.elf \
    --spanish-rom esmeralda.gba \
    --french-rom emeraude.gba \
    --japanese-rom emerald-ja.gba \
    --portuguese \
    --make "make -j8 PYTHON=python"
```

This runs `make release`, writes the recipe, precompiles the voxel data into
it (`tools/voxel_precompile.py`: the generators run from the ROM as the
builder runs them, about as long as a player's build took before; it fails
unless their files are exactly those the executable was built with, so no
precompiled data older than the code can be published; each localized
variant is precompiled from its own ROM and tree), assembles
`dist/Emerald3DS-v0.1.0-Windows/` (builder, `payload/Emerald3DS.3dsx`,
`payload/Emerald3DS.smdh`, `payload/emerald3ds.recipe`, `payload/voxelgen/`,
`README.txt`, `LICENSES/`) and zips it, copies the standalone `.3dsx` and
`.smdh` to `dist/`, writes `dist/Emerald3DS-WebPayload.zip` and
`dist/web-manifest.json` (`tools/build_web_payload.py`), audits both ZIPs
(including the ROM scan and, for the web payload, the manifest and its hashes)
and writes `dist/SHA256SUMS.txt`.

For a locally built macOS standalone package, run the same command on a Mac
with `--platform macOS`. Use the Python and Pillow versions pinned in
`upstream.lock`, PyInstaller, and the native release tools above. The script
produces `Emerald3DS-v<version>-macOS.zip` and runs the strict release audit.
The archive preserves PyInstaller's runtime symlinks and is intended for
the architecture of the Python interpreter used to build it. Test the
extracted command-line and graphical builders on that architecture.
To enable macOS desktop auto-updates, publish its native ZIP alongside the
Windows ZIP and final checksums. When the compatible platform ZIP is absent
the updater leaves the current standalone builder working. Linux uses the
source builder.

The macOS packaging CI uses a synthetic payload to check PyInstaller,
archive extraction and both builder executables. Use the versions pinned
in `upstream.lock` when generating and precompiling real game data to keep
the native and web builders compatible.

The web payload can also be made on its own from any release's `payload/`
folder, for example the one inside an already published Windows ZIP:

```
python tools/build_web_payload.py --payload path/to/payload --version 0.1.2 --out dist
python tools/release_audit.py --zip dist/Emerald3DS-WebPayload.zip --strict --web-payload
```

## Before tagging

1. On a clean Windows machine without Python or devkitPro: extract the ZIP,
   run the builder with the ROM, install to an SD card, boot the game.
2. `emerald3ds-builder-cli verify --pak <SD>/3ds/emerald3ds/emerald3ds.pak`.
3. Open the website's build page with `?payload=local`, choose
   `dist/Emerald3DS-WebPayload.zip` and the ROM, build, and check that the
   ZIP it gives boots the game too (the web builder runs the same code with
   in-process generators).
4. Update `CHANGELOG.md` (keep the `## X.Y.Z — YYYY-MM-DD` headings: the
   website links them to the releases), tag `vX.Y.Z`, and attach every file
   listed in `SHA256SUMS.txt` plus `SHA256SUMS.txt` itself.

Do not mark a release as a draft once it should be offered: the website only
reads published releases. A release marked *pre-release* is shown in the
release history but is not offered as the latest version while a normal
release exists.

## HOME Menu forwarder

`3ds_port/forwarder/` builds `Emerald3DS-Forwarder.cia` (`make -C
3ds_port/forwarder`; `build_release.py` does it and passes
`--cia-forwarder Emerald3DS-Forwarder.cia` to `tools/build_web_payload.py`, so
the manifest's `assets.ciaForwarder` names it). Its icon, banner and banner
sound are `3ds_port/assets/artwork/` (`icon.png` 48×48, `banner.png` 256×128,
`banner-sound.wav` up to 3 s).

The CIA contains no game code: it asks Luma3DS's `hb:ldr` to load
`sdmc:/3ds/emerald3ds/Emerald3DS.3dsx`, makes its own title the one Luma loads
3DSX files through (so no Homebrew Launcher title has to be installed) and
restarts itself; Luma then starts the game in its place. The game puts Luma's
previous title back as soon as it starts (`3ds_port/src/main_3ds.c`, argument
`emerald3ds-forwarder:hbldr-tid=`), so the forwarder needs a game from the
same release or later. It is installed once; later updates only replace the 3DSX. Without Luma3DS, or without the
3DSX on the SD card, it shows what is missing. Its title ID (unique ID
`0xE3D52`) and version (`APP_VERSION` in its Makefile) only change when the
forwarder itself changes.

The website shows the CIA with an FBI QR code (*Remote Install → Scan QR
Code*) only when the release really carries it, and a QR code of
`Emerald3DS.3dsx` for Quick Update: FBI saves a scanned 3DSX to
`sdmc:/3ds/Emerald3DS/Emerald3DS.3dsx`, the same file on the SD card's
case-insensitive FAT.

The same pack must never be attached to a release or an issue: it is
generated from the player's ROM.

## Regression checks on pull requests

`build-3ds` is the aggregate required check: it now requires the regular engine,
Python/publication audit, host tests, targeted runtime regressions, GCC/Clang
sanitizers, C/workflow static analysis and real-browser synthetic builder smoke
results. Only the full engine builds may be skipped on allowlisted documentation-only
changes. Native builder packaging remains relevant-path-triggered on ordinary
PRs and is explicitly required on release candidates. All additional suites run
in parallel rather than making each engine job repeat them; the patched production
settings consumers are also checked inside the existing engine build.

The browser probe exercises the release ZIP contract in Chromium using the pinned
Pyodide runtime; it is not a substitute for testing the separately hosted site's
actual UI or the game on hardware. Every reproducible bug fixed in this repository
should receive a targeted ROM-free regression where feasible. Retain the first
failing test, then verify the fix; avoid baselines that merely accept everything.
