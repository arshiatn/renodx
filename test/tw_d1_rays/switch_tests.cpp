// Divinity: Original Sin EE with in-game Shadows or SSAO off (ray_tracing.hpp OnSunLight, game_switches.hpp) on the GPU: the
// game's own sun pass (0xCCCB7253, the census's bytes) drawn with what OnSunLight leaves bound, its light against the same
// pass handed the rays' sun (in every channel, as the shadow filter writes it) and AO with its switches on. The game's side
// of each case is as it draws: the switch in b0 off, no filter or SSAO blur in the frame, its texture not bound.
// 1. Both off: the rays' sun and AO are in the light. CONTROL: the pass without OnSunLight is far from it.
// 2. SSAO off alone, its strengths 0.5 and 0.7: the AO is, by those strengths; the shadow filter's mask (the rays', drawn in
//    its place) stays bound.
// 3. Shadows off alone, the same strengths: the sun is, both strengths stay the game's.
// 4. A level without sun shadows and AO of its own (no filter and no blur, the settings file with both on): the game's light.
// 5. Shadows off with Ray-Traced Shadows off, and SSAO off with Ray-Traced AO off: the game's light.
// 6. Every case: the game's b0, t5 and t6 are bound again after the draw.
// 7. The settings file: a changed one is read again; PointLightShadowsEnabled is another switch; no file is not off.
// 8. Every effect off (Update): the bounce's, the AO's and the sun mask's textures and the G-buffer's views are let go; Sun
//    Shadows on alone keeps its mask (CONTROL); on again: case 1's light.
// 9. SSAO's targets at half an odd render size (2351 x 1323), rounded down and up, are found; 1170 x 661 is not.
// 10. The guides before the trace (R-3049; bars before the first run, 12-25): Trace and OnSunLight over frames of two G-buffers and one of
//     another size. Drawn into the last frame's textures: whole and this frame's at the trace, not written again at the light. The first
//     frame, other textures, another size, after a frame without a sun pass: not at the trace, whole at the light. PLANTED FAULT, the
//     last frame's G-buffer taken for this one's: seen at the trace, put right at the light.
// 11. What glows (R-3078): OnSunLight's guides take the light from the pass's own t0 (GBuffer0) into the bridge's rr_diffuse_albedo,
//    RTXPT's mix within 2e-3, and the rays' diffuse guide stays the game's diffuse colour (t3).
// d1_switch.exe <the census's cso folder>.
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_guide_albedo.hpp"
#include "src/games/divinityoriginalsinenhanced/ray_tracing.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace rays = divinity::ray_tracing;
namespace switches = divinity::game_switches;
namespace core = twattila::rt_scene::internal;
namespace action = renodx::utils::command_action;

extern "C" __declspec(dllexport) const char* const NAME = "Divinity 1 switch test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

namespace {

constexpr UINT WIDTH = 1280;
constexpr UINT HEIGHT = 720;
constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
// The same shader on the same numbers from other buffers: float rounding alone.
constexpr float LIGHT_BAR = 1e-4f;
using Float4 = std::array<float, 4>;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
mock::Device game_device;
mock::CommandList cmd_list;

uint32_t random_state = 12345u;
float Random() {
  random_state = (random_state * 1664525u) + 1013904223u;
  return static_cast<float>(random_state >> 8) / 16777216.f;
}

ComPtr<ID3D11Texture2D> Texture(DXGI_FORMAT format, UINT width, UINT height, UINT bind, const void* data = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, data != nullptr ? &init : nullptr, &texture)));
  return texture;
}

ComPtr<ID3D11ShaderResourceView> View(ID3D11Texture2D* texture) {
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &view)));
  return view;
}

ComPtr<ID3D11RenderTargetView> Target(ID3D11Texture2D* texture) {
  ComPtr<ID3D11RenderTargetView> target;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(texture, nullptr, &target)));
  return target;
}

template <size_t COUNT>
ComPtr<ID3D11Buffer> Constants(const std::array<float, COUNT>& values) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = values.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &init, &buffer)));
  return buffer;
}

// The sun pass's $Globals as R1 recorded them, shaderProperties the case's.
ComPtr<ID3D11Buffer> Globals(const Float4& properties) {
  return Constants(std::array<float, 16>{properties[0], properties[1], properties[2], properties[3], 0.47485602f, -0.630985f, -0.6134897f, 348.15546f,
                                         0.f, 0.69709706f, -0.71697676f, 18.748789f, 0.8800634f, 0.34046075f, 0.33102077f, 306.04636f});
}

std::vector<Float4> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> read;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &read)));
  context->CopyResource(read.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<Float4> texels(PIXELS);
  for (UINT y = 0; y < HEIGHT; ++y) {
    std::memcpy(texels.data() + (size_t{y} * WIDTH), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), WIDTH * sizeof(Float4));
  }
  context->Unmap(read.Get(), 0);
  return texels;
}

// The largest difference of a colour; NaN when either has one.
float Largest(const std::vector<Float4>& a, const std::vector<Float4>& b) {
  float largest = 0.f;
  for (size_t i = 0; i < a.size(); ++i) {
    for (size_t channel = 0; channel < 3; ++channel) {
      const float difference = std::abs(a[i][channel] - b[i][channel]);
      if (std::isnan(difference)) return difference;
      largest = std::max(largest, difference);
    }
  }
  return largest;
}

// The game's settings file with its switches (its own form, the nodes the test needs).
void WriteSettings(const std::filesystem::path& path, int point_light_shadows, int shadows, int ssao) {
  std::ofstream file(path, std::ios::binary);
  const auto node = [&file](const char* key, int value) {
    file << "                <node id=\"ConfigEntry\">\r\n                    <attribute id=\"MapKey\" value=\"" << key
         << "\" type=\"22\" />\r\n                    <attribute id=\"Type\" value=\"0\" type=\"5\" />\r\n"
         << "                    <attribute id=\"Value\" value=\"" << value << "\" type=\"4\" />\r\n                </node>\r\n";
  };
  node("PointLightShadowsEnabled", point_light_shadows);
  node("SSAOEnabled", ssao);
  node("ShadowQuality", 0);
  node("ShadowsEnabled", shadows);
  node("TextureDetail", 0);
}

// The next look at the file finds it written (its time apart from the last one's, the wait over).
void LookAgain() {
  static int writes = 0;
  std::filesystem::last_write_time(switches::state.file, std::filesystem::file_time_type::clock::now() + std::chrono::seconds(++writes * 10));
  switches::state.checked = 0;
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc == 2);
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  game_device.native = device;
  cmd_list.owner = &game_device;
  cmd_list.native = context;
  REQUIRE(rays::internal::PrepareDevice(device.Get()));

  // The rays' sun and AO of this frame, in the bridge's textures.
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
  std::vector<uint8_t> sun(PIXELS);
  std::vector<uint8_t> ambient(PIXELS);
  std::vector<std::array<uint8_t, 4>> sun_mask(PIXELS);
  for (size_t i = 0; i < PIXELS; ++i) {
    sun[i] = static_cast<uint8_t>((i * 37) % 256);
    ambient[i] = static_cast<uint8_t>(64 + ((i * 11) % 192));
    sun_mask[i].fill(sun[i]);
  }
  bridge.rt_visibility.srv = View(Texture(DXGI_FORMAT_R8_UNORM, WIDTH, HEIGHT, D3D11_BIND_SHADER_RESOURCE, sun.data(), WIDTH).Get());
  bridge.rt_ambient.srv = View(Texture(DXGI_FORMAT_R8_UNORM, WIDTH, HEIGHT, D3D11_BIND_SHADER_RESOURCE, ambient.data(), WIDTH).Get());
  const auto whole_mask = View(Texture(DXGI_FORMAT_R8G8B8A8_UNORM, WIDTH, HEIGHT, D3D11_BIND_SHADER_RESOURCE, sun_mask.data(), WIDTH * 4).Get());

  // The sun pass: its shader, a vertex shader of its interface, a random G-buffer, R1's camera and light.
  std::ifstream file(std::filesystem::path(argv[1]) / "0xCCCB7253.ps_5_0.cso", std::ios::binary);
  const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  ComPtr<ID3D11PixelShader> sun_pass;
  REQUIRE(!code.empty() && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &sun_pass)));
  constexpr const char* VERTEX_SOURCE =
      "struct V { float4 position : SV_Position; float2 uv : TexCoord0; float3 ray : TexCoord1; };\n"
      "V main(uint id : SV_VertexID) { V v; v.uv = float2((id << 1) & 2, id & 2);\n"
      "  v.position = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1); v.ray = float3(v.uv - .5f, 1.f); return v; }\n";
  ComPtr<ID3DBlob> vertex_code;
  REQUIRE(SUCCEEDED(D3DCompile(VERTEX_SOURCE, std::strlen(VERTEX_SOURCE), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vertex_code, nullptr)));
  ComPtr<ID3D11VertexShader> vertex;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex)));
  std::array<ComPtr<ID3D11ShaderResourceView>, 5> gbuffer;
  for (size_t i = 0; i < gbuffer.size(); ++i) {
    std::vector<Float4> texels(PIXELS);
    for (auto& texel : texels) {
      texel = {Random(), Random(), Random(), Random()};
      if (i == 1) texel[0] = 5.f + (90.f * texel[0]);
    }
    gbuffer[i] = View(Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_SHADER_RESOURCE, texels.data(), WIDTH * sizeof(Float4)).Get());
  }
  std::array<float, 56> per_view = {};
  std::ranges::copy(std::array<float, 8>{348.15546f, 18.748796f, 306.04633f, 3.f, 200.f, 0.1f, WIDTH, HEIGHT}, per_view.begin() + 48);
  const auto view_constants = Constants(per_view);
  const auto frame_constants = Constants(std::array<float, 32>{-0.5f, 0.29765308f, 1.f, 1.f, 0.70710677f, 0.7011688f, 0.9658153f, 1.f, -0.49999994f, 1.f,
                                                               0.45908016f, 1.f, 0.25f, 0.25f, 0.25f, 0.f, 0.8147317f, 0.38890973f, 20.f, 1.f, 2.4831772f,
                                                               0.6523694f, 60.f, 10.f, 2.974176f, 1.f, -15.f, 10.f, 215.61876f, 0.0082251f, 0.48480964f,
                                                               -0.8746197f});
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, &sampler)));
  const auto lit = Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_RENDER_TARGET);
  const auto lit_target = Target(lit.Get());

  action::CommandContext<action::DrawArguments> command = {.cmd_list = &cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
  bool put_back = true;
  // The sun pass as the game draws it with `properties` in b0 and `occlusion` and `shadow` at t5 and t6, with the add-on's
  // OnSunLight before it and its callback after (`hooked`) or alone.
  const auto draw = [&](const Float4& properties, ID3D11ShaderResourceView* occlusion, ID3D11ShaderResourceView* shadow, bool hooked) {
    const auto globals = Globals(properties);
    const std::array<ID3D11ShaderResourceView*, 7> views = {gbuffer[0].Get(), gbuffer[1].Get(), gbuffer[2].Get(), gbuffer[3].Get(),
                                                            gbuffer[4].Get(), occlusion, shadow};
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
    context->ClearState();
    context->OMSetRenderTargets(1, lit_target.GetAddressOf(), nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex.Get(), nullptr, 0);
    context->PSSetShader(sun_pass.Get(), nullptr, 0);
    context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    context->PSSetConstantBuffers(0, 1, globals.GetAddressOf());
    context->PSSetConstantBuffers(12, 1, view_constants.GetAddressOf());
    context->PSSetConstantBuffers(13, 1, frame_constants.GetAddressOf());
    context->PSSetSamplers(0, 1, sampler.GetAddressOf());
    context->RSSetViewports(1, &viewport);
    if (hooked) {
      const auto result = rays::internal::OnSunLight(command);
      REQUIRE(!result.bypass);
      context->Draw(3, 0);
      if (result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
      ComPtr<ID3D11Buffer> bound_constants;
      std::array<ComPtr<ID3D11ShaderResourceView>, 2> bound;
      context->PSGetConstantBuffers(0, 1, &bound_constants);
      context->PSGetShaderResources(5, 1, &bound[0]);
      context->PSGetShaderResources(6, 1, &bound[1]);
      put_back = put_back && bound_constants == globals && bound[0].Get() == occlusion && bound[1].Get() == shadow;
    } else {
      context->Draw(3, 0);
    }
    return Read(lit.Get());
  };
  // A new frame with these rows on and nothing of the game's drawn yet.
  const auto next_frame = [](bool sun_shadows, bool ambient_occlusion) {
    {
      const std::unique_lock lock(rays::internal::state.mutex);
      rays::internal::state.settings = {.sun_shadows = sun_shadows, .ambient_occlusion = ambient_occlusion};
      rays::internal::state.render_size = {WIDTH, HEIGHT};
      ++rays::internal::state.frame;
    }
    const std::unique_lock lock(core::runtime.mutex);
    ++core::runtime.frame;
    core::runtime.traced_frame = core::runtime.frame;
  };

  const auto folder = std::filesystem::path(argv[0]).parent_path();
  switches::state.file = folder / "graphicSettings_test.lsx";
  WriteSettings(switches::state.file, 1, 0, 0);
  LookAgain();

  // 1.
  {
    const auto expected = draw({1.f, 1.f, 1.f, 1.f}, bridge.rt_ambient.srv.Get(), whole_mask.Get(), false);
    const auto today = draw({0.f, 1.f, 1.f, 0.f}, nullptr, nullptr, false);
    next_frame(true, true);
    const float gap = Largest(draw({0.f, 1.f, 1.f, 0.f}, nullptr, nullptr, true), expected);
    const float control = Largest(today, expected);
    std::printf("1. Shadows and SSAO off: the light against the rays' sun and AO %.3g (bar %.0e); CONTROL without the fix %.3g\n", gap, LIGHT_BAR, control);
    CHECK(gap <= LIGHT_BAR);
    CHECK(control > 0.1f);
  }

  // 2. The shadow filter drawn: the rays' sun in its mask, by OnShadowFilter.
  {
    const auto mask = Texture(DXGI_FORMAT_R8G8B8A8_UNORM, WIDTH, HEIGHT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const auto mask_view = View(mask.Get());
    next_frame(true, true);
    context->ClearState();
    const auto mask_target = Target(mask.Get());
    context->OMSetRenderTargets(1, mask_target.GetAddressOf(), nullptr);
    REQUIRE(rays::internal::OnShadowFilter(command).bypass);
    const auto light = draw({0.f, 0.5f, 0.7f, 1.f}, nullptr, mask_view.Get(), true);
    const float gap = Largest(light, draw({1.f, 0.5f, 0.7f, 1.f}, bridge.rt_ambient.srv.Get(), whole_mask.Get(), false));
    const float control = Largest(draw({0.f, 0.5f, 0.7f, 1.f}, nullptr, mask_view.Get(), false), light);
    std::printf("2. SSAO off alone, strengths 0.5 and 0.7: %.3g; CONTROL without the fix %.3g\n", gap, control);
    CHECK(gap <= LIGHT_BAR);
    CHECK(control > 0.05f);
  }

  // 3. SSAO's blur drawn (its half-size target), then the sun pass.
  {
    const auto half = Texture(DXGI_FORMAT_R16_UNORM, WIDTH / 2, HEIGHT / 2, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const auto half_view = View(half.Get());
    next_frame(true, true);
    context->ClearState();
    const auto half_target = Target(half.Get());
    context->OMSetRenderTargets(1, half_target.GetAddressOf(), nullptr);
    REQUIRE(!rays::internal::OnSsaoBlur(command).bypass);
    constexpr Float4 OPEN = {1.f, 1.f, 1.f, 1.f};
    context->ClearRenderTargetView(half_target.Get(), OPEN.data());
    const auto light = draw({1.f, 0.5f, 0.7f, 0.f}, half_view.Get(), nullptr, true);
    const float gap = Largest(light, draw({1.f, 0.5f, 0.7f, 1.f}, bridge.rt_ambient.srv.Get(), whole_mask.Get(), false));
    const float control = Largest(light, draw({1.f, 1.f, 1.f, 1.f}, bridge.rt_ambient.srv.Get(), whole_mask.Get(), false));
    // The forward materials read the AO from SSAO's half-size texture: the rays' stands there too, at most 1 where it was all open.
    D3D11_TEXTURE2D_DESC read_desc = {};
    half->GetDesc(&read_desc);
    read_desc.Usage = D3D11_USAGE_STAGING;
    read_desc.BindFlags = 0;
    read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> half_read;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&read_desc, nullptr, &half_read)));
    context->CopyResource(half_read.Get(), half.Get());
    D3D11_MAPPED_SUBRESOURCE half_mapped = {};
    REQUIRE(SUCCEEDED(context->Map(half_read.Get(), 0, D3D11_MAP_READ, 0, &half_mapped)));
    double half_mean = 0.0;
    for (UINT x = 0; x < WIDTH / 2; ++x) half_mean += static_cast<const uint16_t*>(half_mapped.pData)[x] / 65535.0 / (WIDTH / 2);
    context->Unmap(half_read.Get(), 0);
    std::printf("3. Shadows off alone, SSAO's strengths 0.5 and 0.7: %.3g; CONTROL strengths of 1 %.3g; the half-size AO's mean %.3f (open 1)\n", gap, control,
                half_mean);
    CHECK(half_mean < 0.9);
    CHECK(gap <= LIGHT_BAR);
    CHECK(control > 0.05f);
  }

  // 4. and 5.
  {
    const auto unshadowed = draw({0.f, 1.f, 1.f, 0.f}, nullptr, nullptr, false);
    next_frame(false, false);
    const float rows_off = Largest(draw({0.f, 1.f, 1.f, 0.f}, nullptr, nullptr, true), unshadowed);
    WriteSettings(switches::state.file, 0, 1, 1);
    LookAgain();
    next_frame(true, true);
    const float no_shade_of_its_own = Largest(draw({0.f, 1.f, 1.f, 0.f}, nullptr, nullptr, true), unshadowed);
    std::printf("4. a level without sun shadows and AO of its own: %.3g off the game's light; 5. the rays' rows off: %.3g\n", no_shade_of_its_own, rows_off);
    CHECK(no_shade_of_its_own <= LIGHT_BAR);
    CHECK(rows_off <= LIGHT_BAR);
  }

  // 6.
  std::printf("6. the game's b0, t5 and t6 bound again after every draw: %d\n", put_back ? 1 : 0);
  CHECK(put_back);

  // 7.
  {
    // SSAO's switch the other way round than Shadows', each read by its own name.
    const auto off = [](int point_light_shadows, int shadows) {
      WriteSettings(switches::state.file, point_light_shadows, shadows, 1 - shadows);
      LookAgain();
      const bool shadows_off = switches::ShadowsOff(L"");
      CHECK(switches::OcclusionOff(L"") == !shadows_off);
      return shadows_off;
    };
    const bool read = off(1, 0) && !off(0, 1) && off(0, 0) && !off(1, 1);
    const auto path = switches::state.file;
    REQUIRE(off(1, 0));
    switches::state = {.file = folder / "no such file.lsx"};
    const bool missing = switches::ShadowsOff(L"");
    std::error_code error;
    std::filesystem::remove(path, error);
    std::printf("7. the settings file: read %d, without one off %d\n", read ? 1 : 0, missing ? 1 : 0);
    CHECK(read);
    CHECK(!missing);
  }

  // 8.
  {
    auto& state = rays::internal::state;
    REQUIRE(state.sun_mask.texture && state.occlusion && state.occlusion_target);
    state.bounce.size = {WIDTH, HEIGHT};
    REQUIRE(rays::internal::MakeTexture(device.Get(), state.bounce.size, DXGI_FORMAT_R16G16B16A16_FLOAT, &state.bounce.traced));
    state.gbuffer = {gbuffer[0], gbuffer[1], gbuffer[2]};
    rays::Update({.sun_shadows = true});
    const bool mask_kept = state.sun_mask.texture && state.sun_mask_target && state.sun_mask_size[0] == WIDTH;
    rays::Update({});
    const bool bounce_gone = !state.bounce.traced.texture && state.bounce.size[0] == 0;
    const bool occlusion_gone = !state.occlusion && !state.occlusion_target;
    const bool mask_gone = !state.sun_mask.texture && !state.sun_mask_target && state.sun_mask_size[0] == 0;
    const bool gbuffer_gone = !state.gbuffer[0] && !state.gbuffer[1] && !state.gbuffer[2];
    WriteSettings(folder / "graphicSettings_test.lsx", 1, 0, 0);
    switches::state = {.file = folder / "graphicSettings_test.lsx"};
    LookAgain();
    const auto expected = draw({1.f, 1.f, 1.f, 1.f}, bridge.rt_ambient.srv.Get(), whole_mask.Get(), false);
    next_frame(true, true);
    const float gap = Largest(draw({0.f, 1.f, 1.f, 0.f}, nullptr, nullptr, true), expected);
    std::error_code error;
    std::filesystem::remove(folder / "graphicSettings_test.lsx", error);
    std::printf("8. every effect off: the bounce %s, the AO %s, the sun mask %s, the G-buffer's views %s; CONTROL Sun Shadows on: its mask %s; on again "
                "%.3g off case 1's light\n",
                (bounce_gone ? "gone" : "KEPT"), (occlusion_gone ? "gone" : "KEPT"), (mask_gone ? "gone" : "KEPT"), (gbuffer_gone ? "gone" : "KEPT"),
                (mask_kept ? "kept" : "GONE"), gap);
    CHECK(bounce_gone);
    CHECK(occlusion_gone);
    CHECK(mask_gone);
    CHECK(gbuffer_gone);
    CHECK(mask_kept);
    CHECK(gap <= LIGHT_BAR);
  }

  // 9.
  {
    const auto found = [](std::array<UINT, 2> render, UINT width, UINT height) {
      rays::internal::state.render_size = render;
      const auto target = Target(Texture(DXGI_FORMAT_R16_UNORM, width, height, D3D11_BIND_RENDER_TARGET).Get());
      context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
      const bool is_half = rays::internal::HalfSizeTarget(context.Get()) != nullptr;
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return is_half;
    };
    const bool rounded_down = found({2351, 1323}, 1175, 661);
    const bool rounded_up = found({2351, 1323}, 1176, 662);
    const bool even = found({3840, 2160}, 1920, 1080);
    const bool other = found({2351, 1323}, 1170, 661);
    std::printf("9. half of 2351 x 1323: 1175 x 661 %d, 1176 x 662 %d, 1170 x 661 %d; half of 3840 x 2160: %d\n", rounded_down ? 1 : 0, rounded_up ? 1 : 0,
                other ? 1 : 0, even ? 1 : 0);
    CHECK(rounded_down);
    CHECK(rounded_up);
    CHECK(even);
    CHECK(!other);
  }

  // 10.
  {
    auto& state = rays::internal::state;
    auto& view = divinity::upscaling::internal::state;
    constexpr UINT DRAWN_AND_READ = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    struct Set {
      std::array<UINT, 2> size;
      std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
      std::array<ComPtr<ID3D11RenderTargetView>, 4> targets;
      std::vector<Float4> guides;  // what its guides are
    };
    const auto make_set = [&](UINT width, UINT height) {
      Set set = {.size = {width, height}};
      std::vector<float> depth(size_t{width} * height);
      for (float& value : depth) value = 0.1f + (0.8f * Random());
      for (size_t i = 0; i < set.views.size(); ++i) {
        std::vector<Float4> texels(depth.size());
        for (auto& texel : texels) texel = {Random(), Random(), Random(), Random()};
        const auto texture = (i == 0) ? Texture(DXGI_FORMAT_R32_FLOAT, width, height, DRAWN_AND_READ, depth.data(), width * sizeof(float))
                                      : Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, width, height, DRAWN_AND_READ, texels.data(), width * sizeof(Float4));
        set.views[i] = View(texture.Get());
        set.targets[i] = Target(texture.Get());
      }
      return set;
    };
    const auto shared_texture = [&](DXGI_FORMAT format, UINT width, UINT height, twattila::dlaa_bridge::Texture* made) {
      made->texture = Texture(format, width, height, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
      made->srv = View(made->texture.Get());
      REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(made->texture.Get(), nullptr, made->uav.ReleaseAndGetAddressOf())));
    };
    shared_texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, &bridge.rt_positions);
    shared_texture(DXGI_FORMAT_R32G32B32A32_FLOAT, 16, 1, &bridge.rt_sun);
    shared_texture(DXGI_FORMAT_R8G8B8A8_UNORM, WIDTH, HEIGHT, &bridge.diffuse_albedo);
    shared_texture(DXGI_FORMAT_R8G8B8A8_UNORM, WIDTH, HEIGHT, &bridge.specular_albedo);
    shared_texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, &bridge.normals);
    shared_texture(DXGI_FORMAT_R8_UNORM, WIDTH, HEIGHT, &bridge.roughness);
    bridge.ray_tracing = true;
    bridge.guides = true;
    talesofarise::upscaling::SetUse({.ray_tracing = true, .guides = true});
    view.display = {WIDTH, HEIGHT};
    view.camera.view = {0.8f, 0.f, -0.6f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.6f, 0.f, 0.8f, 0.f, 0.f, 0.f, 0.f, 1.f};
    view.camera.projection = {1.f, 0.f, 0.f, 0.f, 0.f, 1.7777f, 0.f, 0.f, 0.f, 0.f, 1.f, -0.1f, 0.f, 0.f, 1.f, 0.f};
    view.camera.view_projection = {0.8f, 0.f, -0.6f, 0.f, 0.f, 1.7777f, 0.f, 0.f, 0.6f, 0.f, 0.8f, -0.1f, 0.6f, 0.f, 0.8f, 0.f};
    view.camera.info = {1000.f, 0.1f, WIDTH, HEIGHT};
    state.gbuffer = {};
    state.gbuffer_frame = UINT64_MAX;
    state.settings = {};
    ComPtr<ID3D11DeviceContext1> context1;
    REQUIRE(SUCCEEDED(context.As(&context1)));
    constexpr Float4 MARKER = {9.f, 9.f, 9.f, 9.f};
    // The normals in the guides, and whether anything wrote them since the marker.
    const auto written = [&](std::vector<Float4>* texels) {
      *texels = Read(bridge.normals.texture.Get());
      return std::ranges::any_of(*texels, [&](const Float4& texel) { return texel != MARKER; });
    };
    std::array<Set, 3> sets = {make_set(WIDTH, HEIGHT), make_set(WIDTH, HEIGHT), make_set(WIDTH / 2, HEIGHT / 2)};
    for (Set& set : sets) {
      context->ClearUnorderedAccessViewFloat(bridge.normals.uav.Get(), MARKER.data());
      rays::internal::WriteGuides(context.Get(), context1.Get(), set.views, view.camera, {}, set.size, nullptr);
      REQUIRE(written(&set.guides));
    }
    REQUIRE(sets[0].guides != sets[1].guides);
    struct Result {
      bool at_trace;
      bool right_at_trace;
      bool at_light;
      bool right_at_end;
    };
    // A frame: the game draws into the textures of `noted` (as SceneDraw notes them), then its passes read those of `drawn`.
    const auto frame = [&](const Set& drawn, const Set& noted, bool lit = true) {
      ++state.frame;
      view.camera_frame = ++view.frame;
      state.render_size = drawn.size;
      context->ClearState();
      std::array<ID3D11RenderTargetView*, 4> targets = {noted.targets[0].Get(), noted.targets[1].Get(), noted.targets[2].Get(), noted.targets[3].Get()};
      context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
      state.gbuffer_targets = twattila::gbuffer_views::BoundTargets(context.Get());
      state.gbuffer_targets_frame = state.frame;
      context->OMSetRenderTargets(0, nullptr, nullptr);
      context->ClearUnorderedAccessViewFloat(bridge.normals.uav.Get(), MARKER.data());
      context->PSSetConstantBuffers(13, 1, frame_constants.GetAddressOf());
      context->PSSetShaderResources(0, 1, drawn.views[0].GetAddressOf());
      rays::internal::Trace(context.Get(), context1.Get(), 0);
      Result result = {};
      std::vector<Float4> traced;
      std::vector<Float4> after;
      result.at_trace = written(&traced);
      result.right_at_trace = traced == drawn.guides;
      if (!lit) return result;
      context->ClearUnorderedAccessViewFloat(bridge.normals.uav.Get(), MARKER.data());
      std::array<ID3D11ShaderResourceView*, 5> read = {nullptr, drawn.views[0].Get(), drawn.views[1].Get(), drawn.views[2].Get(), drawn.views[3].Get()};
      context->PSSetShaderResources(0, static_cast<UINT>(read.size()), read.data());
      REQUIRE(!rays::internal::OnSunLight(command).bypass);
      result.at_light = written(&after);
      result.right_at_end = (result.at_light ? after : traced) == drawn.guides;
      return result;
    };
    const auto say = [](const char* name, const Result& result) {
      std::printf("10. %-40s at the trace %d (this frame's %d), at the light %d, this frame's at the end %d\n", name, result.at_trace, result.right_at_trace, result.at_light,
                  result.right_at_end);
      return result;
    };
    const auto early = [&](const char* name, const Result& result) {
      say(name, result);
      CHECK(result.at_trace && result.right_at_trace && !result.at_light && result.right_at_end);
    };
    const auto late = [&](const char* name, const Result& result) {
      say(name, result);
      CHECK(!result.at_trace && result.at_light && result.right_at_end);
    };
    const auto& [a, b, quarter] = sets;
    late("the first frame", frame(a, a));
    early("the same textures", frame(a, a));
    late("other textures", frame(b, b));
    early("those again", frame(b, b));
    late("another size", frame(quarter, quarter));
    early("that size again", frame(quarter, quarter));
    late("the first size again", frame(a, a));
    const Result unlit = say("no sun pass", frame(a, a, false));
    CHECK(unlit.at_trace && unlit.right_at_trace);
    late("after a frame without a sun pass", frame(a, a));
    const Result fault = say("PLANTED FAULT the last frame's taken", frame(b, a));
    CHECK(fault.at_trace && !fault.right_at_trace && fault.at_light && fault.right_at_end);
  }

  // 11.
  {
    auto& state = rays::internal::state;
    const auto guide = [](DXGI_FORMAT format) {
      twattila::dlaa_bridge::Texture made;
      made.texture = Texture(format, WIDTH, HEIGHT, D3D11_BIND_UNORDERED_ACCESS);
      REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav)));
      return made;
    };
    bridge.diffuse_albedo = guide(DXGI_FORMAT_R32G32B32A32_FLOAT);
    bridge.rr_diffuse_albedo = guide(DXGI_FORMAT_R32G32B32A32_FLOAT);
    bridge.specular_albedo = guide(DXGI_FORMAT_R32G32B32A32_FLOAT);
    bridge.normals = guide(DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.roughness = guide(DXGI_FORMAT_R8_UNORM);
    bridge.guides = true;
    talesofarise::upscaling::SetUse({.guides = true});
    // The game's G-buffer with nothing of the sky (t1, the linear depth), known light (t0) and known colours (t3).
    std::vector<Float4> lights(PIXELS);
    std::vector<Float4> colours(PIXELS);
    for (size_t i = 0; i < PIXELS; ++i) {
      lights[i] = {2.f * Random(), Random(), (i % 3 == 0) ? 0.f : Random(), 0.f};
      colours[i] = {Random(), Random(), Random(), 1.f};
    }
    const std::vector<Float4> depths(PIXELS, Float4{0.5f, 0.f, 0.f, 0.f});
    const auto game_gbuffer = gbuffer;
    const std::array<std::pair<size_t, const std::vector<Float4>*>, 3> known = {{{0, &lights}, {1, &depths}, {3, &colours}}};
    for (const auto& [slot, texels] : known) {
      gbuffer[slot] = View(Texture(DXGI_FORMAT_R32G32B32A32_FLOAT, WIDTH, HEIGHT, D3D11_BIND_SHADER_RESOURCE, texels->data(), WIDTH * sizeof(Float4)).Get());
    }
    next_frame(false, false);
    {
      auto& camera = divinity::upscaling::internal::state;
      const std::unique_lock lock(camera.mutex);
      camera.display = {WIDTH, HEIGHT};
      camera.camera_frame = camera.frame;
      camera.camera.view = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
      camera.camera.projection = camera.camera.view;
    }
    draw({1.f, 1.f, 1.f, 1.f}, bridge.rt_ambient.srv.Get(), whole_mask.Get(), true);
    const auto rays_guide = Read(bridge.diffuse_albedo.texture.Get());
    const auto own = Read(bridge.rr_diffuse_albedo.texture.Get());
    double glow_worst = 0.;
    for (size_t i = 0; i < PIXELS; ++i) {
      const auto wanted = tw_test::GlowAlbedo({colours[i][0], colours[i][1], colours[i][2]}, {lights[i][0], lights[i][1], lights[i][2]}, {1., 1., 1.});
      for (size_t channel = 0; channel < 3; ++channel) {
        const double difference = std::abs(own[i][channel] - wanted[channel]);
        glow_worst = std::max(glow_worst, std::isnan(difference) ? 1e9 : difference);
      }
    }
    // Black without a reflectance gets RrDiffuseAlbedo's 0.0001.
    const float rays_guide_gap = Largest(rays_guide, colours);
    std::printf("11. what glows: Ray Reconstruction's own diffuse guide within %.2e of RTXPT's mix, the rays' within %.2e of the game's diffuse colour\n",
                glow_worst, rays_guide_gap);
    CHECK(glow_worst <= 2e-3);
    CHECK(rays_guide_gap <= 1.1e-4f);
    gbuffer = game_gbuffer;
    talesofarise::upscaling::SetUse({});
    bridge.guides = false;
    bridge.rr_diffuse_albedo = {};
    state.gbuffer = {};
    state.glow.Reset();
    state.gbuffer_frame = UINT64_MAX;
  }

  std::printf("%s\n", failures == 0 ? "PASS" : "FAILED");
  return failures == 0 ? 0 : 1;
}
