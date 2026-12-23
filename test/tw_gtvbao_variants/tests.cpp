// GT-VBAO's per-sample math variants (twattila/bitmask.hlsli BITMASK_VARIANT; G15's A/B, g15_gtvbao_ab.md): Attila's AO
// pass (ao_bitmask.ps_5_0.hlsl over bitmask_ssao.hlsli, compiled here as the build does: ps_5_0, /O3) at V0 (today), V1
// (each side's early stop alone, on V0's math) and V2 (V1, the cosine domain, the cosine shares' per-slice terms, z in
// 2 terms), the same picture; V3 (V2, sectors equal in angle weighted at the slice's end, a look change: no row, its
// error past ATN's 10 % over V0's) listed with its error over V0's, information only.
// On the GPU at 3840 x 2160 (R-631; R-614: the RTX 5090 is the gate, WARP passed what the 5090 did not), each frame's
// pictures compared as they are drawn (no frame kept: a 4K frame is 33 MB).
// 1. V0 unchanged: the tree's V0 bytes = the base's (run.ps1 -Base: its bitmask.hlsli / bitmask_ssao.hlsli served in
//    place of the tree's).
// 2. Walls, box and poles (warp_tests/ao/gtvbao_test.cpp's scene, radius 1 m, thickness 0.15, Quality 2, Directions 2),
//    Auto Thickness off and on: per variant, 32 noise frames: mean AO, mean |error| against a CPU reference (512 cosine
//    rays marched against the same depth, on every 32nd pixel each way: 8160 of them), mean |delta| against V0, and
//    over every frame's pixels how many lie one sector apart from V0 (1/(32 x slices)) and how many more; the frames
//    bit-equal to V0's (V1: all, its gate). PNGs at a quarter size: V0 | variant | |delta| x 8 (each block's
//    largest).
// 3. Flat ground over a pitch sweep (5-60 degrees, the plane 2 m below): mean, lowest and the share under 0.95 per
//    variant (the open plane reads ~1; the share under 0.95 must not grow).
// Writes ao_bitmask_v0 / v1 / v2 / v3.cso beside the PNGs (for the timing runs).
// Pass: V0's bytes the base's; per variant mean |delta| < 1e-4 and at most 0.01% of pixel frames one sector apart, none
// more (G15's gate, unchanged); the flat share under 0.95 not above V0's; V1 (V0's math, R-614 key M3) every frame
// bit-equal to V0's, in parts 2 and 3. CONTROL: V0 against itself, 0 apart (else
// the frames aren't deterministic and the counts say nothing).
// tests.exe <tree> <base copies folder or -> <png folder>
// `--direction` (R-2784; run.ps1 -Direction): no gate of the variants; the pass's surface direction (depth_normal.hlsli) against NVIDIA's
// own text in its place (test/nvidia_viewnormal.hlsli), in part 2's scene with a depth buffer cleared to 1 as the game's, at full,
// 3/4, half and quarter size, with the tile's noise and Ray Reconstruction's white one, 4 frames each. Pass, frozen before the first run: at most 10 of a
// million pixels over half a sector of one slice apart (both compiled without reordering), and the planted fault, the tangent from the
// side that misses more, over 100 pixels.
// And (R-2826) a near sample's place, at the same sizes: the same pass with NVIDIA's two lines in the shipped one's place (the
// pixel a sample falls on, read there, its centre the place: vk_animated_clusters hbao_calc.comp.glsl:119-131). Pass, frozen before the
// first run: no pixel over half a sector apart, and the planted fault, that pixel's depth at the sample's own place, over 100 pixels under
// the white noise at full size.
// `--radius` (R-2833; run.ps1 -Radius): the radius and the thickness of every pixel of flat ground out to 1000 m, battle's units and a
// campaign's (0.04 a metre), against Donut's line written here (radius x max(1, depth / 100 m)): within 4 float32 steps, the sky at 1. The
// planted fault, 50 m for 100, has to miss it.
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
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "../tw_device.hpp"

namespace attila {
#include "src/games/twattila/shared.h"
}

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT W = 3840, H = 2160;
constexpr float THICKNESS = 0.15f;
constexpr int FRAMES = 32;
constexpr int VARIANTS = 4;
// The CPU reference's pixels: every 32nd each way (at 4K a pixel's 512 rays take ~800 steps each).
constexpr UINT REFERENCE_STRIDE = 32;
// The PNGs' blocks (a quarter of the size each way).
constexpr UINT PNG_BLOCK = 4;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;

std::vector<char> ReadAll(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// Strict bit equality (a float compare takes -0 for +0).
bool BitEqual(const std::vector<float>& a, const std::vector<float>& b) {
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

// One text of an included file in place of another (it stands there once).
struct Change {
  std::string file, from, to;
};

// The tree's includes, with bitmask.hlsli / bitmask_ssao.hlsli from `base` when set, and `change`.
class Includes : public ID3DInclude {
 public:
  Includes(std::filesystem::path root, std::filesystem::path base, Change change) : root_(std::move(root)), base_(std::move(base)), change_(std::move(change)) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) noexcept override {
    const auto from = (parent != nullptr && folders_.contains(parent)) ? folders_[parent] : root_;
    auto path = (from / name).lexically_normal();
    const auto file = path.filename().string();
    if (!base_.empty() && (file == "bitmask.hlsli" || file == "bitmask_ssao.hlsli")) path = base_ / file;
    auto text = std::make_unique<std::vector<char>>(ReadAll(path));
    if (text->empty()) return E_FAIL;
    if (file == change_.file) {
      std::string changed(text->begin(), text->end());
      const size_t at = changed.find(change_.from);
      if (at == std::string::npos || changed.find(change_.from, at + 1) != std::string::npos) return E_FAIL;
      changed.replace(at, change_.from.size(), change_.to);
      text->assign(changed.begin(), changed.end());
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
  Change change_;
  std::map<LPCVOID, std::filesystem::path> folders_;
  std::vector<std::unique_ptr<std::vector<char>>> texts_;
};

std::vector<uint8_t> Compile(const std::filesystem::path& tree, const std::filesystem::path& base, int variant, const Change& change = {}, UINT flags = 0) {
  const auto shader = tree / "src/games/twattila/ao_bitmask.ps_5_0.hlsl";
  const auto source = ReadAll(shader);
  const std::string value = std::to_string(variant);
  const D3D_SHADER_MACRO defines[] = {{"BITMASK_VARIANT", value.c_str()}, {nullptr, nullptr}};
  Includes includes(shader.parent_path(), base, change);
  ComPtr<ID3DBlob> code, errors;
  if (FAILED(D3DCompile(source.data(), source.size(), shader.string().c_str(), (variant == 0) ? nullptr : defines, &includes, "main", "ps_5_0",
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | flags, 0, &code, &errors))) {
    std::printf("compile V%d%s failed: %s\n", variant, base.empty() ? "" : " (base)",
                errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return {};
  }
  const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {bytes, bytes + code->GetBufferSize()};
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

struct V3 {
  float x, y, z;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 Normalize(V3 a) { return a * (1.f / std::sqrt(Dot(a, a))); }

struct Scene {
  float tan_half_x = 0.f, tan_half_y = 0.f;
  std::vector<float> depth;  // 0.1 / z, 0 the sky
  std::vector<uint8_t> surface;  // 0 the sky, 1 the ground, 2 a front (part 2's scene): its direction for Reference
  float SurfaceZ(int x, int y) const {
    if (x < 0 || y < 0 || x >= static_cast<int>(W) || y >= static_cast<int>(H)) return 0.f;
    const float d = depth[static_cast<size_t>(y) * W + x];
    return (d > 0.f) ? (0.1f / d) : 0.f;
  }
  V3 Position(float px, float py, float z) const { return {(px / W * 2.f - 1.f) * tan_half_x * z, (1.f - py / H * 2.f) * tan_half_y * z, z}; }
};

// gtvbao_test.cpp's: the ground 2 below, a wall, a box's front, three thin poles; or (pitch > 0) the ground alone seen
// `pitch` degrees down.
Scene MakeScene(float pitch) {
  Scene scene;
  const float fov = 60.f * 3.14159265f / 180.f;
  scene.tan_half_y = std::tan(0.5f * fov);
  scene.tan_half_x = scene.tan_half_y * W / H;
  scene.depth.assign(static_cast<size_t>(W) * H, 0.f);
  scene.surface.assign(static_cast<size_t>(W) * H, 0);
  const float down = pitch * 3.14159265f / 180.f;
  for (UINT y = 0; y < H; ++y) {
    for (UINT x = 0; x < W; ++x) {
      const float dx = ((x + 0.5f) / W * 2.f - 1.f) * scene.tan_half_x;
      const float dy = (1.f - (y + 0.5f) / H * 2.f) * scene.tan_half_y;
      float z = 1e9f;
      if (pitch > 0.f) {
        const float fall = std::sin(down) - dy * std::cos(down);
        if (fall > 0.f) z = 2.f / fall;
        if (z > 1e3f) z = 1e9f;
      } else {
        if (dy < 0.f) z = 2.f / -dy;
        const float ground = z;
        if (dx * 9.f <= -1.2f && 9.f < z) z = 9.f;
        if (dx * 7.f >= 0.f && dx * 7.f <= 1.5f && dy * 7.f >= -2.f && dy * 7.f <= -0.8f && 7.f < z) z = 7.f;
        for (int p = 0; p < 3; ++p) {
          const float px = -0.6f + 0.5f * p;
          if (dx * 5.f >= px && dx * 5.f <= px + 0.05f && dy * 5.f >= -2.f && dy * 5.f <= 0.5f && 5.f < z) z = 5.f;
        }
        if (z < 1e8f) scene.surface[static_cast<size_t>(y) * W + x] = (z == ground) ? 1 : 2;
      }
      scene.depth[static_cast<size_t>(y) * W + x] = (z < 1e8f) ? (0.1f / z) : 0.f;
    }
  }
  return scene;
}

bool IsReferencePixel(UINT x, UINT y) { return x % REFERENCE_STRIDE == REFERENCE_STRIDE / 2 && y % REFERENCE_STRIDE == REFERENCE_STRIDE / 2; }

// gtvbao_test.cpp's CPU reference: 512 cosine-weighted rays per pixel, marched to the radius against the depth, on the
// reference pixels (IsReferencePixel; each pixel's own random sequence, so the threads' order does not matter), about the surface's own direction.
std::vector<double> Reference(const Scene& scene) {
  std::vector<double> reference(static_cast<size_t>(W) * H, 1.0);
  const auto rows = [&](UINT first, UINT step) {
    std::uniform_real_distribution<float> uniform(0.f, 1.f);
    for (UINT y = first; y < H; y += step) {
      for (UINT x = REFERENCE_STRIDE / 2; x < W; x += REFERENCE_STRIDE) {
        const float z = scene.SurfaceZ(x, y);
        if (z <= 0.f) continue;
        std::mt19937 rng(7u + y * W + x);
        const V3 p = scene.Position(x + 0.5f, y + 0.5f, z);
        const V3 n = (scene.surface[static_cast<size_t>(y) * W + x] == 1) ? V3{0, 1, 0} : V3{0, 0, -1};
        const V3 a = (std::fabs(n.x) < 0.9f) ? V3{1, 0, 0} : V3{0, 1, 0};
        const V3 t = Normalize(Cross(a, n));
        const V3 b = Cross(n, t);
        const float pixel_size = 2.f * z * scene.tan_half_y / H;
        int hits = 0;
        constexpr int RAYS = 512;
        for (int ray = 0; ray < RAYS; ++ray) {
          const float r1 = uniform(rng), r2 = uniform(rng);
          const float sr = std::sqrt(r1);
          const V3 dir = Normalize(t * (sr * std::cos(6.2831853f * r2)) + b * (sr * std::sin(6.2831853f * r2)) + n * std::sqrt(1.f - r1));
          bool hit = false;
          for (float s = 1.5f * pixel_size; s <= 1.f && !hit; s += 0.5f * pixel_size) {
            const V3 q = p + dir * s;
            if (q.z <= 0.f) break;
            const float px = (q.x / (q.z * scene.tan_half_x) * 0.5f + 0.5f) * W;
            const float py = (0.5f - q.y / (q.z * scene.tan_half_y) * 0.5f) * H;
            const float sz = scene.SurfaceZ(static_cast<int>(px), static_cast<int>(py));
            if (sz <= 0.f) continue;
            const float sthick = THICKNESS * (1.f + 0.02f * sz);
            const V3 sp = scene.Position(std::floor(px) + 0.5f, std::floor(py) + 0.5f, sz);
            if (q.z > sz && q.z < sz + sthick && Dot(sp - p, sp - p) <= 1.f) hit = true;
          }
          hits += hit ? 1 : 0;
        }
        reference[static_cast<size_t>(y) * W + x] = 1.0 - static_cast<double>(hits) / RAYS;
      }
    }
  };
  // 8 threads (ATN's 16 V-cache threads: half of them), each every 8th reference row.
  constexpr UINT THREADS = 8;
  std::vector<std::thread> threads;
  for (UINT thread = 0; thread < THREADS; ++thread) threads.emplace_back(rows, REFERENCE_STRIDE / 2 + thread * REFERENCE_STRIDE, THREADS * REFERENCE_STRIDE);
  for (auto& thread : threads) thread.join();
  return reference;
}

// A scene's depth, constants and target on the device: Draw gives one frame's AO.
class Pass {
 public:
  // `cleared_to_1`: the scene's depth is 1 - 0.1 / z, 1 the sky.
  explicit Pass(const Scene& scene, bool cleared_to_1 = false) {
    const D3D11_TEXTURE2D_DESC depth_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                             .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA depth_data = {.pSysMem = scene.depth.data(), .SysMemPitch = W * 4};
    ComPtr<ID3D11Texture2D> depth_texture;
    device->CreateTexture2D(&depth_desc, &depth_data, &depth_texture);
    device->CreateShaderResourceView(depth_texture.Get(), nullptr, &depth_view_);
    // camera_VS_PS: inv_projection (c17-c20) z = 1 / (0.1 x depth), g_screen_size, g_viewport_dimensions.
    std::array<float, 36 * 4> camera = {};
    camera[19 * 4 + 3] = 0.1f;
    camera[20 * 4 + 2] = cleared_to_1 ? -1.f : 1.f;
    camera[20 * 4 + 3] = cleared_to_1 ? 1.f : 0.f;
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
    buffers_ = {Constants(camera.data(), sizeof(camera)), Constants(ssao.data(), sizeof(ssao))};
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
    // The pass returns its value in .x (no addon target at full size without Temporal Smoothing or the Denoiser).
    D3D11_TEXTURE2D_DESC target_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                        .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    device->CreateTexture2D(&target_desc, nullptr, &target_);
    device->CreateRenderTargetView(target_.Get(), nullptr, &rtv_);
    target_desc.Usage = D3D11_USAGE_STAGING;
    target_desc.BindFlags = 0;
    target_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&target_desc, nullptr, &staging_);
  }

  // Frame `frame`'s AO into `values` (W x H; `scale` 2: at half size, in the corner; 4 / 3: at 3/4).
  void Draw(ID3D11PixelShader* ps, int frame, bool auto_thickness, std::vector<float>* values, float scale = 1.f, float units_per_metre = 1.f) {
    attila::ShaderInjectData injection = {};
    injection.ssao_strength = 1.f;
    injection.ssao_radius = 1.f;
    injection.units_per_metre = units_per_metre;
    injection.ssao_thickness = THICKNESS;
    injection.ssao_quality = 2.f;
    injection.ssao_directions = 2.f;
    injection.ssao_auto_thickness = auto_thickness ? 1.f : 0.f;
    injection.ssao_frame = static_cast<float>(frame);
    injection.ssao_scale = scale;
    const auto injection_buffer = Constants(&injection, sizeof(injection));
    // b11 (bitmask_ssao.hlsli ao_history_motion, ao_pass.hpp HistoryConstants): the view's pixels and the AO's texels at
    // c9, which AoPointOf reads (AoPixelOf, d_ao_noise.md 3.3).
    std::array<uint32_t, 15 * 4> history = {};
    history[9 * 4 + 0] = W;
    history[9 * 4 + 1] = H;
    history[9 * 4 + 2] = static_cast<UINT>(std::lround(W / scale));
    history[9 * 4 + 3] = static_cast<UINT>(std::lround(H / scale));
    const auto history_buffer = Constants(history.data(), sizeof(history));
    context->VSSetShader(vs_.Get(), nullptr, 0);
    context->PSSetShader(ps, nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11Buffer* raw[2] = {buffers_[0].Get(), buffers_[1].Get()};
    context->PSSetConstantBuffers(0, 2, raw);
    context->PSSetConstantBuffers(11, 1, history_buffer.GetAddressOf());
    context->PSSetConstantBuffers(13, 1, injection_buffer.GetAddressOf());
    context->PSSetShaderResources(0, 1, depth_view_.GetAddressOf());
    context->PSSetSamplers(0, 1, sampler_.GetAddressOf());
    const D3D11_VIEWPORT viewport = {.Width = std::round(W / scale), .Height = std::round(H / scale), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, rtv_.GetAddressOf(), nullptr);
    context->Draw(3, 0);
    context->CopyResource(staging_.Get(), target_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    values->resize(size_t{W} * H);
    for (UINT y = 0; y < H; ++y) {
      std::memcpy(values->data() + size_t{y} * W, static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, W * sizeof(float));
    }
    context->Unmap(staging_.Get(), 0);
  }

 private:
  ComPtr<ID3D11ShaderResourceView> depth_view_;
  std::array<ComPtr<ID3D11Buffer>, 2> buffers_;
  ComPtr<ID3D11VertexShader> vs_;
  ComPtr<ID3D11SamplerState> sampler_;
  ComPtr<ID3D11Texture2D> target_, staging_;
  ComPtr<ID3D11RenderTargetView> rtv_;
};

// An 8-bit grey PNG (stored deflate blocks).
void WritePng(const std::filesystem::path& path, const std::vector<uint8_t>& grey, UINT width, UINT height) {
  std::array<uint32_t, 256> table = {};
  for (uint32_t n = 0; n < 256; ++n) {
    uint32_t c = n;
    for (int k = 0; k < 8; ++k) c = ((c & 1u) != 0u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
    table[n] = c;
  }
  std::vector<uint8_t> raw;
  for (UINT y = 0; y < height; ++y) {
    raw.push_back(0);
    raw.insert(raw.end(), grey.begin() + static_cast<ptrdiff_t>(size_t{y} * width), grey.begin() + static_cast<ptrdiff_t>(size_t{y + 1} * width));
  }
  std::vector<uint8_t> zlib = {0x78, 0x01};
  for (size_t at = 0; at < raw.size(); at += 65535) {
    const auto length = static_cast<uint16_t>(std::min<size_t>(65535, raw.size() - at));
    zlib.push_back((at + length >= raw.size()) ? 1 : 0);
    zlib.insert(zlib.end(), {static_cast<uint8_t>(length), static_cast<uint8_t>(length >> 8), static_cast<uint8_t>(~length),
                             static_cast<uint8_t>(~length >> 8)});
    zlib.insert(zlib.end(), raw.begin() + static_cast<ptrdiff_t>(at), raw.begin() + static_cast<ptrdiff_t>(at + length));
  }
  uint32_t s1 = 1, s2 = 0;
  for (const uint8_t byte : raw) {
    s1 = (s1 + byte) % 65521;
    s2 = (s2 + s1) % 65521;
  }
  const uint32_t adler = (s2 << 16) | s1;
  zlib.insert(zlib.end(), {static_cast<uint8_t>(adler >> 24), static_cast<uint8_t>(adler >> 16), static_cast<uint8_t>(adler >> 8), static_cast<uint8_t>(adler)});
  std::ofstream file(path, std::ios::binary);
  const auto big = [](uint32_t v) { return std::array<char, 4>{static_cast<char>(v >> 24), static_cast<char>(v >> 16), static_cast<char>(v >> 8), static_cast<char>(v)}; };
  const auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
    file.write(big(static_cast<uint32_t>(data.size())).data(), 4);
    std::vector<uint8_t> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    uint32_t crc = 0xFFFFFFFFu;
    for (const uint8_t byte : body) crc = table[(crc ^ byte) & 0xFFu] ^ (crc >> 8);
    file.write(reinterpret_cast<const char*>(body.data()), static_cast<std::streamsize>(body.size()));
    file.write(big(crc ^ 0xFFFFFFFFu).data(), 4);
  };
  file.write("\x89PNG\r\n\x1a\n", 8);
  std::vector<uint8_t> header(13, 0);
  const auto w = big(width), h = big(height);
  std::memcpy(header.data(), w.data(), 4);
  std::memcpy(header.data() + 4, h.data(), 4);
  header[8] = 8;
  chunk("IHDR", header);
  chunk("IDAT", zlib);
  chunk("IEND", {});
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  const std::filesystem::path tree = argv[1], base = (std::string(argv[2]) == "-") ? std::filesystem::path() : std::filesystem::path(argv[2]),
                              pngs = argv[3];
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr,
                               &context))) {
    return 1;
  }
  std::filesystem::create_directories(pngs);

  if (argc > 4 && std::string(argv[4]) == "--direction") {
    constexpr const char* OWN = "./depth_normal.hlsli";
    constexpr const char* NVIDIA = "../../../test/nvidia_viewnormal.hlsli";
    constexpr const char* PLACE = "AoViewPosition((floor(sample_uv * depth_size) + 0.5f) / depth_size, tan_half_fov);";
    constexpr const char* NVIDIA_PLACE = "AoViewPositionOf(AoPixelUv(int2(floor(sample_uv * depth_size))), "
                                         "gbuffer_channel_4_sampler.Load(int3(floor(sample_uv * depth_size), 0)).x, tan_half_fov);";
    const std::array<std::vector<uint8_t>, 5> forms = {
        Compile(tree, {}, 0, {}, D3DCOMPILE_IEEE_STRICTNESS), Compile(tree, {}, 0, {"bitmask_ssao.hlsli", OWN, NVIDIA}, D3DCOMPILE_IEEE_STRICTNESS),
        Compile(tree, {}, 0, {"depth_normal.hlsli", "(plus <= minus) ? after : before", "(plus <= minus) ? before : after"}, D3DCOMPILE_IEEE_STRICTNESS),
        Compile(tree, {}, 0, {"bitmask_ssao.hlsli", PLACE, NVIDIA_PLACE}, D3DCOMPILE_IEEE_STRICTNESS),
        Compile(tree, {}, 0, {"bitmask_ssao.hlsli", PLACE, "AoViewPosition(sample_uv, tan_half_fov);"}, D3DCOMPILE_IEEE_STRICTNESS)};
    if (std::ranges::any_of(forms, [](const auto& code) { return code.empty(); }) || std::ranges::count(forms, forms[0]) != 1) {
      std::printf("DIRECTION: FAILED (a shader not compiled, or two the same)\n");
      return 1;
    }
    std::array<ComPtr<ID3D11PixelShader>, 5> passes;
    for (size_t form = 0; form < passes.size(); ++form) {
      if (FAILED(device->CreatePixelShader(forms[form].data(), forms[form].size(), nullptr, &passes[form]))) return 1;
    }
    Scene scene = MakeScene(0.f);
    for (float& depth : scene.depth) depth = 1.f - depth;
    Pass pass(scene, true);
    std::array<std::vector<float>, 5> drawn;
    constexpr float SECTOR = 1.f / (32.f * 4.f);  // one sector of one slice
    for (const auto& [scale, size] : {std::pair{1.f, "full size"}, std::pair{4.f / 3.f, "3/4 size"}, std::pair{2.f, "half size"}, std::pair{4.f, "quarter size"}}) {
      for (const int noise : {1, -1}) {
        std::array<uint64_t, 4> apart = {};
        uint64_t bits = 0;
        uint64_t pixels = 0;
        double sum = 0.0;
        for (int frame = 1; frame <= 4; ++frame) {
          for (size_t form = 0; form < passes.size(); ++form) pass.Draw(passes[form].Get(), noise * frame, true, &drawn[form], scale);
          for (UINT y = 0; y < std::lround(H / scale); ++y) {
            for (UINT x = 0; x < std::lround(W / scale); ++x) {
              const size_t at = size_t{y} * W + x;
              ++pixels;
              sum += drawn[0][at];
              bits += (std::memcmp(&drawn[0][at], &drawn[1][at], sizeof(float)) != 0) ? 1 : 0;
              for (size_t other = 0; other < apart.size(); ++other) apart[other] += (std::fabs(drawn[0][at] - drawn[other + 1][at]) <= 0.5f * SECTOR) ? 0 : 1;
            }
          }
        }
        const double mean = sum / static_cast<double>(pixels);
        const bool same = apart[0] * 100000 <= pixels && mean > 0.05 && mean < 0.999;
        const bool caught = apart[1] > 100;
        std::printf("%s, %s noise: %llu of %llu pixels over half a sector from NVIDIA's own text (%llu not the same bits), mean %.4f: %s; CONTROL the side that misses more: %llu: %s\n",
                    size, (noise == 1) ? "the tile's" : "white", static_cast<unsigned long long>(apart[0]),
                    static_cast<unsigned long long>(pixels), static_cast<unsigned long long>(bits), mean, same ? "ok" : "FAIL",
                    static_cast<unsigned long long>(apart[1]), caught ? "ok" : "FAIL");
        const bool near_same = apart[2] == 0;
        const bool near_caught = apart[3] > 100;
        const bool near_judged = scale == 1.f && noise == -1;
        std::printf("  near samples: %llu pixels over half a sector from NVIDIA's lines: %s; CONTROL the sample's own place: %llu: %s\n", static_cast<unsigned long long>(apart[2]),
                    near_same ? "ok" : "FAIL", static_cast<unsigned long long>(apart[3]), near_judged ? (near_caught ? "ok" : "FAIL") : "not judged");
        failures += (same ? 0 : 1) + (caught ? 0 : 1) + (near_same ? 0 : 1) + ((near_judged && !near_caught) ? 1 : 0);
      }
    }
    std::printf(failures == 0 ? "DIRECTION PASSED\n" : "DIRECTION: %d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }

  if (argc > 4 && std::string(argv[4]) == "--radius") {
    const std::string metre = "const float metre = max(SI.units_per_metre, position.z / 100.f);";
    const std::string rest = "\n#else\n  const float metre = SI.units_per_metre;\n#endif\n  const float radius = SI.ssao_radius * metre;";
    const auto shown = [&](const std::string& factor, const std::string& value) {
      return Compile(tree, {}, 0, {"bitmask_ssao.hlsli", metre + rest, factor + rest + "\n  return " + value + ";"}, D3DCOMPILE_IEEE_STRICTNESS);
    };
    const std::string fault = "const float metre = max(SI.units_per_metre, position.z / 50.f);";
    const std::array<std::vector<uint8_t>, 5> forms = {
        shown(metre, "position.z"), shown(metre, "radius"), Compile(tree, {}, 0, {"bitmask_ssao.hlsli", "const float noise = noises.x;", "const float noise = noises.x;\n    return thickness;"}, D3DCOMPILE_IEEE_STRICTNESS),
        shown(fault, "radius"), Compile(tree, {}, 0)};
    std::array<ComPtr<ID3D11PixelShader>, 5> passes;
    for (size_t form = 0; form < passes.size(); ++form) {
      if (forms[form].empty() || FAILED(device->CreatePixelShader(forms[form].data(), forms[form].size(), nullptr, &passes[form]))) {
        std::printf("RADIUS: FAILED (form %zu not compiled)\n", form);
        return 1;
      }
    }
    Scene scene = MakeScene(5.f);
    for (float& depth : scene.depth) depth = 1.f - depth;
    Pass pass(scene, true);
    std::array<std::vector<float>, 5> drawn;
    for (const float units_per_metre : {1.f, 0.04f}) {
      for (size_t form = 0; form < passes.size(); ++form) pass.Draw(passes[form].Get(), 1, false, &drawn[form], 1.f, units_per_metre);
      // The scene's distances are world units: a campaign's 1000 of them are 25 km.
      const float inverse_background_depth = 1.f / (100.f * units_per_metre);
      std::array<uint64_t, 3> apart = {};  // radius, thickness, the planted fault's radius
      uint64_t sky = 0, sky_dark = 0, near_pixels = 0, far_pixels = 0;
      for (size_t at = 0; at < drawn[0].size(); ++at) {
        if (scene.depth[at] == 1.f) {
          ++sky;
          sky_dark += (drawn[4][at] != 1.f) ? 1 : 0;
          continue;
        }
        const float depth = drawn[0][at];
        // [NV: Donut ssao_compute_cs.hlsl:119] radiusWorld = g_Ssao.radiusWorld * max(1.0, pixelViewDepth * g_Ssao.invBackgroundViewDepth);
        const float grown = units_per_metre * std::max(1.f, depth * inverse_background_depth);
        ++((depth * inverse_background_depth > 1.f) ? far_pixels : near_pixels);
        const auto unlike = [](float value, float wanted) { return std::fabs(value - wanted) > 4.f * 1.1920929e-7f * wanted; };
        apart[0] += unlike(drawn[1][at], grown) ? 1 : 0;
        apart[1] += unlike(drawn[2][at], THICKNESS * grown) ? 1 : 0;
        apart[2] += unlike(drawn[3][at], grown) ? 1 : 0;
      }
      const bool ok = apart[0] == 0 && apart[1] == 0 && sky_dark == 0 && sky > 0 && far_pixels > 10000 && near_pixels > ((units_per_metre == 1.f) ? 10000u : 0u);
      const bool caught = apart[2] > 10000;
      std::printf("%.2f units a metre: %llu pixels nearer than 100 m, %llu farther: radius %llu, thickness %llu over 4 steps from Donut's; sky %llu, not at 1 %llu: %s; "
                  "CONTROL 50 m for 100: %llu: %s\n",
                  units_per_metre, static_cast<unsigned long long>(near_pixels), static_cast<unsigned long long>(far_pixels), static_cast<unsigned long long>(apart[0]),
                  static_cast<unsigned long long>(apart[1]), static_cast<unsigned long long>(sky), static_cast<unsigned long long>(sky_dark), ok ? "ok" : "FAIL",
                  static_cast<unsigned long long>(apart[2]), caught ? "ok" : "FAIL");
      failures += (ok ? 0 : 1) + (caught ? 0 : 1);
    }
    std::printf(failures == 0 ? "RADIUS PASSED\n" : "RADIUS: %d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }

  // 1.
  const std::array<std::vector<uint8_t>, VARIANTS> codes = {Compile(tree, {}, 0), Compile(tree, {}, 1), Compile(tree, {}, 2), Compile(tree, {}, 3)};
  if (std::ranges::any_of(codes, [](const auto& code) { return code.empty(); })) return 1;
  std::array<ComPtr<ID3D11PixelShader>, VARIANTS> shaders;
  for (int variant = 0; variant < VARIANTS; ++variant) {
    if (FAILED(device->CreatePixelShader(codes[variant].data(), codes[variant].size(), nullptr, &shaders[variant]))) return 1;
    // The variants' bytes beside the PNGs (the timing harness's input).
    std::ofstream(pngs / ("ao_bitmask_v" + std::to_string(variant) + ".cso"), std::ios::binary)
        .write(reinterpret_cast<const char*>(codes[variant].data()), static_cast<std::streamsize>(codes[variant].size()));
  }
  if (!base.empty()) {
    const auto base_code = Compile(tree, base, 0);
    const bool same = !base_code.empty() && base_code == codes[0];
    std::printf("1 V0 bytes = the base's: %s (%zu bytes; V1 %zu, V2 %zu)\n", same ? "ok" : "FAIL", codes[0].size(), codes[1].size(), codes[2].size());
    failures += same ? 0 : 1;
  }
  // CONTROL: BITMASK_VARIANT reaches the shader (V1-V3's bytes differ from V0's, or V1's gates pass trivially).
  const bool apart = std::all_of(codes.begin() + 1, codes.end(), [&](const auto& code) { return code != codes[0]; });
  std::printf("1 CONTROL V1-V3 bytes differ from V0's: %s\n", apart ? "ok" : "FAIL");
  failures += apart ? 0 : 1;

  // 2.
  const Scene scene = MakeScene(0.f);
  const auto reference = Reference(scene);
  Pass pass(scene);
  // One sector of one slice (Directions 2: 4 slices) moves the result by 1 / 128.
  constexpr float SECTOR = 1.f / (32.f * 4.f);
  const size_t size = size_t{W} * H;
  std::array<std::vector<float>, VARIANTS> drawn;
  std::vector<float> again;
  for (const bool auto_thickness : {false, true}) {
    // Per variant and pixel: the frames' sum, and their |delta| against V0's.
    std::array<std::vector<float>, VARIANTS> sums, deltas;
    std::array<uint64_t, VARIANTS> sector = {}, more = {};
    std::array<int, VARIANTS> equal_frames = {};
    bool deterministic = true;
    for (int variant = 0; variant < VARIANTS; ++variant) {
      sums[variant].assign(size, 0.f);
      deltas[variant].assign(size, 0.f);
    }
    for (int frame = 1; frame <= FRAMES; ++frame) {
      for (int variant = 0; variant < VARIANTS; ++variant) pass.Draw(shaders[variant].Get(), frame, auto_thickness, &drawn[variant]);
      pass.Draw(shaders[0].Get(), frame, auto_thickness, &again);
      deterministic = deterministic && BitEqual(again, drawn[0]);
      for (int variant = 0; variant < VARIANTS; ++variant) {
        equal_frames[variant] += BitEqual(drawn[variant], drawn[0]) ? 1 : 0;
        for (size_t at = 0; at < size; ++at) {
          if (scene.depth[at] <= 0.f) continue;
          const float apart = std::fabs(drawn[variant][at] - drawn[0][at]);
          sums[variant][at] += drawn[variant][at];
          deltas[variant][at] += apart;
          if (apart > 0.5f * SECTOR && apart <= 1.5f * SECTOR) ++sector[variant];
          if (apart > 1.5f * SECTOR) ++more[variant];
        }
      }
    }
    std::printf("2 scene, Auto Thickness %s: CONTROL V0 twice bit-equal: %s\n", auto_thickness ? "on" : "off", deterministic ? "ok" : "FAIL");
    failures += deterministic ? 0 : 1;
    double error0 = 0.0;
    for (int variant = 0; variant < VARIANTS; ++variant) {
      double error = 0.0, mean = 0.0, delta = 0.0;
      uint64_t pixels = 0, references = 0;
      for (UINT y = 0; y < H; ++y) {
        for (UINT x = 0; x < W; ++x) {
          const size_t at = size_t{y} * W + x;
          if (scene.depth[at] <= 0.f) continue;
          const double average = sums[variant][at] / FRAMES;
          mean += average;
          delta += deltas[variant][at] / FRAMES;
          ++pixels;
          if (IsReferencePixel(x, y)) {
            error += std::fabs(average - reference[at]);
            ++references;
          }
        }
      }
      error /= references;
      const double share = static_cast<double>(sector[variant]) / (pixels * FRAMES);
      if (variant == 0) error0 = error;
      // V1 V0's math (every frame bit-equal), V2 the same picture (G15's gate); V3 (a look change) listed with its error
      // over V0's, information only.
      // CONTROL: V3's frames differ from V0's (the counter sees a difference).
      const bool same_picture = delta / pixels < 1e-4 && share <= 1e-4 && more[variant] == 0;
      const bool ok = (variant == 0) || ((variant == 3) ? equal_frames[3] < FRAMES
                                                        : same_picture && (variant != 1 || equal_frames[1] == FRAMES));
      std::printf("  V%d: mean AO %.4f, |error| vs reference %.4f (%.3fx V0's), mean |delta| vs V0 %.2e, pixel frames one sector apart %llu "
                  "(%.4f%%), more %llu, frames bit-equal to V0's %d / %d: %s\n",
                  variant, mean / pixels, error, (variant == 0) ? 1.0 : error / error0, delta / pixels, static_cast<unsigned long long>(sector[variant]),
                  100.0 * share, static_cast<unsigned long long>(more[variant]), equal_frames[variant], FRAMES,
                  (variant == 0)   ? "(V0)"
                  : (variant == 3) ? (ok ? "(information; CONTROL differs: ok)" : "(CONTROL differs: FAIL)")
                                   : (ok ? "ok" : "FAIL"));
      failures += ok ? 0 : 1;
      if (variant == 0) continue;
      // A quarter size: each block's mean AO (V0 | variant) and its largest |delta| x 8.
      constexpr UINT PW = W / PNG_BLOCK, PH = H / PNG_BLOCK;
      std::vector<uint8_t> image(size_t{PW} * 3 * PH, 0);
      for (UINT y = 0; y < PH; ++y) {
        for (UINT x = 0; x < PW; ++x) {
          double average0 = 0.0, average = 0.0, largest = 0.0;
          for (UINT by = 0; by < PNG_BLOCK; ++by) {
            for (UINT bx = 0; bx < PNG_BLOCK; ++bx) {
              const size_t at = size_t{y * PNG_BLOCK + by} * W + x * PNG_BLOCK + bx;
              if (scene.depth[at] <= 0.f) continue;
              average0 += sums[0][at] / FRAMES;
              average += sums[variant][at] / FRAMES;
              largest = std::max<double>(largest, deltas[variant][at] / FRAMES);
            }
          }
          const auto grey = [](double value) { return static_cast<uint8_t>(std::clamp(value, 0.0, 1.0) * 255.0 + 0.5); };
          image[size_t{y} * PW * 3 + x] = grey(average0 / (PNG_BLOCK * PNG_BLOCK));
          image[size_t{y} * PW * 3 + PW + x] = grey(average / (PNG_BLOCK * PNG_BLOCK));
          image[size_t{y} * PW * 3 + 2 * PW + x] = grey(8.0 * largest);
        }
      }
      WritePng(pngs / ("scene_v" + std::to_string(variant) + (auto_thickness ? "_auto" : "") + ".png"), image, PW * 3, PH);
    }
  }

  // 3.
  // G15's flat-ground bar: no more pixel frames under 0.95 than V0 (a false occlusion on open ground), exact counts.
  std::printf("3 flat ground (Auto Thickness on): pitch: per variant mean / lowest / share under 0.95 (frames bit-equal "
              "to V0's; pixel frames under 0.95 against V0's; pixel frames not equal to V0's)\n");
  for (const float pitch : {5.f, 13.6f, 20.f, 30.f, 45.f, 60.f}) {
    const Scene ground = MakeScene(pitch);
    Pass ground_pass(ground);
    std::array<double, VARIANTS> mean = {}, lowest = {1.0, 1.0, 1.0, 1.0}, under = {};
    std::array<uint64_t, VARIANTS> unequal = {};
    std::array<int, VARIANTS> equal_frames = {};
    uint64_t count = 0;
    for (int frame = 1; frame <= FRAMES; ++frame) {
      for (int variant = 0; variant < VARIANTS; ++variant) ground_pass.Draw(shaders[variant].Get(), frame, true, &drawn[variant]);
      for (int variant = 0; variant < VARIANTS; ++variant) {
        equal_frames[variant] += BitEqual(drawn[variant], drawn[0]) ? 1 : 0;
        for (size_t at = 0; at < size; ++at) {
          if (ground.depth[at] <= 0.f) continue;
          const float value = drawn[variant][at];
          mean[variant] += value;
          lowest[variant] = std::min<double>(lowest[variant], value);
          under[variant] += (value < 0.95f) ? 1.0 : 0.0;
          unequal[variant] += (value != drawn[0][at]) ? 1 : 0;
          count += (variant == 0) ? 1 : 0;
        }
      }
    }
    std::printf("  %4.1f:", pitch);
    for (int variant = 0; variant < VARIANTS; ++variant) {
      // V1 every frame bit-equal; V3 listed (a look change: ATN's images).
      const bool ok = variant == 0 || variant == 3
                      || (under[variant] <= under[0] && (variant != 1 || equal_frames[1] == FRAMES));
      failures += ok ? 0 : 1;
      std::printf("  V%d %.4f / %.4f / %.6f (%d; %+lld; %llu)%s", variant, mean[variant] / count, lowest[variant],
                  under[variant] / count, equal_frames[variant], static_cast<long long>(under[variant] - under[0]),
                  static_cast<unsigned long long>(unequal[variant]), ok ? "" : " FAIL");
    }
    std::printf("\n");
  }
  std::printf(failures == 0 ? "GTVBAO VARIANTS ALL PASSED\n" : "GTVBAO VARIANTS: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
