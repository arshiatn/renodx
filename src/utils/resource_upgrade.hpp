#pragma once

#include <d3d11.h>
#include <d3d11_1.h>
#include <d3d12.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <include/reshade.hpp>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <shared_mutex>
#include <span>
#include <sstream>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "./command_action.hpp"
#include "./cross_addon.hpp"
#include "./data.hpp"
#include "./descriptor.hpp"
#include "./eight_bit_copy_shaders.h"
#include "./log.hpp"
#include "./opengl.hpp"
#include "./resource.hpp"
#include "./swapchain.hpp"

namespace renodx::utils::resource::upgrade {

struct BoundDescriptorInfo {
  reshade::api::shader_stage stages;
  reshade::api::pipeline_layout layout;
  uint32_t first;
  uint32_t count;
  std::vector<reshade::api::descriptor_table> tables;
};

struct PushDescriptorInfo {
  reshade::api::shader_stage stages;
  reshade::api::pipeline_layout layout;
  uint32_t layout_param;
  reshade::api::descriptor_table_update update;
};

struct HeapDescriptorInfo {
  std::vector<reshade::api::descriptor_table_update> updates;
  uint64_t replacement_descriptor_handle;
  bool is_active;
};

struct __declspec(uuid("72c2182f-dbf5-42b6-a4d5-ee8de408402d")) DeviceData {
  std::shared_mutex mutex;
  std::vector<renodx::utils::resource::ResourceUpgradeInfo> upgrade_infos;
  std::vector<std::atomic<uint32_t>> upgrade_counts;
  std::vector<std::atomic<bool>> upgrade_completed;
  reshade::api::resource_desc back_buffer_desc;
  std::atomic<bool> resource_upgrade_finished = false;
  std::unordered_map<uint64_t, std::unordered_map<uint32_t, HeapDescriptorInfo*>> heap_descriptor_infos;
  bool supports_vulkan_blit = false;
  // Fallbacks keyed by original application texture handle; values are old-format conversion images.
  cross_addon::parallel_node_hash_map<uint64_t, reshade::api::resource, std::shared_mutex>
      texture_transfer_bridges;
};

// Why DrawConvertedCopy leaves a copy to the application: each kind is logged once a ConvertedCopyState.
enum class CopyRefusal : uint8_t {
  ARRAY_OR_VOLUME,
  MULTISAMPLED_COPY,
  SIZES,
  MIPS,
  NO_SHADER_RESOURCE,
  SAMPLE_COUNT,
  FAILED_STEP,
};

// One kind of the converted copies (D3D11): a direction, or the resolve. The textures stay while every frame draws one and
// go at the first present without.
struct ConvertedCopyState {
  Microsoft::WRL::ComPtr<ID3D11Texture2D> readable;
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> readable_view;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> target;
  Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target_view;
  bool logged_copy = false;
  // A bit a CopyRefusal.
  uint32_t logged_refusals = 0u;
  // The application's textures of the last copy drawn since the last present.
  reshade::api::resource drawn_source = {0u};
  reshade::api::resource drawn_dest = {0u};
};

// The D3D11 objects of DrawToEightBit (copies and resolves) and DrawFromEightBit. A new uuid with each change of layout:
// an add-on of an older build keeps its own.
struct __declspec(uuid("c6394280-f8bd-4917-81ae-9e60993b51b5")) EightBitCopyData {
  std::shared_mutex mutex;
  Microsoft::WRL::ComPtr<ID3D11VertexShader> vertex_shader;
  Microsoft::WRL::ComPtr<ID3D11PixelShader> pixel_shader;
  Microsoft::WRL::ComPtr<ID3D11PixelShader> sample_pixel_shader;
  ConvertedCopyState to_eight_bit;
  ConvertedCopyState from_eight_bit;
  ConvertedCopyState resolve_to_eight_bit;
  // Below feature level 10_1: eight_bit_copy_shaders::SAMPLE_MASK_PIXEL_SHADERS' shaders, and the index of their sample.
  std::array<Microsoft::WRL::ComPtr<ID3D11PixelShader>, eight_bit_copy_shaders::SAMPLE_MASK_PIXEL_SHADERS.size()>
      sample_mask_pixel_shaders;
  Microsoft::WRL::ComPtr<ID3D11Buffer> sample_index_buffer;

  std::array<ConvertedCopyState*, 3> States() { return {&to_eight_bit, &from_eight_bit, &resolve_to_eight_bit}; }
};

struct __declspec(uuid("0a2b51ad-ef13-4010-81a4-37a4a0f857a6")) CommandListData {
  std::vector<BoundDescriptorInfo> unbound_descriptors;
  std::vector<PushDescriptorInfo> unpushed_updates;
  uint8_t pass_count = 0;
  std::vector<reshade::api::render_pass_render_target_desc> pending_render_pass_render_targets;
  std::optional<reshade::api::render_pass_depth_stencil_desc> pending_render_pass_depth_stencil;
};

struct __declspec(uuid("1d1ad3fa-98f4-4496-9a3d-1da0104d62ab")) SharedData {
  bool use_resource_cloning = false;
  bool use_auto_cloning = false;
  renodx::utils::resource::ResourceUpgradeInfo auto_upgrade_target = {
      .new_format = reshade::api::format::r16g16b16a16_float,
      .use_resource_view_cloning_and_upgrade = true,
  };
};

struct ResourceCloneOptions {
  bool require_enabled = true;
  bool allow_create = true;
  bool activate = false;
};

using ResourceViewCloneOptions = ResourceCloneOptions;

static cross_addon::Shared<SharedData> shared;

static bool use_resource_cloning = false;
static bool use_resource_cloning_dx12_only = false;
static bool use_auto_cloning = false;
// Allow eligible Vulkan clone bases to handle old-format buffer transfers without a private bridge.
static bool use_vulkan_copy_usage = true;
enum class VulkanBufferTextureTransferMode {
  DISABLED,
  BUFFER_CLONE,
  TEXTURE_BRIDGE,
};
static VulkanBufferTextureTransferMode vulkan_buffer_texture_transfer_mode =
    VulkanBufferTextureTransferMode::TEXTURE_BRIDGE;
static renodx::utils::resource::ResourceUpgradeInfo auto_upgrade_target = {
    .new_format = reshade::api::format::r16g16b16a16_float,
    .use_resource_view_cloning_and_upgrade = true,
};

static thread_local renodx::utils::resource::ResourceUpgradeInfo* local_applied_target = nullptr;
static thread_local renodx::utils::resource::ResourceUpgradeInfo* local_applied_clone_target = nullptr;
// An in-place rule's match that keeps its format (CPU-readable): OnInitResourceInfo gives it the rule's tag.
static thread_local renodx::utils::resource::ResourceUpgradeInfo* local_kept_target = nullptr;
static thread_local std::optional<reshade::api::swapchain_desc> upgraded_swapchain_desc;
static thread_local std::optional<reshade::api::resource> local_original_resource;
static thread_local std::optional<reshade::api::resource_desc> local_original_resource_desc;
static thread_local std::optional<reshade::api::resource_view_desc> local_original_resource_view_desc;

static thread_local std::optional<ResourceViewInfo> pending_dx12_clone_resource_view_info;

template <typename ViewHandles>
inline void UpdateResourceViewsCloneState(
    const ViewHandles& view_handles,
    const bool enabled,
    const bool can_deactivate,
    utils::resource::ResourceUpgradeInfo* clone_target = nullptr) {
  for (const auto view_handle : view_handles) {
    if (view_handle == 0u) continue;
    utils::resource::UpdateResourceViewInfo({view_handle}, [enabled, can_deactivate, clone_target](utils::resource::ResourceViewInfo* view_info) {
      if (view_info->destroyed || view_info->is_clone) return;
      view_info->clone_enabled = enabled;
      view_info->clone_can_deactivate = can_deactivate;
      if (clone_target != nullptr) {
        view_info->clone_target = clone_target;
      }
    });
  }
}

struct PendingResourceDestroyKey {
  reshade::api::device* device;
  reshade::api::resource resource;

  bool operator<(const PendingResourceDestroyKey& other) const {
    if (std::less<reshade::api::device*>{}(device, other.device)) return true;
    if (std::less<reshade::api::device*>{}(other.device, device)) return false;
    return resource.handle < other.resource.handle;
  }
};

struct PendingResourceViewDestroyKey {
  reshade::api::device* device;
  reshade::api::resource_view view;

  bool operator<(const PendingResourceViewDestroyKey& other) const {
    if (std::less<reshade::api::device*>{}(device, other.device)) return true;
    if (std::less<reshade::api::device*>{}(other.device, device)) return false;
    return view.handle < other.view.handle;
  }
};

static thread_local std::set<PendingResourceDestroyKey> pending_resource_destroys;
static thread_local std::set<PendingResourceViewDestroyKey> pending_resource_view_destroys;
static thread_local std::vector<uint64_t> pending_resource_view_clone_states;

static bool CanDestroyResourcesForDevice(const reshade::api::device* device) {
  if (device == nullptr) return false;
  if (device->get_api() != reshade::api::device_api::opengl) return true;

  // Some OpenGL games destroy the ReShade runtime after clearing and deleting
  // the current context. Do not call into the OpenGL driver to release cloned
  // resources in that state; the context teardown owns those objects already.
  return false;
}

inline bool ActivateCloneHotSwap(
    reshade::api::device* device,
    const reshade::api::resource_view& resource_view) {
  if (resource_view.handle == 0u) return false;
  const auto resource = utils::resource::GetResourceFromView(device, resource_view);
  if (resource.handle == 0u) {
    std::stringstream s;
    s << "utils::resource::upgrade::ActivateCloneHotSwap(no handle for view ";
    s << PRINT_PTR(resource_view.handle);
    s << ")";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
    return false;
  }

  bool clone_enabled = false;
  bool has_clone_target = false;
  bool can_hot_swap = false;
#ifdef DEBUG_LEVEL_1
  bool is_swap_chain = false;
  reshade::api::resource tracked_resource = resource;
#endif
  const auto found_resource_info = utils::resource::GetResourceInfo(resource, [&](const utils::resource::ResourceInfo& info) {
    clone_enabled = info.clone_enabled;
    has_clone_target = info.clone_target != nullptr;
    can_hot_swap = info.clone_target != nullptr && info.clone_target->use_resource_view_hot_swap;
#ifdef DEBUG_LEVEL_1
    is_swap_chain = info.is_swap_chain;
    tracked_resource = info.resource;
#endif
  });
  if (!found_resource_info || clone_enabled) return false;
  if (!has_clone_target || !can_hot_swap) {
#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::ActivateCloneHotSwap(";
    if (is_swap_chain) {
      s << ("backbuffer ");
    }
    s << (has_clone_target ? "hot swap not enabled " : "not cloned ");
    s << PRINT_PTR(tracked_resource.handle);
    s << ")";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
#endif
    return false;
  }

  bool activated = false;
  std::vector<uint64_t> view_handles;
  utils::resource::ResourceUpgradeInfo* clone_target = nullptr;
  utils::resource::UpdateResourceInfo(resource, [&](utils::resource::ResourceInfo* info) {
    if (info->clone_enabled) return;
    if (info->clone_target == nullptr || !info->clone_target->use_resource_view_hot_swap) {
      return;
    }
    clone_target = info->clone_target;

#ifdef DEBUG_LEVEL_1
    {
      std::stringstream s;
      s << "utils::resource::upgrade::ActivateCloneHotSwap(activating res: ";
      s << PRINT_PTR(info->resource.handle);
      s << " => clone: ";
      s << PRINT_PTR(info->clone.handle);
      s << ")";
      reshade::log::message(reshade::log::level::warning, s.str().c_str());
    }

#endif
    info->clone_enabled = true;
    info->clone_can_deactivate = true;
    view_handles.assign(info->resource_view_handles.begin(), info->resource_view_handles.end());
    activated = true;
  });
  if (activated) {
    UpdateResourceViewsCloneState(view_handles, true, true, clone_target);
  }

  return activated;
}

inline bool DeactivateCloneHotSwap(
    reshade::api::device* device,
    const reshade::api::resource_view& resource_view) {
  const auto resource = utils::resource::GetResourceFromView(device, resource_view);
  if (resource.handle == 0u) {
    std::stringstream s;
    s << "utils::resource::upgrade::DeactivateCloneHotSwap(no handle for view ";
    s << PRINT_PTR(resource_view.handle);
    s << ")";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
    return false;
  }

  bool deactivated = false;
  std::vector<uint64_t> view_handles;
  utils::resource::UpdateResourceInfo(resource, [&](utils::resource::ResourceInfo* info) {
    if (!info->clone_can_deactivate) return;
    if (!info->clone_enabled) return;
    info->clone_enabled = false;
    info->clone_can_deactivate = false;
    view_handles.assign(info->resource_view_handles.begin(), info->resource_view_handles.end());
    deactivated = true;
  });
  if (deactivated) {
    UpdateResourceViewsCloneState(view_handles, false, false);
  }

  return deactivated;
}

static bool FlushResourceViewInDescriptorTable(
    reshade::api::device* device,
    const reshade::api::resource& resource) {
  return true;
}

// What an upgrade to `target` adds to a texture's usage. Not unordered access where it has samples: D3D11 makes no such texture (D3D11.3
// functional spec 5.3.9; NVIDIA's KickstartRT_Sample_Main.cpp:142, `isUAV = sampleCount == 1`), D3D12 only where the device reports
// WriteableMSAATexturesSupported.
inline uint32_t AddedUsage(
    const utils::resource::ResourceUpgradeInfo& target,
    const reshade::api::resource_desc& desc,
    const reshade::api::device* device) {
  uint32_t added = target.usage_set & ~target.usage_unset;
  if (desc.texture.samples > 1u && device->get_api() != reshade::api::device_api::vulkan) {
    added &= ~static_cast<uint32_t>(reshade::api::resource_usage::unordered_access);
  }
  return added;
}

inline uint32_t BufferBitDepthUpsizeRatio(const utils::resource::ResourceUpgradeInfo* clone_target) {
  if (clone_target == nullptr) return 0u;
  const auto old_format_bit_depth = reshade::api::format_bit_depth(clone_target->old_format);
  const auto new_format_bit_depth = reshade::api::format_bit_depth(clone_target->new_format);
  if (old_format_bit_depth == 0u || new_format_bit_depth == 0u) return 0u;
  const auto bit_depth_ratio = (new_format_bit_depth + old_format_bit_depth - 1u) / old_format_bit_depth;
  if (bit_depth_ratio <= 1u) return 0u;
  return bit_depth_ratio;
}

// A texture the CPU reads (a staging or read-back one: a screenshot, a thumbnail, a cursor pick). The application copies
// into it and maps it, so the copy has to land in the texture itself: it never gets a clone. DrawToEightBit and
// DrawFromEightBit convert copies between it and an upgraded texture: on D3D11, for the 8- and 10-bit formats and
// R11G11B10_FLOAT. On D3D9, D3D10 and D3D12 and for other formats they stay without a conversion (LogUnconvertedCopy).
// Not told: Vulkan's host-visible images. ReShade names no heap for an image there (its memory is bound later), nor its
// tiling, so one that matches a rule still gets a clone.
// A null resource: at creation (OnCreateResource's in-place rules), before the object exists. The CPU maps (D3D11.3
// functional spec 5.6.1) or locks a texture in its own format, so each of these keeps the format the application asked
// for, its in-place rule unapplied (one warning a process): D3D11 staging, and default memory with a CPU access flag of
// either kind; D3D9 SCRATCH and SYSTEMMEM, a dynamic texture, a lockable render target and an off-screen plain surface;
// D3D12 custom heaps, the GPU upload heap and reserved textures. The cost: those stay at the application's format, a
// lockable render target the application never locks too.
inline bool IsCpuReadableTexture(
    reshade::api::device* device,
    const reshade::api::resource& resource,
    const reshade::api::resource_desc& desc) {
  if (desc.type == reshade::api::resource_type::buffer) return false;
  switch (desc.heap) {
    case reshade::api::memory_heap::gpu_to_cpu:
    case reshade::api::memory_heap::cpu_only:  // D3D10 / D3D11: staging the CPU writes, or both; D3D9: D3DPOOL_SCRATCH
      return true;
    case reshade::api::memory_heap::cpu_to_gpu:
      // D3D9: D3DPOOL_SYSTEMMEM, where GetRenderTargetData writes, and a one-level D3DUSAGE_DYNAMIC texture.
      return device->get_api() == reshade::api::device_api::d3d9;
    case reshade::api::memory_heap::gpu_only:
      // D3D9's default pool: a lockable render target and a dynamic texture (ReShade's flag for both), and an off-screen
      // plain surface, which is always lockable. ReShade never calls a back buffer lockable: it stays cloneable.
      return device->get_api() == reshade::api::device_api::d3d9
             && (renodx::utils::bitwise::HasFlag(desc.flags, reshade::api::resource_flags::dynamic)
                 || (desc.type == reshade::api::resource_type::surface
                     && !renodx::utils::bitwise::HasAnyFlag(
                         desc.usage,
                         reshade::api::resource_usage::render_target | reshade::api::resource_usage::depth_stencil)));
    case reshade::api::memory_heap::custom:
    case reshade::api::memory_heap::unknown:
    case utils::resource::MEMORY_HEAP_GPU_UPLOAD:
      break;
    default:
      return false;
  }
  // Custom: default memory with a CPU access flag (D3D11, ReShade up to 6.7) or a custom heap (D3D12), where only the object
  // says who reads it. The others' custom is D3D9's D3DPOOL_MANAGED, which the GPU never writes. Unknown: the heap ReShade
  // up to 6.7 has no name for, D3D12's GPU upload heap (video memory the CPU sees); no other API's answer depends on it.
  // MEMORY_HEAP_GPU_UPLOAD: newer ReShade's one answer for D3D11's default memory with a CPU access flag and that heap.
  // At creation such a texture counts as CPU-readable. On D3D11 that is exact: either answer there is default memory with
  // a CPU access flag (d3d11_impl_type_convert.cpp convert_d3d_usage_to_memory_heap), and a map of either kind sees the
  // texture's own format (5.6.1).
  // [OURS: on D3D12 a custom heap and "unknown" count as CPU-readable at creation. The description does not say the custom
  // heap's CPU page property, nor whether "unknown" is the GPU upload heap or a reserved texture (one description for both,
  // d3d12_impl_type_convert.cpp). A custom heap without CPU pages and a reserved texture are wrong yeses: they keep the
  // application's format (logged). A wrong no would give the CPU the new format's texels]
  switch (device->get_api()) {
    case reshade::api::device_api::d3d11: {
      if (desc.type != reshade::api::resource_type::texture_2d && desc.type != reshade::api::resource_type::texture_3d) {
        return false;
      }
      if (resource.handle == 0u) return true;
      auto* texture = reinterpret_cast<ID3D11Resource*>(resource.handle);
      if (desc.type == reshade::api::resource_type::texture_3d) {
        D3D11_TEXTURE3D_DESC texture_desc = {};
        static_cast<ID3D11Texture3D*>(texture)->GetDesc(&texture_desc);
        return (texture_desc.CPUAccessFlags & D3D11_CPU_ACCESS_READ) != 0u;
      }
      D3D11_TEXTURE2D_DESC texture_desc = {};
      static_cast<ID3D11Texture2D*>(texture)->GetDesc(&texture_desc);
      return (texture_desc.CPUAccessFlags & D3D11_CPU_ACCESS_READ) != 0u;
    }
    case reshade::api::device_api::d3d12: {
      if (resource.handle == 0u) return true;
      // [OFFICIAL: ID3D12Resource::GetHeapProperties, D3D12_CPU_PAGE_PROPERTY] [OURS: write-combined pages count as well
      // as write-back ones: the CPU maps and reads both, and what it wrote would miss a clone too]
      D3D12_HEAP_PROPERTIES properties = {};
      return SUCCEEDED(reinterpret_cast<ID3D12Resource*>(resource.handle)->GetHeapProperties(&properties, nullptr))
             && properties.CPUPageProperty != D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE;
    }
    default:
      return false;
  }
}

inline reshade::api::resource CloneResource(
    const reshade::api::resource& resource,
    std::optional<utils::resource::ResourceInfo> resource_info = std::nullopt) {
  if (resource.handle == 0u) return {0u};

  if (!resource_info.has_value()) {
    reshade::api::resource existing_clone = {0u};
    const auto found = utils::resource::GetResourceInfo(resource, [&](const utils::resource::ResourceInfo& info) {
      if (info.destroyed) return;
      if (info.clone.handle != 0u) {
        existing_clone = info.clone;
        return;
      }
      if (info.device == nullptr || info.clone_target == nullptr) {
        return;
      }
      resource_info = info;
    });
    if (!found) return {0u};
    if (existing_clone.handle != 0u) return existing_clone;
    if (!resource_info.has_value()) return {0u};
  }

  if (resource_info->destroyed) return {0u};
  if (resource_info->clone.handle != 0u) return resource_info->clone;
  const auto is_buffer = resource_info->desc.type == reshade::api::resource_type::buffer;
  if (resource_info->device == nullptr || resource_info->clone_target == nullptr) {
    return {0u};
  }
  const bool is_vulkan = resource_info->device->get_api() == reshade::api::device_api::vulkan;
  if (is_buffer && !is_vulkan) return {0u};
  if (IsCpuReadableTexture(resource_info->device, resource, resource_info->desc)) return {0u};

  auto new_desc = resource_info->desc;
  if (is_buffer) {
    const auto bit_depth_ratio = BufferBitDepthUpsizeRatio(resource_info->clone_target);
    if (bit_depth_ratio == 0u) return {0u};

    constexpr auto shader_device_usages = reshade::api::resource_usage::shader_resource
                                          | reshade::api::resource_usage::unordered_access
                                          | reshade::api::resource_usage::acceleration_structure;
    constexpr auto copy_usages = reshade::api::resource_usage::copy_dest
                                 | reshade::api::resource_usage::copy_source;

    new_desc.buffer.size = resource_info->desc.buffer.size * bit_depth_ratio;
    new_desc.usage = renodx::utils::bitwise::UnsetFlag(new_desc.usage, shader_device_usages);
    new_desc.usage = renodx::utils::bitwise::SetFlag(new_desc.usage, copy_usages);
  } else {
    new_desc.texture.format = resource_info->clone_target->new_format;
    new_desc.usage = static_cast<reshade::api::resource_usage>(
        static_cast<uint32_t>(resource_info->desc.usage)
        | AddedUsage(*resource_info->clone_target, resource_info->desc, resource_info->device));
  }
  if (new_desc.heap == reshade::api::memory_heap::custom
      || new_desc.heap == utils::resource::MEMORY_HEAP_GPU_UPLOAD
      || (is_vulkan && new_desc.heap == reshade::api::memory_heap::unknown)) {
    new_desc.heap = reshade::api::memory_heap::gpu_only;
  }

  // New: Force Texture2D if surface
  if (new_desc.type == reshade::api::resource_type::surface) {
    new_desc.type = reshade::api::resource_type::texture_2d;
  }

#ifdef DEBUG_LEVEL_1
  {
    std::stringstream s;
    s << "utils::resource::upgrade::CloneResource(";
    s << PRINT_PTR(resource.handle);
    s << ", type: " << resource_info->desc.type;
    s << ", flags: " << std::hex << static_cast<uint32_t>(resource_info->desc.flags) << std::dec;
    s << ", heap: " << std::hex << static_cast<uint32_t>(resource_info->desc.heap) << std::dec;
    s << ", usage: " << std::hex << static_cast<uint32_t>(resource_info->desc.usage) << std::dec;
    s << ", new_usage: " << std::hex << static_cast<uint32_t>(new_desc.usage) << std::dec;
    if (is_buffer) {
      s << ", size: " << resource_info->desc.buffer.size << " => " << new_desc.buffer.size;
    } else {
      s << ", format: " << resource_info->desc.texture.format << " => " << new_desc.texture.format;
      s << ", dimensions: " << resource_info->desc.texture.width << "x" << resource_info->desc.texture.height;
    }
    s << ", initial_state: " << resource_info->initial_state;
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
  }
#endif

  if (!is_buffer && resource_info->clone_target->use_shared_handle) {
    assert(false && "Cloning with shared handle is not currently supported");
    return {0u};
  }

  if (!is_buffer) {
    new_desc.flags = reshade::api::resource_flags::none;
  }

  reshade::api::resource created_clone = {0u};
  if (!resource_info->device->create_resource(
          new_desc,
          nullptr,  // initial_data
          resource_info->initial_state,
          &created_clone,
          nullptr)) {
    std::stringstream s;
    s << "utils::resource::cloning::CloneResource(Failed to clone: ";
    s << PRINT_PTR(resource.handle);
    s << ")";
    reshade::log::message(reshade::log::level::error, s.str().c_str());
    return {0u};
  }

  const auto extra_ram = is_buffer
                             ? static_cast<uint32_t>(new_desc.buffer.size)
                             : renodx::utils::resource::ComputeTextureSize(new_desc);
  utils::resource::UpsertResourceInfo(created_clone, [&](utils::resource::ResourceInfo* info, const bool inserted) {
    *info = {
        .device = resource_info->device,
        .desc = new_desc,
        .fallback_desc = resource_info->desc,
        .resource = created_clone,
        .fallback = resource,
        .is_clone = true,
        .extra_vram = extra_ram,
        .initial_state = resource_info->initial_state,
    };
  });

  reshade::api::resource clone = {0u};
  bool published_created_clone = false;
  utils::resource::UpdateResourceInfo(resource, [&](utils::resource::ResourceInfo* info) {
    if (info->destroyed) return;
    if (info->clone.handle != 0u) {
      clone = info->clone;
      return;
    }

    info->clone = created_clone;
    info->clone_desc = new_desc;
    // NOTE(Ritsu): Maybe we shouldn't force this?
    if (is_buffer && resource_info->clone_target != nullptr) {
      info->clone_target = resource_info->clone_target;
    }
    clone = created_clone;
    published_created_clone = true;
  });

  if (!published_created_clone) {
    utils::resource::UpdateResourceInfo(created_clone, [&](utils::resource::ResourceInfo* info) {
      info->destroyed = true;
    });
    resource_info->device->destroy_resource(created_clone);
    return clone;
  }

#ifdef DEBUG_LEVEL_1
  {
    std::stringstream s;
    s << "utils::resource::upgrade::CloneResource(";
    s << PRINT_PTR(resource.handle);
    s << " => " << PRINT_PTR(created_clone.handle);
    s << ", +vram: " << extra_ram;
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
  }
#endif

  return created_clone;
}

[[deprecated("Use CloneResource(const reshade::api::resource&) instead.")]]
inline reshade::api::resource CloneResource(utils::resource::ResourceInfo* resource_info) {
  if (resource_info == nullptr) return {0u};
  if (resource_info->clone.handle != 0u) return resource_info->clone;
  return CloneResource(resource_info->resource, *resource_info);
}

inline reshade::api::resource GetResourceClone(
    const reshade::api::resource& resource,
    const ResourceCloneOptions& options = {},
    utils::resource::ResourceUpgradeInfo** clone_target = nullptr) {
  if (clone_target != nullptr) {
    *clone_target = nullptr;
  }
  if (resource.handle == 0u) return {0u};

  reshade::api::resource clone = {0u};
  bool can_create = false;
  bool activated = false;
  utils::resource::ResourceUpgradeInfo* target = nullptr;
  std::optional<utils::resource::ResourceInfo> resource_info = std::nullopt;

  if (options.activate) {
    std::vector<uint64_t> view_handles;
    const auto found = utils::resource::UpdateResourceInfo(resource, [&](utils::resource::ResourceInfo* info) {
      if (info->destroyed) return;
      if (info->clone_target == nullptr) {
        clone = info->clone;
        return;
      }
      target = info->clone_target;
      if (!info->clone_enabled) {
        info->clone_enabled = true;
        info->clone_can_deactivate = false;
        view_handles.assign(info->resource_view_handles.begin(), info->resource_view_handles.end());
        activated = true;
      }
      if (info->clone.handle != 0u) {
        clone = info->clone;
        return;
      }
      can_create = true;
      if (options.allow_create) {
        resource_info = *info;
      }
    });
    if (!found) return {0u};
    if (activated) {
      UpdateResourceViewsCloneState(view_handles, true, false, target);
    }
  } else {
    const auto found = utils::resource::GetResourceInfo(resource, [&](const utils::resource::ResourceInfo& info) {
      if (info.destroyed) return;
      target = info.clone_target;
      if (options.require_enabled && !info.clone_enabled) return;
      if (info.clone.handle != 0u) {
        clone = info.clone;
        return;
      }
      can_create = info.clone_target != nullptr;
      if (can_create && options.allow_create) {
        resource_info = info;
      }
    });
    if (!found) return {0u};
  }

  if (clone_target != nullptr) {
    *clone_target = target;
  }

  if (clone.handle != 0u) return clone;
  if (!options.allow_create || !can_create) return {0u};

  return CloneResource(resource, std::move(resource_info));
}

inline reshade::api::resource_view CloneResourceView(
    const reshade::api::resource_view& view,
    reshade::api::resource resource_clone = {0u},
    utils::resource::ResourceUpgradeInfo* target = nullptr,
    std::optional<utils::resource::ResourceViewInfo> view_info_snapshot = std::nullopt) {
  if (view.handle == 0u) return {0u};

  if (!view_info_snapshot.has_value()) {
    const auto found = utils::resource::GetResourceViewInfo(view, [&](const utils::resource::ResourceViewInfo& info) {
      view_info_snapshot = info;
    });
    if (!found) return {0u};
  }

  if (view_info_snapshot->destroyed || view_info_snapshot->is_clone) return {0u};
  if (view_info_snapshot->clone.handle != 0u) return view_info_snapshot->clone;
  if (view_info_snapshot->device == nullptr || view_info_snapshot->original_resource.handle == 0u) return {0u};

  if (resource_clone.handle == 0u) {
    ResourceCloneOptions options = {};
    options.require_enabled = false;
    resource_clone = GetResourceClone(view_info_snapshot->original_resource, options, &target);
    if (resource_clone.handle == 0u) return {0u};
  }
  if (target == nullptr) {
    target = view_info_snapshot->clone_target;
  }
  if (target == nullptr) return {0u};

  bool published_created_clone = false;

#ifdef DEBUG_LEVEL_1
  {
    std::stringstream s;
    s << "utils::resource::upgrade::CloneResourceView(";
    s << PRINT_PTR(view.handle);
    s << ", original resource: " << PRINT_PTR(view_info_snapshot->original_resource.handle);
    s << ", creating view clone";
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
  }
#endif

  auto new_desc = view_info_snapshot->desc;
  if (auto format = target->FindViewUpgrade(view_info_snapshot->usage, new_desc.format);
      format != reshade::api::format::unknown) {
    new_desc.format = format;
#ifdef DEBUG_LEVEL_1
    {
      std::stringstream s;
      s << "utils::resource::upgrade::CloneResourceView(";
      s << PRINT_PTR(view.handle);
      s << ", view_upgrades format: " << new_desc.format;
      s << ", clone resource: " << PRINT_PTR(resource_clone.handle);
      s << ", type: " << new_desc.type;
      s << ", usage: " << static_cast<uint32_t>(view_info_snapshot->usage) << "(" << view_info_snapshot->usage << ")";
      s << ")";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
    }
#endif
  } else {
    new_desc.format = target->new_format;
#ifdef DEBUG_LEVEL_1
    {
      std::stringstream s;
      s << "utils::resource::upgrade::CloneResourceView(";
      s << PRINT_PTR(view.handle);
      s << ", fallback format: " << new_desc.format;
      s << ", clone resource: " << PRINT_PTR(resource_clone.handle);
      s << ")";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
    }
#endif
  }

  reshade::api::resource_view created_clone = {0u};
  if (!view_info_snapshot->device->create_resource_view(resource_clone, view_info_snapshot->usage, new_desc, &created_clone)) {
#ifdef DEBUG_LEVEL_0
    std::stringstream s;
    s << "utils::resource::upgrade::CloneResourceView(Failed to clone view: ";
    s << PRINT_PTR(view.handle);
    s << ", original resource: " << PRINT_PTR(view_info_snapshot->original_resource.handle);
    s << ", new usage: " << view_info_snapshot->usage;
    s << ", new format: " << new_desc.format;
    s << ", new type: " << new_desc.type;
    s << ")";
    reshade::log::message(reshade::log::level::error, s.str().c_str());
#endif
    assert(false && "Failed to clone resource view");
    return {0u};
  }

  utils::resource::UpsertResourceViewInfo(created_clone, [&](utils::resource::ResourceViewInfo* info, const bool) {
    *info = {
        .device = view_info_snapshot->device,
        .desc = new_desc,
        .fallback_desc = view_info_snapshot->desc,
        .view = created_clone,
        .fallback = view,
        .original_resource = view_info_snapshot->original_resource,
        .clone_resource = resource_clone,
        .resource_info = nullptr,
        .clone_target = target,
        .usage = view_info_snapshot->usage,
        .is_clone = true,
        .is_swap_chain = view_info_snapshot->is_swap_chain,
    };
  });

  reshade::api::resource_view existing_clone = {0u};
  utils::resource::UpdateResourceViewInfo(view, [&](utils::resource::ResourceViewInfo* info) {
    if (info->destroyed || info->is_clone) return;
    if (info->clone.handle != 0u) {
      existing_clone = info->clone;
      return;
    }

    info->clone = created_clone;
    info->clone_desc = new_desc;
    info->clone_resource = resource_clone;
    if (info->clone_target == nullptr) {
      info->clone_target = target;
    }
    existing_clone = created_clone;
    published_created_clone = true;
  });

  if (!published_created_clone) {
    utils::resource::UpdateResourceViewInfo(created_clone, [&](utils::resource::ResourceViewInfo* info) {
      info->destroyed = true;
    });
    view_info_snapshot->device->destroy_resource_view(created_clone);
    return existing_clone;
  }

#ifdef DEBUG_LEVEL_1
  {
    std::stringstream s;
    s << "utils::resource::upgrade::CloneResourceView(";
    s << PRINT_PTR(view.handle);
    s << " => " << PRINT_PTR(created_clone.handle);
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
  }
#endif

  return created_clone;
}

// RENODX_RESOURCE_MEMO_CHECK=1: the filter's answers in this module checked against the locked lookup (mismatches logged,
// the map's answer returned). Plain loads and stores, no lock prefix (a check mode for tests and runs, not play).
static std::atomic_uint32_t view_filter_checked = 0u;
static std::atomic_uint32_t view_filter_races = 0u;
static std::atomic_uint32_t view_filter_mismatches = 0u;

inline reshade::api::resource_view GetResourceViewClone(
    const reshade::api::resource_view& view,
    const ResourceViewCloneOptions& options = {}) {
  if (view.handle == 0u) return {0u};

  // A clear filter bit (resource.hpp ViewFilterData): this view's clone_enabled was never true, so the locked lookup
  // below returns no clone. Debug builds, the check mode and the self-check take the lookup anyway and compare. The
  // self-check: the views whose filter index matches this frame's phase (1 in VIEW_FILTER_SELF_CHECK_FRAMES, every view
  // within that many frames), a mismatch turns the filter off; it reads the phase only (no write a call).
  bool filter_answered = false;
  if (options.require_enabled && !options.activate && utils::resource::view_filter_reading.load(std::memory_order_acquire)) {
    const auto answer = utils::resource::ReadViewFilter(view.handle);
    if (answer == utils::resource::ViewFilterAnswer::SETTLED) return {0u};
    filter_answered = (answer == utils::resource::ViewFilterAnswer::ANSWERED);
  }

  reshade::api::resource_view clone = {0u};
  std::optional<utils::resource::ResourceViewInfo> view_info = std::nullopt;
  bool clone_enabled = false;
  utils::resource::GetResourceViewInfo(view, [&](const utils::resource::ResourceViewInfo& info) {
    assert(!info.destroyed && "GetResourceViewClone called on destroyed resource view.");
    clone_enabled = info.clone_enabled;
    if (info.destroyed || info.is_clone) return;
    if (info.original_resource.handle == 0u) return;
    if (!info.clone_enabled && options.require_enabled && !options.activate) return;

    if (info.clone.handle != 0u) {
      // Use created clone
      clone = info.clone;
      return;
    }

    if (!options.allow_create) return;

    // Ask to create one
    view_info = info;
  });

  if (filter_answered) {
    // The filter said "never enabled". A writer sets the bit inside the lock in which it enables the view, so a locked
    // read that saw clone_enabled sees the bit too: still clear, the filter answered wrong (a write without the
    // protocol); set by now, the view was enabled between the bit's load and the lock (a race, the filter's answer was
    // right when it was taken).
    const auto* filter = utils::resource::view_filter.data;
    const uint32_t filter_index = utils::resource::ViewFilterIndex(view.handle);
    const bool mismatch = clone_enabled
                          && (filter->enabled_bits[filter_index / utils::resource::VIEW_FILTER_WORD_BITS].load()
                              & (size_t{1u} << (filter_index % utils::resource::VIEW_FILTER_WORD_BITS)))
                                 == 0u;
    if (utils::resource::view_filter_check.load(std::memory_order_relaxed)) {
      const uint32_t checked = view_filter_checked.load(std::memory_order_relaxed) + 1u;
      view_filter_checked.store(checked, std::memory_order_relaxed);
      if (clone_enabled && !mismatch) {
        view_filter_races.store(view_filter_races.load(std::memory_order_relaxed) + 1u, std::memory_order_relaxed);
      }
      uint32_t mismatches = view_filter_mismatches.load(std::memory_order_relaxed);
      if (mismatch) {
        view_filter_mismatches.store(++mismatches, std::memory_order_relaxed);
        if (mismatches <= 16u || mismatches % 1024u == 0u) {
          log::w("utils::resource view filter mismatch: view ", log::AsPtr(view.handle),
                 " has clone_enabled but no filter bit (", mismatches, " so far).");
        }
      }
      if (checked % 100000u == 0u) {
        log::i("utils::resource view filter check: ", checked, " answers checked, ", mismatches, " mismatches, ",
               view_filter_races.load(std::memory_order_relaxed), " races.");
      }
    } else if (mismatch) {
      utils::resource::TurnOffViewFilter("self-check mismatch (a write without the protocol)");
    }
  }

  if (view_info.has_value()) {
    utils::resource::ResourceUpgradeInfo* clone_target = nullptr;
    const auto resource_clone = GetResourceClone(view_info->original_resource, options, &clone_target);
    if (resource_clone.handle == 0u) return {0u};

    clone = CloneResourceView(view, resource_clone, clone_target, view_info);
  }

  return clone;
}

inline reshade::api::resource GetResourceClone(
    utils::resource::ResourceInfo* resource_info = nullptr,
    const ResourceCloneOptions& options = {}) {
  if (resource_info == nullptr) return {0u};
  return GetResourceClone(resource_info->resource, options);
}

static reshade::api::resource_view* ApplyRenderTargetClones(
    const reshade::api::resource_view* rtvs,
    const uint32_t& count) {
  reshade::api::resource_view* new_rtvs = nullptr;
  bool changed = false;
  for (uint32_t i = 0; i < count; ++i) {
    const reshade::api::resource_view& resource_view = rtvs[i];
    if (resource_view.handle == 0u) continue;

    const auto new_resource_view = GetResourceViewClone(resource_view);
    if (new_resource_view.handle == 0u) continue;

#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::ApplyRenderTargetClones(rewrite ";
    s << PRINT_PTR(resource_view.handle);
    s << " => ";
    s << PRINT_PTR(new_resource_view.handle);
    s << ") [" << i << "]";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
    if (!changed) {
      const size_t size = count * sizeof(reshade::api::resource_view);
      new_rtvs = static_cast<reshade::api::resource_view*>(malloc(size));
      memcpy(new_rtvs, rtvs, size);
      changed = true;
    }
    new_rtvs[i] = new_resource_view;
  }
  return new_rtvs;
}

static reshade::api::render_pass_render_target_desc* ApplyRenderTargetClones(
    const reshade::api::render_pass_render_target_desc* rts,
    const uint32_t& count) {
  reshade::api::render_pass_render_target_desc* new_rts = nullptr;
  bool changed = false;
  for (uint32_t i = 0; i < count; ++i) {
    const reshade::api::resource_view& resource_view = rts[i].view;
    if (resource_view.handle == 0u) continue;

    const auto new_resource_view = GetResourceViewClone(resource_view);
    if (new_resource_view.handle == 0u) continue;

#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::ApplyRenderTargetClones(rewrite ";
    s << PRINT_PTR(resource_view.handle);
    s << " => ";
    s << PRINT_PTR(new_resource_view.handle);
    s << ") [" << i << "]";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
    if (!changed) {
      const size_t size = count * sizeof(reshade::api::render_pass_render_target_desc);
      new_rts = static_cast<reshade::api::render_pass_render_target_desc*>(malloc(size));
      memcpy(new_rts, rts, size);
      changed = true;
    }
    new_rts[i].view = new_resource_view;
  }
  return new_rts;
}

inline bool HandlePendingRenderPassRenderTargets(
    reshade::api::command_list* cmd_list,
    CommandListData* cmd_list_data = nullptr) {
  if (cmd_list_data == nullptr) {
    cmd_list_data = renodx::utils::data::Get<CommandListData>(cmd_list);
    if (cmd_list_data == nullptr) return false;
  };
  if (cmd_list_data->pending_render_pass_render_targets.empty()) return false;
  cmd_list->end_render_pass();
  cmd_list->begin_render_pass(
      cmd_list_data->pending_render_pass_render_targets.size(),
      cmd_list_data->pending_render_pass_render_targets.data(),
      cmd_list_data->pending_render_pass_depth_stencil.has_value()
          ? &*cmd_list_data->pending_render_pass_depth_stencil
          : nullptr);

  cmd_list_data->pending_render_pass_render_targets.clear();
  cmd_list_data->pending_render_pass_depth_stencil.reset();

  return true;
}

inline void RewriteRenderTargets(
    reshade::api::command_list* cmd_list,
    const uint32_t& count,
    const reshade::api::resource_view* rtvs,
    const reshade::api::resource_view& dsv) {
  if (count == 0u) return;

  auto* new_rtvs = ApplyRenderTargetClones(rtvs, count);
  if (new_rtvs == nullptr) return;
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::opengl) {
    renodx::utils::opengl::Initialize();
    int read_framebuffer = 0;
    renodx::utils::opengl::pGlGetIntegerv(renodx::utils::opengl::READ_FRAMEBUFFER_BINDING, &read_framebuffer);
    cmd_list->bind_render_targets_and_depth_stencil(count, new_rtvs, {0u});
    // ReShade binds GL_FRAMEBUFFER (READ and DRAW). Only DRAW is redirected;
    // preserve the game's source for a subsequent framebuffer blit.
    renodx::utils::opengl::pGlBindFramebuffer(renodx::utils::opengl::READ_FRAMEBUFFER, static_cast<unsigned int>(read_framebuffer));
  } else {
    cmd_list->bind_render_targets_and_depth_stencil(count, new_rtvs, dsv);
  }
  free(new_rtvs);
}

inline void DiscardDescriptors(reshade::api::command_list* cmd_list) {
  return;
  // Not implemented

  auto* cmd_data = renodx::utils::data::Get<CommandListData>(cmd_list);
  cmd_data->unbound_descriptors.clear();
  cmd_data->unpushed_updates.clear();
}

inline void FlushDescriptors(reshade::api::command_list* cmd_list) {
  return;
  // Not implemented
  auto* cmd_data = renodx::utils::data::Get<CommandListData>(cmd_list);
  for (auto info : cmd_data->unbound_descriptors) {
    cmd_list->bind_descriptor_tables(
        info.stages,
        info.layout,
        info.first,
        info.count,
        info.tables.data());
  }
  cmd_data->unbound_descriptors.clear();

  for (auto info : cmd_data->unpushed_updates) {
    cmd_list->push_descriptors(
        info.stages,
        info.layout,
        info.layout_param,
        info.update);
  }
  cmd_data->unpushed_updates.clear();
}

static bool SetUpgradeInfos(reshade::api::device* device, std::span<renodx::utils::resource::ResourceUpgradeInfo> infos) {
  auto* private_data = renodx::utils::data::Get<DeviceData>(device);
  if (private_data == nullptr) return false;

  const std::unique_lock lock(private_data->mutex);
  private_data->upgrade_infos.assign(infos.begin(), infos.end());
  private_data->upgrade_counts = std::vector<std::atomic<uint32_t>>(private_data->upgrade_infos.size());
  private_data->upgrade_completed = std::vector<std::atomic<bool>>(private_data->upgrade_infos.size());
  private_data->resource_upgrade_finished.store(false, std::memory_order_release);
  return true;
}

// clang-format off






























// THIS SPACE INTENTIONALLY LEFT BLANK

// clang-format on

// Hooks

static void OnInitDevice(reshade::api::device* device) {
  auto* data = renodx::utils::data::Create<DeviceData>(device);
  if (device->get_api() == reshade::api::device_api::vulkan
      && device->check_capability(reshade::api::device_caps::blit)) {
    data->supports_vulkan_blit = true;
  }
  if (device->get_api() == reshade::api::device_api::d3d11) {
    renodx::utils::data::Create<EightBitCopyData>(device);
  }

#ifdef DEBUG_LEVEL_0
  std::stringstream s;
  s << "utils::resource::upgrade::OnInitDevice(";
  s << reinterpret_cast<uintptr_t>(device);
  s << ", api: " << device->get_api();
  s << ")";
  reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
};

static void OnDestroyDevice(reshade::api::device* device) {
  renodx::utils::data::Delete<EightBitCopyData>(device);
  auto* data = renodx::utils::data::Get<DeviceData>(device);
  if (data == nullptr) return;

  cross_addon::vector<reshade::api::resource> bridges;
  data->texture_transfer_bridges.for_each([&](const auto& pair) {
    bridges.push_back(pair.second);
  });
  for (const auto bridge : bridges) {
    device->destroy_resource(bridge);
  }
  renodx::utils::data::Delete(device, data);

#ifdef DEBUG_LEVEL_0
  std::stringstream s;
  s << "utils::resource::upgrade::OnDestroyDevice(";
  s << reinterpret_cast<uintptr_t>(device);
  s << ")";
  reshade::log::message(reshade::log::level::info, s.str().c_str());
#endif
}

static void OnPresent(
    reshade::api::command_queue* queue,
    reshade::api::swapchain* swapchain,
    const reshade::api::rect* source_rect,
    const reshade::api::rect* dest_rect,
    uint32_t dirty_rect_count,
    const reshade::api::rect* dirty_rects) {
  auto* data = renodx::utils::data::Get<EightBitCopyData>(swapchain->get_device());
  if (data == nullptr) return;
  const std::unique_lock lock(data->mutex);
  for (auto* state : data->States()) {
    if (state->drawn_source.handle != 0u) {
      state->drawn_source = {0u};
      state->drawn_dest = {0u};
      continue;
    }
    state->readable_view.Reset();
    state->readable.Reset();
    state->target_view.Reset();
    state->target.Reset();
  }
}

inline void OnInitCommandList(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return;

  renodx::utils::data::Create<CommandListData>(cmd_list);
}

static void OnDestroyCommandList(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return;

  renodx::utils::data::Delete<CommandListData>(cmd_list);
}

static void OnInitSwapchain(reshade::api::swapchain* swapchain, bool resize) {
  auto* device = swapchain->get_device();
  auto* data = renodx::utils::data::Get<DeviceData>(device);
  if (data == nullptr) return;
  const std::unique_lock lock(data->mutex);
  data->resource_upgrade_finished.store(true, std::memory_order_release);
  data->back_buffer_desc = device->get_resource_desc(swapchain->get_current_back_buffer());
#ifdef DEBUG_LEVEL_0
  reshade::log::message(reshade::log::level::debug, "utils::resource::upgrade::OnInitSwapchain(reset resource upgrade)");
#endif
  const uint32_t len = data->upgrade_counts.size();
  // Reset
  for (uint32_t i = 0; i < len; i++) {
    if (i < data->upgrade_infos.size() && data->upgrade_infos[i].ignore_reset) continue;
    data->upgrade_counts[i].store(0u, std::memory_order_relaxed);
    data->upgrade_completed[i].store(false, std::memory_order_relaxed);
  }
  data->resource_upgrade_finished.store(false, std::memory_order_release);
}

struct CloneUpgradeTargetMatch {
  renodx::utils::resource::ResourceUpgradeInfo* target = nullptr;
  bool all_completed = false;
};

inline CloneUpgradeTargetMatch FindCloneUpgradeTarget(
    DeviceData* data,
    const reshade::api::resource_desc& desc,
    const reshade::api::resource_usage initial_state) {
  CloneUpgradeTargetMatch match = {.all_completed = true};
  auto& upgrade_infos = data->upgrade_infos;
  auto& upgrade_counts = data->upgrade_counts;
  auto& upgrade_completed = data->upgrade_completed;
  const uint32_t len = upgrade_infos.size();
  if (upgrade_counts.size() < len || upgrade_completed.size() < len) {
    match.all_completed = false;
    return match;
  }

  bool found_exact = false;
  for (uint32_t i = 0; i < len; i++) {
    auto* target = &upgrade_infos[i];
    if (upgrade_completed[i].load(std::memory_order_acquire)) continue;
    if (
        (target->use_resource_view_cloning
         || target->use_resource_view_cloning_and_upgrade)
        && target->CheckResourceDesc(desc, data->back_buffer_desc, initial_state)) {
      const uint32_t counted = upgrade_counts[i].fetch_add(1u, std::memory_order_acq_rel) + 1u;
#ifdef DEBUG_LEVEL_1
      std::stringstream s;
      s << "utils::resource::upgrade::FindCloneUpgradeTarget(counting target";
      s << ", format: " << target->old_format;
      s << ", usage: " << std::hex << static_cast<uint32_t>(desc.usage) << std::dec;
      s << ", index: " << target->index;
      s << ", counted: " << counted;
      s << ") [" << i << "/" << len << "]";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

      if (target->index != -1 && static_cast<uint32_t>(target->index + 1) == counted) {
        match.target = target;
        upgrade_completed[i].store(true, std::memory_order_release);
        found_exact = true;
        continue;
      }
      if (target->index == -1) {
        if (!found_exact) {
          match.target = target;
        }
        match.all_completed = false;
        continue;
      }
    }
    match.all_completed = false;
  }
  return match;
}

static bool OnCreateResource(
    reshade::api::device* device,
    reshade::api::resource_desc& desc,
    reshade::api::subresource_data* initial_data,
    reshade::api::resource_usage initial_state) {
  local_applied_target = nullptr;
  local_applied_clone_target = nullptr;
  local_kept_target = nullptr;
  local_original_resource.reset();
  local_original_resource_desc.reset();

  if (device == nullptr) {
    std::stringstream s;
    s << "utils::resource::upgrade::OnCreateResource(Empty device)";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
    return false;
  }
  switch (desc.type) {
    case reshade::api::resource_type::texture_3d:
    case reshade::api::resource_type::texture_2d:
    case reshade::api::resource_type::surface:
      break;
    case reshade::api::resource_type::unknown:
      assert(false);
      reshade::log::message(reshade::log::level::warning, "utils::resource::upgrade::OnCreateResource(Unknown resource type)");
    default:
      return false;
  }

  auto* private_data = renodx::utils::data::Get<DeviceData>(device);
  if (private_data == nullptr) return false;
  if (private_data->resource_upgrade_finished.load(std::memory_order_acquire)) return false;

  const auto& device_back_buffer_desc = private_data->back_buffer_desc;
  if (device_back_buffer_desc.type == reshade::api::resource_type::unknown) {
#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::OnCreateResource(No swapchain desc";
    s << ", device: " << PRINT_PTR(reinterpret_cast<uintptr_t>(device));
    s << ", flags: 0x" << std::hex << static_cast<uint32_t>(desc.flags) << std::dec;
    s << ", state: 0x" << std::hex << static_cast<uint32_t>(initial_state) << std::dec;
    s << ", format: " << desc.texture.format;
    s << ", width: " << desc.texture.width;
    s << ", height: " << desc.texture.height;
    s << ", usage: " << desc.usage << "(" << std::hex << static_cast<uint32_t>(desc.usage) << std::dec << ")";
    s << ")";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
#endif
    // return false;
  }

  auto& upgrade_infos = private_data->upgrade_infos;
  auto& upgrade_counts = private_data->upgrade_counts;
  auto& upgrade_completed = private_data->upgrade_completed;
  const auto len = upgrade_infos.size();
  if (upgrade_counts.size() < len || upgrade_completed.size() < len) return false;

  // const float resource_tag = -1;

  renodx::utils::resource::ResourceUpgradeInfo* found_target = nullptr;
  bool all_completed = true;
  bool found_exact = false;
  for (auto i = 0; i < len; i++) {
    renodx::utils::resource::ResourceUpgradeInfo* target = &upgrade_infos[i];
    if (upgrade_completed[i].load(std::memory_order_acquire)) continue;
    if (
        !target->use_resource_view_cloning
        && !target->use_resource_view_cloning_and_upgrade
        && target->CheckResourceDesc(desc, device_back_buffer_desc, initial_state)) {
      const uint32_t counted = upgrade_counts[i].fetch_add(1u, std::memory_order_acq_rel) + 1u;
#ifdef DEBUG_LEVEL_0
      std::stringstream s;
      s << "utils::resource::upgrade::OnCreateResource(counting target";
      if (!target->name.empty()) {
        s << ", name: " << target->name.c_str();
      }
      s << ", format: " << target->old_format;
      s << ", usage: " << std::hex << static_cast<uint32_t>(desc.usage) << std::dec;
      s << ", index: " << target->index;
      s << ", counted: " << counted;
      // s << ", data: " << PRINT_PTR(initial_data);
      s << ") [" << i << "/" << len << "]";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

      if (target->index != -1 && static_cast<uint32_t>(target->index + 1) == counted) {
        found_target = target;
        upgrade_completed[i].store(true, std::memory_order_release);
        found_exact = true;
        continue;
      }
      if (target->index == -1) {
        if (!found_exact) {
          found_target = target;
        }
        all_completed = false;
        continue;
      }
    }
    all_completed = false;
  }

  if (found_target == nullptr
      && use_vulkan_copy_usage
      && vulkan_buffer_texture_transfer_mode == VulkanBufferTextureTransferMode::TEXTURE_BRIDGE
      && shared.data->use_resource_cloning
      && device->get_api() == reshade::api::device_api::vulkan) {
    const auto clone_match = FindCloneUpgradeTarget(private_data, desc, initial_state);
    if (clone_match.target != nullptr) {
      if (clone_match.all_completed) {
        private_data->resource_upgrade_finished.store(true, std::memory_order_release);
      }
      local_applied_clone_target = clone_match.target;
      if (clone_match.target->old_format != clone_match.target->new_format) {
        constexpr auto copy_usages = reshade::api::resource_usage::copy_source
                                     | reshade::api::resource_usage::copy_dest;
        constexpr auto special_flags = reshade::api::resource_flags::shared
                                       | reshade::api::resource_flags::shared_nt_handle
                                       | reshade::api::resource_flags::sparse_binding;
        if (renodx::utils::bitwise::HasAnyFlag(desc.flags, special_flags)
            || !device->check_format_support(desc.texture.format, copy_usages)) {
          return false;
        }
        const auto original_usage = desc.usage;
        desc.usage = renodx::utils::bitwise::SetFlag(
            desc.usage,
            copy_usages);
        return desc.usage != original_usage;
      }
      return false;
    }
  }

  if (found_target == nullptr) return false;
  if (all_completed) {
    private_data->resource_upgrade_finished.store(true, std::memory_order_release);
  }

  // The clone path's guard (OnInitResourceInfo): the match counts, the texture keeps its format and gets the rule's tag.
  if (IsCpuReadableTexture(device, {0u}, desc)) {
    local_kept_target = found_target;
    static std::atomic<bool> logged = false;
    if (!logged.exchange(true)
#ifdef DEBUG_LEVEL_0
        || true
#endif
    ) {
      std::stringstream s;
      s << "utils::resource::upgrade::OnCreateResource(not upgraded in place, CPU-readable";
      if (!found_target->name.empty()) {
        s << ", name: " << found_target->name.c_str();
      }
      s << ", format: " << desc.texture.format << " => " << found_target->new_format;
      s << ", heap: " << desc.heap;
      s << ")";
      reshade::log::message(reshade::log::level::warning, s.str().c_str());
    }
    return false;
  }

  reshade::api::resource original_resource = {0};

  if (initial_data != nullptr) {
    // Create a temporary texture to store the texture data instead
    device->create_resource(
        desc,
        initial_data,
        initial_state,
        &original_resource);

#ifdef DEBUG_LEVEL_1
    {
      std::stringstream s;
      s << "utils::resource::upgrade::OnCreateResource(created fallback for initial data";
      if (!found_target->name.empty()) {
        s << ", name: " << found_target->name.c_str();
      }
      s << ", fallback: " << PRINT_PTR(original_resource.handle);
      s << ", original_format: " << desc.texture.format;
      s << ", width: " << desc.texture.width;
      s << ", height: " << desc.texture.height;
      s << ")";
      reshade::log::message(reshade::log::level::info, s.str().c_str());
    }
#endif

    // Internal clear needed for OpenGL
    initial_data->data = nullptr;
    initial_data = nullptr;
  }

  if (desc.texture.format == reshade::api::format::unknown
#ifdef DEBUG_LEVEL_0
      || true
#endif
  ) {
    std::stringstream s;
    s << "utils::resource::upgrade::OnCreateResource(Upgrading";
    if (!found_target->name.empty()) {
      s << ", name: " << found_target->name.c_str();
    }
    s << ", flags: 0x" << std::hex << static_cast<uint32_t>(desc.flags) << std::dec;
    s << ", state: 0x" << std::hex << static_cast<uint32_t>(initial_state) << std::dec;
    s << ", format: " << desc.texture.format << " => " << found_target->new_format;
    s << ", width: " << desc.texture.width;
    s << ", height: " << desc.texture.height;
    s << ", usage: " << desc.usage << "(" << std::hex << static_cast<uint32_t>(desc.usage) << std::dec << ")";
    s << ", target_dimensions: " << found_target->dimensions.width << "x" << found_target->dimensions.height << "x" << found_target->dimensions.depth;
    s << ", target_aspect: " << found_target->aspect_ratio;
    s << ", complete: " << all_completed;
    if (original_resource.handle != 0u) {
      s << ", fallback: " << PRINT_PTR(original_resource.handle);
    }
    s << ")";

    reshade::log::message(
        desc.texture.format == reshade::api::format::unknown
            ? reshade::log::level::warning
            : reshade::log::level::info,
        s.str().c_str());
  }

  const auto original_desc = desc;
  desc.texture.format = found_target->new_format;

  if (found_target->new_dimensions.width == renodx::utils::resource::ResourceUpgradeInfo::BACK_BUFFER) {
    desc.texture.width = device_back_buffer_desc.texture.width;
  } else if (found_target->new_dimensions.width >= 0) {
    desc.texture.width = found_target->new_dimensions.width;
  }

  if (found_target->new_dimensions.height == renodx::utils::resource::ResourceUpgradeInfo::BACK_BUFFER) {
    desc.texture.height = device_back_buffer_desc.texture.height;
  } else if (found_target->new_dimensions.height >= 0) {
    desc.texture.height = found_target->new_dimensions.height;
  }

  if (found_target->new_dimensions.depth >= 0) {
    desc.texture.depth_or_layers = found_target->new_dimensions.depth;
  }

  desc.usage = static_cast<reshade::api::resource_usage>(
      static_cast<uint32_t>(desc.usage)
      | AddedUsage(*found_target, desc, device));

  local_original_resource = original_resource;
  local_original_resource_desc = original_desc;
  local_applied_target = found_target;
  return true;
}

inline void OnInitResourceInfo(renodx::utils::resource::ResourceInfo* resource_info) {
  if (!shared.IsEventHandler()) return;

  auto* device = resource_info->device;
  auto* private_data = renodx::utils::data::Get<DeviceData>(device);
  if (private_data == nullptr) return;

  // if (device == proxy_device_reshade) return;

  auto& desc = resource_info->desc;

  switch (desc.type) {
    case reshade::api::resource_type::texture_3d:
    case reshade::api::resource_type::texture_2d:
    case reshade::api::resource_type::surface:
      break;
    case reshade::api::resource_type::unknown:
      reshade::log::message(reshade::log::level::warning, "utils::resource::upgrade::OnInitResource(Unknown resource type)");
    default:
      // if (private_data.applied_target != nullptr) {
      //   reshade::log::message(reshade::log::level::warning, "utils::resource::upgrade::OnInitResource(Modified?)");
      //   private_data.applied_target = nullptr;
      // }
      return;
  }

  auto& resource = resource_info->resource;
  auto& initial_state = resource_info->initial_state;
  bool changed = false;

  if (local_applied_target != nullptr) {
    changed = true;
    auto* applied_target = local_applied_target;
    if (local_applied_target->resource_tag != -1) {
      resource_info->resource_tag = local_applied_target->resource_tag;
    }
    resource_info->upgraded = true;
    resource_info->upgrade_target = local_applied_target;
    resource_info->fallback = local_original_resource.value();
    resource_info->fallback_desc = local_original_resource_desc.value();

    resource_info->extra_vram = renodx::utils::resource::ComputeTextureSize(desc)
                                - renodx::utils::resource::ComputeTextureSize(resource_info->fallback_desc);

    local_applied_target = nullptr;

#ifdef DEBUG_LEVEL_1
    {
      std::stringstream s;
      s << "utils::resource::upgrade::OnInitResource(applied create-time upgrade";
      if (!applied_target->name.empty()) {
        s << ", name: " << applied_target->name.c_str();
      }
      s << ", resource: " << PRINT_PTR(resource.handle);
      s << ", fallback: " << PRINT_PTR(resource_info->fallback.handle);
      s << ", format: " << resource_info->fallback_desc.texture.format << " => " << desc.texture.format;
      s << ", dimensions: " << resource_info->fallback_desc.texture.width << "x" << resource_info->fallback_desc.texture.height;
      s << " => " << desc.texture.width << "x" << desc.texture.height;
      s << ", +vram: " << resource_info->extra_vram;
      s << ")";
      reshade::log::message(reshade::log::level::info, s.str().c_str());
    }
#endif

  } else if (auto* kept_target = std::exchange(local_kept_target, nullptr); kept_target != nullptr) {
    changed = true;
    if (kept_target->resource_tag != -1) {
      resource_info->resource_tag = kept_target->resource_tag;
    }
  } else if (shared.data->use_resource_cloning) {
    auto* found_target = std::exchange(local_applied_clone_target, nullptr);
    if (resource_info->is_swap_chain) {
      // Swapchain upgrades can only be handled on CreateSwapchain
      return;
    }

    if (found_target == nullptr
        && private_data->resource_upgrade_finished.load(std::memory_order_acquire)) {
      return;
    }

    const auto& device_back_buffer_desc = private_data->back_buffer_desc;

    if (device_back_buffer_desc.type == reshade::api::resource_type::unknown) {
#ifdef DEBUG_LEVEL_1
      std::stringstream s;
      s << "utils::resource::upgrade::OnInitResource(No swapchain desc: ";
      s << ", device: " << PRINT_PTR(reinterpret_cast<uintptr_t>(device));
      s << ", flags: 0x" << std::hex << static_cast<uint32_t>(desc.flags) << std::dec;
      s << ", state: 0x" << std::hex << static_cast<uint32_t>(initial_state) << std::dec;
      s << ", format: " << desc.texture.format;
      s << ", width: " << desc.texture.width;
      s << ", height: " << desc.texture.height;
      s << ", usage: " << desc.usage << "(" << std::hex << static_cast<uint32_t>(desc.usage) << std::dec << ")";
      s << ")";
#endif
      // New, upgrade infos can now handle unknown back buffer state
      // return;
    }

    bool all_completed = false;
    if (found_target == nullptr) {
      const auto clone_match = FindCloneUpgradeTarget(private_data, desc, initial_state);
      found_target = clone_match.target;
      all_completed = clone_match.all_completed;
    }
    if (found_target != nullptr) {
      if (all_completed) {
#ifdef DEBUG_LEVEL_1
        reshade::log::message(reshade::log::level::debug, "utils::resource::upgrade::OnInitResource(All resource cloning completed)");
#endif
        private_data->resource_upgrade_finished.store(true, std::memory_order_release);
      }

      const bool is_cpu_readable = IsCpuReadableTexture(device, resource, desc);
      if (!is_cpu_readable) {
        // On the fly generation
        resource_info->clone_target = found_target;
      }
      // resource_info.initial_state = initial_state;
      resource_info->resource_tag = found_target->resource_tag;
      if (found_target->resource_tag != -1) {
        resource_info->resource_tag = found_target->resource_tag;
      }
      if (!found_target->use_resource_view_hot_swap && !is_cpu_readable) {
        resource_info->clone_enabled = true;
        resource_info->clone_can_deactivate = false;
#ifdef DEBUG_LEVEL_1
        {
          std::stringstream s;
          s << "utils::resource::upgrade::OnInitResource(Marking resource for cloning: ";
          s << PRINT_PTR(resource.handle);
          s << ")";
          reshade::log::message(reshade::log::level::debug, s.str().c_str());
        }
#endif
      }
      changed = true;
    }
  }

#ifdef DEBUG_LEVEL_1
  if (changed
#ifdef DEBUG_LEVEL_3
      || true
#endif
  ) {
    std::stringstream s;
    s << "utils::resource::upgrade::OnInitResource(tracking ";
    s << PRINT_PTR(resource.handle);
    s << ", device: " << PRINT_PTR(reinterpret_cast<uintptr_t>(device));
    s << ", flags: " << std::hex << static_cast<uint32_t>(desc.flags) << std::dec;
    s << ", state: " << std::hex << static_cast<uint32_t>(initial_state) << std::dec;
    s << ", usage: " << std::hex << static_cast<uint32_t>(desc.usage) << std::dec;
    s << ", width: " << desc.texture.width;
    s << ", height: " << desc.texture.height;
    //  s << ", initial_data: " << (initial_data == nullptr ? "false" : "true");
    s << ", format: " << desc.texture.format;
    if (resource_info->resource_tag != -1) {
      s << ", tag: " << resource_info->resource_tag;
    }
    if (resource_info->fallback.handle != 0u) {
      s << ", fallback: " << PRINT_PTR(resource_info->fallback.handle);
    }
    if (resource_info->extra_vram != 0u) {
      s << ", +vram: " << resource_info->extra_vram;
    }
    s << ")";

    reshade::log::message(
        desc.texture.format == reshade::api::format::unknown
            ? reshade::log::level::warning
            : reshade::log::level::info,
        s.str().c_str());
  }
#endif
}

inline void OnDestroyResourceInfo(utils::resource::ResourceInfo* info) {
  if (!shared.IsEventHandler()) return;

  const auto* transfer_target = info->upgrade_target != nullptr
                                    ? info->upgrade_target
                                    : info->clone_target;
  if (vulkan_buffer_texture_transfer_mode == VulkanBufferTextureTransferMode::TEXTURE_BRIDGE
      && transfer_target != nullptr
      && transfer_target->old_format != transfer_target->new_format
      && (info->upgrade_target != nullptr
          || !renodx::utils::bitwise::HasFlag(
              info->desc.usage,
              reshade::api::resource_usage::copy_source
                  | reshade::api::resource_usage::copy_dest))
      && (info->desc.type == reshade::api::resource_type::texture_2d
          || info->desc.type == reshade::api::resource_type::texture_3d
          || info->desc.type == reshade::api::resource_type::surface)
      && info->device != nullptr
      && info->device->get_api() == reshade::api::device_api::vulkan) {
    if (auto* data = renodx::utils::data::Get<DeviceData>(info->device); data != nullptr) {
      reshade::api::resource transfer_bridge;
      const bool found_transfer_bridge = data->texture_transfer_bridges.erase_if(info->resource.handle, [&](const auto& pair) {
        transfer_bridge = pair.second;
        return true;
      });
      if (found_transfer_bridge) {
        pending_resource_destroys.insert({
            .device = info->device,
            .resource = transfer_bridge,
        });
      }
    }
  }

  for (const auto view_handle : info->resource_view_handles) {
    pending_resource_view_clone_states.push_back(view_handle);
  }

  if (!info->is_clone && info->fallback.handle != 0u) {
    pending_resource_destroys.insert({
        .device = info->device,
        .resource = info->fallback,
    });
  }

  if (info->clone.handle != 0u) {
#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::OnDestroyResource(destroy cloned resource and views";
    s << ", resource: " << PRINT_PTR(info->resource.handle);
    s << ", clone: " << PRINT_PTR(info->clone.handle);
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

#ifdef DEBUG_LEVEL_0
    if (info->proxy_resource.handle != 0u) {
      std::stringstream s;
      s << "utils::resource::upgrade::OnDestroyResource(destroy proxy resource";
      s << ", resource: " << PRINT_PTR(info->resource.handle);
      s << ", proxy: " << PRINT_PTR(info->proxy_resource.handle);
      s << ")";
      reshade::log::message(reshade::log::level::warning, s.str().c_str());
    }
#endif

    // Device points to original device (may not be current)
    pending_resource_destroys.insert({
        .device = info->device,
        .resource = info->clone,
    });
  }

  if (info->extra_vram != 0u) {
#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::OnDestroyResource(";
    s << "Resource: " << PRINT_PTR(info->resource.handle);
    s << ", clone: " << PRINT_PTR(info->clone.handle);
    s << ", -vram: " << info->extra_vram;
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
    info->extra_vram = 0;
  }
}

struct CopyRedirectBuffer {
  CopyRedirectBuffer() = default;

  explicit CopyRedirectBuffer(const utils::resource::ResourceInfo& info)
      : desc(info.desc), clone(info.clone), device(info.device), initial_state(info.initial_state) {}

  reshade::api::resource_desc desc;
  reshade::api::resource clone = {0u};
  reshade::api::device* device = nullptr;
  reshade::api::resource_usage initial_state = reshade::api::resource_usage::undefined;
};

struct CopyRedirectBufferRouting {
  explicit CopyRedirectBufferRouting(const utils::resource::ResourceInfo& info)
      : type(info.desc.type), size(info.desc.buffer.size), clone(info.clone) {}

  reshade::api::resource_type type;
  uint64_t size;
  reshade::api::resource clone;
};

struct CopyRedirectTexture {
  reshade::api::resource_desc desc;
  reshade::api::resource_desc fallback_desc;
  bool clone_enabled = false;
  reshade::api::resource clone = {0u};
  utils::resource::ResourceUpgradeInfo* upgrade_target = nullptr;
  utils::resource::ResourceUpgradeInfo* clone_target = nullptr;
};

struct CopyRedirectTextureRouting {
  explicit CopyRedirectTextureRouting(const utils::resource::ResourceInfo& info)
      : usage(info.desc.usage),
        clone_enabled(info.clone_enabled),
        clone(info.clone),
        upgrade_target(info.upgrade_target),
        clone_target(info.clone_target) {}

  reshade::api::resource_usage usage;
  bool clone_enabled;
  reshade::api::resource clone;
  utils::resource::ResourceUpgradeInfo* upgrade_target;
  utils::resource::ResourceUpgradeInfo* clone_target;
};

// Retained for downstream source compatibility; transfer callbacks use the routing-only snapshot below.
inline bool GetCopyRedirectBuffer(
    const reshade::api::resource& resource,
    CopyRedirectBuffer* buffer) {
  return utils::resource::GetResourceInfo(resource, [buffer](const utils::resource::ResourceInfo& info) {
    buffer->desc = info.desc;
    buffer->clone = info.clone;
    buffer->device = info.device;
    buffer->initial_state = info.initial_state;
  });
}

inline std::optional<CopyRedirectBuffer> GetCopyRedirectBufferSnapshot(
    const reshade::api::resource& resource) {
  std::optional<CopyRedirectBuffer> buffer;
  utils::resource::GetResourceInfo(resource, [&buffer](const utils::resource::ResourceInfo& info) {
    buffer.emplace(info);
  });
  return buffer;
}

inline std::optional<CopyRedirectBufferRouting> GetCopyRedirectBufferRouting(
    const reshade::api::resource& resource) {
  std::optional<CopyRedirectBufferRouting> buffer;
  utils::resource::GetResourceInfo(resource, [&buffer](const utils::resource::ResourceInfo& info) {
    buffer.emplace(info);
  });
  return buffer;
}

// Retained for downstream source compatibility; transfer callbacks use the routing-only snapshot below.
inline bool GetCopyRedirectTexture(
    const reshade::api::resource& resource,
    CopyRedirectTexture* texture) {
  return utils::resource::GetResourceInfo(resource, [texture](const utils::resource::ResourceInfo& info) {
    texture->desc = info.desc;
    texture->fallback_desc = info.fallback_desc;
    texture->clone_enabled = info.clone_enabled;
    texture->clone = info.clone;
    texture->upgrade_target = info.upgrade_target;
    texture->clone_target = info.clone_target;
  });
}

inline std::optional<CopyRedirectTextureRouting> GetCopyRedirectTextureRouting(
    const reshade::api::resource& resource) {
  std::optional<CopyRedirectTextureRouting> texture;
  utils::resource::GetResourceInfo(resource, [&texture](const utils::resource::ResourceInfo& info) {
    texture.emplace(info);
  });
  return texture;
}

inline utils::resource::ResourceUpgradeInfo* ResolveBufferUpgradeTarget(
    const bool is_vulkan,
    utils::resource::ResourceUpgradeInfo* upgrade_target,
    utils::resource::ResourceUpgradeInfo* clone_target) {
  if (!is_vulkan) {
    return clone_target;
  }
  if (upgrade_target != nullptr) {
    return upgrade_target;
  }
  return clone_target;
}

inline bool BufferMayRedirect(
    const CopyRedirectBuffer& buffer,
    const utils::resource::ResourceUpgradeInfo* buffer_target) {
  if (buffer.desc.type != reshade::api::resource_type::buffer) {
    return false;
  }
  return buffer.clone.handle != 0u || BufferBitDepthUpsizeRatio(buffer_target) != 0u;
}

inline bool BufferMayRedirect(
    const CopyRedirectBufferRouting& buffer,
    const utils::resource::ResourceUpgradeInfo* buffer_target) {
  if (buffer.type != reshade::api::resource_type::buffer) {
    return false;
  }
  return buffer.clone.handle != 0u || BufferBitDepthUpsizeRatio(buffer_target) != 0u;
}

inline bool TextureMayRedirect(const CopyRedirectTexture& texture) {
  return texture.clone_enabled;
}

inline reshade::api::resource ResolveTextureCloneRedirect(
    const reshade::api::resource& resource,
    const CopyRedirectTexture& texture) {
  if (!TextureMayRedirect(texture)) {
    return {0u};
  }

  auto clone = texture.clone;
  if (clone.handle == 0u) {
    clone = CloneResource(resource);
  }
  return clone;
}

inline bool TextureMayRedirect(const CopyRedirectTextureRouting& texture) {
  return texture.clone_enabled;
}

inline reshade::api::resource ResolveTextureCloneRedirect(
    const reshade::api::resource& resource,
    const CopyRedirectTextureRouting& texture) {
  if (!TextureMayRedirect(texture)) {
    return {0u};
  }

  auto clone = texture.clone;
  if (clone.handle == 0u) {
    clone = CloneResource(resource);
  }
  return clone;
}

inline reshade::api::resource ResolveTextureTransferBridge(
    reshade::api::device* device,
    const reshade::api::resource& texture_resource,
    const utils::resource::ResourceUpgradeInfo* target) {
  if (vulkan_buffer_texture_transfer_mode != VulkanBufferTextureTransferMode::TEXTURE_BRIDGE
      || device == nullptr
      || texture_resource.handle == 0u
      || target == nullptr
      || target->old_format == target->new_format) {
    return {0u};
  }

  auto* data = renodx::utils::data::Get<DeviceData>(device);
  if (data == nullptr || !data->supports_vulkan_blit) return {0u};

  reshade::api::resource bridge;
  if (data->texture_transfer_bridges.if_contains(texture_resource.handle, [&](const auto& pair) {
        bridge = pair.second;
      })) {
    return bridge;
  }

  std::optional<reshade::api::resource_desc> bridge_desc;
  utils::resource::GetResourceInfo(texture_resource, [&bridge_desc](const utils::resource::ResourceInfo& info) {
    // Direct upgrades replaced desc and need the application fallback; clone upgrades retain desc.
    if (info.upgrade_target != nullptr) {
      bridge_desc.emplace(info.fallback_desc);
    } else {
      bridge_desc.emplace(info.desc);
    }
  });
  if (!bridge_desc.has_value()) return {0u};
  bridge_desc->texture.format = target->old_format;
  bridge_desc->heap = reshade::api::memory_heap::gpu_only;
  bridge_desc->usage = reshade::api::resource_usage::copy_source
                       | reshade::api::resource_usage::copy_dest;
  bridge_desc->flags = reshade::api::resource_flags::none;

  reshade::api::resource created_bridge;
  const bool created = device->create_resource(
      bridge_desc.value(),
      nullptr,
      reshade::api::resource_usage::copy_dest,
      &created_bridge);
  if (!created || created_bridge.handle == 0u) return {0u};

  const bool published_bridge = data->texture_transfer_bridges.lazy_emplace_l(
      texture_resource.handle,
      [&](const auto& pair) {
        bridge = pair.second;
      },
      [&](const auto& ctor) {
        ctor(texture_resource.handle, created_bridge);
        bridge = created_bridge;
      });
  if (!published_bridge) {
    device->destroy_resource(created_bridge);
  }
#ifdef DEBUG_LEVEL_0
  else {
    std::stringstream s;
    s << "utils::resource::upgrade::ResolveTextureTransferBridge(created old-format transfer bridge";
    s << ", resource: " << PRINT_PTR(texture_resource.handle);
    s << ", bridge: " << PRINT_PTR(created_bridge.handle);
    s << ", format: " << target->old_format;
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
  }
#endif
  return bridge;
}

inline reshade::api::resource ResolveBufferCloneRedirect(
    const reshade::api::resource& resource,
    const CopyRedirectBuffer& buffer,
    utils::resource::ResourceUpgradeInfo* buffer_target,
    reshade::api::command_list* staging_cmd_list = nullptr) {
  auto clone = buffer.clone;
  if (clone.handle == 0u) {
    utils::resource::ResourceInfo buffer_clone_info = {
        .device = buffer.device,
        .desc = buffer.desc,
        .resource = resource,
        .clone_target = buffer_target,
        .initial_state = buffer.initial_state,
    };
    clone = CloneResource(resource, std::move(buffer_clone_info));
  }
  if (clone.handle == 0u) {
    return {0u};
  }

  if (staging_cmd_list != nullptr) {
    constexpr auto offset = 0u;
    staging_cmd_list->copy_buffer_region(resource, offset, clone, offset, buffer.desc.buffer.size);
    staging_cmd_list->barrier(
        clone,
        reshade::api::resource_usage::copy_dest,
        reshade::api::resource_usage::copy_source);
  }
  return clone;
}

inline reshade::api::resource ResolveBufferCloneRedirect(
    const reshade::api::resource& resource,
    const CopyRedirectBufferRouting& buffer,
    utils::resource::ResourceUpgradeInfo* buffer_target,
    reshade::api::command_list* staging_cmd_list = nullptr) {
  auto clone = buffer.clone;
  if (clone.handle == 0u) {
    auto buffer_snapshot = GetCopyRedirectBufferSnapshot(resource);
    if (!buffer_snapshot.has_value()) return {0u};
    clone = ResolveBufferCloneRedirect(resource, buffer_snapshot.value(), buffer_target);
  }
  if (clone.handle == 0u) return {0u};

  if (staging_cmd_list != nullptr) {
    constexpr auto offset = 0u;
    staging_cmd_list->copy_buffer_region(resource, offset, clone, offset, buffer.size);
    staging_cmd_list->barrier(
        clone,
        reshade::api::resource_usage::copy_dest,
        reshade::api::resource_usage::copy_source);
  }
  return clone;
}

inline bool OnCopyBufferToTexture(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    uint64_t source_offset,
    uint32_t row_length,
    uint32_t slice_height,
    reshade::api::resource dest,
    uint32_t dest_subresource,
    const reshade::api::subresource_box* dest_box) {
  const bool is_vulkan = cmd_list->get_device()->get_api() == reshade::api::device_api::vulkan;
  if (!is_vulkan
      || vulkan_buffer_texture_transfer_mode == VulkanBufferTextureTransferMode::DISABLED) {
    return false;
  }

  auto source_buffer = GetCopyRedirectBufferRouting(source);
  if (!source_buffer.has_value()) return false;

  auto dest_texture = GetCopyRedirectTextureRouting(dest);
  if (!dest_texture.has_value()) return false;

  utils::resource::ResourceUpgradeInfo* buffer_target = ResolveBufferUpgradeTarget(
      is_vulkan,
      dest_texture->upgrade_target,
      dest_texture->clone_target);

  auto dest_final = dest;
  if (TextureMayRedirect(dest_texture.value())) {
    const auto dest_clone = ResolveTextureCloneRedirect(dest, dest_texture.value());
    if (dest_clone.handle != 0u) {
      dest_final = dest_clone;
    }
  }

  if (vulkan_buffer_texture_transfer_mode == VulkanBufferTextureTransferMode::TEXTURE_BRIDGE
      && buffer_target != nullptr
      && buffer_target->old_format != buffer_target->new_format
      && (dest_final.handle != dest.handle || dest_texture->upgrade_target != nullptr)) {
    const auto* data = renodx::utils::data::Get<DeviceData>(cmd_list->get_device());
    if (data == nullptr || !data->supports_vulkan_blit) return false;

    const bool use_base_texture = dest_texture->upgrade_target == nullptr
                                  && dest_final.handle != dest.handle
                                  && renodx::utils::bitwise::HasFlag(
                                      dest_texture->usage,
                                      reshade::api::resource_usage::copy_source
                                          | reshade::api::resource_usage::copy_dest);
    const auto conversion_texture = use_base_texture
                                        ? dest
                                        : ResolveTextureTransferBridge(
                                              cmd_list->get_device(),
                                              dest,
                                              buffer_target);
    if (conversion_texture.handle == 0u) return false;

    cmd_list->copy_buffer_to_texture(
        source,
        source_offset,
        row_length,
        slice_height,
        conversion_texture,
        dest_subresource,
        dest_box);
    cmd_list->barrier(
        conversion_texture,
        reshade::api::resource_usage::copy_dest,
        reshade::api::resource_usage::copy_source);
    cmd_list->copy_texture_region(
        conversion_texture,
        dest_subresource,
        dest_box,
        dest_final,
        dest_subresource,
        dest_box,
        reshade::api::filter_mode::min_mag_mip_point);
    cmd_list->barrier(
        conversion_texture,
        reshade::api::resource_usage::copy_source,
        reshade::api::resource_usage::copy_dest);
    return true;
  }

  const bool source_may_redirect = BufferMayRedirect(source_buffer.value(), buffer_target);
  const bool dest_may_redirect = TextureMayRedirect(dest_texture.value());
  if (!source_may_redirect && !dest_may_redirect) return false;

  auto source_final = source;
  if (source_may_redirect) {
    const auto source_clone = ResolveBufferCloneRedirect(source, source_buffer.value(), buffer_target, cmd_list);
    if (source_clone.handle != 0u) {
      source_final = source_clone;
#ifdef DEBUG_LEVEL_0
      if (buffer_target != nullptr) {
        std::stringstream s;
        s << "utils::resource::upgrade::OnCopyBufferToTexture(Redirecting buffer to cloned buffer ";
        s << PRINT_PTR(source.handle);
        s << " => " << PRINT_PTR(source_clone.handle);
        s << ", dest texture format: " << buffer_target->old_format << " => " << buffer_target->new_format;
        s << ")";
        reshade::log::message(reshade::log::level::debug, s.str().c_str());
      }
#endif
    }
  }

  const bool source_changed = source_final.handle != source.handle;
  const bool dest_changed = dest_final.handle != dest.handle;

  // Nothing to redirect — let the original API call proceed (e.g. create-time upgraded dest, no clone).
  if (!source_changed && !dest_changed) {
    return false;
  }

#ifdef DEBUG_LEVEL_1
  {
    std::stringstream s;
    s << "utils::resource::upgrade::OnCopyBufferToTexture(";
    if (source_changed) {
      s << PRINT_PTR(source.handle);
      s << " => " << PRINT_PTR(source_final.handle);
    } else {
      s << PRINT_PTR(source.handle);
    }
    s << " => ";
    if (dest_changed) {
      s << PRINT_PTR(dest.handle);
      s << " => " << PRINT_PTR(dest_final.handle);
    } else {
      s << PRINT_PTR(dest.handle);
    }
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
  }
#endif

  cmd_list->copy_buffer_to_texture(source_final, source_offset, row_length, slice_height, dest_final, dest_subresource, dest_box);
  return true;
}

inline bool OnCopyTextureToBuffer(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    uint32_t source_subresource,
    const reshade::api::subresource_box* source_box,
    reshade::api::resource dest,
    uint64_t dest_offset,
    uint32_t row_length,
    uint32_t slice_height) {
  const bool is_vulkan = cmd_list->get_device()->get_api() == reshade::api::device_api::vulkan;
  if (!is_vulkan
      || vulkan_buffer_texture_transfer_mode == VulkanBufferTextureTransferMode::DISABLED) {
    return false;
  }

  auto source_texture = GetCopyRedirectTextureRouting(source);
  if (!source_texture.has_value()) return false;

  auto dest_buffer = GetCopyRedirectBufferRouting(dest);
  if (!dest_buffer.has_value()) return false;

  utils::resource::ResourceUpgradeInfo* buffer_target = ResolveBufferUpgradeTarget(
      is_vulkan,
      source_texture->upgrade_target,
      source_texture->clone_target);

  const bool source_may_redirect = TextureMayRedirect(source_texture.value());
  auto source_final = source;
  if (source_may_redirect) {
    const auto source_clone = ResolveTextureCloneRedirect(source, source_texture.value());
    if (source_clone.handle != 0u) {
      source_final = source_clone;
    }
  }

  if (vulkan_buffer_texture_transfer_mode == VulkanBufferTextureTransferMode::TEXTURE_BRIDGE
      && buffer_target != nullptr
      && buffer_target->old_format != buffer_target->new_format
      && (source_final.handle != source.handle || source_texture->upgrade_target != nullptr)) {
    const auto* data = renodx::utils::data::Get<DeviceData>(cmd_list->get_device());
    if (data == nullptr || !data->supports_vulkan_blit) return false;

    const bool use_base_texture = source_texture->upgrade_target == nullptr
                                  && source_final.handle != source.handle
                                  && renodx::utils::bitwise::HasFlag(
                                      source_texture->usage,
                                      reshade::api::resource_usage::copy_source
                                          | reshade::api::resource_usage::copy_dest);
    const auto conversion_texture = use_base_texture
                                        ? source
                                        : ResolveTextureTransferBridge(
                                              cmd_list->get_device(),
                                              source,
                                              buffer_target);
    if (conversion_texture.handle == 0u) return false;

    if (use_base_texture) {
      cmd_list->barrier(
          conversion_texture,
          reshade::api::resource_usage::copy_source,
          reshade::api::resource_usage::copy_dest);
    }

    cmd_list->copy_texture_region(
        source_final,
        source_subresource,
        source_box,
        conversion_texture,
        source_subresource,
        source_box,
        reshade::api::filter_mode::min_mag_mip_point);
    cmd_list->barrier(
        conversion_texture,
        reshade::api::resource_usage::copy_dest,
        reshade::api::resource_usage::copy_source);
    cmd_list->copy_texture_to_buffer(
        conversion_texture,
        source_subresource,
        source_box,
        dest,
        dest_offset,
        row_length,
        slice_height);
    if (!use_base_texture) {
      cmd_list->barrier(
          conversion_texture,
          reshade::api::resource_usage::copy_source,
          reshade::api::resource_usage::copy_dest);
    }
    return true;
  }

  const bool dest_may_redirect = BufferMayRedirect(dest_buffer.value(), buffer_target);
  if (!source_may_redirect && !dest_may_redirect) return false;

  auto dest_final = dest;
  if (dest_may_redirect) {
    const auto dest_clone = ResolveBufferCloneRedirect(dest, dest_buffer.value(), buffer_target);
    if (dest_clone.handle != 0u) {
      dest_final = dest_clone;
#ifdef DEBUG_LEVEL_0
      if (buffer_target != nullptr) {
        std::stringstream s;
        s << "utils::resource::upgrade::OnCopyTextureToBuffer(Redirecting to cloned buffer ";
        s << PRINT_PTR(dest.handle);
        s << " => " << PRINT_PTR(dest_clone.handle);
        s << ", source texture format: " << buffer_target->old_format << " => " << buffer_target->new_format;
        s << ")";
        reshade::log::message(reshade::log::level::debug, s.str().c_str());
      }
#endif
    }
  }

  const bool source_changed = source_final.handle != source.handle;
  const bool dest_changed = dest_final.handle != dest.handle;

  if (!source_changed && !dest_changed) {
    return false;
  }

#ifdef DEBUG_LEVEL_1
  {
    std::stringstream s;
    s << "utils::resource::upgrade::OnCopyTextureToBuffer(";
    if (source_changed) {
      s << PRINT_PTR(source.handle);
      s << " => " << PRINT_PTR(source_final.handle);
    } else {
      s << PRINT_PTR(source.handle);
    }
    s << " => ";
    if (dest_changed) {
      s << PRINT_PTR(dest.handle);
      s << " => " << PRINT_PTR(dest_final.handle);
    } else {
      s << PRINT_PTR(dest.handle);
    }
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
  }
#endif

  cmd_list->copy_texture_to_buffer(source_final, source_subresource, source_box, dest_final, dest_offset, row_length, slice_height);
  return true;
}

inline bool OnCreateResourceView(
    reshade::api::device* device,
    reshade::api::resource resource,
    reshade::api::resource_usage usage_type,
    reshade::api::resource_view_desc& desc) {
  assert(local_original_resource_view_desc.has_value() == false);
  local_original_resource_view_desc.reset();
  if (resource.handle == 0u) return false;

  // if (device == proxy_device_reshade) return false;

  bool expected = false;
  bool found_upgrade = false;
  bool is_vulkan = device->get_api() == reshade::api::device_api::vulkan;

  reshade::api::resource_desc resource_desc = {};
  bool has_resource_desc = false;

  reshade::api::resource_view_desc current_desc = desc;
  if (desc.type == reshade::api::resource_view_type::unknown || (is_vulkan && desc.type == reshade::api::resource_view_type::buffer)) {
    resource_desc = utils::resource::GetResourceDesc(device, resource);
    has_resource_desc = resource_desc.type != reshade::api::resource_type::unknown;
    if (!has_resource_desc) return false;
    current_desc = utils::resource::PopulateUnknownResourceViewDesc(device, desc, usage_type, resource_desc);
  }

  switch (current_desc.type) {
    case reshade::api::resource_view_type::texture_1d:
    case reshade::api::resource_view_type::texture_1d_array:
    case reshade::api::resource_view_type::texture_2d:
    case reshade::api::resource_view_type::texture_2d_array:
    case reshade::api::resource_view_type::texture_2d_multisample:
    case reshade::api::resource_view_type::texture_2d_multisample_array:
    case reshade::api::resource_view_type::texture_3d:
    case reshade::api::resource_view_type::texture_cube:
    case reshade::api::resource_view_type::texture_cube_array:
      break;
    case reshade::api::resource_view_type::buffer:
      return false;
    case reshade::api::resource_view_type::unknown:
      assert(false);
    default:
    case reshade::api::resource_view_type::acceleration_structure:
      return false;
  }

  bool is_back_buffer = false;
  const utils::resource::ResourceUpgradeInfo* upgrade_target = nullptr;
  const utils::resource::ResourceUpgradeInfo* clone_target = nullptr;

  const bool resource_info_found = utils::resource::GetLiveResourceInfo(resource, [&](const utils::resource::ResourceInfo& info) {
    resource_desc = info.desc;
    is_back_buffer = info.is_swap_chain;
    upgrade_target = info.upgrade_target;
    clone_target = info.clone_target;
    has_resource_desc = true;
  });
  if (!has_resource_desc) {
    resource_desc = device->get_resource_desc(resource);
    has_resource_desc = true;

#ifdef DEBUG_LEVEL_0
    {
      std::stringstream s;
      s << "utils::resource::upgrade::OnCreateResourceView(Unknown resource: ";
      s << PRINT_PTR(resource.handle);
      s << ", type: " << desc.type;
      s << ", format: " << desc.format;
      s << ", resource type: " << resource_desc.type;
      s << ", resource format: " << resource_desc.texture.format;
      s << ")";
      reshade::log::message(reshade::log::level::warning, s.str().c_str());
    }
#endif
  }

#ifdef DEBUG_LEVEL_2
  auto old_usage_type = usage_type;
#endif

  usage_type = utils::resource::NormalizeResourceViewUsage(
      device,
      usage_type,
      resource_desc);

#ifdef DEBUG_LEVEL_2
  if (old_usage_type != usage_type) {
    std::stringstream s;
    s << "utils::resource::upgrade::OnCreateResourceView(Override usage type";
    s << ", resource: " << PRINT_PTR(resource.handle);
    s << ", resource usage: " << std::hex << static_cast<uint32_t>(usage_type) << std::dec;
    s << ", view usage: " << std::hex << static_cast<uint32_t>(old_usage_type) << std::dec << " => " << std::hex << static_cast<uint32_t>(usage_type) << std::dec;
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
  }
#endif

  if (current_desc.format == reshade::api::format::unknown) {
    current_desc = utils::resource::PopulateUnknownResourceViewDesc(device, desc, usage_type, resource_desc);
    if (current_desc.format == reshade::api::format::unknown) {
      std::stringstream s;
      s << "utils::resource::upgrade::OnCreateResourceView(Unknown format for resource view: ";
      s << PRINT_PTR(resource.handle);
      s << ", type: " << current_desc.type;
      s << ")";
      reshade::log::message(reshade::log::level::warning, s.str().c_str());
      // assert(current_desc.format != reshade::api::format::unknown);
      return false;
    }
  }

  reshade::api::resource_view_desc new_desc = current_desc;
  const auto typeless_resource_format = utils::resource::FormatToTypeless(resource_desc.texture.format);
  const auto typeless_view_format = utils::resource::FormatToTypeless(current_desc.format);
  bool forced_native_format = false;

  const auto log_unexpected_create_resource_view = [&](const char* reason, bool will_assert) {
    std::stringstream s;
    s << "utils::resource::upgrade::OnCreateResourceView(";
    s << "unexpected";
    s << ", reason: " << reason;
    s << ", will_assert: " << (will_assert ? "true" : "false");
    s << ", forced_native_format: " << (forced_native_format ? "true" : "false");
    s << ", view type: " << desc.type << " => " << current_desc.type << " => " << new_desc.type;
    s << ", view format: " << desc.format << " => " << current_desc.format << " => " << new_desc.format;
    s << ", typeless view/resource: " << typeless_view_format << " => " << typeless_resource_format;
    s << ", resource: " << PRINT_PTR(resource.handle);
    s << ", resource width: " << resource_desc.texture.width;
    s << ", resource height: " << resource_desc.texture.height;
    s << ", resource format: " << resource_desc.texture.format;
    s << ", resource usage: " << usage_type;
    s << ", tracked resource: " << (resource_info_found ? "true" : "false");
    s << ", is_back_buffer: " << (is_back_buffer ? "true" : "false");
    s << ", has_upgrade_target: " << (upgrade_target != nullptr ? "true" : "false");
    s << ", has_clone_target: " << (clone_target != nullptr ? "true" : "false");
    s << ")";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
  };

  if (is_back_buffer) {
    // Back buffers should have their upgrade_target set already
    // Treat no differently than other resources
  }
  if (upgrade_target != nullptr) {
    const auto* target = upgrade_target;
    if (auto format = target->FindViewUpgrade(usage_type, current_desc.format);
        format != reshade::api::format::unknown) {
      new_desc.format = format;
      found_upgrade = true;
      expected = true;
    }
  }
  if (upgrade_target != nullptr) {
    if (!found_upgrade) {
      log_unexpected_create_resource_view("missing upgrade-target view format remap", false);
    }
  } else {
    // Resource upgrades in general may cause format mismatches
    // ReShade encodes these Vulkan component mappings as distinct view formats.
    const bool is_vulkan_component_mapped_view = is_vulkan
      && ((current_desc.format == reshade::api::format::a8_unorm
         && resource_desc.texture.format == reshade::api::format::r8_unorm)
        || (current_desc.format == reshade::api::format::b8g8r8x8_unorm
          && resource_desc.texture.format == reshade::api::format::b8g8r8a8_unorm)
        || (current_desc.format == reshade::api::format::b8g8r8x8_unorm_srgb
          && resource_desc.texture.format == reshade::api::format::b8g8r8a8_unorm_srgb));
    if (typeless_resource_format != typeless_view_format && !is_vulkan_component_mapped_view) {
      if (resource_desc.texture.format != typeless_resource_format) {
        switch (resource_desc.texture.format) {
          case reshade::api::format::r8g8b8a8_unorm:
          case reshade::api::format::b8g8r8a8_unorm:
          case reshade::api::format::r8g8b8a8_unorm_srgb:
          case reshade::api::format::b8g8r8a8_unorm_srgb:
          case reshade::api::format::r10g10b10a2_unorm:
          case reshade::api::format::b10g10r10a2_unorm:
          case reshade::api::format::r16g16b16a16_float:
            new_desc.format = resource_desc.texture.format;
            expected = false;
            found_upgrade = true;
            break;
          default:
            if (renodx::utils::resource::IsCompressible(current_desc.format, resource_desc.texture.format)) {
              break;
            }
            new_desc.format = resource_desc.texture.format;
            forced_native_format = true;
            log_unexpected_create_resource_view("invalid typed view/resource format mismatch", true);
            assert(false && "utils::resource::upgrade::OnCreateResourceView(invalid typed view/resource format mismatch; coerced to native resource format for post-assert continuation)");
        }
      }
    }
  }

  const bool changed = (current_desc.format != new_desc.format);

#if defined(DEBUG_LEVEL_1) || defined(DEBUG_LEVEL_0)
#ifdef DEBUG_LEVEL_1
  if (true) {
#else
  if (changed) {
#endif
    std::stringstream s;
    s << "utils::resource::upgrade::OnCreateResourceView(" << (changed ? "upgrading" : "logging");
    s << ", found_upgrade: " << (found_upgrade ? "true" : "false");
    if (is_back_buffer) {
      s << ", back buffer view";
    }
    s << ", expected: " << (expected ? "true" : "false");
    s << ", forced_native_format: " << (forced_native_format ? "true" : "false");
    s << ", view type: " << desc.type << " => " << current_desc.type;
    s << ", view format: " << desc.format << " => " << current_desc.format << " => " << new_desc.format;
    s << ", typeless view/resource: " << typeless_view_format << " => " << typeless_resource_format;
    s << ", resource: " << PRINT_PTR(resource.handle);
    s << ", resource width: " << resource_desc.texture.width;
    s << ", resource height: " << resource_desc.texture.height;
    s << ", resource format: " << resource_desc.texture.format;
    s << ", resource usage: " << usage_type;
    s << ", tracked resource: " << (resource_info_found ? "true" : "false");
    s << ", has_upgrade_target: " << (upgrade_target != nullptr ? "true" : "false");
    s << ", has_clone_target: " << (clone_target != nullptr ? "true" : "false");
    s << ")";
    reshade::log::message(reshade::log::level::info, s.str().c_str());
  };
#endif

  if (shared.data->use_resource_cloning) {
    if (clone_target != nullptr) {
      const auto* upgrade_info = clone_target;
      if (!upgrade_info->use_resource_view_cloning_and_upgrade) {
        return false;
      }
      // Upgrade on init instead (allows resource view handle reuse)
      // Cloning with upgrade

      // local_original_resource_view =
    }
  }
  if (!changed) return false;

  local_original_resource_view_desc = desc;

  desc.type = new_desc.type;
  desc.format = new_desc.format;

  return true;
}

inline void OnInitResourceViewInfo(utils::resource::ResourceViewInfo* resource_view_info) {
  if (local_original_resource_view_desc.has_value()) {
    resource_view_info->fallback_desc = local_original_resource_view_desc.value();
    local_original_resource_view_desc.reset();
  }

  if (!shared.IsEventHandler()) return;

  if (resource_view_info->device->get_api() != reshade::api::device_api::d3d12) return;

  if (resource_view_info->clone_target == nullptr) return;
  if (resource_view_info->clone_target->use_resource_view_hot_swap) return;
  if (!resource_view_info->clone_target->use_resource_view_cloning
      && !resource_view_info->clone_target->use_resource_view_cloning_and_upgrade) return;

  switch (resource_view_info->usage) {
    case reshade::api::resource_usage::render_target:
    case reshade::api::resource_usage::shader_resource:
    case reshade::api::resource_usage::unordered_access:
      break;
    default:
      return;
  }

  // Copy locally
  pending_dx12_clone_resource_view_info = *resource_view_info;

#ifdef DEBUG_LEVEL_1
  {
    std::stringstream s;
    s << "utils::resource::upgrade::OnInitResourceViewInfo(queue d3d12 fast clone";
    s << ", resource: " << PRINT_PTR(resource_view_info->original_resource.handle);
    s << ", view: " << PRINT_PTR(resource_view_info->view.handle);
    s << ", usage: " << resource_view_info->usage;
    s << ", desc type: " << resource_view_info->desc.type;
    s << ", desc format: " << resource_view_info->desc.format;
    s << ", target: " << resource_view_info->clone_target->name;
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
  }
#endif
}

inline void OnInitResourceView(
    reshade::api::device* device,
    reshade::api::resource resource,
    reshade::api::resource_usage usage_type,
    const reshade::api::resource_view_desc& desc,
    reshade::api::resource_view view) {
  if (device->get_api() != reshade::api::device_api::d3d12) return;

  if (!pending_dx12_clone_resource_view_info.has_value()) return;
  if (pending_dx12_clone_resource_view_info->device != device || pending_dx12_clone_resource_view_info->view.handle != view.handle) {
#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::OnInitResourceView(skip d3d12 fast clone; pending mismatch";
    s << ", pending device: " << pending_dx12_clone_resource_view_info->device;
    s << ", current device: " << device;
    s << ", pending view: " << PRINT_PTR(pending_dx12_clone_resource_view_info->view.handle);
    s << ", current view: " << PRINT_PTR(view.handle);
    s << ", current resource: " << PRINT_PTR(resource.handle);
    s << ")";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
    return;
  }
  if (resource.handle == 0u || pending_dx12_clone_resource_view_info->original_resource.handle != resource.handle) {
#ifdef DEBUG_LEVEL_0
    std::stringstream s;
    s << "utils::resource::upgrade::OnInitResourceView(reset d3d12 fast clone; resource mismatch";
    s << ", pending resource: " << PRINT_PTR(pending_dx12_clone_resource_view_info->original_resource.handle);
    s << ", current resource: " << PRINT_PTR(resource.handle);
    s << ", view: " << PRINT_PTR(view.handle);
    s << ")";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
#endif
    pending_dx12_clone_resource_view_info.reset();
    return;
  }
  if (pending_dx12_clone_resource_view_info->usage != usage_type) {
#ifdef DEBUG_LEVEL_0
    std::stringstream s;
    s << "utils::resource::upgrade::OnInitResourceView(reset d3d12 fast clone; usage mismatch";
    s << ", resource: " << PRINT_PTR(resource.handle);
    s << ", view: " << PRINT_PTR(view.handle);
    s << ", pending usage: " << pending_dx12_clone_resource_view_info->usage;
    s << ", current usage: " << usage_type;
    s << ")";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
#endif
    pending_dx12_clone_resource_view_info.reset();
    return;
  }
  pending_dx12_clone_resource_view_info.reset();

  const auto clone = GetResourceViewClone(view, {.activate = true});

  if (clone.handle == 0u) {
#ifdef DEBUG_LEVEL_0
    std::stringstream s;
    s << "utils::resource::upgrade::OnInitResourceView(failed d3d12 fast clone";
    s << ", resource: " << PRINT_PTR(resource.handle);
    s << ", view: " << PRINT_PTR(view.handle);
    s << ", usage: " << usage_type;
    s << ", desc type: " << desc.type;
    s << ", desc format: " << desc.format;
    s << ")";
    reshade::log::message(reshade::log::level::warning, s.str().c_str());
#endif
    return;
  }

  const auto heap_type = usage_type == reshade::api::resource_usage::render_target
                             ? D3D12_DESCRIPTOR_HEAP_TYPE_RTV
                             : D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;

  const D3D12_CPU_DESCRIPTOR_HANDLE destination_descriptor = {static_cast<SIZE_T>(view.handle)};
  const D3D12_CPU_DESCRIPTOR_HANDLE source_descriptor = {static_cast<SIZE_T>(clone.handle)};

  auto* dx12_device = reinterpret_cast<ID3D12Device*>(static_cast<uintptr_t>(device->get_native()));  // NOLINT(performance-no-int-to-ptr)

  dx12_device->CopyDescriptorsSimple(1u, destination_descriptor, source_descriptor, heap_type);

#ifdef DEBUG_LEVEL_1
  {
    std::stringstream s;
    s << "utils::resource::upgrade::OnInitResourceView(copied d3d12 fast clone descriptor";
    s << ", resource: " << PRINT_PTR(resource.handle);
    s << ", view: " << PRINT_PTR(view.handle);
    s << " => clone: " << PRINT_PTR(clone.handle);
    s << ", usage: " << usage_type;
    s << ", heap_type: " << heap_type;
    s << ", desc type: " << desc.type;
    s << ", desc format: " << desc.format;
    s << ")";
    reshade::log::message(reshade::log::level::info, s.str().c_str());
  }
#endif
}

inline void OnDestroyResourceViewInfo(utils::resource::ResourceViewInfo* resource_view_info) {
  if (!shared.IsEventHandler()) return;

#ifdef DEBUG_LEVEL_2
  bool is_swap_chain = false;
  if (resource_view_info->original_resource.handle != 0u) {
    utils::resource::GetResourceInfo(resource_view_info->original_resource, [&is_swap_chain](const utils::resource::ResourceInfo& info) {
      is_swap_chain = info.is_swap_chain && !info.destroyed;
    });
  }
  if (is_swap_chain) {
    reshade::log::message(reshade::log::level::warning, "Destroyed swapchain RTV");
  }
#endif
  if (resource_view_info->clone.handle != 0u) {
    assert(resource_view_info->device != nullptr);
    pending_resource_view_destroys.insert({
        .device = resource_view_info->device,
        .view = resource_view_info->clone,
    });
  }

  if (!resource_view_info->is_clone && resource_view_info->fallback.handle != 0u) {
    assert(resource_view_info->device != nullptr);
    pending_resource_view_destroys.insert({
        .device = resource_view_info->device,
        .view = resource_view_info->fallback,
    });
  }
}

inline void OnAfterDestroy() {
  std::vector<uint64_t> resource_view_clone_states;
  std::set<PendingResourceDestroyKey> resource_destroys;
  std::set<PendingResourceViewDestroyKey> resource_view_destroys;
  resource_view_clone_states.swap(pending_resource_view_clone_states);
  resource_destroys.swap(pending_resource_destroys);
  resource_view_destroys.swap(pending_resource_view_destroys);

  UpdateResourceViewsCloneState(resource_view_clone_states, false, false);

  for (const auto& value : resource_view_destroys) {
    auto* device = value.device;
    const auto view = value.view;
    if (device == nullptr || view.handle == 0u) continue;
    const bool can_destroy_device_resources = CanDestroyResourcesForDevice(device);

    bool should_destroy = false;
    const auto found = utils::resource::UpdateResourceViewInfo(view, [&](utils::resource::ResourceViewInfo* info) {
      if (info->destroyed) return;
      if (info->device != nullptr && info->device != device) return;

      if (info->device == nullptr) {
        info->device = device;
      }

      info->destroyed = true;
      should_destroy = true;
    });
    if ((!found || should_destroy) && can_destroy_device_resources) {
      device->destroy_resource_view(view);
    }
  }
  for (const auto& value : resource_destroys) {
    auto* device = value.device;
    const auto resource = value.resource;
    if (device == nullptr || resource.handle == 0u) continue;
    const bool can_destroy_device_resources = CanDestroyResourcesForDevice(device);

    bool should_destroy = false;
    const auto found = utils::resource::UpdateResourceInfo(resource, [&](utils::resource::ResourceInfo* info) {
      if (info->destroyed) return;
      if (info->device != nullptr && info->device != device) return;

      if (info->device == nullptr) {
        info->device = device;
      }

      info->destroyed = true;
      should_destroy = true;
    });
    if ((!found || should_destroy) && can_destroy_device_resources) {
      device->destroy_resource(resource);
    }
  }
}

// Whether the draws below convert a copy between an upgraded texture and one of the application's format.
static bool HasConvertedCopy(
    reshade::api::device* device,
    reshade::api::format upgraded_format,
    reshade::api::format format) {
  if (upgraded_format != reshade::api::format::r16g16b16a16_float
      && upgraded_format != reshade::api::format::r16g16b16a16_typeless) {
    return false;
  }
  switch (utils::resource::FormatToTypeless(format)) {
    case reshade::api::format::r8g8b8a8_typeless:
    case reshade::api::format::b8g8r8a8_typeless:
    case reshade::api::format::b8g8r8x8_typeless:
    case reshade::api::format::r10g10b10a2_typeless:
    case reshade::api::format::r11g11b10_float:
      return device->get_api() == reshade::api::device_api::d3d11;
    default:
      return false;
  }
}

// The format an upgraded texture had, typed; other_format: that of the texture on the other side of its copy. Unknown when
// the two are of different families: not upgraded, the application's own copy was invalid.
static reshade::api::format FindOriginalFormat(reshade::api::resource upgraded, reshade::api::format other_format) {
  const auto family = utils::resource::FormatToTypeless(other_format);
  auto original_format = reshade::api::format::unknown;
  std::vector<uint64_t> view_handles;
  utils::resource::GetResourceInfo(upgraded, [&](const utils::resource::ResourceInfo& info) {
    if (info.is_swap_chain) {
      // [OURS: the back buffer's description holds the upgraded format and its original is not tracked here] The family
      // of the copy's other side: a valid copy has the same one.
      original_format = family;
    } else if (info.upgraded) {
      original_format = info.fallback_desc.texture.format;
    } else {
      original_format = info.desc.texture.format;
    }
    if (original_format == family) {
      view_handles.assign(info.resource_view_handles.begin(), info.resource_view_handles.end());
    }
  });
  if (utils::resource::FormatToTypeless(original_format) != family) return reshade::api::format::unknown;

  // [OURS: no API names it] A typeless texture and a back buffer do not say how their texels are encoded, the
  // application's render target views do (their upgrades are float): as sRGB when every one of them is, else as UNORM
  // (an application with both reads its own copy as UNORM). A texture without one, but with an unordered access view, is
  // written by shaders that encode themselves (no such view is _SRGB: D3D11.3 functional spec 18.6.8.9): UNORM. Without both
  // (filled by copies) it is encoded as its shader views read it, by the render target views' rule. Not covered: a view the
  // application let go before the copy counts as none; a view made without a description on a swap chain of an _SRGB format,
  // whose recorded format is the upgraded one, counts as UNORM.
  std::optional<bool> target_is_srgb;
  std::optional<bool> shader_is_srgb;
  bool has_unordered_access_view = false;
  for (const auto view_handle : view_handles) {
    utils::resource::GetResourceViewInfo({view_handle}, [&](const utils::resource::ResourceViewInfo& info) {
      if (info.destroyed) return;
      has_unordered_access_view |= info.usage == reshade::api::resource_usage::unordered_access;
      const bool is_target = info.usage == reshade::api::resource_usage::render_target;
      if (!is_target && info.usage != reshade::api::resource_usage::shader_resource) return;
      const bool is_upgraded = info.fallback_desc.format != reshade::api::format::unknown;
      const auto view_format = (is_upgraded ? info.fallback_desc.format : info.desc.format);
      auto* is_srgb = (is_target ? &target_is_srgb : &shader_is_srgb);
      *is_srgb = reshade::api::format_to_default_typed(view_format, 0) != view_format && is_srgb->value_or(true);
    });
  }
  const bool is_srgb = target_is_srgb.value_or(!has_unordered_access_view && shader_is_srgb.value_or(false));
  return reshade::api::format_to_default_typed(original_format, (is_srgb ? 1 : -1));
}

struct ConvertedCopy {
  // The converting function, for the log.
  const char* name;
  // The application's textures of the copy.
  reshade::api::resource source;
  reshade::api::resource dest;
  // Where the source's picture is: the source or its clone.
  reshade::api::resource read_source;
  reshade::api::resource_desc read_desc;
  // The destination's description; a resolve's sized as its subresource.
  reshade::api::resource_desc dest_desc;
  // Typed: as what the source is read and the target drawn.
  reshade::api::format read_format;
  reshade::api::format target_format;
  // The copy reads subresource 0 alone, so the others need no draw.
  bool reads_first_subresource;
  // The result is the source of the application's resolve: a multisampled source is drawn sample by sample into a
  // multisampled texture.
  bool keeps_samples;
};

// Draws the source of an application's copy into a texture of the target format, which is then the source of the copy.
// Null when that failed.
static Microsoft::WRL::ComPtr<ID3D11Texture2D> DrawConvertedCopy(
    reshade::api::command_list* cmd_list,
    EightBitCopyData* data,
    ConvertedCopyState* state,
    const ConvertedCopy& copy) {
  using Microsoft::WRL::ComPtr;

  const auto& read_desc = copy.read_desc;
  auto* native_device = reinterpret_cast<ID3D11Device*>(cmd_list->get_device()->get_native());
  auto* context = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  const std::unique_lock lock(data->mutex);

  const auto log = [&](reshade::log::level level, const std::string& prefix, const std::string& suffix) {
    std::stringstream s;
    s << "utils::resource::upgrade::" << copy.name << "(" << prefix;
    s << read_desc.texture.format << " => " << copy.dest_desc.texture.format;
    s << suffix << ")";
    reshade::log::message(level, s.str().c_str());
  };
  const auto refuse = [&](CopyRefusal kind, const std::string& reason) -> ComPtr<ID3D11Texture2D> {
    if (const uint32_t kind_bit = 1u << static_cast<uint32_t>(kind); (state->logged_refusals & kind_bit) == 0u) {
      state->logged_refusals |= kind_bit;
      log(reshade::log::level::warning, "failed: " + reason + ", ", "");
    }
    return nullptr;
  };
  const auto fail = [&](const char* step, HRESULT result) {
    return refuse(CopyRefusal::FAILED_STEP, std::format("{} 0x{:08x}", step, static_cast<uint32_t>(result)));
  };
  const auto has_desc = [](ID3D11Texture2D* texture, const D3D11_TEXTURE2D_DESC& desc) {
    if (texture == nullptr) return false;
    D3D11_TEXTURE2D_DESC texture_desc = {};
    texture->GetDesc(&texture_desc);
    return std::memcmp(&texture_desc, &desc, sizeof(desc)) == 0;
  };

  if (read_desc.type != reshade::api::resource_type::texture_2d || read_desc.texture.depth_or_layers != 1u) {
    return refuse(CopyRefusal::ARRAY_OR_VOLUME, "a texture array or volume");
  }
  const bool is_multisampled = read_desc.texture.samples != 1u;
  if (is_multisampled && !copy.keeps_samples) return refuse(CopyRefusal::MULTISAMPLED_COPY, "a multisampled texture");
  // A resolve's two subresources have one size (D3D11.3 functional spec 5.6.6), dest_desc the destination subresource's:
  // a rule's new size leaves the application's resolve nothing to take.
  if (copy.keeps_samples
      && (read_desc.texture.width != copy.dest_desc.texture.width
          || read_desc.texture.height != copy.dest_desc.texture.height)) {
    return refuse(
        CopyRefusal::SIZES,
        std::format(
            "a resolve between sizes, {}x{} into {}x{}", read_desc.texture.width, read_desc.texture.height,
            copy.dest_desc.texture.width, copy.dest_desc.texture.height));
  }
  if (read_desc.texture.levels != 1u && !copy.reads_first_subresource) {
    return refuse(CopyRefusal::MIPS, "mips past the first");
  }
  // Feature level 10_0 has neither sample-frequency execution (D3D11.3 functional spec 3.5.4.1, from D3D10.1) nor a copy
  // of a multisampled texture (5.6.2: multisampled resources take no part in copies, D3D10's rule, which the D3D11
  // runtime keeps below 10_1: its debug layer's error there): a draw a sample out of the source itself, the sample mask
  // leaving each draw one sample.
  // [OURS: the only FL 10_0 form (the shader's coverage output, oMask, also starts at 10.1: 16.9.4). Which sample a mask
  // bit writes is the hardware's own (17.17), so each pixel takes a permutation of its samples: exact when the resolve
  // averages them; fixed sample patterns only from 10.1 (19.2.4)]
  const bool draws_each_sample = is_multisampled && native_device->GetFeatureLevel() < D3D_FEATURE_LEVEL_10_1;
  // The source's own sample count and quality: a multisampled copy into `readable` takes the whole subresource between
  // equal sample counts (ID3D11DeviceContext::CopySubresourceRegion, remarks).
  DXGI_SAMPLE_DESC sample_desc = {.Count = 1u};
  if (is_multisampled) {
    D3D11_TEXTURE2D_DESC read_source_desc = {};
    reinterpret_cast<ID3D11Texture2D*>(copy.read_source.handle)->GetDesc(&read_source_desc);
    sample_desc = read_source_desc.SampleDesc;
    if (draws_each_sample && (read_source_desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0u) {
      return refuse(
          CopyRefusal::NO_SHADER_RESOURCE,
          "a multisampled texture without a shader resource binding below feature level 10_1 (no copy of one there; the "
          "rule's usage_set can add shader_resource)");
    }
  }

  if (data->vertex_shader == nullptr) {
    const auto result = native_device->CreateVertexShader(
        eight_bit_copy_shaders::VERTEX_SHADER.data(),
        eight_bit_copy_shaders::VERTEX_SHADER.size(),
        nullptr,
        data->vertex_shader.GetAddressOf());
    if (FAILED(result)) return fail("CreateVertexShader", result);
  }
  // std::addressof: ComPtr's operator& gives a reference that releases the shader when it becomes a pointer.
  auto* pixel_shader = std::addressof(data->pixel_shader);
  std::span<const uint8_t> pixel_shader_code = eight_bit_copy_shaders::PIXEL_SHADER;
  if (draws_each_sample) {
    const auto& shaders = eight_bit_copy_shaders::SAMPLE_MASK_PIXEL_SHADERS;
    const auto shader = std::ranges::find(shaders, sample_desc.Count, &eight_bit_copy_shaders::SampleMaskPixelShader::samples);
    // [OURS: no conversion below feature level 10_1 for counts other than 2, 4, 8 and 16 (logged). Shader model 4.0 names
    // the count in the shader (22.4.7), so one shader a count; no FL 10_0 device we know of exposes another. The full
    // form: a shader a count up to 32, the sample mask's bits]
    if (shader == shaders.end()) {
      return refuse(
          CopyRefusal::SAMPLE_COUNT,
          std::format("{} samples below feature level 10_1 (shaders for 2, 4, 8 and 16)", sample_desc.Count));
    }
    pixel_shader = std::addressof(data->sample_mask_pixel_shaders[static_cast<size_t>(shader - shaders.begin())]);
    pixel_shader_code = shader->code;
  } else if (is_multisampled) {
    pixel_shader = std::addressof(data->sample_pixel_shader);
    pixel_shader_code = eight_bit_copy_shaders::SAMPLE_PIXEL_SHADER;
  }
  if (*pixel_shader == nullptr) {
    const auto result = native_device->CreatePixelShader(
        pixel_shader_code.data(),
        pixel_shader_code.size(),
        nullptr,
        pixel_shader->GetAddressOf());
    if (FAILED(result)) return fail("CreatePixelShader", result);
  }
  if (draws_each_sample && data->sample_index_buffer == nullptr) {
    const D3D11_BUFFER_DESC buffer_desc = {
        .ByteWidth = 16u,
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
    };
    const auto result = native_device->CreateBuffer(&buffer_desc, nullptr, data->sample_index_buffer.GetAddressOf());
    if (FAILED(result)) return fail("CreateBuffer", result);
  }

  const D3D11_TEXTURE2D_DESC readable_desc = {
      .Width = read_desc.texture.width,
      .Height = read_desc.texture.height,
      .MipLevels = 1u,
      .ArraySize = 1u,
      .Format = static_cast<DXGI_FORMAT>(copy.read_format),
      .SampleDesc = sample_desc,
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE,
  };
  // Below feature level 10_1, a view of the source for this draw alone: a kept one would keep the application's texture
  // alive past its release (a back buffer could not resize).
  ComPtr<ID3D11ShaderResourceView> source_view;
  if (draws_each_sample) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC source_view_desc = {
        .Format = static_cast<DXGI_FORMAT>(copy.read_format),
        .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS,
    };
    const auto result = native_device->CreateShaderResourceView(
        reinterpret_cast<ID3D11Resource*>(copy.read_source.handle), &source_view_desc, source_view.GetAddressOf());
    if (FAILED(result)) return fail("CreateShaderResourceView", result);
  } else if (!has_desc(state->readable.Get(), readable_desc)) {
    state->readable_view.Reset();
    auto result = native_device->CreateTexture2D(&readable_desc, nullptr, state->readable.ReleaseAndGetAddressOf());
    if (FAILED(result)) return fail("CreateTexture2D", result);
    result = native_device->CreateShaderResourceView(state->readable.Get(), nullptr, state->readable_view.GetAddressOf());
    if (FAILED(result)) {
      state->readable.Reset();
      return fail("CreateShaderResourceView", result);
    }
  }
  // Typeless, drawn through a view of the target format: a resolve takes a typeless source with any destination of the
  // family, a typed one only with its own format (D3D11.3 functional spec 5.6.6).
  auto target_desc = readable_desc;
  target_desc.Format = static_cast<DXGI_FORMAT>(utils::resource::FormatToTypeless(copy.target_format));
  target_desc.BindFlags = D3D11_BIND_RENDER_TARGET;
  const D3D11_RENDER_TARGET_VIEW_DESC target_view_desc = {
      .Format = static_cast<DXGI_FORMAT>(copy.target_format),
      .ViewDimension = (is_multisampled ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D),
  };
  if (!has_desc(state->target.Get(), target_desc)) {
    state->target_view.Reset();
    const auto result = native_device->CreateTexture2D(&target_desc, nullptr, state->target.ReleaseAndGetAddressOf());
    if (FAILED(result)) return fail("CreateTexture2D", result);
  }
  D3D11_RENDER_TARGET_VIEW_DESC kept_view_desc = {};
  if (state->target_view != nullptr) {
    state->target_view->GetDesc(&kept_view_desc);
  }
  if (state->target_view == nullptr || kept_view_desc.Format != target_view_desc.Format) {
    const auto result = native_device->CreateRenderTargetView(
        state->target.Get(), &target_view_desc, state->target_view.ReleaseAndGetAddressOf());
    if (FAILED(result)) {
      state->target.Reset();
      return fail("CreateRenderTargetView", result);
    }
  }

  // The application's state is read back from the context: utils::state only tracks it for add-ons that ask for it.
  ComPtr<ID3D11InputLayout> previous_input_layout;
  context->IAGetInputLayout(previous_input_layout.GetAddressOf());
  D3D11_PRIMITIVE_TOPOLOGY previous_topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  context->IAGetPrimitiveTopology(&previous_topology);
  ComPtr<ID3D11VertexShader> previous_vertex_shader;
  context->VSGetShader(previous_vertex_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11HullShader> previous_hull_shader;
  context->HSGetShader(previous_hull_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11DomainShader> previous_domain_shader;
  context->DSGetShader(previous_domain_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11GeometryShader> previous_geometry_shader;
  context->GSGetShader(previous_geometry_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11PixelShader> previous_pixel_shader;
  context->PSGetShader(previous_pixel_shader.GetAddressOf(), nullptr, nullptr);
  ComPtr<ID3D11ShaderResourceView> previous_view;
  context->PSGetShaderResources(0u, 1u, previous_view.GetAddressOf());
  // Slot 0 takes the sample index below feature level 10_1: kept with its D3D11.1 range where the context has one, as
  // utils::state reads it. This draw runs inside the application's frame, which may not bind it again (ReShade's state
  // block keeps the buffer alone, at present). A whole-buffer binding reads back as offset 0 and 4096 constants.
  ComPtr<ID3D11DeviceContext1> context1;
  ComPtr<ID3D11Buffer> previous_constant_buffer;
  UINT previous_first_constant = 0u;
  UINT previous_constant_count = D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT;
  if (draws_each_sample) {
    if (SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
      context1->PSGetConstantBuffers1(
          0u, 1u, previous_constant_buffer.GetAddressOf(), &previous_first_constant, &previous_constant_count);
    } else {
      context->PSGetConstantBuffers(0u, 1u, previous_constant_buffer.GetAddressOf());
    }
  }
  ComPtr<ID3D11RasterizerState> previous_rasterizer_state;
  context->RSGetState(previous_rasterizer_state.GetAddressOf());
  std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> previous_viewports = {};
  auto previous_viewport_count = static_cast<UINT>(previous_viewports.size());
  context->RSGetViewports(&previous_viewport_count, previous_viewports.data());
  ComPtr<ID3D11BlendState> previous_blend_state;
  std::array<FLOAT, 4> previous_blend_factor = {};
  UINT previous_sample_mask = 0u;
  context->OMGetBlendState(previous_blend_state.GetAddressOf(), previous_blend_factor.data(), &previous_sample_mask);
  ComPtr<ID3D11DepthStencilState> previous_depth_stencil_state;
  UINT previous_stencil_ref = 0u;
  context->OMGetDepthStencilState(previous_depth_stencil_state.GetAddressOf(), &previous_stencil_ref);
  // Setting render targets unbinds the pixel shader's unordered access views: they share slots.
  UINT unordered_access_view_slots = 0u;
  if (const auto feature_level = native_device->GetFeatureLevel(); feature_level >= D3D_FEATURE_LEVEL_11_1) {
    unordered_access_view_slots = D3D11_1_UAV_SLOT_COUNT;
  } else if (feature_level == D3D_FEATURE_LEVEL_11_0) {
    unordered_access_view_slots = D3D11_PS_CS_UAV_REGISTER_COUNT;
  }
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> previous_targets = {};
  std::array<ID3D11UnorderedAccessView*, D3D11_1_UAV_SLOT_COUNT> previous_unordered_access_views = {};
  ComPtr<ID3D11DepthStencilView> previous_depth_stencil_view;
  context->OMGetRenderTargetsAndUnorderedAccessViews(
      static_cast<UINT>(previous_targets.size()), previous_targets.data(), previous_depth_stencil_view.GetAddressOf(),
      0u, unordered_access_view_slots, previous_unordered_access_views.data());

  // Drawn from a copy: a source that is still bound for output, or a staging one, cannot be a shader resource. The
  // source itself below feature level 10_1, after the render targets below have unbound it as one.
  auto* read_view = source_view.Get();
  if (!draws_each_sample) {
    context->CopySubresourceRegion(
        state->readable.Get(), 0u, 0u, 0u, 0u, reinterpret_cast<ID3D11Resource*>(copy.read_source.handle), 0u, nullptr);
    read_view = state->readable_view.Get();
  }
  context->OMSetRenderTargets(1u, state->target_view.GetAddressOf(), nullptr);
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
  context->OMSetDepthStencilState(nullptr, 0u);
  context->RSSetState(nullptr);
  const D3D11_VIEWPORT viewport = {
      .Width = static_cast<FLOAT>(target_desc.Width),
      .Height = static_cast<FLOAT>(target_desc.Height),
      .MaxDepth = 1.f,
  };
  context->RSSetViewports(1u, &viewport);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(data->vertex_shader.Get(), nullptr, 0u);
  context->HSSetShader(nullptr, nullptr, 0u);
  context->DSSetShader(nullptr, nullptr, 0u);
  context->GSSetShader(nullptr, nullptr, 0u);
  context->PSSetShader(pixel_shader->Get(), nullptr, 0u);
  context->PSSetShaderResources(0u, 1u, &read_view);
  if (draws_each_sample) {
    context->PSSetConstantBuffers(0u, 1u, data->sample_index_buffer.GetAddressOf());
    for (UINT sample = 0u; sample < sample_desc.Count; ++sample) {
      const std::array<UINT, 4> sample_index = {sample};
      context->UpdateSubresource(data->sample_index_buffer.Get(), 0u, nullptr, sample_index.data(), 0u, 0u);
      context->OMSetBlendState(nullptr, nullptr, 1u << sample);
      context->Draw(3u, 0u);
    }
  } else {
    context->Draw(3u, 0u);
  }

  // Before the render targets: the source's view must be gone when the source is one again.
  context->PSSetShaderResources(0u, 1u, previous_view.GetAddressOf());
  // The unordered access views start after the last bound render target.
  auto previous_target_count = static_cast<UINT>(previous_targets.size());
  while (previous_target_count != 0u && previous_targets[previous_target_count - 1u] == nullptr) {
    --previous_target_count;
  }
  std::array<UINT, D3D11_1_UAV_SLOT_COUNT> kept_counters = {};
  kept_counters.fill(~0u);
  context->OMSetRenderTargetsAndUnorderedAccessViews(
      previous_target_count, previous_targets.data(), previous_depth_stencil_view.Get(),
      previous_target_count, unordered_access_view_slots - (std::min)(previous_target_count, unordered_access_view_slots),
      &previous_unordered_access_views[previous_target_count], kept_counters.data());
  for (auto* previous_target : previous_targets) {
    if (previous_target != nullptr) {
      previous_target->Release();
    }
  }
  for (auto* previous_unordered_access_view : previous_unordered_access_views) {
    if (previous_unordered_access_view != nullptr) {
      previous_unordered_access_view->Release();
    }
  }
  context->OMSetBlendState(previous_blend_state.Get(), previous_blend_factor.data(), previous_sample_mask);
  context->OMSetDepthStencilState(previous_depth_stencil_state.Get(), previous_stencil_ref);
  context->RSSetState(previous_rasterizer_state.Get());
  context->RSSetViewports(previous_viewport_count, previous_viewports.data());
  context->IASetInputLayout(previous_input_layout.Get());
  context->IASetPrimitiveTopology(previous_topology);
  context->VSSetShader(previous_vertex_shader.Get(), nullptr, 0u);
  context->HSSetShader(previous_hull_shader.Get(), nullptr, 0u);
  context->DSSetShader(previous_domain_shader.Get(), nullptr, 0u);
  context->GSSetShader(previous_geometry_shader.Get(), nullptr, 0u);
  context->PSSetShader(previous_pixel_shader.Get(), nullptr, 0u);
  if (draws_each_sample) {
    if (previous_constant_buffer == nullptr
        || (previous_first_constant == 0u && previous_constant_count == D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT)) {
      context->PSSetConstantBuffers(0u, 1u, previous_constant_buffer.GetAddressOf());
    } else {
      context1->PSSetConstantBuffers1(
          0u, 1u, previous_constant_buffer.GetAddressOf(), &previous_first_constant, &previous_constant_count);
    }
  }

  state->drawn_source = copy.source;
  state->drawn_dest = copy.dest;
  if (std::exchange(state->logged_copy, true)) return state->target;
  if (copy.keeps_samples) {
    // A resolve's destination is a GPU texture (5.6.6: default memory) the frame goes on using, at the application's
    // format: a missed upgrade rule, which a copy for the CPU is not.
    log(reshade::log::level::warning, "",
        std::format(
            ", {}x{}, {} samples: HDR clamped to the application's format, the destination has no upgrade",
            read_desc.texture.width, read_desc.texture.height, sample_desc.Count));
  } else {
    log(reshade::log::level::info, "", "");
  }
  return state->target;
}

// D3D11 only copies and resolves within a format family, so an RGBA16F upgrade cannot be copied into an 8-bit (10-bit,
// R11G11B10) texture of the application (a screenshot or thumbnail read on the CPU). This draws it into a texture of the
// original format instead, the same conversion the application's render target applied (D3D11.3 functional spec 3.2.3.6,
// FLOAT to UNORM, 3.2.3.8, FLOAT to SRGB, and 3.2.2, FLOAT to a smaller one), and returns that texture as the source of
// the copy. keeps_samples: the source of a resolve, multisampled, drawn sample by sample, so that the application's own
// resolve averages the samples its render target would have stored (5.6.6: in linear space for _SRGB, by the
// implementation's algorithm). The caller names the textures (read_source and read_desc the upgraded source's); the name
// and formats are set here. Null when the copy is of another kind or the draw failed.
static Microsoft::WRL::ComPtr<ID3D11Texture2D> DrawToEightBit(reshade::api::command_list* cmd_list, ConvertedCopy copy) {
  auto* device = cmd_list->get_device();
  if (!HasConvertedCopy(device, copy.read_desc.texture.format, copy.dest_desc.texture.format)) return nullptr;
  copy.target_format = FindOriginalFormat(copy.source, copy.dest_desc.texture.format);
  if (copy.target_format == reshade::api::format::unknown) return nullptr;
  auto* data = renodx::utils::data::Get<EightBitCopyData>(device);
  if (data == nullptr) return nullptr;
  copy.name = (copy.keeps_samples ? "ResolveToEightBit" : "DrawToEightBit");
  copy.read_format = reshade::api::format::r16g16b16a16_float;
  return DrawConvertedCopy(cmd_list, data, (copy.keeps_samples ? &data->resolve_to_eight_bit : &data->to_eight_bit), copy);
}

// The mirror of DrawToEightBit: the application's copy out of a texture of its own format into an upgraded one: a
// CPU-readable texture, which never gets a clone (a picture that went through it or that the CPU wrote), or a GPU one no
// rule upgraded (a video frame, a loaded picture). read_source, read_desc: the source, or its clone. The texels are read in the upgraded texture's
// original format, the same conversion the application's views applied (D3D11.3 functional spec 3.2.3.5, UNORM to FLOAT,
// and 3.2.3.7, SRGB to FLOAT).
static Microsoft::WRL::ComPtr<ID3D11Texture2D> DrawFromEightBit(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    reshade::api::resource read_source,
    const reshade::api::resource_desc& read_desc,
    reshade::api::resource dest,
    const reshade::api::resource_desc& upgraded_desc,
    bool reads_first_subresource) {
  auto* device = cmd_list->get_device();
  if (!HasConvertedCopy(device, upgraded_desc.texture.format, read_desc.texture.format)) return nullptr;
  const auto original_format = FindOriginalFormat(dest, read_desc.texture.format);
  if (original_format == reshade::api::format::unknown) return nullptr;
  auto* data = renodx::utils::data::Get<EightBitCopyData>(device);
  if (data == nullptr) return nullptr;
  return DrawConvertedCopy(
      cmd_list,
      data,
      &data->from_eight_bit,
      {
          .name = "DrawFromEightBit",
          .source = source,
          .dest = dest,
          .read_source = read_source,
          .read_desc = read_desc,
          .dest_desc = upgraded_desc,
          .read_format = original_format,
          .target_format = reshade::api::format::r16g16b16a16_float,
          .reads_first_subresource = reads_first_subresource,
          .keeps_samples = false,
      });
}

// Names a copy between a CPU-readable texture and an upgraded one, or out of a GPU texture no rule upgraded into one, that
// neither draw above converts, with the formats it would need: one warning a reason (a draw that failed has its own).
static void LogUnconvertedCopy(
    reshade::api::device* device,
    reshade::api::resource source,
    const reshade::api::resource_desc& source_desc,
    reshade::api::format source_format,
    reshade::api::resource dest,
    const reshade::api::resource_desc& dest_desc,
    reshade::api::format dest_format) {
  static std::atomic<bool> logged_api = false;
  static std::atomic<bool> logged_format = false;
  const bool is_d3d11 = device->get_api() == reshade::api::device_api::d3d11;
  auto* logged = (is_d3d11 ? &logged_format : &logged_api);
  if (logged->load(std::memory_order_relaxed)) return;
  const bool is_read_back = IsCpuReadableTexture(device, dest, dest_desc);
  const auto format = (is_read_back ? dest_desc : source_desc).texture.format;
  const auto upgraded_format = (is_read_back ? source_format : dest_format);
  if (utils::resource::FormatToTypeless(upgraded_format) == utils::resource::FormatToTypeless(format)) return;
  if (HasConvertedCopy(device, upgraded_format, format)) return;
  if (FindOriginalFormat((is_read_back ? source : dest), format) == reshade::api::format::unknown) return;
  if (logged->exchange(true)) return;
  std::stringstream s;
  s << "utils::resource::upgrade::LogUnconvertedCopy(";
  s << (is_read_back ? "CPU-readable destination" : "source without an upgrade") << ", ";
  s << source_format << " => " << dest_format;
  s << (is_d3d11 ? ", no conversion for these formats" : ", converted on Direct3D 11 alone");
  s << ")";
  reshade::log::message(reshade::log::level::warning, s.str().c_str());
}

// Whether the frame's last copy (or resolve) drawn by DrawToEightBit or by DrawFromEightBit was this one: the mark of a
// one-frame trace, whose own callback runs after OnCopyResource / OnCopyTextureRegion / OnResolveTextureRegion.
inline bool IsDrawnToEightBit(
    reshade::api::device* device,
    reshade::api::resource source,
    reshade::api::resource dest) {
  auto* data = renodx::utils::data::Get<EightBitCopyData>(device);
  if (data == nullptr) return false;
  const std::shared_lock lock(data->mutex);
  return std::ranges::any_of(data->States(), [&](const auto* state) {
    return state->drawn_source == source && state->drawn_dest == dest;
  });
}

inline bool OnCopyResource(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    reshade::api::resource dest) {
  reshade::api::resource_desc source_desc = {};
  reshade::api::resource_desc source_clone_desc = {};
  bool source_clone_enabled = false;
  reshade::api::resource source_clone_existing = {0u};
  const auto found_source_info = utils::resource::GetResourceInfo(source, [&](const utils::resource::ResourceInfo& info) {
    source_desc = info.desc;
    source_clone_desc = info.clone_desc;
    source_clone_enabled = info.clone_enabled;
    source_clone_existing = info.clone;
  });
  if (!found_source_info) return false;

  switch (source_desc.type) {
    case reshade::api::resource_type::unknown:
    case reshade::api::resource_type::buffer:
      return false;
    case reshade::api::resource_type::texture_1d:
    case reshade::api::resource_type::texture_2d:
    case reshade::api::resource_type::texture_3d:
    case reshade::api::resource_type::surface:
    default:
      break;
  }

  reshade::api::resource_desc dest_desc = {};
  reshade::api::resource_desc dest_clone_desc = {};
  bool destination_clone_enabled = false;
  reshade::api::resource destination_clone_existing = {0u};
  const auto found_destination_info = utils::resource::GetResourceInfo(dest, [&](const utils::resource::ResourceInfo& info) {
    dest_desc = info.desc;
    dest_clone_desc = info.clone_desc;
    destination_clone_enabled = info.clone_enabled;
    destination_clone_existing = info.clone;
  });
  if (!found_destination_info) return false;

  auto source_new = source;
  auto dest_new = dest;
  auto source_desc_new = source_desc;
  auto dest_desc_new = dest_desc;
  bool source_clone_attempted = false;
  bool destination_clone_attempted = false;
  bool can_be_copied = utils::resource::AreCopyFormatsCompatible(
      source_desc_new.texture.format,
      dest_desc_new.texture.format);

  auto* shared_data = shared.data;
  if (!can_be_copied && shared_data->use_auto_cloning) {
    if (!source_clone_enabled && source_desc.texture.format != shared_data->auto_upgrade_target.new_format
        && !IsCpuReadableTexture(cmd_list->get_device(), source, source_desc)) {
#ifdef DEBUG_LEVEL_0
      std::stringstream s;
      s << "utils::resource::upgrade::OnCopyResource(";
      s << "Auto upgrading source: ";
      s << "original: " << PRINT_PTR(source.handle);
      s << ", format: " << source_desc.texture.format;
      s << ", type: " << source_desc.type;
      s << ");";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
      bool should_activate_auto_clone = false;
      utils::resource::UpdateResourceInfo(source, [&](utils::resource::ResourceInfo* info) {
        if (info->clone_target == nullptr) {
          info->clone_target = &shared_data->auto_upgrade_target;
        }
        if (info->clone_target != nullptr) {
          should_activate_auto_clone = true;
        }
        source_clone_enabled = info->clone_enabled || should_activate_auto_clone;
        source_clone_existing = info->clone;
        source_clone_desc = info->clone_desc;
      });
      if (should_activate_auto_clone) {
        source_clone_existing = GetResourceClone(
            source,
            {
                .require_enabled = false,
                .allow_create = true,
                .activate = true,
            });
        source_clone_attempted = true;
        utils::resource::GetResourceInfo(source, [&](const utils::resource::ResourceInfo& info) {
          source_clone_desc = info.clone_desc;
        });
      }
    }
    if (!destination_clone_enabled && dest_desc.texture.format != shared_data->auto_upgrade_target.new_format
        && !IsCpuReadableTexture(cmd_list->get_device(), dest, dest_desc)) {
#ifdef DEBUG_LEVEL_0
      std::stringstream s;
      s << "utils::resource::upgrade::OnCopyResource(";
      s << "Auto upgrading destination: ";
      s << "original: " << PRINT_PTR(dest.handle);
      s << ", format: " << dest_desc.texture.format;
      s << ", type: " << dest_desc.type;
      s << ");";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
      bool should_activate_auto_clone = false;
      utils::resource::UpdateResourceInfo(dest, [&](utils::resource::ResourceInfo* info) {
        if (info->clone_target == nullptr) {
          info->clone_target = &shared_data->auto_upgrade_target;
        }
        if (info->clone_target != nullptr) {
          should_activate_auto_clone = true;
        }
        destination_clone_enabled = info->clone_enabled || should_activate_auto_clone;
        destination_clone_existing = info->clone;
        dest_clone_desc = info->clone_desc;
      });
      if (should_activate_auto_clone) {
        destination_clone_existing = GetResourceClone(
            dest,
            {
                .require_enabled = false,
                .allow_create = true,
                .activate = true,
            });
        destination_clone_attempted = true;
        utils::resource::GetResourceInfo(dest, [&](const utils::resource::ResourceInfo& info) {
          dest_clone_desc = info.clone_desc;
        });
      }
    }
  }

  if (source_clone_enabled || destination_clone_enabled) {
    // A disabled clone does not hold the resource's contents (for example the swap chain proxy's scratch copy of
    // an scRGB back buffer), so only the enabled side is redirected to its clone.
    reshade::api::resource source_clone = {0u};
    if (source_clone_enabled) {
      source_clone = source_clone_existing;
      if (source_clone.handle == 0u && !source_clone_attempted) {
        source_clone = CloneResource(source);
      }
    }
    reshade::api::resource dest_clone = {0u};
    if (destination_clone_enabled) {
      dest_clone = destination_clone_existing;
      if (dest_clone.handle == 0u && !destination_clone_attempted) {
        dest_clone = CloneResource(dest);
      }
    }

    if (source_clone.handle != 0u) {
      if (source_clone_existing.handle == 0u) {
        utils::resource::GetResourceInfo(source, [&](const utils::resource::ResourceInfo& info) {
          source_clone_desc = info.clone_desc;
        });
      }
      source_desc_new = source_clone_desc;
      source_new = source_clone;
    }
    if (dest_clone.handle != 0u) {
      if (destination_clone_existing.handle == 0u) {
        utils::resource::GetResourceInfo(dest, [&](const utils::resource::ResourceInfo& info) {
          dest_clone_desc = info.clone_desc;
        });
      }
      dest_desc_new = dest_clone_desc;
      dest_new = dest_clone;
    }
    can_be_copied = utils::resource::AreCopyFormatsCompatible(
        source_desc_new.texture.format,
        dest_desc_new.texture.format);
  }

  // {
  //   std::stringstream s;
  //   s << "utils::resource::upgrade::OnCopyResource(";
  //   s << "attempt resource copy: ";
  //   s << PRINT_PTR(source.handle) << " => " << PRINT_PTR(dest.handle);
  //   s << ", format: " << source_desc.texture.format << " => " << dest_desc.texture.format;
  //   s << ", type: " << source_desc.type << " => " << dest_desc.type;
  //   s << ", clone: " << PRINT_PTR(source_new.handle) << " => " << PRINT_PTR(dest_new.handle);
  //   s << ", clone_format: " << source_desc_new.texture.format << " => " << dest_desc_new.texture.format;
  //   s << ", clone_type: " << source_desc_new.type << " => " << dest_desc_new.type;
  //   s << ");";
  //   reshade::log::message(reshade::log::level::debug, s.str().c_str());
  // }

  if (can_be_copied) {
    cmd_list->copy_resource(source_new, dest_new);
    return true;
  }
  auto converted = DrawToEightBit(
      cmd_list,
      {
          .source = source,
          .dest = dest,
          .read_source = source_new,
          .read_desc = source_desc_new,
          .dest_desc = dest_desc_new,
          .reads_first_subresource = false,
          .keeps_samples = false,
      });
  if (converted == nullptr) {
    converted = DrawFromEightBit(cmd_list, source, source_new, source_desc_new, dest, dest_desc_new, false);
  }
  if (converted != nullptr) {
    cmd_list->copy_resource({reinterpret_cast<uintptr_t>(converted.Get())}, dest_new);
    return true;
  }
  LogUnconvertedCopy(
      cmd_list->get_device(), source, source_desc, source_desc_new.texture.format, dest, dest_desc, dest_desc_new.texture.format);

  // Mismatched (don't copy);
#ifdef DEBUG_LEVEL_2
  std::stringstream s;
  s << "utils::resource::upgrade::OnCopyResource(";
  s << "prevent resource copy: ";
  s << "original: " << PRINT_PTR(source.handle) << " => " << PRINT_PTR(dest.handle);
  s << ", format: " << source_desc.texture.format << " => " << dest_desc.texture.format;
  s << ", type: " << source_desc.type << " => " << dest_desc.type;
  s << ", clone: " << PRINT_PTR(source_new.handle) << " => " << PRINT_PTR(dest_new.handle);
  s << ", clone_format: " << source_desc_new.texture.format << " => " << dest_desc_new.texture.format;
  s << ", clone_type: " << source_desc_new.type << " => " << dest_desc_new.type;
  s << ");";
  reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

  return true;
}

// Create DescriptorTables with RSVs
inline bool OnUpdateDescriptorTables(
    reshade::api::device* device,
    uint32_t count,
    const reshade::api::descriptor_table_update* updates) {
  if (count == 0u) return false;
  if (device->get_api() == reshade::api::device_api::d3d12) return false;
#ifdef DEBUG_LEVEL_3
  reshade::log::message(reshade::log::level::debug, "utils::resource::upgrade::OnUpdateDescriptorTables()");
#endif
  static thread_local std::vector<reshade::api::descriptor_table_update> new_updates;
  static thread_local std::vector<std::vector<reshade::api::resource_view>> resource_view_descriptors;
  static thread_local std::vector<std::vector<reshade::api::sampler_with_resource_view>> sampler_resource_view_descriptors;
  bool changed = false;
  // bool active = false;

  // std::vector<std::pair<std::pair<int, int>, utils::resource::ResourceViewInfo*>> infos;

  uint32_t last_written_update_index = 0u;
  auto copy_updates_until = [&](uint32_t end_index) {
    if (!changed) {
      if (new_updates.size() < count) new_updates.resize(count);
      changed = true;
    }
    if (last_written_update_index < end_index) {
      memcpy(new_updates.data() + last_written_update_index, updates + last_written_update_index, sizeof(reshade::api::descriptor_table_update) * (end_index - last_written_update_index));
      last_written_update_index = end_index;
    }
  };

  for (uint32_t i = 0; i < count; ++i) {
    const auto& update = updates[i];
    if (update.table.handle == 0u) {
      continue;
    }
    switch (update.type) {
      case reshade::api::descriptor_type::sampler_with_resource_view: {
        const auto* original_descriptors = static_cast<const reshade::api::sampler_with_resource_view*>(update.descriptors);
        reshade::api::sampler_with_resource_view* replacement_descriptors = nullptr;
        for (uint32_t j = 0; j < update.count; j++) {
          const auto& item = original_descriptors[j];
          auto resource_view = item.view;
          if (resource_view.handle == 0u) continue;
          const auto resource_view_clone = GetResourceViewClone(resource_view);
          if (resource_view_clone.handle == 0u) continue;
#ifdef DEBUG_LEVEL_2
          std::stringstream s;
          s << "utils::resource::upgrade::OnUpdateDescriptorTables(found clonable: ";
          s << PRINT_PTR(resource_view_clone.handle);
          s << ")";
          reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

          if (replacement_descriptors == nullptr) {
            copy_updates_until(i);
            if (sampler_resource_view_descriptors.size() <= i) {
              sampler_resource_view_descriptors.resize(i + 1u);
            }
            auto& descriptors = sampler_resource_view_descriptors[i];
            if (descriptors.size() < update.count) {
              descriptors.resize(update.count);
            }
            replacement_descriptors = descriptors.data();
            memcpy(replacement_descriptors, original_descriptors, sizeof(reshade::api::sampler_with_resource_view) * update.count);
            auto new_update = update;
            new_update.descriptors = replacement_descriptors;
            new_updates[i] = new_update;
            last_written_update_index = i + 1u;
          }

          replacement_descriptors[j].view = resource_view_clone;
          // if (data.enabled_cloned_resources.contains(new_resource.handle)) {
          //   active = true;
          // }
        }

      } break;
      case reshade::api::descriptor_type::texture_shader_resource_view:
      case reshade::api::descriptor_type::texture_unordered_access_view:
      case reshade::api::descriptor_type::buffer_shader_resource_view:
      case reshade::api::descriptor_type::buffer_unordered_access_view:
      case reshade::api::descriptor_type::acceleration_structure:        {
        const auto* original_descriptors = static_cast<const reshade::api::resource_view*>(update.descriptors);
        reshade::api::resource_view* replacement_descriptors = nullptr;
        for (uint32_t j = 0; j < update.count; j++) {
          const auto& resource_view = original_descriptors[j];
          if (resource_view.handle == 0u) continue;
          reshade::api::resource_view resource_view_clone = GetResourceViewClone(resource_view);
          if (resource_view_clone.handle == 0u) continue;
#ifdef DEBUG_LEVEL_2
          std::stringstream s;
          s << "utils::resource::upgrade::OnUpdateDescriptorTables(found clonable: ";
          s << PRINT_PTR(resource_view_clone.handle);
          s << ")";
          reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

          if (replacement_descriptors == nullptr) {
            copy_updates_until(i);
            if (resource_view_descriptors.size() <= i) {
              resource_view_descriptors.resize(i + 1u);
            }
            auto& descriptors = resource_view_descriptors[i];
            if (descriptors.size() < update.count) {
              descriptors.resize(update.count);
            }
            replacement_descriptors = descriptors.data();
            memcpy(replacement_descriptors, original_descriptors, sizeof(reshade::api::resource_view) * update.count);
            auto new_update = update;
            new_update.descriptors = replacement_descriptors;
            new_updates[i] = new_update;
            last_written_update_index = i + 1u;
          }

          replacement_descriptors[j] = resource_view_clone;
          // if (data.enabled_cloned_resources.contains(new_resource.handle)) {
          //   active = true;
          // }
        }
      } break;
      default:
        break;
    }
  }

  if (changed) {
    if (last_written_update_index < count) {
      memcpy(new_updates.data() + last_written_update_index, updates + last_written_update_index, sizeof(reshade::api::descriptor_table_update) * (count - last_written_update_index));
    }
    device->update_descriptor_tables(count, new_updates.data());

    // NOTE: Vulkan specific, but current path only runs on vulkan
    return true;
  } else {
#ifdef DEBUG_LEVEL_2
    std::stringstream s;
    s << "utils::resource::upgrade::OnUpdateDescriptorTables(no clonable.)";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
  }
#ifdef DEBUG_LEVEL_3
  reshade::log::message(reshade::log::level::debug, "utils::resource::upgrade::OnUpdateDescriptorTables(done)");
#endif
  return false;
}

inline bool OnCopyDescriptorTables(
    reshade::api::device* device,
    uint32_t count,
    const reshade::api::descriptor_table_copy* copies) {
  if (device->get_api() == reshade::api::device_api::d3d12) return false;
  if (!shared.data->use_resource_cloning) return false;
#ifdef DEBUG_LEVEL_2
  reshade::log::message(reshade::log::level::debug, "utils::resource::upgrade::OnCopyDescriptorTables()");
#endif
  for (uint32_t i = 0; i < count; i++) {
    const auto& copy = copies[i];
    for (uint32_t j = 0; j < copy.count; j++) {
      auto* data = renodx::utils::data::Get<DeviceData>(device);
      if (data == nullptr) return false;
      const std::unique_lock lock(data->mutex);

      reshade::api::descriptor_heap source_heap = {0};
      uint32_t source_base_offset = 0;
      device->get_descriptor_heap_offset(copy.source_table, copy.source_binding + j, copy.source_array_offset, &source_heap, &source_base_offset);
      reshade::api::descriptor_heap dest_heap = {0};
      uint32_t dest_base_offset = 0;
      device->get_descriptor_heap_offset(copy.dest_table, copy.dest_binding + j, copy.dest_array_offset, &dest_heap, &dest_base_offset);

      bool erase = false;
      if (auto pair = data->heap_descriptor_infos.find(source_heap.handle); pair != data->heap_descriptor_infos.end()) {
        auto& source_map = pair->second;
        if (auto pair2 = source_map.find(source_base_offset); pair2 != source_map.end()) {
          if (dest_heap.handle == source_heap.handle) {
            source_map[dest_base_offset] = source_map[source_base_offset];
          } else {
            if (auto pair3 = data->heap_descriptor_infos.find(dest_heap.handle); pair3 != data->heap_descriptor_infos.end()) {
              auto& dest_map = pair3->second;
              dest_map[dest_base_offset] = source_map[source_base_offset];
            } else {
              data->heap_descriptor_infos[dest_heap.handle] = {{
                  dest_base_offset,
                  source_map[source_base_offset],
              }};
            }
          }
#ifdef DEBUG_LEVEL_1
          std::stringstream s;
          s << "utils::resource::upgrade::OnCopyDescriptorTables(cloning heap: ";
          s << PRINT_PTR(source_heap.handle);
          s << "[" << source_base_offset << "]";
          s << " => ";
          s << PRINT_PTR(dest_heap.handle);
          s << "[" << dest_base_offset << "]";
          s << ", table: " << PRINT_PTR(source_map[source_base_offset]->replacement_descriptor_handle);
          s << ", size: " << source_map[source_base_offset]->updates.size();
          s << ")";
          reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
        } else {
          erase = true;
        }
      } else {
        erase = true;
      }
      if (erase) {
        if (auto pair3 = data->heap_descriptor_infos.find(dest_heap.handle); pair3 != data->heap_descriptor_infos.end()) {
          auto& dest_map = pair3->second;
          dest_map.erase(dest_base_offset);
        }
      }
    }
  }

#ifdef DEBUG_LEVEL_2
  reshade::log::message(reshade::log::level::debug, "copy_descriptor_tables(done)");
#endif

  return false;
}

inline void OnBindDescriptorTables(
    reshade::api::command_list* cmd_list,
    reshade::api::shader_stage stages,
    reshade::api::pipeline_layout layout,
    uint32_t first,
    uint32_t count,
    const reshade::api::descriptor_table* tables) {
  if (count == 0u) return;
  if (layout == 0u) return;
#ifdef DEBUG_LEVEL_2
  reshade::log::message(reshade::log::level::debug, "utils::resource::upgrade::OnBindDescriptorTables()");
#endif
  auto* device = cmd_list->get_device();
  reshade::api::descriptor_table* new_tables = nullptr;
  bool built_new_tables = false;
  bool active = false;

  auto* data = renodx::utils::data::Get<DeviceData>(device);
  if (data == nullptr) return;
  const std::unique_lock lock(data->mutex);
  reshade::api::descriptor_heap heap = {0};
  uint32_t base_offset = 0;
  for (uint32_t i = 0; i < count; ++i) {
    device->get_descriptor_heap_offset(tables[i], 0, 0, &heap, &base_offset);

    HeapDescriptorInfo* info = nullptr;
    bool found_info = false;
    if (auto pair = data->heap_descriptor_infos.find(heap.handle); pair != data->heap_descriptor_infos.end()) {
      auto& map = pair->second;
      if (auto pair2 = map.find(base_offset); pair2 != map.end()) {
        info = pair2->second;
        found_info = true;

#ifdef DEBUG_LEVEL_1
        std::stringstream s;
        s << "utils::resource::upgrade::OnBindDescriptorTables(found heap info: ";
        s << PRINT_PTR(heap.handle);
        s << "[" << base_offset << "]";
        s << ", handle: " << PRINT_PTR(info->replacement_descriptor_handle);
        s << ", size: " << info->updates.size();
        s << ")";
        reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
      }
    }
    if (found_info) {
      if (info->replacement_descriptor_handle == 0) {
        reshade::api::descriptor_table new_table = {0};
        bool allocated = device->allocate_descriptor_table(layout, first + i, &new_table);
        if (new_table.handle == 0u) {
          std::stringstream s;
          s << "utils::resource::upgrade::OnBindDescriptorTables(could not allocate new table: ";
          s << PRINT_PTR(tables[i].handle);
          s << " via ";
          s << PRINT_PTR(layout.handle);
          s << "[" << first + i << "]";
          s << ", allocated: " << (allocated ? "true" : "false");
          s << ")";
          reshade::log::message(reshade::log::level::warning, s.str().c_str());

          allocated = device->allocate_descriptor_table({0}, 0u, &new_table);
          if (new_table.handle == 0u) {
            std::stringstream s;
            s << "utils::resource::upgrade::OnBindDescriptorTables(could not allocate new table (2): ";
            s << PRINT_PTR(tables[i].handle);
            s << " via ";
            s << reinterpret_cast<void*>(0);
            s << "[" << first + i << "]";
            s << ", allocated: " << (allocated ? "true" : "false");
            s << ")";
            reshade::log::message(reshade::log::level::error, s.str().c_str());
            continue;
          }
          info->replacement_descriptor_handle = new_table.handle;
        }
#ifdef DEBUG_LEVEL_1
        std::stringstream s;
        s << "utils::resource::upgrade::OnBindDescriptorTables(allocate new table pre-bind: ";
        s << PRINT_PTR(tables[i].handle);
        s << " => ";
        s << PRINT_PTR(new_table.handle);
        s << " via ";
        s << PRINT_PTR(layout.handle);
        s << "[" << first + i << "]";
        s << ", updates: " << reinterpret_cast<uintptr_t>(&info->updates);
        s << " (" << info->updates.size() << ")";
        s << ")";
        reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

        auto* update_data = info->updates.data();
        const auto len = static_cast<uint32_t>(info->updates.size());
        for (uint32_t j = 0; j < len; ++j) {
          auto& item = update_data[j];
          item.table = {new_table.handle};
        }
#ifdef DEBUG_LEVEL_1
        std::stringstream s2;
        s2 << "utils::resource::upgrade::OnBindDescriptorTables(updated created table: ";
        s2 << reinterpret_cast<uintptr_t>(&info->updates);
        s2 << ", size" << len;
        s2 << ")";
        reshade::log::message(reshade::log::level::debug, s2.str().c_str());
#endif
        device->update_descriptor_tables(len, update_data);
        info->replacement_descriptor_handle = new_table.handle;
      } else {
#ifdef DEBUG_LEVEL_1
        std::stringstream s;
        s << "utils::resource::upgrade::OnBindDescriptorTables(no base_offset: ";
        s << PRINT_PTR(heap.handle) << "[" << base_offset << "]";
        s << ")";
        reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
      }

      if (info->replacement_descriptor_handle != 0) {
        if (!built_new_tables) {
          const size_t size = count * sizeof(reshade::api::descriptor_table);
          new_tables = static_cast<reshade::api::descriptor_table*>(malloc(size));
          memcpy(new_tables, tables, size);
          built_new_tables = true;
        }
        new_tables[i].handle = info->replacement_descriptor_handle;

#ifdef DEBUG_LEVEL_1
        std::stringstream s;
        s << "utils::resource::upgrade::OnBindDescriptorTables(replace bind: ";
        s << PRINT_PTR(tables[i].handle);
        s << " => ";
        s << PRINT_PTR(new_tables[i].handle);
        s << ")";
        reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

        if (info->is_active) {
          active = true;
        }
      }
    }
  }

  if (active) {
#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::OnBindDescriptorTables(apply bind)";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
    cmd_list->bind_descriptor_tables(stages, layout, first, count, new_tables);
    free(new_tables);
  } else if (built_new_tables) {
#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::OnBindDescriptorTables(skip inactive replacement bind)";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
    free(new_tables);
  }
#ifdef DEBUG_LEVEL_2
  reshade::log::message(reshade::log::level::debug, "utils::resource::upgrade::OnBindDescriptorTables(done)");
#endif
}

namespace internal {

// OnPushDescriptors' body, out of line on purpose (tail called by the gate and by ScanPushDescriptors): Win64 has no
// shrink-wrapping (LLVM ShrinkWrap.cpp, isShrinkWrapEnabled), so a body with thread_locals in the gate would make every
// push_descriptors event pay its frame before the first test.
__declspec(noinline) inline void UpgradePushDescriptors(
    reshade::api::command_list* cmd_list,
    reshade::api::shader_stage stages,
    reshade::api::pipeline_layout layout,
    uint32_t layout_param,
    const reshade::api::descriptor_table_update& update) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return;

  static thread_local std::vector<reshade::api::resource_view> resource_view_descriptors;
  static thread_local std::vector<reshade::api::sampler_with_resource_view> sampler_resource_view_descriptors;
  static thread_local reshade::api::descriptor_table_update new_update;

#ifdef DEBUG_LEVEL_3
  reshade::log::message(reshade::log::level::debug, "utils::resource::upgrade::OnPushDescriptors()");
#endif

  bool changed = false;

  switch (update.type) {
    case reshade::api::descriptor_type::sampler_with_resource_view: {
      const auto* original_descriptors = static_cast<const reshade::api::sampler_with_resource_view*>(update.descriptors);
      reshade::api::sampler_with_resource_view* replacement_descriptors = nullptr;
      for (uint32_t i = 0; i < update.count; i++) {
        auto resource_view = original_descriptors[i].view;
        if (resource_view.handle == 0) continue;
        auto clone = GetResourceViewClone(resource_view);
        if (clone.handle == 0) continue;

#ifdef DEBUG_LEVEL_1
        std::stringstream s;
        s << "utils::resource::upgrade::OnPushDescriptors(found clonable: ";
        s << PRINT_PTR(clone.handle);
        s << ")";
        reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

        if (replacement_descriptors == nullptr) {
          if (sampler_resource_view_descriptors.size() < update.count) sampler_resource_view_descriptors.resize(update.count);
          replacement_descriptors = sampler_resource_view_descriptors.data();
          memcpy(replacement_descriptors, original_descriptors, sizeof(reshade::api::sampler_with_resource_view) * update.count);
          new_update = update;
          new_update.descriptors = replacement_descriptors;
          changed = true;
        }

        replacement_descriptors[i].view = clone;
      }
    } break;
    case reshade::api::descriptor_type::texture_shader_resource_view:
    case reshade::api::descriptor_type::texture_unordered_access_view:
    case reshade::api::descriptor_type::buffer_shader_resource_view:
    case reshade::api::descriptor_type::buffer_unordered_access_view:
    case reshade::api::descriptor_type::acceleration_structure:        {
      const auto* original_descriptors = static_cast<const reshade::api::resource_view*>(update.descriptors);
      reshade::api::resource_view* replacement_descriptors = nullptr;
      for (uint32_t i = 0; i < update.count; i++) {
        auto resource_view = original_descriptors[i];
        if (resource_view.handle == 0) continue;
        auto clone = GetResourceViewClone(resource_view);
        if (clone.handle == 0) continue;

#ifdef DEBUG_LEVEL_1
        std::stringstream s;
        s << "utils::resource::upgrade::OnPushDescriptors(found clonable: ";
        s << PRINT_PTR(clone.handle);
        s << ")";
        reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

        if (replacement_descriptors == nullptr) {
          if (resource_view_descriptors.size() < update.count) resource_view_descriptors.resize(update.count);
          replacement_descriptors = resource_view_descriptors.data();
          memcpy(replacement_descriptors, original_descriptors, sizeof(reshade::api::resource_view) * update.count);
          new_update = update;
          new_update.descriptors = replacement_descriptors;
          changed = true;
        }

        replacement_descriptors[i] = clone;
      }
    } break;
    default:
      break;
  }

  if (changed) {
#ifdef DEBUG_LEVEL_1
    std::stringstream s;
    s << "utils::resource::upgrade::OnPushDescriptors(apply push)";
    reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
    cmd_list->push_descriptors(stages, layout, layout_param, new_update);
  }
#ifdef DEBUG_LEVEL_3
  reshade::log::message(reshade::log::level::debug, "push_descriptors(done)");
#endif
}

// The view filter's pre-scan of a push, out of line for the body's reason (a loop with a frame in the gate makes every
// push pay it); a namespace-scope template, not a lambda, because the gate needs its two instances' addresses.
// VIEW_OFFSET and STRIDE place each view in update.descriptors. A push whose views are all 0 or settled by the filter
// is the body's "no action" (each GetResourceViewClone returns no clone without the lock); the first other view tail
// calls the body, which reads everything again: nothing from the scan is carried over. The gate saw view_filter_reading
// true.
template <size_t VIEW_OFFSET, size_t STRIDE>
__declspec(noinline) inline void ScanPushDescriptors(
    reshade::api::command_list* cmd_list,
    reshade::api::shader_stage stages,
    reshade::api::pipeline_layout layout,
    uint32_t layout_param,
    const reshade::api::descriptor_table_update& update) {
  const auto* descriptors = static_cast<const std::byte*>(update.descriptors);
  for (uint32_t index = 0; index < update.count; ++index) {
    const auto& view =
        *reinterpret_cast<const reshade::api::resource_view*>(descriptors + (size_t{index} * STRIDE) + VIEW_OFFSET);
    if (view.handle == 0u
        || utils::resource::ReadViewFilter(view.handle) == utils::resource::ViewFilterAnswer::SETTLED) {
      continue;
    }
    return UpgradePushDescriptors(cmd_list, stages, layout, layout_param, update);
  }
}

}  // namespace internal

// Set DescriptorTables RSVs. Call-free tests only (no frame), then one tail call: the view filter's scan or the body.
inline void OnPushDescriptors(
    reshade::api::command_list* cmd_list,
    reshade::api::shader_stage stages,
    reshade::api::pipeline_layout layout,
    uint32_t layout_param,
    const reshade::api::descriptor_table_update& update) {
  if (update.count == 0u) return;
  // One tail call site: a direct `return` per target gave the gate a frame and plain calls (clang matched the
  // stack-passed update for one sibcall only). The switch picks the target; the reading load stays in each view arm on
  // purpose (hoisted, every other type would pay it). Same case list as UpgradePushDescriptors' switch (update.type),
  // and the same view layouts in ScanPushDescriptors' arguments: keep them in step. acceleration_structure goes to the
  // body as before (no scan).
  auto* push_handler = &internal::UpgradePushDescriptors;
  switch (update.type) {
    case reshade::api::descriptor_type::sampler_with_resource_view:
      if (utils::resource::view_filter_reading.load(std::memory_order_acquire)) {
        push_handler = &internal::ScanPushDescriptors<offsetof(reshade::api::sampler_with_resource_view, view),
                                                      sizeof(reshade::api::sampler_with_resource_view)>;
      }
      break;
    case reshade::api::descriptor_type::texture_shader_resource_view:
    case reshade::api::descriptor_type::texture_unordered_access_view:
    case reshade::api::descriptor_type::buffer_shader_resource_view:
    case reshade::api::descriptor_type::buffer_unordered_access_view:
      if (utils::resource::view_filter_reading.load(std::memory_order_acquire)) {
        push_handler = &internal::ScanPushDescriptors<0u, sizeof(reshade::api::resource_view)>;
      }
      break;
    case reshade::api::descriptor_type::acceleration_structure:
      break;
    default:
      return;
  }
  return push_handler(cmd_list, stages, layout, layout_param, update);
}

// Set render target RSV
inline void OnBindRenderTargetsAndDepthStencil(
    reshade::api::command_list* cmd_list,
    uint32_t count,
    const reshade::api::resource_view* rtvs,
    reshade::api::resource_view dsv) {
  if (count == 0u) return;
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return;

#if RESHADE_API_VERSION < 20
  // TODO(Ritsu): Remove once 6.8.0 is released
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::vulkan) {
    auto* new_rtvs = ApplyRenderTargetClones(rtvs, count);
    if (new_rtvs == nullptr) return;

    const size_t size = count * sizeof(reshade::api::resource_view);
    auto* mutable_rtvs = const_cast<reshade::api::resource_view*>(rtvs);
    memcpy(mutable_rtvs, new_rtvs, size);
    free(new_rtvs);
    return;
  }
#endif

  RewriteRenderTargets(cmd_list, count, rtvs, dsv);
}

#if RESHADE_API_VERSION >= 20
#define RENODX_RENDER_PASS_RETURN_TYPE  bool
#define RENODX_RENDER_PASS_RETURN_VALUE false;
#else
#define RENODX_RENDER_PASS_RETURN_TYPE  void
#define RENODX_RENDER_PASS_RETURN_VALUE ;
#endif

static RENODX_RENDER_PASS_RETURN_TYPE OnBeginRenderPass(
    reshade::api::command_list* cmd_list,
    uint32_t count, const reshade::api::render_pass_render_target_desc* rts,
    const reshade::api::render_pass_depth_stencil_desc* ds
#if RESHADE_API_VERSION >= 20
    ,
    reshade::api::render_pass_flags flags
#endif
) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return RENODX_RENDER_PASS_RETURN_VALUE;

  auto* cmd_list_data = renodx::utils::data::Get<CommandListData>(cmd_list);
  if (cmd_list_data == nullptr) {
    assert(cmd_list_data != nullptr);
    return RENODX_RENDER_PASS_RETURN_VALUE;
  }

  // ReShade handles nested render passes by ending previous
  assert(cmd_list_data->pass_count == 0);
  cmd_list_data->pass_count++;

  if (count == 0u) {
    // TODO(shortfuse): Support depth clones
    return RENODX_RENDER_PASS_RETURN_VALUE;
  }

  auto* new_rts = ApplyRenderTargetClones(rts, count);
  if (new_rts == nullptr) return RENODX_RENDER_PASS_RETURN_VALUE;
#if RESHADE_API_VERSION >= 20
  cmd_list->begin_render_pass2(count, new_rts, ds, flags);
  free(new_rts);
  return true;
#else
  // Game can possibly have sent an unused render pass
  // Doesn't truly matter if old was one flushed
  assert(cmd_list_data->pending_render_pass_render_targets.empty() && "utils::resource::upgrade::OnBeginRenderPass() - pending_render_pass_render_targets should be empty");
  cmd_list_data->pending_render_pass_render_targets.assign(new_rts, new_rts + count);
  free(new_rts);
  if (ds == nullptr) {
    cmd_list_data->pending_render_pass_depth_stencil.reset();
  } else {
    reshade::api::render_pass_depth_stencil_desc desc_copy = (*ds);
    cmd_list_data->pending_render_pass_depth_stencil = desc_copy;
  }
#endif
}

static RENODX_RENDER_PASS_RETURN_TYPE OnEndRenderPass(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return RENODX_RENDER_PASS_RETURN_VALUE;

  auto* cmd_list_data = renodx::utils::data::Get<CommandListData>(cmd_list);
  if (cmd_list_data != nullptr) {
    if (cmd_list_data->pass_count > 0u) {
      cmd_list_data->pass_count--;
    } else {
      assert(cmd_list_data->pass_count > 0u && "utils::resource::upgrade::OnEndRenderPass() - pass_count should be greater than 0");
    }
    // Probe for now
    assert(cmd_list_data->pending_render_pass_render_targets.empty() && "utils::resource::upgrade::OnEndRenderPass() - pending_render_pass_render_targets should be empty");

    cmd_list_data->pending_render_pass_render_targets.clear();
    cmd_list_data->pending_render_pass_depth_stencil.reset();
  }

  return RENODX_RENDER_PASS_RETURN_VALUE;
}

#undef RENODX_RENDER_PASS_RETURN_TYPE
#undef RENODX_RENDER_PASS_RETURN_VALUE

inline bool OnClearRenderTargetView(
    reshade::api::command_list* cmd_list,
    reshade::api::resource_view rtv,
    const float color[4],
    uint32_t rect_count,
    const reshade::api::rect* rects) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return false;

  auto* cmd_list_data = renodx::utils::data::Get<CommandListData>(cmd_list);
  if (cmd_list_data == nullptr) return false;
  HandlePendingRenderPassRenderTargets(cmd_list, cmd_list_data);
  if (rtv.handle == 0) return false;
  const bool is_vulkan = cmd_list->get_device()->get_api() == reshade::api::device_api::vulkan;
  // Event source can be vkCmdClearColorImage or vkCmdClearAttachments.
  // We do not handle vkCmdClearAttachments here since this API emits vkCmdClearColorImage.
  if (is_vulkan
      && (rect_count > 0 && rects != nullptr)) {
    return false;
  }

  auto clone = GetResourceViewClone(rtv);
  const bool skip = is_vulkan && clone.handle != 0;

  if (clone.handle != 0) {
    cmd_list->clear_render_target_view(clone, color, rect_count, rects);
  }

  // Only skip original if we actually replayed the clear on the clone.
  return skip;
}

inline auto on_render_pass_command = []<typename Context>(Context& context) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!shared.IsEventHandler()) return {};
  if (context.cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return {};

  if constexpr (std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::IndirectArguments>) {
    switch (context.arguments.command) {
      case reshade::api::indirect_command::draw:
      case reshade::api::indirect_command::draw_indexed:
      case reshade::api::indirect_command::dispatch_mesh:
        HandlePendingRenderPassRenderTargets(context.cmd_list);
        break;
      default:
        break;
    }
  } else {
    HandlePendingRenderPassRenderTargets(context.cmd_list);
  }

  return {};
};

inline bool OnClearUnorderedAccessViewUint(
    reshade::api::command_list* cmd_list,
    reshade::api::resource_view uav,
    const uint32_t values[4],
    uint32_t rect_count,
    const reshade::api::rect* rects) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return false;

  reshade::api::resource_view clone = {0u};
  reshade::api::format format = reshade::api::format::unknown;
  const auto found_info = utils::resource::GetResourceViewInfo(uav, [&clone, &format](const utils::resource::ResourceViewInfo& info) {
    if (info.destroyed) return;
    clone = info.clone;
    format = info.desc.format;
  });
  if (!found_info) return false;
  if (clone.handle != 0) {
    switch (format) {
      case reshade::api::format::r16g16b16a16_float:
      case reshade::api::format::r11g11b10_float:    {
        float values_float[4] = {
            static_cast<float>(values[0]),
            static_cast<float>(values[1]),
            static_cast<float>(values[2]),
            static_cast<float>(values[3]),
        };
        // std::transform(values[0], values[3], values_float, [](uint32_t value) { return static_cast<float>(value); });
        cmd_list->clear_unordered_access_view_float(clone, values_float, rect_count, rects);
        break;
      }
      default:
        cmd_list->clear_unordered_access_view_uint(clone, values, rect_count, rects);
    }
  }
  return false;
}

inline bool OnClearUnorderedAccessViewFloat(
    reshade::api::command_list* cmd_list,
    reshade::api::resource_view uav,
    const float values[4],
    uint32_t rect_count,
    const reshade::api::rect* rects) {
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return false;

  auto clone = GetResourceViewClone(uav);

  if (clone.handle != 0) {
    cmd_list->clear_unordered_access_view_float(clone, values, rect_count, rects);
  }
  return false;
}

inline bool OnResolveTextureRegion(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    uint32_t source_subresource,
    const reshade::api::subresource_box* source_box,
    reshade::api::resource dest,
    uint32_t dest_subresource,
    uint32_t dest_x,
    uint32_t dest_y,
    uint32_t dest_z,
    reshade::api::format format) {
  reshade::api::resource_desc source_desc = {};
  reshade::api::resource_desc source_clone_desc = {};
  bool source_clone_enabled = false;
  reshade::api::resource source_clone_existing = {0u};
  const auto found_source_info = utils::resource::GetResourceInfo(source, [&](const utils::resource::ResourceInfo& info) {
    source_desc = info.desc;
    source_clone_desc = info.clone_desc;
    source_clone_enabled = info.clone_enabled;
    source_clone_existing = info.clone;
  });
  if (!found_source_info) return false;
  if (source_desc.type != reshade::api::resource_type::texture_2d
      && source_desc.type != reshade::api::resource_type::texture_3d) {
    return false;
  }
  reshade::api::resource_desc dest_desc = {};
  reshade::api::resource_desc dest_clone_desc = {};
  bool destination_clone_enabled = false;
  reshade::api::resource destination_clone_existing = {0u};
  const auto found_destination_info = utils::resource::GetResourceInfo(dest, [&](const utils::resource::ResourceInfo& info) {
    dest_desc = info.desc;
    dest_clone_desc = info.clone_desc;
    destination_clone_enabled = info.clone_enabled;
    destination_clone_existing = info.clone;
  });
  if (!found_destination_info) return false;
  if (dest_desc.type != source_desc.type) return false;
  auto source_new = source;
  auto dest_new = dest;
  auto source_desc_new = source_desc;
  auto dest_desc_new = dest_desc;
  bool source_clone_attempted = false;
  bool destination_clone_attempted = false;
  bool can_be_resolved = utils::resource::AreCopyFormatsCompatible(
      source_desc_new.texture.format,
      dest_desc_new.texture.format);

  auto* shared_data = shared.data;
  if (!can_be_resolved && shared_data->use_auto_cloning) {
    if (!source_clone_enabled && source_desc.texture.format != shared_data->auto_upgrade_target.new_format
        && !IsCpuReadableTexture(cmd_list->get_device(), source, source_desc)) {
#ifdef DEBUG_LEVEL_0
      std::stringstream s;
      s << "utils::resource::upgrade::OnResolveTextureRegion(";
      s << "Auto upgrading source: ";
      s << "original: " << PRINT_PTR(source.handle);
      s << ", format: " << source_desc.texture.format;
      s << ", type: " << source_desc.type;
      s << ");";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
      bool should_activate_auto_clone = false;
      utils::resource::UpdateResourceInfo(source, [&](utils::resource::ResourceInfo* info) {
        if (info->clone_target == nullptr) {
          info->clone_target = &shared_data->auto_upgrade_target;
        }
        if (info->clone_target != nullptr) {
          should_activate_auto_clone = true;
        }
        source_clone_enabled = info->clone_enabled || should_activate_auto_clone;
        source_clone_existing = info->clone;
        source_clone_desc = info->clone_desc;
      });
      if (should_activate_auto_clone) {
        source_clone_existing = GetResourceClone(
            source,
            {
                .require_enabled = false,
                .allow_create = true,
                .activate = true,
            });
        source_clone_attempted = true;
        utils::resource::GetResourceInfo(source, [&](const utils::resource::ResourceInfo& info) {
          source_clone_desc = info.clone_desc;
        });
      }
    }
    if (!destination_clone_enabled && dest_desc.texture.format != shared_data->auto_upgrade_target.new_format
        && !IsCpuReadableTexture(cmd_list->get_device(), dest, dest_desc)) {
#ifdef DEBUG_LEVEL_0
      std::stringstream s;
      s << "utils::resource::upgrade::OnResolveTextureRegion(";
      s << "Auto upgrading destination: ";
      s << "original: " << PRINT_PTR(dest.handle);
      s << ", format: " << dest_desc.texture.format;
      s << ", type: " << dest_desc.type;
      s << ");";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
      bool should_activate_auto_clone = false;
      utils::resource::UpdateResourceInfo(dest, [&](utils::resource::ResourceInfo* info) {
        if (info->clone_target == nullptr) {
          info->clone_target = &shared_data->auto_upgrade_target;
        }
        if (info->clone_target != nullptr) {
          should_activate_auto_clone = true;
        }
        destination_clone_enabled = info->clone_enabled || should_activate_auto_clone;
        destination_clone_existing = info->clone;
        dest_clone_desc = info->clone_desc;
      });
      if (should_activate_auto_clone) {
        destination_clone_existing = GetResourceClone(
            dest,
            {
                .require_enabled = false,
                .allow_create = true,
                .activate = true,
            });
        destination_clone_attempted = true;
        utils::resource::GetResourceInfo(dest, [&](const utils::resource::ResourceInfo& info) {
          dest_clone_desc = info.clone_desc;
        });
      }
    }
  }

  if (source_clone_enabled || destination_clone_enabled) {
    // Only the enabled side is redirected: a disabled clone does not hold the resource's contents.
    reshade::api::resource source_clone = {0u};
    if (source_clone_enabled) {
      source_clone = source_clone_existing;
      if (source_clone.handle == 0u && !source_clone_attempted) {
        source_clone = CloneResource(source);
      }
    }
    reshade::api::resource dest_clone = {0u};
    if (destination_clone_enabled) {
      dest_clone = destination_clone_existing;
      if (dest_clone.handle == 0u && !destination_clone_attempted) {
        dest_clone = CloneResource(dest);
      }
    }

    if (source_clone.handle != 0u) {
      if (source_clone_existing.handle == 0u) {
        utils::resource::GetResourceInfo(source, [&](const utils::resource::ResourceInfo& info) {
          source_clone_desc = info.clone_desc;
        });
      }
      source_desc_new = source_clone_desc;
      source_new = source_clone;
    }
    if (dest_clone.handle != 0u) {
      if (destination_clone_existing.handle == 0u) {
        utils::resource::GetResourceInfo(dest, [&](const utils::resource::ResourceInfo& info) {
          dest_clone_desc = info.clone_desc;
        });
      }
      dest_desc_new = dest_clone_desc;
      dest_new = dest_clone;
    }
    can_be_resolved = utils::resource::AreCopyFormatsCompatible(
        source_desc_new.texture.format,
        dest_desc_new.texture.format);
  }

  if (can_be_resolved) {
    auto new_format = format;
    // Vulkan event format is always unknown
    if (new_format == reshade::api::format::unknown) {
      new_format = dest_desc_new.texture.format;
    } else if (utils::resource::FormatToTypeless(source_desc_new.texture.format) != source_desc_new.texture.format) {
      new_format = source_desc_new.texture.format;
    } else {
      switch (source_desc_new.texture.format) {
        case reshade::api::format::r16g16b16a16_typeless:
          new_format = reshade::api::format::r16g16b16a16_float;
          break;
        case reshade::api::format::b8g8r8a8_typeless:
          new_format = reshade::api::format::b8g8r8a8_unorm;
          break;
        case reshade::api::format::r8g8b8a8_typeless:
          new_format = reshade::api::format::r8g8b8a8_unorm;
          break;
        default:
          assert(false);
          break;
      }
    }

    cmd_list->resolve_texture_region(
        source_new, source_subresource, source_box,
        dest_new, dest_subresource, dest_x, dest_y, dest_z,
        new_format);

    return true;
  }

  // A multisampled upgrade into a texture of the application's 8-bit (10-bit, R11G11B10) family: the application's own
  // resolve, out of a multisampled texture of that family that DrawToEightBit fills. D3D11 resolves whole subresources
  // alone (no box or offset, D3D11.3 functional spec 5.6.6) of one size: the destination subresource's, a mip's. The
  // texture's own levels (a creation's 0 is a full chain), never a division by 0 whatever an API reports.
  if (source_desc_new.texture.samples > 1u) {
    auto dest_subresource_desc = cmd_list->get_device()->get_resource_desc(dest_new);
    const uint32_t dest_mip = dest_subresource % (std::max)(dest_subresource_desc.texture.levels, uint16_t{1u});
    dest_subresource_desc.texture.width = (std::max)(1u, dest_subresource_desc.texture.width >> dest_mip);
    dest_subresource_desc.texture.height = (std::max)(1u, dest_subresource_desc.texture.height >> dest_mip);
    if (const auto converted = DrawToEightBit(
            cmd_list,
            {
                .source = source,
                .dest = dest,
                .read_source = source_new,
                .read_desc = source_desc_new,
                .dest_desc = dest_subresource_desc,
                .reads_first_subresource = source_subresource == 0u,
                .keeps_samples = true,
            });
        converted != nullptr) {
      cmd_list->resolve_texture_region(
          {reinterpret_cast<uintptr_t>(converted.Get())}, 0u, source_box,
          dest_new, dest_subresource, dest_x, dest_y, dest_z,
          format);
      return true;
    }
  }

  // Mismatched (don't resolve);
  assert(false);
#ifdef DEBUG_LEVEL_1
  std::stringstream s;
  s << "utils::resource::upgrade::OnResolveTextureRegion(";
  s << "prevent texture resolve: ";
  s << "original: " << PRINT_PTR(source.handle) << " => " << PRINT_PTR(dest.handle);
  s << ", format: " << source_desc.texture.format << " => " << dest_desc.texture.format;
  s << ", type: " << source_desc.type << " => " << dest_desc.type;
  s << ", clone: " << PRINT_PTR(source_new.handle) << " => " << PRINT_PTR(dest_new.handle);
  s << ", clone_format: " << source_desc_new.texture.format << " => " << dest_desc_new.texture.format;
  s << ", clone_type: " << source_desc_new.type << " => " << dest_desc_new.type;
  s << ");";
  reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif

  return true;
}

inline void OnBarrier(
    reshade::api::command_list* cmd_list,
    uint32_t count,
    const reshade::api::resource* resources,
    const reshade::api::resource_usage* old_states,
    const reshade::api::resource_usage* new_states) {
  if (count == 0u) return;
  if (cmd_list->get_device()->get_api() == reshade::api::device_api::d3d12) return;
  const bool is_vulkan = cmd_list->get_device()->get_api() == reshade::api::device_api::vulkan;

  if (count == 1u) {
    // Vulkan first transition is always undefined => *
    if (old_states[0] == reshade::api::resource_usage::undefined && !is_vulkan) return;
    const auto& resource = resources[0];
    if (resource.handle == 0u) return;

    auto clone = GetResourceClone(resource);
    if (clone.handle == 0u) return;

    cmd_list->barrier(clone, old_states[0], new_states[0]);
    return;
  }

  // Prefer thread_local vector rather than map; benchmarked faster for < 128 entries.
  static thread_local std::vector<std::pair<uint64_t, reshade::api::resource>> cached_resource_clones;
  static thread_local std::vector<reshade::api::resource> clone_barrier_resources;
  static thread_local std::vector<reshade::api::resource_usage> clone_barrier_old_states;
  static thread_local std::vector<reshade::api::resource_usage> clone_barrier_new_states;
  if (cached_resource_clones.size() < count) cached_resource_clones.resize(count);
  if (clone_barrier_resources.size() < count) clone_barrier_resources.resize(count);
  if (clone_barrier_old_states.size() < count) clone_barrier_old_states.resize(count);
  if (clone_barrier_new_states.size() < count) clone_barrier_new_states.resize(count);

  uint32_t cached_resource_clone_count = 0u;
  uint32_t clone_barrier_count = 0u;

  for (uint32_t i = 0; i < count; ++i) {
    // Vulkan first transition is always undefined => *
    if (old_states[i] == reshade::api::resource_usage::undefined && !is_vulkan) continue;
    const auto& resource = resources[i];
    if (resource.handle == 0u) continue;

    reshade::api::resource clone = {0u};
    bool found_cached_entry = false;
    for (uint32_t cache_index = 0u; cache_index < cached_resource_clone_count; ++cache_index) {
      const auto& cached_resource_clone = cached_resource_clones[cache_index];
      if (cached_resource_clone.first != resource.handle) continue;
      clone = cached_resource_clone.second;
      found_cached_entry = true;
      break;
    }

    if (!found_cached_entry) {
      clone = GetResourceClone(resource);
      cached_resource_clones[cached_resource_clone_count++] = {resource.handle, clone};
    }

    if (clone.handle == 0u) continue;
    clone_barrier_resources[clone_barrier_count] = clone;
    clone_barrier_old_states[clone_barrier_count] = old_states[i];
    clone_barrier_new_states[clone_barrier_count] = new_states[i];
    ++clone_barrier_count;
  }

  if (clone_barrier_count != 0u) {
    cmd_list->barrier(
        clone_barrier_count,
        clone_barrier_resources.data(),
        clone_barrier_old_states.data(),
        clone_barrier_new_states.data());
  }
}

inline bool OnCopyTextureRegion(
    reshade::api::command_list* cmd_list,
    reshade::api::resource source,
    uint32_t source_subresource,
    const reshade::api::subresource_box* source_box,
    reshade::api::resource dest,
    uint32_t dest_subresource,
    const reshade::api::subresource_box* dest_box,
    reshade::api::filter_mode filter) {
  // Reshade's get_resource_desc is more complex on D3D12, so we use our own
  const bool is_vulkan = cmd_list->get_device()->get_api() == reshade::api::device_api::vulkan;

  reshade::api::resource_desc source_desc = {};
  reshade::api::resource_desc source_clone_desc = {};
  bool source_clone_enabled = false;
  reshade::api::resource source_clone_existing = {0u};
  const auto found_source_info = utils::resource::GetResourceInfo(source, [&](const utils::resource::ResourceInfo& info) {
    source_desc = info.desc;
    source_clone_desc = info.clone_desc;
    source_clone_enabled = info.clone_enabled;
    source_clone_existing = info.clone;
  });
  if (!found_source_info) return false;
  if (source_desc.type != reshade::api::resource_type::texture_2d
      && source_desc.type != reshade::api::resource_type::texture_3d) {
    return false;
  }
  reshade::api::resource_desc dest_desc = {};
  reshade::api::resource_desc dest_clone_desc = {};
  bool destination_clone_enabled = false;
  reshade::api::resource destination_clone_existing = {0u};
  const auto found_destination_info = utils::resource::GetResourceInfo(dest, [&](const utils::resource::ResourceInfo& info) {
    dest_desc = info.desc;
    dest_clone_desc = info.clone_desc;
    destination_clone_enabled = info.clone_enabled;
    destination_clone_existing = info.clone;
  });
  if (!found_destination_info) return false;
  if (dest_desc.type != source_desc.type) return false;
  auto source_new = source;
  auto dest_new = dest;
  auto source_desc_new = source_desc;
  auto dest_desc_new = dest_desc;

  bool source_clone_attempted = false;
  bool destination_clone_attempted = false;
  bool can_be_copied = utils::resource::AreCopyFormatsCompatible(
      source_desc_new.texture.format,
      dest_desc_new.texture.format);

  auto* shared_data = shared.data;
  if (!can_be_copied && shared_data->use_auto_cloning) {
    if (!source_clone_enabled && source_desc.texture.format != shared_data->auto_upgrade_target.new_format
        && !IsCpuReadableTexture(cmd_list->get_device(), source, source_desc)) {
#ifdef DEBUG_LEVEL_0
      std::stringstream s;
      s << "utils::resource::upgrade::OnCopyTextureRegion(";
      s << "Auto upgrading source: ";
      s << "original: " << PRINT_PTR(source.handle);
      s << ", format: " << source_desc.texture.format;
      s << ", type: " << source_desc.type;
      s << ");";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
      bool should_activate_auto_clone = false;
      utils::resource::UpdateResourceInfo(source, [&](utils::resource::ResourceInfo* info) {
        if (info->clone_target == nullptr) {
          info->clone_target = &shared_data->auto_upgrade_target;
        }
        if (info->clone_target != nullptr) {
          should_activate_auto_clone = true;
        }
        source_clone_enabled = info->clone_enabled || should_activate_auto_clone;
        source_clone_existing = info->clone;
        source_clone_desc = info->clone_desc;
      });
      if (should_activate_auto_clone) {
        source_clone_existing = GetResourceClone(
            source,
            {
                .require_enabled = false,
                .allow_create = true,
                .activate = true,
            });
        source_clone_attempted = true;
        utils::resource::GetResourceInfo(source, [&](const utils::resource::ResourceInfo& info) {
          source_clone_desc = info.clone_desc;
        });
      }
    }
    if (!destination_clone_enabled && dest_desc.texture.format != shared_data->auto_upgrade_target.new_format
        && !IsCpuReadableTexture(cmd_list->get_device(), dest, dest_desc)) {
#ifdef DEBUG_LEVEL_0
      std::stringstream s;
      s << "utils::resource::upgrade::OnCopyTextureRegion(";
      s << "Auto upgrading destination: ";
      s << "original: " << PRINT_PTR(dest.handle);
      s << ", format: " << dest_desc.texture.format;
      s << ", type: " << dest_desc.type;
      s << ");";
      reshade::log::message(reshade::log::level::debug, s.str().c_str());
#endif
      bool should_activate_auto_clone = false;
      utils::resource::UpdateResourceInfo(dest, [&](utils::resource::ResourceInfo* info) {
        if (info->clone_target == nullptr) {
          info->clone_target = &shared_data->auto_upgrade_target;
        }
        if (info->clone_target != nullptr) {
          should_activate_auto_clone = true;
        }
        destination_clone_enabled = info->clone_enabled || should_activate_auto_clone;
        destination_clone_existing = info->clone;
        dest_clone_desc = info->clone_desc;
      });
      if (should_activate_auto_clone) {
        destination_clone_existing = GetResourceClone(
            dest,
            {
                .require_enabled = false,
                .allow_create = true,
                .activate = true,
            });
        destination_clone_attempted = true;
        utils::resource::GetResourceInfo(dest, [&](const utils::resource::ResourceInfo& info) {
          dest_clone_desc = info.clone_desc;
        });
      }
    }
  }

  if (source_clone_enabled || destination_clone_enabled) {
    // Only the enabled side is redirected: a disabled clone does not hold the resource's contents.
    reshade::api::resource source_clone = {0u};
    if (source_clone_enabled) {
      source_clone = source_clone_existing;
      if (source_clone.handle == 0u && !source_clone_attempted) {
        source_clone = CloneResource(source);
      }
    }
    reshade::api::resource dest_clone = {0u};
    if (destination_clone_enabled) {
      dest_clone = destination_clone_existing;
      if (dest_clone.handle == 0u && !destination_clone_attempted) {
        dest_clone = CloneResource(dest);
      }
    }

    if (is_vulkan && source_clone.handle == 0u && dest_clone.handle == 0u) {
      return false;
    }

    if (source_clone.handle != 0u) {
      if (source_clone_existing.handle == 0u) {
        utils::resource::GetResourceInfo(source, [&](const utils::resource::ResourceInfo& info) {
          source_clone_desc = info.clone_desc;
        });
      }
      source_desc_new = source_clone_desc;
      source_new = source_clone;
    }
    if (dest_clone.handle != 0u) {
      if (destination_clone_existing.handle == 0u) {
        utils::resource::GetResourceInfo(dest, [&](const utils::resource::ResourceInfo& info) {
          dest_clone_desc = info.clone_desc;
        });
      }
      dest_desc_new = dest_clone_desc;
      dest_new = dest_clone;
    }

    can_be_copied = utils::resource::AreCopyFormatsCompatible(
        source_desc_new.texture.format,
        dest_desc_new.texture.format);
  }

  if (can_be_copied) {
    cmd_list->copy_texture_region(source_new, source_subresource, source_box, dest_new, dest_subresource, dest_box, filter);
    return true;
  }
  auto converted = DrawToEightBit(
      cmd_list,
      {
          .source = source,
          .dest = dest,
          .read_source = source_new,
          .read_desc = source_desc_new,
          .dest_desc = dest_desc_new,
          .reads_first_subresource = source_subresource == 0u,
          .keeps_samples = false,
      });
  if (converted == nullptr) {
    converted = DrawFromEightBit(cmd_list, source, source_new, source_desc_new, dest, dest_desc_new, source_subresource == 0u);
  }
  if (converted != nullptr) {
    cmd_list->copy_texture_region(
        {reinterpret_cast<uintptr_t>(converted.Get())}, source_subresource, source_box,
        dest_new, dest_subresource, dest_box, filter);
    return true;
  }
  LogUnconvertedCopy(
      cmd_list->get_device(), source, source_desc, source_desc_new.texture.format, dest, dest_desc, dest_desc_new.texture.format);
  // Mismatched (don't copy);

#ifdef DEBUG_LEVEL_1
  std::stringstream s;
  s << "utils::resource::upgrade::OnCopyTextureRegion";
  s << "(mismatched: " << PRINT_PTR(source.handle);
  s << "[" << source_subresource << "]";
  if (source.handle != source_new.handle) {
    s << "(clone: " << PRINT_PTR(source_new.handle);
  }
  if (source_box != nullptr) {
    s << " (" << source_box->top << ", " << source_box->left << ", " << source_box->front << ")";
  }
  s << " (" << source_desc.texture.format << ")";
  if (source.handle != source_new.handle) {
    s << " (clone: " << source_desc_new.texture.format << ")";
  }
  s << " => " << PRINT_PTR(dest.handle);
  if (dest.handle != dest_new.handle) {
    s << " (clone: " << PRINT_PTR(dest_new.handle);
  }
  s << "[" << dest_subresource << "]";
  s << " (" << dest_desc.texture.format << ")";
  if (dest.handle != dest_new.handle) {
    s << " (clone: " << dest_desc_new.texture.format << ")";
  }
  if (dest_box != nullptr) {
    s << " (" << dest_box->top << ", " << dest_box->left << ", " << dest_box->front << ")";
  }
  s << ")";

  reshade::log::message(reshade::log::level::warning, s.str().c_str());
#endif

  // assert(false);

  if (is_vulkan) {
    // avoid copy_texture_region switching a blit into a copy
    if (source_new.handle == source.handle && dest_new.handle == dest.handle) {
      return false;
    }
    // blit might handle mismatched formats
    cmd_list->copy_texture_region(source_new, source_subresource, source_box, dest_new, dest_subresource, dest_box, filter);
    return true;
  } else {
    // Can't blit on D3D12 with mismatched formats.
    // Fall through to the original copy rather than silently dropping it.
    return false;
  }
}

// clang-format off







// THIS SPACE INTENTIONALLY LEFT BLANK

// clang-format on
static void Use(DWORD fdw_reason) {
  if (fdw_reason == DLL_PROCESS_ATTACH) {
    renodx::utils::resource::Use(fdw_reason);
  }

  switch (fdw_reason) {
    case DLL_PROCESS_ATTACH: {
      if (shared.RegisterModule([](SharedData& data) {
            data.use_resource_cloning = data.use_resource_cloning || use_resource_cloning || use_resource_cloning_dx12_only;
            data.use_auto_cloning = data.use_auto_cloning || use_auto_cloning;
            if (use_auto_cloning) {
              data.auto_upgrade_target = auto_upgrade_target;
            }
          })) {
#ifdef DEBUG_LEVEL_0
        reshade::log::message(reshade::log::level::info, "Resource upgrade attached.");
#endif
      }

      shared.RegisterEvent<reshade::addon_event::init_device>(OnInitDevice);
      shared.RegisterEvent<reshade::addon_event::destroy_device>(OnDestroyDevice);
      shared.RegisterEvent<reshade::addon_event::init_swapchain>(OnInitSwapchain);
      shared.RegisterEvent<reshade::addon_event::present>(OnPresent);

      // reshade::register_event<reshade::addon_event::create_pipeline>(on_create_pipeline);
      shared.RegisterEvent<reshade::addon_event::create_resource>(OnCreateResource);
      shared.RegisterEvent<reshade::addon_event::create_resource_view>(OnCreateResourceView);

      renodx::utils::resource::RegisterOnInitResourceInfoCallback(&OnInitResourceInfo);
      renodx::utils::resource::RegisterOnDestroyResourceInfoCallback(&OnDestroyResourceInfo);
      renodx::utils::resource::RegisterOnInitResourceViewInfoCallback(&OnInitResourceViewInfo);
      renodx::utils::resource::RegisterOnDestroyResourceViewInfoCallback(&OnDestroyResourceViewInfo);
      renodx::utils::resource::RegisterOnAfterDestroyCallback(&OnAfterDestroy);

      const bool use_non_dx12_resource_cloning_events = use_resource_cloning && !use_resource_cloning_dx12_only;
      const bool use_resource_cloning_any = use_resource_cloning || use_resource_cloning_dx12_only;

      shared.RegisterEvent<reshade::addon_event::init_resource_view>(OnInitResourceView, use_resource_cloning_any);

      shared.RegisterEvent<reshade::addon_event::copy_resource>(OnCopyResource);

      shared.RegisterEvent<reshade::addon_event::resolve_texture_region>(OnResolveTextureRegion);

      shared.RegisterEvent<reshade::addon_event::copy_texture_region>(OnCopyTextureRegion);

      shared.RegisterEvent<reshade::addon_event::init_command_list>(OnInitCommandList, use_non_dx12_resource_cloning_events);
      shared.RegisterEvent<reshade::addon_event::destroy_command_list>(OnDestroyCommandList, use_non_dx12_resource_cloning_events);

      shared.RegisterEvent<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBindRenderTargetsAndDepthStencil, use_non_dx12_resource_cloning_events);
      shared.RegisterEvent<reshade::addon_event::begin_render_pass>(OnBeginRenderPass, use_non_dx12_resource_cloning_events);
      shared.RegisterEvent<reshade::addon_event::end_render_pass>(OnEndRenderPass, use_non_dx12_resource_cloning_events);
      if (use_non_dx12_resource_cloning_events) {
        renodx::utils::command_action::Register(
            on_render_pass_command,
            {
                .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW
                       | renodx::utils::command_action::COMMAND_TYPE_DISPATCH_MESH
                       | renodx::utils::command_action::COMMAND_TYPE_INDIRECT,
            });
        renodx::utils::command_action::Use(fdw_reason);
      }
      shared.RegisterEvent<reshade::addon_event::push_descriptors>(OnPushDescriptors, use_non_dx12_resource_cloning_events);
      shared.RegisterEvent<reshade::addon_event::update_descriptor_tables>(OnUpdateDescriptorTables, use_non_dx12_resource_cloning_events);
      // shared.RegisterEvent<reshade::addon_event::copy_descriptor_tables>(OnCopyDescriptorTables, use_resource_cloning);
      // shared.RegisterEvent<reshade::addon_event::bind_descriptor_tables>(OnBindDescriptorTables, use_resource_cloning);
      shared.RegisterEvent<reshade::addon_event::clear_render_target_view>(OnClearRenderTargetView, use_non_dx12_resource_cloning_events);
      shared.RegisterEvent<reshade::addon_event::clear_unordered_access_view_uint>(OnClearUnorderedAccessViewUint, use_non_dx12_resource_cloning_events);
      shared.RegisterEvent<reshade::addon_event::clear_unordered_access_view_float>(OnClearUnorderedAccessViewFloat, use_non_dx12_resource_cloning_events);

      shared.RegisterEvent<reshade::addon_event::barrier>(OnBarrier, use_non_dx12_resource_cloning_events);
      shared.RegisterEvent<reshade::addon_event::copy_buffer_to_texture>(OnCopyBufferToTexture);
      shared.RegisterEvent<reshade::addon_event::copy_texture_to_buffer>(OnCopyTextureToBuffer);

      break;
    }

    case DLL_PROCESS_DETACH:
      shared.UnregisterEvent<reshade::addon_event::init_device>(OnInitDevice);
      shared.UnregisterEvent<reshade::addon_event::destroy_device>(OnDestroyDevice);

      shared.UnregisterEvent<reshade::addon_event::init_swapchain>(OnInitSwapchain);
      shared.UnregisterEvent<reshade::addon_event::present>(OnPresent);

      // reshade::register_event<reshade::addon_event::create_pipeline>(on_create_pipeline);

      shared.UnregisterEvent<reshade::addon_event::create_resource>(OnCreateResource);
      shared.UnregisterEvent<reshade::addon_event::create_resource_view>(OnCreateResourceView);

      renodx::utils::resource::UnregisterOnInitResourceInfoCallback(&OnInitResourceInfo);
      renodx::utils::resource::UnregisterOnDestroyResourceInfoCallback(&OnDestroyResourceInfo);
      renodx::utils::resource::UnregisterOnInitResourceViewInfoCallback(&OnInitResourceViewInfo);
      renodx::utils::resource::UnregisterOnDestroyResourceViewInfoCallback(&OnDestroyResourceViewInfo);
      renodx::utils::resource::UnregisterOnAfterDestroyCallback(&OnAfterDestroy);

      shared.UnregisterEvent<reshade::addon_event::init_resource_view>(OnInitResourceView);

      shared.UnregisterEvent<reshade::addon_event::copy_resource>(OnCopyResource);

      shared.UnregisterEvent<reshade::addon_event::resolve_texture_region>(OnResolveTextureRegion);

      shared.UnregisterEvent<reshade::addon_event::init_command_list>(OnInitCommandList);
      shared.UnregisterEvent<reshade::addon_event::destroy_command_list>(OnDestroyCommandList);
      shared.UnregisterEvent<reshade::addon_event::begin_render_pass>(OnBeginRenderPass);
      shared.UnregisterEvent<reshade::addon_event::end_render_pass>(OnEndRenderPass);
      if (use_resource_cloning && !use_resource_cloning_dx12_only) {
        renodx::utils::command_action::Unregister(on_render_pass_command);
        renodx::utils::command_action::Use(fdw_reason);
      }

      shared.UnregisterEvent<reshade::addon_event::bind_render_targets_and_depth_stencil>(OnBindRenderTargetsAndDepthStencil);
      shared.UnregisterEvent<reshade::addon_event::push_descriptors>(OnPushDescriptors);
      shared.UnregisterEvent<reshade::addon_event::update_descriptor_tables>(OnUpdateDescriptorTables);
      // shared.UnregisterEvent<reshade::addon_event::copy_descriptor_tables>(OnCopyDescriptorTables);
      // shared.UnregisterEvent<reshade::addon_event::bind_descriptor_tables>(OnBindDescriptorTables);
      shared.UnregisterEvent<reshade::addon_event::clear_render_target_view>(OnClearRenderTargetView);
      shared.UnregisterEvent<reshade::addon_event::clear_unordered_access_view_uint>(OnClearUnorderedAccessViewUint);
      shared.UnregisterEvent<reshade::addon_event::clear_unordered_access_view_float>(OnClearUnorderedAccessViewFloat);

      shared.UnregisterEvent<reshade::addon_event::copy_texture_region>(OnCopyTextureRegion);
      shared.UnregisterEvent<reshade::addon_event::barrier>(OnBarrier);
      shared.UnregisterEvent<reshade::addon_event::copy_buffer_to_texture>(OnCopyBufferToTexture);
      shared.UnregisterEvent<reshade::addon_event::copy_texture_to_buffer>(OnCopyTextureToBuffer);

      if (shared.UnregisterModule()) {
#ifdef DEBUG_LEVEL_0
        reshade::log::message(reshade::log::level::info, "ResourceUtil detached.");
#endif
      }

      break;
  }

  if (fdw_reason == DLL_PROCESS_DETACH) {
    renodx::utils::resource::Use(fdw_reason);
  }
}

}  // namespace renodx::utils::resource::upgrade
