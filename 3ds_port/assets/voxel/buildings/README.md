# Buildings modelled from their own drawing

`scripts/gen_voxel_buildings.py` turns every building described in
`scripts/voxel_building_specs.py` into a 3D model and writes them to
`voxel/buildings.bin` (an RGBA5551 texture in PICA order plus triangles in the
exact `VoxelVertex` format). On the console, `src/voxel/voxel_building.c`
copies the triangles into the chunk of the model's top-left cell and draws
flat ground under its cells.

## The principle

Emerald's art is a fixed oblique projection: a point (X, Y, Z) in pixels lands
at `u = X, v = Z − Y`, which is what an orthographic camera sees at 45°. So:

1. **Every texel is one pixel** seen at 45° square to its face: 1:1 on walls
   and floors, `cos b + sin b` along a roof slope of pitch `b`.
   `density_check` verifies it triangle by triangle. Nothing is stretched.
2. **The front is the drawing**: the generator renders the model at 45° and
   requires a pixel-exact match in the spec's `exact` zones (facade, eave,
   upper floor…). If it does not match, the build fails.
3. **Real depth**: the drawing is flatter than the building (a house with 4
   rows of collision drawn in 5 rows of art would be 2 cells deep). The model
   takes the real footprint and fills the missing depth with **more courses
   of the same tiles** or more of the same plaster column — never stretching.
   A building whose drawing already shows its whole roof, back edge included
   (the Pokémon Center, the Mart, the gatehouses), keeps to it or close: deeper
   than drawn it stands too bulky and hides what is behind it.
4. **Sides and backs from the art itself**: hip roofs with courses laid
   parallel to each eave; side walls with the clean plaster column and the
   facade's corner posts.
5. **No ground**: a pixel belongs to the building if its upper layer is opaque
   or its lower-layer subtile is not one of the ground subtiles around it.
   Everything else is transparent and the cell gets the ground metatile.

## Modelling a new building

1. Find one copy in a layout and its rectangle of cells.
2. Read the art's bands row by row (see the docstring of
   `voxel_building_specs.py` for the Littleroot house): facade, eave (fascia),
   roof courses and their period, ridge teeth and cap, clean columns
   (`ROOF_COLUMNS`) without edge boards.
3. Describe the parts: `Prism` with `Proj` for walls at their drawn depth,
   `HipRoof` for roofs, `Strip` for coursed faces, `Tile` for plaster and posts.
4. Declare the `exact` zones and run:

   ```
   python scripts/gen_voxel_buildings.py --preview build/buildings
   ```

   It writes `*_ortho.png` (art | 45° render | differences) and perspective
   views from several cameras (`game`, `left`, `right`, `yaw35`, `yaw-50`,
   `high`, `rear`) framed like the voxel renderer.

   While working on one building, `--units --only name,name` builds just the
   models whose names start so and leaves the rooms, hedge runs and bridges
   out: seconds instead of minutes. `--obj build/obj` also writes each one as
   OBJ, MTL and PNG, to turn it round in Blender (the PNG is the game's art:
   never commit it).
5. The generator finds every appearance of the same drawing in every layout
   with the same tilesets, so a building is modelled once.
6. Check the ground under it: the generator's `ground:` lines, then `gba`
   and `under` on the town (see "Voxelizing a town: the ground").

## Which shape for what

A model that matches its drawing at 45 degrees can still be wrong: its sides,
hip ends and depth are seen from the game's camera in perspective. Pick the
part by what the thing is:

- **Flat-sided things** (blocks, cut corners, frustums, slopes, roofs): the
  prisms of `voxel_building.py`. `PlanPrism` (an upright prism on a plan
  polygon; `top=Tile` where the map edge cuts the roof, `shrink` for a
  frustum), `PlanPyramid` (faceted roofs), `PlatePrism` (an (x, y) polygon
  run along z: slopes), `SectionPrism` (a (z, y) section run along x: gabled
  and eaved roofs). The faces the 45-degree view sees are projected (exact);
  the rest are dressed with a facade strip (`side`, below). Always wrap them
  in `Grown` - in a spec, `flat(lambda: [...])` - so hidden faces read the
  grown band and no clear texel becomes a hole. A block standing past the
  map's top edge (Ever Grande's League) has no drawing up there:
  `repeat_up` repeats the drawing's first rows (a floor) on the faces the
  view sees, `side_repeat` a floor of the side strip above its foot.
  `Banded(part, offset, behind)` makes a part read another band of its
  texture: a facade with the porch before it taken off (or it shows the
  porch again behind it from the side), a porch's pieces each on a band of
  its own pixels.
- **Hip-roofed houses**: `pitched_house` (Oldale's method: courses laid
  parallel to each eave, sides from the plaster column).
- **Smooth round things**: the projected surfaces below (`ProjDome`,
  `ProjLathe`, `ProjHull`, `ProjSpindle`, `ProjCanopy`, `ProjSection`).
- **Organic things** (statues, rockets, bushes, a tent's cloth): a rough
  `Volume` (dome, drum, tube, box) read off the drawing, cut to it pixel
  column by pixel column by `HeightSolid`. The volume must never stand past
  the outline (alpha-cut faces become holes from other angles).
  `HeightSolid` turns chamfers, curves and slopes into 1-px stairs, so keep
  it for genuinely organic shapes.

**Side walls** take a straight stretch of the facade repeated along the
depth, each height taking the facade's row at that height, so plinths,
courses and eaves run round the corner: `side=(u0, u1, foot)` (columns u0-u1
of the facade standing on row `foot`; use it when the edge is drawn
slanting) or `side=(a, b)` (columns a..b in from the edge) on `PlanPrism`,
`HeightSolid`, `small_round` and `sootopolis_parts`. Never one edge column
smeared along the 45-degree ray (diagonal streaks). Walls up to 6 px deep
(the stairs of a cut corner) keep the projected drawing; round things keep
`side=None`.

Details that decide whether a shape reads right:

- A turned thing drawn with flat elliptical rings (a lantern, a bollard)
  needs a plan squash of about 0.5 and a profile fitted to the drawing row
  by row; otherwise the volume is cut by a 45-degree plane and looks like a
  slab from the side.
- `keep` must leave out stray grass dots and leaves, or the solid rises to
  them as a grass-coloured arch.
- `HeightSolid(lean=...)` is for cloth or flanks cut at the drawing's last
  column (a tent); it is wrong for boats (the hull spreads like a decal).

**Look from the sides, every time.** After any change to a model or prop:
`gen_voxel_buildings.py --verify` (every model), `--preview` views from the
side cameras (`left`, `right`, `yaw35`, `yaw-50`, `rear`) on one sheet,
`voxel_defect_scan.py LAYOUT` on the town, and `voxel_engine_view.py view`
for what the console builds.

## Reuse across Hoenn

- `match_rows` says which rows of the drawing must repeat cell for cell. If
  they all come from the primary tileset, the building matches in **any**
  town sharing that primary, whatever its secondary. That is how the Pokémon
  Center and the Mart (two specs) cover their 20 appearances.
- The spec points at a **canonical** copy (Petalburg's Center, Mauville's
  Mart): other towns paint things of their own in the top row (the path in
  Oldale, a tree crown, a cliff in Lilycove and Verdanturf, a sign in
  Lavaridge).
- Those cells are not lost: where the model has no geometry, the generator
  creates a **ground patch** from what the map paints there minus the
  building's pixels and lays it flat on the ground with the model. If the
  model does occupy the cell, the log says so.
- The ground under each placement is the most common walkable metatile around
  it in that map, which its atlas always contains.
- `--town LAYOUT_X` renders the whole layout with every model and the same
  rules as the console.

## Interiors: a tile modelled once is modelled everywhere

The rule for every room, now and in the future:

1. **Before modelling a room**, run the generator: its log lists, with
   `reuse: <piece> stands in <room> at x,y`, every piece already modelled
   in another room that this one repeats. A piece is reused, as it is, same
   model, no copy:
   - where **every cell of its rectangle draws exactly the same pixels**
     (whatever the tileset or metatile number); or, failing that,
   - for a thing standing in the room (not a wall), where **its own pixels
     are drawn again, pixel for pixel, on whatever floor**: the gyms' statue
     is modelled once in Rustboro and stands in all eight gyms. There it
     stands "bare" (a twin model without its first room's floor marks) and
     the room's own paint round it is laid as patches. Same-tile matches
     are placed first: two pieces drawn alike can stand at different depths.
   Shape a piece so that it does not claim floor pixels (the statue's
   rounded foot corners), or it will only match on its own room's floor.
   Anything like this (statues, plants, chairs, machines) must never be
   lifted again by hand in another map.
2. **The room's spec models only what is new.** Anything reused is left out:
   the generator treats its pixels as taken, and a piece of the spec that
   is left with none fails with `claims no pixel`, the signal that it was a
   duplicate and has to go.
3. Order counts: a piece belongs to the first room in `SPECS` that models
   it. Later rooms, and every indoor room nobody has modelled, take it.
   In a room with no spec, the known furniture stands and the rest of the
   drawing stays flat, laid over the floor as patches.
4. The proof is the same: `room ... 0 pixel(s) differ` for every room,
   reused pieces included.
5. A room that draws the floor below it (Stern's Shipyard 2F, its balcony
   over the workshop) names those rectangles `pit`: nothing found again
   stands there - the workshop's girder and submarine are 1F's, and stood at
   2F's level they would rise out of a painting of the floor below. The pit
   stays drawn.
6. A place under the open sky drawn with a room's tiles (the Sky Pillar's
   top, with its floors' rubble) is outdoors, and nothing is found again in
   an outdoor map unless a `furnish` spec names it: `{"name": ...,
   "furnish": LAYOUT}`. Its known pieces then stand as in a room nobody
   modelled, each lifted onto the terrace its cell lies on.

This way Pokemon Center 2F uses the 1F stools, May's house uses Brendan's
fridge, sink, TVs, cabinet and chair seats (on her pink rug), the lab with the table uses the whole lab minus the
table, Lavaridge uses the Center's counter and machines, and House2 uses
House1's glass case, plant and east chair seats. Reuse also covers some rooms nobody has
modelled yet (Lanette's house, the League, Steven's house...).

Details that apply to every piece:

- A card (plant) is textured only with its own pixels, never with the floor
  behind its pot.
- What a piece hides of a mark (a rug under a chair) is drawn under it,
  when the row reaches the same mark on both sides; otherwise the floor
  shows through. Not behind a card: that floor can be seen.
- A piece's side (`side`) samples its own pixels, not the fill that the
  wall behind uses to complete itself.

## Free-form objects (hedges, walls)

A spec with `components` does not describe a building but a set of metatiles
(Petalburg's hedges). Every connected run of those metatiles, in every layout
of that tileset, becomes its own model:

- The art comes only from the run's cells, and the ground is separated
  **pixel by pixel** (foliage and grass share a subtile on the hedge's flank).
- `Relief` reads it column by column: in each column the drawing shows the
  object's top and, at its south end, its front of `height` rows. The top goes
  at that height and the front is vertical, both projected, so the drawing is
  reproduced exactly. Flanks and back are dressed with a piece of the drawn
  front.
- Cells of its rectangle that are not part of the run (the surrounding house)
  are marked with height 255 and the console does not claim them.
- A run is only placed where it was found: a short one also appears inside
  every long one.

Rustboro's railings add three rules:

- A long run is cut into 4×4-cell blocks, one model per repeated block. A
  block carries on into the next one: its top runs on past its seam with
  `height` rows of the next block's drawing, and no front or back stands at
  the seam. Without this, a railing running down a column stood up as a
  slab every four cells.
- `upper`: the railing is drawn whole on the upper layer. Only that layer is
  modelled, and the map paints the bottom layer under it (the ground with
  its grass edges). Otherwise those edges rose as pale slivers.
- `flank`: a railing running down a column is drawn as a line (its top). Its
  long sides carry the bars of the railing that runs along a row (metatile
  2A7), gaps included, instead of the dark line projected. That band is
  appended below the art and is never read as drawing.
- The bars stand as one plane down the middle of the line, not one on each
  side: a box with bars on both faces read as a wall with windows. Either
  way the plane is edge-on at 45 degrees.
- No flank stands where a block goes on into the block east or west of it.
- The tile list must hold every variant of the railing: the same railing
  over grass or a building's shade is another metatile.
- `fill`: tiles that belong to the object only inside a run of its drawn
  tiles. The General tileset's curb frames a paved slab whose middle (05E)
  has no stone in it; Rustboro and Mauville pave their streets with that
  same tile, and as curb their roads stood up in 3-pixel blocks. A run made
  only of `fill` tiles is ground.

Shadows: the lighting casts a model from one height per cell. A cell the
solid covers less than FOOTPRINT_FULL/256 of (a railing's line, a hedge's
end) also carries its footprint, 16×16 bits, and casts only from those
pixels. As a box, a railing darkened its whole cell and cast a block. The
ground patches under a model are lit like the terrain, so a shadow falls
across them too; the model keeps the shading it was drawn with.

Texture pages are packed bottom-left on a skyline, not on shelves. The
pages of maps in view together must fit the 1 MiB VRAM block: the page of a
room next to Rustboro (512 KiB) must stay small, or crossing the door
leaves one of them waiting. So a long, thin piece (a side wall the room's
full length) is split.

A page is a power of two wide but only as tall as the rows it uses, in
whole tiles of 8: the GPU samples it as a texture the next power of two
tall, and the rows past the page are not stored (no face reads them).
They still take their VRAM (`ctr_voxel.c` PageBytes): given only the stored
rows, the texture ran into the next page, or past the block into another
surface, and an emulator's texture cache (Azahar) claims the texture's whole
range - a map's houses came out in one flat colour or in another page's art.
Each width is tried, tallest drawing first and largest
first, and the fewest texels win. Rounded up to 512×512, the Battle
Frontier's two halves took 512 KiB each, and no splitting could bring
either to 256 KiB: West's faces read about 120,000 texels and East's about
150,000, more than a 512×256 page holds. At their own height they take
512×352 and 512×384 in the file, but 512 KiB each in VRAM: 1 MiB
together, which is why the block is that size. `voxel_engine_view.py check`
adds up the pages of connected maps at their VRAM size.

## Projected surfaces: smooth shapes that stay exact

A face laid with the drawing projected (`u = x, v = z - y`, tag `~proj`) is
the drawing at 45 degrees wherever it stands, and the console tests alpha,
so a transparent texel cuts it. A round or thin thing then only has to
*cover* its outline at 45 degrees; it does not have to be cut to it column by
column, which is what left steps and fins on `HeightSolid` flanks:

- `ProjDome`: a smooth dome over an ellipse (Slateport's bush, 60 triangles;
  the market's fruit, a prop with `"shape": "dome"`, 60 for 231).
- `ProjLathe`: a turned thing from a (y, radius) profile on an elliptical
  plan (the harbour bollard, 130 for 160 with a fin; the market's urn, a
  prop with `"shape": "lathe"`, 88 for 227).
- `ProjHull`: a boat - outside, then a deck along its sheer, or open with
  its rim, inside, floor and boxes standing in it (the sailboats' hulls,
  now exact; the rowboat, 272 smooth triangles for 682 in steps).
- `ProjSpindle`: a thing turned about an axis lying along x from an (x,
  radius) profile on an elliptical section, its hidden half `~behind` (for
  `Grown`): Team Aqua's submarine in the Seafloor Cavern, its blunt round
  bow (a dome standing on the floor there had read as a lump; 428
  triangles with its cabin, periscope and fins, exact).
- `ProjCanopy`: a parasol's canopy, a shallow cone on a round plan closed
  underneath. The drawing's rings are flatter than deep, so a round rim
  stands past the drawing at the front; the rim's front half is lifted
  (`front`) until the outline is the drawn one and the plan stays round
  (Route 109's parasols: 70 triangles for 314, exact). Their shadow drawn
  on the sand is the ground's (`ground_rgb`): the sand lies plain under
  them and the console casts the canopy's own.
- `ProjSection`: a side outline (z, y) run across from x0 to x1, every face
  projected; the faces the view does not see read the grown band. A sun
  lounger's frame (seat, raised back, thin legs, open underneath: 68 for
  426), an air mattress with its pillow (44 for 256). A face the view
  grazes (`graze`) reads the grown band too: the drawing's rounded corners
  there were holes from the side.
- Cards: a thing that is thin in the drawing's own plane is one flat face:
  a sailboat's sails and mast (`SailCards`, the hull's `HeightSolid` told by
  `mask` that their pixels are not its own), an awning's or a stall's legs,
  the fan club's door posts.
- A thing resting on a face of the relief leans with it: spec `"lean"`
  (buildings.bin: vertexCount's bit 30) has the console place each of its
  points as the relief's, `lean` of its height further north
  (voxel_relief.h), so it stays against the face whatever the lean; never
  static. The caves' ladders (`cave_ladder`): the ladder the Cave tileset
  draws on the upper layer of a face's lowest cell and of the floor cell
  south of it, one plane (Fortree's `ProjPoly`) from its feet on the floor
  to its top on the face, the face's cell drawn without it (`relief_bare`)
  and its shadow left on the floor (`patch_cells`). One spec a colouring
  (`cave_ladder_spec`); each finds every copy in its tileset.

A thing of several parts (a canopy over its pole) gives
each part a band of its own pixels (`own_bands`, `offset` on the part), so
that a face no drawing shows never takes another part's colours; a band is
cut back to the drawing where the part's edge is drawn (the canopy to its
own pixels, the pole's round foot).

Fit the shape's parameters to the outline by search (`ortho_check` on a
grid of values: the smallest shape with no pixel missing). The game's camera
never turns (yaw 0, pitch 34-46), so what matters is how the shape reads from
the south, high or low; its far side is hardly seen.

What such a face shows from the game's camera is the drawing as the 45-degree
view saw it at that place: right where the face stands where the drawing's
thing stands, a ghost where it does not. A wall that paints what stands in
front of it (a post, a porch) needs a skin of its own wall over that part
(the fan club's `Canopy`).

## Fortree: houses in the treetops

`scripts/voxel_fortree.py`. Fortree's houses stand on decks over the wood,
joined by plank bridges, a ladder down from each deck. The cartridge walks
the decks and bridges at elevation 4 and the ground at 3; under the
southern bridge (x 30-33, row 14) the path is elevation 15, walked over and
under. As with the Seaside Cycling Road, the decks are models and the deck
table (VXB8) lifts whoever walks on them; `voxel_fortree.deck_table()` adds
Fortree's cells to `voxel_bridge`'s.

- **Height from the drawing**: a ladder is drawn from the deck's front edge
  (row 80) to its foot on the path (row 108), so the decks stand
  `DECK` = 28 px over the floor. Every part is built at its drawn rows and
  lifted by `DECK` (`vb.Lifted`: `v = Z - Y` does not change), so the house
  is its drawing at 45 degrees. A ladder cell's deck entry rises 16 px a
  cell: climbing, the player stays at the ladder's foot in the world.
- **The hut** is modelled like any house: walls on a plan with its front
  corners cut at 45 degrees (the slanting walls beside the door), on a
  3-px deck slab whose front edge is drawn rows 80-82.
- **The roof of fronds** (`LeafRoof`) is a frustum with one pitch all round
  (`inset_plan`). The front and its cut corners take the drawing projected,
  its outline cutting the fronds' tips. The sides and the back take the
  front's own fronds row for row at the same height (the faces share its
  pitch, so the density holds); the top takes the drawing on from the
  front's top edge, mirrored there, so the fronds run on without a seam.
  Never a texture of their own or another part of the drawing: those did
  not match the front.
- **Bridges**: a 2-px slab under each drawn plank (found by its colours,
  `plank_runs`), the gaps open, the two ropes a strip at the planks'
  height. The planks a deck's end cell draws are the house's.
- **Under them** is the wood: the cells the houses, decks and bridges are
  drawn on are small trees (`voxel_tree.c FortreeWood`), whose crowns
  (23 px) stand under the deck (25 px). Where a cell is both, the deck
  casts the shadow (`voxel_lighting.c`).
- **The palms** are cards like the General's trees (leaning back 50
  degrees from their foot), but cut out of the map's own drawing, so they
  live in this file (game data) and not in `trees.rgba5551`, which ships
  with the engine and holds original art only. The card is as long as makes
  it the drawing projected, so it is exact at 45 degrees; the trunk's
  lowest cell is drawn from its lower layer, without the crown of the small
  tree in front (that one stands as a tree of its own).
- `owned` specs stand only where `repeat_at` says: the house at (10, 11) is
  the one at (8, 1), and the palms repeat at (28, 6), (14, 16) and (27, 17).

## Sootopolis: houses, walls and the Cave of Origin

Everything in the crater is the white stone of `voxel_building_specs.py`;
the rock drawn round it (`SOOTOPOLIS_ROCK`) is the map's, laid back as
patches. The terraces are the user's hand marks (`relief_fixes.json`).

- **Spire houses** (`spire_parts`): the octagonal base and its pyramid. The
  window, door (diamond) and gate fronts are three specs over the same
  shape. The gated one's pillars stand on the front (drawn a row lower,
  z 80) and its gate 4 back between them under the lintel, on a threshold.
  It has no plain stretch of front to dress its sides with, so it reads the
  windowed house's (`sootopolis_spire_gate`: a band appended to its texture).
- **Flat-roofed houses** (`sootopolis_flat_house`): a block 33 high with the
  skylight on a raised slab 4 high (its front is the band drawn under the
  panels). The gated one is set back to z 60 and its porch stands out in two
  steps, the bay with the gate flush with the roof. A plinth runs along the
  foot.
- **Walls** (`sootopolis_wall`, a `components` spec): a 4-row top over 8 rows
  of front, read column by column, cut into 4x4 blocks, each one terrace
  level, so each stands on its own ground. The wall's ends drawn down the
  face beside a flight of stairs (262, 263) are not part of it: a face is
  upright, and an exact wall on it could not stand on the ground at its foot,
  so they stay painted and the wall above ends at the terrace's edge.
- **The Cave of Origin's doorway** (`cave_origin`): an open frame out of the
  cliff's top over the plaza, on two legs. The lintel lies along the cliff's
  top; two beams run out from its ends, their tops 25 up (drawn down to the
  crossbar in the shade of a top, not of a front); the crossbar is the
  frame's front beam, not a sill on the ground, and the two legs stand under
  its corners (drawn below it in the shade of a front). Under the frame the
  plaza runs on to the cliff. It owns the plaza's cells only (`owned`), so the
  cliff's two rows keep their relief and the mouth stays the cliff's drawing;
  an owned spec stands only in its own layout, so the legends' battle has
  its twin (`cave_origin_legends`). The posts before it (`sootopolis_posts`)
  are boxes 8 high, two to a cell.
- **The cliff behind the houses** (`relief_bare`): every house is drawn
  against the terrace behind it, its roof's or spire's top rows on the upper
  layer over that terrace's face (the lower layer is the face's rock), where
  the solid stands on nothing. Laid flat as a model's cells, the cliff had a
  notch either side of the house; given back to the relief with their whole
  drawing, the roof was painted a second time, flat, on the face behind the
  house. With `relief_bare` those cells stay the model's with height 0 and
  the quarters of their upper layer that draw something (`bare_quarters`);
  the console keeps the relief there (`VoxelBuildings_BareVariant`) and draws
  it with the ground variant of the cell's metatile less those quarters: the
  rock face goes on behind the house, and the house stands once. Verdanturf's
  battle tent uses it too: its top row is the foot of the cliff behind it.
  Only where the terraces are marked by hand: on the Pokemon Center and the
  Mart the relief, read off the drawing, made Lilycove's cliff stand over
  the Center's roof, so they keep their whole rectangle.

## Finding faults: voxel_defect_scan.py

The proofs only see the 45-degree view; every face it does not see is
invented, and that is where the faults are. `scripts/voxel_defect_scan.py
LAYOUT` measures every triangle of every model placed in a layout and
flags, from the game's camera, texels smeared along a face (`stretch`), the
ground round a model painted on an upright face (`ground`), faces seen
through (`holes`), shapes built in stair steps (`steps`) and thin parts
built as boxes (`thin`). It writes a report per model and tag, and renders
views with every flagged face tinted (`--view name:cx,cz,pitch,yaw,dist`).
Run it on a town after modelling it, then look at what it tints; then
`voxel_engine_view.py view` shows the same place as the console builds it.

A room's pieces are judged further by what `interior_specs` knows of them
(the spec's `lint`, never exported: which pixels are each piece's, what it
stands on, the stretch its sides are dressed with):

- `stripes`: a side tile that changes colour column after column, a barcode
  once laid along the side (the television's 2-px side, the chairs' backs);
- `copied`: a side tile carrying the front's drawing - an outline line
  across it a pixel or two thick, clear of its rims, or down it: the
  drawers seen again on a desk's end, a fridge's door split on its side;
- `foreign`: hidden faces (sides, backs, depth behind the drawing) reading
  what is not the piece's own - the room round it, empty texels (fins);
- `dark`: sides mostly of one colour far darker than the piece, its outline
  stretched (pieces not `solid`: their sides are the drawn end column);
- `under`: the floor, the rug or the shadow under a table in the front's
  four lowest rows, a wall down to the floor - its sides tinted with its
  front (a tablecloth hanging to the floor all round). Only where the
  floor reaches in from round it: a sink's doors painted in the planks'
  colours inside their outline are its doors;
- `bleed`: a piece standing on another (`base`) carrying its support's
  colours, the desk's top stood up on a book (`leave` them) - from where
  the support's own pixels run on into it, not a computer's grey line that
  the desk's edge happens to share;
- `cut`: a support with holes in its top where what stands on it took its
  pixels (unless it `fill`s what it hides, as the Centers' counter does);
- `backdrop`: a piece carrying the room round it - the wall seen behind a
  computer's corners, which at 45 degrees lies on the wall and from the
  game's camera on the computer's top, laid back to the wall with it (a
  ghost of its outline floating there). The colours that are more the
  room's walls and floor than the piece's, reached from where the room
  runs on into it in the same colour, not the ones its body is made of (a
  white cupboard is not the wall's trim, a tap's white spoke beside the
  baseboard seen through it is the tap's);
- `flat`: no depth at all, a paper plane (a chair's back drawn as tall as
  its rows); `card_bg`: a plant's card carrying the wall or the floor;
  `floating`: lifted onto nothing.

Cards are exempt from `holes` (their gaps are the leaves'), and a room's
walls from `ground` (a plaster can be the floor's own colour).
A fault that is so only by how the piece is drawn - a sink's doors painted
in the planks' colours, inside its outline - goes in
`assets/voxel/interior_lint_allow.toml` with its reason (`[allow.<piece>]`,
`<kind> = "reason"`), never a weaker rule: `--verify` and the scan list it
and do not count it, in every room the piece stands in. Its `finished` list
is the rooms approved on the console, whose lint is to stay at 0.
`--console [--pitches 34,40,46]` renders the layout from the game's follow
camera (yaw 0, the player's pitches, `AdaptDistance`'s distance) at six
places, and `--only room_a,room_b` builds only those models (May's house
stands Brendan's television: both). The cases are proved on synthetic pieces
by `tests/voxel_interior_lint_test.py` (in `make verify`). Littleroot's six
rooms are where they were found, and what they were calibrated on.

What `interior_specs` builds against those faults
(`tests/voxel_interior_parts_test.py`):

- a piece's pixels are what its outline closes in (`outline_trim`): what
  its support has past it both along the row and down the column is the
  support's (the desk's border down a computer's side), and what lies
  beside or below it in a colour its body has nowhere is the floor's (a
  box's shadow down its side);
- its sides are the casing its front shows at its ends (`plain_side`: a
  bookcase's frame, not its books), outlined only where the front is;
- on legs (`leg_split`), its top ends at the first row of its front that
  no longer runs its whole width; below, column by column (`table_plan`),
  posts up to `POST_WIDTH` pixels, as deep as they are wide and dressed
  with their own front; pedestals and an apron as deep as the top; back
  posts where the top hides them at 45 degrees. The top's side is what its
  front shows under the same colour of its edge (`slab_side`: a
  tablecloth's hem in the middle, the wood at its corners);
- a top `against` a wall that is drawn deeper than the floor in front of it
  lies flat to the wall's face: the rows behind it are the wall's to hide,
  at 45 degrees too (`behind_wall`, skipped and counted by the proofs);
- what is drawn no deeper than its front, or a single row of outline more
  (a chair's back, a bed's head board), is two pixels deep, not a plane
  (`is_flat`);
- `through`: what the room is seen through (a tap's spokes, a bed's open
  head frame) leaves its `leave` colours inside its outline too, as holes,
  and its back is its front again, holes and all (`Relief(see_through)`),
  so it is seen through from behind as from before;
- `round="dome"`: a round lid (the lab machine's glass dome) is a smooth
  cap, its drawing projected on it (`ProjDome`), fitted so its 45-degree
  view covers every pixel it owns (`dome_fit`), not its drawing pushed back
  into a hood.

Something lying on another piece is as tall as its edge, not its drawing:
an open book on a desk is a pixel thick, its pages its top.

Someone the game stands on a piece (Mossdeep's leaders on their sofa, in
cells the collision keeps the player off) stands on its top: the piece says
`stand=True`, and the deck table (VXB decks, as for the bridges) lifts
whoever is in its cells `base + height` px, wherever the piece stands.

## Finding faults: the map against its drawing

`scripts/voxel_engine_view.py gba LAYOUT OUT.png` draws the scene the console
builds (its own C over romfs/voxel/*.bin) in the GBA's projection, a texel a
pixel, unlit, and compares it with the map's drawing, at the console's 5 bits
a channel. Every model is proved alone; this proves what the map does round
them. Each differing pixel is told by what shows there: a hole (nothing), the
ground (the terrain's atlas: a patch or a ground laid wrong) or a model (its
real depth past its drawing, a lifted roof - or a model out of place). Cells
with trees are left out. What it found in Slateport, and the spec keys that
fixed it:

- `ground_fixed`: the ground under a placement was the commonest walkable
  metatile round it, which put a pier under boats moored by it, the path
  under the battle tent and the sea under two bollards (it is now chosen by
  what the model's cells show: see the ground under the models). `True`
  takes the spec's own ground, a dict `{layout: metatile}` one for a map.
- `patch_own`, `patch_cells`, `keep`: what the drawing paints in a model's
  cells that no part of the model draws (the lawn and a house's shadow
  either side of its facade, a curb's lawn, a path's edge in the fan club's
  last row) is lost unless it is the map's: `keep` leaves only the model's
  own pixels, and the patches lay the rest as the map paints it.
- `clip_art`: projected shapes (ProjDome, ProjLathe, ProjHull, ProjSpindle, cards) standing
  past their drawing read, on the console, the next model's texels on the
  page; the generator cuts them to the drawing's opaque box.
- `voxel_cells.NOT_POSTS`: a blocked cell open on three sides with no sign
  event is taken for a post and stands up as a sign. Slateport's curb ends,
  a bollard and the market's goods were; they are listed as never posts.

## Finding faults: the ground under the models

The GBA's view sees none of the ground the console lays under a model, and the
game's camera does: a patch lies a hair over it, so a line a pixel wide of
whatever is under it shows along the patch's edges, and a lifted roof shows the
floor beneath. `scripts/voxel_engine_view.py under LAYOUT` looks from a game
camera every few cells and matches every pixel of a model's cell's terrain it
sees against the drawing round that point; a colour the drawing has nowhere
near counts against the cell. The floor the drawing hides (a stall's, under its
roof) counts too, so the list is read by eye. In Slateport it found the sea
under the harbour's curbs and under the market's west fence, and grass under
the market's gate where the path runs on beneath it:

- the ring's commonest metatile is never water for a model that stands on
  land (no water among its spec's grounds, as a boat's has): the sea along a
  pier, the rocky edge along a shore, were the commonest round a curb or a
  fence run.
- `ground_fixed` gives the spec's own ground only in a map that paints that
  metatile somewhere: the console's atlas holds only the metatiles its maps
  use. The grey fence (General) takes its own bottom layer, the same in
  every one of its metatiles and drawn whole by the grass 0x001 (0x004 has the
  same bottom layer and flowers over it); Slateport's curbs the pier's bricks.
- `cell_ground_at`: `cell_ground` for one placement, `{(layout, x, y): {(i,
  j): metatile}}`, laid as patches (the market's gate over its path, in the
  shade its row of posts draws).

`voxel_engine_view.py view` (and voxel_relief_lines' renders) interpolate
each vertex's shade across its triangle, as the console's GPU interpolates the
vertex colour; with one shade a triangle, a cast shadow was a dark block on
the paving and a bollard's cell a light square, neither of them on the
console.

### The ground chosen, and what the generator reports

The console lays one ground metatile under every cell a placement owns, and
the first placement that owns a cell lays it there (`ModelCell`). The
generator chooses it (`placement_ground`) from the metatiles the map paints
round the placement (not water, for what stands on land) and the spec's own
grounds the map paints, kept to those the map lays beside themselves across
and down if any (a material that tiles, not a path's grassy edge, which would
stripe the floor):

1. the one that draws most of what the map shows where the model's cells
   have no patch, the model draws nothing and no face of it stands in front
   in the GBA's projection: there the ground shows whole, in the GBA's view
   too (the grass under a fence's bars, not the tall grass round it);
2. then what the game's camera sees of it: the patches' edge pixels it draws
   as the map does (the grass between a curb's slabs) and the ground round
   the model, 16 pixels of edge for each cell of it.

`ground_fixed` still overrides it (in a map that paints that metatile). Then
the generator prints, for each placement, the cells its ground still is not:

    ground: battle_factory in LAYOUT_... at 4,30 on 0x170: 0,8 bare 128 (0x05d), ...

- `bare N`: N pixels (24 or more) where the ground shows and the map draws
  something else. `gba` sees them. A cell of another material than the rest
  (the ship's bottom row on the shallows' edge) wants `patch_cells`; a
  model on two materials, the one its front shows (`ground_fixed`: the Battle
  Factory's platform, not the sea of its back corners). A drawn shadow (a
  stall's darker paving) is left: the console casts its own. One drawn
  in colours the thing never has (a parasol's on the sand) is cleared from
  its drawing (`ground_rgb`), so that no part models it.
- `patched N`: most of the patch's pixels, N of them, colours the ground has
  none of. The patch hides the ground in the GBA's view; the game's camera
  sees a line of it along the patch's edges (`under`): `ground_fixed` to the
  patch's material (the curbs' brick).

What neither sees: the floor a lifted roof hides in the drawing (the path on
under the market's gate). `under` finds it; `cell_ground_at` lays the floor
that runs on under it.

### Voxelizing a town: the ground

1. Generate (`--output`) and read the `ground:` lines of the town.
2. `voxel_engine_view.py gba LAYOUT OUT.png`: every `ground` cell is a bare
   cell of the report, or a patch wrong.
3. `voxel_engine_view.py under LAYOUT --out PREFIX`: PREFIX_under.png tints
   red the cells whose ground the game's camera sees against a drawing of
   other colours. Look at the strongest with `view` before fixing: under a
   stall's roof the paving is right, though the drawing shows its goods.
4. Fix with the spec keys above, regenerate, and compare `gba` and `under`
   before and after on every map whose grounds changed: a spec reaches every
   copy of its drawing in Hoenn.

Measured when the choice came in (2026-10-12), against the commonest metatile
round each placement: 129 placements in 29 maps changed. In the GBA's view
the Battle Frontier East went from 17 082 px of ground unlike its drawing to
7 476, Route 108 from 1 553 to 330, Lilycove from 5 251 to 4 429, and no map
got worse (four cells did: two in Lavaridge by 24 px, two in Route 109 by
8). In the game's camera (`under`) the Frontier East went from 317 410 px to
244 656, Route 108 from 12 196 to 979, Rustboro from 21 527 to 14 798, Route
121 from 6 492 to 3 168; Faraway Island lost 285 px (a curb's corner on the
snow it rims), Verdanturf 108, Mt Chimney 28, Southern Island 6, Slateport 1.

## Animated texels (Rustboro's fountain)

A model's texture is baked from the drawing as it stands, so a tile the game
animates (the fountain's jet, two frames every 8 frames) would stay still. A
`parts_art` spec may return a third value, `live`: texels of its texture
that show a pixel of the drawing as the game draws it at the moment, clear
where that pixel is `bg`. The generator resolves each to its upper-layer
tile, pixel and palette, proves that composing them from the tilesets'
tiles gives the texture, and writes them after the pages (the "ANIM" table:
runs of whole 8x8 blocks of a page). The console recomposes a run from BG
VRAM whenever the game writes one of its tiles, on the current map, and has
the GPU copy it over the page (`VoxelBuildings_ComposeAnimRun`,
`AnimateBuildings`).

The fountain keeps the jet out of the drawing it is laid with (what lies
behind it, read off the two frames) and draws it on a card from a band of
its own, so that nothing of either frame is left painted on the pool. The
frames are read from their `.4bpp` (`FOUNTAIN_ANIM`), which the release
builder rebuilds from the ROM (`tools/vtree_manifest.py ANIM_FRAMES`).
`tests/voxel_building_anim_test.py` renders the exported fountain at each
frame against the drawing.

## Memory

The shared texture lives in VRAM (uploaded through the atlas staging buffer,
so at most 512×256). The generator fails if it is exceeded.

## Cost on Old 3DS

Littleroot house: 614 triangles (1,842 vertices, 43 KiB). Shared texture
256×128 (64 KiB of linear memory) for every model.
