# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""The Poisson-disk sets of sss_soft.hlsli's PCSS form (SSS_SOFT_PCSS): 36 search and 64 filter points in the unit disk.

Fernando 2005 section 4 counts (36 / 64); NVIDIA's PCSS integration whitepaper (Myers, Fernando, Bavoil 2008) p.7: with other
counts than its 16, "generate other Poisson disks that equal the number of samples". Mitchell's best candidate (1991): each
new point the farthest from the points so far of `CANDIDATES` x (points so far) uniform candidates; the first at (0, 0), as
the paper's own shader's grids hold offset 0 (shadow_PCSS.fx findBlocker / PCF_Filter). Fixed seeds: the same sets every run.
python -I -B poisson_disks.py prints the HLSL arrays and each set's minimum distance and radial spread.
"""

import math
import random

CANDIDATES = 64
# [OURS: the plain best candidate crowds the rim (64 points: 25-29 within radius sqrt(1/2), an even spread 32), so the PCF's
# average would weigh the disk's rim more; the rim as a neighbour 6 x a candidate's distance from it keeps the spread even
# (36: 19 inside, 64: 31) and the minimum distances at NRD's Poisson.hlsli notes (32: 0.26, 64: 0.18). Rim weights 0.75-4 and
# seeds 1-8 swept (L8 poisson_sweep.py); these seeds are the first that pass both.]
RIM_WEIGHT = 6.0
SETS = ((36, 7), (64, 3))  # (count, seed)


def UniformDisk(rng):
  while True:
    x, y = 2.0 * rng.random() - 1.0, 2.0 * rng.random() - 1.0
    if x * x + y * y <= 1.0:
      return x, y


def BestCandidate(count, seed):
  rng = random.Random(seed)
  points = [(0.0, 0.0)]
  while len(points) < count:
    best, best_distance = None, -1.0
    for _ in range(CANDIDATES * len(points)):
      candidate = UniformDisk(rng)
      rim = RIM_WEIGHT * (1.0 - math.hypot(*candidate))
      nearest = min([rim * rim] + [(candidate[0] - p[0]) ** 2 + (candidate[1] - p[1]) ** 2 for p in points])
      if nearest > best_distance:
        best, best_distance = candidate, nearest
    points.append(best)
  return points


for count, seed in SETS:
  points = BestCandidate(count, seed)
  minimum = min(math.dist(a, b) for i, a in enumerate(points) for b in points[i + 1:])
  inner = sum(1 for p in points if math.hypot(*p) <= math.sqrt(0.5))
  print(f"// {count}: min distance {minimum:.4f}, {inner} within radius sqrt(1/2) (an even spread: {count / 2:.0f})")
  for index in range(0, count, 4):
    print("  " + " ".join(f"float2({x:.8f}f, {y:.8f}f)," for x, y in points[index:index + 4]))
