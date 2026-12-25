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
// Two programs more, each with a planted fault that the check it names must see: CONTROL_PSR_FRAME_BEFORE (the frame's number of one
// frame earlier: nothing painted) and CONTROL_PSR_NONE_IS_A_FAULT (no planes yet taken for a fault: nothing painted after the ten frames).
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

#include "../../src/games/twattila/dlaa_helper/rr_psr.hpp"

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
using twattila::dlaa_helper::PsrShare;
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

  // rt_pt_psr.hlsli's formats (rt_d3d12.hpp PT_PSR_FORMATS). By pixel, in turns: this frame's record four times, another frame's, water's.
  Planes(Card* card, uint32_t frame, uint32_t seed) {
    const auto stamp = static_cast<float>((frame % 8388608u) + 1u);
    for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
      const auto number = [&] { return static_cast<float>(Random(&seed) % 2048u) / 64.f; };
      const size_t kind = pixel % 6;
      motion.push_back({number() - 16.f + 0.0123f, number() - 16.f, number(), kind == 4 ? stamp - 1.f : (kind == 5 ? -stamp : stamp)});
      const float up = static_cast<float>(Random(&seed) % 1024u) / 1024.f;
      normal.push_back({up, -up, 0.5f, static_cast<float>(Random(&seed) % 256u) / 255.f});
      albedo.push_back(Random(&seed) * 257u);
      specular.push_back(Random(&seed) * 263u);
    }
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
        const auto colour = [&](Kind guide, uint32_t packed) {
          const std::array<double, 4> parts = {(packed & 2047u) / 2047., ((packed >> 11) & 2047u) / 2047., (packed >> 22) / 1023., 1.};
          if (guides_[guide].format == DXGI_FORMAT_R11G11B10_FLOAT) {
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
  const uint64_t said = card.DebugMessages();
  Check(said == 0, std::format("the debug layer{}: {} messages", card.HasDebugLayer() ? "" : " (not on this PC)", said));
  std::printf("%d FAIL\n", failures);
  return (failures == 0) ? 0 : 1;
}
