/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Rays of their own for half see-through things, the add-on's half: Attila's Alpha Blend, whose near leaves and grass go into lists that one pass
// of the game sorts and lays over the scene (blended_foliage.hpp). Hidden: only with RENODX_TW_SEE_THROUGH.
//
// [NV: Godot path tracing, raytracing_closest_hit_common_inc.glsl:618-640, :848-895: each layer in front of the solid surface gets its own light and
// shadow, all are mixed by their alpha, and the nearest one gives depth and motion.] The rays do the first (dlaa_helper); here is what the game's draws
// alone can tell them, and the place where their answer is laid:
// 1. Each such draw of the main view is drawn once more behind the game's (object_motion.hpp LayerPass), into a depth of our own that starts as the
//    game's: the nearest layer's motion and alpha, and a mark where a draw is in front of the scene that the rays don't have.
// 2. The game's laying pass runs with our copy of its pixel shader, which lays the rays' answer where there is one and the game's lists elsewhere.
// Without an answer, a draw or room the game's own bytes run, with nothing of ours bound.

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/state.hpp"
#include "./ask_again.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./object_motion.hpp"
#include "./see_through_rows.hpp"

namespace twattila::see_through {

using Microsoft::WRL::ComPtr;

// The rays' answer and what they are asked with, shared with the helper (dlaa_bridge.h rt_see_through).
struct Textures {
  ID3D11ShaderResourceView* answer = nullptr;  // null: none
  ID3D11UnorderedAccessView* answer_target = nullptr;
  ID3D11UnorderedAccessView* alpha_target = nullptr;
  ID3D11UnorderedAccessView* depth_target = nullptr;
};

// The most layers a pixel gets of its own [NV: Godot path tracing doc/classes/ProjectSettings.xml:3300].
constexpr uint32_t LAYERS = 4;

struct Host {
  // Whether rays are traced at all: without them no draw is drawn again.
  bool (*traced)() = nullptr;
  // Whether the rays' scene has the game's last draw of these shaders, asked once behind each.
  bool (*in_rays)() = nullptr;
  // What the rays say of the layers drawn since the last laying pass, asked once right before it: rgb their light, a what they let through, below 0
  // no answer (see_through_lay.hlsli), a texel a pixel. Null, or null from it: nothing is laid but by the game.
  ID3D11ShaderResourceView* (*answer)(ID3D11DeviceContext* native) = nullptr;
  // Asked::RAYS: the shared textures of now, the wait for the helper's last use of them, and the request itself (false: not answered).
  Textures (*textures)() = nullptr;
  void (*before_shared_writes)(ID3D11DeviceContext* native) = nullptr;
  bool (*trace)(ID3D11DeviceContext* native) = nullptr;
};

// RENODX_TW_SEE_THROUGH: off, the rays, or what stands for their answer.
enum class Asked : uint8_t {
  OFF,
  SILENT,  // 1: no answer at any pixel: the game's picture
  RED,     // 2: red light, half let through: shows where an answer would be laid
  RAYS,    // 3
};
inline Asked Test() {
  static const Asked asked = [] {
    std::array<char, 2> value = {};
    if (GetEnvironmentVariableA("RENODX_TW_SEE_THROUGH", value.data(), static_cast<DWORD>(value.size())) != 1) return Asked::OFF;
    if (value[0] == '2') return Asked::RED;
    if (value[0] == '3') return Asked::RAYS;
    return value[0] == '1' ? Asked::SILENT : Asked::OFF;
  }();
  return asked;
}

// The last laying pass's: for the frame trace and the test.
struct Report {
  uint32_t draws = 0;     // drawn again
  uint32_t left_out = 0;  // of them those that the rays don't have
  bool laid = false;      // with our shader
};

namespace internal {

constexpr uint32_t LAYING_PASS = 0x077B8740;
constexpr uint32_t LAYING_PASS_INTEL = 0xD95D172B;  // Alpha Blend's other form, on Intel's cards
constexpr UINT RANGE_SLOT = 13;                     // see_through_leaf.ps_5_0.hlsl near_range
constexpr UINT ANSWER_SLOT = 2;                     // see_through_lay.hlsli, with the layer's alpha after it
constexpr uint64_t UNUSED_FRAMES = 600;             // the textures go this long after the last draw, as late_light.hpp's

// The game's depth test, with our depth written (the nearest layer) or nothing (what the rays don't have).
struct DepthTest {
  ComPtr<ID3D11DepthStencilState> game;
  std::array<ComPtr<ID3D11DepthStencilState>, 2> ours;  // by whether the draw is in the rays
};

struct Objects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext1> context1;  // null: no buffers with an offset
  D3D11_TEXTURE2D_DESC size = {};         // of the game's depth all of it is made for
  D3D11_DEPTH_STENCIL_VIEW_DESC view = {};
  bool made = false;
  AskAgain again;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  frame_history::Target motion;  // R32G32_FLOAT: to where the nearest layer was last frame, in render pixels
  frame_history::Target alpha;   // R8G8_UNORM: the nearest layer's, then the mark of a draw that the rays don't have
  frame_history::Target answer;  // what stands for the rays' (Asked)
  // Asked::RAYS: the game's depth as it stands at the laying pass, read behind a copy, for the game may have it bound.
  ComPtr<ID3D11Texture2D> scene_depth;
  ComPtr<ID3D11ShaderResourceView> scene_depth_view;
  ComPtr<ID3D11ComputeShader> ask;
  ComPtr<ID3D11PixelShader> leaf;
  ComPtr<ID3D11PixelShader> grass;
  ComPtr<ID3D11PixelShader> lay;
  ComPtr<ID3D11PixelShader> lay_intel;
  std::array<ComPtr<ID3D11BlendState>, 2> blends;  // by whether the draw is in the rays
  std::vector<DepthTest> depth_tests;
};

// A constant buffer as it is bound, with its part of a larger one (buffer_pool.hpp).
struct BoundBuffer {
  ComPtr<ID3D11Buffer> buffer;
  UINT first = 0;
  UINT count = 0;  // 0: bound whole
};

// The layers drawn since the last laying pass.
struct Group {
  bool begun = false;
  Report report;
  ComPtr<ID3D11Resource> depth;  // Asked::RAYS: the game's, till its laying pass or the present
};

// The game's bindings behind our draw of a layer, but for those object_motion.hpp puts back.
struct KeptDraw {
  std::array<ComPtr<ID3D11SamplerState>, 3> samplers;
  BoundBuffer range;
};

// And behind its laying pass.
struct KeptLay {
  ComPtr<ID3D11PixelShader> shader;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
};

static Host host;
static Objects objects;
static Group group;
static KeptDraw kept_draw;
static KeptLay kept_lay;
static Report last_report;
static uint64_t frame = 0;      // presents
static uint64_t last_used = 0;  // the frame of the last draw

inline BoundBuffer GetBuffer(ID3D11DeviceContext* native, UINT slot) {
  BoundBuffer bound;
  if (!objects.context1) {
    native->PSGetConstantBuffers(slot, 1, bound.buffer.GetAddressOf());
    return bound;
  }
  objects.context1->PSGetConstantBuffers1(slot, 1, bound.buffer.GetAddressOf(), &bound.first, &bound.count);
  if (!bound.buffer || (bound.first == 0 && bound.count >= D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT)) {
    bound.count = 0;
  }
  return bound;
}

inline void SetBuffer(ID3D11DeviceContext* native, UINT slot, const BoundBuffer& bound) {
  if (bound.count != 0) {
    objects.context1->PSSetConstantBuffers1(slot, 1, bound.buffer.GetAddressOf(), &bound.first, &bound.count);
  } else {
    native->PSSetConstantBuffers(slot, 1, bound.buffer.GetAddressOf());
  }
}

// The row of a draw that is such a layer (object_motion.hpp LayerPass).
inline std::optional<uint32_t> KindOf(reshade::api::command_list* cmd_list) {
  const uint32_t hash = renodx::utils::state::GetCurrentShaderHash(cmd_list, reshade::api::pipeline_stage::pixel_shader);
  const auto row = std::ranges::lower_bound(ROWS, hash, {}, &Row::hash);
  if (row == ROWS.end() || row->hash != hash || !host.traced()) return std::nullopt;
  return static_cast<uint32_t>(row - ROWS.begin());
}

// Behind a draw of the game's: the targets, pixel shader and tests for the same draw as a layer. False: nothing is bound.
inline bool BeginDraw(ID3D11DeviceContext* native, const object_motion::LayerDraw& draw) {
  const Row& row = ROWS.at(draw.kind);
  const bool in_rays = host.in_rays();
  last_used = frame;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  D3D11_DEPTH_STENCIL_VIEW_DESC view = {};
  draw.depth->GetDesc(&view);
  view.Flags = 0;
  const auto same_size = [&draw] {
    const auto& size = objects.size;
    const auto& now = draw.depth_texture;
    return size.Width == now.Width && size.Height == now.Height && size.Format == now.Format && size.MipLevels == now.MipLevels && size.ArraySize == now.ArraySize;
  };
  if (objects.device != device || !same_size() || objects.view.Format != view.Format || objects.view.ViewDimension != view.ViewDimension) {
    objects = {.device = device, .size = draw.depth_texture, .view = view};
    group = {};
  }
  if (!objects.made) {
    if (objects.again.Waits(frame)) return false;
    D3D11_TEXTURE2D_DESC depth = objects.size;
    depth.Usage = D3D11_USAGE_DEFAULT;
    depth.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    depth.CPUAccessFlags = 0;
    depth.MiscFlags = 0;
    const auto blend = [&device](UINT8 motion, UINT8 alpha, ComPtr<ID3D11BlendState>* state) {
      D3D11_BLEND_DESC desc = {.IndependentBlendEnable = TRUE};
      for (auto& target : desc.RenderTarget) {
        target = {.SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                  .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD};
      }
      desc.RenderTarget[0].RenderTargetWriteMask = motion;
      desc.RenderTarget[1].RenderTargetWriteMask = alpha;
      return SUCCEEDED(device->CreateBlendState(&desc, state->ReleaseAndGetAddressOf()));
    };
    const auto shader = [&device](std::span<const uint8_t> code, ComPtr<ID3D11PixelShader>* made) {
      return SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, made->ReleaseAndGetAddressOf()));
    };
    objects.made = SUCCEEDED(device->CreateTexture2D(&depth, nullptr, objects.depth.ReleaseAndGetAddressOf()))
                   && SUCCEEDED(device->CreateDepthStencilView(objects.depth.Get(), &objects.view, objects.depth_view.ReleaseAndGetAddressOf()))
                   && frame_history::MakeTarget(device.Get(), depth.Width, depth.Height, DXGI_FORMAT_R32G32_FLOAT, &objects.motion)
                   && frame_history::MakeTarget(device.Get(), depth.Width, depth.Height, DXGI_FORMAT_R8G8_UNORM, &objects.alpha)
                   && (Test() == Asked::OFF || Test() == Asked::RAYS || frame_history::MakeTarget(device.Get(), depth.Width, depth.Height, DXGI_FORMAT_R16G16B16A16_FLOAT, &objects.answer))
                   && shader(__see_through_leaf, &objects.leaf) && shader(__see_through_grass, &objects.grass)
                   && shader(__see_through_lay, &objects.lay) && shader(__see_through_lay_intel, &objects.lay_intel)
                   && blend(0, D3D11_COLOR_WRITE_ENABLE_GREEN, &objects.blends[0])
                   && blend(D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN, D3D11_COLOR_WRITE_ENABLE_RED, &objects.blends[1]);
    if (objects.made && Test() == Asked::RAYS) {
      const auto [copy_format, read_format] = frame_history::DepthFormats(depth.Format);
      depth.Format = copy_format;
      depth.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      const D3D11_SHADER_RESOURCE_VIEW_DESC read = {.Format = read_format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
      objects.made = SUCCEEDED(device->CreateTexture2D(&depth, nullptr, objects.scene_depth.ReleaseAndGetAddressOf()))
                     && SUCCEEDED(device->CreateShaderResourceView(objects.scene_depth.Get(), &read, objects.scene_depth_view.ReleaseAndGetAddressOf()))
                     && SUCCEEDED(device->CreateComputeShader(__see_through_ask.data(), __see_through_ask.size(), nullptr, objects.ask.ReleaseAndGetAddressOf()));
    }
    if (!objects.made) {
      AskAgain again = objects.again;
      if (again.Failed(frame)) {
        renodx::utils::log::e("[Total War] See-through layers: their textures or shaders could not be made at ", depth.Width, " x ", depth.Height,
                              ": blended leaves and grass stay the game's until they can.");
      }
      objects = {.device = device, .size = draw.depth_texture, .view = view, .again = again};
      return false;
    }
    native->QueryInterface(IID_PPV_ARGS(objects.context1.GetAddressOf()));
    if (objects.answer.rtv) {
      constexpr std::array<float, 4> NO_ANSWER = {0.f, 0.f, 0.f, -1.f};
      constexpr std::array<float, 4> RED = {1.f, 0.f, 0.f, 0.5f};
      native->ClearRenderTargetView(objects.answer.rtv.Get(), (Test() == Asked::RED ? RED : NO_ANSWER).data());
    }
  }
  auto test = std::ranges::find(objects.depth_tests, draw.depth_state, [](const DepthTest& known) { return known.game.Get(); });
  if (test == objects.depth_tests.end()) {
    DepthTest added = {.game = draw.depth_state};
    D3D11_DEPTH_STENCIL_DESC desc = {};
    draw.depth_state->GetDesc(&desc);
    desc.StencilWriteMask = 0;
    for (const bool written : {false, true}) {
      desc.DepthWriteMask = (written ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO);
      if (FAILED(device->CreateDepthStencilState(&desc, added.ours[written ? 1 : 0].GetAddressOf()))) return false;
    }
    test = objects.depth_tests.insert(objects.depth_tests.end(), std::move(added));
  }
  if (!group.begun) {
    group.begun = true;
    ComPtr<ID3D11Resource> depth;
    draw.depth->GetResource(depth.GetAddressOf());
    native->CopyResource(objects.depth.Get(), depth.Get());
    if (Test() == Asked::RAYS) {
      group.depth = depth;
    }
    constexpr std::array<float, 4> NONE = {};
    native->ClearRenderTargetView(objects.motion.rtv.Get(), NONE.data());
    native->ClearRenderTargetView(objects.alpha.rtv.Get(), NONE.data());
  }
  ++group.report.draws;
  group.report.left_out += (in_rays ? 0u : 1u);

  native->PSGetSamplers(0, static_cast<UINT>(kept_draw.samplers.size()), kept_draw.samplers[0].ReleaseAndGetAddressOf());
  kept_draw.range = GetBuffer(native, RANGE_SLOT);
  std::array<ComPtr<ID3D11SamplerState>, 3> samplers;
  native->PSGetSamplers(row.colour_sampler, 1, samplers[0].GetAddressOf());
  native->PSGetSamplers(row.burnt_sampler, 1, samplers[1].GetAddressOf());
  native->PSGetSamplers(row.noise_sampler, 1, samplers[2].GetAddressOf());
  const BoundBuffer range = (row.range_buffer != 0 ? GetBuffer(native, row.range_buffer) : BoundBuffer{});
  // What the rays don't have marks every pixel where the scene doesn't hide it, also behind a nearer layer: the rays' mix lacks it there too.
  const std::array<ID3D11RenderTargetView*, 2> targets = {objects.motion.rtv.Get(), objects.alpha.rtv.Get()};
  native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), (in_rays ? objects.depth_view.Get() : draw.depth));
  native->OMSetDepthStencilState(test->ours[in_rays ? 1 : 0].Get(), draw.stencil_reference);
  native->OMSetBlendState(objects.blends[in_rays ? 1 : 0].Get(), nullptr, UINT_MAX);
  native->PSSetShader((row.grass ? objects.grass : objects.leaf).Get(), nullptr, 0);
  native->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers[0].GetAddressOf());
  SetBuffer(native, RANGE_SLOT, range);
  return true;
}

// After it: what object_motion.hpp does not put back.
inline void EndDraw(ID3D11DeviceContext* native) {
  native->PSSetSamplers(0, static_cast<UINT>(kept_draw.samplers.size()), kept_draw.samplers[0].GetAddressOf());
  SetBuffer(native, RANGE_SLOT, kept_draw.range);
  kept_draw = {};
}

constexpr object_motion::LayerPass LAYER_PASS = {.kind = KindOf, .begin = BeginDraw, .end = EndDraw};

// Before the game's laying pass: the group ends, and with an answer our shader is bound for it, the game's blending as it is.
inline bool BeforeLay(ID3D11DeviceContext* native, uint32_t pass) {
  if (!group.begun) return false;
  // Another view's pass (the water's mirror) is not the group's.
  ComPtr<ID3D11RenderTargetView> target;
  native->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
  if (!target) return false;
  ComPtr<ID3D11Resource> resource;
  target->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return false;
  D3D11_TEXTURE2D_DESC texture_desc = {};
  D3D11_RENDER_TARGET_VIEW_DESC target_desc = {};
  texture->GetDesc(&texture_desc);
  target->GetDesc(&target_desc);
  if (texture_desc.Width != objects.size.Width || texture_desc.Height != objects.size.Height) return false;
  const ComPtr<ID3D11Resource> scene_depth = group.depth;
  last_report = std::exchange(group, {}).report;
  // Light above 1 and the game's alpha blending need one of the two.
  const bool holds_light = target_desc.Format == DXGI_FORMAT_R11G11B10_FLOAT || target_desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
  ID3D11ShaderResourceView* answer = nullptr;
  if (const Textures textures = ((holds_light && Test() == Asked::RAYS && host.textures != nullptr) ? host.textures() : Textures{}); textures.answer != nullptr) {
    host.before_shared_writes(native);
    native->CopyResource(objects.scene_depth.Get(), scene_depth.Get());
    ComPtr<ID3D11ComputeShader> game_shader;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> game_views;
    std::array<ComPtr<ID3D11UnorderedAccessView>, 3> game_targets;
    native->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
    native->CSGetShaderResources(0, static_cast<UINT>(game_views.size()), game_views[0].GetAddressOf());
    native->CSGetUnorderedAccessViews(0, static_cast<UINT>(game_targets.size()), game_targets[0].GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 2> views = {objects.scene_depth_view.Get(), objects.alpha.srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 3> targets = {textures.answer_target, textures.alpha_target, textures.depth_target};
    ComPtr<ID3D11Resource> asked;
    ComPtr<ID3D11Texture2D> asked_texture;
    textures.answer->GetResource(asked.GetAddressOf());
    D3D11_TEXTURE2D_DESC asked_desc = {};
    if (SUCCEEDED(asked.As(&asked_texture))) {
      asked_texture->GetDesc(&asked_desc);
    }
    native->CSSetShader(objects.ask.Get(), nullptr, 0);
    native->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    native->CSSetUnorderedAccessViews(0, static_cast<UINT>(targets.size()), targets.data(), nullptr);
    native->Dispatch((asked_desc.Width + 7) / 8, (asked_desc.Height + 7) / 8, 1);
    native->CSSetUnorderedAccessViews(0, static_cast<UINT>(game_targets.size()), game_targets[0].GetAddressOf(), nullptr);
    native->CSSetShaderResources(0, static_cast<UINT>(game_views.size()), game_views[0].GetAddressOf());
    native->CSSetShader(game_shader.Get(), nullptr, 0);
    answer = (host.trace(native) ? textures.answer : nullptr);
  } else if (holds_light) {
    answer = (host.answer != nullptr ? host.answer(native) : objects.answer.srv.Get());
  }
  last_report.laid = answer != nullptr;
  if (frame_trace::Tracing()) {
    frame_trace::Mark(std::format("see-through layers: {} draws, {} of them not in the rays, laid {}", last_report.draws, last_report.left_out,
                                  (last_report.laid ? "with the rays' answer" : "by the game alone")));
  }
  if (answer == nullptr) return false;
  native->PSGetShader(kept_lay.shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
  native->PSGetShaderResources(ANSWER_SLOT, static_cast<UINT>(kept_lay.views.size()), kept_lay.views[0].ReleaseAndGetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 2> views = {answer, objects.alpha.srv.Get()};
  native->PSSetShaderResources(ANSWER_SLOT, static_cast<UINT>(views.size()), views.data());
  native->PSSetShader((pass == LAYING_PASS_INTEL ? objects.lay_intel : objects.lay).Get(), nullptr, 0);
  return true;
}

inline void AfterLay(ID3D11DeviceContext* native) {
  native->PSSetShader(kept_lay.shader.Get(), nullptr, 0);
  native->PSSetShaderResources(ANSWER_SLOT, static_cast<UINT>(kept_lay.views.size()), kept_lay.views[0].GetAddressOf());
  kept_lay = {};
}

// The runtime's own immediate context (our draws and bindings raise no event of ReShade's); null: a deferred one.
inline ID3D11DeviceContext* NativeContext(reshade::api::command_list* cmd_list) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  return native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE ? native : nullptr;
}

}  // namespace internal

constexpr auto OnLay = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* const native = internal::NativeContext(command.cmd_list);
  if (native == nullptr || !internal::BeforeLay(native, command.matched_shader_hash)) return {};
  return {.post_callback = [](Context& laid, const void*) { internal::AfterLay(internal::NativeContext(laid.cmd_list)); }};
};

// At each present: a group whose laying pass never came is over, and textures without draws go.
inline void OnPresent() {
  ++internal::frame;
  internal::group = {};
  if (internal::objects.device && internal::last_used + internal::UNUSED_FRAMES < internal::frame) internal::objects = {};
}

inline const Report& LastReport() { return internal::last_report; }

inline void Release() {
  internal::group = {};
  internal::kept_draw = {};
  internal::kept_lay = {};
  internal::objects = {};
}

// The game's device is going away: the module's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (internal::objects.device.Get() == native) Release();
}

// Only where Test() asks for it. After object_motion's.
inline void Install(const Host& host) {
  internal::host = host;
  for (const uint32_t pass : {internal::LAYING_PASS, internal::LAYING_PASS_INTEL}) {
    renodx::utils::command_action::Register(OnLay, {.shader_hash = pass, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  object_motion::SetLayerPass(&internal::LAYER_PASS);
}

inline void Uninstall() {
  object_motion::SetLayerPass(nullptr);
  renodx::utils::command_action::Unregister(OnLay);
  Release();
}

}  // namespace twattila::see_through
