// One visibility mask for GT-VBAO and GT-VBGI (R-745), test T1: in a world where every surface and the sky send 1, the open
// share V (the ambient occlusion's) and the covered share (the Light Bounce of light 1) of a place add up to 1: a direction is
// open or covered, never both and never neither (Therrien, Levesque and Gilet 2023, "Screen Space Indirect Lighting with
// Visibility Bitmask", Algorithm 1 with sec. 3.2). At 3840 x 2160 on the graphics card, Attila's shaders of this tree.
//
// Form `today`: the two passes of today, each with its own march and mask: ao_bitmask at full size (12.5 m, its
// depth levels bound, all 16 directions of its noise tile x its 6 turns) and light_bounce_trace_screen_reach at Quarter (20 m,
// its 64 noise frames), their means at the bounce's texels (each one's top-left pixel). It MUST FAIL here: that is what R-745
// cures. Not as players have them: the ambient occlusion's 3/4 size and its R16G16 (here full size, R32G32), the bounce's
// Checkerboard and Temporal Smoothing (off; the mean over its 64 frames is the same). Not here yet, their shaders come with
// the one march: its own form, the sum after the resolve and the denoiser, the sum at the full-size pixel.
//
// Scenes, eye 6 m over the ground, 12 degrees down, 45 degrees high: a room's corner (nothing open in the picture), a street
// 10 m wide between houses 8 m high, the ground before a wall 15 m high (24 m from the eye). With a frames folder (<take>:
// camera.bin, depth.bin, normal.bin as test\tw_bounce_reference\frame_planes.py writes them): near grass, the battle camera.
//
// Bars (Back-Face Rejection off: a refused sample hides the sky and sends nothing, so with it on the right sum is below 1;
// what it refuses is printed):
//   SUM    V + bounce = 1 within 1 / 255 at every texel of every scene
//   OPEN   on the street's ground V's mean lies nearer to the exact open share than today's ambient occlusion by .05 at least
//          (the sum is 1 for a wrong or an empty mask too)
// Controls (each must come out as said, else nothing is judged, exit 3): the light the trace reads is 1 on every surface; the
// exact share's formula against cosine-drawn rays; the 16 directions differ from one alone; and the judge itself: V := 1 - bounce
// (one mask by construction) passes both bars, the bounce x V fails SUM, an empty mask (V 1, bounce 0) passes SUM and fails OPEN.
//
// tests.exe --compile <src\games\twattila> <cso folder>            the shaders (no card)
// tests.exe <cso folder> [--frames <folder> <take> [<take> ...]]    exit 0 the form passes, 1 it fails, 3 not judged
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_ssr_shared.hpp"
#include "src/games/twattila/light_bounce.h"

namespace attila {
#include "src/games/twattila/shared.h"
}

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT SCALE = 4;  // Quarter, light_bounce_resolution's default
constexpr UINT TRACE_WIDTH = WIDTH / SCALE;
constexpr UINT TRACE_HEIGHT = HEIGHT / SCALE;
constexpr UINT BOUNCE_LEVELS = 6;  // light_bounce.hpp PREPARED_LEVELS
constexpr UINT AO_LEVELS = 5;      // depth_levels.hpp LEVELS
constexpr UINT BOUNCE_FRAMES = 64;
constexpr UINT AO_TURNS = 6;
constexpr UINT AO_TILE = 4;
constexpr double SUM_BAR = 1.0 / 255.0;
constexpr double OPEN_BAR = 0.05;
constexpr double GROUND_DEPTH = 45.0;  // the street's ground judged up to this view depth
// The players' defaults (lighting_settings.hpp ao_defaults, gi_defaults).
constexpr float AO_RADIUS = 12.5f;
constexpr float BOUNCE_RADIUS = 20.f;
constexpr float THICKNESS = 0.1f;

struct Shader {
  const char* file;
  const char* profile;
};
constexpr std::array<Shader, 7> SHADERS = {{{"light_bounce_vs.vs_5_0", "vs_5_0"},
                                            {"light_bounce_prepare_models.ps_5_0", "ps_5_0"},
                                            {"light_bounce_planes.ps_5_0", "ps_5_0"},
                                            {"light_bounce_levels_texel.ps_5_0", "ps_5_0"},
                                            {"light_bounce_trace_screen_reach.ps_5_0", "ps_5_0"},
                                            {"ao_bitmask.ps_5_0", "ps_5_0"},
                                            {"depth_levels.cs_5_0", "cs_5_0"}}};

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int broken_controls = 0;

void Require(bool ok, const char* what) {
  if (ok) return;
  std::printf("SETUP FAILED: %s\n", what);
  std::exit(3);
}

void Control(bool ok, const std::string& what) {
  std::printf("control %s: %s\n", what.c_str(), ok ? "ok" : "BROKEN");
  broken_controls += ok ? 0 : 1;
}

template <typename Value>
std::vector<Value> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  std::vector<Value> values(bytes.size() / sizeof(Value));
  std::memcpy(values.data(), bytes.data(), values.size() * sizeof(Value));
  return values;
}

int CompileAll(const std::string& source, const std::string& target) {
  const D3D_SHADER_MACRO macros[] = {
      {"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {"NDEBUG", "1"}, {"AO_TEST_NOISE_OFFSET", "1"}, {nullptr, nullptr}};
  for (const auto& [file, profile] : SHADERS) {
    // As fxc: ao_bitmask includes shaders\ssao00, whose own includes start at that folder.
    tw_ssr_test::RelativeInclude includes(source);
    const std::string path = source + "\\" + file + ".hlsl";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    // As the build's fxc line: /O3, backwards compatible.
    if (FAILED(D3DCompileFromFile(std::wstring(path.begin(), path.end()).c_str(), macros, &includes, "main", profile,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors))) {
      std::printf("%s: not compiled: %s\n", file, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      return 3;
    }
    std::ofstream(target + "\\" + file + ".cso", std::ios::binary)
        .write(static_cast<const char*>(code->GetBufferPointer()), static_cast<std::streamsize>(code->GetBufferSize()));
  }
  std::printf("%zu shaders compiled\n", SHADERS.size());
  return 0;
}

struct V3 {
  double x = 0;
  double y = 0;
  double z = 0;
};

// A made world: planes across one axis (0 x, 1 y, 2 z) at a place, `low` to `high` metres up (a wall; the ground: everywhere).
struct Plane {
  int axis = 0;
  double at = 0;
  double low = -1e9;
  double high = 1e9;
};

struct Frame {
  std::string name;
  std::vector<float> depth;                   // the depth buffer's value, 1 the sky
  std::vector<std::array<float, 4>> normal;   // world normal x 0.5 + 0.5
  std::array<float, 120> camera = {};         // camera_VS_PS c0-c29
  std::vector<double> exact_open;             // the street's ground at the bounce's texels: its exact open share (-1: not judged)
};

constexpr double EYE_HEIGHT = 6.0;
constexpr double EYE_ASIDE = 1.0;
constexpr double PITCH = 12.0 * std::numbers::pi / 180.0;
constexpr double NEAR_PLANE = 1.0;  // Attila's (its camera_near_far)
constexpr double FAR_PLANE = 13000.0;
constexpr double STREET_HALF = 5.0;
constexpr double STREET_WALL = 8.0;

// The open share of the ground `across` metres off the street's middle, between two endless walls: each hides the directions
// below its top, whose cosine-weighted share is (1 - the cosine of its top's elevation) / 2.
double StreetOpen(double across) {
  const double left = STREET_HALF + across;
  const double right = STREET_HALF - across;
  return 0.5 * ((left / std::hypot(left, STREET_WALL)) + (right / std::hypot(right, STREET_WALL)));
}

Frame MakeFrame(const std::string& name, const std::vector<Plane>& planes, bool street) {
  Frame frame = {.name = name};
  const size_t count = size_t{WIDTH} * HEIGHT;
  frame.depth.assign(count, 1.f);
  frame.normal.resize(count);
  if (street) frame.exact_open.assign(size_t{TRACE_WIDTH} * TRACE_HEIGHT, -1.0);
  const double tan_y = std::tan(22.5 * std::numbers::pi / 180.0);
  const double tan_x = tan_y * WIDTH / HEIGHT;
  const double c = std::cos(PITCH);
  const double s = std::sin(PITCH);
  const auto set = [&](int index, std::array<double, 4> values) {
    for (int i = 0; i < 4; ++i) frame.camera[(static_cast<size_t>(index) * 4) + i] = static_cast<float>(values[i]);
  };
  // `view` turns a world direction into the view's (a matrix's registers are its columns: right, up, forward).
  const std::array<V3, 3> axes = {V3{1, 0, 0}, V3{0, c, s}, V3{0, -s, c}};
  for (int i = 0; i < 3; ++i) set(1 + i, {axes[i].x, axes[i].y, axes[i].z, 0});
  set(4, {0, 0, 0, 1});
  const double range = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  set(5, {1 / tan_x, 0, 0, 0}), set(6, {0, 1 / tan_y, 0, 0}), set(7, {0, 0, range, -NEAR_PLANE * range}), set(8, {0, 0, 1, 0});
  set(17, {tan_x, 0, 0, 0}), set(18, {0, tan_y, 0, 0}), set(19, {0, 0, 0, 1}), set(20, {0, 0, -1 / (NEAR_PLANE * range), 1 / NEAR_PLANE});
  for (const int index : {27, 29}) set(index, {WIDTH, HEIGHT, 1.0 / WIDTH, 1.0 / HEIGHT});
  constexpr UINT THREADS = 8;
  std::vector<std::thread> threads;
  for (UINT thread = 0; thread < THREADS; ++thread) {
    threads.emplace_back([&, thread] {
      for (UINT y = thread; y < HEIGHT; y += THREADS) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const double right = (((x + 0.5) / WIDTH * 2) - 1) * tan_x;
          const double up = (1 - ((y + 0.5) / HEIGHT * 2)) * tan_y;
          const std::array<double, 3> eye = {EYE_ASIDE, EYE_HEIGHT, 0};
          const std::array<double, 3> ray = {right, (up * c) - s, (up * s) + c};  // view depth 1
          double nearest = 1e4;
          const Plane* hit = nullptr;
          for (const Plane& plane : planes) {
            const double z = (plane.at - eye[plane.axis]) / ray[plane.axis];
            const double height = eye[1] + (ray[1] * z);
            if (!(z > 0) || z >= nearest || (plane.axis != 1 && (height < plane.low || height > plane.high))) continue;
            nearest = z;
            hit = &plane;
          }
          if (hit == nullptr) continue;
          const size_t pixel = (size_t{y} * WIDTH) + x;
          frame.depth[pixel] = static_cast<float>(range * (1 - (NEAR_PLANE / nearest)));
          std::array<float, 4> normal = {0.5f, 0.5f, 0.5f, 0.f};
          normal[hit->axis] = (ray[hit->axis] > 0) ? 0.f : 1.f;
          frame.normal[pixel] = normal;
          if (street && hit->axis == 1 && nearest < GROUND_DEPTH && x % SCALE == 0 && y % SCALE == 0) {
            frame.exact_open[(size_t{y / SCALE} * TRACE_WIDTH) + (x / SCALE)] = StreetOpen(eye[0] + (ray[0] * nearest));
          }
        }
      }
    });
  }
  for (auto& thread : threads) thread.join();
  return frame;
}

Frame ReadFrame(const std::string& folder, const std::string& take) {
  Frame frame = {.name = take};
  const std::string path = folder + "\\" + take + "\\";
  const auto camera = ReadFile<float>(path + "camera.bin");
  frame.depth = ReadFile<float>(path + "depth.bin");
  frame.normal = ReadFile<std::array<float, 4>>(path + "normal.bin");
  const size_t count = size_t{WIDTH} * HEIGHT;
  Require(camera.size() == frame.camera.size() && frame.depth.size() == count && frame.normal.size() == count, ("the frame " + path).c_str());
  std::ranges::copy(camera, frame.camera.begin());
  return frame;
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  std::vector<ComPtr<ID3D11RenderTargetView>> rtvs;       // one a level (none on the depth levels)
  std::vector<ComPtr<ID3D11UnorderedAccessView>> uavs;    // the depth levels alone
  std::vector<ComPtr<ID3D11ShaderResourceView>> levels;
};

Texture Make(UINT width, UINT height, DXGI_FORMAT format, UINT level_count = 1, const void* data = nullptr, UINT texel_bytes = 0, bool writes = false) {
  Texture made;
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width, .Height = height, .MipLevels = level_count, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | static_cast<UINT>(writes ? D3D11_BIND_UNORDERED_ACCESS : D3D11_BIND_RENDER_TARGET)};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data, .SysMemPitch = width * texel_bytes};
  Require(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr) ? &init : nullptr, &made.texture))
              && SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv)),
          "a texture");
  for (UINT level = 0; level < level_count; ++level) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
        .Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MostDetailedMip = level, .MipLevels = 1}};
    Require(SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), &view, &made.levels.emplace_back())), "a level's view");
    if (writes) {
      const D3D11_UNORDERED_ACCESS_VIEW_DESC write = {.Format = format, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = level}};
      Require(SUCCEEDED(device->CreateUnorderedAccessView(made.texture.Get(), &write, &made.uavs.emplace_back())), "a level's write view");
    } else {
      const D3D11_RENDER_TARGET_VIEW_DESC target = {.Format = format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = level}};
      Require(SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), &target, &made.rtvs.emplace_back())), "a level's target");
    }
  }
  return made;
}

template <typename Texel>
std::vector<Texel> ReadBack(const Texture& from) {
  D3D11_TEXTURE2D_DESC desc = {};
  from.texture->GetDesc(&desc);
  desc.MipLevels = 1;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "a staging texture");
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, from.texture.Get(), 0, nullptr);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "a read back");
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + (size_t{y} * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

void SetConstants(UINT slot, const void* data, UINT bytes) {
  static std::array<ComPtr<ID3D11Buffer>, 14> buffers;
  static std::array<UINT, 14> sizes = {};
  const UINT size = (bytes + 15u) & ~15u;
  if (sizes[slot] != size) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    Require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, buffers[slot].ReleaseAndGetAddressOf())), "a constant buffer");
    sizes[slot] = size;
  }
  std::vector<uint8_t> padded(size);
  std::memcpy(padded.data(), data, bytes);
  context->UpdateSubresource(buffers[slot].Get(), 0, nullptr, padded.data(), 0, 0);
  context->PSSetConstantBuffers(slot, 1, buffers[slot].GetAddressOf());
}

struct Passes {
  ComPtr<ID3D11VertexShader> full_screen;
  ComPtr<ID3D11PixelShader> prepare, planes, levels, trace, ao, add;
  ComPtr<ID3D11ComputeShader> depth_levels;
  ComPtr<ID3D11BlendState> adding;
  ComPtr<ID3D11SamplerState> sampler;
};

using Views = std::vector<std::pair<UINT, ID3D11ShaderResourceView*>>;

void Draw(const Passes& passes, ID3D11PixelShader* shader, const std::vector<ID3D11RenderTargetView*>& targets, const Views& views, UINT width, UINT height,
          bool adds = false) {
  const std::array<ID3D11ShaderResourceView*, 64> none = {};
  context->PSSetShaderResources(0, static_cast<UINT>(none.size()), none.data());
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
  context->OMSetBlendState(adds ? passes.adding.Get() : nullptr, nullptr, 0xFFFFFFFFu);
  for (const auto& [slot, view] : views) context->PSSetShaderResources(slot, 1, &view);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(passes.full_screen.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->PSSetSamplers(0, 1, passes.sampler.GetAddressOf());
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
}

Passes LoadPasses(const std::string& folder) {
  Passes passes;
  const auto code = [&](size_t index) { return ReadFile<char>(folder + "\\" + SHADERS[index].file + ".cso"); };
  const auto vertex = code(0);
  Require(SUCCEEDED(device->CreateVertexShader(vertex.data(), vertex.size(), nullptr, &passes.full_screen)), "the vertex shader");
  const auto pixel = [&](size_t index) {
    const auto bytes = code(index);
    ComPtr<ID3D11PixelShader> shader;
    Require(SUCCEEDED(device->CreatePixelShader(bytes.data(), bytes.size(), nullptr, &shader)), SHADERS[index].file);
    return shader;
  };
  passes.prepare = pixel(1);
  passes.planes = pixel(2);
  passes.levels = pixel(3);
  passes.trace = pixel(4);
  passes.ao = pixel(5);
  const auto compute = code(6);
  Require(SUCCEEDED(device->CreateComputeShader(compute.data(), compute.size(), nullptr, &passes.depth_levels)), "the depth levels' shader");
  // A bounce texel's value: its own, or of a full-size texture its top-left pixel's.
  constexpr char ADD[] =
      "Texture2D<float4> t : register(t0);\n"
      "float4 main(float4 at : SV_Position) : SV_Target0 {\n"
      "  uint width, height; t.GetDimensions(width, height);\n"
      "  return t.Load(int3(uint2(at.xy) * (width / 960u), 0)); }\n";
  static_assert(TRACE_WIDTH == 960);
  ComPtr<ID3DBlob> blob;
  Require(SUCCEEDED(D3DCompile(ADD, sizeof(ADD) - 1, "add", nullptr, nullptr, "main", "ps_5_0", 0, 0, &blob, nullptr))
              && SUCCEEDED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &passes.add)),
          "the sum's shader");
  D3D11_BLEND_DESC blend = {};
  blend.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
  Require(SUCCEEDED(device->CreateBlendState(&blend, &passes.adding)), "the sum's blend state");
  const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  Require(SUCCEEDED(device->CreateSamplerState(&sampler, &passes.sampler)), "the sampler");
  return passes;
}

// What the two passes find at the bounce's texels, each the mean over its own noise.
struct Shares {
  std::vector<double> open;            // the ambient occlusion
  std::vector<double> open_one_direction;  // one of its tile's 16 alone
  std::vector<double> covered;         // the bounce of light 1, Back-Face Rejection off
  std::vector<double> covered_facing;  // on, as players have it
  std::vector<uint8_t> surface;        // 1 where the trace found a surface
};

Shares TwoPasses(const Frame& frame, const Passes& passes) {
  const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, frame.depth.data(), 4);
  const Texture normal = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, frame.normal.data(), 16);
  // Light 1 everywhere (R11G11B10: 1 is exact; the sky's too, so a texel's mean is 1 also at an outline), a grey G-buffer colour.
  constexpr uint32_t ONE = (15u << 6) | (15u << 17) | (15u << 27);
  std::vector<uint32_t> lights(frame.depth.size(), ONE);
  const Texture light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, 1, lights.data(), 4);
  std::ranges::fill(lights, 0x00808080u);
  const Texture colour = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, 1, lights.data(), 4);
  constexpr float ZERO[4] = {};
  const Texture sum = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  Shares shares;
  const auto mean = [&](int channel, UINT draws) {
    std::vector<double> values;
    for (const auto& texel : ReadBack<std::array<float, 4>>(sum)) values.push_back(static_cast<double>(texel[channel]) / draws);
    return values;
  };

  // The bounce (light_bounce.hpp's order: prepare, planes, levels, trace).
  {
    const Texture prepared_light = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, BOUNCE_LEVELS);
    const Texture geometry = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT);
    const Texture surfaces = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT, BOUNCE_LEVELS);
    const Texture history = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const Texture traced = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    context->ClearRenderTargetView(history.rtvs[0].Get(), ZERO);
    SetConstants(10, frame.camera.data(), sizeof(frame.camera));
    SetConstants(11, frame.camera.data(), sizeof(frame.camera));
    LightBounceConstants settings = {.strength = 1.f,
                                     .radius = BOUNCE_RADIUS,
                                     .thickness = THICKNESS,
                                     .steps = 32.f,
                                     .slices = 1.f,
                                     .scale = static_cast<float>(SCALE),
                                     .auto_thickness = 1.f,
                                     .region_width = static_cast<float>(TRACE_WIDTH),
                                     .region_height = static_cast<float>(TRACE_HEIGHT),
                                     .level0_width = static_cast<float>(TRACE_WIDTH),
                                     .units_per_metre = 1.f};
    SetConstants(12, &settings, sizeof(settings));
    const Views gbuffer = {{40, light.srv.Get()}, {41, history.srv.Get()}, {42, normal.srv.Get()}, {43, colour.srv.Get()}, {45, depth.srv.Get()}};
    Draw(passes, passes.prepare.Get(), {prepared_light.rtvs[0].Get(), geometry.rtvs[0].Get()}, gbuffer, TRACE_WIDTH, TRACE_HEIGHT);
    Draw(passes, passes.planes.Get(), {surfaces.rtvs[0].Get()}, gbuffer, TRACE_WIDTH, TRACE_HEIGHT);
    for (UINT level = 1; level < BOUNCE_LEVELS; ++level) {
      Draw(passes, passes.levels.Get(), {prepared_light.rtvs[level].Get(), surfaces.rtvs[level].Get()},
           {{46, prepared_light.levels[level - 1].Get()}, {47, surfaces.levels[level - 1].Get()}}, std::max(TRACE_WIDTH >> level, 1u), std::max(TRACE_HEIGHT >> level, 1u));
    }
    for (const bool facing : {false, true}) {
      settings.backface = facing ? 1.f : 0.f;
      context->ClearRenderTargetView(sum.rtvs[0].Get(), ZERO);
      for (UINT draw = 0; draw < BOUNCE_FRAMES; ++draw) {
        settings.frame = static_cast<float>(draw);
        SetConstants(12, &settings, sizeof(settings));
        Draw(passes, passes.trace.Get(), {traced.rtvs[0].Get()},
             {{41, history.srv.Get()}, {46, prepared_light.srv.Get()}, {47, surfaces.srv.Get()}, {48, geometry.srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT);
        Draw(passes, passes.add.Get(), {sum.rtvs[0].Get()}, {{0, traced.srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT, true);
        context->Flush();
      }
      (facing ? shares.covered_facing : shares.covered) = mean(1, BOUNCE_FRAMES);
    }
    for (const double distance : mean(3, BOUNCE_FRAMES)) shares.surface.push_back((distance > 0) ? 1 : 0);
    // The traced light: 1 wherever a surface lies.
    const auto light_read = ReadBack<uint32_t>(prepared_light);
    size_t apart = 0;
    for (size_t i = 0; i < light_read.size(); ++i) apart += (shares.surface[i] != 0 && light_read[i] != ONE) ? 1 : 0;
    Control(apart == 0, frame.name + ", the light read is 1 on every surface (" + std::to_string(apart) + " texels are not)");
  }

  // The ambient occlusion with its depth levels (depth_levels.hpp).
  const Texture depth_levels = Make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R32G32_UINT, AO_LEVELS, nullptr, 0, true);
  context->CSSetShader(passes.depth_levels.Get(), nullptr, 0);
  const std::array<ID3D11ShaderResourceView*, 2> no_views = {};
  ID3D11UnorderedAccessView* no_write = nullptr;
  for (UINT level = 0; level < AO_LEVELS; ++level) {
    context->CSSetShaderResources(0, 2, no_views.data());
    context->CSSetUnorderedAccessViews(0, 1, depth_levels.uavs[level].GetAddressOf(), nullptr);
    const std::array<ID3D11ShaderResourceView*, 2> inputs = {depth.srv.Get(), (level == 0) ? nullptr : depth_levels.levels[level - 1].Get()};
    context->CSSetShaderResources(0, 2, inputs.data());
    context->Dispatch((((WIDTH / 2) >> level) + 7) / 8, (((HEIGHT / 2) >> level) + 7) / 8, 1);
  }
  context->CSSetUnorderedAccessViews(0, 1, &no_write, nullptr);
  context->CSSetShaderResources(0, 2, no_views.data());

  const Texture open = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
  SetConstants(0, frame.camera.data(), sizeof(frame.camera));
  // ssao_resolve_PS: g_AOResolution c1.zw, g_VerticalFieldOfView c2.x, g_Strength c2.y.
  std::array<float, 12> resolve = {};
  resolve[6] = WIDTH, resolve[7] = HEIGHT, resolve[8] = 2.f * std::atan(1.f / frame.camera[(6 * 4) + 1]), resolve[9] = 1.f;
  SetConstants(1, resolve.data(), sizeof(resolve));
  // ao_history_motion c9: the view's pixels and the ambient occlusion's texels (one a pixel).
  std::array<uint32_t, 15 * 4> sizes = {};
  sizes[36] = sizes[38] = WIDTH, sizes[37] = sizes[39] = HEIGHT;
  SetConstants(11, sizes.data(), sizeof(sizes));
  attila::ShaderInjectData injection = {};
  injection.ssao_strength = 1.f;
  injection.ssao_radius = AO_RADIUS;
  injection.ssao_thickness = THICKNESS;
  injection.ssao_quality = 2.f;
  injection.ssao_auto_thickness = 1.f;
  injection.ssao_temporal = 1.f;
  injection.ssao_scale = 1.f;
  injection.units_per_metre = 1.f;
  for (const bool one_direction : {true, false}) {
    context->ClearRenderTargetView(sum.rtvs[0].Get(), ZERO);
    UINT draws = 0;
    for (UINT turn = 0; turn < AO_TURNS; ++turn) {
      injection.ssao_frame = static_cast<float>(turn + 1);
      SetConstants(13, &injection, sizeof(injection));
      // Every texel read lies at the same place of the noise's tile: moved, it goes through all of them.
      for (UINT offset = 0; offset < (one_direction ? 1u : (AO_TILE * AO_TILE)); ++offset) {
        const std::array<uint32_t, 4> moved = {offset % AO_TILE, offset / AO_TILE, 0, 0};
        SetConstants(9, moved.data(), sizeof(moved));
        Draw(passes, passes.ao.Get(), {open.rtvs[0].Get()}, {{0, depth.srv.Get()}, {41, depth_levels.srv.Get()}}, WIDTH, HEIGHT);
        Draw(passes, passes.add.Get(), {sum.rtvs[0].Get()}, {{0, open.srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT, true);
        context->Flush();
        ++draws;
      }
    }
    (one_direction ? shares.open_one_direction : shares.open) = mean(0, draws);
  }
  return shares;
}

// SUM over a scene's surfaces. `quiet`: the controls', no line of its own.
bool SumIsOne(const std::string& form, const std::string& scene, const std::vector<double>& open, const std::vector<double>& covered,
              const std::vector<uint8_t>& surface, bool quiet = false) {
  double total = 0;
  double worst = 0;
  size_t count = 0;
  size_t outside = 0;
  bool finite = true;
  for (size_t i = 0; i < open.size(); ++i) {
    if (surface[i] == 0) continue;
    const double sum = open[i] + covered[i];
    finite = finite && std::isfinite(sum);
    total += sum;
    worst = std::max(worst, std::abs(sum - 1));
    outside += (std::abs(sum - 1) <= SUM_BAR) ? 0 : 1;
    ++count;
  }
  const bool passes = finite && count > 1000 && outside == 0;
  if (!quiet) {
    std::printf("SUM %s, %s: %s mean %.3f, worst %.3f off 1, %.1f %% of %zu texels past 1/255\n", form.c_str(), scene.c_str(), passes ? "PASS" : "FAIL",
                total / static_cast<double>(std::max<size_t>(count, 1)), worst, 100.0 * static_cast<double>(outside) / static_cast<double>(std::max<size_t>(count, 1)), count);
  }
  return passes;
}

double GroundMean(const std::vector<double>& values, const std::vector<double>& exact_open) {
  double total = 0;
  size_t count = 0;
  for (size_t i = 0; i < values.size(); ++i) {
    if (exact_open[i] < 0) continue;
    total += values[i];
    ++count;
  }
  return total / static_cast<double>(std::max<size_t>(count, 1));
}

bool NearerThanToday(double open, double today, double exact) { return std::abs(open - exact) <= std::abs(today - exact) - OPEN_BAR; }

}  // namespace

int main(int argc, char** argv) {
  if (argc == 4 && std::strcmp(argv[1], "--compile") == 0) return CompileAll(argv[2], argv[3]);
  if (argc < 2 || argv[1][0] == '-' || (argc > 2 && (argc < 5 || std::strcmp(argv[2], "--frames") != 0))) {
    std::printf("usage: tests.exe --compile <src\\games\\twattila> <cso folder> | tests.exe <cso folder> [--frames <folder> <take> ...]\n");
    return 2;
  }
  Require(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)),
          "the device");
  const Passes passes = LoadPasses(argv[1]);

  // The formula against rays drawn by the cosine (a Fibonacci set, as N rays of one place).
  for (const double across : {0.0, 2.5, 4.5}) {
    constexpr int RAYS = 1 << 18;
    int open = 0;
    for (int ray = 0; ray < RAYS; ++ray) {
      const double u = (ray + 0.5) / RAYS;
      const double turn = 2 * std::numbers::pi * std::fmod((ray + 0.5) * std::numbers::phi, 1.0);
      const double x = std::sqrt(u) * std::cos(turn);
      const double to_wall = ((x > 0) ? (STREET_HALF - across) : (STREET_HALF + across)) / std::abs(x);
      open += (to_wall * std::sqrt(1 - u) > STREET_WALL) ? 1 : 0;
    }
    char text[128];
    std::snprintf(text, sizeof(text), "the exact open share %.1f m off the middle: formula %.4f, rays %.4f", across, StreetOpen(across), static_cast<double>(open) / RAYS);
    Control(std::abs(StreetOpen(across) - (static_cast<double>(open) / RAYS)) < 0.002, text);
  }

  std::vector<std::string> takes;
  for (int i = 4; i < argc; ++i) takes.emplace_back(argv[i]);
  const std::vector<Plane> ground = {{.axis = 1, .at = 0}};
  bool all_pass = true;
  for (size_t scene = 0; scene < 3 + takes.size(); ++scene) {
    Frame frame;
    if (scene == 0) {
      frame = MakeFrame("room corner", {{.axis = 1, .at = 0}, {.axis = 0, .at = -4}, {.axis = 0, .at = 40}, {.axis = 2, .at = 14}}, false);
    } else if (scene == 1) {
      frame = MakeFrame("street", {{.axis = 1, .at = 0}, {.axis = 0, .at = -STREET_HALF, .low = 0, .high = STREET_WALL}, {.axis = 0, .at = STREET_HALF, .low = 0, .high = STREET_WALL}}, true);
    } else if (scene == 2) {
      frame = MakeFrame("ground before a wall 15 m high", {ground[0], {.axis = 2, .at = 24, .low = 0, .high = 15}}, false);
    } else {
      frame = ReadFrame(argv[3], takes[scene - 3]);
    }
    const Shares found = TwoPasses(frame, passes);
    all_pass = SumIsOne("today", frame.name, found.open, found.covered, found.surface) && all_pass;
    double refused = 0;
    double one_apart = 0;
    size_t surfaces = 0;
    for (size_t i = 0; i < found.surface.size(); ++i) {
      if (found.surface[i] == 0) continue;
      refused += found.covered[i] - found.covered_facing[i];
      one_apart += std::abs(found.open[i] - found.open_one_direction[i]);
      ++surfaces;
    }
    refused /= static_cast<double>(std::max<size_t>(surfaces, 1));
    one_apart /= static_cast<double>(std::max<size_t>(surfaces, 1));
    std::printf("    %s: Back-Face Rejection refuses %.1f %% of all directions (no bar)\n", frame.name.c_str(), 100 * refused);

    // The judge on a mask that is one by construction, and on the faults.
    std::vector<double> right(found.covered.size());
    std::vector<double> dimmed(found.covered.size());
    for (size_t i = 0; i < right.size(); ++i) {
      right[i] = 1 - found.covered[i];
      dimmed[i] = found.covered[i] * right[i];
    }
    const std::vector<double> all_open(right.size(), 1.0);
    const std::vector<double> nothing(right.size(), 0.0);
    Control(SumIsOne("", "", right, found.covered, found.surface, true), frame.name + ", one mask by construction passes SUM");
    Control(!SumIsOne("", "", right, dimmed, found.surface, true), frame.name + ", the bounce x V fails SUM");
    if (frame.exact_open.empty()) continue;
    Control(one_apart > 0.01, frame.name + ", one direction of the noise's tile is another picture than all 16 (" + std::to_string(one_apart) + ")");
    const double exact = GroundMean(frame.exact_open, frame.exact_open);
    const double today = GroundMean(found.open, frame.exact_open);
    const double one = GroundMean(right, frame.exact_open);
    const bool nearer = NearerThanToday(today, today, exact);
    all_pass = nearer && all_pass;
    std::printf("OPEN today, %s's ground: %s open share: exact %.3f, today's ambient occlusion %.3f, one mask (1 - today's bounce) %.3f\n", frame.name.c_str(),
                nearer ? "PASS" : "FAIL", exact, today, one);
    Control(NearerThanToday(one, today, exact), frame.name + ", one mask by construction passes OPEN");
    Control(SumIsOne("", "", all_open, nothing, found.surface, true) && !NearerThanToday(1.0, today, exact), frame.name + ", an empty mask passes SUM and fails OPEN");
  }
  Require(SUCCEEDED(device->GetDeviceRemovedReason()), "the device was removed");
  if (broken_controls != 0) {
    std::printf("ONE MASK NOT JUDGED (%d controls broken)\n", broken_controls);
    return 3;
  }
  std::printf("ONE MASK today: %s\n", all_pass ? "PASS" : "FAIL");
  return all_pass ? 0 : 1;
}
