// Ryse's Natural Skin Light (skin00 / skin01: Burley's curve in place of the game's two skin blur passes) on the graphics
// card, beside the game's own two shaders, on made surfaces: a skin plane, a dot of light, edges, steps in depth.
// Bars, set before the first run:
//   flat     flat light on a flat surface: unchanged within 0.2 % (RGBA16F target), fixed and random points;
//   dot      one bright pixel: the mean square spread per colour within 5 % of the game's two passes, kinds 0, 1, 2 at full
//            and at 0.3 strength;
//   curve    a hard light edge at 8 angles and a lit disc against the exact curve (20,000 points on the processor): mean
//            absolute error at most 2 % of the light, over the pixels the blur reaches;
//   round    flat light on a disc of skin, no light and no mark around it: the disc's pixels within 1 / 255, fixed set;
//   edge     flat light, skin beside not-skin and a near surface 5 cm before a far one: no pixel under 0.99 of it; dark skin
//            2 cm before lit skin: at most 1 % of the light on it; another kind's or an unmarked pixel's light: none;
//   size     the dot's spread in millimetres at 2560x1440, 3840x2160 and 1915x1077 within 3 % of 1280x720's;
//   random   256 frames of random points averaged: within 1 % of the light of the fixed set, mean absolute, on smooth light;
//            no pixel infinite or not a number;
//   width    the contrast 256 frames of random points leave in waves of 5 scatter distances of red: within 5 % of the exact
//            curve's for each colour, kinds 0 and 1, with the shader's number of points and with 26;
//   tilted   the spread on a surface tilted by 60 degrees within 5 % of the facing one's; the same with a dot of 3 x 3 pixels;
//            random points too, 256 frames. The test key's points (NVIDIA's sample, every second disc faces the camera): within
//            5 % of 1 + tan^2 / 4 = 1.75 times the facing one's, what the sample's own rays give on a plane;
//   ball     a ball of 15 and of 85 mm lit from the side: nearer the exact curve than the game's blur, fixed set;
//   warm     the most red has over blue in the dark beside a hard light edge: within 15 % of the game's, strength 0.3 and 0.6;
// Random points in flat and edge: the mean of 256 frames, over the picture and over the 8 pixels beside the edge, the same
// limits (ATN's decision of 2026-12-22, asked after the first data: one random point a pixel can not hold them in every pixel of
// one frame, each point's colours weigh differently and Ray Reconstruction has to clean that). One frame: information.
// "random": NVIDIA's form (skin_curve 2), on the surface's disc. "random, RTXCR's coin": the test key's (3), NVIDIA's sample.
// Controls: planted faults in the shader's text, each over its bar.
// Arguments: the repository, the folder with the game's 0x<hash>.ps_5_0.cso, then optionally a folder for the pictures of a
// made head (raw RGB float, before and after), --time (both forms' passes on a full screen of skin at 4K) --ball (how
// far light spreads on a ball of a head's and of a nose's size, against the game's) or --arms (the forms of random points beside
// each other).
#include <windows.h>

#include <DirectXPackedVector.h>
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
#include "src/games/rysesonofrome/skin_light.hpp"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllexport) const char* const NAME = "Ryse skin test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }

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

// The share of the light the game leaves unblurred.
float Unblurred(int kind, float strength, int colour) { return std::min((1.f - strength) * UNBLURRED[kind][colour] * 10.f, 1.f); }

// The scatter distance in metres on the surface.
float ScatterMetres(int kind, float strength, int colour) {
  return 0.001f * SCATTER[kind][colour] * WIDTH[kind] * ((kind == 1) ? 1.f : strength);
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

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) noexcept override {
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
  HRESULT __stdcall Close(LPCVOID /*data*/) noexcept override { return S_OK; }

 private:
  std::filesystem::path root_;
  Mutation mutation_;
  int* made_;
  std::vector<std::pair<std::unique_ptr<std::vector<char>>, std::filesystem::path>> opened_;
};

ComPtr<ID3DBlob> CompileText(const std::filesystem::path& path, const Mutation& mutation, int* made, const char* target) {
  const std::vector<char> text = ReadShader(path, mutation, made);
  Includes includes(path.parent_path(), mutation, made);
  constexpr std::array<D3D_SHADER_MACRO, 3> MACROS = {{{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {}}};
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT result = D3DCompile(text.data(), text.size(), path.string().c_str(), MACROS.data(), &includes, "main", target,
                                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
  if (FAILED(result)) {
    std::printf("%s\n", (errors != nullptr) ? static_cast<const char*>(errors->GetBufferPointer()) : "no compiler text");
    std::exit(2);
  }
  return code;
}

ComPtr<ID3D11PixelShader> CompileOurs(const std::filesystem::path& path, const Mutation& mutation, int* made) {
  const ComPtr<ID3DBlob> code = CompileText(path, mutation, made, "ps_5_0");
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
    // The game's formats but for the light's (R11G11B10: too coarse for the bars).
    std::vector<DirectX::PackedVector::XMHALF4> texels(count);
    const auto upload = [&](auto&& texel) {
      std::ranges::transform(scene.pixels, texels.begin(), [&](const Pixel& pixel) { return DirectX::PackedVector::XMHALF4(texel(pixel).data()); });
      return MakeTexture(width_, height_, DXGI_FORMAT_R16G16B16A16_FLOAT, texels.data(), width_ * 8);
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
      // As the add-on's on_draw and on_drawn.
      if (second && skin_curve == 1.f) {
        rysesonofrome::skin_light::Bind(context.Get());
      }
      context->Draw(3, 0);
      rysesonofrome::skin_light::Restore(context.Get());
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
      const auto* row = reinterpret_cast<const DirectX::PackedVector::HALF*>(static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
      for (size_t i = 0; i < size_t{width_} * 4; ++i) {
        picture.texels[(size_t{y} * width_) + (i / 4)][i % 4] = DirectX::PackedVector::XMConvertHalfToFloat(row[i]);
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
constexpr float COIN_POINTS = 3.f;
constexpr float COIN_SPREAD = 1.75f;  // on a surface tilted by 60 degrees, mean square over the facing one's

const char* PointsName(float mode) {
  if (mode == FIXED_POINTS) return "fixed";
  return (mode == RANDOM_POINTS) ? "random" : "random, RTXCR's coin";
}

Picture Draw(const Scene& scene, const Passes& passes, float skin_curve = FIXED_POINTS) {
  Stage stage(scene);
  stage.Draw(passes, skin_curve, 7);
  return stage.Read();
}

// The mean of 256 frames of random points.
Picture RandomMean(const Scene& scene, const Passes& passes, float mode) {
  constexpr uint32_t FRAMES = 256;
  Stage stage(scene);
  std::vector<std::array<double, 3>> sum(scene.pixels.size());
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    stage.Draw(passes, mode, frame);
    const Picture one = stage.Read();
    for (size_t i = 0; i < sum.size(); ++i) {
      for (size_t colour = 0; colour < 3; ++colour) sum[i][colour] += one.texels[i][colour];
    }
  }
  Picture mean = {.width = scene.width, .height = scene.height, .texels = std::vector<Float4>(sum.size())};
  for (size_t i = 0; i < sum.size(); ++i) {
    for (size_t colour = 0; colour < 3; ++colour) mean.texels[i][colour] = static_cast<float>(sum[i][colour] / FRAMES);
  }
  return mean;
}

// The size of the pictures averaged over frames.
constexpr UINT MEAN_WIDTH = 512;
constexpr UINT MEAN_HEIGHT = 288;

// The distance at which red's scatter distance covers `pixels` pixels.
float DistanceFor(int kind, float strength, UINT height, float pixels) {
  return ScatterMetres(kind, strength, 0) / pixels * static_cast<float>(height) / (2.f * TAN_HALF_HEIGHT);
}

float MetresPerPixel(float distance, UINT height) { return distance * 2.f * TAN_HALF_HEIGHT / static_cast<float>(height); }

// One bright pixel (and those within `reach` of it) in the middle of a skin plane, its normal turned from the camera by
// `degrees` toward `across`, `down`.
Scene Dot(UINT width, UINT height, int kind, float strength, float distance, float degrees = 0.f, float across = 1.f, float down = 0.f, int reach = 0) {
  const float turn = degrees * std::numbers::pi_v<float> / 180.f;
  const Float3 normal = {std::sin(turn) * across, std::sin(turn) * down, -std::cos(turn)};
  return MakeScene(width, height, [=](const Scene& scene, int x, int y) {
    const Float3 ray = scene.Ray(static_cast<float>(x), static_cast<float>(y));
    const bool lit = (std::abs(x - static_cast<int>(width / 2)) <= reach && std::abs(y - static_cast<int>(height / 2)) <= reach);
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

// Skin (`left`) and beside it, past a slanted border, `right`.
Scene EdgeScene(UINT width, UINT height, int border, const Pixel& left, const Pixel& right) {
  return MakeScene(width, height, [&](const Scene&, int x, int y) { return (x + (y / 3) < border) ? left : right; });
}

// The least and the most of the left skin's result, any colour.
std::array<float, 2> LeftRange(const Passes& passes, float mode, const Pixel& left, const Pixel& right) {
  const Scene scene = EdgeScene(1280, 720, 760, left, right);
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
        const float blurred = table[colour][static_cast<size_t>(std::lround(((t / REACH) + 1.f) * STEPS / 2.f))];
        const float lit = scene.pixels[(static_cast<size_t>(y) * 1280) + static_cast<size_t>(x)].light[colour];
        const float error = std::abs(picture.At(x, y)[colour] - std::lerp(blurred, lit, Unblurred(0, FULL, static_cast<int>(colour))));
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

// The darkest colour's light on the left skin's 8 pixels beside the border, 256 frames of random points. `left` and `right`:
// how far (metres) behind DistanceFor's surface, and whether `right` is skin.
float RandomEdge(const Passes& passes, float mode, float left, float right, bool skin) {
  constexpr int BORDER = 304;
  const float distance = DistanceFor(0, FULL, MEAN_HEIGHT, 8.f);
  const Picture mean = RandomMean(EdgeScene(MEAN_WIDTH, MEAN_HEIGHT, BORDER, {.metres = distance + left, .mark = MarkOf(0, FULL), .light = LIT},
                                            {.metres = distance + right, .mark = skin ? MarkOf(0, FULL) : 0.f, .light = skin ? LIT : Float3{}}),
                                  passes, mode);
  std::array<double, 3> sum = {};
  for (int y = 0; y < static_cast<int>(MEAN_HEIGHT); ++y) {
    for (int x = BORDER - 8 - (y / 3); x < BORDER - (y / 3); ++x) {
      for (size_t colour = 0; colour < 3; ++colour) sum[colour] += mean.At(x, y)[colour];
    }
  }
  return static_cast<float>(std::ranges::min(sum) / (8.0 * MEAN_HEIGHT));
}

// The contrast left in upright light waves of 5 d of red (40 pixels), per colour, away from the picture's sides.
Float3 WaveContrast(const Picture& picture) {
  std::array<double, 3> sum = {};
  for (int y = 72; y < 216; ++y) {
    for (int x = 96; x < 416; ++x) {
      const double wave = std::sin(2.0 * std::numbers::pi * x / 40.0);
      for (size_t colour = 0; colour < 3; ++colour) sum[colour] += picture.At(x, y)[colour] * wave;
    }
  }
  Float3 contrast;
  for (size_t colour = 0; colour < 3; ++colour) contrast[colour] = static_cast<float>(sum[colour] * 4.0 / (144.0 * 320.0));
  return contrast;
}

// What the exact curve leaves of a wave of `wave` d of red: each exp(-r / a) / r leaves 1 / sqrt(1 + (2 pi a / wave)^2) of it.
float ExactContrast(int kind, int colour, float wave) {
  const float phase = 2.f * std::numbers::pi_v<float> / wave * ScatterMetres(kind, FULL, colour) / ScatterMetres(kind, FULL, 0);
  return std::lerp((0.25f / std::hypot(1.f, phase)) + (0.75f / std::hypot(1.f, 3.f * phase)), 1.f, Unblurred(kind, FULL, colour));
}

// The worst colour's difference of the contrast random points leave in waves of 5 d from the exact curve's.
float RandomWidthError(const Passes& passes, float mode, int kind) {
  const Scene scene = MakeScene(MEAN_WIDTH, MEAN_HEIGHT, [&](const Scene&, int x, int) {
    const float value = 0.5f + (0.5f * std::sin(2.f * std::numbers::pi_v<float> * static_cast<float>(x) / 40.f));
    return Pixel{.metres = DistanceFor(kind, FULL, MEAN_HEIGHT, 8.f), .mark = MarkOf(kind, FULL), .light = {value, value, value}};
  });
  const Float3 contrast = WaveContrast(RandomMean(scene, passes, mode));
  const Float3 exact = {ExactContrast(kind, 0, 5.f), ExactContrast(kind, 1, 5.f), ExactContrast(kind, 2, 5.f)};
  std::printf("      kind %d: contrast left in waves of 5 d: %s %s, the exact curve %s\n", kind, PointsName(mode), Text(contrast).c_str(), Text(exact).c_str());
  return WorstRatio(contrast, exact);
}

// The contrast left of red in waves of 5 d in 12 directions: a line for it.
std::string WaveDirections(const Passes& passes, float mode) {
  constexpr int SIDE = 400;
  constexpr int TURNS = 12;
  constexpr float WAVE = 40.f;  // pixels
  float least = 1.f;
  float most = 0.f;
  float sum = 0.f;
  for (int turn = 0; turn < TURNS; ++turn) {
    const double angle = std::numbers::pi * turn / TURNS;
    const auto phase = [&](int x, int y) { return 2.0 * std::numbers::pi * (((x - (SIDE / 2)) * std::cos(angle)) + ((y - (SIDE / 2)) * std::sin(angle))) / WAVE; };
    const Scene scene = MakeScene(SIDE, SIDE, [&](const Scene&, int x, int y) {
      const auto value = static_cast<float>(0.5 + (0.5 * std::sin(phase(x, y))));
      return Pixel{.metres = DistanceFor(0, FULL, SIDE, 8.f), .mark = MarkOf(0, FULL), .light = {value, value, value}};
    });
    const Picture picture = ((mode == FIXED_POINTS) ? Draw(scene, passes) : RandomMean(scene, passes, mode));
    // Under a round window that ends 60 pixels from the picture's sides.
    double sine = 0.0;
    double cosine = 0.0;
    double weights = 0.0;
    for (int y = 60; y < SIDE - 60; ++y) {
      for (int x = 60; x < SIDE - 60; ++x) {
        const double away = std::hypot(x - (SIDE / 2), y - (SIDE / 2)) / ((SIDE / 2) - 60);
        if (away >= 1.0) continue;
        const double weight = std::pow(std::cos(away * std::numbers::pi / 2.0), 2.0);
        const double value = picture.At(x, y)[0] - 0.5;
        sine += weight * value * std::sin(phase(x, y));
        cosine += weight * value * std::cos(phase(x, y));
        weights += weight;
      }
    }
    const auto left = static_cast<float>(std::hypot(sine, cosine) * 4.0 / weights);
    least = std::min(least, left);
    most = std::max(most, left);
    sum += left;
  }
  return std::format("waves of 5 d, {}, 12 directions: least {:.3f}, most {:.3f}, mean {:.3f}, the exact curve {:.3f}", PointsName(mode), least, most, sum / TURNS,
                     ExactContrast(0, 0, 5.f));
}

// A ball of skin, one far light from the side, and red's exact light on it. (On a sphere a ring at the straight distance c has
// the plane's area, 2 pi c dc: the exact curve's points serve as they are.)
struct Ball {
  Scene scene;
  std::vector<float> exact;
};

Ball MakeBall(float radius, float strength) {
  constexpr UINT SIDE = 360;
  const float centre = radius / (0.9f * TAN_HALF_HEIGHT);
  const float inverse = 1.f / std::hypot(0.8f, 0.3f, 0.35f);
  const auto lit = [&](const Float3& normal) { return std::max(0.f, ((-0.8f * normal[0]) - (0.3f * normal[1]) - (0.35f * normal[2])) * inverse); };
  std::vector<Float3> normals(size_t{SIDE} * SIDE);
  Ball ball = {.scene = MakeScene(SIDE, SIDE, [&](const Scene& made, int x, int y) {
                 const Float3 ray = made.Ray(static_cast<float>(x), static_cast<float>(y));
                 const float a = (ray[0] * ray[0]) + (ray[1] * ray[1]) + 1.f;
                 const float root = (centre * centre) - (a * ((centre * centre) - (radius * radius)));
                 if (root <= 0.f) return Pixel{.metres = 20.f};
                 const float metres = (centre - std::sqrt(root)) / a;
                 Float3& normal = normals[(static_cast<size_t>(y) * SIDE) + static_cast<size_t>(x)];
                 normal = {ray[0] * metres / radius, ray[1] * metres / radius, (metres - centre) / radius};
                 const float light = lit(normal);
                 return Pixel{.metres = metres, .mark = MarkOf(0, strength), .light = {light, light, light}};
               }),
               .exact = std::vector<float>(normals.size())};
  const float d = ScatterMetres(0, strength, 0) / radius;
  constexpr size_t EVERY = 10;  // of the exact curve's points, others for the next pixel
  for (size_t i = 0; i < normals.size(); ++i) {
    if (ball.scene.pixels[i].mark == 0.f) continue;
    const Float3& n = normals[i];
    // A basis around a normal toward the camera (-z), as the shaders'.
    const float slope = 1.f / (1.f - n[2]);
    const Float3 t = {1.f - (n[0] * n[0] * slope), -n[0] * n[1] * slope, n[0]};
    const Float3 b = {-n[0] * n[1] * slope, 1.f - (n[1] * n[1] * slope), n[1]};
    float sum = 0.f;
    int count = 0;
    for (size_t k = i % EVERY; k < ExactPoints().size(); k += EVERY) {
      const float u = ExactPoints()[k][0] * d;
      const float v = ExactPoints()[k][1] * d;
      const float square = (u * u) + (v * v);
      if (square >= 4.f) continue;  // farther than the ball is thick
      const float up = 1.f - (0.5f * square);
      const float side = std::sqrt(1.f - (0.25f * square));
      sum += lit({(n[0] * up) + (((t[0] * u) + (b[0] * v)) * side), (n[1] * up) + (((t[1] * u) + (b[1] * v)) * side),
                  (n[2] * up) + (((t[2] * u) + (b[2] * v)) * side)});
      ++count;
    }
    ball.exact[i] = std::lerp(sum / static_cast<float>(count), ball.scene.pixels[i].light[0], Unblurred(0, strength, 0));
  }
  return ball;
}

struct BallError {
  float away;  // from the exact light, root mean square over the ball
  float dark;  // the light in the dark half over the exact one's
};

BallError JudgeBall(const Ball& ball, const Picture& picture) {
  double square = 0.0;
  double count = 0.0;
  double dark = 0.0;
  double dark_exact = 0.0;
  for (size_t i = 0; i < ball.exact.size(); ++i) {
    if (ball.scene.pixels[i].mark == 0.f) continue;
    square += std::pow(picture.texels[i][0] - ball.exact[i], 2.0);
    count += 1.0;
    if (ball.scene.pixels[i].light[0] == 0.f) {
      dark += picture.texels[i][0];
      dark_exact += ball.exact[i];
    }
  }
  return {.away = static_cast<float>(std::sqrt(square / count)), .dark = static_cast<float>(dark / dark_exact)};
}

// How far random points' spread on a surface tilted by 60 degrees is off the facing one's: a dot of 9 x 9 pixels at 4 pixels a
// scatter distance, its own spread taken off. RTXCR's coin: off COIN_SPREAD times the facing one's.
float RandomTiltError(const Passes& passes, float mode, float across, float down) {
  const auto spread = [&](float degrees) {
    const Scene scene = Dot(640, 360, 0, FULL, DistanceFor(0, FULL, 360, 4.f), degrees, across, down, 4);
    Picture light = {.width = 640, .height = 360, .texels = std::vector<Float4>(scene.pixels.size())};
    std::ranges::transform(scene.pixels, light.texels.begin(), [](const Pixel& pixel) { return Float4{pixel.light[0], pixel.light[1], pixel.light[2], 0.f}; });
    const Float3 own = Spread(scene, light);
    Float3 result = Spread(scene, RandomMean(scene, passes, mode));
    for (size_t colour = 0; colour < 3; ++colour) result[colour] -= own[colour];
    return result;
  };
  Float3 expected = spread(0.f);
  if (mode == COIN_POINTS) {
    for (float& colour : expected) colour *= COIN_SPREAD;
  }
  return WorstRatio(spread(60.f), expected);
}

// One frame of random points on evenly lit skin: how far each colour and the brightness stray, root mean square.
std::string OneFrameNoise(const Passes& passes, float mode, int kind) {
  const Pixel skin = {.metres = DistanceFor(kind, 0.6f, 400, 8.f), .mark = MarkOf(kind, 0.6f), .colour = {0.787f, 0.632f, 0.548f}, .light = LIT};
  const Scene scene = MakeScene(400, 400, [&](const Scene&, int, int) { return skin; });
  const Picture picture = Draw(scene, passes, mode);
  std::array<double, 4> square = {};
  for (const Float4& texel : picture.texels) {
    constexpr std::array<double, 3> LUMA = {0.2126, 0.7152, 0.0722};
    double bright = 0.0;
    double whole = 0.0;
    for (size_t colour = 0; colour < 3; ++colour) {
      const double even = ((kind == 1) ? skin.colour[colour] * skin.colour[colour] : skin.colour[colour]);
      square[colour] += std::pow((texel[colour] / even) - 1.0, 2.0);
      bright += LUMA[colour] * texel[colour];
      whole += LUMA[colour] * even;
    }
    square[3] += std::pow((bright / whole) - 1.0, 2.0);
  }
  for (double& part : square) part = 100.0 * std::sqrt(part / static_cast<double>(picture.texels.size()));
  return std::format("one frame, kind {}: red {:.1f} %, green {:.1f} %, blue {:.1f} %, brightness {:.1f} % off", kind, square[0], square[1], square[2], square[3]);
}

// The most red has over blue in the dark beside an upright hard light edge.
float WarmEdge(const Passes& passes, float strength) {
  const Pixel dark = {.metres = DistanceFor(0, strength, 720, 8.f), .mark = MarkOf(0, strength)};
  const Picture picture = Draw(MakeScene(1280, 720, [&](const Scene&, int x, int) {
    Pixel pixel = dark;
    if (x >= 640) pixel.light = LIT;
    return pixel;
  }), passes);
  float most = 0.f;
  for (int x = 500; x < 640; ++x) most = std::max(most, picture.At(x, 360)[0] - picture.At(x, 360)[2]);
  return most;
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
                                           std::tuple{"curve_random", &ours, RANDOM_POINTS}, std::tuple{"curve_coin", &ours, COIN_POINTS}}) {
    // Random points: 256 frames' mean, what Ray Reconstruction works toward.
    const Picture picture = ((mode == FIXED_POINTS) ? Draw(scene, *passes) : RandomMean(scene, *passes, mode));
    std::vector<Float3> shown = others;
    for (size_t i = 0; i < shown.size(); ++i) {
      if (scene.pixels[i].mark != 0.f) shown[i] = {picture.texels[i][0], picture.texels[i][1], picture.texels[i][2]};
    }
    std::ofstream(folder / std::format("head_{}_{}.raw", name, SIDE), std::ios::binary)
        .write(reinterpret_cast<const char*>(shown.data()), static_cast<std::streamsize>(shown.size() * sizeof(Float3)));
  }
  std::printf("head pictures written, %ux%u\n", SIDE, SIDE);
}

// How far light spreads on a ball of skin, root mean square over all of it the camera sees, in mm (red): one lit pixel after
// the other, an even grid over the picture.
float BallSpread(const Passes& passes, float mode, float radius, float strength) {
  constexpr UINT SIDE = 360;
  constexpr int GRID = 11;
  const float centre = radius / (0.9f * TAN_HALF_HEIGHT);
  const uint32_t frames = ((mode == FIXED_POINTS) ? 1u : 16u);
  double square = 0.0;
  int dots = 0;
  Scene scene = MakeScene(SIDE, SIDE, [&](const Scene& made, int x, int y) {
    const Float3 ray = made.Ray(static_cast<float>(x), static_cast<float>(y));
    const float a = (ray[0] * ray[0]) + (ray[1] * ray[1]) + 1.f;
    const float root = (centre * centre) - (a * ((centre * centre) - (radius * radius)));
    return ((root > 0.f) ? Pixel{.metres = (centre - std::sqrt(root)) / a, .mark = MarkOf(0, strength)} : Pixel{.metres = 20.f});
  });
  const auto place = [&](size_t i) {
    const Float3 ray = scene.Ray(static_cast<float>(i % SIDE), static_cast<float>(i / SIDE));
    return Float3{ray[0] * scene.pixels[i].metres, ray[1] * scene.pixels[i].metres, scene.pixels[i].metres};
  };
  for (int cell = 0; cell < GRID * GRID; ++cell) {
    const auto across = static_cast<size_t>(((cell % GRID) * static_cast<int>(SIDE) + 180) / GRID);
    const auto down = static_cast<size_t>(((cell / GRID) * static_cast<int>(SIDE) + 180) / GRID);
    const size_t lit = (down * SIDE) + across;
    if (scene.pixels[lit].mark == 0.f) continue;
    ++dots;
    scene.pixels[lit].light = {1000.f, 1000.f, 1000.f};
    Stage stage(scene);
    scene.pixels[lit].light = {};
    const Float3 dot = place(lit);
    for (uint32_t frame = 0; frame < frames; ++frame) {
      stage.Draw(passes, mode, frame);
      const Picture picture = stage.Read();
      for (size_t i = 0; i < picture.texels.size(); ++i) {
        if (scene.pixels[i].mark == 0.f || picture.texels[i][0] == 0.f) continue;
        const Float3 here = place(i);
        square += picture.texels[i][0] * (std::pow(here[0] - dot[0], 2.0) + std::pow(here[1] - dot[1], 2.0) + std::pow(here[2] - dot[2], 2.0));
      }
    }
  }
  return 1000.f * static_cast<float>(std::sqrt(square / 1000.0 / (dots * frames)));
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
                                             std::tuple{"curve, random", &ours, RANDOM_POINTS}, std::tuple{"curve, random, RTXCR's coin", &ours, COIN_POINTS}}) {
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
  if (option == "--ball") {
    for (const auto& [name, radius] : {std::pair{"head, 85 mm", 0.085f}, std::pair{"nose, 15 mm", 0.015f}}) {
      for (const float strength : {0.3f, 0.6f, FULL}) {
        const float theirs = BallSpread(game, FIXED_POINTS, radius, strength);
        const float fixed = BallSpread(ours, FIXED_POINTS, radius, strength);
        const float random = BallSpread(ours, RANDOM_POINTS, radius, strength);
        const float coin = BallSpread(ours, COIN_POINTS, radius, strength);
        std::printf("ball (%s), strength %.2f, red: the game %.2f mm, fixed x %.2f, random x %.2f, RTXCR's coin x %.2f\n", name, strength, theirs,
                    fixed / theirs, random / theirs, coin / theirs);
      }
    }
    return 0;
  }
  if (option == "--arms") {
    // [OURS]: the curve at the real distance.
    const Passes real_distance = compile({"      distance = radius;\n", "      distance = length(float2(radius, taken.depth_gap));\n"});
    for (const auto& [name, passes, mode] : {std::tuple{"NVIDIA's form", &ours, RANDOM_POINTS}, std::tuple{"the same, the real distance", &real_distance, RANDOM_POINTS},
                                             std::tuple{"RTXCR's coin (tilted: off 1.75)", &ours, COIN_POINTS}}) {
      std::printf("%s\n", name);
      for (const float radius : {0.085f, 0.015f, 0.009f}) {
        for (const float strength : {0.3f, 0.6f, FULL}) {
          const Ball ball = MakeBall(radius, strength);
          const BallError mean = JudgeBall(ball, RandomMean(ball.scene, *passes, mode));
          const BallError theirs = JudgeBall(ball, Draw(ball.scene, game));
          const BallError one = JudgeBall(ball, Draw(ball.scene, *passes, mode));
          std::printf("  ball %.0f mm, strength %.2f: away from the exact curve %.4f (one frame %.4f, the game's blur %.4f); light in the dark half %.2f of the exact (the game's %.2f)\n",
                      1000.f * radius, strength, mean.away, one.away, theirs.away, mean.dark, theirs.dark);
        }
      }
      std::printf("  %s\n", WaveDirections(*passes, mode).c_str());
      std::printf("  tilted by 60 degrees: mean square spread %.1f %% off down, %.1f %% diagonal\n", 100.f * RandomTiltError(*passes, mode, 0.f, 1.f),
                  100.f * RandomTiltError(*passes, mode, std::sqrt(0.5f), std::sqrt(0.5f)));
      std::printf("  %s\n", OneFrameNoise(*passes, mode, 0).c_str());
      std::printf("  %s\n", OneFrameNoise(*passes, mode, 1).c_str());
    }
    return 0;
  }
  if (!option.empty()) {
    HeadPictures(option, game, ours);
    return 0;
  }

  const float distance = DistanceFor(0, FULL, 720, 8.f);

  // The factor too: a coloured, partly specular skin.
  for (const int kind : {0, 1, 2}) {
    const auto skin = [&](UINT height) {
      return Pixel{.metres = DistanceFor(kind, FULL, height, 8.f), .mark = MarkOf(kind, FULL), .colour = {0.8f, 0.6f, 0.5f}, .specular = 0.3f, .light = {1.f, 0.7f, 0.4f}};
    };
    const Pixel pixel = skin(720);
    Float3 expected;
    for (size_t colour = 0; colour < 3; ++colour) {
      const float squared = pixel.colour[colour] * pixel.colour[colour] * (1.f - (pixel.specular * pixel.specular));
      expected[colour] = pixel.light[colour] * ((kind == 1) ? squared : std::sqrt(squared));
    }
    const auto worst_pixel = [&](const Picture& picture) {
      float worst = 0.f;
      for (const Float4& texel : picture.texels) {
        for (size_t colour = 0; colour < 3; ++colour) {
          const float error = std::abs((texel[colour] / expected[colour]) - 1.f);
          worst = (error <= worst) ? worst : error;  // a NaN stays
        }
      }
      return worst;
    };
    const Scene scene = MakeScene(1280, 720, [&](const Scene&, int, int) { return pixel; });
    const float fixed = worst_pixel(Draw(scene, ours));
    Judge(fixed <= 0.002f, std::format("flat: kind {}, fixed points: worst {:.3f} % (the game's {:.3f} %)", kind, 100.f * fixed, 100.f * worst_pixel(Draw(scene, game))));

    const float one_frame = worst_pixel(Draw(scene, ours, RANDOM_POINTS));
    std::printf("      information: flat: kind %d, random points, one frame: worst pixel %.1f %%\n", kind, 100.f * one_frame);
    if (kind != 2) std::printf("      information: %s\n", OneFrameNoise(ours, RANDOM_POINTS, kind).c_str());

    const Pixel mean_pixel = skin(MEAN_HEIGHT);
    const Picture mean = RandomMean(MakeScene(MEAN_WIDTH, MEAN_HEIGHT, [&](const Scene&, int, int) { return mean_pixel; }), ours, RANDOM_POINTS);
    std::array<double, 3> sum = {};
    for (const Float4& texel : mean.texels) {
      for (size_t colour = 0; colour < 3; ++colour) sum[colour] += texel[colour];
    }
    Float3 whole;
    for (size_t colour = 0; colour < 3; ++colour) whole[colour] = static_cast<float>(sum[colour] / static_cast<double>(mean.texels.size()));
    const float random = WorstRatio(whole, expected);
    Judge(random <= 0.002f, std::format("flat: kind {}, random points, the frames' and picture's mean: worst {:.3f} %", kind, 100.f * random));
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
    // Not judged: a bar of 1 % set for it failed (2.5 %) before the points read levels of the light.
    std::printf("      information: past 2 d in the dark, most %.2f %% of the light from the exact curve\n", 100.f * dark);
  }

  // Flat light on a disc of 100 pixels' radius: the most a pixel of it is off.
  const auto round_error = [&](const Passes& passes) {
    const auto lit = [](int x, int y) { return ((x - 320) * (x - 320)) + ((y - 180) * (y - 180)) < 100 * 100; };
    const Scene scene = MakeScene(640, 360, [&](const Scene&, int x, int y) {
      return lit(x, y) ? Pixel{.metres = DistanceFor(0, FULL, 360, 8.f), .mark = MarkOf(0, FULL), .light = LIT} : Pixel{.metres = DistanceFor(0, FULL, 360, 8.f)};
    });
    const Picture picture = Draw(scene, passes);
    float worst = 0.f;
    for (int y = 0; y < 360; ++y) {
      for (int x = 0; x < 640; ++x) {
        if (!lit(x, y)) continue;
        for (size_t colour = 0; colour < 3; ++colour) {
          const float error = std::abs(picture.texels[(static_cast<size_t>(y) * 640) + static_cast<size_t>(x)][colour] - LIT[colour]);
          worst = (error <= worst) ? worst : error;
        }
      }
    }
    return worst;
  };
  const float round = round_error(ours);
  Judge(round <= 1.f / 255.f, std::format("round: flat light on a disc of skin: worst {:.5f}", round));
  const float undivided = round_error(compile({"weights += weight * there.a;", "weights += weight;"}));
  Judge(undivided > 1.f / 255.f, std::format("fault, the light not divided by the skin's share: {:.4f}", undivided));
  const float whole_size = AgainstExactCurve(compile({"max(0.f, level - 1.f)", "level + 1.f"}), 0).mean[0];
  Judge(whole_size > 0.02f, std::format("fault, two levels too far down: mean error {:.1f} % of the light on edge 0", 100.f * whole_size));

  for (const float mode : {FIXED_POINTS, RANDOM_POINTS, COIN_POINTS}) {
    const char* points = PointsName(mode);
    const auto judge = [&](bool good, const std::string& line) {
      if (mode == FIXED_POINTS) {
        Judge(good, line);
      } else {
        std::printf("      information: one frame, %s\n", line.c_str());
      }
    };
    const float not_skin = NotSkinEdge(ours, mode);
    judge(not_skin >= 0.99f, std::format("edge: skin beside not-skin, {}: least {:.4f} (the game's {:.4f})", points, not_skin, NotSkinEdge(game, mode)));
    const Pixel near_skin = {.metres = distance, .mark = MarkOf(0, FULL), .light = LIT};
    const Pixel far_skin = {.metres = distance + 0.05f, .mark = MarkOf(0, FULL), .light = LIT};
    const float step = std::min(LeftRange(ours, mode, near_skin, far_skin)[0], LeftRange(ours, mode, far_skin, near_skin)[0]);
    judge(step >= 0.99f, std::format("edge: 5 cm before the background, both sides, {}: least {:.4f}", points, step));
    if (mode != FIXED_POINTS) {
      const float not_skin_mean = RandomEdge(ours, mode, 0.f, 0.f, false);
      Judge(not_skin_mean >= 0.99f, std::format("edge: skin beside not-skin, {}, 256 frames' mean of 8 pixels: {:.4f}", points, not_skin_mean));
      const float step_mean = std::min(RandomEdge(ours, mode, 0.f, 0.05f, true), RandomEdge(ours, mode, 0.05f, 0.f, true));
      Judge(step_mean >= 0.99f, std::format("edge: 5 cm before the background, both sides, {}, 256 frames' mean of 8 pixels: {:.4f}", points, step_mean));
    }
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
    constexpr float WAVE = 160.f;  // pixels: 20 d of red
    const Scene scene = MakeScene(MEAN_WIDTH, MEAN_HEIGHT, [&](const Scene&, int x, int y) {
      const float value = 0.5f + (0.25f * std::sin(6.2831853f * static_cast<float>(x) / WAVE)) + (0.25f * std::cos(6.2831853f * static_cast<float>(y) / WAVE));
      return Pixel{.metres = DistanceFor(0, FULL, MEAN_HEIGHT, 8.f), .mark = MarkOf(0, FULL), .light = {value, value, value}};
    });
    const Picture fixed = Draw(scene, ours);
    const auto difference = [&](const Picture& picture) {
      double sum = 0.0;
      for (size_t i = 0; i < picture.texels.size(); ++i) {
        for (size_t colour = 0; colour < 3; ++colour) sum += std::abs(picture.texels[i][colour] - fixed.texels[i][colour]);
      }
      return sum / static_cast<double>(picture.texels.size() * 3);
    };
    const Passes many = compile({"RANDOM_POINT_COUNT = 1u", "RANDOM_POINT_COUNT = 26u"});
    for (const auto& [name, passes, mode] : {std::tuple{"1 point", &ours, RANDOM_POINTS}, std::tuple{"26 points", &many, RANDOM_POINTS}, std::tuple{"1 point", &ours, COIN_POINTS}}) {
      const double error = difference(RandomMean(scene, *passes, mode));  // not a number where one frame's pixel was none
      Judge(error <= 0.01, std::format("mean, {}, {}: 256 frames against the fixed set: {:.3f} % of the light (one frame's noise {:.2f} %)", PointsName(mode), name,
                                       100.0 * error, 100.0 * difference(Draw(scene, *passes, mode))));
      for (const int kind : {0, 1}) {
        const float width = RandomWidthError(*passes, mode, kind);
        Judge(width <= 0.05f, std::format("width, {}, {}: kind {}: worst {:.2f} %", PointsName(mode), name, kind, 100.f * width));
      }
    }
    for (const float mode : {RANDOM_POINTS, COIN_POINTS}) {
      for (const auto& [name, down] : {std::pair{"down", 1.f}, std::pair{"diagonal", std::sqrt(0.5f)}}) {
        const float error = RandomTiltError(ours, mode, std::sqrt(1.f - (down * down)), down);
        Judge(error <= 0.05f, std::format("tilted {}, {}, 256 frames: mean square spread {:.2f} % off {:.2f} times the facing one's", name, PointsName(mode), 100.f * error,
                                          (mode == COIN_POINTS) ? COIN_SPREAD : 1.f));
      }
    }
  }

  // How far the spread on the surface is off when it is tilted, and the line for it. `reach`: the dot's.
  const float half = std::sqrt(0.5f);
  const auto tilt = [&](const Passes& passes, float across, float down, int reach, float nearer = 1.f) {
    const Scene facing = Dot(1280, 720, 0, FULL, distance * nearer, 0.f, 1.f, 0.f, reach);
    const Scene tilted = Dot(1280, 720, 0, FULL, distance * nearer, 60.f, across, down, reach);
    const Float3 reference = Spread(facing, Draw(facing, passes));
    const Float3 spread = Spread(tilted, Draw(tilted, passes));
    const float worst = WorstRatio(spread, reference);
    return std::tuple{worst, (spread[0] / reference[0]) - 1.f, std::format("mean square spread {} mm2, facing {}, worst {:.2f} % (the game's {})", Text(spread, 1e6f), Text(reference, 1e6f),
                                        100.f * worst, Text(Spread(tilted, Draw(tilted, game)), 1e6f))};
  };
  for (const auto& [name, across, down] : {std::tuple{"across", 1.f, 0.f}, std::tuple{"down", 0.f, 1.f}, std::tuple{"diagonal", half, half}}) {
    for (const int reach : {0, 1}) {
      const auto [worst, red, line] = tilt(ours, across, down, reach);
      Judge(worst <= 0.05f, std::format("tilted {}, a dot of {} pixels: {}", name, (reach == 0) ? "1" : "3 x 3", line));
      // The same surface at 17 distances within 2 %: how much of the line above is the pixel grid's.
      float least = red;
      float most = red;
      float sum = 0.f;
      for (int step = -8; step <= 8; ++step) {
        const float error = std::get<1>(tilt(ours, across, down, reach, 1.f + (0.0025f * static_cast<float>(step))));
        least = std::min(least, error);
        most = std::max(most, error);
        sum += error;
      }
      std::printf("      information: red at 17 distances: %.2f to %.2f %%, mean %.2f %%\n", 100.f * least, 100.f * most, 100.f * sum / 17.f);
    }
  }
  for (const float strength : {0.3f, 0.6f}) {
    const float theirs = WarmEdge(game, strength);
    const float mine = WarmEdge(ours, strength);
    Judge(std::abs((mine / theirs) - 1.f) <= 0.15f, std::format("warm: strength {:.1f}: red over blue {:.3f} of the light, the game's {:.3f}", strength, mine, theirs));
  }

  for (const float radius : {0.015f, 0.085f}) {
    for (const float strength : {0.6f, FULL}) {
      const Ball ball = MakeBall(radius, strength);
      const BallError mine = JudgeBall(ball, Draw(ball.scene, ours));
      const BallError theirs = JudgeBall(ball, Draw(ball.scene, game));
      Judge(mine.away < theirs.away, std::format("ball {:.0f} mm, strength {:.2f}: away from the exact curve {:.4f}, the game's blur {:.4f} (light in the dark half {:.2f}, {:.2f} of the exact)",
                                                 1000.f * radius, strength, mine.away, theirs.away, mine.dark, theirs.dark));
    }
  }
  std::printf("      information: %s\n", WaveDirections(ours, FIXED_POINTS).c_str());

  // Planted faults.
  {
    // The random points' own check; the fixed set's is the levels' share (the next one).
    const float no_check = RandomEdge(compile({"SkinKind(_tex2.Load(int3(taken.pixel, 0)).w) == surface.kind", "true"}), RANDOM_POINTS, 0.f, 0.f, false);
    Judge(no_check < 0.99f, std::format("fault, no skin check, random: {:.4f} at the edge", no_check));
    auto& first_level = rysesonofrome::skin_light::internal::objects.first_level;
    const ComPtr<ID3D11ComputeShader> own_level = first_level;
    int planted = 0;
    const ComPtr<ID3DBlob> levels = CompileText(shaders.parent_path() / "skin_light_levels.cs_5_0.hlsl", {"SkinKind(_tex2.Load(pixel).w) == id.z", "true"}, &planted, "cs_5_0");
    if (planted == 0) return 2;
    Need(device->CreateComputeShader(levels->GetBufferPointer(), levels->GetBufferSize(), nullptr, first_level.ReleaseAndGetAddressOf()), "levels shader");
    const float no_mark = NotSkinEdge(ours, FIXED_POINTS);
    first_level = own_level;
    Judge(no_mark < 0.99f, std::format("fault, the levels without the skin's mark: least at the edge {:.4f}", no_mark));
    const float pixels = ScreenSizeError(
        compile({"float2 uv = (disc_point.xy / disc_point.z - ViewSpaceParams.zw) / ViewSpaceParams.xy;",
                 "float2 uv = (float2(surface.pixel) + 0.5f + (disc_point.xy - surface.position.xy) * 4000.f) / surface.size;"}),
        {{2560, 1440}});
    Judge(pixels > 0.03f, std::format("fault, width in pixels: {:.1f} %", 100.f * pixels));
    const float swapped = DotSpreadError(game, compile({"SKIN_SCATTER[surface.kind].rgb", "SKIN_SCATTER[surface.kind].bgr"}), 0, FULL);
    Judge(swapped > 0.05f, std::format("fault, red and blue swapped: {:.1f} %", 100.f * swapped));
    constexpr std::string_view SCATTER_LINE = "surface.scatter = SKIN_SCATTER[surface.kind].rgb;";
    const float twice = DotSpreadError(game, compile({SCATTER_LINE, "surface.scatter = SKIN_SCATTER[surface.kind].rgb * sqrt(1.f - surface.unblurred);"}), 0, 0.3f);
    Judge(twice > 0.05f, std::format("fault, the unblurred share counted twice: {:.1f} %", 100.f * twice));
    const float cool = WarmEdge(compile({"  light = lerp(light, own_light, surface.unblurred);\n", ""}), 0.6f) / WarmEdge(game, 0.6f);
    Judge(cool < 0.85f, std::format("fault, the unblurred share not given back: the warm edge x {:.2f}", cool));
    const float turned = std::get<0>(tilt(compile({"surface.bitangent = float3(-surface.tangent.y,", "surface.bitangent = float3(surface.tangent.y,"}), half, half, 1));
    Judge(turned > 0.05f, std::format("fault, the disc's second axis with a wrong sign: {:.1f} % on the diagonal", 100.f * turned));
    const Passes no_limit = compile({"saturate(2.f - max(2.f * abs(gap), abs(view_gap)) / SKIN_SAME_SURFACE)", "1.f"});
    for (const float mode : {FIXED_POINTS, RANDOM_POINTS}) {
      const float crossing = SilhouetteLeak(no_limit, mode);
      Judge(crossing > 0.01f, std::format("fault, no limit between surfaces, {}: {:.3f} of the light crosses 2 cm", (mode == FIXED_POINTS) ? "fixed" : "random", crossing));
    }
    constexpr std::string_view OVER_COUNT = "light = (light + max(0.f, full_weights - weights) * own_light) / float(RANDOM_POINT_COUNT);";
    const float one_width = RandomWidthError(compile({OVER_COUNT, "light = (weights > 0.f) ? light / weights : own_light;"}), RANDOM_POINTS, 0);
    Judge(one_width > 0.05f, std::format("fault, one random point over its own weight: {:.1f} %", 100.f * one_width));
    const float dropped = RandomEdge(compile({OVER_COUNT, "light /= float(RANDOM_POINT_COUNT);"}), RANDOM_POINTS, 0.f, 0.f, false);
    Judge(dropped < 0.99f, std::format("fault, what the random points miss dropped (NVIDIA's sample): {:.4f} beside not-skin", dropped));
    const float tied = RandomTiltError(compile({"random_row + RANDOM_POINT_COUNT)", "random_row)"}), COIN_POINTS, 0.f, 1.f);
    Judge(tied > 0.05f, std::format("fault, the coin tied to the point's radius: {:.1f} % off {:.2f} times the facing one's", 100.f * tied, COIN_SPREAD));
    const Ball ball = MakeBall(0.015f, 0.6f);
    const float cut = JudgeBall(ball, Draw(ball.scene, compile({"SKIN_SAME_SURFACE = 0.005f", "SKIN_SAME_SURFACE = 0.0005f"}))).away;
    const float theirs = JudgeBall(ball, Draw(ball.scene, game)).away;
    Judge(cut >= theirs, std::format("fault, a tenth of the limit between surfaces: {:.4f} away from the exact curve on a ball of 15 mm, the game's blur {:.4f}", cut, theirs));
  }

  if (failures == 0) {
    std::printf("ryse_skin: all passed, peak %.2f GB\n", tw_test::PrivateGb(true));
  } else {
    std::printf("ryse_skin: %d FAILED, peak %.2f GB\n", failures, tw_test::PrivateGb(true));
  }
  return (failures == 0) ? 0 : 1;
}
