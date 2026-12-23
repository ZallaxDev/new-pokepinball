"""Extract the Littleroot background from Emerald 3DS into this repository.

Usage: littleroot.py EMERALD_RELEASE_TREE [OUT_DIR]

Regenerates switch_port/assets/littleroot/ (mesh.bin.gz, atlas.png, sun.png;
see its README.md) from a locally built release tree of
https://github.com/ZallaxDev/emerald-3ds, commit 5e3ea0c (Zallax and
Emerald 3DS contributors, CC BY-NC-SA 4.0, LICENSE-PORT.md): Littleroot
Town, Route 101 and Oldale Town as its HIGH voxel exporter builds them, the
border forest, the baked sunlight and skylight. The builds do not run this:
they pack the committed files (littleroot_pack.py).
"""
import gzip
import os
from pathlib import Path
import sys

import numpy as np
from PIL import Image, ImageFilter

if len(sys.argv) not in (2, 3):
    sys.exit(__doc__)
ROOT = Path(sys.argv[1]).resolve()
sys.path.insert(0, str(ROOT / '3ds_port/scripts'))
import voxel_engine_view as engine

os.environ['VOXEL_SHADOWS'] = '1'
os.environ['VOXEL_SUN'] = '0.85,0.55,1'
TOWN = 'LAYOUT_LITTLEROOT_TOWN'
ROUTE = 'LAYOUT_ROUTE101'
OLDALE = 'LAYOUT_OLDALE_TOWN'
SIZE = 512
DEPTH = 2048
atlas = Image.new('RGBA', (SIZE, SIZE))
tiles = {}


def flowers():
    """Recompose General 4 after the VRAM writes in tileset_anims.c."""
    art = engine.vb.LayoutArt(TOWN)
    for i in range(3):
        data = engine.vb.anim_frame(f'data/tilesets/primary/general/anim/flower/{i}.4bpp', 508)
        im = art.cell_image(4, (0,))
        for y in range(16):
            for x in range(16):
                entry = art.entries(4)[4 + (y//8)*2 + x//8]
                index = art.tile_pixel(entry & 1023, y%8*8 + x%8, data)
                if index:
                    im.putpixel((x,y), (*art.palette(entry >> 12)[index], 255))
        atlas.paste(im, (16*i, 256))


def layout(name, north):
    groups, pages, buildings, chunks = engine.scene(name)
    if any(c['dropped'] for c in chunks):
        raise ValueError(f'{name}: incomplete voxel mesh')
    # Both towns share the terrain tilesets, but have separate model pages.
    page_x = 384 if name == OLDALE else 0
    parts = []
    for group, (tris, image, uv) in enumerate(engine.textures(name, groups, buildings, pages)):
        if not tris:
            continue
        verts = []
        if group == 1:
            atlas.paste(image, (128,0))
        elif group == 2:
            if image.width > 128 or image.height > 256:
                raise ValueError(f'{name}: building page outgrew its atlas slot')
            atlas.paste(image, (page_x,0))
        elif group > 2:
            raise ValueError('unexpected building page')
        for tri in tris:
            dx = 128 if group == 1 else page_x if group == 2 else 0
            dy = 0
            if group == 0:
                k = engine.vl.atlas_id(tri)
                x, y = k%64*16, k//64*16
                if k == 4:
                    dx, dy = -x, 256-y
                else:
                    if k not in tiles:
                        n = len(tiles)
                        if n >= 128:
                            raise ValueError('terrain overlaps Oldale buildings')
                        tiles[k] = (256+n%8*16, n//8*16)
                        atlas.paste(image.crop((x,y,x+16,y+16)), tiles[k])
                    dx, dy = tiles[k][0]-x, tiles[k][1]-y
            for x,h,y,u,v,s in tri:
                a,b = uv(u,v)
                verts.append((x,y-north,h,(a+dx)/SIZE,(b+dy)/SIZE,s,group,0))
        parts.append(np.array(verts, dtype=np.float32).reshape(-1,3,8))
    print(name, len(chunks), 'chunks,', sum(map(len,parts)), 'triangles')
    return parts


def border(trees):
    # The NW 2x2 tree is the exact four metatiles of Littleroot's border.
    base = ROOT / 'data/layouts/LittlerootTown'
    cells = np.fromfile(base/'map.bin', '<u2').reshape(20,20)
    if not np.array_equal(cells[:2,:2].ravel() & 1023, np.fromfile(base/'border.bin','<u2') & 1023):
        raise ValueError('border cells changed')
    tree = trees[(trees[:,:,0].mean(1)<2) & (trees[:,:,1].mean(1)<2)]
    # Outside the baked area the four crown quarters are coplanar.
    # Join their matching UVs into one card and repeat the original ground
    # tile in the shader. Keep the same silhouette and perspective at the
    # edges of an ultrawide flyover without duplicating all 40 triangles.
    leaves = tree[tree[:,:,3].mean(1)<160/SIZE].reshape(-1,8)
    corners = []
    for u,v in ((128,0),(160,0),(160,36),(128,36)):
        corner = leaves[(leaves[:,3]==u/SIZE) & (leaves[:,4]==v/SIZE)]
        if not len(corner):
            raise ValueError('missing border tree crown corner')
        corners.append(corner[0])
    crown = np.array(corners)[[[0,1,2],[0,2,3]]]
    for y in range(-96,54,2):
        for x in range(-88,108,2):
            if 0 <= x < 20 and -40 <= y < 20:
                continue
            near = -14 <= x < 34 and -46 <= y < 26
            copy = (tree if near else crown).copy()
            copy[:,:,:2] += (x,y)
            yield copy


def outskirts():
    # Beyond the last 3D row, a distant canopy made of the same crown.
    # A seamless patch, with the rows staggered and the back ones hazier.
    foliage = Image.new('RGBA', (128,128), '#22634c')
    crown = atlas.crop((128,0,160,36))
    for j in range(-2,9):
        for i in range(-1,6):
            foliage.alpha_composite(crown, (i*32 + (j%2)*16, j*16))
    atlas.paste(foliage.filter(ImageFilter.GaussianBlur(1.7)), (256,256))
    # Match the near ground exactly in height without drawing over it.
    strips = []
    for l,t,r,b in ((-145,-145,-14,145), (34,-145,145,145),
                    (-14,-145,34,-46), (-14,26,34,145)):
        corners = [(l,t), (r,t), (r,b), (l,b)]
        plane = [(x,y,0,0,0,1,3,0) for x,y in corners]
        strips.append(np.array(plane, np.float32)[[[0,1,2],[0,2,3]]])
    return np.concatenate(strips)


def sunlight(mesh):
    """Sun-space height, including cutouts. The receiver compares per pixel."""
    depth = np.zeros((DEPTH,DEPTH), np.float32)
    alpha = np.asarray(atlas)[:,:,3]
    casters = mesh[(mesh[:,:,2].max(1) > .02) &
                   (mesh[:,:,0].min(1) < 34) & (mesh[:,:,0].max(1) > -18) &
                   (mesh[:,:,1].min(1) < 26) & (mesh[:,:,1].max(1) > -50)]
    for tri in casters:
        x,y,h,u,v = tri[:,:5].astype(float).T
        # Emerald HIGH turns crown cards towards the sun. The view-facing
        # originals would project almost edge-on, as narrow stripes.
        if tri[0,6] == 1 and u.mean() < 160/SIZE:
            middle = y + (h-.7618)*.839
            y = middle + (h-.7618)*.79
        x = (x + .85*h + 14)*DEPTH/48
        y = (y + .55*h + 46)*DEPTH/72
        left, right = max(0,int(x.min())), min(DEPTH,int(x.max())+1)
        top, bottom = max(0,int(y.min())), min(DEPTH,int(y.max())+1)
        det = (x[1]-x[0])*(y[2]-y[0]) - (x[2]-x[0])*(y[1]-y[0])
        if abs(det) < 1e-6 or left >= right or top >= bottom:
            continue
        py, px = np.ogrid[top:bottom,left:right]
        px, py = px+.5-x[0], py+.5-y[0]
        b = (px*(y[2]-y[0])-py*(x[2]-x[0]))/det
        c = (py*(x[1]-x[0])-px*(y[1]-y[0]))/det
        a = 1-b-c
        mask = (a>=-1e-6)&(b>=-1e-6)&(c>=-1e-6)
        def interp(t):
            return a*t[0]+b*t[1]+c*t[2]
        i,j = [(interp(t)[mask]*SIZE).astype(int).clip(0,SIZE-1) for t in (u,v)]
        target = depth[top:bottom,left:right]
        target[mask] = np.maximum(target[mask], interp(h)[mask]*(alpha[j,i]>127))
    return np.uint8(np.clip(depth*63.75,0,255))


town = layout(TOWN,0)
route = layout(ROUTE,20)
oldale = layout(OLDALE,40)
flowers()
mesh = np.concatenate([*town,*route,*oldale,*border(town[1]),outskirts()])
# A blurred footprint of nearby casters gives cool skylight falloff near
# walls and tree bases. Store it in the spare vertex channel, not a new pass.
shadow = sunlight(mesh)
mask = Image.fromarray(np.minimum(shadow.astype(np.uint16)*8,255).astype('uint8'))
soft = np.asarray(mask.filter(ImageFilter.GaussianBlur(19)))
x, y, h = mesh[:,:,:3].transpose(2,0,1)
u = ((x+.85*h+14)*DEPTH/48).astype(int).clip(0, DEPTH-1)
v = ((y+.55*h+46)*DEPTH/72).astype(int).clip(0, DEPTH-1)
mesh[:,:,7] = (soft[v,u]/255) * np.clip(1-h*.4,0,1)
# Sample the same interior patch as shade() for the distant crowns.
far = (x < -14) | (x > 34) | (y < -46) | (y > 26)
u = ((4 + (x[far]+.85*h[far])%4)*DEPTH/48).astype(int)
v = ((36 + (y[far]+.55*h[far])%4)*DEPTH/72).astype(int)
mesh[:,:,7][far] = (soft[v,u]/255) * np.clip(1-h[far]*.4,0,1)
mesh[:,:,7][mesh[:,:,6] == 3] = .66
out = Path(sys.argv[2] if len(sys.argv) > 2 else
           Path(__file__).resolve().parent.parent / 'assets/littleroot')
out.mkdir(parents=True, exist_ok=True)
# (mtime 0: the same scene gives the same file.)
(out/'mesh.bin.gz').write_bytes(gzip.compress(mesh.astype('<f4').tobytes(), 9, mtime=0))
atlas.save(out/'atlas.png', optimize=True)
Image.fromarray(shadow, 'L').save(out/'sun.png', optimize=True)
print(out, len(mesh)*3, 'vertices')
