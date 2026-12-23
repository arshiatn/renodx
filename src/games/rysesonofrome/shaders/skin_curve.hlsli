// Natural Skin Light: Burley's diffusion profile. Christensen and Burley, "Approximate Reflectance Profiles for Efficient
// Subsurface Scattering", Pixar Technical Memo 15-04, 2015:
//   R(r) = (exp(-r / d) + exp(-r / 3d)) / (8 pi d r), its share of the light past r: exp(-r / d) / 4 + 3 exp(-r / 3d) / 4.
// Written from the paper's formulas; the form (points drawn from the curve on a disc on the surface, "geometry-normal-
// facing", then taken to the screen) is NVIDIA's RTX Character Rendering guide's (RtxcrSssGuide.md, Diffusion Profile and
// step 3). skin00 and skin01 take the places of the game's two passes. SI.skin_curve (addon.cpp):
//   2, Ray Reconstruction on: NVIDIA's form, random points each pixel and frame (it cleans their noise), all in skin01: on
//      the surface's disc (the guide's step 3, "geometry-normal-facing"; RTX Remix too, rtxcr_material.slangh:156: its coin,
//      :153, turns only the way from the disc to the skin), the curve taken at the point's radius on the disc
//      (SubsurfaceScattering.hlsli:94). As wide at every angle to the camera;
//   3, a test key: the form of NVIDIA's sample (RTXCR, subsurface.hlsli:319): a coin turns the disc itself to the camera,
//      which spreads light wider on skin turned away, 1.3 times at 60 degrees;
//   1: one fixed set for all pixels, on the surface's disc, all in skin01, each point reading the light at the level (mip)
//      whose texel is as large as the skin the point stands for: filtered importance sampling, Colbert and Krivanek,
//      "GPU-Based Importance Sampling", GPU Gems 3, chapter 20.4 (skin_light.hpp makes the levels). No noise, no bands:
//      nothing after these passes cleans noise without Ray Reconstruction.
#ifndef SRC_RYSESONOFROME_SKIN_CURVE_HLSLI_
#define SRC_RYSESONOFROME_SKIN_CURVE_HLSLI_

#include "../shared.h"

cbuffer PER_BATCH : register(b0)
{
  float4 SSSBlurDir : packoffset(c0);
  float4 PS_NearFarClipDist : packoffset(c1);
  float4 ViewSpaceParams : packoffset(c2);
}

Texture2D<float4> _tex0 : register(t0);  // skin00, skin_light_levels: the skin's light, 0 elsewhere
Texture2D<float4> _tex1 : register(t1);  // depth, 0 - 1 of the far distance
Texture2D<float4> _tex2 : register(t2);  // the skin's colour (its root), the mark

static const bool SKIN_RANDOM_POINTS = (SI.skin_curve >= 2.f);
static const bool SKIN_BOTH_DISCS = (SI.skin_curve == 3.f);

// How far from the disc a point's surface may lie to be the same skin, in metres: along the disc's normal (the way NVIDIA's
// rays go from it) its share falls from 1 at half of this to 0, along the view from 1 at this to 0 at twice (a turned rim
// before other skin). A fade, as Jimenez's "follow surface" (Separable Subsurface Scattering, 2015): a hard limit draws lines
// in the dark. [OURS, the lengths: NVIDIA's sample asks for the same instance and geometry (RTXCR, subsurface.hlsli:342), RTX
// Remix for the same material within twice the largest radius (rtxcr_material.slangh:182), which the game's buffers do not
// name. Without a limit dark skin 2 cm before lit skin takes 7.5 % of its light (test/tw_ryse_skin), an arm before a chest
// glows.]
static const float SKIN_SAME_SURFACE = 0.005f;
// The least cosine between surface and view, as the game's.
static const float SKIN_LEAST_FACING = 0.300000012f;
// Per kind. Scatter distance (d) of red, green and blue in the game's "mm". [OURS: the game has none; from the mean square
// spread of its 13 taps (14 d^2 for Burley's curve).] w: the game's width factor, its "mm" to real ones.
static const float4 SKIN_SCATTER[3] = {
  float4(0.492f, 0.471f, 0.375f, 8.f),
  float4(0.492f, 0.375f, 0.343f, 1.f),
  float4(0.331f, 0.331f, 0.331f, 10.f),
};
// The game's share of unblurred light at strength 0, over 10, given back as the game does: it is most of its warm edge (more
// of the blue stays, the red spreads).
static const float3 SKIN_UNBLURRED[3] = {
  float3(0.0299999993f, 0.0299999993f, 0.0799999982f),
  float3(0.0149999997f, 0.0199999996f, 0.0250000004f),
  float3(0.100000001f, 0.100000001f, 0.100000001f),
};

// The game's mark (_tex2's w): the kind of skin in its whole part, the strength in the rest; kind 3 has none.
static const uint SKIN_NONE = 3u;

float SkinStrength(float mark) {
  float steps = mark * 3.99900007f;
  return (steps < 3.f) ? frac(steps) : 0.f;
}

uint SkinKind(float mark) {
  return (SkinStrength(mark) < 0.00999999978f) ? SKIN_NONE : uint(mark * 3.99900007f);
}

// The view ray (z 1) through a pixel's centre.
float3 SkinPixelRay(int2 pixel, float2 size) {
  return float3((float2(pixel) + 0.5f) / size * ViewSpaceParams.xy + ViewSpaceParams.zw, 1.f);
}

float SkinDepth(int2 pixel) {
  return _tex1.Load(int3(pixel, 0)).x * PS_NearFarClipDist.y;
}

float3 SkinPosition(int2 pixel, float2 size) {
  return SkinPixelRay(pixel, size) * SkinDepth(pixel);
}

// The surface's step to the next pixel along one axis, from the side whose depth is nearer: no slope across an edge.
float3 SkinStep(int2 pixel, int2 axis, float3 position, float2 size) {
  float3 after = SkinPosition(pixel + axis, size) - position;
  float3 before = position - SkinPosition(pixel - axis, size);
  return (abs(after.z) < abs(before.z)) ? after : before;
}

struct SkinSurface {
  float2 size;  // the textures'
  int2 pixel;
  uint kind;  // SKIN_NONE: not skin, the rest not set
  float3 position;
  float3 normal;  // at most SKIN_LEAST_FACING's angle from the view
  float3 tangent;
  float3 bitangent;
  float3 scatter;  // the colours' scatter distances, in "mm"
  float widest;
  float3 unblurred;  // the share of the light the game leaves where it is
  float metres;  // of one "mm" along the surface
};

SkinSurface ReadSkinSurface(float2 uv) {
  SkinSurface surface = (SkinSurface)0;
  _tex1.GetDimensions(surface.size.x, surface.size.y);
  surface.pixel = int2(uv * surface.size);
  float mark = _tex2.Load(int3(surface.pixel, 0)).w;
  surface.kind = SkinKind(mark);
  if (surface.kind != SKIN_NONE) {
    float strength = SkinStrength(mark);

    surface.position = SkinPosition(surface.pixel, surface.size);
    float3 view = -normalize(surface.position);
    float3 normal = normalize(cross(SkinStep(surface.pixel, int2(1, 0), surface.position, surface.size),
                                    SkinStep(surface.pixel, int2(0, 1), surface.position, surface.size)));
    float facing = dot(normal, view);
    if (facing < 0.f) {
      normal = -normal;
      facing = -facing;
    }
    if (facing < SKIN_LEAST_FACING) {
      normal = SKIN_LEAST_FACING * view + sqrt(1.f - SKIN_LEAST_FACING * SKIN_LEAST_FACING) * normalize(normal - facing * view);
    }
    surface.normal = normal;
    // Duff et al., "Building an Orthonormal Basis, Revisited", JCGT 6 (1), 2017, for a normal toward the camera (-z).
    float slope = 1.f / (1.f - normal.z);
    surface.tangent = float3(1.f - normal.x * normal.x * slope, -normal.x * normal.y * slope, normal.x);
    surface.bitangent = float3(-surface.tangent.y, normal.y * normal.y * slope - 1.f, -normal.y);

    surface.unblurred = min(1.f, (1.f - strength) * SKIN_UNBLURRED[surface.kind] * 10.f);
    surface.scatter = SKIN_SCATTER[surface.kind].rgb;
    surface.widest = max(surface.scatter.r, max(surface.scatter.g, surface.scatter.b));
    // The game's "mm" to metres; its projection scale over the view ray's (1 where they are the same camera's).
    surface.metres = 0.001f * SKIN_SCATTER[surface.kind].w * ((surface.kind == 1u) ? 1.f : strength)
                     * ((SSSBlurDir.x > 0.00100000005f) ? SSSBlurDir.x * abs(ViewSpaceParams.x) : SSSBlurDir.y * abs(ViewSpaceParams.y));
  }
  return surface;
}

struct SkinPoint {
  int2 pixel;
  bool counts;
  float same;  // 1 near the disc, falling to 0 at SKIN_SAME_SURFACE from it
  float depth_gap;  // from the disc's plane to the surface there, along its normal, in "mm"
  float2 place;  // on the screen, in pixels
  float pixels;  // that one square "mm" of the disc covers there
};

// The point `offset` ("mm") from the middle of the disc on the surface, taken to the screen. Counts: only the same kind of
// skin (eyes, hair and cloth hold no such light, 0: dark edges) and the same surface (SKIN_SAME_SURFACE).
// depth_gap has the offset's unit: the fixed set's curve takes the distance through both (Golubev, "Efficient Screen-Space Subsurface
// Scattering Using Burley's Normalized Diffusion in Real-Time", SIGGRAPH 2018).
SkinPoint TakeSkinPoint(SkinSurface surface, float2 offset) {
  offset *= surface.metres;
  float3 disc_point = surface.position + offset.x * surface.tangent + offset.y * surface.bitangent;
  float2 uv = (disc_point.xy / disc_point.z - ViewSpaceParams.zw) / ViewSpaceParams.xy;
  SkinPoint taken;
  taken.place = uv * surface.size;
  taken.pixel = int2(floor(taken.place));
  taken.counts = all(taken.pixel >= 0) && all(taken.pixel < int2(surface.size))
                 && SkinKind(_tex2.Load(int3(taken.pixel, 0)).w) == surface.kind;
  float gap = dot(surface.normal, SkinPosition(taken.pixel, surface.size) - surface.position);
  float view_gap = gap / dot(surface.normal, SkinPixelRay(taken.pixel, surface.size));
  taken.same = saturate(2.f - max(2.f * abs(gap), abs(view_gap)) / SKIN_SAME_SURFACE);
  taken.counts = taken.counts && taken.same > 0.f;
  taken.depth_gap = gap / surface.metres;
  taken.pixels = surface.metres * surface.metres * abs(dot(surface.normal, disc_point)) * surface.size.x * surface.size.y
                 / (disc_point.z * disc_point.z * disc_point.z * abs(ViewSpaceParams.x * ViewSpaceParams.y));
  return taken;
}

#endif  // SRC_RYSESONOFROME_SKIN_CURVE_HLSLI_
