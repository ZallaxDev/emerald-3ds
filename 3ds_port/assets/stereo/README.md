# Battle depth packs (#68)

`mons.bin` (front sprites) and `backs.bin` (back sprites) are the depth packs
of @darkmattericecoffee's pull request #68. They are bundled here and in
release builds with the author's permission (`docs/STEREO_68_LICENSE.md`).

Each holds a depth plane number per pixel of a battle sprite (`EM3DSTM1`), and
no picture: the game decodes the sprite from the player's ROM and splits it
into planes with these numbers. Not every Pokémon has one yet: a Pokémon
without planes keeps its flat sprite.

## What is in them (2026-12-08)

The first packs (release
[stereo-packs-2026-10-15](https://github.com/darkmattericecoffee/pokeemerald-3Ds-dualscreen/releases/tag/stereo-packs-2026-10-15))
had planes for nearly every picture, made by a model and of uneven quality.
These hold only the pictures a person has finished: 288 of them, four
planes each.

- **272 made by hand** in the on-console plane editor by @darkmattericecoffee
  and Nukularkoffee:
  - 125 fronts: 001, 002, 003, 004, 005, 006, 007, 008, 009, 010, 011, 014, 017, 023, 025,
    027, 028, 029, 035, 036, 037, 038, 039, 040, 041, 042, 043, 044, 046, 047,
    048, 049, 050, 051, 052, 053, 063, 064, 069, 072, 074, 075, 076, 081, 082,
    084, 097, 100, 103, 129, 152, 208, 252, 253, 254, 255, 256, 257, 258, 259,
    260, 262, 263, 264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275,
    276, 277, 278, 279, 280, 281, 282, 283, 284, 285, 286, 287, 288, 289, 290,
    291, 292, 293, 294, 295, 296, 297, 298, 299, 300, 301, 302, 303, 304, 305,
    306, 307, 308, 309, 310, 311, 312, 314, 316, 318, 322, 366, 373, 378, 379,
    380, 381, 382, 385, 386;
  - 143 backs: 001, 002, 003, 004, 006, 007, 008, 010, 011, 012, 023, 024, 029, 035, 036,
    037, 039, 040, 041, 042, 043, 044, 046, 047, 048, 050, 051, 052, 063, 064,
    069, 072, 074, 075, 076, 081, 082, 097, 100, 102, 103, 129, 152, 252, 253,
    254, 255, 256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266, 267, 268,
    269, 270, 271, 272, 273, 274, 275, 276, 278, 279, 280, 281, 282, 283, 284,
    285, 286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 298, 299,
    300, 301, 302, 303, 304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314,
    315, 316, 317, 318, 319, 320, 321, 322, 323, 324, 325, 326, 327, 328, 329,
    333, 334, 336, 337, 338, 339, 340, 341, 342, 343, 344, 345, 346, 366, 373,
    378, 379, 380, 381, 382, 383, 384, 385;
  - 2 trainers' fronts (RS Brendan, RS May) and 2 players' backs
    (May, RS Brendan).
- **16 from the first packs, looked at and marked good as they were**:
  fronts 018, 020, 021, 022, 030, 031, 045, 065, 086 and backs 009, 016, 018,
  019, 021, 022, 065.

Numbers are the National Pokédex's. Every hand-made picture was checked
against the game's own sprite: it has the sprite's frames, and planes over
the sprite's opaque pixels in each.

## Build

The build (`STEREO_BATTLE=1`, the default) checks them and normalizes them with
`scripts/collapse_stereo_planes.py --fill-only` into `romfs/stereo/`. Another
pack can be tried with `STEREO_MONS_PACK=` / `STEREO_BACKS_PACK=`;
`STEREO_BATTLE=0` leaves the feature and the packs out.

| File | Bytes | SHA-256 |
|---|---|---|
| `mons.bin` | 549952 | `d73858e9151ec08cd66f113b119ac3d9cb7cb1e660707ff6c13e70091078149a` |
| `backs.bin` | 328928 | `22f7edf1dd906c910116f6042ec37ae6e35e575771f210b22ac9ee668fbf82d3` |
