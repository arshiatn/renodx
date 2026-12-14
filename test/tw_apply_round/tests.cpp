/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * D5 on the GPU with the real apply (d_f16_audit_1212 rev 4, R-1623; lane f16i_1212): twattila/light_bounce_apply.hlsli
 * built by run.ps1 through stub_apply_host.hlsli (a flat surface, albedo 1) as the add-ons build it: per pixel
 * (light_bounce_apply), per sample under 4x MSAA (light_bounce_apply_ms) and once per pixel under 4x MSAA (Fast MSAA,
 * light_bounce_apply_ms_pixel); "share": per pixel with t52's share 0.7 (texel (5, 0).w; elsewhere unbound: 1) on
 * built ties (below), where a mad of `added`'s last product into D5's sum shows; "tie": per pixel, t52 unbound, on exact
 * format ties (below), where a half-up rule shows. An R11G11B10F light of 128 x 64 pixels (x 4 samples) filled with d:
 * every float11 / float10 code (0, the subnormals, up to the largest; channels and samples decorrelated; under Fast
 * MSAA every other pixel's samples all equal); bounce texels log-uniform 2^-12..2^13 (some 0).
 * The ties (share and tie): on the pixels of even x and y, the pixel's own texel alone in its window (every other
 * texel's alpha 0: weight 0), M a midpoint of the format's grid.
 *  - "share": d each channel's smallest subnormal, b makes s = RNE_f32(b x 0.7) = M in the binade where d is half of
 *    M's f32 ULP, with b x 0.7 > M exactly. An unfused sum is the f32 tie M + d, which rounds to M (even); a fused mad's
 *    lies above it and rounds up, and the format rounds that up where M's own tie goes to the even code below (about
 *    half).
 *  - "tie" (fable_ctl_invalid_1214 B-S1): d 0, b = M (from the subnormals to the binade below the top): the product is
 *    exact, so fused equals unfused, and D5 stores M's tie to even; a half-up rule stores the code above on about half.
 * Elsewhere d as above and the bounce of the ties' texels. Readback control (B-M2): every tie value's d is the mode's
 * (the smallest subnormal / 0) and its s a format midpoint: "ties <valid> of <2048 x 3>".
 * The host's order: the light copied (a multisampled copy under MSAA) to t40, then
 *  - the source s: the apply with LB.round_apply 0, blend off, into an RGBA32F twin (its own sample count);
 *  - the raw arm: the apply with LB.round_apply 0 added (ONE / ONE, the host's blend) into a second filled light;
 *  - with a twin apply (argument 6: the same apply without the fusion barrier): its source and raw arm too;
 *  - D5: the apply with LB.round_apply 1 added into the light (RT1 unbound: the players' form);
 *  - A6: D5 again into a third filled light with the export e at RT1 (RGBA32F, cleared to alpha 1, blend off; the host's
 *    dump-frame form, light_bounce.hpp; under MSAA too, which the host never binds: extra coverage).
 * Per channel value (sample) the reference RNE_t(f32(d + s)) (t float11 / float10, saturating). Prints "RESULT
 * identity_off <n> of <m> edge_off <e> of <f> control_off <c> of <k> own_off <o> of <m> export_off <x> of <m> bind_off
 * <b> of <v> plain_off <p> of <q> ties <t> of <u> lower <l> tie_off <i>":
 *  identity_off D5's values off the reference (Fast MSAA: on the equal-sample pixels); edge_off Fast MSAA's
 *  differing-sample pixels' values off the raw arm's bytes; control_off the raw arm's values off the reference where
 *  s > 0; own_off D5's values (as identity_off's) outside RNE_t(f32(d + s')) for every s' within half an f32 ULP of s
 *  (B-M1): the rounding of D5's own sum, fused or not (half the ULP above s: at a power of two the low side spans one
 *  ULP of the binade below, and B1's interval still holds; B5-own is information only since the barrier);
 *  export_off A6's values (as identity_off's) off RNE_t(f32(d + e))
 *  or not covered by the export (e.a != 0); bind_off A6's stored values that differ from D5's (the export bound or not);
 *  plain_off the twin's source and raw-arm values (s's 4 channels bit for bit, the raw arm's 3) that differ from this
 *  apply's (0 of 0 without a twin); ties / lower / tie_off: valid tie values, those whose reference is the lower code,
 *  D5's tie values off the reference.
 * run.ps1 holds the bars. Arguments: <mode: pixel | sample | fast | share | tie> <apply cso> <fill cso> <unpack cso>
 * <vs cso> [<twin apply cso>]. Exit (B-N1: it follows the arm's bars, run.ps1 checks it against the counts): 0 when
 * identity_off, edge_off, export_off, bind_off and plain_off are 0 and, in share / tie, every tie value valid; else 1;
 * 2 on a setup failure. GPU by default; WARP with RENODX_TW_TEST_WARP=1 (tw_device.hpp).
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

// The float11 / float10 grid's step at `value` > 0 (the subnormals' below 2^-14).
double GridStep(double value, int fraction_bits) {
  return std::ldexp(1.0, std::max(static_cast<int>(std::floor(std::log2(value))), -14) - fraction_bits);
}

// Nearest even on the float11 / float10 grid, saturating at the largest finite value (D3D11.3 3.2.2).
double NearestEven(double value, int fraction_bits) {
  const double largest = (2.0 - std::ldexp(1.0, -fraction_bits)) * 32768.0;
  if (value >= largest) return largest;
  if (value <= 0.0) return 0.0;
  const double step = GridStep(value, fraction_bits);
  return std::min(std::nearbyint(value / step) * step, largest);
}

}  // namespace

int main(int argc, char** argv) {
  const std::string mode = (argc >= 2) ? argv[1] : "";
  if (argc < 6 || (mode != "pixel" && mode != "sample" && mode != "fast" && mode != "share" && mode != "tie")) {
    std::printf("usage: apply_round_gpu.exe <pixel|sample|fast|share|tie> <apply cso> <fill cso> <unpack cso> <vs cso> [<twin apply cso>]\n");
    return 2;
  }
  const bool share = (mode == "share");
  const bool exact_tie = (mode == "tie");
  const bool ties = share || exact_tie;
  const UINT samples = (mode == "pixel" || ties) ? 1 : 4;
  const bool fast = (mode == "fast");
  const bool twin = (argc >= 7);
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
    const ComPtr<ID3D11PixelShader> twin_apply = twin ? pixel_shader(argv[6]) : nullptr;
    const std::vector<char> vertex_code = ReadFile(argv[5]);
    ComPtr<ID3D11VertexShader> vertex_shader;
    Must(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, vertex_shader.GetAddressOf()), "VS");

    // The table of d: per channel its format's codes, walked with a stride (decorrelates channels and samples).
    const UINT table_width = WIDTH * samples;
    const uint32_t tie_code = share ? 1u : 0u;  // the ties' d: the smallest subnormal ("share") or 0 ("tie")
    std::vector<float> table(static_cast<size_t>(table_width) * HEIGHT * 4);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < table_width; ++x) {
        const size_t value = static_cast<size_t>(y) * table_width + x;
        // Fast MSAA: every other pixel's samples all hold sample 0's light.
        const size_t source = (fast && ((x / samples + y) & 1u) == 0) ? (value - (x % samples)) : value;
        const bool tie = ties && (x % 2u) == 0 && (y % 2u) == 0;
        for (int channel = 0; channel < 3; ++channel) {
          const int bits = FRACTION_BITS[channel];
          const uint32_t codes = 31u << bits;
          const auto code = static_cast<uint32_t>((source * (channel == 0 ? 1u : (channel == 1 ? 7u : 13u)) + channel * 101u) % codes);
          table[value * 4 + channel] = static_cast<float>(Decode(tie ? tie_code : code, bits));
        }
        table[value * 4 + 3] = 1.f;
      }
    }
    // The bounce texels: log-uniform 2^-12..2^13 per channel (one in 16 black), alpha 10 (the surface's distance).
    std::mt19937 random(1212);
    std::uniform_real_distribution<float> exponent(-12.f, 13.f);
    // share / tie: only the ties' texels, each channel's b for a random midpoint M (see the header).
    std::vector<float> bounce(static_cast<size_t>(WIDTH) * HEIGHT * 4);
    for (size_t texel = 0; texel < static_cast<size_t>(WIDTH) * HEIGHT; ++texel) {
      if (ties) {
        const bool tie = (texel % WIDTH) % 2u == 0 && (texel / WIDTH) % 2u == 0;
        for (int channel = 0; channel < 3 && tie; ++channel) {
          const int bits = FRACTION_BITS[channel];
          float b = 0.f;
          if (exact_tie) {
            // A binade from the subnormals (-15) to the one below the top (14): M has bits + 2 significant bits, exact.
            const int binade = static_cast<int>(random() % 30u) - 15;
            const double leading = (binade == -15) ? 0.0 : static_cast<double>(1u << bits);
            b = static_cast<float>(std::ldexp(leading + static_cast<double>(random() % (1u << bits)) + 0.5, std::max(binade, -14) - bits));
          }
          // "share": above 32 b's steps (x 0.7) can pass over M's half ULP: then another M.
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
    const auto light_target = [&]() { return texture(WIDTH, DXGI_FORMAT_R11G11B10_FLOAT, samples, target_bind, nullptr); };
    const auto float_target = [&]() { return texture(WIDTH, DXGI_FORMAT_R32G32B32A32_FLOAT, samples, target_bind, nullptr); };
    const ComPtr<ID3D11Texture2D> light = light_target();
    const ComPtr<ID3D11Texture2D> raw_arm = light_target();
    const ComPtr<ID3D11Texture2D> light_a6 = light_target();
    const ComPtr<ID3D11Texture2D> light_copy = texture(WIDTH, DXGI_FORMAT_R11G11B10_FLOAT, samples, D3D11_BIND_SHADER_RESOURCE, nullptr);
    const ComPtr<ID3D11Texture2D> source = float_target();
    const ComPtr<ID3D11Texture2D> export_target = float_target();
    const ComPtr<ID3D11Texture2D> twin_source = twin ? float_target() : nullptr;
    const ComPtr<ID3D11Texture2D> twin_raw_arm = twin ? light_target() : nullptr;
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
    // The host's (light_bounce.hpp): independent, RT0 added, RT1..7 nothing; with the export RT1 unblended.
    D3D11_BLEND_DESC add_desc = {.IndependentBlendEnable = TRUE};
    add_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD,
                                .SrcBlendAlpha = D3D11_BLEND_ZERO, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE};
    D3D11_BLEND_DESC export_desc = add_desc;
    export_desc.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    ComPtr<ID3D11BlendState> add_blend;
    Must(device->CreateBlendState(&add_desc, add_blend.GetAddressOf()), "CreateBlendState");
    ComPtr<ID3D11BlendState> export_blend;
    Must(device->CreateBlendState(&export_desc, export_blend.GetAddressOf()), "CreateBlendState export");

    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    // `second`: RT1 beside `target` (A6's export).
    const auto draw = [&](ID3D11Texture2D* target, UINT width, ID3D11PixelShader* shader, ID3D11BlendState* blend,
                          ID3D11Texture2D* second) {
      const ComPtr<ID3D11RenderTargetView> target_view = rtv(target);
      const ComPtr<ID3D11RenderTargetView> second_view = (second != nullptr) ? rtv(second) : nullptr;
      ID3D11RenderTargetView* views[] = {target_view.Get(), second_view.Get()};
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = HEIGHT, .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->OMSetBlendState(blend, nullptr, 0xFFFFFFFF);
      context->OMSetRenderTargets((second != nullptr) ? 2 : 1, views, nullptr);
      context->PSSetShader(shader, nullptr, 0);
      context->Draw(3, 0);
      context->OMSetRenderTargets(0, nullptr, nullptr);
    };
    // The lights filled with d, the copy as the host takes it.
    const ComPtr<ID3D11ShaderResourceView> table_view = srv(table_texture.Get());
    context->PSSetShaderResources(0, 1, table_view.GetAddressOf());
    context->PSSetConstantBuffers(0, 1, count_buffer.GetAddressOf());
    for (ID3D11Texture2D* filled : {light.Get(), raw_arm.Get(), light_a6.Get(), twin_raw_arm.Get()}) {
      if (filled != nullptr) draw(filled, WIDTH, fill.Get(), nullptr, nullptr);
    }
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
    draw(source.Get(), WIDTH, apply.Get(), nullptr, nullptr);
    draw(raw_arm.Get(), WIDTH, apply.Get(), add_blend.Get(), nullptr);
    if (twin) {
      draw(twin_source.Get(), WIDTH, twin_apply.Get(), nullptr, nullptr);
      draw(twin_raw_arm.Get(), WIDTH, twin_apply.Get(), add_blend.Get(), nullptr);
    }
    set_round(true);
    draw(light.Get(), WIDTH, apply.Get(), add_blend.Get(), nullptr);
    constexpr std::array<float, 4> NOT_DRAWN = {0.f, 0.f, 0.f, 1.f};
    context->ClearRenderTargetView(rtv(export_target.Get()).Get(), NOT_DRAWN.data());
    draw(light_a6.Get(), WIDTH, apply.Get(), export_blend.Get(), export_target.Get());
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
      draw(unpacked.Get(), table_width, unpack.Get(), nullptr, nullptr);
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
    const std::vector<float> stored_a6 = read(light_a6.Get());
    const std::vector<float> e = read(export_target.Get());
    const std::vector<float> twin_s = twin ? read(twin_source.Get()) : std::vector<float>();
    const std::vector<float> twin_raw = twin ? read(twin_raw_arm.Get()) : std::vector<float>();

    long long identity_off = 0;
    long long identity_judged = 0;
    long long edge_off = 0;
    long long edge_judged = 0;
    long long control_off = 0;
    long long control_judged = 0;
    long long own_off = 0;
    long long export_off = 0;
    long long bind_off = 0;
    long long bind_judged = 0;
    long long plain_off = 0;
    long long plain_judged = 0;
    long long ties_valid = 0;
    long long ties_judged = 0;
    long long ties_lower = 0;
    long long tie_off = 0;
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < table_width; ++x) {
        const size_t value = static_cast<size_t>(y) * table_width + x;
        const bool equal = !fast || ((x / samples + y) & 1u) == 0;
        const bool tie = ties && (x % 2u) == 0 && (y % 2u) == 0;
        const bool covered = (e[value * 4 + 3] == 0.f);
        if (twin) {
          plain_judged += 7;
          for (int channel = 0; channel < 4; ++channel) {
            plain_off += (std::memcmp(&s[value * 4 + channel], &twin_s[value * 4 + channel], sizeof(float)) != 0) ? 1 : 0;
          }
          for (int channel = 0; channel < 3; ++channel) {
            const size_t at = value * 4 + channel;
            if (raw[at] != twin_raw[at] && plain_off < 3) {
              std::printf("  twin %c at (%u, %u): raw %.9g, the twin's %.9g\n", "RGB"[channel], x, y, raw[at], twin_raw[at]);
            }
            plain_off += (raw[at] != twin_raw[at]) ? 1 : 0;
          }
        }
        for (int channel = 0; channel < 3; ++channel) {
          const size_t at = value * 4 + channel;
          const double reference = NearestEven(static_cast<double>(d[at] + s[at]), FRACTION_BITS[channel]);
          ++bind_judged;
          bind_off += (stored_a6[at] != stored[at]) ? 1 : 0;
          if (s[at] > 0.f) {
            ++control_judged;
            control_off += (raw[at] != reference) ? 1 : 0;
          }
          if (tie) {
            // B-M2: the tie as built (d the mode's, s a midpoint of the format's grid), and which code is the reference.
            ++ties_judged;
            const double step = (s[at] > 0.f) ? GridStep(s[at], FRACTION_BITS[channel]) : 0.0;
            const bool midpoint = step > 0.0 && (s[at] / step - std::floor(s[at] / step)) == 0.5;
            ties_valid += (midpoint && d[at] == static_cast<float>(Decode(tie_code, FRACTION_BITS[channel]))) ? 1 : 0;
            ties_lower += (midpoint && reference == std::floor(s[at] / step) * step) ? 1 : 0;
            tie_off += (stored[at] != reference) ? 1 : 0;
          }
          if (equal) {
            ++identity_judged;
            const double half_ulp = (std::nextafter(s[at], INFINITY) - s[at]) / 2.0;
            const double lowest = NearestEven(static_cast<float>(d[at] + (s[at] - half_ulp)), FRACTION_BITS[channel]);
            const double highest = NearestEven(static_cast<float>(d[at] + (s[at] + half_ulp)), FRACTION_BITS[channel]);
            own_off += (stored[at] < lowest || stored[at] > highest) ? 1 : 0;
            if (stored[at] != reference) {
              if (identity_off < 3) {
                std::printf("  %c at (%u, %u): d %.9g s %.9g stored %.9g, nearest %.9g\n", "RGB"[channel], x, y, d[at], s[at], stored[at], reference);
              }
              ++identity_off;
            }
            const double exported = NearestEven(static_cast<double>(d[at] + e[at]), FRACTION_BITS[channel]);
            if (!covered || stored_a6[at] != exported) {
              if (export_off < 3) {
                std::printf("  A6 %c at (%u, %u): d %.9g e %.9g (alpha %g) stored %.9g, nearest %.9g\n", "RGB"[channel], x, y, d[at], e[at],
                            e[value * 4 + 3], stored_a6[at], exported);
              }
              ++export_off;
            }
          } else {
            ++edge_judged;
            edge_off += (stored[at] != raw[at]) ? 1 : 0;
          }
        }
      }
    }
    std::printf("%s: D5 off the nearest-even sum %lld of %lld; edge values off the raw arm %lld of %lld; raw arm off the "
                "nearest-even sum %lld of %lld with s > 0; D5 off the rounding of its own sum %lld; A6 off its export's sum %lld; "
                "A6 stored off D5's %lld of %lld; twin's plain path off %lld of %lld; ties valid %lld of %lld (lower-code reference "
                "%lld, D5 off on ties %lld)\n",
                mode.c_str(), identity_off, identity_judged, edge_off, edge_judged, control_off, control_judged, own_off, export_off,
                bind_off, bind_judged, plain_off, plain_judged, ties_valid, ties_judged, ties_lower, tie_off);
    std::printf("RESULT identity_off %lld of %lld edge_off %lld of %lld control_off %lld of %lld own_off %lld of %lld export_off %lld of %lld "
                "bind_off %lld of %lld plain_off %lld of %lld ties %lld of %lld lower %lld tie_off %lld\n",
                identity_off, identity_judged, edge_off, edge_judged, control_off, control_judged, own_off, identity_judged, export_off,
                identity_judged, bind_off, bind_judged, plain_off, plain_judged, ties_valid, ties_judged, ties_lower, tie_off);
    const bool ties_built = !ties || (ties_judged == static_cast<long long>(WIDTH / 2) * (HEIGHT / 2) * 3 && ties_valid == ties_judged);
    return (identity_off == 0 && edge_off == 0 && export_off == 0 && bind_off == 0 && plain_off == 0 && ties_built) ? 0 : 1;
  } catch (const std::exception& error) {
    std::printf("SETUP FAILURE: %s\n", error.what());
    return 2;
  }
}
