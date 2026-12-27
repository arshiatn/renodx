// The application's copies between an upgraded texture and one of its own 8-bit, 10-bit or R11G11B10 ones on D3D11: out
// of the upgraded one (a screenshot or thumbnail read on the CPU) and into it from a texture the CPU reads or writes.
// utils' own handlers run as ReShade calls them (a false answer: the application's copy runs) on the graphics card
// (tw_device.hpp), without ReShade. Each read-back is held against the same picture drawn on the same device into a
// texture of the original format and read back without utils, each copy into an upgraded texture against what a view of
// the application's own texture shows after the same copy: no check needs a second device. Also: in-place rules leave a
// CPU-readable texture's format alone (W20), the application's resolve of an upgraded multisampled texture into one of
// its own formats leaves what its own resolve would (W21), a multisampled texture gets its clone by a rule that adds unordered
// access (W22), and utils::state's snapshot keeps what was bound alive (S1).
// Exit code 0 when every check holds.

#include <windows.h>

#include <d3d11.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "src/utils/resource_upgrade.hpp"
#include "src/utils/state.hpp"
#include "test/tw_device.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

static std::vector<std::string> warnings;
static std::vector<void*> present_callbacks;

// The ReShade exports the utilities call (no ReShade in this process).
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  std::printf("  log: %s\n", message);
  if (level == static_cast<int>(reshade::log::level::warning)) {
    warnings.emplace_back(message);
  }
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event event, void* callback) {
  if (event == reshade::addon_event::present) {
    present_callbacks.push_back(callback);
  }
}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event event, void* callback) { ReShadeRegisterEvent(event, callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace {

namespace resource = renodx::utils::resource;
using Microsoft::WRL::ComPtr;

constexpr UINT WIDTH = 64u;
constexpr UINT HEIGHT = 48u;
constexpr uint8_t SENTINEL = 0xCD;
// The region copy: this box of the source, its corner at this texel of the destination.
constexpr D3D11_BOX REGION = {.left = 32u, .top = 4u, .front = 0u, .right = 64u, .bottom = 36u, .back = 1u};
constexpr UINT REGION_X = 20u;
constexpr UINT REGION_Y = 10u;

constexpr char SHADERS[] = R"(
float4 FullScreen(uint id : SV_VertexID) : SV_POSITION {
  return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1);
}
// Below 0, inside and above 1.
float4 Picture(float4 position : SV_POSITION) : SV_TARGET {
  float2 uv = position.xy / float2(64, 48);
  return float4(uv.x * 1.6 - 0.3, uv.y * 1.3 - 0.1, uv.x * uv.y * 2, 1 - uv.x);
}
Texture2D<float4> source : register(t0);
float4 Texel(float4 position : SV_POSITION) : SV_TARGET { return source.Load(int3(position.xy, 0)); }
// A triangle across the picture, above 1: its edges cut pixels between their samples.
float4 Wedge(uint id : SV_VertexID) : SV_POSITION {
  const float2 corners[3] = {float2(-0.9, -0.8), float2(0.3, 0.95), float2(0.95, -0.6)};
  return float4(corners[id], 0, 1);
}
float4 Bright(float4 position : SV_POSITION) : SV_TARGET { return float4(4, 3, 2, 1); }
// Only bound, never drawn with.
float4 Vertex(uint id : SV_VertexID) : SV_POSITION { return id; }
float4 Pixel() : SV_TARGET { return 1; }
struct Point { float4 position : SV_POSITION; };
struct Patch { float edges[3] : SV_TessFactor; float inside : SV_InsideTessFactor; };
Patch Constants(InputPatch<Point, 3> points) { Patch patch = (Patch)1; return patch; }
[domain("tri")] [partitioning("integer")] [outputtopology("triangle_cw")] [outputcontrolpoints(3)] [patchconstantfunc("Constants")]
Point Hull(InputPatch<Point, 3> points, uint id : SV_OutputControlPointID) { return points[id]; }
[domain("tri")]
Point Domain(Patch patch, float3 weights : SV_DomainLocation, const OutputPatch<Point, 3> points) { return points[0]; }
[maxvertexcount(3)]
void Geometry(triangle Point input[3], inout TriangleStream<Point> output) { output.Append(input[0]); }
)";

void Require(HRESULT result, const char* what) {
  if (FAILED(result)) throw std::runtime_error(what);
}

// The heap ReShade reports for a D3D11 texture (d3d11_impl_type_convert.cpp, convert_d3d_usage_to_memory_heap; no
// dynamic texture here).
reshade::api::memory_heap Heap(const D3D11_TEXTURE2D_DESC& desc) {
  if (desc.Usage == D3D11_USAGE_STAGING) {
    return (desc.CPUAccessFlags == D3D11_CPU_ACCESS_READ) ? reshade::api::memory_heap::gpu_to_cpu : reshade::api::memory_heap::cpu_only;
  }
  return (desc.CPUAccessFlags != 0u) ? reshade::api::memory_heap::custom : reshade::api::memory_heap::gpu_only;
}

// A texture's description as ReShade's D3D11 device reads it (its own levels: never the 0 of a full chain's creation).
reshade::api::resource_desc Desc(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  return {
      desc.Width, desc.Height, static_cast<uint16_t>(desc.ArraySize), static_cast<uint16_t>(desc.MipLevels),
      static_cast<reshade::api::format>(desc.Format), static_cast<uint16_t>(desc.SampleDesc.Count),
      Heap(desc), reshade::api::resource_usage::copy_source | reshade::api::resource_usage::copy_dest};
}

struct Device : mock::Device {
  std::map<std::array<uint8_t, 16>, uint64_t> private_data;
  // What create_resource made: the clones.
  std::vector<ComPtr<ID3D11Texture2D>> created;

  static std::array<uint8_t, 16> Key(const uint8_t guid[16]) {
    std::array<uint8_t, 16> key = {};
    std::copy_n(guid, key.size(), key.begin());
    return key;
  }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override {
    const auto it = private_data.find(Key(guid));
    *data = (it == private_data.end() ? 0u : it->second);
  }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { private_data[Key(guid)] = data; }
  reshade::api::resource_desc get_resource_desc(reshade::api::resource resource) const override {
    return Desc(reinterpret_cast<ID3D11Texture2D*>(resource.handle));
  }
  bool create_resource(
      const reshade::api::resource_desc& desc, const reshade::api::subresource_data*, reshade::api::resource_usage,
      reshade::api::resource* out_resource, void**) override {
    const bool gpu_only = (desc.heap == reshade::api::memory_heap::gpu_only);
    const D3D11_TEXTURE2D_DESC native_desc = {
        .Width = desc.texture.width,
        .Height = desc.texture.height,
        .MipLevels = desc.texture.levels,
        .ArraySize = desc.texture.depth_or_layers,
        .Format = static_cast<DXGI_FORMAT>(desc.texture.format),
        .SampleDesc = {.Count = desc.texture.samples},
        .Usage = gpu_only ? D3D11_USAGE_DEFAULT : D3D11_USAGE_STAGING,
        .BindFlags = gpu_only ? static_cast<UINT>(D3D11_BIND_RENDER_TARGET)
                                    | ((desc.usage & reshade::api::resource_usage::unordered_access) != 0 ? static_cast<UINT>(D3D11_BIND_UNORDERED_ACCESS) : 0u)
                              : 0u,
        .CPUAccessFlags = gpu_only ? 0u : static_cast<UINT>(D3D11_CPU_ACCESS_READ),
    };
    Require(native->CreateTexture2D(&native_desc, nullptr, &created.emplace_back()), "create_resource");
    *out_resource = {reinterpret_cast<uintptr_t>(created.back().Get())};
    return true;
  }
};

// The two copies as ReShade's D3D11 command list does them, their sources kept.
struct CommandList : mock::CommandList {
  std::vector<uint64_t> copy_sources;
  std::map<std::array<uint8_t, 16>, uint64_t> private_data;

  void get_private_data(const uint8_t guid[16], uint64_t* data) const override {
    const auto it = private_data.find(Device::Key(guid));
    *data = (it == private_data.end() ? 0u : it->second);
  }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { private_data[Device::Key(guid)] = data; }

  void copy_resource(reshade::api::resource source, reshade::api::resource dest) override {
    copy_sources.push_back(source.handle);
    native->CopyResource(reinterpret_cast<ID3D11Resource*>(dest.handle), reinterpret_cast<ID3D11Resource*>(source.handle));
  }
  void copy_texture_region(
      reshade::api::resource source, uint32_t source_subresource, const reshade::api::subresource_box* source_box,
      reshade::api::resource dest, uint32_t dest_subresource, const reshade::api::subresource_box* dest_box,
      reshade::api::filter_mode) override {
    copy_sources.push_back(source.handle);
    native->CopySubresourceRegion(
        reinterpret_cast<ID3D11Resource*>(dest.handle), dest_subresource,
        dest_box != nullptr ? dest_box->left : 0u, dest_box != nullptr ? dest_box->top : 0u, dest_box != nullptr ? dest_box->front : 0u,
        reinterpret_cast<ID3D11Resource*>(source.handle), source_subresource, reinterpret_cast<const D3D11_BOX*>(source_box));
  }
  // As ReShade's D3D11 command list resolves: whole subresources, no box or offset.
  void resolve_texture_region(
      reshade::api::resource source, uint32_t source_subresource, const reshade::api::subresource_box*, reshade::api::resource dest,
      uint32_t dest_subresource, uint32_t, uint32_t, uint32_t, reshade::api::format format) override {
    copy_sources.push_back(source.handle);
    native->ResolveSubresource(
        reinterpret_cast<ID3D11Resource*>(dest.handle), dest_subresource, reinterpret_cast<ID3D11Resource*>(source.handle),
        source_subresource, static_cast<DXGI_FORMAT>(format));
  }
};

struct Test {
  Device device;
  CommandList commands;
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> picture;
  ComPtr<ID3D11PixelShader> texel;
  // The pixel shader's unordered access view slots of the feature level.
  UINT unordered_slots = 0u;
  int failures = 0;
  // --debug-layer: the D3D11 debug layer's queue, and the messages it held so far.
  ComPtr<ID3D11InfoQueue> info_queue;
  UINT64 debug_messages = 0u;

  void Check(bool holds, const std::string& label) {
    std::printf("%s %s\n", holds ? "PASS" : "FAIL", label.c_str());
    failures += holds ? 0 : 1;
  }

  // Prints and counts the debug layer's messages since the last call, under the section they came from.
  void DebugMessages(const char* section) {
    if (info_queue == nullptr) return;
    const UINT64 count = info_queue->GetNumStoredMessagesAllowedByRetrievalFilter();
    for (UINT64 index = 0u; index < count; ++index) {
      SIZE_T size = 0u;
      info_queue->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
      info_queue->GetMessage(index, message, &size);
      std::printf("DEBUG %s: severity %d, id %d: %s\n", section, static_cast<int>(message->Severity), static_cast<int>(message->ID), message->pDescription);
    }
    std::printf("DEBUG COUNT %s: %llu messages, %llu discarded\n", section, count, info_queue->GetNumMessagesDiscardedByMessageCountLimit());
    info_queue->ClearStoredMessages();
    debug_messages += count;
  }

  static ComPtr<ID3DBlob> Compile(const char* entry, const char* target) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    const HRESULT result = D3DCompile(SHADERS, sizeof(SHADERS) - 1u, nullptr, nullptr, nullptr, entry, target, 0u, 0u, &code, &errors);
    if (FAILED(result)) throw std::runtime_error(errors == nullptr ? entry : static_cast<const char*>(errors->GetBufferPointer()));
    return code;
  }

  Test(D3D_FEATURE_LEVEL feature_level, bool debug_layer) {
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | (debug_layer ? D3D11_CREATE_DEVICE_DEBUG : 0u);
    Require(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, &feature_level, 1u, D3D11_SDK_VERSION, &device.native, nullptr, &commands.native), "device");
    commands.owner = &device;
    if (debug_layer) {
      Require(device.native.As(&info_queue), "debug layer queue");
      info_queue->SetMessageCountLimit(static_cast<UINT64>(-1));
    }
    if (feature_level >= D3D_FEATURE_LEVEL_11_1) {
      unordered_slots = 64u;
    } else if (feature_level == D3D_FEATURE_LEVEL_11_0) {
      unordered_slots = 8u;
    }
    const auto vertex_code = Compile("FullScreen", "vs_4_0");
    Require(device.native->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &full_screen), "vertex shader");
    const auto pixel_code = Compile("Picture", "ps_4_0");
    Require(device.native->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, &picture), "pixel shader");
    const auto texel_code = Compile("Texel", "ps_4_0");
    Require(device.native->CreatePixelShader(texel_code->GetBufferPointer(), texel_code->GetBufferSize(), nullptr, &texel), "texel shader");
  }

  ComPtr<ID3D11Texture2D> Texture(DXGI_FORMAT format, UINT bind_flags, UINT levels = 1u, UINT layers = 1u, UINT samples = 1u) {
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = WIDTH,
        .Height = HEIGHT,
        .MipLevels = levels,
        .ArraySize = layers,
        .Format = format,
        .SampleDesc = {.Count = samples},
        .BindFlags = bind_flags,
    };
    ComPtr<ID3D11Texture2D> texture;
    Require(device.native->CreateTexture2D(&desc, nullptr, &texture), "texture");
    return texture;
  }

  static UINT TexelBytes(DXGI_FORMAT format) { return (format == DXGI_FORMAT_R16G16B16A16_FLOAT) ? 8u : 4u; }

  // A CPU-readable texture, every byte SENTINEL.
  ComPtr<ID3D11Texture2D> Staging(DXGI_FORMAT format, UINT levels = 1u, UINT access = D3D11_CPU_ACCESS_READ) {
    const D3D11_TEXTURE2D_DESC desc = {
        .Width = WIDTH,
        .Height = HEIGHT,
        .MipLevels = levels,
        .ArraySize = 1u,
        .Format = format,
        .SampleDesc = {.Count = 1u},
        .Usage = D3D11_USAGE_STAGING,
        .CPUAccessFlags = access,
    };
    const UINT row_bytes = WIDTH * TexelBytes(format);
    const std::vector<uint8_t> bytes(size_t{row_bytes} * HEIGHT, SENTINEL);
    const std::vector<D3D11_SUBRESOURCE_DATA> data(levels, {.pSysMem = bytes.data(), .SysMemPitch = row_bytes});
    ComPtr<ID3D11Texture2D> texture;
    Require(device.native->CreateTexture2D(&desc, data.data(), &texture), "staging texture");
    return texture;
  }

  ComPtr<ID3D11RenderTargetView> TargetView(ID3D11Texture2D* texture, DXGI_FORMAT format) {
    const CD3D11_RENDER_TARGET_VIEW_DESC desc(D3D11_RTV_DIMENSION_TEXTURE2D, format);
    ComPtr<ID3D11RenderTargetView> view;
    Require(device.native->CreateRenderTargetView(texture, &desc, &view), "render target view");
    return view;
  }

  // The picture, or with `source` its texels.
  void DrawPicture(ID3D11Texture2D* texture, DXGI_FORMAT view_format, ID3D11ShaderResourceView* source = nullptr) {
    auto* context = commands.native.Get();
    context->ClearState();
    const auto view = TargetView(texture, view_format);
    context->OMSetRenderTargets(1u, view.GetAddressOf(), nullptr);
    const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
    context->RSSetViewports(1u, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(full_screen.Get(), nullptr, 0u);
    context->PSSetShader((source != nullptr ? texel : picture).Get(), nullptr, 0u);
    context->PSSetShaderResources(0u, 1u, &source);
    context->Draw(3u, 0u);
    context->ClearState();
  }

  // Tight rows of a staging texture.
  std::vector<uint8_t> Read(ID3D11Texture2D* staging) {
    D3D11_TEXTURE2D_DESC desc = {};
    staging->GetDesc(&desc);
    const size_t row_bytes = size_t{WIDTH} * TexelBytes(desc.Format);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(commands.native->Map(staging, 0u, D3D11_MAP_READ, 0u, &mapped), "Map");
    std::vector<uint8_t> bytes(row_bytes * HEIGHT);
    for (UINT y = 0u; y < HEIGHT; ++y) {
      std::memcpy(&bytes[y * row_bytes], static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, row_bytes);
    }
    commands.native->Unmap(staging, 0u);
    return bytes;
  }

  // The four halves of every texel of an RGBA16F texture.
  std::vector<uint16_t> Halves(ID3D11Texture2D* texture) {
    const auto staging = Staging(DXGI_FORMAT_R16G16B16A16_FLOAT);
    commands.native->CopyResource(staging.Get(), texture);
    const auto bytes = Read(staging.Get());
    std::vector<uint16_t> halves(bytes.size() / sizeof(uint16_t));
    std::memcpy(halves.data(), bytes.data(), bytes.size());
    return halves;
  }

  // What a shader reads of the application's own texture through a view of view_format.
  std::vector<uint16_t> Shown(ID3D11Texture2D* texture, DXGI_FORMAT view_format) {
    const CD3D11_SHADER_RESOURCE_VIEW_DESC desc(D3D11_SRV_DIMENSION_TEXTURE2D, view_format);
    ComPtr<ID3D11ShaderResourceView> view;
    Require(device.native->CreateShaderResourceView(texture, &desc, &view), "shader view");
    const auto target = Texture(DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET);
    DrawPicture(target.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT, view.Get());
    return Halves(target.Get());
  }

  static reshade::api::resource Handle(ID3D11Texture2D* texture) { return {reinterpret_cast<uintptr_t>(texture)}; }

  // utils' record of a texture: plain, with an enabled clone, or upgraded in place from original_format. A back buffer
  // (is_swap_chain) has no original format on record.
  void Track(
      ID3D11Texture2D* texture, ID3D11Texture2D* clone = nullptr, DXGI_FORMAT original_format = DXGI_FORMAT_UNKNOWN,
      bool is_swap_chain = false) {
    resource::UpsertResourceInfo(Handle(texture), [&](resource::ResourceInfo* info, bool) {
      *info = {.device = &device, .desc = Desc(texture), .resource = Handle(texture), .is_swap_chain = is_swap_chain};
      if (clone != nullptr) {
        info->clone_desc = Desc(clone);
        info->clone = Handle(clone);
        info->clone_enabled = true;
      }
      if (original_format != DXGI_FORMAT_UNKNOWN) {
        info->fallback_desc = info->desc;
        info->fallback_desc.texture.format = static_cast<reshade::api::format>(original_format);
        info->upgraded = true;
      }
    });
  }

  // The application's view of a tracked texture, as ReShade and utils record it. The handle is made up: no draw uses it.
  void TrackView(
      ID3D11Texture2D* texture, DXGI_FORMAT format, reshade::api::resource_usage usage = reshade::api::resource_usage::render_target) {
    static uint64_t next_handle = 0x1000u;
    reshade::api::resource_view_desc desc(static_cast<reshade::api::format>(format));
    resource::upgrade::OnCreateResourceView(&device, Handle(texture), usage, desc);
    resource::OnInitResourceView(&device, Handle(texture), usage, desc, {next_handle++});
  }

  // The end of the application's frame.
  void Present() {
    mock::Swapchain swapchain;
    swapchain.owner = &device;
    for (auto* callback : present_callbacks) {
      reinterpret_cast<reshade::addon_event_traits<reshade::addon_event::present>::decl>(callback)(
          nullptr, &swapchain, nullptr, nullptr, 0u, nullptr);
    }
  }

  // The device's references, deferred releases done.
  ULONG References() {
    commands.native->ClearState();
    commands.native->Flush();
    device.native->AddRef();
    return device.native->Release();
  }

  // The application's CopyResource, as ReShade runs it; utils' answer.
  bool Copy(ID3D11Texture2D* source, ID3D11Texture2D* dest) {
    commands.copy_sources.clear();
    const bool handled = resource::upgrade::OnCopyResource(&commands, Handle(source), Handle(dest));
    if (!handled) {
      commands.native->CopyResource(dest, source);
    }
    return handled;
  }

  // The application's CopySubresourceRegion of a box to REGION_X, REGION_Y.
  bool CopyRegion(ID3D11Texture2D* source, ID3D11Texture2D* dest, UINT source_subresource = 0u, const D3D11_BOX& box = REGION) {
    commands.copy_sources.clear();
    const reshade::api::subresource_box dest_box = {
        REGION_X, REGION_Y, 0u,
        REGION_X + box.right - box.left, REGION_Y + box.bottom - box.top, 1u};
    const bool handled = resource::upgrade::OnCopyTextureRegion(
        &commands, Handle(source), source_subresource, reinterpret_cast<const reshade::api::subresource_box*>(&box),
        Handle(dest), 0u, &dest_box, reshade::api::filter_mode::min_mag_mip_point);
    if (!handled) {
      commands.native->CopySubresourceRegion(dest, 0u, REGION_X, REGION_Y, 0u, source, source_subresource, &box);
    }
    return handled;
  }

  // r10g10b10a2 and r11g11b10 texels are held on their channels' codes.
  void CheckBytes(
      const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected, const std::string& label,
      DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM) {
    const bool ten_bit = (format == DXGI_FORMAT_R10G10B10A2_UNORM);
    const bool is_float = (format == DXGI_FORMAT_R11G11B10_FLOAT);
    const auto codes = [&](const std::vector<uint8_t>& bytes) {
      std::vector<int> values(bytes.begin(), bytes.end());
      if (!ten_bit && !is_float) return values;
      const std::array<uint32_t, 4> bits = (ten_bit ? std::array{10u, 10u, 10u, 2u} : std::array{11u, 11u, 10u, 0u});
      for (size_t i = 0u; i < bytes.size(); i += 4u) {
        uint32_t texel = 0u;
        std::memcpy(&texel, &bytes[i], sizeof(texel));
        for (size_t channel = 0u; channel < bits.size(); ++channel) {
          values[i + channel] = static_cast<int>(texel & ((1u << bits[channel]) - 1u));
          texel >>= bits[channel];
        }
      }
      return values;
    };
    const auto actual_codes = codes(actual);
    const auto expected_codes = codes(expected);
    int worst = 0;
    size_t off = 0u;
    for (size_t i = 0u; i < actual_codes.size(); ++i) {
      const int difference = std::abs(actual_codes[i] - expected_codes[i]);
      worst = (std::max)(worst, difference);
      off += difference != 0 ? 1u : 0u;
    }
    const int brightest = *std::ranges::max_element(actual_codes);
    // The picture's: above 1, where the UNORM formats end (the code of 1 is 960 in an 11-bit float).
    const bool is_bright = (is_float ? brightest > 960 : brightest == (ten_bit ? 1023 : 255));
    const std::string unit = (ten_bit || is_float ? "code" : "byte");
    Check(is_bright && worst <= 1,
          label + ": brightest " + unit + " " + std::to_string(brightest) + ", worst difference " + std::to_string(worst) + ", "
              + std::to_string(off) + " of " + std::to_string(actual_codes.size()) + " " + unit + "s off");
  }
};

// The state DrawToEightBit changes, as the application reads it.
struct State {
  std::vector<const void*> objects;
  std::vector<uint8_t> values;

  State(ID3D11DeviceContext* context, UINT unordered_slots) {
    const auto object = [this](IUnknown* pointer) {
      objects.push_back(pointer);
      if (pointer != nullptr) {
        pointer->Release();
      }
    };
    const auto value = [this](const auto& data) {
      const auto* bytes = reinterpret_cast<const uint8_t*>(&data);
      values.insert(values.end(), bytes, bytes + sizeof(data));
    };
    ID3D11InputLayout* layout = nullptr;
    context->IAGetInputLayout(&layout);
    object(layout);
    D3D11_PRIMITIVE_TOPOLOGY topology = {};
    context->IAGetPrimitiveTopology(&topology);
    value(topology);
    ID3D11VertexShader* vertex = nullptr;
    context->VSGetShader(&vertex, nullptr, nullptr);
    object(vertex);
    ID3D11HullShader* hull = nullptr;
    context->HSGetShader(&hull, nullptr, nullptr);
    object(hull);
    ID3D11DomainShader* domain = nullptr;
    context->DSGetShader(&domain, nullptr, nullptr);
    object(domain);
    ID3D11GeometryShader* geometry = nullptr;
    context->GSGetShader(&geometry, nullptr, nullptr);
    object(geometry);
    ID3D11PixelShader* pixel = nullptr;
    context->PSGetShader(&pixel, nullptr, nullptr);
    object(pixel);
    std::array<ID3D11ShaderResourceView*, 4> views = {};
    context->PSGetShaderResources(0u, static_cast<UINT>(views.size()), views.data());
    for (auto* view : views) object(view);
    ID3D11Buffer* constants = nullptr;
    // With its D3D11.1 range: first constant and count.
    std::array<UINT, 2> constants_range = {};
    if (ComPtr<ID3D11DeviceContext1> context1; SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&context1)))) {
      context1->PSGetConstantBuffers1(0u, 1u, &constants, &constants_range[0], &constants_range[1]);
    } else {
      context->PSGetConstantBuffers(0u, 1u, &constants);
    }
    object(constants);
    value(constants_range);
    ID3D11RasterizerState* rasterizer = nullptr;
    context->RSGetState(&rasterizer);
    object(rasterizer);
    std::array<D3D11_VIEWPORT, 16> viewports = {};
    auto viewport_count = static_cast<UINT>(viewports.size());
    context->RSGetViewports(&viewport_count, viewports.data());
    value(viewport_count);
    value(viewports);
    ID3D11BlendState* blend = nullptr;
    std::array<FLOAT, 4> blend_factor = {};
    UINT sample_mask = 0u;
    context->OMGetBlendState(&blend, blend_factor.data(), &sample_mask);
    object(blend);
    value(blend_factor);
    value(sample_mask);
    ID3D11DepthStencilState* depth_stencil = nullptr;
    UINT stencil_ref = 0u;
    context->OMGetDepthStencilState(&depth_stencil, &stencil_ref);
    object(depth_stencil);
    value(stencil_ref);
    std::array<ID3D11RenderTargetView*, 1> targets = {};
    ID3D11DepthStencilView* depth_view = nullptr;
    // Below feature level 11_0 the pixel shader has no unordered access views.
    std::vector<ID3D11UnorderedAccessView*> unordered((std::max)(unordered_slots, 1u) - 1u);
    if (unordered.empty()) {
      context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth_view);
    } else {
      context->OMGetRenderTargetsAndUnorderedAccessViews(
          static_cast<UINT>(targets.size()), targets.data(), &depth_view, 1u, static_cast<UINT>(unordered.size()), unordered.data());
    }
    for (auto* target : targets) object(target);
    object(depth_view);
    for (auto* view : unordered) object(view);
  }
};

void Run(Test* test) {
  auto* device = test->device.native.Get();
  auto* context = test->commands.native.Get();
  constexpr UINT TARGET = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
  constexpr DXGI_FORMAT FLOAT16 = DXGI_FORMAT_R16G16B16A16_FLOAT;

  const auto clone = test->Texture(FLOAT16, TARGET);
  test->DrawPicture(clone.Get(), FLOAT16);
  // No shader resource binding, as a render target of the application upgraded in place.
  const auto in_place = test->Texture(FLOAT16, D3D11_BIND_RENDER_TARGET);
  test->DrawPicture(in_place.Get(), FLOAT16);

  struct Case {
    const char* name;
    // A back buffer drawn through a view of another format has a typeless stand-in: D3D11 allows that view on back buffers only.
    DXGI_FORMAT format;
    // The picture is drawn through this one.
    DXGI_FORMAT view_format;
    DXGI_FORMAT dest_format;
    DXGI_FORMAT second_view_format = DXGI_FORMAT_UNKNOWN;
    bool is_swap_chain = false;
  };
  constexpr std::array CASES = {
      Case{"r8g8b8a8_unorm", DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM},
      Case{"r8g8b8a8_unorm_srgb", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB},
      Case{"b8g8r8a8_unorm", DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM},
      Case{"r8g8b8a8_typeless", DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM},
      Case{"r8g8b8a8_typeless, _SRGB view", DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB},
      Case{
          .name = "r8g8b8a8_typeless, mixed views",
          .format = DXGI_FORMAT_R8G8B8A8_TYPELESS,
          .view_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .dest_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .second_view_format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
      },
      Case{"r10g10b10a2_unorm", DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM},
      Case{"r11g11b10_float", DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT},
      Case{
          .name = "back buffer r8g8b8a8_unorm",
          .format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .view_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .dest_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .is_swap_chain = true,
      },
      Case{
          .name = "back buffer b8g8r8a8_unorm",
          .format = DXGI_FORMAT_B8G8R8A8_UNORM,
          .view_format = DXGI_FORMAT_B8G8R8A8_UNORM,
          .dest_format = DXGI_FORMAT_B8G8R8A8_UNORM,
          .is_swap_chain = true,
      },
      Case{
          .name = "back buffer r8g8b8a8, _SRGB view",
          .format = DXGI_FORMAT_R8G8B8A8_TYPELESS,
          .view_format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
          .dest_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .is_swap_chain = true,
      },
      Case{
          .name = "back buffer r10g10b10a2_unorm",
          .format = DXGI_FORMAT_R10G10B10A2_UNORM,
          .view_format = DXGI_FORMAT_R10G10B10A2_UNORM,
          .dest_format = DXGI_FORMAT_R10G10B10A2_UNORM,
          .is_swap_chain = true,
      },
  };
  for (const auto& [name, format, view_format, dest_format, second_view_format, is_swap_chain] : CASES) {
    const std::string label = name;
    const auto track_views = [&](ID3D11Texture2D* texture) {
      test->TrackView(texture, view_format);
      if (second_view_format != DXGI_FORMAT_UNKNOWN) {
        test->TrackView(texture, second_view_format);
      }
    };
    // The application's own texture without utils, read back without utils.
    const auto plain = test->Texture(format, TARGET);
    test->DrawPicture(plain.Get(), view_format);
    const auto plain_copy = test->Staging(dest_format);
    context->CopyResource(plain_copy.Get(), plain.Get());
    const auto expected = test->Read(plain_copy.Get());
    const auto plain_region = test->Staging(dest_format);
    context->CopySubresourceRegion(plain_region.Get(), 0u, REGION_X, REGION_Y, 0u, plain.Get(), 0u, &REGION);
    const auto expected_region = test->Read(plain_region.Get());

    // The application's texture: never drawn (the picture is in the clone).
    const auto original = test->Texture(format, TARGET);
    test->Track(original.Get(), clone.Get(), DXGI_FORMAT_UNKNOWN, is_swap_chain);
    track_views(original.Get());
    const auto copied = test->Staging(dest_format);
    test->Track(copied.Get());
    test->Copy(original.Get(), copied.Get());
    test->CheckBytes(test->Read(copied.Get()), expected, "W1 " + label + " CopyResource", dest_format);

    const auto copied_region = test->Staging(dest_format);
    test->Track(copied_region.Get());
    test->CopyRegion(original.Get(), copied_region.Get());
    test->CheckBytes(test->Read(copied_region.Get()), expected_region, "W2 " + label + " CopySubresourceRegion", dest_format);

    test->Track(in_place.Get(), nullptr, (is_swap_chain ? DXGI_FORMAT_UNKNOWN : format), is_swap_chain);
    track_views(in_place.Get());
    const auto copied_in_place = test->Staging(dest_format);
    test->Track(copied_in_place.Get());
    test->Copy(in_place.Get(), copied_in_place.Get());
    test->CheckBytes(test->Read(copied_in_place.Get()), expected, "W3 " + label + " upgraded in place", dest_format);

    const auto region_in_place = test->Staging(dest_format);
    test->Track(region_in_place.Get());
    test->CopyRegion(in_place.Get(), region_in_place.Get());
    test->CheckBytes(
        test->Read(region_in_place.Get()), expected_region, "W3 " + label + " upgraded in place, CopySubresourceRegion", dest_format);

    const auto copied_deferred = test->Staging(dest_format);
    test->Track(copied_deferred.Get());
    ComPtr<ID3D11DeviceContext> deferred;
    Require(device->CreateDeferredContext(0u, &deferred), "deferred context");
    const ComPtr<ID3D11DeviceContext> immediate = std::exchange(test->commands.native, deferred);
    test->Copy(original.Get(), copied_deferred.Get());
    test->commands.native = immediate;
    ComPtr<ID3D11CommandList> list;
    Require(deferred->FinishCommandList(FALSE, &list), "FinishCommandList");
    context->ExecuteCommandList(list.Get(), FALSE);
    test->CheckBytes(test->Read(copied_deferred.Get()), expected, "W3 " + label + " deferred context", dest_format);
  }

  const auto original = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
  test->Track(original.Get(), clone.Get());
  const auto plain = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
  test->DrawPicture(plain.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
  const auto plain_copy = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
  context->CopyResource(plain_copy.Get(), plain.Get());
  const auto expected = test->Read(plain_copy.Get());
  const auto plain_region = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
  context->CopySubresourceRegion(plain_region.Get(), 0u, REGION_X, REGION_Y, 0u, plain.Get(), 0u, &REGION);
  const auto expected_region = test->Read(plain_region.Get());
  if (test->unordered_slots != 0u) {
    // W9: the source as a compute shader left it.
    const auto written = test->Texture(FLOAT16, TARGET | D3D11_BIND_UNORDERED_ACCESS);
    test->DrawPicture(written.Get(), FLOAT16);
    ComPtr<ID3D11UnorderedAccessView> written_view;
    Require(device->CreateUnorderedAccessView(written.Get(), nullptr, &written_view), "written view");
    context->CSSetUnorderedAccessViews(0u, 1u, written_view.GetAddressOf(), nullptr);
    const auto written_original = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
    test->Track(written_original.Get(), written.Get());
    const auto dest = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Track(dest.Get());
    test->Copy(written_original.Get(), dest.Get());
    test->CheckBytes(test->Read(dest.Get()), expected, "W9 the source bound at a compute shader's u0");
    ComPtr<ID3D11UnorderedAccessView> bound_view;
    context->CSGetUnorderedAccessViews(0u, 1u, &bound_view);
    test->Check(bound_view == written_view, "W9 still bound there after the copy");
    context->ClearState();
  }
  if (test->unordered_slots != 0u) {
    // W4: everything the draw touches bound, the source as the render target.
    const auto vertex_code = Test::Compile("Vertex", "vs_5_0");
    ComPtr<ID3D11VertexShader> vertex;
    Require(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex), "Vertex");
    const auto hull_code = Test::Compile("Hull", "hs_5_0");
    ComPtr<ID3D11HullShader> hull;
    Require(device->CreateHullShader(hull_code->GetBufferPointer(), hull_code->GetBufferSize(), nullptr, &hull), "Hull");
    const auto domain_code = Test::Compile("Domain", "ds_5_0");
    ComPtr<ID3D11DomainShader> domain;
    Require(device->CreateDomainShader(domain_code->GetBufferPointer(), domain_code->GetBufferSize(), nullptr, &domain), "Domain");
    const auto geometry_code = Test::Compile("Geometry", "gs_5_0");
    ComPtr<ID3D11GeometryShader> geometry;
    Require(device->CreateGeometryShader(geometry_code->GetBufferPointer(), geometry_code->GetBufferSize(), nullptr, &geometry), "Geometry");
    const auto pixel_code = Test::Compile("Pixel", "ps_5_0");
    ComPtr<ID3D11PixelShader> pixel;
    Require(device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, &pixel), "Pixel");
    const D3D11_INPUT_ELEMENT_DESC element = {.SemanticName = "SV_VertexID", .Format = DXGI_FORMAT_R32_UINT};
    ComPtr<ID3D11InputLayout> layout;
    Require(device->CreateInputLayout(&element, 0u, vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), &layout), "input layout");
    const auto sampled = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE);
    ComPtr<ID3D11ShaderResourceView> view;
    Require(device->CreateShaderResourceView(sampled.Get(), nullptr, &view), "view");
    const auto depth = test->Texture(DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_BIND_DEPTH_STENCIL);
    ComPtr<ID3D11DepthStencilView> depth_view;
    Require(device->CreateDepthStencilView(depth.Get(), nullptr, &depth_view), "depth view");
    const auto unordered = test->Texture(FLOAT16, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> unordered_view;
    Require(device->CreateUnorderedAccessView(unordered.Get(), nullptr, &unordered_view), "unordered view");
    const auto last_unordered = test->Texture(FLOAT16, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> last_unordered_view;
    Require(device->CreateUnorderedAccessView(last_unordered.Get(), nullptr, &last_unordered_view), "last unordered view");
    std::vector<ID3D11UnorderedAccessView*> unordered_views(test->unordered_slots - 1u);
    unordered_views.front() = unordered_view.Get();
    unordered_views.back() = last_unordered_view.Get();
    const auto target_view = test->TargetView(clone.Get(), FLOAT16);
    CD3D11_RASTERIZER_DESC rasterizer_desc(D3D11_DEFAULT);
    rasterizer_desc.ScissorEnable = TRUE;
    rasterizer_desc.CullMode = D3D11_CULL_FRONT;
    ComPtr<ID3D11RasterizerState> rasterizer;
    Require(device->CreateRasterizerState(&rasterizer_desc, &rasterizer), "rasterizer state");
    CD3D11_BLEND_DESC blend_desc(D3D11_DEFAULT);
    blend_desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED;
    ComPtr<ID3D11BlendState> blend;
    Require(device->CreateBlendState(&blend_desc, &blend), "blend state");
    CD3D11_DEPTH_STENCIL_DESC depth_desc(D3D11_DEFAULT);
    depth_desc.DepthFunc = D3D11_COMPARISON_NEVER;
    ComPtr<ID3D11DepthStencilState> depth_state;
    Require(device->CreateDepthStencilState(&depth_desc, &depth_state), "depth-stencil state");

    context->OMSetRenderTargetsAndUnorderedAccessViews(
        1u, target_view.GetAddressOf(), depth_view.Get(), 1u, static_cast<UINT>(unordered_views.size()), unordered_views.data(), nullptr);
    const std::array<FLOAT, 4> blend_factor = {0.1f, 0.2f, 0.3f, 0.4f};
    context->OMSetBlendState(blend.Get(), blend_factor.data(), 0x5u);
    context->OMSetDepthStencilState(depth_state.Get(), 7u);
    context->RSSetState(rasterizer.Get());
    const std::array<D3D11_VIEWPORT, 2> viewports = {{{1.f, 2.f, 3.f, 4.f, 0.f, 1.f}, {5.f, 6.f, 7.f, 8.f, 0.f, 0.5f}}};
    context->RSSetViewports(static_cast<UINT>(viewports.size()), viewports.data());
    context->IASetInputLayout(layout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
    context->VSSetShader(vertex.Get(), nullptr, 0u);
    context->HSSetShader(hull.Get(), nullptr, 0u);
    context->DSSetShader(domain.Get(), nullptr, 0u);
    context->GSSetShader(geometry.Get(), nullptr, 0u);
    context->PSSetShader(pixel.Get(), nullptr, 0u);
    context->PSSetShaderResources(0u, 1u, view.GetAddressOf());

    const auto dest = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Track(dest.Get());
    const State before(context, test->unordered_slots);
    test->Copy(original.Get(), dest.Get());
    const State after(context, test->unordered_slots);
    const auto bound = std::ranges::count_if(before.objects, [](const void* object) { return object != nullptr; });
    std::string changed;
    for (size_t i = 0u; i < before.objects.size(); ++i) {
      if (before.objects[i] != after.objects[i]) {
        changed += " object " + std::to_string(i);
      }
    }
    if (before.values != after.values) {
      changed += " values";
    }
    test->Check(changed.empty() && bound == 14,
                "W4 state kept: " + std::to_string(bound) + " objects bound, changed by the copy:" + (changed.empty() ? " none" : changed));
    context->ClearState();
    test->CheckBytes(test->Read(dest.Get()), expected, "W4 the picture under that state");
  }

  const std::vector<uint8_t> untouched(size_t{WIDTH} * HEIGHT * 4u, SENTINEL);
  {
    const auto source = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
    test->Track(source.Get());
    const auto dest = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Track(dest.Get());
    const std::vector<uint64_t> plain_source = {Test::Handle(source.Get()).handle};
    test->Check(test->Copy(source.Get(), dest.Get()) && test->commands.copy_sources == plain_source, "W5 CopyResource: the plain copy");
    test->Check(test->CopyRegion(source.Get(), dest.Get()) && test->commands.copy_sources == plain_source, "W5 CopySubresourceRegion: the plain copy");
  }
  {
    const auto own_float = test->Texture(FLOAT16, TARGET);
    test->DrawPicture(own_float.Get(), FLOAT16);
    test->Track(own_float.Get());
    const auto dest = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Track(dest.Get());
    test->Check(test->Copy(own_float.Get(), dest.Get()) && test->commands.copy_sources.empty(), "W6 the application's own float texture, CopyResource: no copy");
    test->Check(!test->CopyRegion(own_float.Get(), dest.Get()) && test->commands.copy_sources.empty(), "W6 CopySubresourceRegion: left to the application");
    test->Check(test->Read(dest.Get()) == untouched, "W6 the destination untouched");
  }
  {
    const auto dest = test->Staging(DXGI_FORMAT_R10G10B10A2_UNORM);
    test->Track(dest.Get());
    test->Check(test->Copy(original.Get(), dest.Get()) && test->commands.copy_sources.empty(), "W7 an 8-bit original into r10g10b10a2, CopyResource: no copy");
    test->Check(!test->CopyRegion(original.Get(), dest.Get()) && test->commands.copy_sources.empty(), "W7 CopySubresourceRegion: left to the application");
    test->Check(test->Read(dest.Get()) == untouched, "W7 the destination untouched");
  }
  {
    const auto chain = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, 2u);
    const auto chain_clone = test->Texture(FLOAT16, TARGET, 2u);
    test->DrawPicture(chain_clone.Get(), FLOAT16);
    test->Track(chain.Get(), chain_clone.Get());
    const auto dest = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM, 2u);
    test->Track(dest.Get());
    test->Check(test->Copy(chain.Get(), dest.Get()) && test->commands.copy_sources.empty(), "W8 two mips, CopyResource: no copy");
    test->Check(test->Read(dest.Get()) == untouched, "W8 the destination untouched");

    const auto region = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Track(region.Get());
    test->CopyRegion(chain.Get(), region.Get());
    test->CheckBytes(test->Read(region.Get()), expected_region, "W14 two mips, CopySubresourceRegion of the first");
    constexpr D3D11_BOX SECOND_MIP = {.left = 0u, .top = 0u, .front = 0u, .right = 8u, .bottom = 8u, .back = 1u};
    test->Check(!test->CopyRegion(chain.Get(), region.Get(), 1u, SECOND_MIP) && test->commands.copy_sources.empty(),
                "W14 CopySubresourceRegion of the second: left to the application");
  }

  const auto dest = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
  test->Track(dest.Get());
  {
    // W15: what the draw keeps between copies. The textures of the copies above go first.
    test->Present();
    test->Present();
    const ULONG references = test->References();
    test->Copy(original.Get(), dest.Get());
    const auto drawn_handles = test->commands.copy_sources;
    ComPtr<ID3D11Texture2D> drawn = (drawn_handles.empty() ? nullptr : reinterpret_cast<ID3D11Texture2D*>(drawn_handles[0]));
    test->Present();
    test->Copy(original.Get(), dest.Get());
    test->Check(drawn != nullptr && test->commands.copy_sources == drawn_handles, "W15 kept while every frame copies");
    test->Present();
    test->Present();
    const ULONG held = drawn.Reset();
    const ULONG references_after = test->References();
    test->Check(!drawn_handles.empty() && held == 0u && references_after == references,
                "W15 let go after a present without a copy: " + std::to_string(held) + " references to the texture, device references "
                    + std::to_string(references) + " before, " + std::to_string(references_after) + " after");
  }
  {
    // W16: each refused kind and a failed step, once a kind a device (the flags reset between them).
    auto* data = renodx::utils::data::Get<resource::upgrade::EightBitCopyData>(&test->device);
    const auto check_warning = [&](ID3D11Texture2D* source, ID3D11Texture2D* refused_dest, const std::vector<std::string_view>& reasons) {
      data->to_eight_bit.logged_refusals = 0u;
      warnings.clear();
      test->Copy(source, refused_dest);
      test->Copy(source, refused_dest);
      const bool named = warnings.size() == 1u && warnings[0].find("DrawToEightBit(failed: ") != std::string::npos
                         && std::ranges::all_of(reasons, [](std::string_view reason) { return warnings[0].find(reason) != std::string::npos; });
      test->Check(named, "W16 " + std::string(reasons[0]) + ": " + std::to_string(warnings.size()) + " warnings for two copies"
                             + (warnings.empty() ? "" : ": " + warnings[0]));
    };
    const auto refuse = [&](UINT levels, UINT layers, UINT samples, std::string_view reason) {
      const auto source = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, levels, layers, samples);
      const auto source_clone = test->Texture(FLOAT16, TARGET, levels, layers, samples);
      test->Track(source.Get(), source_clone.Get());
      const auto refused_dest = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, levels, layers, samples);
      test->Track(refused_dest.Get());
      check_warning(source.Get(), refused_dest.Get(), {reason});
      test->Check(!resource::upgrade::IsDrawnToEightBit(&test->device, Test::Handle(source.Get()), Test::Handle(refused_dest.Get())),
                  "W17 no mark for a refused copy");
    };
    refuse(1u, 2u, 1u, "array");
    refuse(1u, 1u, 4u, "multisampled");
    refuse(2u, 1u, 1u, "mip");
    const auto chain = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, 2u);
    const auto chain_clone = test->Texture(FLOAT16, TARGET, 2u);
    test->Track(chain.Get(), chain_clone.Get());
    warnings.clear();
    test->Copy(chain.Get(), dest.Get());
    test->Check(warnings.empty(), "W16 no second warning on the device for the same kind");
    // Another kind after it: its own warning, once.
    const auto array = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, 1u, 2u);
    const auto array_clone = test->Texture(FLOAT16, TARGET, 1u, 2u);
    test->Track(array.Get(), array_clone.Get());
    const auto array_dest = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, 1u, 2u);
    test->Track(array_dest.Get());
    test->Copy(array.Get(), array_dest.Get());
    test->Copy(array.Get(), array_dest.Get());
    test->Check(warnings.size() == 1u && warnings[0].find("DrawToEightBit(failed: a texture array") != std::string::npos,
                "W16 another kind after it: " + std::to_string(warnings.size()) + " warnings for two copies"
                    + (warnings.empty() ? "" : ": " + warnings[0]));
    const auto without_size = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
    test->Track(without_size.Get(), clone.Get());
    resource::UpdateResourceInfo(Test::Handle(without_size.Get()), [](resource::ResourceInfo* info) { info->clone_desc.texture.width = 0u; });
    check_warning(without_size.Get(), dest.Get(), {"CreateTexture2D", "0x80070057"});
  }
  {
    // W17: the mark of a one-frame trace.
    const auto marked = [&](ID3D11Texture2D* source) {
      return resource::upgrade::IsDrawnToEightBit(&test->device, Test::Handle(source), Test::Handle(dest.Get()));
    };
    test->Copy(original.Get(), dest.Get());
    test->Check(marked(original.Get()), "W17 CopyResource marked");
    test->Present();
    test->Check(!marked(original.Get()), "W17 no mark after the present");
    test->CopyRegion(original.Get(), dest.Get());
    test->Check(marked(original.Get()), "W17 CopySubresourceRegion marked");
    test->Track(plain.Get());
    test->Copy(plain.Get(), dest.Get());
    test->Check(!marked(plain.Get()), "W17 no mark for a plain copy");
  }
  {
    // W18: a CPU-readable texture never gets a clone, whatever asks for one; CONTROL: a GPU texture gets it.
    auto* data = renodx::utils::data::Get<resource::upgrade::DeviceData>(&test->device);
    data->upgrade_infos = {{
        .old_format = reshade::api::format::r8g8b8a8_unorm,
        .new_format = reshade::api::format::r16g16b16a16_float,
        .ignore_size = true,
        .use_resource_view_cloning = true,
        .resource_tag = 7.f,
    }};
    data->upgrade_counts = std::vector<std::atomic<uint32_t>>(1u);
    data->upgrade_completed = std::vector<std::atomic<bool>>(1u);
    auto* shared_data = resource::upgrade::shared.data;
    const auto flags = std::pair(shared_data->use_resource_cloning, shared_data->use_auto_cloning);
    shared_data->use_resource_cloning = true;
    // The rule, as the application's creation of the texture reaches it.
    const auto track_with_rule = [&](ID3D11Texture2D* texture) {
      test->Track(texture);
      bool marked = false;
      resource::UpdateResourceInfo(Test::Handle(texture), [&](resource::ResourceInfo* info) {
        resource::upgrade::OnInitResourceInfo(info);
        marked = (info->clone_target != nullptr || info->clone_enabled);
      });
      return marked;
    };
    const auto readable = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Check(!track_with_rule(readable.Get()), "W18 a rule matches a CPU-readable texture: not marked for a clone");
    float resource_tag = -1.f;
    resource::GetResourceInfo(Test::Handle(readable.Get()), [&](const resource::ResourceInfo& info) { resource_tag = info.resource_tag; });
    test->Check(resource_tag == 7.f, "W18 the rule's tag kept");
    test->Copy(original.Get(), readable.Get());
    test->CheckBytes(test->Read(readable.Get()), expected, "W18 a rule matches the destination, CopyResource: the picture read back");
    const auto read_write = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM, 1u, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE);
    test->Check(!track_with_rule(read_write.Get()), "W18 a staging texture the CPU reads and writes: not marked");
    test->Copy(original.Get(), read_write.Get());
    test->CheckBytes(test->Read(read_write.Get()), expected, "W18 a staging texture the CPU reads and writes, CopyResource");
    {
      const D3D11_TEXTURE3D_DESC volume_desc = {
          .Width = 8u,
          .Height = 8u,
          .Depth = 4u,
          .MipLevels = 1u,
          .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .Usage = D3D11_USAGE_STAGING,
          .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
      };
      ComPtr<ID3D11Texture3D> volume;
      Require(device->CreateTexture3D(&volume_desc, nullptr, &volume), "volume");
      resource::ResourceInfo info = {
          .device = &test->device,
          .desc = {
              reshade::api::resource_type::texture_3d, 8u, 8u, uint16_t{4u}, uint16_t{1u}, reshade::api::format::r8g8b8a8_unorm, uint16_t{1u},
              reshade::api::memory_heap::gpu_to_cpu, reshade::api::resource_usage::copy_dest},
          .resource = {reinterpret_cast<uintptr_t>(volume.Get())},
      };
      resource::upgrade::OnInitResourceInfo(&info);
      const bool readable_marked = (info.clone_target != nullptr || info.clone_enabled);
      info.desc.heap = reshade::api::memory_heap::gpu_only;
      resource::upgrade::OnInitResourceInfo(&info);
      test->Check(!readable_marked && info.clone_enabled, "W18 a CPU-readable 3D texture: not marked; CONTROL a GPU one: marked");
    }
    const auto readable_region = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    track_with_rule(readable_region.Get());
    test->CopyRegion(original.Get(), readable_region.Get());
    test->CheckBytes(test->Read(readable_region.Get()), expected_region, "W18 CopySubresourceRegion");
    // A mark an add-on sets itself (the DevKit does).
    const auto activated = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Track(activated.Get());
    resource::UpdateResourceInfo(Test::Handle(activated.Get()), [&](resource::ResourceInfo* info) { info->clone_target = data->upgrade_infos.data(); });
    test->Check(resource::upgrade::GetResourceClone(Test::Handle(activated.Get()), {.allow_create = true, .activate = true}).handle == 0u,
                "W18 GetResourceClone, activated: none");
    test->Copy(original.Get(), activated.Get());
    test->CheckBytes(test->Read(activated.Get()), expected, "W18 the picture after that");
    // Auto cloning: the source upgraded in place, so its format no longer fits the destination's.
    shared_data->use_auto_cloning = true;
    test->Track(in_place.Get(), nullptr, DXGI_FORMAT_R8G8B8A8_UNORM);
    const auto automatic = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Track(automatic.Get());
    test->Copy(in_place.Get(), automatic.Get());
    test->CheckBytes(test->Read(automatic.Get()), expected, "W18 auto cloning, CopyResource");
    const auto automatic_region = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Track(automatic_region.Get());
    test->CopyRegion(in_place.Get(), automatic_region.Get());
    test->CheckBytes(test->Read(automatic_region.Get()), expected_region, "W18 auto cloning, CopySubresourceRegion");
    const auto automatic_source = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    const auto automatic_region_source = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    const auto resolved = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    const auto resolve_source = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    for (auto* texture : {automatic_source.Get(), automatic_region_source.Get(), resolved.Get(), resolve_source.Get()}) {
      test->Track(texture);
    }
    const auto automatic_dest = test->Texture(FLOAT16, D3D11_BIND_RENDER_TARGET);
    test->Track(automatic_dest.Get(), nullptr, DXGI_FORMAT_R8G8B8A8_UNORM);
    test->Copy(automatic_source.Get(), automatic_dest.Get());
    test->CopyRegion(automatic_region_source.Get(), automatic_dest.Get());
#ifdef NDEBUG
    // The resolve's handler for its marks alone: D3D11 resolves nothing to or from a staging texture, and the handler
    // asserts that formats fit.
    for (const auto& [from, to] : {std::pair(automatic_dest.Get(), resolved.Get()), std::pair(resolve_source.Get(), automatic_dest.Get())}) {
      resource::upgrade::OnResolveTextureRegion(
          &test->commands, Test::Handle(from), 0u, nullptr, Test::Handle(to), 0u, 0u, 0u, 0u, reshade::api::format::unknown);
    }
#endif
    std::string automatic_marked;
    for (const auto& [texture, name] : {
             std::pair(automatic.Get(), " copy destination"),
             std::pair(automatic_region.Get(), " region destination"),
             std::pair(resolved.Get(), " resolve destination"),
             std::pair(automatic_source.Get(), " copy source"),
             std::pair(automatic_region_source.Get(), " region source"),
             std::pair(resolve_source.Get(), " resolve source"),
         }) {
      resource::GetResourceInfo(Test::Handle(texture), [&](const resource::ResourceInfo& info) {
        if (info.clone_target != nullptr || info.clone_enabled) {
          automatic_marked += name;
        }
      });
    }
    test->Check(automatic_marked.empty(),
                "W18 auto cloning, CPU-readable textures marked:" + (automatic_marked.empty() ? " none" : automatic_marked));
    shared_data->use_auto_cloning = flags.second;
    const size_t clones = test->device.created.size();
    test->Check(clones == 0u, "W18 no clone made: " + std::to_string(clones));
    const auto gpu_only = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
    const bool marked = track_with_rule(gpu_only.Get());
    test->Copy(original.Get(), gpu_only.Get());
    test->Check(marked && test->device.created.size() == clones + 1u, "W18 CONTROL a GPU texture: marked and cloned");
    shared_data->use_resource_cloning = flags.first;
    data->upgrade_infos.clear();
    data->upgrade_counts.clear();
    data->upgrade_completed.clear();
    // Default memory the CPU maps (D3D11.3, where the device shares its memory with the CPU).
    for (const UINT access : {UINT{D3D11_CPU_ACCESS_READ}, UINT{D3D11_CPU_ACCESS_WRITE}}) {
      const D3D11_TEXTURE2D_DESC desc = {
          .Width = WIDTH,
          .Height = HEIGHT,
          .MipLevels = 1u,
          .ArraySize = 1u,
          .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .SampleDesc = {.Count = 1u},
          .BindFlags = D3D11_BIND_SHADER_RESOURCE,
          .CPUAccessFlags = access,
      };
      const std::string label = (access == D3D11_CPU_ACCESS_READ) ? "W18 default memory the CPU reads" : "W18 default memory the CPU only writes";
      ComPtr<ID3D11Texture2D> mapped;
      if (FAILED(device->CreateTexture2D(&desc, nullptr, &mapped))) {
        std::printf("SKIP %s: not supported at this level\n", label.c_str());
        continue;
      }
      test->Check(resource::upgrade::IsCpuReadableTexture(&test->device, Test::Handle(mapped.Get()), Desc(mapped.Get()))
                      == (access == D3D11_CPU_ACCESS_READ),
                  label);
    }
    test->device.created.clear();
  }

  // W19: the application's copy out of a texture of its own format, CPU-readable or a GPU one no rule upgraded (a video
  // frame, a loaded picture), into an upgraded one. Afterwards the upgraded texture holds
  // what the application's own one shows after the same copy; around a region it keeps the colour it was cleared to.
  struct UploadCase {
    const char* name;
    DXGI_FORMAT format;
    DXGI_FORMAT staging_format;
    // The application's view of the texture: as which its texels are read.
    DXGI_FORMAT view_format;
    reshade::api::resource_usage view_usage = reshade::api::resource_usage::render_target;
    bool is_swap_chain = false;
    // A shader view beside a render target view of view_format.
    DXGI_FORMAT second_view_format = DXGI_FORMAT_UNKNOWN;
  };
  constexpr std::array UPLOAD_CASES = {
      UploadCase{"r8g8b8a8_unorm", DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM},
      UploadCase{"r8g8b8a8_unorm_srgb", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB},
      UploadCase{"b8g8r8a8_unorm", DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM},
      UploadCase{"r10g10b10a2_unorm", DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM},
      UploadCase{"r11g11b10_float", DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT},
      UploadCase{"r8g8b8a8_typeless, _SRGB target view", DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB},
      UploadCase{
          .name = "r8g8b8a8_typeless, _SRGB shader view alone",
          .format = DXGI_FORMAT_R8G8B8A8_TYPELESS,
          .staging_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .view_format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
          .view_usage = reshade::api::resource_usage::shader_resource,
      },
      // The texels an upgraded target holds are those of its target view.
      UploadCase{
          .name = "r8g8b8a8_typeless, UNORM target view, _SRGB shader view",
          .format = DXGI_FORMAT_R8G8B8A8_TYPELESS,
          .staging_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .view_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .second_view_format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
      },
      // Written by compute: the shader encodes itself, no unordered access view is _SRGB.
      UploadCase{
          .name = "r8g8b8a8_typeless, UNORM unordered access view, _SRGB shader view",
          .format = DXGI_FORMAT_R8G8B8A8_TYPELESS,
          .staging_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .view_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .view_usage = reshade::api::resource_usage::unordered_access,
          .second_view_format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
      },
      UploadCase{
          .name = "back buffer r8g8b8a8_unorm",
          .format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .staging_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .view_format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .is_swap_chain = true,
      },
  };
  // The same halves in every format here.
  constexpr std::array<FLOAT, 4> CLEARED = {0.f, 1.f, 0.f, 1.f};
  const auto cleared = [&](const ComPtr<ID3D11Texture2D>& texture, DXGI_FORMAT view_format) {
    context->ClearRenderTargetView(test->TargetView(texture.Get(), view_format).Get(), CLEARED.data());
    return texture;
  };
  for (const auto& upload : UPLOAD_CASES) {
    const auto track_views = [&](ID3D11Texture2D* texture) {
      test->TrackView(texture, upload.view_format, upload.view_usage);
      if (upload.second_view_format != DXGI_FORMAT_UNKNOWN) {
        test->TrackView(texture, upload.second_view_format, reshade::api::resource_usage::shader_resource);
      }
    };
    // Two ways into the staging texture: utils' copy of an upgraded picture, and the CPU's write.
    const auto picture_source = test->Texture(upload.format, TARGET);
    test->Track(picture_source.Get(), clone.Get());
    track_views(picture_source.Get());
    const auto passed_through = test->Staging(upload.staging_format);
    test->Track(passed_through.Get());
    test->Copy(picture_source.Get(), passed_through.Get());
    const auto picture_bytes = test->Read(passed_through.Get());
    const auto own_picture = test->Texture(upload.format, TARGET);
    test->DrawPicture(own_picture.Get(), upload.view_format);
    const auto own_copy = test->Staging(upload.staging_format);
    context->CopyResource(own_copy.Get(), own_picture.Get());
    test->CheckBytes(picture_bytes, test->Read(own_copy.Get()), std::string("W19 ") + upload.name + ", out of it", upload.staging_format);
    const auto written = test->Staging(upload.staging_format, 1u, D3D11_CPU_ACCESS_WRITE);
    test->Track(written.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(context->Map(written.Get(), 0u, D3D11_MAP_WRITE, 0u, &mapped), "Map for writing");
    for (UINT y = 0u; y < HEIGHT; ++y) {
      for (UINT x = 0u; x < WIDTH * 4u; ++x) {
        // The picture upside down: not what the other texture holds.
        static_cast<uint8_t*>(mapped.pData)[size_t{y} * mapped.RowPitch + x] = picture_bytes[size_t{HEIGHT - 1u - y} * WIDTH * 4u + x];
      }
    }
    context->Unmap(written.Get(), 0u);

    const auto gpu_source = test->Texture(upload.staging_format, D3D11_BIND_SHADER_RESOURCE);
    context->CopyResource(gpu_source.Get(), written.Get());
    test->Track(gpu_source.Get());

    for (const auto& [staging, way] : {std::pair(passed_through.Get(), "GPU to staging to GPU"), std::pair(written.Get(), "written by the CPU"),
                                       std::pair(gpu_source.Get(), "a GPU texture without an upgrade")}) {
      for (const bool region : {false, true}) {
        const auto own = cleared(test->Texture(upload.format, TARGET), upload.view_format);
        if (region) {
          context->CopySubresourceRegion(own.Get(), 0u, REGION_X, REGION_Y, 0u, staging, 0u, &REGION);
        } else {
          context->CopyResource(own.Get(), staging);
        }
        const auto shown = test->Shown(own.Get(), upload.view_format);
        for (const bool is_clone : {true, false}) {
          if (is_clone && upload.is_swap_chain) continue;
          const auto upgraded = cleared(test->Texture(FLOAT16, D3D11_BIND_RENDER_TARGET), FLOAT16);
          const auto before = test->Halves(upgraded.Get());
          const auto dest_original = test->Texture(upload.format, TARGET);
          auto* upload_dest = (is_clone ? dest_original : upgraded).Get();
          if (is_clone) {
            test->Track(upload_dest, upgraded.Get());
          } else {
            test->Track(upload_dest, nullptr, (upload.is_swap_chain ? DXGI_FORMAT_UNKNOWN : upload.format), upload.is_swap_chain);
          }
          track_views(upload_dest);
          const bool handled = (region ? test->CopyRegion(staging, upload_dest) : test->Copy(staging, upload_dest));
          const auto after = test->Halves(upgraded.Get());
          size_t off = 0u;
          for (size_t i = 0u; i < after.size(); ++i) {
            off += (after[i] != shown[i]) ? 1u : 0u;
          }
          test->Check(handled && before != shown && off == 0,
                      std::string("W19 ") + upload.name + ", " + way + (is_clone ? ", clone" : ", in place")
                          + (region ? ", CopySubresourceRegion: " : ", CopyResource: ") + std::to_string(off) + " of "
                          + std::to_string(after.size()) + " halves off");
        }
      }
    }
  }
  {
    const auto staging = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM);
    context->CopyResource(staging.Get(), plain.Get());
    test->Track(staging.Get());
    const auto upload_dest = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
    const auto upgraded = cleared(test->Texture(FLOAT16, TARGET), FLOAT16);
    test->Track(upload_dest.Get(), upgraded.Get());
    const auto shown = test->Shown(plain.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);

    ComPtr<ID3D11DeviceContext> deferred;
    Require(device->CreateDeferredContext(0u, &deferred), "deferred context");
    const ComPtr<ID3D11DeviceContext> immediate = std::exchange(test->commands.native, deferred);
    test->Copy(staging.Get(), upload_dest.Get());
    test->commands.native = immediate;
    ComPtr<ID3D11CommandList> list;
    Require(deferred->FinishCommandList(FALSE, &list), "FinishCommandList");
    context->ExecuteCommandList(list.Get(), FALSE);
    test->Check(test->Halves(upgraded.Get()) == shown, "W19 deferred context");

    const auto marked = [&] {
      return resource::upgrade::IsDrawnToEightBit(&test->device, Test::Handle(staging.Get()), Test::Handle(upload_dest.Get()));
    };
    test->Check(marked(), "W19 marked for the one-frame trace");
    // Both directions in every frame: neither makes its textures again, and one that stops lets its own go.
    auto* data = renodx::utils::data::Get<resource::upgrade::EightBitCopyData>(&test->device);
    test->Copy(original.Get(), dest.Get());
    const auto kept = std::pair(data->to_eight_bit.target, data->from_eight_bit.target);
    test->Present();
    test->Check(!marked(), "W19 no mark after the present");
    test->Copy(staging.Get(), upload_dest.Get());
    test->Copy(original.Get(), dest.Get());
    test->Check(kept.first != nullptr && kept.second != nullptr && kept == std::pair(data->to_eight_bit.target, data->from_eight_bit.target),
                "W19 both directions in every frame: their textures kept");
    test->Present();
    test->Copy(original.Get(), dest.Get());
    test->Present();
    test->Check(data->to_eight_bit.target == kept.first && data->from_eight_bit.target == nullptr && data->from_eight_bit.readable == nullptr,
                "W19 let go after a present without that direction");
    // The other order: DrawToEightBit stops, DrawFromEightBit goes on.
    test->Copy(staging.Get(), upload_dest.Get());
    test->Copy(original.Get(), dest.Get());
    test->Present();
    const auto from_kept = data->from_eight_bit.target;
    test->Copy(staging.Get(), upload_dest.Get());
    test->Present();
    test->Check(from_kept != nullptr && data->from_eight_bit.target == from_kept && data->to_eight_bit.target == nullptr
                    && data->to_eight_bit.readable == nullptr,
                "W19 let go after a present without the other direction");

    const auto chain = test->Staging(DXGI_FORMAT_R8G8B8A8_UNORM, 2u);
    test->Track(chain.Get());
    const auto chain_dest = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, 2u);
    const auto chain_clone = test->Texture(FLOAT16, TARGET, 2u);
    test->Track(chain_dest.Get(), chain_clone.Get());
    data->from_eight_bit.logged_refusals = 0u;
    warnings.clear();
    const bool copied = test->Copy(chain.Get(), chain_dest.Get());
    test->Copy(chain.Get(), chain_dest.Get());
    test->Check(copied && test->commands.copy_sources.empty() && warnings.size() == 1u
                    && warnings[0].find("DrawFromEightBit(failed: mips") != std::string::npos,
                "W19 two mips, CopyResource: no copy, " + std::to_string(warnings.size()) + " warnings for two"
                    + (warnings.empty() ? "" : ": " + warnings[0]));

    // A source with a clone of its own family: the clone holds its picture.
    const auto cloned_source = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
    context->ClearRenderTargetView(test->TargetView(cloned_source.Get(), DXGI_FORMAT_R8G8B8A8_UNORM).Get(), CLEARED.data());
    test->Track(cloned_source.Get(), plain.Get());
    cleared(upgraded, FLOAT16);
    test->Copy(cloned_source.Get(), upload_dest.Get());
    test->Check(test->Halves(upgraded.Get()) == shown, "W19 out of a source's 8-bit clone");

    // As before: the application's own float texture as the destination.
    const auto own_float = test->Texture(FLOAT16, TARGET);
    test->Track(own_float.Get());
    test->Check(test->Copy(staging.Get(), own_float.Get()) && test->commands.copy_sources.empty(),
                "W19 into the application's own float texture: no copy");
  }
  test->DebugMessages("W1 to W19");
  {
    // W20: an in-place rule leaves the format of a texture the CPU maps as the application asked (the CPU reads texels of
    // the texture's own format: D3D11.3 functional spec 5.6.1); the match still counts, as a clone rule's does. CONTROL: a
    // GPU texture the rule matches is upgraded.
    auto* data = renodx::utils::data::Get<resource::upgrade::DeviceData>(&test->device);
    constexpr float RULE_TAG = 5.f;
    const auto tag = [](ID3D11Texture2D* texture) {
      float resource_tag = -1.f;
      resource::GetResourceInfo(Test::Handle(texture), [&](const resource::ResourceInfo& info) { resource_tag = info.resource_tag; });
      return resource_tag;
    };
    const auto rule = [&](int32_t index) {
      data->upgrade_infos = {{
          .old_format = reshade::api::format::r8g8b8a8_unorm,
          .new_format = reshade::api::format::r16g16b16a16_float,
          .index = index,
          .ignore_size = true,
          .resource_tag = RULE_TAG,
      }};
      data->upgrade_counts = std::vector<std::atomic<uint32_t>>(1u);
      data->upgrade_completed = std::vector<std::atomic<bool>>(1u);
      data->resource_upgrade_finished = false;
    };
    // The application's creation as ReShade's create_resource and init_resource events hand it to utils; the format of the
    // texture made.
    const auto create = [&](D3D11_USAGE usage, UINT bind_flags, UINT access, ComPtr<ID3D11Texture2D>* texture) {
      D3D11_TEXTURE2D_DESC native_desc = {
          .Width = WIDTH,
          .Height = HEIGHT,
          .MipLevels = 1u,
          .ArraySize = 1u,
          .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .SampleDesc = {.Count = 1u},
          .Usage = usage,
          .BindFlags = bind_flags,
          .CPUAccessFlags = access,
      };
      const auto usage_flags = (bind_flags == 0u ? reshade::api::resource_usage::copy_source | reshade::api::resource_usage::copy_dest
                                                 : reshade::api::resource_usage::render_target | reshade::api::resource_usage::shader_resource);
      reshade::api::resource_desc desc(WIDTH, HEIGHT, 1u, 1u, reshade::api::format::r8g8b8a8_unorm, 1u, Heap(native_desc), usage_flags);
      resource::upgrade::OnCreateResource(&test->device, desc, nullptr, reshade::api::resource_usage::general);
      native_desc.Format = static_cast<DXGI_FORMAT>(desc.texture.format);
      if (FAILED(device->CreateTexture2D(&native_desc, nullptr, texture->ReleaseAndGetAddressOf()))) {
        *texture = nullptr;
      } else {
        test->Track(texture->Get());
        resource::UpdateResourceInfo(Test::Handle(texture->Get()), [](resource::ResourceInfo* info) { resource::upgrade::OnInitResourceInfo(info); });
      }
      return native_desc.Format;
    };
    struct CreationCase {
      const char* name;
      D3D11_USAGE usage;
      UINT bind_flags;
      UINT access;
    };
    warnings.clear();
    rule(-1);
    for (const auto& [name, usage, bind_flags, access] : {
             CreationCase{"staging the CPU reads", D3D11_USAGE_STAGING, 0u, D3D11_CPU_ACCESS_READ},
             CreationCase{"staging the CPU reads and writes", D3D11_USAGE_STAGING, 0u, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE},
             // ReShade's custom heap: its description does not say which access the flags give, so at creation both count.
             CreationCase{"default memory the CPU reads", D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_READ},
             CreationCase{"default memory the CPU only writes", D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE},
         }) {
      ComPtr<ID3D11Texture2D> texture;
      const DXGI_FORMAT format = create(usage, bind_flags, access, &texture);
      test->Check(format == DXGI_FORMAT_R8G8B8A8_UNORM, std::string("W20 ") + name + ": format kept, " + std::to_string(static_cast<int>(format)));
      if (texture == nullptr) continue;
      // As the clone path tags a CPU-readable match.
      test->Check(tag(texture.Get()) == RULE_TAG, std::string("W20 ") + name + ": the rule's tag, " + std::to_string(tag(texture.Get())));
      if (format != DXGI_FORMAT_R8G8B8A8_UNORM || usage != D3D11_USAGE_STAGING) continue;
      context->CopyResource(texture.Get(), plain.Get());
      test->CheckBytes(test->Read(texture.Get()), expected, std::string("W20 ") + name + ": the application's copy, read back");
    }
    ComPtr<ID3D11Texture2D> gpu_texture;
    const DXGI_FORMAT gpu_format = create(D3D11_USAGE_DEFAULT, TARGET, 0u, &gpu_texture);
    bool upgraded = false;
    resource::GetResourceInfo(Test::Handle(gpu_texture.Get()), [&](const resource::ResourceInfo& info) { upgraded = info.upgraded; });
    test->Check(gpu_format == FLOAT16 && upgraded && tag(gpu_texture.Get()) == RULE_TAG,
                "W20 CONTROL a GPU texture: upgraded in place, " + std::to_string(static_cast<int>(gpu_format)) + ", tagged");
    std::string lines;
    for (const auto& warning : warnings) lines += " | " + warning;
    // The guard warns once a process: at the first feature level, then never. The first texture's heap, by name.
    static size_t creation_warnings = 0u;
    creation_warnings += warnings.size();
    test->Check(creation_warnings == 1u && std::ranges::all_of(warnings, [](const std::string& warning) {
                  return warning.find("OnCreateResource(not upgraded in place, CPU-readable") != std::string::npos
                         && warning.find(", heap: gpu_to_cpu") != std::string::npos;
                }),
                "W20 one warning a process, " + std::to_string(creation_warnings) + " so far" + lines);
    // An indexed rule: its first match is the staging texture, so the GPU texture after it is not the indexed one.
    rule(0);
    ComPtr<ID3D11Texture2D> first;
    const DXGI_FORMAT first_format = create(D3D11_USAGE_STAGING, 0u, D3D11_CPU_ACCESS_READ, &first);
    ComPtr<ID3D11Texture2D> second;
    const DXGI_FORMAT second_format = create(D3D11_USAGE_DEFAULT, TARGET, 0u, &second);
    test->Check(first_format == DXGI_FORMAT_R8G8B8A8_UNORM && second_format == DXGI_FORMAT_R8G8B8A8_UNORM,
                "W20 index 0 matched the staging texture: neither upgraded, " + std::to_string(static_cast<int>(first_format))
                    + " and " + std::to_string(static_cast<int>(second_format)));
    data->upgrade_infos.clear();
    data->upgrade_counts.clear();
    data->upgrade_completed.clear();
    data->resource_upgrade_finished = false;
  }
  test->DebugMessages("W20");
  {
    // W21: the application's resolve of an upgraded multisampled texture into a texture of its own 8-bit (10-bit,
    // R11G11B10) family leaves what its own resolve of its own texture would, edges included: each sample as its render
    // target stored it, then the resolve. From feature level 10_1 a sample-frequency shader, below a draw a sample; 2, 4, 8
    // and 16 samples where the level has them.
    constexpr UINT SAMPLES = 4u;
    // An application's render target, as the resolve's source. Below feature level 10_1 the draw reads it itself (no copy
    // of a multisampled texture there), so only with a shader resource binding: the case without one is refused below.
    const bool reads_source = device->GetFeatureLevel() < D3D_FEATURE_LEVEL_10_1;
    const UINT upgraded_bind = (reads_source ? TARGET : D3D11_BIND_RENDER_TARGET);
    const auto wedge_code = Test::Compile("Wedge", "vs_4_0");
    ComPtr<ID3D11VertexShader> wedge;
    Require(device->CreateVertexShader(wedge_code->GetBufferPointer(), wedge_code->GetBufferSize(), nullptr, &wedge), "Wedge");
    const auto bright_code = Test::Compile("Bright", "ps_4_0");
    ComPtr<ID3D11PixelShader> bright;
    Require(device->CreatePixelShader(bright_code->GetBufferPointer(), bright_code->GetBufferSize(), nullptr, &bright), "Bright");
    const auto draw_edges = [&](ID3D11Texture2D* texture, DXGI_FORMAT view_format) {
      context->ClearState();
      const CD3D11_RENDER_TARGET_VIEW_DESC view_desc(D3D11_RTV_DIMENSION_TEXTURE2DMS, view_format);
      ComPtr<ID3D11RenderTargetView> view;
      Require(device->CreateRenderTargetView(texture, &view_desc, &view), "multisampled target view");
      context->OMSetRenderTargets(1u, view.GetAddressOf(), nullptr);
      const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
      context->RSSetViewports(1u, &viewport);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(test->full_screen.Get(), nullptr, 0u);
      context->PSSetShader(test->picture.Get(), nullptr, 0u);
      context->Draw(3u, 0u);
      context->VSSetShader(wedge.Get(), nullptr, 0u);
      context->PSSetShader(bright.Get(), nullptr, 0u);
      context->Draw(3u, 0u);
      context->ClearState();
    };
    // A subresource of WIDTH x HEIGHT.
    const auto read_back = [&](ID3D11Texture2D* texture, DXGI_FORMAT format, UINT subresource = 0u) {
      const auto staging = test->Staging(format);
      context->CopySubresourceRegion(staging.Get(), 0u, 0u, 0u, 0u, texture, subresource, nullptr);
      return test->Read(staging.Get());
    };
    struct ResolveCase {
      const char* name;
      DXGI_FORMAT format;
      DXGI_FORMAT view_format;
      // Also the resolve's format.
      DXGI_FORMAT dest_format;
    };
    constexpr std::array RESOLVE_CASES = {
        ResolveCase{"r8g8b8a8_unorm", DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM},
        ResolveCase{"r8g8b8a8_unorm_srgb", DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB},
        ResolveCase{"b8g8r8a8_unorm", DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM},
        // Written through a UNORM view, resolved as its _SRGB destination: a typed stand-in of the source could not be.
        ResolveCase{"r8g8b8a8_typeless, UNORM target view, into _SRGB", DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM,
                    DXGI_FORMAT_R8G8B8A8_UNORM_SRGB},
        ResolveCase{"r10g10b10a2_unorm", DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM},
        ResolveCase{"r11g11b10_float", DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT},
    };
    warnings.clear();
    for (const UINT samples : {2u, 4u, 8u, 16u}) {
      for (const auto& [name, format, view_format, dest_format] : RESOLVE_CASES) {
        UINT quality_levels = 0u;
        UINT upgraded_quality_levels = 0u;
        UINT support = 0u;
        if (FAILED(device->CheckMultisampleQualityLevels(view_format, samples, &quality_levels)) || quality_levels == 0u
            || FAILED(device->CheckMultisampleQualityLevels(FLOAT16, samples, &upgraded_quality_levels)) || upgraded_quality_levels == 0u
            || FAILED(device->CheckFormatSupport(dest_format, &support)) || (support & D3D11_FORMAT_SUPPORT_MULTISAMPLE_RESOLVE) == 0u) {
          std::printf("SKIP W21 %s: no %u-sample target or resolve at this level\n", name, samples);
          continue;
        }
        // The application's own texture and resolve, without utils.
        const auto own = test->Texture(format, TARGET, 1u, 1u, samples);
        draw_edges(own.Get(), view_format);
        const auto own_dest = test->Texture(dest_format, TARGET);
        context->ResolveSubresource(own_dest.Get(), 0u, own.Get(), 0u, dest_format);
        const auto expected_resolve = read_back(own_dest.Get(), dest_format);

        const auto upgraded = test->Texture(FLOAT16, upgraded_bind, 1u, 1u, samples);
        draw_edges(upgraded.Get(), FLOAT16);
        for (const bool is_clone : {true, false}) {
          const auto original = test->Texture(format, TARGET, 1u, 1u, samples);
          auto* source = (is_clone ? original : upgraded).Get();
          if (is_clone) {
            test->Track(source, upgraded.Get());
          } else {
            test->Track(source, nullptr, format);
          }
          test->TrackView(source, view_format);
          const auto dest = cleared(test->Texture(dest_format, TARGET), dest_format);
          test->Track(dest.Get());
          const bool handled = resource::upgrade::OnResolveTextureRegion(
              &test->commands, Test::Handle(source), 0u, nullptr, Test::Handle(dest.Get()), 0u, 0u, 0u, 0u,
              static_cast<reshade::api::format>(dest_format));
          if (!handled) {
            context->ResolveSubresource(dest.Get(), 0u, source, 0u, dest_format);
          }
          test->CheckBytes(
              read_back(dest.Get(), dest_format), expected_resolve,
              std::string("W21 ") + name + ", " + std::to_string(samples) + " samples" + (is_clone ? ", clone" : ", in place"),
              dest_format);
        }
      }
    }
    std::string lines;
    for (const auto& warning : warnings) lines += " | " + warning;
    // A missed rule for the destination: warned once a device.
    test->Check(warnings.size() == 1u && warnings[0].find("ResolveToEightBit(") != std::string::npos
                    && warnings[0].find("HDR clamped") != std::string::npos,
                "W21 one warning: HDR clamped by the resolve" + lines);
    test->DebugMessages("W21 resolves");
    // A destination whose mip `mip` is WIDTH x HEIGHT, that mip of its last slice cleared (levels 0: a full chain).
    const auto mip_dest = [&](UINT levels, UINT mip, UINT slices = 1u) {
      const D3D11_TEXTURE2D_DESC desc = {
          .Width = WIDTH << mip,
          .Height = HEIGHT << mip,
          .MipLevels = levels,
          .ArraySize = slices,
          .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
          .SampleDesc = {.Count = 1u},
          .BindFlags = TARGET,
      };
      ComPtr<ID3D11Texture2D> dest;
      Require(device->CreateTexture2D(&desc, nullptr, &dest), "destination");
      const CD3D11_RENDER_TARGET_VIEW_DESC view_desc(
          (slices > 1u ? D3D11_RTV_DIMENSION_TEXTURE2DARRAY : D3D11_RTV_DIMENSION_TEXTURE2D), DXGI_FORMAT_R8G8B8A8_UNORM, mip,
          slices - 1u, 1u);
      ComPtr<ID3D11RenderTargetView> view;
      Require(device->CreateRenderTargetView(dest.Get(), &view_desc, &view), "destination view");
      context->ClearRenderTargetView(view.Get(), CLEARED.data());
      test->Track(dest.Get());
      return dest;
    };
    {
      // The resolve as a game makes it: the source still bound as the render target that drew it (from feature level
      // 10_1 copied, below read itself once the draw's own target has unbound it). Into a mip: a resolve's subresources
      // have one size (5.6.6), mip 1 of a destination twice the size, also on record with 0 levels (a full chain's
      // creation) and of slice 1 of two.
      const auto own = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, 1u, 1u, SAMPLES);
      draw_edges(own.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
      const auto own_dest = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
      context->ResolveSubresource(own_dest.Get(), 0u, own.Get(), 0u, DXGI_FORMAT_R8G8B8A8_UNORM);
      const auto expected_resolve = read_back(own_dest.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
      const auto upgraded = test->Texture(FLOAT16, upgraded_bind, 1u, 1u, SAMPLES);
      draw_edges(upgraded.Get(), FLOAT16);
      const CD3D11_RENDER_TARGET_VIEW_DESC bound_desc(D3D11_RTV_DIMENSION_TEXTURE2DMS, FLOAT16);
      ComPtr<ID3D11RenderTargetView> bound;
      Require(device->CreateRenderTargetView(upgraded.Get(), &bound_desc, &bound), "bound source view");
      for (const bool is_clone : {true, false}) {
        const auto original = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, 1u, 1u, SAMPLES);
        auto* source = (is_clone ? original : upgraded).Get();
        if (is_clone) {
          test->Track(source, upgraded.Get());
        } else {
          test->Track(source, nullptr, DXGI_FORMAT_R8G8B8A8_UNORM);
        }
        test->TrackView(source, DXGI_FORMAT_R8G8B8A8_UNORM);
        const std::string kind = (is_clone ? ", clone" : ", in place");
        const auto resolve = [&](ID3D11Texture2D* dest, UINT dest_subresource) {
          if (!resource::upgrade::OnResolveTextureRegion(
                  &test->commands, Test::Handle(source), 0u, nullptr, Test::Handle(dest), dest_subresource, 0u, 0u, 0u,
                  reshade::api::format::r8g8b8a8_unorm)) {
            context->ResolveSubresource(dest, dest_subresource, source, 0u, DXGI_FORMAT_R8G8B8A8_UNORM);
          }
        };
        {
          const auto dest = mip_dest(1u, 0u);
          context->OMSetRenderTargets(1u, bound.GetAddressOf(), nullptr);
          const State before(context, test->unordered_slots);
          resolve(dest.Get(), 0u);
          const State after(context, test->unordered_slots);
          context->ClearState();
          test->CheckBytes(read_back(dest.Get(), DXGI_FORMAT_R8G8B8A8_UNORM), expected_resolve,
                           "W21 the source still bound as the render target" + kind);
          test->Check(before.objects == after.objects && before.values == after.values,
                      "W21 the source still bound: state kept" + kind);
        }
        for (const bool zero_levels : {false, true}) {
          const auto dest = mip_dest(zero_levels ? 0u : 2u, 1u);
          if (zero_levels) {
            resource::UpdateResourceInfo(Test::Handle(dest.Get()), [](resource::ResourceInfo* info) { info->desc.texture.levels = 0u; });
          }
          resolve(dest.Get(), 1u);
          test->CheckBytes(read_back(dest.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, 1u), expected_resolve,
                           std::string("W21 into mip 1 (64x48) of a 128x96 destination") + (zero_levels ? ", on record with 0 levels" : "")
                               + kind);
        }
        {
          // Slice 1's mip 1: subresource 3 = mip + slice * levels (D3D11CalcSubresource), its mip 3 % 2.
          const auto dest = mip_dest(2u, 1u, 2u);
          resolve(dest.Get(), 3u);
          test->CheckBytes(read_back(dest.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, 3u), expected_resolve,
                           "W21 into slice 1, mip 1 (64x48) of a two-slice 128x96 destination, subresource 3" + kind);
        }
      }
    }
    test->DebugMessages("W21 bound, mip, slice");
#ifdef NDEBUG
    {
      // Resolves the draw refuses: the destination subresource untouched, a warning once a kind (each resolved twice). The
      // handler asserts when it drops a resolve.
      auto* data = renodx::utils::data::Get<resource::upgrade::EightBitCopyData>(&test->device);
      struct RefusedCase {
        const char* label;
        // The upgraded source.
        UINT width = WIDTH;
        UINT height = HEIGHT;
        UINT layers = 1u;
        UINT bind_flags = 0u;
        // The destination: mip_dest's, the resolve into its last level.
        UINT dest_levels = 1u;
        // The kinds logged by the case before stay logged.
        bool keeps_logged = false;
        // Empty: no warning.
        const char* warning = "";
      };
      const auto refused = [&](const RefusedCase& refused_case) {
        const D3D11_TEXTURE2D_DESC upgraded_desc = {
            .Width = refused_case.width,
            .Height = refused_case.height,
            .MipLevels = 1u,
            .ArraySize = refused_case.layers,
            .Format = FLOAT16,
            .SampleDesc = {.Count = SAMPLES},
            .BindFlags = refused_case.bind_flags,
        };
        ComPtr<ID3D11Texture2D> upgraded;
        Require(device->CreateTexture2D(&upgraded_desc, nullptr, &upgraded), "refused source");
        const auto original = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, 1u, 1u, SAMPLES);
        test->Track(original.Get(), upgraded.Get());
        test->TrackView(original.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
        const UINT dest_subresource = refused_case.dest_levels - 1u;
        const auto dest = mip_dest(refused_case.dest_levels, dest_subresource);
        const auto untouched_dest = read_back(dest.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, dest_subresource);
        if (!refused_case.keeps_logged) {
          data->resolve_to_eight_bit.logged_refusals = 0u;
        }
        warnings.clear();
        for (int resolve = 0; resolve < 2; ++resolve) {
          resource::upgrade::OnResolveTextureRegion(
              &test->commands, Test::Handle(original.Get()), 0u, nullptr, Test::Handle(dest.Get()), dest_subresource, 0u, 0u, 0u,
              reshade::api::format::r8g8b8a8_unorm);
        }
        const std::string_view warning = refused_case.warning;
        test->Check(read_back(dest.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, dest_subresource) == untouched_dest
                        && (warning.empty() ? warnings.empty()
                                            : warnings.size() == 1u
                                                  && warnings[0].find("ResolveToEightBit(failed: " + std::string(warning)) != std::string::npos),
                    "W21 " + std::string(refused_case.label) + ": untouched, " + std::to_string(warnings.size()) + " warnings"
                        + (warnings.empty() ? std::string() : " | " + warnings[0]));
      };
      // A rule's new size: the application's resolve takes one size, the destination subresource's.
      refused({.label = "a rule's new size", .width = WIDTH * 2u, .bind_flags = upgraded_bind,
               .warning = "a resolve between sizes, 128x48 into 64x48"});
      refused({.label = "the size of the destination's mip 0 into its mip 1", .width = WIDTH * 2u, .height = HEIGHT * 2u,
               .bind_flags = upgraded_bind, .dest_levels = 2u, .warning = "a resolve between sizes, 128x96 into 64x48"});
      // Once a kind: another kind after it logs, the same kind again does not.
      refused({.label = "an array after a size refusal", .layers = 2u, .bind_flags = upgraded_bind, .keeps_logged = true,
               .warning = "a texture array or volume"});
      refused({.label = "a size refusal again, its kind logged", .width = WIDTH * 2u, .bind_flags = upgraded_bind, .keeps_logged = true});
      if (reads_source) {
        refused({.label = "below feature level 10_1, no shader resource binding", .bind_flags = D3D11_BIND_RENDER_TARGET,
                 .warning = "a multisampled texture without a shader resource binding below feature level 10_1 (no copy of one "
                            "there; the rule's usage_set can add shader_resource)"});
      }
    }
#endif
    test->DebugMessages("W21 refused");
    {
      // What the draw keeps between resolves, its mark, and the application's state.
      const auto original = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET, 1u, 1u, SAMPLES);
      const auto upgraded = test->Texture(FLOAT16, upgraded_bind, 1u, 1u, SAMPLES);
      draw_edges(upgraded.Get(), FLOAT16);
      test->Track(original.Get(), upgraded.Get());
      test->TrackView(original.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
      const auto dest = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
      test->Track(dest.Get());
      const auto resolve = [&] {
        resource::upgrade::OnResolveTextureRegion(
            &test->commands, Test::Handle(original.Get()), 0u, nullptr, Test::Handle(dest.Get()), 0u, 0u, 0u, 0u,
            reshade::api::format::r8g8b8a8_unorm);
      };
      const auto marked = [&] {
        return resource::upgrade::IsDrawnToEightBit(&test->device, Test::Handle(original.Get()), Test::Handle(dest.Get()));
      };
      auto* data = renodx::utils::data::Get<resource::upgrade::EightBitCopyData>(&test->device);
      test->Present();
      test->Present();
      resolve();
      const auto kept = data->resolve_to_eight_bit.target;
      test->Check(marked(), "W21 marked for the one-frame trace");
      test->Present();
      test->Check(!marked(), "W21 no mark after the present");
      resolve();
      test->Check(kept != nullptr && data->resolve_to_eight_bit.target == kept, "W21 kept while every frame resolves");
      {
        const auto bound = test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, TARGET);
        const auto bound_view = test->TargetView(bound.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
        ComPtr<ID3D11ShaderResourceView> bound_shader_view;
        Require(device->CreateShaderResourceView(plain.Get(), nullptr, &bound_shader_view), "bound shader view");
        // Slot 0 is the sample index's below feature level 10_1.
        const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16u, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
        ComPtr<ID3D11Buffer> constants;
        Require(device->CreateBuffer(&constants_desc, nullptr, &constants), "constant buffer");
        context->OMSetRenderTargets(1u, bound_view.GetAddressOf(), nullptr);
        context->VSSetShader(test->full_screen.Get(), nullptr, 0u);
        context->PSSetShader(test->texel.Get(), nullptr, 0u);
        context->PSSetShaderResources(0u, 1u, bound_shader_view.GetAddressOf());
        context->PSSetConstantBuffers(0u, 1u, constants.GetAddressOf());
        const D3D11_VIEWPORT viewport = {1.f, 2.f, 3.f, 4.f, 0.f, 1.f};
        context->RSSetViewports(1u, &viewport);
        context->OMSetBlendState(nullptr, nullptr, 0x5u);
        const State before(context, test->unordered_slots);
        resolve();
        const State after(context, test->unordered_slots);
        test->Check(before.objects == after.objects && before.values == after.values, "W21 state kept");
        // A D3D11.1 range at slot 0, constants 16 to 31 of 32, where the device takes ranges.
        D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
        ComPtr<ID3D11DeviceContext1> context1;
        if (SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options))) && options.ConstantBufferOffsetting != FALSE
            && SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&context1)))) {
          const D3D11_BUFFER_DESC ranged_desc = {.ByteWidth = 512u, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
          ComPtr<ID3D11Buffer> ranged;
          Require(device->CreateBuffer(&ranged_desc, nullptr, &ranged), "ranged constant buffer");
          const UINT first_constant = 16u;
          const UINT constant_count = 16u;
          context1->PSSetConstantBuffers1(0u, 1u, ranged.GetAddressOf(), &first_constant, &constant_count);
          const State ranged_before(context, test->unordered_slots);
          resolve();
          const State ranged_after(context, test->unordered_slots);
          test->Check(ranged_before.objects == ranged_after.objects && ranged_before.values == ranged_after.values,
                      "W21 state kept, a constant buffer range at slot 0");
        } else {
          std::printf("SKIP W21 a constant buffer range: no constant buffer offsetting\n");
        }
        context->ClearState();
      }
      test->Present();
      test->Present();
      test->Check(data->resolve_to_eight_bit.target == nullptr && data->resolve_to_eight_bit.readable == nullptr,
                  "W21 let go after a present without a resolve");
    }
  }
  test->DebugMessages("W21 kept, mark, state");
}

}  // namespace

// --debug-layer: every device with the D3D11 debug layer, its messages printed by section (DEBUG lines), counted at the end.
// Tells whether the D3D11 object it is given to still exists: the object holds a reference to it.
struct Witness : IUnknown {
  std::atomic<ULONG> references = 1u;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override {
    *object = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override { return --references; }
};

// A rule that adds unordered access (Total War's light buffer), on a texture with one sample and on one with four: both get their clone, the
// second without it, for no D3D11 texture has both (D3D11.3 functional spec 5.3.9: a clone asked for with both is refused).
void SampledClone(Test* test) {
  static resource::ResourceUpgradeInfo rule = {
      .old_format = reshade::api::format::r11g11b10_float,
      .new_format = reshade::api::format::r16g16b16a16_float,
      .use_resource_view_cloning = true,
      .use_resource_view_hot_swap = true,
      .usage_set = static_cast<uint32_t>(reshade::api::resource_usage::unordered_access),
  };
  if (test->unordered_slots == 0u) return;
  for (const UINT samples : {1u, 4u}) {
    const auto original = test->Texture(DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 1u, 1u, samples);
    test->Track(original.Get());
    resource::UpdateResourceInfo(Test::Handle(original.Get()), [](resource::ResourceInfo* info) { info->clone_target = &rule; });
    D3D11_TEXTURE2D_DESC desc = {};
    std::string refused;
    try {
      const auto clone = resource::upgrade::GetResourceClone(Test::Handle(original.Get()), {.require_enabled = false, .allow_create = true});
      if (clone.handle != 0u) reinterpret_cast<ID3D11Texture2D*>(clone.handle)->GetDesc(&desc);
    } catch (const std::exception& error) {
      refused = std::string(", refused: ") + error.what();
    }
    test->Check(desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT && desc.SampleDesc.Count == samples
                    && ((desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS) != 0u) == (samples == 1u),
                "W22 a clone with " + std::to_string(samples) + " sample(s) by a rule that adds unordered access: format " + std::to_string(desc.Format)
                    + ", " + std::to_string(desc.SampleDesc.Count) + " sample(s), bind flags " + std::to_string(desc.BindFlags) + refused);
  }
  test->device.created.clear();  // W10 counts what utils holds, not the test
  test->DebugMessages("W22");
}

// utils::state's snapshot (the swap chain proxy takes one before its pass): what the application let go of while it was
// bound lives until the snapshot is gone, although a pass bound its own objects in the same slots; CONTROL: not longer.
void KeptBindings(Test* test) {
  auto* device = test->device.native.Get();
  auto* context = test->commands.native.Get();
  context->ClearState();
  context->Flush();
  constexpr GUID WITNESS = {0x6d1f0f6e, 0x0c0b, 0x4c57, {0x9b, 0x0e, 0x51, 0x0a, 0x11, 0x8e, 0x3a, 0x24}};
  constexpr std::array NAMES = {"texture view", "sampler", "constant buffer", "vertex buffer", "index buffer", "vertex shader", "pixel shader",
                                "rasterizer state", "blend state", "depth stencil state"};
  std::array<Witness, NAMES.size()> witnesses;
  size_t next = 0u;
  const auto watch = [&](ID3D11DeviceChild* object) { Require(object->SetPrivateDataInterface(WITNESS, &witnesses[next++]), "witness"); };
  {
    ComPtr<ID3D11ShaderResourceView> view;
    Require(device->CreateShaderResourceView(test->Texture(DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE).Get(), nullptr, &view), "view");
    watch(view.Get());
    context->PSSetShaderResources(0u, 1u, view.GetAddressOf());
    // States of values nobody else uses: D3D11 gives equal ones out as one object.
    D3D11_SAMPLER_DESC sampler_desc = CD3D11_SAMPLER_DESC(D3D11_DEFAULT);
    sampler_desc.MipLODBias = 0.375f;
    ComPtr<ID3D11SamplerState> sampler;
    Require(device->CreateSamplerState(&sampler_desc, &sampler), "sampler");
    watch(sampler.Get());
    context->PSSetSamplers(0u, 1u, sampler.GetAddressOf());
    const auto buffer = [&](UINT bind_flags) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = 256u, .BindFlags = bind_flags};
      ComPtr<ID3D11Buffer> made;
      Require(device->CreateBuffer(&desc, nullptr, &made), "buffer");
      watch(made.Get());
      return made;
    };
    context->PSSetConstantBuffers(0u, 1u, buffer(D3D11_BIND_CONSTANT_BUFFER).GetAddressOf());
    constexpr UINT STRIDE = 16u;
    constexpr UINT OFFSET = 0u;
    context->IASetVertexBuffers(0u, 1u, buffer(D3D11_BIND_VERTEX_BUFFER).GetAddressOf(), &STRIDE, &OFFSET);
    context->IASetIndexBuffer(buffer(D3D11_BIND_INDEX_BUFFER).Get(), DXGI_FORMAT_R16_UINT, 0u);
    const auto vertex_code = Test::Compile("Vertex", "vs_4_0");
    ComPtr<ID3D11VertexShader> vertex_shader;
    Require(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex_shader), "vertex shader");
    watch(vertex_shader.Get());
    context->VSSetShader(vertex_shader.Get(), nullptr, 0u);
    const auto pixel_code = Test::Compile("Pixel", "ps_4_0");
    ComPtr<ID3D11PixelShader> pixel_shader;
    Require(device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, &pixel_shader), "pixel shader");
    watch(pixel_shader.Get());
    context->PSSetShader(pixel_shader.Get(), nullptr, 0u);
    CD3D11_RASTERIZER_DESC rasterizer_desc(D3D11_DEFAULT);
    rasterizer_desc.DepthBias = 37;
    ComPtr<ID3D11RasterizerState> rasterizer_state;
    Require(device->CreateRasterizerState(&rasterizer_desc, &rasterizer_state), "rasterizer state");
    watch(rasterizer_state.Get());
    context->RSSetState(rasterizer_state.Get());
    CD3D11_BLEND_DESC blend_desc(D3D11_DEFAULT);
    blend_desc.RenderTarget[0].RenderTargetWriteMask = 5u;
    ComPtr<ID3D11BlendState> blend_state;
    Require(device->CreateBlendState(&blend_desc, &blend_state), "blend state");
    watch(blend_state.Get());
    context->OMSetBlendState(blend_state.Get(), nullptr, 0xFFFFFFFFu);
    CD3D11_DEPTH_STENCIL_DESC depth_desc(D3D11_DEFAULT);
    depth_desc.DepthFunc = D3D11_COMPARISON_GREATER;  // a mask without stencil is the default state, which the context keeps
    ComPtr<ID3D11DepthStencilState> depth_state;
    Require(device->CreateDepthStencilState(&depth_desc, &depth_state), "depth stencil state");
    watch(depth_state.Get());
    context->OMSetDepthStencilState(depth_state.Get(), 0u);
  }
  const auto gone = [&] {
    std::string names;
    for (size_t index = 0u; index < witnesses.size(); ++index) {
      if (witnesses[index].references == 1u) names += std::string(names.empty() ? "" : ", ") + NAMES[index];
    }
    return names;
  };
  test->Check(next == NAMES.size() && gone().empty(), "S1 CONTROL bound and let go of: all alive");
  renodx::utils::state::OnInitCommandList(&test->commands);
  {
    const auto snapshot = renodx::utils::state::GetSnapshot(&test->commands);
    context->ClearState();
    context->Flush();
    const std::string freed = gone();
    test->Check(snapshot.has_value() && freed.empty(), "S1 the pass bound its own: all alive while the snapshot is, freed: " + (freed.empty() ? "none" : freed));
  }
  context->Flush();
  size_t kept = 0u;
  for (const auto& witness : witnesses) kept += (witness.references == 1u) ? 0u : 1u;
  test->Check(kept == 0u, "S1 CONTROL the snapshot gone: " + std::to_string(kept) + " of " + std::to_string(NAMES.size()) + " still held");
  renodx::utils::state::OnDestroyCommandList(&test->commands);
  test->DebugMessages("S1");
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const bool debug_layer = argc > 1 && std::string_view(argv[1]) == "--debug-layer";
  try {
    resource::upgrade::Use(DLL_PROCESS_ATTACH);
    int failures = 0;
    UINT64 debug_messages = 0u;
    // The shaders that resolve below feature level 10_1, one a sample count: each is byte for byte the one source of
    // eight_bit_copy_shaders.h at its count. So 16 samples, which a card may not have (W21 skips them there), run the
    // program the counts drawn below prove. CONTROL: the last sample read as the one before it.
    for (const auto& [samples, stored] : resource::upgrade::eight_bit_copy_shaders::SAMPLE_MASK_PIXEL_SHADERS) {
      const auto is_stored = [&](uint32_t last_sample) {
        std::string source = "Texture2DMS<float4, " + std::to_string(samples) + "> t0 : register(t0);\n"
                             "cbuffer b0 : register(b0) { uint sample_index; };\n"
                             "float4 main(float4 position : SV_POSITION) : SV_TARGET {\n  switch (sample_index) {\n";
        for (uint32_t index = 1u; index < samples; ++index) {
          const uint32_t read = (index + 1u == samples ? last_sample : index);
          source += "    case " + std::to_string(index) + ": return t0.Load(int2(position.xy), " + std::to_string(read) + ");\n";
        }
        source += "    default: return t0.Load(int2(position.xy), 0);\n  }\n}\n";
        ComPtr<ID3DBlob> code;
        Require(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "ps_4_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0u, &code, nullptr),
                "sample shader");
        ComPtr<ID3DBlob> stripped;
        Require(D3DStripShader(code->GetBufferPointer(), code->GetBufferSize(), D3DCOMPILER_STRIP_REFLECTION_DATA | D3DCOMPILER_STRIP_DEBUG_INFO, &stripped),
                "strip");
        return stripped->GetBufferSize() == stored.size() && std::memcmp(stripped->GetBufferPointer(), stored.data(), stored.size()) == 0;
      };
      const bool holds = is_stored(samples - 1u) && !is_stored(samples - 2u);
      std::printf("%s W21 the stored shader of %u samples is its source's bytes, the CONTROL's are not\n", holds ? "PASS" : "FAIL", samples);
      failures += holds ? 0 : 1;
    }
    for (const auto feature_level : {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0}) {
      std::printf("feature level 0x%x\n", static_cast<unsigned>(feature_level));
      Test test(feature_level, debug_layer);
      resource::upgrade::OnInitDevice(&test.device);
      Run(&test);
      KeptBindings(&test);
      SampledClone(&test);
      resource::upgrade::OnDestroyDevice(&test.device);
      test.DebugMessages("destroy_device");
      debug_messages += test.debug_messages;
      // W10: utils holds nothing of the device after destroy_device (its objects would keep the device alive).
      test.info_queue.Reset();
      test.commands.native->ClearState();
      test.commands.native->Flush();
      test.full_screen.Reset();
      test.picture.Reset();
      test.texel.Reset();
      test.commands.native.Reset();
      const ULONG held = test.device.native.Reset();
      test.Check(held == 0u, "W10 device references left after destroy_device: " + std::to_string(held));
      failures += test.failures;
    }
    if (debug_layer) {
      std::printf("DEBUG TOTAL: %llu messages\n", debug_messages);
    }
    std::printf("%s (%d failed)\n", failures == 0 ? "All passed" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
  } catch (const std::exception& error) {
    std::printf("FAILED: %s\n", error.what());
    return 2;
  }
}
