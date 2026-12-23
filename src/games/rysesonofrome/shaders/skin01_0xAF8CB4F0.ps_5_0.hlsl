// Ryse: Son of Rome skin blur, pass 2 of 2 (0xAF8CB4F0: 13 taps down over pass 1's 13 across, one bell curve a colour, a
// share of the unblurred light back, times the skin's colour; the draw adds it to the picture). Here (Natural Skin Light on;
// off: the game's own shader, addon.cpp): Burley's curve over the light, as wide per colour as the game's, and the same share
// of the unblurred light back (skin_curve.hlsli).
#include "./skin_curve.hlsli"

Texture2D<float4> _tex3 : register(t3);  // specular (y)
Texture2D<float4> _tex4 : register(t4);  // the light before the blur, 0 off the skin
// skin_light.hpp's: a slice for each kind of skin, its light and share (skin_light_levels), from half the light's size down.
Texture2DArray<float4> skin_levels : register(t5);
SamplerState levels_sampler : register(s5);

// The fixed set: as many points as the game's two passes read.
static const uint POINT_COUNT = 26u;
// Random points a pixel and frame: the default of NVIDIA's sample (RTXCR, PathtracerUi.h:213). Test arm: 26.
static const uint RANDOM_POINT_COUNT = 1u;

// R(r) x 8 pi r (finite at 0) for each colour's scatter distance; exp(-r / d) is the cube of exp(-r / 3d).
float3 Curve(float radius, float3 scatter) {
  float3 tail = exp(-radius / (3.f * scatter));
  return (tail * tail * tail + tail) / scatter;
}

// The radius, in scatter distances, past which `share` (0 excluded, to 1) of the curve's light falls: with y = exp(-r / 3d)
// y^3 + 3 y = 4 share, whose one real root is y = 2 sinh(asinh(2 share) / 3).
float CurveRadius(float share) {
  float root = log(2.f * share + sqrt(4.f * share * share + 1.f)) / 3.f;
  return -3.f * log(2.f * sinh(root));
}

// The fixed set, drawn from the widest colour's curve, for a scatter distance of 1: a point's place (xy, the angles the golden
// ratio's), its radius (z), its density there (w, x 8 pi radius).
float4 FixedPoint(float i) {
  float radius = CurveRadius(1.f - (i + 0.5f) / float(POINT_COUNT));
  float2 direction;
  sincos(i * 2.39996323f, direction.y, direction.x);
  return float4(radius * direction, radius, Curve(radius, 1.f).x);
}
static const float4 FIXED_POINTS[POINT_COUNT] = {
  FixedPoint(0), FixedPoint(1), FixedPoint(2), FixedPoint(3), FixedPoint(4), FixedPoint(5), FixedPoint(6), FixedPoint(7), FixedPoint(8),
  FixedPoint(9), FixedPoint(10), FixedPoint(11), FixedPoint(12), FixedPoint(13), FixedPoint(14), FixedPoint(15), FixedPoint(16), FixedPoint(17),
  FixedPoint(18), FixedPoint(19), FixedPoint(20), FixedPoint(21), FixedPoint(22), FixedPoint(23), FixedPoint(24), FixedPoint(25),
};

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
  float3 color = _tex2.Load(int3(surface.pixel, 0)).rgb;
  // The share of the random points each colour's curve draws: the skin's colour, as in NVIDIA's library (RTXCR,
  // SubsurfaceScattering.hlsli:55).
  float3 drawn = color * color + 0.0001f;
  drawn /= dot(drawn, 1.f);

  // The frame's random numbers: one row a point, the last the coin's. (The point's own row with only its top bit turned is
  // not free of the point's radius in every second frame.)
  uint random_row = uint(SI.ssao_frame) * (RANDOM_POINT_COUNT + 1u);
  SkinSurface disc = surface;
  if (SKIN_BOTH_DISCS && Random(uint3(surface.pixel, random_row + RANDOM_POINT_COUNT)).x <= 0.5f) {
    // Faces the camera. The surface's normal stays: a point's surface is still held against the skin's own plane.
    disc.tangent = float3(1.f, 0.f, 0.f);
    disc.bitangent = float3(0.f, 1.f, 0.f);
  }

  float3 own_light = _tex4.Load(int3(surface.pixel, 0)).rgb;
  float3 light = 0.f;
  float3 weights = 0.f;
  float3 full_weights = 0.f;  // the random points', had each found this skin on the disc
  [loop]
  for (uint i = 0u; i < (SKIN_RANDOM_POINTS ? RANDOM_POINT_COUNT : POINT_COUNT); ++i) {
    float2 offset;
    float radius;
    float density;  // x 8 pi radius, as Curve
    if (SKIN_RANDOM_POINTS) {
      // The colour whose curve gives the radius at random, the density the mean of the three by the same shares. The radius
      // held off the curve's ends, where log rounds to 0 or infinity (3e-5 of the light lies past 30 d).
      float3 random = Random(uint3(surface.pixel, random_row + i));
      radius = clamp(CurveRadius(1.f - random.x), 0.001f, 30.f)
               * ((random.z < drawn.r) ? scatter.r : (random.z < drawn.r + drawn.g) ? scatter.g : scatter.b);
      sincos(6.28318531f * random.y, offset.y, offset.x);
      offset *= radius;
      float3 curve = Curve(radius, scatter);
      density = dot(curve, drawn);
      full_weights += curve / density;
    } else {
      offset = FIXED_POINTS[i].xy * surface.widest;
      radius = FIXED_POINTS[i].z * surface.widest;
      density = FIXED_POINTS[i].w / surface.widest;
    }
    SkinPoint taken = TakeSkinPoint(disc, offset);
    if (!taken.counts) continue;
    float distance;
    float4 there = float4(_tex4.Load(int3(taken.pixel, 0)).rgb, 1.f);  // the light, the skin's share
    if (SKIN_RANDOM_POINTS) {
      distance = radius;
    } else {
      distance = length(float2(radius, taken.depth_gap));
      // The point stands for 1 / (points x density) of the disc (GPU Gems 3, 20.4): the level whose texel is that large.
      float level = max(0.f, 0.5f * log2(taken.pixels * 25.1327412f * radius / (float(POINT_COUNT) * density)));
      float3 size;
      skin_levels.GetDimensions(size.x, size.y, size.z);
      float4 wide = skin_levels.SampleLevel(levels_sampler, float3(0.5f * taken.place / size.xy, surface.kind), max(0.f, level - 1.f));
      there = lerp(there, wide, saturate(level));
    }
    float3 weight = taken.same * Curve(distance, scatter) * (radius / (distance * density));
    light += weight * there.rgb;
    weights += weight * there.a;
  }
  if (SKIN_RANDOM_POINTS) {
    // Over the number of points, as NVIDIA's sample (RTXCR, subsurface.hlsli:401): over the sum of the weights one point would
    // give every colour the same light, from any depth. [OURS: what a point does not bring (not this skin, or another
    // surface) stays this pixel's own light; NVIDIA's sample drops it, which darkens the skin beside eyes and hair.]
    light = (light + max(0.f, full_weights - weights) * own_light) / float(RANDOM_POINT_COUNT);
  } else {
    light = (weights > 0.f) ? light / weights : own_light;
  }
  light = lerp(light, own_light, surface.unblurred);

  // The game's factor: the colour squared, less what the specular takes; the lighting multiplied its root in already, but
  // for kind 1.
  float specular = _tex3.Load(int3(surface.pixel, 0)).y;
  float3 factor = color * color * max(0.f, 1.f - specular * specular);
  o0.rgb = light * ((surface.kind == 1u) ? factor : sqrt(factor));
  o0.a = 0.f;
}
