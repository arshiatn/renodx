/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * D5 on the GPU with the real apply (d_f16_audit_1212 rev 4, R-1623; lane f16i_1212): twattila/light_bounce_apply.hlsli
 * built by run.ps1 through stub_apply_host.hlsli (a flat surface, albedo 1) as the add-ons build it: per pixel
 * (light_bounce_apply), per sample under 4x MSAA (light_bounce_apply_ms) and once per pixel under 4x MSAA (Fast MSAA,
 * light_bounce_apply_ms_pixel); "share": per pixel with t52's share 0.7 (texel (5, 0).w; elsewhere unbound: 1) on
 * built ties (below), where a mad of `added`'s last product into D5's sum shows. An R11G11B10F light of 128 x 64 pixels
 * (x 4 samples) filled with d: every float11 / float10 code (0, the subnormals, up to the largest; channels and samples
 * decorrelated; under Fast MSAA every other pixel's samples all equal); bounce texels log-uniform 2^-12..2^13 (some 0).
 * "share"'s ties: on the pixels of even x and y, d each channel's smallest subnormal and the pixel's own texel alone in
 * its window (every other texel's alpha 0: weight 0), whose b makes s = RNE_f32(b x 0.7) = M, a midpoint of the
 * format's grid in the binade where d is half of M's f32 ULP, with b x 0.7 > M exactly. An unfused sum is the f32 tie
 * M + d, which rounds to M (even); a fused mad's lies above it and rounds up, and the format rounds that up where M's
 * own tie goes to the even code below (about half). Elsewhere d as above and the bounce of the ties' texels. The host's
 * order: the light copied (a multisampled copy under MSAA) to t40, then
 *  - the source s: the apply with LB.round_apply 0, blend off, into an RGBA32F twin (its own sample count);
 *  - the raw arm: the apply with LB.round_apply 0 added (ONE / ONE, the host's blend) into a second filled light;
 *  - D5: the apply with LB.round_apply 1 added into the light.
 * Per channel value (sample) the reference RNE_t(f32(d + s)) (t float11 / float10, saturating). Prints
 * "RESULT identity_off <n> of <m> edge_off <e> of <f> control_off <c> of <k> own_off <o> of <m>": identity_off D5's
 * values off the reference (Fast MSAA: on the equal-sample pixels), edge_off Fast MSAA's differing-sample pixels'
 * values off the raw arm's bytes, control_off the raw arm's values off the reference where s > 0, own_off D5's values
 * (as identity_off's) outside RNE_t(f32(d + s')) for every s' within one f32 ULP of s: the rounding of D5's own sum,
 * fused or not. run.ps1 holds the bars. Arguments: <mode: pixel | sample | fast | share> <apply cso> <fill cso>
 * <unpack cso> <vs cso>. Exit 0 (identity_off and edge_off 0), 1, 2 on a setup failure. GPU by default; WARP with
 * RENODX_TW_TEST_WARP=1 (tw_device.hpp).
 */

#include <windows.h>
#include <d3d11.h>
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
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_device.hpp"

namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT WIDTH = 128;
constexpr UINT HEIGHT = 64;
constexpr std::array<int, 3> FRACTION_BITS = {6, 6, 5};

std::vector<char> ReadFile(const char* path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error(std::string("no ") + path);
  return {(std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()};
}

void Must(HRESULT result, const char* what) {
  if (FAILED(result)) throw std::runtime_error(std::string(what) + " failed: " + std::to_string(result));
}

double Decode(uint32_t bits, int fraction_bits) {
  const uint32_t exponent = bits >> fraction_bits;
  const double fraction = static_cast<double>(bits & ((1u << fraction_bits) - 1u)) / static_cast<double>(1u << fraction_bits);
  if (exponent == 31) return (fraction == 0.0) ? INFINITY : NAN;
  if (exponent == 0) return std::ldexp(fraction, -14);
  return std::ldexp(1.0 + fraction, static_cast<int>(exponent) - 15);
}

// Nearest even on the float11 / float10 grid, saturating at the largest finite value (D3D11.3 3.2.2).
double NearestEven(double value, int fraction_bits) {
  const double largest = (2.0 - std::ldexp(1.0, -fraction_bits)) * 32768.0;
  if (value >= largest) return largest;
  if (value <= 0.0) return 0.0;
  const double step = std::ldexp(1.0, std::max(static_cast<int>(std::floor(std::log2(value))), -14) - fraction_bits);
  return std::min(std::nearbyint(value / step) * step, largest);
}

struct Readback {
  std::vector<float> values;  // (WIDTH x samples) x HEIGHT x 4
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 6) {
    std::printf("usage: apply_round_gpu.exe <pixel|sample|fast|share> <apply cso> <fill cso> <unpack cso> <vs cso>\n");
    return 2;
  }
  const std::string mode = argv[1];
  const bool share = (mode == "share");
  const UINT samples = (mode == "pixel" || share) ? 1 : 4;
  const bool fast = (mode == "fast");
  try {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Must(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                           device.GetAddressOf(), nullptr, context.GetAddressOf()),
         "D3D11CreateDevice");
    const auto pixel_shader = [&](const char* path) {
      const std::vector<char> code = ReadFile(path);
      ComPtr<ID3D11PixelShader> shader;
      Must(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), path);
      return shader;
    };
    const ComPtr<ID3D11PixelShader> apply = pixel_shader(argv[2]);
    const ComPtr<ID3D11PixelShader> fill = pixel_shader(argv[3]);
    const ComPtr<ID3D11PixelShader> unpack = pixel_shader(argv[4]);
    const std::vector<char> vertex_code = ReadFile(argv[5]);
    ComPtr<ID3D11VertexShader> vertex_shader;
    Must(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, vertex_shader.GetAddressOf()), "VS");

    // The table of d: per channel its format's codes, walked with a stride (decorrelates channels and samples).
    const UINT table_width = WIDTH * samples;
    std::vector<float> table(static_cast<size_t>(table_width) * HEIGHT * 4);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < table_width; ++x) {
        const size_t value = static_cast<size_t>(y) * table_width + x;
        // Fast MSAA: every other pixel's samples all hold sample 0's light.
        const size_t source = (fast && ((x / samples + y) & 1u) == 0) ? (value - (x % samples)) : value;
        const bool tie = share && (x % 2u) == 0 && (y % 2u) == 0;
        for (int channel = 0; channel < 3; ++channel) {
          const int bits = FRACTION_BITS[channel];
          const uint32_t codes = 31u << bits;
          const auto code = static_cast<uint32_t>((source * (channel == 0 ? 1u : (channel == 1 ? 7u : 13u)) + channel * 101u) % codes);
          table[value * 4 + channel] = static_cast<float>(Decode(tie ? 1u : code, bits));
        }
        table[value * 4 + 3] = 1.f;
      }
    }
    // The bounce texels: log-uniform 2^-12..2^13 per channel (one in 16 black), alpha 10 (the surface's distance).
    std::mt19937 random(1212);
    std::uniform_real_distribution<float> exponent(-12.f, 13.f);
    // "share": only the ties' texels, each channel's b for a random midpoint M (see the header).
    std::vector<float> bounce(static_cast<size_t>(WIDTH) * HEIGHT * 4);
    for (size_t texel = 0; texel < static_cast<size_t>(WIDTH) * HEIGHT; ++texel) {
      if (share) {
        const bool tie = (texel % WIDTH) % 2u == 0 && (texel / WIDTH) % 2u == 0;
        for (int channel = 0; channel < 3 && tie; ++channel) {
          const int bits = FRACTION_BITS[channel];
          // Above 32 b's steps (x 0.7) can pass over M's half ULP: then another M.
          float b = 0.f;
          while (b == 0.f) {
            const double midpoint = std::ldexp(static_cast<double>((1u << bits) + random() % (1u << bits)) + 0.5, 10 - 2 * bits);
            float candidate = std::nextafter(std::nextafter(static_cast<float>(midpoint / 0.7), 0.f), 0.f);
            for (int step = 0; step < 5 && b == 0.f; ++step, candidate = std::nextafter(candidate, INFINITY)) {
              const double product = double{candidate} * double{0.7f};
              if (product > midpoint && static_cast<float>(product) == midpoint) b = candidate;
            }
          }
          bounce[texel * 4 + channel] = b;
        }
        bounce[texel * 4 + 3] = tie ? 10.f : 0.f;
        continue;
      }
      const bool black = (random() % 16u) == 0;
      for (int channel = 0; channel < 3; ++channel) bounce[texel * 4 + channel] = black ? 0.f : std::exp2(exponent(random));
      bounce[texel * 4 + 3] = 10.f;
    }
    const auto texture = [&](UINT width, DXGI_FORMAT format, UINT count, UINT bind, const void* data) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                         .SampleDesc = {.Count = count}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = width * 16};
      ComPtr<ID3D11Texture2D> made;
      Must(device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, made.GetAddressOf()), "CreateTexture2D");
      return made;
    };
    const auto srv = [&](ID3D11Texture2D* resource) {
      ComPtr<ID3D11ShaderResourceView> view;
      Must(device->CreateShaderResourceView(resource, nullptr, view.GetAddressOf()), "SRV");
      return view;
    };
    const auto rtv = [&](ID3D11Texture2D* resource) {
      ComPtr<ID3D11RenderTargetView> view;
      Must(device->CreateRenderTargetView(resource, nullptr, view.GetAddressOf()), "RTV");
      return view;
    };
    const ComPtr<ID3D11Texture2D> table_texture = texture(table_width, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, D3D11_BIND_SHADER_RESOURCE, table.data());
    const ComPtr<ID3D11Texture2D> bounce_texture = texture(WIDTH, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, D3D11_BIND_SHADER_RESOURCE, bounce.data());
    const UINT target_bind = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    const ComPtr<ID3D11Texture2D> light = texture(WIDTH, DXGI_FORMAT_R11G11B10_FLOAT, samples, target_bind, nullptr);
    const ComPtr<ID3D11Texture2D> raw_arm = texture(WIDTH, DXGI_FORMAT_R11G11B10_FLOAT, samples, target_bind, nullptr);
    const ComPtr<ID3D11Texture2D> light_copy = texture(WIDTH, DXGI_FORMAT_R11G11B10_FLOAT, samples, D3D11_BIND_SHADER_RESOURCE, nullptr);
    const ComPtr<ID3D11Texture2D> source = texture(WIDTH, DXGI_FORMAT_R32G32B32A32_FLOAT, samples, target_bind, nullptr);
    const ComPtr<ID3D11Texture2D> unpacked = texture(table_width, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, D3D11_BIND_RENDER_TARGET, nullptr);
    // "share": t52's texel (5, 0).w 0.7 (8 x HEIGHT texels, only (5, 0) read).
    std::vector<float> share_row(static_cast<size_t>(8) * HEIGHT * 4, 0.f);
    share_row[5 * 4 + 3] = 0.7f;
    const ComPtr<ID3D11Texture2D> share_texture = texture(8, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, D3D11_BIND_SHADER_RESOURCE, share_row.data());

    // Constants: the Light Bounce's at b12 (strength 1, scale 1; round_apply at float 22), the fill / unpack's at b0.
    std::array<float, 24> light_bounce = {};
    light_bounce[0] = 1.f;
    light_bounce[5] = 1.f;
    const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(light_bounce), .Usage = D3D11_USAGE_DEFAULT,
                                              .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    ComPtr<ID3D11Buffer> constants;
    Must(device->CreateBuffer(&constants_desc, nullptr, constants.GetAddressOf()), "CreateBuffer");
    const std::array<uint32_t, 4> sample_count = {samples, 0, 0, 0};
    const D3D11_BUFFER_DESC count_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA count_data = {.pSysMem = sample_count.data()};
    ComPtr<ID3D11Buffer> count_buffer;
    Must(device->CreateBuffer(&count_desc, &count_data, count_buffer.GetAddressOf()), "CreateBuffer count");
    D3D11_BLEND_DESC add_desc = {};
    add_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD,
                                .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE};
    ComPtr<ID3D11BlendState> add_blend;
    Must(device->CreateBlendState(&add_desc, add_blend.GetAddressOf()), "CreateBlendState");

    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto draw = [&](ID3D11Texture2D* target, UINT width, ID3D11PixelShader* shader, ID3D11BlendState* blend) {
      const ComPtr<ID3D11RenderTargetView> target_view = rtv(target);
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = HEIGHT, .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->OMSetBlendState(blend, nullptr, 0xFFFFFFFF);
      context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
      context->PSSetShader(shader, nullptr, 0);
      context->Draw(3, 0);
      context->OMSetRenderTargets(0, nullptr, nullptr);
    };
    // The lights filled with d, the copy as the host takes it.
    const ComPtr<ID3D11ShaderResourceView> table_view = srv(table_texture.Get());
    context->PSSetShaderResources(0, 1, table_view.GetAddressOf());
    context->PSSetConstantBuffers(0, 1, count_buffer.GetAddressOf());
    draw(light.Get(), WIDTH, fill.Get(), nullptr);
    draw(raw_arm.Get(), WIDTH, fill.Get(), nullptr);
    context->CopyResource(light_copy.Get(), light.Get());
    // The applies: t40 the copy, t41 the bounce.
    const ComPtr<ID3D11ShaderResourceView> copy_view = srv(light_copy.Get());
    const ComPtr<ID3D11ShaderResourceView> bounce_view = srv(bounce_texture.Get());
    ID3D11ShaderResourceView* apply_views[] = {copy_view.Get(), bounce_view.Get()};
    ID3D11ShaderResourceView* no_views[2] = {};
    context->PSSetShaderResources(0, 1, no_views);
    context->PSSetShaderResources(40, 2, apply_views);
    const ComPtr<ID3D11ShaderResourceView> share_view = (share ? srv(share_texture.Get()) : nullptr);
    context->PSSetShaderResources(52, 1, share_view.GetAddressOf());
    context->PSSetConstantBuffers(12, 1, constants.GetAddressOf());
    const auto set_round = [&](bool on) {
      light_bounce[22] = on ? 1.f : 0.f;
      context->UpdateSubresource(constants.Get(), 0, nullptr, light_bounce.data(), 0, 0);
    };
    set_round(false);
    draw(source.Get(), WIDTH, apply.Get(), nullptr);
    draw(raw_arm.Get(), WIDTH, apply.Get(), add_blend.Get());
    set_round(true);
    draw(light.Get(), WIDTH, apply.Get(), add_blend.Get());
    context->PSSetShaderResources(40, 2, no_views);

    // Read back: each target's samples side by side (RGBA32F).
    D3D11_TEXTURE2D_DESC staging_desc = {.Width = table_width, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                         .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Texture2D> staging;
    Must(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()), "staging");
    const auto read = [&](ID3D11Texture2D* target) {
      if (samples == 1) {
        // A single-sampled target: through the unpack too, as one sample (a Texture2DMS view needs MSAA: copy it into a
        // 1-sample MSAA-free path by drawing it with the table's layout).
        D3D11_TEXTURE2D_DESC desc = {};
        target->GetDesc(&desc);
        desc.SampleDesc = {.Count = 1};
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> single;
        Must(device->CreateTexture2D(&desc, nullptr, single.GetAddressOf()), "staging single");
        context->CopyResource(single.Get(), target);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Must(context->Map(single.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map");
        std::vector<float> values(static_cast<size_t>(WIDTH) * HEIGHT * 4);
        for (UINT y = 0; y < HEIGHT; ++y) {
          const auto* row = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
          for (UINT x = 0; x < WIDTH; ++x) {
            float* out = &values[(static_cast<size_t>(y) * WIDTH + x) * 4];
            if (desc.Format == DXGI_FORMAT_R11G11B10_FLOAT) {
              uint32_t word = 0;
              std::memcpy(&word, row + x * 4, 4);
              for (int channel = 0; channel < 3; ++channel) {
                out[channel] = static_cast<float>(Decode((word >> (11 * channel)) & ((1u << (FRACTION_BITS[channel] + 5)) - 1u), FRACTION_BITS[channel]));
              }
              out[3] = 1.f;
            } else {
              std::memcpy(out, row + x * 16, 16);
            }
          }
        }
        context->Unmap(single.Get(), 0);
        return values;
      }
      const ComPtr<ID3D11ShaderResourceView> view = srv(target);
      context->PSSetShaderResources(0, 1, view.GetAddressOf());
      context->PSSetConstantBuffers(0, 1, count_buffer.GetAddressOf());
      draw(unpacked.Get(), table_width, unpack.Get(), nullptr);
      context->PSSetShaderResources(0, 1, no_views);
      context->CopyResource(staging.Get(), unpacked.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map");
      std::vector<float> values(static_cast<size_t>(table_width) * HEIGHT * 4);
      for (UINT y = 0; y < HEIGHT; ++y) {
        std::memcpy(&values[static_cast<size_t>(y) * table_width * 4], static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch,
                    table_width * 16);
      }
      context->Unmap(staging.Get(), 0);
      return values;
    };
    const std::vector<float> d = read(light_copy.Get());
    const std::vector<float> stored = read(light.Get());
    const std::vector<float> raw = read(raw_arm.Get());
    const std::vector<float> s = read(source.Get());

    long long identity_off = 0;
    long long identity_judged = 0;
    long long edge_off = 0;
    long long edge_judged = 0;
    long long control_off = 0;
    long long control_judged = 0;
    long long own_off = 0;
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < table_width; ++x) {
        const size_t value = static_cast<size_t>(y) * table_width + x;
        const bool equal = !fast || ((x / samples + y) & 1u) == 0;
        for (int channel = 0; channel < 3; ++channel) {
          const size_t at = value * 4 + channel;
          const double reference = NearestEven(static_cast<double>(d[at] + s[at]), FRACTION_BITS[channel]);
          if (s[at] > 0.f) {
            ++control_judged;
            control_off += (raw[at] != reference) ? 1 : 0;
          }
          if (equal) {
            ++identity_judged;
            const double ulp = std::nextafter(s[at], INFINITY) - s[at];
            const double lowest = NearestEven(static_cast<float>(d[at] + (s[at] - ulp)), FRACTION_BITS[channel]);
            const double highest = NearestEven(static_cast<float>(d[at] + (s[at] + ulp)), FRACTION_BITS[channel]);
            own_off += (stored[at] < lowest || stored[at] > highest) ? 1 : 0;
            if (stored[at] != reference) {
              if (identity_off < 3) {
                std::printf("  %c at (%u, %u): d %.9g s %.9g stored %.9g, nearest %.9g\n", "RGB"[channel], x, y, d[at], s[at], stored[at], reference);
              }
              ++identity_off;
            }
          } else {
            ++edge_judged;
            edge_off += (stored[at] != raw[at]) ? 1 : 0;
          }
        }
      }
    }
    std::printf("%s: D5 off the nearest-even sum %lld of %lld; edge values off the raw arm %lld of %lld; raw arm off the "
                "nearest-even sum %lld of %lld with s > 0; D5 off the rounding of its own sum %lld\n",
                mode.c_str(), identity_off, identity_judged, edge_off, edge_judged, control_off, control_judged, own_off);
    std::printf("RESULT identity_off %lld of %lld edge_off %lld of %lld control_off %lld of %lld own_off %lld of %lld\n", identity_off,
                identity_judged, edge_off, edge_judged, control_off, control_judged, own_off, identity_judged);
    return (identity_off == 0 && edge_off == 0) ? 0 : 1;
  } catch (const std::exception& error) {
    std::printf("SETUP FAILURE: %s\n", error.what());
    return 2;
  }
}
