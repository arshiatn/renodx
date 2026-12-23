// Warhammer III's depth of field without noise (twwarhammer3/depth_of_field.hpp, dof00, dofbg00, dof_any, disc_table) on the card.
// tests.exe <game's csos> <ours> <planted faults' folder> {<fault> <bar that must catch it>}... [picture <raw> <width> <height> <out>]
// Every dispatch of ours goes through the add-on's own OnDispatch / OnDispatched. The picture: 1024 x 576 RGBA16F, dark ground, a
// quarter of leaves (every pixel another value), a bright sky with 2 px poles before it, 60 sparks of 20 to 2000 on the ground.
// B1 right sum: ours = reference.cs_5_0.hlsl (every texel of the disc's rows added, no table) within 0.1 % of (local light + 0.01) at
//    every pixel (one over it, and every 997th, is judged against the same sum in 64 bits, ExactMean): both shaders, the whole picture and a corner of 683 x 384, slider 0.5 / 1 / 2, the interface's blur on half the picture.
// B2 the game's disc: ours against the mean of 1024 frames of the game's own bytes, |ours - mean| / (mean + 0.02), rms on the leaves:
//    foreground at most 3 % at 0.3 px, 7 % at 1, 4 % from 1.5, 2 % from 8; background (coverage at least 0.2) 3, 8, 6, 3 %; the mean of
//    all pixels at least 24 px from the border within 0.3 %. 0.6 px is a report.
// B3 still: another g_blur_timer changes no bit. B4 off: blur 0 everywhere = the game's bits, and the table's dispatch has 0 groups.
// B5 state: all of the compute stage (and the other stages' first slots) after OnDispatched = before OnDispatch; no debug layer message.
// B6 nothing from outside: 1440 rows at 0.6 (864.00006 in floats): what lies below row 864 changes no pixel above it.
// B7 refused inputs: without the interface's blur size, or with another picture format, the game's shader stays and t3 is not touched.
// COST: a report, not a bar.
#include <windows.h>
#include <d3d11_1.h>
#include <d3d11sdklayers.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "../../src/games/twwarhammer3/depth_of_field.hpp"
#include "../../src/games/twwarhammer3/shared.h"

extern "C" __declspec(dllexport) const char* const NAME = "Warhammer III depth of field test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT WIDTH = 1024;
constexpr UINT HEIGHT = 576;
constexpr float SENTINEL = -7.f;
constexpr float KERNEL = 26.f;  // cb0.x
constexpr UINT INJECTION_SLOT = 10;
constexpr std::array<float, 12> RADII = {0.3f, 0.6f, 1.f, 1.5f, 2.f, 3.f, 3.9f, 4.f, 6.f, 8.f, 11.f, 22.f};

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<ID3D11DeviceContext1> context1;
int failures = 0;

using Pixels = std::vector<std::array<float, 4>>;

void Judge(bool pass, const std::string& line) {
  if (!pass) ++failures;
  std::printf("%s %s\n", (pass ? "PASS" : "FAIL"), line.c_str());
}

void Require(bool made, const char* what) {
  if (made) return;
  std::printf("FAIL setup: %s\n", what);
  std::exit(2);
}

std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  Require(!bytes.empty(), path.c_str());
  return bytes;
}

ComPtr<ID3D11ComputeShader> Shader(const std::string& path) {
  const auto code = ReadFile(path);
  ComPtr<ID3D11ComputeShader> shader;
  Require(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader)), path.c_str());
  return shader;
}

uint16_t ToHalf(float value) {
  if (!(value > 0.f)) return 0;
  int exponent = 0;
  const float mantissa = std::frexp(value, &exponent);  // 0.5 to 1
  const int biased = exponent + 14;
  if (biased <= 0) return static_cast<uint16_t>(std::lrint(value * 16777216.f));
  return static_cast<uint16_t>(std::min(((biased - 1) << 10) + static_cast<int>(std::lrint(mantissa * 2048.f)), 0x7bff));
}

double FromHalf(uint16_t half) {
  const int exponent = (half >> 10) & 31;
  return (exponent == 0) ? std::ldexp(static_cast<double>(half & 1023), -24) : std::ldexp(static_cast<double>((half & 1023) + 1024), exponent - 25);
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

Texture MakeTexture(UINT width, UINT height, DXGI_FORMAT format, const void* data, UINT pitch) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width,
                                     .Height = height,
                                     .MipLevels = 1,
                                     .ArraySize = 1,
                                     .Format = format,
                                     .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE | (data == nullptr ? D3D11_BIND_UNORDERED_ACCESS : 0u)};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  Texture result;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr ? &initial : nullptr), &result.texture)), "texture");
  device->CreateShaderResourceView(result.texture.Get(), nullptr, &result.srv);
  if (data == nullptr) device->CreateUnorderedAccessView(result.texture.Get(), nullptr, &result.uav);
  return result;
}

Texture Picture(const Pixels& pixels, UINT width, UINT height) {
  std::vector<uint16_t> halves(pixels.size() * 4);
  for (size_t i = 0; i < halves.size(); ++i) halves[i] = ToHalf(pixels[i / 4][i % 4]);
  return MakeTexture(width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, halves.data(), width * 8);
}

ComPtr<ID3D11Buffer> Constants(const void* data, size_t size) {
  std::vector<uint8_t> bytes((size + 15) & ~size_t{15});
  std::memcpy(bytes.data(), data, size);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = bytes.data()};
  ComPtr<ID3D11Buffer> buffer;
  Require(SUCCEEDED(device->CreateBuffer(&desc, &initial, &buffer)), "constants");
  return buffer;
}

// What one blur reads, as the game binds it.
struct Inputs {
  const Texture* picture = nullptr;
  UINT width = WIDTH;
  UINT height = HEIGHT;
  Texture blur;      // R16F
  Texture override;  // RG8
  std::vector<uint16_t> blur_halves;
  std::vector<std::array<uint8_t, 2>> override_bytes;
  ShaderInjectData injection = {};
};

// `radius_at(x, y)`: the disc's radius wanted there at slider 1; the interface's blur on the right half with `interface_blur`.
Inputs MakeInputs(const Texture& picture, UINT width, UINT height, std::array<float, 2> scale, float dof, bool interface_blur,
                  const std::function<float(UINT, UINT)>& radius_at) {
  Inputs inputs = {.picture = &picture, .width = width, .height = height};
  const float radius_of_one = 0.5f * KERNEL * 3.07692313f / static_cast<float>(width) * scale[1] * static_cast<float>(height);
  std::vector<uint16_t> blur(size_t{width} * height);
  std::vector<std::array<uint8_t, 2>> override(size_t{width} * height);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      blur[(y * width) + x] = ToHalf(radius_at(x, y) / radius_of_one);
      if (interface_blur && x >= static_cast<UINT>(static_cast<float>(width) * scale[0] * 0.5f)) override[(y * width) + x] = {77, 255};
    }
  }
  inputs.blur = MakeTexture(width, height, DXGI_FORMAT_R16_FLOAT, blur.data(), width * 2);
  inputs.override = MakeTexture(width, height, DXGI_FORMAT_R8G8_UNORM, override.data(), width * 2);
  inputs.blur_halves = std::move(blur);
  inputs.override_bytes = std::move(override);
  inputs.injection.dof = dof;
  inputs.injection.render_scale_x = scale[0];
  inputs.injection.render_scale_y = scale[1];
  return inputs;
}

ComPtr<ID3D11SamplerState> linear_clamp;
std::map<std::pair<UINT, UINT>, Texture> outputs;

const Texture& Output(UINT width, UINT height) {
  auto& output = outputs[{width, height}];
  if (!output.texture) output = MakeTexture(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT, nullptr, 0);
  return output;
}

// The game's bindings and its output cleared to SENTINEL.
void Bind(const Inputs& inputs, ID3D11ComputeShader* shader, float timer) {
  const Texture& output = Output(inputs.width, inputs.height);
  const std::array<float, 4> clear = {SENTINEL, SENTINEL, SENTINEL, SENTINEL};
  context->ClearUnorderedAccessViewFloat(output.uav.Get(), clear.data());
  const std::array<float, 4> kernel = {KERNEL, 0.f, timer, 0.f};
  const auto kernel_buffer = Constants(kernel.data(), sizeof(kernel));
  const auto injection_buffer = Constants(&inputs.injection, sizeof(inputs.injection));
  const std::array<ID3D11ShaderResourceView*, 3> views = {inputs.picture->srv.Get(), inputs.blur.srv.Get(), inputs.override.srv.Get()};
  const std::array<ID3D11SamplerState*, 3> samplers = {linear_clamp.Get(), linear_clamp.Get(), linear_clamp.Get()};
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetShaderResources(0, 3, views.data());
  context->CSSetSamplers(0, 3, samplers.data());
  context->CSSetConstantBuffers(0, 1, kernel_buffer.GetAddressOf());
  context->CSSetConstantBuffers(INJECTION_SLOT, 1, injection_buffer.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, output.uav.GetAddressOf(), nullptr);
}

void Dispatch(const Inputs& inputs) { context->Dispatch((inputs.width + 31) / 32, (inputs.height + 31) / 32, 1); }

void Unbind() {
  ID3D11UnorderedAccessView* none = nullptr;
  context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
}

bool Prepare(const Inputs& inputs) {
  twwarhammer3::depth_of_field::OnDispatch(context.Get(), std::as_bytes(std::span(&inputs.injection, 1)), INJECTION_SLOT,
                                           {inputs.injection.render_scale_x, inputs.injection.render_scale_y});
  return twwarhammer3::depth_of_field::Replaces(nullptr);
}

// One frame of ours, as mods::shader runs it: on_draw, on_replace, the replaced dispatch, on_drawn.
void RunOurs(const Inputs& inputs, ID3D11ComputeShader* shader, float timer = 0.5f) {
  Bind(inputs, shader, timer);
  Require(Prepare(inputs), "OnDispatch refused the game's inputs");
  Dispatch(inputs);
  twwarhammer3::depth_of_field::OnDispatched(context.Get());
  Unbind();
}

void RunPlain(const Inputs& inputs, ID3D11ComputeShader* shader, float timer = 0.5f) {
  Bind(inputs, shader, timer);
  Dispatch(inputs);
  Unbind();
}

template <typename T>
std::vector<T> ReadBuffer(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  Require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &staging)), "staging buffer");
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
  std::vector<T> result(desc.ByteWidth / sizeof(T));
  std::memcpy(result.data(), mapped.pData, result.size() * sizeof(T));
  context->Unmap(staging.Get(), 0);
  return result;
}

Pixels ReadOutput(UINT width, UINT height) {
  D3D11_TEXTURE2D_DESC desc = {};
  ID3D11Texture2D* output = Output(width, height).texture.Get();
  output->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "staging texture");
  context->CopyResource(staging.Get(), output);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
  Pixels result(size_t{width} * height);
  for (UINT y = 0; y < height; ++y) std::memcpy(&result[size_t{y} * width], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), width * 16);
  context->Unmap(staging.Get(), 0);
  return result;
}

size_t DifferentPixels(const Pixels& a, const Pixels& b) {
  size_t count = 0;
  for (size_t i = 0; i < a.size(); ++i) count += (std::memcmp(&a[i], &b[i], sizeof(a[i])) != 0) ? 1 : 0;
  return count;
}

bool InLeaves(UINT x, UINT y) { return x >= WIDTH / 2 && y >= HEIGHT / 2; }

// The picture; `layer`: premultiplied by a coverage with holes (1 px at random, checks of 6 px, stripes of 16 px, one half-covered and
// one empty part).
Pixels Scene(bool layer) {
  std::mt19937 random(20261223);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  Pixels pixels(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      auto& pixel = pixels[(y * WIDTH) + x];
      const bool sky = y < HEIGHT * 35 / 100;
      const bool pole = x % 37 < 2 && y > HEIGHT / 10 && y < HEIGHT * 45 / 100;
      for (size_t c = 0; c < 3; ++c) {
        const float noise = unit(random);
        pixel[c] = 0.03f + (0.1f * (0.5f + (0.5f * std::sin((static_cast<float>(x) * 0.05f) + static_cast<float>(c)) * std::cos(static_cast<float>(y) * 0.07f))));
        if (sky) pixel[c] = 2.f + (1.5f * static_cast<float>(x) / WIDTH) + (0.2f * static_cast<float>(c));
        if (InLeaves(x, y)) pixel[c] = 0.02f + (0.4f * noise * noise * noise);
        if (pole) pixel[c] = 0.03f;
      }
      pixel[3] = 1.f;
    }
  }
  for (int i = 0; i < 60; ++i) {
    const UINT x = 26 + (random() % ((WIDTH / 2) - 80));
    const UINT y = (HEIGHT / 2) + (random() % ((HEIGHT / 2) - 30));
    const float light = 20.f * std::pow(100.f, unit(random));
    for (size_t c = 0; c < 3; ++c) pixels[(y * WIDTH) + x][c] = light;
  }
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const float hole = unit(random);
      if (!layer) continue;
      const UINT part = (x / 57) % 3;
      float coverage = (part == 0) ? (hole < 0.5f ? 1.f : 0.f) : ((part == 1) ? static_cast<float>(((x / 6) + (y / 6)) % 2) : static_cast<float>((x / 16) % 2));
      if (x < 200 && y >= 60 && y < 140) coverage = 0.5f;
      if (x >= 300 && x < 420 && y >= 40 && y < 180) coverage = 0.f;
      for (size_t c = 0; c < 4; ++c) pixels[(y * WIDTH) + x][c] *= coverage;
    }
  }
  return pixels;
}

struct Ours {
  std::array<ComPtr<ID3D11ComputeShader>, 2> blurs;  // dof00, dofbg00
};

// A folder's four shaders; depth_of_field.hpp makes its two again.
Ours Load(const std::string& folder) {
  __dof_any = ReadFile(folder + "\\dof_any.cso");
  __disc_table = ReadFile(folder + "\\disc_table.cso");
  twwarhammer3::depth_of_field::internal::state.objects = {};
  return {.blurs = {Shader(folder + "\\dof00.cso"), Shader(folder + "\\dofbg00.cso")}};
}

constexpr std::array<const char*, 2> BLUR_NAMES = {"foreground", "background"};

// The disc's mean at one pixel in 64 bits, as reference.cs_5_0.hlsl in 32: rgb by coverage for `layer`, a the coverage.
std::array<double, 4> ExactMean(const Inputs& inputs, const Pixels& picture, bool layer, UINT x, UINT y) {
  const auto light_at = [&](UINT column, UINT row, size_t c) { return FromHalf(ToHalf(picture[(size_t{row} * inputs.width) + column][c])); };
  const double scale_x = inputs.injection.render_scale_x;
  const double scale_y = inputs.injection.render_scale_y;
  const size_t index = (size_t{y} * inputs.width) + x;
  const double interface_size = inputs.override_bytes[index][0] / 255.0;
  const double interface_share = inputs.override_bytes[index][1] / 255.0;
  double blur = std::max(FromHalf(inputs.blur_halves[index]) * inputs.injection.dof, interface_size);
  blur += (interface_size - blur) * interface_share;
  blur *= static_cast<double>(KERNEL) * 3.07692313 / inputs.width * scale_y;
  std::array<double, 4> mean = {light_at(x, y, 0), light_at(x, y, 1), light_at(x, y, 2), light_at(x, y, 3)};
  if (blur >= 1.0 / std::max(inputs.width, inputs.height)) {
    const double half = 0.5 * blur * inputs.height;
    const double pixels_radius = std::sqrt((half * half) + (1.0 / 3.0));
    const double texel = (pixels_radius < 4.0) ? 1.0 : 2.0;
    const double radius = pixels_radius / texel;
    const std::array<double, 2> centre = {(x + 0.5) / texel, (y + 0.5) / texel};
    const std::array<double, 2> rendered = {std::nearbyint(inputs.width * scale_x), std::nearbyint(inputs.height * scale_y)};
    // The one or two pixels whose mean a half-size texel is, along one axis.
    const auto pixels_of = [](int at, double size) {
      const double position = std::min((at * 2.0) + 1.0, size - 0.5);
      const UINT last = static_cast<UINT>(std::floor(position));
      return std::array{(position == std::floor(position) ? last - 1 : last), last};
    };
    std::array<double, 4> sum = {};
    double area = 0.0;
    for (int row = std::max(static_cast<int>(std::floor(centre[1] - radius)), 0); row < std::min(centre[1] + radius, rendered[1] / texel); ++row) {
      const double top = std::max(row - centre[1], -radius);
      const double bottom = std::min(std::min(row + 1.0, rendered[1] / texel) - centre[1], radius);
      const auto width_at = [&](double t) { return std::sqrt(std::max((radius * radius) - (t * t), 0.0)); };
      const double half_width = (width_at(top) + (4.0 * width_at(0.5 * (top + bottom))) + width_at(bottom)) / 6.0;
      const double left = std::max(centre[0] - half_width, 0.0);
      const double right = std::min(centre[0] + half_width, rendered[0] / texel);
      for (int column = static_cast<int>(std::floor(left)); column < right; ++column) {
        const double weight = (std::min(column + 1.0, right) - std::max(static_cast<double>(column), left)) * (bottom - top);
        area += weight;
        for (size_t c = 0; c < 4; ++c) {
          double light = 0.0;
          if (texel == 1.0) {
            light = light_at(column, row, c);
          } else {
            for (const UINT py : pixels_of(row, rendered[1])) {
              for (const UINT px : pixels_of(column, rendered[0])) light += 0.25 * light_at(px, py, c);
            }
          }
          sum[c] += light * weight;
        }
      }
    }
    for (size_t c = 0; c < 4; ++c) mean[c] = sum[c] / area;
  }
  if (layer) {
    for (size_t c = 0; c < 3; ++c) mean[c] /= std::max(mean[3], 1e-9);
  }
  return mean;
}

struct WorstPixel {
  double error = 0.0;
  size_t over = 0;
  size_t judged = 0;
  size_t recomputed = 0;         // judged against ExactMean: over the bar against the 32-bit reference, and one pixel in 997
  double reference_error = 0.0;  // the 32-bit reference's own worst error there
  UINT x = 0;
  UINT y = 0;
  float ours = 0.f;
  float right = 0.f;
  float coverage = 0.f;
};

// B1's measure over the rendered part. A pixel only one of the two wrote counts as over, except where the coverage sits on the bar itself.
WorstPixel AgainstReference(const Pixels& ours, const Pixels& right, const Inputs& inputs, const Pixels& picture, bool layer, UINT rendered_width, UINT rendered_height) {
  const UINT width = inputs.width;
  WorstPixel worst;
  for (UINT y = 0; y < rendered_height; ++y) {
    for (UINT x = 0; x < rendered_width; ++x) {
      const auto& a = ours[(size_t{y} * width) + x];
      const auto& b = right[(size_t{y} * width) + x];
      if (a[3] == SENTINEL && b[3] == SENTINEL) continue;
      ++worst.judged;
      double error = 0.0;
      size_t channel = 0;
      if (a[3] == SENTINEL || b[3] == SENTINEL) {
        error = (std::max(a[3], b[3]) < 0.0002f ? 0.0 : 1.0);
      } else {
        for (size_t c = 0; c < 3; ++c) {
          const double off = std::abs(static_cast<double>(a[c]) - b[c]) / (static_cast<double>(b[c]) + 0.01);
          if (!(off <= error)) {
            error = off;
            channel = c;
          }
        }
        // Over the bar, and one pixel in 997: the two could share an error.
        if (!(error <= 0.001) || ((size_t{y} * width) + x) % 997 == 0) {
          const auto exact = ExactMean(inputs, picture, layer, x, y);
          ++worst.recomputed;
          error = 0.0;
          for (size_t c = 0; c < 3; ++c) {
            const double off = std::abs(a[c] - exact[c]) / (exact[c] + 0.01);
            if (!(off <= error)) error = off;
            worst.reference_error = std::max(worst.reference_error, std::abs(b[c] - exact[c]) / (exact[c] + 0.01));
          }
          if (error > 0.001 && worst.over < 2) {
            std::printf("  64-bit at (%u, %u): %.7g; ours %.7g, the 32-bit reference %.7g\n", x, y, exact[channel], a[channel], b[channel]);
          }
        }
      }
      worst.over += (error <= 0.001) ? 0 : 1;
      if (!(error <= worst.error)) {
        worst.error = error;
        worst.x = x;
        worst.y = y;
        worst.ours = a[channel];
        worst.right = b[channel];
        worst.coverage = b[3];
      }
    }
  }
  return worst;
}

struct GameMean {
  Pixels mean;                  // a: the frames that wrote the pixel
  std::vector<float> coverage;  // the disc's mean coverage
};

struct Bars {
  double rms;
  bool report_only;
};

Bars BarFor(size_t blur, float radius) {
  if (radius == 0.6f) return {1.0, true};
  const std::array<double, 4> limits = (blur == 0) ? std::array{0.03, 0.07, 0.04, 0.02} : std::array{0.03, 0.08, 0.06, 0.03};
  return {limits[(radius < 1.f) ? 0 : ((radius < 1.5f) ? 1 : ((radius < 8.f) ? 2 : 3))], false};
}

struct Distance {
  double rms = 0.0;   // on the leaves
  double mean = 0.0;  // of all judged pixels
};

Distance AgainstGame(const Pixels& ours, const GameMean& game, size_t blur) {
  double squares = 0.0;
  size_t count = 0;
  double sum_ours = 0.0;
  double sum_game = 0.0;
  for (UINT y = 24; y < HEIGHT - 24; ++y) {
    for (UINT x = 24; x < WIDTH - 24; ++x) {
      const size_t i = (size_t{y} * WIDTH) + x;
      if (blur == 1 && game.coverage[i] < 0.2f) continue;
      for (size_t c = 0; c < 3; ++c) {
        sum_ours += ours[i][c];
        sum_game += game.mean[i][c];
        if (!InLeaves(x, y)) continue;
        const double off = (static_cast<double>(ours[i][c]) - game.mean[i][c]) / (static_cast<double>(game.mean[i][c]) + 0.02);
        squares += off * off;
        ++count;
      }
    }
  }
  return {.rms = std::sqrt(squares / static_cast<double>(count)), .mean = std::abs(sum_ours - sum_game) / sum_game};
}

// Everything the add-on could have changed: the compute stage whole, the pixel and output stages' first slots.
std::vector<uint64_t> BoundState() {
  std::vector<uint64_t> state;
  const auto keep = [&](IUnknown* object) {
    state.push_back(reinterpret_cast<uint64_t>(object));
    if (object != nullptr) object->Release();
  };
  ComPtr<ID3D11ComputeShader> shader;
  context->CSGetShader(&shader, nullptr, nullptr);
  state.push_back(reinterpret_cast<uint64_t>(shader.Get()));
  std::array<ID3D11ShaderResourceView*, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views = {};
  context->CSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  std::ranges::for_each(views, keep);
  context->PSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  std::ranges::for_each(views, keep);
  std::array<ID3D11UnorderedAccessView*, D3D11_1_UAV_SLOT_COUNT> uavs = {};
  context->CSGetUnorderedAccessViews(0, (device->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_1 ? D3D11_1_UAV_SLOT_COUNT : D3D11_PS_CS_UAV_REGISTER_COUNT), uavs.data());
  std::ranges::for_each(uavs, keep);
  std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers = {};
  context->CSGetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  std::ranges::for_each(samplers, keep);
  std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> buffers = {};
  std::array<UINT, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> first = {};
  std::array<UINT, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> counts = {};
  context1->CSGetConstantBuffers1(0, static_cast<UINT>(buffers.size()), buffers.data(), first.data(), counts.data());
  std::ranges::for_each(buffers, keep);
  state.insert(state.end(), first.begin(), first.end());
  state.insert(state.end(), counts.begin(), counts.end());
  std::array<ID3D11RenderTargetView*, 8> targets = {};
  ID3D11DepthStencilView* depth = nullptr;
  context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depth);
  std::ranges::for_each(targets, keep);
  keep(depth);
  return state;
}

// The table's indirect group counts of the last dispatch.
std::vector<UINT> GroupCounts() { return ReadBuffer<UINT>(twwarhammer3::depth_of_field::internal::state.objects.arguments.Get()); }

// Milliseconds on the card of `work`, the median of 40 (other jobs run beside this one).
double Milliseconds(const std::function<void()>& work) {
  std::vector<double> times;
  for (int i = 0; i < 40; ++i) {
    const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
    const D3D11_QUERY_DESC stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
    ComPtr<ID3D11Query> disjoint;
    ComPtr<ID3D11Query> start;
    ComPtr<ID3D11Query> end;
    device->CreateQuery(&disjoint_desc, &disjoint);
    device->CreateQuery(&stamp_desc, &start);
    device->CreateQuery(&stamp_desc, &end);
    context->Begin(disjoint.Get());
    context->End(start.Get());
    work();
    context->End(end.Get());
    context->End(disjoint.Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT frequency = {};
    uint64_t begin_ticks = 0;
    uint64_t end_ticks = 0;
    while (context->GetData(disjoint.Get(), &frequency, sizeof(frequency), 0) == S_FALSE) Sleep(0);
    while (context->GetData(start.Get(), &begin_ticks, sizeof(begin_ticks), 0) == S_FALSE) Sleep(0);
    while (context->GetData(end.Get(), &end_ticks, sizeof(end_ticks), 0) == S_FALSE) Sleep(0);
    if (!frequency.Disjoint) times.push_back(static_cast<double>(end_ticks - begin_ticks) * 1000.0 / static_cast<double>(frequency.Frequency));
  }
  std::ranges::sort(times);
  return times.empty() ? -1.0 : times[times.size() / 2];
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  const std::vector<std::string> arguments(argv + 1, argv + argc);
  const std::string game_folder = arguments[0];
  const std::string our_folder = arguments[1];
  const std::string fault_folder = arguments[2];
  const auto clock = GetTickCount64();

  const std::array levels = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
  Require(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, levels.data(),
                                      static_cast<UINT>(levels.size()), D3D11_SDK_VERSION, &device, nullptr, &context)),
          "a device with the debug layer");
  Require(SUCCEEDED(context.As(&context1)), "ID3D11DeviceContext1");
  ComPtr<ID3D11InfoQueue> messages;
  Require(SUCCEEDED(device.As(&messages)), "ID3D11InfoQueue");
  messages->SetMessageCountLimit(4096);
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
                                           .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, &linear_clamp);

  const std::array<ComPtr<ID3D11ComputeShader>, 2> game = {Shader(game_folder + "\\0x6307144B.cs_5_0.cso"), Shader(game_folder + "\\0xC7EBC4DD.cs_5_0.cso")};
  const std::array<ComPtr<ID3D11ComputeShader>, 2> reference = {Shader(our_folder + "\\reference.cso"), Shader(our_folder + "\\reference_masked.cso")};
  const auto accumulate = Shader(our_folder + "\\accumulate.cso");
  Ours ours = Load(our_folder);
  const std::array<Pixels, 2> scenes = {Scene(false), Scene(true)};
  const std::array<Texture, 2> pictures = {Picture(scenes[0], WIDTH, HEIGHT), Picture(scenes[1], WIDTH, HEIGHT)};
  const std::array<float, 2> whole = {1.f, 1.f};
  const std::array<float, 2> corner = {683.f / WIDTH, 384.f / HEIGHT};
  const auto steps = [&](std::array<float, 2> scale) {
    return [scale](UINT x, UINT) { return RADII[std::min<size_t>(static_cast<size_t>(static_cast<float>(x) / (WIDTH * scale[0]) * RADII.size()), RADII.size() - 1)]; };
  };
  const auto ramp = [&](std::array<float, 2> scale) {
    return [scale](UINT x, UINT) { return 22.f * std::min(static_cast<float>(x) / (WIDTH * scale[0]), 1.f); };
  };
  const auto uniform = [](float radius) { return [radius](UINT, UINT) { return radius; }; };

  // B1. `quick`: the planted faults' cells alone.
  const auto right_sum = [&](const Ours& shaders, bool quick) {
    bool all = true;
    for (size_t blur = 0; blur < 2; ++blur) {
      for (const bool is_corner : {false, true}) {
        const auto scale = (is_corner ? corner : whole);
        for (const auto& [name, dof, interface_blur] : {std::tuple{"slider 1", 1.f, false}, std::tuple{"slider 0.5", 0.5f, false},
                                                        std::tuple{"slider 2", 2.f, false}, std::tuple{"interface's blur", 1.f, true}}) {
          for (const bool is_ramp : {false, true}) {
            if (quick && (is_corner || is_ramp || dof != 1.f || interface_blur)) continue;
            const Inputs inputs = MakeInputs(pictures[blur], WIDTH, HEIGHT, scale, dof, interface_blur,
                                             (is_ramp ? std::function<float(UINT, UINT)>(ramp(scale)) : std::function<float(UINT, UINT)>(steps(scale))));
            RunOurs(inputs, shaders.blurs[blur].Get());
            const Pixels a = ReadOutput(WIDTH, HEIGHT);
            RunPlain(inputs, reference[blur].Get());
            const WorstPixel worst = AgainstReference(a, ReadOutput(WIDTH, HEIGHT), inputs, scenes[blur], blur == 1, (is_corner ? 683u : WIDTH), (is_corner ? 384u : HEIGHT));
            const bool pass = worst.over == 0 && worst.judged > 100000;
            all &= pass;
            if (!quick) {
              Judge(pass, std::format("B1 {}, {}, {}, {}: worst {:.4f} % at ({}, {}): {:.6g} for {:.6g}, coverage {:.4f}; {} of {} pixels over 0.1 % ({} recomputed in 64 bits, the reference off by up to {:.3f} % there)", BLUR_NAMES[blur],
                                      (is_corner ? "corner 683 x 384" : "whole"), name, (is_ramp ? "ramp" : "steps"), worst.error * 100.0, worst.x, worst.y,
                                      worst.ours, worst.right, worst.coverage, worst.over, worst.judged, worst.recomputed, worst.reference_error * 100.0));
            }
          }
        }
      }
    }
    return all;
  };
  right_sum(ours, false);

  // B2: the game's own mean, kept for the planted faults.
  std::map<std::pair<size_t, float>, GameMean> game_means;
  std::map<std::pair<size_t, float>, Inputs> game_inputs;
  {
    const D3D11_BUFFER_DESC sum_desc = {.ByteWidth = WIDTH * HEIGHT * 16,
                                        .Usage = D3D11_USAGE_DEFAULT,
                                        .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
                                        .StructureByteStride = 16};
    ComPtr<ID3D11Buffer> sum;
    ComPtr<ID3D11UnorderedAccessView> sum_view;
    Require(SUCCEEDED(device->CreateBuffer(&sum_desc, nullptr, &sum)) && SUCCEEDED(device->CreateUnorderedAccessView(sum.Get(), nullptr, &sum_view)), "sum");
    std::mt19937 random(7);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    const Texture& output = Output(WIDTH, HEIGHT);
    for (size_t blur = 0; blur < 2; ++blur) {
      for (const float radius : RADII) {
        const Inputs& inputs = game_inputs[{blur, radius}] = MakeInputs(pictures[blur], WIDTH, HEIGHT, whole, 1.f, false, uniform(radius));
        const std::array<UINT, 4> zero = {};
        context->ClearUnorderedAccessViewUint(sum_view.Get(), zero.data());
        for (int frame = 0; frame < 1024; ++frame) {
          RunPlain(inputs, game[blur].Get(), unit(random));
          context->CSSetShader(accumulate.Get(), nullptr, 0);
          context->CSSetShaderResources(0, 1, output.srv.GetAddressOf());
          context->CSSetUnorderedAccessViews(0, 1, sum_view.GetAddressOf(), nullptr);
          Dispatch(inputs);
          Unbind();
          ID3D11ShaderResourceView* none = nullptr;
          context->CSSetShaderResources(0, 1, &none);
          if (frame % 128 == 127) context->Flush();
        }
        GameMean& mean = game_means[{blur, radius}];
        mean.mean = ReadBuffer<std::array<float, 4>>(sum.Get());
        for (auto& pixel : mean.mean) {
          for (size_t c = 0; c < 3; ++c) pixel[c] /= std::max(pixel[3], 1.f);
        }
        if (blur == 1) {
          RunPlain(inputs, reference[1].Get());
          for (const auto& pixel : ReadOutput(WIDTH, HEIGHT)) mean.coverage.push_back(std::max(pixel[3], 0.f));
        }
      }
    }
  }
  const auto games_disc = [&](const Ours& shaders, std::span<const float> radii, bool quiet) {
    bool all = true;
    for (size_t blur = 0; blur < (quiet ? 1u : 2u); ++blur) {
      for (const float radius : radii) {
        const Inputs& inputs = game_inputs[{blur, radius}];
        RunOurs(inputs, shaders.blurs[blur].Get());
        const Distance distance = AgainstGame(ReadOutput(WIDTH, HEIGHT), game_means[{blur, radius}], blur);
        RunPlain(inputs, game[blur].Get(), 0.37f);
        const Distance frame = AgainstGame(ReadOutput(WIDTH, HEIGHT), game_means[{blur, radius}], blur);
        const Bars bar = BarFor(blur, radius);
        const bool pass = distance.rms <= bar.rms && distance.mean <= 0.003;
        all &= pass || bar.report_only;
        const std::string line = std::format("B2 {} {} px: leaves {:.2f} % rms (at most {:.0f} %), all judged {:.3f} % (one frame of the game's: {:.1f} %)", BLUR_NAMES[blur],
                                             radius, distance.rms * 100.0, bar.rms * 100.0, distance.mean * 100.0, frame.rms * 100.0);
        if (!quiet && bar.report_only) std::printf("REPORT %s\n", line.c_str());
        if (!quiet && !bar.report_only) Judge(pass, line);
      }
    }
    return all;
  };
  games_disc(ours, RADII, false);

  // B3, B4.
  for (size_t blur = 0; blur < 2; ++blur) {
    const Inputs moving = MakeInputs(pictures[blur], WIDTH, HEIGHT, whole, 1.f, false, ramp(whole));
    RunOurs(moving, ours.blurs[blur].Get(), 0.1f);
    const auto wide_groups = GroupCounts();
    const Pixels first = ReadOutput(WIDTH, HEIGHT);
    RunOurs(moving, ours.blurs[blur].Get(), 0.7f);
    const size_t changed = DifferentPixels(first, ReadOutput(WIDTH, HEIGHT));
    RunPlain(moving, game[blur].Get(), 0.1f);
    const Pixels game_first = ReadOutput(WIDTH, HEIGHT);
    RunPlain(moving, game[blur].Get(), 0.7f);
    const size_t game_changed = DifferentPixels(game_first, ReadOutput(WIDTH, HEIGHT));
    Judge(changed == 0 && game_changed > 100000, std::format("B3 {}: {} pixels change with the timer (the game's: {})", BLUR_NAMES[blur], changed, game_changed));
    const Inputs still = MakeInputs(pictures[blur], WIDTH, HEIGHT, whole, 1.f, false, uniform(0.f));
    RunOurs(still, ours.blurs[blur].Get());
    const auto groups = GroupCounts();
    const Pixels off = ReadOutput(WIDTH, HEIGHT);
    RunPlain(still, game[blur].Get());
    const size_t different = DifferentPixels(off, ReadOutput(WIDTH, HEIGHT));
    Judge(different == 0 && groups == std::vector<UINT>{0, 18, 1} && wide_groups == std::vector<UINT>{16, 18, 1},
          std::format("B4 {}: blur 0: {} pixels differ from the game's, table groups {} x {} (with blur {} x {})", BLUR_NAMES[blur], different, groups[0], groups[1],
                      wide_groups[0], wide_groups[1]));
  }

  // B6: 1440 rows at 0.6.
  const auto nothing_from_outside = [&](const Ours& shaders, bool quiet) {
    constexpr UINT TALL_WIDTH = 64;
    constexpr UINT TALL_HEIGHT = 1440;
    constexpr UINT RENDERED = 864;
    bool all = true;
    for (size_t blur = 0; blur < 2; ++blur) {
      std::array<Pixels, 2> results;
      size_t written = 0;
      for (size_t below = 0; below < 2; ++below) {
        Pixels tall(size_t{TALL_WIDTH} * TALL_HEIGHT);
        for (UINT y = 0; y < TALL_HEIGHT; ++y) {
          for (UINT x = 0; x < TALL_WIDTH; ++x) {
            const float light = (y >= RENDERED) ? (below == 0 ? 0.f : 1000.f) : (0.05f + (0.01f * static_cast<float>((x * 7 + y * 13) % 11)));
            tall[(size_t{y} * TALL_WIDTH) + x] = {light, light, light, 1.f};
          }
        }
        const Texture picture = Picture(tall, TALL_WIDTH, TALL_HEIGHT);
        const Inputs inputs = MakeInputs(picture, TALL_WIDTH, TALL_HEIGHT, {1.f, 0.6f}, 1.f, false,
                                         [](UINT x, UINT) { return std::array{0.6f, 2.f, 3.9f, 4.2f, 8.f, 11.f, 16.f, 22.f}[x / 8]; });
        RunOurs(inputs, shaders.blurs[blur].Get());
        results[below] = ReadOutput(TALL_WIDTH, TALL_HEIGHT);
        results[below].resize(size_t{TALL_WIDTH} * RENDERED);
        written = std::ranges::count_if(results[below], [](const auto& pixel) { return pixel[3] == 1.f; });
      }
      const size_t changed = DifferentPixels(results[0], results[1]);
      const bool pass = changed == 0 && written == size_t{TALL_WIDTH} * RENDERED;
      all &= pass;
      if (!quiet) Judge(pass, std::format("B6 {}: {} pixels change with what lies below the {} rendered rows ({} written)", BLUR_NAMES[blur], changed, RENDERED, written));
    }
    return all;
  };
  nothing_from_outside(ours, false);

  // B5, B7: every slot full.
  {
    const Inputs inputs = MakeInputs(pictures[0], WIDTH, HEIGHT, whole, 1.f, false, uniform(11.f));
    Bind(inputs, ours.blurs[0].Get(), 0.5f);
    const std::vector<float> many(4096, 1.f);
    const auto constants = Constants(many.data(), many.size() * 4);
    for (UINT slot = 1; slot < D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT; ++slot) {
      const UINT first = 16 * slot;
      const UINT count = 32;
      if (slot != INJECTION_SLOT) context1->CSSetConstantBuffers1(slot, 1, constants.GetAddressOf(), &first, &count);
    }
    for (UINT slot = 3; slot < D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT; ++slot) context->CSSetShaderResources(slot, 1, pictures[slot % 2].srv.GetAddressOf());
    for (UINT slot = 3; slot < D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT; ++slot) context->CSSetSamplers(slot, 1, linear_clamp.GetAddressOf());
    context->PSSetShaderResources(0, 1, pictures[1].srv.GetAddressOf());
    const auto before = BoundState();
    const bool replaced = Prepare(inputs);
    const auto during = BoundState();
    Dispatch(inputs);
    twwarhammer3::depth_of_field::OnDispatched(context.Get());
    const auto after = BoundState();
    size_t moved = 0;
    for (size_t i = 0; i < before.size(); ++i) moved += (before[i] != during[i]) ? 1 : 0;
    Judge(replaced && before == after && moved == 1,
          std::format("B5 state: {} bindings the same after the dispatch: {}; the table's slot alone differs during it: {}", before.size(), before == after, moved == 1));

    ID3D11ShaderResourceView* none = nullptr;
    context->CSSetShaderResources(2, 1, &none);
    const auto without = BoundState();
    const bool refused = !Prepare(inputs) && without == BoundState();
    const std::vector<uint32_t> packed(size_t{WIDTH} * HEIGHT, 0x3ff);
    const Texture other = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, packed.data(), WIDTH * 4);
    context->CSSetShaderResources(2, 1, inputs.override.srv.GetAddressOf());
    context->CSSetShaderResources(0, 1, other.srv.GetAddressOf());
    const bool refused_format = !Prepare(inputs);
    twwarhammer3::depth_of_field::OnDispatched(context.Get());
    Judge(refused && refused_format, std::format("B7 refused: without t2 {}, another picture format {}", refused, refused_format));
    context->ClearState();
  }

  // The planted faults: each changes one value inside the bounds. A bar ours does not hold on the same cells catches nothing.
  const std::array<float, 2> two_radii = {0.3f, 8.f};
  const auto holds = [&](const std::string& bar, const Ours& shaders) {
    return (bar == "B1") ? right_sum(shaders, true) : ((bar == "B2") ? games_disc(shaders, two_radii, true) : nothing_from_outside(shaders, true));
  };
  const std::map<std::string, bool> ours_hold = {{"B1", holds("B1", ours)}, {"B2", holds("B2", ours)}, {"B6", holds("B6", ours)}};
  size_t next = 3;
  for (; next + 1 < arguments.size() && arguments[next] != "picture"; next += 2) {
    const Ours faulty = Load(fault_folder + "\\" + arguments[next]);
    const std::string& bar = arguments[next + 1];
    const bool passes = holds(bar, faulty);
    Judge(!passes && ours_hold.at(bar), std::format("fault {}: {} {} (ours holds the same cells: {})", arguments[next], bar, (passes ? "does NOT see it" : "catches it"),
                                                    ours_hold.at(bar)));
  }
  ours = Load(our_folder);

  // No message of the debug layer over all of it.
  size_t bad_messages = 0;
  for (UINT64 i = 0; i < messages->GetNumStoredMessages(); ++i) {
    SIZE_T size = 0;
    messages->GetMessage(i, nullptr, &size);
    std::vector<uint8_t> bytes(size);
    auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
    messages->GetMessage(i, message, &size);
    if (message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
    if (++bad_messages <= 5) std::printf("  debug layer: %s\n", message->pDescription);
  }
  Judge(bad_messages == 0 && messages->GetNumMessagesDiscardedByMessageCountLimit() == 0, std::format("B5 debug layer: {} messages", bad_messages));

  // A picture from the game, its blur beside ours: sharp in the middle, 11 px at the top and the bottom.
  if (next + 4 < arguments.size()) {
    const UINT width = static_cast<UINT>(std::stoul(arguments[next + 2]));
    const UINT height = static_cast<UINT>(std::stoul(arguments[next + 3]));
    const auto raw = ReadFile(arguments[next + 1]);
    Require(raw.size() == size_t{width} * height * 16, "the picture's size");
    Pixels pixels(size_t{width} * height);
    std::memcpy(pixels.data(), raw.data(), raw.size());
    const Texture picture = Picture(pixels, width, height);
    const Inputs inputs = MakeInputs(picture, width, height, whole, 1.f, false, [&](UINT, UINT y) {
      return 11.f * std::clamp((std::abs((static_cast<float>(y) / static_cast<float>(height)) - 0.5f) - 0.1f) / 0.3f, 0.f, 1.f);
    });
    const auto save = [&](const char* name) {
      const Pixels result = ReadOutput(width, height);
      std::ofstream(arguments[next + 4] + "\\" + name, std::ios::binary).write(reinterpret_cast<const char*>(result.data()), static_cast<std::streamsize>(result.size() * 16));
    };
    RunPlain(inputs, game[0].Get(), 0.37f);
    save("game.raw");
    RunPlain(inputs, game[0].Get(), 0.61f);
    save("game_next.raw");
    RunOurs(inputs, ours.blurs[0].Get());
    save("ours.raw");
    std::printf("PICTURE written\n");
  }

  // COST at 3840 x 2160, the foreground: without the debug layer, beside whatever else the card does.
  outputs.clear();
  linear_clamp.Reset();
  context1.Reset();
  context.Reset();
  twwarhammer3::depth_of_field::internal::state.objects = {};
  device.Reset();
  Require(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, levels.data(), static_cast<UINT>(levels.size()), D3D11_SDK_VERSION,
                                      &device, nullptr, &context)),
          "a second device");
  context.As(&context1);
  device->CreateSamplerState(&sampler_desc, &linear_clamp);
  {
    constexpr UINT WIDE = 3840;
    constexpr UINT TALL = 2160;
    const auto game_blur = Shader(game_folder + "\\0x6307144B.cs_5_0.cso");
    ours = Load(our_folder);
    const Texture picture = Picture(Pixels(size_t{WIDE} * TALL, {0.2f, 0.3f, 0.4f, 1.f}), WIDE, TALL);
    for (const float radius : {0.f, 1.f, 2.f, 3.9f, 4.f, 6.f, 11.f, 22.f}) {
      const Inputs inputs = MakeInputs(picture, WIDE, TALL, whole, 1.f, false, uniform(radius));
      Bind(inputs, game_blur.Get(), 0.5f);
      const double before = Milliseconds([&] { Dispatch(inputs); });
      context->CSSetShader(ours.blurs[0].Get(), nullptr, 0);
      Prepare(inputs);
      Dispatch(inputs);
      twwarhammer3::depth_of_field::OnDispatched(context.Get());
      const double after = Milliseconds([&] {
        Prepare(inputs);
        Dispatch(inputs);
        twwarhammer3::depth_of_field::OnDispatched(context.Get());
      });
      Unbind();
      std::printf("COST 4K, every pixel at %.1f px: the game's %.3f ms, ours with its table %.3f ms (shared card, median of 40)\n", radius, before, after);
    }
  }
  std::printf("%.1f s\n%s (%d failures)\n", static_cast<double>(GetTickCount64() - clock) / 1000.0, (failures == 0 ? "ALL PASS" : "FAILED"), failures);
  return failures == 0 ? 0 : 1;
}
