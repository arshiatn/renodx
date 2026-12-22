/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Specular Anti-Aliasing (Experimental; specular_aa.hpp): a copy of the G-buffer's specular texture with the gloss (x)
// lowered where the normals change inside a pixel, for the tiled lighting alone.
// src: Tokuyoshi, Kaplanyan 2019, Improved Geometric Specular Antialiasing (I3D), its isotropic screen-space form
// (listing 2): kernel = min(2 SIGMA2 (|dn/du|^2 + |dn/dv|^2), KAPPA) added to alpha^2, SIGMA2 0.15915494, KAPPA 0.18.
// Alpha^2 is Ryse's own, (1 - 0.7 gloss)^12 (0x52C5E005). [OURS: a compute pass has no ddx / ddy: of the two one-pixel
// differences along each axis the smaller, so an object's silhouette does not count as a rough surface.]
Texture2D<float4> normal_texture : register(t0);
Texture2D<float4> specular_texture : register(t1);
RWTexture2D<unorm float4> filtered : register(u0);

static const float SIGMA2 = 0.15915494f;
static const float KAPPA = 0.18f;

float3 WorldNormal(int2 pixel) {
  const float3 normal = normal_texture[pixel].xyz * 2.f - 1.f;
  return normal * rsqrt(max(dot(normal, normal), 1e-6f));
}

float SmallerChange(float3 normal, int2 before, int2 after) {
  const float3 first = WorldNormal(before) - normal;
  const float3 second = WorldNormal(after) - normal;
  return min(dot(first, first), dot(second, second));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  int width, height;
  normal_texture.GetDimensions(width, height);
  const int2 pixel = int2(id.xy);
  if (pixel.x >= width || pixel.y >= height) return;
  float4 specular = specular_texture[pixel];
  const float3 normal = WorldNormal(pixel);
  // At the screen's edge the one neighbor there is.
  const int2 before = int2(pixel.x > 0 ? pixel.x - 1 : pixel.x + 1, pixel.y > 0 ? pixel.y - 1 : pixel.y + 1);
  const int2 after = int2(pixel.x + 1 < width ? pixel.x + 1 : pixel.x - 1, pixel.y + 1 < height ? pixel.y + 1 : pixel.y - 1);
  const float variance = SIGMA2 * (SmallerChange(normal, int2(before.x, pixel.y), int2(after.x, pixel.y))
                                   + SmallerChange(normal, int2(pixel.x, before.y), int2(pixel.x, after.y)));
  const float alpha_squared = saturate(pow(1.f - 0.7f * specular.x, 12.f) + min(2.f * variance, KAPPA));
  // Never glossier than the game's.
  specular.x = min(specular.x, saturate((1.f - pow(alpha_squared, 1.f / 12.f)) / 0.7f));
  filtered[pixel] = specular;
}
