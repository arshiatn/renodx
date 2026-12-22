/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Ryse's near hair (tests.cpp has the cards alone), 4K, D24, reversed depth, GREATER_EQUAL, 12 poses:
// (1) The hair's own core depth is already in the depth buffer (0x5EEBC7F6 with the colour's vertex shader), as in the game: our
// draw (the motion's vertex shader, another order of sums) passes the depth test on every such pixel.
// (2) View-aligned strands (0x25F4D66E / 0x27F9E752): their motion is the middle line's, NVIDIA's form (RTXCR RtxcrHairGuide.md:
// the midpoint). A shader that takes the pixel for this frame's place fails here alone.
//
// ryse_hair_strands.exe <the game's csos> <our csos>
#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/rysesonofrome/hair_motion.hpp"

using Microsoft::WRL::ComPtr;
constexpr UINT W = 3840;
constexpr UINT H = 2160;
using M = std::array<std::array<double, 4>, 4>;

M Mul(const M& a, const M& b) {
  M r = {};
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j)
      for (int k = 0; k < 4; ++k) r[i][j] += a[i][k] * b[k][j];
  return r;
}
M Turn(double x, double y, double z, double angle) {
  const double s = std::sin(angle / 2) / std::sqrt(x * x + y * y + z * z), w = std::cos(angle / 2);
  x *= s, y *= s, z *= s;
  return {{{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 0}, {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 0}, {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y), 0}, {0, 0, 0, 1}}};
}
M Move(double x, double y, double z) { return {{{1, 0, 0, x}, {0, 1, 0, y}, {0, 0, 1, z}, {0, 0, 0, 1}}}; }
M Projection(double jx, double jy) {
  constexpr double UP = 1.92, NEAR_Z = 0.25, FAR_Z = 2000;
  return {{{UP * H / W, 0, jx, 0}, {0, UP, jy, 0}, {0, 0, -NEAR_Z / (FAR_Z - NEAR_Z), NEAR_Z * FAR_Z / (FAR_Z - NEAR_Z)}, {0, 0, 1, 0}}};
}
M Transposed(const M& a) {
  M r = {};
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) r[i][j] = a[j][i];
  return r;
}
void Append(std::vector<float>* v, const M& m, int rows) {
  for (int i = 0; i < rows; ++i)
    for (const double x : m[i]) v->push_back(static_cast<float>(x));
}
void Need(HRESULT r, const char* what) {
  if (FAILED(r)) {
    std::printf("%s 0x%08lx\n", what, static_cast<unsigned long>(r));
    std::exit(2);
  }
}
std::vector<char> File(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::vector<char> v{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
  if (v.empty()) {
    std::printf("missing %s\n", p.string().c_str());
    std::exit(2);
  }
  return v;
}

struct Vertex {
  float position[3];
  float uv[2];
  float tangent[4];
  float binormal[3];
};

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::filesystem::path game = argv[1], ours = argv[2];
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  Need(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                         context.GetAddressOf()),
       "device");
  const auto buffer = [&](const void* data, size_t bytes, UINT bind) {
    std::vector<uint8_t> padded((bytes + 15) & ~size_t{15}, 0);
    std::memcpy(padded.data(), data, bytes);
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(padded.size()), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
    ComPtr<ID3D11Buffer> b;
    Need(device->CreateBuffer(&desc, &initial, b.GetAddressOf()), "buffer");
    return b;
  };
  const auto texture = [&](DXGI_FORMAT format, UINT bind, UINT cpu = 0, D3D11_USAGE usage = D3D11_USAGE_DEFAULT) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = usage, .BindFlags = bind, .CPUAccessFlags = cpu};
    ComPtr<ID3D11Texture2D> t;
    Need(device->CreateTexture2D(&desc, nullptr, t.GetAddressOf()), "texture");
    return t;
  };
  const auto read = [&](ID3D11Texture2D* source, DXGI_FORMAT format, UINT bytes) {
    const auto staging = texture(format, 0, D3D11_CPU_ACCESS_READ, D3D11_USAGE_STAGING);
    context->CopyResource(staging.Get(), source);
    D3D11_MAPPED_SUBRESOURCE map = {};
    Need(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map), "map");
    std::vector<uint8_t> v(size_t{W} * H * bytes);
    for (UINT y = 0; y < H; ++y) std::memcpy(v.data() + size_t{y} * W * bytes, static_cast<uint8_t*>(map.pData) + size_t{y} * map.RowPitch, size_t{W} * bytes);
    context->Unmap(staging.Get(), 0);
    return v;
  };

  // [0] flat cards (0xF5513431 / 0xB846F855), [1] view-aligned strands (0x25F4D66E / 0x27F9E752).
  const std::array<std::array<const char*, 2>, 2> names = {{{"0xF5513431.vs_5_0.cso", "0xB846F855.vs_5_0.cso"}, {"0x25F4D66E.vs_5_0.cso", "0x27F9E752.vs_5_0.cso"}}};
  std::array<std::array<ComPtr<ID3D11VertexShader>, 2>, 2> vs;
  std::array<std::array<ComPtr<ID3D11InputLayout>, 2>, 2> layouts;
  const D3D11_INPUT_ELEMENT_DESC elements[] = {
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, position), D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, tangent), D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(Vertex, tangent), D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"BINORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Vertex, binormal), D3D11_INPUT_PER_VERTEX_DATA, 0},
  };
  for (int k = 0; k < 2; ++k)
    for (int p = 0; p < 2; ++p) {
      const auto code = File(game / names[k][p]);
      Need(device->CreateVertexShader(code.data(), code.size(), nullptr, vs[k][p].GetAddressOf()), names[k][p]);
      Need(device->CreateInputLayout(elements, 5, code.data(), code.size(), layouts[k][p].GetAddressOf()), "layout");
    }
  const auto core_code = File(game / "0x5EEBC7F6.ps_5_0.cso"), motion_code = File(game / "0xCE8ADDAF.ps_5_0.cso");
  ComPtr<ID3D11PixelShader> core_ps, motion_ps;
  Need(device->CreatePixelShader(core_code.data(), core_code.size(), nullptr, core_ps.GetAddressOf()), "core ps");
  Need(device->CreatePixelShader(motion_code.data(), motion_code.size(), nullptr, motion_ps.GetAddressOf()), "motion ps");
  const std::array<std::vector<char>, 2> our_codes = {File(ours / "0x52594507.cso"), File(ours / "0x52594508.cso")};
  const auto bytes_of = [](const std::vector<char>& c) { return std::span(reinterpret_cast<const uint8_t*>(c.data()), c.size()); };
  const std::array<std::span<const uint8_t>, 2> spans = {bytes_of(our_codes[0]), bytes_of(our_codes[1])};

  const auto depth = texture(DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL);
  const auto target = texture(DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11RenderTargetView> target_view;
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  Need(device->CreateDepthStencilView(depth.Get(), &dsv, depth_view.GetAddressOf()), "dsv");
  Need(device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf()), "rtv");
  std::array<ComPtr<ID3D11DepthStencilState>, 2> states;  // written, only tested
  for (int k = 0; k < 2; ++k) {
    CD3D11_DEPTH_STENCIL_DESC desc(D3D11_DEFAULT);
    desc.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    desc.DepthWriteMask = (k == 0) ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    Need(device->CreateDepthStencilState(&desc, states[k].GetAddressOf()), "state");
  }
  CD3D11_RASTERIZER_DESC raster_desc(D3D11_DEFAULT);
  raster_desc.CullMode = D3D11_CULL_NONE;
  ComPtr<ID3D11RasterizerState> raster;
  Need(device->CreateRasterizerState(&raster_desc, raster.GetAddressOf()), "raster");
  // A solid texture: alpha 1.
  const std::array<float, 4> texel = {.5f, .5f, .5f, 1.f};
  const D3D11_TEXTURE2D_DESC texel_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA texel_data = {.pSysMem = texel.data(), .SysMemPitch = 16};
  ComPtr<ID3D11Texture2D> texel_texture;
  ComPtr<ID3D11ShaderResourceView> texel_view;
  Need(device->CreateTexture2D(&texel_desc, &texel_data, texel_texture.GetAddressOf()), "texel");
  Need(device->CreateShaderResourceView(texel_texture.Get(), nullptr, texel_view.GetAddressOf()), "texel view");
  ComPtr<ID3D11SamplerState> sampler;
  const CD3D11_SAMPLER_DESC sampler_desc(D3D11_DEFAULT);
  Need(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()), "sampler");

  // 60 strands of 24 pieces, hanging down with a bend; both vertices of a pair on the middle line (the shader widens them), or for
  // the flat cards already apart. Direction in BINORMAL.
  constexpr float STRAND_WIDTH = 0.02f;
  std::array<ComPtr<ID3D11Buffer>, 2> vertex_buffers;
  std::vector<uint16_t> indices;
  for (int k = 0; k < 2; ++k) {
    std::vector<Vertex> v;
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> any(-1.f, 1.f);
    for (int s = 0; s < 60; ++s) {
      const float x = (s - 29.5f) * 0.015f, z = any(rng) * 0.05f, bend = any(rng) * 0.1f;
      for (int i = 0; i <= 24; ++i) {
        const float t = i / 24.f;
        for (int side = 0; side < 2; ++side) {
          Vertex w = {{x + bend * t * t, 0.25f - 0.5f * t, z + 0.04f * t}, {static_cast<float>(side), t}, {1, 0, 0, 1}, {2 * bend * t, -0.5f, 0.04f}};
          if (k == 0) w.position[0] += (side - 0.5f) * STRAND_WIDTH;
          v.push_back(w);
          if (k == 1 && i < 24 && side == 0) {
            const auto at = static_cast<uint16_t>(v.size() - 1);
            for (const int o : {0, 1, 2, 2, 1, 3}) indices.push_back(static_cast<uint16_t>(at + o));
          }
        }
      }
    }
    vertex_buffers[k] = buffer(v.data(), v.size() * sizeof(Vertex), D3D11_BIND_VERTEX_BUFFER);
  }
  const auto index_buffer = buffer(indices.data(), indices.size() * 2, D3D11_BIND_INDEX_BUFFER);

  rysesonofrome::hair_motion::HairMotion hair;
  int failures = 0;
  std::mt19937 rng(11);
  std::uniform_real_distribution<double> any(-1, 1);
  uint64_t frame = 0;
  for (int k = 0; k < 2; ++k) {
    size_t all_core = 0, all_holes = 0, all_motion = 0, all_off = 0;
    double worst = 0, longest = 0;
    for (int pose = 0; pose < 6; ++pose) {
      ++frame;
      const double jx = 0.4 * any(rng) * 2 / W, jy = 0.4 * any(rng) * 2 / H;
      const std::array<double, 3> eye = {812.25 + any(rng) * 50, -431.5 + any(rng) * 50, 52.75};
      const M axes = Turn(any(rng), any(rng), any(rng), 3 * any(rng));
      const double away = 0.8 + 0.5 * pose;
      const M object = Mul(Mul(Move(eye[0], eye[1], eye[2]), axes), Mul(Move(0.05 * any(rng), 0.05 * any(rng), away), Turn(any(rng), any(rng), any(rng), 0.6 * any(rng))));
      const M last_axes = Mul(axes, Turn(any(rng), any(rng), any(rng), 0.006));
      const std::array<double, 3> last_eye = {eye[0] + 0.01 * any(rng), eye[1] + 0.01 * any(rng), eye[2] + 0.01 * any(rng)};
      const M last_object = Mul(object, Mul(Move(0.01 * any(rng), 0.01 * any(rng), 0.01), Turn(any(rng), any(rng), any(rng), 0.02)));
      const M view_zero = Transposed(axes);
      const M last_view = Mul(Transposed(last_axes), Move(-last_eye[0], -last_eye[1], -last_eye[2]));
      const M relative = Mul(Move(-eye[0], -eye[1], -eye[2]), object);
      // The colour draw's PER_INSTANCE has another layout behind the matrix (Ambient first): not read for the place.
      std::vector<float> batch(4, 0.f), instance, per_frame(24, 0.f), material(44, 0.f), vs_material(32, 0.f);
      Append(&batch, Projection(jx, jy), 4);
      Append(&instance, relative, 3);
      instance.resize(16, 1.f);
      Append(&instance, Mul(last_view, last_object), 3);
      for (int i = 0; i < 3; ++i) per_frame.push_back(static_cast<float>(eye[i]));  // cb2[6]
      per_frame.resize(40, 0.f);
      Append(&per_frame, Mul(Projection(jx, jy), view_zero), 4);
      per_frame.resize(84, 0.f);
      per_frame.insert(per_frame.end(), {1.f, 1.f, 0.f, 0.f});
      vs_material[28] = STRAND_WIDTH;
      material[25] = 1.f;
      material[40] = 0.4f;
      const std::vector<float> motion_batch = {2.4f, 2.4f, 0.1471f, 0.01062f, 0, 0, 0, 1}, core_batch = {0, 0, 0, 1};
      const auto cb = [&](const std::vector<float>& f) { return buffer(f.data(), f.size() * 4, D3D11_BIND_CONSTANT_BUFFER); };
      const std::array<ComPtr<ID3D11Buffer>, 4> vs_buffers = {cb(batch), cb(instance), cb(per_frame), cb(vs_material)};
      const auto material_buffer = cb(material), motion_buffer = cb(motion_batch), core_buffer = cb(core_batch);
      const auto bind = [&](int pass) {
        const UINT stride = sizeof(Vertex), offset = 0;
        const D3D11_VIEWPORT viewport = {.Width = W, .Height = H, .MaxDepth = 1.f};
        context->ClearState();
        context->IASetInputLayout(layouts[k][pass].Get());
        context->IASetVertexBuffers(0, 1, vertex_buffers[k].GetAddressOf(), &stride, &offset);
        context->IASetIndexBuffer(index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs[k][pass].Get(), nullptr, 0);
        for (UINT i = 0; i < 4; ++i) context->VSSetConstantBuffers(i, 1, vs_buffers[i].GetAddressOf());
        context->RSSetState(raster.Get());
        context->RSSetViewports(1, &viewport);
        context->PSSetShader((pass == 0) ? core_ps.Get() : motion_ps.Get(), nullptr, 0);
        context->PSSetConstantBuffers(0, 1, (pass == 0) ? core_buffer.GetAddressOf() : motion_buffer.GetAddressOf());
        context->PSSetConstantBuffers(3, 1, material_buffer.GetAddressOf());
        context->PSSetShaderResources(0, 1, texel_view.GetAddressOf());
        context->PSSetSamplers(0, 1, sampler.GetAddressOf());
        context->OMSetRenderTargets(1, target_view.GetAddressOf(), depth_view.Get());
        context->OMSetDepthStencilState(states[pass].Get(), 0);
      };
      const auto draw = [&] { context->DrawIndexed(static_cast<UINT>(indices.size()), 0, 0); };
      context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.f, 0);
      bind(0);
      draw();
      const auto core = read(depth.Get(), DXGI_FORMAT_R24G8_TYPELESS, 4);
      bind(1);
      const auto missed = rysesonofrome::hair_motion::DrawHair(context.Get(), &hair, spans, 0, frame, draw);
      if (!missed.empty()) {
        std::printf("left out: %.*s\n", static_cast<int>(missed.size()), missed.data());
        return 1;
      }
      const auto our_depth = read(hair.depth.texture.Get(), DXGI_FORMAT_R32_FLOAT, 4);
      const auto our_motion = read(hair.motion.texture.Get(), DXGI_FORMAT_R32G32_FLOAT, 8);
      // The truth at a pixel from its depth. For a strand the
      // middle line's motion differs from its widened edge's only by the axis' turn (width x turn): the bar has room for it.
      const M last_clip = Mul(Projection(jx, jy), Mul(last_view, last_object));
      // This frame's place back to the object: the inverses of the parts.
      const M world_from_view = axes;
      const M object_inverse = [&] {
        M r = Transposed(relative);
        for (int i = 0; i < 3; ++i) r[3][i] = 0;
        M t = r;
        for (int i = 0; i < 3; ++i) t[i][3] = -(r[i][0] * relative[0][3] + r[i][1] * relative[1][3] + r[i][2] * relative[2][3]);
        t[3] = {0, 0, 0, 1};
        return t;
      }();
      const M projection = Projection(jx, jy);
      size_t core_pixels = 0, holes = 0, off = 0, judged = 0;
      for (size_t i = 0; i < size_t{W} * H; ++i) {
        uint32_t stored = 0;
        float z = 0;
        float mv[2] = {};
        std::memcpy(&stored, core.data() + i * 4, 4);
        std::memcpy(&z, our_depth.data() + i * 4, 4);
        std::memcpy(mv, our_motion.data() + i * 8, 8);
        if ((stored & 0xFFFFFF) == 0) continue;
        ++core_pixels;
        if (z < 0) {
          ++holes;
          continue;
        }
        const double nx = ((i % W) + 0.5) * 2 / W - 1, ny = 1 - ((i / W) + 0.5) * 2 / H;
        const double view_z = projection[2][3] / (z - projection[2][2]);
        const std::array<double, 4> in_view = {(nx - jx) * view_z / projection[0][0], (ny - jy) * view_z / projection[1][1], view_z, 1};
        std::array<double, 4> world = {}, local = {}, last = {};
        for (int r = 0; r < 4; ++r)
          for (int c = 0; c < 4; ++c) world[r] += world_from_view[r][c] * in_view[c];
        for (int r = 0; r < 4; ++r)
          for (int c = 0; c < 4; ++c) local[r] += object_inverse[r][c] * world[c];
        for (int r = 0; r < 4; ++r)
          for (int c = 0; c < 4; ++c) last[r] += last_clip[r][c] * local[c];
        const double tx = (last[0] / last[3] - nx) * W / 2, ty = -(last[1] / last[3] - ny) * H / 2;
        const double miss = std::hypot(mv[0] * W - tx, mv[1] * H - ty);
        const double pixels_a_metre = projection[1][1] * H / 2 / view_z;
        // Half a width x (the turns' sum, 0.03) for a strand, plus 0.05 pixel for the depth's and the matrices' rounding.
        const double bar = 0.05 + ((k == 1) ? (0.5 * STRAND_WIDTH * pixels_a_metre * 0.05) : 0.0);
        ++judged;
        off += (miss > bar) ? 1 : 0;
        worst = std::max(worst, miss);
        longest = std::max(longest, std::hypot(tx, ty));
      }
      std::printf("%s pose %d at %.1f m: core pixels %zu, without our motion %zu (%.4f %%), motion over the bar %zu of %zu\n", k ? "strands" : "cards", pose, away, core_pixels,
                  holes, 100.0 * holes / std::max<size_t>(core_pixels, 1), off, judged);
      all_core += core_pixels, all_holes += holes, all_motion += judged, all_off += off;
    }
    std::printf("%s: %zu core pixels, holes %.4f %%; longest motion %.1f, worst miss %.3f pixels, over the bar %.4f %%\n", k ? "STRANDS" : "CARDS", all_core,
                100.0 * all_holes / std::max<size_t>(all_core, 1), longest, worst, 100.0 * all_off / std::max<size_t>(all_motion, 1));
    // Bars, before the first run: holes under 0.1 % (DLSS widens motion by itself over single pixels), motion over its bar under 0.1 %.
    failures += (all_core < 50000) + (all_holes * 1000 > all_core) + (all_off * 1000 > all_motion);
  }
  std::printf("%s\n", (failures != 0) ? "FAILED" : "ALL PASS");
  return (failures != 0) ? 1 : 0;
}
