# Ruby board art and animation

Use the [3D Pokémon tracker](POKEMON_3D.md) to check existing assets and record egg, capture and Pokédex coverage by species.

Use the egg cave, the ramp prize and the four playable balls as references.
Check new work at gameplay scale first. The default desktop camera has a
42° pitch and 100% zoom. Compare a second view at 25° to expose floating
feet, open seams and artwork that only lines up at one angle.

## Silhouette and materials

- Preserve the sprite's footprint, facing and resting point in board pixels.
  Place the model on the actual ramp or playfield height. Keep the collision
  map, scoring and movement in the game code.
- Use broad shapes, clean colour regions and small bevels. For stone, vary
  the facets and shade the recesses. Keep the shadow in contact with the
  base. Reserve strong emission for active game states.
- Share `ToonShade` in `shaders/toon.glsl`. It blends cool shadow fill
  into two bands of key light. Use the same key direction as
  `shaders/pokemon.frag`. Preserve the narrow transitions to limit shimmer.
  Leave highlights and shadows to the renderer when painting albedo.
- Use the existing expanded silhouette in `pokemon.vert` and
  `pokemon.frag` with navy ink (RGB 9, 17, 60). Start around 0.4–0.5
  board pixels and check for doubled seams. The outline only tests depth.
  The opaque geometry writes depth and casts the shadow.
- Separate a runway, its inner wall, green lip and glint into continuous
  spans in `3ds_port/tools/board/blender/build_model.py`. Use a swatch
  per span. Projecting the original pixel strip across a bend creates
  broken highlights. Check end caps, the Y junction and both levels by
  Sharpedo. Preserve the live insert artwork on the floor.
- Use local coordinates for ball markings so the design turns with the
  latch. Keep the white cup and recessed dark band readable on every
  upgrade. The Great Ball has red ribs on blue, the Ultra Ball yellow
  stripes on black, and the Master Ball pink panels and a white M on purple.

## Finding the source assets

All shell commands below run from the repository root. Unless a path starts
with a top-level directory, file references in this guide are relative to
`switch_port/`. The method works in any checkout containing these sources.

The models come from a local clone of the models' repository (`MODELS.md`
names it). Standard models are in `models/opt/regular/<number>.glb`. Other
forms have sibling directories under `models/opt/`. Check the actual filename
and form before importing. Existing models build from the tracked copies
without the clone.

That folder's textures are lossy WebP, often a few kilobytes and visibly
blocky. The tracked copies keep every other byte of the library's file but
take their pictures, losslessly, from the files those were optimised from:
`models/glb/regular/<number>.glb` in the same author's earlier repository
([`models_textures.py`](scripts/models_textures.py) names it and its commit).
After copying a new model and adding its row to the tracker, run it with
both folders; it checks that each picture is the same as the library's and
keeps the library's where none matches:

```sh
python3 switch_port/scripts/models_textures.py LIBRARY/models/opt/regular ORIGINALS/models/glb/regular
```

| Source in regular | Tracked copy in assets | Implementation reference |
| --- | --- | --- |
| 25.glb | pikachu.glb | Saver poses, facial details |
| 152.glb | chikorita.glb | Planted feet and swinging leaf |
| 155.glb | cyndaquil.glb | Flame mesh and cave entry |
| 170.glb | chinchou.glb | Named Pond in the packer, antenna arcs and electric hit |
| 172.glb | pichu.glb | Four-paw gait and smaller scale |
| 252.glb | treecko.glb | Shoulder and tail pivots with a separate eye sheet |
| 255.glb | torchic.glb | Weighted head motion and separate open and closed beaks |
| 261.glb | poochyena.glb | Poses baked from the rig and an expression sheet joined across its seam |
| 263.glb | zigzagoon.glb | Mirrored Ruby side bumpers using the Linoone groups |
| 266.glb | silcoon.glb | Rigid poses and only the used cells of the eye sheet |
| 268.glb | cascoon.glb | Silcoon's poses with its own scale and tint |
| 270.glb | lotad.glb | Pond transition and repeating texture coordinates |
| 274.glb | nuzleaf.glb | Ramp height and hit reaction |
| 296.glb | makuhita.glb | Two punch directions |
| 316.glb | gulpin.glb | Stacked instances with separate poses |
| 319.glb | sharpedo.glb | Animated jaw |
| 320.glb | wailmer.glb | Weighted flippers and jaw with a wrapped face texture |
| 325.glb | spoink.glb | Spring compression tied to launcher travel |

For example, verify the tracked copies (each is the library's file but for
its textures) and inspect a source without modifying it. Substitute the next
species' number to inspect it.

```sh
library=path/to/the/clone/models/opt/regular
python3 switch_port/scripts/models_credits.py --check --library "$library"
python3 - "$library/170.glb" <<'PY'
import json, struct, sys
from pathlib import Path
data = Path(sys.argv[1]).read_bytes()
size = struct.unpack_from("<I", data, 12)[0]
doc = json.loads(data[20:20 + size])
print("Extensions", doc.get("extensionsUsed", []))
for mesh in doc["meshes"]:
    for part in mesh["primitives"]:
        pos = doc["accessors"][part["attributes"]["POSITION"]]
        print(mesh.get("name"), part.get("material"), pos.get("min"), pos.get("max"))
print("Skins", len(doc.get("skins", [])), "Clips", len(doc.get("animations", [])))
PY
```

## Wild encounters

Wild encounters without a hand-made actor use the generic catch path on
both boards. Copy the GLB unchanged (but for its textures, as above) to `assets/catch/<name>.glb`, where the
name is the species constant in lowercase (`duskull` for `SPECIES_DUSKULL`),
and add `assets/catch/<name>.json`, empty (`{}`) or with overrides.
[catch_models.py](scripts/catch_models.py) bakes the idle and hit poses
into `build/models/catch/<name>.bin` with its own RGB565 texture. It
reads plain and Draco primitives, node transforms and skins, and fits the
size and foot to the original catch sprite. The renderer loads only the
species on the board (`LoadCatchModel` in `src/nx_table.c`). It shares the
outline, shadows, beam palette and material with the
hand-made actors. Species without a model keep their sprite.

| Key | Effect |
| --- | --- |
| `idle`, `hit` | `bends` (joint name without its prefix and suffix: `[[x, y, z], angle]` in mesh axes), `arms` (lowers level arms), `tilt`, `roll`, `yaw`, `squash` and `fold` (`[reach, amount, droop]`: folds wings or fins past that share of the half width in towards the body), replacing the defaults |
| `face` | expression sheets: `[{"part": N, "grid": [cols, rows], "idle": [c, r], "hit": [c, r]}, ...]`, the cells shown at rest and on the hit, as the sprite's frames 0 and 2 (eyes shut, mouth open...) |
| `shut` | parts (eyes modelled as balls) flattened shut on the hit |
| `size`, `spread`, `foot`, `lift` | scale relative to the sprite fit, how much wider than the sprite it may be (1.25), foot offset in board pixels, height above the floor |
| `skip`, `cut`, `paint` | primitives to leave out (index in scene order), UV rectangles to drop (`[part, u0, v0, u1, v1]`), flat colours for untextured parts (`{"part": [r, g, b]}`) |
| `tint` | material colour towards the sprite's palette |
| `dim_tint` | colour scale of the shaded palette the game puts on as the ball starts taking the Pokémon in (`gCatchSpritePalettes[2]`); measured from the sprite by default |
| `texture` | longest side of the body texture (512 by default; the other parts get half) |
| `fit` | scores of the last pose fit (rest, hit); informative only |
| `hold` | bends the pose fit keeps fixed and adds to both poses (arms lowered, whiskers hanging), for limbs the silhouette alone leaves wrong |
| `facing`, `tilt` (top level) | for the pose fit: the yaw that turns the model's front to the camera when it is not +Z, and a `[min, max]` tilt range |

The poses come from the sprite.
[fit_catch_pose.py](scripts/fit_catch_pose.py) searches the model's turn,
tilt and roll, and the rotations of the bones that carry most of its skin,
until its silhouette and the layout of its colours from the table camera
match frame 0 (rest) and then frame 2 (hit). Unrigged models fold and
squash instead. It writes `idle` and `hit` and keeps every other key,
so a pose set by hand after a fit (Wobbuffet's `fold`, Castform's `hit`)
is lost on the next fit of that species:

```bash
python3 switch_port/scripts/fit_catch_pose.py NAME switch_port/build/host/read_model --preview /tmp/NAME.png
```

A silhouette says little about a gesture: the fit leaves hands open, eyes
on the wrong side and magnets level. It is only a first draft; every pose
is then set by hand with [pose_catch.py](scripts/pose_catch.py), compared
with the sprite, and marked `"posed": true` so that the fit leaves it alone:

```bash
python3 scripts/pose_catch.py info NAME           # parts, loose pieces, bones
python3 scripts/pose_catch.py show NAME OUT.png   # sprite | model, both poses, and three more views
python3 scripts/pose_catch.py game NAME OUT.png   # the same from the game, without touching the build
```

A posed model starts from the GLB as it comes (no default arms, tilt or
nod). Within `idle` and `hit`, besides `tilt`, `yaw`, `roll` and `squash`:

| Key | Meaning |
|---|---|
| `bends` | `{joint: [x, y, z]}` degrees about the mesh's axes, or `{"aim": [x, y, z], "to": child, "twist": degrees}` to point a bone in a direction whatever its parents do |
| `moves` | turns, scales and shifts pieces of any model, with or without bones: choose by `part`, `island`, `box` or `capsule` (with `soft` edges), about a `pivot`; `mirror` repeats it on the other side |
| `hide` | parts, or `[part, island...]`, shrunk to a point (pupils behind shut lids) |
| `slide`, `lift` | the pose's place in board pixels, sideways and above the floor |

And for the whole model, `draw` paints lids, brows or mouths on a part's
picture for the rest, the hit or both, `tints` colours single parts and
`triangles` limits single parts, `loose` parts (Koffing's smoke) do not count
for the size and the place, and `round` makes discs of a part's flat squares (Anorith's eyes). Closed pieces
that a model has inside out (Registeel's left arm) are turned round on load.

The preview shows each sprite frame beside the fitted pose. The renderer
eases between the poses as the tile changes, quickly into the hit and
slowly back, by way of a third pose that
[mid_pose.py](scripts/mid_pose.py) bakes halfway: each triangle makes half
of its own turn, so that an arm that swings up keeps its length instead of
shrinking through the body. Nothing has to be set for it; look at the motion
when a pose turns a part by more than about 90 degrees. The hit keeps the normal colours, as the sprite does: the red
palette is the beam's and the shaded one the start of the capture's. To see
the two idle frames alternate (1 in 25 games), preview with `IDLE_VARIANT=1`.

Preview with `sh switch_port/scripts/ruby_actor_preview.sh catchid<game ID>`,
and add `BOARD=sapphire` for the Sapphire board.

### The Game Boy's wild encounters

A Pokémon of the Game Boy's tables that Ruby and Sapphire have as a wild
encounter keeps that figure (`CatchSpecies` in `bridge/nx_board_bridge.c`).
The others have only `assets/gb_catch/NAME.json`, their two poses:
[gb_catch_models.py](scripts/gb_catch_models.py) puts them on the Pokédex's
model, with everything mended there, and its header says the keys, which are a
card's. The entry is as the others', `catch/1000` + National − 1, so
`catch/N` with N from 1000 on is what only those tables need. `box` is where the
sprite's drawing sits, written with the player's ROM
(`PINBALL_GB_ROM=FILE gb_catch_models.py --measure NAME`), so that the build
does not need it. Pose beside the sprite with:

```bash
PINBALL_GB_ROM=FILE python3 scripts/pose_gb_catch.py show NAME OUT.png
```

On those tables the debug action `catchid` takes the National number minus 1.

## Adding a Pokémon

1. **Capture a reference.** Find the sprite group in
   `include/constants/sprite_groups.h` at the repository root. Trace its
   animation in the game's `src/` and find the corresponding tile art in
   `graphics/stage/`. Capture the resting pose, hit, recovery and hidden
   frames with `pokemon_3d 0`. Record the ground contact, facing, sprite
   bounds, frame durations and which effects use separate tiles. A sprite
   may be mirrored, reused across several actors or parked offscreen.
2. **Bring in one source.** Copy the selected GLB unchanged to
   `switch_port/assets/<lowercase-name>.glb`, and give it its lossless
   textures ([above](#finding-the-source-assets)). Inspect its mesh groups,
   orientation, units and transparency. Blender is useful for inspecting a
   copy when its importer supports the file. The build reads the original
   GLB directly. A Blender re-export can change the compression, material
   order, axes or skin weights expected by the packer.
3. **Pack geometry and textures.** Every model goes into `models.pack`, one
   file for all the platforms that is not part of the program
   ([`models_pack.py`](scripts/models_pack.py) has its format,
   [`nx_models.c`](src/nx_models.c) reads it): nothing of the ROM may be in
   it. What only the Game Boy's tables use goes into `models-gb.pack` instead,
   which nothing may depend on: whoever lacks their ROM never has it (`GB_BOSS_NAMES`
   and `GB_PACK_ENTRIES` in `switch_port/Makefile`). For one that is always on a main board, add its name to `SET_SRCS` in
   `switch_port/Makefile` and to `NX_SET_*` (`include/nx_table_models.h`,
   with its name in `NxSetModel_Load`), and in `scripts/ruby_models.py` a
   matching `pack_to()` call in `models()`; the GLBs are passed by position, the decoder
   last (`sys.argv[-1]`). The C++17 helper `scripts/read_model.cpp` uses libdraco.
   Python needs Pillow with WebP support. The current reader expects
   embedded Draco primitives and WebP base-colour textures. Inspect
   missing extensions before changing the reader.
4. **Lay out the atlas.** Supply one rectangle per included primitive
   in mesh order. Check every slot and the procedural decals written
   with `atlas.paste()`. The RGB565 atlas is 1024 × 1024.
   `RUBY_MON_ATLAS_HEIGHT` is its height for vertical UV offsets. The
   sprites' few pieces are put on it when the game starts (`LoadRubySheets`).
   If the width changes, update the texture creation and horizontal UVs
   in `src/nx_table.c` together. Composite transparent eye decals before
   packing. Convert positions and normals together. Test repeating UVs
   and check that eyes, mouth and markings survive mipmapping at play size.
5. **Read the game state.** Add an actor ID in `include/nx_table.h`.
   In `bridge/nx_board_bridge.c`, follow `FillActors`, `RubySupport`
   and `RubyTilePose`. Check the group's inclusion and visibility filters.
   Use the displayed tile when an animation timer advances after the tile
   upload. For shared groups, see `FillPondActors`. Pass the pose and
   support to the renderer through the bridge. Preserve the gameplay code.
6. **Build and place poses.** In `src/nx_table.c`, reserve mesh indices
   in the `MON_*` enum, check range tests and the simultaneous actor limit
   `MON_LIMIT`. Follow `BuildRubyMons` and `BuildSideMon`. Bake the few
   sprite poses once. Use `Bend` around a joint for a local motion or the
   Pichu skin weights for a gait. Pikachu uses four samples of the GLB's
   Impactrueno clip. See `pikachu_pose` for the joint hierarchy and inverse
   bind matrices. Keep the body and facial decals on the same skeleton.
   For continuous travel, interpolate from the game's timer.
   Use `PlaceSideMons`, `PlaceMon` or the pond path in `BuildActorQuads`
   for placement. Check the floor, raised guide or ramp height and apply
   camera shake once. Preserve contact when tilting the head or body.
7. **Keep both render paths.** Draw the replacement only when enabled
   and available. Skip the corresponding sprite only after handling it.
   Preserve unrelated overlays, the original sprite fallback and the
   same pose in shadow and colour passes. Verify the attack and recovery
   with both settings before committing. See the material rules below.

## The bonus boards' Pokémon

Kecleon, Duskull, Dusclops, Kyogre, Groudon, Rayquaza, Spheal, Sealeo, Whiscash
and Pelipper are not on the board's Blender model: each is a mesh per frame of
its sprite, made from `assets/boss/NAME.glb` and posed by `assets/boss/NAME.json`.

- `scripts/boss_models.py` documents the JSON (rig, poses, frames, painted
  skin) and packs it into `build/models/boss/NAME.bin`; the Makefile takes every
  JSON of the folder. `include/nx_boss_models.h` is the format.
- `src/nx_boss.h` (part of `nx_table.c`) eases from the pose on show to the
  frame's over the time the game gives that frame. Turns of the whole body
  (`yaw`, `tilt`, `roll`) are turned, not mixed. Pictures on the skin (eyes)
  change at once.
- `bridge/nx_boss_bridge.h` reads the game's state: frame, place, palette
  (a tint and a flash), fading and height. It takes the sprites off the table
  but for what is not the Pokémon in them: `sBossEffects` says, frame by frame,
  which pixels stay (splashes, stars). Its clock is
  `systemFrameCount`: the field's stops when the stage is won.
- What a Pokémon holds is a part of its model (`extra`): Kecleon's flag hangs
  from a bone in the middle of its curled tail, so it follows it between frames.
- The ball saver's Latios (Ruby) and Latias (Sapphire) use the same machinery:
  `FillBallSaver` places them and lifts the ball into their hands.
- `pokemon_3d 0` or a missing model shows the sprites, as before.

To pose one, `python3 scripts/pose_boss.py` with `info`, `bones`, `sprites` and
`sheet` to know the model, `show NAME OUT.png 0-5` for each frame beside its
sprite, `between NAME OUT.png 3 4` for the way between two, and `game NAME
OUT.png FIRST STEP LAST` for the game itself over the GBA's picture.
`PINBALL_DEBUG` enters a board and forces its moments (`kyogre`, `dusclopsnow`,
`bossbeaten`, `bosstaken`, `ballsaved`...; the list is in `nx_game_bridge.c`).

## The egg hatchlings

What comes out of the egg is drawn with the bosses' machinery: one mesh per frame
of its sprite (`graphics/mon_hatch_sprites`: 0 rest, 1 cry, 2-4 towards the viewer,
5-7 right, 8-10 away, 11-13 left, 14 hit), from `assets/egg/NAME.glb` and `NAME.json`;
the tools call it `egg_NAME`. Without its JSON the sprite stays.

- `FillHatchling` (`bridge/nx_boss_bridge.h`) finds the frame by the tiles the game
  loaded, and the place: hopping in the nest or the machine, the leap off Ruby's cave,
  Sapphire's elevator and tube, the walk, the beam into the ball.
- `PlaceHatchling` (`src/nx_boss.h`) puts those places on the 3D board.
- `pose_boss.py game egg_NAME OUT.png [ruby|sapphire]` films them all close up, with
  the sprite's frame under each. By hand: `PINBALL_DEBUG=2235:hatchid172,2420:ballhold`
  (game ID; Ruby, after the first area is chosen), then `egghit` twice.

## The Pokédex

Each of the 205, and of the 103 of the Game Boy's 151 that are not among them, stands as its model comes and turns on itself, once every 9 seconds (still with `reduce_motion`). There are no poses or gestures. [`dex_models.py`](scripts/dex_models.py) packs the 205 into one entry of `models.pack` and the 103 into one of `models-gb.pack`, and [`fe_dex_model.c`](src/fe_dex_model.c) reads one species at a time on a thread, so that changing the selection does not stop the picture. The model is lit and inked by `fe_model`, with the light of the wild encounters, in a multisampled picture of its own that the page lays on the stage.

The source is the GLB the boards already use, or `assets/dex/NAME.glb` for the species that are on no board. The mends of the board's JSON (`skip`, `paint`, `tints`...) are taken over, and `assets/dex/NAME.json` holds what only the Pokédex needs: arms lowered, a model that did not look ahead (`yaw`), a long body laid along a curve (`path`). The header of the script lists the keys. To mend one, change its JSON and build: only that species is packed again. A `box` that lowers arms must end below the head and leave out loose pieces beside them (`part`, `island`); check the head from behind too. Where the "arms" are not arms (Staryu's points), set `"arms": 0`.

Eyes that look like cut paper, or an iris over its lid, are an iris the source lays on the eye as a see-through piece, which is drawn solid here. `iris` in the JSON paints it on the eye's own picture instead; `assets/dex` and `assets/catch` both take it, the catch models with the rest and the hit apart. An eye or a mouth that is a hole seen through to the neck is a piece with a clear picture (Seviper), dropped like any clear triangle: `back` keeps it, over a colour with shapes drawn on it or over an earlier part's picture.

## The cards

The boards' framed pictures (evolution choice, "caught!", banners and the bonus boards' results) show the model in place of the 48 x 32 portrait, in the same frame, on white, posed and framed as the portrait is (a [Game Boy's](POKEMON_3D.md#red-and-blue) as that game's own portrait). The chosen card's model sways about 6° each way and the others stay still, all of them with `reduce_motion`. Unseen species keep the "?", and `pokemon_3d 0` the portrait.

`assets/card/NAME.json` holds each pose, over the Pokédex's configuration of the same model:

- `view`: yaw (+ turns it towards the picture's right), pitch (+ shows more of its top) and roll (+ counter-clockwise) in radians about the model's middle; `zoom` and `x`, `y` in half heights of the picture.
- `bends`, `rig`, `face`, `grids`, `draw`, `moves`... as in the [pose files](#adding-a-pokémon) of the boards. `moves` replaces the Pokédex's, `add` follows them. With an arm's bone aimed, set `"arms": 0`: lowering held-out arms first may win over the aim.

[`pose_card.py`](scripts/pose_card.py) draws them with the game's shader, beside the portrait: `show` for many, `look` for one large with rulers and from three more sides, `bones` for its joints, `pin` to put points of the model on points of the portrait, and `clash`, which lists where the pose puts a part of the body through another. Check a pose with `look` and `clash` before taking it: nothing across the face that the portrait does not show, limbs clear of hair and body, and what is held, held.

`dex_models.py` packs the pose beside the standing model, with only what differs from it. `fe_dex_model.c` reads one at a time on its thread, keeps the last eight and draws each still card once (`FeCardModel_Want` asks from inside the frame, `FeCardModel_Prepare` draws before the next one); for the few frames it takes, the frame is white.

## Blender and the playfield

The shared tools under `3ds_port/tools/board/` build the playfield.
For Ruby, `switch_port/scripts/model.sh ruby` runs `gen_table.py` and
Blender in background mode. `blender/scene.py` loads `blender/ruby.blend`,
applies `build_model.py` adjustments and exports meshes, UVs and heights.
Inspect which objects are taken from the saved scene and which are
rebuilt on export. In particular, edit the ramp stations, guide lights
and multiplier in the generator. Check the output from both camera angles.
Keep the live digits and their physical sign on the same transform.

- Actor input changes generate `build/models/` and its `models.pack`.
  Board geometry generates `build/tables/ruby_model.h` (singular).
  These are separate caches. Edit the source and build dependencies.
- For shader work, follow `shaders/pokemon.vert`, `pokemon.frag` and
  `toon.glsl` for actors, and `shaders/table.frag`, `ruby_finish.glsl`,
  `ruby_light.glsl` and `ruby_pond.glsl` for surfaces. Keep C uniform
  layouts aligned with `shaders/table_block.glsl`.
- Test the two switches separately. `pokemon_3d` selects the actors'
  models, their effects and their finish. `remastered` selects everything
  painted on the board: the detailed floor (the pond in table mode 10
  included), the inserts and the board's finish. `uEye.w` carries the
  finish of what is being drawn: call `Finish(true)` for the board and the
  machine's parts, `Finish(false)` for loose objects.

The two Zigzagoon use the original Linoone groups and collision maps.
Their group anchors carry the extension travel. The displayed tiles select
the head poses independently. Run the `zigzagoon` preview to see Chikorita
extend both bumpers and a left-side hit retract them together.

## Other animated props

Build simple props directly in `src/nx_table.c`. Allocate and upload static
meshes once, count simultaneous instances and free buffers at shutdown.

The ramp prize uses four poses per variant, eight game frames per
pose. The capture hinge follows `RunMonCaptureSequence`. Keep the original
beam and halo. Use the same transforms in the colour and shadow passes.
Keep the original actor sprites selectable with `pokemon_3d 0`.

## Geometry and shader conventions

- The camera looks along the board. X runs right, Y runs down the table and
  Z measures height. Convert assets once. Bake local normals along with the
  mesh whenever a pose changes shape.
- In the actor pass, vertex alpha selects the material family. Use 255
  for textured actors, 128 for the egg and 0 for the cave. RGB on textured
  actors carries emission, metal and paint masks. Check the existing ranges
  in `pokemon.frag` before assigning another mask.
- In table mode 3, `uEmission` carries the ball upgrade. The dome uses the
  local X and Y coordinates for its markings. Only the two inner discs
  use U from 2 at the rim to 3 at the centre for the capture glow.
- Keep the capture FX tile filtering specific to the shell pieces. The
  beam shares the ball palette, so a palette-wide filter also removes the
  beam. At the click, hand the pose back to the bouncing ball and keep
  the shake timing from the game.

The charge spinner uses the first face in `pika_spinner.png` on a
bevelled paddle. Keep its horizontal shaft fixed and use the game
counter and period for the rotation, including the 40-frame coast.
Cyndaquil uses a shorter flame at the middle guard and the unlit body
under the arch. Check Chikorita's four feet against the diagonal guide
at both camera pitches while the blade moves.

## Playfield finish

Use the Ruby 3D option as the gate for new materials. In
`shaders/ruby_finish.glsl`, work in board pixels after subtracting shake.
Keep broad jade and sand regions low in contrast. Use navy for outlines,
a narrow warm highlight on enamel and indigo in the shadows. Leave the
centre button and the live destination panel visible. The shop uses
radial normals around the door track, with an upward tilt on the dome.
The shop's colours are on one sheet: `assets/shop/shop.png` when it is there
(its README says how to paint it), or the model's own, laid out by
`3ds_port/tools/board/blender/shop_sheet.py`. When the shop's mesh changes,
check the sheet's places too (`shop_art.py start` into a temporary folder).
Its sign is built in `nx_table.c` (`BuildShopSign`, with `build_model.py`'s
`SIGN`) because it turns: over its long axis, the top forwards both ways, 36
frames, SHOP to EVO and back (`evoready` and `evoover` debug actions). In the
original, evolution mode changes the sign and the floor's arrow, not the
building. Sapphire's sign is the television, drawn from the live sprite.
The shop's own meshes take
no light (`shop_palette`), so the open doorway is darkened in its colours
towards the back (`shade_shop_doorway`, on export of the saved scene). The
`martopen` debug action opens the doors.

`scripts/ruby_inserts.py` draws a premultiplied 512×448 atlas for each board.
The bottom 64 rows carry the cabinet lettering on both tables. Each
arrow takes two adjacent 128-square cells for idle and lit. Use the original
shop plaque from the cabinet texture. Keep lit lettering legible with bloom on.
`uDisplay.y` carries the four live arrow flags in bits 0–3 and the
evolution shop variant in bit 4. Bits 5–6 give the centre trap opening
(closed, partway or open) on both tables. Check both blink phases and the MART
to EVO change. Restore the floor sampler before rendering reflections.

The three amber switches are generated by `guide_lights` in
`3ds_port/tools/board/blender/build_model.py`. Keep the bezel dark.
On untextured rings U is 4 for Chikorita, 5 for the multiplier and 6
for the pond. V sets how much each ring lights up. The renderer uses
`uDisplay.zw` for the target and the remaining fraction of the game's
45-frame cooldown. The buttons preview also attempts a second hit
during that cooldown. Only the first lamp should stay lit.

The multiplier post sits on the green rail. Move its face and live
digits together via `MULTIPLIER_OFFSET` and check contact at both pitches.

On the remastered Ruby playfield, `shaders/ruby_pond.glsl` draws a
continuous waterline. Each `uPond` entry carries a bumper's unshaken XY,
wake strength and dive or impact intensity. Use the same board space
for the model and its wake. In 3D mode the game’s 144-tick transition
moves Chinchou and Lotad through the floor plane. Keep the hidden
interval around tick 64, when the layout changes. The `pondswitch`
preview action activates the switch, while `pondhit` hits a bumper.

## Desktop checks

Run from the root of a prepared checkout. With Blender on PATH, the
Linux build regenerates the Ruby model when its generator changes. A
checkout without Blender can use an existing export. The first command
below forces a refresh. Check the ramp report for uncovered cells and
restart the executable after rebuilding.

```sh
PREVIEW=- bash switch_port/scripts/model.sh ruby
make -C switch_port PLATFORM=host -j10
for scene in zigzagoon pond buttons spinner prize balls capture catchwailmer catchpoochyena catchsilcoon catchcascoon catchid147 catchtreecko catchtorchic cyndaquil hatch savers kickback launcher nuzleaf pichu default
do
    sh switch_port/scripts/ruby_actor_preview.sh "$scene" || exit 1
done
```

The script saves full HD captures in temporary directories. Allow several
GB or set TMPDIR to a disk-backed directory. Compare the rendered
`screen_*.bmp` files side by side. The script compares the underlying
`frame_*.bmp` files byte for byte to catch changes to gameplay output.

For a single actor, build the host target and run just the relevant scene,
for example `sh switch_port/scripts/ruby_actor_preview.sh cyndaquil`.
For a new action, pair the preview script with the debug commands in
`bridge/nx_game_bridge.c`. Capture before, during and after the transition.
The script writes fresh settings for each run. For manual camera or finish
checks, use a separate `PINBALL_DATA_DIR` with its own `settings.txt`.

### If an edit is missing after a merge

1. Check that the source GLB, generator, shaders and Makefile changes
   are tracked in the checkout you are building. Check both settings above.
2. Simulate a changed input with the commands below. Look for
   `scripts/ruby_models.py` in the first plan and `scripts/model.sh ruby`
   in the second with Blender on PATH. Fix missing dependencies in the
   Makefile so subsequent builds regenerate the right file.

   ```sh
   make -C switch_port PLATFORM=host -n -W assets/chinchou.glb
   make -C switch_port PLATFORM=host -n -W ../3ds_port/tools/board/blender/build_model.py
   ```

3. Run the real host build and confirm it succeeds. Restart
   `switch_port/build/host/pinballnx` from that checkout.
   `switch_port/scripts/play_linux.sh` can launch the previous binary
   if compilation fails. Check `build.log` in the launcher's data directory
   (normally `~/.local/share/new-pokepinball/`) if an old render persists.
