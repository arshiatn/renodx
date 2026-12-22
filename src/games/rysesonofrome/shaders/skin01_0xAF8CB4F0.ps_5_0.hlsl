// Ryse: Son of Rome skin blur, pass 2 of 2 (0xAF8CB4F0: 13 taps down over pass 1's 13 across, one bell curve a colour, a
// share of the unblurred light back, times the skin's colour; the draw adds it to the picture). Here (Softer Skin Light on;
// off: the game's own shader, addon.cpp): Burley's curve over the light, as wide per colour as the game's (skin_curve.hlsli).
#include "./skin_curve.hlsli"

Texture2D<float4> _tex3 : register(t3);  // specular (y)
Texture2D<float4> _tex4 : register(t4);  // the light before the blur, 0 off the skin

// As many light reads as the game's two passes.
static const uint POINT_COUNT = 26u;
// The fixed set's points come from a curve this much wider than the widest colour's. [OURS: from the curve itself the
// outermost point alone carries 4 % of the light; here 1 %.]
static const float FIXED_SPREAD = 1.5f;
// The fixed set's points past this many of the widest scatter distances read skin00's bell, moved in by its own spread (the
// light's mean square distance stays).
static const float BELL_FROM = 1.25f;

// R(r) x 8 pi r (finite at 0) for each colour's scatter distance.
float3 Curve(float radius, float3 scatter) {
  return (exp(-radius / scatter) + exp(-radius / (3.f * scatter))) / scatter;
}

// The radius, in scatter distances, past which `share` (0 excluded, to 1) of the curve's light falls: with y = exp(-r / 3d)
// y^3 + 3 y = 4 share, whose one real root is y = 2 sinh(asinh(2 share) / 3).
float CurveRadius(float share) {
  float root = log(2.f * share + sqrt(4.f * share * share + 1.f)) / 3.f;
  return -3.f * log(2.f * sinh(root));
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
  SkinSurface surface = ReadSkinSurface(v1.xy);
  if (surface.kind == SKIN_NONE) discard;
  float3 scatter = surface.scatter;
  float bell = surface.widest * SKIN_BELL_WIDTH;

  float3 light = 0.f;
  float3 weights = 0.f;
  [loop]
  for (uint i = 0u; i < POINT_COUNT; ++i) {
    float radius;
    float angle;
    float density;  // x 8 pi radius, as Curve
    bool read_bell = false;
    if (SKIN_RANDOM_POINTS) {
      // The colour whose curve gives the radius at random, the density the mean of the three.
      float3 random = Random(uint3(surface.pixel, uint(SI.ssao_frame) * POINT_COUNT + i));
      radius = CurveRadius(1.f - random.x) * scatter[uint(random.z * 3.f)];
      angle = 6.28318531f * random.y;
      density = dot(Curve(radius, scatter), 1.f / 3.f);
    } else {
      radius = CurveRadius(1.f - (float(i) + 0.5f) / float(POINT_COUNT)) * surface.widest * FIXED_SPREAD;
      angle = float(i) * SKIN_GOLDEN_ANGLE;
      density = Curve(radius, surface.widest * FIXED_SPREAD).x;
      read_bell = radius > BELL_FROM * surface.widest;
    }
    SkinPoint taken = TakeSkinPoint(surface, read_bell ? sqrt(radius * radius - SKIN_BELL_MEAN_SQUARE * bell * bell) : radius, angle);
    if (!taken.counts) continue;
    float distance;
    if (read_bell) {
      // Along the surface, over its depth half way. [OURS: one of these points stands for a wide piece of skin, so where the
      // plane only happens to cross another surface (the nose from the cheek) it would draw a bright line.]
      float half_gap = TakeSkinPoint(surface, 0.5f * radius, angle).depth_gap;
      distance = length(float2(0.5f * radius, half_gap)) + length(float2(0.5f * radius, taken.depth_gap - half_gap));
    } else {
      distance = length(float2(radius, taken.depth_gap));
    }
    float3 weight = Curve(distance, scatter) * (radius / (distance * density));
    light += weight * (read_bell ? _tex0.Load(int3(taken.pixel, 0)).rgb : _tex4.Load(int3(taken.pixel, 0)).rgb);
    weights += weight;
  }
  light = (weights > 0.f) ? light / weights : _tex4.Load(int3(surface.pixel, 0)).rgb;

  // The game's factor: the colour squared, less what the specular takes; the lighting multiplied its root in already, but
  // for kind 1.
  float3 color = _tex2.Load(int3(surface.pixel, 0)).rgb;
  float specular = _tex3.Load(int3(surface.pixel, 0)).y;
  float3 factor = color * color * max(0.f, 1.f - specular * specular);
  o0.rgb = light * ((surface.kind == 1u) ? factor : sqrt(factor));
  o0.a = 0.f;
}
