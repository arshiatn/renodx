/*
 * Copyright (C) 2024 Carlos Lopez
 * SPDX-License-Identifier: MIT
 */

// R.U.S.E. (64-bit, DX9). Needs the in-game HDR setting on: that path renders a 10-bit
// scene with bloom (postprocess00, 0x232EB5DF). The game has no tonemapper, its 8-bit back
// buffer clips at 1. Keep the native scene targets and tonemap into the FP16 output buffer.
// DX9 has no HDR swap chain: RenoDX presents through a DX11 one (device proxy).

#define ImTextureID ImU64

#define RENODX_MODS_SWAPCHAIN_VERSION 2
#define DEBUG_LEVEL_0

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

#include <d3d9.h>
#include <dxgi1_6.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../mods/shader.hpp"
#include "../../mods/swapchain.hpp"
#include "../../utils/platform.hpp"
#include "../../utils/settings.hpp"
#include "../../utils/trace.hpp"
#include "../../utils/swapchain.hpp"
#include "../../utils/vtable.hpp"
#include "../twattila/credits.hpp"
#include "../twattila/frame_generation.hpp"
#include "../twattila/old_addon_files.hpp"
#include "../twattila/output_encoding.hpp"
#include "../twattila/psycho35_settings.hpp"
#include "../twattila/reflex.hpp"
#include "../twattila/reshade_addons.hpp"
#include "../twattila/settings_pages.hpp"
#include "./bridge.hpp"
#include "./bridge_replay.hpp"
#include "./option_ini.hpp"
#include "./ray_tracing.hpp"
// RENODX_TW_PROFILE's action: rt_core's Record Ray Tracing Profile (no Total War ray-tracing scene here: rt_scene.hpp
// pulls Attila's shaders). After ray_tracing.hpp, which brings rt_core.
#define RENODX_TEST_HOOKS_PROFILE twattila::rt_scene::StartProfile
#include "../twattila/test_hooks.hpp"
#include "./shared.h"

constexpr char BUILD_DATE[] = __DATE__;
constexpr char BUILD_TIME[] = __TIME__;

namespace {

ShaderInjectData shader_injection;
static_assert(sizeof(ShaderInjectData) == 11 * 4 * sizeof(float), "Keep the DX9 c200-c210 injection layout in sync.");
// Capture controls once for all replaced draws in a host frame. Presentation
// uses a fixed nit reference, so UI changes cannot rescale an older scene frame.
ShaderInjectData frame_injection;
bool frame_latched = false;
bool display_target_known = false;  // this frame's (OnFrameShaderDraw)
float current_settings_mode = 0.f;

// Frame Trace (a restart row: utils/trace.hpp's events stay registered while it is on): one host frame's binds,
// constants, targets and draws into ReShade.log, from the button or a renodx_trace_now file next to the exe.
bool frame_trace_enabled = false;
bool frame_trace_requested = false;
std::filesystem::path frame_trace_marker;

// The whole-package round's first pieces (plan.md 10b W1, D1), restart rows for the test run: with Frame Trace on, every
// resource the game makes goes to ReShade.log (pools, usages, formats, samples: the B0 trace saw none); Readable Scene
// Depth makes the game's single-sample depth surfaces wider than 512 INTZ textures (ReShade's generic depth add-on does
// the same on D3D9), the upscalers' and the ground shadows' depth.
bool readable_depth_enabled = false;

// Frame generation through the helper (bridge.hpp's HUD-less image, twattila/frame_generation.hpp) and Reflex on the
// proxy's device (twattila/reflex.hpp): Attila's rows. The game's D3D9Ex queue one frame deep while either paces it.
struct GenerationSliders {
  float frame_generation = 0.f;  // off, 2x-6x, Dynamic
  float reflex = 1.f;            // off, on, on + boost
  float frame_limit = 0.f;       // frames per second (0: none)
  float hud_recomposition = 1.f;
  float hud_recomposition_xess = 0.f;  // XeSS's own, Attila's
  float preset = 0.f;            // the driver's, A, B, C
  float debug_view = 0.f;        // off, the HUD-less image, the UI layer
} generation_sliders;
UINT host_frame_latency = 3u;  // IDirect3DDevice9Ex's default
// Whether the helper presents the frames (frame generation), and its changes logged this start (a few, never a line a frame).
bool generation_presenting = false;
// The DX11 proxy stopped for good (its device removed, or not made: utils/device_proxy.hpp), until the game's next swap chain.
bool proxy_stopped = false;
bool replay_before_stop = false;  // the replay's row then
bool replay_followed = false;     // this start follows the game's buffers and draws for the replay (its events registered)
uint32_t generation_changes_logged = 0;

void OnLogResource(reshade::api::device* device, const reshade::api::resource_desc& desc, const reshade::api::subresource_data*,
                   reshade::api::resource_usage, reshade::api::resource resource) {
  if (device->get_api() != reshade::api::device_api::d3d9) return;
  reshade::log::message(
      reshade::log::level::info,
      std::format("[R.U.S.E.] resource 0x{:x}: type {} {} heap {} usage 0x{:x} flags 0x{:x}", resource.handle,
                  static_cast<uint32_t>(desc.type),
                  (desc.type == reshade::api::resource_type::buffer)
                      ? std::format("{} bytes stride {}", desc.buffer.size, desc.buffer.stride)
                      : std::format("{}x{} levels {} format {} samples {}", desc.texture.width, desc.texture.height,
                                    desc.texture.levels, static_cast<uint32_t>(desc.texture.format), desc.texture.samples),
                  static_cast<uint32_t>(desc.heap), static_cast<uint32_t>(desc.usage), static_cast<uint32_t>(desc.flags))
          .c_str());
}

// The bridge's events (bridge.hpp), registered with the Anti-Aliasing row: the bound target / depth / scene texture, the
// game's constants and every draw (the jitter).
void OnBridgeBindTargets(reshade::api::command_list* cmd_list, uint32_t count, const reshade::api::resource_view* targets,
                         reshade::api::resource_view depth_stencil) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d9) return;
  const uint64_t render_target = ((count > 0) ? targets[0].handle : 0u);
  if (render_target != ruse::bridge::state.render_target) {
    ruse::ray_tracing::CloseSpriteLayers(reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native()));
  }
  ruse::bridge::NoteTargets(render_target, depth_stencil.handle);
}

void OnBridgeBindViewports(reshade::api::command_list* cmd_list, uint32_t first, uint32_t count, const reshade::api::viewport* viewports) {
  if (first != 0 || count == 0 || cmd_list->get_device()->get_api() != reshade::api::device_api::d3d9) return;
  ruse::bridge::NoteViewport(viewports[0].x, viewports[0].y, viewports[0].width, viewports[0].height);
}

void OnBridgePushDescriptors(reshade::api::command_list*, reshade::api::shader_stage stages, reshade::api::pipeline_layout,
                             uint32_t layout_param, const reshade::api::descriptor_table_update& update) {
  // ReShade's D3D9 layout: parameter 1 the pixel samplers with their textures.
  if (layout_param != 1 || update.binding > 1 || update.count == 0
      || update.type != reshade::api::descriptor_type::sampler_with_resource_view) {
    return;
  }
  uint64_t& texture = (update.binding == 0 ? ruse::bridge::state.pixel_texture_0 : ruse::bridge::state.pixel_texture_1);
  texture = static_cast<const reshade::api::sampler_with_resource_view*>(update.descriptors)[0].view.handle;
}

void OnBridgePushConstants(reshade::api::command_list*, reshade::api::shader_stage, reshade::api::pipeline_layout,
                           uint32_t layout_param, uint32_t first, uint32_t count, const void* values) {
  ruse::bridge::OnPushConstants(layout_param, first, count, values);
}

bool OnBridgeDrawIndexed(reshade::api::command_list* cmd_list, uint32_t index_count, uint32_t, uint32_t first_index, int32_t vertex_offset,
                         uint32_t) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d9) return false;
  if (ruse::ray_tracing::SkipsShadowMapDraw(cmd_list)) return true;
  if (ruse::bridge::state.post_surface) {
    ruse::bridge::KeepHudless(reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native()));
  }
  ruse::ray_tracing::BindUntraced(reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native()));
  if (ruse::ray_tracing::Shading() && ruse::bridge::IsSceneDraw()) {
    ruse::ray_tracing::OnSceneDraw(cmd_list);
  }
  if (ruse::ray_tracing::state.guides) {
    ruse::ray_tracing::OnGuideDraw(cmd_list);
  }
  // A scene draw's vertex shader in the replay's table: where its camera is (c0 for one the table doesn't hold).
  const bool scene_draw = ruse::bridge::IsSceneDraw();
  const ruse::replay::ReplayShader* shader = nullptr;
  if (scene_draw) {
    const uint32_t hash = renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::vertex_shader);
    const auto found = std::ranges::lower_bound(ruse::replay::SHADERS, hash, {}, &ruse::replay::ReplayShader::hash);
    if (found != ruse::replay::SHADERS.end() && found->hash == hash) {
      shader = &*found;
    }
  }
  ruse::bridge::OnDraw(cmd_list, (shader != nullptr) ? shader->clip : 0, shader != nullptr);
  ruse::ray_tracing::OnSpriteDraw(cmd_list);
  if (ruse::replay::state.enabled && scene_draw) {
    // Its pixel shader names the cut-outs (the rays').
    const uint32_t pixel_shader =
        (ruse::replay::state.rays ? renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::pixel_shader) : 0u);
    ruse::replay::Record(shader, pixel_shader, index_count, first_index, vertex_offset);
  }
  return false;
}

// Frame generation: the UI's first draw when it isn't indexed (the HUD-less image before it).
bool OnBridgeDraw(reshade::api::command_list* cmd_list, uint32_t, uint32_t, uint32_t, uint32_t) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d9) return false;
  if (ruse::ray_tracing::SkipsShadowMapDraw(cmd_list)) return true;
  if (ruse::bridge::state.post_surface) {
    ruse::bridge::KeepHudless(reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native()));
  }
  if (ruse::ray_tracing::state.guides) {
    ruse::ray_tracing::OnGuideDraw(cmd_list);
  }
  ruse::ray_tracing::OnSpriteDraw(cmd_list);
  return false;
}

// The game's copy of its small picture (its Render size reduction) over the final post drawn at the display's size: not
// drawn. Registered after the bridge's draw events (the HUD-less image is taken before the first draw after the post); ReShade
// calls every draw callback, also after one said skip.
bool SkipsGameCopy(reshade::api::command_list* cmd_list) {
  return ruse::bridge::state.skip_copy[0] != 0 && cmd_list->get_device()->get_api() == reshade::api::device_api::d3d9
         && renodx::utils::swapchain::HasBackBufferRenderTarget(cmd_list)
         && ruse::bridge::SkipsCopy(reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native()));
}

bool OnCopyDraw(reshade::api::command_list* cmd_list, uint32_t, uint32_t, uint32_t, uint32_t) {
  return SkipsGameCopy(cmd_list);
}

bool OnCopyDrawIndexed(reshade::api::command_list* cmd_list, uint32_t, uint32_t, uint32_t, int32_t, uint32_t) {
  return SkipsGameCopy(cmd_list);
}

// The proxy's device going: frame generation's and Reflex's objects on it with it; the game's: the next one starts at
// its default frame latency.
void OnDestroyGenerationDevice(reshade::api::device* device) {
  if (device->get_api() == reshade::api::device_api::d3d9) {
    host_frame_latency = 3u;
    return;
  }
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  twattila::frame_generation::OnDestroyDevice(native);
  twattila::reflex::OnDestroyDevice(native);
}

// The scene's size from now on, and everything of ours made at the old one gone (made again at its next use). The patched
// shaders' texel size too, in the frame's controls as well (latched before the camera pass).
void ChangeRenderSize(IDirect3DDevice9* host, UINT width, UINT height) {
  if (width == ruse::bridge::state.width && height == ruse::bridge::state.height) return;
  ruse::ray_tracing::ReleaseHost(host);
  ruse::bridge::SetRenderSize(host, width, height);
  for (auto* injection : {&shader_injection, &frame_injection}) {
    injection->rays_texel_x = 1.f / static_cast<float>(std::max(width, 1u));
    injection->rays_texel_y = 1.f / static_cast<float>(std::max(height, 1u));
    injection->rays_half_texel_x = 0.5f * injection->rays_texel_x;
    injection->rays_half_texel_y = 0.5f * injection->rays_texel_y;
  }
}

bool OnCreateDepthResource(reshade::api::device* device, reshade::api::resource_desc& desc, reshade::api::subresource_data*,
                           reshade::api::resource_usage) {
  if (device->get_api() != reshade::api::device_api::d3d9) return false;
  // Surfaces only: a D24 texture may be sampled as a hardware shadow map (PCF), which INTZ would break.
  if (desc.type != reshade::api::resource_type::surface || (desc.usage & reshade::api::resource_usage::depth_stencil) == 0) return false;
  // Any size a main pass can have: the game draws at its own Render size reduction, into surfaces it shares between its
  // passes (bridge.hpp). ReShade's rule [REF: ReShade examples/09-depth/generic_depth_addon.cpp on_create_resource].
  if (desc.texture.width <= 512) return false;
  // The game's MSAA (Option.ini MainRTAA above 1x): its main pass's depth (B0 trace: one depth for the shadow-map, sprite
  // and main passes) can't be read; the scene draws stay the game's (bridge.hpp NoteViewport) until a start without it.
  if (desc.texture.samples > 1) return false;
  if (desc.texture.format != reshade::api::format::d24_unorm_s8_uint && desc.texture.format != reshade::api::format::d24_unorm_x8_uint) {
    return false;
  }
  desc.texture.format = reshade::api::format::intz;
  desc.usage |= reshade::api::resource_usage::shader_resource;
  reshade::log::message(reshade::log::level::info,
                        std::format("[R.U.S.E.] depth {}x{} made readable (INTZ)", desc.texture.width, desc.texture.height).c_str());
  return true;
}

// Graphics 2 of 2 (ATN Q7): values the game reads from its Option.ini ([advanced_video]: the ClusterLoadSaverOptions
// list) above what its menu sets. The game reads the file at start and writes it only when its options menu applies
// (SaveCommandName) or the file fails to load (ForceSaveIfNotOk): a row writes the file when it changes and at each start,
// so it applies after a restart. The game's own value waits in ReShade.ini [RUSE Option.ini] for the row's return to
// Game's; a value the menu wrote since replaces it.
constexpr char GRAPHICS_2_SECTION[] = "Game Settings Above the Menu (Experimental, Restart Required)";
// Graphics 1 of 2 (Attila's graphics_page sections, in this order): the rays' presets and tests, then one section a job.
constexpr char RAYS_SECTION[] = "Ray Tracing (Experimental, Restart Required)";
constexpr char AA_SECTION[] = "Anti-Aliasing and Upscaling";
constexpr char SHADOWS_SECTION[] = "Shadows";
constexpr char AO_SECTION[] = "Ambient Occlusion";
constexpr char GI_SECTION[] = "Global Illumination";
constexpr char REFLECTIONS_SECTION[] = "Reflections and Water";
constexpr std::array<std::string_view, 6> GRAPHICS_1_SECTIONS = {RAYS_SECTION, AA_SECTION, SHADOWS_SECTION, AO_SECTION, GI_SECTION,
                                                                 REFLECTIONS_SECTION};

// The ray tracing presets: RT/PT every ray-traced row on (the bounce and the water at Ray-Traced; Path-Traced stays the
// player's choice), No RT/PT every one off.
const std::vector<std::pair<std::string, float>> RAYS_ON = {{"RuseRayTracedGroundShadows", 1.f},
                                                            {"RuseRayTracedObjectShadows", 1.f},
                                                            {"RuseRayTracedGroundOcclusion", 1.f},
                                                            {"RuseGroundLightBounce", 2.f},
                                                            {"RuseWaterReflections", 2.f},
                                                            {"RayTracingDenoiser", 1.f}};
const std::vector<std::pair<std::string, float>> RAYS_OFF = {{"RuseRayTracedGroundShadows", 0.f},
                                                             {"RuseRayTracedObjectShadows", 0.f},
                                                             {"RuseRayTracedGroundOcclusion", 0.f},
                                                             {"RuseGroundLightBounce", 0.f},
                                                             {"RuseWaterReflections", 0.f}};
using ruse::option_ini::GameOption;
std::vector<std::pair<renodx::utils::settings::Setting*, GameOption>> game_options;

void ApplyGameOption(const GameOption& option, int choice) {
  if (option.needs_helper && !twattila::dlaa_bridge::HelperInstalled()) {
    choice = 0;
  }
  // A smaller picture only for the upscaler to bring up.
  if (option.scales && renodx::utils::settings::FindSetting("RuseAntiAliasing")->GetValue() == 0.f) {
    choice = 0;
  }
  // LocalSaveDir: Steam's userdata\<user>\21970\local beside the steamclient64.dll the game loaded (the newest of its users).
  static const std::filesystem::path OPTION_INI = [] {
    std::filesystem::path newest;
    std::wstring module;
    if (HMODULE steam = GetModuleHandleW(L"steamclient64.dll"); steam != nullptr) {
      module.resize(MAX_PATH);
      module.resize(GetModuleFileNameW(steam, module.data(), MAX_PATH));
    }
    std::error_code error;
    std::filesystem::file_time_type newest_time;
    const auto users = std::filesystem::path(module).parent_path() / L"userdata";
    for (const auto& user : std::filesystem::directory_iterator(users, error)) {
      auto candidate = user.path() / L"21970" / L"local" / L"Option.ini";
      const auto time = std::filesystem::last_write_time(candidate, error);
      if (error) {
        error.clear();
        continue;
      }
      if (newest.empty() || time > newest_time) {
        newest = std::move(candidate);
        newest_time = time;
      }
    }
    if (newest.empty()) {
      reshade::log::message(reshade::log::level::warning, "[R.U.S.E.] Option.ini not found (Steam's userdata): Graphics 2 of 2 does nothing");
    }
    return newest;
  }();
  if (OPTION_INI.empty()) return;
  ruse::option_ini::Apply(OPTION_INI, option, choice, ruse::bridge::state.display_width, ruse::bridge::state.display_height);
}

// Every row that writes the game's Option.ini at its current value (at each start, and after a preset set them).
void ApplyGameOptions() {
  for (const auto& [setting, option] : game_options) {
    ApplyGameOption(option, static_cast<int>(setting->GetValue()));
  }
}

// The Anti-Aliasing row's value for this GPU: DLSS on NVIDIA's (DLSS starts there alone), XeSS on Intel's, else FSR.
float VendorAntiAliasing() {
  return twattila::dlaa_bridge::OnNvidia() ? 1.f : ((twattila::dlaa_bridge::gpu_vendor == 0x8086) ? 3.f : 2.f);
}

// The game's GPU's vendor from the proxy's device (read once; RENODX_TW_FAKE_VENDOR in tests), and a saved DLSS run and
// saved as this GPU's (Attila's saved DLSS). Before the bridge's first evaluation and at the proxy's presents (the row's
// list and the RT/PT button without the bridge).
void ChooseUpscaler() {
  if (renodx::utils::device_proxy::proxy_device_reshade == nullptr) return;
  twattila::dlaa_bridge::ReadGpuVendor(reinterpret_cast<ID3D11Device*>(renodx::utils::device_proxy::proxy_device_reshade->get_native()));
  auto& bridge = ruse::bridge::state;
  // An unknown vendor (no DXGI adapter read) is not NVIDIA's (OnNvidia) but changes no saved choice.
  if (!bridge.enabled || bridge.upscaler != twattila::dlaa_bridge::UPSCALER_DLSS || twattila::dlaa_bridge::gpu_vendor == 0
      || twattila::dlaa_bridge::OnNvidia()) {
    return;
  }
  const float choice = VendorAntiAliasing();
  bridge.upscaler = (choice == 3.f) ? twattila::dlaa_bridge::UPSCALER_XESS : twattila::dlaa_bridge::UPSCALER_FSR;
  renodx::utils::settings::UpdateSetting("RuseAntiAliasing", choice);
  reshade::log::message(reshade::log::level::info,
                        std::format("[R.U.S.E.] Anti-aliasing: DLSS needs an NVIDIA GPU: {} instead (saved)", ruse::bridge::UpscalerName()).c_str());
}

// ReShade's DX9 Present callback runs before its DX9 overlay and the native
// Present. The nested HDR proxy has already displayed the frame at that point.
// Suppress the subsequent native presentation so its stale 8-bit buffer cannot
// overwrite the HDR window. Keep this workaround local to R.U.S.E.
using D3D9PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using D3D9PresentExFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9Ex*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
using D3D9SwapchainPresentFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
using DXGIPresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using D3D9DrawIndexedFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
using D3D9SetSamplerStateFn = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, DWORD, D3DSAMPLERSTATETYPE, DWORD);
D3D9PresentFn original_present = nullptr;
D3D9PresentExFn original_present_ex = nullptr;
D3D9SwapchainPresentFn original_swapchain_present = nullptr;
DXGIPresentFn original_proxy_present = nullptr;
D3D9DrawIndexedFn original_draw_indexed = nullptr;
D3D9SetSamplerStateFn original_set_sampler_state = nullptr;
renodx::utils::vtable::Slot<D3D9PresentFn> present_slot;
renodx::utils::vtable::Slot<D3D9PresentExFn> present_ex_slot;
renodx::utils::vtable::Slot<D3D9SwapchainPresentFn> swapchain_present_slot;
renodx::utils::vtable::Slot<DXGIPresentFn> proxy_present_slot;
renodx::utils::vtable::Slot<D3D9DrawIndexedFn> gui_draw_slot;
renodx::utils::vtable::Slot<D3D9SetSamplerStateFn> sampler_state_slot;
IDirect3DDevice9* hooked_device = nullptr;
IDirect3DDevice9Ex* hooked_device_ex = nullptr;
IDirect3DSwapChain9* hooked_swapchain = nullptr;
IDXGISwapChain* hooked_proxy_swapchain = nullptr;
bool present_hook_attempted = false;
thread_local IDirect3DDevice9* presenting_host = nullptr;
thread_local bool proxy_present_started = false;
thread_local bool proxy_present_finished = false;
thread_local bool skip_host_present = false;
thread_local UINT host_sync_interval = 1u;
thread_local bool native_gui_phase = false;

bool ConsumeHostPresentSkip() {
  if (presenting_host != hooked_device || !skip_host_present) return false;
  skip_host_present = false;
  // Preserve the game's device-loss/reset handling when the native device fails.
  return SUCCEEDED(presenting_host->TestCooperativeLevel());
}

bool ShouldIsolateNativeGui(reshade::api::effect_runtime* runtime) {
  if (runtime->get_device()->get_api() != reshade::api::device_api::d3d9) return false;
  if (!skip_host_present || !proxy_present_finished) return false;
  if (gui_draw_slot.installed_address == nullptr || hooked_device == nullptr) return false;
  if (presenting_host != hooked_device
      || reinterpret_cast<IDirect3DDevice9*>(runtime->get_device()->get_native()) != hooked_device) return false;
  return SUCCEEDED(hooked_device->TestCooperativeLevel());
}

bool OnOpenReShadeOverlay(reshade::api::effect_runtime* runtime, bool open, reshade::api::input_source) {
  return open && ShouldIsolateNativeGui(runtime);
}

void OnReShadeOverlay(reshade::api::effect_runtime* runtime) {
  if (runtime->get_device()->get_api() != reshade::api::device_api::d3d9) return;
  // ReShade emits this after building all windows, including the startup banner,
  // and before submitting ImGui's indexed draws. Closing alone does not remove
  // the banner or widgets already built for this frame; the native draw filter does.
  native_gui_phase = presenting_host == hooked_device && hooked_device != nullptr
                     && reinterpret_cast<IDirect3DDevice9*>(runtime->get_device()->get_native()) == hooked_device;
  if (ShouldIsolateNativeGui(runtime)) {
    runtime->open_overlay(false, reshade::api::input_source::none);
  }
}

void OnReShadePresent(reshade::api::effect_runtime* runtime) {
  if (runtime->get_device()->get_api() == reshade::api::device_api::d3d9) {
    native_gui_phase = false;
  }
}

HRESULT STDMETHODCALLTYPE DrawNativeIndexed(
    IDirect3DDevice9* native, D3DPRIMITIVETYPE type, INT vertex_offset,
    UINT first_vertex, UINT vertex_count, UINT first_index, UINT primitive_count) {
  if (native == hooked_device && presenting_host == hooked_device && native_gui_phase) {
    if (skip_host_present && proxy_present_finished
        && SUCCEEDED(native->TestCooperativeLevel())) {
      return D3D_OK;
    }
  }
  return original_draw_indexed(native, type, vertex_offset, first_vertex, vertex_count, first_index, primitive_count);
}

// The upscaler's texture bias over the game's own (bridge.hpp SamplerBias), which it sets by material between the draws.
// Not inside a present: ReShade's own draws there (overlay, effects) set every sampler state too, and a state block puts
// the game's back without a call through here, so the record would keep ReShade's 0 for the game's bias.
HRESULT STDMETHODCALLTYPE SetNativeSamplerState(IDirect3DDevice9* native, DWORD sampler, D3DSAMPLERSTATETYPE type, DWORD value) {
  if (native == hooked_device && presenting_host == nullptr) {
    if (type == D3DSAMP_MIPMAPLODBIAS) {
      value = ruse::bridge::SamplerBias(sampler, value);
    } else {
      if (sampler == 0) {
        ruse::bridge::NoteSampler0(type, value);
      }
      if (sampler < ruse::bridge::state.sampler_address.size() && (type == D3DSAMP_ADDRESSU || type == D3DSAMP_ADDRESSV)) {
        ruse::bridge::state.sampler_address[sampler][type - D3DSAMP_ADDRESSU] = value;
      }
    }
  }
  return original_set_sampler_state(native, sampler, type, value);
}

HRESULT STDMETHODCALLTYPE PresentHost(
    IDirect3DDevice9* native, const RECT* source, const RECT* dest, HWND window, const RGNDATA* dirty) {
  if (native == hooked_device && ConsumeHostPresentSkip()) return D3D_OK;
  return original_present(native, source, dest, window, dirty);
}

HRESULT STDMETHODCALLTYPE PresentHostEx(
    IDirect3DDevice9Ex* native, const RECT* source, const RECT* dest, HWND window, const RGNDATA* dirty, DWORD flags) {
  if (native == hooked_device_ex && ConsumeHostPresentSkip()) return D3D_OK;
  return original_present_ex(native, source, dest, window, dirty, flags);
}

HRESULT STDMETHODCALLTYPE PresentHostSwapchain(
    IDirect3DSwapChain9* native, const RECT* source, const RECT* dest, HWND window, const RGNDATA* dirty, DWORD flags) {
  if (native == hooked_swapchain && ConsumeHostPresentSkip()) return D3D_OK;
  return original_swapchain_present(native, source, dest, window, dirty, flags);
}

HRESULT STDMETHODCALLTYPE PresentProxy(IDXGISwapChain* native, UINT interval, UINT flags) {
  if (native != hooked_proxy_swapchain || presenting_host == nullptr || !proxy_present_started
      || (flags & DXGI_PRESENT_TEST) != 0u) {
    return original_proxy_present(native, interval, flags);
  }
  // The suppressed native Present supplied VSync. Move that pacing to DXGI;
  // ALLOW_TEARING is only valid with a zero synchronization interval.
  if (host_sync_interval != 0u) {
    flags &= ~DXGI_PRESENT_ALLOW_TEARING;
  }
  const HRESULT result = original_proxy_present(native, host_sync_interval, flags);
  proxy_present_finished = (result == S_OK);
  return result;
}

void UninstallPresentHooks() {
  // Frame generation's hook sits above `proxy_present_slot` in the same vtable slot: last in, first out.
  twattila::frame_generation::internal::UnhookPresent();
  presenting_host = nullptr;
  skip_host_present = false;
  proxy_present_started = false;
  proxy_present_finished = false;
  native_gui_phase = false;
  auto uninstall = []<typename Function>(renodx::utils::vtable::Slot<Function>* slot) {
    if (slot->installed_address == nullptr) return;
    try {
      renodx::utils::vtable::Uninstall(slot);
      *slot = {};
    } catch (const std::exception& error) {
      reshade::log::message(reshade::log::level::warning, error.what());
    }
  };
  uninstall(&proxy_present_slot);
  if (sampler_state_slot.installed_address != nullptr) {
    ruse::bridge::BiasSamplers(hooked_device, false);
  }
  uninstall(&sampler_state_slot);
  ruse::bridge::state.sampler_hook = sampler_state_slot.installed_address != nullptr;
  uninstall(&gui_draw_slot);
  uninstall(&swapchain_present_slot);
  uninstall(&present_ex_slot);
  uninstall(&present_slot);
  if (present_slot.installed_address == nullptr
      && present_ex_slot.installed_address == nullptr
      && swapchain_present_slot.installed_address == nullptr
      && proxy_present_slot.installed_address == nullptr
      && sampler_state_slot.installed_address == nullptr
      && gui_draw_slot.installed_address == nullptr) {
    hooked_device = nullptr;
    hooked_device_ex = nullptr;
    hooked_swapchain = nullptr;
    hooked_proxy_swapchain = nullptr;
    present_hook_attempted = false;
  }
}

void OnDestroyGameSwapchain(reshade::api::swapchain* swapchain, bool) {
  if (swapchain->get_device()->get_api() != reshade::api::device_api::d3d9
      && !renodx::utils::device_proxy::IsProxyDevice(swapchain->get_device())) return;
  // A D3D9 Reset (a resolution change, a lost device) ends the game's swap chain, not its device: the bridge's and the
  // rays' objects at the old size go (made again at the new one), the cut-outs' masks with them. The replay's buffer mirrors
  // stay (managed buffers survive a Reset).
  const bool game_ends = swapchain->get_device() == ruse::bridge::state.host_device;
  if (game_ends) {
    ruse::ray_tracing::ReleaseHost(reinterpret_cast<IDirect3DDevice9*>(swapchain->get_device()->get_native()));
    ruse::bridge::Release();
    ruse::replay::ReleaseMasks();
    ruse::bridge::state.game_samples = 0;  // its depths are made again after the Reset
  }
  UninstallPresentHooks();
  if (swapchain->get_device()->get_api() == reshade::api::device_api::d3d9) {
    // Also without the bridge (`host_device` is its): a Reset fails while a back buffer is held.
    ruse::bridge::state.display_target.Reset();
    ruse::bridge::state.post_layout.Reset();
  }
  if (game_ends) {
    // The Reset puts the samplers back to D3D9's defaults; the hooks' end has just given the game its own values.
    ruse::bridge::state.game_sampler_bias = {};
    ruse::bridge::state.game_samplers_set = 0;
    ruse::bridge::state.sampler_0 = decltype(ruse::bridge::state){}.sampler_0;
    ruse::bridge::state.sampler_0_set = 0;
    ruse::bridge::state.sampler_address = decltype(ruse::bridge::state){}.sampler_address;
  }
  frame_latched = false;
}

void OnFinishPresent(reshade::api::command_queue*, reshade::api::swapchain* swapchain) {
  if (swapchain->get_device()->get_api() == reshade::api::device_api::d3d9) {
    native_gui_phase = false;
    presenting_host = nullptr;
    skip_host_present = false;
    proxy_present_started = false;
    proxy_present_finished = false;
  }
}

void OnAfterProxyPresent(
    reshade::api::command_queue*, reshade::api::swapchain* swapchain,
    const reshade::api::rect*, const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  if (swapchain->get_device()->get_api() != reshade::api::device_api::d3d9) return;
  // Registered after the framework's proxy callback, so its recovery state has
  // been updated. Missing handoff, TEST-only, resize and failed proxy calls keep
  // the original native Present available.
  skip_host_present = presenting_host == hooked_device && hooked_device != nullptr
                      && proxy_present_finished
                      && renodx::utils::device_proxy::UseProxyRequested()
                      && renodx::utils::device_proxy::last_device_proxy_shared_resource.handle != 0u
                      && !renodx::utils::device_proxy::device_proxy_creation_failed
                      && !renodx::utils::device_proxy::proxy_device_needs_resize.load()
                      && renodx::utils::device_proxy::proxy_invalid_call_streak.load() == 0u;
}

bool IsAdvancedSettings() {
  return current_settings_mode == 1.f;
}

bool HasHDRScene() {
  return shader_injection.hdr >= 1.f && shader_injection.hdr <= 4.f;
}

// Every HDR mode's rows (Extra).
bool IsPsychoMode() {
  return HasHDRScene() && IsAdvancedSettings();
}

bool IsPsychoV31Mode() {
  return shader_injection.hdr >= 1.f && shader_injection.hdr <= 2.f && IsAdvancedSettings();
}

bool IsPsychoV35Mode() {
  return shader_injection.hdr == 3.f && IsAdvancedSettings();
}

bool IsHdrOutput() {
  return shader_injection.swap_chain_encoding != static_cast<float>(twattila::output_encoding::SDR);
}

// Hue Clip Emulation's default (test/tw_psychov35's hue report: closest to the game's SDR picture; part 5, the clip alone).
constexpr float HUE_CLIP_DEFAULT = 100.f;

// The controls a host frame draws with. SDR output: Peak, Paper White and UI all the display's white (the back buffer's
// 203-nit reference), so the game's picture reaches the display as it is. So too once the DX11 proxy stopped for good
// (`proxy_stopped`): the game presents its own 8-bit back buffer then, in the game's own look.
void LatchFrameInjection() {
  frame_injection = shader_injection;
  if (proxy_stopped) {
    frame_injection.hdr = 0.f;
    frame_injection.swap_chain_encoding = static_cast<float>(twattila::output_encoding::SDR);
  }
  if (!IsHdrOutput() || proxy_stopped) {
    frame_injection.peak_white_nits = RUSE_REFERENCE_WHITE;
    frame_injection.diffuse_white_nits = RUSE_REFERENCE_WHITE;
    frame_injection.graphics_white_nits = RUSE_REFERENCE_WHITE;
  }
  frame_injection.ui_scale = std::pow(std::max(frame_injection.graphics_white_nits, 1.f) / RUSE_REFERENCE_WHITE, 1.f / 2.2f);
  frame_injection.video_scale = std::pow(std::max(frame_injection.diffuse_white_nits, 1.f) / RUSE_REFERENCE_WHITE, 1.f / 2.2f);
}

bool OnFrameShaderDraw(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d9) return true;
  if (!frame_latched) {
    LatchFrameInjection();
    frame_latched = true;
  }
  // UI and video shaders can also draw into offscreen textures. Scale only
  // their final backbuffer draw, avoiding double scaling upstream.
  const bool on_back_buffer = renodx::utils::swapchain::HasBackBufferRenderTarget(cmd_list);
  frame_injection.ui_draw = (on_back_buffer ? 1.f : 0.f);
  // Learned again each frame: the back buffer's HDR copy is made again inside a session, and gone when the DX11 output stops.
  if (on_back_buffer && !display_target_known) {
    display_target_known = true;
    reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native())
        ->GetRenderTarget(0, ruse::bridge::state.display_target.ReleaseAndGetAddressOf());
  }
  return true;
}

void OnPresentFrame(
    reshade::api::command_queue* queue, reshade::api::swapchain* swapchain,
    const reshade::api::rect*, const reshade::api::rect*, uint32_t, const reshade::api::rect*) {
  auto* device = swapchain->get_device();
  // The nested DX11 proxy Present must not start a new host frame.
  if (device->get_api() != reshade::api::device_api::d3d9) {
    if (presenting_host != nullptr && renodx::utils::device_proxy::IsProxyDevice(device)) {
      ChooseUpscaler();
      ruse::ray_tracing::state.proxy_queue = queue;
      proxy_present_started = true;
      twattila::reflex::Update(swapchain, static_cast<uint32_t>(generation_sliders.reflex), twattila::reflex::FrameLimit(generation_sliders.frame_limit));
      auto* context = reinterpret_cast<ID3D11DeviceContext*>(queue->get_immediate_command_list()->get_native());
      renodx::utils::directx::TryNativeFromReShadeProxy(&context);
      ruse::bridge::KeepFrame(context);
      if (proxy_present_slot.installed_address == nullptr) {
        proxy_present_slot = {
            .object = reinterpret_cast<IDXGISwapChain*>(swapchain->get_native()),
            .index = 8u,
            .original = &original_proxy_present,
            .replacement = &PresentProxy,
        };
        try {
          renodx::utils::vtable::Install(&proxy_present_slot);
          hooked_proxy_swapchain = reinterpret_cast<IDXGISwapChain*>(swapchain->get_native());
        } catch (const std::exception& error) {
          reshade::log::message(reshade::log::level::warning, error.what());
        }
      }
    }
    return;
  }
  presenting_host = reinterpret_cast<IDirect3DDevice9*>(device->get_native());
  // The proxy stopped: everything of ours on its device goes, and the bridge, the rays and the replay stop with it.
  if (const bool stopped = renodx::utils::device_proxy::device_proxy_creation_failed; stopped != proxy_stopped) {
    proxy_stopped = stopped;
    if (stopped) {
      ruse::bridge::state.display_target.Reset();  // the HDR copy
      replay_before_stop = std::exchange(ruse::replay::state.enabled, false);
      if (auto* proxy = renodx::utils::device_proxy::proxy_device_reshade; proxy != nullptr) {
        OnDestroyGenerationDevice(proxy);
        ruse::replay::OnDestroyDevice(proxy);
        ruse::ray_tracing::OnDestroyDevice(proxy);
        ruse::bridge::OnDestroyDevice(proxy);
      }
      ruse::bridge::BiasSamplers(presenting_host, false);
      ruse::bridge::state.failed = true;
      ruse::ray_tracing::state.failed = true;
      reshade::log::message(reshade::log::level::warning,
                            "[R.U.S.E.] The HDR output stopped (its DirectX 11 device is gone): the game's own SDR picture until a restart");
    } else {
      ruse::replay::state.enabled = replay_before_stop;
    }
  }
  ruse::ray_tracing::CloseSpriteLayers(presenting_host);
  // For the replay below: the bridge's present ends the frame this camera is told by.
  std::array<double, 16> view_projection = {};
  std::array<double, 16> inverse_view_projection = {};
  const bool camera_known = ruse::bridge::state.camera_valid
                            && ruse::bridge::FindCamera(ruse::bridge::state.camera, &view_projection, &inverse_view_projection);
  ruse::bridge::OnPresent(presenting_host);
  const float multiplier = generation_sliders.frame_generation;
  twattila::frame_generation::Update({
      // 2-6 frames shown per rendered frame, 1 Dynamic, 0 off (twattila/feature_settings.hpp AaSettings).
      .multiplier = ((!ruse::bridge::state.enabled || proxy_stopped) ? 0u
                     : multiplier >= 6.f                             ? 1u
                     : multiplier >= 1.f                             ? static_cast<uint32_t>(multiplier) + 1u
                                                                     : 0u),
      .reflex_boost = generation_sliders.reflex == 2.f,
      .frame_limit = twattila::reflex::FrameLimit(generation_sliders.frame_limit),
      .preset = static_cast<uint32_t>(generation_sliders.preset),
      .hud_recomposition = (twattila::dlaa_bridge::FrameGenerationBackend() == twattila::dlaa_bridge::FG_BACKEND_XESS
                                ? generation_sliders.hud_recomposition_xess
                                : generation_sliders.hud_recomposition)
                           != 0.f,
      .debug_view = static_cast<uint32_t>(generation_sliders.debug_view),
      .sdr_output = shader_injection.swap_chain_encoding == static_cast<float>(twattila::output_encoding::SDR),
  });
  if (const bool presenting = ruse::bridge::state.enabled && twattila::frame_generation::Presenting();
      presenting != generation_presenting && generation_changes_logged <= 8) {
    generation_presenting = presenting;
    ++generation_changes_logged;
    reshade::log::message(
        reshade::log::level::info,
        std::format("[R.U.S.E.] Frame generation: {}{}",
                    (presenting ? (multiplier >= 6.f ? std::string("the helper presents (Dynamic)")
                                                     : std::format("the helper presents ({}x)", static_cast<int>(multiplier) + 1))
                                : std::string("off: the game presents its own frames")),
                    (generation_changes_logged > 8 ? " (no more of these lines this start)" : ""))
            .c_str());
  }
  if (const UINT latency = ((generation_sliders.reflex != 0.f || twattila::frame_generation::Wanted()) ? 1u : 3u);
      latency != host_frame_latency) {
    host_frame_latency = latency;
    if (Microsoft::WRL::ComPtr<IDirect3DDevice9Ex> host_ex; SUCCEEDED(presenting_host->QueryInterface(IID_PPV_ARGS(host_ex.GetAddressOf())))) {
      host_ex->SetMaximumFrameLatency(latency);
    }
  }
  if (ruse::ray_tracing::state.ground) {
    ruse::ray_tracing::OnPresent();
  }
  if (frame_trace_enabled) {
    std::error_code ignored;
    if (frame_trace_requested || std::filesystem::remove(frame_trace_marker, ignored)) {
      frame_trace_requested = false;
      renodx::utils::trace::trace_scheduled_device = device;
      reshade::log::message(reshade::log::level::info, "R.U.S.E.: frame trace scheduled.");
      ruse::replay::state.log_next = true;
    }
  }
  {
    const twattila::rt_scene::internal::CpuTime timed(ruse::ray_tracing::Timed(&ruse::ray_tracing::state.steps.replay));
    ruse::replay::Replay(camera_known ? std::span<const double>(inverse_view_projection) : std::span<const double>());
  }
  // For the units' motion every frame; with the rays alone only for a try that takes them: no replay work while they don't
  // trace.
  ruse::replay::state.recording = ruse::replay::state.motion
                                  || (ruse::replay::state.rays ? ruse::ray_tracing::SceneWanted() : ruse::replay::state.stream_out);
  native_gui_phase = false;
  skip_host_present = false;
  proxy_present_started = false;
  proxy_present_finished = false;
  host_sync_interval = 1u;
  if (presenting_host != nullptr && !present_hook_attempted) {
    present_hook_attempted = true;
    try {
      present_slot = {
          .object = presenting_host,
          .index = 17u,
          .original = &original_present,
          .replacement = &PresentHost,
      };
      renodx::utils::vtable::Install(&present_slot);
      hooked_device = presenting_host;
      if (SUCCEEDED(hooked_device->QueryInterface(IID_PPV_ARGS(&hooked_device_ex)))) {
        present_ex_slot = {
            .object = hooked_device_ex,
            .index = 121u,
            .original = &original_present_ex,
            .replacement = &PresentHostEx,
        };
        try {
          renodx::utils::vtable::Install(&present_ex_slot);
        } catch (...) {
          hooked_device_ex->Release();
          throw;
        }
        hooked_device_ex->Release();
      }
      if (SUCCEEDED(hooked_device->GetSwapChain(0, &hooked_swapchain))) {
        swapchain_present_slot = {
            .object = hooked_swapchain,
            .index = 3u,
            .original = &original_swapchain_present,
            .replacement = &PresentHostSwapchain,
        };
        try {
          renodx::utils::vtable::Install(&swapchain_present_slot);
        } catch (...) {
          hooked_swapchain->Release();
          throw;
        }
        hooked_swapchain->Release();
      }
      reshade::log::message(reshade::log::level::info, "R.U.S.E.: native DX9 Present guard installed.");
      gui_draw_slot = {
          .object = hooked_device,
          .index = 82u,
          .original = &original_draw_indexed,
          .replacement = &DrawNativeIndexed,
      };
      try {
        renodx::utils::vtable::Install(&gui_draw_slot);
        reshade::log::message(reshade::log::level::info, "R.U.S.E.: native DX9 GUI draw filter installed.");
      } catch (const std::exception& error) {
        // Keep the established Present guard if the optional GUI test hook fails.
        reshade::log::message(reshade::log::level::warning, error.what());
      }
      if (ruse::bridge::state.enabled) {
        sampler_state_slot = {
            .object = hooked_device,
            .index = 69u,
            .original = &original_set_sampler_state,
            .replacement = &SetNativeSamplerState,
        };
        try {
          renodx::utils::vtable::Install(&sampler_state_slot);
          ruse::bridge::state.sampler_hook = true;
        } catch (const std::exception& error) {
          reshade::log::message(reshade::log::level::warning,
                                (std::string("[R.U.S.E.] Anti-aliasing: the textures keep the game's sharpness (") + error.what() + ")").c_str());
        }
      }
    } catch (const std::exception& error) {
      reshade::log::message(reshade::log::level::warning, error.what());
      UninstallPresentHooks();
      present_hook_attempted = true;
    }
  }
  if (hooked_swapchain != nullptr) {
    D3DPRESENT_PARAMETERS parameters = {};
    if (SUCCEEDED(hooked_swapchain->GetPresentParameters(&parameters))) {
      switch (parameters.PresentationInterval) {
        case D3DPRESENT_INTERVAL_DEFAULT:
        case D3DPRESENT_INTERVAL_ONE:
          host_sync_interval = 1u;
          break;
        case D3DPRESENT_INTERVAL_TWO:
          host_sync_interval = 2u;
          break;
        case D3DPRESENT_INTERVAL_THREE:
          host_sync_interval = 3u;
          break;
        case D3DPRESENT_INTERVAL_FOUR:
          host_sync_interval = 4u;
          break;
        default:
          host_sync_interval = 0u;
          break;
      }
    }
  }
  if (!frame_latched) {
    // Screens without any known replacement still update output controls.
    LatchFrameInjection();
  }
  frame_latched = false;
  display_target_known = false;
}

// Reset (Extended) and SDR: every look control at its default.
void ApplyDefaultLook(float rendering_mode) {
  // Every look row (Motion Blur and Depth of Field at the game's 1 too); Peak, Paper White, UI and Output kept.
  renodx::utils::settings::UpdateSettings({
      {"rendering_mode", rendering_mode},

      // PsychoV31
      {"exposure", 1.f},
      {"highlights", 1.f},
      {"shadows", 1.f},
      {"contrast", 1.f},
      {"purity_scale", 1.f},
      {"cone_response_exponent", 1.f},
      {"hue_shift", 2.f},

      // Extra
      {"bloom", 1.f},
      {"vignette", 1.f},
      {"motion_blur",1.f},
      {"depth_of_field",1.f},
      {"video_autohdr", 0.f},
      {"video_dithering", 1.f},
  });
  renodx::utils::settings::UpdateSettings(twattila::psycho35::Defaults(HUE_CLIP_DEFAULT));
}

// ATN 2026-11-12: Musa's PsychoV35 at its defaults (the V35 fit, test/tw_ruse_bridge v35_fit.cpp: already the game's
// picture below white after the map's response); PsychoV31's sliders as before, for its modes.
void ApplyPsychoRecommended() {
  // The look rows (Motion Blur off: ATN 11-22, decisions 35; Video AutoHDR 0.2, hdr-review-rules); Peak, Paper White, UI
  // and Output kept.
  renodx::utils::settings::UpdateSettings(twattila::psycho35::Defaults(HUE_CLIP_DEFAULT));
  renodx::utils::settings::UpdateSettings({
      {"rendering_mode", 3.f},

      // PsychoV31
      {"exposure", 1.f},
      {"highlights", 1.65f},
      {"shadows", 1.f},
      {"contrast", 1.f},
      {"purity_scale", 1.f},
      {"cone_response_exponent", 1.f},
      {"hue_shift", 2.f},

      // Extra
      {"bloom", 1.f},
      {"vignette", 1.f},
      {"motion_blur",0.f},
      {"depth_of_field",1.f},
      {"video_autohdr", 0.2f},
      {"video_dithering", 1.f},
  });
}

renodx::mods::shader::CustomShaders custom_shaders;
renodx::utils::settings::Settings settings;

void BuildRuntimeData() {
  custom_shaders = {
      __ALL_CUSTOM_SHADERS,
  };
  for (auto& [hash, shader] : custom_shaders) {
    shader.on_draw = OnFrameShaderDraw;
  }
  // The bridge (bridge.hpp): the final post's HDRParam (c11.x) for the next frame's write-back, its depth (no scene
  // depth), its target for frame generation's HUD-less image; under the game's Render size reduction the post once more at
  // the display's size.
  for (const uint32_t post : {0x232EB5DFu, 0x2D5EFDE2u, 0x44550114u, 0x7E93D12Fu, 0xC3EBA3CAu, 0xFB692F37u, 0x0106B253u}) {
    custom_shaders[post].on_draw = [](reshade::api::command_list* cmd_list) {
      auto& bridge = ruse::bridge::state;
      bridge.hdr_param = bridge.pixel_registers[44];
      ruse::bridge::OnFinalPost(cmd_list, renodx::utils::swapchain::HasBackBufferRenderTarget(cmd_list), ruse::ray_tracing::state.camera_frame);
      return OnFrameShaderDraw(cmd_list);
    };
    custom_shaders[post].on_drawn = [](reshade::api::command_list* cmd_list) {
      ruse::bridge::OnFinalPostDrawn(cmd_list, renodx::utils::swapchain::HasBackBufferRenderTarget(cmd_list),
                                     renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::vertex_shader));
    };
  }

  // Settings ////////////////////////////////////////////////////////////////////////////////////////////////////////////////
  settings = {
      new renodx::utils::settings::Setting{
          .key = "SettingsMode",
          .binding = &current_settings_mode,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .can_reset = false,
          .label = "Settings Mode",
          .labels = {"Simple", "Advanced", "Graphics 1 of 2", "Graphics 2 of 2"},
          .is_global = true,
      },
      new renodx::utils::settings::Setting{
          .key = "peak_white_nits",
          .binding = &shader_injection.peak_white_nits,
          .default_value = 1000.f,
          .can_reset = false,
          .label = "Peak",
          .section = "General",
          .tooltip = "Target highlight peak in nits. The final HDR composite is limited to this value.",
          .min = 100.f,
          .max = 10000.f,
          .is_visible = []() { return HasHDRScene() && IsHdrOutput(); },
      },
      new renodx::utils::settings::Setting{
          .key = "diffuse_white_nits",
          .binding = &shader_injection.diffuse_white_nits,
          .default_value = 203.f,
          .label = "Paper White",
          .section = "General",
          .tooltip = "Brightness of the scene and cutscene video in nits.",
          .min = 1.f,
          .max = 500.f,
          .is_visible = IsHdrOutput,
      },
      new renodx::utils::settings::Setting{
          .key = "graphics_white_nits",
          .binding = &shader_injection.graphics_white_nits,
          .default_value = 203.f,
          .label = "UI",
          .section = "General",
          .tooltip = "Brightness of UI and HUD in nits.",
          .min = 1.f,
          .max = 500.f,
          .is_visible = IsHdrOutput,
      },
      new renodx::utils::settings::Setting{
          // ATN 2026-12-18 (R-2351): a new player starts with Extended, as Reset gives; PsychoV35 by the Recommended button.
          .key = "rendering_mode",
          .binding = &shader_injection.hdr,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 4.f,
          .label = "Rendering Mode",
          .section = "General",
          .tooltip = "Needs the in-game HDR setting on.\n"
                     "SDR: the game's original picture (no tonemapper, highlights clip).\n"
                     "PsychoV31 - Native Tone: applies PsychoV31 after the game's gamma/brightness response.\n"
                     "PsychoV31 - Full Replacement: PsychoV31 replaces that response.\n"
                     "PsychoV35: Musa's PsychoV35 after the map's own gamma/brightness, with Hue Clip Emulation (Recommended).\n"
                     "Extended: the game's picture up to Paper White, its clipped highlights rolled off to Peak.\n"
                     "All HDR modes retain the game's colour grading, bloom and vignette.",
          .labels = {"SDR", "HDR (PsychoV31 - Native Tone)", "HDR (PsychoV31 - Full Replacement)", "HDR (PsychoV35)", "HDR (Extended)"},
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "Reset (Faithful to SDR)",
          .section = "Presets",
          .group = "preset-line-1",
          .tooltip = "Selects HDR (Extended) with every look control at its default (Motion Blur and Depth of Field at 1).\n"
                     "Peak, Paper White, UI and Output are kept.",
          .on_change = []() {
            ApplyDefaultLook(4.f);
          },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "SDR",
          .section = "Presets",
          .group = "preset-line-1",
          .tooltip = "For displays without HDR: Rendering Mode SDR and Output SDR (restart the game if it was HDR),\n"
                     "every look control at its default. Peak, Paper White and UI are kept.",
          .on_change = []() {
            ApplyDefaultLook(0.f);
            renodx::utils::settings::UpdateSettings({{"SwapChainEncoding", static_cast<float>(twattila::output_encoding::SDR)}});
          },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "Recommended (PsychoV35)",
          .section = "Presets",
          .group = "preset-line-2",
          .tooltip = "Selects HDR (PsychoV35) with its controls at their defaults, Motion Blur off, Video AutoHDR 0.2.\n"
                     "Peak, Paper White, UI and Output are kept.",
          .on_change = []() {
            ApplyPsychoRecommended();
          },
      },

      // Psycho V31 //////////////////////////////////////////////////////////////////////////////
      new renodx::utils::settings::Setting{
          .key = "exposure",
          .binding = &shader_injection.exposure,
          .value_type = renodx::utils::settings::SettingValueType::FLOAT,
          .default_value = 1.00f,
          .label = "Exposure",
          .section = "Psycho V31",
          .min = 0.00f,
          .max = 2.00f,
          .format = "%.2f",
          .is_enabled = IsPsychoV31Mode,
          .is_visible = IsPsychoV31Mode,
      },
      new renodx::utils::settings::Setting{
          .key = "highlights",
          .binding = &shader_injection.highlights,
          .value_type = renodx::utils::settings::SettingValueType::FLOAT,
          .default_value = 1.00f,
          .label = "Highlights",
          .section = "Psycho V31",
          .min = 0.00f,
          .max = 2.00f,
          .format = "%.2f",
          .is_enabled = IsPsychoV31Mode,
          .is_visible = IsPsychoV31Mode,
      },
      new renodx::utils::settings::Setting{
          .key = "shadows",
          .binding = &shader_injection.shadows,
          .value_type = renodx::utils::settings::SettingValueType::FLOAT,
          .default_value = 1.00f,
          .label = "Shadows",
          .section = "Psycho V31",
          .min = 0.00f,
          .max = 2.00f,
          .format = "%.2f",
          .is_enabled = IsPsychoV31Mode,
          .is_visible = IsPsychoV31Mode,
      },
      new renodx::utils::settings::Setting{
          .key = "contrast",
          .binding = &shader_injection.contrast,
          .value_type = renodx::utils::settings::SettingValueType::FLOAT,
          .default_value = 1.00f,
          .label = "Contrast",
          .section = "Psycho V31",
          .min = 0.00f,
          .max = 2.00f,
          .format = "%.2f",
          .is_enabled = IsPsychoV31Mode,
          .is_visible = IsPsychoV31Mode,
      },
      new renodx::utils::settings::Setting{
          .key = "purity_scale",
          .binding = &shader_injection.saturation,
          .value_type = renodx::utils::settings::SettingValueType::FLOAT,
          .default_value = 1.00f,
          .label = "Saturation / Purity",
          .section = "Psycho V31",
          .min = 0.00f,
          .max = 2.00f,
          .format = "%.2f",
          .is_enabled = IsPsychoV31Mode,
          .is_visible = IsPsychoV31Mode,
      },
      new renodx::utils::settings::Setting{
          .key = "cone_response_exponent",
          .binding = &shader_injection.cone_response_exponent,
          .value_type = renodx::utils::settings::SettingValueType::FLOAT,
          .default_value = 1.00f,
          .label = "Cone Response Exponent",
          .section = "Psycho V31",
          .tooltip = "Multiplies Contrast to set PsychoV31's cone-response power.",
          .min = 0.00f,
          .max = 2.00f,
          .format = "%.2f",
          .is_enabled = IsPsychoV31Mode,
          .is_visible = IsPsychoV31Mode,
      },

      new renodx::utils::settings::Setting{
          .key = "hue_shift",
          .binding = &shader_injection.hue_shift,
          .value_type = renodx::utils::settings::SettingValueType::FLOAT,
          .default_value = 2.f,
          .label = "Highlight Hue Shift",
          .section = "Psycho V31",
          .tooltip = "Both PsychoV31 modes. 1 = bisector hue, 2 = cone-response hue (default).\n"
                     "Intermediate values blend these hue directions according to colour brightness.\n"
                     "Affects all hues; it does not select a fixed red/orange/yellow target.",
          .min = 1.f,
          .max = 2.f,
          .format = "%.2f",
          .is_enabled = IsPsychoV31Mode,
          .is_visible = IsPsychoV31Mode,
      },

      // Extra //////////////////////////////////////////////////////////////////////////////////
      new renodx::utils::settings::Setting{
          .key = "bloom",
          .binding = &shader_injection.bloom,
          .default_value = 1.f,
          .label = "Bloom",
          .section = "Extra",
          .tooltip = "Bloom multiplier. Needs the in-game HDR setting on.",
          .min = 0.f,
          .max = 2.f,
          .format = "%.2f",
          .is_enabled = IsPsychoMode,
          .is_visible = IsPsychoMode,
      },
      new renodx::utils::settings::Setting{
          .key = "vignette",
          .binding = &shader_injection.vignette,
          .default_value = 1.f,
          .label = "Vignette",
          .section = "Extra",
          .tooltip = "Multiplier on vignette mask.",
          .min = 0.f,
          .max = 2.f,
          .format = "%.2f",
          .is_enabled = IsPsychoMode,
          .is_visible = IsPsychoMode,
      },
            new renodx::utils::settings::Setting{
          .key = "motion_blur",
          .binding = &shader_injection.motion_blur,
          .value_type = renodx::utils::settings::SettingValueType::FLOAT,
          .default_value = 1.f,
          .label = "Motion Blur",
          .section = "Extra",
          .tooltip = "0 = off, 1 = the game's strength. Values between shorten the blur.\n"
                     "Works in every Rendering Mode, where the game's settings draw motion blur.",
          .min = 0.f,
          .max = 1.f,
          .format = "%.2f",
          .is_enabled = IsAdvancedSettings,
          .is_visible = IsAdvancedSettings,
      },
      new renodx::utils::settings::Setting{
          .key = "depth_of_field",
          .binding = &shader_injection.depth_of_field,
          .value_type = renodx::utils::settings::SettingValueType::FLOAT,
          .default_value = 1.f,
          .label = "Depth of Field",
          .section = "Extra",
          .tooltip = "0 = off, 1 = the game's strength. Values between soften the blur.\n"
                     "Works in every Rendering Mode, where the game applies depth of field.",
          .min = 0.f,
          .max = 1.f,
          .format = "%.2f",
          .is_enabled = IsAdvancedSettings,
          .is_visible = IsAdvancedSettings,
      },
      new renodx::utils::settings::Setting{
          .key = "video_autohdr",
          .binding = &shader_injection.video_autohdr,
          .default_value = 0.f,
          .label = "Video AutoHDR",
          .section = "Extra",
          .tooltip = "Makes the bright parts of the game's (SDR) videos and loading screens brighter: only what is above\n"
                     "mid gray, the brightest the most. 0 = off, 1 = video white reaches Peak.\n"
                     "High values can show banding (see Video Dithering).",
          .min = 0.f,
          .max = 1.f,
          .format = "%.2f",
          .is_enabled = []() { return HasHDRScene() && IsHdrOutput(); },
          .is_visible = IsPsychoMode,
      },
      new renodx::utils::settings::Setting{
          .key = "video_dithering",
          .binding = &shader_injection.video_dithering,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 1.f,
          .label = "Video Dithering",
          .section = "Extra",
          .tooltip = "Fine noise that hides banding in the brightened videos.\n"
                     "Only with Video AutoHDR above 0.",
          .labels = {"Off", "On"},
          .is_enabled = []() { return HasHDRScene() && IsHdrOutput() && shader_injection.video_autohdr > 0.f; },
          .is_visible = IsPsychoMode,
      },
  };
}

bool configured = false;
bool attached = false;
bool addon_registered = false;

}  // namespace

// Lifecycle /////////////////////////////////////////////////////////////////////////////////////////////////////////////////

void OnInitSwapchain(reshade::api::swapchain* swapchain, bool) {
  // The DX9 swap chain can't report the display's peak (only DXGI can): 1000 then.
  auto peak = renodx::utils::swapchain::GetPeakNits(swapchain);
  if (!peak.has_value()) {
    peak = 1000.f;
  }

  // find and set
  for (auto& setting : settings) {
    if (setting->binding != &shader_injection.peak_white_nits) continue;
    setting->default_value = peak.value();
    setting->max = std::max(peak.value(), setting->max);
    setting->can_reset = true;
    break;
  }
}

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX";
extern "C" __declspec(dllexport) constexpr const char* DESCRIPTION = "RenoDX - R.U.S.E. by ATN";

namespace {

void ConfigureAddon() {
  if (configured) return;

  // Construct the non-trivial containers here rather than during DLL loading.
  BuildRuntimeData();
  // 1: NVIDIA Reflex On (R-2016): a saved Off from the old default is cleared once.
  twattila::graphics_page::ClearSavedRows(1, {"Reflex"});

  // Shaders: DX9 has no constant buffers, the injection goes into pixel shader
  // constants c200-c210 (11 registers, shared.h; c210 the rays' texel). The game's shaders use the low registers.
  renodx::mods::shader::force_pipeline_cloning = true;
  renodx::mods::shader::expected_constant_buffer_space = 50;
  renodx::mods::shader::expected_constant_buffer_index = 13;
  renodx::mods::shader::constant_buffer_offset = 200 * 4;

  // Swapchain cb (the DX11 proxy)
  renodx::mods::swapchain::expected_constant_buffer_index = 13;
  renodx::mods::swapchain::expected_constant_buffer_space = 50;

  // DX9 presents through a DX11 HDR swap chain. The game renders into an FP16 copy of its
  // 8-bit back buffer, drawn to that swap chain with swap_chain_proxy_*.hlsl.
  renodx::mods::swapchain::use_device_proxy = true;
  renodx::mods::swapchain::use_resource_cloning = true;
  renodx::mods::swapchain::force_borderless = false;
  renodx::mods::swapchain::prevent_full_screen = true;
  renodx::mods::swapchain::swap_chain_proxy_vertex_shader = __swap_chain_proxy_vertex_shader_dx11;
  renodx::mods::swapchain::swap_chain_proxy_pixel_shader = __swap_chain_proxy_pixel_shader_dx11;

  // Do not upgrade the native packed 10-bit scene targets: that broad rule
  // produces a black scene in R.U.S.E. The proxy still supplies FP16 output.
  // DX9 shared-resource handoff has no keyed mutex. Finish each GPU side's
  // transfer before the other side reads/reuses it during loading transitions
  // (a restart row: off is an A/B for the U1 run, the Present guard fixed that corruption later).
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "ProxyGpuWaits",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 1.f,
        .label = "Wait for Each Frame Copy (Experimental)",
        .section = "Output (Restart Required)",
        .tooltip = "On (default): each frame's copy to the HDR output waits for the GPU.\n"
                   "Off: may be faster; turn it back on if loading screens show garbage.\n"
                   "Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
        .is_visible = IsAdvancedSettings,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    renodx::mods::swapchain::device_proxy_wait_idle_source = (setting->GetValue() != 0.f);
    renodx::mods::swapchain::device_proxy_wait_idle_destination = (setting->GetValue() != 0.f);
    settings.push_back(setting);
  }

  // Output (twattila/output_encoding.hpp): decided for each new DX9 swap chain (OnCreateSwapchain).
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "SwapChainEncoding",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = static_cast<float>(twattila::output_encoding::AUTO),
        .label = "Output",
        .section = "Output (Restart Required)",
        .tooltip = "HDR10: 10-bit. scRGB: 16-bit.\n"
                   "SDR: displays without HDR. Auto (default): HDR10 with Windows HDR on, else SDR.\n"
                   "Restart after changing this setting.",
        .labels = {"HDR10", "scRGB", "SDR", "Auto"},
        .is_global = true,
        .is_visible = IsAdvancedSettings,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    twattila::output_encoding::Configure({
        .shader_encoding = &shader_injection.swap_chain_encoding,
        .setting = static_cast<int>(setting->GetValue()),
        .first_start_without_hdr = []() { ApplyDefaultLook(0.f); },
        .first_start_key = "rendering_mode",
        .recommended_preset = []() { ApplyDefaultLook(4.f); },
        .log_name = "[R.U.S.E.]",
    });
    settings.push_back(setting);
  }
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "FrameTrace",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Frame Trace",
        .section = "Output (Restart Required)",
        .tooltip = "For testing: Trace One Frame writes one frame's draws, shaders and targets to ReShade.log.\n"
                   "Off (default) costs nothing. Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
        .is_visible = IsAdvancedSettings,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    frame_trace_enabled = (setting->GetValue() != 0.f);
    if (frame_trace_enabled) {
      std::wstring exe(32768, L'\0');
      exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
      frame_trace_marker = std::filesystem::path(exe).parent_path() / L"renodx_trace_now";
    }
    settings.push_back(setting);
    settings.push_back(new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::BUTTON,
        .label = "Trace One Frame",
        .section = "Output (Restart Required)",
        .on_change = []() { frame_trace_requested = true; },
        .is_visible = []() { return frame_trace_enabled && IsAdvancedSettings(); },
    });
  }
  // The red line without the helper beside the add-on (its full download): on General, and in the sections whose rows
  // need it (the HDR-only snapshot's item 3).
  const auto full_download_note = [](const char* section) {
    return new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = twattila::credits::FULL_DOWNLOAD_NOTE,
        .section = section,
        .tint = 0xFF5050,
        .is_visible = [] { return !twattila::dlaa_bridge::HelperInstalled(); },
    };
  };
  // Graphics 1 of 2's ray tracing presets.
  settings.insert(settings.end(), {
      full_download_note(RAYS_SECTION),
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::NO_RAYS_NOTE,
          .section = RAYS_SECTION,
          .tint = 0xFF5050,
          .is_visible = [] { return ruse::ray_tracing::state.ground && twattila::dlaa_bridge::RaysRefused(); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "RT/PT",
          .section = RAYS_SECTION,
          .group = "rays-presets",
          .tooltip = "Ray-traced shadows, ambient occlusion, light bounce and water reflections on (restart the game).\n"
                     "The rays need Anti-Aliasing: the game's becomes DLSS (XeSS on Intel, FSR on AMD).",
          .on_change = [] {
            renodx::utils::settings::UpdateSettings(RAYS_ON);
            if (auto* anti_aliasing = renodx::utils::settings::FindSetting("RuseAntiAliasing");
                anti_aliasing != nullptr && anti_aliasing->GetValue() == 0.f) {
              renodx::utils::settings::UpdateSetting("RuseAntiAliasing", VendorAntiAliasing());
            }
            ApplyGameOptions();
          },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "No RT/PT (Recommended)",
          .section = RAYS_SECTION,
          .group = "rays-presets",
          .tooltip = "Ray-traced shadows and ambient occlusion off, light bounce and water reflections off (also the\n"
                     "screen-space ones). Restart the game.",
          .on_change = [] {
            renodx::utils::settings::UpdateSettings(RAYS_OFF);
          },
      },
  });
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "ReadableDepth",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Readable Scene Depth (Testing)",
        .section = RAYS_SECTION,
        .tooltip = "For testing: makes the game's scene depth readable (the rows that need it turn it on themselves).\n"
                   "Needs the in-game anti-aliasing at 1x. Off (default) changes nothing. Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    readable_depth_enabled = (setting->GetValue() != 0.f);
    settings.push_back(setting);
  }
  settings.push_back(full_download_note(AA_SECTION));
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseAntiAliasing",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Anti-Aliasing (Experimental)",
        .section = AA_SECTION,
        .tooltip = "NVIDIA DLSS, AMD FSR or Intel XeSS instead of the game's anti-aliasing\n"
                   "(it sets the in-game anti-aliasing to 1x). Needs the full download and the in-game HDR setting on.\n"
                   "Restart after changing this setting.",
        .labels = {"Game's", "DLSS", "FSR", "XeSS"},
        .is_global = true,
        .is_visible = [] { return twattila::dlaa_bridge::OnNvidia(); },
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    auto* dlss_preset = new renodx::utils::settings::Setting{
        .key = "RuseDlssPreset",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 2.f,
        .label = "DLSS Preset",
        .section = AA_SECTION,
        .tooltip = "NVIDIA's models: K the first transformer, M the second, L the sharpest (default).\n"
                   "NVIDIA's: its own choice for the mode.",
        .labels = {"K", "M", "L", "NVIDIA's"},
        .is_global = true,
        .is_enabled = [] {
          return ruse::bridge::state.enabled && ruse::bridge::state.upscaler == twattila::dlaa_bridge::UPSCALER_DLSS;
        },
        .is_visible = [] { return twattila::dlaa_bridge::OnNvidia(); },
    };
    const auto take_preset = [](float value) {
      ruse::bridge::state.dlss_preset = std::array<uint32_t, 4>{
          twattila::upscaler_feed::PRESET_K, twattila::upscaler_feed::PRESET_M, twattila::upscaler_feed::PRESET_L,
          twattila::upscaler_feed::PRESET_DEFAULT}[std::clamp(static_cast<int>(value), 0, 3)];
    };
    dlss_preset->on_change_value = [take_preset](float, float value) { take_preset(value); };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, dlss_preset);
    take_preset(dlss_preset->GetValue());
    // Off NVIDIA's GPUs the list without DLSS (Attila's): the slider's places past Game's are one lower than the values.
    settings.push_back(new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
        .label = setting->label,
        .section = AA_SECTION,
        .tooltip = setting->tooltip,
        .on_draw = [setting] {
          constexpr std::array<const char*, 3> LABELS = {"Game's", "FSR", "XeSS"};
          const int value = static_cast<int>(setting->GetValue());
          int place = (value <= 0) ? 0 : std::clamp(value - 1, 1, 2);
          if (!ImGui::SliderInt(setting->label.c_str(), &place, 0, 2, LABELS[place], ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput)) {
            return false;
          }
          renodx::utils::settings::UpdateSetting(setting->key, (place == 0) ? 0.f : static_cast<float>(place + 1));
          ApplyGameOptions();
          return true;
        },
        .is_visible = [] { return !twattila::dlaa_bridge::OnNvidia(); },
    });
    {
      auto* mode = new renodx::utils::settings::Setting{
          .key = "RuseUpscalingMode",
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Upscaling Mode",
          .section = AA_SECTION,
          .tooltip = "The size the game draws at; the upscaler brings it up (faster).\n"
                     "Game's: the in-game Render size reduction.\n"
                     "Restart after changing this setting.",
          // No Ultra Performance: the game's menu ends at half the size.
          .labels = {"Game's", "DLAA (100%%)", "Ultra Quality (77%%)", "Quality (66.7%%)", "Balanced (58%%)", "Performance (50%%)"},
          .is_global = true,
          .is_visible = [setting] { return setting->GetValue() != 0.f; },
      };
      renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, mode);
      const GameOption option = {
          .option_keys = {"MainRTDivider"}, .values = {1.f, 0.77f, 2.f / 3.f, 0.58f, 0.5f}, .scales = true, .needs_helper = true};
      mode->on_change_value = [option](float, float current) { ApplyGameOption(option, static_cast<int>(current)); };
      settings.push_back(mode);
      game_options.emplace_back(mode, option);
      settings.push_back(new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = "The upscaler isn't running: set Upscaling Mode to Game's.",
          .section = AA_SECTION,
          .tint = 0xFF5050,
          .is_visible = [mode] {
            const auto& bridge = ruse::bridge::state;
            return bridge.enabled && bridge.frames_without_camera < 60 && mode->GetValue() != 0.f
                   && bridge.width < bridge.display_width && bridge.frames_without_result >= 60;
          },
      });
    }
    settings.push_back(dlss_preset);
    settings.push_back(new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::CUSTOM,
        .section = AA_SECTION,
        .on_draw = [] {
          ImGui::TextWrapped("%s", twattila::dlaa_bridge::DlssRefusalText().c_str());
          return false;
        },
        .is_visible = [] {
          return ruse::bridge::state.enabled && ruse::bridge::state.upscaler == twattila::dlaa_bridge::UPSCALER_DLSS
                 && !twattila::dlaa_bridge::DlssRefusalText().empty();
        },
    });
    // The game's MSAA off under ours (Option.ini MainRTAA: RUSE.exe's anti-aliasing list at rva 0x1083AFC pairs 1, 2, 4,
    // 8, 8.5, 16, 16.5 with "1x", "2x", "4x", "8x CSAA", "8x MSAA", "16x CSAA", "16x MSAA"), for the game's next start
    // (it reads the file before its device); its value back with Game's.
    setting->on_change_value = [](float, float) { ApplyGameOptions(); };
    game_options.emplace_back(setting, GameOption{.option_keys = {"MainRTAA"}, .values = {1.f, 1.f, 1.f}, .needs_helper = true});
    settings.push_back(new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "No anti-aliasing and no ray tracing now: set the in-game shader quality above its lowest step\n"
                 "and turn on the in-game HDR setting.",
        .section = AA_SECTION,
        .tint = 0xFF5050,
        .is_visible = [] {
          const auto& bridge = ruse::bridge::state;
          return bridge.enabled && bridge.game_samples == 0
                 && (bridge.frames_without_bloom >= 60 || bridge.frames_without_camera >= 60);
        },
    });
    settings.push_back(new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "The in-game anti-aliasing was on at this start (now 1x): restart the game.",
        .section = AA_SECTION,
        .tint = 0xFF5050,
        .is_visible = [] { return ruse::bridge::state.enabled && ruse::bridge::state.game_samples != 0; },
    });
    settings.push_back(new renodx::utils::settings::Setting{
        .value_type = renodx::utils::settings::SettingValueType::TEXT,
        .label = "The in-game anti-aliasing is on: set it to 1x and restart the game for the ambient occlusion.",
        .section = AO_SECTION,
        .tint = 0xFF5050,
        .is_visible = [] {
          return ruse::ray_tracing::state.vbao && !ruse::bridge::state.enabled && ruse::bridge::state.game_samples != 0;
        },
    });
    const int choice = static_cast<int>(setting->GetValue());
    ruse::bridge::state.enabled = choice != 0 && twattila::dlaa_bridge::HelperInstalled();
    ruse::bridge::state.upscaler = (choice == 2) ? twattila::dlaa_bridge::UPSCALER_FSR
                                                 : ((choice == 3) ? twattila::dlaa_bridge::UPSCALER_XESS : twattila::dlaa_bridge::UPSCALER_DLSS);
    readable_depth_enabled = readable_depth_enabled || ruse::bridge::state.enabled;
    if (ruse::bridge::state.enabled) {
      // The bloom's first pass: the upscaler on the scene it reads.
      for (const uint32_t bloom : {0x41B68A24u, 0xF663E47Eu}) {
        custom_shaders[bloom] = {.crc32 = bloom, .on_draw = [](reshade::api::command_list* cmd_list) {
                                   ChooseUpscaler();
                                   ruse::ray_tracing::OnBloomStart(cmd_list);
                                   auto* host = reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native());
                                   ruse::bridge::StampPass(host, ruse::bridge::BLOOM);
                                   {
                                     const twattila::rt_scene::internal::CpuTime timed(
                                         ruse::ray_tracing::Timed(&ruse::ray_tracing::state.steps.evaluate));
                                     ruse::bridge::Evaluate(cmd_list, __bridge_quad, __bridge_prepare, __bridge_writeback, &ruse::replay::DrawObjectMotion);
                                   }
                                   ruse::bridge::StampPass(host, ruse::bridge::ANTI_ALIASED);
                                   ruse::ray_tracing::OnBloom(cmd_list);
                                   return true;
                                 }};
      }
    }
  }
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseAntiAliasingGpuSync",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Anti-Aliasing GPU Sync (Experimental)",
        .section = AA_SECTION,
        .tooltip = "The GPU waits for the anti-aliasing and the ground's passes instead of the CPU (faster when it works).\n"
                   "Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    ruse::bridge::state.gpu_sync = ruse::bridge::state.enabled && setting->GetValue() != 0.f;
  }
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseAntiAliasingObjectMotion",
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 1.f,
        .label = "Object Motion Vectors",
        .section = AA_SECTION,
        .tooltip = "Moving units tell the upscaler how they move, so they stay sharp.\n"
                   "Off: a little faster in big battles, moving units can smear.\n"
                   "Turning it on after a start with it off needs a restart.",
        .labels = {"Off", "On"},
        .is_enabled = [] { return ruse::bridge::state.enabled; },
        .is_global = true,
        // Live only where this start follows the game's buffers and draws (replay_followed).
        .on_change_value = [](float, float current) { ruse::replay::state.motion = replay_followed && ruse::bridge::state.enabled && current != 0.f; },
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    ruse::replay::state.motion = ruse::bridge::state.enabled && setting->GetValue() != 0.f;
    ruse::replay::state.enabled = ruse::replay::state.enabled || ruse::replay::state.motion;
  }
  // Frame generation and Reflex (live): Attila's rows and keys.
  const auto generating = [] { return ruse::bridge::state.enabled && generation_sliders.frame_generation != 0.f; };
  settings.insert(settings.end(), {
      new renodx::utils::settings::Setting{
          .key = "FrameGeneration",
          .binding = &generation_sliders.frame_generation,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Frame Generation (Experimental)",
          .section = AA_SECTION,
          .tooltip = "Frames shown per rendered frame. V-Sync works with it; off: less input lag.\n"
                     "NVIDIA DLSS Frame Generation (2x: RTX 40 or newer; 3x to 6x and Dynamic: RTX 50), else AMD's or Intel's.\n"
                     "Needs Anti-Aliasing at DLSS, FSR or XeSS and a windowed or borderless game.",
          .labels = {"Off", "2x", "3x", "4x", "5x", "6x", "Dynamic"},
          .is_enabled = [] { return ruse::bridge::state.enabled; },
      },
      new renodx::utils::settings::Setting{
          .key = "Reflex",
          .binding = &generation_sliders.reflex,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          // On by default: NVIDIA's QA checklist (Streamline ProgrammingGuideReflex.md:239).
          .default_value = 1.f,
          .label = "NVIDIA Reflex (Experimental)",
          .section = AA_SECTION,
          .tooltip = "Less input lag on NVIDIA GPUs: each frame starts only as the GPU needs it.\n"
                     "Boost also keeps the GPU's clocks up. Always on with frame generation.",
          .labels = {"Off", "On", "On + Boost"},
          .is_visible = [] { return twattila::dlaa_bridge::OnNvidia(); },
      },
      new renodx::utils::settings::Setting{
          .key = "FrameGenerationFrameLimit",
          .binding = &generation_sliders.frame_limit,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Frame Rate Limit",
          .section = AA_SECTION,
          .tooltip = "Caps the rendered frame rate with NVIDIA Reflex or Xe Low Latency (frame generation multiplies it). A\n"
                     "cap the game always reaches keeps the frame rate steady: less VRR flicker on OLED displays.\n"
                     "With XeSS's Frame Generation or DLSS's Dynamic: the frame rate shown, generated frames included.\n"
                     "0: off. The lowest cap is 20.",
          .min = 0.f,
          .max = 240.f,
          .format = "%d fps",
          .is_enabled = [generating] { return twattila::dlaa_bridge::OnNvidia() || generating(); },
          // Attila's: what paces it, Reflex on NVIDIA's GPUs or XeSS frame generation's Xe Low Latency.
          .is_visible = [] {
            return twattila::dlaa_bridge::OnNvidia() || twattila::dlaa_bridge::FrameGenerationBackend() == twattila::dlaa_bridge::FG_BACKEND_XESS;
          },
      },
      new renodx::utils::settings::Setting{
          .key = "FrameGenerationHudRecomposition",
          .binding = &generation_sliders.hud_recomposition,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 1.f,
          .label = "HUD Recomposition",
          .section = AA_SECTION,
          .tooltip = "Lays the HUD over the generated frames instead of warping it with the scene (no HUD smears).",
          .labels = {"Off", "On"},
          .is_enabled = generating,
          .is_visible = [] { return twattila::dlaa_bridge::FrameGenerationBackend() != twattila::dlaa_bridge::FG_BACKEND_XESS; },
      },
      new renodx::utils::settings::Setting{
          .key = "FrameGenerationHudRecompositionXess",
          .binding = &generation_sliders.hud_recomposition_xess,
          .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
          .default_value = 0.f,
          .label = "HUD Recomposition",
          .section = AA_SECTION,
          .tooltip = "Off, as Intel recommends: XeSS moves the HUD with the picture, as smooth as the generated frames.\n"
                     "On: the HUD is laid over them unchanged: no smears, but markers move only with the rendered frames.",
          .labels = {"Off", "On"},
          .is_enabled = generating,
          .is_visible = [] { return twattila::dlaa_bridge::FrameGenerationBackend() == twattila::dlaa_bridge::FG_BACKEND_XESS; },
      },
      new renodx::utils::settings::Setting{
          .key = "FrameGenerationPreset",
          .binding = &generation_sliders.preset,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Frame Generation Preset",
          .section = AA_SECTION,
          .tooltip = "NVIDIA's frame generation presets. Driver's: HUD Recomposition as set above.\n"
                     "A: HUD recomposition off. B: on. C (Lite): lighter, lower quality.\n"
                     "Applies after restarting the game.",
          .labels = {"Driver's", "A", "B", "C"},
          .is_enabled = generating,
      },
      new renodx::utils::settings::Setting{
          .key = "FrameGenerationDebugView",
          .binding = &generation_sliders.debug_view,
          .value_type = renodx::utils::settings::SettingValueType::INTEGER,
          .default_value = 0.f,
          .label = "Frame Generation Debug View",
          .section = AA_SECTION,
          .tooltip = "What frame generation gets, shown while the ReShade menu is closed.\n"
                     "HUD-less Image: the picture without the HUD. UI Layer: the HUD over the generated frames, in magenta.",
          .labels = {"Off", "HUD-less Image", "UI Layer"},
          .is_enabled = generating,
      },
  });
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseSceneReplay",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Scene Replay (Testing)",
        .section = RAYS_SECTION,
        .tooltip = "For testing: draws the scene's geometry a second time, as the ray-traced rows do (costs CPU time).\n"
                   "Needs the in-game anti-aliasing at 1x. Off (default) changes nothing. Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    ruse::replay::state.stream_out = setting->GetValue() != 0.f;
    ruse::replay::state.enabled = ruse::replay::state.enabled || ruse::replay::state.stream_out;
    ruse::replay::state.log_next = ruse::replay::state.stream_out;
    readable_depth_enabled = readable_depth_enabled || ruse::replay::state.stream_out;
  }
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseRayTracedGroundShadows",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Ray-Traced Ground Shadows (Experimental)",
        .section = SHADOWS_SECTION,
        .tooltip = "Ray-traced sun shadows on the ground, with the game's shadow maps (costs CPU and GPU time).\n"
                   "The holes in leaves and fences take about 200 MB of video memory.\n"
                   "Needs Anti-Aliasing at DLSS, FSR or XeSS. Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    // The rays trace the scene the replay captured, in the helper the anti-aliasing starts.
    ruse::ray_tracing::state.ground = ruse::bridge::state.enabled && setting->GetValue() != 0.f;
    ruse::bridge::state.ray_tracing = ruse::ray_tracing::state.ground;
    ruse::replay::state.rays = ruse::ray_tracing::state.ground;
    ruse::replay::state.enabled = ruse::replay::state.enabled || ruse::ray_tracing::state.ground;
    readable_depth_enabled = readable_depth_enabled || ruse::ray_tracing::state.ground;
  }
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseRayTracedObjectShadows",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Ray-Traced Object Shadows (Experimental)",
        .section = SHADOWS_SECTION,
        .tooltip = "Ray-traced sun shadows on buildings, units and trees, with the game's shadow maps (costs GPU time).\n"
                   "Moving units' shadows are a frame late. Needs Ray-Traced Ground Shadows. Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    // The object shaders with the rays' visibility in place of their shadow-map factor (each proved the game's with its
    // alpha at 1, and free of the shadow map at 0).
    ruse::ray_tracing::state.objects = ruse::ray_tracing::state.ground && setting->GetValue() != 0.f;
    if (ruse::ray_tracing::state.objects) {
      for (const auto& [hash, code] : ruse::ray_tracing::OBJECT_SHADOW_SHADERS) {
        custom_shaders[hash] = {.crc32 = hash, .code = code};
      }
    }
  }
  // Off, the rays keep the game's shadow maps (the darker of the two) until a run proves they hold the maps' casters.
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RuseRaysReplaceShadowMaps",
      .binding = &ruse::ray_tracing::state.replace_maps,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Rays Replace Shadow Maps (Experimental)",
      .section = SHADOWS_SECTION,
      .tooltip = "On: the ray-traced shadows in place of the game's shadow maps (less GPU time).\n"
                 "The game's shadow maps still draw the forests' shadows.\n"
                 "Off: both, the darker of the two (no shadow of the game's is lost).\n"
                 "Needs Ray-Traced Object Shadows.",
      .is_enabled = [] { return ruse::ray_tracing::state.objects; },
  });
  // The map table: over this eye height the game's shadows (ATN reads the table's height from ReShade.log).
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RuseRaysOffAbove",
      .binding = &ruse::ray_tracing::state.rays_ceiling,
      .default_value = 0.f,
      .label = "Rays Off Above",
      .section = SHADOWS_SECTION,
      .tooltip = "Camera height over which the rays go off and the game's shadows come back (the map table).\n"
                 "0 m: rays at any height. The camera's height goes to ReShade.log when this changes.",
      .min = 0.f,
      .max = 50000.f,
      .format = "%.0f m",
      .is_enabled = [] { return ruse::ray_tracing::state.ground; },
  });
  // One frame's passes on the game's D3D9 queue, into ReShade.log.
  settings.push_back(new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::BUTTON,
      .label = "Time Each Pass (One Frame)",
      .section = SHADOWS_SECTION,
      .tooltip = "The GPU's time of the next frame's passes (the game's and the add-on's), written to ReShade.log.",
      .on_change = [] { ruse::bridge::state.pass_timing.requested = true; },
  });
  // What the ground's passes made this frame, over the scene (live).
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RuseGroundDebugView",
      .binding = &ruse::ray_tracing::state.debug_view,
      .value_type = renodx::utils::settings::SettingValueType::INTEGER,
      .default_value = 0.f,
      .label = "Ground Debug View",
      .section = SHADOWS_SECTION,
      .tooltip = "Shows what the ground's shadow and ambient occlusion rows made this frame (black: shadowed or occluded;\n"
                 "magenta: nothing made). Ambient Occlusion: all black under the Path-Traced Light Bounce.\n"
                 "Needs Anti-Aliasing at DLSS, FSR or XeSS.",
      .labels = {"Off", "Ground Shadow Mask", "Sun Visibility", "Ambient Occlusion"},
      .is_enabled = [] { return ruse::ray_tracing::Shading() && ruse::bridge::state.enabled; },
  });
  // Attila's row (live): the helper leaves out the moving replayed draws (the replay's compact ones, rt_core's units)
  // past the range (metres: bridge.hpp HELPER_METRES).
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracedUnitsRange",
      .binding = &ruse::ray_tracing::state.units_range,
      .default_value = 0.f,
      .label = "Units Ray Tracing Range (Experimental)",
      .section = RAYS_SECTION,
      .tooltip = "Units farther than this are left out of the ray tracing (their shadows there are a few pixels):\n"
                 "faster in big battles. 0 m: all units.",
      .min = 0.f,
      .max = 5000.f,
      .format = "%.0f m",
      .is_enabled = [] { return ruse::ray_tracing::state.ground; },
  });
  // The other games' row (live). The rays need the helper's anti-aliasing, whose set NRD uses; no Ray Reconstruction here.
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RayTracingDenoiser",
      .binding = &ruse::ray_tracing::state.denoiser,
      .value_type = renodx::utils::settings::SettingValueType::INTEGER,
      .default_value = 1.f,
      .label = "Ray Tracing Denoiser (Experimental)",
      .section = RAYS_SECTION,
      .tooltip = "Cleans the ray-traced shadows, ambient occlusion, light bounce and reflections.\n"
                 "Built-in: the mod's own filters, soft sun shadows by NVIDIA's.\n"
                 "NRD: NVIDIA's denoisers for everything, steadier, uses more memory.",
      .labels = {"Built-in", "NRD"},
      .is_enabled = [] { return ruse::ray_tracing::state.ground; },
  });
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseRayTracedGroundOcclusion",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Ray-Traced Ground Ambient Occlusion (Experimental)",
        .section = AO_SECTION,
        .tooltip = "Ray-traced ambient occlusion on the ground: softly darker under buildings, units and trees (costs GPU time).\n"
                   "Needs Ray-Traced Ground Shadows. Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    settings.push_back(new renodx::utils::settings::Setting{
        .key = "RayTracedAORange",
        .binding = &ruse::ray_tracing::state.ambient_range,
        .default_value = ruse::ray_tracing::AMBIENT_RANGE_DEFAULT,
        .label = "Ray-Traced AO Range (Experimental)",
        .section = AO_SECTION,
        .tooltip = "How far its rays look for something in the way.",
        .min = 0.5f,
        // NVIDIA's slider's top, the helper's clamp [NV: RTXPT 1.9.0 IntroSample/IntroSampleUI.cpp:405].
        .max = 200.f,
        .format = "%.1f m",
        .is_enabled = [] { return ruse::ray_tracing::state.ambient; },
    });
    // The terrain shaders with the rays' occlusion in their ambient (each proved the game's with it at 1).
    ruse::ray_tracing::state.ambient = ruse::ray_tracing::state.ground && setting->GetValue() != 0.f;
    if (ruse::ray_tracing::state.ambient) {
      for (const auto& [hash, code] : ruse::ray_tracing::GROUND_AMBIENT_SHADERS) {
        custom_shaders[hash] = {.crc32 = hash, .code = code};
      }
    }
  }
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseScreenSpaceGroundShadows",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Screen-Space Ground Shadows (Experimental)",
        .section = SHADOWS_SECTION,
        .tooltip = "Bend Studio's screen-space sun shadows on the ground: hills, buildings, units and trees shadow what lies behind\n"
                   "them, with the game's shadow maps (costs GPU time). Off under Ray-Traced Ground Shadows. Needs Anti-Aliasing at\n"
                   "DLSS, FSR or XeSS. Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    // The ground's depth and its mask as the ray-traced ground shadows have them, the march on the bridge's device; off
    // under the rays (they shadow the ground in place of the maps: one method).
    ruse::ray_tracing::state.bend = ruse::bridge::state.enabled && setting->GetValue() != 0.f && !ruse::ray_tracing::state.ground;
    readable_depth_enabled = readable_depth_enabled || ruse::ray_tracing::state.bend;
  }
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseScreenSpaceGroundOcclusion",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Screen-Space Ground Ambient Occlusion (Experimental)",
        .section = AO_SECTION,
        .tooltip = "GT-VBAO ambient occlusion on the ground: softly darker in hollows, at the foot of slopes and around buildings,\n"
                   "units and trees (costs GPU time). Without Anti-Aliasing at DLSS, FSR or XeSS: hollows and slopes alone.\n"
                   "The ray-traced ground ambient occlusion replaces it where it runs.\n"
                   "Needs the in-game anti-aliasing at 1x and shader quality above its lowest step.\n"
                   "Restart after changing this setting.",
        .labels = {"Off", "On"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    // The ground's depth as the ground shadows have it, GT-VBAO on the proxy's device into the terrain shaders' ambient
    // (the ray-traced ambient occlusion's shaders and texture).
    ruse::ray_tracing::state.vbao = setting->GetValue() != 0.f;
    readable_depth_enabled = readable_depth_enabled || ruse::ray_tracing::state.vbao;
    if (ruse::ray_tracing::state.vbao) {
      for (const auto& [hash, code] : ruse::ray_tracing::GROUND_AMBIENT_SHADERS) {
        custom_shaders[hash] = {.crc32 = hash, .code = code};
      }
    }
  }
  settings.push_back(new renodx::utils::settings::Setting{
      .key = "RuseExactDepthSamples",
      .binding = &ruse::ray_tracing::state.vbao_exact,
      .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
      .default_value = 0.f,
      .label = "Exact Depth Samples (Experimental)",
      .section = AO_SECTION,
      .tooltip = "Each ground sample takes the depth at its own spot between pixels:\n"
                 "open ground seen at a low angle no longer shades itself. Off: the nearest pixel's depth.\n"
                 "Always on with the Screen-Space Ground Light Bounce.",
      .is_enabled = [] {
        return ruse::ray_tracing::state.vbao && (!ruse::ray_tracing::state.bounce || ruse::ray_tracing::state.traced_bounce != 0);
      },
  });
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseGroundLightBounce",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Ground Light Bounce (Experimental)",
        .section = GI_SECTION,
        .tooltip = "Bounced light: sunlit slopes, walls and fields light what lies beside them (costs GPU time).\n"
                   "Screen-Space: GT-VBGI on the ground. Ray-Traced: rays on the ground, buildings, units and trees.\n"
                   "Path-Traced: paths bring the sky's light in place of the game's flat ambient light, and its bounces.\n"
                   "Ray-Traced and Path-Traced need Ray-Traced Ground Shadows.\n"
                   "Needs Anti-Aliasing at DLSS, FSR or XeSS. Restart after changing this setting.",
        .labels = {"Off", "Screen-Space", "Ray-Traced", "Path-Traced"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    // GT-VBGI over the ground's depth with last frame's scene (the bridge's colour) as the light; the terrain shaders with
    // the ambient occlusion and the bounced light from one texel (each proved the game's with it at (1, 0, 0, 0)) replace
    // the ambient occlusion's; the occlusion rides in that texel (the rays', else GT-VBAO's, else 1).
    // Ray-Traced / Path-Traced: the helper's Light Bounce over the same texel; those terrain and object shaders also
    // write the guides (oC1 / oC2), the objects' with the shadow patch in them (each proved the game's at (1, 0, 0, 0)
    // and s15's alpha 0): the objects too whatever Ray-Traced Object Shadows says (their shadow maps' factor then), so
    // Path-Traced never leaves them the game's flat ambient beside the ground's paths.
    const int bounce = static_cast<int>(setting->GetValue());
    ruse::ray_tracing::state.bounce = ruse::bridge::state.enabled && bounce != 0;
    ruse::ray_tracing::state.traced_bounce =
        ((ruse::ray_tracing::state.bounce && ruse::ray_tracing::state.ground && bounce >= 2) ? static_cast<uint32_t>(bounce - 1) : 0u);
    readable_depth_enabled = readable_depth_enabled || ruse::ray_tracing::state.bounce;
    if (ruse::ray_tracing::state.traced_bounce != 0) {
      for (const auto& [hash, code] : ruse::ray_tracing::GROUND_LIGHT_GUIDE_SHADERS) {
        custom_shaders[hash] = {.crc32 = hash, .code = code};
      }
      for (const auto& [hash, code] : ruse::ray_tracing::OBJECT_LIGHT_SHADERS) {
        custom_shaders[hash] = {.crc32 = hash, .code = code};
      }
      // The sprites: their atlas's vertex shaders (and two models'), its second layer's pixel shaders and their own.
      for (const std::span<const ruse::ray_tracing::PatchedShader> shaders :
           {std::span<const ruse::ray_tracing::PatchedShader>(ruse::ray_tracing::UNIT_NORMAL_SHADERS),
            std::span<const ruse::ray_tracing::PatchedShader>(ruse::ray_tracing::SPRITE_ATLAS_SHADERS),
            std::span<const ruse::ray_tracing::PatchedShader>(ruse::ray_tracing::SPRITE_LIGHT_SHADERS)}) {
        for (const auto& [hash, code] : shaders) {
          custom_shaders[hash] = {.crc32 = hash, .code = code};
        }
      }
    } else if (ruse::ray_tracing::state.bounce) {
      for (const auto& [hash, code] : ruse::ray_tracing::GROUND_LIGHT_SHADERS) {
        custom_shaders[hash] = {.crc32 = hash, .code = code};
      }
    }
  }
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseKeepFlatLight",
        .binding = &ruse::ray_tracing::state.flat_light,
        .value_type = renodx::utils::settings::SettingValueType::BOOLEAN,
        .default_value = 0.f,
        .label = "Keep the Game's Flat Light (Experimental)",
        .section = GI_SECTION,
        .tooltip = "With the Path-Traced Ground Light Bounce: open ground stays as bright as the game shows it,\n"
                   "shade gets less dark. Off: the paths' light alone, darker, NVIDIA's way.\n"
                   "Ground ambient occlusion gets much weaker with it. Without the Ground Light Bounce: restart after changing it.",
        .is_enabled = [] {
          return ruse::ray_tracing::state.traced_bounce == 2 || ruse::ray_tracing::state.ambient || ruse::ray_tracing::state.vbao;
        },
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    // The occlusion as light needs the light's shaders: over the ambient occlusion's, whose texel has no light.
    ruse::ray_tracing::state.flat_occlusion = setting->GetValue() != 0.f && !ruse::ray_tracing::state.bounce
                                              && (ruse::ray_tracing::state.ambient || ruse::ray_tracing::state.vbao);
    if (ruse::ray_tracing::state.flat_occlusion) {
      for (const auto& [hash, code] : ruse::ray_tracing::GROUND_LIGHT_SHADERS) {
        custom_shaders[hash] = {.crc32 = hash, .code = code};
      }
    }
  }
  {
    auto* setting = new renodx::utils::settings::Setting{
        .key = "RuseWaterReflections",
        .value_type = renodx::utils::settings::SettingValueType::INTEGER,
        .default_value = 0.f,
        .label = "Water Reflections (Experimental)",
        .section = REFLECTIONS_SECTION,
        .tooltip = "Reflections of the banks, buildings and units on rivers, lakes and the sea, over the game's sky reflection\n"
                   "(costs GPU time). Ray-Traced: also what lies off screen; needs Ray-Traced Ground Shadows.\n"
                   "Needs Anti-Aliasing at DLSS, FSR or XeSS. Restart after changing this setting.",
        .labels = {"Off", "Screen-Space", "Ray-Traced"},
        .is_global = true,
    };
    renodx::utils::settings::LoadSetting(renodx::utils::settings::global_name, setting);
    settings.push_back(setting);
    // The march over the ground's depth with last frame's main depth (the water's surface) in it, hits from last frame's
    // scene; the water shaders blend it over their cube map (each proved the game's with its share at 0).
    // Ray-Traced: the helper's reflections in the same texel; those water shaders also write the guides (oC2 / oC3: its
    // normal and its surface, which its draws leave out of the depth).
    ruse::ray_tracing::state.reflections = ruse::bridge::state.enabled && setting->GetValue() != 0.f;
    ruse::ray_tracing::state.traced_reflections = ruse::ray_tracing::state.reflections && ruse::ray_tracing::state.ground && setting->GetValue() == 2.f;
    readable_depth_enabled = readable_depth_enabled || ruse::ray_tracing::state.reflections;
    if (ruse::ray_tracing::state.reflections) {
      const std::span<const ruse::ray_tracing::PatchedShader> shaders =
          (ruse::ray_tracing::state.traced_reflections ? std::span<const ruse::ray_tracing::PatchedShader>(ruse::ray_tracing::WATER_REFLECTION_GUIDE_SHADERS)
                                                       : std::span<const ruse::ray_tracing::PatchedShader>(ruse::ray_tracing::WATER_REFLECTION_SHADERS));
      for (const auto& [hash, code] : shaders) {
        custom_shaders[hash] = {.crc32 = hash, .code = code};
      }
    }
    // The guides with either row's rays: the main pass's targets 1-3 and the helper's guides (and its reflections).
    ruse::ray_tracing::state.guides = ruse::ray_tracing::state.traced_bounce != 0 || ruse::ray_tracing::state.traced_reflections;
    ruse::bridge::state.guides = ruse::ray_tracing::state.guides;
    ruse::bridge::state.reflections = ruse::ray_tracing::state.traced_reflections;
  }
  if (ruse::bridge::state.enabled || ruse::replay::state.enabled || ruse::ray_tracing::state.vbao) {
    // The camera pass, the ground pre-pass's last draw: its viewport is the size the game draws the scene at (its menu's
    // Render size reduction), its matrices (c0-c8) as it drew (the bridge's motion, the replay's placements).
    custom_shaders[0x88292FC6] = {.crc32 = 0x88292FC6, .on_draw = [](reshade::api::command_list* cmd_list) {
                                    auto& bridge = ruse::bridge::state;
                                    auto* host = reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native());
                                    const auto [x, y, width, height] = bridge.viewport;
                                    if (x == 0.f && y == 0.f && width > 512.f && width <= static_cast<float>(bridge.display_width)
                                        && height <= static_cast<float>(bridge.display_height)) {
                                      ChangeRenderSize(host, static_cast<UINT>(width), static_cast<UINT>(height));
                                    }
                                    ruse::bridge::StampPass(host, ruse::bridge::CAMERA_PASS);
                                    ruse::bridge::NoteCameraPass();
                                    ruse::ray_tracing::OnCameraPass();
                                    return true;
                                  }};
  }

  twattila::psycho35::InsertBefore(&settings, "Extra", twattila::psycho35::Rows(&shader_injection, IsPsychoV35Mode, HUE_CLIP_DEFAULT));

  // Graphics 2 of 2: Option.ini values above the game's menu (ApplyGameOption).
  settings.push_back(new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::TEXT,
      .label = "These change the game's own settings file. They apply after a restart.",
      .section = GRAPHICS_2_SECTION,
  });
  for (auto [setting, option] : {
           std::pair{
               new renodx::utils::settings::Setting{
                   .key = "GraphicsShadowMapSize",
                   .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                   .default_value = 0.f,
                   .label = "Shadow Map Size",
                   .section = GRAPHICS_2_SECTION,
                   .tooltip = "Sharper sun shadows. More video memory.",
                   .labels = {"Game's", "4096", "8192"},
                   .is_global = true,
               },
               GameOption{.option_keys = {"ShadowRTSize"}, .values = {4096.f, 8192.f}},
           },
           std::pair{
               new renodx::utils::settings::Setting{
                   .key = "GraphicsSpriteResolution",
                   .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                   .default_value = 0.f,
                   .label = "Sprite Resolution",
                   .section = GRAPHICS_2_SECTION,
                   .tooltip = "Sharper distant objects drawn as sprites. More video memory.",
                   .labels = {"Game's", "4096", "8192"},
                   .is_global = true,
               },
               GameOption{.option_keys = {"ImposteurTextureSize"}, .values = {4096.f, 8192.f}},
           },
           std::pair{
               new renodx::utils::settings::Setting{
                   .key = "GraphicsDetailDistance",
                   .value_type = renodx::utils::settings::SettingValueType::INTEGER,
                   .default_value = 0.f,
                   .label = "Detail Distance",
                   .section = GRAPHICS_2_SECTION,
                   .tooltip = "Buildings and objects keep their detailed versions farther away.\n"
                              "Costs CPU and GPU time.",
                   .labels = {"Game's", "2x", "4x"},
                   .is_global = true,
               },
               GameOption{.option_keys = {"LevelBuild_High", "LevelBuild_Mid", "LevelBuild_Low", "LevelBuild_VeryLow"},
                          .values = {2.f, 4.f},
                          .factors = true},
           },
       }) {
    setting->on_change_value = [option](float, float current) { ApplyGameOption(option, static_cast<int>(current)); };
    settings.push_back(setting);
    game_options.emplace_back(setting, std::move(option));
  }

  // The game's own setting the mod needs, first on General, then the full download's line.
  settings.insert(settings.begin() + 1, {
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = "Turn on the in-game HDR setting.",
          .section = "General",
      },
      full_download_note("General"),
  });

  // Appended Settings (About)
  settings.insert(settings.end(), {
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::Methods({.psycho_v30 = false, .gtvbao = true, .gtvbgi = true, .bend = true}),
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = twattila::credits::HELPER,
          .section = "About",
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::TEXT,
          .label = std::string("Build Date: ") + BUILD_DATE + " - " + BUILD_TIME,
          .section = "About",
          .is_visible = IsAdvancedSettings,
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "ATN's Ko-fi",
          .section = "About",
          .group = "line_1",
          .tint = 0xFF5A16,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://ko-fi.com/atnthegreat"); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "NexusMods",
          .section = "About",
          .group = "line_1",
          .tint = 0x2196F3,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://www.nexusmods.com/ruse/mods/6"); },
      },
      new renodx::utils::settings::Setting{
          .value_type = renodx::utils::settings::SettingValueType::BUTTON,
          .label = "GitHub (Downloads)",
          .section = "About",
          .group = "line_1",
          .tint = 0x6E7681,
          .on_change = []() { renodx::utils::platform::LaunchURL("https://github.com/arshiatn/renodx/releases"); },
      },
  });

  // Settings Mode's pages: Simple and Advanced the HDR rows (and the output's), Graphics 1 of 2 the add-on's graphics in
  // their sections' order (each block above added its rows where its restart logic needed them: a stable sort keeps
  // every other page's order), Graphics 2 of 2 the game's settings; About on every page.
  const auto graphics_1_rank = [](const renodx::utils::settings::Setting* setting) {
    if (setting->key == "SettingsMode") return -1;
    return static_cast<int>(std::ranges::find(GRAPHICS_1_SECTIONS, setting->section) - GRAPHICS_1_SECTIONS.begin());
  };
  std::ranges::stable_sort(settings, std::less{}, graphics_1_rank);
  for (auto* setting : settings) {
    if (setting->key == "SettingsMode" || setting->section == "About") continue;
    float page = -1.f;
    if (setting->section == GRAPHICS_2_SECTION) {
      page = 3.f;
    } else if (graphics_1_rank(setting) < static_cast<int>(GRAPHICS_1_SECTIONS.size())) {
      page = 2.f;
    }
    setting->is_visible = [page, shown = setting->is_visible] {
      const bool on_page = (page < 0.f ? current_settings_mode < 2.f : current_settings_mode == page);
      return on_page && (shown == nullptr || shown());
    };
  }

  // One line: the patched game shaders each set gave the replacements (a later row's set takes a hash two share).
  std::string patched;
  for (const auto& [name, shaders] : std::initializer_list<std::pair<std::string_view, std::span<const ruse::ray_tracing::PatchedShader>>>{
           {"object shadows", ruse::ray_tracing::OBJECT_SHADOW_SHADERS},
           {"ground ambient occlusion", ruse::ray_tracing::GROUND_AMBIENT_SHADERS},
           {"ground light", ruse::ray_tracing::GROUND_LIGHT_SHADERS},
           {"ground light with guides", ruse::ray_tracing::GROUND_LIGHT_GUIDE_SHADERS},
           {"object light with guides", ruse::ray_tracing::OBJECT_LIGHT_SHADERS},
           {"normals for the sprites", ruse::ray_tracing::UNIT_NORMAL_SHADERS},
           {"sprite atlas", ruse::ray_tracing::SPRITE_ATLAS_SHADERS},
           {"sprite light", ruse::ray_tracing::SPRITE_LIGHT_SHADERS},
           {"water reflections", ruse::ray_tracing::WATER_REFLECTION_SHADERS},
           {"water reflections with guides", ruse::ray_tracing::WATER_REFLECTION_GUIDE_SHADERS},
       }) {
    const auto installed = std::ranges::count_if(shaders, [](const ruse::ray_tracing::PatchedShader& shader) {
      const auto found = custom_shaders.find(shader.hash);
      return found != custom_shaders.end() && found->second.code.data() == shader.code.data();
    });
    if (installed != 0) {
      patched += std::format("{}{} {}", (patched.empty() ? "" : ", "), name, installed);
    }
  }
  if (!patched.empty()) {
    reshade::log::message(reshade::log::level::info, std::format("[R.U.S.E.] Patched game shaders installed: {}", patched).c_str());
  }

  configured = true;
}

// The game's DX9 swap chain, before the swapchain mod's create_swapchain (registered after this) and its DX11 proxy.
bool OnCreateSwapchain(reshade::api::device_api api, reshade::api::swapchain_desc& desc, void* hwnd) {
  if (api != reshade::api::device_api::d3d9) return false;
  ruse::bridge::state.display_width = desc.back_buffer.texture.width;
  ruse::bridge::state.display_height = desc.back_buffer.texture.height;
  // The whole back buffer until the camera pass tells the game's own size. No device yet, and none biased: the last swap
  // chain's end put the samplers back (OnDestroyGameSwapchain).
  ChangeRenderSize(nullptr, desc.back_buffer.texture.width, desc.back_buffer.texture.height);
  twattila::output_encoding::Decide(static_cast<HWND>(hwnd));
  // Graphics 2 of 2 and the game's anti-aliasing under ours at each start, for the next one (the game read Option.ini
  // before making its device).
  static bool game_options_written = false;
  if (!game_options_written) {
    game_options_written = true;
    ApplyGameOptions();
  }
  return false;
}

bool AttachAddon() {
  if (attached) return true;

  ConfigureAddon();

  reshade::register_event<reshade::addon_event::create_swapchain>(OnCreateSwapchain);
  reshade::register_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::register_event<reshade::addon_event::destroy_swapchain>(OnDestroyGameSwapchain);
  reshade::register_event<reshade::addon_event::present>(OnPresentFrame);
  reshade::register_event<reshade::addon_event::finish_present>(OnFinishPresent);
  reshade::register_event<reshade::addon_event::reshade_open_overlay>(OnOpenReShadeOverlay);
  reshade::register_event<reshade::addon_event::reshade_overlay>(OnReShadeOverlay);
  reshade::register_event<reshade::addon_event::reshade_present>(OnReShadePresent);

  renodx::utils::settings::Use(DLL_PROCESS_ATTACH, &settings, nullptr);
  // Generic Depth stays on here: on D3D9 it makes the game's depth surfaces readable, as Readable Scene Depth does.
  twattila::reshade_addons::TurnOffOnce({twattila::reshade_addons::EFFECT_RUNTIME_SYNC});
  // Scripted runs (RENODX_TW_SET / SHOT / PROFILE or renodx_test_hooks.txt next to the exe; the proxy's runtime answers):
  // nothing without them. Their "trace" key writes the renodx_trace_now file Frame Trace polls for.
  twattila::test_hooks::Install(&settings, true, "[R.U.S.E.]");
  frame_injection = shader_injection;

  if (frame_trace_enabled) {
    renodx::utils::trace::Use(DLL_PROCESS_ATTACH);
    reshade::register_event<reshade::addon_event::init_resource>(OnLogResource);
  }
  if (readable_depth_enabled) {
    reshade::register_event<reshade::addon_event::create_resource>(OnCreateDepthResource);
    reshade::register_event<reshade::addon_event::init_resource_view>(ruse::bridge::OnInitDepthView);
    reshade::register_event<reshade::addon_event::destroy_resource_view>(ruse::bridge::OnDestroyDepthView);
  }
  if (ruse::bridge::state.enabled || ruse::replay::state.enabled || ruse::ray_tracing::state.vbao) {
    reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBridgeBindTargets);
    reshade::register_event<reshade::addon_event::bind_viewports>(OnBridgeBindViewports);
    reshade::register_event<reshade::addon_event::push_descriptors>(OnBridgePushDescriptors);
    reshade::register_event<reshade::addon_event::push_constants>(OnBridgePushConstants);
    reshade::register_event<reshade::addon_event::draw_indexed>(OnBridgeDrawIndexed);
    reshade::register_event<reshade::addon_event::destroy_device>(ruse::bridge::OnDestroyDevice);
  }
  if (ruse::replay::state.enabled) {
    replay_followed = true;
    // Before the game's device: ReShade hooks the buffers' Lock / Unlock once an add-on asks for map / unmap.
    reshade::register_event<reshade::addon_event::map_buffer_region>(ruse::replay::OnMapBuffer);
    reshade::register_event<reshade::addon_event::unmap_buffer_region>(ruse::replay::OnUnmapBuffer);
    reshade::register_event<reshade::addon_event::destroy_resource>(ruse::replay::OnDestroyResource);
    reshade::register_event<reshade::addon_event::init_pipeline>(ruse::replay::OnInitPipeline);
    reshade::register_event<reshade::addon_event::destroy_pipeline>(ruse::replay::OnDestroyPipeline);
    reshade::register_event<reshade::addon_event::bind_pipeline>(ruse::replay::OnBindPipeline);
    reshade::register_event<reshade::addon_event::bind_vertex_buffers>(ruse::replay::OnBindVertexBuffers);
    reshade::register_event<reshade::addon_event::bind_index_buffer>(ruse::replay::OnBindIndexBuffer);
    reshade::register_event<reshade::addon_event::bind_pipeline_states>(ruse::replay::OnBindPipelineStates);
    reshade::register_event<reshade::addon_event::destroy_device>(ruse::replay::OnDestroyDevice);
  }
  if (ruse::ray_tracing::state.ground) {
    twattila::rt_scene::InstallReplayedScene(ruse::ray_tracing::HOST);
    reshade::register_event<reshade::addon_event::copy_resource>(ruse::replay::OnCopyResource);
    reshade::register_event<reshade::addon_event::copy_texture_region>(ruse::replay::OnCopyTextureRegion);
  }
  if (ruse::ray_tracing::Shading()) {
    reshade::register_event<reshade::addon_event::copy_texture_region>(ruse::ray_tracing::OnCopyTextureRegion);
    reshade::register_event<reshade::addon_event::clear_depth_stencil_view>(ruse::ray_tracing::OnClearDepthStencilView);
    reshade::register_event<reshade::addon_event::destroy_device>(ruse::ray_tracing::OnDestroyDevice);
  }
  if (ruse::bridge::state.gpu_sync) {
    renodx::utils::gpu_fence::Use(DLL_PROCESS_ATTACH);
  }
  // Frame generation (the helper presents; the HUD-less image through the proxy's swap chain shader, the frame's
  // controls at b13) with the bridge; Reflex on the proxy's presents.
  if (ruse::bridge::state.enabled) {
    reshade::register_event<reshade::addon_event::draw>(OnBridgeDraw);
    twattila::frame_generation::Install(__swap_chain_proxy_vertex_shader_dx11, __swap_chain_proxy_pixel_shader_dx11, &frame_injection,
                                        sizeof(frame_injection), __fg_hdr10);
  }
  reshade::register_event<reshade::addon_event::draw>(OnCopyDraw);
  reshade::register_event<reshade::addon_event::draw_indexed>(OnCopyDrawIndexed);
  twattila::reflex::Install();
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyGenerationDevice);

  renodx::mods::swapchain::Use(DLL_PROCESS_ATTACH, &frame_injection);

  renodx::mods::shader::Use(DLL_PROCESS_ATTACH, custom_shaders, &frame_injection);

  reshade::register_event<reshade::addon_event::present>(OnAfterProxyPresent);

  attached = true;
  return true;
}

void DetachAddon() {
  if (!attached) return;

  reshade::unregister_event<reshade::addon_event::create_swapchain>(OnCreateSwapchain);
  reshade::unregister_event<reshade::addon_event::init_swapchain>(OnInitSwapchain);
  reshade::unregister_event<reshade::addon_event::destroy_swapchain>(OnDestroyGameSwapchain);
  reshade::unregister_event<reshade::addon_event::present>(OnPresentFrame);
  reshade::unregister_event<reshade::addon_event::finish_present>(OnFinishPresent);
  reshade::unregister_event<reshade::addon_event::present>(OnAfterProxyPresent);
  reshade::unregister_event<reshade::addon_event::reshade_open_overlay>(OnOpenReShadeOverlay);
  reshade::unregister_event<reshade::addon_event::reshade_overlay>(OnReShadeOverlay);
  reshade::unregister_event<reshade::addon_event::reshade_present>(OnReShadePresent);
  reshade::unregister_event<reshade::addon_event::init_resource>(OnLogResource);
  reshade::unregister_event<reshade::addon_event::create_resource>(OnCreateDepthResource);
  reshade::unregister_event<reshade::addon_event::init_resource_view>(ruse::bridge::OnInitDepthView);
  reshade::unregister_event<reshade::addon_event::destroy_resource_view>(ruse::bridge::OnDestroyDepthView);
  reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBridgeBindTargets);
  reshade::unregister_event<reshade::addon_event::bind_viewports>(OnBridgeBindViewports);
  reshade::unregister_event<reshade::addon_event::push_descriptors>(OnBridgePushDescriptors);
  reshade::unregister_event<reshade::addon_event::push_constants>(OnBridgePushConstants);
  reshade::unregister_event<reshade::addon_event::draw_indexed>(OnBridgeDrawIndexed);
  reshade::unregister_event<reshade::addon_event::destroy_device>(ruse::bridge::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::map_buffer_region>(ruse::replay::OnMapBuffer);
  reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(ruse::replay::OnUnmapBuffer);
  reshade::unregister_event<reshade::addon_event::destroy_resource>(ruse::replay::OnDestroyResource);
  reshade::unregister_event<reshade::addon_event::init_pipeline>(ruse::replay::OnInitPipeline);
  reshade::unregister_event<reshade::addon_event::destroy_pipeline>(ruse::replay::OnDestroyPipeline);
  reshade::unregister_event<reshade::addon_event::bind_pipeline>(ruse::replay::OnBindPipeline);
  reshade::unregister_event<reshade::addon_event::bind_vertex_buffers>(ruse::replay::OnBindVertexBuffers);
  reshade::unregister_event<reshade::addon_event::bind_index_buffer>(ruse::replay::OnBindIndexBuffer);
  reshade::unregister_event<reshade::addon_event::bind_pipeline_states>(ruse::replay::OnBindPipelineStates);
  reshade::unregister_event<reshade::addon_event::destroy_device>(ruse::replay::OnDestroyDevice);
  reshade::unregister_event<reshade::addon_event::copy_resource>(ruse::replay::OnCopyResource);
  reshade::unregister_event<reshade::addon_event::copy_texture_region>(ruse::replay::OnCopyTextureRegion);
  reshade::unregister_event<reshade::addon_event::copy_texture_region>(ruse::ray_tracing::OnCopyTextureRegion);
  reshade::unregister_event<reshade::addon_event::clear_depth_stencil_view>(ruse::ray_tracing::OnClearDepthStencilView);
  reshade::unregister_event<reshade::addon_event::destroy_device>(ruse::ray_tracing::OnDestroyDevice);
  if (ruse::bridge::state.gpu_sync) {
    renodx::utils::gpu_fence::Use(DLL_PROCESS_DETACH);
  }
  reshade::unregister_event<reshade::addon_event::draw>(OnBridgeDraw);
  reshade::unregister_event<reshade::addon_event::draw>(OnCopyDraw);
  reshade::unregister_event<reshade::addon_event::draw_indexed>(OnCopyDrawIndexed);
  reshade::unregister_event<reshade::addon_event::destroy_device>(OnDestroyGenerationDevice);
  twattila::reflex::Uninstall();
  if (ruse::bridge::state.enabled) {
    twattila::frame_generation::Uninstall();
  }
  UninstallPresentHooks();

  renodx::mods::shader::Use(DLL_PROCESS_DETACH, custom_shaders, &frame_injection);

  renodx::mods::swapchain::Use(DLL_PROCESS_DETACH, &frame_injection);

  if (frame_trace_enabled) {
    renodx::utils::trace::Use(DLL_PROCESS_DETACH);
  }

  twattila::test_hooks::Uninstall();
  renodx::utils::settings::Use(DLL_PROCESS_DETACH, &settings, nullptr);

  attached = false;
  frame_latched = false;
}

}  // namespace

extern "C" __declspec(dllexport) bool AddonInit(HMODULE addon_module, HMODULE) {
  if (!addon_registered) {
    if (!twattila::old_addon_files::Register(addon_module, L"renodx-ruse")) return false;
    addon_registered = true;
  }

  if (twattila::old_addon_files::StandAside(addon_module, L"renodx-ruse", &settings)) return true;
  return AttachAddon();
}

extern "C" __declspec(dllexport) void AddonUninit(HMODULE addon_module, HMODULE) {
  DetachAddon();
  renodx::utils::settings::Use(DLL_PROCESS_DETACH, &settings);  // StandAside's page (DetachAddon takes the add-on's own)
  twattila::dlaa_bridge::Shutdown();
  if (addon_registered) {
    reshade::unregister_addon(addon_module);
    addon_registered = false;
  }
}

BOOL APIENTRY DllMain(HMODULE h_module, DWORD fdw_reason, LPVOID lpv_reserved) {
  switch (fdw_reason) {
    case DLL_PROCESS_ATTACH:
      // Not FALSE when ReShade refuses it (an older file of this add-on runs): after a FALSE the CRT's thread_local cleanup faults
      // in the loader (ntdll c0000005). AddonInit fails instead, and its line in the log names the older file.
      addon_registered = reshade::register_addon(h_module);
      break;

    case DLL_PROCESS_DETACH:
      // ReShade calls AddonUninit before an explicit unload. During process
      // termination, avoid calling into ReShade or RenoDX under the loader lock.
      if (lpv_reserved == nullptr && addon_registered) {
        reshade::unregister_addon(h_module);
        addon_registered = false;
      }
      break;
  }

  return TRUE;
}
