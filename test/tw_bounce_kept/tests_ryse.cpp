// Ryse's Light Bounce caller (rysesonofrome/light_bounce.hpp Apply) and rt_core TraceLightBounce's `held` (R-907:
// d_r907_1209 10.4 P3): its `held` input (its history holds its traces since its targets were made) and the held frame's
// apply of the last frame's history under that history's texel_centre. On the GPU at 4K (-Warp in run.ps1: WARP); a
// second exe beside tests.cpp because Ryse's embedded shaders share twattila's names (build\rysesonofrome.include).
// Apply over a CS-bound G-buffer (t0 linear depth 0.5, t1 normals (0, 0, 1), t3 albedo 0.25), a 3840 x 2160 RGBA16F scene
// at u1 (cleared to 0.25 before each Apply) and a camera at b0 (the far plane's corners: every pixel 1 m straight ahead,
// the viewport's size 0). A stub trace: on rays calls `traced` filled with the call's number at that distance.
//   1, 2 rays (the control: scene(2) != scene(1)). 3 screen-space (no bounce on this flat G-buffer); 4 rays held:
//   scene(4) == scene(3) bit-exact, the uploaded texel_centre 0 after it. 5 rays: texel_centre 1 (scale 2); 6 rays held:
//   scene(6) == scene(5) (must differ: scene(5) != scene(4)). The Denoiser: 7 rays; 8 rays held: scene(8) == scene(7)
//   (must differ: scene(7) != scene(6)). `held` in: false at 1, true after.
#include <windows.h>

#include <d3d11_1.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <map>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/rysesonofrome/light_bounce.hpp"

namespace {

using Microsoft::WRL::ComPtr;
namespace bounce = rysesonofrome::light_bounce;

int failures = 0;
#define CHECK(bar, x) do { if (!(x)) { std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x); ++failures; } } while (false)

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr std::array<bool, 8> STUB_ANSWERS = {true, true, false, true, true, true, true, true};
constexpr std::array<bool, 8> HELD_INPUTS = {false, true, true, true, true, true, true, true};
constexpr float STUB_DISTANCE = 1.f;
std::vector<bool> held_inputs;

ComPtr<ID3D11Texture2D> Texture(ID3D11Device* device, UINT bind, DXGI_FORMAT format) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))) return nullptr;
  return texture;
}

}  // namespace

int main() {
  char debug_value[2] = {};
  const bool debug = GetEnvironmentVariableA("RENODX_TW_TEST_DEBUG", debug_value, sizeof(debug_value)) == 1 && debug_value[0] == '1';
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (adapter == nullptr
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, debug ? D3D11_CREATE_DEVICE_DEBUG : 0u,
                                  nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL: no D3D11 device%s\n", debug ? " (with the debug layer)" : "");
    return 1;
  }
  ComPtr<ID3D11InfoQueue> info_queue;
  if (debug && FAILED(device.As(&info_queue))) {
    std::printf("FAIL: no D3D11 info queue\n");
    return 1;
  }
  // The G-buffer, the scene and the camera, bound as Ryse's tiled lighting leaves them.
  const auto channel = [&](DXGI_FORMAT format, const std::array<float, 4>& value) {
    ComPtr<ID3D11ShaderResourceView> view;
    const ComPtr<ID3D11Texture2D> texture = Texture(device.Get(), D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, format);
    ComPtr<ID3D11RenderTargetView> target;
    if (texture && SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, target.GetAddressOf()))) {
      context->ClearRenderTargetView(target.Get(), value.data());
      device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
    }
    return view;
  };
  const std::array<ComPtr<ID3D11ShaderResourceView>, 4> gbuffer = {
      channel(DXGI_FORMAT_R32_FLOAT, {0.5f, 0.f, 0.f, 0.f}),                // linear depth / far
      channel(DXGI_FORMAT_R8G8B8A8_UNORM, {0.5f, 0.5f, 1.f, 0.f}),          // world normal (0, 0, 1) x 0.5 + 0.5
      channel(DXGI_FORMAT_R8G8B8A8_UNORM, {0.f, 0.f, 0.f, 0.f}),
      channel(DXGI_FORMAT_R8G8B8A8_UNORM, {0.5f, 0.5f, 0.5f, 0.f})};        // albedo 0.25
  const ComPtr<ID3D11Texture2D> scene = Texture(device.Get(), D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
                                                DXGI_FORMAT_R16G16B16A16_FLOAT);
  ComPtr<ID3D11RenderTargetView> scene_target;
  ComPtr<ID3D11UnorderedAccessView> scene_view;
  // PerBatch: the far plane's top-left, bottom-left corners and the camera, then (c6) its top-right; screen_size 0.
  std::array<float, 4 * 8> camera_values = {};
  for (const auto& [row, corner] : std::array<std::pair<size_t, std::array<float, 3>>, 3>{
           {{0, {0.f, 0.f, 2.f}}, {1, {0.f, -2.f, 2.f}}, {6, {2.f, 0.f, 2.f}}}}) {
    for (size_t index = 0; index < 3; ++index) camera_values[row * 4 + index] = corner[index];
  }
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = sizeof(camera_values), .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA camera_data = {.pSysMem = camera_values.data()};
  ComPtr<ID3D11Buffer> camera;
  if (!gbuffer[0] || !gbuffer[1] || !gbuffer[3] || !scene
      || FAILED(device->CreateRenderTargetView(scene.Get(), nullptr, scene_target.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(scene.Get(), nullptr, scene_view.GetAddressOf()))
      || FAILED(device->CreateBuffer(&camera_desc, &camera_data, camera.GetAddressOf()))) {
    std::printf("FAIL: the test's G-buffer, scene or camera\n");
    return 1;
  }
  const auto scene_hash = [&] {
    D3D11_TEXTURE2D_DESC desc = {};
    scene->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;
    uint64_t hash = 14695981039346656037ull;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(device->CreateTexture2D(&desc, nullptr, copy.GetAddressOf()))) return uint64_t{0};
    context->CopyResource(copy.Get(), scene.Get());
    if (FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return uint64_t{0};
    for (UINT y = 0; y < desc.Height; ++y) {
      const auto* row = static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(y) * mapped.RowPitch);
      for (size_t index = 0; index < size_t{desc.Width} * 8; ++index) hash = (hash ^ row[index]) * 1099511628211ull;
    }
    context->Unmap(copy.Get(), 0);
    return hash;
  };

  bounce::ray_traced_trace = [](ID3D11DeviceContext* native, ID3D11Texture2D*, UINT, UINT, UINT, ID3D11Texture2D* traced,
                                bool, bool* held) {
    held_inputs.push_back(*held);
    const size_t call = held_inputs.size();
    const bool rays = call <= STUB_ANSWERS.size() && STUB_ANSWERS[call - 1];
    if (rays) {
      ComPtr<ID3D11Device> stub_device;
      native->GetDevice(stub_device.GetAddressOf());
      ComPtr<ID3D11RenderTargetView> view;
      if (SUCCEEDED(stub_device->CreateRenderTargetView(traced, nullptr, view.GetAddressOf()))) {
        const std::array<float, 4> colour = {static_cast<float>(call), static_cast<float>(call), static_cast<float>(call), STUB_DISTANCE};
        native->ClearRenderTargetView(view.Get(), colour.data());
      }
      *held = (call == 4 || call == 6 || call == 8);
    }
    return rays;
  };
  std::map<size_t, uint64_t> scenes;
  std::map<size_t, float> uploaded_centres;
  for (size_t call = 1; call <= STUB_ANSWERS.size(); ++call) {
    constexpr std::array<float, 4> GAME_LIGHT = {0.25f, 0.25f, 0.25f, 1.f};
    context->ClearRenderTargetView(scene_target.Get(), GAME_LIGHT.data());
    const std::array<ID3D11ShaderResourceView*, 4> views = {gbuffer[0].Get(), gbuffer[1].Get(), gbuffer[2].Get(), gbuffer[3].Get()};
    context->CSSetShaderResources(0, 4, views.data());
    context->CSSetUnorderedAccessViews(1, 1, scene_view.GetAddressOf(), nullptr);
    context->CSSetConstantBuffers(0, 1, camera.GetAddressOf());
    const LightBounceConstants constants = {.strength = 1.f, .radius = 1.f, .thickness = 0.5f, .steps = 8.f, .slices = 2.f,
                                            .scale = 2.f, .history = 0.95f};
    bounce::Apply(context.Get(), constants, call >= 7);
    const std::array<ID3D11UnorderedAccessView*, 1> no_view = {};
    context->CSSetUnorderedAccessViews(1, 1, no_view.data(), nullptr);
    scenes[call] = scene_hash();
    uploaded_centres[call] = bounce::internal::objects.uploaded.texel_centre;
  }
  bounce::ray_traced_trace = nullptr;
  context->Flush();
  std::printf("Ryse's caller: held inputs");
  for (const bool stands : held_inputs) std::printf(" %d", stands ? 1 : 0);
  const auto same = [&](size_t first, size_t second) { return (scenes[first] == scenes[second]) ? "same" : "differ"; };
  std::printf("; scene 1 vs 2 %s, 3 vs 4 %s, 4 vs 5 %s, 5 vs 6 %s, 6 vs 7 %s, 7 vs 8 %s; uploaded texel_centre after 4 %.1f, 5 %.1f\n",
              same(1, 2), same(3, 4), same(4, 5), same(5, 6), same(6, 7), same(7, 8), uploaded_centres[4], uploaded_centres[5]);
  CHECK("P3", held_inputs == std::vector<bool>(HELD_INPUTS.begin(), HELD_INPUTS.end()));
  // Must differ (the controls: the stub's bounce reaches the scene, each look a held call repeats is its own).
  CHECK("P3", scenes[2] != scenes[1] && scenes[5] != scenes[4] && scenes[7] != scenes[6]);
  CHECK("P3", scenes[4] == scenes[3] && scenes[6] == scenes[5] && scenes[8] == scenes[7]);
  CHECK("P3", uploaded_centres[4] == 0.f && uploaded_centres[5] == 1.f);
  CHECK("debug", device->GetDeviceRemovedReason() == S_OK);
  if (info_queue != nullptr) {
    uint64_t messages = 0;
    for (UINT64 index = 0; index < info_queue->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      info_queue->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
      if (FAILED(info_queue->GetMessage(index, message, &size)) || message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      ++messages;
      std::printf("  debug layer (severity %d, id %d): %.*s\n", static_cast<int>(message->Severity), static_cast<int>(message->ID),
                  static_cast<int>(message->DescriptionByteLength), message->pDescription);
    }
    CHECK("debug", messages == 0);
  }
  bounce::Release();
  if (failures != 0) {
    std::printf("BOUNCE KEPT RYSE FAIL (%d)\n", failures);
    return 1;
  }
  std::printf("BOUNCE KEPT RYSE PASS\n");
  return 0;
}
