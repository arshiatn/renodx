// Which textures count as CPU-readable (resource_upgrade.hpp, IsCpuReadableTexture: they never get a clone, nor an in-place
// format change), API by API, from the descriptions ReShade makes of them, and what is logged when a copy of one has no
// conversion. The D3D9 and D3D10 rows need the description alone; D3D11's default memory and D3D12's custom heaps are real
// textures on the graphics card (tw_device.hpp; made and described, nothing is drawn), and description rows at creation
// (a null object). Exit code 0 when every check holds.

#include <windows.h>

#include <d3d11.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

#include "src/utils/resource_upgrade.hpp"
#include "test/tw_device.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

static std::vector<std::string> warnings;

// The ReShade exports the utilities call (no ReShade in this process).
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  if (level == static_cast<int>(reshade::log::level::warning)) {
    warnings.emplace_back(message);
  }
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace {

namespace resource = renodx::utils::resource;
using Microsoft::WRL::ComPtr;
using reshade::api::device_api;
using reshade::api::memory_heap;
using reshade::api::resource_flags;
using reshade::api::resource_type;
using reshade::api::resource_usage;

// memory_heap::gpu_upload: what ReShade 6.8 and newer (reshade_api_resource.hpp) tells an add-on built on older headers.
constexpr auto GPU_UPLOAD = static_cast<memory_heap>(6);

struct Device : mock::Device {
  device_api api = device_api::d3d11;
  memory_heap created_heap = memory_heap::unknown;  // of the last clone
  device_api get_api() const override { return api; }
  bool create_resource(
      const reshade::api::resource_desc& desc, const reshade::api::subresource_data*, resource_usage,
      reshade::api::resource* out_resource, void**) override {
    created_heap = desc.heap;
    *out_resource = {0x9000u + static_cast<uint64_t>(desc.heap)};
    return true;
  }
};

Device device;
int failures = 0;

void Check(bool holds, const std::string& label) {
  std::printf("%s %s\n", holds ? "PASS" : "FAIL", label.c_str());
  failures += holds ? 0 : 1;
}

void Require(HRESULT result, const char* what) {
  if (FAILED(result)) throw std::runtime_error(what);
}

void CheckReadable(
    const char* label, bool expected, resource_type type, memory_heap heap, resource_usage usage = resource_usage::copy_source,
    resource_flags flags = resource_flags::none, uint64_t handle = 0x1000u) {
  const reshade::api::resource_desc desc(type, 64u, 48u, 1u, 1u, reshade::api::format::r8g8b8a8_unorm, 1u, heap, usage, flags);
  Check(resource::upgrade::IsCpuReadableTexture(&device, {handle}, desc) == expected,
        std::string(label) + (expected ? ": CPU-readable" : ": not"));
}

void Descriptions() {
  constexpr auto TARGET = resource_usage::render_target | resource_usage::copy_source | resource_usage::copy_dest;
  device.api = device_api::d3d9;
  CheckReadable("D3D9 render target texture", false, resource_type::texture_2d, memory_heap::gpu_only, TARGET);
  CheckReadable("D3D9 dynamic texture of several levels", true, resource_type::texture_2d, memory_heap::gpu_only,
                resource_usage::shader_resource, resource_flags::dynamic);
  CheckReadable("D3D9 dynamic texture of one level", true, resource_type::texture_2d, memory_heap::cpu_to_gpu,
                resource_usage::shader_resource, resource_flags::dynamic);
  CheckReadable("D3D9 back buffer, or a render target that is not lockable", false, resource_type::surface, memory_heap::gpu_only, TARGET);
  CheckReadable("D3D9 lockable render target", true, resource_type::surface, memory_heap::gpu_only, TARGET, resource_flags::dynamic);
  CheckReadable("D3D9 depth-stencil surface", false, resource_type::surface, memory_heap::gpu_only, resource_usage::depth_stencil);
  CheckReadable("D3D9 off-screen plain surface, default pool", true, resource_type::surface, memory_heap::gpu_only);
  CheckReadable("D3D9 off-screen plain surface, system memory", true, resource_type::surface, memory_heap::cpu_to_gpu);
  CheckReadable("D3D9 scratch surface", true, resource_type::surface, memory_heap::cpu_only);
  CheckReadable("D3D9 managed texture", false, resource_type::texture_2d, memory_heap::custom, resource_usage::shader_resource);
  for (const auto api : {device_api::d3d10, device_api::d3d11}) {
    device.api = api;
    const std::string name = (api == device_api::d3d10) ? "D3D10 " : "D3D11 ";
    CheckReadable((name + "staging, read").c_str(), true, resource_type::texture_2d, memory_heap::gpu_to_cpu);
    CheckReadable((name + "staging, read and write").c_str(), true, resource_type::texture_2d, memory_heap::cpu_only);
    CheckReadable((name + "staging 3D").c_str(), true, resource_type::texture_3d, memory_heap::gpu_to_cpu);
    CheckReadable((name + "dynamic texture").c_str(), false, resource_type::texture_2d, memory_heap::cpu_to_gpu,
                  resource_usage::shader_resource, resource_flags::dynamic);
    CheckReadable((name + "default memory").c_str(), false, resource_type::texture_2d, memory_heap::gpu_only, TARGET);
    // ReShade makes no such description there: the rule for D3D9's default pool stays D3D9's.
    CheckReadable((name + "default memory, the dynamic flag").c_str(), false, resource_type::texture_2d, memory_heap::gpu_only, TARGET,
                  resource_flags::dynamic);
  }
  device.api = device_api::d3d10;
  CheckReadable("D3D10 custom heap", false, resource_type::texture_2d, memory_heap::custom, TARGET);
  device.api = device_api::d3d12;
  CheckReadable("D3D12 read-back heap", true, resource_type::texture_2d, memory_heap::gpu_to_cpu);
  CheckReadable("D3D12 default heap", false, resource_type::texture_2d, memory_heap::gpu_only, TARGET);
  device.api = device_api::vulkan;
  CheckReadable("Vulkan image, no heap on record", false, resource_type::texture_2d, memory_heap::unknown);
  device.api = device_api::d3d11;
  CheckReadable("D3D11 staging buffer", false, resource_type::buffer, memory_heap::gpu_to_cpu);

  // At creation (no object yet, OnCreateResource's in-place rules): where only the object would tell, CPU-readable.
  CheckReadable("D3D11 default memory with a CPU access flag, at creation", true, resource_type::texture_2d, memory_heap::custom,
                resource_usage::shader_resource, resource_flags::none, 0u);
  CheckReadable("D3D11 3D, default memory with a CPU access flag, at creation", true, resource_type::texture_3d, memory_heap::custom,
                resource_usage::shader_resource, resource_flags::none, 0u);
  for (const auto type : {resource_type::texture_2d, resource_type::texture_3d}) {
    CheckReadable("D3D11 default memory with a CPU access flag, at creation, on ReShade 6.8 and newer", true, type, GPU_UPLOAD,
                  resource_usage::shader_resource, resource_flags::none, 0u);
  }
  CheckReadable("D3D11 staging, read, at creation", true, resource_type::texture_2d, memory_heap::gpu_to_cpu, resource_usage::copy_source,
                resource_flags::none, 0u);
  CheckReadable("D3D11 default memory, at creation", false, resource_type::texture_2d, memory_heap::gpu_only, TARGET, resource_flags::none, 0u);
  // The answer of today, not the right one: the CPU writes a dynamic texture through Map in its own format (5.6.1), but an
  // in-place rule still upgrades it (open, R-2392).
  CheckReadable("D3D11 dynamic texture, at creation (open, R-2392: CPU-written, still upgraded in place)", false, resource_type::texture_2d,
                memory_heap::cpu_to_gpu, resource_usage::shader_resource, resource_flags::dynamic, 0u);
  device.api = device_api::d3d12;
  CheckReadable("D3D12 custom heap, at creation", true, resource_type::texture_2d, memory_heap::custom, resource_usage::copy_dest,
                resource_flags::none, 0u);
  CheckReadable("D3D12 GPU upload heap or reserved texture, at creation", true, resource_type::texture_2d, memory_heap::unknown,
                resource_usage::copy_dest, resource_flags::sparse_binding, 0u);
  CheckReadable("D3D12 GPU upload heap, at creation, on ReShade 6.8 and newer", true, resource_type::texture_2d, GPU_UPLOAD,
                resource_usage::copy_dest, resource_flags::none, 0u);
  CheckReadable("D3D12 default heap, at creation", false, resource_type::texture_2d, memory_heap::gpu_only, TARGET, resource_flags::none, 0u);
  device.api = device_api::d3d9;
  CheckReadable("D3D9 managed texture, at creation", false, resource_type::texture_2d, memory_heap::custom, resource_usage::shader_resource,
                resource_flags::none, 0u);
  device.api = device_api::d3d10;
  CheckReadable("D3D10 custom heap, at creation", false, resource_type::texture_2d, memory_heap::custom, TARGET, resource_flags::none, 0u);
  device.api = device_api::vulkan;
  CheckReadable("Vulkan image, at creation", false, resource_type::texture_2d, memory_heap::unknown, resource_usage::copy_dest,
                resource_flags::none, 0u);
  device.api = device_api::d3d11;
}

// Default memory with a CPU access flag (D3D11.3): made where the device maps it (MapOnDefaultTextures). A card with its
// own memory does not: a staging texture with the same access flag stands for it there. ReShade's description says
// default memory in both, and the object's CPUAccessFlags is the one field the answer is read from.
void Direct3D11DefaultMemory() {
  ComPtr<ID3D11Device> native;
  Require(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0u, nullptr, 0u, D3D11_SDK_VERSION, &native, nullptr, nullptr), "D3D11 device");
  D3D11_FEATURE_DATA_D3D11_OPTIONS2 options = {};
  const bool maps_default = SUCCEEDED(native->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS2, &options, sizeof(options)))
                            && options.MapOnDefaultTextures != FALSE;
  const D3D11_USAGE usage = (maps_default ? D3D11_USAGE_DEFAULT : D3D11_USAGE_STAGING);
  const UINT bind_flags = (maps_default ? UINT{D3D11_BIND_SHADER_RESOURCE} : 0u);
  std::printf("D3D11 default memory the CPU maps: %s\n", maps_default ? "made by this device" : "not on this device, staging textures stand for it");
  device.api = device_api::d3d11;
  for (const UINT access : {UINT{D3D11_CPU_ACCESS_READ}, UINT{D3D11_CPU_ACCESS_WRITE}}) {
    const bool reads = (access == D3D11_CPU_ACCESS_READ);
    const std::string name = (reads ? "D3D11 default memory the CPU reads, " : "D3D11 default memory the CPU writes, ");
    const D3D11_TEXTURE2D_DESC flat_desc = {
        .Width = 64u,
        .Height = 48u,
        .MipLevels = 1u,
        .ArraySize = 1u,
        .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
        .SampleDesc = {.Count = 1u},
        .Usage = usage,
        .BindFlags = bind_flags,
        .CPUAccessFlags = access,
    };
    ComPtr<ID3D11Texture2D> flat;
    Require(native->CreateTexture2D(&flat_desc, nullptr, &flat), "D3D11 mappable 2D texture");
    for (const auto heap : {memory_heap::custom, GPU_UPLOAD}) {
      CheckReadable((name + "2D").c_str(), reads, resource_type::texture_2d, heap, resource_usage::shader_resource,
                    resource_flags::none, reinterpret_cast<uintptr_t>(flat.Get()));
    }
    const D3D11_TEXTURE3D_DESC volume_desc = {
        .Width = 64u,
        .Height = 48u,
        .Depth = 4u,
        .MipLevels = 1u,
        .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
        .Usage = usage,
        .BindFlags = bind_flags,
        .CPUAccessFlags = access,
    };
    ComPtr<ID3D11Texture3D> volume;
    Require(native->CreateTexture3D(&volume_desc, nullptr, &volume), "D3D11 mappable 3D texture");
    for (const auto heap : {memory_heap::custom, GPU_UPLOAD}) {
      CheckReadable((name + "3D").c_str(), reads, resource_type::texture_3d, heap, resource_usage::shader_resource,
                    resource_flags::none, reinterpret_cast<uintptr_t>(volume.Get()));
    }
  }
}

void Direct3D12CustomHeaps() {
  const auto adapter = tw_test::Adapter();
  // D3D12 takes the default adapter for a null one.
  if (adapter == nullptr) throw std::runtime_error("no graphics card");
  ComPtr<ID3D12Device> native;
  Require(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&native)), "D3D12 device");
  device.api = device_api::d3d12;
  const D3D12_RESOURCE_DESC desc = {
      .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
      .Width = 64u,
      .Height = 48u,
      .DepthOrArraySize = 1u,
      .MipLevels = 1u,
      .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
      .SampleDesc = {.Count = 1u},
  };
  struct Case {
    const char* label;
    D3D12_CPU_PAGE_PROPERTY page;
    bool expected;
  };
  for (const auto& [label, page, expected] : {
           Case{"D3D12 custom heap, write-back pages", D3D12_CPU_PAGE_PROPERTY_WRITE_BACK, true},
           Case{"D3D12 custom heap, write-combined pages", D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE, true},
           Case{"D3D12 custom heap the CPU does not see", D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE, false},
       }) {
    const D3D12_HEAP_PROPERTIES heap = {
        .Type = D3D12_HEAP_TYPE_CUSTOM,
        .CPUPageProperty = page,
        .MemoryPoolPreference = D3D12_MEMORY_POOL_L0,
    };
    ComPtr<ID3D12Resource> texture;
    Require(native->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)), label);
    CheckReadable(label, expected, resource_type::texture_2d, memory_heap::custom, resource_usage::copy_dest, resource_flags::none,
                  reinterpret_cast<uintptr_t>(texture.Get()));
  }
  // D3D12's named GPU upload heap: ReShade's answer for it is memory_heap::unknown up to 6.7, then gpu_upload.
  D3D12_FEATURE_DATA_D3D12_OPTIONS16 options = {};
  if (FAILED(native->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS16, &options, sizeof(options))) || options.GPUUploadHeapSupported == FALSE) {
    std::printf("SKIP D3D12 GPU upload heap: not supported here\n");
    return;
  }
  const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_GPU_UPLOAD};
  ComPtr<ID3D12Resource> texture;
  Require(native->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&texture)),
          "texture in the GPU upload heap");
  for (const auto answer : {memory_heap::unknown, GPU_UPLOAD}) {
    CheckReadable("D3D12 GPU upload heap", true, resource_type::texture_2d, answer, resource_usage::copy_dest, resource_flags::none,
                  reinterpret_cast<uintptr_t>(texture.Get()));
  }
}

// A clone lies in the GPU's own memory, also of a texture the CPU only writes.
void CloneHeaps() {
  device.api = device_api::d3d10;
  resource::ResourceUpgradeInfo target = {.new_format = reshade::api::format::r16g16b16a16_float};
  for (const auto heap : {memory_heap::custom, GPU_UPLOAD}) {
    const reshade::api::resource original = {0x2000u + static_cast<uint64_t>(heap)};
    resource::UpsertResourceInfo(original, [&](resource::ResourceInfo* info, bool) {
      *info = {
          .device = &device,
          .desc = {64u, 48u, 1u, 1u, reshade::api::format::r8g8b8a8_unorm, 1u, heap, resource_usage::shader_resource},
          .resource = original,
          .clone_target = &target,
      };
    });
    device.created_heap = memory_heap::unknown;
    const bool cloned = resource::upgrade::CloneResource(original).handle != 0u;
    Check(cloned && device.created_heap == memory_heap::gpu_only,
          "a clone's heap, the original's " + std::to_string(static_cast<uint32_t>(heap)) + ": the GPU's own memory");
  }
}

// An upgraded texture copied into a CPU-readable one, or one without an upgrade into it, where nothing converts: one
// warning a reason, however often it is copied. CONTROL: no warning for a copy that upgraded nothing, nor for one the CPU
// reads nothing of.
void UnconvertedCopies() {
  mock::CommandList commands;
  commands.owner = &device;
  const auto track = [](uint64_t handle, reshade::api::format format, memory_heap heap, reshade::api::format clone_format) {
    resource::UpsertResourceInfo({handle}, [&](resource::ResourceInfo* info, bool) {
      *info = {
          .device = &device,
          .desc = {64u, 48u, 1u, 1u, format, 1u, heap, resource_usage::copy_source | resource_usage::copy_dest},
          .resource = {handle},
      };
      if (clone_format == reshade::api::format::unknown) return;
      info->clone_desc = info->desc;
      info->clone_desc.texture.format = clone_format;
      info->clone = {handle + 0x8000u};
      info->clone_enabled = true;
    });
  };
  const auto copy_twice = [&](uint64_t source, uint64_t dest) {
    warnings.clear();
    resource::upgrade::OnCopyResource(&commands, {source}, {dest});
    resource::upgrade::OnCopyResource(&commands, {source}, {dest});
    std::string lines;
    for (const auto& warning : warnings) lines += " | " + warning;
    return lines;
  };
  using reshade::api::format;
  device.api = device_api::d3d10;
  track(0x100u, format::r8g8b8a8_unorm, memory_heap::gpu_only, format::unknown);
  track(0x200u, format::r16g16b16a16_float, memory_heap::gpu_to_cpu, format::unknown);
  const auto none = copy_twice(0x100u, 0x200u);
  Check(none.empty(), "CONTROL the application's own mismatched copy: nothing logged" + none);
  track(0x300u, format::r8g8b8a8_unorm, memory_heap::gpu_only, format::r16g16b16a16_float);
  track(0x700u, format::r8g8b8a8_unorm, memory_heap::gpu_only, format::unknown);
  const auto gpu_lines = copy_twice(0x300u, 0x700u);
  Check(gpu_lines.empty(), "CONTROL an upgraded texture into a GPU texture: nothing logged" + gpu_lines);
  track(0x400u, format::r8g8b8a8_unorm, memory_heap::gpu_to_cpu, format::unknown);
  const auto api_lines = copy_twice(0x300u, 0x400u);
  Check(warnings.size() == 1u && api_lines.find("Direct3D 11 alone") != std::string::npos, "D3D10, out of the upgraded texture: one warning" + api_lines);
  const auto again = copy_twice(0x400u, 0x300u);
  Check(again.empty(), "D3D10, back into it: not logged again" + again);
  device.api = device_api::d3d11;
  track(0x500u, format::r8g8_unorm, memory_heap::gpu_only, format::r16g16b16a16_float);
  track(0x600u, format::r8g8_unorm, memory_heap::gpu_to_cpu, format::unknown);
  track(0x800u, format::r8g8_unorm, memory_heap::gpu_only, format::unknown);
  const auto format_lines = copy_twice(0x800u, 0x500u);
  Check(warnings.size() == 1u && format_lines.find("r8g8_unorm") != std::string::npos, "D3D11, a GPU texture of a format without a conversion: one warning" + format_lines);
  const auto format_again = copy_twice(0x600u, 0x500u);
  Check(format_again.empty(), "D3D11, out of a CPU-readable one: not logged again" + format_again);
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  try {
    resource::upgrade::Use(DLL_PROCESS_ATTACH);
    Descriptions();
    Direct3D11DefaultMemory();
    Direct3D12CustomHeaps();
    CloneHeaps();
    UnconvertedCopies();
    std::printf("%s (%d failed)\n", failures == 0 ? "All passed" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
  } catch (const std::exception& error) {
    std::printf("FAILED: %s\n", error.what());
    return 2;
  }
}
