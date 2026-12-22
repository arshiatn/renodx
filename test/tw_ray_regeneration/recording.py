# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""Recorded frames (the helper's recorder: request_<frame>_2_reflections.bin and output_<frame>_<n>_<place>.bin, 3840 x 2160) as
driver.cpp's recordings.tiles: what the self-check's pass would sum up for each tile in a whole check, 8 frames.

usage: python -I recording.py <out file> <folder>...
The recorded results are the denoised picture. Its rays are made up, as a recording holds none: a share's are 0 or 1, a light's
one of four hits and brings it all, and one ray in 20000 is a very bright one the denoiser has dropped (100000 x the picture's
median). The reflections in both forms: with the game's environment roughness 0.75 and less holds the light, the rest the
occlusion (the recordings hold the other form, so the sky where a ray met nothing is made up: half the median bounce); without
it every surface holds the light x the share that met, alone. A bright ray falls only where rays are traced: the smooth pixels."""
import glob
import os
import struct
import sys

import numpy as np

FRAMES = 8
TILES = (36, 64)
TEXELS = {2: (np.float32, 4), 10: (np.float16, 4), 61: (np.uint8, 1)}


def chunks(path, wanted, instead=None):
    found = {}
    with open(path, 'rb') as file:
        file.seek(struct.calcsize('<IIIIQII64s'))
        while len(head := file.read(16)) == 16:
            kind, name_bytes, size = struct.unpack('<IIQ', head)
            if kind == 0:
                break
            name = file.read(name_bytes).decode(errors='replace')
            start = file.tell()
            if name in wanted:
                shape = struct.unpack('<8I', file.read(32))
                kind, channels = TEXELS[shape[0]]
                found[name] = np.frombuffer(file.read(shape[4] * shape[6]), kind).reshape(shape[6], -1, channels)
            file.seek(start + size)
    if set(found) != set(wanted):
        if instead:  # a request that shares the trace's textures holds none of them
            return chunks(instead, wanted)
        sys.exit('%s holds %s of %s' % (path, sorted(found), sorted(wanted)))
    return found


def tiles(rays, denoised, counted):
    """RrgTile x 2304 of one signal: input sum, output sum, pixels, not finite."""
    height, width = counted.shape
    size = (-(-height // TILES[0]), -(-width // TILES[1]))
    rows = np.arange(0, height, size[0])
    columns = np.arange(0, width, size[1])
    add = lambda plane: np.add.reduceat(np.add.reduceat(np.where(counted, plane, 0).astype(np.float64), rows, 0), columns, 1)
    out = np.zeros(TILES, np.dtype([('input', '<f4'), ('output', '<f4'), ('pixels', '<u4'), ('not_finite', '<u4')]))
    part = out[:len(rows), :len(columns)]
    part['input'], part['output'], part['pixels'] = add(rays), add(denoised) * FRAMES, add(np.ones(counted.shape)) * FRAMES
    return out.tobytes()


def main():
    random = np.random.default_rng(5)
    share_rays = lambda share: random.binomial(FRAMES, share)

    def light_rays(light, counted, traced):
        return random.binomial(FRAMES, .25, light.shape) * light * 4. + random.binomial(FRAMES, 5e-5, light.shape) * traced * min(np.median(light[counted]) * 1e5, 65504)

    empty = bytes(16 * TILES[0] * TILES[1])
    with open(sys.argv[1], 'wb') as file:
        for folder in sys.argv[2:]:
            request = sorted(glob.glob(os.path.join(folder, 'request_*_2_reflections.bin')))[0]
            output = lambda place: sorted(glob.glob(os.path.join(folder, 'output_*_%s.bin' % place)))[0]
            guides = chunks(request, ('positions', 'roughness'), request.replace('_2_reflections.bin', '_0_trace.bin'))
            surface = guides['positions'][..., 3] > 0
            smooth = surface & (guides['roughness'][..., 0] <= .75 * 255)
            height, width = surface.shape
            trace = {name: plane[..., 0] / np.float32(255) for name, plane in chunks(output('0_trace'), ('visibility', 'ambient')).items()}
            bounce = chunks(output('1_bounce'), ('bounce',))['bounce'][..., :3].astype(np.float32).mean(2)
            found = chunks(output('2_reflections'), ('reflection', 'specular'))
            reflection = found['reflection'].astype(np.float32)
            share = np.clip(reflection[..., 3], 0, 1)
            met = reflection[..., :3].mean(2) * share
            whole = met + (1 - share) * np.median(bounce[surface]) * .5
            occlusion = found['specular'][..., 0] / np.float32(255)
            name = os.path.basename(os.path.dirname(os.path.abspath(folder)))
            file.write(name.encode()[:31].ljust(32, b'\0') + struct.pack('<2I', width, height))
            file.write(tiles(share_rays(trace['visibility']), trace['visibility'], surface) + tiles(share_rays(trace['ambient']), trace['ambient'], surface))
            file.write(tiles(light_rays(bounce, surface, surface), bounce, surface) + empty)
            file.write(tiles(light_rays(whole, smooth, smooth), whole, smooth) + tiles(share_rays(occlusion), occlusion, surface & ~smooth))
            file.write(tiles(light_rays(met, surface & (met > 0), smooth), met, surface) + empty)
            print('%s: %d x %d, smooth %.3f of the picture, median light: bounce %.5f, reflections %.5f; met anything: %.3f of the picture' % (name, width, height, smooth.mean(), np.median(bounce[surface]), np.median(whole[smooth]), (surface & (met > 0)).mean()))


main()
