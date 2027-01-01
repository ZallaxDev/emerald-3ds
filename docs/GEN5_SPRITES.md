# Optional external animated battle sprites (experimental)

The native renderer can display optional user-supplied animated Pokémon
pictures instead of the cartridge's battler pictures. This feature works
through the shared OAM composition used in classic battles and voxel 3D
battles. No art is included, generated from the ROM, or downloaded by the
game. It does not modify the Emerald ROM verification or the save format.

## Enable and install

- Open **OPTIONS → 3D → EFFECTS → GEN5 SPRITES**. The setting defaults to OFF
  and applies to both classic and 3D battles. It is stored in
  `settings.txt` as `gen5_sprites=1` (or 0).
- Convert GIF or PNG images you own or are otherwise authorized to use
  offline using the included Python script and Pillow. For example, from
  the repository:
  ```sh
  python 3ds_port/scripts/convert_gen5_sprite.py my-front.gif /path/to/SD/3ds/emerald3ds/gen5 --species 1 --side front
  python 3ds_port/scripts/convert_gen5_sprite.py my-back.gif /path/to/SD/3ds/emerald3ds/gen5 --species 1 --side back
  ```
  Use National Pokédex IDs 1–386. `--shiny` selects the shiny variation.
  `--form` selects the displayed form (default 0; Unown letters are 0–27,
  Castform uses the game form index). Emerald's default Deoxys is its Speed
  Form. Prepare matching front/back/shiny/form pictures individually; missing
  variants never fall back to the wrong species, form, or color.
- The file names are `NNN-front-normal-0.g5s`,
  `NNN-back-shiny-0.g5s`, etc. Copy only your own packed files to
  `SD:/3ds/emerald3ds/gen5/`. A reinstall or update does not need to modify
  these files.
- A source image is fitted, without per-frame resizing, into a transparent
  128×128 canvas with bottom-center anchoring. Use `--baseline-pad` to raise
  the baseline consistently if needed. The 128px texture fits the original
  64×64 battler OAM box at twice the texel resolution, avoiding expanded
  clipping/priority bounds.

No conversion or online service is required at runtime. If a pack is
missing, truncated, malformed, corrupt, or unsupported, that battler uses
the original graphics. If the GPU cannot reserve all four slots, the game
continues normally. After changing the setting in-game, the reservation is
made when the overworld is shown, outside a battle. Restart if necessary.

## Format and resource limits

One G5SP file per variant; little-endian. The 16-byte header is magic
`G5SP`, version 1, width 128, height 128, frame count 1–64, and two reserved
zero 16-bit words. Each frame contains a 16-bit duration in game ticks
(1–600), a 256-color RGBA5551 palette, 16,384 indexed pixels, and CRC32 of
the duration/palette/pixels. Index 0 is transparent; used nonzero entries
must be opaque. CRC, exact file length and bounds are validated before drawing
a frame. Delays are converted at 60 game ticks/s and follow actual emulated
game frames, including battle speed. Sleep/freeze and hidden sprites pause
the animation.

Four fixed 128×128 RGBA5551 textures (~128 KiB VRAM) and four bounded staging
buffers (~128 KiB linear RAM; separate buffers prevent a queued GPU copy
reading a newer frame) are reserved only when opted in, outside battle.
One indexed frame scratch allocation (~17 KiB) is reused; open files are
limited to four active variants. No battle-time VRAM allocation or freeing,
full-animation load, save migration, or change to the game's battle RNG.

## Conservative rendering and test status

The game identifies the actual battler OAM entry when building OAM, and the
renderer checks the latched attributes and palette before drawing the
replacement at the original priority, position, scale, flip, and clip.
The original battle animators are not replaced. Trainer pictures, Substitute,
Transform, fainting, altered palettes and unsupported/non-idle sprite
callbacks deliberately use the original sprites, so battle effects are
preserved rather than approximated. The external sprite is a flat picture in
the 3D scene; it does not provide the handcrafted stereoscopic depth planes
of the original assets. In particular, visual continuity through special
moves, capture/release, fainting, and palette effects should be reviewed on
hardware before expanding the supported state set.

The host tests use generated solid-color artwork, exercise the real format
parser, frame CRC, four-slot upload/animation state and OAM fallback gates,
and do not ship any Pokémon art. To verify on Azahar/Old and New 3DS: check
classic and 3D battles, singles/doubles, switches, back/front and shiny/forms,
sleep/freeze and speed changes, moves/affine motion, Substitute, Transform,
catching, fainting, missing/corrupt files and disabling the toggle. Review
FPS and VRAM pressure when all four slots are occupied. Native on-device
verification is outstanding.
