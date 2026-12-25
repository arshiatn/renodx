// The ambient occlusion's noise, filter and history in NVIDIA's form (twattila/noise.hlsli, ao_denoise.hlsli and NR11's arms
// of bitmask_ssao.hlsli, AO_TEST_ARM, built from arms.py's ARMS_COMMIT): design D4 ao_noise, section 5.1's B1-B3, on the graphics
// card at 3840 x 2160 (the passes are the arms' own .cso files, built by arms.py with the add-on build's flags). The shipped files
// are N* (ruling_nr11.md) and W under Ray Reconstruction at Full: R shows their filter byte-equal to arm Nstar's and their
// raw pass's pictures bit-equal to Nstar's and W's, B3 their resolve's and upsample's pictures bit-equal to Nstar's but where
// an object's motion is not known (there the camera's, brief 12-20 10:0x), so every bar of those arms is the shipped form's.
//   B1  the tile and the white noise as numbers, the pixel an AO texel stands for, each arm's step offsets and where its
//       samples lie.
//   B2  the 4 x 4 filter: the tile cancels on a plane, one lit texel's share, no tap across a 6 % step, nothing from outside
//       the view, a view that starts elsewhere.
//   B3  the history: the 6 turns settle, old values go, a still camera under jitter keeps a line sharp, a moved box reads its
//       own old texel, a moving camera finds the old place, every reset gives this frame's AO. At 100 % and with a 67 % view.
//   R   the raw pass's wiring: the shipped passes are Nstar's and W's, the replicate's offset, the step offsets, white noise
//       straight into the game's target, the tile's directions estimate white noise's AO; arm X's edges.
//   V16 (brief 12-20 10:0x (2)) the motion where Attila's battles are fought, as tw_before_tonemap B18: the AO history's
//       (the shipped AoAccumulateAt, its motion written out) and the reflections' history place (the shipped ssr_resolve.cs,
//       the same), at 32 bits against the game's float32 rows in doubles. This frame's eye at the map's origin, 300 m and
//       1 km from it; surfaces 3 to 30 m and 30 m to 2 km away, each its own bars; near 1 m and far 13008.5 m (a
//       recording's), near 0.1 m and far 100 km; a new jitter a frame (added in float32 as JitterCamera uploads it); still,
//       moving, turning, both fast. Ours: the rows from this frame's eye as anti_aliasing.hpp HistoryCamerasNow makes them;
//       the control: the game's matrices (today's).
//       Bars: the AO's still camera exactly 0; 99.9 % within 1e-2 pixels, none above 0.1; never farther than the game's
//       matrices, the mean by 1e-5 pixels, the worst by 1e-3; the game's matrices miss the 99.9 % at 1 km (the control).
//       The reflections' place projects through the inverse: no exact 0 for a still camera by its form, its bars the rest.
// Each CONTROL must fail its bar (a line "PASS CONTROL" says that it did); mutants.py has the wrong arms that must fail. The
// bars were written before any data (d_ao_noise.md 25e941e1, ruling_ao_arms.md); the other R ones are this test's own, about
// wiring alone.
// tests.exe <repository> <arms folder> <the arms' tree (arms.py --tree)> [test]
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <numbers>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "../part_names.hpp"
#include "../tw_device.hpp"
#include "src/games/twattila/shared.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr double FIELD_OF_VIEW = 1.0472;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::string arms_root;
std::string arms_tree;  // ARMS_COMMIT's sources: the arms' probes compile from them, the shipped ones from the repository
int failures = 0;

void Check(bool passed, const char* format, ...) {
  std::printf("%s ", passed ? "PASS" : "FAIL");
  va_list arguments;
  va_start(arguments, format);
  std::vprintf(format, arguments);
  va_end(arguments);
  std::printf("\n");
  if (!passed) ++failures;
}

void Require(HRESULT result, const char* what) {
  if (FAILED(result)) {
    std::printf("FAIL setup: %s (0x%08lX)\n", what, static_cast<unsigned long>(result));
    std::exit(2);
  }
}

// ---------------------------------------------------------------------------------------------------------------- D3D11

using Texel = std::array<float, 2>;

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11RenderTargetView> target;
  UINT width = 0;
  UINT height = 0;
};

Texture Make(UINT width, UINT height, DXGI_FORMAT format, const void* data = nullptr, UINT pixel_bytes = 0) {
  Texture made = {.width = width, .height = height};
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {1, 0},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = static_cast<UINT>(D3D11_BIND_SHADER_RESOURCE | (data == nullptr ? D3D11_BIND_RENDER_TARGET : 0)),
  };
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data, .SysMemPitch = width * pixel_bytes};
  Require(device->CreateTexture2D(&desc, (data == nullptr ? nullptr : &init), &made.texture), "texture");
  Require(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.view), "texture view");
  if (data == nullptr) Require(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.target), "target");
  return made;
}

using Image = std::function<Texel(UINT x, UINT y)>;

// The AO and its distance as the passes keep them (R16G16_FLOAT), or whole (R32G32_FLOAT).
Texture MakeAo(UINT width, UINT height, const Image& image, bool whole = false) {
  if (whole) {
    std::vector<Texel> texels(size_t{width} * height);
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) texels[size_t{y} * width + x] = image(x, y);
    }
    return Make(width, height, DXGI_FORMAT_R32G32_FLOAT, texels.data(), 8);
  }
  std::vector<std::array<uint16_t, 2>> texels(size_t{width} * height);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const Texel value = image(x, y);
      texels[size_t{y} * width + x] = {DirectX::PackedVector::XMConvertFloatToHalf(value[0]), DirectX::PackedVector::XMConvertFloatToHalf(value[1])};
    }
  }
  return Make(width, height, DXGI_FORMAT_R16G16_FLOAT, texels.data(), 4);
}

// A region of a R16G16_FLOAT or R32G32_FLOAT texture.
std::vector<Texel> Read(const Texture& source, UINT left, UINT top, UINT width, UINT height) {
  D3D11_TEXTURE2D_DESC desc = {};
  source.texture->GetDesc(&desc);
  desc.Width = width;
  desc.Height = height;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Require(device->CreateTexture2D(&desc, nullptr, &staging), "staging");
  const D3D11_BOX box = {left, top, 0, left + width, top + height, 1};
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source.texture.Get(), 0, &box);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
  std::vector<Texel> texels(size_t{width} * height);
  for (UINT y = 0; y < height; ++y) {
    const auto* row = static_cast<const std::byte*>(mapped.pData) + size_t{y} * mapped.RowPitch;
    for (UINT x = 0; x < width; ++x) {
      Texel& texel = texels[size_t{y} * width + x];
      if (desc.Format == DXGI_FORMAT_R32G32_FLOAT) {
        std::memcpy(texel.data(), row + size_t{x} * 8, 8);
      } else {
        std::array<uint16_t, 2> halves;
        std::memcpy(halves.data(), row + size_t{x} * 4, 4);
        texel = {DirectX::PackedVector::XMConvertHalfToFloat(halves[0]), DirectX::PackedVector::XMConvertHalfToFloat(halves[1])};
      }
    }
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

std::vector<Texel> Read(const Texture& source) { return Read(source, 0, 0, source.width, source.height); }

std::vector<char> ReadPass(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::vector<char> code = {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  if (code.empty()) {
    std::printf("FAIL setup: no %s\n", path.c_str());
    std::exit(2);
  }
  return code;
}

ComPtr<ID3D11PixelShader> LoadShader(const std::string& arm, const char* name) {
  static std::map<std::string, ComPtr<ID3D11PixelShader>> loaded;
  const std::string path = arms_root + "\\" + arm + "\\" + name + ".cso";
  auto& shader = loaded[path];
  if (!shader) {
    const std::vector<char> code = ReadPass(path);
    Require(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader), path.c_str());
  }
  return shader;
}

struct Binding {
  UINT slot;
  const Texture* texture;
};

void Draw(ID3D11PixelShader* shader, const Texture& target, UINT width, UINT height, std::initializer_list<Binding> inputs, UINT left = 0, UINT top = 0) {
  std::array<ID3D11ShaderResourceView*, 64> views = {};
  for (const Binding& input : inputs) views[input.slot] = (input.texture == nullptr ? nullptr : input.texture->view.Get());
  context->OMSetRenderTargets(1, target.target.GetAddressOf(), nullptr);
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  const D3D11_VIEWPORT viewport = {static_cast<float>(left), static_cast<float>(top), static_cast<float>(width), static_cast<float>(height), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(3, 0);
  ID3D11RenderTargetView* none = nullptr;
  context->OMSetRenderTargets(1, &none, nullptr);
}

void SetConstants(UINT slot, const void* data, size_t bytes) {
  static std::array<ComPtr<ID3D11Buffer>, 14> buffers;
  static std::array<size_t, 14> sizes = {};
  if (sizes[slot] != bytes) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>((bytes + 15) & ~size_t{15}), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    Require(device->CreateBuffer(&desc, nullptr, buffers[slot].ReleaseAndGetAddressOf()), "constants");
    sizes[slot] = bytes;
  }
  std::vector<std::byte> padded((bytes + 15) & ~size_t{15});
  std::memcpy(padded.data(), data, bytes);
  context->UpdateSubresource(buffers[slot].Get(), 0, nullptr, padded.data(), 0, 0);
  context->PSSetConstantBuffers(slot, 1, buffers[slot].GetAddressOf());
  context->CSSetConstantBuffers(slot, 1, buffers[slot].GetAddressOf());
}

// ------------------------------------------------------------------------------------------------- the view and the cameras

// A resolution of the AO (a ratio of whole numbers) with the view over the whole texture or 67 % of it.
struct Size {
  int over;  // scale = over / under
  int under;
  UINT pixels[2];
  UINT texels[2];   // in view
  UINT texture[2];  // the AO textures'
  bool partial;
  [[nodiscard]] float Scale() const { return static_cast<float>(over) / static_cast<float>(under); }
  [[nodiscard]] std::string Name() const {
    const std::string scale = (over == under) ? "Full" : (over * 3 == under * 4) ? "3/4" : (over == 2 * under) ? "Half" : "1/4";
    return scale + (partial ? ", 67 % view" : ", 100 %");
  }
};

Size SizeOf(int over, int under, bool partial) {
  Size size = {.over = over, .under = under, .pixels = {partial ? 2573u : WIDTH, partial ? 1447u : HEIGHT}, .partial = partial};
  for (int axis = 0; axis < 2; ++axis) {
    const auto up = [&](UINT pixels) { return (pixels * under + over - 1) / over; };
    size.texels[axis] = up(size.pixels[axis]);
    size.texture[axis] = up(axis == 0 ? WIDTH : HEIGHT);
  }
  return size;
}

// P(h), in whole numbers: floor((h + 1/4) scale) or ceil((h + 3/4) scale) - 1 by the other axis's parity.
int PixelOf(int texel, int other, int over, int under, int view) {
  const int low = ((4 * texel + 1) * over) / (4 * under);
  const int high = ((4 * texel + 3) * over + 4 * under - 1) / (4 * under) - 1;
  return std::min((other & 1) != 0 ? high : low, view - 1);
}

using Matrix = std::array<std::array<double, 4>, 4>;  // row vectors: v' = v M

Matrix operator*(const Matrix& a, const Matrix& b) {
  Matrix product = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int i = 0; i < 4; ++i) product[row][column] += a[row][i] * b[i][column];
    }
  }
  return product;
}

Matrix Inverse(Matrix m) {
  Matrix inverse = {};
  for (int i = 0; i < 4; ++i) inverse[i][i] = 1.0;
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(m[row][column]) > std::abs(m[pivot][column])) pivot = row;
    }
    std::swap(m[column], m[pivot]);
    std::swap(inverse[column], inverse[pivot]);
    const double scale = 1.0 / m[column][column];
    for (int i = 0; i < 4; ++i) {
      m[column][i] *= scale;
      inverse[column][i] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = m[row][column];
      for (int i = 0; i < 4; ++i) {
        m[row][i] -= factor * m[column][i];
        inverse[row][i] -= factor * inverse[column][i];
      }
    }
  }
  return inverse;
}

constexpr double NEAR_PLANE = 0.5;
constexpr double FAR_PLANE = 1500.0;

struct Eye {
  std::array<double, 3> position = {100.0, 50.0, -30.0};
  double yaw = 0.0;
  std::array<double, 2> jitter = {0.0, 0.0};  // pixels: what lies at s is drawn at s + jitter
};

double Aspect(const Size& size) { return static_cast<double>(size.pixels[0]) / size.pixels[1]; }

Matrix ViewOf(const Eye& eye) {
  const double c = std::cos(eye.yaw);
  const double s = std::sin(eye.yaw);
  const Matrix turn = {{{c, 0, s, 0}, {0, 1, 0, 0}, {-s, 0, c, 0}, {0, 0, 0, 1}}};
  Matrix move = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {-eye.position[0], -eye.position[1], -eye.position[2], 1}}};
  return move * turn;
}

Matrix ProjectionOf(const Eye& eye, const Size& size, bool jittered, const std::array<double, 2>& planes) {
  const double y = 1.0 / std::tan(0.5 * FIELD_OF_VIEW);
  Matrix projection = {};
  projection[0][0] = y / Aspect(size);
  projection[1][1] = y;
  projection[2][2] = planes[1] / (planes[1] - planes[0]);
  projection[2][3] = 1.0;
  projection[3][2] = -planes[0] * planes[1] / (planes[1] - planes[0]);
  if (jittered) {
    projection[2][0] = 2.0 * eye.jitter[0] / size.pixels[0];
    projection[2][1] = -2.0 * eye.jitter[1] / size.pixels[1];
  }
  return projection;
}

float DepthOf(double z) { return static_cast<float>((FAR_PLANE / (FAR_PLANE - NEAR_PLANE)) * (1.0 - NEAR_PLANE / z)); }

// The distance from the camera of what a pixel shows at view depth `z`.
double DistanceOf(const Size& size, double pixel_x, double pixel_y, double z) {
  const double tan_y = std::tan(0.5 * FIELD_OF_VIEW);
  const double x = (2.0 * (pixel_x + 0.5) / size.pixels[0] - 1.0) * tan_y * Aspect(size);
  const double y = (1.0 - 2.0 * (pixel_y + 0.5) / size.pixels[1]) * tan_y;
  return z * std::sqrt(1.0 + x * x + y * y);
}

using Registers = std::array<std::array<float, 4>, 36>;

void Put(Registers* registers, size_t first, const Matrix& matrix) {
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 4; ++row) (*registers)[first + column][row] = static_cast<float>(matrix[row][column]);
  }
}

// camera_VS_PS as drawn (with the jitter); `planes`: near, far.
Registers CameraOf(const Eye& eye, const Size& size, bool jittered = true, const std::array<double, 2>& planes = {NEAR_PLANE, FAR_PLANE}) {
  Registers registers = {};
  for (int i = 0; i < 3; ++i) registers[0][i] = static_cast<float>(eye.position[i]);
  const Matrix view = ViewOf(eye);
  const Matrix projection = ProjectionOf(eye, size, jittered, planes);
  Put(&registers, 1, view);
  Put(&registers, 5, projection);
  Put(&registers, 9, view * projection);
  Put(&registers, 13, Inverse(view));
  Put(&registers, 17, Inverse(projection));
  Put(&registers, 21, Inverse(view * projection));
  registers[27] = {float(WIDTH), float(HEIGHT), 1.f / WIDTH, 1.f / HEIGHT};
  registers[29] = {float(size.pixels[0]), float(size.pixels[1]), 1.f / size.pixels[0], 1.f / size.pixels[1]};
  return registers;
}

enum class History : uint32_t { NONE = 0, KNOWN = 1, GAME = 2 };

struct HistoryConstants {  // bitmask_ssao.hlsli ao_history_motion
  std::array<std::array<float, 4>, 4> now;
  std::array<std::array<float, 4>, 4> before;
  std::array<float, 3> camera;
  uint32_t history;
  uint32_t view_pixels[2];
  uint32_t view_texels[2];
  uint32_t object_motion;
  uint32_t padding[3];
  std::array<std::array<float, 4>, 4> inverse;
};

struct Frame {
  Eye now;
  Eye before;
  History history = History::KNOWN;
  bool object_motion = false;
  bool jittered_cameras = false;  // CONTROL: the motion from the cameras as drawn, as today's resolve
  bool texture_for_view = false;  // CONTROL: the textures' size in the view's place
  std::array<double, 2> planes = {NEAR_PLANE, FAR_PLANE};
};

void SetFrame(const Size& size, const Frame& frame, float ssao_frame = 1.f) {
  const Registers camera = CameraOf(frame.now, size, true, frame.planes);
  const Registers before = CameraOf(frame.before, size, true, frame.planes);
  SetConstants(0, camera.data(), sizeof(camera));
  SetConstants(10, before.data(), sizeof(before));
  const std::array<std::array<float, 4>, 3> resolve = {{{0, 0, 0, 0}, {0, 0, float(WIDTH), float(HEIGHT)}, {float(FIELD_OF_VIEW), 0, 0, 0}}};
  SetConstants(1, resolve.data(), sizeof(resolve));
  HistoryConstants constants = {.history = static_cast<uint32_t>(frame.history), .object_motion = frame.object_motion ? 1u : 0u};
  const Registers now_free = CameraOf(frame.now, size, frame.jittered_cameras, frame.planes);
  const Registers before_free = CameraOf(frame.before, size, frame.jittered_cameras, frame.planes);
  std::copy_n(now_free.begin() + 9, 4, constants.now.begin());
  std::copy_n(before_free.begin() + 9, 4, constants.before.begin());
  std::copy_n(camera.begin() + 21, 4, constants.inverse.begin());  // b0's, as drawn: the game's matrices (V16's control)
  for (int i = 0; i < 3; ++i) constants.camera[i] = static_cast<float>(frame.before.position[i]);
  for (int axis = 0; axis < 2; ++axis) {
    constants.view_pixels[axis] = size.pixels[axis];
    constants.view_texels[axis] = frame.texture_for_view ? size.texture[axis] : size.texels[axis];
  }
  SetConstants(11, &constants, sizeof(constants));
  ShaderInjectData settings = {};
  settings.ssao_mode = 1.f;
  settings.ssao_strength = 1.f;
  settings.ssao_radius = 12.5f;
  settings.units_per_metre = 1.f;
  settings.ssao_thickness = 0.1f;
  settings.ssao_quality = 2.f;
  settings.ssao_auto_thickness = 1.f;
  settings.ssao_scale = size.Scale();
  settings.ssao_temporal = 1.f;
  settings.ssao_denoise = 1.f;
  settings.ssao_frame = ssao_frame;
  SetConstants(13, &settings, sizeof(settings));
}

Texture MakeDepth(const std::function<float(UINT x, UINT y)>& depth) {
  std::vector<float> texels(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) texels[size_t{y} * WIDTH + x] = depth(x, y);
  }
  return Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, texels.data(), 4);
}

double Halton(int index, int base) {
  double result = 0.0;
  double fraction = 1.0;
  for (; index > 0; index /= base) {
    fraction /= base;
    result += fraction * (index % base);
  }
  return result;
}

std::array<double, 2> Jitter(int frame) { return {Halton(frame % 8 + 1, 2) - 0.5, Halton(frame % 8 + 1, 3) - 0.5}; }

// ------------------------------------------------------------------------------------------------------------------ B1

constexpr const char* PROBE = R"(
#define AO_LOAD(texel) float2(0.f, 0.f)
#define AO_HISTORY_LOAD(texel) float2(0.f, 0.f)
#include "noise.hlsli"
#include "bitmask.hlsli"
#include "ao_denoise.hlsli"
cbuffer probe : register(b5) { uint probe_mode; uint probe_frame; uint probe_width; float probe_scale; int2 probe_view; };
RWStructuredBuffer<float4> result : register(u0);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  float4 value = 0.f;
  if (probe_mode == 0u) value.xyz = TileNoise(id.xy, probe_frame);
  if (probe_mode == 1u) value.xyz = WhiteNoise(id.xy, probe_frame);
  if (probe_mode == 2u) value.xyz = BitmaskNoise(id.xy, probe_frame);
  if (probe_mode == 3u) value.xy = AoPixelOf(int2(id.xy), probe_scale, probe_view);
  if (probe_mode == 4u) value.xy = floor(id.xy * probe_scale + 0.5f);  // today's pixel: the texel x the scale
  result[id.y * probe_width + id.x] = value;
}
)";

// An arm's raw pass, asked for its numbers (bitmask_ssao.hlsli, the arm's own defines): the noise of every pixel, or where
// sample x of probe_width lies on the radius in pixel (0, y).
constexpr const char* ARM_PROBE = R"(
#define AO_BITMASK
#define main AoBitmaskMain
#include "shaders/ssao00_0xBD389EF1.ps_5_0.hlsl"
#undef main
cbuffer probe : register(b5) { uint probe_mode; uint probe_frame; uint probe_width; float probe_scale; int2 probe_view; };
RWStructuredBuffer<float4> result : register(u0);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= probe_width) return;
  float4 value = float4(AmbientNoise(id.xy, SI.ssao_frame), 0.f);
  if (probe_mode == 1u) value = AmbientStepAt(id.x, probe_width, 0u, AmbientNoise(uint2(0u, id.y), SI.ssao_frame).y);
  result[id.y * probe_width + id.x] = value;
}
)";

enum Probe : uint32_t { TILE, WHITE, HILBERT, PLACE, TODAYS_PLACE };
enum ArmProbe : uint32_t { NOISE, STEPS };

// The defines an arm is built with (arms.tsv).
std::vector<std::string> DefinesOf(const std::string& arm) {
  std::ifstream file(arms_root + "\\arms.tsv");
  std::string line;
  std::vector<std::string> columns;
  while (std::getline(file, line)) {
    if (line.starts_with('#')) continue;
    std::vector<std::string> cells;
    std::stringstream row(line);
    for (std::string cell; std::getline(row, cell, '\t');) cells.push_back(cell);
    if (columns.empty()) columns = cells;
    if (cells[0] != arm) continue;
    std::stringstream defines(cells[std::ranges::find(columns, "defines") - columns.begin()]);
    return {std::istream_iterator<std::string>(defines), std::istream_iterator<std::string>()};
  }
  std::printf("FAIL setup: no arm %s in arms.tsv\n", arm.c_str());
  std::exit(2);
}

// Every include from its own file's folder, as fxc finds them (D3DCompile's standard handler loses the nested ones); a
// patch (a file's name, a text in it, what replaces it) writes out what a shipped text computes (V16).
class Includes final : public ID3DInclude {
 public:
  explicit Includes(std::filesystem::path folder, std::vector<std::array<std::string, 3>> patches = {}) : root_(std::move(folder)), patches_(std::move(patches)) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, const char* name, const void* parent, const void** data, UINT* bytes) override {
    const std::filesystem::path path = (parent == nullptr ? root_ : files_.at(parent).folder) / name;
    std::ifstream file(path, std::ios::binary);
    if (!file) return E_FAIL;
    auto content = std::make_unique<std::string>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    for (const auto& [file_name, text, replacement] : patches_) {
      if (path.filename() != file_name) continue;
      const size_t at = content->find(text);
      if (at == std::string::npos) return E_FAIL;
      content->replace(at, text.size(), replacement);
    }
    *data = content->data();
    *bytes = static_cast<UINT>(content->size());
    files_[*data] = {.folder = path.parent_path(), .content = std::move(content)};
    return S_OK;
  }
  HRESULT __stdcall Close(const void*) override { return S_OK; }

 private:
  struct File {
    std::filesystem::path folder;
    std::unique_ptr<std::string> content;
  };
  std::filesystem::path root_;
  std::vector<std::array<std::string, 3>> patches_;
  std::map<const void*, File> files_;
};

ComPtr<ID3D11ComputeShader> CompileProbe(const std::string& repository, const char* source, const std::vector<std::string>& defines) {
  std::vector<std::array<std::string, 2>> pairs = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {"NDEBUG", "1"}};
  for (const std::string& define : defines) pairs.push_back({define.substr(0, define.find('=')), define.substr(define.find('=') + 1)});
  std::vector<D3D_SHADER_MACRO> macros;
  for (const auto& [name, value] : pairs) macros.push_back({name.c_str(), value.c_str()});
  macros.push_back({});
  Includes includes(std::filesystem::path(repository) / "src/games/twattila");
  ComPtr<ID3DBlob> code, errors;
  if (FAILED(D3DCompile(source, std::strlen(source), "ao_probe.hlsl", macros.data(), &includes, "main", "cs_5_0",
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors))) {
    std::printf("FAIL setup: probe: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    std::exit(2);
  }
  ComPtr<ID3D11ComputeShader> shader;
  Require(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "probe");
  return shader;
}

std::vector<std::array<float, 4>> RunProbe(ID3D11ComputeShader* shader, uint32_t mode, uint32_t frame, UINT width, UINT height, float scale = 1.f, int view = 1 << 20) {
  struct {
    uint32_t mode, frame, width;
    float scale;
    int view[4];
  } const constants = {mode, frame, width, scale, {view, view, 0, 0}};
  SetConstants(5, &constants, sizeof(constants));
  D3D11_BUFFER_DESC desc = {.ByteWidth = width * height * 16,
                            .Usage = D3D11_USAGE_DEFAULT,
                            .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
                            .StructureByteStride = 16};
  ComPtr<ID3D11Buffer> result, staging;
  Require(device->CreateBuffer(&desc, nullptr, &result), "probe result");
  ComPtr<ID3D11UnorderedAccessView> view_of_result;
  Require(device->CreateUnorderedAccessView(result.Get(), nullptr, &view_of_result), "probe view");
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetUnorderedAccessViews(0, 1, view_of_result.GetAddressOf(), nullptr);
  context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.StructureByteStride = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Require(device->CreateBuffer(&desc, nullptr, &staging), "probe staging");
  context->CopyResource(staging.Get(), result.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "probe map");
  std::vector<std::array<float, 4>> values(size_t{width} * height);
  std::memcpy(values.data(), mapped.pData, values.size() * 16);
  context->Unmap(staging.Get(), 0);
  return values;
}

std::vector<std::array<float, 4>> RunProbe(const std::string& repository, Probe mode, uint32_t frame, UINT width, UINT height, float scale = 1.f, int view = 1 << 20) {
  static const ComPtr<ID3D11ComputeShader> shader = CompileProbe(repository, PROBE, {});
  return RunProbe(shader.Get(), mode, frame, width, height, scale, view);
}

void TestTile(const std::string& repository) {
  constexpr UINT SPAN = 16;
  constexpr int TURNS = 24;
  std::array<std::vector<std::array<float, 4>>, TURNS> turns;
  for (int turn = 0; turn < TURNS; ++turn) turns[turn] = RunProbe(repository, TILE, turn, SPAN, SPAN);
  double worst = 0.0;
  bool end_of_step = true;
  for (int turn = 0; turn < TURNS; ++turn) {
    for (UINT y = 0; y < SPAN; ++y) {
      for (UINT x = 0; x < SPAN; ++x) {
        const auto& value = turns[turn][y * SPAN + x];
        const UINT index = 4 * (y & 3) + (x & 3);
        const UINT reversed = ((index & 1) << 3) | ((index & 2) << 1) | ((index & 4) >> 1) | (index >> 3);
        worst = std::max({worst, std::abs(value[0] - (index + (turn % 6) / 6.0) / 16.0), std::abs(value[2] - (reversed + ((turn % 6) + 0.5) / 6.0) / 16.0)});
        end_of_step = end_of_step && value[1] == 1.f;
      }
    }
  }
  // Every 4 x 4 window, at any place: 16 different steps of the tile; over 6 turns 96 different values. In 96ths (z: + 1/2).
  bool windows = true;
  for (const int component : {0, 2}) {
    for (UINT top = 0; top + 4 <= SPAN; ++top) {
      for (UINT left = 0; left + 4 <= SPAN; ++left) {
        std::set<int> all;
        for (int turn = 0; turn < 6; ++turn) {
          std::set<int> one;
          for (UINT y = top; y < top + 4; ++y) {
            for (UINT x = left; x < left + 4; ++x) one.insert(static_cast<int>(std::floor(turns[turn][y * SPAN + x][component] * 96.0 + 0.25)));
          }
          windows = windows && one.size() == 16;
          all.insert(one.begin(), one.end());
        }
        windows = windows && all.size() == 96;
      }
    }
  }
  Check(worst <= 1e-6 && end_of_step && windows, "B1 tile: formula within %.1e (bar 1e-6), step offset 1 %s, every 4 x 4 window 16 directions and z, 96 over 6 turns: %s",
        worst, end_of_step ? "everywhere" : "NOT everywhere", windows ? "yes" : "NO");
}

// Each arm's step offset and where its samples lie, against the sources' own numbers.
void TestSteps(const std::string& repository) {
  // SSRT3 SSRTCS.compute:121-124: 0.25 x ((y - x) & 3), rows y & 3, columns x & 3; SSRT_HDRP.cs:307-309: every 6th frame's.
  constexpr std::array<std::array<float, 4>, 4> PIXELS = {{{0.f, 0.75f, 0.5f, 0.25f}, {0.25f, 0.f, 0.75f, 0.5f}, {0.5f, 0.25f, 0.f, 0.75f}, {0.75f, 0.5f, 0.25f, 0.f}}};
  constexpr std::array<float, 4> FRAMES = {0.f, 0.5f, 0.25f, 0.75f};
  constexpr UINT SPAN = 16;
  constexpr int TURNS = 24;
  const Size size = SizeOf(1, 1, false);
  for (const std::string arm : {"N", "N-J", "N-S", "N-L", "shipped"}) {
    const ComPtr<ID3D11ComputeShader> shader = CompileProbe((arm == "shipped") ? repository : arms_tree, ARM_PROBE, DefinesOf(arm));
    const bool linear = arm == "N-L" || arm == "shipped";
    const auto offset_of = [&](UINT x, UINT y, int turn) {
      if (arm == "N-J") return PIXELS[y & 3][x & 3];
      if (arm == "N-S") return std::fmod(PIXELS[y & 3][x & 3] + FRAMES[(turn / 6) & 3], 1.f);
      return 1.f;
    };
    size_t offsets = 0, others = 0, places = 0;
    for (int turn = 0; turn < TURNS; ++turn) {
      SetFrame(size, {.history = History::NONE}, 1.f + turn);
      const auto noise = RunProbe(shader.Get(), NOISE, 0, SPAN, SPAN);
      const auto tile = RunProbe(repository, TILE, turn, SPAN, SPAN);
      for (UINT y = 0; y < SPAN; ++y) {
        for (UINT x = 0; x < SPAN; ++x) {
          const size_t at = size_t{y} * SPAN + x;
          offsets += noise[at][1] != offset_of(x, y, turn);
          others += noise[at][0] != tile[at][0] || noise[at][2] != tile[at][2];
        }
      }
      for (const UINT steps : {8u, 32u, 64u}) {
        const auto along = RunProbe(shader.Get(), STEPS, 0, steps, 4);
        for (UINT y = 0; y < 4; ++y) {
          for (UINT step = 0; step < steps; ++step) {
            const double t = (step + double{offset_of(0, y, turn)}) / steps;
            places += std::abs(along[size_t{y} * steps + step][0] - (linear ? t : t * t)) > 1e-6;
          }
        }
      }
    }
    Check(offsets == 0 && others == 0 && places == 0, "B1 steps, arm %s, 24 turns: %zu pixels have another step offset than %s, %zu another direction or z than the tile, %zu samples lie off %s (bar 0)",
          arm.c_str(), offsets, (arm == "N-J" || arm == "N-S") ? "SSRT3's table" : "1", others, places, linear ? "k / n (RTXPT's even steps)" : "((k + offset) / n)^2");
  }
  // White noise: each step's offset 0.618034 after the last one's (XeGTAO's stepBaseNoise).
  for (const std::string arm : {"W", "shipped"}) {
    const ComPtr<ID3D11ComputeShader> shader = CompileProbe((arm == "shipped") ? repository : arms_tree, ARM_PROBE, DefinesOf(arm));
    SetFrame(size, {.history = History::NONE}, -5.f);
    const auto noise = RunProbe(shader.Get(), NOISE, 0, SPAN, SPAN);
    const auto white = RunProbe(repository, WHITE, 5, SPAN, SPAN);
    const auto along = RunProbe(shader.Get(), STEPS, 0, 32, SPAN);
    size_t wrong = 0, places = 0;
    for (UINT y = 0; y < SPAN; ++y) {
      for (UINT x = 0; x < SPAN; ++x) wrong += noise[y * SPAN + x] != white[y * SPAN + x];
      for (UINT step = 0; step < 32; ++step) {
        const double t = (step + std::fmod(white[y * SPAN][1] + 0.618034 * step, 1.0)) / 32.0;
        places += std::abs(along[y * 32 + step][0] - t * t) > 1e-5;
      }
    }
    Check(wrong == 0 && places == 0, "B1 steps, %s at code -5: %zu pixels have another noise than WhiteNoise's frame 5, %zu samples lie off their place (bar 0)", arm.c_str(), wrong, places);
  }
}

struct WhiteWord {
  double chi_square = 0.0;   // worst of every component and frame, 64 bins
  double correlation = 0.0;  // worst of lags 1-4 in x, y and frame
};

WhiteWord JudgeWhite(const std::string& repository, Probe mode, uint32_t first_frame) {
  constexpr UINT SPAN = 1024;
  std::array<std::vector<std::array<float, 4>>, 5> frames;
  for (uint32_t frame = 0; frame < frames.size(); ++frame) frames[frame] = RunProbe(repository, mode, first_frame + frame, SPAN, SPAN);
  WhiteWord word;
  const auto correlate = [&](const auto& first, const auto& second, int component, UINT dx, UINT dy) {
    double sums[5] = {};
    double count = 0.0;
    for (UINT y = 0; y + dy < SPAN; ++y) {
      for (UINT x = 0; x + dx < SPAN; ++x) {
        const double a = first[y * SPAN + x][component];
        const double b = second[(y + dy) * SPAN + x + dx][component];
        sums[0] += a, sums[1] += b, sums[2] += a * a, sums[3] += b * b, sums[4] += a * b;
        count += 1.0;
      }
    }
    const double variance = (sums[2] / count - (sums[0] / count) * (sums[0] / count)) * (sums[3] / count - (sums[1] / count) * (sums[1] / count));
    const double covariance = sums[4] / count - (sums[0] / count) * (sums[1] / count);
    word.correlation = std::max(word.correlation, (variance > 0.0) ? std::abs(covariance) / std::sqrt(variance) : 1.0);
  };
  for (int component = 0; component < 3; ++component) {
    for (const auto& frame : frames) {
      std::array<double, 64> bins = {};
      for (const auto& value : frame) bins[std::clamp(static_cast<int>(value[component] * 64.f), 0, 63)] += 1.0;
      const double expected = double{SPAN} * SPAN / 64.0;
      double chi_square = 0.0;
      for (const double count : bins) chi_square += (count - expected) * (count - expected) / expected;
      word.chi_square = std::max(word.chi_square, chi_square);
    }
    for (UINT lag = 1; lag <= 4; ++lag) {
      correlate(frames[0], frames[0], component, lag, 0);
      correlate(frames[0], frames[0], component, 0, lag);
      correlate(frames[0], frames[lag], component, 0, 0);
    }
  }
  return word;
}

void TestWhite(const std::string& repository) {
  constexpr double CHI_SQUARE_BAR = 103.442;  // 63 degrees of freedom, p = 0.001
  const auto passes = [](const WhiteWord& word) { return word.chi_square < CHI_SQUARE_BAR && word.correlation < 0.01; };
  for (const uint32_t first : {1u, 1048570u}) {
    const WhiteWord white = JudgeWhite(repository, WHITE, first);
    Check(passes(white), "B1 white noise, frames from %u: worst chi-square %.1f (bar %.1f), worst correlation %.4f (bar 0.01)", first, white.chi_square,
          CHI_SQUARE_BAR, white.correlation);
  }
  const WhiteWord tile = JudgeWhite(repository, TILE, 0);
  Check(!passes(tile), "CONTROL B1 the tile is not white: chi-square %.3g, correlation %.3f", tile.chi_square, tile.correlation);
  const WhiteWord hilbert = JudgeWhite(repository, HILBERT, 0);
  Check(!passes(hilbert), "CONTROL B1 today's Hilbert noise is not white: chi-square %.3g, correlation %.3f", hilbert.chi_square, hilbert.correlation);
}

void TestPlace(const std::string& repository) {
  struct Row {
    const char* name;
    int over, under, texels;
  };
  for (const Row& row : {Row{"1 (Full)", 1, 1, 3840}, Row{"4/3 (3/4)", 4, 3, 2880}, Row{"2 (Half)", 2, 1, 1920}, Row{"4 (1/4)", 4, 1, 960}, Row{"8/3 (3/4 at half render scale)", 8, 3, 1440}}) {
    const float scale = static_cast<float>(row.over) / static_cast<float>(row.under);
    const UINT width = static_cast<UINT>(row.texels);
    for (const bool todays : {false, true}) {
      const auto pixels = RunProbe(repository, todays ? TODAYS_PLACE : PLACE, 0, width, 8, scale);
      int wrong = 0;
      double offset = 0.0;
      for (UINT y = 0; y < 8; ++y) {
        for (UINT x = 0; x < width; ++x) {
          const auto& pixel = pixels[y * width + x];
          wrong += pixel[0] != PixelOf(x, y, row.over, row.under, 1 << 20) || pixel[1] != PixelOf(y, x, row.over, row.under, 1 << 20);
          offset += pixel[0] + 0.5 - (x + 0.5) * row.over / row.under;
        }
      }
      offset /= width * 8.0;
      if (!todays) {
        Check(wrong == 0 && std::abs(offset) < 1e-4, "B1 place, scale %s: %d of %u texels off the whole-number formula, mean offset from the texel's centre %+.5f pixel", row.name,
              wrong, width * 8, offset);
      } else if (row.over != row.under) {
        Check(wrong != 0 && std::abs(offset) >= 1e-4, "CONTROL B1 texel x scale, scale %s: %d texels differ, mean offset %+.3f pixel", row.name, wrong, offset);
      }
    }
  }
  // The numbers the design names, and the view's last pixel.
  constexpr std::array<int, 7> LOW = {0, 1, 3, 4, 5, 7, 8};
  constexpr std::array<int, 7> HIGH = {0, 2, 3, 4, 6, 7, 8};
  const auto pixels = RunProbe(repository, PLACE, 0, 16, 8, 4.f / 3.f);
  const auto halves = RunProbe(repository, PLACE, 0, 16, 8, 2.f);
  const auto held = RunProbe(repository, PLACE, 0, 2048, 8, 4.f / 3.f, 2573);
  bool named = true;
  for (int i = 0; i < 7; ++i) {
    named = named && pixels[i][0] == LOW[i] && pixels[16 + i][0] == HIGH[i] && halves[i][0] == 2 * i && halves[16 + i][0] == 2 * i + 1;
  }
  Check(named && held[2047][0] == 2572.f && held[1929][0] == 2572.f, "B1 place: 4/3 gives 0 1 3 4 5 7 8 / 0 2 3 4 6 7 8, 2 gives RTXPT's 2h / 2h + 1, a view of 2573 ends at %.0f", held[2047][0]);
}

// ------------------------------------------------------------------------------------------------------------------ B2

constexpr double PLANE = 20.0;  // metres in view depth

// A function of the tile's index alone, different for each turn: what a plane's raw AO is.
float TileValue(UINT x, UINT y, int turn) {
  const UINT index = 4 * (y & 3) + (x & 3);
  return std::round((0.35f + 0.6f * static_cast<float>(((index * 7 + turn * 5) % 16) * ((index + turn) % 3 + 1)) / 45.f) * 1024.f) / 1024.f;
}

std::vector<Texel> Filter(const std::string& arm, const char* shader, const Size& size, const Image& raw, const Texture& depth, bool texture_for_view = false) {
  SetFrame(size, {.history = History::NONE, .texture_for_view = texture_for_view});
  const Texture input = MakeAo(size.texture[0], size.texture[1], raw);
  const Texture target = Make(size.texture[0], size.texture[1], DXGI_FORMAT_R16G16_FLOAT);
  Draw(LoadShader(arm, shader).Get(), target, size.texels[0], size.texels[1], {{0, &depth}, {40, &input}});
  return Read(target, 0, 0, size.texels[0], size.texels[1]);
}

void TestFilter() {
  const Texture depth = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
  const auto distance = [](UINT x, UINT y) { return static_cast<float>(PLANE + 0.0004 * x + 0.0003 * y); };
  for (const bool partial : {false, true}) {
    const Size size = SizeOf(4, 3, partial);
    const UINT width = size.texels[0];
    const UINT height = size.texels[1];
    const auto outside = [&](UINT x, UINT y) { return x >= width || y >= height; };
    // A plane: the spread of the filtered AO where the whole window is in view, in fp16 steps (2^-11 from 0.5, 2^-12 below).
    const auto spread = [&](const std::string& arm, const char* shader, UINT margin) {
      double worst = 0.0;
      for (int turn = 0; turn < 6; ++turn) {
        const auto result = Filter(arm, shader, size, [&](UINT x, UINT y) { return Texel{TileValue(x, y, turn), distance(x, y)}; }, depth);
        float low = 2.f, high = -1.f;
        for (UINT y = margin; y < height - margin; ++y) {
          for (UINT x = margin; x < width - margin; ++x) {
            low = std::min(low, result[size_t{y} * width + x][0]);
            high = std::max(high, result[size_t{y} * width + x][0]);
          }
        }
        worst = std::max(worst, (high - low) / (high > 0.5f ? 0x1p-11 : 0x1p-12));
      }
      return worst;
    };
    const double plane = spread("N", "ao_denoise", 4);
    Check(plane <= 1.0, "B2 plane (%s): the tile's spread after the filter %.1f fp16 steps (bar 1)", size.Name().c_str(), plane);
    const double centred = spread("N-M", "ao_denoise", 4);
    Check(centred <= 1.0, "B2 plane, arm N-M's window (%s): %.1f fp16 steps", size.Name().c_str(), centred);
    const double old = spread("O", "ao_denoise", 4);
    Check(old > 1.0, "CONTROL B2 plane, today's 5 x 5 (%s): %.0f fp16 steps", size.Name().c_str(), old);

    // A 6 % step down the middle: each side's result has nothing of the other's AO.
    const UINT middle = width / 2 + 1;
    const auto across = [&](const std::string& arm, const char* shader) {
      size_t changed = 0;
      for (const bool near_side : {true, false}) {
        std::array<std::vector<Texel>, 2> results;
        for (int other = 0; other < 2; ++other) {
          results[other] = Filter(arm, shader, size, [&](UINT x, UINT y) {
            const bool near_texel = x < middle;
            return Texel{near_texel == near_side ? TileValue(x, y, 0) : float(other), static_cast<float>(near_texel ? PLANE : PLANE * 1.06)};
          }, depth);
        }
        for (UINT y = 0; y < height; ++y) {
          for (UINT x = 0; x < width; ++x) {
            if ((x < middle) == near_side) changed += results[0][size_t{y} * width + x] != results[1][size_t{y} * width + x];
          }
        }
      }
      return changed;
    };
    const size_t taps = across("N", "ao_denoise");
    Check(taps == 0, "B2 6 %% step (%s): %zu texels hold something from across it (bar 0)", size.Name().c_str(), taps);
    const size_t without = across("C-depth", "ao_denoise");
    Check(without != 0, "CONTROL B2 step, the filter without its distance test (%s): %zu texels", size.Name().c_str(), without);
    const size_t box = across("K1", "ao_denoise");
    Check(box != 0, "CONTROL B2 step, arm K1's box (%s): %zu texels", size.Name().c_str(), box);

    if (partial) {
      // Old texels past the view: never read.
      const auto stale = [&](bool texture_for_view) {
        std::array<std::vector<Texel>, 2> results;
        for (int old_value = 0; old_value < 2; ++old_value) {
          results[old_value] = Filter("N", "ao_denoise", size, [&](UINT x, UINT y) { return Texel{outside(x, y) ? float(old_value) : TileValue(x, y, 0), distance(x, y)}; }, depth, texture_for_view);
        }
        size_t changed = 0;
        for (size_t i = 0; i < results[0].size(); ++i) changed += results[0][i] != results[1][i];
        return changed;
      };
      const size_t read = stale(false);
      Check(read == 0, "B2 outside the view (%s): %zu texels changed with it (bar 0)", size.Name().c_str(), read);
      const size_t control = stale(true);
      Check(control != 0, "CONTROL B2 the texture's size in the view's place (%s): %zu texels changed", size.Name().c_str(), control);
    }
    // The sky: no tap, and it passes through.
    const auto sky = Filter("N", "ao_denoise", size, [&](UINT x, UINT y) { return (y < height / 2) ? Texel{0.25f, 0.f} : Texel{0.75f, distance(x, y)}; }, depth);
    size_t mixed = 0;
    for (UINT y = 0; y < height; ++y) {
      for (UINT x = 0; x < width; ++x) mixed += sky[size_t{y} * width + x][0] != ((y < height / 2) ? 0.25f : 0.75f);
    }
    Check(mixed == 0, "B2 sky (%s): %zu texels mixed (bar 0)", size.Name().c_str(), mixed);
  }
}

// One lit texel: what each texel around it takes of it is the filter's window, weight by weight.
void TestWindow() {
  constexpr std::array<int, 2> LIT = {1000, 600};
  const Size size = SizeOf(4, 3, false);
  const Texture depth = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
  struct Window {
    const char* arm;
    const char* name;
    std::array<double, 9> weights;  // of the taps -4 to 4, each way
  };
  for (const Window& window : {Window{"N", "4 x 4, texel -1 to 2, all alike", {0, 0, 0, 1, 1, 1, 1, 0, 0}}, Window{"N-M", "1 2 2 2 1 each way", {0, 0, 1, 2, 2, 2, 1, 0, 0}},
                               Window{"K1", "9 x 9", {1, 1, 1, 1, 1, 1, 1, 1, 1}}}) {
    const auto seen = Filter(window.arm, "ao_denoise", size, [&](UINT x, UINT y) { return Texel{float(x == UINT(LIT[0]) && y == UINT(LIT[1])), float(PLANE)}; }, depth);
    double whole = 0.0;
    for (const double weight : window.weights) whole += weight;
    size_t wrong = 0;
    for (int y = -8; y <= 8; ++y) {
      for (int x = -8; x <= 8; ++x) {
        // The texel LIT + (x, y) has the lit one at its tap (-x, -y).
        const double share = (std::max(std::abs(x), std::abs(y)) > 4) ? 0.0 : window.weights[4 - x] * window.weights[4 - y] / (whole * whole);
        wrong += std::abs(seen[size_t(LIT[1] + y) * size.texels[0] + LIT[0] + x][0] - share) > 1e-5;
      }
    }
    Check(wrong == 0, "B2 one lit texel, arm %s (%s): %zu of 289 texels take another share of it (bar 0)", window.arm, window.name, wrong);
  }
}

// Another view than the main one, its corner at texel (1000, 600): no texel finds its surface in the main view's corner, so
// each keeps its own AO (the taps read the main view's part: the host gives such a view no pass).
void TestOtherView() {
  constexpr UINT LEFT = 1000, TOP = 600;
  Size size = SizeOf(4, 3, false);
  const Texture depth = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
  const auto inside = [&](UINT x, UINT y) { return x >= LEFT && x < LEFT + 300 && y >= TOP && y < TOP + 200; };
  const Texture input = MakeAo(size.texture[0], size.texture[1], [&](UINT x, UINT y) { return Texel{TileValue(x, y, 0), inside(x, y) ? 10.f : 20.f}; });
  const Texture target = Make(size.texture[0], size.texture[1], DXGI_FORMAT_R16G16_FLOAT);
  size.pixels[0] = 400, size.pixels[1] = 266, size.texels[0] = 300, size.texels[1] = 200;
  SetFrame(size, {.history = History::NONE});
  for (const char* arm : {"N", "N-M"}) {
    Draw(LoadShader(arm, "ao_denoise").Get(), target, 300, 200, {{0, &depth}, {40, &input}}, LEFT, TOP);
    const auto seen = Read(target, LEFT, TOP, 300, 200);
    size_t not_numbers = 0, changed = 0;
    for (UINT y = 0; y < 200; ++y) {
      for (UINT x = 0; x < 300; ++x) {
        not_numbers += !std::isfinite(seen[size_t{y} * 300 + x][0]);
        changed += seen[size_t{y} * 300 + x][0] != TileValue(LEFT + x, TOP + y, 0);
      }
    }
    Check(not_numbers == 0 && changed == 0, "B2 a view at texel (1000, 600), arm %s: %zu of 60000 texels are not a number, %zu not their own AO (bar 0, 0)", arm, not_numbers, changed);
  }
}

// Arm X: Intel's 3 x 3 closes at the depth's own step (its edges come from the depth, not from the AO's distance): neither side
// has anything of the other's AO, the two columns at the step included.
void TestIntel() {
  const Size size = SizeOf(4, 3, false);
  const UINT middle = size.texels[0] / 2 + 1;
  const int edge = PixelOf(middle, 0, 4, 3, WIDTH);
  const Texture depth = MakeDepth([&](UINT x, UINT) { return DepthOf(static_cast<int>(x) < edge ? PLANE : PLANE * 1.06); });
  for (const char* arm : {"X", "C-open"}) {
    size_t changed = 0, kept = 0;
    for (const bool near_side : {true, false}) {
      std::array<std::vector<Texel>, 2> results;
      for (int other = 0; other < 2; ++other) {
        results[other] = Filter(arm, "ao_xegtao", size, [&](UINT x, UINT y) { return Texel{(x < middle) == near_side ? TileValue(x, y, 0) : float(other), float(PLANE)}; }, depth);
      }
      for (UINT y = 0; y < size.texels[1]; ++y) {
        for (UINT x = 0; x < size.texels[0]; ++x) {
          if ((x < middle) != near_side) continue;
          const size_t at = size_t{y} * size.texels[0] + x;
          changed += results[0][at] != results[1][at];
          kept += results[0][at][0] == TileValue(x, y, 0);
        }
      }
    }
    const bool filters = kept < size_t{size.texels[0]} * size.texels[1] / 2;
    if (arm == std::string("X")) {
      Check(changed == 0 && filters, "R arm X: XeGTAO's 3 x 3 filters, and %zu texels on both sides of a 6 %% depth step hold something from across it (bar 0)", changed);
    } else {
      Check(changed != 0, "CONTROL R arm X with every edge open: %zu texels hold something from across the step", changed);
    }
  }
}

// ------------------------------------------------------------------------------------------------------------------ B3

// The arms' two history passes (arms.tsv `passes`): the next history, then the AO at full size.
struct Passes {
  ComPtr<ID3D11PixelShader> resolve;
  ComPtr<ID3D11PixelShader> upsample;
  bool full_history = false;
  const Texture* unfiltered = nullptr;  // arm N-CU's window

  explicit Passes(const std::string& arm) : resolve(LoadShader(arm, "ao_resolve")), upsample(LoadShader(arm, "ao_upsample")), full_history(arm == "N-F") {}
  [[nodiscard]] Texture MakeHistory(const Size& size) const {
    return full_history ? Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT) : Make(size.texture[0], size.texture[1], DXGI_FORMAT_R16G16_FLOAT);
  }
  void Resolve(const Size& size, const Texture& depth, const Texture& input, const Texture& old, const Texture& next, const Texture* motion = nullptr) const {
    const UINT* extent = full_history ? size.pixels : size.texels;
    Draw(resolve.Get(), next, extent[0], extent[1], {{0, &depth}, {40, &input}, {42, &old}, {43, motion}, {46, unfiltered}});
  }
  void Upsample(const Size& size, const Texture& depth, const Texture& input, const Texture& old, const Texture& next, const Texture& target,
                const Texture* motion = nullptr, const Texture* drawn_motion = nullptr, const Texture* drawn_depth = nullptr) const {
    Draw(upsample.Get(), target, size.pixels[0], size.pixels[1],
         {{0, &depth}, {40, full_history ? &next : &input}, {42, &old}, {43, motion}, {44, drawn_motion}, {45, drawn_depth}, {46, unfiltered}});
  }
};

// What lies in the textures past a 67 % view: another AO on the same surface.
Image InView(const Size& size, Image image, float poison = 1.f, bool full = false) {
  const UINT width = full ? size.pixels[0] : size.texels[0];
  const UINT height = full ? size.pixels[1] : size.texels[1];
  return [=](UINT x, UINT y) {
    const Texel value = image(std::min(x, width - 1), std::min(y, height - 1));
    return (x >= width || y >= height) ? Texel{poison, value[1]} : value;
  };
}

float PlaneDistance(const Size& size, UINT x, UINT y) {
  return static_cast<float>(DistanceOf(size, PixelOf(x, y, size.over, size.under, size.pixels[0]), PixelOf(y, x, size.over, size.under, size.pixels[1]), PLANE));
}

// The tile's signal (d_ao_noise.md 5.1 B3; delta_review\check_clamp2.py's cases): `places` thin things, each closing `closed`
// of the directions within 0.0105 of it. The swing of the filtered AO over the 6 turns, and what the history leaves of it.
struct Signal {
  double swing;
  double ratio;
};

Signal RunSignal(const std::string& arm, const Size& size, const std::vector<double>& places, double closed) {
  const Texture depth = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
  Passes passes(arm);
  std::array<Texture, 6> raws;
  std::array<Texture, 6> filtered;
  SetFrame(size, {.history = History::NONE});
  for (int turn = 0; turn < 6; ++turn) {
    raws[turn] = MakeAo(size.texture[0], size.texture[1], InView(size, [&](UINT x, UINT y) {
                                 const double direction = (4 * (y & 3) + (x & 3) + turn / 6.0) / 16.0;
                                 double value = 1.0;
                                 for (const double place : places) value -= std::abs(direction - place) < 0.0105 ? closed : 0.0;
                                 return Texel{static_cast<float>(std::max(value, 0.0)), PlaneDistance(size, x, y)};
                               }));
    filtered[turn] = Make(size.texture[0], size.texture[1], DXGI_FORMAT_R16G16_FLOAT);
    Draw(LoadShader(arm, "ao_denoise").Get(), filtered[turn], size.texels[0], size.texels[1], {{0, &depth}, {40, &raws[turn]}});
  }
  std::array<Texture, 2> history = {passes.MakeHistory(size), passes.MakeHistory(size)};
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
  constexpr UINT SPAN = 32;
  constexpr int FRAMES = 144, SCORED = 48;
  // The middle of the view and its right lower part.
  const std::array<std::array<UINT, 2>, 2> regions = {{{size.pixels[0] / 2, size.pixels[1] / 2}, {size.pixels[0] - 64, size.pixels[1] - 64}}};
  std::array<std::vector<std::vector<Texel>>, 2> seen;
  for (int frame = 0; frame < FRAMES; ++frame) {
    SetFrame(size, {.history = frame == 0 ? History::NONE : History::KNOWN});
    passes.unfiltered = &raws[frame % 6];
    const Texture& old = history[frame & 1];
    const Texture& next = history[(frame & 1) ^ 1];
    if (frame >= FRAMES - SCORED || passes.full_history) {
      if (passes.full_history) passes.Resolve(size, depth, filtered[frame % 6], old, next);
      passes.Upsample(size, depth, filtered[frame % 6], old, next, target);
      for (size_t region = 0; region < regions.size() && frame >= FRAMES - SCORED; ++region) {
        seen[region].push_back(Read(target, regions[region][0], regions[region][1], SPAN, SPAN));
      }
    }
    if (!passes.full_history) passes.Resolve(size, depth, filtered[frame % 6], old, next);
  }
  const auto deviation = [](const std::vector<double>& values) {
    double sum = 0.0, squares = 0.0;
    for (const double value : values) sum += value, squares += value * value;
    return std::sqrt(std::max(squares / values.size() - (sum / values.size()) * (sum / values.size()), 0.0));
  };
  std::vector<double> before;
  double low = 2.0, high = -1.0;
  for (int turn = 0; turn < 6; ++turn) {
    before.push_back(Read(filtered[turn], size.texels[0] / 2, size.texels[1] / 2, 1, 1)[0][0]);
    low = std::min(low, before.back()), high = std::max(high, before.back());
  }
  double worst = 0.0;
  for (const auto& region : seen) {
    double sum = 0.0;
    for (size_t pixel = 0; pixel < size_t{SPAN} * SPAN; ++pixel) {
      std::vector<double> values;
      for (const auto& frame : region) values.push_back(frame[pixel][0]);
      sum += deviation(values);
    }
    worst = std::max(worst, sum / (double{SPAN} * SPAN));
  }
  return {high - low, worst / deviation(before)};
}

const std::vector<double> ONE_THING = {0.40};
const std::vector<double> TWO_THINGS = {0.40, 0.40 + 4.0 / 16.0};
const std::vector<double> THREE_THINGS = {0.15, 0.15 + 4.0 / 16.0, 0.15 + 9.0 / 16.0};

void TestSignal() {
  for (const bool partial : {false, true}) {
    for (const Size& size : {SizeOf(1, 1, partial), SizeOf(4, 3, partial)}) {
      for (const char* arm : {"N", "N-C", "N-CU", "Nstar"}) {
        const Signal signal = RunSignal(arm, size, ONE_THING, 0.8);
        Check(signal.ratio <= 0.11, "B3 six turns, arm %s (%s): a swing of %.3f keeps %.3f of itself (bar 0.11)", arm, size.Name().c_str(), signal.swing, signal.ratio);
      }
    }
  }
  // The shipped clamp (Nstar's; N-C's is NR11's 1.5) is NRD's 1.1 sigma (NRDSettings.h:301; ruling_ao2.md Z5); its floor is
  // ours (OURS-2), for this.
  for (const bool partial : {false, true}) {
    for (const Size& size : {SizeOf(1, 1, partial), SizeOf(4, 3, partial)}) {
      const Signal bare = RunSignal("C-floor", size, ONE_THING, 0.8);
      Check(bare.ratio > 0.11, "CONTROL B3 six turns, Nstar's clamp without its floor (%s): a swing of %.3f keeps %.3f", size.Name().c_str(), bare.swing, bare.ratio);
    }
  }
  const Size size = SizeOf(1, 1, false);
  const Signal control = RunSignal("C-sigma", size, ONE_THING, 0.8);
  Check(control.ratio > 0.11, "CONTROL B3 the clamp at mean +- 1 sigma of the filtered AO: a swing of %.3f keeps %.3f", control.swing, control.ratio);
  // A window that never moves the history leaves RTXPT's 0.9 history's own gain, and of any signal over the 6 turns that is
  // at most its first harmonic's, 0.1 / |1 - 0.9 e^(-i pi / 3)| = 0.105: the bar of one thing above. The unfiltered AO's
  // window is wide enough for that where the 16 texels see two or three things; the filtered AO's is not (N-C, the control).
  for (const char* arm : {"N", "N-C", "N-CU"}) {
    const Signal two = RunSignal(arm, size, TWO_THINGS, 0.8);
    const Signal three = RunSignal(arm, size, THREE_THINGS, 0.8);
    if (std::strcmp(arm, "N-CU") == 0) {
      Check(two.ratio <= 0.11 && three.ratio <= 0.11, "B3 six turns over two and three things, arm N-CU: a swing of %.3f keeps %.3f, one of %.3f keeps %.3f (bar 0.11)", two.swing, two.ratio,
            three.swing, three.ratio);
      continue;
    }
    if (std::strcmp(arm, "N-C") == 0) {
      Check(three.ratio > 0.11, "CONTROL B3 six turns over three things, the window of the filtered AO (arm N-C): a swing of %.3f keeps %.3f", three.swing, three.ratio);
    }
    std::printf("     B3 reported, no bar, arm %s: a swing of %.3f keeps %.3f, one of %.3f keeps %.3f\n", arm, two.swing, two.ratio, three.swing, three.ratio);
  }
}

// An old AO 0.5 off this frame's: the frames until it is under 0.05 everywhere (61: not within 60).
int FramesToSettle(const std::string& arm, const Size& size) {
  const Texture depth = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
  const Passes passes(arm);
  const Texture input = MakeAo(size.texture[0], size.texture[1], InView(size, [&](UINT x, UINT y) { return Texel{0.4f, PlaneDistance(size, x, y)}; }));
  std::array<Texture, 2> history = {
      MakeAo(size.texture[0], size.texture[1], InView(size, [&](UINT x, UINT y) { return Texel{0.9f, PlaneDistance(size, x, y)}; })), passes.MakeHistory(size)};
  const std::array<Texture, 2> targets = {passes.MakeHistory(size), passes.MakeHistory(size)};
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
  SetFrame(size, {});
  for (int frame = 1; frame <= 60; ++frame) {
    const Texture& old = (frame == 1) ? history[0] : targets[frame & 1];
    const Texture& next = targets[(frame & 1) ^ 1];
    passes.Resolve(size, depth, input, old, next);
    passes.Upsample(size, depth, input, old, next, target);
    const auto seen = Read(target, size.pixels[0] - 200, size.pixels[1] - 200, 200, 200);
    if (std::ranges::all_of(seen, [](const Texel& texel) { return std::abs(texel[0] - 0.4f) < 0.05f; })) return frame;
  }
  return 61;
}

void TestSettle() {
  for (const bool partial : {false, true}) {
    for (const Size& size : {SizeOf(1, 1, partial), SizeOf(4, 3, partial)}) {
      const int plain = FramesToSettle("N", size);
      const int clamped = FramesToSettle("N-C", size);
      Check(plain <= 22 && clamped <= 22, "B3 an old value 0.5 off (%s): under 0.05 after %d frames, with the clamp %d (bar 22)", size.Name().c_str(), plain, clamped);
    }
  }
  const int control = FramesToSettle("K2", SizeOf(1, 1, false));
  Check(control > 22, "CONTROL B3 share 0.99: %s%d frames", control > 60 ? "> " : "", std::min(control, 60));
}

// A line one pixel wide every 96 pixels, drawn with Halton (2, 3) jitter by a still camera (fold_1219\check_motion.py): its
// peak in the output's mean over 80 frames, the least of two places in the view; `history` false: the upsample alone.
double LinePeak(const std::string& arm, const Size& size, bool history, bool jittered_cameras = false) {
  constexpr UINT PERIOD = 96;
  const auto scene = [](double x) { return std::max(0.0, 1.0 - std::abs(std::fmod(x + 4.0 * PERIOD, double{PERIOD}) - 48.5)); };
  const Texture depth = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
  const Passes passes(arm);
  const bool todays_place = arm == "N-U";
  std::array<Texture, 8> inputs;
  for (int phase = 0; phase < 8; ++phase) {
    inputs[phase] = MakeAo(size.texture[0], size.texture[1], InView(size, [&, jitter = Jitter(phase)](UINT x, UINT y) {
                             const double pixel = todays_place ? std::floor(x * double(size.over) / size.under + 0.5) : PixelOf(x, y, size.over, size.under, size.pixels[0]);
                             return Texel{static_cast<float>(scene(pixel + 0.5 - jitter[0])), PlaneDistance(size, x, y)};
                           }, 0.5f));
  }
  std::array<Texture, 2> histories = {passes.MakeHistory(size), passes.MakeHistory(size)};
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
  const int frames = history ? 160 : 8;
  const int scored = history ? 80 : 8;
  const std::array<UINT, 2> places = {24, (size.pixels[0] / PERIOD - 1) * PERIOD + 24};
  std::array<std::array<double, 48>, 2> profiles = {};
  Eye before = {};
  for (int frame = 0; frame < frames; ++frame) {
    Eye now = {};
    now.jitter = Jitter(frame);
    SetFrame(size, {.now = now, .before = before, .history = (history && frame > 0) ? History::KNOWN : History::NONE, .jittered_cameras = jittered_cameras});
    const Texture& old = histories[frame & 1];
    const Texture& next = histories[(frame & 1) ^ 1];
    passes.Resolve(size, depth, inputs[frame % 8], old, next);
    if (frame >= frames - scored) {
      if (todays_place) {  // its upsample reads the new history
        Draw(passes.upsample.Get(), target, size.pixels[0], size.pixels[1], {{0, &depth}, {40, &next}});
      } else {
        passes.Upsample(size, depth, inputs[frame % 8], old, next, target);
      }
      for (size_t place = 0; place < places.size(); ++place) {
        const auto seen = Read(target, places[place], 24, 48, 48);
        for (size_t i = 0; i < seen.size(); ++i) profiles[place][i % 48] += seen[i][0] / (48.0 * scored);
      }
    }
    before = now;
  }
  return std::min(std::ranges::max(profiles[0]), std::ranges::max(profiles[1]));
}

void TestLine() {
  for (const bool partial : {false, true}) {
    const Size full = SizeOf(1, 1, partial);
    const double alone = LinePeak("N", full, false);
    const double held = LinePeak("N", full, true);
    Check(std::abs(held - alone) <= 0.005 && std::abs(alone - 0.758) <= 0.005, "B3 still camera + jitter (%s): a one-pixel line's peak %.3f, without history %.3f (bar: within 0.005, both 0.758)",
          full.Name().c_str(), held, alone);
    for (const Size& size : {SizeOf(4, 3, partial), SizeOf(2, 1, partial)}) {
      const double full_alone = LinePeak("N-F", size, false);
      const double full_held = LinePeak("N-F", size, true);
      Check(std::abs(full_held - full_alone) <= 0.005, "B3 the same, the history at full size (arm N-F, %s): %.3f, without history %.3f (bar 0.005)", size.Name().c_str(), full_held, full_alone);
      const double model = (size.over == 4) ? 0.523 : 0.156;
      const double smaller = LinePeak("N", size, true);
      Check(std::abs(smaller - model) <= 0.01, "B3 the same, the history at the AO's size (%s): %.3f, the model of RTXPT's lines %.3f (bar 0.01)", size.Name().c_str(), smaller, model);
    }
  }
  const Size full = SizeOf(1, 1, false);
  const double control = LinePeak("N", full, true, true);
  Check(std::abs(control - 0.758) > 0.005, "CONTROL B3 motion from the cameras as drawn, as today: peak %.3f (the model: 0.356)", control);
  const Size size = SizeOf(4, 3, false);
  std::printf("     B3 reported, no bar, arm N-U (3/4): %.3f, without history %.3f (a still texel reads itself)\n", LinePeak("N-U", size, true), LinePeak("N-U", size, false));
}

// One frame on a history whose every texel tells its place.
void TestMotion() {
  // Both projections of a point and the motion between them as `precise` instructions (D3D11.3 functional spec 22.3.2):
  // only the code can tell that no driver may refactor them. From b11's first row the motion reads to
  // the view's size (c9): arm N's two kinds each project twice (12 dp4, 2 div); the shipped form (V16) picks each kind's
  // rows with movc on one path, its own inverse first (4 + 3 + 3 dp4, 3 div).
  for (const std::string pass : {"N\\ao_resolve", "N\\ao_upsample", "shipped\\ao_resolve", "shipped\\ao_upsample"}) {
    const bool one_path = pass.starts_with("shipped");
    const std::vector<char> code = ReadPass(arms_root + "\\" + pass + ".cso");
    ComPtr<ID3DBlob> listing;
    Require(D3DDisassemble(code.data(), code.size(), 0, nullptr, &listing), pass.c_str());
    std::istringstream lines(std::string(static_cast<const char*>(listing->GetBufferPointer()), listing->GetBufferSize()));
    size_t projections = 0, divisions = 0, loose = 0;
    bool inside = false;
    for (std::string line; std::getline(lines, line);) {
      inside = inside || line.find("cb11[0]") != std::string::npos || line.find("cb11[11]") != std::string::npos;
      if (!inside) continue;
      std::istringstream words(line);
      std::string operation;
      words >> operation;
      projections += operation == "dp4";
      divisions += operation == "div";
      const bool rounds = operation == "dp4" || operation == "div" || operation == "add" || operation == "mul" || operation == "mad";
      loose += rounds && line.find("[precise") == std::string::npos;
      if (line.find("cb11[9]") != std::string::npos) break;
    }
    Check(projections >= (one_path ? 10u : 12u) && divisions >= (one_path ? 3u : 2u) && loose == 0,
          "B3 the motion's code, %s: %zu dp4 and %zu div, %zu instructions a driver may fuse (bar 0)", pass.c_str(), projections, divisions, loose);
  }

  constexpr std::array<UINT, 4> BOX = {1300, 700, 260, 180};  // left, top, width, height: where the box is now
  constexpr std::array<int, 2> MOVED = {-7, 3};                // previous - current, in pixels
  constexpr double BOX_PLANE = 15.0;
  const auto in_box = [&](int x, int y) { return x >= int(BOX[0]) && x < int(BOX[0] + BOX[2]) && y >= int(BOX[1]) && y < int(BOX[1] + BOX[3]); };
  const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
  const Texture flat = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
  for (const bool partial : {false, true}) {
    const Size size = SizeOf(1, 1, partial);
    const Passes passes("N");
    const auto plane_distance = [&](UINT x, UINT y, double z) { return static_cast<float>(DistanceOf(size, x, y, z)); };
    const Texture black = MakeAo(WIDTH, HEIGHT, [&](UINT x, UINT y) { return Texel{0.f, plane_distance(x, y, PLANE)}; }, true);

    // A still camera under jitter: exactly the pixel's own old texel, on every pixel of a checkerboard.
    const Texture checkers = MakeAo(WIDTH, HEIGHT, [&](UINT x, UINT y) { return Texel{float((x ^ y) & 1), plane_distance(x, y, PLANE)}; }, true);
    size_t moved = 0;
    for (int frame = 0; frame < 8; ++frame) {
      Eye now = {}, before = {};
      now.jitter = Jitter(frame);
      before.jitter = Jitter(frame + 7);
      SetFrame(size, {.now = now, .before = before});
      passes.Upsample(size, flat, black, checkers, checkers, target);
      const auto seen = Read(target, 0, 0, size.pixels[0], size.pixels[1]);
      for (UINT y = 0; y < size.pixels[1]; ++y) {
        for (UINT x = 0; x < size.pixels[0]; ++x) moved += seen[size_t{y} * size.pixels[0] + x][0] != (((x ^ y) & 1) != 0 ? 0.9f : 0.f);
      }
    }
    Check(moved == 0, "B3 a still camera under jitter (%s): %zu pixels read anything but their own old texel, 8 frames (bar 0)", size.Name().c_str(), moved);

    // The box moved by itself; the camera still, moving, jittered.
    const Texture depth = MakeDepth([&](UINT x, UINT y) { return DepthOf(in_box(x, y) ? BOX_PLANE : PLANE); });
    const Texture input = MakeAo(WIDTH, HEIGHT, [&](UINT x, UINT y) { return Texel{0.f, plane_distance(x, y, in_box(x, y) ? BOX_PLANE : PLANE)}; }, true);
    std::vector<std::array<uint32_t, 2>> motion(size_t{WIDTH} * HEIGHT);
    std::vector<Texel> drawn(size_t{WIDTH} * HEIGHT);
    std::vector<float> drawn_depth(size_t{WIDTH} * HEIGHT);
    for (UINT y = BOX[1]; y < BOX[1] + BOX[3]; ++y) {
      for (UINT x = BOX[0]; x < BOX[0] + BOX[2]; ++x) {
        const float box_depth = DepthOf(BOX_PLANE);
        const uint32_t halves = DirectX::PackedVector::XMConvertFloatToHalf(float(MOVED[0])) | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(float(MOVED[1]))} << 16);
        motion[size_t{y} * WIDTH + x] = {halves, std::bit_cast<uint32_t>(box_depth)};
        drawn[size_t{y} * WIDTH + x] = {float(MOVED[0]), float(MOVED[1])};
        drawn_depth[size_t{y} * WIDTH + x] = box_depth;
      }
    }
    const Texture redrawn = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_UINT, motion.data(), 8);
    const Texture in_draw = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT, drawn.data(), 8);
    const Texture in_draw_depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, drawn_depth.data(), 4);
    // The old picture: a ramp that tells a place to 1e-3 pixel, the box where it was.
    const auto ramp = [](double x, double y) { return 0.1 + 0.4 * x / WIDTH + 0.4 * y / HEIGHT; };
    const Texture old = MakeAo(WIDTH, HEIGHT, InView(size, [&](UINT x, UINT y) {
                                 const bool box = in_box(int(x) - MOVED[0], int(y) - MOVED[1]);
                                 return Texel{static_cast<float>(box ? ramp(x * 3 % WIDTH, y * 5 % HEIGHT) : ramp(x, y)), plane_distance(x, y, box ? BOX_PLANE : PLANE)};
                               }, 1.f, true), true);
    struct Case {
      const char* name;
      bool moving, jittered;
      int source;  // 0 drawn again, 1 the game's own draw, 2 none bound
    };
    for (const Case& test : {Case{"camera still", false, false, 0}, Case{"camera moving", true, false, 0}, Case{"camera moving, jittered", true, true, 0}, Case{"camera still, in-draw motion", false, false, 1},
                             Case{"object motion not bound", false, false, 2}}) {
      Eye now = {}, before = {};
      if (test.moving) {
        before.position[0] -= 0.05;
        before.position[1] += 0.02;
      }
      if (test.jittered) {
        now.jitter = Jitter(3);
        before.jitter = Jitter(2);
      }
      SetFrame(size, {.now = now, .before = before, .object_motion = true});
      passes.Upsample(size, depth, input, old, old, target, (test.source == 0 ? &redrawn : nullptr), (test.source == 1 ? &in_draw : nullptr), (test.source == 1 ? &in_draw_depth : nullptr));
      const auto seen = Read(target, 0, 0, size.pixels[0], size.pixels[1]);
      size_t wrong = 0;
      double worst = 0.0;  // the plane's place, in pixels
      // The plane's motion: the camera's step over the plane's width.
      const double per_metre = size.pixels[1] / (2.0 * std::tan(0.5 * FIELD_OF_VIEW) * PLANE);
      const double step_x = (now.position[0] - before.position[0]) * per_metre;
      const double step_y = -(now.position[1] - before.position[1]) * per_metre;
      for (UINT y = 0; y < size.pixels[1]; ++y) {
        for (UINT x = 0; x < size.pixels[0]; ++x) {
          const float value = seen[size_t{y} * size.pixels[0] + x][0];
          if (in_box(x, y)) {
            const UINT old_x = x + MOVED[0];
            const UINT old_y = y + MOVED[1];
            wrong += std::abs(value - 0.9 * ramp(old_x * 3 % WIDTH, old_y * 5 % HEIGHT)) > 1e-6;
          } else if (std::abs(int(x) - int(BOX[0] + BOX[2] / 2)) > 400 && x > 60 && y > 60 && x + 60 < size.pixels[0] && y + 60 < size.pixels[1]) {
            worst = std::max(worst, std::abs(value - 0.9 * ramp(x + step_x, y + step_y)) / (0.9 * 0.4 / WIDTH));
          }
        }
      }
      if (test.source == 2) {
        Check(wrong != 0, "CONTROL B3 %s (%s): %zu of the moved box's pixels read another texel", test.name, size.Name().c_str(), wrong);
      } else {
        Check(wrong == 0 && worst < 0.05, "B3 a moved box, %s (%s): %zu of its pixels read anything but their own old texel (bar 0); the plane behind it within %.4f pixel (bar 0.05)", test.name,
              size.Name().c_str(), wrong, worst);
      }
    }

    // The clamp: on every pixel whose own motion is unknown, on no other.
    const Texture light = MakeAo(WIDTH, HEIGHT, [&](UINT x, UINT y) { return Texel{0.2f, plane_distance(x, y, in_box(x, y) ? BOX_PLANE : PLANE)}; }, true);
    const Texture stale = MakeAo(WIDTH, HEIGHT, [&](UINT x, UINT y) { return Texel{0.9f, plane_distance(x, y, in_box(int(x) - MOVED[0], int(y) - MOVED[1]) ? BOX_PLANE : PLANE)}; }, true);
    for (const bool known : {true, false}) {
      const Passes clamped("N-C");
      SetFrame(size, {.object_motion = known});
      clamped.Upsample(size, depth, light, stale, stale, target, &redrawn);
      const auto seen = Read(target, 0, 0, size.pixels[0], size.pixels[1]);
      size_t wrong = 0;
      for (UINT y = 2; y + 2 < size.pixels[1]; ++y) {
        for (UINT x = 2; x + 2 < size.pixels[0]; ++x) {
          const bool own = in_box(x, y);
          // Without object motion the box's old place around it holds another surface: this frame's alone there.
          if (!known && (std::abs(int(x) - int(BOX[0])) < 12 || std::abs(int(x) - int(BOX[0] + BOX[2])) < 12 || std::abs(int(y) - int(BOX[1])) < 12 || std::abs(int(y) - int(BOX[1] + BOX[3])) < 12)) continue;
          if (known && !own && in_box(int(x) - MOVED[0], int(y) - MOVED[1])) continue;  // newly seen
          const double expected = (known && own) ? 0.2 + 0.9 * 0.7 : 0.2 + 0.9 * 0.05;
          wrong += std::abs(seen[size_t{y} * size.pixels[0] + x][0] - expected) > 1e-4;
        }
      }
      Check(wrong == 0, "B3 the clamp (arm N-C, %s), object motion %s: %zu pixels held or let go wrongly (bar 0)", size.Name().c_str(), known ? "known" : "off", wrong);
    }

    // The box's motion drawn again but not known (its stored depth negative, motion.hlsli MOTION_NOT_KNOWN): the camera's
    // motion and the clamp, the picture without object motion bit for bit (brief 12-20 10:0x). Arm Nstar took it as known.
    std::vector<std::array<uint32_t, 2>> unknown = motion;
    for (auto& texel : unknown) {
      if (texel[1] != 0u) texel[1] = std::bit_cast<uint32_t>(-std::bit_cast<float>(texel[1]));
    }
    const Texture not_known = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_UINT, unknown.data(), 8);
    const auto differ_unbound = [&](const char* arm) {
      const Passes passes_of(arm);
      SetFrame(size, {.object_motion = true});
      passes_of.Upsample(size, depth, light, old, old, target, &not_known);
      const auto with_word = Read(target, 0, 0, size.pixels[0], size.pixels[1]);
      passes_of.Upsample(size, depth, light, old, old, target);
      const auto without = Read(target, 0, 0, size.pixels[0], size.pixels[1]);
      size_t differ = 0;
      for (size_t i = 0; i < with_word.size(); ++i) differ += with_word[i] != without[i];
      return differ;
    };
    const size_t shipped_unknown = differ_unbound("shipped");
    const size_t star_unknown = differ_unbound("Nstar");
    Check(shipped_unknown == 0, "B3 motion not known (shipped, %s): %zu pixels differ from the picture without object motion (bar 0)", size.Name().c_str(), shipped_unknown);
    Check(star_unknown > 0, "CONTROL B3 motion not known taken as known (arm Nstar, %s): %zu pixels differ", size.Name().c_str(), star_unknown);

    // Everywhere else the shipped history is N*'s: its resolve's history and its upsample's picture are arm Nstar's, bit
    // for bit, with the box's motion drawn again, drawn by the game, or not bound; the camera moving and jittered.
    const auto history_and_picture = [&](const char* arm, int source) {
      const Passes passes_of(arm);
      const Texture next = passes_of.MakeHistory(size);
      passes_of.Resolve(size, depth, input, old, next, (source == 0 ? &redrawn : nullptr));
      passes_of.Upsample(size, depth, input, old, next, target, (source == 0 ? &redrawn : nullptr), (source == 1 ? &in_draw : nullptr), (source == 1 ? &in_draw_depth : nullptr));
      std::vector<Texel> seen = Read(next);
      const auto picture = Read(target, 0, 0, size.pixels[0], size.pixels[1]);
      seen.insert(seen.end(), picture.begin(), picture.end());
      return seen;
    };
    size_t star_differ = 0;
    size_t unclamped = 0;
    for (const int source : {0, 1, 2}) {
      Eye now = {}, before = {};
      before.position[0] -= 0.05;
      before.position[1] += 0.02;
      now.jitter = Jitter(3);
      before.jitter = Jitter(2);
      SetFrame(size, {.now = now, .before = before, .object_motion = true});
      const auto shipped = history_and_picture("shipped", source);
      const auto star = history_and_picture("Nstar", source);
      const auto plain = history_and_picture("N", source);
      for (size_t i = 0; i < shipped.size(); ++i) {
        star_differ += shipped[i] != star[i];
        unclamped += shipped[i] != plain[i];
      }
    }
    Check(star_differ == 0, "B3 shipped = N*'s history (%s): the resolve's history and the upsample's picture, the box's motion known, the game's, not bound: %zu texels differ from Nstar's (bar 0)",
          size.Name().c_str(), star_differ);
    Check(unclamped > 0, "CONTROL B3 the same against arm N (no clamp, %s): %zu texels differ", size.Name().c_str(), unclamped);

    // Every reset: this frame's AO, bit for bit.
    const Texture noise = MakeAo(WIDTH, HEIGHT, [&](UINT x, UINT y) { return Texel{TileValue(x, y, 1), plane_distance(x, y, PLANE)}; });
    const auto shade = [&](const Frame& frame, const Texture& history) {
      SetFrame(size, frame);
      passes.Upsample(size, flat, noise, history, history, target);
      return Read(target, 0, 0, size.pixels[0], size.pixels[1]);
    };
    const auto expected = shade({.history = History::NONE}, old);
    size_t own_value = 0;
    for (UINT y = 0; y < size.pixels[1]; ++y) {
      for (UINT x = 0; x < size.pixels[0]; ++x) own_value += expected[size_t{y} * size.pixels[0] + x][0] != TileValue(x, y, 1);
    }
    Check(own_value == 0, "B3 no history that counts (first frame, a gap, a row or RR toggled, a new size, a cut: ao_history 0, %s): %zu pixels differ from this frame's AO (bar 0)", size.Name().c_str(), own_value);
    const Texture farther = MakeAo(WIDTH, HEIGHT, [&](UINT x, UINT y) { return Texel{0.9f, plane_distance(x, y, PLANE * 1.2)}; }, true);
    const auto unseen = shade({}, farther);
    size_t changed = 0;
    for (size_t i = 0; i < unseen.size(); ++i) changed += unseen[i] != expected[i];
    Check(changed == 0, "B3 newly seen (the old distance 20 %% off, %s): %zu pixels differ from this frame's AO (bar 0)", size.Name().c_str(), changed);
    // The camera moved right by about 100 pixels: the view's right side was off the screen; the texture goes on there at 67 %.
    Frame side = {};
    side.before.position[0] -= 100.5 / (size.pixels[1] / (2.0 * std::tan(0.5 * FIELD_OF_VIEW) * PLANE));
    const Texture same = MakeAo(WIDTH, HEIGHT, [&](UINT x, UINT y) { return Texel{0.9f, plane_distance(std::min(x, size.pixels[0] - 1), y, PLANE)}; }, true);
    const auto off = shade(side, same);
    size_t off_screen = 0, on_screen = 0;
    for (UINT y = 0; y < size.pixels[1]; ++y) {
      for (UINT x = 0; x < size.pixels[0]; ++x) {
        const size_t at = size_t{y} * size.pixels[0] + x;
        if (x >= size.pixels[0] - 100) off_screen += off[at] != expected[at];
        if (x < size.pixels[0] - 102) on_screen += off[at] == expected[at];
      }
    }
    Check(off_screen == 0 && on_screen == 0, "B3 off the screen (%s): %zu pixels that were not in view differ from this frame's AO, %zu that were have no history (bar 0, 0)", size.Name().c_str(), off_screen, on_screen);

    // The game's own cameras (no jitter in the host): the same picture as the cameras handed over.
    Frame walk = {};
    walk.before.position[0] -= 0.05;
    walk.before.yaw = 0.002;
    const auto known = shade(walk, old);
    walk.history = History::GAME;
    const auto game = shade(walk, old);
    size_t other = 0;
    for (size_t i = 0; i < known.size(); ++i) other += known[i] != game[i];
    Check(other == 0, "B3 the kept camera (b10) in a host without jitter (%s): %zu pixels differ from the handed-over cameras' (bar 0)", size.Name().c_str(), other);
  }
}

// Today's place: a still texel reads itself, so one whose own history was another surface has none (no neighbour's instead).
void TestStillTexel() {
  for (const bool partial : {false, true}) {
    for (const Size& size : {SizeOf(4, 3, partial), SizeOf(2, 1, partial)}) {
      const Texture depth = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
      const double scale = double(size.over) / size.under;
      const auto own = [&](UINT x, UINT y) { return static_cast<float>(DistanceOf(size, x * scale, y * scale, PLANE)); };
      const auto other_surface = [](UINT x, UINT y) { return x % 4 == 1 && y % 4 == 1; };  // the texel itself; its neighbours are its surface
      const Texture input = MakeAo(size.texture[0], size.texture[1], [&](UINT x, UINT y) { return Texel{0.4f, own(x, y)}; }, true);
      const Texture old = MakeAo(size.texture[0], size.texture[1], [&](UINT x, UINT y) { return Texel{0.9f, own(x, y) * (other_surface(x, y) ? 1.5f : 1.f)}; }, true);
      const Texture target = Make(size.texture[0], size.texture[1], DXGI_FORMAT_R32G32_FLOAT);
      const auto count = [&](const char* arm, bool others) {
        SetFrame(size, {});
        Draw(LoadShader(arm, "ao_resolve").Get(), target, size.texels[0], size.texels[1], {{0, &depth}, {40, &input}, {42, &old}});
        const auto seen = Read(target, 0, 0, size.texels[0], size.texels[1]);
        size_t wrong = 0;
        for (UINT y = 1; y + 1 < size.texels[1]; ++y) {
          for (UINT x = 1; x + 1 < size.texels[0]; ++x) {
            if (other_surface(x, y) == others) wrong += std::abs(seen[size_t{y} * size.texels[0] + x][0] - (others ? 0.4f : 0.85f)) > 1e-4f;
          }
        }
        return wrong;
      };
      const size_t foreign = count("N-U", true);
      const size_t lost = count("N-U", false);
      Check(foreign == 0 && lost == 0, "B3 a still texel, arm N-U (%s): %zu whose own history is another surface take a neighbour's, %zu others lose their own (bar 0, 0)", size.Name().c_str(), foreign, lost);
      if (size.over == 4) {
        const size_t any = count("C-weight", true);
        Check(any != 0, "CONTROL B3 a still texel, any weight counts (%s): %zu take a neighbour's", size.Name().c_str(), any);
      }
    }
  }
}

// A moving, jittered camera below Full: where the history is read, in the picture and in the next history. The old AO is a
// ramp along x, then along y (one over both would let an error in x hide one in y).
void TestMovingCamera() {
  const Texture depth = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
  constexpr double SLOPE = 0.8 / WIDTH;
  for (const bool partial : {false, true}) {
    for (const Size& size : {SizeOf(4, 3, partial), SizeOf(2, 1, partial)}) {
      for (const char* arm : {"N", "N-F"}) {
        const Passes passes(arm);
        const double scale = double(size.over) / size.under;
        const Texture input = MakeAo(size.texture[0], size.texture[1], [&](UINT x, UINT y) { return Texel{0.f, PlaneDistance(size, x, y)}; }, true);
        std::array<Texture, 2> olds;
        for (int axis = 0; axis < 2; ++axis) {
          const auto along = [axis](UINT x, UINT y) { return (axis == 0 ? x : y) + 0.5; };
          olds[axis] = passes.full_history ? MakeAo(WIDTH, HEIGHT, [&](UINT x, UINT y) { return Texel{float(0.1 + SLOPE * along(x, y)), float(DistanceOf(size, x, y, PLANE))}; }, true)
                                           : MakeAo(size.texture[0], size.texture[1], [&](UINT x, UINT y) { return Texel{float(0.1 + SLOPE * scale * along(x, y)), PlaneDistance(size, x, y)}; }, true);
        }
        const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
        const Texture next = Make(passes.full_history ? WIDTH : size.texture[0], passes.full_history ? HEIGHT : size.texture[1], DXGI_FORMAT_R32G32_FLOAT);
        Eye now = {}, before = {};
        before.position[0] -= 0.05;
        before.position[1] += 0.02;
        now.jitter = Jitter(3);
        before.jitter = Jitter(2);
        const double per_metre = size.pixels[1] / (2.0 * std::tan(0.5 * FIELD_OF_VIEW) * PLANE);
        const std::array<double, 2> step = {0.05 * per_metre, 0.02 * per_metre};
        // The old places' worst distance from the right one, in pixels along x and y.
        const auto error = [&](bool jittered_cameras) {
          std::array<double, 2> worst = {};
          SetFrame(size, {.now = now, .before = before, .object_motion = true, .jittered_cameras = jittered_cameras});
          for (int axis = 0; axis < 2; ++axis) {
            passes.Resolve(size, depth, input, olds[axis], next);
            passes.Upsample(size, depth, input, olds[axis], next, target);
            const auto judge = [&](float value, double pixel) { worst[axis] = std::max(worst[axis], std::abs(value / 0.9 - 0.1 - SLOPE * (pixel + 0.5 + step[axis])) / SLOPE); };
            const auto seen = Read(target, 0, 0, size.pixels[0], size.pixels[1]);
            for (UINT y = 60; y + 60 < size.pixels[1]; ++y) {
              for (UINT x = 60; x + 60 < size.pixels[0]; ++x) judge(seen[size_t{y} * size.pixels[0] + x][0], axis == 0 ? x : y);
            }
            if (passes.full_history) continue;
            const auto texels = Read(next, 0, 0, size.texels[0], size.texels[1]);
            for (UINT y = 60; y + 60 < size.texels[1]; ++y) {
              for (UINT x = 60; x + 60 < size.texels[0]; ++x) {
                judge(texels[size_t{y} * size.texels[0] + x][0], axis == 0 ? PixelOf(x, y, size.over, size.under, size.pixels[0]) : PixelOf(y, x, size.over, size.under, size.pixels[1]));
              }
            }
          }
          return worst;
        };
        const auto right = error(false);
        const auto drawn = error(true);
        Check(right[0] < 0.05 && right[1] < 0.05, "B3 a moving, jittered camera (%.2f, %.2f pixels), arm %s (%s): the old places within %.4f, %.4f pixel (bar 0.05)", step[0], step[1], arm,
              size.Name().c_str(), right[0], right[1]);
        Check(drawn[0] >= 0.05 && drawn[1] >= 0.05, "CONTROL B3 the same by the cameras as drawn, arm %s (%s): %.3f, %.3f pixel off", arm, size.Name().c_str(), drawn[0], drawn[1]);
      }
    }
  }
}

// One body for the history's texel and for the picture: each texel of the new history is the picture at the texel's pixel.
void TestOneBody() {
  for (const bool partial : {false, true}) {
    for (const Size& size : {SizeOf(4, 3, partial), SizeOf(2, 1, partial), SizeOf(4, 1, partial)}) {
      const Passes passes("N-C");
      const Texture depth = MakeDepth([](UINT, UINT) { return DepthOf(PLANE); });
      const auto image = [&](int turn) {
        return MakeAo(size.texture[0], size.texture[1], InView(size, [&, turn](UINT x, UINT y) { return Texel{TileValue(x + turn, y * 3, turn), PlaneDistance(size, x, y)}; }));
      };
      const Texture input = image(2);
      const Texture old = image(4);
      const Texture next = Make(size.texture[0], size.texture[1], DXGI_FORMAT_R32G32_FLOAT);
      const Texture target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
      Frame walk = {};
      walk.before.position[0] -= 0.03;
      SetFrame(size, walk);
      passes.Resolve(size, depth, input, old, next);
      passes.Upsample(size, depth, input, old, next, target);
      const auto history = Read(next, 0, 0, size.texels[0], size.texels[1]);
      const auto picture = Read(target, 0, 0, size.pixels[0], size.pixels[1]);
      size_t differ = 0;
      for (UINT y = 0; y < size.texels[1]; ++y) {
        for (UINT x = 0; x < size.texels[0]; ++x) {
          const size_t pixel = size_t(PixelOf(y, x, size.over, size.under, size.pixels[1])) * size.pixels[0] + PixelOf(x, y, size.over, size.under, size.pixels[0]);
          differ += history[size_t{y} * size.texels[0] + x][0] != picture[pixel][0];
        }
      }
      Check(differ == 0, "B3 one body (%s): %zu history texels differ from the picture at their pixel (bar 0)", size.Name().c_str(), differ);
    }
  }
}

// ------------------------------------------------------------------------------------------------------------------- R

// Left, right, near, far and top of each, in metres from the camera.
constexpr std::array<std::array<double, 5>, 5> BOXES = {
    {{-6, -4, 12, 15, 1.5}, {-2, -1.5, 9, 9.5, 0}, {1, 4, 14, 18, 2}, {5, 5.4, 10, 10.4, 0.5}, {-12, -8, 25, 30, 4}}};

struct Hit {
  double distance = 1e9;  // in lengths of the ray
  int axis = 1;           // the hit face's
  double side = 1.0;      // its normal along the axis
};

// Ground 2 m under the camera, the boxes on it, the sky above: what `ray` from `from` (metres from the camera) hits first.
Hit SceneHit(const std::array<double, 3>& from, const std::array<double, 3>& ray) {
  Hit hit;
  if (ray[1] < 0.0) hit.distance = (-2.0 - from[1]) / ray[1];
  for (const auto& box : BOXES) {
    Hit entered = {.distance = 0.0};
    double leave = 1e9;
    const std::array<std::array<double, 2>, 3> sides = {{{box[0], box[1]}, {-2.0, box[4]}, {box[2], box[3]}}};
    for (int axis = 0; axis < 3; ++axis) {
      const double inverse = 1.0 / (ray[axis] == 0.0 ? 1e-12 : ray[axis]);
      const double first = (sides[axis][0] - from[axis]) * inverse, second = (sides[axis][1] - from[axis]) * inverse;
      if (std::min(first, second) > entered.distance) entered = {.distance = std::min(first, second), .axis = axis, .side = (ray[axis] > 0.0) ? -1.0 : 1.0};
      leave = std::min(leave, std::max(first, second));
    }
    if (entered.distance < leave && entered.distance > 0.0 && entered.distance < hit.distance) hit = entered;
  }
  return hit;
}

// A pixel's ray, 1 long in view depth.
std::array<double, 3> PixelRay(const Size& size, UINT x, UINT y) {
  const double tan_y = std::tan(0.5 * FIELD_OF_VIEW);
  return {(2.0 * (x + 0.5) / size.pixels[0] - 1.0) * tan_y * Aspect(size), (1.0 - 2.0 * (y + 0.5) / size.pixels[1]) * tan_y, 1.0};
}

double SceneDepth(const Size& size, UINT x, UINT y) { return SceneHit({0.0, 0.0, 0.0}, PixelRay(size, x, y)).distance; }

Texture SceneTexture(const Size& size) {
  return MakeDepth([&](UINT x, UINT y) {
    const double z = SceneDepth(size, x, y);
    return (z < FAR_PLANE) ? DepthOf(z) : 1.f;
  });
}

std::vector<Texel> Raw(const std::string& arm, const Size& size, const Texture& depth, float ssao_frame, std::array<uint32_t, 2> offset = {0u, 0u}, const char* shader = "ao_bitmask") {
  SetFrame(size, {.history = History::NONE}, ssao_frame);
  const std::array<uint32_t, 4> replicate = {offset[0], offset[1], 0u, 0u};
  SetConstants(9, replicate.data(), sizeof(replicate));
  const Texture target = Make(size.texture[0], size.texture[1], DXGI_FORMAT_R32G32_FLOAT);
  Draw(LoadShader(arm, shader).Get(), target, size.texels[0], size.texels[1], {{0, &depth}});
  return Read(target, 0, 0, size.texels[0], size.texels[1]);
}

size_t Differ(const std::vector<Texel>& first, const std::vector<Texel>& second) {
  size_t differ = 0;
  for (size_t i = 0; i < first.size(); ++i) differ += first[i] != second[i];
  return differ;
}

void TestRaw() {
  const Size size = SizeOf(4, 3, false);
  const Texture depth = SceneTexture(size);
  const auto today = Raw("O", size, depth, 5.f);
  const size_t moved = Differ(Raw("O", size, depth, 5.f, {1u, 2u}), today);
  Check(moved > today.size() / 10, "R the replicate's offset reaches arm O's noise: %zu texels change", moved);

  // The shipped files are NR11's N*: the filter as arm Nstar built it, byte for byte (the resolve and the upsample: B3's
  // pictures, as they take only a known motion as the point's own); the raw pass (one shader for the tile and for white
  // noise) Nstar's picture at every code from 0 up, W's below 0.
  const bool filter_bytes = ReadPass(arms_root + "\\shipped\\ao_denoise.cso") == ReadPass(arms_root + "\\Nstar\\ao_denoise.cso");
  size_t star = 0;
  for (const Size& at : {size, SizeOf(1, 1, false), SizeOf(2, 1, true)}) {
    const Texture at_depth = SceneTexture(at);
    for (const float code : {0.f, 1.f, 2.f, 7.f, 24.f}) star += Differ(Raw("shipped", at, at_depth, code), Raw("Nstar", at, at_depth, code));
  }
  const Size full = SizeOf(1, 1, false);
  const Texture full_depth = SceneTexture(full);
  size_t white_codes = 0;
  for (const float code : {-8.f, -9.f, -1048576.f}) white_codes += Differ(Raw("shipped", full, full_depth, code), Raw("W", full, full_depth, code));
  Check(filter_bytes && star == 0 && white_codes == 0,
        "R shipped = N* / W: the filter byte-equal to Nstar's: %s; the raw pass at codes 0, 1, 2, 7, 24 (3/4, Full, Half with a 67 %% view): %zu texels differ from Nstar's; at -8, -9, -2^20 (Full): %zu from W's (bar yes, 0, 0)",
        filter_bytes ? "yes" : "no", star, white_codes);
  const size_t squared = Differ(Raw("shipped", size, depth, 1.f), Raw("N", size, depth, 1.f));
  const size_t next_white = Differ(Raw("shipped", full, full_depth, -9.f), Raw("W", full, full_depth, -8.f));
  Check(squared > today.size() / 10 && next_white > today.size() / 10,
        "CONTROL R the same against N's steps (t x t) at code 1: %zu texels differ; W's next frame: %zu", squared, next_white);

  const auto tile = Raw("N", size, depth, 1.f);
  const size_t period = Differ(Raw("N", size, depth, 1.f, {4u, 8u}), tile);
  const size_t place = Differ(Raw("N", size, depth, 1.f, {1u, 2u}), tile);
  const size_t still = Differ(Raw("N", size, depth, 0.f), tile);
  const size_t turned = Differ(Raw("N", size, depth, 2.f), tile);
  const size_t full_turn = Differ(Raw("N", size, depth, 7.f), tile);
  Check(period == 0 && place > tile.size() / 10 && still == 0 && full_turn == 0 && turned > tile.size() / 10,
        "R arm N's noise: offset (4, 8) changes %zu texels (bar 0), (1, 2) %zu; code 0 is turn 0 (%zu), code 2 another turn (%zu), code 7 turn 0 again (%zu)", period, place, still, turned, full_turn);

  const auto spaced = Raw("N-J", size, depth, 3.f);
  const size_t spatial = Differ(spaced, Raw("N", size, depth, 3.f));
  const size_t first_turns = Differ(Raw("N-S", size, depth, 3.f), spaced);
  const size_t later_turns = Differ(Raw("N-S", size, depth, 9.f), spaced);
  const size_t after_cycle = Differ(Raw("N-J", size, depth, 9.f), spaced);
  Check(spatial > tile.size() / 10 && first_turns == 0 && later_turns > tile.size() / 10 && after_cycle == 0,
        "R the step offsets: N-J differs from N (%zu), N-S is N-J in the first 6 turns (%zu) and not after (%zu), N-J repeats after 6 (%zu)", spatial, first_turns, later_turns, after_cycle);
  const size_t linear = Differ(Raw("N-L", size, depth, 1.f), tile);
  const size_t hilbert = Differ(Raw("X", size, depth, 0.f), tile);
  const size_t todays_place = Differ(Raw("N-U", size, depth, 1.f), tile);
  Check(linear > tile.size() / 10 && hilbert > tile.size() / 10 && todays_place > tile.size() / 20, "R arms N-L, X and N-U are not N: %zu, %zu, %zu texels differ", linear, hilbert, todays_place);

  // The white noise goes straight to the game's target (its AO in every channel); W-U keeps the distance for its upsample.
  const auto white = Raw("W", full, depth, -8.f);
  const auto kept = Raw("W-U", size, depth, -8.f);
  size_t split = 0, distances = 0;
  for (const Texel& texel : white) split += texel[0] != texel[1];
  for (UINT y = 0; y < size.texels[1]; ++y) {
    for (UINT x = 0; x < size.texels[0]; ++x) {
      const double z = SceneDepth(size, std::floor(x * 4.0 / 3.0 + 0.5), std::floor(y * 4.0 / 3.0 + 0.5));
      const double distance = (z < FAR_PLANE) ? DistanceOf(size, std::floor(x * 4.0 / 3.0 + 0.5), std::floor(y * 4.0 / 3.0 + 0.5), z) : 0.0;
      distances += (z < 400.0) && std::abs(kept[size_t{y} * size.texels[0] + x][1] - distance) > 0.01 * distance;
    }
  }
  Check(split == 0 && distances == 0, "R white noise: %zu pixels of arm W hold anything but the AO alone, %zu texels of arm W-U a wrong distance (bar 0, 0)", split, distances);
}

// What each arm's noise alone does to the AO's mean: the occlusion over the blocks where white noise finds any, against it.
void TestBias() {
  const Size size = SizeOf(1, 1, false);
  const Texture depth = SceneTexture(size);
  constexpr UINT BLOCK = 16, COLUMNS = WIDTH / BLOCK, ROWS = HEIGHT / BLOCK;
  const auto blocks = [&](const std::string& arm, int frames, float first, float step) {
    std::vector<double> means(size_t{COLUMNS} * ROWS);
    for (int frame = 0; frame < frames; ++frame) {
      const auto seen = Raw(arm, size, depth, first + step * frame);
      for (UINT y = 0; y < ROWS * BLOCK; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) means[size_t{y / BLOCK} * COLUMNS + x / BLOCK] += seen[size_t{y} * WIDTH + x][0] / (double{BLOCK * BLOCK} * frames);
      }
    }
    return means;
  };
  const std::vector<double> white = blocks("W", 24, -1.f, -1.f);
  const auto occlusion = [&](const std::vector<double>& means) {
    double sum = 0.0, count = 0.0;
    for (size_t i = 0; i < means.size(); ++i) {
      if (white[i] <= 0.999) sum += 1.0 - means[i], count += 1.0;
    }
    return sum / count;
  };
  const double whole = occlusion(white);
  const auto share = [&](const std::string& arm, int turns) { return occlusion(blocks(arm, turns, 1.f, 1.f)) / whole - 1.0; };
  const double wired = share("T-white", 24);
  Check(whole > 0.02 && std::abs(wired) < 0.02, "R the tile's directions and sector numbers with white noise's steps: %+.1f %% of white noise's occlusion, %.4f (bar 2 %%)", 100.0 * wired, whole);
  const double end = share("N", 6);
  Check(std::abs(end) >= 0.02, "CONTROL R the same with every sample at its step's end (arm N): %+.1f %%", 100.0 * end);

  // The same boxes traced: 12.5 m, cosine, 4 pixels a block x 256 rays, also what the picture hides.
  std::mt19937 random(7);
  std::uniform_real_distribution<double> uniform(0.0, 1.0);
  double traced = 0.0, count = 0.0;
  for (UINT block = 0; block < white.size(); ++block) {
    if (white[block] > 0.999) continue;
    count += 1.0;
    for (UINT tap = 0; tap < 4; ++tap) {
      const std::array<double, 3> ray = PixelRay(size, block % COLUMNS * BLOCK + 4 + 8 * (tap & 1), block / COLUMNS * BLOCK + 4 + 8 * (tap >> 1));
      const Hit hit = SceneHit({0.0, 0.0, 0.0}, ray);
      if (hit.distance > 1000.0) continue;
      std::array<double, 3> from = {ray[0] * hit.distance, ray[1] * hit.distance, hit.distance};
      from[hit.axis] += 1e-4 * hit.side;
      for (int sample = 0; sample < 256; ++sample) {
        const double square = (sample + uniform(random)) / 256.0, turn = 2.0 * std::numbers::pi * uniform(random);
        std::array<double, 3> way;
        way[hit.axis] = hit.side * std::sqrt(1.0 - square);
        way[(hit.axis + 1) % 3] = std::sqrt(square) * std::cos(turn);
        way[(hit.axis + 2) % 3] = std::sqrt(square) * std::sin(turn);
        traced += (SceneHit(from, way).distance < 12.5) ? 1.0 / 1024.0 : 0.0;
      }
    }
  }
  std::printf("     R reported, no bar, against white noise's occlusion %.4f: N %+.1f %%, N-L %+.1f %%, N-J %+.1f %%, N-S %+.1f %%; traced on the same boxes %.4f, %+.1f %%\n", whole, 100.0 * end,
              100.0 * share("N-L", 6), 100.0 * share("N-J", 6), 100.0 * share("N-S", 24), traced / count, 100.0 * (traced / count / whole - 1.0));
}

}  // namespace

// ------------------------------------------------------------------------------------------------------------------ V16

// The motion where Attila's battles are fought (the header's V16; tw_before_tonemap B18's rows).
void TestFromEye(const std::string& repository) {
  const std::filesystem::path folder = std::filesystem::path(repository) / "src/games/twattila";
  const auto text_of = [&](const char* name) {
    std::ifstream file(folder / name, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
  };
  // The shipped texts with what they compute written out: the AO's motion (ao_resolve: float4(motion, 0, 0) at each AO
  // texel's point) and the reflections' history place in pixels (ssr_resolve.cs).
  const std::string motion_line = "  if (before.w > 0.f) motion = (before.xy / before.w - now.xy / now.w) * float2(0.5f, -0.5f) * ao_view_pixels;";
  Includes includes(folder, {{"bitmask_ssao.hlsli", motion_line, motion_line + "\n  return motion;"}});
  const std::string resolve_text = text_of("ao_resolve.ps_5_0.hlsl");
  const std::array<D3D_SHADER_MACRO, 4> macros = {{{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {"NDEBUG", "1"}, {nullptr, nullptr}}};
  ComPtr<ID3DBlob> code, errors;
  if (resolve_text.empty() || FAILED(D3DCompile(resolve_text.data(), resolve_text.size(), "ao_resolve.ps_5_0.hlsl", macros.data(), &includes, "main", "ps_5_0",
                                                D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code, &errors))) {
    std::printf("FAIL setup: the AO's motion: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "its text not found");
    std::exit(2);
  }
  ComPtr<ID3D11PixelShader> ao_motion;
  Require(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &ao_motion), "the AO's motion");
  std::string ssr_text = text_of("ssr_resolve.cs_5_0.hlsl");
  const std::string place_line = "  float2 history_uv = before.xy / before.w * float2(0.5f, -0.5f) + 0.5f;";
  const size_t place_at = ssr_text.find(place_line);
  if (place_at == std::string::npos) {
    std::printf("FAIL setup: the reflections' history place not found in ssr_resolve.cs\n");
    std::exit(2);
  }
  ssr_text.insert(place_at + place_line.size(), "\n  t_rw_result[pixel] = float4(history_uv * g_size, 0.f, 1.f);\n  return;");
  const ComPtr<ID3D11ComputeShader> ssr_place = CompileProbe(repository, ssr_text.c_str(), {});

  // ssr_resolve.cs's b2 (ssr_hiz.hpp ResolveSettings).
  struct SsrSettings {
    float size[2];
    float inverse_size[2];
    float denoise;
    float reset;
    float history_weight;
    float from_eye;
    float texture_inverse_size[2];
    float padding[2];
    std::array<std::array<float, 4>, 4> inverse;
    std::array<std::array<float, 4>, 4> previous;
  };
  const Size size = SizeOf(1, 1, false);
  const Texture ao_target = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
  D3D11_TEXTURE2D_DESC place_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {1, 0},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  ComPtr<ID3D11Texture2D> place_texture, place_staging;
  ComPtr<ID3D11UnorderedAccessView> place_view;
  Require(device->CreateTexture2D(&place_desc, nullptr, &place_texture), "the place");
  Require(device->CreateUnorderedAccessView(place_texture.Get(), nullptr, &place_view), "the place");
  place_desc.Usage = D3D11_USAGE_STAGING;
  place_desc.BindFlags = 0;
  place_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  Require(device->CreateTexture2D(&place_desc, nullptr, &place_staging), "the place");

  // The surfaces (B18's): the left half 3 to 30 m away, the right half 30 m to 2 km; a reflection 1 to 100 m long, every
  // 13th a miss (the resolve's 1000 m).
  std::vector<double> distances(size_t{WIDTH} * HEIGHT);
  std::vector<std::array<float, 2>> hits(distances.size());
  for (uint32_t texel = 0; texel < distances.size(); ++texel) {
    const double random = ((texel * 2654435761u) >> 8) / double(1u << 24);
    const double other = (((texel ^ 0x9E3779B9u) * 2246822519u) >> 8) / double(1u << 24);
    distances[texel] = (texel % WIDTH < WIDTH / 2) ? 3. * std::pow(10., random) : 30. * std::pow(2000. / 30., random);
    hits[texel] = (texel % 13 == 0) ? std::array<float, 2>{0.f, 0.f} : std::array<float, 2>{static_cast<float>(std::pow(100., other)), 1.f};
  }
  const Texture hit = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT, hits.data(), 8);

  // camera_VS_PS's rows (they act on column vectors) as the game uploads them, in doubles; the inverse; a place's clip.
  const auto rows_of = [](const Registers& registers, size_t first) {
    std::array<double, 16> rows;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) rows[(row * 4) + column] = registers[first + row][column];
    }
    return rows;
  };
  const auto inverse_of = [](const std::array<double, 16>& rows) {
    Matrix transposed;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) transposed[column][row] = rows[(row * 4) + column];
    }
    const Matrix inverse = Inverse(transposed);
    std::array<double, 16> inverse_rows;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) inverse_rows[(row * 4) + column] = inverse[column][row];
    }
    return inverse_rows;
  };
  const auto apply = [](const std::array<double, 16>& rows, const std::array<double, 4>& place) {
    std::array<double, 4> clip = {};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) clip[row] += rows[(row * 4) + column] * place[column];
    }
    return clip;
  };
  // anti_aliasing.hpp HistoryCamerasNow's rows: float32 rows from this frame's eye (frame_history::RowsFromEye) in doubles,
  // stored as float32.
  const auto from_eye = [](std::array<double, 16> rows, const Registers& eye_camera) {
    for (size_t row = 0; row < rows.size(); row += 4) {
      for (size_t axis = 0; axis < 3; ++axis) rows[row + 3] += rows[row + axis] * eye_camera[0][axis];
    }
    return rows;
  };
  const auto stored = [](const std::array<double, 16>& rows) {
    std::array<std::array<float, 4>, 4> registers;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) registers[row][column] = static_cast<float>(rows[(row * 4) + column]);
    }
    return registers;
  };
  // camera_VS_PS as the add-on uploads it (anti_aliasing.hpp JitterCamera): the game's float32 registers without the
  // jitter, its clip share added in float32 to the projection's and the view-projection's x and y, the inverses again.
  const auto jitter_of = [](const Eye& eye) { return std::array<float, 2>{static_cast<float>(2. * eye.jitter[0] / WIDTH), static_cast<float>(-2. * eye.jitter[1] / HEIGHT)}; };
  const auto uploaded = [&](const Eye& eye, const std::array<double, 2>& planes) {
    Registers registers = CameraOf(eye, size, false, planes);
    const auto [jitter_x, jitter_y] = jitter_of(eye);
    registers[5][2] += jitter_x;
    registers[6][2] += jitter_y;
    for (size_t component = 0; component < 4; ++component) {
      registers[9][component] += jitter_x * registers[12][component];
      registers[10][component] += jitter_y * registers[12][component];
    }
    const auto projection_inverse = stored(inverse_of(rows_of(registers, 5)));
    const auto inverse = stored(inverse_of(rows_of(registers, 9)));
    std::copy(projection_inverse.begin(), projection_inverse.end(), registers.begin() + 17);
    std::copy(inverse.begin(), inverse.end(), registers.begin() + 21);
    return registers;
  };
  // The reflections' history places (x, y in pixels) with b2 = `settings`.
  const auto places = [&](const SsrSettings& settings, const Texture& depth) {
    SetConstants(2, &settings, sizeof(settings));
    const std::array<ID3D11ShaderResourceView*, 4> views = {hit.view.Get(), hit.view.Get(), depth.view.Get(), hit.view.Get()};
    context->CSSetShader(ssr_place.Get(), nullptr, 0);
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    context->CSSetUnorderedAccessViews(0, 1, place_view.GetAddressOf(), nullptr);
    context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
    ID3D11UnorderedAccessView* no_view = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &no_view, nullptr);
    context->CopyResource(place_staging.Get(), place_texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(context->Map(place_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the place");
    std::vector<std::array<float, 4>> read(size_t{WIDTH} * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) std::memcpy(read.data() + size_t{y} * WIDTH, static_cast<const std::byte*>(mapped.pData) + size_t{y} * mapped.RowPitch, size_t{WIDTH} * 16);
    context->Unmap(place_staging.Get(), 0);
    return read;
  };

  struct Misses {
    size_t pixels = 0;
    size_t above = 0;  // 1e-2 pixels
    double worst = 0.;
    double sum = 0.;
    void Add(double error) {
      ++pixels;
      // Not a number: above every bar.
      above += !(error <= 1e-2);
      worst = std::max(worst, std::isnan(error) ? std::numeric_limits<double>::max() : error);
      sum += error;
    }
    [[nodiscard]] double Share() const { return double(above) / double(std::max<size_t>(pixels, 1)); }
    [[nodiscard]] double Mean() const { return sum / double(std::max<size_t>(pixels, 1)); }
  };
  struct Path {
    const char* name;
    double metres;   // a frame
    double radians;  // a frame
  };
  constexpr std::array<Path, 4> PATHS = {{{"still", 0., 0.}, {"moving", 0.17, 0.}, {"turning", 0., 0.005}, {"both, fast", 1.5, 0.03}}};
  // Near and far: a recording's of Attila, and a near plane ten times closer (the more the inverse's w row cancels).
  constexpr std::array<std::array<double, 2>, 2> PROJECTIONS = {{{1., 13008.5}, {0.1, 100000.}}};
  constexpr std::array<const char*, 2> SURFACES = {"3 to 30 m", "30 m to 2 km"};
  constexpr std::array<const char*, 2> PASSES = {"the AO's motion", "the reflections' history place"};
  const auto look_from = [](double metres, const Path& path, int frame) {
    // Attila's battles lie this way from the origin (a recording's eye: -812.8, 92.4, 424.2).
    const double way = path.metres * frame;
    Eye eye;
    eye.position = {(-0.8818 * metres) + (0.8 * way), (0.1002 * metres) + (0.1 * way), (0.4602 * metres) + (0.59 * way)};
    eye.yaw = 0.7 + (path.radians * frame);
    eye.jitter = Jitter(frame);
    return eye;
  };
  size_t still_moved = 0;
  for (const auto& planes : PROJECTIONS) {
    std::vector<float> depths(distances.size());
    for (size_t texel = 0; texel < depths.size(); ++texel) depths[texel] = static_cast<float>(planes[1] / (planes[1] - planes[0]) * (1. - (planes[0] / distances[texel])));
    const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, depths.data(), 4);
    for (const double metres : {0., 300., 1000.}) {
      // A pass's, by surface: ours, the game's matrices', the jitter added again in doubles (CamerasFromEye's form; the
      // reflections' alone: anti_aliasing.hpp HistoryCameras' [OURS]).
      std::array<std::array<std::array<Misses, 2>, 3>, 2> misses = {};
      for (const Path& path : PATHS) {
        for (int frame = 1; frame <= 2; ++frame) {
          const Eye now = look_from(metres, path, frame);
          const Eye before = look_from(metres, path, frame - 1);
          const Registers drawn = uploaded(now, planes);
          const Registers drawn_before = uploaded(before, planes);
          const Registers now_free = CameraOf(now, size, false, planes);
          const Registers before_free = CameraOf(before, size, false, planes);
          const auto now_rows = rows_of(now_free, 9);
          const auto before_rows = rows_of(before_free, 9);
          const auto before_drawn_rows = rows_of(drawn_before, 9);
          const auto eye_inverse = stored(inverse_of(from_eye(rows_of(drawn, 9), drawn)));

          // The AO: b0 as uploaded, b11 the game's matrices (today's: b0's inverse, both frames' rows without the jitter,
          // the last camera's place), then ours.
          SetFrame(size, {.now = now, .before = before, .planes = planes});
          SetConstants(0, drawn.data(), sizeof(drawn));
          HistoryConstants game = {.history = static_cast<uint32_t>(History::KNOWN), .view_pixels = {WIDTH, HEIGHT}, .view_texels = {WIDTH, HEIGHT}};
          std::copy_n(now_free.begin() + 9, 4, game.now.begin());
          std::copy_n(before_free.begin() + 9, 4, game.before.begin());
          std::copy_n(drawn.begin() + 21, 4, game.inverse.begin());
          for (size_t axis = 0; axis < 3; ++axis) game.camera[axis] = drawn_before[0][axis];
          SetConstants(11, &game, sizeof(game));
          Draw(ao_motion.Get(), ao_target, WIDTH, HEIGHT, {{0, &depth}});
          const auto game_motion = Read(ao_target);
          HistoryConstants ours = {.now = stored(from_eye(now_rows, drawn)), .before = stored(from_eye(before_rows, drawn)), .history = static_cast<uint32_t>(History::KNOWN),
                                   .view_pixels = {WIDTH, HEIGHT}, .view_texels = {WIDTH, HEIGHT}, .inverse = eye_inverse};
          for (size_t axis = 0; axis < 3; ++axis) ours.camera[axis] = static_cast<float>(double{drawn_before[0][axis]} - double{drawn[0][axis]});
          SetConstants(11, &ours, sizeof(ours));
          Draw(ao_motion.Get(), ao_target, WIDTH, HEIGHT, {{0, &depth}});
          const auto our_motion = Read(ao_target);

          // The reflections: b0 this frame's camera as uploaded, b1 the last frame's, b2 without and with ours.
          SetConstants(1, drawn_before.data(), sizeof(drawn_before));
          SsrSettings settings = {.size = {float(WIDTH), float(HEIGHT)}, .inverse_size = {1.f / WIDTH, 1.f / HEIGHT}, .denoise = 1.f, .reset = 0.f, .history_weight = 0.85f,
                                  .from_eye = 0.f, .texture_inverse_size = {1.f / WIDTH, 1.f / HEIGHT}};
          const auto game_places = places(settings, depth);
          settings.from_eye = 1.f;
          settings.inverse = eye_inverse;
          settings.previous = stored(from_eye(before_drawn_rows, drawn));
          const auto our_places = places(settings, depth);
          const auto jitter_again = [&](const Registers& free, const Eye& eye) {
            auto rows = from_eye(rows_of(free, 9), drawn);
            const auto jitter = jitter_of(eye);
            for (size_t component = 0; component < 4; ++component) {
              rows[component] += jitter[0] * rows[12 + component];
              rows[4 + component] += jitter[1] * rows[12 + component];
            }
            return rows;
          };
          settings.inverse = stored(inverse_of(jitter_again(now_free, now)));
          settings.previous = stored(jitter_again(before_free, before));
          const auto again_places = places(settings, depth);

          // The truth: the rows as drawn in doubles, a texel's place from the camera, then in both frames'.
          const auto drawn_inverse = inverse_of(rows_of(drawn, 9));
          for (size_t texel = 0; texel < depths.size(); ++texel) {
            const size_t x = texel % WIDTH;
            const size_t surface = (x < WIDTH / 2) ? 0 : 1;
            std::array<double, 4> world = apply(drawn_inverse, {((double(x) + 0.5) / WIDTH * 2.) - 1., 1. - ((double(texel / WIDTH) + 0.5) / HEIGHT * 2.), double(depths[texel]), 1.});
            const double w = world[3];
            for (double& axis : world) axis /= w;
            const auto here = apply(now_rows, world);
            const auto there = apply(before_rows, world);
            std::array<double, 2> motion = {};
            if (there[3] > 0.) motion = {((there[0] / there[3]) - (here[0] / here[3])) * 0.5 * WIDTH, ((there[1] / there[3]) - (here[1] / here[3])) * -0.5 * HEIGHT};
            for (size_t arm = 0; arm < 2; ++arm) {
              const Texel& seen = (arm == 0 ? our_motion : game_motion)[texel];
              misses[0][arm][surface].Add(std::max(std::abs(double(seen[0]) - motion[0]), std::abs(double(seen[1]) - motion[1])));
            }
            if (path.metres == 0. && path.radians == 0.) still_moved += our_motion[texel][0] != 0.f || our_motion[texel][1] != 0.f;
            // The reflected point: along the view ray from this frame's eye, as long as the hit (a miss: 1000 m).
            std::array<double, 3> ray = {world[0] - double{drawn[0][0]}, world[1] - double{drawn[0][1]}, world[2] - double{drawn[0][2]}};
            const double length = std::sqrt((ray[0] * ray[0]) + (ray[1] * ray[1]) + (ray[2] * ray[2]));
            const double reflected = (hits[texel][1] > 0.f) ? double(hits[texel][0]) : 1000.;
            const auto seen_before = apply(before_drawn_rows, {world[0] + (ray[0] / length * reflected), world[1] + (ray[1] / length * reflected), world[2] + (ray[2] / length * reflected), 1.});
            if (!(seen_before[3] > 0.)) continue;
            const std::array<double, 2> place = {((seen_before[0] / seen_before[3] * 0.5) + 0.5) * WIDTH, ((seen_before[1] / seen_before[3] * -0.5) + 0.5) * HEIGHT};
            for (size_t arm = 0; arm < 3; ++arm) {
              const auto& seen = (arm == 0 ? our_places : arm == 1 ? game_places : again_places)[texel];
              misses[1][arm][surface].Add(std::max(std::abs(double(seen[0]) - place[0]), std::abs(double(seen[1]) - place[1])));
            }
          }
        }
      }
      for (size_t pass = 0; pass < PASSES.size(); ++pass) {
        for (size_t surface = 0; surface < SURFACES.size(); ++surface) {
          const Misses& ours = misses[pass][0][surface];
          const Misses& game = misses[pass][1][surface];
          Check(ours.pixels != 0 && ours.Share() <= 0.001 && ours.worst <= 0.1 && ours.Mean() <= game.Mean() + 1e-5 && ours.worst <= game.worst + 1e-3,
                "V16 %s, near %.1f m, %4.0f m from the origin, %-12s: above 1e-2 px %.4f %% (bar 0.1), the worst %.5f px (bar 0.1 and the game's + 1e-3), the mean %.2e (bar the game's + 1e-5); "
                "the game's matrices %.4f %%, %.5f, %.2e",
                PASSES[pass], planes[0], metres, SURFACES[surface], ours.Share() * 100., ours.worst, ours.Mean(), game.Share() * 100., game.worst, game.Mean());
          if (metres == 1000. && surface == 0) {
            Check(game.Share() > 0.001, "CONTROL V16 %s, near %.1f m, 1 km from the origin, 3 to 30 m: the game's matrices miss the 99.9 %%: %.4f %% above 1e-2 px", PASSES[pass], planes[0],
                  game.Share() * 100.);
          }
          if (pass == 1 && metres == 1000. && surface == 0) {
            const Misses& again = misses[pass][2][surface];
            Check(again.Share() > 0.001, "CONTROL V16 %s, near %.1f m, 1 km from the origin, 3 to 30 m: the jitter added again in doubles misses the 99.9 %%: %.4f %% above 1e-2 px, the worst %.5f",
                  PASSES[pass], planes[0], again.Share() * 100., again.worst);
          }
        }
      }
    }
  }
  Check(still_moved == 0, "V16 the AO's motion, a still camera under jitter (both projections, 0, 300 and 1000 m): %zu pixels not exactly 0 (bar 0)", still_moved);
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  const std::string repository = argv[1];
  arms_root = argv[2];
  arms_tree = argv[3];
  const std::string only = (argc > 4) ? argv[4] : "";
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  Require(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "device");
  constexpr const char* FULL_SCREEN = R"(
struct Output { float4 position : SV_Position; float2 first : TEXCOORD0; float2 second : TEXCOORD1; };
Output main(uint id : SV_VertexID) {
  const float2 corner = float2((id << 1) & 2, id & 2);
  Output output;
  output.position = float4(corner * float2(2, -2) + float2(-1, 1), 0.5, 1);
  output.first = corner;
  output.second = corner;
  return output;
}
)";
  ComPtr<ID3DBlob> code;
  Require(D3DCompile(FULL_SCREEN, std::strlen(FULL_SCREEN), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr), "full screen");
  ComPtr<ID3D11VertexShader> full_screen;
  Require(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &full_screen), "full screen");
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
                                           .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  Require(device->CreateSamplerState(&sampler_desc, &sampler), "sampler");
  context->PSSetSamplers(0, 1, sampler.GetAddressOf());

  const std::vector<std::pair<const char*, std::function<void()>>> tests = {
      {"tile", [&] { TestTile(repository); }}, {"steps", [&] { TestSteps(repository); }}, {"white", [&] { TestWhite(repository); }}, {"place", [&] { TestPlace(repository); }},
      {"window", TestWindow}, {"filter", TestFilter}, {"view", TestOtherView}, {"intel", TestIntel}, {"signal", TestSignal}, {"settle", TestSettle}, {"line", TestLine},
      {"motion", TestMotion}, {"still", TestStillTexel}, {"moving", TestMovingCamera}, {"body", TestOneBody}, {"raw", TestRaw}, {"bias", TestBias},
      {"eye", [&] { TestFromEye(repository); }},
  };
  std::vector<std::string> names;
  for (const auto& [name, test] : tests) names.emplace_back(name);
  if (!only.empty()) names = renodx_test::PartNames(only, names);
  for (const auto& [name, test] : tests) {
    if (std::ranges::find(names, name) == names.end()) continue;
    const ULONGLONG start = GetTickCount64();
    test();
    context->ClearState();
    context->VSSetShader(full_screen.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->PSSetSamplers(0, 1, sampler.GetAddressOf());
    context->Flush();
    std::printf("     (%s: %.1f s, %.2f GB)\n", name, (GetTickCount64() - start) / 1000.0, tw_test::PrivateGb(false));
  }
  std::printf("%s: %d failed\n", failures == 0 ? "ALL PASS" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
