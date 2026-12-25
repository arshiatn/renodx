/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Sky Debanding (row `sky_deband`, Off / Low / Medium / High): a game's sky picture filtered once into a 16-bit copy of its own
// (sky_clean.cs_5_0.hlsl: Google's Adaptive Debanding Filter, changed by us), which the game's own sky shader samples in its place. Off: the
// game's picture. The copy is made from the game's picture, 512 x 512 texels a frame, and shown when it is whole.
//
// A game's texture carries its record as private data, so the record ends with it on whatever thread that is, and an address used
// again never meets an old copy. The game's textures are never held or touched from here but at their own draws.
#pragma once

#include <windows.h>

#include <d3d11.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./compute_bindings.hpp"
#include "./output_bindings.hpp"

namespace twattila::sky_clean {

// A shader that draws a sky picture, and the pixel shader's slots of the picture and of its sampler.
struct SkyDraw {
  uint32_t shader_hash = 0;
  UINT view_slot = 0;
  UINT sampler_slot = 0;
};

// What a game hands in; all of it lives as long as the add-on.
struct Host {
  std::span<const SkyDraw> draws;
  const float* level = nullptr;  // the row: 0 off, 1 to 3
  // How often the filter runs, each time over its own result, limited from the file's codes: Google's once; twice where one round leaves
  // wide bands, as libplacebo's and mpv's debanding count iterations. [OURS OP-422: which game takes two, by its own sky files]
  uint32_t rounds = 1;
  std::span<const uint8_t> sums_code;    // sky_clean_sums.cs_5_0.hlsl
  std::span<const uint8_t> filter_code;  // sky_clean.cs_5_0.hlsl
};

constexpr UINT TILE = 512;
constexpr UINT LARGEST_WINDOW = 64;  // sky_clean.hlsli
constexpr UINT GROUP_LINES = 64;     // sky_clean_sums' group
constexpr UINT GROUP_TEXELS = 8;     // sky_clean's group, each way
constexpr uint64_t FRAMES_TO_NEXT_TRY = 600;  // after a copy without room: memory short for a moment does not cost a whole battle
// Test seam: the video memory left free beside the copies.
static UINT64 memory_kept_free = 256ull << 20;

// The filter's numbers at each level, from one number k. k = 1 (Low): Google's limits, for steps of one 8-bit code; above it steps of
// one and a half and two codes, for skies packed with 7 bits a colour.
// [OURS OP-423: k = 1.5 and 2: at 1 the night sky keeps its rings]
// [OURS OP-424: the grain's 0.25 and 0.5 codes: Google's 1 code shows on dark, stretched skies]
struct Strength {
  uint32_t variance_limit;  // 4 k^2
  float change_limit;       // 2 k
  uint32_t texture_limit;   // (12 k)^2
  float grain;
};
constexpr std::array<Strength, 4> STRENGTHS = {{
    {},
    {.variance_limit = 4, .change_limit = 2.f, .texture_limit = 144, .grain = 0.25f},
    {.variance_limit = 9, .change_limit = 3.f, .texture_limit = 324, .grain = 0.5f},
    {.variance_limit = 16, .change_limit = 4.f, .texture_limit = 576, .grain = 1.f},
}};

namespace internal {

using Microsoft::WRL::ComPtr;

// The shaders' SkyClean.
struct Constants {
  std::array<int32_t, 2> tile_origin;
  std::array<int32_t, 2> picture_size;
  int32_t border;
  int32_t side;
  uint32_t round_index;
  uint32_t round_count;
  uint32_t columns;
  uint32_t wraps;
  uint32_t srgb;
  uint32_t variance_limit;
  float change_limit;
  uint32_t texture_limit;
  float grain;
  float unused;
};
static_assert(sizeof(Constants) % 16 == 0);
constexpr UINT SUMS_BYTES = 24;   // the shaders' Sums
constexpr UINT TEXEL_BYTES = 20;  // the shaders' Texel

struct Copy {
  int level = 0;
  UINT64 bytes = 0;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11UnorderedAccessView> target;
  UINT tiles_done = 0;
};

// A game's sky texture. `ended` is set on any thread; the rest under State::mutex.
struct Picture {
  std::atomic_bool ended = false;
  ID3D11Resource* resource = nullptr;  // compared only
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;  // the view's
  D3D11_TEX2D_SRV mips = {};                 // the view's
  Copy shown;
  Copy making;
  int refused_level = 0;  // no room for its copy, not asked again before `next_try` (State::frame)
  uint64_t next_try = 0;
  uint64_t last_frame = 0;
  std::vector<reshade::api::command_list*> writing_lists;  // recorded a write to it, not yet run
};

// What the filter works with: the same for each picture, let go when none is being made.
struct Work {
  bool whole = false;
  ComPtr<ID3D11ComputeShader> sums;
  ComPtr<ID3D11ComputeShader> filter;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11UnorderedAccessView> sums_target;
  ComPtr<ID3D11UnorderedAccessView> texels_target;
};

struct State {
  std::shared_mutex mutex;
  Host host;
  ID3D11Device* device = nullptr;  // compared only
  std::vector<std::shared_ptr<Picture>> pictures;
  Work work;
  uint64_t frame = 0;
  bool worked = false;  // this frame's tile is done
  bool pinned = false;
  bool memory_logged = false;
  bool failure_logged = false;
};
static State state;
// How many there are: read without the lock at the game's writes.
static std::atomic_size_t known_pictures = 0;

// The record on the game's texture. Its last Release only sets a flag: it may come from inside one of our own D3D11 calls.
constexpr GUID PICTURE_RECORD = {0x5d0c1a52, 0x7b0e, 0x4c5f, {0x9a, 0x61, 0x3e, 0x27, 0x84, 0xd1, 0x0b, 0x96}};
class Record final : public IUnknown {
 public:
  explicit Record(std::shared_ptr<Picture> picture) : picture_(std::move(picture)) {}
  const std::shared_ptr<Picture>& Get() const { return picture_; }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
    if (object == nullptr) return E_POINTER;
    *object = nullptr;
    if (id != __uuidof(IUnknown)) return E_NOINTERFACE;
    AddRef();
    *object = static_cast<IUnknown*>(this);
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return references_.fetch_add(1, std::memory_order_relaxed) + 1; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG left = references_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (left == 0) {
      delete this;
    }
    return left;
  }

 private:
  ~Record() { picture_->ended.store(true, std::memory_order_release); }
  std::atomic<ULONG> references_ = 1;
  std::shared_ptr<Picture> picture_;
};

// Every copy and what makes them. Caller holds the mutex.
inline void LetGo() {
  for (const auto& picture : state.pictures) {
    picture->shown = {};
    picture->making = {};
    picture->refused_level = 0;
  }
  state.pictures.clear();
  state.work = {};
  known_pictures.store(0, std::memory_order_relaxed);
}

}  // namespace internal

// The clean copy to show in place of `view` at `level`, null while there is none; on the immediate context it goes on with the copy, one
// tile a frame. After a change of level the old one is shown until the new one is whole.
inline Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> CleanView(ID3D11DeviceContext* native, ID3D11ShaderResourceView* view, UINT sampler_slot,
                                                                  int level) {
  using internal::state;
  using Microsoft::WRL::ComPtr;
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
  view->GetDesc(&view_desc);
  if (view_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) return nullptr;
  bool srgb = false;
  switch (view_desc.Format) {
    case DXGI_FORMAT_BC1_UNORM_SRGB:
    case DXGI_FORMAT_BC2_UNORM_SRGB:
    case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC7_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
      srgb = true;
      break;
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC7_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
      break;
    default:
      return nullptr;  // its codes are not 8 bits: not read by this filter
  }
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());

  const std::unique_lock lock(state.mutex);
  if (state.device != device.Get()) {
    internal::LetGo();
    state.device = device.Get();
  }
  std::shared_ptr<internal::Picture> picture;
  ComPtr<IUnknown> found;
  UINT found_bytes = sizeof(IUnknown*);
  if (SUCCEEDED(resource->GetPrivateData(internal::PICTURE_RECORD, &found_bytes, found.GetAddressOf())) && found) {
    picture = static_cast<internal::Record*>(found.Get())->Get();
  } else {
    // The record's code stays loaded as long as the game's texture may.
    if (!std::exchange(state.pinned, true)) {
      HMODULE pinned = nullptr;
      GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&state), &pinned);
    }
    picture = std::make_shared<internal::Picture>();
    picture->resource = resource.Get();
    ComPtr<IUnknown> record;
    record.Attach(new internal::Record(picture));
    if (FAILED(resource->SetPrivateDataInterface(internal::PICTURE_RECORD, record.Get()))) return nullptr;
  }
  if (std::ranges::find(state.pictures, picture) == state.pictures.end()) {
    state.pictures.push_back(picture);
    internal::known_pictures.store(state.pictures.size(), std::memory_order_relaxed);
  }
  picture->last_frame = state.frame;
  internal::Copy& shown = picture->shown;
  internal::Copy& making = picture->making;
  const D3D11_TEX2D_SRV& mips = view_desc.Texture2D;
  if (picture->format != view_desc.Format || picture->mips.MostDetailedMip != mips.MostDetailedMip || picture->mips.MipLevels != mips.MipLevels) {
    shown = {};
    making = {};
    picture->refused_level = 0;
    picture->format = view_desc.Format;
    picture->mips = mips;
  }
  if (shown.level == level) {
    making = {};  // of a level left again
    return shown.view;
  }
  const bool waits = (picture->refused_level == level && state.frame < picture->next_try);
  if (waits || state.worked || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return shown.view;
  state.worked = true;

  D3D11_TEXTURE2D_DESC game_desc = {};
  static_cast<ID3D11Texture2D*>(resource.Get())->GetDesc(&game_desc);
  const UINT width = std::max(1u, game_desc.Width >> mips.MostDetailedMip);
  const UINT height = std::max(1u, game_desc.Height >> mips.MostDetailedMip);
  const UINT levels = std::min(mips.MipLevels, game_desc.MipLevels - mips.MostDetailedMip);
  const internal::Host& host = state.host;
  const UINT border = LARGEST_WINDOW * host.rounds;
  const UINT side = TILE + (2 * border);
  internal::Work& work = state.work;

  if (making.level != level) {
    making = {};
    const auto refuse = [&](bool* logged, const char* reason) {
      making = {};
      picture->refused_level = level;
      picture->next_try = state.frame + FRAMES_TO_NEXT_TRY;
      if (!std::exchange(*logged, true)) {
        renodx::utils::log::w(std::format("[Total War] Sky Debanding: {}, the game's own sky picture stays ({} x {}).", reason, width, height));
      }
      return shown.view;
    };
    for (UINT mip = 0; mip < levels; ++mip) {
      making.bytes += UINT64{8} * std::max(1u, width >> mip) * std::max(1u, height >> mip);
    }
    // Room in the video memory: copies of skies not drawn now go first, the one unseen longest first, then this one's old level.
    // A Windows without the budget: no question.
    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIAdapter3> memory_adapter;
    DXGI_QUERY_VIDEO_MEMORY_INFO memory = {};
    if (SUCCEEDED(device.As(&dxgi_device)) && SUCCEEDED(dxgi_device->GetAdapter(adapter.GetAddressOf())) && SUCCEEDED(adapter.As(&memory_adapter))
        && SUCCEEDED(memory_adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memory))) {
      while (memory.CurrentUsage + making.bytes + memory_kept_free > memory.Budget) {
        internal::Picture* unseen = nullptr;
        for (const auto& other : state.pictures) {
          const bool drawn_now = (other->last_frame + 1 >= state.frame);
          if (!other->shown.view || (drawn_now && other != picture)) continue;
          if (unseen == nullptr || other->last_frame < unseen->last_frame) {
            unseen = other.get();
          }
        }
        if (unseen == nullptr) return refuse(&state.memory_logged, "no video memory left for the clean copy");
        memory.CurrentUsage -= std::min(memory.CurrentUsage, unseen->shown.bytes);
        unseen->shown = {};
      }
    }

    const auto make_target = [&](UINT stride, ComPtr<ID3D11UnorderedAccessView>* target) {
      const D3D11_BUFFER_DESC desc = {
          .ByteWidth = side * side * stride,
          .Usage = D3D11_USAGE_DEFAULT,
          .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
          .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
          .StructureByteStride = stride,
      };
      ComPtr<ID3D11Buffer> buffer;
      return SUCCEEDED(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()))
             && SUCCEEDED(device->CreateUnorderedAccessView(buffer.Get(), nullptr, target->ReleaseAndGetAddressOf()));
    };
    const D3D11_BUFFER_DESC constants_desc = {
        .ByteWidth = sizeof(internal::Constants),
        .Usage = D3D11_USAGE_DYNAMIC,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
    };
    const D3D11_TEXTURE2D_DESC copy_desc = {
        .Width = width,
        .Height = height,
        .MipLevels = levels,
        .ArraySize = 1,
        .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
        .SampleDesc = {.Count = 1},
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_RENDER_TARGET,
        .MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS,
    };
    if (!work.whole) {
      work.whole = SUCCEEDED(device->CreateComputeShader(host.sums_code.data(), host.sums_code.size(), nullptr, work.sums.ReleaseAndGetAddressOf()))
                   && SUCCEEDED(device->CreateComputeShader(host.filter_code.data(), host.filter_code.size(), nullptr, work.filter.ReleaseAndGetAddressOf()))
                   && SUCCEEDED(device->CreateBuffer(&constants_desc, nullptr, work.constants.ReleaseAndGetAddressOf()))
                   && make_target(internal::SUMS_BYTES, &work.sums_target) && make_target(internal::TEXEL_BYTES, &work.texels_target);
    }
    ComPtr<ID3D11Texture2D> texture;
    if (!work.whole || FAILED(device->CreateTexture2D(&copy_desc, nullptr, texture.GetAddressOf()))
        || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, making.view.GetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(texture.Get(), nullptr, making.target.GetAddressOf()))) {
      return refuse(&state.failure_logged, "the clean copy could not be made");
    }
    making.level = level;
    picture->refused_level = 0;
  }

  ComPtr<ID3D11SamplerState> sampler;
  native->PSGetSamplers(sampler_slot, 1, sampler.GetAddressOf());
  D3D11_SAMPLER_DESC sampler_desc = {.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP};
  if (sampler) {
    sampler->GetDesc(&sampler_desc);
  }
  const UINT tiles_across = (width + TILE - 1) / TILE;
  const Strength& strength = STRENGTHS[level];
  internal::Constants constants = {
      .tile_origin = {static_cast<int32_t>((making.tiles_done % tiles_across) * TILE), static_cast<int32_t>((making.tiles_done / tiles_across) * TILE)},
      .picture_size = {static_cast<int32_t>(width), static_cast<int32_t>(height)},
      .border = static_cast<int32_t>(border),
      .side = static_cast<int32_t>(side),
      .round_count = host.rounds,
      .wraps = (sampler_desc.AddressU == D3D11_TEXTURE_ADDRESS_WRAP) ? 1u : 0u,
      .srgb = srgb ? 1u : 0u,
      .variance_limit = strength.variance_limit,
      .change_limit = strength.change_limit,
      .texture_limit = strength.texture_limit,
      .grain = strength.grain,
  };
  const PredicateOff predicate(native);
  const OutputsOff outputs(native);
  const ComputeBindings<1, 1, 3> game_bindings(native);
  const auto dispatch = [&](ID3D11ComputeShader* shader, UINT groups_x, UINT groups_y) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(native->Map(work.constants.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;  // a removed device
    *static_cast<internal::Constants*>(mapped.pData) = constants;
    native->Unmap(work.constants.Get(), 0);
    native->CSSetShader(shader, nullptr, 0);
    native->Dispatch(groups_x, groups_y, 1);
  };
  const std::array<ID3D11UnorderedAccessView*, 3> targets = {making.target.Get(), work.sums_target.Get(), work.texels_target.Get()};
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(targets.size()), targets.data(), nullptr);
  native->CSSetShaderResources(0, 1, &view);
  native->CSSetConstantBuffers(0, 1, work.constants.GetAddressOf());
  for (UINT round = 0; round < host.rounds; ++round) {
    constants.round_index = round;
    const UINT summed = side - (2 * LARGEST_WINDOW * round);
    for (const uint32_t columns : {0u, 1u}) {
      constants.columns = columns;
      dispatch(work.sums.Get(), (summed + GROUP_LINES - 1) / GROUP_LINES, 1);
    }
    const UINT groups = (summed - (2 * LARGEST_WINDOW)) / GROUP_TEXELS;
    dispatch(work.filter.Get(), groups, groups);
  }
  ++making.tiles_done;
  if (making.tiles_done < tiles_across * ((height + TILE - 1) / TILE)) return shown.view;

  if (levels > 1) {
    // Off the compute stage first: the mips are drawn into the copy.
    constexpr std::array<ID3D11UnorderedAccessView*, 3> NO_TARGETS = {};
    native->CSSetUnorderedAccessViews(0, static_cast<UINT>(NO_TARGETS.size()), NO_TARGETS.data(), nullptr);
    native->GenerateMips(making.view.Get());
  }
  renodx::utils::log::i(std::format("[Total War] Sky Debanding: a clean copy of the sky is ready ({} x {}, {} mips, level {}, {} MB).", width, height,
                                    levels, level, making.bytes / 1'000'000));
  making.target.Reset();
  shown = std::exchange(making, {});
  return shown.view;
}

// The row's draws (callback data: their SkyDraw). Put back in finalize: it runs behind a skipped draw too.
constexpr auto OnSkyDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const int level = static_cast<int>(*internal::state.host.level);
  if (level == 0 || command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  const SkyDraw& draw = command.template GetCallbackData<SkyDraw>();
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> game_view;
  native->PSGetShaderResources(draw.view_slot, 1, game_view.GetAddressOf());
  if (!game_view) return {};
  const auto clean_view = CleanView(native, game_view.Get(), draw.sampler_slot, level);
  if (!clean_view) return {};
  native->PSSetShaderResources(draw.view_slot, 1, clean_view.GetAddressOf());
  return {
      .post_data = game_view.Detach(),
      .finalize_callback = [](Context& drawn, const void* data) {
        auto* drawn_native = reinterpret_cast<ID3D11DeviceContext*>(drawn.cmd_list->get_native());
        renodx::utils::directx::TryNativeFromReShadeProxy(&drawn_native);
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
        view.Attach(static_cast<ID3D11ShaderResourceView*>(const_cast<void*>(data)));
        drawn_native->PSSetShaderResources(drawn.template GetCallbackData<SkyDraw>().view_slot, 1, view.GetAddressOf());
      },
  };
};

namespace internal {

// The next frame's tile is free again; the records of ended textures go, and with the row Off every copy.
inline void OnPresent(reshade::api::command_queue*, reshade::api::swapchain*, const reshade::api::rect*, const reshade::api::rect*, uint32_t,
                      const reshade::api::rect*) {
  const std::unique_lock lock(state.mutex);
  ++state.frame;
  state.worked = false;
  if (state.pictures.empty()) return;
  if (static_cast<int>(*state.host.level) == 0) {
    LetGo();
    return;
  }
  std::erase_if(state.pictures, [](const auto& picture) { return picture->ended.load(std::memory_order_acquire); });
  known_pictures.store(state.pictures.size(), std::memory_order_relaxed);
  if (std::ranges::none_of(state.pictures, [](const auto& picture) { return picture->making.view != nullptr; })) {
    state.work = {};
  }
}

inline void OnDestroyDevice(reshade::api::device* device) {
  const std::unique_lock lock(state.mutex);
  if (state.device == reinterpret_cast<ID3D11Device*>(device->get_native())) {
    LetGo();
    state.device = nullptr;
  }
}

// The game writes `resource`: a copy made from it is out of date, now or, from a deferred context, when its list runs. No list: the
// immediate context's.
inline void OnWritten(reshade::api::command_list* cmd_list, uint64_t resource) {
  if (known_pictures.load(std::memory_order_relaxed) == 0) return;
  const std::unique_lock lock(state.mutex);
  // An ended texture's address may be another's by now.
  const auto picture = std::ranges::find_if(state.pictures, [&](const auto& known) {
    return known->resource == reinterpret_cast<ID3D11Resource*>(resource) && !known->ended.load(std::memory_order_acquire);
  });
  if (picture == state.pictures.end()) return;
  bool at_once = true;
  if (cmd_list != nullptr) {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    ComPtr<ID3D11DeviceContext> context;  // a finished command list is none
    at_once = SUCCEEDED(static_cast<IUnknown*>(native)->QueryInterface(IID_PPV_ARGS(context.GetAddressOf())))
              && context->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE;
  }
  if (at_once) {
    (*picture)->shown = {};
    (*picture)->making = {};
  } else {
    (*picture)->writing_lists.push_back(cmd_list);
  }
}
inline bool OnCopyResource(reshade::api::command_list* cmd_list, reshade::api::resource, reshade::api::resource dest) {
  OnWritten(cmd_list, dest.handle);
  return false;
}
inline bool OnCopyTexture(reshade::api::command_list* cmd_list, reshade::api::resource, uint32_t, const reshade::api::subresource_box*,
                          reshade::api::resource dest, uint32_t, const reshade::api::subresource_box*, reshade::api::filter_mode) {
  OnWritten(cmd_list, dest.handle);
  return false;
}
inline bool OnUpdateTextureCommand(reshade::api::command_list* cmd_list, const reshade::api::subresource_data&, reshade::api::resource dest, uint32_t,
                                   const reshade::api::subresource_box*) {
  OnWritten(cmd_list, dest.handle);
  return false;
}
inline bool OnUpdateTexture(reshade::api::device*, const reshade::api::subresource_data&, reshade::api::resource dest, uint32_t,
                            const reshade::api::subresource_box*) {
  OnWritten(nullptr, dest.handle);
  return false;
}
inline void OnUnmapTexture(reshade::api::device*, reshade::api::resource resource, uint32_t) {
  OnWritten(nullptr, resource.handle);
}
inline bool OnGenerateMips(reshade::api::command_list* cmd_list, reshade::api::resource_view view) {
  if (view.handle != 0 && known_pictures.load(std::memory_order_relaxed) != 0) {
    ComPtr<ID3D11Resource> resource;
    reinterpret_cast<ID3D11View*>(view.handle)->GetResource(resource.GetAddressOf());
    OnWritten(cmd_list, reinterpret_cast<uint64_t>(resource.Get()));
  }
  return false;
}
// A deferred context's list finished (into `cmd_list`, the list itself) or run (on `cmd_list`, a context).
inline void OnExecuteList(reshade::api::command_list* cmd_list, reshade::api::command_list* secondary) {
  if (known_pictures.load(std::memory_order_relaxed) == 0) return;
  std::vector<uint64_t> written;
  {
    const std::unique_lock lock(state.mutex);
    for (const auto& picture : state.pictures) {
      if (std::erase(picture->writing_lists, secondary) != 0) {
        written.push_back(reinterpret_cast<uint64_t>(picture->resource));
      }
    }
  }
  for (const uint64_t resource : written) {
    OnWritten(cmd_list, resource);
  }
}

template <bool ON>
void SetEvents() {
  const auto set = []<reshade::addon_event EVENT>(typename reshade::addon_event_traits<EVENT>::decl callback) {
    if constexpr (ON) {
      reshade::register_event<EVENT>(callback);
    } else {
      reshade::unregister_event<EVENT>(callback);
    }
  };
  set.template operator()<reshade::addon_event::present>(OnPresent);
  set.template operator()<reshade::addon_event::destroy_device>(OnDestroyDevice);
  set.template operator()<reshade::addon_event::copy_resource>(OnCopyResource);
  set.template operator()<reshade::addon_event::copy_texture_region>(OnCopyTexture);
  set.template operator()<reshade::addon_event::update_texture_region>(OnUpdateTexture);
  set.template operator()<reshade::addon_event::update_texture_region_command>(OnUpdateTextureCommand);
  set.template operator()<reshade::addon_event::unmap_texture_region>(OnUnmapTexture);
  set.template operator()<reshade::addon_event::generate_mipmaps>(OnGenerateMips);
  set.template operator()<reshade::addon_event::execute_secondary_command_list>(OnExecuteList);
}

}  // namespace internal

inline void Install(const Host& host) {
  internal::state.host = host;
  for (const SkyDraw& draw : host.draws) {
    renodx::utils::command_action::Register(
        OnSkyDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
  }
  internal::SetEvents<true>();
}
inline void Uninstall() {
  internal::SetEvents<false>();
  renodx::utils::command_action::Unregister(OnSkyDraw);
  const std::unique_lock lock(internal::state.mutex);
  internal::LetGo();
}

}  // namespace twattila::sky_clean
