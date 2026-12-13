"""Bake eight registered frames per motion into directly addressable Wii CMPR.

Optional source clips in --clips are named after the first sprite, e.g.
kraken_body.mp4. Supply a locked camera and flat background, and register the
clip to the same canvas as the painted poses. The first and last images are
the two extremes of the action; the game controls reversal and timing.
"""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter, map_coordinates, zoom

ROOT = Path(__file__).resolve().parents[1]
TRACKS = [('KRAKEN_BODY', 'KRAKEN_OPEN'), ('GRINDZ_THROW', 'GRINDZ'),
          ('GRINDZ_LAUNCH', 'GRINDZ'), ('HAMMER_LEAP', 'HAMMER')]
TRACKS += [('R_'+r, 'RP_'+r+'_PUSH') for r in
           ('GRANDPA','GRANDMA','CARDIGAN','BMX_MAN','SKATE_WOMAN','BMX_WOMAN','KID_CAP','KID_PIGTAILS')]
DEFS = re.findall(r'/\* SPR_(\w+)\s*\*/ \{ATLAS_(\w+), ([^}]+)\}', (ROOT/'source/art_gen.h').read_text())
SPRITES = {name:(atlas.lower(), [float(v.strip().rstrip('f')) for v in nums.split(',')])
           for name,atlas,nums in DEFS}


def registration(src, dst):
    """Estimate dense backwards displacement on a coarse-to-fine pyramid."""
    flow = None
    for scale in (.125, .25, .5, 1):
        a,b = (zoom(img, scale, order=1) for img in (src,dst))
        y,x = np.indices(a.shape, dtype=float)
        if flow is None:
            flow = np.zeros((2,*a.shape))
        else:
            ratio = np.array(a.shape)/flow.shape[1:]
            flow = zoom(flow,(1,*ratio),order=1)*ratio[:,None,None]
        for _ in range(12):
            warped = map_coordinates(a,[y+flow[0],x+flow[1]],order=1,mode='nearest')
            gy,gx = np.gradient(gaussian_filter(warped,1))
            diff = b-warped
            for i,grad in enumerate((gy,gx)):
                step = gaussian_filter(diff*grad,2)/(gaussian_filter(gx*gx+gy*gy,2)+.0004)
                flow[i] = gaussian_filter(flow[i]+np.clip(step,-1.5,1.5),1)
    return flow


def inbetweens(a,b):
    # Register against a neutral matte, interpolate premultiplied color.
    images = [np.array(im.convert('RGBa'),dtype=float)/255 for im in (a,b)]
    gray = [im[:,:,:3] @ [.3,.59,.11] + .28*im[:,:,3] for im in images]
    flows = [registration(*gray),registration(*gray[::-1])]
    grid = np.indices(gray[0].shape)
    for t in np.linspace(0,1,8):
        pixels = np.zeros_like(images[0])
        for im,flow,weight in zip(images,flows,(1-t,t)):
            coords = grid+(1-weight)*flow
            for ch in range(4):
                pixels[:,:,ch] += weight*map_coordinates(im[:,:,ch],coords,order=1)
        yield Image.fromarray(np.uint8(np.clip(pixels*255,0,255)),mode='RGBa').convert('RGBA')


def clip_frames(path, size, tmp):
    ffmpeg = os.environ.get('FFMPEG','ffmpeg')
    # Decode one pre-trimmed action, sampling uniformly including both ends.
    subprocess.run([ffmpeg,'-loglevel','error','-y','-i',str(path),'-an',
                    str(tmp/'clip-%05d.png')],check=True)
    files = sorted(tmp.glob('clip-*.png'))
    if len(files)<8:
        raise ValueError(f'{path} needs at least eight frames')
    for i in np.linspace(0,len(files)-1,8).round().astype(int):
        rgb = np.array(Image.open(files[i]).convert('RGB'),dtype=float)
        key = np.median(np.concatenate([rgb[0],rgb[-1],rgb[:,0],rgb[:,-1]]),axis=0)
        alpha = np.clip((np.linalg.norm(rgb-key,axis=2)-24)/40,0,1)
        cutout = Image.fromarray(np.uint8(np.dstack([rgb,255*alpha])))
        scale = min(size[0]/cutout.width,size[1]/cutout.height)
        cutout = cutout.resize((max(1,round(scale*cutout.width)),max(1,round(scale*cutout.height))),Image.Resampling.LANCZOS)
        canvas = Image.new('RGBA',size)
        canvas.paste(cutout,((size[0]-cutout.width)//2,(size[1]-cutout.height)//2))
        yield canvas
    for f in files:
        f.unlink()


def cmpr(frame):
    """Encode GX 8x8 tiles, each containing four big-endian DXT1 blocks.
    Transparent blocks must use the three-color palette and selector 3.
    """
    rgba = np.asarray(frame)
    h,w = rgba.shape[:2]
    blocks = rgba.reshape(h//8,2,4,w//8,2,4,4).transpose(0,3,1,4,2,5,6).reshape(-1,16,4)
    rgb = blocks[:,:,:3].astype(np.int32)
    solid = blocks[:,:,3] >= 128
    masked = ~solid.all(axis=1)
    mean = (rgb*solid[:,:,None]).sum(axis=1)/solid.sum(axis=1).clip(1)[:,None]
    row = np.arange(len(rgb))
    def farthest(ref):
        dist = ((rgb-ref[:,None,:])**2).sum(axis=2)
        return rgb[row,np.where(solid,dist,-1).argmax(axis=1)]
    def pack(c):
        return ((c[:,0]>>3)<<11) | ((c[:,1]>>2)<<5) | (c[:,2]>>3)
    def unpack(c):
        return np.stack([(c>>11)*255//31,((c>>5)&63)*255//63,(c&31)*255//31],axis=1)
    end = farthest(mean)
    a,b = pack(end),pack(farthest(end))
    lo,hi = np.minimum(a,b),np.maximum(a,b)
    a,b = np.where(masked,lo,hi),np.where(masked,hi,lo)
    c,d = unpack(a),unpack(b)
    three = (a<=b)
    palette = np.stack([c,d,np.where(three[:,None],(c+d)//2,(2*c+d)//3),(c+2*d)//3],axis=1)
    error = ((rgb[:,:,None,:]-palette[:,None,:,:])**2).sum(axis=3)
    error[three,:,3] = 1<<30
    idx = np.where(solid,error.argmin(axis=2),3)
    bits = (idx << (30-2*np.arange(16))).sum(axis=1)
    stream = np.empty((len(row),8),dtype=np.uint8)
    stream[:,:4] = np.stack([a>>8,a&255,b>>8,b&255],axis=1)
    stream[:,4:] = (bits[:,None] >> [24,16,8,0]) & 255
    return stream.tobytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--clips',type=Path)
    args = parser.parse_args()
    meta,blob = [],bytearray()
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        for first,last in TRACKS:
            names = (first,last)
            defs = [SPRITES[n][1] for n in names]
            ppu = min(1.15,min(s[6] for s in defs))
            # Preserve the anchors used by the hitboxes, with two transparent border pixels.
            ax,ay = [int(np.ceil(max(s[j]/s[6] for s in defs)*ppu))+2 for j in (4,5)]
            w,h = [8*int(np.ceil((org+2+max((s[j]-s[j+2])/s[6] for s in defs)*ppu)/8))
                   for org,j in ((ax,2),(ay,3))]
            poses = []
            for name,s in zip(names,defs):
                x,y,sw,sh = map(int,s[:4])
                sheet = Image.open(ROOT/f'data/atlas_{SPRITES[name][0]}.png').convert('RGBA')
                pose = sheet.crop((x,y,x+sw,y+sh)).resize((round(sw*ppu/s[6]),round(sh*ppu/s[6])),Image.Resampling.LANCZOS)
                canvas = Image.new('RGBA',(w,h))
                canvas.paste(pose,(round(ax-s[4]*ppu/s[6]),round(ay-s[5]*ppu/s[6])))
                poses.append(canvas)
            # GRINDZ sequences start at cruise and finish at the named attack.
            if first.startswith('GRINDZ'):
                poses.reverse()
            path = args.clips/f'{first.lower()}.mp4' if args.clips else None
            frames = clip_frames(path,(w,h),tmp) if path and path.exists() else inbetweens(*poses)
            offset = len(blob)
            for frame in frames:
                blob.extend(cmpr(frame))
            meta.append(f'    [SPR_{first}] = {{{offset}, {{0, 0, 0, {w}, {h}, {ax}, {ay}, {ppu:.5f}f}}}},')
    (ROOT/'source/cycle_data.h').write_text('/* Generated by tools/bake_cycles.py */\n'+ '\n'.join(meta)+'\n')
    (ROOT/'data/cycles.cmpr').write_bytes(blob)
    print(f'{len(meta)} tracks, {len(blob):,} CMPR bytes')


if __name__=='__main__':
    main()
