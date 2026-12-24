// Divinity: Original Sin EE's built add-on under a real ReShade (dxgi.dll beside this exe; run.ps1 stages both), on the graphics
// card, with the game's own compiled shaders: what no shader test reaches, the targets each draw gets.
// EoCApp.exe <the game's compiled shaders>, RENODX_TW_SET as in SETTINGS (the add-on changes its rows by it).
// 1. The light shafts' last pass (0x47E69078) draws a light of 3 into an RGBA8 target, a second pass reads that: 3 in the HDR modes,
//    1 in Rendering Mode SDR (the game's cut), 3 again back in HDR. The planted fault: what the HDR modes read held against SDR's
//    rule must fail (before the fix SDR took their way).
// 2. The lamps' pass (0xD39E39C8; a white wall 1 before a light of radius 10: .9) into a float target: Local Light Intensity 1, 2
//    and 0 times one light. The planted fault: the party's row (Player Light Intensity) must not move it.
//    The party's pass (0x2F56D195: the same light, unshadowed in a shadow cube that ends at 3): Player Light Intensity 2 is twice
//    one light. The planted fault: the lamps' row must not move it.
// 3. CombineUI (0x20163A55) over a black back buffer: white with UI Off (Screenshots) off, black with it on.
// EoCApp.exe <shaders> helper (the helper next to this exe): the upscaler's textures while it is off.
// 4. A frame as the game's (its PerView camera at the display's size, the sun's pass 0xCCCB7253 with the linear depth, noise
//    through the tone mapper 0x30A1D40D): Anti-Aliasing on DLSS changes the scene (a picture came); off, the noise stays as it
//    is and this process's video memory falls by the bridge's four textures at least (colour, depth, motion, result: 24
//    bytes a pixel); on again, a picture again. The planted fault: an add-on that keeps them (run.ps1 -Addon) must fail on the
//    memory alone.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

constexpr UINT WIDTH = 1280;
constexpr UINT HEIGHT = 720;
// The seconds from the first present, a row, its value; each step is read half a second after its change.
constexpr const char* SETTINGS = "1:rendering_mode=1;2:rendering_mode=0;3:rendering_mode=1;4:local_light=2;5:local_light=0;6:player_light=2;7:ui_off=1";
constexpr std::string_view VERTEX_SHADER = R"(
void main(uint id : SV_VertexID, out float4 position : SV_Position, out float4 a : TEXCOORD0, out float4 b : TEXCOORD1, out float4 c : TEXCOORD2) {
  position = float4(id == 2 ? 3.f : -1.f, id == 1 ? 3.f : -1.f, 0.f, 1.f);  // clockwise: a front face
  a = float4(0.f, 0.f, 1.f, 1.f);
  b = float4(0.f, 0.f, 2.f, 1.f);
  c = 0.f;
})";
constexpr std::string_view READ_SHADER = "Texture2D t : register(t0); float4 main(float4 p : SV_Position) : SV_Target { return t.Load(int3(p.xy, 0)); }";

struct Step {
  float shaft = -1.f;
  float lamp = -1.f;
  float party = -1.f;
  float interface_white = -1.f;
};

static int failures = 0;
static void Check(bool good, std::string_view what) {
  std::printf("%s %s\n", (good ? "ok  " : "FAIL"), std::string(what).c_str());
  if (!good) ++failures;
}

int main(int argc, char** argv) {
  if (argc != 2 && argc != 3) return 2;
  const bool helper_mode = argc == 3;
  SetEnvironmentVariableA("RENODX_TW_SET", (helper_mode ? "0:AntiAliasing=0" : SETTINGS));
  if (helper_mode) {
    // The add-on then reads renodx_set_now next to this exe (test_hooks.hpp); no recording: none is asked for a frame.
    SetEnvironmentVariableA("RENODX_TW_RECORD", "no_recording");
  }
  const HWND window = CreateWindowExW(0, L"STATIC", L"Divinity 1 add-on test", WS_POPUP, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, nullptr, nullptr);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<IDXGISwapChain> swap_chain;
  const DXGI_SWAP_CHAIN_DESC chain_desc = {
      .BufferDesc = {.Width = WIDTH, .Height = HEIGHT, .Format = DXGI_FORMAT_R8G8B8A8_UNORM},
      .SampleDesc = {.Count = 1},
      .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
      .BufferCount = 2,
      .OutputWindow = window,
      .Windowed = TRUE,
      .SwapEffect = DXGI_SWAP_EFFECT_DISCARD,
  };
  if (FAILED(D3D11CreateDeviceAndSwapChain(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &chain_desc,
                                           &swap_chain, &device, nullptr, &context))) {
    std::printf("FAIL no device\n");
    return 1;
  }
  const auto compile = [](std::string_view source, const char* target) {
    ComPtr<ID3DBlob> code;
    D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, 0, 0, &code, nullptr);
    return code;
  };
  const auto vertex_code = compile(VERTEX_SHADER, "vs_5_0");
  const auto read_code = compile(READ_SHADER, "ps_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> read_shader;
  device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex_shader);
  device->CreatePixelShader(read_code->GetBufferPointer(), read_code->GetBufferSize(), nullptr, &read_shader);
  const auto game_shader = [&](uint32_t hash) {
    std::ifstream file(std::filesystem::path(argv[1]) / std::format("0x{:08X}.ps_5_0.cso", hash), std::ios::binary);
    const std::vector<char> code{std::istreambuf_iterator<char>(file), {}};
    ComPtr<ID3D11PixelShader> shader;
    device->CreatePixelShader(code.data(), code.size(), nullptr, &shader);
    return shader;
  };
  const auto shaft_shader = game_shader(0x47E69078);
  const auto lamp_shader = game_shader(0xD39E39C8);
  const auto party_shader = game_shader(0x2F56D195);
  const auto interface_shader = game_shader(0x20163A55);
  if (!vertex_shader || !read_shader || !shaft_shader || !lamp_shader || !party_shader || !interface_shader) {
    std::printf("FAIL no shaders\n");
    return 1;
  }

  struct Picture {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11RenderTargetView> target;
  };
  const auto make = [&](DXGI_FORMAT format, bool is_target, std::array<float, 4> value) {
    std::vector<float> texels;
    for (UINT texel = 0; texel < WIDTH * HEIGHT; ++texel) texels.insert(texels.end(), value.begin(), value.end());
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH,
                                       .Height = HEIGHT,
                                       .MipLevels = 1,
                                       .ArraySize = 1,
                                       .Format = format,
                                       .SampleDesc = {.Count = 1},
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | (is_target ? UINT{D3D11_BIND_RENDER_TARGET} : 0u)};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = WIDTH * 16};
    Picture picture;
    device->CreateTexture2D(&desc, (is_target ? nullptr : &data), &picture.texture);
    device->CreateShaderResourceView(picture.texture.Get(), nullptr, &picture.view);
    if (is_target) device->CreateRenderTargetView(picture.texture.Get(), nullptr, &picture.target);
    return picture;
  };
  constexpr DXGI_FORMAT FLOAT4 = DXGI_FORMAT_R32G32B32A32_FLOAT;
  const Picture three = make(FLOAT4, false, {3.f, 3.f, 3.f, 1.f});
  const Picture zero = make(FLOAT4, false, {0.f, 0.f, 0.f, 0.f});
  const Picture white = make(FLOAT4, false, {1.f, 1.f, 1.f, 1.f});
  const Picture half = make(FLOAT4, false, {0.5f, 0.5f, 0.5f, 0.f});
  const Picture shafts = make(DXGI_FORMAT_R8G8B8A8_UNORM, true, {});
  const Picture result = make(FLOAT4, true, {});
  auto staging_desc = D3D11_TEXTURE2D_DESC{};
  result.texture->GetDesc(&staging_desc);
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&staging_desc, nullptr, &staging);
  // The nearest thing to the light on every side (r: its distance, g: that squared) is 3 away, behind the wall.
  const std::vector<float> cube_texel = {3.f, 9.f, 0.f, 0.f};
  const D3D11_TEXTURE2D_DESC cube_desc = {.Width = 1,
                                          .Height = 1,
                                          .MipLevels = 1,
                                          .ArraySize = 6,
                                          .Format = FLOAT4,
                                          .SampleDesc = {.Count = 1},
                                          .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                          .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  std::array<D3D11_SUBRESOURCE_DATA, 6> cube_data;
  cube_data.fill({.pSysMem = cube_texel.data(), .SysMemPitch = 16});
  ComPtr<ID3D11Texture2D> shadow_cube;
  ComPtr<ID3D11ShaderResourceView> shadow_cube_view;
  device->CreateTexture2D(&cube_desc, cube_data.data(), &shadow_cube);
  device->CreateShaderResourceView(shadow_cube.Get(), nullptr, &shadow_cube_view);
  const auto constants = [&](const std::vector<float>& values) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, &data, &buffer);
    return buffer;
  };
  // lightColor 1, lightInfo: radius 10, strength 1; global_ViewInfo (c13): the depth's scale 1.
  const auto light = constants({1.f, 1.f, 1.f, 0.f, 10.f, 1.f, 0.f, 0.f});
  // The same after invViewMatrix (one float4 a row).
  const auto party_light = constants({1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f, 1.f, 1.f, 0.f, 10.f, 1.f, 0.f, 0.f});
  const auto view = constants(std::vector<float>(14 * 4, 1.f));
  ComPtr<ID3D11SamplerState> sampler;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
                                           .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, &sampler);

  const auto draw = [&](ID3D11PixelShader* shader, ID3D11RenderTargetView* target, std::array<ID3D11ShaderResourceView*, 5> pictures) {
    constexpr std::array<ID3D11ShaderResourceView*, 5> NONE = {};
    context->PSSetShaderResources(0, 5, NONE.data());
    context->OMSetRenderTargets(1, &target, nullptr);
    context->PSSetShaderResources(0, 5, pictures.data());
    context->PSSetShader(shader, nullptr, 0);
    context->Draw(3, 0);
  };
  const auto read_result = [&] {
    context->CopyResource(staging.Get(), result.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return -1.f;
    float value = 0.f;
    std::memcpy(&value, static_cast<const uint8_t*>(mapped.pData) + (size_t{HEIGHT / 2} * mapped.RowPitch) + (WIDTH / 2 * 16), 4);
    context->Unmap(staging.Get(), 0);
    return value;
  };

  if (helper_mode) {
    const auto sun_shader = game_shader(0xCCCB7253);
    const auto tone_map_shader = game_shader(0x30A1D40D);
    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIAdapter3> memory;
    device.As(&dxgi_device);
    dxgi_device->GetAdapter(&adapter);
    if (!sun_shader || !tone_map_shader || FAILED(adapter.As(&memory))) {
      std::printf("FAIL no shaders or adapter\n");
      return 1;
    }
    std::vector<float> noise(size_t{WIDTH} * HEIGHT * 4);
    std::mt19937 random(1);
    std::ranges::generate(noise, [&] { return static_cast<float>(random() % 1000) / 1000.f; });
    const Picture scene = make(FLOAT4, true, {});
    const Picture noise_picture = make(FLOAT4, true, {});
    context->UpdateSubresource(noise_picture.texture.Get(), 0, nullptr, noise.data(), WIDTH * 16, 0);
    // PerView: View (none), Projection and ViewProjection (near 1, far 100), ViewPos, ViewInfo.
    std::vector<float> camera(14 * 4, 0.f);
    for (const size_t row : {0, 1, 2, 3}) camera[(row * 4) + row] = 1.f;
    for (const size_t matrix : {4, 8}) {
      camera[(matrix * 4) + 0] = 1.358f;
      camera[(matrix * 4) + 5] = 2.4142f;
      camera[(matrix * 4) + 10] = 100.f / 99.f;
      camera[(matrix * 4) + 11] = -100.f / 99.f;
      camera[(matrix * 4) + 14] = 1.f;
    }
    camera[51] = 1.f;
    camera[52] = 100.f;
    camera[53] = 1.f;
    camera[54] = WIDTH;
    camera[55] = HEIGHT;
    const auto camera_constants = constants(camera);
    const auto tone_map_constants = constants(std::vector<float>(7 * 4, .5f));

    std::array<wchar_t, MAX_PATH> module_path = {};
    GetModuleFileNameW(nullptr, module_path.data(), MAX_PATH);
    const auto folder = std::filesystem::path(module_path.data()).parent_path();
    const auto set_row = [&](std::string_view entry) {
      std::ofstream(folder / "renodx_set_now.part", std::ios::binary) << entry;
      std::filesystem::rename(folder / "renodx_set_now.part", folder / "renodx_set_now");
    };
    const auto usage = [&] {
      DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
      memory->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
      return static_cast<double>(info.CurrentUsage);
    };
    // One frame; true: the scene came out of the tone mapper's draw another than it went in.
    const auto frame = [&] {
      MSG message;
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
      const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->UpdateSubresource(camera_constants.Get(), 0, nullptr, camera.data(), 0, 0);
      context->PSSetConstantBuffers(12, 1, camera_constants.GetAddressOf());
      context->PSSetConstantBuffers(0, 1, tone_map_constants.GetAddressOf());
      draw(sun_shader.Get(), result.target.Get(), {white.view.Get(), half.view.Get(), white.view.Get(), white.view.Get(), white.view.Get()});
      context->CopyResource(scene.texture.Get(), noise_picture.texture.Get());
      draw(tone_map_shader.Get(), shafts.target.Get(), {scene.view.Get()});
      context->CopyResource(staging.Get(), scene.texture.Get());
      float off = 0.f;
      if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        std::vector<float> row(size_t{WIDTH} * 4);
        std::memcpy(row.data(), static_cast<const uint8_t*>(mapped.pData) + (size_t{HEIGHT / 2} * mapped.RowPitch), row.size() * 4);
        context->Unmap(staging.Get(), 0);
        for (size_t texel = 0; texel < WIDTH; ++texel) off += std::abs(row[texel * 4] - noise[(((size_t{HEIGHT / 2} * WIDTH) + texel) * 4)]) / WIDTH;
      }
      swap_chain->Present(1, 0);
      return off > .01f;
    };
    // Frames until `done` (true) or `seconds` are over (false).
    const auto frames_until = [&](float seconds, const auto& done) {
      const auto from = std::chrono::steady_clock::now();
      while (std::chrono::duration<float>(std::chrono::steady_clock::now() - from).count() < seconds) {
        if (done(frame())) return true;
      }
      return false;
    };
    const auto changed = [](bool now) { return now; };
    constexpr double SET_BYTES = 24. * WIDTH * HEIGHT;
    const bool off_at_start = !frames_until(3.f, changed);
    const double before = usage();
    set_row("0:AntiAliasing=5;");
    if (!frames_until(180.f, changed)) {
      std::printf("FAIL DLSS: a picture (none in 180 s; the memory is not judged)\n");
      return 1;
    }
    frames_until(2.f, [](bool) { return false; });
    const double with_upscaler = usage();
    set_row("0:AntiAliasing=0;");
    const bool freed = frames_until(20.f, [&](bool) { return with_upscaler - usage() >= SET_BYTES; });
    const double after = usage();
    const bool off_again = !frames_until(1.f, changed);
    set_row("0:AntiAliasing=5;");
    const bool picture_again = frames_until(180.f, changed);
    constexpr double MB = 1024. * 1024.;
    std::printf("this process's video memory: %.1f MB before, %.1f with the upscaler, %.1f with it off again (its set %.1f)\n", before / MB,
                with_upscaler / MB, after / MB, SET_BYTES / MB);
    Check(off_at_start && off_again, "Anti-Aliasing off: the game's scene as it is");
    Check(true, "DLSS: a picture");
    Check(freed, "off again: the upscaler's textures are given back");
    Check(picture_again, "DLSS again: a picture again");
    std::printf("%s\n", (failures == 0 ? "PASS" : "FAIL"));
    context->ClearState();
    std::fflush(stdout);
    return (failures == 0 ? 0 : 1);
  }

  std::array<Step, 8> steps;
  const auto start = std::chrono::steady_clock::now();
  for (float seconds = 0.f; seconds < 8.f;) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    ComPtr<ID3D11Texture2D> back_buffer;
    ComPtr<ID3D11RenderTargetView> back_buffer_target;
    swap_chain->GetBuffer(0, IID_PPV_ARGS(&back_buffer));
    device->CreateRenderTargetView(back_buffer.Get(), nullptr, &back_buffer_target);
    const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetSamplers(0, 1, sampler.GetAddressOf());
    context->PSSetConstantBuffers(0, 1, light.GetAddressOf());
    context->PSSetConstantBuffers(12, 1, view.GetAddressOf());
    constexpr std::array<float, 4> BLACK = {};
    context->ClearRenderTargetView(shafts.target.Get(), BLACK.data());
    Step now;
    draw(shaft_shader.Get(), shafts.target.Get(), {three.view.Get(), zero.view.Get()});
    draw(read_shader.Get(), result.target.Get(), {shafts.view.Get()});
    now.shaft = read_result();
    draw(lamp_shader.Get(), result.target.Get(), {white.view.Get(), half.view.Get(), white.view.Get(), zero.view.Get()});
    now.lamp = read_result();
    context->PSSetConstantBuffers(0, 1, party_light.GetAddressOf());
    draw(party_shader.Get(), result.target.Get(), {white.view.Get(), half.view.Get(), white.view.Get(), zero.view.Get(), shadow_cube_view.Get()});
    now.party = read_result();
    context->PSSetConstantBuffers(0, 1, light.GetAddressOf());
    context->ClearRenderTargetView(back_buffer_target.Get(), BLACK.data());
    draw(interface_shader.Get(), back_buffer_target.Get(), {white.view.Get()});
    // The back buffer read as the game copies it (a save's picture): an RGBA8 texture of its own.
    D3D11_TEXTURE2D_DESC copy_desc = {};
    back_buffer->GetDesc(&copy_desc);
    copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    copy_desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> copy;
    ComPtr<ID3D11ShaderResourceView> copy_view;
    device->CreateTexture2D(&copy_desc, nullptr, &copy);
    context->CopyResource(copy.Get(), back_buffer.Get());
    device->CreateShaderResourceView(copy.Get(), nullptr, &copy_view);
    draw(read_shader.Get(), result.target.Get(), {copy_view.Get()});
    now.interface_white = read_result();
    swap_chain->Present(1, 0);
    seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
    // The last frame of each second's second half.
    const float part = seconds - std::floor(seconds);
    if (part > 0.5f && part < 0.95f) steps[static_cast<size_t>(seconds) % steps.size()] = now;
  }
  for (size_t index = 0; index < steps.size(); ++index) {
    const auto& [shaft, lamp, party, interface_white] = steps[index];
    std::printf("second %zu: light shaft %.3f, lamp %.4f, party %.4f, interface %.3f\n", index, shaft, lamp, party, interface_white);
  }
  const auto is_near = [](float value, float wanted) { return std::abs(value - wanted) < 0.004f; };
  const auto sdr_rule = [&](const Step& step) { return is_near(step.shaft, 1.f); };
  Check(is_near(steps[1].shaft, 3.f), "HDR: a light shaft of 3 stays 3");
  Check(sdr_rule(steps[2]), "Rendering Mode SDR: cut at 1 as in the game");
  Check(is_near(steps[3].shaft, 3.f), "HDR again: 3");
  Check(!sdr_rule(steps[1]), "planted fault, SDR on the HDR modes' way: caught");
  const float lamp = steps[1].lamp;
  Check(is_near(lamp, 0.9f), "the lamp at 1: the game's");
  Check(is_near(steps[4].lamp, 2.f * lamp), "Local Light Intensity 2: twice");
  Check(is_near(steps[5].lamp, 0.f), "Local Light Intensity 0: none");
  Check(is_near(steps[6].lamp, 0.f), "planted fault, the party's row in its place: caught (it does not light the lamp)");
  const float party = steps[1].party;
  Check(is_near(party, 0.9f), "the party's light at 1: the game's");
  Check(is_near(steps[6].party, 2.f * party), "Player Light Intensity 2: twice");
  Check(is_near(steps[4].party, party) && is_near(steps[5].party, party), "planted fault, the lamps' row in its place: caught (it does not light the party)");
  Check(steps[1].interface_white > 0.9f && steps[6].interface_white > 0.9f, "the interface is there");
  Check(is_near(steps[7].interface_white, 0.f), "UI Off (Screenshots): it is gone");
  std::printf("%s\n", (failures == 0 ? "PASS" : "FAIL"));
  // ReShade and the add-on go with the process.
  context->ClearState();
  std::fflush(stdout);
  return (failures == 0 ? 0 : 1);
}
