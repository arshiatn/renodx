/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <shared_mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../talesofarise_dlss/native_state.hpp"

// The game's post-processing at the display's size after an upscaler that ran before it (DLSS Programming Guide 310.9.16
// 3.1 "as close to the start of post processing as possible", 3.1.1: every post effect has to take the larger size). The
// game's targets have the render size: from the upscaler's place on, a pass reads and writes "twins" in their place, the same
// textures at the display's size. A pass that draws into a twin does so instead of its draw into the game's target.
// [OURS OP-251: the swap at the D3D11 call; the engines NVIDIA documents make their targets in the right size, and Skyrim
// Community Shaders' PerfMode (open-shaders c852424) swaps entries of its game's own target table, which these games don't
// offer.]
// One set a game, on its immediate context, on the thread that draws; Declare and Forget on any thread.
namespace twattila::display_twins {

using Microsoft::WRL::ComPtr;

// What a component of a pass's constants holds: STEP a step of texels in uv (smaller at the display's size), PIXELS a size
// in whole pixels.
enum class Scale : uint32_t {
  KEEP = 0,
  STEP = 1,
  PIXELS = 2,
};

struct Constant {
  bool vertex = false;  // the vertex stage's buffer, else the pixel (or compute) stage's
  uint32_t slot = 0;
  uint32_t row = 0;
  std::array<Scale, 4> components = {};
};

// A pass the game's file knows, by its pixel (or compute) shader, or by its vertex shader for the constants of that alone.
struct Pass {
  uint32_t shader = 0;
  bool own_hook = false;          // the game's file draws or skips it itself
  bool covers = true;             // writes every pixel of its target (where it doesn't blend)
  uint32_t guides = 0;            // bits: the pixel stage's t slots with depth or motion (rule 7: stretched, nearest)
  uint32_t vertex_guides = 0;     // the vertex stage's
  bool sprites_per_pixel = false; // draws two triangles for each texel of its target
  bool own_size = false;          // its target has a size of its own, even where that is the render size over 2 to 8 (an atlas)
  std::span<const Constant> constants;
};

// What a shader declares (its dcl_ lines): CryEngine leaves old bindings in place, so what is bound says nothing.
struct Declared {
  std::bitset<D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> inputs;
  std::bitset<D3D11_PS_CS_UAV_REGISTER_COUNT> outputs;  // unordered access
  std::array<uint32_t, D3D11_COMMONSHADER_CONSTANT_BUFFER_HW_SLOT_COUNT> constant_rows = {};
};

// The private shaders (display_twins_*.hlsli, compiled in the game's folder).
struct Shaders {
  std::span<const uint8_t> full_screen;  // vertex: 3 vertices, no inputs
  std::span<const uint8_t> copy;         // pixel: display_twins_copy.hlsli
  std::span<const uint8_t> depth;        // pixel: the same into SV_Depth
  std::span<const uint8_t> constants;    // compute: display_twins_constants.hlsli
};

struct Size {
  UINT width = 0;
  UINT height = 0;

  bool operator==(const Size&) const = default;
};

namespace internal {

// Must match copy_settings (b0) in display_twins_copy.hlsli.
struct CopySettings {
  std::array<float, 2> source_origin = {};
  std::array<float, 2> source_size = {};
  std::array<float, 2> target_origin = {};
  std::array<float, 2> target_size = {};
  uint32_t linear = 0;
  uint32_t finite = 0;
  std::array<uint32_t, 2> padding = {};
};
static_assert(sizeof(CopySettings) == 48);

constexpr uint32_t MAX_ROWS = 256;
constexpr uint32_t MAX_EDITS = 4;

// Must match edit_settings (b1) in display_twins_constants.hlsli.
struct EditSettings {
  std::array<std::array<uint32_t, 4>, MAX_EDITS> rows = {};  // x: the row
  std::array<std::array<uint32_t, 4>, MAX_EDITS> components = {};
  std::array<float, 2> step = {};
  std::array<float, 2> pixels = {};
  std::array<float, 2> game_size = {};
  std::array<float, 2> texel = {};
};
static_assert(sizeof(EditSettings) == 160);

// A texture and its views by format. `read_only`: the upscaler's output.
struct Picture {
  ComPtr<ID3D11Texture2D> texture;
  D3D11_TEXTURE2D_DESC desc = {};
  bool read_only = false;
  std::unordered_map<DXGI_FORMAT, ComPtr<ID3D11ShaderResourceView>> srvs;
  std::unordered_map<DXGI_FORMAT, ComPtr<ID3D11RenderTargetView>> rtvs;
  std::unordered_map<DXGI_FORMAT, ComPtr<ID3D11UnorderedAccessView>> uavs;
};

// A game texture that has or had a twin. Its key is the texture's address, never followed: a new texture at an old address
// is told by its description, or takes the twin over where that fits it too.
struct Entry {
  std::shared_ptr<Picture> own;    // the twin
  std::shared_ptr<Picture> holds;  // what holds this frame's picture of it: the twin, the upscaler's output, or another's
  bool guide = false;
  uint64_t used = 0;
};

constexpr uint64_t KEPT_FRAMES = 120;  // an unused twin's

inline bool IsTypeless(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_R32G32_TYPELESS:
    case DXGI_FORMAT_R16G16_TYPELESS:
    case DXGI_FORMAT_R8G8_TYPELESS:
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_R8_TYPELESS:            return true;
    default:                                 return false;
  }
}

struct DeclaredShaders {
  std::shared_mutex mutex;
  std::unordered_map<uint64_t, Declared> shaders;  // by the pipeline's handle (D3D11: the game's shader)
};
static DeclaredShaders declared;

}  // namespace internal

// The declarations of a compiled shader (DXBC, shader model 4 and 5).
inline Declared ReadDeclarations(std::span<const uint8_t> code) {
  Declared result;
  const auto word = [&](size_t offset) {
    uint32_t value = 0;
    if (offset + sizeof(value) <= code.size()) std::memcpy(&value, code.data() + offset, sizeof(value));
    return value;
  };
  constexpr uint32_t DXBC = 0x43425844;
  constexpr uint32_t SHEX = 0x58454853;
  constexpr uint32_t SHDR = 0x52444853;
  if (word(0) != DXBC) return result;
  const uint32_t chunk_count = word(28);
  for (uint32_t chunk = 0; chunk < chunk_count; ++chunk) {
    const size_t start = word(32 + (size_t{chunk} * 4));
    if (const uint32_t kind = word(start); start == 0 || (kind != SHEX && kind != SHDR)) continue;
    const size_t end = std::min<size_t>(code.size(), start + 8 + (size_t{word(start + 12)} * 4));
    for (size_t at = start + 16; at + 4 <= end;) {
      const uint32_t token = word(at);
      const uint32_t opcode = token & 0x7FFu;
      constexpr uint32_t CUSTOM_DATA = 53;
      const uint32_t length = (opcode == CUSTOM_DATA) ? word(at + 4) : ((token >> 24) & 0x7Fu);
      if (length == 0) break;
      const uint32_t index = word(at + 8);
      switch (opcode) {
        case 88:   // dcl_resource
        case 161:  // dcl_resource_raw
        case 162:  // dcl_resource_structured
          if (index < result.inputs.size()) result.inputs.set(index);
          break;
        case 89:  // dcl_constantbuffer
          if (index < result.constant_rows.size()) result.constant_rows[index] = word(at + 12);
          break;
        case 156:  // dcl_uav_typed
        case 157:  // dcl_uav_raw
        case 158:  // dcl_uav_structured
          if (index < result.outputs.size()) result.outputs.set(index);
          break;
        default:
          break;
      }
      at += size_t{length} * 4;
    }
  }
  return result;
}

inline void Declare(uint64_t pipeline, std::span<const uint8_t> code) {
  const Declared value = ReadDeclarations(code);
  const std::unique_lock lock(internal::declared.mutex);
  internal::declared.shaders.insert_or_assign(pipeline, value);
}

inline Declared DeclaredBy(uint64_t pipeline) {
  if (pipeline == 0) return {};
  const std::shared_lock lock(internal::declared.mutex);
  const auto entry = internal::declared.shaders.find(pipeline);
  return (entry == internal::declared.shaders.end()) ? Declared{} : entry->second;
}

inline void OnInitPipeline(reshade::api::device*, reshade::api::pipeline_layout, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    switch (subobject.type) {
      case reshade::api::pipeline_subobject_type::vertex_shader:
      case reshade::api::pipeline_subobject_type::pixel_shader:
      case reshade::api::pipeline_subobject_type::compute_shader:
        if (const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data); desc != nullptr && desc->code_size != 0) {
          Declare(pipeline.handle, {static_cast<const uint8_t*>(desc->code), desc->code_size});
        }
        break;
      default:
        break;
    }
  }
}

inline void OnDestroyPipeline(reshade::api::device*, reshade::api::pipeline pipeline) {
  const std::unique_lock lock(internal::declared.mutex);
  internal::declared.shaders.erase(pipeline.handle);
}

// A command as it is about to run.
struct Command {
  uint32_t shader = 0;  // the pixel (or compute) shader's hash
  Declared vertex;
  Declared pixel;  // or the compute shader's
  bool compute = false;
  uint32_t* vertex_count = nullptr;           // of a draw without indices
  std::array<uint32_t*, 3> groups = {};       // of a dispatch
  const Pass* pass = nullptr;                 // null: not known
  uint32_t vertex_shader = 0;                  // its hash, where the add-on asked for it
  std::span<const Constant> vertex_constants;  // the bound vertex shader's own line
};

class Twins {
 public:
  // The game's own texture for a bound one (RenoDX's clone of it), and the one in use for the game's.
  using Lookup = ID3D11Resource* (*)(ID3D11Resource* resource);

  // Sizes and device of the coming frames; false: the shaders could not be made. A change drops every twin.
  bool Begin(ID3D11Device* device, const Shaders& shaders, Size render, Size display, Lookup original, Lookup current) {
    original_ = original;
    current_ = current;
    if (device == device_.Get() && render == render_ && display == display_) return !failed_;
    *this = {};
    original_ = original;
    current_ = current;
    device_ = device;
    render_ = render;
    display_ = display;
    const D3D11_SAMPLER_DESC sampler = {
        .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
        .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
        .ComparisonFunc = D3D11_COMPARISON_NEVER,
        .MaxLOD = D3D11_FLOAT32_MAX,
    };
    const D3D11_DEPTH_STENCIL_DESC depth_write = {
        .DepthEnable = TRUE,
        .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL,
        .DepthFunc = D3D11_COMPARISON_ALWAYS,
    };
    const auto buffer = [&](UINT bytes, UINT bind, UINT misc, ComPtr<ID3D11Buffer>* made) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = misc};
      return SUCCEEDED(device->CreateBuffer(&desc, nullptr, made->ReleaseAndGetAddressOf()));
    };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC raw = {
        .Format = DXGI_FORMAT_R32_TYPELESS,
        .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
        .Buffer = {.NumElements = internal::MAX_ROWS * 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
    };
    failed_ = !(SUCCEEDED(device->CreateVertexShader(shaders.full_screen.data(), shaders.full_screen.size(), nullptr, full_screen_.GetAddressOf()))
                && SUCCEEDED(device->CreatePixelShader(shaders.copy.data(), shaders.copy.size(), nullptr, copy_.GetAddressOf()))
                && SUCCEEDED(device->CreatePixelShader(shaders.depth.data(), shaders.depth.size(), nullptr, depth_.GetAddressOf()))
                && SUCCEEDED(device->CreateComputeShader(shaders.constants.data(), shaders.constants.size(), nullptr, scale_constants_.GetAddressOf()))
                && SUCCEEDED(device->CreateSamplerState(&sampler, sampler_.GetAddressOf()))
                && SUCCEEDED(device->CreateDepthStencilState(&depth_write, depth_write_.GetAddressOf()))
                && buffer(sizeof(internal::CopySettings), D3D11_BIND_CONSTANT_BUFFER, 0, &copy_settings_)
                && buffer(sizeof(internal::EditSettings), D3D11_BIND_CONSTANT_BUFFER, 0, &edit_settings_)
                && buffer(internal::MAX_ROWS * 16, D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, &edited_)
                && SUCCEEDED(device->CreateUnorderedAccessView(edited_.Get(), &raw, edited_view_.GetAddressOf()))
                && std::ranges::all_of(constants_, [&](auto& made) { return buffer(internal::MAX_ROWS * 16, D3D11_BIND_CONSTANT_BUFFER, 0, &made); })
                && talesofarise::dlss::MakeContextState(device, &private_state_));
    if (failed_) renodx::utils::log::w("[Display twins] The private shaders could not be made: the upscaler stays without them.");
    return !failed_;
  }

  // A new frame: no twin holds a picture. Twins unused for long go.
  void End() {
    open_ = false;
    ++frame_;
    std::erase_if(entries_, [&](const auto& item) { return item.second.used + internal::KEPT_FRAMES < frame_; });
    std::erase_if(guides_, [&](const auto& item) { return item.second.frame + internal::KEPT_FRAMES < frame_; });
    for (auto& [resource, entry] : entries_) {
      entry.holds.reset();
      entry.guide = false;
    }
  }

  // From here on `resources` (the game's) hold `output` (the display's size). `learn`: the frame stays the game's own, only
  // the twins are made; a frame with the upscaler comes after one that learnt (Learnt). `writable`: `output` is a copy of the
  // game's file, which passes may add to.
  void Open(std::span<ID3D11Resource* const> resources, ID3D11Texture2D* output, bool learn, bool writable = false) {
    open_ = true;
    learning_ = learn;
    if (output_ == nullptr || output_->texture.Get() != output || output_->read_only == writable) {
      output_ = std::make_shared<internal::Picture>(internal::Picture{.texture = output, .read_only = !writable});
      if (output != nullptr) output->GetDesc(&output_->desc);
    }
    for (ID3D11Resource* resource : resources) {
      if (resource == nullptr) continue;
      auto& entry = entries_[resource];
      entry.holds = output_;
      entry.used = frame_;
    }
    learnt_ = learnt_ || (learn && !failed_);
  }

  // A pass of the add-on's own hook reads this game target after the place: from its next clear on it has a twin (rule 2b), for the
  // passes that draw into it too.
  void SetRead(ID3D11Resource* resource) {
    if (resource != nullptr) entries_[resource].used = frame_;
  }

  // Depth or motion for passes after the place, whatever the table says of them (the game's texture).
  void SetGuide(ID3D11Resource* resource) {
    if (resource == nullptr) return;
    auto& entry = entries_[resource];
    entry.guide = true;
    entry.used = frame_;
  }

  // `target`, which a skipped pass would have written, holds what `source` holds (at 100 %: the game's own texture).
  void Alias(ID3D11Resource* target, ID3D11Resource* source) {
    if (target == nullptr || source == nullptr) return;
    ID3D11Resource* const game_source = original_(source);
    std::shared_ptr<internal::Picture> holds;
    if (const auto found = entries_.find(game_source); found != entries_.end()) holds = found->second.holds;
    if (holds == nullptr) {
      if (Scaled()) return;
      ComPtr<ID3D11Texture2D> texture;
      if (FAILED(current_(game_source)->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) return;
      holds = std::make_shared<internal::Picture>(internal::Picture{.texture = texture});
      texture->GetDesc(&holds->desc);
    }
    auto& entry = entries_[original_(target)];
    entry.holds = std::move(holds);
    entry.used = frame_;
  }

  [[nodiscard]] bool IsOpen() const { return open_; }
  [[nodiscard]] bool Learning() const { return open_ && learning_; }
  [[nodiscard]] bool Learnt() const { return learnt_ && !failed_; }
  [[nodiscard]] bool Scaled() const { return render_ != display_; }
  [[nodiscard]] Size Display() const { return display_; }

  // Whether `texture` is one of ours (what Swap bound), not a game's.
  [[nodiscard]] bool Owns(const ID3D11Resource* texture) const {
    return std::ranges::any_of(entries_, [&](const auto& item) {
      const auto& [resource, entry] = item;
      return entry.holds != nullptr && entry.holds->texture.Get() == texture && entry.holds->texture.Get() != current_(resource);
    });
  }

  // The view of what holds `view`'s picture, in its format where that fits; null: no twin.
  ComPtr<ID3D11ShaderResourceView> Follow(ID3D11ShaderResourceView* view) {
    if (view == nullptr) return nullptr;
    ComPtr<ID3D11Resource> resource;
    view->GetResource(resource.GetAddressOf());
    const auto found = entries_.find(original_(resource.Get()));
    if (found == entries_.end() || found->second.holds == nullptr) return nullptr;
    D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
    view->GetDesc(&desc);
    return Input(found->second.holds.get(), desc.Format);
  }

  // Swaps what the command reads and writes for the twins; true: call Restore after it. `context` as the game left it.
  bool Swap(ID3D11DeviceContext1* context, const Command& command) {
    if (!open_ || failed_ || (command.pass != nullptr && command.pass->own_hook)) return false;
    // What it reads.
    struct InputSwap {
      bool vertex;
      UINT slot;
      ComPtr<ID3D11ShaderResourceView> game;
      ComPtr<ID3D11ShaderResourceView> twin;
    };
    struct GuideSwap {
      size_t input;
      ID3D11Resource* key;
      ComPtr<ID3D11Texture2D> texture;
    };
    std::vector<InputSwap> inputs;
    std::vector<GuideSwap> guides;
    bool reads_twin = false;
    std::string slots;
    const auto look = [&](bool vertex, const Declared& shader) {
      for (UINT slot = 0; slot < shader.inputs.size(); ++slot) {
        if (!shader.inputs.test(slot)) continue;
        ComPtr<ID3D11ShaderResourceView> view;
        GetInput(context, vertex, command.compute, slot, view.GetAddressOf());
        if (view == nullptr) continue;
        ComPtr<ID3D11Resource> resource;
        view->GetResource(resource.GetAddressOf());
        ID3D11Resource* const key = original_(resource.Get());
        const auto found = entries_.find(key);
        const bool has_entry = found != entries_.end();
        if (has_entry && found->second.holds != nullptr) {
          D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
          view->GetDesc(&desc);
          inputs.push_back({.vertex = vertex, .slot = slot, .game = view, .twin = Input(found->second.holds.get(), desc.Format)});
          found->second.used = frame_;
          reads_twin = true;
          slots += (vertex ? " vertex t" : " t") + std::to_string(slot);
          continue;
        }
        const bool named = command.pass != nullptr && slot < 32 && (((vertex ? command.pass->vertex_guides : command.pass->guides) >> slot) & 1u) != 0;
        if (!Scaled() || !(named || (has_entry && found->second.guide))) continue;
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(resource.As(&texture))) continue;
        D3D11_TEXTURE2D_DESC desc = {};
        texture->GetDesc(&desc);
        if (Size{desc.Width, desc.Height} != render_ || desc.SampleDesc.Count != 1) continue;
        inputs.push_back({.vertex = vertex, .slot = slot, .game = view});
        guides.push_back({.input = inputs.size() - 1, .key = key, .texture = texture});
      }
    };
    if (!command.compute) look(true, command.vertex);
    look(false, command.pixel);

    // What it writes.
    struct Output {
      ComPtr<ID3D11View> game;
      ComPtr<ID3D11Texture2D> texture;
      D3D11_TEXTURE2D_DESC desc = {};
      DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
      ID3D11Resource* key = nullptr;
      UINT divisor = 0;
      std::shared_ptr<internal::Picture> twin;
    };
    std::array<Output, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> outputs;
    Saved saved = {.compute = command.compute};
    if (command.compute) {
      for (UINT slot = 0; slot < outputs.size(); ++slot) {
        if (!command.pixel.outputs.test(slot)) continue;
        ComPtr<ID3D11UnorderedAccessView> view;
        context->CSGetUnorderedAccessViews(slot, 1, view.GetAddressOf());
        if (view == nullptr) continue;
        D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {};
        view->GetDesc(&desc);
        if (desc.ViewDimension != D3D11_UAV_DIMENSION_TEXTURE2D) continue;
        outputs[slot].format = desc.Format;
        outputs[slot].game = view;
        saved.uavs[slot] = view;
      }
    } else {
      std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
      context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), saved.depth.GetAddressOf());
      for (UINT slot = 0; slot < targets.size(); ++slot) {
        saved.targets[slot].Attach(targets[slot]);
        if (targets[slot] == nullptr) continue;
        D3D11_RENDER_TARGET_VIEW_DESC desc = {};
        targets[slot]->GetDesc(&desc);
        if (desc.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D || desc.Texture2D.MipSlice != 0) continue;
        outputs[slot].format = desc.Format;
        outputs[slot].game = saved.targets[slot];
      }
    }
    bool writes_twin = false;
    for (Output& output : outputs) {
      if (output.game == nullptr) continue;
      ComPtr<ID3D11Resource> resource;
      output.game->GetResource(resource.GetAddressOf());
      if (FAILED(resource.As(&output.texture))) continue;
      output.texture->GetDesc(&output.desc);
      output.key = original_(resource.Get());
      output.divisor = Divisor(output.desc);
      if (command.pass != nullptr && command.pass->own_size && output.divisor != 1) output.divisor = 0;
      const auto found = entries_.find(output.key);
      writes_twin = writes_twin || (found != entries_.end() && found->second.holds != nullptr);
    }
    if (!reads_twin && !writes_twin) return false;
    if (command.pass == nullptr && !learning_ && logged_.insert(command.shader).second) {
      renodx::utils::log::i("[Display twins] A pass the table doesn't know follows the upscaler's result by its sizes alone: shader ",
                            renodx::utils::log::AsHex(command.shader), ", twins at", (slots.empty() ? " none (its target has one)" : slots));
    }

    // Its targets' twins (rules 2, 3, 10).
    ComPtr<ID3D11BlendState> blend;
    std::array<float, 4> blend_factor = {};
    UINT sample_mask = 0;
    context->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
    D3D11_BLEND_DESC blend_desc = {.RenderTarget = {{.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL}}};
    if (blend != nullptr) blend->GetDesc(&blend_desc);
    Size target_size = {};
    Size game_size = {};
    for (UINT slot = 0; slot < outputs.size(); ++slot) {
      Output& output = outputs[slot];
      if (output.texture == nullptr || output.divisor == 0) continue;
      const auto& rule = blend_desc.RenderTarget[blend_desc.IndependentBlendEnable != 0 ? slot : 0];
      const bool replaces = command.pass != nullptr && command.pass->covers
                            && (command.compute || (rule.BlendEnable == 0 && rule.RenderTargetWriteMask == D3D11_COLOR_WRITE_ENABLE_ALL));
      auto& entry = entries_[output.key];
      entry.used = frame_;
      if (entry.holds == nullptr || entry.holds->read_only) {
        if (!Scaled() && (replaces || entry.holds == nullptr)) {
          entry.holds.reset();
          continue;
        }
        const std::shared_ptr<internal::Picture> before = entry.holds;
        if (!EnsureTwin(&entry, output.desc, output.desc.Format)) return Fail();
        if (!replaces && !learning_) {
          // It adds to what is there: the upscaler's output, or the game's target, which a clear left before it was known here.
          if (before != nullptr) {
            Draw(context, Input(before.get(), output.format).Get(), {before->desc.Width, before->desc.Height}, entry.own.get(), output.format);
          } else {
            Draw(context, GameInput(output.texture.Get(), output.format).Get(), {output.desc.Width, output.desc.Height}, entry.own.get(), output.format, true);
          }
        }
        entry.holds = entry.own;
      }
      output.twin = entry.holds;
      target_size = {output.twin->desc.Width, output.twin->desc.Height};
      game_size = {output.desc.Width, output.desc.Height};
    }
    const bool target_swapped = target_size != Size{};
    // Depth and motion: once a frame (rule 7).
    for (const GuideSwap& guide : guides) {
      D3D11_TEXTURE2D_DESC desc = {};
      guide.texture->GetDesc(&desc);
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
      inputs[guide.input].game->GetDesc(&view_desc);
      auto& twin = guides_[guide.key];
      if (!EnsurePicture(&twin.picture, desc, view_desc.Format)) return Fail();
      if (twin.frame != frame_) {
        if (!learning_) Draw(context, inputs[guide.input].game.Get(), render_, twin.picture.get(), view_desc.Format);
        twin.frame = frame_;
      }
      inputs[guide.input].twin = Input(twin.picture.get(), view_desc.Format);
    }
    if (learning_) return false;
    // A depth view the draw doesn't test against goes (rule 5): Direct3D drops a draw whose depth view is smaller than its target.
    ComPtr<ID3D11DepthStencilView> depth_twin;
    if (target_swapped && Scaled() && saved.depth != nullptr) {
      ComPtr<ID3D11DepthStencilState> depth_state;
      UINT stencil = 0;
      context->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil);
      D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE};
      if (depth_state != nullptr) depth_state->GetDesc(&desc);
      if (desc.DepthEnable != 0 || desc.StencilEnable != 0) depth_twin = StretchDepth(context, saved.depth.Get());
      // The twin holds no stencil, and not every depth can be read.
      if ((desc.StencilEnable != 0 || (desc.DepthEnable != 0 && depth_twin == nullptr)) && logged_depth_.insert(command.shader).second) {
        renodx::utils::log::w("[Display twins] A pass draws without its ", (desc.StencilEnable != 0 ? "stencil" : "depth"), " test: shader ",
                              renodx::utils::log::AsHex(command.shader));
      }
    }
    // Its constants (rule 6).
    if (!target_swapped) {
      game_size = render_;
      target_size = display_;
    }
    const float ratio_x = static_cast<float>(game_size.width) / static_cast<float>(target_size.width);
    const float ratio_y = static_cast<float>(game_size.height) / static_cast<float>(target_size.height);
    if (Scaled()) {
      std::vector<Constant> constants(command.vertex_constants.begin(), command.vertex_constants.end());
      if (command.pass != nullptr) constants.insert(constants.end(), command.pass->constants.begin(), command.pass->constants.end());
      while (!constants.empty() && saved.buffer_count < saved.buffers.size()) {
        const Constant first = constants.front();
        const auto same = std::ranges::partition(constants, [&](const Constant& constant) { return constant.vertex != first.vertex || constant.slot != first.slot; });
        ScaleConstants(context, command, {same.begin(), same.end()}, game_size, target_size, &saved);
        constants.erase(same.begin(), constants.end());
      }
    }

    // Everything is made: bind.
    if (target_swapped) {
      if (command.compute) {
        for (UINT slot = 0; slot < outputs.size(); ++slot) {
          if (outputs[slot].twin == nullptr) continue;
          saved.swapped_uavs |= 1u << slot;
          const auto twin = OutputView(outputs[slot].twin.get(), outputs[slot].format);
          context->CSSetUnorderedAccessViews(slot, 1, twin.GetAddressOf(), nullptr);
        }
        for (size_t axis = 0; axis < 2; ++axis) {
          if (command.groups[axis] == nullptr) continue;
          const float ratio = (axis == 0) ? ratio_x : ratio_y;
          *command.groups[axis] = static_cast<uint32_t>(std::ceil((static_cast<float>(*command.groups[axis]) / ratio) - 1e-3f));
        }
      } else {
        std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
        for (UINT slot = 0; slot < outputs.size(); ++slot) {
          targets[slot] = (outputs[slot].twin != nullptr) ? Target(outputs[slot].twin.get(), outputs[slot].format) : saved.targets[slot].Get();
        }
        saved.targets_swapped = true;
        context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), (Scaled() ? depth_twin.Get() : saved.depth.Get()));
        if (Scaled()) ScaleViewports(context, {1.f / ratio_x, 1.f / ratio_y}, &saved);
        if (command.pass != nullptr && command.pass->sprites_per_pixel && command.vertex_count != nullptr) {
          *command.vertex_count = 6 * target_size.width * target_size.height;
        }
      }
    }
    for (UINT index = 0; index < saved.buffer_count; ++index) {
      const auto& buffer = saved.buffers[index];
      ID3D11Buffer* ours = constants_[index].Get();
      if (buffer.vertex) {
        context->VSSetConstantBuffers(buffer.slot, 1, &ours);
      } else if (command.compute) {
        context->CSSetConstantBuffers(buffer.slot, 1, &ours);
      } else {
        context->PSSetConstantBuffers(buffer.slot, 1, &ours);
      }
    }
    for (InputSwap& input : inputs) {
      if (input.twin == nullptr) continue;
      SetInput(context, input.vertex, command.compute, input.slot, input.twin.Get());
      saved.inputs.push_back({.vertex = input.vertex, .slot = input.slot, .view = std::move(input.game)});
    }
    saved_ = std::move(saved);
    return true;
  }

  // What Swap changed, as the game had it.
  void Restore(ID3D11DeviceContext1* context) {
    for (const auto& input : saved_.inputs) SetInput(context, input.vertex, saved_.compute, input.slot, input.view.Get());
    for (UINT index = 0; index < saved_.buffer_count; ++index) {
      const auto& buffer = saved_.buffers[index];
      BindConstants(context, buffer.vertex ? Stage::VERTEX : (saved_.compute ? Stage::COMPUTE : Stage::PIXEL), buffer.slot, buffer.game);
    }
    for (UINT slot = 0; slot < saved_.uavs.size(); ++slot) {
      if ((saved_.swapped_uavs & (1u << slot)) != 0) context->CSSetUnorderedAccessViews(slot, 1, saved_.uavs[slot].GetAddressOf(), nullptr);
    }
    if (saved_.targets_swapped) {
      std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
      for (UINT slot = 0; slot < targets.size(); ++slot) targets[slot] = saved_.targets[slot].Get();
      context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), saved_.depth.Get());
    }
    if (saved_.viewports_scaled) {
      context->RSSetViewports(saved_.viewport_count, saved_.viewports.data());
      context->RSSetScissorRects(saved_.scissor_count, saved_.scissors.data());
    }
    saved_ = {};
  }

  // A clear of a game target after the place clears its twin too (rule 2b); the game's own goes on.
  void OnClear(ID3D11DeviceContext1* context, ID3D11RenderTargetView* view, const float* color, std::span<const D3D11_RECT> rects) {
    if (!open_ || failed_ || view == nullptr) return;
    ComPtr<ID3D11Resource> resource;
    view->GetResource(resource.GetAddressOf());
    const auto found = entries_.find(original_(resource.Get()));
    if (found == entries_.end()) return;
    auto& entry = found->second;
    if (!Scaled()) {
      if (rects.empty()) entry.holds.reset();
      return;
    }
    ComPtr<ID3D11Texture2D> texture;
    if (entry.guide || FAILED(current_(original_(resource.Get()))->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf())))) return;
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    if (Divisor(desc) == 0 || (!rects.empty() && entry.holds == nullptr)) return;
    if (entry.holds == nullptr || entry.holds->read_only) {
      const std::shared_ptr<internal::Picture> before = entry.holds;
      if (!EnsureTwin(&entry, desc, desc.Format)) {
        Fail();
        return;
      }
      if (before != nullptr && !rects.empty() && !learning_) {
        Draw(context, Input(before.get(), desc.Format).Get(), {before->desc.Width, before->desc.Height}, entry.own.get(), desc.Format);
      }
      entry.holds = entry.own;
    }
    entry.used = frame_;
    if (learning_) return;
    D3D11_RENDER_TARGET_VIEW_DESC view_desc = {};
    view->GetDesc(&view_desc);
    std::vector<D3D11_RECT> scaled;
    for (const D3D11_RECT& rect : rects) scaled.push_back(ScaledBox(rect, {desc.Width, desc.Height}, entry.holds->desc));
    context->ClearView(Target(entry.holds.get(), view_desc.Format), color, (scaled.empty() ? nullptr : scaled.data()), static_cast<UINT>(scaled.size()));
  }

  // A copy between game textures after the place (rules 4d, 4e; `box` null: whole, `x` / `y` where it goes). True: done
  // between the twins, the game's copy (of a target that holds nothing now) is to be left out.
  bool OnCopy(ID3D11DeviceContext1* context, ID3D11Resource* source, ID3D11Resource* target, const D3D11_BOX* box, UINT x, UINT y) {
    if (!open_ || failed_ || source == nullptr || target == nullptr) return false;
    const auto from = entries_.find(original_(source));
    const auto to = entries_.find(original_(target));
    const bool from_twin = from != entries_.end() && from->second.holds != nullptr;
    const bool to_twin = to != entries_.end() && to->second.holds != nullptr;
    if (!from_twin && !to_twin) return false;
    ComPtr<ID3D11Texture2D> source_texture;
    ComPtr<ID3D11Texture2D> target_texture;
    if (FAILED(current_(original_(source))->QueryInterface(IID_PPV_ARGS(source_texture.GetAddressOf())))
        || FAILED(current_(original_(target))->QueryInterface(IID_PPV_ARGS(target_texture.GetAddressOf())))) {
      return false;
    }
    D3D11_TEXTURE2D_DESC source_desc = {};
    D3D11_TEXTURE2D_DESC target_desc = {};
    source_texture->GetDesc(&source_desc);
    target_texture->GetDesc(&target_desc);
    const bool whole = box == nullptr
                       || (box->left == 0 && box->top == 0 && box->right == target_desc.Width && box->bottom == target_desc.Height && x == 0 && y == 0);
    if (!from_twin) {
      if (whole) {
        to->second.holds.reset();
        return false;
      }
      if (!Scaled() && !to->second.holds->read_only) {
        to->second.holds.reset();
        return false;
      }
    }
    if (target_desc.Usage == D3D11_USAGE_STAGING || Divisor(target_desc) == 0) return false;
    const std::shared_ptr<internal::Picture> source_picture = from_twin ? from->second.holds : nullptr;
    auto& entry = entries_[original_(target)];
    entry.used = frame_;
    if (whole) {
      if (source_picture == entry.holds) return true;
      entry.own = (entry.own == source_picture) ? nullptr : entry.own;
      if (!EnsureTwin(&entry, target_desc, source_picture->desc.Format)) return Fail();
      if (!learning_) context->CopyResource(entry.own->texture.Get(), source_picture->texture.Get());
      entry.holds = entry.own;
      return !learning_;
    }
    if (entry.holds == nullptr || entry.holds->read_only) {
      const std::shared_ptr<internal::Picture> before = entry.holds;
      if (!EnsureTwin(&entry, target_desc, target_desc.Format)) return Fail();
      if (!learning_) {
        if (before != nullptr) {
          Draw(context, Input(before.get(), DXGI_FORMAT_UNKNOWN).Get(), {before->desc.Width, before->desc.Height}, entry.own.get(), DXGI_FORMAT_UNKNOWN);
        } else {
          Draw(context, GameInput(target_texture.Get(), DXGI_FORMAT_UNKNOWN).Get(), {target_desc.Width, target_desc.Height}, entry.own.get(), DXGI_FORMAT_UNKNOWN, true);
        }
      }
      entry.holds = entry.own;
    }
    if (learning_) return false;
    const D3D11_RECT game_box = {static_cast<LONG>(box->left), static_cast<LONG>(box->top), static_cast<LONG>(box->right), static_cast<LONG>(box->bottom)};
    const Size game_size = {source_desc.Width, source_desc.Height};
    if (from_twin) {
      const D3D11_RECT from_box = ScaledBox(game_box, game_size, source_picture->desc);
      const float place_x = std::floor(static_cast<float>(x) * static_cast<float>(entry.holds->desc.Width) / static_cast<float>(target_desc.Width));
      const float place_y = std::floor(static_cast<float>(y) * static_cast<float>(entry.holds->desc.Height) / static_cast<float>(target_desc.Height));
      const float box_width = std::min(static_cast<float>(from_box.right - from_box.left), static_cast<float>(entry.holds->desc.Width) - place_x);
      const float box_height = std::min(static_cast<float>(from_box.bottom - from_box.top), static_cast<float>(entry.holds->desc.Height) - place_y);
      DrawBox(context, Input(source_picture.get(), DXGI_FORMAT_UNKNOWN).Get(), entry.holds.get(), DXGI_FORMAT_UNKNOWN,
              {.source_origin = {static_cast<float>(from_box.left), static_cast<float>(from_box.top)},
               .source_size = {box_width, box_height},
               .target_origin = {place_x, place_y},
               .target_size = {box_width, box_height}});
    } else {
      const D3D11_RECT to_box = ScaledBox({static_cast<LONG>(x), static_cast<LONG>(y), static_cast<LONG>(x + box->right - box->left), static_cast<LONG>(y + box->bottom - box->top)},
                                          {target_desc.Width, target_desc.Height}, entry.holds->desc);
      if (!std::exchange(logged_part_copy_, true)) {
        renodx::utils::log::i("[Display twins] A part copy into a target the upscaler's result reached: stretched into its place.");
      }
      DrawBox(context, GameInput(source_texture.Get(), DXGI_FORMAT_UNKNOWN).Get(), entry.holds.get(), DXGI_FORMAT_UNKNOWN,
              {.source_origin = {static_cast<float>(game_box.left), static_cast<float>(game_box.top)},
               .source_size = {static_cast<float>(game_box.right - game_box.left), static_cast<float>(game_box.bottom - game_box.top)},
               .target_origin = {static_cast<float>(to_box.left), static_cast<float>(to_box.top)},
               .target_size = {static_cast<float>(to_box.right - to_box.left), static_cast<float>(to_box.bottom - to_box.top)},
               .linear = 1});
    }
    return true;
  }

  // `source` over the whole of `target`, each pixel its nearest texel (a picture of the render size over one of the display's).
  void Stretch(ID3D11DeviceContext1* context, ID3D11Texture2D* source, ID3D11Texture2D* target) {
    internal::Picture picture = {.texture = target};
    target->GetDesc(&picture.desc);
    D3D11_TEXTURE2D_DESC desc = {};
    source->GetDesc(&desc);
    Draw(context, GameInput(source, DXGI_FORMAT_UNKNOWN).Get(), {desc.Width, desc.Height}, &picture, DXGI_FORMAT_UNKNOWN);
  }

  // The game's pass is drawn into `target` (an R16G16B16A16_FLOAT picture of the render size) as it is, without values
  // that are not finite: the upscaler's colour.
  void CopyFinite(ID3D11DeviceContext1* context, ID3D11ShaderResourceView* source, ID3D11RenderTargetView* target, Size size) {
    const talesofarise::dlss::ContextStateScope scope(context, private_state_.Get());
    const std::array<float, 2> whole = {static_cast<float>(size.width), static_cast<float>(size.height)};
    DrawInto(context, source, target, nullptr, copy_.Get(), {.source_size = whole, .target_size = whole, .finite = 1});
  }

 private:
  enum class Stage { VERTEX, PIXEL, COMPUTE };

  // What Swap changed: the game's bindings.
  struct Saved {
    struct Input {
      bool vertex = false;
      UINT slot = 0;
      ComPtr<ID3D11ShaderResourceView> view;
    };
    struct Buffer {
      bool vertex = false;
      UINT slot = 0;
      talesofarise::dlss::ConstantBinding game;
    };
    bool compute = false;
    std::vector<Input> inputs;
    std::array<Buffer, 3> buffers;
    UINT buffer_count = 0;
    std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
    ComPtr<ID3D11DepthStencilView> depth;
    bool targets_swapped = false;
    std::array<ComPtr<ID3D11UnorderedAccessView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> uavs;
    uint32_t swapped_uavs = 0;
    bool viewports_scaled = false;
    std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> viewports = {};
    UINT viewport_count = 0;
    std::array<D3D11_RECT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> scissors = {};
    UINT scissor_count = 0;
  };

  struct Guide {
    std::shared_ptr<internal::Picture> picture;
    uint64_t frame = UINT64_MAX;
  };

  static void GetInput(ID3D11DeviceContext1* context, bool vertex, bool compute, UINT slot, ID3D11ShaderResourceView** view) {
    if (vertex) {
      context->VSGetShaderResources(slot, 1, view);
    } else if (compute) {
      context->CSGetShaderResources(slot, 1, view);
    } else {
      context->PSGetShaderResources(slot, 1, view);
    }
  }

  static void SetInput(ID3D11DeviceContext1* context, bool vertex, bool compute, UINT slot, ID3D11ShaderResourceView* view) {
    if (vertex) {
      context->VSSetShaderResources(slot, 1, &view);
    } else if (compute) {
      context->CSSetShaderResources(slot, 1, &view);
    } else {
      context->PSSetShaderResources(slot, 1, &view);
    }
  }

  // As the game bound it: the whole buffer (first 0, its size or more) or its range.
  static void BindConstants(ID3D11DeviceContext1* context, Stage stage, UINT slot, const talesofarise::dlss::ConstantBinding& binding) {
    ID3D11Buffer* buffer = binding.buffer.Get();
    D3D11_BUFFER_DESC desc = {};
    if (buffer != nullptr) buffer->GetDesc(&desc);
    const bool whole = buffer == nullptr || (binding.first == 0 && binding.count * 16 >= desc.ByteWidth);
    const UINT* first = whole ? nullptr : &binding.first;
    const UINT* count = whole ? nullptr : &binding.count;
    switch (stage) {
      case Stage::VERTEX:  context->VSSetConstantBuffers1(slot, 1, &buffer, first, count); break;
      case Stage::PIXEL:   context->PSSetConstantBuffers1(slot, 1, &buffer, first, count); break;
      case Stage::COMPUTE: context->CSSetConstantBuffers1(slot, 1, &buffer, first, count); break;
    }
  }

  // The game's target is the render size over this (1 to 8, cut); 0: a size of its own.
  [[nodiscard]] UINT Divisor(const D3D11_TEXTURE2D_DESC& desc) const {
    if (desc.SampleDesc.Count != 1 || desc.ArraySize != 1) return 0;
    for (UINT divisor = 1; divisor <= 8; ++divisor) {
      if (desc.Width == render_.width / divisor && desc.Height == render_.height / divisor) return divisor;
    }
    return 0;
  }

  static D3D11_RECT ScaledBox(const D3D11_RECT& rect, Size game, const D3D11_TEXTURE2D_DESC& twin) {
    const double scale_x = static_cast<double>(twin.Width) / game.width;
    const double scale_y = static_cast<double>(twin.Height) / game.height;
    return {
        .left = static_cast<LONG>(std::floor(rect.left * scale_x)),
        .top = static_cast<LONG>(std::floor(rect.top * scale_y)),
        .right = std::min(static_cast<LONG>(std::ceil(rect.right * scale_x)), static_cast<LONG>(twin.Width)),
        .bottom = std::min(static_cast<LONG>(std::ceil(rect.bottom * scale_y)), static_cast<LONG>(twin.Height)),
    };
  }

  bool Fail() {
    failed_ = true;
    open_ = false;
    renodx::utils::log::w("[Display twins] A texture could not be made: the upscaler stops running before the tone mapper.");
    return false;
  }

  bool EnsurePicture(std::shared_ptr<internal::Picture>* picture, const D3D11_TEXTURE2D_DESC& game, DXGI_FORMAT format) {
    const UINT divisor = std::max(Divisor(game), 1u);
    const UINT width = display_.width / divisor;
    const UINT height = display_.height / divisor;
    if (const auto* made = picture->get(); made != nullptr && !made->read_only && made->desc.Width == width && made->desc.Height == height && made->desc.Format == format) {
      return true;
    }
    auto made = std::make_shared<internal::Picture>();
    made->desc = {
        .Width = width,
        .Height = height,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = format,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | (game.BindFlags & D3D11_BIND_UNORDERED_ACCESS),
    };
    if (FAILED(device_->CreateTexture2D(&made->desc, nullptr, made->texture.GetAddressOf()))) return false;
    *picture = std::move(made);
    return true;
  }

  bool EnsureTwin(internal::Entry* entry, const D3D11_TEXTURE2D_DESC& game, DXGI_FORMAT format) { return EnsurePicture(&entry->own, game, format); }

  // `format` (a view's of the game's) where the picture can be seen so, else the picture's own.
  static DXGI_FORMAT ViewFormat(const internal::Picture& picture, DXGI_FORMAT format) {
    if (!internal::IsTypeless(picture.desc.Format)) return picture.desc.Format;
    if (format != DXGI_FORMAT_UNKNOWN && !internal::IsTypeless(format)) return format;
    switch (picture.desc.Format) {
      case DXGI_FORMAT_R32G32B32A32_TYPELESS: return DXGI_FORMAT_R32G32B32A32_FLOAT;
      case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
      case DXGI_FORMAT_R10G10B10A2_TYPELESS:  return DXGI_FORMAT_R10G10B10A2_UNORM;
      case DXGI_FORMAT_R8G8B8A8_TYPELESS:     return DXGI_FORMAT_R8G8B8A8_UNORM;
      case DXGI_FORMAT_B8G8R8A8_TYPELESS:     return DXGI_FORMAT_B8G8R8A8_UNORM;
      case DXGI_FORMAT_R32G32_TYPELESS:       return DXGI_FORMAT_R32G32_FLOAT;
      case DXGI_FORMAT_R16G16_TYPELESS:       return DXGI_FORMAT_R16G16_FLOAT;
      case DXGI_FORMAT_R8G8_TYPELESS:         return DXGI_FORMAT_R8G8_UNORM;
      case DXGI_FORMAT_R24G8_TYPELESS:        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
      case DXGI_FORMAT_R16_TYPELESS:          return DXGI_FORMAT_R16_UNORM;
      case DXGI_FORMAT_R8_TYPELESS:           return DXGI_FORMAT_R8_UNORM;
      default:                                return DXGI_FORMAT_R32_FLOAT;
    }
  }

  ComPtr<ID3D11ShaderResourceView> Input(internal::Picture* picture, DXGI_FORMAT format) {
    const DXGI_FORMAT view_format = ViewFormat(*picture, format);
    auto& view = picture->srvs[view_format];
    if (view == nullptr) {
      const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = view_format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
      device_->CreateShaderResourceView(picture->texture.Get(), &desc, view.GetAddressOf());
    }
    return view;
  }

  ID3D11RenderTargetView* Target(internal::Picture* picture, DXGI_FORMAT format) {
    const DXGI_FORMAT view_format = ViewFormat(*picture, format);
    auto& view = picture->rtvs[view_format];
    if (view == nullptr) {
      const D3D11_RENDER_TARGET_VIEW_DESC desc = {.Format = view_format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
      device_->CreateRenderTargetView(picture->texture.Get(), &desc, view.GetAddressOf());
    }
    return view.Get();
  }

  ComPtr<ID3D11UnorderedAccessView> OutputView(internal::Picture* picture, DXGI_FORMAT format) {
    const DXGI_FORMAT view_format = ViewFormat(*picture, format);
    auto& view = picture->uavs[view_format];
    if (view == nullptr) {
      const D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = view_format, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
      device_->CreateUnorderedAccessView(picture->texture.Get(), &desc, view.GetAddressOf());
    }
    return view;
  }

  // A view of a game texture for a copy; null where it can't be read by a shader.
  ComPtr<ID3D11ShaderResourceView> GameInput(ID3D11Texture2D* texture, DXGI_FORMAT format) {
    internal::Picture picture = {.texture = texture};
    texture->GetDesc(&picture.desc);
    return Input(&picture, format);
  }

  // `context` in the private state. A target or a depth view.
  void DrawInto(ID3D11DeviceContext1* context, ID3D11ShaderResourceView* source, ID3D11RenderTargetView* target, ID3D11DepthStencilView* depth,
                ID3D11PixelShader* shader, const internal::CopySettings& settings) {
    context->UpdateSubresource(copy_settings_.Get(), 0, nullptr, &settings, 0, 0);
    const D3D11_VIEWPORT viewport = {
        .TopLeftX = settings.target_origin[0],
        .TopLeftY = settings.target_origin[1],
        .Width = settings.target_size[0],
        .Height = settings.target_size[1],
        .MaxDepth = 1.f,
    };
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(full_screen_.Get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->OMSetRenderTargets((target != nullptr) ? 1 : 0, (target != nullptr) ? &target : nullptr, depth);
    context->OMSetDepthStencilState((depth != nullptr) ? depth_write_.Get() : nullptr, 0);
    context->PSSetShaderResources(0, 1, &source);
    context->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    context->PSSetConstantBuffers(0, 1, copy_settings_.GetAddressOf());
    context->RSSetViewports(1, &viewport);
    context->Draw(3, 0);
  }

  void DrawBox(ID3D11DeviceContext1* context, ID3D11ShaderResourceView* source, internal::Picture* target, DXGI_FORMAT format, const internal::CopySettings& settings) {
    if (source == nullptr) return;
    ID3D11RenderTargetView* const view = Target(target, format);
    const talesofarise::dlss::ContextStateScope scope(context, private_state_.Get());
    DrawInto(context, source, view, nullptr, copy_.Get(), settings);
  }

  // The whole of `source` over the whole of `target`: its nearest texel, or `linear`.
  void Draw(ID3D11DeviceContext1* context, ID3D11ShaderResourceView* source, Size size, internal::Picture* target, DXGI_FORMAT format, bool linear = false) {
    DrawBox(context, source, target, format,
            {.source_size = {static_cast<float>(size.width), static_cast<float>(size.height)},
             .target_size = {static_cast<float>(target->desc.Width), static_cast<float>(target->desc.Height)},
             .linear = linear ? 1u : 0u});
  }

  // The depth a draw tests against, stretched (its nearest texel). Without the stencil: no pass of the tables tests it here.
  ComPtr<ID3D11DepthStencilView> StretchDepth(ID3D11DeviceContext1* context, ID3D11DepthStencilView* game) {
    ComPtr<ID3D11Resource> resource;
    game->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(resource.As(&texture))) return nullptr;
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    const UINT divisor = Divisor(desc);
    if (divisor == 0 || (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0) return nullptr;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    switch (desc.Format) {
      case DXGI_FORMAT_R24G8_TYPELESS:   format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; break;
      case DXGI_FORMAT_R32_TYPELESS:     format = DXGI_FORMAT_R32_FLOAT; break;
      case DXGI_FORMAT_R16_TYPELESS:     format = DXGI_FORMAT_R16_UNORM; break;
      case DXGI_FORMAT_R32G8X24_TYPELESS: format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; break;
      default:                           return nullptr;
    }
    const D3D11_TEXTURE2D_DESC twin_desc = {
        .Width = display_.width / divisor,
        .Height = display_.height / divisor,
        .MipLevels = 1,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_D32_FLOAT,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_DEPTH_STENCIL,
    };
    if (depth_size_ != Size{twin_desc.Width, twin_desc.Height}) {
      depth_view_.Reset();
      ComPtr<ID3D11Texture2D> made;
      if (FAILED(device_->CreateTexture2D(&twin_desc, nullptr, made.GetAddressOf()))
          || FAILED(device_->CreateDepthStencilView(made.Get(), nullptr, depth_view_.GetAddressOf()))) {
        return nullptr;
      }
      depth_size_ = {twin_desc.Width, twin_desc.Height};
    }
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    ComPtr<ID3D11ShaderResourceView> view;
    if (FAILED(device_->CreateShaderResourceView(texture.Get(), &view_desc, view.GetAddressOf()))) return nullptr;
    const talesofarise::dlss::ContextStateScope scope(context, private_state_.Get());
    DrawInto(context, view.Get(), nullptr, depth_view_.Get(), depth_.Get(),
             {.source_size = {static_cast<float>(desc.Width), static_cast<float>(desc.Height)},
              .target_size = {static_cast<float>(twin_desc.Width), static_cast<float>(twin_desc.Height)}});
    return depth_view_;
  }

  // One buffer's rows for the display's size, written on the card (no wait, whatever way the game wrote them).
  void ScaleConstants(ID3D11DeviceContext1* context, const Command& command, std::span<const Constant> edits, Size game, Size twin, Saved* saved) {
    const Constant& first = edits.front();
    const uint32_t rows = std::min((first.vertex ? command.vertex : command.pixel).constant_rows[first.slot], internal::MAX_ROWS);
    auto& buffer = saved->buffers[saved->buffer_count];
    buffer = {.vertex = first.vertex, .slot = first.slot};
    if (first.vertex) {
      context->VSGetConstantBuffers1(first.slot, 1, buffer.game.buffer.GetAddressOf(), &buffer.game.first, &buffer.game.count);
    } else if (command.compute) {
      context->CSGetConstantBuffers1(first.slot, 1, buffer.game.buffer.GetAddressOf(), &buffer.game.first, &buffer.game.count);
    } else {
      context->PSGetConstantBuffers1(first.slot, 1, buffer.game.buffer.GetAddressOf(), &buffer.game.first, &buffer.game.count);
    }
    if (rows == 0 || buffer.game.buffer == nullptr) return;
    const std::array<float, 2> game_size = {static_cast<float>(game.width), static_cast<float>(game.height)};
    const std::array<float, 2> twin_size = {static_cast<float>(twin.width), static_cast<float>(twin.height)};
    internal::EditSettings settings = {.step = {game_size[0] / twin_size[0], game_size[1] / twin_size[1]},
                                       .pixels = {twin_size[0] / game_size[0], twin_size[1] / game_size[1]},
                                       .game_size = game_size,
                                       .texel = {1.f / twin_size[0], 1.f / twin_size[1]}};
    for (auto& row : settings.rows) row[0] = UINT32_MAX;
    for (size_t index = 0; index < std::min<size_t>(edits.size(), internal::MAX_EDITS); ++index) {
      settings.rows[index][0] = edits[index].row;
      for (size_t component = 0; component < 4; ++component) settings.components[index][component] = static_cast<uint32_t>(edits[index].components[component]);
    }
    const talesofarise::dlss::ContextStateScope scope(context, private_state_.Get());
    context->UpdateSubresource(edit_settings_.Get(), 0, nullptr, &settings, 0, 0);
    context->CSSetShader(scale_constants_.Get(), nullptr, 0);
    BindConstants(context, Stage::COMPUTE, 0, buffer.game);
    context->CSSetConstantBuffers(1, 1, edit_settings_.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, edited_view_.GetAddressOf(), nullptr);
    context->Dispatch((rows + 63) / 64, 1, 1);
    context->ClearState();
    context->CopyResource(constants_[saved->buffer_count].Get(), edited_.Get());
    ++saved->buffer_count;
  }

  static void ScaleViewports(ID3D11DeviceContext1* context, std::array<float, 2> scale, Saved* saved) {
    saved->viewports_scaled = true;
    saved->viewport_count = static_cast<UINT>(saved->viewports.size());
    context->RSGetViewports(&saved->viewport_count, saved->viewports.data());
    saved->scissor_count = static_cast<UINT>(saved->scissors.size());
    context->RSGetScissorRects(&saved->scissor_count, saved->scissors.data());
    auto viewports = saved->viewports;
    for (D3D11_VIEWPORT& viewport : std::span(viewports).first(saved->viewport_count)) {
      const float right = std::round((viewport.TopLeftX + viewport.Width) * scale[0]);
      const float bottom = std::round((viewport.TopLeftY + viewport.Height) * scale[1]);
      viewport.TopLeftX = std::round(viewport.TopLeftX * scale[0]);
      viewport.TopLeftY = std::round(viewport.TopLeftY * scale[1]);
      viewport.Width = right - viewport.TopLeftX;
      viewport.Height = bottom - viewport.TopLeftY;
    }
    context->RSSetViewports(saved->viewport_count, viewports.data());
    auto scissors = saved->scissors;
    const auto edge = [](LONG value, float by) { return static_cast<LONG>(std::lround(std::min(static_cast<double>(value) * by, 32767.))); };
    for (D3D11_RECT& rect : std::span(scissors).first(saved->scissor_count)) {
      rect = {.left = edge(rect.left, scale[0]), .top = edge(rect.top, scale[1]), .right = edge(rect.right, scale[0]), .bottom = edge(rect.bottom, scale[1])};
    }
    context->RSSetScissorRects(saved->scissor_count, scissors.data());
  }

  ComPtr<ID3D11Device> device_;
  Lookup original_ = nullptr;
  Lookup current_ = nullptr;
  Size render_;
  Size display_;
  ComPtr<ID3D11VertexShader> full_screen_;
  ComPtr<ID3D11PixelShader> copy_;
  ComPtr<ID3D11PixelShader> depth_;
  ComPtr<ID3D11ComputeShader> scale_constants_;
  ComPtr<ID3D11SamplerState> sampler_;
  ComPtr<ID3D11DepthStencilState> depth_write_;
  ComPtr<ID3D11Buffer> copy_settings_;
  ComPtr<ID3D11Buffer> edit_settings_;
  ComPtr<ID3D11Buffer> edited_;
  ComPtr<ID3D11UnorderedAccessView> edited_view_;
  std::array<ComPtr<ID3D11Buffer>, 3> constants_;
  ComPtr<ID3DDeviceContextState> private_state_;
  std::unordered_map<ID3D11Resource*, internal::Entry> entries_;
  std::unordered_map<ID3D11Resource*, Guide> guides_;
  std::shared_ptr<internal::Picture> output_;
  ComPtr<ID3D11DepthStencilView> depth_view_;
  Size depth_size_;
  std::unordered_set<uint32_t> logged_;
  std::unordered_set<uint32_t> logged_depth_;
  Saved saved_;
  uint64_t frame_ = 0;
  bool logged_part_copy_ = false;
  bool open_ = false;
  bool learning_ = false;
  bool learnt_ = false;
  bool failed_ = false;
};

}  // namespace twattila::display_twins
