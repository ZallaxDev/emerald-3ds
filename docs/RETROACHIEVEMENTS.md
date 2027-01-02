# RetroAchievements feasibility and staged integration (#215)

**Developer-only spectator preview; not available in standard builds.** The immediate
goal is to establish that the existing GBA set can be evaluated faithfully
inside the native port. The default game does not make network requests,
prompt for credentials, submit achievements, change saves, or allocate any
achievement runtime state. This draft intentionally does not close #215.

## Policy and dependency

RetroAchievements' [recomp/decomp policy](https://docs.retroachievements.org/general/recomps-and-decomps)
allows existing achievement sets in casual mode, not hardcore or leaderboard
submission. Use the original ROM's RA identity, not a hardcoded game ID or a
locally maintained recreation of achievement conditions. Before shipping,
register the project's own consistent User-Agent with RAdmin; send users to
this project's issue tracker for port-specific problems.

The preview uses the official MIT-licensed
[rcheevos](https://github.com/RetroAchievements/rcheevos) v12.5.0, pinned to
`1433173220a7eaede6a9ed7a18e94117be1821e0`. No third-party C source is bundled into the regular game. The optional
developer build links from the explicitly supplied pinned source directory. The CI downloads the immutable
source archive and verifies SHA-256 before building it. The client is
initialized casual-only, permanently spectator for a loaded set, and the
transport boundary independently allows only login, fetching definitions, and fetching prior earned history (read-only).
It cannot submit an unlock, leaderboard result, heartbeat or start a session.
Host tests supply synthetic API responses in process, not from the real service.

## Native address bridge

The GBA address domain expected by rcheevos 12.5 is:

| Original memory | RA offset | Size |
| --- | --- | --- |
| IWRAM 0x03000000 | 0x00000 | 32 KiB |
| EWRAM 0x02000000 | 0x08000 | 256 KiB |
| Save RAM 0x0e000000 | 0x48000 | 64 KiB (not implemented) |

The port's native ARM11 addresses are unrelated. A contiguous copy of its RAM,
or simply subtracting the original GBA base address, would evaluate arbitrary
memory. Instead, obtain original symbol sizes/addresses from the verified
unpatched English GBA ELF used by the release recipe pipeline. Map only
specifically reviewed live state, never arbitrary native pointers. The
20 original symbol records include party/battle state, save and PC
storage allocations and three dynamic pointer slots. Field-level checks
protect mapped offsets in the original save structures. The native pointer
offset inside the randomised allocation is translated back into a GBA
pointer value in little endian. The map must be reconstructed on the game
thread before each evaluation; it must not be cached across a reset, load or
save-block relocation.

Unrecognised bytes, gaps, invalid pointers, overlaps and out-of-range requests
are rejected (a failed read does not overwrite the output buffer). Supported
ranges include party contents/counts, battle outcome and type, battlers,
play-time counter state, Cut area size, current map song identifier, opponent ID,
contest category/rank and
selected save fields (flags, variables, counters, Pokédex, encrypted fields,
bag, money and location) and PC boxes. 35 additional individually checked Battle Frontier fields cover challenge state,
selected party, trainer IDs, facility streaks, records, battled brains, prizes
and battle points. Raw Frontier bitfields, rental/record structures, unreviewed heap offsets, arbitrary
native pointers, save RAM and other unmapped variables remain unsupported. The portability assertions guard sizes and selected
offsets; they do not prove that every bit or runtime transition is equivalent
to the original game. Indirect reads may need additional auditing even when
the base pointer is recognised. Do not enable real submissions on this basis.

### Minigame heap-compatible references

The original English achievement set reads four addresses inside a dynamic
GBA heap allocation. The public RetroAchievements code notes for game 668
identify them as slot-machine state/payout and berry-blending end state/player
count. Their offsets were independently checked against the named source
structures. The native side snapshots those four fields **only** from the
currently active callback and its non-null scene object. The 16-bit player
count read includes the adjacent reserved byte as it does in the original.
No arbitrary native heap bytes or original data are mirrored.

The reference locations remain addressable when inactive to allow the
read-only runtime to load the set, but expose explicitly inactive semantic
zeros rather than pretending to reproduce unrelated GBA heap contents.
Preview notices for the two known heap-dependent achievements are
suppressed unless their associated scene is active. The game-thread
evaluation and diagnostic now also include those two minigame callbacks.
This cannot establish trigger equivalence (including transition and
inactive behavior); compare the actual definition and gameplay against
the GBA reference before enabling server credit. The spectator transport
still refuses every award request.


### Contextual offline reference validation

The original English ROM was played in an isolated, silent reference emulator.
Disposable developer fixtures initialized locations and, for special-event
cases, only the relevant news prerequisites; the minigames then ran using real
game input and game logic. The pinned evaluator replayed authenticated rules
against full work RAM and a bridge view built from the actual named scene
fields using the port's projection function:

- Slots: 23,917 ordinary-event frames passed negative checks; during the
  special Game Corner event, 55,335 frames included an actual 300-coin payout.
  Both views yielded exactly the same expected candidate frame (54,949).
- Berry Blender: 6,631 ordinary two-player frames passed negative checks; a
  complete Blend Master event round ran for 6,129 frames and yielded the
  same expected candidate frame (3,060) in both views.
- Both scene comparisons had no denied reads, active-field differences, or
  opposite-scene candidates. These are original gameplay and projected
  reference comparisons, **not** independent native minigame playthroughs.
- Synthetic controls in a Frontier lobby fixture transitioned each of the 14
  silver/gold symbol flags separately, and exercised preexisting flags. All
  14 official rules agreed and no incorrect/repeated candidate appeared.
  Four separate Apprentice graduation record-slot transitions also agreed.
  These controls do not represent actual Frontier wins or apprenticeship.
- Two official Apprentice battle definitions (537238 and 537239) computed
  indirect addresses outside the reference work-RAM ranges with a normal
  nonzero trainer ID, including controlled opponent IDs 400–403. The mapped
  and unrestricted evaluators agreed on denial. The preview notification
  guard explicitly withholds these two candidates until real Apprentice
  gameplay and their reference logic have been validated. The offline
  developer evaluator remains available; no blanket heap or address-wrap
  workaround, and no modification of server-supplied achievement logic.

### Apprentice local-only compatibility checks

The two current official Apprentice battle formulas were traced against the
original game and four pinned rcheevos releases (12.1.0, 12.3.0, 12.4.0,
12.5.0). Forty-eight controlled rule/case pairs per version confirmed the
same calculated address. The address is one Apprentice record behind the
intended owner field even for a zero trainer ID, and subtracts the full
32-bit trainer ID as part of the address calculation. A contrived ID that
happened to make the address correct still yielded candidates for a zero
foreign owner and not for the matching nonzero owner. Simple in-RAM
bounds checking therefore does not establish achievement correctness.

The spectator UI keeps the official notices blocked for these two IDs.
An independent local diagnostic checks the mapped original save pointers,
valid Apprentice ID 400–403, checksum-correct active records, actual
owner ID equality, a stable 20-frame context, and the battle outcome or
multi-partner selection transition in the corresponding Battle Tower room.
Only the required named fields are read, and the monitor skips unrelated
rooms without scanning Apprentice records. Loading or losing valid context
resets transition history; each local notice is emitted at most once per
local game epoch. Actual prior earned bits are supplied only by the separate
read-only earned-history queries, never promoted by the local check. The rows are labeled **Local** and
notices explicitly say no RA credit. The monitor never changes a rule,
returns invented memory, or calls any award API.

Local-only results passed 80/80 isolated controls in the original-game
fixture mapped view (16 own-record positive and 64 foreign, checksum,
location, already-completed negative controls), including synthetic
trainer IDs that demonstrate the unsafe official arithmetic. ROM-free
unit tests exercise all four record slots, invalid/reloaded context and
deduplication, and a mock session verifies the local label, unchanged
account unlock bits and the no-award transport. These are NOT actual
official rule positives or independent native Apprentice gameplay.

No official rule data, ROM, save states, raw RAM, or account information
is included in this repository. Actual account submissions remain disabled.

### Per-rule preview isolation

A mock with an independent valid rule and a transient indirect operand
reproduced two different hazards in the previous global frame guard:
an unmapped in-range operand hid the independent candidate, while an
out-of-range pointer was converted to zero inside the spectator client
without calling the memory callback, producing a false candidate.

After fetching the unchanged authenticated definitions, the preview now
uses stock rcheevos triggers with independent per-rule state and denied-read
tracking. The spectator client is still responsible for authenticated
metadata and the initial account snapshot; once the set has loaded it
idles rather than running a second gameplay evaluator. Only a candidate
from a fully readable rule history is shown. An invalid read taints only
its own rule. On its next wholly readable frame the rule is reparsed
from the in-memory original definition, establishing a new baseline
without retained invalid delta/prior values or hit counts. That recovery
frame is not an unlock. Invalid/missing map frames also discard transition
history. This safely permits unrelated rules to keep evaluating while
a bad pointer is rejected, including addresses the primary client would
skip without informing its read callback.

There is no fallback to unchecked spectator events. Duplicate IDs,
unparseable definitions and allocation/size-cap failures are withheld.
The validator is optional with the preview, bounded to 512 entries and
3 MiB of independent definitions/trigger buffers. A small 2,048-entry
per-frame address/width cache shares only validated bytes or failure
results, never stale bytes across frames. The achievement list preserves
the authenticated read-only earned-history snapshot; independently validated candidates
are labeled Preview met. An unavailable history request leaves unconfirmed
account status unknown, rather than claiming a previously earned rule is locked. Progress, when available, comes from the same
clean isolated evaluator. Local-only Apprentice observations remain
separate, and no actual award API is allowed.

ROM-free tests reproduce both pointer hazards and verify clean recovery,
deduplication, invalid-map gaps, unchanged account flags and no network
award calls. Private mock transport tests loaded the authentic 198
definitions (including the warning) together and ran the actual original
PC withdrawal, Blend Master and Game Corner sequences. Each emitted
only its expected gameplay candidate at the same audited frame as the
standalone rule replay. The emulator-warning rule is excluded from
gameplay notices. Host replay timings are not a 3DS performance claim;
profile the isolated evaluator on Old/New 3DS before enabling broader
deployment or any real server-credit path.

### Verify a matching original reference

On a maintainer machine with the legally provided original English ROM and
matching unpatched ELF:

```sh
python tools/gen_ra_memory_map.py \
    --rom /path/to/clean-emerald.gba --elf /path/to/pokeemerald.elf \
    --out /tmp/emerald-ra-map.h
make -C build/upstream/3ds_port verify-ra-layout CTR_RA_MAP=/tmp/emerald-ra-map.h
```

The generator validates the known clean ROM SHA-1 and compares the ELF's
objcopy binary against the ROM (allowing only trailing cartridge padding).
It writes address/size metadata and the actual original ROM MD5 for RA game
identification, never ROM bytes. It rejects missing/ambiguous symbols,
unexpected sizes, overlap or out-of-RAM locations. No matching ROM or ELF
is supplied with this change. The original non-English variants and
Brazilian Portuguese are intentionally not mapped at this stage.
If a tester already has a metadata-only ARM ELF (symbol table and strings,
no executable or ROM sections), there is an explicit alternative for
**read-only diagnostics**:

```sh
python tools/gen_ra_memory_map.py --reference-symbols-only \
    --rom /path/to/clean-emerald.gba --elf /path/to/symbols-only.elf \
    --out /tmp/emerald-ra-map.h
```

The same clean English ROM hash is mandatory. Each of the 20 reviewed
symbols must have its exact expected size, a non-overlapping original RAM
range, and matching PC-relative address references in independently named
routines in that ROM. All witnesses must pass. The resulting file has
`RA_MAP_IS_REFERENCE_CHECKED=1` and `RA_MAP_IS_VERIFIED=0`; it is admitted
only in explicitly enabled diagnostics, never in normal/release
builds. This is not a byte-identical ELF comparison and does not establish
runtime memory equivalence. The metadata-only ELF itself is not published;
no original ROM bytes or instruction data are written to the header.
The original executable-based verification remains the stronger route.
The coverage auditor's verified-header mode still requires the full
verification; use diagnostic snapshots for the reference-only route.

The make goal performs compile-time layout checks and never links the
generated header into a release. CI uses an explicitly synthetic map only
for this compile-only check. An unverified synthetic map is rejected outside
the syntax test. To run the opt-in device memory diagnostic (no networking):
```sh
make -C build/upstream/3ds_port CTR_RA_DIAGNOSTIC_MAP=/tmp/emerald-ra-map.h
```
During field/battle gameplay it periodically refreshes the live memory map
and checks both ends of every region. It logs only validity and the count of
mapped ranges, including after save pointer relocation. No account or player
bytes are logged. The release target refuses the diagnostic flag; removing
the flag rebuilds normal objects. This is not an achievement coverage test.

## Optional hardware spectator preview

This is deliberately separate from the normal game and the memory-only
diagnostic. The release target refuses the developer map. The developer
must have the matching verified original map above, the pinned rcheevos
archive verified against the CI SHA-256, and a **trusted DER root**
independently verified against a reliable CA source and its SHA-256
fingerprint. Do not extract a random certificate from an untrusted HTTP
connection. This is not automatic trust-on-first-use.

```sh
make -C build/upstream/3ds_port \
  CTR_RA_DIAGNOSTIC_MAP=/tmp/emerald-ra-map.h \
  CTR_RA_PREVIEW_DIR=/path/to/verified-rcheevos-source \
  CTR_RA_TLS_PREFIX=/path/to/verified-ra-tls-prefix \
  CTR_RA_ROOT_DER=/path/to/verified-root-or-ca-bundle.pem \
  CTR_RA_ROOT_SHA256=<verified-64-hex-fingerprint>
```

In the development build, **Options → General → System → RA Preview**
opens a bottom-screen panel. Explicitly choosing Sign In invokes the
system keyboard (masked passwords). Close returns to the game; sign out
stops the client and drains requests. No auto-login or password file exists. Without the optional vault below,
the returned token lives only in the current rcheevos session; logging
out or exiting discards it.
Account actions and notices are not part of the normal release.

### Optional encrypted token vault (development builds)

To avoid re-entering the account password, also pass
`CTR_RA_VAULT_DIR=/path/to/verified-monocypher-source` when building.
Monocypher 4.0.3 is pinned to commit
`ab2b16dd619ad5f6979a4fbe69cfa324a6fcc35f` (archive SHA-256
`60dda1114a817826a0c753275190968e1b4a2d9f7e31e3d6daa09272c4746f5f`).
Use its dual BSD-2-Clause/CC0 licensed reference implementation; retain
the original license in any distributed developer build. The fixture
tests use exactly this version, never a real account.

After signing in, **Options → General → System → RA Preview → SAVE TOKEN** (or press SELECT in the popup)
prompts twice for a strong passphrase of at least 12 characters. It uses
Argon2id (19 MiB, 3 passes, single lane) to derive a key; fresh system
CSPRNG salt and nonce and XChaCha20-Poly1305 authenticated encryption
protect both account name and token. The password is never written.
Key derivation runs on a worker and wipes temporary buffers; if the
device lacks memory or entropy it refuses to save instead of weakening
the cryptography. Old 3DS devices with limited free memory can continue
with session-only login. The file is versioned, authenticated, bounded
and atomically replaced using the existing save helper. A wrong
passphrase, truncated file or altered ciphertext produces no credentials.
Sign In becomes Unlock when a vault exists; the user must supply the
passphrase. The Forget action removes the vault and its recovery
candidates, without altering the user's remote RA account or game save.

Hardware review of random source, KDF resource usage, file recovery and
credential lifecycle is still required; no claim of device keychain or
unattended auto-login is made.

The HTTP worker owns copied, bounded request bytes; only the game thread
receives responses, evaluates memory and updates the UI. It requires
HTTPS with certificate verification, never follows redirects, limits
response size to 4 MiB and refuses non-preview API operations. Interruptions,
partial responses, oversize bodies and certificate failures do not
fall back to insecure connections. Set retrieval retries three times
with backoff when the service is unavailable; credentials are never
automatically retried. A manually requested retry uses the current
authenticated session. Pending work is cancelled and drained on logout;
the game loop is not blocked by pending downloads. Native socket and
TLS compatibility (including negative certificate/hostname tests) must
still be tested on hardware. A stable project User-Agent is included;
registration with RA remains outstanding.

The panel shows achievement titles and measured progress; `[?]` marks a
disabled/unsupported achievement. In the overworld the transient message
is explicitly labelled **Preview**; it does not mean server credit.
A frame with a denied read suppresses candidate notifications. The
runtime logs unique unmapped address/size pairs (not values), and a
maintainer can resolve them against the original ELF:

```sh
python tools/ra_resolve_denied.py /path/to/preview.log /path/to/pokeemerald.elf
```

A clean log alone cannot establish compatibility: dynamic pointer paths,
save data and every actual achievement condition must be checked through
appropriate gameplay scenarios. Test modes, non-English ROMs, imported
saves, enhancements, cheats and randomizers must not silently receive
credit. The final submitting client needs an explicit compatibility
gate for the real server definition revision and game configuration.

## Automated coverage audit before playtesting

The host inspector uses the same pinned **rcheevos** parser as the 3DS
preview. It parses every condition group, including alternative groups,
recall/modified memory operands and indirect reads. It counts real
read widths (for example a 24-bit operand may read four bytes), reports
every direct range and marks indirect targets for runtime review. It
does not reconstruct or replace achievement logic, emulate gameplay,
submit unlocks, write credentials, or claim that an address match means
an achievement actually works.

From the project root with the verified rcheevos source used above:

```sh
# Inventory only: use the public RA-listed original USA/Europe hash.
# This does not require a ROM file; it does require your own RA login.
python tools/ra_coverage_report.py \
  --rcheevos /path/to/verified-rcheevos-source \
  --fetch --game-hash 605b89b67018abcea91e693a4dd25be3 \
  --out /tmp/emerald-ra-coverage
```

The hash is from the [official Emerald supported hashes page](https://retroachievements.org/game/668/hashes).
It is a caller-provided lookup key only; the core implementation never
hardcodes any game ID. The optional fetch uses the original server's
login and set-definition endpoints only, through verified HTTPS with
redirects denied. The password is prompted locally, never shown in
command history or saved; the session token stays in process memory.
It does not start a playing session, send progress or submit anything.
The host tool identifies itself with the project's numeric-version
User-Agent and a host audit extension; the device uses a separate
stable OS-tagged header. Register the project User-Agent before a
public release.

For a stronger audit, substitute `--rom /path/to/clean-emerald.gba`
to verify the original English ROM hash. Add
`--map-header /tmp/emerald-ra-map.h` to compare fixed native mappings
without playing the game. The header is from the verified ROM/matching
ELF generator above. The entire relocatable save allocation is never
counted as mapped: those direct operands are marked for relocation
review until there is a real snapshot.

For runtime snapshots, create `sdmc:/3ds/emerald3ds/debug.txt` in the
developer build and open a save. The memory diagnostic records only
flattened address/length pairs conditionally when the map first becomes
valid or relocates. Use `--map-log /path/to/port.log` to compare all
complete snapshots independently; incomplete, mismatched and overlapping
snapshots are discarded or rejected, never unioned. Do not upload the ROM,
game save, API key or password. A tester with an authorized local
`achievementsets` JSON can use `--set-json /path/to/definitions.json`
instead of fetch for an entirely offline audit. That local JSON's
provenance is not verified automatically.

Outputs: `coverage.json` (summary, per-achievement definition
fingerprint and operand details), `achievements.csv` and
`operands.csv`. Only report metadata and SHA-256 fingerprints, not
raw definitions, game RAM values or account credentials. A direct
mapping match is a **candidate**, not proof of behavior. Record
each positive/negative test against the same definition fingerprint,
compare dynamic targets and their values against the GBA reference,
and explicitly retest save relocation, resets/reloads and unsupported
modification modes. Live award submission remains disabled.

## Offline reference/gameplay checkpoint harness

The new reference harness runs a tester's own supported original ROM in a
locally installed mGBA libretro core. No RetroAchievements client or
credentials are used. Audio and video output are discarded; the harness
only reads the two work-RAM descriptors, never ROM/graphics/audio bytes or
arbitrary emulator memory. The core and ROM are **not included**. The
input script is only controller actions. Use a trusted local mGBA core
(the reference smoke used mGBA 0.10.5).

```sh
cc -std=c11 -shared -fPIC -I3ds_port/include \
  3ds_port/src/3ds_ra_memory.c tools/ra_host_bridge_probe.c \
  -o /tmp/ra-bridge.so
python tools/ra_gba_reference.py --core /path/to/mgba_libretro.so \
  --rom /path/to/clean-emerald.gba --map /tmp/emerald-ra-map.h \
  --script tools/ra_reference_new_game.json \
  --host-bridge-library /tmp/ra-bridge.so \
  --audit-zip /path/to/private-audit.zip \
  --out /tmp/ra-reference-result.json
```

On macOS use the equivalent host dynamic-library build flags and path.
An optional `--code-notes-json` accepts a locally saved response to the
public, unauthenticated RA code-notes request:

```sh
curl --fail --silent --show-error --data 'r=codenotes2&g=668' \
  https://retroachievements.org/dorequest.php -o /tmp/emerald-notes.json
```

The optional host test runs the actual production C memory mapper with
selected live original save, party, battle, storage and Frontier data
copied into temporary host allocations at two different offsets. It tests
every direct operand from the supplied audit, normalizes pointer slots,
checks reviewed indirect note probes, and verifies unmapped adjacent
heap bytes fail without altering the output. No copies are saved or
published. This is a **reference-backed structural smoke test**, not
independent native gameplay or equivalent achievement triggers. Uncovered
notes in the selected fixture are not proof that the full native map lacks
those ranges; note-address probes are not actual achievement conditions.

For an independent native trace, build the existing explicitly enabled
diagnostic target with the checked map. Place a small text file
`sdmc:/3ds/emerald3ds/ra-checkpoint.request` containing a unique label
(e.g. `new-game`) on the device before reaching the desired gameplay
checkpoint. On the next valid diagnostic frame it writes
`ra-checkpoint-new-game.txt` locally on that SD card. It contains only
original guest region metadata and deterministic FNV-1a fingerprints
(case-sensitive comparison hashes, not cryptographic/privacy guarantees),
not the game state bytes. It does not transmit the file or overwrite
an existing checkpoint. Do not use personal saves for this test.
Keep checkpoints private; use a matching state and input script on the
reference emulator:

```sh
python tools/ra_gba_reference.py --core /path/to/mgba_libretro.so \
  --rom /path/to/clean-emerald.gba --map /tmp/emerald-ra-map.h \
  --script tools/ra_reference_new_game.json \
  --native-checkpoint /path/to/ra-checkpoint-new-game.txt \
  --out /tmp/native-comparison.json
```

Comparisons normalize relocatable save/PC blocks to the live original
pointer, verify translated pointer fingerprints separately, reject
incomplete/overlapping/unreviewed regions, and skip inactive minigame
heap projections rather than comparing unrelated heap bytes. A mismatching
fingerprint requires investigation: time, RNG, save encryption, trainer
identity and selected events may differ between sessions. Only equivalent
checkpoints can substantiate correctness. Extend the script to actual
battles, save/reload, Pokédex, minigames and Frontier scenarios and compare
both positive and negative achievement conditions using the same set
definition revision. No server credit is enabled by the harness.

### Full-game Azahar checkpoint launcher

Use only an **existing, locally authorized diagnostic 3DSX and matching
data pack** from that exact build; this launcher does not download,
assemble, extract, modify or publish game assets. The ordinary CI engine
is ROM-free but has no checkpoint diagnostic. A previous release's data
pack may have a different ABI and must not be forced to load. The runner
checks ROMFS engine/abi.bin, the diagnostic code marker, pack header and
index bounds/checksums and clean English ROM identity before any launch.
It does not read the pack's payload. Information-only mode can inspect
the ABI without a pack:

```sh
python tools/ra_native_game_runner.py --engine /local/diagnostic.3dsx --info-only
```

With a matching diagnostic build and existing authorized pack:

```sh
python tools/ra_native_game_runner.py --engine /local/diagnostic.3dsx \
  --pack /local/emerald3ds.pak --core /local/azahar_libretro.so \
  --script /local/native-input-checkpoints.json --outdir /private/native-checkpoints
```

Input steps use the same `frames`, `buttons`, `release`, `repeat`,
and optional `checkpoint` label keys as the original-emulator script.
The runner places the existing pack in disposable virtual SD storage,
plays the scripted steps without audio/video output or RA login, makes
an explicit checkpoint request at each label, and retains only the
checkpoint fingerprint files in the specified private directory. The
native and original input scripts may require different frame counts
to reach equivalent gameplay; match semantic states, not wall time. Use
the original reference comparison command above with each resulting
native checkpoint. Never commit the installed pack or any private
reference material. The normal CI engine was checked in Azahar without
any data pack: it launches but lacks the diagnostic marker. Full-game
comparisons require the matching authorized diagnostic installation.

### Standalone ARM32 hardware/emulator probe

The separate `tools/ra_native_probe.c` homebrew program links the
production memory bridge, but **not the game engine or any game data**.
It checks a bounded local input file and outputs counts only. Compile
using the project's pinned devkitARM/libctru SDK:

```sh
"$DEVKITARM/bin/arm-none-eabi-gcc" -march=armv6k -mtune=mpcore \
  -mfloat-abi=hard -mtp=soft -mword-relocations -ffunction-sections \
  -O2 -std=c11 -Wall -Wextra -Werror -D__3DS__ \
  -I3ds_port/include -I"$DEVKITPRO/libctru/include" \
  tools/ra_native_probe.c 3ds_port/src/3ds_ra_memory.c \
  -specs=3dsx.specs -L"$DEVKITPRO/libctru/lib" -lctru -lm -o /tmp/ra-probe.elf
"$DEVKITPRO/tools/bin/3dsxtool" /tmp/ra-probe.elf /tmp/ra-probe.3dsx
python 3ds_port/tests/ra_native_probe_test.py --fixture /tmp/ra-probe-synthetic.bin
```

For actual private reference data, the offline mGBA command above can
optionally include `--native-probe-fixture /private/ra-probe-input.bin`.
This is a **local-only selected runtime RAM test vector** (not a ROM or
whole-save dump), mode 0600, generated from the supplied original and
checked operand inventory. Do not commit, upload, distribute or include
it in a build. The executable has no embedded test data. Use a fresh
isolated Azahar libretro core session:

```sh
python tools/ra_3ds_probe_runner.py --core /path/to/azahar_libretro.so \
  --probe /tmp/ra-probe.3dsx --fixture /private/ra-probe-input.bin
```

The runner keeps the file in a temporary virtual SD and discards
audio/video; on actual hardware put the private fixture at
`sdmc:/ra-probe-input.bin`, launch the standalone program and inspect
`sdmc:/ra-probe-result.txt`. No account, original game asset, or
achievement service is accessed. Positive and corrupted-input control
tests ran in Azahar ARM32 as well as the desktop host. This verifies the
production bridge's 32-bit read/pointer and fingerprint behavior, not
independent full-game logic; the full-game checkpoint test remains
required.

## Validation and next steps

- [x] Host address mapping, relative pointer encoding, adjacent ranges,
      unknown bytes, overflow, and fail-closed regression tests.
- [x] Generator metadata, malformed symbol input and ROM-image comparisons.
- [x] Real rcheevos mock-login/token and set-fetch tests: synthetic direct
      and pointer-based achievement conditions trigger, unsupported direct
      addresses are disabled, invalid mapping pauses evaluation, and no
      real submissions or sessions occur.
- [x] 32-bit freestanding layout compile against real upstream declarations (local host).
- [x] Initial mapped adapter passed both native ARM build configurations
      (phase-one CI run 53091356345).
- [x] 35 additional Frontier candidate fields; size/offset checks passed
      against real 32-bit upstream declarations.
- [x] Asynchronous queue and session lifecycle host tests with real
      rcheevos: copied credentials, bounded queue, callback thread,
      cancellation, interrupted fetch, reconnect, list, preview notice,
      denied-read reporting and logout. ASan/UBSan passed.
- [x] Developer-only UI and verified-root HTTP transport implementation
      (native compile-only CI passed in run 53094677838; not hardware validated).
- [ ] Native TLS/hostname validation, timeout/partial response behavior,
      HOME/sleep/reconnect and performance on Old/New 3DS.
- [x] Automated static coverage scanner, per-achievement CSV/JSON report,
      fixed original symbols and independent runtime snapshot checks.
      Tested synthetic direct, indirect, missing, 24-bit, alternate and
      malformed operands. A preliminary read-only real-set audit matched
      direct operands to candidate symbol metadata; the binary reference
      and runtime values remain unverified.
- [x] Play-time counter accessor covers reset, running, stopped and maxed-out
      states in host tests using the patched source. Six scalar state
      candidates added; arbitrary heap offsets are deliberately not mapped.
- [x] Four reviewed minigame reads now have named semantic projections.
      Host regression covers both scenes, inactive transition, byte order,
      inaccessible adjacent bytes and mutually exclusive scene guards.
- [x] Explicit metadata-only reference verifier; test fixture covers
      incomplete/malformed ELF metadata, changed/missing references and
      separation of diagnostic-only headers from byte-verified headers.
- [x] Implement offline original-reference and native checkpoint comparison.
      ROM-free CI tests cover digest, malformed/incomplete regions, pointer
      relocation, missing ranges and local checkpoint file handling.
- [ ] Generate a matching original symbol map from a verified original
      ROM/ELF; inspect actual server set, trace and compare every operand at
      identical original GBA/native game transitions. Obtain RA registration
      before releasing the integration.
- [x] Implement optional passphrase-encrypted token vault with pinned
      Monocypher; host roundtrip, unique salt/nonce, wrong passphrase,
      truncation, tamper, version and unavailable entropy tests pass.
- [ ] Verify vault on actual Old/New 3DS, including KDF performance,
      system entropy and failed-write recovery.
- [ ] Enable actual casual credit only after coverage and gameplay
      compatibility are approved. Then test in-session rcheevos award
      retries, account-bound authenticated pending award persistence across
      restart, server-confirmed deduplication and recovery. Until then the
      API boundary rejects all awards and no offline candidate becomes an
      earned/queued server unlock.
- [ ] Real account and real hardware/emulator equivalence playtest.

These limits are intentional: a plausible memory layout is not a verified
achievement implementation. The user and the maintainers must not risk
incorrect credit or account penalties. No actual account, clean reference
ROM/ELF, server set, or hardware has been used in automated CI testing.


## Independent offline rule replay (developer build only)

The opt-in `CTR_RA_OFFLINE_DIR` build accepts the pinned rcheevos source
directory together with `CTR_RA_DIAGNOSTIC_MAP`. Unlike the preview client,
it links only the local rcheevos evaluator and deliberately rejects combining
the two modes. Release targets still prohibit diagnostic maps.

For a developer-supplied authorized rule export, create a private local file
`sdmc:/3ds/emerald3ds/ra-offline-rules.txt` with the ASCII header
`RA_RULES 1` followed by one decimal achievement ID, a tab, and its exact
server-supplied definition per line. Do not include account credentials,
tokens or user progress. Use the original game's authentic rule set; no
official definitions are included here. The device reads this file once,
evaluates the definitions on each permitted gameplay frame using
`CtrRaMemory_Read`, and writes a bounded, local-only
`ra-offline-result.txt` report. No HTTP, session, leaderboard or award code is
used by this mode. Remove the input and report after testing.

The report has a versioned header and complete footer, frame count, rule
count, and per-rule ID, first candidate frame (zero if none), denied-frame
count, denied-read count, first denied address and width. A candidate with
any denied reads is **not** a verified achievement. A rule that never
triggers during an unrelated scene is **not** a positive validation.
Compare corresponding real gameplay events in the original and native
implementations; frame numbers need not coincide across independent runs.

The optional `ra-fields-<label>.txt` checkpoint supplement records fingerprints
of individual decoded creature fields from the memory bridge. It is intended
to distinguish naturally randomized HP, IVs and identity from incorrect
species, moves or other state. Use `tools/ra_creature_fields.py` with an
authorized original ROM, disposable save, checked map and reference emulator.
Do not publish private checkpoint material; fingerprints are diagnostics,
not a privacy guarantee.

## Hardware performance validation (developer only)

Before enabling credits, quantify preview overhead on Old and New 3DS.
The memory map is now sorted by guest address; insertion checks only its
neighbors and a read validates every covered span before copying. A
single-span read has a bounded fast path. No additional guest memory is
exposed and no frame is skipped.

For an account-free, ROM-free comparison of the original and sorted lookup:

```sh
python tools/build_ra_hardware_benchmark.py \
  --rcheevos /path/to/pinned/rcheevos \
  --baseline-ref 27d4750b67fbf248466ab93f465659949642c67e \
  --out /tmp/RA_Hardware_Benchmark.3dsx
```

Use the installed devkitPro SDK (or pass `--devkitpro`). This standalone
homebrew contains only synthetic rule and memory exercises. It creates
195 synthetic rules over 99 artificial regions and runs four 600-frame
measurements, alternating the two implementations. It has no game
assets, credentials, ROM, authentic definitions or HTTP transport.
Launch it through the Homebrew Launcher, allow the four phases to finish,
and copy `ra-hardware-benchmark.txt` from the SD-card root. The report
records model, map/evaluator average time, total p95/peak and counts over
4/8/16 ms. No threshold is claimed as a hardware pass merely because the
emulator runs it. PASS means the synthetic workload evaluated safely with
no candidate or invalid read; performance conclusions require real hardware.

For a private development build with the actual preview, additionally
set `CTR_RA_PROFILE=1` with the existing preview build arguments. This
explicitly opt-in compile flag records 600-frame aggregate timing windows
in the port log after the read-only preview is viewing; it reports valid
and unavailable map frames, average map and session cost, total peak and
counts above 2/4/8/16 ms. Normal builds have no profile timing overhead.
The session timing includes its asynchronous polling and local semantic
checks, not graphics or the whole game frame. It never logs account
tokens, memory contents, or server responses. The preview remains
spectator-only, with all award traffic blocked. Record comparable runs
on an actual Old and New 3DS; do not infer physical timing from Azahar.


## Network and suspend/recovery regression coverage

The host regression suite drives the real pinned rcheevos client through the
production session and asynchronous queue, using only in-process synthetic
responses. Failed login is never retried with a retained password. Failed
definition downloads use the bounded 2/4/8-second backoff; after exhaustion
the user can explicitly retry without resending a password. A clock rollback
rebases the outstanding delay rather than blocking reconnect indefinitely.
Cancellation drains workers before the client is freed.

A missing game frame or a gap exceeding one second conservatively invalidates
unverified trigger history and local Apprentice transition history. On resume,
a readable baseline must be established before a new notice can appear.
Previously verified preview notices remain recorded as preview-only, not
account credit. A fetched set is not activated while gameplay memory is
unavailable: even rcheevos idle processing can activate a pending game and
validate addresses, so activation waits for a readable game frame.

The additional HTTP test compiles the actual device transport against a
deterministic fake libctru HTTP service. It covers TLS trust-setup failure
before sending a request, interrupted or truncated bodies, inconsistent size
counters, allocation failure, stalled transfers, a deadline expiring during
the final receive, cancellation during the final receive, the response-size
limit, redirects, and recovery on the next request. A monotonic tick deadline
prevents a wall-clock adjustment extending a download; erroneous buffers are
wiped before disposal. The three read-only boundaries now validate the full
canonical form shape from pinned rcheevos, not only an action prefix, and reject
duplicate or encoded parameter names and unexpected fields. The tests exercise
the pinned encoder with every non-NUL single-byte password and token value
and both hash- and ID-based set queries. No test sends real requests or awards.

This is host-side fault injection, not evidence that the actual 3DS HTTP
service, sleep lifecycle, TLS handshake or certificate hostname validation
works on a physical device. New 3DS testing is available from the contributor;
Old 3DS performance and real network behavior remain separate release gates
for maintainers or another hardware tester. Actual awards remain disabled.

## Encrypted vault storage recovery

The optional token vault uses the same v1 authenticated format and KDF.
A successful save now requires byte-for-byte readback of the primary
encrypted file. A complete temporary/backup candidate can be read only
when each newer candidate is genuinely absent; a corrupt, truncated or
unreadable newer file never silently selects an older account's token.
The primary is never replaced if a vault appeared during background
encryption. Explicit actions refresh the storage state after SD changes.

The account popup offers both **UNLOCK** and **SIGN IN** when a vault exists.
Sign in is explicitly session-only and does not delete, change or overwrite
the vault; this remains an escape hatch when a passphrase is wrong, an
SD read fails, or the device cannot allocate the KDF workspace. The stored
token is never automatically used without the user's passphrase.

Forget removes older recovery candidates first, and leaves the primary
intact if any recovery removal fails. It reports success only when all
three known files are absent. It does not touch game saves or revoke the
account's remote token; deleting a file on FAT is not guaranteed secure
physical erasure. Any copies elsewhere must be managed separately.

Host tests exercise actual file operations in a disposable temporary
directory, all 386 shorter file lengths plus extra trailing data, wrong
passphrases and tampering of salt, nonce, MAC and ciphertext, interrupted
rename states (primary/temp/backup), failed removal, exact primary readback,
and preservation of unrelated save files. The real SD service, crypto
workspace limits and bottom-screen controls still require physical testing.

## Combined offline hardware validation (v2)

Supply the same pinned Monocypher source to the standalone benchmark
builder to add device RNG, encrypted test-vault and SD-storage smoke
checks to the four memory/evaluator phases:

```sh
python tools/build_ra_hardware_benchmark.py \
  --rcheevos /path/to/pinned/rcheevos \
  --monocypher /path/to/pinned/Monocypher \
  --baseline-ref 27d4750b67fbf248466ab93f465659949642c67e \
  --out /tmp/RA_Hardware_Validation.3dsx
```

The application uses only invented credentials and the 3DS system PS
random service. It invokes the production crypto in a 32 KiB background
worker, checks distinct random salt/nonce, seal/open, wrong-passphrase
and authentication failure, then exercises the actual production save
replacement helper using a **new** uniquely named temporary SD directory
outside the game directory. It verifies both initial and replaced bytes,
reads back the saved ciphertext, forgets the synthetic vault and removes
the directory. If crypto fails, the isolated SD tests still run with
clearly labeled non-credential test bytes; the overall result remains
FAIL. This is not a weaker KDF fallback for the actual preview.

The report `ra-hardware-validation.txt` in the SD root includes console
model, both performance variants and safety counts, crypto time, main
thread polling and storage checks. There is no ROM, real achievement
logic, real account, game save, real vault, or network code in this
application. The standalone save helper is compiled with a diagnostic
path stub so it cannot be pointed at the user's game folder. Real device
measurements are still needed; emulator timing is not a hardware result.

The v2 executable completed 10,840 emulated frames in Azahar 2127.1.1
(emulated New 3DS): all four 600-frame workload phases had 195/195
active rows, two mock requests, zero unexpected candidates and zero
denied reads. The emulated mean remained about 70.761 vs 28.977 ms.
The worker, RNG smoke, seal/open, wrong-passphrase rejection, tamper
rejection, actual isolated SD save/replace/readback, Forget and folder
cleanup all passed; no diagnostic directory remained. Emulated
seal/open were about 3.44 s each. These are smoke-test results for the
emulator, not real hardware timing or cryptographic certification.

## Game-context discontinuities

The port's actual soft-reset hook and reachable new-game hook explicitly
reset local preview progress before game RAM is restored/reinitialized.
Authenticated account/session metadata and fetched definitions remain;
no re-login, award, ping or session-start request is made by a game reset.
The first wholly readable frame after reset establishes a fresh rule
baseline; conditions already true in the loaded save are not new events.

As an additional guard, the game thread copies the already-reviewed
four-byte trainer identity and three validated guest save/storage pointers
into a transient session context. It never logs, stores, transmits or adds
a readable span for those values. A different trainer identity discards
local verified candidates and Apprentice observations. A normal relocation
of the same trainer's save blocks instead clears only incomplete trigger
history (as with unavailable frames or applet/sleep gaps); it does not erase
already-confirmed local preview candidates. Invalid contexts are ignored.

Account-free regressions cover explicit reset with an already-true
condition, same-address different trainer, pointer relocation with a
simultaneous condition change, ordinary unavailable frames, subsequent
valid transitions, and local Apprentice observation reset. Existing
authenticated session credentials and request counts remain unchanged.
These are deterministic mock game-state transitions, not proof of a
full independently executed native save/load sequence on physical hardware.

## Prior earned achievements without a playing session

The pinned rcheevos spectator path intentionally skips the standard
`startsession` request. Its set metadata alone therefore cannot establish
which achievements the account has previously earned. The device session
now uses the pinned official `rc_api_init_fetch_user_unlocks_request`
read-only operation, once each for softcore and hardcore, after the user
explicitly signs in and the verified game set loads. Both requests carry
the authenticated session token and the game ID returned by the definition
fetch. They do not create a playing session, award points or submit
gameplay data.

The canonical transport allowlist is extended only for the exact
`r=unlocks&u=...&t=...&g=<positive uint32>&h=0|1` shape. Unexpected or
duplicate fields, invalid modes and out-of-range IDs are rejected.
The game thread pauses local evaluation until the two bounded requests
finish. It consumes only valid successful response lists, limits each
list to 512 IDs, ignores IDs outside the matched core definitions, and
marks fetched prior credit separately from locally met conditions.
The first playable frame starts with a fresh baseline. If either history
request fails or is malformed, confirmed earned IDs remain confirmed and
unconfirmed account state is shown as unknown. Local read-only preview
can still proceed, without claiming account credit. No password is
reused and no defined achievement is awarded.

Existing account credit remains after a soft reset or a different local
trainer identity; only local preview history is reset. Host tests use
the pinned encoder and parser with synthetic responses, verify distinct
softcore/hardcore earned rows, duplicate/foreign IDs, offline and malformed
responses, cancellation while fetching, no premature notifications,
continued local-only preview with unknown account state, and no award,
ping, leaderboard or playing-session traffic. The standalone code-only
memory benchmark still uses its original two fixture requests, as it
does not run the device account-history session. A device preview now
has two additional read-only requests on successful sign-in/set load.
Actual server responses, real TLS and physical device UX remain
unverified until explicitly authorized hardware testing; no live account
was accessed by these regressions.

A standalone, ROM-free ARM11 session probe
(`tools/ra_native_session_probe.c`) was linked with production
CtrRaMemory/CtrRaPreview/CtrRaAsync/CtrRaSession and pinned rcheevos.
It ran in Azahar 2127.1.1 using actual native worker threads and
in-process mock HTTP responses. In 70 emulated frames the probe passed
initial interrupted-definition retry, prior-earned display, genuine
synthetic candidate, explicit reset, different trainer, relocation,
close and cancellation. Exactly one login, two definition fetches
(one failed), two history fetches and zero unexpected requests occurred
in the first session; cancellation in the second issued one login, one
definition fetch, one history fetch and zero unexpected requests (the
queued second history fetch was canceled). No ROM/assets, true account,
network communication or actual award submissions were used.
Native syntax checking for this developer-only probe is part of
`verify-ra-preview`. This is actual native session code in an emulator,
not independent in-game save loading or real-device TLS validation.

## Gameplay-option compatibility review (developer preview)

RetroAchievements' [native port guidance](https://docs.retroachievements.org/general/recomps-and-decomps)
permits existing sets in casual mode only, and its
[player FAQ](https://docs.retroachievements.org/general/faq) distinguishes
casual play from the restrictions of hardcore. The separate
[achievement hunting rules](https://docs.retroachievements.org/guidelines/users/global-leaderboard-and-achievement-hunting-rules)
also caution against bypassing the event an achievement describes.
The following classification is a conservative **Emerald3DS review
aid**, not an assertion that RetroAchievements prohibits every optional
casual assist. It does not force settings off, alter gameplay, disallow
local preview, or enable any award request.

The developer-only compatibility observer explicitly reviews all 91
current options in the base extras table and Nuzlocke, randomizer and
field QoL includes:

| Classification | Count | Examples |
| --- | ---: | --- |
| Neutral controls/presentation | 37 | 3D depth/filter, speed, navigation, inert seed controls |
| Assists requiring review | 25 | encounter list, IV/EV display, bag sorting, move effect, clock sync |
| Altered gameplay rules | 16 | EXP on capture/share, trade evolution, split, status immunity, remote PC, infinite TMs |
| Cheat settings and one-shot actions | 10 | capture/victory, shiny/encounter rate, money, Dex completion, give items |
| Randomizer toggles | 3 | wild, starter, trainer randomization |

The default boot seed is a port timing difference, not proof of
original-equivalent challenges. Fast-forward is a separate timing
feature and is not treated as a gameplay cheat. A subordinate
wild-chase option is covered by the visible-wild rule. Neutral
navigation/seed changes alone do not mark randomization active.
The hidden autonomous Fly diagnostic is separately flagged.

A dirty flag causes a scan after actual settings changes and initial
load only, not a full settings scan per frame. The observer runs
in the developer preview build before sign-in, observes selected
nonbaseline options and attempted one-shot actions, and latches
these observations for the process lifetime. Switching an option off,
closing the popup, signing out or soft resetting cannot erase that
observation. A selected setting or attempted action is not proof that
it affected any particular achievement. Unknown compiled options are
explicitly flagged and the CI registry coverage test fails when an
unreviewed menu option appears.

The popup reports a short compatibility label, and transient local
candidate banners distinguish modified/assist-observed previews.
Fetched earned history remains unchanged; no observed gameplay
history is transmitted or written to a save or sidecar. Regular
non-preview builds have no observer or additional scan overhead.
A new process cannot attest to a save's previous history: even with
all reviewed settings neutral the label remains **SAVE HISTORY
UNKNOWN**, not a certified vanilla save. Future award eligibility
requires a separate decision about save provenance and set-specific
compatibility, maintainer/RA guidance as needed, and real end-to-end
testing. The current transport still cannot make an actual award.

Host tests verify all 91 menu keys classified, active and latched
flags, unknown options, an attempted one-shot cheat, disable-after-use,
hidden diagnostic configuration and 10,000 unchanged refreshes with no
additional settings reads. Strict C and sanitizer tests plus native
ARM11 syntax checks passed; popup layout still needs physical review.

## Automated native ARM11 execution in CI

The independent `ARM11 preview smoke (ROM-free)` job runs alongside
the host and engine jobs and is required by the existing
`build-3ds` aggregate whenever code, build, license or workflow changes
require native verification. It shares the engine job's conservative
documentation-only skip; the report parser still runs in host CI. It
uses the exact locked devkitARM Docker
base (not a full game/release build), with a read-only checkout and
network-disabled compiler container. The job downloads only the
SHA-256-pinned rcheevos and Monocypher source archives and the official
Azahar 2127.1.1 x86-64 libretro binary (release digest
`f04dd1dacaeed833bff0c97b29a2bc92a31b66b740e04cf0c55c432cd5fdc020`).
No protected game assets, ROM, real account, saved game or official
achievement definitions are needed.

It builds two small native 3DSX probes using production code:
- Async session, mock login, interrupted definition fetch and bounded
  recovery, read-only earned history, local gameplay candidate, reset,
  trainer change, pointer relocation, cancellation and close.
- Real emulated device worker, PS RNG smoke, Argon2id seal/open, wrong
  passphrase and tamper rejection, actual save replacement helper in a
  fresh isolated virtual SD scratch directory, exact readback, Forget,
  and scratch-folder removal.

Each executable runs in a separate bounded headless emulator process,
with a fresh isolated virtual SD and discarded media output. Only a
complete atomic PASS report with exact expected synthetic request
counts and every required check is accepted. The vault runner also
checks that no diagnostic folder remained. Fourteen negative parser
controls cover missing, contradictory, duplicate, malformed or failing
reports. The native session uses synthetic HTTP callbacks and neither
probe links the real account HTTP transport.

To run the identical source-only checks locally with the locked toolchain
and supplied pinned dependencies:

```sh
bash tools/ci_ra_native_smoke.sh /path/to/rcheevos /path/to/monocypher /path/to/verified-ra-tls-prefix /tmp/ra-native-smoke
python tools/ra_native_smoke_runner.py --core /path/to/azahar_libretro.so \
  --probe /tmp/ra-native-smoke/session.3dsx --kind session
python tools/ra_native_smoke_runner.py --core /path/to/azahar_libretro.so \
  --probe /tmp/ra-native-smoke/vault.3dsx --kind vault
```

The local locked SDK build took about 13 seconds, with the exact pinned
core running the session probe in 70 emulator frames and the vault
probe in 1,070 frames (under eight seconds combined on the development
host). Hosted download/setup and timing may differ; the job is
parallel, not on the engine jobs' dependency path. These checks
continuously catch native runtime regressions that a compile-only
test misses, but do not certify real console timing, device TLS,
physical SD reliability or actual game completion.

## Physical New 3DS results and next performance iteration

A contributor's physical New 3DS passed the first two code-only benchmark
versions. V2 evaluated all 195 synthetic rules for four 600-frame phases:
old evaluator average 120.847 ms and then-current optimized evaluator
58.672 ms (51.45% lower elapsed time); no denied reads or unexpected
events. V2 also passed the background worker, system RNG, Argon2id seal
and authenticated open (4.44 and 4.41 seconds), wrong-passphrase and
tamper rejection, exact encrypted SD save/replace/readback, Forget and
isolated-folder cleanup. It did not start a real game or connect to RA.

The original set's 197 gameplay definitions contain 18,205 conditions
and 1,078 groups when counted by pinned rcheevos, so the generic
17,149-condition stress fixture is of comparable order, not a model of
the exact game's per-frame cost. The v1/v2 standalone app did not request
the New 3DS speedup that production enables. Timing reports cannot be
translated directly into real gameplay FPS.

The new frame-local page index stores one reviewed span per 256-byte
guest page with a bounded offset interval. Where regions share a page,
a read crosses approved regions, or the requested bytes fall outside
the interval, the original checked reader remains authoritative. The
index is rebuilt on each game-thread evaluation; no raw game memory is
copied into a permanent snapshot, no rule is skipped, no addresses are
added, no failure is converted into a successful zero read and no
trigger semantics are changed. An exhaustive ROM-free test compares
3,538,968 1–4 byte reads across complete, fragmented and relocated maps
against the original reader, including invalid ranges and 535,908 direct
hits. The real rcheevos fixture tests exercise a cross-page gap,
relocation, an unaligned word and recovery without false candidates.

V3 compares the previous optimized evaluator against the page-index
implementation on identical synthetic workloads, requesting normal CPU
mode and then the New 3DS speedup if available. The speedup API is a
request, not a clock-frequency measurement. It performs the same vault
and SD validation. The optional, explicitly selected TLS diagnostic
sends only an unauthenticated HEAD to the public RetroAchievements
homepage; no login, game data, accounts, redirects or award operation.
It uses candidate independently installed public CA certificates
verified by SHA-256 and the same certificate-verification flags as
production. The TLS result is separate from the offline report, and
only demonstrates that a public HTTPS response was received; real
authenticated transport and negative hostname tests are still separate
release gates. Skip it if the device is offline.

To build the diagnostic with the locked SDK, pinned vendor checkouts
and a verified local CA bundle:

```sh
python tools/gen_ra_hardware_tls_roots.py /etc/ssl/certs /tmp/ra_tls_roots.h
python tools/build_ra_hardware_benchmark.py --v3 \
  --baseline-ref fa5fd4b7362d9d67f07d6c0a6c789315545d7fb5 \
  --rcheevos /path/to/rcheevos --monocypher /path/to/monocypher \
  --tls-roots /tmp/ra_tls_roots.h --out /tmp/RA_Hardware_Validation.3dsx
```

In the pinned Azahar native emulator, the same 300-frame stress phases
took 28.976 ms before and 13.402 ms after (53.75% lower emulated time),
with 195/195 active rules, all counters clean and no samples over 16 ms
in either optimized phase. Azahar did not show a timing difference
between its requested CPU modes; physical v3 timing remains unknown.
The v3 offline worker/vault/SD checks passed and the optional TLS
prompt timed out safely without opening a network connection. Real
gameplay budget (ideally under 4 ms/frame), Old 3DS testing and
service registration are still outstanding. Actual achievement
submissions remain disabled.


## Modern HTTPS transport (developer preview)

Physical New 3DS v3 confirmed the speedup-mode synthetic workload at
6.960 ms per frame (previous 15.226 ms; p95 7.035 ms, peak 7.066 ms;
zero samples over 8 ms). Vault worker and encrypted SD roundtrip passed;
seal/open were 1.419/1.433 s. The optional public HEAD failed certificate
verification with five candidate roots on the built-in HTTP service
(result 0xD8A0A03C). This does not establish which CA or handshake
limitation caused the failure. It does establish that we cannot safely
send an account secret through that legacy connection.

The first modern developer-only build linked devkitPro's libcurl/Mbed TLS portlibs
instead of HTTPC. Standard game builds do not link these libraries or
initialize a socket. The currently locked SDK contains curl 8.4.0 and
Mbed TLS 2.28.8; these provide TLS 1.2, but are not current upstream
security releases. Updating/auditing the portlibs against maintained
security versions is a release prerequisite, separate from this draft
transport proof. No certificate bypass, legacy TLS fallback or hosted
relay is used.

The existing root SHA-256 build gate accepts DER or a verified PEM CA
bundle (maximum 256 KiB). Keep the bundle from an independent trusted
CA distribution, not a live unverified handshake or mutable SD file.
The backend converts DER to memory-only PEM, clears default CA file/path,
requires certificate-chain and hostname verification, TLS 1.2 or newer,
HTTPS-only, no redirects/proxies/netrc, fixed project User-Agent and
the same independently allowlisted login/definition/history forms.
It bounds responses to 4 MiB, rejects incomplete responses, applies
connection/transfer/stall deadlines and discards cancelled responses
even after cleanup. On native builds a single existing worker owns
socket services and suppresses game-cache eviction during network
library allocations. DNS cancellation on a blocking native resolver
remains to be verified physically; shutdown still has a bounded wait.

The locked Mbed TLS port's hardware entropy function ignored its RNG
service result. That initial preview build weakened just that symbol in a local
copy of the locked archive and links a strong PS-based entropy routine
that reports failure and wipes failed output. The new native smoke
links the actual archive and checks both successful entropy and injected
RNG failure through Mbed TLS itself, as well as the no-award boundary.
No real socket is opened in that native CI probe.

The host integration test uses actual libcurl and generated local TLS
certificates, not a mocked certificate checker. It covers all 100 3xx
codes (never follows them), trusted PEM/DER, wrong CA, wrong hostname,
expired cert, HTTP error status, interrupted and truncated responses,
cancellation, empty/chunked/exact-limit/oversize bodies, and recovery.
116 cases passed both optimized and ASan/UBSan locally. Native ARM11
TLS smoke passed in Azahar, as did the pre-existing session/vault
probes. The host TLS tests use a host backend, not proof of physical
Mbed TLS connectivity.

A separate ROM-free public HEAD diagnostic can be built with the same
transport and known trusted CA input:

```sh
DEVKITPRO=/opt/devkitpro bash tools/build_ra_modern_tls_diagnostic.sh   /path/to/pinned/rcheevos /path/to/verified-ca-bundle.pem   <verified-ca-bundle-sha256> /path/to/verified-ra-tls-prefix /tmp/RA_Modern_TLS.3dsx
```

Press A only to initiate the unauthenticated public website HEAD, or B
to skip. The native emulator verified the skip path. No password,
token, account history, game data or award is sent. That initial public-only physical modern
TLS test passed (HTTP 200); the pinned upgrade below needs separate confirmation, along with actual gameplay/Old 3DS and
owner registration. Actual award submissions are still prohibited by
the preview transport.

### Pinned preview TLS upgrade

The previous locked SDK curl 8.4.0/Mbed TLS 2.28.8 public-only diagnostic
passed on a physical New 3DS (HTTP 200, no credentials). That result does
not certify the newer stack or authenticated requests. The opt-in build now
requires a separately built curl 8.24.0 and Mbed TLS 4.3.0 (including its
release-bundled TF-PSA-Crypto) prefix. No default SDK TLS fallback remains.
The ordinary game build is unchanged. Download the exact official release
archives and build them offline with the locked devkitARM compiler:

```sh
DEVKITPRO=/opt/devkitpro bash tools/build_ra_tls_portlibs.sh \
  /path/to/curl-8.24.0.tar.xz /path/to/mbedtls-4.3.0.tar.bz2 \
  /path/to/new-verified-ra-tls-prefix
```

The builder validates both pinned SHA-256 values before extracting and
removes proxy, netrc, cookies and unused protocols from curl; the TLS
certificate date checks remain enabled. TF-PSA-Crypto uses a checked PS
service entropy callback and monotonic system ticks, without filesystem
key persistence. The SDK lacks TCP keepalive; curl disables that option
only when the symbol is absent. A native loopback test also exposed
unsupported Unix close-on-exec socket flags; that operation is omitted
only on 3DS, where sockets cannot be inherited across exec. Actual
socket connection checking and TLS verification remain intact. A ROM-free ARM11 negative control exposed
a curl initialization latch after a transient backend RNG failure; the
pinned build applies a narrowly scoped retry correction and requires the
next init and real PSA generation to succeed. No certificate, hostname,
randomness or account-policy checks are relaxed. The native CI job verifies
the exact library versions, entropy failure/recovery, stripped proxy and
netrc options, and award rejection. It also builds the exact released
TLS stack for the host (using host OS entropy) and runs the 116 private
HTTPS certificate, hostname, expiry, response and cancellation cases.
A second actual ARM11 probe uses disposable, local-only certificate
fixtures and verifies trusted HTTPS, invalid hostname, expiration,
unknown CA and subsequent recovery, requiring exactly two HTTP hits
and no requests reaching invalid-certificate servers. Authentication, physical HTTPS with
this new build, full in-game profiling, Old 3DS and independent achievement
coverage remain separate release gates.


## Consolidated physical preview acceptance session

Do not ask a tester to remove and reinstall the microSD card for individual
diagnostics. Run the ROM-free native CI checks first, then prepare one
private developer preview with the matching English reference map, pinned
TLS dependencies, verified CA, rcheevos, vault and `CTR_RA_PROFILE=1`.
A full game package requires the tester's own legally supplied ROM and
matching, privately verified build inputs; CI's synthetic map is **not**
suitable for an actual gameplay build. Never publish the ROM, generated
assets, private saves, authentic achievement definitions or raw memory.
The developer preview now exclusively uses `sdmc:/3ds/emerald3ds-ra-preview/`.
The ordinary installation, including legacy saves, is not opened or migrated.
Do not overwrite an existing preview folder either; keep the original card data intact. The native device integration probe uses an isolated synthetic
scratch directory and mocked keyboard/HTTP/game state; it does not prove
physical keyboard behavior, visual rendering, or actual game equivalence.

| Check | Expected result |
| --- | --- |
| Launch, open Options → General → System → RA Preview | Non-preview game behavior unchanged; sign-in is explicit, and password entry is masked. No automatic account traffic. |
| Sign in privately while connected to Wi-Fi | Current verified TLS stack and real read-only login load the original game's achievement list; previously earned entries are identified as Earned, no new points or achievements submitted. |
| Scroll list and close/reopen panel | Readable titles/status and navigation; no stuck touch or input after the keyboard. |
| Play a short disposable game session, pause/resume, save/reload | Preview stays local; no false notice after a reset or resume. Observe field, battle and menu responsiveness, including 3D on/off where applicable. |
| Save token, sign out, test wrong vault passphrase | Encrypted storage succeeds, sign-out drains requests, incorrect passphrase does not log in or overwrite the vault. Use a unique test passphrase, never share it. |
| Correct vault unlock, then offline/online recovery | Explicit sign-in restores the account history, successful return to gameplay; network loss must not freeze or generate earned status. Restore Wi-Fi and use the available retry/sign-in action. |
| Forget test token and exit | Only the preview vault is removed; no game save removed or modified by the Forget action. |
| Compare performance before/after read-only preview | Capture aggregate `RA profile:` lines for the test build; no raw memory values, credentials, account details, save files or rule definitions in the report. |

Record pass/fail or not tested for each row and the 3DS model, build commit
and observed symptoms. Share only aggregate profile lines and a short
checklist (no raw `port.log`, vault files, credentials or screenshots of
private account fields). No achievement submission or leaderboard testing
is part of this session. On a passing New 3DS session, request separate
Old 3DS validation from maintainers with that hardware; any hardware-specific
failure may still require a narrowly targeted follow-up. Do not claim
complete achievement equivalence or authorize real award submission from
this checklist.


### Build the private, isolated preview

The opt-in target `ra-preview-package` links the developer engine with a
separate Homebrew Launcher title and stages **only engine files**. It refuses
normal builds, missing vault support, embedded game data, and automatic or
loose-data backends; the ordinary `release` target still rejects preview
maps. The native preview routes saves, data pack, settings, logs, vault and
test files to `/3ds/emerald3ds-ra-preview/`; it never imports a legacy save.

The local helper `tools/build_ra_private_preview.py` automates preparation
from an **already prepared, authorized private source/data tree** and the
tester's own locally generated matching English pack. It intentionally
does not fetch upstream game material or distribute assets. It checks the
pinned upstream commit, patch marker, original ROM fingerprint, CA fingerprint,
developer map and engine-only staging manifest. It checks the existing pack's
schema, English ROM fingerprint, exact engine ABI and every payload CRC,
then stages a new local folder without replacing anything on the card.
The optional reference-symbols-only mode is explicitly diagnostic, and
the pack is never published or uploaded.

```sh
python tools/build_ra_private_preview.py \
  --tree /local/prepared/upstream \
  --rom /local/owned/emerald.gba --reference-elf /local/reference.elf \
  --reference-symbols-only \
  --rcheevos /local/pinned/rcheevos --monocypher /local/pinned/monocypher \
  --tls-prefix /local/pinned/ra-tls --ca /local/verified-ca.pem \
  --ca-sha256 <independently-verified-sha256> \
  --pack /local/personal/emerald3ds.pak --out /local/new-private-test-folder
```

If the local pack ABI does not match, generate a matching personal pack
through the authorized local builder/workspace before copying anything to
the SD card. Keep the resulting pack and any data-containing test build
private. Only a successfully validated preview folder should be used for
the consolidated physical session.
