// The unified mode's ReSTIR PT module (R-1865 step P-0; b_u3d_1215 section 13.16) without the game or the helper.
// G-2, on the CPU: rt_pt_host.hpp's constants equal NVIDIA's settings (a literal table, each with its file:line) with Ray
//   Reconstruction on and off, for each reuse row, Bounces 1 and 2, two frames; each test arm changes its named fields only;
//   the shader's g_Const has every C++ member at its offset; the frame's passes and the buffers' sizes. A program built with
//   CONTROL_PT_PARAMS_NONRR must differ from the table in exactly the 9 fields that follow the denoiser.
// G-10, on the graphics card: the module's shared functions (rt_pt_common.hlsli through units.hlsl) against NVIDIA's formulas in C++: a
//   neighbour past the screen's edge, the material test (control: MUTANT_MATERIALS_SIMILAR), the previous G-buffer's copy of
//   a material, the motion without the cameras' jitter, a thing's own motion with its change of depth and whether it moved.
// G-3 (b)'s own tests, on the card: the identity test's bounds and its rule for a Jacobian of 0 (rt_pt_identity.hlsli) at the
//   cases R-1947 wrote for its judge (B1, Z1-Z11, S1-S6), and the triangle's error scale against its formula in doubles.
// R-2801 (design H-1), on the card: the sky at the first surface against closed forms (sky.hpp); the distance NRD is told (nrd.hpp).
// The passes over a small picture on the card: initial and final here (CheckPicture), temporal in temporal.hpp (T-0 to T-13), spatial,
//   duplication maps and neighbour choice in spatial.hpp (S-1 to S-11), leaves with holes and a box that comes nearer in scenes.hpp;
//   the four passes that the helper runs as ray generation shaders against the same files as compute shaders in forms.hpp;
//   a leaf as one material, a path's random numbers and its first segment in leaf.hpp (L-1 to L-3); the reservoirs' third slot in two_slots.hpp;
//   which rays the own light cache answers where the hits have materials in cells.hpp;
//   cloth and sails the camera sees, through which a share of the light passes, in sheets.hpp, in the Light Bounce's own paths and ReSTIR GI in sheet_hybrid.hpp.
// The drawn triangle's rules in the hybrid's passes, the exact picture and for a shining plant in faces.hpp, in the module's in sky.hpp (part overhang).
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <RTXDI Include folder> [settings | module | temporal | spatial | light |
// uncovered | still | holes | nearing | sky | overhang | nrd | shine | plants | hits | sheets | sheets_hybrid | dark | leaf | water | water_waves [another tree] | water_way | water_bent | haze | two_slots | forms | faces |
// cells | sky_pick | sky_tiles | sky_kept | sky_same | sky_slots | sky_slots_kept | sky_slots_same (sky_pick.hpp)]: all, or that part (settings: G-2, the only one without the card). A program built with
// PICTURE_ODD has settings and one part more, `odd`: every rule a pixel at the size 251 x 141; one built with PICTURE_LARGE has settings
// and `shine_large`: the shine's light (shine.hpp) at 1280 x 720, and takes the number of a set of seeds behind the part.
// Whether the bridge's paths carry a whole scene's light is not tested here: the harness compares them with the helper's own
// paths (its cells `torch` and `open`).
#include <Rtxdi/RtxdiUtils.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "../part_names.hpp"
#include "./cells.hpp"
#include "./check.hpp"
#include "./forms.hpp"
#include "./faces.hpp"
#include "./gpu.hpp"
#include "./leaf.hpp"
#include "./lights.hpp"
#include "./nrd.hpp"
#include "./picture.hpp"
#include "./plants.hpp"
#include "./scenes.hpp"
#include "./sheet_hybrid.hpp"
#include "./sheets.hpp"
#include "./shine.hpp"
#include "./hits.hpp"
#include "./sky.hpp"
#include "./two_slots.hpp"
#include "./sky_pick.hpp"
#include "./spatial.hpp"
#include "./temporal.hpp"
#include "./water.hpp"
#include "./water_way.hpp"

using namespace twattila::dlaa_helper;
using namespace tw_rt_pt;

namespace {

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;

struct Field {
  const char* name;
  size_t offset;
  size_t size;
};
#define FIELD(member) {#member, offsetof(PtConstants, member), sizeof(PtConstants{}.member)}
// Every member the shaders can read, by its name there.
constexpr std::array FIELDS = std::to_array<Field>({
    FIELD(restirPT.reservoirBuffer.reservoirBlockRowPitch),
    FIELD(restirPT.reservoirBuffer.reservoirArrayPitch),
    FIELD(restirPT.reservoirBuffer.pad1),
    FIELD(restirPT.reservoirBuffer.pad2),
    FIELD(restirPT.bufferIndices.initialPathTracerOutputBufferIndex),
    FIELD(restirPT.bufferIndices.temporalResamplingInputBufferIndex),
    FIELD(restirPT.bufferIndices.temporalResamplingOutputBufferIndex),
    FIELD(restirPT.bufferIndices.spatialResamplingInputBufferIndex),
    FIELD(restirPT.bufferIndices.spatialResamplingOutputBufferIndex),
    FIELD(restirPT.bufferIndices.finalShadingInputBufferIndex),
    FIELD(restirPT.bufferIndices.initialPathTracerPreservedBufferIndex),
    FIELD(restirPT.bufferIndices.pad2),
    FIELD(restirPT.initialSampling.numInitialSamples),
    FIELD(restirPT.initialSampling.maxBounceDepth),
    FIELD(restirPT.initialSampling.maxRcVertexLength),
    FIELD(restirPT.initialSampling.pad0),
    FIELD(restirPT.decorrelation.decorrelationFactor),
    FIELD(restirPT.decorrelation.decorrelationStagnancyExponent),
    FIELD(restirPT.decorrelation.decorrelationEmaFactor),
    FIELD(restirPT.decorrelation.decorrelationMode),
    FIELD(restirPT.decorrelation.fireflyReplacementFilterEnable),
    FIELD(restirPT.decorrelation.fireflyReplacementFilterStrength),
    FIELD(restirPT.decorrelation.fireflyReplacementBiasReduction),
    FIELD(restirPT.decorrelation.fireflyReplacementMultiplyBound),
    FIELD(restirPT.reconnection.minConnectionFootprint),
    FIELD(restirPT.reconnection.minConnectionFootprintSigma),
    FIELD(restirPT.reconnection.minPdfRoughness),
    FIELD(restirPT.reconnection.minPdfRoughnessSigma),
    FIELD(restirPT.reconnection.roughnessThreshold),
    FIELD(restirPT.reconnection.distanceThreshold),
    FIELD(restirPT.reconnection.reconnectionMode),
    FIELD(restirPT.reconnection.pad1),
    FIELD(restirPT.temporalResampling.depthThreshold),
    FIELD(restirPT.temporalResampling.normalThreshold),
    FIELD(restirPT.temporalResampling.enablePermutationSampling),
    FIELD(restirPT.temporalResampling.maxHistoryLength),
    FIELD(restirPT.temporalResampling.maxReservoirAge),
    FIELD(restirPT.temporalResampling.enableFallbackSampling),
    FIELD(restirPT.temporalResampling.enableVisibilityBeforeCombine),
    FIELD(restirPT.temporalResampling.uniformRandomNumber),
    FIELD(restirPT.temporalResampling.duplicationBasedHistoryReduction),
    FIELD(restirPT.temporalResampling.historyReductionStrength),
    FIELD(restirPT.temporalResampling.enableAgeBasedRejection),
    FIELD(restirPT.temporalResampling.pad1),
    FIELD(restirPT.hybridShift.maxBounceDepth),
    FIELD(restirPT.hybridShift.maxRcVertexLength),
    FIELD(restirPT.hybridShift.pad1),
    FIELD(restirPT.hybridShift.pad2),
    FIELD(restirPT.boilingFilter.enableBoilingFilter),
    FIELD(restirPT.boilingFilter.boilingFilterStrength),
    FIELD(restirPT.boilingFilter.pad1),
    FIELD(restirPT.boilingFilter.pad2),
    FIELD(restirPT.spatialResampling.numSpatialSamples),
    FIELD(restirPT.spatialResampling.numDisocclusionBoostSamples),
    FIELD(restirPT.spatialResampling.maxTemporalHistory),
    FIELD(restirPT.spatialResampling.duplicationBasedHistoryReduction),
    FIELD(restirPT.spatialResampling.samplingRadius),
    FIELD(restirPT.spatialResampling.normalThreshold),
    FIELD(restirPT.spatialResampling.depthThreshold),
    FIELD(restirPT.spatialResampling.enableSpatialHeuristicMode),
    FIELD(runtime.neighborOffsetMask),
    FIELD(runtime.activeCheckerboardField),
    FIELD(runtime.frameIndex),
    FIELD(runtime.pad1),
    FIELD(eye),
    FIELD(previous_eye),
    FIELD(second_previous_eye),
    FIELD(minimum_throughput),
    FIELD(roulette_continue),
    FIELD(reach),
    FIELD(flags),
    FIELD(extra_mirror_bounces),
    FIELD(torch_tries),
});
#undef FIELD

std::set<std::string> DifferentFields(const PtConstants& a, const PtConstants& b) {
  std::set<std::string> names;
  for (const Field& field : FIELDS) {
    if (std::memcmp(reinterpret_cast<const uint8_t*>(&a) + field.offset, reinterpret_cast<const uint8_t*>(&b) + field.offset, field.size) != 0) {
      names.insert(field.name);
    }
  }
  return names;
}

std::string Joined(const std::set<std::string>& names) {
  std::string joined;
  for (const std::string& name : names) joined += " " + name;
  return joined;
}

// NVIDIA's settings as literals, for a frame of the shipped arm. L: spec:rtxdi-lib@b67f61c:Source/ReSTIRPT.cpp; UI and SR:
// spec:rtxdi@fdbd9b3:Samples/FullSample/Source/UserInterface.cpp and App/SceneRenderer.cpp.
PtConstants Expected(const PtFrame& frame) {
  const bool rr = frame.reconstructed;
  PtConstants expected = {};
  // RtxdiUtils.cpp:127-138: 16 x 16 blocks, 240 x 135 of them at 3840 x 2160.
  expected.restirPT.reservoirBuffer = {.reservoirBlockRowPitch = 61440, .reservoirArrayPitch = 8294400};
  if (frame.lean) {  // L:264-269 (UI:367 Temporal): the slots turn each frame
    const uint32_t now = frame.index & 1u;
    expected.restirPT.bufferIndices = {.initialPathTracerOutputBufferIndex = now, .temporalResamplingInputBufferIndex = 1u - now, .temporalResamplingOutputBufferIndex = now, .finalShadingInputBufferIndex = now, .initialPathTracerPreservedBufferIndex = 2};
  } else {  // L:276-288 (UI:385 TemporalAndSpatial)
    expected.restirPT.bufferIndices = {.temporalResamplingInputBufferIndex = 1, .spatialResamplingOutputBufferIndex = 1, .finalShadingInputBufferIndex = 1, .initialPathTracerPreservedBufferIndex = 2};
  }
  // UI:397 one sample, UI:396 and :2274 one vertex past the depth; the depth: Bounces 1 is 4 (UI:416, Ultra's).
  const uint32_t depth = (frame.bounces == 1 ? 4u : 5u);
  expected.restirPT.initialSampling = {.numInitialSamples = 1, .maxBounceDepth = depth, .maxRcVertexLength = depth + 1};
  expected.restirPT.hybridShift = {.maxBounceDepth = depth, .maxRcVertexLength = depth + 1};  // UI:2280-2284
  // L:41-49; the factor counts with a mode alone (Decorrelation.hlsli:88-96), and above 0 it has the first samples kept (:47-50)
  expected.restirPT.decorrelation = {.decorrelationFactor = (rr ? 0.4f : 0.f), .decorrelationStagnancyExponent = 0.5f, .decorrelationEmaFactor = 0.2f, .decorrelationMode = (rr ? RTXDI_PTDecorrelationMode::Stagnancy : RTXDI_PTDecorrelationMode::None), .fireflyReplacementFilterEnable = (rr ? 1u : 0u), .fireflyReplacementFilterStrength = 0.7f, .fireflyReplacementBiasReduction = 1, .fireflyReplacementMultiplyBound = 15.f};
  // L:56-62
  expected.restirPT.reconnection = {.minConnectionFootprint = 0.02f, .minConnectionFootprintSigma = 0.2f, .minPdfRoughness = 0.1f, .minPdfRoughnessSigma = 0.01f, .roughnessThreshold = 0.1f, .distanceThreshold = 0.f, .reconnectionMode = RTXDI_PTReconnectionMode::Footprint};
  // L:78-89; SR:992-997 (no age limit beside the duplication map: with Ray Reconstruction); L:240 the frame's number
  expected.restirPT.temporalResampling = {.depthThreshold = 0.1f, .normalThreshold = 0.6f, .enablePermutationSampling = 0, .maxHistoryLength = (rr ? 20u : 8u), .maxReservoirAge = 30, .enableFallbackSampling = 1, .enableVisibilityBeforeCombine = (frame.balanced_raytraced ? 1u : 0u), .uniformRandomNumber = rtxdi::JenkinsHash(frame.index), .duplicationBasedHistoryReduction = (rr ? 1u : 0u), .historyReductionStrength = 0.5f, .enableAgeBasedRejection = (rr ? 0u : 1u)};
  expected.restirPT.boilingFilter = {.enableBoilingFilter = (rr ? 0u : 1u), .boilingFilterStrength = 0.2f};  // L:96-98
  // L:105-113; UI:398-400 (Medium), :380 (Fast)
  expected.restirPT.spatialResampling = {.numSpatialSamples = 1, .numDisocclusionBoostSamples = (frame.lean ? 2u : 4u), .maxTemporalHistory = (rr ? 20u : 8u), .duplicationBasedHistoryReduction = (rr ? 1u : 0u), .samplingRadius = (frame.near_reach && !frame.lean ? 16.f : 32.f), .normalThreshold = 0.6f, .depthThreshold = 0.1f, .enableSpatialHeuristicMode = (frame.matched && !frame.lean ? 1u : 0u)};
  expected.runtime = {.neighborOffsetMask = 8191, .frameIndex = frame.index};  // RtxdiResources.cpp:109, 8192 offsets
  expected.eye = frame.eye;
  expected.previous_eye = frame.previous_eye;
  expected.second_previous_eye = frame.second_previous_eye;
  expected.minimum_throughput = 0.05f;  // UI:386
  expected.roulette_continue = 0.8f;    // UI:388
  expected.reach = 3.402823466e+38f;    // PathTracer\RAB_PathTracer.hlsli:170: no end
  expected.flags = (frame.history ? 1u : 0u) | (frame.smoothed_set != 0 ? 2u : 0u);
  expected.extra_mirror_bounces = 4;  // UI:390
  expected.torch_tries = 4;           // UI:394
  return expected;
}

struct Row {
  const char* name;
  bool lean;
  bool near_reach;
  bool matched;
  bool balanced_raytraced;
};
constexpr std::array<Row, 7> ROWS = {{{"medium", false, false, false, false},
                                      {"lean", true, false, false, false},
                                      {"near", false, true, false, false},
                                      {"matched", false, false, true, false},
                                      {"raytraced", false, false, false, true},
                                      {"near+matched+raytraced", false, true, true, true},
                                      {"all", true, true, true, true}}};

PtFrame FrameOf(const Row& row, bool reconstructed, uint32_t bounces, uint32_t index) {
  return {.width = WIDTH, .height = HEIGHT, .index = index, .bounces = bounces, .reconstructed = reconstructed, .lean = row.lean, .near_reach = row.near_reach, .matched = row.matched, .balanced_raytraced = row.balanced_raytraced, .history = index != 1, .smoothed_set = index & 1u, .eye = {1.f, 2.f, 3.f, 0.f}, .previous_eye = {4.f, 5.f, 6.f, 0.f}, .second_previous_eye = {7.f, 8.f, 9.f, 0.f}};
}

// The 9 fields that follow the denoiser (b_u3d_1215 5.3's table, and the factor of the decorrelation: none without a mode).
const std::set<std::string> DENOISER_FIELDS = {
    "restirPT.temporalResampling.maxHistoryLength",
    "restirPT.temporalResampling.duplicationBasedHistoryReduction",
    "restirPT.temporalResampling.enableAgeBasedRejection",
    "restirPT.boilingFilter.enableBoilingFilter",
    "restirPT.decorrelation.decorrelationMode",
    "restirPT.decorrelation.decorrelationFactor",
    "restirPT.decorrelation.fireflyReplacementFilterEnable",
    "restirPT.spatialResampling.duplicationBasedHistoryReduction",
    "restirPT.spatialResampling.maxTemporalHistory",
};

void CheckSettings() {
  for (const bool reconstructed : {true, false}) {
    std::set<std::string> different;
    int frames = 0;
    for (const Row& row : ROWS) {
      for (const uint32_t bounces : {1u, 2u}) {
        for (const uint32_t index : {1u, 3u}) {
          const PtFrame frame = FrameOf(row, reconstructed, bounces, index);
          different.merge(DifferentFields(MakePtConstants(frame), Expected(frame)));
          ++frames;
        }
      }
    }
#if defined(CONTROL_PT_PARAMS_NONRR)
    if (reconstructed) {
      Check(different == DENOISER_FIELDS, std::format("G-2 control: {} fields off NVIDIA's settings:{}", different.size(), Joined(different)));
    }
#else
    Check(different.empty(), std::format("G-2a: {} frames with Ray Reconstruction {}: {} fields off NVIDIA's settings{}", frames,
                                         (reconstructed ? "on" : "off"), different.size(), Joined(different)));
#endif
  }
}

// The player's three presets at the three Bounces (rt_pt_host.hpp SetPtQuality) as literals. UI:367-383 Fast, :385-401 Medium, :403-426
// Ultra; its depths 3, 3, 4 are Bounces 1.
void CheckPresets() {
  struct Preset {
    PtQuality quality;
    const char* name;
    float minimum_throughput;
    float roulette_continue;
    uint32_t depth;
    uint32_t boost;
    uint32_t tries;              // UI:376, :394, :412
    std::array<bool, 3> passes;  // select, temporal, spatial
  };
  constexpr std::array<Preset, 3> PRESETS = {{{PtQuality::FAST, "Fast", 0.1f, 0.8f, 3, 2, 2, {false, true, false}},
                                              {PtQuality::MEDIUM, "Medium", 0.05f, 0.8f, 3, 4, 4, {false, true, true}},
                                              {PtQuality::ULTRA, "Ultra", 0.02f, 1.f, 4, 8, 6, {true, true, true}}}};
  // While no surface picks the sky every preset ends paths at RTXDI's own 0.01, with the first ray's sky and without (the second surface's
  // comes with a ray in both). With the sky's map each has its own number, Fast 0.05 while the first ray brings the first surface's sky:
  // never where that surface alone (0.04 a channel at least) would end the path.
  // With the first ray's sky (PT_SKY_FIRST) the temporal pass asks the kept sample's shade, but in arm k.
  for (const Preset& preset : PRESETS) {
    PtFrame frame = {.width = WIDTH, .height = HEIGHT, .reconstructed = true, .sky_first = true};
    SetPtQuality(preset.quality, 1, &frame);
    const PtConstants with_sky = MakePtConstants(frame);
    PtFrame picked = {.width = WIDTH, .height = HEIGHT, .reconstructed = true, .sky_first = true, .sky_picked = true};
    SetPtQuality(preset.quality, 1, &picked);
    const float with_map = MakePtConstants(picked).minimum_throughput;
    PtFrame neither = {.width = WIDTH, .height = HEIGHT, .reconstructed = true};
    SetPtQuality(preset.quality, 1, &neither);
    const float without = MakePtConstants(neither).minimum_throughput;
    Check(with_map == std::min(preset.minimum_throughput, 0.05f) && with_map < 0.04f * std::sqrt(3.f) && without == 0.01f,
          std::format("R-2580: {}: paths end below {} with the first ray's sky and the sky's map, below {} with neither", preset.name, with_map, without));
    frame.arm = PtArm::SKY_UNCHECKED;
    const PtConstants unchecked = MakePtConstants(frame);
    // Straight through water at Fast and Medium, a surface at Ultra (RTX Remix a437ee8 rtx_options.cpp:434, :492, :514).
    Check(with_sky.flags == (PT_SKY_FIRST | (preset.quality == PtQuality::ULTRA ? PT_WATER_BENT : 0u)) && with_sky.minimum_throughput == 0.01f
              && with_sky.restirPT.temporalResampling.enableVisibilityBeforeCombine == 1
              && DifferentFields(unchecked, with_sky) == std::set<std::string>{"restirPT.temporalResampling.enableVisibilityBeforeCombine"},
          std::format("R-2801: {} with the first ray's sky: flags {}, paths end below {}, shadow check {}, in arm k {}", preset.name, with_sky.flags,
                      with_sky.minimum_throughput, with_sky.restirPT.temporalResampling.enableVisibilityBeforeCombine,
                      unchecked.restirPT.temporalResampling.enableVisibilityBeforeCombine));
    PtFrame other_water = frame;
    other_water.water_bent = !frame.water_bent;
    Check(MakePtConstants(other_water).flags == (with_sky.flags ^ PT_WATER_BENT), std::format("R-2386: {}, PLANTED the other form of water: flags {} for {}", preset.name, MakePtConstants(other_water).flags, with_sky.flags));
    // Where no last place fits: the path of the same pixel at Fast alone; the row's other form, and the tests' one that takes it everywhere, change
    // their one field each.
    const uint32_t fallback = (preset.quality == PtQuality::FAST) ? 1u : 0u;
    PtFrame other_start = neither;
    other_start.temporal_fallback = 1u - fallback;
    PtFrame shipped = neither;
    shipped.temporal_fallback = 1;
    PtFrame everywhere = neither;
    everywhere.temporal_fallback = 2;
    const PtConstants own = MakePtConstants(neither);
    const PtConstants other = MakePtConstants(other_start);
    Check(own.restirPT.temporalResampling.enableFallbackSampling == fallback && other.restirPT.temporalResampling.enableFallbackSampling == 1u - fallback
              && DifferentFields(other, own) == std::set<std::string>{"restirPT.temporalResampling.enableFallbackSampling"}
              && DifferentFields(MakePtConstants(everywhere), MakePtConstants(shipped)) == std::set<std::string>{"restirPT.temporalResampling.normalThreshold"},
          std::format("R-3318: {}: the temporal pass's fallback {}, the row's other form {}", preset.name, own.restirPT.temporalResampling.enableFallbackSampling,
                      other.restirPT.temporalResampling.enableFallbackSampling));
  }
  // Without caustics no path is joined at a surface that may lose its shine by the path before it (PT_NO_CAUSTICS): the library joins above its
  // threshold, the shine is lost up to PT_CAUSTIC_ROUGHNESS. Nothing else changes.
  {
    PtFrame frame = {.width = WIDTH, .height = HEIGHT, .reconstructed = true};
    const PtConstants before = MakePtConstants(frame);
    frame.no_caustics = true;
    const PtConstants after = MakePtConstants(frame);
    const std::set<std::string> changed = DifferentFields(after, before);
    Check(after.restirPT.reconnection.roughnessThreshold == PT_CAUSTIC_ROUGHNESS && before.restirPT.reconnection.roughnessThreshold < PT_CAUSTIC_ROUGHNESS && after.flags == (before.flags | PT_NO_CAUSTICS)
              && changed.contains("restirPT.reconnection.roughnessThreshold") && changed.size() <= 2,
          std::format("nf-caustics-off-row: paths are joined at surfaces rougher than {} (before {}), flags {}, {} fields differ", after.restirPT.reconnection.roughnessThreshold,
                      before.restirPT.reconnection.roughnessThreshold, after.flags, changed.size()));
  }
  // The direct light's memory brought the first surface's sky (PT_SKY_DIRECT): the paths hold none, so there is no shade to ask over time,
  // and the water's paths bring their own sky beside grass, as with PT_SKY_FIRST.
  {
    PtFrame frame = {.width = WIDTH, .height = HEIGHT, .reconstructed = true, .sky_direct = true};
    SetPtQuality(PtQuality::MEDIUM, 1, &frame);
    const PtConstants constants = MakePtConstants(frame);
    const uint32_t water = PtWaterConstants(constants).flags;
    Check(constants.flags == PT_SKY_DIRECT && constants.minimum_throughput == 0.01f && constants.restirPT.temporalResampling.enableVisibilityBeforeCombine == 0
              && water == PT_SKY_UNREAD,
          std::format("R-2545: the sky from the memory: flags {}, paths end below {}, shadow check {}, the water's flags {}", constants.flags, constants.minimum_throughput,
                      constants.restirPT.temporalResampling.enableVisibilityBeforeCombine, water));
  }
  // The shine's sky alone in the paths (PT_LOBES without PT_SKY_FIRST): its shade is asked over time too.
  {
    PtFrame frame = {.width = WIDTH, .height = HEIGHT, .reconstructed = true, .lobes = true};
    SetPtQuality(PtQuality::MEDIUM, 1, &frame);
    const PtConstants constants = MakePtConstants(frame);
    Check(constants.flags == PT_LOBES && constants.restirPT.temporalResampling.enableVisibilityBeforeCombine == 1,
          std::format("S1: the shine's sky alone: flags {}, shadow check {}", constants.flags, constants.restirPT.temporalResampling.enableVisibilityBeforeCombine));
  }
  for (const Preset& preset : PRESETS) {
    for (const uint32_t row : {1u, 2u, 3u}) {
      PtFrame frame = {.width = WIDTH, .height = HEIGHT, .reconstructed = true, .sky_picked = true};
      SetPtQuality(preset.quality, row, &frame);
      const PtConstants constants = MakePtConstants(frame);
      const PtPasses passes = PtPassesOf(constants.restirPT);
      const uint32_t depth = preset.depth + row - 1;
      const auto right = [&](float throughput) {
        return constants.minimum_throughput == throughput && constants.roulette_continue == preset.roulette_continue && constants.restirPT.initialSampling.maxBounceDepth == depth
               && constants.restirPT.hybridShift.maxBounceDepth == depth && frame.bounces + 3 == depth
               && constants.torch_tries == preset.tries && constants.restirPT.spatialResampling.numDisocclusionBoostSamples == preset.boost
               && std::array{passes.select, passes.temporal, passes.spatial} == preset.passes;
      };
      Check(right(preset.minimum_throughput) && !right(preset.minimum_throughput * 0.5f),
            std::format("T8 (c): {} at Bounces {}: depth {}, paths end below {}, {} neighbours without history", preset.name, row, constants.restirPT.initialSampling.maxBounceDepth,
                        constants.minimum_throughput, constants.restirPT.spatialResampling.numDisocclusionBoostSamples));
    }
  }
}

struct ArmCase {
  PtArm arm;
  std::set<std::string> fields;
  std::array<bool, 5> passes;  // select, temporal, spatial, duplication map, smoothed map
};

void CheckArms() {
  const std::string decorrelation = "restirPT.decorrelation.";
  const std::string temporal = "restirPT.temporalResampling.";
  const std::string spatial = "restirPT.spatialResampling.";
  const std::string slots = "restirPT.bufferIndices.";
  const std::set<std::string> unbiased = {decorrelation + "decorrelationMode", decorrelation + "decorrelationFactor", decorrelation + "fireflyReplacementFilterEnable",
                                          temporal + "duplicationBasedHistoryReduction", spatial + "duplicationBasedHistoryReduction",
                                          temporal + "enableVisibilityBeforeCombine"};
  const auto with = [](std::set<std::string> names, const std::string& name) {
    names.insert(name);
    return names;
  };
  const auto without = [](std::set<std::string> names, const std::string& name) {
    names.erase(name);
    return names;
  };
  std::set<std::string> cut = without(unbiased, temporal + "duplicationBasedHistoryReduction");
  cut.erase(spatial + "duplicationBasedHistoryReduction");
  // Spatial alone (L:270-275): its slots 0 and 1, the temporal pass's both 0.
  const std::vector<ArmCase> cases = {
      {PtArm::SHIPPED, {}, {false, true, true, true, true}},
      {PtArm::NO_FIREFLY, {decorrelation + "fireflyReplacementFilterEnable"}, {false, true, true, true, true}},
      {PtArm::UNBIASED, unbiased, {false, true, true, false, false}},
      {PtArm::UNIFORM, with(without(unbiased, decorrelation + "decorrelationFactor"), decorrelation + "fireflyReplacementBiasReduction"), {false, true, true, false, false}},
      {PtArm::HISTORY_CUT, cut, {false, true, true, true, false}},
      {PtArm::NO_SHADOW_CHECK, without(unbiased, temporal + "enableVisibilityBeforeCombine"), {false, true, true, false, false}},
      {PtArm::SPATIAL_ONLY, with(unbiased, slots + "temporalResamplingInputBufferIndex"), {false, false, true, false, false}},
      {PtArm::INITIAL_ONLY,
       {decorrelation + "decorrelationMode", decorrelation + "decorrelationFactor", decorrelation + "fireflyReplacementFilterEnable",
        decorrelation + "fireflyReplacementBiasReduction"},
       {false, true, true, true, false}},
      {PtArm::PERMUTATION, {temporal + "enablePermutationSampling"}, {false, true, true, true, true}},
      {PtArm::SKY_UNCHECKED, {}, {false, true, true, true, true}},  // without the first ray's sky there is no check to leave out
  };
  PtFrame frame = FrameOf(ROWS[0], true, 1, 3);
  const PtConstants shipped = MakePtConstants(frame);
  for (const ArmCase& arm_case : cases) {
    frame.arm = arm_case.arm;
    const PtConstants constants = MakePtConstants(frame);
    const std::set<std::string> different = DifferentFields(constants, shipped);
    const PtPasses passes = PtPassesOf(constants.restirPT);
    const std::array<bool, 5> ran = {passes.select, passes.temporal, passes.spatial, passes.duplication_map, passes.smoothed_map};
    Check(different == arm_case.fields && ran == arm_case.passes && !passes.boiling_filter
              && passes.firefly_test != arm_case.fields.contains(decorrelation + "fireflyReplacementFilterEnable"),
          std::format("G-2b: arm {}: {} named fields, passes {:d}{:d}{:d}{:d}{:d}, boiling filter {:d}, firefly test {:d}{}", static_cast<char>(arm_case.arm), different.size(),
                      ran[0], ran[1], ran[2], ran[3], ran[4], passes.boiling_filter, passes.firefly_test, (different == arm_case.fields ? "" : ":" + Joined(different))));
  }
  // The rows' passes, Ray Reconstruction on and off: F's Render() (ReSTIRPTRenderPasses.cpp:95-144). The boiling filter runs behind every temporal pass
  // without Ray Reconstruction, the firefly test behind every spatial pass with it.
  struct RowPasses {
    size_t row;
    bool reconstructed;
    std::array<bool, 5> passes;
  };
  for (const RowPasses& expected : std::to_array<RowPasses>({{0, true, {false, true, true, true, true}},
                                                             {0, false, {false, true, true, false, false}},
                                                             {1, true, {false, true, false, true, true}},
                                                             {1, false, {false, true, false, false, false}},
                                                             {3, true, {true, true, true, true, true}},
                                                             {6, true, {false, true, false, true, true}}})) {
    const PtPasses passes = PtPassesOf(MakePtConstants(FrameOf(ROWS[expected.row], expected.reconstructed, 1, 3)).restirPT);
    Check(std::array<bool, 5>{passes.select, passes.temporal, passes.spatial, passes.duplication_map, passes.smoothed_map} == expected.passes
              && passes.boiling_filter == (expected.passes[1] && !expected.reconstructed) && passes.firefly_test == (expected.passes[2] && expected.reconstructed),
          std::format("G-2d: passes of row {} with Ray Reconstruction {}: boiling filter {:d}, firefly test {:d}", ROWS[expected.row].name, (expected.reconstructed ? "on" : "off"),
                      passes.boiling_filter, passes.firefly_test));
  }
  // The third slot of the reservoirs: where a factor above 0 has the initial samples kept, whatever the denoiser.
  struct SlotRow {
    PtArm arm;
    bool reconstructed;
    bool preserved;
  };
  for (const SlotRow& at : std::to_array<SlotRow>({{PtArm::SHIPPED, true, true},
                                                   {PtArm::SHIPPED, false, false},
                                                   {PtArm::UNBIASED, true, false},
                                                   {PtArm::UNIFORM, false, true},
                                                   {PtArm::INITIAL_ONLY, false, true}})) {
    for (const size_t row : {size_t{0}, size_t{1}}) {
      PtFrame asked = FrameOf(ROWS[row], at.reconstructed, 1, 3);
      asked.arm = at.arm;
      const PtSizes sizes = PtSizesOf(WIDTH, HEIGHT, PtPassesOf(MakePtConstants(asked).restirPT).preserved);
      Check(sizes.slice_reservoirs == 8294400 && sizes.reservoir_bytes == (at.preserved ? 1592524800 : 1061683200) && sizes.selection_bytes == 132710400,
            std::format("G-2d: arm {}, row {}, Ray Reconstruction {}: {} bytes of reservoirs, {} of neighbour choices at {} x {}", static_cast<char>(at.arm), ROWS[row].name,
                        (at.reconstructed ? "on" : "off"), sizes.reservoir_bytes, sizes.selection_bytes, WIDTH, HEIGHT));
    }
  }
}

// The leaf members of a cbuffer's type under `prefix`, with their offsets.
void Leaves(ID3D12ShaderReflectionType* type, const std::string& prefix, size_t base, std::map<std::string, size_t>* leaves) {
  D3D12_SHADER_TYPE_DESC desc = {};
  type->GetDesc(&desc);
  if (desc.Members == 0) {
    (*leaves)[prefix] = base;
    return;
  }
  for (UINT member = 0; member < desc.Members; ++member) {
    ID3D12ShaderReflectionType* member_type = type->GetMemberTypeByIndex(member);
    D3D12_SHADER_TYPE_DESC member_desc = {};
    member_type->GetDesc(&member_desc);
    Leaves(member_type, prefix + (prefix.empty() ? "" : ".") + type->GetMemberTypeName(member), base + member_desc.Offset, leaves);
  }
}

using Double3 = std::array<double, 3>;

// A camera's registers as the add-on sends them (clip = (dot(position, [0]), ...)), in doubles: reversed depth, 60 degrees
// high, its jitter `jitter` pixels.
struct Camera {
  std::array<std::array<double, 4>, 4> registers;
};
Camera CameraAt(const Double3& eye, double yaw, double pitch, const std::array<double, 2>& jitter) {
  const Double3 forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const Double3 right = {std::cos(yaw), 0., -std::sin(yaw)};
  const Double3 up = {-std::sin(yaw) * std::sin(pitch), std::cos(pitch), -std::cos(yaw) * std::sin(pitch)};
  const double scale_y = 1. / std::tan(3.14159265358979 / 6.);
  const double scale_x = scale_y * HEIGHT / WIDTH;
  const std::array<double, 2> clip_jitter = {jitter[0] * 2. / WIDTH, -jitter[1] * 2. / HEIGHT};
  Camera camera = {};
  const auto offset = [&](const std::array<double, 4>& row) { return -((row[0] * eye[0]) + (row[1] * eye[1]) + (row[2] * eye[2])); };
  for (size_t axis = 0; axis < 3; ++axis) {
    camera.registers[0][axis] = (right[axis] * scale_x) + (forward[axis] * clip_jitter[0]);
    camera.registers[1][axis] = (up[axis] * scale_y) + (forward[axis] * clip_jitter[1]);
    camera.registers[3][axis] = forward[axis];
  }
  for (auto& row : camera.registers) row[3] = offset(row);
  camera.registers[2][3] = 1.;
  return camera;
}
double Dot(const std::array<double, 4>& row, const Row4& position) {
  return (row[0] * position[0]) + (row[1] * position[1]) + (row[2] * position[2]) + row[3];
}

void CheckFunctions(Gpu* gpu, const std::string& repository, const std::string& include) {
  const std::string file = repository + "\\test\\tw_rt_pt\\units.hlsl";
  std::mt19937 random(1221);
  std::uniform_real_distribution<float> unit(0.f, 1.f);

  Kernel layout;
  if (gpu->Compile(file, include, {"UNIT_LAYOUT"}, &layout)) {
    std::map<std::string, size_t> leaves;
    Leaves(layout.reflection->GetConstantBufferByName("g_Const")->GetVariableByIndex(0)->GetType(), "", 0, &leaves);
    size_t wrong = 0;
    for (const Field& field : FIELDS) {
      const auto found = leaves.find(field.name);
      if (found == leaves.end() || found->second != field.offset) {
        std::printf("  %s: C++ %zu, the shader %s\n", field.name, field.offset,
                    (found == leaves.end()) ? "has none" : std::to_string(found->second).c_str());
        ++wrong;
      }
    }
    Check(wrong == 0 && leaves.size() == FIELDS.size(),
          std::format("G-2c: {} of g_Const's {} members off the C++ layout ({} there)", wrong, leaves.size(), FIELDS.size()));
  } else {
    Check(false, "G-2c: units.hlsl UNIT_LAYOUT");
  }

  // A unit's kernel over `inputs`, `count` results.
  const auto run = [&](const std::vector<std::string>& defines, const std::vector<Row4>& inputs, uint32_t count,
                       const std::map<std::string, std::vector<uint8_t>>& constants, ID3D12Resource* motion = nullptr, const std::vector<TextChange>& changes = {}) {
    Kernel kernel;
    if (!gpu->Compile(file, include, defines, &kernel, changes)) return std::vector<std::array<uint32_t, 4>>{};
    const ComPtr<ID3D12Resource> input = gpu->Upload(inputs.data(), inputs.size() * sizeof(Row4));
    const ComPtr<ID3D12Resource> output = gpu->Writable(uint64_t{count} * 16);
    std::map<std::string, Bound> bound = {
        {"unit_inputs", {.resource = input.Get(), .elements = static_cast<UINT>(inputs.size()), .stride = 16}},
        {"unit_outputs", {.resource = output.Get(), .elements = count, .stride = 16}}};
    if (motion != nullptr) bound["render_motion"] = {.resource = motion, .format = DXGI_FORMAT_R32G32B32A32_FLOAT};
    if (!gpu->Run(kernel, bound, constants, {(count + 63) / 64, 1, 1})) return std::vector<std::array<uint32_t, 4>>{};
    const std::vector<uint8_t> bytes = gpu->ReadBuffer(output.Get(), uint64_t{count} * 16);
    std::vector<std::array<uint32_t, 4>> results(bytes.size() / 16);
    std::memcpy(results.data(), bytes.data(), bytes.size());
    return results;
  };
  // b3 (rt_camera.hlsli Paths) and b0's size (rt_scene.hlsli Settings).
  struct Paths {
    std::array<Row4, 4> view_projection = {};
    std::array<Row4, 4> previous_view_projection = {};
    uint32_t bounce_width = WIDTH;
    uint32_t bounce_height = HEIGHT;
    uint32_t bounce_scale = 1;
    std::array<uint32_t, 13> rest = {};
  };
  const auto bytes_of = [](const auto& data) {
    const auto* first = reinterpret_cast<const uint8_t*>(&data);
    return std::vector<uint8_t>(first, first + sizeof(data));
  };
  const std::array<uint32_t, 12> settings = {0, 0, 0, 0, WIDTH, HEIGHT};

  constexpr uint32_t CASES = 65536;
  {
    std::vector<Row4> inputs(CASES);
    const auto edge = [](uint32_t index, int size) { return (index < 128) ? static_cast<int>(index) - 64 : size - 64 + static_cast<int>(index - 128); };
    for (uint32_t index = 0; index < CASES; ++index) {
      inputs[index] = {std::bit_cast<float>(edge(index & 255u, WIDTH)), std::bit_cast<float>(edge(index >> 8, HEIGHT)), 0.f, 0.f};
    }
    const auto results = run({"UNIT_CLAMP"}, inputs, CASES, {{"Paths", bytes_of(Paths{})}});
    size_t wrong = 0;
    size_t old_wrong = 0;
    for (uint32_t index = 0; index < results.size(); ++index) {
      // src: spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_SpatialHelpers.hlsli:20-35
      const auto reflect = [](int value, int size) {
        if (value < 0) value = -value;
        return (value >= size) ? (2 * size) - value - 1 : value;
      };
      const std::array<int, 2> pixel = {std::bit_cast<int>(inputs[index][0]), std::bit_cast<int>(inputs[index][1])};
      const std::array<uint32_t, 2> expected = {static_cast<uint32_t>(reflect(pixel[0], WIDTH)), static_cast<uint32_t>(reflect(pixel[1], HEIGHT))};
      wrong += (results[index][0] != expected[0] || results[index][1] != expected[1]) ? 1 : 0;
      const std::array<int, 2> old = {std::clamp(pixel[0], 0, static_cast<int>(WIDTH) - 1), std::clamp(pixel[1], 0, static_cast<int>(HEIGHT) - 1)};
      old_wrong += (static_cast<uint32_t>(old[0]) != expected[0] || static_cast<uint32_t>(old[1]) != expected[1]) ? 1 : 0;
    }
    Check(results.size() == CASES && wrong == 0, std::format("G-10a: {} of {} pixels off F's mirrored edge", wrong, results.size()));
    Check(old_wrong > 0, std::format("G-10a control: the edge pixel instead differs at {}", old_wrong));
  }
  {
    std::vector<Row4> inputs(size_t{CASES} * 4);
    std::uniform_int_distribution<int> byte(0, 255);
    for (size_t index = 0; index < CASES; ++index) {
      for (size_t side = 0; side < 4; ++side) {
        for (float& value : inputs[(index * 4) + side]) value = (index < CASES / 2) ? static_cast<float>(byte(random)) / 255.f : unit(random);
      }
      // Near pairs too: a second material beside the first.
      if (index % 2 == 0) {
        for (size_t side = 0; side < 2; ++side) {
          for (size_t channel = 0; channel < 4; ++channel) {
            const float moved = inputs[(index * 4) + side][channel] + ((inputs[(index * 4) + side + 2][channel] - 0.5f) * 0.6f);
            inputs[(index * 4) + side + 2][channel] = std::clamp(moved, 0.f, 1.f);
          }
        }
      }
    }
    // F's formula in float32, its order: RAB_Material.hlsli:112-128, Math.hlsli:20-23, HelperFunctions.hlsli:34-37.
    struct Verdict {
      bool similar;
      bool edge;
    };
    const auto judge = [&](size_t index) -> Verdict {
      const Row4& a = inputs[index * 4];
      const Row4& a_f0 = inputs[(index * 4) + 1];
      const Row4& b = inputs[(index * 4) + 2];
      const Row4& b_f0 = inputs[(index * 4) + 3];
      const auto luminance = [](const Row4& colour) { return (colour[0] * 0.299f) + (colour[1] * 0.587f) + (colour[2] * 0.114f); };
      const float roughness = std::abs(a[3] - b[3]);
      const float roughness_limit = 0.5f * std::max(a[3], b[3]);
      const float f0 = std::abs(luminance(a_f0) - luminance(b_f0));
      const float albedo = std::abs(luminance(a) - luminance(b));
      return {.similar = roughness <= roughness_limit && f0 <= 0.25f && albedo <= 0.25f,
              .edge = (roughness != roughness_limit && std::abs(roughness - roughness_limit) <= 1e-5f * roughness_limit)
                      || std::abs(f0 - 0.25f) <= 2.5e-6f || std::abs(albedo - 0.25f) <= 2.5e-6f};
    };
    for (const bool mutant : {false, true}) {
      std::vector<std::string> defines = {"UNIT_MATERIALS"};
      if (mutant) defines.emplace_back("MUTANT_MATERIALS_SIMILAR");
      const auto results = run(defines, inputs, CASES, {});
      size_t wrong = 0;
      size_t edges = 0;
      size_t dissimilar = 0;
      for (size_t index = 0; index < results.size(); ++index) {
        const Verdict verdict = judge(index);
        edges += verdict.edge ? 1 : 0;
        dissimilar += verdict.similar ? 0 : 1;
        wrong += (!verdict.edge && (results[index][0] != 0) != verdict.similar) ? 1 : 0;
      }
      if (mutant) {
        Check(wrong > 0, std::format("G-10b control: every pair alike is off F's formula at {}", wrong));
      } else {
        Check(results.size() == CASES && wrong == 0 && edges * 1000 <= CASES && dissimilar * 100 >= CASES,
              std::format("G-10b: {} of {} pairs off F's material test ({} dissimilar, {} at a threshold's edge)", wrong, results.size(), dissimilar, edges));
      }
    }
  }
  {
    const auto results = run({"UNIT_COPY"}, {{}}, 256, {});
    size_t same = 0;
    for (const auto& result : results) same += result[0];
    Check(same == 256, std::format("G-10c: {} of 256 values of the previous G-buffer's fields unchanged", same));
  }
  {
    constexpr uint32_t POINTS = 4096;
    const Double3 eye = {120., 35., -80.};
    const std::array<double, 2> jitter = {0.37, -0.21};
    const std::array<double, 2> previous_jitter = {-0.44, 0.13};
    const Camera now = CameraAt(eye, 0.7, -0.35, jitter);
    const Camera now_steady = CameraAt(eye, 0.7, -0.35, {0., 0.});
    for (const bool still : {false, true}) {
      const Double3 previous_eye = still ? eye : Double3{119.2, 34.9, -80.6};
      const double previous_yaw = still ? 0.7 : 0.72;
      const Camera previous = CameraAt(previous_eye, previous_yaw, -0.35, previous_jitter);
      const Camera previous_steady = CameraAt(previous_eye, previous_yaw, -0.35, {0., 0.});
      Paths paths;
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) {
          paths.view_projection[row][column] = static_cast<float>(now.registers[row][column]);
          paths.previous_view_projection[row][column] = static_cast<float>(previous.registers[row][column]);
        }
      }
      const auto pixel_of = [](const Camera& camera, const Row4& position) {
        const double w = Dot(camera.registers[3], position);
        return std::array<double, 3>{((Dot(camera.registers[0], position) / w * 0.5) + 0.5) * WIDTH,
                                     ((Dot(camera.registers[1], position) / w * -0.5) + 0.5) * HEIGHT, w};
      };
      // A surface under each pixel's centre: the ray through it (this frame's jitter), 5 to 300 m deep.
      std::vector<Row4> inputs(size_t{POINTS} * 2);
      for (uint32_t index = 0; index < POINTS; ++index) {
        const std::array<uint32_t, 2> pixel = {static_cast<uint32_t>(unit(random) * WIDTH) % WIDTH, static_cast<uint32_t>(unit(random) * HEIGHT) % HEIGHT};
        const double depth = 5. * std::pow(60., unit(random));
        const auto& r = now.registers;
        const double scale_x = std::hypot(now_steady.registers[0][0], now_steady.registers[0][1], now_steady.registers[0][2]);
        const double scale_y = std::hypot(now_steady.registers[1][0], now_steady.registers[1][1], now_steady.registers[1][2]);
        const double x = ((((pixel[0] + 0.5) / WIDTH) - 0.5) * 2.) - (jitter[0] * 2. / WIDTH);
        const double y = ((((pixel[1] + 0.5) / HEIGHT) - 0.5) * -2.) + (jitter[1] * 2. / HEIGHT);
        for (size_t axis = 0; axis < 3; ++axis) {
          const double right = now_steady.registers[0][axis] / scale_x;
          const double up = now_steady.registers[1][axis] / scale_y;
          inputs[index][axis] = static_cast<float>(eye[axis] + (((right * x / scale_x) + (up * y / scale_y) + r[3][axis]) * depth));
        }
        inputs[size_t{index} + POINTS] = {static_cast<float>(pixel[0]), static_cast<float>(pixel[1]), 0.f, 0.f};
      }
      const auto results = run({"UNIT_MOTION"}, inputs, POINTS, {{"Paths", bytes_of(paths)}, {"Settings", bytes_of(settings)}});
      double worst = 0.;
      double worst_depth = 0.;
      size_t jittered_off = 0;
      for (size_t index = 0; index < results.size(); ++index) {
        const Row4& position = inputs[index];
        const auto seen = pixel_of(previous_steady, position);
        const auto here = pixel_of(now_steady, position);
        const auto jittered = pixel_of(previous, position);
        const auto here_jittered = pixel_of(now, position);
        const std::array<double, 2> expected = {seen[0] - here[0], seen[1] - here[1]};
        const std::array<double, 2> error = {std::abs(std::bit_cast<float>(results[index][0]) - expected[0]),
                                             std::abs(std::bit_cast<float>(results[index][1]) - expected[1])};
        worst = std::max({worst, error[0], error[1]});
        worst_depth = std::max(worst_depth, std::abs(std::bit_cast<float>(results[index][2]) - (seen[2] - here[2])));
        jittered_off += (std::abs(jittered[0] - here_jittered[0] - expected[0]) > 0.1 || std::abs(jittered[1] - here_jittered[1] - expected[1]) > 0.1) ? 1 : 0;
      }
      Check(results.size() == POINTS && worst <= 0.1 && worst_depth <= 1e-3,
            std::format("G-10d: a {} camera: the motion within {:.4f} px and {:.2e} m of the projection without jitter", (still ? "still" : "moving"), worst, worst_depth));
      if (still) {
        Check(jittered_off * 2 >= POINTS, std::format("G-10d control: the motion with the jitter kept is off at {} of {}", jittered_off, POINTS));
      }
      // The game's motion with a thing's own way in it, a sixth of the points each: none; 0.3 m along the view, either way; a third of the
      // threshold along it; a pixel across it; from behind the last camera.
      std::vector<Row4> texels(size_t{WIDTH} * HEIGHT);
      std::vector<size_t> owner(texels.size());  // two points on one pixel: the last one's motion stands there
      const auto texel_of = [&](size_t index) { return (static_cast<size_t>(inputs[index + POINTS][1]) * WIDTH) + static_cast<size_t>(inputs[index + POINTS][0]); };
      for (size_t index = 0; index < POINTS; ++index) {
        const auto seen = pixel_of(previous_steady, inputs[index]);
        const auto here = pixel_of(now_steady, inputs[index]);
        const double camera_change = seen[2] - here[2];
        const double quarter_pixel = 0.5 * here[2] / (HEIGHT * std::hypot(now_steady.registers[1][0], now_steady.registers[1][1], now_steady.registers[1][2]));
        const std::array<double, 6> along = {0., 0.3, -0.3, quarter_pixel / 3., 0., -2. * here[2]};
        owner[texel_of(index)] = index;
        texels[texel_of(index)] = {static_cast<float>(seen[0] - here[0] + ((index % 6 == 4) ? 1. : 0.)), static_cast<float>(seen[1] - here[1]), static_cast<float>(camera_change + along[index % 6]), 0.f};
      }
      const ComPtr<ID3D12Resource> motion = gpu->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      gpu->Fill(motion.Get(), 0, texels.data(), sizeof(Row4));
      struct Case {
        const char* name;
        bool told = true;  // PT_GAME_DEPTH
        std::vector<TextChange> changes = {};
        bool fails = true;
      };
      for (const Case& at : {Case{.name = "", .fails = false}, Case{.name = "from two channels", .told = false, .fails = false},
                             Case{.name = "its depth left out", .changes = {{"rt_pt_common.hlsli", "((g_Const.flags & PT_GAME_DEPTH) != 0u) ? (view_depth + shared_motion.z) : ", ""}}},
                             Case{.name = "its way along the view not seen", .changes = {{"rt_surface_moved.hlsli", " || (SURFACE_GAME_DEPTH && along)", ""}}},
                             Case{.name = "the camera's way taken for its own", .changes = {{"rt_surface_moved.hlsli", "abs(shared_motion.z - camera_change)", "abs(shared_motion.z)"}}, .fails = !still}}) {
        const PtConstants constants = MakePtConstants({.width = WIDTH, .height = HEIGHT, .index = 1, .game_motion = true, .game_depth = at.told});
        const auto own = run({"UNIT_OWN_MOTION", "UNIFIED_PT", "PATH_REGIR"}, inputs, POINTS, {{"Paths", bytes_of(paths)}, {"Settings", bytes_of(settings)}, {"g_Const", bytes_of(constants)}}, motion.Get(), at.changes);
        size_t depth_off = 0;
        size_t moved_off = 0;
        for (size_t index = 0; index < own.size(); ++index) {
          if (owner[texel_of(index)] != index) continue;
          const Row4& texel = texels[texel_of(index)];
          const size_t its_way = index % 6;
          const double camera_change = pixel_of(previous_steady, inputs[index])[2] - pixel_of(now_steady, inputs[index])[2];
          const bool behind = at.told && its_way == 5;
          const std::array<double, 3> expected = {behind ? 0. : texel[0], behind ? 0. : texel[1], behind ? 0. : (at.told ? texel[2] : camera_change)};
          bool off = false;
          for (size_t axis = 0; axis < 3; ++axis) off = off || std::abs(std::bit_cast<float>(own[index][axis]) - expected[axis]) > 1e-3;
          depth_off += off ? 1 : 0;
          const bool moved = its_way == 4 || (at.told && (its_way == 1 || its_way == 2 || its_way == 5));
          moved_off += ((std::bit_cast<float>(own[index][3]) != 0.f) != moved) ? 1 : 0;
        }
        const std::string text = std::format("a {} camera: a thing's own motion {} is off at {} of {} points, whether it moved at {}", (still ? "still" : "moving"), at.name, depth_off, own.size(), moved_off);
        if (at.fails) {
          Check(own.size() == POINTS && (depth_off + moved_off) * 8 >= POINTS, "G-10e control: " + text);
        } else {
          Check(own.size() == POINTS && depth_off == 0 && moved_off == 0, "G-10e: " + text);
        }
      }
    }
  }
}

// The initial and the final pass over the picture: what they store is what they show, and the G-buffer they keep.
void CheckPicture(Gpu* gpu, const std::string& repository, const std::string& include) {
  Picture picture(gpu, repository, include);
  const PictureCamera first = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
  const PictureCamera second = PictureCameraAt({-1.4, 3.2, -8.5}, 0.19, -0.13);
  PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 1, .reconstructed = true, .eye = first.eye, .previous_eye = first.eye, .second_previous_eye = first.eye, .arm = PtArm::INITIAL_ONLY};
  const PtConstants constants = MakePtConstants(frame);
  const auto run = [&](const std::string& file, const std::vector<std::string>& defines) { return picture.Run(file, defines, constants, first, first); };
  if (!picture.Create() || !run("", {"PICTURE_GBUFFER"})) return Check(false, "P-1: the picture's scene");
  const std::vector<Row4> positions = picture.Positions();
  const std::vector<std::array<uint8_t, 4>> albedo = picture.Albedo();
  size_t surfaces = 0;
  size_t zero_colour = 0;
  size_t floored = 0;
  for (size_t pixel = 0; pixel < positions.size(); ++pixel) {
    if (positions[pixel][3] <= 0.f) continue;
    const uint8_t most = std::max({albedo[pixel][0], albedo[pixel][1], albedo[pixel][2]});
    ++surfaces;
    zero_colour += (most == 0) ? 1 : 0;
    floored += (most > 0 && most <= 10) ? 1 : 0;
  }
  const size_t sky = positions.size() - surfaces;
  const auto share = [](size_t part, size_t whole) { return 100. * static_cast<double>(part) / static_cast<double>(std::max<size_t>(whole, 1)); };

  if (!run("rt_pt_initial.hlsl", {}) || !run("", {"PICTURE_PLANT"})) return Check(false, "P-1: the initial pass");
  for (const std::string mutant : {"", "MUTANT_KEEP_INVALID", "MUTANT_NO_DEMODULATE"}) {
    if (!run("", {"PICTURE_PLANT"}) || !run("rt_pt_final.hlsl", (mutant.empty() ? std::vector<std::string>{} : std::vector{mutant})) || !run("", {"PICTURE_STORED"})) {
      return Check(false, "P-1: the final pass");
    }
    const std::vector<Row4> stored = picture.Rows(PICTURE_PIXELS);
    const std::vector<Row4> shown = picture.Bounce();
    size_t off = 0;
    size_t lit = 0;
    size_t lit_off = 0;
    size_t live_sky = 0;
    for (size_t pixel = 0; pixel < positions.size(); ++pixel) {
      const bool surface = positions[pixel][3] > 0.f;
      const std::array<uint8_t, 4>& colour = albedo[pixel];
      const bool black = colour[0] == 0 && colour[1] == 0 && colour[2] == 0;
      live_sky += (!surface && stored[pixel][3] != 0.f) ? 1 : 0;
      bool same = shown[pixel][3] == ((surface && !black) ? positions[pixel][3] : 0.f);
      for (size_t channel = 0; channel < 3; ++channel) {
        const float expected = (surface && !black) ? stored[pixel][channel] / std::max(static_cast<float>(colour[channel]) / 255.f, 0.04f) : 0.f;
        same = same && std::abs(shown[pixel][channel] - expected) <= (1e-6f * expected) + 1e-7f;
      }
      const bool light = surface && !black && stored[pixel][0] + stored[pixel][1] + stored[pixel][2] > 0.f;
      off += same ? 0 : 1;
      lit += light ? 1 : 0;
      lit_off += (light && !same) ? 1 : 0;
    }
    if (mutant.empty()) {
      Check(off == 0 && lit * 10 >= surfaces && sky >= 500 && zero_colour >= 500 && floored >= 500,
            std::format("P-1: {} pixels show other light than they store ({} surface pixels, {:.1f} % lit, {} without a base colour, {} under its floor)", off, surfaces,
                        share(lit, surfaces), zero_colour, floored));
      Check(live_sky == 0, std::format("P-2: {} of {} sky pixels keep a live reservoir", live_sky, sky));
    } else if (mutant == "MUTANT_KEEP_INVALID") {
      Check(live_sky == sky, std::format("P-2 control: {} of {} keep it", live_sky, sky));
    } else {
      Check(lit_off * 10 >= lit * 9, std::format("P-1 control: {:.1f} % of the lit pixels off with the base colour left in", share(lit_off, lit)));
    }
  }

  for (const bool mutant : {false, true}) {
    if (mutant && !run("rt_pt_initial.hlsl", {"MUTANT_NO_OWN_SKY"})) return Check(false, "P-3: the initial pass");
    const std::vector<Row4> own_sky = picture.OwnSky();
    size_t off = 0;
    size_t kept = 0;
    size_t black_lit = 0;
    for (size_t pixel = 0; pixel < positions.size(); ++pixel) {
      const bool surface = positions[pixel][3] > 0.f;
      off += (own_sky[pixel][3] != (surface ? 1.f : 0.f)) ? 1 : 0;
      kept += (own_sky[pixel][3] != 0.f) ? 1 : 0;
      black_lit += (surface && albedo[pixel][0] == 0 && albedo[pixel][1] == 0 && albedo[pixel][2] == 0 && own_sky[pixel][2] > 0.f) ? 1 : 0;
    }
    if (mutant) {
      Check(kept == 0, std::format("P-3 control: {} pixels keep a sky", kept));
    } else {
      Check(off == 0 && black_lit * 10 >= zero_colour, std::format("P-3: {} pixels off own_sky's mark; {:.1f} % of those without a base colour have some sky", off, share(black_lit, zero_colour)));
    }
  }

  // P-3b: with PT_SKY_UNREAD the same paths, reflections and shine's distance, and own_sky as it was: 0, by P-3's control's build.
  // The control: without the bit every surface writes it.
  for (const bool shines : {false, true}) {
    struct Outputs {
      std::vector<Stored> paths;
      std::vector<Row4> reflection;
      std::vector<float> distance;
      ptrdiff_t marked = 0;
    };
    std::array<Outputs, 2> outputs;
    if (!run("rt_pt_initial.hlsl", {"MUTANT_NO_OWN_SKY"})) return Check(false, "P-3b: own_sky at 0");
    for (const bool unread : {true, false}) {
      PtFrame asked = frame;
      asked.lobes = shines;
      asked.sky_unread = unread;
      if (!picture.Run("rt_pt_initial.hlsl", {}, MakePtConstants(asked), first, first)) return Check(false, "P-3b: the initial pass");
      outputs[unread ? 0 : 1] = {.paths = picture.Reservoirs(constants.restirPT.bufferIndices.initialPathTracerOutputBufferIndex),
                                 .reflection = picture.Reflection(),
                                 .distance = picture.HitDistance(),
                                 .marked = std::ranges::count_if(picture.OwnSky(), [](const Row4& row) { return row[3] != 0.f; })};
    }
    const auto same = [&](auto member) {
      const auto& [unread, read] = outputs;
      return std::memcmp((unread.*member).data(), (read.*member).data(), (read.*member).size() * sizeof((read.*member)[0])) == 0;
    };
    const bool holds = same(&Outputs::paths) && same(&Outputs::reflection) && same(&Outputs::distance);
    Check(holds && outputs[0].marked == 0, std::format("P-3b: PT_SKY_UNREAD{}: the paths, reflections and distances {}, {} pixels of own_sky written", (shines ? " with the shine" : ""),
                                                       (holds ? "the same bits" : "DIFFER"), outputs[0].marked));
    Check(outputs[1].marked == static_cast<ptrdiff_t>(surfaces), std::format("P-3b control: without it {} of {} surfaces write own_sky", outputs[1].marked, surfaces));
    // And a pass that would write 0 leaves it: the bit stops the write itself.
    PtFrame kept = frame;
    kept.lobes = shines;
    kept.sky_unread = true;
    if (!picture.Run("rt_pt_initial.hlsl", {"MUTANT_NO_OWN_SKY"}, MakePtConstants(kept), first, first)) return Check(false, "P-3b: the pass that writes 0");
    const auto held = std::ranges::count_if(picture.OwnSky(), [](const Row4& row) { return row[3] != 0.f; });
    Check(held == static_cast<ptrdiff_t>(surfaces), std::format("P-3b: with the bit {} of {} surfaces keep own_sky over a pass that writes 0", held, surfaces));
  }

  // Item 22b: the module's paths take the lamps whatever Torch Light in Path-Traced GI says (its default: off).
  picture.game_sun_given = true;
  const auto stored_light = [&](const std::vector<std::string>& defines, bool torch_light_in_paths) {
    picture.torch_light_in_paths = torch_light_in_paths;
    const bool ran = run("rt_pt_initial.hlsl", defines) && run("", {"PICTURE_STORED"});
    return ran ? picture.Rows(PICTURE_PIXELS) : std::vector<Row4>{};
  };
  const auto light_of = [](const std::vector<Row4>& rows) {
    double sum = 0.;
    for (const Row4& row : rows) sum += double{row[0]} + row[1] + row[2];
    return sum;
  };
  const std::vector<Row4> with_row = stored_light({}, true);
  for (const bool mutant : {false, true}) {
    const std::vector<Row4> without_row = stored_light((mutant ? std::vector<std::string>{"MUTANT_LAMPS_BY_ROW"} : std::vector<std::string>{}), false);
    if (with_row.empty() || without_row.empty()) return Check(false, "22b: the initial pass");
    size_t off = 0;
    for (size_t pixel = 0; pixel < with_row.size(); ++pixel) off += (std::memcmp(&with_row[pixel], &without_row[pixel], 12) != 0) ? 1 : 0;
    const std::string text = std::format("{} pixels store other light with the torch row off than on (light {:.4f} of it)", off, light_of(without_row) / light_of(with_row));
    if (mutant) {
      Check(off * 20 >= surfaces, "22b control: the lamps by the row: " + text);
    } else {
      Check(off == 0, "22b: " + text);
    }
  }
  picture.game_sun_given = false;
  picture.torch_light_in_paths = false;

  // G-10: a reconnection's shadow ray ends 2 mm before its vertex, so it meets the plate 5 cm before the far wall.
  constexpr size_t PLATE_RAYS = size_t{PICTURE_WIDTH / 2} * PICTURE_HEIGHT;  // at the odd columns
  constexpr size_t BARE_RAYS = PICTURE_PIXELS - PLATE_RAYS;
  for (const bool mutant : {false, true}) {
    if (!run("", (mutant ? std::vector<std::string>{"PICTURE_PLATE", "MUTANT_FAR_END_RELATIVE"} : std::vector<std::string>{"PICTURE_PLATE"}))) return Check(false, "G-10: the far wall");
    size_t past_plate = 0;
    size_t bare = 0;
    for (const Row4& ray : picture.Rows(PICTURE_PIXELS)) (ray[1] != 0.f ? past_plate : bare) += static_cast<size_t>(ray[0]);
    if (mutant) {
      Check(past_plate == PLATE_RAYS, std::format("G-10 control: ending at 0.9985 of the way, {} of {} rays miss the plate", past_plate, PLATE_RAYS));
    } else {
      Check(past_plate == 0 && bare == BARE_RAYS, std::format("G-10: {} of {} rays pass the plate 5 cm before a wall at 200 m, {} reach the bare wall", past_plate, PLATE_RAYS, bare));
    }
  }

  // G-10e: this frame's surfaces, then the same ones read as the last frame's by the next frame, another camera's.
  if (!run("", {"PICTURE_SURFACE"})) return Check(false, "G-10e: the surfaces");
  const std::vector<Row4> now = picture.Rows(size_t{PICTURE_PIXELS} * 6);
  // MUTANT_GUIDE_COLOUR: this frame's base colour as the guide has it, not in the eight bits the next frame reads back.
  if (!run("", {"PICTURE_SURFACE", "MUTANT_GUIDE_COLOUR"})) return Check(false, "G-10e: the surfaces");
  const std::vector<Row4> unrounded = picture.Rows(size_t{PICTURE_PIXELS} * 6);
  frame.index = 2;
  frame.history = true;
  frame.eye = second.eye;
  const PtConstants next = MakePtConstants(frame);
  if (!picture.KeepPositions() || !picture.Run("", {"PICTURE_GBUFFER"}, next, second, first)) return Check(false, "G-10e: the next frame's G-buffer");
  for (const std::string mutant : {"", "MUTANT_PREV_DEPTH_W", "MUTANT_PREV_EYE_NOW", "MUTANT_PREV_MATERIAL_NOW", "MUTANT_PREV_START_0", "MUTANT_GUIDE_COLOUR"}) {
    std::vector<std::string> defines = {"PICTURE_SURFACE"};
    if (!mutant.empty()) defines.push_back(mutant);
    if (!picture.Run("", defines, next, second, first)) return Check(false, "G-10e: the last frame's surfaces");
    const std::vector<Row4> before = picture.Rows(size_t{PICTURE_PIXELS} * 6);
    size_t off = 0;
    size_t dropped = 0;
    std::array<float, 7> worst = {};  // position, view depth (relative), starts, normal, view direction, base colour, roughness
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const Row4* a = &(mutant == "MUTANT_GUIDE_COLOUR" ? unrounded : now)[pixel * 6];
      const Row4* b = &before[pixel * 6];
      const auto distance = [&](size_t row) { return std::max({std::abs(a[row][0] - b[row][0]), std::abs(a[row][1] - b[row][1]), std::abs(a[row][2] - b[row][2])}); };
      const std::array<float, 7> error = {distance(0), std::abs(a[0][3] - b[0][3]) / std::max(a[0][3], 1e-6f), std::max(distance(1), distance(2)), distance(3), distance(4), distance(5), std::abs(a[1][3] - b[1][3])};
      constexpr std::array<float, 7> BARS = {0.f, 1e-6f, 2e-5f, 1e-4f, 1e-5f, 1e-6f, 1e-6f};
      bool same = true;
      for (size_t field = 0; field < BARS.size(); ++field) {
        same = same && error[field] <= BARS[field];
        worst[field] = std::max(worst[field], error[field]);
      }
      off += same ? 0 : 1;
      // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/Utils/Math.hlsli:20-23, PT/TemporalResampling.hlsli:102-104 at NVIDIA's 0.1.
      dropped += (std::abs(a[0][3] - b[0][3]) > 0.1f * std::max(a[0][3], b[0][3])) ? 1 : 0;
    }
    if (mutant.empty()) {
      Check(off == 0, std::format("G-10e: {} pixels' surfaces differ read back a frame later (at most: depth {:.1e}, starts {:.1e} m, normal {:.1e}, view {:.1e}, colour {:.1e}, roughness {:.1e})",
                                  off, worst[1], worst[2], worst[3], worst[4], worst[5], worst[6]));
    } else {
      const size_t seen = (mutant == "MUTANT_PREV_DEPTH_W") ? dropped : off;
      Check(seen * 10 >= surfaces, std::format("G-10e control: {} seen at {:.1f} % of the surface pixels", mutant, share(seen, surfaces)));
    }
  }
}

// The words R-1947 gives a path (sections 3, 3.1, 4) from the kernel's two bounds and its answer for a Jacobian of 0.
std::string IdentityWord(float target_error, float jacobian, const std::array<float, 3>& read) {
  const auto [target_bound, jacobian_bound, reason] = read;
  if (reason == 1000.f || reason == 3000.f) return "INVALID";
  if (jacobian == 0.f && reason > 1.f) return "FAIL";
  if (target_bound > 0.5f) return "wide";
  if (target_error > target_bound) return "FAIL";
  if (jacobian == 0.f) return "flip";
  return (std::abs(jacobian - 1.f) <= jacobian_bound) ? "PASS" : "FAIL";
}

void CheckIdentity(Gpu* gpu, const std::string& repository, const std::string& include) {
  const std::string file = repository + "\\test\\tw_rt_pt\\units.hlsl";
  const auto run = [&](const std::string& unit, const std::vector<Row4>& inputs, uint32_t count) {
    std::vector<std::array<float, 4>> results(count);
    Kernel kernel;
    if (!gpu->Compile(file, include, {unit}, &kernel)) return std::vector<std::array<float, 4>>{};
    const ComPtr<ID3D12Resource> input = gpu->Upload(inputs.data(), inputs.size() * sizeof(Row4));
    const ComPtr<ID3D12Resource> output = gpu->Writable(uint64_t{count} * 16);
    if (!gpu->Run(kernel,
                  {{"unit_inputs", {.resource = input.Get(), .elements = static_cast<UINT>(inputs.size()), .stride = 16}},
                   {"unit_outputs", {.resource = output.Get(), .elements = count, .stride = 16}}},
                  {}, {(count + 63) / 64, 1, 1})) {
      return std::vector<std::array<float, 4>>{};
    }
    const std::vector<uint8_t> bytes = gpu->ReadBuffer(output.Get(), uint64_t{count} * 16);
    std::memcpy(results.data(), bytes.data(), bytes.size());
    return results;
  };

  // src: designs\fable_r1947_1217.md section 10. S5 (a kind that disagrees with the segment's length) has no case: the lab
  // takes the kind from that length.
  struct IdentityCase {
    const char* name;
    const char* word;
    float kind;  // units.hlsl UNIT_IDENTITY's
    float jacobian;
    float target_error;
    Row4 tests;  // V1, V2, V4 over their threshold; which are live (1, 2, 4)
    float hard = 0.f;
    float cosine_receiver = 1.f;
    float cosine_vertex = 1.f;
  };
  const float tie = 1.f + std::exp2(-21.f);
  const std::vector<IdentityCase> cases = {
      {"Z1", "flip", 3.f, 0.f, 0.f, {0.9998f, 1.f, 1.f, 1.f}},
      {"Z1, its target off", "FAIL", 3.f, 0.f, 1.1e-4f, {0.9998f, 1.f, 1.f, 1.f}},
      {"Z2", "FAIL", 3.f, 0.f, 0.f, {1.0002f, 1.f, 0.5f, 5.f}},
      {"Z3", "INVALID", 3.f, 0.f, 0.f, {1.0002f, 1.f, 1.f, 1.f}},
      {"Z4", "INVALID", 3.f, 1.00002f, 0.f, {0.9f, 1.f, 1.f, 1.f}},
      {"Z5", "FAIL", 3.f, 0.f, 0.f, {0.9998f, 1.f, 0.5f, 5.f}},
      {"Z6, outside", "FAIL", 3.f, 0.f, 0.f, {0.99959f, 1.f, 1.f, 1.f}},
      {"Z6, inside", "flip", 3.f, 0.f, 0.f, {0.99961f, 1.f, 1.f, 1.f}},
      {"Z7, over", "flip", 3.f, 0.f, 0.f, {1.f, 1.0002f, 1.f, 2.f}},
      {"Z7, under", "INVALID", 3.f, 0.f, 0.f, {1.f, 0.9998f, 1.f, 2.f}},
      {"Z8", "FAIL", 3.f, 0.f, 0.f, {0.9998f, 1.f, 1.f, 1.f}, 1.f},
      {"Z9, 2^-21", "flip", 3.f, 0.f, 0.f, {tie, 1.f, 1.f, 1.f}},
      {"Z9, 2^-18", "INVALID", 3.f, 0.f, 0.f, {1.f + std::exp2(-18.f), 1.f, 1.f, 1.f}},
      {"Z9, 2^-19", "flip", 3.f, 0.f, 0.f, {1.f + std::exp2(-19.f), 1.f, 1.f, 1.f}},
      {"Z9, grazing inside", "flip", 4.f, 0.f, 0.f, {1.f + 5e-5f, 1.f, 1.f, 1.f}, 0.f, 1.f, 0.01f},
      {"Z9, grazing outside", "INVALID", 4.f, 0.f, 0.f, {1.f + 2e-4f, 1.f, 1.f, 1.f}, 0.f, 1.f, 0.01f},
      {"Z10", "INVALID", 0.f, 0.f, 0.f, {1.f, 1.f, 1.f, 0.f}},  // no test at all: no pass either way (R-1947's word is FAIL)
      {"Z11", "INVALID", 3.f, 1.00002f, 0.f, {1.f - std::exp2(-21.f), 1.f, 0.5f, 5.f}},
      {"S1", "PASS", 2.f, 1.f + 5e-7f, 5e-5f, {}, 0.f, 0.002f},
      {"S1, plain", "FAIL", 0.f, 1.f + 5e-7f, 5e-5f, {}, 0.f, 0.002f},
      {"S2", "FAIL", 2.f, 1.f + 5e-7f, 5.0e-4f, {}, 0.f, 0.002f},
      {"S3", "FAIL", 2.f, 1.f + 1.2e-5f, 0.f, {}, 0.f, 0.5f},
      {"S4, over", "FAIL", 2.f, 1.f, 1.3e-5f, {}, 0.f, 0.5f},
      {"S4, under", "PASS", 2.f, 1.f, 1.1e-5f, {}, 0.f, 0.5f},
      {"S6", "wide", 2.f, 1.f, 0.f, {}, 0.f, 1e-6f},
      {"B1", "PASS", 1.f, 1.f + 2.6e-5f, 1.85e-5f, {}, 0.f, 0.8f, 0.8f},
      {"B1, its Jacobian over", "FAIL", 1.f, 1.f + 2.65e-5f, 1.85e-5f, {}, 0.f, 0.8f, 0.8f},
      {"B1, its target over", "FAIL", 1.f, 1.f, 1.87e-5f, {}, 0.f, 0.8f, 0.8f},
  };
  std::vector<Row4> inputs;
  for (const IdentityCase& at : cases) {
    inputs.push_back({at.kind, at.jacobian, at.hard, 0.f});
    inputs.push_back(at.tests);
    inputs.push_back({5.f, at.cosine_receiver, at.cosine_vertex, 10.f});  // B1: 5 m, 10 m from the origin
  }
  const auto read = run("UNIT_IDENTITY", inputs, static_cast<uint32_t>(cases.size()));
  size_t wrong = read.empty() ? 1 : 0;
  for (size_t index = 0; index < read.size(); ++index) {
    const std::string word = IdentityWord(cases[index].target_error, cases[index].jacobian, {read[index][0], read[index][1], read[index][2]});
    if (word == cases[index].word) continue;
    ++wrong;
    std::printf("  %s: %s, not %s (bounds %.6e, %.6e, zero %.6g)\n", cases[index].name, word.c_str(), cases[index].word, read[index][0], read[index][1], read[index][2]);
  }
  Check(wrong == 0, std::format("G-3b judge: {} of R-1947's {} cases read otherwise", wrong, cases.size()));
  if (!read.empty()) {
    const auto& b1 = read[cases.size() - 3];
    Check(std::abs(b1[0] - 1.85831e-5f) <= 1e-10f && std::abs(b1[1] - 2.62125e-5f) <= 1e-10f,
          std::format("G-3b judge: B1's bounds {:.5e} and {:.5e}", b1[0], b1[1]));
  }

  // The error scale: never below the formula's own value, at most 2^-7 above it (bfloat16, rounded up).
  constexpr uint32_t SCALES = 65536;
  std::mt19937 random(1947);
  std::uniform_real_distribution<float> unit(-1.f, 1.f);
  std::vector<Row4> rows(size_t{SCALES} * 7);
  std::vector<double> expected(SCALES);
  size_t by_triangle = 0;
  for (uint32_t index = 0; index < SCALES; ++index) {
    const float reach = std::exp2(unit(random) * 10.f);
    const float size = std::exp2(unit(random) * 10.f);
    Row4* row = &rows[size_t{index} * 7];
    for (size_t part = 0; part < 7; ++part) {
      for (size_t axis = 0; axis < 3; ++axis) row[part][axis] = unit(random) * ((part == 0) ? reach : (part < 4) ? size
                                                                                                                 : 1.5f);
    }
    double scale = 0.;
    for (size_t axis = 0; axis < 3; ++axis) scale = std::max(scale, std::abs(double{row[0][axis]}));
    const double point = scale;
    for (size_t axis = 0; axis < 3; ++axis) {
      double extent = 0.;
      for (size_t column = 0; column < 3; ++column) {
        extent += std::abs(double{row[4 + axis][column]}) * std::max({std::abs(double{row[1][column]}), std::abs(double{row[2][column]}), std::abs(double{row[3][column]})});
      }
      scale = std::max(scale, extent);
    }
    by_triangle += (scale > point) ? 1 : 0;
    expected[index] = scale;
  }
  const auto scales = run("UNIT_ERROR_SCALE", rows, SCALES);
  size_t off = scales.empty() ? 1 : 0;
  for (size_t index = 0; index < scales.size(); ++index) {
    const double share = scales[index][0] / expected[index];
    off += (share >= 1. - 5e-7 && share <= (1. + 0x1p-7) * (1. + 5e-7)) ? 0 : 1;
  }
  Check(off == 0 && by_triangle * 4 >= SCALES, std::format("G-3b judge: {} of {} error scales off the formula ({} set by the triangle)", off, SCALES, by_triangle));
}

void CheckTemporal(Gpu* gpu, const std::string& repository, const std::string& include) {
  Picture picture(gpu, repository, include);
  TemporalTest(&picture).Run();
}

void CheckSpatial(Gpu* gpu, const std::string& repository, const std::string& include, const std::string& part) {
  Picture picture(gpu, repository, include);
  SpatialTest test(&picture);
  if (part == "spatial") {
    test.Run();
  } else if (part == "light") {
    test.RunLight();
  } else if (part == "uncovered") {
    test.RunUncovered();
  } else {
    test.RunStill();
  }
}

// A surface joined to the very point its own ray met is open, on triangles however large: a reconnection's furnace, light 1
// from every direction, the share that arrives.
void CheckFarCorners(Gpu* gpu, const std::string& repository, const std::string& include) {
  const PictureCamera camera = PictureCameraAt({0., 1.5, 0.}, 0., 0.);
  const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .index = 1, .arm = PtArm::INITIAL_ONLY});
  for (const bool tilted : {false, true}) {
    Picture picture(gpu, repository, include);
    if (!picture.CreateFarCorners(tilted)) return Check(false, "Far corners: the scene");
    // The bridge's own end (2 mm: RAB_VisibilityTest.hlsli:19-30), FullSample's final visibility's (:82-84), RTXPT's 1e-4 m.
    for (const std::string clearance : {"", "0.02f", "0.0001f"}) {
      std::vector<std::string> defines = {"PICTURE_FURNACE"};
      if (tilted) defines.push_back("PICTURE_TILTED");
      if (!clearance.empty()) defines.push_back("PT_VERTEX_CLEARANCE=" + clearance);
      if (!picture.Run("", defines, constants, camera, camera)) return Check(false, "Far corners: the furnace");
      std::array<double, 4> sum = {};
      for (const Row4& row : picture.Rows(PICTURE_PIXELS)) {
        for (size_t part = 0; part < sum.size(); ++part) sum[part] += row[part];
      }
      const double kept = sum[1] / std::max(sum[0], 1.);
      const std::string text = std::format("{} planes, {} m short: {:.6f} of the light arrives ({:.0f} rays, {:.0f} lost, {:.0f} of them under 6 degrees)", (tilted ? "tilted" : "level"),
                                           (clearance.empty() ? "0.002" : clearance), kept, sum[0], sum[0] - sum[1], sum[2]);
      if (clearance.empty()) {
        if (tilted && kept < 0.9995) {
          // NVIDIA's own 2 mm misses this test's own bar here (0.9995, written before the first run): 32-bit places on corners 3 km
          // away are up to 0.2 mm off, too much for a ray under 6 degrees. Both stay (ruled 12-22). Printed, not counted.
          std::printf("FAIL (open, not counted) Far corners: %s: NVIDIA's own 2 mm, ruled 12-22\n", text.c_str());
        } else {
          Check(kept >= 0.9995 && sum[0] > 1e6, "Far corners: " + text);
        }
        // The start: NVIDIA's own offset leaves its surface; one from the point's coordinates alone (the triangle's corners
        // left out) does not.
        Check(sum[3] == 0., std::format("Far corners: {:.0f} of the rays from {} planes meet their own surface", sum[3], (tilted ? "tilted" : "level")));
        if (tilted) {
          defines.push_back("PICTURE_POINT_SCALE");
          if (!picture.Run("", defines, constants, camera, camera)) return Check(false, "Far corners: the near start");
          double met = 0.;
          for (const Row4& row : picture.Rows(PICTURE_PIXELS)) met += row[3];
          Check(met >= 1000., std::format("Far corners control: {:.0f} rays that start by the point's scale alone meet their own surface", met));
        }
      } else if (clearance == "0.0001f") {
        Check(kept < 0.99, "Far corners control: " + text);
      } else {
        std::printf("     Far corners: %s\n", text.c_str());
      }
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include folder> [settings | module | temporal | spatial | light | uncovered | still | holes | nearing | sky | overhang | nrd | shine | faces | plants | sheets [another tree] | sheets_hybrid [another tree] | dark | hits | slots | lights | level [another tree] | leaf | water | water_waves [another tree] | water_way | water_bent | haze | two_slots | forms | cells | sky_pick | sky_kept | sky_same [another tree] | sky_slots [another tree] | sky_slots_kept | sky_slots_same | odd | shine_large [set of seeds: 0, 1, ...]]\n");
    return 2;
  }
#if defined(CONTROL_PT_PARAMS_NONRR)
  const std::vector<std::string> known = {"settings"};
#elif defined(PICTURE_ODD)
  const std::vector<std::string> known = {"settings", "odd"};
#elif defined(PICTURE_LARGE)
  const std::vector<std::string> known = {"settings", "shine_large"};
#else
  const std::vector<std::string> known = {"settings", "module", "temporal", "spatial", "light", "uncovered", "still", "holes", "nearing", "sky", "overhang", "nrd", "shine", "plants", "sheets", "sheets_hybrid", "dark", "hits", "caustics", "mirror_sky", "slots", "lights", "level", "leaf", "water", "water_smoke", "water_waves", "water_way", "water_bent", "haze", "smoke", "two_slots", "forms", "cells", "sky_pick", "sky_tiles", "sky_kept", "sky_same", "sky_slots", "sky_slots_kept", "sky_slots_same", "faces"};
#endif
  const auto parts = (argc > 4) ? renodx_test::PartNames(argv[4], known) : known;
  const auto wanted = [&parts](const std::string& part) { return std::ranges::find(parts, part) != parts.end(); };
  if (wanted("settings")) CheckSettings();
#if !defined(CONTROL_PT_PARAMS_NONRR)
  if (wanted("settings")) CheckArms();
  if (wanted("settings")) CheckPresets();
  if (wanted("settings")) CheckSlotsHost(argv[1]);
  if (std::ranges::any_of(parts, [](const std::string& part) { return part != "settings"; })) {
    Gpu gpu;
    if (gpu.Create(argv[2])) {
#if defined(PICTURE_ODD)
      if (wanted("odd")) {
        CheckPicture(&gpu, argv[1], argv[3]);
        CheckTemporal(&gpu, argv[1], argv[3]);
        CheckSpatial(&gpu, argv[1], argv[3], "spatial");
      }
#elif defined(PICTURE_LARGE)
      if (wanted("shine_large")) ShineTest(&gpu, argv[1], argv[3], (argc > 5) ? static_cast<uint32_t>(std::stoul(argv[5])) : 0).Run();
#else
      if (wanted("module")) {
        CheckFunctions(&gpu, argv[1], argv[3]);
        CheckIdentity(&gpu, argv[1], argv[3]);
        CheckPicture(&gpu, argv[1], argv[3]);
        CheckFarCorners(&gpu, argv[1], argv[3]);
      }
      if (wanted("temporal")) CheckTemporal(&gpu, argv[1], argv[3]);
      for (const std::string spatial : {"spatial", "light", "uncovered", "still"}) {
        if (wanted(spatial)) CheckSpatial(&gpu, argv[1], argv[3], spatial);
      }
      if (wanted("sky")) SkyTest(&gpu, argv[1], argv[3]).Run();
      if (wanted("overhang")) SkyTest(&gpu, argv[1], argv[3]).UnderItsTriangle();
      if (wanted("nrd")) {
        for (const bool grass : {false, true}) CheckNrdDistance(&gpu, argv[1], argv[3], grass);
      }
      if (wanted("shine")) ShineTest(&gpu, argv[1], argv[3], 0).Run();
      if (wanted("plants")) PlantTest(&gpu, argv[1], argv[3]).Run();
      if (wanted("sheets")) SheetTest(&gpu, argv[1], argv[3], (argc > 5) ? argv[5] : "").Run();
      if (wanted("sheets_hybrid")) SheetHybridTest(&gpu, argv[1], argv[3], (argc > 5) ? argv[5] : "").Run();
      if (wanted("dark")) SkyTest(&gpu, argv[1], argv[3]).RunDark();
      if (wanted("hits")) HitsTest(&gpu, argv[1], argv[3]).Run();
      if (wanted("mirror_sky")) HitsTest(&gpu, argv[1], argv[3]).RunMirrorSky();
      if (wanted("caustics")) HitsTest(&gpu, argv[1], argv[3]).RunCaustics();
      if (wanted("slots")) {
        SlotsTest(&gpu, argv[1], argv[3]).Run();
        LightsTest(&gpu, argv[1], argv[3]).RunHits();
      }
      if (wanted("lights")) LightsTest(&gpu, argv[1], argv[3]).Run();
      if (wanted("level")) LightsTest(&gpu, argv[1], argv[3]).RunLevel((argc > 5) ? argv[5] : "");
      if (wanted("leaf")) LeafTest(&gpu, argv[1], argv[3]).Run();
      if (wanted("forms")) FormsTest(&gpu, argv[1], argv[3]).Run();
      if (wanted("cells")) CellsTest(&gpu, argv[1], argv[3]).Run();
      for (const std::string water : {"water", "water_smoke", "water_waves", "forms"}) {
        if (wanted(water)) WaterTest(&gpu, argv[1], argv[3]).Run(water, (argc > 5) ? argv[5] : "");
      }
      if (wanted("water_way")) WaterWayTest(&gpu, argv[1], argv[3]).Run();
      if (wanted("water_bent")) WaterWayTest(&gpu, argv[1], argv[3]).RunBent();
      if (wanted("two_slots")) {
        Picture picture(&gpu, argv[1], argv[3]);
        TwoSlotsTest(&picture).Run();
      }
      if (wanted("haze")) ShineTest(&gpu, argv[1], argv[3], 0).RunHaze();
      if (wanted("smoke")) ShineTest(&gpu, argv[1], argv[3], 0).RunSmoke();
      if (wanted("sky_pick")) SkyPickTest(&gpu, argv[1], argv[3]).RunMean();
      if (wanted("sky_tiles")) SkyPickTest(&gpu, argv[1], argv[3]).RunTiles();
      if (wanted("sky_kept")) SkyPickTest(&gpu, argv[1], argv[3]).RunKept();
      if (wanted("sky_same")) SkyPickTest(&gpu, argv[1], argv[3]).RunSame((argc > 5) ? argv[5] : "");
      if (wanted("sky_slots")) SkyPickTest(&gpu, argv[1], argv[3]).RunMaterials((argc > 5) ? argv[5] : "");
      if (wanted("sky_slots_kept")) SkyPickTest(&gpu, argv[1], argv[3]).RunMaterialsKept();
      if (wanted("sky_slots_same")) SkyPickTest(&gpu, argv[1], argv[3]).RunMaterialsSame();
      if (wanted("faces")) FaceTest(&gpu, argv[1], argv[3]).Run();
      for (const std::string scene : {"holes", "nearing"}) {
        if (wanted(scene)) {
          Picture picture(&gpu, argv[1], argv[3]);
          SceneTest test(&gpu, &picture);
          if (scene == "holes") {
            test.RunHoles();
          } else {
            test.RunNearing();
          }
        }
      }
#endif
      gpu.PrintMessages();
    } else {
      Check(false, "the graphics card and DXC");
    }
  }
#endif
  std::printf("%d FAIL\n", failures);
  return tw_test::AtTheEnd((failures == 0) ? 0 : 1);
}
