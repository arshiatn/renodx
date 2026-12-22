// Attila's PsychoV30 / V31 / V35 (attila.hlsl) against broken colours, this tree's shaders beside the base's: the same
// tree without twattila/shared.h's `#define isnan` (run.ps1). fxc takes some values for never NaN (one read from a texture
// is) and drops isnan there (X3577), so Attila's guards test the bits (renodx::math::IsNaN).
// Colours: normal (within FP16: random over 2^-24 to 2^16 with every sign, greys, primaries, zeros, the ends), huge
// (finite, past FP16) and broken (every mix of NaN, +infinity and -infinity with normal and huge values).
// A. This tree: no output is NaN or infinite, whatever the colour.
// B. This tree: every normal colour's output is the base's, bit for bit.
// C. This tree: a NaN is handled. V30 alone takes a NaN channel as 0 (its ZeroNaN): the output of the same colour with 0
//    there. V31 and V35 alone, and the whole pass: black.
// D. CONTROL: the base fails C.
// E. This tree: an infinity is no NaN. A colour with one and no NaN gives the base's bits. V31 alone at low sliders may
//    give black instead: there the curve makes a NaN of it, which the base on an RTX 5090 lights at mid gray.
// attila.exe <tree cso folder> <base cso folder>; exit code 0 when every check holds.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "../../src/games/twattila/shared.h"
#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;
using Float4 = std::array<float, 4>;

#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

constexpr UINT WIDTH = 512;
constexpr UINT HEIGHT = 256;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

enum class Kind { NORMAL, PAST_FP16, HAS_INFINITY, HAS_NAN };

static std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  REQUIRE(file.good());
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static bool Finite(const Float4& value) {
  return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}

static ComPtr<ID3D11Buffer> ConstantBuffer(const void* data, size_t size) {
  std::vector<char> padded((size + 15) / 16 * 16);
  std::memcpy(padded.data(), data, size);
  const D3D11_BUFFER_DESC desc = {
      .ByteWidth = static_cast<UINT>(padded.size()),
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
  };
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &init, &buffer)));
  return buffer;
}

int main(int argc, char** argv) {
  REQUIRE(argc >= 3);
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                                      D3D11_SDK_VERSION, &device, nullptr, &context)));

  std::vector<Float4> colours;
  std::vector<Kind> kinds;
  const auto add = [&](float r, float g, float b) {
    const Float4 colour = {r, g, b, 1.f};
    Kind kind = Kind::NORMAL;
    if (std::isnan(r) || std::isnan(g) || std::isnan(b)) {
      kind = Kind::HAS_NAN;
    } else if (!Finite(colour)) {
      kind = Kind::HAS_INFINITY;
    } else if (std::max({std::abs(r), std::abs(g), std::abs(b)}) > 65504.f) {
      kind = Kind::PAST_FP16;
    }
    kinds.push_back(kind);
    colours.push_back(colour);
  };
  const std::array<float, 17> steps = {
      std::bit_cast<float>(0x7fc00000u), std::bit_cast<float>(0xffc00000u), std::bit_cast<float>(0x7f800001u),
      INFINITY, -INFINITY, 0.f, -0.f, 0.18f, 1.f, 20.f, -0.05f, -20.f, 65504.f, -65504.f, 1e20f, 3.4e38f, -3.4e38f};
  for (const float r : steps) {
    for (const float g : steps) {
      for (const float b : steps) add(r, g, b);
    }
  }
  // The same colour with its NaN channels 0 (itself without one).
  std::vector<size_t> zeroed(colours.size());
  const size_t zero_step = std::ranges::find(steps, 0.f) - steps.begin();
  for (size_t i = 0; i < zeroed.size(); ++i) {
    for (size_t stride = steps.size() * steps.size(), rest = i; stride != 0; rest %= stride, stride /= steps.size()) {
      const size_t step = rest / stride;
      zeroed[i] += stride * (std::isnan(steps[step]) ? zero_step : step);
    }
  }
  for (int i = 0; i < 1024; ++i) {
    const float grey = std::exp2f(-24.f + (40.f * i / 1024.f));
    add(grey, grey, grey);
    add(grey, 0.f, 0.f);
    add(0.f, grey, 0.f);
    add(0.f, 0.f, grey);
  }
  std::mt19937 random(1221);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  while (colours.size() < size_t{WIDTH} * HEIGHT) {
    // A quarter with negative channels (out of BT.709), the rest a scene's colours: near one another in level.
    const float level = std::exp2f(-20.f + 34.f * unit(random));
    const auto channel = [&](bool sign) {
      return level * std::exp2f(-3.f * unit(random)) * ((sign && unit(random) < 0.4f) ? -0.3f : 1.f);
    };
    const bool sign = unit(random) < 0.25f;
    add(channel(sign), channel(sign), channel(sign));
  }

  const D3D11_TEXTURE2D_DESC desc = {
      .Width = WIDTH,
      .Height = HEIGHT,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
  };
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = colours.data(), .SysMemPitch = WIDTH * sizeof(Float4)};
  D3D11_TEXTURE2D_DESC staging_desc = desc;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> input, output, staging;
  ComPtr<ID3D11ShaderResourceView> input_view;
  ComPtr<ID3D11RenderTargetView> output_view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &init, &input)));
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &output)));
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, &staging)));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(input.Get(), nullptr, &input_view)));
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(output.Get(), nullptr, &output_view)));

  // The preset, then each slider away from it.
  struct Set {
    std::string name;
    ShaderInjectData data;
  };
  std::vector<Set> sets;
  const auto add_set = [&](const char* name, float hdr, auto change) {
    ShaderInjectData data = {.peak_white_nits = 1000.f, .diffuse_white_nits = 203.f, .graphics_white_nits = 203.f, .gamma_correction = 1.f,
                             .hdr = hdr, .highlights = 1.f, .shadows = 1.f, .cone_response_exponent = 1.f, .contrast = 1.f, .purity_scale = 1.f,
                             .hue_shift = 1.f, .v31_exposure = 1.f, .v31_highlights = 1.f, .v31_shadows = 1.f, .v31_contrast = 1.f,
                             .v31_highlight_contrast = 1.f, .v31_shadow_contrast = 1.f, .v31_saturation = 1.f, .v31_highlight_saturation = 1.f,
                             .v31_roll_off = 1.f, .v31_gamut_compression = 1.f, .v31_gamut_compression_mode = 1.f, .v31_highlight_hue_shift = 0.04f,
                             .v35_exposure = 1.f, .v35_highlights = 1.f, .v35_shadows = 1.f, .v35_contrast = 1.f, .v35_highlight_contrast = 1.f,
                             .v35_shadow_contrast = 1.f, .v35_saturation = 1.f, .v35_highlight_saturation = 1.f, .v35_roll_off = 1.f,
                             .v35_gamut_compression = 1.f};
    change(data);
    sets.push_back({name, data});
  };
  const auto same = [](ShaderInjectData&) {};
  const auto sdr = [](ShaderInjectData& data) { data.swap_chain_encoding = 2.f; };
  const auto no_gamma = [](ShaderInjectData& data) { data.gamma_correction = 0.f; };
  add_set("V30", 1.f, same);
  add_set("V30 SDR output", 1.f, sdr);
  add_set("V30 no Gamma Correction", 1.f, no_gamma);
  add_set("V30 sliders low", 1.f, [](ShaderInjectData& data) {
    data.highlights = data.shadows = data.purity_scale = data.hue_shift = 0.f;
    data.contrast = 0.5f;
  });
  add_set("V30 sliders high", 1.f, [](ShaderInjectData& data) {
    data.highlights = data.shadows = data.contrast = data.purity_scale = data.hue_shift = 2.f;
  });
  add_set("V31", 2.f, same);
  add_set("V31 SDR output", 2.f, sdr);
  add_set("V31 no Gamma Correction", 2.f, no_gamma);
  add_set("V31 sliders low", 2.f, [](ShaderInjectData& data) {
    data.v31_highlights = data.v31_shadows = data.v31_saturation = data.v31_highlight_saturation = data.v31_roll_off = 0.f;
    data.v31_contrast = data.v31_highlight_contrast = data.v31_shadow_contrast = 0.5f;
    data.v31_highlight_hue_shift = 0.f;
  });
  add_set("V31 sliders high", 2.f, [](ShaderInjectData& data) {
    data.v31_highlights = data.v31_shadows = data.v31_saturation = data.v31_highlight_saturation = data.v31_roll_off = 2.f;
    data.v31_contrast = data.v31_highlight_contrast = data.v31_shadow_contrast = data.v31_exposure = 2.f;
    data.v31_flare = data.v31_dechroma = data.v31_highlight_hue_shift = data.v31_highlight_saturation_shift = 1.f;
  });
  add_set("V31 Gamut Compression 0", 2.f, [](ShaderInjectData& data) { data.v31_gamut_compression = 0.f; });
  add_set("V31 Gamut Compression 0.5, P3", 2.f, [](ShaderInjectData& data) {
    data.v31_gamut_compression = 0.5f;
    data.v31_gamut_compression_mode = 3.f;
  });
  add_set("V35", 3.f, same);

  const std::array<float, 16> identity = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
  std::array<float, 24> screen_constants = {};
  std::copy(identity.begin(), identity.end(), screen_constants.begin() + 8);
  const float game_gamma[4] = {2.f};
  const auto screen_buffer = ConstantBuffer(screen_constants.data(), sizeof(screen_constants));
  const auto gamma_buffer = ConstantBuffer(game_gamma, sizeof(game_gamma));
  const auto vertex_code = ReadFile(std::filesystem::path(argv[1]) / "triangle_vs.cso");
  ComPtr<ID3D11VertexShader> vertex_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, &vertex_shader)));

  const auto run = [&](const std::filesystem::path& path, const ShaderInjectData& data) {
    const auto code = ReadFile(path);
    ComPtr<ID3D11PixelShader> shader;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader)));
    const auto injected = ConstantBuffer(&data, sizeof(data));
    const D3D11_VIEWPORT viewport = {0.f, 0.f, WIDTH, HEIGHT, 0.f, 1.f};
    context->ClearState();
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(shader.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 1, input_view.GetAddressOf());
    context->PSSetConstantBuffers(2, 1, gamma_buffer.GetAddressOf());
    context->PSSetConstantBuffers(3, 1, screen_buffer.GetAddressOf());
    context->PSSetConstantBuffers(13, 1, injected.GetAddressOf());
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, output_view.GetAddressOf(), nullptr);
    constexpr float NOTHING[4] = {};
    context->ClearRenderTargetView(output_view.Get(), NOTHING);
    context->Draw(3, 0);
    context->CopyResource(staging.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    std::vector<Float4> results(colours.size());
    for (UINT y = 0; y < HEIGHT; ++y) {
      const char* row = static_cast<const char*>(mapped.pData) + (size_t{y} * mapped.RowPitch);
      std::memcpy(&results[size_t{y} * WIDTH], row, WIDTH * sizeof(Float4));
    }
    context->Unmap(staging.Get(), 0);
    // The shaders write 1 there: a pixel never drawn (the target is cleared to 0) is no result.
    REQUIRE(std::ranges::all_of(results, [](const Float4& result) { return result[3] == 1.f; }));
    return results;
  };

  constexpr Float4 BLACK = {0.f, 0.f, 0.f, 1.f};
  size_t tree_bad = 0, normal_changed = 0, tree_nan = 0, base_nan = 0, tree_infinity = 0;
  for (const char* target : {"ps_4_0", "ps_5_0"}) {
    for (const char* entry : {"curve", "screen"}) {
      const std::string file = std::string(entry) + "." + target + ".cso";
      for (const Set& set : sets) {
        const auto tree = run(std::filesystem::path(argv[1]) / file, set.data);
        const auto base = run(std::filesystem::path(argv[2]) / file, set.data);
        const bool curve_alone = std::string(entry) == "curve";
        const bool black_allowed = curve_alone && set.name == "V31 sliders low";
        std::array<size_t, 4> tree_kinds = {}, base_kinds = {}, changed_kinds = {};
        size_t set_tree_infinity = 0;
        for (size_t i = 0; i < colours.size(); ++i) {
          const auto kind = static_cast<size_t>(kinds[i]);
          tree_kinds[kind] += !Finite(tree[i]);
          base_kinds[kind] += !Finite(base[i]);
          const bool changed = std::memcmp(&tree[i], &base[i], sizeof(Float4)) != 0;
          changed_kinds[kind] += changed;
          set_tree_infinity += kinds[i] == Kind::HAS_INFINITY && changed && !(black_allowed && tree[i] == BLACK);
        }
        const bool zeroes_channel = set.data.hdr < 2.f && curve_alone;
        const auto count_wrong = [&](const std::vector<Float4>& results) {
          size_t wrong = 0;
          for (size_t i = 0; i < zeroed.size(); ++i) {
            if (zeroed[i] == i) continue;
            const Float4 right = (zeroes_channel ? results[zeroed[i]] : BLACK);
            if (results[i] == right) continue;
            if (wrong++ == 0) {
              std::printf("    in (%g, %g, %g) out (%g, %g, %g), right (%g, %g, %g)\n",
                          colours[i][0], colours[i][1], colours[i][2],
                          results[i][0], results[i][1], results[i][2], right[0], right[1], right[2]);
            }
          }
          return wrong;
        };
        const size_t set_base_nan = count_wrong(base);
        const size_t set_tree_nan = count_wrong(tree);
        std::printf("%s %-6s %-29s (normal huge infinite NaN) NaN / infinity out: base %zu %zu %zu %zu, tree %zu %zu %zu %zu; "
                    "changed %zu %zu %zu %zu; NaN wrong: base %zu, tree %zu; infinity wrong %zu\n",
                    target, entry, set.name.c_str(), base_kinds[0], base_kinds[1], base_kinds[2], base_kinds[3],
                    tree_kinds[0], tree_kinds[1], tree_kinds[2], tree_kinds[3],
                    changed_kinds[0], changed_kinds[1], changed_kinds[2], changed_kinds[3],
                    set_base_nan, set_tree_nan, set_tree_infinity);
        tree_bad += tree_kinds[0] + tree_kinds[1] + tree_kinds[2] + tree_kinds[3];
        normal_changed += changed_kinds[0];
        tree_infinity += set_tree_infinity;
        base_nan += set_base_nan;
        tree_nan += set_tree_nan;
      }
    }
  }
  int failures = 0;
  const auto judge = [&](const char* name, bool passed, size_t count) {
    std::printf("%s %s (%zu)\n", passed ? "PASS" : "FAIL", name, count);
    failures += !passed;
  };
  judge("A. this tree's outputs all finite", tree_bad == 0, tree_bad);
  judge("B. normal colours: the base's bits", normal_changed == 0, normal_changed);
  judge("C. NaN pixels handled", tree_nan == 0, tree_nan);
  judge("D. CONTROL: the base fails C", base_nan != 0, base_nan);
  judge("E. an infinity is no NaN: the base's bits", tree_infinity == 0, tree_infinity);
  return failures == 0 ? 0 : 1;
}
