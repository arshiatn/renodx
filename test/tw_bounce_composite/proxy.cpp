// Bar 12 of the Light Bounce composite's test (tests.cpp): the light buffer's twin taken back under the real ReShade, whose proxy
// stands between a texture and its device (ID3D11Texture2D::GetDevice gives the proxy; reshade d3d11_resource.cpp:13-32), with
// the resource upgrade's own events. proxy.exe <ReShade64.dll beside it, named d3d11.dll>. Nothing is drawn.
//  12a. After SwitchTwin and TakeTwinBack(true) the game's R11G11B10 buffer holds the twin's light, not the light of the moment
//       the twin was switched on (amb_fix_review S1: the copy went through the proxy, so through the upgrade, which drops it).
//  12b. A device that ends with the twin still on takes it along and ends once.
#define RENODX_TW_TRACED_GI_FORM
#define ImTextureID ImU64

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "src/games/twattila/light_bounce.hpp"
#include "src/utils/resource_upgrade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Light Bounce twin test";

using Microsoft::WRL::ComPtr;
namespace module = twattila::light_bounce::internal;
namespace upgrade = renodx::utils::resource::upgrade;

static ID3D11Device* native_device = nullptr;
static int ended = 0;
static renodx::utils::resource::ResourceUpgradeInfo rule = {
    .old_format = reshade::api::format::r11g11b10_float,
    .new_format = reshade::api::format::r16g16b16a16_float,
    .ignore_size = true,
    .use_resource_view_cloning = true,
    .use_resource_view_hot_swap = true,
    .usage_set = static_cast<uint32_t>(reshade::api::resource_usage::unordered_access),
};

static void OnInitDevice(reshade::api::device* device) {
  native_device = reinterpret_cast<ID3D11Device*>(device->get_native());
  upgrade::SetUpgradeInfos(device, {&rule, 1});
}

static void OnDestroyDevice(reshade::api::device* device) {
  ++ended;
  twattila::light_bounce::OnDestroyDevice(device);
}

static int failures = 0;
static void Bar(bool passed, const char* what) {
  failures += passed ? 0 : 1;
  std::printf("%s bar 12: %s\n", passed ? "PASS" : "FAIL", what);
}

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const HMODULE d3d11 = LoadLibraryW(L"d3d11.dll");
  if (!reshade::register_addon(GetModuleHandleW(nullptr))) {
    std::printf("SETUP FAILED: d3d11.dll beside this program is not ReShade\n");
    return 2;
  }
  upgrade::use_resource_cloning = true;
  upgrade::Use(DLL_PROCESS_ATTACH);
  reshade::register_event<reshade::addon_event::init_device>(OnInitDevice);
  reshade::register_event<reshade::addon_event::destroy_device>(OnDestroyDevice);

  ID3D11Device* game = nullptr;
  ID3D11DeviceContext* game_context = nullptr;
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  const auto create = reinterpret_cast<decltype(&D3D11CreateDevice)>(GetProcAddress(d3d11, "D3D11CreateDevice"));
  if (FAILED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &game, nullptr, &game_context)) || native_device == nullptr) {
    std::printf("SETUP FAILED: no device under ReShade\n");
    return 2;
  }
  {
    constexpr D3D11_TEXTURE2D_DESC DESC = {64, 40, 1, 1, DXGI_FORMAT_R11G11B10_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
                                           D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
    ComPtr<ID3D11Texture2D> light;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11DeviceContext> native;
    native_device->GetImmediateContext(&native);
    game->CreateTexture2D(&DESC, nullptr, &light);
    game->CreateRenderTargetView(light.Get(), nullptr, &target);
    game->CreateShaderResourceView(light.Get(), nullptr, &view);
    constexpr std::array<float, 4> OLD = {0.25f, 0.5f, 1.f, 1.f};
    game_context->ClearRenderTargetView(target.Get(), OLD.data());

    const auto switch_on = [&] {
      const std::unique_lock lock(module::runtime.mutex);
      module::runtime.twin = {};
      module::SwitchTwin(native.Get(), native_device, light.Get());
      return module::runtime.twin.texture != nullptr;
    };
    const auto holds = [&](const std::array<float, 4>& wanted) {
      D3D11_TEXTURE2D_DESC desc = DESC;
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> copy;
      native_device->CreateTexture2D(&desc, nullptr, &copy);
      native->CopyResource(copy.Get(), light.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      native->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped);
      uint32_t texel = 0;
      std::memcpy(&texel, mapped.pData, sizeof(texel));
      native->Unmap(copy.Get(), 0);
      // Powers of two: an exponent (bias 15) alone, 6 + 5, 6 + 5 and 5 + 5 bits.
      const auto bits = [](float value) { return (std::bit_cast<uint32_t>(value) >> 23) - 127u + 15u; };
      const uint32_t expected = (bits(wanted[0]) << 6) | (bits(wanted[1]) << 17) | (bits(wanted[2]) << 27);
      std::printf("  the game's buffer holds %08X, wanted %08X\n", texel, expected);
      return texel == expected;
    };
    if (!holds(OLD) || !switch_on()) {
      std::printf("SETUP FAILED: the twin is not on\n");
      return 2;
    }
    constexpr std::array<float, 4> LATER = {2.f, 4.f, 8.f, 1.f};
    native->ClearUnorderedAccessViewFloat(module::runtime.twin.write.Get(), LATER.data());
    {
      const std::unique_lock lock(module::runtime.mutex);
      module::TakeTwinBack(true);
    }
    Bar(holds(LATER), "under ReShade the game's buffer holds the light its twin had when it was taken back");
    if (!switch_on()) {
      std::printf("SETUP FAILED: the twin is not on again\n");
      return 2;
    }
  }
  // The device's end run twice crashes: that is this bar's fault, said as one.
  SetUnhandledExceptionFilter([](EXCEPTION_POINTERS*) -> LONG {
    std::printf("FAIL bar 12: the device's end crashed, its destroy_device event came %d time(s)\n", ended);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 1);
    return EXCEPTION_EXECUTE_HANDLER;
  });
  game_context->Release();
  game->Release();
  Bar(ended == 1 && module::runtime.twin.texture == nullptr, "the device ends once and takes the twin that was still on along");
  std::printf("%s: %d failed\n", failures == 0 ? "PASS" : "FAIL", failures);
  std::fflush(stdout);
  return failures == 0 ? 0 : 1;
}
