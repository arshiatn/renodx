// GT-VBGI's scalar Light Bounce (twattila/light_bounce_trace.hlsli, R-977 / U-VB3) against a CPU reference, on WARP at
// 3840 x 2160 (the trace at Quarter: 960 x 540). Attila's prepare -> levels -> trace (built as the add-on builds them),
// drawn as light_bounce.hpp draws them on tw_bounce_sh's synthetic G-buffer and camera (view space = world space, the
// camera at the origin looking along +z; depth buffer value 1 / z), averaged over the whole noise cycle (LB.frame 0-63:
// bitmask.hlsli BitmaskNoise repeats every 64 frames, and the history converges to the cycle's mean).
// The reference (screen_space.md U-VB3): the paper's quantity, E = (1/pi) Int L cos dw (Therrien, Levesque and Gilet
// 2023, "Screen Space Indirect Lighting with Visibility Bitmask", sec. 4: every sector an equal cosine-weighted share),
// Monte Carlo with cosine-weighted rays (the pdf cos / pi cancels the weight): each ray marched against the SAME inputs
// the trace reads (the prepared light / geometry level 0 read back from the GPU), the same thickness behind each depth
// (LB.thickness x (1 + 0.02 x the texel's distance), along the sample's camera ray), the same 3D radius, the texel
// itself no source (the march starts one texel away), off-screen a miss; its first hit returns the hit texel's light.
// Two sums in one march: every hit's light (Back-Face Rejection off) and only hits whose normal faces the ray (on).
// [OURS: no screen-radius cap in the reference (the trace caps its radius at a quarter of the view's height, a cost
// choice), so that error is part of what the test sees.]
// Cells: the room (tw_bounce_sh's Room: a lit side wall, a floor, a back wall) without and with its thin pole, at
// radius 3 m, and the same rooms x 5 at radius 20 m (the shipped default); the shipped quality (32 steps, 1 direction,
// Quarter), Checkerboard and history off; Auto Thickness off for the gated cells (the reference's thickness model).
// Bars (warp_caps_result_1217.md, written before data), luminance over the reference texels whose reference is above
// 1% of the scene's largest: B1 |bias| <= 0.10, B2 L1 / sum <= 0.20, B3 every traced texel finite; V1 the reference
// against its own second seed <= 0.05 (else INVALID); A/A the trace twice bit-equal; CONTROLS: C1 the emitter read at
// the receiver's texel (must FAIL B2), C2 the light x 0.8 (must FAIL B1), C3 Back-Face Rejection must move the pole
// room's sum. Printed only: Auto Thickness on, 8 steps / 2 directions, the trace's two half cycles against each other.
// tests.exe <repository>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <numbers>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../../src/games/twattila/light_bounce.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr double PI = std::numbers::pi;
constexpr double FOV_TAN = 0.57735;  // tan(30 degrees): a 60-degree vertical field of view (tw_bounce_sh's)
constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT SCALE = 4;  // Quarter (the shipped light_bounce_resolution 2)
constexpr UINT FRAMES = 64;
constexpr UINT REFERENCE_STRIDE = 16;  // every 16th trace texel each way
constexpr int RAYS = 2048;
constexpr float THICKNESS = 0.15f;  // the ambient occlusion's Thickness default (light_bounce.hpp Sliders)

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::string repository;
int failures = 0;
int invalid = 0;

void Verdict(bool pass, const char* format, ...) {
  va_list args;
  va_start(args, format);
  std::vprintf(format, args);
  va_end(args);
  std::printf("  %s\n", pass ? "PASS" : "FAIL");
  failures += pass ? 0 : 1;
}

struct V3 {
  double x = 0;
  double y = 0;
  double z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double Dot(V3 a, V3 b) { return (a.x * b.x) + (a.y * b.y) + (a.z * b.z); }
V3 Cross(V3 a, V3 b) { return {(a.y * b.z) - (a.z * b.y), (a.z * b.x) - (a.x * b.z), (a.x * b.y) - (a.y * b.x)}; }
double Length(V3 a) { return std::sqrt(Dot(a, a)); }
V3 Unit(V3 a) {
  const double length = Length(a);
  return length > 1e-30 ? a * (1 / length) : a;
}
double Luminance(double r, double g, double b) { return (0.25 * r) + (0.5 * g) + (0.25 * b); }

std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Includes relative to the including file, as fxc; `mutation` (from, to) applied to light_bounce_trace.hlsli (the
// controls; exactly one match, else `mutated` stays false).
class Includes final : public ID3DInclude {
 public:
  Includes(std::string folder, std::pair<std::string, std::string> mutation, bool* mutated)
      : root_(std::move(folder)), mutation_(std::move(mutation)), mutated_(mutated) {}

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    std::string folder = root_;
    for (const auto& [text, path] : opened_) {
      if (text->data() == parent) folder = path;
    }
    const std::string path = folder + "\\" + name;
    auto text = std::make_unique<std::vector<char>>(ReadFile(path));
    if (text->empty()) return E_FAIL;
    if (!mutation_.first.empty() && path.ends_with("light_bounce_trace.hlsli")) {
      std::string source(text->begin(), text->end());
      const size_t at = source.find(mutation_.first);
      if (at != std::string::npos && source.find(mutation_.first, at + 1) == std::string::npos) {
        source.replace(at, mutation_.first.size(), mutation_.second);
        *mutated_ = true;
      }
      text->assign(source.begin(), source.end());
    }
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    opened_.emplace_back(std::move(text), path.substr(0, path.find_last_of("\\/")));
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID /*data*/) override { return S_OK; }

 private:
  std::string root_;
  std::pair<std::string, std::string> mutation_;
  bool* mutated_;
  std::vector<std::pair<std::unique_ptr<std::vector<char>>, std::string>> opened_;
};

// As the build compiles it (fxc /O3, backwards compatible).
std::vector<char> Compile(const std::string& file, const char* profile, const std::pair<std::string, std::string>& mutation = {},
                          bool* mutated = nullptr) {
  const std::string path = repository + "\\src\\games\\twattila\\" + file;
  const auto text = ReadFile(path);
  const D3D_SHADER_MACRO macros[] = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {nullptr, nullptr}};
  bool unused = false;
  Includes includes(path.substr(0, path.find_last_of("\\/")), mutation, (mutated != nullptr) ? mutated : &unused);
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), path.c_str(), macros, &includes, "main", profile,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &blob, &errors))) {
    std::printf("  %s: not compiled: %s\n", file.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return {};
  }
  const auto* bytes = static_cast<const char*>(blob->GetBufferPointer());
  return {bytes, bytes + blob->GetBufferSize()};
}

ComPtr<ID3D11PixelShader> PixelShader(const std::vector<char>& code) {
  ComPtr<ID3D11PixelShader> shader;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader))) return nullptr;
  return shader;
}

float HalfToFloat(uint16_t half) {
  const uint32_t exponent = (half >> 10) & 31u;
  const uint32_t mantissa = half & 1023u;
  float value = 0.f;
  if (exponent == 0) {
    value = std::ldexp(static_cast<float>(mantissa), -24);
  } else if (exponent == 31) {
    value = (mantissa != 0) ? NAN : INFINITY;
  } else {
    value = std::ldexp(static_cast<float>(mantissa | 1024u), static_cast<int>(exponent) - 25);
  }
  return ((half >> 15) != 0) ? -value : value;
}

// One channel of R11G11B10_FLOAT (no sign; `bits` mantissa bits, 5 exponent bits, bias 15).
float SmallFloat(uint32_t value, int bits) {
  const uint32_t mantissa = value & ((1u << bits) - 1u);
  const uint32_t exponent = value >> bits;
  if (exponent == 0) return std::ldexp(static_cast<float>(mantissa), -14 - bits);
  if (exponent == 31) return (mantissa != 0) ? NAN : INFINITY;
  return std::ldexp(static_cast<float>(mantissa | (1u << bits)), static_cast<int>(exponent) - 15 - bits);
}

UINT TexelBytes(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return 16;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R32G32_UINT:        return 8;
    default:                             return 4;  // R11G11B10_FLOAT
  }
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  std::vector<ComPtr<ID3D11RenderTargetView>> rtvs;
  std::vector<ComPtr<ID3D11ShaderResourceView>> level_srvs;
  UINT width = 0;
  UINT height = 0;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

Texture Make(UINT width, UINT height, DXGI_FORMAT format, UINT levels = 1, const void* data = nullptr) {
  Texture made = {.width = width, .height = height, .format = format};
  const D3D11_TEXTURE2D_DESC desc = {width, height, levels, 1, format, {1, 0}, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {data, width * TexelBytes(format), 0};
  if (FAILED(device->CreateTexture2D(&desc, (data != nullptr) ? &init : nullptr, &made.texture))
      || FAILED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv))) {
    std::printf("texture %u x %u format %d not made\n", width, height, format);
    std::exit(4);
  }
  for (UINT level = 0; level < levels; ++level) {
    D3D11_RENDER_TARGET_VIEW_DESC target = {.Format = format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
    target.Texture2D.MipSlice = level;
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
    view.Texture2D = {level, 1};
    made.rtvs.emplace_back();
    made.level_srvs.emplace_back();
    device->CreateRenderTargetView(made.texture.Get(), &target, &made.rtvs.back());
    device->CreateShaderResourceView(made.texture.Get(), &view, &made.level_srvs.back());
  }
  return made;
}

// Level 0's texels, 4 words each (16-bit floats widened; other formats' bytes as they are).
std::vector<std::array<uint32_t, 4>> ReadBack(const Texture& from) {
  const D3D11_TEXTURE2D_DESC desc = {from.width, from.height, 1, 1, from.format, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, from.texture.Get(), 0, nullptr);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::printf("texture not read back\n");
    std::exit(4);
  }
  const UINT bytes = TexelBytes(from.format);
  const bool halves = (from.format == DXGI_FORMAT_R16G16B16A16_FLOAT);
  std::vector<std::array<uint32_t, 4>> texels(size_t{from.width} * from.height);
  for (UINT y = 0; y < from.height; ++y) {
    const auto* row = static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch);
    for (UINT x = 0; x < from.width; ++x) {
      auto& texel = texels[(size_t{y} * from.width) + x];
      const uint8_t* at = row + (size_t{x} * bytes);
      if (halves) {
        for (UINT c = 0; c < 4; ++c) {
          uint16_t half = 0;
          std::memcpy(&half, at + (c * 2), 2);
          texel[c] = std::bit_cast<uint32_t>(HalfToFloat(half));
        }
      } else {
        std::memcpy(texel.data(), at, bytes);
      }
    }
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

ComPtr<ID3D11VertexShader> full_screen;
std::array<ComPtr<ID3D11Buffer>, 13> constant_buffers;  // b10 / b11 the cameras, b12 LB

void SetConstants(UINT slot, const void* data, UINT bytes) {
  auto& buffer = constant_buffers[slot];
  const UINT size = (bytes + 15) & ~15u;
  if (!buffer) {
    const D3D11_BUFFER_DESC desc = {size, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    device->CreateBuffer(&desc, nullptr, &buffer);
  }
  std::vector<uint8_t> padded(size);
  std::memcpy(padded.data(), data, bytes);
  context->UpdateSubresource(buffer.Get(), 0, nullptr, padded.data(), 0, 0);
}

using Views = std::vector<std::pair<UINT, ID3D11ShaderResourceView*>>;

// A full-screen triangle into `targets`, every other view slot empty (tw_bounce_sh's Draw).
void Draw(ID3D11PixelShader* shader, const std::vector<ID3D11RenderTargetView*>& targets, const Views& views, UINT width, UINT height) {
  std::array<ID3D11ShaderResourceView*, 64> none = {};
  context->PSSetShaderResources(0, static_cast<UINT>(none.size()), none.data());
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
  for (const auto& [slot, view] : views) context->PSSetShaderResources(slot, 1, &view);
  std::array<ID3D11Buffer*, 13> buffers = {};
  for (size_t i = 0; i < buffers.size(); ++i) buffers[i] = constant_buffers[i].Get();
  context->PSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  const D3D11_VIEWPORT viewport = {0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
  context->RSSetViewports(1, &viewport);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
}

// The camera (light_bounce.hlsli's camera_VS_PS, tw_bounce_sh's SetCamera): view = identity, depth buffer value 1 / z.
constexpr double A = FOV_TAN * WIDTH / HEIGHT;  // tan of half the horizontal field of view
constexpr double B = FOV_TAN;

void SetCamera() {
  std::array<float, 120> c = {};
  const auto set = [&](int index, double x, double y, double z, double w) {
    c[index * 4] = static_cast<float>(x), c[(index * 4) + 1] = static_cast<float>(y);
    c[(index * 4) + 2] = static_cast<float>(z), c[(index * 4) + 3] = static_cast<float>(w);
  };
  for (int base : {1, 13}) {
    set(base, 1, 0, 0, 0), set(base + 1, 0, 1, 0, 0), set(base + 2, 0, 0, 1, 0), set(base + 3, 0, 0, 0, 1);
  }
  for (int base : {5, 9}) {
    set(base, 1 / A, 0, 0, 0), set(base + 1, 0, 1 / B, 0, 0), set(base + 2, 0, 0, 0, 1), set(base + 3, 0, 0, 1, 0);
  }
  set(17, A, 0, 0, 0), set(18, 0, B, 0, 0), set(19, 0, 0, 0, 1), set(20, 0, 0, 1, 0);
  set(27, WIDTH, HEIGHT, 1.0 / WIDTH, 1.0 / HEIGHT);
  set(29, WIDTH, HEIGHT, 1.0 / WIDTH, 1.0 / HEIGHT);
  SetConstants(10, c.data(), sizeof(c));
  SetConstants(11, c.data(), sizeof(c));
}

// A full-size pixel's view-space position at a depth buffer value (light_bounce.hlsli BounceViewPositionAt).
V3 Position(double x, double y, double depth) {
  const double ndc_x = ((x + 0.5) / WIDTH * 2) - 1;
  const double ndc_y = 1 - ((y + 0.5) / HEIGHT * 2);
  return V3{A * ndc_x, B * ndc_y, 1} * (1 / depth);
}

// The prepared normal's decode (light_bounce_geometry.hlsli LoadGeometry).
V3 DecodeNormal(uint32_t packed) {
  V3 n = {(static_cast<float>(packed & 0xFFFFu) / 65535.f * 2.f) - 1.f, (static_cast<float>(packed >> 16) / 65535.f * 2.f) - 1.f, 0};
  n.z = 1 - std::abs(n.x) - std::abs(n.y);
  const double fold = std::clamp(-n.z, 0.0, 1.0);
  n.x += (n.x >= 0) ? -fold : fold;
  n.y += (n.y >= 0) ? -fold : fold;
  return Unit(n);
}

// tw_bounce_sh's Room x `size` (flat, no bumps): the back wall (z 6), a lit side wall on the left (x -1), a floor
// (y -1.2); `pole`: a thin dark pole in front of the side wall. The G-buffer as light_bounce.hlsli reads it.
struct Scene {
  std::vector<std::array<float, 4>> light, normal, colour, depth;
};

Scene Room(double size, bool pole) {
  Scene scene;
  const size_t count = size_t{WIDTH} * HEIGHT;
  scene.light.resize(count), scene.normal.resize(count), scene.colour.resize(count), scene.depth.resize(count);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const V3 ray = Position(x, y, 1);
      double nearest = 6 * size;
      int surface = 0;
      if (ray.x < 0 && -size / ray.x < nearest && ray.y * (-size / ray.x) >= -1.2 * size) nearest = -size / ray.x, surface = 1;
      if (ray.y < 0 && -1.2 * size / ray.y < nearest && ray.x * (-1.2 * size / ray.y) >= -size) nearest = -1.2 * size / ray.y, surface = 2;
      const double pz = 3.9 * size;
      if (pole && pz < nearest && ray.x * pz >= -0.75 * size && ray.x * pz <= -0.65 * size && ray.y * pz >= -1.2 * size
          && ray.y * pz <= 0.8 * size) {
        nearest = pz, surface = 3;
      }
      constexpr std::array<V3, 4> NORMALS = {V3{0, 0, -1}, V3{1, 0, 0}, V3{0, 1, 0}, V3{0, 0, -1}};
      constexpr std::array<std::array<float, 3>, 4> LIGHTS = {
          std::array<float, 3>{0.08f, 0.1f, 0.12f}, {2.f, 1.2f, 0.6f}, {0.25f, 0.25f, 0.25f}, {0.02f, 0.02f, 0.02f}};
      const size_t i = (size_t{y} * WIDTH) + x;
      const V3 n = NORMALS[surface];
      scene.light[i] = {LIGHTS[surface][0], LIGHTS[surface][1], LIGHTS[surface][2], 1.f};
      scene.normal[i] = {static_cast<float>((n.x * 0.5) + 0.5), static_cast<float>((n.y * 0.5) + 0.5), static_cast<float>((n.z * 0.5) + 0.5), 0.f};
      const float gamma = std::sqrt(0.7f);
      scene.colour[i] = {gamma, gamma, gamma, 0.f};
      scene.depth[i] = {static_cast<float>(1 / nearest), 0.f, 0.f, 0.f};
    }
  }
  return scene;
}

constexpr UINT TRACE_WIDTH = WIDTH / SCALE;
constexpr UINT TRACE_HEIGHT = HEIGHT / SCALE;
const UINT LEVELS = std::min<UINT>(6, std::bit_width(std::max(TRACE_WIDTH, TRACE_HEIGHT)));

struct Passes {
  ComPtr<ID3D11PixelShader> prepare, levels, trace;
};

// The prepared textures of one scene (prepare + levels, drawn once: no history, nothing moves).
struct Prepared {
  Texture light, geometry, history, traced;
  // Level 0 on the CPU: light (rgb), position, normal.
  std::vector<std::array<float, 3>> cpu_light;
  std::vector<V3> cpu_position, cpu_normal;
};

LightBounceConstants Settings(double radius, float steps, float slices, bool auto_thickness, bool backface, UINT frame) {
  return {
      .strength = 1.f,
      .radius = static_cast<float>(radius),
      .thickness = THICKNESS,
      .steps = steps,
      .slices = slices,
      .scale = static_cast<float>(SCALE),
      .history = 0.f,
      .frame = static_cast<float>(frame),
      .bounces = 0.f,
      .checkerboard = 0.f,
      .backface = backface ? 1.f : 0.f,
      .auto_thickness = auto_thickness ? 1.f : 0.f,
      .region_width = static_cast<float>(TRACE_WIDTH),
      .region_height = static_cast<float>(TRACE_HEIGHT),
      .level0_width = static_cast<float>(TRACE_WIDTH),
  };
}

Prepared Prepare(const Scene& scene, const Passes& passes) {
  constexpr DXGI_FORMAT RGBA32 = DXGI_FORMAT_R32G32B32A32_FLOAT;
  const Texture light = Make(WIDTH, HEIGHT, RGBA32, 1, scene.light.data());
  const Texture normal = Make(WIDTH, HEIGHT, RGBA32, 1, scene.normal.data());
  const Texture colour = Make(WIDTH, HEIGHT, RGBA32, 1, scene.colour.data());
  const Texture depth = Make(WIDTH, HEIGHT, RGBA32, 1, scene.depth.data());
  Prepared prepared = {.light = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, LEVELS),
                       .geometry = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT, LEVELS),
                       .history = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT),
                       .traced = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT)};
  constexpr float ZERO[4] = {};
  context->ClearRenderTargetView(prepared.history.rtvs[0].Get(), ZERO);
  SetCamera();
  const LightBounceConstants lb = Settings(3, 32, 1, false, false, 0);
  SetConstants(12, &lb, sizeof(lb));
  Draw(passes.prepare.Get(), {prepared.light.rtvs[0].Get(), prepared.geometry.rtvs[0].Get()},
       {{40, light.srv.Get()}, {41, prepared.history.srv.Get()}, {42, normal.srv.Get()}, {43, colour.srv.Get()}, {45, depth.srv.Get()}},
       TRACE_WIDTH, TRACE_HEIGHT);
  for (UINT level = 1; level < LEVELS; ++level) {
    Draw(passes.levels.Get(), {prepared.light.rtvs[level].Get(), prepared.geometry.rtvs[level].Get()},
         {{46, prepared.light.level_srvs[level - 1].Get()}, {47, prepared.geometry.level_srvs[level - 1].Get()}},
         std::max(TRACE_WIDTH >> level, 1u), std::max(TRACE_HEIGHT >> level, 1u));
  }
  const auto lights = ReadBack(prepared.light);
  const auto geometry = ReadBack(prepared.geometry);
  for (size_t i = 0; i < lights.size(); ++i) {
    const uint32_t packed = lights[i][0];
    prepared.cpu_light.push_back({SmallFloat(packed & 0x7FFu, 6), SmallFloat((packed >> 11) & 0x7FFu, 6), SmallFloat(packed >> 22, 5)});
    const UINT x = static_cast<UINT>(i % TRACE_WIDTH);
    const UINT y = static_cast<UINT>(i / TRACE_WIDTH);
    prepared.cpu_position.push_back(Position(x * SCALE, y * SCALE, std::bit_cast<float>(geometry[i][0])));
    prepared.cpu_normal.push_back(DecodeNormal(geometry[i][1]));
  }
  return prepared;
}

// The trace's mean luminance-ready rgb over `frames` (first, count), per trace texel; `finite`: every output finite.
std::vector<std::array<double, 3>> Trace(const Prepared& prepared, ID3D11PixelShader* trace, LightBounceConstants lb, UINT first,
                                         UINT count, bool* finite) {
  std::vector<std::array<double, 3>> sum(size_t{TRACE_WIDTH} * TRACE_HEIGHT);
  SetCamera();
  for (UINT frame = first; frame < first + count; ++frame) {
    lb.frame = static_cast<float>(frame);
    SetConstants(12, &lb, sizeof(lb));
    Draw(trace, {prepared.traced.rtvs[0].Get()},
         {{41, prepared.history.srv.Get()}, {46, prepared.light.srv.Get()}, {47, prepared.geometry.srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT);
    const auto texels = ReadBack(prepared.traced);
    for (size_t i = 0; i < texels.size(); ++i) {
      for (int c = 0; c < 4; ++c) {
        const float value = std::bit_cast<float>(texels[i][c]);
        if (!std::isfinite(value)) *finite = false;
        if (c < 3) sum[i][c] += value / count;
      }
    }
  }
  return sum;
}

bool IsReferenceTexel(UINT x, UINT y) { return x % REFERENCE_STRIDE == REFERENCE_STRIDE / 2 && y % REFERENCE_STRIDE == REFERENCE_STRIDE / 2; }

struct Reference {
  std::vector<double> any;    // luminance, every hit's light (Back-Face Rejection off)
  std::vector<double> front;  // only hits whose normal faces the ray (on)
  // Information (added after the first run's data, named in the result): the same rays against the room's exact planes
  // (no depth buffer, no thickness, no texel offsets), a hit counted where it lies on screen, its surface's light.
  std::vector<double> exact;
  // Information: `exact` within the trace's own radius (its cap of a quarter of the view's height, as metres at the texel).
  std::vector<double> exact_capped;
};

// The room's surfaces (Room's), exactly: the nearest hit of a ray from `origin` (0 none), its distance in *t.
int RoomHit(V3 origin, V3 dir, double size, bool pole, double* t) {
  int surface = 0;
  double nearest = 1e30;
  const auto take = [&](double hit, int id) {
    if (hit > 1e-6 && hit < nearest) nearest = hit, surface = id;
  };
  if (std::abs(dir.z) > 1e-12) {
    const double hit = (6 * size - origin.z) / dir.z;
    const V3 h = origin + (dir * hit);
    if (h.x >= -size && h.y >= -1.2 * size) take(hit, 4);  // the back wall (4: no light id clash with 0)
  }
  if (std::abs(dir.x) > 1e-12) {
    const double hit = (-size - origin.x) / dir.x;
    const V3 h = origin + (dir * hit);
    if (h.y >= -1.2 * size && h.z <= 6 * size) take(hit, 1);
  }
  if (std::abs(dir.y) > 1e-12) {
    const double hit = (-1.2 * size - origin.y) / dir.y;
    const V3 h = origin + (dir * hit);
    if (h.x >= -size && h.z <= 6 * size) take(hit, 2);
  }
  if (pole && std::abs(dir.z) > 1e-12) {
    const double hit = (3.9 * size - origin.z) / dir.z;
    const V3 h = origin + (dir * hit);
    if (h.x >= -0.75 * size && h.x <= -0.65 * size && h.y >= -1.2 * size && h.y <= 0.8 * size) take(hit, 3);
  }
  *t = nearest;
  return surface;
}

// The surface a prepared texel shows (Room's ids; 4 the back wall), from its position.
int SurfaceOf(V3 p, double size) {
  if (std::abs(p.x + size) < 1e-3 * size * 10) return 1;
  if (std::abs(p.y + 1.2 * size) < 1e-3 * size * 10) return 2;
  if (std::abs(p.z - 3.9 * size) < 1e-3 * size * 10) return 3;
  return 4;
}

// RAYS cosine-weighted rays per reference texel against the prepared level 0 (see the file's head); `seed` per texel.
Reference MakeReference(const Prepared& prepared, double radius, uint32_t seed, double size, bool pole) {
  const size_t count = size_t{TRACE_WIDTH} * TRACE_HEIGHT;
  Reference reference = {std::vector<double>(count, 0.0), std::vector<double>(count, 0.0), std::vector<double>(count, 0.0),
                         std::vector<double>(count, 0.0)};
  // Room's lights' luminance by id (4: the back wall's).
  const std::array<double, 5> lights = {0, Luminance(2, 1.2, 0.6), Luminance(0.25, 0.25, 0.25), Luminance(0.02, 0.02, 0.02),
                                        Luminance(0.08, 0.1, 0.12)};
  const auto texel_of = [](V3 q, int* x, int* y) {
    // The full-size pixel q projects to (inverse of Position), then its trace texel.
    const double px = ((q.x / (q.z * A)) * 0.5 + 0.5) * WIDTH - 0.5;
    const double py = (0.5 - (q.y / (q.z * B)) * 0.5) * HEIGHT - 0.5;
    *x = static_cast<int>(std::floor((px + 0.5) / SCALE));
    *y = static_cast<int>(std::floor((py + 0.5) / SCALE));
    return *x >= 0 && *y >= 0 && *x < static_cast<int>(TRACE_WIDTH) && *y < static_cast<int>(TRACE_HEIGHT);
  };
  const auto rows = [&](UINT first, UINT step) {
    std::uniform_real_distribution<double> uniform(0, 1);
    for (UINT y = first; y < TRACE_HEIGHT; y += step) {
      for (UINT x = REFERENCE_STRIDE / 2; x < TRACE_WIDTH; x += REFERENCE_STRIDE) {
        const size_t i = (size_t{y} * TRACE_WIDTH) + x;
        const V3 p = prepared.cpu_position[i];
        const double distance = Length(p);
        if (!(distance > 1e-3 && distance < 1e5)) continue;
        std::mt19937_64 rng(seed + i);
        V3 n = prepared.cpu_normal[i];
        if (Dot(n, p * -1) < 0) n = n * -1;
        const V3 helper = (std::abs(n.x) < 0.9) ? V3{1, 0, 0} : V3{0, 1, 0};
        const V3 t = Unit(Cross(helper, n));
        const V3 b = Cross(n, t);
        const double thickness = THICKNESS * (1 + 0.02 * distance);
        // One trace texel's footprint per metre of distance (vertical).
        const double texel_per_distance = 2 * B * SCALE / HEIGHT;
        double any = 0;
        double front = 0;
        double exact = 0;
        double exact_capped = 0;
        // light_bounce_trace.hlsli: radius_texels = min(radius x pixels per metre / scale, a quarter of the view's height).
        const double pixels_per_metre = 0.5 * HEIGHT / B / distance / SCALE;
        const double capped_radius = std::min(radius, 0.25 * TRACE_HEIGHT / pixels_per_metre);
        for (int ray = 0; ray < RAYS; ++ray) {
          const double r1 = uniform(rng);
          const double r2 = uniform(rng);
          const double sr = std::sqrt(r1);
          const V3 dir = Unit((t * (sr * std::cos(2 * PI * r2))) + (b * (sr * std::sin(2 * PI * r2))) + (n * std::sqrt(1 - r1)));
          double exact_t = 0;
          const int exact_surface = RoomHit(p + (n * (1e-4 * distance)), dir, size, pole, &exact_t);
          int ex = 0;
          int ey = 0;
          if (exact_surface != 0 && exact_t <= radius && texel_of(p + (dir * exact_t), &ex, &ey)) {
            exact += lights[exact_surface];
            if (exact_t <= capped_radius) exact_capped += lights[exact_surface];
          }
          double s = texel_per_distance * distance;  // one texel away: the texel itself is no source
          while (s <= radius) {
            const V3 q = p + (dir * s);
            if (q.z <= 1e-3) break;
            int sx = 0;
            int sy = 0;
            if (!texel_of(q, &sx, &sy)) break;  // off screen: a miss
            const size_t j = (size_t{static_cast<UINT>(sy)} * TRACE_WIDTH) + static_cast<UINT>(sx);
            const V3 sp = prepared.cpu_position[j];
            const double surface = Length(sp);
            const double along = Length(q);
            if (j != i && along > surface && along < surface + thickness && Length(sp - p) <= radius) {
              const auto& light = prepared.cpu_light[j];
              const double lum = Luminance(light[0], light[1], light[2]);
              any += lum;
              if (Dot(prepared.cpu_normal[j], dir) < 0) front += lum;
              break;
            }
            s += 0.5 * texel_per_distance * std::max(q.z, 1e-3);
          }
        }
        reference.any[i] = any / RAYS;
        reference.front[i] = front / RAYS;
        reference.exact[i] = exact / RAYS;
        reference.exact_capped[i] = exact_capped / RAYS;
      }
    }
  };
  constexpr UINT THREADS = 8;  // half of ATN's 16 V-cache threads
  std::vector<std::thread> threads;
  for (UINT thread = 0; thread < THREADS; ++thread) {
    threads.emplace_back(rows, (REFERENCE_STRIDE / 2) + (thread * REFERENCE_STRIDE), THREADS * REFERENCE_STRIDE);
  }
  for (auto& thread : threads) thread.join();
  return reference;
}

struct Score {
  double bias = 0;
  double error = 0;
  double sum = 0;  // the trace's sum over the counted texels
  size_t texels = 0;
};

// Over the reference texels whose reference is above 1% of the largest.
// `surfaces` / `which`: only texels showing that surface (information).
Score Compare(const std::vector<double>& trace, const std::vector<double>& reference, const std::vector<int>* surfaces = nullptr, int which = 0) {
  double largest = 0;
  for (UINT y = 0; y < TRACE_HEIGHT; ++y) {
    for (UINT x = 0; x < TRACE_WIDTH; ++x) {
      if (IsReferenceTexel(x, y)) largest = std::max(largest, reference[(size_t{y} * TRACE_WIDTH) + x]);
    }
  }
  double sum_trace = 0;
  double sum_reference = 0;
  double sum_error = 0;
  Score score;
  for (UINT y = 0; y < TRACE_HEIGHT; ++y) {
    for (UINT x = 0; x < TRACE_WIDTH; ++x) {
      const size_t i = (size_t{y} * TRACE_WIDTH) + x;
      if (!IsReferenceTexel(x, y) || !(reference[i] > 0.01 * largest)) continue;
      if (surfaces != nullptr && (*surfaces)[i] != which) continue;
      sum_trace += trace[i];
      sum_reference += reference[i];
      sum_error += std::abs(trace[i] - reference[i]);
      ++score.texels;
    }
  }
  score.bias = (sum_trace - sum_reference) / std::max(sum_reference, 1e-30);
  score.error = sum_error / std::max(sum_reference, 1e-30);
  score.sum = sum_trace;
  return score;
}

std::vector<double> Lum(const std::vector<std::array<double, 3>>& rgb) {
  std::vector<double> lum(rgb.size());
  for (size_t i = 0; i < rgb.size(); ++i) lum[i] = Luminance(rgb[i][0], rgb[i][1], rgb[i][2]);
  return lum;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <repository>\n");
    return 2;
  }
  repository = argv[1];
  if (!tw_test::Warp()) std::printf("note: not on WARP (RENODX_TW_TEST_WARP unset): the bars are WARP's\n");
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                               nullptr, &context))) {
    return 3;
  }
  const auto vertex = Compile("light_bounce_vs.vs_5_0.hlsl", "vs_5_0");
  if (vertex.empty() || FAILED(device->CreateVertexShader(vertex.data(), vertex.size(), nullptr, &full_screen))) return 3;
  const Passes passes = {PixelShader(Compile("light_bounce_prepare.ps_5_0.hlsl", "ps_5_0")),
                         PixelShader(Compile("light_bounce_levels.ps_5_0.hlsl", "ps_5_0")),
                         PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0"))};
  bool emitter_mutated = false;
  bool scale_mutated = false;
  const auto emitter = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0",
                                           {"t_prepared_light.Load(int3(sample_texel, level))", "t_prepared_light.Load(int3(int2(v0.xy), 0))"},
                                           &emitter_mutated));
  const auto darker = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", {"bounce += light * share;", "bounce += 0.8f * light * share;"},
                                          &scale_mutated));
  bool cap_mutated = false;
  const auto uncapped = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", {"0.25f * viewport.y", "1e9f"}, &cap_mutated));
  if (!passes.prepare || !passes.levels || !passes.trace || !emitter || !darker || !uncapped || !cap_mutated) return 3;
  std::printf("controls' source text found: emitter %s, x 0.8 %s\n", emitter_mutated ? "yes" : "NO", scale_mutated ? "yes" : "NO");
  if (!emitter_mutated || !scale_mutated) ++invalid;

  struct SceneCase {
    const char* name;
    double size;
    bool pole;
    double radius;
  };
  const SceneCase scenes[] = {{"room r3", 1, false, 3}, {"room+pole r3", 1, true, 3}, {"room x5 r20", 5, false, 20}, {"room+pole x5 r20", 5, true, 20}};
  for (const SceneCase& scene_case : scenes) {
    std::printf("\n== %s (radius %.0f m, thickness %.2f m, Quarter %u x %u, frames 0-%u)\n", scene_case.name, scene_case.radius, THICKNESS,
                TRACE_WIDTH, TRACE_HEIGHT, FRAMES - 1);
    const Prepared prepared = Prepare(Room(scene_case.size, scene_case.pole), passes);
    const Reference reference = MakeReference(prepared, scene_case.radius, 7, scene_case.size, scene_case.pole);
    const Reference second = MakeReference(prepared, scene_case.radius, 1000003, scene_case.size, scene_case.pole);
    std::vector<int> surfaces(prepared.cpu_position.size());
    for (size_t i = 0; i < surfaces.size(); ++i) surfaces[i] = SurfaceOf(prepared.cpu_position[i], scene_case.size);
    {
      const Score exact = Compare(reference.any, reference.exact);
      std::printf("   (information) the depth-march reference against the exact-plane one: bias %+.4f, L1 %.4f\n", exact.bias, exact.error);
      for (int which : {1, 2, 4}) {
        const Score part = Compare(reference.any, reference.exact, &surfaces, which);
        std::printf("     on the %s: bias %+.4f, L1 %.4f over %zu texels\n", (which == 1) ? "side wall" : ((which == 2) ? "floor" : "back wall"),
                    part.bias, part.error, part.texels);
      }
    }
    const Score self = Compare(second.any, reference.any);
    const bool valid = self.error <= 0.05;
    std::printf("   V1 reference vs its second seed: L1 %.4f over %zu texels (bar <= 0.05)  %s\n", self.error, self.texels, valid ? "ok" : "INVALID");
    invalid += valid ? 0 : 1;

    struct Cell {
      const char* name;
      float steps, slices;
      bool auto_thickness, backface, gated;
    };
    const Cell cells[] = {{"32 steps, 1 dir, Auto Thickness off, Back-Face off", 32, 1, false, false, true},
                          {"32 steps, 1 dir, Auto Thickness off, Back-Face on", 32, 1, false, true, true},
                          {"32 steps, 1 dir, Auto Thickness on (shipped), Back-Face off", 32, 1, true, false, false},
                          {"8 steps, 2 dirs, Auto Thickness off, Back-Face off", 8, 2, false, false, false}};
    std::vector<double> off_lum;
    std::vector<double> on_lum;
    for (const Cell& cell : cells) {
      bool finite = true;
      const LightBounceConstants lb = Settings(scene_case.radius, cell.steps, cell.slices, cell.auto_thickness, cell.backface, 0);
      const auto first_half = Lum(Trace(prepared, passes.trace.Get(), lb, 0, FRAMES / 2, &finite));
      const auto second_half = Lum(Trace(prepared, passes.trace.Get(), lb, FRAMES / 2, FRAMES / 2, &finite));
      std::vector<double> mean(first_half.size());
      for (size_t i = 0; i < mean.size(); ++i) mean[i] = 0.5 * (first_half[i] + second_half[i]);
      const auto& against = cell.backface ? reference.front : reference.any;
      const Score score = Compare(mean, against);
      const Score halves = Compare(first_half, second_half);
      std::printf("   %s: bias %+.4f, L1 %.4f over %zu texels; half cycles apart (L1) %.4f%s\n", cell.name, score.bias, score.error, score.texels,
                  halves.error, cell.gated ? "" : "  (information)");
      if (cell.gated && !cell.backface) {
        const Score exact = Compare(mean, reference.exact);
        std::printf("     (information) against the exact-plane reference: bias %+.4f, L1 %.4f\n", exact.bias, exact.error);
        const Score capped = Compare(mean, reference.exact_capped);
        std::printf("     (information) against the exact-plane reference within the trace's radius cap: bias %+.4f, L1 %.4f\n", capped.bias, capped.error);
        for (int which : {1, 2, 4}) {
          const Score part = Compare(mean, against, &surfaces, which);
          std::printf("     on the %s: bias %+.4f, L1 %.4f over %zu texels\n", (which == 1) ? "side wall" : ((which == 2) ? "floor" : "back wall"),
                      part.bias, part.error, part.texels);
        }
      }
      if (cell.gated) {
        Verdict(std::abs(score.bias) <= 0.10, "     B1 |bias| %.4f <= 0.10", std::abs(score.bias));
        Verdict(score.error <= 0.20, "     B2 L1 %.4f <= 0.20", score.error);
        Verdict(finite, "     B3 every traced texel finite");
      }
      if (cell.gated && !cell.backface) off_lum = mean;
      if (cell.gated && cell.backface) on_lum = mean;
    }
    {
      // Information: the trace without its screen-radius cap (a source mutant), against the exact-plane reference.
      bool finite = true;
      const LightBounceConstants lb = Settings(scene_case.radius, 32, 1, false, false, 0);
      const Score open = Compare(Lum(Trace(prepared, uncapped.Get(), lb, 0, FRAMES, &finite)), reference.exact);
      std::printf("   (information) the trace without its radius cap, against the exact-plane reference: bias %+.4f, L1 %.4f\n", open.bias, open.error);
    }
    if (scene_case.pole) {
      double off_sum = 0;
      double on_sum = 0;
      for (size_t i = 0; i < off_lum.size(); ++i) off_sum += off_lum[i], on_sum += on_lum[i];
      Verdict(off_sum != on_sum, "   C3 CONTROL Back-Face Rejection moves the scene's sum: off %.6g, on %.6g", off_sum, on_sum);
    }
    if (scene_case.size == 1 && !scene_case.pole) {
      const LightBounceConstants lb = Settings(scene_case.radius, 32, 1, false, false, 0);
      bool finite = true;
      const auto a = Trace(prepared, passes.trace.Get(), lb, 0, 4, &finite);
      const auto b = Trace(prepared, passes.trace.Get(), lb, 0, 4, &finite);
      bool equal = true;
      for (size_t i = 0; i < a.size(); ++i) equal = equal && std::memcmp(a[i].data(), b[i].data(), sizeof(a[i])) == 0;
      Verdict(equal, "   A/A the trace twice (frames 0-3) bit-equal");
      const Score c1 = Compare(Lum(Trace(prepared, emitter.Get(), lb, 0, FRAMES, &finite)), reference.any);
      Verdict(c1.error > 0.20, "   C1 CONTROL emitter at the receiver must FAIL B2: L1 %.4f (bias %+.4f)", c1.error, c1.bias);
      const Score c2 = Compare(Lum(Trace(prepared, darker.Get(), lb, 0, FRAMES, &finite)), reference.any);
      Verdict(std::abs(c2.bias) > 0.10, "   C2 CONTROL light x 0.8 must FAIL B1: bias %+.4f (L1 %.4f)", c2.bias, c2.error);
    }
    std::printf("   private %.1f GB (peak %.1f)\n", tw_test::PrivateGb(false), tw_test::PrivateGb(true));
  }
  std::printf("\n%s: %d FAIL, %d INVALID\n", (failures == 0 && invalid == 0) ? "ALL OK" : "NOT OK", failures, invalid);
  return (failures == 0 && invalid == 0) ? 0 : 1;
}
