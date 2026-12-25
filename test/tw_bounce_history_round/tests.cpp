/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Histories in 16-bit floats on the GPU (stored_float.hlsli NearestHalf, OP-429; R-1623): the real Light Bounce resolve
 * (twattila/light_bounce_resolve.hlsli under stub_light_bounce.hlsli: a still camera, one surface; Directional off or on), its
 * trace's kept Checkerboard blocks (stub_checkerboard.hlsli: the camera pans) and the host games' rt_bounce_resolve.hlsli. Each
 * runs 600 frames into the targets the add-ons make (RGBA16F / R16F) and, as the reference, without the rounding into an
 * RGBA32F / R32F twin of them, with the same inputs (paired). 256 texels, c_i log-spread over [0.25, 4), traced_t =
 * c_i (1 + 0.05 n_t) (n uniform in [-1, 1]); Directional's g / zonal the same way; history share 0.95 (the resolve) / 24
 * frames (rt_bounce_resolve); frames 120-599 judged.
 * Per output channel and texel b_i = mean_t(|h16| - |h32|) / ulp16(mean_t |h32|); B = mean of b_i, SE from their spread
 * (sign-aware: negative = toward zero). Prints "RUN <kind> <arm> <noise offset>", then "RESULT <output> B <b> SE <se> N <n>"
 * for each output; run.ps1 holds the bars.
 * checkerboard_shuffled: Directional and Checkerboard on; on odd frames the real trace (one 16 x 16 block) writes each
 * chain's own trace targets from its history and the resolve re-pins them; c_i of texel x 97 mod 256 (no smooth ramp under
 * the pan, which would beat with it), the noise's frame index + <noise offset>.
 * Argument: a file, a run a line: <kind: resolve | resolve_sh | checkerboard_shuffled | rt_resolve> <arm> <noise offset>;
 * <kind>.<arm>.cso, <kind>.reference.cso (the trace's: trace_cb.*) and vs.cso lie beside the program. Exit 0, 2 on a
 * setup failure.
 */

#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_device.hpp"

namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT SIDE = 16;
constexpr UINT TEXELS = SIDE * SIDE;
constexpr int FRAMES = 600;
constexpr int FIRST_JUDGED = 120;

std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("no " + path);
  return {(std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()};
}

void Must(HRESULT result, const char* what) {
  if (FAILED(result)) throw std::runtime_error(std::string(what) + " failed: " + std::to_string(result));
}

// Uniform in [-1, 1] from (texel, frame, channel).
float Noise(uint32_t texel, uint32_t frame, uint32_t channel) {
  uint32_t h = texel * 0x9E3779B1u ^ frame * 0x85EBCA77u ^ channel * 0xC2B2AE3Du;
  h ^= h >> 16;
  h *= 0x7FEB352Du;
  h ^= h >> 15;
  h *= 0x846CA68Bu;
  h ^= h >> 16;
  return static_cast<float>(h) / 4294967295.f * 2.f - 1.f;
}

double Ulp16(double value) {
  return std::ldexp(1.0, std::max(static_cast<int>(std::floor(std::log2(std::max(value, std::ldexp(1.0, -14))))), -14) - 10);
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11Texture2D> staging;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

Texture Make(ID3D11Device* device, DXGI_FORMAT format, UINT bind) {
  Texture made;
  made.format = format;
  D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 1, .Format = format,
                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind | D3D11_BIND_SHADER_RESOURCE};
  Must(device->CreateTexture2D(&desc, nullptr, made.texture.GetAddressOf()), "CreateTexture2D");
  Must(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.srv.GetAddressOf()), "SRV");
  if ((bind & D3D11_BIND_RENDER_TARGET) != 0) Must(device->CreateRenderTargetView(made.texture.Get(), nullptr, made.rtv.GetAddressOf()), "RTV");
  if ((bind & D3D11_BIND_UNORDERED_ACCESS) != 0) Must(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.uav.GetAddressOf()), "UAV");
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Must(device->CreateTexture2D(&desc, nullptr, made.staging.GetAddressOf()), "staging");
  return made;
}

// `texture`'s texels as floats (`channels` a texel).
std::vector<float> Read(ID3D11DeviceContext* context, const Texture& texture, int channels) {
  context->CopyResource(texture.staging.Get(), texture.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(texture.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map");
  std::vector<float> values(static_cast<size_t>(TEXELS) * channels);
  const bool half = texture.format == DXGI_FORMAT_R16G16B16A16_FLOAT || texture.format == DXGI_FORMAT_R16_FLOAT;
  for (UINT y = 0; y < SIDE; ++y) {
    const auto* row = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
    for (UINT x = 0; x < SIDE; ++x) {
      for (int c = 0; c < channels; ++c) {
        float value = 0.f;
        if (half) {
          uint16_t bits = 0;
          std::memcpy(&bits, row + (static_cast<size_t>(x) * channels + c) * 2, 2);
          const uint32_t sign = (bits & 0x8000u) << 16;
          const uint32_t exponent = (bits >> 10) & 0x1Fu;
          const uint32_t mantissa = bits & 0x3FFu;
          if (exponent == 0) {
            value = std::ldexp(static_cast<float>(mantissa), -24);
            if (sign != 0) value = -value;
          } else {
            const uint32_t word = sign | ((exponent + 112u) << 23) | (mantissa << 13);
            std::memcpy(&value, &word, 4);
          }
        } else {
          std::memcpy(&value, row + (static_cast<size_t>(x) * channels + c) * 4, 4);
        }
        values[(static_cast<size_t>(y) * SIDE + x) * channels + c] = value;
      }
    }
  }
  context->Unmap(texture.staging.Get(), 0);
  return values;
}

// The per-output bias accumulators: sums over the judged frames of |h16| - |h32| and |h32| per texel channel.
struct Bias {
  std::string name;
  int channels = 0;
  std::vector<double> difference;
  std::vector<double> reference;
};

void Accumulate(Bias* bias, const std::vector<float>& h16, const std::vector<float>& h32, int stride, int first) {
  for (UINT texel = 0; texel < TEXELS; ++texel) {
    for (int c = 0; c < bias->channels; ++c) {
      const size_t at = static_cast<size_t>(texel) * stride + first + c;
      const size_t index = static_cast<size_t>(texel) * bias->channels + c;
      bias->difference[index] += std::abs(h16[at]) - std::abs(h32[at]);
      bias->reference[index] += std::abs(h32[at]);
    }
  }
}

void Report(const Bias& bias, int frames) {
  std::vector<double> b;
  for (size_t index = 0; index < bias.difference.size(); ++index) {
    const double mean_reference = bias.reference[index] / frames;
    if (mean_reference <= 0.0) continue;
    b.push_back(bias.difference[index] / frames / Ulp16(mean_reference));
  }
  double sum = 0.0;
  for (const double value : b) sum += value;
  const double mean = sum / static_cast<double>(b.size());
  double squares = 0.0;
  for (const double value : b) squares += (value - mean) * (value - mean);
  const double se = std::sqrt(squares / static_cast<double>(b.size() - 1) / static_cast<double>(b.size()));
  std::printf("RESULT %s B %+.4f SE %.4f N %zu\n", bias.name.c_str(), mean, se, b.size());
}

void Run(ID3D11Device* device, ID3D11DeviceContext* context, const std::string& kind, const std::string& arm, uint32_t noise_offset) {
  const bool checkerboard = (kind == "checkerboard_shuffled");
  const bool directional = (kind == "resolve_sh") || checkerboard;
  const bool compute = (kind == "rt_resolve");
  const std::string shaders = (checkerboard ? "checkerboard" : kind);
  const std::vector<char> arm_code = ReadFile(shaders + "." + arm + ".cso");
  const std::vector<char> reference_code = ReadFile(shaders + ".reference.cso");

  // The inputs (RGBA32F / R32F, rewritten each frame): the trace (rgb, alpha its distance 4), Directional's (g, w) and
  // zonal; rt_bounce_resolve's positions (a wall 4 m before the camera at 0, w the distance)
  // and normals ((0, 0, -1) x 0.5 + 0.5).
  const UINT input_bind = 0;
  const Texture traced = Make(device, DXGI_FORMAT_R32G32B32A32_FLOAT, input_bind);
  const Texture traced_sh = Make(device, DXGI_FORMAT_R32G32B32A32_FLOAT, input_bind);
  const Texture traced_zonal = Make(device, DXGI_FORMAT_R32_FLOAT, input_bind);
  const Texture positions = Make(device, DXGI_FORMAT_R32G32B32A32_FLOAT, input_bind);
  const Texture normals = Make(device, DXGI_FORMAT_R32G32B32A32_FLOAT, input_bind);
  std::vector<float> position_values(TEXELS * 4);
  std::vector<float> normal_values(TEXELS * 4);
  for (UINT texel = 0; texel < TEXELS; ++texel) {
    const float x = (static_cast<float>(texel % SIDE) + 0.5f) / SIDE * 2.f - 1.f;
    const float y = 1.f - (static_cast<float>(texel / SIDE) + 0.5f) / SIDE * 2.f;
    position_values[texel * 4 + 0] = 4.f * x;
    position_values[texel * 4 + 1] = 4.f * y;
    position_values[texel * 4 + 2] = 4.f;
    position_values[texel * 4 + 3] = 4.f * std::sqrt(x * x + y * y + 1.f);
    normal_values[texel * 4 + 0] = 0.5f;
    normal_values[texel * 4 + 1] = 0.5f;
  }
  context->UpdateSubresource(positions.texture.Get(), 0, nullptr, position_values.data(), SIDE * 16, 0);
  context->UpdateSubresource(normals.texture.Get(), 0, nullptr, normal_values.data(), SIDE * 16, 0);

  // The two chains (f16 with the arm, the f32 twin with the reference), each two of every history target.
  struct Chain {
    std::array<std::array<Texture, 4>, 2> targets;  // o0, o1 (frames), o2, o3; rt_resolve: resolved, positions
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11ComputeShader> compute;
    std::array<Texture, 3> traced;  // checkerboard: the trace's own targets (bounce, (g, w), zonal)
    ComPtr<ID3D11PixelShader> trace;
  };
  std::array<Chain, 2> chains;
  for (int chain = 0; chain < 2; ++chain) {
    const bool half = (chain == 0);
    const std::vector<char>& code = half ? arm_code : reference_code;
    const UINT bind = compute ? D3D11_BIND_UNORDERED_ACCESS : D3D11_BIND_RENDER_TARGET;
    for (auto& set : chains[chain].targets) {
      set[0] = Make(device, half ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, bind);
      set[1] = Make(device, compute ? DXGI_FORMAT_R32G32B32A32_FLOAT : (half ? DXGI_FORMAT_R16_FLOAT : DXGI_FORMAT_R32_FLOAT), bind);
      set[2] = Make(device, half ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, bind);
      set[3] = Make(device, half ? DXGI_FORMAT_R16_FLOAT : DXGI_FORMAT_R32_FLOAT, bind);
    }
    if (checkerboard) {
      const std::vector<char> trace_code = ReadFile("trace_cb." + (half ? arm : "reference") + ".cso");
      Must(device->CreatePixelShader(trace_code.data(), trace_code.size(), nullptr, chains[chain].trace.GetAddressOf()), "CreatePixelShader (trace)");
      chains[chain].traced[0] = Make(device, half ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
      chains[chain].traced[1] = Make(device, half ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
      chains[chain].traced[2] = Make(device, half ? DXGI_FORMAT_R16_FLOAT : DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET);
    }
    if (compute) {
      Must(device->CreateComputeShader(code.data(), code.size(), nullptr, chains[chain].compute.GetAddressOf()), "CreateComputeShader");
    } else {
      Must(device->CreatePixelShader(code.data(), code.size(), nullptr, chains[chain].pixel.GetAddressOf()), "CreatePixelShader");
    }
  }
  ComPtr<ID3D11VertexShader> vertex_shader;
  if (!compute) {
    const std::vector<char> vertex_code = ReadFile("vs.cso");
    Must(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, vertex_shader.GetAddressOf()), "CreateVertexShader");
  }

  // Constants: the Light Bounce's (b12, light_bounce.h: history 0.95, scale 1, directional), rt_bounce_resolve's (b0:
  // last frame's and this one's camera, x and y over z, sizes, settings: 24 frames, last frame usable after the first, scale 1).
  std::array<float, 40> constant_floats = {};
  if (compute) {
    for (const size_t camera : {0u, 16u}) {
      constant_floats[camera + 0] = 1.f;
      constant_floats[camera + 5] = 1.f;
      constant_floats[camera + 11] = 1.f;
      constant_floats[camera + 14] = 1.f;
    }
    const std::array<uint32_t, 4> sizes = {SIDE, SIDE, SIDE, SIDE};
    std::memcpy(&constant_floats[32], sizes.data(), 16);
    constant_floats[36] = 24.f;
    constant_floats[38] = 1.f;
  } else {
    constant_floats[5] = 1.f;    // scale
    constant_floats[6] = 0.95f;  // history
    constant_floats[9] = checkerboard ? 1.f : 0.f;
    constant_floats[17] = directional ? 1.f : 0.f;
  }
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(constant_floats), .Usage = D3D11_USAGE_DEFAULT,
                                            .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> constants;
  Must(device->CreateBuffer(&constants_desc, nullptr, constants.GetAddressOf()), "CreateBuffer");
  context->UpdateSubresource(constants.Get(), 0, nullptr, constant_floats.data(), 0, 0);
  constexpr std::array<FLOAT, 4> NOTHING = {};
  for (auto& chain : chains) {
    for (auto& set : chain.targets) {
      for (auto& target : set) {
        if (target.rtv) context->ClearRenderTargetView(target.rtv.Get(), NOTHING.data());
        if (target.uav) context->ClearUnorderedAccessViewFloat(target.uav.Get(), NOTHING.data());
      }
    }
  }
  const D3D11_VIEWPORT viewport = {.Width = SIDE, .Height = SIDE, .MaxDepth = 1.f};

  std::vector<Bias> biases;
  const auto add_bias = [&](const char* name, int channels) {
    biases.push_back({.name = name, .channels = channels, .difference = std::vector<double>(TEXELS * channels),
                      .reference = std::vector<double>(TEXELS * channels)});
  };
  add_bias(compute ? "rt_bounce_resolve_rgb" : "o0_rgb", 3);
  if (directional) {
    add_bias("o2_g", 3);
    add_bias("o2_w", 1);
    add_bias("o3_zonal", 1);
  }

  std::vector<float> traced_values(TEXELS * 4);
  std::vector<float> sh_values(TEXELS * 4);
  std::vector<float> zonal_values(TEXELS);
  for (int frame = 0; frame < FRAMES; ++frame) {
    for (UINT texel = 0; texel < TEXELS; ++texel) {
      const UINT ramp = checkerboard ? (texel * 97u) % TEXELS : texel;
      const float c = 0.25f * std::exp2(4.f * static_cast<float>(ramp) / TEXELS);
      const uint32_t noise_frame = static_cast<uint32_t>(frame) + noise_offset;
      for (uint32_t channel = 0; channel < 3; ++channel) {
        traced_values[texel * 4 + channel] = c * (1.f + 0.05f * Noise(texel, noise_frame, channel)) * (1.f - 0.15f * channel);
        sh_values[texel * 4 + channel] = 0.3f * c * (1.f + 0.05f * Noise(texel, noise_frame, channel + 4)) * ((channel == 1) ? -1.f : 1.f);
      }
      // The trace's distance: the stub's (checkerboard: the view position's length), else 4.
      const float texel_x = static_cast<float>(texel % SIDE) + 0.5f;
      const float texel_y = static_cast<float>(texel / SIDE) + 0.5f;
      traced_values[texel * 4 + 3] = checkerboard ? std::sqrt(texel_x * texel_x + texel_y * texel_y + 16.f) : 4.f;
      sh_values[texel * 4 + 3] = 0.f;
      zonal_values[texel] = 0.1f * c * (1.f + 0.05f * Noise(texel, noise_frame, 8));
    }
    context->UpdateSubresource(traced.texture.Get(), 0, nullptr, traced_values.data(), SIDE * 16, 0);
    context->UpdateSubresource(traced_sh.texture.Get(), 0, nullptr, sh_values.data(), SIDE * 16, 0);
    context->UpdateSubresource(traced_zonal.texture.Get(), 0, nullptr, zonal_values.data(), SIDE * 4, 0);
    if (compute && frame == 1) {
      constant_floats[37] = 1.f;  // last frame's resolve usable from the second frame
      context->UpdateSubresource(constants.Get(), 0, nullptr, constant_floats.data(), 0, 0);
    }
    const int write = frame & 1;
    const int read = write ^ 1;
    // Checkerboard: odd frames are the kept block's (LB.frame's parity, 0-63).
    const bool kept = checkerboard && (frame & 1) != 0;
    if (checkerboard) {
      constant_floats[7] = static_cast<float>(frame % 64);
      context->UpdateSubresource(constants.Get(), 0, nullptr, constant_floats.data(), 0, 0);
    }
    for (auto& chain : chains) {
      auto& out = chain.targets[write];
      auto& in = chain.targets[read];
      if (compute) {
        ID3D11ShaderResourceView* views[] = {traced.srv.Get(), positions.srv.Get(), in[0].srv.Get(), in[1].srv.Get(), normals.srv.Get()};
        ID3D11UnorderedAccessView* uavs[] = {out[0].uav.Get(), out[1].uav.Get()};
        context->CSSetShader(chain.compute.Get(), nullptr, 0);
        context->CSSetShaderResources(0, 5, views);
        context->CSSetUnorderedAccessViews(0, 2, uavs, nullptr);
        context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
        context->Dispatch(SIDE / 8, SIDE / 8, 1);
        ID3D11UnorderedAccessView* none[2] = {};
        context->CSSetUnorderedAccessViews(0, 2, none, nullptr);
        ID3D11ShaderResourceView* no_views[5] = {};
        context->CSSetShaderResources(0, 5, no_views);
      } else {
        context->PSSetConstantBuffers(12, 1, constants.GetAddressOf());
        context->VSSetShader(vertex_shader.Get(), nullptr, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->RSSetViewports(1, &viewport);
        if (kept) {
          // The trace: t41 the history, t58 / t59 Directional's, into the chain's own trace targets.
          ID3D11RenderTargetView* trace_rtvs[] = {chain.traced[0].rtv.Get(), chain.traced[1].rtv.Get(), chain.traced[2].rtv.Get()};
          context->OMSetRenderTargets(3, trace_rtvs, nullptr);
          context->PSSetShaderResources(41, 1, in[0].srv.GetAddressOf());
          ID3D11ShaderResourceView* history_sh[] = {in[2].srv.Get(), in[3].srv.Get()};
          context->PSSetShaderResources(58, 2, history_sh);
          context->PSSetShader(chain.trace.Get(), nullptr, 0);
          context->Draw(3, 0);
          context->OMSetRenderTargets(0, nullptr, nullptr);
          ID3D11ShaderResourceView* no_views[2] = {};
          context->PSSetShaderResources(41, 1, no_views);
          context->PSSetShaderResources(58, 2, no_views);
        }
        ID3D11ShaderResourceView* trace_view = kept ? chain.traced[0].srv.Get() : traced.srv.Get();
        ID3D11RenderTargetView* rtvs[] = {out[0].rtv.Get(), out[1].rtv.Get(), out[2].rtv.Get(), out[3].rtv.Get()};
        context->OMSetRenderTargets(4, rtvs, nullptr);
        // t40 the trace, t41 the history, t48 its frame counts, t56-t59 Directional's trace and history.
        ID3D11ShaderResourceView* low[] = {trace_view, in[0].srv.Get()};
        context->PSSetShaderResources(40, 2, low);
        context->PSSetShaderResources(48, 1, in[1].srv.GetAddressOf());
        ID3D11ShaderResourceView* high[] = {kept ? chain.traced[1].srv.Get() : traced_sh.srv.Get(),
                                            kept ? chain.traced[2].srv.Get() : traced_zonal.srv.Get(), in[2].srv.Get(), in[3].srv.Get()};
        context->PSSetShaderResources(56, 4, high);
        context->PSSetConstantBuffers(12, 1, constants.GetAddressOf());
        context->PSSetShader(chain.pixel.Get(), nullptr, 0);
        context->VSSetShader(vertex_shader.Get(), nullptr, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->RSSetViewports(1, &viewport);
        context->Draw(3, 0);
        context->OMSetRenderTargets(0, nullptr, nullptr);
        ID3D11ShaderResourceView* no_views[4] = {};
        context->PSSetShaderResources(40, 2, no_views);
        context->PSSetShaderResources(48, 1, no_views);
        context->PSSetShaderResources(56, 4, no_views);
      }
    }
    if (frame < FIRST_JUDGED) continue;
    const std::vector<float> h16 = Read(context, chains[0].targets[write][0], 4);
    const std::vector<float> h32 = Read(context, chains[1].targets[write][0], 4);
    Accumulate(&biases[0], h16, h32, 4, 0);
    if (directional) {
      const std::vector<float> g16 = Read(context, chains[0].targets[write][2], 4);
      const std::vector<float> g32 = Read(context, chains[1].targets[write][2], 4);
      Accumulate(&biases[1], g16, g32, 4, 0);
      Accumulate(&biases[2], g16, g32, 4, 3);
      const std::vector<float> z16 = Read(context, chains[0].targets[write][3], 1);
      const std::vector<float> z32 = Read(context, chains[1].targets[write][3], 1);
      Accumulate(&biases[3], z16, z32, 1, 0);
    }
  }
  for (const Bias& bias : biases) Report(bias, FRAMES - FIRST_JUDGED);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: bounce_history_round.exe <file: kind arm noise-offset a line>\n");
    return 2;
  }
  try {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Must(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                           device.GetAddressOf(), nullptr, context.GetAddressOf()),
         "D3D11CreateDevice");
    std::ifstream runs(argv[1]);
    if (!runs) throw std::runtime_error(std::string("no ") + argv[1]);
    std::string kind;
    std::string arm;
    uint32_t noise_offset = 0;
    while (runs >> kind >> arm >> noise_offset) {
      std::printf("RUN %s %s %u\n", kind.c_str(), arm.c_str(), noise_offset);
      Run(device.Get(), context.Get(), kind, arm, noise_offset);
    }
  } catch (const std::exception& error) {
    std::printf("SETUP FAILURE: %s\n", error.what());
    return 2;
  }
  return 0;
}
