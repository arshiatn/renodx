// The one pass with GT-VBAO (R-745, d_gtvb_unified_build_1204.md sec. 4), Step 1a: Attila's AO pass built with
// GTVB_UNIFIED (ao_bitmask_gtvb.ps_5_0.hlsl: the AO's march also records for the Light Bounce, gtvb_unified.hlsli) at
// 3840 x 2160 on the GPU (or WARP: RENODX_TW_TEST_WARP=1, a quick subset), each frame compared as it is drawn.
// 0. G-0 (the shaders): every twattila shader the base also has compiles to the same bytes from the tree as from the
//    base's bitmask.hlsli / bitmask_ssao.hlsli / shared.h (run.ps1 -Base: git copies); CONTROL ao_bitmask_gtvb's bytes
//    differ from ao_bitmask's. (run.ps1 -Embeds compares the built add-ons' embedded .cso besides.)
// 1. G-1: ao_bitmask_gtvb's SV_Target0 (the AO value and its distance) against ao_bitmask's, bit for bit, per frame:
//    walls / box / poles (tw_gtvbao_variants' scene, radius 1 m, Light Bounce radius 2 m) with Auto Thickness and Exact
//    Depth off / on, flat ground at pitch 5-60 degrees, r = 1, 1.5, 2, 3, 4 (the GI's texel over the AO's), Checkerboard
//    parity 0 / 1 / every block. Bar: 0 texels apart (WARP and the 5090; on the 5090 a flip is a finding first: the
//    design's move-first rule, then G15's bar). CONTROL A/A: ao_bitmask against itself 0 apart. Must FAIL: the AO's
//    mask fed from the GI's samples too (a mutant of the served bitmask_ssao.hlsli).
//    Vacuity, per case's first frame: every receiver lane written with this frame's stamp and nothing else; records
//    written (their count per slice: p50 / p99 / max, overflow and near shares: information).
// 2. The view-space convention at one pixel: the AO's position (AoViewPositionOf: tan_half_fov x z) against the GI's
//    (BounceViewPositionAt: the whole inverse projection) on a CPU copy of both, with and without a projection jitter.
// 3. Sky Light Through Openings (ao_bitmask_sky / ao_bitmask_gtvb_sky, sec. 3.14), a game-like ambient cube at b12:
//    SK-0 CONTROL the sky builds' bytes differ from today's (today's own bytes: part 0). SK-1 (WARP and the GPU): a
//    one-colour cube gives V within 1e-6, a black cube V bit for bit, every sector open 1.0 exactly; _gtvb_sky equals
//    _sky bit for bit. SK-2 (the GPU): against a reference (each sector its own direction, its centre's share inverted
//    by 20 bisection steps) on walls, walls under a pitched view, an overhang and flat ground: mean abs <= 0.005, p99
//    <= 0.02. SK-3 (the GPU): must FAIL SK-2 (the three keep SK-1's identities by construction): +y / -y swapped,
//    `view` untransposed, the denominator from the sub-arcs' widths. SK-4 (numbers): R - V by V's bucket per scene.
// Part 2 is information, not a gate here: the AO's view space meets the game's `view` first in the sky term; the check on a
// real camera_VS_PS (a C1 dump's) waits for the day1 recapture.
// Bytes: the test's ao_bitmask / _sky / _gtvb / _gtvb_sky equal the built add-on's embeds (when that folder exists),
// so every gate here ran on the shipped bytes.
// tests.exe <tree> <base copies folder> [<the build's twattila.include\embed>]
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
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../tw_device.hpp"

namespace attila {
#include "src/games/twattila/shared.h"
}

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT W = 3840, H = 2160;
constexpr float AO_RADIUS = 1.f;
constexpr float GI_RADIUS = 2.f;
constexpr float THICKNESS = 0.15f;
constexpr UINT RECORD_CAP = 8;
constexpr UINT GI_LEVELS = 4;
constexpr uint32_t STAMP = 0x5A5A5u;
// gtvb_unified.hlsli's layouts.
constexpr UINT RECEIVER_BYTES = 20;
constexpr UINT SLICE_BYTES = 76;
constexpr uint32_t STAMP_MASK = 0xFFFFFu, MARCHED = 1u << 20, NEAR_BIT = 1u << 21, OVERFLOW_BIT = 1u << 22;
constexpr int SLICES_SHIFT = 23;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;

std::vector<char> ReadAll(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

void Check(bool ok, const char* what) {
  std::printf("%s: %s\n", what, ok ? "ok" : "FAIL");
  failures += ok ? 0 : 1;
}

// The tree's includes; bitmask.hlsli / bitmask_ssao.hlsli / shared.h from `base` when set; in bitmask_ssao.hlsli
// `replace` by `with` when set (a mutant).
class Includes : public ID3DInclude {
 public:
  // `block_end`: `replace` through the first `block_end` after it replaced.
  Includes(std::filesystem::path root, std::filesystem::path base, std::string replace, std::string with, std::string block_end)
      : root_(std::move(root)), base_(std::move(base)), replace_(std::move(replace)), with_(std::move(with)), block_end_(std::move(block_end)) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) noexcept override {
    const auto from = (parent != nullptr && folders_.contains(parent)) ? folders_[parent] : root_;
    auto path = (from / name).lexically_normal();
    const auto file = path.filename().string();
    const bool served = file == "bitmask.hlsli" || file == "bitmask_ssao.hlsli"
                        || (file == "shared.h" && path.parent_path().filename() == "twattila");
    if (!base_.empty() && served) path = base_ / file;
    auto text = std::make_unique<std::vector<char>>(ReadAll(path));
    if (text->empty()) return E_FAIL;
    if (!replace_.empty() && file == "bitmask_ssao.hlsli") {
      std::string source(text->begin(), text->end());
      const auto at = source.find(replace_);
      if (at == std::string::npos) return E_FAIL;
      size_t size = replace_.size();
      if (!block_end_.empty()) {
        const auto end = source.find(block_end_, at);
        if (end == std::string::npos) return E_FAIL;
        size = end + block_end_.size() - at;
      }
      source.replace(at, size, with_);
      text->assign(source.begin(), source.end());
    }
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    folders_[text->data()] = (from / name).lexically_normal().parent_path();
    texts_.push_back(std::move(text));
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) noexcept override { return S_OK; }

 private:
  std::filesystem::path root_, base_;
  std::string replace_, with_, block_end_;
  std::map<LPCVOID, std::filesystem::path> folders_;
  std::vector<std::unique_ptr<std::vector<char>>> texts_;
};

// As CMakeLists.txt's fxc line (ps / vs / cs _5_0, /O3); empty on a compile error.
std::vector<uint8_t> Compile(const std::filesystem::path& shader, const std::filesystem::path& base, const std::string& replace = {},
                             const std::string& with = {}, const std::string& block_end = {}) {
  const auto source = ReadAll(shader);
  const auto name = shader.filename().string();
  const auto dot = name.find('.');
  const std::string target = name.substr(dot + 1, name.find('.', dot + 1) - dot - 1);
  const D3D_SHADER_MACRO defines[] = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {"NDEBUG", "1"}, {nullptr, nullptr}};
  Includes includes(shader.parent_path(), base, replace, with, block_end);
  ComPtr<ID3DBlob> code, errors;
  if (FAILED(D3DCompile(source.data(), source.size(), shader.string().c_str(), defines, &includes, "main", target.c_str(),
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors))) {
    std::printf("compile %s%s failed: %s\n", name.c_str(), base.empty() ? "" : " (base)",
                errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return {};
  }
  // /Qstrip_reflect as CMake's line (the appended SI fields grow the reflected cbuffer, never the code).
  ComPtr<ID3DBlob> stripped;
  if (FAILED(D3DStripShader(code->GetBufferPointer(), code->GetBufferSize(), D3DCOMPILER_STRIP_REFLECTION_DATA, &stripped))) return {};
  const auto* bytes = static_cast<const uint8_t*>(stripped->GetBufferPointer());
  return {bytes, bytes + stripped->GetBufferSize()};
}

ComPtr<ID3D11Buffer> Constants(const void* data, UINT size) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = (size + 15u) & ~15u, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<uint8_t> bytes(desc.ByteWidth);
  std::memcpy(bytes.data(), data, size);
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = bytes.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &init, &buffer);
  return buffer;
}

// tw_gtvbao_variants' scene: the ground 2 below, a wall, a box's front, three thin poles (pitch < 0: under a roof 1
// above, 6-14 m away, 5 m wide, besides); or (pitch > 0) the ground alone seen `pitch` degrees down. Depth 0.1 / z, 0
// the sky.
std::vector<float> MakeDepth(float pitch) {
  const float tan_half_y = std::tan(0.5f * 60.f * 3.14159265f / 180.f);
  const float tan_half_x = tan_half_y * W / H;
  std::vector<float> depth(size_t{W} * H, 0.f);
  const float down = pitch * 3.14159265f / 180.f;
  for (UINT y = 0; y < H; ++y) {
    for (UINT x = 0; x < W; ++x) {
      const float dx = ((x + 0.5f) / W * 2.f - 1.f) * tan_half_x;
      const float dy = (1.f - (y + 0.5f) / H * 2.f) * tan_half_y;
      float z = 1e9f;
      if (pitch > 0.f) {
        const float fall = std::sin(down) - dy * std::cos(down);
        if (fall > 0.f) z = 2.f / fall;
        if (z > 1e3f) z = 1e9f;
      } else {
        if (dy < 0.f) z = 2.f / -dy;
        if (dx * 9.f <= -1.2f && 9.f < z) z = 9.f;
        if (dx * 7.f >= 0.f && dx * 7.f <= 1.5f && dy * 7.f >= -2.f && dy * 7.f <= -0.8f && 7.f < z) z = 7.f;
        for (int p = 0; p < 3; ++p) {
          const float px = -0.6f + 0.5f * p;
          if (dx * 5.f >= px && dx * 5.f <= px + 0.05f && dy * 5.f >= -2.f && dy * 5.f <= 0.5f && 5.f < z) z = 5.f;
        }
        if (pitch < 0.f && dy > 0.f) {
          const float roof = 1.f / dy;
          if (roof >= 6.f && roof <= 14.f && std::abs(dx * roof) <= 2.5f && roof < z) z = roof;
        }
      }
      depth[size_t{y} * W + x] = (z < 1e8f) ? (0.1f / z) : 0.f;
    }
  }
  return depth;
}

struct Case {
  const char* name = "";
  float pitch = 0.f;
  bool auto_thickness = true;
  bool exact_depth = false;
  float ratio = 3.f;
  float parity = 0.f;  // -1 every block
  float directions = 2.f;
  int frames = 8;
  float view_pitch = 0.f;  // the camera's pitch down and yaw in the world (its `view`: Sky Light Through Openings)
  float view_yaw = 0.f;
};

struct Records {
  uint64_t receivers = 0, expected = 0, wrong = 0, marched = 0, near_field = 0, overflow = 0;
  std::vector<uint32_t> counts;  // per marched, recording slice
};

// A depth, the constants and the targets: Draw gives one frame's SV_Target0 (value, distance) of `ps`, with the
// records' UAVs bound for the one pass.
class Pass {
 public:
  explicit Pass(const std::vector<float>& depth) {
    const D3D11_TEXTURE2D_DESC depth_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                             .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA depth_data = {.pSysMem = depth.data(), .SysMemPitch = W * 4};
    ComPtr<ID3D11Texture2D> depth_texture;
    device->CreateTexture2D(&depth_desc, &depth_data, &depth_texture);
    device->CreateShaderResourceView(depth_texture.Get(), nullptr, &depth_view_);
    // camera_VS_PS (column-major): projection's _m11 (c6.y), inv_projection z = 1 / (0.1 x depth) (c19.w, c20.z),
    // g_screen_size and g_viewport_dimensions.
    camera_[4 * 4 + 3] = 1.f;
    auto& camera = camera_;
    camera[6 * 4 + 1] = 1.f / std::tan(0.5f * 60.f * 3.14159265f / 180.f);
    camera[19 * 4 + 3] = 0.1f;
    camera[20 * 4 + 2] = 1.f;
    for (const int reg : {27, 29}) {
      camera[reg * 4 + 0] = W;
      camera[reg * 4 + 1] = H;
      camera[reg * 4 + 2] = 1.f / W;
      camera[reg * 4 + 3] = 1.f / H;
    }
    std::array<float, 12> ssao = {};
    ssao[2] = 1.f;
    ssao[6] = W;
    ssao[7] = H;
    ssao[8] = 60.f * 3.14159265f / 180.f;
    ssao[9] = 1.f;
    View(0.f, 0.f);
    buffers_[1] = Constants(ssao.data(), sizeof(ssao));
    const char* vs_source =
        "void main(uint id : SV_VertexID, out float4 p : SV_Position0, out float2 t0 : TEXCOORD0, out float2 t1 : TEXCOORD1) {"
        "  float2 uv = float2((id << 1) & 2, id & 2); p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); t0 = uv; t1 = uv; }";
    ComPtr<ID3DBlob> vs_blob;
    D3DCompile(vs_source, std::strlen(vs_source), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vs_blob, nullptr);
    device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vs_);
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    device->CreateSamplerState(&sampler_desc, &sampler_);
    // The addon's target (Temporal Smoothing on): the value and its distance.
    D3D11_TEXTURE2D_DESC target_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32_FLOAT,
                                        .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    device->CreateTexture2D(&target_desc, nullptr, &target_);
    device->CreateRenderTargetView(target_.Get(), nullptr, &rtv_);
    target_desc.Usage = D3D11_USAGE_STAGING;
    target_desc.BindFlags = 0;
    target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&target_desc, nullptr, &staging_);
  }

  // The records' buffers for `test` (zeroed: a receiver never written reads bits 0).
  void MakeRecords(const Case& test) {
    gi_width_ = static_cast<UINT>(std::ceil(W / test.ratio));
    gi_height_ = static_cast<UINT>(std::ceil(H / test.ratio));
    slices_ = 1u << static_cast<UINT>(test.directions);
    texels_ = (test.parity < 0.f) ? (gi_width_ * gi_height_) : (((gi_width_ + 15u) / 16u + 1u) / 2u * ((gi_height_ + 15u) / 16u) * 256u);
    records_ = {};
    for (int buffer = 0; buffer < 3; ++buffer) {
      const UINT stride = (buffer == 0) ? 4u : ((buffer == 1) ? SLICE_BYTES : RECEIVER_BYTES);
      const UINT count = (buffer == 0) ? (texels_ * slices_ * RECORD_CAP) : ((buffer == 1) ? (texels_ * slices_) : texels_);
      const D3D11_BUFFER_DESC desc = {.ByteWidth = stride * count, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                      .MiscFlags = (buffer == 0) ? 0u : static_cast<UINT>(D3D11_RESOURCE_MISC_BUFFER_STRUCTURED),
                                      .StructureByteStride = (buffer == 0) ? 0u : stride};
      if (FAILED(device->CreateBuffer(&desc, nullptr, &records_[buffer].buffer))) {
        std::printf("records buffer %d (%u bytes) not made\n", buffer, desc.ByteWidth);
        ++failures;
        return;
      }
      const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {.Format = (buffer == 0) ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_UNKNOWN,
                                                     .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.FirstElement = 0, .NumElements = count}};
      device->CreateUnorderedAccessView(records_[buffer].buffer.Get(), &view, &records_[buffer].view);
      const UINT zero[4] = {};
      context->ClearUnorderedAccessViewUint(records_[buffer].view.Get(), zero);
    }
  }

  // The camera's `view` (column-major, c1-c4): pitched `pitch` degrees down and turned `yaw` about the world's y, its
  // columns right, up and forward in the world.
  void View(float pitch, float yaw) {
    const float down = pitch * 3.14159265f / 180.f, turn = yaw * 3.14159265f / 180.f;
    const float columns[3][3] = {{std::cos(turn), 0.f, -std::sin(turn)},
                                 {std::sin(turn) * std::sin(down), std::cos(down), std::cos(turn) * std::sin(down)},
                                 {std::sin(turn) * std::cos(down), -std::sin(down), std::cos(turn) * std::cos(down)}};
    for (int column = 0; column < 3; ++column) {
      for (int row = 0; row < 3; ++row) camera_[(1 + column) * 4 + row] = columns[column][row];
    }
    buffers_[0] = Constants(camera_.data(), sizeof(camera_));
    view_pitch_ = pitch;
    view_yaw_ = yaw;
  }

  // Frame `frame`'s SV_Target0 into `values` (W x H x 2); `records` binds the one pass's UAVs, `sky` the cube at b12.
  void Draw(ID3D11PixelShader* ps, const Case& test, int frame, bool records, std::vector<float>* values, ID3D11Buffer* sky = nullptr) {
    if (test.view_pitch != view_pitch_ || test.view_yaw != view_yaw_) View(test.view_pitch, test.view_yaw);
    attila::ShaderInjectData injection = {};
    injection.ssao_strength = 1.f;
    injection.ssao_radius = AO_RADIUS;
    injection.units_per_metre = 1.f;
    injection.ssao_thickness = THICKNESS;
    injection.ssao_quality = 2.f;
    injection.ssao_directions = test.directions;
    injection.ssao_auto_thickness = test.auto_thickness ? 1.f : 0.f;
    injection.ssao_exact_depth = test.exact_depth ? 1.f : 0.f;
    injection.ssao_temporal = 1.f;
    injection.ssao_frame = static_cast<float>(frame);
    injection.light_bounce_radius = GI_RADIUS;
    injection.gtvb_ratio = test.ratio;
    injection.gtvb_gi_scale = test.ratio;
    injection.gtvb_gi_width = static_cast<float>(gi_width_);
    injection.gtvb_gi_height = static_cast<float>(gi_height_);
    injection.gtvb_gi_levels = GI_LEVELS;
    injection.gtvb_record_cap = RECORD_CAP;
    injection.gtvb_near_min = 16.f;
    injection.gtvb_parity_frame = test.parity;
    injection.gtvb_stamp = static_cast<float>(STAMP);
    const auto injection_buffer = Constants(&injection, sizeof(injection));
    // b11 (bitmask_ssao.hlsli ao_history_motion, ao_pass.hpp HistoryConstants): the view's pixels and the AO's texels at
    // c9, which ao_bitmask's AoPointOf reads (AoPixelOf, d_ao_noise.md 3.3); the one pass keeps texel x scale.
    std::array<uint32_t, 15 * 4> history = {};
    history[9 * 4 + 0] = history[9 * 4 + 2] = W;
    history[9 * 4 + 1] = history[9 * 4 + 3] = H;
    const auto history_buffer = Constants(history.data(), sizeof(history));
    context->VSSetShader(vs_.Get(), nullptr, 0);
    context->PSSetShader(ps, nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11Buffer* raw[2] = {buffers_[0].Get(), buffers_[1].Get()};
    context->PSSetConstantBuffers(0, 2, raw);
    context->PSSetConstantBuffers(13, 1, injection_buffer.GetAddressOf());
    context->PSSetConstantBuffers(12, 1, &sky);
    context->PSSetConstantBuffers(11, 1, history_buffer.GetAddressOf());
    context->PSSetShaderResources(0, 1, depth_view_.GetAddressOf());
    context->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(W), .Height = static_cast<float>(H), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    if (records) {
      ID3D11UnorderedAccessView* views[3] = {records_[0].view.Get(), records_[1].view.Get(), records_[2].view.Get()};
      context->OMSetRenderTargetsAndUnorderedAccessViews(1, rtv_.GetAddressOf(), nullptr, 1, 3, views, nullptr);
    } else {
      context->OMSetRenderTargets(1, rtv_.GetAddressOf(), nullptr);
    }
    context->Draw(3, 0);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->CopyResource(staging_.Get(), target_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    values->resize(size_t{W} * H * 2);
    for (UINT y = 0; y < H; ++y) {
      std::memcpy(values->data() + size_t{y} * W * 2, static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, W * 8);
    }
    context->Unmap(staging_.Get(), 0);
  }

  // The receivers and slices as written; every receiver lane checked against the lattice and parity rule.
  Records ReadRecords(const Case& test) {
    const auto read = [&](int buffer) {
      D3D11_BUFFER_DESC desc = {};
      records_[buffer].buffer->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.MiscFlags = 0;
      desc.StructureByteStride = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Buffer> staging;
      device->CreateBuffer(&desc, nullptr, &staging);
      context->CopyResource(staging.Get(), records_[buffer].buffer.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
      std::vector<uint32_t> words(desc.ByteWidth / 4);
      std::memcpy(words.data(), mapped.pData, desc.ByteWidth);
      context->Unmap(staging.Get(), 0);
      return words;
    };
    const auto slices = read(1);
    const auto receivers = read(2);
    Records result;
    std::vector<uint8_t> lane(texels_, 0);
    for (UINT y = 0; y < gi_height_; ++y) {
      for (UINT x = 0; x < gi_width_; ++x) {
        const auto ao_x = static_cast<UINT>(std::nearbyint(x * test.ratio)), ao_y = static_cast<UINT>(std::nearbyint(y * test.ratio));
        const bool lattice = ao_x < W && ao_y < H && static_cast<UINT>(std::nearbyint(ao_x / test.ratio)) == x
                             && static_cast<UINT>(std::nearbyint(ao_y / test.ratio)) == y;
        const bool parity = test.parity < 0.f || ((x / 16u + y / 16u + static_cast<UINT>(test.parity)) & 1u) == 0u;
        if (!lattice || !parity) continue;
        UINT index = y * gi_width_ + x;
        if (test.parity >= 0.f) index = (((y / 16u) * (((gi_width_ + 15u) / 16u + 1u) / 2u) + (x / 16u) / 2u) * 16u + y % 16u) * 16u + x % 16u;
        lane[index] = 1;
        ++result.expected;
      }
    }
    for (UINT index = 0; index < texels_; ++index) {
      const uint32_t bits = receivers[size_t{index} * (RECEIVER_BYTES / 4)];
      const bool written = (bits & STAMP_MASK) == STAMP;
      result.wrong += (written != (lane[index] != 0)) ? 1 : 0;
      if (!written) continue;
      ++result.receivers;
      if ((bits & MARCHED) == 0u) continue;
      ++result.marched;
      result.near_field += ((bits & NEAR_BIT) != 0u) ? 1 : 0;
      result.overflow += ((bits & OVERFLOW_BIT) != 0u) ? 1 : 0;
      if ((bits & NEAR_BIT) != 0u) continue;
      const UINT receiver_slices = ((bits >> SLICES_SHIFT) & 7u) + 1u;
      for (UINT slice = 0; slice < receiver_slices; ++slice) {
        result.counts.push_back(slices[(size_t{index} * slices_ + slice) * (SLICE_BYTES / 4) + 6]);
      }
    }
    return result;
  }

 private:
  struct Uav {
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11UnorderedAccessView> view;
  };
  ComPtr<ID3D11ShaderResourceView> depth_view_;
  std::array<ComPtr<ID3D11Buffer>, 2> buffers_;
  ComPtr<ID3D11VertexShader> vs_;
  ComPtr<ID3D11SamplerState> sampler_;
  ComPtr<ID3D11Texture2D> target_, staging_;
  ComPtr<ID3D11RenderTargetView> rtv_;
  std::array<Uav, 3> records_;
  std::array<float, 36 * 4> camera_ = {};
  float view_pitch_ = 0.f, view_yaw_ = 0.f;
  UINT gi_width_ = 0, gi_height_ = 0, slices_ = 0, texels_ = 0;
};

uint64_t TexelsApart(const std::vector<float>& a, const std::vector<float>& b) {
  uint64_t apart = 0;
  for (size_t at = 0; at < a.size(); at += 2) apart += (std::memcmp(&a[at], &b[at], 8) != 0) ? 1 : 0;
  return apart;
}

// The values' abs differences where something is there (distance > 0): mean, p99, max.
std::array<double, 3> ValueError(const std::vector<float>& a, const std::vector<float>& b) {
  std::vector<float> errors;
  errors.reserve(a.size() / 2);
  double sum = 0.0;
  for (size_t at = 0; at < a.size(); at += 2) {
    if (!(a[at + 1] > 0.f)) continue;
    errors.push_back(std::abs(a[at] - b[at]));
    sum += errors.back();
  }
  if (errors.empty()) return {};
  std::ranges::sort(errors);
  return {sum / errors.size(), errors[std::min(errors.size() - 1, errors.size() * 99 / 100)], errors.back()};
}

// The cube at b12 (lighting_VS_PS c2-c7: +x, -x, +y, -y, +z, -z), one register each.
ComPtr<ID3D11Buffer> SkyCube(const std::array<std::array<float, 3>, 6>& faces) {
  std::array<float, 8 * 4> registers = {};
  for (size_t face = 0; face < 6; ++face) std::memcpy(&registers[(2 + face) * 4], faces[face].data(), 12);
  return Constants(registers.data(), sizeof(registers));
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::filesystem::path tree = argv[1], base = argv[2], embed = (argc > 3) ? argv[3] : "";
  const auto folder = tree / "src/games/twattila";
  char warp_switch[2] = {};
  const bool warp = GetEnvironmentVariableA("RENODX_TW_TEST_WARP", warp_switch, sizeof(warp_switch)) == 1 && warp_switch[0] == '1';
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr,
                               &context))) {
    return 1;
  }

  // 0.
  int compared = 0, differ = 0;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    const auto name = entry.path().filename().string();
    if (!name.ends_with("_5_0.hlsl") || name.starts_with("ao_bitmask_gtvb") || name.starts_with("ao_bitmask_sky")) continue;
    const auto tree_code = Compile(entry.path(), {});
    const auto base_code = Compile(entry.path(), base);
    ++compared;
    if (tree_code.empty() || tree_code != base_code) {
      std::printf("0 %s: tree bytes differ from the base's\n", name.c_str());
      ++differ;
    }
  }
  std::printf("0 G-0: %d twattila shaders, %d differ from the base's\n", compared, differ);
  Check(differ == 0 && compared > 20, "0 G-0 bytes");
  const auto ao_code = Compile(folder / "ao_bitmask.ps_5_0.hlsl", {});
  const auto gtvb_code = Compile(folder / "ao_bitmask_gtvb.ps_5_0.hlsl", {});
  // Must FAIL in part 1: the AO's mask from the GI's samples too.
  const auto mutant_code = Compile(folder / "ao_bitmask_gtvb.ps_5_0.hlsl", {}, "if (ao_sample) occluded |= covered;", "occluded |= covered;");
  if (ao_code.empty() || gtvb_code.empty() || mutant_code.empty()) return 1;
  Check(gtvb_code != ao_code, "0 CONTROL ao_bitmask_gtvb's bytes differ from ao_bitmask's");
  ComPtr<ID3D11PixelShader> ao, gtvb, mutant;
  if (FAILED(device->CreatePixelShader(ao_code.data(), ao_code.size(), nullptr, &ao))
      || FAILED(device->CreatePixelShader(gtvb_code.data(), gtvb_code.size(), nullptr, &gtvb))
      || FAILED(device->CreatePixelShader(mutant_code.data(), mutant_code.size(), nullptr, &mutant))) {
    return 1;
  }

  // 1. WARP: a quick subset (hours at 4K otherwise); the GPU: every case.
  std::vector<Case> cases = {
      {.name = "walls, auto, r 3, parity 0", .ratio = 3.f, .parity = 0.f, .frames = 32},
      {.name = "walls, auto, r 3, parity 1", .ratio = 3.f, .parity = 1.f},
      {.name = "walls, auto, r 1.5, every block", .ratio = 1.5f, .parity = -1.f},
      {.name = "walls, no auto, r 2, parity 0", .auto_thickness = false, .ratio = 2.f, .parity = 0.f},
      {.name = "walls, auto, exact, r 4, parity 1", .exact_depth = true, .ratio = 4.f, .parity = 1.f},
      {.name = "walls, no auto, exact, r 3, every block", .auto_thickness = false, .exact_depth = true, .ratio = 3.f, .parity = -1.f},
      {.name = "walls, auto, r 1, parity 0, 1 direction", .ratio = 1.f, .parity = 0.f, .directions = 1.f},
  };
  for (const float pitch : {5.f, 13.6f, 20.f, 30.f, 45.f, 60.f}) {
    cases.push_back({.name = "flat ground, auto, r 3, parity 0", .pitch = pitch, .ratio = 3.f, .parity = 0.f, .frames = 4});
  }
  if (warp) {
    cases = {{.name = "walls, auto, r 3, parity 0", .ratio = 3.f, .parity = 0.f, .frames = 2},
             {.name = "walls, no auto, exact, r 1.5, every block", .auto_thickness = false, .exact_depth = true, .ratio = 1.5f, .parity = -1.f,
              .frames = 1},
             {.name = "flat ground, auto, r 3, parity 1", .pitch = 13.6f, .ratio = 3.f, .parity = 1.f, .frames = 1}};
  }
  std::vector<float> base_values, values, again;
  float last_pitch = -1.f;
  std::unique_ptr<Pass> pass;
  bool mutant_failed = false;
  for (const auto& test : cases) {
    if (!pass || test.pitch != last_pitch) {
      pass = std::make_unique<Pass>(MakeDepth(test.pitch));
      last_pitch = test.pitch;
    }
    pass->MakeRecords(test);
    uint64_t apart = 0, aa = 0;
    for (int frame = 1; frame <= test.frames; ++frame) {
      pass->Draw(ao.Get(), test, frame, false, &base_values);
      pass->Draw(gtvb.Get(), test, frame, true, &values);
      apart += TexelsApart(base_values, values);
      if (frame == 1) {
        pass->Draw(ao.Get(), test, frame, false, &again);
        aa = TexelsApart(base_values, again);
        const Records records = pass->ReadRecords(test);
        auto counts = records.counts;
        std::ranges::sort(counts);
        const auto at = [&](double share) { return counts.empty() ? 0u : counts[std::min(counts.size() - 1, static_cast<size_t>(share * counts.size()))]; };
        std::printf("1 %s, pitch %.1f: receivers %llu of %llu lanes (%llu wrong), marched %llu, near %llu, overflow %llu; records a slice p50 %u "
                    "p99 %u max %u (cap %u)\n",
                    test.name, test.pitch, static_cast<unsigned long long>(records.receivers), static_cast<unsigned long long>(records.expected),
                    static_cast<unsigned long long>(records.wrong), static_cast<unsigned long long>(records.marched),
                    static_cast<unsigned long long>(records.near_field), static_cast<unsigned long long>(records.overflow), at(0.5), at(0.99),
                    counts.empty() ? 0u : counts.back(), RECORD_CAP);
        const bool vacuity = records.wrong == 0 && records.receivers == records.expected && records.expected > 0
                             && (test.pitch > 0.f || std::ranges::any_of(counts, [](uint32_t count) { return count > 0; }));
        Check(vacuity, "  vacuity: every receiver lane written, nothing else, records written");
        if (!mutant_failed && test.pitch == 0.f) {
          pass->Draw(mutant.Get(), test, frame, true, &again);
          const uint64_t mutant_apart = TexelsApart(base_values, again);
          std::printf("  must-FAIL mutant (the AO's mask from the GI's samples too): %llu texels apart\n", static_cast<unsigned long long>(mutant_apart));
          mutant_failed = mutant_apart > 0;
        }
      }
    }
    std::printf("1 G-1 %s, pitch %.1f, %d frames: %llu texel frames apart (CONTROL A/A frame 1: %llu)\n", test.name, test.pitch, test.frames,
                static_cast<unsigned long long>(apart), static_cast<unsigned long long>(aa));
    Check(apart == 0 && aa == 0, "  G-1 0 texels apart, A/A 0");
  }
  Check(mutant_failed, "1 CONTROL the mutant fails G-1");

  // 2. A jittered projection (offsets 0.3 / -0.2 pixels in NDC, as TAA's): the GI's position from the whole inverse,
  // the AO's from tan_half_fov x z (no jitter), at pixel (1000, 700), z 10.
  for (const float jitter : {0.f, 1.f}) {
    const float tan_half_y = std::tan(0.5f * 60.f * 3.14159265f / 180.f), tan_half_x = tan_half_y * W / H;
    const float jx = jitter * 0.3f * 2.f / W, jy = jitter * -0.2f * 2.f / H;
    const float px = 1000.5f, py = 700.5f, z = 10.f;
    const float ndc_x = px / W * 2.f - 1.f, ndc_y = 1.f - py / H * 2.f;
    // Projection x_clip = x / tan_x + jx z, w = z: inverse x = (ndc_x - jx) tan_x z.
    const float gi_x = (ndc_x - jx) * tan_half_x * z, gi_y = (ndc_y - jy) * tan_half_y * z;
    const float ao_x = ndc_x * tan_half_x * z, ao_y = ndc_y * tan_half_y * z;
    std::printf("2 view space at (1000, 700), z 10, jitter %s: AO (%.5f, %.5f) GI (%.5f, %.5f): %.2e m apart (axes and signs agree: %s)\n",
                (jitter > 0.f) ? "0.3 / -0.2 px" : "none", ao_x, ao_y, gi_x, gi_y, std::hypot(ao_x - gi_x, ao_y - gi_y),
                (ao_x * gi_x > 0.f && ao_y * gi_y > 0.f) ? "yes" : "NO");
  }
  // 3. Sky Light Through Openings.
  const auto sky_code = Compile(folder / "ao_bitmask_sky.ps_5_0.hlsl", {});
  const auto gtvb_sky_code = Compile(folder / "ao_bitmask_gtvb_sky.ps_5_0.hlsl", {});
  // The reference: each sector its own direction (its centre's share inverted by bisection), in place of the sub-arcs:
  // from their pole through their direction's step, the sub-arcs' loop's own closing brace then closing the sectors'.
  const std::string reference_block = R"(const float sky_pole = saturate((-slice_info.normal_angle + 0.5f * BITMASK_PI) / BITMASK_PI);
      [loop]
      for (uint sector = 0u; sector < 32u; ++sector) {
        const float centre = (sector + 0.5f - slice_jitter) / 32.f;
        float low = 0.f;
        float high = 1.f;
        [loop]
        for (int bisection = 0; bisection < 20; ++bisection) {
          const float middle = 0.5f * (low + high);
          if (BitmaskCosineShare(middle, slice_info.normal_angle, slice_info.cos_normal, middle > sky_pole) < centre) {
            low = middle;
          } else {
            high = middle;
          }
        }
        const float angle = (0.5f * (low + high) - 0.5f) * BITMASK_PI + slice_info.normal_angle;
        const float luminance = AoSkyLuminance(cos(angle) * view + sin(angle) * slice_info.direction);
        sky_closed += ((occluded >> sector) & 1u) * luminance;
        sky_all += luminance;)";
  const auto reference_code = Compile(folder / "ao_bitmask_sky.ps_5_0.hlsl", {}, "const float sky_pole = ", reference_block,
                                      "* 0.70710678f;");
  struct Mutant {
    const char* name;
    std::string replace, with;
    std::vector<uint8_t> code;
    ComPtr<ID3D11PixelShader> shader;
    bool failed = false;
  };
  std::vector<Mutant> mutants = {
      {.name = "+y / -y swapped", .replace = "ao_sky_cube[(world.y < 0.f) ? 3 : 2]", .with = "ao_sky_cube[(world.y < 0.f) ? 2 : 3]"},
      {.name = "view untransposed", .replace = "mul((float3x3)view, direction)", .with = "mul(direction, (float3x3)view)"},
      {.name = "denominator from the sub-arcs' widths", .replace = "sky_all += countbits(sectors) * luminance;", .with = "sky_all += 8.f * luminance;"},
  };
  for (auto& mutant : mutants) mutant.code = Compile(folder / "ao_bitmask_sky.ps_5_0.hlsl", {}, mutant.replace, mutant.with);
  if (sky_code.empty() || gtvb_sky_code.empty() || reference_code.empty()
      || std::ranges::any_of(mutants, [](const Mutant& mutant) { return mutant.code.empty(); })) {
    return 1;
  }
  Check(sky_code != ao_code && gtvb_sky_code != gtvb_code, "3 SK-0 CONTROL the sky builds' bytes differ from today's");
  if (!embed.empty()) {
    const std::pair<const char*, const std::vector<uint8_t>*> tested[] = {
        {"ao_bitmask", &ao_code}, {"ao_bitmask_sky", &sky_code}, {"ao_bitmask_gtvb", &gtvb_code}, {"ao_bitmask_gtvb_sky", &gtvb_sky_code}};
    int same = 0;
    for (const auto& [name, code] : tested) {
      const auto built = ReadAll(embed / (std::string(name) + ".cso"));
      const bool equal = built.size() == code->size() && std::memcmp(built.data(), code->data(), built.size()) == 0;
      std::printf("3 bytes %s: the build's %zu B, the test's %zu B, %s\n", name, built.size(), code->size(), equal ? "equal" : "DIFFERENT");
      same += equal ? 1 : 0;
    }
    Check(same == 4, "3 the tested bytes are the build's (ao_bitmask, _sky, _gtvb, _gtvb_sky)");
  }
  ComPtr<ID3D11PixelShader> sky, gtvb_sky, reference;
  if (FAILED(device->CreatePixelShader(sky_code.data(), sky_code.size(), nullptr, &sky))
      || FAILED(device->CreatePixelShader(gtvb_sky_code.data(), gtvb_sky_code.size(), nullptr, &gtvb_sky))
      || FAILED(device->CreatePixelShader(reference_code.data(), reference_code.size(), nullptr, &reference))) {
    return 1;
  }
  for (auto& mutant : mutants) device->CreatePixelShader(mutant.code.data(), mutant.code.size(), nullptr, &mutant.shader);
  // A game-like cube: the sky above brighter and bluer, the ground below dark.
  const auto uniform_cube = SkyCube({{{0.4f, 0.4f, 0.4f}, {0.4f, 0.4f, 0.4f}, {0.4f, 0.4f, 0.4f}, {0.4f, 0.4f, 0.4f}, {0.4f, 0.4f, 0.4f}, {0.4f, 0.4f, 0.4f}}});
  const auto black_cube = SkyCube({});
  const auto game_cube = SkyCube({{{0.30f, 0.33f, 0.38f}, {0.28f, 0.31f, 0.36f}, {0.55f, 0.65f, 0.85f}, {0.12f, 0.10f, 0.08f}, {0.32f, 0.35f, 0.40f},
                                   {0.26f, 0.29f, 0.34f}}});
  std::vector<Case> sky_cases = {
      {.name = "walls, view 15 down, 25 yaw", .ratio = 3.f, .frames = 2, .view_pitch = 15.f, .view_yaw = 25.f},
      {.name = "walls, view 30 down, -40 yaw", .ratio = 3.f, .frames = 2, .view_pitch = 30.f, .view_yaw = -40.f},
      {.name = "walls under a roof, view 10 down, 35 yaw", .pitch = -1.f, .ratio = 3.f, .frames = 2, .view_pitch = 10.f, .view_yaw = 35.f},
      {.name = "flat ground 30, exact, 20 yaw", .pitch = 30.f, .exact_depth = true, .ratio = 3.f, .frames = 2, .view_pitch = 30.f,
       .view_yaw = 20.f},
  };
  if (warp) sky_cases = {{.name = "walls, view 30 down, -40 yaw", .ratio = 3.f, .frames = 1, .view_pitch = 30.f, .view_yaw = -40.f}};
  std::vector<float> sky_values, other;
  for (const auto& test : sky_cases) {
    if (!pass || test.pitch != last_pitch) {
      pass = std::make_unique<Pass>(MakeDepth(test.pitch));
      last_pitch = test.pitch;
    }
    pass->MakeRecords(test);
    for (int frame = 1; frame <= test.frames; ++frame) {
      // SK-1.
      pass->Draw(ao.Get(), test, frame, false, &base_values);
      pass->Draw(sky.Get(), test, frame, false, &sky_values, uniform_cube.Get());
      double uniform_apart = 0.0;
      uint64_t distance_apart = 0;
      for (size_t at = 0; at < base_values.size(); at += 2) {
        uniform_apart = std::max(uniform_apart, static_cast<double>(std::abs(base_values[at] - sky_values[at])));
        distance_apart += (std::memcmp(&base_values[at + 1], &sky_values[at + 1], 4) != 0) ? 1 : 0;
      }
      pass->Draw(sky.Get(), test, frame, false, &other, black_cube.Get());
      uint64_t black_apart = 0;
      for (size_t at = 0; at < base_values.size(); at += 2) {
        black_apart += (base_values[at] > 0.f && std::memcmp(&base_values[at], &other[at], 8) != 0) ? 1 : 0;
      }
      pass->Draw(sky.Get(), test, frame, false, &sky_values, game_cube.Get());
      uint64_t open = 0, open_apart = 0;
      for (size_t at = 0; at < base_values.size(); at += 2) {
        if (!(base_values[at + 1] > 0.f) || base_values[at] != 1.f) continue;
        ++open;
        open_apart += (sky_values[at] != 1.f) ? 1 : 0;
      }
      pass->Draw(gtvb_sky.Get(), test, frame, true, &other, game_cube.Get());
      const uint64_t gtvb_apart = TexelsApart(sky_values, other);
      std::printf("3 SK-1 %s, frame %d: one colour max |R - V| %.2e (distance apart %llu); black cube %llu texels apart; every sector open "
                  "%llu texels, %llu not 1.0; _gtvb_sky vs _sky %llu apart\n",
                  test.name, frame, uniform_apart, static_cast<unsigned long long>(distance_apart), static_cast<unsigned long long>(black_apart),
                  static_cast<unsigned long long>(open), static_cast<unsigned long long>(open_apart), static_cast<unsigned long long>(gtvb_apart));
      Check(uniform_apart <= 1e-6 && distance_apart == 0 && black_apart == 0 && open > 0 && open_apart == 0 && gtvb_apart == 0, "  SK-1");
      if (warp) continue;
      // SK-2, SK-3, SK-4 (the GPU: the reference's 32 x 20 shares a slice are hours on WARP at 4K).
      pass->Draw(reference.Get(), test, frame, false, &other, game_cube.Get());
      const auto error = ValueError(sky_values, other);
      const auto weighted = ValueError(base_values, other);
      std::printf("3 SK-2 %s, frame %d: |R - R_ref| mean %.5f p99 %.5f max %.5f (|V - R_ref| mean %.5f p99 %.5f: what the sky changes)\n",
                  test.name, frame, error[0], error[1], error[2], weighted[0], weighted[1]);
      Check(error[0] <= 0.005 && error[1] <= 0.02, "  SK-2 mean <= 0.005, p99 <= 0.02");
      for (auto& mutant : mutants) {
        pass->Draw(mutant.shader.Get(), test, frame, false, &again, game_cube.Get());
        const auto mutant_error = ValueError(again, other);
        std::printf("  SK-3 mutant %s: mean %.5f p99 %.5f\n", mutant.name, mutant_error[0], mutant_error[1]);
        mutant.failed = mutant.failed || mutant_error[0] > 0.005 || mutant_error[1] > 0.02;
      }
      if (frame != 1) continue;
      // SK-4: R - V by V's bucket.
      constexpr std::array<float, 5> EDGES = {0.f, 0.6f, 0.9f, 0.999f, 1.0001f};
      for (size_t bucket = 0; bucket + 1 < EDGES.size(); ++bucket) {
        double sum = 0.0;
        uint64_t count = 0;
        float low = 1.f, high = -1.f;
        for (size_t at = 0; at < base_values.size(); at += 2) {
          if (!(base_values[at + 1] > 0.f) || base_values[at] < EDGES[bucket] || base_values[at] >= EDGES[bucket + 1]) continue;
          const float change = sky_values[at] - base_values[at];
          sum += change;
          low = std::min(low, change);
          high = std::max(high, change);
          ++count;
        }
        std::printf("  SK-4 V %.3f-%.3f: %llu texels, R - V mean %+.4f (min %+.4f, max %+.4f)\n", EDGES[bucket], std::min(EDGES[bucket + 1], 1.f),
                    static_cast<unsigned long long>(count), count ? sum / count : 0.0, count ? low : 0.f, count ? high : 0.f);
      }
    }
  }
  for (const auto& mutant : mutants) {
    if (warp) break;
    std::printf("3 SK-3 must-FAIL %s: %s\n", mutant.name, mutant.failed ? "fails (ok)" : "PASSES");
    Check(mutant.failed, "  SK-3");
  }

  std::printf(failures == 0 ? "GTVB UNIFIED 1A + S ALL PASSED\n" : "GTVB UNIFIED 1A + S: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
