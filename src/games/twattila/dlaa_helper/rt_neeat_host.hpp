/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The host half of NVIDIA's adaptive light sampling (NEE-AT, RTXPT 303b408, 1.9.0) for the torches: its buffers, its
// constants, the order of its passes and when it starts over. No D3D12 call, so a CPU test can run it (test/tw_rt_neeat).
// The passes are NVIDIA's LightsBaker.hlsl, the structures and limits its NEEATBaker.hlsli / NEEATConfig.h /
// PolymorphicLight.h: compiled unmodified from a local copy (NVIDIA RTX SDKs License; not part of this file). This software
// contains source code provided by NVIDIA Corporation. The order follows LightsBaker.cpp:1037-1570 (cited below: LBC).
// Build: /I <RTXPT>\Rtxpt\Shaders.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HOST_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HOST_HPP_

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

#include <dxgiformat.h>

#include "../dlaa_bridge.h"
#include "./rt_light_list.hpp"

// NVIDIA's headers with its vector types, inside a namespace of ours: they include nothing but each other.
namespace twattila::dlaa_helper::nvidia {
using uint = uint32_t;
struct uint2 {
  uint x, y;
};
struct float2 {
  float x, y;
};
struct float3 {
  float x, y, z;
};
struct float4 {
  float x, y, z, w;
};
struct float3x4 {
  std::array<float4, 3> rows;
};
#define NEEAT_BAKER_ONLY 1
#define NATIVE_CPP_VECTOR_TYPES_ENABLE
#if !defined(STATIC_ASSERT)
#define STATIC_ASSERT(X) static_assert(X)
#endif
#include "Libraries/NEE-AT/NEEATBaker.hlsli"
#include "PathTracer/Lighting/PolymorphicLight.h"
}  // namespace twattila::dlaa_helper::nvidia

namespace twattila::dlaa_helper {

static_assert(NO_MATCHING_LIGHT == NEEAT_INVALID_LIGHT_INDEX);

// The torches looked at for a ray, the rays a surface and the firefly filter's strength, by the DLSS mode (dlaa_bridge.h
// RENDER_SIZES_*' order: DLAA, Quality, Balanced, Performance, Ultra Performance, Ultra Quality) [NV: SampleUI.cpp:54-83, its
// presets for the same modes; its plain defaults, SampleUI.h:208-209 and :273, are Balanced's]. The counts are compiled in:
// each pair here is a build of every shader that picks (rt_neeat.hlsli).
// The row of a frame: ngx_mode.hpp ChooseNgxMode's for its size, also for a Custom scale (the nearest mode) and for FSR and
// XeSS (the paths' filter; their torches are not picked here), by the same shares; DLAA's for a frame at full size without DLSS.
// The filter takes light away: a sample brighter than NeeatFrame::firefly_threshold is cut down to it. How much hangs on the
// middle grey (NeeatView), so on the scene and its exposure, not on the mode alone. test/tw_rt_neeat's town of 1,000 torches,
// one frame of picks a trace, loses (DLAA / Quality / Balanced / Performance / Ultra Performance) 1.0 / 1.5 / 1.7 / 3.5 / 9.2 %
// with its mean light as the grey, 0.2 / 0.7 / 0.8 / 2.6 / 3.2 % with ten times that, 1.9 / 4.0 / 19 / 37 / 76 % with RTXPT's
// automatic exposure, whose grey is 0.044 of it there (much of that floor is black).
// SHaRC's training paths take none of these rows: 1 ray in every mode, and under RTXPT's form of the cache SHARC_FIREFLY_FILTER, else no
// filter (rt_d3d12.hpp) [NV: SharcIntegration.h:56-58].
// [OURS OP-045: Ultra Quality has Quality's row. RTXPT has no preset for that DLSS mode (its preset of that name is DLAA's); 77 % of
// the output's width is nearer to Quality's 67 % than to 100 %.]
// The paths' own two columns, read where nothing is shared (rt_d3d12.hpp, PathConstants::sub_sampling): `traced`, the share of the
// pixels that trace a frame, without ReSTIR alone [NV: SampleUI.h:165]; beside it every pixel does. RTXPT's scale in x and y and how
// many of those pixels trace: three quarters, or half [NV: SampleUI.cpp:54-88 SubSamp, SampleUI.h:166-168]. `even_first_ray`: the
// first direction by its Sobol numbers, else white ones [NV: SampleUI.cpp:54-88 LDSampler].
struct NeeatPickCounts {
  uint32_t candidates;
  uint32_t rays;
  float firefly_filter;
  std::array<uint32_t, 3> traced = {1, 1, 1};
  bool even_first_ray = false;
  bool exact_weights = false;  // a burning triangle's light samples against the paths' rays (rt_fire_hits.hlsli), else NVIDIA's faster form
};
inline constexpr std::array<uint32_t, 3> THREE_QUARTERS_TRACED = {2, 2, 3};
inline constexpr std::array<uint32_t, 3> HALF_TRACED = {2, 1, 1};
inline constexpr std::array<NeeatPickCounts, 6> NEEAT_PICKS = {{{3, 2, 1.f, THREE_QUARTERS_TRACED, true, true},
                                                                {3, 2, 0.2f, THREE_QUARTERS_TRACED, true},
                                                                {5, 1, 0.1f, THREE_QUARTERS_TRACED, true},
                                                                {3, 1, 0.05f, HALF_TRACED, false},
                                                                {3, 1, 0.01f, HALF_TRACED, false},
                                                                {3, 2, 0.2f, THREE_QUARTERS_TRACED, true}}};
static_assert(NEEAT_PICKS.size() == dlaa_bridge::RENDER_SIZES_MODES);
inline constexpr float SHARC_FIREFLY_FILTER = 0.5f;

// The tiles' lists by Torch Lists (dlaa_bridge.h RT_DI_TORCH_LISTS_SHIFT): Low, High, Ultra; a tile's side in pixels and its list's places
// [NV: NEEATConfig.h:36-50 NEEAT_QUALITY_PRESET 0 to 2; the host's own table LBC:45-48]. Compiled into ProcessFeedbackHistoryP1b, P2 and P3
// and the first surfaces' builds (build.ps1); the paths' hits read the row from the request (rt_neeat.hlsli).
struct NeeatListSize {
  uint32_t tile;
  uint32_t places;
};
inline constexpr std::array<NeeatListSize, 3> NEEAT_LIST_SIZES = {{{8, 128}, {8, 256}, {6, 512}}};
static_assert(NEEAT_LIST_SIZES[0].tile == RTXPT_LIGHTING_SAMPLING_BUFFER_TILE_SIZE && NEEAT_LIST_SIZES[0].places == RTXPT_LIGHTING_LOCAL_PROXY_COUNT);

// The tiles across and down, one more each way than cover the picture: they move by up to a tile [NV: LBC:416-437, :1145].
inline nvidia::uint2 NeeatTiles(uint32_t width, uint32_t height, uint32_t list_size) {
  const uint32_t tile = NEEAT_LIST_SIZES[list_size].tile;
  return {((width + tile - 1) / tile) + 1, ((height + tile - 1) / tile) + 1};
}

// The row a render size can have of the asked one: a buffer's view counts at most 2^27 elements [MS: d3d12.h
// D3D12_REQ_BUFFER_RESOURCE_TEXEL_COUNT_2_TO_EXP]. [OURS OP-572: the next lower one that fits (Ultra at 5120 x 2160: 158 M places, so
// High). RTXPT has no such check.]
inline uint32_t NeeatListSizeFor(uint32_t asked, uint32_t width, uint32_t height) {
  uint32_t size = std::min(asked, static_cast<uint32_t>(NEEAT_LIST_SIZES.size()) - 1);
  while (size != 0) {
    const nvidia::uint2 tiles = NeeatTiles(width, height, size);
    if (uint64_t{tiles.x} * tiles.y * NEEAT_LIST_SIZES[size].places <= (1u << 27)) break;
    --size;
  }
  return size;
}

// The firefly filter's thresholds: what a light a path meets is cut to, times the path's part (rt_neeat.hlsli FireflyShare, NeeatWeight).
struct FireflyThresholds {
  float paths;
  float training;  // SHaRC's training paths'
};

// `middle_grey`: NeeatView's; 0: no filter [NV: Sample.cpp:2202-2208; the training paths': SharcIntegration.cpp:390-394].
inline FireflyThresholds FireflyThresholdsOf(uint32_t dlss_mode, float middle_grey) {
  const float strength_one = middle_grey * (1000.f / std::sqrt(0.18f));
  return {.paths = NEEAT_PICKS[dlss_mode].firefly_filter * strength_one, .training = SHARC_FIREFLY_FILTER * strength_one};
}

// RTXPT's settings, all of them its defaults with a slider or a checkbox, none a limit.
struct NeeatSettings {
  bool firefly_filter = true;          // at the preset's strength (NEEAT_PICKS) [NV: SampleUI.h:272]; false: the test arm without it
  float vote_share = 0.75f;            // of the votes in the list of all torches; at most 0.95 [NV: SampleUI.h:212, LBC:1091]
  bool clean_votes = true;             // the two passes against single stray votes [NV: LightsBaker.h:318]
  float brighter_boost = 12.f;         // a new or brighter torch [NV: LightsBaker.h:312-313]
  float view_boost = 8.f;              // a torch in or near the view [NV: LightsBaker.h:314-315]
  float view_boost_fade = 5.f;         // that far out of it, in scene units (Attila: metres) [NV: LightsBaker.h:316]
  float vote_keep = 0.005f;            // of last frame's votes [NV: LightsBaker.h:320]
  float disocclusion_ratio = 1.5f;     // of the depths [NV: LightsBaker.h:327]
  float near_screen_threshold = 0.3f;  // the ray cone's width / its length [NV: LightsBaker.h:306]
  uint32_t list_size = 0;              // the row of NEEAT_LIST_SIZES, the one its buffers were made for [NV: SampleUI.h:216]
  uint32_t light_room = MAX_LISTED_TORCHES;  // the lights those buffers have room for (NeeatLightRoom)
};

// A buffer or texture of NEE-AT's: LightsBaker.hlsl's name and register (u; t for the last three). A buffer has no height.
struct NeeatResource {
  enum class Kind { STRUCTURED,
                    RAW,
                    TYPED,
                    TEXTURE };
  const char* name;
  uint32_t slot;
  Kind kind;
  DXGI_FORMAT format;
  uint32_t stride;
  uint32_t width;  // a buffer's elements
  uint32_t height;
};

// The room for a frame's lights: `room`, the one there is, doubled until they fit, never smaller again [NV: LBC:848-853].
inline uint32_t NeeatLightRoom(uint32_t room, uint32_t lights) {
  assert(room != 0 && lights <= NEEAT_MAX_LIGHTS);
  while (room < lights) room *= 2;
  return std::min<uint32_t>(room, NEEAT_MAX_LIGHTS);
}

// What the caller makes for a render size, NVIDIA's sizes and formats [NV: LBC:280-430]. The sky's (u10, t12) and the two
// debug outputs (u125, u126) stay null views: no sky is in the list (NeeatState), and nothing is drawn for DebugDrawType 0.
// `lights`: the longest list the caller sends, the room of the buffers that hold it: NVIDIA's own 2 M (NEEAT_MAX_LIGHTS) make
// 228 MB of them, 32,768 make 5. Its shaders ask none of these sizes: they go by the frame's counts and offsets.
// `list_size`: the row of NEEAT_LIST_SIZES.
inline std::vector<NeeatResource> NeeatResources(uint32_t width, uint32_t height, uint32_t list_size, uint32_t lights = MAX_LISTED_TORCHES) {
  using Kind = NeeatResource::Kind;
  // NVIDIA's sums [NV: NEEATBaker.hlsli:33-37, LightsBaker.hlsl:1171: 1/256 of the proxies' buffer kept free above their budget].
  const uint32_t proxies = std::min<uint32_t>(lights * RTXPT_LIGHTING_OPTIMAL_PROXIES_PER_LIGHT / 128 * 129, RTXPT_LIGHTING_MAX_SAMPLING_PROXIES);
  const uint32_t jobs = lights + ((proxies + LLB_MAX_PROXIES_PER_TASK - 1) / LLB_MAX_PROXIES_PER_TASK);
  const uint32_t half_width = (width + RTXPT_NEEAT_EARLY_FEEDBACK_TILE_SIZE - 1) / RTXPT_NEEAT_EARLY_FEEDBACK_TILE_SIZE;
  const uint32_t half_height = (height + RTXPT_NEEAT_EARLY_FEEDBACK_TILE_SIZE - 1) / RTXPT_NEEAT_EARLY_FEEDBACK_TILE_SIZE;
  const nvidia::uint2 tiles = NeeatTiles(width, height, list_size);
  const uint32_t vote_rows = height * LLB_PREPROCESS_PINGPONG_SLICES;
  return {
      {"u_controlBuffer", 0, Kind::STRUCTURED, DXGI_FORMAT_UNKNOWN, sizeof(nvidia::NEEAT::ControlData), 1, 0},
      {"u_lightsBuffer", 1, Kind::STRUCTURED, DXGI_FORMAT_UNKNOWN, sizeof(nvidia::PolymorphicLightInfo), lights, 0},
      {"u_lightsExBuffer", 2, Kind::STRUCTURED, DXGI_FORMAT_UNKNOWN, sizeof(nvidia::PolymorphicLightInfoEx), lights, 0},
      {"u_scratchBuffer", 3, Kind::RAW, DXGI_FORMAT_R32_TYPELESS, 4, jobs * static_cast<uint32_t>(sizeof(nvidia::NEEAT::SamplingProxyBuildProcTask) / 4), 0},
      {"u_scratchList", 4, Kind::TYPED, DXGI_FORMAT_R32_UINT, 4, lights + 1, 0},
      {"u_lightWeights", 5, Kind::TYPED, DXGI_FORMAT_R32_FLOAT, 4, 2 * (lights + 1), 0},
      {"u_historyRemapCurrentToPast", 6, Kind::TYPED, DXGI_FORMAT_R32_UINT, 4, lights + 1, 0},
      {"u_historyRemapPastToCurrent", 7, Kind::TYPED, DXGI_FORMAT_R32_UINT, 4, lights + 1, 0},
      {"u_perLightProxyCounters", 8, Kind::TYPED, DXGI_FORMAT_R32_UINT, 4, lights + 1, 0},
      {"u_lightSamplingProxies", 9, Kind::TYPED, DXGI_FORMAT_R32_UINT, 4, proxies, 0},
      {"u_feedbackTotalWeight", 11, Kind::TEXTURE, DXGI_FORMAT_R32_FLOAT, 4, width, vote_rows},
      {"u_feedbackCandidates", 12, Kind::TEXTURE, DXGI_FORMAT_R32_UINT, 4, width, vote_rows},
      {"u_feedbackTotalWeightScratch", 13, Kind::TEXTURE, DXGI_FORMAT_R32_FLOAT, 4, width, height},
      {"u_feedbackCandidatesScratch", 14, Kind::TEXTURE, DXGI_FORMAT_R32_UINT, 4, width, height},
      {"u_feedbackTotalWeightBlended", 15, Kind::TEXTURE, DXGI_FORMAT_R32_FLOAT, 4, half_width, half_height},
      {"u_feedbackCandidatesBlended", 16, Kind::TEXTURE, DXGI_FORMAT_R32_UINT, 4, half_width, half_height},
      {"u_historyDepth", 17, Kind::TEXTURE, DXGI_FORMAT_R32_FLOAT, 4, width, height},
      {"u_localSamplingBuffer", 18, Kind::TYPED, DXGI_FORMAT_R32_UINT, 4, tiles.x * tiles.y * NEEAT_LIST_SIZES[list_size].places, 0},
      {"u_lightWeightsBoost", 19, Kind::TYPED, DXGI_FORMAT_R32_FLOAT, 4, lights + 1, 0},
      // rt_neeat_inputs.hlsl's.
      {"t_depthBuffer", 10, Kind::TEXTURE, DXGI_FORMAT_R32_FLOAT, 4, width, height},
      {"t_motionVectors", 11, Kind::TEXTURE, DXGI_FORMAT_R16G16_FLOAT, 4, width, height},
  };
}

// A step of the frame's list: an entry point of LightsBaker.hlsl and its groups, or (no entry) the upload of the torches,
// their extra records and the two maps (LightMaps), which must wait for the steps before it, and behind it the fires' triangles
// (rt_fire_lights.hlsl) where there are any. `barrier`: every UAV write before it must be done.
struct NeeatStep {
  const char* entry;
  std::array<uint32_t, 3> groups;
  bool barrier;
};

// A frame: the control buffer's content (upload it first), the early steps (any time before the late ones), the late steps
// (after this frame's depth and motion, before the first pass that picks a torch).
struct NeeatFrame {
  nvidia::NEEAT::ControlData control;
  uint32_t past_torches = 0;  // the last list's, whose map to this one is sent; its other lights' own passes write theirs
  std::vector<NeeatStep> early;
  std::vector<NeeatStep> late;
  // The pickers' constants, b3's neeat_firefly_* (rt_camera.hlsli): every pass's, and that of SHaRC's training paths.
  float firefly_threshold = 0.f;
  float firefly_training = 0.f;
};

struct NeeatView {
  uint64_t trace;      // counts up by one a trace
  uint32_t dlss_mode;  // RENDER_SIZES_*: the row of NEEAT_PICKS
  uint32_t width;
  uint32_t height;
  uint32_t torches;
  // Behind them, in this order [NV: LBC:1178-1190]: the places for the burning placements' triangles and for those triangles'
  // clusters, used or not (rt_fire_host.hpp FireBlocks). 0 and 0: nothing burns.
  uint32_t fire_triangles = 0;
  uint32_t fire_clusters = 0;
  std::array<float, 3> camera;
  std::array<std::array<float, 4>, 4> view_projection;  // the camera's registers: clip = (dot(position, [0]), ...)
  bool reversed_depth;                                  // 1 at the near plane
  // The light that the picture shows as middle grey: 0.18 / the exposure the tone mapper multiplies the scene by [NV: RTXPT
  // ToneMappingPasses.cpp:459 GetPreExposedGray]; Attila's: black + 0.18 x (white - black) of its two points (middle_grey.hpp).
  // 0, not known yet: no filter in that frame.
  float middle_grey;
};

// torch_falloff.hlsli's numbers of the same names.
inline constexpr float TORCH_FIT_SMOOTH = 0.0131040977f;
inline constexpr float TORCH_FIT_LINEAR = 0.0256234743f;

// A torch's record in NVIDIA's list, a point light [NV: PolymorphicLight.hlsli:267-328 PointLight, :845-895 its colour's
// packing: 8 bits a channel of the brightest, that one as a 16-bit logarithm]. NEE-AT reads its place and its power alone;
// the light itself is the game's.
// A torch with a size too: RTXPT makes a sphere light of it, whose power, all that is read, is the same (:88-260).
// [OURS OP-026: the flux. RTXPT's point light gives flux / distance^2 for ever; the game's torch ends at its reach. So the flux
// with which RTXPT's light, over the ball of that reach, gives as much in all as the game's: colour x reach^2 x 1/30 (the
// smooth fall-off's integral of (1 - x)^2 x^2) or 1/12 (the linear one's of (1 - x) x^2), x pi, which the game's diffuse
// light leaves out.]
// A real torch (RT_LIGHT_REAL) has no end: pi x its light at 1 metre, NVIDIA's flux of a point light (:267-328). The game's
// diffuse scale (0.004 or 1) stays out of both: only shares and ratios of the power are read (LightsBaker.hlsl:218-226, :909,
// :1035-1118). The card alone knows it (rt_scene.hlsli SUN_LIGHT_TEXEL), so a fire's triangles come into the torches' unit and
// not the other way round (rt_fire_lights.hlsl FIRE_WRITE), as the sky will have to.
// Black where a value is not finite: no chance in any list.
inline nvidia::PolymorphicLightInfo PackTorch(const LightPlace& light, const std::array<float, 3>& colour, uint32_t kind) {
  nvidia::PolymorphicLightInfo info = {};
  info.ColorTypeAndFlags = static_cast<uint32_t>(nvidia::PolymorphicLightType::kPoint) << nvidia::kPolymorphicLightTypeShift;
  info.Direction2 = 0x00004248u;  // the cone's outer angle, pi, as a half: open on all sides
  const bool linear_falloff = (kind & dlaa_bridge::RT_LIGHT_LINEAR) != 0;
  const bool real = (kind & dlaa_bridge::RT_LIGHT_REAL) != 0;
  const float game_share = (linear_falloff ? 1.f / 12.f : 1.f / 30.f);
  const float real_share = (linear_falloff ? TORCH_FIT_LINEAR : TORCH_FIT_SMOOTH);
  const float scale = 3.14159265f * light.reach * light.reach * (real ? real_share : game_share);
  const std::array<float, 3> flux = {std::max(colour[0], 0.f) * scale, std::max(colour[1], 0.f) * scale, std::max(colour[2], 0.f) * scale};
  const bool finite = std::isfinite(light.place[0]) && std::isfinite(light.place[1]) && std::isfinite(light.place[2])
                      && std::isfinite(flux[0]) && std::isfinite(flux[1]) && std::isfinite(flux[2]);
  if (!finite) return info;
  info.Center = {light.place[0], light.place[1], light.place[2]};
  const float brightest = std::max({flux[0], flux[1], flux[2]});
  if (!(brightest > 0.f)) return info;
  const float range = nvidia::kPolymorphicLightMaxLog2Radiance - nvidia::kPolymorphicLightMinLog2Radiance;
  const float level = std::clamp((std::log2(brightest) - nvidia::kPolymorphicLightMinLog2Radiance) / range, 0.f, 1.f);
  info.LogRadiance = std::min(static_cast<uint32_t>(std::ceil(level * 65534.f)) + 1u, 0xFFFFu);  // up, so no channel is over 1
  const float stored = std::exp2((static_cast<float>(info.LogRadiance - 1u) / 65534.f) * range + nvidia::kPolymorphicLightMinLog2Radiance);
  for (uint32_t channel = 0; channel < 3; ++channel) {
    info.ColorTypeAndFlags |= static_cast<uint32_t>(std::min(flux[channel] / stored, 1.f) * 255.f + 0.5f) << (channel * 8);
  }
  return info;
}

// What lasts from trace to trace. The caller forgets it at a camera cut [NV: RTXPT Sample.cpp:2136-2141].
class NeeatState {
 public:
  // The next trace's lists. Starts over (no votes, the lists by power alone) after a gap in `trace`, a late part that did
  // not run, another size, of the picture or of the lists, or a trace without torches; the caller's Forget (a lost device, new
  // buffers) does too. [NV: LBC:1074-1083 a gap and ResetFeedback, :404 textures made again, :462 another size of the lists: RTXPT makes its
  // passes anew there in every mode (Sample.cpp:2787-2789, :2041), and CreateRenderPasses ends with SceneReloaded (LBC:80-98).]
  // [OURS OP-045: no sky in the list yet (RTXPT keeps it there): the sky has its own sampler until step N3. That is NVIDIA's host
  // with NEEAT_ENABLE_ENVMAP_PROCESSING 0: no sky lights, none of the EnvLights passes.]
  NeeatFrame Begin(const NeeatView& view, const NeeatSettings& settings) {
    // The torches alone, never LISTED_LIGHTS: room counted as black torches makes every torch's part of the list coarser.
    const uint32_t lights = view.torches + view.fire_triangles + view.fire_clusters;
    assert(view.torches <= MAX_LISTED_TORCHES && lights <= settings.light_room && view.dlss_mode < NEEAT_PICKS.size());
    NeeatFrame frame = {};
    if (view.torches == 0) {
      // All zero: the pick sees an empty list [NV: LBC:1049-1062, its form for a bake it skips].
      Forget();
      return frame;
    }
    if (StartsOver(view.trace, view.width, view.height, settings.list_size)) Forget();
    if (updates_ == 0) {
      last_control_ = {};
      jitter_ = {};
      tile_jitter_ = {};
    }
    const bool voted = updates_ != 0;
    last_trace_ = view.trace;
    late_ran_ = false;
    width_ = view.width;
    height_ = view.height;
    list_size_ = settings.list_size;
    odd_ = !odd_;

    // The tiles move by the R2 sequence, from its start again every 1,024 frames [NV: LBC:993-1012].
    const nvidia::uint2 last_tile_jitter = tile_jitter_;
    if (updates_ % 1024 == 0) jitter_ = {};
    constexpr float R2 = 1.32471795724474602596f;
    jitter_ = {std::fmod(jitter_.x + 1.f / R2, 1.f), std::fmod(jitter_.y + 1.f / (R2 * R2), 1.f)};
    const uint32_t tile = NEEAT_LIST_SIZES[settings.list_size].tile;
    tile_jitter_ = {std::min(static_cast<uint32_t>(jitter_.x * tile), tile - 1), std::min(static_cast<uint32_t>(jitter_.y * tile), tile - 1)};
    ++updates_;

    const auto groups = [](uint32_t items, uint32_t size) { return (items + size - 1) / size; };
    const uint32_t vote_groups_x = groups(view.width, LLB_NUM_COMPUTE_THREADS_2D);
    const uint32_t vote_groups_y = groups(view.height, LLB_NUM_COMPUTE_THREADS_2D);

    nvidia::NEEAT::ControlData& control = frame.control;
    control.TotalLightCount = lights;
    control.AnalyticLightCount = view.torches;
    control.TriangleLightCount = view.fire_triangles;
    control.LightClusterCount = view.fire_clusters;
    control.HistoricTotalLightCount = last_control_.TotalLightCount;
    frame.past_torches = last_control_.AnalyticLightCount;
    control.LastFrameTemporalFeedbackAvailable = voted ? 1 : 0;
    control.LastFrameLocalSamplesAvailable = (voted && last_control_.LastFrameTemporalFeedbackAvailable != 0) ? 1 : 0;
    control.ImportanceSamplingType = 2;  // NEE-AT
    control.TemporalFeedbackRequired = 1;
    control.TotalMaxFeedbackCount = voted ? vote_groups_x * vote_groups_y * LLB_NUM_COMPUTE_THREADS_2D * LLB_NUM_COMPUTE_THREADS_2D : 0;
    control.GlobalFeedbackUseWeight = voted ? std::clamp(settings.vote_share, 0.f, 0.95f) : 0.f;
    // [OURS OP-045: also without votes. RTXPT sends 0 then (LBC:1147), but its picks have the share compiled in and so have ours
    // (rt_neeat.hlsli NEEAT_TILE_CANDIDATES); its exact weight of a ray that meets a triangle reads it here (LightSampler.hlsli
    // GetCandidateSampleCounts), and with another share than the picks' the two weights do not add up to 1.]
    control.LocalToGlobalSampleRatio = 0.65f;
    control.LocalSamplingResolution = NeeatTiles(view.width, view.height, settings.list_size);
    control.TileBufferHeight = control.LocalSamplingResolution.y;
    control.ScreenSpaceVsWorldSpaceThreshold = settings.near_screen_threshold;
    control.LocalSamplingTileJitter = tile_jitter_;
    control.LocalSamplingTileJitterPrev = last_tile_jitter;

    nvidia::NEEAT::LightsBakerConstants& constants = control.BakerConstants;
    constants.FeedbackResolution = {view.width, view.height};
    constants.BlendedFeedbackResolution = {groups(view.width, RTXPT_NEEAT_EARLY_FEEDBACK_TILE_SIZE), groups(view.height, RTXPT_NEEAT_EARLY_FEEDBACK_TILE_SIZE)};
    constants.PrevOverCurrentViewportSize = {1.f, 1.f};  // another size starts over
    constants.UpdateCounter = updates_;
    constants.ImportanceBoostIntensityDelta = settings.brighter_boost;
    constants.ImportanceBoostFrustumMul = settings.view_boost;
    constants.ImportanceBoostFrustumFadeDistance = settings.view_boost_fade;
    constants.SceneCameraPos = {view.camera[0], view.camera[1], view.camera[2]};
    constants.DepthDisocclusionThreshold = settings.disocclusion_ratio;
    constants.EnableMotionReprojection = last_control_.LastFrameTemporalFeedbackAvailable;
    constants.ReservoirHistoryDropoff = settings.vote_keep;
    // The weights' two halves take turns, each with room for the longest list.
    constants.CurrentWeightsBufferOffset = odd_ ? 0 : settings.light_room + 1;
    constants.HistoricWeightsBufferOffset = odd_ ? settings.light_room + 1 : 0;
    if (view.fire_clusters != 0) {  // [NV: LightsBaker.h:322-325]
      constants.EnableLightClusters = 1;
      constants.LightClusterLODExponent = 2.f;
      constants.LightClusterLODMultiplier = 3000.f;
      constants.LightClusterBrightnessExponent = 0.5f;
    }
    constants.EnvMapParams.Transform = {{{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}}};
    constants.EnvMapParams.InvTransform = constants.EnvMapParams.Transform;
    constants.EnvMapParams.ColorMultiplier = {1.f, 1.f, 1.f};
    SetFrustum(view, &constants);
    last_control_ = control;
    if (settings.firefly_filter) {
      const FireflyThresholds thresholds = FireflyThresholdsOf(view.dlss_mode, view.middle_grey);
      frame.firefly_threshold = thresholds.paths;
      frame.firefly_training = thresholds.training;
    }

    // The early part. The first group waits for the last trace's picks, whose votes it reads; the upload waits for that group
    // [NV: LBC:1227-1297].
    const std::array<uint32_t, 3> clean_groups = {groups(view.width, LLB_PREPROCESS_BLOCK_SIZE_INNER), groups(view.height, LLB_PREPROCESS_BLOCK_SIZE_INNER), 1};
    const std::array<uint32_t, 3> vote_groups = {vote_groups_x, vote_groups_y, 1};
    const std::array<uint32_t, 3> light_groups = {groups(lights, LLB_NUM_COMPUTE_THREADS), 1, 1};
    const bool clean = voted && settings.clean_votes;
    if (clean) frame.early.push_back({"ProcessFeedbackHistoryPreFilterA", clean_groups, true});
    // One more than the lights: the last counts the pixels without a vote.
    frame.early.push_back({"ResetLightProxyCounters", {groups(lights + 1, LLB_NUM_COMPUTE_THREADS), 1, 1}, !clean});
    frame.early.push_back({"ResetPastToCurrentHistory", {groups(std::max(control.HistoricTotalLightCount, lights), LLB_NUM_COMPUTE_THREADS), 1, 1}, false});
    frame.early.push_back({nullptr, {}, true});
    if (clean) frame.early.push_back({"ProcessFeedbackHistoryPreFilterB", clean_groups, true});
    frame.early.push_back({"ComputeWeights", {groups(lights, LLB_LOCAL_BLOCK_SIZE * LLB_NUM_COMPUTE_THREADS), 1, 1}, true});
    if (view.fire_clusters != 0) frame.early.push_back({"ProcessClusters", {groups(view.fire_clusters, LLB_NUM_COMPUTE_THREADS), 1, 1}, true});  // [NV: LBC:1336-1345]
    if (voted) frame.early.push_back({"ProcessFeedbackHistoryP0", vote_groups, true});
    frame.early.push_back({"ComputeProxyCounts", light_groups, true});
    frame.early.push_back({"ComputeProxyBaselineOffsets", {1, 1, 1}, true});
    frame.early.push_back({"CreateProxyJobs", light_groups, true});
    // The jobs' number is known on the GPU alone: their bound, the shader skips the rest [NV: LBC:1407-1415].
    frame.early.push_back({"ExecuteProxyJobs", {groups(lights + groups(RTXPT_LIGHTING_MAX_SAMPLING_PROXIES, LLB_MAX_PROXIES_PER_TASK), LLB_NUM_COMPUTE_THREADS), 1, 1}, true});

    // The late part [NV: LBC:1471-1550].
    const nvidia::uint2 tiles = control.LocalSamplingResolution;
    frame.late.push_back({"ProcessFeedbackHistoryP1a", {groups(constants.BlendedFeedbackResolution.x, LLB_NUM_COMPUTE_THREADS_2D), groups(constants.BlendedFeedbackResolution.y, LLB_NUM_COMPUTE_THREADS_2D), 1}, true});
    frame.late.push_back({"ProcessFeedbackHistoryP1b", vote_groups, true});
    frame.late.push_back({"ProcessFeedbackHistoryP2", {groups(tiles.x, LLB_NUM_COMPUTE_THREADS_2D), groups(tiles.y, LLB_NUM_COMPUTE_THREADS_2D), 1}, true});
    frame.late.push_back({"ClearFeedbackHistory", vote_groups, false});  // beside P2, which reads the other textures
    frame.late.push_back({"ProcessFeedbackHistoryP3", {tiles.x, tiles.y, 1}, true});
    return frame;
  }

  // The frame's late steps were recorded, and passes that vote follow them.
  void LateRan() { late_ran_ = true; }

  // The next Begin starts over; pass it an empty last list (MatchLights) as well.
  void Forget() { updates_ = 0; }

  // Whether the next Begin at `view` would start over: the two maps must then be "none".
  bool StartsOver(uint64_t trace, uint32_t width, uint32_t height, uint32_t list_size) const {
    return updates_ == 0 || trace != last_trace_ + 1 || !late_ran_ || width != width_ || height != height_ || list_size != list_size_;
  }

 private:
  // The view's planes, a point inside having dot(point, xyz) >= w for each [NV: LBC:934-975]. The far one is not looked at
  // (LightsBaker.hlsl:191); NVIDIA's near plane is that of a reversed depth.
  static void SetFrustum(const NeeatView& view, nvidia::NEEAT::LightsBakerConstants* constants) {
    const auto plane = [&view](std::initializer_list<std::pair<uint32_t, float>> registers) {
      std::array<float, 4> sum = {};
      for (const auto& [index, sign] : registers) {
        for (uint32_t axis = 0; axis < 4; ++axis) sum[axis] += sign * view.view_projection[index][axis];
      }
      const float length = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
      const float scale = (length > 0.f) ? 1.f / length : 0.f;
      return nvidia::float4{sum[0] * scale, sum[1] * scale, sum[2] * scale, -sum[3] * scale};
    };
    constants->FrustumPlanes[0] = plane({{3, 1.f}, {0, 1.f}});
    constants->FrustumPlanes[1] = plane({{3, 1.f}, {0, -1.f}});
    constants->FrustumPlanes[2] = plane({{3, 1.f}, {1, -1.f}});
    constants->FrustumPlanes[3] = plane({{3, 1.f}, {1, 1.f}});
    constants->FrustumPlanes[4] = view.reversed_depth ? plane({{3, 1.f}, {2, -1.f}}) : plane({{2, 1.f}});
    const nvidia::float4& near_plane = constants->FrustumPlanes[4];
    constants->FrustumPlanes[5] = {-near_plane.x, -near_plane.y, -near_plane.z, -near_plane.w - static_cast<float>(DISTANT_LIGHT_DISTANCE)};
  }

  nvidia::NEEAT::ControlData last_control_ = {};
  uint64_t last_trace_ = 0;
  uint32_t updates_ = 0;  // since it last started over; 0: the next one does
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  uint32_t list_size_ = 0;
  nvidia::float2 jitter_ = {};
  nvidia::uint2 tile_jitter_ = {};
  bool odd_ = false;
  bool late_ran_ = false;
};

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_NEEAT_HOST_HPP_
