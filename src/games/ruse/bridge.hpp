/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <d3d9.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <format>
#include <initializer_list>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>

#include "../../utils/device_proxy.hpp"
#include "../../utils/gpu_fence.hpp"
#include "../twattila/camera_cut.hpp"
#include "../twattila/dlaa_bridge.hpp"
#include "../twattila/frame_generation.hpp"
#include "../twattila/frame_history.hpp"
#include "../twattila/upscaler_feed.hpp"

// R.U.S.E.'s D3D9 bridge (tools/nontw/ruse/plan.md 10b W2, W3, D2-D5): DLSS (DLAA), FSR or XeSS through the TW helper
// on the DX11 proxy's device. The game's D3D9Ex device (the swap chain mod's upgrade) and the proxy share four textures
// (D3D9Ex makes them with a KMT handle, D3D11 opens it). Each frame, before the bloom reads the resolved main target: one
// D3D9 pass writes the scene as light, the INTZ depth and the camera's motion into them; the proxy copies them into the
// helper's textures, the upscaler runs, and a second D3D9 pass writes the result back into the resolved target in the
// game's encoding. Under the game's Render size reduction the upscaler brings the scene to the back buffer's size: the
// result goes into a texture of our own and, scaled down, into the resolved target for the bloom.
// The scene draws (a viewport of the render size, an INTZ depth) get the jitter in their camera registers c0-c3. Each side
// waits for the other's writes on the CPU, or (the GPU Sync row) on the GPU through utils/gpu_fence's shared fences.
// Frame generation (twattila/frame_generation.hpp, the helper presents): the final post's target (the back buffer's FP16
// clone) copied before the first draw after it (the UI's) into a fifth shared texture, the HUD-less image the proxy draws
// through its swap chain shader at its present; the frame's inputs are the upscaler's.
namespace ruse {

// A world unit is a centimetre (the terrain's box 2,621,440 units square and 84,421 high: a 26 km map with 844 m of
// relief; the haze's eye height capped at 750,000); the helper's scene, rays and ranges are in metres (its scene data
// drops a vertex past 200 km as garbage, its ray offsets and reaches are metres). Its camera and ranges take world units
// times this: R.U.S.E.'s centimetres near 2e6 left every captured triangle out (run_rn3_rt_093315: no shadow traced). So do
// the upscalers' and frame generation's cameras: the helper takes one unit for all (dlaa_bridge.h metres_per_unit, left 1).
constexpr double HELPER_METRES = 0.01;

}  // namespace ruse

namespace ruse::bridge {

using Microsoft::WRL::ComPtr;

struct SharedTexture {
  ComPtr<ID3D11Texture2D> proxy;
  ComPtr<IDirect3DTexture9> host;
  ComPtr<IDirect3DSurface9> host_surface;
  // Written by compute on the proxy (MakeShared's unordered_access): there into its own texture, copied into `proxy`
  // before the game's device reads it (the shared texture opens on D3D11 without unordered access).
  ComPtr<ID3D11Texture2D> work;
  ComPtr<ID3D11UnorderedAccessView> work_uav;
};

// Time Each Pass (One Frame) (its button): the D3D9 queue's timestamps at the frame's bounds, in this order, read back
// over the next presents without a wait; one line. The add-on's stalls (the CPU waiting for the D3D11 queue and the
// helper) show as D3D9 time between two bounds: that queue idles meanwhile.
enum PassBound : uint8_t { FRAME_START, CAMERA_PASS, TRACE_START, TRACE_END, BLOOM, ANTI_ALIASED, FINAL_POST, FRAME_END, PASS_BOUNDS };
constexpr std::array<const char*, PASS_BOUNDS> PASS_BOUND_NAMES = {
    "frame start", "camera pass", "trace point", "trace point's end", "bloom", "anti-aliased", "final post", "present"};
constexpr uint32_t PASS_TIMING_PRESENTS = 120;  // presents to wait for the stamps before giving up

struct PassTiming {
  bool requested = false;
  uint32_t frame = UINT32_MAX;  // the stamped frame
  uint32_t presents_waited = 0;
  ComPtr<IDirect3DQuery9> disjoint;
  ComPtr<IDirect3DQuery9> frequency;
  std::array<ComPtr<IDirect3DQuery9>, PASS_BOUNDS> stamps;  // null: the frame didn't reach that bound
  std::array<double, PASS_BOUNDS> ms = {};  // the last answer: ms after the frame's start, -1 not reached
  bool answered = false;
};

// The scene draws' samplers that take the texture bias (OnDraw): all but s13 to s15, the add-on's own texels.
constexpr DWORD BIASED_SAMPLERS = 13;
// A skinned shader's camera rows' first constant (replay_shaders.h: all 48 with bones and a camera), above its bones.
constexpr uint32_t SKINNED_CAMERA = 192;
// What State::sampler_0 holds, in this order.
constexpr std::array<D3DSAMPLERSTATETYPE, 6> SAMPLER_0_STATES = {D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER,
                                                                 D3DSAMP_MAXANISOTROPY, D3DSAMP_MAXMIPLEVEL, D3DSAMP_ADDRESSV};

struct State {
  bool enabled = false;  // the Anti-Aliasing row (restart)
  uint32_t upscaler = twattila::dlaa_bridge::UPSCALER_DLSS;
  uint32_t dlss_preset = twattila::upscaler_feed::PRESET_L;  // the DLSS Preset row (live)
  bool gpu_sync = false;  // the GPU Sync row (restart): gpu_fence's attached before the game's device
  bool ray_tracing = false;  // the helper started with its ray tracing (ray_tracing.hpp's row, restart)
  bool guides = false;  // with the helper's guides (ray_tracing.hpp's traced bounce or reflections, restart)
  bool reflections = false;  // with the helper's reflections (ray_tracing.hpp's traced reflections, restart)
  bool failed = false;   // a step failed for good: no jitter, the game's picture
  // The game's own anti-aliasing (MSAA) at this start: its scene depth's samples (0: single-sample). Its main pass then
  // has no readable depth (only the ground pre-pass's is single-sample): no scene draws, the game's picture.
  uint32_t game_samples = 0;
  bool ready = false;
  bool scene_closed = false;  // from the bloom to the present: no scene draws (the final post's and the UI's)
  // Scene frames in a row that ended without the bloom's first pass, the anti-aliasing's place (the in-game HDR setting
  // off: that pass is its own): the red line in the Anti-Aliasing section.
  uint32_t frames_without_bloom = 0;
  uint32_t frames_without_result = 0;  // the bloom came, the upscaler gave nothing
  // Final posts in a row without the camera pass before them (the game's lowest shader quality draws no ground pre-pass).
  uint32_t frames_without_camera = 0;
  int jittered_group = -1;    // the first of the four vertex constants that hold the jittered camera now (OnDraw; -1: the game's)
  // The game's own bias of each sampler as it last set it (SamplerBias), those it was seen setting (the device is asked for
  // the others; a pure device, D3DCREATE_PUREDEVICE as the game's, needn't answer: 0, D3D9's default), whether they are
  // biased now and by how much. `sampler_hook`: SetSamplerState comes through SamplerBias (addon.cpp); without it no bias.
  std::array<DWORD, BIASED_SAMPLERS> game_sampler_bias = {};
  uint32_t game_samplers_set = 0;  // a bit each
  // Sampler 0's other states as the game last set them (NoteSampler0; its device is a pure one, which answers no question about
  // them), and whether it was seen setting each: the sprites' second texture is read as their first (ray_tracing.hpp).
  std::array<DWORD, SAMPLER_0_STATES.size()> sampler_0 = {D3DTEXF_LINEAR, D3DTEXF_LINEAR, D3DTEXF_LINEAR, 1, 0, D3DTADDRESS_WRAP};
  uint32_t sampler_0_set = 0;  // a bit each
  // Samplers 0 and 1's addressing (U, V) as the game last set it: the rays read a cut-out's mask with it (bridge_replay.hpp).
  std::array<std::array<DWORD, 2>, 2> sampler_address = {{{D3DTADDRESS_WRAP, D3DTADDRESS_WRAP}, {D3DTADDRESS_WRAP, D3DTADDRESS_WRAP}}};
  float texture_bias = 0.f;
  bool texture_bias_logged = false;
  bool samplers_biased = false;
  bool sampler_hook = false;
  bool reset = true;
  // The last evaluated frame's camera, for the cut test (Evaluate).
  twattila::camera_cut::Pose cut_pose;
  twattila::camera_cut::Tracker cut_tracker;
  std::chrono::steady_clock::time_point cut_time;
  uint32_t cut_frame = UINT32_MAX;
  uint32_t changes_logged = 0;  // the result's comings and goings logged this start (a few: never a line a frame)
  uint32_t frame = 0;
  uint32_t depth_frame = UINT32_MAX;  // the frame whose main depth `depth` holds (Evaluate's prepare pass)
  // The render size: the camera pass's viewport (addon.cpp), the back buffer's size over the game's own Render size
  // reduction (Option.ini MainRTDivider); the back buffer's until that pass draws.
  UINT width = 0;
  UINT height = 0;
  UINT display_width = 0;  // the back buffer's
  UINT display_height = 0;
  uint32_t sizes_logged = 0;  // the render size's changes logged this start (a few: never a line a frame)
  std::array<float, 2> jitter = {};  // render pixels, x right, y down
  uint32_t jittered_frame = UINT32_MAX;  // the last frame whose scene draws took `jitter` (OnDraw)
  std::array<float, 1024> vertex_constants = {};  // the game's VS c0-c255 as it set them
  std::array<float, 64> pixel_registers = {};  // the game's PS c0-c15 as last set
  std::array<float, 36> camera = {};  // 0x88292FC6's c0-c8: previous view-projection, inverse view-projection, RenderDt
  bool camera_valid = false;
  // The view-projection rows the scene was drawn with, without the jitter: this frame's first scene draw's (OnDraw) and the
  // frame's before it (UINT32_MAX: none), and the last frame's as the game's camera pass gave it (NoteCameraPass).
  std::array<float, 16> scene_rows = {};
  uint32_t scene_rows_frame = UINT32_MAX;
  std::array<float, 16> last_scene_rows = {};
  uint32_t last_scene_rows_frame = UINT32_MAX;
  std::array<float, 16> game_previous_rows = {};
  uint32_t bone_registers = 0;  // the end of the game's last vertex constant write that starts below c192: a skinned draw's bones
  float hdr_param = 1.f;  // the final post's c11.x (PrincipalMap_HDRParam), last frame's
  uint64_t render_target = 0;
  uint64_t depth_stencil = 0;
  uint64_t scene_depth = 0;  // the INTZ depth the last scene draw used
  // The final post's depth (the back buffer's, INTZ too), never a scene depth: the water simulation draws with it into
  // the frame-sized pre-pass target at the frame's start (B0 trace).
  uint64_t post_depth = 0;
  uint64_t pixel_texture_0 = 0;  // the pixel shader's s0 as last bound
  uint64_t pixel_texture_1 = 0;  // and its s1 (some cut-outs' mask)
  // The game pools its surfaces: one large enough for the sprite atlas (2048 x 2048) and the main pass serves both, the
  // pre-pass and the bloom. The viewport tells the passes apart, not the target's size.
  D3DSURFACE_DESC render_target_desc = {};
  bool render_target_is_frame_sized = false;  // the target is exactly the render size
  std::array<float, 4> viewport = {};         // x, y, width, height
  bool viewport_is_frame_sized = false;       // the viewport is the render size, at the target's top left
  std::unordered_set<uint64_t> intz_depths;
  reshade::api::device* host_device = nullptr;  // the game's D3D9 device (its INTZ depths' maker)
  SharedTexture color;
  SharedTexture depth;
  SharedTexture motion;
  SharedTexture output;  // the display's size (so is `hudless`)
  // Below the display's size: the upscaler's result in the game's encoding and format, the game's texture (the final
  // post's s0) it stands for, and the frame it is of.
  ComPtr<IDirect3DTexture9> display_scene;
  uint64_t upscaled_scene = 0;
  uint32_t upscaled_frame = UINT32_MAX;
  // The final post at the display's size (OnFinalPostDrawn): the back buffer as the device holds it (the swap chain mod's
  // HDR copy; addon.cpp learns it each frame), its quad's layout, the size of the game's own small picture whose copy to
  // the back buffer is not to be drawn this frame (0: none), and whether a frame passed without that copy: off then.
  ComPtr<IDirect3DSurface9> display_target;
  ComPtr<IDirect3DVertexDeclaration9> post_layout;
  std::array<UINT, 2> skip_copy = {};
  bool redirect_failed = false;
  bool redirect_logged = false;
  // Frame generation: the final post's target until its HUD-less image is copied (at the next draw or the present), the
  // copy (made with the first), the frames it and Evaluate's inputs are of, and whether the proxy's present takes them.
  ComPtr<IDirect3DSurface9> post_surface;
  SharedTexture hudless;
  bool hudless_failed = false;
  uint32_t hudless_frame = UINT32_MAX;
  twattila::frame_generation::Inputs generation_inputs;
  uint32_t generation_frame = UINT32_MAX;
  bool generation_ready = false;
  ComPtr<IDirect3DVertexShader9> quad;
  ComPtr<IDirect3DPixelShader9> prepare;
  ComPtr<IDirect3DPixelShader9> writeback;
  ComPtr<IDirect3DVertexDeclaration9> quad_layout;
  // GPU Sync: D3D9 signals, D3D11 waits (`host_fence`, a KMT fence of the game's D3D9Ex device), and back (`proxy_fence`).
  std::unique_ptr<renodx::utils::gpu_fence::Fence> host_fence;
  std::unique_ptr<renodx::utils::gpu_fence::Fence> proxy_fence;
  PassTiming pass_timing;
};
inline State state;

// Time Each Pass: `bound`'s stamp in the stamped frame, once.
inline void StampPass(IDirect3DDevice9* host, PassBound bound) {
  auto& timing = state.pass_timing;
  if (timing.frame != state.frame || timing.stamps[bound] != nullptr) return;
  if (SUCCEEDED(host->CreateQuery(D3DQUERYTYPE_TIMESTAMP, timing.stamps[bound].GetAddressOf()))) {
    timing.stamps[bound]->Issue(D3DISSUE_END);
  }
}

// D3D9Ex makes the shared texture and the proxy opens it (a render target and shader resource there): one the proxy
// makes opens in D3D9Ex only in surface sharing's few formats (RGBA16F, RGB10A2, BGRA8; R32F and RG16F refused,
// E_INVALIDARG: test/tw_ruse_bridge H1, 2026-11-16). `size` {}: the render size.
inline bool MakeShared(ID3D11Device* proxy, IDirect3DDevice9Ex* host, D3DFORMAT host_format, SharedTexture* texture,
                       bool unordered_access = false, std::array<UINT, 2> size = {}) {
  if (size[0] == 0) {
    size = {state.width, state.height};
  }
  HANDLE handle = nullptr;
  if (FAILED(host->CreateTexture(size[0], size[1], 1, D3DUSAGE_RENDERTARGET, host_format, D3DPOOL_DEFAULT,
                                 texture->host.ReleaseAndGetAddressOf(), &handle))
      || FAILED(texture->host->GetSurfaceLevel(0, texture->host_surface.ReleaseAndGetAddressOf()))
      || FAILED(proxy->OpenSharedResource(handle, IID_PPV_ARGS(texture->proxy.ReleaseAndGetAddressOf())))) {
    return false;
  }
  if (!unordered_access) return true;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->proxy->GetDesc(&desc);
  desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
  desc.MiscFlags = 0;
  return SUCCEEDED(proxy->CreateTexture2D(&desc, nullptr, texture->work.ReleaseAndGetAddressOf()))
         && SUCCEEDED(proxy->CreateUnorderedAccessView(texture->work.Get(), nullptr, texture->work_uav.ReleaseAndGetAddressOf()));
}

// W3: the D3D9 queue drained (an event query), before D3D11 reads what it wrote, or the other way round.
inline void WaitHost(IDirect3DDevice9* host) {
  ComPtr<IDirect3DQuery9> query;
  if (FAILED(host->CreateQuery(D3DQUERYTYPE_EVENT, query.GetAddressOf()))) return;
  query->Issue(D3DISSUE_END);
  while (query->GetData(nullptr, 0, D3DGETDATA_FLUSH) == S_FALSE) {
    YieldProcessor();
  }
}

inline void WaitProxy(ID3D11Device* proxy, ID3D11DeviceContext* context) {
  const D3D11_QUERY_DESC desc = {.Query = D3D11_QUERY_EVENT};
  ComPtr<ID3D11Query> query;
  if (FAILED(proxy->CreateQuery(&desc, query.GetAddressOf()))) return;
  context->End(query.Get());
  // S_OK: done; an error (a removed device) never becomes S_OK.
  BOOL done = FALSE;
  while (context->GetData(query.Get(), &done, sizeof(done), 0) == S_FALSE) {
    YieldProcessor();
  }
}

// Both fences gone, their queues empty first: gpu_fence's rule, no fence goes while a queue may still use it. `context`: null once the
// proxy's device has gone.
inline void ReleaseFences(IDirect3DDevice9* host, ID3D11DeviceContext* context) {
  if (context != nullptr) {
    ComPtr<ID3D11Device> proxy;
    context->GetDevice(proxy.GetAddressOf());
    WaitProxy(proxy.Get(), context);
  }
  WaitHost(host);
  state.host_fence.reset();
  state.proxy_fence.reset();
}

// GPU Sync off until the bridge is made again (Ready: after a Reset or another render size): gpu_fence threw, which no caller of a
// hand-over catches, or refused a signal or a wait, which it would log again at every hand-over.
inline void StopGpuSync(IDirect3DDevice9* host, ID3D11DeviceContext* context, const std::string& reason) {
  reshade::log::message(reshade::log::level::warning,
                        ("[R.U.S.E.] Anti-aliasing: GPU sync stopped (" + reason + "): the CPU waits").c_str());
  ReleaseFences(host, context);
}

// W3 with the GPU Sync row: the destination's GPU waits for the source's writes (a KMT fence each way) [NV: KickstartRT
// SDK_Reference.md:390-431: its two devices' queues wait on fences, the CPU never], else (no fences, or a signal or wait refused)
// the CPU drains the source's queue. D3D9 to the proxy's D3D11 (HandToProxy) and back.
inline void HandToProxy(IDirect3DDevice9* host, ID3D11DeviceContext* context) {
  ComPtr<IDirect3DDevice9Ex> host_ex;
  ComPtr<IDirect3DQuery9> query;
  // D3D9's work so far goes to the card first (GetData's flush, no wait): the signal enters the queue at once, past what the
  // runtime still holds back (gpu_fence.hpp QueueSignal), and D3D11 would read an earlier frame's writes.
  if (state.host_fence != nullptr && SUCCEEDED(host->QueryInterface(IID_PPV_ARGS(host_ex.GetAddressOf())))
      && SUCCEEDED(host->CreateQuery(D3DQUERYTYPE_EVENT, query.GetAddressOf())) && SUCCEEDED(query->Issue(D3DISSUE_END))
      && SUCCEEDED(query->GetData(nullptr, 0, D3DGETDATA_FLUSH))) {
    std::string refused = "a signal or a wait refused";
    try {
      const uint64_t value = renodx::utils::gpu_fence::QueueSignal(host_ex.Get(), state.host_fence.get());
      if (value != renodx::utils::gpu_fence::NO_SIGNAL && renodx::utils::gpu_fence::QueueWait(context, state.host_fence.get(), value)) return;
    } catch (const std::exception& error) {
      refused = error.what();
    }
    StopGpuSync(host, context, refused);
  }
  WaitHost(host);
}

inline void HandToHost(ID3D11Device* proxy, ID3D11DeviceContext* context, IDirect3DDevice9* host) {
  ComPtr<IDirect3DDevice9Ex> host_ex;
  if (state.proxy_fence != nullptr && SUCCEEDED(host->QueryInterface(IID_PPV_ARGS(host_ex.GetAddressOf())))) {
    std::string refused = "a signal or a wait refused";
    try {
      const uint64_t value = renodx::utils::gpu_fence::QueueSignal(context, state.proxy_fence.get());
      // As the helper's requests (dlaa_bridge.hpp): the D3D9 queue waits for this signal, and the present waits for that queue on
      // the CPU (Wait for Each Frame Copy). One D3D11 still held back would never come.
      context->Flush();
      if (value != renodx::utils::gpu_fence::NO_SIGNAL && renodx::utils::gpu_fence::QueueWait(host_ex.Get(), state.proxy_fence.get(), value)) return;
    } catch (const std::exception& error) {
      refused = error.what();
    }
    StopGpuSync(host, context, refused);
  }
  WaitProxy(proxy, context);
}

// The game's state while a full-screen pass of ours draws, kept as ReShade's own D3D9 passes keep it: a state block plus
// the targets, depth and viewport, which it doesn't hold.
struct KeptState {
  ComPtr<IDirect3DStateBlock9> block;
  std::array<ComPtr<IDirect3DSurface9>, 4> targets;
  ComPtr<IDirect3DSurface9> depth;
  D3DVIEWPORT9 viewport = {};
  // The game's record of samplers 0 and 1: the pass's own SetSamplerState comes through the same hook, the state block's doesn't.
  decltype(State::sampler_0) sampler_0 = {};
  uint32_t sampler_0_set = 0;
  decltype(State::sampler_address) sampler_address = {};
};

// A full-screen pass (W2) over all of `targets`, the first's size (`target_desc`): no depth, no blend. False: nothing changed.
inline bool BeginPass(IDirect3DDevice9* host, std::span<IDirect3DSurface9* const> targets, D3DSURFACE_DESC* target_desc, KeptState* kept) {
  if (targets.empty() || FAILED(targets[0]->GetDesc(target_desc))
      || FAILED(host->CreateStateBlock(D3DSBT_ALL, kept->block.GetAddressOf()))) {
    return false;
  }
  kept->block->Capture();
  for (DWORD i = 0; i < kept->targets.size(); ++i) {
    host->GetRenderTarget(i, kept->targets[i].GetAddressOf());
  }
  host->GetDepthStencilSurface(kept->depth.GetAddressOf());
  host->GetViewport(&kept->viewport);
  kept->sampler_0 = state.sampler_0;
  kept->sampler_0_set = state.sampler_0_set;
  kept->sampler_address = state.sampler_address;

  for (DWORD i = 0; i < kept->targets.size(); ++i) {
    host->SetRenderTarget(i, (i < targets.size()) ? targets[i] : nullptr);
  }
  host->SetDepthStencilSurface(nullptr);
  const D3DVIEWPORT9 viewport = {.X = 0, .Y = 0, .Width = target_desc->Width, .Height = target_desc->Height, .MinZ = 0.f, .MaxZ = 1.f};
  host->SetViewport(&viewport);
  for (const auto [render_state, value] : std::initializer_list<std::pair<D3DRENDERSTATETYPE, DWORD>>{
           {D3DRS_ZENABLE, FALSE}, {D3DRS_ZWRITEENABLE, FALSE}, {D3DRS_ALPHABLENDENABLE, FALSE}, {D3DRS_ALPHATESTENABLE, FALSE},
           {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_STENCILENABLE, FALSE}, {D3DRS_SCISSORTESTENABLE, FALSE},
           {D3DRS_SRGBWRITEENABLE, FALSE}, {D3DRS_COLORWRITEENABLE, 0xF}, {D3DRS_COLORWRITEENABLE1, 0xF},
           {D3DRS_COLORWRITEENABLE2, 0xF}}) {
    host->SetRenderState(render_state, value);
  }
  return true;
}

inline void EndPass(IDirect3DDevice9* host, const KeptState& kept) {
  kept.block->Apply();
  state.sampler_0 = kept.sampler_0;
  state.sampler_0_set = kept.sampler_0_set;
  state.sampler_address = kept.sampler_address;
  for (DWORD i = 0; i < kept.targets.size(); ++i) {
    host->SetRenderTarget(i, kept.targets[i].Get());
  }
  host->SetDepthStencilSurface(kept.depth.Get());
  host->SetViewport(&kept.viewport);
}

// One full-screen D3D9 pass of ours; `states` after the pass's own (a blend).
inline void DrawQuad(IDirect3DDevice9* host, std::span<IDirect3DSurface9* const> targets, IDirect3DPixelShader9* shader,
                     std::span<IDirect3DBaseTexture9* const> textures, std::span<const float> pixel_constants,
                     std::initializer_list<std::pair<D3DRENDERSTATETYPE, DWORD>> states = {}) {
  D3DSURFACE_DESC target_desc = {};
  KeptState kept;
  if (!BeginPass(host, targets, &target_desc, &kept)) return;
  for (const auto [render_state, value] : states) {
    host->SetRenderState(render_state, value);
  }
  for (DWORD i = 0; i < textures.size(); ++i) {
    host->SetTexture(i, textures[i]);
    host->SetSamplerState(i, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    host->SetSamplerState(i, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    host->SetSamplerState(i, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    host->SetSamplerState(i, D3DSAMP_MAXMIPLEVEL, 0);  // without a mip filter the level read
    host->SetSamplerState(i, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    host->SetSamplerState(i, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    host->SetSamplerState(i, D3DSAMP_SRGBTEXTURE, FALSE);
  }
  const std::array<float, 4> half_pixel = {-1.f / static_cast<float>(target_desc.Width), 1.f / static_cast<float>(target_desc.Height), 0.f, 0.f};
  host->SetVertexShader(state.quad.Get());
  host->SetVertexShaderConstantF(0, half_pixel.data(), 1);
  host->SetPixelShader(shader);
  host->SetPixelShaderConstantF(0, pixel_constants.data(), static_cast<UINT>(pixel_constants.size() / 4));
  host->SetVertexDeclaration(state.quad_layout.Get());
  constexpr std::array<float, 8> STRIP = {-1.f, 1.f, 1.f, 1.f, -1.f, -1.f, 1.f, -1.f};
  host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, STRIP.data(), 2 * sizeof(float));
  EndPass(host, kept);
}

// Whether the game draws the scene below the back buffer's size (its Render size reduction): the upscaler scales.
inline bool Upscales() {
  return state.width < state.display_width || state.height < state.display_height;
}

// The Anti-Aliasing row's upscaler, as the log names it.
inline const char* UpscalerName() {
  const bool upscales = Upscales();
  switch (state.upscaler) {
    case twattila::dlaa_bridge::UPSCALER_FSR:  return upscales ? "FSR" : "FSR Native AA";
    case twattila::dlaa_bridge::UPSCALER_XESS: return upscales ? "XeSS" : "XeSS Native AA";
    default:                                   return upscales ? "DLSS" : "DLAA";
  }
}

// The helper's set on the proxy's device (the first starts the helper), frame generation's frames in the format its
// present saw (none while it is off) and its backend the helper's choice; again each evaluation (made again when the
// format changes). FSR in DLSS's place while the helper refuses DLSS (not saved, so DLSS comes back once it can: Attila's
// AaSettings).
inline bool PrepareHelper(ID3D11Device* proxy) {
  // The game owns its scale (its Render size reduction): refused at one, asked for again at another.
  const bool dlss_refused = twattila::dlaa_bridge::DlssRefused({.upscaler = state.upscaler,
                                                                .preset = state.dlss_preset,
                                                                .quality = static_cast<float>(state.width) / static_cast<float>(state.display_width)});
  return twattila::dlaa_bridge::Prepare(
      proxy, state.display_width, state.display_height, state.guides && !twattila::dlaa_bridge::RaysRefused(), state.ray_tracing,
      twattila::frame_generation::Format(), state.reflections,
      ((state.upscaler == twattila::dlaa_bridge::UPSCALER_DLSS && dlss_refused) ? twattila::dlaa_bridge::UPSCALER_FSR
                                                                                        : state.upscaler),
      twattila::dlaa_bridge::FG_BACKEND_AUTO);
}

// A perspective view-projection's projection from its rows (acting on column vectors, a unit view: P00 x right, P11 x up,
// A x forward + B, forward): P00, P11, A and B (depth = A + B / view z), the rows' lengths.
inline std::array<float, 4> ProjectionTerms(std::span<const double, 16> view_projection) {
  const auto length = [&](size_t row) {
    const double* values = view_projection.data() + (row * 4);
    return std::sqrt((values[0] * values[0]) + (values[1] * values[1]) + (values[2] * values[2]));
  };
  const double depth_scale = length(2) / std::max(length(3), 1e-30);
  return {static_cast<float>(length(0)), static_cast<float>(length(1)), static_cast<float>(depth_scale),
          static_cast<float>(view_projection[11] - (depth_scale * view_projection[15]))};
}

// A matrix's inverse in doubles (rows, Gauss-Jordan). False: singular.
template <std::ranges::random_access_range Matrix>
inline bool Invert(const Matrix& matrix, std::array<double, 16>* inverse) {
  std::array<std::array<double, 8>, 4> rows = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) rows[row][column] = matrix[(row * 4) + column];
    rows[row][4 + row] = 1.0;
  }
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) pivot = row;
    }
    if (std::abs(rows[pivot][column]) < 1e-300) return false;
    std::swap(rows[column], rows[pivot]);
    const double scale = rows[column][column];
    for (double& value : rows[column]) value /= scale;
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = rows[row][column];
      for (int other = 0; other < 8; ++other) rows[row][other] -= factor * rows[column][other];
    }
  }
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) (*inverse)[(row * 4) + column] = rows[row][4 + column];
  }
  return true;
}

// Whether two cameras are one: the near and the far plane's corners through the inverse of one and the rows of the other come
// back within 0.01 in NDC, about 100 times what the game's float inverse is off in the recorded frames (0.00011). Half the near
// plane is 0.5.
inline bool SameCamera(std::span<const float, 16> rows, const std::array<double, 16>& inverse) {
  std::array<double, 16> product = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t k = 0; k < 4; ++k) product[(row * 4) + column] += static_cast<double>(rows[(row * 4) + k]) * inverse[(k * 4) + column];
    }
  }
  for (uint32_t corner = 0; corner < 8; ++corner) {
    const std::array<double, 4> point = {((corner & 1) != 0 ? 1.0 : -1.0), ((corner & 2) != 0 ? 1.0 : -1.0), ((corner & 4) != 0 ? 1.0 : 0.0), 1.0};
    std::array<double, 4> back = {};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t k = 0; k < 4; ++k) back[row] += product[(row * 4) + k] * point[k];
    }
    for (size_t axis = 0; axis < 3; ++axis) {
      if (!(std::abs((back[axis] / back[3]) - point[axis]) <= 0.01)) return false;  // not a number: false too
    }
  }
  return true;
}

// This frame's camera (rows acting on column vectors): the rows its scene was drawn with and their inverse, in doubles [NV: Donut
// TemporalAntiAliasingPass.cpp:224-225 inverts the view that drew]. The camera pass's c4-c7 (`camera`) are the game's own float
// inverse: near 2e6 units it puts a place 10 to 53 units off, another way in each frame (the two recorded ones), and a pixel 0.03
// to 0.155 px: only where nothing with a camera was drawn this frame, or its first draw had another one. Never through floats
// again: rounded, the exact inverse is as far off as the game's. False: singular (`inverse` is there all the same).
inline bool FindCamera(const std::array<float, 36>& camera, std::array<double, 16>* view_projection, std::array<double, 16>* inverse) {
  std::copy_n(camera.begin() + 16, 16, inverse->begin());
  if (std::array<double, 16> drawn = {};
      state.scene_rows_frame == state.frame && SameCamera(state.scene_rows, *inverse) && Invert(state.scene_rows, &drawn)) {
    *inverse = drawn;
    std::ranges::copy(state.scene_rows, view_projection->begin());
    return true;
  }
  return Invert(*inverse, view_projection);
}

// FindCamera's of this frame, and the eye, where the view-projection sends w to 0 (the inverse's third column). `inverse`: null
// for a caller that doesn't need it. False: singular.
inline bool CurrentCamera(std::array<double, 16>* view_projection, std::array<double, 3>* eye, std::array<double, 16>* inverse = nullptr) {
  std::array<double, 16> found = {};
  if (!FindCamera(state.camera, view_projection, &found)) return false;
  const double eye_w = found[14];
  if (std::abs(eye_w) < 1e-30) return false;
  *eye = {found[2] / eye_w, found[6] / eye_w, found[10] / eye_w};
  if (inverse != nullptr) {
    *inverse = found;
  }
  return true;
}

// Where each pixel of a depth lies, as an offset from the eye in metres (rt_core.hpp Camera::pixel_offsets): the inverse's rows less
// the eye times its w row, clip x and y moved back by `shift` (the draws' jitter and D3D9's half pixel, a w), for 1 - depth: near 1
// the w row cancels, and 1 - depth is exact in float32. In doubles; the world's own numbers (near 2e6) never meet a float.
inline std::array<float, 16> PixelOffsets(const std::array<double, 16>& inverse, const std::array<double, 3>& eye, const std::array<double, 2>& shift) {
  std::array<float, 16> offsets = {};
  for (size_t row = 0; row < 4; ++row) {
    std::array<double, 4> values = {};
    for (size_t k = 0; k < 4; ++k) {
      values[k] = (row < 3 ? (inverse[(row * 4) + k] - (inverse[12 + k] * eye[row])) * HELPER_METRES : inverse[12 + k]);
    }
    values[3] += values[2] - (shift[0] * values[0]) - (shift[1] * values[1]);
    values[2] = -values[2];
    std::ranges::transform(values, offsets.begin() + (row * 4), [](double value) { return static_cast<float>(value); });
  }
  return offsets;
}

// The camera pass's constants (0x88292FC6's c0-c8) as it draws, last frame's view-projection (c0-c3) replaced by the rows
// last frame was drawn with: with a camera that stands the game's own is 10 float steps off them (0.005 pixel at 80 m), and
// the motion is to where the last picture has each pixel [NV: Donut TemporalAntiAliasingPass.cpp:214, :224-225 viewPrevious,
// the view that drew]. The game's c0-c3 where no rows of the last frame are known, or its first draw had another camera.
inline void NoteCameraPass() {
  std::copy_n(state.pixel_registers.begin(), state.camera.size(), state.camera.begin());
  std::copy_n(state.camera.begin(), 16, state.game_previous_rows.begin());
  // Nothing drawn yet this frame: the kept ones are still the last frame's.
  const bool drawn = state.scene_rows_frame == state.frame;
  const uint32_t rows_frame = (drawn ? state.last_scene_rows_frame : state.scene_rows_frame);
  const std::array<float, 16>& rows = (drawn ? state.last_scene_rows : state.scene_rows);
  if (std::array<double, 16> inverse = {};
      rows_frame != UINT32_MAX && rows_frame + 1 == state.frame && Invert(rows, &inverse) && SameCamera(state.game_previous_rows, inverse)) {
    std::ranges::copy(rows, state.camera.begin());
  }
  state.camera_valid = true;
}

// This frame's clip to last frame's (rows acting on column vectors): last frame's view-projection (`camera` c0-c3) x this
// frame's inverse (FindCamera), composed in doubles, so no float position passes through the world (near 2e6 units: a float round
// trip there moved the prepare pass's motion up to 0.16 px at 3840 wide, tw_ruse_bridge 4).
inline std::array<float, 16> ClipToPreviousClip(const std::array<float, 36>& camera) {
  std::array<double, 16> view_projection = {};
  std::array<double, 16> inverse = {};
  FindCamera(camera, &view_projection, &inverse);
  std::array<float, 16> clip_to_previous_clip = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      double value = 0.0;
      for (size_t k = 0; k < 4; ++k) {
        value += static_cast<double>(camera[(row * 4) + k]) * inverse[(k * 4) + column];
      }
      clip_to_previous_clip[(row * 4) + column] = static_cast<float>(value);
    }
  }
  return clip_to_previous_clip;
}

// The prepare pass's constants: c0-c3 this frame's clip to last frame's; c9 (prepare's and writeback's) the size and HDRParam;
// c10 the part of the depth texture (`depth_size`: the game's pooled surface) the scene covers, from its top left.
inline std::array<float, 44> PrepareConstants(const std::array<float, 36>& camera, uint32_t width, uint32_t height,
                                              float hdr_param, const D3DSURFACE_DESC& depth_size) {
  std::array<float, 44> constants = {};
  std::ranges::copy(ClipToPreviousClip(camera), constants.begin());
  constants[36] = static_cast<float>(width);
  constants[37] = static_cast<float>(height);
  constants[38] = hdr_param;
  constants[40] = static_cast<float>(width) / static_cast<float>(depth_size.Width);
  constants[41] = static_cast<float>(height) / static_cast<float>(depth_size.Height);
  return constants;
}

// The D3D9 passes' shaders and the shared textures, once (the ground's ambient occlusion without rays uses them without the
// helper: ray_tracing.hpp).
inline bool MakeObjects(IDirect3DDevice9* host, std::span<const uint8_t> quad, std::span<const uint8_t> prepare,
                        std::span<const uint8_t> writeback) {
  if (state.output.host) return true;
  auto* proxy_reshade = renodx::utils::device_proxy::proxy_device_reshade;
  ComPtr<IDirect3DDevice9Ex> host_ex;
  if (proxy_reshade == nullptr || FAILED(host->QueryInterface(IID_PPV_ARGS(host_ex.GetAddressOf())))) return false;
  auto* proxy = reinterpret_cast<ID3D11Device*>(proxy_reshade->get_native());
  constexpr std::array<D3DVERTEXELEMENT9, 2> LAYOUT = {
      {{0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()}};
  const bool made = SUCCEEDED(host->CreateVertexShader(reinterpret_cast<const DWORD*>(quad.data()), state.quad.ReleaseAndGetAddressOf()))
                    && SUCCEEDED(host->CreatePixelShader(reinterpret_cast<const DWORD*>(prepare.data()), state.prepare.ReleaseAndGetAddressOf()))
                    && SUCCEEDED(host->CreatePixelShader(reinterpret_cast<const DWORD*>(writeback.data()), state.writeback.ReleaseAndGetAddressOf()))
                    && SUCCEEDED(host->CreateVertexDeclaration(LAYOUT.data(), state.quad_layout.ReleaseAndGetAddressOf()))
                    && MakeShared(proxy, host_ex.Get(), D3DFMT_A16B16G16R16F, &state.color)
                    && MakeShared(proxy, host_ex.Get(), D3DFMT_R32F, &state.depth)
                    && MakeShared(proxy, host_ex.Get(), D3DFMT_G16R16F, &state.motion)
                    && MakeShared(proxy, host_ex.Get(), D3DFMT_A16B16G16R16F, &state.output, false, {state.display_width, state.display_height});
  if (!made) state.output = {};
  return made;
}

// Lazily, on the first evaluation: the shaders, the shared textures and the helper's (Prepare starts the helper).
inline bool Ready(IDirect3DDevice9* host, std::span<const uint8_t> quad, std::span<const uint8_t> prepare,
                  std::span<const uint8_t> writeback) {
  if (state.ready || state.failed) return state.ready;
  state.failed = true;
  if (!MakeObjects(host, quad, prepare, writeback)
      || !PrepareHelper(reinterpret_cast<ID3D11Device*>(renodx::utils::device_proxy::proxy_device_reshade->get_native()))) {
    reshade::log::message(reshade::log::level::warning, "[R.U.S.E.] Anti-aliasing: the bridge didn't start (helper missing?): off");
    return false;
  }
  ComPtr<IDirect3DDevice9Ex> host_ex;
  host->QueryInterface(IID_PPV_ARGS(host_ex.GetAddressOf()));
  auto* proxy = reinterpret_cast<ID3D11Device*>(renodx::utils::device_proxy::proxy_device_reshade->get_native());
  if (state.gpu_sync) {
    try {
      state.host_fence = std::make_unique<renodx::utils::gpu_fence::Fence>(host_ex.Get());
      state.proxy_fence = std::make_unique<renodx::utils::gpu_fence::Fence>(proxy);
    } catch (const std::exception& error) {
      reshade::log::message(reshade::log::level::warning,
                            (std::string("[R.U.S.E.] Anti-aliasing: no GPU sync (") + error.what() + "): the CPU waits").c_str());
      state.host_fence.reset();
      state.proxy_fence.reset();
    }
  }
  state.failed = false;
  state.ready = true;
  reshade::log::message(reshade::log::level::info,
                        std::format("[R.U.S.E.] Anti-aliasing: {} ready at {}x{} ({})", UpscalerName(), state.width, state.height,
                                    (state.host_fence != nullptr ? "GPU sync" : "CPU waits"))
                            .c_str());
  return true;
}

// D4, before the bloom draw: the resolved main target (the bloom's s0) through the upscaler and back; any failure leaves
// the game's picture. `draw_object_motion`: the moving units' own motion over the camera's, on the proxy (bridge_replay.hpp
// DrawObjectMotion, which includes this file; null: the camera's alone).
inline void Evaluate(reshade::api::command_list* cmd_list, std::span<const uint8_t> quad, std::span<const uint8_t> prepare,
                     std::span<const uint8_t> writeback, void (*draw_object_motion)(ID3D11DeviceContext*) = nullptr) {
  state.scene_closed = true;
  if (!state.enabled || state.failed || !state.camera_valid || state.pixel_texture_0 == 0 || state.scene_depth == 0) return;
  auto* host = reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native());
  if (!Ready(host, quad, prepare, writeback)) return;
  auto* scene = reinterpret_cast<IDirect3DTexture9*>(state.pixel_texture_0);
  ComPtr<IDirect3DTexture9> depth;
  ComPtr<IDirect3DSurface9> scene_surface;
  ComPtr<IDirect3DDevice9Ex> host_ex;
  D3DSURFACE_DESC depth_size = {};
  if (FAILED(reinterpret_cast<IDirect3DSurface9*>(state.scene_depth)->GetContainer(IID_PPV_ARGS(depth.GetAddressOf())))
      || FAILED(depth->GetLevelDesc(0, &depth_size))
      || FAILED(scene->GetSurfaceLevel(0, scene_surface.GetAddressOf()))
      || FAILED(host->QueryInterface(IID_PPV_ARGS(host_ex.GetAddressOf())))) {
    return;
  }
  auto* proxy = reinterpret_cast<ID3D11Device*>(renodx::utils::device_proxy::proxy_device_reshade->get_native());
  ComPtr<ID3D11DeviceContext> context;
  proxy->GetImmediateContext(context.GetAddressOf());
  // The result coming or going (at most a few lines a start).
  const auto log_change = [](const char* change) {
    if (state.changes_logged > 8) return;
    ++state.changes_logged;
    reshade::log::message(reshade::log::level::info,
                          std::format("[R.U.S.E.] Anti-aliasing: {} {}{}", UpscalerName(), change,
                                      (state.changes_logged > 8 ? " (no more of these lines this start)" : ""))
                              .c_str());
  };
  // The helper gone: no result, so no jitter from the next frame (OnPresent) until one comes again.
  if (!PrepareHelper(proxy)) {
    if (!state.reset) {
      log_change("stopped (the helper is gone): the game's picture until it is back");
    }
    state.reset = true;
    return;
  }
  const std::array<float, 44> constants = PrepareConstants(state.camera, state.width, state.height, state.hdr_param, depth_size);
  const std::array<IDirect3DSurface9*, 3> inputs = {state.color.host_surface.Get(), state.depth.host_surface.Get(),
                                                    state.motion.host_surface.Get()};
  const std::array<IDirect3DBaseTexture9*, 2> sources = {scene, depth.Get()};
  DrawQuad(host, inputs, state.prepare.Get(), sources, constants);
  HandToProxy(host, context.Get());
  state.depth_frame = state.frame;
  if (draw_object_motion != nullptr) {
    draw_object_motion(context.Get());
  }

  auto& helper = twattila::dlaa_bridge::bridge;
  twattila::dlaa_bridge::BeforeSharedWrites(context.Get());
  // The helper's textures have the display's size: the inputs at their top left [NV: DLSS Programming Guide 310.9.16 3.2.2,
  // 5.4], their size told with the request.
  context->CopySubresourceRegion(helper.color.texture.Get(), 0, 0, 0, 0, state.color.proxy.Get(), 0, nullptr);
  context->CopySubresourceRegion(helper.depth.texture.Get(), 0, 0, 0, 0, state.depth.proxy.Get(), 0, nullptr);
  context->CopySubresourceRegion(helper.motion.texture.Get(), 0, 0, 0, 0, state.motion.proxy.Get(), 0, nullptr);
  // FSR and XeSS take near, far and the field of view from a row-vector projection: this frame's view-projection (rows
  // P00 x view.x, P11 x view.y, P22 x view.z + P23, view.z: a unit view) holds them as its rows' lengths. In metres: P23 is
  // its one length.
  std::array<double, 16> view_projection = {};
  std::array<double, 3> eye = {};
  const bool camera_known = CurrentCamera(&view_projection, &eye);
  if (!camera_known) {
    std::ranges::copy(std::span(state.camera).first<16>(), view_projection.begin());  // last frame's
  }
  const auto [p00, p11, z_scale, z_offset] = ProjectionTerms(view_projection);
  std::array<float, 16> view_to_clip = {};
  view_to_clip[0] = p00;
  view_to_clip[5] = p11;
  view_to_clip[10] = z_scale;
  view_to_clip[11] = 1.f;
  view_to_clip[14] = static_cast<float>(z_offset * HELPER_METRES);
  // The history starts again on a camera cut's first frame and after frames without an evaluation (menus, loading)
  // [NV: DLSS Programming Guide 310.9.16 3.13], told as Attila's NoteCamera tells it (camera_cut.hpp Test).
  bool cut = false;
  if (camera_known) {
    twattila::camera_cut::Pose pose;
    for (size_t axis = 0; axis < 3; ++axis) {
      pose.position[axis] = static_cast<float>(eye[axis]);
      // The view-projection's rows: P00 x right, P11 x up, the w row forward.
      pose.axes[0][axis] = static_cast<float>(view_projection[axis]);
      pose.axes[1][axis] = static_cast<float>(view_projection[4 + axis]);
      pose.axes[2][axis] = static_cast<float>(view_projection[12 + axis]);
    }
    const auto now = std::chrono::steady_clock::now();
    const float seconds = std::chrono::duration<float>(now - state.cut_time).count();
    if (state.cut_frame + 1 == state.frame && seconds > 0.f) {
      cut = twattila::camera_cut::Test(state.cut_pose, pose, seconds,
                                       twattila::camera_cut::MOVE_LIMIT / static_cast<float>(HELPER_METRES), &state.cut_tracker)
                .cut;
    } else {
      cut = true;
      state.cut_tracker = {};
    }
    state.cut_pose = pose;
    state.cut_time = now;
    state.cut_frame = state.frame;
  }
  const bool reset = state.reset;
  // The colour is linear light for every preset (bridge_prepare), as NVIDIA asks before the tone mapper: upscaler_feed.hpp's
  // SCENE_LINEAR rule.
  const bool evaluated = twattila::dlaa_bridge::Evaluate(context.Get(), state.width, state.height, state.jitter[0], state.jitter[1],
                                                         reset || cut, state.dlss_preset, nullptr, &view_to_clip);
  if (evaluated == reset) {
    log_change(evaluated ? "applied (its result written back into the scene)" : "gave no result: the game's picture until one comes");
  }
  state.reset = !evaluated;
  if (!evaluated) return;
  // Frame generation's inputs (the helper's row vectors: the registers' transposes, without the jitter): this frame's
  // view-projection and last frame's (c0-c3), the camera's axes from the view-projection's rows (P00 x right, P11 x up,
  // the w row forward), near and far from the projection's depth (a + b / z: 0 at near, 1 at far), all in metres: the
  // view-projections take points in them and give clip w, the view depth, in them (one factor over the whole matrix).
  if (twattila::frame_generation::Wanted() && camera_known) {
    auto& inputs = state.generation_inputs;
    inputs = {.width = state.width, .height = state.height, .jitter_x = state.jitter[0], .jitter_y = state.jitter[1], .reset = reset || cut,
              .view_to_clip = view_to_clip};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) {
        const double scale = (column == 3 ? HELPER_METRES : 1.0);
        inputs.view_projection[(column * 4) + row] = static_cast<float>(view_projection[(row * 4) + column] * scale);
        inputs.previous_view_projection[(column * 4) + row] = static_cast<float>(state.camera[(row * 4) + column] * scale);
      }
    }
    for (size_t axis = 0; axis < 3; ++axis) {
      inputs.camera[axis] = static_cast<float>(eye[axis] * HELPER_METRES);
    }
    for (const auto [row, slot] : {std::pair{0, 3}, std::pair{1, 6}, std::pair{3, 9}}) {
      const double* values = view_projection.data() + (row * 4);
      const double row_length = std::max(std::sqrt((values[0] * values[0]) + (values[1] * values[1]) + (values[2] * values[2])), 1e-30);
      for (int axis = 0; axis < 3; ++axis) {
        inputs.camera[slot + axis] = static_cast<float>(values[axis] / row_length);
      }
    }
    inputs.near_plane = (z_scale != 0.f ? -view_to_clip[14] / z_scale : 0.f);
    inputs.far_plane = (z_scale != 1.f ? z_scale * inputs.near_plane / (z_scale - 1.f) : 0.f);
    state.generation_frame = state.frame;
  }
  context->CopyResource(state.output.proxy.Get(), helper.output.texture.Get());
  HandToHost(proxy, context.Get(), host);

  // Below the display's size the result stays whole for the final post (OnFinalPostDrawn) [NV: DLSS Programming Guide
  // 310.9.16 3.1.1: DLSS before the post processing, which then runs at the display's size], and the game's small scene
  // takes it scaled down: the bloom's input, and what shows if the post can't be moved.
  ComPtr<IDirect3DSurface9> display_surface;
  if (Upscales()) {
    D3DSURFACE_DESC scene_desc = {};
    scene_surface->GetDesc(&scene_desc);
    D3DSURFACE_DESC kept_desc = {};
    if (state.display_scene != nullptr) {
      state.display_scene->GetLevelDesc(0, &kept_desc);
    }
    if (kept_desc.Format != scene_desc.Format) {
      host->CreateTexture(state.display_width, state.display_height, 1, D3DUSAGE_RENDERTARGET, scene_desc.Format, D3DPOOL_DEFAULT,
                          state.display_scene.ReleaseAndGetAddressOf(), nullptr);
    }
    if (state.display_scene != nullptr) {
      state.display_scene->GetSurfaceLevel(0, display_surface.GetAddressOf());
    }
  }
  const std::array<IDirect3DSurface9*, 1> target = {display_surface != nullptr ? display_surface.Get() : scene_surface.Get()};
  const std::array<IDirect3DBaseTexture9*, 1> result = {state.output.host.Get()};
  DrawQuad(host, target, state.writeback.Get(), result, constants);
  if (display_surface != nullptr && SUCCEEDED(host->StretchRect(display_surface.Get(), nullptr, scene_surface.Get(), nullptr, D3DTEXF_LINEAR))) {
    state.upscaled_scene = state.pixel_texture_0;
    state.upscaled_frame = state.frame;
  }
}

// Readable Scene Depth's INTZ depths by the handle the binds give: ReShade's init_resource names an INTZ depth by its
// texture (the surface's replacement), bind_render_targets_and_depth_stencil by its level-0 surface, as its view
// (d3d9_device.cpp: CreateDepthStencilSurface, the auto depth-stencil, SetDepthStencilSurface).
inline void OnInitDepthView(reshade::api::device* device, reshade::api::resource, reshade::api::resource_usage usage_type,
                            const reshade::api::resource_view_desc& desc, reshade::api::resource_view view) {
  if (usage_type != reshade::api::resource_usage::depth_stencil || desc.format != reshade::api::format::intz) return;
  state.intz_depths.insert(view.handle);
  state.host_device = device;
}

inline void OnDestroyDepthView(reshade::api::device*, reshade::api::resource_view view) {
  state.intz_depths.erase(view.handle);
  if (view.handle == state.post_depth) {
    state.post_depth = 0;
  }
}

// The main pass's and the ground pre-pass's draws: a viewport of the render size with an INTZ depth, before the bloom;
// none with the game's MSAA on (the pre-pass alone would be jittered and read). With it off the sprite atlas (172
// draws in a 2048 x 2048 viewport) and the bloom's first pass (half the render size) draw into the pre-pass's target with
// the scene's depth (run_rn2_rt_084045's frame trace): their viewports leave them out. The target may be larger than the
// render size (the pool's 2048 x 2048 one at 1920 x 1080).
inline bool IsSceneDraw() {
  return state.game_samples == 0 && state.viewport_is_frame_sized && !state.scene_closed && state.depth_stencil != state.post_depth
         && state.intz_depths.contains(state.depth_stencil);
}

// The targets the game bound.
inline void NoteTargets(uint64_t render_target, uint64_t depth_stencil) {
  state.depth_stencil = depth_stencil;
  state.render_target = render_target;
  state.render_target_desc = {};
  if (render_target != 0u) {
    reinterpret_cast<IDirect3DSurface9*>(render_target)->GetDesc(&state.render_target_desc);
  }
  state.render_target_is_frame_sized = state.render_target_desc.Width == state.width && state.render_target_desc.Height == state.height;
}

// The viewport it set (D3D9 sets one with the target too). The game's MSAA (Option.ini MainRTAA above 1x) is told here, by
// the main pass's target: a multisampled depth of the pool's 2048 x 2048 may be the shadow map's.
inline void NoteViewport(float x, float y, float width, float height) {
  state.viewport = {x, y, width, height};
  state.viewport_is_frame_sized = state.viewport == std::array<float, 4>{0.f, 0.f, static_cast<float>(state.width), static_cast<float>(state.height)};
  if (!state.viewport_is_frame_sized || state.scene_closed || state.game_samples != 0
      || state.render_target_desc.MultiSampleType <= D3DMULTISAMPLE_NONMASKABLE) {
    return;
  }
  state.game_samples = static_cast<uint32_t>(state.render_target_desc.MultiSampleType);
  state.scene_depth = 0;  // the pre-pass's, drawn before
  reshade::log::message(reshade::log::level::warning,
                        std::format("[R.U.S.E.] The game's anti-aliasing is on ({} samples): Anti-Aliasing, the rays and the ground rows are off "
                                    "until a restart{}",
                                    state.game_samples,
                                    (state.enabled ? " (Option.ini MainRTAA is set to 1x for it)" : "; set the in-game anti-aliasing to 1x"))
                            .c_str());
}

// This frame's jitter as its scene draws took it (OnDraw: none before the anti-aliasing's first result or after a reset):
// the depth's and the scene's, pixels.
inline std::array<float, 2> DrawnJitter() {
  return (state.jittered_frame == state.frame) ? state.jitter : std::array<float, 2>{};
}

// The camera's rows a scene draw goes to the device with: `rows` moved by `jitter` (clip.xy += offset x clip.w). One function
// for the game's draw (OnDraw) and a unit drawn again (DrawObjectMotion): near 2e6 units another order of the same sums moves a
// vertex by up to 0.06 pixel, and the depths no longer match.
inline std::array<float, 16> JitteredRows(std::span<const float, 16> rows, const std::array<float, 2>& jitter) {
  std::array<float, 16> jittered = {};
  std::ranges::copy(rows, jittered.begin());
  const float offset_x = 2.f * jitter[0] / static_cast<float>(state.width);
  const float offset_y = -2.f * jitter[1] / static_cast<float>(state.height);
  for (size_t column = 0; column < 4; ++column) {
    jittered[column] += offset_x * jittered[12 + column];
    jittered[4 + column] += offset_y * jittered[12 + column];
  }
  return jittered;
}

// Textures sharper while the scene draws are jittered, for the upscaler to find the detail: the game's own bias (0 or
// -0.5 by material) + log2(Render / Display) - 1 with DLSS [NV: DLSS Programming Guide 310.9.16 3.5] and FSR [REF:
// FidelityFX SDK 2.4.0 super-resolution-upscaler.md, the same form]; XeSS asks for log2(Render / Display) alone: none at
// native resolution.
inline DWORD SamplerBias(DWORD sampler, DWORD game_bias) {
  if (sampler >= BIASED_SAMPLERS) return game_bias;
  state.game_sampler_bias[sampler] = game_bias;
  state.game_samplers_set |= 1u << sampler;
  if (!state.samplers_biased) return game_bias;
  return std::bit_cast<DWORD>(std::bit_cast<float>(game_bias) + state.texture_bias);
}

// Sampler 0's filters and addressing as the game sets them (State::sampler_0), from the same hook.
inline void NoteSampler0(D3DSAMPLERSTATETYPE type, DWORD value) {
  const auto found = std::ranges::find(SAMPLER_0_STATES, type);
  if (found == SAMPLER_0_STATES.end()) return;
  const size_t index = found - SAMPLER_0_STATES.begin();
  state.sampler_0[index] = value;
  state.sampler_0_set |= 1u << index;
}

// The jitter coming or going: every sampler's bias with it.
inline void BiasSamplers(IDirect3DDevice9* host, bool biased) {
  if (biased == state.samplers_biased || (biased && !state.sampler_hook)) return;
  if (biased) {
    // At its start, not with the size: ChooseUpscaler may change the upscaler after it.
    state.texture_bias = std::log2(static_cast<float>(state.width) / static_cast<float>(state.display_width))
                         - (state.upscaler == twattila::dlaa_bridge::UPSCALER_XESS ? 0.f : 1.f);
    if (state.texture_bias == 0.f) return;
    // Set before the hook was there.
    for (DWORD sampler = 0; sampler < BIASED_SAMPLERS; ++sampler) {
      DWORD game_bias = 0;
      if ((state.game_samplers_set & (1u << sampler)) == 0u && SUCCEEDED(host->GetSamplerState(sampler, D3DSAMP_MIPMAPLODBIAS, &game_bias))) {
        state.game_sampler_bias[sampler] = game_bias;
      }
    }
    if (!state.texture_bias_logged) {
      state.texture_bias_logged = true;
      reshade::log::message(reshade::log::level::info,
                            std::format("[R.U.S.E.] Anti-aliasing: texture bias {:.2f} over the game's own ({} of {} samplers seen set by it)",
                                        state.texture_bias, std::popcount(state.game_samplers_set), BIASED_SAMPLERS)
                                .c_str());
    }
  }
  state.samplers_biased = biased;
  // These calls come through SamplerBias too: the game's values in, the biased ones out while `biased`.
  for (DWORD sampler = 0; sampler < BIASED_SAMPLERS; ++sampler) {
    host->SetSamplerState(sampler, D3DSAMP_MIPMAPLODBIAS, state.game_sampler_bias[sampler]);
  }
}

// D3: the scene draws' camera (row-major MVP in the draw's vertex constants `clip` to `clip` + 3: clip_i = row_i .
// position) moved by the jitter: rows 0 and 1 += offset x row 3 (clip.xy += offset x clip.w), the game's values back on
// every draw that doesn't take it there. `clip` by vertex shader (replay_shaders.h): c0, c4, or c192 after a skinned
// shader's bones; -1: no camera to move. None after a reset (no result yet, or the helper lost): the game's picture is
// shown then. `known`: `clip` is the table's, not the guess for a shader it doesn't hold: the frame's first such draw gives
// the rows its motion is told from (ClipToPreviousClip).
inline void OnDraw(reshade::api::command_list* cmd_list, int clip, bool known = true) {
  if (!state.enabled || state.failed) return;
  const bool scene_draw = IsSceneDraw();
  if (scene_draw) {
    state.scene_depth = state.depth_stencil;
    if (known && clip >= 0 && state.scene_rows_frame != state.frame) {
      state.last_scene_rows = state.scene_rows;
      state.last_scene_rows_frame = state.scene_rows_frame;
      std::copy_n(state.vertex_constants.begin() + (clip * 4), state.scene_rows.size(), state.scene_rows.begin());
      state.scene_rows_frame = state.frame;
    }
  }
  auto* host = reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native());
  const bool jitters = scene_draw && state.ready && !state.reset;
  const int group = jitters ? clip : -1;
  if (state.jittered_group >= 0 && state.jittered_group != group) {
    host->SetVertexShaderConstantF(state.jittered_group, state.vertex_constants.data() + (state.jittered_group * 4), 4);
  }
  if (group >= 0) {
    const std::array<float, 16> jittered =
        JitteredRows(std::span<const float>(state.vertex_constants).subspan(static_cast<size_t>(group) * 4).first<16>(), state.jitter);
    host->SetVertexShaderConstantF(group, jittered.data(), 4);
    state.jittered_frame = state.frame;
  }
  state.jittered_group = group;
  BiasSamplers(host, jitters);
}

// The game's float constants as it sets them: ReShade's D3D9 global layout has them at parameter 2 (vertex) and 5
// (pixel), offsets in floats (registers x 4); int and bool constants are other parameters.
inline void OnPushConstants(uint32_t layout_param, uint32_t first, uint32_t count, const void* values) {
  std::span<float> registers;
  if (layout_param == 2) {
    registers = state.vertex_constants;
    if (first < SKINNED_CAMERA * 4) {
      state.bone_registers = std::min((first + count + 3) / 4, SKINNED_CAMERA);
    }
  } else if (layout_param == 5) {
    registers = state.pixel_registers;
  } else {
    return;
  }
  if (first >= registers.size()) return;
  std::copy_n(static_cast<const float*>(values), std::min<size_t>(count, registers.size() - first), registers.begin() + first);
}

// The bridge's objects on both devices (its passes, the shared textures at its size, the fences) with either device, and
// at the game's swap chain's end (a D3D9 Reset ends it, not the device: the size may change); Ready makes them again.
inline void Release() {
  if (state.host_fence != nullptr) {
    ComPtr<ID3D11DeviceContext> context;
    if (auto* proxy = renodx::utils::device_proxy::proxy_device_reshade; proxy != nullptr) {
      reinterpret_cast<ID3D11Device*>(proxy->get_native())->GetImmediateContext(context.GetAddressOf());
    }
    ReleaseFences(reinterpret_cast<IDirect3DDevice9*>(state.host_device->get_native()), context.Get());
  }
  state.color = {};
  state.depth = {};
  state.motion = {};
  state.output = {};
  state.display_scene.Reset();
  state.upscaled_frame = UINT32_MAX;
  state.post_surface.Reset();
  state.hudless = {};
  state.hudless_failed = false;
  state.generation_ready = false;
  state.quad.Reset();
  state.prepare.Reset();
  state.writeback.Reset();
  state.quad_layout.Reset();
  state.ready = false;
  state.failed = false;
  state.reset = true;
  state.camera_valid = false;
  state.pixel_texture_0 = 0;
  state.pixel_texture_1 = 0;
  state.scene_depth = 0;
  state.depth_frame = UINT32_MAX;
}

// The scene's size changed (the game's swap chain, or its Render size reduction, which its menu changes in a battle):
// everything of ours at the old one goes. Inside a frame its draws until now took no jitter at the new size: none for the
// frame's upscaler and rays either. ray_tracing.hpp's ReleaseHost goes with it (addon.cpp's caller).
inline void SetRenderSize(IDirect3DDevice9* host, UINT width, UINT height) {
  if (width == state.width && height == state.height) return;
  BiasSamplers(host, false);
  if (state.width != 0 && state.sizes_logged < 8) {
    ++state.sizes_logged;
    reshade::log::message(reshade::log::level::info,
                          std::format("[R.U.S.E.] Render size {}x{} -> {}x{} (display {}x{}){}", state.width, state.height, width, height,
                                      state.display_width, state.display_height,
                                      (state.sizes_logged == 8 ? " (no more of these lines this start)" : ""))
                              .c_str());
  }
  Release();
  state.width = width;
  state.height = height;
  state.jitter = {};
  state.render_target_is_frame_sized = state.render_target_desc.Width == width && state.render_target_desc.Height == height;
  state.viewport_is_frame_sized = state.viewport == std::array<float, 4>{0.f, 0.f, static_cast<float>(width), static_cast<float>(height)};
}

// The game's D3D9 device (its INTZ depths with it) or the proxy's D3D11 device going (no other device: overlays and
// helpers make their own): the bridge's objects go too, the helper's set with the proxy's. host_device stays for the
// replay's and the rays' handlers after this one (the next device's first INTZ depth replaces it).
inline void OnDestroyDevice(reshade::api::device* device) {
  const bool proxy = renodx::utils::device_proxy::IsProxyDevice(device);
  if (!proxy && device != state.host_device) return;
  Release();
  if (proxy) {
    twattila::dlaa_bridge::Release();
  } else {
    state.intz_depths.clear();
    state.game_samples = 0;
    state.samplers_biased = false;
    state.display_target.Reset();
    state.post_layout.Reset();
  }
}

// The final post's draw: its depth (unless the scene's own); with frame generation its target, the back buffer's clone
// the swap chain mod binds in the game's back buffer's place, as the device holds it. Under the Render size reduction it
// draws into a small target of the game's instead, which has no depth: the main pass's is still bound, and must stay a
// scene depth (OnFinalPostDrawn gives frame generation its picture then). `camera_frame`: the frame of the last camera pass.
inline void OnFinalPost(reshade::api::command_list* cmd_list, bool on_back_buffer, uint32_t camera_frame) {
  state.frames_without_camera = (camera_frame == state.frame ? 0 : (state.frames_without_camera + 1));
  StampPass(reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native()), FINAL_POST);
  if (!on_back_buffer) return;
  if (state.depth_stencil != state.scene_depth) {
    state.post_depth = state.depth_stencil;
  }
  if (!state.ready || state.hudless_failed || !twattila::frame_generation::Wanted()) return;
  state.post_surface.Reset();
  reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native())->GetRenderTarget(0, state.post_surface.GetAddressOf());
}

// The final post drawn, its shaders and constants still bound. Under the Render size reduction the game's own goes into an
// 8-bit target of the small size, clipped at 1, and a copy stretches it over the back buffer: here the same post once more,
// over the whole back buffer (its HDR copy), reading the upscaler's result when there is one [NV: DLSS Programming Guide
// 310.9.16 3.1.1]; the game's copy is not drawn then (SkipsCopy). At 100 % nothing.
inline void OnFinalPostDrawn(reshade::api::command_list* cmd_list, bool on_back_buffer, uint32_t vertex_shader) {
  const bool upscaled = state.upscaled_frame == state.frame;
  if ((on_back_buffer && !upscaled) || state.redirect_failed) return;
  auto* host = reinterpret_cast<IDirect3DDevice9*>(cmd_list->get_device()->get_native());
  // The texture is asked of the device: it answers GetTexture though it is pure.
  ComPtr<IDirect3DBaseTexture9> bound;
  ComPtr<IDirect3DTexture9> scene;
  D3DSURFACE_DESC scene_desc = {};
  constexpr uint32_t POST_VERTEX_SHADER = 0x52CEF0A9u;  // every final post's: c1.xy half a pixel, the uv as it comes
  if (state.display_target == nullptr || vertex_shader != POST_VERTEX_SHADER || FAILED(host->GetTexture(0, bound.GetAddressOf()))
      || bound == nullptr || FAILED(bound.As(&scene)) || FAILED(scene->GetLevelDesc(0, &scene_desc))) {
    if (!state.redirect_logged) {
      state.redirect_logged = true;
      reshade::log::message(reshade::log::level::warning,
                            std::format("[R.U.S.E.] Render size reduction: the final picture stays the game's this frame (back buffer {}, vertex shader "
                                        "0x{:08X})",
                                        (state.display_target != nullptr ? "known" : "not seen yet"), vertex_shader)
                                .c_str());
    }
    return;
  }
  if (state.post_layout == nullptr) {
    constexpr std::array<D3DVERTEXELEMENT9, 3> LAYOUT = {{{0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
                                                          {0, 8, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
                                                          D3DDECL_END()}};
    if (FAILED(host->CreateVertexDeclaration(LAYOUT.data(), state.post_layout.GetAddressOf()))) return;
  }
  const std::array<IDirect3DSurface9*, 1> target = {state.display_target.Get()};
  D3DSURFACE_DESC target_desc = {};
  KeptState kept;
  if (!BeginPass(host, target, &target_desc, &kept)) return;
  if (upscaled && reinterpret_cast<uint64_t>(scene.Get()) == state.upscaled_scene) {
    host->SetTexture(0, state.display_scene.Get());
  } else {
    host->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    host->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
  }
  const std::array<float, 4> half_pixel = {-1.f / static_cast<float>(target_desc.Width), 1.f / static_cast<float>(target_desc.Height), 0.f, 0.f};
  host->SetVertexShaderConstantF(1, half_pixel.data(), 1);
  host->SetVertexDeclaration(state.post_layout.Get());
  constexpr std::array<float, 16> STRIP = {-1.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f, 0.f, -1.f, -1.f, 0.f, 1.f, 1.f, -1.f, 1.f, 1.f};
  host->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, STRIP.data(), 4 * sizeof(float));
  EndPass(host, kept);
  if (state.ready && !state.hudless_failed && twattila::frame_generation::Wanted()) {
    state.post_surface = state.display_target;
  }
  if (!on_back_buffer) {
    state.skip_copy = {scene_desc.Width, scene_desc.Height};  // the small target's size is the scene's
  }
}

// Whether a draw is the game's copy of its small picture over the back buffer (OnFinalPostDrawn): not to be drawn, once.
inline bool SkipsCopy(IDirect3DDevice9* host) {
  ComPtr<IDirect3DBaseTexture9> bound;
  ComPtr<IDirect3DTexture9> picture;
  D3DSURFACE_DESC desc = {};
  if (FAILED(host->GetTexture(0, bound.GetAddressOf())) || bound == nullptr || FAILED(bound.As(&picture))
      || FAILED(picture->GetLevelDesc(0, &desc)) || desc.Format != D3DFMT_A8R8G8B8
      || std::array<UINT, 2>{desc.Width, desc.Height} != state.skip_copy) {
    return false;
  }
  state.skip_copy = {};
  return true;
}

// The first draw after the final post (the UI's), or the present: the post's picture into the shared HUD-less texture
// (made with the first copy, the clone's FP16 format: the proxy's swap chain shader reads it as it reads the clone).
inline void KeepHudless(IDirect3DDevice9* host) {
  const ComPtr<IDirect3DSurface9> source = std::move(state.post_surface);
  if (!source) return;
  if (!state.hudless.host) {
    D3DSURFACE_DESC desc = {};
    ComPtr<IDirect3DDevice9Ex> host_ex;
    auto* proxy = reinterpret_cast<ID3D11Device*>(renodx::utils::device_proxy::proxy_device_reshade->get_native());
    if (FAILED(source->GetDesc(&desc)) || desc.Format != D3DFMT_A16B16G16R16F || desc.Width != state.display_width || desc.Height != state.display_height
        || FAILED(host->QueryInterface(IID_PPV_ARGS(host_ex.GetAddressOf())))
        || !MakeShared(proxy, host_ex.Get(), D3DFMT_A16B16G16R16F, &state.hudless, false, {state.display_width, state.display_height})) {
      state.hudless = {};
      state.hudless_failed = true;
      reshade::log::message(reshade::log::level::warning,
                            std::format("[R.U.S.E.] Frame generation: no HUD-less image (the back buffer's copy is {}x{}, format {})",
                                        desc.Width, desc.Height, static_cast<uint32_t>(desc.Format))
                                .c_str());
      return;
    }
    reshade::log::message(reshade::log::level::info,
                          std::format("[R.U.S.E.] Frame generation: the HUD-less image ready ({}x{})", desc.Width, desc.Height).c_str());
  }
  if (SUCCEEDED(host->StretchRect(source.Get(), nullptr, state.hudless.host_surface.Get(), nullptr, D3DTEXF_NONE))) {
    state.hudless_frame = state.frame;
  }
}

// The proxy's present (its frame is the game's last; its D3D9 work done: the proxy's copy waited for it): the HUD-less
// image and the inputs to frame generation when both are that frame's.
inline void KeepFrame(ID3D11DeviceContext* context) {
  if (!std::exchange(state.generation_ready, false)) return;
  twattila::frame_generation::KeepFrame(context, state.hudless.proxy.Get(), state.generation_inputs);
}

// The game's present, before the proxy's: a HUD-less image still waiting is the whole frame (no UI drawn). Time Each
// Pass: the stamped frame's end, its answer once the GPU has it (no wait), a requested one's start.
inline void OnPresent(IDirect3DDevice9* host) {
  KeepHudless(host);
  state.generation_ready = state.hudless_frame == state.frame && state.generation_frame == state.frame;
  if (state.scene_depth != 0) {
    state.frames_without_bloom = state.scene_closed ? 0 : (state.frames_without_bloom + 1);
  }
  state.frames_without_result = (state.scene_closed && state.reset) ? (state.frames_without_result + 1) : 0;
  if (state.skip_copy[0] != 0) {
    state.skip_copy = {};
    state.redirect_failed = true;
    reshade::log::message(reshade::log::level::warning,
                          "[R.U.S.E.] Render size reduction: the game's copy to the screen wasn't found, the final picture stays the game's until a "
                          "restart (highlights clipped)");
  }
  state.scene_closed = false;
  state.scene_depth = 0;  // this frame's: the next Evaluate takes the next frame's scene draws' (none in a menu)
  auto& timing = state.pass_timing;
  if (timing.frame == state.frame) {
    StampPass(host, FRAME_END);
    timing.frequency->Issue(D3DISSUE_END);
    timing.disjoint->Issue(D3DISSUE_END);
  } else if (timing.frame != UINT32_MAX) {
    BOOL disjoint = TRUE;
    UINT64 frequency = 0;
    std::array<UINT64, PASS_BOUNDS> stamps = {};
    bool ready = timing.disjoint->GetData(&disjoint, sizeof(disjoint), 0) == S_OK && timing.frequency->GetData(&frequency, sizeof(frequency), 0) == S_OK;
    for (size_t bound = 0; ready && bound < PASS_BOUNDS; ++bound) {
      ready = timing.stamps[bound] == nullptr || timing.stamps[bound]->GetData(&stamps[bound], sizeof(UINT64), 0) == S_OK;
    }
    if (ready || ++timing.presents_waited >= PASS_TIMING_PRESENTS) {
      std::string line;
      if (!ready || disjoint != FALSE || frequency == 0) {
        line = (ready ? "the GPU's clock changed in that frame (disjoint): press again" : "no answer from the GPU");
      } else {
        for (size_t bound = 0; bound < PASS_BOUNDS; ++bound) {
          timing.ms[bound] = (timing.stamps[bound] != nullptr)
                                 ? (1000.0 * static_cast<double>(stamps[bound] - stamps[FRAME_START]) / static_cast<double>(frequency))
                                 : -1.0;
          line += (timing.ms[bound] < 0.0) ? std::format("{}{} -", (line.empty() ? "" : ", "), PASS_BOUND_NAMES[bound])
                                           : std::format("{}{} {:.3f}", (line.empty() ? "" : ", "), PASS_BOUND_NAMES[bound], timing.ms[bound]);
        }
        timing.answered = true;
      }
      reshade::log::message(reshade::log::level::info,
                            std::format("[R.U.S.E.] Time Each Pass (the game's D3D9 queue, ms after the frame's start; - not reached): {}", line).c_str());
      timing.frame = UINT32_MAX;
    }
  }
  ++state.frame;
  if (timing.requested && timing.frame == UINT32_MAX) {
    timing = {};
    if (SUCCEEDED(host->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, timing.disjoint.GetAddressOf()))
        && SUCCEEDED(host->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, timing.frequency.GetAddressOf()))) {
      timing.disjoint->Issue(D3DISSUE_BEGIN);
      timing.frame = state.frame;
      StampPass(host, FRAME_START);
    } else {
      reshade::log::message(reshade::log::level::warning, "[R.U.S.E.] Time Each Pass: the game's device has no timestamp queries");
    }
  }
  // After a reset the next frame draws unjittered (OnDraw): Evaluate, the rays and the motion take 0 then.
  state.jitter = {};
  if (!state.reset) {
    using twattila::frame_history::Halton;
    const uint32_t phases = twattila::frame_history::JitterPhases({state.display_width, state.display_height}, {state.width, state.height}, false);
    const uint32_t index = (state.frame % phases) + 1;
    state.jitter = {Halton(index, 2) - 0.5f, Halton(index, 3) - 0.5f};
  }
}

}  // namespace ruse::bridge
