/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <format>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/bitwise.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/resource.hpp"
#include "../../utils/vtable.hpp"
#include "./dlaa_bridge.hpp"

// Frame generation (Experimental) for the D3D11 games, presented by the 64-bit helper (dlaa_helper/fg_d3d12.hpp: a child
// window over the game's, the game's own swap chain still presenting underneath; fg_proxy_d3d12.hpp the same with AMD's
// FSR or Intel's XeSS, Attila's choice) [OURS: DLSS-G has no D3D11 path (Streamline ProgrammingGuideDLSS_G.md:185-186
// eD3D12Supported / eVulkanSupported) and runs 64-bit only; the D3D11 games present through the 64-bit helper]. DLAA
// (anti_aliasing.hpp) keeps each frame's HUD-less image (the tone mapper's output after DLAA, before the UI, drawn there
// through the addon's swap chain shader into the swap chain's format: KeepFrame) with its depth, motion and camera; after
// ReShade drew its overlay (reshade_present) the back buffer is copied and the helper presents both (dlaa_bridge.hpp
// PresentFrame). Needs DLAA or DLSS and a windowed or borderless game. Streamline takes no scRGB: an scRGB swap chain's
// frames go to the helper as HDR10, or as SDR while the addon sends SDR on it (Install's shaders).
namespace twattila::frame_generation {

using Microsoft::WRL::ComPtr;

struct Settings {
  uint32_t multiplier = 0;  // frames presented per rendered frame (2-6; 1: Dynamic, up to the display's refresh rate or the limit); 0: off
  bool reflex_boost = false;
  uint32_t frame_limit = 0;  // Reflex's or Xe Low Latency's frame rate limit, frames per second (0: none)
  uint32_t preset = 0;       // NVIDIA's A-C as 1-3 (0: the driver's)
  bool hud_recomposition = true;
  bool hud_layer = false;   // the HUD's own opacity goes to frame generation (InstallHudLayer's games)
  bool hud_layer_shown = false;  // as it holds in the shown picture; false: as its draws left it, NVIDIA's plugin's way (HudLayer)
  uint32_t debug_view = 0;  // what the helper presents: 1 the HUD-less image, 2 the UI layer tinted (0: the frame)
  bool sdr_output = false;  // the frames are SDR (gamma 2.2), whatever the swap chain's format
};

// A frame's DLAA inputs (their size and jitter, the depth and motion are the bridge's) and its camera (row vectors,
// without the jitter; position, right, up, forward; near and far).
struct Inputs {
  uint32_t width = 0;
  uint32_t height = 0;
  float jitter_x = 0.f;
  float jitter_y = 0.f;
  bool reset = false;
  std::array<float, 16> view_to_clip = {};
  std::array<float, 16> view_projection = {};
  std::array<float, 16> previous_view_projection = {};
  std::array<float, 12> camera = {};
  std::array<float, 3> world = {};  // dlaa_bridge.h fg_world
  float near_plane = 0.f;
  float far_plane = 0.f;
  bool motion = false;  // frame generation's own motion vectors were written too (dlaa_bridge::Bridge::fg_motion)
};

// The output pass that reads the finished picture bent by the game's heat haze (the Total War tone mappers' Distortion): its slots.
struct HazePass {
  std::span<const uint8_t> code;    // fg_haze.cs_5_0.hlsl's
  UINT texture_slot = 0;
  UINT sampler_slot = 3;
  const float* strength = nullptr;  // the Distortion slider (kept while installed)
};

// The camera's part of `inputs` from matrices as the registers hold them (column vectors, row by row; without the jitter;
// `view`'s rows: the camera's axes): the helper takes row vectors, their transposes.
inline void SetCamera(Inputs* inputs, const std::array<float, 16>& projection, const std::array<float, 16>& view,
                      const std::array<float, 16>& view_projection, const std::array<float, 16>& previous_view_projection,
                      const std::array<float, 3>& position) {
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      inputs->view_to_clip[column * 4 + row] = projection[row * 4 + column];
      inputs->view_projection[column * 4 + row] = view_projection[row * 4 + column];
      inputs->previous_view_projection[column * 4 + row] = previous_view_projection[row * 4 + column];
    }
  }
  inputs->camera = {position[0], position[1], position[2], view[0], view[1], view[2],
                    view[4],     view[5],     view[6],     view[8], view[9], view[10]};
}

namespace internal {

constexpr UINT INJECTION_SLOT = 13;
constexpr UINT RENDER_SCALE_SLOT = 12;  // render_scale.hlsli's
// DrawHudless calls (one or two a frame) before its failed objects are tried again.
constexpr uint32_t SETUP_RETRY_CALLS = 120;

// An scRGB swap chain's picture on its way to HDR10 or SDR (size 0: none): the back buffer's copy, or the HUD-less image.
struct ScrgbPicture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
  UINT width = 0;
  UINT height = 0;
};

// The HUD-less image's pass: the swap chain shader in a context state of its own, its constants (and their copy padded
// to the buffer's size), the tone mapper's target read in place (its view kept while it is the same texture), or a copy
// of it where it cannot be read.
struct DeviceObjects {
  ComPtr<ID3D11Device1> device;
  ComPtr<ID3DDeviceContextState> context_state;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11Buffer> injection;
  std::vector<uint8_t> constants;
  ComPtr<ID3D11Resource> target;
  ComPtr<ID3D11ShaderResourceView> target_srv;
  ComPtr<ID3D11Texture2D> scene;
  ComPtr<ID3D11ShaderResourceView> scene_srv;
  ComPtr<ID3D11PixelShader> hdr10_pixel_shader;
  ComPtr<ID3D11PixelShader> sdr_linear_pixel_shader;  // null: the addon gave none
  ScrgbPicture scrgb;
  // KeepHaze's.
  ComPtr<ID3D11ComputeShader> haze_shader;
  ComPtr<ID3D11Buffer> haze_constants;
  // The game's blend states while it draws its HUD, with the same colours (HudLayer): `counted` lets the picture's alpha collect
  // their opacity, `apart` leaves that alpha alone. The game's is held, so that its address stays its own.
  struct BlendTwin {
    ComPtr<ID3D11BlendState> game;  // null: D3D11's default
    ComPtr<ID3D11BlendState> counted;
    ComPtr<ID3D11BlendState> apart;
    bool opaque = false;  // the game's does not blend: `counted` lifts its shader's alpha to 1 and more by the blend factor
  };
  std::vector<BlendTwin> blend_twins;
  ComPtr<ID3D11ComputeShader> hud_alpha_shader;
  ComPtr<ID3D11ComputeShader> hud_alpha_shown_shader;

  [[nodiscard]] bool Ready() const {
    return device && context_state && vertex_shader && pixel_shader
           && hdr10_pixel_shader && sampler && injection;
  }
};

struct State {
  std::shared_mutex mutex;
  Settings settings;
  // The addon's swap chain shaders and shader constants (Install, kept while installed).
  std::span<const uint8_t> vertex_code;
  std::span<const uint8_t> pixel_code;
  std::span<const uint8_t> hdr10_pixel_code;  // scRGB to HDR10
  std::span<const uint8_t> sdr_linear_pixel_code;  // an SDR output's linear light on an scRGB chain to its signal
  const float* sdr_linear_output = nullptr;        // not 0: the scRGB chain holds that now
  const void* injection = nullptr;
  UINT injection_bytes = 0;
  UINT injection_slot = INJECTION_SLOT;  // the register its swap chain shader reads them from
  HazePass haze_pass;
  bool haze = false;  // KeepHaze wrote the kept frame's field
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;  // the frames' (the swap chain's; HDR10 for scRGB), seen at a present
  bool scrgb = false;                        // the swap chain is scRGB and its frames go as HDR10 or SDR
  uint32_t frame_index = 0;
  bool kept = false;        // KeepFrame ran since the last present
  bool hudless = false;     // and drew the HUD-less image
  std::optional<bool> presented_sdr;  // Settings::sdr_output of the last kept frame the helper presented
  bool presenting = false;  // the helper's window shows (an off request hides it)
  bool overlay_open = false;  // ReShade's menu: only the frame has it, so no generated frames while it is open
  bool (*menu_open)() noexcept = nullptr;  // whether the game's pause menu is open (null: not known in this game)
  bool menu_shown = false;                 // its last answer (the log's)
  bool output_pass = false;   // the HUD-less images come from a later pass of the output (KeepOutput), not the tone mapper
  bool output_drawn = false;  // this frame's did
  Inputs inputs;
  DeviceObjects objects;
  bool setup_failed = false;  // DrawHudless's objects could not be made: logged once a streak
  uint32_t setup_skips = 0;   // and tried again after these calls
  // The HUD's own opacity (R-2402), collected in the alpha of the picture it is drawn into, as NVIDIA's sample does in its UI's
  // texture [NV: Streamline_Sample src/ImguiOverride/sl_imgui_nvrhi.cpp init, uiBlendState: SrcAlpha, InvSrcAlpha, alpha One,
  // InvSrcAlpha]: 0 behind the output pass, each covering draw lays its own over it. KeepOutput opens it; the picture's copy,
  // another target or the present closes it, with the game's own state bound again.
  struct HudLayer {
    std::span<const uint8_t> code;  // fg_hud_alpha.cs_5_0.hlsl's (empty: not this game)
    std::span<const uint8_t> shown_code;  // fg_hud_alpha_shown.cs_5_0.hlsl's
    bool registered = false;        // its two events
    bool refused = false;           // a draw blends by the picture's alpha: off until the game restarts
    bool counted = false;           // the kept frame's was opened
    bool whole = false;             // and every draw since went into the picture
    ID3D11DeviceContext* context = nullptr;
    ComPtr<ID3D11BlendState> game;  // what the game bound last, its factor and its sample mask
    std::array<float, 4> factor = {};
    UINT sample_mask = 0;
    uint32_t exchanged = 0;  // this frame's
  } hud;
};

static State state;
static std::atomic<ID3D11Resource*> hud_picture = nullptr;  // open: the picture the HUD goes into (the two events' quick way out)

// The game's sync interval at its last present (0: V-Sync off), which no event of ReShade's passes: DXGI's own Present,
// which ReShade's proxy calls after reshade_present, hooked from the first frame the helper is asked to present. The
// vtable slot is shared by every DXGI swap chain: `game_chain` is the game's. A game that presents with Present1 is not
// seen (its interval stays 0). In R.U.S.E. (D3D9) the chain is the HDR proxy's and the interval the proxy's own: the
// game's V-Sync does not reach frame generation there, and its own hook lies below this one (ruse/addon.cpp).
using PresentFunction = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
constexpr size_t PRESENT_SLOT = 8;
static PresentFunction original_present = nullptr;
static renodx::utils::vtable::Slot<PresentFunction> present_slot;
static bool present_hook_tried = false;
static std::atomic<IDXGISwapChain*> game_chain = nullptr;
static std::atomic<uint32_t> sync_interval = 0;
// This frame's present: the helper has shown the frame in its window over the game's, with the game's V-Sync. The game's own
// present, covered then, goes without it: one V-Sync, on the picture shown [NV: RTX Remix rtx_options.h:1142 "Native game's
// V-Sync settings are ignored", d3d9_swapchain.cpp:491-507], and no second wait behind the helper's latency sleep.
static std::atomic<bool> helper_syncs = false;

inline HRESULT STDMETHODCALLTYPE PresentNotingInterval(IDXGISwapChain* chain, UINT interval, UINT flags) {
  if (chain == game_chain.load(std::memory_order_relaxed) && (flags & DXGI_PRESENT_TEST) == 0) {
    // The game's own first: the helper's next present takes it.
    sync_interval.store(interval, std::memory_order_relaxed);
    if (helper_syncs.load(std::memory_order_relaxed)) {
      interval = 0;
    }
  }
  return original_present(chain, interval, flags);
}

inline void HookPresent(IDXGISwapChain* chain) {
  game_chain.store(chain, std::memory_order_relaxed);
  if (std::exchange(present_hook_tried, true)) return;
  present_slot = {.object = chain, .index = PRESENT_SLOT, .original = &original_present, .replacement = &PresentNotingInterval};
  try {
    renodx::utils::vtable::Install(&present_slot);
  } catch (const std::exception& error) {
    present_slot = {};
    renodx::utils::log::w("[Total War] Frame generation: the game's V-Sync is not known, its frames go out without it: ", error.what());
  }
}

inline void UnhookPresent() {
  game_chain.store(nullptr, std::memory_order_relaxed);
  if (present_slot.installed_address != nullptr) {
    try {
      renodx::utils::vtable::Uninstall(&present_slot);
      present_slot = {};
    } catch (const std::exception&) {
      // Another hook took the slot over since and may call this image's function: it stays loaded for the process.
      HMODULE pinned = nullptr;
      GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                         reinterpret_cast<LPCWSTR>(&PresentNotingInterval), &pinned);
      return;
    }
  }
  present_hook_tried = false;
}

// A full-screen draw of `source` into `target`, on the pass's context state (the caller swaps it in). The state's lock held.
inline void DrawPass(ID3D11DeviceContext* context, ID3D11PixelShader* pixel_shader, ID3D11ShaderResourceView* source,
                     ID3D11RenderTargetView* target, UINT width, UINT height) {
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(state.objects.vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(pixel_shader, nullptr, 0);
  context->PSSetShaderResources(0, 1, &source);
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, &target, nullptr);
  context->Draw(3, 0);
  ID3D11ShaderResourceView* no_view = nullptr;
  context->PSSetShaderResources(0, 1, &no_view);
  context->OMSetRenderTargets(0, nullptr, nullptr);
}

// An scRGB chain's pass to the frames' format. By the addon's own flag, not Settings::sdr_output: the HUD-less image is
// drawn before the settings of its frame come (at its present). The state's lock held.
inline ID3D11PixelShader* ScrgbPass() {
  const bool sdr = state.objects.sdr_linear_pixel_shader && state.sdr_linear_output != nullptr && *state.sdr_linear_output != 0.f;
  const auto& pass = (sdr ? state.objects.sdr_linear_pixel_shader : state.objects.hdr10_pixel_shader);
  return pass.Get();
}

// The game's own blend state again. `whole` false: what follows is not counted, this frame takes the helper's own mask. The state's
// lock held.
inline void CloseHud(bool whole) {
  auto& hud = state.hud;
  if (hud_picture.exchange(nullptr, std::memory_order_relaxed) == nullptr) return;
  hud.context->OMSetBlendState(hud.game.Get(), hud.factor.data(), hud.sample_mask);
  hud.whole = hud.whole && whole;
  hud.context = nullptr;
  hud.game.Reset();
}

// The twin (DeviceObjects::BlendTwin) of what the game bound last, made at its first use. The state's lock held, the layer open.
inline void BindHudTwin(bool counted) {
  auto& hud = state.hud;
  auto& twins = state.objects.blend_twins;
  auto twin = std::ranges::find(twins, hud.game.Get(), [](const DeviceObjects::BlendTwin& made) { return made.game.Get(); });
  if (twin == twins.end()) {
    D3D11_BLEND_DESC desc = CD3D11_BLEND_DESC(D3D11_DEFAULT);
    if (hud.game) {
      hud.game->GetDesc(&desc);
    }
    auto& target = desc.RenderTarget[0];
    const auto reads_alpha = [](D3D11_BLEND factor) {
      return factor == D3D11_BLEND_DEST_ALPHA || factor == D3D11_BLEND_INV_DEST_ALPHA || factor == D3D11_BLEND_SRC_ALPHA_SAT;
    };
    const bool opaque = target.BlendEnable == FALSE;
    const bool covers = opaque
                        || (target.BlendOp == D3D11_BLEND_OP_ADD && target.DestBlend == D3D11_BLEND_INV_SRC_ALPHA
                            && (target.SrcBlend == D3D11_BLEND_SRC_ALPHA || target.SrcBlend == D3D11_BLEND_ONE));
    const bool colours = (target.RenderTargetWriteMask & (D3D11_COLOR_WRITE_ENABLE_ALL & ~D3D11_COLOR_WRITE_ENABLE_ALPHA)) != 0;
    DeviceObjects::BlendTwin made = {.game = hud.game, .opaque = opaque};
    target.RenderTargetWriteMask &= static_cast<UINT8>(~D3D11_COLOR_WRITE_ENABLE_ALPHA);
    bool usable = (opaque || (!reads_alpha(target.SrcBlend) && !reads_alpha(target.DestBlend)))
                  && SUCCEEDED(state.objects.device->CreateBlendState(&desc, made.apart.GetAddressOf()));
    if (usable && covers && colours) {
      if (opaque) {
        // Nothing shows through: the same colours by a blend that keeps none of the old ones.
        target.BlendEnable = TRUE;
        target.SrcBlend = D3D11_BLEND_ONE;
        target.DestBlend = D3D11_BLEND_ZERO;
        target.BlendOp = D3D11_BLEND_OP_ADD;
      }
      target.SrcBlendAlpha = (opaque ? D3D11_BLEND_BLEND_FACTOR : D3D11_BLEND_ONE);
      target.DestBlendAlpha = (opaque ? D3D11_BLEND_ZERO : D3D11_BLEND_INV_SRC_ALPHA);
      target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
      target.RenderTargetWriteMask |= D3D11_COLOR_WRITE_ENABLE_ALPHA;
      usable = SUCCEEDED(state.objects.device->CreateBlendState(&desc, made.counted.GetAddressOf()));
    } else {
      made.counted = made.apart;  // adding, multiplying and the rest have no opacity: the helper's mask there
    }
    if (!usable) {
      hud.refused = true;
      renodx::utils::log::w("[Total War] Frame generation: a HUD draw cannot be counted (it blends by the picture's alpha, or no twin state "
                            "could be made): Smooth Battle Behind HUD is off until the game restarts.");
      CloseHud(false);
      return;
    }
    if (twins.size() >= 16u) {
      twins.clear();  // a game that makes its states anew: never without an end
    }
    twin = twins.insert(twins.end(), std::move(made));
  }
  ++hud.exchanged;
  // An opaque one's colours do not read the factor (ONE / ZERO). Its opacity is its shader's alpha times it: 1 or more from an alpha
  // of 1 / 1024 on, also behind later draws of up to 1, and fg_hud_alpha takes that as 1. The picture is RGBA16F: a float target
  // keeps values above 1 [Direct3D 11.3 functional specification 17.5]. [OURS OP-564: D3D11 has no alpha factor that gives 1
  // whatever the shader's alpha is; NVIDIA's sample has no such draw.]
  constexpr std::array<float, 4> COVERING = {1024.f, 1024.f, 1024.f, 1024.f};
  const auto& factor = ((counted && twin->opaque) ? COVERING : hud.factor);
  const auto& bound = (counted ? twin->counted : twin->apart);
  hud.context->OMSetBlendState(bound.Get(), factor.data(), hud.sample_mask);
}

// While the layer is open: the game binds a blend state for its HUD, or clears its whole state (ClearState, a command list without
// restore: every stage at once). ReShade raises the event behind the game's call (d3d11_device_context.cpp OMSetBlendState,
// invoke_bind_default_state_events).
inline void OnBindHudBlend(reshade::api::command_list* cmd_list, reshade::api::pipeline_stage stages, reshade::api::pipeline) {
  if (hud_picture.load(std::memory_order_relaxed) == nullptr) return;
  if (!renodx::utils::bitwise::HasAnyFlag(stages, reshade::api::pipeline_stage::output_merger)) return;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(state.mutex);
  auto& hud = state.hud;
  if (native != hud.context) return;
  native->OMGetBlendState(hud.game.ReleaseAndGetAddressOf(), hud.factor.data(), &hud.sample_mask);
  BindHudTwin(true);
}

// While the layer is open: the game binds targets. Another one than the picture gets the game's own blend states.
inline void OnBindHudTargets(reshade::api::command_list* cmd_list, uint32_t count, const reshade::api::resource_view* views, reshade::api::resource_view) {
  auto* const picture = hud_picture.load(std::memory_order_relaxed);
  if (picture == nullptr) return;
  // ReShade names the game's own 8-bit picture, the draws go into its clone (utils/resource_upgrade.hpp): never compare the event's
  // view itself.
  const auto target = [&](uint32_t slot) {
    if (slot >= count || views[slot].handle == 0u) return uint64_t{0};
    const reshade::api::resource bound = cmd_list->get_device()->get_resource_from_view(views[slot]);
    uint64_t drawn = bound.handle;
    if (drawn != 0u) {
      renodx::utils::resource::GetResourceInfo(bound, [&drawn](const renodx::utils::resource::ResourceInfo& info) {
        if (info.clone_enabled && info.clone.handle != 0u) {
          drawn = info.clone.handle;
        }
      });
    }
    return drawn;
  };
  const uint64_t first = target(0);
  if ((first == 0u || first == reinterpret_cast<uint64_t>(picture)) && target(1) == 0u) return;
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(state.mutex);
  if (native != state.hud.context) return;
  CloseHud(false);
  static bool said = false;
  if (!std::exchange(said, true)) {
    renodx::utils::log::i("[Total War] Frame generation: the HUD draws into another target in between: its opacity is not taken in such frames.");
  }
}

// After ReShade's overlay: the HUD-less image into the swap chain's format, the frame copied, the helper presents.
inline void OnReshadePresent(reshade::api::effect_runtime* runtime) {
  ++dlaa_bridge::bridge.presents;
  // Every way out below but the last leaves the game its own V-Sync (off, no helper, not presented).
  helper_syncs.store(false, std::memory_order_relaxed);
  // Every bridge add-on registers this: an opening's deadline and owed empty set also come where no request runs.
  if (dlaa_bridge::Opening()) {
    dlaa_bridge::PollOpening();
  }
  auto* device = runtime->get_device();
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  // The HUD is done (its layer closes at the picture's copy already where the game has one), before any other way out.
  if (hud_picture.load(std::memory_order_relaxed) != nullptr) {
    const std::unique_lock lock(state.mutex);
    CloseHud(true);
  }
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(runtime->get_command_queue()->get_immediate_command_list()->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  auto* back_buffer = reinterpret_cast<ID3D11Resource*>(runtime->get_current_back_buffer().handle);
  ComPtr<ID3D11Texture2D> back_texture;
  if (native == nullptr || back_buffer == nullptr || FAILED(back_buffer->QueryInterface(IID_PPV_ARGS(back_texture.GetAddressOf())))) return;
  D3D11_TEXTURE2D_DESC back_desc = {};
  back_texture->GetDesc(&back_desc);
  // R-899: Ctrl+Print Screen, an HDR screenshot the helper writes (ReShade's key, Print Screen alone, stays its own).
  const bool shot_pressed = runtime->is_key_pressed(VK_SNAPSHOT) && runtime->is_key_down(VK_CONTROL);
  // scRGB or HDR10, unless the add-on's output is SDR (Settings::sdr_output).
  bool hdr = false;
  if (shot_pressed && (back_desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT || back_desc.Format == DXGI_FORMAT_R10G10B10A2_UNORM)) {
    const std::shared_lock lock(state.mutex);
    hdr = !state.settings.sdr_output;
  }
  if (shot_pressed && !hdr) {
    renodx::utils::log::i("[Total War] HDR screenshot: the swap chain is SDR (ReShade's screenshot key takes it).");
  }
  dlaa_bridge::Screenshot(native, back_texture.Get(), shot_pressed && hdr);

  dlaa_bridge::FrameRequest request = {.window = static_cast<HWND>(runtime->get_hwnd())};
  bool was_presenting = false;
  // The game's own answer, before the state's lock: its function may take locks of its own.
  bool (*ask_menu)() noexcept = nullptr;
  {
    const std::shared_lock lock(state.mutex);
    if (state.kept && state.settings.multiplier != 0) {
      ask_menu = state.menu_open;
    }
  }
  const bool menu_open = ask_menu != nullptr && ask_menu();
  {
    const std::unique_lock lock(state.mutex);
    was_presenting = state.presenting;
    auto& objects = state.objects;
    state.scrgb = back_desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    state.format = (state.scrgb ? DXGI_FORMAT_R10G10B10A2_UNORM : back_desc.Format);
    const bool kept = std::exchange(state.kept, false);
    const bool haze = std::exchange(state.haze, false);
    // A kept frame without its later output pass: the next ones take the tone mapper's image again.
    if (kept && !state.output_drawn) state.output_pass = false;
    const Settings settings = state.settings;
    // Off: these go with the shared frames (Format(), dlaa_bridge::Prepare).
    if (settings.multiplier == 0) {
      objects.scrgb = {};
      objects.scene.Reset();
      objects.scene_srv.Reset();
      objects.target.Reset();
      objects.target_srv.Reset();
    }
    auto& bridge = dlaa_bridge::bridge;
    // A GPU reset's new device can present before the old one is destroyed (WH3's order, device_loss.hpp): the bridge's
    // objects and fence stay the old device's until its next Prepare, so nothing goes to the helper from this context
    // (presenting kept: the request after that Prepare hides the window if it should). The pass's objects are made again
    // on this device (DrawHudless).
    ComPtr<ID3D11Device> context_device;
    native->GetDevice(context_device.GetAddressOf());
    if (ComPtr<ID3D11Device5> context_device5;
        bridge.device && (FAILED(context_device.As(&context_device5)) || context_device5 != bridge.device)) {
      // The helper lost or failed: no Prepare takes this device and no request comes to hide the window, which went with
      // the helper anyway (Reflex and Format() see frame generation off).
      if (bridge.failed || bridge.watchdog.failed.load() || dlaa_bridge::FrameGenerationFailed()) {
        state.presenting = false;
      }
      return;
    }
    if (ComPtr<ID3D11Device> objects_device = objects.device; objects_device && objects_device != context_device) {
      assert(hud_picture == nullptr);
      objects = {};
    }
    // ReShade's menu open: the game's frames only (generated ones warped the menu, ATN 2026-10-28). Textures that no longer
    // fit (the size changed, no DLSS frame yet) too: the window hidden, not frozen on its last frame. The game minimised: no
    // present either [NV: Donut DeviceManager.cpp:773-779, DeviceManager_DX12.cpp:583-584].
    const bool fits = bridge.fg_frame && bridge.fg_format == state.format && bridge.width == back_desc.Width && bridge.height == back_desc.Height;
    uint32_t multiplier = ((state.overlay_open || !fits || IsIconic(request.window) != FALSE) ? 0u : settings.multiplier);
    // More than the running backend presents at most (FSR 2, XeSS and DLSS by the GPU: Shared::fg_presented) asks for its most:
    // a switch from DLSS's 6x to FSR keeps a count FSR has.
    if (const uint32_t most = (dlaa_bridge::FrameGenerationPresented() >> 8) & 0xFFu; most >= 2u && multiplier > most) multiplier = most;
    // Unavailable here: nothing to ask (NVAPI Reflex back). Off with the window hidden already: neither.
    if (dlaa_bridge::FrameGenerationFailed()) {
      state.presenting = false;
      return;
    }
    if (multiplier == 0 && !state.presenting) return;
    // An scRGB swap chain's texture comes with the first HUD-less image (DrawHudless): the game's own image until then.
    ComPtr<ID3D11DeviceContext1> context1;
    if (multiplier != 0 && state.scrgb
        && (!objects.Ready() || !objects.scrgb.texture || !objects.scrgb.srv || !bridge.fg_frame_rtv
            || objects.scrgb.width != back_desc.Width || objects.scrgb.height != back_desc.Height
            || FAILED(native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()))))) {
      // Presenting (the pass's objects failed, or the size changed): an off request, or the helper's window would stay on
      // its last frame over the game.
      if (!state.presenting) return;
      multiplier = 0;
    }
    if (multiplier != 0) {
      dlaa_bridge::BeforeSharedWrites(native);
      if (state.scrgb) {
        // Copied first: the game's back buffers cannot be read (its BufferUsage is render target only).
        native->CopyResource(objects.scrgb.texture.Get(), back_texture.Get());
        ComPtr<ID3DDeviceContextState> game_state;
        context1->SwapDeviceContextState(objects.context_state.Get(), game_state.GetAddressOf());
        DrawPass(native, ScrgbPass(), objects.scrgb.srv.Get(), bridge.fg_frame_rtv.Get(), back_desc.Width, back_desc.Height);
        context1->SwapDeviceContextState(game_state.Get(), nullptr);
      } else {
        native->CopyResource(bridge.fg_frame.Get(), back_texture.Get());
      }
    }
    // Under the game's pause menu the frame goes without its inputs, as while loading: each backend stops generating and keeps
    // its memory [NV: ProgrammingGuideDLSS_G.md 6.4 :582-604, by hand rather than by detection 6.5 :606-615; Intel: XeSS-FG
    // guide :659].
    const bool menu = multiplier != 0 && kept && menu_open;
    if (multiplier != 0 && kept && std::exchange(state.menu_shown, menu) != menu) {
      renodx::utils::log::i(menu ? "[Total War] Frame generation pauses: menu open." : "[Total War] Frame generation goes on: menu closed.");
    }
    const bool hudless = multiplier != 0 && kept && std::exchange(state.hudless, false) && !menu;
    // The HUD's collected opacity into the bridge's texture, on the pass's context state (no target is bound there, so the picture and the
    // HUD-less image can be read). Every other frame keeps the helper's mask.
    bool hud_alpha = false;
    if (auto& output = bridge.fg_hud_alpha; hudless && settings.hud_layer && state.hud.counted && state.hud.whole && !state.hud.code.empty()
                                            && objects.Ready() && objects.target_srv && output.uav
                                            && SUCCEEDED(native->QueryInterface(IID_PPV_ARGS(context1.ReleaseAndGetAddressOf())))) {
      const bool shown = settings.hud_layer_shown;
      const auto& code = (shown ? state.hud.shown_code : state.hud.code);
      auto& shader = (shown ? objects.hud_alpha_shown_shader : objects.hud_alpha_shader);
      ComPtr<ID3D11ShaderResourceView> hudless_view;
      if ((!shader && FAILED(objects.device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf())))
          || (shown && FAILED(objects.device->CreateShaderResourceView(bridge.fg_hudless.Get(), nullptr, hudless_view.GetAddressOf())))) {
        renodx::utils::log::w("[Total War] Frame generation: the HUD's opacity pass could not be made: Smooth Battle Behind HUD does nothing.");
        state.hud.code = {};
      } else {
        D3D11_TEXTURE2D_DESC output_desc = {};
        output.texture->GetDesc(&output_desc);
        ComPtr<ID3DDeviceContextState> game_state;
        context1->SwapDeviceContextState(objects.context_state.Get(), game_state.GetAddressOf());
        const std::array<ID3D11ShaderResourceView*, 2> inputs = {objects.target_srv.Get(), hudless_view.Get()};
        native->CSSetShader(shader.Get(), nullptr, 0);
        // This frame's HUD-less image's (DrawHudless).
        native->CSSetConstantBuffers(state.injection_slot, 1, objects.injection.GetAddressOf());
        native->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
        native->CSSetUnorderedAccessViews(0, 1, output.uav.GetAddressOf(), nullptr);
        native->Dispatch((output_desc.Width + 7) / 8, (output_desc.Height + 7) / 8, 1);
        ID3D11UnorderedAccessView* no_output = nullptr;
        constexpr std::array<ID3D11ShaderResourceView*, 2> NO_INPUTS = {};
        native->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
        native->CSSetShaderResources(0, static_cast<UINT>(NO_INPUTS.size()), NO_INPUTS.data());
        context1->SwapDeviceContextState(game_state.Get(), nullptr);
        hud_alpha = true;
        static std::array<bool, 2> said = {};
        if (!std::exchange(said[shown ? 1 : 0], true)) {
          renodx::utils::log::i("[Total War] Frame generation: the HUD's own opacity is taken, ",
                                (shown ? "matched to the shown picture (" : "as its draws left it ("), state.hud.exchanged,
                                " blend states exchanged in this frame).");
        }
      }
    }
    const Inputs& inputs = state.inputs;
    if (multiplier != 0) {
      HookPresent(reinterpret_cast<IDXGISwapChain*>(runtime->get_native()));
    }
    request.sync_interval = sync_interval.load(std::memory_order_relaxed);
    // [NV: SL ProgrammingGuideReflex.md :142-147: the application "should always check for left mouse button clicks"]
    request.left_click = runtime->is_mouse_button_pressed(0);
    request.multiplier = multiplier;
    request.reflex_boost = settings.reflex_boost;
    request.frame_limit = settings.frame_limit;
    request.preset = settings.preset;
    request.hud_recomposition = settings.hud_recomposition;
    request.debug_view = settings.debug_view;
    request.sdr_output = settings.sdr_output;
    request.hudless = hudless;
    request.hud_alpha = hud_alpha;
    request.inputs = kept && !menu;
    request.frame_index = ++state.frame_index;
    if (kept) {
      request.width = inputs.width;
      request.height = inputs.height;
      request.jitter_x = inputs.jitter_x;
      request.jitter_y = inputs.jitter_y;
      // No picture between an HDR and an SDR frame either.
      request.reset = inputs.reset || state.presented_sdr.value_or(settings.sdr_output) != settings.sdr_output;
      request.view_to_clip = inputs.view_to_clip;
      request.view_projection = inputs.view_projection;
      request.previous_view_projection = inputs.previous_view_projection;
      request.camera = inputs.camera;
      request.world = inputs.world;
      request.near_plane = inputs.near_plane;
      request.far_plane = inputs.far_plane;
      request.motion = inputs.motion;
      request.haze = haze && hudless;
    }
  }
  // The helper's answer (it presents, then Reflex paces the next frame) outside the lock.
  const bool presented = dlaa_bridge::PresentFrame(native, request);
  const std::unique_lock lock(state.mutex);
  state.presenting = (request.multiplier != 0 && presented);
  // In exclusive full screen the game's own picture can be the one shown: it keeps its V-Sync [AMD: FidelityFX 2.4.0
  // FrameInterpolationSwapchainDX12.cpp:692 asks at every present; Intel: XeSS-FG guide :650-654, off there].
  BOOL exclusive = FALSE;
  reinterpret_cast<IDXGISwapChain*>(runtime->get_native())->GetFullscreenState(&exclusive, nullptr);
  helper_syncs.store(state.presenting && ((dlaa_bridge::FrameGenerationPresented() >> 16) & 1u) != 0u && exclusive == FALSE,
                     std::memory_order_relaxed);
  if (state.presenting && request.inputs) {
    state.presented_sdr = request.sdr_output;
  }
  // No request reached the helper to hide its window (it opens, or the set is gone), which would stay over the game on its last
  // frame. It shows again after its next present (fg_d3d12.hpp / fg_proxy_d3d12.hpp, the same window class).
  if (!presented && was_presenting) {
    if (HWND window = FindWindowExW(request.window, nullptr, L"RenoDX_TW_FG", nullptr); window != nullptr) {
      ShowWindowAsync(window, SW_HIDE);
    }
  }
}

inline bool OnOpenOverlay(reshade::api::effect_runtime*, bool open, reshade::api::input_source) {
  const std::unique_lock lock(state.mutex);
  state.overlay_open = open;
  return false;
}

// The swap chain's buffers go (a ResizeBuffers, or its end): the image kept to read in place may be a back buffer the game
// made readable (Troy's and Pharaoh's BufferUsage 0x30), and one reference to it fails the game's ResizeBuffers.
inline void OnDestroySwapchain(reshade::api::swapchain*, bool) {
  const std::unique_lock lock(state.mutex);
  state.objects.target.Reset();
  state.objects.target_srv.Reset();
}

}  // namespace internal

// The format frame generation's textures take (the frames': unknown until a present; anti_aliasing.hpp passes it to
// dlaa_bridge::Prepare), when it is on.
inline DXGI_FORMAT Format() {
  const std::shared_lock lock(internal::state.mutex);
  if (internal::state.settings.multiplier == 0 && !internal::state.presenting) return DXGI_FORMAT_UNKNOWN;
  return internal::state.format;
}

namespace internal {

// `target` (the tone mapper's output, or a later pass's of the frame's output) as the frame's HUD-less image: the swap
// chain shader as the swap chain mod draws it, with the addon's shader constants, into the bridge's HUD-less frame (its
// format and the swap chain's size). False: the pass's objects could not be made. The state's lock held.
inline bool DrawHudless(ID3D11DeviceContext* context, ID3D11Texture2D* target) {
  auto& objects = state.objects;
  // The fallbacks that went on without a word (G23 2i-5): each says once per process what it gave up and the failed
  // call's HRESULT (the state's lock held: plain flags); no per-frame lines.
  const auto say_fallback = [](bool* said, std::string_view what, HRESULT result) {
    if (*said) return;
    *said = true;
    renodx::utils::log::w(
        std::format("[Total War] Frame generation: {} (HRESULT 0x{:08X}).", what, static_cast<uint32_t>(result)));
  };
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  D3D11_TEXTURE2D_DESC desc = {};
  target->GetDesc(&desc);
  ComPtr<ID3D11Device1> device1;
  if (const HRESULT result = device.As(&device1); FAILED(result)) {
    static bool said = false;
    say_fallback(&said, "the device has no D3D11.1 interface, no HUD-less image", result);
    return false;
  }
  if (objects.device != device1 || !objects.Ready()) {
    if (state.setup_skips != 0) {
      --state.setup_skips;
      return false;
    }
    assert(hud_picture == nullptr);
    objects = {};
    const D3D_FEATURE_LEVEL level = device1->GetFeatureLevel();
    const D3D11_SAMPLER_DESC sampler_desc = {
        .Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
        .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
        .ComparisonFunc = D3D11_COMPARISON_NEVER,
        .MaxLOD = D3D11_FLOAT32_MAX,
    };
    const D3D11_BUFFER_DESC injection_desc = {.ByteWidth = (state.injection_bytes + 15) / 16 * 16, .Usage = D3D11_USAGE_DEFAULT,
                                              .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const UINT state_flags = ((device1->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0
                                  ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED
                                  : 0);
    if (FAILED(device1->CreateDeviceContextState(state_flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr,
                                                 objects.context_state.GetAddressOf()))
        || FAILED(device1->CreateVertexShader(state.vertex_code.data(), state.vertex_code.size(), nullptr, objects.vertex_shader.GetAddressOf()))
        || FAILED(device1->CreatePixelShader(state.pixel_code.data(), state.pixel_code.size(), nullptr, objects.pixel_shader.GetAddressOf()))
        || FAILED(device1->CreatePixelShader(state.hdr10_pixel_code.data(), state.hdr10_pixel_code.size(), nullptr,
                                             objects.hdr10_pixel_shader.GetAddressOf()))
        || (!state.sdr_linear_pixel_code.empty()
            && FAILED(device1->CreatePixelShader(state.sdr_linear_pixel_code.data(), state.sdr_linear_pixel_code.size(), nullptr,
                                                 objects.sdr_linear_pixel_shader.GetAddressOf())))
        || FAILED(device1->CreateSamplerState(&sampler_desc, objects.sampler.GetAddressOf()))
        || FAILED(device1->CreateBuffer(&injection_desc, nullptr, objects.injection.GetAddressOf()))) {
      objects = {};
      if (!std::exchange(state.setup_failed, true)) {
        renodx::utils::log::w(std::format(
            "[Total War] Frame generation: its HUD-less image's pass could not be made (the device's removed reason 0x{:08X}); "
            "no HUD-less image until it can.",
            static_cast<uint32_t>(device1->GetDeviceRemovedReason())));
      }
      state.setup_skips = SETUP_RETRY_CALLS;
      return false;
    }
    state.setup_failed = false;
    objects.device = device1;
  }
  // The image to draw from: the target itself when it can be read, else a copy. An unreadable one is not kept: an scRGB
  // swap chain's target is its back buffer, and a reference to that fails the game's ResizeBuffers.
  ID3D11ShaderResourceView* scene = nullptr;
  if (objects.target.Get() != target) {
    objects.target.Reset();
    objects.target_srv.Reset();
    if ((desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0 && desc.SampleDesc.Count == 1) {
      objects.target = target;
      if (const HRESULT result = device1->CreateShaderResourceView(target, nullptr, objects.target_srv.GetAddressOf());
          FAILED(result)) {
        static bool said = false;
        say_fallback(&said, "the frame's output could not be read where it is, a copy of it read instead", result);
      }
    }
  }
  if (objects.target_srv) {
    scene = objects.target_srv.Get();
  } else {
    if (D3D11_TEXTURE2D_DESC kept = {}; objects.scene) {
      objects.scene->GetDesc(&kept);
      if (kept.Width != desc.Width || kept.Height != desc.Height || kept.Format != desc.Format) {
        objects.scene.Reset();
        objects.scene_srv.Reset();
      }
    }
    // A multisampled output is not copied (CopyResource needs equal sample counts): no HUD-less image.
    if (!objects.scene && desc.SampleDesc.Count == 1) {
      D3D11_TEXTURE2D_DESC scene_desc = desc;
      scene_desc.MipLevels = 1;
      scene_desc.ArraySize = 1;
      scene_desc.Usage = D3D11_USAGE_DEFAULT;
      scene_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      scene_desc.CPUAccessFlags = 0;
      scene_desc.MiscFlags = 0;
      HRESULT result = device1->CreateTexture2D(&scene_desc, nullptr, objects.scene.GetAddressOf());
      if (SUCCEEDED(result)) {
        result = device1->CreateShaderResourceView(objects.scene.Get(), nullptr, objects.scene_srv.GetAddressOf());
      }
      if (FAILED(result)) {
        static bool said = false;
        say_fallback(&said, "the copy of the frame's output could not be made, no HUD-less image", result);
        objects.scene.Reset();
        objects.scene_srv.Reset();
      }
    }
    if (objects.scene) {
      context->CopyResource(objects.scene.Get(), target);
      scene = objects.scene_srv.Get();
    }
  }
  state.hudless = false;
  auto& bridge = dlaa_bridge::bridge;
  ComPtr<ID3D11DeviceContext1> context1;
  if (scene == nullptr || !bridge.fg_hudless_rtv || bridge.width != desc.Width || bridge.height != desc.Height
      || FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
    return true;
  }
  // An scRGB swap chain: the shader's scRGB goes through this texture, as the frame does (OnReshadePresent), so both round
  // alike (else bright saturated pixels would differ: UI to fg_ui).
  if (state.scrgb && (objects.scrgb.width != desc.Width || objects.scrgb.height != desc.Height)) {
    const D3D11_TEXTURE2D_DESC scrgb_desc = {
        .Width = desc.Width,
        .Height = desc.Height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
    };
    objects.scrgb = {};
    HRESULT result = device1->CreateTexture2D(&scrgb_desc, nullptr, objects.scrgb.texture.GetAddressOf());
    if (SUCCEEDED(result)) {
      result =
          device1->CreateShaderResourceView(objects.scrgb.texture.Get(), nullptr, objects.scrgb.srv.GetAddressOf());
    }
    if (SUCCEEDED(result)) {
      result = device1->CreateRenderTargetView(objects.scrgb.texture.Get(), nullptr, objects.scrgb.rtv.GetAddressOf());
    }
    if (FAILED(result)) {
      static bool said = false;
      say_fallback(&said, "the scRGB step's texture could not be made, no HUD-less image", result);
      objects.scrgb = {};
      return true;
    }
    objects.scrgb.width = desc.Width;
    objects.scrgb.height = desc.Height;
  }
  objects.constants.resize((state.injection_bytes + 15) / 16 * 16);
  std::memcpy(objects.constants.data(), state.injection, state.injection_bytes);
  context->UpdateSubresource(objects.injection.Get(), 0, nullptr, objects.constants.data(), 0, 0);
  dlaa_bridge::BeforeSharedWrites(context);
  ComPtr<ID3DDeviceContextState> game_state;
  context1->SwapDeviceContextState(objects.context_state.Get(), game_state.GetAddressOf());
  ID3D11SamplerState* sampler = objects.sampler.Get();
  ID3D11Buffer* injection = objects.injection.Get();
  context->PSSetSamplers(0, 1, &sampler);
  context->PSSetConstantBuffers(state.injection_slot, 1, &injection);
  if (state.scrgb) {
    DrawPass(context, objects.pixel_shader.Get(), scene, objects.scrgb.rtv.Get(), desc.Width, desc.Height);
    DrawPass(context, ScrgbPass(), objects.scrgb.srv.Get(), bridge.fg_hudless_rtv.Get(), desc.Width, desc.Height);
  } else {
    DrawPass(context, objects.pixel_shader.Get(), scene, bridge.fg_hudless_rtv.Get(), desc.Width, desc.Height);
  }
  context1->SwapDeviceContextState(game_state.Get(), nullptr);
  state.hudless = true;
  return true;
}

}  // namespace internal

// DLAA ran on `target` (the tone mapper's output, before the UI): the frame's inputs kept, and its HUD-less image unless
// the last frames took that from a later pass of their output (KeepOutput). `target` nullptr: DLAA ran before the tone
// mapper (on the lit scene), a later pass draws the HUD-less image (KeepOutput).
inline void KeepFrame(ID3D11DeviceContext* context, ID3D11Texture2D* target, const Inputs& inputs) {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  if (state.settings.multiplier == 0 || state.vertex_code.empty()) return;
  internal::CloseHud(false);
  state.hud.counted = false;
  state.hud.whole = true;
  state.hud.exchanged = 0;
  state.hudless = false;
  state.haze = false;
  state.output_drawn = false;
  if (target != nullptr && !state.output_pass && !internal::DrawHudless(context, target)) return;
  state.inputs = inputs;
  state.kept = true;
}

// A later pass of the kept frame's output drew `target` (Attila's, Thrones' and Rome II's hdr_to_screen after their
// tone mapper: the HDR output, grading and fog of war the presented frame has; from the tone mapper's the HUD-less image
// was much darker, so all of it was UI, ATN): the frame's HUD-less image from it.
inline void KeepOutput(ID3D11DeviceContext* context, ID3D11Texture2D* target) {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  if (!state.kept || state.settings.multiplier == 0 || state.vertex_code.empty()) return;
  const bool drawn = internal::DrawHudless(context, target);
  if (drawn) {
    state.output_drawn = true;
    state.output_pass = true;
  }
  // The HUD comes next. Its layer only where the picture is read where it stands (DrawHudless): a copy would be from before the HUD.
  auto& hud = state.hud;
  if (drawn && state.settings.hud_layer && !hud.code.empty() && !hud.refused && hud.whole && state.hudless && state.objects.target_srv
      && dlaa_bridge::bridge.fg_hud_alpha.uav && dlaa_bridge::FrameGenerationBackend() == dlaa_bridge::FG_BACKEND_DLSS) {
    // Open already (a lens flare behind the output pass): the bound state is a twin, the game's is known.
    if (internal::hud_picture.exchange(state.objects.target.Get(), std::memory_order_relaxed) == nullptr) {
      hud.context = context;
      context->OMGetBlendState(hud.game.ReleaseAndGetAddressOf(), hud.factor.data(), &hud.sample_mask);
    }
    hud.counted = true;
    internal::BindHudTwin(true);
  } else {
    internal::CloseHud(false);
  }
}

// Before a draw behind the output pass that is no HUD (a lens flare, the vignette): its opacity is not the HUD's. The next KeepOutput
// counts again.
inline void KeepAlpha(ID3D11DeviceContext* context) {
  if (internal::hud_picture.load(std::memory_order_relaxed) == nullptr) return;
  const std::unique_lock lock(internal::state.mutex);
  if (context == internal::state.hud.context) {
    internal::BindHudTwin(false);
  }
}

// The game copies its finished picture into the swap chain: the HUD is done.
inline void EndHud() {
  if (internal::hud_picture.load(std::memory_order_relaxed) == nullptr) return;
  const std::unique_lock lock(internal::state.mutex);
  internal::CloseHud(true);
}

// The kept frame's output pass drew with the heat haze, its bindings still in place: how the picture is bent, for the generators
// that take it (dlaa_bridge.h fg_haze), from the same texture, sampler, render share and slider.
inline void KeepHaze(ID3D11DeviceContext* context) {
  auto& state = internal::state;
  const std::unique_lock lock(state.mutex);
  auto& objects = state.objects;
  auto& bridge = dlaa_bridge::bridge;
  const HazePass& pass = state.haze_pass;
  // The pass's context state and device: the HUD-less image's (DrawHudless).
  if (!state.kept || state.settings.multiplier == 0 || pass.code.empty() || *pass.strength == 0.f || !bridge.fg_haze.uav || !objects.Ready()) return;
  ComPtr<ID3D11DeviceContext1> context1;
  ComPtr<ID3D11Device> device;
  context->GetDevice(device.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> haze;
  context->PSGetShaderResources(pass.texture_slot, 1, haze.GetAddressOf());
  if (ComPtr<ID3D11Device> objects_device = objects.device;
      !haze || objects_device != device || FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
    return;
  }
  if (!objects.haze_constants) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateComputeShader(pass.code.data(), pass.code.size(), nullptr, objects.haze_shader.ReleaseAndGetAddressOf()))
        || FAILED(device->CreateBuffer(&desc, nullptr, objects.haze_constants.GetAddressOf()))) {
      renodx::utils::log::w("[Total War] Frame generation: the heat haze's pass could not be made; the generated frames do not know the haze.");
      state.haze_pass = {};
      return;
    }
  }
  ComPtr<ID3D11SamplerState> sampler;
  context->PSGetSamplers(pass.sampler_slot, 1, sampler.GetAddressOf());
  ComPtr<ID3D11Buffer> render_scale;
  context->PSGetConstantBuffers(internal::RENDER_SCALE_SLOT, 1, render_scale.GetAddressOf());
  const std::array<float, 4> constants = {*pass.strength};
  context->UpdateSubresource(objects.haze_constants.Get(), 0, nullptr, constants.data(), 0, 0);
  dlaa_bridge::BeforeSharedWrites(context);
  ComPtr<ID3DDeviceContextState> game_state;
  context1->SwapDeviceContextState(objects.context_state.Get(), game_state.GetAddressOf());
  context->CSSetShader(objects.haze_shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, 1, objects.haze_constants.GetAddressOf());
  context->CSSetConstantBuffers(internal::RENDER_SCALE_SLOT, 1, render_scale.GetAddressOf());
  context->CSSetSamplers(0, 1, sampler.GetAddressOf());
  context->CSSetShaderResources(0, 1, haze.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, bridge.fg_haze.uav.GetAddressOf(), nullptr);
  D3D11_TEXTURE2D_DESC desc = {};
  bridge.fg_haze.texture->GetDesc(&desc);
  context->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);
  // The pass's own state keeps no hold of the set's or the game's.
  ID3D11UnorderedAccessView* no_output = nullptr;
  ID3D11ShaderResourceView* no_input = nullptr;
  ID3D11Buffer* no_constants = nullptr;
  context->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
  context->CSSetShaderResources(0, 1, &no_input);
  context->CSSetConstantBuffers(internal::RENDER_SCALE_SLOT, 1, &no_constants);
  context1->SwapDeviceContextState(game_state.Get(), nullptr);
  state.haze = true;
}

// Whether the add-on has a heat haze pass (the set then holds its field).
inline bool HazeInstalled() {
  const std::shared_lock lock(internal::state.mutex);
  return !internal::state.haze_pass.code.empty();
}

// Whether the set holds the HUD's own opacity (dlaa_bridge.h fg_hud_alpha).
inline bool HudLayerWanted() {
  const std::shared_lock lock(internal::state.mutex);
  const auto& state = internal::state;
  return state.settings.hud_layer && state.settings.multiplier != 0 && !state.hud.code.empty() && !state.hud.refused;
}

inline void Update(const Settings& settings) {
  auto& hud = internal::state.hud;
  bool wanted = false;
  {
    const std::unique_lock lock(internal::state.mutex);
    internal::state.settings = settings;
    wanted = settings.hud_layer && settings.multiplier != 0 && !hud.code.empty();
    if (hud.registered == wanted) return;
    hud.registered = wanted;
    if (!wanted) {
      internal::CloseHud(false);
    }
  }
  // Nothing of ours on the game's binds while the layer is off.
  if (wanted) {
    reshade::register_event<reshade::addon_event::bind_pipeline>(internal::OnBindHudBlend);
    reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindHudTargets);
  } else {
    reshade::unregister_event<reshade::addon_event::bind_pipeline>(internal::OnBindHudBlend);
    reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindHudTargets);
  }
}

// Whether frame generation is asked for (anti_aliasing.hpp keeps the frames then).
inline bool Wanted() {
  const std::shared_lock lock(internal::state.mutex);
  return internal::state.settings.multiplier != 0;
}

// Whether the helper presents the game's frames (its Reflex paces the game then: reflex.hpp steps aside).
inline bool Presenting() {
  const std::shared_lock lock(internal::state.mutex);
  return internal::state.presenting;
}

// The addon's swap chain shaders and its shader constants (`injection_bytes` at `injection`: kept while installed; its
// swap chain shader reads them from register `injection_slot`), and its scRGB to HDR10 shader. An addon whose scRGB
// chain can turn SDR (output_encoding.hpp's Follow) also gives the shader from that linear light to the SDR signal, and
// its flag (kept while installed): not 0 while the chain holds it.
inline void Install(std::span<const uint8_t> vertex_code, std::span<const uint8_t> pixel_code, const void* injection, UINT injection_bytes,
                    std::span<const uint8_t> hdr10_pixel_code, UINT injection_slot = internal::INJECTION_SLOT,
                    std::span<const uint8_t> sdr_linear_pixel_code = {}, const float* sdr_linear_output = nullptr) {
  {
    const std::unique_lock lock(internal::state.mutex);
    internal::state.vertex_code = vertex_code;
    internal::state.pixel_code = pixel_code;
    internal::state.hdr10_pixel_code = hdr10_pixel_code;
    internal::state.sdr_linear_pixel_code = sdr_linear_pixel_code;
    internal::state.sdr_linear_output = sdr_linear_output;
    internal::state.injection = injection;
    internal::state.injection_bytes = injection_bytes;
    internal::state.injection_slot = injection_slot;
  }
  reshade::register_event<reshade::addon_event::reshade_present>(internal::OnReshadePresent);
  reshade::register_event<reshade::addon_event::reshade_open_overlay>(internal::OnOpenOverlay);
  reshade::register_event<reshade::addon_event::destroy_swapchain>(internal::OnDestroySwapchain);
}

inline void InstallHaze(const HazePass& pass) {
  const std::unique_lock lock(internal::state.mutex);
  internal::state.haze_pass = pass;
}

// The HUD's opacity goes to frame generation in this game (HudLayer): fg_hud_alpha.cs_5_0.hlsl's code and fg_hud_alpha_shown.cs_5_0.hlsl's.
inline void InstallHudLayer(std::span<const uint8_t> code, std::span<const uint8_t> shown_code) {
  const std::unique_lock lock(internal::state.mutex);
  internal::state.hud.code = code;
  internal::state.hud.shown_code = shown_code;
}

// The game's own answer whether its pause menu is open (Attila 64's plug-in gives it; null: none), asked once a present on the
// thread that presents, without this header's lock: a call may still run when this returns, so its code stays loaded.
inline void SetMenuOpen(bool (*menu_open)() noexcept) {
  const std::unique_lock lock(internal::state.mutex);
  internal::state.menu_open = menu_open;
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::reshade_present>(internal::OnReshadePresent);
  reshade::unregister_event<reshade::addon_event::reshade_open_overlay>(internal::OnOpenOverlay);
  reshade::unregister_event<reshade::addon_event::destroy_swapchain>(internal::OnDestroySwapchain);
  Update({});  // the HUD layer's events, and the game's blend state
  internal::UnhookPresent();
  const std::unique_lock lock(internal::state.mutex);
  internal::state.hud = {};
  internal::state.objects = {};
  internal::state.vertex_code = {};
  internal::state.pixel_code = {};
  internal::state.hdr10_pixel_code = {};
  internal::state.sdr_linear_pixel_code = {};
  internal::state.sdr_linear_output = nullptr;
  internal::state.injection = nullptr;
  internal::state.haze_pass = {};
  internal::state.menu_open = nullptr;
}

// The game's device is going away: the objects on it with it.
inline void OnDestroyDevice(ID3D11Device* device) {
  const std::unique_lock lock(internal::state.mutex);
  ComPtr<ID3D11Device> objects_device = internal::state.objects.device;
  if (objects_device.Get() == device) {
    // The HUD layer without a call on the dead context.
    internal::hud_picture.store(nullptr, std::memory_order_relaxed);
    internal::state.hud.whole = false;
    internal::state.hud.context = nullptr;
    internal::state.hud.game.Reset();
    internal::state.objects = {};
  }
}

}  // namespace twattila::frame_generation
