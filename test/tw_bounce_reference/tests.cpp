// GT-VBGI's scalar Light Bounce (twattila/light_bounce_trace.hlsli, R-977 / U-VB3) against exact references: R-1959's
// gate (d_r1959_vbgi_1217 rev 2 sec. 6 with its Opus re-check; the bars, cells, arms and own choices frozen before any
// data in S\coord_1217\r1959_tests_result_1217.md sec. 1). At 3840 x 2160, the trace at Quarter (960 x 540), on the graphics
// card only (WARP takes hours for it and is refused):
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
// S (d_r1959 sec. 4.2-4.4, ATN's Q2 of 12-17: test-only arms): the own coverage rule under each reach, its F4 normals from
// a mutant of the prepare, its controls C4, C5, C6, C7, C9 and C10, and k = 2 printed. The shipped shader holds none of it.
// `--scene N`: only the block's N-th scene, so a stopped run loses one scene; gate.py joins the parts' logs (their lines
// that start with @), names the official candidates and reads W1-W3 (sec. 6.5).
// `--shipped <twattila folder>`: no gate; that folder's entries against the snapshot's, bit for bit on the rooms of block A:
// light_bounce_trace_screen_reach is "F1 + P, density" and light_bounce_trace is C0 (exit 0). There, and with `--frame` on a
// recorded frame, NVIDIA's parts of it against NVIDIA's own text in their place (Conforms: the planes, test/nvidia_viewnormal.hlsli; which
// samples light a texel, test/nvidia_backface.hlsli), with a planted fault in each. Then a room whose normals lean 20 degrees away
// from the camera, past it on surfaces seen flatter than that: the same bits, and on those texels the exact light found both ways and by formula, and each
// form against it. CONTROLS there: the snapshot's receiver, its normal turned toward the camera, and an exact light with that turn.
// At last the campaign map's scale: a room of 1 / 32 unit a metre lights as the same room in metres, to the bit, in each entry.
// `--trim`: the gate for the arms still in question: today, the published reach (F1 + P) with a fixed count and with the one that
// grows with the reach, and S under the same reach, every room and every bar. Each planted fault once, on the smallest room that
// shows it. An arm that failed a gated bar is drawn on only where S is compared with it (W2, W3); once S failed one, the rest
// of the rooms is left out (every verdict is decided). The whole gate is then one process and one log (gate.py <folder> <tag>).
// `--own A`, `--own B`, `--own C`, `--own D`: the S the gate is for: NVIDIA Research's rule (one texel's light with its place) in the levels alone,
// with the fixed step count, with the growing one, that with a body at least its texel wide, and that with 2 directions; without it S with one pixel's light at every level.
// `--self`: no gate; G5's leak in single cells: S and four other forms with today's mean light, with one pixel's light at every
// level, and with each of the two passes alone changed (LightForm).
// `--wall` [`--pictures <folder>`]: no gate; one change at a time to S with the growing count, on the side wall of the room with
// its floor in strips (or that room's bounce as today's, the published and the own form find it, and the exact one).
// `--motion` [`--frame <planes folder>`] [`--take name`] [`--speed metres a frame`]: no gate; the forms' flicker while the camera or
// things move, with the shipped filter and denoiser (Motion).
// `--dense --light` with `--shipped` and `--frame`: no gate; today's mean light and one pixel's (LightForm) on a recorded frame,
// each against a dense march that reads every sample at full detail (`--pictures <folder>`: the march's mean bounce, and
// that of those four, each with today's levels and NVIDIA's, float rgb a
// trace texel). With `--time N` instead: the trace draw's GPU time of
// today, the growing published reach and S with the growing count and its texel's width with 1 and 2 directions (the prepare's passes are not timed).
// `--exact`: no gate, no graphics card; the reference itself: its rays against Lambert's closed formula for a polygon's light on a
// floor (no rays in it; hidden light counted, no radius), and what the pictures show against a plain sum over the screen's pixels.
// `--ssrt3 <SSRTCS.compute> <its Unity stand-in>` [`--frame`] [`--arms <file>`] [`--pictures <folder>`]: no gate; the paper's authors'
// own shader (SSRT3, MIT, kept outside the repository, unchanged), today's form, the published one and S against the exact light:
// in three rooms the exact planes', on a recorded frame rays over the depth buffer's surface (SurfaceLight).
// `--edges` [`--frame`] [`--rays N`] [`--pictures <folder>`]: no gate; thin dark and bright lines (FindLines), form by form.
// `--facing --frame <folder> --pictures <folder>` [`--arms <file>`]: no gate; which samples face a texel (Back-Face Rejection): every texel's
// bounce, form by form, and `--meadow <folder> --frame <folder>` [`--blades eye width height density`] [`--rays N`]: the synthetic meadow
// for it, with its exact light (MakeMeadow; no graphics card).
// `--lines`: no gate; the light row by row across the ridges of the floor in strips, S with one change at a time.
// `--fix N`: S's rules beside an edge (Element: bits 1 and 16); the shipped shader's without it.
// `--compile`: only the shaders, into RENODX_TW_SHADER_CACHE's folder (before a run takes the card).
// `--shipped <folder> --frame <planes folder>`: no gate; both shipped entries on a recorded game frame (frame_planes.py's
// files: its camera, light buffer, normals and depth): every texel of every frame finite, the sky's texels as with today's
// reach, and what the sky would add as a light (the published reach without its sky test). Its pictures go to `--pictures <folder>` (else
// beside the frame's files), there also "nvidia.bin", the mean bounce with Back-Face Rejection on as Attila draws it.
// `--radiosity` with `--shipped`, `--frame` and `--pictures`: no gate; paper against paper (R-2800): GT-VBGI as shipped, with points for its
// samples, and NVIDIA's Deep G-Buffer radiosity whole (test/nvidia_deep_gbuffer_radiosity.ps_5_0.hlsl) with one layer and, where the folder
// holds a second one (behind_light, behind_normal, behind_view_depth .bin), with two. For each its mean light and its noise of one frame
// (<form>.bin, <form>_noise.bin: float rgb and the luminance's standard deviation, a trace texel), beside them the inputs and one raw frame
// for a second writing of her text (raw_*.bin). `--time N` instead: each form's draw time.
// `--plants <file>` with `--radiosity`: GT-VBGI's leaf rule instead of the papers' forms (R-2900). The file: one byte a pixel of the frame, 1 =
// a plant (the game's stencil 0x11 at t48, else 1). Forms: thin (as shipped), no_own (a leaf as deep as a solid), today (no leaf rule), and
// the planted faults whole, all, up and turned, 64 frames' means each. Beside them the one march for occlusion and bounce (R-745,
// light_bounce_trace_open: `one`, `one_no_own`, and `one_no_leaf`, without the leaf rule) with its open share too (<form>_open.bin, a double a trace texel).
// `--dense` with `--shipped <folder>` [`--frame <planes folder>`]: no gate; each reach's 32-step trace against the same
// integral marched at nearly every texel of the published disk (2048 steps a side; the shipped slab and S's element), which
// on the rooms of block A is itself held to the exact E_vis (disk) first.
// `--dense --steps`: the same dense marches, against them today's reach at 32, 64 and 128 steps a side and the published one
// at 32, 48, 64, 128 and at a count that grows with the reach on screen (R-2516). With `--time N` and a `--frame` instead of
// the marches: the trace draw's GPU time of each of them, N rounds in turn after 8 warm-up rounds (alone on the card only).
// tests.exe <shader snapshot folder> [--frames N] [--blocks letters] [--scene N] [--first]
//           [--shipped <folder> [--frame <folder>] [--dense [--steps [--time N]]]]
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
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
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <numeric>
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
#if !defined(BOUNCE_SCALE)
#define BOUNCE_SCALE 4
#endif
constexpr UINT SCALE = BOUNCE_SCALE;  // Quarter (the shipped light_bounce_resolution 2); --shipped --frame alone at 2 and 1 too
constexpr UINT REFERENCE_STRIDE = 16;  // every 16th trace texel each way
constexpr int RAYS = 4096;
constexpr float THICKNESS = 0.15f;  // the test's second thickness: the Sliders' default (light_bounce.hpp:105)
// The Total War add-ons ship 0.10 m with Auto Thickness on (lighting_settings.hpp:101, fed to the bounce at :49).
constexpr float SHIPPED_THICKNESS = 0.10f;
// G9d: a Total War near / far (anti_aliasing.hpp:1603-1604's constants), standard z, the depth D24 UNORM.
constexpr double G9D_NEAR = 0.1;
constexpr double G9D_FAR = 1e5;
// Attila 64's own G9d cell (d_r1959 sec. 5.5's rule): its depth (D24, 1 m / 13000 m) has a quantum of 7.7e-4 x the
// distance at its far plane; this near gives room x20's far wall (120 m) the same: 120 / (near x 2^24) = 7.7e-4.
constexpr double G9D_NEAR_ATTILA = 120.0 / (7.7e-4 * 16777216.0);

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
std::string shader_folder;
UINT frames = 64;
int invalid = 0;
bool compile_only = false;  // --compile: nothing is drawn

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

// Each of `mutations` for the file at `path` applied to its `text` (its line ends made LF first), `matches[i]` counting the
// files where mutation i matched exactly once (-1000 where it matched more than once).
void Mutate(const std::string& path, const std::vector<Mutation>& mutations, std::vector<int>* matches, std::vector<char>* text) {
  std::string source;
  for (size_t i = 0; i < mutations.size(); ++i) {
    if (!path.ends_with(mutations[i].file)) continue;
    if (source.empty()) {
      source.assign(text->begin(), text->end());
      for (size_t at = source.find("\r\n"); at != std::string::npos; at = source.find("\r\n", at)) source.erase(at, 1);
    }
    const size_t at = source.find(mutations[i].from);
    if (at == std::string::npos) continue;
    if (source.find(mutations[i].from, at + 1) != std::string::npos) {
      (*matches)[i] = -1000;
      continue;
    }
    source.replace(at, mutations[i].from.size(), mutations[i].to);
    ++(*matches)[i];
  }
  if (!source.empty()) text->assign(source.begin(), source.end());
}

// Includes relative to the including file, as fxc, each with its mutations.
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
    Mutate(path, mutations_, matches_, text.get());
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
// The snapshot's trace turned the receiver's normal toward the camera; the shipped shaders take it as it is (R-1959, 12-22). So does
// every arm made from the snapshot, unless `turned_receiver` (the planted fault: --shipped, the room whose normals lean away).
const Mutation RECEIVER_AS_IS = {"light_bounce_trace.hlsli", "const float3 normal = (dot(center.normal, view_direction) < 0.f) ? -center.normal : center.normal;",
                                 "const float3 normal = center.normal;"};
bool turned_receiver = false;

std::vector<char> Compile(const std::string& file, const char* profile, const std::vector<Mutation>& asked = {}, bool* found = nullptr) {
  std::vector<Mutation> mutations = asked;
  if (file.starts_with("light_bounce_trace") && !turned_receiver) mutations.push_back(RECEIVER_AS_IS);
  const std::string path = shader_folder + "\\" + file;
  const auto unchanged = ReadFile(path);
  auto text = unchanged;
  const D3D_SHADER_MACRO macros[] = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {nullptr, nullptr}};
  std::vector<int> matches(mutations.size(), 0);
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  // RENODX_TW_SHADER_CACHE: compiled once, kept under the hash of the preprocessed source (its macros, includes and mutations).
  std::string kept;
  char cache[MAX_PATH] = {};
  if (GetEnvironmentVariableA("RENODX_TW_SHADER_CACHE", cache, sizeof(cache)) != 0) {
    std::vector<int> unread(mutations.size(), 0);
    Mutate(path, mutations, &unread, &text);
    Includes reading(path.substr(0, path.find_last_of("\\/")), mutations, &unread);
    if (SUCCEEDED(D3DPreprocess(text.data(), text.size(), path.c_str(), macros, &reading, &blob, nullptr))) {
      uint64_t hash = 14695981039346656037ull;  // FNV-1a
      for (const char c : std::string(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize()) + profile) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
      }
      char name[64];
      std::snprintf(name, sizeof(name), "\\%016llx_%zu.cso", static_cast<unsigned long long>(hash), blob->GetBufferSize());
      kept = cache + std::string(name);
      if (found != nullptr) *found = std::all_of(unread.begin(), unread.begin() + static_cast<std::ptrdiff_t>(asked.size()), [](int count) { return count == 1; });
      if (auto code = ReadFile(kept); !code.empty()) return code;
    }
    blob = nullptr;
  }
  text = unchanged;
  Mutate(path, mutations, &matches, &text);
  Includes includes(path.substr(0, path.find_last_of("\\/")), mutations, &matches);
  if (FAILED(D3DCompile(text.data(), text.size(), path.c_str(), macros, &includes, "main", profile,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &blob, &errors))) {
    std::printf("  %s: not compiled: %s\n", file.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return {};
  }
  if (found != nullptr) {
    *found = std::all_of(matches.begin(), matches.begin() + static_cast<std::ptrdiff_t>(asked.size()), [](int count) { return count == 1; });
    for (size_t i = 0; i < asked.size(); ++i) {
      if (matches[i] != 1) std::printf("  mutation of %s not matched once: \"%.60s\"\n", mutations[i].file, mutations[i].from.c_str());
    }
  }
  const auto* bytes = static_cast<const char*>(blob->GetBufferPointer());
  if (!kept.empty()) std::ofstream(kept, std::ios::binary).write(bytes, static_cast<std::streamsize>(blob->GetBufferSize()));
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
  if (compile_only) return;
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
// 1 / z (`near_plane` 0), or (G9d) the standard-z value of near_plane / G9D_FAR, which the inverse projection's last
// column turns back into 1 / z = 1 / near - value x (far - near) / (near x far).
constexpr double A = FOV_TAN * WIDTH / HEIGHT;  // tan of half the horizontal field of view
constexpr double B = FOV_TAN;

// A recorded frame's camera_VS_PS (--frame), in place of the rooms'.
std::vector<char> recorded_camera;

void SetCamera(double near_plane) {
  if (!recorded_camera.empty()) {
    SetConstants(10, recorded_camera.data(), static_cast<UINT>(recorded_camera.size()));
    SetConstants(11, recorded_camera.data(), static_cast<UINT>(recorded_camera.size()));
    return;
  }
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
  if (near_plane > 0) {
    set(20, 0, 0, -(G9D_FAR - near_plane) / (near_plane * G9D_FAR), 1 / near_plane);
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
  double lean = 0;   // --shipped: every G-buffer normal turned away from the camera by this (radians), past it on surfaces seen flatter
  double slope = 0;  // G9g: the floor's strips' slope (radians; 0 flat)
  double near_plane = 0;  // G9d: the depth buffer D24 UNORM, standard z, this near / G9D_FAR (0: float 1 / z)
  bool d16 = false;       // C10: that depth as D16 UNORM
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
// standard-z value's D24 UNORM words, C10's its D16 ones), and each pixel's surface.
struct Scene {
  std::vector<std::array<float, 4>> normal;
  std::vector<float> depth;
  std::vector<uint32_t> d24;
  std::vector<uint16_t> d16;
  std::vector<uint8_t> surface;
};

Scene Build(const Geometry& room) {
  Scene scene;
  const size_t count = size_t{WIDTH} * HEIGHT;
  scene.normal.resize(count), scene.depth.resize(count), scene.surface.resize(count);
  if (room.near_plane > 0 && room.d16) scene.d16.resize(count);
  if (room.near_plane > 0 && !room.d16) scene.d24.resize(count);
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
        if (room.lean > 0) n = Unit((n * std::cos(room.lean)) + (Unit(ray - (n * Dot(ray, n))) * std::sin(room.lean)));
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
        if (room.near_plane > 0) {
          const double value = std::clamp(G9D_FAR / (G9D_FAR - room.near_plane) * (1 - (room.near_plane / z)), 0.0, 1.0);
          if (room.d16) {
            scene.d16[i] = static_cast<uint16_t>(std::lround(value * 65535.0));
          } else {
            scene.d24[i] = static_cast<uint32_t>(std::lround(value * 16777215.0));
          }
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
const UINT LEVELS = std::min<UINT>((SCALE == 1) ? 7 : 6, std::bit_width(std::max(TRACE_WIDTH, TRACE_HEIGHT)));  // light_bounce.hpp's

// The light a prepared texel holds. MEAN: today's, the mean of its block of pixels, each level the mean of 2 x 2, while its
// place and normal are ONE pixel's. PICKED: that pixel's own light at every level, as NVIDIA Research's screen-space radiosity
// keeps them together (Mara, McGuire, Nowrouzezahrai and Luebke 2016, "Deep G-Buffers for Stable Global Illumination
// Approximation": DeepGBufferRadiosity_minify.pix takes colour, normal and depth from one rotated-grid texel; Therrien et al.'s
// Algorithm 1 reads a sample's light and place at one pixel too). The two halves of it alone tell which pass mixes.
enum class LightForm { MEAN, PICKED, LEVELS_PICKED, PREPARE_PICKED };
constexpr int LIGHT_FORMS = 4;
constexpr std::array<const char*, LIGHT_FORMS> LIGHT_FORM_NAMES = {"mean light (today)", "one pixel's light (NVIDIA's)", "prepare mean, levels one texel's",
                                                                   "prepare one pixel's, levels mean"};

// The prepared textures of one scene and light (prepare + levels, drawn once: no history, nothing moves), the trace's
// target and the frames' sums (sum: added; peak: the largest of each texel over the frames; low: the smallest).
struct Prepared {
  Texture light, geometry, history, traced, sum, peak, low;
  Texture plane_geometry;   // S: `geometry` with F4's normal (the depth buffer's plane) in place of the G-buffer's
  Texture receiver_normal;  // S: level 0's G-buffer normal, as `geometry` holds it: the receiver's hemisphere
  std::vector<V3> cpu_plane;  // plane_geometry's level-0 normals, decoded
  Texture shipped_planes;  // --shipped: light_bounce_planes' output and its levels, with the light those levels hold
  Texture shipped_light;
  std::array<Texture, 2> other_planes;  // Passes::other_planes', level 0 alone
  double near_plane = 0;
  std::vector<V3> cpu_normal;               // level 0's normals, decoded
  std::array<float, 3> light_max = {};      // level 0's largest light per channel (G6)
  std::array<Texture, LIGHT_FORMS> lights;  // the other forms of `light` (LightForm; MEAN: `light` itself)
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
      .units_per_metre = 1.f,
  };
}

struct Passes {
  ComPtr<ID3D11PixelShader> prepare, levels, accumulate;
  ComPtr<ID3D11PixelShader> prepare_plane;  // the prepare with F4 (S)
  ComPtr<ID3D11PixelShader> prepare_picked, levels_picked;  // LightForm::PICKED's
  ComPtr<ID3D11PixelShader> shipped_planes, shipped_levels;  // --shipped's (null otherwise)
  std::array<ComPtr<ID3D11PixelShader>, 2> other_planes;     // with them: NVIDIA's own text, the planted fault
  ComPtr<ID3D11BlendState> accumulate_blend;
};

constexpr DXGI_FORMAT RGBA32 = DXGI_FORMAT_R32G32B32A32_FLOAT;

// The prepare and its levels over a G-buffer (t40 the light, t42 normals, t43 colours, t45 depth).
Prepared PrepareFrom(Views gbuffer, double near_plane, const Passes& passes) {
  Prepared prepared = {.light = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, LEVELS),
                       .geometry = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT, LEVELS),
                       .history = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT),
                       .traced = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT),
                       .sum = Make(TRACE_WIDTH, TRACE_HEIGHT, RGBA32),
                       .peak = Make(TRACE_WIDTH, TRACE_HEIGHT, RGBA32),
                       .low = Make(TRACE_WIDTH, TRACE_HEIGHT, RGBA32),
                       .plane_geometry = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT, LEVELS),
                       .receiver_normal = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32_UINT),
                       .near_plane = near_plane};
  constexpr float ZERO[4] = {};
  context->ClearRenderTargetView(prepared.history.rtvs[0].Get(), ZERO);
  SetCamera(near_plane);
  const LightBounceConstants lb = Settings(3, THICKNESS, 32, false, false);
  SetConstants(12, &lb, sizeof(lb));
  gbuffer.emplace_back(41, prepared.history.srv.Get());
  const auto levels = [&](const Texture& lit, const Texture& geometry, ID3D11PixelShader* shader) {
    for (UINT level = 1; level < LEVELS; ++level) {
      Draw(shader, {lit.rtvs[level].Get(), geometry.rtvs[level].Get()},
           {{46, lit.level_srvs[level - 1].Get()}, {47, geometry.level_srvs[level - 1].Get()}},
           std::max(TRACE_WIDTH >> level, 1u), std::max(TRACE_HEIGHT >> level, 1u));
    }
  };
  Draw(passes.prepare.Get(), {prepared.light.rtvs[0].Get(), prepared.geometry.rtvs[0].Get()}, gbuffer, TRACE_WIDTH, TRACE_HEIGHT);
  levels(prepared.light, prepared.geometry, passes.levels.Get());
  for (const LightForm form : {LightForm::PICKED, LightForm::LEVELS_PICKED, LightForm::PREPARE_PICKED}) {
    // The same places drawn again, not read.
    const Texture unread = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT, LEVELS);
    Texture& lit = prepared.lights[static_cast<int>(form)];
    lit = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, LEVELS);
    Draw(((form == LightForm::LEVELS_PICKED) ? passes.prepare : passes.prepare_picked).Get(), {lit.rtvs[0].Get(), unread.rtvs[0].Get()}, gbuffer,
         TRACE_WIDTH, TRACE_HEIGHT);
    levels(lit, unread, ((form == LightForm::PREPARE_PICKED) ? passes.levels : passes.levels_picked).Get());
  }
  {
    // S's prepare: its light into a texture of its own, not read (every arm reads the one light above).
    const Texture unread = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, LEVELS);
    Draw(passes.prepare_plane.Get(), {unread.rtvs[0].Get(), prepared.plane_geometry.rtvs[0].Get(), prepared.receiver_normal.rtvs[0].Get()}, gbuffer,
         TRACE_WIDTH, TRACE_HEIGHT);
    levels(unread, prepared.plane_geometry, passes.levels.Get());
  }
  if (passes.shipped_planes) {
    prepared.shipped_planes = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT, LEVELS);
    prepared.shipped_light = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, LEVELS);
    Draw(passes.shipped_planes.Get(), {prepared.shipped_planes.rtvs[0].Get()}, gbuffer, TRACE_WIDTH, TRACE_HEIGHT);
    context->CopySubresourceRegion(prepared.shipped_light.texture.Get(), 0, 0, 0, 0, prepared.light.texture.Get(), 0, nullptr);
    levels(prepared.shipped_light, prepared.shipped_planes, passes.shipped_levels.Get());
    for (size_t form = 0; form < passes.other_planes.size(); ++form) {
      prepared.other_planes[form] = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT);
      Draw(passes.other_planes[form].Get(), {prepared.other_planes[form].rtvs[0].Get()}, gbuffer, TRACE_WIDTH, TRACE_HEIGHT);
    }
  }
  for (const auto& texel : ReadBack(prepared.plane_geometry)) prepared.cpu_plane.push_back(DecodeNormal(texel[1]));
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

Prepared Prepare(const Scene& scene, LightSet set, const Geometry& room, const Passes& passes) {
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
  if (room.near_plane > 0) {
    // A real D24 UNORM depth (R24_UNORM_X8 view; C10: R16_UNORM): the shader reads the unorm value, as from a
    // depth-stencil buffer.
    ComPtr<ID3D11Texture2D> texture;
    const DXGI_FORMAT format = (room.d16 ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R24G8_TYPELESS);
    const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    D3D11_SUBRESOURCE_DATA init = {scene.d24.data(), WIDTH * 4, 0};
    if (room.d16) init = {scene.d16.data(), WIDTH * 2, 0};
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = (room.d16 ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R24_UNORM_X8_TYPELESS),
                                            .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
    view.Texture2D = {0, 1};
    if (FAILED(device->CreateTexture2D(&desc, &init, &texture)) || FAILED(device->CreateShaderResourceView(texture.Get(), &view, &depth_view))) {
      std::printf("unorm depth not made\n");
      std::exit(4);
    }
  } else {
    depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, scene.depth.data());
    depth_view = depth.srv;
  }
  return PrepareFrom({{40, light.srv.Get()}, {42, normal.srv.Get()}, {43, colour.srv.Get()}, {45, depth_view.Get()}}, room.near_plane, passes);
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

// What an arm's trace reads as the samples' geometry: today's (the G-buffer's normal), or S's (F4's normal, and the
// receiver's G-buffer normal beside it); C7: S on the G-buffer's normal. SHIPPED_LEVELS:
// today's geometry with the light of light_bounce_levels_texel; SHIPPED_PLANES: light_bounce_planes' geometry too.
enum class Inputs { TODAY, PLANE, GBUFFER_AS_PLANE, SHIPPED_LEVELS, SHIPPED_PLANES };

Views TraceViews(const Prepared& prepared, Inputs inputs, LightForm form = LightForm::MEAN) {
  if (inputs == Inputs::SHIPPED_LEVELS) {
    return {{41, prepared.history.srv.Get()}, {46, prepared.shipped_light.srv.Get()}, {47, prepared.geometry.srv.Get()}, {48, prepared.geometry.srv.Get()}};
  }
  if (inputs == Inputs::SHIPPED_PLANES) {
    return {{41, prepared.history.srv.Get()}, {46, prepared.shipped_light.srv.Get()}, {47, prepared.shipped_planes.srv.Get()}, {48, prepared.geometry.srv.Get()}};
  }
  const Texture& geometry = (inputs == Inputs::PLANE) ? prepared.plane_geometry : prepared.geometry;
  Views views = {{41, prepared.history.srv.Get()}, {46, ((form == LightForm::MEAN) ? prepared.light : prepared.lights[static_cast<int>(form)]).srv.Get()}, {47, geometry.srv.Get()}};
  // Today's form reads none; the shipped screen reach's own normal is the prepared geometry's.
  views.emplace_back(48, ((inputs == Inputs::TODAY) ? prepared.geometry : prepared.receiver_normal).srv.Get());
  return views;
}

// The trace drawn for frames 0 to `frames` - 1, each frame added into `sum`, maxed into `peak` and minned into `low` on
// the GPU (one read at the half cycle and one at the end).
Traced Trace(const Prepared& prepared, const Passes& passes, ID3D11PixelShader* trace, Inputs inputs, LightBounceConstants lb,
             const std::vector<size_t>& texels, LightForm form = LightForm::MEAN) {
  constexpr float ZERO[4] = {};
  constexpr float LOW_CLEAR[4] = {1e30f, 1e30f, 1e30f, 1e30f};
  context->ClearRenderTargetView(prepared.sum.rtvs[0].Get(), ZERO);
  context->ClearRenderTargetView(prepared.peak.rtvs[0].Get(), ZERO);
  context->ClearRenderTargetView(prepared.low.rtvs[0].Get(), LOW_CLEAR);
  SetCamera(prepared.near_plane);
  std::vector<std::array<uint32_t, 4>> half;
  for (UINT frame = 0; frame < frames; ++frame) {
    lb.frame = static_cast<float>(frame);
    SetConstants(12, &lb, sizeof(lb));
    Draw(trace, {prepared.traced.rtvs[0].Get()}, TraceViews(prepared, inputs, form), TRACE_WIDTH, TRACE_HEIGHT);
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

// Sec. 6.1's reference texels and their surfaces, no light yet.
// `columns`: only these trace columns, every row (stride 1).
Reference ReferenceTexels(const Scene& scene, UINT stride = REFERENCE_STRIDE, std::array<UINT, 2> columns = {0, TRACE_WIDTH}) {
  Reference reference;
  for (UINT y = stride / 2; y < TRACE_HEIGHT; y += stride) {
    for (UINT x = columns[0] + (stride / 2); x < columns[1]; x += stride) {
      const size_t pixel = (size_t{y} * SCALE * WIDTH) + (size_t{x} * SCALE);
      const double depth = scene.depth[pixel];
      if (!(depth > 1e-5 && depth < 1e3)) continue;
      reference.texels.push_back((size_t{y} * TRACE_WIDTH) + x);
      reference.surface.push_back(scene.surface[pixel]);
    }
  }
  return reference;
}

// `rays` cosine-weighted rays per reference texel from its exact place (the exact depth, also in G9d), around the
// prepared normal (G9: the tilted one; rays below the geometric plane carry nothing); `seed` per texel. `only`: these trace
// texels.
Reference MakeReference(const Geometry& room, const Scene& scene, const Prepared& prepared, uint32_t seed, UINT stride = REFERENCE_STRIDE, int rays = RAYS,
                        std::array<UINT, 2> columns = {0, TRACE_WIDTH}, const std::vector<size_t>* only = nullptr, bool turned = false) {
  Reference reference = ReferenceTexels(scene, stride, columns);
  if (only != nullptr) {
    reference = {.texels = *only};
    for (const size_t texel : *only) reference.surface.push_back(scene.surface[((texel / TRACE_WIDTH) * SCALE * WIDTH) + ((texel % TRACE_WIDTH) * SCALE)]);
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
      V3 geometric = SurfaceNormal(room, reference.surface[k], p);
      if (Dot(geometric, p * -1) < 0) geometric = geometric * -1;
      // As SurfaceLight's: on the surface's own side, never turned toward the camera (`turned`: the planted fault).
      V3 n = prepared.cpu_normal[i];
      if (Dot(n, turned ? p * -1 : geometric) < 0) n = n * -1;
      const V3 helper = (std::abs(n.x) < 0.9) ? V3{1, 0, 0} : V3{0, 1, 0};
      const V3 t = Unit(Cross(helper, n));
      const V3 b = Cross(n, t);
      // The published radius on screen at the texel's view depth, in trace texels (Alg. 1 l. 5).
      const double radius_texels = room.radius * 0.5 * HEIGHT / B / p.z / SCALE;
      std::array<std::array<std::array<double, SURFACES>, 2>, DOMAINS> counts = {};
      for (int ray = 0; ray < rays; ++ray) {
        const double r1 = uniform(rng);
        const double r2 = uniform(rng);
        const double sr = std::sqrt(r1);
        const V3 dir = Unit((t * (sr * std::cos(2 * PI * r2))) + (b * (sr * std::sin(2 * PI * r2))) + (n * std::sqrt(1 - r1)));
        if ((room.bump > 0 || room.lean > 0) && Dot(dir, geometric) <= 0) continue;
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
            reference.share[k][domain][facing][surface] = static_cast<float>(counts[domain][facing][surface] / rays);
          }
        }
      }
    }
  });
  return reference;
}

// --exact: what MakeReference finds at 20 texels each of the flat room's floor, the strips' floor and the flat room's side wall
// (taken evenly over the reference texels), for exact_check.py's closed polygon formula: every hit on screen without a radius
// (hidden ones too), then the pictures' E_vis (disk). No graphics card.
int Exact() {
  constexpr int EXACT_RAYS = 1 << 25;
  constexpr size_t POINTS = 20;
  for (const auto& [slope, surface] : {std::pair{0.0, 2}, std::pair{0.2, 2}, std::pair{0.0, 1}}) {
    Geometry room = {.name = "room x5", .size = 5, .radius = 20, .slope = slope};
    const Scene scene = Build(room);
    Prepared prepared;
    prepared.cpu_normal.resize(size_t{TRACE_WIDTH} * TRACE_HEIGHT);
    Reference all = ReferenceTexels(scene);
    std::vector<size_t> own;
    for (size_t k = 0; k < all.texels.size(); ++k) {
      if (all.surface[k] == surface) own.push_back(all.texels[k]);
    }
    std::vector<size_t> only;
    for (size_t i = 0; i < POINTS; ++i) only.push_back(own[((2 * i) + 1) * own.size() / (2 * POINTS)]);
    const auto place = [&](size_t texel) {
      const UINT x = static_cast<UINT>(texel % TRACE_WIDTH) * SCALE;
      const UINT y = static_cast<UINT>(texel / TRACE_WIDTH) * SCALE;
      return Position(x, y, scene.depth[(size_t{y} * WIDTH) + x]);
    };
    for (const size_t texel : only) prepared.cpu_normal[texel] = SurfaceNormal(room, surface, place(texel));
    const Reference disk = MakeReference(room, scene, prepared, 11, REFERENCE_STRIDE, EXACT_RAYS, {0, TRACE_WIDTH}, &only);
    room.radius = 1e9;
    const Reference open = MakeReference(room, scene, prepared, 12, REFERENCE_STRIDE, EXACT_RAYS, {0, TRACE_WIDTH}, &only);
    for (size_t k = 0; k < open.texels.size(); ++k) {
      const V3 p = place(open.texels[k]);
      const V3 n = prepared.cpu_normal[open.texels[k]];
      std::printf("@exact %.3f %d %zu %.9g %.9g %.9g %.9g %.9g %.9g", slope, surface, open.texels[k], p.x, p.y, p.z, n.x, n.y, n.z);
      for (const auto& share : {open.share[k][SPHERE_ALL][0], disk.share[k][DISK_VIS][0]}) std::printf(" %.7f %.7f %.7f", share[1], share[2], share[4]);
      std::printf("\n");
    }
    std::fflush(stdout);
  }
  return 0;
}

using SurfaceLights = std::array<double, SURFACES>;
// Lambert's closed formula, no ray in it: `light` that the parts of the flat room's lit surfaces on screen send to `p` on `own`, over the
// hemisphere of `n` (no radius: OPEN_VIS; nothing hides anything in there). Each part's polygon cut at the horizon of `n`, then the
// integral along its outline.
double RoomFormula(const Geometry& room, V3 p, V3 n, int own, const SurfaceLights& light) {
  const double side = -room.size;
  const double floor = -1.2 * room.size;
  const double back = 6 * room.size;
  const double wall_from = room.size / A;  // where the screen's left and lower edges meet the wall and the floor
  const double floor_from = -floor / B;
  const std::array<std::vector<V3>, SURFACES> polygons = {
      std::vector<V3>{},
      {{side, -wall_from * B, wall_from}, {side, floor, floor_from}, {side, floor, back}, {side, back * B, back}, {side, wall_from * B, wall_from}},
      {{side, floor, floor_from}, {floor_from * A, floor, floor_from}, {back * A, floor, back}, {side, floor, back}},
      {},
      {{side, floor, back}, {back * A, floor, back}, {back * A, back * B, back}, {side, back * B, back}}};
  double sum = 0;
  for (int surface = 1; surface < SURFACES; ++surface) {
    if (surface == own) continue;
    const std::vector<V3>& polygon = polygons[surface];
    std::vector<V3> above;
    for (size_t i = 0; i < polygon.size(); ++i) {
      const V3 from = polygon[i] - p;
      const V3 to = polygon[(i + 1) % polygon.size()] - p;
      const double from_height = Dot(from, n);
      const double to_height = Dot(to, n);
      if (from_height >= 0) above.push_back(from);
      if ((from_height > 0) != (to_height > 0) && from_height != to_height) above.push_back(from + ((to - from) * (from_height / (from_height - to_height))));
    }
    V3 outline = {};
    for (size_t i = 0; i < above.size(); ++i) {
      const V3 across = Cross(above[i], above[(i + 1) % above.size()]);
      const double size = Length(across);
      if (size > 1e-14) outline = outline + (across * (std::atan2(size, Dot(above[i], above[(i + 1) % above.size()])) / size));
    }
    sum += light[surface] * std::abs(Dot(outline, n)) / (2 * PI);
  }
  return sum;
}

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
                     "LB.radius * BouncePixelsPerMetre(abs(center.position.z)) / LB.scale"};  // T:69, no cap, at the view depth (Alg. 1 l. 5)
const Mutation P = {"light_bounce_trace.hlsli", "if (!(delta_length > 1e-4f) || delta_length > LB.radius) continue;",
                    "if (!(delta_length > 1e-4f)) continue;"};  // T:137, no 3D cut (the paper's reach)
// The step count that grows with the reach on screen (R-2516). The paper raises the sample count with the radius to keep the
// sampling density (sec. 4.1, no formula). Under the t^2 spacing the density at a distance on screen is N / (2 sqrt(distance
// x reach)), so N grows with the reach's root; [OURS] the density kept: today's count at today's cap; at most the setting's largest.
const Mutation DENSITY = {"light_bounce_trace.hlsli", "max((uint)LB.steps, 1u)",
                          "clamp((uint)ceil(LB.steps * sqrt(max(1.f, radius_texels / (0.25f * viewport.y)))), 1u, 256u)"};
// Back-Face Rejection as the screen reach has it (R-2802): NVIDIA's question once a sample in place of the snapshot's sector by sector.
const Mutation FACES_ONCE = {"light_bounce_trace.hlsli",
                             "          // Back-face rejection: only the sectors from which the sample's front side faces this texel.\n"
                             "          [branch]\n"
                             "          if (fresh != 0u && LB.backface > 0.f) {",
                             "          if (LB.backface > 0.f && !(dot(front, normal) > 0.f && dot(-front, source.normal) > 0.01f)) fresh = 0u;\n"
                             "          if (false) {"};
// In the shipped shaders, NVIDIA's own text in place of theirs, and the faults Conforms must catch: the question's sign turned, the
// tangent from the side that misses more.
const std::string SHIPPED_QUESTION = "if (LB.backface > 0.f && !(dot(front, normal) > 0.f && dot(-front, source.normal) > 0.01f)) fresh = 0u;";
const std::vector<Mutation> NVIDIA_QUESTION = {
    {"light_bounce_trace.hlsli", "#include \"./light_bounce.h\"\n", "#include \"./light_bounce.h\"\n#include \"../../../test/nvidia_backface.hlsli\"\n"},
    {"light_bounce_trace.hlsli", SHIPPED_QUESTION,
     "float3 irradiance;\n"
     "          float weight;\n"
     "          float visibility_weight;\n"
     "          iiValueFromPositionsAndNormalsAndLambertian(sample_texel, center.position, normal, source.position, source.normal, 1.f, irradiance, weight, visibility_weight);\n"
     "          if (LB.backface > 0.f && weight == 0.f) fresh = 0u;"}};
// The shipped samples as points again, as the snapshot's forms have them; and their patches without the test where the surface ends.
const std::vector<Mutation> SAMPLE_POINTS = {
    {"light_bounce_trace.hlsli", "const float3 place = goes_on ? (ray * place_depth) : source.position;", "const float3 place = source.position;"},
    {"light_bounce_trace.hlsli", "const float3 end_front = normalize(to_end);", "const float3 end_front = front;"}};
const std::vector<Mutation> TORN_PATCHES = {{"light_bounce_trace.hlsli", " && abs(next_ratio - 1.f) * length(next) <= thickness", ""}};
const std::vector<Mutation> TURNED_QUESTION = {{"light_bounce_trace.hlsli", "dot(-front, source.normal) > 0.01f", "dot(front, source.normal) > 0.01f"}};
const std::vector<Mutation> NVIDIA_PLANES = {{"light_bounce_planes.hlsli", "#include \"./depth_normal.hlsli\"", "#include \"../../../test/nvidia_viewnormal.hlsli\""}};
const std::vector<Mutation> WORSE_SIDE = {{"depth_normal.hlsli", "(plus <= minus) ? after : before", "(plus <= minus) ? before : after"}};
// Directions 2 whatever the settings ask.
const Mutation TWO_DIRECTIONS = {"light_bounce_trace.hlsli", "max((uint)LB.slices, 1u)", "2u"};
// The slice ends once both sides are off the view (a straight line leaves it once): no sample is lost.
const Mutation ENDS = {"light_bounce_trace.hlsli", "const uint level = BitmaskSampleLevel(length(offset), max(prepared_levels, 1u) - 1u);",
                       "if ((any(v0.xy - offset < 0.f) || any(v0.xy - offset >= viewport)) && (any(v0.xy + offset < 0.f) || any(v0.xy + offset >= viewport))) break;\n"
                       "        const uint level = BitmaskSampleLevel(length(offset), max(prepared_levels, 1u) - 1u);"};
// Every sample from level 0: no level's texel stands for its neighbours (--light's reference).
const Mutation FULL_DETAIL = {"light_bounce_trace.hlsli", "const uint level = BitmaskSampleLevel(length(offset), max(prepared_levels, 1u) - 1u);",
                              "const uint level = 0u;"};
const Mutation R5 = {"light_bounce_trace.hlsli", "const float thickness = LB.thickness * (1.f + 0.02f * distance);",
                     "const float thickness = (LB.radius / 5.f) * (1.f + 0.02f * distance);"};  // T:76, SSRT3's ratio
const Mutation R12 = {"light_bounce_trace.hlsli", "const float thickness = LB.thickness * (1.f + 0.02f * distance);",
                      "const float thickness = (LB.radius / 12.f) * (1.f + 0.02f * distance);"};  // three.js's ratio
// T:165: the reference code's receiver-cosine gate (SSRTCS.compute:278-280): no light from a sample at or below the
// receiver's plane, its sectors still occluding (:269 sets the mask first; T:177 here).
const Mutation GATE = {"light_bounce_trace.hlsli", "if (fresh != 0u) {", "if (fresh != 0u && dot(normal, front) > 0.001f) {"};
// O1x [OURS-part]: every sample at its exact place on the slice's line, its depth from the four level-0 texels around
// it where they lie on one plane (B:42-54 BitmaskPlaneDepth); else the nearest texel at its level, as today.
const Mutation EXACT = {"light_bounce_trace.hlsli", "BounceGeometry source = LoadGeometry(sample_texel, level, prepared_size);",
                        "BounceGeometry level_source = LoadGeometry(sample_texel, level, prepared_size);\n"  // `const` in the snapshot, not in today's
                        "          BounceGeometry source = level_source;\n"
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
// S, the own coverage rule [OURS] (d_r1959 sec. 4.2, 4.4; rev 2.1): a sample is the piece of its tangent plane across its
// stretch of the slice's line, its body at least as thick as that stretch is wide. Test-only.
// F4, in the prepare: the depth buffer's own plane at the texel, NVIDIA's view normals from depth (nvpro-samples vk_animated_clusters,
// hbao_viewnormal.comp.glsl:39-45, 53-74, 90-93), a copy of light_bounce_planes.hlsli's (R-2784; the design's sec. 4.4 took only a side
// within 5 % of its step, else the direction to the camera). Into geometry .y; today's normal into a third target.
const Mutation F4_NORMAL = {
    "light_bounce_prepare.hlsli", "void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0, out uint2 o1 : SV_Target1) {",
    "float3 NvidiaTangent(int2 texel, int2 axis, float depth, float3 position) {\n"
    "  const int2 last = int2(BounceViewportSize()) - 1;\n"
    "  const float4 taps = float4(BounceDepth(max(texel - 2 * axis, 0)), BounceDepth(max(texel - axis, 0)),\n"
    "                             BounceDepth(min(texel + axis, last)), BounceDepth(min(texel + 2 * axis, last)));\n"
    "  const bool minus_1 = all(texel - axis >= 0) && taps.y != 1.f;\n"
    "  const bool minus_2 = all(texel - 2 * axis >= 0) && taps.x != 1.f;\n"
    "  const bool plus_1 = all(texel + axis <= last) && taps.z != 1.f;\n"
    "  const bool plus_2 = all(texel + 2 * axis <= last) && taps.w != 1.f;\n"
    "  const float minus = (minus_1 && minus_2) ? abs((taps.y - taps.x) + (taps.y - depth)) : 1.0e30f;\n"
    "  const float plus = (plus_1 && plus_2) ? abs((taps.z - taps.w) + (taps.z - depth)) : 1.0e30f;\n"
    "  const float3 before = position - BounceViewPositionAt(texel - axis, taps.y);\n"
    "  const float3 after = BounceViewPositionAt(texel + axis, taps.z) - position;\n"
    "  if (plus >= 1.0e30f && minus >= 1.0e30f) return plus_1 ? after : (minus_1 ? before : float3(axis, 0.f));\n"
    "  return (plus <= minus) ? after : before;\n"
    "}\n"
    "\n"
    "float3 NvidiaPlaneNormal(int2 texel, float depth, float3 position) {\n"
    "  const float3 normal = normalize(cross(NvidiaTangent(texel, int2(1, 0), depth, position), NvidiaTangent(texel, int2(0, 1), depth, position)));\n"
    "  return (dot(normal, position) > 0.f) ? -normal : normal;\n"
    "}\n"
    "\n"
    "void main(float4 v0 : SV_Position0, out float4 o0 : SV_Target0, out uint2 o1 : SV_Target1, out uint o2 : SV_Target2) {"};
const Mutation F4_STORE = {"light_bounce_prepare.hlsli", "  o1 = uint2(asuint(depth), encoded.x | (encoded.y << 16));",
                           "  o2 = encoded.x | (encoded.y << 16);\n"
                           "  const float3 plane = NvidiaPlaneNormal(texel, depth, position);\n"
                           "  float2 folded = plane.xy / (abs(plane.x) + abs(plane.y) + abs(plane.z));\n"
                           "  if (plane.z < 0.f) folded = (1.f - abs(folded.yx)) * ((folded >= 0.f) ? 1.f : -1.f);\n"
                           "  precise const uint2 stored = uint2(round(saturate(folded * 0.5f + 0.5f) * 65535.f));\n"
                           "  o1 = uint2(asuint(depth), stored.x | (stored.y << 16));"};
// The receiver keeps its G-buffer normal for its hemisphere; its own plane (F4's) culls.
const Mutation S_RECEIVER_VIEW = {"light_bounce_trace.hlsli", "Texture2D<float4> t_prepared_light : register(t46);",
                                  "Texture2D<float4> t_prepared_light : register(t46);\n"
                                  "Texture2D<uint> t_receiver_normal : register(t48);\n"
                                  "\n"
                                  "float3 ReceiverNormal(int2 texel) {\n"
                                  "  const uint packed = t_receiver_normal.Load(int3(texel, 0));\n"
                                  "  const float2 octahedron = float2(packed & 0xFFFFu, packed >> 16) / 65535.f * 2.f - 1.f;\n"
                                  "  float3 normal = float3(octahedron, 1.f - abs(octahedron.x) - abs(octahedron.y));\n"
                                  "  normal.xy += (normal.xy >= 0.f) ? -saturate(-normal.z) : saturate(-normal.z);\n"
                                  "  return normalize(normal);\n"
                                  "}"};
const Mutation S_RECEIVER = {"light_bounce_trace.hlsli", "  const BounceGeometry center = LoadGeometry(int2(v0.xy), 0u, 0u);\n",
                             "  BounceGeometry center = LoadGeometry(int2(v0.xy), 0u, 0u);\n"
                             "  const float3 center_plane = (dot(center.normal, center.position) > 0.f) ? -center.normal : center.normal;\n"
                             "  center.normal = ReceiverNormal(int2(v0.xy));\n"};
// The camera ray through a point of the trace's grid at view depth 1 (affine in its place): the texel's own and its change
// per texel along x and y (over 1024 pixels: the exact difference with less rounding).
const Mutation S_RAYS = {"light_bounce_trace.hlsli", "    const float jitter = noises.z;\n",
                         "    const float jitter = noises.z;\n"
                         "    const int2 center_pixel = int2(v0.xy) * (int)LB.scale;\n"
                         "    const float center_depth = asfloat(t_prepared_geometry.Load(int3(v0.xy, 0)).x);\n"
                         "    const float3 center_ray = center.position / center.position.z;\n"
                         "    const float3 ray_x =\n"
                         "        (BounceViewPositionAt(center_pixel + int2(1024, 0), center_depth) / center.position.z - center_ray) * (LB.scale / 1024.f);\n"
                         "    const float3 ray_y =\n"
                         "        (BounceViewPositionAt(center_pixel + int2(0, 1024), center_depth) / center.position.z - center_ray) * (LB.scale / 1024.f);\n"};
// `reach`: the side's reach in texels; `width`: the body's least thickness, x its stretch's width (k; 1 the design's);
// `own_place` (C4): both ends at the sample's exact place, so the slab alone. `texel` (--own C): the body at least as wide as
// the texel its sample was read from (2^level level-0 texels), whose plane stands for all of it (NVIDIA Research's patch is as
// wide as the pixel it is read from: Mara, McGuire, Nowrouzezahrai and Luebke 2013, NVR-2013-004 sec. 4.2): where a level's
// texel lies across a ridge, its plane misses the next surface by up to that width, and a shorter stretch left the gap open.
// `beside` (with `texel`; -1: --fix's): what it does beside an edge, bits: 1 the ridge (a sample below the receiver's plane whose own
// plane falls away from it covers nothing: what rises above the receiver's plane is its plane drawn on past the ridge between them, where
// the camera sees the receiver's surface), 16 a piece whose plane faces away from the receiver starts at its sample (drawn on nearer it
// passes a ridge and rises above what the camera sees there).
// 17: `--own C`'s, 0: before the dark lines beside edges were found.
int fix = 17;
Mutation Element(const char* reach, const char* width, bool own_place = false, bool texel = false, int beside = -1) {
  const bool ridge = texel && (((beside < 0) ? fix : beside) & 1) != 0;
  const bool from_sample = texel && (((beside < 0) ? fix : beside) & 16) != 0;
  const std::string stretch =
      own_place ? std::string("length(offset).xx")
                : (std::string("max(") + reach + " * places * places, float2(0.5f, 1.5f))");
  return {"light_bounce_trace.hlsli",
          "          const float3 front = delta / delta_length;\n"
          "          // Its thickness along its own camera ray (auto thickness: its occluder's).\n"
          "          float3 back;\n"
          "          [branch]\n"
          "          if (LB.auto_thickness > 0.f) {\n"
          "            back = BitmaskOccluderBack(occluder, delta, center.position, view_direction, sample_thickness);\n"
          "          } else {\n"
          "            back = normalize(delta + normalize(source.position) * thickness);\n"
          "          }\n",
          "          const float2 places = float2(step, step + 1u) / (float)steps;\n"
          "          float2 stretch = " + stretch + ";\n"
          "          const float3 ray_step = slice_info.screen_direction.x * ray_x + slice_info.screen_direction.y * ray_y;\n"
          "          const float body = max(sample_thickness, " + width
              + (texel ? " * max(stretch.y - stretch.x, (float)(1u << level))" : " * (stretch.y - stretch.x)")
              + " * length(ray_step) * abs(source.position.z));\n"
              + std::string(from_sample ? "          if (dot(source.normal, delta) > 0.f) stretch.x = clamp(length(offset), stretch.x, stretch.y);\n" : "") +
          "          const float plane = dot(source.normal, source.position);\n"
          "          float3 front = 0.f;\n"
          "          float3 back = 0.f;\n"
          "          float front_cosine = -2.f;\n"
          "          float back_cosine = 2.f;\n"
          "          float height = -1.f;\n"
              + std::string(ridge ? "          float2 heights = 0.f;\n" : "") +
          "          [unroll]\n"
          "          for (int end = 0; end < 2; ++end) {\n"
          "            const float3 ray = center_ray + (side * ((end == 0) ? stretch.x : stretch.y)) * ray_step;\n"
          "            const float depth_ratio = plane / (dot(source.normal, ray) * source.position.z);\n"
          "            const float3 place = ray * (source.position.z * ((depth_ratio > 0.f) ? clamp(depth_ratio, 0.5f, 2.f) : 1.f));\n"
          "            const float3 to_end = place - center.position;\n"
          "            const float3 end_front = normalize(to_end);\n"
              + std::string(ridge ? "            heights[end] = dot(to_end, center_plane);\n" : "") +
          "            float3 end_back;\n"
          "            [branch]\n"
          "            if (LB.auto_thickness > 0.f) {\n"
          "              end_back = BitmaskOccluderBack(occluder, to_end, center.position, view_direction, body);\n"
          "            } else {\n"
          "              end_back = normalize(to_end + normalize(place) * body);\n"
          "            }\n"
          "            const float2 cosines = float2(dot(end_front, view_direction), dot(end_back, view_direction));\n"
          "            [flatten]\n"
          "            if (cosines.x > front_cosine) { front_cosine = cosines.x; front = end_front; }\n"
          "            [flatten]\n"
          "            if (cosines.y > front_cosine) { front_cosine = cosines.y; front = end_back; }\n"
          "            [flatten]\n"
          "            if (cosines.x < back_cosine) { back_cosine = cosines.x; back = end_front; }\n"
          "            [flatten]\n"
          "            if (cosines.y < back_cosine) { back_cosine = cosines.y; back = end_back; }\n"
          "            height = max(height, dot(end_front, center_plane));\n"
          "          }\n"
          "          // No point above the receiver's geometric plane (0.001: the reference code's own floor for a sample at\n"
          "          // the receiver's plane, SSRTCS.compute:280): it covers nothing.\n"
          "          if (!(height > 0.001f)) continue;\n"
              + std::string(ridge ? "          if (dot(delta, center_plane) <= 0.f && heights.x > heights.y) continue;\n" : "")};
}
// LightForm::PICKED: the prepare's light the pixel's whose depth and normal the texel holds, a level's its picked texel's.
const Mutation PICKED_PIXEL = {"light_bounce_prepare.hlsli", "      light += pixel_light;\n", "      if (x == 0 && y == 0) light = pixel_light * (scale * scale);\n"};
const Mutation PICKED_TEXEL = {"light_bounce_levels.ps_5_0.hlsl",
                               "  o0 = 0.25f * (t_light_above.Load(int3(min(corner, last), 0))\n"
                               "                + t_light_above.Load(int3(min(corner + uint2(1u, 0u), last), 0))\n"
                               "                + t_light_above.Load(int3(min(corner + uint2(0u, 1u), last), 0))\n"
                               "                + t_light_above.Load(int3(min(corner + 1u, last), 0)));\n",
                               "  o0 = t_light_above.Load(int3(min(corner + uint2(texel.y & 1u, texel.x & 1u), last), 0));\n"};
constexpr const char* DISK_REACH = "radius_texels";
constexpr const char* SPHERE_REACH = "side_reach[(side + 1) / 2]";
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
  Inputs inputs = Inputs::TODAY;
  LightForm light = LightForm::MEAN;
  ComPtr<ID3D11PixelShader> shader;
};

// S's mutations: the reach's (F1 always), the receiver's normal, the rays and the element.
std::vector<Mutation> OwnForm(const std::vector<Mutation>& reach, const Mutation& element) {
  std::vector<Mutation> mutations = reach;
  mutations.insert(mutations.end(), {S_RECEIVER_VIEW, S_RECEIVER, S_RAYS, element});
  return mutations;
}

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

// --ssrt3 <SSRTCS.compute> <what it includes>: SSRT3's own shader (Therrien, Levesque and Gilet 2023's code), as it is, as one more
// arm at full resolution; and the light over a surface that is only known as a depth buffer, found by rays alone (SurfaceLight).
struct View {
  double tan_x = 0;  // of half the field of view
  double tan_y = 0;
  std::vector<float> inverse_z;                // a pixel's 1 / z (0: nothing there)
  std::vector<std::array<float, 3>> normal;    // view space: x right, y up, z forward
  std::vector<std::array<float, 3>> light;
};

View RoomView(const Scene& scene) {
  View view = {.tan_x = A, .tan_y = B, .inverse_z = scene.depth};
  for (size_t i = 0; i < scene.depth.size(); ++i) {
    view.normal.push_back({(scene.normal[i][0] * 2) - 1, (scene.normal[i][1] * 2) - 1, (scene.normal[i][2] * 2) - 1});
    view.light.push_back(NORMAL_LIGHTS[scene.surface[i]]);
  }
  return view;
}

// The light at `texels` by `rays` cosine-weighted rays each around the G-buffer's normal over the surface through every pixel of a
// depth buffer (a compute shader, 32 rays a texel in one dispatch): on screen a plane's 1 / z is affine and a ray a straight line
// with an affine 1 / z, so a ray is followed pixel cell by pixel cell, each cell two triangles, to its first crossing. A cell is open
// where an edge of it leaves both neighbours' line (by more than half the larger of their steps, and more than 2 cm): what lies behind
// a thing's edge is not known. [0] every hit gives its pixel's light, [1] only hits from the side the camera sees; both within
// `radius` metres on screen (the published reach).
constexpr char SURFACE_SOURCE[] = R"(
cbuffer settings : register(b0) {
  float2 tan_half;
  float radius;
  uint ray_first;
  uint ray_count;
  uint ray_total;
  uint seed;
}
static const int2 SIZE = int2(3840, 2160);
static const int SCALE = 4;
Texture2D<float> inverse_z : register(t0);
Texture2D<float4> view_normal : register(t1);
Texture2D<float4> view_light : register(t2);
Texture2D<float4> cells : register(t3);       // a cell's corners (0 0, 1 0, 0 1, 1 1); x below 0: open
StructuredBuffer<uint> texels : register(t4);  // y x 960 + x
RWTexture2D<float4> cells_out : register(u0);
RWStructuredBuffer<float4> found : register(u1);  // two a texel

float At(int2 at) { return (any(at < 0) || any(at >= SIZE)) ? 0.f : inverse_z.Load(int3(at, 0)); }

bool Joined(int2 at, int2 axis) {
  const float4 w = float4(At(at - axis), At(at), At(at + axis), At(at + 2 * axis));
  if (w.y == 0.f || w.z == 0.f) return false;
  if (abs(1.f / w.y - 1.f / w.z) <= 0.02f) return true;
  const float middle = w.z - w.y;
  const float before = (w.x > 0.f) ? w.y - w.x : w.w - w.z;
  const float after = (w.w > 0.f) ? w.w - w.z : before;
  const float slack = 0.5f * max(abs(before), abs(after));
  return middle >= min(before, after) - slack && middle <= max(before, after) + slack;
}

[numthreads(8, 8, 1)]
void make_cells(uint3 id : SV_DispatchThreadID) {
  const int2 at = int2(id.xy);
  float4 cell = float4(At(at), At(at + int2(1, 0)), At(at + int2(0, 1)), At(at + 1));
  if (any(at + 1 >= SIZE) || !(Joined(at, int2(1, 0)) && Joined(at + int2(0, 1), int2(1, 0)) && Joined(at, int2(0, 1)) && Joined(at + int2(1, 0), int2(0, 1)))) cell.x = -1.f;
  cells_out[id.xy] = cell;
}

float3 PositionAt(int2 at) { return float3(tan_half * float2((at.x + 0.5f) / SIZE.x * 2.f - 1.f, 1.f - (at.y + 0.5f) / SIZE.y * 2.f), 1.f) / inverse_z.Load(int3(at, 0)); }

uint Hash(uint x) {  // Chris Wellons' lowbias32
  x = (x ^ (x >> 16)) * 0x7feb352du;
  x = (x ^ (x >> 15)) * 0x846ca68bu;
  return x ^ (x >> 16);
}

// Along an axis the step to the neighbour nearer in 1 / z.
float3 Side(int2 at, int2 axis, float3 p) {
  const float here = At(at);
  const float less = At(at - axis);
  const float more = At(at + axis);
  if (less == 0.f && more == 0.f) return 0.f;
  const bool take_less = more == 0.f || (less != 0.f && abs(less - here) < abs(more - here));
  return take_less ? p - PositionAt(at - axis) : PositionAt(at + axis) - p;
}

[numthreads(64, 1, 1)]
void trace_rays(uint3 id : SV_DispatchThreadID) {
  uint count, stride;
  texels.GetDimensions(count, stride);
  if (id.x >= count) return;
  const uint texel = texels[id.x];
  const int2 at = int2(texel % 960u, texel / 960u) * SCALE;
  if (At(at) == 0.f) return;
  const float3 p = PositionAt(at);
  const float distance = length(p);
  float3 n = normalize(view_normal.Load(int3(at, 0)).xyz);
  // The surface's own normal.
  const float3 crossed = cross(Side(at, int2(1, 0), p), Side(at, int2(0, 1), p));
  float3 g = (dot(crossed, crossed) > 0.f) ? normalize(crossed) : n;
  g = (dot(g, p) > 0.f) ? -g : g;
  // The hemisphere on the surface's own side: a leaf's or a banner's back may hold its front's normal. Not the camera's side: a normal
  // map on a surface seen at a flat angle leans past it, and turned round there every ray starts into the surface (R-1959, 12-22).
  n = (dot(n, g) < 0.f) ? -n : n;
  const float3 t = normalize(cross((abs(n.x) < 0.9f) ? float3(1.f, 0.f, 0.f) : float3(0.f, 1.f, 0.f), n));
  const float3 b = cross(n, t);
  const float3 origin = p + g * (1e-4f * distance);
  const float2 scale = SIZE / (2.f * tan_half) * float2(1.f, -1.f);
  const float reach = radius * 0.5f * SIZE.y / tan_half.y / p.z;
  const float2 from = float2(at) + (origin.xy / origin.z - p.xy / p.z) * scale;
  const float from_w = 1.f / origin.z;
  const uint hash = Hash(texel + seed * 0x9E3779B9u);
  float4 all = 0.f;
  float4 camera_side = 0.f;
  [loop]
  for (uint ray = ray_first; ray < ray_first + ray_count; ++ray) {
    // The R2 sequence (Roberts 2018), turned per texel.
    const float r1 = ((ray + 1u) * 3242174889u + hash) / 4294967296.f;
    const float r2 = ((ray + 1u) * 2447445414u + Hash(hash)) / 4294967296.f;
    float sine, cosine;
    sincos(6.28318530718f * r2, sine, cosine);
    const float3 d = normalize(sqrt(r1) * (cosine * t + sine * b) + sqrt(max(0.f, 1.f - r1)) * n);
    if (dot(d, g) <= 0.f) continue;
    float2 way = (d.xy * origin.z - origin.xy * d.z) * scale;
    const float len = length(way);
    if (!(len > 1e-9f)) continue;
    way /= len;
    const float slope = -d.z / len;  // of 1 / z a pixel
    const float end = min((d.z > 0.f) ? from_w * len / d.z : 1e30f, reach + 2.f * SCALE);
    int2 cell = int2(floor(from));
    const int2 cell_step = (way > 0.f) ? 1 : -1;
    const int2 ahead = (way > 0.f) ? 1 : 0;
    const float2 each = (abs(way) > 1e-9f) ? 1.f / way : 1e30f;
    float u = 0.f;
    [loop]
    for (uint guard = 0; guard < 8192u; ++guard) {
      if (!(u < end) || any(cell < 0) || any(cell + 1 >= SIZE)) break;
      const float2 next = (abs(way) > 1e-9f) ? (float2(cell + ahead) - from) * each : 1e30f;
      const float leave = max(min(min(next.x, next.y), end), u);
      const float4 w = cells.Load(int3(cell, 0));
      if (w.x >= 0.f) {
        const float w_in = from_w + slope * u;
        const float w_out = from_w + slope * leave;
        if (max(w_in, w_out) >= min(min(w.x, w.y), min(w.z, w.w)) && min(w_in, w_out) <= max(max(w.x, w.y), max(w.z, w.w))) {
          // The ray's place in the cell where it comes in, where it crosses the diagonal and where it leaves.
          const float2 start = from - float2(cell);
          const float2 f_in = start + way * u;
          const float2 f_out = start + way * leave;
          const float apart_in = f_in.x - f_in.y;
          const float apart_out = f_out.x - f_out.y;
          const float middle = (apart_in * apart_out < 0.f) ? lerp(u, leave, apart_in / (apart_in - apart_out)) : leave;
          float cuts[3] = {u, middle, leave};
          uint hit = 0u;
          float place = 0.f;
          [unroll]
          for (int part = 0; part < 2; ++part) {
            if (hit != 0u || cuts[part + 1] <= cuts[part]) continue;
            const float2 centre = start + way * (0.5f * (cuts[part] + cuts[part + 1]));
            const float2 slopes = (centre.x >= centre.y) ? float2(w.y - w.x, w.w - w.y) : float2(w.w - w.z, w.z - w.x);
            const float2 f0 = start + way * cuts[part];
            const float2 f1 = start + way * cuts[part + 1];
            const float before = from_w + slope * cuts[part] - (w.x + dot(f0, slopes));
            const float after = from_w + slope * cuts[part + 1] - (w.x + dot(f1, slopes));
            if ((before > 0.f) == (after > 0.f)) continue;
            hit = (before > 0.f) ? 1u : 2u;  // from the camera's side, from behind
            place = lerp(cuts[part], cuts[part + 1], before / (before - after));
          }
          if (hit != 0u) {
            const float2 on_screen = from + way * place;
            if (length(on_screen - float2(at) - 1.5f) <= reach) {
              const float3 light = view_light.Load(int3(int2(round(on_screen)), 0)).rgb;
              all.rgb += light;
              if (hit == 1u) camera_side.rgb += light;
            }
            break;
          }
        }
      }
      u = leave;
      if (next.x <= next.y) {
        cell.x += cell_step.x;
      } else {
        cell.y += cell_step.y;
      }
    }
  }
  found[2u * id.x] += all / ray_total;
  found[2u * id.x + 1u] += camera_side / ray_total;
}
)";

// `turned`: the planted fault, the normal turned toward the camera.
std::vector<std::array<std::array<double, 3>, 2>> SurfaceLight(const View& view, const std::vector<size_t>& texels, double radius, int rays, uint32_t seed = 0, bool turned = false) {
  static std::array<ComPtr<ID3D11ComputeShader>, 3> shaders;
  if (!shaders[0]) {
    for (const auto& [index, entry] : {std::pair{0, "make_cells"}, std::pair{1, "trace_rays"}, std::pair{2, "trace_rays"}}) {
      std::string source = SURFACE_SOURCE;
      if (index == 2) {
        constexpr const char* OWN_SIDE = "n = (dot(n, g) < 0.f) ? -n : n;";
        const size_t at = source.find(OWN_SIDE);
        if (at == std::string::npos) std::exit(4);
        source.replace(at, std::strlen(OWN_SIDE), "n = (dot(n, p) > 0.f) ? -n : n;");
      }
      ComPtr<ID3DBlob> blob;
      ComPtr<ID3DBlob> errors;
      if (FAILED(D3DCompile(source.data(), source.size(), entry, nullptr, nullptr, entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors))
          || FAILED(device->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &shaders[index]))) {
        std::printf("%s not compiled: %s\n", entry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
        std::exit(4);
      }
    }
  }
  const auto four = [](const std::vector<std::array<float, 3>>& from) {
    std::vector<std::array<float, 4>> to(from.size());
    for (size_t i = 0; i < from.size(); ++i) to[i] = {from[i][0], from[i][1], from[i][2], 0.f};
    return to;
  };
  const Texture inverse_z = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, view.inverse_z.data());
  const Texture normal = Make(WIDTH, HEIGHT, RGBA32, 1, four(view.normal).data());
  const Texture light = Make(WIDTH, HEIGHT, RGBA32, 1, four(view.light).data());
  ComPtr<ID3D11Texture2D> cells;
  ComPtr<ID3D11UnorderedAccessView> cells_target;
  ComPtr<ID3D11ShaderResourceView> cells_view;
  const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, RGBA32, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE, 0, 0};
  device->CreateTexture2D(&desc, nullptr, &cells);
  device->CreateUnorderedAccessView(cells.Get(), nullptr, &cells_target);
  device->CreateShaderResourceView(cells.Get(), nullptr, &cells_view);
  const std::vector<uint32_t> list(texels.begin(), texels.end());
  const auto buffer = [](UINT bytes, UINT stride, UINT bind, D3D11_USAGE usage, UINT read, const void* data) {
    const D3D11_BUFFER_DESC buffer_desc = {bytes, usage, bind, read, (bind != 0) ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0u, stride};
    const D3D11_SUBRESOURCE_DATA init = {data, 0, 0};
    ComPtr<ID3D11Buffer> made;
    if (FAILED(device->CreateBuffer(&buffer_desc, (data != nullptr) ? &init : nullptr, &made))) std::exit(4);
    return made;
  };
  const auto list_buffer = buffer(static_cast<UINT>(list.size() * 4), 4, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_DEFAULT, 0, list.data());
  const UINT found_bytes = static_cast<UINT>(list.size() * 32);
  const auto found_buffer = buffer(found_bytes, 16, D3D11_BIND_UNORDERED_ACCESS, D3D11_USAGE_DEFAULT, 0, nullptr);
  const auto staging = buffer(found_bytes, 16, 0, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ, nullptr);
  ComPtr<ID3D11ShaderResourceView> list_view;
  ComPtr<ID3D11UnorderedAccessView> found_target;
  device->CreateShaderResourceView(list_buffer.Get(), nullptr, &list_view);
  device->CreateUnorderedAccessView(found_buffer.Get(), nullptr, &found_target);
  constexpr float ZERO[4] = {};
  context->ClearUnorderedAccessViewFloat(cells_target.Get(), ZERO);
  constexpr UINT ZERO_WORDS[4] = {};
  context->ClearUnorderedAccessViewUint(found_target.Get(), ZERO_WORDS);
  ComPtr<ID3D11Query> done;
  const D3D11_QUERY_DESC event = {.Query = D3D11_QUERY_EVENT};
  device->CreateQuery(&event, &done);
  struct {
    float tan_x, tan_y, radius;
    UINT ray_first, ray_count, ray_total, seed;
  } settings = {static_cast<float>(view.tan_x), static_cast<float>(view.tan_y), static_cast<float>(radius), 0, std::clamp((1u << 22) / static_cast<UINT>(texels.size()), 1u, 32u), static_cast<UINT>(rays), seed};
  SetConstants(2, &settings, sizeof(settings));
  context->CSSetConstantBuffers(0, 1, constant_buffers[2].GetAddressOf());
  ID3D11ShaderResourceView* views[] = {inverse_z.srv.Get(), normal.srv.Get(), light.srv.Get(), nullptr, list_view.Get()};
  context->CSSetShaderResources(0, 5, views);
  ID3D11UnorderedAccessView* targets[] = {cells_target.Get(), nullptr};
  context->CSSetUnorderedAccessViews(0, 2, targets, nullptr);
  context->CSSetShader(shaders[0].Get(), nullptr, 0);
  context->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
  targets[0] = nullptr, targets[1] = found_target.Get();
  context->CSSetUnorderedAccessViews(0, 2, targets, nullptr);
  context->CSSetShaderResources(3, 1, cells_view.GetAddressOf());
  context->CSSetShader(shaders[turned ? 2 : 1].Get(), nullptr, 0);
  for (; settings.ray_first < settings.ray_total; settings.ray_first += settings.ray_count) {
    SetConstants(2, &settings, sizeof(settings));
    context->Dispatch(static_cast<UINT>((list.size() + 63) / 64), 1, 1);
    context->End(done.Get());
    while (context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE) Sleep(0);
  }
  targets[1] = nullptr;
  context->CSSetUnorderedAccessViews(0, 2, targets, nullptr);
  ID3D11ShaderResourceView* none[5] = {};
  context->CSSetShaderResources(0, 5, none);
  context->CopyResource(staging.Get(), found_buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) std::exit(4);
  const auto* read = static_cast<const std::array<float, 4>*>(mapped.pData);
  std::vector<std::array<std::array<double, 3>, 2>> found(texels.size());
  for (size_t k = 0; k < found.size(); ++k) {
    for (int side = 0; side < 2; ++side) {
      for (int c = 0; c < 3; ++c) found[k][side][c] = read[(2 * k) + side][c];
    }
  }
  context->Unmap(staging.Get(), 0);
  return found;
}

// --edges: thin lines, over every trace texel (0: nothing there). In 8 directions, the mean over 17 texels along the direction (a line
// stays, one direction a frame's leftover grain does not) against the same means beside it: on a dark line where one row of texels, or
// two, is darker than those on both sides by over 5 % more than the exact light's are; a bright line the other way round. Asked only
// where all of them are lit. `exact` empty: the form's own dips alone.
struct Lines {
  double dark = 0;  // shares of the texels asked
  double bright = 0;
  double deepest = 0;  // the largest dip beyond the exact light's
};

Lines FindLines(const std::vector<double>& form, const std::vector<double>& exact) {
  constexpr int WIDE = static_cast<int>(TRACE_WIDTH);
  constexpr int HIGH = static_cast<int>(TRACE_HEIGHT);
  constexpr int ALONG = 8;
  const std::vector<double>& lit = exact.empty() ? form : exact;
  const double floor = 0.05 * std::accumulate(lit.begin(), lit.end(), 0.0) / static_cast<double>(std::max<ptrdiff_t>(std::count_if(lit.begin(), lit.end(), [](double v) { return v > 0; }), 1));
  std::array<Lines, THREADS> parts = {};
  std::array<size_t, THREADS> asked = {};
  Parallel(0, 1, [&](UINT first, UINT step) {
    Lines& lines = parts[first];
    for (int y = static_cast<int>(first); y < HIGH; y += static_cast<int>(step)) {
      for (int x = 0; x < WIDE; ++x) {
        double dip = -1;
        double rise = -1;
        bool any = false;
        for (int direction = 0; direction < 8; ++direction) {
          const double angle = direction * PI / 8;
          const double c = std::cos(angle);
          const double s = std::sin(angle);
          // The means of the five rows beside each other, k = -2 to 2 across the direction.
          std::array<double, 5> of_form = {};
          std::array<double, 5> of_exact = {};
          bool whole = true;
          for (int k = -2; k <= 2 && whole; ++k) {
            for (int along = -ALONG; along <= ALONG && whole; ++along) {
              const int at_x = x + static_cast<int>(std::lround((along * c) - (k * s)));
              const int at_y = y + static_cast<int>(std::lround((along * s) + (k * c)));
              whole = at_x >= 0 && at_y >= 0 && at_x < WIDE && at_y < HIGH;
              if (!whole) break;
              const size_t i = (static_cast<size_t>(at_y) * WIDE) + static_cast<size_t>(at_x);
              whole = lit[i] > floor;
              of_form[static_cast<size_t>(k + 2)] += form[i];
              of_exact[static_cast<size_t>(k + 2)] += exact.empty() ? 1.0 : exact[i];
            }
          }
          if (!whole) continue;
          any = true;
          for (const auto& [from, to] : {std::pair{2, 2}, std::pair{1, 2}, std::pair{2, 3}}) {
            const auto below = [&](const std::array<double, 5>& v) { return 1 - (std::max(v[from], v[to]) / std::max(std::min(v[from - 1], v[to + 1]), 1e-9)); };
            const auto above = [&](const std::array<double, 5>& v) { return 1 - (std::max(v[from - 1], v[to + 1]) / std::max(std::min(v[from], v[to]), 1e-9)); };
            dip = std::max(dip, below(of_form) - std::max(below(of_exact), 0.0));
            rise = std::max(rise, above(of_form) - std::max(above(of_exact), 0.0));
          }
        }
        if (!any) continue;
        ++asked[first];
        lines.dark += (dip > 0.05) ? 1 : 0;
        lines.bright += (rise > 0.05) ? 1 : 0;
        lines.deepest = std::max(lines.deepest, dip);
      }
    }
  });
  Lines lines;
  const double count = static_cast<double>(std::max<size_t>(std::accumulate(asked.begin(), asked.end(), size_t{0}), 1));
  for (const Lines& part : parts) {
    lines.dark += part.dark / count;
    lines.bright += part.bright / count;
    lines.deepest = std::max(lines.deepest, part.deepest);
  }
  return lines;
}

std::vector<size_t> EveryTexel() {
  std::vector<size_t> every(size_t{TRACE_WIDTH} * TRACE_HEIGHT);
  std::iota(every.begin(), every.end(), size_t{0});
  return every;
}

// SSRT3's compute shader with its settings by name, and one view's pictures for it.
class Ssrt3 {
 public:
  bool Load(const std::string& shader, const std::string& stand_in) {
    class Standing final : public ID3DInclude {
     public:
      explicit Standing(std::vector<char> text) : text_(std::move(text)) {}
      HRESULT __stdcall Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR /*name*/, LPCVOID /*parent*/, LPCVOID* data, UINT* bytes) override {
        *data = given_ ? " " : text_.data();  // the first of its includes brings all
        *bytes = given_ ? 1 : static_cast<UINT>(text_.size());
        given_ = true;
        return S_OK;
      }
      HRESULT __stdcall Close(LPCVOID /*data*/) override { return S_OK; }

     private:
      std::vector<char> text_;
      bool given_ = false;
    };
    const auto text = ReadFile(shader);
    Standing includes(ReadFile(stand_in));
    const D3D_SHADER_MACRO macros[] = {{"FALLBACK_NONE", "1"}, {"PROBE_VOLUMES_OFF", "1"}, {nullptr, nullptr}};
    ComPtr<ID3DBlob> errors;
    if (text.empty()
        || FAILED(D3DCompile(text.data(), text.size(), "SSRTCS.compute", macros, &includes, "CSMain", "cs_5_0",
                             D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &code_, &errors))) {
      std::printf("SSRT3 not compiled: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no file");
      return false;
    }
    return SUCCEEDED(D3DReflect(code_->GetBufferPointer(), code_->GetBufferSize(), IID_PPV_ARGS(&reflection_)))
           && SUCCEEDED(device->CreateComputeShader(code_->GetBufferPointer(), code_->GetBufferSize(), nullptr, &shader_));
  }

  void Show(const View& view) {
    const size_t count = size_t{WIDTH} * HEIGHT;
    std::vector<float> depth(count);
    std::vector<std::array<float, 4>> light(count);
    std::vector<std::array<float, 4>> normal(count);
    std::vector<std::array<float, 4>> pyramid(count);
    for (size_t i = 0; i < count; ++i) {
      depth[i] = (view.inverse_z[i] > 0) ? std::max(view.inverse_z[i] - 1e-5f, 2e-7f) : 0.f;  // as Unity: 1 / z less 1 / far
      light[i] = {view.light[i][0], view.light[i][1], view.light[i][2], 1.f};
      V3 n = Unit({view.normal[i][0], -view.normal[i][1], -view.normal[i][2]});
      if (n.z < -0.999) n = Unit({0.05, 0, -1});  // its spheremap has no such direction (away from the camera: nothing seen)
      normal[i] = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z), 0.f};
      const double p = std::sqrt((n.z * 8) + 8);  // SSRT.shader's GetNormalPass
      pyramid[i] = {static_cast<float>((n.x / p) + 0.5), static_cast<float>((n.y / p) + 0.5), 0.f, 0.f};
    }
    views_ = {{"_DepthPyramidTexture", Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, depth.data())},
              {"_LightPyramidTexture", Make(WIDTH, HEIGHT, RGBA32, 1, light.data())},
              {"_NormalBufferTexture", Make(WIDTH, HEIGHT, RGBA32, 1, normal.data())},
              {"_NormalPyramidTexture", Make(WIDTH, HEIGHT, RGBA32, 1, pyramid.data())}};
    tan_x_ = view.tan_x;
    tan_y_ = view.tan_y;
    if (out_.width == 0) {
      out_ = Make(WIDTH, HEIGHT, RGBA32);
      const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, RGBA32, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, 0};
      device->CreateTexture2D(&desc, nullptr, &written_);
      device->CreateUnorderedAccessView(written_.Get(), nullptr, &target_);
      sum_ = Make(WIDTH, HEIGHT, RGBA32);
      unread_ = {Make(WIDTH, HEIGHT, RGBA32), Make(WIDTH, HEIGHT, RGBA32)};
      const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
                                          .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .MaxLOD = D3D11_FLOAT32_MAX};
      device->CreateSamplerState(&sampler, &sampler_);
    }
  }

  // The mean of `count` frames at `texels` (each one's top-left pixel).
  std::vector<std::array<double, 3>> Trace(const Passes& passes, double radius, float thickness, UINT steps, UINT count, const std::vector<size_t>& texels) {
    constexpr float ZERO[4] = {};
    context->ClearRenderTargetView(sum_.rtvs[0].Get(), ZERO);
    for (UINT frame = 0; frame < count; ++frame) {
      const auto whole = [](int value) { return std::vector<float>{std::bit_cast<float>(value)}; };
      const float w = WIDTH;
      const float h = HEIGHT;
      const std::map<std::string, std::vector<float>> settings = {
          {"_ScreenSize", {w, h, 1 / w, 1 / h}}, {"_ScreenParams", {w, h, 1 + (1 / w), 1 + (1 / h)}}, {"_RTHandleScale", {1, 1, 1, 1}},
          {"_ZBufferParams", {0, 0, 1, 1e-5f}}, {"_ProjectionParams", {1, 0.1f, 1e5f, 1e-5f}},
          {"_InverseProjectionMatrix", {static_cast<float>(tan_x_), 0, 0, 0, 0, static_cast<float>(tan_y_), 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}},
          {"_CameraToWorldMatrix", {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}},
          {"_HalfProjScale", {static_cast<float>(0.5 * HEIGHT / tan_y_)}},  // its radius the metres it says on screen
          {"_TemporalDirections", {static_cast<float>(std::fmod(frame * 0.6180339887498949, 1.0))}},
          {"_TemporalOffsets", {static_cast<float>(std::fmod(frame * 0.7548776662466927, 1.0))}},
          {"_RotationCount", whole(1)}, {"_StepCount", whole(static_cast<int>(steps))}, {"_Radius", {static_cast<float>(radius)}}, {"_ExpFactor", {2.f}},
          {"_JitterSamples", whole(1)}, {"_ScreenSpaceSampling", whole(0)}, {"_MipOptimization", whole(0)}, {"_GIIntensity", {1.f}},
          {"_BackfaceLighting", {0.f}}, {"_AOIntensity", {1.f}}, {"_Thickness", {thickness}}, {"_LinearThickness", whole(0)},
          {"_FallbackPower", {1.f}}, {"_FallbackIntensity", {0.f}}, {"_FallbackSampleCount", whole(1)}};
      D3D11_SHADER_DESC desc = {};
      reflection_->GetDesc(&desc);
      std::array<ID3D11ShaderResourceView*, 16> none = {};
      context->CSSetShaderResources(0, static_cast<UINT>(none.size()), none.data());
      for (UINT i = 0; i < desc.BoundResources; ++i) {
        D3D11_SHADER_INPUT_BIND_DESC bound = {};
        reflection_->GetResourceBindingDesc(i, &bound);
        if (bound.Type == D3D_SIT_TEXTURE) {
          const auto found = views_.find(bound.Name);
          if (found == views_.end()) std::printf("SSRT3 reads %s, not given\n", bound.Name), std::exit(4);
          context->CSSetShaderResources(bound.BindPoint, 1, found->second.srv.GetAddressOf());
        } else if (bound.Type == D3D_SIT_SAMPLER) {
          context->CSSetSamplers(bound.BindPoint, 1, sampler_.GetAddressOf());
        } else if (bound.Type == D3D_SIT_UAV_RWTYPED) {
          context->CSSetUnorderedAccessViews(bound.BindPoint, 1, target_.GetAddressOf(), nullptr);
        } else if (bound.Type == D3D_SIT_CBUFFER) {
          ID3D11ShaderReflectionConstantBuffer* block = reflection_->GetConstantBufferByName(bound.Name);
          D3D11_SHADER_BUFFER_DESC layout = {};
          block->GetDesc(&layout);
          std::vector<uint8_t> bytes((layout.Size + 15) & ~15u);
          for (UINT v = 0; v < layout.Variables; ++v) {
            D3D11_SHADER_VARIABLE_DESC variable = {};
            block->GetVariableByIndex(v)->GetDesc(&variable);
            const auto setting = settings.find(variable.Name);
            if (setting == settings.end()) {
              if ((variable.uFlags & D3D_SVF_USED) != 0) std::printf("SSRT3 uses %s, not given\n", variable.Name), std::exit(4);
              continue;
            }
            std::memcpy(bytes.data() + variable.StartOffset, setting->second.data(), std::min<size_t>(variable.Size, setting->second.size() * 4));
          }
          if (!constants_) {
            const D3D11_BUFFER_DESC buffer = {static_cast<UINT>(bytes.size()), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
            device->CreateBuffer(&buffer, nullptr, &constants_);
          }
          context->UpdateSubresource(constants_.Get(), 0, nullptr, bytes.data(), 0, 0);
          context->CSSetConstantBuffers(bound.BindPoint, 1, constants_.GetAddressOf());
        }
      }
      context->CSSetShader(shader_.Get(), nullptr, 0);
      context->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
      ID3D11UnorderedAccessView* no_target = nullptr;
      context->CSSetUnorderedAccessViews(0, 1, &no_target, nullptr);
      context->CopyResource(out_.texture.Get(), written_.Get());
      ::Draw(passes.accumulate.Get(), {sum_.rtvs[0].Get(), unread_[0].rtvs[0].Get(), unread_[1].rtvs[0].Get()}, {{0, out_.srv.Get()}}, WIDTH, HEIGHT, passes.accumulate_blend.Get());
      context->Flush();
    }
    const auto sum = ReadBack(sum_);
    std::vector<std::array<double, 3>> mean;
    for (const size_t texel : texels) {
      const auto& at = sum[((texel / TRACE_WIDTH) * SCALE * WIDTH) + ((texel % TRACE_WIDTH) * SCALE)];
      mean.push_back({std::bit_cast<float>(at[0]) / static_cast<double>(count), std::bit_cast<float>(at[1]) / static_cast<double>(count),
                      std::bit_cast<float>(at[2]) / static_cast<double>(count)});
    }
    return mean;
  }

 private:
  ComPtr<ID3DBlob> code_;
  ComPtr<ID3D11ShaderReflection> reflection_;
  ComPtr<ID3D11ComputeShader> shader_;
  ComPtr<ID3D11Buffer> constants_;
  ComPtr<ID3D11SamplerState> sampler_;
  std::map<std::string, Texture> views_;
  Texture out_, sum_;
  std::array<Texture, 2> unread_;
  ComPtr<ID3D11Texture2D> written_;
  ComPtr<ID3D11UnorderedAccessView> target_;
  double tan_x_ = 0;
  double tan_y_ = 0;
};

// --motion: the forms' flicker while the camera or things move, with the game's own filter (light_bounce_resolve) and denoiser
// (light_bounce_denoise). A recorded frame (or a room) drawn as a surface through every one of its pixels (the sky left out),
// from a camera that moves; boxes the size of soldiers walk over it in one take. The measure is the harness's flicker
// (rt_harness quality_mode.hpp:61, the mean |Y(t) - Y(t-1)| over a common mean) along the surface: a bounce texel against the
// same spot a frame earlier (light_bounce_history.hlsli's own test, all four texels kept). Printed beside it: the same less each
// form's settled light (the mean of its 64 noise frames at that very camera place), which shimmers with the texels where the
// filter has already removed that. The control: A with 2 directions has A's light and less noise, A must read worse than it
// (fewer samples are no control: they find less light, so their noise is smaller too).
using Matrix = std::array<std::array<double, 4>, 4>;  // of row vectors

Matrix operator*(const Matrix& a, const Matrix& b) {
  Matrix product = {};
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      for (int k = 0; k < 4; ++k) product[i][j] += a[i][k] * b[k][j];
    }
  }
  return product;
}

Matrix Inverse(Matrix m) {
  Matrix inverse = {};
  for (int i = 0; i < 4; ++i) inverse[i][i] = 1;
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column; row < 4; ++row) {
      if (std::abs(m[row][column]) > std::abs(m[pivot][column])) pivot = row;
    }
    std::swap(m[column], m[pivot]);
    std::swap(inverse[column], inverse[pivot]);
    const double scale = 1 / m[column][column];
    for (int j = 0; j < 4; ++j) m[column][j] *= scale, inverse[column][j] *= scale;
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = m[row][column];
      for (int j = 0; j < 4; ++j) m[row][j] -= factor * m[column][j], inverse[row][j] -= factor * inverse[column][j];
    }
  }
  return inverse;
}

using Camera = std::array<float, 120>;  // camera_VS_PS: 30 registers, a matrix's registers its columns

Matrix FromRegisters(const Camera& camera, int first) {
  Matrix m = {};
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) m[i][j] = camera[((first + j) * 4) + i];
  }
  return m;
}

void ToRegisters(const Matrix& m, int first, Camera* camera) {
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) (*camera)[((first + j) * 4) + i] = static_cast<float>(m[i][j]);
  }
}

// A recorded frame (frame_planes.py's files) as a view: its positions by its own inverse projection.
View FrameView(const Camera& camera, const std::vector<char>& light, const std::vector<char>& normal, const std::vector<char>& depth) {
  const Matrix projection = FromRegisters(camera, 5);
  const Matrix unproject = Inverse(projection);
  const Matrix to_view = FromRegisters(camera, 1);
  const auto inverse_z = [&](double value) { return ((value * unproject[2][3]) + unproject[3][3]) / ((value * unproject[2][2]) + unproject[3][2]); };
  const double forward = (inverse_z(0.5) > 0) ? 1 : -1;
  View view = {.tan_x = 1 / std::abs(projection[0][0]), .tan_y = 1 / std::abs(projection[1][1])};
  const auto* values = reinterpret_cast<const float*>(depth.data());
  const auto* normals = reinterpret_cast<const std::array<float, 4>*>(normal.data());
  const auto* lights = reinterpret_cast<const uint32_t*>(light.data());
  for (size_t i = 0; i < size_t{WIDTH} * HEIGHT; ++i) {
    const bool sky = (values[i] == 1.f);
    view.inverse_z.push_back(sky ? 0.f : static_cast<float>(forward * inverse_z(values[i])));
    const V3 world = Unit({(normals[i][0] * 2.0) - 1, (normals[i][1] * 2.0) - 1, (normals[i][2] * 2.0) - 1});
    std::array<double, 3> turned = {};
    for (int j = 0; j < 3; ++j) turned[j] = (world.x * to_view[0][j]) + (world.y * to_view[1][j]) + (world.z * to_view[2][j]);
    view.normal.push_back({static_cast<float>(turned[0]), static_cast<float>(turned[1]), static_cast<float>(forward * turned[2])});
    const uint32_t packed = lights[i];
    view.light.push_back(sky ? std::array<float, 3>{} : std::array<float, 3>{SmallFloat(packed & 0x7FFu, 6), SmallFloat((packed >> 11) & 0x7FFu, 6), SmallFloat(packed >> 22, 5)});
  }
  return view;
}

// `base` moved in its own view space by `offset` metres, then turned by `turn` radians about its up axis; `moved`: a point
// of base's view space in the new one's.
Camera MoveCamera(const Camera& base, V3 offset, double turn, Matrix* moved) {
  const double c = std::cos(turn);
  const double s = std::sin(turn);
  const Matrix shift = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {-offset.x, -offset.y, -offset.z, 1}}};
  const Matrix rotate = {{{c, 0, s, 0}, {0, 1, 0, 0}, {-s, 0, c, 0}, {0, 0, 0, 1}}};
  *moved = shift * rotate;
  Camera camera = base;
  const Matrix view = FromRegisters(base, 1) * *moved;
  const Matrix projection = FromRegisters(base, 5);
  const Matrix inverse_view = Inverse(view);
  ToRegisters(view, 1, &camera);
  ToRegisters(view * projection, 9, &camera);
  ToRegisters(inverse_view, 13, &camera);
  ToRegisters(Inverse(projection), 17, &camera);
  ToRegisters(Inverse(view * projection), 21, &camera);
  for (int i = 0; i < 3; ++i) camera[i] = static_cast<float>(inverse_view[3][i]);
  return camera;
}

// The surface's and the boxes' vertices and their G-buffer (t0 light, t1 world normal x 0.5 + 0.5, t2 depth, the recorded
// frame's); normal.w 1 marks a box.
constexpr char MESH_SOURCE[] = R"(
cbuffer mesh : register(b0) {
  float4 unproject[4];  // the recorded projection's inverse, by columns
  float4 project[4];    // base view space to the new camera's clip space, by columns
  float4 up;            // the world's up in base view space
  float4 right;
  float4 forward;
  float4 boxes[64];     // a box's foot in base view space
  float4 box_light[64];
}
Texture2D<float4> base_light : register(t0);
Texture2D<float4> base_normal : register(t1);
Texture2D<float> base_depth : register(t2);
struct Point {
  float4 position : SV_Position;
  float4 normal : NORMAL;
  float3 light : LIGHT;
};
float4 Project(float3 view) {
  const float4 p = float4(view, 1.f);
  return float4(dot(p, project[0]), dot(p, project[1]), dot(p, project[2]), dot(p, project[3]));
}
Point surface(uint id : SV_VertexID) {
  uint2 size;
  base_depth.GetDimensions(size.x, size.y);
  static const uint2 CORNERS[6] = {uint2(0, 0), uint2(1, 0), uint2(0, 1), uint2(0, 1), uint2(1, 0), uint2(1, 1)};
  const uint quad = id / 6u;
  const uint2 first = uint2(quad % (size.x - 1u), quad / (size.x - 1u));
  Point o = (Point)0;
  o.position = float4(2.f, 2.f, 2.f, 1.f);
  [unroll]
  for (uint corner = 0; corner < 4; ++corner) {
    if (base_depth.Load(int3(first + uint2(corner & 1u, corner >> 1u), 0)) == 1.f) return o;
  }
  const uint2 pixel = first + CORNERS[id % 6u];
  const float2 uv = (pixel + 0.5f) / size;
  const float4 ndc = float4(uv * float2(2.f, -2.f) + float2(-1.f, 1.f), base_depth.Load(int3(pixel, 0)), 1.f);
  const float4 view = float4(dot(ndc, unproject[0]), dot(ndc, unproject[1]), dot(ndc, unproject[2]), dot(ndc, unproject[3]));
  o.position = Project(view.xyz / view.w);
  o.normal = float4(base_normal.Load(int3(pixel, 0)).xyz, 0.f);
  o.light = base_light.Load(int3(pixel, 0)).rgb;
  return o;
}
cbuffer world : register(b1) {
  float4 world_axes[3];  // right, up, forward in the world
}
Point box(uint id : SV_VertexID, uint index : SV_InstanceID) {
  static const float2 CORNERS[6] = {float2(-1, -1), float2(1, -1), float2(-1, 1), float2(-1, 1), float2(1, -1), float2(1, 1)};
  const uint face = id / 6u;
  const float sign = (face & 1u) ? 1.f : -1.f;
  const float2 across = CORNERS[id % 6u];
  float3 local = float3(sign, across);
  if (face / 2u == 1u) local = float3(across.x, sign, across.y);
  if (face / 2u == 2u) local = float3(across, sign);
  const float3 normal = float3(face / 2u == uint3(0u, 1u, 2u)) * sign;
  Point o;
  o.position = Project(boxes[index].xyz + right.xyz * (0.3f * local.x) + up.xyz * (0.9f + 0.9f * local.y) + forward.xyz * (0.2f * local.z));
  o.normal = float4((normal.x * world_axes[0].xyz + normal.y * world_axes[1].xyz + normal.z * world_axes[2].xyz) * 0.5f + 0.5f, 1.f);
  o.light = box_light[index].rgb * (0.75f + 0.25f * normal.y + 0.15f * normal.x);
  return o;
}
void gbuffer(Point i, out float4 light : SV_Target0, out float4 normal : SV_Target1, out float depth : SV_Target2) {
  light = float4(i.light, 0.f);
  normal = i.normal;
  depth = i.position.z;
}
)";

// A frame of one run against its last one (t0, t1: the light; t2, t3: the form's settled light at the two camera places):
// |change of the light less the settled one's|, |change|, the settled light, 1; summed over the frames by the blend.
constexpr char CHANGE_SOURCE[] = R"(
#include "./light_bounce.hlsli"
#include "./light_bounce_geometry.hlsli"
Texture2D<float4> t_now : register(t0);
Texture2D<float4> t_before : register(t1);
Texture2D<float4> t_settled : register(t2);
Texture2D<float4> t_settled_before : register(t3);
float Luminance(float3 light) { return dot(light, float3(0.25f, 0.5f, 0.25f)); }
float4 main(float4 v0 : SV_Position0) : SV_Target0 {
  const int2 texel = int2(v0.xy);
  if (!(t_now.Load(int3(texel, 0)).a > 0.f) || BounceLoad(gbuffer_normal, texel * (int)LB.scale).w > 0.5f) return 0.f;
  const float3 previous = BouncePrevious(LoadGeometry(texel, 0u, 0u).position);
  const float2 coordinate = (previous.xy - 0.5f) / LB.scale;
  const int2 base = int2(floor(coordinate));
  const float2 blend = coordinate - base;
  const float tolerance = (0.02999902f + 0.02f * LB.scale) * previous.z;
  float before = 0.f;
  float settled_before = 0.f;
  [unroll]
  for (int corner = 0; corner < 4; ++corner) {
    const int2 offset = int2(corner & 1, corner >> 1);
    const float4 history = t_before.Load(int3(base + offset, 0));
    if (!(abs(history.a - previous.z) < tolerance)) return 0.f;
    const float2 weights = (offset == 1) ? blend : (1.f - blend);
    before += Luminance(history.rgb) * weights.x * weights.y;
    settled_before += Luminance(t_settled_before.Load(int3(base + offset, 0)).rgb) * weights.x * weights.y;
  }
  const float now = Luminance(t_now.Load(int3(texel, 0)).rgb);
  const float settled = Luminance(t_settled.Load(int3(texel, 0)).rgb);
  return float4(abs((now - settled) - (before - settled_before)), abs(now - before), settled, 1.f);
}
)";
constexpr char MEAN_SOURCE[] = R"(
Texture2D<float4> t_sum : register(t0);
float4 main(float4 v0 : SV_Position0) : SV_Target0 { return t_sum.Load(int3(v0.xy, 0)) / 64.f; }
)";

ComPtr<ID3DBlob> CompileText(const std::string& source, const char* entry, const char* profile) {
  std::vector<int> unread;
  const std::vector<Mutation> none;
  Includes includes(shader_folder, none, &unread);
  const D3D_SHADER_MACRO macros[] = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {nullptr, nullptr}};
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), "motion", macros, &includes, entry, profile,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, &blob, &errors))) {
    std::printf("%s: %s\n", entry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    return nullptr;
  }
  return blob;
}

struct MotionArm {
  Arm arm;
  UINT directions = 1;
  bool backface = false;
};

int Motion(const Passes& passes, const std::string& name, const Camera& base, const Texture& light, const Texture& normal, const Texture& depth,
           const std::vector<float>& depths, const std::vector<std::array<float, 3>>& lights, double speed, const std::vector<MotionArm>& arms,
           const ComPtr<ID3D11PixelShader>& resolve, const ComPtr<ID3D11PixelShader>& denoise, const std::string& only_take) {
  constexpr UINT SETTLE = 32;
  constexpr UINT MEASURED = 24;
  constexpr size_t RUNS = 4;
  constexpr size_t MODES = 3;
  constexpr std::array<const char*, MODES> MODE_NAMES = {"game", "filter off", "raw"};
  constexpr size_t MEN = 40;
  constexpr size_t A_ARM = 1;  // the published form with the growing count: what B is held to
  const auto surface_code = CompileText(MESH_SOURCE, "surface", "vs_5_0");
  const auto box_code = CompileText(MESH_SOURCE, "box", "vs_5_0");
  const auto gbuffer_code = CompileText(MESH_SOURCE, "gbuffer", "ps_5_0");
  const auto change_code = CompileText(CHANGE_SOURCE, "main", "ps_5_0");
  const auto mean_code = CompileText(MEAN_SOURCE, "main", "ps_5_0");
  if (!surface_code || !box_code || !gbuffer_code || !change_code || !mean_code) return 3;
  ComPtr<ID3D11VertexShader> surface_vs, box_vs;
  ComPtr<ID3D11PixelShader> gbuffer_ps, change_ps, mean_ps;
  device->CreateVertexShader(surface_code->GetBufferPointer(), surface_code->GetBufferSize(), nullptr, &surface_vs);
  device->CreateVertexShader(box_code->GetBufferPointer(), box_code->GetBufferSize(), nullptr, &box_vs);
  device->CreatePixelShader(gbuffer_code->GetBufferPointer(), gbuffer_code->GetBufferSize(), nullptr, &gbuffer_ps);
  device->CreatePixelShader(change_code->GetBufferPointer(), change_code->GetBufferSize(), nullptr, &change_ps);
  device->CreatePixelShader(mean_code->GetBufferPointer(), mean_code->GetBufferSize(), nullptr, &mean_ps);
  ComPtr<ID3D11RasterizerState> no_cull;
  const D3D11_RASTERIZER_DESC raster = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  device->CreateRasterizerState(&raster, &no_cull);
  ComPtr<ID3D11BlendState> add;
  D3D11_BLEND_DESC add_desc = {};
  add_desc.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
  device->CreateBlendState(&add_desc, &add);
  ComPtr<ID3D11Texture2D> z_texture;
  ComPtr<ID3D11DepthStencilView> z_view;
  const D3D11_TEXTURE2D_DESC z_desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_D32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0};
  device->CreateTexture2D(&z_desc, nullptr, &z_texture);
  device->CreateDepthStencilView(z_texture.Get(), nullptr, &z_view);

  const Texture g_light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT);
  const Texture g_normal = Make(WIDTH, HEIGHT, RGBA32);
  const Texture g_depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
  const auto prepared_texture = [](DXGI_FORMAT format, UINT levels = 1) { return Make(TRACE_WIDTH, TRACE_HEIGHT, format, levels); };
  const Texture geometry = prepared_texture(DXGI_FORMAT_R32G32_UINT, LEVELS);
  const Texture plane_geometry = prepared_texture(DXGI_FORMAT_R32G32_UINT, LEVELS);
  const Texture shipped_planes = prepared_texture(DXGI_FORMAT_R32G32_UINT, LEVELS);
  const Texture shipped_light = prepared_texture(DXGI_FORMAT_R11G11B10_FLOAT, LEVELS);
  const Texture receiver = prepared_texture(DXGI_FORMAT_R32_UINT);
  const std::array<Texture, 2> lit = {prepared_texture(DXGI_FORMAT_R11G11B10_FLOAT, LEVELS), prepared_texture(DXGI_FORMAT_R11G11B10_FLOAT, LEVELS)};  // levels: mean, one texel's
  const std::array<Texture, 2> unread = {prepared_texture(DXGI_FORMAT_R32G32_UINT, LEVELS), prepared_texture(DXGI_FORMAT_R11G11B10_FLOAT, LEVELS)};
  const Texture nothing = prepared_texture(DXGI_FORMAT_R16G16B16A16_FLOAT);
  constexpr float ZERO[4] = {};
  context->ClearRenderTargetView(nothing.rtvs[0].Get(), ZERO);
  // One arm's: the raw traces of this frame's runs, the 64 frames' sum; the settled light (raw, denoised; two frames).
  const Texture sum = prepared_texture(RGBA32);
  struct State {
    std::array<std::array<Texture, 2>, 2> settled;  // [raw, denoised][frame parity]
    struct Run {
      std::array<Texture, 2> history, counts, smooth, still, raw;  // [frame parity]
    };
    std::array<Run, RUNS> runs;
    std::array<std::array<Texture, RUNS>, MODES> change;
  };
  std::vector<State> states(arms.size());
  for (State& state : states) {
    for (auto& pair : state.settled) {
      for (Texture& texture : pair) texture = prepared_texture(RGBA32);
    }
    for (auto& run : state.runs) {
      for (auto* pair : {&run.history, &run.smooth, &run.still, &run.raw}) {
        for (Texture& texture : *pair) texture = prepared_texture(DXGI_FORMAT_R16G16B16A16_FLOAT);
      }
      for (Texture& texture : run.counts) texture = prepared_texture(DXGI_FORMAT_R16_FLOAT);
    }
    for (auto& mode : state.change) {
      for (Texture& texture : mode) texture = prepared_texture(RGBA32);
    }
  }
  const Texture traced = prepared_texture(DXGI_FORMAT_R16G16B16A16_FLOAT);

  // The boxes' feet: the recorded surface at 40 places of the picture, in base view space.
  const Matrix unproject = Inverse(FromRegisters(base, 5));
  const Matrix base_view = FromRegisters(base, 1);
  const V3 up = {base_view[1][0], base_view[1][1], base_view[1][2]};
  const V3 right = Unit(Cross(up, {0, 0, 1}));
  const V3 forward = Unit(Cross(right, up));
  struct {
    std::array<std::array<float, 4>, 4> unproject, project;
    std::array<float, 4> up, right, forward;
    std::array<std::array<float, 4>, 64> boxes, light;
  } mesh = {};
  static_assert(sizeof(mesh) == 16 * (11 + 128));
  const auto four = [](V3 v) { return std::array<float, 4>{static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z), 0.f}; };
  const auto columns = [](const Matrix& m) {
    std::array<std::array<float, 4>, 4> c = {};
    for (int i = 0; i < 4; ++i) {
      for (int j = 0; j < 4; ++j) c[j][i] = static_cast<float>(m[i][j]);
    }
    return c;
  };
  mesh.unproject = columns(unproject);
  mesh.up = four(up), mesh.right = four(right), mesh.forward = four(forward);
  std::vector<V3> feet;
  for (size_t man = 0; man < MEN; ++man) {
    const UINT x = static_cast<UINT>(WIDTH * (0.06 + (0.88 * static_cast<double>(man % 10) / 9)));
    const UINT y = static_cast<UINT>(HEIGHT * (0.55 + (0.12 * static_cast<double>(man / 10)) + (0.03 * static_cast<double>(man % 3))));
    const size_t i = (size_t{y} * WIDTH) + x;
    if (depths[i] == 1.f) continue;
    const std::array<double, 4> ndc = {((x + 0.5) / WIDTH * 2) - 1, 1 - ((y + 0.5) / HEIGHT * 2), depths[i], 1};
    std::array<double, 4> p = {};
    for (int j = 0; j < 4; ++j) {
      for (int k = 0; k < 4; ++k) p[j] += ndc[k] * unproject[k][j];
    }
    mesh.light[feet.size()] = {lights[i][0] * 1.2f, lights[i][1] * 0.8f, lights[i][2] * 0.6f, 0.f};
    feet.push_back({p[0] / p[3], p[1] / p[3], p[2] / p[3]});
  }
  // World axes of the boxes' faces (a view-space direction x the inverse view).
  const Matrix inverse_view = Inverse(base_view);
  std::array<std::array<float, 4>, 3> axes = {};
  for (int axis = 0; axis < 3; ++axis) {
    const V3 v = std::array{right, up, forward}[axis];
    for (int j = 0; j < 3; ++j) axes[axis][j] = static_cast<float>((v.x * inverse_view[0][j]) + (v.y * inverse_view[1][j]) + (v.z * inverse_view[2][j]));
  }

  LightBounceConstants lb = Settings(20, SHIPPED.thickness, 32, SHIPPED.auto_thickness, SHIPPED.backface);
  const auto levels = [&](const Texture& light_target, const Texture& geometry_target, ID3D11PixelShader* shader) {
    for (UINT level = 1; level < LEVELS; ++level) {
      Draw(shader, {light_target.rtvs[level].Get(), geometry_target.rtvs[level].Get()},
           {{46, light_target.level_srvs[level - 1].Get()}, {47, geometry_target.level_srvs[level - 1].Get()}}, std::max(TRACE_WIDTH >> level, 1u),
           std::max(TRACE_HEIGHT >> level, 1u));
    }
  };
  std::printf("\n== %s: %zu boxes, camera %.3f m a frame or 0.1 degree, %u frames to settle, %u measured, %zu noise starts\n", name.c_str(), feet.size(), speed, SETTLE,
              MEASURED, RUNS);
  for (const std::string take : {"forward", "sideways", "turning", "men walking"}) {
    if (!only_take.empty() && take != only_take) continue;
    WaitQuiet();
    const auto started = std::chrono::steady_clock::now();
    for (State& state : states) {
      for (auto& mode : state.change) {
        for (Texture& texture : mode) context->ClearRenderTargetView(texture.rtvs[0].Get(), ZERO);
      }
      for (auto& run : state.runs) {
        for (auto* pair : {&run.history, &run.counts}) {
          for (Texture& texture : *pair) context->ClearRenderTargetView(texture.rtvs[0].Get(), ZERO);
        }
      }
    }
    Camera last_camera = base;
    double off_places = 0;
    for (UINT t = 0; t < SETTLE + MEASURED; ++t) {
      const double step = static_cast<double>(t) - ((SETTLE + MEASURED) / 2);  // 0: the recorded place
      V3 offset = {};
      if (take == "forward") offset = {0, 0, speed * step};
      if (take == "sideways") offset = {speed * step, 0, 0};
      Matrix moved = {};
      const Camera camera = MoveCamera(base, offset, (take == "turning") ? step * 0.1 * PI / 180 : 0, &moved);
      mesh.project = columns(moved * FromRegisters(base, 5));
      for (size_t man = 0; man < feet.size(); ++man) mesh.boxes[man] = four(feet[man] + (right * (0.025 * step * ((man % 2 == 0) ? 1 : -1))));
      // The G-buffer.
      {
        std::array<ID3D11ShaderResourceView*, 64> none = {};
        context->PSSetShaderResources(0, static_cast<UINT>(none.size()), none.data());
        constexpr float FARTHEST[4] = {1.f, 0.f, 0.f, 0.f};
        context->ClearRenderTargetView(g_light.rtvs[0].Get(), ZERO);
        context->ClearRenderTargetView(g_normal.rtvs[0].Get(), ZERO);
        context->ClearRenderTargetView(g_depth.rtvs[0].Get(), FARTHEST);
        context->ClearDepthStencilView(z_view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
        SetConstants(0, &mesh, sizeof(mesh));
        SetConstants(1, axes.data(), sizeof(axes));
        ID3D11Buffer* buffers[] = {constant_buffers[0].Get(), constant_buffers[1].Get()};
        context->VSSetConstantBuffers(0, 2, buffers);
        ID3D11ShaderResourceView* views[] = {light.srv.Get(), normal.srv.Get(), depth.srv.Get()};
        context->VSSetShaderResources(0, 3, views);
        ID3D11RenderTargetView* targets[] = {g_light.rtvs[0].Get(), g_normal.rtvs[0].Get(), g_depth.rtvs[0].Get()};
        context->OMSetRenderTargets(3, targets, z_view.Get());
        context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFu);
        context->RSSetState(no_cull.Get());
        const D3D11_VIEWPORT viewport = {0, 0, static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 0, 1};
        context->RSSetViewports(1, &viewport);
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->PSSetShader(gbuffer_ps.Get(), nullptr, 0);
        context->VSSetShader(surface_vs.Get(), nullptr, 0);
        context->Draw((WIDTH - 1) * (HEIGHT - 1) * 6, 0);
        if (take == "men walking") {
          context->VSSetShader(box_vs.Get(), nullptr, 0);
          context->DrawInstanced(36, static_cast<UINT>(feet.size()), 0, 0);
        }
        context->OMSetRenderTargets(0, nullptr, nullptr);
        ID3D11ShaderResourceView* no_views[3] = {};
        context->VSSetShaderResources(0, 3, no_views);
        context->RSSetState(nullptr);
      }
      if (step == 0 && take == "forward") {
        const auto drawn = ReadBack(g_depth);
        const double far_plane = base[(25 * 4) + 1];
        const double near_plane = base[25 * 4];
        const auto metres = [&](float value) { return near_plane * far_plane / (far_plane - (value * (far_plane - near_plane))); };
        size_t off = 0;
        for (size_t i = 0; i < drawn.size(); ++i) off += std::abs((metres(std::bit_cast<float>(drawn[i][0])) / metres(depths[i])) - 1) > 0.01 ? 1 : 0;
        off_places = 100.0 * static_cast<double>(off) / static_cast<double>(drawn.size());
        Invalid(off_places <= 1.0, "   CONTROL drawn from the recorded place: %.3f %% of the pixels off the recorded depth by over 1 %%", off_places);
      }
      // The prepare and its levels.
      lb.slices = 1;
      SetConstants(11, camera.data(), sizeof(camera));
      SetConstants(10, last_camera.data(), sizeof(last_camera));
      lb.steps = 32, lb.history = 0, lb.checkerboard = 0, lb.frame = 0;
      SetConstants(12, &lb, sizeof(lb));
      const Views gbuffer = {{40, g_light.srv.Get()}, {41, nothing.srv.Get()}, {42, g_normal.srv.Get()}, {43, g_normal.srv.Get()}, {45, g_depth.srv.Get()}};
      Draw(passes.prepare.Get(), {lit[0].rtvs[0].Get(), geometry.rtvs[0].Get()}, gbuffer, TRACE_WIDTH, TRACE_HEIGHT);
      levels(lit[0], geometry, passes.levels.Get());
      Draw(passes.prepare_plane.Get(), {lit[1].rtvs[0].Get(), plane_geometry.rtvs[0].Get(), receiver.rtvs[0].Get()}, gbuffer, TRACE_WIDTH, TRACE_HEIGHT);
      levels(lit[1], plane_geometry, passes.levels_picked.Get());
      if (passes.shipped_planes) {
        Draw(passes.shipped_planes.Get(), {shipped_planes.rtvs[0].Get()}, gbuffer, TRACE_WIDTH, TRACE_HEIGHT);
        context->CopySubresourceRegion(shipped_light.texture.Get(), 0, 0, 0, 0, lit[0].texture.Get(), 0, nullptr);
        levels(shipped_light, shipped_planes, passes.shipped_levels.Get());
      }
      const size_t now = t & 1;
      const size_t before = now ^ 1;
      const bool settled_frame = t + 1 >= SETTLE;  // the frame before the first measured one too
      for (size_t a = 0; a < arms.size(); ++a) {
        const Arm& arm = arms[a].arm;
        State& state = states[a];
        lb.slices = static_cast<float>(arms[a].directions);
        lb.backface = arms[a].backface ? 1.f : 0.f;
        Views views = {{46, lit[(arm.light == LightForm::MEAN) ? 0 : 1].srv.Get()}, {47, ((arm.inputs == Inputs::PLANE) ? plane_geometry : geometry).srv.Get()}};
        if (arm.inputs == Inputs::PLANE) views.emplace_back(48, receiver.srv.Get());
        if (arm.inputs == Inputs::SHIPPED_PLANES) views = {{46, shipped_light.srv.Get()}, {47, shipped_planes.srv.Get()}, {48, geometry.srv.Get()}};
        const auto trace = [&](const Texture& target, const Texture& history, UINT frame, bool filtered) {
          lb.frame = static_cast<float>(frame % 64), lb.history = filtered ? 0.95f : 0.f, lb.checkerboard = filtered ? 1.f : 0.f;
          SetConstants(12, &lb, sizeof(lb));
          Views all = views;
          all.emplace_back(41, history.srv.Get());
          Draw(arm.shader.Get(), {target.rtvs[0].Get()}, all, TRACE_WIDTH, TRACE_HEIGHT);
        };
        const auto smooth = [&](const Texture& target, const Texture& from) {
          Draw(denoise.Get(), {target.rtvs[0].Get()}, {{40, from.srv.Get()}, {47, geometry.srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT);
        };
        for (size_t r = 0; r < RUNS; ++r) {
          auto& run = state.runs[r];
          const UINT start = static_cast<UINT>(16 * r);
          trace(traced, run.history[before], t + start, true);
          Draw(resolve.Get(), {run.history[now].rtvs[0].Get(), run.counts[now].rtvs[0].Get()},
               {{40, traced.srv.Get()}, {41, run.history[before].srv.Get()}, {47, geometry.srv.Get()}, {48, run.counts[before].srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT);
          smooth(run.smooth[now], run.history[now]);
          if (!settled_frame) continue;
          trace(traced, nothing, start, false);
          smooth(run.still[now], traced);
          trace(run.raw[now], nothing, t + start, false);
        }
        if (!settled_frame) continue;
        context->ClearRenderTargetView(sum.rtvs[0].Get(), ZERO);
        for (UINT frame = 0; frame < 64; ++frame) {
          trace(traced, nothing, frame, false);
          Draw(passes.accumulate.Get(), {sum.rtvs[0].Get()}, {{0, traced.srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT, add.Get());
        }
        Draw(mean_ps.Get(), {state.settled[0][now].rtvs[0].Get()}, {{0, sum.srv.Get()}}, TRACE_WIDTH, TRACE_HEIGHT);
        lb.frame = static_cast<float>(t % 64);
        SetConstants(12, &lb, sizeof(lb));
        smooth(state.settled[1][now], state.settled[0][now]);
        if (t < SETTLE) continue;
        for (size_t mode = 0; mode < MODES; ++mode) {
          const auto& settled = state.settled[(mode == 2) ? 0 : 1];
          for (size_t r = 0; r < RUNS; ++r) {
            auto& run = state.runs[r];
            const auto* const shown = std::array{&run.smooth, &run.still, &run.raw}[mode];
            Draw(change_ps.Get(), {state.change[mode][r].rtvs[0].Get()},
                 {{0, (*shown)[now].srv.Get()}, {1, (*shown)[before].srv.Get()}, {2, settled[now].srv.Get()}, {3, settled[before].srv.Get()},
                  {42, g_normal.srv.Get()}, {47, geometry.srv.Get()}},
                 TRACE_WIDTH, TRACE_HEIGHT, add.Get());
          }
        }
      }
      last_camera = camera;
    }
    {
      // Thin lines in the last frame's filtered picture (its four noise starts' mean), against the exact light of that very frame.
      std::vector<char> light_bytes, normal_bytes, depth_bytes;
      const auto append = [](const Texture& from, size_t bytes, std::vector<char>* to) {
        for (const auto& texel : ReadBack(from)) to->insert(to->end(), reinterpret_cast<const char*>(texel.data()), reinterpret_cast<const char*>(texel.data()) + bytes);
      };
      append(g_light, 4, &light_bytes);
      append(g_normal, 16, &normal_bytes);
      append(g_depth, 4, &depth_bytes);
      const View view = FrameView(last_camera, light_bytes, normal_bytes, depth_bytes);
      const std::vector<size_t> every = EveryTexel();
      std::array<std::vector<double>, 2> once;
      for (uint32_t seed = 0; seed < 2; ++seed) {
        for (const auto& value : SurfaceLight(view, every, 20, 512, seed)) once[seed].push_back(Luminance(value[0][0], value[0][1], value[0][2]));
      }
      std::vector<double> truth(once[0].size());
      for (size_t k = 0; k < truth.size(); ++k) truth[k] = 0.5 * (once[0][k] + once[1][k]);
      const Lines noise = FindLines(once[0], once[1]);
      std::printf("  -- %s, %s, the last filtered picture's thin lines; the exact one against its other half: dark %.4f %% bright %.4f %%\n", name.c_str(), take.c_str(), 100 * noise.dark,
                  100 * noise.bright);
      for (size_t a = 0; a < arms.size(); ++a) {
        std::vector<double> values(every.size(), 0.0);
        for (const auto& run : states[a].runs) {
          const auto picture = ReadBack(run.smooth[(SETTLE + MEASURED - 1) & 1]);
          for (size_t k = 0; k < values.size(); ++k) {
            const auto& texel = picture[k];
            values[k] += Luminance(std::bit_cast<float>(texel[0]), std::bit_cast<float>(texel[1]), std::bit_cast<float>(texel[2])) / RUNS;
          }
        }
        const Lines lines = FindLines(values, truth);
        const Lines alone = FindLines(values, {});
        std::printf("     %-26s dark lines %.4f %% bright %.4f %% deepest %.2f | without the exact: dark %.4f %% bright %.4f %%\n", arms[a].arm.name.c_str(), 100 * lines.dark, 100 * lines.bright,
                    lines.deepest, 100 * alone.dark, 100 * alone.bright);
        std::printf("@lines\t%s\t%s\t%s\t%.6f\t%.6f\t%.6f\t%.6f\t%.6f\t%.6f\n", name.c_str(), take.c_str(), arms[a].arm.name.c_str(), 100 * lines.dark, 100 * lines.bright, 100 * noise.dark,
                    100 * noise.bright, 100 * alone.dark, 100 * alone.bright);
      }
    }
    // [arm][mode]: each run's flicker, whole change, over the own light, the worst 1 % of the spots.
    std::vector<std::array<std::array<std::array<double, 4>, RUNS>, MODES>> read(arms.size());
    std::vector<std::array<double, MODES>> own_mean(arms.size());
    size_t spots = 0;
    for (size_t a = 0; a < arms.size(); ++a) {
      for (size_t mode = 0; mode < MODES; ++mode) {
        for (size_t r = 0; r < RUNS; ++r) {
          std::vector<double> each;
          double change = 0;
          double whole = 0;
          double light_sum = 0;
          double samples = 0;
          for (const auto& texel : ReadBack(states[a].change[mode][r])) {
            const double count = std::bit_cast<float>(texel[3]);
            if (!(count > 0)) continue;
            change += std::bit_cast<float>(texel[0]), whole += std::bit_cast<float>(texel[1]), light_sum += std::bit_cast<float>(texel[2]), samples += count;
            each.push_back(std::bit_cast<float>(texel[1]) / count);
          }
          std::nth_element(each.begin(), each.begin() + static_cast<std::ptrdiff_t>(each.size() * 99 / 100), each.end());
          own_mean[a][mode] = light_sum / samples;
          read[a][mode][r] = {change / samples, whole / samples, whole / light_sum, each[each.size() * 99 / 100]};
          spots = each.size();
        }
      }
    }
    for (size_t mode = 0; mode < MODES; ++mode) {
      const double common = own_mean[A_ARM][mode];
      double low = 1e30;
      double high = 0;
      for (const auto& run : read[A_ARM][mode]) low = std::min(low, run[1] / common), high = std::max(high, run[1] / common);
      const double tolerance = high - low;
      double held = 0;
      for (const auto& run : read[A_ARM][mode]) held += run[1] / common / RUNS;
      std::printf("  -- %s, %s, %s: %zu spots, tolerance %.4f %%\n", name.c_str(), take.c_str(), MODE_NAMES[mode], spots, 100 * tolerance);
      for (size_t a = 0; a < arms.size(); ++a) {
        std::array<double, 4> mean = {};
        for (const auto& run : read[a][mode]) {
          for (int i = 0; i < 4; ++i) mean[i] += run[i] / ((i == 2) ? 1 : common) / RUNS;
        }
        const bool holds = mean[1] <= held + tolerance;
        std::printf("     %-26s less the settled light's %8.4f %% | flicker %8.4f %% | over its own light %8.4f %% | worst 1 %% of spots %8.4f %% | settled light x %.3f | %s\n",
                    arms[a].arm.name.c_str(), 100 * mean[0], 100 * mean[1], 100 * mean[2], 100 * mean[3], own_mean[a][mode] / common,
                    (a == A_ARM) ? "-" : (holds ? "holds" : "MORE THAN A"));
        std::printf("@flicker\t%s\t%s\t%s\t%s\t%.6f\t%.6f\t%.6f\t%.6f\t%.6f\t%d\n", name.c_str(), take.c_str(), MODE_NAMES[mode], arms[a].arm.name.c_str(), 100 * mean[0],
                    100 * mean[1], 100 * mean[2], 100 * mean[3], 100 * tolerance, holds ? 1 : 0);
      }
    }
    std::printf("   [%.1f s]\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
  }
  return (invalid == 0) ? 0 : 1;
}
}  // namespace

// --meadow <folder> --frame <planes folder>: a meadow whose exact light is known (a recorded one's is not: rays over its depth buffer pass
// between the blades). The recorded frame's own camera over a level ground with thin upright blades turned every way, both with the
// shading normal the game's grass carries (straight up, whichever side is seen), written as frame_planes.py's files; the light in
// channels: a blade 1 0 1, the ground 0 1 1. exact.bin: every 4th trace texel each way (from 2) six floats: the share of its rays whose
// nearest hit the camera sees within 20 m on screen, on blades and on the ground; the same only from the side the camera sees; the same
// with the hidden hits. A blade is lit the same on both sides (its shading normal is), so the first pair is the light there is. A receiver
// on a blade: the whole hemisphere of its shading normal, its own blade left out, as the game lights it. surface.bin: a pixel's
// surface (0 sky, 1 ground, 2 blade). No graphics card.
struct Blade {
  V3 foot;
  V3 along;  // its width's unit direction, level
  V3 up;
  V3 facing;
  double half_width = 0;
  double height = 0;
};

struct Meadow {
  static constexpr double CELL = 0.25;
  static constexpr int CELLS = 480;  // 120 m
  double ground = 0;
  double tallest = 0;
  double first_x = 0;
  double first_z = 0;
  std::vector<Blade> blades;
  std::vector<std::vector<uint32_t>> cells = std::vector<std::vector<uint32_t>>(size_t{CELLS} * CELLS);

  void Add(const Blade& blade) {
    const V3 top = blade.foot + (blade.up * blade.height);
    const double reach_x = std::abs(blade.along.x) * blade.half_width;
    const double reach_z = std::abs(blade.along.z) * blade.half_width;
    const auto cell = [](double at, double first) { return std::clamp(static_cast<int>(std::floor((at - first) / CELL)), 0, CELLS - 1); };
    for (int z = cell(std::min(blade.foot.z, top.z) - reach_z, first_z); z <= cell(std::max(blade.foot.z, top.z) + reach_z, first_z); ++z) {
      for (int x = cell(std::min(blade.foot.x, top.x) - reach_x, first_x); x <= cell(std::max(blade.foot.x, top.x) + reach_x, first_x); ++x) {
        cells[(static_cast<size_t>(z) * CELLS) + static_cast<size_t>(x)].push_back(static_cast<uint32_t>(blades.size()));
      }
    }
    blades.push_back(blade);
    tallest = std::max(tallest, top.y - ground);
  }

  // The nearest hit: 0 none, 1 the ground, 2 a blade (*which). `own`: a blade left out (-1: none).
  int Hit(V3 origin, V3 dir, int64_t own, double* t, uint32_t* which) const {
    double best = (dir.y < 0) ? (ground - origin.y) / dir.y : 1e30;
    int surface = (best < 1e30 && best > 0) ? 1 : 0;
    if (surface == 0) best = 1e30;
    // Only where the ray is among the blades.
    double from = 0;
    double to = best;
    const double over = origin.y - ground - tallest;
    if (over > 0) {
      if (dir.y >= 0) return *t = best, surface;
      from = over / -dir.y;
    } else if (dir.y > 0) {
      to = std::min(to, -over / dir.y);
    }
    const V3 start = origin + (dir * from);
    int x = static_cast<int>(std::floor((start.x - first_x) / CELL));
    int z = static_cast<int>(std::floor((start.z - first_z) / CELL));
    const int step_x = (dir.x > 0) ? 1 : -1;
    const int step_z = (dir.z > 0) ? 1 : -1;
    const auto border = [](int cell, int step, double first) { return first + ((cell + ((step > 0) ? 1 : 0)) * CELL); };
    double next_x = (std::abs(dir.x) > 1e-12) ? (border(x, step_x, first_x) - origin.x) / dir.x : 1e30;
    double next_z = (std::abs(dir.z) > 1e-12) ? (border(z, step_z, first_z) - origin.z) / dir.z : 1e30;
    double at = from;
    while (at < std::min(to, best)) {
      const double leave = std::min(next_x, next_z);
      if (x >= 0 && z >= 0 && x < CELLS && z < CELLS) {
        for (const uint32_t index : cells[(static_cast<size_t>(z) * CELLS) + static_cast<size_t>(x)]) {
          if (index == own) continue;
          const Blade& blade = blades[index];
          const double closing = Dot(dir, blade.facing);
          if (std::abs(closing) < 1e-12) continue;
          const double hit = Dot(blade.foot - origin, blade.facing) / closing;
          if (hit <= 1e-6 || hit >= best) continue;
          const V3 on = origin + (dir * hit) - blade.foot;
          const double up = Dot(on, blade.up);
          if (up < 0 || up > blade.height || std::abs(Dot(on, blade.along)) > blade.half_width) continue;
          best = hit, surface = 2, *which = index;
        }
      } else if ((x < 0 && step_x < 0) || (z < 0 && step_z < 0) || (x >= CELLS && step_x > 0) || (z >= CELLS && step_z > 0)) {
        break;
      }
      at = leave;
      if (next_x <= next_z) {
        x += step_x, next_x += CELL / std::abs(dir.x);
      } else {
        z += step_z, next_z += CELL / std::abs(dir.z);
      }
    }
    *t = best;
    return surface;
  }
};

int MakeMeadow(const std::string& folder, const std::string& recorded, double eye, double width, double height, double density, int rays) {
  const auto camera_file = ReadFile(recorded + "\\camera.bin");
  if (camera_file.size() != 480) return 3;
  Camera camera;
  std::memcpy(camera.data(), camera_file.data(), sizeof(camera));
  const Matrix view = FromRegisters(camera, 1);
  const Matrix inverse_view = Inverse(view);
  const Matrix unproject = Inverse(FromRegisters(camera, 5));
  const Matrix project = view * FromRegisters(camera, 5);
  const V3 place = {inverse_view[3][0], inverse_view[3][1], inverse_view[3][2]};
  const auto pixel_dir = [&](double x, double y) {
    const std::array<double, 4> ndc = {((x + 0.5) / WIDTH * 2) - 1, 1 - ((y + 0.5) / HEIGHT * 2), 0.5, 1};
    std::array<double, 4> seen = {};
    for (int j = 0; j < 4; ++j) {
      for (int i = 0; i < 4; ++i) seen[j] += ndc[i] * unproject[i][j];
    }
    std::array<double, 3> world = {};
    for (int j = 0; j < 3; ++j) {
      for (int i = 0; i < 3; ++i) world[j] += seen[i] / seen[3] * inverse_view[i][j];
    }
    return Unit({world[0], world[1], world[2]});
  };
  // A point's pixel, its depth buffer value and its view depth.
  const auto to_screen = [&](V3 at) {
    std::array<double, 4> clip = {};
    for (int j = 0; j < 4; ++j) clip[j] = (at.x * project[0][j]) + (at.y * project[1][j]) + (at.z * project[2][j]) + project[3][j];
    return std::array<double, 4>{((clip[0] / clip[3] * 0.5) + 0.5) * WIDTH - 0.5, ((clip[1] / clip[3] * -0.5) + 0.5) * HEIGHT - 0.5, clip[2] / clip[3], clip[3]};
  };
  const V3 ahead = pixel_dir((WIDTH / 2.0) - 0.5, (HEIGHT / 2.0) - 0.5);
  const V3 level = Unit({ahead.x, 0, ahead.z});
  Meadow meadow;
  meadow.ground = place.y - eye;
  meadow.first_x = place.x + (level.x * 40) - (Meadow::CELL * Meadow::CELLS / 2);
  meadow.first_z = place.z + (level.z * 40) - (Meadow::CELL * Meadow::CELLS / 2);
  std::mt19937_64 rng(977);
  std::uniform_real_distribution<double> uniform(0, 1);
  constexpr double EDGE = Meadow::CELL * Meadow::CELLS;
  for (int i = 0; i < static_cast<int>(density * EDGE * EDGE); ++i) {
    const double turn = 2 * PI * uniform(rng);
    const double lean = 0.25 * uniform(rng);
    Blade blade = {.foot = {meadow.first_x + (EDGE * uniform(rng)), meadow.ground, meadow.first_z + (EDGE * uniform(rng))},
                   .along = {std::cos(turn), 0, std::sin(turn)},
                   .half_width = 0.5 * width,
                   .height = height * (0.6 + (0.4 * uniform(rng)))};
    // Nothing right before the lens.
    if (std::hypot(blade.foot.x - place.x, blade.foot.z - place.z) < 1) continue;
    const V3 side = {-blade.along.z, 0, blade.along.x};
    blade.up = Unit({side.x * std::sin(lean), std::cos(lean), side.z * std::sin(lean)});
    blade.facing = Cross(blade.along, blade.up);
    meadow.Add(blade);
  }
  const size_t count = size_t{WIDTH} * HEIGHT;
  std::vector<float> depth(count, 1.f);
  std::vector<uint32_t> light(count);
  std::vector<std::array<float, 4>> normal(count, {0.5f, 1.f, 0.5f, 0.f});
  std::vector<uint8_t> surface(count);
  constexpr uint32_t ONE = 15u << 6;
  constexpr uint32_t BLADE_LIGHT = ONE | ((15u << 5) << 22);
  constexpr uint32_t GROUND_LIGHT = (ONE << 11) | ((15u << 5) << 22);
  Parallel(0, 1, [&](UINT first, UINT step) {
    for (UINT y = first; y < HEIGHT; y += step) {
      for (UINT x = 0; x < WIDTH; ++x) {
        double t = 0;
        uint32_t which = 0;
        const V3 dir = pixel_dir(x, y);
        const int hit = meadow.Hit(place, dir, -1, &t, &which);
        if (hit == 0 || t > 3000) continue;
        const size_t i = (size_t{y} * WIDTH) + x;
        surface[i] = static_cast<uint8_t>(hit);
        depth[i] = static_cast<float>(std::round(to_screen(place + (dir * t))[2] * 16777215.0) / 16777215.0);
        light[i] = (hit == 2) ? BLADE_LIGHT : GROUND_LIGHT;
      }
    }
  });
  constexpr UINT STRIDE = 4;
  constexpr UINT COLUMNS = TRACE_WIDTH / STRIDE;
  constexpr UINT ROWS = TRACE_HEIGHT / STRIDE;
  std::vector<std::array<float, 6>> exact(size_t{COLUMNS} * ROWS);
  const double projection_y = FromRegisters(camera, 5)[1][1];
  Parallel(0, 1, [&](UINT first, UINT step) {
    std::uniform_real_distribution<double> number(0, 1);
    for (UINT k = first; k < exact.size(); k += step) {
      const UINT x = (((k % COLUMNS) * STRIDE) + (STRIDE / 2)) * SCALE;
      const UINT y = (((k / COLUMNS) * STRIDE) + (STRIDE / 2)) * SCALE;
      double t = 0;
      uint32_t which = 0;
      const V3 dir = pixel_dir(x, y);
      const int own = meadow.Hit(place, dir, -1, &t, &which);
      if (own == 0) continue;
      const V3 p = place + (dir * t) + V3{0, 1e-6, 0};
      const int64_t own_blade = (own == 2) ? static_cast<int64_t>(which) : -1;
      const double reach = 20 * 0.5 * HEIGHT * projection_y / to_screen(p)[3];
      std::mt19937_64 random(k + 1);
      std::array<double, 6> sums = {};
      for (int ray = 0; ray < rays; ++ray) {
        const double r1 = number(random);
        const double r2 = number(random);
        const V3 out = {std::sqrt(r1) * std::cos(2 * PI * r2), std::sqrt(1 - r1), std::sqrt(r1) * std::sin(2 * PI * r2)};
        double far_t = 0;
        uint32_t other = 0;
        const int hit = meadow.Hit(p, out, own_blade, &far_t, &other);
        if (hit == 0) continue;
        const size_t kind = (hit == 2) ? 0 : 1;
        sums[4 + kind] += 1;
        const V3 q = p + (out * far_t);
        const auto screen = to_screen(q);
        if (!(screen[3] > 0) || screen[0] < 0 || screen[1] < 0 || screen[0] > WIDTH - 1 || screen[1] > HEIGHT - 1) continue;
        if (std::hypot(screen[0] - x, screen[1] - y) > reach) continue;
        const V3 way = q - place;
        const double length = Length(way);
        double seen_t = 0;
        uint32_t seen = 0;
        const int first_hit = meadow.Hit(place, way * (1 / length), -1, &seen_t, &seen);
        if (first_hit != hit || seen_t < length * (1 - 1e-6)) continue;
        sums[kind] += 1;
        if (hit == 1 || (Dot(meadow.blades[other].facing, out) > 0) == (Dot(meadow.blades[other].facing, way) > 0)) sums[2 + kind] += 1;
      }
      for (size_t i = 0; i < 6; ++i) exact[k][i] = static_cast<float>(sums[i] / rays);
    }
  });
  const auto write = [&](const char* name, const void* data, size_t bytes) {
    std::ofstream(folder + "\\" + name, std::ios::binary).write(static_cast<const char*>(data), static_cast<std::streamsize>(bytes));
  };
  write("camera.bin", camera_file.data(), camera_file.size());
  write("light.bin", light.data(), count * 4);
  write("normal.bin", normal.data(), count * 16);
  write("depth.bin", depth.data(), count * 4);
  write("surface.bin", surface.data(), count);
  write("exact.bin", exact.data(), exact.size() * sizeof(exact[0]));
  std::printf("%zu blades; of the pixels %.3f blades, %.3f ground\n", meadow.blades.size(), static_cast<double>(std::count(surface.begin(), surface.end(), uint8_t{2})) / count,
              static_cast<double>(std::count(surface.begin(), surface.end(), uint8_t{1})) / count);
  return 0;
}

// --arms <file>: more arms, each "#arm <name>", "#base A" (its own steps and levels), "#base SSRT3" (with its weights) or "#base A plane" (A
// with the depth buffer's own plane as a sample's normal), then edits "#file <name>", "#from", lines, "#to", lines; "#end".
bool ArmsFrom(const std::string& path, const std::map<std::string, Arm>& bases, std::vector<Arm>* arms) {
  std::ifstream file(path);
  std::vector<std::array<std::string, 3>> edits;
  std::string line, arm_name, base;
  static std::vector<std::string> names;  // Mutation keeps a pointer
  names.reserve(64);
  int into = -1;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.starts_with("#arm ")) {
      arm_name = line.substr(5), edits.clear(), into = -1;
    } else if (line.starts_with("#base ")) {
      base = line.substr(6);
    } else if (line.starts_with("#file ")) {
      edits.push_back({line.substr(6), "", ""}), into = -1;
    } else if (line == "#from" || line == "#to") {
      into = (line == "#from") ? 1 : 2;
    } else if (line == "#end") {
      if (!bases.contains(base)) return false;
      Arm arm = bases.at(base);
      arm.name = arm_name;
      for (const auto& edit : edits) {
        names.push_back(edit[0]);
        arm.mutations.push_back({names.back().c_str(), edit[1], edit[2]});
      }
      bool found = true;
      arm.shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", arm.mutations, &found));
      Invalid(arm.shader != nullptr && found, "source text of %s found and compiled", arm.name.c_str());
      if (!arm.shader) return false;
      arms->push_back(arm);
    } else if (into > 0) {
      edits.back()[static_cast<size_t>(into)] += line + "\n";
    }
  }
  return true;
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <shader snapshot folder> [--frames N] [--blocks letters] [--scene N] [--first] [--shipped <folder> [--frame <folder>] [--dense [--steps [--time N]]]]\n");
    return 2;
  }
  shader_folder = argv[1];
  std::string blocks = "ABCDEFGH";
  std::string shipped;
  std::string recorded;
  bool dense = false;
  bool step_counts = false;
  bool trim = false;
  std::string own;       // --own: "A", "B" or empty
  std::string pictures;  // --pictures' folder
  bool self_cells = false;
  bool wall_cells = false;
  bool lines = false;
  bool exact = false;
  bool edges = false;
  bool facing = false;
  std::string meadow;                                          // --meadow
  std::array<double, 4> blades = {1.5, 0.03, 0.5, 60};  // --blades: the eye over the ground, a blade's width and height, blades a square metre
  int exact_rays = 1024;
  std::string ssrt3_file;
  std::string ssrt3_stand_in;
  std::string arms_file;
  bool motion = false;
  std::string only_take;  // --take
  double speed = 0.05;    // --speed: metres a frame
  bool radiosity = false;
  std::string plants;     // --plants
  bool light_forms = false;
  int timed_rounds = 0;
  bool first_only = false;
  int only_scene = -1;  // the block's scene to run (-1: every one)
  for (int i = 2; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--frames" && i + 1 < argc) frames = std::max(2u, static_cast<UINT>(std::atoi(argv[++i])));
    if (arg == "--blocks" && i + 1 < argc) blocks = argv[++i];
    if (arg == "--scene" && i + 1 < argc) only_scene = std::atoi(argv[++i]);
    if (arg == "--shipped" && i + 1 < argc) shipped = argv[++i];
    if (arg == "--frame" && i + 1 < argc) recorded = argv[++i];
    if (arg == "--dense") dense = true;
    if (arg == "--radiosity") radiosity = true;
    if (arg == "--plants" && i + 1 < argc) plants = argv[++i];
    if (arg == "--steps") step_counts = true;
    if (arg == "--trim") trim = true;
    if (arg == "--own" && i + 1 < argc) own = argv[++i];
    if (arg == "--pictures" && i + 1 < argc) pictures = argv[++i];
    if (arg == "--compile") compile_only = true;
    if (arg == "--self") self_cells = true;
    if (arg == "--wall") wall_cells = true;
    if (arg == "--lines") lines = true;
    if (arg == "--exact") exact = true;
    if (arg == "--arms" && i + 1 < argc) arms_file = argv[++i];
    if (arg == "--edges") edges = true;
    if (arg == "--facing") facing = true;
    if (arg == "--meadow" && i + 1 < argc) meadow = argv[++i];
    if (arg == "--blades" && i + 4 < argc) {
      for (double& value : blades) value = std::atof(argv[++i]);
    }
    if (arg == "--fix" && i + 1 < argc) fix = std::atoi(argv[++i]);
    if (arg == "--rays" && i + 1 < argc) exact_rays = std::atoi(argv[++i]);
    if (arg == "--ssrt3" && i + 2 < argc) ssrt3_file = argv[i + 1], ssrt3_stand_in = argv[i + 2], i += 2;
    if (arg == "--motion") motion = true;
    if (arg == "--take" && i + 1 < argc) only_take = argv[++i];
    if (arg == "--speed" && i + 1 < argc) speed = std::atof(argv[++i]);
    if (arg == "--light") light_forms = true;
    if (arg == "--time" && i + 1 < argc) timed_rounds = std::atoi(argv[++i]);
    if (arg == "--first") first_only = true;
  }
  // A part (one block, or one scene of it, at 64 frames): its own controls judged here; gate.py joins the parts of one
  // build and ranks the arms.
  const bool gate_run = (frames == 64 && !first_only && (blocks == "ABCDEFGH" || blocks.size() == 1));
  const std::string part = (blocks.size() == 1) ? ("BLOCK " + blocks + (only_scene >= 0 ? " SCENE " + std::to_string(only_scene) : std::string()) + " ") : "";
  if (!gate_run) std::printf("SMOKE (frames %u, blocks %s%s): not a gate run\n", frames, blocks.c_str(), first_only ? ", first scenes" : "");
  const auto skipped = [&](size_t scene) { return only_scene >= 0 && scene != static_cast<size_t>(only_scene); };
  if (exact) return Exact();
  if (!meadow.empty()) return MakeMeadow(meadow, recorded, blades[0], blades[1], blades[2], blades[3], exact_rays);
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
    bool found = true;
    passes.prepare_plane = PixelShader(Compile("light_bounce_prepare.ps_5_0.hlsl", "ps_5_0", {F4_NORMAL, F4_STORE}, &found));
    Invalid(passes.prepare_plane != nullptr && found, "source text of S's prepare (F4) found and compiled (2 mutations)");
    if (!passes.prepare_plane) return 3;
    passes.prepare_picked = PixelShader(Compile("light_bounce_prepare.ps_5_0.hlsl", "ps_5_0", {PICKED_PIXEL}, &found));
    Invalid(passes.prepare_picked != nullptr && found, "source text of the prepare with one pixel's light found and compiled");
    passes.levels_picked = PixelShader(Compile("light_bounce_levels.ps_5_0.hlsl", "ps_5_0", {PICKED_TEXEL}, &found));
    Invalid(passes.levels_picked != nullptr && found, "source text of the levels with one texel's light found and compiled");
    if (!passes.prepare_picked || !passes.levels_picked) return 3;
  }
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

  // The geometries.
  const auto flat = [](const char* name, double size, bool pole, double radius) { return Geometry{.name = name, .size = size, .pole = pole, .radius = radius}; };
  const std::vector<Geometry> four = {flat("room r3", 1, false, 3), flat("room+pole r3", 1, true, 3), flat("room x5 r20", 5, false, 20),
                                      flat("room+pole x5 r20", 5, true, 20)};

  // One frame of a trace, its raw output.
  const auto trace_frame = [&](const Prepared& prepared, ID3D11PixelShader* shader, Inputs inputs, LightBounceConstants lb, UINT frame, LightForm form = LightForm::MEAN) {
    lb.frame = static_cast<float>(frame);
    SetCamera(0);
    SetConstants(12, &lb, sizeof(lb));
    Draw(shader, {prepared.traced.rtvs[0].Get()}, TraceViews(prepared, inputs, form), TRACE_WIDTH, TRACE_HEIGHT);
    return ReadBack(prepared.traced);
  };

  if (!shipped.empty() && !motion) {
    constexpr const char* TRACE_ENTRY = "light_bounce_trace.ps_5_0.hlsl";
    // --dense's arms, from the snapshot: P with the shipped entry's sky test (the rooms have no sky).
    const Mutation reach = {P.file, P.from, "if (!(delta_length > 1e-4f) || asfloat(t_prepared_geometry.Load(int3(sample_texel, level)).x) == 1.f) continue;"};
    std::vector<Arm> dense_arms = {
        {.name = "today", .mutations = {}},
        {.name = "F1", .mutations = {F1}},
        {.name = "published: F1 + P", .mutations = {F1, reach}, .reach = Reach::P},
        {.name = "O1c + P", .mutations = {F1, R5, GATE, reach}, .reach = Reach::P},
        {.name = "O1x + P", .mutations = {F1, R5, EXACT, reach}, .reach = Reach::P},
        {.name = "S + P [OURS]", .mutations = OwnForm({F1, reach}, Element(DISK_REACH, "1.f")), .reach = Reach::P, .inputs = Inputs::PLANE},
        {.name = "F1 + P, density", .mutations = {F1, reach, DENSITY}, .reach = Reach::P},
        {.name = "density, ends", .mutations = {F1, reach, DENSITY, ENDS}, .reach = Reach::P},
        {.name = "S + P, full detail", .mutations = OwnForm({F1, reach, FULL_DETAIL}, Element(DISK_REACH, "1.f")), .reach = Reach::P, .inputs = Inputs::PLANE},
        {.name = "S + P, density [OURS]", .mutations = OwnForm({F1, reach, DENSITY}, Element(DISK_REACH, "1.f")), .reach = Reach::P, .inputs = Inputs::PLANE},
        {.name = "S + P, density, texel", .mutations = OwnForm({F1, reach, DENSITY}, Element(DISK_REACH, "1.f", false, true)), .reach = Reach::P, .inputs = Inputs::PLANE},
        {.name = "S + P, density, texel, 2 directions", .mutations = OwnForm({F1, reach, DENSITY, TWO_DIRECTIONS}, Element(DISK_REACH, "1.f", false, true)), .reach = Reach::P, .inputs = Inputs::PLANE}};
    std::vector<std::pair<size_t, UINT>> dense_runs = {{0, 32}, {1, 32}, {2, 32}, {3, 32}, {4, 32}, {5, 32}};  // arm, steps a side
    if (step_counts) dense_runs = {{0, 32}, {0, 64}, {0, 128}, {2, 32}, {2, 48}, {2, 64}, {2, 128}, {6, 32}, {7, 32}};
    std::vector<LightForm> dense_lights;  // --time's, one a run
    if (light_forms) {
      dense_runs = {{0, 32}, {6, 32}, {10, 32}, {11, 32}};
      dense_lights = {LightForm::MEAN, LightForm::LEVELS_PICKED, LightForm::LEVELS_PICKED, LightForm::LEVELS_PICKED};
    }
    dense_lights.resize(dense_runs.size(), LightForm::MEAN);
    for (Arm& arm : dense_arms) {
      if (!dense) break;
      bool found = true;
      arm.shader = PixelShader(Compile(TRACE_ENTRY, "ps_5_0", arm.mutations, &found));
      Invalid(arm.shader != nullptr && found, "source text of %s found and compiled (%zu mutations)", arm.name.c_str(), arm.mutations.size());
      if (!arm.shader) return 3;
    }
    if (compile_only && dense) {
      std::printf("COMPILED: %d INVALID  [%.0f s]\n", invalid, elapsed());
      return (invalid == 0) ? 0 : 1;
    }
    // The dense marches of one prepared scene (frames 0-7), then every arm of `dense_runs` (`frames`) against each; `exact`: E_vis
    // (disk) at `texels`, what a dense march must match before it is a reference.
    const auto against_dense = [&](const Prepared& prepared, const char* scene, float radius, const std::vector<size_t>& texels, const std::vector<double>* exact) {
      const std::vector<int> surfaces(texels.size(), 0);
      const UINT arm_frames = frames;
      for (const Config& config : {SHIPPED, OFF_OFF}) {
        std::printf("\n== %s, radius %.0f m, %s: %zu texels\n", scene, radius, config.name, texels.size());
        std::vector<std::vector<double>> traced;
        for (const auto& [index, steps] : dense_runs) {
          WaitQuiet();
          const Arm& arm = dense_arms[index];
          traced.push_back(Lum(Trace(prepared, passes, arm.shader.Get(), arm.inputs, Settings(radius, config.thickness, steps, config.auto_thickness, config.backface), texels).mean));
        }
        frames = 8;
        for (const size_t base : {size_t{2}, size_t{5}}) {
          WaitQuiet();
          const Arm& arm = dense_arms[base];
          const auto marched = Lum(Trace(prepared, passes, arm.shader.Get(), arm.inputs, Settings(radius, config.thickness, 2048, config.auto_thickness, config.backface), texels).mean);
          std::printf("   dense %s", arm.name.c_str());
          if (exact != nullptr) {
            const Score self = Compare(marched, *exact, surfaces);
            std::printf(" against E_vis (disk): bias %+.4f L1 %.4f (%s)", self.bias, self.error, (std::abs(self.bias) <= 0.10) ? "a reference here" : "NO reference here");
          }
          std::printf("\n");
          for (size_t i = 0; i < dense_runs.size(); ++i) {
            const Score score = Compare(traced[i], marched, surfaces);
            std::printf("      %-20s %3u steps bias %+.4f L1 %.4f over %zu texels", dense_arms[dense_runs[i].first].name.c_str(), dense_runs[i].second, score.bias, score.error, score.texels);
            if (exact != nullptr) {
              const Score truth = Compare(traced[i], *exact, surfaces);
              std::printf(" | against E_vis (disk) %+.4f L1 %.4f", truth.bias, truth.error);
            }
            std::printf("\n");
          }
        }
        frames = arm_frames;
        if (step_counts) {
          size_t apart = 0;
          for (size_t i = 0; i < traced[7].size(); ++i) apart += (traced[7][i] != traced[8][i]) ? 1 : 0;
          std::printf("   (information) density against the slices that end off the view: %zu texels differ\n", apart);
        }
        std::printf("   [%.0f s]\n", elapsed());
      }
    };
    if (dense && recorded.empty()) {
      for (const Geometry& room : four) {
        const Scene scene = Build(room);
        const Prepared prepared = Prepare(scene, LightSet::NORMAL, room, passes);
        const Reference reference = MakeReference(room, scene, prepared, 7);
        const auto exact = Values(reference, DISK_VIS, false, NORMAL_LUMINANCE);
        against_dense(prepared, room.name.c_str(), static_cast<float>(room.radius), reference.texels, &exact);
      }
      return 0;
    }
    const auto today = PixelShader(Compile(TRACE_ENTRY, "ps_5_0"));
    bool faces_found = true;
    const auto published = PixelShader(Compile(TRACE_ENTRY, "ps_5_0", {F1, P, DENSITY, FACES_ONCE}, &faces_found));
    const auto by_sectors = PixelShader(Compile(TRACE_ENTRY, "ps_5_0", {F1, P, DENSITY}));
    const auto without_density = PixelShader(Compile(TRACE_ENTRY, "ps_5_0", {F1, P}));
    const auto ending = PixelShader(Compile(TRACE_ENTRY, "ps_5_0", {F1, P, DENSITY, ENDS, FACES_ONCE}));
    const auto by_planes = PixelShader(Compile(TRACE_ENTRY, "ps_5_0", {F1, P, DENSITY, FACES_ONCE, S_RECEIVER_VIEW, S_RECEIVER}));
    if (!by_planes || !by_sectors || !faces_found) return 3;
    turned_receiver = true;
    const auto today_turned = PixelShader(Compile(TRACE_ENTRY, "ps_5_0"));
    const auto published_turned = PixelShader(Compile(TRACE_ENTRY, "ps_5_0", {F1, P, DENSITY, FACES_ONCE}));
    turned_receiver = false;
    if (!today_turned || !published_turned) return 3;
    shader_folder = shipped;
    const auto shipped_today = PixelShader(Compile(TRACE_ENTRY, "ps_5_0"));
    const auto shipped_published = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0"));
    const auto shipped_directional = PixelShader(Compile("light_bounce_trace_screen_reach_sh.ps_5_0.hlsl", "ps_5_0"));
    passes.shipped_planes = PixelShader(Compile("light_bounce_planes.ps_5_0.hlsl", "ps_5_0"));
    passes.shipped_levels = PixelShader(Compile("light_bounce_levels_texel.ps_5_0.hlsl", "ps_5_0"));
    if (!passes.shipped_planes || !passes.shipped_levels) return 3;
    std::array<bool, 8> texts_found = {true, true, true, true, true, true, true, true};
    const auto nvidia_question = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0", NVIDIA_QUESTION, &texts_found[0]));
    const auto turned_question = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0", TURNED_QUESTION, &texts_found[1]));
    passes.other_planes = {PixelShader(Compile("light_bounce_planes.ps_5_0.hlsl", "ps_5_0", NVIDIA_PLANES, &texts_found[2])),
                           PixelShader(Compile("light_bounce_planes.ps_5_0.hlsl", "ps_5_0", WORSE_SIDE, &texts_found[3]))};
    // What the snapshot's forms are compared with: the shipped entry with points for its samples. That proves nothing else moved.
    const auto shipped_points = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0", SAMPLE_POINTS, &texts_found[4]));
    const auto torn_patches = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0", TORN_PATCHES, &texts_found[5]));
    // Directional Light Bounce: the first moment of the light the trace finds, in the bounce's place (judge_moments.py against rays), and
    // the planted fault: every sector a sample covers, also those an earlier one took.
    const Mutation directional_on = {"light_bounce_trace.hlsli", "const bool directional = BOUNCE_DIRECTIONAL;", "const bool directional = true;"};
    const Mutation moment_out = {"light_bounce_trace.hlsli", "      moments /= slices;\n",
                                 "      moments /= slices;\n      bounce = moments.xyz;\n"};
    const Mutation covered_too = {"light_bounce_trace.hlsli", "uint left = fresh;", "uint left = covered;"};
    const auto moments = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0", {directional_on, moment_out}, &texts_found[6]));
    const auto moments_covered =
        PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0", {directional_on, moment_out, covered_too}, &texts_found[7]));
    if (!moments || !moments_covered) return 3;
    if (!nvidia_question || !turned_question || !shipped_points || !torn_patches || !passes.other_planes[0] || !passes.other_planes[1]
        || std::ranges::count(texts_found, false) != 0) {
      return 3;
    }
    // The gate's bars on the shipped pass itself, below: today's prepare beside today's planes and levels, and the faults planted in the shipped text.
    Passes as_drawn = passes;
    as_drawn.prepare = PixelShader(Compile("light_bounce_prepare.ps_5_0.hlsl", "ps_5_0"));
    const Mutation capped = {"light_bounce_trace.hlsli", "const float radius_texels = LB.radius * BouncePixelsPerMetre(abs(center.position.z)) / LB.scale;",
                             "const float radius_texels = min(LB.radius * BouncePixelsPerMetre(distance) / LB.scale, 0.25f * viewport.y);"};
    const Mutation thick = {"light_bounce_trace.hlsli", "float body = thickness;", "float body = 30.f * thickness;"};
    std::map<std::string, ComPtr<ID3D11PixelShader>> planted;
    for (const auto& [name, change] : {std::pair{"C1 the light at the receiver", EMITTER}, std::pair{"C2 light x 0.8", DARKER}, std::pair{"C5 body x 30", thick},
                                       std::pair{"C6 the reach at most a quarter of the view", capped}, std::pair{"C8 share x 1.01", BRIGHTER}}) {
      bool matched = true;
      planted[name] = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0", {change}, &matched));
      Invalid(planted[name] != nullptr && matched, "source text of %s found and compiled", name);
    }
    if (!as_drawn.prepare || invalid != 0) return 3;
    if (compile_only && !radiosity) {
      std::printf("COMPILED: %d INVALID  [%.0f s]\n", invalid, elapsed());
      return (invalid == 0) ? 0 : 1;
    }
    // NVIDIA's parts of the shipped bounce against NVIDIA's own text on the same prepared scene, as Attila draws it (Back-Face Rejection on).
    // The bars, frozen before the first run: no surface's plane over 0.1 degrees from NVIDIA's; at most 10 of a million texels (frames 0-3)
    // with another bounce than NVIDIA's question gives (its unit vector rounds its own way); each fault over 100 texels.
    const auto conforms = [&](const Prepared& prepared, double radius) {
      const auto own = ReadBack(prepared.shipped_planes);
      const std::array<std::vector<std::array<uint32_t, 4>>, 2> others = {ReadBack(prepared.other_planes[0]), ReadBack(prepared.other_planes[1])};
      std::array<size_t, 2> bits = {};
      std::array<size_t, 2> apart = {};
      std::array<double, 2> widest = {};
      size_t surfaces = 0;
      for (size_t i = 0; i < own.size(); ++i) {
        if (std::bit_cast<float>(own[i][0]) == 1.f) continue;  // the sky: no sample is taken there
        ++surfaces;
        const V3 plane = DecodeNormal(own[i][1]);
        for (size_t form = 0; form < others.size(); ++form) {
          const V3 other = DecodeNormal(others[form][i][1]);
          const V3 difference = plane - other;
          const double degrees = 2 * std::asin(std::min(1.0, 0.5 * std::sqrt(Dot(difference, difference)))) * 180 / PI;
          bits[form] += (own[i][1] != others[form][i][1]) ? 1 : 0;
          apart[form] += (degrees <= 0.1) ? 0 : 1;
          widest[form] = std::max(widest[form], degrees);
        }
      }
      Invalid(surfaces > 0 && apart[0] == 0, "   NVIDIA's planes: %zu of %zu surface texels over 0.1 degrees from her own text's (%zu not the same bits, %.4f degrees at most)", apart[0],
              surfaces, bits[0], widest[0]);
      Invalid(apart[1] > 100, "   CONTROL the side that misses more: %zu texels over 0.1 degrees", apart[1]);
      LightBounceConstants lb = Settings(radius, SHIPPED_BACKFACE.thickness, 32, SHIPPED_BACKFACE.auto_thickness, true);
      std::array<size_t, 2> differ = {};
      size_t texels = 0;
      double largest = 0;
      for (UINT frame = 0; frame < 4; ++frame) {
        lb.frame = static_cast<float>(frame);
        std::array<std::vector<std::array<uint32_t, 4>>, 3> drawn;
        size_t form = 0;
        for (ID3D11PixelShader* const shader : {shipped_published.Get(), nvidia_question.Get(), turned_question.Get()}) {
          SetCamera(prepared.near_plane);
          SetConstants(12, &lb, sizeof(lb));
          Draw(shader, {prepared.traced.rtvs[0].Get()}, TraceViews(prepared, Inputs::SHIPPED_PLANES), TRACE_WIDTH, TRACE_HEIGHT);
          drawn[form++] = ReadBack(prepared.traced);
        }
        texels += drawn[0].size();
        for (size_t i = 0; i < drawn[0].size(); ++i) {
          for (size_t other = 0; other < differ.size(); ++other) differ[other] += (drawn[0][i] != drawn[other + 1][i]) ? 1 : 0;
          for (int c = 0; c < 3; ++c) largest = std::max(largest, std::abs(static_cast<double>(std::bit_cast<float>(drawn[0][i][c])) - std::bit_cast<float>(drawn[1][i][c])));
        }
      }
      Invalid(differ[0] * 100000 <= texels, "   NVIDIA's question: %zu of %zu texels with another bounce than her own text's (by %.6f at most)", differ[0], texels, largest);
      Invalid(differ[1] > 100, "   CONTROL its sign turned: %zu texels differ", differ[1]);
    };
    if (!today || !published || !without_density || !ending || !shipped_today || !shipped_published || !shipped_directional) return 3;
    if (!recorded.empty()) {
      bool found = true;
      const auto with_sky = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0",
                                                {{"light_bounce_trace.hlsli", " || asfloat(t_prepared_geometry.Load(int3(sample_texel, level)).x) == BOUNCE_SKY_DEPTH) continue;",
                                                  ") continue;"}}, &found));
      recorded_camera = ReadFile(recorded + "\\camera.bin");
      const auto light_file = ReadFile(recorded + "\\light.bin");
      const auto normal_file = ReadFile(recorded + "\\normal.bin");
      const auto depth_file = ReadFile(recorded + "\\depth.bin");
      const size_t count = size_t{WIDTH} * HEIGHT;
      if (!with_sky || !found || recorded_camera.size() != 480 || light_file.size() != count * 4 || normal_file.size() != count * 16 || depth_file.size() != count * 4) {
        std::printf("the frame's files are not whole\n");
        return 3;
      }
      const Texture light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, 1, light_file.data());
      const Texture normal = Make(WIDTH, HEIGHT, RGBA32, 1, normal_file.data());
      const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, depth_file.data());
      Views gbuffer = {{40, light.srv.Get()}, {42, normal.srv.Get()}, {45, depth.srv.Get()}};
      ComPtr<ID3D11Texture2D> stencil;
      ComPtr<ID3D11ShaderResourceView> stencil_view;
      if (!plants.empty()) {
        const auto marks = ReadFile(plants);
        if (marks.size() != count) {
          std::printf("%s is not one byte a pixel\n", plants.c_str());
          return 3;
        }
        std::vector<uint32_t> texels(count);
        for (size_t i = 0; i < count; ++i) texels[i] = (marks[i] != 0 ? 0x11u : 0x01u) << 24;
        const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
        const D3D11_SUBRESOURCE_DATA init = {texels.data(), WIDTH * 4, 0};
        D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
        view.Texture2D = {0, 1};
        if (FAILED(device->CreateTexture2D(&desc, &init, &stencil)) || FAILED(device->CreateShaderResourceView(stencil.Get(), &view, &stencil_view))) return 3;
        gbuffer.emplace_back(48, stencil_view.Get());
      }
      const Prepared prepared = PrepareFrom(gbuffer, 0, passes);
      std::vector<size_t> every;  // every trace texel
      std::vector<bool> sky;
      for (const auto& texel : ReadBack(prepared.geometry)) {
        every.push_back(sky.size());
        sky.push_back(std::bit_cast<float>(texel[0]) == 1.f);
      }
      const auto sky_count = static_cast<size_t>(std::count(sky.begin(), sky.end(), true));
      const std::string picture_folder = pictures.empty() ? recorded : pictures;
      const auto keep = [&](const Traced& traced, const std::string& name) {
        // The frames' mean bounce (rgb doubles a trace texel), to look at.
        std::ofstream(picture_folder + "\\" + name + ".bin", std::ios::binary)
            .write(reinterpret_cast<const char*>(traced.mean.data()), static_cast<std::streamsize>(traced.mean.size() * sizeof(traced.mean[0])));
      };
      if (radiosity) {
        // The second layer, the pixel of each texel whose place its depth is (her minify's rule for a level's texel).
        Texture behind_light = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, LEVELS);
        Texture behind = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT, LEVELS);
        const auto behind_light_file = ReadFile(recorded + "\\behind_light.bin");
        const auto behind_normal_file = ReadFile(recorded + "\\behind_normal.bin");
        const auto behind_depth_file = ReadFile(recorded + "\\behind_view_depth.bin");
        const bool two_layers = plants.empty() && behind_light_file.size() == count * 4 && behind_normal_file.size() == count * 4 && behind_depth_file.size() == count * 4;
        if (two_layers) {
          const auto* lights = reinterpret_cast<const uint32_t*>(behind_light_file.data());
          const auto* normals = reinterpret_cast<const std::array<uint16_t, 2>*>(behind_normal_file.data());
          const auto* depths = reinterpret_cast<const float*>(behind_depth_file.data());
          const auto* registers = reinterpret_cast<const std::array<float, 4>*>(recorded_camera.data());
          std::vector<uint32_t> light_texels(size_t{TRACE_WIDTH} * TRACE_HEIGHT);
          std::vector<std::array<uint32_t, 2>> geometry_texels(light_texels.size());
          for (UINT y = 0; y < TRACE_HEIGHT; ++y) {
            for (UINT x = 0; x < TRACE_WIDTH; ++x) {
              const size_t pixel = (size_t{y} * SCALE * WIDTH) + (size_t{x} * SCALE);
              const size_t texel = (size_t{y} * TRACE_WIDTH) + x;
              light_texels[texel] = lights[pixel];
              const double a = HalfToFloat(normals[pixel][0]);
              const double b = HalfToFloat(normals[pixel][1]);
              V3 world = {a, b, 1 - std::abs(a) - std::abs(b)};
              if (world.z < 0) world = {(1 - std::abs(b)) * ((a >= 0) ? 1 : -1), (1 - std::abs(a)) * ((b >= 0) ? 1 : -1), world.z};
              // light_bounce.hlsli BounceViewNormal: the view matrix's columns stand in registers 1 to 3.
              const auto along = [&](int column) { return (world.x * registers[1 + column][0]) + (world.y * registers[1 + column][1]) + (world.z * registers[1 + column][2]); };
              V3 seen = Unit({along(0), along(1), along(2)});
              const double sum = std::abs(seen.x) + std::abs(seen.y) + std::abs(seen.z);
              std::array<double, 2> octahedron = {seen.x / sum, seen.y / sum};
              if (seen.z < 0) {
                octahedron = {(1 - std::abs(seen.y / sum)) * ((seen.x >= 0) ? 1 : -1), (1 - std::abs(seen.x / sum)) * ((seen.y >= 0) ? 1 : -1)};
              }
              const auto unorm = [](double value) { return static_cast<uint32_t>(std::lround(std::clamp((value * 0.5) + 0.5, 0., 1.) * 65535.)); };
              geometry_texels[texel] = {std::bit_cast<uint32_t>(depths[pixel]), unorm(octahedron[0]) | (unorm(octahedron[1]) << 16)};
            }
          }
          context->UpdateSubresource(behind_light.texture.Get(), 0, nullptr, light_texels.data(), TRACE_WIDTH * 4, 0);
          context->UpdateSubresource(behind.texture.Get(), 0, nullptr, geometry_texels.data(), TRACE_WIDTH * 8, 0);
          SetCamera(prepared.near_plane);
          const LightBounceConstants lb = Settings(20, THICKNESS, 32, false, false);
          SetConstants(12, &lb, sizeof(lb));
          for (UINT level = 1; level < LEVELS; ++level) {
            Draw(passes.shipped_levels.Get(), {behind_light.rtvs[level].Get(), behind.rtvs[level].Get()},
                 {{46, behind_light.level_srvs[level - 1].Get()}, {47, behind.level_srvs[level - 1].Get()}}, std::max(TRACE_WIDTH >> level, 1u),
                 std::max(TRACE_HEIGHT >> level, 1u));
          }
        }
        struct Form {
          std::string name;
          ComPtr<ID3D11PixelShader> shader;
          double radius;
          Views views;
          bool open = false;  // writes the open share too
        };
        const char* const HERS = "..\\..\\..\\test\\nvidia_deep_gbuffer_radiosity.ps_5_0.hlsl";
        const auto set_to = [](const char* name, int from, int to) {
          return Mutation{"nvidia_deep_gbuffer_radiosity.ps_5_0.hlsl", std::format("static const int {} = {};", name, from), std::format("static const int {} = {};", name, to)};
        };
        // The taps' own direction from the depth, as the shipped question takes it, or the G-buffer's normal (both papers' text).
        const Views planes = TraceViews(prepared, Inputs::SHIPPED_PLANES);
        const Views stored = TraceViews(prepared, Inputs::SHIPPED_LEVELS);
        const auto with_behind = [&](Views views) {
          views.emplace_back(50, behind_light.srv.Get());
          views.emplace_back(51, behind.srv.Get());
          return views;
        };
        std::vector<Form> forms;
        bool whole = true;
        if (plants.empty()) {
          forms = {{"vbgi", shipped_published, 20, planes}, {"vbgi_points", shipped_points, 20, planes}, {"vbgi_stored", shipped_published, 20, stored}};
        } else {
          const Mutation as_deep = {"light_bounce_trace.hlsli", "if (leaf) body *= 0.17f", "if (false) body *= 0.17f"};
          const Mutation own_too = {"light_bounce_trace.hlsli", "center.lit_alike && abs(", "false && abs("};
          const std::vector<std::pair<const char*, std::vector<Mutation>>> leaf_forms = {
              {"thin", {}},
              {"no_own", {as_deep}},
              {"today", {{"light_bounce_trace.hlsli", "const bool leaf = LB.backface > 0.f && source.lit_alike;", "const bool leaf = false;"}}},
              {"whole", {as_deep, own_too}},
              {"all", {own_too}},
              {"up", {{"light_bounce_trace.hlsli", "dot(front, center_face)", "dot(front, normal)"}}},
              {"turned", {{"light_bounce_trace.hlsli", "if (dot(front, source.normal) > 0.f) source.normal", "if (dot(front, source.normal) < 0.f) source.normal"}}},
          };
          for (const auto& [name, changes] : leaf_forms) {
            bool matched = true;
            const auto shader = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0", changes, &matched));
            whole = whole && shader != nullptr && matched;
            forms.push_back({name, shader, 20, planes});
          }
          const Mutation no_leaf = {"light_bounce_trace.hlsli", "const bool leaf = source.lit_alike;", "const bool leaf = false;"};
          for (const auto& [name, changes] : {std::pair<const char*, std::vector<Mutation>>{"one", {}}, {"one_no_own", {as_deep}}, {"one_no_leaf", {no_leaf}}}) {
            bool matched = true;
            const auto shader = PixelShader(Compile("light_bounce_trace_open.ps_5_0.hlsl", "ps_5_0", changes, &matched));
            whole = whole && shader != nullptr && matched;
            forms.push_back({name, shader, 20, planes, true});
          }
        }
        const auto hers = [&](const std::string& name, const std::vector<Mutation>& changes, double radius, Views views) {
          bool matched = true;
          const auto shader = PixelShader(Compile(HERS, "ps_5_0", changes, &matched));
          whole = whole && shader != nullptr && matched;
          forms.push_back({name, shader, radius, std::move(views)});
        };
        for (int layers = 1; plants.empty() && layers <= (two_layers ? 2 : 1); ++layers) {
          std::vector<Mutation> changes;
          if (layers == 2) changes.push_back(set_to("LAYERS", 1, 2));
          for (const auto& [text, radius] : {std::pair{"2", 2.}, std::pair{"7", 7.4}, std::pair{"20", 20.}}) {
            const std::string name = std::format("hers{}_r{}", layers, text);
            const Views views = (layers == 2) ? with_behind(planes) : planes;
            hers(name, changes, radius, views);
            // As many taps as fit into the other paper's time are chosen by the judge from these (the most the paper's Listing 3 has turns for).
            auto more = changes;
            more.push_back(set_to("NUM_SAMPLES", 30, 98));
            more.push_back(set_to("NUM_SPIRAL_TURNS", 11, 27));
            hers(name + "_98", more, radius, views);
            hers(name + "_stored", changes, radius, (layers == 2) ? with_behind(stored) : stored);
            auto demo = changes;
            demo.push_back(set_to("DEMO", 0, 1));
            hers(name + "_demo", demo, radius, views);
          }
        }
        if (!whole || compile_only) return whole ? 0 : 3;
        SetCamera(prepared.near_plane);
        const auto constants = [](double radius, UINT frame) {
          LightBounceConstants lb = Settings(radius, SHIPPED_BACKFACE.thickness, 32, SHIPPED_BACKFACE.auto_thickness, true);
          lb.frame = static_cast<float>(frame);
          SetConstants(12, &lb, sizeof(lb));
        };
        if (timed_rounds > 0) {
          D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
          ComPtr<ID3D11Query> disjoint;
          ComPtr<ID3D11Query> begin;
          ComPtr<ID3D11Query> end;
          device->CreateQuery(&query_desc, &disjoint);
          query_desc.Query = D3D11_QUERY_TIMESTAMP;
          device->CreateQuery(&query_desc, &begin);
          device->CreateQuery(&query_desc, &end);
          std::vector<std::vector<double>> milliseconds(forms.size());
          for (int round = -8; round < timed_rounds; ++round) {
            for (size_t i = 0; i < forms.size(); ++i) {
              constants(forms[i].radius, static_cast<UINT>(round + 8) % 64);
              context->Begin(disjoint.Get());
              context->End(begin.Get());
              Draw(forms[i].shader.Get(), {prepared.traced.rtvs[0].Get()}, forms[i].views, TRACE_WIDTH, TRACE_HEIGHT);
              context->End(end.Get());
              context->End(disjoint.Get());
              D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
              UINT64 first = 0;
              UINT64 last = 0;
              while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) != S_OK) Sleep(0);
              while (context->GetData(begin.Get(), &first, sizeof(first), 0) != S_OK) Sleep(0);
              while (context->GetData(end.Get(), &last, sizeof(last), 0) != S_OK) Sleep(0);
              if (round >= 0 && !clock.Disjoint) milliseconds[i].push_back(1000. * static_cast<double>(last - first) / static_cast<double>(clock.Frequency));
            }
          }
          for (size_t i = 0; i < forms.size(); ++i) {
            std::ranges::sort(milliseconds[i]);
            if (!milliseconds[i].empty()) std::printf("@time %s %.4f %.4f %.4f\n", forms[i].name.c_str(), milliseconds[i][milliseconds[i].size() / 2], milliseconds[i].front(), milliseconds[i].back());
          }
          return 0;
        }
        const auto write = [&](const std::string& name, const void* data, size_t bytes) {
          std::ofstream(picture_folder + "\\" + name + ".bin", std::ios::binary).write(static_cast<const char*>(data), static_cast<std::streamsize>(bytes));
        };
        // The second writing's inputs, and one raw frame of hers with its planted fault.
        const auto level_files = [&](const std::string& name, const Texture& texture) {
          for (UINT level = 0; level < LEVELS; ++level) {
            Texture one = Make(std::max(TRACE_WIDTH >> level, 1u), std::max(TRACE_HEIGHT >> level, 1u), texture.format);
            context->CopySubresourceRegion(one.texture.Get(), 0, 0, 0, 0, texture.texture.Get(), level, nullptr);
            const auto texels = ReadBack(one);
            write(std::format("raw_{}_{}", name, level), texels.data(), texels.size() * sizeof(texels[0]));
          }
        };
        if (plants.empty()) {
          level_files("light", prepared.shipped_light);
          level_files("planes", prepared.shipped_planes);
          level_files("receiver", prepared.geometry);
        }
        if (two_layers) {
          level_files("behind_light", behind_light);
          level_files("behind", behind);
        }
        const Texture raw = Make(TRACE_WIDTH, TRACE_HEIGHT, RGBA32);
        for (int layers = 1; plants.empty() && layers <= (two_layers ? 2 : 1); ++layers) {
          for (const bool fault : {false, true}) {
            std::vector<Mutation> changes = {set_to("RAW", 0, 1)};
            if (layers == 2) changes.push_back(set_to("LAYERS", 1, 2));
            if (fault) changes.push_back(set_to("LOG_MAX_OFFSET", 4, 3));
            const auto shader = PixelShader(Compile(HERS, "ps_5_0", changes));
            if (!shader) return 3;
            constants(7.4, 5);
            Draw(shader.Get(), {raw.rtvs[0].Get()}, (layers == 2) ? with_behind(planes) : planes, TRACE_WIDTH, TRACE_HEIGHT);
            const auto texels = ReadBack(raw);
            write(std::format("raw_hers{}{}", layers, fault ? "_fault" : ""), texels.data(), texels.size() * sizeof(texels[0]));
          }
        }
        const Texture open_share = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32_FLOAT);
        for (const Form& form : forms) {
          std::vector<double> open(form.open ? sky.size() : 0);
          std::vector<std::array<double, 3>> mean(sky.size());
          std::vector<double> squares(sky.size());
          bool finite = true;
          for (UINT frame = 0; frame < frames; ++frame) {
            constants(form.radius, frame);
            std::vector<ID3D11RenderTargetView*> targets = {prepared.traced.rtvs[0].Get()};
            if (form.open) targets.insert(targets.end(), {nullptr, nullptr, open_share.rtvs[0].Get()});
            Draw(form.shader.Get(), targets, form.views, TRACE_WIDTH, TRACE_HEIGHT);
            if (form.open) {
              const auto shares = ReadBack(open_share);
              for (size_t i = 0; i < shares.size(); ++i) open[i] += static_cast<double>(std::bit_cast<float>(shares[i][0])) / frames;
            }
            const auto texels = ReadBack(prepared.traced);
            for (size_t i = 0; i < texels.size(); ++i) {
              std::array<double, 3> bounce = {};
              for (int c = 0; c < 3; ++c) {
                bounce[c] = std::bit_cast<float>(texels[i][c]);
                finite = finite && std::isfinite(bounce[c]);
                mean[i][c] += bounce[c] / frames;
              }
              const double luminance = Luminance(bounce[0], bounce[1], bounce[2]);
              squares[i] += luminance * luminance / frames;
            }
          }
          double light_sum = 0;
          for (size_t i = 0; i < mean.size(); ++i) {
            const double luminance = Luminance(mean[i][0], mean[i][1], mean[i][2]);
            squares[i] = std::sqrt(std::max(0., squares[i] - (luminance * luminance)) * frames / (frames - 1.));
            light_sum += luminance;
          }
          write(form.name, mean.data(), mean.size() * sizeof(mean[0]));
          write(form.name + "_noise", squares.data(), squares.size() * sizeof(double));
          if (form.open) write(form.name + "_open", open.data(), open.size() * sizeof(double));
          Invalid(finite, "   %s: mean bounce %.5f, every texel of every frame finite", form.name.c_str(), light_sum / static_cast<double>(mean.size()));
        }
        return 0;
      }
      if (!dense) {
        std::printf("%s, radius 20 m, %s:\n", recorded.c_str(), SHIPPED_BACKFACE.name);
        conforms(prepared, 20);
        if (!pictures.empty()) {
          // As Attila draws it, and the two planted faults the judges must refuse (the points in a room, the torn patches at a bush).
          for (const auto& [name, shader] : {std::pair{"nvidia", shipped_published.Get()}, std::pair{"point", shipped_points.Get()}, std::pair{"torn", torn_patches.Get()},
                                              std::pair{"moments", moments.Get()}, std::pair{"moments_covered", moments_covered.Get()}}) {
            keep(Trace(prepared, passes, shader, Inputs::SHIPPED_PLANES, Settings(20, SHIPPED_BACKFACE.thickness, 32, SHIPPED_BACKFACE.auto_thickness, true), every), name);
          }
        }
      }
      if (dense && timed_rounds > 0) {
        D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
        ComPtr<ID3D11Query> disjoint;
        ComPtr<ID3D11Query> begin;
        ComPtr<ID3D11Query> end;
        if (FAILED(device->CreateQuery(&query_desc, &disjoint))) return 3;
        query_desc.Query = D3D11_QUERY_TIMESTAMP;
        if (FAILED(device->CreateQuery(&query_desc, &begin)) || FAILED(device->CreateQuery(&query_desc, &end))) return 3;
        SetCamera(prepared.near_plane);
        struct Timed {
          std::string name;
          ID3D11PixelShader* shader;
          Views views;
          UINT steps;
          bool backface;
          ID3D11RenderTargetView* target;
          std::vector<double> milliseconds;
        };
        std::vector<Timed> timed;
        for (size_t i = 0; i < dense_runs.size(); ++i) {
          const Arm& arm = dense_arms[dense_runs[i].first];
          timed.push_back({arm.name + ", " + LIGHT_FORM_NAMES[static_cast<int>(dense_lights[i])], arm.shader.Get(), TraceViews(prepared, arm.inputs, dense_lights[i]), dense_runs[i].second,
                           SHIPPED.backface, prepared.traced.rtvs[0].Get()});
        }
        // Back-Face Rejection's cost: the shipped trace without it, with it by the G-buffer's normals (no other pass) and by the planes,
        // whose pass comes beside it (their levels take the place of the geometry's).
        const auto shipped_trace = [&](const char* name, Inputs inputs, bool backface) {
          timed.push_back({name, shipped_published.Get(), TraceViews(prepared, inputs), 32, backface, prepared.traced.rtvs[0].Get()});
        };
        shipped_trace("shipped, rejection off", Inputs::SHIPPED_LEVELS, false);
        shipped_trace("shipped, by the G-buffer", Inputs::SHIPPED_LEVELS, true);
        shipped_trace("shipped, by the planes", Inputs::SHIPPED_PLANES, true);
        timed.push_back({"its samples as points", shipped_points.Get(), TraceViews(prepared, Inputs::SHIPPED_PLANES), 32, true, prepared.traced.rtvs[0].Get()});
        const Texture planes_target = Make(TRACE_WIDTH, TRACE_HEIGHT, DXGI_FORMAT_R32G32_UINT);
        timed.push_back({"the planes' own pass", passes.shipped_planes.Get(), {{40, light.srv.Get()}, {42, normal.srv.Get()}, {45, depth.srv.Get()}}, 32, true, planes_target.rtvs[0].Get()});
        for (int round = -8; round < timed_rounds; ++round) {
          for (Timed& one : timed) {
            LightBounceConstants lb = Settings(20, SHIPPED.thickness, one.steps, SHIPPED.auto_thickness, one.backface);
            lb.frame = static_cast<float>((round + 8) % 64);
            SetConstants(12, &lb, sizeof(lb));
            context->Begin(disjoint.Get());
            context->End(begin.Get());
            Draw(one.shader, {one.target}, one.views, TRACE_WIDTH, TRACE_HEIGHT);
            context->End(end.Get());
            context->End(disjoint.Get());
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
            UINT64 ticks[2] = {};
            while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) == S_FALSE) std::this_thread::yield();
            while (context->GetData(begin.Get(), &ticks[0], sizeof(ticks[0]), 0) == S_FALSE) std::this_thread::yield();
            while (context->GetData(end.Get(), &ticks[1], sizeof(ticks[1]), 0) == S_FALSE) std::this_thread::yield();
            if (round >= 0 && !clock.Disjoint) one.milliseconds.push_back(1000.0 * static_cast<double>(ticks[1] - ticks[0]) / static_cast<double>(clock.Frequency));
          }
        }
        for (Timed& one : timed) {
          auto& times = one.milliseconds;
          if (times.empty()) return 3;
          std::sort(times.begin(), times.end());
          std::printf("%-40s %3u steps: draw median %.4f ms, lowest %.4f, highest %.4f over %zu rounds\n", one.name.c_str(), one.steps, times[times.size() / 2], times.front(), times.back(),
                      times.size());
        }
        return 0;
      }
      if (dense) {
        std::erase_if(every, [&](size_t i) { return sky[i]; });
        if (light_forms) {
          const std::vector<int> surfaces(every.size(), 0);
          for (const Config& config : {SHIPPED, OFF_OFF}) {
            std::printf("\n== %s, radius 20 m, %s: %zu texels\n", recorded.substr(recorded.find_last_of("\\/") + 1).c_str(), config.name, every.size());
            const auto lit = [&](size_t arm, UINT steps, LightForm form) {
              WaitQuiet();
              return Trace(prepared, passes, dense_arms[arm].shader.Get(), dense_arms[arm].inputs,
                           Settings(20, config.thickness, steps, config.auto_thickness, config.backface), every, form);
            };
            // The mean bounce of one arm, float rgb a trace texel (the sky's 0), with the shipped settings.
            const auto picture = [&](const Traced& traced, const std::string& name) {
              if (pictures.empty() || config.name != SHIPPED.name) return;
              std::vector<std::array<float, 3>> grid(sky.size());
              for (size_t k = 0; k < every.size(); ++k) {
                for (int c = 0; c < 3; ++c) grid[every[k]][c] = static_cast<float>(traced.mean[k][c]);
              }
              std::ofstream(pictures + "\\" + name + ".bin", std::ios::binary)
                  .write(reinterpret_cast<const char*>(grid.data()), static_cast<std::streamsize>(grid.size() * sizeof(grid[0])));
            };
            const UINT cycle = frames;
            frames = 16;
            // The light of level 0: the mean of its 4 x 4 pixels, and one pixel's.
            const Traced marched = lit(8, 1024, LightForm::MEAN);
            picture(marched, "reference_mean");
            const auto mean_light = Lum(marched.mean);
            const auto pixel_light = Lum(lit(8, 1024, LightForm::PICKED).mean);
            frames = cycle;
            const Score references = Compare(pixel_light, mean_light, surfaces);
            std::printf("   the full-detail march, one pixel's light against the mean's: bias %+.4f L1 %.4f\n", references.bias, references.error);
            for (const auto& [arm, steps] : std::vector<std::pair<size_t, UINT>>{{11, 32}, {10, 32}, {6, 32}, {0, 32}}) {
              for (const LightForm form : {LightForm::MEAN, LightForm::PICKED, LightForm::LEVELS_PICKED}) {
                const Traced traced = lit(arm, steps, form);
                const auto values = Lum(traced.mean);
                const Score mean = Compare(values, mean_light, surfaces);
                const Score pixel = Compare(values, pixel_light, surfaces);
                std::printf("   %-22s %-34s against full detail, mean light: bias %+.4f L1 %.4f | one pixel's light: %+.4f %.4f | half cycles %.4f\n",
                            dense_arms[arm].name.c_str(), LIGHT_FORM_NAMES[static_cast<int>(form)], mean.bias, mean.error, pixel.bias, pixel.error,
                            Compare(traced.first_half, traced.second_half, surfaces).error);
                const std::string file = (arm == 0) ? "today" : ((arm == 6) ? "published" : ((arm == 10) ? "own_texel" : "own_texel_2"));
                if (form != LightForm::PICKED) picture(traced, file + ((form == LightForm::MEAN) ? "_mean" : "_texel"));
              }
            }
            std::printf("   [%.0f s]\n", elapsed());
          }
          return (invalid == 0) ? 0 : 1;
        }
        against_dense(prepared, recorded.c_str(), 20.f, every, nullptr);
        return 0;
      }
      for (const Config& config : {SHIPPED, OFF_OFF}) {
        const LightBounceConstants lb = Settings(20, config.thickness, 32, config.auto_thickness, config.backface);
        std::printf("%s, radius 20 m, %s, frames 0-%u: %zu of %zu texels sky\n", recorded.c_str(), config.name, frames - 1, sky_count, sky.size());
        const Traced before = Trace(prepared, passes, shipped_today.Get(), Inputs::TODAY, lb, every);
        double before_mean = 0;
        double published_mean = 0;
        for (const auto& [name, shader] : {std::pair{"today's reach", shipped_today.Get()}, std::pair{"the published reach", shipped_published.Get()},
                                           std::pair{"  (information) with the sky as a light", with_sky.Get()}}) {
          const Traced traced = Trace(prepared, passes, shader, Inputs::TODAY, lb, every);
          if (config.name == SHIPPED.name) {
            keep(traced, (shader == shipped_today.Get()) ? "bounce_today" : ((shader == shipped_published.Get()) ? "bounce_published" : "bounce_with_sky"));
          }
          size_t sky_differs = 0;
          std::vector<double> luminance;
          for (size_t i = 0; i < every.size(); ++i) {
            if (sky[i]) {
              sky_differs += (traced.mean[i] != before.mean[i]) ? 1 : 0;
            } else {
              luminance.push_back(Luminance(traced.mean[i][0], traced.mean[i][1], traced.mean[i][2]));
            }
          }
          std::sort(luminance.begin(), luminance.end());
          const double mean = std::accumulate(luminance.begin(), luminance.end(), 0.0) / static_cast<double>(luminance.size());
          if (shader == shipped_today.Get()) before_mean = mean;
          std::printf("   %-40s surfaces' mean bounce %.4f (x %.3f of today's), median %.4f, p99 %.3f, largest %.3f\n", name, mean, mean / before_mean,
                      luminance[luminance.size() / 2], luminance[luminance.size() * 99 / 100], luminance.back());
          if (shader == shipped_published.Get()) published_mean = mean;
          if (shader == with_sky.Get()) {
            Invalid(mean != published_mean, "   CONTROL with the sky as a light the published reach must differ (else its sky test is gone)");
            continue;
          }
          Invalid(traced.finite, "   [S-1] every texel of every frame finite");
          Invalid(sky_count > 0 && sky_differs == 0, "   [S-1] the sky's texels as with today's reach: %zu differ", sky_differs);
        }
      }
      std::printf("\nFRAME %s: %d INVALID  [%.0f s]\n", (invalid == 0) ? "VALID" : "NOT VALID", invalid, elapsed());
      return (invalid == 0) ? 0 : 1;
    }
    std::vector<Geometry> rooms = four;
    rooms.push_back({.name = "room x5 r20, normals leaning 20 degrees away", .size = 5, .radius = 20, .lean = 20 * PI / 180});
    for (const Geometry& room : rooms) {
      const Scene scene = Build(room);
      const Prepared prepared = Prepare(scene, LightSet::NORMAL, room, passes);
      for (const Config& config : {SHIPPED, SHIPPED_BACKFACE, OFF_OFF}) {
        const LightBounceConstants lb = Settings(room.radius, config.thickness, 32, config.auto_thickness, config.backface);
        LightBounceConstants directional = lb;
        directional.directional = 1.f;
        // Texels that differ over frames 0-3.
        const auto differing = [&](const ComPtr<ID3D11PixelShader>& first, const ComPtr<ID3D11PixelShader>& second, const LightBounceConstants& second_lb) {
          size_t count = 0;
          for (UINT frame = 0; frame < 4; ++frame) {
            const auto one = trace_frame(prepared, first.Get(), Inputs::TODAY, lb, frame);
            const auto other = trace_frame(prepared, second.Get(), Inputs::TODAY, second_lb, frame);
            for (size_t i = 0; i < one.size(); ++i) count += (one[i] != other[i]) ? 1 : 0;
          }
          return count;
        };
        const size_t reach = differing(published, shipped_points, lb);
        const size_t old = differing(today, shipped_today, lb);
        const size_t control = differing(today, shipped_points, lb);
        const size_t patches = differing(published, shipped_published, lb);
        std::printf("%s, %s:\n", room.name.c_str(), config.name);
        Invalid(reach == 0, "   the shipped screen reach, its samples as points, against F1 + P with the step count that grows with the reach: %zu texels differ", reach);
        Invalid(patches > 0, "   CONTROL with their patches it must differ: %zu texels", patches);
        Invalid(old == 0, "   the shipped trace without it against C0: %zu texels differ", old);
        Invalid(control > 0, "   CONTROL the shipped screen reach against C0 must differ: %zu texels", control);
        if (room.lean > 0) {
          const size_t old_turned = differing(today_turned, shipped_today, lb);
          const size_t reach_turned = differing(published_turned, shipped_points, lb);
          Invalid(old_turned > 0 && reach_turned > 0, "   CONTROL both against the snapshot's receiver, its normal turned to the camera, must differ: %zu and %zu texels", old_turned, reach_turned);
        }
        const size_t fixed_count = differing(without_density, shipped_points, lb);
        Invalid(fixed_count > 0, "   CONTROL the shipped screen reach against F1 + P with a fixed count must differ: %zu texels", fixed_count);
        // A room without leaning normals has every surface facing every other one: both tests let all of its light through there.
        if (room.lean > 0) {
          const size_t sectors = differing(by_sectors, shipped_points, lb);
          Invalid((sectors > 0) == config.backface, "   CONTROL it against the question asked sector by sector: %zu texels differ (with the rejection it must, without it none may)", sectors);
        }
        // At 128 samples the near surfaces ask for more than the 256 a side may take (at the default 32 none here does).
        LightBounceConstants most = lb;
        most.steps = 128.f;
        size_t at_cap = 0;
        for (UINT frame = 0; frame < 4; ++frame) {
          const auto one = trace_frame(prepared, published.Get(), Inputs::TODAY, most, frame);
          const auto other = trace_frame(prepared, shipped_points.Get(), Inputs::TODAY, most, frame);
          for (size_t i = 0; i < one.size(); ++i) at_cap += (one[i] != other[i]) ? 1 : 0;
        }
        Invalid(at_cap == 0, "   the same at 128 samples, where the count reaches its cap: %zu texels differ", at_cap);
        std::printf("   (information) the directional entry's bounce against it: %zu texels differ; the slices that end off the view: %zu\n",
                    differing(published, shipped_directional, directional), differing(published, ending, lb));
        // The shipped trace with its levels, as the host binds them, against the test's own form with one texel's light in the levels.
        const auto against = [&](const ComPtr<ID3D11PixelShader>& form, Inputs form_inputs, const ComPtr<ID3D11PixelShader>& entry, Inputs entry_inputs,
                                 const LightBounceConstants& entry_lb, double* largest) {
          size_t count = 0;
          *largest = 0;
          for (UINT frame = 0; frame < 4; ++frame) {
            const auto one = trace_frame(prepared, form.Get(), form_inputs, lb, frame, LightForm::LEVELS_PICKED);
            const auto other = trace_frame(prepared, entry.Get(), entry_inputs, entry_lb, frame);
            for (size_t i = 0; i < one.size(); ++i) {
              count += (one[i] != other[i]) ? 1 : 0;
              for (int c = 0; c < 3; ++c) *largest = std::max(*largest, std::abs(static_cast<double>(std::bit_cast<float>(one[i][c])) - std::bit_cast<float>(other[i][c])));
            }
          }
          return count;
        };
        double largest = 0;
        const size_t drawn = against(published, Inputs::TODAY, shipped_points, Inputs::SHIPPED_LEVELS, lb, &largest);
        Invalid(drawn == 0, "   the shipped screen reach with its levels against F1 + P, density with one texel's light: %zu texels differ, by %.6f at most", drawn, largest);
        const size_t mean_levels = against(published, Inputs::TODAY, shipped_points, Inputs::TODAY, lb, &largest);
        Invalid(mean_levels > 0, "   CONTROL it with today's levels must differ: %zu texels", mean_levels);
        const auto test_planes = ReadBack(prepared.plane_geometry);
        const auto shipped_planes = ReadBack(prepared.shipped_planes);
        size_t planes_apart = 0;
        for (size_t i = 0; i < test_planes.size(); ++i) planes_apart += (test_planes[i] != shipped_planes[i]) ? 1 : 0;
        std::printf("   (information) the planes themselves, the shipped against the test's own: %zu texels differ\n", planes_apart);
        // Back-Face Rejection by the planes (light_bounce.hpp's form), and by the G-buffer's normals (SHIPPED_LEVELS above, with it on in one
        // of these settings).
        const size_t faces = against(by_planes, Inputs::PLANE, shipped_points, Inputs::SHIPPED_PLANES, lb, &largest);
        Invalid(faces == 0, "   the shipped screen reach on the planes against F1 + P, density with a sample's normal its plane's: %zu texels differ, by %.6f at most", faces, largest);
        if (room.lean > 0) {
          const size_t stored = against(published, Inputs::TODAY, shipped_points, Inputs::SHIPPED_PLANES, lb, &largest);
          Invalid((stored > 0) == config.backface, "   CONTROL it against the G-buffer's normals: %zu texels differ (with the rejection it must, without it none may)", stored);
        }
      }
      conforms(prepared, room.radius);
      if (room.lean == 0) continue;
      // The texels whose normal faces away from the camera. The exact light there: from the room's planes, that against Lambert's formula
      // (0.5 % / 5 %), then from the depth buffer. With the turn both lose most of it, over the depth buffer all, and Compare leaves out
      // what is under 1 % of the largest: how the fault stayed unseen.
      const Reference all = MakeReference(room, scene, prepared, 7);
      std::vector<size_t> away;
      std::vector<double> formula;
      for (size_t k = 0; k < all.texels.size(); ++k) {
        const size_t texel = all.texels[k];
        const auto x = static_cast<UINT>(texel % TRACE_WIDTH) * SCALE;
        const auto y = static_cast<UINT>(texel / TRACE_WIDTH) * SCALE;
        const V3 place = Position(x, y, scene.depth[(size_t{y} * WIDTH) + x]);
        if (Dot(prepared.cpu_normal[texel], place) <= 0) continue;
        away.push_back(texel);
        formula.push_back(RoomFormula(room, place, prepared.cpu_normal[texel], all.surface[k], NORMAL_LUMINANCE));
      }
      const auto mean = [](const std::vector<double>& values) { return std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(std::max<size_t>(values.size(), 1)); };
      // The room's surfaces all face its inside: with the rejection by their planes the light is the front-facing exact one, and leaning
      // normals take some of it away.
      {
        const std::vector<double> front = Values(all, DISK_VIS, true, NORMAL_LUMINANCE);
        const LightBounceConstants lb = Settings(room.radius, SHIPPED_BACKFACE.thickness, 32, SHIPPED_BACKFACE.auto_thickness, true);
        const auto score = [&](const ComPtr<ID3D11PixelShader>& shader, Inputs inputs) {
          return Compare(Lum(Trace(prepared, passes, shader.Get(), inputs, lb, all.texels).mean), front, all.surface);
        };
        const Score planes = score(shipped_published, Inputs::SHIPPED_PLANES);
        const Score stored = score(shipped_points, Inputs::SHIPPED_LEVELS);
        Invalid(planes.error < stored.error, "   %s: Back-Face Rejection by the planes: error %.4f (bias %+.4f), under the G-buffer's normals' %.4f (%+.4f)", room.name.c_str(),
                planes.error, planes.bias, stored.error, stored.bias);
      }
      const Reference there = MakeReference(room, scene, prepared, 7, REFERENCE_STRIDE, 16384, {0, TRACE_WIDTH}, &away);
      const std::vector<double> right = Values(there, DISK_VIS, false, NORMAL_LUMINANCE);
      const double everywhere = mean(Values(all, DISK_VIS, false, NORMAL_LUMINANCE));
      std::printf("%s: %zu of %zu texels hold a normal that faces away from the camera\n", room.name.c_str(), away.size(), all.texels.size());
      Invalid(away.size() >= 100 && mean(right) >= 0.1 * everywhere, "   the exact light there: %.4f, everywhere %.4f (at least a tenth of it)", mean(right), everywhere);
      const std::vector<int> surfaces(away.size(), 0);
      for (const bool turned : {false, true}) {
        const Score score = Compare(Values(turned ? MakeReference(room, scene, prepared, 7, REFERENCE_STRIDE, 16384, {0, TRACE_WIDTH}, &away, true) : there,
                                           OPEN_VIS, false, NORMAL_LUMINANCE), formula, surfaces);
        const bool agrees = std::abs(score.bias) <= 0.005 && score.error <= 0.05;
        Invalid(agrees != turned, turned ? "   CONTROL with the normal turned to the camera it must not: bias %+.4f, error %.4f"
                                         : "   Lambert's formula agrees with it (no radius): bias %+.4f (0.5 %%), error %.4f (5 %%)", score.bias, score.error);
      }
      const View view = RoomView(scene);
      for (const bool turned : {false, true}) {
        std::vector<double> rays;
        for (const auto& value : SurfaceLight(view, away, room.radius, 8192, 0, turned)) rays.push_back(Luminance(value[0][0], value[0][1], value[0][2]));
        const Score score = Compare(rays, right, surfaces);
        const bool agrees = std::abs(score.bias) <= 0.02 && score.error <= 0.05;
        Invalid(agrees != turned, turned ? "   CONTROL with its normal turned to the camera it must not: bias %+.4f, error %.4f"
                                         : "   the exact light over the depth buffer agrees: bias %+.4f (2 %%), error %.4f (5 %%)", score.bias, score.error);
      }
      for (const Config& config : {SHIPPED, OFF_OFF}) {
        const LightBounceConstants lb = Settings(room.radius, config.thickness, 32, config.auto_thickness, config.backface);
        const auto against_right = [&](const ComPtr<ID3D11PixelShader>& shader, Inputs inputs, LightForm form) {
          return Compare(Lum(Trace(prepared, passes, shader.Get(), inputs, lb, away, form).mean), right, surfaces);
        };
        struct Entry {
          const char* name;
          Score shipped;
          Score turned;
        };
        for (const Entry& entry : {Entry{"today's form", against_right(shipped_today, Inputs::TODAY, LightForm::MEAN), against_right(today_turned, Inputs::TODAY, LightForm::MEAN)},
                                   Entry{"the screen reach", against_right(shipped_published, Inputs::SHIPPED_PLANES, LightForm::MEAN), against_right(published_turned, Inputs::TODAY, LightForm::LEVELS_PICKED)}}) {
          Invalid(entry.shipped.error < 0.5 * entry.turned.error, "   %s, %s: error %.4f (bias %+.4f), under half of it with the normal turned to the camera, %.4f (%+.4f)", entry.name,
                  config.name, entry.shipped.error, entry.shipped.bias, entry.turned.error, entry.turned.bias);
        }
      }
    }
    // The bars of R-1959's gate (d_r1959_vbgi_1217 sec. 6, frozen before any data), asked of the pass as Attila draws it: this folder's
    // prepare, planes, levels and screen reach in the gate's rooms, against the exact light of what the camera shows within the reach.
    // NVIDIA room: none can ask it. Her pictures hold all of the light, also from what the camera does not see, and this pass sees the
    // picture alone (in these rooms the light no radius cuts is 20 to 109 % more). A cell that misses a bar is INVALID; no bar moves.
    //   G1 the light within 10 %, G2 the mean error at most 20 %, G3 finite, G4 each surface (100 texels or more) within 12 %, G6 no texel of any frame over the brightest light
    //   G5 (one surface lit alone) none lights itself by more than 0.2 %; G7 (all white) G1, and no mean over 1.001
    {
      const auto cell = [&](const char* what, const Prepared& prepared, const Reference& reference, double radius, const Config& config, bool white, ID3D11PixelShader* shader, Inputs inputs, bool holds) {
        WaitQuiet();
        const Traced traced = Trace(prepared, passes, shader, inputs, Settings(radius, config.thickness, 32, config.auto_thickness, config.backface), reference.texels);
        const auto light = Lum(traced.mean);
        const auto exact = Values(reference, DISK_VIS, config.backface, white ? WHITE_LUMINANCE : NORMAL_LUMINANCE);
        const Score all = Compare(light, exact, reference.surface);
        std::string missed = (std::abs(all.bias) <= 0.10) ? "" : " G1";
        std::string surfaces;
        if (white) {
          if (traced.largest_mean > 1.001) missed += " G7";
        } else {
          if (all.error > 0.20) missed += " G2";
          bool each = true;
          for (const int surface : GATED_SURFACES) {
            const Score one = Compare(light, exact, reference.surface, surface);
            each = each && (one.texels < 100 || std::abs(one.bias) <= 0.12);
            surfaces += std::format(" {} {:+.3f}", SURFACE_NAMES[surface], one.bias);
          }
          if (!each) missed += " G4";
          bool under = true;
          for (int c = 0; c < 3; ++c) under = under && traced.peak[c] <= prepared.light_max[c] * 1.001f;
          if (!under) missed += " G6";
        }
        if (!traced.finite) missed += " G3";
        Invalid(missed.empty() == holds, "   %s%s, %s: bias %+.4f, error %.4f,%s largest mean %.4f; misses%s", holds ? "" : "CONTROL ", what, config.name, all.bias, all.error, surfaces.c_str(),
                traced.largest_mean, missed.empty() ? " none" : missed.c_str());
      };
      const auto drawn = shipped_published.Get();
      std::vector<Geometry> asked = four;
      for (const size_t base : {size_t{0}, size_t{2}}) {
        asked.push_back(four[base]);
        asked.back().name += ", normals tilted", asked.back().bump = 0.2;
        for (const double slope : {0.1, 0.2}) {
          asked.push_back(four[base]);
          asked.back().name += std::format(", floor in strips {:.1f} rad", slope), asked.back().slope = slope;
        }
        asked.push_back(four[base]);
        asked.back().name += ", D24 depth", asked.back().near_plane = G9D_NEAR;
      }
      for (const auto& [name, near_plane] : {std::pair{"room x20 r20, D24 depth", G9D_NEAR}, std::pair{"room x20 r20, D24 depth as coarse as Attila's far away", G9D_NEAR_ATTILA}}) {
        asked.push_back(flat(name, 20, false, 20));
        asked.back().near_plane = near_plane;
      }
      for (const Geometry& room : asked) {
        const Scene scene = Build(room);
        const Prepared prepared = Prepare(scene, LightSet::NORMAL, room, as_drawn);
        const Reference reference = MakeReference(room, scene, prepared, 7);
        const Score noise = Compare(Values(MakeReference(room, scene, prepared, 1000003), DISK_VIS, true, NORMAL_LUMINANCE), Values(reference, DISK_VIS, true, NORMAL_LUMINANCE), reference.surface);
        std::printf("\n%s, the shipped pass against the exact light  [%.0f s]\n", room.name.c_str(), elapsed());
        Invalid(noise.error <= 0.05, "   V1 the exact light against its second seed: error %.4f (at most 0.05)", noise.error);
        for (const Config& config : {SHIPPED_BACKFACE, OFF_ON, SHIPPED, OFF_OFF}) cell("G1 to G6", prepared, reference, room.radius, config, false, drawn, Inputs::SHIPPED_PLANES, true);
        if (room.name == four[0].name) {
          for (const auto& [name, shader] : planted) {
            if (!name.starts_with("C5")) cell(name.c_str(), prepared, reference, room.radius, SHIPPED_BACKFACE, false, shader.Get(), Inputs::SHIPPED_PLANES, false);
          }
          cell("C0 the reach other games have", prepared, reference, room.radius, SHIPPED, false, shipped_today.Get(), Inputs::TODAY, false);
          cell("C4 samples as points", prepared, reference, room.radius, SHIPPED_BACKFACE, false, shipped_points.Get(), Inputs::SHIPPED_PLANES, false);
        }
        if (room.name == four[1].name) cell("C5 body x 30", prepared, reference, room.radius, SHIPPED_BACKFACE, false, planted["C5 body x 30"].Get(), Inputs::SHIPPED_PLANES, false);
        if (room.bump > 0) cell("C7 the G-buffer's normals for the planes", prepared, reference, room.radius, OFF_OFF, false, drawn, Inputs::SHIPPED_LEVELS, false);
        if (room.name != four[0].name && room.name != four[2].name) continue;
        const Prepared white = Prepare(scene, LightSet::WHITE, room, as_drawn);
        const Prepared channels = Prepare(scene, LightSet::CHANNELS, room, as_drawn);
        for (const Config& config : {SHIPPED_BACKFACE, OFF_ON, SHIPPED, OFF_OFF}) {
          cell("G7 white", white, reference, room.radius, config, true, drawn, Inputs::SHIPPED_PLANES, true);
          for (const bool old : {false, true}) {
            if (old && config.backface) continue;  // its rejection leaves nothing to find in a room that faces itself
            const Traced traced = Trace(channels, passes, old ? shipped_today.Get() : drawn, old ? Inputs::TODAY : Inputs::SHIPPED_PLANES,
                                        Settings(room.radius, config.thickness, 32, config.auto_thickness, config.backface), reference.texels);
            std::array<double, SURFACES> own = {};
            std::array<int, SURFACES> count = {};
            for (size_t k = 0; k < traced.mean.size(); ++k) {
              const int surface = reference.surface[k];
              for (int c = 0; c < 3; ++c) own[surface] += (GATED_SURFACES[c] == surface) ? traced.mean[k][c] : 0;
              ++count[surface];
            }
            double most = 0;
            for (const int surface : GATED_SURFACES) most = std::max(most, own[surface] / std::max(count[surface], 1));
            Invalid((most <= 0.002) != old, "   %s, %s: a surface lights itself by %.3f %% at most (bar 0.2 %%)", old ? "CONTROL C0, G5" : "G5", config.name, 100 * most);
          }
        }
        cell("C2 light x 0.8, white", white, reference, room.radius, SHIPPED_BACKFACE, true, planted["C2 light x 0.8"].Get(), Inputs::SHIPPED_PLANES, false);
      }
      // C10: a depth of 16 bits holds no plane.
      Geometry coarse = four[2];
      coarse.name += ", D16 depth", coarse.near_plane = G9D_NEAR, coarse.d16 = true;
      const Scene scene = Build(coarse);
      const Prepared prepared = Prepare(scene, LightSet::NORMAL, coarse, as_drawn);
      cell("C10 a D16 depth", prepared, MakeReference(coarse, scene, prepared, 7), coarse.radius, OFF_OFF, false, drawn, Inputs::SHIPPED_PLANES, false);
    }
    // The campaign map's scale (R-2707, step B): a room of 1 / 32 unit a metre (exact in floats), its settings by light_bounce.hpp
    // Update's rule, lights as the same room in metres.
    {
      constexpr float UNITS = 1.f / 32.f;
      const Geometry metres = flat("room+pole x5 r20", 5, true, 20);
      Geometry map = metres;
      map.size *= UNITS;
      const Prepared in_metres = Prepare(Build(metres), LightSet::NORMAL, metres, passes);
      const Prepared in_units = Prepare(Build(map), LightSet::NORMAL, map, passes);
      struct Entry {
        const char* name;
        ID3D11PixelShader* shader;
        Inputs inputs;
      };
      for (const Config& config : {SHIPPED, OFF_OFF}) {
        const LightBounceConstants lb = Settings(metres.radius, config.thickness, 32, config.auto_thickness, config.backface);
        for (const Entry& entry : {Entry{"today's reach", shipped_today.Get(), Inputs::TODAY}, Entry{"the screen reach", shipped_published.Get(), Inputs::SHIPPED_LEVELS},
                                   Entry{"the planes", shipped_published.Get(), Inputs::SHIPPED_PLANES}}) {
          // Texels whose light differs over frames 0-3, the map's field at `units_per_metre`.
          const auto apart = [&](float units_per_metre) {
            LightBounceConstants scaled = lb;
            scaled.radius = lb.radius * UNITS;
            scaled.units_per_metre = units_per_metre;
            size_t count = 0;
            for (UINT frame = 0; frame < 4; ++frame) {
              const auto one = trace_frame(in_metres, entry.shader, entry.inputs, lb, frame);
              const auto other = trace_frame(in_units, entry.shader, entry.inputs, scaled, frame);
              for (size_t i = 0; i < one.size(); ++i) count += (one[i][0] != other[i][0] || one[i][1] != other[i][1] || one[i][2] != other[i][2]) ? 1 : 0;
            }
            return count;
          };
          const size_t right = apart(UNITS);
          const size_t wrong = apart(1.f);
          Invalid(right == 0, "%s at 1 / 32 unit a metre, %s, %s: %zu texels differ from the room in metres", metres.name.c_str(), config.name, entry.name, right);
          Invalid(wrong > 0, "   CONTROL with units_per_metre 1 it must differ: %zu texels", wrong);
        }
      }
    }
    std::printf("\nSHIPPED %s: %d INVALID  [%.0f s]\n", (invalid == 0) ? "VALID" : "NOT VALID", invalid, elapsed());
    return (invalid == 0) ? 0 : 1;
  }

  // --edges: today's form, A, B and B with single changes to what it does beside an edge: the light's error and its thin lines
  // (FindLines) against the exact light, in the room with its floor in strips or on a recorded frame (--frame).
  if (edges) {
    const Mutation seen = {P.file, P.from, "if (!(delta_length > 1e-4f) || asfloat(t_prepared_geometry.Load(int3(sample_texel, level)).x) == 1.f) continue;"};
    const auto own = [&](const char* name, int beside, bool two = false) {
      std::vector<Mutation> reach = {F1, seen, DENSITY};
      if (two) reach.push_back(TWO_DIRECTIONS);
      return Arm{.name = name, .mutations = OwnForm(reach, Element(DISK_REACH, "1.f", false, true, beside)), .inputs = Inputs::PLANE, .light = LightForm::LEVELS_PICKED};
    };
    std::vector<Arm> forms = {{.name = "today", .mutations = {}},
                              {.name = "A", .mutations = {F1, seen, DENSITY}, .light = LightForm::LEVELS_PICKED},
                              own("B", 0),
                              own("B + ridge", 1),
                              own("B as shipped", 17),
                              own("B, 2 directions", 0, true),
                              own("B + ridge, 2 directions", 1, true),
                              own("B as shipped, 2 directions", 17, true)};
    for (Arm& form : forms) {
      bool found = true;
      form.shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", form.mutations, &found));
      Invalid(form.shader != nullptr && found, "source text of %s found and compiled", form.name.c_str());
      if (!form.shader) return 3;
    }
    if (compile_only) {
      std::printf("COMPILED: %d INVALID  [%.0f s]\n", invalid, elapsed());
      return (invalid == 0) ? 0 : 1;
    }
    View view;
    Prepared prepared;
    std::string name = "room x5, floor in strips";
    if (recorded.empty()) {
      Geometry room = four[2];
      room.slope = 0.2;
      const Scene scene = Build(room);
      view = RoomView(scene);
      prepared = Prepare(scene, LightSet::NORMAL, room, passes);
    } else {
      name = recorded.substr(recorded.find_last_of("\\/") + 1);
      recorded_camera = ReadFile(recorded + "\\camera.bin");
      const auto light_file = ReadFile(recorded + "\\light.bin");
      const auto normal_file = ReadFile(recorded + "\\normal.bin");
      const auto depth_file = ReadFile(recorded + "\\depth.bin");
      const size_t count = size_t{WIDTH} * HEIGHT;
      if (recorded_camera.size() != 480 || light_file.size() != count * 4 || normal_file.size() != count * 16 || depth_file.size() != count * 4) return 3;
      Camera camera;
      std::memcpy(camera.data(), recorded_camera.data(), sizeof(camera));
      view = FrameView(camera, light_file, normal_file, depth_file);
      const Texture light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, 1, light_file.data());
      const Texture normal = Make(WIDTH, HEIGHT, RGBA32, 1, normal_file.data());
      const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, depth_file.data());
      prepared = PrepareFrom({{40, light.srv.Get()}, {42, normal.srv.Get()}, {45, depth.srv.Get()}}, 0, passes);
    }
    const std::vector<size_t> every = EveryTexel();
    const std::vector<int> surfaces(every.size(), 0);
    const auto write = [&](const std::string& file, const std::vector<double>& values) {
      if (pictures.empty()) return;
      const std::vector<float> plane(values.begin(), values.end());
      std::ofstream(pictures + "\\" + name.substr(0, name.find(' ')) + "_" + file + ".bin", std::ios::binary)
          .write(reinterpret_cast<const char*>(plane.data()), static_cast<std::streamsize>(plane.size() * 4));
    };
    // Two exact ones, apart by their noise alone; their mean is the truth.
    std::array<std::vector<double>, 2> once;
    for (uint32_t seed = 0; seed < 2; ++seed) {
      for (const auto& value : SurfaceLight(view, every, 20, exact_rays, seed)) once[seed].push_back(Luminance(value[0][0], value[0][1], value[0][2]));
    }
    std::vector<double> truth(once[0].size());
    for (size_t k = 0; k < truth.size(); ++k) truth[k] = 0.5 * (once[0][k] + once[1][k]);
    const Lines noise = FindLines(once[0], once[1]);
    write("exact", truth);
    std::printf("\n== %s: every texel, exact 2 x %d rays  [%.0f s]\n   the exact one against its other half: dark lines %.4f %% bright %.4f %% deepest %.2f | error %.4f\n", name.c_str(), exact_rays, elapsed(),
                100 * noise.dark, 100 * noise.bright, noise.deepest, Compare(once[0], once[1], surfaces).error);
    for (const Config& config : {SHIPPED, OFF_OFF}) {
      std::printf(" %s\n", config.name);
      for (size_t f = 0; f < forms.size(); ++f) {
        const Arm& form = forms[f];
        const Traced traced = Trace(prepared, passes, form.shader.Get(), form.inputs,
                                    Settings(20, config.thickness, 32, config.auto_thickness, config.backface), every, form.light);
        const auto values = Lum(traced.mean);
        const Lines lines = FindLines(values, truth);
        const Lines alone = FindLines(values, {});
        const Score score = Compare(values, truth, surfaces);
        std::printf("   %-34s bias %+.4f error %.4f | dark lines %.4f %% bright %.4f %% deepest %.2f | without the exact: dark %.4f %% bright %.4f %%\n", form.name.c_str(), score.bias, score.error,
                    100 * lines.dark, 100 * lines.bright, lines.deepest, 100 * alone.dark, 100 * alone.bright);
        write(std::string(config.auto_thickness ? "shipped_" : "hand_") + std::to_string(f), values);
      }
    }
    std::printf("EDGES: %d INVALID  [%.0f s]\n", invalid, elapsed());
    return (invalid == 0) ? 0 : 1;
  }

  // --ssrt3: today's form, A, B and SSRT3's own shader against the exact light in three rooms (or on a recorded frame, --frame, where
  // the exact light is SurfaceLight's, itself first held to the rooms' here). A with the paper's weights: what is left between A and
  // SSRT3 once the weights are the same.
  if (!ssrt3_file.empty()) {
    // The paper's Algorithm 1 line 23 (SSRTCS.compute:221-229, 271-291, 343): directions even in angle, sectors even in angle (their
    // first by floor, their number by ceil), the light x both cosines, one thickness everywhere.
    const std::vector<Mutation> paper = {
        {"bitmask.hlsli", "  if (l == 0.f) return direction0;", "  return direction0;"},
        {"bitmask.hlsli",
         "  shares.x = BitmaskCosineShare(shares.x, slice.normal_angle, slice.cos_normal, side > 0.f);\n"
         "  shares.y = BitmaskCosineShare(shares.y, slice.normal_angle, slice.cos_normal, side > 0.f);\n"
         "  const uint2 edges = uint2(floor(saturate(shares + jitter / BITMASK_SECTORS) * BITMASK_SECTORS));\n"
         "  const uint low = (edges.x < BITMASK_SECTORS) ? (0xFFFFFFFFu << edges.x) : 0u;\n"
         "  const uint high = (edges.y != 0u) ? (0xFFFFFFFFu >> (BITMASK_SECTORS - edges.y)) : 0u;\n",
         "  const uint start = (uint)(shares.x * BITMASK_SECTORS);\n"
         "  const uint end = start + (uint)ceil(saturate(shares.y - shares.x) * BITMASK_SECTORS);\n"
         "  const uint low = (start < BITMASK_SECTORS) ? (0xFFFFFFFFu << start) : 0u;\n"
         "  const uint high = (end < BITMASK_SECTORS) ? ((1u << end) - 1u) : 0xFFFFFFFFu;\n"},
        {"light_bounce_trace.hlsli", "bounce += light * share;", "bounce += light * share * saturate(dot(normal, front)) * saturate(dot(source.normal, -front));"},
        {"light_bounce_trace.hlsli", "const float thickness = LB.thickness * (1.f + 0.02f * distance);", "const float thickness = LB.thickness;"}};
    std::vector<Mutation> as_ssrt3 = {F1, P, FULL_DETAIL};
    as_ssrt3.insert(as_ssrt3.end(), paper.begin(), paper.end());
    const Mutation reach = {P.file, P.from, "if (!(delta_length > 1e-4f) || asfloat(t_prepared_geometry.Load(int3(sample_texel, level)).x) == 1.f) continue;"};
    if (!recorded.empty()) as_ssrt3[1] = reach;
    const Mutation seen = recorded.empty() ? P : reach;
    std::vector<Arm> arms = {
        {.name = "today", .mutations = {}},
        {.name = "A", .mutations = {F1, seen, DENSITY}, .light = LightForm::LEVELS_PICKED},
        {.name = "B", .mutations = OwnForm({F1, seen, DENSITY}, Element(DISK_REACH, "1.f", false, true)), .inputs = Inputs::PLANE, .light = LightForm::LEVELS_PICKED},
        {.name = "A with SSRT3's weights", .mutations = as_ssrt3}};
    for (Arm& arm : arms) {
      bool found = true;
      arm.shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", arm.mutations, &found));
      Invalid(arm.shader != nullptr && found, "source text of %s found and compiled", arm.name.c_str());
      if (!arm.shader) return 3;
    }
    if (!arms_file.empty()
        && !ArmsFrom(arms_file, {{"A", arms[1]}, {"SSRT3", Arm{.mutations = as_ssrt3}}}, &arms)) {
      return 3;
    }
    Ssrt3 ssrt3;
    if (!ssrt3.Load(ssrt3_file, ssrt3_stand_in)) return 3;
    if (compile_only) {
      std::printf("COMPILED: %d INVALID  [%.0f s]\n", invalid, elapsed());
      return (invalid == 0) ? 0 : 1;
    }
    // Each form's light against `exact`: the whole's and each surface's bias, the mean error; `fit`: x one factor first.
    const auto print = [&](const std::string& name, std::vector<double> values, const std::vector<double>& truth, const std::vector<int>& surfaces, bool fit) {
      double factor = 1;
      if (fit) {
        double cross = 0;
        double square = 0;
        for (size_t k = 0; k < values.size(); ++k) cross += values[k] * truth[k], square += values[k] * values[k];
        factor = cross / square;
        for (double& value : values) value *= factor;
      }
      const Score all = Compare(values, truth, surfaces);
      std::printf("   %-34s %s%6.3f | all %+.3f error %.3f", name.c_str(), fit ? "x" : " ", factor, all.bias, all.error);
      for (const int surface : GATED_SURFACES) {
        const Score one = Compare(values, truth, surfaces, surface);
        if (one.texels > 0) std::printf(" | %s %+.3f %.3f", recorded.empty() ? SURFACE_NAMES[surface] : "normal faces away", one.bias, one.error);
      }
      std::printf("\n");
    };
    const auto compare = [&](const Prepared& prepared, double radius, const std::vector<size_t>& texels, const std::vector<int>& surfaces, const std::vector<double>& truth) {
      for (const Config& config : {OFF_OFF, SHIPPED, OFF_ON, SHIPPED_BACKFACE}) {
        std::printf(" %s\n", config.name);
        std::vector<std::vector<double>> as_paper;  // A with SSRT3's weights, then --arms'
        for (const Arm& arm : arms) {
          const auto values = Lum(Trace(prepared, passes, arm.shader.Get(), arm.inputs, Settings(radius, config.thickness, 32, config.auto_thickness, config.backface), texels, arm.light).mean);
          print(arm.name, values, truth, surfaces, false);
          if (&arm - arms.data() >= 3) {
            print("  fitted", values, truth, surfaces, true);
            as_paper.push_back(values);
          }
        }
        for (const UINT steps : {32u, 128u}) {
          if (config.backface) break;  // its own cosine drops what faces away already
          const auto values = Lum(ssrt3.Trace(passes, radius, config.thickness, steps, 64, texels));
          const std::string name = "SSRT3, " + std::to_string(steps) + " steps";
          print(name, values, truth, surfaces, false);
          print(name + ", fitted", values, truth, surfaces, true);
          for (size_t k = 0; k < as_paper.size() && steps == 32; ++k) print("  against it: " + arms[3 + k].name, as_paper[k], values, surfaces, false);
        }
        std::printf("   [%.0f s]\n", elapsed());
      }
    };
    if (!recorded.empty()) {
      recorded_camera = ReadFile(recorded + "\\camera.bin");
      const auto light_file = ReadFile(recorded + "\\light.bin");
      const auto normal_file = ReadFile(recorded + "\\normal.bin");
      const auto depth_file = ReadFile(recorded + "\\depth.bin");
      const size_t count = size_t{WIDTH} * HEIGHT;
      if (recorded_camera.size() != 480 || light_file.size() != count * 4 || normal_file.size() != count * 16 || depth_file.size() != count * 4) return 3;
      Camera camera;
      std::memcpy(camera.data(), recorded_camera.data(), sizeof(camera));
      const View view = FrameView(camera, light_file, normal_file, depth_file);
      const Texture light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, 1, light_file.data());
      const Texture normal = Make(WIDTH, HEIGHT, RGBA32, 1, normal_file.data());
      const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, depth_file.data());
      const Prepared prepared = PrepareFrom({{40, light.srv.Get()}, {42, normal.srv.Get()}, {45, depth.srv.Get()}}, 0, passes);
      std::vector<size_t> texels;
      for (UINT y = 4; y < TRACE_HEIGHT; y += 8) {
        for (UINT x = 4; x < TRACE_WIDTH; x += 8) {
          if (view.inverse_z[(size_t{y} * SCALE * WIDTH) + (size_t{x} * SCALE)] > 0) texels.push_back((size_t{y} * TRACE_WIDTH) + x);
        }
      }
      const auto lit = SurfaceLight(view, texels, 20, 2048);
      ssrt3.Show(view);
      // 1: the texel's normal faces away from the camera.
      std::vector<int> surfaces;
      for (const size_t texel : texels) {
        const size_t x = (texel % TRACE_WIDTH) * SCALE;
        const size_t y = (texel / TRACE_WIDTH) * SCALE;
        const auto& n = view.normal[(y * WIDTH) + x];
        surfaces.push_back((Dot({n[0], n[1], n[2]}, {view.tan_x * (((x + 0.5) / WIDTH * 2) - 1), view.tan_y * (1 - ((y + 0.5) / HEIGHT * 2)), 1}) > 0) ? 1 : 0);
      }
      std::printf("%zu of %zu texels hold a normal that faces away from the camera\n", static_cast<size_t>(std::count(surfaces.begin(), surfaces.end(), 1)), surfaces.size());
      for (const int side : {0, 1}) {
        std::vector<double> truth;
        for (const auto& value : lit) truth.push_back(Luminance(value[side][0], value[side][1], value[side][2]));
        std::printf("\n== %s, radius 20 m, %zu texels; exact = rays over the recorded surface, %s  [%.0f s]\n", recorded.substr(recorded.find_last_of("\\/") + 1).c_str(), texels.size(),
                    (side == 0) ? "things lit from behind too" : "only the sides the camera sees", elapsed());
        compare(prepared, 20, texels, surfaces, truth);
      }
      return (invalid == 0) ? 0 : 1;
    }
    for (Geometry room : {four[2], four[2], four[3]}) {
      static int turn = 0;
      if (turn++ == 1) room.slope = 0.2, room.name += ", floor in strips";
      const Scene scene = Build(room);
      const Prepared prepared = Prepare(scene, LightSet::NORMAL, room, passes);
      const Reference reference = MakeReference(room, scene, prepared, 7, REFERENCE_STRIDE, 16384);
      const View view = RoomView(scene);
      std::printf("\n== %s: bias and mean error against the exact light\n", room.name.c_str());
      const auto over_depth = SurfaceLight(view, reference.texels, room.radius, 8192);
      for (const int side : {0, 1}) {
        std::vector<double> rays;
        for (const auto& value : over_depth) rays.push_back(Luminance(value[side][0], value[side][1], value[side][2]));
        print((side == 0) ? "rays over the depth buffer, all" : "rays over it, camera's side only", rays, Values(reference, DISK_VIS, side == 1, NORMAL_LUMINANCE), reference.surface, false);
      }
      ssrt3.Show(view);
      if (!pictures.empty()) {
        // The room with its strips for ATN: every trace texel's mean bounce (float rgb), B as before --fix and with it, the exact light at every
        // texel.
        if (room.slope == 0) continue;
        const auto write = [&](const std::string& file, const std::vector<std::array<double, 3>>& mean) {
          std::vector<std::array<float, 3>> grid;
          for (const auto& value : mean) grid.push_back({static_cast<float>(value[0]), static_cast<float>(value[1]), static_cast<float>(value[2])});
          std::ofstream(pictures + "\\" + file + ".bin", std::ios::binary)
              .write(reinterpret_cast<const char*>(grid.data()), static_cast<std::streamsize>(grid.size() * sizeof(grid[0])));
        };
        std::vector<size_t> every(size_t{TRACE_WIDTH} * TRACE_HEIGHT);
        std::iota(every.begin(), every.end(), size_t{0});
        const auto b_before = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", OwnForm({F1, P, DENSITY}, Element(DISK_REACH, "1.f", false, true, 0))));
        for (const Config& config : {OFF_OFF, SHIPPED}) {
          const std::string kind = config.auto_thickness ? "_shipped" : "_hand";
          const LightBounceConstants lb = Settings(room.radius, config.thickness, 32, config.auto_thickness, config.backface);
          write("today" + kind, Trace(prepared, passes, arms[0].shader.Get(), arms[0].inputs, lb, every, arms[0].light).mean);
          write("a" + kind, Trace(prepared, passes, arms[1].shader.Get(), arms[1].inputs, lb, every, arms[1].light).mean);
          write("b_before" + kind, Trace(prepared, passes, b_before.Get(), arms[2].inputs, lb, every, arms[2].light).mean);
          write("b" + kind, Trace(prepared, passes, arms[2].shader.Get(), arms[2].inputs, lb, every, arms[2].light).mean);
          write("ssrt3" + kind, ssrt3.Trace(passes, room.radius, config.thickness, 32, 64, every));
        }
        const Reference whole = MakeReference(room, scene, prepared, 7, 1, exact_rays);
        std::vector<std::array<double, 3>> grid(every.size());
        for (size_t k = 0; k < whole.texels.size(); ++k) {
          for (int surface = 1; surface < SURFACES; ++surface) {
            for (int c = 0; c < 3; ++c) grid[whole.texels[k]][c] += whole.share[k][DISK_VIS][0][surface] * NORMAL_LIGHTS[surface][c];
          }
        }
        write("right", grid);
        break;
      }
      compare(prepared, room.radius, reference.texels, reference.surface, Values(reference, DISK_VIS, false, NORMAL_LUMINANCE));
    }
    std::printf("SSRT3: %d INVALID  [%.0f s]\n", invalid, elapsed());
    return (invalid == 0) ? 0 : 1;
  }

  // --facing: which samples face a texel. Today's form, A and --arms' on a recorded frame or a meadow, each without and with Back-Face
  // Rejection: every trace texel's mean bounce (float rgb), and on a recorded frame the rays' over its surface (from both sides, from the
  // camera's), into --pictures' folder.
  if (facing) {
    if (pictures.empty() || recorded.empty()) return 3;
    const Mutation seen = {P.file, P.from, "if (!(delta_length > 1e-4f) || asfloat(t_prepared_geometry.Load(int3(sample_texel, level)).x) == 1.f) continue;"};
    std::vector<Arm> arms = {{.name = "today", .mutations = {}}, {.name = "A", .mutations = {F1, seen, DENSITY}, .light = LightForm::LEVELS_PICKED}};
    for (Arm& arm : arms) {
      bool found = true;
      arm.shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", arm.mutations, &found));
      Invalid(arm.shader != nullptr && found, "source text of %s found and compiled", arm.name.c_str());
      if (!arm.shader) return 3;
    }
    const Arm plane = {.mutations = {F1, seen, DENSITY, S_RECEIVER_VIEW, S_RECEIVER}, .inputs = Inputs::PLANE, .light = LightForm::LEVELS_PICKED};
    if (!arms_file.empty() && !ArmsFrom(arms_file, {{"A", arms[1]}, {"A plane", plane}}, &arms)) return 3;
    if (compile_only) {
      std::printf("COMPILED: %d INVALID  [%.0f s]\n", invalid, elapsed());
      return (invalid == 0) ? 0 : 1;
    }
    recorded_camera = ReadFile(recorded + "\\camera.bin");
    const auto light_file = ReadFile(recorded + "\\light.bin");
    const auto normal_file = ReadFile(recorded + "\\normal.bin");
    const auto depth_file = ReadFile(recorded + "\\depth.bin");
    const size_t count = size_t{WIDTH} * HEIGHT;
    if (recorded_camera.size() != 480 || light_file.size() != count * 4 || normal_file.size() != count * 16 || depth_file.size() != count * 4) return 3;
    const Texture light = Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, 1, light_file.data());
    const Texture normal = Make(WIDTH, HEIGHT, RGBA32, 1, normal_file.data());
    const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, depth_file.data());
    const Prepared prepared = PrepareFrom({{40, light.srv.Get()}, {42, normal.srv.Get()}, {45, depth.srv.Get()}}, 0, passes);
    std::vector<size_t> every(size_t{TRACE_WIDTH} * TRACE_HEIGHT);
    std::iota(every.begin(), every.end(), size_t{0});
    const auto write = [&](const std::string& file, const std::vector<std::array<double, 3>>& mean) {
      std::vector<std::array<float, 3>> grid;
      for (const auto& value : mean) grid.push_back({static_cast<float>(value[0]), static_cast<float>(value[1]), static_cast<float>(value[2])});
      std::ofstream(pictures + "\\" + file + ".bin", std::ios::binary)
          .write(reinterpret_cast<const char*>(grid.data()), static_cast<std::streamsize>(grid.size() * sizeof(grid[0])));
    };
    for (const Arm& arm : arms) {
      for (const Config& config : {SHIPPED, SHIPPED_BACKFACE, OFF_OFF, OFF_ON}) {
        const auto traced = Trace(prepared, passes, arm.shader.Get(), arm.inputs, Settings(20, config.thickness, 32, config.auto_thickness, config.backface), every, arm.light);
        Invalid(traced.finite, "%s, %s: finite", arm.name.c_str(), config.name);
        write(arm.name + (config.auto_thickness ? " shipped" : " hand") + (config.backface ? " on" : " off"), traced.mean);
      }
    }
    if (!std::ifstream(recorded + "\\exact.bin").good()) {
      Camera camera;
      std::memcpy(camera.data(), recorded_camera.data(), sizeof(camera));
      const auto lit = SurfaceLight(FrameView(camera, light_file, normal_file, depth_file), every, 20, exact_rays);
      for (const int side : {0, 1}) {
        std::vector<std::array<double, 3>> one;
        for (const auto& value : lit) one.push_back(value[static_cast<size_t>(side)]);
        write((side == 0) ? "exact both sides" : "exact camera side", one);
      }
    }
    std::printf("FACING: %d INVALID  [%.0f s]\n", invalid, elapsed());
    return (invalid == 0) ? 0 : 1;
  }

  // --lines: the floor in strips row by row, across its ridges: the own form, single changes to it and the exact light.
  if (lines) {
    const Mutation element = Element(DISK_REACH, "1.f", false, true);
    const auto changed = [&](Mutation mutation, const std::string& from, const std::string& to) {
      const size_t at = mutation.to.find(from);
      Invalid(at != std::string::npos, "the change's text found");
      if (at != std::string::npos) mutation.to.replace(at, from.size(), to);
      return mutation;
    };
    const auto variant = [&](const char* name, const Mutation& piece, Inputs inputs = Inputs::PLANE) {
      return Arm{.name = name, .mutations = OwnForm({F1, P, DENSITY}, piece), .inputs = inputs, .light = LightForm::LEVELS_PICKED};
    };
    const std::string stretch = "          const float3 ray_step =";
    const std::string gate = "if (!(height > 0.001f)) continue;";
    std::vector<Arm> cells = {
        {.name = "A", .mutations = {F1, P, DENSITY}, .light = LightForm::LEVELS_PICKED},
        variant("B", element),
        variant("inner end at sample", changed(element, "((end == 0) ? stretch.x : stretch.y)", "((end == 0) ? max(stretch.x, length(offset)) : stretch.y)")),
        variant("both ends at sample", Element(DISK_REACH, "1.f", true, true)),
        variant("exact normals", element, Inputs::GBUFFER_AS_PLANE),
        variant("body Thickness", Element(DISK_REACH, "0.f")),
        variant("no gate", changed(element, gate, "")),
        variant("sample below: none", changed(element, gate, "if (!(height > 0.001f) || !(dot(normalize(source.position - center.position), center_plane) > 0.001f)) continue;")),
        variant("no near samples", changed(element, gate, "if (!(height > 0.001f) || length(offset) < 2.f) continue;")),
        variant("no levels", element),
    };
    // Every sample read from the full trace grid: is it the coarser levels' one texel, standing for several strips?
    cells.back().mutations.push_back(FULL_DETAIL);
    for (Arm& arm : cells) {
      bool found = true;
      arm.shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", arm.mutations, &found));
      Invalid(arm.shader != nullptr && found, "source text of %s found and compiled", arm.name.c_str());
      if (!arm.shader) return 3;
    }
    if (compile_only) {
      std::printf("COMPILED: %d INVALID  [%.0f s]\n", invalid, elapsed());
      return (invalid == 0) ? 0 : 1;
    }
    Geometry room = four[2];
    room.slope = 0.2;
    const Scene scene = Build(room);
    const Prepared prepared = Prepare(scene, LightSet::NORMAL, room, passes);
    constexpr UINT FIRST = 420;
    constexpr UINT COLUMNS = 16;
    const Reference reference = MakeReference(room, scene, prepared, 7, 1, 1024, {FIRST, FIRST + COLUMNS});
    // Each floor row's mean over the columns, the exact one first.
    const auto rows = [&](const std::vector<double>& values) {
      std::vector<double> mean(TRACE_HEIGHT);
      for (size_t k = 0; k < values.size(); ++k) mean[reference.texels[k] / TRACE_WIDTH] += (reference.surface[k] == 2) ? values[k] / COLUMNS : 0;
      return mean;
    };
    for (const Config& config : {SHIPPED, OFF_OFF}) {
      std::vector<std::vector<double>> light = {rows(Values(reference, DISK_VIS, false, NORMAL_LUMINANCE))};
      for (const Arm& arm : cells) {
        light.push_back(rows(Lum(Trace(prepared, passes, arm.shader.Get(), arm.inputs, Settings(room.radius, config.thickness, 32, config.auto_thickness, config.backface),
                                       reference.texels, arm.light)
                                     .mean)));
      }
      std::printf("\n== floor in strips, %s: the rows beside each ridge, light of: exact", config.name);
      for (const Arm& arm : cells) std::printf(" | %s", arm.name.c_str());
      std::printf("\n");
      const auto strip = [&](UINT y) { return static_cast<int>(1 / scene.depth[(size_t{y} * SCALE * WIDTH) + (FIRST * SCALE)] / StripHalf(room.size)); };
      for (UINT y = 2; y + 2 < TRACE_HEIGHT; ++y) {
        if (light[0][y - 2] == 0 || light[0][y + 2] == 0) continue;
        bool ridge = false;
        for (UINT row = y - 1; row <= y + 2; ++row) ridge = ridge || strip(row) != strip(row - 1);
        if (!ridge) continue;
        const int k = strip(y);
        std::printf("row %3u z %.2f strip %2d %s%s", y, 1 / scene.depth[(size_t{y} * SCALE * WIDTH) + (FIRST * SCALE)], k, (k % 2 == 0) ? "up  " : "down", (strip(y) != strip(y - 1)) ? " <ridge above" : "             ");
        for (const auto& values : light) std::printf(" %6.4f", values[y]);
        std::printf("\n");
      }
    }
    std::printf("LINES: %d INVALID  [%.0f s]\n", invalid, elapsed());
    return (invalid == 0) ? 0 : 1;
  }

  // --wall: one change at a time to S with the growing count, on the side wall of the room whose floor is in strips (G9g).
  if (wall_cells) {
    const auto variant = [&](const char* name, std::vector<Mutation> reach, Mutation element, LightForm light = LightForm::LEVELS_PICKED) {
      return Arm{.name = name, .mutations = OwnForm(reach, element), .reach = Reach::P, .reads_thickness = true, .inputs = Inputs::PLANE, .light = light};
    };
    const auto density = [](const char* factor) {
      Mutation more = DENSITY;
      more.to = std::string("(uint)(") + factor + " * " + more.to + ")";
      return more;
    };
    const Mutation element = Element(DISK_REACH, "1.f");
    Mutation ungated = element;
    const std::string gate = "          if (!(height > 0.001f)) continue;\n";
    ungated.to.replace(ungated.to.find(gate), gate.size(), "");
    std::vector<Arm> cells = {
        variant("B", {F1, P, DENSITY}, element),
        variant("S32 (fixed count)", {F1, P}, element),
        variant("B, count x 2", {F1, P, density("2")}, element),
        variant("B, count x 4", {F1, P, density("4")}, element),
        variant("B, today's mean light", {F1, P, DENSITY}, element, LightForm::MEAN),
        variant("B, finest level only", {F1, P, DENSITY, FULL_DETAIL}, element),
        variant("B x 4, finest level only", {F1, P, density("4"), FULL_DETAIL}, element),
        variant("B, body two stretches", {F1, P, DENSITY}, Element(DISK_REACH, "2.f")),
        variant("B, body Thickness alone", {F1, P, DENSITY}, Element(DISK_REACH, "0.f")),
        variant("B, body at least a texel", {F1, P, DENSITY}, Element(DISK_REACH, "1.f", false, true)),
        variant("B x 4, body at least a texel", {F1, P, density("4")}, Element(DISK_REACH, "1.f", false, true)),
        variant("B, no gate at the plane", {F1, P, DENSITY}, ungated),
        {.name = "A", .mutations = {F1, P, DENSITY}, .reach = Reach::P, .reads_thickness = true, .light = LightForm::LEVELS_PICKED},
    };
    for (Arm& arm : cells) {
      bool found = true;
      arm.shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", arm.mutations, &found));
      Invalid(arm.shader != nullptr && found, "source text of %s found and compiled", arm.name.c_str());
      if (!arm.shader) return 3;
    }
    if (compile_only) {
      std::printf("COMPILED: %d INVALID  [%.0f s]\n", invalid, elapsed());
      return (invalid == 0) ? 0 : 1;
    }
    if (!pictures.empty()) {
      // The room's bounce (float rgb): every trace texel's mean over the 64 frames, and the exact light at every second one.
      Geometry room = four[2];
      room.slope = 0.2;
      const Scene scene = Build(room);
      const Prepared prepared = Prepare(scene, LightSet::NORMAL, room, passes);
      const auto write = [&](const std::string& name, const std::vector<std::array<float, 3>>& grid) {
        std::ofstream(pictures + "\\" + name + ".bin", std::ios::binary)
            .write(reinterpret_cast<const char*>(grid.data()), static_cast<std::streamsize>(grid.size() * sizeof(grid[0])));
      };
      std::vector<size_t> every(size_t{TRACE_WIDTH} * TRACE_HEIGHT);
      std::iota(every.begin(), every.end(), size_t{0});
      const Arm today = {.name = "today", .mutations = {}, .shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0"))};
      for (const auto& [name, arm] : {std::pair<std::string, const Arm*>{"today", &today}, {"a", &cells[12]}, {"b_before", &cells[0]}, {"b", &cells[9]}}) {
        for (const Config& config : {OFF_OFF, SHIPPED}) {
          const Traced traced = Trace(prepared, passes, arm->shader.Get(), arm->inputs,
                                      Settings(room.radius, config.thickness, 32, config.auto_thickness, config.backface), every, arm->light);
          std::vector<std::array<float, 3>> grid(every.size());
          for (size_t i = 0; i < every.size(); ++i) {
            for (int c = 0; c < 3; ++c) grid[i][c] = static_cast<float>(traced.mean[i][c]);
          }
          write(name + (config.auto_thickness ? "_shipped" : "_hand"), grid);
        }
      }
      const Reference reference = MakeReference(room, scene, prepared, 7, 2, 1024);
      std::vector<std::array<float, 3>> grid(every.size());
      for (size_t k = 0; k < reference.texels.size(); ++k) {
        for (int surface = 1; surface < SURFACES; ++surface) {
          for (int c = 0; c < 3; ++c) grid[reference.texels[k]][c] += reference.share[k][DISK_VIS][0][surface] * NORMAL_LIGHTS[surface][c];
        }
      }
      write("right", grid);
      std::printf("WALL PICTURES: %d INVALID  [%.0f s]\n", invalid, elapsed());
      return (invalid == 0) ? 0 : 1;
    }
    constexpr Config THICK = {"0.30 m, Auto off", 0.30f, false, false};
    struct Cell {
      double slope;
      double radius;
      Config config;
    };
    for (const Cell& cell : {Cell{0.2, 20, OFF_OFF}, Cell{0.1, 20, OFF_OFF}, Cell{0, 20, OFF_OFF}, Cell{0.2, 10, OFF_OFF}, Cell{0.2, 20, THICK},
                             Cell{0.2, 20, ON_OFF}, Cell{0.2, 20, SHIPPED}}) {
      Geometry room = four[2];
      room.slope = cell.slope;
      room.radius = cell.radius;
      const Scene scene = Build(room);
      const Prepared channels = Prepare(scene, LightSet::CHANNELS, room, passes);
      const Reference reference = MakeReference(room, scene, channels, 7);
      std::printf("\n== room x5, strips %.1f rad, reach %.0f m, %s: the side wall; floor's and back wall's light x its luminance, over the reference's sum\n", cell.slope,
                  cell.radius, cell.config.name);
      for (const Arm& arm : cells) {
        const Traced traced = Trace(channels, passes, arm.shader.Get(), arm.inputs,
                                    Settings(room.radius, cell.config.thickness, 32, cell.config.auto_thickness, cell.config.backface), reference.texels, arm.light);
        // The wall by its distance along the view: 4 parts of 7.5 m; [4] all.
        std::array<std::array<double, 3>, 5> sums = {};  // reference, the floor's miss, the back wall's miss
        std::array<double, 3> others = {};               // the floor's texels, the back wall's (all light), reference sums beside
        std::array<double, 3> other_sums = {};
        for (size_t k = 0; k < reference.texels.size(); ++k) {
          const auto& share = reference.share[k][DISK_VIS][0];
          const double total = (NORMAL_LUMINANCE[1] * share[1]) + (NORMAL_LUMINANCE[2] * share[2]) + (NORMAL_LUMINANCE[4] * share[4]);
          const double side = NORMAL_LUMINANCE[1] * (traced.mean[k][0] - share[1]);
          const double floor = NORMAL_LUMINANCE[2] * (traced.mean[k][1] - share[2]);
          const double back = NORMAL_LUMINANCE[4] * (traced.mean[k][2] - share[4]);
          if (reference.surface[k] == 1) {
            const size_t i = reference.texels[k];
            const double z = 1 / scene.depth[((i / TRACE_WIDTH) * SCALE * WIDTH) + ((i % TRACE_WIDTH) * SCALE)];
            for (const size_t part : {static_cast<size_t>(std::clamp(z / 7.5, 0.0, 3.0)), size_t{4}}) {
              sums[part][0] += total;
              sums[part][1] += floor;
              sums[part][2] += back;
            }
          } else if (reference.surface[k] == 2 || reference.surface[k] == 4) {
            others[reference.surface[k] / 2 - 1] += side + floor + back;
            other_sums[reference.surface[k] / 2 - 1] += total;
          }
        }
        std::printf("   %-30s | wall %+.3f = floor's %+.3f, back wall's %+.3f |", arm.name.c_str(), (sums[4][1] + sums[4][2]) / sums[4][0], sums[4][1] / sums[4][0],
                    sums[4][2] / sums[4][0]);
        for (int part = 0; part < 4; ++part) std::printf(" %.1f m %+.3f", 7.5 * part, (sums[part][1] + sums[part][2]) / std::max(sums[part][0], 1e-30));
        std::printf(" | floor %+.3f back wall %+.3f\n", others[0] / other_sums[0], others[1] / other_sums[1]);
      }
      std::printf("   [%.1f s]\n", elapsed());
    }
    std::printf("WALL CELLS: %d INVALID  [%.0f s]\n", invalid, elapsed());
    return (invalid == 0) ? 0 : 1;
  }

  if (motion) {
    const Mutation reach = {P.file, P.from, "if (!(delta_length > 1e-4f) || asfloat(t_prepared_geometry.Load(int3(sample_texel, level)).x) == 1.f) continue;"};
    const Arm published = {.name = "A", .mutations = {F1, reach, DENSITY, FACES_ONCE}, .light = LightForm::LEVELS_PICKED};
    std::vector<MotionArm> moving = {
        {{.name = "today", .mutations = {}}},
        {published},
        {{.name = "B", .mutations = OwnForm({F1, reach, DENSITY}, Element(DISK_REACH, "1.f", false, true)), .inputs = Inputs::PLANE, .light = LightForm::LEVELS_PICKED}},
        {published, 2},  // the control: the same light on average, about half the noise's variance
    };
    moving.back().arm.name = "CONTROL A, 2 directions";
    moving.push_back({moving[2].arm, 2});
    moving.back().arm.name = "B, 2 directions";
    // Back-Face Rejection: by the planes (Attila 64's), and by the G-buffer's normals (NVIDIA's own form).
    std::vector<Mutation> by_planes = published.mutations;
    by_planes.insert(by_planes.end(), {S_RECEIVER_VIEW, S_RECEIVER});
    moving.push_back({{.name = "A, faces by planes", .mutations = by_planes, .reach = published.reach, .inputs = Inputs::PLANE, .light = published.light}, 1, true});
    moving.push_back({published, 1, true});
    moving.back().arm.name = "A, faces by the G-buffer";
    for (MotionArm& arm : moving) {
      bool found = true;
      arm.arm.shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", arm.arm.mutations, &found));
      Invalid(arm.arm.shader != nullptr && found, "source text of %s found and compiled", arm.arm.name.c_str());
      if (!arm.arm.shader) return 3;
    }
    if (!shipped.empty()) {
      // That folder's own trace as Attila draws it, and with points for its samples (the form before the patches).
      shader_folder = shipped;
      passes.shipped_planes = PixelShader(Compile("light_bounce_planes.ps_5_0.hlsl", "ps_5_0"));
      passes.shipped_levels = PixelShader(Compile("light_bounce_levels_texel.ps_5_0.hlsl", "ps_5_0"));
      for (const bool points : {false, true}) {
        bool found = true;
        Arm arm = {.name = points ? "shipped, samples as points" : "shipped", .mutations = {}, .inputs = Inputs::SHIPPED_PLANES};
        arm.shader = PixelShader(Compile("light_bounce_trace_screen_reach.ps_5_0.hlsl", "ps_5_0", points ? SAMPLE_POINTS : std::vector<Mutation>{}, &found));
        Invalid(arm.shader && passes.shipped_planes && passes.shipped_levels && found, "source text of %s found and compiled", arm.name.c_str());
        if (!arm.shader || !passes.shipped_planes || !passes.shipped_levels) return 3;
        moving.push_back({arm, 1, true});
      }
    }
    const auto resolve = PixelShader(Compile("light_bounce_resolve.ps_5_0.hlsl", "ps_5_0"));
    const auto denoise = PixelShader(Compile("light_bounce_denoise.ps_5_0.hlsl", "ps_5_0"));
    if (!resolve || !denoise) return 3;
    if (compile_only) {
      const bool whole = CompileText(MESH_SOURCE, "surface", "vs_5_0") && CompileText(MESH_SOURCE, "box", "vs_5_0") && CompileText(MESH_SOURCE, "gbuffer", "ps_5_0")
                         && CompileText(CHANGE_SOURCE, "main", "ps_5_0") && CompileText(MEAN_SOURCE, "main", "ps_5_0");
      std::printf("COMPILED: %d INVALID  [%.0f s]\n", invalid + (whole ? 0 : 1), elapsed());
      return (whole && invalid == 0) ? 0 : 1;
    }
    const size_t count = size_t{WIDTH} * HEIGHT;
    Camera camera = {};
    std::vector<float> depths(count);
    std::vector<std::array<float, 3>> lights(count);
    if (recorded.empty()) {
      // The room x5 with its pole, its depth standard z between Attila's own planes.
      constexpr double NEAR_PLANE = 1;
      constexpr double FAR_PLANE = 13000;
      const Scene scene = Build(four[3]);
      Matrix projection = {};
      projection[0][0] = 1 / A, projection[1][1] = 1 / B, projection[2][2] = FAR_PLANE / (FAR_PLANE - NEAR_PLANE), projection[2][3] = 1;
      projection[3][2] = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
      const Matrix identity = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
      ToRegisters(identity, 1, &camera);
      ToRegisters(projection, 5, &camera);
      camera[25 * 4] = NEAR_PLANE, camera[(25 * 4) + 1] = FAR_PLANE;
      for (const int size : {27, 29}) {
        camera[size * 4] = WIDTH, camera[(size * 4) + 1] = HEIGHT, camera[(size * 4) + 2] = 1.f / WIDTH, camera[(size * 4) + 3] = 1.f / HEIGHT;
      }
      std::vector<std::array<float, 4>> colours(count);
      for (size_t i = 0; i < count; ++i) {
        depths[i] = (scene.surface[i] == 0) ? 1.f : static_cast<float>(FAR_PLANE / (FAR_PLANE - NEAR_PLANE) * (1 - (NEAR_PLANE * scene.depth[i])));
        lights[i] = NORMAL_LIGHTS[scene.surface[i]];
        colours[i] = {lights[i][0], lights[i][1], lights[i][2], 0.f};
      }
      return Motion(passes, four[3].name, camera, Make(WIDTH, HEIGHT, RGBA32, 1, colours.data()), Make(WIDTH, HEIGHT, RGBA32, 1, scene.normal.data()),
                    Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, depths.data()), depths, lights, speed, moving, resolve, denoise, only_take);
    }
    const auto camera_file = ReadFile(recorded + "\\camera.bin");
    const auto light_file = ReadFile(recorded + "\\light.bin");
    const auto normal_file = ReadFile(recorded + "\\normal.bin");
    const auto depth_file = ReadFile(recorded + "\\depth.bin");
    if (camera_file.size() != sizeof(camera) || light_file.size() != count * 4 || normal_file.size() != count * 16 || depth_file.size() != count * 4) {
      std::printf("the frame's files are not whole\n");
      return 3;
    }
    std::memcpy(camera.data(), camera_file.data(), sizeof(camera));
    std::memcpy(depths.data(), depth_file.data(), depth_file.size());
    for (size_t i = 0; i < count; ++i) {
      uint32_t packed = 0;
      std::memcpy(&packed, light_file.data() + (i * 4), 4);
      lights[i] = {SmallFloat(packed & 0x7FFu, 6), SmallFloat((packed >> 11) & 0x7FFu, 6), SmallFloat(packed >> 22, 5)};
    }
    return Motion(passes, recorded.substr(recorded.find_last_of("\\/") + 1), camera, Make(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, 1, light_file.data()),
                  Make(WIDTH, HEIGHT, RGBA32, 1, normal_file.data()), Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 1, depth_file.data()), depths, lights, speed, moving,
                  resolve, denoise, only_take);
  }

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
      {.name = "S [OURS]", .mutations = OwnForm({F1}, Element(DISK_REACH, "1.f")), .reads_thickness = true, .inputs = Inputs::PLANE},
      {.name = "S + F3 [OURS]",
       .mutations = OwnForm({F1, F3_REACH, F3_STEPS}, Element(SPHERE_REACH, "1.f")),
       .reach = Reach::F3,
       .reads_thickness = true,
       .inputs = Inputs::PLANE},
      {.name = "S + P [OURS]", .mutations = OwnForm({F1, P}, Element(DISK_REACH, "1.f")), .reach = Reach::P, .reads_thickness = true, .inputs = Inputs::PLANE},
      {.name = "F1 + P, density", .mutations = {F1, P, DENSITY}, .reach = Reach::P, .reads_thickness = true},
      {.name = "S + P, one pixel's light [OURS]",
       .mutations = OwnForm({F1, P}, Element(DISK_REACH, "1.f")),
       .reach = Reach::P,
       .reads_thickness = true,
       .inputs = Inputs::PLANE,
       .light = LightForm::PICKED},
      {.name = "F1 + P, density, one pixel's light", .mutations = {F1, P, DENSITY}, .reach = Reach::P, .reads_thickness = true, .light = LightForm::PICKED},
      {.name = "S + P, levels one texel's light [OURS]",
       .mutations = OwnForm({F1, P}, Element(DISK_REACH, "1.f")),
       .reach = Reach::P,
       .reads_thickness = true,
       .inputs = Inputs::PLANE,
       .light = LightForm::LEVELS_PICKED},
      {.name = "S + P, density, levels one texel's light [OURS]",
       .mutations = OwnForm({F1, P, DENSITY}, Element(DISK_REACH, "1.f")),
       .reach = Reach::P,
       .reads_thickness = true,
       .inputs = Inputs::PLANE,
       .light = LightForm::LEVELS_PICKED},
      {.name = "S + P, density, texel, levels one texel's light [OURS]",
       .mutations = OwnForm({F1, P, DENSITY}, Element(DISK_REACH, "1.f", false, true)),
       .reach = Reach::P,
       .reads_thickness = true,
       .inputs = Inputs::PLANE,
       .light = LightForm::LEVELS_PICKED},
      {.name = "S + P, density, texel, 2 directions, levels one texel's light [OURS]",
       .mutations = OwnForm({F1, P, DENSITY, TWO_DIRECTIONS}, Element(DISK_REACH, "1.f", false, true)),
       .reach = Reach::P,
       .reads_thickness = true,
       .inputs = Inputs::PLANE,
       .light = LightForm::LEVELS_PICKED},
      {.name = "C0 today, levels one texel's light", .mutations = {}, .reads_thickness = true, .light = LightForm::LEVELS_PICKED},
      {.name = "F1 + P, density, levels one texel's light", .mutations = {F1, P, DENSITY}, .reach = Reach::P, .reads_thickness = true, .light = LightForm::LEVELS_PICKED},
  };
  // Printed, no arm of the contest (sec. 6.4): S with a body of two step spacings (k = 2) under the paper's reach in every
  // cell of every_arm, under cut + F3 on the floors in strips.
  std::vector<Arm> printed_arms = {
      {.name = "S k2 + P (printed)", .mutations = OwnForm({F1, P}, Element(DISK_REACH, "2.f")), .reach = Reach::P, .reads_thickness = true, .inputs = Inputs::PLANE},
      {.name = "S k2 + F3 (printed)",
       .mutations = OwnForm({F1, F3_REACH, F3_STEPS}, Element(SPHERE_REACH, "2.f")),
       .reach = Reach::F3,
       .reads_thickness = true,
       .inputs = Inputs::PLANE},
  };
  // Controls (sec. 6.3): C1, C2, C8 on O1x (and C1, C2 on C0, printed), C6 = O1x with the cap kept.
  std::vector<Arm> controls = {
      {.name = "C1 on O1x: emitter at the receiver", .mutations = {F1, R5, EXACT, EMITTER}},
      {.name = "C2 on O1x: light x 0.8", .mutations = {F1, R5, EXACT, DARKER}},
      {.name = "C6 on O1x: the cap kept", .mutations = {R5, EXACT}},
      {.name = "C8 on O1x: share x 1.01", .mutations = {F1, R5, EXACT, BRIGHTER}},
      {.name = "C1 on C0 (printed)", .mutations = {EMITTER}, .reads_thickness = true},
      {.name = "C2 on C0 (printed)", .mutations = {DARKER}, .reads_thickness = true},
      // The own form's (sec. 6.3), from index 6 on.
      {.name = "C4 on S: the slab alone", .mutations = OwnForm({F1}, Element(DISK_REACH, "1.f", true)), .reads_thickness = true, .inputs = Inputs::PLANE},
      {.name = "C6 on S: the cap kept", .mutations = OwnForm({}, Element(DISK_REACH, "1.f")), .reads_thickness = true, .inputs = Inputs::PLANE},
      {.name = "C7 on S: the G-buffer's plane",
       .mutations = OwnForm({F1}, Element(DISK_REACH, "1.f")),
       .reads_thickness = true,
       .inputs = Inputs::GBUFFER_AS_PLANE},
      {.name = "C9 on S + F3: Thickness alone",
       .mutations = OwnForm({F1, F3_REACH, F3_STEPS}, Element(SPHERE_REACH, "0.f")),
       .reach = Reach::F3,
       .reads_thickness = true,
       .inputs = Inputs::PLANE},
  };
  // Block H (R-1993 rev 1.1): every arm's twin with the fill, in `arms` order (G7f; O1x's twin is C8f's base), then
  // C8f (C8's mutant + the fill: G7f's upper side must fail), C2f (C2's + the fill: its lower side must fail) and C2d
  // (a dip in frame 0 + the fill: the per-frame lower side must fail, so the MIN target is read).
  std::vector<Arm> furnace;
  for (const Arm& arm : arms) {
    std::vector<Mutation> mutations = arm.mutations;
    mutations.push_back(FILL);
    furnace.push_back({.name = arm.name + " + fill",
                       .mutations = std::move(mutations),
                       .reach = arm.reach,
                       .reads_thickness = arm.reads_thickness,
                       .inputs = arm.inputs,
                       .light = arm.light});
  }
  furnace.push_back({.name = "C8f on O1x: share x 1.01 + fill", .mutations = {F1, R5, EXACT, BRIGHTER, FILL}});
  furnace.push_back({.name = "C2f on O1x: light x 0.8 + fill", .mutations = {F1, R5, EXACT, DARKER, FILL}});
  furnace.push_back({.name = "C2d on O1x: frame 0 x 0.97 + fill", .mutations = {F1, R5, EXACT, FILL, DIP}});
  // --trim: the arms in question, the controls' bases (O1x; S + F3 for C9 and C10) and the controls.
  if (!own.empty() && own != "A" && own != "B" && own != "C" && own != "D") {
    std::printf("--own takes A, B, C or D\n");
    return 2;
  }
  const std::string own_name = own.empty()   ? "S + P, one pixel's light [OURS]"
                               : (own == "A") ? "S + P, levels one texel's light [OURS]"
                               : (own == "B") ? "S + P, density, levels one texel's light [OURS]"
                               : (own == "C") ? "S + P, density, texel, levels one texel's light [OURS]"
                                              : "S + P, density, texel, 2 directions, levels one texel's light [OURS]";
  std::vector<std::string> in_question = {"C0 today", "F1 + P", "F1 + P, density", "S + P [OURS]", own_name};
  if (own == "C") in_question.push_back("S + P, density, levels one texel's light [OURS]");
  if (own == "D") in_question.push_back("S + P, density, texel, levels one texel's light [OURS]");
  if (own.empty()) {
    in_question.push_back("F1 + P, density, one pixel's light");
  } else {
    in_question.insert(in_question.end(), {"C0 today, levels one texel's light", "F1 + P, density, levels one texel's light"});
  }
  const auto drawn_in_trim = [&](const std::string& name) {
    const std::string arm = name.substr(0, name.find(" + fill"));
    return std::ranges::find(in_question, arm) != in_question.end() || arm == "O1x [OURS-part]" || name == "S + F3 [OURS]"
           || (name.size() > 1 && name[0] == 'C' && !name.starts_with("C0") && !name.ends_with("(printed)"));
  };
  // --self: S and the forms whose receiver gate or exact places leave them no other self-light.
  const std::vector<std::string> in_self_cells = {"S + P [OURS]", "O1c + P", "O1x + P", "F1 + P", "C0 today"};
  for (auto* list : {&arms, &printed_arms, &controls, &furnace}) {
    for (Arm& arm : *list) {
      if (trim && !drawn_in_trim(arm.name)) continue;
      if (self_cells && std::ranges::find(in_self_cells, arm.name) == in_self_cells.end()) continue;
      bool found = true;
      arm.shader = PixelShader(Compile("light_bounce_trace.ps_5_0.hlsl", "ps_5_0", arm.mutations, &found));
      Invalid(arm.shader != nullptr && found, "source text of %s found and compiled (%zu mutations)", arm.name.c_str(), arm.mutations.size());
      if (!arm.shader) return 3;
    }
  }
  if (compile_only) {
    std::printf("COMPILED: %d INVALID  [%.0f s]\n", invalid, elapsed());
    return (invalid == 0) ? 0 : 1;
  }
  if (self_cells) {
    for (const Geometry& room : {four[0], four[2]}) {
      const Scene scene = Build(room);
      const Prepared channels = Prepare(scene, LightSet::CHANNELS, room, passes);
      const Reference texels = ReferenceTexels(scene);
      for (const Config& config : {OFF_OFF, SHIPPED}) {
        std::printf("\n== %s, %s: each surface's own light on its own texels, mean over the 64 frames (largest texel)\n", room.name.c_str(), config.name);
        for (const std::string& name : in_self_cells) {
          const Arm& arm = *std::ranges::find(arms, name, &Arm::name);
          for (const LightForm form : {LightForm::MEAN, LightForm::PICKED, LightForm::LEVELS_PICKED, LightForm::PREPARE_PICKED}) {
            const Traced traced = Trace(channels, passes, arm.shader.Get(), arm.inputs, Settings(room.radius, config.thickness, 32, config.auto_thickness, config.backface),
                                        texels.texels, form);
            std::printf("   %-14s %-34s |", name.c_str(), LIGHT_FORM_NAMES[static_cast<int>(form)]);
            for (int c = 0; c < 3; ++c) {
              double sum = 0;
              double largest = 0;
              int count = 0;
              for (size_t k = 0; k < traced.mean.size(); ++k) {
                if (texels.surface[k] != GATED_SURFACES[c]) continue;
                sum += traced.mean[k][c];
                largest = std::max(largest, traced.mean[k][c]);
                ++count;
              }
              std::printf(" %s %.4f %% (%.2f %%)", SURFACE_NAMES[GATED_SURFACES[c]], 100 * sum / std::max(count, 1), 100 * largest);
            }
            std::printf("\n");
          }
        }
        std::printf("   [%.1f s]\n", elapsed());
      }
    }
    std::printf("SELF CELLS: %d INVALID  [%.0f s]\n", invalid, elapsed());
    return (invalid == 0) ? 0 : 1;
  }
  const auto arm_named = [&](const std::string& name) -> const Arm& {
    for (const Arm& arm : arms) {
      if (arm.name == name) return arm;
    }
    return arms.front();
  };
  for (const auto* list : {&arms, &printed_arms}) {
    for (const Arm& arm : *list) {
      if (!arm.shader) continue;
      std::printf("@arm\t%s\t%s\t%d\t%d\n", arm.name.c_str(), REACH_NAMES[static_cast<int>(arm.reach)], arm.official ? 1 : 0, (list == &printed_arms) ? 1 : 0);
    }
  }

  std::map<std::string, Tally> tallies;
  std::string bar_lines;  // gate.py's lines of the tallied bars, printed at the end
  std::map<std::string, CellResult> results;  // "<cell>|<arm>"
  const auto tally = [&](const std::string& arm, const std::string& what, bool pass) {
    Tally& entry = tallies[arm];
    bar_lines += "@bar\t" + arm + "\t" + what + (pass ? "\t1\n" : "\t0\n");
    if (pass) {
      ++entry.passed;
    } else {
      ++entry.failed;
      entry.failures.push_back(what);
    }
  };

  // One scene's state: its G-buffer, its prepared light (NORMAL), its references (two seeds).
  struct State {
    Geometry room;
    Scene scene;
    Prepared prepared;
    Reference reference;
    Reference second;
    // V1's L1 (the reference against its second seed) by domain (E_vis sphere, disk) and facing: W2's and W3's margin.
    std::array<std::array<double, 2>, 2> noise = {};
  };
  // Draws an arm-cell once (drawn again only where the arm reads a setting that differs: the cache is per state and light).
  std::map<std::string, Traced> drawn;
  const auto draw = [&](const State& state, const Prepared& prepared, const char* light_name, const Arm& arm, const Config& config, UINT steps) -> const Traced& {
    char key[256];
    std::snprintf(key, sizeof(key), "%s|%s|%s|%d|%d|%u|%.3f", state.room.name.c_str(), light_name, arm.name.c_str(), config.auto_thickness ? 1 : 0,
                  config.backface ? 1 : 0, steps, arm.reads_thickness ? config.thickness : -1.f);
    if (const auto found = drawn.find(key); found != drawn.end()) return found->second;
    WaitQuiet();
    if (!arm.shader) {
      std::printf("%s is not compiled in this run\n", arm.name.c_str());
      std::exit(3);
    }
    const LightBounceConstants lb = Settings(state.room.radius, config.thickness, steps, config.auto_thickness, config.backface);
    return drawn.emplace(key, Trace(prepared, passes, arm.shader.Get(), arm.inputs, lb, state.reference.texels, arm.light)).first->second;
  };

  const auto open_state = [&](const Geometry& room) {
    WaitQuiet();
    const double started = elapsed();
    State state = {.room = room, .scene = Build(room)};
    state.prepared = Prepare(state.scene, LightSet::NORMAL, room, passes);
    state.reference = MakeReference(room, state.scene, state.prepared, 7);
    state.second = MakeReference(room, state.scene, state.prepared, 1000003);
    for (const Domain domain : {SPHERE_VIS, DISK_VIS}) {
      for (const bool front : {false, true}) {
        state.noise[domain][front ? 1 : 0] =
            Compare(Values(state.second, domain, front, NORMAL_LUMINANCE), Values(state.reference, domain, front, NORMAL_LUMINANCE), state.reference.surface).error;
      }
    }
    drawn.clear();
    std::printf("\n== %s (radius %.0f m%s%s%s; Quarter %u x %u, frames 0-%u, %d rays, %zu reference texels)  [%.0f s, set up %.0f s]\n", room.name.c_str(),
                room.radius, room.pole ? ", the pole" : "", (room.bump > 0) ? ", normals tilted up to 0.2 rad" : "",
                (room.near_plane > 0) ? (room.d16 ? ", D16 depth" : ", D24 depth") : "", TRACE_WIDTH, TRACE_HEIGHT, frames - 1, RAYS,
                state.reference.texels.size(), elapsed(), elapsed() - started);
    if (room.near_plane > 0) std::printf("   near %.5f m, far 100 km, standard z\n", room.near_plane);
    if (room.slope > 0) std::printf("   floor in strips: slope +-%.1f rad, period %.2f m\n", room.slope, 2 * StripHalf(room.size));
    {
      // Printed: F4's normal, as S's prepare stored it, against the exact geometric one at the reference texels.
      std::vector<double> errors;
      for (size_t k = 0; k < state.reference.texels.size(); ++k) {
        const size_t i = state.reference.texels[k];
        const size_t x = (i % TRACE_WIDTH) * SCALE;
        const size_t y = (i / TRACE_WIDTH) * SCALE;
        const V3 exact = SurfaceNormal(room, state.reference.surface[k], Position(static_cast<double>(x), static_cast<double>(y), state.scene.depth[(y * WIDTH) + x]));
        errors.push_back(std::acos(std::clamp(std::abs(Dot(state.prepared.cpu_plane[i], exact)), 0.0, 1.0)));
      }
      std::sort(errors.begin(), errors.end());
      std::printf("   (information) F4's normal (S's prepare) against the exact one: p50 %.4f, p90 %.4f, p99 %.4f, largest %.4f rad over %zu texels\n",
                  errors[errors.size() / 2], errors[(errors.size() * 9) / 10], errors[(errors.size() * 99) / 100], errors.back(), errors.size());
    }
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
    // gate.py's line: cell, scene, configuration, steps, gated, arm; bias, L1, the three surfaces' bias and texels; the
    // same against E_all; V1's L1 of this reference.
    std::printf("@score\t%s\t%s\t%s\t%u\t%d\t%s\t%.5f\t%.5f", cell.c_str(), state.room.name.c_str(), config.name, steps, gated ? 1 : 0, arm.name.c_str(),
                result.all.bias, result.all.error);
    for (const int surface : GATED_SURFACES) std::printf("\t%.5f\t%zu", result.surfaces[surface].bias, result.surfaces[surface].texels);
    std::printf("\t%.5f\t%.5f", result.against_all.bias, result.against_all.error);
    for (const int surface : GATED_SURFACES) std::printf("\t%.5f", result.surfaces_all[surface].bias);
    std::printf("\t%.5f\n", state.noise[disk ? 1 : 0][config.backface ? 1 : 0]);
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
  every_arm.push_back(printed_arms.data());
  std::vector<const Arm*> strip_arms = every_arm;  // on the floors in strips
  strip_arms.push_back(&printed_arms[1]);
  const auto failed = [&](const Arm* arm) { return tallies[arm->name].failed > 0; };
  const Arm* const own_form = &arm_named(own_name);
  std::printf("@own\t%s\n", own_name.c_str());
  std::vector<const Arm*> compared = strip_arms;  // --trim, outside block A: S and what it is compared with
  if (trim) {
    compared = {&arm_named("F1 + P"), &arm_named("F1 + P, density"), own_form};
    // Block A alone also draws the forms' other light (information).
    every_arm.clear();
    for (const std::string& name : in_question) every_arm.push_back(&arm_named(name));
    strip_arms = compared;
  }
  // The arms whose own bars alone a cell reads: --trim leaves out the ones that failed a bar before.
  const auto still_in = [&](std::vector<const Arm*> list) {
    if (trim) std::erase_if(list, failed);
    return list;
  };
  // A scene starts: its part's name for gate.py; --trim: false once S failed a gated bar.
  const auto starts = [&](char block, size_t scene) {
    if (trim && block != 'A' && failed(own_form)) {
      std::printf("\n== %c%zu left out: %s failed a gated bar, every verdict is decided\n", block, scene, own_name.c_str());
      return false;
    }
    std::printf("@part\t%c%zu\n", block, scene);
    return true;
  };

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
    const Prepared channels = Prepare(state.scene, LightSet::CHANNELS, state.room, passes);
    Prepared white;
    if (with_white) white = Prepare(state.scene, LightSet::WHITE, state.room, passes);
    for (const Config& config : {OFF_OFF, SHIPPED}) {
      const std::string cell = cell_name(state.room, config, 32);
      std::printf("  -- G5 (one surface lit, the others 0: its own texels' mean / its light, bar <= 0.2 %%): %s\n", cell.c_str());
      std::vector<const Arm*> alone = still_in(every_arm);
      if (trim && state.room.name == "room r3") alone.insert(alone.begin(), &arms.front());  // C0, the control
      for (const Arm* arm : alone) {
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
      std::vector<const Arm*> list = still_in(every_arm);
      if (trim && state.room.name == "room r3") list.insert(list.begin(), &arms.front());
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
      if (skipped(static_cast<size_t>(&room - four.data())) || !starts('A', static_cast<size_t>(&room - four.data()))) continue;
      const State state = open_state(room);
      validate(state, 2);
      const bool with_controls = !trim || room.name == "room r3";
      for (const Config& config : {SHIPPED, OFF_OFF, OFF_ON, ON_OFF, ON_ON}) {
        run_cell(state, config, 32, true, every_arm);
        const std::string cell = cell_name(room, config, 32);
        const CellResult& c0 = results[cell + "|" + arms.front().name];
        ++c0_cells;
        c0_g1_failed += c0.g1 ? 0 : 1;
        if (config.name == SHIPPED.name && with_controls) {
          std::printf("  -- controls (%s)\n", cell.c_str());
          const CellResult c2 = evaluate(state, controls[1], config, 32, false, cell);
          Invalid(std::abs(c2.all.bias) > 0.10, "   C2 CONTROL light x 0.8 on O1x must FAIL G1: bias %+.4f", c2.all.bias);
          const CellResult c6 = evaluate(state, controls[2], config, 32, false, cell);
          Invalid(std::abs(c6.all.bias) > 0.10, "   C6 CONTROL the cap kept on O1x must FAIL G1: bias %+.4f", c6.all.bias);
          const CellResult c6_own = evaluate(state, controls[7], config, 32, false, cell);
          Invalid(std::abs(c6_own.all.bias) > 0.10, "   C6 CONTROL the cap kept on S must FAIL G1: bias %+.4f", c6_own.all.bias);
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
            if (!trim) evaluate(state, controls[4], config, 32, false, cell);
            if (!trim) evaluate(state, controls[5], config, 32, false, cell);
            for (const Arm* arm : std::array<const Arm*, 3>{&arms.front(), &arm_named(trim ? "F1 + P, density" : "O1x [OURS-part]"), own_form}) {
              // A/A: the trace twice (frames 0-3) bit-equal, frame by frame.
              const LightBounceConstants lb = Settings(room.radius, config.thickness, 32, config.auto_thickness, config.backface);
              bool equal = true;
              for (UINT frame = 0; frame < 4; ++frame) {
                const auto first = trace_frame(state.prepared, arm->shader.Get(), arm->inputs, lb, frame, arm->light);
                equal = equal && first == trace_frame(state.prepared, arm->shader.Get(), arm->inputs, lb, frame, arm->light);
              }
              Invalid(equal, "   A/A %s: the trace twice (frames 0-3) bit-equal", arm->name.c_str());
            }
          }
        }
        if (config.name == OFF_OFF.name && with_controls) {
          // C4 at the configuration its model lines are for (Thickness 0.15 m, Auto Thickness off).
          std::printf("  -- controls (%s)\n", cell.c_str());
          const CellResult c4 = evaluate(state, controls[6], config, 32, false, cell);
          Invalid(std::abs(c4.all.bias) > 0.10, "   C4 CONTROL the slab alone on S must FAIL G1: bias %+.4f", c4.all.bias);
        }
      }
      if (room.name == "room+pole r3") {
        // C5: a thin thing made thick (Thickness x 30) on the own form, both configurations, cut + F3 and P.
        for (const Config& config : {Config{"4.50 m (x 30), Auto off, Back-Face off", 30 * THICKNESS, false, false},
                                     Config{"3.00 m (x 30), Auto on, Back-Face off", 30 * SHIPPED_THICKNESS, true, false}}) {
          const std::string cell = cell_name(room, config, 32);
          std::printf("  -- controls (%s)\n", cell.c_str());
          for (const std::string& name : {std::string("S + F3 [OURS]"), std::string("S + P [OURS]"), own_name}) {
            if (trim && (config.auto_thickness || name != own_name)) continue;
            const CellResult c5 = evaluate(state, arm_named(name), config, 32, false, cell);
            const bool g4 = std::all_of(GATED_SURFACES.begin(), GATED_SURFACES.end(), [&](int surface) {
              return c5.surfaces[surface].texels < 100 || std::abs(c5.surfaces[surface].bias) <= 0.12;
            });
            Invalid(!c5.g1 || !g4, "   C5 CONTROL Thickness x 30 on %s must FAIL G1 or G4: bias %+.4f, side %+.3f floor %+.3f back %+.3f", name.c_str(), c5.all.bias,
                    c5.surfaces[1].bias, c5.surfaces[2].bias, c5.surfaces[4].bias);
          }
        }
      }
      if (room.pole && trim && room.size > 1) continue;  // C3 once, in the smaller pole room
      if (room.pole) {
        // C3: Back-Face Rejection on / off moves the pole room's sum (C0 at 0.15 m, Auto off; every arm printed).
        for (const Arm* arm : trim ? std::vector<const Arm*>{&arms.front()} : every_arm) {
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
        self_light_and_white(state, true, with_controls);
      }
      std::printf("   private %.1f GB (peak %.1f)\n", tw_test::PrivateGb(false), tw_test::PrivateGb(true));
    }
  }

  // B: G9, the G-buffer normals tilted (both plain rooms), both configurations and once with Back-Face on.
  if (want('B')) {
    size_t scene = 0;
    for (const Geometry& base : {four[0], four[2]}) {
      if (skipped(scene++) || !starts('B', scene - 1)) continue;
      Geometry room = base;
      room.name += ", G9 normals tilted";
      room.bump = 0.2;
      const State state = open_state(room);
      validate(state, 2);
      for (const Config& config : {SHIPPED, OFF_OFF, SHIPPED_BACKFACE}) run_cell(state, config, 32, true, trim ? compared : every_arm);
      if (trim && room.size > 1) continue;
      const CellResult c7 = evaluate(state, controls[8], OFF_OFF, 32, false, cell_name(room, OFF_OFF, 32));
      Invalid(std::abs(c7.surfaces[1].bias) > 0.12, "   C7 CONTROL the G-buffer's normal as the element's plane must FAIL G4 on the side wall: %+.3f",
              c7.surfaces[1].bias);
      if (first_only) break;
    }
  }

  // C: G9g, the floor in strips at 0.1 and 0.2 rad (gated), room r3 and room x5 r20, both configurations.
  const auto rough = [&](char block, double slope, size_t first_scene, bool gated, const std::vector<UINT>& step_counts, const std::vector<const Arm*>& list) {
    size_t scene = first_scene;
    for (const Geometry& base : {four[0], four[2]}) {
      if (skipped(scene++) || !starts(block, scene - 1)) continue;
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
      if (gated && slope == 0.2 && room.size == 5) {
        const CellResult c9 = evaluate(state, controls[9], OFF_OFF, 32, false, cell_name(room, OFF_OFF, 32));
        const bool g4 = std::all_of(GATED_SURFACES.begin(), GATED_SURFACES.end(), [&](int surface) {
          return c9.surfaces[surface].texels < 100 || std::abs(c9.surfaces[surface].bias) <= 0.12;
        });
        Invalid(!g4, "   C9 CONTROL S + F3 with Thickness alone as its body must FAIL G4: side %+.3f floor %+.3f back %+.3f", c9.surfaces[1].bias,
                c9.surfaces[2].bias, c9.surfaces[4].bias);
      }
      if (first_only) break;
    }
  };
  if (want('C')) {
    rough('C', 0.1, 0, true, {32}, strip_arms);
    rough('C', 0.2, 2, true, {32}, strip_arms);
  }

  // D: G9d, the depth D24 UNORM (0.1 m / 100 km, standard z), room r3, room x5 r20, room x20 r20; G5 on the plain two.
  if (want('D')) {
    size_t scene = 0;
    for (const Geometry& base : {four[0], four[2], flat("room x20 r20", 20, false, 20)}) {
      if (skipped(scene++) || !starts('D', scene - 1)) continue;
      Geometry room = base;
      room.name += ", G9d D24";
      room.near_plane = G9D_NEAR;
      const State state = open_state(room);
      validate(state, 1);
      for (const Config& config : {OFF_OFF, SHIPPED}) run_cell(state, config, 32, true, trim ? compared : every_arm);
      if (room.size <= 5) self_light_and_white(state, false, false);
      if (first_only) break;
    }
    // C10: room x5 r20 on a D16 depth of the same near / far, too coarse to hold a plane: the own form must fail.
    if (!skipped(3) && !first_only && starts('D', 3)) {
      Geometry room = four[2];
      room.name += ", C10 D16";
      room.near_plane = G9D_NEAR;
      room.d16 = true;
      const State state = open_state(room);
      for (const Config& config : {OFF_OFF, SHIPPED}) {
        const std::string cell = cell_name(room, config, 32);
        std::printf("  -- controls (%s)\n", cell.c_str());
        for (const char* name : {"C0 today", "S + F3 [OURS]", "S + P [OURS]"}) {
          if (trim && (config.auto_thickness || std::string(name) != "S + F3 [OURS]")) continue;
          const CellResult c10 = evaluate(state, arm_named(name), config, 32, false, cell);
          if (std::string(name) != "S + F3 [OURS]") continue;
          const bool g4 = std::all_of(GATED_SURFACES.begin(), GATED_SURFACES.end(), [&](int surface) {
            return c10.surfaces[surface].texels < 100 || std::abs(c10.surfaces[surface].bias) <= 0.12;
          });
          Invalid(!c10.g1 && !g4, "   C10 CONTROL a D16 depth: %s must FAIL G1 and G4: bias %+.4f, side %+.3f floor %+.3f back %+.3f", name, c10.all.bias,
                  c10.surfaces[1].bias, c10.surfaces[2].bias, c10.surfaces[4].bias);
        }
      }
    }
    // Attila 64's own cell (sec. 5.5's rule; outside W1's set): its depth's quantum at its far plane. Printed with its bars.
    if (!skipped(4) && !first_only && starts('D', 4)) {
      Geometry room = flat("room x20 r20", 20, false, 20);
      room.name += ", G9d Attila far";
      room.near_plane = G9D_NEAR_ATTILA;
      const State state = open_state(room);
      for (const Config& config : {OFF_OFF, SHIPPED}) {
        const std::string cell = cell_name(room, config, 32);
        std::printf("  -- %s (Attila 64's own cell, not W1's: its quantum over the distance 7.7e-4 at the far wall)\n", cell.c_str());
        for (const char* name : {"C0 today", "F1 + P", "F1 + P, density", "O1x + F3", "O1x + P", "O1c + P", "S + F3 [OURS]", own_name.c_str()}) {
          if (trim && std::ranges::find(in_question, name) == in_question.end()) continue;
          const CellResult own = evaluate(state, arm_named(name), config, 32, false, cell);
          const bool g4 = std::all_of(GATED_SURFACES.begin(), GATED_SURFACES.end(), [&](int surface) {
            return own.surfaces[surface].texels < 100 || std::abs(own.surfaces[surface].bias) <= 0.12;
          });
          std::printf("   %s here: G1 %s G2 %s G4 %s\n", name, own.g1 ? "pass" : "FAIL", (own.all.error <= 0.20) ? "pass" : "FAIL", g4 ? "pass" : "FAIL");
        }
      }
    }
  }

  // E: G8 printed, every arm at 16 and 8 steps, the four scenes, both configurations.
  if (want('E')) {
    for (const Geometry& room : four) {
      if (skipped(static_cast<size_t>(&room - four.data())) || !starts('E', static_cast<size_t>(&room - four.data()))) continue;
      const State state = open_state(room);
      for (const Config& config : {SHIPPED, OFF_OFF}) {
        for (const UINT steps : {16u, 8u}) run_cell(state, config, steps, false, trim ? compared : every_arm);
      }
      if (first_only) break;
    }
  }

  // F: G9g at 0.3 and 0.4 rad, printed against E_vis and E_all, every arm (the re-check's MUST 1).
  if (want('F')) {
    rough('F', 0.3, 0, false, {32}, still_in(strip_arms));
    rough('F', 0.4, 2, false, {32}, still_in(strip_arms));
  }

  // G: G9g at 0.1 and 0.2 rad, 16 and 8 steps, printed: O1c, O1x and S under cut + F3 and under P (sec. 6.4).
  if (want('G')) {
    std::vector<const Arm*> lower = {&arm_named("O1c + F3"), &arm_named("O1x + F3"),      &arm_named("O1c + P"),
                                           &arm_named("O1x + P"),  &arm_named("S + F3 [OURS]"), own_form};
    if (trim) lower = still_in(strip_arms);
    rough('G', 0.1, 0, false, {16, 8}, lower);
    rough('G', 0.2, 2, false, {16, 8}, lower);
  }

  // H (R-1993 rev 1.1): the white furnace in G7's four cells (both plain rooms, the shipped cell first). In the shipped
  // cells first the anchors (O1x and C8 without the fill: block A's G7 lines again), then in every cell C8f's base, C8f,
  // C2f and C2d, each with its Invalid line, and the 15 twins with G7f; last, the count of cells drawn. No validate():
  // V1 is gate 1217_0824's, and the anchors tie the references to it.
  if (want('H')) {
    // The anchors' four numbers as gate 1217_0824 printed them (snapshot 91dc83c19): bias, L1, largest cycle mean,
    // largest texel-frame. Printed beside this run's.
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
    size_t scene = 0;
    for (const Geometry& room : {four[0], four[2]}) {
      if (skipped(scene++) || !starts('H', scene - 1)) continue;
      const State state = open_state(room);
      const Prepared white = Prepare(state.scene, LightSet::WHITE, room, passes);
      for (const Config& config : {SHIPPED, OFF_OFF}) {
        const std::string cell = cell_name(room, config, 32);
        std::printf("  -- H furnace (R-1993: every surface's light 1 + the fill; G7f, C8f): %s\n", cell.c_str());
        const bool with_controls = !trim || (config.name == SHIPPED.name && room.size == 1);
        if (config.name == SHIPPED.name && with_controls) {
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
            // Information: that gate drew on WARP, so its fourth decimal may differ by rounding.
            std::printf("   ANCHOR %s, %s: \"%s\" (gate 1217_0824 line %d: \"%s\", %s)\n", room.name.c_str(), arm->name.c_str(), printed, line,
                        frozen.c_str(), (frozen == printed) ? "the same" : "NOT the same");
          }
        }
        if (!with_controls) {
          for (const Arm* arm : still_in(every_arm)) furnace_line(state, white, config, furnace[static_cast<size_t>(arm - arms.data())], arm);
          ++h_cells;
          continue;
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
        for (size_t i = 0; i < arms.size(); ++i) {
          if (trim && (std::ranges::find(every_arm, &arms[i]) == every_arm.end() || failed(&arms[i]))) continue;
          furnace_line(state, white, config, furnace[i], &arms[i]);
        }
        ++h_cells;
      }
      if (first_only) break;
    }
    // Every cell's Invalid lines are its own: a cell not drawn would leave no line, so the cells are counted.
    const int expected_cells = ((first_only || only_scene >= 0) ? 2 : 4);
    if (!trim || !failed(own_form)) Invalid(h_cells == expected_cells, "   H CELLS: %d of %d drawn", h_cells, expected_cells);
  }

  // The controls' verdicts across cells.
  std::printf("\n== controls across cells\n");
  if (want('A')) {
    Invalid(c0_cells > 0 && c0_g1_failed == c0_cells, "   C0 CONTROL must FAIL G1 in every flat gated cell: failed %d of %d", c0_g1_failed, c0_cells);
    if (only_scene < 0 || !four[std::min<size_t>(only_scene, four.size() - 1)].pole) {
      Invalid(c0_g5_cells > 0 && c0_g5_failed == c0_g5_cells, "   C0 CONTROL must FAIL G5: failed %d of %d G5 cells", c0_g5_failed, c0_g5_cells);
      Invalid(c0_g7_cells > 0 && c0_g7_failed == c0_g7_cells, "   C0 CONTROL must FAIL G7's first clause in every white-room cell: failed %d of %d",
              c0_g7_failed, c0_g7_cells);
    }
    // One gate, one verdict: C8 must fail G6 somewhere; a part's count alone is gate.py's to add up.
    std::printf("@c8\t%d\t%d\n", c8_g6_failed, c8_cells);
    if (only_scene < 0) Invalid(c8_g6_failed > 0, "   C8 CONTROL share x 1.01 must FAIL G6: failed in %d of %d cells", c8_g6_failed, c8_cells);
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
    if (!arm.shader) continue;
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
  std::printf("%s", bar_lines.c_str());
  for (const Arm& arm : printed_arms) {
    const Tally& entry = tallies[arm.name];
    std::printf("   (printed) %s: bars met %d, missed %d, mean L1 %.4f:", arm.name.c_str(), entry.passed, entry.failed, entry.error_sum / std::max(entry.cells, 1));
    for (const std::string& failure : entry.failures) std::printf(" %s;", failure.c_str());
    std::printf("\n");
  }
  std::printf("\n%s%s: %d INVALID  [%.0f s]\n", gate_run ? part.c_str() : "SMOKE ", (invalid == 0) ? "VALID" : "NOT VALID", invalid, elapsed());
  if (!gate_run) return 2;
  return (invalid == 0) ? 0 : 1;
}
