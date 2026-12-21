// R-2405 / R-2420: what Ray Reconstruction gets for Attila's water without its ray-traced reflections. Two parts, on WARP
// (run.ps1 -Warp) or the GPU at 3840 x 2160:
// - The hit distance (ssr_hiz.hpp OnReflectionDraw / OnReflectionDrawn, ssr_rr_hits.cs): the shipped reflection shaders
//   (ssr01, ssr00: this build's) drawn between the add-on's hooks over a planted scene (a sea with waves, five boxes, a
//   sky; the camera, the parameters and the formats of a recorded battle frame), against a double-precision ray from each
//   water pixel along the shader's own direction.
// - The guides (anti_aliasing.hpp Settings::late_guides): the add-on's own frame (Update, the sun light draw over the sea
//   bed's G-buffer, the water written into it, the reflection pass, Apply with a fake helper) at one place.
// Bars (written before the first run, 12-21):
// B1 100 % and DLSS 50 %, the hierarchical march: of the water's finite distances whose ray meets a box, >= 99 % within 2 %
//    + 0.05 m of it; where the ray meets nothing 65504 for >= 99.9 %; of the hits that are on screen, seen there and well
//    inside the march's fades, >= 50 % finite.
// B2 the start's depth bias is taken out: the mean signed error of the hits under 3 m within 0.02 m.
//    B2b the same term alone: every finite distance within 0.009 m + 0.1 % of |start + length x direction - surface| in
//    double, from the march's own length (B2 also holds the march's error: printed apart, 12-21 run 1).
// B3 the game's march: >= 99 % of its finite distances within its own acceptance (1 m) + 2 %; misses as B1; B4 too.
// B4 the half-weight rule at every drawn pixel (the weight from the hit target and the depth, in double).
// B5 the reduced-size pass (ssr00, 0.5): as B1, >= 97 %, against the rays of the 4 texels around the pixel.
//    A texel's centre is on a corner of 4 pixels: which one its point samples read is the device's (ReadPixels asks it).
//    B5b our shader alone: at every pixel the distance of the texel nearest in depth, finite where that has half the
//    weight, its length less the bias (0.009 m + 0.1 %).
// B6 the guides Ray Reconstruction is given: at every water pixel the water's normal, roughness and albedos, at every other
//    pixel the sun light draw's bytes; the same without a reflection pass (Screen Space Reflections off); not written again
//    after RewriteGuides; Ray Reconstruction off: untouched. The request says a hit distance was written.
// B7 the rays' distances stay where the march drew nothing (`keep_rays`), else 65504.
// B8 as before without Ray Reconstruction: no hit target; ssr00 / ssr01 colour outputs bit for bit the base build's in both
//    marches; "off" mode's digests (the denoiser over 4 frames) the base tree's (run.ps1 compares).
// Must-fail arms, each printed as "arm Mx ... fails" and counted a failure when it passes: M1 65504 everywhere (B1), M2 no
// bias term (B2, B2b), M3 no half-weight rule (B4), M4 late_guides off, today's guides (B6), M5 keep_rays ignored (B7), M6 the
// pass's scale ignored (B5, B5b), M7 a colour line changed in ssr01 (B8).
// tests.exe <repo root> <base csos' folder>   |   tests.exe off
#include <windows.h>

#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <format>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_ssr_shared.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/shared.h"
#include "test/tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Water guides test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {

using Microsoft::WRL::ComPtr;
using tw_ssr_test::Must;
namespace aa = twattila::anti_aliasing;
namespace bridge_ns = twattila::dlaa_bridge;
namespace ssr = twattila::ssr_hiz;

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr float SKY_DISTANCE = 65504.f;

int failures = 0;

bool Bar(bool passed, bool must_fail, const std::string& text) {
  if (must_fail) {
    std::printf("%s arm %s\n", passed ? "FAIL (the arm passes)" : "PASS", text.c_str());
    failures += passed ? 1 : 0;
  } else {
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", text.c_str());
    failures += passed ? 0 : 1;
  }
  return passed;
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
mock::Device mock_device;
mock::CommandList commands;

// Double vectors and matrices (row vectors, as the game's mul(v, M)).
using Vec = std::array<double, 3>;
using Matrix = std::array<std::array<double, 4>, 4>;

Vec Add(const Vec& a, const Vec& b, double scale = 1.) { return {a[0] + b[0] * scale, a[1] + b[1] * scale, a[2] + b[2] * scale}; }
double Dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec Normal(const Vec& a) {
  const double length = std::sqrt(Dot(a, a));
  return {a[0] / length, a[1] / length, a[2] / length};
}

Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix product = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) product[row][column] += a[row][k] * b[k][column];
    }
  }
  return product;
}

Matrix Inverse(Matrix a) {
  Matrix b = {};
  for (int i = 0; i < 4; ++i) b[i][i] = 1.;
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(a[row][column]) > std::abs(a[pivot][column])) pivot = row;
    }
    std::swap(a[column], a[pivot]);
    std::swap(b[column], b[pivot]);
    const double scale = 1. / a[column][column];
    for (int k = 0; k < 4; ++k) {
      a[column][k] *= scale;
      b[column][k] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = a[row][column];
      for (int k = 0; k < 4; ++k) {
        a[row][k] -= factor * a[column][k];
        b[row][k] -= factor * b[column][k];
      }
    }
  }
  return b;
}

// The camera: 7 m above the sea, 6 degrees down; the recorded frame's projection (near 1 m, no far plane: depth 1 - 1 / z).
constexpr double SCALE_X = 0.883;
constexpr double SCALE_Y = 1.57;
constexpr Vec EYE = {3., 7., -2.};
const double PITCH = 6. * 3.14159265358979 / 180.;
const Vec RIGHT = {1., 0., 0.};
const Vec FORWARD = {0., -std::sin(PITCH), std::cos(PITCH)};
const Vec UP = {0., std::cos(PITCH), std::sin(PITCH)};

Matrix View() {
  Matrix view = {};
  for (int row = 0; row < 3; ++row) view[row] = {RIGHT[row], UP[row], FORWARD[row], 0.};
  view[3] = {-Dot(EYE, RIGHT), -Dot(EYE, UP), -Dot(EYE, FORWARD), 1.};
  return view;
}
constexpr Matrix PROJECTION = {{{SCALE_X, 0., 0., 0.}, {0., SCALE_Y, 0., 0.}, {0., 0., 1., 1.}, {0., 0., -1., 0.}}};

struct Box {
  Vec low;
  Vec high;
};
// A boat, a hull, a tower, a far hull and the coast.
constexpr std::array<Box, 5> BOXES = {{{{1., 0., 14.}, {3.5, 1.2, 17.}},
                                       {{-24., 0., 30.}, {-6., 5., 34.}},
                                       {{9., 0., 58.}, {14., 13., 62.}},
                                       {{-60., 0., 105.}, {-10., 9., 112.}},
                                       {{-150., 0., 215.}, {260., 28., 240.}}}};

// The nearest box a ray meets (0: none), its distance in `distance`, the axis of its face in `axis`.
bool Trace(const Vec& from, const Vec& direction, double* distance, int* axis) {
  bool met = false;
  for (const Box& box : BOXES) {
    double near_t = -1e30;
    double far_t = 1e30;
    int near_axis = 0;
    for (int k = 0; k < 3; ++k) {
      double a = (box.low[k] - from[k]) / direction[k];
      double b = (box.high[k] - from[k]) / direction[k];
      if (a > b) std::swap(a, b);
      if (a > near_t) {
        near_t = a;
        near_axis = k;
      }
      far_t = std::min(far_t, b);
    }
    if (near_t > far_t || near_t <= 0. || (met && near_t >= *distance)) continue;
    met = true;
    *distance = near_t;
    *axis = near_axis;
  }
  return met;
}

enum Kind : uint8_t { SKY, WATER, SOLID };

uint32_t Pack(double r, double g, double b, double a) {
  const auto byte = [](double value) { return static_cast<uint32_t>(std::clamp(value, 0., 1.) * 255. + 0.5); };
  return byte(r) | (byte(g) << 8) | (byte(b) << 16) | (byte(a) << 24);
}

uint32_t JitterTexel(uint32_t x, uint32_t y) {
  uint32_t h = (x * 73856093u) ^ (y * 19349663u) ^ 83492791u;
  h ^= h >> 13;
  h *= 0x5bd1e995u;
  return h ^ (h >> 15);
}

// The G-buffer in display-size textures, the `width` x `height` view in their top left: with the water, and as the sun
// light draws had it (the sea bed in its place).
struct Scene {
  UINT width = 0;
  UINT height = 0;
  std::vector<uint8_t> kind;
  std::vector<double> view_depth;
  std::vector<uint32_t> normal, colour, material, depth_stencil;
  std::vector<uint32_t> bed_normal, bed_colour, bed_material, bed_depth_stencil;
};

void Parallel(UINT rows, const std::function<void(UINT)>& row) {
  std::atomic<UINT> next = 0;
  std::vector<std::thread> threads;
  for (int index = 0; index < 4; ++index) {
    threads.emplace_back([&] {
      for (UINT y = next++; y < rows; y = next++) row(y);
    });
  }
  for (auto& thread : threads) thread.join();
}

Vec PixelRay(double x, double y, UINT width, UINT height) {
  const double view_x = ((x / width) * 2. - 1.) / SCALE_X;
  const double view_y = (1. - (y / height) * 2.) / SCALE_Y;
  return Add(Add(FORWARD, RIGHT, view_x), UP, view_y);  // view z 1
}

Scene MakeScene(UINT width, UINT height) {
  Scene scene = {.width = width, .height = height};
  scene.kind.resize(size_t{W} * H, SKY);
  scene.view_depth.resize(size_t{W} * H, 0.);
  for (auto* texels : {&scene.normal, &scene.colour, &scene.material, &scene.bed_normal, &scene.bed_colour, &scene.bed_material}) {
    texels->resize(size_t{W} * H, 0u);
  }
  scene.depth_stencil.resize(size_t{W} * H, 0xFFFFFFu);
  scene.bed_depth_stencil.resize(size_t{W} * H, 0xFFFFFFu);
  const auto depth = [](double z) { return static_cast<uint32_t>((1. - 1. / z) * 16777215. + 0.5) | (1u << 24); };
  Parallel(height, [&](UINT y) {
    for (UINT x = 0; x < width; ++x) {
      const size_t at = size_t{y} * W + x;
      const Vec ray = PixelRay(x + 0.5, y + 0.5, width, height);
      double t = 1e30;
      int axis = 0;
      const bool solid = Trace(EYE, ray, &t, &axis);
      const double sea = (ray[1] < 0.) ? (-EYE[1] / ray[1]) : 1e30;
      if (sea < t && sea < 3000.) {
        const Vec point = Add(EYE, ray, sea);
        const Vec wave = Normal({0.02 * std::sin(point[0] * 1.3 + point[2] * 0.4), 1., 0.02 * std::cos(point[2] * 0.9 - point[0] * 0.3)});
        scene.kind[at] = WATER;
        scene.view_depth[at] = sea;
        scene.normal[at] = Pack(wave[0] * 0.5 + 0.5, wave[1] * 0.5 + 0.5, wave[2] * 0.5 + 0.5, 31. / 255.);
        scene.colour[at] = Pack(0., 0., 0., 5. / 255.);
        scene.material[at] = Pack(1., 1., 1., 4. / 255.);
        scene.depth_stencil[at] = depth(sea);
        const Vec bed = Normal({0.35 * std::sin(point[0]), 1., 0.25 * std::cos(point[2])});
        scene.bed_normal[at] = Pack(bed[0] * 0.5 + 0.5, bed[1] * 0.5 + 0.5, bed[2] * 0.5 + 0.5, 3. / 255.);
        scene.bed_colour[at] = Pack(0.7, 0.62, 0.45, 0.);
        scene.bed_material[at] = Pack(1., 1., 1., 1. / 255.);
        scene.bed_depth_stencil[at] = depth(sea * 1.4);
      } else if (solid) {
        Vec normal = {};
        normal[axis] = (ray[axis] > 0.) ? -1. : 1.;
        scene.kind[at] = SOLID;
        scene.view_depth[at] = t;
        scene.normal[at] = Pack(normal[0] * 0.5 + 0.5, normal[1] * 0.5 + 0.5, normal[2] * 0.5 + 0.5, 0.4);
        scene.colour[at] = Pack(0.5, 0.4, 0.3, 0.);
        scene.material[at] = Pack(1., 1., 1., 1. / 255.);
        scene.depth_stencil[at] = depth(t);
        scene.bed_normal[at] = scene.normal[at];
        scene.bed_colour[at] = scene.colour[at];
        scene.bed_material[at] = scene.material[at];
        scene.bed_depth_stencil[at] = scene.depth_stencil[at];
      }
    }
  });
  return scene;
}

ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* texels = nullptr, UINT bytes = 4) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels, .SysMemPitch = width * bytes};
  ComPtr<ID3D11Texture2D> texture;
  Must(device->CreateTexture2D(&desc, (texels != nullptr ? &data : nullptr), texture.GetAddressOf()), "a texture");
  return texture;
}

ComPtr<ID3D11ShaderResourceView> ViewOf(ID3D11Texture2D* texture, DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN) {
  const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> view;
  Must(device->CreateShaderResourceView(texture, (format == DXGI_FORMAT_UNKNOWN ? nullptr : &desc), view.GetAddressOf()), "a view");
  return view;
}

bridge_ns::Texture Storage(DXGI_FORMAT format) {
  bridge_ns::Texture made;
  made.texture = Texture(W, H, format, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
  made.srv = ViewOf(made.texture.Get());
  Must(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, made.uav.GetAddressOf()), "a storage view");
  return made;
}

template <typename T>
std::vector<T> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "a staging texture");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read");
  std::vector<T> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(&texels[size_t{y} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, desc.Width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

template <typename T>
uint64_t Digest(const std::vector<T>& texels) {
  uint64_t digest = 0xcbf29ce484222325ull;
  const auto bytes = std::as_bytes(std::span(texels));
  for (const std::byte byte : bytes) digest = (digest ^ static_cast<uint8_t>(byte)) * 0x100000001b3ull;
  return digest;
}

float Half(uint16_t half) {
  const uint32_t exponent = (half >> 10) & 31u;
  const uint32_t mantissa = half & 1023u;
  const float magnitude = (exponent == 0u) ? std::ldexp(static_cast<float>(mantissa), -24)
                                           : std::ldexp(static_cast<float>(mantissa + 1024u), static_cast<int>(exponent) - 25);
  return (half & 0x8000u) != 0u ? -magnitude : magnitude;
}

ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Must(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "constants");
  return buffer;
}

// The reflection pass's inputs and targets over one scene.
struct Pass {
  const Scene* scene = nullptr;
  float scale = 1.f;  // g_buffers_scale
  std::array<ComPtr<ID3D11Texture2D>, 4> gbuffer;  // channels 1-3, the depth-stencil
  std::array<ComPtr<ID3D11ShaderResourceView>, 10> views;
  ComPtr<ID3D11Buffer> camera, lighting, parameters;
  ComPtr<ID3D11Texture2D> reflection, blur;
  std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
};

Pass MakePass(const Scene& scene, float scale) {
  Pass pass = {.scene = &scene, .scale = scale};
  pass.gbuffer = {Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.normal.data()),
                  Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.colour.data()),
                  Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.material.data()),
                  Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, scene.depth_stencil.data())};
  for (size_t index = 0; index < 3; ++index) pass.views[index] = ViewOf(pass.gbuffer[index].Get());
  pass.views[3] = ViewOf(pass.gbuffer[3].Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  {
    const std::array<float, 4> sky = {0.4f, 0.6f, 0.9f, 1.f};
    const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
    std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {};
    for (auto& face : faces) face = {.pSysMem = sky.data(), .SysMemPitch = 16};
    ComPtr<ID3D11Texture2D> cube;
    Must(device->CreateTexture2D(&desc, faces.data(), cube.GetAddressOf()), "the cube");
    Must(device->CreateShaderResourceView(cube.Get(), nullptr, pass.views[4].GetAddressOf()), "the cube's view");
  }
  const uint32_t white = 0xFFFFFFFFu;
  pass.views[5] = ViewOf(Texture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, &white).Get());
  std::vector<uint32_t> light(256 * 256);
  for (uint32_t index = 0; index < light.size(); ++index) light[index] = JitterTexel(index % 256, index / 256);
  pass.views[6] = ViewOf(Texture(256, 256, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, light.data()).Get());
  pass.views[7] = pass.views[5];
  pass.views[8] = ViewOf(pass.gbuffer[3].Get(), DXGI_FORMAT_X24_TYPELESS_G8_UINT);
  std::vector<uint32_t> jitter(64 * 64);
  for (uint32_t index = 0; index < jitter.size(); ++index) jitter[index] = JitterTexel(index % 64, index / 64);
  pass.views[9] = ViewOf(Texture(64, 64, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, jitter.data()).Get());

  std::array<float, 144> camera = {};
  const auto put = [&camera](size_t at, const Matrix& matrix) {
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) camera[at * 4 + column * 4 + row] = static_cast<float>(matrix[row][column]);
    }
  };
  const Matrix view = View();
  const Matrix view_projection = Multiply(view, PROJECTION);
  for (int k = 0; k < 3; ++k) camera[k] = static_cast<float>(EYE[k]);
  put(1, view);
  put(5, PROJECTION);
  put(9, view_projection);
  put(13, Inverse(view));
  put(17, Inverse(PROJECTION));
  put(21, Inverse(view_projection));
  camera[100] = 1.f;
  camera[101] = 13000.f;
  const auto size = [&camera](size_t at, float width, float height) {
    camera[at] = width;
    camera[at + 1] = height;
    camera[at + 2] = 1.f / width;
    camera[at + 3] = 1.f / height;
  };
  size(108, W, H);
  size(116, static_cast<float>(scene.width), static_cast<float>(scene.height));
  pass.camera = Constants(camera.data(), sizeof(camera));
  std::array<float, 48> lighting = {};
  lighting[2] = -1.f;  // the sun straight down
  lighting[45] = std::bit_cast<float>(1u);
  pass.lighting = Constants(lighting.data(), sizeof(lighting));
  // The recorded frame's b2 (d11 dumps 12-04 / 12-13, the same in all 10 looked at).
  const std::array<float, 24> parameters = {0.f, 1.f, 20.f, 0.f, 0.4f, 1.f, 0.9f, 1.f, 0.1f, 0.996f, 0.99f, 0.f,
                                            2.f, 5.f, 0.06f, 0.f, 0.5f, 0.5f, 28672.f, -28672.f, scale, 0.f, 0.f, 0.f};
  pass.parameters = Constants(parameters.data(), sizeof(parameters));
  const UINT width = static_cast<UINT>(W * scale);
  const UINT height = static_cast<UINT>(H * scale);
  pass.reflection = Texture(width, height, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
  pass.blur = Texture(width, height, DXGI_FORMAT_R8G8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
  Must(device->CreateRenderTargetView(pass.reflection.Get(), nullptr, pass.targets[0].GetAddressOf()), "a target");
  Must(device->CreateRenderTargetView(pass.blur.Get(), nullptr, pass.targets[1].GetAddressOf()), "a target");
  return pass;
}

ComPtr<ID3D11VertexShader> triangle;
std::array<ComPtr<ID3D11SamplerState>, 8> samplers;

void MakeShared() {
  constexpr char SOURCE[] = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }";
  ComPtr<ID3DBlob> code;
  Must(D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, code.GetAddressOf(), nullptr), "the triangle");
  Must(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, triangle.GetAddressOf()), "the triangle");
  for (UINT slot = 0; slot < 8; ++slot) {
    // As recorded: the G-buffer's four by point, the rest linear.
    const bool point = slot >= 2 && slot <= 5;
    const D3D11_SAMPLER_DESC desc = {.Filter = (point ? D3D11_FILTER_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR),
                                     .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxAnisotropy = 1,
                                     .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    Must(device->CreateSamplerState(&desc, samplers[slot].GetAddressOf()), "a sampler");
  }
}

// `traced`: Reflection Rays (1 half: the pixels take turns, by `frame`).
ComPtr<ID3D11Buffer> Settings(bool hierarchical, float traced = 0.f, int frame = 0) {
  ShaderInjectData data = {};
  data.ssr_hierarchical = hierarchical ? 1.f : 0.f;
  data.ssr_quality = 1.f;
  data.ssr_traced = traced;
  data.ssr_frame = static_cast<float>(frame);
  data.effects_share = 1.f;
  data.reflection_occlusion = 1.f;
  std::vector<uint8_t> bytes((sizeof(data) + 15) / 16 * 16);
  std::memcpy(bytes.data(), &data, sizeof(data));
  return Constants(bytes.data(), static_cast<UINT>(bytes.size()));
}

// The game's reflection draw (`before` and `after`: the hooks), its state left bound for them.
void DrawPass(const Pass& pass, ID3D11PixelShader* shader, ID3D11Buffer* settings, const std::function<void()>& before,
              const std::function<void()>& after) {
  constexpr std::array<float, 4> ZERO = {};
  for (const auto& target : pass.targets) context->ClearRenderTargetView(target.Get(), ZERO.data());
  const std::array<ID3D11RenderTargetView*, 2> targets = {pass.targets[0].Get(), pass.targets[1].Get()};
  context->OMSetRenderTargets(2, targets.data(), nullptr);
  const D3D11_VIEWPORT viewport = {.Width = pass.scene->width * pass.scale, .Height = pass.scene->height * pass.scale, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(triangle.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  std::array<ID3D11ShaderResourceView*, 10> views = {};
  for (size_t index = 0; index < views.size(); ++index) views[index] = pass.views[index].Get();
  context->PSSetShaderResources(0, 10, views.data());
  const std::array<ID3D11Buffer*, 3> buffers = {pass.camera.Get(), pass.lighting.Get(), pass.parameters.Get()};
  context->PSSetConstantBuffers(0, 3, buffers.data());
  context->PSSetConstantBuffers(13, 1, &settings);
  std::array<ID3D11SamplerState*, 8> states = {};
  for (size_t slot = 0; slot < states.size(); ++slot) states[slot] = samplers[slot].Get();
  context->PSSetSamplers(0, 8, states.data());
  before();
  context->Draw(3, 0);
  after();
  constexpr std::array<ID3D11ShaderResourceView*, 10> NONE = {};
  context->PSSetShaderResources(0, 10, NONE.data());
  context->OMSetRenderTargets(0, nullptr, nullptr);
}

ComPtr<ID3D11PixelShader> PixelShader(const void* code, size_t bytes) {
  ComPtr<ID3D11PixelShader> shader;
  Must(device->CreatePixelShader(code, bytes, nullptr, shader.GetAddressOf()), "a pixel shader");
  return shader;
}

// Denoiser frames through the hooks both trees have ("off" mode; half the rays, so each frame leans on the last one's
// history): one line of digests a frame.
void OffDigests() {
  const Scene scene = MakeScene(W / 2, H / 2);
  const Pass pass = MakePass(scene, 1.f);
  const auto shader = PixelShader(__0x47D75349.data(), __0x47D75349.size());
  for (const bool hierarchical : {true, false}) {
    for (int frame = 0; frame < 4; ++frame) {
      const auto settings = Settings(hierarchical, 1.f, frame);
      ssr::Update(hierarchical, true, 1);
      DrawPass(pass, shader.Get(), settings.Get(), [] { ssr::OnReflectionDraw(&commands); }, [] { ssr::OnReflectionDrawn(&commands); });
      std::printf("OFF march %d frame %d: %016llx %016llx\n", hierarchical ? 1 : 0, frame, Digest(Read<uint32_t>(pass.reflection.Get())),
                  Digest(Read<uint16_t>(pass.blur.Get())));
    }
  }
}

#ifndef TW_WATER_GUIDES_BASE

// Attila's shared hunks (rt_scene, anti_aliasing, ssr00 / ssr01) are in this tree.
template <typename T>
constexpr bool HAS_LATE_GUIDES = requires(T settings) { settings.late_guides; };

template <typename T>
void SetLateGuides(T* settings, bool on) {
  if constexpr (HAS_LATE_GUIDES<T>) {
    settings->late_guides = on;
  }
}

std::string repo_root;

std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    std::printf("FAIL setup: %s is missing\n", path.string().c_str());
    std::exit(1);
  }
  return {std::istreambuf_iterator<char>(file), {}};
}

// A shader of twattila's from its source, `old_text` (there once) replaced: a must-fail arm.
std::vector<uint8_t> Mutant(const char* name, const char* target, const std::string& old_text, const std::string& new_text) {
  const std::filesystem::path path = std::filesystem::path(repo_root) / "src/games/twattila" / name;
  const std::vector<uint8_t> bytes = ReadFile(path);
  std::string text(bytes.begin(), bytes.end());
  const size_t at = text.find(old_text);
  if (at == std::string::npos || text.find(old_text, at + 1) != std::string::npos) {
    std::printf("FAIL setup: \"%s\" is not in %s once\n", old_text.c_str(), name);
    std::exit(1);
  }
  text.replace(at, old_text.size(), new_text);
  tw_ssr_test::RelativeInclude includes(path.parent_path());
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const HRESULT compiled = D3DCompile(text.data(), text.size(), name, nullptr, &includes, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                      code.GetAddressOf(), errors.GetAddressOf());
  if (FAILED(compiled) && errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
  Must(compiled, "a mutant");
  const auto* begin = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {begin, begin + code->GetBufferSize()};
}

struct Hits {
  std::vector<uint16_t> distance;
  std::vector<uint32_t> hit;  // the hit target: length and confidence, FP16
  UINT hit_width = 0;
};

// One reflection pass's hit distance; `code`: ssr_rr_hits.cs (or an arm of it). The target holds `before` first.
Hits HitDistance(const Pass& pass, ID3D11PixelShader* shader, bool hierarchical, std::span<const uint8_t> code, bool keep_rays, float before) {
  static const bridge_ns::Texture target = Storage(DXGI_FORMAT_R16_FLOAT);
  const std::array<float, 4> fill = {before, before, before, before};
  context->ClearUnorderedAccessViewFloat(target.uav.Get(), fill.data());
  ssr::hit_distance_shader = code;
  {
    const std::unique_lock lock(ssr::internal::runtime.mutex);
    ssr::internal::runtime.objects = {};
  }
  ssr::Update(hierarchical, false, 0);
  const auto settings = Settings(hierarchical);
  bool written = false;
  DrawPass(pass, shader, settings.Get(), [] { ssr::OnReflectionDraw(&commands, ssr::internal::DEPTH_SLOT, true, true); },
           [&] { written = ssr::OnReflectionDrawn(&commands, target.uav.Get(), keep_rays); });
  if (!written) {
    std::printf("FAIL setup: no hit distance was written\n");
    std::exit(1);
  }
  Hits hits = {.distance = Read<uint16_t>(target.texture.Get())};
  ComPtr<ID3D11Resource> resource;
  ssr::internal::runtime.objects.hit_srv->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  Must(resource.As(&texture), "the hit target");
  hits.hit = Read<uint32_t>(texture.Get());
  hits.hit_width = ssr::internal::runtime.objects.hit_width;
  return hits;
}

// What the pass reads at each of its texels, by ssr00's own arithmetic on this device: the full-size pixel of its point
// samples and its jitter texel.
struct TexelRead {
  float x = 0.f, y = 0.f, jitter_x = 0.f, jitter_y = 0.f;
};

std::vector<TexelRead> ReadPixels(const Pass& pass, UINT* row_texels) {
  constexpr char SOURCE[] = R"(
cbuffer camera : register(b0) { float4 g_screen_size : packoffset(c27); float g_vpos_texel_offset : packoffset(c28); }
cbuffer parameters : register(b2) { float g_buffers_scale : packoffset(c5); }
SamplerState s_point : register(s2);
Texture2D<float2> t_numbers : register(t0);
float4 main(float4 v0 : SV_Position) : SV_Target0 {
  float2 at = g_vpos_texel_offset + v0.xy;
  float2 uv = g_screen_size.zw * at;
  uv = uv / g_buffers_scale;
  float2 j = g_screen_size.xy * uv;
  j = float2(0.015625,0.015625) * j;
  j = frac(abs(j));
  j = float2(64,64) * j;
  return float4(t_numbers.SampleLevel(s_point, uv, 0), (int2)j);
})";
  ComPtr<ID3DBlob> code;
  Must(D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), nullptr), "the probe");
  const auto shader = PixelShader(code->GetBufferPointer(), code->GetBufferSize());
  std::vector<std::array<float, 2>> numbers(size_t{W} * H);
  for (UINT y = 0; y < H; ++y) {
    for (UINT x = 0; x < W; ++x) numbers[size_t{y} * W + x] = {static_cast<float>(x), static_cast<float>(y)};
  }
  const auto view = ViewOf(Texture(W, H, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_SHADER_RESOURCE, numbers.data(), 8).Get());
  D3D11_TEXTURE2D_DESC desc = {};
  pass.reflection->GetDesc(&desc);
  *row_texels = desc.Width;
  const auto target = Texture(desc.Width, desc.Height, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> rtv;
  Must(device->CreateRenderTargetView(target.Get(), nullptr, rtv.GetAddressOf()), "the probe's target");
  const auto settings = Settings(true);
  DrawPass(pass, shader.Get(), settings.Get(), [&] {
    context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
    context->PSSetShaderResources(0, 1, view.GetAddressOf()); }, [] {});
  return Read<TexelRead>(target.Get());
}

struct Judged {
  size_t water = 0, down = 0, finite = 0, finite_true = 0, right = 0, misses = 0, misses_far = 0, seen = 0, seen_finite = 0, near_hits = 0;
  size_t term_wrong = 0;     // B2b
  double term_worst = 0.;    // metres over its tolerance
  double near_error = 0.;    // B2: the distance's
  double march_error = 0.;   // the march's own part of it
  std::vector<float> errors;  // |distance - truth| / truth of finite_true
};

// The ray of the pass at one of its texels (`x`, `y`: the full-size pixel its surface is read at, `at_x`, `at_y` where on
// the view it stands): the surface, the direction with the shader's jitter; false: down into the sea, or no water.
bool PassRay(const Scene& scene, UINT x, UINT y, double at_x, double at_y, uint32_t jitter, Vec* point, Vec* direction) {
  const size_t at = size_t{y} * W + x;
  if (scene.kind[at] != WATER) return false;
  *point = Add(EYE, PixelRay(at_x, at_y, scene.width, scene.height), scene.view_depth[at]);
  const uint32_t packed = scene.normal[at];
  const Vec normal = Normal({(packed & 255u) / 255. * 2. - 1., ((packed >> 8) & 255u) / 255. * 2. - 1., ((packed >> 16) & 255u) / 255. * 2. - 1.});
  const Vec incoming = Normal(Add(*point, EYE, -1.));
  const Vec noise = {(jitter & 255u) / 255. * 2. - 1., ((jitter >> 8) & 255u) / 255. * 2. - 1., ((jitter >> 16) & 255u) / 255. * 2. - 1.};
  *direction = Normal(Add(Add(incoming, normal, -2. * Dot(incoming, normal)), noise, (1. - 31. / 255.) * 0.05));
  return (*direction)[1] > 0.002;
}

// Every water pixel's distance against its own ray (the reduced-size pass: the rays of the 4 texels around it, right by
// one of them, a miss where none meets anything). `slack`: the allowed metres beside 2 %.
Judged Judge(const Pass& pass, const Hits& hits, double slack) {
  const Scene& scene = *pass.scene;
  const bool reduced = pass.scale != 1.f;
  const int texels_x = static_cast<int>(std::ceil(scene.width * pass.scale));
  const int texels_y = static_cast<int>(std::ceil(scene.height * pass.scale));
  UINT row_texels = 0;
  const std::vector<TexelRead> reads = reduced ? ReadPixels(pass, &row_texels) : std::vector<TexelRead>();
  if (reduced) {
    std::array<size_t, 3> odd = {};
    for (int y = 0; y < texels_y; ++y) {
      for (int x = 0; x < texels_x; ++x) {
        const TexelRead& read = reads[size_t(y) * row_texels + x];
        odd[0] += static_cast<int>(read.x) == 2 * x + 1 ? 1 : 0;
        odd[1] += static_cast<int>(read.y) == 2 * y + 1 ? 1 : 0;
        odd[2] += static_cast<int>(read.jitter_x) == static_cast<int>(read.x) % 64 && static_cast<int>(read.jitter_y) == static_cast<int>(read.y) % 64 ? 1 : 0;
      }
    }
    const double all = static_cast<double>(texels_x) * texels_y / 100.;
    std::printf("  the pass reads pixel 2t + 1 across at %.2f %%, down at %.2f %% of its texels; the jitter of the same pixel at %.2f %%\n", odd[0] / all, odd[1] / all,
                odd[2] / all);
  }
  std::vector<Judged> rows(scene.height);
  Parallel(scene.height, [&](UINT y) {
    Judged& row = rows[y];
    for (UINT x = 0; x < scene.width; ++x) {
      const size_t at = size_t{y} * W + x;
      if (scene.kind[at] != WATER) continue;
      ++row.water;
      Vec point = {};
      Vec direction = {};
      // Down into the sea: the ray has no start above the surface.
      if (!PassRay(scene, x, y, x + 0.5, y + 0.5, JitterTexel(x % 64, y % 64), &point, &direction)) {
        ++row.down;
        continue;
      }
      const float distance = Half(hits.distance[at]);
      const bool finite = distance != SKY_DISTANCE;
      row.finite += finite ? 1 : 0;
      double truth = 0.;
      int axis = 0;
      bool met = false;
      if (reduced) {
        const int first_x = static_cast<int>(std::floor((x + 0.5) * pass.scale - 0.5));
        const int first_y = static_cast<int>(std::floor((y + 0.5) * pass.scale - 0.5));
        double best = 1e30;
        for (int index = 0; index < 4; ++index) {
          const int texel_x = std::clamp(first_x + (index & 1), 0, texels_x - 1);
          const int texel_y = std::clamp(first_y + (index >> 1), 0, texels_y - 1);
          const TexelRead& read = reads[size_t(texel_y) * row_texels + texel_x];
          Vec from = {};
          Vec along = {};
          double one = 0.;
          if (!PassRay(scene, static_cast<UINT>(read.x), static_cast<UINT>(read.y), (texel_x + 0.5) / pass.scale, (texel_y + 0.5) / pass.scale,
                       JitterTexel(static_cast<uint32_t>(read.jitter_x), static_cast<uint32_t>(read.jitter_y)), &from, &along)
              || !Trace(from, along, &one, &axis)) {
            continue;
          }
          met = true;
          if (std::abs(distance - one) < best) {
            best = std::abs(distance - one);
            truth = one;
          }
        }
      } else {
        met = Trace(point, direction, &truth, &axis);
        if (finite) {
          // The march's own length, back on the surface in double.
          const uint32_t texel = hits.hit[size_t{y} * hits.hit_width + x];
          const double depth = (scene.depth_stencil[at] & 0xFFFFFFu) / 16777215.;
          const Vec found = Add(Add(Add(point, FORWARD, -0.1 * depth), direction, Half(static_cast<uint16_t>(texel))), point, -1.);
          const double expected = std::sqrt(Dot(found, found));
          const double over = std::abs(distance - expected) - 0.009 - expected * 0.001;
          row.term_wrong += over > 0. ? 1 : 0;
          row.term_worst = std::max(row.term_worst, over);
          if (met && truth < 3.) row.march_error += expected - truth;
        }
      }
      if (!met) {
        ++row.misses;
        row.misses_far += finite ? 0 : 1;
        continue;
      }
      if (finite) {
        ++row.finite_true;
        const double error = distance - truth;
        row.right += std::abs(error) <= truth * 0.02 + slack ? 1 : 0;
        row.errors.push_back(static_cast<float>(std::abs(error) / truth));
        if (truth < 3.) {
          ++row.near_hits;
          row.near_error += error;
        }
      }
      // Seen on screen, well inside the fades (10 % from the borders; the depth fade's half at 142 m): its own ray's.
      if (reduced && !Trace(point, direction, &truth, &axis)) continue;
      const Vec from_eye = Add(Add(point, direction, truth), EYE, -1.);
      const double z = Dot(from_eye, FORWARD);
      if (z <= 1. || scene.view_depth[at] > 110.) continue;
      const double u = Dot(from_eye, RIGHT) * SCALE_X / z * 0.5 + 0.5;
      const double v = 0.5 - Dot(from_eye, UP) * SCALE_Y / z * 0.5;
      if (u < 0.1 || u > 0.9 || v < 0.1 || v > 0.9) continue;
      const size_t hit_at = static_cast<size_t>(v * scene.height) * W + static_cast<size_t>(u * scene.width);
      if (std::abs(scene.view_depth[hit_at] - z) > z * 0.01 + 0.1) continue;
      ++row.seen;
      row.seen_finite += finite ? 1 : 0;
    }
  });
  Judged all;
  for (const Judged& row : rows) {
    for (const auto field : {&Judged::water, &Judged::down, &Judged::finite, &Judged::finite_true, &Judged::right, &Judged::misses, &Judged::misses_far,
                             &Judged::seen, &Judged::seen_finite, &Judged::near_hits, &Judged::term_wrong}) {
      all.*field += row.*field;
    }
    all.term_worst = std::max(all.term_worst, row.term_worst);
    all.near_error += row.near_error;
    all.march_error += row.march_error;
    all.errors.insert(all.errors.end(), row.errors.begin(), row.errors.end());
  }
  return all;
}

double Share(size_t part, size_t whole) { return whole == 0 ? 0. : 100. * static_cast<double>(part) / static_cast<double>(whole); }

// B1 / B3 / B5's bars: the finite distances right for `right_bar` %, the misses 65504, the seen hits found.
void JudgeBars(const char* bar, const std::string& name, const Judged& j, double right_bar, double found_bar, bool must_fail) {
  std::vector<float> errors = j.errors;
  std::ranges::sort(errors);
  const auto at = [&](double p) { return errors.empty() ? 0.f : 100.f * errors[static_cast<size_t>(p * (errors.size() - 1))]; };
  std::printf("  %s %s: water %zu, rays into the sea %zu, finite %zu (a true hit %zu), errors %% p50 / 90 / 99 %.3f / %.3f / %.3f, seen hits %zu\n",
              bar, name.c_str(), j.water, j.down, j.finite, j.finite_true, at(.5), at(.9), at(.99), j.seen);
  const double right = Share(j.right, j.finite_true);
  const double far_share = Share(j.misses_far, j.misses);
  const double found = Share(j.seen_finite, j.seen);
  const bool passed = j.finite_true > 10000 && j.seen > 10000 && right >= right_bar && far_share >= 99.9 && found >= found_bar;
  Bar(passed, must_fail,
      std::format("{} {}: right {:.3f} % (bar {}), misses 65504 {:.3f} % (bar 99.9), seen hits given {:.2f} % (bar {})", bar, name, right, right_bar,
                  far_share, found, found_bar));
}

// B4: the rule at every pixel of a full-size pass, from the hit target and the depth buffer.
size_t RuleBreaks(const Pass& pass, const Hits& hits, size_t* finite, size_t* faded) {
  const Scene& scene = *pass.scene;
  size_t breaks = 0;
  for (UINT y = 0; y < scene.height; ++y) {
    for (UINT x = 0; x < scene.width; ++x) {
      const size_t at = size_t{y} * W + x;
      const double confidence = Half(static_cast<uint16_t>(hits.hit[size_t{y} * hits.hit_width + x] >> 16));
      const float distance = Half(hits.distance[at]);
      if (confidence < -1.5) {
        breaks += distance == SKY_DISTANCE ? 0 : 1;
        continue;
      }
      const double depth = (scene.depth_stencil[at] & 0xFFFFFFu) / 16777215.;
      const double fade = std::clamp((0.99 - depth) / (0.99 - 0.996), 0., 1.);
      const double weight = std::min(confidence, 1. - fade);
      if (std::abs(weight - 0.5) < 1e-3) continue;
      const bool is_finite = distance != SKY_DISTANCE;
      *finite += is_finite ? 1 : 0;
      *faded += (confidence > 0.5 && weight < 0.5) ? 1 : 0;
      breaks += is_finite == (weight > 0.5) ? 0 : 1;
    }
  }
  return breaks;
}

// B5b: the reduced-size pass's output against the distances, every water pixel.
size_t ReducedBreaks(const Pass& pass, const Hits& hits, size_t* finite) {
  const Scene& scene = *pass.scene;
  const int texels_x = static_cast<int>(std::ceil(scene.width * pass.scale));
  const int texels_y = static_cast<int>(std::ceil(scene.height * pass.scale));
  const auto depth_at = [&](size_t at) { return (scene.depth_stencil[at] & 0xFFFFFFu) / 16777215.; };
  std::atomic<size_t> breaks = 0;
  std::atomic<size_t> given = 0;
  Parallel(scene.height, [&](UINT y) {
    for (UINT x = 0; x < scene.width; ++x) {
      const size_t at = size_t{y} * W + x;
      if (scene.kind[at] != WATER) continue;
      const double z = 1. / (1. - depth_at(at));
      const int first_x = static_cast<int>(std::floor((x + 0.5) * pass.scale - 0.5));
      const int first_y = static_cast<int>(std::floor((y + 0.5) * pass.scale - 0.5));
      std::array<double, 4> apart = {1e30, 1e30, 1e30, 1e30};
      std::array<uint32_t, 4> texels = {};
      for (int index = 0; index < 4; ++index) {
        const int texel_x = std::clamp(first_x + (index & 1), 0, texels_x - 1);
        const int texel_y = std::clamp(first_y + (index >> 1), 0, texels_y - 1);
        texels[index] = hits.hit[size_t(texel_y) * hits.hit_width + texel_x];
        if (Half(static_cast<uint16_t>(texels[index] >> 16)) <= -1.5f) continue;
        const size_t texel_at = static_cast<size_t>((texel_y + 0.5) / pass.scale) * W + static_cast<size_t>((texel_x + 0.5) / pass.scale);
        apart[index] = std::abs(1. / (1. - depth_at(texel_at)) - z);
      }
      const double nearest = *std::ranges::min_element(apart);
      const float distance = Half(hits.distance[at]);
      const bool is_finite = distance != SKY_DISTANCE;
      given += is_finite ? 1 : 0;
      bool right = nearest == 1e30 && !is_finite;
      Vec point = {};
      Vec direction = {};
      PassRay(scene, x, y, x + 0.5, y + 0.5, JitterTexel(x % 64, y % 64), &point, &direction);
      for (int index = 0; index < 4 && !right; ++index) {
        if (apart[index] == 1e30 || apart[index] > nearest + z * 0.001) continue;
        const double fade = std::clamp((0.99 - depth_at(at)) / (0.99 - 0.996), 0., 1.);
        const double weight = std::min<double>(Half(static_cast<uint16_t>(texels[index] >> 16)), 1. - fade);
        const Vec found = Add(Add({}, FORWARD, -0.1 * depth_at(at)), direction, Half(static_cast<uint16_t>(texels[index])));
        const double expected = std::sqrt(Dot(found, found));
        const bool on_edge = std::abs(weight - 0.5) < 1e-3;
        right = is_finite ? ((weight > 0.5 || on_edge) && std::abs(distance - expected) <= 0.009 + expected * 0.001) : (weight < 0.5 || on_edge);
      }
      breaks += right ? 0 : 1;
    }
  });
  *finite = given;
  return breaks;
}

void HitDistanceTests(const std::string& base_folder) {
  const auto ssr01 = PixelShader(__0x47D75349.data(), __0x47D75349.size());
  const auto ssr00 = PixelShader(__0x66006BEA.data(), __0x66006BEA.size());
  const std::span<const uint8_t> real(__ssr_rr_hits.data(), __ssr_rr_hits.size());
  const std::vector<uint8_t> no_bias = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "= depth * g_depth_bias_intensity;", "= 0.f;");
  const std::vector<uint8_t> no_rule = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "< 0.5f)\r\n", "<= 0.f)\r\n");
  const std::vector<uint8_t> no_keep = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "if (g_keep_rays == 0u) ", "");
  const std::vector<uint8_t> no_scale = Mutant("ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", "if (g_buffers_scale == 1.f)", "if (g_buffers_scale > 0.f)");
  const bool game_hits = HAS_LATE_GUIDES<aa::Settings>;

  for (const UINT divide : {1u, 2u}) {
    const Scene scene = MakeScene(W / divide, H / divide);
    const Pass pass = MakePass(scene, 1.f);
    const std::string name = divide == 1 ? "100 %" : "DLSS 50 %";
    {
      const Hits hits = HitDistance(pass, ssr01.Get(), true, real, false, 7.f);
      const Judged judged = Judge(pass, hits, 0.05);
      JudgeBars("B1", name, judged, 99., 50., false);
      const double near_hits = static_cast<double>(std::max<size_t>(judged.near_hits, 1));
      std::printf("  B2 %s: mean error of %zu hits under 3 m %+.4f m (written bar 0.02), the march's own %+.4f m\n", name.c_str(), judged.near_hits,
                  judged.near_error / near_hits, judged.march_error / near_hits);
      Bar(judged.near_hits > 1000 && judged.term_wrong == 0, false,
          std::format("B2b {}: {} of {} distances off the march's own length less the bias (worst {:.4f} m over)", name, judged.term_wrong, judged.finite,
                      judged.term_worst));
      size_t finite = 0;
      size_t faded = 0;
      const size_t breaks = RuleBreaks(pass, hits, &finite, &faded);
      Bar(breaks == 0 && finite > 10000 && faded > 1000, false,
          std::format("B4 {}: {} pixels break the half-weight rule (finite {}, hits faded under half {})", name, breaks, finite, faded));
      if (divide == 1) {
        Hits today = hits;
        std::ranges::fill(today.distance, uint16_t{0x7BFF});
        JudgeBars("M1", "65504 everywhere (B1)", Judge(pass, today, 0.05), 99., 50., true);
      }
    }
    {
      const Judged judged = Judge(pass, HitDistance(pass, ssr01.Get(), true, no_bias, false, 7.f), 0.05);
      Bar(judged.near_hits > 1000 && judged.term_wrong == 0, true,
          std::format("M2 no bias term (B2b) {}: {} of {} off, mean error under 3 m {:+.4f} m", name, judged.term_wrong, judged.finite,
                      judged.near_error / static_cast<double>(std::max<size_t>(judged.near_hits, 1))));
      size_t finite = 0;
      size_t faded = 0;
      const size_t breaks = RuleBreaks(pass, HitDistance(pass, ssr01.Get(), true, no_rule, false, 7.f), &finite, &faded);
      Bar(breaks == 0, true, std::format("M3 no half-weight rule (B4) {}: {} pixels break it", name, breaks));
    }
    if (game_hits) {
      const Hits hits = HitDistance(pass, ssr01.Get(), false, real, false, 7.f);
      JudgeBars("B3", name + ", the game's march", Judge(pass, hits, 1.), 99., 0., false);
      size_t finite = 0;
      size_t faded = 0;
      const size_t breaks = RuleBreaks(pass, hits, &finite, &faded);
      Bar(breaks == 0 && finite > 10000, false, std::format("B4 {}, the game's march: {} pixels break the half-weight rule (finite {})", name, breaks, finite));
    } else {
      std::printf("SKIPPED B3: this tree has no hit output in the game's march (the held hunks)\n");
    }
    // B7: the sky (stencil 0) is not drawn.
    for (const bool mutant : {false, true}) {
      const Hits kept = HitDistance(pass, ssr01.Get(), true, mutant ? std::span<const uint8_t>(no_keep) : real, true, 7.f);
      const Hits filled = HitDistance(pass, ssr01.Get(), true, mutant ? std::span<const uint8_t>(no_keep) : real, false, 7.f);
      size_t not_drawn = 0;
      size_t wrong = 0;
      for (UINT y = 0; y < scene.height; ++y) {
        for (UINT x = 0; x < scene.width; ++x) {
          const size_t at = size_t{y} * W + x;
          if (scene.kind[at] == SKY) {
            ++not_drawn;
            wrong += (Half(kept.distance[at]) == 7.f && Half(filled.distance[at]) == SKY_DISTANCE) ? 0 : 1;
          } else {
            wrong += kept.distance[at] == filled.distance[at] ? 0 : 1;
          }
        }
      }
      Bar(wrong == 0 && not_drawn > 10000, mutant,
          std::format("{} {}: {} pixels wrong ({} not drawn)", mutant ? "M5 keep_rays ignored (B7)" : "B7 the rays' distances kept", name, wrong, not_drawn));
    }
    // B5: the reduced-size pass.
    const Pass reduced = MakePass(scene, 0.5f);
    for (const bool mutant : {false, true}) {
      const Hits hits = HitDistance(reduced, ssr00.Get(), true, mutant ? std::span<const uint8_t>(no_scale) : real, false, 7.f);
      JudgeBars(mutant ? "M6" : "B5", name + (mutant ? ", the scale ignored (B5)" : ", the pass at half size"), Judge(reduced, hits, 0.05), 97., 0., mutant);
      size_t finite = 0;
      const size_t breaks = ReducedBreaks(reduced, hits, &finite);
      Bar(breaks == 0 && finite > 10000, mutant,
          std::format("{} {}: {} pixels off the pass's own texel nearest in depth (finite {})", mutant ? "M6 the scale ignored (B5b)" : "B5b", name, breaks, finite));
    }

    // B8: the colour outputs, no hit target.
    if (divide == 2) {
      const auto base01 = ReadFile(std::filesystem::path(base_folder) / "0x47D75349.cso");
      const auto base00 = ReadFile(std::filesystem::path(base_folder) / "0x66006BEA.cso");
      const auto draw = [&](const Pass& drawn, ID3D11PixelShader* shader, bool hierarchical) {
        ssr::Update(hierarchical, false, 0);
        const auto settings = Settings(hierarchical);
        bool third = false;
        DrawPass(drawn, shader, settings.Get(), [&] {
          ssr::OnReflectionDraw(&commands);
          std::array<ID3D11RenderTargetView*, 3> bound = {};
          context->OMGetRenderTargets(3, bound.data(), nullptr);
          third = bound[2] != nullptr;
          for (auto* view : bound) {
            if (view != nullptr) view->Release();
          } }, [&] { third = ssr::OnReflectionDrawn(&commands) || third; });
        return std::tuple{Digest(Read<uint32_t>(drawn.reflection.Get())), Digest(Read<uint16_t>(drawn.blur.Get())), third};
      };
      const auto mutant_code = Mutant("shaders/ssr01_0x47D75349.ps_5_0.hlsl", "ps_5_0", "r10.yzw = r10.zzz * r12.xyz + r11.xyz;",
                                      "r10.yzw = r10.zzz * r12.xyz + r11.xyz * 1.01f;");
      const auto mutant = PixelShader(mutant_code.data(), mutant_code.size());
      for (const bool hierarchical : {true, false}) {
        const auto ours01 = draw(pass, ssr01.Get(), hierarchical);
        const auto ours00 = draw(reduced, ssr00.Get(), hierarchical);
        Bar(ours01 == draw(pass, PixelShader(base01.data(), base01.size()).Get(), hierarchical)
                && ours00 == draw(reduced, PixelShader(base00.data(), base00.size()).Get(), hierarchical) && !std::get<2>(ours01) && !std::get<2>(ours00),
            false, std::format("B8 ssr01 and ssr00, {} march: the base build's bits, no third target", hierarchical ? "the hierarchical" : "the game's"));
        if (!hierarchical) Bar(ours01 == draw(pass, mutant.Get(), hierarchical), true, "M7 a colour line of ssr01 changed (B8)");
      }
    }
  }
}

// The add-on's frame -----------------------------------------------------------------------------------------------------

template <typename AaSettings>
void GuidesTests() {
  if constexpr (!HAS_LATE_GUIDES<AaSettings>) {
    std::printf("SKIPPED B6: this tree has no Settings::late_guides (the held hunks)\n");
  } else {
    const Scene scene = MakeScene(W, H);
    Pass pass = MakePass(scene, 1.f);
    const auto ssr01 = PixelShader(__0x47D75349.data(), __0x47D75349.size());
    ssr::hit_distance_shader = __ssr_rr_hits;

    // The frame's G-buffer: the bed's copied in before the sun light draw, the water's after it.
    constexpr UINT COLOUR = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    std::array<ComPtr<ID3D11Texture2D>, 4> gbuffer;
    for (size_t index = 0; index < 3; ++index) gbuffer[index] = Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, COLOUR);
    gbuffer[3] = Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE);
    const std::array<ComPtr<ID3D11Texture2D>, 4> water = pass.gbuffer;
    const std::array<ComPtr<ID3D11Texture2D>, 4> bed = {
        Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.bed_normal.data()),
        Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.bed_colour.data()),
        Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, scene.bed_material.data()),
        Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, scene.bed_depth_stencil.data())};
    const auto fill = [&](const std::array<ComPtr<ID3D11Texture2D>, 4>& from) {
      for (size_t index = 0; index < 4; ++index) context->CopyResource(gbuffer[index].Get(), from[index].Get());
    };
    for (size_t index = 0; index < 3; ++index) pass.views[index] = ViewOf(gbuffer[index].Get());
    pass.views[3] = ViewOf(gbuffer[3].Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
    pass.views[8] = ViewOf(gbuffer[3].Get(), DXGI_FORMAT_X24_TYPELESS_G8_UINT);
    const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
                                                    .Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL};
    ComPtr<ID3D11DepthStencilView> dsv;
    Must(device->CreateDepthStencilView(gbuffer[3].Get(), &dsv_desc, dsv.GetAddressOf()), "the depth-stencil view");

    mock::Swapchain swapchain;
    swapchain.owner = &mock_device;
    aa::internal::Camera main_camera = {.valid = true};
    for (size_t index = 0; index < 4; ++index) {
      main_camera.view_projection[index * 5] = 1.f;
      main_camera.inverse_view_projection[index * 5] = 1.f;
      main_camera.projection[index * 5] = 1.f;
      main_camera.inverse_projection[index * 5] = 1.f;
    }
    main_camera.position = {0.f, 0.f, -5.f};

    AaSettings settings = {.method = aa::Method::DLAA, .ray_reconstruction = true};
    settings.motion_format = DXGI_FORMAT_R16G16_FLOAT;
    settings.water_guide = aa::WATER_GUIDE_NVIDIA;
    settings.late_guides = true;

    // The bridge as Prepare leaves it for these settings, its textures plain ones; a fake helper that answers each request.
    auto& bridge = bridge_ns::bridge;
    static bridge_ns::Shared shared = {};
    shared.ready = 1;
    bridge.shared = &shared;
    bridge.started = true;
    Must(device.As(&bridge.device), "ID3D11Device5");
    bridge.width = W;
    bridge.height = H;
    bridge.guides = true;
    bridge.fg_format = twattila::frame_generation::Format();
    bridge.upscaler = aa::UpscalerOf(settings.method);
    bridge.fg_backend = settings.frame_backend;
    bridge.hit_distance_fill = true;
    const auto formats = aa::internal::MotionFormatsFor(settings);
    bridge.options = {.motion_format = formats.upscaler, .depth_format = formats.depth, .exposure_texture = false};
    bridge.color = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.depth = Storage(formats.depth);
    bridge.motion = Storage(formats.upscaler);
    bridge.output = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.diffuse_albedo = Storage(DXGI_FORMAT_R8G8B8A8_UNORM);
    bridge.specular_albedo = Storage(DXGI_FORMAT_R8G8B8A8_UNORM);
    bridge.normals = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.roughness = Storage(DXGI_FORMAT_R8_UNORM);
    bridge.rr_hit_distance = Storage(DXGI_FORMAT_R16_FLOAT);
    bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    Must(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.GetAddressOf())), "the fence");
    std::atomic<bool> stop = false;
    std::atomic<uint32_t> evaluations = 0;
    std::atomic<uint32_t> hit_distances = 0;
    std::thread helper([&] {
      while (!stop.load()) {
        if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
        ++evaluations;
        hit_distances += shared.rr_hit_distance_written;
        shared.evaluated = 1;
        shared.done_value = shared.value;
        SetEvent(bridge.done);
      }
    });

    auto& runtime = aa::internal::runtime;
    static const twattila::light_bounce::SunDraw SUN = {.gbuffer_slot = 0, .camera_slot = 0};
    const auto frame_target = Texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, COLOUR);
    const auto pass_settings = Settings(true);
    struct Guides {
      std::vector<uint32_t> diffuse, specular;
      std::vector<uint64_t> normals;
      std::vector<uint8_t> roughness;
      bool operator==(const Guides&) const = default;
    };
    const auto read_guides = [&] {
      return Guides{.diffuse = Read<uint32_t>(bridge.diffuse_albedo.texture.Get()), .specular = Read<uint32_t>(bridge.specular_albedo.texture.Get()),
                    .normals = Read<uint64_t>(bridge.normals.texture.Get()), .roughness = Read<uint8_t>(bridge.roughness.texture.Get())};
    };
    Guides sun_guides;
    // One frame; `reflection_pass`: Screen Space Reflections on; `middle`: after it, before the upscaler.
    const auto frame = [&](const AaSettings& frame_settings, bool reflection_pass, const std::function<void()>& middle) {
      aa::Update(&swapchain, frame_settings);
      ssr::Update(true, false, 0);
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.uploads.clear();
        runtime.uploads.push_back({.buffer = pass.camera.Get(), .camera = main_camera});
      }
      fill(bed);
      context->OMSetRenderTargets(0, nullptr, dsv.Get());
      std::array<ID3D11ShaderResourceView*, 4> views = {pass.views[0].Get(), pass.views[1].Get(), pass.views[2].Get(), pass.views[3].Get()};
      context->PSSetShaderResources(0, 4, views.data());
      context->PSSetConstantBuffers(0, 1, pass.camera.GetAddressOf());
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {
          .cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}, .callback_data = &SUN};
      aa::internal::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
      views = {};
      context->PSSetShaderResources(0, 4, views.data());
      context->OMSetRenderTargets(0, nullptr, nullptr);
      sun_guides = read_guides();
      fill(water);
      if (reflection_pass) {
        DrawPass(pass, ssr01.Get(), pass_settings.Get(), [] { twattila::rt_scene::OnReflectionDraw(&commands); },
                 [&] {
                   twattila::rt_scene::OnReflectionDrawn(&commands);
                   if (middle) middle();
                 });
      }
      const std::unique_lock lock(runtime.mutex);
      if (!aa::internal::PrepareSize(device.Get(), W, H, frame_settings.method)) {
        std::printf("FAIL setup: the frame's textures\n");
        std::exit(1);
      }
      aa::internal::Apply(context.Get(), frame_target.Get(), false, twattila::upscaler_feed::ColorStage::TONE_MAPPED);
    };
    // What the guides are: water pixels not the water's; other pixels not the sun light draw's bytes.
    const auto wrong_pixels = [&](const Guides& guides) {
      std::array<size_t, 5> wrong = {};
      for (size_t at = 0; at < scene.kind.size(); ++at) {
        if (scene.kind[at] != WATER) {
          wrong[4] += (guides.diffuse[at] == sun_guides.diffuse[at] && guides.specular[at] == sun_guides.specular[at]
                       && guides.normals[at] == sun_guides.normals[at] && guides.roughness[at] == sun_guides.roughness[at])
                          ? 0
                          : 1;
          continue;
        }
        const uint32_t packed = scene.normal[at];
        const Vec normal = Normal({(packed & 255u) / 255. * 2. - 1., ((packed >> 8) & 255u) / 255. * 2. - 1., ((packed >> 16) & 255u) / 255. * 2. - 1.});
        const Vec given = {Half(static_cast<uint16_t>(guides.normals[at])), Half(static_cast<uint16_t>(guides.normals[at] >> 16)),
                           Half(static_cast<uint16_t>(guides.normals[at] >> 32))};
        wrong[0] += Dot(normal, given) >= 0.999 ? 0 : 1;
        wrong[1] += guides.roughness[at] == 8 ? 0 : 1;  // 0.03
        wrong[2] += (guides.diffuse[at] & 0xFFFFFFu) == 0u ? 0 : 1;
        // The bed's reflectance is 0: any of water's (F0 0.02) is not.
        wrong[3] += (guides.specular[at] & 0xFFu) >= 5u ? 0 : 1;
      }
      return wrong;
    };
    const auto report = [&](const char* name, const std::array<size_t, 5>& wrong, bool extra, const std::string& extra_text, bool must_fail) {
      Bar(wrong == std::array<size_t, 5>{} && extra, must_fail,
          std::format("{}: pixels wrong: water normals {}, roughness {}, diffuse {}, specular {}, other pixels {}; {}", name, wrong[0], wrong[1], wrong[2],
                      wrong[3], wrong[4], extra_text));
    };
    const auto finite_hits = [&] {
      const auto texels = Read<uint16_t>(bridge.rr_hit_distance.texture.Get());
      return static_cast<size_t>(std::ranges::count_if(texels, [](uint16_t texel) { return texel != 0x7BFF; }));
    };
    aa::Update(&swapchain, settings);
    if (!aa::internal::PrepareDevice(device.Get())) {
      std::printf("FAIL setup: anti_aliasing's objects\n");
      std::exit(1);
    }

    frame(settings, true, {});  // Ray Reconstruction starts: the next frame's pass gives its hits
    report("B6 its first frame", wrong_pixels(read_guides()), evaluations == 1 && hit_distances == 1 && bridge.reconstructing && finite_hits() == 0,
           std::format("a hit distance given {}, finite {}", hit_distances.load(), finite_hits()), false);
    frame(settings, true, {});
    report("B6 Screen Space Reflections on", wrong_pixels(read_guides()), hit_distances == 2 && finite_hits() > 100000,
           std::format("hit distances finite at {} pixels", finite_hits()), false);
    frame(settings, false, {});
    report("B6 Screen Space Reflections off (no pass)", wrong_pixels(read_guides()), hit_distances == 3 && finite_hits() == 0,
           std::format("hit distances finite at {} pixels (bar 0)", finite_hits()), false);
    {
      auto faded = settings;
      faded.water_guide = aa::WATER_GUIDE_FADED;
      frame(faded, true, {});
      report("B6 Faded water guide", wrong_pixels(read_guides()), true, "", false);
    }
    {
      // The rays' own write (RewriteGuides): the guides stay as it left them, whatever the G-buffer holds after.
      Guides rewritten;
      frame(settings, true, [&] {
        aa::RewriteGuides(context.Get());
        rewritten = read_guides();
        fill(bed);
      });
      Bar(read_guides() == rewritten && !(rewritten == sun_guides), false, "B6 after RewriteGuides nothing is written again");
    }
    {
      auto off = settings;
      off.late_guides = false;
      frame(off, true, {});
      report("M4 late_guides off, today's (B6)", wrong_pixels(read_guides()), true, "", true);
      Bar(read_guides() == sun_guides, false, "B8 late_guides off: the sun light draw's bytes, as before");
    }
    {
      auto dlss = settings;
      dlss.ray_reconstruction = false;
      const auto before = read_guides();
      bridge.guides = false;
      bridge.hit_distance_fill = false;
      const uint32_t given = hit_distances;
      const uint32_t asked = evaluations;
      frame(dlss, true, {});
      Bar(read_guides() == before && hit_distances == given && evaluations == asked + 1, false,
          "B8 without Ray Reconstruction: no guide written, no hit distance given");
      const size_t finite = finite_hits();
      frame(dlss, true, {});
      Bar(!ssr::internal::runtime.objects.hit_rtv || ssr::internal::runtime.hit_distance_frame != ssr::internal::runtime.frame, false,
          std::format("B8 without Ray Reconstruction the pass gives no hits (texture as it was: {})", finite == finite_hits()));
    }
    stop.store(true);
    helper.join();
    bridge.shared = nullptr;
  }
}

#endif  // TW_WATER_GUIDES_BASE

}  // namespace

int main(int argc, char** argv) {
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION,
                               device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  mock_device.native = device;
  mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
  mock_device.back_buffer.texture.width = W;
  mock_device.back_buffer.texture.height = H;
  commands.owner = &mock_device;
  commands.native = context;
  MakeShared();
  if (argc > 1 && std::string(argv[1]) == "off") {
    OffDigests();
    return 0;
  }
#ifndef TW_WATER_GUIDES_BASE
  if (argc < 3) {
    std::printf("FAIL setup: tests.exe <repo root> <base csos' folder>\n");
    return 1;
  }
  repo_root = argv[1];
  HitDistanceTests(argv[2]);
  GuidesTests<aa::Settings>();
  std::printf("WATER GUIDES: %s (%d), peak private %.2f GB\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, tw_test::PrivateGb(true));
#endif
  return failures;
}
