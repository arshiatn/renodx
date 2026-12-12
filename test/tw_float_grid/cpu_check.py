# float_grid.hlsli on the CPU (d_f16_audit_1212 rev 4; lane f16i_1212). Bars written 12-12 13:2x, before any run:
#  C0 the HLSL bit form (FloatGridUlp / FloatGridRound / FloatGridUp, f32 arithmetic as the GPU's: correctly rounded
#     mul / add, exact round_ne / ceil) == q1c_predict.py's grid_round (the log2 form the Q1c probe compiled) on every
#     pair of C2: 0 off.
#  C1 FloatGridRound, then the store's toward-zero conversion with saturation, == nearest even with saturation, over every
#     finite code of f16 / float11 / float10, every midpoint and the f32 values either side of it, + 1 M log-uniform f32
#     values (0..2^17, both signs for f16: D2's signed o2): 0 off (D2 / D3's B0 model).
#  C2 FloatGridAddSource (D5): the blender model of q1c_predict.py (the RTX 5090's: RTZ16 source, RNE16 sum, RTZ back)
#     stores RNE_t(f32(d + s)) on 100% of: q1c's pairs (d float11 codes [2^-10, 32) step 3 / float10 step 2, s / d
#     2^-10..2^10.5) and Q1c-N5's (d = 0, every float11 / float10 subnormal, d in [32, 2^15)), r / g and b; and on all 18
#     blender modes (source RTZ / RNE / f32, sum RTZ / RNE / f32, back RTZ / RNE: rvf16d2's d5_check.py set).
#  C3 POWER: the form without the step up (t - d) misses the 5090 model on >= 1 pair with s / d >= 16, else C2 cannot
#     see the step up (UNJUDGED).
# Exit 0 only with all of them. python -I cpu_check.py
import bisect
import math
import struct
import sys

import numpy as np

F32 = np.float32


def bits_of(x):
  return np.asarray(x, dtype=F32).view(np.uint32)


def from_bits(b):
  return np.asarray(b, dtype=np.uint32).view(F32)


def ulp_hlsl(v, bits):
  # asfloat(asuint(max(abs(v), 2^-14)) & 0x7F800000) * exp2(-bits)
  m = np.maximum(np.abs(v), F32(2.0**-14))
  return (from_bits(bits_of(m) & np.uint32(0x7F800000)) * F32(2.0**-bits)).astype(F32)


def inverse_hlsl(ulp):
  return from_bits(np.uint32(0x7F000000) - bits_of(ulp))


def round_hlsl(v, bits):
  v = np.asarray(v, dtype=F32)
  ulp = ulp_hlsl(v, bits)
  q = (v * inverse_hlsl(ulp)).astype(F32)
  return np.where(np.abs(v) < F32(65536.0), (np.rint(q) * ulp).astype(F32), v).astype(F32)


def up_hlsl(v, bits):
  v = np.asarray(v, dtype=F32)
  ulp = ulp_hlsl(v, bits)
  q = (v * inverse_hlsl(ulp)).astype(F32)
  return np.where(np.abs(v) < F32(65536.0), (np.ceil(q) * ulp).astype(F32), v).astype(F32)


def add_source_hlsl(light, added, bits):
  light = np.asarray(light, dtype=F32)
  total = round_hlsl((light + np.asarray(added, dtype=F32)).astype(F32), bits)
  return np.where(light < F32(65536.0), up_hlsl((total - light).astype(F32), 10), added).astype(F32)


# The formats' grids (non-negative finite codes), as q1c_predict.py.
def grid(mbits, max_code):
  g = []
  for c in range(max_code + 1):
    e, m = c >> mbits, c & ((1 << mbits) - 1)
    g.append(math.ldexp(m, -14 - mbits) if e == 0 else math.ldexp((1 << mbits) + m, e - 15 - mbits))
  return g


F16, F11, F10 = grid(10, 0x7BFF), grid(6, 0x7BF), grid(5, 0x3DF)
GRIDS = {10: F16, 6: F11, 5: F10}


def to_grid(g, v, mode):
  # mode 'rtz' / 'rne' (non-negative v), saturating at the largest finite value.
  if v >= g[-1]:
    return g[-1]
  c = bisect.bisect_right(g, v) - 1
  if mode == 'rne' and c < len(g) - 1:
    lo, hi = v - g[c], g[c + 1] - v
    if hi < lo or (hi == lo and c & 1):
      c += 1
  return g[c]


def signed_grid(g, v, mode):
  return math.copysign(to_grid(g, abs(v), mode), v)


def f32(x):
  return struct.unpack('f', struct.pack('f', x))[0]


def grid_round_q1c(v, bits, up):  # q1c_predict.py's
  ulp = 2.0 ** (math.floor(math.log2(max(v, 2.0**-14))) - bits)
  q = v / ulp
  return (math.ceil(q) if up else round(q)) * ulp


failures = []

# C1
rng = np.random.default_rng(1212)
for bits, g in GRIDS.items():
  codes = np.array(g, dtype=np.float64)
  mids = (codes[:-1] + codes[1:]) / 2
  m32 = mids.astype(F32)
  values = np.concatenate([codes.astype(F32), m32, np.nextafter(m32, F32(np.inf)), np.nextafter(m32, F32(0)),
                           (2.0 ** rng.uniform(-30, 17, 1_000_000)).astype(F32)])
  if bits == 10:
    values = np.concatenate([values, -values])
  rounded = round_hlsl(values, bits)
  off = 0
  for v, r in zip(values.tolist(), rounded.tolist()):
    stored = signed_grid(g, r, 'rtz') if math.isfinite(r) else r
    if stored != signed_grid(g, v, 'rne'):
      off += 1
      if off <= 3:
        print(f'  C1 bits {bits}: {v!r} rounded {r!r} stored {stored!r} want {signed_grid(g, v, "rne")!r}')
  print(f'C1 bits {bits}: {off} of {len(values)} off nearest even')
  if off:
    failures.append(f'C1 bits {bits}')

# C2 / C3 / C0 pairs: q1c's and N5's.
def pairs(mbits, step, g):
  out = []
  for code in range(5 << mbits, 20 << mbits, step):
    d = g[code]
    for k in range(41):
      u = -10 + 0.5 * k + ((code * 7 + k * 13) % 16) / 32
      out.append((d, f32(d * 2**u), u))
  n5 = [0.0] + [g[c] for c in range(1, 1 << mbits)] + [g[c] for c in range(20 << mbits, len(g), max(1, step))]
  for d in n5:
    for k in range(41):
      if d == 0.0:
        s = f32(2.0 ** (-24 + 0.7 * k))
        u = 99.0
      else:
        u = -10 + 0.5 * k
        s = f32(d * 2**u)
      if d + s < g[-1]:
        out.append((d, s, u))
  return out


SOURCE = ('rtz', 'rne', 'f32')
SUM = ('rtz', 'rne', 'f32')
BACK = ('rtz', 'rne')


def blend(g, d, src, source, total_mode, back):
  s16 = src if source == 'f32' else to_grid(F16, src, source)
  total = d + s16
  t16 = f32(total) if total_mode == 'f32' else to_grid(F16, f32(total), total_mode)
  return to_grid(g, t16, back)


for name, mbits, step in (('r/g', 6, 3), ('b', 5, 2)):
  g = GRIDS[mbits]
  data = pairs(mbits, step, g)
  d = np.array([p[0] for p in data], dtype=F32)
  s = np.array([p[1] for p in data], dtype=F32)
  fix = add_source_hlsl(d, s, mbits).tolist()
  c0 = 0
  c2_model = 0
  c2_modes = 0
  c3 = 0
  c3_judged = 0
  for (dd, ss, u), ff in zip(data, fix):
    ref = to_grid(g, f32(dd + ss), 'rne')
    t = grid_round_q1c(f32(dd + ss), mbits, False)
    q1c_fix = grid_round_q1c(t - dd, 10, True) if t > dd else 0.0
    if ff != q1c_fix:
      c0 += 1
    if blend(g, dd, ff, 'rtz', 'rne', 'rtz') != ref:
      c2_model += 1
    for source in SOURCE:
      for total_mode in SUM:
        for back in BACK:
          if blend(g, dd, ff, source, total_mode, back) != ref:
            c2_modes += 1
    if u >= 4 and u != 99.0:
      c3_judged += 1
      c3 += blend(g, dd, f32(t - dd), 'rtz', 'rne', 'rtz') != ref
  print(f'{name}: {len(data)} pairs; C0 bit form vs q1c form off {c0}; C2 5090 model misses {c2_model}, '
        f'18 modes misses {c2_modes}; C3 mutant misses {c3} of {c3_judged} (s / d >= 16)')
  if c0:
    failures.append(f'C0 {name}')
  if c2_model or c2_modes:
    failures.append(f'C2 {name}')
  if c3 == 0:
    failures.append(f'C3 {name} UNJUDGED')

if failures:
  print('FAIL: ' + '; '.join(failures))
  sys.exit(1)
print('ALL PASS (C0-C3)')
