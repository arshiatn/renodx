# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""A recorded pair of trace requests (the helper's recorder, request_<frame>_<n>_trace.bin) as tests.cpp's recording file.

usage: python -I recording.py <folder> <first frame> <out file> [--jitter-known] [--still] [--hidden]
The second frame of the pair is the one that is packed. Its cameras are the two requests' rt_view_projection; the jitter its
picture was drawn with is what the third request still holds (the recorded words are one frame late). --still: a pair whose camera does not
move; its first frame is packed, as its own last frame, and the second holds its jitter. --hidden: last frame's picture hid
much of this one (grass two metres from a moving camera): its depth gets no bar. Only the top-left
rt_width x rt_height is read; the game's motion where the request has it."""
import glob
import os
import struct
import sys

import numpy as np

VIEW_PROJECTION = 161216  # RtScene shared block: rt_view_projection, found by its answer below for every file


def chunks(path, wanted):
    found = {}
    with open(path, 'rb') as file:
        file.seek(struct.calcsize('<IIIIQII64s'))
        while True:
            head = file.read(16)
            if len(head) < 16:
                break
            kind, name_bytes, size = struct.unpack('<IIQ', head)
            if kind == 0:
                break
            name = file.read(name_bytes).decode(errors='replace')
            start = file.tell()
            if name in wanted and kind == 1:
                found[name] = file.read(size)
            elif name in wanted:
                if kind == 9:
                    file.read(4)
                shape = struct.unpack('<8I', file.read(32))
                texel = {2: (np.float32, 4), 34: (np.float16, 2), 10: (np.float16, 4)}[shape[0]]
                found[name] = np.frombuffer(file.read(shape[4] * shape[6]), dtype=texel[0]).reshape(shape[6], -1, texel[1])
            file.seek(start + size)
    return found


def main():
    folder, first, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    paths = [glob.glob(os.path.join(folder, 'request_%d_0_trace.bin' % (first + index))) for index in ((0, 0, 1) if '--still' in sys.argv[4:] else (0, 1, 2))]
    if any(len(path) != 1 for path in paths[:2]):
        sys.exit('no pair at %d in %s' % (first, folder))
    before = chunks(paths[0][0], {'block', 'positions'})
    now = chunks(paths[1][0], {'block', 'positions', 'motion'})
    words = np.frombuffer(now['block'][:96], np.uint32)
    width, height = min(int(words[14]), now['positions'].shape[1]), min(int(words[15]), now['positions'].shape[0])
    rows = [np.frombuffer(chunk['block'][VIEW_PROJECTION:VIEW_PROJECTION + 64], np.float32).reshape(4, 4) for chunk in (now, before)]
    late = np.zeros(2, np.float32)
    if paths[2]:
        late = np.frombuffer(chunks(paths[2][0], {'block'})['block'][64:72], np.float32)
    position = now['positions'][:height, :width].astype(np.float32)
    surface = position[..., 3] > 0
    one = np.concatenate([position[..., :3].astype(np.float64), np.ones((height, width, 1))], 2)
    clip = one @ rows[0].astype(np.float64).T
    ys, xs = np.nonzero(surface)
    pick = np.random.default_rng(1).choice(len(ys), 2000)
    ndc = clip[ys[pick], xs[pick], :2] / clip[ys[pick], xs[pick], 3:]
    pixel = np.stack([(xs[pick] + .5) / width * 2 - 1, 1 - (ys[pick] + .5) / height * 2], 1)
    if np.median(np.abs(ndc - pixel)) > .004:
        sys.exit('rt_view_projection is not at %d in this recording' % VIEW_PROJECTION)
    old = before['positions'][:height, :width].astype(np.float64)
    depth_before = np.where(old[..., 3] > 0, old[..., :3] @ rows[1][3, :3].astype(np.float64) + float(rows[1][3, 3]), 0).astype(np.float32)
    camera = np.linalg.solve(rows[0][[0, 1, 3], :3].astype(np.float64), -rows[0][[0, 1, 3], 3].astype(np.float64))
    flags = (1 if '--jitter-known' in sys.argv[4:] else 0) | (2 if 'motion' in now else 0) | (4 if '--hidden' in sys.argv[4:] else 0)
    with open(out, 'wb') as file:
        file.write(b'RRGS' + struct.pack('<3I', width, height, flags) + struct.pack('<3f', 1.0, *late))
        file.write(np.append(camera, 1).astype(np.float32).tobytes() + rows[0].tobytes() + rows[1].tobytes())
        file.write(position.tobytes() + depth_before.tobytes())
        if flags & 2:
            file.write(now['motion'][:height, :width].astype(np.float32).tobytes())
    print('%s frame %d: %d x %d, jitter %.4f %.4f, camera %s, flags %d' % (folder, first + (0 if '--still' in sys.argv[4:] else 1), width, height, *late, np.round(camera, 2), flags))


main()
