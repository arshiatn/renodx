// Which textures count as CPU-readable (resource_upgrade.hpp, IsCpuReadableTexture: they never get a clone), API by API, from
// the descriptions ReShade makes of them. The D3D9 and D3D10 rows need the description alone; D3D11's default memory and
// D3D12's custom heaps are real textures on WARP. Exit code 0 when every check holds.

#include <windows.h>

#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

#include "src/utils/resource_upgrade.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

// The ReShade exports the utilities call (no ReShade in this process).
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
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

struct Device : mock::Device {
  device_api api = device_api::d3d11;
  device_api get_api() const override { return api; }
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
}

// Default memory with a CPU access flag (D3D11.3): made where the device shares its memory with the CPU, as WARP does.
void Direct3D11DefaultMemory() {
  ComPtr<ID3D11Device> native;
  Require(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0u, nullptr, 0u, D3D11_SDK_VERSION, &native, nullptr, nullptr), "D3D11 device");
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
        .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        .CPUAccessFlags = access,
    };
    ComPtr<ID3D11Texture2D> flat;
    Require(native->CreateTexture2D(&flat_desc, nullptr, &flat), "D3D11 mappable 2D texture");
    CheckReadable((name + "2D").c_str(), reads, resource_type::texture_2d, memory_heap::custom, resource_usage::shader_resource,
                  resource_flags::none, reinterpret_cast<uintptr_t>(flat.Get()));
    const D3D11_TEXTURE3D_DESC volume_desc = {
        .Width = 64u,
        .Height = 48u,
        .Depth = 4u,
        .MipLevels = 1u,
        .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
        .BindFlags = D3D11_BIND_SHADER_RESOURCE,
        .CPUAccessFlags = access,
    };
    ComPtr<ID3D11Texture3D> volume;
    Require(native->CreateTexture3D(&volume_desc, nullptr, &volume), "D3D11 mappable 3D texture");
    CheckReadable((name + "3D").c_str(), reads, resource_type::texture_3d, memory_heap::custom, resource_usage::shader_resource,
                  resource_flags::none, reinterpret_cast<uintptr_t>(volume.Get()));
  }
}

void Direct3D12CustomHeaps() {
  ComPtr<IDXGIFactory4> factory;
  Require(CreateDXGIFactory2(0u, IID_PPV_ARGS(&factory)), "DXGI factory");
  ComPtr<IDXGIAdapter> warp;
  Require(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)), "WARP adapter");
  ComPtr<ID3D12Device> native;
  Require(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&native)), "D3D12 device");
  device.api = device_api::d3d12;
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
    const D3D12_RESOURCE_DESC desc = {
        .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
        .Width = 64u,
        .Height = 48u,
        .DepthOrArraySize = 1u,
        .MipLevels = 1u,
        .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
        .SampleDesc = {.Count = 1u},
    };
    ComPtr<ID3D12Resource> texture;
    Require(native->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&texture)), label);
    CheckReadable(label, expected, resource_type::texture_2d, memory_heap::custom, resource_usage::copy_dest, resource_flags::none,
                  reinterpret_cast<uintptr_t>(texture.Get()));
  }
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  try {
    resource::upgrade::Use(DLL_PROCESS_ATTACH);
    Descriptions();
    Direct3D11DefaultMemory();
    Direct3D12CustomHeaps();
    std::printf("%s (%d failed)\n", failures == 0 ? "All passed" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
  } catch (const std::exception& error) {
    std::printf("FAILED: %s\n", error.what());
    return 2;
  }
}
