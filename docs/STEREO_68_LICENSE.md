# PR #68 source attribution and licence

Original stereoscopic battle-sprite implementation: **Arnoud Warschauer
(@darkmattericecoffee)**, [PR #68](https://github.com/ZallaxDev/emerald-3ds/pull/68),
commit `d188bc72ae1028d6be399bec1d11df47af09d0c6`.
Forward-port and compatibility changes: Matt Krieger (@mkrieger95).

## Imported source: MIT

The original commit's [LICENSE-PORT.md](https://github.com/ZallaxDev/emerald-3ds/blob/d188bc72ae1028d6be399bec1d11df47af09d0c6/LICENSE-PORT.md)
explicitly licenses original port code, tooling and documentation under MIT,
excluding game content and other third-party material. Preserve that notice
for the imported portions of these files and their subsequent adaptations:

- `3ds_port/include/3ds_stereo_mon.h`
- `3ds_port/src/3ds_stereo_mon.c`, `3ds_stereo_mon_decode.c`,
  `3ds_stereo_battle.c`, `3ds_stereo_mon_game.c`
- `3ds_port/scripts/collapse_stereo_planes.py`, `extract_stereo_fronts.py`,
  `gen_stereo_backs.py`, `gen_stereo_mons.py`, `stereo_depth_groups.py`
- `3ds_port/tests/stereo_anatomy_test.py`, `stereo_collapse_test.py`,
  `stereo_depth_groups_test.py`, `stereo_mon_test.c`, `stereo_rom_extract_test.py`

The project's current `LICENSE-PORT.md` continues to cover original
forward-port contributions. It does not replace the imported source's MIT
notice or grant rights in game content.

```text
Copyright (c) 2026 ZallaxDev and Pokémon Emerald 3Ds Dual Screen contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Depth packs: bundled with the author's permission

`3ds_port/assets/stereo/mons.bin` and `backs.bin` are
@darkmattericecoffee's packs: first those of the release
[stereo-packs-2026-10-15](https://github.com/darkmattericecoffee/pokeemerald-3Ds-dualscreen/releases/tag/stereo-packs-2026-10-15),
since 2026-12-08 the pictures finished by hand by the author and
Nukularkoffee, with the few of that release marked good
(`3ds_port/assets/stereo/README.md` lists them).
They are in this repository and in release builds with the author's
permission, coordinated with the project's maintainer. They hold a depth
plane number per pixel and no sprite art: the picture is decoded from the
player's own ROM at run time.

The packs are the author's work. The MIT notice above covers the imported
source code, not these files, and their permission covers this project's
builds and releases. Anyone else who wants to redistribute them should ask
the author.
