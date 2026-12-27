/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Late light (R-2409): what the game draws over the finished sun light, its battle water first, takes the sun's shadow that falls
// on its own surface, not the one of the ground behind it. Attila 64 under Ray-Traced Shadows Only. After it what the game draws solid in
// a pass of its own (forward_rows.h SOLID: what fades, such as spent arrows, soldiers and siege engines; R-2321, R-3372), which it never shadows: GROUPS.
//
// NVIDIA's order: the opaque picture is lit first, then the see-through surface from its own surface of the same frame, its light
// put on the finished colour (RTXDI FullSample SceneRenderer.cpp:1144-1145, :1632-1643, GlassPass.hlsl:296-312; NRD-Sample 6fac9cc
// NRDSample.cpp:4189 "Composition", then :4220-4221 "Trace transparent"; Remix lights water set to opaque as a solid surface of the frame).
// Here, between the game's first such draw and the first reader of its light buffer:
// 1. The game's draw runs with t49 / t50 null: the surface fully lit in the light buffer.
// 2. Right after it (before it where the game's stencil test can refuse a pixel: the sea, kept out of the ships' insides) the same
//    draw with t49 = 1 in the shader's whole-light build: the surface in full shadow, into `dark`.
//    [NV: GPU Gems 1, chapter 9, 9.2.1 and Listing 9-1: the light in a pass of its own over the ambient] NVIDIA's newer samples
//    shade such a surface in the ray pass; the game's water is its own D3D11 pixel shader, whose inputs stand at
//    that draw alone and which can not trace. Its light is A + visibility x B, so the two draws hold all of it.
// 3. The same draw with our geometry and pixel shader: the surface's depth and its triangle's normal, for the helper. A solid thing's
//    dark draw writes them itself (surface_export.hpp): no draw more, and no list of its vertex shaders.
// 4. At the first copy of the depth or the light, bind of other targets, reader of the light, or another draw over what fades: the helper's request (the
//    rays from that surface), then one full-screen pass mixes lit and dark by its visibility, written whole from a copy of the
//    light, as NVIDIA writes a see-through surface's colour (GlassPass.hlsl:300-312).
// The host's functions (Install) carry what the add-on's other modules know; a frame that misses one condition is today's.

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cstdint>
#include <format>
#include <iterator>
#include <limits>
#include <map>
#include <span>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/command_action_fast.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/state.hpp"
#include "./ask_again.hpp"
#include "./dlaa_bridge.h"
#include "./dxbc.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./late_surface_plane_gs.h"
#include "./late_surface_river_gs.h"
#include "./late_surface_sea_gs.h"
#include "./particle_history.hpp"
#include "./surface_export.hpp"

namespace twattila::late_light {

using Microsoft::WRL::ComPtr;

struct SurfaceTexture {
  ID3D11RenderTargetView* target = nullptr;
  ID3D11ShaderResourceView* view = nullptr;
};

// The bridge's textures of the late request, all of one size, the display's (below 100% the view is their top-left corner).
struct Textures {
  ID3D11RenderTargetView* depth_target = nullptr;  // R32_FLOAT, SV_Position.z
  ID3D11ShaderResourceView* depth = nullptr;
  ID3D11RenderTargetView* surface_target = nullptr;  // R16G16B16A16_SNORM: the triangle's normal toward the camera, w 1 (0: none)
  ID3D11ShaderResourceView* surface = nullptr;
  ID3D11ShaderResourceView* visibility = nullptr;  // R8_UNORM: the sun that arrives (1: all)
  ID3D11ShaderResourceView* tint = nullptr;        // R8G8B8A8_UNORM: rgb 1 - the light's filter, a 1: traced in this request
  ID3D11UnorderedAccessView* tint_target = nullptr;
  ID3D11ShaderResourceView* bounce = nullptr;  // R16G16B16A16_FLOAT: rgb the light the rays bring to a solid thing, w above 0: traced in this request (null: none)
  ID3D11UnorderedAccessView* bounce_target = nullptr;
  ID3D11ShaderResourceView* reflection = nullptr;  // R16G16B16A16_FLOAT, dlaa_bridge.h rt_late_reflection (null: none)
  ID3D11UnorderedAccessView* reflection_target = nullptr;
  ID3D11ShaderResourceView* torches = nullptr;  // R16G16B16A16_FLOAT, dlaa_bridge.h rt_late_torches (null: none)
  ID3D11UnorderedAccessView* torches_target = nullptr;
  // Where a solid thing's dark draws write its surface for those three (surface_export.hpp Target; null: into textures of the group's own).
  std::array<SurfaceTexture, surface_export::TARGETS> solid_surface;
  UINT width = 0;
  UINT height = 0;
};

// What the add-on knows of the frame, asked at each late draw and once at the resolve.
struct Frame {
  uint64_t number = 0;
  bool shadows_only = false;                      // Ray-Traced Shadows Only, on
  bool traced = false;                            // the rays' visibilities are this frame's
  bool occluded = false;                          // `occlusion` was made in this frame
  ID3D11ShaderResourceView* occlusion = nullptr;  // what the forward passes read at t49
  ID3D11ShaderResourceView* tint = nullptr;       // and at t50 (Coloured Shadows; null: none)
  std::array<UINT, 2> render_size = {};
  std::array<float, 3> camera = {};
  // The request's: clip space (its z from the far plane) to a place from the eye. All 0: not known, a solid thing's own normal then stands
  // for its triangle's.
  std::array<float, 16> clip_to_eye = {};
  // The rays' bounce brings the ambient light too, so the game's goes, as the ground's does (rt_scene.hpp OnPathAmbientDraw).
  bool ambient_replaced = false;
  float bounce_strength = 0.f;              // the Light Bounce's, as on the ground (light_bounce_apply.hlsli LB.strength)
  ID3D11ShaderResourceView* sun = nullptr;  // rt_sun.cs_5_0.hlsl's: the game's ambient cube
  ID3D11ShaderResourceView* environment = nullptr;  // the cube the game reflects; with it and `textures.reflection` the rays bring that light
  Textures textures;
};

struct Host {
  Frame (*frame)() = nullptr;
  // The whole-light build of a late pixel shader (the game's hash): the bytes the add-on gives the game, with the shadow on the
  // whole of the sun's light and without our Water Caustics (t51). Those are sun light too, so they fade in the water's own shadow:
  // sun light x visibility, as NVIDIA's (Remix integrator_direct.slangh:234-237). A solid thing's with its surface in SV_Target1 and 2
  // (surface_export.hpp). Empty: none, the draw is today's.
  std::span<const uint8_t> (*whole_light)(uint32_t pixel_shader) = nullptr;
  // Before a write into the bridge's textures: the game's GPU waits for a request whose answer it let go.
  void (*before_shared_writes)(ID3D11DeviceContext* native) = nullptr;
  // The late request of one group (dlaa_bridge.h RT_LATE_*) with what it needs first (under NRD the late surfaces' motion and
  // guides). False: no answer in this frame.
  bool (*trace)(ID3D11DeviceContext* native, uint32_t layer) = nullptr;
  // Before the mix keeps what is bound: the game's bindings back where a moving draw (the sea, a fading thing) left ours. Under NRD the
  // request takes them off in the middle of the mix, which would bind them again behind it.
  void (*restore_bindings)(ID3D11DeviceContext* native) = nullptr;
  // 1 - what the smoke lets through to the late surface of `depth`, where its shadow map stands in for the rays (null: they bring it).
  ID3D11ShaderResourceView* (*smoke)(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth) = nullptr;
  // The game's lighting constants without its ambient cube (rt_scene.hpp WithoutAmbientCube). Null: not made.
  ID3D11Buffer* (*without_ambient)(ID3D11DeviceContext* native, ID3D11Buffer* lighting) = nullptr;
  // And without its environment's reflection (rt_scene.hpp WithoutEnvironment).
  ID3D11Buffer* (*without_environment)(ID3D11DeviceContext* native, ID3D11Buffer* lighting) = nullptr;
};

// What ended the late draws of a frame.
enum class Trigger : uint8_t { NONE,
                               COPY,
                               BIND,
                               READER,
                               DRAW };

// One group's of a frame, for the frame trace's marks and the test.
struct Report {
  uint64_t frame = UINT64_MAX;
  uint32_t draws = 0;         // taken
  uint32_t second_group = 0;  // after its group's resolve: today's
  uint32_t other_blend = 0;   // with another blending than the frame's first, or a solid row's that blends: today's
  bool blended = false;
  Trigger trigger = Trigger::NONE;
  bool answered = false;
};

namespace internal {

constexpr UINT OCCLUSION_SLOT = 49;  // screen_space_shadows' MASK_SLOT, with TINT_SLOT after it
constexpr UINT COMBINE_VIEWS_SLOT = 47;
constexpr UINT CONSTANTS_SLOT = particle_history::CONSTANTS_SLOT;
constexpr UINT8 COLOUR = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;

// The game's vertex shaders of the late waters and the head of their output, which has a geometry shader of its own
// (late_surface.gs_5_0.hlsl; Objects::surfaces).
enum class Head : uint8_t { RIVER,
                            PLANE,
                            SEA };
struct LateVertexShader {
  uint32_t hash = 0;
  Head head = Head::RIVER;
};
// The Dawnless Days ships the river's two under hashes of its own (the same code).
// Then the battle sea's and its Dawnless Days one. First the campaign map's lakes', the plane's head.
constexpr std::array<LateVertexShader, 9> VERTEX_SHADERS = {{{.hash = 0xAC0A011C, .head = Head::PLANE}, {.hash = 0x07E1944B}, {.hash = 0xBD34B0B5}, {.hash = 0xFDFED764}, {.hash = 0xBDB7090D}, {.hash = 0xAFFFF9EC, .head = Head::PLANE}, {.hash = 0x50CBD3EA, .head = Head::PLANE}, {.hash = 0xAB20418F, .head = Head::SEA}, {.hash = 0xF80C6EEE, .head = Head::SEA}}};
// The battle's plane (Water Quality Ultra) and its river, then forward_shadows.hpp's LATE_WATER: the placed water meshes, also the plane
// below Ultra and with the game's shadows off, the river with them off, and the sea at every Water Quality, with them and without.
// One group: the game reads nothing between two waters of a frame (58 of 486 recorded frames have the sea or placed water).
// Last the campaign map's lakes, the one late surface there: they lie at heights of their own (0.49 to 3.41 units in a recorded frame),
// so t49, lifted to the sea's height, is not theirs.
constexpr uint32_t CAMPAIGN_LAKE = 0x197D701E;
constexpr std::array<uint32_t, 13> WATER_PIXEL_SHADERS = {0xC9FBACCB, 0x2E9F5935, 0x2E69BF8E, 0x52228234, 0x5CB9A865,
                                                          0x2BD86A89, 0x108F6C71, 0x301DB1B5, 0x6583F5D8, 0x33758F15,
                                                          0xBEFDC3F9, 0x333ECE21, CAMPAIGN_LAKE};

// What the game draws late and reads together: each group has its own request and denoiser [NV: RTXPT Sample.cpp:3598-3633, one a
// layer], since the game reads the light between them (486 recorded frames: water, reflection pass, fading missiles, overlay).
struct Group {
  UINT light_target = 0;                     // the light's among the draws' targets
  std::array<DXGI_FORMAT, 2> light_formats;  // it may have
  bool solid = false;                        // without an answer it stays as the game drew it, fully lit; its light has an alpha the game blends by
};
constexpr std::array<Group, dlaa_bridge::RT_LATE_LAYERS> GROUPS = {{
    // RT_LATE_WATER, into the light buffer: the game's own, or its RGBA16F twin while the Light Bounce is on (light_bounce.hpp SwitchTwin).
    {.light_target = 3, .light_formats = {DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT}},
    // RT_LATE_SOLID (surface_export.hpp Shaders), into a texture the game lays over its lit scene.
    {.light_target = 0, .light_formats = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT}, .solid = true},
}};
constexpr UINT LIGHT_TARGETS = 4;  // the most a group's draw has up to its light
constexpr uint64_t UNUSED_FRAMES = 600;  // a group's textures go this long after its last draw, as the helper's (HISTORY_FRAMES)
static_assert(std::ranges::all_of(GROUPS, [](const Group& group) { return group.light_target < LIGHT_TARGETS; })
              && surface_export::FIRST_TARGET + surface_export::TARGETS <= LIGHT_TARGETS);

// late_light.hlsli's.
constexpr uint32_t BLENDED = 1;     // the game blends what it draws late into its light
constexpr uint32_t HALF_STEPS = 2;  // the light is R11G11B10_FLOAT
constexpr uint32_t SOLID = 4;       // Group::solid
constexpr uint32_t BOUNCE = 8;      // the rays' bounce comes on it
constexpr uint32_t NO_AMBIENT = 16;  // the game's ambient light is not in the pair
constexpr uint32_t REFLECTION = 32;  // the rays' reflection comes on it, and the game's environment is not in the pair
constexpr uint32_t TORCHES = 64;  // the path-traced torches come on it (the game has none there)
constexpr UINT LIGHTING_SLOT = 10;  // the mix's: the game's own lighting constants
constexpr UINT SAMPLER_SLOT = particle_history::SAMPLER_SLOT;
struct Constants {
  std::array<float, 3> camera = {};
  uint32_t flags = 0;
  float bounce_strength = 0.f;
  std::array<float, 3> fill = {};
};
using FaceRows = std::array<std::array<float, 4>, dxbc::FACE_ROWS>;

// A group's textures, in its light's format; made at its first draw.
struct Layer {
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  AskAgain again;
  frame_history::Target dark;
  frame_history::Target light_copy;  // the light as the mix reads it
  // A solid group's: what its dark draws write beside the light (surface_export.hpp), where the bridge has no textures for it
  // (Textures::solid_surface). Cleared at the present: a target cleared right before a draw loses parts of it (R-2397). In the first
  // frame of new ones a full-screen draw stands for the clear.
  std::array<frame_history::Target, surface_export::TARGETS> surface;
  ComPtr<ID3D11RenderTargetView> cleared;  // DRAWN's target since the last present, until its first draw
};

// Where a solid group's dark draws write its surface: the bridge's textures or its own.
inline std::array<SurfaceTexture, surface_export::TARGETS> SolidSurface(const Textures& textures, const Layer& own) {
  std::array<SurfaceTexture, surface_export::TARGETS> surface = textures.solid_surface;
  if (surface.front().target == nullptr) {
    std::ranges::transform(own.surface, surface.begin(), [](const auto& target) { return SurfaceTexture{.target = target.rtv.Get(), .view = target.srv.Get()}; });
  }
  return surface;
}

struct Objects {
  ComPtr<ID3D11Device> device;
  UINT width = 0;
  UINT height = 0;
  bool made = false;  // all of it for this device and size
  AskAgain again;
  std::array<Layer, GROUPS.size()> layers;
  frame_history::Target all_shadow;
  std::array<ComPtr<ID3D11GeometryShader>, 3> surfaces;  // by Head
  ComPtr<ID3D11PixelShader> surface;
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> not_drawn;  // surface_export.hpp NOT_DRAWN over DRAWN
  ComPtr<ID3D11PixelShader> unpack;  // a solid group's surface into the bridge's
  ComPtr<ID3D11PixelShader> combine;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> face_rows;  // dxbc.hpp FACE_ROWS_SLOT's, of the frame
  ComPtr<ID3D11DepthStencilState> same_depth;  // EQUAL, nothing written
  ComPtr<ID3D11DepthStencilState> no_depth;
  ComPtr<ID3D11BlendState> colour_only;  // the light's alpha stays the game's
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11SamplerState> trilinear;
  std::map<uint32_t, ComPtr<ID3D11PixelShader>> whole_light;  // by the game's hash; null: refused
  // The game's depth as the mix reads it: a view of its own texture, or of a copy where that one takes no view.
  ComPtr<ID3D11Resource> depth_source;
  ComPtr<ID3D11Texture2D> depth_copy;
  ComPtr<ID3D11ShaderResourceView> depth_view;
};

// A group's late draws until their light is mixed: the game's targets, held no longer than that.
struct Pending {
  uint64_t frame = UINT64_MAX;
  uint32_t layer = 0;
  ComPtr<ID3D11Resource> light;
  ComPtr<ID3D11RenderTargetView> light_target;
  ComPtr<ID3D11Resource> depth;
  ComPtr<ID3D11Buffer> lighting;  // Drawn's
  uint32_t flags = 0;  // the mix's (Constants)
};

// The draw between the callback and its post callback.
struct Drawn {
  ID3D11DeviceContext* native = nullptr;
  uint32_t pixel_shader = 0;
  Head head = Head::RIVER;
  uint32_t layer = 0;
  std::array<ID3D11RenderTargetView*, 2> surface_targets = {};   // the bridge's late depth and surface; a solid group's by surface_export::Target
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> shadow_views;  // t49 and t50 as they were bound
  ComPtr<ID3D11Buffer> lighting;  // the game's, where the pair goes without a part of it
  // The game's stencil test can refuse a pixel (the sea's: none inside a ship): both draws go before the game's, under its own depth
  // and stencil test, writing neither. Null: after it, by its depth alone.
  ComPtr<ID3D11DepthStencilState> tested_depth;
  UINT stencil_reference = 0;
};

static Host host;
static bool enabled = true;
static Objects objects;
static Pending pending;
static Drawn drawn;
static std::array<Report, GROUPS.size()> reports;
static std::array<uint64_t, GROUPS.size()> resolved_frames = {UINT64_MAX, UINT64_MAX};
static bool unresolved_logged = false;
static std::atomic_bool waiting = false;
static std::vector<uint32_t> solid_shaders;    // the solid group's, sorted: OnLateDraw asks at each of their draws
static std::map<uint32_t, bool> noted_solids;  // NoteSolid's: the solid shaders drawn so far, and whether a draw of theirs was taken

// A line in the log for the first draw of a solid shader and its first taken one: most were never seen in a recording.
inline void NoteSolid(ID3D11DeviceContext* native, uint32_t pixel_shader, bool taken) {
  const auto [noted, first] = noted_solids.try_emplace(pixel_shader, taken);
  if (!first && (noted->second || !taken)) return;
  noted->second = taken;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11DepthStencilState> depth_state;
  std::array<float, 4> blend_factor = {};
  UINT mask_or_reference = 0;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &mask_or_reference);
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), &mask_or_reference);
  D3D11_RENDER_TARGET_VIEW_DESC target_desc = {};
  D3D11_BLEND_DESC blend_desc = {};
  D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
  if (target) target->GetDesc(&target_desc);
  if (blend) blend->GetDesc(&blend_desc);
  if (depth_state) depth_state->GetDesc(&depth_desc);
  renodx::utils::log::i(std::format("[Total War] Late light: solid shader {:08X} drawn for the first time, {}: target format {}, {}, depth {}.", pixel_shader,
                                    (taken ? "with the rays' sun" : "as the game has it"), static_cast<int>(target_desc.Format),
                                    (blend_desc.RenderTarget[0].BlendEnable != FALSE ? std::format("blended {}/{}/{}", static_cast<int>(blend_desc.RenderTarget[0].SrcBlend), static_cast<int>(blend_desc.RenderTarget[0].DestBlend), static_cast<int>(blend_desc.RenderTarget[0].BlendOp)) : "not blended"),
                                    (depth_desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL ? "written" : "not written")));
}

// The taken draw in full shadow, then its surface, all that is bound for it standing before and after (t49 and t50: null).
template <typename Arguments>
inline void DrawDarkAndSurface(const Arguments& arguments) {
  ID3D11DeviceContext* const native = drawn.native;
  const Group& group = GROUPS.at(drawn.layer);
  const Layer& own = objects.layers[drawn.layer];
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> output_views = {};
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_reference = 0;
  ComPtr<ID3D11GeometryShader> geometry_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11Buffer> constants;
  native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(targets.size()), targets.data(), depth.GetAddressOf(), 0,
                                                    static_cast<UINT>(output_views.size()), output_views.data());
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil_reference);
  native->GSGetShader(geometry_shader.GetAddressOf(), nullptr, nullptr);
  native->PSGetShader(pixel_shader.GetAddressOf(), nullptr, nullptr);
  // Bound for the dark draw, or for the surface's.
  const UINT constants_slot = (group.solid ? dxbc::FACE_ROWS_SLOT : CONSTANTS_SLOT);
  native->PSGetConstantBuffers(constants_slot, 1, constants.GetAddressOf());

  std::array<ID3D11RenderTargetView*, LIGHT_TARGETS> dark_targets = {};
  dark_targets[group.light_target] = own.dark.rtv.Get();
  if (group.solid) {
    static_assert(std::tuple_size_v<decltype(drawn.surface_targets)> == surface_export::TARGETS);
    std::ranges::copy(drawn.surface_targets, dark_targets.begin() + surface_export::FIRST_TARGET);
    // A pixel the game's own rules refuse (its sample mask, alpha to coverage) has none of its depth, so the depth test alone tells.
    native->OMSetBlendState(nullptr, nullptr, UINT_MAX);
    native->PSSetConstantBuffers(constants_slot, 1, objects.face_rows.GetAddressOf());
  }
  native->OMSetRenderTargets(static_cast<UINT>(dark_targets.size()), dark_targets.data(), depth.Get());
  const auto& depth_test = (drawn.tested_depth ? drawn.tested_depth : objects.same_depth);
  native->OMSetDepthStencilState(depth_test.Get(), drawn.stencil_reference);
  native->PSSetShader(objects.whole_light.at(drawn.pixel_shader).Get(), nullptr, 0);
  native->PSSetShaderResources(OCCLUSION_SLOT, 1, objects.all_shadow.srv.GetAddressOf());
  frame_history::DrawAgain(native, arguments);

  if (!group.solid) {
    native->OMSetRenderTargets(static_cast<UINT>(drawn.surface_targets.size()), drawn.surface_targets.data(), depth.Get());
    native->OMSetBlendState(nullptr, nullptr, UINT_MAX);
    native->GSSetShader(objects.surfaces.at(static_cast<size_t>(drawn.head)).Get(), nullptr, 0);
    native->PSSetShader(objects.surface.Get(), nullptr, 0);
    native->PSSetConstantBuffers(constants_slot, 1, objects.constants.GetAddressOf());
    frame_history::DrawAgain(native, arguments);
  }

  native->PSSetConstantBuffers(constants_slot, 1, constants.GetAddressOf());
  native->PSSetShader(pixel_shader.Get(), nullptr, 0);
  native->GSSetShader(geometry_shader.Get(), nullptr, 0);
  native->OMSetDepthStencilState(depth_state.Get(), stencil_reference);
  native->OMSetBlendState(blend.Get(), blend_factor.data(), sample_mask);
  const auto first_view = std::ranges::find_if(output_views, [](auto* view) { return view != nullptr; });
  if (first_view == output_views.end()) {
    native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth.Get());
  } else {
    // The views go above the targets, their counters as they were.
    const auto first = static_cast<UINT>(first_view - output_views.begin());
    std::array<UINT, D3D11_PS_CS_UAV_REGISTER_COUNT> keep_counts = {};
    keep_counts.fill(UINT_MAX);
    native->OMSetRenderTargetsAndUnorderedAccessViews(std::min<UINT>(first, static_cast<UINT>(targets.size())), targets.data(), depth.Get(), first,
                                                      static_cast<UINT>(output_views.size()) - first, output_views.data() + first, keep_counts.data());
  }
  ID3D11ShaderResourceView* const lit = nullptr;
  native->PSSetShaderResources(OCCLUSION_SLOT, 1, &lit);
  for (auto* target : targets) {
    if (target != nullptr) target->Release();
  }
  for (auto* view : output_views) {
    if (view != nullptr) view->Release();
  }
}

// A full-screen pass over the view; DrawState puts the game's state back.
inline void BindFullScreen(ID3D11DeviceContext* native, const std::array<UINT, 2>& size) {
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(size[0]), .Height = static_cast<float>(size[1]), .MaxDepth = 1.f};
  native->RSSetViewports(1, &viewport);
  native->RSSetState(objects.rasterizer.Get());
  native->IASetInputLayout(nullptr);
  native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  native->VSSetShader(objects.full_screen.Get(), nullptr, 0);
  native->HSSetShader(nullptr, nullptr, 0);
  native->DSSetShader(nullptr, nullptr, 0);
  native->GSSetShader(nullptr, nullptr, 0);
  native->OMSetDepthStencilState(objects.no_depth.Get(), 0);
}

// Before a late draw: whether it is taken. All is asked before anything is bound; not taken, the draw is exactly today's.
template <typename Arguments>
inline bool BeforeDraw(ID3D11DeviceContext* native, uint32_t pixel_shader, uint32_t vertex_shader, const Arguments& arguments) {
  if (!enabled) return false;
  const uint32_t layer = (std::ranges::find(WATER_PIXEL_SHADERS, pixel_shader) != WATER_PIXEL_SHADERS.end() ? dlaa_bridge::RT_LATE_WATER : dlaa_bridge::RT_LATE_SOLID);
  const Group& group = GROUPS.at(layer);
  // The campaign's sea has its shadow at its own draw (forward_shadows.hpp CAMPAIGN_SEA); its figures fade as the battle's do.
  if (!group.solid && pixel_shader != CAMPAIGN_LAKE && frame_history::campaign_frames.load(std::memory_order_relaxed) != 0) return false;
  if (!frame_history::MainViewport(native)) return false;
  const Frame frame = host.frame();
  if (!frame.shadows_only) return false;
  if (!frame.traced) return false;
  if (!frame.occluded) return false;
  const Textures& textures = frame.textures;
  if (textures.depth_target == nullptr || textures.surface_target == nullptr || textures.visibility == nullptr || textures.tint_target == nullptr) return false;
  Head head = Head::RIVER;
  if (!group.solid) {
    const auto known = std::ranges::find(VERTEX_SHADERS, vertex_shader, &LateVertexShader::hash);
    if (known == VERTEX_SHADERS.end()) return false;
    head = known->head;
  }
  Report& report = reports[layer];
  if (report.frame != frame.number) report = {.frame = frame.number};
  // Its own group mixed already, or another one that still waits: the game read nothing between the two, which no recorded frame does.
  if (resolved_frames[layer] == frame.number || (pending.frame == frame.number && pending.layer != layer)) {
    ++report.second_group;
    if (frame_trace::Tracing()) frame_trace::Mark("late light: a draw after its mix, left as it was");
    return false;
  }
  // The dark and surface draws find this draw by its own depth: without a depth write the lit water would stay as it is.
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_reference = 0;
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil_reference);
  D3D11_DEPTH_STENCIL_DESC depth_state_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
  if (depth_state) depth_state->GetDesc(&depth_state_desc);
  if (depth_state_desc.DepthEnable == FALSE || depth_state_desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ALL) return false;
  // Without independent blending the first target's rules are all targets'.
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  D3D11_BLEND_DESC blend_desc = {.RenderTarget = {{.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL}}};
  if (blend) blend->GetDesc(&blend_desc);
  const auto& blend_rules = blend_desc.RenderTarget[blend_desc.IndependentBlendEnable != FALSE ? group.light_target : 0];
  // ONE and ZERO by ADD is a solid thing's plain write, blending or not [NV: Remix rtx_instance_manager.cpp:893-897, "Opaque Alias"]. A
  // water's `dark` begins at +INF, which a factor of 0 need not take away.
  const bool blended = blend_rules.BlendEnable != FALSE
                       && (!group.solid || blend_rules.SrcBlend != D3D11_BLEND_ONE || blend_rules.DestBlend != D3D11_BLEND_ZERO || blend_rules.BlendOp != D3D11_BLEND_OP_ADD);
  // A solid shader's draw that blends is no surface of its own: as every blended thing it keeps the game's light [NV: Remix tells the two
  // apart by the draw's blend state too, rtx_instance_manager.cpp:887-905 and :1033 isBlendingDisabled].
  if (group.solid && (blended || (blend_rules.RenderTargetWriteMask & COLOUR) != COLOUR)) {
    ++report.other_blend;
    return false;
  }

  std::array<ComPtr<ID3D11RenderTargetView>, LIGHT_TARGETS> targets;
  ComPtr<ID3D11DepthStencilView> depth_target;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets[0].GetAddressOf(), depth_target.GetAddressOf());
  const auto& light_target = targets[group.light_target];
  if (!light_target || !depth_target) return false;
  ComPtr<ID3D11Resource> light;
  ComPtr<ID3D11Resource> depth;
  light_target->GetResource(light.GetAddressOf());
  depth_target->GetResource(depth.GetAddressOf());
  ComPtr<ID3D11Texture2D> light_texture;
  ComPtr<ID3D11Texture2D> depth_texture;
  if (FAILED(light.As(&light_texture)) || FAILED(depth.As(&depth_texture))) return false;
  D3D11_TEXTURE2D_DESC light_desc = {};
  D3D11_TEXTURE2D_DESC depth_desc = {};
  light_texture->GetDesc(&light_desc);
  depth_texture->GetDesc(&depth_desc);
  if (std::ranges::find(group.light_formats, light_desc.Format) == group.light_formats.end()) return false;
  if (light_desc.SampleDesc.Count != 1) return false;
  // Never against the render size: below 100% the view is the targets' top-left corner.
  if (light_desc.Width != depth_desc.Width || light_desc.Height != depth_desc.Height) return false;
  if (light_desc.Width != textures.width || light_desc.Height != textures.height) return false;

  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (objects.device != device || objects.width != light_desc.Width || objects.height != light_desc.Height) {
    objects = {.device = device, .width = light_desc.Width, .height = light_desc.Height};
  }
  if (!objects.made) {
    if (objects.again.Waits(frame.number)) return false;
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(Constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_BUFFER_DESC face_rows_desc = {.ByteWidth = sizeof(FaceRows), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_DEPTH_STENCIL_DESC same_depth = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_EQUAL};
    const D3D11_DEPTH_STENCIL_DESC no_depth = {.DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_ALWAYS};
    const D3D11_BLEND_DESC colour_only = {
        .RenderTarget = {{.SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                          .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = COLOUR}}};
    const D3D11_RASTERIZER_DESC rasterizer = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    const D3D11_SAMPLER_DESC trilinear = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    objects.made =
        frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, DXGI_FORMAT_R8_UNORM, &objects.all_shadow)
        && SUCCEEDED(device->CreateGeometryShader(__late_surface_river_gs, std::size(__late_surface_river_gs), nullptr, objects.surfaces[static_cast<size_t>(Head::RIVER)].ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateGeometryShader(__late_surface_plane_gs, std::size(__late_surface_plane_gs), nullptr, objects.surfaces[static_cast<size_t>(Head::PLANE)].ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateGeometryShader(__late_surface_sea_gs, std::size(__late_surface_sea_gs), nullptr, objects.surfaces[static_cast<size_t>(Head::SEA)].ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreatePixelShader(__late_surface.data(), __late_surface.size(), nullptr, objects.surface.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateVertexShader(__light_bounce_vs.data(), __light_bounce_vs.size(), nullptr, objects.full_screen.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreatePixelShader(__late_not_drawn.data(), __late_not_drawn.size(), nullptr, objects.not_drawn.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreatePixelShader(__late_unpack.data(), __late_unpack.size(), nullptr, objects.unpack.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreatePixelShader(__late_combine.data(), __late_combine.size(), nullptr, objects.combine.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, objects.constants.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateBuffer(&face_rows_desc, nullptr, objects.face_rows.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateDepthStencilState(&same_depth, objects.same_depth.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateDepthStencilState(&no_depth, objects.no_depth.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateBlendState(&colour_only, objects.colour_only.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateRasterizerState(&rasterizer, objects.rasterizer.ReleaseAndGetAddressOf()))
        && SUCCEEDED(device->CreateSamplerState(&trilinear, objects.trilinear.ReleaseAndGetAddressOf()));
    if (!objects.made) {
      if (objects.again.Failed(frame.number)) {
        renodx::utils::log::e("[Total War] Late light: its textures or shaders could not be made at ", light_desc.Width, " x ", light_desc.Height,
                              ": the water keeps the light it had until they can.");
      }
      return false;
    }
    constexpr std::array<float, 4> ALL_SHADOW = {1.f, 1.f, 1.f, 1.f};
    native->ClearRenderTargetView(objects.all_shadow.rtv.Get(), ALL_SHADOW.data());
  }
  Layer& own = objects.layers[layer];
  if (own.format != light_desc.Format) {
    own = {.format = light_desc.Format};
  }
  const bool own_surface = group.solid && textures.solid_surface.front().target == nullptr;
  if (!own_surface) {
    own.surface = {};
  }
  if (!own.light_copy.srv || (own_surface && !own.surface.front().rtv)) {
    if (own.again.Waits(frame.number)) return false;
    bool made = frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, light_desc.Format, &own.dark)
                && frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, light_desc.Format, &own.light_copy);
    for (size_t target = 0; own_surface && made && target < own.surface.size(); ++target) {
      made = frame_history::MakeTarget(device.Get(), light_desc.Width, light_desc.Height, surface_export::FORMATS[target], &own.surface[target]);
    }
    if (!made) {
      if (own.again.Failed(frame.number)) {
        renodx::utils::log::e("[Total War] Late light: no textures for the light of ", (group.solid ? "solid things" : "the water"), " at ", light_desc.Width, " x ",
                              light_desc.Height, ": it stays as it was until they can be made.");
      }
      own.dark = {};
      own.light_copy = {};
      own.surface = {};
      return false;
    }
  }
  const std::array<SurfaceTexture, surface_export::TARGETS> solid_surface = SolidSurface(textures, own);
  const auto [whole_light, added] = objects.whole_light.try_emplace(pixel_shader);
  if (added) {
    const std::span<const uint8_t> code = host.whole_light(pixel_shader);
    if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, whole_light->second.GetAddressOf()))) {
      renodx::utils::log::e(std::format("[Total War] Late light: no build of shader {:08X} with the shadow on the whole light: it stays as it was.", pixel_shader));
    }
  }
  if (!whole_light->second) return false;
  if (objects.depth_source != depth) {
    objects.depth_source = depth;
    objects.depth_copy.Reset();
    objects.depth_view.Reset();
    const auto [copy_format, read_format] = frame_history::DepthFormats(depth_desc.Format);
    if ((depth_desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0) {
      depth_desc.Format = copy_format;
      depth_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      depth_desc.MiscFlags = 0;
      device->CreateTexture2D(&depth_desc, nullptr, objects.depth_copy.GetAddressOf());
      depth_texture = objects.depth_copy;
    }
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = read_format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    if (!depth_texture || FAILED(device->CreateShaderResourceView(depth_texture.Get(), &view_desc, objects.depth_view.GetAddressOf()))) {
      renodx::utils::log::e("[Total War] Late light: the depth (format ", static_cast<int>(depth_desc.Format), ") can not be read: what is drawn late keeps the light it had.");
    }
  }
  if (!objects.depth_view) return false;
  ComPtr<ID3D11DepthStencilState> tested_depth;  // Drawn's
  // Front faces alone: the river refuses its backs (they leave no depth), and has no depth-only draw before it to go behind.
  if (!group.solid && depth_state_desc.StencilEnable != FALSE && depth_state_desc.FrontFace.StencilFunc != D3D11_COMPARISON_ALWAYS) {
    depth_state_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth_state_desc.StencilWriteMask = 0;
    // The runtime hands out one object for each kind of state.
    if (FAILED(device->CreateDepthStencilState(&depth_state_desc, tested_depth.GetAddressOf()))) return false;
  }

  const bool first = pending.frame != frame.number;
  const bool bounced = group.solid && textures.bounce != nullptr && frame.sun != nullptr;
  const bool reflected = group.solid && textures.reflection != nullptr && frame.environment != nullptr;
  const uint32_t flags = (first ? ((blended ? BLENDED : 0u) | (light_desc.Format == DXGI_FORMAT_R11G11B10_FLOAT ? HALF_STEPS : 0u) | (group.solid ? SOLID : 0u)
                                   | (bounced ? BOUNCE : 0u) | (bounced && frame.ambient_replaced ? NO_AMBIENT : 0u) | (reflected ? REFLECTION : 0u)
                                   | ((group.solid && textures.torches != nullptr) ? TORCHES : 0u))
                                : pending.flags);
  ComPtr<ID3D11Buffer> lighting;  // Drawn's
  ID3D11Buffer* pair_lighting = nullptr;
  if ((flags & (NO_AMBIENT | REFLECTION)) != 0) {
    native->PSGetConstantBuffers(surface_export::LightingSlot(pixel_shader), 1, lighting.GetAddressOf());
    pair_lighting = lighting.Get();
    if ((flags & NO_AMBIENT) != 0) {
      pair_lighting = host.without_ambient(native, pair_lighting);
    }
    if ((flags & REFLECTION) != 0) {
      pair_lighting = host.without_environment(native, pair_lighting);
    }
    if (pair_lighting == nullptr) return false;
  }

  if (first) {
    pending = {.frame = frame.number, .layer = layer, .light = light, .light_target = light_target, .depth = depth, .lighting = lighting, .flags = flags};
    report.blended = blended;
    host.before_shared_writes(native);
    if (group.solid) {
      if (own.cleared.Get() != solid_surface[surface_export::DRAWN].target) {
        const particle_history::DrawState kept(native);
        BindFullScreen(native, {light_desc.Width, light_desc.Height});
        native->PSSetShader(objects.not_drawn.Get(), nullptr, 0);
        native->OMSetBlendState(nullptr, nullptr, UINT_MAX);
        native->OMSetRenderTargets(1, &solid_surface[surface_export::DRAWN].target, nullptr);
        native->Draw(3, 0);
      }
      own.cleared.Reset();
      // dxbc.hpp FACE_ROWS_SLOT's: a pixel's place from the eye is dot(row.xyz, float3(SV_Position.xy, 1)) x its view depth [NV: RTXDI
      // FullSample GBufferHelpers.hlsli:101-113 viewDepthToWorldPos]. From the eye a clip space's z has no share in the way.
      FaceRows face_rows = {};
      for (size_t axis = 0; axis < face_rows.size(); ++axis) {
        const std::span<const float, 4> way(frame.clip_to_eye.data() + (4 * axis), 4);
        face_rows[axis] = {way[0] * 2.f / static_cast<float>(frame.render_size[0]), way[1] * -2.f / static_cast<float>(frame.render_size[1]), way[3] - way[0] + way[1], 0.f};
      }
      native->UpdateSubresource(objects.face_rows.Get(), 0, nullptr, &face_rows, 0, 0);
    } else {
      constexpr std::array<float, 4> NONE = {};
      native->ClearRenderTargetView(textures.surface_target, NONE.data());
      if (blended) {
        // Lit and dark are then both the blend over the same light, the one before this draw.
        native->CopyResource(own.dark.texture.Get(), light.Get());
      } else {
        constexpr float FARTHEST = std::numeric_limits<float>::infinity();
        constexpr std::array<float, 4> NOT_DRAWN = {FARTHEST, FARTHEST, FARTHEST, FARTHEST};
        native->ClearRenderTargetView(own.dark.rtv.Get(), NOT_DRAWN.data());
      }
    }
    const Constants constants = {.camera = frame.camera, .flags = flags, .bounce_strength = frame.bounce_strength};
    native->UpdateSubresource(objects.constants.Get(), 0, nullptr, &constants, 0, 0);
    waiting.store(true, std::memory_order_relaxed);
  } else if (report.blended != blended) {
    // `dark` began for the other kind.
    ++report.other_blend;
    return false;
  }
  ++report.draws;
  drawn = {.native = native,
           .pixel_shader = pixel_shader,
           .head = head,
           .layer = layer,
           .surface_targets = {(group.solid ? solid_surface[surface_export::MATERIAL].target : textures.depth_target),
                               (group.solid ? solid_surface[surface_export::DRAWN].target : textures.surface_target)},
           .lighting = lighting,
           .tested_depth = tested_depth,
           .stencil_reference = stencil_reference};
  if (pair_lighting != nullptr) {
    native->PSSetConstantBuffers(surface_export::LightingSlot(pixel_shader), 1, &pair_lighting);
  }
  native->PSGetShaderResources(OCCLUSION_SLOT, static_cast<UINT>(drawn.shadow_views.size()), drawn.shadow_views[0].GetAddressOf());
  constexpr std::array<ID3D11ShaderResourceView*, 2> LIT = {};
  native->PSSetShaderResources(OCCLUSION_SLOT, static_cast<UINT>(LIT.size()), LIT.data());
  if (drawn.tested_depth) {
    DrawDarkAndSurface(arguments);
  }
  return true;
}

// After a taken draw: its dark and surface draws where they did not go before it, then t49, t50 and the game's lighting back.
template <typename Arguments>
inline void AfterDraw(const Arguments& arguments) {
  if (!drawn.tested_depth) {
    DrawDarkAndSurface(arguments);
  }
  drawn.native->PSSetShaderResources(OCCLUSION_SLOT, static_cast<UINT>(drawn.shadow_views.size()), drawn.shadow_views[0].GetAddressOf());
  if (drawn.lighting) {
    drawn.native->PSSetConstantBuffers(surface_export::LightingSlot(drawn.pixel_shader), 1, drawn.lighting.GetAddressOf());
  }
  drawn = {};
}

// The frame's late light: the request, then the mix into the light buffer, once, before its first reader.
inline void Resolve(ID3D11DeviceContext* native, Trigger trigger) {
  waiting.store(false, std::memory_order_relaxed);
  const Pending late = std::exchange(pending, {});
  const Frame frame = host.frame();
  if (late.frame != frame.number) return;
  resolved_frames[late.layer] = late.frame;
  Report& report = reports[late.layer];
  const Group& group = GROUPS.at(late.layer);
  const Layer& own = objects.layers[late.layer];
  report.trigger = trigger;
  const Textures& textures = frame.textures;
  const std::array<SurfaceTexture, surface_export::TARGETS> solid_surface = SolidSurface(textures, own);
  host.restore_bindings(native);
  const particle_history::DrawState kept(native);
  // The late surfaces' targets are read from here on.
  native->OMSetRenderTargets(0, nullptr, nullptr);
  if (objects.depth_copy) native->CopyResource(objects.depth_copy.Get(), late.depth.Get());
  host.before_shared_writes(native);
  if (group.solid) {
    const std::array<ID3D11ShaderResourceView*, 3> drawn_views = {solid_surface[surface_export::MATERIAL].view, solid_surface[surface_export::DRAWN].view, objects.depth_view.Get()};
    const std::array<ID3D11RenderTargetView*, 2> surface_targets = {textures.depth_target, textures.surface_target};
    BindFullScreen(native, frame.render_size);
    native->PSSetShader(objects.unpack.Get(), nullptr, 0);
    native->PSSetShaderResources(COMBINE_VIEWS_SLOT, static_cast<UINT>(drawn_views.size()), drawn_views.data());
    native->OMSetBlendState(nullptr, nullptr, UINT_MAX);
    native->OMSetRenderTargets(static_cast<UINT>(surface_targets.size()), surface_targets.data(), nullptr);
    native->Draw(3, 0);
    native->OMSetRenderTargets(0, nullptr, nullptr);
  }
  // An old answer never shows: the helper writes alpha 1 where it traced.
  constexpr std::array<float, 4> NOT_TRACED = {};
  native->ClearUnorderedAccessViewFloat(textures.tint_target, NOT_TRACED.data());
  if ((late.flags & BOUNCE) != 0 && textures.bounce_target != nullptr) {
    native->ClearUnorderedAccessViewFloat(textures.bounce_target, NOT_TRACED.data());
  }
  if ((late.flags & REFLECTION) != 0 && textures.reflection_target != nullptr) {
    native->ClearUnorderedAccessViewFloat(textures.reflection_target, NOT_TRACED.data());
  }
  if ((late.flags & TORCHES) != 0 && textures.torches_target != nullptr) {
    native->ClearUnorderedAccessViewFloat(textures.torches_target, NOT_TRACED.data());
  }
  report.answered = host.trace(native, late.layer);
  ID3D11ShaderResourceView* const smoke = report.answered ? host.smoke(native, textures.depth) : nullptr;
  native->CopyResource(own.light_copy.texture.Get(), late.light.Get());

  const std::array<ID3D11ShaderResourceView*, 17> views = {
      own.light_copy.srv.Get(), frame.occlusion, frame.tint, textures.surface, textures.depth,
      objects.depth_view.Get(), own.dark.srv.Get(), textures.visibility, textures.tint, smoke,
      solid_surface[surface_export::MATERIAL].view, solid_surface[surface_export::DRAWN].view, textures.bounce, frame.sun,
      textures.reflection, frame.environment, textures.torches};
  static_assert(COMBINE_VIEWS_SLOT + std::tuple_size_v<decltype(views)> == particle_history::KEPT_VIEWS, "the views DrawState puts back");
  BindFullScreen(native, frame.render_size);
  native->PSSetShader(objects.combine.Get(), nullptr, 0);
  native->PSSetShaderResources(COMBINE_VIEWS_SLOT, static_cast<UINT>(views.size()), views.data());
  native->PSSetConstantBuffers(CONSTANTS_SLOT, 1, objects.constants.GetAddressOf());
  native->PSSetConstantBuffers(LIGHTING_SLOT, 1, late.lighting.GetAddressOf());
  native->PSSetConstantBuffers(dxbc::FACE_ROWS_SLOT, 1, objects.face_rows.GetAddressOf());
  native->PSSetSamplers(SAMPLER_SLOT, 1, objects.trilinear.GetAddressOf());
  native->OMSetBlendState(objects.colour_only.Get(), nullptr, UINT_MAX);
  native->OMSetRenderTargets(1, late.light_target.GetAddressOf(), nullptr);
  native->Draw(3, 0);
  if (frame_trace::Tracing()) {
    constexpr std::array<std::string_view, 5> TRIGGER_NAMES = {"nothing", "a copy", "a bind", "its reader", "another draw"};
    frame_trace::Mark(std::format("late light, {}: {} draws mixed at {}{}, {} left for their other blending, the helper {}", (group.solid ? "solid things" : "water"), report.draws,
                                  TRIGGER_NAMES.at(static_cast<size_t>(trigger)), (report.blended ? " (the game blends)" : ""), report.other_blend,
                                  (report.answered ? "answered" : "did not answer")));
  }
}

// Before a draw that is not taken: over a solid group's picture it ends the group, for the mix writes that picture whole and would take
// away what was laid over it. As NVIDIA's order: the see-through goes on the finished light of the solid (rtx_composite.cpp, the head of this file).
inline void OnOtherDraw(ID3D11DeviceContext* native) {
  if (!waiting.load(std::memory_order_relaxed) || !GROUPS.at(pending.layer).solid) return;
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  if (!target) return;
  ComPtr<ID3D11Resource> picture;
  target->GetResource(picture.GetAddressOf());
  if (picture != pending.light) return;
  // The depth alone leaves the picture as it is.
  ComPtr<ID3D11PixelShader> pixel_shader;
  native->PSGetShader(pixel_shader.GetAddressOf(), nullptr, nullptr);
  if (!pixel_shader) return;
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  if (blend) {
    D3D11_BLEND_DESC blend_desc = {};
    blend->GetDesc(&blend_desc);
    if (blend_desc.RenderTarget[0].RenderTargetWriteMask == 0) return;
  }
  Resolve(native, Trigger::DRAW);
}

}  // namespace internal

// The late draws' callback: registered after everything else that binds for them (their caustics, clarity and bed stand then).
constexpr auto OnLateDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    // The runtime's own context: the module's draws raise no event of ReShade's.
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
    const uint32_t vertex_shader = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::vertex_shader);
    const bool taken = internal::BeforeDraw(native, command.matched_shader_hash, vertex_shader, command.arguments);
    if (std::ranges::find(internal::WATER_PIXEL_SHADERS, command.matched_shader_hash) == internal::WATER_PIXEL_SHADERS.end()) {
      internal::NoteSolid(native, command.matched_shader_hash, taken);
    }
    if (!taken) {
      internal::OnOtherDraw(native);
      return {};
    }
    return {.post_callback = [](Context& post, const void*) { internal::AfterDraw(post.arguments); }};
  }
};

// Whether late light waits for its mix: asked first at each trigger, all a frame without late draws pays.
inline bool Waiting() { return internal::waiting.load(std::memory_order_relaxed); }

// Every draw while late light waits, but the solid group's own, which OnLateDraw asks.
constexpr auto OnEveryDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!Waiting()) return {};
  if constexpr (Context::ArgumentType::COMMAND_TYPE != renodx::utils::command_action::COMMAND_TYPE_INDIRECT) {
    if (std::ranges::binary_search(internal::solid_shaders, renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader))) return {};
  }
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    internal::OnOtherDraw(native);
  }
  return {};
};

// The triggers, each at its place in the add-on.
// The game copies `source` (the depth, or the light buffer: a copy reads it without a bind).
inline void OnCopy(ID3D11DeviceContext* native, ID3D11Resource* source) {
  if (!Waiting()) return;
  if (source == internal::pending.depth.Get() || source == internal::pending.light.Get()) {
    internal::Resolve(native, Trigger::COPY);
  }
}

// The game bound render targets: any but the late draws' own light buffer and depth end them.
inline void OnBind(ID3D11DeviceContext* native) {
  if (!Waiting()) return;
  std::array<ComPtr<ID3D11RenderTargetView>, internal::LIGHT_TARGETS> targets;
  ComPtr<ID3D11DepthStencilView> depth_target;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets[0].GetAddressOf(), depth_target.GetAddressOf());
  ComPtr<ID3D11Resource> light;
  ComPtr<ID3D11Resource> depth;
  if (const auto& light_target = targets[internal::GROUPS.at(internal::pending.layer).light_target]; light_target) light_target->GetResource(light.GetAddressOf());
  if (depth_target) depth_target->GetResource(depth.GetAddressOf());
  if (light != internal::pending.light || depth != internal::pending.depth) {
    // The sea's depth-only draw and the ships' stencil bodies can stand between two waters: the G-buffer's targets without the light,
    // on the waters' depth. They read neither, so the group goes on (no recorded frame has bodies and placed water: the order is not known).
    // One target alone is the picture of what fades: its sun waits for this mix.
    ComPtr<ID3D11Resource> first;
    if (targets[0] && targets[1]) {
      targets[0]->GetResource(first.GetAddressOf());
    }
    if (!internal::GROUPS.at(internal::pending.layer).solid && !light && first && first != internal::pending.light && depth == internal::pending.depth) return;
    internal::Resolve(native, Trigger::BIND);
  }
}

// The game's first pass that reads the light buffer (its reflection pass), before it reads.
inline void OnReader(ID3D11DeviceContext* native) {
  if (Waiting()) {
    internal::Resolve(native, Trigger::READER);
  }
}

// At each present: late light still waiting was never mixed, which no known frame does.
inline void OnPresent() {
  if (internal::objects.device) {
    // Another size of the bridge's textures, its late ones gone (the bridge itself stays at its size for DLSS) or Shadows Only off:
    // nothing of ours, the game's depth buffer among it, waits for a water that may never come.
    const Frame frame = internal::host.frame();
    if (!frame.shadows_only || frame.textures.depth_target == nullptr || frame.textures.width != internal::objects.width
        || frame.textures.height != internal::objects.height) {
      internal::objects = {};
    }
    // Most maps have no water and most views nothing that fades [NV: RTXPT Sample.cpp:2797, "clean up the memory if not used"].
    for (size_t layer = 0; layer < internal::GROUPS.size(); ++layer) {
      auto& own = internal::objects.layers[layer];
      if (internal::reports[layer].frame + internal::UNUSED_FRAMES < frame.number) {
        own = {};
      }
      if (!internal::GROUPS[layer].solid || own.format == DXGI_FORMAT_UNKNOWN) continue;
      ID3D11RenderTargetView* const drawn = internal::SolidSurface(frame.textures, own)[surface_export::DRAWN].target;
      if (own.cleared.Get() == drawn) continue;
      own.cleared = drawn;
      if (drawn == nullptr) continue;
      ComPtr<ID3D11DeviceContext> native;
      internal::objects.device->GetImmediateContext(native.GetAddressOf());
      internal::host.before_shared_writes(native.Get());
      constexpr std::array<float, 4> NOT_DRAWN = {surface_export::NOT_DRAWN};
      native->ClearRenderTargetView(drawn, NOT_DRAWN.data());
    }
  }
  if (!internal::waiting.exchange(false, std::memory_order_relaxed)) return;
  const uint32_t layer = std::exchange(internal::pending, {}).layer;
  if (!std::exchange(internal::unresolved_logged, true)) {
    renodx::utils::log::e("[Total War] Late light: a frame ended before the light of its ", (internal::GROUPS.at(layer).solid ? "solid things" : "water"), " was mixed (",
                          internal::reports[layer].draws, " draws).");
  }
}

// The draws, trigger and answer of the last frame with a late draw (its `frame`), for the test.
inline const Report& LastReport(uint32_t layer = dlaa_bridge::RT_LATE_WATER) { return internal::reports.at(layer); }

inline void Release() {
  internal::waiting.store(false, std::memory_order_relaxed);
  internal::pending = {};
  internal::drawn = {};
  internal::objects = {};
}

// The game's device is going away: the module's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (internal::objects.device.Get() == native) Release();
}

// After every other callback of the late draws (rt_scene::InstallShadowReaders, water_effects::OnWaterDraw, OnWaterBed). Test
// only: RENODX_TW_LATE_LIGHT=0, the shadow of the ground under the water as before.
inline void Install(const Host& host) {
  internal::host = host;
  std::array<char, 2> value = {};
  internal::enabled = !(GetEnvironmentVariableA("RENODX_TW_LATE_LIGHT", value.data(), static_cast<DWORD>(value.size())) == 1 && value[0] == '0');
  const auto take = [](uint32_t shader_hash) {
    renodx::utils::command_action::Register(OnLateDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  };
  std::ranges::for_each(internal::WATER_PIXEL_SHADERS, take);
  // The solid things' light alone waits for the switch: their surface serves Ray Reconstruction without it.
  if (surface_export::Asked()) {
    internal::solid_shaders = surface_export::Shaders();
    std::ranges::sort(internal::solid_shaders);
    std::ranges::for_each(internal::solid_shaders, take);
    renodx::utils::command_action::Register(OnEveryDraw, {.shader_hash = 0u, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW | renodx::utils::command_action::COMMAND_TYPE_INDIRECT});
    renodx::utils::command_action::fast::SetGate(OnEveryDraw, {.active = [](reshade::api::command_list*) { return Waiting(); }});
  }
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(OnLateDraw);
  renodx::utils::command_action::fast::ClearGate(OnEveryDraw);
  renodx::utils::command_action::Unregister(OnEveryDraw);
  Release();
}

}  // namespace twattila::late_light
