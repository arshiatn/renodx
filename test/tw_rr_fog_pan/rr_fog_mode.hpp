// HARNESS_RR_FOG=<file of runs> (R-2586 test F, R-2587 test K; N\guid\final\brief.md section 2; SKGF 12-26): Ray Reconstruction on
// fine squares behind the game's battle fog, and on crowns whose leaves are smaller than a pixel. No rays: compute shaders make the
// inputs, 4K out. Needs HARNESS_RR_EXTRA=3 and HARNESS_RR_FOG_TREE=<worktree>: the fog is that tree's rt_battle_fog.hlsli, the pass
// over the guides that tree's aa_rr_guides_last.cs_5_0.hlsl, both compiled from its files as they stand.
// One run a line: <scene> <cell> <arm> <seed> [keep], 64 frames, the last 32 measured. '#' starts a comment.
// Scene haze | black (test F): a round wall about the eye (one way through the fog for the whole picture) of dark and light squares,
//   4.37 pixels wide; left half in shade, right half in the sun; the sky's light on it from one ray a pixel a frame (-log(1 - u), the
//   noise of rr_puff_mode.hpp). haze: weather\rome_med\default\land\day\fog\default_attila, a blue-gray fog; black:
//   weather\simon\rainstormy_001, fog colour 0, all its light the sky's (N\guid\work\env_colour.tsv).
//   Cells: f0 f10 f30 f60 f90 (the fog's opacity; the wall stands where the weather's own curve gives it; f0: the same numbers without
//   any amount), a60 (60 %, 15 % noise in the fog's own light, blocks of 2 x 2 pixels, new every frame), c60 (a smoke card before it),
//   m60 (the card moves 4 pixels a frame).
//   Arms: none; pass (the add-on's pass as it stands); colour (its reflectance = the fog's colour alone); turned (planted: T turned
//   round); clean (none, without any noise). With RENODX_TW_TEST_RR_INPUT=fog_pair, NVIDIA's own fog input: pair; pair_pass (the fogged
//   guides beside it, a report); after (planted: the picture after the fog handed as the one before it); last (planted: the picture
//   before the fog of the frame before).
//   Cells of the flat wall (Z133; N\skgt\review.md section 5): s30 s60 s90 (still) and p30 p60 p90 (the camera pans half a pixel a frame) with
//   squares of 40 pixels, t60 and u60 (still, pan) with those of 4.37. A plane across the look; the fog's opacity is the cell's in the middle.
//   Measured: the middle half of the width (there it is within .05 of it) without the four columns of tiles about the edge of the shade.
//   Arms: none, pass, colour as above; planted: swapped (each square's guide has the OTHER square's colour, then the pass), shifted (the
//   guide's squares half a square to the side, then the pass), stuck (none, and no motion handed in the pan); input (Ray Reconstruction left
//   out, its noisy colour itself is measured: what the measures say of it is known by calculation).
//   A fifth word `clean`: without noise; its last pictures are kept, and the noisy runs of the same arm behind it are held against them.
//   Printed for each half (RR FOG half): error and flicker as below; cost, cost_flicker: the same of what the noise changed, run less the
//   arm's own clean run (-1: none before it); pattern: light over dark square, output over truth, 8 pixels and more from an edge.
// Scene crown (test K): cells s100 p100 s50 p50 (still, or a pan of half an output pixel a frame; 4K DLAA, or DLSS Performance).
//   Arms: true, gray (the pass with the pixel's angle), gray_display (planted: the angle taken from the display's height).
// Truth: the same scene without noise, 64 samples an output pixel (the crowns 4096).
// Printed for each run: the error mean |out - truth| / mean truth over all channels (also shade and sun apart), its signed mean, the
// flicker mean |r(f) - r(f - 1)| / mean truth with r = out - truth at the same place of the surface (in the pan r(f - 2): a whole pixel),
// the card's rim, the error of the tiles about the card alone, a hash of the output of all 64 frames. The bars are read by judge.py: exit 1 only where Ray Reconstruction or a control of the inputs failed.
namespace rr_fog {

constexpr int FRAMES = 64;
constexpr int FIRST = 32;
constexpr UINT TILE = 40;
constexpr UINT TILES_X = WIDTH / TILE;
constexpr UINT TILES_Y = HEIGHT / TILE;
constexpr UINT TILE_WORDS = 16;
constexpr UINT TRUTH_WIDTH = WIDTH + (FRAMES / 2) + 1;
constexpr UINT CARD_SIDE = 1024;
constexpr float CARD_RADIUS = 360.f;
constexpr float SQUARE_PIXELS = 4.37f;
constexpr float FLAT_SQUARE_PIXELS = 40.f;
constexpr float FLAT_PHASE = 0.334f;  // the squares' edges stand on no pixel's and no tile's edge
constexpr uint32_t FLAT_INNER = 8;    // pixels from an edge
constexpr int KEPT_FIRST = FIRST - 2;
constexpr float LEAF_PIXELS = 0.3f;
constexpr float CROWN_DISTANCE = 300.f;
constexpr float EYE_HEIGHT = 300.f;  // over the height fog's top everywhere on the wall
constexpr std::array<double, 3> LIGHT_SQUARE = {0.62, 0.56, 0.45};
constexpr std::array<double, 3> DARK_SQUARE = {0.05, 0.045, 0.04};
constexpr double SQUARE_SPECULAR = 0.04;
constexpr float FOG_MARK = 2.f;       // rt_battle_fog.hlsli BATTLE_FOG_MARK
constexpr UINT FOG_TEXEL = 10;        // BATTLE_FOG_TEXEL

constexpr std::string_view SCENE = R"(
#define BATTLE_FOG_CURVE_ONLY
#include "./rt_battle_fog.hlsli"
cbuffer constants : register(b0) {
  float3 g_eye; uint g_frame;
  float2 g_jitter; float2 g_last_jitter;
  float2 g_scale; float2 g_size;
  float g_near; float g_far; float g_distance; float g_cell;   // the wall's radius or the crowns' plane; a square's or a leaf's side
  float3 g_direct; uint g_seed;
  float3 g_sky; uint g_flags;
  float2 g_card; float g_card_radius; float g_motion;          // the pan's motion in input pixels
  float2 g_offset; uint g_top;                                 // the truth's: pixels beside the texel, its first row
  float g_phase;                                                // the flat wall's, in squares
};
#define LIGHT_NOISE 1u
#define FOG_NOISE 2u
#define CARD 4u
#define BEFORE_IS_AFTER 8u
#define BEFORE_IS_LAST 16u
#define FLAT 32u
#define SWAPPED 64u
#define SHIFTED 128u
Texture2D<float4> t_sun : register(t0);

uint Hash(uint value) {
  const uint state = value * 747796405u + 2891336453u;
  const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
  return (word >> 22u) ^ word;
}
float Random(uint2 pixel, uint salt, uint frame) { return Hash(Hash(Hash(pixel.x ^ (salt << 20)) + pixel.y) + frame + (g_seed * 7919u)) / 4294967296.f; }
float Cell(int3 cell) { return Hash(Hash(Hash(asuint(cell.x)) ^ asuint(cell.y)) ^ asuint(cell.z)) / 4294967296.f; }
// One ray's worth of a light whose mean is 1.
float OneRay(uint2 pixel, uint frame) { return ((g_flags & LIGHT_NOISE) != 0u) ? -log(1.f - Random(pixel, 2u, frame) * 0.99999f) : 1.f; }

struct Seen {
  float3 light;       // without the fog
  float3 fogged;
  float3 albedo;
  float3 specular;
  float3 normal;
  float roughness;
  float view;         // the depth along the look; 0: the sky
  float inside;       // counted in the measures
  bool square;        // the light one
  bool square_beside; // half a square to the side
};

float3 RayOf(float2 at) {
  const float2 ndc = float2(at.x / g_size.x * 2.f - 1.f, 1.f - at.y / g_size.y * 2.f);
  return normalize(float3(ndc / g_scale, 1.f));
}

#if defined(CROWNS)
Seen SeenAt(float2 at, float ray_light, float fog_light) {
  Seen seen = (Seen)0;
  const float3 ray = RayOf(at);
  const float2 place = g_eye.xy + ray.xy / ray.z * g_distance;
  const float2 from = (frac(place / 64.f) - 0.5f) * 64.f;
  const float out_of = length(from) / 29.f;
  seen.inside = (out_of < 1.f) ? 1.f : 0.f;
  const float cover = 0.8f * (1.f - smoothstep(0.8f, 1.f, out_of));
  const int2 leaf = int2(floor(place / g_cell));
  seen.light = g_sky;
  seen.albedo = 0.5f;  // the sky's guides: RR guide 3.4.1 to 3.4.4's defaults
  [loop] for (int layer = 0; layer < 2; ++layer) {
    const int salt = layer * 8;
    if (Cell(int3(leaf, 1 + salt)) >= cover) continue;
    seen.albedo = lerp(float3(0.03f, 0.06f, 0.015f), float3(0.12f, 0.22f, 0.05f), Cell(int3(leaf, 2 + salt)));
    seen.light = seen.albedo * ((layer == 0) ? (g_direct * Cell(int3(leaf, 3)) + g_sky * ray_light) : (g_sky * (0.3f * ray_light)));
    seen.normal = normalize(float3(Cell(int3(leaf, 4 + salt)) * 2.f - 1.f, Cell(int3(leaf, 5 + salt)), -1.f));
    seen.specular = 0.04f;
    seen.roughness = 0.9f;
    seen.view = g_distance;
    break;
  }
  seen.fogged = seen.light;
  return seen;
}
#else
Seen SeenAt(float2 at, float ray_light, float fog_light) {
  Seen seen = (Seen)0;
  const float3 ray = RayOf(at);
  const float level = length(ray.xz);
  const bool plane = (g_flags & FLAT) != 0u;
  const float way = g_distance / (plane ? ray.z : level);
  const float2 on = plane ? float2(g_eye.x + ray.x * way, ray.y * way) : float2(g_distance * atan2(ray.x, ray.z), ray.y * way);
  const float2 squares = on / g_cell + float2(g_phase, g_phase * 0.57f);
  const int2 cell = int2(floor(squares));
  seen.inside = 1.f;
  seen.square = ((cell.x + cell.y) & 1) != 0;
  seen.square_beside = ((int(floor(squares.x + 0.5f)) + cell.y) & 1) != 0;
  seen.albedo = seen.square ? float3(LIGHT_SQUARE) : float3(DARK_SQUARE);
  seen.specular = SQUARE_SPECULAR;
  seen.normal = plane ? float3(0.f, 0.f, -1.f) : (float3(-ray.x, 0.f, -ray.z) / level);
  seen.roughness = 0.9f;
  seen.view = way * ray.z;
  // An upright wall sees half of the sky the fog is lit by [ours]: with all of it the pass would divide the shade to one even colour.
  seen.light = seen.albedo * (((on.x >= 0.f) ? g_direct : (float3)0.f) + g_sky * (0.5f * ray_light));
  // battlefog00_0xA6A0F887: the fog's sun-lit colour, the sky's share between the two by its amount and blend; its opacity over all.
  const float4 a = t_sun[uint2(BATTLE_FOG_TEXEL, 0)];
  const float4 b = t_sun[uint2(BATTLE_FOG_TEXEL + 1u, 0)];
  const float4 c = t_sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)];
  const float2 fog = BattleFogOf(a, b, c, way, plane ? (way * level) : g_distance, g_eye.y + on.y);
  seen.fogged = lerp(seen.light, lerp(a.rgb, g_sky, saturate(2.f * fog.y * c.y)) * fog_light, fog.x);
  return seen;
}
#endif
float3 WithCard(float3 below, float2 at) {
  if ((g_flags & CARD) == 0u) return below;
  const float cover = 0.6f * (1.f - smoothstep(g_card_radius - 12.f, g_card_radius + 12.f, length(at - g_card)));
  return (cover > 0.f) ? lerp(below, g_sky * 0.9f, cover) : below;
}

#if defined(TRUTH)
RWTexture2D<float4> t_truth : register(u0);
[numthreads(8, 8, 1)]
void main(uint2 id : SV_DispatchThreadID) {
  const uint2 texel = id + uint2(0u, g_top);
  float3 sum = 0.f;
  float inside = 0.f;
  float light_square = 0.f;
  [loop] for (uint y = 0u; y < TRUTH; ++y) {
    float3 row = 0.f;
    [loop] for (uint x = 0u; x < TRUTH; ++x) {
      const float2 at = float2(texel) + g_offset + (float2(x, y) + 0.5f) / float(TRUTH);
      const Seen seen = SeenAt(at, 1.f, 1.f);
      row += WithCard(seen.fogged, at);
      inside += seen.inside;
      light_square += seen.square ? 1.f : 0.f;
    }
    sum += row;
  }
  // w: 0 not counted; 1 the dark square alone, 2 the light one alone, between them an edge.
  t_truth[texel] = float4(sum / float(TRUTH * TRUTH), (inside == float(TRUTH * TRUTH)) ? (1.f + light_square / float(TRUTH * TRUTH)) : 0.f);
}
#elif defined(COLOURS)
RWTexture2D<float4> t_colour : register(u0);
RWTexture2D<float4> t_before : register(u1);      // before what is see-through: the fog in it, the card not
RWTexture2D<float4> t_before_fog : register(u2);
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(g_size))) return;
  const float2 at = float2(pixel) + 0.5f - g_jitter;
  float fog_light = 1.f;
  if ((g_flags & FOG_NOISE) != 0u) {
    const uint2 block = pixel / 2u;
    fog_light = max(1.f + 0.15f * sqrt(-2.f * log(1.f - Random(block, 3u, g_frame) * 0.99999f)) * cos(6.2831853f * Random(block, 4u, g_frame)), 0.f);
  }
  const Seen seen = SeenAt(at, OneRay(pixel, g_frame), fog_light);
  t_colour[pixel] = float4(WithCard(seen.fogged, at), 1.f);
  t_before[pixel] = float4(seen.fogged, 1.f);
  float3 before_fog = seen.light;
  if ((g_flags & BEFORE_IS_AFTER) != 0u) before_fog = seen.fogged;
  if ((g_flags & BEFORE_IS_LAST) != 0u && g_frame > 0u) before_fog = SeenAt(float2(pixel) + 0.5f - g_last_jitter, OneRay(pixel, g_frame - 1u), 1.f).light;
  t_before_fog[pixel] = float4(before_fog, 1.f);
}
#else
RWTexture2D<float> t_depth : register(u0);
RWTexture2D<float2> t_motion : register(u1);
RWTexture2D<float4> t_diffuse : register(u2);
RWTexture2D<float4> t_specular : register(u3);
RWTexture2D<float4> t_normals : register(u4);
RWTexture2D<unorm float> t_roughness : register(u5);
[numthreads(8, 8, 1)]
void main(uint2 pixel : SV_DispatchThreadID) {
  if (any(pixel >= uint2(g_size))) return;
  Seen seen = SeenAt(float2(pixel) + 0.5f - g_jitter, 1.f, 1.f);
#if !defined(CROWNS)
  if ((g_flags & SWAPPED) != 0u) seen.albedo = seen.square ? float3(DARK_SQUARE) : float3(LIGHT_SQUARE);
  if ((g_flags & SHIFTED) != 0u) seen.albedo = seen.square_beside ? float3(LIGHT_SQUARE) : float3(DARK_SQUARE);
#endif
  t_depth[pixel] = (seen.view == 0.f) ? 1.f : g_far * (seen.view - g_near) / (seen.view * (g_far - g_near));
  t_motion[pixel] = float2((seen.view == 0.f) ? 0.f : g_motion, 0.f);
  t_diffuse[pixel] = float4(seen.albedo, 1.f);
  t_specular[pixel] = float4(seen.specular, 1.f);
  t_normals[pixel] = float4(seen.normal, 0.f);
  t_roughness[pixel] = seen.roughness;
}
#endif
)";

// The output against the truth: what is left goes into t_left; the sums of each tile of 40 x 40 pixels into the frame's part of `sums`.
constexpr std::string_view MEASURE = R"(
Texture2D<float4> t_output : register(t0);
Texture2D<float4> t_truth : register(t1);
Texture2D<float4> t_left_before : register(t2);  // one frame ago, in the pan two
Texture2D<float4> t_clean : register(t3);        // this frame of the same arm without noise
Texture2D<float4> t_cost_before : register(t4);
RWTexture2D<float4> t_left : register(u0);
RWByteAddressBuffer sums : register(u1);
RWTexture2D<float4> t_cost : register(u2);
cbuffer constants : register(b0) { uint g_frame; uint g_truth_at; uint g_moved; uint g_inner; };
uint Mix(uint value) {
  value = (value ^ (value >> 16)) * 0x7FEB352Du;
  value = (value ^ (value >> 15)) * 0x846CA68Bu;
  return value ^ (value >> 16);
}
[numthreads(1, 1, 1)]
void main(uint2 tile : SV_DispatchThreadID) {
  float error = 0.f, light = 0.f, over = 0.f, flicker = 0.f, counted = 0.f, cost_error = 0.f, cost_flicker = 0.f;
  float4 inner = 0.f;  // light squares: output, truth; dark ones: output, truth
  uint2 hash = 0u;
  [loop] for (uint y = 0u; y < TILE; ++y) {
    [loop] for (uint x = 0u; x < TILE; ++x) {
      const uint2 pixel = tile * TILE + uint2(x, y);
      const float4 seen = t_output[pixel];
      const uint4 bits = f32tof16(seen);
      const uint place = pixel.y * 3840u + pixel.x;
      hash += uint2(Mix(Mix(bits.x | (bits.y << 16)) + place), Mix(Mix(bits.z | (bits.w << 16)) + place * 3u + 1u));
      const float4 truth = t_truth[pixel + uint2(g_truth_at, 0u)];
      const float3 left = seen.rgb - truth.rgb;
      t_left[pixel] = float4(left, 1.f);
      const float3 cost = seen.rgb - t_clean[pixel].rgb;
      t_cost[pixel] = float4(cost, 1.f);
      const uint2 then = pixel + uint2(g_moved, 0u);
      if (truth.a == 0.f || then.x >= 3840u) continue;
      error += dot(abs(left), 1.f);
      light += dot(truth.rgb, 1.f);
      over += dot(left, 1.f);
      flicker += dot(abs(left - t_left_before[then].rgb), 1.f);
      counted += 1.f;
      cost_error += dot(abs(cost), 1.f);
      cost_flicker += dot(abs(cost - t_cost_before[then].rgb), 1.f);
      if (g_inner == 0u || (truth.a != 1.f && truth.a != 2.f)) continue;
      const int2 at = int2(pixel) + int2(g_truth_at, 0);
      const int reach = int(g_inner);
      if (t_truth[at + int2(reach, reach)].a != truth.a || t_truth[at + int2(-reach, reach)].a != truth.a || t_truth[at + int2(reach, -reach)].a != truth.a
          || t_truth[at + int2(-reach, -reach)].a != truth.a) continue;
      const float2 both = float2(dot(seen.rgb, 1.f), dot(truth.rgb, 1.f));
      inner += (truth.a == 2.f) ? float4(both, 0.f, 0.f) : float4(0.f, 0.f, both);
    }
  }
  const uint at = ((g_frame * TILES_Y + tile.y) * TILES_X + tile.x) * 64u;
  sums.Store4(at, asuint(float4(error, light, over, flicker)));
  sums.Store4(at + 16u, uint4(hash, asuint(counted), 0u));
  sums.Store4(at + 32u, asuint(inner));
  sums.Store4(at + 48u, uint4(asuint(cost_error), asuint(cost_flicker), 0u, 0u));
}
)";

// The same about the card's own middle, summed over the measured frames.
constexpr std::string_view CARD_SUMS = R"(
Texture2D<float4> t_output : register(t0);
Texture2D<float4> t_truth : register(t1);
RWTexture2D<float> t_over : register(u0);
RWTexture2D<float> t_light : register(u1);
cbuffer constants : register(b0) { int2 g_corner; uint2 g_padding; };
[numthreads(8, 8, 1)]
void main(uint2 id : SV_DispatchThreadID) {
  const uint2 pixel = uint2(int2(id) + g_corner);
  const float3 truth = t_truth[pixel].rgb;
  t_over[id] += dot(t_output[pixel].rgb - truth, 1.f);
  t_light[id] += dot(truth, 1.f);
}
)";

struct Constants {
  std::array<float, 3> eye;
  uint32_t frame;
  std::array<float, 2> jitter;
  std::array<float, 2> last_jitter;
  std::array<float, 2> scale;
  std::array<float, 2> size;
  float near_plane;
  float far_plane;
  float distance;
  float cell;
  std::array<float, 3> direct;
  uint32_t seed;
  std::array<float, 3> sky;
  uint32_t flags;
  std::array<float, 2> card;
  float card_radius;
  float motion;
  std::array<float, 2> offset;
  uint32_t top;
  float phase;
};
static_assert(sizeof(Constants) == 128);
enum : uint32_t { LIGHT_NOISE = 1, FOG_NOISE = 2, CARD = 4, BEFORE_IS_AFTER = 8, BEFORE_IS_LAST = 16, FLAT = 32, SWAPPED = 64, SHIFTED = 128 };

// A weather as its file has it (N\guid\work\env_colour.tsv) and the sky's light, which the file does not have [ours].
struct Weather {
  std::array<double, 3> colour;
  std::array<double, 3> sun;  // times its scale
  double elevation;           // degrees
  double distance_start;
  double distance_strength;
  double distance_scale;
  double height_top;
  double height_strength;
  double clear_distance;
  double colour_blend;
  std::array<float, 3> sky;
};
constexpr Weather HAZE = {.colour = {0.486275, 0.568627, 0.835294}, .sun = {2.5, 1.9705875, 1.539215}, .elevation = 25.199997, .distance_start = 0.48,
                          .distance_strength = 0.84, .distance_scale = 0.92, .height_top = 30.0, .height_strength = 0.36, .clear_distance = 100.0,
                          .colour_blend = 0.77, .sky = {0.55f, 0.65f, 0.85f}};
constexpr Weather BLACK = {.colour = {0.0, 0.0, 0.0}, .sun = {1.399216, 1.3050976, 1.6}, .elevation = 39.599991, .distance_start = 0.0,
                           .distance_strength = 0.18, .distance_scale = 0.99, .height_top = 0.0, .height_strength = 0.0, .clear_distance = 50.0,
                           .colour_blend = 1.0, .sky = {0.30f, 0.33f, 0.38f}};

// The fog's four texels as rt_fog_numbers.cs_5_0.hlsl writes them from the game's own constants, Fog Strength 1.
struct Numbers {
  std::array<std::array<double, 4>, 4> texels;
  double Opacity(double way, double across, double end_height, double* amount_out = nullptr) const {
    const auto& [a, b, c, own] = texels;
    const auto saturate = [](double value) { return (value > 0.0) ? std::min(value, 1.0) : 0.0; };
    const double low = (a[3] == 0.0) ? 0.0 : saturate((a[3] - end_height) / a[3]);
    const double amount = (b[0] * (low * low * (3.0 - (2.0 * low)))) + saturate(b[3] - (b[3] / std::exp2(1.44269502 * ((way * b[1]) + b[2]))));
    const double clear = std::min(across * c[0], 1.0);
    if (amount_out != nullptr) *amount_out = amount;
    return saturate(clear * clear * (3.0 - (2.0 * clear)) * amount);
  }
};
Numbers NumbersOf(const Weather& weather, bool any_fog) {
  const double height = 1.5 * std::sin(weather.elevation * 3.14159265358979 / 180.0);
  const auto saturate = [](double value) { return std::clamp(value, 0.0, 1.0); };
  return {.texels = {{{weather.colour[0] * weather.sun[0] * height, weather.colour[1] * weather.sun[1] * height, weather.colour[2] * weather.sun[2] * height, weather.height_top},
                      {any_fog ? weather.height_strength : 0.0, 1.0 / std::max(1000.0 * (1.0 - saturate(weather.distance_strength)), 1e-6),
                       ((1.0 - saturate(weather.distance_start)) * 8.0) - 4.0, any_fog ? weather.distance_scale : 0.0},
                      {1.0 / std::max(0.001, weather.clear_distance), weather.colour_blend, 1.0, double{FOG_MARK}},
                      {weather.colour[0], weather.colour[1], weather.colour[2], 0.0}}}};
}

struct Row {
  std::string scene;
  std::string cell;
  std::string arm;
  uint32_t seed = 0;
  bool keep = false;
  bool clean = false;
  bool flat = false;
};

// A value as an R11G11B10_FLOAT channel keeps it (cut toward zero), as its code; `blue`: 5 bits of mantissa instead of 6.
int CodeOf(double value, bool blue) {
  if (value < 0x1p-14) return static_cast<int>(value / (blue ? 0x1p-19 : 0x1p-20));
  return static_cast<int>((std::bit_cast<uint32_t>(static_cast<float>(value)) - ((127u - 15u) << 23)) >> (blue ? 18 : 17));
}
std::array<int, 3> CodesOf(uint32_t word) { return {static_cast<int>(word & 0x7FFu), static_cast<int>((word >> 11) & 0x7FFu), static_cast<int>(word >> 22)}; }
double ValueOf(int code, bool blue) {
  const int bits = blue ? 5 : 6;
  const int exponent = code >> bits;
  const double part = static_cast<double>(code & ((1 << bits) - 1)) / (1 << bits);
  return (exponent == 0) ? std::ldexp(part, -14) : std::ldexp(1.0 + part, exponent - 15);
}

int Run(ID3D11Device* device, ID3D11DeviceContext* context) {
  auto& b = bridge::bridge;
  constexpr uint32_t LAYER_BIT = 1u << bridge::RR_EXTRA_PARTICLE_LAYER;
  constexpr uint32_t BEFORE_BIT = 1u << bridge::RR_EXTRA_COLOR_BEFORE;
  const auto failed = [](const std::string& why) {
    std::printf("%s\nSOME FAILED (rr fog)\n", why.c_str());
    return 1;
  };
  if ((b.rr_extra & (LAYER_BIT | BEFORE_BIT)) != (LAYER_BIT | BEFORE_BIT)) return failed("HARNESS_RR_FOG needs HARNESS_RR_EXTRA=3");
  const char* tree = std::getenv("HARNESS_RR_FOG_TREE");
  if (tree == nullptr) return failed("HARNESS_RR_FOG needs HARNESS_RR_FOG_TREE");
  const std::string folder = std::string(tree) + "\\src\\games\\twattila\\";
  const char* keep_folder = std::getenv("HARNESS_RR_FOG_KEEP");
  const uint32_t preset = (std::getenv("HARNESS_RR_PRESET") != nullptr) ? static_cast<uint32_t>(std::atoi(std::getenv("HARNESS_RR_PRESET"))) : 0u;
  const char* test_input = std::getenv("RENODX_TW_TEST_RR_INPUT");
  const bool pair_process = test_input != nullptr && std::string_view(test_input) == "fog_pair";
  if (test_input != nullptr && !pair_process) return failed("RENODX_TW_TEST_RR_INPUT: fog_pair or nothing");
  std::vector<Row> rows;
  {
    std::ifstream file(std::getenv("HARNESS_RR_FOG"));
    for (std::string line; std::getline(file, line);) {
      if (line.empty() || line.starts_with('#')) continue;
      std::istringstream words(line);
      Row row;
      if (!(words >> row.scene >> row.cell >> row.arm >> row.seed)) return failed("a run's line: " + line);
      for (std::string word; words >> word;) {
        if (word != "keep" && word != "clean") return failed("a run's last words: " + line);
        ((word == "keep") ? row.keep : row.clean) = true;
      }
      const bool crown = row.scene == "crown";
      constexpr std::array<std::string_view, 8> CELLS = {"f0", "f10", "f30", "f60", "f90", "a60", "c60", "m60"};
      constexpr std::array<std::string_view, 4> CROWN_CELLS = {"s100", "p100", "s50", "p50"};
      constexpr std::array<std::string_view, 5> ARMS = {"none", "pass", "colour", "turned", "clean"};
      constexpr std::array<std::string_view, 4> PAIR_ARMS = {"pair", "pair_pass", "after", "last"};
      constexpr std::array<std::string_view, 3> CROWN_ARMS = {"true", "gray", "gray_display"};
      constexpr std::array<std::string_view, 8> FLAT_CELLS = {"s30", "s60", "s90", "p30", "p60", "p90", "t60", "u60"};
      constexpr std::array<std::string_view, 7> FLAT_ARMS = {"none", "pass", "colour", "swapped", "shifted", "stuck", "input"};
      const auto in = [](const auto& names, const std::string& name) { return std::ranges::find(names, name) != names.end(); };
      row.flat = !crown && in(FLAT_CELLS, row.cell);
      if (row.clean && !row.flat) return failed("only the flat wall has clean runs: " + line);
      const bool known = row.flat ? ((row.scene == "haze" || row.scene == "black") && in(FLAT_ARMS, row.arm) && !pair_process
                                     && (row.arm != "stuck" || row.cell.starts_with('p') || row.cell.starts_with('u')))
                         : crown ? (in(CROWN_CELLS, row.cell) && in(CROWN_ARMS, row.arm) && !pair_process)
                               : ((row.scene == "haze" || row.scene == "black") && in(CELLS, row.cell) && (pair_process ? in(PAIR_ARMS, row.arm) : in(ARMS, row.arm)));
      if (!known) return failed("no such run (or its arm wants the other RENODX_TW_TEST_RR_INPUT): " + line);
      rows.push_back(row);
    }
  }
  if (rows.empty()) return failed("HARNESS_RR_FOG names no file with runs");

  // The shaders: those of this file beside the tree's fog, and the tree's pass, whole or with one planted change.
  const auto compile = [&](std::string_view source, const std::string& name, std::vector<std::pair<std::string, std::string>> defines, ComPtr<ID3D11ComputeShader>* shader) {
    std::vector<D3D_SHADER_MACRO> macros;
    for (const auto& [define, value] : defines) macros.push_back({define.c_str(), value.c_str()});
    macros.push_back({});
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(source.data(), source.size(), (folder + name).c_str(), macros.data(), D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", "cs_5_0",
                          D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
      std::printf("%s: %s\n", name.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
      return false;
    }
    return SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader->GetAddressOf()));
  };
  const auto three = [](const std::array<double, 3>& values) { return std::format("{:.6f}f, {:.6f}f, {:.6f}f", values[0], values[1], values[2]); };
  const std::vector<std::pair<std::string, std::string>> squares = {{"LIGHT_SQUARE", three(LIGHT_SQUARE)}, {"DARK_SQUARE", three(DARK_SQUARE)},
                                                                    {"SQUARE_SPECULAR", std::format("{:.6f}f", SQUARE_SPECULAR)}};
  const auto with = [](std::vector<std::pair<std::string, std::string>> to, const std::vector<std::pair<std::string, std::string>>& more) {
    to.insert(to.end(), more.begin(), more.end());
    return to;
  };
  struct SceneShaders {
    ComPtr<ID3D11ComputeShader> colours;
    ComPtr<ID3D11ComputeShader> guides;
    ComPtr<ID3D11ComputeShader> truth;
  };
  std::array<SceneShaders, 2> scenes;  // the wall, the crowns
  std::string pass_text;
  {
    std::ifstream file(folder + "aa_rr_guides_last.cs_5_0.hlsl", std::ios::binary);
    pass_text.assign(std::istreambuf_iterator<char>(file), {});
  }
  const auto changed = [&](std::string_view from, std::string_view to) {
    const size_t at = pass_text.find(from);
    if (at == std::string::npos || pass_text.find(from, at + 1) != std::string::npos) return std::string();
    return pass_text.substr(0, at) + std::string(to) + pass_text.substr(at + from.size());
  };
  const std::string turned_text = changed("const float left = 1.f - fog.x;", "const float left = fog.x;");
  const std::string colour_text = changed("saturate(2.f * fog.y * numbers.y)", "0.f");
  if (pass_text.empty() || turned_text.empty() || colour_text.empty()) return failed("aa_rr_guides_last.cs_5_0.hlsl: not read, or a planted change does not fit");
  std::array<ComPtr<ID3D11ComputeShader>, 3> passes;  // as it stands, the fog's colour alone, T turned round
  ComPtr<ID3D11ComputeShader> measure_shader;
  ComPtr<ID3D11ComputeShader> card_shader;
  bool made = compile(SCENE, "rr_fog_colours", with({{"COLOURS", "1"}}, squares), &scenes[0].colours) && compile(SCENE, "rr_fog_guides", squares, &scenes[0].guides)
              && compile(SCENE, "rr_fog_truth", with({{"TRUTH", "8u"}}, squares), &scenes[0].truth)
              && compile(SCENE, "rr_fog_colours", {{"COLOURS", "1"}, {"CROWNS", "1"}}, &scenes[1].colours) && compile(SCENE, "rr_fog_guides", {{"CROWNS", "1"}}, &scenes[1].guides)
              && compile(SCENE, "rr_fog_truth", {{"TRUTH", "64u"}, {"CROWNS", "1"}}, &scenes[1].truth)
              && compile(pass_text, "aa_rr_guides_last.cs_5_0.hlsl", {}, &passes[0]) && compile(colour_text, "aa_rr_guides_last.cs_5_0.hlsl", {}, &passes[1])
              && compile(turned_text, "aa_rr_guides_last.cs_5_0.hlsl", {}, &passes[2])
              && compile(MEASURE, "rr_fog_measure", {{"TILE", std::format("{}u", TILE)}, {"TILES_X", std::format("{}u", TILES_X)}, {"TILES_Y", std::format("{}u", TILES_Y)}}, &measure_shader)
              && compile(CARD_SUMS, "rr_fog_card", {}, &card_shader);
  const auto buffer = [&](UINT bytes, ComPtr<ID3D11Buffer>* to) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    return SUCCEEDED(device->CreateBuffer(&desc, nullptr, to->GetAddressOf()));
  };
  const auto texture = [&](DXGI_FORMAT format, UINT width, UINT height, bridge::Texture* to) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE};
    return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, to->texture.GetAddressOf())) && SUCCEEDED(device->CreateUnorderedAccessView(to->texture.Get(), nullptr, to->uav.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(to->texture.Get(), nullptr, to->srv.GetAddressOf()));
  };
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> pass_camera;
  ComPtr<ID3D11Buffer> measure_constants;
  ComPtr<ID3D11Buffer> card_constants;
  bridge::Texture sun;                    // the fog's numbers, in the texels of the bridge's rt_sun
  std::array<bridge::Texture, 2> truths;  // whole pixels, half a pixel on
  std::array<bridge::Texture, 3> left;    // out - truth of this frame and the two before
  std::array<bridge::Texture, 2> card_sums;
  std::array<bridge::Texture, 3> cost;                     // out - the same arm's clean out, as `left`
  std::array<bridge::Texture, FRAMES - KEPT_FIRST> clean;  // the clean run's last pictures
  bridge::Texture picture;                                 // arm input: the noisy colour
  ComPtr<ID3D11Buffer> sums;
  ComPtr<ID3D11Buffer> sums_read;
  ComPtr<ID3D11UnorderedAccessView> sums_uav;
  constexpr UINT SUM_BYTES = FRAMES * TILES_X * TILES_Y * TILE_WORDS * 4;
  made = made && buffer(sizeof(Constants), &constants) && buffer(96, &pass_camera) && buffer(16, &measure_constants) && buffer(16, &card_constants)
         && texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, 1, &sun) && texture(DXGI_FORMAT_R32_FLOAT, CARD_SIDE, CARD_SIDE, &card_sums[0])
         && texture(DXGI_FORMAT_R32_FLOAT, CARD_SIDE, CARD_SIDE, &card_sums[1]);
  for (auto& one : truths) made = made && texture(DXGI_FORMAT_R32G32B32A32_FLOAT, TRUTH_WIDTH, HEIGHT, &one);
  for (auto& one : left) made = made && texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, &one);
  for (auto& one : cost) made = made && texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, &one);
  if (std::ranges::any_of(rows, [](const Row& row) { return row.flat; })) {
    made = made && texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, &picture);
    for (auto& one : clean) made = made && texture(DXGI_FORMAT_R16G16B16A16_FLOAT, WIDTH, HEIGHT, &one);
  }
  {
    D3D11_BUFFER_DESC desc = {.ByteWidth = SUM_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                   .Buffer = {.NumElements = SUM_BYTES / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    made = made && SUCCEEDED(device->CreateBuffer(&desc, nullptr, sums.GetAddressOf())) && SUCCEEDED(device->CreateUnorderedAccessView(sums.Get(), &view, sums_uav.GetAddressOf()));
    desc = {.ByteWidth = SUM_BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    made = made && SUCCEEDED(device->CreateBuffer(&desc, nullptr, sums_read.GetAddressOf()));
  }
  const auto& before = b.rr_extra_textures[bridge::RR_EXTRA_COLOR_BEFORE];
  const auto& before_fog = b.rr_extra_textures[bridge::RR_EXTRA_PARTICLE_LAYER];
  if (!made || !b.output.srv || !b.depth.srv || !b.normals.uav || !before.uav || !before_fog.uav) return failed("its shaders or textures");
  if (albedo_guides::HasBytes(b.diffuse_albedo.texture.Get()) || albedo_guides::HasBytes(b.specular_albedo.texture.Get())) return failed("the albedo guides are bytes: not what the game hands over");
  for (const auto& one : {b.color, before, before_fog}) {
    D3D11_TEXTURE2D_DESC desc;
    one.texture->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT) return failed("a picture is not RGBA16F");
  }

  // No mirror here: every arm gets the bridge's "infinitely far", as the game hands it (HARNESS_HIT_DISTANCE_FILL=1) [NV: RRG 3.4.8, 3.4.9:
  // specular motion or the hit distance, one of the two].
  b.hit_distance_written = false;
  // An output pixel's size on a plane one metre away.
  const float pixel_size = 2.f / (quality::Y_SCALE * static_cast<float>(HEIGHT));
  const auto halton = [](uint32_t index, uint32_t base) {
    float f = 1.f;
    float r = 0.f;
    for (; index > 0; index /= base) {
      f /= static_cast<float>(base);
      r += f * static_cast<float>(index % base);
    }
    return r;
  };
  const auto jitter_of = [&](int frame) {
    const uint32_t phase = static_cast<uint32_t>(frame % 32) + 1u;
    return std::array<float, 2>{halton(phase, 2) - 0.5f, halton(phase, 3) - 0.5f};
  };
  // The camera looks along +z, side +x, above +y. RR's camera as the add-on gives it (rr_puff_mode.hpp camera_of).
  const auto camera_of = [&](const std::array<float, 3>& eye) {
    bridge::RayReconstruction rr = {.preset = preset};
    rr.world_to_view = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, -eye[0], -eye[1], -eye[2], 1.f};
    const float depth_scale = quality::RR_FAR / (quality::RR_FAR - quality::RR_NEAR);
    rr.view_to_clip = {quality::X_SCALE, 0.f, 0.f, 0.f, 0.f, quality::Y_SCALE, 0.f, 0.f, 0.f, 0.f, depth_scale, 1.f, 0.f, 0.f, -quality::RR_NEAR * depth_scale, 0.f};
    return rr;
  };
  // aa_rr_guides_last's b0 (anti_aliasing.hpp GuidesCamera): the matrix as the game's registers have it, rows of a column vectors' matrix.
  const auto pass_camera_of = [&](const std::array<float, 3>& eye, float pixel_angle, UINT width, UINT height) {
    const float a = quality::RR_FAR / (quality::RR_FAR - quality::RR_NEAR);
    const float bz = -quality::RR_NEAR * a;
    return std::array<float, 24>{1.f / quality::X_SCALE, 0.f, eye[0] / bz, -eye[0] * a / bz,
                                 0.f, 1.f / quality::Y_SCALE, eye[1] / bz, -eye[1] * a / bz,
                                 0.f, 0.f, eye[2] / bz, 1.f - (eye[2] * a / bz),
                                 0.f, 0.f, 1.f / bz, -a / bz,
                                 eye[0], eye[1], eye[2], pixel_angle,
                                 1.f / static_cast<float>(width), 1.f / static_cast<float>(height), 0.f, 0.f};
  };
  const auto unbind = [&] {
    context->CSSetUnorderedAccessViews(0, 8, std::array<ID3D11UnorderedAccessView*, 8>{}.data(), nullptr);
    context->CSSetShaderResources(0, 8, std::array<ID3D11ShaderResourceView*, 8>{}.data());
  };
  const auto dispatch = [&](const ComPtr<ID3D11ComputeShader>& shader, const ComPtr<ID3D11Buffer>& numbers, std::initializer_list<ID3D11ShaderResourceView*> read,
                            std::initializer_list<ID3D11UnorderedAccessView*> written, UINT x, UINT y) {
    context->CSSetConstantBuffers(0, 1, numbers.GetAddressOf());
    context->CSSetShaderResources(0, static_cast<UINT>(read.size()), read.begin());
    context->CSSetUnorderedAccessViews(0, static_cast<UINT>(written.size()), written.begin(), nullptr);
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->Dispatch(x, y, 1);
    unbind();
  };

  struct Setup {
    bool crown = false;
    bool flat = false;
    bool input = false;  // Ray Reconstruction left out
    bool stuck = false;
    bool pan = false;
    bool moving_card = false;
    UINT width = WIDTH;
    UINT height = HEIGHT;
    int pass = -1;            // passes' index; -1: the guides stay
    float pixel_angle = 0.f;  // the gray guide's
    uint32_t written = 0;
    Numbers numbers = {};
    Weather weather = HAZE;
    Constants constants = {};
  };
  const auto setup_of = [&](const Row& row) {
    Setup setup = {.crown = row.scene == "crown", .flat = row.flat, .input = row.arm == "input", .stuck = row.arm == "stuck", .written = BEFORE_BIT | (pair_process ? LAYER_BIT : 0u)};
    setup.weather = (row.scene == "black") ? BLACK : HAZE;
    Constants& c = setup.constants;
    c = {.eye = {0.f, EYE_HEIGHT, 0.f}, .scale = {quality::X_SCALE, quality::Y_SCALE}, .near_plane = quality::RR_NEAR, .far_plane = quality::RR_FAR, .seed = row.seed,
         .sky = setup.weather.sky, .flags = (row.clean || row.arm == "clean") ? 0u : LIGHT_NOISE};
    // The sun on the wall and on the leaves: three quarters of what the weather's fog gets of it [ours].
    const double height = 0.75 * 1.5 * std::sin(setup.weather.elevation * 3.14159265358979 / 180.0);
    for (size_t channel = 0; channel < 3; ++channel) c.direct[channel] = static_cast<float>(setup.weather.sun[channel] * height);
    if (setup.crown) {
      if (row.cell.ends_with("50") && !row.cell.ends_with("100")) {
        setup.width = WIDTH / 2;
        setup.height = HEIGHT / 2;
      }
      setup.pan = row.cell.starts_with('p');
      c.eye[1] = 30.f;
      c.distance = CROWN_DISTANCE;
      c.cell = LEAF_PIXELS * pixel_size * CROWN_DISTANCE;
      if (row.arm != "true") {
        setup.pass = 0;
        setup.pixel_angle = 2.f / (quality::Y_SCALE * static_cast<float>((row.arm == "gray_display") ? HEIGHT : setup.height));  // anti_aliasing.hpp Apply
      }
    } else {
      const double wanted = std::atof(row.cell.c_str() + 1) / 100.0;
      const Numbers fog = NumbersOf(setup.weather, true);
      double near_way = 0.0;
      double far_way = 900.0;
      for (int step = 0; step < 60; ++step) {
        const double middle = (near_way + far_way) / 2.0;
        ((fog.Opacity(middle, middle, EYE_HEIGHT) < ((wanted > 0.0) ? wanted : 0.3)) ? near_way : far_way) = middle;
      }
      setup.numbers = NumbersOf(setup.weather, wanted > 0.0);
      c.distance = static_cast<float>(far_way);
      c.cell = SQUARE_PIXELS * pixel_size * c.distance;
      c.card_radius = CARD_RADIUS;
      c.flags |= (row.cell == "a60") ? FOG_NOISE : 0u;
      c.flags |= (row.cell == "c60" || row.cell == "m60") ? CARD : 0u;
      c.flags |= (row.arm == "after") ? BEFORE_IS_AFTER : (row.arm == "last") ? BEFORE_IS_LAST : 0u;
      setup.moving_card = row.cell == "m60";
      setup.pass = (row.arm == "pass" || row.arm == "pair_pass") ? 0 : (row.arm == "colour") ? 1 : (row.arm == "turned") ? 2 : -1;
      if (setup.flat) {
        setup.pan = row.cell.starts_with('p') || row.cell.starts_with('u');
        if (row.cell.starts_with('s') || row.cell.starts_with('p')) c.cell = FLAT_SQUARE_PIXELS * pixel_size * c.distance;
        c.phase = FLAT_PHASE;
        c.flags |= FLAT | ((row.arm == "swapped") ? SWAPPED : (row.arm == "shifted") ? SHIFTED : 0u);
        if (row.arm == "swapped" || row.arm == "shifted") setup.pass = 0;
      }
    }
    c.size = {static_cast<float>(setup.width), static_cast<float>(setup.height)};
    return setup;
  };
  const auto card_at = [](const Setup& setup, int frame) { return std::array<int, 2>{setup.moving_card ? 1200 + (4 * frame) : 1392, 1080}; };
  const auto constants_of = [&](const Setup& setup, int frame) {
    Constants values = setup.constants;
    values.frame = static_cast<uint32_t>(frame);
    values.jitter = jitter_of(frame);
    values.last_jitter = jitter_of(std::max(frame - 1, 0));
    if (setup.pan) {
      values.eye[0] = 0.5f * static_cast<float>(frame) * pixel_size * setup.constants.distance;
      values.motion = (frame == 0 || setup.stuck) ? 0.f : 0.5f * static_cast<float>(setup.width) / static_cast<float>(WIDTH);
    }
    const auto card = card_at(setup, frame);
    values.card = {static_cast<float>(card[0]), static_cast<float>(card[1])};
    return values;
  };
  const auto write_truth = [&](const Setup& setup, int frame, size_t which) {
    Constants values = constants_of(setup, (setup.pan && setup.crown) ? 0 : frame);
    values.size = {static_cast<float>(WIDTH), static_cast<float>(HEIGHT)};
    values.offset = {(which == 1) ? 0.5f : 0.f, 0.f};
    // In bands: 4096 samples a pixel for a whole picture are too long for one piece of work.
    const UINT band = setup.crown ? 40u : HEIGHT;
    for (UINT top = 0; top < HEIGHT; top += band) {
      values.top = top;
      context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
      dispatch(scenes[setup.crown ? 1 : 0].truth, constants, {sun.srv.Get()}, {truths[which].uav.Get()}, (TRUTH_WIDTH + 7) / 8, band / 8);
      if (setup.crown) context->Flush();
    }
  };
  const auto write_guides = [&](const Setup& setup, int frame, bool with_pass) {
    const Constants values = constants_of(setup, frame);
    context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
    dispatch(scenes[setup.crown ? 1 : 0].guides, constants, {sun.srv.Get()},
             {b.depth.uav.Get(), b.motion.uav.Get(), b.diffuse_albedo.uav.Get(), b.specular_albedo.uav.Get(), b.normals.uav.Get(), b.roughness.uav.Get()},
             (setup.width + 7) / 8, (setup.height + 7) / 8);
    if (!with_pass || setup.pass < 0) return;
    const auto camera = pass_camera_of(values.eye, setup.pixel_angle, setup.width, setup.height);
    context->UpdateSubresource(pass_camera.Get(), 0, nullptr, camera.data(), 0, 0);
    dispatch(passes[static_cast<size_t>(setup.pass)], pass_camera, {b.depth.srv.Get(), (setup.crown ? nullptr : sun.srv.Get())}, {b.diffuse_albedo.uav.Get(), b.specular_albedo.uav.Get()},
             (setup.width + 7) / 8, (setup.height + 7) / 8);
  };
  const auto evaluate = [&](const Setup& setup, int frame) {
    if (setup.input) {
      const Constants values = constants_of(setup, frame);
      context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
      dispatch(scenes[0].colours, constants, {sun.srv.Get()}, {picture.uav.Get()}, (setup.width + 7) / 8, (setup.height + 7) / 8);
      return true;
    }
    bridge::BeforeSharedWrites(context);
    write_guides(setup, frame, true);
    const Constants values = constants_of(setup, frame);
    context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
    dispatch(scenes[setup.crown ? 1 : 0].colours, constants, {sun.srv.Get()}, {b.color.uav.Get(), before.uav.Get(), before_fog.uav.Get()}, (setup.width + 7) / 8, (setup.height + 7) / 8);
    const bridge::RayReconstruction rr = camera_of(values.eye);
    return bridge::Evaluate(context, setup.width, setup.height, values.jitter[0], values.jitter[1], frame == 0, 0u, &rr, nullptr, {.extra_written = setup.written}) && b.reconstructing;
  };
  const auto write_sun = [&](const Setup& setup) {
    std::array<std::array<float, 4>, 16> texels = {};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) texels[FOG_TEXEL + row][column] = static_cast<float>(setup.numbers.texels[row][column]);
    }
    context->UpdateSubresource(sun.texture.Get(), 0, nullptr, texels.data(), sizeof(texels), 0);
  };

  // What the guides hold, read back and held against the scene and against the pass's formula in double: what the arms rest on.
  // 1: every texel of the guide before the pass is the light or the dark square's colour within a step, and the square there is that
  // one (but on the squares' edges, where a ray falls in another square by its last bit). 2: after the pass each channel is at most one
  // step (one code of R11G11B10_FLOAT) from NVIDIA's formula with the game's fog [NV: fog_apply.comp.hlsl:235-253] or from her gray guide
  // [NV: raytrace_beauty_gi.rgen.hlsl:1256-1289] with the RENDER height's pixel. The planted arms go through it too: they must be off.
  const auto check_guides = [&](const Row& row, const Setup& setup) {
    const std::array<const bridge::Texture*, 2> guides = {&b.diffuse_albedo, &b.specular_albedo};
    std::array<std::vector<uint32_t>, 2> bare;
    std::array<std::vector<uint32_t>, 2> after;
    const int frame = (setup.flat && setup.pan) ? FIRST + 1 : 0;
    bridge::BeforeSharedWrites(context);
    write_guides(setup, frame, false);
    for (size_t index = 0; index < 2; ++index) bare[index] = albedo_guides::Read(context, guides[index]->texture.Get(), setup.width, setup.height);
    write_guides(setup, frame, true);
    for (size_t index = 0; index < 2; ++index) after[index] = albedo_guides::Read(context, guides[index]->texture.Get(), setup.width, setup.height);
    const std::vector<uint8_t> depths = quality::ReadTexture(device, context, b.depth.texture.Get(), 4, setup.width, setup.height);
    const Constants c = constants_of(setup, frame);
    const auto jitter = jitter_of(frame);
    std::atomic<size_t> unknown = 0, other_square = 0, light_squares = 0, off = 0, sky_off = 0, sky = 0;
    std::atomic<int> worst = 0;
    quality::ParallelRows(setup.height, [&](UINT y) {
      size_t row_unknown = 0, row_other = 0, row_light = 0, row_off = 0, row_sky_off = 0, row_sky = 0;
      int row_worst = 0;
      for (UINT x = 0; x < setup.width; ++x) {
        const size_t at = (size_t{y} * setup.width) + x;
        const auto ray_at = [&](double px, double py) {
          return std::array<double, 2>{((px / setup.width * 2.0) - 1.0) / quality::X_SCALE, (1.0 - (py / setup.height * 2.0)) / quality::Y_SCALE};
        };
        const auto codes = std::array{CodesOf(bare[0][at]), CodesOf(bare[1][at])};
        const auto now = std::array{CodesOf(after[0][at]), CodesOf(after[1][at])};
        float depth = 0.f;
        std::memcpy(&depth, depths.data() + (at * 4), 4);
        if (!setup.crown) {
          const auto ray = ray_at(x + 0.5 - jitter[0], y + 0.5 - jitter[1]);
          const double level = std::sqrt((ray[0] * ray[0]) + 1.0);
          const double on_x = setup.flat ? (c.eye[0] + (c.distance * ray[0])) : (c.distance * std::atan2(ray[0], 1.0));
          const double on_y = c.distance * ray[1] / (setup.flat ? 1.0 : level);
          const auto square_x = static_cast<int64_t>(std::floor((on_x / c.cell) + c.phase));
          const auto square_y = static_cast<int64_t>(std::floor((on_y / c.cell) + (c.phase * 0.57)));
          const bool light = ((square_x + square_y) & 1) != 0;
          const auto is = [&](const std::array<double, 3>& colour) {
            for (size_t channel = 0; channel < 3; ++channel) {
              if (std::abs(codes[0][channel] - CodeOf(colour[channel], channel == 2)) > 1 || std::abs(codes[1][channel] - CodeOf(SQUARE_SPECULAR, channel == 2)) > 1) return false;
            }
            return true;
          };
          const bool is_light = is(LIGHT_SQUARE);
          row_unknown += (is_light || is(DARK_SQUARE)) ? 0 : 1;
          row_light += is_light ? 1 : 0;
          row_other += (is_light != light) ? 1 : 0;
        }
        if (setup.pass < 0) continue;
        // The pass's own pixel: without the jitter, as the add-on's camera has none.
        const auto ray = ray_at(x + 0.5, y + 0.5);
        const double view = quality::RR_NEAR * double{quality::RR_FAR} / (quality::RR_FAR - (double{depth} * (double{quality::RR_FAR} - quality::RR_NEAR)));
        const double way = view * std::sqrt((ray[0] * ray[0]) + (ray[1] * ray[1]) + 1.0);
        std::array<std::array<double, 3>, 2> expected = {};
        double amount = 0.0;
        const double opacity = setup.crown ? 0.0 : setup.numbers.Opacity(way, view * std::sqrt((ray[0] * ray[0]) + 1.0), c.eye[1] + (view * ray[1]), &amount);
        const double kept = 1.0 - opacity;
        const double sky_share = std::min(2.0 * amount * setup.numbers.texels[2][1], 1.0);
        const double angle = 2.0 / (double{quality::Y_SCALE} * setup.height);
        const double over = std::clamp(((way * angle) - 0.02) / 0.13, 0.0, 1.0);
        for (size_t channel = 0; channel < 3; ++channel) {
          const double diffuse = ValueOf(codes[0][channel], channel == 2);
          const double specular = ValueOf(codes[1][channel], channel == 2);
          expected[0][channel] = diffuse;
          expected[1][channel] = specular;
          if (setup.crown && depth < 1.f) {
            const double bright = std::min(diffuse * 4.0, 1.0);
            expected[0][channel] = bright + ((0.5 - bright) * 0.5 * over * over * (3.0 - (2.0 * over)));
          } else if (!setup.crown && kept < 0.999) {
            const double own = setup.numbers.texels[3][channel];
            const double reflectance = std::clamp(own + ((1.0 - own) * sky_share), 1.0 / 1023.0, 1.0);
            expected[0][channel] = reflectance + ((diffuse - reflectance) * kept);
            expected[1][channel] = specular * kept;
          }
        }
        int apart = 0;
        for (size_t guide = 0; guide < 2; ++guide) {
          for (size_t channel = 0; channel < 3; ++channel) apart = std::max(apart, std::abs(now[guide][channel] - CodeOf(expected[guide][channel], channel == 2)));
        }
        row_sky += (depth == 1.f) ? 1 : 0;
        row_sky_off += (depth == 1.f && apart != 0) ? 1 : 0;
        row_off += (apart > 1) ? 1 : 0;
        row_worst = std::max(row_worst, apart);
      }
      unknown += row_unknown;
      other_square += row_other;
      light_squares += row_light;
      off += row_off;
      sky_off += row_sky_off;
      sky += row_sky;
      for (int seen = worst; seen < row_worst && !worst.compare_exchange_weak(seen, row_worst);) {}
    });
    const double count = static_cast<double>(size_t{setup.width} * setup.height);
    size_t changed_texels = 0;
    for (size_t at = 0; at < after[0].size(); ++at) changed_texels += (after[0][at] != bare[0][at] || after[1][at] != bare[1][at]) ? 1 : 0;
    std::printf("RR FOG guides %s %s %s: before the pass %zu of %.0f texels neither square, %.4f %% another square, light %.3f %%; after it %zu more than one step off, the worst %d; "
                "changed %.3f %%; sky %.0f texels, %zu changed\n",
                row.scene.c_str(), row.cell.c_str(), row.arm.c_str(), unknown.load(), count, static_cast<double>(other_square.load()) / count * 100.0,
                static_cast<double>(light_squares.load()) / count * 100.0, off.load(), worst.load(), static_cast<double>(changed_texels) / count * 100.0, static_cast<double>(sky.load()), sky_off.load());
  };

  const auto start = GetTickCount64();
  int short_runs = 0;
  std::string last_truth;
  std::string kept_clean;  // the run whose pictures `clean` holds
  // The columns of tiles that count: the whole picture; on the flat wall the middle half of its width without the edge of the shade.
  const auto counts = [](const Setup& setup, UINT column) {
    return !setup.flat || (column >= TILES_X / 4 && column < TILES_X - (TILES_X / 4) && (column < (TILES_X / 2) - 2 || column >= (TILES_X / 2) + 2));
  };
  for (const Row& row : rows) {
    const Setup setup = setup_of(row);
    write_sun(setup);
    if (setup.pass >= 0 || row.arm == "none") {
      if (row.seed == 0 && !row.clean) check_guides(row, setup);
    }
    const std::string truth_name = std::format("{} {}", row.scene, setup.crown ? "all" : row.cell);
    if (std::exchange(last_truth, truth_name) != truth_name) {
      write_truth(setup, 0, 0);
      if (setup.crown) write_truth(setup, 0, 1);
      if (!setup.crown) {
        std::printf("RR FOG scene %s %s: the wall %.2f m away, opacity %.4f in the middle, a square %.4f m\n", row.scene.c_str(), row.cell.c_str(), setup.constants.distance,
                    setup.numbers.Opacity(setup.constants.distance, setup.constants.distance, EYE_HEIGHT), setup.constants.cell);
      }
      if (setup.flat) {
        // How much of each half's light is the noisy part (the sky's light on the wall), by calculation, and the fog's range there. One ray's
        // light is exponential with the mean 1: its mean distance from 1 is 2 / e, that of two such rays from each other 1.
        std::array<double, 2> part = {};
        std::array<double, 2> all = {};
        double least = 1.0;
        double most = 0.0;
        const Constants& c = setup.constants;
        for (UINT y = 4; y < HEIGHT; y += 8) {
          for (UINT x = 4; x < WIDTH; x += 8) {
            if (!counts(setup, x / TILE)) continue;
            const double across = ((x / double{WIDTH} * 2.0) - 1.0) / quality::X_SCALE;
            const double up = (1.0 - (y / double{HEIGHT} * 2.0)) / quality::Y_SCALE;
            double amount = 0.0;
            const double opacity = setup.numbers.Opacity(c.distance * std::sqrt((across * across) + (up * up) + 1.0), c.distance * std::sqrt((across * across) + 1.0), c.eye[1] + (c.distance * up), &amount);
            const double sky_share = std::min(2.0 * amount * setup.numbers.texels[2][1], 1.0);
            const size_t half = (x < WIDTH / 2) ? 0 : 1;
            least = std::min(least, opacity);
            most = std::max(most, opacity);
            for (size_t channel = 0; channel < 3; ++channel) {
              const double left_over = (1.0 - opacity) * (LIGHT_SQUARE[channel] + DARK_SQUARE[channel]) / 2.0;
              const double fog = setup.numbers.texels[0][channel] + ((c.sky[channel] - setup.numbers.texels[0][channel]) * sky_share);
              part[half] += left_over * 0.5 * c.sky[channel];
              all[half] += (left_over * ((0.5 * c.sky[channel]) + ((half == 1) ? c.direct[channel] : 0.0))) + (opacity * fog);
            }
          }
        }
        std::printf("RR FOG flat %s %s: opacity %.4f to %.4f where it is measured; the noisy part of the light: shade %.6f sun %.6f\n", row.scene.c_str(), row.cell.c_str(), least, most, part[0] / all[0], part[1] / all[1]);
      }
    }
    // The feature loads for some seconds (another input size makes another one): no run before it answers.
    for (const auto waiting = GetTickCount64(); !evaluate(setup, 0) && GetTickCount64() - waiting < 120'000;) Sleep(10);
    for (const auto& one : left) context->ClearUnorderedAccessViewFloat(one.uav.Get(), std::array<float, 4>{}.data());
    for (const auto& one : card_sums) context->ClearUnorderedAccessViewFloat(one.uav.Get(), std::array<float, 4>{}.data());
    for (const auto& one : cost) context->ClearUnorderedAccessViewFloat(one.uav.Get(), std::array<float, 4>{}.data());
    const std::string clean_name = std::format("{} {} {}", row.scene, row.cell, row.arm);
    const bool against_clean = row.flat && kept_clean == clean_name;
    const bool keeps_clean = row.clean && !against_clean;
    if (keeps_clean) kept_clean.clear();
    const bridge::Texture& result = setup.input ? picture : b.output;
    const bool card = (setup.constants.flags & CARD) != 0u;
    int reconstructed = 0;
    for (int frame = 0; frame < FRAMES; ++frame) {
      reconstructed += evaluate(setup, frame) ? 1 : 0;
      if (setup.moving_card || (setup.flat && setup.pan && frame >= KEPT_FIRST)) write_truth(setup, frame, 0);
      if (keeps_clean && frame >= KEPT_FIRST) context->CopyResource(clean[static_cast<size_t>(frame - KEPT_FIRST)].texture.Get(), result.texture.Get());
      const auto& truth = truths[(setup.pan && setup.crown && frame % 2 != 0) ? 1 : 0];
      const std::array<uint32_t, 4> measure = {static_cast<uint32_t>(frame), (setup.pan && setup.crown) ? static_cast<uint32_t>(frame / 2) : 0u, setup.pan ? 1u : 0u,
                                               (setup.flat && setup.constants.cell > 20.f * pixel_size * setup.constants.distance) ? FLAT_INNER : 0u};
      context->UpdateSubresource(measure_constants.Get(), 0, nullptr, measure.data(), 0, 0);
      const size_t then = static_cast<size_t>(frame + (setup.pan ? 1 : 2)) % 3;
      dispatch(measure_shader, measure_constants,
               {result.srv.Get(), truth.srv.Get(), left[then].srv.Get(), (against_clean && frame >= KEPT_FIRST) ? clean[static_cast<size_t>(frame - KEPT_FIRST)].srv.Get() : nullptr, cost[then].srv.Get()},
               {left[static_cast<size_t>(frame) % 3].uav.Get(), sums_uav.Get(), cost[static_cast<size_t>(frame) % 3].uav.Get()}, TILES_X, TILES_Y);
      if (card && frame >= FIRST) {
        const auto middle = card_at(setup, frame);
        const std::array<int32_t, 4> corner = {middle[0] - static_cast<int>(CARD_SIDE / 2), middle[1] - static_cast<int>(CARD_SIDE / 2), 0, 0};
        context->UpdateSubresource(card_constants.Get(), 0, nullptr, corner.data(), 0, 0);
        dispatch(card_shader, card_constants, {b.output.srv.Get(), truth.srv.Get()}, {card_sums[0].uav.Get(), card_sums[1].uav.Get()}, CARD_SIDE / 8, CARD_SIDE / 8);
      }
    }
    short_runs += (reconstructed == FRAMES) ? 0 : 1;
    if (keeps_clean && reconstructed == FRAMES) kept_clean = clean_name;
    if (row.keep && keep_folder != nullptr) {
      const auto keep = [&](const char* kind, ID3D11Texture2D* from, size_t texel) {
        const std::vector<uint8_t> picture = quality::ReadTexture(device, context, from, texel, WIDTH, HEIGHT);
        std::ofstream file(std::format("{}\\{}_{}_{}.{}", keep_folder, row.scene, row.cell, kind, (texel == 16) ? "rgba32f" : "rgba16f"), std::ios::binary);
        for (UINT y = 900; y < 1260; ++y) file.write(reinterpret_cast<const char*>(picture.data()) + ((size_t{y} * WIDTH + 1600) * texel), static_cast<std::streamsize>(640 * texel));
      };
      keep((row.arm + ((row.clean) ? "_clean" : "")).c_str(), result.texture.Get(), 8);
      if (!setup.pan || setup.flat) keep("truth", truths[0].texture.Get(), 16);
    }
    context->CopyResource(sums_read.Get(), sums.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(sums_read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return failed("the sums could not be read");
    const auto* words = static_cast<const uint32_t*>(mapped.pData);
    struct Sum {
      double error = 0.0;
      double light = 0.0;
      double over = 0.0;
      double flicker = 0.0;
      double counted = 0.0;
      std::array<double, 4> inner = {};  // light squares: output, truth; dark ones
      double cost = 0.0;
      double cost_flicker = 0.0;
    };
    std::array<Sum, 2> halves;  // the wall's shade, its sun
    Sum about_card;             // the tiles about the smoke card alone: 6 % of the picture
    uint64_t hash = 0xCBF29CE484222325ull;
    for (int frame = 0; frame < FRAMES; ++frame) {
      const auto middle = card_at(setup, frame);
      for (UINT tile = 0; tile < TILES_X * TILES_Y; ++tile) {
        const uint32_t* of = words + ((size_t{static_cast<size_t>(frame)} * TILES_X * TILES_Y + tile) * TILE_WORDS);
        for (const size_t word : {4u, 5u}) hash = (hash ^ of[word]) * 0x100000001B3ull;
        if (frame < FIRST || !counts(setup, tile % TILES_X)) continue;
        Sum& sum = halves[(tile % TILES_X < TILES_X / 2) ? 0 : 1];
        sum.error += std::bit_cast<float>(of[0]);
        sum.light += std::bit_cast<float>(of[1]);
        sum.over += std::bit_cast<float>(of[2]);
        sum.flicker += std::bit_cast<float>(of[3]);
        sum.counted += std::bit_cast<float>(of[6]);
        for (size_t which = 0; which < 4; ++which) sum.inner[which] += std::bit_cast<float>(of[8 + which]);
        sum.cost += std::bit_cast<float>(of[12]);
        sum.cost_flicker += std::bit_cast<float>(of[13]);
        const double across = ((tile % TILES_X) * TILE) + (TILE / 2.0) - middle[0];
        const double down = ((tile / TILES_X) * TILE) + (TILE / 2.0) - middle[1];
        if (!card || std::hypot(across, down) > CARD_RADIUS + 40.0) continue;
        about_card.error += std::bit_cast<float>(of[0]);
        about_card.light += std::bit_cast<float>(of[1]);
      }
    }
    context->Unmap(sums_read.Get(), 0);
    const double light = halves[0].light + halves[1].light;
    // The rim: the signed error of rings 4 pixels wide about the card's edge (24 of them, the card's left and right side apart), less the
    // signed error of the flat picture on the same side of the edge. The furthest, with its ring.
    double rim = 0.0;
    int rim_ring = 0;
    if (card) {
      std::array<std::vector<float>, 2> local;
      for (size_t index = 0; index < 2; ++index) {
        const std::vector<uint8_t> bytes = quality::ReadTexture(device, context, card_sums[index].texture.Get(), 4, CARD_SIDE, CARD_SIDE);
        local[index].resize(bytes.size() / 4);
        std::memcpy(local[index].data(), bytes.data(), bytes.size());
      }
      std::array<std::array<double, 2>, 2> flat = {};  // inside, outside: over, light
      std::array<std::array<std::array<double, 2>, 24>, 2> rings = {};
      for (UINT y = 0; y < CARD_SIDE; ++y) {
        for (UINT x = 0; x < CARD_SIDE; ++x) {
          const double dx = x + 0.5 - (CARD_SIDE / 2.0);
          const double dy = y + 0.5 - (CARD_SIDE / 2.0);
          const double from_edge = std::sqrt((dx * dx) + (dy * dy)) - CARD_RADIUS;
          const size_t at = (size_t{y} * CARD_SIDE) + x;
          const auto add = [&](std::array<double, 2>& to) {
            to[0] += local[0][at];
            to[1] += local[1][at];
          };
          if (from_edge < -80.0) add(flat[0]);
          if (from_edge > 80.0 && from_edge < 130.0) add(flat[1]);
          if (from_edge >= -48.0 && from_edge < 48.0) add(rings[(dx < 0.0) ? 0 : 1][static_cast<size_t>((from_edge + 48.0) / 4.0)]);
        }
      }
      for (const auto& side : rings) {
        for (size_t ring = 0; ring < side.size(); ++ring) {
          const auto& ground = flat[(ring < 12) ? 0 : 1];
          const double value = (side[ring][0] / side[ring][1]) - (ground[0] / ground[1]);
          if (std::isnan(value) || (!std::isnan(rim) && std::abs(value) > std::abs(rim))) {
            rim = value;
            rim_ring = (static_cast<int>(ring) * 4) - 46;
          }
        }
      }
    }
    std::printf("RR FOG run %s %s %s %u: error %.6f shade %.6f sun %.6f signed %+.6f flicker %.6f rim %+.5f at %d px card %.6f frames %d/%d counted %.0f hash %016llx\n", row.scene.c_str(), row.cell.c_str(),
                row.arm.c_str(), row.seed, (halves[0].error + halves[1].error) / light, halves[0].error / halves[0].light, halves[1].error / halves[1].light, (halves[0].over + halves[1].over) / light,
                (halves[0].flicker + halves[1].flicker) / light, rim, rim_ring, card ? about_card.error / about_card.light : 0.0, reconstructed, FRAMES, (halves[0].counted + halves[1].counted) / (FRAMES - FIRST), static_cast<unsigned long long>(hash));
    if (setup.flat) {
      // The last frame's colour as it went in: the same for every arm of one seed (compute shaders alone make it).
      const std::vector<uint8_t> given = quality::ReadTexture(device, context, setup.input ? picture.texture.Get() : b.color.texture.Get(), 8, WIDTH, HEIGHT);
      uint64_t given_hash = 0xCBF29CE484222325ull;
      for (size_t at = 0; at + 8 <= given.size(); at += 8) {
        uint64_t texel = 0;
        std::memcpy(&texel, given.data() + at, 8);
        given_hash = (given_hash ^ texel) * 0x100000001B3ull;
      }
      for (size_t half = 0; half < 2; ++half) {
        const Sum& sum = halves[half];
        const bool squares_seen = sum.inner[1] > 0.0 && sum.inner[3] > 0.0;
        std::printf("RR FOG half %s %s %s %u %s %s: error %.6f flicker %.6f cost %.6f cost_flicker %.6f pattern %.6f truth %.4f counted %.0f input %016llx\n", row.scene.c_str(), row.cell.c_str(), row.arm.c_str(), row.seed,
                    row.clean ? "clean" : "noisy", (half == 0) ? "shade" : "sun", sum.error / sum.light, sum.flicker / sum.light, against_clean ? sum.cost / sum.light : -1.0, against_clean ? sum.cost_flicker / sum.light : -1.0,
                    squares_seen ? (sum.inner[0] / sum.inner[2]) / (sum.inner[1] / sum.inner[3]) : -1.0, squares_seen ? sum.inner[1] / sum.inner[3] : -1.0, sum.counted / (FRAMES - FIRST), static_cast<unsigned long long>(given_hash));
      }
    }
    std::fflush(stdout);
  }
  std::printf("RR FOG: %zu runs in %.1f s, preset %u, input %s\n", rows.size(), (GetTickCount64() - start) / 1000.0, preset, pair_process ? "fog_pair" : "none");
  if (short_runs != 0) return failed(std::format("Ray Reconstruction did not run on every frame of {} runs", short_runs));
  std::printf("ALL PASSED (rr fog)\n");
  return 0;
}

}  // namespace rr_fog
