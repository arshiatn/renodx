// The game writes objects' own motion only nearer than r_MotionBlurMaxViewDist (32 m). graphics.hpp raises that for the
// upscalers; the game's motion blur must look as before. On the graphics card, the blur's velocity pack (mb00, 0x799A5EB8):
// - range 0 (not raised): the built shader against the game's bytes on the same velocities;
// - raised: the built shader with every object's velocity and the range at 32 m against the game's bytes with the velocities
//   the game itself would have written (none from 32 m on), HDR off and on with the page's sliders at 1.
// Bar, set before the first run: within 1 / 1024 everywhere.
// Controls: the raised velocities in the game's own shader change over 1 % of the pixels (what the range is for); over 1 % of
// the pixels lie past 32 m but nearer than 32 m in view depth (the picture tells a range by depth from one by distance).
// And engine_memory.hpp's FindStaticCvar: the statics of a float and an int registered as the game's code does it (this exe
// in the game's place), written through the address found; a name nobody registers is not found.
// Arguments: the repository (its build's csos), the screen's width and height, the folder with the game's cso. Only read.
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/rysesonofrome/engine_memory.hpp"
#include "src/games/rysesonofrome/shared.h"

using Microsoft::WRL::ComPtr;

namespace {

int failures = 0;

#define CHECK(condition)                                       \
  do {                                                         \
    if (!(condition)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #condition); \
      ++failures;                                              \
    }                                                          \
  } while (false)

constexpr float RANGE = 32.f;
constexpr float FAR_PLANE = 1000.f;
constexpr float SLOPE = 0.57735f;  // half of 60 degrees, up

using Pixels = std::vector<std::array<float, 4>>;

std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("%s: 0x%08lx\n", what, static_cast<unsigned long>(result));
  std::exit(2);
}

// CryEngine's console: the renderer registers a variable with its name and the static that holds it.
struct Console {
  virtual void RegisterInt(const char* name, int* source, int value, int flags, const char* help) = 0;
  virtual void RegisterFloat(const char* name, float* source, float value, int flags, const char* help) = 0;
};
struct TestConsole final : Console {
  void RegisterInt(const char*, int* source, int value, int, const char*) override { *source = value; }
  void RegisterFloat(const char*, float* source, float value, int, const char*) override { *source = value; }
};
int test_int = 0;
float test_float = 0.f;
Console* volatile console = nullptr;

__declspec(noinline) void RegisterCvars() {
  Console* const target = console;
  target->RegisterFloat("r_TestMotionBlurMaxViewDist", &test_float, 32.f, 0x80, "the first");
  target->RegisterInt("r_TestPostAAMode", &test_int, 3, 0x80, "the second");
}

void TestStatics() {
  TestConsole made;
  console = &made;
  RegisterCvars();
  // The names put together at run time: this function's own text must not be a reference to them.
  const std::string prefix = "r_Test";
  const auto distance = rysesonofrome::engine_memory::FindStaticCvar<float>(prefix + "MotionBlurMaxViewDist");
  const auto mode = rysesonofrome::engine_memory::FindStaticCvar<int>(prefix + "PostAAMode");
  std::printf("%s\n%s\n", distance.details.c_str(), mode.details.c_str());
  CHECK(distance.value == &test_float);
  CHECK(mode.value == &test_int);
  if (distance.value != nullptr) {
    CHECK(*distance.value == 32.f);
    *distance.value = 100000.f;
    CHECK(*const_cast<volatile float*>(&test_float) == 100000.f);
  }
  // 32.f's bits are no int the search takes; a missing name is none at all.
  test_float = 32.f;
  CHECK(rysesonofrome::engine_memory::FindStaticCvar<int>(prefix + "MotionBlurMaxViewDist").value == nullptr);
  CHECK(rysesonofrome::engine_memory::FindStaticCvar<float>(prefix + "Nothing").value == nullptr);
}

float Worst(const Pixels& a, const Pixels& b, size_t* over) {
  float worst = 0.f;
  *over = 0;
  for (size_t index = 0; index < a.size(); ++index) {
    float here = 0.f;
    for (size_t channel = 0; channel < 4; ++channel) {
      const float difference = std::abs(a[index][channel] - b[index][channel]);
      here = std::isfinite(difference) ? std::max(here, difference) : 1e9f;
    }
    worst = std::max(worst, here);
    if (here > 1.f / 255.f) ++*over;
  }
  return worst;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 5) {
    std::printf("usage: ryse_motion_range.exe <repository> <width> <height> <folder with the game's cso>\n");
    return 2;
  }
  TestStatics();

  const auto width = static_cast<UINT>(std::atoi(argv[2]));
  const auto height = static_cast<UINT>(std::atoi(argv[3]));
  const size_t count = size_t{width} * height;
  const auto game = ReadFile(std::filesystem::path(argv[4]) / "0x799A5EB8.ps_5_0.cso");
  const auto built = ReadFile(std::filesystem::path(argv[1]) / "build/rysesonofrome.include/embed/0x799A5EB8.cso");
  if (game.empty() || built.empty()) {
    std::printf("missing %s\n", game.empty() ? "the game's cso" : "the build's cso");
    return 2;
  }

  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  Need(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(),
                         nullptr, context.GetAddressOf()),
       "device");

  // The scene: distances 8 - 128 m in waves and steps, none within 1 cm of the range; a velocity on most of it (none = 0
  // on a fifth: still things). The depth is linear, view depth / far plane, as the game's.
  const float aspect = static_cast<float>(width) / static_cast<float>(height);
  std::vector<float> depth(count);
  Pixels all(count);
  Pixels games(count);
  size_t between = 0;
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
      const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
      const float step = (std::fmod((u * 11.f) + (v * 5.f), 1.f) > 0.5f) ? 0.6f : -0.6f;
      float distance = RANGE * std::exp2((0.7f * std::sin(17.f * u)) + (0.7f * std::cos(13.f * v)) + step);
      if (std::abs(distance - RANGE) < 0.01f) distance = RANGE + 0.02f;
      const float ray = std::hypot(((2.f * u) - 1.f) * SLOPE * aspect, (1.f - (2.f * v)) * SLOPE, 1.f);
      const size_t index = (size_t{y} * width) + x;
      depth[index] = distance / (ray * FAR_PLANE);
      if (distance >= RANGE && distance / ray < RANGE) ++between;
      if (std::fmod((u * 23.f) + (v * 3.f), 1.f) >= 0.2f) {
        all[index] = {0.498039216f + (0.12f * std::sin((31.f * u) + 1.f)), 0.498039216f + (0.12f * std::cos(27.f * v)), 0.f, 0.f};
      }
      if (distance < RANGE) games[index] = all[index];
    }
  }

  const auto texture = [&](const void* data, DXGI_FORMAT format, UINT bytes) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = width * bytes};
    ComPtr<ID3D11Texture2D> made;
    ComPtr<ID3D11ShaderResourceView> view;
    Need(device->CreateTexture2D(&desc, &initial, made.GetAddressOf()), "texture");
    Need(device->CreateShaderResourceView(made.Get(), nullptr, view.GetAddressOf()), "texture view");
    return view;
  };
  const auto depth_view = texture(depth.data(), DXGI_FORMAT_R32_FLOAT, 4);
  const auto all_view = texture(all.data(), DXGI_FORMAT_R32G32B32A32_FLOAT, 16);
  const auto games_view = texture(games.data(), DXGI_FORMAT_R32G32B32A32_FLOAT, 16);

  const auto constant_buffer = [&](const void* data, size_t bytes) {
    std::vector<uint8_t> padded((bytes + 15) & ~size_t{15}, 0);
    std::memcpy(padded.data(), data, bytes);
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(padded.size()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
    ComPtr<ID3D11Buffer> buffer;
    Need(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "constant buffer");
    return buffer;
  };
  // PER_BATCH: the last frame's camera as world -> uv x w (this camera's axes, 0.3 m aside), the camera's place, the blur's
  // scale, near / far.
  constexpr std::array<float, 3> CAMERA = {10.f, -20.f, 5.f};
  std::array<float, 28> batch = {
      0.5f / (SLOPE * aspect), 0.f, 0.f, 0.f,  //
      0.f, -0.5f / SLOPE, 0.f, 0.f,            //
      0.5f, 0.5f, 0.f, 1.f,                    //
      0.3f, 0.1f, 0.f, 0.f,                    //
      CAMERA[0], CAMERA[1], CAMERA[2], 0.f,    //
      8.f, 8.f, 1.f, 0.05f,                    //
      0.25f, FAR_PLANE, 0.f, 0.f,
  };
  for (size_t column = 0; column < 4; ++column) {
    for (size_t row = 0; row < 3; ++row) batch[12 + column] -= CAMERA[row] * batch[(4 * row) + column];
  }
  const auto batch_buffer = constant_buffer(batch.data(), sizeof(batch));
  // The far plane's half size and distance.
  const std::array<float, 4> plane = {SLOPE * aspect * FAR_PLANE, SLOPE * FAR_PLANE, FAR_PLANE, 0.f};
  const auto plane_buffer = constant_buffer(plane.data(), sizeof(plane));

  constexpr char VERTEX[] =
      "cbuffer Plane : register(b0) { float4 plane; };\n"
      "void main(uint id : SV_VertexID, out float4 position : SV_Position, out float4 uv : TEXCOORD0, out float4 ray : TEXCOORD1) {\n"
      "  const float2 at = float2((id << 1) & 2, id & 2);\n"
      "  position = float4(at * float2(2.f, -2.f) + float2(-1.f, 1.f), 0.f, 1.f);\n"
      "  uv = float4(at, at);\n"
      "  ray = float4((at.x * 2.f - 1.f) * plane.x, (1.f - at.y * 2.f) * plane.y, plane.z, 1.f);\n"
      "}\n";
  ComPtr<ID3DBlob> vertex_code;
  Need(D3DCompile(VERTEX, sizeof(VERTEX) - 1, "vs", nullptr, nullptr, "main", "vs_5_0", 0, 0, vertex_code.GetAddressOf(), nullptr), "vs source");
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> game_shader;
  ComPtr<ID3D11PixelShader> built_shader;
  Need(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf()), "vs");
  Need(device->CreatePixelShader(game.data(), game.size(), nullptr, game_shader.GetAddressOf()), "the game's ps");
  Need(device->CreatePixelShader(built.data(), built.size(), nullptr, built_shader.GetAddressOf()), "the built ps");
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  Need(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()), "sampler");
  D3D11_TEXTURE2D_DESC target_desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                      .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11RenderTargetView> target_view;
  Need(device->CreateTexture2D(&target_desc, nullptr, target.GetAddressOf()), "target");
  Need(device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf()), "target view");
  target_desc.Usage = D3D11_USAGE_STAGING;
  target_desc.BindFlags = 0;
  target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Need(device->CreateTexture2D(&target_desc, nullptr, staging.GetAddressOf()), "staging");

  const auto draw = [&](ID3D11PixelShader* shader, ID3D11ShaderResourceView* velocity, float hdr, float range) {
    ShaderInjectData injection = {};
    injection.hdr = hdr;
    injection.motion_blur_camera = 1.f;
    injection.motion_blur_object = 1.f;
    injection.motion_blur_range = range;
    const auto settings = constant_buffer(&injection, sizeof(injection));
    context->ClearState();
    const std::array<ID3D11ShaderResourceView*, 3> views = {depth_view.Get(), nullptr, velocity};
    const std::array<ID3D11SamplerState*, 3> samplers = {sampler.Get(), nullptr, sampler.Get()};
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
    context->PSSetShaderResources(0, 3, views.data());
    context->PSSetSamplers(0, 3, samplers.data());
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, plane_buffer.GetAddressOf());
    context->PSSetShader(shader, nullptr, 0);
    context->PSSetConstantBuffers(0, 1, batch_buffer.GetAddressOf());
    context->PSSetConstantBuffers(13, 1, settings.GetAddressOf());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
    context->Draw(3, 0);
    context->CopyResource(staging.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Need(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    Pixels pixels(count);
    for (UINT y = 0; y < height; ++y) {
      std::memcpy(pixels.data() + (size_t{y} * width), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{width} * 16);
    }
    context->Unmap(staging.Get(), 0);
    return pixels;
  };

  const Pixels before = draw(game_shader.Get(), games_view.Get(), 0.f, 0.f);  // the game's blur input as it was
  const Pixels raised = draw(game_shader.Get(), all_view.Get(), 0.f, 0.f);
  const auto percent = [&](size_t pixels) { return 100.0 * static_cast<double>(pixels) / static_cast<double>(count); };
  size_t over = 0;
  const float control = Worst(before, raised, &over);
  std::printf("CONTROL the raised velocities in the game's own shader: worst %.3g, over 1/255 on %.1f %%\n", control, percent(over));
  CHECK(percent(over) > 1.0);
  std::printf("CONTROL past 32 m but nearer in view depth: %.1f %%\n", percent(between));
  CHECK(percent(between) > 1.0);
  for (const float hdr : {0.f, 1.f}) {
    const float same = Worst(raised, draw(built_shader.Get(), all_view.Get(), hdr, 0.f), &over);
    std::printf("HDR %.0f not raised: worst %.3g\n", hdr, same);
    CHECK(same <= 1.f / 1024.f);
    const float kept = Worst(before, draw(built_shader.Get(), all_view.Get(), hdr, RANGE), &over);
    std::printf("HDR %.0f raised, the blur's range kept: worst %.3g\n", hdr, kept);
    CHECK(kept <= 1.f / 1024.f);
  }
  std::printf("%s: %d failure(s)\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
