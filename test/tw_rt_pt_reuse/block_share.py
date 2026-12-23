# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""R-2561's measured half: how many of a wave's lanes really draw a path again while the others wait (u).

python -I block_share.py selftest
python -I block_share.py <h x w .npy, not 0 where a move draws the path again> ...
u = lanes that draw again / all lanes, over the 8 x 4 blocks (a wave of 32) that hold at least one; 1 - u is what a list of
those pixels could save of the drawing itself. Beside it the share of such pixels and of such blocks."""
import sys
import numpy as np


def share(plane, block=(4, 8)):
    again = np.asarray(plane) != 0
    h, w = (size // step * step for size, step in zip(again.shape, block))
    lanes = again[:h, :w].reshape(h // block[0], block[0], w // block[1], block[1]).sum((1, 3))
    busy = lanes > 0
    return (lanes[busy].mean() / (block[0] * block[1]) if busy.any() else 0.), again.mean(), busy.mean()


def selftest():
    shape, random = (256, 512), np.random.default_rng(3)
    y, x = np.indices(shape)
    odds = .03
    # Spread evenly: a block of 32 has one with 1 - (1 - p)^32, and then p / that of its lanes.
    even = odds / (1 - (1 - odds) ** 32)
    cases = [("every pixel", np.ones(shape), 1., 1.), ("none", np.zeros(shape), 0., 0.), ("one lane of every block", (y % 4 == 0) & (x % 8 == 0), 1 / 32, 1.),
             ("whole blocks, one in four", (y // 4 % 2 == 0) & (x // 8 % 2 == 0), 1., .25), ("half of each block", x % 8 < 4, .5, 1.),
             ("3 % spread evenly", random.random(shape) < odds, even, 1 - (1 - odds) ** 32)]
    bad = 0
    for name, plane, lanes, blocks in cases:
        u, _, busy = share(plane)
        passed = abs(u - lanes) <= .002 and abs(busy - blocks) <= .01
        bad += not passed
        print("PASS" if passed else "FAIL", f"{name}: u {u:.4f} (known {lanes:.4f}), blocks {busy:.3f} (known {blocks:.3f})")
    return bad


if __name__ == "__main__":
    if sys.argv[1:] == ["selftest"]:
        sys.exit(1 if selftest() else 0)
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for path in sys.argv[1:]:
        u, pixels, blocks = share(np.load(path, mmap_mode="r"))
        print(f"{path}: u {u:.3f} (a list saves at most {1 - u:.1%} of the drawing), {pixels:.2%} of the pixels, {blocks:.1%} of the blocks")
