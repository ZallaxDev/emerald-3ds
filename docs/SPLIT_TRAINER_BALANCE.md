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
| Frontier (including Factory rentals and opponents) | 882 | 372 | 193 | 750 | 798 |
| Slateport Battle Tent | 70 | 22 | 7 | 62 | 63 |
| Verdanturf Battle Tent | 45 | 11 | 1 | 37 | 37 |
| Fallarbor Battle Tent | 45 | 15 | 10 | 37 | 37 |
| Frontier Brain silver/gold templates | 42 | 16 | 10 | 36 | 40 |
| Ordinary NPC parties (854 trainers) | 1,825 | 637 | 202 | 81 | 81 |
| Trainer Hill, including Japanese default | 204 | 81 | 40 | 78 | 84 |
| **Total** | **3,113** | **1,154** | **463** | **1,081** | **1,140** |

The Frontier, all three Battle Tents, and Frontier Brain templates
account for **922 adjusted sets out of 1,084 audited** (750 + 136 + 36),
and 975 move substitutions. The final review reaches at least 85% in
each of the three requested groups: Frontier 750/882, Tents 136/160,
and Brains 36/42. Story NPCs and Trainer Hill are excluded from this
facility-only target. Of the 36 adjusted Brain templates, four are
Factory placeholders rather than actual fixed Brain opponents.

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
  existing per-move categories. The direct restoration pass replaces a
  changed damaging move when the new category meaningfully weakens its intended attacker (estimated
  offensive stat less than 82% of the original for story NPCs, or 94%
  for competitive facilities). The competitive pass also models one turn
  of existing physical or special setup when evaluating the new category.
  Preserve moves that improve under the split unless a competitive
  whole-set review identifies a meaningful improvement.
- Choose replacements from the species' Gen III level-up, verified
  TM/HM, or tutor lists. Default-moves NPCs use existing level-up options;
  after level 18 a same-type TM can restore lost effectiveness without
  exceeding the original nominal power. Custom sets have more flexibility,
  but early/restricted sets get lower power caps. Never introduce a
  post-Gen-III move or turn early story trainers into optimized
  competitive teams. The direct restoration passes preserve status
  slots; the fourth facility-only pass reviews specific weak or
  redundant status slots without removing intentional core combinations. Advanced Frontier sets, Brains
  and Trainer Hill permit a modestly wider damage/coverage budget when
  replacing a weakened move. Battle Tent and low-tier caps remain lower.
- Score candidates for comparable original damage, STAB, type coverage,
  accuracy, and preserving exclusive coverage against immune targets.
  Retain original moves if no conservative legal replacement is available.
  Changes are deterministic, not a random runtime search.
- Hand-reviewed alternatives cover especially affected sets
  (including Alakazam and several mono-attack or setup sets). A few preserve
  utility rather than blindly taking the highest power. For example,
  Silver Anabel's Alakazam has Psychic, Shadow Ball, Shock Wave, Disable;
  the early rental Alakazam instead retains Thunder Wave. Sceptile uses
  Giga Drain for special Grass STAB, Scizor's Baton Pass set uses Steel
  Wing to benefit from Swords Dance, and Slaking's Dark coverage can
  replace its now-special Shadow Ball. In the second pass, Gengar's late
  offensive sets replace physical elemental punches with its special STAB
  or Giga Drain, Scizor's Swords Dance set uses physical Aerial Ace rather
  than special Silver Wind, and Brandon's Regirock replaces Ancient Power
  with physical Rock Slide. Trainer Hill's Dragon Dance Gyarados gets
  physical Waterfall rather than special Hyper Beam. Select competitive
  templates can trade an otherwise very weak attack for a modest support
  option, without adding new status slots to ordinary NPCs.
- The third, more aggressive facility-only pass adds 199 adjusted sets
  and 225 move slots on top of the second pass, retaining every existing
  change. It evaluates the complete set, not just moves whose category
  changed. The heuristic weights estimated best, backup and deeper
  coverage against every distinct defensive type pairing found in Gen III,
  using offensive EVs/natures, STAB, hit chance, existing weather/setup
  and relevant item/ability boosts. It protects reliable primary STAB,
  conditional/fixed-damage attacks, purposeful side effects, high-power
  reliable attacks and the existing status/support moves. It avoids new
  redundant same-type attacks, never loses the ability to damage a matchup
  that the pre-optimization set could hit, and adds at most one change for early
  facility tiers or two for advanced tiers. The additional modeled
  set-quality score is capped relative to the original pre-split set
  (25% early/Tents, 31% middle, 45% advanced); sets already beyond that
  cap after the restoration pass receive no further optimization. These
  are heuristic coverage scores, not damage or win-rate predictions.
- The whole-set pass also considers level-appropriate moves inherited
  from actual Gen III evolutions, plus individually verified egg moves
  with a compatible direct father from the pinned breeding/learnset data.
  It never introduces more than one new egg-only move or adds one to a
  set already requiring another egg/event-exclusive move. No arbitrary
  chains or post-Gen-III moves. For example, both Tucker's Swampert sets
  can use physical Ice Punch, Houndoom gets inherited physical Crunch,
  and the late Frontier sets can improve coverage without losing their
  stronger existing tools. All 81 story NPC edits are identical across
  the six passes.
- The fourth pass examines only the competitive templates that were
  previously untouched. It adds exactly one role-completion substitution
  per qualifying set: 134 additional sets/slots, 47 hand-reviewed. It can
  replace redundant low-impact support with a moderate appropriate attack,
  give a weaker attack slot a useful role-compatible support move, or
  exchange luck-based filler for coherent support. For example, Gold
  Anabel's Raikou gains non-Electric
  coverage (Swift) to avoid being walled by Ground; Tucker's Metagross
  gains physical Ice Punch, Lucy's Gyarados gets physical Waterfall
  alongside Dragon Dance, and Tent Ninjask trades Double Team for Aerial
  Ace. Tent Breloom gets the modest physical Mach Punch, not a max-power
  Fighting attack. Choice Band rentals do not receive new status moves.
  Preserve signature/gimmick Pokémon, existing key combos, recovery
  strategy, and no added evasion. No more than one fourth-pass change
  per set; earlier substitutions are all unchanged. Role-completion
  reasons are included in the audit report.
- The fifth pass explicitly targets Frontier, Battle Tent and Brain
  templates only. It reviews the remaining unchanged sets for reliable
  equivalent attacks, coherent stat/item/STAB options, competing variant
  coverage, and role-appropriate tactical moves. It protects priority,
  high-value combo moves, specific OHKO/counter/self-KO gimmicks, and
  rain/Thunder interactions. Automatic attack substitutions respect the
  original target mode for shared doubles compatibility; individually
  reviewed Brain alternatives can account for the facility's actual
  single-battle format. New setup/support is limited to useful roles:
  speed control, weaker-defense screens, one-stage offensive boosts,
  Taunt on fast attackers, existing berry/Rest and Focus Punch/Substitute
  combinations. Substitute is not added generically. No new status moves
  for Choice Band sets, no added evasion, new OHKO moves, or blanket
  high-power attacks. The fifth pass identifies 223 eligible remaining
  templates under its constraints, including 46 individually reviewed
  adjustments, and applies one move per set to reach 700. Every previous
  substitution remains identical. This is a bounded role/coverage
  heuristic, not a claim of equal in-game win rates. Story and Trainer Hill
  counts remain unchanged in this pass.
- The sixth pass targets at least 85% in each of the Frontier, Tent and
  Brain groups. Brain coverage was already above target, so this pass
  adds one balanced strategic alternative to 206 previously untouched
  Frontier templates and 16 previously untouched Tent templates, preserving
  every earlier change. It considers comparable alternate coverage,
  same-type secondary-effect and reliability tradeoffs, support/recovery
  roles, item-specific tactics and stat-aligned STAB; existing core
  combinations are preserved wherever possible. Seventy-four of these
  templates receive individually reviewed choices. Examples include
  physical Ice Punch for Sneasel, physical Waterfall for Dragon Dance
  Kingdra, and special Psychic for defensive Starmie. Tent Trapinch
  exchanges redundant Dark coverage for Rock Tomb. This broader variation
  is intentionally not always a raw power upgrade: a coherent template may
  receive a comparable, strategically different alternative when the
  split is active. Remaining unsuitable gimmick and coherent templates
  stay intact; no extra OHKO/evasion moves or new Choice Band status moves.
  The report lists alternate-archetype reasons and eligibility counts.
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

The source-localization manifests were rebased against the same pinned tree,
with unchanged original text spans and ROM reference metadata in all five
manifest languages. The new full manifest regression also checks German and
Japanese, including untranslated span bounds and source fingerprints.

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
paths. New entries must be available in the pinned legal move union, including
verified inherited/egg routes for competitive sets. The test compares
generated data byte-for-byte against a fresh audit, checks named examples,
protects primary STAB and the story NPC counts, verifies the 85% target for each requested
facility excludes Trainer Hill and story NPCs, checks factory Return/Frustration
normalization, and verifies no additional
egg-only move combinations are introduced. The report includes the whole-set
modeled improvements for review.

This is a targeted competitive balance pass, not a competitive-team simulator.
Before merging, test Azahar and physical Old/New 3DS: early routes and gym
rematches with split off/on; all three Tents; Factory rental selection,
swap and resume; Dome AI predictions and summaries; Brain silver/gold
battles; Trainer Hill; link multi and replay; randomizer and each supported
locale. Compare difficulty over several rounds, especially the manually
retuned sets. Native gameplay/difficulty testing has not yet been done.
