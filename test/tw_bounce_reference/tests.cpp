// GT-VBGI's scalar Light Bounce (twattila/light_bounce_trace.hlsli, R-977 / U-VB3) against exact references: R-1959's
// gate (d_r1959_vbgi_1217 rev 2 sec. 6 with its Opus re-check; the bars, cells, arms and own choices frozen before any
// data in S\coord_1217\r1959_tests_result_1217.md sec. 1). On WARP at 3840 x 2160, the trace at Quarter (960 x 540):
// Attila's prepare -> levels -> trace drawn as light_bounce.hpp draws them on synthetic G-buffers and a camera (view
// space = world space, the camera at the origin looking along +z), averaged over the whole noise cycle (LB.frame 0-63:
// bitmask.hlsli BitmaskNoise repeats every 64 frames, and the history converges to the cycle's mean). C0 and every arm
// compile from one snapshot of src\games\twattila (run.ps1: atn-mods 91dc83c19, today's trace), the arms as source
// mutants of it (Includes; each mutation must match its text exactly once).
// The references (sec. 6.1): the paper's quantity E = (1/pi) Int L cos dw (Therrien, Levesque and Gilet 2023, "Screen
// Space Indirect Lighting with Visibility Bitmask"), Monte Carlo with RAYS cosine-weighted rays a reference texel (the pdf
// cos / pi cancels the weight) against the room's exact planes (RoomHit): a ray's nearest hit counts its surface's light
// where it lies on screen and, for E_vis, where the camera sees that point; E_vis (sphere) within the radius in 3D (every
// arm that keeps our 3D cut), E_vis (disk) within the screen radius at the receiver's depth (the paper's reach P);
// printed: E_all (hidden light counted) and E_vis without a radius. Back-Face on: only hits on planes facing the ray.
// Cells: the room (tw_bounce_sh's Room: a lit side wall, a floor, a back wall) without and with its thin pole at radius
// 3 m, and the same rooms x 5 at radius 20 m; G9 the G-buffer normals tilted, G9g the floor in strips, G9d the depth as
// D24 UNORM (with room x 20, 120 m deep). The run's exit code: 0 a VALID gate (V1, G4's seed validity, A/A and every
// control as it must); the arms' bars are the gate's measurements, tallied per arm with the official candidate.
// Block H (R-1993 rev 1.1, the white furnace): both plain rooms in G7's four cells, every surface's light 1 and each
// slice's sectors still open after its steps lit by that white light (FILL): every arm's twin + the fill (G7f, tallied),
// C8f's base (O1x + the fill), C8f (C8's mutant + the fill), C2f (C2's + the fill), C2d (a dip in frame 0 + the fill)
// and, in the two shipped cells, the anchors O1x and C8 without the fill against gate 1217_0824's printed lines.
// `--blocks H` at 64 frames exits 0 (BLOCK H VALID) or 1 (BLOCK H NOT VALID); a run with fewer frames, --first or any
// other partial block list is a smoke (exit 2).
// tests.exe <shader snapshot folder> [--frames N] [--blocks letters] [--first]
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <numbers>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../../src/games/twattila/light_bounce.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr double PI = std::numbers::pi;
constexpr double FOV_TAN = 0.57735;  // tan(30 degrees): a 60-degree vertical field of view (tw_bounce_sh's)
constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT SCALE = 4;  // Quarter (the shipped light_bounce_resolution 2)
constexpr UINT REFERENCE_STRIDE = 16;  // every 16th trace texel each way
constexpr int RAYS = 4096;
constexpr float THICKNESS = 0.15f;  // the test's second thickness: the Sliders' default (light_bounce.hpp:105)
// The Total War add-ons ship 0.10 m with Auto Thickness on (lighting_settings.hpp:101, fed to the bounce at :49).
constexpr float SHIPPED_THICKNESS = 0.10f;
// G9d: a Total War near / far (anti_aliasing.hpp:1603-1604's constants), standard z, the depth D24 UNORM.
constexpr double D24_NEAR = 0.1;
constexpr double D24_FAR = 1e5;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::string shader_folder;
UINT frames = 64;
int invalid = 0;

void Invalid(bool valid, const char* format, ...) {
  va_list args;
  va_start(args, format);
  std::vprintf(format, args);
  va_end(args);
  std::printf("  %s\n", valid ? "ok" : "INVALID");
  invalid += valid ? 0 : 1;
}

// While RENODX_TW_QUIET_LOCK's file exists (run.ps1: tools\tw\quiet_run.lock, another lane's timing run), the gate
// waits before its next scene or draw [OURS: the PC stays quiet for timing; the gate's numbers do not depend on time].
void WaitQuiet() {
  char path[MAX_PATH] = {};
  if (GetEnvironmentVariableA("RENODX_TW_QUIET_LOCK", path, sizeof(path)) == 0) return;
  bool said = false;
  while (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
    if (!said) std::printf("   (waiting while %s exists)\n", path);
    said = true;
    Sleep(30000);
  }
}

struct V3 {
  double x = 0;
  double y = 0;
  double z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double Dot(V3 a, V3 b) { return (a.x * b.x) + (a.y * b.y) + (a.z * b.z); }
V3 Cross(V3 a, V3 b) { return {(a.y * b.z) - (a.z * b.y), (a.z * b.x) - (a.x * b.z), (a.x * b.y) - (a.y * b.x)}; }
double Length(V3 a) { return std::sqrt(Dot(a, a)); }
V3 Unit(V3 a) {
  const double length = Length(a);
  return length > 1e-30 ? a * (1 / length) : a;
}
double Luminance(double r, double g, double b) { return (0.25 * r) + (0.5 * g) + (0.25 * b); }

std::vector<char> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A test arm's edit of one included file: `from` (exactly one match, LF line ends) becomes `to`.
struct Mutation {
  const char* file;
  std::string from;
  std::string to;
};

// Includes relative to the including file, as fxc; each mutation applied to its file (its line ends made LF first),
// `matches[i]` counting the files where mutation i matched exactly once (-1000 where it matched more than once).
class Includes final : public ID3DInclude {
 public:
  Includes(std::string folder, const std::vector<Mutation>& mutations, std::vector<int>* matches)
      : root_(std::move(folder)), mutations_(mutations), matches_(matches) {}

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    std::string folder = root_;
    for (const auto& [text, path] : opened_) {
      if (text->data() == parent) folder = path;
    }
    const std::string path = folder + "\\" + name;
    auto text = std::make_unique<std::vector<char>>(ReadFile(path));
    if (text->empty()) return E_FAIL;
    std::string source;
    for (size_t i = 0; i < mutations_.size(); ++i) {
      if (!path.ends_with(mutations_[i].file)) continue;
      if (source.empty()) {
        source.assign(text->begin(), text->end());
        for (size_t at = source.find("\r\n"); at != std::string::npos; at = source.find("\r\n", at)) source.erase(at, 1);
      }
      const size_t at = source.find(mutations_[i].from);
      if (at == std::string::npos) continue;
      if (source.find(mutations_[i].from, at + 1) != std::string::npos) {
        (*matches_)[i] = -1000;
        continue;
      }
      source.replace(at, mutations_[i].from.size(), mutations_[i].to);
      ++(*matches_)[i];
    }
    if (!source.empty()) text->assign(source.begin(), source.end());
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    opened_.emplace_back(std::move(text), path.substr(0, path.find_last_of("\\/")));
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID /*data*/) override { return S_OK; }

 private:
  std::string root_;
  const std::vector<Mutation>& mutations_;
  std::vector<int>* matches_;
  std::vector<std::pair<std::unique_ptr<std::vector<char>>, std::string>> opened_;
};

// As the build compiles it (fxc /O3, backwards compatible), from the snapshot; `found`: every mutation matched once.
std::vector<char> Compile(const std::string& file, const char* profile, const std::vector<Mutation>& mutations = {},
                          bool* found = nullptr) {
  const std::string path = shader_folder + "\\" + file;
  const auto text = ReadFile(path);
  const D3D_SHADER_MACRO macros[] = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {nullptr, nullptr}};
  std::vector<int> matches(mutations.size(), 0);
  Includes includes(path.substr(0, path.find_last_of("\\/")), mutations, &matches);
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), path.c_str(), macros, &includes, "main", profile,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &blob, &errors))) {
    std::printf("  %s: not compiled: %s\n", file.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return {};
  }
  if (found != nullptr) {
    *found = std::all_of(matches.begin(), matches.end(), [](int count) { return count == 1; });
    for (size_t i = 0; i < mutations.size(); ++i) {
      if (matches[i] != 1) std::printf("  mutation of %s not matched once: \"%.60s\"\n", mutations[i].file, mutations[i].from.c_str());
    }
  }
  const auto* bytes = static_cast<const char*>(blob->GetBufferPointer());
  return {bytes, bytes + blob->GetBufferSize()};
}

ComPtr<ID3D11PixelShader> PixelShader(const std::vector<char>& code) {
  ComPtr<ID3D11PixelShader> shader;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader))) return nullptr;
  return shader;
}

float HalfToFloat(uint16_t half) {
  const uint32_t exponent = (half >> 10) & 31u;
  const uint32_t mantissa = half & 1023u;
  float value = 0.f;
  if (exponent == 0) {
    value = std::ldexp(static_cast<float>(mantissa), -24);
  } else if (exponent == 31) {
    value = (mantissa != 0) ? NAN : INFINITY;
  } else {
    value = std::ldexp(static_cast<float>(mantissa | 1024u), static_cast<int>(exponent) - 25);
  }
  return ((half >> 15) != 0) ? -value : value;
}

// One channel of R11G11B10_FLOAT (no sign; `bits` mantissa bits, 5 exponent bits, bias 15).
float SmallFloat(uint32_t value, int bits) {
  const uint32_t mantissa = value & ((1u << bits) - 1u);
  const uint32_t exponent = value >> bits;
  if (exponent == 0) return std::ldexp(static_cast<float>(mantissa), -14 - bits);
  if (exponent == 31) return (mantissa != 0) ? NAN : INFINITY;
  return std::ldexp(static_cast<float>(mantissa | (1u << bits)), static_cast<int>(exponent) - 15 - bits);
}

UINT TexelBytes(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return 16;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R32G32_UINT:        return 8;
    default:                             return 4;  // R11G11B10_FLOAT, R32_FLOAT, R24G8
  }
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  std::vector<ComPtr<ID3D11RenderTargetView>> rtvs;
  std::vector<ComPtr<ID3D11ShaderResourceView>> level_srvs;
  UINT width = 0;
  UINT height = 0;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

Texture Make(UINT width, UINT height, DXGI_FORMAT format, UINT levels = 1, const void* data = nullptr) {
  Texture made = {.width = width, .height = height, .format = format};
  const D3D11_TEXTURE2D_DESC desc = {width, height, levels, 1, format, {1, 0}, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {data, width * TexelBytes(format), 0};
  if (FAILED(device->CreateTexture2D(&desc, (data != nullptr) ? &init : nullptr, &made.texture))
      || FAILED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv))) {
    std::printf("texture %u x %u format %d not made\n", width, height, format);
    std::exit(4);
  }
  for (UINT level = 0; level < levels; ++level) {
    D3D11_RENDER_TARGET_VIEW_DESC target = {.Format = format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
    target.Texture2D.MipSlice = level;
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
    view.Texture2D = {level, 1};
    made.rtvs.emplace_back();
    made.level_srvs.emplace_back();
    device->CreateRenderTargetView(made.texture.Get(), &target, &made.rtvs.back());
    device->CreateShaderResourceView(made.texture.Get(), &view, &made.level_srvs.back());
  }
  return made;
}

// Level 0's texels, 4 words each (16-bit floats widened; other formats' bytes as they are).
std::vector<std::array<uint32_t, 4>> ReadBack(const Texture& from) {
  const D3D11_TEXTURE2D_DESC desc = {from.width, from.height, 1, 1, from.format, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, &staging);
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, from.texture.Get(), 0, nullptr);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::printf("texture not read back\n");
    std::exit(4);
  }
  const UINT bytes = TexelBytes(from.format);
  const bool halves = (from.format == DXGI_FORMAT_R16G16B16A16_FLOAT);
  std::vector<std::array<uint32_t, 4>> texels(size_t{from.width} * from.height);
  for (UINT y = 0; y < from.height; ++y) {
    const auto* row = static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch);
    for (UINT x = 0; x < from.width; ++x) {
      auto& texel = texels[(size_t{y} * from.width) + x];
      const uint8_t* at = row + (size_t{x} * bytes);
      if (halves) {
        for (UINT c = 0; c < 4; ++c) {
          uint16_t half = 0;
          std::memcpy(&half, at + (c * 2), 2);
          texel[c] = std::bit_cast<uint32_t>(HalfToFloat(half));
        }
      } else {
        std::memcpy(texel.data(), at, bytes);
      }
    }
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

ComPtr<ID3D11VertexShader> full_screen;
std::array<ComPtr<ID3D11Buffer>, 13> constant_buffers;  // b10 / b11 the cameras, b12 LB

void SetConstants(UINT slot, const void* data, UINT bytes) {
  auto& buffer = constant_buffers[slot];
  const UINT size = (bytes + 15) & ~15u;
  if (!buffer) {
    const D3D11_BUFFER_DESC desc = {size, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    device->CreateBuffer(&desc, nullptr, &buffer);
  }
  std::vector<uint8_t> padded(size);
  std::memcpy(padded.data(), data, bytes);
  context->UpdateSubresource(buffer.Get(), 0, nullptr, padded.data(), 0, 0);
}

using Views = std::vector<std::pair<UINT, ID3D11ShaderResourceView*>>;

// A full-screen triangle into `targets`, every other view slot empty (tw_bounce_sh's Draw); `blend` for the sums only.
void Draw(ID3D11PixelShader* shader, const std::vector<ID3D11RenderTargetView*>& targets, const Views& views, UINT width, UINT height,
          ID3D11BlendState* blend = nullptr) {
  std::array<ID3D11ShaderResourceView*, 64> none = {};
  context->PSSetShaderResources(0, static_cast<UINT>(none.size()), none.data());
  context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
  context->OMSetBlendState(blend, nullptr, 0xFFFFFFFFu);
  for (const auto& [slot, view] : views) context->PSSetShaderResources(slot, 1, &view);
  std::array<ID3D11Buffer*, 13> buffers = {};
  for (size_t i = 0; i < buffers.size(); ++i) buffers[i] = constant_buffers[i].Get();
  context->PSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  const D3D11_VIEWPORT viewport = {0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
  context->RSSetViewports(1, &viewport);
  context->IASetInputLayout(nullptr);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(3, 0);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
}

// The camera (light_bounce.hlsli's camera_VS_PS, tw_bounce_sh's SetCamera): view = identity; the depth buffer value
// 1 / z, or (G9d) the standard-z value of D24_NEAR / D24_FAR, which the inverse projection's last column turns back
// into 1 / z = 1 / near - value x (far - near) / (near x far).
constexpr double A = FOV_TAN * WIDTH / HEIGHT;  // tan of half the horizontal field of view
constexpr double B = FOV_TAN;

void SetCamera(bool d24) {
  std::array<float, 120> c = {};
  const auto set = [&](int index, double x, double y, double z, double w) {
    c[index * 4] = static_cast<float>(x), c[(index * 4) + 1] = static_cast<float>(y);
    c[(index * 4) + 2] = static_cast<float>(z), c[(index * 4) + 3] = static_cast<float>(w);
  };
  for (int base : {1, 13}) {
    set(base, 1, 0, 0, 0), set(base + 1, 0, 1, 0, 0), set(base + 2, 0, 0, 1, 0), set(base + 3, 0, 0, 0, 1);
  }
  for (int base : {5, 9}) {
    set(base, 1 / A, 0, 0, 0), set(base + 1, 0, 1 / B, 0, 0), set(base + 2, 0, 0, 0, 1), set(base + 3, 0, 0, 1, 0);
  }
  set(17, A, 0, 0, 0), set(18, 0, B, 0, 0), set(19, 0, 0, 0, 1);
  if (d24) {
    set(20, 0, 0, -(D24_FAR - D24_NEAR) / (D24_NEAR * D24_FAR), 1 / D24_NEAR);
  } else {
    set(20, 0, 0, 1, 0);
  }
  set(27, WIDTH, HEIGHT, 1.0 / WIDTH, 1.0 / HEIGHT);
  set(29, WIDTH, HEIGHT, 1.0 / WIDTH, 1.0 / HEIGHT);
  SetConstants(10, c.data(), sizeof(c));
  SetConstants(11, c.data(), sizeof(c));
}

// A full-size pixel's view-space position at a depth buffer value 1 / z (light_bounce.hlsli BounceViewPositionAt).
V3 Position(double x, double y, double depth) {
  const double ndc_x = ((x + 0.5) / WIDTH * 2) - 1;
  const double ndc_y = 1 - ((y + 0.5) / HEIGHT * 2);
  return V3{A * ndc_x, B * ndc_y, 1} * (1 / depth);
}

// The prepared normal's decode (light_bounce_geometry.hlsli LoadGeometry).
V3 DecodeNormal(uint32_t packed) {
  V3 n = {(static_cast<float>(packed & 0xFFFFu) / 65535.f * 2.f) - 1.f, (static_cast<float>(packed >> 16) / 65535.f * 2.f) - 1.f, 0};
  n.z = 1 - std::abs(n.x) - std::abs(n.y);
  const double fold = std::clamp(-n.z, 0.0, 1.0);
  n.x += (n.x >= 0) ? -fold : fold;
  n.y += (n.y >= 0) ? -fold : fold;
  return Unit(n);
}

// A cell's room: tw_bounce_sh's Room x `size` (the back wall z = 6 size, a lit side wall x = -size, the floor
// y = -1.2 size, the thin dark pole at z = 3.9 size); G9's tilted G-buffer normals, G9g's floor in strips, G9d's depth.
struct Geometry {
  std::string name;
  double size = 1;
  bool pole = false;
  double radius = 3;
  double bump = 0;   // G9: the G-buffer normals tilted by a per-pixel hash, up to this (radians)
  double slope = 0;  // G9g: the floor's strips' slope (radians; 0 flat)
  bool d24 = false;  // G9d: the depth buffer D24 UNORM, standard z, D24_NEAR / D24_FAR
};

// RoomHit's surface ids, the scenes' too: 0 none, 1 the side wall, 2 the floor, 3 the pole, 4 the back wall.
constexpr int SURFACES = 5;
constexpr std::array<const char*, SURFACES> SURFACE_NAMES = {"none", "side wall", "floor", "pole", "back wall"};

// G9g's floor (d_r1959 sec. 6.2): y = -1.2 size + h(z), h a triangle wave along the view: strips half a period long
// (the period 0.5 m x size), strip k rising (k even) or falling (k odd) at the slope from z = k x half to (k + 1) x half.
double StripHalf(double size) { return 0.25 * size; }
double StripRise(const Geometry& room, int k) { return ((k % 2 == 0) ? 1.0 : -1.0) * std::tan(room.slope); }

// The geometric normal of `surface` at `at` (the floor's strip there), facing the room.
V3 SurfaceNormal(const Geometry& room, int surface, V3 at) {
  switch (surface) {
    case 1:  return {1, 0, 0};
    case 2: {
      if (room.slope == 0) return {0, 1, 0};
      const int k = std::clamp(static_cast<int>(std::floor(at.z / StripHalf(room.size))), 0, static_cast<int>(std::lround(6 / 0.25)) - 1);
      return Unit({0, 1, -StripRise(room, k)});
    }
    default: return {0, 0, -1};  // the back wall and the pole face the camera
  }
}

// The room's surfaces, exactly: the nearest hit of a ray from `origin` (0 none), its distance in *t.
int RoomHit(const Geometry& room, V3 origin, V3 dir, double* t) {
  const double size = room.size;
  int surface = 0;
  double nearest = 1e30;
  const auto take = [&](double hit, int id) {
    if (hit > 1e-6 && hit < nearest) nearest = hit, surface = id;
  };
  if (std::abs(dir.z) > 1e-12) {
    const double hit = (6 * size - origin.z) / dir.z;
    const V3 h = origin + (dir * hit);
    if (h.x >= -size && h.y >= -1.2 * size) take(hit, 4);
  }
  if (std::abs(dir.x) > 1e-12) {
    const double hit = (-size - origin.x) / dir.x;
    const V3 h = origin + (dir * hit);
    if (h.y >= -1.2 * size && h.z <= 6 * size) take(hit, 1);
  }
  if (room.slope == 0) {
    if (std::abs(dir.y) > 1e-12) {
      const double hit = (-1.2 * size - origin.y) / dir.y;
      const V3 h = origin + (dir * hit);
      if (h.x >= -size && h.z <= 6 * size) take(hit, 2);
    }
  } else {
    const double half = StripHalf(size);
    const int strips = static_cast<int>(std::lround(6 * size / half));
    for (int k = 0; k < strips; ++k) {
      const double rise = StripRise(room, k);
      const double start = k * half;
      const double base = ((k % 2 == 0) ? 0.0 : std::tan(room.slope) * half) - (1.2 * size);
      const double across = dir.y - (rise * dir.z);
      if (std::abs(across) <= 1e-12) continue;
      const double hit = (base + (rise * (origin.z - start)) - origin.y) / across;
      const V3 h = origin + (dir * hit);
      if (h.x >= -size && h.z >= start && h.z <= start + half && h.z <= 6 * size) take(hit, 2);
    }
  }
  if (room.pole && std::abs(dir.z) > 1e-12) {
    const double hit = (3.9 * size - origin.z) / dir.z;
    const V3 h = origin + (dir * hit);
    if (h.x >= -0.75 * size && h.x <= -0.65 * size && h.y >= -1.2 * size && h.y <= 0.8 * size) take(hit, 3);
  }
  *t = nearest;
  return surface;
}

// Chris Wellons' lowbias32 (hash-prospector): G9's per-pixel tilt.
uint32_t Hash(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}

// Runs `rows(first, step)` on THREADS threads, each every THREADS-th row from its own first.
constexpr UINT THREADS = 8;  // half of ATN's 16 V-cache threads
template <typename Rows>
void Parallel(UINT first, UINT step, const Rows& rows) {
  std::vector<std::thread> threads;
  for (UINT thread = 0; thread < THREADS; ++thread) threads.emplace_back(rows, first + (thread * step), THREADS * step);
  for (auto& thread : threads) thread.join();
}

// The G-buffer as light_bounce.hlsli reads it: the normal (x 0.5 + 0.5), the depth buffer value (1 / z; G9d also the
// D24 UNORM words of the standard-z value), and each pixel's surface.
struct Scene {
  std::vector<std::array<float, 4>> normal;
  std::vector<float> depth;
  std::vector<uint32_t> d24;
  std::vector<uint8_t> surface;
};

Scene Build(const Geometry& room) {
  Scene scene;
  const size_t count = size_t{WIDTH} * HEIGHT;
  scene.normal.resize(count), scene.depth.resize(count), scene.surface.resize(count);
  if (room.d24) scene.d24.resize(count);
  Parallel(0, 1, [&](UINT first, UINT step) {
    for (UINT y = first; y < HEIGHT; y += step) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t i = (size_t{y} * WIDTH) + x;
        const V3 ray = Unit(Position(x, y, 1));
        double t = 0;
        const int surface = RoomHit(room, {}, ray, &t);
        scene.surface[i] = static_cast<uint8_t>(surface);
        if (surface == 0) continue;  // nothing (none in these rooms): depth 0, the sky
        const double z = t * ray.z;
        V3 n = SurfaceNormal(room, surface, ray * t);
        if (room.bump > 0) {
          const uint32_t first_hash = Hash(static_cast<uint32_t>(i));
          const double tilt = room.bump * std::sqrt(first_hash / 4294967296.0);
          const double azimuth = 2 * PI * (Hash(first_hash ^ 0x9E3779B9u) / 4294967296.0);
          const V3 helper = (std::abs(n.x) < 0.9) ? V3{1, 0, 0} : V3{0, 1, 0};
          const V3 t1 = Unit(Cross(helper, n));
          const V3 t2 = Cross(n, t1);
          n = Unit((n * std::cos(tilt)) + (((t1 * std::cos(azimuth)) + (t2 * std::sin(azimuth))) * std::sin(tilt)));
        }
        scene.normal[i] = {static_cast<float>((n.x * 0.5) + 0.5), static_cast<float>((n.y * 0.5) + 0.5), static_cast<float>((n.z * 0.5) + 0.5), 0.f};
        scene.depth[i] = static_cast<float>(1 / z);
        if (room.d24) {
          const double value = D24_FAR / (D24_FAR - D24_NEAR) * (1 - (D24_NEAR / z));
          scene.d24[i] = static_cast<uint32_t>(std::lround(std::clamp(value, 0.0, 1.0) * 16777215.0));
        }
      }
    }
  });
  return scene;
}

// The light each surface sends: the room's own (NORMAL), every surface 1 (WHITE, G7), or G5's three lit surfaces at
// once in three channels (CHANNELS: the side wall red, the floor green, the back wall blue; the pole dark).
enum class LightSet { NORMAL, WHITE, CHANNELS };
constexpr std::array<std::array<float, 3>, SURFACES> NORMAL_LIGHTS = {
    std::array<float, 3>{0.f, 0.f, 0.f}, {2.f, 1.2f, 0.6f}, {0.25f, 0.25f, 0.25f}, {0.02f, 0.02f, 0.02f}, {0.08f, 0.1f, 0.12f}};
constexpr std::array<std::array<float, 3>, SURFACES> CHANNEL_LIGHTS = {
    std::array<float, 3>{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 0.f}, {0.f, 0.f, 1.f}};

constexpr UINT TRACE_WIDTH = WIDTH / SCALE;
constexpr UINT TRACE_HEIGHT = HEIGHT / SCALE;
const UINT LEVELS = std::min<UINT>(6, std::bit_width(std::max(TRACE_WIDTH, TRACE_HEIGHT)));

// The prepared textures of one scene and light (prepare + levels, drawn once: no history, nothing moves), the trace's
// target and the frames' sums (sum: added; peak: the largest of each texel over the frames; low: the smallest).
struct Prepared {
  Texture light, geometry, history, traced, sum, peak, low;
  bool d24 = false;
  std::vector<V3> cpu_normal;               // level 0's normals, decoded
  std::array<float, 3> light_max = {};      // level 0's largest light per channel (G6)
};

LightBounceConstants Settings(double radius, float thickness, UINT steps, bool auto_thickness, bool backface) {
  return {
      .strength = 1.f,
      .radius = static_cast<float>(radius),
      .thickness = thickness,
      .steps = static_cast<float>(steps),
      .slices = 1.f,
      .scale = static_cast<float>(SCALE),
      .history = 0.f,
      .frame = 0.f,
      .bounces = 0.f,
      .checkerboard = 0.f,
      .backface = backface ? 1.f : 0.f,
      .auto_thickness = auto_thickness ? 1.f : 0.f,
      .region_width = static_cast<float>(TRACE_WIDTH),
      .region_height = static_cast<float>(TRACE_HEIGHT),
      .level0_width = static_cast<float>(TRACE_WIDTH),
  };
}

struct Passes {
  ComPtr<ID3D11PixelShader> prepare, levels, accumulate;
  ComPtr<ID3D11BlendState> accumulate_blend;
};

Prepared Prepare(const Scene& scene, LightSet set, bool d24, const Passes& passes) {
  constexpr DXGI_FORMAT RGBA32 = DXGI_FORMAT_R32G32B32A32_FLOAT;
  const size_t count = size_t{WIDTH} * HEIGHT;
  std::vector<std::array<float, 4>> lights(count);
  for (size_t i = 0; i < count; ++i) {
    std::array<float, 3> light = {1.f, 1.f, 1.f};
    if (set == LightSet::NORMAL) light = NORMAL_LIGHTS[scene.surface[i]];
    if (set == LightSet::CHANNELS) light = CHANNEL_LIGHTS[scene.surface[i]];
    lights[i] = {light[0], light[1], light[2], 1.f};
  }
  const Texture light = Make(WIDTH, HEIGHT, RGBA32, 1, lights.data());
  lights = {};
  const Texture normal = Make(WIDTH, HEIGHT, RGBA32, 1, scene.normal.data());
  const std::vector<std::array<float, 4>> colours(count, {std::sqrt(0.7f), std::sqrt(0.7f), std::sqrt(0.7f), 0.f});
  const Texture colour = Make(WIDTH, HEIGHT, RGBA32, 1, colours.data());
  ComPtr<ID3D11ShaderResourceView> depth_view;
  Texture depth;
  if (d24) {
    // A real D24 UNORM depth (R24_UNORM_X8 view): the shader reads the unorm value, as from a depth-stencil buffer.
    ComPtr<ID3D11Texture2D> texture;
    const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA init = {scene.d24.data(), WIDTH * 4, 0};
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
    view.Texture2D = {0, 1};
    if (FAILED(device->CreateTexture2D(&desc, &init, &texture)) || FAILED(device->CreateShaderResourceView(texture.Get(), &view, &depth_view))) {
      std::printf("D24 depth not made\n");
      std::exit(4);
    }
  } else {
    depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, scene.depth.data());
    depth_view = depth.srv;
  }
  Prepared prepared = {.light = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, LEVELS),
                       .geometry = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT, LEVELS),
                       .history = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT),
                       .traced = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT),
                       .sum = Make(TRACE_WIDTH, TRACE_HEIGHT, RGBA32),
                       .peak = Make(TRACE_WIDTH, TRACE_HEIGHT, RGBA32),
                       .low = Make(TRACE_WIDTH, TRACE_HEIGHT, RGBA32),
                       .d24 = d24};
  constexpr float ZERO[4] = {};
  context->ClearRenderTargetView(prepared.history.rtvs[0].Get(), ZERO);
  SetCamera(d24);
  const LightBounceConstants lb = Settings(3, THICKNESS, 32, false, false);
  SetConstants(12, &lb, sizeof(lb));
  Draw(passes.prepare.Get(), {prepared.light.rtvs[0].Get(), prepared.geometry.rtvs[0].Get()},
       {{40, light.srv.Get()}, {41, prepared.history.srv.Get()}, {42, normal.srv.Get()}, {43, colour.srv.Get()}, {45, depth_view.Get()}},
       TRACE_WIDTH, TRACE_HEIGHT);
  for (UINT level = 1; level < LEVELS; ++level) {
    Draw(passes.levels.Get(), {prepared.light.rtvs[level].Get(), prepared.geometry.rtvs[level].Get()},
         {{46, prepared.light.level_srvs[level - 1].Get()}, {47, prepared.geometry.level_srvs[level - 1].Get()}},
         std::max(TRACE_WIDTH >> level, 1u), std::max(TRACE_HEIGHT >> level, 1u));
  }
  const auto lights_read = ReadBack(prepared.light);
  const auto geometry = ReadBack(prepared.geometry);
  for (size_t i = 0; i < lights_read.size(); ++i) {
    const uint32_t packed = lights_read[i][0];
    const std::array<float, 3> texel_light = {SmallFloat(packed & 0x7FFu, 6), SmallFloat((packed >> 11) & 0x7FFu, 6), SmallFloat(packed >> 22, 5)};
    for (int c = 0; c < 3; ++c) prepared.light_max[c] = std::max(prepared.light_max[c], texel_light[c]);
    prepared.cpu_normal.push_back(DecodeNormal(geometry[i][1]));
  }
  return prepared;
}

// The 64-frame cycle of one trace, at the reference texels (sec. 6.1's reference texels: every 16th trace texel).
struct Traced {
  std::vector<std::array<double, 3>> mean;        // the cycle's mean rgb at each reference texel
  std::vector<double> first_half, second_half;    // its two half cycles' luminance there (the trace's own noise)
  bool finite = true;                             // G3: every texel of every frame finite (the sums' channels)
  std::array<float, 3> peak = {};                 // G6: the largest texel of any frame, per channel
  double largest_mean = 0;                        // G7: the largest cycle mean of any texel and channel
  // G7f's lower side (block H), over the traced texels only: the sum's alpha (the texel's distance, T:49) above 0.
  float smallest = 1e30f;                         // the smallest texel of any frame and rgb channel
  double smallest_mean = 1e30;                    // the smallest cycle mean of any rgb channel
  size_t traced_texels = 0;
};

// The trace drawn for frames 0 to `frames` - 1, each frame added into `sum`, maxed into `peak` and minned into `low` on
// the GPU (one read at the half cycle and one at the end).
Traced Trace(const Prepared& prepared, const Passes& passes, ID3D11PixelShader* trace, LightBounceConstants lb, const std::vector<size_t>& texels) {
  constexpr float ZERO[4] = {};
  constexpr float LOW_CLEAR[4] = {1e30f, 1e30f, 1e30f, 1e30f};
  context->ClearRenderTargetView(prepared.sum.rtvs[0].Get(), ZERO);
  context->ClearRenderTargetView(prepared.peak.rtvs[0].Get(), ZERO);
  context->ClearRenderTargetView(prepared.low.rtvs[0].Get(), LOW_CLEAR);
  SetCamera(prepared.d24);
  std::vector<std::array<uint32_t, 4>> half;
  for (UINT frame = 0; frame < frames; ++frame) {
    lb.frame = static_cast<float>(frame);
    SetConstants(12, &lb, sizeof(lb));
    Draw(trace, {prepared.traced.rtvs[0].Get()},
         {{41, prepared.history.srv.Get()}, {46, prepared.light.srv.Get()}, {47, prepared.geometry.srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT);
    Draw(passes.accumulate.Get(), {prepared.sum.rtvs[0].Get(), prepared.peak.rtvs[0].Get(), prepared.low.rtvs[0].Get()},
         {{0, prepared.traced.srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT, passes.accumulate_blend.Get());
    if (frame + 1 == frames / 2) half = ReadBack(prepared.sum);
  }
  const auto sum = ReadBack(prepared.sum);
  const auto peak = ReadBack(prepared.peak);
  const auto low = ReadBack(prepared.low);
  Traced traced;
  const auto channel = [](const std::array<uint32_t, 4>& texel, int c) { return static_cast<double>(std::bit_cast<float>(texel[c])); };
  for (size_t i = 0; i < sum.size(); ++i) {
    for (int c = 0; c < 4; ++c) traced.finite = traced.finite && std::isfinite(channel(sum[i], c));
    for (int c = 0; c < 3; ++c) {
      traced.peak[c] = std::max(traced.peak[c], std::bit_cast<float>(peak[i][c]));
      traced.largest_mean = std::max(traced.largest_mean, channel(sum[i], c) / frames);
    }
    // A NaN drops out of std::min (it keeps the left value): `finite` is the check that catches one (block H's S2).
    if (channel(sum[i], 3) > 0) {
      ++traced.traced_texels;
      for (int c = 0; c < 3; ++c) {
        traced.smallest = std::min(traced.smallest, std::bit_cast<float>(low[i][c]));
        traced.smallest_mean = std::min(traced.smallest_mean, channel(sum[i], c) / frames);
      }
    }
  }
  const double first_count = frames / 2;
  const double second_count = frames - (frames / 2);
  for (const size_t i : texels) {
    traced.mean.push_back({channel(sum[i], 0) / frames, channel(sum[i], 1) / frames, channel(sum[i], 2) / frames});
    traced.first_half.push_back(Luminance(channel(half[i], 0), channel(half[i], 1), channel(half[i], 2)) / first_count);
    traced.second_half.push_back(Luminance(channel(sum[i], 0) - channel(half[i], 0), channel(sum[i], 1) - channel(half[i], 1),
                                           channel(sum[i], 2) - channel(half[i], 2))
                                 / second_count);
  }
  return traced;
}

// The references (sec. 6.1) of one scene: per reference texel the share of its rays whose nearest hit counts, by
// domain, by facing (0 every hit, 1 only hits on planes facing the ray: Back-Face on) and by the surface hit; a light
// set's reference is then the sum over surfaces of its light x that share.
enum Domain { SPHERE_VIS, DISK_VIS, SPHERE_ALL, DISK_ALL, OPEN_VIS, DOMAINS };
constexpr std::array<const char*, DOMAINS> DOMAIN_NAMES = {"E_vis (sphere)", "E_vis (disk)", "E_all (sphere)", "E_all (disk)", "E_vis (no radius)"};

struct Reference {
  std::vector<size_t> texels;  // the reference texels' trace texel indices
  std::vector<int> surface;    // each one's own surface (its top-left pixel's)
  std::vector<std::array<std::array<std::array<float, SURFACES>, 2>, DOMAINS>> share;
};

// RAYS cosine-weighted rays per reference texel from its exact place (the exact depth, also in G9d), around the
// prepared normal (G9: the tilted one; rays below the geometric plane carry nothing); `seed` per texel.
Reference MakeReference(const Geometry& room, const Scene& scene, const Prepared& prepared, uint32_t seed) {
  Reference reference;
  for (UINT y = REFERENCE_STRIDE / 2; y < TRACE_HEIGHT; y += REFERENCE_STRIDE) {
    for (UINT x = REFERENCE_STRIDE / 2; x < TRACE_WIDTH; x += REFERENCE_STRIDE) {
      const size_t pixel = (size_t{y} * SCALE * WIDTH) + (size_t{x} * SCALE);
      const double depth = scene.depth[pixel];
      if (!(depth > 1e-5 && depth < 1e3)) continue;
      reference.texels.push_back((size_t{y} * TRACE_WIDTH) + x);
      reference.surface.push_back(scene.surface[pixel]);
    }
  }
  reference.share.resize(reference.texels.size());
  const auto texel_of = [](V3 q, double* px, double* py) {
    // The full-size pixel q projects to (the inverse of Position), and whether its trace texel is on screen.
    *px = (((q.x / (q.z * A)) * 0.5 + 0.5) * WIDTH) - 0.5;
    *py = ((0.5 - (q.y / (q.z * B)) * 0.5) * HEIGHT) - 0.5;
    const double sx = std::floor((*px + 0.5) / SCALE);
    const double sy = std::floor((*py + 0.5) / SCALE);
    return sx >= 0 && sy >= 0 && sx < TRACE_WIDTH && sy < TRACE_HEIGHT;
  };
  Parallel(0, 1, [&](UINT first, UINT step) {
    std::uniform_real_distribution<double> uniform(0, 1);
    for (size_t k = first; k < reference.texels.size(); k += step) {
      const size_t i = reference.texels[k];
      const UINT x = static_cast<UINT>(i % TRACE_WIDTH);
      const UINT y = static_cast<UINT>(i / TRACE_WIDTH);
      const size_t pixel = (size_t{y} * SCALE * WIDTH) + (size_t{x} * SCALE);
      const V3 p = Position(x * SCALE, y * SCALE, scene.depth[pixel]);
      const double distance = Length(p);
      std::mt19937_64 rng(seed + i);
      V3 n = prepared.cpu_normal[i];
      if (Dot(n, p * -1) < 0) n = n * -1;
      V3 geometric = SurfaceNormal(room, reference.surface[k], p);
      if (Dot(geometric, p * -1) < 0) geometric = geometric * -1;
      const V3 helper = (std::abs(n.x) < 0.9) ? V3{1, 0, 0} : V3{0, 1, 0};
      const V3 t = Unit(Cross(helper, n));
      const V3 b = Cross(n, t);
      // T:69's radius without the cap, in trace texels (BouncePixelsPerMetre(distance) / LB.scale).
      const double radius_texels = room.radius * 0.5 * HEIGHT / B / distance / SCALE;
      std::array<std::array<std::array<double, SURFACES>, 2>, DOMAINS> counts = {};
      for (int ray = 0; ray < RAYS; ++ray) {
        const double r1 = uniform(rng);
        const double r2 = uniform(rng);
        const double sr = std::sqrt(r1);
        const V3 dir = Unit((t * (sr * std::cos(2 * PI * r2))) + (b * (sr * std::sin(2 * PI * r2))) + (n * std::sqrt(1 - r1)));
        if (room.bump > 0 && Dot(dir, geometric) <= 0) continue;
        const V3 origin = p + (n * (1e-4 * distance));
        double hit_t = 0;
        const int surface = RoomHit(room, origin, dir, &hit_t);
        if (surface == 0) continue;
        const V3 q = origin + (dir * hit_t);
        double px = 0;
        double py = 0;
        if (q.z <= 1e-3 || !texel_of(q, &px, &py)) continue;
        const double q_length = Length(q);
        double camera_t = 0;
        const bool visible = RoomHit(room, {}, q * (1 / q_length), &camera_t) != 0 && camera_t >= q_length * (1 - 1e-6);
        const bool sphere = hit_t <= room.radius;
        const bool disk = std::hypot(((px + 0.5) / SCALE) - (x + 0.5), ((py + 0.5) / SCALE) - (y + 0.5)) <= radius_texels;
        const bool front = Dot(SurfaceNormal(room, surface, q), dir) < 0;
        const std::array<bool, DOMAINS> counted = {sphere && visible, disk && visible, sphere, disk, visible};
        for (int domain = 0; domain < DOMAINS; ++domain) {
          if (!counted[domain]) continue;
          counts[domain][0][surface] += 1;
          if (front) counts[domain][1][surface] += 1;
        }
      }
      for (int domain = 0; domain < DOMAINS; ++domain) {
        for (int facing = 0; facing < 2; ++facing) {
          for (int surface = 0; surface < SURFACES; ++surface) {
            reference.share[k][domain][facing][surface] = static_cast<float>(counts[domain][facing][surface] / RAYS);
          }
        }
      }
    }
  });
  return reference;
}

using SurfaceLights = std::array<double, SURFACES>;
constexpr SurfaceLights NORMAL_LUMINANCE = {0, 1.25, 0.25, 0.02, 0.1};  // Luminance of NORMAL_LIGHTS
constexpr SurfaceLights WHITE_LUMINANCE = {0, 1, 1, 1, 1};

std::vector<double> Values(const Reference& reference, Domain domain, bool front, const SurfaceLights& light) {
  std::vector<double> values(reference.texels.size(), 0.0);
  for (size_t k = 0; k < values.size(); ++k) {
    for (int surface = 1; surface < SURFACES; ++surface) values[k] += light[surface] * reference.share[k][domain][front ? 1 : 0][surface];
  }
  return values;
}

struct Score {
  double bias = 0;
  double error = 0;
  size_t texels = 0;
};

// Over the reference texels whose reference is above 1 % of the scene's largest; `which` (a surface id) only that
// surface's texels, 0 all.
Score Compare(const std::vector<double>& trace, const std::vector<double>& reference, const std::vector<int>& surfaces, int which = 0) {
  const double largest = *std::max_element(reference.begin(), reference.end());
  double sum_trace = 0;
  double sum_reference = 0;
  double sum_error = 0;
  Score score;
  for (size_t k = 0; k < reference.size(); ++k) {
    if (!(reference[k] > 0.01 * largest) || (which != 0 && surfaces[k] != which)) continue;
    sum_trace += trace[k];
    sum_reference += reference[k];
    sum_error += std::abs(trace[k] - reference[k]);
    ++score.texels;
  }
  score.bias = (sum_trace - sum_reference) / std::max(sum_reference, 1e-30);
  score.error = sum_error / std::max(sum_reference, 1e-30);
  return score;
}

std::vector<double> Lum(const std::vector<std::array<double, 3>>& rgb) {
  std::vector<double> lum(rgb.size());
  for (size_t i = 0; i < rgb.size(); ++i) lum[i] = Luminance(rgb[i][0], rgb[i][1], rgb[i][2]);
  return lum;
}

// The gated surfaces (G4): the side wall, the floor, the back wall.
constexpr std::array<int, 3> GATED_SURFACES = {1, 2, 4};

// The arms (sec. 6.4) and controls as source mutants of today's trace (T = light_bounce_trace.hlsli, B = bitmask.hlsli).
const Mutation F1 = {"light_bounce_trace.hlsli", "min(LB.radius * BouncePixelsPerMetre(distance) / LB.scale, 0.25f * viewport.y)",
                     "LB.radius * BouncePixelsPerMetre(distance) / LB.scale"};  // T:69, no cap (Alg. 1 l. 5)
const Mutation P = {"light_bounce_trace.hlsli", "if (!(delta_length > 1e-4f) || delta_length > LB.radius) continue;",
                    "if (!(delta_length > 1e-4f)) continue;"};  // T:137, no 3D cut (the paper's reach)
const Mutation R5 = {"light_bounce_trace.hlsli", "const float thickness = LB.thickness * (1.f + 0.02f * distance);",
                     "const float thickness = (LB.radius / 5.f) * (1.f + 0.02f * distance);"};  // T:76, SSRT3's ratio
const Mutation R12 = {"light_bounce_trace.hlsli", "const float thickness = LB.thickness * (1.f + 0.02f * distance);",
                      "const float thickness = (LB.radius / 12.f) * (1.f + 0.02f * distance);"};  // three.js's ratio
// T:165: the reference code's receiver-cosine gate (SSRTCS.compute:278-280): no light from a sample at or below the
// receiver's plane, its sectors still occluding (:269 sets the mask first; T:177 here).
const Mutation GATE = {"light_bounce_trace.hlsli", "if (fresh != 0u) {", "if (fresh != 0u && dot(normal, front) > 0.001f) {"};
// O1x [OURS-part]: every sample at its exact place on the slice's line, its depth from the four level-0 texels around
// it where they lie on one plane (B:42-54 BitmaskPlaneDepth); else the nearest texel at its level, as today.
const Mutation EXACT = {"light_bounce_trace.hlsli", "const BounceGeometry source = LoadGeometry(sample_texel, level, prepared_size);",
                        "BounceGeometry source = LoadGeometry(sample_texel, level, prepared_size);\n"
                        "          {\n"
                        "            const float2 place = sample_point - 0.5f;\n"
                        "            const int2 base = int2(floor(place));\n"
                        "            const int2 last = int2(BounceRegionLast(0u, prepared_size));\n"
                        "            const float4 depths = float4(asfloat(t_prepared_geometry.Load(int3(clamp(base, 0, last), 0)).x),\n"
                        "                                         asfloat(t_prepared_geometry.Load(int3(clamp(base + int2(1, 0), 0, last), 0)).x),\n"
                        "                                         asfloat(t_prepared_geometry.Load(int3(clamp(base + int2(0, 1), 0, last), 0)).x),\n"
                        "                                         asfloat(t_prepared_geometry.Load(int3(clamp(base + 1, 0, last), 0)).x));\n"
                        "            const float2 blend = place - float2(base);\n"
                        "            float plane_depth;\n"
                        "            [branch]\n"
                        "            if (BitmaskPlaneDepth(depths, blend, plane_depth)) {\n"
                        "              const int2 pixel = base * (int)LB.scale;\n"
                        "              const float3 at = BounceViewPositionAt(pixel, plane_depth);\n"
                        "              const float3 across = BounceViewPositionAt(pixel + int2((int)LB.scale, 0), plane_depth) - at;\n"
                        "              const float3 down = BounceViewPositionAt(pixel + int2(0, (int)LB.scale), plane_depth) - at;\n"
                        "              source.position = at + across * blend.x + down * blend.y;\n"
                        "            }\n"
                        "          }"};
// O3: the reference code's hit rule (SSRTCS.compute:226-229): floor(start), ceil(width), no edge jitter.
const Mutation CEIL = {"bitmask.hlsli",
                       "  shares.y = BitmaskCosineShare(shares.y, slice.normal_angle, slice.cos_normal, side > 0.f);\n"
                       "  const uint2 edges = uint2(floor(saturate(shares + jitter / BITMASK_SECTORS) * BITMASK_SECTORS));\n"
                       "  const uint low = (edges.x < BITMASK_SECTORS) ? (0xFFFFFFFFu << edges.x) : 0u;\n"
                       "  const uint high = (edges.y != 0u) ? (0xFFFFFFFFu >> (BITMASK_SECTORS - edges.y)) : 0u;\n",
                       "  shares.y = BitmaskCosineShare(shares.y, slice.normal_angle, slice.cos_normal, side > 0.f);\n"
                       "  const uint start = (uint)(saturate(shares.x) * BITMASK_SECTORS);\n"
                       "  const uint end = start + (uint)ceil(saturate(shares.y - shares.x) * BITMASK_SECTORS);\n"
                       "  const uint low = (start < BITMASK_SECTORS) ? (0xFFFFFFFFu << start) : 0u;\n"
                       "  const uint high = (end < BITMASK_SECTORS) ? ((1u << end) - 1u) : 0xFFFFFFFFu;\n"};
// F3 [OURS] (d_r1959 sec. 4.3): each side's reach, the projection of the camera ray that touches the radius sphere in
// the slice's plane, at most the way to the viewport's edge along the line, at least 1 texel (a camera inside the
// sphere: the edge); the steps spread over each side's reach.
const Mutation F3_REACH = {"light_bounce_trace.hlsli", "      const float2 step_texels = slice_info.screen_direction * radius_texels;\n",
                           "      const float2 step_texels = slice_info.screen_direction * radius_texels;\n"
                           "      float side_reach[2];\n"
                           "      {\n"
                           "        const float sin_phi = min(LB.radius / distance, 0.999f);\n"
                           "        const float cos_phi = sqrt(1.f - sin_phi * sin_phi);\n"
                           "        const float focal = BouncePixelsPerMetre(1.f) / LB.scale;\n"
                           "        [unroll]\n"
                           "        for (int reach_side = 0; reach_side < 2; ++reach_side) {\n"
                           "          const float side_sign = (reach_side == 0) ? -1.f : 1.f;\n"
                           "          const float2 along = side_sign * slice_info.screen_direction;\n"
                           "          const float edge_x = (along.x > 0.f) ? (viewport.x - v0.x) / along.x : ((along.x < 0.f) ? v0.x / -along.x : 1e30f);\n"
                           "          const float edge_y = (along.y > 0.f) ? (viewport.y - v0.y) / along.y : ((along.y < 0.f) ? v0.y / -along.y : 1e30f);\n"
                           "          float reach = min(edge_x, edge_y);\n"
                           "          const float3 tangent = cos_phi * (-view_direction) + side_sign * sin_phi * slice_info.direction;\n"
                           "          [flatten]\n"
                           "          if (LB.radius < distance && tangent.z * center.position.z > 0.f) {\n"
                           "            reach = min(reach, length(tangent.xy / tangent.z - center.position.xy / center.position.z) * focal);\n"
                           "          }\n"
                           "          side_reach[reach_side] = max(reach, 1.f);\n"
                           "        }\n"
                           "      }\n"};
const Mutation F3_STEPS = {"light_bounce_trace.hlsli",
                           "        t = max(t * t, 1.f / radius_texels);\n"
                           "        const float2 offset = step_texels * t;\n"
                           "        const uint level = BitmaskSampleLevel(length(offset), max(prepared_levels, 1u) - 1u);\n"
                           "        const uint2 level_last = BounceRegionLast(level, max(prepared_size >> level, 1u));\n"
                           "        [unroll]\n"
                           "        for (int side = -1; side <= 1; side += 2) {\n"
                           "          const float2 sample_point = v0.xy + side * offset;\n",
                           "        t = t * t;\n"
                           "        [unroll]\n"
                           "        for (int side = -1; side <= 1; side += 2) {\n"
                           "          const float2 offset = slice_info.screen_direction * max(side_reach[(side + 1) / 2] * t, 1.f);\n"
                           "          const uint level = BitmaskSampleLevel(length(offset), max(prepared_levels, 1u) - 1u);\n"
                           "          const uint2 level_last = BounceRegionLast(level, max(prepared_size >> level, 1u));\n"
                           "          const float2 sample_point = v0.xy + side * offset;\n"};
const Mutation EMITTER = {"light_bounce_trace.hlsli", "t_prepared_light.Load(int3(sample_texel, level))", "t_prepared_light.Load(int3(int2(v0.xy), 0))"};
const Mutation DARKER = {"light_bounce_trace.hlsli", "bounce += light * share;", "bounce += 0.8f * light * share;"};
const Mutation BRIGHTER = {"light_bounce_trace.hlsli", "bounce += light * share;", "bounce += light * share * 1.01f;"};
// Block H's furnace fill (R-1993): after a slice's steps its sectors still open take the white light, the paper's
// ambient term with a white ambient (Alg. 1 l. 26); after the step loop (T:179), before T:180. The last in every list.
const Mutation FILL = {"light_bounce_trace.hlsli", "      // The slice drawn with pdf W / pi",
                       "      bounce += countbits(~occluded) / (float)BITMASK_SECTORS;\n      // The slice drawn with pdf W / pi"};
// C2d's one-frame dip (the Opus read of block H, NIT 1): frame 0 only x 0.97, so only the per-frame MIN target sees it.
const Mutation DIP = {"light_bounce_trace.hlsli", "  o0.rgb = bounce;", "  if (LB.frame == 0.f) bounce *= 0.97f;\n  o0.rgb = bounce;"};

enum class Reach { TODAY, F3, P };
constexpr std::array<const char*, 3> REACH_NAMES = {"today's reach", "cut + F3", "P"};

struct Arm {
  std::string name;
  std::vector<Mutation> mutations;
  Reach reach = Reach::TODAY;
  bool reads_thickness = false;  // its draws depend on LB.thickness (the slab arms); the R/5 and R/12 arms' do not
  bool official = false;         // may be the official candidate (R2:1020-1023; O3c: the re-check's S4)
  ComPtr<ID3D11PixelShader> shader;
};

struct Config {
  const char* name;
  float thickness;
  bool auto_thickness;
  bool backface;
};
constexpr Config SHIPPED = {"0.10 m, Auto on, Back-Face off (shipped)", SHIPPED_THICKNESS, true, false};
constexpr Config SHIPPED_BACKFACE = {"0.10 m, Auto on, Back-Face on", SHIPPED_THICKNESS, true, true};
constexpr Config OFF_OFF = {"0.15 m, Auto off, Back-Face off", THICKNESS, false, false};
constexpr Config OFF_ON = {"0.15 m, Auto off, Back-Face on", THICKNESS, false, true};
constexpr Config ON_OFF = {"0.15 m, Auto on, Back-Face off", THICKNESS, true, false};
constexpr Config ON_ON = {"0.15 m, Auto on, Back-Face on", THICKNESS, true, true};

// Per arm: its gated bars passed and failed, and its L1 over the gated cells (the official candidate's tie-break).
struct Tally {
  int passed = 0;
  int failed = 0;
  double error_sum = 0;
  int cells = 0;
  std::vector<std::string> failures;
};

// One arm-cell's numbers against its reference, for the summaries.
struct CellResult {
  Score all;
  std::array<Score, SURFACES> surfaces = {};
  Score against_all;  // E_all (printed)
  std::array<Score, SURFACES> surfaces_all = {};
  bool g1 = false;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <shader snapshot folder> [--frames N] [--blocks letters] [--first]\n");
    return 2;
  }
  shader_folder = argv[1];
  std::string blocks = "ABCDEFGH";
  bool first_only = false;
  for (int i = 2; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--frames" && i + 1 < argc) frames = std::max(2u, static_cast<UINT>(std::atoi(argv[++i])));
    if (arg == "--blocks" && i + 1 < argc) blocks = argv[++i];
    if (arg == "--first") first_only = true;
  }
  const bool gate_run = (frames == 64 && !first_only && (blocks == "ABCDEFGH" || blocks == "H"));
  if (!gate_run) std::printf("SMOKE (frames %u, blocks %s%s): not a gate run\n", frames, blocks.c_str(), first_only ? ", first scenes" : "");
  if (gate_run && blocks == "H") {
    std::printf("BLOCK H alone (frames 64): its verdict joins gate 1217_0824's by the four anchors (R-1993 rev 1.1)\n");
  }
  if (!tw_test::Warp()) std::printf("note: not on WARP (RENODX_TW_TEST_WARP unset): the bars are WARP's\n");
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                               nullptr, &context))) {
    return 3;
  }
  UINT support = 0;
  if (FAILED(device->CheckFormatSupport(DXGI_FORMAT_R32G32B32A32_FLOAT, &support)) || (support & D3D11_FORMAT_SUPPORT_BLENDABLE) == 0) {
    std::printf("RGBA32F not blendable: no frame sums\n");
    return 3;
  }
  const auto clock_start = std::chrono::steady_clock::now();
  const auto elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - clock_start).count(); };

  const auto vertex = Compile("light_bounce_vs.vs_5_0.hlsl", "vs_5_0");
  if (vertex.empty() || FAILED(device->CreateVertexShader(vertex.data(), vertex.size(), nullptr, &full_screen))) return 3;
  Passes passes = {.prepare = PixelShader(Compile("light_bounce_prepare.ps_5_0.hlsl", "ps_5_0")),
                   .levels = PixelShader(Compile("light_bounce_levels.ps_5_0.hlsl", "ps_5_0"))};
  {
    // The frames' sums: each trace frame added into `sum`, maxed into `peak`, minned into `low` (RGBA32F, blended).
    constexpr char SOURCE[] =
        "Texture2D<float4> traced : register(t0);\n"
        "void main(float4 v0 : SV_Position, out float4 sum : SV_Target0, out float4 peak : SV_Target1, out float4 low : SV_Target2) {\n"
        "  sum = traced.Load(int3(v0.xy, 0));\n"
        "  peak = sum;\n"
        "  low = sum;\n"
        "}\n";
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(SOURCE, sizeof(SOURCE) - 1, "accumulate", nullptr, nullptr, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors))) return 3;
    device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &passes.accumulate);
    D3D11_BLEND_DESC desc = {.AlphaToCoverageEnable = FALSE, .IndependentBlendEnable = TRUE};
    desc.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD,
                            D3D11_COLOR_WRITE_ENABLE_ALL};
    desc.RenderTarget[1] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_MAX, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_MAX,
                            D3D11_COLOR_WRITE_ENABLE_ALL};
    desc.RenderTarget[2] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_MIN, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_MIN,
                            D3D11_COLOR_WRITE_ENABLE_ALL};
    device->CreateBlendState(&desc, &passes.accumulate_blend);
  }
  if (!passes.prepare || !passes.levels || !passes.accumulate || !passes.accumulate_blend) return 3;

  std::vector<Arm> arms = {
      {.name = "C0 today", .mutations = {}, .reads_thickness = true},
      {.name = "F1", .mutations = {F1}, .reads_thickness = true},
      {.name = "O1", .mutations = {F1, R5}, .official = true},
      {.name = "O1c", .mutations = {F1, R5, GATE}, .official = true},
      {.name = "O1x [OURS-part]", .mutations = {F1, R5, EXACT}, .official = true},
      {.name = "O2", .mutations = {F1, R12}, .official = true},
      {.name = "O3", .mutations = {F1, CEIL}, .reads_thickness = true, .official = true},
      {.name = "O3c", .mutations = {F1, R5, CEIL, GATE}, .official = true},
      {.name = "O1c + F3", .mutations = {F1, R5, GATE, F3_REACH, F3_STEPS}, .reach = Reach::F3, .official = true},
      {.name = "O1x + F3", .mutations = {F1, R5, EXACT, F3_REACH, F3_STEPS}, .reach = Reach::F3, .official = true},
      {.name = "F1 + P", .mutations = {F1, P}, .reach = Reach::P, .reads_thickness = true},
      {.name = "O1 + P", .mutations = {F1, R5, P}, .reach = Reach::P, .official = true},
      {.name = "O1c + P", .mutations = {F1, R5, GATE, P}, .reach = Reach::P, .official = true},
      {.name = "O1x + P", .mutations = {F1, R5, EXACT, P}, .reach = Reach::P, .official = true},
      {.name = "O3c + P", .mutations = {F1, R5, CEIL, GATE, P}, .reach = Reach::P, .official = true},
  };
  // Controls (sec. 6.3): C1, C2, C8 on O1x (and C1, C2 on C0, printed), C6 = O1x with the cap kept.
  std::vector<Arm> controls = {
      {.name = "C1 on O1x: emitter at the receiver", .mutations = {F1, R5, EXACT, EMITTER}},
      {.name = "C2 on O1x: light x 0.8", .mutations = {F1, R5, EXACT, DARKER}},
      {.name = "C6 on O1x: the cap kept", .mutations = {R5, EXACT}},
      {.name = "C8 on O1x: share x 1.01", .mutations = {F1, R5, EXACT, BRIGHTER}},
      {.name = "C1 on C0 (printed)", .mutations = {EMITTER}, .reads_thickness = true},
      {.name = "C2 on C0 (printed)", .mutations = {DARKER}, .reads_thickness = true},
  };
  // Block H (R-1993 rev 1.1): every arm's twin with the fill, in `arms` order (G7f; O1x's twin is C8f's base), then
  // C8f (C8's mutant + the fill: G7f's upper side must fail), C2f (C2's + the fill: its lower side must fail) and C2d
  // (a dip in frame 0 + the fill: the per-frame lower side must fail, so the MIN target is read).
  std::vector<Arm> furnace;
  for (const Arm& arm : arms) {
    std::vector<Mutation> mutations = arm.mutations;
    mutations.push_back(FILL);
    furnace.push_back({.name = arm.name + " + fill", .mutations = std::move(mutations), .reach = arm.reach, .reads_thickness = arm.reads_thickness});
  }
  furnace.push_back({.name = "C8f on O1x: share x 1.01 + fill", .mutations = {F1, R5, EXACT, BRIGHTER, FILL}});
  furnace.push_back({.name = "C2f on O1x: light x 0.8 + fill", .mutations = {F1, R5, EXACT, DARKER, FILL}});
  furnace.push_back({.name = "C2d on O1x: frame 0 x 0.97 + fill", .mutations = {F1, R5, EXACT, FILL, DIP}});
  for (auto* list : {&arms, &controls, &furnace}) {
    for (Arm& arm : *list) {
      bool found = true;
      arm.shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", arm.mutations, &found));
      Invalid(arm.shader != nullptr && found, "source text of %s found and compiled (%zu mutations)", arm.name.c_str(), arm.mutations.size());
      if (!arm.shader) return 3;
    }
  }
  const auto arm_named = [&](const std::string& name) -> const Arm& {
    for (const Arm& arm : arms) {
      if (arm.name == name) return arm;
    }
    return arms.front();
  };

  std::map<std::string, Tally> tallies;
  std::map<std::string, CellResult> results;  // "<cell>|<arm>"
  const auto tally = [&](const std::string& arm, const std::string& what, bool pass) {
    Tally& entry = tallies[arm];
    if (pass) {
      ++entry.passed;
    } else {
      ++entry.failed;
      entry.failures.push_back(what);
    }
  };

  // The geometries.
  const auto flat = [](const char* name, double size, bool pole, double radius) { return Geometry{.name = name, .size = size, .pole = pole, .radius = radius}; };
  const std::vector<Geometry> four = {flat("room r3", 1, false, 3), flat("room+pole r3", 1, true, 3), flat("room x5 r20", 5, false, 20),
                                      flat("room+pole x5 r20", 5, true, 20)};

  // One scene's state: its G-buffer, its prepared light (NORMAL), its references (two seeds).
  struct State {
    Geometry room;
    Scene scene;
    Prepared prepared;
    Reference reference;
    Reference second;
  };
  // Draws an arm-cell once (drawn again only where the arm reads a setting that differs: the cache is per state and light).
  std::map<std::string, Traced> drawn;
  const auto draw = [&](const State& state, const Prepared& prepared, const char* light_name, const Arm& arm, const Config& config, UINT steps) -> const Traced& {
    char key[256];
    std::snprintf(key, sizeof(key), "%s|%s|%s|%d|%d|%u|%.3f", state.room.name.c_str(), light_name, arm.name.c_str(), config.auto_thickness ? 1 : 0,
                  config.backface ? 1 : 0, steps, arm.reads_thickness ? config.thickness : -1.f);
    if (const auto found = drawn.find(key); found != drawn.end()) return found->second;
    WaitQuiet();
    const LightBounceConstants lb = Settings(state.room.radius, config.thickness, steps, config.auto_thickness, config.backface);
    return drawn.emplace(key, Trace(prepared, passes, arm.shader.Get(), lb, state.reference.texels)).first->second;
  };

  const auto open_state = [&](const Geometry& room) {
    WaitQuiet();
    const double started = elapsed();
    State state = {.room = room, .scene = Build(room)};
    state.prepared = Prepare(state.scene, LightSet::NORMAL, room.d24, passes);
    state.reference = MakeReference(room, state.scene, state.prepared, 7);
    state.second = MakeReference(room, state.scene, state.prepared, 1000003);
    drawn.clear();
    std::printf("\n== %s (radius %.0f m%s%s%s; Quarter %u x %u, frames 0-%u, %d rays, %zu reference texels)  [%.0f s, set up %.0f s]\n", room.name.c_str(),
                room.radius, room.pole ? ", the pole" : "", (room.bump > 0) ? ", normals tilted up to 0.2 rad" : "",
                room.d24 ? ", D24 depth 0.1 m / 100 km" : "", TRACE_WIDTH, TRACE_HEIGHT, frames - 1, RAYS, state.reference.texels.size(), elapsed(),
                elapsed() - started);
    if (room.slope > 0) std::printf("   floor in strips: slope +-%.1f rad, period %.2f m\n", room.slope, 2 * StripHalf(room.size));
    return state;
  };

  // V1 and G4's seed validity on one scene's gated references (`facings`: 1 every hit; 2 also Back-Face's).
  const auto validate = [&](const State& state, int facings) {
    for (const Domain domain : {SPHERE_VIS, DISK_VIS}) {
      for (int facing = 0; facing < facings; ++facing) {
        const auto first = Values(state.reference, domain, facing == 1, NORMAL_LUMINANCE);
        const auto second = Values(state.second, domain, facing == 1, NORMAL_LUMINANCE);
        const Score self = Compare(second, first, state.reference.surface);
        Invalid(self.error <= 0.05, "   V1 %s%s vs its second seed: L1 %.4f over %zu texels (bar <= 0.05)", DOMAIN_NAMES[domain],
                (facing == 1) ? " front-facing" : "", self.error, self.texels);
        for (const int surface : GATED_SURFACES) {
          const Score part = Compare(second, first, state.reference.surface, surface);
          if (part.texels < 100) continue;
          Invalid(std::abs(part.bias) <= 0.01, "     G4 validity: %s seed bias %+.4f over %zu texels (<= 0.01)", SURFACE_NAMES[surface], part.bias, part.texels);
        }
      }
    }
    const auto vis = Values(state.reference, SPHERE_VIS, false, NORMAL_LUMINANCE);
    const auto all = Values(state.reference, SPHERE_ALL, false, NORMAL_LUMINANCE);
    const auto disk = Values(state.reference, DISK_VIS, false, NORMAL_LUMINANCE);
    const auto open = Values(state.reference, OPEN_VIS, false, NORMAL_LUMINANCE);
    std::printf("   (information) E_all (sphere) against E_vis (sphere): %+.4f; E_vis (disk): %+.4f; E_vis (no radius): %+.4f\n",
                Compare(all, vis, state.reference.surface).bias, Compare(disk, vis, state.reference.surface).bias,
                Compare(open, vis, state.reference.surface).bias);
  };

  // One arm in one cell against its references: printed, and the bars tallied where `gated` (32 steps) or printed
  // with G8's numbers (16 / 8 steps).
  const auto evaluate = [&](const State& state, const Arm& arm, const Config& config, UINT steps, bool gated, const std::string& cell) {
    const double started = elapsed();
    const Traced& traced = draw(state, state.prepared, "normal", arm, config, steps);
    const bool disk = (arm.reach == Reach::P);
    const auto trace = Lum(traced.mean);
    const auto reference = Values(state.reference, disk ? DISK_VIS : SPHERE_VIS, config.backface, NORMAL_LUMINANCE);
    const auto everything = Values(state.reference, disk ? DISK_ALL : SPHERE_ALL, config.backface, NORMAL_LUMINANCE);
    const auto open = Values(state.reference, OPEN_VIS, config.backface, NORMAL_LUMINANCE);
    CellResult result = {.all = Compare(trace, reference, state.reference.surface), .against_all = Compare(trace, everything, state.reference.surface)};
    std::string surfaces;
    std::string surfaces_all;
    for (const int surface : GATED_SURFACES) {
      result.surfaces[surface] = Compare(trace, reference, state.reference.surface, surface);
      result.surfaces_all[surface] = Compare(trace, everything, state.reference.surface, surface);
      char text[96];
      std::snprintf(text, sizeof(text), "%s%s %+.3f [%zu]", surfaces.empty() ? "" : ", ", SURFACE_NAMES[surface], result.surfaces[surface].bias,
                    result.surfaces[surface].texels);
      surfaces += text;
      std::snprintf(text, sizeof(text), "%s%s %+.3f", surfaces_all.empty() ? "" : ", ", SURFACE_NAMES[surface], result.surfaces_all[surface].bias);
      surfaces_all += text;
    }
    const Score halves = Compare(traced.first_half, traced.second_half, state.reference.surface);
    const Score open_score = Compare(trace, open, state.reference.surface);
    std::printf("   %-34s | %s bias %+.4f L1 %.4f (%s) | halves %.3f | %s %+.4f L1 %.4f (%s) | no radius %+.4f", arm.name.c_str(),
                DOMAIN_NAMES[disk ? DISK_VIS : SPHERE_VIS], result.all.bias, result.all.error, surfaces.c_str(), halves.error,
                DOMAIN_NAMES[disk ? DISK_ALL : SPHERE_ALL], result.against_all.bias, result.against_all.error, surfaces_all.c_str(), open_score.bias);
    result.g1 = std::abs(result.all.bias) <= 0.10;
    const bool bound = traced.peak[0] <= state.prepared.light_max[0] * 1.001f && traced.peak[1] <= state.prepared.light_max[1] * 1.001f
                       && traced.peak[2] <= state.prepared.light_max[2] * 1.001f;
    if (gated) {
      bool g4 = true;
      for (const int surface : GATED_SURFACES) {
        if (result.surfaces[surface].texels >= 100) g4 = g4 && std::abs(result.surfaces[surface].bias) <= 0.12;
      }
      const bool g2 = result.all.error <= 0.20;
      std::printf(" | G1 %s G2 %s G3 %s G4 %s G6 %s", result.g1 ? "pass" : "FAIL", g2 ? "pass" : "FAIL", traced.finite ? "pass" : "FAIL",
                  g4 ? "pass" : "FAIL", bound ? "pass" : "FAIL");
      tally(arm.name, cell + " G1", result.g1);
      tally(arm.name, cell + " G2", g2);
      tally(arm.name, cell + " G3", traced.finite);
      tally(arm.name, cell + " G4", g4);
      tally(arm.name, cell + " G6", bound);
      tallies[arm.name].error_sum += result.all.error;
      ++tallies[arm.name].cells;
    } else if (steps != 32) {
      const double bias_bar = (steps == 16) ? 0.15 : 0.25;
      const double error_bar = (steps == 16) ? 0.25 : 0.35;
      const double surface_bar = (steps == 16) ? 0.20 : 0.30;
      bool surfaces_hold = true;
      for (const int surface : GATED_SURFACES) {
        if (result.surfaces[surface].texels >= 100) surfaces_hold = surfaces_hold && std::abs(result.surfaces[surface].bias) <= surface_bar;
      }
      std::printf(" | G8's numbers (printed): |bias| <= %.2f %s, L1 <= %.2f %s, surfaces <= %.2f %s", bias_bar,
                  (std::abs(result.all.bias) <= bias_bar) ? "hold" : "miss", error_bar, (result.all.error <= error_bar) ? "hold" : "miss",
                  surface_bar, surfaces_hold ? "hold" : "miss");
    } else {
      std::printf(" | (printed)");
    }
    if (!traced.finite) std::printf(" | NOT FINITE");
    std::printf("  [%.0f s, %.1f s]\n", elapsed(), elapsed() - started);
    results[cell + "|" + arm.name] = result;
    return result;
  };

  const auto cell_name = [](const Geometry& room, const Config& config, UINT steps) {
    char text[200];
    std::snprintf(text, sizeof(text), "%s, %s, %u steps", room.name.c_str(), config.name, steps);
    return std::string(text);
  };
  const auto run_cell = [&](const State& state, const Config& config, UINT steps, bool gated, const std::vector<const Arm*>& list) {
    const std::string cell = cell_name(state.room, config, steps);
    std::printf("  -- %s%s\n", cell.c_str(), gated ? "" : " (printed)");
    for (const Arm* arm : list) evaluate(state, *arm, config, steps, gated, cell);
  };
  std::vector<const Arm*> every_arm;
  for (const Arm& arm : arms) every_arm.push_back(&arm);

  // C0 must fail G1 in every flat gated cell; filled as the cells run.
  int c0_cells = 0;
  int c0_g1_failed = 0;
  int c0_g5_cells = 0;
  int c0_g5_failed = 0;
  int c0_g7_cells = 0;
  int c0_g7_failed = 0;
  int c8_g6_failed = 0;
  int c8_g7_failed = 0;
  int c8_cells = 0;

  // G5 (CHANNELS) and, where `with_white`, G7 (WHITE) on a plain room: every arm, the shipped and the test's
  // configuration; `with_c8`: C8 in the shipped one's white room too.
  const auto self_light_and_white = [&](const State& state, bool with_white, bool with_c8) {
    const Prepared channels = Prepare(state.scene, LightSet::CHANNELS, state.room.d24, passes);
    Prepared white;
    if (with_white) white = Prepare(state.scene, LightSet::WHITE, state.room.d24, passes);
    for (const Config& config : {OFF_OFF, SHIPPED}) {
      const std::string cell = cell_name(state.room, config, 32);
      std::printf("  -- G5 (one surface lit, the others 0: its own texels' mean / its light, bar <= 0.2 %%): %s\n", cell.c_str());
      for (const Arm* arm : every_arm) {
        const double started = elapsed();
        const Traced& traced = draw(state, channels, "channels", *arm, config, 32);
        std::array<double, 3> self = {};
        std::array<int, 3> count = {};
        for (size_t k = 0; k < traced.mean.size(); ++k) {
          for (int c = 0; c < 3; ++c) {
            if (state.reference.surface[k] != GATED_SURFACES[c]) continue;
            self[c] += traced.mean[k][c];
            ++count[c];
          }
        }
        bool pass = true;
        std::printf("   %-34s |", arm->name.c_str());
        for (int c = 0; c < 3; ++c) {
          self[c] /= std::max(count[c], 1);
          pass = pass && self[c] <= 0.002;
          std::printf(" %s %.3f %% [%d]", SURFACE_NAMES[GATED_SURFACES[c]], 100 * self[c], count[c]);
        }
        std::printf(" | G5 %s  [%.0f s, %.1f s]\n", pass ? "pass" : "FAIL", elapsed(), elapsed() - started);
        tally(arm->name, cell + " G5", pass);
        if (arm == &arms.front()) {
          ++c0_g5_cells;
          c0_g5_failed += pass ? 0 : 1;
        }
      }
      if (!with_white) continue;
      std::printf("  -- G7 (every surface's light 1: G1, and no cycle mean above 1.001; G6 printed): %s\n", cell.c_str());
      std::vector<const Arm*> list = every_arm;
      if (with_c8 && config.auto_thickness) list.push_back(&controls[3]);
      for (const Arm* arm : list) {
        const double started = elapsed();
        const Traced& traced = draw(state, white, "white", *arm, config, 32);
        const bool disk = (arm->reach == Reach::P);
        const auto reference = Values(state.reference, disk ? DISK_VIS : SPHERE_VIS, false, WHITE_LUMINANCE);
        const Score score = Compare(Lum(traced.mean), reference, state.reference.surface);
        const bool g7 = std::abs(score.bias) <= 0.10 && traced.largest_mean <= 1.001;
        const bool g6 = traced.peak[0] <= white.light_max[0] * 1.001f && traced.peak[1] <= white.light_max[1] * 1.001f
                        && traced.peak[2] <= white.light_max[2] * 1.001f;
        std::printf("   %-34s | %s bias %+.4f L1 %.4f, largest cycle mean %.4f, largest texel-frame %.4f (light %.4f) | G7 %s G6 %s  [%.0f s, %.1f s]\n",
                    arm->name.c_str(), DOMAIN_NAMES[disk ? DISK_VIS : SPHERE_VIS], score.bias, score.error, traced.largest_mean,
                    std::max({traced.peak[0], traced.peak[1], traced.peak[2]}), white.light_max[0], g7 ? "pass" : "FAIL", g6 ? "pass" : "FAIL",
                    elapsed(), elapsed() - started);
        if (arm == &controls[3]) {
          ++c8_cells;
          c8_g6_failed += g6 ? 0 : 1;
          c8_g7_failed += g7 ? 0 : 1;
        } else {
          tally(arm->name, cell + " G7", g7);
        }
        if (arm == &arms.front()) {
          ++c0_g7_cells;
          c0_g7_failed += (std::abs(score.bias) > 0.10) ? 1 : 0;
        }
      }
    }
  };

  const auto want = [&](char block) { return blocks.find(block) != std::string::npos; };

  // A: the four scenes, the shipped default first, then the 16 cells at 0.15 m; the controls; G5 and G7.
  if (want('A')) {
    for (const Geometry& room : four) {
      if (first_only && &room != &four.front()) break;
      const State state = open_state(room);
      validate(state, 2);
      for (const Config& config : {SHIPPED, OFF_OFF, OFF_ON, ON_OFF, ON_ON}) {
        run_cell(state, config, 32, true, every_arm);
        const std::string cell = cell_name(room, config, 32);
        const CellResult& c0 = results[cell + "|" + arms.front().name];
        ++c0_cells;
        c0_g1_failed += c0.g1 ? 0 : 1;
        if (config.name == SHIPPED.name) {
          std::printf("  -- controls (%s)\n", cell.c_str());
          const CellResult c2 = evaluate(state, controls[1], config, 32, false, cell);
          Invalid(std::abs(c2.all.bias) > 0.10, "   C2 CONTROL light x 0.8 on O1x must FAIL G1: bias %+.4f", c2.all.bias);
          const CellResult c6 = evaluate(state, controls[2], config, 32, false, cell);
          Invalid(std::abs(c6.all.bias) > 0.10, "   C6 CONTROL the cap kept on O1x must FAIL G1: bias %+.4f", c6.all.bias);
          const CellResult c8 = evaluate(state, controls[3], config, 32, false, cell);
          const Traced& c8_traced = draw(state, state.prepared, "normal", controls[3], config, 32);
          const bool c8_bound = c8_traced.peak[0] <= state.prepared.light_max[0] * 1.001f && c8_traced.peak[1] <= state.prepared.light_max[1] * 1.001f
                                && c8_traced.peak[2] <= state.prepared.light_max[2] * 1.001f;
          std::printf("   C8 on O1x, G6 here (printed; its verdict is the white rooms'): %s (bias %+.4f)\n", c8_bound ? "pass" : "FAIL", c8.all.bias);
          ++c8_cells;
          c8_g6_failed += c8_bound ? 0 : 1;
          if (room.name == "room r3") {
            const CellResult c1 = evaluate(state, controls[0], config, 32, false, cell);
            Invalid(c1.all.error > 0.20, "   C1 CONTROL emitter at the receiver on O1x must FAIL G2: L1 %.4f", c1.all.error);
            evaluate(state, controls[4], config, 32, false, cell);
            evaluate(state, controls[5], config, 32, false, cell);
            for (const Arm* arm : std::array<const Arm*, 2>{&arms.front(), &arm_named("O1x [OURS-part]")}) {
              // A/A: the trace twice (frames 0-3) bit-equal, frame by frame.
              const LightBounceConstants lb = Settings(room.radius, config.thickness, 32, config.auto_thickness, config.backface);
              bool equal = true;
              for (UINT frame = 0; frame < 4; ++frame) {
                std::array<std::vector<std::array<uint32_t, 4>>, 2> runs;
                for (auto& run : runs) {
                  LightBounceConstants at = lb;
                  at.frame = static_cast<float>(frame);
                  SetCamera(false);
                  SetConstants(12, &at, sizeof(at));
                  Draw(arm->shader.Get(), {state.prepared.traced.rtvs[0].Get()},
                       {{41, state.prepared.history.srv.Get()}, {46, state.prepared.light.srv.Get()}, {47, state.prepared.geometry.srv.Get()}},
                       TRACE_WIDTH, TRACE_HEIGHT);
                  run = ReadBack(state.prepared.traced);
                }
                equal = equal && runs[0] == runs[1];
              }
              Invalid(equal, "   A/A %s: the trace twice (frames 0-3) bit-equal", arm->name.c_str());
            }
          }
        }
      }
      if (room.pole) {
        // C3: Back-Face Rejection on / off moves the pole room's sum (C0 at 0.15 m, Auto off; every arm printed).
        for (const Arm* arm : every_arm) {
          const auto off = Lum(draw(state, state.prepared, "normal", *arm, OFF_OFF, 32).mean);
          const auto on = Lum(draw(state, state.prepared, "normal", *arm, OFF_ON, 32).mean);
          double off_sum = 0;
          double on_sum = 0;
          for (size_t k = 0; k < off.size(); ++k) off_sum += off[k], on_sum += on[k];
          if (arm == &arms.front()) {
            Invalid(off_sum != on_sum, "   C3 CONTROL Back-Face Rejection moves the scene's sum (C0): off %.6g, on %.6g", off_sum, on_sum);
          } else {
            std::printf("   (information) C3 on %s: off %.6g, on %.6g\n", arm->name.c_str(), off_sum, on_sum);
          }
        }
      } else {
        self_light_and_white(state, true, true);
      }
      std::printf("   private %.1f GB (peak %.1f)\n", tw_test::PrivateGb(false), tw_test::PrivateGb(true));
    }
  }

  // B: G9, the G-buffer normals tilted (both plain rooms), both configurations and once with Back-Face on.
  if (want('B')) {
    for (const Geometry& base : {four[0], four[2]}) {
      Geometry room = base;
      room.name += ", G9 normals tilted";
      room.bump = 0.2;
      const State state = open_state(room);
      validate(state, 2);
      for (const Config& config : {SHIPPED, OFF_OFF, SHIPPED_BACKFACE}) run_cell(state, config, 32, true, every_arm);
      if (first_only) break;
    }
  }

  // C: G9g, the floor in strips at 0.1 and 0.2 rad (gated), room r3 and room x5 r20, both configurations.
  const auto rough = [&](double slope, bool gated, const std::vector<UINT>& step_counts, const std::vector<const Arm*>& list) {
    for (const Geometry& base : {four[0], four[2]}) {
      Geometry room = base;
      char suffix[64];
      std::snprintf(suffix, sizeof(suffix), ", G9g floor %.1f rad", slope);
      room.name += suffix;
      room.slope = slope;
      const State state = open_state(room);
      validate(state, 1);
      for (const Config& config : {OFF_OFF, SHIPPED}) {
        for (const UINT steps : step_counts) run_cell(state, config, steps, gated && steps == 32, list);
      }
      if (first_only) break;
    }
  };
  if (want('C')) {
    for (const double slope : {0.1, 0.2}) rough(slope, true, {32}, every_arm);
  }

  // D: G9d, the depth D24 UNORM (0.1 m / 100 km, standard z), room r3, room x5 r20, room x20 r20; G5 on the plain two.
  if (want('D')) {
    for (const Geometry& base : {four[0], four[2], flat("room x20 r20", 20, false, 20)}) {
      Geometry room = base;
      room.name += ", G9d D24";
      room.d24 = true;
      const State state = open_state(room);
      validate(state, 1);
      {
        // Printed: F4's angle error against the exact normal (d_r1959 sec. 4.4's rule on the D24 values: five taps per
        // screen axis, a side in line when |d0 - 2 d1 + d2| <= 0.05 |d2 - d0|; the normal the two axes' steps' cross
        // product; no plane or within 0.05 of edge-on: the direction to the camera), at the reference texels' pixels.
        const auto value = [&](int x, int y) { return state.scene.d24[(size_t{static_cast<UINT>(std::clamp(y, 0, static_cast<int>(HEIGHT) - 1))} * WIDTH)
                                                                      + static_cast<UINT>(std::clamp(x, 0, static_cast<int>(WIDTH) - 1))] / 16777215.0; };
        const auto position = [&](int x, int y) {
          const double z = D24_NEAR * D24_FAR / (D24_FAR - (value(x, y) * (D24_FAR - D24_NEAR)));
          return Position(x, y, 1 / z);
        };
        std::vector<double> errors;
        for (size_t k = 0; k < state.reference.texels.size(); ++k) {
          const int x = static_cast<int>((state.reference.texels[k] % TRACE_WIDTH) * SCALE);
          const int y = static_cast<int>((state.reference.texels[k] / TRACE_WIDTH) * SCALE);
          std::array<V3, 2> steps_of = {};
          bool planar = true;
          for (int axis = 0; axis < 2; ++axis) {
            const auto tap = [&](int offset) { return (axis == 0) ? std::pair{x + offset, y} : std::pair{x, y + offset}; };
            std::array<double, 5> d = {};
            std::array<V3, 5> at = {};
            for (int offset = -2; offset <= 2; ++offset) {
              const auto [tx, ty] = tap(offset);
              d[offset + 2] = value(tx, ty);
              at[offset + 2] = position(tx, ty);
            }
            const double plus = std::abs(d[2] - (2 * d[3]) + d[4]);
            const double minus = std::abs(d[2] - (2 * d[1]) + d[0]);
            const bool plus_in = plus <= 0.05 * std::abs(d[4] - d[2]);
            const bool minus_in = minus <= 0.05 * std::abs(d[0] - d[2]);
            const bool through = std::abs(d[1] - (2 * d[2]) + d[3]) <= 0.05 * std::abs(d[3] - d[1]);
            if (plus_in && minus_in && through) {
              steps_of[axis] = at[4] - at[0];
            } else if (plus_in && (!minus_in || plus <= minus)) {
              steps_of[axis] = at[4] - at[2];
            } else if (minus_in) {
              steps_of[axis] = at[2] - at[0];
            } else {
              planar = false;
            }
          }
          const V3 centre = position(x, y);
          const V3 ray = Unit(centre);
          V3 normal = ray * -1;
          if (planar) {
            const V3 cross = Unit(Cross(steps_of[0], steps_of[1]));
            if (std::abs(Dot(cross, ray)) >= 0.05) normal = (Dot(cross, ray) > 0) ? cross * -1 : cross;
          }
          V3 exact = SurfaceNormal(room, state.reference.surface[k], centre);
          errors.push_back(std::acos(std::clamp(std::abs(Dot(normal, exact)), 0.0, 1.0)));
        }
        std::sort(errors.begin(), errors.end());
        std::printf("   (information) F4's normal on this D24 depth against the exact one: p50 %.4f, p99 %.4f, largest %.4f rad over %zu texels\n",
                    errors[errors.size() / 2], errors[(errors.size() * 99) / 100], errors.back(), errors.size());
      }
      for (const Config& config : {OFF_OFF, SHIPPED}) run_cell(state, config, 32, true, every_arm);
      if (room.size <= 5) self_light_and_white(state, false, false);
      if (first_only) break;
    }
  }

  // E: G8 printed, every arm at 16 and 8 steps, the four scenes, both configurations.
  if (want('E')) {
    for (const Geometry& room : four) {
      const State state = open_state(room);
      for (const Config& config : {SHIPPED, OFF_OFF}) {
        for (const UINT steps : {16u, 8u}) run_cell(state, config, steps, false, every_arm);
      }
      if (first_only) break;
    }
  }

  // F: G9g at 0.3 and 0.4 rad, printed against E_vis and E_all, every arm (the re-check's MUST 1).
  if (want('F')) {
    for (const double slope : {0.3, 0.4}) rough(slope, false, {32}, every_arm);
  }

  // G: G9g at 0.1 and 0.2 rad, 16 and 8 steps, printed: O1c and O1x under cut + F3 and under P (sec. 6.4).
  if (want('G')) {
    const std::vector<const Arm*> lower = {&arm_named("O1c + F3"), &arm_named("O1x + F3"), &arm_named("O1c + P"), &arm_named("O1x + P")};
    for (const double slope : {0.1, 0.2}) rough(slope, false, {16, 8}, lower);
  }

  // H (R-1993 rev 1.1): the white furnace in G7's four cells (both plain rooms, the shipped cell first). In the shipped
  // cells first the anchors (O1x and C8 without the fill: block A's G7 lines again), then in every cell C8f's base, C8f,
  // C2f and C2d, each with its Invalid line, and the 15 twins with G7f; last, the count of cells drawn. No validate():
  // V1 is gate 1217_0824's, and the anchors tie the references to it.
  if (want('H')) {
    // The anchors' four numbers as gate 1217_0824 printed them (snapshot 91dc83c19): bias, L1, largest cycle mean,
    // largest texel-frame. A run from another snapshot freezes them again from its own block A, named in its result. A
    // difference at 64 frames: block H is not on the gate's build (INVALID, and the gate re-runs in full).
    const std::map<std::string, std::pair<int, std::string>> anchors = {
        {"room r3|O1x [OURS-part]", {190, "-0.1069 0.1140 0.7505 1.0000"}},
        {"room r3|C8 on O1x: share x 1.01", {201, "-0.0983 0.1074 0.7578 1.0098"}},
        {"room x5 r20|O1x [OURS-part]", {485, "-0.0740 0.0878 0.7500 1.0000"}},
        {"room x5 r20|C8 on O1x: share x 1.01", {496, "-0.0651 0.0817 0.7573 1.0098"}},
    };
    struct FurnaceSides {
      bool finite = false;
      bool upper_frame = false;  // G6 on the white light: no texel-frame above it x 1.001
      bool upper_mean = false;   // G7's second clause: no 64-frame mean above 1.001
      bool lower_frame = false;  // no traced texel-frame below 0.999
      bool lower = false;        // that, and no traced texel's 64-frame mean below 0.999
    };
    // One furnace line; `own`: the arm whose twin `arm` is (its G7f, tallied), nullptr for the base, C8f and C2f.
    const auto furnace_line = [&](const State& state, const Prepared& white, const Config& config, const Arm& arm, const Arm* own) {
      const double started = elapsed();
      const Traced& traced = draw(state, white, "white", arm, config, 32);
      const Score score = Compare(Lum(traced.mean), std::vector<double>(traced.mean.size(), 1.0), state.reference.surface);
      const FurnaceSides sides = {
          .finite = traced.finite,
          .upper_frame = traced.peak[0] <= white.light_max[0] * 1.001f && traced.peak[1] <= white.light_max[1] * 1.001f
                         && traced.peak[2] <= white.light_max[2] * 1.001f,
          .upper_mean = traced.largest_mean <= 1.001,
          .lower_frame = traced.smallest >= 0.999f,
          .lower = traced.smallest >= 0.999f && traced.smallest_mean >= 0.999,
      };
      std::printf("   %-34s | furnace: bias %+.4f, cycle mean %.6f..%.6f, texel-frame %.6f..%.6f (%zu texels traced) | G6 %s, second clause %s, lower side %s",
                  arm.name.c_str(), score.bias, traced.smallest_mean, traced.largest_mean, traced.smallest,
                  std::max({traced.peak[0], traced.peak[1], traced.peak[2]}), traced.traced_texels, sides.upper_frame ? "pass" : "FAIL",
                  sides.upper_mean ? "pass" : "FAIL", sides.lower ? "holds" : "drops");
      if (own != nullptr) {
        // [OURS, the ruling's one exception] An arm holding the reference code's receiver gate itself (GATE's text,
        // both sides of it) is held to the upper side only: that gate drops light by design (SSRTCS.compute:269,
        // :278-280). Every other arm, S included when it exists, is held to both sides [NV: Falcor
        // HairChiang16Tests.cpp:73], at 0.001 [OURS: the sums are exact].
        const bool receiver_gate = std::any_of(own->mutations.begin(), own->mutations.end(), [](const Mutation& mutation) {
          return mutation.from == GATE.from && mutation.to == GATE.to;
        });
        const bool g7f = sides.finite && sides.upper_frame && sides.upper_mean && (sides.lower || receiver_gate);
        std::printf(" | G7f %s, %s", g7f ? "pass" : "FAIL", receiver_gate ? "upper side (receiver gate)" : "two-sided");
        tally(own->name, cell_name(state.room, config, 32) + " G7f", g7f);
      }
      if (!traced.finite) {
        std::printf(" | NOT FINITE");
      }
      std::printf("  [%.0f s, %.1f s]\n", elapsed(), elapsed() - started);
      return sides;
    };
    // C8f's base: O1x's twin (the twins are in `arms` order).
    const size_t o1x = static_cast<size_t>(&arm_named("O1x [OURS-part]") - arms.data());
    int h_cells = 0;
    for (const Geometry& room : {four[0], four[2]}) {
      const State state = open_state(room);
      const Prepared white = Prepare(state.scene, LightSet::WHITE, room.d24, passes);
      for (const Config& config : {SHIPPED, OFF_OFF}) {
        const std::string cell = cell_name(room, config, 32);
        std::printf("  -- H furnace (R-1993: every surface's light 1 + the fill; G7f, C8f): %s\n", cell.c_str());
        if (config.name == SHIPPED.name) {
          for (const Arm* arm : std::array<const Arm*, 2>{&arm_named("O1x [OURS-part]"), &controls[3]}) {
            const double started = elapsed();
            const Traced& traced = draw(state, white, "white", *arm, config, 32);
            const bool disk = (arm->reach == Reach::P);
            const auto reference = Values(state.reference, disk ? DISK_VIS : SPHERE_VIS, false, WHITE_LUMINANCE);
            const Score score = Compare(Lum(traced.mean), reference, state.reference.surface);
            const bool g7 = std::abs(score.bias) <= 0.10 && traced.largest_mean <= 1.001;
            const bool g6 = traced.peak[0] <= white.light_max[0] * 1.001f && traced.peak[1] <= white.light_max[1] * 1.001f
                            && traced.peak[2] <= white.light_max[2] * 1.001f;
            const float largest_frame = std::max({traced.peak[0], traced.peak[1], traced.peak[2]});
            std::printf("   %-34s | %s bias %+.4f L1 %.4f, largest cycle mean %.4f, largest texel-frame %.4f (light %.4f) | G7 %s G6 %s  [%.0f s, %.1f s]\n",
                        arm->name.c_str(), DOMAIN_NAMES[disk ? DISK_VIS : SPHERE_VIS], score.bias, score.error, traced.largest_mean, largest_frame,
                        white.light_max[0], g7 ? "pass" : "FAIL", g6 ? "pass" : "FAIL", elapsed(), elapsed() - started);
            char printed[64];
            std::snprintf(printed, sizeof(printed), "%+.4f %.4f %.4f %.4f", score.bias, score.error, traced.largest_mean, largest_frame);
            const auto& [line, frozen] = anchors.at(room.name + "|" + arm->name);
            if (frames == 64) {
              Invalid(frozen == printed, "   ANCHOR %s, %s: \"%s\" (gate 1217_0824 line %d: \"%s\")", room.name.c_str(), arm->name.c_str(), printed, line,
                      frozen.c_str());
            } else {
              std::printf("   ANCHOR %s, %s: \"%s\" (not judged at %u frames)\n", room.name.c_str(), arm->name.c_str(), printed, frames);
            }
          }
        }
        const FurnaceSides base = furnace_line(state, white, config, furnace[o1x], nullptr);
        Invalid(base.upper_frame && base.lower_frame && base.finite, "   C8f BASE (%s): O1x + fill must read 1 within 0.001 in every traced texel-frame",
                cell.c_str());
        const FurnaceSides c8f = furnace_line(state, white, config, furnace[arms.size()], nullptr);
        Invalid(!c8f.upper_frame && !c8f.upper_mean, "   C8f CONTROL (%s): share x 1.01 + fill must FAIL G6 and G7's second clause", cell.c_str());
        const FurnaceSides c2f = furnace_line(state, white, config, furnace[arms.size() + 1], nullptr);
        Invalid(!c2f.lower_frame, "   C2f CONTROL (%s): light x 0.8 + fill must FAIL the lower side in a texel-frame", cell.c_str());
        const FurnaceSides c2d = furnace_line(state, white, config, furnace[arms.size() + 2], nullptr);
        Invalid(!c2d.lower_frame, "   C2d CONTROL (%s): frame 0 x 0.97 + fill must FAIL the lower side in a texel-frame (the MIN blend)", cell.c_str());
        for (size_t i = 0; i < arms.size(); ++i) furnace_line(state, white, config, furnace[i], &arms[i]);
        ++h_cells;
      }
      if (first_only) break;
    }
    // Every cell's Invalid lines are its own: a cell not drawn would leave no line, so the cells are counted.
    const int expected_cells = (first_only ? 2 : 4);
    Invalid(h_cells == expected_cells, "   H CELLS: %d of %d drawn", h_cells, expected_cells);
  }

  // The controls' verdicts across cells.
  std::printf("\n== controls across cells\n");
  if (want('A')) {
    Invalid(c0_cells > 0 && c0_g1_failed == c0_cells, "   C0 CONTROL must FAIL G1 in every flat gated cell: failed %d of %d", c0_g1_failed, c0_cells);
    Invalid(c0_g5_cells > 0 && c0_g5_failed == c0_g5_cells, "   C0 CONTROL must FAIL G5: failed %d of %d G5 cells", c0_g5_failed, c0_g5_cells);
    Invalid(c0_g7_cells > 0 && c0_g7_failed == c0_g7_cells, "   C0 CONTROL must FAIL G7's first clause in every white-room cell: failed %d of %d",
            c0_g7_failed, c0_g7_cells);
    Invalid(c8_g6_failed > 0, "   C8 CONTROL share x 1.01 must FAIL G6: failed in %d of %d cells", c8_g6_failed, c8_cells);
    std::printf("   C8 CONTROL share x 1.01, G7 in the open white rooms (frozen: must FAIL; read in C8f since R-1993, a change after data): failed in %d white-room cells\n",
                c8_g7_failed);
  }

  // C0 against F1 per surface (the re-check's S3), the shipped default.
  if (want('A')) {
    std::printf("\n== C0 against F1 per surface, the shipped default (bias against E_vis (sphere); F1 + P against E_vis (disk))\n");
    for (const Geometry& room : four) {
      const std::string cell = cell_name(room, SHIPPED, 32);
      if (!results.contains(cell + "|C0 today")) continue;
      std::printf("   %-18s", room.name.c_str());
      for (const char* name : {"C0 today", "F1", "F1 + P"}) {
        const CellResult& result = results[cell + "|" + name];
        std::printf(" | %s %+.3f: side %+.3f floor %+.3f back %+.3f", name, result.all.bias, result.surfaces[1].bias, result.surfaces[2].bias,
                    result.surfaces[4].bias);
      }
      std::printf("\n");
    }
  }

  // The tallies and the official candidate per reach (R2:1020-1023: the most gated bars passed, then the lower mean L1).
  std::printf("\n== gated bars per arm (cells x G1-G4, G6; G5, G7 and G7f cells)\n");
  for (const Arm& arm : arms) {
    const Tally& entry = tallies[arm.name];
    std::printf("   %-34s passed %4d, failed %4d, mean L1 over its gated cells %.4f\n", arm.name.c_str(), entry.passed, entry.failed,
                entry.error_sum / std::max(entry.cells, 1));
  }
  // Ranked only over every block (a partial run, `--blocks H` alone, would rank on its own bars).
  if (blocks == "ABCDEFGH") {
    for (const Reach reach : {Reach::TODAY, Reach::F3, Reach::P}) {
      const Arm* best = nullptr;
      for (const Arm& arm : arms) {
        if (!arm.official || arm.reach != reach) continue;
        const Tally& entry = tallies[arm.name];
        if (best == nullptr) {
          best = &arm;
          continue;
        }
        const Tally& current = tallies[best->name];
        const double mean = entry.error_sum / std::max(entry.cells, 1);
        const double current_mean = current.error_sum / std::max(current.cells, 1);
        if (entry.passed > current.passed || (entry.passed == current.passed && mean < current_mean)) best = &arm;
      }
      if (best != nullptr) {
        std::printf("   official candidate, %s: %s (passed %d, failed %d)\n", REACH_NAMES[static_cast<int>(reach)], best->name.c_str(),
                    tallies[best->name].passed, tallies[best->name].failed);
      }
    }
  } else {
    std::printf("   (official candidate: not ranked in a partial run)\n");
  }
  for (const Arm& arm : arms) {
    const Tally& entry = tallies[arm.name];
    if (entry.failures.empty()) continue;
    std::printf("   %s failed:", arm.name.c_str());
    for (size_t i = 0; i < entry.failures.size() && i < 400; ++i) std::printf("%s %s", (i == 0) ? "" : ";", entry.failures[i].c_str());
    std::printf("\n");
  }
  std::printf("\n%s%s: %d INVALID  [%.0f s]\n", gate_run ? ((blocks == "H") ? "BLOCK H " : "") : "SMOKE ", (invalid == 0) ? "VALID" : "NOT VALID",
              invalid, elapsed());
  if (!gate_run) return 2;
  return (invalid == 0) ? 0 : 1;
}
