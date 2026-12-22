// Ryse's Softer Skin Light (skin00 / skin01: Burley's curve in place of the game's two skin blur passes) on the graphics
// card, beside the game's own two shaders, on made surfaces: a skin plane, a dot of light, edges, steps in depth.
// Bars, set before the first run:
//   flat     flat light on a flat surface: unchanged within 0.2 % (RGBA16F target), fixed and random points;
//   dot      one bright pixel: the mean square spread per colour within 5 % of the game's two passes, kinds 0, 1, 2 at full
//            and at 0.3 strength;
//   curve    a hard light edge at 8 angles and a lit disc against the exact curve (20,000 points on the processor): mean
//            absolute error at most 2 % of the light, over the pixels the blur reaches; in the dark past 2 d from an edge at
//            most 1 % anywhere (no copies of the edge);
//   edge     flat light, skin beside not-skin and a near surface 5 cm before a far one: no pixel under 0.99 of it; dark skin
//            2 cm before lit skin: at most 1 % of the light on it; another kind's or an unmarked pixel's light: none;
//   size     the dot's spread in millimetres at 2560x1440, 3840x2160 and 1915x1077 within 3 % of 1280x720's;
//   random   256 frames of random points averaged: within 1 % of the light of the fixed set, mean absolute, on smooth light;
//   tilted   the spread on a surface tilted by 60 degrees within 5 % of the facing one's.
// Controls: planted faults in the shader's text, each over its bar.
// Arguments: the repository, the folder with the game's 0x<hash>.ps_5_0.cso, then optionally a folder for the pictures of a
// made head (raw RGB float, before and after) or --time (both forms' passes on a full screen of skin at 4K).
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
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/rysesonofrome/shared.h"

using Microsoft::WRL::ComPtr;

namespace {

using Float3 = std::array<float, 3>;
using Float4 = std::array<float, 4>;

int failures = 0;

void Judge(bool good, const std::string& line) {
  std::printf("%s  %s\n", good ? "ok  " : "FAIL", line.c_str());
  if (!good) ++failures;
}

void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("%s: 0x%08lx\n", what, static_cast<unsigned long>(result));
  std::exit(2);
}

std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  if (bytes.empty()) {
    std::printf("missing: %s\n", path.string().c_str());
    std::exit(2);
  }
  return bytes;
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

// The game's constants (PER_BATCH): a camera whose picture is 2 x TAN_HALF_HEIGHT high at 1 m, a far distance of 1000 m.
constexpr float TAN_HALF_HEIGHT = 0.1f;
constexpr float FAR_METRES = 1000.f;

// The game's numbers per kind (0xAF8CB4F0), for the exact curve; d as brief 1's fit.
constexpr std::array<Float3, 3> SCATTER = {{{0.492f, 0.471f, 0.375f}, {0.492f, 0.375f, 0.343f}, {0.331f, 0.331f, 0.331f}}};
constexpr std::array<Float3, 3> UNBLURRED = {{{0.03f, 0.03f, 0.08f}, {0.015f, 0.02f, 0.025f}, {0.1f, 0.1f, 0.1f}}};
constexpr std::array<float, 3> WIDTH = {8.f, 1.f, 10.f};

// The scatter distance in metres on the surface.
float ScatterMetres(int kind, float strength, int colour) {
  const float unblurred = std::min((1.f - strength) * UNBLURRED[kind][colour] * 10.f, 1.f);
  return 0.001f * SCATTER[kind][colour] * std::sqrt(1.f - unblurred) * WIDTH[kind] * ((kind == 1) ? 1.f : strength);
}

struct Pixel {
  float metres = 1.f;
  float mark = 0.f;  // MarkOf; 0: not skin
  Float3 colour = {1.f, 1.f, 1.f};
  float specular = 0.f;
  Float3 light = {};
};

float MarkOf(int kind, float strength) { return (static_cast<float>(kind) + strength) / 3.999f; }

struct Scene {
  UINT width = 1280;
  UINT height = 720;
  std::vector<Pixel> pixels;

  // The view ray (z 1) of a pixel's centre, as the shaders have it: y down (CryEngine's view space for its screen passes;
  // with y up the game's own facing would be negative everywhere, its blur always at its least).
  [[nodiscard]] Float3 Ray(float x, float y) const {
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    return {((2.f * (x + 0.5f) / static_cast<float>(width)) - 1.f) * TAN_HALF_HEIGHT * aspect,
            ((2.f * (y + 0.5f) / static_cast<float>(height)) - 1.f) * TAN_HALF_HEIGHT, 1.f};
  }
};

template <typename Function>
Scene MakeScene(UINT width, UINT height, const Function& function) {
  Scene scene = {.width = width, .height = height, .pixels = std::vector<Pixel>(size_t{width} * height)};
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      scene.pixels[(size_t{y} * width) + x] = function(scene, static_cast<int>(x), static_cast<int>(y));
    }
  }
  return scene;
}

struct Picture {
  UINT width;
  UINT height;
  std::vector<Float4> texels;
  [[nodiscard]] const Float4& At(int x, int y) const { return texels[(static_cast<size_t>(y) * width) + static_cast<size_t>(x)]; }
};

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> view;
};

Target MakeTexture(UINT width, UINT height, DXGI_FORMAT format, const void* texels, UINT pitch) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | ((texels == nullptr) ? D3D11_BIND_RENDER_TARGET : 0u)};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = pitch};
  Target made;
  Need(device->CreateTexture2D(&desc, (texels == nullptr) ? nullptr : &data, &made.texture), "texture");
  Need(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.view), "view");
  if (texels == nullptr) Need(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.target), "target");
  return made;
}

// One planted change in the shaders' text (the shared include too).
struct Mutation {
  std::string_view from;
  std::string_view to;
};

// A shader file's text, the change made where it is there; `made` counts it.
std::vector<char> ReadShader(const std::filesystem::path& path, const Mutation& mutation, int* made) {
  const std::vector<char> bytes = ReadFile(path);
  std::string text(bytes.begin(), bytes.end());
  std::erase(text, '\r');
  if (!mutation.from.empty()) {
    if (const size_t at = text.find(mutation.from); at != std::string::npos) {
      text.replace(at, mutation.from.size(), mutation.to);
      ++*made;
    }
  }
  return {text.begin(), text.end()};
}

// Includes relative to the including file, as fxc (the standard handler takes the first file's folder for all).
class Includes final : public ID3DInclude {
 public:
  Includes(std::filesystem::path folder, const Mutation& mutation, int* made) : root_(std::move(folder)), mutation_(mutation), made_(made) {}

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    std::filesystem::path folder = root_;
    for (const auto& [text, path] : opened_) {
      if (text->data() == parent) folder = path;
    }
    const std::filesystem::path path = folder / name;
    opened_.emplace_back(std::make_unique<std::vector<char>>(ReadShader(path, mutation_, made_)), path.parent_path());
    *data = opened_.back().first->data();
    *bytes = static_cast<UINT>(opened_.back().first->size());
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID /*data*/) override { return S_OK; }

 private:
  std::filesystem::path root_;
  Mutation mutation_;
  int* made_;
  std::vector<std::pair<std::unique_ptr<std::vector<char>>, std::filesystem::path>> opened_;
};

ComPtr<ID3D11PixelShader> CompileOurs(const std::filesystem::path& path, const Mutation& mutation, int* made) {
  const std::vector<char> text = ReadShader(path, mutation, made);
  Includes includes(path.parent_path(), mutation, made);
  constexpr std::array<D3D_SHADER_MACRO, 3> MACROS = {{{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {}}};
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT result = D3DCompile(text.data(), text.size(), path.string().c_str(), MACROS.data(), &includes, "main", "ps_5_0",
                                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
  if (FAILED(result)) {
    std::printf("%s\n", (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "no compiler text");
    std::exit(2);
  }
  ComPtr<ID3D11PixelShader> shader;
  Need(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "pixel shader");
  return shader;
}

struct Passes {
  ComPtr<ID3D11PixelShader> first;
  ComPtr<ID3D11PixelShader> second;
};

// The scene's textures and the two passes' targets; Draw as the game does: pass 1 across, pass 2 down.
class Stage {
 public:
  explicit Stage(const Scene& scene) : width_(scene.width), height_(scene.height) {
    const size_t count = scene.pixels.size();
    {
      std::vector<float> depth(count);
      std::ranges::transform(scene.pixels, depth.begin(), [](const Pixel& pixel) { return pixel.metres / FAR_METRES; });
      depth_ = MakeTexture(width_, height_, DXGI_FORMAT_R32_FLOAT, depth.data(), width_ * 4);
    }
    std::vector<Float4> texels(count);
    const auto upload = [&](auto&& texel) {
      std::ranges::transform(scene.pixels, texels.begin(), texel);
      return MakeTexture(width_, height_, DXGI_FORMAT_R32G32B32A32_FLOAT, texels.data(), width_ * 16);
    };
    colour_ = upload([](const Pixel& pixel) { return Float4{pixel.colour[0], pixel.colour[1], pixel.colour[2], pixel.mark}; });
    specular_ = upload([](const Pixel& pixel) { return Float4{0.f, pixel.specular, 0.f, 0.f}; });
    light_ = upload([](const Pixel& pixel) { return Float4{pixel.light[0], pixel.light[1], pixel.light[2], 0.f}; });
    first_ = MakeTexture(width_, height_, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, 0);
    second_ = MakeTexture(width_, height_, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, 0);

    static const ComPtr<ID3D11VertexShader> vertex_shader = [] {
      constexpr std::string_view TEXT =
          "void main(uint i : SV_VertexID, out float4 p : SV_Position, out float4 t : TEXCOORD0) {"
          "  float2 uv = float2((i << 1) & 2, i & 2); p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); t = float4(uv, 0, 0); }";
      ComPtr<ID3DBlob> code;
      Need(D3DCompile(TEXT.data(), TEXT.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr), "vertex shader text");
      ComPtr<ID3D11VertexShader> shader;
      Need(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "vertex shader");
      return shader;
    }();
    static const ComPtr<ID3D11SamplerState> sampler = [] {
      const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                       .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
      ComPtr<ID3D11SamplerState> made;
      Need(device->CreateSamplerState(&desc, &made), "sampler");
      return made;
    }();
    context->ClearState();
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    const std::array<ID3D11SamplerState*, 5> samplers = {sampler.Get(), sampler.Get(), sampler.Get(), sampler.Get(), sampler.Get()};
    context->PSSetSamplers(0, 5, samplers.data());
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width_), .Height = static_cast<float>(height_), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
  }

  Stage(const Stage&) = delete;
  Stage& operator=(const Stage&) = delete;
  // The scene's textures given back now, not some draws later.
  ~Stage() {
    context->ClearState();
    context->Flush();
  }

  void Draw(const Passes& passes, float skin_curve, uint32_t frame) {
    const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
    const float across = 2.f * TAN_HALF_HEIGHT * aspect;
    constexpr float DOWN = 2.f * TAN_HALF_HEIGHT;
    ShaderInjectData injected = {};
    injected.skin_curve = skin_curve;
    injected.ssao_frame = static_cast<float>(frame);
    const auto injected_buffer = Constants(&injected, sizeof(injected));
    context->PSSetConstantBuffers(13, 1, injected_buffer.GetAddressOf());
    constexpr std::array<ID3D11ShaderResourceView*, 5> NONE = {};
    for (const bool second : {false, true}) {
      const std::array<Float4, 3> batch = {{{second ? 0.f : 1.f / across, second ? 1.f / DOWN : 0.f, 0.f, 0.f},
                                            {0.25f, FAR_METRES, 0.f, 0.f},
                                            {across, DOWN, -across / 2.f, -DOWN / 2.f}}};
      const auto batch_buffer = Constants(batch.data(), sizeof(batch));
      context->PSSetConstantBuffers(0, 1, batch_buffer.GetAddressOf());
      context->PSSetShaderResources(0, 5, NONE.data());
      const Target& target = (second ? second_ : first_);
      // What a discarded pixel keeps.
      constexpr Float4 KEPT = {0.25f, 0.25f, 0.25f, 0.25f};
      context->ClearRenderTargetView(target.target.Get(), KEPT.data());
      context->OMSetRenderTargets(1, target.target.GetAddressOf(), nullptr);
      const std::array<ID3D11ShaderResourceView*, 5> views = {(second ? first_ : light_).view.Get(), depth_.view.Get(), colour_.view.Get(),
                                                              specular_.view.Get(), light_.view.Get()};
      context->PSSetShaderResources(0, 5, views.data());
      context->PSSetShader((second ? passes.second : passes.first).Get(), nullptr, 0);
      context->Draw(3, 0);
    }
    context->OMSetRenderTargets(0, nullptr, nullptr);
  }

  Picture Read() {
    if (staging_ == nullptr) {
      D3D11_TEXTURE2D_DESC desc;
      second_.texture->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      Need(device->CreateTexture2D(&desc, nullptr, &staging_), "staging");
    }
    context->CopyResource(staging_.Get(), second_.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Need(context->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    Picture picture = {.width = width_, .height = height_, .texels = std::vector<Float4>(size_t{width_} * height_)};
    for (UINT y = 0; y < height_; ++y) {
      const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
      for (size_t i = 0; i < size_t{width_} * 4; ++i) {
        // Half to float: finite values.
        const uint16_t half = row[i];
        const int exponent = (half >> 10) & 31;
        const auto fraction = static_cast<float>(half & 1023);
        const float value = (exponent == 0) ? std::ldexp(fraction, -24) : std::ldexp(1024.f + fraction, exponent - 25);
        picture.texels[(size_t{y} * width_) + (i / 4)][i % 4] = ((exponent == 31) ? NAN : ((half & 0x8000) != 0 ? -value : value));
      }
    }
    context->Unmap(staging_.Get(), 0);
    return picture;
  }

 private:
  static ComPtr<ID3D11Buffer> Constants(const void* data, size_t size) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = (static_cast<UINT>(size) + 15u) & ~15u, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    std::vector<char> padded(desc.ByteWidth);
    std::copy_n(static_cast<const char*>(data), size, padded.begin());
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
    ComPtr<ID3D11Buffer> buffer;
    Need(device->CreateBuffer(&desc, &initial, &buffer), "constants");
    return buffer;
  }

  UINT width_;
  UINT height_;
  Target depth_, colour_, specular_, light_, first_, second_;
  ComPtr<ID3D11Texture2D> staging_;
};

constexpr float FIXED_POINTS = 1.f;
constexpr float RANDOM_POINTS = 2.f;

Picture Draw(const Scene& scene, const Passes& passes, float skin_curve = FIXED_POINTS) {
  Stage stage(scene);
  stage.Draw(passes, skin_curve, 7);
  return stage.Read();
}

// The distance at which red's scatter distance covers `pixels` pixels.
float DistanceFor(int kind, float strength, UINT height, float pixels) {
  return ScatterMetres(kind, strength, 0) / pixels * static_cast<float>(height) / (2.f * TAN_HALF_HEIGHT);
}

float MetresPerPixel(float distance, UINT height) { return distance * 2.f * TAN_HALF_HEIGHT / static_cast<float>(height); }

// One bright pixel in the middle of a skin plane, its normal turned from the camera by `degrees` toward `across`, `down`.
Scene Dot(UINT width, UINT height, int kind, float strength, float distance, float degrees = 0.f, float across = 1.f, float down = 0.f) {
  const float turn = degrees * std::numbers::pi_v<float> / 180.f;
  const Float3 normal = {std::sin(turn) * across, std::sin(turn) * down, -std::cos(turn)};
  return MakeScene(width, height, [=](const Scene& scene, int x, int y) {
    const Float3 ray = scene.Ray(static_cast<float>(x), static_cast<float>(y));
    const bool lit = (x == static_cast<int>(width / 2) && y == static_cast<int>(height / 2));
    const float value = (lit ? 1000.f : 0.f);
    return Pixel{.metres = normal[2] * distance / ((normal[0] * ray[0]) + (normal[1] * ray[1]) + (normal[2] * ray[2])),
                 .mark = MarkOf(kind, strength), .light = {value, value, value}};
  });
}

// The light's mean square distance from the dot on the surface, in square metres, per colour.
Float3 Spread(const Scene& scene, const Picture& picture) {
  const auto place = [&](int x, int y) {
    const Float3 ray = scene.Ray(static_cast<float>(x), static_cast<float>(y));
    const float metres = scene.pixels[(static_cast<size_t>(y) * scene.width) + static_cast<size_t>(x)].metres;
    return Float3{ray[0] * metres, ray[1] * metres, metres};
  };
  const Float3 dot = place(static_cast<int>(scene.width / 2), static_cast<int>(scene.height / 2));
  std::array<double, 3> sum = {};
  std::array<double, 3> square = {};
  for (int y = 0; y < static_cast<int>(scene.height); ++y) {
    for (int x = 0; x < static_cast<int>(scene.width); ++x) {
      const Float4& texel = picture.At(x, y);
      if (texel[0] == 0.f && texel[1] == 0.f && texel[2] == 0.f) continue;
      const Float3 here = place(x, y);
      const double distance = std::pow(here[0] - dot[0], 2.0) + std::pow(here[1] - dot[1], 2.0) + std::pow(here[2] - dot[2], 2.0);
      for (size_t colour = 0; colour < 3; ++colour) {
        sum[colour] += texel[colour];
        square[colour] += texel[colour] * distance;
      }
    }
  }
  Float3 result = {};
  for (size_t colour = 0; colour < 3; ++colour) result[colour] = static_cast<float>(square[colour] / sum[colour]);
  return result;
}

float WorstRatio(const Float3& value, const Float3& reference) {
  float worst = 0.f;
  for (size_t colour = 0; colour < 3; ++colour) worst = std::max(worst, std::abs((value[colour] / reference[colour]) - 1.f));
  return worst;
}

std::string Text(const Float3& value, float scale = 1.f) {
  return std::format("{:.4g} {:.4g} {:.4g}", value[0] * scale, value[1] * scale, value[2] * scale);
}

// The exact curve's points: radii (in scatter distances) of equal shares of its light, on a spiral.
const std::vector<std::array<float, 2>>& ExactPoints() {
  static const std::vector<std::array<float, 2>> points = [] {
    constexpr int COUNT = 20000;
    std::vector<std::array<float, 2>> made(COUNT);
    for (int i = 0; i < COUNT; ++i) {
      const double outside = 1.0 - ((i + 0.5) / COUNT);
      double low = 0.0;
      double high = 80.0;
      for (int step = 0; step < 60; ++step) {
        const double middle = (low + high) / 2.0;
        ((0.25 * std::exp(-middle)) + (0.75 * std::exp(-middle / 3.0)) > outside ? low : high) = middle;
      }
      const double angle = i * 2.399963229728653;
      made[i] = {static_cast<float>(low * std::cos(angle)), static_cast<float>(low * std::sin(angle))};
    }
    return made;
  }();
  return points;
}

// The worst colour's difference from the game's two passes.
float DotSpreadError(const Passes& game, const Passes& ours, int kind, float strength) {
  const Scene scene = Dot(1280, 720, kind, strength, DistanceFor(kind, strength, 720, 8.f));
  const Float3 theirs = Spread(scene, Draw(scene, game));
  const Float3 mine = Spread(scene, Draw(scene, ours));
  const float worst = WorstRatio(mine, theirs);
  std::printf("      kind %d strength %.2f: mean square spread, mm2: the game %s, ours %s, worst %.2f %%\n", kind, strength, Text(theirs, 1e6f).c_str(),
              Text(mine, 1e6f).c_str(), 100.f * worst);
  return worst;
}

// Skin on the left (light `left`), beside it `right`; the least and the most of the skin's result in red.
std::array<float, 2> LeftRange(const Passes& passes, float mode, const Pixel& left, const Pixel& right) {
  const Scene scene = MakeScene(1280, 720, [&](const Scene&, int x, int y) { return (x + (y / 3) < 760) ? left : right; });
  const Picture picture = Draw(scene, passes, mode);
  std::array<float, 2> range = {1e9f, -1e9f};
  for (int y = 0; y < 720; ++y) {
    for (int x = 0; x + (y / 3) < 760; ++x) {
      for (size_t colour = 0; colour < 3; ++colour) {
        range[0] = std::min(range[0], picture.At(x, y)[colour]);
        range[1] = std::max(range[1], picture.At(x, y)[colour]);
      }
    }
  }
  return range;
}

constexpr float FULL = 0.98f;
constexpr Float3 LIT = {1.f, 1.f, 1.f};

struct CurveError {
  Float3 mean = {};
  float most = 0.f;
  float dark = 0.f;  // the most past 2 d from an edge, on its dark side
};

constexpr int DISC = 8;

// The fixed set against the exact curve: a hard light edge at one of 8 angles, or a lit disc (3 d of red) for `shape` DISC.
CurveError AgainstExactCurve(const Passes& passes, int shape) {
  const float distance = DistanceFor(0, FULL, 720, 8.f);
  const float per_pixel = MetresPerPixel(distance, 720);
  const float disc_radius = 3.f * ScatterMetres(0, FULL, 0);
  const float angle = (static_cast<float>(shape) * std::numbers::pi_v<float> / 4.f) + 0.2f;
  // The exact light by the distance (in d) from the edge or from the disc's centre, per colour.
  constexpr int STEPS = 1600;
  constexpr float REACH = 20.f;
  static std::map<bool, std::array<std::vector<float>, 3>> tables;
  auto& table = tables[shape == DISC];
  if (table[0].empty()) {
    for (size_t colour = 0; colour < 3; ++colour) {
      const float radius = disc_radius / ScatterMetres(0, FULL, static_cast<int>(colour));
      for (int i = 0; i <= STEPS; ++i) {
        const float t = ((2.f * static_cast<float>(i) / STEPS) - 1.f) * REACH;
        const auto lit = std::ranges::count_if(ExactPoints(), [&](const auto& point) {
          return (shape == DISC) ? std::hypot(point[0] + t, point[1]) < radius : point[0] + t > 0.f;
        });
        table[colour].push_back(static_cast<float>(lit) / static_cast<float>(ExactPoints().size()));
      }
    }
  }
  const auto along = [&](int x, int y) {
    const float across = (static_cast<float>(x) - 639.5f) * per_pixel;
    const float down = (static_cast<float>(y) - 359.5f) * per_pixel;
    return (shape == DISC) ? std::hypot(across, down) : (across * std::cos(angle)) + (down * std::sin(angle));
  };
  const Scene scene = MakeScene(1280, 720, [&](const Scene&, int x, int y) {
    const bool lit = (shape == DISC) ? along(x, y) < disc_radius : along(x, y) > 0.f;
    return Pixel{.metres = distance, .mark = MarkOf(0, FULL), .light = lit ? LIT : Float3{}};
  });
  const Picture picture = Draw(scene, passes);
  std::array<double, 3> sum = {};
  std::array<double, 3> count = {};
  CurveError result;
  for (int y = 100; y < 620; ++y) {
    for (int x = 380; x < 900; ++x) {
      for (size_t colour = 0; colour < 3; ++colour) {
        const float t = along(x, y) / ScatterMetres(0, FULL, static_cast<int>(colour));
        if (std::abs(t) > ((shape == DISC) ? 9.f : 6.f)) continue;
        const float error = std::abs(picture.At(x, y)[colour] - table[colour][static_cast<size_t>(std::lround(((t / REACH) + 1.f) * STEPS / 2.f))]);
        sum[colour] += error;
        count[colour] += 1.0;
        result.most = std::max(result.most, error);
        if (shape != DISC && t < -2.f) result.dark = std::max(result.dark, error);
      }
    }
  }
  for (size_t colour = 0; colour < 3; ++colour) result.mean[colour] = static_cast<float>(sum[colour] / count[colour]);
  return result;
}

float ScreenSizeError(const Passes& passes, const std::vector<std::array<UINT, 2>>& sizes) {
  const float distance = DistanceFor(0, FULL, 720, 8.f);
  const Scene base = Dot(1280, 720, 0, FULL, distance);
  const Float3 reference = Spread(base, Draw(base, passes));
  float worst = 0.f;
  for (const auto& [width, height] : sizes) {
    const Scene scene = Dot(width, height, 0, FULL, distance);
    const Float3 spread = Spread(scene, Draw(scene, passes));
    for (size_t colour = 0; colour < 3; ++colour) worst = std::max(worst, std::abs(std::sqrt(spread[colour] / reference[colour]) - 1.f));
    std::printf("      %ux%u: spread %.3f mm, 1280x720: %.3f mm (red)\n", width, height, 1000.f * std::sqrt(spread[0]), 1000.f * std::sqrt(reference[0]));
  }
  return worst;
}

float SilhouetteLeak(const Passes& passes, float mode) {
  const float distance = DistanceFor(0, FULL, 720, 8.f);
  return LeftRange(passes, mode, {.metres = distance, .mark = MarkOf(0, FULL)}, {.metres = distance + 0.02f, .mark = MarkOf(0, FULL), .light = LIT})[1];
}

float NotSkinEdge(const Passes& passes, float mode) {
  const float distance = DistanceFor(0, FULL, 720, 8.f);
  return LeftRange(passes, mode, {.metres = distance, .mark = MarkOf(0, FULL), .light = LIT}, {.metres = distance})[0];
}

// A made head: ellipsoids for the head, nose, brow, lips and an ear (skin), eyes, hair and a collar (not skin), lit by one
// hard light from the left with a small fill. `before`: the light without any blur.
struct Shape {
  Float3 centre;
  Float3 radii;
  int material;  // 0 skin, 1 eye, 2 hair, 3 cloth
};

const std::vector<Shape> HEAD = {
    {{0.f, 0.f, 1.3f}, {0.075f, 0.105f, 0.095f}, 0},           {{0.f, -0.012f, 1.205f}, {0.013f, 0.026f, 0.024f}, 0},
    {{0.f, -0.028f, 1.193f}, {0.017f, 0.010f, 0.015f}, 0},      {{0.f, 0.034f, 1.222f}, {0.05f, 0.012f, 0.018f}, 0},
    {{0.f, -0.054f, 1.213f}, {0.024f, 0.006f, 0.012f}, 0},      {{0.f, -0.065f, 1.216f}, {0.02f, 0.007f, 0.013f}, 0},
    {{0.f, -0.092f, 1.228f}, {0.026f, 0.017f, 0.02f}, 0},       {{-0.078f, 0.f, 1.31f}, {0.008f, 0.03f, 0.018f}, 0},
    {{0.f, -0.17f, 1.33f}, {0.05f, 0.1f, 0.05f}, 0},            {{-0.029f, 0.014f, 1.222f}, {0.0135f, 0.009f, 0.012f}, 1},
    {{0.029f, 0.014f, 1.222f}, {0.0135f, 0.009f, 0.012f}, 1},   {{0.f, 0.05f, 1.325f}, {0.082f, 0.085f, 0.1f}, 2},
    {{0.f, -0.2f, 1.32f}, {0.13f, 0.055f, 0.1f}, 3},
};

struct Hit {
  float distance = 1e9f;
  const Shape* shape = nullptr;
};

Hit Trace(const Float3& origin, const Float3& direction) {
  Hit nearest;
  for (const Shape& shape : HEAD) {
    float a = 0.f;
    float b = 0.f;
    float c = -1.f;
    for (size_t i = 0; i < 3; ++i) {
      const float from = (origin[i] - shape.centre[i]) / shape.radii[i];
      const float along = direction[i] / shape.radii[i];
      a += along * along;
      b += from * along;
      c += from * from;
    }
    const float root = (b * b) - (a * c);
    if (root <= 0.f) continue;
    const float distance = (-b - std::sqrt(root)) / a;
    if (distance > 1e-4f && distance < nearest.distance) nearest = {.distance = distance, .shape = &shape};
  }
  return nearest;
}

Float3 Normalized(Float3 value) {
  const float length = std::hypot(value[0], value[1], value[2]);
  for (float& part : value) part /= length;
  return value;
}

// Fixed noise, 0 - 1, smooth between its lattice's points.
float Noise(float x, float y) {
  const auto lattice = [](int column, int row) {
    uint32_t hash = (static_cast<uint32_t>(column) * 374761393u) + (static_cast<uint32_t>(row) * 668265263u);
    hash = (hash ^ (hash >> 13)) * 1274126177u;
    return static_cast<float>((hash ^ (hash >> 16)) & 0xFFFFFFu) / 16777216.f;
  };
  const float column = std::floor(x);
  const float row = std::floor(y);
  const float u = x - column;
  const float v = y - row;
  const auto i = static_cast<int>(column);
  const auto j = static_cast<int>(row);
  return std::lerp(std::lerp(lattice(i, j), lattice(i + 1, j), u), std::lerp(lattice(i, j + 1), lattice(i + 1, j + 1), u), v);
}

void HeadPictures(const std::filesystem::path& folder, const Passes& game, const Passes& ours) {
  constexpr UINT SIDE = 1080;
  std::vector<Float3> others(size_t{SIDE} * SIDE);
  const Scene scene = MakeScene(SIDE, SIDE, [&](const Scene& made, int x, int y) {
    Float3 ray = made.Ray(static_cast<float>(x), static_cast<float>(y));
    ray[1] = -ray[1];  // the head's y is up
    const Hit hit = Trace({}, ray);
    Float3& other = others[(static_cast<size_t>(y) * SIDE) + static_cast<size_t>(x)];
    if (hit.shape == nullptr) {
      other = {0.02f, 0.022f, 0.026f};
      return Pixel{.metres = 20.f};
    }
    const Float3 place = {ray[0] * hit.distance, ray[1] * hit.distance, ray[2] * hit.distance};
    Float3 normal;
    for (size_t i = 0; i < 3; ++i) normal[i] = (place[i] - hit.shape->centre[i]) / (hit.shape->radii[i] * hit.shape->radii[i]);
    normal = Normalized(normal);
    // Pores: about 1 mm apart.
    if (hit.shape->material == 0) {
      const auto height = [&](float across, float down) { return Noise((place[0] + across) * 1100.f, (place[1] + down) * 1100.f); };
      normal[0] += 0.35f * (height(0.0004f, 0.f) - height(-0.0004f, 0.f));
      normal[1] += 0.35f * (height(0.f, 0.0004f) - height(0.f, -0.0004f));
      normal = Normalized(normal);
    }
    const Float3 to_light = Normalized({-0.75f, 0.42f, -0.55f});
    const float facing = std::max((normal[0] * to_light[0]) + (normal[1] * to_light[1]) + (normal[2] * to_light[2]), 0.f);
    const Float3 start = {place[0] + (normal[0] * 3e-4f), place[1] + (normal[1] * 3e-4f), place[2] + (normal[2] * 3e-4f)};
    const float sun = ((facing > 0.f && Trace(start, to_light).shape == nullptr) ? 2.2f * facing : 0.f);
    const float fill = 0.10f + (0.05f * normal[1]);
    const Float3 lit = {(sun * 1.f) + fill, (sun * 0.93f) + fill, (sun * 0.82f) + (fill * 1.1f)};
    constexpr std::array<Float3, 4> ALBEDO = {{{0.62f, 0.40f, 0.30f}, {0.75f, 0.73f, 0.70f}, {0.05f, 0.035f, 0.025f}, {0.25f, 0.06f, 0.05f}}};
    const Float3& albedo = ALBEDO[hit.shape->material];
    if (hit.shape->material != 0) {
      other = {lit[0] * albedo[0], lit[1] * albedo[1], lit[2] * albedo[2]};
      return Pixel{.metres = place[2]};
    }
    const Float3 root = {std::sqrt(albedo[0]), std::sqrt(albedo[1]), std::sqrt(albedo[2])};
    return Pixel{.metres = place[2], .mark = MarkOf(0, 0.6f), .colour = root, .light = {lit[0] * root[0], lit[1] * root[1], lit[2] * root[2]}};
  });
  for (const auto& [name, passes, mode] : {std::tuple{"game", &game, FIXED_POINTS}, std::tuple{"curve", &ours, FIXED_POINTS},
                                           std::tuple{"curve_random", &ours, RANDOM_POINTS}}) {
    const Picture picture = Draw(scene, *passes, mode);
    std::vector<Float3> shown = others;
    for (size_t i = 0; i < shown.size(); ++i) {
      if (scene.pixels[i].mark != 0.f) shown[i] = {picture.texels[i][0], picture.texels[i][1], picture.texels[i][2]};
    }
    std::ofstream(folder / std::format("head_{}_{}.raw", name, SIDE), std::ios::binary)
        .write(reinterpret_cast<const char*>(shown.data()), static_cast<std::streamsize>(shown.size() * sizeof(Float3)));
  }
  std::printf("head pictures written, %ux%u\n", SIDE, SIDE);
}

void TimePasses(const Passes& game, const Passes& ours) {
  // A face over the whole 4K screen, 0.25 m of it from top to bottom.
  const Scene scene = MakeScene(3840, 2160, [](const Scene&, int x, int y) {
    const float value = 0.5f + (0.4f * std::sin(static_cast<float>(x + y) * 0.01f));
    return Pixel{.metres = 0.25f / (2.f * TAN_HALF_HEIGHT), .mark = MarkOf(0, 0.6f), .light = {value, value, value}};
  });
  Stage stage(scene);
  const auto query = [](D3D11_QUERY kind) {
    const D3D11_QUERY_DESC desc = {.Query = kind};
    ComPtr<ID3D11Query> made;
    Need(device->CreateQuery(&desc, &made), "query");
    return made;
  };
  const auto disjoint = query(D3D11_QUERY_TIMESTAMP_DISJOINT);
  const auto begin = query(D3D11_QUERY_TIMESTAMP);
  const auto end = query(D3D11_QUERY_TIMESTAMP);
  const auto wait = [](ID3D11Query* asked, void* data, UINT size) {
    while (context->GetData(asked, data, size, 0) == S_FALSE) Sleep(0);
  };
  std::map<std::string, std::vector<double>> times;
  for (uint32_t round = 0; round < 40; ++round) {
    for (const auto& [name, passes, mode] : {std::tuple{"game", &game, FIXED_POINTS}, std::tuple{"curve, fixed", &ours, FIXED_POINTS},
                                             std::tuple{"curve, random", &ours, RANDOM_POINTS}}) {
      context->Begin(disjoint.Get());
      context->End(begin.Get());
      stage.Draw(*passes, mode, round);
      context->End(end.Get());
      context->End(disjoint.Get());
      context->Flush();
      UINT64 first = 0;
      UINT64 last = 0;
      D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
      wait(begin.Get(), &first, sizeof(first));
      wait(end.Get(), &last, sizeof(last));
      wait(disjoint.Get(), &clock, sizeof(clock));
      if (clock.Disjoint == FALSE && round >= 5) times[name].push_back(1000.0 * static_cast<double>(last - first) / static_cast<double>(clock.Frequency));
    }
  }
  for (auto& [name, list] : times) {
    std::ranges::sort(list);
    std::printf("both passes at 3840x2160, all skin, %s: median %.3f ms, fastest %.3f, slowest %.3f, %zu draws\n", name.c_str(), list[list.size() / 2],
                list.front(), list.back(), list.size());
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::filesystem::path repository = argv[1];
  const std::filesystem::path game_shaders = argv[2];
  const std::string option = (argc > 3) ? argv[3] : "";

  const auto adapter = tw_test::Adapter();
  Need(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context), "device");

  const auto load_game = [&](const char* hash) {
    const std::vector<char> code = ReadFile(game_shaders / std::format("{}.ps_5_0.cso", hash));
    ComPtr<ID3D11PixelShader> shader;
    Need(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader), hash);
    return shader;
  };
  const Passes game = {.first = load_game("0xEDDDA22B"), .second = load_game("0xAF8CB4F0")};
  const std::filesystem::path shaders = repository / "src/games/rysesonofrome/shaders";
  const auto compile = [&](const Mutation& mutation) {
    int made = 0;
    Passes passes = {.first = CompileOurs(shaders / "skin00_0xEDDDA22B.ps_5_0.hlsl", mutation, &made),
                     .second = CompileOurs(shaders / "skin01_0xAF8CB4F0.ps_5_0.hlsl", mutation, &made)};
    if (!mutation.from.empty() && made == 0) {
      std::printf("the planted fault's text is not there: %s\n", std::string(mutation.from).c_str());
      std::exit(2);
    }
    return passes;
  };
  const Passes ours = compile({});

  if (option == "--time") {
    TimePasses(game, ours);
    return 0;
  }
  if (!option.empty()) {
    HeadPictures(option, game, ours);
    return 0;
  }

  const float distance = DistanceFor(0, FULL, 720, 8.f);

  for (const float mode : {FIXED_POINTS, RANDOM_POINTS}) {
    // The factor too: a coloured, partly specular skin.
    for (const int kind : {0, 1, 2}) {
      const Pixel skin = {.metres = DistanceFor(kind, FULL, 720, 8.f), .mark = MarkOf(kind, FULL), .colour = {0.8f, 0.6f, 0.5f}, .specular = 0.3f, .light = {1.f, 0.7f, 0.4f}};
      const Scene scene = MakeScene(1280, 720, [&](const Scene&, int, int) { return skin; });
      const Picture picture = Draw(scene, ours, mode);
      const Picture theirs = Draw(scene, game);
      float worst = 0.f;
      float game_worst = 0.f;
      for (size_t i = 0; i < picture.texels.size(); ++i) {
        for (size_t colour = 0; colour < 3; ++colour) {
          const float squared = skin.colour[colour] * skin.colour[colour] * (1.f - (skin.specular * skin.specular));
          const float expected = skin.light[colour] * ((kind == 1) ? squared : std::sqrt(squared));
          const float error = std::abs((picture.texels[i][colour] / expected) - 1.f);
          worst = (error <= worst) ? worst : error;  // a NaN stays
          game_worst = std::max(game_worst, std::abs((theirs.texels[i][colour] / expected) - 1.f));
        }
      }
      Judge(worst <= 0.002f, std::format("flat: kind {}, {} points: worst {:.3f} % (the game's {:.3f} %)", kind, (mode == FIXED_POINTS) ? "fixed" : "random",
                                         100.f * worst, 100.f * game_worst));
    }
  }

  for (const int kind : {0, 1, 2}) {
    for (const float strength : {FULL, 0.3f}) {
      const float worst = DotSpreadError(game, ours, kind, strength);
      Judge(worst <= 0.05f, std::format("dot: kind {} strength {:.2f}: worst {:.2f} %", kind, strength, 100.f * worst));
    }
  }

  {
    float dark = 0.f;
    for (int shape = 0; shape <= DISC; ++shape) {
      const CurveError error = AgainstExactCurve(ours, shape);
      dark = std::max(dark, error.dark);
      Judge(std::ranges::max(error.mean) <= 0.02f,
            std::format("curve: {}: mean error {} % of the light, most {:.1f} %, in the dark {:.2f} %", (shape < DISC) ? std::format("edge {}", shape) : "disc",
                        Text(error.mean, 100.f), 100.f * error.most, 100.f * error.dark));
    }
    Judge(dark <= 0.01f, std::format("curve: past 2 d in the dark: most {:.2f} % of the light", 100.f * dark));
  }

  for (const float mode : {FIXED_POINTS, RANDOM_POINTS}) {
    const char* points = (mode == FIXED_POINTS) ? "fixed" : "random";
    const float not_skin = NotSkinEdge(ours, mode);
    Judge(not_skin >= 0.99f, std::format("edge: skin beside not-skin, {}: least {:.4f} (the game's {:.4f})", points, not_skin, NotSkinEdge(game, mode)));
    const Pixel near_skin = {.metres = distance, .mark = MarkOf(0, FULL), .light = LIT};
    const Pixel far_skin = {.metres = distance + 0.05f, .mark = MarkOf(0, FULL), .light = LIT};
    const float step = std::min(LeftRange(ours, mode, near_skin, far_skin)[0], LeftRange(ours, mode, far_skin, near_skin)[0]);
    Judge(step >= 0.99f, std::format("edge: 5 cm before the background, both sides, {}: least {:.4f}", points, step));
    const float leak = SilhouetteLeak(ours, mode);
    Judge(leak <= 0.01f, std::format("edge: dark skin 2 cm before lit skin, {}: most {:.4f} (the game's {:.4f})", points, leak, SilhouetteLeak(game, mode)));
    const Pixel dark = {.metres = distance, .mark = MarkOf(0, FULL)};
    for (const auto& [name, mark] : {std::pair{"another kind", MarkOf(1, 0.5f)}, std::pair{"hair or cloth", 0.f}}) {
      const float light = LeftRange(ours, mode, dark, {.metres = distance, .mark = mark, .light = {5.f, 5.f, 5.f}})[1];
      Judge(light == 0.f, std::format("edge: light of {}, {}: most {:.4f}", name, points, light));
    }
  }
  {
    const Scene scene = MakeScene(320, 180, [&](const Scene&, int, int) { return Pixel{.metres = distance, .light = {5.f, 5.f, 5.f}}; });
    const Picture picture = Draw(scene, ours);
    Judge(std::ranges::all_of(picture.texels, [](const Float4& texel) { return texel[0] == 0.25f && texel[1] == 0.25f && texel[2] == 0.25f; }),
          "edge: pixels without a mark are left as they are");
  }

  {
    const float worst = ScreenSizeError(ours, {{2560, 1440}, {3840, 2160}, {1915, 1077}});
    Judge(worst <= 0.03f, std::format("size: worst {:.2f} %", 100.f * worst));
  }

  {
    constexpr UINT WIDTH_PIXELS = 512;
    constexpr UINT HEIGHT_PIXELS = 288;
    constexpr float WAVE = 160.f;  // pixels: 20 d of red
    const Scene scene = MakeScene(WIDTH_PIXELS, HEIGHT_PIXELS, [&](const Scene&, int x, int y) {
      const float value = 0.5f + (0.25f * std::sin(6.2831853f * static_cast<float>(x) / WAVE)) + (0.25f * std::cos(6.2831853f * static_cast<float>(y) / WAVE));
      return Pixel{.metres = DistanceFor(0, FULL, HEIGHT_PIXELS, 8.f), .mark = MarkOf(0, FULL), .light = {value, value, value}};
    });
    Stage stage(scene);
    stage.Draw(ours, FIXED_POINTS, 0);
    const Picture fixed = stage.Read();
    std::vector<std::array<double, 3>> sum(fixed.texels.size());
    double noise = 0.0;
    for (uint32_t frame = 0; frame < 256; ++frame) {
      stage.Draw(ours, RANDOM_POINTS, frame);
      const Picture one = stage.Read();
      for (size_t i = 0; i < sum.size(); ++i) {
        for (size_t colour = 0; colour < 3; ++colour) sum[i][colour] += one.texels[i][colour];
        noise += std::abs(one.texels[i][0] - fixed.texels[i][0]);
      }
    }
    double error = 0.0;
    for (size_t i = 0; i < sum.size(); ++i) {
      for (size_t colour = 0; colour < 3; ++colour) error += std::abs((sum[i][colour] / 256.0) - fixed.texels[i][colour]);
    }
    error /= static_cast<double>(sum.size() * 3);
    Judge(error <= 0.01, std::format("random: 256 frames against the fixed set: {:.3f} % of the light (one frame's noise {:.2f} %)", 100.0 * error,
                                     100.0 * noise / static_cast<double>(sum.size() * 256)));
  }

  {
    const Scene facing = Dot(1280, 720, 0, FULL, distance);
    const Float3 reference = Spread(facing, Draw(facing, ours));
    const float half = std::sqrt(0.5f);
    for (const auto& [name, across, down] : {std::tuple{"across", 1.f, 0.f}, std::tuple{"down", 0.f, 1.f}, std::tuple{"diagonal", half, half}}) {
      const Scene tilted = Dot(1280, 720, 0, FULL, distance, 60.f, across, down);
      const Float3 spread = Spread(tilted, Draw(tilted, ours));
      const Float3 theirs = Spread(tilted, Draw(tilted, game));
      const float worst = WorstRatio(spread, reference);
      Judge(worst <= 0.05f, std::format("tilted {}: mean square spread {} mm2, facing {}, worst {:.2f} % (the game's {})", name, Text(spread, 1e6f),
                                        Text(reference, 1e6f), 100.f * worst, Text(theirs, 1e6f)));
    }
  }

  // Planted faults.
  {
    const float no_check = NotSkinEdge(compile({"SkinKind(_tex2.Load(int3(taken.pixel, 0)).w) == surface.kind", "true"}), FIXED_POINTS);
    Judge(no_check < 0.99f, std::format("fault, no skin check: least at the edge {:.4f}", no_check));
    const float pixels = ScreenSizeError(
        compile({"float2 uv = (disc_point.xy / disc_point.z - ViewSpaceParams.zw) / ViewSpaceParams.xy;",
                 "float2 uv = (float2(surface.pixel) + 0.5f + (disc_point.xy - surface.position.xy) * 4000.f) / surface.size;"}),
        {{2560, 1440}});
    Judge(pixels > 0.03f, std::format("fault, width in pixels: {:.1f} %", 100.f * pixels));
    const float swapped = DotSpreadError(game, compile({"SKIN_SCATTER[surface.kind].rgb", "SKIN_SCATTER[surface.kind].bgr"}), 0, FULL);
    Judge(swapped > 0.05f, std::format("fault, red and blue swapped: {:.1f} %", 100.f * swapped));
    const float added = DotSpreadError(game, compile({"  // The game's factor:",
                                                      "  light = lerp(light, _tex4.Load(int3(surface.pixel, 0)).rgb, min(1.f, (1.f - SkinStrength(_tex2.Load(int3("
                                                      "surface.pixel, 0)).w)) * SKIN_UNBLURRED[surface.kind] * 10.f));\n  // The game's factor:"}), 0, 0.3f);
    Judge(added > 0.05f, std::format("fault, the unblurred share added again: {:.1f} %", 100.f * added));
    constexpr std::string_view GAP = "taken.depth_gap = 1000.f * (SkinDepth(taken.pixel) - plane_depth);";
    const float crossing = SilhouetteLeak(compile({GAP, "taken.depth_gap = 0.f;"}), FIXED_POINTS);
    Judge(crossing > 0.01f, std::format("fault, the depth between surfaces not counted: {:.3f} of the light crosses", crossing));
    const float dots = AgainstExactCurve(compile({"read_bell = radius > BELL_FROM * surface.widest;", ""}), 0).dark;
    Judge(dots > 0.01f, std::format("fault, dots without the bell: {:.2f} % in the dark", 100.f * dots));
    const float scaled = SilhouetteLeak(compile({GAP, "taken.depth_gap = (SkinDepth(taken.pixel) - plane_depth) / surface.metres;"}), FIXED_POINTS);
    std::printf("      information: the depth counted as wide as the blur (the real distance): %.3f of the light crosses 2 cm\n", scaled);
  }

  std::printf(failures == 0 ? "ryse_skin: all passed, peak %.2f GB\n" : "ryse_skin: FAILED, peak %.2f GB\n", tw_test::PrivateGb(true));
  return (failures == 0) ? 0 : 1;
}
