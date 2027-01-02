# Voxel sprite filtering
Related to [issue #146](https://github.com/ZallaxDev/emerald-3ds/issues/146).

In the 3D options, SPRITE FILTER now offers three choices:

| Mode | Saved setting | Behaviour |
| --- | --- | --- |
| PIXEL | `voxel_sprite_filter=0` | Existing nearest-neighbour rendering (default). |
| SMOOTH | `voxel_sprite_filter=1` | Existing bilinear filtering with colour-bleed gutters. |
| SHARP | `voxel_sprite_filter=2` | A narrower bilinear transition on native sprites up to 32×32; larger or horizontally reduced sprites use SMOOTH. |

Sharp approximates sharp bilinear filtering without a programmable fragment
shader: each source texel becomes a 2×2 block before hardware bilinear
sampling. In ideal 1-D sampling, a transition between source texels occupies
half a source texel rather than one, preserving more of the original flat
colour. It is not a derivative-aware pixel shader or a full-scene
anti-aliasing algorithm; at strong minification SMOOTH may look better.
The mode is opt-in pending device tests. Existing configuration values
remain compatible.

The existing 512×256 RGBA5551 atlas, 32 slots, 64×64 cells, GPU draw calls,
and scratch cell are unchanged. A scaled picture is produced only on a
changed source/palette or mode change; the cached card/atlas pipeline is
otherwise unaffected. Sharp can write up to four times more texels for an
eligible changed slot, so CPU/GPU frame times must be measured on hardware.
The atlas can still accommodate large sprites, doors, vehicles, effects,
and clouds. Doors and larger sprites use the original smooth layout.
Gutters, transparent RGB bleeding and half-texel insets isolate adjacent
cells. The same texel scale is used for sprites, reflections, cast shadows,
and decals; source dimensions and foot placement remain unchanged.

## Scope and limitations

This addresses the moving character/sprite artifact raised in #146 first.
Terrain, trees and buildings retain their existing filters. In particular,
terrain metatile slots abut without gutters, so enabling linear sampling
globally could mix unrelated tiles and produce seams. Improving those
textures safely needs separate atlas/baked-geometry work and verification.
The GBA compositor, UI, battle Pokémon textures and save data are unchanged.

## Validation

The host fixture compiles and exercises the actual sprite decoder, layout,
clamps and mode invalidation, including both tile depths, flips, transparent
pixels, neighbouring slots, full-cell pictures, cropping and shrinking.
The existing sprite-slot fixture also remains active.

Before merging, compare all three modes in Azahar and on Old and New 3DS:

- 3D slider zero and fully on, both eyes; move in all directions, run, cycle,
  change camera pitch/zoom, enter/exit buildings and save/reload the option.
- Compare character eyes and other one-pixel details during motion, not just
  screenshots; look for both shimmer and excessive blur.
- Check small and large NPCs, follower Pokémon, wide vehicles and doors.
- Check grass, surf ripples, water reflections, x-ray player occlusion,
  shadows, palette fades and animated effects for seams or stale pixels.
- Change PIXEL → SMOOTH → SHARP → PIXEL on the same map and confirm no
  neighbouring atlas bleed or stale art; repeat after suspend/resume.
- Record frame timings in crowded maps (e.g. Slateport) with stereo off/on,
  comparing all modes on the same hardware and camera. No device speed or
  visual-quality improvement is asserted until measured.
