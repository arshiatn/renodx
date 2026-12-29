/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <dxgiformat.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

// NVIDIA's NRD (NVIDIA RTX SDKs License, github.com/NVIDIA-RTX/NRD: v4.18.1, 8f54396 with the four lines of 94d2fa2, its DXIL shaders in a static library;
// build.ps1 adds it when build\downloads\nrd holds it, built by its comment there; without it, the built-in denoisers and hard sun shadows).
#if __has_include(<NRD.h>)
#include <NRD.h>
#define RENODX_NRD 1
#endif

// What a caller of NRD hands it that no graphics interface has a part in: the helper's denoisers (dlaa_helper/nrd_d3d12.hpp) and the
// add-on's (nrd_d3d11.hpp).
namespace twattila {

// The camera registers (clip = dot(position, row)) of a rigid view: row 3's xyz, clip.w's, of unit length within 0.01, so
// clip.w is the view's z. Nrd12::Run takes the registers apart only for such a view; RT AO at Half Resolution (NVIDIA)'s
// history needs one too (rt_d3d12.hpp, R-1994 4.5). Run's test as it was: a NaN length is not refused.
inline bool RigidView(const float* view_projection) {
  const float forward_length_squared = (view_projection[12] * view_projection[12]) + (view_projection[13] * view_projection[13])
                                       + (view_projection[14] * view_projection[14]);
  return !(std::abs(forward_length_squared - 1.f) > 0.010001825f);
}

// NRD-Sample's hit distance parameter A [NV: main a4f1be9 NRDSample.cpp:255, :3745]; its B 0.1 and C 20 are the library's.
static constexpr float NRD_HIT_DISTANCE_METRES = 3.f;

// The frame time NRD-Sample counts its history by [NV: NRIFramework Timer.cpp Timer::UpdateFrameTime, main a47ff2ea, its
// "very smoothed" one; read by NRDSample.cpp:1771]: one a scene, every denoiser's.
class NrdFrameClock {
 public:
  // Once a request at `now_ms` (any steady clock); a game frame's later requests change nothing. [OURS: a time over
  // frames without a request (ray tracing off, a menu) is no frame's time; the sample draws every frame.]
  void Tick(uint32_t frame, double now_ms) {
    if (started_ && frame == last_frame_) return;
    if (started_ && frame == last_frame_ + 1) {
      const auto delta = static_cast<float>(now_ms - last_ms_);
      smoothed_ms_ += (delta - smoothed_ms_) / (1.f + ((1000.f / smoothed_ms_) * SMOOTHED_SECONDS));
    }
    started_ = true;
    last_frame_ = frame;
    last_ms_ = now_ms;
  }
  float SmoothedMs() const { return smoothed_ms_; }

 private:
  static constexpr float SMOOTHED_SECONDS = 0.2f;
  float smoothed_ms_ = 1.f;
  double last_ms_ = 0.0;
  uint32_t last_frame_ = 0;
  bool started_ = false;
};

// What NRD-Sample caps its settings' frame rate at [NV: main :1771-1772].
inline float NrdFps(float frame_ms) { return std::min(1000.f / frame_ms, 121.f); }

#if defined(RENODX_NRD)

// NRD-Sample's settings [NV: NRDSample.cpp, main a4f1be9, and for the occlusion, which main no longer has, sandbox 9262280;
// test/tw_nrd_settings holds each value]: its history in seconds of `fps`, never past the frames since the last reset
// (NrdFramesSinceReset).
static constexpr float NRD_LIGHT_SECONDS = 0.33f;     // main :29, :1775
static constexpr float NRD_OCCLUSION_SECONDS = 0.5f;  // sandbox :29; also the library's default (NRDSettings.h:214)
static constexpr uint32_t NRD_MAX_FRAMES = 60;        // main :38
// The blur's lobe where the denoised SH is resolved at the pixel's own normal, which brings the detail back [NV: main
// :3751-3752; NRD README.md:938].
static constexpr float NRD_RESOLVED_LOBE_FACTOR = 1.333f;
// The antilag's luminance sigma where one pixel of four, or fewer, is traced (Quarter rates, the Light Bounce's coarser grids) [NV:
// NRD README.md:936 "recommended to increase sigmaScale in antilag settings", without a number; the sample traces no quarter
// rate]. [OURS OP-074: the number: NVIDIA's default for full size until NRD 4.17.0 (today 2), of its range 1 to 5, and what the
// README's NRD-Sample 3.9.1 gave a quarter of the width: its default, then 1, over the grid's share of the output's width
// (5dfae89231 NRDSample.cpp:4111-4122; gone with NRD 4.3.0's new antilag).]
static constexpr float NRD_QUARTER_SIGMA_SCALE = 4.f;
// Grass, leaves and cloth in the guide, as the sample's hair [NV: main :3488-3489, Shared.hlsli:62, :100]: thinner than a pixel,
// so their depth test takes disocclusionThresholdAlternate. Her hair's thickness in metres: every such pixel past half a metre.
static constexpr float NRD_STRAND_MATERIAL = 2.f;
static constexpr float NRD_STRAND_METRES = 80e-6f;

// RTXDI's checkerboard field, Black's, of the frame NRD knows by `frame_index`: 1 in odd frames, 2 in even ones [NV: RTXDI-Library
// ReSTIRDI.cpp:257-271]; with NRD's BLACK both mean the same pixels (dlaa_helper/rt_checkerboard.hlsli).
constexpr uint32_t NrdCheckerboardField(uint32_t frame_index) { return ((frame_index & 1u) != 0) ? 1u : 2u; }

// REBLUR's for the Light Bounce and the reflections (main :547-556, :1771-1789). `units_per_metre`: the campaign's world unit
// is 25 m [NV: NRDSettings.h "if "unit" is not "meter", all default values must be converted"]; must equal the front's
// parameters (rt_scene.hlsli ReblurHitDistanceParameters). `quarter`: one pixel of four, or fewer, is traced. `seconds`: the
// history's length. `lobe_factor`: NRD_RESOLVED_LOBE_FACTOR for an SH signal that is resolved, else 1. `checkerboard`: BLACK with
// RTXDI's Black field from the same counter [NV: RTXDI FullSample SceneRenderer.cpp:1499-1511; NRD-Sample's own is off, main :549].
inline nrd::ReblurSettings NrdRadianceSettings(float fps, uint32_t frames_since_reset, float units_per_metre, bool quarter, float seconds, float lobe_factor,
                                               nrd::CheckerboardMode checkerboard = nrd::CheckerboardMode::OFF) {
  const uint32_t frames = std::min({std::max(nrd::GetMaxAccumulatedFrameNum(seconds, fps), 1u), frames_since_reset, NRD_MAX_FRAMES});
  return {
      .hitDistanceParameters = {.A = NRD_HIT_DISTANCE_METRES * units_per_metre},
      .antilagSettings = {.luminanceSigmaScale = quarter ? NRD_QUARTER_SIGMA_SCALE : nrd::ReblurAntilagSettings{}.luminanceSigmaScale},
      .maxAccumulatedFrameNum = frames,
      .maxFastAccumulatedFrameNum = frames / 5,
      .maxStabilizedFrameNum = frames,
      .fastHistoryClampingSigmaScale = 1.5f,
      .lobeAngleFraction = nrd::ReblurSettings{}.lobeAngleFraction * lobe_factor,
      // The guide's ids are 0, NRD_STRAND_MATERIAL and 3, soldiers (aa_rr_guides.cs MaterialId), and 1 where the pair's front finds no
      // base colour (dlaa_helper/rt_nrd_front.hlsl): diffuse light keeps every id apart,
      // reflections share 0 to 2 [NV: vk_denoise_nrd 67f28c7c6 nrd_sample.cpp:786-807; diffuse 0 also main :550]. The history's test
      // takes the smaller of the two (REBLUR_TemporalAccumulation.cs.hlsl:279), so a soldier's light never stays on the grass he
      // leaves, whose depth test is the wide one.
      .minMaterialForDiffuse = 0.f,
      .minMaterialForSpecular = NRD_STRAND_MATERIAL,
      .checkerboardMode = checkerboard,
  };
}

// REBLUR's for the occlusion signals (AO, specular occlusion): "cleaner by the definition" (sandbox :616-624, :2206).
inline nrd::ReblurSettings NrdOcclusionSettings(float fps, uint32_t frames_since_reset, float units_per_metre, bool quarter) {
  nrd::ReblurSettings settings = NrdRadianceSettings(fps, frames_since_reset, units_per_metre, quarter, NRD_OCCLUSION_SECONDS, 1.f);
  settings.historyFixFrameNum = 2;
  settings.fastHistoryClampingSigmaScale = 1.1f;
  settings.minBlurRadius = 5.f;
  settings.lobeAngleFraction = 0.5f;
  return settings;
}

// REBLUR's for light a resampler gave (the torches' RTXDI, ReSTIR PT's paths), the pair's (R-2412) and the hybrid's Light Bounce
// by ReSTIR PT (R-2801): RTXDI FullSample's own [NV: fdbd9b3 UserInterface.h:237 (its 0.334 s), UserInterface.cpp:462-464,
// :1730-1743], the rest the library's. Not held back after a reset: that is NRD-Sample's, NRD restarts by itself.
inline nrd::ReblurSettings NrdResampledSettings(float fps, float units_per_metre) {
  const uint32_t history = std::min(static_cast<uint32_t>((0.334f * fps) + 0.5f), 40u);
  return {
      .hitDistanceParameters = {.A = NRD_HIT_DISTANCE_METRES * units_per_metre},
      .maxAccumulatedFrameNum = history,
      .maxFastAccumulatedFrameNum = std::max(history / 6, 2u),
      .maxStabilizedFrameNum = history,
      .minMaterialForDiffuse = 0.f,  // the same guides: as above
      .minMaterialForSpecular = NRD_STRAND_MATERIAL,
      .hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3,
      .enableAntiFirefly = true,
  };
}

// SIGMA's (main :1783-1785, :3729-3731); its history is not held back after a reset. `toward_sun`: world space. `history` off: none
// [NV: NRD README.md:950; NRDSettings.h SigmaSettings, "0 - disables the stabilization pass"; Sigma.cpp:57, :70, :78].
inline nrd::SigmaSettings NrdShadowSettings(float fps, const std::array<float, 3>& toward_sun, bool history = true) {
  return {
      .lightDirection = {toward_sun[0], toward_sun[1], toward_sun[2]},
      .maxStabilizedFrameNum =
          (history ? std::min(nrd::GetMaxAccumulatedFrameNum(nrd::SIGMA_DEFAULT_ACCUMULATION_TIME, fps), nrd::SIGMA_MAX_HISTORY_FRAME_NUM) : 0u),
  };
}

// What a denoiser has run so far.
struct NrdRun {
  uint32_t frames = 0;       // Runs, 0: none yet
  uint32_t since_reset = 0;  // at the last one
  uint32_t last_frame = 0;
};

// The frames since a denoiser's history last began, 0 where Run for `frame` clears it [NV: main :946,
// :1760-1767, :3481]: its first, a `restart`, and one that does not follow the last. Once a frame [OFFICIAL:
// NRDSettings.h CommonSettings::frameIndex, "incremented by 1 on each frame, not on each SetCommonSettings call"]: NRD
// steps a denoiser's history at every GetComputeDispatches (InstanceImpl.cpp UpdatePingPong), so a second call in one
// frame (no host sends one today) clears it too [OURS: continuing would accumulate the frame twice].
inline uint32_t NrdFramesSinceReset(const NrdRun& run, uint32_t frame, bool restart) {
#if defined(CONTROL_NRD_SAME_FRAME_CONTINUES)
  // CONTROL (tests only, hn_proof.ps1): the rule before R-126, a second call in one frame continued.
  const bool follows = (frame == run.last_frame + 1 || frame == run.last_frame);
#else
  const bool follows = (frame == run.last_frame + 1);
#endif
  return (run.frames != 0 && !restart && follows) ? run.since_reset + 1 : 0u;
}

// One frame's camera as NRD takes it.
struct NrdView {
  std::array<float, 16> world_to_view = {};
  std::array<float, 16> view_to_clip = {};
  std::array<float, 4> eye = {};     // world_to_view's places are from it
  std::array<float, 2> jitter = {};  // pixels of the rect
};

// The camera of `common` from the registers (clip = dot(position, row)), of this frame and of `last` (null: the first frame, last frame's is
// its own). `eye`: the eye this frame's places are from; `last`'s own eye is in it, and its view is moved from there to `eye`. A caller whose
// rows of both frames are from this frame's eye (frame_history::HistoryCameras) makes `last` anew each frame from last frame's rows (this
// function with a null `last`, last frame's jitter and rect), eye 0 for both: last frame's kept view with eye 0 twice would hold no step of
// the camera. `drawn_jitter`: how far the picture is drawn beside its pixels where the rows do not hold it, shares of the rect, x right, y down
// (HistoryCameras::jitter is clip units, y up: {0.5 x, -0.5 y}). False: no rigid view, nothing written.
inline bool NrdCamera(const std::array<float, 16>& view_projection, const std::array<float, 4>& eye, const std::array<float, 2>& drawn_jitter,
                      uint32_t width, uint32_t height, const NrdView* last, NrdView* now, nrd::CommonSettings* common) {
  const auto row = [&](size_t index) { return std::array<float, 4>{view_projection[index * 4], view_projection[index * 4 + 1], view_projection[index * 4 + 2], view_projection[index * 4 + 3]}; };
  const auto dot3 = [](const std::array<float, 4>& a, const std::array<float, 4>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  // clip.w is the view's z (a rigid view, column vectors: the rows' xyz are the view's axes times the projection's
  // scales), what clip.x and y hold of it is the jitter's shear.
  if (!RigidView(view_projection.data())) return false;
  const std::array<float, 4> forward = row(3);
  NrdView view = {.eye = eye};
  const auto axis = [&](const std::array<float, 4>& line, float* scale, float* shear, float* to_view_translation, std::array<float, 3>* direction) {
    *shear = dot3(line, forward);
    const std::array<float, 4> along = {line[0] - *shear * forward[0], line[1] - *shear * forward[1], line[2] - *shear * forward[2], 0.f};
    *scale = std::sqrt(dot3(along, along));
    *direction = {along[0] / *scale, along[1] / *scale, along[2] / *scale};
    *to_view_translation = (line[3] - *shear * forward[3]) / *scale;
  };
  float x_scale = 0.f;
  float y_scale = 0.f;
  float x_shear = 0.f;
  float y_shear = 0.f;
  float x_translation = 0.f;
  float y_translation = 0.f;
  std::array<float, 3> right = {};
  std::array<float, 3> up = {};
  axis(row(0), &x_scale, &x_shear, &x_translation, &right);
  axis(row(1), &y_scale, &y_shear, &y_translation, &up);
  const std::array<float, 4> depth_row = row(2);
  const float depth_scale = dot3(depth_row, forward);
  view.world_to_view = {right[0],      up[0],         forward[0], 0.f,  //
                        right[1],      up[1],         forward[1], 0.f,  //
                        right[2],      up[2],         forward[2], 0.f,  //
                        x_translation, y_translation, forward[3], 1.f};
  view.view_to_clip = {x_scale, 0.f, 0.f, 0.f,  //
                       0.f, y_scale, 0.f, 0.f,  //
                       0.f, 0.f, depth_scale, 1.f,  //
                       0.f, 0.f, depth_row[3] - depth_scale * forward[3], 0.f};
  const NrdView& before = (last == nullptr) ? view : *last;
  // Last frame's view for places from this frame's eye: x = R (p - last eye) + t is R (p - eye) + t + R (eye - last eye), in doubles
  // [NV: main :3457-3458, both views moved by the current camera's place].
  std::array<float, 16> world_to_view_before = before.world_to_view;
  for (size_t row = 0; eye != before.eye && row < 3; ++row) {
    double along = world_to_view_before[12 + row];
    for (size_t axis = 0; axis < 3; ++axis) along += double{world_to_view_before[(axis * 4) + row]} * (double{eye[axis]} - double{before.eye[axis]});
    world_to_view_before[12 + row] = static_cast<float>(along);
  }
  std::memcpy(common->viewToClipMatrix, view.view_to_clip.data(), sizeof(common->viewToClipMatrix));
  std::memcpy(common->worldToViewMatrix, view.world_to_view.data(), sizeof(common->worldToViewMatrix));
  std::memcpy(common->viewToClipMatrixPrev, before.view_to_clip.data(), sizeof(common->viewToClipMatrixPrev));
  std::memcpy(common->worldToViewMatrixPrev, world_to_view_before.data(), sizeof(common->worldToViewMatrixPrev));
  // Where a pixel's sample lies from its middle [NV: NRDSettings.h:124 "sampleUv = pixelUv + cameraJitter"; main
  // :3462-3465]: against the picture's own shift, which the rows hold as a shear (clip units, two across the rect, y up) or
  // the caller names. In pixels of the rect ([-0.5, 0.5]; NRD's SetCommonSettings refuses more).
  view.jitter = {std::clamp(-((x_shear * 0.5f) + drawn_jitter[0]) * static_cast<float>(width), -0.5f, 0.5f),
                 std::clamp(((y_shear * 0.5f) - drawn_jitter[1]) * static_cast<float>(height), -0.5f, 0.5f)};
  common->cameraJitter[0] = view.jitter[0];
  common->cameraJitter[1] = view.jitter[1];
  common->cameraJitterPrev[0] = before.jitter[0];
  common->cameraJitterPrev[1] = before.jitter[1];
  *now = view;
  return true;
}

// nrd::Format's order: what a denoiser's pools are made of, on either interface.
static constexpr std::array<DXGI_FORMAT, static_cast<size_t>(nrd::Format::MAX_NUM)> NRD_FORMATS = {
    DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_SNORM, DXGI_FORMAT_R8_UINT, DXGI_FORMAT_R8_SINT,
    DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_SNORM, DXGI_FORMAT_R8G8_UINT, DXGI_FORMAT_R8G8_SINT,
    DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_SNORM, DXGI_FORMAT_R8G8B8A8_UINT, DXGI_FORMAT_R8G8B8A8_SINT, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
    DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_SNORM, DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R16_SINT, DXGI_FORMAT_R16_FLOAT,
    DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16_SNORM, DXGI_FORMAT_R16G16_UINT, DXGI_FORMAT_R16G16_SINT, DXGI_FORMAT_R16G16_FLOAT,
    DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_SNORM, DXGI_FORMAT_R16G16B16A16_UINT, DXGI_FORMAT_R16G16B16A16_SINT, DXGI_FORMAT_R16G16B16A16_FLOAT,
    DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_SINT, DXGI_FORMAT_R32_FLOAT,
    DXGI_FORMAT_R32G32_UINT, DXGI_FORMAT_R32G32_SINT, DXGI_FORMAT_R32G32_FLOAT,
    DXGI_FORMAT_R32G32B32_UINT, DXGI_FORMAT_R32G32B32_SINT, DXGI_FORMAT_R32G32B32_FLOAT,
    DXGI_FORMAT_R32G32B32A32_UINT, DXGI_FORMAT_R32G32B32A32_SINT, DXGI_FORMAT_R32G32B32A32_FLOAT,
    DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UINT, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R9G9B9E5_SHAREDEXP,
};

// World units: the view depth from which a pixel is no surface (the sky's, rt_nrd_front.hlsl SKY_VIEW_Z, is past it).
// [OURS OP-259: no caller sets another: past every surface, where the sample's is 4 x its scene's radius (main :391-393, :3475).
// NRD's shaders ask it only whether a pixel is a surface; the screen shows surfaces that no ray tracing scene here holds,
// and by that scene's radius those would count as sky.]
static constexpr float NRD_DENOISING_RANGE = 1.0000831e6f;

// What NRD is told of a frame beside its cameras.
struct NrdFrame {
  std::array<uint32_t, 2> textures = {};   // the inputs' and outputs' size
  std::array<uint32_t, 2> rect = {};       // the part of them this frame fills
  std::array<uint32_t, 2> last_rect = {};  // the last frame's (the first frame: its own)
  float units_per_metre = 1.f;
  bool screen_motion = false;  // IN_MV holds this frame's motion, pixels of the rect; false: zeros, the camera's alone
  bool motion_depth = false;   // with screen_motion: IN_MV's z holds viewZprev - viewZ, in the view depth's units; false: it holds nothing
  uint32_t index = 0;          // the frame's number, 1 more each frame
  uint32_t since_reset = 0;    // NrdFramesSinceReset
  float denoising_range = NRD_DENOISING_RANGE;
  float fixed_ms = 0.f;  // the frame's time; 0: NRD's own clock
};

// `common` but for NrdCamera's part.
inline void NrdCommon(const NrdFrame& frame, nrd::CommonSettings* common) {
  // Motion [OFFICIAL: NRD README IN_MV "old = new + MV", non-jittered; NRDSettings.h motionVectorScale "pixelUvPrev =
  // pixelUv + mv.xy"; main :3459-3460]: the caller's pixels over the rect. Without it, zero world-space motion
  // [OFFICIAL: README "NRD can track camera motion internally"]: NRD reprojects by the matrices alone.
  // z: 2.5D motion [OFFICIAL: README.md:442 "viewZprev = viewZ + mv.z"; main :3461, scale 1]. Where a host's motion holds no depth
  // the scale is 0: 2D motion, NRD takes the camera's change of depth itself [NV: REBLUR_TemporalAccumulation.cs.hlsl:143-149], which
  // README.md:890 warns of: "massive history reset on moving objects" (OP-257).
#if defined(CONTROL_NRD_MOTION_UNSCALED)
  // CONTROL (tests only, R-1022's A/B): the pixels taken as uv.
  common->motionVectorScale[0] = frame.screen_motion ? 1.f : 0.f;
  common->motionVectorScale[1] = frame.screen_motion ? 1.f : 0.f;
#else
  common->motionVectorScale[0] = frame.screen_motion ? 1.f / static_cast<float>(std::max(frame.rect[0], 1u)) : 0.f;
  common->motionVectorScale[1] = frame.screen_motion ? 1.f / static_cast<float>(std::max(frame.rect[1], 1u)) : 0.f;
#endif
  common->motionVectorScale[2] = (frame.screen_motion && frame.motion_depth) ? 1.f : 0.f;
  common->isMotionVectorInWorldSpace = !frame.screen_motion;
  for (size_t axis = 0; axis < 2; ++axis) {
    common->resourceSize[axis] = static_cast<uint16_t>(frame.textures[axis]);
    common->resourceSizePrev[axis] = static_cast<uint16_t>(frame.textures[axis]);
    common->rectSize[axis] = static_cast<uint16_t>(frame.rect[axis]);
    common->rectSizePrev[axis] = static_cast<uint16_t>(frame.last_rect[axis]);
  }
  common->denoisingRange = frame.denoising_range;
  common->disocclusionThresholdAlternate = 0.1f;  // main :3477
  common->strandMaterialID = NRD_STRAND_MATERIAL;
  common->strandThickness = NRD_STRAND_METRES * frame.units_per_metre;
  // isHistoryConfidenceAvailable: the pair's alone (Nrd12::Run; rt_di_gradient.hlsl). The other denoisers get none [NV: RTX Remix
  // rtx_context.cpp:1967 against :1979-2003: the direct light's alone].
  common->frameIndex = frame.index;
  common->accumulationMode = (frame.since_reset == 0) ? nrd::AccumulationMode::CLEAR_AND_RESTART : nrd::AccumulationMode::CONTINUE;
  common->timeDeltaBetweenFrames = frame.fixed_ms;
}

#endif  // RENODX_NRD

}  // namespace twattila
