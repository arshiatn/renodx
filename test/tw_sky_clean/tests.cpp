/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Sky Debanding (twattila/sky_clean.hpp and its two shaders) on the graphics card, on made-up skies of whole codes.
// B1. The copy against a port of the filter in whole numbers and doubles over the whole picture at once: levels 1 to 3, one and two rounds,
//     a sampler that repeats and one that clamps: no texel over 0.01 code off, half floats' own step apart. On texture: the number the game's
//     view gives on this card, which D3D lets be up to 0.5 code off its formula (Direct3D 11.3 specification, 3.2.3.7).
//     Must fail: n for n - 1; the second round's border not filtered; the whole window for the random one; the formula's number on texture.
// B4. No colour further than the level's limit from the file's, alpha the file's. Must fail: the grain behind the limit.
// B5. (a) The sky turned by half its width, its random numbers with it: the same picture turned. Must fail: a sampler that clamps.
//     (b) The same bytes as an sRGB and as a UNORM view: the same codes. Must fail: the UNORM view decoded.
//     (c) No change: the copy holds the file's codes, in as many mips.
// B6. Life: 100 changes of level, Off, a sky not drawn at Off, a texture ended on another thread, two skies at once, no video memory and room
//     again later: every object goes, and Off leaves the game's own view.
// B7. The context's state after a tile and after the draw is the game's.
// B9. The game writes its picture anew, on the immediate context and by a deferred list: its own view at once, then a fresh copy.
// V.  Pharaoh's vignette: the game's to the bit with the row Off, no step where it starts with it on.
// S.  The stairs of an 8-bit output (SDR) on a smooth sky: how much of them the grain in the copy hides, told only. Its bars: the measure sees
//     all of them without any noise, none behind NVIDIA's dither (output_dither.hlsli), and fewer with the grain than without.
// T.  The card's time for one picture, told only.
// tests.exe <repository>
// tests.exe <repository> <list>: pieces of the games' own skies for a judge outside; a line each:
//   <in.dds: BC1 or BC7, one mip> <out: RGBA16F texels> <level> <rounds> <srgb 0 / 1> <planted faults, a + between them, or ->

#include <windows.h>

#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "sky_clean_under_test.hpp"  // twattila/sky_clean.hpp, or with a fault planted by run.ps1
#include "src/games/twpharaohdynasties/shared.h"
#include "test/tw_device.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace sky = twattila::sky_clean;
namespace action = renodx::utils::command_action;

extern "C" __declspec(dllexport) const char* const NAME = "Sky Debanding test";
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }

namespace {

using Texel = std::array<uint8_t, 4>;
using Halves = std::array<uint16_t, 4>;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::filesystem::path repository;
int failures = 0;
float level_row = 0.f;

void Bar(bool good, const std::string& text) {
  std::printf("%s %s\n", (good ? "PASS" : "FAIL"), text.c_str());
  failures += (good ? 0 : 1);
}

struct Picture {
  UINT width = 0;
  UINT height = 0;
  std::vector<Texel> texels;
};
struct Result {
  UINT levels = 0;
  std::vector<Halves> texels;
};

std::string ReadText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// Each include from beside the file that names it (D3DCompile's own handler: from beside the first file alone).
class Includes : public ID3DInclude {
 public:
  explicit Includes(const std::filesystem::path& first) : first_(first.parent_path()) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    const std::filesystem::path path = ((parent == nullptr) ? first_ : folders_.at(parent)) / name;
    if (!std::filesystem::exists(path)) return E_FAIL;
    texts_.push_back(std::make_unique<std::string>(ReadText(path)));
    *data = texts_.back()->data();
    *bytes = static_cast<UINT>(texts_.back()->size());
    folders_[*data] = path.parent_path();
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) override { return S_OK; }

 private:
  std::filesystem::path first_;
  std::map<const void*, std::filesystem::path> folders_;
  std::vector<std::unique_ptr<std::string>> texts_;
};

// A change in a shader's text: a planted fault, or what a test needs (`times`: how often `from` stands there).
struct Plant {
  const char* name;
  bool in_sums;
  int times;
  const char* from;
  const char* to;
};
constexpr std::array<Plant, 14> PLANTS = {{
    {"n", false, 1, "variance_limit * (count - 1u)", "variance_limit * count"},
    {"border", true, 1, "values += texels[index].value;",
     "values += (any(place < border) || any(place >= side - border)) ? Unpack(texels[index].codes) * FIXED_POINT : texels[index].value;"},
    {"whole", false, 1, "1u + (DitherHash(uint3(texel, round_index * 3u + channel)) % windows[channel])", "windows[channel]"},
    {"grain_last", false, 1, "clamp(change + grain * noise, -change_limit, change_limit)", "change + grain * noise"},
    {"no_grain", false, 1, "clamp(change + grain * noise, ", "clamp(change, "},
    {"refuse", false, 1, "  change = clamp(change, -change_limit, change_limit);\n", "  change = (abs(change) <= change_limit) ? change : 0.f;\n"},
    {"no_texture", false, 1, "(steep >= 5u)", "(steep >= 99u)"},
    {"view", false, 1, "(steep >= 5u)", "(true)"},
    {"formula", false, 1, "(steep >= 5u) ? file.rgb", "(steep >= 5u) ? renodx::color::srgb::Decode(float3(codes) / 255.f)"},
    {"decode", false, 1, "(srgb != 0u)", "(true)"},
    {"decode", true, 1, "(srgb != 0u)", "(true)"},
    {"turned", false, 2, "DitherHash(uint3(texel, ", "DitherHash(uint3((texel.x + picture_size.x / 2) % picture_size.x, texel.y, "},
    {"no_change", false, 1, "  change = clamp(change + grain * noise, -change_limit, change_limit);\n", "  change = 0.f;\n"},
    {"no_change", false, 1, "(steep >= 5u)", "(steep >= 99u)"},
}};

ComPtr<ID3DBlob> Compile(const std::filesystem::path& path, const char* target, bool sums, const std::string& planted) {
  std::string text = ReadText(path);
  std::erase(text, '\r');
  for (const Plant& plant : PLANTS) {
    if (plant.in_sums != sums || ('+' + planted + '+').find(std::string("+") + plant.name + '+') == std::string::npos) continue;
    int found = 0;
    for (size_t at = 0; (at = text.find(plant.from, at)) != std::string::npos; at += std::strlen(plant.to)) {
      text.replace(at, std::strlen(plant.from), plant.to);
      ++found;
    }
    if (found != plant.times) {
      Bar(false, std::string("the place of the planted fault ") + plant.name + " changed");
    }
  }
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  Includes includes(path);
  constexpr std::array<D3D_SHADER_MACRO, 3> TARGET = {{{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {}}};
  if (FAILED(D3DCompile(text.data(), text.size(), path.string().c_str(), TARGET.data(), &includes, "main", target,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors))) {
    Bar(false, path.string() + ": " + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no such file"));
  }
  return code;
}

// The filter's host with the shaders as they ship, or with one fault; the add-on's own level row.
void SetHost(uint32_t rounds, const std::string& planted) {
  static std::map<std::string, std::array<ComPtr<ID3DBlob>, 2>> compiled;
  auto& codes = compiled[planted];
  const std::filesystem::path folder = repository / "src/games/twpharaohdynasties";
  const std::filesystem::path shared = repository / "src/games/twattila";
  if (!codes[0]) {
    // The game's own two files only include the shared ones; a fault is planted in those.
    codes[0] = Compile((planted.empty() ? folder : shared) / "sky_clean_sums.cs_5_0.hlsl", "cs_5_0", true, planted);
    codes[1] = Compile((planted.empty() ? folder : shared) / "sky_clean.cs_5_0.hlsl", "cs_5_0", false, planted);
    if (!codes[0] || !codes[1]) std::exit(2);
  }
  const auto bytes = [](const ComPtr<ID3DBlob>& code) { return std::span(static_cast<const uint8_t*>(code->GetBufferPointer()), code->GetBufferSize()); };
  const std::unique_lock lock(sky::internal::state.mutex);
  sky::internal::LetGo();
  sky::internal::state.host = {.level = &level_row, .rounds = rounds, .sums_code = bytes(codes[0]), .filter_code = bytes(codes[1])};
}

void EndFrame() { sky::internal::OnPresent(nullptr, nullptr, nullptr, nullptr, 0, nullptr); }

ComPtr<ID3D11ShaderResourceView> GameView(const Picture& picture, DXGI_FORMAT format, UINT levels = 1) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = picture.width, .Height = picture.height, .MipLevels = levels, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture)) || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &view))) {
    Bar(false, "the game's texture could not be made");
    std::exit(2);
  }
  context->UpdateSubresource(texture.Get(), 0, nullptr, picture.texels.data(), picture.width * 4, 0);
  return view;
}

void BindSampler(D3D11_TEXTURE_ADDRESS_MODE along_x) {
  const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = along_x, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                   .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&desc, &sampler);
  context->PSSetSamplers(0, 1, sampler.GetAddressOf());
}

// Frames of one sky draw each until the copy of `level` is whole; how many.
int DrawUntilClean(ID3D11ShaderResourceView* view, int level, ComPtr<ID3D11ShaderResourceView>* clean) {
  level_row = static_cast<float>(level);
  for (int frame = 1; frame <= 400; ++frame) {
    *clean = sky::CleanView(context.Get(), view, 0, level);
    const bool whole = sky::internal::state.pictures.back()->shown.level == level;
    EndFrame();
    if (whole) return frame;
  }
  Bar(false, "no clean copy after 400 frames");
  std::exit(2);
}

// The first mip of `resource`, a 2D texture of `format`.
template <typename TexelType>
std::vector<TexelType> ReadTexels(ID3D11Resource* resource, DXGI_FORMAT format) {
  D3D11_TEXTURE2D_DESC desc = {};
  static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
  std::vector<TexelType> texels(size_t{desc.Width} * desc.Height);
  desc.MipLevels = 1;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> copy;
  device->CreateTexture2D(&desc, nullptr, &copy);
  context->CopySubresourceRegion(copy.Get(), 0, 0, 0, 0, resource, 0, nullptr);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (desc.Format != format || FAILED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    Bar(false, "the copy was not read back");
    std::exit(2);
  }
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(texels.data() + (size_t{row} * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), desc.Width * sizeof(TexelType));
  }
  context->Unmap(copy.Get(), 0);
  return texels;
}
Result Read(ID3D11ShaderResourceView* view) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(&resource);
  D3D11_TEXTURE2D_DESC desc = {};
  static_cast<ID3D11Texture2D*>(resource.Get())->GetDesc(&desc);
  return {.levels = desc.MipLevels, .texels = ReadTexels<Halves>(resource.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT)};
}

Result Clean(const Picture& picture, DXGI_FORMAT format, int level, uint32_t rounds, const std::string& planted = "", UINT levels = 1) {
  SetHost(rounds, planted);
  ComPtr<ID3D11ShaderResourceView> clean;
  DrawUntilClean(GameView(picture, format, levels).Get(), level, &clean);
  return Read(clean.Get());
}

double FromHalf(uint16_t half) {
  const int exponent = (half >> 10) & 31;
  const double value = (exponent == 0) ? std::ldexp(half & 1023, -24) : std::ldexp(1024 + (half & 1023), exponent - 25);
  return ((half & 0x8000) != 0) ? -value : value;
}
double HalfStep(double value) { return (value < std::ldexp(1., -14)) ? std::ldexp(1., -24) : std::ldexp(1., static_cast<int>(std::floor(std::log2(value))) - 10); }
double Decode(double code) {
  const double value = std::clamp(code / 255., 0., 1.);
  return (value <= 0.04045) ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}
double Encode(double value) { return 255. * ((value <= 0.0031308) ? value * 12.92 : (1.055 * std::pow(value, 1. / 2.4)) - 0.055); }
double Stored(double code, bool srgb) { return srgb ? Decode(code) : std::clamp(code / 255., 0., 1.); }
// How far `half` lies from `code`, in codes, beyond one step of the half floats.
double Off(uint16_t half, double code, bool srgb) {
  const double value = Stored(code, srgb);
  const double apart = std::max(0., std::abs(FromHalf(half) - value) - HalfStep(value));
  return apart / ((Stored(code + 0.5, srgb) - Stored(code - 0.5, srgb)) / ((code < 0.5 || code > 254.5) ? 0.5 : 1.));
}

// NVIDIA's hash (output_dither.hlsli), written again.
uint32_t Hash(uint32_t x, uint32_t y, uint32_t z) {
  uint32_t hash = (x * 0x9E3779B9u) ^ (y * 0x85EBCA6Bu) ^ (z * 0xC2B2AE35u);
  hash ^= hash >> 15;
  hash *= 0x2545F491u;
  hash ^= hash >> 13;
  hash *= 0x9E3779B1u;
  hash ^= hash >> 16;
  return hash;
}

struct Expected {
  double code = 0.;      // not yet decoded
  bool texture = false;  // the file's code, as the game's view gives it
};

// The filter over the whole picture at once: Google's find_adaptive_window_size.m and video_postproc_deband_frame.m, with the changes of
// sky_clean.hlsli.
std::vector<std::array<Expected, 3>> Port(const Picture& picture, int level, int rounds, bool wraps) {
  constexpr std::array<double, 4> SCALES = {0., 1., 1.5, 2.};
  constexpr std::array<double, 4> GRAINS = {0., 0.25, 0.5, 1.};
  const double scale = SCALES[level];
  const int width = static_cast<int>(picture.width);
  const int height = static_cast<int>(picture.height);
  const int wide = width + 129;
  const auto from = [&](int x, int y) {
    const int column = wraps ? ((x % width) + width) % width : std::clamp(x, 0, width - 1);
    return (static_cast<size_t>(std::clamp(y, 0, height - 1)) * width) + column;
  };
  std::vector<std::array<Expected, 3>> result(picture.texels.size());
  for (int channel = 0; channel < 3; ++channel) {
    std::vector<int64_t> value(picture.texels.size());
    for (size_t i = 0; i < value.size(); ++i) value[i] = int64_t{picture.texels[i][channel]} * 512;
    const std::vector<int64_t> file = value;
    std::vector<int> windows(value.size(), 64);
    std::vector<double> filtered(value.size());
    const auto integral = [&](bool squared) {
      std::vector<int64_t> sums(static_cast<size_t>(wide) * (height + 129));
      for (int y = 1; y < height + 129; ++y) {
        int64_t row = 0;
        for (int x = 1; x < wide; ++x) {
          const int64_t v = value[from(x - 65, y - 65)];
          row += squared ? (v / 512) * (v / 512) : v;
          sums[(static_cast<size_t>(y) * wide) + x] = sums[(static_cast<size_t>(y - 1) * wide) + x] + row;
        }
      }
      return sums;
    };
    const auto box = [&](const std::vector<int64_t>& sums, int x, int y, int half) {
      const size_t top = static_cast<size_t>(y + 64 - half) * wide;
      const size_t bottom = static_cast<size_t>(y + 65 + half) * wide;
      return sums[bottom + x + 65 + half] - sums[bottom + x + 64 - half] - sums[top + x + 65 + half] + sums[top + x + 64 - half];
    };
    for (int round = 0; round < rounds; ++round) {
      const auto sums = integral(false);
      if (round == 0) {
        const auto squares = integral(true);
        for (int y = 0; y < height; ++y) {
          for (int x = 0; x < width; ++x) {
            int half = 64;
            while (half > 1) {
              const int64_t n = int64_t{(2 * half) + 1} * ((2 * half) + 1);
              const int64_t sum = box(sums, x, y, half) / 512;
              // The variance is over 4 k^2.
              if (static_cast<double>((n * box(squares, x, y, half)) - (sum * sum)) <= 4. * scale * scale * static_cast<double>(n * (n - 1))) break;
              half /= 2;
            }
            windows[(static_cast<size_t>(y) * width) + x] = half;
          }
        }
      }
      for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
          const size_t i = (static_cast<size_t>(y) * width) + x;
          const int half = 1 + static_cast<int>(Hash(x, y, (round * 3) + channel) % windows[i]);
          const double code = static_cast<double>(file[i]) / 512.;
          const double mean = static_cast<double>(box(sums, x, y, half)) / (512. * ((2 * half) + 1) * ((2 * half) + 1));
          filtered[i] = code + std::clamp(mean - code, -2. * scale, 2. * scale);
        }
      }
      for (size_t i = 0; i < value.size(); ++i) value[i] = std::llrint(filtered[i] * 512.);
    }
    const auto code_at = [&](int x, int y) { return static_cast<int>(file[from(x, y)] / 512); };
    const auto steep = [&](int x, int y) {
      const int across = code_at(x + 1, y - 1) + (2 * code_at(x + 1, y)) + code_at(x + 1, y + 1) - code_at(x - 1, y - 1) - (2 * code_at(x - 1, y)) - code_at(x - 1, y + 1);
      const int down = code_at(x - 1, y + 1) + (2 * code_at(x, y + 1)) + code_at(x + 1, y + 1) - code_at(x - 1, y - 1) - (2 * code_at(x, y - 1)) - code_at(x + 1, y - 1);
      return std::sqrt(static_cast<double>((across * across) + (down * down))) > 12. * scale;
    };
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        const size_t i = (static_cast<size_t>(y) * width) + x;
        const double code = static_cast<double>(file[i]) / 512.;
        const double noise = (Hash(x, y, rounds * 3) * (2. / 4294967296.)) - 1.;
        int around = 0;
        for (int at = 0; at < 9; ++at) around += steep(x + (at % 3) - 1, y + (at / 3) - 1) ? 1 : 0;
        const double change = std::clamp(filtered[i] + (GRAINS[level] * noise) - code, -2. * scale, 2. * scale);
        result[i][channel] = {.code = (around >= 5) ? code : (code + change), .texture = around >= 5};
      }
    }
  }
  return result;
}

// A glow of whole codes with 4 x 4 blocks, thin clouds, stars and a wall: every branch of the filter. It closes along x.
Picture MadeSky(UINT width, UINT height) {
  Picture picture = {.width = width, .height = height, .texels = std::vector<Texel>(size_t{width} * height)};
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const double turn = 2. * std::numbers::pi * x / width;
      const double glow = std::cos(turn - 1.) * std::exp(-double(y) / height);
      const double cloud = (y > height / 2) ? 3. * std::sin((9. * turn) + (y * 0.05)) * std::sin(y * 0.11) : 0.;
      const double block = (int(Hash(x / 4, y / 4, 77) % 5) - 2) * 0.7;
      const bool star = Hash(x / 2, y / 2, 5) % 997 == 0;
      const bool wall = (y > height - 40) && ((x / 6) % 2 == 0);
      const std::array<double, 3> codes = {90. + (60. * glow) + cloud + block, 110. + (45. * glow) + cloud, 150. + (30. * glow) + cloud - block};
      for (int channel = 0; channel < 3; ++channel) {
        picture.texels[(size_t{y} * width) + x][channel] = static_cast<uint8_t>(std::clamp(std::lround(codes[channel] + (star ? 90. : 0.) - (wall ? 40. : 0.)), 0l, 255l));
      }
      picture.texels[(size_t{y} * width) + x][3] = static_cast<uint8_t>(Hash(x, y, 9));
    }
  }
  return picture;
}

// `view`: the picture as the game's view gives it (the planted "view").
double WorstOff(const Result& result, const std::vector<std::array<Expected, 3>>& expected, bool srgb, const Result& view) {
  double worst = 0.;
  for (size_t i = 0; i < expected.size(); ++i) {
    for (int channel = 0; channel < 3; ++channel) {
      const auto [code, texture] = expected[i][channel];
      const uint16_t half = result.texels[i][channel];
      if (texture) {
        worst = std::max(worst, std::abs(FromHalf(half) - FromHalf(view.texels[i][channel])) / (Stored(code + 0.5, srgb) - Stored(code - 0.5, srgb)));
      } else {
        worst = std::max(worst, Off(half, code, srgb));
      }
    }
  }
  return worst;
}

// B4: the worst step over the limit, and alpha's worst difference.
std::array<double, 2> OverLimit(const Result& result, const Picture& picture, double limit) {
  std::array<double, 2> worst = {0., 0.};
  for (size_t i = 0; i < picture.texels.size(); ++i) {
    for (int channel = 0; channel < 3; ++channel) {
      const double code = picture.texels[i][channel];
      const double value = FromHalf(result.texels[i][channel]);
      worst[0] = std::max({worst[0], Encode(std::max(0., value - HalfStep(value))) - code - limit, code - limit - Encode(value + HalfStep(value))});
    }
    const double alpha = picture.texels[i][3] / 255.;
    worst[1] = std::max(worst[1], std::abs(FromHalf(result.texels[i][3]) - alpha) - HalfStep(alpha));
  }
  return worst;
}

void Forms() {
  const Picture picture = MadeSky(1100, 700);
  constexpr DXGI_FORMAT SRGB = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
  std::vector<std::array<Expected, 3>> file(picture.texels.size());
  for (size_t i = 0; i < file.size(); ++i) {
    for (int channel = 0; channel < 3; ++channel) file[i][channel].code = picture.texels[i][channel];
  }
  BindSampler(D3D11_TEXTURE_ADDRESS_WRAP);
  const Result view = Clean(picture, SRGB, 2, 1, "view");
  const double view_off = WorstOff(view, file, true, view);
  Bar(view_off <= 0.5, std::format("B1 the game's view on this card: {:.4f} codes off the formula (D3D allows 0.5)", view_off));
  for (const bool wraps : {true, false}) {
    BindSampler(wraps ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP);
    for (const int rounds : {1, 2}) {
      for (const int level : {1, 2, 3}) {
        if (!wraps && level != 2) continue;
        const Result result = Clean(picture, SRGB, level, rounds);
        const double worst = WorstOff(result, Port(picture, level, rounds, wraps), true, view);
        const auto [over, alpha] = OverLimit(result, picture, level + 1.);
        const std::string name = std::format("level {}, {} round(s), x {}", level, rounds, wraps ? "repeats" : "clamps");
        Bar(worst <= 0.01, std::format("B1 {}: the port to {:.4f} codes", name, worst));
        Bar(over <= 0.01 && alpha <= 0., std::format("B4 {}: {:.4f} codes over the limit, alpha {:.6f} off", name, std::max(0., over), std::max(0., alpha)));
      }
    }
  }
  BindSampler(D3D11_TEXTURE_ADDRESS_WRAP);
  const auto port = Port(picture, 2, 2, true);
  for (const char* fault : {"n", "border", "whole", "formula"}) {
    const double worst = WorstOff(Clean(picture, SRGB, 2, 2, fault), port, true, view);
    Bar(worst > 0.01, std::format("MUST FAIL B1, planted {}: {:.4f} codes", fault, worst));
  }
  const double grain_over = OverLimit(Clean(picture, SRGB, 2, 2, "grain_last"), picture, 3.)[0];
  Bar(grain_over > 0.01, std::format("MUST FAIL B4, planted grain_last: {:.4f} codes over the limit", grain_over));

  // B5 (a).
  Picture turned = picture;
  for (UINT y = 0; y < picture.height; ++y) {
    for (UINT x = 0; x < picture.width; ++x) {
      turned.texels[(size_t{y} * picture.width) + ((x + (picture.width / 2)) % picture.width)] = picture.texels[(size_t{y} * picture.width) + x];
    }
  }
  const auto turned_apart = [&](const Result& straight, const Result& result) {
    size_t apart = 0;
    for (UINT y = 0; y < picture.height; ++y) {
      for (UINT x = 0; x < picture.width; ++x) {
        apart += (result.texels[(size_t{y} * picture.width) + ((x + (picture.width / 2)) % picture.width)] != straight.texels[(size_t{y} * picture.width) + x]) ? 1 : 0;
      }
    }
    return apart;
  };
  const Result straight = Clean(picture, SRGB, 2, 2);
  size_t apart = turned_apart(straight, Clean(turned, SRGB, 2, 2, "turned"));
  Bar(apart == 0, std::format("B5a the sky turned by half its width: {} texels apart", apart));
  BindSampler(D3D11_TEXTURE_ADDRESS_CLAMP);
  apart = turned_apart(Clean(picture, SRGB, 2, 2), Clean(turned, SRGB, 2, 2, "turned"));
  Bar(apart != 0, std::format("MUST FAIL B5a, x clamps: {} texels apart", apart));
  BindSampler(D3D11_TEXTURE_ADDRESS_WRAP);

  // B5 (b).
  const Result unorm_view = Clean(picture, DXGI_FORMAT_R8G8B8A8_UNORM, 2, 1, "view");
  double worst = WorstOff(Clean(picture, DXGI_FORMAT_R8G8B8A8_UNORM, 2, 2), port, false, unorm_view);
  Bar(worst <= 0.01, std::format("B5b the same bytes as a UNORM view: {:.4f} codes", worst));
  worst = WorstOff(Clean(picture, DXGI_FORMAT_R8G8B8A8_UNORM, 2, 2, "decode"), port, false, unorm_view);
  Bar(worst > 0.01, std::format("MUST FAIL B5b, the UNORM view decoded: {:.4f} codes", worst));

  // B5 (c).
  for (const bool srgb : {true, false}) {
    const Result same = Clean(picture, srgb ? SRGB : DXGI_FORMAT_R8G8B8A8_UNORM, 2, 2, "no_change", 11);
    worst = WorstOff(same, file, srgb, view);
    Bar(worst <= 0.01 && same.levels == 11, std::format("B5c no change, {} view: {:.4f} codes, {} mips of 11", srgb ? "sRGB" : "UNORM", worst, same.levels));
  }
}

ULONG DeviceReferences() {
  device->AddRef();
  return device->Release();
}

using DrawContext = action::CommandContext<action::DrawArguments>;

void Life() {
  SetHost(2, "");
  const Picture picture = MadeSky(700, 600);
  const Picture second = MadeSky(520, 300);
  const auto view = GameView(picture, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 3);
  auto second_view = GameView(second, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
  mock::Device mock_device;
  mock_device.native = device;
  mock::CommandList list;
  list.native = context;
  list.owner = &mock_device;
  constexpr sky::SkyDraw DRAW = {.shader_hash = 1, .view_slot = 2, .sampler_slot = 0};
  DrawContext command = {.cmd_list = &list, .callback_data = &DRAW};
  const auto bound = [] {
    ComPtr<ID3D11ShaderResourceView> now;
    context->PSGetShaderResources(DRAW.view_slot, 1, &now);
    return now;
  };
  context->PSSetShaderResources(DRAW.view_slot, 1, view.GetAddressOf());
  const ULONG references = DeviceReferences();

  // Frame by frame through the draw's callback: the game's view until the copy is whole, the copy for the draw, the game's behind it.
  level_row = 2.f;
  int swapped_frames = 0;
  bool put_back = true;
  for (int frame = 0; frame < 8; ++frame) {
    const auto result = sky::OnSkyDraw(command);
    swapped_frames += (bound() != view) ? 1 : 0;
    if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
    put_back = put_back && bound() == view;
    EndFrame();
  }
  Bar(swapped_frames == 5 && put_back, std::format("B6 700 x 600 in 4 tiles: the copy in {} of 8 frames (5: from the 4th on), the game's view behind each draw {}", swapped_frames, put_back));
  level_row = 0.f;
  const auto off = sky::OnSkyDraw(command);
  Bar(off.finalize_callback == nullptr && bound() == view, "B6 Off: the game's own view in the next frame");
  EndFrame();
  Bar(DeviceReferences() == references, std::format("B6 Off: every object of ours gone ({} references, {} before)", DeviceReferences(), references));

  // A level change keeps the old copy until the new one is whole; 100 of them, then a sky that is not drawn at Off.
  ComPtr<ID3D11ShaderResourceView> clean;
  DrawUntilClean(view.Get(), 1, &clean);
  ComPtr<ID3D11ShaderResourceView> low = clean;
  level_row = 3.f;
  bool kept = true;
  for (int frame = 0; frame < 3; ++frame) {
    kept = kept && sky::CleanView(context.Get(), view.Get(), 0, 3) == low;
    EndFrame();
  }
  Bar(kept && sky::CleanView(context.Get(), view.Get(), 0, 3) != low, "B6 Low to High: Low until High is whole, then High");
  EndFrame();
  for (int change = 0; change < 100; ++change) {
    level_row = static_cast<float>(1 + (change % 3));
    sky::CleanView(context.Get(), view.Get(), 0, 1 + (change % 3));
    EndFrame();
  }
  DrawUntilClean(second_view.Get(), 2, &clean);
  size_t copies = 0;
  for (const auto& known : sky::internal::state.pictures) copies += known->shown.view ? 1 : 0;
  Bar(copies == 2, std::format("B6 two skies at once: {} copies", copies));
  clean.Reset();
  low.Reset();
  level_row = 0.f;
  EndFrame();
  Bar(DeviceReferences() == references, std::format("B6 100 changes, Off with a sky not drawn: {} references, {} before", DeviceReferences(), references));

  // A sky's texture ends on another thread; its address is another texture's later.
  DrawUntilClean(second_view.Get(), 2, &clean);
  clean.Reset();
  ComPtr<ID3D11Resource> ended;
  second_view->GetResource(&ended);
  const ID3D11Resource* address = ended.Get();
  ended.Reset();
  std::thread([&] { second_view.Reset(); }).join();
  context->ClearState();
  context->Flush();
  EndFrame();
  Bar(sky::internal::state.pictures.empty(), std::format("B6 a texture ended on another thread: {} records left", sky::internal::state.pictures.size()));
  bool used_again = false;
  bool old_copy = false;
  std::vector<ComPtr<ID3D11ShaderResourceView>> others;
  for (int i = 0; i < 40 && !used_again; ++i) {
    others.push_back(GameView(second, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB));
    ComPtr<ID3D11Resource> other;
    others.back()->GetResource(&other);
    used_again = other.Get() == address;
    old_copy = old_copy || sky::CleanView(context.Get(), others.back().Get(), 0, 2) != nullptr;
    EndFrame();
  }
  Bar(!old_copy, std::format("B6 new textures ({} of them, the old address among them: {}) start without a copy", others.size(), used_again));
  others.clear();
  level_row = 0.f;
  EndFrame();

  // No video memory: the game's picture and one line, however often it is asked; with room again the copy comes with the row left alone.
  SetHost(2, "");
  log_lines.clear();
  const UINT64 kept_free = std::exchange(sky::memory_kept_free, UINT64{1} << 60);
  level_row = 2.f;
  bool none = true;
  constexpr int NEXT_TRY = static_cast<int>(sky::FRAMES_TO_NEXT_TRY);
  for (int frame = 0; frame < (2 * NEXT_TRY) + 10; ++frame) {
    none = none && !sky::CleanView(context.Get(), view.Get(), 0, 2);
    EndFrame();
  }
  sky::memory_kept_free = kept_free;
  Bar(none && log_lines.size() == 1, std::format("B6 no video memory, asked three times: the game's view, {} line(s) in the log", log_lines.size()));
  int waited = 0;
  while (waited < 2 * NEXT_TRY && !sky::CleanView(context.Get(), view.Get(), 0, 2)) {
    EndFrame();
    ++waited;
  }
  EndFrame();
  Bar(waited >= 4 && waited <= NEXT_TRY + 4, std::format("B6 room again: the copy after {} frames, the row left alone (at most {})", waited, NEXT_TRY + 4));
  level_row = 0.f;
  EndFrame();
  DrawUntilClean(view.Get(), 2, &clean);
  clean.Reset();
  sky::internal::OnDestroyDevice(&mock_device);
  Bar(sky::internal::state.pictures.empty() && !sky::internal::state.work.sums, "B6 the device's end: nothing kept");
}

// What a tile's pass could leave changed.
struct Bindings {
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11ShaderResourceView> view;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 4> targets;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11RenderTargetView> render_target;
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11Predicate> predicate;
  BOOL predicate_value = FALSE;
  ComPtr<ID3D11ShaderResourceView> pixel_view;
  bool operator==(const Bindings&) const = default;
};
Bindings Bound() {
  Bindings now;
  context->CSGetShader(&now.shader, nullptr, nullptr);
  context->CSGetShaderResources(0, 1, &now.view);
  for (UINT slot = 0; slot < now.targets.size(); ++slot) context->CSGetUnorderedAccessViews(slot, 1, &now.targets[slot]);
  context->CSGetConstantBuffers(0, 1, &now.constants);
  context->CSGetSamplers(0, 1, &now.sampler);
  context->OMGetRenderTargets(1, &now.render_target, &now.depth);
  context->GetPredication(&now.predicate, &now.predicate_value);
  context->PSGetShaderResources(0, 1, &now.pixel_view);
  return now;
}

void StateKept() {
  SetHost(2, "");
  const Picture picture = MadeSky(700, 600);
  const auto view = GameView(picture, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 4);
  // The game's own: a shader, a view, four buffers written, constants, a render target with depth, a predicate that skips.
  const auto code = Compile(repository / "src/games/twattila/depth_levels.cs_5_0.hlsl", "cs_5_0", false, "");
  ComPtr<ID3D11ComputeShader> shader;
  device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader);
  context->CSSetShader(shader.Get(), nullptr, 0);
  const auto other_view = GameView(MadeSky(8, 8), DXGI_FORMAT_R8G8B8A8_UNORM);
  context->CSSetShaderResources(0, 1, other_view.GetAddressOf());
  for (UINT slot = 0; slot < 4; ++slot) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = 64, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11UnorderedAccessView> target;
    device->CreateBuffer(&desc, nullptr, &buffer);
    device->CreateUnorderedAccessView(buffer.Get(), nullptr, &target);
    context->CSSetUnorderedAccessViews(slot, 1, target.GetAddressOf(), nullptr);
  }
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 16, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> constants;
  device->CreateBuffer(&constants_desc, nullptr, &constants);
  context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
  D3D11_TEXTURE2D_DESC target_desc = {.Width = 16, .Height = 16, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                      .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> render_target;
  device->CreateTexture2D(&target_desc, nullptr, &texture);
  device->CreateRenderTargetView(texture.Get(), nullptr, &render_target);
  target_desc.Format = DXGI_FORMAT_D32_FLOAT;
  target_desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11DepthStencilView> depth;
  device->CreateTexture2D(&target_desc, nullptr, &depth_texture);
  device->CreateDepthStencilView(depth_texture.Get(), nullptr, &depth);
  context->OMSetRenderTargets(1, render_target.GetAddressOf(), depth.Get());
  BindSampler(D3D11_TEXTURE_ADDRESS_WRAP);
  context->PSSetShaderResources(0, 1, view.GetAddressOf());
  const D3D11_QUERY_DESC predicate_desc = {.Query = D3D11_QUERY_OCCLUSION_PREDICATE};
  ComPtr<ID3D11Predicate> predicate;
  device->CreatePredicate(&predicate_desc, &predicate);
  context->Begin(predicate.Get());
  context->End(predicate.Get());
  BOOL passed = TRUE;
  while (context->GetData(predicate.Get(), &passed, sizeof(passed), 0) == S_FALSE) Sleep(0);
  context->SetPredication(predicate.Get(), FALSE);  // nothing was drawn: every draw and dispatch is skipped

  const Bindings before = Bound();
  bool same = true;
  ComPtr<ID3D11ShaderResourceView> clean;
  for (int frame = 0; frame < 4; ++frame) {
    clean = sky::CleanView(context.Get(), view.Get(), 0, 2);
    same = same && Bound() == before;
    EndFrame();
  }
  Bar(same, "B7 the context's state after each tile and after the mips is the game's");
  context->SetPredication(nullptr, FALSE);
  double worst = 99.;
  if (clean) {
    const Result copy = Read(clean.Get());
    BindSampler(D3D11_TEXTURE_ADDRESS_WRAP);
    worst = WorstOff(copy, Port(picture, 2, 2, true), true, Clean(picture, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 2, 1, "view"));
  }
  Bar(worst <= 0.01, std::format("B7 the pass ran behind the game's predicate: the port to {:.4f} codes", worst));
  context->ClearState();
}

void Writes() {
  SetHost(2, "");
  BindSampler(D3D11_TEXTURE_ADDRESS_WRAP);
  const Picture picture = MadeSky(700, 600);
  Picture weather = picture;
  for (Texel& texel : weather.texels) texel = {uint8_t(255 - texel[0]), texel[2], uint8_t(texel[1] / 2), texel[3]};
  const auto fresh = Clean(weather, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 2, 2);
  const auto view = GameView(picture, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
  ComPtr<ID3D11Resource> resource;
  view->GetResource(&resource);
  const reshade::api::resource handle = {reinterpret_cast<uint64_t>(resource.Get())};
  mock::Device mock_device;
  mock_device.native = device;
  mock::CommandList immediate;
  immediate.native = context;
  immediate.owner = &mock_device;
  ComPtr<ID3D11ShaderResourceView> clean;

  DrawUntilClean(view.Get(), 2, &clean);
  sky::internal::OnUpdateTexture(&mock_device, {}, handle, 0, nullptr);
  context->UpdateSubresource(resource.Get(), 0, nullptr, weather.texels.data(), weather.width * 4, 0);
  Bar(!sky::CleanView(context.Get(), view.Get(), 0, 2), "B9 written on the immediate context: the game's view at once");
  EndFrame();
  DrawUntilClean(view.Get(), 2, &clean);
  Bar(Read(clean.Get()).texels == fresh.texels, "B9 then a copy equal to a fresh one");

  // A copy half made when a deferred context's list, recorded before, is run.
  context->UpdateSubresource(resource.Get(), 0, nullptr, picture.texels.data(), picture.width * 4, 0);
  sky::internal::OnUpdateTexture(&mock_device, {}, handle, 0, nullptr);
  mock::CommandList deferred;
  deferred.owner = &mock_device;
  device->CreateDeferredContext(0, &deferred.native);
  const auto source_view = GameView(weather, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
  ComPtr<ID3D11Resource> source;
  source_view->GetResource(&source);
  sky::internal::OnCopyResource(&deferred, {}, handle);
  deferred.native->CopyResource(resource.Get(), source.Get());
  ComPtr<ID3D11CommandList> recorded;
  deferred.native->FinishCommandList(FALSE, &recorded);
  mock::CommandList finished;  // ReShade's command list of the recorded one
  finished.owner = &mock_device;
  finished.native = reinterpret_cast<ID3D11DeviceContext*>(recorded.Get());
  sky::internal::OnExecuteList(&finished, &deferred);
  DrawUntilClean(view.Get(), 2, &clean);
  Bar(Read(clean.Get()).texels != fresh.texels, "B9 a list only recorded: the copy of the picture as it is");
  sky::internal::OnExecuteList(&immediate, &finished);
  context->ExecuteCommandList(recorded.Get(), TRUE);
  Bar(!sky::CleanView(context.Get(), view.Get(), 0, 2), "B9 the list run: the game's view at once");
  EndFrame();
  DrawUntilClean(view.Get(), 2, &clean);
  Bar(Read(clean.Get()).texels == fresh.texels, "B9 then a copy equal to a fresh one");
}

ComPtr<ID3D11VertexShader> FullScreenTriangle() {
  constexpr char TRIANGLE[] = "void main(uint id : SV_VertexID, out float4 p : SV_Position, out float2 uv : TEXCOORD0) {"
                              " uv = float2((id << 1) & 2, id & 2); p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }";
  ComPtr<ID3DBlob> code;
  D3DCompile(TRIANGLE, sizeof(TRIANGLE) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr);
  ComPtr<ID3D11VertexShader> shader;
  device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader);
  return shader;
}

// A smooth sky, kept as whole codes as a file is, cleaned and drawn larger onto an 8-bit target, `gain` output codes for one of the file's.
// Its stairs = the target less the smooth sky, against the stairs that sky makes there by itself: 1 = all of them, 0 = none (what stands
// beside them, the noise, falls out of the sum).
void Stairs() {
  constexpr UINT WIDTH = 2048;
  constexpr UINT HEIGHT = 512;
  constexpr double FIRST_TEXEL = 100.;  // the drawn part's, each way: far from the picture's edges
  constexpr char PIXEL[] = R"(
#include "./output_dither.hlsli"
Texture2D<float4> sky : register(t0);
SamplerState linear_sampler : register(s0);
cbuffer Draw : register(b0) { float first_texel; float pixels_a_texel; float gain; float bare; float dither; float3 unused; };
float4 main(float4 position : SV_Position) : SV_Target {
  const float2 at = first_texel + position.xy / pixels_a_texel;
  float2 size;
  sky.GetDimensions(size.x, size.y);
  const float3 meant = 100.f + (at.x - 0.5f) / 36.3f + (at.y - 0.5f) / 181.f + float3(0.f, 1.f, 2.f) / 3.f;
  const float3 codes = (bare != 0.f) ? meant : sky.SampleLevel(linear_sampler, at / size, 0.f).rgb * 255.f;
  const float3 shown = (60.f + gain * (codes - 100.f)) / 255.f;
  // Whole codes from here: a target may round up to 0.6 code away (Direct3D 11.3 specification, 3.2.3.6), and NVIDIA's cuts to 1/4096 first.
  return float4(round((shown + dither * OutputDither(uint2(position.xy), shown) / 255.f) * 255.f) / 255.f, 1.f);
}
)";
  const auto meant = [](double x, double y, int channel) { return 100. + (x / 36.3) + (y / 181.) + (channel / 3.); };
  Picture picture = {.width = 1900, .height = 640, .texels = std::vector<Texel>(size_t{1900} * 640)};
  for (UINT y = 0; y < picture.height; ++y) {
    for (UINT x = 0; x < picture.width; ++x) {
      Texel& texel = picture.texels[(size_t{y} * picture.width) + x];
      for (int channel = 0; channel < 3; ++channel) texel[channel] = static_cast<uint8_t>(std::lround(meant(x, y, channel)));
    }
  }
  Includes includes(repository / "src/games/twattila/output_dither.hlsli");
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(PIXEL, sizeof(PIXEL) - 1, "stairs", nullptr, &includes, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    Bar(false, std::string("S the draw's shader: ") + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not compiled"));
    return;
  }
  const auto vertex_shader = FullScreenTriangle();
  ComPtr<ID3D11PixelShader> pixel_shader;
  device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &pixel_shader);
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                     .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  device->CreateTexture2D(&desc, nullptr, &texture);
  device->CreateRenderTargetView(texture.Get(), nullptr, &target);

  // What Pharaoh's own SDR curve makes of one code of its battle skies: 0.7 to 2.
  constexpr std::array<double, 4> GAINS = {0.7, 1., 1.5, 2.};
  // Of the stairs, for each gain. `sky_view` null: the smooth sky itself.
  const auto left = [&](ID3D11ShaderResourceView* sky_view, double pixels_a_texel, bool dither) {
    std::array<double, 4> shares = {};
    for (size_t i = 0; i < GAINS.size(); ++i) {
      const std::array<float, 8> numbers = {float(FIRST_TEXEL), float(pixels_a_texel), float(GAINS[i]), (sky_view == nullptr) ? 1.f : 0.f, dither ? 1.f : 0.f};
      const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(numbers), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA content = {.pSysMem = numbers.data()};
      ComPtr<ID3D11Buffer> constants;
      device->CreateBuffer(&constants_desc, &content, &constants);
      const D3D11_VIEWPORT viewport = {.Width = WIDTH, .Height = HEIGHT, .MaxDepth = 1.f};
      BindSampler(D3D11_TEXTURE_ADDRESS_CLAMP);
      context->RSSetViewports(1, &viewport);
      context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->PSSetShader(pixel_shader.Get(), nullptr, 0);
      context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
      context->PSSetShaderResources(0, 1, &sky_view);
      context->Draw(3, 0);
      context->ClearState();
      const auto shown = ReadTexels<Texel>(texture.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
      double together = 0.;
      double alone = 0.;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          for (int channel = 0; channel < 3; ++channel) {
            const double wanted = 60. + (GAINS[i] * (meant(FIRST_TEXEL + ((x + 0.5) / pixels_a_texel) - 0.5, FIRST_TEXEL + ((y + 0.5) / pixels_a_texel) - 0.5, channel) - 100.));
            const double stairs = std::round(wanted) - wanted;
            together += (shown[(size_t{y} * WIDTH) + x][channel] - wanted) * stairs;
            alone += stairs * stairs;
          }
        }
      }
      shares[i] = together / alone;
    }
    return shares;
  };
  struct Arm {
    const char* name = "";
    int level = 0;
    const char* planted = "";
    ComPtr<ID3D11ShaderResourceView> view;
  };
  std::array<Arm, 5> arms = {{{.name = "Off", .view = GameView(picture, DXGI_FORMAT_R8G8B8A8_UNORM)},
                              {.name = "Low", .level = 1},
                              {.name = "Medium", .level = 2},
                              {.name = "High", .level = 3},
                              {.name = "Medium without its grain", .level = 2, .planted = "no_grain"}}};
  BindSampler(D3D11_TEXTURE_ADDRESS_CLAMP);
  for (Arm& arm : std::span(arms).subspan(1)) {
    SetHost(2, arm.planted);
    DrawUntilClean(arms.front().view.Get(), arm.level, &arm.view);
  }
  // Pixels a texel: 1.3 as a Pharaoh sky of 8192 x 2048 stands on a recorded 4K screen, 2.2 and 4.5 for smaller pictures or a closer view.
  for (const double pixels_a_texel : {1.3, 2.2, 4.5}) {
    const auto bare = left(nullptr, pixels_a_texel, false);
    const auto dithered = left(nullptr, pixels_a_texel, true);
    Bar(std::ranges::min(bare) >= 0.98 && std::ranges::max(bare) <= 1.02, std::format("S {} pixels a texel, a smooth sky by itself: {:.3f} / {:.3f} / {:.3f} / {:.3f} of the stairs seen", pixels_a_texel, bare[0], bare[1], bare[2], bare[3]));
    Bar(std::ranges::all_of(dithered, [](double share) { return std::abs(share) <= 0.02; }),
        std::format("S {} pixels a texel, the smooth sky behind NVIDIA's dither: {:.3f} / {:.3f} / {:.3f} / {:.3f}", pixels_a_texel, dithered[0], dithered[1], dithered[2], dithered[3]));
    std::map<std::string, std::array<double, 4>> shares;
    for (const Arm& arm : arms) {
      const auto& share = shares[arm.name] = left(arm.view.Get(), pixels_a_texel, false);
      std::printf("REPORT S 8-bit stairs left at %.1f pixels a texel, 0.7 / 1 / 1.5 / 2 output codes a file code: %.2f / %.2f / %.2f / %.2f %s\n", pixels_a_texel, share[0], share[1], share[2], share[3], arm.name);
    }
    Bar(std::abs(shares["Medium"][1]) < std::abs(shares["Medium without its grain"][1]), std::format("S {} pixels a texel: the grain hides some of the stairs", pixels_a_texel));
  }
}

// Pharaoh's vignette over a target of its own: a full-screen triangle, no blending, cleared to 9.
void Vignette() {
  constexpr UINT SIDE = 512;
  const std::filesystem::path path = repository / "src/games/twpharaohdynasties/shaders/vignette00_0x424EEBCC.ps_5_0.hlsl";
  const auto pixel_code = Compile(path, "ps_5_0", false, "");
  const auto vertex_shader = FullScreenTriangle();
  ComPtr<ID3D11PixelShader> pixel_shader;
  device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, &pixel_shader);
  const auto draw = [&](float row) {
    // lense_flare_PS: strength .5, falloff 1.5, the whole screen.
    const std::array<float, 12> game = {0.f, 0.f, 0.f, 0.5f, 1.5f, 0.f, 0.f, 0.f, 1.f / SIDE, 0.f, 1.f / SIDE, 0.f};
    ShaderInjectData injection = {};
    injection.vignette = 1.f;
    injection.sky_deband = row;
    std::vector<uint8_t> padded((sizeof(injection) + 15) / 16 * 16);
    std::memcpy(padded.data(), &injection, sizeof(injection));
    const auto constants = [&](const void* data, size_t bytes, UINT slot) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA content = {.pSysMem = data};
      ComPtr<ID3D11Buffer> buffer;
      device->CreateBuffer(&desc, &content, &buffer);
      context->PSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
    };
    constants(game.data(), sizeof(game), 0);
    constants(padded.data(), padded.size(), 13);
    const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                       .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateTexture2D(&desc, nullptr, &texture);
    device->CreateRenderTargetView(texture.Get(), nullptr, &target);
    device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    constexpr std::array<float, 4> NINE = {9.f, 9.f, 9.f, 9.f};
    context->ClearRenderTargetView(target.Get(), NINE.data());
    const D3D11_VIEWPORT viewport = {.Width = SIDE, .Height = SIDE, .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->Draw(3, 0);
    context->ClearState();
    return Read(view.Get());
  };
  const Result off = draw(0.f);
  const Result on = draw(2.f);
  size_t left_out = 0;
  size_t apart = 0;
  double least_drawn = 9.;
  double most_added = 0.;
  for (size_t i = 0; i < off.texels.size(); ++i) {
    const double alpha = FromHalf(off.texels[i][3]);
    if (alpha == 9.) {
      ++left_out;
      most_added = std::max(most_added, FromHalf(on.texels[i][3]));
    } else {
      least_drawn = std::min(least_drawn, alpha);
      apart += (off.texels[i] != on.texels[i]) ? 1 : 0;
    }
  }
  Bar(left_out > 1000 && least_drawn >= 0.0039 && least_drawn < 0.0041,
      std::format("V Off: the game's way out for {} pixels, the first one drawn darkens by {:.5f} (1 / 255 = .00392)", left_out, least_drawn));
  Bar(apart == 0 && most_added > 0.0035 && most_added < 0.0041, std::format("V on: those pixels darken by up to {:.5f}, the others are the same ({} apart)", most_added, apart));
}

void Time() {
  SetHost(2, "");
  BindSampler(D3D11_TEXTURE_ADDRESS_WRAP);
  const auto view = GameView(MadeSky(4096, 1024), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 13);
  const auto query = [](D3D11_QUERY kind) {
    const D3D11_QUERY_DESC desc = {.Query = kind};
    ComPtr<ID3D11Query> made;
    device->CreateQuery(&desc, &made);
    return made;
  };
  const auto disjoint = query(D3D11_QUERY_TIMESTAMP_DISJOINT);
  const auto first = query(D3D11_QUERY_TIMESTAMP);
  const auto last = query(D3D11_QUERY_TIMESTAMP);
  ComPtr<ID3D11ShaderResourceView> clean;
  context->Begin(disjoint.Get());
  context->End(first.Get());
  const int frames = DrawUntilClean(view.Get(), 2, &clean);
  context->End(last.Get());
  context->End(disjoint.Get());
  D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
  UINT64 from = 0;
  UINT64 to = 0;
  while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) == S_FALSE) Sleep(1);
  while (context->GetData(first.Get(), &from, sizeof(from), 0) == S_FALSE) Sleep(1);
  while (context->GetData(last.Get(), &to, sizeof(to), 0) == S_FALSE) Sleep(1);
  std::printf("REPORT T 4096 x 1024, two rounds: %d frames, %.2f ms of the card in all (other programs run beside it)\n", frames, double(to - from) * 1000. / double(clock.Frequency));
  Bar(frames == 16, "T one tile of 512 x 512 a frame");
}

int CleanFiles(const char* list) {
  std::ifstream lines(list);
  std::string in;
  std::string out;
  std::string planted;
  int level = 0;
  uint32_t rounds = 0;
  int srgb = 0;
  while (lines >> in >> out >> level >> rounds >> srgb >> planted) {
    const std::string file = ReadText(in);
    const auto word = [&](size_t at) {
      uint32_t value = 0;
      std::memcpy(&value, file.data() + at, sizeof(value));
      return value;
    };
    if (file.size() < 148) return 3;
    const bool bc7 = file.compare(84, 4, "DX10") == 0;
    const DXGI_FORMAT format = bc7 ? (srgb != 0 ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_BC7_UNORM) : (srgb != 0 ? DXGI_FORMAT_BC1_UNORM_SRGB : DXGI_FORMAT_BC1_UNORM);
    const D3D11_TEXTURE2D_DESC desc = {.Width = word(16), .Height = word(12), .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA content = {.pSysMem = file.data() + (bc7 ? 148 : 128), .SysMemPitch = desc.Width / 4 * (bc7 ? 16u : 8u)};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    if (FAILED(device->CreateTexture2D(&desc, &content, &texture)) || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &view))) return 3;
    SetHost(rounds, (planted == "-") ? "" : planted);
    BindSampler(D3D11_TEXTURE_ADDRESS_CLAMP);  // a piece of a sky: no way around
    ComPtr<ID3D11ShaderResourceView> clean;
    DrawUntilClean(view.Get(), level, &clean);
    const Result result = Read(clean.Get());
    std::ofstream(out, std::ios::binary).write(reinterpret_cast<const char*>(result.texels.data()), static_cast<std::streamsize>(result.texels.size() * sizeof(Halves)));
    std::printf("%u x %u %s\n", desc.Width, desc.Height, out.c_str());
  }
  return (failures == 0) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  repository = argv[1];
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  const auto adapter = tw_test::Adapter();
  const auto make = [&](UINT flags) {
    return D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context);
  };
  const bool debug = SUCCEEDED(make(D3D11_CREATE_DEVICE_DEBUG));
  if (!debug && FAILED(make(0))) return 2;
  if (argc == 3) return CleanFiles(argv[2]);

  Forms();
  Life();
  StateKept();
  Writes();
  Stairs();
  Vignette();
  Time();

  ComPtr<ID3D11InfoQueue> messages;
  if (debug && SUCCEEDED(device.As(&messages))) {
    size_t errors = 0;
    for (UINT64 i = 0; i < messages->GetNumStoredMessages(); ++i) {
      SIZE_T bytes = 0;
      messages->GetMessage(i, nullptr, &bytes);
      std::vector<uint8_t> storage(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
      messages->GetMessage(i, message, &bytes);
      if (message->Severity > D3D11_MESSAGE_SEVERITY_ERROR) continue;
      if (++errors <= 5) std::printf("  D3D11: %s\n", message->pDescription);
    }
    Bar(errors == 0, std::format("the debug layer: {} errors", errors));
  } else {
    std::printf("REPORT no D3D11 debug layer on this PC\n");
  }
  std::printf("%s: %d failure(s)\n", (failures == 0) ? "SKY CLEAN PASS" : "SKY CLEAN FAIL", failures);
  return (failures == 0) ? 0 : 1;
}
