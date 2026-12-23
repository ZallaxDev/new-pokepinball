# The shop on Ruby's table, to paint

| File | What |
|---|---|
| `shop.png` | **The one to paint.** 2048 × 2048, RGB: the shop as the maintainer painted it |
| `shop_guide.png` | The same size, transparent: which part is which and the edges of the model's faces. Put it as a layer over the painting and hide it before exporting |

One command puts it in the game, from the repository's root:

```sh
make -C switch_port PLATFORM=host -j16
```

Then play `switch_port/build/host/pinballnx` (with `PINBALL_DATA_DIR=<a temporary folder>` to leave
your save alone).

## The parts

- **Wall and cornice**: the whole drum unrolled, the door in the middle and the back at both ends,
  which meet: make them match. From the table only the front half shows.
- **Dome**: seen from above, its front down.
- **Doors and lintel**: both leaves closed. They open along the middle, each with its half.
- **Left and right window**, and **inside the doors** (seen when they open).
- **Sign, SHOP face**: the shop. **Sign, EVO face**: when an evolution is ready. It is the only
  thing that changes in evolution mode, here as in the original: the sign turns over from one face
  to the other. Both are painted upright; the game turns them. Today they say
  SHOP and CENTER; on the original's table they say MART and CENTER (SHOP is its intro's picture).
- **Squares** (metal, dark metal, sign edge): one plain colour each, for the narrow sides.

## What to keep

- The name `shop.png`, the square shape and the place of every part. 1024 × 1024 or more works; the
  game uses it at 1024 × 1024, so details under two pixels are lost.
- Paint a little past each part's edge: the outside shows in the distance, blended in.
- Transparent pixels show the shop's plain colour under them, and on the sign the original's picture.
- No shadows or highlights of the whole building: the game's lights add them.

## The sign

Its lettering is drawn by hand, not the original game's picture, which cannot be in the public
version: keep it so. The game takes what is painted, and the original's picture, from the ROM, in
the pixels that are the same as there; the build says how much of each face is painted.

To start again from the shop's plain colours and the original's sign (this **replaces** `shop.png`,
and what it makes has the ROM's art in it: not to be published until its sign is painted):

```sh
python3 switch_port/scripts/shop_art.py start --force switch_port/build/tables/ruby_shop.json switch_port/assets/shop
```
