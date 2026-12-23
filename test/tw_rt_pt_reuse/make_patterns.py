# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""Falcor's paired neighbour pictures (pairing\\, BSD-3) as the words rt_pt_pair.hlsli reads (u154), a file a set.

python -I make_patterns.py <pairing folder> <output folder>
A set: words 0 to 3 each partner's first 16-bit step, 4 to 7 its picture's size, from word 8 on the steps, two a word (the
first in the low half; low byte dx + 128, high byte dy + 128, rows at their own picture's size). It refuses a picture in which
some pixel's partner does not point back at it."""
import os, struct, sys, zlib
import numpy as np

SETS = {"pair1": ("neighborCount1-stdev16.0", 1), "pair3": ("neighborCount3-stdev16.0", 3), "pair1r": ("neighborCount1-stdev10.6", 1), "pair3r": ("neighborCount3-stdev10.6", 3)}


def grey16(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"{path}: no PNG (a Git LFS pointer?)")
    at, packed = 8, b""
    while at < len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + size]
        if kind == b"IHDR":
            width, height, depth, colour, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if (depth, colour, interlace) != (16, 0, 0) or width != height:
                sys.exit(f"{path}: not a square 16-bit grey PNG")
        elif kind == b"IDAT":
            packed += body
        at += 12 + size
    raw, stride, last, rows = zlib.decompress(packed), width * 2, bytes(width * 2), []
    for y in range(height):
        kind, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            left, up, corner = line[x - 2] if x >= 2 else 0, last[x], last[x - 2] if x >= 2 else 0
            guess = left + up - corner
            line[x] = (line[x] + (0, left, up, (left + up) // 2, min((left, up, corner), key=lambda v: abs(guess - v)))[kind]) & 255
        rows.append(bytes(line))
        last = line
    return np.frombuffer(b"".join(rows), ">u2").reshape(height, width).astype(np.uint32)


def main(source, target):
    os.makedirs(target, exist_ok=True)
    for name, (folder, partners) in SETS.items():
        firsts, sizes, steps, said = [0] * 4, [0] * 4, [], []
        for index in range(partners):
            tile = grey16(f"{source}/{folder}/neighbor{index}.png")
            size = len(tile)
            y, x = np.indices(tile.shape)
            dx, dy = (tile & 255).astype(int) - 128, (tile >> 8).astype(int) - 128
            other = (y + dy) % size, (x + dx) % size
            one_way = int(((dx[other] != -dx) | (dy[other] != -dy)).sum())
            if one_way:
                sys.exit(f"{folder}/neighbor{index}.png: {one_way} pixels whose partner does not point back")
            firsts[index], sizes[index] = sum(len(s) for s in steps), size
            steps.append(tile.ravel())
            said.append(f"{size} ({int(((dx == 0) & (dy == 0)).sum())} alone, spread {np.std(dx):.1f} x {np.std(dy):.1f})")
        flat = np.concatenate(steps)
        flat = np.append(flat, np.zeros(len(flat) % 2, np.uint32))
        words = np.concatenate([np.array(firsts + sizes, np.uint32), flat[::2] | (flat[1::2] << 16)])
        words.astype("<u4").tofile(f"{target}/{name}.bin")
        print(f"{name}: {len(words)} words; sizes " + ", ".join(said) + "; every partner points back")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
