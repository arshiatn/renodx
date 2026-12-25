/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Waves Around Wading Units (Attila 64's rivers and lakes): the field of the waves, RTX Remix's water simulation (rtx_water_sim.cpp, a437ee8,
// MIT; its step: wading_waves_step.cs), pushed by NVIDIA WaveWorks' rule (ocean_renderer.cpp addLocalWavesDisturbances): in every frame each
// body pushes once where it stands, by the way it walked in that frame. The water shaders read the shown picture (PatchWaterWaves).
#ifndef SRC_GAMES_TWATTILA_WADING_WAVES_HPP_
#define SRC_GAMES_TWATTILA_WADING_WAVES_HPP_

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

#include <embed/shaders.h>

#include "./water_effects.hpp"

namespace twattila::wading_waves {

using Microsoft::WRL::ComPtr;

struct Size {
  UINT cells = 0;    // a side
  float metres = 0;  // a cell's side
};
// Both cover WADING_WINDOW, the one constant in the shaders. A power of two of cells: the step wraps by it.
constexpr Size WHOLE_SIZE = {.cells = 2048, .metres = 0.15f};
constexpr Size SMALL_SIZE = {.cells = 1024, .metres = 0.30f};

constexpr float WAVE_SPEED = 1.f;       // metres a second [NV: rtx_water_sim.h waveSpeedMetersPerSecond]
constexpr float MAX_HEIGHT = 0.08f;     // metres [NV: maxHeightMeters]
constexpr float DECAY_RATE = 1.f / 2.f;  // a second [NV: rippleLifetimeSeconds 2]
constexpr float STEP_SECONDS = 1.f / 60.f;
constexpr UINT MAX_STEPS = 4;              // a frame [NV: kMaxStepsPerFrame]
constexpr float MAX_FRAME_SECONDS = 0.25f;  // [NV: kMaxFrameSeconds]
constexpr float MAX_COEFFICIENT = 0.3f;     // [NV: kMaxWaveCoefficient]
constexpr float DEPTH_A_METRE = 0.333f;     // the dent for each metre walked, WaveWorks' boat's

// What a body that went `way` metres in the frame adds at the middle of its dent: Remix's scale from a dent's depth to a speed (:591-613).
inline float PushOf(float way, const Size& size) {
  const float radius = 1.5f * size.metres;
  return DEPTH_A_METRE * way * 3.f * std::exp(0.275f * (2.f * DECAY_RATE) * radius / WAVE_SPEED) * (WAVE_SPEED * STEP_SECONDS / radius);
}

// wading_waves.hlsli `Step`.
struct StepConstants {
  std::array<int32_t, 2> origin = {};
  std::array<int32_t, 2> old_origin = {};
  std::array<float, 2> centre = {};
  int32_t size = 0;
  uint32_t has_pushes = 0;
  float advance = 0.f;
  float wave_coefficient = 0.f;
  float velocity_keep = 1.f;
  float height_keep = 1.f;
  float max_height = MAX_HEIGHT;
  float cell_size = 0.f;
  uint32_t write_shown = 0;
  uint32_t unused = 0;
};
static_assert(sizeof(StepConstants) == 64);

struct Field {
  Size size;
  ComPtr<ID3D11ComputeShader> step;
  ComPtr<ID3D11VertexShader> quad;
  ComPtr<ID3D11PixelShader> push;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11BlendState> add;
  ComPtr<ID3D11RasterizerState> both_sides;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> state_writes;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> state;
  ComPtr<ID3D11RenderTargetView> pushes_target;
  ComPtr<ID3D11ShaderResourceView> pushes;
  ComPtr<ID3D11UnorderedAccessView> shown_writes;
  ComPtr<ID3D11ShaderResourceView> shown;  // slope x, slope z, weight, height, with mips
  int latest = 0;  // of `state`
  std::array<int32_t, 2> origin = {};
  bool has_origin = false;
  float waiting = 0.f;  // seconds not stepped yet

  // False: the device refuses a part.
  bool Make(ID3D11Device* device, const Size& wanted) {
    *this = {.size = wanted};
    UINT support = 0;
    if (FAILED(device->CheckFormatSupport(DXGI_FORMAT_R32_FLOAT, &support)) || (support & D3D11_FORMAT_SUPPORT_BLENDABLE) == 0) return false;
    D3D11_BLEND_DESC blend = {};
    blend.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                             .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
    constexpr D3D11_RASTERIZER_DESC BOTH_SIDES = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    constexpr D3D11_BUFFER_DESC CONSTANTS = {.ByteWidth = sizeof(StepConstants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const auto texture = [&](DXGI_FORMAT format, UINT bind, UINT mips) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = wanted.cells, .Height = wanted.cells, .MipLevels = mips, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind | D3D11_BIND_SHADER_RESOURCE,
                                         .MiscFlags = (mips == 1 ? 0u : static_cast<UINT>(D3D11_RESOURCE_MISC_GENERATE_MIPS))};
      ComPtr<ID3D11Texture2D> made;
      device->CreateTexture2D(&desc, nullptr, made.GetAddressOf());
      return made;
    };
    const std::array states = {texture(DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_UNORDERED_ACCESS, 1), texture(DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_UNORDERED_ACCESS, 1)};
    const auto pushes_texture = texture(DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET, 1);
    const auto shown_texture = texture(DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET, 0);
    if (!states[0] || !states[1] || !pushes_texture || !shown_texture) return false;
    for (size_t index = 0; index < 2; ++index) {
      if (FAILED(device->CreateUnorderedAccessView(states[index].Get(), nullptr, state_writes[index].GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(states[index].Get(), nullptr, state[index].GetAddressOf()))) {
        return false;
      }
    }
    return SUCCEEDED(device->CreateComputeShader(__wading_waves_step.data(), __wading_waves_step.size(), nullptr, step.GetAddressOf()))
           && SUCCEEDED(device->CreateVertexShader(__wading_waves_quad.data(), __wading_waves_quad.size(), nullptr, quad.GetAddressOf()))
           && SUCCEEDED(device->CreatePixelShader(__wading_waves_push.data(), __wading_waves_push.size(), nullptr, push.GetAddressOf()))
           && SUCCEEDED(device->CreateBuffer(&CONSTANTS, nullptr, constants.GetAddressOf()))
           && SUCCEEDED(device->CreateBlendState(&blend, add.GetAddressOf()))
           && SUCCEEDED(device->CreateRasterizerState(&BOTH_SIDES, both_sides.GetAddressOf()))
           && SUCCEEDED(device->CreateRenderTargetView(pushes_texture.Get(), nullptr, pushes_target.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(pushes_texture.Get(), nullptr, pushes.GetAddressOf()))
           && SUCCEEDED(device->CreateUnorderedAccessView(shown_texture.Get(), nullptr, shown_writes.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(shown_texture.Get(), nullptr, shown.GetAddressOf()));
  }

  // The window's first cell for an eye at `x`, `z`: anchored to the world, following in whole cells [NV: rtx_water_sim.cpp:560-571].
  [[nodiscard]] std::array<int32_t, 2> OriginAt(double x, double z) const {
    const int32_t half = static_cast<int32_t>(size.cells / 2);
    return {static_cast<int32_t>(std::floor(x / size.metres)) - half, static_cast<int32_t>(std::floor(z / size.metres)) - half};
  }

  // A frame `seconds` long seen from `x`, `z`. `places` (a structured buffer: x and z in cells from OriginAt's, PushOf, 0) drawn by `arguments`
  // (DrawInstancedIndirect's; null: nobody pushes). The caller keeps the bindings of the context and unbinds `shown`.
  void Advance(ID3D11DeviceContext* context, double x, double z, float seconds, ID3D11ShaderResourceView* places, ID3D11Buffer* arguments) {
    const auto window = OriginAt(x, z);
    const auto old_window = (has_origin ? origin : window);
    const bool moved = !has_origin || window != origin;
    origin = window;
    has_origin = true;
    // Fixed steps with a cap: a long frame causes no burst of them.
    waiting += std::clamp(seconds, 0.f, MAX_FRAME_SECONDS);
    UINT steps = static_cast<UINT>(waiting / STEP_SECONDS);
    if (steps >= MAX_STEPS) {
      steps = MAX_STEPS;
      waiting = 0.f;
    } else {
      waiting -= static_cast<float>(steps) * STEP_SECONDS;
    }
    // A frame without a step still takes the pushes and clears the cells the window moved over.
    const bool frozen = steps == 0;
    if (frozen && arguments == nullptr && !moved) return;
    const float cells_a_step = WAVE_SPEED * STEP_SECONDS / size.metres;
    const float keep = (frozen ? 1.f : std::exp(-DECAY_RATE * STEP_SECONDS));
    StepConstants values = {.origin = window, .old_origin = old_window, .centre = {static_cast<float>(x / size.metres), static_cast<float>(z / size.metres)},
                            .size = static_cast<int32_t>(size.cells), .has_pushes = (arguments != nullptr ? 1u : 0u), .advance = (frozen ? 0.f : 1.f),
                            .wave_coefficient = (frozen ? 0.f : std::min(cells_a_step * cells_a_step, MAX_COEFFICIENT)), .velocity_keep = keep, .height_keep = keep,
                            .cell_size = size.metres};
    if (arguments != nullptr) {
      context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
      constexpr std::array<FLOAT, 4> NONE = {};
      const D3D11_VIEWPORT view = {.Width = static_cast<float>(size.cells), .Height = static_cast<float>(size.cells), .MaxDepth = 1.f};
      context->ClearRenderTargetView(pushes_target.Get(), NONE.data());
      context->IASetInputLayout(nullptr);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(quad.Get(), nullptr, 0);
      context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
      context->VSSetShaderResources(0, 1, &places);
      context->HSSetShader(nullptr, nullptr, 0);
      context->DSSetShader(nullptr, nullptr, 0);
      context->GSSetShader(nullptr, nullptr, 0);
      context->RSSetState(both_sides.Get());
      context->RSSetViewports(1, &view);
      context->PSSetShader(push.Get(), nullptr, 0);
      context->OMSetBlendState(add.Get(), nullptr, 0xFFFFFFFFu);
      context->OMSetDepthStencilState(nullptr, 0);
      context->OMSetRenderTargets(1, pushes_target.GetAddressOf(), nullptr);
      context->DrawInstancedIndirect(arguments, 0);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      ID3D11ShaderResourceView* no_view = nullptr;
      context->VSSetShaderResources(0, 1, &no_view);
    }
    context->CSSetShader(step.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    const UINT passes = std::max(steps, 1u);
    for (UINT pass = 0; pass < passes; ++pass) {
      // The first pass alone knows the last window and the pushes, the last one writes the shown picture.
      if (pass > 0) {
        values.old_origin = window;
        values.has_pushes = 0;
      }
      values.write_shown = (pass + 1 == passes ? 1u : 0u);
      context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
      constexpr std::array<ID3D11ShaderResourceView*, 2> NO_VIEWS = {};
      context->CSSetShaderResources(0, 2, NO_VIEWS.data());
      const std::array writes = {state_writes[latest ^ 1].Get(), shown_writes.Get()};
      const std::array reads = {state[latest].Get(), pushes.Get()};
      context->CSSetUnorderedAccessViews(0, 2, writes.data(), nullptr);
      context->CSSetShaderResources(0, 2, reads.data());
      context->Dispatch(size.cells / 16, size.cells / 16, 1);
      latest ^= 1;
    }
    constexpr std::array<ID3D11UnorderedAccessView*, 2> NO_WRITES = {};
    constexpr std::array<ID3D11ShaderResourceView*, 2> NO_VIEWS = {};
    context->CSSetUnorderedAccessViews(0, 2, NO_WRITES.data(), nullptr);
    context->CSSetShaderResources(0, 2, NO_VIEWS.data());
    // Far pixels read the waves' means [NV: RTX Remix's wind waves, mips + SampleGrad]; WaveWorks' library makes such mips, its sample reads level 0.
    context->GenerateMips(shown.Get());
  }

  // The water at rest, at the next frame's window.
  void Rest(ID3D11DeviceContext* context) {
    constexpr std::array<FLOAT, 4> NONE = {};
    context->ClearUnorderedAccessViewFloat(state_writes[latest].Get(), NONE.data());
    context->ClearUnorderedAccessViewFloat(shown_writes.Get(), NONE.data());
    context->GenerateMips(shown.Get());
    has_origin = false;
    waiting = 0.f;
  }
};

// The water's height from straight above, one frame's: 512 x 512 depths, 0 where no water is, else 0.5 at the eye's height, MAP_HEIGHTS metres from 0 to 1.
struct HeightMap {
  ID3D11ShaderResourceView* depths = nullptr;
  std::array<double, 2> corner = {};
  double side = 0.;
  double eye_height = 0.;
};
constexpr UINT MAP_TEXELS = 512;
constexpr double MAP_HEIGHTS = 2000.;  // metres

// This frame's soldiers as their passes left them (soldier_passes.hpp Records and Passes::Side).
struct SoldierViews {
  ID3D11ShaderResourceView* records = nullptr;
  ID3D11ShaderResourceView* blocks = nullptr;
  ID3D11ShaderResourceView* states = nullptr;
  UINT block_count = 0;
  float time_step = 0.f;  // the game's time since the last frame
};

// wading_waves_who.cs `Who`.
struct WhoConstants {
  std::array<float, 2> map_corner = {};
  float map_side = 0.f;
  float map_eye = 0.f;
  std::array<int32_t, 2> window = {};
  float metres_a_cell = 0.f;
  float push_a_metre = 0.f;
  uint32_t phase = 0;
  float time_step = 0.f;
  float map_heights = static_cast<float>(MAP_HEIGHTS);
  uint32_t most_pushes = 0;
};
static_assert(sizeof(WhoConstants) == 48);

// Who pushes the water in a frame, for Field::Advance, and how many they were, a few frames later.
struct Pushers {
  static constexpr UINT CELLS = 262144;       // wading_waves_who.cs WHO_CELLS
  static constexpr UINT MOST_PUSHES = 65536;  // a push past them is only counted; its quad reads zeros and adds nothing
  static constexpr size_t READBACKS = 4;
  ComPtr<ID3D11ComputeShader> who;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11UnorderedAccessView> cells_writes;
  ComPtr<ID3D11ShaderResourceView> places;
  ComPtr<ID3D11UnorderedAccessView> places_writes;
  ComPtr<ID3D11Buffer> arguments;
  ComPtr<ID3D11UnorderedAccessView> arguments_writes;
  std::array<ComPtr<ID3D11Buffer>, READBACKS> counts;
  size_t copied = 0;  // counts asked for, and read: a ring's two ends
  size_t read = 0;

  // False: the device refuses a part.
  bool Make(ID3D11Device* device) {
    *this = {};
    constexpr D3D11_BUFFER_DESC CONSTANTS = {.ByteWidth = sizeof(WhoConstants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    constexpr D3D11_BUFFER_DESC CELL_WORDS = {.ByteWidth = CELLS * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    constexpr D3D11_UNORDERED_ACCESS_VIEW_DESC CELLS_VIEW = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = CELLS}};
    constexpr D3D11_BUFFER_DESC PLACES = {.ByteWidth = MOST_PUSHES * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE,
                                          .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 16};
    constexpr D3D11_BUFFER_DESC ARGUMENTS = {.ByteWidth = sizeof(D3D11_DRAW_INSTANCED_INDIRECT_ARGS), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                             .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    constexpr D3D11_UNORDERED_ACCESS_VIEW_DESC ARGUMENTS_VIEW = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                                 .Buffer = {.NumElements = sizeof(D3D11_DRAW_INSTANCED_INDIRECT_ARGS) / 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
    constexpr D3D11_BUFFER_DESC READBACK = {.ByteWidth = ARGUMENTS.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> cells;
    ComPtr<ID3D11Buffer> made_places;
    for (auto& count : counts) {
      if (FAILED(device->CreateBuffer(&READBACK, nullptr, count.GetAddressOf()))) return false;
    }
    return SUCCEEDED(device->CreateComputeShader(__wading_waves_who.data(), __wading_waves_who.size(), nullptr, who.GetAddressOf()))
           && SUCCEEDED(device->CreateBuffer(&CONSTANTS, nullptr, constants.GetAddressOf()))
           && SUCCEEDED(device->CreateBuffer(&CELL_WORDS, nullptr, cells.GetAddressOf()))
           && SUCCEEDED(device->CreateUnorderedAccessView(cells.Get(), &CELLS_VIEW, cells_writes.GetAddressOf()))
           && SUCCEEDED(device->CreateBuffer(&PLACES, nullptr, made_places.GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(made_places.Get(), nullptr, places.GetAddressOf()))
           && SUCCEEDED(device->CreateUnorderedAccessView(made_places.Get(), nullptr, places_writes.GetAddressOf()))
           && SUCCEEDED(device->CreateBuffer(&ARGUMENTS, nullptr, arguments.GetAddressOf()))
           && SUCCEEDED(device->CreateUnorderedAccessView(arguments.Get(), &ARGUMENTS_VIEW, arguments_writes.GetAddressOf()));
  }

  // The soldiers who push in this frame into `places` and `arguments`, `window` the field's first cell in it, `map` LAST frame's. The caller
  // keeps the compute bindings.
  void Find(ID3D11DeviceContext* context, const Size& size, const std::array<int32_t, 2>& window, const HeightMap& map, const SoldierViews& soldiers) {
    constexpr D3D11_DRAW_INSTANCED_INDIRECT_ARGS NOBODY = {.VertexCountPerInstance = 6};
    constexpr std::array<UINT, 4> NO_RECORD = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
    constexpr UINT MAP_SLOT = 13;
    context->UpdateSubresource(arguments.Get(), 0, nullptr, &NOBODY, 0, 0);
    context->ClearUnorderedAccessViewUint(cells_writes.Get(), NO_RECORD.data());
    WhoConstants values = {.map_corner = {static_cast<float>(map.corner[0]), static_cast<float>(map.corner[1])}, .map_side = static_cast<float>(map.side),
                           .map_eye = static_cast<float>(map.eye_height), .window = window, .metres_a_cell = size.metres, .push_a_metre = PushOf(1.f, size),
                           .time_step = soldiers.time_step, .most_pushes = MOST_PUSHES};
    const std::array<ID3D11ShaderResourceView*, 5> views = {soldiers.records, soldiers.blocks, nullptr, nullptr, soldiers.states};
    const std::array writes = {cells_writes.Get(), places_writes.Get(), arguments_writes.Get()};
    context->CSSetShader(who.Get(), nullptr, 0);
    context->CSSetConstantBuffers(1, 1, constants.GetAddressOf());
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    context->CSSetShaderResources(MAP_SLOT, 1, &map.depths);
    context->CSSetUnorderedAccessViews(0, static_cast<UINT>(writes.size()), writes.data(), nullptr);
    for (uint32_t phase = 0; phase < 2; ++phase) {  // WHO_FIRST, WHO_PUSH
      values.phase = phase;
      context->UpdateSubresource(constants.Get(), 0, nullptr, &values, 0, 0);
      context->Dispatch(soldiers.block_count, 1, 1);
    }
    constexpr std::array<ID3D11UnorderedAccessView*, writes.size()> NO_WRITES = {};
    constexpr std::array<ID3D11ShaderResourceView*, views.size()> NO_VIEWS = {};
    context->CSSetUnorderedAccessViews(0, static_cast<UINT>(NO_WRITES.size()), NO_WRITES.data(), nullptr);
    context->CSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
    context->CSSetShaderResources(MAP_SLOT, 1, NO_VIEWS.data());
    // A full ring (the card more than READBACKS frames behind): this frame's count is not asked for.
    if (copied - read < READBACKS) {
      context->CopyResource(counts.at(copied % READBACKS).Get(), arguments.Get());
      ++copied;
    }
  }

  // The oldest count not read yet, if the card is done with it: no wait.
  std::optional<UINT> TakeCount(ID3D11DeviceContext* context) {
    if (read == copied) return std::nullopt;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    auto* const count = counts.at(read % READBACKS).Get();
    if (FAILED(context->Map(count, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) return std::nullopt;
    const UINT pushed = static_cast<const D3D11_DRAW_INSTANCED_INDIRECT_ARGS*>(mapped.pData)->InstanceCount;
    context->Unmap(count, 0);
    ++read;
    return pushed;
  }
};

}  // namespace twattila::wading_waves

#endif  // SRC_GAMES_TWATTILA_WADING_WAVES_HPP_
