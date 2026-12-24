/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/command_action_fast.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "../twattila/anti_aliasing.hpp"
#include "../twattila/camera_cut.hpp"
#include "../twattila/dlaa_bridge.hpp"
#include "../twattila/frame_generation.hpp"
#include "../twattila/frame_history.hpp"
#include "../twattila/frame_trace.hpp"
#include "../twattila/reflex.hpp"
#include "../twattila/texture_lod_bias.hpp"
#include "../twattila/upscaler_feed.hpp"
#include "./depth_of_field.hpp"

// DLSS, FSR or XeSS in place of the game's TAA (it has no working DLSS of its own: preferences gfx_dlss never creates one):
// after its TAA resolve (cs 0x1ADBFF18 TAA / 0x6A8FC282 TAA High: t0 the G-buffer depth in x, t2 the velocity, t4 this
// frame's colour, jittered; u1 its result), the colour, depth and motion go through the upscaler in the TW helper
// (twattila/dlaa_bridge.hpp, renodx-tw-dlaa64.exe) and its result replaces the TAA's. The game's jitter (camera
// g_camera_jitter) and velocity (most of what it draws; object_motion.hpp adds what it leaves out) are its own. In the addon's own context state (the game's put back after).
// Frame generation: the helper's too (twattila/frame_generation.hpp).
//
// Below 100% too (DLSS Input: Before Tone Mapping, the default, and always FSR and XeSS), NVIDIA's place: the start of post
// processing, everything after it at the display's size [NV: DLSS Programming Guide 310.9.16 3.1, 3.1.1; RTX Remix
// rtx_context.cpp:784-834; RTXPT Sample.cpp:3131-3146]. The game's targets have the display's size, its picture lies in their
// top-left at the render size: the upscaler's result fills the TAA's output, and from there to the tone mapper's end the frame is
// one of 100% (`whole_picture`): the 3D markers and the bloom draw at the display's size, the camera names it, the tone
// mapper's overscan is 1, and depth and flags are read stretched, nearest [NV: ibid. :1400 "nearest upsampling of gbuffer data"].
//
// DLSS Before Depth of Field (OnDepthOfFieldSplit, off by default): the game's depth of field runs before its TAA, so the place above gets
// a blurred picture. With the row on the upscaler runs in front of it, NVIDIA's place [NV: DLSS Programming Guide 310.9.16 3.1; DLSS-RR
// Integration Guide 310.9.16 3.1: depth of field "absolutely needs to be after"], and the TAA's pass only hands its own flags and depth on
// (FinishBeforeDof). The blur then works at the display's size on sizes kept over the frames (dof_layers, dof_keep).
//
// Below 100% with DLSS Input on After, the test arm: the game's chain stays at the render size, top-left
// of its display-size textures, so nothing of it needs to know. The TAA's output takes the raw colour (dlss_scaled_inputs), the
// tone mapper draws at the render size with its overscan unused, and that picture goes through the upscaler into its target
// (dlss_scaled_prepare, dlss_scaled_finish). Effects drawn after it stay at the display's size. A size is used only after its first
// frame showed the constants as expected (OnTonemapDraw); a size proven earlier in the run needs no such frame.
namespace twwarhammer3::taa_dlss {

using Microsoft::WRL::ComPtr;

static float particle_smear_row = 0.f;
// Ray Reconstruction's optional inputs, each a row of its own. After the tone mapper the picture reaches the upscaler in another
// space than any copy taken before: the two particle rows go through rr_extra_scaled there, without the depth of field's guide.
// The guide is on by default: the game's depth of field runs before its TAA, so Ray Reconstruction gets a blurred picture
// [NV: DLSS-RR Integration Guide 310.9.16 3.1 "Depth of Field absolutely needs to be after DLSS-RR. Alternatively use the latest preset ...
// and provide the guide buffer", 3.4.13: presets E and F].
static float rr_particle_layer_row = 0.f;
static float rr_color_before_row = 0.f;
static float rr_dof_guide_row = 1.f;
// DLSS Before Depth of Field (Experimental): DLSS, FSR and XeSS alike.
static float before_dof_row = 0.f;
// FSR Reactive Particles (Experimental): FSR's own generator compares the colour before the particles with the colour into its
// reactive mask, so smoke and fire keep less history.
static float fsr_reactive_row = 0.f;
// Both particle rows on: the colour before is not written, by design. With the layer the upscaler's colour is already the picture
// without particles (rr_extra_scaled writes the same texel to both: warp_tests/rr_scaled_wh3, check D), so the second copy says nothing
// and its memory is not asked for. The two log lines say so (the run of 2026-11-10 read `001` with both rows on as a fault).
inline const char* ColorBeforeNote() {
  return (rr_particle_layer_row != 0.f && rr_color_before_row != 0.f)
             ? " Picture Before Particles is left out: with the particle layer the colour is already that picture."
             : "";
}

namespace internal {

constexpr std::array<uint32_t, 2> TAA_SHADERS = {0x1ADBFF18u, 0x6A8FC282u};
// camera (1056 bytes): the view's registers c2-c5, the projection's c6-c9, g_screen_size c37, g_viewport_dimensions c39,
// g_camera_jitter (clip space) at float 257.
constexpr uint32_t CAMERA_BYTES = 66 * 16;
constexpr uint32_t CAMERA_MAX_BYTES = 2048;
constexpr size_t VIEW = 2 * 4;
constexpr size_t PROJECTION = 6 * 4;
constexpr size_t VIEW_PROJECTION = 10 * 4;
constexpr size_t INVERSE_PROJECTION = 26 * 4;
constexpr size_t NEAR_FAR = 34 * 4;
constexpr size_t TIME = 35 * 4;
constexpr size_t SCREEN_SIZE = 37 * 4;
constexpr size_t VIEWPORT = 39 * 4;
constexpr size_t VIEWPORT_ORIGIN = 40 * 4;
constexpr size_t SUPERSAMPLING = 47 * 4;
constexpr size_t CAMERA_JITTER = 257;
constexpr UINT OVERSCAN_BYTE = (6 * 16) + 4;  // the tone mapper's hdr_to_screen_PS (b4), overscan at c6.y

// The game's passes DLSS Before Depth of Field hangs on: the motion fill, the battle fog, the depth of field's split and its two blurs.
enum class DofPass : uint8_t { VELOCITY, FOG, SPLIT, BACKGROUND, FOREGROUND, COUNT };
constexpr std::array<uint32_t, static_cast<size_t>(DofPass::COUNT)> DOF_PASSES = {0xD409F9B5u, 0x34719E09u, 0x2A0D335Cu, 0xC7EBC4DDu, 0x6307144Bu};
constexpr uint32_t PARTICLE_COMPOSITE = 0x43606BB8u;
constexpr UINT KEPT_SLOT = 4;       // dofcoc00's t_kept
constexpr UINT DOF_GROUP = 32;      // the three passes' groups
constexpr uint32_t DOF_WAIT_FRAMES = 300;  // in a row without the place, for the log
constexpr float DOF_NEW_FRAME = .1f;  // [NV: Donut TemporalAntiAliasingPass.h:51]

// What one frame's passes had bound: addresses, compared and never followed.
struct DofLinks {
  uint64_t frame = UINT64_MAX;
  std::array<uint32_t, DOF_PASSES.size()> runs = {};
  std::array<uint32_t, DOF_PASSES.size()> order = {};
  uint32_t count = 0;
  const void* velocity = nullptr;
  const void* fog_blur = nullptr;
  const void* split_depth = nullptr;
  const void* split_color = nullptr;
  const void* split_camera = nullptr;
  std::array<const void*, 2> second_blurs = {};  // the two blurs' t2
  const void* blurred = nullptr;                 // the foreground's output
};

// DLSS Before Depth of Field's own objects, while it is used.
struct BeforeDof {
  struct Texture {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11UnorderedAccessView> uav;
  };
  // A game texture and our view of it.
  struct Source {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
  };
  ComPtr<ID3D11ComputeShader> layers_shader;
  ComPtr<ID3D11ComputeShader> keep_shader;
  ComPtr<ID3D11ComputeShader> background_shader;
  ComPtr<ID3D11SamplerState> border_sampler;
  ComPtr<ID3D11Buffer> keep_constants;
  Source velocity;
  Source fog_blur;
  // The particles' zeroth moment (43606BB8's t0), this frame's and the last one's.
  ComPtr<ID3D11ShaderResourceView> moment;
  ComPtr<ID3D11ShaderResourceView> last_moment;
  uint64_t moment_frame = UINT64_MAX;
  // The scene's target: the depth of field's t3, 6307144B's output, the TAA's t4.
  ComPtr<ID3D11Texture2D> scene;
  ComPtr<ID3D11ShaderResourceView> scene_srv;
  ComPtr<ID3D11UnorderedAccessView> scene_uav;
  std::array<UINT, 2> render_size = {};
  std::array<UINT, 2> output_size = {};
  Texture layers;               // the render size
  std::array<Texture, 2> kept;  // the display's
  size_t kept_now = 0;
  uint64_t kept_frame = UINT64_MAX;
  Texture corner;  // below 100%: the scene target's part at the render size before the upscaler's result
  // The game's views, until its pass is done.
  ComPtr<ID3D11ShaderResourceView> game_split_slot;
  ComPtr<ID3D11ShaderResourceView> game_taa_color;
};

// A copy of the game's colour for Ray Reconstruction's inputs (made while its row is on).
struct RrColorCopy {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
};

// Below 100% with the upscaler before the tone mapper: this frame's picture at the display's size and what the game's passes
// between the TAA and the tone mapper read beside it.
struct WholePicture {
  ComPtr<ID3D11Texture2D> picture;     // the TAA's output (u1), the upscaler's result in it
  ComPtr<ID3D11Texture2D> game_depth;  // the scene's depth (the TAA's t0)
  ComPtr<ID3D11Texture2D> game_flags;  // the G-buffer's flags after the TAA (its u0)
  ComPtr<ID3D11Texture2D> game_resolved_depth;  // the depth after the TAA (its u2), which the game writes back over `game_depth`
  ComPtr<ID3D11ShaderResourceView> game_flags_srv;
  ComPtr<ID3D11ShaderResourceView> game_resolved_depth_srv;
  // The picture's history (the TAA's t3) holds the game's own result: the game's copy into it is left out.
  ComPtr<ID3D11Texture2D> history;
  // The display-size stretches of them.
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_target;
  ComPtr<ID3D11DepthStencilView> depth_view;  // read only: the markers' draws read the same depth in their shaders
  ComPtr<ID3D11ShaderResourceView> depth_srv;
  ComPtr<ID3D11Texture2D> flags;
  ComPtr<ID3D11ShaderResourceView> flags_srv;
  ComPtr<ID3D11UnorderedAccessView> flags_uav;
  bool camera_named = false;  // the camera's constants name the display's size (NameWholeViewport)
  // A marker's draw: the game's bindings.
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> saved_targets;
  ComPtr<ID3D11DepthStencilView> saved_depth;
  D3D11_VIEWPORT saved_viewport = {};
  std::array<ComPtr<ID3D11ShaderResourceView>, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> saved_srvs;
};

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> inputs;
  ComPtr<ID3D11ComputeShader> output;
  ComPtr<ID3D11ComputeShader> guides;
  ComPtr<ID3D11ComputeShader> rr_extra_inputs;
  ComPtr<ID3D11ComputeShader> rr_extra_scaled;
  RrColorCopy rr_particles;
  RrColorCopy rr_before_particles;
  RrColorCopy rr_before_dof;
  ComPtr<ID3D11ComputeShader> scaled_inputs;
  ComPtr<ID3D11ComputeShader> scaled_prepare;
  ComPtr<ID3D11ComputeShader> scaled_finish;
  ComPtr<ID3D11SamplerState> linear_sampler;  // dlss_scaled_finish's
  ComPtr<ID3D11Buffer> shader_settings;       // the compute shaders'
  ComPtr<ID3D11Buffer> scaled_settings;       // the passes' below 100%: the same four, the frame's gamma, rr_extra_scaled's layer switch
  // Written by a compute shader, then copied over the picture (its texture takes no UAV): while the Motion Debug View is on, or below 100%.
  ComPtr<ID3D11Texture2D> display_copy;
  ComPtr<ID3D11UnorderedAccessView> display_copy_uav;
  // What the tone mapper multiplies the scene by, 1 before its first draw (KeepExposure), for the upscaler's next frame.
  ComPtr<ID3D11ComputeShader> scene_exposure;
  ComPtr<ID3D11Texture2D> exposure;
  ComPtr<ID3D11UnorderedAccessView> exposure_uav;
  // WholePicture's stretches.
  ComPtr<ID3D11ComputeShader> flags_stretch;
  ComPtr<ID3D11VertexShader> depth_vertex_shader;
  ComPtr<ID3D11PixelShader> depth_pixel_shader;
  ComPtr<ID3D11DepthStencilState> depth_state;
  ComPtr<ID3D11RasterizerState> rasterizer;
  WholePicture whole;
  BeforeDof before_dof;
  bool failed = false;
};

// Below 100%: what the game's constants have shown about its Resolution Scale.
enum class ScaleProof : uint8_t {
  NONE,     // no upscaler, or the game at 100%
  WAITING,  // a new size: the TAA left alone until the tone mapper's draw has checked it
  GOOD,
  REFUSED,  // not as expected: the game's own TAA and upscale until the size or the mode changes
};

// What the game's TAA pass does this time.
enum class ScaleChoice : uint8_t {
  WHOLE,   // 100%: the upscaler right here
  STOCK,   // the game's result stays
  SCALED,  // the raw colour in its output, the upscaler after the tone mapper
};

// A camera-sized buffer's last upload: g_screen_size, g_viewport_dimensions, g_viewport_origin.
struct UploadedSize {
  std::array<float, 2> screen = {};
  std::array<float, 2> viewport = {};
  std::array<float, 2> origin = {};
};

struct State {
  std::mutex mutex;
  twattila::anti_aliasing::Settings settings;
  Objects objects;
  std::unordered_map<uint64_t, const float*> mapped;  // camera-sized constant buffers mapped for writing
  std::atomic_bool any_mapped = false;
  std::array<float, CAMERA_BYTES / 4> camera = {};  // the main view's, last uploaded
  uint64_t camera_buffer = 0;                       // the buffer it was uploaded to
  bool camera_seen = false;                         // this frame: `camera` is valid only then
  // NoteCamera's: the last frame it saw, its pose and when.
  uint64_t cut_frame = UINT64_MAX;
  twattila::camera_cut::Pose cut_pose;
  twattila::camera_cut::Tracker cut_tracker;
  std::chrono::steady_clock::time_point cut_time;
  bool cut_logged = false;
  uint64_t frame = 0;          // presents
  uint64_t evaluated_frame = UINT64_MAX;
  std::array<UINT, 2> evaluated_size = {};
  uint64_t taa_frame = UINT64_MAX;        // the game's TAA pass ran
  uint64_t no_camera_frame = UINT64_MAX;  // ... without the main view's camera
  uint64_t guides_frame = UINT64_MAX;  // Ray Reconstruction's guides written
  float guides_rule = 1.f;             // light_bounce::SunDraw::diffuse_rule of the sun shader they were read for
  std::array<float, 16> previous_view_projection = {};  // the last evaluation's, without the jitter
  twattila::frame_generation::Inputs generation;        // this evaluation's for frame generation
  uint64_t generation_frame = UINT64_MAX;               // its frame, until the tone mapper's draw keeps it
  bool logged = false;
  bool no_camera_logged = false;
  // A hook's first run, in the log (one that never ran looks like one that did nothing).
  uint32_t taa_logged_hash = 0;
  bool camera_logged = false;
  bool guides_logged = false;
  // Below 100%: an upscaler on, none of a third party's.
  bool below_100 = false;
  std::unordered_map<uint64_t, UploadedSize> uploaded_sizes;
  ScaleProof scale_proof = ScaleProof::NONE;
  ScaleChoice scale_choice = ScaleChoice::WHOLE;  // this frame's first TAA pass
  std::array<UINT, 2> learned_size = {};          // g_viewport_dimensions of the buffer the TAA reads
  float learned_share = 1.f;                      // its part of the display's width
  uint64_t scale_frame = UINT64_MAX;              // the first TAA pass chose
  std::vector<std::array<UINT, 2>> good_sizes;    // proven as expected this run
  // The proof's line, printed once the size has held for half a second: a drag over the slider makes one, not one per size.
  std::string scale_line;
  std::array<UINT, 2> scale_line_size = {};
  std::array<UINT, 2> scale_printed_size = {};
  uint64_t scale_line_frame = 0;
  uint64_t scale_camera = 0;                      // the buffer it read
  uint64_t scale_refused_frame = UINT64_MAX;
  uint64_t scaled_frame = UINT64_MAX;       // its output holds the raw colour
  uint64_t scaled_done_frame = UINT64_MAX;  // the addon's texture holds the whole picture
  uint64_t whole_picture_frame = UINT64_MAX;  // the upscaler answered below 100%, before the tone mapper
  std::array<UINT, 2> evaluated_output = {};  // its result's size then
  bool spilled = false;                       // the TAA's output still holds it beside the render size's part
  uint64_t exposure_frame = UINT64_MAX;       // its tone mapper's exposure was kept
  uint64_t tonemap_frame = UINT64_MAX;      // the frame's first tone mapper draw came
  bool tonemap_at_render_size = false;      // it is drawing so
  D3D11_VIEWPORT tonemap_viewport = {};     // the game's for it
  // The TAA's for the tone mapper's evaluation.
  std::array<float, CAMERA_BYTES / 4> taa_camera = {};
  std::array<float, 2> taa_jitter = {};
  bool taa_reset = false;
  // The game's Resolution Scale as last seen: kept through loads, when its models read the LOD values and no TAA pass runs.
  float scene_share = 1.f;
  bool preferences_read = false;
  bool in_game_dlss = false;  // gfx_dlss above 0: the game's TAA is gone, so no upscaler here
  bool in_game_aa_off = false;  // gfx_aa below TAA: the same
  // Ray Reconstruction's optional inputs: the frames their copies were taken, the composite's bound state while it draws into
  // the particle layer.
  uint64_t rr_particles_frame = UINT64_MAX;
  uint64_t rr_before_particles_frame = UINT64_MAX;
  uint64_t rr_before_dof_frame = UINT64_MAX;
  uint32_t rr_extra_logged = 0;
  bool rr_composite_logged = false;
  bool rr_dof_logged = false;
  // DLSS Before Depth of Field.
  DofLinks dof_links;
  uint64_t dof_linked_frame = UINT64_MAX;    // the last frame whose passes all came as they should (CheckDofLinks)
  uint64_t dof_tried_frame = UINT64_MAX;     // the upscaler was asked in front of the depth of field: not again at the TAA
  uint64_t dof_frame = UINT64_MAX;           // ... and answered
  uint64_t dof_finished_frame = UINT64_MAX;  // the TAA's part of it is done
  bool evaluated_before_dof = false;         // where the last evaluation ran
  bool dof_failed = false;                   // something could not be made: the TAA's place until the row is set again
  bool dof_moments_differ = false;           // the TAA reads other moments than the composite's
  uint32_t dof_waits = 0;                    // NoteDofWait's frames since the upscaler last ran in front
  std::array<ComPtr<ID3D11RenderTargetView>, 2> composite_targets;
  ComPtr<ID3D11DepthStencilView> composite_depth;
  ComPtr<ID3D11BlendState> composite_blend;
  std::array<FLOAT, 4> composite_blend_factor = {};
  UINT composite_blend_mask = 0;
  // Log Details: 64 frames of the game's jitter per new size.
  bool log_details = false;
  std::array<UINT, 2> jitter_size = {};
  std::vector<std::array<float, 2>> jitter_samples;
  // Log Details: the Texture LOD Bias's samplers once, 300 presents into a bias (texture_lod_bias::Report).
  uint32_t lod_bias_presents = 0;
};
static State state;

// An upscaler or one of our own histories on (Settings::camera_cut), or a frame trace to come: the camera's uploads are read. The
// buffer events' first test, before any lookup or lock.
static std::atomic_bool uploads_wanted = false;

// The main view is bound now: its render size, before the 3D's tone mapper (texture_lod_bias: shadow maps and other views keep the game's levels).
static std::atomic_bool main_view = false;
// The main view's width and height (the high and the low 32 bits) while its textures take a LOD bias, at 100% too; else 0.
static std::atomic_uint64_t biased_size = 0;
// The frame's first tone mapper drew: what follows is the post passes, other views and the UI.
static std::atomic_bool scene_over = false;
// From the upscaler's result to the tone mapper's end the frame is one of 100% (State::objects.whole).
static std::atomic_bool whole_picture = false;

inline bool Create(ID3D11Device* device) {
  auto& objects = state.objects;
  if (objects.device.Get() == device) return !objects.failed;
  objects = {.device = device};
  ComPtr<ID3D11Device1> device1;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  const D3D11_BUFFER_DESC settings_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC scaled_settings_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS};
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  const D3D11_TEXTURE2D_DESC exposure_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16_FLOAT,
                                              .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
                                           .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  objects.failed = FAILED(device->QueryInterface(IID_PPV_ARGS(device1.GetAddressOf())))
                   || FAILED(device1->CreateDeviceContextState(0, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device),
                                                               nullptr, objects.private_state.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__dlss_inputs.data(), __dlss_inputs.size(), nullptr, objects.inputs.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__dlss_output.data(), __dlss_output.size(), nullptr, objects.output.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__rr_guides.data(), __rr_guides.size(), nullptr, objects.guides.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__rr_extra_inputs.data(), __rr_extra_inputs.size(), nullptr, objects.rr_extra_inputs.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__rr_extra_scaled.data(), __rr_extra_scaled.size(), nullptr, objects.rr_extra_scaled.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__dlss_scaled_inputs.data(), __dlss_scaled_inputs.size(), nullptr, objects.scaled_inputs.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__dlss_scaled_prepare.data(), __dlss_scaled_prepare.size(), nullptr, objects.scaled_prepare.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__dlss_scaled_finish.data(), __dlss_scaled_finish.size(), nullptr, objects.scaled_finish.GetAddressOf()))
                   || FAILED(device->CreateSamplerState(&sampler_desc, objects.linear_sampler.GetAddressOf()))
                   || FAILED(device->CreateBuffer(&settings_desc, nullptr, objects.shader_settings.GetAddressOf()))
                   || FAILED(device->CreateBuffer(&scaled_settings_desc, nullptr, objects.scaled_settings.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__scene_exposure.data(), __scene_exposure.size(), nullptr, objects.scene_exposure.GetAddressOf()))
                   || FAILED(device->CreateTexture2D(&exposure_desc, nullptr, objects.exposure.GetAddressOf()))
                   || FAILED(device->CreateUnorderedAccessView(objects.exposure.Get(), nullptr, objects.exposure_uav.GetAddressOf()))
                   || FAILED(device->CreateComputeShader(__flags_stretch.data(), __flags_stretch.size(), nullptr, objects.flags_stretch.GetAddressOf()))
                   || FAILED(device->CreateVertexShader(__depth_upscale_vs.data(), __depth_upscale_vs.size(), nullptr, objects.depth_vertex_shader.GetAddressOf()))
                   || FAILED(device->CreatePixelShader(__depth_upscale.data(), __depth_upscale.size(), nullptr, objects.depth_pixel_shader.GetAddressOf()))
                   || FAILED(device->CreateDepthStencilState(&depth_desc, objects.depth_state.GetAddressOf()))
                   || FAILED(device->CreateRasterizerState(&rasterizer_desc, objects.rasterizer.GetAddressOf()));
  if (!objects.failed) {
    ComPtr<ID3D11DeviceContext> context;
    device->GetImmediateContext(context.GetAddressOf());
    constexpr std::array<float, 4> ONE = {1.f, 1.f, 1.f, 1.f};
    context->ClearUnorderedAccessViewFloat(objects.exposure_uav.Get(), ONE.data());
  }
  if (objects.failed) renodx::utils::log::i("[Warhammer III] DLSS: its shaders could not be made.");
  return !objects.failed;
}

inline ComPtr<ID3D11Texture2D> TextureOf(ID3D11View* view) {
  ComPtr<ID3D11Resource> resource;
  ComPtr<ID3D11Texture2D> texture;
  if (view != nullptr) view->GetResource(resource.GetAddressOf());
  if (resource) resource.As(&texture);
  return texture;
}

// The guides from these views (state.mutex held), on the addon's own context state.
inline void DispatchGuides(ID3D11DeviceContext* native, ID3D11DeviceContext1* context1, const std::array<ID3D11ShaderResourceView*, 3>& gbuffer, ID3D11Buffer* camera) {
  auto& bridge = twattila::dlaa_bridge::bridge;
  twattila::dlaa_bridge::BeforeSharedWrites(native);
  talesofarise::dlss::ContextStateScope scope(context1, state.objects.private_state.Get());
  const std::array<float, 4> shader_settings = {state.guides_rule, state.settings.water_roughness, 0.f, 0.f};
  context1->UpdateSubresource(state.objects.shader_settings.Get(), 0, nullptr, shader_settings.data(), 0, 0);
  const std::array<ID3D11UnorderedAccessView*, 4> guides = {bridge.diffuse_albedo.uav.Get(), bridge.specular_albedo.uav.Get(),
                                                            bridge.normals.uav.Get(), bridge.roughness.uav.Get()};
  context1->CSSetShader(state.objects.guides.Get(), nullptr, 0);
  context1->CSSetShaderResources(0, static_cast<UINT>(gbuffer.size()), gbuffer.data());
  context1->CSSetUnorderedAccessViews(0, static_cast<UINT>(guides.size()), guides.data(), nullptr);
  const std::array<ID3D11Buffer*, 2> buffers = {camera, state.objects.shader_settings.Get()};
  context1->CSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  // Below 100% only the render size's corner has a picture, and nothing reads the rest.
  const bool scaled = state.scale_proof == ScaleProof::GOOD;
  context1->Dispatch(((scaled ? state.learned_size[0] : bridge.width) + 7) / 8, ((scaled ? state.learned_size[1] : bridge.height) + 7) / 8, 1);
  context1->ClearState();
}

// `display_copy` at `desc`'s size (state.mutex held); false: not made.
inline bool MakeDisplayCopy(D3D11_TEXTURE2D_DESC desc) {
  auto& objects = state.objects;
  D3D11_TEXTURE2D_DESC made = {};
  if (objects.display_copy) objects.display_copy->GetDesc(&made);
  if (made.Width == desc.Width && made.Height == desc.Height) return true;
  objects.display_copy_uav.Reset();
  objects.display_copy.Reset();
  desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
  desc.MiscFlags = 0;
  const D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
  if (FAILED(objects.device->CreateTexture2D(&desc, nullptr, objects.display_copy.GetAddressOf()))
      || FAILED(objects.device->CreateUnorderedAccessView(objects.display_copy.Get(), &uav_desc, objects.display_copy_uav.GetAddressOf()))) {
    objects.display_copy.Reset();
    return false;
  }
  return true;
}

// `copy` for a colour texture of `source`'s kind (state.mutex held); false: not made.
inline bool MakeRrColorCopy(const D3D11_TEXTURE2D_DESC& source, bool render_target, RrColorCopy* copy) {
  D3D11_TEXTURE2D_DESC made = {};
  if (copy->texture) copy->texture->GetDesc(&made);
  if (made.Width == source.Width && made.Height == source.Height && made.Format == source.Format) return true;
  *copy = {};
  D3D11_TEXTURE2D_DESC desc = source;
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (render_target ? D3D11_BIND_RENDER_TARGET : 0u);
  desc.MiscFlags = 0;
  const D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                    .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                    .Texture2D = {.MipLevels = 1}};
  const D3D11_RENDER_TARGET_VIEW_DESC rtv_desc = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
  auto* device = state.objects.device.Get();
  if (FAILED(device->CreateTexture2D(&desc, nullptr, copy->texture.GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(copy->texture.Get(), &srv_desc, copy->srv.GetAddressOf()))
      || (render_target && FAILED(device->CreateRenderTargetView(copy->texture.Get(), &rtv_desc, copy->rtv.GetAddressOf())))) {
    *copy = {};
    return false;
  }
  return true;
}

// The display-size stretches of the frame's depth and flags, before the upscaler runs (state.mutex held).
inline bool MakeWholeStretches(UINT width, UINT height) {
  auto& whole = state.objects.whole;
  auto* device = state.objects.device.Get();
  D3D11_TEXTURE2D_DESC made = {};
  if (whole.flags_uav) whole.flags->GetDesc(&made);
  if (made.Width == width && made.Height == height) return true;
  whole.flags_uav.Reset();
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  D3D11_TEXTURE2D_DESC flags_desc = desc;
  flags_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  flags_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
  const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  D3D11_DEPTH_STENCIL_VIEW_DESC view_desc = target_desc;
  view_desc.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;
  const D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, whole.depth.ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateDepthStencilView(whole.depth.Get(), &target_desc, whole.depth_target.ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateDepthStencilView(whole.depth.Get(), &view_desc, whole.depth_view.ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateShaderResourceView(whole.depth.Get(), &srv_desc, whole.depth_srv.ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateTexture2D(&flags_desc, nullptr, whole.flags.ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateShaderResourceView(whole.flags.Get(), nullptr, whole.flags_srv.ReleaseAndGetAddressOf()))
         && SUCCEEDED(device->CreateUnorderedAccessView(whole.flags.Get(), nullptr, whole.flags_uav.GetAddressOf()));
}

// The frame's textures from the TAA's bindings (state.mutex held): nothing may fail once the game's passes count on them. False: the
// frame stays the game's.
inline bool MakeWholePicture(ID3D11DeviceContext* native, const ComPtr<ID3D11Texture2D>& picture, ID3D11View* depth, ID3D11View* history) {
  auto& whole = state.objects.whole;
  auto* device = state.objects.device.Get();
  std::array<ID3D11UnorderedAccessView*, 3> outputs = {};
  native->CSGetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data());
  const auto flags = TextureOf(outputs[0]);
  const auto resolved_depth = TextureOf(outputs[2]);
  for (auto* view : outputs) {
    if (view != nullptr) view->Release();
  }
  whole.picture = picture;
  whole.game_depth = TextureOf(depth);
  whole.history = TextureOf(history);
  if (!flags || !resolved_depth || !whole.game_depth) return false;
  const auto view_of = [&](const ComPtr<ID3D11Texture2D>& texture, DXGI_FORMAT format, ComPtr<ID3D11Texture2D>* kept, ComPtr<ID3D11ShaderResourceView>* view) {
    if (texture == *kept) return true;
    const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    *kept = SUCCEEDED(device->CreateShaderResourceView(texture.Get(), &desc, view->ReleaseAndGetAddressOf())) ? texture : nullptr;
    return *kept != nullptr;
  };
  if (!view_of(flags, DXGI_FORMAT_R8G8B8A8_UNORM, &whole.game_flags, &whole.game_flags_srv)
      || !view_of(resolved_depth, DXGI_FORMAT_R32_FLOAT, &whole.game_resolved_depth, &whole.game_resolved_depth_srv)) {
    return false;
  }
  return true;
}

// `scene` (its view `scene_srv`), and everything in front of the depth of field for `render` pixels of `output` (state.mutex held).
inline bool MakeBeforeDof(const ComPtr<ID3D11Texture2D>& scene, ID3D11ShaderResourceView* scene_srv, const std::array<UINT, 2>& render, const std::array<UINT, 2>& output) {
  auto& own = state.objects.before_dof;
  auto* device = state.objects.device.Get();
  if (!own.keep_constants) {
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
                                             .AddressU = D3D11_TEXTURE_ADDRESS_BORDER,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_BORDER,
                                             .AddressW = D3D11_TEXTURE_ADDRESS_BORDER,
                                             .MaxLOD = D3D11_FLOAT32_MAX};
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateComputeShader(__dof_layers.data(), __dof_layers.size(), nullptr, own.layers_shader.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateComputeShader(__dof_keep.data(), __dof_keep.size(), nullptr, own.keep_shader.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateComputeShader(__dof_background.data(), __dof_background.size(), nullptr, own.background_shader.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateSamplerState(&sampler_desc, own.border_sampler.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateBuffer(&constants_desc, nullptr, own.keep_constants.GetAddressOf()))) {
      return false;
    }
  }
  if (own.scene != scene) {
    const D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
    own.scene.Reset();
    if (FAILED(device->CreateUnorderedAccessView(scene.Get(), &desc, own.scene_uav.ReleaseAndGetAddressOf()))) return false;
    own.scene = scene;
  }
  own.scene_srv = scene_srv;
  if (own.render_size == render && own.output_size == output) return true;
  const auto make = [&](const std::array<UINT, 2>& size, BeforeDof::Texture* texture) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = size[0], .Height = size[1], .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    *texture = {};
    return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture->texture.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(texture->texture.Get(), nullptr, texture->srv.GetAddressOf()))
           && SUCCEEDED(device->CreateUnorderedAccessView(texture->texture.Get(), nullptr, texture->uav.GetAddressOf()));
  };
  own.render_size = {};
  own.kept_frame = UINT64_MAX;
  own.corner = {};
  // The layers and the corner end at the render size: outside them every read is 0, as at Donut's and the TAA's own textures.
  if (!make(render, &own.layers) || !make(output, &own.kept[0]) || !make(output, &own.kept[1]) || (render != output && !make(render, &own.corner))) return false;
  own.render_size = render;
  own.output_size = output;
  return true;
}

// The upscaler's result (or, behind the depth of field, the scene's target) into the TAA's output, its alpha kept, by the shader settings
// uploaded last (the addon's context state).
inline void WriteOutput(ID3D11DeviceContext1* context1, ID3D11ShaderResourceView* result, ID3D11UnorderedAccessView* destination, UINT width, UINT height) {
  context1->CSSetShader(state.objects.output.Get(), nullptr, 0);
  context1->CSSetShaderResources(0, 1, &result);
  context1->CSSetUnorderedAccessViews(0, 1, &destination, nullptr);
  context1->CSSetConstantBuffers(0, 1, state.objects.shader_settings.GetAddressOf());
  context1->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  context1->ClearState();
}

// Below 100%, behind the TAA's pass (state.mutex held, the addon's context state): its own result `output` into the next frame's history,
// before a whole picture is in it.
inline void KeepTaaHistory(ID3D11DeviceContext1* context1, ID3D11Texture2D* output, UINT render_width, UINT render_height, const D3D11_TEXTURE2D_DESC& output_desc) {
  const auto& whole = state.objects.whole;
  if (!whole.history) return;
  // The part its groups of 8 wrote alone, for beside it lies the last upscaled picture.
  const D3D11_BOX part = {.right = std::min((render_width + 7) & ~7u, output_desc.Width), .bottom = std::min((render_height + 7) & ~7u, output_desc.Height), .back = 1};
  context1->CopySubresourceRegion(whole.history.Get(), 0, 0, 0, 0, output, 0, &part);
}

// The TAA's flags and depth over the display's size (state.mutex held, the addon's context state).
inline void StretchFlagsAndDepth(ID3D11DeviceContext1* context1, UINT render_width, UINT render_height, const D3D11_TEXTURE2D_DESC& output_desc) {
  auto& whole = state.objects.whole;
  const std::array<float, 4> share = {static_cast<float>(render_width) / static_cast<float>(output_desc.Width),
                                      static_cast<float>(render_height) / static_cast<float>(output_desc.Height), 0.f, 0.f};
  context1->UpdateSubresource(state.objects.shader_settings.Get(), 0, nullptr, share.data(), 0, 0);
  context1->CSSetShader(state.objects.flags_stretch.Get(), nullptr, 0);
  context1->CSSetShaderResources(0, 1, whole.game_flags_srv.GetAddressOf());
  context1->CSSetUnorderedAccessViews(0, 1, whole.flags_uav.GetAddressOf(), nullptr);
  context1->CSSetConstantBuffers(0, 1, state.objects.shader_settings.GetAddressOf());
  context1->Dispatch((output_desc.Width + 7) / 8, (output_desc.Height + 7) / 8, 1);
  // The resolved depth has no jitter in it, as the markers drawn against it.
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(output_desc.Width), .Height = static_cast<float>(output_desc.Height), .MaxDepth = 1.f};
  context1->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context1->VSSetShader(state.objects.depth_vertex_shader.Get(), nullptr, 0);
  context1->PSSetShader(state.objects.depth_pixel_shader.Get(), nullptr, 0);
  context1->PSSetShaderResources(0, 1, whole.game_resolved_depth_srv.GetAddressOf());
  context1->PSSetConstantBuffers(0, 1, state.objects.shader_settings.GetAddressOf());
  context1->OMSetDepthStencilState(state.objects.depth_state.Get(), 0);
  context1->RSSetState(state.objects.rasterizer.Get());
  context1->RSSetViewports(1, &viewport);
  context1->OMSetRenderTargets(0, nullptr, whole.depth_target.Get());
  context1->Draw(3, 0);
  context1->ClearState();
}

// Whether the upscaler takes the tone mapper's exposure (Objects::exposure), with every evaluation: before the tone mapper XeSS, and
// DLSS's preset K [NV: DLSS Programming Guide 310.9.16 3.9: J and K read it, "Preset L always uses AutoExposure"; DLSS-RR
// Integration Guide 3.7: Ray Reconstruction ignores it].
inline bool ReadsSceneExposure(float render_scale) {
  const auto& settings = state.settings;
  return settings.method == twattila::anti_aliasing::Method::XESS
         || (settings.method == twattila::anti_aliasing::Method::DLAA
             && (!settings.ray_reconstruction || twattila::dlaa_bridge::bridge.rr_refused)
             && twattila::upscaler_feed::NamedPreset(settings.dlaa_preset, render_scale) == twattila::upscaler_feed::PRESET_K);
}

// FSR Reactive Particles with FSR: its reactive mask asks for the colour before the particles (not after the tone mapper).
inline bool FsrReactive() {
  return fsr_reactive_row != 0.f && state.settings.method == twattila::anti_aliasing::Method::FSR;
}

// Whether this frame's upscaler runs after the tone mapper (state.mutex held).
inline bool AfterToneMap() {
  return state.scale_proof == ScaleProof::GOOD && !state.settings.before_tone_map;
}

// Whether a colour texture is the main view's, as Ray Reconstruction's inputs (and FSR's reactive mask) need: with the upscaler before
// the tone mapper, or with `after_tone_map` at either place (state.mutex held).
inline bool IsRrColor(const D3D11_TEXTURE2D_DESC& desc, bool after_tone_map) {
  const auto& bridge = twattila::dlaa_bridge::bridge;
  const bool reconstruction = state.settings.ray_reconstruction && bridge.guides && state.guides_frame == state.frame;
  const bool fsr_reactive = FsrReactive() && !AfterToneMap();
  return (reconstruction || fsr_reactive) && state.objects.device && (after_tone_map || !AfterToneMap())
         && desc.Width == bridge.width && desc.Height == bridge.height && desc.SampleDesc.Count == 1
         && desc.MipLevels == 1 && (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT || desc.Format == DXGI_FORMAT_R16G16B16A16_TYPELESS);
}

// Whether this frame's evaluation is Ray Reconstruction's (its guides written).
inline bool Reconstructs() {
  return state.settings.ray_reconstruction && state.guides_frame == state.frame && twattila::dlaa_bridge::bridge.guides;
}

// The colour's square root for the upscaler (the shared rule, upscaler_feed.hpp SquareRootFeed): only after the tone mapper with DLSS
// Input's Square Root, for L, M and Ray Reconstruction; else the light as it is [NV: DLSS Programming Guide 310.9.16 3.1.2].
inline bool SquareRootInput(bool after_tone_map, bool reconstruct, float render_scale) {
  return twattila::upscaler_feed::SquareRootFeed(
      (after_tone_map ? twattila::upscaler_feed::ColorStage::TONE_MAPPED : twattila::upscaler_feed::ColorStage::SCENE_LINEAR),
      twattila::upscaler_feed::NamedPreset(state.settings.dlaa_preset, render_scale), reconstruct,
      state.settings.method == twattila::anti_aliasing::Method::DLAA, state.settings.tone_mapped_root);
}

// The inputs written (their top-left `width` x `height`) through the upscaler (state.mutex held, the addon's context state), the
// camera `c` as uploaded.
inline bool EvaluateInputs(ID3D11DeviceContext* context, UINT width, UINT height, const std::array<float, 2>& jitter, bool reset, bool reconstruct, const float* c,
                           uint32_t rr_extra_written = 0u, bool exposure_texture = false) {
  const bool nvidia_model = state.settings.method == twattila::anti_aliasing::Method::DLAA;
  // Ray Reconstruction (its guides written this frame): view = inverse projection x view-projection (the camera's
  // registers act on column vectors), given NVIDIA as row-vector matrices (their transposes). FSR and XeSS: the
  // projection alone (its z row and c7.y hold near, far and the field of view; the jitter is in its column 2).
  twattila::dlaa_bridge::RayReconstruction reconstruction = {.preset = state.settings.ray_reconstruction_preset};
  if (reconstruct || !nvidia_model) {
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) {
        float sum = 0.f;
        for (size_t k = 0; k < 4; ++k) sum += c[INVERSE_PROJECTION + (row * 4) + k] * c[VIEW_PROJECTION + (k * 4) + column];
        reconstruction.world_to_view[(column * 4) + row] = sum;
        reconstruction.view_to_clip[(column * 4) + row] = c[PROJECTION + (row * 4) + column];
      }
    }
  }
  return twattila::dlaa_bridge::Evaluate(context, width, height, jitter[0], jitter[1], reset, state.settings.dlaa_preset,
                                         reconstruct ? &reconstruction : nullptr, nvidia_model ? nullptr : &reconstruction.view_to_clip,
                                         {.extra_written = rr_extra_written, .fsr_sharpness = state.settings.fsr_sharpness, .exposure_texture = exposure_texture});
}

// A size to upscale from, from now on (state.mutex held), for the reason `why`: no frame of the game's TAA for it.
inline void UseProvenSize(const std::array<UINT, 2>& size, float share, std::string_view why = "proven earlier in this run") {
  state.learned_size = size;
  state.learned_share = share;
  state.scene_share = share;
  state.scale_proof = ScaleProof::GOOD;
  state.scale_line = std::format("[Warhammer III] Upscaling below 100%: {}x{} as expected: {}.", size[0], size[1], why);
  state.scale_line_size = size;
  state.scale_line_frame = state.frame;
}

// What the addon's passes read from the next frame on (state.mutex held).
inline void PublishSize() {
  const bool scaled = state.scale_proof == ScaleProof::GOOD;
  twattila::frame_history::render_width.store(scaled ? state.learned_size[0] : 0u, std::memory_order_relaxed);
  twattila::frame_history::render_height.store(scaled ? state.learned_size[1] : 0u, std::memory_order_relaxed);
  twattila::frame_history::effect_share.store((scaled && state.settings.effects_at_output) ? state.learned_share : 1.f, std::memory_order_relaxed);
}

// After an evaluation of `width` x `height` with the camera `c` (state.mutex held).
inline void OnEvaluated(UINT width, UINT height, const std::array<float, 2>& jitter, bool reset, const float* c) {
  state.evaluated_frame = state.frame;
  state.evaluated_size = {width, height};
  // Frame generation's camera has no jitter, the uploaded view-projection does: made again from the view and the projection
  // without its jitter terms (c6.z, c7.z). Near and far as uploaded; depth is forward (the helper's assumption).
  std::array<float, 16> view = {};
  std::array<float, 16> projection = {};
  std::copy_n(c + VIEW, 16, view.begin());
  std::copy_n(c + PROJECTION, 16, projection.begin());
  projection[2] = 0.f;
  projection[6] = 0.f;
  std::array<float, 16> view_projection = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t k = 0; k < 4; ++k) view_projection[(row * 4) + column] += projection[(row * 4) + k] * view[(k * 4) + column];
    }
  }
  if (twattila::frame_generation::Wanted()) {
    state.generation = {
        .width = width,
        .height = height,
        .jitter_x = jitter[0],
        .jitter_y = jitter[1],
        .reset = reset,
        .near_plane = c[NEAR_FAR],
        .far_plane = c[NEAR_FAR + 1],
    };
    twattila::frame_generation::SetCamera(&state.generation, projection, view, view_projection,
                                           (reset ? view_projection : state.previous_view_projection), {c[0], c[1], c[2]});
    state.generation_frame = state.frame;
  }
  state.previous_view_projection = view_projection;
}

// Once a frame with the main view's camera (state.mutex held): whether it jumped from the last frame's (a minimap click, a unit card, a
// settlement list), told before any pass that keeps a history runs: Attila's NoteCamera (twattila/anti_aliasing.hpp:1041) on this
// game's camera [NV: DLSS Programming Guide 310.9.16 3.13, DLSS-RR Integration Guide 3.8: InReset on the first frame after].
inline void NoteCamera() {
  using namespace twattila::camera_cut;
  if (!state.camera_seen || state.cut_frame == state.frame) return;
  const auto now = std::chrono::steady_clock::now();
  const float seconds = std::chrono::duration<float>(now - state.cut_time).count();
  const float* c = state.camera.data();
  Pose pose = {.position = {c[0], c[1], c[2]}};
  for (size_t row = 0; row < 3; ++row) {
    pose.axes[row] = {c[VIEW + (row * 4)], c[VIEW + (row * 4) + 1], c[VIEW + (row * 4) + 2]};
  }
  Measure measure = {};
  if (state.cut_frame + 1 != state.frame || seconds <= 0.f) {
    state.cut_tracker = {};
  } else {
    measure = Test(state.cut_pose, pose, seconds, move_limit.load(std::memory_order_relaxed), &state.cut_tracker);
    if (twattila::frame_trace::Tracing()) {
      twattila::frame_trace::Mark(std::format("camera: moved {:.3f}, turned {:.3f} degrees, cut {}", measure.move, measure.turn_degrees, (measure.cut ? "yes" : "no")));
    }
    if (measure.cut && (!state.cut_logged || state.log_details)) {
      state.cut_logged = true;
      renodx::utils::log::i(std::format("[Warhammer III] A camera cut (moved {:.1f} m, turned {:.1f} degrees): the upscaler's, frame generation's and the addon's own history start again there.",
                                        measure.move * twattila::dlaa_bridge::bridge.metres_per_unit, measure.turn_degrees));
    }
  }
  frame_cut.store(measure.cut, std::memory_order_relaxed);
  state.cut_frame = state.frame;
  state.cut_pose = pose;
  state.cut_time = now;
}

// After the game's TAA resolve: its inputs through DLSS, the result into its output (true). After the tone mapper: see the
// namespace's comment. `before_dof`: at the depth of field's first pass (OnDepthOfFieldSplit has tested the place), the result into the
// scene's target, and what the blurs need of the depth into BeforeDof::kept. State.mutex held.
inline bool Resolve(ID3D11DeviceContext* native, bool before_dof) {
  std::array<ID3D11ShaderResourceView*, 7> inputs = {};
  ComPtr<ID3D11UnorderedAccessView> target;
  struct {
    ComPtr<ID3D11ShaderResourceView> other_depth;
    std::array<talesofarise::dlss::ConstantBinding, 2> constants;
    ComPtr<ID3D11UnorderedAccessView> focus;
  } split;
  if (before_dof) {
    // The same pictures in the TAA's slots.
    auto& own = state.objects.before_dof;
    native->CSGetShaderResources(0, 1, inputs.data());
    native->CSGetShaderResources(2, 1, split.other_depth.GetAddressOf());
    native->CSGetShaderResources(3, 1, &inputs[4]);
    native->CSGetUnorderedAccessViews(0, 1, split.focus.GetAddressOf());
    own.velocity.srv.CopyTo(&inputs[2]);
    if (own.moment_frame == state.frame && own.last_moment && !state.dof_moments_differ) {
      own.moment.CopyTo(&inputs[1]);
      own.last_moment.CopyTo(&inputs[6]);
    }
  } else {
    native->CSGetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
    native->CSGetUnorderedAccessViews(1, 1, target.GetAddressOf());
  }
  const auto release = [&] {
    for (auto* view : inputs) {
      if (view != nullptr) view->Release();
    }
  };
  const auto color = TextureOf(inputs[4]);
  const auto output = (before_dof ? color : TextureOf(target.Get()));
  if (inputs[0] == nullptr || inputs[2] == nullptr || !color || !output) {
    release();
    return false;
  }
  D3D11_TEXTURE2D_DESC color_desc = {};
  D3D11_TEXTURE2D_DESC output_desc = {};
  color->GetDesc(&color_desc);
  output->GetDesc(&output_desc);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11DeviceContext1> context1;
  const auto method = state.settings.method;
  // An upscaler on, at the frame's first TAA pass: the size it worked at, from the buffer it reads. A new size is only learned here,
  // the upscaler from the next frame; after the tone mapper that one's draw checks it first.
  const ScaleChoice scale = [&]() -> ScaleChoice {
    if (!state.below_100) return ScaleChoice::WHOLE;
    // Later passes are other views': what the first chose at 100%, else the game's.
    if (state.scale_frame == state.frame) return (state.scale_choice == ScaleChoice::WHOLE) ? ScaleChoice::WHOLE : ScaleChoice::STOCK;
    state.scale_frame = state.frame;
    ComPtr<ID3D11Buffer> camera;
    native->CSGetConstantBuffers(0, 1, camera.GetAddressOf());
    state.scale_camera = reinterpret_cast<uint64_t>(camera.Get());
    const auto found = state.uploaded_sizes.find(state.scale_camera);
    if (found == state.uploaded_sizes.end()) {
      // Nothing to learn from. With the main view's camera seen it is 100%.
      if (!state.camera_seen) {
        state.scale_refused_frame = state.frame;
      } else {
        state.scene_share = 1.f;
      }
      state.scale_choice = (state.camera_seen ? ScaleChoice::WHOLE : ScaleChoice::STOCK);
      return state.scale_choice;
    }
    const auto& [screen, viewport, origin] = found->second;
    if (viewport == screen) {
      state.scale_proof = ScaleProof::NONE;
      state.learned_size = {};
      state.learned_share = 1.f;
      state.scene_share = 1.f;
      state.scale_choice = ScaleChoice::WHOLE;
      return state.scale_choice;
    }
    if (const std::array<UINT, 2> size = {static_cast<UINT>(viewport[0]), static_cast<UINT>(viewport[1])}; size != state.learned_size) {
      const float share = viewport[0] / screen[0];
      const bool expected = screen[0] == static_cast<float>(output_desc.Width) && screen[1] == static_cast<float>(output_desc.Height)
                            && origin[0] == 0.f && origin[1] == 0.f
                            && viewport[0] > 0.f && viewport[1] > 0.f && viewport[0] <= screen[0] && viewport[1] <= screen[1]
                            && viewport[0] == std::floor(viewport[0]) && viewport[1] == std::floor(viewport[1]);
      if (expected && state.settings.before_tone_map) {
        UseProvenSize(size, share, "the TAA's camera names it");
      } else if (expected && std::ranges::find(state.good_sizes, size) != state.good_sizes.end()) {
        UseProvenSize(size, share);
      } else {
        state.learned_size = size;
        state.learned_share = share;
        state.scene_share = share;
        state.scale_proof = (expected ? ScaleProof::WAITING : ScaleProof::REFUSED);
      }
      if (!expected) {
        renodx::utils::log::i(std::format("[Warhammer III] Upscaling below 100%: refused: the TAA's camera has screen {}x{}, viewport {}x{}, origin {} {}, its output is {}x{}.",
                                          screen[0], screen[1], viewport[0], viewport[1], origin[0], origin[1], output_desc.Width, output_desc.Height));
      }
    }
    if (state.scale_proof == ScaleProof::REFUSED) state.scale_refused_frame = state.frame;
    state.scale_choice = ((state.scale_proof == ScaleProof::GOOD) ? ScaleChoice::SCALED : ScaleChoice::STOCK);
    return state.scale_choice;
  }();
  // No camera: a scale that just changed, the next frame's.
  if (scale == ScaleChoice::STOCK || (state.below_100 && !state.camera_seen)) {
    release();
    return false;
  }
  const bool scaled = scale == ScaleChoice::SCALED;
  const bool after = scaled && !state.settings.before_tone_map;  // the upscaler after the tone mapper
  if (!state.camera_seen) {
    state.no_camera_frame = state.frame;
    if (!state.no_camera_logged) {
      state.no_camera_logged = true;
      renodx::utils::log::i(std::format("[Warhammer III] Upscaling: the game's TAA ran without the main view's camera (colour {}x{}, "
                                        "output {}x{}): its Resolution Scale below 100%? The game's TAA stays.",
                                        color_desc.Width, color_desc.Height, output_desc.Width, output_desc.Height));
    }
    release();
    return false;
  }
  // The optional inputs' memory only with their rows on. The particle layer leaves the colour without particles: a colour
  // before them would say nothing.
  uint32_t rr_extra = 0u;
  if (state.settings.ray_reconstruction) {
    using namespace twattila::dlaa_bridge;
    if (rr_particle_layer_row != 0.f) rr_extra |= 1u << RR_EXTRA_PARTICLE_LAYER;
    if (rr_color_before_row != 0.f && rr_particle_layer_row == 0.f) rr_extra |= 1u << RR_EXTRA_COLOR_BEFORE;
    // In front of the depth of field nothing is blurred yet and the guide is not written [NV: DLSS-RR Integration Guide 310.9.16 3.4.13]; it stays
    // asked for: without its bit Prepare would make everything shared with the helper again at each change of the place.
    if (rr_dof_guide_row != 0.f && !after) {
      rr_extra |= 1u << RR_EXTRA_DOF_GUIDE;
    }
  }
  // FSR's reactive mask: the colour before the particles (after the tone mapper it would need rr_extra_scaled's path).
  if (FsrReactive() && !after) {
    rr_extra |= 1u << twattila::dlaa_bridge::RR_EXTRA_COLOR_BEFORE;
  }
  // After the tone mapper either particle row reads both copies (rr_extra_scaled).
  constexpr uint32_t PARTICLE_ROWS = (1u << twattila::dlaa_bridge::RR_EXTRA_PARTICLE_LAYER) | (1u << twattila::dlaa_bridge::RR_EXTRA_COLOR_BEFORE);
  const bool both_copies = after && (rr_extra & PARTICLE_ROWS) != 0u;
  if ((rr_extra & (1u << twattila::dlaa_bridge::RR_EXTRA_PARTICLE_LAYER)) == 0u && !both_copies) state.objects.rr_particles = {};
  if ((rr_extra & (1u << twattila::dlaa_bridge::RR_EXTRA_COLOR_BEFORE)) == 0u && !both_copies) state.objects.rr_before_particles = {};
  if (before_dof || (rr_extra & (1u << twattila::dlaa_bridge::RR_EXTRA_DOF_GUIDE)) == 0u) state.objects.rr_before_dof = {};
  if (before_dof) state.dof_tried_frame = state.frame;
  const bool scene_exposure = !after && ReadsSceneExposure(scaled ? state.learned_share : 1.f);
  if (!Create(device.Get()) || FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))
      || !twattila::dlaa_bridge::Prepare(device.Get(), output_desc.Width, output_desc.Height,
                                         state.settings.ray_reconstruction || state.settings.ray_traced_guides,
                                         state.settings.ray_tracing, twattila::frame_generation::Format(), state.settings.ray_traced_reflections,
                                         twattila::anti_aliasing::UpscalerOf(method),
                                         state.settings.frame_backend, rr_extra,
                                         state.settings.ray_reconstruction && state.settings.reflection_distance_hint,
                                         {.exposure_texture = scene_exposure})) {
    release();
    return false;
  }
  auto& bridge = twattila::dlaa_bridge::bridge;
  // Until the helper is up the game's TAA and upscale stay whole. The finish's texture first: nothing may leave the picture half done.
  if (after && (bridge.shared == nullptr || bridge.shared->ready == 0
                 || !MakeDisplayCopy({.Width = output_desc.Width, .Height = output_desc.Height, .MipLevels = 1, .ArraySize = 1,
                                      .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT}))) {
    release();
    return false;
  }
  const UINT render_width = (scaled ? state.learned_size[0] : color_desc.Width);
  const UINT render_height = (scaled ? state.learned_size[1] : color_desc.Height);
  if (scaled && !after && !MakeWholeStretches(output_desc.Width, output_desc.Height)) {
    release();
    return false;
  }
  if (before_dof) {
    context1->CSGetConstantBuffers1(0, 1, split.constants[0].buffer.GetAddressOf(), &split.constants[0].first, &split.constants[0].count);
    context1->CSGetConstantBuffers1(1, 1, split.constants[1].buffer.GetAddressOf(), &split.constants[1].first, &split.constants[1].count);
    if (!MakeBeforeDof(color, inputs[4], {render_width, render_height}, {output_desc.Width, output_desc.Height})) {
      // This frame's TAA is the place after all.
      state.dof_failed = true;
      state.dof_tried_frame = UINT64_MAX;
      state.scale_frame = UINT64_MAX;
      renodx::utils::log::w("[Warhammer III] DLSS Before Depth of Field: its textures could not be made. The upscaler stays behind the depth of field until the row is set again.");
      release();
      return false;
    }
    target = state.objects.before_dof.scene_uav;
  } else if (scaled && !after && !MakeWholePicture(native, output, inputs[0], inputs[3])) {
    release();
    return false;
  }
  // The game's jitter (clip space, y up) in render pixels as it moves the picture (y down).
  const float* c = state.camera.data();
  const std::array<float, 2> jitter = {c[CAMERA_JITTER] * 0.5f * static_cast<float>(render_width),
                                       -c[CAMERA_JITTER + 1] * 0.5f * static_cast<float>(render_height)};
  // Mostly done at the sun light draw (WriteGuides); here for a view without one.
  NoteCamera();
  // A new size starts the upscaler again: its history is gone. A camera cut the same.
  // Another place in the frame too: its history holds another picture.
  const bool reset = state.evaluated_frame + 1 != state.frame || state.evaluated_size != std::array<UINT, 2>{render_width, render_height}
                     || state.evaluated_before_dof != before_dof
                     || twattila::camera_cut::frame_cut.load(std::memory_order_relaxed);
  if (state.log_details) {
    if (const std::array<UINT, 2> size = {render_width, render_height}; state.jitter_size != size) {
      state.jitter_size = size;
      state.jitter_samples.clear();
    }
    if (state.jitter_samples.size() < 64) {
      state.jitter_samples.push_back(jitter);
      if (state.jitter_samples.size() == 64) {
        auto phases = state.jitter_samples;
        std::ranges::sort(phases);
        std::array<float, 2> low = phases.front();
        std::array<float, 2> high = phases.front();
        std::array<float, 2> mean = {};
        for (const auto& phase : state.jitter_samples) {
          for (const int axis : {0, 1}) {
            low[axis] = std::min(low[axis], phase[axis]);
            high[axis] = std::max(high[axis], phase[axis]);
            mean[axis] += std::abs(phase[axis]) / 64.f;
          }
        }
        const auto distinct = std::ranges::distance(phases.begin(), std::ranges::unique(phases).begin());
        const auto& sample = state.jitter_samples;
        renodx::utils::log::i(std::format("[Warhammer III] Jitter at {}x{}, render pixels, 64 frames: {} phases, x {:.3f} to {:.3f} (mean size {:.3f}), y {:.3f} to {:.3f} (mean size {:.3f}), "
                                          "the first {:.3f} {:.3f}, {:.3f} {:.3f}, {:.3f} {:.3f}, {:.3f} {:.3f}.",
                                          render_width, render_height, distinct, low[0], high[0], mean[0], low[1], high[1], mean[1],
                                          sample[0][0], sample[0][1], sample[1][0], sample[1][1], sample[2][0], sample[2][1], sample[3][0], sample[3][1]));
      }
    }
  }
  if (!state.logged && (c[CAMERA_JITTER] != 0.f || c[CAMERA_JITTER + 1] != 0.f)) {
    state.logged = true;
    D3D11_TEXTURE2D_DESC depth_desc = {};
    if (const auto depth = TextureOf(inputs[0])) depth->GetDesc(&depth_desc);
    renodx::utils::log::i(std::format("[Warhammer III] Upscaling: {}x{} -> {}x{} (colour format {}, output {}, depth {}x{}), the "
                                      "camera's screen {}x{} and viewport {}x{}, the game's jitter {:.5f} {:.5f}, its "
                                      "projection's {:.5f} {:.5f}",
                                      render_width, render_height, output_desc.Width, output_desc.Height,
                                      static_cast<int>(color_desc.Format), static_cast<int>(output_desc.Format),
                                      depth_desc.Width, depth_desc.Height, c[SCREEN_SIZE], c[SCREEN_SIZE + 1], c[VIEWPORT],
                                      c[VIEWPORT + 1], c[CAMERA_JITTER], c[CAMERA_JITTER + 1], c[PROJECTION + 2], c[PROJECTION + 6]));
  }
  bool evaluated = false;
  twattila::dlaa_bridge::BeforeSharedWrites(native);
  {
    talesofarise::dlss::ContextStateScope scope(context1.Get(), state.objects.private_state.Get());
    const bool reconstruct = Reconstructs();
    const bool square_root = !after && SquareRootInput(false, reconstruct, (scaled ? state.learned_share : 1.f));
    const std::array<float, 4> shader_settings = {square_root ? 1.f : 0.f, 0.f, static_cast<float>(render_width), static_cast<float>(render_height)};
    context1->UpdateSubresource(state.objects.shader_settings.Get(), 0, nullptr, shader_settings.data(), 0, 0);
    // A colour fed another way than last frame starts the upscaler's history again: it holds the old one.
    const bool new_encoding = !after && twattila::dlaa_bridge::bridge.color_square_root != square_root;
    if (!after) twattila::dlaa_bridge::bridge.color_square_root = square_root;
    // t1 and t6: the particles' zeroth moment, this frame's and last (the game's TAA reads them too).
    const std::array<ID3D11ShaderResourceView*, 5> sources = {inputs[0], inputs[2], inputs[4], (particle_smear_row != 0.f ? inputs[1] : nullptr),
                                                              (particle_smear_row != 0.f ? inputs[6] : nullptr)};
    const std::array<ID3D11UnorderedAccessView*, 3> destinations = {(after ? target.Get() : bridge.color.uav.Get()), bridge.depth.uav.Get(), bridge.motion.uav.Get()};
    context1->CSSetShader((after ? state.objects.scaled_inputs.Get() : state.objects.inputs.Get()), nullptr, 0);
    context1->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
    context1->CSSetUnorderedAccessViews(0, static_cast<UINT>(destinations.size()), destinations.data(), nullptr);
    context1->CSSetConstantBuffers(0, 1, state.objects.shader_settings.GetAddressOf());
    context1->Dispatch((render_width + 7) / 8, (render_height + 7) / 8, 1);
    context1->ClearState();
    uint32_t rr_extra_written = 0u;
    if ((reconstruct || FsrReactive()) && !after && rr_extra != 0u) {
      using namespace twattila::dlaa_bridge;
      const auto bit_if = [&](RrExtraInput input, bool written) { return (written && (rr_extra & (1u << input)) != 0u) ? (1u << input) : 0u; };
      rr_extra_written = bit_if(RR_EXTRA_PARTICLE_LAYER, state.rr_particles_frame == state.frame)
                         | bit_if(RR_EXTRA_COLOR_BEFORE, state.rr_before_particles_frame == state.frame)
                         | bit_if(RR_EXTRA_DOF_GUIDE, state.rr_before_dof_frame == state.frame);
      const auto uav_of = [&](RrExtraInput input) {
        return (rr_extra_written & (1u << input)) != 0u ? bridge.rr_extra_textures[input].uav.Get() : nullptr;
      };
      const std::array<ID3D11ShaderResourceView*, 4> extra_sources = {
          inputs[4],
          (rr_extra_written & (1u << RR_EXTRA_PARTICLE_LAYER)) != 0u ? state.objects.rr_particles.srv.Get() : nullptr,
          (rr_extra_written & (1u << RR_EXTRA_COLOR_BEFORE)) != 0u ? state.objects.rr_before_particles.srv.Get() : nullptr,
          (rr_extra_written & (1u << RR_EXTRA_DOF_GUIDE)) != 0u ? state.objects.rr_before_dof.srv.Get() : nullptr};
      const std::array<ID3D11UnorderedAccessView*, RR_EXTRA_INPUTS> extra_destinations = {
          uav_of(RR_EXTRA_PARTICLE_LAYER), uav_of(RR_EXTRA_COLOR_BEFORE), uav_of(RR_EXTRA_DOF_GUIDE)};
      if (rr_extra_written != 0u) {
        context1->CSSetShader(state.objects.rr_extra_inputs.Get(), nullptr, 0);
        context1->CSSetShaderResources(0, static_cast<UINT>(extra_sources.size()), extra_sources.data());
        context1->CSSetUnorderedAccessViews(0, static_cast<UINT>(extra_destinations.size()), extra_destinations.data(), nullptr);
        // The colour's square-root flag: they are encoded as the colour.
        context1->CSSetConstantBuffers(0, 1, state.objects.shader_settings.GetAddressOf());
        context1->Dispatch((render_width + 7) / 8, (render_height + 7) / 8, 1);
        context1->ClearState();
      }
      if (state.rr_extra_logged != rr_extra_written) {
        state.rr_extra_logged = rr_extra_written;
        renodx::utils::log::i(std::format("[Warhammer III] {}'s optional inputs written: {:03b} (depth of field, colour before, particle layer).{}",
                                          (reconstruct ? "Ray Reconstruction" : "FSR"), rr_extra_written, ColorBeforeNote()));
      }
    }
    if (!after) {
      // Last frame's exposure of the scene [NV: RTX Remix, rtx_context.cpp:790-830, 1 before the first].
      if (scene_exposure) context1->CopyResource(bridge.dlss_exposure_texture.texture.Get(), state.objects.exposure.Get());
      evaluated = EvaluateInputs(context1.Get(), render_width, render_height, jitter, reset || new_encoding, reconstruct, c, rr_extra_written, scene_exposure);
    }
    if (evaluated && scaled) {
      if (before_dof) {
        // The TAA still reads the render size's picture (OnTaa), and the target gets it back behind it (FinishBeforeDof).
        const D3D11_BOX part = {.right = render_width, .bottom = render_height, .back = 1};
        context1->CopySubresourceRegion(state.objects.before_dof.corner.texture.Get(), 0, 0, 0, 0, output.Get(), 0, &part);
      } else {
        KeepTaaHistory(context1.Get(), output.Get(), render_width, render_height, output_desc);
      }
    }
    if (evaluated) WriteOutput(context1.Get(), bridge.output.srv.Get(), target.Get(), output_desc.Width, output_desc.Height);
    if (evaluated && before_dof) {
      auto& own = state.objects.before_dof;
      context1->CSSetShader(own.layers_shader.Get(), nullptr, 0);
      const std::array<ID3D11ShaderResourceView*, 3> layer_sources = {inputs[0], own.fog_blur.srv.Get(), split.other_depth.Get()};
      context1->CSSetShaderResources(0, static_cast<UINT>(layer_sources.size()), layer_sources.data());
      for (UINT slot = 0; slot < split.constants.size(); ++slot) {
        context1->CSSetConstantBuffers1(slot, 1, split.constants[slot].buffer.GetAddressOf(), &split.constants[slot].first, &split.constants[slot].count);
      }
      const std::array<ID3D11UnorderedAccessView*, 2> layer_targets = {split.focus.Get(), own.layers.uav.Get()};
      context1->CSSetUnorderedAccessViews(0, static_cast<UINT>(layer_targets.size()), layer_targets.data(), nullptr);
      context1->Dispatch((render_width + 7) / 8, (render_height + 7) / 8, 1);
      context1->ClearState();
      const bool no_history = reset || new_encoding || own.kept_frame + 1 != state.frame;
      const std::array<float, 8> keep = {static_cast<float>(render_width), static_cast<float>(render_height), static_cast<float>(output_desc.Width), static_cast<float>(output_desc.Height),
                                         jitter[0], jitter[1], no_history ? 1.f : DOF_NEW_FRAME, 0.f};
      context1->UpdateSubresource(own.keep_constants.Get(), 0, nullptr, keep.data(), 0, 0);
      const auto& history = own.kept[own.kept_now];
      own.kept_now ^= 1u;
      own.kept_frame = state.frame;
      const std::array<ID3D11ShaderResourceView*, 3> keep_sources = {own.layers.srv.Get(), own.velocity.srv.Get(), history.srv.Get()};
      context1->CSSetShader(own.keep_shader.Get(), nullptr, 0);
      context1->CSSetShaderResources(0, static_cast<UINT>(keep_sources.size()), keep_sources.data());
      context1->CSSetSamplers(0, 1, own.border_sampler.GetAddressOf());
      context1->CSSetConstantBuffers(0, 1, own.keep_constants.GetAddressOf());
      context1->CSSetUnorderedAccessViews(0, 1, own.kept[own.kept_now].uav.GetAddressOf(), nullptr);
      context1->Dispatch((output_desc.Width + 15) / 16, (output_desc.Height + 15) / 16, 1);
      context1->ClearState();
    }
    if (evaluated && scaled && !before_dof) {
      StretchFlagsAndDepth(context1.Get(), render_width, render_height, output_desc);
    }
  }
  release();
  if (after) {
    state.scaled_frame = state.frame;
    state.taa_camera = state.camera;
    state.taa_jitter = jitter;
    state.taa_reset = reset;
    state.evaluated_before_dof = false;
    return false;
  }
  if (!evaluated) return false;
  OnEvaluated(render_width, render_height, jitter, reset, c);
  if (state.evaluated_before_dof != before_dof) {
    renodx::utils::log::i("[Warhammer III] The upscaler runs ", (before_dof ? "in front of" : "behind"), " the depth of field from here.");
  }
  state.evaluated_before_dof = before_dof;
  if (before_dof) {
    state.dof_frame = state.frame;
    state.dof_waits = 0;
  } else if (scaled) {
    state.whole_picture_frame = state.frame;
    state.evaluated_output = {output_desc.Width, output_desc.Height};
    state.spilled = true;
    state.objects.whole.camera_named = false;
    whole_picture.store(true, std::memory_order_relaxed);
  }
  return true;
}

// Behind the TAA's pass of a frame whose upscaler ran in front of the depth of field (state.mutex held): the finished picture into the
// TAA's output, and below 100% what Resolve does there with the TAA's own results.
inline void FinishBeforeDof(ID3D11DeviceContext* native) {
  state.dof_finished_frame = state.frame;
  auto& own = state.objects.before_dof;
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  ComPtr<ID3D11ShaderResourceView> depth;
  ComPtr<ID3D11ShaderResourceView> history;
  ComPtr<ID3D11UnorderedAccessView> target;
  native->CSGetShaderResources(0, 1, depth.GetAddressOf());
  native->CSGetShaderResources(3, 1, history.GetAddressOf());
  native->CSGetUnorderedAccessViews(1, 1, target.GetAddressOf());
  const auto output = TextureOf(target.Get());
  const bool scaled = own.render_size != own.output_size;
  const bool whole = output && (!scaled || MakeWholePicture(native, output, depth.Get(), history.Get()));
  if (!whole) {
    state.dof_failed = true;
    renodx::utils::log::w("[Warhammer III] DLSS Before Depth of Field: the TAA's textures have no views. The upscaler stays behind the depth of field until the row is set again.");
  }
  {
    talesofarise::dlss::ContextStateScope scope(context1.Get(), state.objects.private_state.Get());
    if (whole) {
      D3D11_TEXTURE2D_DESC output_desc = {};
      output->GetDesc(&output_desc);
      if (scaled) KeepTaaHistory(context1.Get(), output.Get(), own.render_size[0], own.render_size[1], output_desc);
      // The colour alone, as it is: the next frame's TAA reads its history's alpha for its flags and depth, and the blurs write 1 there.
      constexpr std::array<float, 4> AS_IT_IS = {};
      context1->UpdateSubresource(state.objects.shader_settings.Get(), 0, nullptr, AS_IT_IS.data(), 0, 0);
      WriteOutput(context1.Get(), own.scene_srv.Get(), target.Get(), output_desc.Width, output_desc.Height);
      if (scaled) StretchFlagsAndDepth(context1.Get(), own.render_size[0], own.render_size[1], output_desc);
    }
    if (scaled) {
      // The game never clears the scene's target, and D55E2177 halves it before the next sky is drawn, for what water shows.
      context1->CopySubresourceRegion(own.scene.Get(), 0, 0, 0, 0, own.corner.texture.Get(), 0, nullptr);
      const std::array<LONG, 2> render = {static_cast<LONG>(own.render_size[0]), static_cast<LONG>(own.render_size[1])};
      const std::array<LONG, 2> size = {static_cast<LONG>(own.output_size[0]), static_cast<LONG>(own.output_size[1])};
      const std::array<D3D11_RECT, 2> beside = {{{.left = render[0], .top = 0, .right = size[0], .bottom = size[1]}, {.left = 0, .top = render[1], .right = render[0], .bottom = size[1]}}};
      constexpr std::array<float, 4> BLACK = {};
      context1->ClearView(own.scene_uav.Get(), BLACK.data(), beside.data(), static_cast<UINT>(beside.size()));
    }
  }
  if (!whole || !scaled) return;
  state.whole_picture_frame = state.frame;
  state.evaluated_output = own.output_size;
  state.spilled = true;
  state.objects.whole.camera_named = false;
  whole_picture.store(true, std::memory_order_relaxed);
}

// A frame whose upscaler stays behind the depth of field with the row on (state.mutex held): why, once such frames came DOF_WAIT_FRAMES
// times in a row. A start, a menu or a single odd frame says nothing.
inline void NoteDofWait(std::string_view missing) {
  if (++state.dof_waits != DOF_WAIT_FRAMES) return;
  const auto runs = (state.dof_links.frame == state.frame) ? state.dof_links.runs : decltype(state.dof_links.runs){};
  renodx::utils::log::i(std::format("[Warhammer III] DLSS Before Depth of Field: the upscaler stays behind the depth of field: {} frames without {} (this frame's motion fill, fog, split, background and foreground ran "
                                    "{} {} {} {} {} times, each has to once). The game's depth of field off, or a changed game?",
                                    DOF_WAIT_FRAMES, missing, runs[0], runs[1], runs[2], runs[3], runs[4]));
}

// At the frame's first TAA pass (state.mutex held): whether every pass came once, in order and on the same textures, so that the next
// frame's upscaler may run in front of the depth of field. By itself this leaves out the game's own DLSS (no TAA), its other depth of
// field and anti-aliasing off.
inline void CheckDofLinks(ID3D11DeviceContext* native) {
  const auto& links = state.dof_links;
  if (links.frame != state.frame) {
    NoteDofWait("any of the depth of field's passes");
    return;
  }
  std::array<ComPtr<ID3D11ShaderResourceView>, 7> inputs;
  for (UINT slot = 0; slot < inputs.size(); ++slot) native->CSGetShaderResources(slot, 1, inputs[slot].GetAddressOf());
  ComPtr<ID3D11Buffer> camera;
  native->CSGetConstantBuffers(0, 1, camera.GetAddressOf());
  const auto order = [&](DofPass pass) { return links.order[static_cast<size_t>(pass)]; };
  const std::array<std::pair<std::string_view, bool>, 6> asked = {{
      {"each of its passes once and in order", std::ranges::all_of(links.runs, [](uint32_t runs) { return runs == 1u; })
                                                    && order(DofPass::VELOCITY) < order(DofPass::SPLIT) && order(DofPass::FOG) < order(DofPass::SPLIT)
                                                    && order(DofPass::SPLIT) < order(DofPass::BACKGROUND) && order(DofPass::BACKGROUND) < order(DofPass::FOREGROUND)},
      {"one scene target for the split, the blur and the TAA", links.split_color != nullptr && links.split_color == links.blurred && links.split_color == TextureOf(inputs[4].Get()).Get()},
      {"the TAA's depth at the split", links.split_depth != nullptr && links.split_depth == TextureOf(inputs[0].Get()).Get()},
      {"the TAA's camera at the split", links.split_camera != nullptr && links.split_camera == camera.Get()},
      {"the motion fill's target at the TAA", links.velocity != nullptr && links.velocity == TextureOf(inputs[2].Get()).Get()},
      {"our own two blurs with the fog's blur size", links.fog_blur != nullptr && links.fog_blur == links.second_blurs[0] && links.fog_blur == links.second_blurs[1]},
  }};
  const auto missing = std::ranges::find(asked, false, &std::pair<std::string_view, bool>::second);
  if (missing == asked.end()) {
    state.dof_linked_frame = state.frame;
  } else {
    NoteDofWait(missing->first);
  }
  auto& own = state.objects.before_dof;
  if (own.moment_frame != state.frame || !own.last_moment || state.dof_moments_differ) return;
  if (TextureOf(own.moment.Get()) != TextureOf(inputs[1].Get()) || TextureOf(own.last_moment.Get()) != TextureOf(inputs[6].Get())) {
    state.dof_moments_differ = true;
    renodx::utils::log::i("[Warhammer III] DLSS Before Depth of Field: the TAA reads other particle moments than their composite: Particle Trails Under Upscaling stays off there.");
  }
}

// The textures' LOD bias ends for the frame: what follows is not what the upscaler works on [NV: DLSS Programming Guide 310.9.16 3.5].
inline void EndScene(reshade::api::command_list* cmd_list) {
  scene_over.store(true, std::memory_order_relaxed);
  if (main_view.exchange(false, std::memory_order_relaxed)) {
    twattila::texture_lod_bias::OnBindViewports(cmd_list, 0, 0, nullptr);
  }
}

// The picture's target on `native` for frame generation: bound as the first render target, its size the upscaler's, 16 bits
// (what the swap chain shader takes); else none.
inline ComPtr<ID3D11Texture2D> PictureTarget(ID3D11DeviceContext* native) {
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  auto target = TextureOf(target_view.Get());
  if (!target) return target;
  D3D11_TEXTURE2D_DESC desc = {};
  target->GetDesc(&desc);
  const auto& bridge = twattila::dlaa_bridge::bridge;
  if (desc.Width != bridge.width || desc.Height != bridge.height || desc.SampleDesc.Count != 1
      || (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Format != DXGI_FORMAT_R16G16B16A16_TYPELESS)) {
    return {};
  }
  return target;
}

}  // namespace internal

// At the frame's first sun light draw of the main view (its G-buffer bound: channels 1-3 from `gbuffer_slot`, the camera
// at `camera_slot`, `diffuse_rule` how this sun shader reads it): the guides (Ray Reconstruction's, also ray tracing's paths') into
// the bridge's textures (rr_guides), once a frame.
inline void WriteGuides(ID3D11DeviceContext* native, UINT gbuffer_slot, UINT camera_slot, float diffuse_rule) {
  using internal::state;
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  const std::unique_lock lock(state.mutex);
  // The frame's first pass with a history comes after this draw's hooks.
  internal::NoteCamera();
  auto& bridge = twattila::dlaa_bridge::bridge;
  if (!twattila::anti_aliasing::Upscales(state.settings.method) || !(state.settings.ray_reconstruction || state.settings.ray_traced_guides)
      || state.guides_frame == state.frame || !bridge.guides
      || state.objects.failed || !state.objects.guides) {
    return;
  }
  std::array<ID3D11ShaderResourceView*, 3> gbuffer = {};
  native->PSGetShaderResources(gbuffer_slot, static_cast<UINT>(gbuffer.size()), gbuffer.data());
  ComPtr<ID3D11Buffer> camera;
  native->PSGetConstantBuffers(camera_slot, 1, camera.GetAddressOf());
  D3D11_TEXTURE2D_DESC desc = {};
  if (const auto normal = internal::TextureOf(gbuffer[0])) normal->GetDesc(&desc);
  if (camera && gbuffer[1] != nullptr && gbuffer[2] != nullptr && desc.Width == bridge.width && desc.Height == bridge.height) {
    state.guides_rule = diffuse_rule;
    internal::DispatchGuides(native, context1.Get(), gbuffer, camera.Get());
    state.guides_frame = state.frame;
    if (!state.guides_logged) {
      state.guides_logged = true;
      renodx::utils::log::i("[Warhammer III] First run: the G-buffer guides written.");
    }
  }
  for (auto* view : gbuffer) {
    if (view != nullptr) view->Release();
  }
}

// The guides again with the water in the G-buffer, for the rays that leave from it (rt_core Reflections).
inline void RewriteGuides(ID3D11DeviceContext* native, const std::array<ID3D11ShaderResourceView*, 3>& gbuffer, ID3D11Buffer* camera) {
  using internal::state;
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  const std::unique_lock lock(state.mutex);
  if (state.guides_frame == state.frame) internal::DispatchGuides(native, context1.Get(), gbuffer, camera);
}

// Whether the G-buffer guides were written this frame.
inline bool GuidesWritten() {
  const std::unique_lock lock(internal::state.mutex);
  return internal::state.guides_frame == internal::state.frame;
}

// While a frame is traced: the camera in `buffer` as `pass` has it: near, far, the depth at the near plane (0: forward Z,
// 1: reversed) and what the trace's lines can't show.
inline void MarkCamera(ID3D11DeviceContext* native, ID3D11Buffer* buffer, std::string_view pass) {
  if (buffer == nullptr) return;
  const auto c = twattila::frame_trace::ReadBuffer<float>(native, buffer, 0, internal::CAMERA_BYTES / 4);
  if (c.empty()) return;
  const float near_plane = c[internal::NEAR_FAR];
  twattila::frame_trace::Mark(std::format("{}: camera screen {} {} {} {}, viewport {} {} {} {}, near {} far {}, depth at near {}, jitter {} {}", pass,
                                          c[internal::SCREEN_SIZE], c[internal::SCREEN_SIZE + 1], c[internal::SCREEN_SIZE + 2], c[internal::SCREEN_SIZE + 3],
                                          c[internal::VIEWPORT], c[internal::VIEWPORT + 1], c[internal::VIEWPORT + 2], c[internal::VIEWPORT + 3],
                                          near_plane, c[internal::NEAR_FAR + 1], c[(8 * 4) + 2] + (c[(8 * 4) + 3] / near_plane),
                                          c[internal::CAMERA_JITTER], c[internal::CAMERA_JITTER + 1]));
}

// The tone mapper's on_draw, after aa_target's (`redirected`: it draws into the addon's `width` x `height` texture). Below 100%: a
// frame whose TAA left its colour raw draws at the render size (true: its overscan is not to be used); a new size's first frame
// only has its constants checked. Not as expected: the game's draw and this size refused, its TAA's result back from the next frame.
inline bool OnTonemapDraw(reshade::api::command_list* cmd_list, ID3D11DeviceContext* native, bool redirected, UINT width, UINT height) {
  using internal::state;
  using internal::ScaleProof;
  // The 3D view ends here: the game's samplers back. At 100% what follows may keep this viewport and never bind another.
  internal::EndScene(cmd_list);
  const std::unique_lock lock(state.mutex);
  // Later draws are other views' (portraits): MainViewport.
  if (state.scale_proof == ScaleProof::GOOD) twattila::frame_history::tonemapped.store(true, std::memory_order_relaxed);
  state.tonemap_at_render_size = false;
  const bool checking = state.scale_proof == ScaleProof::WAITING && state.scale_frame == state.frame;
  const bool scaled = state.scaled_frame == state.frame;
  if ((!checking && !scaled) || state.tonemap_frame == state.frame) return false;
  state.tonemap_frame = state.frame;
  const auto refuse = [](const std::string& why) {
    state.scale_proof = ScaleProof::REFUSED;
    state.scale_refused_frame = state.frame;
    renodx::utils::log::i(std::format("[Warhammer III] Upscaling below 100%: refused at {}x{}: {}.", state.learned_size[0], state.learned_size[1], why));
    return false;
  };
  if (!redirected) return refuse("the tone mapper doesn't draw into the addon's texture");
  UINT viewports = 0;
  native->RSGetViewports(&viewports, nullptr);
  if (viewports != 1) return refuse(std::format("{} viewports at the tone mapper", viewports));
  D3D11_VIEWPORT viewport = {};
  native->RSGetViewports(&viewports, &viewport);
  if (viewport.TopLeftX != 0.f || viewport.TopLeftY != 0.f || viewport.Width != static_cast<float>(width) || viewport.Height != static_cast<float>(height)) {
    return refuse(std::format("the tone mapper's viewport is {}x{} at {} {}, its target {}x{}", viewport.Width, viewport.Height, viewport.TopLeftX, viewport.TopLeftY, width, height));
  }
  ComPtr<ID3D11Buffer> camera;
  native->PSGetConstantBuffers(1, 1, camera.GetAddressOf());
  if (!camera) return refuse("the tone mapper has no camera");
  if (scaled) {
    const auto& bridge = twattila::dlaa_bridge::bridge;
    if (bridge.width != width || bridge.height != height) return refuse(std::format("the upscaler's output is {}x{}, the tone mapper's target {}x{}", bridge.width, bridge.height, width, height));
    const auto found = state.uploaded_sizes.find(reinterpret_cast<uint64_t>(camera.Get()));
    if (found != state.uploaded_sizes.end() && found->second.screen != std::array<float, 2>{static_cast<float>(width), static_cast<float>(height)}) {
      return refuse(std::format("the tone mapper's camera has screen {}x{}, its target is {}x{}", found->second.screen[0], found->second.screen[1], width, height));
    }
    state.tonemap_viewport = viewport;
    D3D11_VIEWPORT render_viewport = viewport;
    render_viewport.Width = static_cast<float>(state.learned_size[0]);
    render_viewport.Height = static_cast<float>(state.learned_size[1]);
    native->RSSetViewports(1, &render_viewport);
    state.tonemap_at_render_size = true;
    return true;
  }
  // Once per size: reading them back makes the game wait.
  ComPtr<ID3D11DeviceContext1> context1;
  ComPtr<ID3D11Buffer> hdr_to_screen;
  UINT first_constant = 0;
  UINT constant_count = 0;
  if (FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return refuse("no ID3D11DeviceContext1");
  context1->PSGetConstantBuffers1(4, 1, hdr_to_screen.GetAddressOf(), &first_constant, &constant_count);
  if (!hdr_to_screen || first_constant != 0) return refuse(std::format("the tone mapper's b4 starts at constant {}", first_constant));
  const auto screen = twattila::frame_trace::ReadBuffer<float>(native, camera.Get(), internal::SCREEN_SIZE * 4, 2);
  const auto overscan = twattila::frame_trace::ReadBuffer<float>(native, hdr_to_screen.Get(), internal::OVERSCAN_BYTE, 1);
  if (screen.empty() || overscan.empty()) return refuse("the tone mapper's constants can't be read");
  const std::string values = std::format("target {}x{}, its camera's screen {}x{}, overscan {}, the tone mapper's camera {} the TAA's", width, height, screen[0], screen[1], overscan[0],
                                         (reinterpret_cast<uint64_t>(camera.Get()) == state.scale_camera ? "is" : "isn't"));
  if (screen[0] != static_cast<float>(width) || screen[1] != static_cast<float>(height)) return refuse(values);
  if (std::abs((overscan[0] * static_cast<float>(width)) - static_cast<float>(state.learned_size[0])) > 1.f
      || std::abs((overscan[0] * static_cast<float>(height)) - static_cast<float>(state.learned_size[1])) > 1.f) {
    return refuse(values);
  }
  state.scale_proof = ScaleProof::GOOD;
  if (std::ranges::find(state.good_sizes, state.learned_size) == state.good_sizes.end()) state.good_sizes.push_back(state.learned_size);
  state.scale_line = std::format("[Warhammer III] Upscaling below 100%: {}x{} as expected: {}.", state.learned_size[0], state.learned_size[1], values);
  state.scale_line_size = state.learned_size;
  state.scale_line_frame = state.frame;
  return false;
}

// The tone mapper drew at the render size into `picture` (its on_drawn; its target that texture, still bound): through the upscaler,
// over the whole display. The viewport back first: nothing after it is at the render size. No result: stretched, never only the corner.
// `picture_uav`: the same texture for the finish to write (it reads only the helper's textures); null: through a copy of the display's size.
inline void OnTonemapDrawnAtRenderSize(reshade::api::command_list* cmd_list, ID3D11ShaderResourceView* picture, ID3D11UnorderedAccessView* picture_uav) {
  using internal::state;
  const std::unique_lock lock(state.mutex);
  if (!state.tonemap_at_render_size) return;
  state.tonemap_at_render_size = false;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  native->RSSetViewports(1, &state.tonemap_viewport);
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  const auto target = internal::TextureOf(target_view.Get());
  ComPtr<ID3D11DeviceContext1> context1;
  if (!target || FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  auto& objects = state.objects;
  const auto& bridge = twattila::dlaa_bridge::bridge;
  const auto [width, height] = state.learned_size;
  D3D11_TEXTURE2D_DESC desc = {};
  target->GetDesc(&desc);
  bool evaluated = false;
  const bool in_place = picture_uav != nullptr && internal::TextureOf(picture_uav) == target;
  twattila::dlaa_bridge::BeforeSharedWrites(native);
  {
    talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
    const bool reconstruct = internal::Reconstructs();
    const bool square_root = internal::SquareRootInput(true, reconstruct, static_cast<float>(width) / static_cast<float>(desc.Width));
    // As at 100%: another encoding than last frame's starts the history again.
    const bool new_encoding = bridge.color_square_root != square_root;
    twattila::dlaa_bridge::bridge.color_square_root = square_root;
    // Ray Reconstruction's particle rows (the composite's copies taken this frame): rr_extra_scaled writes the colour and theirs.
    using namespace twattila::dlaa_bridge;
    const uint32_t particle_inputs =
        (reconstruct && state.rr_particles_frame == state.frame && state.rr_before_particles_frame == state.frame)
            ? (bridge.rr_extra & ((1u << RR_EXTRA_PARTICLE_LAYER) | (1u << RR_EXTRA_COLOR_BEFORE)))
            : 0u;
    const bool layer = (particle_inputs & (1u << RR_EXTRA_PARTICLE_LAYER)) != 0u;
    std::array<float, 8> shader_settings = {square_root ? 1.f : 0.f, 0.f, static_cast<float>(width), static_cast<float>(height),
                                            state.settings.frame_gamma, layer ? 1.f : 0.f};
    context1->UpdateSubresource(objects.scaled_settings.Get(), 0, nullptr, shader_settings.data(), 0, 0);
    if (particle_inputs != 0u) {
      const std::array<ID3D11ShaderResourceView*, 3> sources = {picture, objects.rr_particles.srv.Get(), objects.rr_before_particles.srv.Get()};
      const std::array<ID3D11UnorderedAccessView*, 3> destinations = {
          bridge.color.uav.Get(), layer ? bridge.rr_extra_textures[RR_EXTRA_PARTICLE_LAYER].uav.Get() : nullptr,
          layer ? nullptr : bridge.rr_extra_textures[RR_EXTRA_COLOR_BEFORE].uav.Get()};
      context1->CSSetShader(objects.rr_extra_scaled.Get(), nullptr, 0);
      context1->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
      context1->CSSetUnorderedAccessViews(0, static_cast<UINT>(destinations.size()), destinations.data(), nullptr);
    } else {
      context1->CSSetShader(objects.scaled_prepare.Get(), nullptr, 0);
      context1->CSSetShaderResources(0, 1, &picture);
      context1->CSSetUnorderedAccessViews(0, 1, bridge.color.uav.GetAddressOf(), nullptr);
    }
    context1->CSSetConstantBuffers(0, 1, objects.scaled_settings.GetAddressOf());
    context1->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    context1->ClearState();
    if (state.rr_extra_logged != (particle_inputs | 8u) && particle_inputs != 0u) {
      state.rr_extra_logged = particle_inputs | 8u;
      renodx::utils::log::i(std::format("[Warhammer III] Ray Reconstruction's optional inputs written below 100%: {:03b} (depth of field, colour before, particle layer).{}", particle_inputs, ColorBeforeNote()));
    }
    evaluated = internal::EvaluateInputs(context1.Get(), width, height, state.taa_jitter, state.taa_reset || new_encoding, reconstruct, state.taa_camera.data(), particle_inputs);
    shader_settings[1] = evaluated ? 0.f : 1.f;
    context1->UpdateSubresource(objects.scaled_settings.Get(), 0, nullptr, shader_settings.data(), 0, 0);
    const std::array<ID3D11ShaderResourceView*, 2> sources = {bridge.output.srv.Get(), bridge.color.srv.Get()};
    context1->CSSetShader(objects.scaled_finish.Get(), nullptr, 0);
    context1->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
    context1->CSSetSamplers(0, 1, objects.linear_sampler.GetAddressOf());
    ID3D11UnorderedAccessView* const result = (in_place ? picture_uav : objects.display_copy_uav.Get());
    context1->CSSetUnorderedAccessViews(0, 1, &result, nullptr);
    context1->CSSetConstantBuffers(0, 1, objects.scaled_settings.GetAddressOf());
    context1->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);
    context1->ClearState();
  }
  if (!in_place) {
    native->CopyResource(target.Get(), objects.display_copy.Get());
  }
  state.scaled_done_frame = state.frame;
  if (evaluated) internal::OnEvaluated(width, height, state.taa_jitter, state.taa_reset, state.taa_camera.data());
}

// Whether this frame's picture came through the upscaler below 100%: the game's FXAA on it would read its flags at display pixels,
// which hold data only in the render size's corner.
inline bool ScaledThisFrame() {
  const std::unique_lock lock(internal::state.mutex);
  return internal::state.scaled_done_frame == internal::state.frame;
}

// The depth of field's first pass (2A0D335C, its on_draw: shader.hpp pushes the injection after it): with DLSS Before Depth of Field the
// upscaler here, once a frame. The render size's share of the display (1 at 100%); 0: the upscaler's place is the TAA.
inline std::array<float, 2> OnDepthOfFieldSplit(reshade::api::command_list* cmd_list) {
  using internal::state;
  if (before_dof_row == 0.f) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  std::array<float, 2> share = {};
  {
    const std::unique_lock lock(state.mutex);
    const auto& links = state.dof_links;
    auto& own = state.objects.before_dof;
    ComPtr<ID3D11Buffer> camera;
    native->CSGetConstantBuffers(0, 1, camera.GetAddressOf());
    if (!twattila::anti_aliasing::Upscales(state.settings.method) || state.dof_failed || state.dof_tried_frame == state.frame
        || state.taa_frame == state.frame || state.dof_linked_frame == UINT64_MAX || state.dof_linked_frame + 1 != state.frame || !state.camera_seen
        || links.frame != state.frame
        || links.runs[static_cast<size_t>(internal::DofPass::VELOCITY)] != 1u || links.runs[static_cast<size_t>(internal::DofPass::FOG)] != 1u
        || !own.velocity.srv || !own.fog_blur.srv) {
      return {};
    }
    if (reinterpret_cast<uint64_t>(camera.Get()) != state.camera_buffer) {
      internal::NoteDofWait("the main view's camera at the split");
      return {};
    }
    const std::array<float, 2> screen = {state.camera[internal::SCREEN_SIZE], state.camera[internal::SCREEN_SIZE + 1]};
    const std::array<float, 2> viewport = {state.camera[internal::VIEWPORT], state.camera[internal::VIEWPORT + 1]};
    if (viewport != screen && (!state.below_100 || !state.settings.before_tone_map)) return {};
    ComPtr<ID3D11ShaderResourceView> color_view;
    native->CSGetShaderResources(3, 1, color_view.GetAddressOf());
    const auto color = internal::TextureOf(color_view.Get());
    if (!color) return {};
    D3D11_TEXTURE2D_DESC desc = {};
    color->GetDesc(&desc);
    if (static_cast<float>(desc.Width) != screen[0] || static_cast<float>(desc.Height) != screen[1] || (desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS) == 0u
        || (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Format != DXGI_FORMAT_R16G16B16A16_TYPELESS)) {
      internal::NoteDofWait("a scene target of the display's size that takes the upscaler's picture");
      return {};
    }
    if (!internal::Resolve(native, true)) {
      // Never asked (a size not known yet): the TAA learns it.
      if (state.dof_tried_frame != state.frame) state.scale_frame = UINT64_MAX;
      return {};
    }
    share = {static_cast<float>(own.render_size[0]) / screen[0], static_cast<float>(own.render_size[1]) / screen[1]};
    native->CSGetShaderResources(internal::KEPT_SLOT, 1, own.game_split_slot.ReleaseAndGetAddressOf());
    native->CSSetShaderResources(internal::KEPT_SLOT, 1, own.kept[own.kept_now].srv.GetAddressOf());
  }
  internal::EndScene(cmd_list);
  return share;
}

// Its on_drawn (`upscaled`: OnDepthOfFieldSplit gave a share): the game's own view back.
inline void OnDepthOfFieldSplitDrawn(ID3D11DeviceContext* native, bool upscaled) {
  if (!upscaled) return;
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::state.mutex);
  auto& slot = internal::state.objects.before_dof.game_split_slot;
  native->CSSetShaderResources(internal::KEPT_SLOT, 1, slot.GetAddressOf());
  slot.Reset();
}

// This frame's blur sizes and coverage behind the upscaler (dof_keep.cs_5_0.hlsl), for the first run of the blur `shader_hash` (OnDofPass
// counts it after this); null: it stands in front of the upscaler, or it is a later one with a second blur of its own.
inline ComPtr<ID3D11ShaderResourceView> KeptDofLayers(uint32_t shader_hash) {
  const std::unique_lock lock(internal::state.mutex);
  const auto& own = internal::state.objects.before_dof;
  const size_t index = static_cast<size_t>(std::ranges::find(internal::DOF_PASSES, shader_hash) - internal::DOF_PASSES.begin());
  return (internal::state.dof_frame == internal::state.frame && internal::state.dof_links.runs[index] == 0u) ? own.kept[own.kept_now].srv : nullptr;
}

// The background's blur behind the upscaler (dof_background.cs_5_0.hlsl), as mods::shader's get_replacement_pipeline; none: shaders/dofbg00.
inline reshade::api::pipeline KeptDofBackground(reshade::api::command_list* /*cmd_list*/) {
  if (KeptDofLayers(internal::DOF_PASSES[static_cast<size_t>(internal::DofPass::BACKGROUND)]) == nullptr) return {};
  const std::unique_lock lock(internal::state.mutex);
  return {reinterpret_cast<uint64_t>(internal::state.objects.before_dof.background_shader.Get())};
}

// Whether the last evaluation ran in front of the depth of field.
inline bool RunsBeforeDof() {
  const std::unique_lock lock(internal::state.mutex);
  return internal::state.evaluated_before_dof;
}

// This frame's picture is whole at the display's size and its tone mapper still to come, the G-buffer the render size's corner: its
// share of the display; else 1.
inline std::array<float, 2> WholePictureShare() {
  if (!internal::whole_picture.load(std::memory_order_relaxed)) return {1.f, 1.f};
  const std::unique_lock lock(internal::state.mutex);
  return {static_cast<float>(internal::state.learned_size[0]) / static_cast<float>(internal::state.evaluated_output[0]),
          static_cast<float>(internal::state.learned_size[1]) / static_cast<float>(internal::state.evaluated_output[1])};
}

// Whether the upscaler gave this frame's picture below 100%, at either place.
inline bool UpscaledThisFrame() {
  const std::unique_lock lock(internal::state.mutex);
  return internal::state.scaled_done_frame == internal::state.frame || internal::state.whole_picture_frame == internal::state.frame;
}

// The display-size stretch of the G-buffer's flags for a pass on this frame's whole picture that has them bound as `flags`; else null.
inline ComPtr<ID3D11ShaderResourceView> WholeFlags(ID3D11ShaderResourceView* flags) {
  const std::unique_lock lock(internal::state.mutex);
  const auto& whole = internal::state.objects.whole;
  if (internal::state.whole_picture_frame != internal::state.frame || internal::TextureOf(flags) != whole.game_flags) return {};
  return whole.flags_srv;
}

// The frame's first tone mapper drew (its on_drawn, its inputs still bound): what it multiplied the scene by, for the upscaler's next
// frame, and the end of the whole picture's frame of 100%.
inline void OnTonemapEnd(reshade::api::command_list* cmd_list) {
  using internal::state;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  const std::unique_lock lock(state.mutex);
  const bool first = state.exposure_frame != state.frame;
  internal::whole_picture.store(false, std::memory_order_relaxed);
  if (!first || state.evaluated_frame != state.frame || !twattila::dlaa_bridge::bridge.options.exposure_texture) return;
  state.exposure_frame = state.frame;
  ComPtr<ID3D11DeviceContext1> context1;
  if (FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  ComPtr<ID3D11ShaderResourceView> auto_exposure;
  context1->PSGetShaderResources(4, 1, auto_exposure.GetAddressOf());
  talesofarise::dlss::ConstantBinding constants;
  context1->PSGetConstantBuffers1(3, 1, constants.buffer.GetAddressOf(), &constants.first, &constants.count);
  if (!constants.buffer) return;
  D3D11_BUFFER_DESC desc = {};
  constants.buffer->GetDesc(&desc);
  const bool whole_buffer = constants.first == 0 && constants.count * 16 >= desc.ByteWidth;
  const talesofarise::dlss::ContextStateScope scope(context1.Get(), state.objects.private_state.Get());
  context1->CSSetShader(state.objects.scene_exposure.Get(), nullptr, 0);
  context1->CSSetConstantBuffers1(3, 1, constants.buffer.GetAddressOf(), (whole_buffer ? nullptr : &constants.first), (whole_buffer ? nullptr : &constants.count));
  context1->CSSetShaderResources(4, 1, auto_exposure.GetAddressOf());
  context1->CSSetUnorderedAccessViews(0, 1, state.objects.exposure_uav.GetAddressOf(), nullptr);
  context1->Dispatch(1, 1, 1);
  context1->ClearState();
}

// The tone mapper drew (its on_drawn, its target still the addon's 16-bit texture): the Motion Debug View in place of the
// picture. Here, not at the TAA pass: there the game's exposure, bloom and grading would still act on its colours.
inline void OnTonemapDrawn(reshade::api::command_list* cmd_list) {
  using internal::state;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  const std::unique_lock lock(state.mutex);
  if (state.settings.debug_view != 1u || state.evaluated_frame != state.frame) return;
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  const auto target = internal::TextureOf(target_view.Get());
  ComPtr<ID3D11DeviceContext1> context1;
  if (!target || FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  target->GetDesc(&desc);
  const auto& bridge = twattila::dlaa_bridge::bridge;
  auto& objects = state.objects;
  if (desc.Width != bridge.width || desc.Height != bridge.height || desc.SampleDesc.Count != 1 || (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0
      || (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Format != DXGI_FORMAT_R16G16B16A16_TYPELESS)) {
    return;
  }
  if (!internal::MakeDisplayCopy(desc)) return;
  const D3D11_SHADER_RESOURCE_VIEW_DESC picture_desc = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                        .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> picture;
  if (FAILED(objects.device->CreateShaderResourceView(target.Get(), &picture_desc, picture.GetAddressOf()))) return;
  {
    talesofarise::dlss::ContextStateScope scope(context1.Get(), objects.private_state.Get());
    // Below 100% the motion is in its texture's top-left: stretched over the picture.
    const bool scaled = state.scaled_done_frame == state.frame || state.whole_picture_frame == state.frame;
    const std::array<float, 4> shader_settings = {0.f, 1.f, scaled ? static_cast<float>(state.learned_size[0]) / static_cast<float>(desc.Width) : 1.f,
                                                  scaled ? static_cast<float>(state.learned_size[1]) / static_cast<float>(desc.Height) : 1.f};
    context1->UpdateSubresource(objects.shader_settings.Get(), 0, nullptr, shader_settings.data(), 0, 0);
    const std::array<ID3D11ShaderResourceView*, 2> sources = {picture.Get(), bridge.motion.srv.Get()};
    context1->CSSetShader(objects.output.Get(), nullptr, 0);
    context1->CSSetShaderResources(0, static_cast<UINT>(sources.size()), sources.data());
    context1->CSSetUnorderedAccessViews(0, 1, objects.display_copy_uav.GetAddressOf(), nullptr);
    context1->CSSetConstantBuffers(0, 1, objects.shader_settings.GetAddressOf());
    context1->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);
    context1->ClearState();
  }
  native->CopyResource(target.Get(), objects.display_copy.Get());
}

// After OnTonemapDrawn (its target still the addon's 16-bit texture, with what the Debug View drew: the HUD-less image shows
// what the frame shows): the frame's inputs for frame generation, and its HUD-less image until KeepOutput gives a later one.
inline void KeepFrame(reshade::api::command_list* cmd_list) {
  using internal::state;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  const std::unique_lock lock(state.mutex);
  if (state.generation_frame != state.frame) return;
  state.generation_frame = UINT64_MAX;
  if (const auto target = internal::PictureTarget(native)) twattila::frame_generation::KeepFrame(native, target.Get(), state.generation);
}

// The frame's main resolve, then sharpening, drew (no UI yet): the HUD-less image from their target, with the flares and
// the vignette t00's doesn't have.
inline void KeepOutput(reshade::api::command_list* cmd_list) {
  if (twattila::frame_generation::Format() == DXGI_FORMAT_UNKNOWN) return;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  if (const auto target = internal::PictureTarget(native)) twattila::frame_generation::KeepOutput(native, target.Get());
}

namespace internal {

// The particles' composite (43606BB8, trace bm_siege lines 1305-1315; two targets, t0-t4 its layers): the colour as it was before
// for Colour Before Particles; for the particle layer the same draw into a texture of the addon's without blending (o0: the light,
// and in alpha the transmittance), which leaves the colour without particles for the depth of field and the upscaler. The layer only
// while the last evaluation was Ray Reconstruction's: nothing else would put them back. The colour before also for FSR's reactive
// mask (FSR Reactive Particles).
constexpr auto OnParticleComposite = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (rr_particle_layer_row == 0.f && rr_color_before_row == 0.f && fsr_reactive_row == 0.f) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  const std::unique_lock lock(state.mutex);
  std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
  ComPtr<ID3D11DepthStencilView> depth;
  std::array<ID3D11RenderTargetView*, 2> bound = {};
  native->OMGetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), depth.GetAddressOf());
  targets[0].Attach(bound[0]);
  targets[1].Attach(bound[1]);
  const auto color = TextureOf(targets[0].Get());
  if (!color) return {};
  D3D11_TEXTURE2D_DESC desc = {};
  color->GetDesc(&desc);
  if (!IsRrColor(desc, true)) return {};
  const auto& bridge = twattila::dlaa_bridge::bridge;
  using namespace twattila::dlaa_bridge;
  if (!state.rr_composite_logged) {
    state.rr_composite_logged = true;
    renodx::utils::log::i("[Warhammer III] First run: the particles' composite, for Ray Reconstruction's optional inputs or FSR's reactive mask.");
  }
  // After the tone mapper the particles stay in the game's picture (its bloom, depth of field and tone mapper take them as ever) and the upscaler's
  // inputs are made after the tone mapper (rr_extra_scaled) from two copies: the colour before this draw, and this draw once more
  // without blending into a texture of the addon's (o0: the light, in alpha the transmittance). Then the game's own draw.
  if (AfterToneMap()) {
    if constexpr (requires { command.arguments.vertex_count; }) {
      if ((bridge.rr_extra & ((1u << RR_EXTRA_PARTICLE_LAYER) | (1u << RR_EXTRA_COLOR_BEFORE))) == 0u || !bridge.reconstructing
          || !MakeRrColorCopy(desc, false, &state.objects.rr_before_particles) || !MakeRrColorCopy(desc, true, &state.objects.rr_particles)) {
        return {};
      }
      const D3D11_BOX rendered = {.left = 0, .top = 0, .front = 0, .right = state.learned_size[0], .bottom = state.learned_size[1], .back = 1};
      native->CopySubresourceRegion(state.objects.rr_before_particles.texture.Get(), 0, 0, 0, 0, color.Get(), 0, &rendered);
      ComPtr<ID3D11BlendState> blend;
      std::array<float, 4> blend_factor = {};
      UINT blend_mask = 0;
      native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &blend_mask);
      // No light and all of the colour where the draw leaves a pixel out.
      constexpr std::array<float, 4> NO_PARTICLES = {0.f, 0.f, 0.f, 1.f};
      native->ClearRenderTargetView(state.objects.rr_particles.rtv.Get(), NO_PARTICLES.data());
      native->OMSetRenderTargets(1, state.objects.rr_particles.rtv.GetAddressOf(), depth.Get());
      native->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
      native->DrawInstanced(command.arguments.vertex_count, std::max(command.arguments.instance_count, 1u), command.arguments.first_vertex, command.arguments.first_instance);
      native->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), depth.Get());
      native->OMSetBlendState(blend.Get(), blend_factor.data(), blend_mask);
      state.rr_before_particles_frame = state.frame;
      state.rr_particles_frame = state.frame;
    }
    return {};
  }
  if ((bridge.rr_extra & (1u << RR_EXTRA_COLOR_BEFORE)) != 0u && MakeRrColorCopy(desc, false, &state.objects.rr_before_particles)) {
    native->CopyResource(state.objects.rr_before_particles.texture.Get(), color.Get());
    state.rr_before_particles_frame = state.frame;
  }
  if ((bridge.rr_extra & (1u << RR_EXTRA_PARTICLE_LAYER)) == 0u || !bridge.reconstructing || !MakeRrColorCopy(desc, true, &state.objects.rr_particles)) return {};
  native->OMGetBlendState(state.composite_blend.ReleaseAndGetAddressOf(), state.composite_blend_factor.data(), &state.composite_blend_mask);
  state.composite_targets = targets;
  state.composite_depth = depth;
  const std::array<ID3D11RenderTargetView*, 2> redirected = {state.objects.rr_particles.rtv.Get(), targets[1].Get()};
  native->OMSetRenderTargets(static_cast<UINT>(redirected.size()), redirected.data(), depth.Get());
  native->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
  state.rr_particles_frame = state.frame;
  return {.post_callback = [](Context& command, const void*) {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr) return;
    const std::unique_lock lock(state.mutex);
    const std::array<ID3D11RenderTargetView*, 2> targets = {state.composite_targets[0].Get(), state.composite_targets[1].Get()};
    native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), state.composite_depth.Get());
    native->OMSetBlendState(state.composite_blend.Get(), state.composite_blend_factor.data(), state.composite_blend_mask);
    state.composite_targets = {};
    state.composite_depth.Reset();
    state.composite_blend.Reset();
  }};
};

// While DLSS Before Depth of Field is on: what its passes and the particles' composite have bound (the depth of field's three behind
// their on_draw). Behind the upscaler those three get the group counts of the display's size: the game sends the render size's.
constexpr auto OnDofPass = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (before_dof_row == 0.f) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  const std::unique_lock lock(state.mutex);
  if (!twattila::anti_aliasing::Upscales(state.settings.method)) return {};
  auto& own = state.objects.before_dof;
  if (command.matched_shader_hash == PARTICLE_COMPOSITE) {
    own.last_moment = (own.moment_frame + 1 == state.frame) ? own.moment : nullptr;
    own.moment_frame = state.frame;
    native->PSGetShaderResources(0, 1, own.moment.ReleaseAndGetAddressOf());
    return {};
  }
  auto& links = state.dof_links;
  if (links.frame != state.frame) links = {.frame = state.frame};
  const size_t index = static_cast<size_t>(std::ranges::find(DOF_PASSES, command.matched_shader_hash) - DOF_PASSES.begin());
  ++links.runs[index];
  links.order[index] = links.count++;
  // Render target `slot`'s texture with a view of ours.
  const auto note_target = [&](UINT slot, BeforeDof::Source* source) -> const void* {
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
    native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
    const ComPtr<ID3D11RenderTargetView> target = targets[slot];
    for (auto* view : targets) {
      if (view != nullptr) view->Release();
    }
    const auto texture = TextureOf(target.Get());
    if (texture && texture != source->texture) {
      D3D11_RENDER_TARGET_VIEW_DESC target_desc = {};
      target->GetDesc(&target_desc);
      const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = target_desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
      ComPtr<ID3D11Device> device;
      native->GetDevice(device.GetAddressOf());
      *source = {.texture = texture};
      device->CreateShaderResourceView(texture.Get(), &desc, source->srv.GetAddressOf());  // none: the place stays the TAA's
    }
    return texture.Get();
  };
  const auto compute_input = [&](UINT slot) {
    ComPtr<ID3D11ShaderResourceView> view;
    native->CSGetShaderResources(slot, 1, view.GetAddressOf());
    return TextureOf(view.Get());
  };
  ComPtr<ID3D11Texture2D> written;
  switch (static_cast<DofPass>(index)) {
    case DofPass::VELOCITY:
      links.velocity = note_target(0, &own.velocity);
      return {};
    case DofPass::FOG:
      links.fog_blur = note_target(1, &own.fog_blur);
      return {};
    case DofPass::SPLIT: {
      ComPtr<ID3D11Buffer> camera;
      native->CSGetConstantBuffers(0, 1, camera.GetAddressOf());
      written = compute_input(3);  // its outputs have the picture's size
      links.split_depth = compute_input(0).Get();
      links.split_color = written.Get();
      links.split_camera = camera.Get();
      break;
    }
    default: {
      ComPtr<ID3D11UnorderedAccessView> output;
      native->CSGetUnorderedAccessViews(0, 1, output.GetAddressOf());
      written = TextureOf(output.Get());
      // None when the game's own blur runs (depth_of_field.hpp refused): it reads the fog's blur over the whole texture and no kept layer,
      // so the next frame's upscaler is back at the TAA.
      links.second_blurs[index - static_cast<size_t>(DofPass::BACKGROUND)] = depth_of_field::Replaces(nullptr) ? compute_input(2).Get() : nullptr;
      if (static_cast<DofPass>(index) == DofPass::FOREGROUND) links.blurred = written.Get();
      break;
    }
  }
  if constexpr (requires { command.arguments.group_count_x; }) {
    if (state.dof_frame == state.frame && links.runs[index] == 1u && written) {
      D3D11_TEXTURE2D_DESC desc = {};
      written->GetDesc(&desc);
      command.arguments.group_count_x = (desc.Width + DOF_GROUP - 1) / DOF_GROUP;
      command.arguments.group_count_y = (desc.Height + DOF_GROUP - 1) / DOF_GROUP;
      return {.replay = true};
    }
  }
  return {};
};

// The depth of field's first pass (fx_depthoffield 2A0D335C, trace bm_siege: t3 the colour, 6307144B writes the result into it,
// all before the game's TAA): the colour before the blur.
constexpr auto OnDepthOfField = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (rr_dof_guide_row == 0.f) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  ComPtr<ID3D11ShaderResourceView> view;
  native->CSGetShaderResources(3, 1, view.GetAddressOf());
  const auto color = TextureOf(view.Get());
  if (!color) return {};
  D3D11_TEXTURE2D_DESC desc = {};
  color->GetDesc(&desc);
  const std::unique_lock lock(state.mutex);
  if (state.dof_frame == state.frame || !IsRrColor(desc, false) || (twattila::dlaa_bridge::bridge.rr_extra & (1u << twattila::dlaa_bridge::RR_EXTRA_DOF_GUIDE)) == 0u
      || !MakeRrColorCopy(desc, false, &state.objects.rr_before_dof)) {
    return {};
  }
  if (!state.rr_dof_logged) {
    state.rr_dof_logged = true;
    renodx::utils::log::i("[Warhammer III] First run: the depth of field, for Ray Reconstruction's guide.");
  }
  native->CopyResource(state.objects.rr_before_dof.texture.Get(), color.Get());
  state.rr_before_dof_frame = state.frame;
  return {};
};

constexpr auto OnTaa = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (twattila::frame_trace::Tracing()) {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    ComPtr<ID3D11Buffer> camera;
    if (native != nullptr) native->CSGetConstantBuffers(0, 1, camera.GetAddressOf());
    MarkCamera(native, camera.Get(), "the game's TAA");
  }
  {
    const std::unique_lock lock(state.mutex);
    if (before_dof_row != 0.f && twattila::anti_aliasing::Upscales(state.settings.method) && state.taa_frame != state.frame) {
      auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
      renodx::utils::directx::TryNativeFromReShadeProxy(&native);
      if (native != nullptr && native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) {
        CheckDofLinks(native);
        // Below 100% the scene's target holds the display's picture: the TAA reads the render size's.
        if (auto& own = state.objects.before_dof; state.dof_frame == state.frame && own.corner.srv) {
          native->CSGetShaderResources(4, 1, own.game_taa_color.ReleaseAndGetAddressOf());
          native->CSSetShaderResources(4, 1, own.corner.srv.GetAddressOf());
        }
      }
    }
    state.taa_frame = state.frame;
    if (state.taa_logged_hash != command.matched_shader_hash) {
      state.taa_logged_hash = command.matched_shader_hash;
      renodx::utils::log::i(std::format("[Warhammer III] First run: the game's TAA, cs {:08X}.", command.matched_shader_hash));
    }
    if (!twattila::anti_aliasing::Upscales(state.settings.method) && !state.spilled) return {};
  }
  return {.post_callback = [](Context& command, const void*) {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
    const bool resolved = [&] {
      const std::unique_lock lock(state.mutex);
      if (state.dof_tried_frame == state.frame) {
        // In front of the depth of field: never twice in a frame.
        if (state.dof_frame != state.frame || state.dof_finished_frame == state.frame) return false;
        if (auto& own = state.objects.before_dof; own.game_taa_color) {
          native->CSSetShaderResources(4, 1, own.game_taa_color.GetAddressOf());
          own.game_taa_color.Reset();
        }
        FinishBeforeDof(native);
        return false;
      }
      return twattila::anti_aliasing::Upscales(state.settings.method) && Resolve(native, false);
    }();
    if (resolved) EndScene(command.cmd_list);
    // The game's own frame after upscaled ones: beside the render size's part its TAA's output still holds the last of them, which the
    // game would copy into its history and read over the part's edge from then on.
    const std::unique_lock lock(state.mutex);
    if (!state.spilled || state.whole_picture_frame == state.frame) return;
    ComPtr<ID3D11UnorderedAccessView> target;
    native->CSGetUnorderedAccessViews(1, 1, target.GetAddressOf());
    ComPtr<ID3D11DeviceContext1> context1;
    if (!target || FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) return;
    const LONG whole_width = static_cast<LONG>(state.evaluated_output[0]);
    const LONG whole_height = static_cast<LONG>(state.evaluated_output[1]);
    LONG width = whole_width;
    LONG height = whole_height;
    if constexpr (std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DispatchArguments>) {
      // What the TAA's groups of 8 just wrote.
      width = static_cast<LONG>(command.arguments.group_count_x * 8);
      height = static_cast<LONG>(command.arguments.group_count_y * 8);
    }
    std::array<D3D11_RECT, 2> beside = {};
    UINT count = 0;
    if (width < whole_width) beside[count++] = {.left = width, .top = 0, .right = whole_width, .bottom = whole_height};
    if (height < whole_height) beside[count++] = {.left = 0, .top = height, .right = std::min(width, whole_width), .bottom = whole_height};
    constexpr std::array<float, 4> BLACK = {};
    if (count != 0) context1->ClearView(target.Get(), BLACK.data(), beside.data(), count);
    state.spilled = false;
  }};
};

// Whether an upload is the main view's camera while the frame is one of 100% (state.mutex held).
inline bool IsWholePictureCamera(const float* c) {
  return whole_picture.load(std::memory_order_relaxed)
         && c[SCREEN_SIZE] == static_cast<float>(state.evaluated_output[0]) && c[SCREEN_SIZE + 1] == static_cast<float>(state.evaluated_output[1])
         && c[VIEWPORT] == static_cast<float>(state.learned_size[0]) && c[VIEWPORT + 1] == static_cast<float>(state.learned_size[1])
         && c[VIEWPORT_ORIGIN] == 0.f && c[VIEWPORT_ORIGIN + 1] == 0.f;
}

// That camera as at 100%: its viewport the screen's. g_supersampling is the step of the bloom's horizontal blur (743252CD) in
// texels, whose vertical one (011FA545) has 1: 1 at 100%. Its other sizes are read by none of these passes (g_vpos_texel_offset is
// the same at every scale, g_render_target_dimensions only the sharpening's). After Upload: the addon's own numbers are the game's.
inline void NameWholeViewport(float* c) {
  static bool logged = false;
  if (!logged) {
    logged = true;
    renodx::utils::log::i(std::format("[Warhammer III] First run below 100% before the tone mapper: the camera's viewport {}x{} is {}x{} from here; its c38.x {}, c41 {} {} {} {}, c47.x {}.",
                                      c[VIEWPORT], c[VIEWPORT + 1], c[SCREEN_SIZE], c[SCREEN_SIZE + 1], c[38 * 4], c[41 * 4], c[(41 * 4) + 1], c[(41 * 4) + 2],
                                      c[(41 * 4) + 3], c[SUPERSAMPLING]));
  }
  std::copy_n(c + SCREEN_SIZE, 4, c + VIEWPORT);
  c[SUPERSAMPLING] = 1.f;
  state.objects.whole.camera_named = true;
}

// Every draw from the upscaler's result to the tone mapper's end (command-wide, its gate `whole_picture`). Those into the picture, the
// game's 3D markers (17 shaders in 92 traces), were set up for the render size's corner: over the whole of it, against the
// stretched depth, which takes the scene's place as depth view and in every shader slot that reads it.
constexpr auto OnWholePictureDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!whole_picture.load(std::memory_order_relaxed) || command.IsDispatch()) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
  const std::unique_lock lock(state.mutex);
  auto& whole = state.objects.whole;
  if (!whole.camera_named) {
    // The game uploads the camera again behind its TAA; a draw that comes first gets the last one so.
    std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> buffers = {};
    native->PSGetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
    for (auto* buffer : buffers) {
      if (buffer == nullptr) continue;
      D3D11_BUFFER_DESC desc = {};
      buffer->GetDesc(&desc);
      if (!whole.camera_named && reinterpret_cast<uint64_t>(buffer) == state.camera_buffer && desc.ByteWidth == CAMERA_BYTES && IsWholePictureCamera(state.camera.data())) {
        auto camera = state.camera;
        NameWholeViewport(camera.data());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (desc.Usage != D3D11_USAGE_DYNAMIC) {
          native->UpdateSubresource(buffer, 0, nullptr, camera.data(), 0, 0);
        } else if (SUCCEEDED(native->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
          std::ranges::copy(camera, static_cast<float*>(mapped.pData));
          native->Unmap(buffer, 0);
        }
      }
      buffer->Release();
    }
  }
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), whole.saved_depth.ReleaseAndGetAddressOf());
  for (size_t slot = 0; slot < targets.size(); ++slot) whole.saved_targets[slot].Attach(targets[slot]);
  UINT viewports = 1;
  native->RSGetViewports(&viewports, &whole.saved_viewport);
  if (TextureOf(targets[0]) != whole.picture || viewports == 0 || whole.saved_viewport.TopLeftX != 0.f || whole.saved_viewport.TopLeftY != 0.f
      || whole.saved_viewport.Width != static_cast<float>(state.learned_size[0]) || whole.saved_viewport.Height != static_cast<float>(state.learned_size[1])) {
    whole.saved_targets = {};
    whole.saved_depth.Reset();
    return {};
  }
  D3D11_VIEWPORT viewport = whole.saved_viewport;
  viewport.Width = static_cast<float>(state.evaluated_output[0]);
  viewport.Height = static_cast<float>(state.evaluated_output[1]);
  native->RSSetViewports(1, &viewport);
  std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> srvs = {};
  native->PSGetShaderResources(0, static_cast<UINT>(srvs.size()), srvs.data());
  for (UINT slot = 0; slot < srvs.size(); ++slot) {
    whole.saved_srvs[slot].Attach(srvs[slot]);
    if (srvs[slot] != nullptr && TextureOf(srvs[slot]) == whole.game_depth) {
      native->PSSetShaderResources(slot, 1, whole.depth_srv.GetAddressOf());
    } else {
      whole.saved_srvs[slot].Reset();
    }
  }
  if (TextureOf(whole.saved_depth.Get()) == whole.game_depth) {
    native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), whole.depth_view.Get());
  }
  return {.post_callback = [](Context& command, const void*) {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr) return;
    const std::unique_lock lock(state.mutex);
    auto& whole = state.objects.whole;
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
    std::ranges::transform(whole.saved_targets, targets.begin(), [](const auto& target) { return target.Get(); });
    native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), whole.saved_depth.Get());
    for (UINT slot = 0; slot < whole.saved_srvs.size(); ++slot) {
      if (whole.saved_srvs[slot]) native->PSSetShaderResources(slot, 1, whole.saved_srvs[slot].GetAddressOf());
    }
    native->RSSetViewports(1, &whole.saved_viewport);
    whole.saved_targets = {};
    whole.saved_depth.Reset();
    whole.saved_srvs = {};
  }};
};

// The game's copy of its TAA's output into the next frame's history: Resolve made it from the TAA's own result.
inline bool OnCopyResource(reshade::api::command_list*, reshade::api::resource source, reshade::api::resource dest) {
  if (!whole_picture.load(std::memory_order_relaxed)) return false;
  const std::unique_lock lock(state.mutex);
  const auto& whole = state.objects.whole;
  return whole.history && source.handle == reinterpret_cast<uint64_t>(whole.picture.Get()) && dest.handle == reinterpret_cast<uint64_t>(whole.history.Get());
}

inline void OnMapBufferRegion(reshade::api::device* device, reshade::api::resource resource, uint64_t offset, uint64_t,
                              reshade::api::map_access access, void** data) {
  if (!uploads_wanted.load(std::memory_order_relaxed)) return;
  if (offset != 0 || data == nullptr || *data == nullptr || access == reshade::api::map_access::read_only) return;
  const auto desc = device->get_resource_desc(resource);
  if (desc.type != reshade::api::resource_type::buffer || (desc.usage & reshade::api::resource_usage::constant_buffer) == 0
      || desc.buffer.size < CAMERA_BYTES || desc.buffer.size > CAMERA_MAX_BYTES) {
    return;
  }
  const std::unique_lock lock(state.mutex);
  state.mapped[resource.handle] = static_cast<const float*>(*data);
  state.any_mapped.store(true, std::memory_order_relaxed);
}

// The main view's camera (state.mutex held): a perspective projection (its last register 0, 0, 1, 0) over the whole
// screen, or below 100% over the size the TAA was seen at (or, to the buffer it reads, one proven earlier), uploaded to `buffer`.
inline void Upload(const float* c, uint64_t buffer) {
  if (state.below_100) {
    state.uploaded_sizes[buffer] = {.screen = {c[SCREEN_SIZE], c[SCREEN_SIZE + 1]},
                                    .viewport = {c[VIEWPORT], c[VIEWPORT + 1]},
                                    .origin = {c[VIEWPORT_ORIGIN], c[VIEWPORT_ORIGIN + 1]}};
  }
  const bool scaled = state.scale_proof == ScaleProof::GOOD;
  const float main_width = (scaled ? static_cast<float>(state.learned_size[0]) : c[SCREEN_SIZE]);
  const float main_height = (scaled ? static_cast<float>(state.learned_size[1]) : c[SCREEN_SIZE + 1]);
  const float* last = c + PROJECTION + 12;
  const bool main_size = c[VIEWPORT] == main_width && c[VIEWPORT + 1] == main_height;
  const bool proven_size = state.below_100 && buffer == state.scale_camera
                           && std::ranges::find(state.good_sizes, std::array<UINT, 2>{static_cast<UINT>(c[VIEWPORT]), static_cast<UINT>(c[VIEWPORT + 1])}) != state.good_sizes.end();
  if (last[0] != 0.f || last[1] != 0.f || last[2] != 1.f || last[3] != 0.f || c[SCREEN_SIZE] <= 0.f || (!main_size && !proven_size)) {
    return;
  }
  std::copy_n(c, state.camera.size(), state.camera.begin());
  state.camera_buffer = buffer;
  state.camera_seen = true;
  if (!state.camera_logged) {
    state.camera_logged = true;
    // Depth at near: 0 forward, what frame generation takes; above 0.5 reversed.
    renodx::utils::log::i(std::format("[Warhammer III] First run: the main view's camera, screen {}x{}, near {} far {}, depth at near {}.",
                                      c[SCREEN_SIZE], c[SCREEN_SIZE + 1], c[NEAR_FAR], c[NEAR_FAR + 1],
                                      c[(8 * 4) + 2] + (c[(8 * 4) + 3] / c[NEAR_FAR])));
  }
}

inline void OnUnmapBufferRegion(reshade::api::device*, reshade::api::resource resource) {
  if (!state.any_mapped.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(state.mutex);
  const auto found = state.mapped.find(resource.handle);
  if (found == state.mapped.end()) return;
  const float* c = found->second;
  state.mapped.erase(found);
  state.any_mapped.store(!state.mapped.empty(), std::memory_order_relaxed);
  Upload(c, resource.handle);
  if (IsWholePictureCamera(c)) NameWholeViewport(const_cast<float*>(c));  // the game's own mapped memory, still its to write
}

inline bool OnUpdateBufferRegion(reshade::api::device* device, const void* data, reshade::api::resource resource, uint64_t offset,
                                 uint64_t size) {
  if (!uploads_wanted.load(std::memory_order_relaxed)) return false;
  if (data == nullptr || offset != 0 || size < CAMERA_BYTES || size > CAMERA_MAX_BYTES) return false;
  const auto desc = device->get_resource_desc(resource);
  if ((desc.usage & reshade::api::resource_usage::constant_buffer) == 0) return false;
  const std::unique_lock lock(state.mutex);
  Upload(static_cast<const float*>(data), resource.handle);
  if (!IsWholePictureCamera(static_cast<const float*>(data))) return false;
  std::array<float, CAMERA_MAX_BYTES / 4> camera = {};
  std::memcpy(camera.data(), data, size);
  NameWholeViewport(camera.data());
  device->update_buffer_region(camera.data(), resource, 0, size);
  return true;
}

// Before texture_lod_bias's.
inline void OnBindViewports(reshade::api::command_list* cmd_list, uint32_t first, uint32_t count, const reshade::api::viewport* viewports) {
  // Without a bias no view is asked for.
  const uint64_t size = biased_size.load(std::memory_order_relaxed);
  if (size == 0 && !main_view.load(std::memory_order_relaxed)) return;
  if (first != 0 || count == 0 || !twattila::texture_lod_bias::internal::Immediate(cmd_list)) return;
  const bool main = !scene_over.load(std::memory_order_relaxed)
                    && viewports[0].width == static_cast<float>(size >> 32)
                    && viewports[0].height == static_cast<float>(size & UINT32_MAX);
  if (main_view.exchange(main, std::memory_order_relaxed) != main && twattila::frame_trace::Tracing()) {
    twattila::frame_trace::Mark(std::format("LOD bias {} from here, the viewport {}x{}", (main ? "on" : "off"), viewports[0].width, viewports[0].height));
  }
}

inline void OnPresent(reshade::api::command_queue* queue, reshade::api::swapchain*, const reshade::api::rect*,
                      const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  bool view_3d = false;
  float lod_bias = 0.f;
  bool report_lod_bias = false;
  {
    const std::unique_lock lock(state.mutex);
    view_3d = state.camera_seen || state.taa_frame == state.frame;
    ++state.frame;
    state.camera_seen = false;
    uploads_wanted.store(twattila::anti_aliasing::Upscales(state.settings.method) || state.settings.camera_cut || twattila::frame_trace::Wanted(),
                         std::memory_order_relaxed);
    twattila::camera_cut::frame_cut.store(false, std::memory_order_relaxed);
    twattila::camera_cut::move_limit.store(twattila::camera_cut::MOVE_LIMIT / twattila::dlaa_bridge::bridge.metres_per_unit, std::memory_order_relaxed);
    // The addon's passes follow the game's size (without an upscaler: 0, 1, never set).
    // A second without a TAA pass (a menu, in-game anti-aliasing off): nothing shows the game's size any more, and it may have changed.
    if (state.scale_proof == ScaleProof::GOOD && state.frame - state.scale_frame >= 60) {
      state.scale_proof = ScaleProof::NONE;
      state.learned_size = {};
      state.learned_share = 1.f;
    }
    if (!state.scale_line.empty() && state.frame >= state.scale_line_frame + 30) {
      if (state.scale_line_size != state.scale_printed_size) {
        state.scale_printed_size = state.scale_line_size;
        renodx::utils::log::i(state.scale_line, std::format(" ({} sizes proven)", state.good_sizes.size()));
      }
      state.scale_line.clear();
    }
    twattila::frame_history::tonemapped.store(false, std::memory_order_relaxed);
    scene_over.store(false, std::memory_order_relaxed);
    whole_picture.store(false, std::memory_order_relaxed);
    PublishSize();
    // While an upscaler runs, at 100% too, as twattila/anti_aliasing.hpp OnPresent [NV: DLSS Programming Guide 310.9.16 3.5:
    // log2(render / display) - 1, -1 for DLAA].
    const bool scaled = state.scale_proof == ScaleProof::GOOD;
    const bool upscaled = state.evaluated_frame != UINT64_MAX && state.evaluated_frame + 1 >= state.frame;
    if (const int choice = state.settings.texture_lod_bias; choice != 0 && (scaled || upscaled)) {
      lod_bias = std::log2(scaled ? state.learned_share : 1.f)
                 - twattila::texture_lod_bias::SharperSteps(choice, state.settings.method == twattila::anti_aliasing::Method::XESS);
    }
    const auto [main_width, main_height] = (scaled ? state.learned_size : state.evaluated_size);
    biased_size.store((lod_bias != 0.f) ? ((static_cast<uint64_t>(main_width) << 32) | main_height) : 0, std::memory_order_relaxed);
    state.lod_bias_presents = (state.log_details && lod_bias != 0.f) ? state.lod_bias_presents + 1 : 0;
    report_lod_bias = state.lod_bias_presents == 300;
  }
  twattila::texture_lod_bias::SetTracking(queue, lod_bias != 0.f);
  twattila::texture_lod_bias::SetBias(lod_bias);
  if (report_lod_bias) renodx::utils::log::i("[Warhammer III] ", twattila::texture_lod_bias::Report());
  // FrameTrace: a frame of the 3D view (600 presents with its camera or its TAA: any Resolution Scale, DLSS on or off), or
  // the next one when renodx_trace_now sits next to the exe (Install's on_demand: checked each second; removed).
  twattila::frame_trace::OnPresent(view_3d);
}

}  // namespace internal

// Every present. `below_100`: the upscaler also when the game's Resolution Scale is below 100% (no third party's). `log_details`: Log Details' row.
inline void Update(reshade::api::swapchain* swapchain, const twattila::anti_aliasing::Settings& settings, bool below_100, bool log_details) {
  twattila::frame_generation::Update({
      .multiplier = (twattila::anti_aliasing::Upscales(settings.method) ? settings.frame_generation : 0u),
      .reflex_boost = (settings.reflex == 2),
      .frame_limit = settings.frame_limit,
      .preset = settings.frame_preset,
      .hud_recomposition = settings.hud_recomposition,
      .debug_view = settings.frame_debug_view,
      .sdr_output = settings.sdr_output,
  });
  twattila::reflex::Update(swapchain, settings.reflex, settings.frame_limit);
  const std::unique_lock lock(internal::state.mutex);
  const bool place_changed = internal::state.settings.before_tone_map != settings.before_tone_map;
  internal::state.settings = settings;
  internal::state.log_details = log_details;
  // Without an upscaler the game's own TAA runs, and no pass follows the size.
  // Another place for it: its history holds the other place's colours and starts again.
  if (const bool scales = below_100 && twattila::anti_aliasing::Upscales(settings.method); internal::state.below_100 != scales || place_changed) {
    internal::state.below_100 = scales;
    internal::state.scale_proof = internal::ScaleProof::NONE;
    internal::state.learned_size = {};
    internal::state.learned_share = 1.f;
    internal::state.uploaded_sizes.clear();
  }
  if (place_changed) internal::state.evaluated_frame = UINT64_MAX;
  if (internal::state.dof_frame == UINT64_MAX || internal::state.dof_frame + 2 < internal::state.frame) internal::state.objects.before_dof = {};
  if (before_dof_row == 0.f) {
    internal::state.dof_failed = false;
    internal::state.dof_moments_differ = false;
    internal::state.dof_waits = 0;
  }
  if (internal::state.whole_picture_frame == UINT64_MAX || internal::state.whole_picture_frame + 2 < internal::state.frame) internal::state.objects.whole = {};
  if ((settings.debug_view != 1u && (internal::state.scale_proof != internal::ScaleProof::GOOD || settings.before_tone_map))
      || !twattila::anti_aliasing::Upscales(settings.method)) {
    internal::state.objects.display_copy_uav.Reset();
    internal::state.objects.display_copy.Reset();
  }
  // Off, frame generation's window hidden: the shared set and the helper's upscaler back (their VRAM).
  if (auto& bridge = twattila::dlaa_bridge::bridge; !twattila::anti_aliasing::Upscales(settings.method) && bridge.width != 0
      && bridge.shared != nullptr && bridge.shared->ready != 0 && twattila::frame_generation::Format() == DXGI_FORMAT_UNKNOWN) {
    twattila::dlaa_bridge::Release(true);
  }
}

// What the upscaler really does, for its status line.
inline std::string Status() {
  using internal::state;
  const std::unique_lock lock(state.mutex);
  const auto in_last_second = [](uint64_t frame) { return frame != UINT64_MAX && state.frame - frame < 60; };
  const auto& bridge = twattila::dlaa_bridge::bridge;
  if (bridge.failed) return bridge.status;
  if (state.in_game_dlss) return "Not running: the game's own DLSS is on (gfx_dlss in preferences.script.txt): set it to 0.";
  if (in_last_second(state.evaluated_frame)) {
    const std::string status = (bridge.shared != nullptr) ? bridge.shared->status : bridge.status;
    if (state.scale_proof != internal::ScaleProof::GOOD) return status;
    return std::format("{}x{} to {}x{}. {}", state.learned_size[0], state.learned_size[1], bridge.width, bridge.height, status);
  }
  if (in_last_second(state.scale_refused_frame)) return "Not running: unexpected constants at this in-game Resolution Scale (values in ReShade.log). The game's own TAA and upscale stay.";
  if (in_last_second(state.no_camera_frame)) return "Not running: in-game Resolution Scale is below 100%. The game's own TAA and upscale stay.";
  if (in_last_second(state.taa_frame)) return bridge.status;
  return "Not running: keep in-game Anti-aliasing on TAA or TAA High (menus have none).";
}

// The main view's camera constants as uploaded this frame when `buffer` holds them (ray tracing's camera); false: not, or no
// upscaler (the camera is then read for its cuts alone).
inline bool MainCamera(ID3D11Buffer* buffer, std::array<float, internal::CAMERA_BYTES / 4>* camera) {
  const std::unique_lock lock(internal::state.mutex);
  if (!internal::state.camera_seen || !twattila::anti_aliasing::Upscales(internal::state.settings.method)
      || reinterpret_cast<uint64_t>(buffer) != internal::state.camera_buffer) {
    return false;
  }
  *camera = internal::state.camera;
  return true;
}

// The main view's size this frame (its viewport); none yet, or no upscaler: zero.
inline std::array<UINT, 2> RenderSize() {
  const std::unique_lock lock(internal::state.mutex);
  if (!internal::state.camera_seen || !twattila::anti_aliasing::Upscales(internal::state.settings.method)) return {};
  return {static_cast<UINT>(internal::state.camera[internal::VIEWPORT]), static_cast<UINT>(internal::state.camera[internal::VIEWPORT + 1])};
}

// The game's own DLSS is on, or its anti-aliasing isn't TAA: no pass for an upscaler to take over, so no scale to write. Every present, before
// anything reads the size. Its file, once (a change in the game's menu counts from its next start), also gives the scale until a TAA pass
// shows it (a battle or a save started directly loads its models before any).
inline bool InGameNoTaa() {
  const std::unique_lock lock(internal::state.mutex);
  if (!internal::state.preferences_read) {
    internal::state.preferences_read = true;
    std::wstring folder(32768, L'\0');
    folder.resize(GetEnvironmentVariableW(L"APPDATA", folder.data(), static_cast<DWORD>(folder.size())));
    std::ifstream file(std::filesystem::path(folder) / L"The Creative Assembly" / L"Warhammer3" / L"scripts" / L"preferences.script.txt");
    constexpr std::string_view NAME = "gfx_resolution_scale ";
    constexpr std::string_view DLSS_NAME = "gfx_dlss ";
    constexpr std::string_view AA_NAME = "gfx_aa ";
    for (std::string line; std::getline(file, line);) {
      float value = 0.f;
      if (line.starts_with(NAME) && std::from_chars(line.data() + NAME.size(), line.data() + line.size(), value).ec == std::errc{} && value > 0.f && value <= 1.f) {
        internal::state.scene_share = value;
      }
      if (int dlss = 0; line.starts_with(DLSS_NAME) && std::from_chars(line.data() + DLSS_NAME.size(), line.data() + line.size(), dlss).ec == std::errc{} && dlss > 0) {
        internal::state.in_game_dlss = true;
        renodx::utils::log::w("[Warhammer III] preferences.script.txt has gfx_dlss above 0: the game's TAA is gone, so the addon can't upscale. Set it to 0.");
      }
      if (int aa = 0; line.starts_with(AA_NAME) && std::from_chars(line.data() + AA_NAME.size(), line.data() + line.size(), aa).ec == std::errc{} && aa < 2) {
        internal::state.in_game_aa_off = true;
      }
    }
  }
  return internal::state.in_game_dlss || internal::state.in_game_aa_off;
}

// The addon just wrote the game's scale for `size` of the display's `screen`: a size proven earlier holds from the very next frame, so
// no pass misses it. A new one shows itself at its first TAA pass.
inline void ExpectSize(const std::array<UINT, 2>& size, const std::array<UINT, 2>& screen) {
  using internal::state;
  const std::unique_lock lock(state.mutex);
  if (!state.below_100) return;
  if (size == screen) {
    state.scale_proof = internal::ScaleProof::NONE;
    state.learned_size = {};
    state.learned_share = 1.f;
    state.scene_share = 1.f;
  } else if (std::ranges::find(state.good_sizes, size) != state.good_sizes.end()) {
    internal::UseProvenSize(size, static_cast<float>(size[0]) / static_cast<float>(screen[0]));
  }
  internal::PublishSize();
}

// The game's render size against the display's (width), below 100%; else 1.
inline float RenderShare() {
  const std::unique_lock lock(internal::state.mutex);
  return (internal::state.scale_proof == internal::ScaleProof::GOOD) ? internal::state.learned_share : 1.f;
}

// The game's Resolution Scale: `live` above 0, else as last seen or its file's; its own TAA and upscale after a refusal: 1.
inline float SceneShare(float live) {
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.scale_proof == internal::ScaleProof::REFUSED) return 1.f;
  return (live > 0.f) ? live : internal::state.scene_share;
}

// The render size below 100%; else zero.
inline std::array<UINT, 2> RenderSizeBelow100() {
  const std::unique_lock lock(internal::state.mutex);
  return (internal::state.scale_proof == internal::ScaleProof::GOOD) ? internal::state.learned_size : std::array<UINT, 2>{};
}

inline void Install() {
  // The motion fill, the water plane, the particles' shadow draw, fx_rigidtextureblend's 8 layers (its discard's weights are its
  // b3's floats 44 to 55, its UVs' scale and offset its b2's first four): their constants in a trace. The shadow maps' size where
  // the game keeps it: the sun's mask (b1's first four floats), the static maps' copy (b0's floats 8 to 11), the two half-size
  // copies, and a tree's and a unit's first draw into the maps (b0's rows 10 to 13: that map's matrix).
  twattila::frame_trace::Install({
      .camera_screen_register = internal::SCREEN_SIZE / 4,
      .camera_viewport_register = internal::VIEWPORT / 4,
      .value_hashes = {0xD409F9B5, 0xA5FC3927, 0x379B000C, 0x1405BFB4, 0xE6BCBA8A, 0xC883E3FA, 0x800F7F7F, 0xD5DCC85F, 0xD75E6E2B, 0xBADA4FE3},
      .on_demand = true,
      // With ReShade.ini [renodx] FrameTraceReads=1: each skinned unit draw's geometry, the main pass's (fx_weighted's ten) and the
      // shadow pass's (BADA4FE3, 46E626D5), for the rays' cross-pass capture key (tools/tw/unit_cpu report.md, D): its index range,
      // its two vertex buffers and their offsets, its instances, and a hash of its first instance's bytes as the draw reads them.
      // A shadow draw with a main draw's geometry and hash in one frame is a batch the rays already captured.
      .draw_reads = [](const twattila::frame_trace::Draw& draw) -> std::string {
        constexpr std::array<uint32_t, 12> UNIT_SHADERS = {0xB8C567C3, 0x3193A71F, 0x2A64D0C8, 0xF8CB9DB6, 0x7B298C37, 0x22B5CCC7,
                                                           0x033108E7, 0x3689A926, 0x63D8D532, 0xDB3589E3, 0xBADA4FE3, 0x46E626D5};
        if (draw.next_frame || !draw.indexed || std::ranges::find(UNIT_SHADERS, draw.vertex_shader) == UNIT_SHADERS.end()) return {};
        std::array<ID3D11Buffer*, 2> vertices = {};
        std::array<UINT, 2> strides = {};
        std::array<UINT, 2> offsets = {};
        draw.context->IAGetVertexBuffers(0, 2, vertices.data(), strides.data(), offsets.data());
        Microsoft::WRL::ComPtr<ID3D11Buffer> indices;
        DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
        UINT index_offset = 0;
        draw.context->IAGetIndexBuffer(indices.GetAddressOf(), &index_format, &index_offset);
        uint64_t first_instance_hash = 14695981039346656037ull;
        if (vertices[1] != nullptr && strides[1] != 0) {
          const auto words = twattila::frame_trace::ReadBuffer<uint32_t>(draw.context, vertices[1], offsets[1] + (draw.first_instance * strides[1]), strides[1] / 4);
          for (const uint32_t word : words) first_instance_hash = (first_instance_hash ^ word) * 1099511628211ull;
        }
        const std::string text = std::format(" | geometry ib {:x} f{} +{} first {} base {} vb0 {:x} +{} vb1 {:x} +{} stride {} instances {} from {} rows {:016x}",
                                             reinterpret_cast<uintptr_t>(indices.Get()), static_cast<int>(index_format), index_offset, draw.first,
                                             draw.base_vertex, reinterpret_cast<uintptr_t>(vertices[0]), offsets[0],
                                             reinterpret_cast<uintptr_t>(vertices[1]), offsets[1], strides[1], draw.instances, draw.first_instance,
                                             first_instance_hash);
        for (auto* buffer : vertices) {
          if (buffer != nullptr) buffer->Release();
        }
        return text;
      },
  });
  twattila::reflex::Install();
  for (const uint32_t shader_hash : internal::TAA_SHADERS) {
    renodx::utils::command_action::Register(internal::OnTaa, {
                                                                 .shader_hash = shader_hash,
                                                                 .command_types = renodx::utils::command_action::COMMAND_TYPE_DISPATCH,
                                                             });
  }
  renodx::utils::command_action::Register(internal::OnParticleComposite, {.shader_hash = 0x43606BB8u, .command_types = renodx::utils::command_action::COMMAND_TYPE_DRAW});
  renodx::utils::command_action::Register(internal::OnDepthOfField, {.shader_hash = 0x2A0D335Cu, .command_types = renodx::utils::command_action::COMMAND_TYPE_DISPATCH});
  for (const uint32_t shader_hash : internal::DOF_PASSES) {
    renodx::utils::command_action::Register(internal::OnDofPass, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW | renodx::utils::command_action::COMMAND_TYPE_DISPATCH});
  }
  renodx::utils::command_action::Register(internal::OnDofPass, {.shader_hash = internal::PARTICLE_COMPOSITE, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  renodx::utils::command_action::Register(internal::OnWholePictureDraw, {.command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW | renodx::utils::command_action::COMMAND_TYPE_INDIRECT});
  renodx::utils::command_action::fast::SetGate(internal::OnWholePictureDraw,
                                               {.active = [](reshade::api::command_list*) { return internal::whole_picture.load(std::memory_order_relaxed); }});
  reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::register_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
  reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::register_event<reshade::addon_event::present>(internal::OnPresent);
  // The texture LOD bias. Main view: viewports at the render size, before the 3D's tone mapper.
  twattila::texture_lod_bias::SetMainView([] { return internal::main_view.load(std::memory_order_relaxed); });
  reshade::register_event<reshade::addon_event::bind_viewports>(internal::OnBindViewports);
  reshade::register_event<reshade::addon_event::bind_viewports>(twattila::texture_lod_bias::OnBindViewports);
  reshade::register_event<reshade::addon_event::init_sampler>(twattila::texture_lod_bias::OnInitSampler);
  reshade::register_event<reshade::addon_event::destroy_device>(twattila::texture_lod_bias::OnDestroyDevice);
  reshade::register_event<reshade::addon_event::destroy_sampler>(twattila::texture_lod_bias::OnDestroySampler);
  reshade::register_event<reshade::addon_event::push_descriptors>(twattila::texture_lod_bias::OnPushDescriptors);
}

inline void Uninstall() {
  twattila::reflex::Uninstall();
  renodx::utils::command_action::Unregister(internal::OnTaa);
  renodx::utils::command_action::Unregister(internal::OnParticleComposite);
  renodx::utils::command_action::Unregister(internal::OnDepthOfField);
  renodx::utils::command_action::Unregister(internal::OnDofPass);
  renodx::utils::command_action::fast::ClearGate(internal::OnWholePictureDraw);
  renodx::utils::command_action::Unregister(internal::OnWholePictureDraw);
  reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyResource);
  reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapBufferRegion);
  reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBufferRegion);
  reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBufferRegion);
  reshade::unregister_event<reshade::addon_event::present>(internal::OnPresent);
  reshade::unregister_event<reshade::addon_event::bind_viewports>(internal::OnBindViewports);
  reshade::unregister_event<reshade::addon_event::bind_viewports>(twattila::texture_lod_bias::OnBindViewports);
  reshade::unregister_event<reshade::addon_event::init_sampler>(twattila::texture_lod_bias::OnInitSampler);
  reshade::unregister_event<reshade::addon_event::destroy_device>(twattila::texture_lod_bias::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::destroy_sampler>(twattila::texture_lod_bias::OnDestroySampler);
  reshade::unregister_event<reshade::addon_event::push_descriptors>(twattila::texture_lod_bias::OnPushDescriptors);
  twattila::texture_lod_bias::Shutdown();
  twattila::frame_trace::Uninstall();
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  twattila::frame_generation::OnDestroyDevice(native);
  twattila::reflex::OnDestroyDevice(native);
  const std::unique_lock lock(internal::state.mutex);
  if (internal::state.objects.device.Get() != native) return;
  internal::state.objects = {};
  internal::state.scale_proof = internal::ScaleProof::NONE;
  internal::state.learned_size = {};
  internal::state.uploaded_sizes.clear();
  twattila::dlaa_bridge::Release();
}

}  // namespace twwarhammer3::taa_dlss
