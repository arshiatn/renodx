# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""Writes rt_lobe_weight.h: the mean weight E of a GGX lobe's samples (rt_path.hlsli LobeMeanWeight) and the part of it that Schlick's
rise carries (LobeShares), 64 x 64 R16G16_UNORM.

  python -I rt_lobe_weight.py [--check]    (--check: the committed header against the integral, exit 1 when they differ)

The samples: visible normals (rt_path.hlsli GgxVisibleNormal), reflected. Each weighs w = G2 / G1 (Smith, height-correlated:
GgxSampleWeight), 0 below the horizon. E(alpha, n.v) is the mean of w over the whole cap's draws, that is the lobe's integral
of D G2 / (4 n.v) over the directions above the horizon, whatever the sampler: the bounded cap's draws (Eto and Tokuyoshi,
NVIDIA's default, RTXPT Microfacet.hlsli sampleGGX_BVNDF) weigh w x (k n.v + t) / (n.v + t), their own density's, and have the
same mean. So sum(weight x light) / (draws x E), a draw below the horizon counted with nothing, has the mean
integral(D G2 light) / integral(D G2).

[NV: NRD-Sample TraceOpaque.cs.hlsl:792-794, Composition.cs.hlsl:177-188: weigh by G2 / G1, divide by the lobe's mean before the
denoiser, let the reflectance come back after it.] [OURS: a table of the exact integral, not NVIDIA's fit (NRD.hlsli:558-585):
there the same fit multiplies back and its error cancels, here the game multiplies by a factor of its own, so what E is off by
stays in the picture: the fit up to 4.8 % below alpha 0.1 and more above, this table 0.032 % at most over alpha 0.0016 to 1 and
n.v 0.001 to 1.] Its axes are ours too: x = sqrt(n.v (1 + alpha) / (n.v + alpha)), y = (sqrt(alpha) - 0.04) / 0.96, the corners on
texel centres (on n.v and the linear roughness, RTXPT's BRDFLUTGenerator.hlsl, this size is 5.9 % off at grazing smooth lobes).

W, the second number, is the same mean of w (1 - v.h)^5: with a Fresnel of F0 and F90 the lobe sends back F0 (E - W) + F90 W [NV:
vk_gltf_renderer 2026.12 bsdf_tables.h.slang:85-94, the split-sum table's two channels]. Stored is W - E (1 - n.v)^5 + 0.96 [OURS OP-648: only how
it is stored]: W itself is not smooth on E's columns, straight reads are up to 0.20 off at smooth lobes near the rim, these 0.0008.

The integral in the visible normals' own cap: z uniform over it, phi uniform. For one theta "the reflected ray rises above the
horizon" is linear in cos(phi), so its range is exact, and the two thetas where it starts and ends are known: Gauss-Legendre in
both, theta in three parts between them (3e-7 from a three times finer one).
"""
import pathlib
import sys

import numpy as np

SIZE = 64
LEAST_ALPHA = 0.0016  # rr_specular.hlsli MIRROR_ALPHA, the smoothest lobe of either form
STORED_ABOVE = 0.96  # keeps the second number between 0 and 1 (rt_lobe_shares.hlsli LobeShares takes it off)
HEADER = pathlib.Path(__file__).with_suffix(".h")


def smith_lambda(cosine, alpha):
  squared = np.maximum(cosine * cosine, 1e-30)
  return 0.5 * (np.sqrt(1.0 + alpha * alpha * (1.0 - squared) / squared) - 1.0)


def mean_weight(alpha, nv, points=40):
  """E and W of arrays of one length."""
  alpha = np.asarray(alpha, float).reshape(-1, 1, 1)
  nv = np.asarray(nv, float).reshape(-1, 1, 1)
  vx = np.sqrt(np.maximum(1.0 - nv * nv, 0.0))
  norm = np.sqrt((alpha * vx) ** 2 + nv**2)
  sx = alpha * vx / norm
  sz = nv / norm
  top = np.arccos(-sz)
  # The two thetas where the horizon leaves the circle of phi: the reflected direction in the view's plane, on either side.
  kinks = []
  for side in (1.0, -1.0):
    mx = (side + vx) / alpha
    k = 2.0 * (mx * sx + nv * sz) / np.maximum(mx * mx + nv * nv, 1e-300)
    kinks.append(np.clip(np.arccos(np.clip(k * nv - sz, -1.0, 1.0)), 0.0, top))
  bounds = [0.0 * top, np.minimum(*kinks), np.maximum(*kinks), top]
  nodes, node_weights = np.polynomial.legendre.leggauss(points)
  u = 0.5 * (nodes + 1.0)
  # sin^2: the square-root ends of each part become smooth.
  place = (np.sin(0.5 * np.pi * u) ** 2).reshape(1, -1, 1)
  slope = (0.5 * node_weights * np.pi * np.sin(0.5 * np.pi * u) * np.cos(0.5 * np.pi * u)).reshape(1, -1, 1)
  theta = np.concatenate([low + (high - low) * place for low, high in zip(bounds, bounds[1:])], axis=1)
  measure = np.concatenate([(high - low) * slope for low, high in zip(bounds, bounds[1:])], axis=1)
  s = np.sin(theta)
  measure = measure * s / (1.0 + sz)
  hz = np.maximum(np.cos(theta) + sz, 0.0)
  # Above the horizon: 2 (v.H) H.z > n.v |H|^2, that is a cos(phi) + b > 0.
  a = 2.0 * hz * vx * alpha * s - 2.0 * nv * alpha * alpha * s * sx
  b = 2.0 * hz * (vx * alpha * sx + nv * hz) - nv * (alpha * alpha * (s * s + sx * sx) + hz * hz)
  with np.errstate(divide="ignore", invalid="ignore"):
    edge = np.arccos(np.clip(np.where(a != 0.0, -b / a, np.where(b > 0.0, -1.0, 1.0)), -1.0, 1.0))
  low = np.where(a < 0.0, edge, 0.0)
  high = np.where(a < 0.0, np.pi, edge)
  phi = low + (high - low) * 0.5 * (nodes.reshape(1, 1, -1) + 1.0)
  phi_weights = (high - low) * 0.5 * node_weights.reshape(1, 1, -1)
  c = np.cos(phi)
  v_dot_h = vx * alpha * (s * c + sx) + nv * hz
  h_dot_h = alpha * alpha * (s * s + sx * sx + 2.0 * s * sx * c) + hz * hz
  nl = np.clip(2.0 * v_dot_h * hz / np.maximum(h_dot_h, 1e-30), 0.0, 2.0) - nv
  lambda_v = smith_lambda(nv, alpha)
  weight = np.where(nl > 0.0, (1.0 + lambda_v) / (1.0 + lambda_v + smith_lambda(np.maximum(nl, 1e-15), alpha)), 0.0)
  rise = np.maximum(1.0 - v_dot_h / np.sqrt(np.maximum(h_dot_h, 1e-30)), 0.0) ** 5
  # The whole cap's measure: pi (z uniform over it, phi over half the circle).
  return np.stack([np.sum(measure * phi_weights * share, axis=(1, 2)) / np.pi for share in (weight, weight * rise)], axis=-1)


def texels():
  steps = np.linspace(0.0, 1.0, SIZE)
  y, x = np.meshgrid(steps, steps, indexing="ij")
  alpha = (np.sqrt(LEAST_ALPHA) + (1.0 - np.sqrt(LEAST_ALPHA)) * y) ** 2
  ratio = np.minimum(x * x / (1.0 + alpha), 1.0 - 1e-12)  # n.v / (n.v + alpha)
  nv = np.clip(ratio * alpha / (1.0 - ratio), 1e-6, 1.0)
  exact = np.concatenate([mean_weight(alpha[row], nv[row]) for row in range(SIZE)])
  exact[:, 1] += STORED_ABOVE - exact[:, 0] * (1.0 - nv.reshape(-1)) ** 5
  return np.round(exact * 65535.0).astype(int).reshape(-1)


def header(values):
  lines = ["/*", " * Copyright (C) 2026 ArshiaTN", " * SPDX-License-Identifier: MIT", " */", "",
           "// Generated by rt_lobe_weight.py (its header says what the numbers are). Do not edit.",
           "#pragma once", "", "#include <array>", "#include <cstdint>", "", "namespace twattila::dlaa_helper::lobe_weight {", "",
           f"inline constexpr uint32_t SIZE = {SIZE};",
           "// Rows: y (the lobe's width); columns: x (the view); two numbers a texel. 65535: 1.",
           "inline constexpr std::array<uint16_t, size_t{SIZE} * SIZE * 2> TEXELS = {"]
  lines += ["    " + ", ".join(str(value) for value in values[at:at + 16]) + "," for at in range(0, len(values), 16)]
  lines += ["};", "", "}  // namespace twattila::dlaa_helper::lobe_weight", ""]
  return "\n".join(lines)


def main():
  values = texels()
  if "--check" in sys.argv[1:]:
    body = HEADER.read_text(encoding="utf-8").split("TEXELS = {")[1].split("}")[0]
    held = np.array([int(value) for value in body.replace("\n", " ").split(",") if value.strip()])
    worst = int(np.max(np.abs(held - values))) if len(held) == len(values) else -1
    print(f"{HEADER.name}: {len(held)} numbers, at most {worst} / 65535 from the integral")
    return 0 if 0 <= worst <= 1 else 1
  HEADER.write_text(header(values), encoding="utf-8", newline="\n")
  print(f"{HEADER.name}: {len(values)} numbers, {values.min() / 65535:.4f} to {values.max() / 65535:.4f}")
  return 0


if __name__ == "__main__":
  sys.exit(main())
