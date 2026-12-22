// Ryse: Son of Rome skin blur, pass 2 of 2 (0xAF8CB4F0: 13 taps down over pass 1's 13 across, one bell curve a colour, a
// share of the unblurred light back, times the skin's colour; the draw adds it to the picture). Here (Softer Skin Light on;
// off: the game's own shader, addon.cpp): Burley's curve over the light from before the blur (skin_curve.hlsli), as wide per
// colour as the game's. The points lie on a disc on the surface (RtxcrSssGuide.md step 3: "geometry-normal-facing"), then
// go to the screen.
// SI.skin_curve 2, Ray Reconstruction on: NVIDIA's form, random points each pixel and frame (the denoiser cleans them), the
// colour whose curve gives the radius picked at random, weighted by the mean of the three densities.
// SI.skin_curve 1: one fixed set for all pixels. [OURS: nothing after this pass cleans the noise without Ray Reconstruction,
// and DLSS smears dots that change every frame.]
#include "./skin_curve.hlsli"

cbuffer PER_BATCH : register(b0)
{
  float4 SSSBlurDir : packoffset(c0);
  float4 PS_NearFarClipDist : packoffset(c1);
  float4 ViewSpaceParams : packoffset(c2);
}

Texture2D<float4> _tex1 : register(t1);  // depth, 0 - 1 of the far distance
Texture2D<float4> _tex2 : register(t2);  // the skin's colour (its root), the mark
Texture2D<float4> _tex3 : register(t3);  // specular (y)
Texture2D<float4> _tex4 : register(t4);  // the light before the blur, 0 off the skin

// As many light reads as the game's two passes.
static const uint POINT_COUNT = 26u;
static const float GOLDEN_ANGLE = 2.39996323f;
// The fixed set's points come from a curve this much wider than the widest colour's. [OURS: from the curve itself the
// outermost point alone carries 4 % of the light and draws a second edge beside a hard one; here 1 %.]
static const float FIXED_SPREAD = 1.5f;
// The least cosine between surface and view, as the game's.
static const float LEAST_FACING = 0.300000012f;

// Per kind. Scatter distance (d) of red, green and blue in the game's "mm". [OURS: the game has none; from the mean square
// spread of its 13 taps (14 d^2 for Burley's curve).] w: the game's width factor, its "mm" to real ones.
static const float4 SCATTER[3] = {
  float4(0.492f, 0.471f, 0.375f, 8.f),
  float4(0.492f, 0.375f, 0.343f, 1.f),
  float4(0.331f, 0.331f, 0.331f, 10.f),
};
// The game's share of unblurred light at strength 0, over 10. Burley's curve has its own sharp middle, so the share makes
// the curve narrower (the same mean square spread) and is not added again.
static const float3 UNBLURRED[3] = {
  float3(0.0299999993f, 0.0299999993f, 0.0799999982f),
  float3(0.0149999997f, 0.0199999996f, 0.0250000004f),
  float3(0.100000001f, 0.100000001f, 0.100000001f),
};

// The view ray (z 1) through a pixel's centre.
float3 PixelRay(int2 pixel, float2 size) {
  return float3((float2(pixel) + 0.5f) / size * ViewSpaceParams.xy + ViewSpaceParams.zw, 1.f);
}

float DepthMetres(int2 pixel) {
  return _tex1.Load(int3(pixel, 0)).x * PS_NearFarClipDist.y;
}

float3 SurfacePosition(int2 pixel, float2 size) {
  return PixelRay(pixel, size) * DepthMetres(pixel);
}

// The surface's step to the next pixel along one axis, from the side whose depth is nearer: no slope across an edge.
float3 SurfaceStep(int2 pixel, int2 axis, float3 position, float2 size) {
  float3 after = SurfacePosition(pixel + axis, size) - position;
  float3 before = position - SurfacePosition(pixel - axis, size);
  return (abs(after.z) < abs(before.z)) ? after : before;
}

// Uniform 0 - 1 (below 1). pcg3d: Jarzynski and Olano, "Hash Functions for GPU Rendering", JCGT 9 (3), 2020.
float3 Random(uint3 seed) {
  uint3 hash = seed * 1664525u + 1013904223u;
  hash.x += hash.y * hash.z;
  hash.y += hash.z * hash.x;
  hash.z += hash.x * hash.y;
  hash ^= hash >> 16u;
  hash.x += hash.y * hash.z;
  hash.y += hash.z * hash.x;
  hash.z += hash.x * hash.y;
  return float3(hash >> 8u) / 16777216.f;
}

void main(
  float4 v0 : SV_Position0,
  float4 v1 : TEXCOORD0,
  out float4 o0 : SV_Target0)
{
  float2 size;
  _tex1.GetDimensions(size.x, size.y);
  int2 pixel = int2(v1.xy * size);
  float4 skin = _tex2.Load(int3(pixel, 0));
  uint kind = SkinKind(skin.w);
  if (kind == SKIN_NONE) discard;
  float strength = SkinStrength(skin.w);

  // The surface, its normal at most LEAST_FACING's angle from the view.
  float3 position = SurfacePosition(pixel, size);
  float3 view = -normalize(position);
  float3 normal = normalize(cross(SurfaceStep(pixel, int2(1, 0), position, size), SurfaceStep(pixel, int2(0, 1), position, size)));
  float facing = dot(normal, view);
  if (facing < 0.f) {
    normal = -normal;
    facing = -facing;
  }
  if (facing < LEAST_FACING) {
    normal = LEAST_FACING * view + sqrt(1.f - LEAST_FACING * LEAST_FACING) * normalize(normal - facing * view);
  }
  // Duff et al., "Building an Orthonormal Basis, Revisited", JCGT 6 (1), 2017, for a normal toward the camera (-z).
  float slope = 1.f / (1.f - normal.z);
  float3 tangent = float3(1.f - normal.x * normal.x * slope, -normal.x * normal.y * slope, normal.x);
  float3 bitangent = float3(-tangent.y, normal.y * normal.y * slope - 1.f, -normal.y);

  float3 unblurred = min(1.f, (1.f - strength) * UNBLURRED[kind] * 10.f);
  float3 scatter = SCATTER[kind].rgb * sqrt(1.f - unblurred);
  float widest = max(scatter.r, max(scatter.g, scatter.b));
  // The game's "mm" to metres; its projection scale over the view ray's (1 where they are the same camera's).
  float metres = 0.001f * SCATTER[kind].w * ((kind == 1u) ? 1.f : strength)
                 * ((SSSBlurDir.x > 0.00100000005f) ? SSSBlurDir.x * abs(ViewSpaceParams.x) : SSSBlurDir.y * abs(ViewSpaceParams.y));

  float3 light = 0.f;
  float3 weights = 0.f;
  [loop]
  for (uint i = 0u; i < POINT_COUNT; ++i) {
    float radius;
    float angle;
    float density;  // x 8 pi radius, as SkinCurve
    if (SI.skin_curve == 2.f) {
      float3 random = Random(uint3(pixel, uint(SI.ssao_frame) * POINT_COUNT + i));
      radius = SkinCurveRadius(1.f - random.x) * scatter[uint(random.z * 3.f)];
      angle = 6.28318531f * random.y;
      density = dot(SkinCurve(radius, scatter), 1.f / 3.f);
    } else {
      radius = SkinCurveRadius(1.f - (float(i) + 0.5f) / float(POINT_COUNT)) * widest * FIXED_SPREAD;
      angle = float(i) * GOLDEN_ANGLE;
      density = SkinCurve(radius, widest * FIXED_SPREAD).x;
    }
    float3 disc_point = position + (radius * metres) * (cos(angle) * tangent + sin(angle) * bitangent);
    float2 uv = (disc_point.xy / disc_point.z - ViewSpaceParams.zw) / ViewSpaceParams.xy;
    int2 point_pixel = int2(floor(uv * size));
    if (any(point_pixel < 0) || any(point_pixel >= int2(size))) continue;
    // Only the same kind of skin: eyes, hair and cloth hold no such light (0: dark edges). NVIDIA's sample: only the same
    // instance and geometry, which this buffer does not name.
    if (SkinKind(_tex2.Load(int3(point_pixel, 0)).w) != kind) continue;

    // r with the depth between the surface there and the disc's plane, in real mm. [OURS: the game widens the blur along
    // the surface (SCATTER's w) but not in depth, so light does not cross from an arm to the chest behind it; NVIDIA's sample
    // has the instance test for that.]
    float plane_depth = dot(normal, position) / dot(normal, PixelRay(point_pixel, size));
    float depth_gap = 1000.f * (DepthMetres(point_pixel) - plane_depth);
    float distance = sqrt(radius * radius + depth_gap * depth_gap);
    float3 weight = SkinCurve(distance, scatter) * (radius / (distance * density));
    light += weight * _tex4.Load(int3(point_pixel, 0)).rgb;
    weights += weight;
  }
  light = (weights > 0.f) ? light / weights : _tex4.Load(int3(pixel, 0)).rgb;

  // The game's factor: the colour squared, less what the specular takes; the lighting multiplied its root in already, but
  // for kind 1.
  float specular = _tex3.Load(int3(pixel, 0)).y;
  float3 factor = skin.rgb * skin.rgb * max(0.f, 1.f - specular * specular);
  o0.rgb = light * ((kind == 1u) ? factor : sqrt(factor));
  o0.a = 0.f;
}
