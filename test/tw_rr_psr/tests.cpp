/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The hand-over of what the mirrors show to Ray Reconstruction (rr_psr.hpp, rr_psr.hlsl, pt_psr_share.hpp) on the graphics card, without
// the paths and without NVIDIA: planes and guides with known texels in, the guides and the motion NVIDIA would read out, every byte
// compared. Painted: this frame's stamp on a surface of the game's (mark 0 and above). Not painted, the same bytes as before: another
// frame's stamp, water's (minus the stamp), what was drawn over the surface since (-2) or is water (-1), and all beyond the render rect.
// The add-on's shared motion is never written. The two colour guides in both their formats, R8G8B8A8_UNORM and R11G11B10_FLOAT. Then the
// planes' life: none in the first ten frames, another scene's, none again, handles that do not open, 50 times off and on with the process'
// handles and the card's memory flat.
// And the water's third layer: 10,000 texels against RTXPT's sum of three layers in doubles, from the sum of two that the add-on's late guides
// hold, in eight bits. Where it mirrors the sky, the sky's light mixed into the matte colour of that sum by RTXPT's own lines in doubles.
// And the battle fog over the finished guides (rr_guides.hpp; bars written before any number, the gray arm's put right after the first run: its
// own store's step counts at what it stores): the same texels, a mirror on land and bare ground with .8, .5, .2 and .05 of the light left,
// against NVIDIA's lines in doubles [NV: dx12_forest_ray_tracing fog_apply.comp.hlsl:226-254]: the guide without fog, then what the mirrors show, then the fog. Bar: one step of the format more than without the fog. A frame without
// paths: the fog alone. The gray arm under the fog. Numbers without the fog's mark, or none: every byte as without the pass.
// And RTX Remix's roughness factor over the shine guide (Shine Detail; bars written before any number) [NV: dxvk-remix a437ee8
// prepare_ray_reconstruction.comp.slang:87-92, :281]: over the same texels without fog, without paths and under the fog, by the roughness that the
// pass before left; and at five roughnesses over a sky, dull things and a metal. Bar: her line in doubles, one step of the format more than
// without it, and 4e-6 of the value for the card's log2 and exp2 [D3D11.3 functional spec 22.10.7, 22.10.11: 2^-21 each]; it ends at 1; the
// matte guide, the roughness and everything beside the rect keep every byte.
// More programs, each with a planted fault that the check it names must see: CONTROL_FOG_FIRST (the fog before what the mirrors show: the
// water's shine is taken out of a guide that is dimmed already), CONTROL_FOG_TWICE (before and behind it, as the add-on's own pass and the
// helper's), CONTROL_FOG_NEEDS_PATHS (no fog in a frame without paths), CONTROL_PSR_FRAME_BEFORE (the frame's number of one
// frame earlier: nothing painted), CONTROL_PSR_NONE_IS_A_FAULT (no planes yet taken for a fault: nothing painted after the ten frames), and
// the shader's MUTANT_WATER_KEPT (the formula: the water keeps the share its mirrored layer takes), MUTANT_WATER_WAVES_SMOOTH (near water's
// roughness taken out where a river's waves were put in), MUTANT_WATER_COLOURS_TURNED (the
// wiring: that layer's two colours taken for each other) and MUTANT_WATER_SKY_FIRST (the order: the sky mixed in before the sum).
// The factor's faults (run.ps1 plants them in the shader's text): roughness squared, no end at 1, that end behind the fog, none without fog; and
// the three CONTROL_FOG_* above, which misplace the whole pass.
// NVIDIA room: none. Looked at: RTXPT's rooms, Khronos' and RTXDI's (tools\nvsdk\nv_rooms). They end in a picture; these are texels of guides against
// closed forms, no light and no picture.
// usage: rr_psr.exe

#include <windows.h>

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <DirectXPackedVector.h>

#include "../../src/games/twattila/dlaa_helper/rr_guides.hpp"
#include "../tw_end_if_asked.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "TW mirror guides test";
namespace {
int warnings = 0;
int failures = 0;
}  // namespace
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  warnings += (level <= static_cast<int>(reshade::log::level::warning)) ? 1 : 0;
  std::printf("     log: %s\n", message);
}

namespace {

using Microsoft::WRL::ComPtr;
namespace bridge = twattila::dlaa_bridge;
using twattila::dlaa_helper::PsrShare;
using twattila::dlaa_helper::RrGuides;
using twattila::dlaa_helper::RrPsr;
using Bytes = std::vector<uint8_t>;

constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 40;
constexpr UINT RECT_WIDTH = 59;  // no whole groups either way
constexpr UINT RECT_HEIGHT = 33;

void Check(bool passed, const std::string& text) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", text.c_str());
  failures += passed ? 0 : 1;
}

uint32_t Random(uint32_t* state) {
  *state = (*state * 1664525u) + 1013904223u;
  return *state >> 8;
}

class Card {
 public:
  bool Create() {
    if (ComPtr<ID3D12Debug> debug; SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
    ComPtr<IDXGIFactory6> factory;
    const D3D12_COMMAND_QUEUE_DESC queue = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter_)))
        || FAILED(D3D12CreateDevice(adapter_.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_))) || FAILED(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_)))
        || FAILED(device_->CreateCommandAllocator(queue.Type, IID_PPV_ARGS(&allocator_)))
        || FAILED(device_->CreateCommandList(0, queue.Type, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_))) || FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)))) {
      return false;
    }
    device_.As(&messages_);
    return true;
  }
  ID3D12Device* Device() const { return device_.Get(); }
  ID3D12GraphicsCommandList* List() const { return list_.Get(); }

  bool Execute() {
    ID3D12CommandList* const list = list_.Get();
    if (FAILED(list_->Close())) return false;
    tw_test::EndIfAsked();
    queue_->ExecuteCommandLists(1, &list);
    queue_->Signal(fence_.Get(), ++value_);
    fence_->SetEventOnCompletion(value_, nullptr);
    return SUCCEEDED(device_->GetDeviceRemovedReason()) && SUCCEEDED(allocator_->Reset()) && SUCCEEDED(list_->Reset(allocator_.Get(), nullptr));
  }

  ComPtr<ID3D12Resource> Texture(DXGI_FORMAT format, bool shared) const {
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = WIDTH, .Height = HEIGHT, .DepthOrArraySize = 1, .MipLevels = 1, .Format = format, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    ComPtr<ID3D12Resource> texture;
    device_->CreateCommittedResource(&heap, shared ? D3D12_HEAP_FLAG_SHARED : D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture));
    return texture;
  }

  // Tight rows of `texel` bytes into a texture, and out of it; it stands in COMMON before and after.
  void Fill(ID3D12Resource* texture, const Bytes& bytes, uint32_t texel) { Copy(texture, texel, const_cast<Bytes*>(&bytes), true); }
  Bytes Read(ID3D12Resource* texture, uint32_t texel) {
    Bytes bytes(size_t{WIDTH} * HEIGHT * texel);
    Copy(texture, texel, &bytes, false);
    return bytes;
  }

  uint64_t Memory() const {
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
    return info.CurrentUsage;
  }
  uint64_t DebugMessages() const {
    uint64_t count = 0;
    for (UINT64 index = 0; messages_ && index < messages_->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages_->GetMessage(index, nullptr, &size);
      Bytes room(size);
      auto* const message = reinterpret_cast<D3D12_MESSAGE*>(room.data());
      messages_->GetMessage(index, message, &size);
      if (message->Severity > D3D12_MESSAGE_SEVERITY_WARNING) continue;
      std::printf("     debug layer: %s\n", message->pDescription);
      ++count;
    }
    return count;
  }
  bool HasDebugLayer() const { return messages_ != nullptr; }
  void ForgetMessages() const {
    if (messages_) messages_->ClearStoredMessages();
  }

 private:
  void Copy(ID3D12Resource* texture, uint32_t texel, Bytes* bytes, bool into) {
    constexpr UINT PITCH = 1024;  // 64 texels of 16 bytes
    const D3D12_HEAP_PROPERTIES heap = {.Type = into ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = uint64_t{PITCH} * HEIGHT, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12Resource> buffer;
    device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, into ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&buffer));
    uint8_t* mapped = nullptr;
    buffer->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    if (into) {
      for (UINT row = 0; row < HEIGHT; ++row) std::memcpy(mapped + (size_t{row} * PITCH), bytes->data() + (size_t{row} * WIDTH * texel), size_t{WIDTH} * texel);
    }
    const D3D12_TEXTURE_COPY_LOCATION rows = {.pResource = buffer.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = {.Footprint = {.Format = texture->GetDesc().Format, .Width = WIDTH, .Height = HEIGHT, .Depth = 1, .RowPitch = PITCH}}};
    const D3D12_TEXTURE_COPY_LOCATION image = {.pResource = texture, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {.pResource = texture, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = D3D12_RESOURCE_STATE_COMMON, .StateAfter = into ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE}};
    list_->ResourceBarrier(1, &barrier);
    list_->CopyTextureRegion(into ? &image : &rows, 0, 0, 0, into ? &rows : &image, nullptr);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list_->ResourceBarrier(1, &barrier);
    if (!Execute()) return Check(false, "the graphics card: a copy");
    if (!into) {
      for (UINT row = 0; row < HEIGHT; ++row) std::memcpy(bytes->data() + (size_t{row} * WIDTH * texel), mapped + (size_t{row} * PITCH), size_t{WIDTH} * texel);
    }
  }

  ComPtr<IDXGIAdapter3> adapter_;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12InfoQueue> messages_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  uint64_t value_ = 0;
};

// The paths' side: four planes with a frame's records, and their handles.
struct Planes {
  std::array<ComPtr<ID3D12Resource>, PsrShare::COUNT> textures;
  std::vector<std::array<float, 4>> motion;
  std::vector<std::array<float, 4>> normal;  // the roughness in w
  std::vector<uint32_t> albedo, specular;

  Planes() = default;
  // rt_pt_psr.hlsli's formats (rt_d3d12.hpp PT_PSR_FORMATS). By pixel, in turns: this frame's record four times, another frame's, water's.
  Planes(Card* card, uint32_t frame, uint32_t seed) {
    const auto stamp = static_cast<float>((frame % 8388608u) + 1u);
    for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
      const auto number = [&] { return static_cast<float>(Random(&seed) % 2048u) / 64.f; };
      const size_t kind = pixel % 6;
      motion.push_back({number() - 16.f + 0.0123f, number() - 16.f + 0.0123f, number(), kind == 4 ? stamp - 1.f : (kind == 5 ? -stamp : stamp)});
      const float up = static_cast<float>(Random(&seed) % 1024u) / 1024.f;
      normal.push_back({up, -up, 0.5f, static_cast<float>(Random(&seed) % 256u) / 255.f});
      albedo.push_back(pixel < 2 ? 0u : Random(&seed) * 257u);  // two painted ones black: their guides must not both be 0
      specular.push_back(pixel < 2 ? 0u : Random(&seed) * 263u);
    }
    Upload(card);
  }

  void Upload(Card* card) {
    constexpr std::array<DXGI_FORMAT, PsrShare::COUNT> FORMATS = {DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_UINT};
    for (size_t plane = 0; plane < textures.size(); ++plane) textures[plane] = card->Texture(FORMATS[plane], true);
    Bytes halves;
    for (const std::array<float, 4>& texel : normal) {
      for (const float part : texel) {
        const uint16_t half = DirectX::PackedVector::XMConvertFloatToHalf(part);
        halves.insert(halves.end(), {static_cast<uint8_t>(half & 255u), static_cast<uint8_t>(half >> 8)});
      }
    }
    const auto bytes = [](const auto& values) { return Bytes(reinterpret_cast<const uint8_t*>(values.data()), reinterpret_cast<const uint8_t*>(values.data() + values.size())); };
    card->Fill(textures[0].Get(), bytes(motion), 16);
    card->Fill(textures[1].Get(), halves, 8);
    card->Fill(textures[2].Get(), bytes(albedo), 4);
    card->Fill(textures[3].Get(), bytes(specular), 4);
  }

  PsrShare::Handles Handles(Card* card) const {
    PsrShare::Handles handles = {};
    for (size_t plane = 0; plane < handles.size(); ++plane) card->Device()->CreateSharedHandle(textures[plane].Get(), nullptr, GENERIC_ALL, nullptr, &handles[plane]);
    return handles;
  }
};

// Ray Reconstruction's side: its guides, and the motion's copy or the add-on's share alone.
class Guides {
 public:
  // `colours`: the format of the two albedo guides, R8G8B8A8_UNORM or R11G11B10_FLOAT.
  Guides(Card* card, uint32_t seed, DXGI_FORMAT colours) : card_(card) {
    guides_[DIFFUSE].format = colours;
    guides_[SPECULAR].format = colours;
    for (Guide& guide : guides_) {
      guide.texture = card->Texture(guide.format, false);
      guide.before.resize(size_t{WIDTH} * HEIGHT * guide.texel);
    }
    constexpr std::array<float, 6> MARKS = {0.f, 3.f, -2.f, -1.f, 0.f, 0.f};
    for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
      for (Guide& guide : guides_) {
        const bool wide = guide.texel == 16 || guide.format == DXGI_FORMAT_R32G32_FLOAT;
        for (uint32_t part = 0; part < guide.texel / (wide ? 4 : (guide.texel == 8 ? 2 : 1)); ++part) {
          const float value = static_cast<float>(Random(&seed) % 512u) / 256.f;
          if (wide) {
            std::memcpy(&guide.before[(pixel * guide.texel) + (size_t{part} * 4)], &value, 4);
          } else if (guide.texel == 8) {
            const uint16_t half = DirectX::PackedVector::XMConvertFloatToHalf(part == 3 ? MARKS[pixel % 6] : value);
            std::memcpy(&guide.before[(pixel * 8) + (size_t{part} * 2)], &half, 2);
          } else {
            guide.before[(pixel * guide.texel) + part] = static_cast<uint8_t>(Random(&seed));
          }
        }
      }
    }
  }

  // One frame of Ray Reconstruction's, as rr_d3d12.hpp has it (nothing of the frame before runs any more): how many texels are other than
  // `planes` says (none: nothing painted), of all guides. `direct`: the add-on's share itself is what NVIDIA would read.
  size_t WrongAfter(RrPsr* psr, const PsrShare* share, uint32_t frame, const Planes* planes, bool direct) {
    for (const Guide& guide : guides_) card_->Fill(guide.texture.Get(), guide.before, guide.texel);
    if (psr->Stale(share)) psr->Open(card_->Device(), share);
    ID3D12Resource* const given = guides_[direct ? SHARE : COPY].texture.Get();
    ID3D12Resource* const read = psr->Record(card_->Device(), card_->List(), ++slot_ % RrPsr::HEAP_SLOTS, frame, RECT_WIDTH, RECT_HEIGHT,
                                             {.motion = given, .shared_motion = guides_[SHARE].texture.Get(), .normals = guides_[NORMALS].texture.Get(),
                                              .roughness = guides_[ROUGHNESS].texture.Get(), .diffuse_albedo = guides_[DIFFUSE].texture.Get(), .specular_albedo = guides_[SPECULAR].texture.Get()});
    if (!card_->Execute()) return SIZE_MAX;
    size_t wrong = (read != given) == (direct && planes != nullptr) ? 0 : 1;  // the share alone is copied before it is painted
    painted = 0;
    std::array<Bytes, GUIDES> after;
    for (size_t guide = 0; guide < GUIDES; ++guide) after[guide] = card_->Read(guides_[guide].texture.Get(), guides_[guide].texel);
    const uint32_t motion_texel = guides_[direct ? SHARE : COPY].texel;
    const Bytes motion = (read == given) ? after[direct ? SHARE : COPY] : card_->Read(read, motion_texel);
    const Bytes& motion_before = guides_[direct ? SHARE : COPY].before;
    for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
      const bool paints = planes != nullptr && pixel % WIDTH < RECT_WIDTH && pixel / WIDTH < RECT_HEIGHT && pixel % 6 < 2;
      painted += paints ? 1 : 0;
      const auto same = [&](const Bytes& a, const void* b, uint32_t texel, size_t size) { return std::memcmp(&a[pixel * texel], b, size) == 0; };
      const auto kept = [&](Kind guide) { return same(after[guide], &guides_[guide].before[pixel * guides_[guide].texel], guides_[guide].texel, guides_[guide].texel); };
      bool right = kept(SHARE);
      if (!paints) {
        right = right && same(motion, &motion_before[pixel * motion_texel], motion_texel, 8) && kept(NORMALS) && kept(ROUGHNESS) && kept(DIFFUSE) && kept(SPECULAR);
      } else {
        const std::array<float, 4>& normal = planes->normal[pixel];
        std::array<uint16_t, 4> halves = {};
        for (size_t part = 0; part < 3; ++part) halves[part] = DirectX::PackedVector::XMConvertFloatToHalf(normal[part]);
        std::memcpy(&halves[3], &guides_[NORMALS].before[(pixel * 8) + 6], 2);  // the mark stays
        const bool black = planes->albedo[pixel] == 0u && planes->specular[pixel] == 0u;
        const auto colour = [&](Kind guide, uint32_t packed) {
          std::array<double, 4> parts = {(packed & 2047u) / 2047., ((packed >> 11) & 2047u) / 2047., (packed >> 22) / 1023., 1.};
          if (guides_[guide].format == DXGI_FORMAT_R11G11B10_FLOAT) {
            if (guide == DIFFUSE && black) parts = {0.0001, 0.0001, 0.0001, 1.};  // rr_specular.hlsli least_albedo
            // Within one step of the format: 6, 6 and 5 bits of mantissa.
            uint32_t texel = 0;
            std::memcpy(&texel, &after[guide][pixel * 4], 4);
            constexpr std::array<uint32_t, 3> SHIFTS = {0, 11, 22};
            constexpr std::array<int, 3> MANTISSAS = {6, 6, 5};
            for (size_t part = 0; part < 3; ++part) {
              const uint32_t bits = (texel >> SHIFTS[part]) & ((1u << (MANTISSAS[part] + 5)) - 1u);
              const int exponent = static_cast<int>(bits >> MANTISSAS[part]);
              const double mantissa = std::ldexp(static_cast<double>(bits & ((1u << MANTISSAS[part]) - 1u)), -MANTISSAS[part]);
              const double value = (exponent == 0) ? std::ldexp(mantissa, -14) : std::ldexp(1. + mantissa, exponent - 15);
              if (std::abs(value - parts[part]) > std::ldexp(std::max(parts[part], std::ldexp(1., -14)), -MANTISSAS[part])) return false;
            }
            return true;
          }
          for (size_t part = 0; part < 4; ++part) {
            if (std::abs(after[guide][(pixel * 4) + part] - (parts[part] * 255.)) > 0.61) return false;
          }
          return true;
        };
        right = right && same(motion, planes->motion[pixel].data(), motion_texel, 8) && same(after[NORMALS], halves.data(), 8, 8)
                && std::abs(after[ROUGHNESS][pixel] - (normal[3] * 255.)) < 0.61 && colour(DIFFUSE, planes->albedo[pixel]) && colour(SPECULAR, planes->specular[pixel]);
      }
      wrong += right ? 0 : 1;
    }
    return wrong;
  }
  size_t painted = 0;  // of the last frame's pixels, those with a record that must show

 private:
  enum Kind : uint8_t { SHARE,
                        COPY,
                        NORMALS,
                        ROUGHNESS,
                        DIFFUSE,
                        SPECULAR,
                        GUIDES };
  struct Guide {
    DXGI_FORMAT format;
    uint32_t texel;
    ComPtr<ID3D12Resource> texture = nullptr;
    Bytes before = {};
  };
  Card* card_;
  size_t slot_ = 0;
  std::array<Guide, GUIDES> guides_ = {{{DXGI_FORMAT_R32G32B32A32_FLOAT, 16},
                                        {DXGI_FORMAT_R32G32_FLOAT, 8},
                                        {DXGI_FORMAT_R16G16B16A16_FLOAT, 8},
                                        {DXGI_FORMAT_R8_UNORM, 1},
                                        {DXGI_FORMAT_R8G8B8A8_UNORM, 4},
                                        {DXGI_FORMAT_R8G8B8A8_UNORM, 4}}};
};

// Water with its record (minus the stamp; rt_pt_water.hlsl): the guides hold RTXPT's sum of the water and its bed, the planes what the water
// mirrors; out must come RTXPT's sum of the three.
// src: spec:rtxpt@303b408:Rtxpt/ProcessingPasses/DenoisingGuidesBaker.hlsl:392-408 (0.2 of a layer's light, 0.01 each, 0.05 the first),
// :354-357 and :475-479 (a sky's light).
// `over`: what lies over the guides behind that. Returns the guides' bytes.
enum class Over : uint8_t { NOTHING,
                            UNMARKED,    // the fog asked, no mark in its numbers
                            NO_NUMBERS,  // the fog asked, no numbers
                            FOG,
                            FOG_ALONE,    // a frame without paths
                            GRAY,         // the gray arm under the fog
                            SHINE,        // Shine Detail
                            SHINE_ALONE,  // in a frame without paths
                            SHINE_FOG };  // under the fog
// RTX Remix's factor at a perceptual roughness [NV: dxvk-remix a437ee8 prepare_ray_reconstruction.comp.slang:87-92, rtx_ray_reconstruction.h].
double ShineFactor(double roughness) { return 0.15 * std::pow(1. / (roughness + 0.1), 1.5); }
constexpr double SHINE_ROUNDING = 4e-6;

Bytes Water(Card* card, DXGI_FORMAT colours, Over over) {
  constexpr uint32_t FRAME = 700;
  constexpr float STAMP = 701.f;
  constexpr double WATER_ROUGHNESS = 0.0300061;
  constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
  const bool eight_bits = colours == DXGI_FORMAT_R8G8B8A8_UNORM;
  // A texel of `colours`: its three parts.
  const auto parts_of = [&](const Bytes& bytes, size_t pixel) {
    std::array<double, 3> parts = {};
    if (eight_bits) {
      for (size_t part = 0; part < 3; ++part) parts[part] = bytes[(pixel * 4) + part] / 255.;
      return parts;
    }
    DirectX::PackedVector::XMFLOAT3PK packed;
    std::memcpy(&packed.v, &bytes[pixel * 4], 4);
    DirectX::XMFLOAT3 value;
    DirectX::XMStoreFloat3(&value, DirectX::PackedVector::XMLoadFloat3PK(&packed));
    return std::array<double, 3>{value.x, value.y, value.z};
  };
  uint32_t seed = 17;
  const auto random = [&] { return static_cast<double>(Random(&seed) % 65536u) / 65535.; };
  const std::array<ComPtr<ID3D12Resource>, 5> guides = {card->Texture(DXGI_FORMAT_R32G32_FLOAT, false), card->Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, false), card->Texture(DXGI_FORMAT_R8_UNORM, false),
                                                        card->Texture(colours, false), card->Texture(colours, false)};
  constexpr std::array<uint32_t, 5> TEXELS = {8, 8, 1, 4, 4};
  // The camera at (12, 30, -7) looks along z, the near plane at 1, no far one: a depth of 1 - 1 / z. What is left of the light by pixel, and the
  // fog's numbers for it: battlefog00's distance fog alone, e^(-way / 1000), its colour halfway to white far off.
  constexpr std::array<double, 4> LEFTS = {0.8, 0.5, 0.2, 0.05};
  constexpr std::array<float, 3> FOG_COLOUR = {0.3f, 0.35f, 0.4f};
  constexpr float FOG_BLEND = 0.25f;
  constexpr float PIXEL_ANGLE = 1e-4f;
  constexpr float ACROSS = 0.9f;
  constexpr float UP = 0.5f;
  const bool paths = over != Over::FOG_ALONE && over != Over::SHINE_ALONE;
  const bool fogged = over == Over::FOG || over == Over::FOG_ALONE || over == Over::GRAY || over == Over::SHINE_FOG;
  const bool shone = over == Over::SHINE || over == Over::SHINE_ALONE || over == Over::SHINE_FOG;
  std::vector<double> factors(PIXELS, 1.);  // Shine Detail's, by the roughness guide as it was handed on
  const std::array<float, bridge::RR_LAST_CAMERA> camera = {ACROSS, 0.f, -12.f, 12.f, 0.f, UP, -30.f, 30.f, 0.f, 0.f, 7.f, -6.f, 0.f, 0.f, -1.f, 1.f,
                                                            12.f, 30.f, -7.f, (over == Over::GRAY ? PIXEL_ANGLE : 0.f), 1.f / RECT_WIDTH, 1.f / RECT_HEIGHT};
  const auto depth = card->Texture(DXGI_FORMAT_R32_FLOAT, false);
  const auto sun = card->Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, false);
  std::vector<double> ways(PIXELS);
  {
    std::vector<float> depths(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const double x = ((((pixel % WIDTH) + 0.5) / RECT_WIDTH * 2.) - 1.) * ACROSS;
      const double y = (1. - (((pixel / WIDTH) + 0.5) / RECT_HEIGHT * 2.)) * UP;
      const double slant = std::sqrt((x * x) + (y * y) + 1.);
      depths[pixel] = static_cast<float>(1. - (slant / (-1000. * std::log(LEFTS[(pixel / 5) % 4]))));
      ways[pixel] = slant / (1. - static_cast<double>(depths[pixel]));
    }
    std::vector<std::array<float, 4>> numbers(PIXELS);
    if (over != Over::UNMARKED) {
      numbers[10] = {0.9f, 0.9f, 0.9f, 1.f};  // the fog lit by the sun: not a guide's
      numbers[11] = {0.f, 0.001f, 0.f, 1.f};
      numbers[12] = {0.1f, FOG_BLEND, 1.f, 2.f};
      numbers[13] = {FOG_COLOUR[0], FOG_COLOUR[1], FOG_COLOUR[2], 0.f};
    }
    const auto bytes = [](const auto& values) { return Bytes(reinterpret_cast<const uint8_t*>(values.data()), reinterpret_cast<const uint8_t*>(values.data() + values.size())); };
    card->Fill(depth.Get(), bytes(depths), 4);
    card->Fill(sun.Get(), bytes(numbers), 16);
  }
  // NVIDIA's lines on a guide's part; the gray arm before them [NV: raytrace_beauty_gi.rgen.hlsl:1256-1289].
  const auto left_of = [&](size_t pixel) { return std::exp2(-1.44269502 * ways[pixel] * 0.001f); };
  const auto grayed = [&](double value, size_t pixel) {
    const double ramp = std::clamp(((ways[pixel] * PIXEL_ANGLE) - 0.02) / 0.13, 0., 1.);
    return std::lerp(std::min(value * 4., 1.), 0.5, 0.5 * ramp * ramp * (3. - (2. * ramp)));
  };
  const auto lay = [&](double value, size_t part, bool specular, size_t pixel) {
    const double left = fogged ? left_of(pixel) : 1.;
    if (specular) return (shone ? std::min(value * factors[pixel], 1.) : value) * left;
    if (!fogged) return value;
    if (over == Over::GRAY) value = grayed(value, pixel);
    const double reflectance = std::clamp(std::lerp(static_cast<double>(FOG_COLOUR[part]), 1., std::min(2. * (1. - left) * FOG_BLEND, 1.)), 1. / 1023., 1.);
    return std::lerp(reflectance, value, left);
  };
  const auto step = [&](double value, size_t part) {
    return eight_bits ? 1. / 255. : std::ldexp(1., std::max(std::ilogb(std::max(value, 1e-9)), -14) - (part == 2 ? 5 : 6));
  };
  // The bar on a part whose `value` before the fog may be `without` off: a step of the format more. The gray arm makes that four times as
  // much and stores it, a step of what it stores, and the fog lets `left_of` it through.
  const auto bar = [&](double without, double value, double truth, double found, size_t part, bool specular, size_t pixel) {
    if (!fogged && !(shone && specular)) return without;
    const double last = step(std::max(truth, found), part);
    if (shone && specular) return ((fogged ? left_of(pixel) : 1.) * factors[pixel] * without) + last + (SHINE_ROUNDING * truth);
    if (over != Over::GRAY || specular) return without + last;
    return (left_of(pixel) * ((4. * without) + step(grayed(value + without, pixel), part))) + last;
  };
  struct Tally {
    size_t judged = 0;
    size_t wrong = 0;
    double worst = 0.;  // of eight bits' steps
    void Add(bool right, double off) {
      ++judged;
      wrong += right ? 0 : 1;
      worst = std::max(worst, off * 255.);
    }
  };
  Tally land;       // mirrors on it
  Tally bare;       // what nothing is painted on, under the fog
  Tally shine;      // the water's shine with .2 of the light left
  Bytes all;
  size_t judged = 0;
  size_t wrong = 0;
  size_t others = 0;
  size_t changed = 0;  // of the texels that are not to be painted, and of the motion and the normals
  double worst = 0.;
  size_t skies = 0;
  size_t wrong_skies = 0;
  double worst_sky = 0.;
  Tally solid;  // a solid mirror that shows the sky
  for (uint32_t round = 0; round < 14; ++round) {
    Planes planes;
    struct Layers {
      double through = 0.;
      double share = 0.;
      std::array<double, 3> water, bed_diffuse, bed_specular, seen_diffuse, seen_specular;
      std::array<double, 3> stable = {};  // a sky's light as the kernel leaves it; the layer's own colours are 0 then
      bool sky = false;
      double bed_roughness = 0.;
      double seen_roughness = 0.;
      double water_roughness = WATER_ROUGHNESS;
    };
    std::vector<Layers> layers(PIXELS);
    std::array<Bytes, 5> before;
    for (size_t guide = 0; guide < guides.size(); ++guide) before[guide].resize(PIXELS * TEXELS[guide]);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      Layers& at = layers[pixel];
      at.through = random();
      at.share = random();
      if (at.through + at.share > 1.) {
        at.through = 1. - at.through;
        at.share = 1. - at.share;
      }
      at.share = static_cast<float>(at.share);
      const bool sky = pixel % 8 == 7;  // the water mirrors the sky
      at.sky = sky;
      const auto half = [](double value) { return static_cast<double>(DirectX::PackedVector::XMConvertHalfToFloat(DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(value)))); };
      const auto plane = [&](std::array<double, 3>* colour, bool none) {  // 11, 11 and 10 bits
        std::array<uint32_t, 3> bits = {};
        constexpr std::array<double, 3> MOST = {2047., 2047., 1023.};
        for (size_t part = 0; part < 3; ++part) {
          bits[part] = none ? 0u : static_cast<uint32_t>((random() * MOST[part]) + 0.5);
          (*colour)[part] = bits[part] / MOST[part];
        }
        return bits[0] | (bits[1] << 11) | (bits[2] << 22);
      };
      for (size_t part = 0; part < 3; ++part) {
        at.water[part] = half(random());
        at.bed_diffuse[part] = random();
        at.bed_specular[part] = random();
      }
      at.bed_roughness = random();
      at.seen_roughness = sky ? 0. : half(random());
      // Every third texel a river's waves (Far Water From Waves), in turn Flatter Waves' 0: 1 + their roughness in the motion's z.
      const bool waves = (pixel / WIDTH) % 3 == 1;
      if (waves) at.water_roughness = (pixel % 5 == 0) ? 0. : 0.8 * random();
      // Water with a record, thrice in turn; then water of another frame, a surface of the game's and what was drawn since, which stay; a
      // mirror on land; and one on land that shows the sky, whose mark also lies under half of what was drawn since.
      constexpr std::array<float, 8> MARKS = {-1.f, -1.f, -1.f, -1.f, 0.f, -2.f, 0.f, 0.f};
      const size_t kind = (pixel / 3) % 8;
      const bool solid_sky = kind == 7 || (kind == 5 && pixel % 2 == 0);
      planes.motion.push_back({static_cast<float>(at.share), solid_sky ? 2.f : (sky ? 1.f : 0.f), waves ? static_cast<float>(1. + at.water_roughness) : 0.f, kind == 3 ? 1.f - STAMP : (kind == 6 ? STAMP : -STAMP)});
      planes.normal.push_back({static_cast<float>(at.water[0]), static_cast<float>(at.water[1]), static_cast<float>(at.water[2]), static_cast<float>(at.seen_roughness)});
      if (sky) at.seen_diffuse = {};
      planes.albedo.push_back(plane((sky || solid_sky) ? &at.stable : &at.seen_diffuse, false));
      planes.specular.push_back(plane(&at.seen_specular, sky));
      const double bed = ((0.2 * at.through) + 0.01) / 0.27;
      const std::array<float, 2> motion = {static_cast<float>(random()), static_cast<float>(random())};
      std::memcpy(&before[0][pixel * 8], motion.data(), 8);
      std::array<uint16_t, 4> normal = {};
      for (size_t part = 0; part < 4; ++part) normal[part] = DirectX::PackedVector::XMConvertFloatToHalf(part == 3 ? MARKS[kind] : static_cast<float>(random()));
      std::memcpy(&before[1][pixel * 8], normal.data(), 8);
      before[2][pixel] = static_cast<uint8_t>((((1. - bed) * at.water_roughness) + (bed * at.bed_roughness)) * 255. + 0.5);
      for (const bool specular : {false, true}) {
        std::array<double, 3> sum = {};
        for (size_t part = 0; part < 3; ++part) sum[part] = specular ? ((1. - bed) * at.water[part]) + (bed * at.bed_specular[part]) : bed * at.bed_diffuse[part];
        uint8_t* const to = &before[specular ? 4 : 3][pixel * 4];
        if (eight_bits) {
          for (size_t part = 0; part < 3; ++part) to[part] = static_cast<uint8_t>((sum[part] * 255.) + 0.5);
          to[3] = 255;
        } else {
          DirectX::PackedVector::XMFLOAT3PK packed;
          DirectX::PackedVector::XMStoreFloat3PK(&packed, DirectX::XMVectorSet(static_cast<float>(sum[0]), static_cast<float>(sum[1]), static_cast<float>(sum[2]), 0.f));
          std::memcpy(to, &packed.v, 4);
        }
      }
    }
    planes.Upload(card);
    for (size_t guide = 0; guide < guides.size(); ++guide) card->Fill(guides[guide].Get(), before[guide], TEXELS[guide]);
    PsrShare share;
    share.Set(planes.Handles(card));
    RrGuides ends;
    ends.mirrors.Open(card->Device(), &share);
    ends.Record(card->Device(), card->List(), round % RrPsr::HEAP_SLOTS, (paths ? FRAME : RrPsr::NO_FRAME), RECT_WIDTH, RECT_HEIGHT,
                {.motion = guides[0].Get(), .normals = guides[1].Get(), .roughness = guides[2].Get(), .diffuse_albedo = guides[3].Get(), .specular_albedo = guides[4].Get()},
                {.parts = ((over == Over::NOTHING || (shone && !fogged)) ? 0u : bridge::RR_LAST_FOG) | (over == Over::GRAY ? bridge::RR_LAST_GRAY : 0u) | (shone ? bridge::RR_LAST_ROUGHNESS : 0u),
                 .camera = camera,
                 .depth = depth.Get(),
                 .sun = (over == Over::NO_NUMBERS ? nullptr : sun.Get())});
    if (!card->Execute()) {
      Check(false, "the water's third layer: the card");
      return all;
    }
    std::array<Bytes, 5> after;
    for (size_t guide = 0; guide < guides.size(); ++guide) {
      after[guide] = card->Read(guides[guide].Get(), TEXELS[guide]);
      all.insert(all.end(), after[guide].begin(), after[guide].end());
    }
    for (size_t pixel = 0; shone && pixel < PIXELS; ++pixel) factors[pixel] = ShineFactor(after[2][pixel] / 255.);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const size_t kind = (pixel / 3) % 8;
      const bool inside = pixel % WIDTH < RECT_WIDTH && pixel / WIDTH < RECT_HEIGHT;
      const auto kept = [&](size_t guide) { return std::memcmp(&after[guide][pixel * TEXELS[guide]], &before[guide][pixel * TEXELS[guide]], TEXELS[guide]) == 0; };
      const Layers& at = layers[pixel];
      if (kind == 6 && inside && paths) {
        for (const bool specular : {false, true}) {
          const std::array<double, 3> found = parts_of(after[specular ? 4 : 3], pixel);
          for (size_t part = 0; part < 3; ++part) {
            const double shown = specular ? at.seen_specular[part] : (at.sky ? at.stable[part] : at.seen_diffuse[part]);
            const double truth = lay(shown, part, specular, pixel);
            land.Add(std::abs(found[part] - truth) <= bar(step(shown, part), shown, truth, found[part], part, specular, pixel), std::abs(found[part] - truth));
          }
        }
        continue;
      }
      changed += (kept(0) && kept(1)) ? 0 : 1;
      if (kind == 7 && inside && paths) {
        // Neither colours nor roughness of its own, and RTXPT's mix (DenoisingGuidesBaker.hlsl:475-479) of a matte colour of 0.
        const double mean = (at.stable[0] + at.stable[1] + at.stable[2]) / 3.;
        bool right = after[2][pixel] == 0;
        double worst_part = 0.;
        for (const bool specular : {false, true}) {
          const std::array<double, 3> found = parts_of(after[specular ? 4 : 3], pixel);
          for (size_t part = 0; part < 3; ++part) {
            const double mixed = specular ? 0. : std::lerp(at.stable[part], 0.5, 0.2) * (mean / (std::sqrt(mean) + 1e-7));
            const double truth = lay(mixed, part, specular, pixel);
            const double without = eight_bits ? 0.61 / 255. : step(fogged ? mixed : std::max(truth, found[part]), part) + (0.11 / 255.);
            right = right && std::abs(found[part] - truth) <= bar(without, mixed, truth, found[part], part, specular, pixel);
            worst_part = std::max(worst_part, std::abs(found[part] - truth));
          }
        }
        solid.Add(right, worst_part);
        continue;
      }
      if (kind > 2 || !inside || !paths) {
        ++others;
        changed += (kept(2) && ((fogged && inside) || kept(3)) && (((fogged || shone) && inside) || kept(4))) ? 0 : 1;
        for (const bool specular : {false, true}) {
          if ((!fogged && !shone) || !inside) break;
          const std::array<double, 3> given = parts_of(before[specular ? 4 : 3], pixel);
          const std::array<double, 3> found = parts_of(after[specular ? 4 : 3], pixel);
          for (size_t part = 0; part < 3; ++part) {
            const double truth = lay(given[part], part, specular, pixel);
            bare.Add(std::abs(found[part] - truth) <= bar(0., given[part], truth, found[part], part, specular, pixel), std::abs(found[part] - truth));
          }
        }
        continue;
      }
      const auto sum = [&](double water, double bed, double seen) {
        return ((((0.2 * (1. - at.through - at.share)) + 0.06) * water) + (((0.2 * at.through) + 0.01) * bed) + (((0.2 * at.share) + 0.01) * seen)) / 0.28;
      };
      // At most 1.25 of eight bits' steps off: 0.5 the guide's own, 0.48 the sum of two's, 0.09 the halves'. In R11G11B10_FLOAT a step of the
      // format for each of the two, and 0.1 of eight bits' for the rest.
      bool right = std::abs((after[2][pixel] / 255.) - sum(at.water_roughness, at.bed_roughness, at.seen_roughness)) <= 1.25 / 255.;
      worst = std::max(worst, std::abs(after[2][pixel] - (255. * sum(at.water_roughness, at.bed_roughness, at.seen_roughness))));
      for (const bool specular : {false, true}) {
        const std::array<double, 3> given = parts_of(before[specular ? 4 : 3], pixel);
        const std::array<double, 3> found = parts_of(after[specular ? 4 : 3], pixel);
        if (at.sky && !specular) {
          // From the guide as it was given, so that only the result's own rounding is left: 0.5 of eight bits' steps and 0.11 for floats, a
          // step of R11G11B10_FLOAT and the same.
          std::array<double, 3> matte = {};
          for (size_t part = 0; part < 3; ++part) matte[part] = 0.27 * given[part] / 0.28;
          const double mean = (at.stable[0] + at.stable[1] + at.stable[2]) / 3.;
          const double weight = mean / (((matte[0] + matte[1] + matte[2]) / 3.) + std::sqrt(mean) + 1e-7);
          bool right_sky = true;
          for (size_t part = 0; part < 3; ++part) {
            const double mixed = std::lerp(matte[part], std::lerp(at.stable[part], 0.5, 0.2), weight);
            const double truth = lay(mixed, part, false, pixel);
            const double off = std::abs(found[part] - truth);
            const double without = eight_bits ? 0.61 / 255. : step(fogged ? mixed : std::max(truth, found[part]), part) + (0.11 / 255.);
            right_sky = right_sky && off <= bar(without, mixed, truth, found[part], part, false, pixel);
            worst_sky = std::max(worst_sky, off * 255.);
          }
          ++skies;
          wrong_skies += right_sky ? 0 : 1;
          continue;
        }
        for (size_t part = 0; part < 3; ++part) {
          const double whole = specular ? sum(at.water[part], at.bed_specular[part], at.seen_specular[part]) : sum(0., at.bed_diffuse[part], at.seen_diffuse[part]);
          const double truth = lay(whole, part, specular, pixel);
          const double off = std::abs(found[part] - truth);
          const double without = eight_bits ? 1.25 / 255. : step(given[part], part) + step((fogged || shone) ? whole : std::max(truth, found[part]), part) + (0.1 / 255.);
          const bool near_truth = off <= bar(without, whole, truth, found[part], part, specular, pixel);
          right = right && near_truth;
          worst = eight_bits ? std::max(worst, off * 255.) : worst;
          if (specular && (pixel / 5) % 4 == 2) shine.Add(near_truth, off);
        }
      }
      ++judged;
      wrong += right ? 0 : 1;
    }
  }
  const std::string name = eight_bits ? "R8G8B8A8_UNORM" : "R11G11B10_FLOAT";
  if (over == Over::UNMARKED || over == Over::NO_NUMBERS) return all;
  if (fogged || shone) {
    const std::string what = [&] {
      switch (over) {
        case Over::FOG:         return "the fog over ";
        case Over::GRAY:        return "the gray arm and the fog over ";
        case Over::SHINE:       return "Shine Detail over ";
        case Over::SHINE_ALONE: return "a frame without paths, Shine Detail over ";
        case Over::SHINE_FOG:   return "Shine Detail under the fog over ";
        default:                return "a frame without paths, the fog over ";
      }
    }();
    const auto row = [&](const char* place, const Tally& tally, size_t least) {
      Check(tally.judged >= least && tally.wrong == 0, std::format("{}{}, {}: {} of {} parts off NVIDIA's (the worst by {:.2f} of eight bits' steps)", what, place, name, tally.wrong, tally.judged, tally.worst));
    };
    row("what nothing is painted on", bare, 10000);
    if (paths) {
      row("the water's shine at .2 left", shine, 5000);
      row("a mirror on land", land, 10000);
      row("water and what it mirrors", {.judged = judged, .wrong = wrong, .worst = worst}, 8000);
      row("a sky in the water", {.judged = skies, .wrong = wrong_skies, .worst = worst_sky}, 1000);
      row("a sky in a mirror on land", solid, 1000);
    }
    Check(others >= 1000 && changed == 0, std::format("{}the guides, {}: {} texels changed beside the rect, in the roughness, the motion or the normals", what, name, changed));
    return all;
  }
  Check(land.judged >= 10000 && land.wrong == 0, std::format("a mirror on land, {}: {} of {} parts off what it shows (the worst by {:.2f} of eight bits' steps)", name, land.wrong, land.judged, land.worst));
  Check(judged >= 8000 && wrong == 0, std::format("the water's third layer, {}: {} of {} texels off RTXPT's sum (the worst by {:.2f} of eight bits' steps, limit 1.25)", name, wrong, judged, worst));
  Check(solid.judged >= 1000 && solid.wrong == 0, std::format("a sky in a mirror on land, {}: {} of {} texels off RTXPT's matte colour (the worst by {:.2f} of eight bits' steps)", name, solid.wrong, solid.judged, solid.worst));
  Check(skies >= 1000 && wrong_skies == 0, std::format("a sky in the water, {}: {} of {} texels off RTXPT's matte colour (the worst by {:.2f} of eight bits' steps{})", name, wrong_skies, skies, worst_sky, eight_bits ? ", limit 0.61" : ""));
  Check(others >= 1000 && changed == 0, std::format("the water's third layer, {}: {} texels changed that keep their guides, of {} and of every motion and normal", name, changed, others));
  return all;
}

// Shine Detail alone at five roughnesses over a sky (0), a dull thing, a brighter one and a metal, in a frame without paths and without fog.
void Roughnesses(Card* card, DXGI_FORMAT colours) {
  constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
  constexpr std::array<uint8_t, 5> ROUGH = {0, 21, 38, 128, 255};
  constexpr std::array<float, 4> SHINE = {0.f, 0.04f, 0.3f, 0.95f};
  constexpr std::array<uint32_t, 3> TEXELS = {1, 4, 4};
  const std::array<ComPtr<ID3D12Resource>, 3> guides = {card->Texture(DXGI_FORMAT_R8_UNORM, false), card->Texture(colours, false), card->Texture(colours, false)};
  const auto depth = card->Texture(DXGI_FORMAT_R32_FLOAT, false);
  const bool eight_bits = colours == DXGI_FORMAT_R8G8B8A8_UNORM;
  std::array<Bytes, 3> before;
  for (size_t guide = 0; guide < guides.size(); ++guide) before[guide].resize(PIXELS * TEXELS[guide]);
  const auto pack = [&](float value, uint8_t* to) {
    if (eight_bits) {
      std::fill_n(to, 3, static_cast<uint8_t>((value * 255.f) + 0.5f));
      to[3] = 255;
      return;
    }
    DirectX::PackedVector::XMFLOAT3PK packed;
    DirectX::PackedVector::XMStoreFloat3PK(&packed, DirectX::XMVectorReplicate(value));
    std::memcpy(to, &packed.v, 4);
  };
  const auto part_of = [&](const Bytes& bytes, size_t pixel, size_t part) {
    if (eight_bits) return bytes[(pixel * 4) + part] / 255.;
    DirectX::PackedVector::XMFLOAT3PK packed;
    std::memcpy(&packed.v, &bytes[pixel * 4], 4);
    DirectX::XMFLOAT3 value;
    DirectX::XMStoreFloat3(&value, DirectX::PackedVector::XMLoadFloat3PK(&packed));
    return static_cast<double>(std::array{value.x, value.y, value.z}[part]);
  };
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    before[0][pixel] = ROUGH[pixel % 5];
    pack(0.5f, &before[1][pixel * 4]);
    pack(SHINE[(pixel / WIDTH) % 4], &before[2][pixel * 4]);
  }
  for (size_t guide = 0; guide < guides.size(); ++guide) card->Fill(guides[guide].Get(), before[guide], TEXELS[guide]);
  card->Fill(depth.Get(), Bytes(PIXELS * 4), 4);
  std::array<float, bridge::RR_LAST_CAMERA> camera = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
  camera[20] = 1.f / RECT_WIDTH;
  camera[21] = 1.f / RECT_HEIGHT;
  twattila::dlaa_helper::RrLastGuides last;
  last.Record(card->Device(), card->List(), 0, RECT_WIDTH, RECT_HEIGHT, {.parts = bridge::RR_LAST_ROUGHNESS, .camera = camera, .depth = depth.Get()}, guides[0].Get(), guides[1].Get(), guides[2].Get());
  const bool ran = card->Execute();
  std::array<Bytes, 3> after;
  for (size_t guide = 0; guide < guides.size(); ++guide) after[guide] = card->Read(guides[guide].Get(), TEXELS[guide]);
  size_t wrong = 0;
  size_t ends = 0;  // parts that end at 1
  size_t skies = 0;
  size_t changed = 0;
  std::string shown;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    const bool inside = pixel % WIDTH < RECT_WIDTH && pixel / WIDTH < RECT_HEIGHT;
    changed += std::memcmp(&after[2][pixel * 4], &before[2][pixel * 4], 4) != 0 && !inside ? 1 : 0;
    if (!inside) continue;
    const double factor = ShineFactor(before[0][pixel] / 255.);
    for (size_t part = 0; part < 3; ++part) {
      const double given = part_of(before[2], pixel, part);
      const double truth = std::min(given * factor, 1.);
      const double found = part_of(after[2], pixel, part);
      const double step = eight_bits ? 1. / 255. : std::ldexp(1., std::max(std::ilogb(std::max({truth, found, 1e-9})), -14) - (part == 2 ? 5 : 6));
      const bool right = given == 0. ? found == 0. : (given * factor > 1.001 ? found == 1. : std::abs(found - truth) <= step + (SHINE_ROUNDING * truth));
      wrong += right ? 0 : 1;
      ends += given * factor > 1.001 ? 1 : 0;
      skies += given == 0. ? 1 : 0;
    }
    if (pixel / WIDTH == 1 && pixel % WIDTH < 5) shown += std::format(" {:.3f}", part_of(after[2], pixel, 0) / part_of(before[2], pixel, 0));
  }
  const std::string name = eight_bits ? "R8G8B8A8_UNORM" : "R11G11B10_FLOAT";
  Check(ran && wrong == 0 && ends > 500 && skies > 1000, std::format("Shine Detail at five roughnesses, {}: {} parts off RTX Remix's line, {} must end at 1, {} of a sky stay 0; at .04 it lays{}", name, wrong, ends, skies, shown));
  Check(after[0] == before[0] && after[1] == before[1] && changed == 0, std::format("Shine Detail, {}: the roughness and the matte guide keep every byte, {} texels changed beside the rect", name, changed));
}

void Run(Card* card) {
  constexpr uint32_t FRAME = 500;
  constexpr uint32_t LATE = 8388608u + 41u;  // the stamp begins again
  Guides guides(card, 7, DXGI_FORMAT_R8G8B8A8_UNORM);
  const Planes first(card, FRAME, 11);
  const Planes late(card, LATE, 13);
  auto share = std::make_unique<PsrShare>();
  RrPsr psr;
  size_t wrong = guides.WrongAfter(&psr, nullptr, FRAME, nullptr, false);
  for (uint32_t frame = 0; frame < 10; ++frame) wrong += guides.WrongAfter(&psr, share.get(), FRAME, nullptr, frame % 2 == 0);
  Check(wrong == 0 && warnings == 0, std::format("ten frames without planes: {} texels changed, {} warnings", wrong, warnings));
  share->Set(first.Handles(card));
  wrong = guides.WrongAfter(&psr, share.get(), FRAME, &first, false);
  Check(wrong == 0 && guides.painted > 500, std::format("the planes after them: {} of {} texels wrong, {} with a record that must show", wrong, WIDTH * HEIGHT, guides.painted));
  Guides floats(card, 7, DXGI_FORMAT_R11G11B10_FLOAT);
  wrong = floats.WrongAfter(&psr, share.get(), FRAME, &first, false);
  Check(wrong == 0 && floats.painted > 500, std::format("the colour guides in R11G11B10_FLOAT: {} of {} texels wrong", wrong, WIDTH * HEIGHT));
  wrong = guides.WrongAfter(&psr, share.get(), FRAME, &first, true);
  Check(wrong == 0, std::format("the add-on's share as NVIDIA's motion: {} texels wrong", wrong));
  wrong = guides.WrongAfter(&psr, share.get(), FRAME + 2, nullptr, false) + guides.WrongAfter(&psr, share.get(), RrPsr::NO_FRAME, nullptr, false);
  Check(wrong == 0, std::format("a frame without new paths, and one without any: {} texels changed", wrong));
  // The scene's device lost: another object with planes of its own; the numbers go on.
  const uint64_t number = share->Number();
  share = std::make_unique<PsrShare>();
  share->Set(late.Handles(card));
  Check(share->Number() > number, "another scene's planes have another number");
  wrong = guides.WrongAfter(&psr, share.get(), LATE, &late, false);
  Check(wrong == 0, std::format("another scene's planes: {} texels wrong", wrong));
  // Ray Reconstruction's device lost: another object, the same planes.
  psr = RrPsr();
  wrong = guides.WrongAfter(&psr, share.get(), LATE, &late, true);
  Check(wrong == 0, std::format("Ray Reconstruction made again: {} texels wrong", wrong));
  share->Set({});
  wrong = guides.WrongAfter(&psr, share.get(), LATE, nullptr, false);
  Check(wrong == 0 && warnings == 0, std::format("no planes any more: {} texels changed, {} warnings", wrong, warnings));
  Check(card->DebugMessages() == 0, "the debug layer until here");
  PsrShare::Handles broken = first.Handles(card);
  CloseHandle(broken[2]);
  broken[2] = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  share->Set(broken);
  wrong = guides.WrongAfter(&psr, share.get(), FRAME, nullptr, false) + guides.WrongAfter(&psr, share.get(), FRAME, nullptr, false);
  Check(wrong == 0 && warnings == 1, std::format("planes that do not open: {} texels changed, {} warnings in two frames", wrong, warnings));
  card->ForgetMessages();  // the layer's own word on that handle
  share->Set(first.Handles(card));
  wrong = guides.WrongAfter(&psr, share.get(), FRAME, &first, false);
  Check(wrong == 0, std::format("the next ones: {} texels wrong", wrong));
  // Off and on. The first cycles settle what the driver keeps.
  DWORD handles = 0;
  uint64_t memory = 0;
  wrong = 0;
  for (uint32_t cycle = 0; cycle < 60; ++cycle) {
    if (cycle == 10) {
      GetProcessHandleCount(GetCurrentProcess(), &handles);
      memory = card->Memory();
    }
    share->Set({});
    wrong += guides.WrongAfter(&psr, share.get(), FRAME, nullptr, false);
    const Planes made(card, FRAME, 100 + cycle);
    share->Set(made.Handles(card));
    wrong += guides.WrongAfter(&psr, share.get(), FRAME, &made, false);
  }
  DWORD handles_after = 0;
  GetProcessHandleCount(GetCurrentProcess(), &handles_after);
  const int64_t grown = static_cast<int64_t>(card->Memory()) - static_cast<int64_t>(memory);
  Check(wrong == 0 && handles_after <= handles + 4 && grown < 8'000'000, std::format("50 times off and on: {} texels wrong, {} handles more, {:.1f} MB more on the card", wrong, static_cast<int64_t>(handles_after) - handles, static_cast<double>(grown) / 1e6));
  psr.Close();
}

}  // namespace

int main() {
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  Card card;
  if (!card.Create()) {
    Check(false, "the graphics card");
    return 1;
  }
  Run(&card);
  // The test's own line against the numbers worked out from RTX Remix's source before it was written (.15, .1, 1.5 at five roughnesses).
  constexpr std::array<std::array<double, 2>, 5> REMIX = {{{0., 4.743}, {0.0842, 1.897}, {0.15, 1.2}, {0.5, 0.323}, {1., 0.13}}};
  Check(std::ranges::all_of(REMIX, [](const std::array<double, 2>& row) { return std::abs(ShineFactor(row[0]) - row[1]) < 0.0006; }), "RTX Remix's factor: 4.743, 1.897, 1.200, .323 and .130 at roughness 0, .0842, .15, .5 and 1");
  for (const DXGI_FORMAT colours : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R11G11B10_FLOAT}) {
    const Bytes without = Water(&card, colours, Over::NOTHING);
    for (const Over over : {Over::FOG, Over::FOG_ALONE, Over::GRAY, Over::SHINE, Over::SHINE_ALONE, Over::SHINE_FOG}) Water(&card, colours, over);
    Roughnesses(&card, colours);
    const bool unmarked = Water(&card, colours, Over::UNMARKED) == without;
    const bool none = Water(&card, colours, Over::NO_NUMBERS) == without;
    Check(unmarked && none && !without.empty(), std::format("no fog, {}: the bytes as without the pass with numbers that have no mark ({}) and with none ({})",
                                                             colours == DXGI_FORMAT_R8G8B8A8_UNORM ? "R8G8B8A8_UNORM" : "R11G11B10_FLOAT", unmarked, none));
  }
  const uint64_t said = card.DebugMessages();
  Check(said == 0, std::format("the debug layer{}: {} messages", card.HasDebugLayer() ? "" : " (not on this PC)", said));
  std::printf("%d FAIL\n", failures);
  return (failures == 0) ? 0 : 1;
}
