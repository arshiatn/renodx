/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <format>
#include <functional>
#include <numeric>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

#include <nvsdk_ngx_helpers.h>

#include "../../utils/detour.hpp"
#include "../../utils/log.hpp"
#include "../twattila/frame_history.hpp"
#include "../twattila/native_hook_lifetime.hpp"
#include "./engine.hpp"
#include "./upscaling.hpp"

// The game's own DLSS: empire.retail.x64.dll links NVIDIA's NGX SDK (3.10.4). It runs DLSS as DLAA: the feature is
// created with the display size as input and output (PerfQualityValue 5, DLAA) and evaluated with the display size as
// render subrect, through the SDK's NGX_D3D11_EVALUATE_DLSS_EXT (NVSDK_NGX_D3D11_DLSS_Eval_Params). Both are hooked:
// read now, changed later (render sizes below the display).
// The camera jitter: the frame setup (+0x1a9100c) runs the jitter (+0x199c4d0: a 16-point table, 2 x offset / size in
// clip space, current at camera +0x394, previous at +0x39c) only while a TAA object is active (+0xdf8, +0xe08, or
// +0xe18 and a global flag), so with DLSS the camera never jitters and DLSS gets 0 (traces debug2: TAA jitters,
// DLSS not). JITTER_CONDITION's first test is patched into a jump to the jitter while the game's DLSS runs.
// Render scale (v4): the feature is recreated with the render size as input (the old one released by the game's own
// release; its quality immediate set to match), evaluated with that render subrect; render_scale.hpp makes the 3D image
// that size. The jitter is NVIDIA's Halton (2, 3) in render pixels at every scale (twattila/frame_history.hpp).
// The game passes FSR's reactive mask (its G-buffer's SV_Target4: grass writes its vertex alpha there, the leaves
// nothing) to DLSS as pInIsParticleMask (pass +0x1ad16e9, render targets +0xe8; FSR's reactive at +0x1ad1a73).
// The game's own FSR 3 takes the same way: the game offers DLSS on NVIDIA's GPUs alone (it asks NGX for DLSS only there and puts
// FSR in place of a chosen DLSS elsewhere: +0x1abd61c, +0x19e9f1a), so AMD's and Intel's reach everything here through FSR. Its pass
// (+0x1ad1820) is the DLSS pass's twin: the same colour, depth, motion and output, jitter and motion scale made by the same sums.
namespace twshogun2::game_dlss {

namespace internal {

// bool CreateFeature(holder, device, const uint32_t input[2], const uint32_t output[2]): NGX Width / Height and
// OutWidth / OutHeight, PerfQualityValue 5, DLSS.Feature.Create.Flags. +0x1abc6f0 (2026-10-13 build).
constexpr std::string_view CREATE_FEATURE =
    "4C 89 44 24 18 55 53 56 41 55 48 8B EC 48 83 EC 78 80 79 10 00 49 8B F1 49 8B D8 4C 8B E9 75 0C";
// NGX_D3D11_EVALUATE_DLSS_EXT(context, handle, parameters, eval params). +0x1abd950.
constexpr std::string_view EVALUATE =
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57 48 83 EC 40 49 8B D8 0F 29 74 24 30 4D 8B 01 48 8B F2 48 8B E9 "
    "0F 29 7C 24 20 48 8B CB 48 8D 15";
// mov rax, [rsi + 0xdf8]; movaps xmm6, [rsp + 0x3f0]; test rax, rax; je; cmp byte [rax + 0x60], 0; je; cmp byte
// [rax + 0x18], 0; jne (the jitter). +0x1a9100c.
constexpr std::string_view JITTER_CONDITION =
    "48 8B 86 F8 0D 00 00 0F 28 B4 24 F0 03 00 00 48 85 C0 74 0C 80 78 60 00 74 06 80 78 18 00 75 49";
// "test rax, rax; je" (+15) -> "jmp" to the jitter (+0x1a91075, 0x55 after the jump).
constexpr size_t JITTER_PATCH_OFFSET = 15;
constexpr std::array<uint8_t, 5> JITTER_PATCH = {0xE9, 0x55, 0x00, 0x00, 0x00};
// void Jitter(camera, frame, width, height): camera +0x394 / +0x398 this frame's offset, +0x39c / +0x3a0 the last
// frame's, 2 x table / size (clip space). +0x199c4d0.
constexpr std::string_view JITTER_FUNCTION =
    "48 8B C4 48 81 EC 88 00 00 00 F3 0F 10 1D ?? ?? ?? ?? 83 E2 0F 0F 28 05 ?? ?? ?? ?? 0F 28 D3 0F 28 0D ?? ?? ?? ?? "
    "0F 29 04 24";
constexpr size_t CAMERA_JITTER = 0x394;
// The game's DLSS pass: "cmp qword [rip + holder], 0" (no feature yet: create it). +0x1ad159d. The holder: the
// feature's handle, then its NGX parameters (CreateFeature allocates new ones every time, +0x1abc78d).
constexpr std::string_view DLSS_PASS = "48 83 3D ?? ?? ?? ?? 00 48 8B DA 48 8B 05 ?? ?? ?? ?? 48 8B F9 8B 70 10";
// void ReleaseFeature(): the game's own release of its DLSS (a vtable slot at +0x23dfc50; `this` unused): with a
// handle, NVSDK_NGX_D3D11_ReleaseFeature(holder[0]) (+0x2080ae0) and NVSDK_NGX_D3D11_DestroyParameters(holder[1])
// (+0x20807b0), then both zeroed. +0x1ad0a90; its "mov rcx, [rip + holder]" ends at +11.
constexpr std::string_view RELEASE_FEATURE =
    "48 83 EC 28 48 8B 0D ?? ?? ?? ?? 48 85 C9 74 1C E8 ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 0F 57 C0 "
    "F3 0F 7F 05 ?? ?? ?? ?? 48 83 C4 28 C3";
constexpr size_t RELEASE_HOLDER = 7;
// CreateFeature +0x1aa: mov r8d, PerfQualityValue (5, DLAA).
constexpr size_t QUALITY_IMMEDIATE = 0x1aa;
constexpr std::array<uint8_t, 3> QUALITY_OPCODE = {0x41, 0xB8, 0x05};
// CreateFeature +0x143 / +0x15b: mov eax, 1 / mov ecx, 0x41, its DLSS.Feature.Create.Flags (IsHDR, | AutoExposure).
// The game never sets MVLowRes: below the display size DLSS then read the motion vectors as display-sized (from the
// wrong place, wrong length: flicker on grass below 100%, ATN debug5). Added at every scale: without it they count as
// display-sized and dilated, which the game's are not at 100% either [NV: DLSS Programming Guide 310.9.16 3.6.2].
constexpr std::array<size_t, 2> FLAGS_IMMEDIATES = {0x143, 0x15b};
constexpr std::array<std::array<uint8_t, 2>, 2> FLAGS_OPCODES = {{{0xB8, 0x01}, {0xB9, 0x41}}};
// CreateFeature +0xc5: call NVSDK_NGX_Parameter_SetUI(parameters, name, value) (+0x207fcc0), its first preset hint
// (DLSS.Hint.Render.Preset.DLAA, then the other modes'; all 0: DLSS's default per mode).
constexpr size_t SET_UI_CALL = 0xc5;

// FfxErrorCode ffxFsr3UpscalerContextDispatch(context, const FfxFsr3UpscalerDispatchDescription*): the game's FSR 3, linked in, called
// once a frame by its FSR pass. +0x1d7a860.
constexpr std::string_view FSR_DISPATCH =
    "4C 8B DC 55 41 55 41 57 49 8D AB 18 F8 FF FF 48 81 EC D0 08 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 85 B0 07 00 00 4C 8B FA "
    "4C 8B E9 48 85 C9 0F 84";

// FfxResource and FfxFsr3UpscalerDispatchDescription as the game's FSR pass fills them (the FidelityFX SDK's order).
struct FsrResource {
  ID3D11Resource* resource = nullptr;
  std::array<uint8_t, 168> description = {};  // its size and format, state and name
};
struct FsrDispatch {
  ID3D11DeviceContext* context = nullptr;
  FsrResource color;
  FsrResource depth;
  FsrResource motion;
  FsrResource exposure;
  FsrResource reactive;
  FsrResource composition;
  FsrResource output;
  std::array<float, 2> jitter = {};
  std::array<float, 2> motion_scale = {};
  std::array<uint32_t, 2> render_size = {};
  std::array<uint32_t, 2> upscale_size = {};
  bool sharpening = false;
  float sharpness = 0.f;
  float frame_time = 0.f;
  float pre_exposure = 1.f;
  bool reset = false;
  std::array<float, 4> camera = {};  // near, far, the vertical field of view, metres a unit
  uint32_t flags = 0;
  uint64_t frame = 0;
};
static_assert(sizeof(FsrResource) == 0xb0 && offsetof(FsrDispatch, output) == 0x428 && offsetof(FsrDispatch, jitter) == 0x4d8
              && offsetof(FsrDispatch, frame_time) == 0x500 && offsetof(FsrDispatch, reset) == 0x508 && offsetof(FsrDispatch, frame) == 0x520);

using CreateFeature = bool (*)(void* holder, void* device, const uint32_t* input, const uint32_t* output);
using Jitter = void (*)(uint8_t* camera, int32_t frame, int32_t width, int32_t height);
using Evaluate = NVSDK_NGX_Result (*)(ID3D11DeviceContext* context, NVSDK_NGX_Handle* handle,
                                      NVSDK_NGX_Parameter* parameters, NVSDK_NGX_D3D11_DLSS_Eval_Params* eval);
using SetUI = void (*)(NVSDK_NGX_Parameter* parameters, const char* name, unsigned int value);
using ReleaseFeature = void (*)();
using DispatchFsr = uint32_t (*)(void* fsr, FsrDispatch* dispatch);

struct State {
  std::shared_mutex mutex;
  bool searched = false;
  std::vector<renodx::utils::detour::Function> hooks;
  tw::native_hooks::Lifetime hook_lifetime;
  std::string status;
  uint32_t input[2] = {};  // the last created feature's
  uint32_t output[2] = {};  // the same (the game's FSR: the last dispatch's)
  uint32_t creations = 0;
  uint64_t evaluations = 0;
  NVSDK_NGX_D3D11_DLSS_Eval_Params last = {};  // resources only to describe them
  uint8_t* jitter_site = nullptr;
  std::array<uint8_t, JITTER_PATCH.size()> jitter_original = {};
  bool jitter_patched = false;
  uint64_t* holder = nullptr;        // the game's feature handle (0: the pass creates one)
  ReleaseFeature release = nullptr;  // the game's release of that holder (null: not found, the handle only cleared)
  uint8_t* quality_value = nullptr;  // CreateFeature's PerfQualityValue immediate
  std::array<uint8_t*, FLAGS_IMMEDIATES.size()> flags_values = {};  // its feature flags immediates
};
static State state;
static CreateFeature original_create = nullptr;
static Evaluate original_evaluate = nullptr;
static Jitter original_jitter = nullptr;
static SetUI original_set_ui = nullptr;
static DispatchFsr original_fsr = nullptr;
// The render scale the game's feature was created with (1: DLAA, the game's) and the one asked for (overlay).
static std::atomic<float> active_scale = 1.f;
static std::atomic<float> requested_scale = 1.f;
// The same for the DLSS preset hint of every mode (0: DLSS's default per mode).
static std::atomic_uint32_t active_preset = 0;
static std::atomic_uint32_t requested_preset = 0;
// The game's DLSS or FSR ran in the last frame (present): the addon's jitter only then (TAA and XeSS keep the game's).
static std::atomic_bool dlss_running = false;
// Render thread, before each evaluation (the object motion merges its motion vectors, the frame trace marks it); true:
// it evaluated instead (the HDR addon's helper upscaler), the game's DLSS skipped.
static std::function<bool(ID3D11DeviceContext*, NVSDK_NGX_D3D11_DLSS_Eval_Params*)> on_evaluate;
// Debug: the jitter DLSS gets, x (1 - 2 x bit): bit 0 flips X, bit 1 flips Y.
static std::atomic_int jitter_flip = 0;

inline void WriteCode(uint8_t* site, const uint8_t* bytes, size_t size) {
  DWORD protection = 0;
  VirtualProtect(site, size, PAGE_EXECUTE_READWRITE, &protection);
  std::memcpy(site, bytes, size);
  VirtualProtect(site, size, protection, &protection);
  FlushInstructionCache(GetCurrentProcess(), site, size);
}

// NGX PerfQualityValue for a render scale (DLSS's own ratios).
inline uint8_t QualityValue(float scale) {
  // UltraQuality is refused (v4: 77% failed every frame): Quality from 65% up.
  if (scale >= 0.999f) return NVSDK_NGX_PerfQuality_Value_DLAA;
  if (scale >= 0.65f) return NVSDK_NGX_PerfQuality_Value_MaxQuality;
  if (scale >= 0.56f) return NVSDK_NGX_PerfQuality_Value_Balanced;
  if (scale >= 0.45f) return NVSDK_NGX_PerfQuality_Value_MaxPerf;
  return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
}

inline bool OnCreateFeature(void* holder, void* device, const uint32_t* input, const uint32_t* output) {
  const float scale = active_scale.load();
  const auto render = twattila::frame_history::AspectSize(input[0], input[1], scale);
  {
    const std::unique_lock lock(state.mutex);
    state.input[0] = render[0];
    state.input[1] = render[1];
    state.output[0] = output[0];
    state.output[1] = output[1];
    ++state.creations;
    if (state.quality_value != nullptr) {
      const uint8_t quality = QualityValue(scale);
      WriteCode(state.quality_value, &quality, 1);
    }
    for (size_t index = 0; index < FLAGS_IMMEDIATES.size(); ++index) {
      if (state.flags_values[index] == nullptr) continue;
      const uint8_t flags = FLAGS_OPCODES[index][1] | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
      WriteCode(state.flags_values[index], &flags, 1);
    }
  }
  renodx::utils::log::i(std::format("[Shogun 2] The game creates DLSS: {}x{} -> {}x{} (scale {:.3f}, preset {})",
                                    render[0], render[1], output[0], output[1], scale, active_preset.load()));
  return original_create(holder, device, render.data(), output);
}

// The game's preset hints replaced by the overlay's preset (0: the game's).
inline void OnSetUI(NVSDK_NGX_Parameter* parameters, const char* name, unsigned int value) {
  if (const uint32_t preset = active_preset.load(std::memory_order_relaxed);
      preset != 0 && name != nullptr && std::string_view(name).starts_with("DLSS.Hint.Render.Preset.")) {
    value = preset;
  }
  original_set_ui(parameters, name, value);
}

// While the game's DLSS or FSR runs the addon's jitter at every scale, NVIDIA's pattern: Halton (2, 3) in render pixels, its length
// by frame_history::JitterPhases (the game's own 16-point table with any other anti-aliasing).
inline void OnJitter(uint8_t* camera, int32_t frame, int32_t width, int32_t height) {
  if (!dlss_running.load(std::memory_order_relaxed) || width <= 0 || height <= 0) {
    original_jitter(camera, frame, width, height);
    return;
  }
  const std::array<uint32_t, 2> display = {static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
  const auto render = twattila::frame_history::AspectSize(display[0], display[1], active_scale.load(std::memory_order_relaxed));
  const uint32_t phases = twattila::frame_history::JitterPhases(display, render, twshogun2::upscaling::Reconstructing());
  const auto offset_of = [&](int32_t of_frame) {
    const uint32_t phase = static_cast<uint32_t>(of_frame) % phases + 1;
    return std::array<float, 2>{2.f * (twattila::frame_history::Halton(phase, 2) - 0.5f) / static_cast<float>(render[0]),
                                2.f * (twattila::frame_history::Halton(phase, 3) - 0.5f) / static_cast<float>(render[1])};
  };
  // Frame setup's thread only. The last frame's offset as it was written (a new pattern length or size changes it), of a
  // camera of the same size alone.
  static int32_t written_frame = frame - 2;
  static std::array<uint32_t, 2> written_display = {};
  static std::array<float, 2> current = {};
  static std::array<float, 2> previous = {};
  if (frame != written_frame || display != written_display) {
    previous = (frame == written_frame + 1 && display == written_display) ? current : offset_of(frame - 1);
    written_frame = frame;
    written_display = display;
  }
  current = offset_of(frame);
  auto* jitter = reinterpret_cast<float*>(camera + CAMERA_JITTER);
  std::ranges::copy(current, jitter);
  std::ranges::copy(previous, jitter + 2);
}

// Whether the frame being drawn has its 3D in the render scale's part (SetFrameScaled), and whether the last evaluation was
// shown as drawn (the next one starts its history anew).
static std::atomic_bool frame_scaled = false;
static std::atomic_bool history_skipped = false;

// The first evaluation after a pause (a loading screen, a menu without 3D): that one would come wasn't known when the frame
// began, so its 3D was drawn at the display's size. Shown as it is, not its top-left part enlarged.
inline bool ShownAsDrawn(ID3D11DeviceContext* context, const NVSDK_NGX_D3D11_DLSS_Eval_Params& eval) {
  if (active_scale.load(std::memory_order_relaxed) >= 0.999f || frame_scaled.load(std::memory_order_relaxed) || eval.Feature.pInColor == nullptr
      || eval.Feature.pInOutput == nullptr) {
    return false;
  }
  Microsoft::WRL::ComPtr<ID3D11Texture2D> color;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> output;
  if (FAILED(eval.Feature.pInColor->QueryInterface(IID_PPV_ARGS(color.GetAddressOf())))
      || FAILED(eval.Feature.pInOutput->QueryInterface(IID_PPV_ARGS(output.GetAddressOf())))) {
    return false;
  }
  D3D11_TEXTURE2D_DESC color_desc = {};
  D3D11_TEXTURE2D_DESC output_desc = {};
  color->GetDesc(&color_desc);
  output->GetDesc(&output_desc);
  if (color_desc.Format != output_desc.Format || color_desc.SampleDesc.Count != 1 || output_desc.SampleDesc.Count != 1
      || color_desc.Width != output_desc.Width || color_desc.Height != output_desc.Height) {
    return false;
  }
  context->CopySubresourceRegion(output.Get(), 0, 0, 0, 0, color.Get(), 0, nullptr);
  return true;
}

// The frame's evaluation (the game's DLSS's, or its FSR's as one) at the render scale, then the add-on's work before it; true: the
// helper upscaled it, or it is shown as drawn.
inline bool Evaluated(ID3D11DeviceContext* context, NVSDK_NGX_D3D11_DLSS_Eval_Params* eval) {
  if (ShownAsDrawn(context, *eval)) {
    history_skipped.store(true, std::memory_order_relaxed);
    const std::unique_lock lock(state.mutex);
    ++state.evaluations;
    return true;
  }
  if (history_skipped.exchange(false, std::memory_order_relaxed)) eval->InReset = 1;
  // Render scale: the subrect the 3D image was drawn into; the game turns the clip-space jitter into pixels with the
  // display size: x render / display for render pixels.
  if (const float scale = active_scale.load(std::memory_order_relaxed); scale < 0.999f) {
    const uint32_t display_width = eval->InRenderSubrectDimensions.Width;
    const uint32_t display_height = eval->InRenderSubrectDimensions.Height;
    const auto render = twattila::frame_history::AspectSize(display_width, display_height, scale);
    eval->InJitterOffsetX *= static_cast<float>(render[0]) / static_cast<float>(display_width);
    eval->InJitterOffsetY *= static_cast<float>(render[1]) / static_cast<float>(display_height);
    eval->InRenderSubrectDimensions.Width = render[0];
    eval->InRenderSubrectDimensions.Height = render[1];
  }
  const int flip = jitter_flip.load(std::memory_order_relaxed);
  if ((flip & 1) != 0) eval->InJitterOffsetX = -eval->InJitterOffsetX;
  if ((flip & 2) != 0) eval->InJitterOffsetY = -eval->InJitterOffsetY;
  {
    const std::unique_lock lock(state.mutex);
    state.last = *eval;
    ++state.evaluations;
  }
  return on_evaluate && on_evaluate(context, eval);
}

inline NVSDK_NGX_Result OnEvaluate(ID3D11DeviceContext* context, NVSDK_NGX_Handle* handle,
                                   NVSDK_NGX_Parameter* parameters, NVSDK_NGX_D3D11_DLSS_Eval_Params* eval) {
  if (Evaluated(context, eval)) return NVSDK_NGX_Result_Success;
  return original_evaluate(context, handle, parameters, eval);
}

// The game's FSR: what its DLSS pass would have given. Not in the helper's hands, FSR itself upscales from the render size (the game
// makes it for any size up to the display's: FFX_FSR3UPSCALER_ENABLE_DYNAMIC_RESOLUTION, +0x1ae60a7).
inline uint32_t OnDispatchFsr(void* fsr, FsrDispatch* dispatch) {
  {
    const std::unique_lock lock(state.mutex);
    std::ranges::copy(dispatch->upscale_size, state.output);
  }
  NVSDK_NGX_D3D11_DLSS_Eval_Params eval = {};
  eval.Feature.pInColor = dispatch->color.resource;
  eval.Feature.pInOutput = dispatch->output.resource;
  eval.pInDepth = dispatch->depth.resource;
  eval.pInMotionVectors = dispatch->motion.resource;
  eval.pInIsParticleMask = dispatch->reactive.resource;
  eval.InJitterOffsetX = dispatch->jitter[0];
  eval.InJitterOffsetY = dispatch->jitter[1];
  eval.InRenderSubrectDimensions = {.Width = dispatch->render_size[0], .Height = dispatch->render_size[1]};
  eval.InReset = dispatch->reset ? 1 : 0;
  eval.InMVScaleX = dispatch->motion_scale[0];
  eval.InMVScaleY = dispatch->motion_scale[1];
  eval.InPreExposure = dispatch->pre_exposure;
  eval.InFrameTimeDeltaInMsec = dispatch->frame_time;
  if (Evaluated(dispatch->context, &eval)) return 0u;  // FFX_OK
  dispatch->motion.resource = eval.pInMotionVectors;  // with the moving objects' own
  dispatch->jitter = {eval.InJitterOffsetX, eval.InJitterOffsetY};
  dispatch->render_size = {eval.InRenderSubrectDimensions.Width, eval.InRenderSubrectDimensions.Height};
  dispatch->reset = eval.InReset != 0;
  return original_fsr(fsr, dispatch);
}

}  // namespace internal

// Device creation (the engine module is loaded by then): hooks the game's DLSS feature creation and evaluation.
inline void Install() {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  if (state.searched) return;
  state.searched = true;
  HMODULE module = engine::Module();
  uint8_t* create = engine::FindPattern(internal::CREATE_FEATURE);
  uint8_t* evaluate = engine::FindPattern(internal::EVALUATE);
  if (uint8_t* condition = engine::FindPattern(internal::JITTER_CONDITION)) {
    state.jitter_site = condition + internal::JITTER_PATCH_OFFSET;
    std::memcpy(state.jitter_original.data(), state.jitter_site, state.jitter_original.size());
  }
  uint8_t* jitter = engine::FindPattern(internal::JITTER_FUNCTION);
  if (uint8_t* pass = engine::FindPattern(internal::DLSS_PASS)) {
    state.holder = reinterpret_cast<uint64_t*>(engine::RipTarget(pass + 3, pass + 8));
  }
  // Only the release of the pass's own holder.
  if (uint8_t* release = engine::FindPattern(internal::RELEASE_FEATURE);
      release != nullptr && state.holder != nullptr
      && engine::RipTarget(release + internal::RELEASE_HOLDER, release + internal::RELEASE_HOLDER + 4)
             == reinterpret_cast<uint8_t*>(state.holder)) {
    state.release = reinterpret_cast<internal::ReleaseFeature>(release);
  }
  if (create != nullptr
      && std::memcmp(create + internal::QUALITY_IMMEDIATE, internal::QUALITY_OPCODE.data(), internal::QUALITY_OPCODE.size()) == 0) {
    state.quality_value = create + internal::QUALITY_IMMEDIATE + 2;
  }
  for (size_t index = 0; index < internal::FLAGS_IMMEDIATES.size(); ++index) {
    const auto& opcode = internal::FLAGS_OPCODES[index];
    if (create != nullptr && std::memcmp(create + internal::FLAGS_IMMEDIATES[index], opcode.data(), opcode.size()) == 0) {
      state.flags_values[index] = create + internal::FLAGS_IMMEDIATES[index] + 1;
    }
  }
  uint8_t* set_ui = nullptr;
  if (create != nullptr && create[internal::SET_UI_CALL] == 0xE8) {
    set_ui = engine::RipTarget(create + internal::SET_UI_CALL + 1, create + internal::SET_UI_CALL + 5);
  }
  if (create == nullptr || evaluate == nullptr || jitter == nullptr) {
    state.status = std::format("the game's DLSS code was not found (module {}, create {}, evaluate {}, jitter {})",
                               static_cast<void*>(module), static_cast<void*>(create), static_cast<void*>(evaluate),
                               static_cast<void*>(jitter));
  } else {
    internal::original_create = reinterpret_cast<internal::CreateFeature>(create);
    internal::original_evaluate = reinterpret_cast<internal::Evaluate>(evaluate);
    internal::original_jitter = reinterpret_cast<internal::Jitter>(jitter);
    state.hooks = {
        renodx::utils::detour::Function(&internal::original_create, &internal::OnCreateFeature, renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE),
        renodx::utils::detour::Function(&internal::original_evaluate, &internal::OnEvaluate, renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE),
        renodx::utils::detour::Function(&internal::original_jitter, &internal::OnJitter, renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE),
    };
    if (set_ui != nullptr) {
      internal::original_set_ui = reinterpret_cast<internal::SetUI>(set_ui);
      state.hooks.push_back(renodx::utils::detour::Function(&internal::original_set_ui, &internal::OnSetUI, renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE));
    }
    uint8_t* const fsr = engine::FindPattern(internal::FSR_DISPATCH);
    if (fsr != nullptr) {
      internal::original_fsr = reinterpret_cast<internal::DispatchFsr>(fsr);
      state.hooks.push_back(renodx::utils::detour::Function(&internal::original_fsr, &internal::OnDispatchFsr, renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE));
    }
    try {
      state.hook_lifetime.Install(state.hooks);
      const auto offset = [module](const void* address) {
        return (address != nullptr ? std::format("+{:#x}", static_cast<const uint8_t*>(address) - reinterpret_cast<uint8_t*>(module))
                                   : std::string("not found"));
      };
      state.status = std::format(
          "hooked (create {}, evaluate {}, jitter {}, jitter condition {}, holder {}, release {}, quality {}, flags {} / {}, "
          "presets {}, FSR {})",
          offset(create), offset(evaluate), offset(jitter), offset(state.jitter_site), offset(state.holder),
          offset(reinterpret_cast<const void*>(state.release)), offset(state.quality_value), offset(state.flags_values[0]),
          offset(state.flags_values[1]), offset(set_ui), offset(fsr));
    } catch (const std::exception& error) {
      state.hooks.clear();
      state.status = std::format("hook failed: {}", error.what());
    }
  }
  renodx::utils::log::i("[Shogun 2] The game's DLSS: ", state.status);
}

// The camera jitter while the game's DLSS or FSR runs (JITTER_CONDITION); off restores the game's code.
inline void SetJitter(bool enabled) {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  if (state.jitter_site == nullptr || state.jitter_patched == enabled) return;
  const uint8_t* bytes = (enabled ? internal::JITTER_PATCH.data() : state.jitter_original.data());
  internal::WriteCode(state.jitter_site, bytes, internal::JITTER_PATCH.size());
  state.jitter_patched = enabled;
  renodx::utils::log::i("[Shogun 2] Camera jitter with DLSS: ", (enabled ? "on" : "off (the game's)"));
}

inline void SetJitterFlip(int flip) {
  internal::jitter_flip.store(flip, std::memory_order_relaxed);
}

inline void SetRunning(bool running) {
  internal::dlss_running.store(running, std::memory_order_relaxed);
}

// Overlay: the render scale to use (1: DLAA). Applied by UpdateFeature.
inline void RequestScale(float scale) {
  internal::requested_scale.store(scale);
}

// Overlay: the DLSS preset for every mode (NVSDK_NGX_DLSS_Hint_Render_Preset_*, 0: the game's, DLSS's default per
// mode). Applied by UpdateFeature.
inline void RequestPreset(uint32_t preset) {
  internal::requested_preset.store(preset);
}

// The DLSS preset in effect (0: DLSS's default per mode): the helper's upscaler takes it too.
inline uint32_t Preset() {
  return internal::active_preset.load(std::memory_order_relaxed);
}

// Present (the render thread, between the game's DLSS passes): a new scale or preset releases the game's feature and
// its parameters through the game's own release (clears the handle where it wasn't found: that feature then stays
// allocated), so its DLSS pass creates the feature again with the new input size and preset hints. Returns the scale
// in effect.
inline float UpdateFeature() {
  auto& state = internal::state;
  const float scale = internal::requested_scale.load();
  const uint32_t preset = internal::requested_preset.load();
  if (scale == internal::active_scale.load() && preset == internal::active_preset.load()) return scale;
  internal::ReleaseFeature release = nullptr;
  {
    const std::unique_lock lock(state.mutex);
    if (state.holder == nullptr) return internal::active_scale.load();
    internal::active_scale.store(scale);
    internal::active_preset.store(preset);
    release = state.release;
    if (release == nullptr) {
      *state.holder = 0;
    }
  }
  // Outside the lock: NGX's release frees D3D11 resources, and ReShade's destroy events run inside it.
  if (release != nullptr) {
    release();
  }
  renodx::utils::log::i(std::format("[Shogun 2] Render scale {:.3f}, preset {}: the game's DLSS is {} and created again",
                                    scale, preset, (release != nullptr ? "released" : "left (no release found)")));
  return scale;
}

// Present: whether the next frame's 3D goes into the render scale's part (render_scale.hpp BeginFrame's `scaling`).
inline void SetFrameScaled(bool scaled) {
  internal::frame_scaled.store(scaled, std::memory_order_relaxed);
}

// The display size the game's DLSS or FSR outputs (0 x 0 before the first).
inline std::array<uint32_t, 2> DisplaySize() {
  const std::shared_lock lock(internal::state.mutex);
  return {internal::state.output[0], internal::state.output[1]};
}

// Evaluations so far (a present compares it with the last one: is the game's DLSS or FSR running).
inline uint64_t Evaluations() {
  const std::shared_lock lock(internal::state.mutex);
  return internal::state.evaluations;
}

inline void Uninstall() {
  SetJitter(false);
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  if (state.hooks.empty()) return;
  try {
    state.hook_lifetime.Uninstall(&state.hooks);
    // The game's own quality value and feature flags back: a fresh load of the add-on looks for them (Install).
    if (state.quality_value != nullptr) internal::WriteCode(state.quality_value, &internal::QUALITY_OPCODE[2], 1);
    for (size_t index = 0; index < internal::FLAGS_IMMEDIATES.size(); ++index) {
      if (state.flags_values[index] != nullptr) internal::WriteCode(state.flags_values[index], &internal::FLAGS_OPCODES[index][1], 1);
    }
    // Frame generation keeps the addon's image loaded: a new device attaches the addon again in it, and Install hooks again.
    state.searched = false;
  } catch (const std::exception& error) {
    renodx::utils::log::e("[Shogun 2] The game's DLSS hooks could not be removed; addon retained until process exit: ", error.what());
  }
}

inline void SetEvaluateCallback(std::function<bool(ID3D11DeviceContext*, NVSDK_NGX_D3D11_DLSS_Eval_Params*)> callback) {
  internal::on_evaluate = std::move(callback);
}

// Overlay: what the game asked of DLSS.
inline std::string Status() {
  auto& state = internal::state;
  const std::shared_lock lock(state.mutex);
  if (state.evaluations == 0 && state.creations == 0) return state.status + "; not used yet (Anti-aliasing: DLSS or FSR)";
  const auto& last = state.last;
  return std::format(
      "{}\ncreated {} time(s): {}x{} -> {}x{}\nevaluated {} times: render subrect {}x{}, jitter ({:.3f}, {:.3f}), "
      "MV scale ({:.2f}, {:.2f}), sharpness {:.2f}, pre-exposure {:.3f}",
      state.status, state.creations, state.input[0], state.input[1], state.output[0], state.output[1],
      state.evaluations, last.InRenderSubrectDimensions.Width, last.InRenderSubrectDimensions.Height,
      last.InJitterOffsetX, last.InJitterOffsetY, last.InMVScaleX, last.InMVScaleY, last.Feature.InSharpness,
      last.InPreExposure);
}

}  // namespace twshogun2::game_dlss
