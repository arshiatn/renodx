// Attila's screen-space shadow march (twattila/sss_bend.cs_5_0.hlsl over bend_sss_gpu.hlsli, R-978 / U-SS2) against
// Bend Studio's header as Creative Assembly ships it (SM5) in Total War: SHOGUN 2's data\shaders.pack (bend_sss_gpu.h,
// Apache 2.0, Copyright 2023 Sony Interactive Entertainment; run.ps1 extracts it unchanged from the installed game into
// the test's folder: it is the game's file and is not in this repository), on the graphics card at 3840 x 2160.
// CA's wrapper (screen_space_shadows.hlsl in the same pack) compiles the header at WAVE_SIZE 64 with SetDefaults and its
// cascades as ReadShadowMap; this test's CA side is that cs() with ReadShadowMap 1 (sss_bend's), at Attila's counts
// (240 samples, 4 hard, 8 fade-out: screen_space_shadows.hpp Settings). Attila's sss_setup builds the dispatch list as
// the add-on does; every listed dispatch runs with both. Scene: a ground plane 2 m below a camera looking 25 degrees
// down, boxes and thin poles (standard depth, near 0.1, far 1000; the ground ends 350 m out: RenoDX's FarFade (40-60% of
// the far plane) reaches nothing on screen), three suns (one behind the camera, one low from the side, one in view).
// Bars (warp_caps_result_1217.md, written before data): S1 every pixel both write, but those CA's build writes
// differently over its runs (Bend's double-written pixels), within 1 code of 255 (sss_bend rounds a tie to the nearest
// code, R-620); S2 the same pixels written; A/A sss_bend twice bit-equal. sss_bend at NearLightShare 0 (Bend's own,
// BEND_SSS_NEAR_LIGHT_SHARE 0) with the far plane casting (Bend's own too, BEND_SSS_TEST_FAR_CASTS), the short build
// (SAMPLE_COUNT 512, the add-on's at 240) with the block skip and its _noskip twin. CONTROLS (must FAIL S1): sss_bend at its
// shipped NearLightShare 0.5 with the sun in view; CA's at contrast 2 against sss_bend at 4.
// tests.exe <repository> <CA's bend_sss_gpu.h>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT CA_RUNS = 4;  // CA's build runs (alternate clears): its double-written pixels vary between them

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::string repository;
int failures = 0;
int invalid = 0;

void Verdict(bool pass, const char* format, ...) {
  va_list args;
  va_start(args, format);
  std::vprintf(format, args);
  va_end(args);
  std::printf("  %s\n", pass ? "PASS" : "FAIL");
  failures += pass ? 0 : 1;
}

std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Includes relative to the including file, as fxc; "ca_bend_sss_gpu.h" from `ca_header`.
class Includes final : public ID3DInclude {
 public:
  Includes(std::string folder, std::string ca_header) : root_(std::move(folder)), ca_header_(std::move(ca_header)) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    std::string folder = root_;
    for (const auto& [text, path] : opened_) {
      if (text->data() == parent) folder = path;
    }
    const std::string path = (std::string(name) == "ca_bend_sss_gpu.h") ? ca_header_ : folder + "\\" + name;
    auto text = std::make_unique<std::vector<char>>(ReadFile(path));
    if (text->empty()) return E_FAIL;
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    opened_.emplace_back(std::move(text), path.substr(0, path.find_last_of("\\/")));
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID /*data*/) override { return S_OK; }

 private:
  std::string root_;
  std::string ca_header_;
  std::vector<std::pair<std::unique_ptr<std::vector<char>>, std::string>> opened_;
};

using Defines = std::vector<std::pair<std::string, std::string>>;

// As the build compiles it (fxc /O3, backwards compatible), cs_5_0.
ComPtr<ID3D11ComputeShader> Compile(const std::string& text, const std::string& name, const std::string& folder, const char* entry,
                                    const Defines& defines, const std::string& ca_header = {}) {
  std::vector<D3D_SHADER_MACRO> macros = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}};
  for (const auto& [key, value] : defines) macros.push_back({key.c_str(), value.c_str()});
  macros.push_back({nullptr, nullptr});
  Includes includes(folder, ca_header);
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), name.c_str(), macros.data(), &includes, entry, "cs_5_0",
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &blob, &errors))) {
    std::printf("  %s: not compiled: %s\n", name.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return nullptr;
  }
  ComPtr<ID3D11ComputeShader> shader;
  device->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shader);
  return shader;
}

ComPtr<ID3D11ComputeShader> CompileAttila(const std::string& file, const Defines& defines) {
  const std::string path = repository + "\\src\\games\\twattila\\" + file;
  const auto text = ReadFile(path);
  return Compile(std::string(text.begin(), text.end()), path, path.substr(0, path.find_last_of("\\/")), "main", defines);
}

// CA's cs() (screen_space_shadows.hlsl in Shogun 2's shaders.pack) at Attila's counts, ReadShadowMap 1.
constexpr const char* CA_WRAPPER = R"(
#define WAVE_SIZE 64
#define SAMPLE_COUNT 240
#define HARD_SHADOW_SAMPLES 4
#define FADE_OUT_SAMPLES 8
#include "ca_bend_sss_gpu.h"
SamplerState s_sss_depth : register(s0);
Texture2D<float> t_sss_depth : register(t0);
RWTexture2D<unorm float> t_rw_shadow : register(u0);
cbuffer sss : register(b0)
{
  float g_sss_surface_thickness : packoffset(c0.x);
  float g_sss_bilinear_threshold : packoffset(c0.y);
  float g_sss_shadow_contrast : packoffset(c0.z);
  float4 g_sss_light_coordinate : packoffset(c1);
  int2 g_sss_wave_offset : packoffset(c2.x);
  float2 g_inverse_size : packoffset(c2.z);
}
float ReadShadowMap(float2 pixel_xy) { return 1; }
[numthreads(WAVE_SIZE, 1, 1)]
void cs(int3 group_id : SV_GroupID, int thread_id : SV_GroupThreadID)
{
  DispatchParameters dp;
  dp.SetDefaults();
  dp.SurfaceThickness = g_sss_surface_thickness;
  dp.BilinearThreshold = g_sss_bilinear_threshold;
  dp.ShadowContrast = g_sss_shadow_contrast;
  dp.LightCoordinate = g_sss_light_coordinate;
  dp.WaveOffset = g_sss_wave_offset;
  dp.FarDepthValue = 1.0f;
  dp.NearDepthValue = 0.0f;
  dp.InvDepthTextureSize = g_inverse_size;
  dp.DepthTexture = t_sss_depth;
  dp.OutputTexture = t_rw_shadow;
  dp.PointBorderSampler = s_sss_depth;
  WriteScreenSpaceShadow(dp, group_id, thread_id);
}
)";

struct V3 {
  double x = 0, y = 0, z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double Dot(V3 a, V3 b) { return (a.x * b.x) + (a.y * b.y) + (a.z * b.z); }
V3 Cross(V3 a, V3 b) { return {(a.y * b.z) - (a.z * b.y), (a.z * b.x) - (a.x * b.z), (a.x * b.y) - (a.y * b.x)}; }
V3 Unit(V3 a) { return a * (1 / std::sqrt(Dot(a, a))); }

// The camera (row vectors: clip = world x view x projection) and the scene.
constexpr double Z_NEAR = 0.1;
constexpr double Z_FAR = 1000;
constexpr double TAN_Y = 0.57735;  // 60 degrees high
constexpr double TAN_X = TAN_Y * WIDTH / HEIGHT;
const V3 CAMERA = {0, 2, 0};
const double PITCH = 25 * 3.14159265358979 / 180;
const V3 FORWARD = {0, -std::sin(PITCH), std::cos(PITCH)};
const V3 RIGHT = {1, 0, 0};
const V3 UP = Cross(FORWARD, RIGHT);  // left-handed: up = forward x right

using Matrix = std::array<std::array<double, 4>, 4>;
Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix m = {};
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      for (int k = 0; k < 4; ++k) m[i][j] += a[i][k] * b[k][j];
    }
  }
  return m;
}
Matrix View() {
  return {{{RIGHT.x, UP.x, FORWARD.x, 0}, {RIGHT.y, UP.y, FORWARD.y, 0}, {RIGHT.z, UP.z, FORWARD.z, 0},
           {-Dot(CAMERA, RIGHT), -Dot(CAMERA, UP), -Dot(CAMERA, FORWARD), 1}}};
}
Matrix Projection() {
  const double q = Z_FAR / (Z_FAR - Z_NEAR);
  return {{{1 / TAN_X, 0, 0, 0}, {0, 1 / TAN_Y, 0, 0}, {0, 0, q, 1}, {0, 0, -Z_NEAR * q, 0}}};
}

struct Box {
  V3 low, high;
};
// Boxes and thin poles on the ground (y 0).
const Box BOXES[] = {{{-1.5, 0, 8}, {-0.5, 1.2, 9}}, {{1, 0, 12}, {3, 2.5, 13}}, {{-3, 0, 18}, {-2.6, 4, 18.4}},
                     {{0.2, 0, 6}, {0.25, 1.8, 6.05}}, {{0.6, 0, 7}, {0.65, 1.8, 7.05}}, {{-0.4, 0, 25}, {0.4, 0.6, 40}}};

bool HitBox(V3 origin, V3 dir, const Box& box, double* t) {
  double near_t = -1e30, far_t = 1e30;
  const double o[3] = {origin.x, origin.y, origin.z}, d[3] = {dir.x, dir.y, dir.z};
  const double lo[3] = {box.low.x, box.low.y, box.low.z}, hi[3] = {box.high.x, box.high.y, box.high.z};
  for (int a = 0; a < 3; ++a) {
    if (std::abs(d[a]) < 1e-12) {
      if (o[a] < lo[a] || o[a] > hi[a]) return false;
      continue;
    }
    double t0 = (lo[a] - o[a]) / d[a], t1 = (hi[a] - o[a]) / d[a];
    if (t0 > t1) std::swap(t0, t1);
    near_t = std::max(near_t, t0), far_t = std::min(far_t, t1);
  }
  if (near_t > far_t || far_t < 0) return false;
  *t = near_t;
  return near_t > 0;
}

// Standard depth (near 0, far 1) per pixel; 1 the sky.
std::vector<float> Depth() {
  std::vector<float> depth(size_t{WIDTH} * HEIGHT, 1.f);
  const double q = Z_FAR / (Z_FAR - Z_NEAR);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const double nx = ((x + 0.5) / WIDTH * 2) - 1;
      const double ny = 1 - ((y + 0.5) / HEIGHT * 2);
      const V3 dir = Unit(FORWARD + (RIGHT * (nx * TAN_X)) + (UP * (ny * TAN_Y)));
      double t = 1e30;
      if (dir.y < 0) t = -CAMERA.y / dir.y;
      for (const Box& box : BOXES) {
        double hit = 0;
        if (HitBox(CAMERA, dir, box, &hit) && hit < t) t = hit;
      }
      const double view_z = t * Dot(dir, FORWARD);
      // The ground ends 350 m out (the sky past it): RenoDX's FarFade (40-60% of the far plane, 400-600 m) reaches nothing.
      if (t < 1e29 && view_z < 350) depth[(size_t{y} * WIDTH) + x] = static_cast<float>(q * (1 - Z_NEAR / view_z));
    }
  }
  return depth;
}

// sss.hlsli's sss_settings (b2).
struct SssSettings {
  float size[2], inverse_size[2];
  float thickness, samples, contrast, edge_threshold, hard_samples, fade_samples, ignore_edges, precision, along_ray, softness,
      debug_view, mirror_edges, sun_direction;
  float render_size[2];
  float foliage_light, foliage_bit;
  float padding[3];
};

ComPtr<ID3D11Buffer> ConstantBuffer(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {(bytes + 15) & ~15u, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  std::vector<uint8_t> padded(desc.ByteWidth);
  std::memcpy(padded.data(), data, bytes);
  const D3D11_SUBRESOURCE_DATA init = {padded.data(), 0, 0};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &init, &buffer);
  return buffer;
}

template <typename T>
std::vector<T> ReadBuffer(ID3D11Buffer* buffer, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&desc, nullptr, &staging);
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<T> values(bytes / sizeof(T));
  std::memcpy(values.data(), mapped.pData, bytes);
  context->Unmap(staging.Get(), 0);
  return values;
}

struct Output {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

Output MakeOutput() {
  Output output;
  const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0};
  device->CreateTexture2D(&desc, nullptr, &output.texture);
  device->CreateUnorderedAccessView(output.texture.Get(), nullptr, &output.uav);
  return output;
}

std::vector<uint8_t> ReadOutput(const Output& output) {
  const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R8_UNORM, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopyResource(staging.Get(), output.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<uint8_t> values(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) std::memcpy(&values[size_t{y} * WIDTH], static_cast<uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), WIDTH);
  context->Unmap(staging.Get(), 0);
  return values;
}

struct Frame {
  ComPtr<ID3D11ShaderResourceView> depth;
  ComPtr<ID3D11SamplerState> border;
  ComPtr<ID3D11Buffer> settings;
  ComPtr<ID3D11Buffer> parameters;
  ComPtr<ID3D11ShaderResourceView> parameters_srv;
  std::array<int32_t, 4> light = {};               // the light coordinate's bits
  std::array<std::array<int32_t, 4>, 8> offsets = {};  // each dispatch's wave offset
  std::array<std::array<uint32_t, 3>, 8> groups = {};
};

// Attila's sss_setup for `sun` (its travel direction, world).
Frame Setup(ID3D11ComputeShader* setup, ID3D11ShaderResourceView* depth, ID3D11SamplerState* border, const SssSettings& settings, V3 sun) {
  Frame frame = {.depth = depth, .border = border, .settings = ConstantBuffer(&settings, sizeof(settings))};
  std::array<float, 120> camera = {};
  const Matrix projection = Projection();
  const Matrix view_projection = Multiply(View(), projection);
  // HLSL's column-major cbuffer packing: register k holds column k.
  for (int k = 0; k < 4; ++k) {
    for (int r = 0; r < 4; ++r) {
      camera[((5 + k) * 4) + r] = static_cast<float>(projection[r][k]);
      camera[((9 + k) * 4) + r] = static_cast<float>(view_projection[r][k]);
    }
  }
  const auto camera_buffer = ConstantBuffer(camera.data(), sizeof(camera));
  const std::array<float, 16> lighting = {0, static_cast<float>(sun.x), static_cast<float>(sun.y), static_cast<float>(sun.z)};
  const auto lighting_buffer = ConstantBuffer(lighting.data(), sizeof(lighting));
  ComPtr<ID3D11Buffer> arguments;
  const D3D11_BUFFER_DESC arguments_desc = {96, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0};
  device->CreateBuffer(&arguments_desc, nullptr, &arguments);
  D3D11_UNORDERED_ACCESS_VIEW_DESC raw = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  raw.Buffer = {0, 24, D3D11_BUFFER_UAV_FLAG_RAW};
  ComPtr<ID3D11UnorderedAccessView> arguments_uav;
  device->CreateUnorderedAccessView(arguments.Get(), &raw, &arguments_uav);
  const D3D11_BUFFER_DESC parameters_desc = {9 * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE, 0,
                                             D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
  device->CreateBuffer(&parameters_desc, nullptr, &frame.parameters);
  ComPtr<ID3D11UnorderedAccessView> parameters_uav;
  device->CreateUnorderedAccessView(frame.parameters.Get(), nullptr, &parameters_uav);
  device->CreateShaderResourceView(frame.parameters.Get(), nullptr, &frame.parameters_srv);
  ID3D11Buffer* buffers[] = {camera_buffer.Get(), lighting_buffer.Get(), frame.settings.Get()};
  context->CSSetConstantBuffers(0, 3, buffers);
  ID3D11UnorderedAccessView* uavs[] = {arguments_uav.Get(), parameters_uav.Get()};
  context->CSSetUnorderedAccessViews(0, 2, uavs, nullptr);
  context->CSSetShader(setup, nullptr, 0);
  context->Dispatch(1, 1, 1);
  ID3D11UnorderedAccessView* none[2] = {};
  context->CSSetUnorderedAccessViews(0, 2, none, nullptr);
  const auto groups = ReadBuffer<uint32_t>(arguments.Get(), 96);
  const auto parameters = ReadBuffer<int32_t>(frame.parameters.Get(), 9 * 16);
  for (int c = 0; c < 4; ++c) frame.light[c] = parameters[c];
  for (int i = 0; i < 8; ++i) {
    for (int c = 0; c < 4; ++c) frame.offsets[i][c] = parameters[((1 + i) * 4) + c];
    for (int c = 0; c < 3; ++c) frame.groups[i][c] = groups[(i * 3) + c];
  }
  return frame;
}

// Attila's sss_bend: every listed dispatch (b3 its index), the output cleared to `clear` first.
std::vector<uint8_t> RunAttila(ID3D11ComputeShader* bend, const Frame& frame, const Output& output, float clear) {
  const float clears[4] = {clear, clear, clear, clear};
  context->ClearUnorderedAccessViewFloat(output.uav.Get(), clears);
  for (uint32_t i = 0; i < 8; ++i) {
    if (frame.groups[i][0] * frame.groups[i][1] * frame.groups[i][2] == 0) continue;
    const std::array<uint32_t, 4> index = {i, 0, 0, 0};
    const auto dispatch = ConstantBuffer(index.data(), sizeof(index));
    ID3D11Buffer* buffers[] = {nullptr, nullptr, frame.settings.Get(), dispatch.Get()};
    context->CSSetConstantBuffers(0, 4, buffers);
    ID3D11ShaderResourceView* views[] = {frame.depth.Get(), frame.parameters_srv.Get()};
    context->CSSetShaderResources(0, 2, views);
    context->CSSetSamplers(0, 1, frame.border.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, output.uav.GetAddressOf(), nullptr);
    context->CSSetShader(bend, nullptr, 0);
    context->Dispatch(frame.groups[i][0], frame.groups[i][1], frame.groups[i][2]);
  }
  ID3D11UnorderedAccessView* none = nullptr;
  context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
  return ReadOutput(output);
}

// CA's: the same dispatches, its own constants (b0).
std::vector<uint8_t> RunCa(ID3D11ComputeShader* ca, const Frame& frame, const Output& output, float clear, float contrast) {
  const float clears[4] = {clear, clear, clear, clear};
  context->ClearUnorderedAccessViewFloat(output.uav.Get(), clears);
  for (uint32_t i = 0; i < 8; ++i) {
    if (frame.groups[i][0] * frame.groups[i][1] * frame.groups[i][2] == 0) continue;
    std::array<int32_t, 12> constants = {};
    const std::array<float, 3> scalars = {0.005f, 0.02f, contrast};
    std::memcpy(&constants[0], scalars.data(), sizeof(scalars));
    for (int c = 0; c < 4; ++c) constants[4 + c] = frame.light[c];
    constants[8] = frame.offsets[i][0];
    constants[9] = frame.offsets[i][1];
    const std::array<float, 2> inverse = {1.f / WIDTH, 1.f / HEIGHT};
    std::memcpy(&constants[10], inverse.data(), sizeof(inverse));
    const auto buffer = ConstantBuffer(constants.data(), sizeof(constants));
    context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
    context->CSSetShaderResources(0, 1, frame.depth.GetAddressOf());
    context->CSSetSamplers(0, 1, frame.border.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, output.uav.GetAddressOf(), nullptr);
    context->CSSetShader(ca, nullptr, 0);
    context->Dispatch(frame.groups[i][0], frame.groups[i][1], frame.groups[i][2]);
  }
  ID3D11UnorderedAccessView* none = nullptr;
  context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
  return ReadOutput(output);
}

// One side's runs (clears 0 and 1 alternating): written = equal across a 0-clear and a 1-clear run; varying = written but
// unequal across runs.
struct Side {
  std::vector<uint8_t> value;
  std::vector<uint8_t> written;
  std::vector<uint8_t> varying;
};

Side Collect(const std::vector<std::vector<uint8_t>>& runs) {
  Side side = {runs[0], std::vector<uint8_t>(runs[0].size(), 0), std::vector<uint8_t>(runs[0].size(), 0)};
  for (size_t p = 0; p < runs[0].size(); ++p) {
    // Runs alternate clears 0, 1: a pixel no run wrote reads 0 in even runs and 255 in odd ones.
    bool all_equal = true;
    for (const auto& run : runs) all_equal = all_equal && run[p] == runs[0][p];
    bool cleared = true;
    for (size_t r = 0; r < runs.size(); ++r) cleared = cleared && runs[r][p] == ((r % 2 == 0) ? 0 : 255);
    side.written[p] = cleared ? 0 : 1;
    side.varying[p] = (!cleared && !all_equal) ? 1 : 0;
  }
  return side;
}

struct Comparison {
  size_t compared = 0, equal = 0, one_apart = 0, more = 0, written_apart = 0, written_apart_lit = 0, racy = 0, doubled = 0;
  size_t more_doubled = 0;  // pixels more than one code apart among the double-written ones (left out, counted)
  int largest = 0;
  // Where the pixels more than a code apart lie: their view distance (m) and rows, and how many of them CA's shadows more.
  double nearest = 1e30, farthest = 0;
  UINT top = HEIGHT, bottom = 0;
  size_t ca_darker = 0;
};

// Attila's occlusion against CA's 1 - shadow, outside the pixels either side's runs vary on and (`doubled`, Bend's
// every-writer build's count) those two waves of one dispatch write. A pixel only CA's writes: apart, and counted as
// lit (written_apart_lit) where CA's wrote 1 (the add-on clears the occlusion to 0 each frame: unwritten = lit).
std::vector<float> depth_values;

Comparison Compare(const Side& attila, const Side& ca, const std::vector<uint8_t>& doubled) {
  Comparison comparison;
  for (size_t p = 0; p < attila.value.size(); ++p) {
    if (attila.varying[p] != 0 || ca.varying[p] != 0) {
      ++comparison.racy;
      continue;
    }
    if (doubled[p] != 0) {
      ++comparison.doubled;
      if (attila.written[p] != 0 && ca.written[p] != 0
          && std::abs(static_cast<int>(attila.value[p]) - (255 - static_cast<int>(ca.value[p]))) > 1) {
        ++comparison.more_doubled;
      }
      continue;
    }
    if (attila.written[p] != ca.written[p]) {
      ++comparison.written_apart;
      if (attila.written[p] == 0 && ca.value[p] == 255) ++comparison.written_apart_lit;
      continue;
    }
    if (attila.written[p] == 0) continue;
    ++comparison.compared;
    const int gap = std::abs(static_cast<int>(attila.value[p]) - (255 - static_cast<int>(ca.value[p])));
    comparison.largest = std::max(comparison.largest, gap);
    if (gap == 0) {
      ++comparison.equal;
    } else if (gap == 1) {
      ++comparison.one_apart;
    } else {
      ++comparison.more;
      const double d = depth_values[p];
      const double view_z = Z_NEAR / (1 - d / (Z_FAR / (Z_FAR - Z_NEAR)));
      comparison.nearest = std::min(comparison.nearest, view_z);
      comparison.farthest = std::max(comparison.farthest, view_z);
      comparison.top = std::min(comparison.top, static_cast<UINT>(p / WIDTH));
      comparison.bottom = std::max(comparison.bottom, static_cast<UINT>(p / WIDTH));
      comparison.ca_darker += (255 - static_cast<int>(ca.value[p]) > static_cast<int>(attila.value[p])) ? 1 : 0;
    }
  }
  return comparison;
}

void Print(const char* name, const Comparison& c) {
  std::printf("   %s: %zu pixels compared, %zu equal (%.4f%%), %zu one code apart, %zu more (largest %d); %zu written by one side only "
              "(%zu of them CA's lit: the add-on's clear 0); %zu racy and %zu double-written left out (%zu of those more than a code apart)\n",
              name, c.compared, c.equal, 100.0 * c.equal / std::max<size_t>(c.compared, 1), c.one_apart, c.more, c.largest, c.written_apart,
              c.written_apart_lit, c.racy, c.doubled, c.more_doubled);
  if (c.more > 0) {
    std::printf("     the %zu more than a code apart: view distance %.1f-%.1f m, rows %u-%u, %zu of them darker in CA's\n", c.more, c.nearest, c.farthest,
                c.top, c.bottom, c.ca_darker);
  }
}

// Bend's every-writer build (BEND_SSS_ALL_WRITES) counting each pixel's writes per dispatch (BEND_SSS_TEST_DISPATCH_WRITES,
// u7: 16 bits a dispatch, 4 words a pixel past 64 bytes): 1 where one dispatch wrote the pixel twice or more.
std::vector<uint8_t> DoubleWrites(ID3D11ComputeShader* writes, const Frame& frame, const Output& output) {
  const UINT bytes = 64 + (16 * WIDTH * HEIGHT);
  const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0};
  ComPtr<ID3D11Buffer> counters;
  device->CreateBuffer(&desc, nullptr, &counters);
  D3D11_UNORDERED_ACCESS_VIEW_DESC raw = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  raw.Buffer = {0, bytes / 4, D3D11_BUFFER_UAV_FLAG_RAW};
  ComPtr<ID3D11UnorderedAccessView> counters_uav;
  device->CreateUnorderedAccessView(counters.Get(), &raw, &counters_uav);
  const UINT zeros[4] = {};
  context->ClearUnorderedAccessViewUint(counters_uav.Get(), zeros);
  context->CSSetUnorderedAccessViews(7, 1, counters_uav.GetAddressOf(), nullptr);
  RunAttila(writes, frame, output, 0);
  ID3D11UnorderedAccessView* none = nullptr;
  context->CSSetUnorderedAccessViews(7, 1, &none, nullptr);
  const auto words = ReadBuffer<uint32_t>(counters.Get(), bytes);
  std::vector<uint8_t> doubled(size_t{WIDTH} * HEIGHT, 0);
  for (size_t p = 0; p < doubled.size(); ++p) {
    for (int w = 0; w < 4; ++w) {
      const uint32_t word = words[16 + (p * 4) + w];
      if ((word & 0xFFFFu) >= 2u || (word >> 16) >= 2u) doubled[p] = 1;
    }
  }
  return doubled;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <CA's bend_sss_gpu.h>\n");
    return 2;
  }
  repository = argv[1];
  const std::string ca_header = argv[2];
  if (ReadFile(ca_header).size() < 20000) {
    std::printf("CA's header %s missing or short: INVALID\n", ca_header.c_str());
    return 5;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                               nullptr, &context))) {
    return 3;
  }
  const auto setup = CompileAttila("sss_setup.cs_5_0.hlsl", {});
  const Defines bend_own = {{"BEND_SSS_NEAR_LIGHT_SHARE", "0"}, {"BEND_SSS_TEST_FAR_CASTS", "1"}};
  const auto bend_skip = CompileAttila("sss_bend_short.cs_5_0.hlsl", bend_own);
  const auto bend_noskip = CompileAttila("sss_bend_short_noskip.cs_5_0.hlsl", bend_own);
  const auto bend_shipped = CompileAttila("sss_bend_short.cs_5_0.hlsl", {{"BEND_SSS_TEST_FAR_CASTS", "1"}});
  const auto bend_writes = CompileAttila("sss_bend_short_noskip.cs_5_0.hlsl",
                                         {{"BEND_SSS_NEAR_LIGHT_SHARE", "0"}, {"BEND_SSS_TEST_FAR_CASTS", "1"}, {"BEND_SSS_ALL_WRITES", "1"},
                                          {"BEND_SSS_TEST_DISPATCH_WRITES", "1"}});
  const std::string folder = ca_header.substr(0, ca_header.find_last_of("\\/"));
  const auto ca = Compile(CA_WRAPPER, "ca_wrapper", folder, "cs", {}, ca_header);
  if (!setup || !bend_skip || !bend_noskip || !bend_shipped || !bend_writes || !ca) return 3;

  depth_values = Depth();
  const D3D11_TEXTURE2D_DESC depth_desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA depth_init = {depth_values.data(), WIDTH * 4, 0};
  ComPtr<ID3D11Texture2D> depth_texture;
  device->CreateTexture2D(&depth_desc, &depth_init, &depth_texture);
  ComPtr<ID3D11ShaderResourceView> depth;
  device->CreateShaderResourceView(depth_texture.Get(), nullptr, &depth);
  // screen_space_shadows.hpp's border sampler (point, border 1: the far depth).
  const D3D11_SAMPLER_DESC border_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_BORDER,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_BORDER, .AddressW = D3D11_TEXTURE_ADDRESS_BORDER,
                                          .ComparisonFunc = D3D11_COMPARISON_NEVER, .BorderColor = {1.f, 1.f, 1.f, 1.f}, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> border;
  device->CreateSamplerState(&border_desc, &border);
  SssSettings settings = {.size = {WIDTH, HEIGHT}, .inverse_size = {1.f / WIDTH, 1.f / HEIGHT}, .thickness = 0.005f, .samples = 240,
                          .contrast = 4, .edge_threshold = 0.02f, .hard_samples = 4, .fade_samples = 8, .sun_direction = 1,
                          .render_size = {WIDTH, HEIGHT}};
  const Output output = MakeOutput();

  struct Sun {
    const char* name;
    V3 direction;  // travel
    bool in_view;
  };
  const Sun suns[] = {{"sun behind the camera, high", Unit({0.3, -0.8, 0.5}), false},
                      {"sun low from the side", Unit({-0.9, -0.3, 0.2}), false},
                      {"sun just above the view (ahead, low)", Unit({0.15, -0.25, -1.0}), false},
                      {"sun in view (on the horizon ahead)", Unit({-0.2, -0.02, -1.0}), true}};
  for (const Sun& sun : suns) {
    const Frame frame = Setup(setup.Get(), depth.Get(), border.Get(), settings, sun.direction);
    float light[4];
    std::memcpy(light, frame.light.data(), sizeof(light));
    int dispatches = 0;
    for (const auto& g : frame.groups) dispatches += (g[0] * g[1] * g[2] != 0) ? 1 : 0;
    std::printf("\n== %s: light coordinate (%.1f, %.1f, %.6f, %.0f), %d dispatches\n", sun.name, light[0], light[1], light[2], light[3], dispatches);
    if (dispatches == 0) {
      std::printf("   no dispatch: INVALID\n");
      ++invalid;
      continue;
    }
    const auto doubled = DoubleWrites(bend_writes.Get(), frame, output);
    size_t doubled_count = 0;
    for (const uint8_t d : doubled) doubled_count += d;
    std::printf("   Bend's every-writer build: %zu pixels written twice or more by one dispatch\n", doubled_count);
    std::vector<std::vector<uint8_t>> ca_runs;
    for (UINT run = 0; run < CA_RUNS; ++run) ca_runs.push_back(RunCa(ca.Get(), frame, output, static_cast<float>(run % 2), 4));
    const Side ca_side = Collect(ca_runs);
    size_t ca_written = 0, ca_varying = 0;
    for (size_t p = 0; p < ca_side.written.size(); ++p) ca_written += ca_side.written[p], ca_varying += ca_side.varying[p];
    std::printf("   CA's: %zu pixels written, %zu vary over %u runs (Bend's double writes)\n", ca_written, ca_varying, CA_RUNS);
    if (ca_written < size_t{WIDTH} * HEIGHT / 2) {
      std::printf("   CA's wrote under half the screen: INVALID\n");
      ++invalid;
    }
    for (const auto& [name, bend] : {std::pair{"sss_bend_short (block skip)", bend_skip.Get()}, std::pair{"sss_bend_short_noskip", bend_noskip.Get()}}) {
      const std::vector<std::vector<uint8_t>> runs = {RunAttila(bend, frame, output, 0), RunAttila(bend, frame, output, 1)};
      const Side side = Collect(runs);
      size_t varying = 0;
      for (const uint8_t v : side.varying) varying += v;
      Verdict(varying == 0, "   A/A %s twice (clears 0 / 1): %zu pixels apart", name, varying);
      const Comparison c = Compare(side, ca_side, doubled);
      Print(name, c);
      Verdict(c.more == 0 && c.compared > 0, "   S1 %s within 1 code of CA's", name);
      std::printf("   S2 (as written before data) %s writes the pixels CA's writes: %zu apart  %s\n", name, c.written_apart,
                  (c.written_apart == 0) ? "PASS" : "FAIL (information: see S2')");
      Verdict(c.written_apart == c.written_apart_lit, "   S2' (named after data) every pixel only CA's writes is lit there (the add-on clears to 0)");
    }
    if (sun.in_view) {
      const Side shipped = Collect({RunAttila(bend_shipped.Get(), frame, output, 0), RunAttila(bend_shipped.Get(), frame, output, 1)});
      const Comparison c = Compare(shipped, ca_side, doubled);
      Print("CONTROL C1 sss_bend_short at NearLightShare 0.5 (shipped)", c);
      Verdict(c.more > 0, "   C1 CONTROL the shipped NearLightShare 0.5 must FAIL S1 with the sun in view");
    }
    if (&sun == &suns[0]) {
      std::vector<std::vector<uint8_t>> contrast_runs;
      for (UINT run = 0; run < 2; ++run) contrast_runs.push_back(RunCa(ca.Get(), frame, output, static_cast<float>(run % 2), 2));
      const Side contrast = Collect(contrast_runs);
      const Side attila = Collect({RunAttila(bend_skip.Get(), frame, output, 0), RunAttila(bend_skip.Get(), frame, output, 1)});
      const Comparison c = Compare(attila, contrast, doubled);
      Print("CONTROL C2 CA's at contrast 2", c);
      Verdict(c.more > 0, "   C2 CONTROL CA's at contrast 2 must FAIL S1");
    }
  }
  std::printf("\n%s: %d FAIL, %d INVALID\n", (failures == 0 && invalid == 0) ? "ALL OK" : "NOT OK", failures, invalid);
  return (failures == 0 && invalid == 0) ? 0 : 1;
}
