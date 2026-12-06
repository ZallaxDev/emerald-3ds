# Battle depth packs (#68)

`mons.bin` (front sprites) and `backs.bin` (back sprites) are the depth packs
by @darkmattericecoffee, from the release
[stereo-packs-2026-10-15](https://github.com/darkmattericecoffee/pokeemerald-3Ds-dualscreen/releases/tag/stereo-packs-2026-10-15)
of their pull request #68. They are bundled here and in release builds with
the author's permission (`docs/STEREO_68_LICENSE.md`).

Each holds a depth plane number per pixel of a battle sprite (`EM3DSTM1`), and
no picture: the game decodes the sprite from the player's ROM and splits it
into planes with these numbers. Not every Pokémon has one yet.

The build (`STEREO_BATTLE=1`, the default) checks them and normalizes them with
`scripts/collapse_stereo_planes.py --fill-only` into `romfs/stereo/`. Another
pack can be tried with `STEREO_MONS_PACK=` / `STEREO_BACKS_PACK=`;
`STEREO_BATTLE=0` leaves the feature and the packs out.

| File | Bytes | SHA-256 |
|---|---|---|
| `mons.bin` | 1580056 | `7540e183b675e000f51a59dba0af48ba08275e1b96c310ec566c3f5d732457a5` |
| `backs.bin` | 1054536 | `cb48509eaff3bd0389f083d7e3913236266c151eb3191f2d77f2dc875eb5cdc1` |
