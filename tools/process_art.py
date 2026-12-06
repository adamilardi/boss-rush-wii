#!/usr/bin/env python3
"""Turn the raw Grok Imagine renders in art/src into game-ready textures.

  python3 tools/process_art.py          # writes data/atlas_*.png, data/bg_*.jpg,
                                        # source/art_gen.h, sd/apps/bossrush/icon.png
                                        # and art/preview/*.png (contact sheets)

Each raw image was generated on a flat chroma background (magenta, green, cyan
or yellow). We key it out by color distance from the border color, unmix the
background from edge pixels (despill), split sprite sheets into items by
connected components, crop, scale to in-game size and shelf-pack into atlases
(width 512/1024, height a multiple of 8, 2 px transparent padding).

Every sprite is described in game units: `ups` = game units per *source* pixel,
`origin` = the source pixel that maps to the sprite's local (0,0), and `ppu` =
texture pixels per game unit. The C side (source/art.c) draws a sprite at a
position/scale/angle in those units, so the art can be swapped without
touching gameplay coordinates.
"""
import os, sys
import numpy as np
from PIL import Image, ImageFilter
from scipy import ndimage

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'art', 'src')
DATA = os.path.join(ROOT, 'data')
PREV = os.path.join(ROOT, 'art', 'preview')

_cache = {}
GROW = {'grindz_obstacles': 3}
MASKS = {}

def key_image(name, t0=48, t1=110):
    """RGBA float array (0..1) with the chroma background removed."""
    if name in _cache: return _cache[name]
    im = np.asarray(Image.open(os.path.join(SRC, name + '.jpg')).convert('RGB')).astype(np.float32)
    h, w, _ = im.shape
    border = np.concatenate([im[:8].reshape(-1, 3), im[-8:].reshape(-1, 3), im[:, :8].reshape(-1, 3), im[:, -8:].reshape(-1, 3)])
    bg = np.median(border, axis=0)
    d = np.sqrt(((im - bg) ** 2).sum(-1))
    a = np.clip((d - t0) / (t1 - t0), 0, 1)
    # only pixels connected to "solid" foreground survive: kill isolated noise
    solid = a > 0.5
    lab, n = ndimage.label(ndimage.binary_dilation(solid, iterations=2))
    if n:
        sizes = ndimage.sum(solid, lab, range(1, n + 1))
        keep = np.isin(lab, 1 + np.nonzero(sizes > 40)[0])
        a = a * keep
    # despill: c = a*fg + (1-a)*bg  ->  fg = (c - (1-a)*bg)/a
    aa = np.maximum(a, 1e-3)[..., None]
    fg = np.clip((im - (1 - aa) * bg) / aa, 0, 255)
    fg = np.where(a[..., None] > 0.98, im, fg)
    # chroma fringe (JPEG chroma bleed): within 2 px of the background, pull color toward gray
    edge = ndimage.binary_dilation(a < 0.5, iterations=2) & (a > 0)
    lum = (fg * [0.299, 0.587, 0.114]).sum(-1, keepdims=True)
    fg = np.where(edge[..., None], lum + (fg - lum) * 0.35, fg)
    # and shave 1 px off the soft edge
    a = np.minimum(a, ndimage.grey_erosion(a, size=(3, 3)) * 0.5 + a * 0.5)
    rgba = np.concatenate([fg / 255.0, a[..., None]], -1)
    _cache[name] = (rgba, bg)
    return _cache[name]

def items(name, n_expected, grow=None):
    grow = grow if grow is not None else GROW.get(name, 18)
    """Split a sheet into its items, left to right: list of (x0, y0, x1, y1)."""
    rgba, _ = key_image(name)
    m = rgba[..., 3] > 0.3
    lab, n = ndimage.label(ndimage.binary_dilation(m, iterations=grow))
    boxes = []
    for i, sl in enumerate(ndimage.find_objects(lab)):
        area = (lab[sl] == i + 1).sum()
        if area < 0.002 * m.size: continue
        sub = m[sl] & (lab[sl] == i + 1)
        ys, xs = np.nonzero(sub)
        b = (sl[1].start + xs.min(), sl[0].start + ys.min(), sl[1].start + xs.max() + 1, sl[0].start + ys.max() + 1)
        MASKS[(name,) + tuple(int(v) for v in b)] = lab == i + 1
        boxes.append(b)
    boxes.sort(key=lambda b: b[0])
    if len(boxes) != n_expected:
        print(f'WARNING {name}: found {len(boxes)} items, expected {n_expected}: {boxes}')
    return boxes

def bbox(name):
    rgba, _ = key_image(name)
    ys, xs = np.nonzero(rgba[..., 3] > 0.3)
    return (xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)

class Spr:
    def __init__(self, cname, img, box, ups, origin, ppu, atlas, erase=()):
        self.cname, self.img, self.box, self.ups, self.origin, self.ppu, self.atlas = cname, img, box, ups, origin, ppu, atlas
        self.erase = erase  # list of (cx, cy, r) source circles to make transparent

    def render(self):
        rgba, _ = key_image(self.img)
        x0, y0, x1, y1 = self.box
        pad = 3
        x0, y0 = max(0, x0 - pad), max(0, y0 - pad)
        x1, y1 = min(rgba.shape[1], x1 + pad), min(rgba.shape[0], y1 + pad)
        crop = rgba[y0:y1, x0:x1].copy()
        mk = MASKS.get((self.img,) + tuple(int(v) for v in self.box))
        if mk is not None:  # sheet item: drop pixels that belong to neighbouring items
            crop[..., 3] *= mk[y0:y1, x0:x1]
        for (cx, cy, r) in self.erase:
            yy, xx = np.mgrid[y0:y1, x0:x1]
            crop[..., 3] *= ((xx - cx) ** 2 + (yy - cy) ** 2 > r * r)
        s = self.ups * self.ppu  # texture px per source px
        w, h = max(4, int(round((x1 - x0) * s))), max(4, int(round((y1 - y0) * s)))
        # premultiply for resampling, then un-premultiply
        pm = crop.copy(); pm[..., :3] *= pm[..., 3:4]
        im = Image.fromarray((pm * 255).astype(np.uint8), 'RGBA').resize((w, h), Image.LANCZOS)
        arr = np.asarray(im).astype(np.float32) / 255
        a = arr[..., 3:4]
        arr[..., :3] = np.where(a > 0.004, arr[..., :3] / np.maximum(a, 1e-3), 0)
        arr = np.clip(arr, 0, 1)
        self.tex = Image.fromarray((arr * 255).astype(np.uint8), 'RGBA')
        # anchor in texture px
        self.ax = (self.origin[0] - x0) * s
        self.ay = (self.origin[1] - y0) * s
        return self.tex

def sheet(name, idx, n, cname, size, atlas, anchor=(0.5, 0.5), units=None):
    """Sheet item scaled so its larger side is `size` texture px; ppu chosen so the
    larger side is `units` game units (default: size/2 units = radius 1 -> 'size' px)."""
    b = items(name, n)[idx]
    big = max(b[2] - b[0], b[3] - b[1])
    units = units if units is not None else 2.0
    ups = units / big
    ppu = size / units
    org = (b[0] + anchor[0] * (b[2] - b[0]), b[1] + anchor[1] * (b[3] - b[1]))
    return Spr(cname, name, b, ups, org, ppu, atlas)

def whole(name, cname, units_h, ppu, atlas, anchor=(0.5, 1.0), origin=None):
    b = bbox(name)
    ups = units_h / (b[3] - b[1])
    org = origin or (b[0] + anchor[0] * (b[2] - b[0]), b[1] + anchor[1] * (b[3] - b[1]))
    return Spr(cname, name, b, ups, org, ppu, atlas)

# ------------------------------------------------------------------ sprites
S = []
# common: projectiles, effects, logo.  "radius" sprites: units=2 -> draw scale = radius in px
S += [sheet('fx_sheet1', 1, 4, 'SPR_INK', 64, 'common'),
      sheet('fx_sheet1', 2, 4, 'SPR_SPOUT', 64, 'common'),
      sheet('fx_sheet1', 3, 4, 'SPR_SPARK', 64, 'common'),
      sheet('fx_sheet1', 0, 4, 'SPR_JET', 128, 'common', anchor=(0.5, 1.0), units=1.0),  # height 1 unit, anchor bottom
      sheet('proj_sheet', 0, 3, 'SPR_BOARD', 72, 'common'),
      sheet('proj_sheet', 1, 3, 'SPR_WHEEL', 64, 'common'),
      sheet('proj_sheet', 2, 3, 'SPR_BAR', 64, 'common'),
      sheet('splat_sheet', 0, 3, 'SPR_SPLAT_INK', 128, 'common'),
      sheet('splat_sheet', 1, 3, 'SPR_SPLAT_WATER', 128, 'common'),
      sheet('splat_sheet', 2, 3, 'SPR_SPLAT_DUST', 128, 'common')]
lb = bbox('logo')
S.append(Spr('SPR_LOGO', 'logo', lb, 1.0 / (lb[2] - lb[0]), ((lb[0] + lb[2]) / 2, (lb[1] + lb[3]) / 2), 400, 'common'))  # 1 unit = logo width

# Kraken: body in game units around (K.x, K.y): dome 240 units wide, top at -150
kb = bbox('kraken_body')
ups = 240.0 / 705
S.append(Spr('SPR_KRAKEN_BODY', 'kraken_body', kb, ups, (512, kb[1] + 150 / ups), 1.1, 'kraken'))
S += [sheet('kraken_parts', 0, 4, 'SPR_EYE_WHITE', 64, 'kraken'),
      sheet('kraken_parts', 1, 4, 'SPR_EYE_IRIS', 48, 'kraken'),
      sheet('kraken_parts', 2, 4, 'SPR_EYE_SHUT', 64, 'kraken'),
      sheet('kraken_parts', 3, 4, 'SPR_TIP', 48, 'kraken')]
tb = bbox('kraken_tentacle')
# strip: 1 unit = full length; anchor left-middle (base)
S.append(Spr('SPR_TENTACLE', 'kraken_tentacle', tb, 1.0 / (tb[2] - tb[0]), (tb[0], (tb[1] + tb[3]) / 2), 384, 'kraken'))

# Megajaw: shark local units, nose at +120, tail tip at -160 (see boss_megajaw.c)
sb = bbox('shark_closed')
ups = 280.0 / (sb[2] - sb[0])
org = (sb[2] - 120 / ups, (sb[1] + sb[3]) / 2 + 5 / ups)
S.append(Spr('SPR_SHARK', 'shark_closed', sb, ups, org, 1.6, 'megajaw'))
ob = bbox('shark_open')
ups_o = 280.0 / (ob[2] - ob[0])
S.append(Spr('SPR_SHARK_OPEN', 'shark_open', ob, ups_o, (ob[2] - 120 / ups_o, (ob[1] + ob[3]) / 2 + 5 / ups_o), 1.6, 'megajaw'))
hb = items('hammer_fin', 2)
h0 = hb[0]
ups_h = 100.0 / (h0[2] - h0[0])
S.append(Spr('SPR_HAMMER', 'hammer_fin', h0, ups_h, (h0[2] - 38 / ups_h, (h0[1] + h0[3]) / 2), 1.3, 'megajaw'))
f0 = hb[1]
ups_f = 50.0 / (f0[3] - f0[1])
S.append(Spr('SPR_FIN', 'hammer_fin', f0, ups_f, ((f0[0] + f0[2]) / 2, f0[1] + 0.82 * (f0[3] - f0[1])), 1.4, 'megajaw'))

# Grindz: figure local units, soles at y=0, head ~-62 (see boss_grindz.c)
gb = bbox('grindz_body')
ups_g = 75.0 / (gb[3] - gb[1])
S.append(Spr('SPR_GRINDZ', 'grindz_body', gb, ups_g, (405, gb[3] - 8), 3.0, 'grindz'))
bb = bbox('grindz_board')
ups_b = 56.0 / (bb[2] - bb[0])
# board wheels at source (219,419) and (1062,419): erased from the deck, drawn as their own sprite
S.append(Spr('SPR_GRINDZ_DECK', 'grindz_board', bb, ups_b, ((bb[0] + bb[2]) / 2, 419 + 1.5 / ups_b), 3.0, 'grindz',
             erase=[(219, 419, 64), (1062, 419, 64)]))
S.append(Spr('SPR_GRINDZ_WHEEL', 'grindz_board', (155, 355, 283, 483), ups_b, (219, 419), 3.0, 'grindz'))
for i, nm in enumerate(['SPR_OB_LEDGE', 'SPR_OB_STAIRS', 'SPR_OB_MANUAL', 'SPR_OB_KICKER']):
    b = items('grindz_obstacles', 4)[i]
    S.append(Spr(nm, 'grindz_obstacles', b, 1.0 / (b[2] - b[0]), (b[0], b[1]), 192, 'grindz'))  # 1 unit = width; anchor top-left
RIDERS = [('rider_grandpa', 'SPR_R_GRANDPA'), ('rider_grandma', 'SPR_R_GRANDMA'), ('rider_cardigan', 'SPR_R_CARDIGAN'),
          ('rider_bmx_man', 'SPR_R_BMX_MAN'), ('rider_skate_woman', 'SPR_R_SKATE_WOMAN'), ('rider_bmx_woman', 'SPR_R_BMX_WOMAN'),
          ('rider_kid_cap', 'SPR_R_KID_CAP'), ('rider_kid_pigtails', 'SPR_R_KID_PIGTAILS')]
for img, nm in RIDERS:
    S.append(whole(img, nm, 84.0, 1.5, 'grindz'))  # 84 units tall incl. ride, anchor bottom-center

ATLAS_W = {'common': 1024, 'kraken': 512, 'megajaw': 1024, 'grindz': 1024}

def pack(sprs, W):
    sprs = sorted(sprs, key=lambda s: -s.tex.size[1])
    x = y = rowh = 0
    P = 2
    for s in sprs:
        w, h = s.tex.size
        if x + w + 2 * P > W:
            x, y, rowh = 0, y + rowh, 0
        s.px, s.py = x + P, y + P
        x += w + 2 * P
        rowh = max(rowh, h + 2 * P)
    H = y + rowh
    H = (H + 7) // 8 * 8
    return H

def main():
    os.makedirs(PREV, exist_ok=True)
    for s in S: s.render()
    atlases = sorted(set(s.atlas for s in S))
    header = ['/* Generated by tools/process_art.py - do not edit. */', '#ifndef ART_GEN_H', '#define ART_GEN_H', '']
    header.append('enum { ' + ', '.join('ATLAS_' + a.upper() for a in atlases) + ', ATLAS_COUNT };')
    header.append('enum {')
    for s in S: header.append(f'    {s.cname},')
    header.append('    SPR_COUNT\n};')
    rows = []
    total = 0
    for a in atlases:
        ss = [s for s in S if s.atlas == a]
        W = ATLAS_W[a]
        H = pack(ss, W)
        img = Image.new('RGBA', (W, H), (0, 0, 0, 0))
        for s in ss: img.paste(s.tex, (s.px, s.py))
        img.save(os.path.join(DATA, f'atlas_{a}.png'), optimize=True)
        total += W * H * 4
        print(f'atlas_{a}.png {W}x{H} ({W * H * 4 / 1048576:.2f} MB as RGBA8)')
        prev = Image.new('RGBA', (W, H), (60, 60, 70, 255)); prev.alpha_composite(img); prev.save(os.path.join(PREV, f'atlas_{a}.png'))
    header.append('')
    header.append('typedef struct { unsigned char atlas; short x, y, w, h; float ax, ay, ppu; } SpriteDef;')
    header.append('static const SpriteDef SPRITES[SPR_COUNT] = {')
    for s in S:
        w, h = s.tex.size
        header.append(f'    /* {s.cname:18s} */ {{ATLAS_{s.atlas.upper()}, {s.px}, {s.py}, {w}, {h}, {s.ax:.2f}f, {s.ay:.2f}f, {s.ppu:.4f}f}},')
    header.append('};')
    header.append('')
    header.append('#endif')
    open(os.path.join(ROOT, 'source', 'art_gen.h'), 'w').write('\n'.join(header) + '\n')

    # backgrounds: 640x480 JPEG, with a vertical shift so painted features line up with gameplay
    BG = {'bg_kraken': 0, 'bg_megajaw': 23, 'bg_grindz': -22}
    for name, dy in BG.items():
        im = Image.open(os.path.join(SRC, name + '.jpg')).convert('RGB').resize((640, 480), Image.LANCZOS)
        out = Image.new('RGB', (640, 480))
        out.paste(im, (0, dy))
        if dy > 0:   # stretch the top rows into the gap
            out.paste(im.crop((0, 0, 640, 1)).resize((640, dy)), (0, 0))
        elif dy < 0: # repeat the bottom rows
            out.paste(im.crop((0, 480 + dy, 640, 480)), (0, 480 + dy))
        out.save(os.path.join(DATA, name + '.jpg'), quality=88)
        total += 640 * 480 * 4
        print(f'{name}.jpg 640x480 shift {dy}')
    print(f'total texture memory if everything were loaded: {total / 1048576:.1f} MB')

    # Homebrew Channel icon 128x48: painted banner + logo
    src = Image.open(os.path.join(SRC, 'icon_src.jpg')).convert('RGB')
    sky = Image.open(os.path.join(SRC, 'bg_kraken.jpg')).convert('RGB')
    icon = sky.crop((0, 230, 1152, 662)).resize((128, 48), Image.LANCZOS).convert('RGBA')
    for box, x in (((0, 288, 275, 720), 0), ((1037, 412, 1280, 720), None)):
        part = src.crop(box)
        part = part.resize((int(part.size[0] * 48 / part.size[1]), 48), Image.LANCZOS).convert('RGBA')
        icon.alpha_composite(part, (x if x is not None else 128 - part.size[0], 0))
    logo = [s for s in S if s.cname == 'SPR_LOGO'][0].tex
    lg = logo.resize((int(logo.size[0] * 47 / logo.size[1]), 47), Image.LANCZOS)
    icon.alpha_composite(lg, ((128 - lg.size[0]) // 2, (48 - lg.size[1]) // 2))
    icon.convert('RGB').save(os.path.join(ROOT, 'sd', 'apps', 'bossrush', 'icon.png'))
    icon.resize((512, 192), Image.NEAREST).save(os.path.join(PREV, 'icon_x4.png'))

    # report source-space weak points for the C constants
    for s in S:
        if s.cname in ('SPR_SHARK', 'SPR_GRINDZ'):
            print(s.cname, 'origin(src)', [round(v) for v in s.origin], 'units/src', round(s.ups, 4))

if __name__ == '__main__':
    main()
