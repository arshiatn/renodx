// When the add-on's Direct3D 11 objects are asked for and let go of, on the graphics card:
// 1. Textures that could not be made (anti-aliasing and its copy of the depth, AO filter, Light Bounce, screen-space shadows, the reflections' pyramid, hit
//    target and resolve, half-size particles, their edges and history, late light, smoke's map and light): asked for again 60 frames later,
//    then after 120 (ask_again.hpp), not at every frame or draw; one line in the log; another size at once, and then the refused one
//    at once again; nothing half made stays. The refused size is 20000 wide (Direct3D 11's limit is 16384), the refused resolve has
//    a format no compute shader can write (after its first texture was made); where the size is a real texture's, the device's
//    CreateTexture2D is this test's and says no memory (RefusingCreate).
// 2. Rays off for 15 s: the cut-out textures' pages are let go with the scene (a texture used again is the first one again).
// 3. The add-on unloads while the game's device lives: a cluster set still being made is waited for there, and the scene's objects
//    on the device are gone.
// run.ps1 -Faults builds it against copies of the headers without the cures: each row named there must FAIL.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <future>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/anti_aliasing.hpp"
#include "src/games/twattila/ao_filter.hpp"
#include "src/games/twattila/late_light.hpp"
#include "src/games/twattila/light_bounce.hpp"
#include "src/games/twattila/particle_layer.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/screen_space_shadows.hpp"
#include "src/games/twattila/smoke_map.hpp"
#include "src/games/twattila/ssr_hiz.hpp"

using Microsoft::WRL::ComPtr;

static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) const char* const NAME = "Object lives test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
}

namespace {

constexpr UINT REFUSED_WIDTH = 20000;
int failures = 0;

void Check(bool passed, const std::string& what) {
  std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
  if (!passed) {
    ++failures;
  }
}

// `prepare(refused)`: the feature's textures at a refused or at another, small size; `frame`: its own frame count.
template <typename Frame, typename Prepare>
void AskedAgain(const std::string& name, Frame* frame, const twattila::AskAgain& again, const Prepare& prepare) {
  log_lines.clear();
  bool none_made = true;
  std::vector<uint32_t> asked;
  for (const uint32_t frames : {0u, 0u, 59u, 1u, 119u, 1u}) {
    *frame += frames;
    none_made = !prepare(true) && none_made;
    asked.push_back(again.failures);
  }
  Check(none_made && asked == std::vector<uint32_t>{1, 1, 1, 2, 2, 3} && log_lines.size() == 1, name + ": what was refused is asked for again after 60 frames, then 120, one line");
  for (const std::string& line : log_lines) std::printf("  %s\n", line.c_str());
  const bool made = prepare(false);
  Check(made && prepare(false), name + ": another size is asked for at once and kept");
  log_lines.clear();
  Check(!prepare(true) && again.failures == 1 && log_lines.size() == 1, name + ": the refused size at once after another one");
}

// ID3D11Device::CreateTexture2D without memory for textures of `refused_format` (unknown: none).
using CreateTexture = HRESULT(__stdcall*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
CreateTexture real_create = nullptr;
DXGI_FORMAT refused_format = DXGI_FORMAT_UNKNOWN;
HRESULT __stdcall RefusingCreate(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
  if (refused_format != DXGI_FORMAT_UNKNOWN && desc->Format == refused_format) return E_OUTOFMEMORY;
  return real_create(self, desc, data, texture);
}

uint64_t late_frame = 0;
twattila::late_light::Textures late_textures;

}  // namespace

int main() {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::puts("FAIL: no device");
    return 1;
  }

  {
    namespace aa = twattila::anti_aliasing::internal;
    const auto prepare = [&](bool refused) { return aa::PrepareSize(device.Get(), (refused ? REFUSED_WIDTH : 64), 16, twattila::anti_aliasing::Method::TAA); };
    AskedAgain("anti-aliasing", &aa::runtime.frame, aa::runtime.objects.again, prepare);
    log_lines.clear();
    aa::ReleaseStorage();
    Check(!prepare(true) && log_lines.size() == 1, "anti-aliasing: the refused size again once it was off");
    aa::ReleaseStorage();
  }
  {
    namespace filter = twattila::ao_filter::internal;
    // The AO at half the size: the histories can be made at the refused size, the output can not.
    filter::runtime.tile = {.take = [](float) { return ComPtr<ID3D11ShaderResourceView>(); }, .scale = 2.f};
    const auto prepare = [&](bool refused) { return filter::Prepare(device.Get(), (refused ? REFUSED_WIDTH : 64), 16); };
    AskedAgain("AO filter", &filter::runtime.frame, filter::runtime.objects.again, prepare);
    Check(!filter::runtime.objects.history[0].texture && !filter::runtime.objects.filtered.texture, "AO filter: nothing half made stays");
    ComPtr<ID3D11Device> other;
    if (SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &other, nullptr, nullptr))) {
      log_lines.clear();
      Check(!filter::Prepare(other.Get(), REFUSED_WIDTH, 16) && log_lines.size() == 1, "AO filter: the refused size again on another device");
    }
    filter::runtime.objects = {};
  }
  {
    namespace bounce = twattila::light_bounce::internal;
    AskedAgain("Light Bounce", &bounce::runtime.frame, bounce::runtime.objects.again, [&](bool refused) {
      const D3D11_TEXTURE2D_DESC light = {.Width = (refused ? REFUSED_WIDTH : 64), .Height = 16, .MipLevels = 1, .ArraySize = 1,
                                          .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1}};
      return bounce::Prepare(context.Get(), device.Get(), light, light.Format, 1, false, {});
    });
    bounce::runtime.objects = {};
  }
  {
    namespace shadows = twattila::screen_space_shadows::internal;
    AskedAgain("screen-space shadows", &shadows::runtime.frame, shadows::runtime.objects.again, [&](bool refused) { return shadows::Prepare(device.Get(), (refused ? REFUSED_WIDTH : 64), 16); });
    shadows::runtime.objects = {};
  }
  {
    namespace ssr = twattila::ssr_hiz::internal;
    AskedAgain("reflections' pyramid", &ssr::runtime.frame, ssr::runtime.objects.again, [&](bool refused) { return ssr::Prepare(device.Get(), (refused ? REFUSED_WIDTH : 64), 16); });
    AskedAgain("reflections' hit target", &ssr::runtime.frame, ssr::runtime.objects.hit_again, [&](bool refused) { return ssr::PrepareHit(device.Get(), (refused ? REFUSED_WIDTH : 64), 16); });
    AskedAgain("reflections' resolve", &ssr::runtime.frame, ssr::runtime.objects.target_again, [&](bool refused) {
      return ssr::PrepareResolve(device.Get(), {.Width = 64, .Height = 16, .Format = (refused ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM)});
    });
    Check(!ssr::runtime.objects.reflection_copy && !ssr::runtime.objects.reflection_copy_srv, "reflections' resolve: nothing half made stays");
    ssr::runtime.objects = {};
  }
  {
    namespace layer = twattila::particle_layer::internal;
    // Two render pixels a texel: at the refused size the layer can be made and its full-size edges can not.
    layer::runtime.scale = 2.f;
    const auto prepare = [&](UINT width, DXGI_FORMAT edges_format) {
      return layer::Prepare(device.Get(), {.Width = width, .Height = 16, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT}, edges_format);
    };
    AskedAgain("half-size particles", &layer::runtime.frame, layer::runtime.objects.again,
               [&](bool refused) { return prepare((refused ? 2 * REFUSED_WIDTH : 64), DXGI_FORMAT_UNKNOWN); });
    AskedAgain("half-size particles' edges", &layer::runtime.frame, layer::runtime.objects.edges_again, [&](bool refused) {
      return prepare((refused ? REFUSED_WIDTH : 64), DXGI_FORMAT_D32_FLOAT_S8X24_UINT) && layer::runtime.objects.edges_target;
    });
    layer::runtime.objects = {};
  }

  auto** table = *reinterpret_cast<void***>(device.Get());
  constexpr size_t CREATE_TEXTURE_2D = 5;  // ID3D11DeviceVtbl
  DWORD protection = 0;
  if (VirtualProtect(&table[CREATE_TEXTURE_2D], sizeof(void*), PAGE_READWRITE, &protection) == FALSE) {
    std::puts("FAIL: the device's table");
    return 1;
  }
  real_create = reinterpret_cast<CreateTexture>(table[CREATE_TEXTURE_2D]);
  table[CREATE_TEXTURE_2D] = reinterpret_cast<void*>(&RefusingCreate);
  const auto make_target = [&](UINT width, DXGI_FORMAT format) {
    twattila::frame_history::Target target;
    twattila::frame_history::MakeTarget(device.Get(), width, 16, format, &target);
    return target;
  };
  const auto make_buffer = [&](UINT bytes, UINT bind_flags) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind_flags};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, nullptr, &buffer);
    return buffer;
  };
  const ComPtr<ID3D11Buffer> constants = make_buffer(4096, D3D11_BIND_CONSTANT_BUFFER);
  {
    namespace aa = twattila::anti_aliasing::internal;
    AskedAgain("anti-aliasing's depth", &aa::runtime.frame, aa::runtime.objects.depth_again, [&](bool refused) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = (refused ? 128u : 64u), .Height = 16, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = {.Count = 1},
                                         .BindFlags = D3D11_BIND_DEPTH_STENCIL};
      ComPtr<ID3D11Texture2D> depth;
      device->CreateTexture2D(&desc, nullptr, &depth);
      refused_format = (refused ? twattila::frame_history::DepthFormats(desc.Format).first : DXGI_FORMAT_UNKNOWN);
      const bool copied = aa::PrepareSize(device.Get(), desc.Width, desc.Height, twattila::anti_aliasing::Method::TAA) && aa::CopyDepth(device.Get(), context.Get(), depth.Get()) != nullptr;
      refused_format = DXGI_FORMAT_UNKNOWN;
      return copied;
    });
    aa::ReleaseStorage();
  }
  {
    namespace particles = twattila::particle_history;
    particles::History history;
    uint64_t frame = 0;
    AskedAgain("half-size particles' history", &frame, history.again, [&](bool refused) {
      const UINT width = (refused ? 128 : 64);
      const auto colour = make_target(width, DXGI_FORMAT_R16G16B16A16_FLOAT);
      const auto depth = make_target(width, DXGI_FORMAT_R32_FLOAT);
      refused_format = (refused ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_UNKNOWN);  // the last of its three
      const auto smoothed = particles::Resolve(context.Get(), {.colour = colour.srv.Get(), .depth = depth.srv.Get(), .camera = constants.Get(),
                                                               .viewport = {.Width = static_cast<float>(width), .Height = 16.f, .MaxDepth = 1.f}},
                                               frame, false, &history);
      refused_format = DXGI_FORMAT_UNKNOWN;
      return smoothed[0] != nullptr;
    });
    context->ClearState();
  }
  {
    namespace late = twattila::late_light::internal;
    const auto scrap = make_target(16, DXGI_FORMAT_R16G16B16A16_FLOAT);
    late_textures = {.depth_target = scrap.rtv.Get(), .surface_target = scrap.rtv.Get(), .visibility = scrap.srv.Get(),
                     // Only asked for, never written: the draw is left as it is before anything is bound.
                     .tint_target = reinterpret_cast<ID3D11UnorderedAccessView*>(scrap.srv.Get())};
    late::host.frame = [] {
      return twattila::late_light::Frame{.number = late_frame, .shadows_only = true, .traced = true, .occluded = true, .textures = late_textures};
    };
    late::host.whole_light = [](uint32_t) { return std::span<const uint8_t>(); };
    const auto prepare = [&](bool refused, DXGI_FORMAT format) {
      const UINT width = (refused ? 128 : 64);
      late_textures.width = width;
      late_textures.height = 16;
      const auto light = make_target(width, DXGI_FORMAT_R11G11B10_FLOAT);
      const D3D11_TEXTURE2D_DESC depth_desc = {.Width = width, .Height = 16, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT, .SampleDesc = {.Count = 1},
                                               .BindFlags = D3D11_BIND_DEPTH_STENCIL};
      ComPtr<ID3D11Texture2D> depth;
      ComPtr<ID3D11DepthStencilView> depth_target;
      device->CreateTexture2D(&depth_desc, nullptr, &depth);
      device->CreateDepthStencilView(depth.Get(), nullptr, &depth_target);
      const std::array<ID3D11RenderTargetView*, 4> targets = {nullptr, nullptr, nullptr, light.rtv.Get()};
      context->OMSetRenderTargets(4, targets.data(), depth_target.Get());
      refused_format = (refused ? format : DXGI_FORMAT_UNKNOWN);
      late::BeforeDraw(context.Get(), late::WATER_PIXEL_SHADERS[0], late::VERTEX_SHADERS[0].hash, renodx::utils::command_action::DrawArguments{});
      refused_format = DXGI_FORMAT_UNKNOWN;
      return late::objects.width == width && late::objects.made && late::objects.layers[0].light_copy.srv;
    };
    AskedAgain("late light", &late_frame, late::objects.again, [&](bool refused) { return prepare(refused, DXGI_FORMAT_R8_UNORM); });
    late::objects = {};
    AskedAgain("late light's water", &late_frame, late::objects.layers[0].again, [&](bool refused) { return prepare(refused, DXGI_FORMAT_R11G11B10_FLOAT); });
    late::objects = {};
    context->ClearState();
  }
  {
    namespace smoke = twattila::smoke_map::internal;
    auto& particles = twattila::rt_scene::internal::runtime;
    // Not a texture: the pass ends behind its map.
    const ComPtr<ID3D11Buffer> list = make_buffer(256, D3D11_BIND_SHADER_RESOURCE);
    const D3D11_SHADER_RESOURCE_VIEW_DESC list_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER, .Buffer = {.NumElements = 64}};
    ComPtr<ID3D11ShaderResourceView> list_view;
    device->CreateShaderResourceView(list.Get(), &list_desc, &list_view);
    particles.particle_stream.srv = list_view;
    particles.particles = 1;
    context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->PSSetConstantBuffers(2, 1, constants.GetAddressOf());
    smoke::runtime.sliders.strength = 1.f;
    AskedAgain("smoke's map", &smoke::runtime.frame, smoke::runtime.objects.map_again, [&](bool refused) {
      smoke::runtime.sliders.quality = (refused ? 2.f : 1.f);
      smoke::runtime.computed_frame = UINT64_MAX;
      refused_format = (refused ? DXGI_FORMAT_R16G16_TYPELESS : DXGI_FORMAT_UNKNOWN);
      twattila::smoke_map::Occlusion(context.Get(), nullptr, {}, list_view.Get());
      refused_format = DXGI_FORMAT_UNKNOWN;
      return smoke::runtime.objects.map_srv != nullptr;
    });
    // Behind its map, made at once at another quality than the refused one above: without a sun (the constants are 0) no puff is drawn into it.
    smoke::runtime.sliders.quality = 1.f;
    const auto dim = [&](UINT width, DXGI_FORMAT refused_now) {
      const auto depth = make_target(width, DXGI_FORMAT_R32_FLOAT);
      smoke::runtime.computed_frame = UINT64_MAX;
      refused_format = refused_now;
      const bool dimmed = twattila::smoke_map::Occlusion(context.Get(), nullptr, {}, depth.srv.Get()) != nullptr;
      refused_format = DXGI_FORMAT_UNKNOWN;
      return dimmed;
    };
    AskedAgain("smoke's light", &smoke::runtime.frame, smoke::runtime.objects.shade_again,
               [&](bool refused) { return dim((refused ? 128 : 64), (refused ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_UNKNOWN)); });
    smoke::runtime.objects.shade_again = {};  // the row above left it refused at this one's size
    AskedAgain("smoke's light on water", &smoke::runtime.frame, smoke::runtime.objects.late_again, [&](bool refused) {
      const UINT width = (refused ? 128 : 64);
      const auto depth = make_target(width, DXGI_FORMAT_R32_FLOAT);
      if (!dim(width, DXGI_FORMAT_UNKNOWN)) return false;
      refused_format = (refused ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_UNKNOWN);
      const bool lit = twattila::smoke_map::OnSurface(context.Get(), depth.srv.Get()) != nullptr;
      refused_format = DXGI_FORMAT_UNKNOWN;
      return lit;
    });
    smoke::runtime.objects = {};
    particles.particle_stream = {};
    particles.particles = 0;
    context->ClearState();
  }
  table[CREATE_TEXTURE_2D] = reinterpret_cast<void*>(real_create);
  VirtualProtect(&table[CREATE_TEXTURE_2D], sizeof(void*), protection, &protection);

  namespace scene = twattila::rt_scene;
  auto& runtime = scene::internal::runtime;
  auto& pages = twattila::hit_textures::pages;
  const auto make_view = [&] {
    const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_BC1_UNORM, .SampleDesc = {.Count = 1},
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateTexture2D(&desc, nullptr, &texture);
    device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
  };
  {
    const ComPtr<ID3D11ShaderResourceView> view = make_view();
    const uint32_t first = pages.Use(view.Get());
    const uint32_t second = pages.Use(make_view().Get());
    runtime.objects.device = device;
    runtime.known[1] = {};
    runtime.wanted_tick = GetTickCount64();
    scene::Update({});
    const uint32_t soon = pages.Use(view.Get());
    Check(first != HIT_TEXTURE_NONE && second != first && soon == first && runtime.objects.device && runtime.known.size() == 1,
          "rays just off: the pages and the scene stay");
    runtime.wanted_tick = GetTickCount64() - 16000;
    scene::Update({});
    Check(!runtime.objects.device && runtime.known.empty(), "rays off for 15 s: the scene is let go");
    // Only a writer that begins anew gives the second texture the first one's number.
    Check(pages.Use(make_view().Get()) == first, "rays off for 15 s: the cut-out textures' pages with it");
    pages.Reset();
  }
  {
    scene::InstallScene({}, {});
    std::atomic<bool> set_made = false;
    runtime.objects.device = device;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    ComPtr<ID3D11Buffer> captured;
    device->CreateBuffer(&desc, nullptr, &captured);
    runtime.objects.captured = captured;
    runtime.cluster_meshes[1].making = std::async(std::launch::async, [&set_made] {
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
      set_made = true;
      return scene::internal::SetMaking{};
    });
    scene::UninstallScene();
    captured->AddRef();
    Check(set_made && runtime.cluster_meshes.empty(), "the unload waits for a cluster set still being made and lets the meshes go");
    Check(captured->Release() == 1 && !runtime.objects.device, "the unload lets the scene's objects on the living device go");
  }
  std::printf("OBJECT LIVES: %s\n", (failures == 0 ? "ALL PASSED" : "FAILED"));
  return (failures == 0) ? 0 : 1;
}
