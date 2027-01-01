# RetroAchievements feasibility and staged integration (#215)

**Experimental groundwork; not available to players yet.** The immediate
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

The host preview uses the official MIT-licensed
[rcheevos](https://github.com/RetroAchievements/rcheevos) v12.5.0, pinned to
`1433173220a7eaede6a9ed7a18e94117be1821e0`. No third-party C source is
bundled into the regular game in this phase. The CI downloads the immutable
source archive and verifies SHA-256 before building it. The client is
initialized casual-only, permanently spectator for a loaded set, and the
transport boundary independently allows only login and fetching definitions.
It cannot submit an unlock, leaderboard result, heartbeat or start a session.
Tests supply synthetic API responses in process, not from the real service.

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
initial 14 original symbol records include party/battle state, save and PC
storage allocations and three dynamic pointer slots. Field-level checks
protect mapped offsets in the original save structures. The native pointer
offset inside the randomised allocation is translated back into a GBA
pointer value in little endian. The map must be reconstructed on the game
thread before each evaluation; it must not be cached across a reset, load or
save-block relocation.

Unrecognised bytes, gaps, invalid pointers, overlaps and out-of-range requests
are rejected (a failed read does not overwrite the output buffer). Supported
ranges include party contents/counts, battle outcome and type, battlers,
selected save fields (flags, variables, counters, Pokédex, encrypted fields,
bag, money and location) and PC boxes. Whole arbitrary structs with pointers,
unverified Frontier data, raw cartridge save RAM and other unmapped variables
remain unsupported. The portability assertions guard sizes and selected
offsets; they do not prove that every bit or runtime transition is equivalent
to the original game. Indirect reads may need additional auditing even when
the base pointer is recognised. Do not enable real submissions on this basis.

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

## Validation and next steps

- [x] Host address mapping, relative pointer encoding, adjacent ranges,
      unknown bytes, overflow, and fail-closed regression tests.
- [x] Generator metadata, malformed symbol input and ROM-image comparisons.
- [x] Real rcheevos mock-login/token and set-fetch tests: synthetic direct
      and pointer-based achievement conditions trigger, unsupported direct
      addresses are disabled, invalid mapping pauses evaluation, and no
      real submissions or sessions occur.
- [x] 32-bit freestanding layout compile against real upstream declarations (local host).
- [ ] Compile the mapped adapter on the native SDK (CI, compile-only).
- [ ] Generate a matching original symbol map from a verified ROM/ELF.
- [ ] Inspect the current server set in spectator mode using a real RA
      account. Enumerate every memory operand, add verified mappings and
      check the original game's and native port's values at identical
      moments, including save relocation, badges, battles, catches,
      evolution, Dex, maps, facilities, reset, imported saves and language.
      Unknown or partially validated achievements must remain non-awarding.
- [ ] Implement an asynchronous, TLS-verified libctru HTTP transport with
      bounded requests, retries, reconnects, cancellation, and completion
      on the game thread. Retain only the returned username/token; do not
      store passwords or write credentials into logs, commits, or CI.
- [ ] Add opt-in account/settings and bottom-screen notifications with
      achievement list, explicit connection/status/error UI and logout.
- [ ] Device testing, memory/performance measurement (including Old 3DS),
      approval of the coverage evidence, and explicit review before
      enabling casual award submission. Offline retries using rc_client
      need tests for disconnect during a session and app exit/restart;
      never replay unverified or duplicate unlocks.
- [ ] Document mod/cheat compatibility and separate game/save identities
      where necessary. Do not misrepresent altered conditions as verified
      original-game progress.

This first patch removes a major architectural uncertainty without risking
players' accounts. A real account, current achievement set and compatible
clean reference artifacts are necessary to establish actual coverage.
