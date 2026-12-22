// Our AO on the game's ambient with no bounce traced (R-2385 W6, the add-on's side): rt_scene.hpp OnMultiBounceDraw itself on a
// D3D11 device with ReShade's command list mocked, its conditions set in the modules it asks. And the one-time move of a saved
// Ray-Traced Light Bounce Range. The patched shader's picture is test/tw_ambient_sites part 4's.
//
// The bars (written before the first run):
//  1. Global Illumination Off, our AO in the pass's target this frame, a main view's sun draw patched for it, no paths in the
//     ambient's place: t51 is a texel that reads (0, 1) at the draw, and empty after it (its finalize callback).
//  2. Each of those not so, alone: t51 stays as it was, nothing to finalize.
//  3. The texel is made once a device, and a destroyed device's end lets go every reference to it (its count as before the draw).
//  4. A preset saved at exactly 50 m loses the row once; 30 m and 200 m stay; a 50 m saved after that stays.
// tests.exe; exit 0 = every bar holds.
#define RENODX_TW_TRACED_GI_FORM

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "tw_multi_bounce_ao";

static std::map<std::string, std::string> config;  // section / key

extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
// As ReShade's (source/addon.cpp): one element and its null, the size the count copied.
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value, size_t* size) {
  const auto found = config.find(std::string(section) + "/" + key);
  if (found == config.end()) {
    *size = 0;
    return false;
  }
  if (value == nullptr) {
    *size = found->second.size() + 1;
  } else if (*size != 0) {
    *size = found->second.copy(value, *size - 1);
    value[*size] = '\0';
  }
  return true;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char* section, const char* key, const char* value) {
  if (value == nullptr) {
    config.erase(std::string(section) + "/" + key);
  } else {
    config[std::string(section) + "/" + key] = value;
  }
}
}

using Microsoft::WRL::ComPtr;
namespace rt = twattila::rt_scene;
namespace shadows = twattila::screen_space_shadows;
namespace action = renodx::utils::command_action;

static int failures = 0;
static void Bar(int bar, bool passed, const std::string& what) {
  failures += passed ? 0 : 1;
  std::printf("%s bar %d: %s\n", passed ? "PASS" : "FAIL", bar, what.c_str());
}

int main() {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const auto adapter = tw_test::Adapter();
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("SETUP FAILED: a D3D11.1 device\n");
    return 2;
  }
  mock::Device mock_device;
  mock_device.native = device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;

  constexpr UINT SLOT = shadows::internal::AMBIENT_SLOT;
  constexpr uint32_t PATCHED = 0xB6DA03C5;
  const twattila::light_bounce::SunDraw row = {.shader_hash = PATCHED};
  const twattila::light_bounce::SunDraw other_row = {.shader_hash = 0x12345678};
  // The conditions as a frame with Global Illumination Off and GT-VBAO has them.
  const auto all_hold = [&] {
    context->ClearState();
    const D3D11_VIEWPORT viewport = {0.f, 0.f, 64.f, 36.f, 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    twattila::frame_history::render_width = 64;
    twattila::frame_history::render_height = 36;
    twattila::frame_history::tonemapped = false;
    rt::multi_bounce_ao = true;
    rt::internal::runtime.paths_replace = false;
    twattila::ao_pass::internal::runtime.ours_frame = twattila::ao_pass::internal::runtime.frame;
    shadows::internal::runtime.ambient_patched[PATCHED] = false;
  };
  ComPtr<ID3D11ShaderResourceView> at_draw;
  ComPtr<ID3D11ShaderResourceView> after;
  // The draw as the add-on's commands run it: the callback, the draw, its finalize callback. True: it has one.
  const auto draw = [&](const twattila::light_bounce::SunDraw& sun) {
    action::CommandContext<action::DrawArguments> command = {.cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &sun};
    const auto result = rt::OnMultiBounceDraw.template operator()<twattila::light_bounce::SunDraw>(command);
    context->PSGetShaderResources(SLOT, 1, at_draw.ReleaseAndGetAddressOf());
    if (result.finalize_callback) {
      result.finalize_callback(command, nullptr);
    }
    context->PSGetShaderResources(SLOT, 1, after.ReleaseAndGetAddressOf());
    return static_cast<bool>(result.finalize_callback);
  };

  all_hold();
  const bool finalized = draw(row);
  std::array<float, 2> texel = {};
  if (at_draw) {
    ComPtr<ID3D11Resource> resource;
    at_draw->GetResource(&resource);
    D3D11_TEXTURE2D_DESC desc = {};
    ComPtr<ID3D11Texture2D> texture, staging;
    resource.As(&texture);
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&desc, nullptr, &staging);
    context->CopyResource(staging.Get(), texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::memcpy(texel.data(), mapped.pData, sizeof(texel));
      context->Unmap(staging.Get(), 0);
    }
  }
  Bar(1, finalized && texel == std::array<float, 2>{0.f, 1.f} && !after, "every condition: t51 reads (0, 1) at the draw, empty after it");
  const ComPtr<ID3D11ShaderResourceView> first = at_draw;
  draw(row);
  Bar(3, first != nullptr && at_draw == first, "the texel is made once");

  // Another view at t51 before the draw: what is not touched stays.
  const D3D11_TEXTURE2D_DESC other_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> other_texture;
  ComPtr<ID3D11ShaderResourceView> other;
  device->CreateTexture2D(&other_desc, nullptr, &other_texture);
  device->CreateShaderResourceView(other_texture.Get(), nullptr, &other);
  struct Case {
    const char* name;
    std::function<void()> set;
    const twattila::light_bounce::SunDraw* sun;
  };
  const std::vector<Case> cases = {
      {"a bounce traced or searched", [] { rt::multi_bounce_ao = false; }, &row},
      {"another view", [] { twattila::frame_history::render_width = 65; }, &row},
      {"after the tone mapper", [] { twattila::frame_history::tonemapped = true; }, &row},
      {"the paths in the ambient's place", [] { rt::internal::runtime.paths_replace = true; }, &row},
      {"the game's AO this frame", [] { twattila::ao_pass::internal::runtime.ours_frame = twattila::ao_pass::internal::runtime.frame + 1; }, &row},
      {"a sun shader not patched for it", [] {}, &other_row},
  };
  for (const Case& one : cases) {
    all_hold();
    context->PSSetShaderResources(SLOT, 1, other.GetAddressOf());
    one.set();
    const bool touched = draw(*one.sun);
    Bar(2, !touched && at_draw == other && after == other, std::string(one.name) + ": t51 as it was");
  }

  // The device's end.
  all_hold();
  draw(row);
  at_draw.Reset();
  after.Reset();
  context->ClearState();
  ID3D11ShaderResourceView* const held = first.Get();
  held->AddRef();
  const ULONG with = held->Release();
  rt::OnDestroyDevice(&mock_device);
  held->AddRef();
  const ULONG without = held->Release();
  Bar(3, with == without + 1 && !rt::internal::runtime.ambient_kept && !rt::internal::runtime.ambient_kept_device, "the device's end lets the texel and the device go");

  // The saved range.
  const std::string global = renodx::utils::settings::global_name;
  const std::string key = "/RayTracedLightBounceRange";
  config = {{global + "-preset1" + key, "50"}, {global + "-preset2" + key, "30"}, {global + "-preset3" + key, "200"}};
  const auto append = [] {
    std::vector<renodx::utils::settings::Setting*> settings;
    static rt::Sliders sliders;
    static twattila::feature_settings::AaSliders aa;
    rt::AppendSettings(&settings, &sliders, &aa);
    const auto range = std::ranges::find(settings, std::string("RayTracedLightBounceRange"), &renodx::utils::settings::Setting::key);
    return range != settings.end() && (*range)->default_value == 1000.f && (*range)->max == 1000.f;
  };
  const bool row_right = append();
  Bar(4, row_right && !config.contains(global + "-preset1" + key) && config[global + "-preset2" + key] == "30" && config[global + "-preset3" + key] == "200",
      "a saved 50 m goes to the new default (1000 m), 30 and 200 m stay");
  config[global + "-preset1" + key] = "50";
  append();
  Bar(4, config[global + "-preset1" + key] == "50", "once: a 50 m saved after that stays");

  std::printf("%s: %d failed\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
