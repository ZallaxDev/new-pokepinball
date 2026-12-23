# Littleroot background

The scenery of the Littleroot background (`NX_BG_LITTLEROOT`): Littleroot Town,
Route 101 and Oldale Town as voxel dioramas, the forest around them and their
baked sunlight. Every build packs these files into `littleroot.h`
(`scripts/littleroot_pack.py`); `src/nx_env.c` draws them.

## Where it comes from

All but `cabinets.png` is extracted from **Emerald 3DS** (<https://github.com/ZallaxDev/emerald-3ds>,
commit `5e3ea0c`), by Zallax and Emerald 3DS contributors, under
**CC BY-NC-SA 4.0** (the same licence as this port, `LICENSE-PORT.md`):

- the geometry: the three maps' voxel scenery, built by the maintainer in
  that project and exported by its HIGH exporter;
- the trees' textures, Emerald 3DS's own drawings.

Added here: the layout of the three maps, the border and distant forest, the
sun-height map and the skylight, baked by `scripts/littleroot.py`.

## The files

| File | What |
|---|---|
| `mesh.bin.gz` | gzip of the triangles: 136,014 vertices of 8 little-endian floats, `x, y, h` (map cells: east, south, up), `u, v` (atlas), vertex light, group (0 ground, 1 trees, 2 buildings, 3 distant ground), skylight |
| `atlas.png` | 512×512 RGBA, by slots: Littleroot's buildings (x 0–127), Emerald 3DS's tree page (128–255, the crowns and trunks used in its top left), the ground tiles (256–383, from the top), Oldale's buildings (384–511); from row 256, the three flower frames (x 0–47, 16 rows) and the distant canopy (256–383) |
| `sun.png` | 2048×2048 grey: the height of whatever stands between each spot and the sun, for the shadows |
| `cabinets.png` | 320×192 grey, four times one under the other: the same height for each of the port's cabinets (the main tables'; Dusclops' and Kecleon's; Kyogre's, Groudon's and Spheal's; Rayquaza's), over the part of `sun.png` from x 952, y 1424. The game puts there the shadow of the cabinet on screen |

## Making them again

From a built release tree of Emerald 3DS at that commit (on `pret/pokeemerald`
at `76463da`, as its `upstream.lock` says):

```sh
python3 switch_port/scripts/littleroot.py /path/to/emerald-3ds/build/release-tree
```

It rewrites the first three files here. At `5e3ea0c` their contents come out the same.

`cabinets.png` is this port's own, made from its cabinets' model
(`3ds_port/tools/board/blender/machine.py`). Make it again when their shape
changes:

```sh
python3 switch_port/scripts/littleroot_cabinets.py
```
