# Jirachi, Deoxys, Celebi, Mew, Latias/Latios, Lugia and Ho-Oh — installation & test guide

Source-level event expansion for Pokémon Emerald 3DS, delivered as patches:
`patches/pokeemerald/0097-jirachi-and-aurora-ticket.patch` (the Jirachi
track, and Deoxys's Aurora Ticket that follows it),
`patches/pokeemerald/0098-celebi-shrine.patch` (Celebi's shrine in Ever
Grande) and `patches/pokeemerald/0099-abandoned-ship-old-sea-map.patch`
(the Old Sea Map in the Abandoned Ship, for Mew) and
`patches/pokeemerald/0100-eon-ticket.patch` (Mom's letter with the Eon
Ticket, for Latias or Latios) and
`patches/pokeemerald/0101-mystic-ticket.patch` (the Weather Institute's
Mystic Ticket, for Lugia and Ho-Oh). Everything rides vanilla maps and the vanilla ferry
flags.

- **Shared gate for both: beat the Elite Four** (game clear).
- Jirachi comes first: the Space Center scientist gives the Aurora Ticket
  once Jirachi has been caught, or with a Jirachi in the party (traded in;
  an egg never counts).
- Every new text is translated for each language build: Spanish, French,
  Italian, German and Japanese as `#if GAME_LANGUAGE` branches next to the
  English, Brazilian Portuguese in its catalog (`tools/locales/pt_br`).
  Item and move names come from the game's own tables (`bufferitemname`,
  `buffermovename`).
- Celebi needs Jirachi too: caught once (or one in the party), for SWEET
  SCENT in the shrine's meadow.
- The ticket giver re-issues on a full bag, and the ferry unlock rides the
  vanilla `FLAG_ENABLE_SHIP_BIRTH_ISLAND` harbor flow.

---

## Install to the SD card

Build from source (docs/DEVELOPMENT.md), then copy `Emerald3DS.3dsx`,
`Emerald3DS.smdh` and `emerald3ds.pak` to `3ds/emerald3ds/` on the card, or
with your ROM available:

```
python3 -m builder.emerald3ds_builder install --rom /path/to/baserom.gba \
    --payload dist/payload --sd /Volumes/<YOUR_SD>
```

Boot from the Homebrew Launcher. Save before each event.

---

## 0. The Jirachi track — do this first

*One briefing, one battle, one door — all in Meteor Falls.* Solrock lives
in Meteor Falls itself, and at night (20:00 to 5:00 on the game's clock: the
day-and-night cycle when it runs, else the cartridge's clock) every Solrock
of its tables is met as **Lunatone**, at the same rate and levels. Steven's
hint says so. You'll be revisiting the same caves.

1. **Briefing** — post-League, talk to the scientist on **Mossdeep Space
   Center 1F**. "Lately, the rocks are the ones talking" — he reports a faint
   signal from deep in Meteor Falls and suggests Steven might know more.
   This starts the quest.
2. **Steven** — where he always is after the League: **Steven's Cave** in
   Meteor Falls, at full strength. After the briefing, his post-battle line
   (and his line when you talk to him again) ends with a hint: the Space
   Center's signal "ebbs and flows like COSMIC POWER", and the sun-and-moon
   marks on the wall down where the BAGON live. Once the door is open he is
   gone from the cave.
3. **The door** — the marks puzzle, in **Meteor Falls B1F 2R** (the BAGON
   room, with the TM Dragon Claw). The marks are carved into the back wall
   at **(5, 2)**, right above the TM's ball, but only once **both** the
   briefing is heard and Steven is beaten (in either order); before that the
   wall is plain rock, with nothing to interact with (no sound). Pick up the TM,
   stand where the ball was, face up and press A (the inscription reads:
   *"The sun goes first. The moon walks last. Let either wield the COSMIC
   POWER."*).
   The arrangement the door demands:
   - **Solrock must lead the party** (slot 1),
   - **Lunatone must be the last member** (slot 6),
   - **either of the two** must know **COSMIC POWER** (both learn it by
     level-up; party order: Solrock first, then fill, Lunatone sixth).
   Pre-League the marks only show the hint; post-League, with the alignment
   right, the stone rumbles, splits open, and reveals a **hidden chamber**.
   Wrong arrangement → only the marks' text; rearrange and try again.
4. **The chamber** — through the opening where the marks were: a small
   cave with a **White Rock**. Interact: "It's a white rock… A faint warmth
   pulses from within, like a heartbeat…", then JIRACHI's cry (the sound
   only, as the REGIs) → **Jirachi battle (level 40)**.
5. **Outcomes** — as the game's event legendaries (DEOXYS, MEW):
   - **Caught** → the Space Center scientist pivots to recognizing Jirachi
     and becomes Deoxys's ticket-giver (below).
   - **Ran** → "The JIRACHI flew away!"; it is back the next time you enter
     the chamber.
   - **Knocked out** → gone until you beat the Elite Four again (the HALL OF
     FAME brings it back, as it does DEOXYS and MEW).
   Whenever Jirachi is not there, the rock only says "It's a white rock."
6. **After** — the marks are gone, the opening has taken their place, and
   there is nothing left to interact with.

Verification checklist for the track: Steven's hint only after the
briefing; the marks (and the door) only after the briefing and Steven's
defeat; Steven gone from his cave once the door is open, and not back after
talking to the scientist again; door only opens post-League with correct alignment; the alignment
re-checks live at the moment you touch the marks; caught flag is what the
Aurora Ticket keys on.

---

## 1. Deoxys · Aurora Ticket

**Requires: Jirachi caught (or a Jirachi in the party, e.g. traded in).**

1. Talk to the Space Center scientist (same NPC as the briefing). Once
   Jirachi has been caught he hands you the **Aurora Ticket**, unlocking the
   **Birth Island** ferry, whether or not it is with you (released or traded
   away, it still counts); with Jirachi in the party he first relates the
   resonance.
2. **Lilycove Harbor** — the harbor's self-service flow recognizes the ticket
   → ferry to **Birth Island**.
3. Walk to the triangle and press it once — **Deoxys, level 30** appears.
   Form follows your Emerald version (normal form).
4. Repeat-visit check: the scientist then gives only his *reminder* line, no
   duplicate ticket.

## 2. Celebi · the shrine in Ever Grande's meadow (patch 0098)

**Requires: game clear, and Jirachi caught (or one in the party) for the meadow to turn blue.**

1. **The way in** — after the League, **Victory Road B1F** has a cave door in
   the back wall north of its two STRENGTH boulders, at (33, 2) (plain rock
   before). It opens on a long passage north; at its top end a ladder,
   (4, 2)-(4, 3), climbs to a small chamber whose way out leads into Ever
   Grande's walled meadow, out of a cave mouth at (8, 6) in the cliff above
   it. The meadow can be reached no other way.
2. **The meadow** — pink and orange flowers and, at (10-11, 16-18), a small
   shrine: orange roof, stone walls on a platform, its doorway open. Before
   the League Ever Grande is the game's own: no shrine, no cave mouth, no
   grandmother. Facing the shrine: "It's an old shrine…".
3. **The bloom** — once **Jirachi has been caught** (or with one in the
   party, traded in; never an egg), use **SWEET SCENT** from the
   field menu anywhere in the meadow: the screen slowly turns white, and
   comes back with the meadow's flowers and the shrine's roof blue (its
   posts stay orange). Without Jirachi, SWEET SCENT finds nothing, as
   anywhere in a town; nor once Celebi is caught, or while it is knocked
   out.
4. **Celebi** — face the shrine's doorway from (10, 19) or (11, 19) while
   the meadow is blue: CELEBI's cry, and the battle (level 40), with
   Jirachi's intro and music.
5. **After the battle**, however it ends, the screen turns white again and
   the meadow and the shrine are orange as before ("It's an old shrine…").
   **Caught**, done; **ran**, SWEET SCENT calls it again; **knocked out**,
   again after the HALL OF FAME.
6. **The grandmother** by the League's entrance, (20, 7), there after the
   League, tells the shrine's story, and once the meadow has turned blue:
   "So it was true… The flowers by the mountain briefly turned blue. The
   guardian of the forest must be close."

Verification checklist: Ever Grande unchanged before the League; the door only after it; the passage and the
chamber join up both ways; SWEET SCENT without Jirachi (never caught, none in the party) does nothing; the
bloom turns every flower of the meadow (not the League's) and the roof; the
meadow and the roof stay blue after leaving, after a save and reset, until the
battle; then orange again; the 3D shrine follows its tiles both ways (the
voxel world's two models).

---

## 3. Mew · the Old Sea Map in the Abandoned Ship (patch 0099)

**Requires: game clear, and SURF and DIVE in the party** (one POKéMON or
several; with the 3DS field-HM option on, the moves need not be known, as
for SURF and DIVE anywhere).

1. **The storage room** (B1F, behind the STORAGE KEY door): after the League
   the floor by the far wall, (7, 2), is cracked, like SKY PILLAR's.
   Without SURF or DIVE it holds: walk over it, nothing happens.
2. **The fall** — with both moves, stepping on it, the floor breaks open
   (the broken hole of step 7) and the player sinks through it as in
   LAVARIDGE GYM (the ash puff, its sound) into **the flooded hold** below,
   underwater, at its west end (1, 4).
3. **The OLD SEA MAP** — an item ball at (7, 5) in the hold. Taking it
   enables the ferry to FARAWAY ISLAND (the flag the map's distribution set).
4. **Up** — the light water in a cross at the east end (centre (12, 4)) is
   the only place to surface: it comes up in the **lower engine room's**
   pool (9, 6). Diving in that pool goes back down to the hold.
5. **The ladder** against the right wall (11, 1-2) climbs to the **upper
   engine room**, by its hatch (13, 2).
6. **The maze** — the deck's broken holes and handrails; an ESCAPE ROPE in
   the top left pocket (2, 2). In the bottom left corner (1, 10) the floor
   is cracked: stepping on it, it breaks into a hole (SKY PILLAR's, in the
   engine room's floor) and the player falls through, as in SKY PILLAR,
   back into the storage room, landing at (7, 6).
7. **After** — with the OLD SEA MAP taken, the storage room's crack is a
   broken hole (the cabins' breach): nothing more to step on. Without it,
   the crack is still there and the loop can be done again.

Distances: the rooms stack on one plan (the B1F corridors' coordinates):
the storage crack over the hold's arrival, the hold's cross under the pool,
the ladder under the hatch, the upper crack over the landing.

Verification checklist: before the League the storage room is the game's
own; the crack holds without SURF or without DIVE (an egg that knows them
does not count); the hold cannot be surfaced from except at the cross; the
OLD SEA MAP's ball stays taken; the storage room shows the hole after.

8. **FARAWAY ISLAND** — the game's own: show the OLD SEA MAP to the ferry's
   sailor at LILYCOVE CITY's harbor; MR. BRINEY steps in and sails there.
   MEW (level 30) is chased through the island's tall grass.

## 4. Latias / Latios · the Eon Ticket (patch 0100)

**Requires: game clear, and the roaming EON POKéMON in the party** (LATIAS
or LATIOS, whichever roams in this game: set by the television interview
after the League).
In a PC box it does not count.

1. **Mom** (at home, Littleroot) — after the League, with the roaming one in
   the party: a letter came, no name on it; the EON POKéMON cries ("Your
   LATIAS seems to know something about it!"); the letter: its kin waits on
   SOUTHERN ISLAND; inside, the **EON TICKET**. This enables the ferry
   (FLAG_ENABLE_SHIP_SOUTHERN_ISLAND, as the ticket's distribution did).
2. Without it in the party, Mom is as she always is (match call, healing).
3. **Lilycove Harbor** — the game's own: show the EON TICKET to the ferry's
   sailor, sail to **SOUTHERN ISLAND**; the other EON POKéMON waits in the
   clearing, level 50, holding a SOUL DEW.
4. Handing it over she ends: "The ferry in LILYCOVE CITY will take that EON
   TICKET." Talking to her again, she is as she always is: no second
   ticket. A full bag: no ticket and no ferry yet; she tries again next
   time.

## 5. Lugia and Ho-Oh · the Mystic Ticket (patch 0101)

**Requires: game clear, the abnormal weather over (GROUDON and KYOGRE of
this game caught or knocked out), and GROUDON, KYOGRE and RAYQUAZA in the
party** (caught or traded in: where they came from does not matter).

1. **The scientist** (Weather Institute 2F, Route 119) — after the League he
   reports the drought or the heavy rain that leads to GROUDON or KYOGRE, as
   in the game. Once both are done: "Abnormal weather conditions are no
   longer being reported. Except for one reading I can't explain…" — a
   silvery storm and a rainbow far out at sea; "If the three were ever
   brought here together… Would the readings answer?" (the hint).
2. **With the three in the party** — their cries, one after another: "Wh-
   what?! The readings… They're answering your POKéMON! … NAVEL ROCK.
   Perhaps this item may help you reach it." — the **MYSTIC TICKET**; this
   enables the ferry (FLAG_ENABLE_SHIP_NAVEL_ROCK, as the ticket's
   distribution did). A full bag: nothing yet, he tries again next time.
3. **After it** — his own line: "Abnormal weather conditions are no longer
   being reported…"
4. **Lilycove Harbor** — the game's own: the ferry to **NAVEL ROCK**; LUGIA
   down the path to the depths, HO-OH up to the summit, both level 70.

## Quick cross-check table

| Event | Where the ticket/contact | Requires | Battle site | Level |
|-------|--------------------------|----------|-------------|-------|
| Jirachi | Space Center briefing → Steven → Meteor Falls B1F 2R | League | Jirachi Chamber, White Rock | 40 |
| Deoxys | Space Center scientist | Jirachi caught (or in party) | Birth Island | 30 |
| Celebi | SWEET SCENT in Ever Grande's meadow (Victory Road B1F's door) | League; Jirachi caught (or in party) | Shrine in the meadow | 40 |

Keep a note of any hardware misbehavior by map + step — everything here is
source-level and re-derives quickly.
