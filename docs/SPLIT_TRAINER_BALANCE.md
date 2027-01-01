# Trainer moves with the physical/special split

Proposed resolution of [issue #313](https://github.com/ZallaxDev/emerald-3ds/issues/313).

The existing PHYS/SPEC SPLIT setting remains off by default. Enabling it
also enables a sparse set of move substitutions for static game-controlled
trainers and rentals. Turning it off restores the original tables and
results without changing the player's normal party, save format, species,
levels, nature, EVs, held items, trainer AI flags, or encounter/streak order.

## Audit of the pinned Emerald data

| Source | Pokémon sets audited | Contains category change | Estimated stat mismatch | Sets changed | Slots changed |
| --- | ---: | ---: | ---: | ---: | ---: |
| Frontier (including Factory rentals and opponents) | 882 | 372 | 193 | 107 | 116 |
| Slateport Battle Tent | 70 | 22 | 7 | 4 | 4 |
| Verdanturf Battle Tent | 45 | 11 | 1 | 1 | 1 |
| Fallarbor Battle Tent | 45 | 15 | 10 | 6 | 6 |
| Frontier Brain silver/gold templates | 42 | 16 | 10 | 6 | 8 |
| Ordinary NPC parties (854 trainers) | 1,825 | 637 | 202 | 81 | 81 |
| Trainer Hill, including Japanese default | 204 | 81 | 40 | 20 | 21 |
| **Total** | **3,113** | **1,154** | **463** | **225** | **237** |

The category count includes improvements as well as regressions. The
mismatch count is a screening heuristic, not a claim that all those sets
are broken. Preserve deliberately mixed attackers, fixed-damage moves,
coverage without a legal equivalent, status/setup, and specialized effects
where a change might undermine a combo. The regular NPC estimate uses a
neutral nature and equal IVs; facility estimates account for offensive EVs,
natures and known attack-boosting items/abilities. Actual damage depends on
defenses, abilities, held items, weather and other battle state.

### Design

- Analyze the native Gen III move categories by type against the port's
  existing per-move categories. Replace a changed damaging move only when
  the new category meaningfully weakens its intended attacker (estimated
  offensive stat less than 82% of the original). Preserve moves that
  improve under the split.
- Choose replacements from the species' Gen III level-up, verified
  TM/HM, or tutor lists. Default-moves NPCs use existing level-up options;
  after level 18 a same-type TM can restore lost effectiveness without
  exceeding the original nominal power. Custom sets have more flexibility,
  but early/restricted sets get lower power caps. Never introduce a
  post-Gen-III move, change an intentional status slot, or turn early
  trainers into optimized competitive teams.
- Score candidates for comparable original damage, STAB, type coverage,
  accuracy, and preserving exclusive coverage against immune targets.
  Retain original moves if no conservative legal replacement is available.
  Changes are deterministic, not a random runtime search.
- Thirty hand-reviewed alternatives cover especially affected sets
  (including Alakazam and several mono-attack or setup sets). A few preserve
  utility rather than blindly taking the highest power. For example,
  Silver Anabel's Alakazam has Psychic, Shadow Ball, Shock Wave, Disable;
  the early rental Alakazam instead retains Thunder Wave. Sceptile uses
  Giga Drain for special Grass STAB, Scizor's Baton Pass set uses Steel
  Wing to benefit from Swords Dance, and Slaking's Dark coverage can
  replace its now-special Shadow Ball.
- Inspiration from later-generation facility roles, not wholesale imported
  teams: Platinum's [Alakazam](https://github.com/pret/pokeplatinum/blob/main/res/trainers/frontier/pokemon/alakazam_1.json)
  shows special Psychic/Ghost coverage and setup, [Gengar](https://github.com/pret/pokeplatinum/blob/main/res/trainers/frontier/pokemon/gengar_1.json)
  uses its special STABs with disruption, [Gyarados](https://github.com/pret/pokeplatinum/blob/main/res/trainers/frontier/pokemon/gyarados_4.json)
  combines physical offense and setup, and [Snorlax](https://github.com/pret/pokeplatinum/blob/main/res/trainers/frontier/pokemon/snorlax_1.json)
  mixes physical coverage, Curse and Yawn. The Emerald legal moveset and
  progression remain the constraint; no later moves, items or Pokémon
  were added.

### Consistency and compatibility

All shared FacilityMon move reads use the same accessor, including Factory
selection and swap previews, rebuilt rentals, opponents, multi partners,
Dome forecasts and style/coverage scoring. Brain forecasts use the same
accessor as the actual Brain party. Regular NPCs and Trainer Hill are
substituted only after the game creates their original Pokémon, with
species and original-move guards, and PP reset for a changed move.

The original tables are never modified. Link multi uses original teams
even when parties are generated before inBattle is set; recorded parties
are not rewritten. Previously mixed/imported/custom secret-base or
e-Reader teams and wild Pokémon are intentionally outside the static NPC
audit. Guarded substitutions leave a mismatched localized or randomized
template alone rather than inserting a potentially incompatible move.
The rules remain tied to the existing split preference. Existing player
rentals are reconciled against the saved set ID, species, personality and
original/alternate move slots right before a Factory battle, including
reverting to the vanilla moves if the split was turned off. Other party
data is left intact. Use one setting throughout a challenge for a consistent
experience.

## Verification

Regenerate the full per-set report from a bootstrapped source tree:

    python tools/bootstrap.py
    python tools/audit_split_trainers.py --tree build/upstream --verify build/upstream/src/data/split_trainer_moves.h --report /tmp/split-trainer-audit.json
    python 3ds_port/tests/split_trainer_moves_test.py --tree build/upstream

The regression compiles the real sparse lookup and mon-update implementation
and checks every one of the 3,113 static templates with split off/on and
recorded playback, also checking link pre-battle mode, species/old-move
guards, duplicate prevention, PP bonus cleanup, rental mode changes and centralized consumer
paths. New entries must be available in the pinned legal move union; the
test compares the generated table byte-for-byte against a fresh audit.

This is a conservative balance pass, not a competitive-team simulator.
Before merging, test Azahar and physical Old/New 3DS: early routes and gym
rematches with split off/on; all three Tents; Factory rental selection,
swap and resume; Dome AI predictions and summaries; Brain silver/gold
battles; Trainer Hill; link multi and replay; randomizer and each supported
locale. Compare difficulty over several rounds, especially the manually
retuned sets. Native gameplay/difficulty testing has not yet been done.
