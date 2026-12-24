// When the add-on's Direct3D 11 objects are asked for and let go of, on the graphics card:
// 1. Textures that could not be made (anti-aliasing, AO filter, Light Bounce, screen-space shadows, the reflections' pyramid, hit
//    target and resolve): asked for once at a size, not at every frame or draw; one line in the log; again at another size, and
//    then again at the refused one; nothing half made stays. The refused size is 20000 wide (Direct3D 11's limit is 16384), the
//    refused resolve has a format no compute shader can write (after its first texture was made).
// 2. Rays off for 15 s: the cut-out textures' pages are let go with the scene (a texture used again is the first one again).
// 3. The add-on unloads while the game's device lives: a cluster set still being made is waited for there, and the scene's objects
//    on the device are gone.
// run.ps1 -Faults builds it against copies of the headers without the cures: each row named there must FAIL.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/anti_aliasing.hpp"
#include "src/games/twattila/ao_filter.hpp"
#include "src/games/twattila/light_bounce.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/screen_space_shadows.hpp"
#include "src/games/twattila/ssr_hiz.hpp"

using Microsoft::WRL::ComPtr;

static std::vector<std::string> log_lines;
extern "C" {
__declspec(dllexport) const char* const NAME = "Object lives test";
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

// `prepare(refused)`: the feature's textures at a refused or a small size.
template <typename Prepare>
void AskedOnce(const std::string& name, const Prepare& prepare) {
  log_lines.clear();
  const bool first = prepare(true);
  const bool second = prepare(true);
  Check(!first && !second && log_lines.size() == 1, name + ": a refused size is asked for once, one line");
  for (const std::string& line : log_lines) std::printf("  %s\n", line.c_str());
  const bool made = prepare(false);
  Check(made && prepare(false), name + ": another size is asked for and kept");
  log_lines.clear();
  Check(!prepare(true) && log_lines.size() == 1, name + ": the refused size again after another one");
}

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
    AskedOnce("anti-aliasing", prepare);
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
    AskedOnce("AO filter", prepare);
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
    AskedOnce("Light Bounce", [&](bool refused) {
      const D3D11_TEXTURE2D_DESC light = {.Width = (refused ? REFUSED_WIDTH : 64), .Height = 16, .MipLevels = 1, .ArraySize = 1,
                                          .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1}};
      return bounce::Prepare(context.Get(), device.Get(), light, light.Format, 1, false, {});
    });
    bounce::runtime.objects = {};
  }
  {
    namespace shadows = twattila::screen_space_shadows::internal;
    AskedOnce("screen-space shadows", [&](bool refused) { return shadows::Prepare(device.Get(), (refused ? REFUSED_WIDTH : 64), 16); });
    shadows::runtime.objects = {};
  }
  {
    namespace ssr = twattila::ssr_hiz::internal;
    AskedOnce("reflections' pyramid", [&](bool refused) { return ssr::Prepare(device.Get(), (refused ? REFUSED_WIDTH : 64), 16); });
    AskedOnce("reflections' hit target", [&](bool refused) { return ssr::PrepareHit(device.Get(), (refused ? REFUSED_WIDTH : 64), 16); });
    AskedOnce("reflections' resolve", [&](bool refused) {
      return ssr::PrepareResolve(device.Get(), {.Width = 64, .Height = 16, .Format = (refused ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM)});
    });
    Check(!ssr::runtime.objects.reflection_copy && !ssr::runtime.objects.reflection_copy_srv, "reflections' resolve: nothing half made stays");
    ssr::runtime.objects = {};
  }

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
    Check(first != twattila::hit_textures::HIT_TEXTURE_NONE && second != first && soon == first && runtime.objects.device && runtime.known.size() == 1,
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
