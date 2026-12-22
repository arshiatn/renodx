// Rome Remastered's Gamma Correction row on the GPU: every shader that writes or reads the frame's gamma (the tone mapper's
// 12 permutations t00 - t11, the videos cutscene00, the swap chain proxy), the build before the row against the working
// tree's (run.ps1 compiles both).
// tests.exe <folder>: <name>_before.cso and <name>_after.cso, the names in <folder>\names.txt.
// At 4K into a 32-bit float target: a grey ramp above random colours, 1e-5 to 200, both with a colour LUT that is not
// neutral, a vignette and a tint.
// 1. On = before, bit for bit: every Rendering Mode, HDR10 and SDR output. CONTROL: Off differs from it in each.
// 2. Off = the picture On shows as gamma 2.0 shows it: linear x^(2 / 2.2) below paper white, x above it, within 0.1 %.
//    CONTROL: against x itself more than 5 % off somewhere.
// 3. PsychoV31's Gamut Compression moves smoothly: 0.01 changes the picture by less than 5 % of what 1 does; CONTROL:
//    the shaders before fail the same bar (28.5 % on 12-22; the fit after PsychoV31's own compression was on or off). The
//    first control asked for over half, a wrong guess: PsychoV31's own compression is part of the way too.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "../../src/games/twromeremastered/shared.h"

using Microsoft::WRL::ComPtr;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static int failures = 0;

#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
using Texel = std::array<float, 4>;

static std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static ComPtr<ID3D11Buffer> Buffer(const void* data, size_t size, UINT bind, UINT stride = 0) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>((size + 15) & ~size_t{15}),
                                  .BindFlags = bind,
                                  .MiscFlags = (stride != 0) ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0u,
                                  .StructureByteStride = stride};
  std::vector<char> padded(desc.ByteWidth, 0);
  std::memcpy(padded.data(), data, size);
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, &buffer);
  return buffer;
}

static ComPtr<ID3D11ShaderResourceView> View(UINT width, UINT height, UINT depth, const std::vector<Texel>& texels) {
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels.data(), .SysMemPitch = width * 16, .SysMemSlicePitch = width * height * 16};
  ComPtr<ID3D11Resource> resource;
  if (depth == 0) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1,
                                       .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {1, 0},
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    device->CreateTexture2D(&desc, &initial, &texture);
    resource = texture;
  } else {
    const D3D11_TEXTURE3D_DESC desc = {.Width = width, .Height = height, .Depth = depth, .MipLevels = 1,
                                       .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture3D> texture;
    device->CreateTexture3D(&desc, &initial, &texture);
    resource = texture;
  }
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(resource.Get(), nullptr, &view);
  return view;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const std::string folder = std::string(argv[1]) + "\\";
  const auto adapter = tw_test::Adapter();
  if (FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("FAIL no device\n");
    return 1;
  }

  std::mt19937 random(1222);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  const auto noise = [&] { return unit(random); };
  std::vector<Texel> scene(size_t{WIDTH} * HEIGHT);
  std::vector<Texel> frame(scene.size());  // the proxy's input: signed, its encoded range
  std::vector<Texel> video(scene.size());  // Y, Cb, Cr in .w (each its own texture in the game, one here)
  for (size_t i = 0; i < scene.size(); ++i) {
    const UINT x = static_cast<UINT>(i % WIDTH);
    const bool ramp = i / WIDTH < HEIGHT / 4;
    const float level = std::exp2(std::lerp(-16.6f, 7.6f, ramp ? (static_cast<float>(x) + noise()) / WIDTH : noise()));
    for (int c = 0; c < 3; ++c) {
      scene[i][c] = std::pow(level * (ramp ? 1.f : std::pow(noise(), 2.f)), 1.f / 2.2f);
      frame[i][c] = (noise() * 3.f) - ((noise() < 0.1f) ? 0.5f : 0.f);
    }
    video[i][3] = noise();
  }
  constexpr UINT LUT = 32;
  std::vector<Texel> lut(size_t{LUT} * LUT * LUT);
  for (UINT b = 0; b < LUT; ++b) {
    for (UINT g = 0; g < LUT; ++g) {
      for (UINT r = 0; r < LUT; ++r) {
        const auto at = [](UINT v, float power) { return std::pow(static_cast<float>(v) / (LUT - 1), power); };
        lut[(((size_t{b} * LUT) + g) * LUT) + r] = {(at(r, 0.9f) * 0.95f) + (at(g, 1.f) * 0.05f), at(g, 1.05f), at(b, 1.2f) * 0.9f, 1.f};
      }
    }
  }
  std::vector<Texel> dither(64 * 64);
  for (auto& texel : dither) texel = {noise(), 0.f, 0.f, 0.f};
  const auto scene_view = View(WIDTH, HEIGHT, 0, scene);
  const auto frame_view = View(WIDTH, HEIGHT, 0, frame);
  const auto video_view = View(WIDTH, HEIGHT, 0, video);
  const auto lut_view = View(LUT, LUT, LUT, lut);
  const auto dither_view = View(64, 64, 0, dither);
  const Texel exposure = {1.1f, 0.4f, 0.f, 3.f};
  const auto exposure_buffer = Buffer(exposure.data(), 16, D3D11_BIND_SHADER_RESOURCE, 16);
  ComPtr<ID3D11ShaderResourceView> exposure_view;
  device->CreateShaderResourceView(exposure_buffer.Get(), nullptr, &exposure_view);

  const char* vertex_source =
      "struct O { float4 p : SV_POSITION;\n#if VIDEO\n float4 c : COLOR0;\n#endif\n float2 t : TEXCOORD0; };\n"
      "O main(uint i : SV_VertexID) { O o; o.t = float2((i << 1) & 2, i & 2);\n#if VIDEO\n o.c = float4(1, 0.97, 0.9, 1);\n#endif\n"
      " o.p = float4(o.t * float2(2, -2) + float2(-1, 1), 0, 1); return o; }";
  std::array<ComPtr<ID3D11VertexShader>, 2> quads;
  for (int is_video = 0; is_video < 2; ++is_video) {
    const D3D_SHADER_MACRO macros[] = {{"VIDEO", (is_video != 0) ? "1" : "0"}, {nullptr, nullptr}};
    ComPtr<ID3DBlob> code;
    D3DCompile(vertex_source, std::strlen(vertex_source), nullptr, macros, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr);
    if (!code) return 1;
    device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &quads[is_video]);
  }
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = 100.f};
  ComPtr<ID3D11SamplerState> linear;
  device->CreateSamplerState(&sampler_desc, &linear);
  D3D11_TEXTURE2D_DESC target_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                      .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  device->CreateTexture2D(&target_desc, nullptr, &target);
  ComPtr<ID3D11RenderTargetView> target_view;
  device->CreateRenderTargetView(target.Get(), nullptr, &target_view);
  target_desc.Usage = D3D11_USAGE_STAGING;
  target_desc.BindFlags = 0;
  target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  std::array<ComPtr<ID3D11Texture2D>, 3> staging;
  for (auto& texture : staging) device->CreateTexture2D(&target_desc, nullptr, &texture);

  struct Shader {
    std::string name;
    ComPtr<ID3D11PixelShader> before;
    ComPtr<ID3D11PixelShader> after;
  };
  std::vector<Shader> shaders;
  std::ifstream names(folder + "names.txt");
  for (std::string name; names >> name;) {
    Shader shader = {.name = name};
    for (const auto& [suffix, out] : {std::pair{"_before.cso", shader.before.GetAddressOf()}, std::pair{"_after.cso", shader.after.GetAddressOf()}}) {
      const auto cso = ReadFile(folder + name + suffix);
      CHECK(SUCCEEDED(device->CreatePixelShader(cso.data(), cso.size(), nullptr, out)), "%s%s", name.c_str(), suffix);
    }
    shaders.push_back(shader);
  }
  CHECK(shaders.size() == 14, "%zu shaders", shaders.size());
  if (failures != 0) return 1;

  ShaderInjectData defaults = {};
  defaults.peak_white_nits = 1000.f;
  defaults.diffuse_white_nits = 203.f;
  defaults.graphics_white_nits = 150.f;
  defaults.gamma_correction = 1.f;
  for (float* one : {&defaults.uvdistort, &defaults.bloom, &defaults.lensflare, &defaults.vignette, &defaults.exposure_tpm, &defaults.highlights_tpm,
                     &defaults.shadows_tpm, &defaults.contrast_tpm, &defaults.saturation_tpm, &defaults.exposure, &defaults.highlights,
                     &defaults.shadows, &defaults.contrast, &defaults.saturation, &defaults.cone_response_exponent, &defaults.hue_shift,
                     &defaults.v31_exposure, &defaults.v31_highlights, &defaults.v31_shadows, &defaults.v31_contrast, &defaults.v31_highlight_contrast,
                     &defaults.v31_shadow_contrast, &defaults.v31_saturation, &defaults.v31_highlight_saturation, &defaults.v31_roll_off,
                     &defaults.v31_gamut_compression, &defaults.v31_gamut_compression_mode, &defaults.v35_highlights, &defaults.v35_shadow_contrast,
                     &defaults.v35_highlight_saturation, &defaults.v35_roll_off, &defaults.v35_gamut_compression, &defaults.video_dithering}) {
    *one = 1.f;
  }
  defaults.hue_clip = 1.f;
  defaults.v35_exposure = ROME_V35_EXPOSURE;
  defaults.v35_shadows = ROME_V35_SHADOWS;
  defaults.v35_contrast = ROME_V35_CONTRAST;
  defaults.v35_saturation = ROME_V35_SATURATION;
  defaults.v35_highlight_contrast = ROME_V35_HIGHLIGHT_CONTRAST;

  // The game's cb0; `plain`: no fade, vignette or tint (part 2 reads the frame back as light).
  const auto resolve_constants = [&](bool plain) {
    const uint32_t size[2] = {WIDTH, HEIGHT};
    std::array<float, 20> c = {0.f, 0.f, 1.f, plain ? 1.f : 0.93f,       // size, alpha as luma, brightness
                               2.2f, 4.f, 1.3f, 0.3f,                    // gamma, white, exposure, shadow boost
                               3.f, 1500.f, 0.8f, 2.f,                   // boost range, ellipse, vignette power
                               900.f, plain ? 0.f : 0.6f, 0.4f, plain ? 0.f : 1.2f,  // vignette range, strength, gradient
                               1.f, plain ? 1.f : 0.9f, plain ? 1.f : 0.8f, 0.7f};   // tint, LUT strength
    std::memcpy(c.data(), size, sizeof(size));
    return Buffer(c.data(), sizeof(c), D3D11_BIND_CONSTANT_BUFFER);
  };
  const std::array<ComPtr<ID3D11Buffer>, 2> game_constants = {resolve_constants(false), resolve_constants(true)};
  const auto is_proxy = [](const std::string& name) { return name.starts_with("swap"); };
  const auto is_video = [](const std::string& name) { return name.starts_with("cutscene"); };

  // One draw, read back; the pointer lives until the next draw into the same slot.
  std::array<bool, 3> mapped = {};
  const auto draw = [&](const Shader& shader, bool before, const ShaderInjectData& data, bool plain, int slot) {
    std::vector<float> values(sizeof(data) / 4);
    std::memcpy(values.data(), &data, sizeof(data));
    // Before the row, an unused float behind gamma_correction.
    if (before) values.insert(values.begin() + (offsetof(ShaderInjectData, swap_chain_encoding) / 4), 0.f);
    const auto injection = Buffer(values.data(), values.size() * 4, D3D11_BIND_CONSTANT_BUFFER);
    if (mapped[slot]) context->Unmap(staging[slot].Get(), 0);
    context->ClearState();
    const D3D11_VIEWPORT viewport = {0.f, 0.f, WIDTH, HEIGHT, 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(quads[is_video(shader.name) ? 1 : 0].Get(), nullptr, 0);
    context->PSSetShader((before ? shader.before : shader.after).Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, game_constants[plain ? 1 : 0].GetAddressOf());
    context->PSSetConstantBuffers(13, 1, injection.GetAddressOf());
    std::array<ID3D11ShaderResourceView*, 4> views = {scene_view.Get(), exposure_view.Get(), lut_view.Get(), dither_view.Get()};
    if (is_proxy(shader.name)) views = {frame_view.Get()};
    if (is_video(shader.name)) views = {video_view.Get(), video_view.Get(), video_view.Get()};
    context->PSSetShaderResources(0, 4, views.data());
    context->PSSetSamplers(0, 1, linear.GetAddressOf());
    context->PSSetSamplers(5, 1, linear.GetAddressOf());
    context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
    context->Draw(3, 0);
    context->CopyResource(staging[slot].Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE map = {};
    if (FAILED(context->Map(staging[slot].Get(), 0, D3D11_MAP_READ, 0, &map))) {
      std::printf("FAIL no picture: device %08lx\n", static_cast<unsigned long>(device->GetDeviceRemovedReason()));
      std::exit(1);
    }
    mapped[slot] = true;
    return map;
  };
  // The pixels that differ, and the largest difference of the finite ones.
  const auto compare = [&](const D3D11_MAPPED_SUBRESOURCE& a, const D3D11_MAPPED_SUBRESOURCE& b) {
    size_t pixels = 0;
    double most = 0.0;
    for (UINT y = 0; y < HEIGHT; ++y) {
      const auto* left = reinterpret_cast<const Texel*>(static_cast<const char*>(a.pData) + (size_t{y} * a.RowPitch));
      const auto* right = reinterpret_cast<const Texel*>(static_cast<const char*>(b.pData) + (size_t{y} * b.RowPitch));
      if (std::memcmp(left, right, WIDTH * sizeof(Texel)) == 0) continue;
      for (UINT x = 0; x < WIDTH; ++x) {
        if (std::memcmp(&left[x], &right[x], sizeof(Texel)) == 0) continue;
        ++pixels;
        for (int c = 0; c < 4; ++c) {
          if (std::isfinite(left[x][c]) && std::isfinite(right[x][c])) most = std::max(most, std::abs(double{left[x][c]} - right[x][c]));
        }
      }
    }
    return std::pair{pixels, most};
  };

  // 1. On = before.
  for (const auto& shader : shaders) {
    for (int mode = 0; mode < 5; ++mode) {
      for (const float encoding : {0.f, 1.f, 2.f}) {
        if (encoding == 1.f && !is_proxy(shader.name)) continue;  // only the proxy tells scRGB from HDR10
        ShaderInjectData data = defaults;
        data.hdr = static_cast<float>(mode);
        data.swap_chain_encoding = encoding;
        data.video_autohdr = 0.2f;
        const auto before = draw(shader, true, data, false, 0);
        const auto [pixels, most] = compare(before, draw(shader, false, data, false, 1));
        data.gamma_correction = 0.f;
        const auto [off_pixels, off_most] = compare(before, draw(shader, false, data, false, 2));
        std::printf("%s mode %d output %.0f: On differs from before in %zu pixels (most %.3g); CONTROL Off in %zu\n", shader.name.c_str(), mode, encoding,
                    pixels, most, off_pixels);
        CHECK(pixels == 0, "On is not the picture before");
        CHECK(off_pixels > size_t{WIDTH} * HEIGHT / 4, "Off does nothing");
      }
    }
  }

  // 2. Off against On, in light.
  for (const auto& shader : shaders) {
    if (is_proxy(shader.name)) continue;
    for (int mode = 0; mode < 5; ++mode) {
      ShaderInjectData data = defaults;
      data.hdr = static_cast<float>(mode);
      const auto on = draw(shader, false, data, true, 0);
      data.gamma_correction = 0.f;
      const auto off = draw(shader, false, data, true, 1);
      const double paper = data.diffuse_white_nits / data.graphics_white_nits;
      double worst = 0.0;
      double control = 0.0;
      for (UINT y = 0; y < HEIGHT; y += 5) {
        const auto* on_row = reinterpret_cast<const Texel*>(static_cast<const char*>(on.pData) + (size_t{y} * on.RowPitch));
        const auto* off_row = reinterpret_cast<const Texel*>(static_cast<const char*>(off.pData) + (size_t{y} * off.RowPitch));
        for (UINT x = 0; x < WIDTH; x += 3) {
          for (int c = 0; c < 3; ++c) {
            const double light = std::pow(std::abs(double{on_row[x][c]}), 2.2) / paper;
            if (light < 1e-6) continue;
            const double shown = std::pow(std::abs(double{off_row[x][c]}), 2.0) / paper;
            worst = std::max(worst, std::abs((shown / ((light < 1.0) ? std::pow(light, 2.0 / 2.2) : light)) - 1.0));
            control = std::max(control, std::abs((shown / light) - 1.0));
          }
        }
      }
      std::printf("%s mode %d: Off within %.4f %% of gamma 2.0's picture; CONTROL of gamma 2.2's %.1f %%\n", shader.name.c_str(), mode, worst * 100.0,
                  control * 100.0);
      CHECK(worst < 1e-3, "Off is not the gamma 2.0 picture");
      CHECK(control > 0.05, "Off is On's picture");
    }
  }
  // The proxy: its Off reads e as e^2: On with e^(2 / 2.2), scRGB.
  {
    const auto& proxy = *std::ranges::find_if(shaders, [&](const Shader& shader) { return is_proxy(shader.name); });
    ShaderInjectData data = defaults;
    data.hdr = 1.f;
    data.swap_chain_encoding = 1.f;
    data.peak_white_nits = 10000.f;
    data.gamma_correction = 0.f;
    const auto off = draw(proxy, false, data, false, 0);
    double worst = 0.0;
    for (UINT y = 0; y < HEIGHT; y += 5) {
      const auto* row = reinterpret_cast<const Texel*>(static_cast<const char*>(off.pData) + (size_t{y} * off.RowPitch));
      for (UINT x = 0; x < WIDTH; x += 3) {
        const Texel& in = frame[(size_t{y} * WIDTH) + x];
        if (std::min({in[0], in[1], in[2]}) < 0.f) continue;  // the gamut clamp's
        for (int c = 0; c < 3; ++c) worst = std::max(worst, std::abs((row[x][c] * 80.0 / 150.0) - (double{in[c]} * in[c])));
      }
    }
    std::printf("the proxy Off: within %.2g of e^2 (paper white 1)\n", worst);
    CHECK(worst < 1e-3 * 9.0, "the proxy's Off is not gamma 2.0");
  }

  // 3. Gamut Compression (PsychoV31), in light (paper white 1).
  {
    const auto& tone_mapper = shaders.front();
    ShaderInjectData data = defaults;
    data.hdr = 3.f;
    data.v31_gamut_compression_mode = 0.f;  // BT.709: the smallest target, the most to fit
    const auto at = [&](float amount, bool before, int slot) {
      data.v31_gamut_compression = amount;
      return draw(tone_mapper, before, data, true, slot);
    };
    const auto light = [&](const D3D11_MAPPED_SUBRESOURCE& map, UINT x, UINT y, int c) {
      const double value = reinterpret_cast<const Texel*>(static_cast<const char*>(map.pData) + (size_t{y} * map.RowPitch))[x][c];
      return std::copysign(std::pow(std::abs(value), 2.2), value) * data.graphics_white_nits / data.diffuse_white_nits;
    };
    // The largest change of a value between two pictures.
    const auto most_change = [&](const D3D11_MAPPED_SUBRESOURCE& a, const D3D11_MAPPED_SUBRESOURCE& b) {
      double most = 0.0;
      for (UINT y = 0; y < HEIGHT; y += 3) {
        for (UINT x = 0; x < WIDTH; x += 2) {
          for (int c = 0; c < 3; ++c) most = std::max(most, std::abs(light(a, x, y, c) - light(b, x, y, c)));
        }
      }
      return most;
    };
    const auto none = at(0.f, false, 0);
    const double whole = most_change(none, at(1.f, false, 1));
    const double half = most_change(none, at(0.5f, false, 1));
    const double step = most_change(none, at(0.01f, false, 1));
    const double before_step = most_change(at(0.f, true, 0), at(0.01f, true, 1));
    std::printf("Gamut Compression, the most a value moves from 0: to 1 %.4f, to 0.5 %.4f, to 0.01 %.4f; CONTROL before, to 0.01 %.4f\n", whole, half, step,
                before_step);
    CHECK(half > 0.25 * whole && half < whole, "0.5 is not part of the way");
    CHECK(step < 0.05 * whole, "a jump just above 0");
    CHECK(before_step >= 0.05 * whole, "the old shader passes the bar too");
  }

  std::printf("%s (%d failures), private %.2f GB at most\n", (failures == 0) ? "PASS" : "FAIL", failures, tw_test::PrivateGb(true));
  return (failures == 0) ? 0 : 1;
}
