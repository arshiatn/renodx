// The screen-space shadows' extended march (twattila/screen_space_shadows.hpp, screen_space_lights.hpp and their shaders)
// on the graphics card, through the module's own Compute, OnThinDraw and OnLightDraw with Attila's embedded shaders (build32\
// twattila.include). tests.exe <fc24dbce's plain shaders, run.ps1's before_cso> [--time | --time-only | --block-skip |
// --block-skip-gpu | --block-skip-time-small | --gpu-cases | --writes-diagnosis | --near-light | --owner-gpu]
// The scenes: a ground plane 2 m below a camera looking 25 degrees down (60 degrees high), boxes on it, ray-traced on the
// CPU into the depth (and the G-buffer's colour, the banners' depth) and a reference shadow.
// 1. Rows off: the occlusion and the softened occlusion to the bit as fc24dbce's sss_depth / sss_setup / sss_bend / sss_blur
//    give them (sss_setup's dispatch list moved into sss_dispatch.hlsli; its arguments and parameters to the bit too), and
//    the extended march with nothing to do (no banners in view, Auto Thickness off) the plain march's to the bit, with
//    foliage marked (by the depth copies, Warhammer III's material byte, and Pharaoh's bytes with bit 128; CONTROL: its
//    water's bit 64 must differ). Pixels Bend's waves write twice in one dispatch vary between runs of the same shaders (both
//    sides', under 0.2% of the picture): RACY_RUNS (32) runs each in turns, up to 128 while a pixel is
//    apart: no value of one side's is the other's.
//    At 50%, 58% and 77% render scale (30, 35 and 46 samples, fade-outs 14, 19 and 30 after 16 hard ones) both marches
//    take the counts in fours (X27): the plain march's with 32, 36 and 48, 12, 16 and 28, to the bit. CONTROL (must
//    differ): fc24dbce's plain march with the odd counts.
// 2. Auto Thickness: a deep box and a thick wall the sun shines past towards the camera leak less light behind their
//    fronts (fewer ground pixels wrong against the reference), a pole no worse (5% + 20 pixels); 8 runs each in turns,
//    the pixels varying between runs (as case 1's) left out of both counts.
// 3. A red banner: its shadow lets Light Through Banners of the sun through (its occlusion its solid one's x 0.65, within
//    0.12), its filter is the banner's colour over its brightest channel (Coloured Shadows: green and blue taken, red
//    kept), none in the sun. Pharaoh's form (the sun at float 4, an sRGB colour, power 1): the same within 0.01; CONTROL: a
//    decoy direction at Attila's float 1 read there must differ. Below 100% (R-887: 2/3 and 1/2 of 960 x 540): the same
//    rules, the filter within 0.05 of 100%'s; CONTROL (must miss that): the found banner in render steps
//    (sss_bend_extended_find_control3). The shadow is measured where the banner's part on screen casts it.
// 4. Softer Away from the Caster: the penumbra each shadowed pixel gets is its caster's distance x tan(half the disk) in
//    render pixels (median within 25% of the reference caster's), growing away from a pole; the softened shadow's edge
//    widens with it. Softness 0 and the penumbra's texture not made: the sun draws read the occlusion (no pass softened it).
// 5. Torch and Fire Shadows: a light beside a box: its bit agrees with a ray-traced reference on 95% of the ground within
//    its reach, all bits set outside the rectangle its reach covers; of 100 lights (one repeated) the pick is the CPU's
//    partial_sort by the rays' score, in order, the repeat once. Pharaoh's 64-byte instances: the same light and bits.
// 6. Light Through Banners' replay: a banner's G-buffer draw drawn again after it: tagged (its depth the scene's) where it
//    stays in view, not where a later draw covers it, far elsewhere; the depth, targets (one kept at slot 6), shader,
//    rasterizer, depth and blend states as they were. The banners' depth is far again after each present (sss::Update, not
//    right before a draw: this card then loses 16 x 16 tiles of it) and holds the draws of its own frame alone, all of them,
//    also once made again (the row off and on).
// 7. Rows turned off (sss::Update): Coloured Shadows' filter (taken off t50 at the next sun draw), the penumbra, the
//    lights' objects, the banners' depth let go (their resources' last reference the test's), made again when turned on.
// 8. Shogun 2's own sun shadow passes (twshogun2completeedition/shaders/sss00 / sss01 / sss02, whose bytes changed since
//    fc24dbce: Bend's parameters as rows, Light Through Foliage's caster light) at the rows' defaults (shader_injection all
//    0: the game's parameters, foliage off) to the bit as fc24dbce's (run.ps1's csos) on the box scene: its depth, the sun's
//    Bend dispatches as sss_setup lists them, 4 cascades of random depths; 32 runs each in turns, as case 1 (up to 128 while
//    a pixel is apart; the varying ones all among those written twice). CONTROLS (must
//    differ): Bend's contrast row at 2 (sss00, sss01), the shadow map stability row at 2 (sss02).
// 9. Torch and Fire Shadows at a battle's light count (5120 instances in 128 draws, repeats and mirrored lights): with the
//    first 102 draws (4080: f6408aa1's pick saw 4096) every output as f6408aa1's sss_lights gives it (run.ps1's
//    sss_lights_f6408aa1.cso), with all the pick the CPU's of them all (R-2551). CONTROL: the CPU's
//    pick without the repeat test must differ. A torch on the camera's plane (clip w 0): its coordinate finite (X29, Bend's
//    w == 0 guard); CONTROL (must fail): f6408aa1's gives an infinite depth.
// 10. Shogun 2's Light Through Banners and Coloured Shadows through its extended passes (sss_distance / _cascades from this
//     tree) on case 3's banner: its shadow keeps the row's share of the sun, its filter is its colour, the cascades' version
//     the same; rows off the game's sss01 to the bit. CONTROLS (must fail): the banners' depth or the filter's target unbound.
// 11. Screen steps (O-SS5, plan_1117 designs\sss_scale_thickness.md W1-W8, W10): below 100% render scale the march
//     one sample a screen pixel between the render texels against the 100% march (A/A: half a render pixel's jitter);
//     each with a CONTROL that must fail (today's form C, render steps, or the module's shader with a test define), but
//     W6 (near the light: its controls numbers only, their difference under a render pixel by geometry).
// 12. Same surface near the far plane (X30): Softness's sss_blur keeps every tap on flat ground at 40-55% of a 16 m far
//     plane (its distance from the depth at infinity, A, sss_setup's); CONTROL (must fail): bc423ef9d's (1 / (1 - depth))
//     rejects some.
// 13. S1's groupshared tiers (TestTiers).
// 14. The block skip and the FarFade skip (bend_sss_gpu.hlsli; sss_e2's case 11): this tree's Bend passes against
//     50ba8be34's (run.ps1's e2_cso) over the design's matrix (Lengths 60-1920, render scales 100-33%, hard and fade-out
//     counts, Bend's flags, contrasts, foliage, banners + Coloured + Softer, a wall past FarFade, the sun in view, behind
//     and at the corners, torches 1 / 8 / 32, grass, dense pillars, a low sun, the sun along a wall) to the bit: every
//     pixel's writes (BEND_SSS_TEST_WRITES, in any order), every output (apart only where written twice); Shogun 2's
//     sss00 / sss01 / sss_foliage* / sss_distance* at 120 and 3840 samples too. The counter builds
//     (BEND_SSS_TEST_COUNTERS): no sample within the shadow window in a skipped block. CONTROLS (must fail): Rev 0's
//     sign-blind test, margins -1e-3 and -0.25, every block skipped. The *_steps shaders (below 100%) take neither skip
//     (run.ps1: their bytes 50ba8be34's), so its render scales below 100% march the 1920-tier plain shaders' module form.
// 15. Resolution (Experimental; sss_e2's case 12): at Full every output as 50ba8be34's (the atn-mods tip before the row;
//     run.ps1 builds these tests on its header, SSS_ROW_BEFORE, whose --resolution-dump writes them), as case 1, but
//     Softer's output in its PCSS form: other (FullOutput::pcss); 3/4, 1/2 and 1/4 against Full, their pictures side by
//     side in the build folder (TestResolution).
// 16. One writer a pixel (R-621; --gpu-cases: the hardware GPU at 3840 x 2160, amd64): no pixel written twice by
//     one dispatch but within 137 px of the light's point, no holes against Bend's every-writer build, the outputs the
//     same in 8 runs; CONTROLS (must fail): every writer's build, two mutants (TestOneWriter). The pinned comparisons of
//     cases 1-15 hold the old shaders' race where Bend's waves wrote a pixel twice (case 14: BEND_SSS_ALL_WRITES's
//     writes builds); run.ps1's byte checks take BEND_SSS_ALL_WRITES (Bend's bytes). Both forms: the default and Precise.
// 17. What casts near the sun's screen point (--near-light: the hardware GPU at 3840 x 2160, amd64): the sky, the border
//     past the screen and what stands past FarFade cast nothing, and NearLightShare 0.5 against Bend's 0 (TestNearLight).
// 19. No pixel of the picture without a ray (--rim: the hardware GPU at 3840 x 2160, amd64): the dispatch list with the sun
//     or a torch just outside the picture (TestRim). The pinned comparisons of cases 1 and 9 take Bend's own list on this
//     tree's side (run.ps1's list1_), those of cases 1, 8, 11 and 14 the march whose far plane casts, as in theirs.
// 20. The depth copy below 100% render scale (--rendered-depth: that alone): it writes the 8 x 8 groups the rendered part covers,
//     each of its pixels the scene's depth, and leaves the rest of the texture as it was; whatever the rest holds (three depths, a
//     different one a run), the occlusion, Softer's and the torches' bits are the same, with rays that leave the picture on each
//     side (TestRenderedDepth). At 278 x 157, and at 280 x 160: whole groups, so no written texel lies past the picture's edge.
// 21. What an off row leaves (--leftovers: that alone): Light Through Foliage's two depth copies (made by OnFoliageOrder) and the
//     Debug View's picture (made by OnTonemapDrawn) stay while their rows are on, are let go at the first present after they
//     go off, and are made again; the filter a sun draw left at t50 goes with its device. Debug View 2's red edge covers the
//     same share of the picture at 50% render scale as at 100%, the sun behind and in front of the camera; CONTROL (must
//     differ): fc24dbce's sss_debug, which takes the samples as render pixels (TestLeftovers).
// --time: on the hardware GPU at 3840 x 2160, each row's GPU time (median of 30 frames; Resolution 3/4, 1/2 and 1/4 of
// rows off, Coloured Shadows and Softer too), sss_bend at 100% to 33% render scale (O-SS5's A' against C, gate G1),
// torches near and far, the CPU time of a later light draw, and a battle's light draws with today's sss_lights and
// f6408aa1's. --time-only: that alone.
// --gpu-cases (amd64): case 16, then case 14's 4K form on the hardware GPU (SHOULD-1: against this tree's passes without
// the skips, ref_: the same positions and one writer a pixel, so its outputs vary only where the owned passes write a
// pixel twice a frame). --block-skip: case 14 alone at 480 x 270. --block-skip-gpu: the block skip's times on the hardware GPU at 3840 x 2160 (this
// tree's Bend passes with both skips compiled out, R-620's round in, against them as shipped; case 14's 480 x 270 frames
// are the default run's, which an x86 process holds); --block-skip-time-small: those rows' code at 480 x 270 (a smoke run).
// --owner-gpu: R-621's speed gate on the hardware GPU at 3840 x 2160 (TimeOwner). --block-skip-4k: case 14's 4K forms
// alone (Attila's and Shogun 2's). --block-skip-before-4k: case 14 alone against 50ba8be34's at 3840 x 2160. --replay: case 6
// alone.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <optional>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <deque>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <mutex>
#include <numeric>
#include <random>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>
#include "../tw_device.hpp"
#include "../tw_torch_score.hpp"
#include "src/games/twattila/screen_space_lights.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"
// The sites' pass_timing.hpp includes utils/settings.hpp (the add-on's NAME).
extern "C" __declspec(dllexport) const char* const NAME = "Screen-space shadows test";

// Shogun 2's shader_injection (case 8: a row's place in it).
namespace shogun2 {
#include "src/games/twshogun2completeedition/shared.h"
}  // namespace shogun2

using Microsoft::WRL::ComPtr;
using Vector = std::array<float, 3>;
using Matrix = std::array<std::array<float, 4>, 4>;  // m[row][column], row vectors: clip = position x m
namespace action = renodx::utils::command_action;
namespace sss = twattila::screen_space_shadows;
namespace lights = twattila::screen_space_lights;
using DrawContext = action::CommandContext<action::DrawArguments>;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

static std::mutex log_mutex;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::unique_lock lock(log_mutex);
  log_lines.emplace_back(message);
}

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
// R-817: run after LightFrames' first frame (the light objects made), before the march: the torch march's forms (and
// pick) in place of Attila's embedded light forms. UseBendPasses sets UseTodayLightForms (the cases' passes in the
// slots the march took before R-817); MakeDevice clears it.
static std::function<void()> use_light_forms;

static void MakeDevice() {
  sss::internal::runtime.objects = {};
  use_light_forms = nullptr;
  // The cases test their passes at every Length (--block-skip-gpu times BendShader's twins: it turns them on;
  // TestLightFormsCut tests the forms' Length cut on its own).
#ifndef SSS_ROW_BEFORE  // 50ba8be34's header (run.ps1's row-before build) has no skip twins
  sss::internal::use_skip_twins = false;
  lights::internal::light_forms_cut = false;
  lights::internal::light_cull_test = false;
  lights::internal::light_reach_floor = true;
#endif
  device.Reset();
  context.Reset();
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                      context.GetAddressOf())));
}

static ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("compile: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    std::exit(1);
  }
  return code;
}

static std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// ---- Geometry ---------------------------------------------------------------------------------------------------------

constexpr float NEAR_PLANE = 0.1f;
constexpr float FAR_PLANE = 2000.f;
constexpr float GROUND_Y = -2.f;
constexpr float TAN_HALF_Y = 0.57735027f;  // 60 degrees high

static Vector Normalize(Vector v) {
  const float length = std::sqrt((v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2]));
  return {v[0] / length, v[1] / length, v[2] / length};
}
static float Distance(const Vector& a, const Vector& b) {
  return std::sqrt(((a[0] - b[0]) * (a[0] - b[0])) + ((a[1] - b[1]) * (a[1] - b[1])) + ((a[2] - b[2]) * (a[2] - b[2])));
}

static Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix m = {};
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      for (int k = 0; k < 4; ++k) m[i][j] += a[i][k] * b[k][j];
    }
  }
  return m;
}

static Matrix Inverse(Matrix m) {
  Matrix inverse = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::fabs(m[row][column]) > std::fabs(m[pivot][column])) pivot = row;
    }
    std::swap(m[column], m[pivot]);
    std::swap(inverse[column], inverse[pivot]);
    const float scale = 1.f / m[column][column];
    for (int j = 0; j < 4; ++j) {
      m[column][j] *= scale;
      inverse[column][j] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const float factor = m[row][column];
      for (int j = 0; j < 4; ++j) {
        m[row][j] -= factor * m[column][j];
        inverse[row][j] -= factor * inverse[column][j];
      }
    }
  }
  return inverse;
}

enum class Kind { SOLID, THIN, FOLIAGE };

struct Box {
  Vector low;
  Vector high;
  Kind kind = Kind::SOLID;
  Vector albedo = {0.5f, 0.5f, 0.5f};
};

// The ray from `origin` along `direction` into `box`: its entry distance (> 0) or none.
static bool HitBox(const Box& box, const Vector& origin, const Vector& direction, float* entry) {
  float t0 = 0.f;
  float t1 = 1e30f;
  for (int axis = 0; axis < 3; ++axis) {
    if (std::fabs(direction[axis]) < 1e-9f) {
      if (origin[axis] < box.low[axis] || origin[axis] > box.high[axis]) return false;
      continue;
    }
    float ta = (box.low[axis] - origin[axis]) / direction[axis];
    float tb = (box.high[axis] - origin[axis]) / direction[axis];
    if (ta > tb) std::swap(ta, tb);
    t0 = std::max(t0, ta);
    t1 = std::min(t1, tb);
    if (t0 > t1) return false;
  }
  *entry = t0;
  return true;
}

struct Camera {
  UINT width = 0;
  UINT height = 0;
  Matrix view = {};
  Matrix projection = {};
  Matrix view_projection = {};
  float jitter = 0.f;  // Trace's rays this many pixels right and down of the pixels' centres (case 11's A/A noise)
};

static Camera MakeCamera(UINT width, UINT height, float tilt_degrees = 25.f, float far_plane = FAR_PLANE) {
  const float tilt = tilt_degrees * 3.14159265f / 180.f;
  const float c = std::cos(tilt);
  const float s = std::sin(tilt);
  const float tan_half_x = TAN_HALF_Y * static_cast<float>(width) / static_cast<float>(height);
  Camera camera = {.width = width, .height = height};
  camera.view = {{{1, 0, 0, 0}, {0, c, -s, 0}, {0, s, c, 0}, {0, 0, 0, 1}}};
  camera.projection = {{{1.f / tan_half_x, 0, 0, 0},
                        {0, 1.f / TAN_HALF_Y, 0, 0},
                        {0, 0, far_plane / (far_plane - NEAR_PLANE), 1},
                        {0, 0, -NEAR_PLANE * far_plane / (far_plane - NEAR_PLANE), 0}}};
  camera.view_projection = Multiply(camera.view, camera.projection);
  return camera;
}

static std::array<float, 4> Project(const Camera& camera, const Vector& p) {
  std::array<float, 4> clip = {};
  for (int j = 0; j < 4; ++j) {
    clip[j] = (p[0] * camera.view_projection[0][j]) + (p[1] * camera.view_projection[1][j]) + (p[2] * camera.view_projection[2][j])
              + camera.view_projection[3][j];
  }
  return clip;
}

// What each pixel sees: its depth (1 the sky), the box it is of (-1 the ground, -2 the sky), its world position.
struct Picture {
  std::vector<float> depth;
  std::vector<int> hit;
  std::vector<Vector> position;
};

static Picture Trace(const Camera& camera, std::span<const Box> boxes) {
  const UINT w = camera.width;
  const UINT h = camera.height;
  const float tan_half_x = TAN_HALF_Y * static_cast<float>(w) / static_cast<float>(h);
  Picture picture = {.depth = std::vector<float>(w * h, 1.f), .hit = std::vector<int>(w * h, -2), .position = std::vector<Vector>(w * h)};
  for (UINT y = 0; y < h; ++y) {
    for (UINT x = 0; x < w; ++x) {
      const float ndc_x = ((static_cast<float>(x) + 0.5f + camera.jitter) / static_cast<float>(w) * 2.f) - 1.f;
      const float ndc_y = 1.f - ((static_cast<float>(y) + 0.5f + camera.jitter) / static_cast<float>(h) * 2.f);
      const Vector view_direction = {ndc_x * tan_half_x, ndc_y * TAN_HALF_Y, 1.f};
      Vector direction = {};
      for (int j = 0; j < 3; ++j) {
        direction[j] = (view_direction[0] * camera.view[j][0]) + (view_direction[1] * camera.view[j][1]) + (view_direction[2] * camera.view[j][2]);
      }
      float nearest = 1e30f;
      int hit = -2;
      for (size_t index = 0; index < boxes.size(); ++index) {
        float entry = 0.f;
        if (HitBox(boxes[index], {0, 0, 0}, direction, &entry) && entry < nearest) {
          nearest = entry;
          hit = static_cast<int>(index);
        }
      }
      if (direction[1] < 0.f && (GROUND_Y / direction[1]) < nearest) {
        nearest = GROUND_Y / direction[1];
        hit = -1;
      }
      if (hit == -2) continue;
      const Vector p = {direction[0] * nearest, direction[1] * nearest, direction[2] * nearest};
      const auto clip = Project(camera, p);
      const size_t pixel = (y * w) + x;
      picture.depth[pixel] = clip[2] / clip[3];
      picture.hit[pixel] = hit;
      picture.position[pixel] = p;
    }
  }
  return picture;
}

// The first box (of `kinds`) the ray from `from` along `direction` meets within `reach`: its index (or -1) and distance.
static int Occluder(std::span<const Box> boxes, const Vector& from, const Vector& direction, float reach, float* distance) {
  int found = -1;
  float nearest = reach;
  const Vector start = {from[0] + (direction[0] * 1e-3f), from[1] + (direction[1] * 1e-3f), from[2] + (direction[2] * 1e-3f)};
  for (size_t index = 0; index < boxes.size(); ++index) {
    float entry = 0.f;
    if (HitBox(boxes[index], start, direction, &entry) && entry < nearest) {
      nearest = entry;
      found = static_cast<int>(index);
    }
  }
  *distance = nearest;
  return found;
}

// ---- GPU objects ------------------------------------------------------------------------------------------------------

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
};

static Texture MakeTexture(UINT width, UINT height, DXGI_FORMAT format, const void* data, UINT pitch, UINT bind = D3D11_BIND_SHADER_RESOURCE) {
  const D3D11_TEXTURE2D_DESC desc = {width, height, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, 0};
  const D3D11_SUBRESOURCE_DATA initial = {data, pitch, 0};
  Texture made;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr) ? &initial : nullptr, made.texture.GetAddressOf())));
  if ((bind & D3D11_BIND_SHADER_RESOURCE) != 0) {
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, made.srv.GetAddressOf())));
  }
  return made;
}

static ComPtr<ID3D11Buffer> MakeBuffer(UINT bytes, UINT bind, const void* data, UINT misc = 0, UINT stride = 0) {
  const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_DEFAULT, bind, 0, misc, stride};
  const D3D11_SUBRESOURCE_DATA initial = {data, 0, 0};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr) ? &initial : nullptr, buffer.GetAddressOf())));
  return buffer;
}

// A texture's texels (`T` each) through a staging copy.
template <typename T>
static std::vector<T> ReadTexture(ID3D11Resource* resource) {
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(texture.GetAddressOf()))));
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<T> texels(desc.Width * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + (y * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch), desc.Width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}
template <typename T>
static std::vector<T> ReadView(ID3D11View* view) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  return ReadTexture<T>(resource.Get());
}
template <typename T>
static std::vector<T> ReadBuffer(ID3D11Buffer* buffer) {
  D3D11_BUFFER_DESC desc = {};
  buffer->GetDesc(&desc);
  const D3D11_BUFFER_DESC staging_desc = {desc.ByteWidth, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ,
                                         desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, desc.StructureByteStride};
  ComPtr<ID3D11Buffer> staging;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), buffer);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<T> values(desc.ByteWidth / sizeof(T));
  std::memcpy(values.data(), mapped.pData, values.size() * sizeof(T));
  context->Unmap(staging.Get(), 0);
  return values;
}

// The frame's inputs as the sun draw gives them: the depth (as the depth-stencil copy), the camera in Attila's layout
// (c0 its position, c5 projection, c9 view projection, c17 and c21 their inverses), the sun's travel direction at float 1
// of lighting_VS_PS (Attila's), the G-buffer's colour (square roots: gamma 2), the banners' depth (sss_thin's: 1 none).
struct Frame {
  Camera camera;
  Picture picture;
  Vector sun = {};
  Texture depth;
  ComPtr<ID3D11Buffer> camera_constants;
  ComPtr<ID3D11Buffer> lighting;
  UINT sun_direction = 1;  // its first float in `lighting` (Attila's 1; Pharaoh's 4)
  Texture colour;
  Texture thin;
};

static Frame MakeFrame(UINT width, UINT height, std::span<const Box> boxes, const Vector& sun, float jitter = 0.f, float tilt_degrees = 25.f,
                       float far_plane = FAR_PLANE) {
  Frame frame = {.camera = MakeCamera(width, height, tilt_degrees, far_plane), .sun = Normalize(sun)};
  frame.camera.jitter = jitter;
  frame.picture = Trace(frame.camera, boxes);
  frame.depth = MakeTexture(width, height, DXGI_FORMAT_R32_FLOAT, frame.picture.depth.data(), width * 4);
  std::array<float, 30 * 4> constants = {};
  const auto put = [&](UINT base, const Matrix& m) {
    for (int i = 0; i < 4; ++i) {
      for (int j = 0; j < 4; ++j) constants[((base + j) * 4) + i] = m[i][j];
    }
  };
  put(5, frame.camera.projection);
  put(9, frame.camera.view_projection);
  put(17, Inverse(frame.camera.projection));
  put(21, Inverse(frame.camera.view_projection));
  frame.camera_constants = MakeBuffer(sizeof(constants), D3D11_BIND_CONSTANT_BUFFER, constants.data());
  std::array<float, 16> lighting = {};
  std::copy(frame.sun.begin(), frame.sun.end(), lighting.begin() + 1);
  frame.lighting = MakeBuffer(sizeof(lighting), D3D11_BIND_CONSTANT_BUFFER, lighting.data());
  std::vector<uint32_t> colour(width * height);
  std::vector<float> thin(width * height, 1.f);
  for (size_t pixel = 0; pixel < colour.size(); ++pixel) {
    const int hit = frame.picture.hit[pixel];
    const Vector albedo = (hit >= 0) ? boxes[hit].albedo : Vector{0.5f, 0.5f, 0.5f};
    uint32_t packed = 0xFF000000u;
    for (int channel = 0; channel < 3; ++channel) {
      packed |= static_cast<uint32_t>(std::lround(std::sqrt(albedo[channel]) * 255.f)) << (8 * channel);
    }
    colour[pixel] = packed;
    if (hit >= 0 && boxes[hit].kind == Kind::THIN) thin[pixel] = frame.picture.depth[pixel];
  }
  frame.colour = MakeTexture(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, colour.data(), width * 4);
  frame.thin = MakeTexture(width, height, DXGI_FORMAT_R32_FLOAT, thin.data(), width * 4);
  return frame;
}

// Below 100% render scale: a frame of the display's size (`width` x `height`) whose depth, banners' depth and colour hold
// the scene rendered at `render_width` x `render_height` in their top-left (the rest far, the colour black), its camera
// the render's.
static Frame ScaledFrame(UINT width, UINT height, UINT render_width, UINT render_height, std::span<const Box> boxes, const Vector& sun) {
  const Frame render = MakeFrame(render_width, render_height, boxes, sun);
  Frame scaled = MakeFrame(width, height, {}, sun);
  const auto paste = [&](const Texture& from, DXGI_FORMAT format, auto rest) {
    std::vector<decltype(rest)> texels(width * height, rest);
    const auto rendered = ReadView<decltype(rest)>(from.srv.Get());
    for (UINT y = 0; y < render_height; ++y) {
      std::copy_n(rendered.begin() + (y * render_width), render_width, texels.begin() + (y * width));
    }
    return MakeTexture(width, height, format, texels.data(), width * 4);
  };
  scaled.depth = paste(render.depth, DXGI_FORMAT_R32_FLOAT, 1.f);
  scaled.thin = paste(render.thin, DXGI_FORMAT_R32_FLOAT, 1.f);
  scaled.colour = paste(render.colour, DXGI_FORMAT_R8G8B8A8_UNORM, 0xFF000000u);
  scaled.camera_constants = render.camera_constants;
  return scaled;
}

// The foliage's depth pass for sss_depth: the depth before it (without the foliage boxes) and after (with them).
struct Foliage {
  Texture before;
  Texture after;
  ID3D11ShaderResourceView* material = nullptr;  // the G-buffer's channel 3 marking it instead (foliage_material_bit)
};

// One frame of the module: its settings, then the march at the sun's draw (Compute; the banners' depth this frame's where
// `thin` is set; the foliage's copies where given). Returns what the sun draws read (the softened occlusion where sss_blur
// or sss_soft ran).
static ID3D11ShaderResourceView* RunFrame(const Frame& frame, const sss::Settings& settings, bool thin = false, const Foliage* foliage = nullptr) {
  auto& runtime = sss::internal::runtime;
  auto& objects = runtime.objects;
  ++runtime.frame;
  runtime.settings = settings;
  runtime.display_width = frame.camera.width;
  runtime.display_height = frame.camera.height;
  REQUIRE(sss::internal::Prepare(device.Get(), frame.camera.width, frame.camera.height));
  if (thin) {
    objects.thin_texture = frame.thin.texture;
    objects.thin_srv = frame.thin.srv;
    runtime.thin_frame = runtime.frame;
  }
  if (foliage != nullptr && foliage->material == nullptr) {
    objects.before_foliage_srv = foliage->before.srv;
    objects.after_foliage_srv = foliage->after.srv;
    runtime.before_foliage_frame = runtime.frame;
    runtime.after_foliage_frame = runtime.frame;
  }
  sss::internal::Compute(context.Get(), frame.depth.srv.Get(), false, frame.camera_constants.Get(), frame.lighting.Get(), frame.sun_direction,
                         settings.coloured ? frame.colour.srv.Get() : nullptr, (foliage != nullptr) ? foliage->material : nullptr);
  runtime.computed_frame = runtime.frame;
  return (runtime.soft_frame == runtime.frame) ? objects.soft_srv.Get() : objects.occlusion_srv.Get();
}

static sss::Settings Defaults() { return {.enabled = true}; }

// ---- Cases ------------------------------------------------------------------------------------------------------------

static const std::array<Box, 1> BOX_SCENE = {{{.low = {-1.f, -2.f, 9.f}, .high = {1.f, 1.f, 11.f}}}};
static const Vector BOX_SUN = {0.6f, -0.5f, 0.6f};

// Bend's waves near a quadrant's diagonal can write a pixel twice in one dispatch, and the groups run in any
// order: such a pixel can differ between two runs of the same shaders (today's too). Both sides run as many times (RUNS,
// or RACY_RUNS), in turns; a pixel is apart when no run of one gives a value a run of the other gave, varying when not
// every run of both gives the same. `same` false: the sides must differ (more than 20 pixels apart). Texels of any type
// (case 14: the penumbra's halves, the filter, the lights' bits); "over half" counts the stable ones over `half` (an
// R8's 127), more than `least` of them; under `most_varying` of the pixels (one in 500) may vary. `allowed` (case 14)
// instead: the pixels that may vary or be apart, every other one the same in all runs (a race shows as one varying):
// those Bend's waves wrote more than once (the writes builds' sums, the same on both sides to the bit: whichever write
// lands last, apart when the sides' groups take different times), or near the ones that varied (the smoothed
// occlusion's). Returns the varying pixels.
constexpr int RUNS = 8;
// The runs of the compares that hold every pixel with Bend's twice-written ones in it (no `allowed` set: cases 1, 8, 11's
// W1 and 15), CompareRacyRuns'. On a software device such a pixel shows its rarer value in up to half of a side's runs
// (R-835, 64 runs a side): one apart after 32 under once in 1e8. Not so on the card: one side's groups can take the same
// order in all of its runs, the other side's the other one (x86 12-22: 2 pixels in one run of the test, none in the next
// two).
constexpr int RACY_RUNS = 32;
// A value of `pixel` in some run of `ours` and in some of `theirs`.
template <typename T>
static bool SharedValue(const std::vector<std::vector<T>>& ours, const std::vector<std::vector<T>>& theirs, size_t pixel) {
  return std::ranges::any_of(ours, [&](const auto& run) {
    return std::ranges::any_of(theirs, [&](const auto& other) { return run[pixel] == other[pixel]; });
  });
}

template <typename T>
static std::vector<uint8_t> CompareRuns(const char* what, const std::vector<std::vector<T>>& ours, const std::vector<std::vector<T>>& theirs,
                                        bool same = true, T half = 127, int least = 100, std::span<const uint8_t> allowed = {},
                                        double most_varying = 1.0 / 500) {
  std::vector<uint8_t> varying(ours[0].size());
  int apart = 0;
  int outside = 0;
  int over_half = 0;
  if (!allowed.empty()) REQUIRE(allowed.size() == ours[0].size());
  for (size_t pixel = 0; pixel < ours[0].size(); ++pixel) {
    const auto first_value = [&](const std::vector<T>& run) { return run[pixel] == ours[0][pixel]; };
    const bool stable = std::ranges::all_of(ours, first_value) && std::ranges::all_of(theirs, first_value);
    const bool shared = SharedValue(ours, theirs, pixel);
    // An apart pixel varies too.
    varying[pixel] = stable ? 0 : 1;
    apart += shared ? 0 : 1;
    outside += (!stable && !allowed.empty() && allowed[pixel] == 0) ? 1 : 0;
    over_half += (stable && ours[0][pixel] > half) ? 1 : 0;
  }
  const auto varied = std::ranges::count(varying, 1);
  std::printf("   %s: %d pixels over half the same, %d apart, %td varying between runs", what, over_half, apart, varied);
  if (!allowed.empty()) std::printf(" (%d of them where not allowed)", outside);
  std::printf("\n");
  if (!same) {
    CHECK(apart > 20);
  } else if (allowed.empty()) {
    CHECK(apart == 0);
    CHECK(over_half > least && static_cast<double>(varied) < static_cast<double>(ours[0].size()) * most_varying);
  } else {
    CHECK(outside == 0 && over_half > least);
  }
  return varying;
}

// CompareRuns without an `allowed` set, on sides whose twice-written pixels differ by the groups' order alone (RACY_RUNS):
// while a pixel is apart, `run_sides` adds RACY_RUNS runs to them, up to 4 times as many. A real difference stays apart.
template <typename T, typename RunSides>
static std::vector<uint8_t> CompareRacyRuns(const char* what, const std::vector<std::vector<T>>& ours, const std::vector<std::vector<T>>& theirs,
                                            const RunSides& run_sides, T half = 127, int least = 100, double most_varying = 1.0 / 500) {
  for (int more = 1; more < 4; ++more) {
    size_t pixel = 0;
    while (pixel < ours[0].size() && SharedValue(ours, theirs, pixel)) ++pixel;
    if (pixel == ours[0].size()) break;
    std::printf("   %s: pixel %zu apart after %zu and %zu runs (%u against %u): %d more\n", what, pixel, ours.size(), theirs.size(),
                static_cast<uint32_t>(ours[0][pixel]), static_cast<uint32_t>(theirs[0][pixel]), RACY_RUNS);
    run_sides();
  }
  return CompareRuns(what, ours, theirs, true, half, least, {}, most_varying);
}

static ComPtr<ID3D11ComputeShader> LoadCso(const std::string& path) {
  const auto code = ReadFile(path);
  REQUIRE(!code.empty());
  ComPtr<ID3D11ComputeShader> shader;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf())));
  return shader;
}

// A build (run.ps1's r621_cso, by prefix) of the module's 12 Bend forms: sss_bend, sss_bend_extended and
// sss_bend_extended_find, each in S1's two tiers at 100% and below it (*_steps): WRITER_TIERS' order.
constexpr std::array<const char*, 4> WRITER_TIERS = {"", "_short", "_steps", "_steps_short"};
struct BendForms {
  std::array<ComPtr<ID3D11ComputeShader>, 4> plain;
  std::array<ComPtr<ID3D11ComputeShader>, 4> extended;
  std::array<ComPtr<ID3D11ComputeShader>, 4> find;
};

static BendForms LoadBendForms(const std::string& before_folder, const std::string& prefix) {
  const auto folder = std::filesystem::path(before_folder).parent_path() / "r621_cso";
  BendForms forms;
  for (size_t tier = 0; tier < WRITER_TIERS.size(); ++tier) {
    forms.plain[tier] = LoadCso((folder / (prefix + "sss_bend" + WRITER_TIERS[tier] + ".cso")).string());
    forms.extended[tier] = LoadCso((folder / (prefix + "sss_bend_extended" + WRITER_TIERS[tier] + ".cso")).string());
    forms.find[tier] = LoadCso((folder / (prefix + "sss_bend_extended_find" + WRITER_TIERS[tier] + ".cso")).string());
  }
  return forms;
}

// `forms` in the module's slots (after Prepare made the module's; MakeDevice puts them back).
static void UseBendForms(const BendForms& forms) {
  auto& objects = sss::internal::runtime.objects;
  const std::array<ComPtr<ID3D11ComputeShader>*, 4> plain = {std::addressof(objects.bend), std::addressof(objects.bend_short),
                                                             std::addressof(objects.bend_steps), std::addressof(objects.bend_steps_short)};
  const std::array<std::array<ComPtr<ID3D11ComputeShader>, 4>*, 4> extended = {&objects.bend_extended, &objects.bend_extended_short,
                                                                               &objects.bend_extended_steps, &objects.bend_extended_steps_short};
  for (size_t tier = 0; tier < WRITER_TIERS.size(); ++tier) {
    *plain[tier] = forms.plain[tier];
    (*extended[tier])[0] = forms.extended[tier];
    (*extended[tier])[2] = forms.find[tier];
  }
}

// R-621: the module's 12 Bend forms with every writer's write (run.ps1's r621_cso all_: BEND_SSS_ALL_WRITES, Bend's
// writes before R-621) in the module's place, for the cases that compare its output with pinned older shaders (their
// racy writes alike; round_notes plan_1117 designs\d8_bend_tile_ownership.md 4).
// `prefix` allu_: without R-620's round too, against commits older than it (their ties between two codes the driver's).
static void UseEveryWriter(const std::string& before_folder, const char* prefix = "all_") { UseBendForms(LoadBendForms(before_folder, prefix)); }

static void TestRowsOff(const std::string& before_folder) {
  std::printf("1. rows off\n");
  MakeDevice();
  const Frame frame = MakeFrame(480, 270, BOX_SCENE, BOX_SUN);
  auto& objects = sss::internal::runtime.objects;
  for (const float softness : {0.f, 2.f}) {
    sss::Settings settings = Defaults();
    settings.softness = softness;
    // fc24dbce's passes in place of the module's own (the module's bindings; its Bend every writer's, its sss_setup with
    // Bend's own list), in turns.
    const auto load = [&](const char* name) { return LoadCso(before_folder + "\\" + name + ".cso"); };
    REQUIRE(sss::internal::Prepare(device.Get(), frame.camera.width, frame.camera.height));
    UseEveryWriter(before_folder, "allu_");
    const std::array<ComPtr<ID3D11ComputeShader>, 4> module_shaders = {objects.depth_copy, load("list1_sss_setup"), objects.bend, objects.blur};
    const std::array<ComPtr<ID3D11ComputeShader>, 4> before_shaders = {load("sss_depth"), load("sss_setup"), load("sss_bend"), load("sss_blur")};
    const ComPtr<ID3D11ComputeShader> module_setup = objects.setup;
    // S1: both groupshared tiers (BendShader picks either by the count).
    const ComPtr<ID3D11ComputeShader> module_bend_short = objects.bend_short;
    std::vector<std::vector<uint8_t>> ours;
    std::vector<std::vector<uint8_t>> theirs;
    std::array<std::vector<uint8_t>, 2> parameters;
    std::array<std::vector<uint8_t>, 2> arguments;
    const auto run_sides = [&] {
      for (int run = 0; run < RACY_RUNS * 2; ++run) {
        const auto& shaders = ((run % 2) == 0) ? module_shaders : before_shaders;
        objects.depth_copy = shaders[0];
        objects.setup = shaders[1];
        objects.bend = shaders[2];
        objects.bend_short = ((run % 2) == 0) ? module_bend_short : before_shaders[2];
        objects.blur = shaders[3];
        auto& results = ((run % 2) == 0) ? ours : theirs;
        results.push_back(ReadView<uint8_t>(RunFrame(frame, settings)));
        parameters[run % 2] = ReadBuffer<uint8_t>(objects.parameters.Get());
        arguments[run % 2] = ReadBuffer<uint8_t>(objects.arguments.Get());
      }
      objects.depth_copy = module_shaders[0];
      objects.setup = module_setup;
      objects.bend = module_shaders[2];
      objects.bend_short = module_bend_short;
      objects.blur = module_shaders[3];
    };
    run_sides();
    // sss_setup's output, the march's whole input from it: to the bit.
    CHECK(parameters[0] == parameters[1]);
    CHECK(arguments[0] == arguments[1]);
    CompareRacyRuns((softness == 0.f) ? "against fc24dbce's" : "Softness 2 px against fc24dbce's", ours, theirs, run_sides);
  }
  UseEveryWriter(before_folder);
  // The extended march with nothing to do: banners on but none in view, foliage marked (a bush's depth pass).
  const std::array<Box, 2> bush_scene = {{BOX_SCENE[0], {.low = {2.f, -2.f, 7.f}, .high = {3.f, -1.f, 8.f}, .kind = Kind::FOLIAGE}}};
  const Frame bush = MakeFrame(480, 270, bush_scene, BOX_SUN);
  const Frame without = MakeFrame(480, 270, std::span(bush_scene).first(1), BOX_SUN);
  const Foliage foliage = {.before = without.depth, .after = bush.depth};
  sss::Settings plain_settings = Defaults();
  plain_settings.foliage_light = 0.5f;
  sss::Settings extended_settings = plain_settings;
  extended_settings.thin_light = 0.35f;
  std::vector<std::vector<uint8_t>> plain;
  std::vector<std::vector<uint8_t>> extended;
  const auto run_marches = [&] {
    for (int run = 0; run < RACY_RUNS; ++run) {
      plain.push_back(ReadView<uint8_t>(RunFrame(bush, plain_settings, false, &foliage)));
      extended.push_back(ReadView<uint8_t>(RunFrame(bush, extended_settings, true, &foliage)));
      CHECK(sss::internal::runtime.objects.uploaded_extended.thin_light == 0.35f);
    }
  };
  run_marches();
  const auto lit_through = std::ranges::count_if(plain[0], [](uint8_t value) { return value > 40 && value < 200; });
  std::printf("   foliage at 0.5: %zu half-lit pixels\n", static_cast<size_t>(lit_through));
  CHECK(lit_through > 50);
  // The same bush marked by the G-buffer instead (Warhammer III: channel 3's alpha byte, bit 128; the rest 5, its rigid
  // objects'): the same occlusion as the depth copies'.
  {
    const auto bush_depth = ReadView<float>(bush.depth.srv.Get());
    const auto plain_depth = ReadView<float>(without.depth.srv.Get());
    std::vector<uint32_t> bytes(bush_depth.size());
    for (size_t index = 0; index < bytes.size(); ++index) bytes[index] = ((bush_depth[index] != plain_depth[index]) ? 132u : 5u) << 24;
    const Texture material = MakeTexture(480, 270, DXGI_FORMAT_R8G8B8A8_UNORM, bytes.data(), 480 * 4);
    const Foliage marked = {.material = material.srv.Get()};
    // The bush marked by `mark`'s bytes with `bit`, RACY_RUNS more.
    const auto run_marked = [&](const Foliage& mark, uint32_t bit, std::vector<std::vector<uint8_t>>* results) {
      sss::foliage_material_bit = bit;
      for (int run = 0; run < RACY_RUNS; ++run) results->push_back(ReadView<uint8_t>(RunFrame(bush, plain_settings, false, &mark)));
      sss::foliage_material_bit = 0;
    };
    std::vector<std::vector<uint8_t>> by_material;
    run_marked(marked, 128, &by_material);
    CompareRacyRuns("foliage marked by the G-buffer's material byte against the depth copies", by_material, plain, [&] {
      run_marked(marked, 128, &by_material);
      run_marches();
    });
    // Pharaoh: its bit 128 on leaves, tree cards and the far forest's blocks (128) and grass (160); every other byte its drawn
    // G-buffer shaders write (branches 0, rigid 1, skin 8, banners 10, terrain 21, units and props 33, water 64), in turns.
    // CONTROL (must differ): the water's SSR bit (64) taken as the mark.
    constexpr std::array<uint32_t, 2> PHARAOH_FOLIAGE = {128u, 160u};
    constexpr std::array<uint32_t, 7> PHARAOH_OTHERS = {0u, 1u, 8u, 10u, 21u, 33u, 64u};
    for (size_t index = 0; index < bytes.size(); ++index) {
      bytes[index] = ((bush_depth[index] != plain_depth[index]) ? PHARAOH_FOLIAGE[index % PHARAOH_FOLIAGE.size()] : PHARAOH_OTHERS[index % PHARAOH_OTHERS.size()]) << 24;
    }
    const Texture pharaoh_material = MakeTexture(480, 270, DXGI_FORMAT_R8G8B8A8_UNORM, bytes.data(), 480 * 4);
    const Foliage pharaoh_marked = {.material = pharaoh_material.srv.Get()};
    std::vector<std::vector<uint8_t>> by_pharaoh_bit;
    std::vector<std::vector<uint8_t>> by_water_bit;
    run_marked(pharaoh_marked, 128, &by_pharaoh_bit);
    run_marked(pharaoh_marked, 64, &by_water_bit);
    CompareRacyRuns("Pharaoh's material bytes, bit 128, against the depth copies", by_pharaoh_bit, plain, [&] {
      run_marked(pharaoh_marked, 128, &by_pharaoh_bit);
      run_marches();
    });
    CompareRuns("CONTROL Pharaoh's material bytes, bit 64 (water), against the depth copies", by_water_bit, plain, false);
  }
  CompareRacyRuns("extended march with nothing to do against the plain one", extended, plain, run_marches);

  // Below 100% (the render the top-left of the display's textures, 960 x 540) with the counts a host scales by the render
  // share (the UE hosts', the add-on's before O-SS5: scale_control.samples_by_share): the sun's 60 samples are 30 at 50%,
  // 35 at 58% (557 x 313) and 46 at 77% (739 x 416), their fade-outs (32 after 16 hard ones) 14, 19 and 30. Both marches
  // take them in fours (X27): the plain march's with 32, 36 and 48 samples, fade-outs 12, 16 and 28. CONTROL (must
  // differ): fc24dbce's plain march (before X27) with the odd counts against its own with the counts in fours.
  struct Scale {
    UINT width;
    UINT height;
    float samples;  // the plain march's Length for the rounded count at this scale
    float fade;
  };
  // The box, a wall behind it and a pole beside it.
  const std::array<Box, 3> casters = {{BOX_SCENE[0], {.low = {-6.f, -2.f, 20.f}, .high = {6.f, 0.f, 22.f}}, {.low = {3.f, -2.f, 10.f}, .high = {3.2f, 2.f, 10.2f}}}};
  const auto unrounded_code = ReadFile(before_folder + "\\sss_bend.cso");
  REQUIRE(!unrounded_code.empty());
  ComPtr<ID3D11ComputeShader> unrounded_bend;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(unrounded_code.data(), unrounded_code.size(), nullptr, unrounded_bend.GetAddressOf())));
  for (const auto& scale : {Scale{480, 270, 64.f, 12.f}, Scale{557, 313, 62.f, 16.f}, Scale{739, 416, 62.f, 28.f}}) {
    const Frame render = MakeFrame(scale.width, scale.height, casters, BOX_SUN);
    Frame scaled = MakeFrame(960, 540, {}, BOX_SUN);  // the display's size; its banners' depth all far
    std::vector<float> depth(960 * 540, 1.f);
    for (UINT y = 0; y < scale.height; ++y) {
      std::copy_n(render.picture.depth.begin() + (y * scale.width), scale.width, depth.begin() + (y * 960));
    }
    scaled.depth = MakeTexture(960, 540, DXGI_FORMAT_R32_FLOAT, depth.data(), 960 * 4);
    scaled.camera_constants = render.camera_constants;
    twattila::frame_history::render_width = scale.width;
    twattila::frame_history::render_height = scale.height;
    sss::Settings odd = Defaults();
    odd.samples = 60.f;
    odd.hard_samples = 16.f;
    odd.fade_samples = 32.f;
    sss::Settings rounded = odd;
    rounded.samples = scale.samples;
    rounded.fade_samples = scale.fade;
    sss::Settings odd_extended = odd;
    odd_extended.thin_light = 0.35f;
    std::vector<std::vector<uint8_t>> odd_plain;
    std::vector<std::vector<uint8_t>> rounded_plain;
    std::vector<std::vector<uint8_t>> rounded_extended;
    std::vector<std::vector<uint8_t>> unrounded_plain;
    std::vector<std::vector<uint8_t>> unrounded_rounded;
    const ComPtr<ID3D11ComputeShader> module_bend = objects.bend_steps;
    const ComPtr<ID3D11ComputeShader> module_bend_short = objects.bend_steps_short;  // S1: both tiers
    const auto run_sides = [&] {
      sss::internal::scale_control = {.samples_by_share = true, .thickness_by_share = true};
      for (int run = 0; run < RACY_RUNS; ++run) {
        odd_plain.push_back(ReadView<uint8_t>(RunFrame(scaled, odd)));
        rounded_plain.push_back(ReadView<uint8_t>(RunFrame(scaled, rounded)));
        rounded_extended.push_back(ReadView<uint8_t>(RunFrame(scaled, odd_extended, true)));
        objects.bend_steps = objects.bend_steps_short = unrounded_bend;
        unrounded_rounded.push_back(ReadView<uint8_t>(RunFrame(scaled, rounded)));
        unrounded_plain.push_back(ReadView<uint8_t>(RunFrame(scaled, odd)));
        objects.bend_steps = module_bend;
        objects.bend_steps_short = module_bend_short;
      }
      sss::internal::scale_control = {};
    };
    run_sides();
    std::printf("   %u x %u of 960 x 540: the module's %.0f samples, fade-out %.0f\n", scale.width, scale.height, objects.uploaded.samples,
                objects.uploaded.fade_samples);
    CHECK(objects.uploaded.samples == std::round(60.f * static_cast<float>(scale.width) / 960.f) && std::fmod(objects.uploaded.samples, 4.f) != 0.f);
    // Under O-SS5's screen steps these x share counts reach share x the length on screen: fewer shadow pixels (30 the least).
    CompareRacyRuns("   extended march in fours against the plain one's with the counts in fours", rounded_extended, rounded_plain, run_sides, uint8_t{127}, 30);
    CompareRacyRuns("   the plain march's with the counts in fours against its own with the odd ones", rounded_plain, odd_plain, run_sides, uint8_t{127}, 30);
    CompareRuns("   CONTROL fc24dbce's plain march with the counts in fours against its own with the odd ones", unrounded_rounded, unrounded_plain, false);
  }
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;
}

static void TestAutoThickness() {
  std::printf("2. Auto Thickness\n");
  MakeDevice();
  // The sun shines past them towards the camera: their shadows fall in front of them.
  const Vector sun = {0.25f, -0.55f, -0.8f};
  struct Case {
    const char* name;
    Box box;
    bool must_improve;
  };
  const std::array<Case, 3> cases = {{
      {"deep box 4 x 3 x 4 m", {.low = {-2.f, -2.f, 14.f}, .high = {2.f, 1.f, 18.f}}, true},
      {"thick wall 8 x 2 x 2 m", {.low = {-4.f, -2.f, 14.f}, .high = {4.f, 0.f, 16.f}}, true},
      {"pole 0.2 x 3 x 0.2 m", {.low = {-0.1f, -2.f, 12.f}, .high = {0.1f, 1.f, 12.2f}}, false},
  }};
  for (const auto& test_case : cases) {
    const std::array<Box, 1> boxes = {test_case.box};
    const Frame frame = MakeFrame(480, 270, boxes, sun);
    const Vector to_sun = {-frame.sun[0], -frame.sun[1], -frame.sun[2]};
    // Off and on RUNS times each, in turns (case 1's twice-written pixels: ~155 far ground pixels, the same in every scene,
    // flip run to run on WARP, one run's count +-15). A ground pixel counts only where every run of each side gives it
    // the same occlusion; wrong against the reference: over half where it is lit, under half where it is shadowed.
    std::array<std::vector<std::vector<uint8_t>>, 2> runs;
    sss::Settings settings = Defaults();
    for (int run = 0; run < RUNS; ++run) {
      for (int side = 0; side < 2; ++side) {
        settings.auto_thickness = (side == 1);
        runs[side].push_back(ReadView<uint8_t>(RunFrame(frame, settings)));
      }
    }
    int off = 0;
    int on = 0;
    int varying = 0;
    for (size_t pixel = 0; pixel < runs[0][0].size(); ++pixel) {
      if (frame.picture.hit[pixel] != -1) continue;
      const bool stable = std::ranges::all_of(runs, [&](const auto& side) {
        return std::ranges::all_of(side, [&](const auto& occlusion) { return occlusion[pixel] == side[0][pixel]; });
      });
      if (!stable) {
        ++varying;
        continue;
      }
      float distance = 0.f;
      const bool shadowed = Occluder(boxes, frame.picture.position[pixel], to_sun, 1e30f, &distance) >= 0;
      off += (shadowed != (runs[0][0][pixel] > 127)) ? 1 : 0;
      on += (shadowed != (runs[1][0][pixel] > 127)) ? 1 : 0;
    }
    std::printf("   %s: wrong ground pixels %d off, %d on (%d varying between runs left out)\n", test_case.name, off, on, varying);
    CHECK(varying < static_cast<int>(runs[0][0].size() / 500));
    if (test_case.must_improve) {
      CHECK(on < off);
    } else {
      CHECK(on <= (off * 105 / 100) + 20);
    }
  }
}

static void TestBanner(const std::string& before_folder) {
  std::printf("3. Light Through Banners, Coloured Shadows\n");
  MakeDevice();
  const Vector sun = {0.2f, -0.6f, -0.77f};
  std::array<Box, 1> boxes = {{{.low = {-1.f, -0.6f, 12.f}, .high = {1.f, 1.4f, 12.05f}, .kind = Kind::THIN, .albedo = {0.8f, 0.1f, 0.1f}}}};
  const Frame frame = MakeFrame(480, 270, boxes, sun);
  sss::internal::runtime.albedo_power = 2.f;
  sss::Settings settings = Defaults();
  settings.thin_light = 0.35f;
  settings.coloured = true;
  const auto occlusion = ReadView<uint8_t>(RunFrame(frame, settings, true));
  REQUIRE(sss::internal::runtime.objects.tint.srv);
  const auto tint = ReadView<uint32_t>(sss::internal::runtime.objects.tint.srv.Get());
  settings.thin_light = 0.f;
  settings.coloured = false;
  const auto solid = ReadView<uint8_t>(RunFrame(frame, settings));
  const Vector to_sun = {-frame.sun[0], -frame.sun[1], -frame.sun[2]};
  const UINT w = frame.camera.width;
  const UINT h = frame.camera.height;
  struct Means {
    double occlusion = 0.0;
    double solid = 0.0;
    std::array<double, 3> filter = {};
    int inner = 0;
    uint32_t sunlit_tint = 0;
  };
  // The banner's shadow on the ground of `render` (the outputs' rows `pitch` texels apart: below 100% the render's in the
  // display's top-left), away from its edges (3 pixels in), and the ground in the sun. R-887 (ours): the shadow measured is
  // the one the banner's part on screen casts (its caster point inside the render's view). Its top is above the screen's
  // top edge (caster points up to y 1.06 in clip space), where no march over the depth sees it at any scale; with the
  // whole banner's shadow the 3-pixel margin kept that ground at 640 x 360 (filter 0.808, at 100% too; 960 x 540 0.720).
  // The ground in the sun stays the whole banner's.
  const auto measure = [&](const Frame& render, UINT pitch, const std::vector<uint8_t>& occlusion, const std::vector<uint8_t>& solid_occlusion,
                           const std::vector<uint32_t>& tint) {
    const UINT render_w = render.camera.width;
    const UINT render_h = render.camera.height;
    const Picture& picture = render.picture;
    std::vector<uint8_t> shadow(render_w * render_h, 0);
    std::vector<uint8_t> on_screen(render_w * render_h, 0);
    for (size_t pixel = 0; pixel < shadow.size(); ++pixel) {
      float distance = 0.f;
      if (picture.hit[pixel] != -1 || Occluder(boxes, picture.position[pixel], to_sun, 1e30f, &distance) < 0) continue;
      shadow[pixel] = 1;
      const Vector& ground = picture.position[pixel];
      const auto clip = Project(render.camera, {ground[0] + (to_sun[0] * distance), ground[1] + (to_sun[1] * distance), ground[2] + (to_sun[2] * distance)});
      if (clip[3] > 0.f && std::fabs(clip[0]) < clip[3] && std::fabs(clip[1]) < clip[3]) {
        on_screen[pixel] = 1;
      }
    }
    Means means;
    for (UINT y = 3; y + 3 < render_h; ++y) {
      for (UINT x = 3; x + 3 < render_w; ++x) {
        bool all = true;
        bool none = true;
        for (int dy = -3; dy <= 3; ++dy) {
          for (int dx = -3; dx <= 3; ++dx) {
            const size_t neighbour = ((y + dy) * render_w) + x + dx;
            all = all && on_screen[neighbour] != 0;
            none = none && shadow[neighbour] == 0;
          }
        }
        const size_t pixel = (y * pitch) + x;
        if (all) {
          means.occlusion += occlusion[pixel] / 255.0;
          means.solid += solid_occlusion[pixel] / 255.0;
          for (int channel = 0; channel < 3; ++channel) means.filter[channel] += ((tint[pixel] >> (8 * channel)) & 0xFF) / 255.0;
          ++means.inner;
        } else if (none && picture.hit[(y * render_w) + x] == -1) {
          means.sunlit_tint = std::max(means.sunlit_tint, tint[pixel] & 0xFFFFFFu);
        }
      }
    }
    REQUIRE(means.inner > 50);
    means.occlusion /= means.inner;
    means.solid /= means.inner;
    for (double& channel : means.filter) channel /= means.inner;
    return means;
  };
  const Means attila = measure(frame, w, occlusion, solid, tint);
  std::printf("   %d shadow pixels: occlusion %.3f (solid %.3f), filter %.3f %.3f %.3f (expected 0 0.875 0.875), in the sun %06X\n", attila.inner,
              attila.occlusion, attila.solid, attila.filter[0], attila.filter[1], attila.filter[2], attila.sunlit_tint);
  // Bend's 4 lanes average a thin sheet's shadow (a lane shadows only where one of its samples meets it): the banner's
  // occlusion is its solid one's x (1 - its share).
  CHECK(attila.solid > 0.3);
  CHECK(std::fabs((attila.occlusion / attila.solid) - 0.65) < 0.12);
  CHECK(attila.filter[0] < 0.1 && attila.filter[1] > 0.6 && attila.filter[2] > 0.6);
  CHECK(attila.sunlit_tint == 0);

  // Pharaoh: the sun's direction at float 4 of lighting_VS_PS (its c1; float 1 holds another direction here, a decoy), the
  // G-buffer's colour an sRGB texture (read linear: albedo_power 1). The same occlusion and filter within 0.01. CONTROL
  // (must differ): the decoy read, at Attila's float 1.
  Frame pharaoh = frame;
  std::array<float, 16> lighting = {};
  const Vector decoy = Normalize({-0.6f, -0.6f, 0.5f});
  std::copy(decoy.begin(), decoy.end(), lighting.begin() + 1);
  std::copy(frame.sun.begin(), frame.sun.end(), lighting.begin() + 4);
  pharaoh.lighting = MakeBuffer(sizeof(lighting), D3D11_BIND_CONSTANT_BUFFER, lighting.data());
  pharaoh.sun_direction = 4;
  std::vector<uint32_t> srgb(w * h);
  for (size_t pixel = 0; pixel < srgb.size(); ++pixel) {
    const int hit = frame.picture.hit[pixel];
    const Vector albedo = (hit >= 0) ? boxes[hit].albedo : Vector{0.5f, 0.5f, 0.5f};
    uint32_t packed = 0xFF000000u;
    for (int channel = 0; channel < 3; ++channel) {
      const float linear = albedo[channel];
      const float encoded = (linear <= 0.0031308f) ? (12.92f * linear) : ((1.055f * std::pow(linear, 1.f / 2.4f)) - 0.055f);
      packed |= static_cast<uint32_t>(std::lround(encoded * 255.f)) << (8 * channel);
    }
    srgb[pixel] = packed;
  }
  pharaoh.colour = MakeTexture(w, h, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, srgb.data(), w * 4);
  sss::internal::runtime.albedo_power = 1.f;
  settings.thin_light = 0.35f;
  settings.coloured = true;
  const auto pharaoh_occlusion = ReadView<uint8_t>(RunFrame(pharaoh, settings, true));
  const Means pharaoh_means = measure(frame, w, pharaoh_occlusion, solid, ReadView<uint32_t>(sss::internal::runtime.objects.tint.srv.Get()));
  pharaoh.sun_direction = 1;
  const Means decoy_means = measure(frame, w, ReadView<uint8_t>(RunFrame(pharaoh, settings, true)), solid, ReadView<uint32_t>(sss::internal::runtime.objects.tint.srv.Get()));
  sss::internal::runtime.albedo_power = 2.f;
  std::printf("   Pharaoh (sun at float 4, sRGB colour): occlusion %.3f, filter %.3f %.3f %.3f, in the sun %06X; CONTROL the decoy at float 1: occlusion %.3f\n",
              pharaoh_means.occlusion, pharaoh_means.filter[0], pharaoh_means.filter[1], pharaoh_means.filter[2], pharaoh_means.sunlit_tint,
              decoy_means.occlusion);
  CHECK(std::fabs(pharaoh_means.occlusion - attila.occlusion) < 0.01);
  for (int channel = 0; channel < 3; ++channel) CHECK(std::fabs(pharaoh_means.filter[channel] - attila.filter[channel]) < 0.01);
  CHECK(pharaoh_means.sunlit_tint == 0);
  CHECK(std::fabs(decoy_means.occlusion - attila.occlusion) > 0.1);

  // R-887 (W8's rest; ours: case 3's rule below 100%, bars set before any run): the banner at 2/3 and 1/2 render scale
  // of a 960 x 540 display (ScaledFrame: the render in the display's top-left; the steps shaders' thin_xy x ScreenStep
  // reads its colour; 1/2 renders 100%'s 480 x 270, so its shadow keeps case 3's pixel count). Its filter within 0.05 of
  // 100%'s a channel, its occlusion its solid one's x 0.65 within 0.12, none in the sun. CONTROL (must be 0.05 or more off
  // in a channel): the found banner in render steps (run.ps1's sss_bend_extended_find_control3, case 11's W8 CONTROL) in
  // the module's find steps shaders, its colour read 1 / share too far along the ray.
  const ComPtr<ID3D11ComputeShader> render_find = LoadCso(before_folder + "\\sss_bend_extended_find_control3.cso");
  constexpr UINT SCALED_W = 960;
  constexpr UINT SCALED_H = 540;
  for (const auto& [render_w, render_h] : {std::pair{640u, 360u}, std::pair{480u, 270u}}) {
    auto& objects = sss::internal::runtime.objects;
    const Frame scaled = ScaledFrame(SCALED_W, SCALED_H, render_w, render_h, boxes, sun);
    twattila::frame_history::render_width = render_w;
    twattila::frame_history::render_height = render_h;
    settings.thin_light = 0.35f;
    settings.coloured = true;
    const auto scaled_occlusion = ReadView<uint8_t>(RunFrame(scaled, settings, true));
    const auto scaled_tint = ReadView<uint32_t>(objects.tint.srv.Get());
    const std::array<ComPtr<ID3D11ComputeShader>, 2> module_find = {objects.bend_extended_steps[2], objects.bend_extended_steps_short[2]};
    objects.bend_extended_steps[2] = objects.bend_extended_steps_short[2] = render_find;
    const auto control_occlusion = ReadView<uint8_t>(RunFrame(scaled, settings, true));
    const auto control_tint = ReadView<uint32_t>(objects.tint.srv.Get());
    objects.bend_extended_steps[2] = module_find[0];
    objects.bend_extended_steps_short[2] = module_find[1];
    settings.thin_light = 0.f;
    settings.coloured = false;
    const auto scaled_solid = ReadView<uint8_t>(RunFrame(scaled, settings));
    twattila::frame_history::render_width = 0;
    twattila::frame_history::render_height = 0;
    const Frame render = MakeFrame(render_w, render_h, boxes, sun);
    const Means at_scale = measure(render, SCALED_W, scaled_occlusion, scaled_solid, scaled_tint);
    const Means control = measure(render, SCALED_W, control_occlusion, scaled_solid, control_tint);
    std::printf("   W8 Coloured at %u x %u of %u x %u: %d shadow pixels, occlusion %.3f (solid %.3f), filter %.3f %.3f %.3f (100%%: %.3f %.3f %.3f), in the sun %06X;"
                " CONTROL the found banner in render steps: filter %.3f %.3f %.3f\n",
                render_w, render_h, SCALED_W, SCALED_H, at_scale.inner, at_scale.occlusion, at_scale.solid, at_scale.filter[0], at_scale.filter[1], at_scale.filter[2],
                attila.filter[0], attila.filter[1], attila.filter[2], at_scale.sunlit_tint, control.filter[0], control.filter[1], control.filter[2]);
    CHECK(std::fabs((at_scale.occlusion / at_scale.solid) - 0.65) < 0.12);
    double control_off = 0.0;
    for (int channel = 0; channel < 3; ++channel) {
      CHECK(std::fabs(at_scale.filter[channel] - attila.filter[channel]) < 0.05);
      control_off = std::max(control_off, std::fabs(control.filter[channel] - attila.filter[channel]));
    }
    CHECK(control_off >= 0.05);
    CHECK(at_scale.sunlit_tint == 0);
  }
}

// A half float's value (the penumbra's R16F; no infinities or NaNs there).
static float HalfToFloat(uint16_t half) {
  const uint32_t sign = (half & 0x8000u) << 16;
  const uint32_t exponent = (half >> 10) & 0x1Fu;
  const uint32_t mantissa = half & 0x3FFu;
  const uint32_t bits = (exponent == 0) ? sign : (sign | ((exponent + 112u) << 23) | (mantissa << 13));
  float value = 0.f;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

// The device's CreateTexture2D (TestSofter puts this in its vtable for a frame): R16_FLOAT, the penumbra's format, failing.
using CreateTexture2D = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
static CreateTexture2D create_texture_2d = nullptr;
static HRESULT STDMETHODCALLTYPE CreateTexture2DFailingPenumbra(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data,
                                                                ID3D11Texture2D** texture) {
  return (desc->Format == DXGI_FORMAT_R16_FLOAT) ? E_OUTOFMEMORY : create_texture_2d(self, desc, data, texture);
}

static void TestSofter() {
  std::printf("4. Softer Away from the Caster\n");
  MakeDevice();
  const Vector sun = {0.8f, -0.6f, 0.f};
  const std::array<Box, 1> boxes = {{{.low = {-0.1f, -2.f, 14.9f}, .high = {0.1f, 2.f, 15.1f}}}};
  const UINT w = 960;
  const UINT h = 540;
  const Frame frame = MakeFrame(w, h, boxes, sun);
  sss::Settings settings = Defaults();
  settings.sun_disk = 2.f;
  const auto soft = ReadView<uint8_t>(RunFrame(frame, settings));
  const auto penumbra = ReadView<uint16_t>(sss::internal::runtime.objects.penumbra.srv.Get());
  const Vector to_sun = {-frame.sun[0], -frame.sun[1], -frame.sun[2]};
  const float tangent = std::tan(1.f * 3.14159265f / 180.f);
  std::vector<float> ratios;
  double near_radius = 0.0;
  double far_radius = 0.0;
  int near_count = 0;
  int far_count = 0;
  for (size_t pixel = 0; pixel < penumbra.size(); ++pixel) {
    float distance = 0.f;
    if (frame.picture.hit[pixel] != -1 || Occluder(boxes, frame.picture.position[pixel], to_sun, 1e30f, &distance) < 0) continue;
    const float radius = HalfToFloat(penumbra[pixel]);
    if (radius <= 0.f) continue;
    const Vector& p = frame.picture.position[pixel];
    const float view_z = (p[1] * frame.camera.view[1][2]) + (p[2] * frame.camera.view[2][2]);
    const float expected = distance * tangent * 0.5f * static_cast<float>(h) * frame.camera.projection[1][1] / view_z;
    if (expected >= sss::internal::SOFT_RADIUS_2160 * static_cast<float>(h) / 2160.f) continue;
    ratios.push_back(radius / expected);
    // Along the shadow: its first metre and its last.
    if (p[0] < 1.5f) {
      near_radius += radius;
      ++near_count;
    } else if (p[0] > 3.5f) {
      far_radius += radius;
      ++far_count;
    }
  }
  REQUIRE(ratios.size() > 50 && near_count > 5 && far_count > 5);
  std::ranges::nth_element(ratios, ratios.begin() + static_cast<ptrdiff_t>(ratios.size() / 2));
  const float median = ratios[ratios.size() / 2];
  near_radius /= near_count;
  far_radius /= far_count;
  // The softened shadow's edge: pixels between a tenth and nine tenths shadowed near the pole and far from it.
  int near_edge = 0;
  int far_edge = 0;
  for (size_t pixel = 0; pixel < soft.size(); ++pixel) {
    if (frame.picture.hit[pixel] != -1 || soft[pixel] < 26 || soft[pixel] > 229) continue;
    const float x = frame.picture.position[pixel][0];
    if (x > 0.2f && x < 1.5f) ++near_edge;
    if (x > 3.5f && x < 4.8f) ++far_edge;
  }
  std::printf("   %zu shadowed pixels: penumbra over the reference median %.3f; radius %.2f px near, %.2f px far; edge pixels %d near, %d far\n",
              ratios.size(), median, near_radius, far_radius, near_edge, far_edge);
  CHECK(median > 0.75f && median < 1.25f);
  CHECK(far_radius > near_radius * 1.5);
  CHECK(far_edge > near_edge);

  // Softness 0 and no penumbra to write (its texture not made: the device's CreateTexture2D failing R16_FLOAT, the
  // penumbra's format, for a frame): no pass softened this frame's occlusion, the sun draws read it, not the softened one
  // of the frame before.
  auto& objects = sss::internal::runtime.objects;
  CHECK(sss::internal::runtime.soft_frame == sss::internal::runtime.frame);
  objects.penumbra.uav.Reset();
  objects.penumbra.srv.Reset();
  constexpr size_t CREATE_TEXTURE_2D = 5;  // ID3D11Device's vtable: IUnknown's 3, CreateBuffer, CreateTexture1D
  void** vtable = *reinterpret_cast<void***>(device.Get());
  const auto patch = [&](void* function) {
    DWORD protection = 0;
    REQUIRE(VirtualProtect(&vtable[CREATE_TEXTURE_2D], sizeof(void*), PAGE_EXECUTE_READWRITE, &protection));
    vtable[CREATE_TEXTURE_2D] = function;
    VirtualProtect(&vtable[CREATE_TEXTURE_2D], sizeof(void*), protection, &protection);
  };
  create_texture_2d = reinterpret_cast<CreateTexture2D>(vtable[CREATE_TEXTURE_2D]);
  patch(reinterpret_cast<void*>(&CreateTexture2DFailingPenumbra));
  const auto* read = RunFrame(frame, settings);
  patch(reinterpret_cast<void*>(create_texture_2d));
  std::printf("   no penumbra texture, Softness 0: the sun draws read the %s occlusion\n", (read == objects.soft_srv.Get()) ? "SOFTENED" : "plain");
  CHECK(!objects.penumbra.uav && objects.uploaded_extended.sun_tangent == 0.f && read == objects.occlusion_srv.Get());
}

// A light draw's instance: its colour (POSITION1) and position and reach (POSITION2), 48 bytes apart.
struct LightInstance {
  std::array<float, 4> colour;
  std::array<float, 4> light;
  std::array<float, 4> other;
};

// Pharaoh's (its light VS E19549A1, vb1 stride 64), in the VS's input order: POSITION1 the colour, POSITION2 position and
// reach, POSITION3 the spot's direction, POSITION4 its cone.
struct PharaohLightInstance {
  std::array<float, 4> colour;
  std::array<float, 4> light;
  std::array<float, 4> spot;
  std::array<float, 4> cone;
};

// Two frames of light draws (`instances` each, in draws of `per_draw`, 0 one draw), the second marching the first's: true
// if the second's first draw bound the lit bits. The sun's march with `settings` (case 14: its length, hard and fade-out
// samples).
template <typename Instance>
static bool LightFrames(const Frame& frame, std::span<const Instance> instances, uint32_t wanted, float range = 0.f, size_t per_draw = 0,
                        sss::Settings settings = Defaults()) {
  const auto buffer = MakeBuffer(static_cast<UINT>(instances.size_bytes()), D3D11_BIND_VERTEX_BUFFER, instances.data());
  settings.lights = wanted;
  settings.light_range = range;
  const size_t step = (per_draw == 0) ? instances.size() : per_draw;
  bool bound = false;
  for (int repeat = 0; repeat < 2; ++repeat) {
    RunFrame(frame, settings);
    // Both frames' marches (the first's on the list a frame before) with the forms asked for, once the module made its
    // light objects (a pick set before keeps it from making them).
    if (use_light_forms && sss::internal::runtime.objects.lights.shader) use_light_forms();
    for (size_t first = 0; first < instances.size(); first += step) {
      const bool drawn = lights::OnLightDraw(context.Get(), {.buffer = buffer.Get(),
                                                             .first = static_cast<UINT>(first * sizeof(Instance)),
                                                             .count = static_cast<UINT>(std::min(step, instances.size() - first)),
                                                             .stride = sizeof(Instance),
                                                             .position = offsetof(Instance, light),
                                                             .colour = offsetof(Instance, colour)});
      if (first == 0) bound = drawn;
    }
    if (repeat == 0 && use_light_forms) use_light_forms();
  }
  return bound;
}

// The torch march in the slots it took before R-817 (BendShader's for the extended march without Find: the module's
// objects, the cases' passes where UseBendPasses put them), by LightObjects::forms' order (they read no R_j: any pick).
// The same pick as BendShader's where use_skip_twins is false or Resolution is Full (the light forms' has no Resolution
// term).
static void UseTodayLightForms() {
#ifndef SSS_ROW_BEFORE
  auto& objects = sss::internal::runtime.objects;
  for (size_t index = 0; index < objects.lights.forms.size(); ++index) {
    const size_t variant = index & 1;
    const bool steps = (index & 2) != 0;
    const bool short_tier = (index & 4) != 0;
    if ((index & 8) != 0) {
      objects.lights.forms[index] = objects.precise_extended[(short_tier ? 2 : 0) + (steps ? 1 : 0)][variant];
    } else {
      const auto& tier = (short_tier ? (steps ? objects.bend_extended_steps_short : objects.bend_extended_short)
                                     : (steps ? objects.bend_extended_steps : objects.bend_extended));
      objects.lights.forms[index] = tier[variant];
    }
  }
  for (size_t index = 0; index < objects.lights.noskip_forms.size(); ++index) {
    objects.lights.noskip_forms[index] = (((index & 2) != 0) ? objects.precise_noskip : objects.noskip)[index & 1][1];
  }
#endif
}

static void TestTorches() {
  std::printf("5. Torch and Fire Shadows\n");
  MakeDevice();
  const std::array<Box, 1> boxes = {{{.low = {-0.5f, -2.f, 9.5f}, .high = {0.5f, -1.f, 10.5f}}}};
  const Frame frame = MakeFrame(480, 270, boxes, BOX_SUN);
  const LightInstance torch = {.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {2.f, -1.2f, 10.f, 6.f}};
  REQUIRE(LightFrames(frame, std::span(&torch, 1), 4));
  auto& objects = sss::internal::runtime.objects;
  const auto mask = ReadView<uint32_t>(objects.lights.mask_uav.Get());
  const auto list = ReadBuffer<std::array<float, 4>>(objects.lights.list.Get());
  uint32_t count = 0;
  std::memcpy(&count, &list[lights::internal::LIST_LIGHTS][0], sizeof(count));
  CHECK(count == 1 && list[0] == torch.light);
  // The rectangle its reach covers on screen (sss_lights': its box's corners).
  float low_x = 1e30f;
  float low_y = 1e30f;
  float high_x = -1e30f;
  float high_y = -1e30f;
  for (int corner = 0; corner < 8; ++corner) {
    const float reach = torch.light[3];
    const Vector p = {torch.light[0] + (((corner & 1) != 0) ? reach : -reach), torch.light[1] + (((corner & 2) != 0) ? reach : -reach),
                      torch.light[2] + (((corner & 4) != 0) ? reach : -reach)};
    const auto clip = Project(frame.camera, p);
    const float x = ((clip[0] / clip[3] * 0.5f) + 0.5f) * static_cast<float>(frame.camera.width);
    const float y = ((clip[1] / clip[3] * -0.5f) + 0.5f) * static_cast<float>(frame.camera.height);
    low_x = std::min(low_x, x);
    low_y = std::min(low_y, y);
    high_x = std::max(high_x, x);
    high_y = std::max(high_y, y);
  }
  int agree = 0;
  int compared = 0;
  int shadowed = 0;
  int outside_not_lit = 0;
  const Vector light = {torch.light[0], torch.light[1], torch.light[2]};
  for (UINT y = 0; y < frame.camera.height; ++y) {
    for (UINT x = 0; x < frame.camera.width; ++x) {
      const size_t pixel = (y * frame.camera.width) + x;
      const bool inside = static_cast<float>(x) >= std::floor(low_x) - 1.f && static_cast<float>(x) < std::ceil(high_x) + 1.f
                          && static_cast<float>(y) >= std::floor(low_y) - 1.f && static_cast<float>(y) < std::ceil(high_y) + 1.f;
      if (!inside) {
        if (mask[pixel] != UINT32_MAX) ++outside_not_lit;
        continue;
      }
      if (frame.picture.hit[pixel] != -1) continue;
      const Vector& p = frame.picture.position[pixel];
      const float to_light = Distance(p, light);
      if (to_light > torch.light[3]) continue;
      const Vector direction = {(light[0] - p[0]) / to_light, (light[1] - p[1]) / to_light, (light[2] - p[2]) / to_light};
      float distance = 0.f;
      const bool blocked = Occluder(boxes, p, direction, to_light, &distance) >= 0;
      const bool lit = (mask[pixel] & 1u) != 0;
      shadowed += blocked ? 1 : 0;
      agree += (blocked != lit) ? 1 : 0;
      ++compared;
    }
  }
  std::printf("   %d ground pixels in reach (%d shadowed by the reference): %.1f%% agree; %d outside the rectangle not all lit\n", compared,
              shadowed, 100.0 * agree / std::max(compared, 1), outside_not_lit);
  CHECK(compared > 1000 && shadowed > 100);
  CHECK(agree >= compared * 95 / 100);
  CHECK(outside_not_lit == 0);
  // Pharaoh's instances (64 bytes a light): the same light picked and the same lit bits (up to the pixels Bend's waves write
  // twice, under 0.2%).
  const PharaohLightInstance pharaoh_torch = {.colour = torch.colour, .light = torch.light, .spot = {0.f, -1.f, 0.f, 0.f}, .cone = {1.f, 0.f, 0.f, 0.f}};
  REQUIRE(LightFrames(frame, std::span(&pharaoh_torch, 1), 4));
  const auto pharaoh_mask = ReadView<uint32_t>(objects.lights.mask_uav.Get());
  const auto pharaoh_list = ReadBuffer<std::array<float, 4>>(objects.lights.list.Get());
  uint32_t pharaoh_count = 0;
  std::memcpy(&pharaoh_count, &pharaoh_list[lights::internal::LIST_LIGHTS][0], sizeof(pharaoh_count));
  size_t pharaoh_apart = 0;
  for (size_t pixel = 0; pixel < mask.size(); ++pixel) pharaoh_apart += ((mask[pixel] ^ pharaoh_mask[pixel]) & 1u);
  std::printf("   Pharaoh's 64-byte instances: %u light, %s; %zu of %zu pixels' bits apart from the 48-byte ones'\n", pharaoh_count,
              (pharaoh_list[0] == torch.light && pharaoh_list[lights::internal::LIST_LIGHTS + 1][0] == torch.colour[0]) ? "the same" : "ANOTHER",
              pharaoh_apart, mask.size());
  CHECK(pharaoh_count == 1 && pharaoh_list[0] == torch.light && pharaoh_list[lights::internal::LIST_LIGHTS + 1][0] == torch.colour[0]);
  CHECK(pharaoh_apart * 500 < mask.size());

  // 100 lights, one of them twice: the pick as the rays' (rt_core.hpp's score, NVIDIA's; partial_sort).
  std::mt19937 random(7);
  std::uniform_real_distribution<float> spread(-30.f, 30.f);
  std::uniform_real_distribution<float> unit(0.1f, 4.f);
  std::vector<LightInstance> many;
  for (int index = 0; index < 100; ++index) {
    many.push_back({.colour = {unit(random), unit(random), unit(random), 0.f}, .light = {spread(random), -1.f, 20.f + spread(random), unit(random) * 3.f}});
  }
  many.push_back(many[17]);
  REQUIRE(LightFrames(frame, std::span<const LightInstance>(many), 8));
  const auto picked = ReadBuffer<std::array<float, 4>>(objects.lights.list.Get());
  // The score is of a place in the camera's axes: this camera looks 25 degrees down, 18 of the lights are behind it.
  const auto score = [&view = frame.camera.view](const LightInstance& instance) {
    const auto& l = instance.light;
    std::array<float, 4> seen = {0.f, 0.f, 0.f, l[3]};
    for (int axis = 0; axis < 3; ++axis) seen[axis] = (l[0] * view[0][axis]) + (l[1] * view[1][axis]) + (l[2] * view[2][axis]);
    return tw_torch_score::Score(instance.colour, seen);
  };
  std::vector<LightInstance> unique(many.begin(), many.end() - 1);
  std::ranges::stable_sort(unique, [&](const LightInstance& a, const LightInstance& b) { return score(a) > score(b); });
  std::memcpy(&count, &picked[lights::internal::LIST_LIGHTS][0], sizeof(count));
  bool same = count == 8;
  for (uint32_t rank = 0; same && rank < 8; ++rank) {
    same = picked[rank] == unique[rank].light && picked[lights::internal::LIST_LIGHTS + 1 + rank][0] == unique[rank].colour[0];
  }
  std::printf("   100 lights + a repeat: the 8 picked are the CPU's, in order: %s\n", same ? "yes" : "NO");
  CHECK(same);
  // Torch and Fire Shadow Range 25 m: the 32 picked of those within it (the camera at the origin), in order.
  constexpr float RANGE = 25.f;
  REQUIRE(LightFrames(frame, std::span<const LightInstance>(many), 32, RANGE));
  const auto ranged = ReadBuffer<std::array<float, 4>>(objects.lights.list.Get());
  std::vector<LightInstance> within;
  std::ranges::copy_if(unique, std::back_inserter(within), [&](const LightInstance& instance) {
    const auto& l = instance.light;
    return (l[0] * l[0]) + (l[1] * l[1]) + (l[2] * l[2]) <= RANGE * RANGE;
  });
  std::memcpy(&count, &ranged[lights::internal::LIST_LIGHTS][0], sizeof(count));
  const auto expected = static_cast<uint32_t>(std::min<size_t>(within.size(), 32));
  // The range must change the pick: some of the 32 best without it are farther.
  const bool dropped = std::ranges::any_of(std::span(unique).first(32), [&](const LightInstance& instance) {
    const auto& l = instance.light;
    return (l[0] * l[0]) + (l[1] * l[1]) + (l[2] * l[2]) > RANGE * RANGE;
  });
  bool in_range = count == expected && dropped;
  for (uint32_t rank = 0; in_range && rank < expected; ++rank) in_range = ranged[rank] == within[rank].light;
  // CONTROL: the order by a camera that looks along +z must be another, or the row would not see which way the pick takes for ahead.
  std::vector<LightInstance> level = within;
  std::ranges::stable_sort(level, std::ranges::greater{}, [](const LightInstance& instance) { return tw_torch_score::Score(instance.colour, instance.light); });
  const bool turned = !std::ranges::equal(std::span(level).first(expected), std::span(within).first(expected), {}, &LightInstance::light, &LightInstance::light);
  std::printf("   range %.0f m: %u of %zu within it picked (of 100; some of the best 32 farther: %s), in order: %s; CONTROL by a camera "
              "along +z: %s\n", RANGE, count, within.size(), dropped ? "yes" : "no", in_range ? "yes" : "NO", turned ? "differs" : "THE SAME");
  CHECK(in_range);
  CHECK(turned);
}

// A battle's light draws: 128 draws of 40 instances (5120, more than the 4096 the pick before R-2551 saw) at 9 to 60 m, every
// eighth draw again lights of the draw before it (the same light in two draws), and mirrored lights (x to -x: the same
// score at another place, kept apart). The draw before the repeats has a bright torch at 9 m (and its mirror): among the
// best, so the repeats reach the pick.
static std::vector<LightInstance> BattleLights() {
  std::mt19937 random(11);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::vector<LightInstance> lights;
  for (int draw = 0; draw < 128; ++draw) {
    for (int index = 0; index < 40; ++index) {
      if (draw % 8 == 7 && index < 20) {
        lights.push_back(lights[lights.size() - 40]);
        continue;
      }
      if (index % 10 == 9) {
        LightInstance mirrored = lights.back();
        mirrored.light[0] = -mirrored.light[0];
        lights.push_back(mirrored);
        continue;
      }
      const float distance = 9.f + (51.f * unit(random));
      lights.push_back({.colour = {0.5f + (4.f * unit(random)), 0.5f + unit(random), 0.2f, 0.f},
                        .light = {(unit(random) - 0.5f) * distance, -1.2f, distance, 2.f + (6.f * unit(random))}});
      if (draw % 8 == 6 && index == 8) {
        auto& torch = lights.back();
        torch = {.colour = {4.5f, 1.f, 0.2f, 0.f}, .light = {torch.light[0] * 9.f / distance, -1.2f, 9.f, 8.f}};
      }
    }
  }
  return lights;
}

// 9. The pick at a battle's light count: sss_lights since its repeat test reads a light's position only where the scores
// match against f6408aa1's (run.ps1's csos), on the same draws, the first 102 (f6408aa1's pick saw 4096 lights): the list,
// the dispatches, their coordinates and arguments to the bit, the lit bits within case 1's variance (0.2%); and with every
// draw the pick the CPU's of the whole list (repeats once, mirrored lights both).
// CONTROL: the CPU's pick without the repeat test must differ.
static void TestBattleLights(const std::string& before) {
  std::printf("9. Torch and Fire Shadows at a battle's light count\n");
  MakeDevice();
  const std::array<Box, 1> boxes = {{{.low = {-0.5f, -2.f, 9.5f}, .high = {0.5f, -1.f, 10.5f}}}};
  const Frame frame = MakeFrame(480, 270, boxes, BOX_SUN);
  const auto battle = BattleLights();
  constexpr uint32_t WANTED = 32;
  auto& objects = sss::internal::runtime.objects;
  // R-817: the march read no R_j before (f6408aa1's pick writes none): the march as it was, both sides.
  use_light_forms = UseTodayLightForms;
  struct Outputs {
    std::vector<std::array<float, 4>> list;
    std::vector<std::array<int32_t, 4>> dispatches;
    std::vector<std::array<float, 4>> coordinates;
    std::vector<uint32_t> arguments;
    std::vector<uint32_t> mask;
  };
  const auto run = [&](std::span<const LightInstance> drawn) {
    REQUIRE(LightFrames(frame, drawn, WANTED, 0.f, 40));
    return Outputs{.list = ReadBuffer<std::array<float, 4>>(objects.lights.list.Get()),
                   .dispatches = ReadBuffer<std::array<int32_t, 4>>(objects.lights.dispatches.Get()),
                   .coordinates = ReadBuffer<std::array<float, 4>>(objects.lights.coordinates.Get()),
                   .arguments = ReadBuffer<uint32_t>(objects.lights.arguments.Get()),
                   .mask = ReadView<uint32_t>(objects.lights.mask_uav.Get())};
  };
  const auto first_draws = std::span<const LightInstance>(battle).first(102 * 40);
  const Outputs whole = run(battle);
  // The pick with f6408aa1's score and Bend's own dispatch list, as there (this tree's has a pixel of room more: case 19).
  objects.lights.shader = LoadCso(before + "\\list1_sss_lights_reach.cso");
  Outputs now = run(first_draws);
  // R-817: the pick is sss_lights_reach (Attila's embedded light forms read its R_j): the z of the header (the session's
  // largest reach) and of each dispatch's second entry (its R_j) is f6408aa1's 0.
  for (size_t index = 0; index < now.dispatches.size(); index += 2) now.dispatches[index][2] = 0;
  // A listed light past the march's budget carries a mark in its colour's w since Torch and Fire Shadows "All"; f6408aa1 had none.
  for (size_t rank = 0; rank < lights::internal::LIST_LIGHTS; ++rank) now.list[lights::internal::LIST_LIGHTS + 1 + rank][3] = 0.f;
  const auto old_bytes = ReadFile(before + "\\sss_lights_f6408aa1.cso");
  REQUIRE(!old_bytes.empty());
  REQUIRE(SUCCEEDED(device->CreateComputeShader(old_bytes.data(), old_bytes.size(), nullptr, objects.lights.shader.ReleaseAndGetAddressOf())));
  const Outputs then = run(first_draws);
  // Pixels Bend's waves write twice in one dispatch vary between runs (case 1): the bits at most 0.2% apart.
  size_t mask_apart = 0;
  for (size_t pixel = 0; pixel < now.mask.size(); ++pixel) mask_apart += (now.mask[pixel] != then.mask[pixel]) ? 1 : 0;
  const auto bytes_equal = [](const auto& a, const auto& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0;
  };
  const bool same = bytes_equal(now.list, then.list) && bytes_equal(now.dispatches, then.dispatches) && bytes_equal(now.coordinates, then.coordinates)
                    && bytes_equal(now.arguments, then.arguments);
  std::printf("   %zu instances in %zu draws: list, dispatches, coordinates, arguments %s f6408aa1's; lit bits %zu of %zu pixels apart\n",
              first_draws.size(), first_draws.size() / 40, same ? "the same as" : "NOT AS", mask_apart, now.mask.size());
  // Which output and where (the first word apart).
  const auto first_apart = [](const char* name, const auto& a, const auto& b) {
    const auto* x = reinterpret_cast<const uint32_t*>(a.data());
    const auto* y = reinterpret_cast<const uint32_t*>(b.data());
    const size_t words = std::min(a.size() * sizeof(a[0]), b.size() * sizeof(b[0])) / 4;
    for (size_t word = 0; word < words; ++word) {
      if (x[word] != y[word]) {
        std::printf("   %s: word %zu of %zu apart: 0x%08X against f6408aa1's 0x%08X\n", name, word, words, x[word], y[word]);
        return;
      }
    }
    if (a.size() != b.size()) std::printf("   %s: sizes %zu and %zu\n", name, a.size(), b.size());
  };
  first_apart("list", now.list, then.list);
  first_apart("dispatches", now.dispatches, then.dispatches);
  first_apart("coordinates", now.coordinates, then.coordinates);
  first_apart("arguments", now.arguments, then.arguments);
  CHECK(same);
  CHECK(mask_apart * 500 < now.mask.size());
  // The CPU's pick of all of them: a light once (its first), the best WANTED by score, ties in order.
  const auto score = [](const LightInstance& instance) { return tw_torch_score::Score(instance.colour, instance.light); };
  const auto pick = [&](bool once) {
    std::vector<LightInstance> candidates;
    for (size_t index = 0; index < battle.size(); ++index) {
      const auto& instance = battle[index];
      const bool repeat = once && std::any_of(battle.begin(), battle.begin() + static_cast<std::ptrdiff_t>(index), [&](const LightInstance& other) {
                            return score(other) == score(instance) && other.light == instance.light;
                          });
      if (!repeat) candidates.push_back(instance);
    }
    std::ranges::stable_sort(candidates, [&](const LightInstance& a, const LightInstance& b) { return score(a) > score(b); });
    candidates.resize(WANTED);
    return candidates;
  };
  const auto matches = [&](const std::vector<LightInstance>& expected) {
    uint32_t count = 0;
    std::memcpy(&count, &whole.list[lights::internal::LIST_LIGHTS][0], sizeof(count));
    bool equal = count == WANTED;
    for (uint32_t rank = 0; equal && rank < WANTED; ++rank) {
      equal = whole.list[rank] == expected[rank].light && whole.list[lights::internal::LIST_LIGHTS + 1 + rank][0] == expected[rank].colour[0];
    }
    return equal;
  };
  const auto expected = pick(true);
  const auto mirrored = std::ranges::count_if(expected, [&](const LightInstance& a) {
    return std::ranges::any_of(expected, [&](const LightInstance& b) { return b.light[0] == -a.light[0] && b.light[0] != 0.f && b.light[2] == a.light[2]; });
  });
  const bool cpu = matches(expected);
  const bool control = matches(pick(false));
  std::printf("   the %u picked are the CPU's, in order: %s (%td of them mirrored pairs); CONTROL without the repeat test: %s\n", WANTED,
              cpu ? "yes" : "NO", mirrored, control ? "THE SAME (no repeat in the pick)" : "differs");
  CHECK(cpu && mirrored > 0);
  CHECK(!control);
  // X29: a torch on the camera's plane (view z 0, on the camera's x axis: clip w exactly 0): its Bend coordinate finite
  // (Bend's w == 0 guard, bend_sss_cpu.h). CONTROL (must fail): f6408aa1's sss_lights, without the guard, bound above.
  const LightInstance on_plane = {.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {3.f, 0.f, 0.f, 6.f}};
  const auto plane_coordinate = [&] {
    REQUIRE(LightFrames(frame, std::span(&on_plane, 1), 4));
    return ReadBuffer<std::array<float, 4>>(objects.lights.coordinates.Get())[0];
  };
  const auto finite = [](const std::array<float, 4>& coordinate) { return std::ranges::all_of(coordinate, [](float value) { return std::isfinite(value); }); };
  const auto unguarded = plane_coordinate();
  REQUIRE(SUCCEEDED(device->CreateComputeShader(__sss_lights.data(), __sss_lights.size(), nullptr, objects.lights.shader.ReleaseAndGetAddressOf())));
  const auto guarded = plane_coordinate();
  std::printf("   a torch on the camera's plane: coordinate (%g, %g, %g, %g); CONTROL f6408aa1's (%g, %g, %g, %g)\n", guarded[0], guarded[1], guarded[2],
              guarded[3], unguarded[0], unguarded[1], unguarded[2], unguarded[3]);
  CHECK(finite(guarded));
  CHECK(!finite(unguarded));
}

static void TestReplay() {
  std::printf("6. the banners' replay\n");
  MakeDevice();
  constexpr UINT W = 256;
  constexpr UINT H = 144;
  auto& runtime = sss::internal::runtime;
  const Frame frame = MakeFrame(W, H, BOX_SCENE, BOX_SUN);
  sss::Settings settings = Defaults();
  settings.thin_light = 0.35f;
  RunFrame(frame, settings);  // the module's objects
  ++runtime.frame;
  // The game: a G-buffer target, its depth (D32), a vertex shader placing quads by the camera, a pixel shader.
  const char* vertex_source = R"(
cbuffer camera : register(b0) { float4x4 view_projection; }
float4 main(float3 position : POSITION) : SV_Position { return mul(float4(position, 1), view_projection); })";
  const char* pixel_source = R"(float4 main(float4 position : SV_Position) : SV_Target { return float4(0.5, 0.25, 0.125, 1); })";
  const auto vertex_code = Compile(vertex_source, "vs_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf())));
  const auto pixel_code = Compile(pixel_source, "ps_5_0");
  ComPtr<ID3D11PixelShader> pixel_shader;
  REQUIRE(SUCCEEDED(device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, pixel_shader.GetAddressOf())));
  const D3D11_INPUT_ELEMENT_DESC element = {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  ComPtr<ID3D11InputLayout> layout;
  REQUIRE(SUCCEEDED(device->CreateInputLayout(&element, 1, vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), layout.GetAddressOf())));
  // A banner 2 x 2 m at 10 m, then a board in front of its left half.
  const std::array<float, 36> quads = {-1.f, -1.f, 10.f, -1.f, 1.f, 10.f, 1.f, 1.f, 10.f, -1.f, -1.f, 10.f, 1.f, 1.f, 10.f, 1.f, -1.f, 10.f,
                                       -3.f, -3.f, 8.f, -3.f, 3.f, 8.f, 0.f, 3.f, 8.f, -3.f, -3.f, 8.f, 0.f, 3.f, 8.f, 0.f, -3.f, 8.f};
  const auto vertices = MakeBuffer(sizeof(quads), D3D11_BIND_VERTEX_BUFFER, quads.data());
  std::array<float, 16> matrix = {};
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) matrix[(j * 4) + i] = frame.camera.view_projection[i][j];
  }
  const auto camera = MakeBuffer(sizeof(matrix), D3D11_BIND_CONSTANT_BUFFER, matrix.data());
  const Texture target = MakeTexture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0, D3D11_BIND_RENDER_TARGET);
  const Texture kept = MakeTexture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> target_view;
  ComPtr<ID3D11RenderTargetView> kept_view;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(target.texture.Get(), nullptr, target_view.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(kept.texture.Get(), nullptr, kept_view.GetAddressOf())));
  const D3D11_TEXTURE2D_DESC depth_desc = {W, H, 1, 1, DXGI_FORMAT_R32_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT,
                                           D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, 0, 0};
  ComPtr<ID3D11Texture2D> depth;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, depth.GetAddressOf())));
  const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  ComPtr<ID3D11DepthStencilView> depth_view;
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth.Get(), &dsv_desc, depth_view.GetAddressOf())));
  const D3D11_DEPTH_STENCIL_DESC depth_state_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL,
                                                     .DepthFunc = D3D11_COMPARISON_LESS, .StencilEnable = TRUE, .StencilReadMask = 0xFF,
                                                     .StencilWriteMask = 0xFF,
                                                     .FrontFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS},
                                                     .BackFace = {D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS}};
  ComPtr<ID3D11DepthStencilState> depth_state;
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&depth_state_desc, depth_state.GetAddressOf())));
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> rasterizer;
  REQUIRE(SUCCEEDED(device->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf())));
  D3D11_BLEND_DESC blend_desc = {};
  blend_desc.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, 0x7};
  ComPtr<ID3D11BlendState> blend;
  REQUIRE(SUCCEEDED(device->CreateBlendState(&blend_desc, blend.GetAddressOf())));
  context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  std::array<ID3D11RenderTargetView*, 8> targets = {target_view.Get(), nullptr, nullptr, nullptr, nullptr, nullptr, kept_view.Get(), nullptr};
  context->OMSetRenderTargets(8, targets.data(), depth_view.Get());
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(W), static_cast<float>(H), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(rasterizer.Get());
  const std::array<float, 4> blend_factor = {0.1f, 0.2f, 0.3f, 0.4f};
  context->OMSetBlendState(blend.Get(), blend_factor.data(), 0x00FF00FFu);
  context->OMSetDepthStencilState(depth_state.Get(), 7);
  context->IASetInputLayout(layout.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const UINT stride = 12;
  const UINT offset = 0;
  context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &stride, &offset);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, camera.GetAddressOf());
  context->PSSetShader(pixel_shader.Get(), nullptr, 0);

  mock::Device mock_device;
  mock_device.native = device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  static constexpr sss::ThinShader BANNER = {.hash = 0x12345678};
  DrawContext command;
  command.cmd_list = &commands;
  command.callback_data = &BANNER;
  command.arguments = {.vertex_count = 6, .instance_count = 1};
  context->Draw(6, 0);  // the game's draw
  const auto depth_drawn = ReadTexture<float>(depth.Get());
  const auto result = sss::OnThinDraw.template operator()<sss::ThinShader>(command);
  REQUIRE(result.finalize_callback != nullptr && result.post_callback == nullptr && !result.bypass);
  result.finalize_callback(command, nullptr);
  CHECK(runtime.thin_frame == runtime.frame);
  CHECK(depth_drawn == ReadTexture<float>(depth.Get()));
  // The game's state as it was.
  std::array<ID3D11RenderTargetView*, 8> bound_targets = {};
  ComPtr<ID3D11DepthStencilView> bound_depth;
  context->OMGetRenderTargets(8, bound_targets.data(), bound_depth.GetAddressOf());
  CHECK(bound_targets == targets);
  CHECK(bound_depth.Get() == depth_view.Get());
  for (auto* bound : bound_targets) {
    if (bound != nullptr) bound->Release();
  }
  ComPtr<ID3D11PixelShader> bound_pixel_shader;
  context->PSGetShader(bound_pixel_shader.GetAddressOf(), nullptr, nullptr);
  CHECK(bound_pixel_shader.Get() == pixel_shader.Get());
  ComPtr<ID3D11RasterizerState> bound_rasterizer;
  context->RSGetState(bound_rasterizer.GetAddressOf());
  CHECK(bound_rasterizer.Get() == rasterizer.Get());
  ComPtr<ID3D11DepthStencilState> bound_depth_state;
  UINT stencil_reference = 0;
  context->OMGetDepthStencilState(bound_depth_state.GetAddressOf(), &stencil_reference);
  CHECK(bound_depth_state.Get() == depth_state.Get() && stencil_reference == 7);
  ComPtr<ID3D11BlendState> bound_blend;
  std::array<float, 4> bound_factor = {};
  UINT sample_mask = 0;
  context->OMGetBlendState(bound_blend.GetAddressOf(), bound_factor.data(), &sample_mask);
  CHECK(bound_blend.Get() == blend.Get() && bound_factor == blend_factor && sample_mask == 0x00FF00FFu);

  context->Draw(6, 6);  // a later draw: the board
  const auto scene_depth = ReadTexture<float>(depth.Get());
  const auto thin = ReadView<float>(runtime.objects.thin_srv.Get());
  int tagged = 0;
  int covered = 0;
  int covered_tagged = 0;
  int elsewhere_wrong = 0;
  const auto matches = [](float thin_depth, float depth_value) {
    const float remaining = std::fabs(1.f - depth_value);
    return remaining > 1e-7f && std::fabs(thin_depth - depth_value) <= 4e-7f + (2e-4f * remaining);
  };
  for (size_t pixel = 0; pixel < thin.size(); ++pixel) {
    const bool banner = depth_drawn[pixel] < 1.f;
    const bool board = scene_depth[pixel] < depth_drawn[pixel] || (!banner && scene_depth[pixel] < 1.f);
    if (banner && !board) {
      tagged += matches(thin[pixel], scene_depth[pixel]) ? 1 : 0;
    } else if (banner) {
      ++covered;
      covered_tagged += matches(thin[pixel], scene_depth[pixel]) ? 1 : 0;
    } else if (thin[pixel] != 1.f) {
      ++elsewhere_wrong;
    }
  }
  const auto visible = std::ranges::count_if(std::views::iota(size_t{0}, thin.size()), [&](size_t pixel) {
    return depth_drawn[pixel] < 1.f && !(scene_depth[pixel] < depth_drawn[pixel]);
  });
  std::printf("   banner pixels in view %zu: %d tagged; covered later %d: %d tagged; elsewhere not far: %d\n", static_cast<size_t>(visible), tagged,
              covered, covered_tagged, elsewhere_wrong);
  CHECK(visible > 100 && tagged == visible);
  CHECK(covered > 100 && covered_tagged == 0);
  CHECK(elsewhere_wrong == 0);

  // The frames after it, each behind a present.
  mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
  mock_device.back_buffer.texture.width = W;
  mock_device.back_buffer.texture.height = H;
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  constexpr UINT BANNER_QUAD = 0;
  constexpr UINT BOARD_QUAD = 6;
  const auto draw_frame = [&](const char* name, std::initializer_list<UINT> first_vertices) {
    context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
    for (const UINT first_vertex : first_vertices) {
      context->Draw(6, first_vertex);
      command.arguments.first_vertex = first_vertex;
      const auto drawn = sss::OnThinDraw.template operator()<sss::ThinShader>(command);
      REQUIRE(drawn.finalize_callback != nullptr);
      drawn.finalize_callback(command, nullptr);
    }
    const auto frame_depth = ReadTexture<float>(depth.Get());
    const auto frame_thin = ReadView<float>(runtime.objects.thin_srv.Get());
    int in_view = 0;
    int in_view_tagged = 0;
    int stray = 0;
    for (size_t pixel = 0; pixel < frame_thin.size(); ++pixel) {
      if (frame_depth[pixel] < 1.f) {
        ++in_view;
        in_view_tagged += matches(frame_thin[pixel], frame_depth[pixel]) ? 1 : 0;
      } else if (frame_thin[pixel] != 1.f) {
        ++stray;
      }
    }
    std::printf("   %s: %d pixels in view, %d tagged; elsewhere not far: %d\n", name, in_view, in_view_tagged, stray);
    CHECK(in_view > 100 && in_view_tagged == in_view);
    CHECK(stray == 0);
  };
  const auto present = [&] {
    sss::Update(&swapchain, settings);
    const auto left = ReadView<float>(runtime.objects.thin_srv.Get());
    const auto left_over = std::ranges::count_if(left, [](float value) { return value != 1.f; });
    std::printf("   after the present: not far %zu\n", static_cast<size_t>(left_over));
    CHECK(left_over == 0);
  };
  present();
  draw_frame("the board alone", {BOARD_QUAD});
  present();
  draw_frame("the banner alone", {BANNER_QUAD});
  present();
  draw_frame("the board, then the banner", {BOARD_QUAD, BANNER_QUAD});
  present();
  // Held here, so that the new one is no memory of the one cleared.
  const ComPtr<ID3D11Texture2D> let_go = runtime.objects.thin_texture;
  settings.thin_light = 0.f;
  sss::Update(&swapchain, settings);
  settings.thin_light = 0.35f;
  sss::Update(&swapchain, settings);
  REQUIRE(!runtime.objects.thin_texture);
  draw_frame("the banner in a depth made again", {BANNER_QUAD});
  CHECK(runtime.objects.thin_texture != let_go);
}

static void TestRowsTurnedOff() {
  std::printf("7. rows turned off\n");
  MakeDevice();
  auto& runtime = sss::internal::runtime;
  auto& objects = runtime.objects;
  const std::array<Box, 2> boxes = {{BOX_SCENE[0], {.low = {-1.f, -0.6f, 12.f}, .high = {1.f, 1.4f, 12.05f}, .kind = Kind::THIN, .albedo = {0.8f, 0.1f, 0.1f}}}};
  const Frame frame = MakeFrame(480, 270, boxes, BOX_SUN);
  const LightInstance torch = {.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {2.f, -1.2f, 10.f, 6.f}};
  const auto buffer = MakeBuffer(sizeof(torch), D3D11_BIND_VERTEX_BUFFER, &torch);
  const lights::Instances drawn = {.buffer = buffer.Get(), .first = 0, .count = 1, .stride = sizeof(LightInstance),
                                   .position = offsetof(LightInstance, light), .colour = offsetof(LightInstance, colour)};
  sss::Settings all = Defaults();
  all.thin_light = 0.35f;
  all.coloured = true;
  all.sun_disk = 0.5f;
  all.lights = 4;
  // Two frames (the second marches the first's light), the lights taken off after each light draw (rt_scene's
  // UnbindLocalLights).
  const auto run_all = [&] {
    for (int repeat = 0; repeat < 2; ++repeat) {
      RunFrame(frame, all, true);
      lights::OnLightDraw(context.Get(), drawn);
      ID3D11ShaderResourceView* none = nullptr;
      context->PSSetShaderResources(lights::internal::LIGHT_MASK_SLOT, 1, &none);
    }
  };
  run_all();
  REQUIRE(objects.tint.srv && objects.penumbra.srv && objects.lights.shader && objects.lights.mask_srv && runtime.tint_frame == runtime.frame);
  // Their resources held here too: this the one reference left once the module lets them go.
  const auto resource = [](ID3D11View* view) {
    ComPtr<ID3D11Resource> held;
    view->GetResource(held.GetAddressOf());
    return held;
  };
  const auto only_here = [](IUnknown* object) {
    object->AddRef();
    return object->Release() == 1;
  };
  const ComPtr<ID3D11Resource> tint = resource(objects.tint.srv.Get());
  const ComPtr<ID3D11Resource> penumbra = resource(objects.penumbra.srv.Get());
  const ComPtr<ID3D11Resource> mask = resource(objects.lights.mask_srv.Get());
  const ComPtr<ID3D11Buffer> instances = objects.lights.instances[0];
  // The filter a sun draw left at t50.
  context->PSSetShaderResources(sss::internal::TINT_SLOT, 1, objects.tint.srv.GetAddressOf());
  runtime.bound_tint = objects.tint.srv;

  mock::Device mock_device;
  mock_device.native = device;
  mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
  mock_device.back_buffer.texture.width = 480;
  mock_device.back_buffer.texture.height = 270;
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;
  sss::Settings settings = all;
  settings.coloured = false;
  sss::Update(&swapchain, settings);
  CHECK(!objects.tint.srv && !objects.tint.uav && objects.thin_srv && objects.penumbra.srv && objects.lights.shader);
  // The next sun draw (of a shader not patched: no occlusion) takes the filter off.
  static const twattila::light_bounce::SunDraw SUN = {.shader_hash = 0x87654321u};
  DrawContext command;
  command.cmd_list = &commands;
  command.callback_data = &SUN;
  sss::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
  ComPtr<ID3D11ShaderResourceView> bound;
  context->PSGetShaderResources(sss::internal::TINT_SLOT, 1, bound.GetAddressOf());
  const bool tint_freed = !bound && !runtime.bound_tint && only_here(tint.Get());
  settings.sun_disk = 0.f;
  sss::Update(&swapchain, settings);
  const bool penumbra_freed = !objects.penumbra.uav && !objects.penumbra.srv && only_here(penumbra.Get());
  CHECK(objects.thin_srv && objects.lights.shader);
  settings.lights = 0;
  sss::Update(&swapchain, settings);
  const bool lights_freed = !objects.lights.shader && !objects.lights.camera && !objects.lights.mask_uav && !objects.lights.mask_srv
                            && objects.lights.records[0].empty() && objects.lights.records[1].empty() && only_here(mask.Get())
                            && only_here(instances.Get());
  CHECK(objects.thin_srv);
  settings.thin_light = 0.f;
  sss::Update(&swapchain, settings);
  const bool banners_freed = !objects.thin_texture && !objects.thin_rtv && !objects.thin_srv && !objects.thin_depth_state && objects.thin_rasterizers.empty();
  std::printf("   let go: Coloured Shadows' filter %s (t50 %s), the penumbra %s, the lights' %s, the banners' depth %s\n", tint_freed ? "yes" : "NO",
              bound ? "still bound" : "free", penumbra_freed ? "yes" : "NO", lights_freed ? "yes" : "NO", banners_freed ? "yes" : "NO");
  CHECK(tint_freed && penumbra_freed && lights_freed && banners_freed);
  // On again: made again.
  run_all();
  CHECK(objects.tint.srv && objects.penumbra.srv && objects.lights.shader && objects.lights.mask_srv && runtime.tint_frame == runtime.frame
        && runtime.soft_frame == runtime.frame);
}

#ifndef SSS_ROW_BEFORE
static void TestLeftovers(const std::string& before_folder) {
  std::printf("21. what an off row leaves; Debug View 2's red edge below 100%%\n");
  MakeDevice();
  auto& runtime = sss::internal::runtime;
  auto& objects = runtime.objects;
  constexpr UINT WIDTH = 480;
  constexpr UINT HEIGHT = 270;
  mock::Device mock_device;
  mock_device.native = device;
  mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
  mock_device.back_buffer.texture.width = WIDTH;
  mock_device.back_buffer.texture.height = HEIGHT;
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  mock::CommandList commands;
  commands.owner = &mock_device;
  commands.native = context;

  const Texture scene = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R24G8_TYPELESS, nullptr, 0, D3D11_BIND_DEPTH_STENCIL);
  const D3D11_DEPTH_STENCIL_VIEW_DESC scene_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  ComPtr<ID3D11DepthStencilView> scene_depth;
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(scene.texture.Get(), &scene_desc, scene_depth.GetAddressOf())));
  const Texture picture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, nullptr, 0, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> picture_view;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(picture.texture.Get(), nullptr, picture_view.GetAddressOf())));

  sss::Settings on = Defaults();
  on.samples = 60.f;
  on.foliage_light = 0.5f;
  on.debug_view = 2;
  // The game's order: the depth before and after the leaves, the sun's draw, the tone mapper's, the viewport the rendered part's.
  const auto run = [&](const Frame& frame, UINT render_width, UINT render_height) {
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(render_width), .Height = static_cast<float>(render_height), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    RunFrame(frame, on);
    context->OMSetRenderTargets(0, nullptr, scene_depth.Get());
    for (const bool after : {false, true}) {
      DrawContext command;
      command.cmd_list = &commands;
      command.callback_data = &after;
      sss::OnFoliageOrder.template operator()<bool>(command);
    }
    context->OMSetRenderTargets(1, picture_view.GetAddressOf(), nullptr);
    sss::OnTonemapDrawn(&commands);
    context->OMSetRenderTargets(0, nullptr, nullptr);
  };
  const auto copies_made = [&] {
    return objects.before_foliage && objects.before_foliage_srv && objects.after_foliage && objects.after_foliage_srv
           && runtime.before_foliage_frame == runtime.frame && runtime.after_foliage_frame == runtime.frame;
  };
  const auto picture_made = [&] { return objects.debug_texture && objects.debug_uav && runtime.debug_frame == runtime.frame; };

  const Frame box = MakeFrame(WIDTH, HEIGHT, BOX_SCENE, BOX_SUN);
  run(box, WIDTH, HEIGHT);
  REQUIRE(copies_made() && picture_made());
  // Held here too: this the one reference left once the module lets them go.
  const ComPtr<ID3D11Texture2D> before = objects.before_foliage;
  const ComPtr<ID3D11Texture2D> after = objects.after_foliage;
  const ComPtr<ID3D11Texture2D> shown = objects.debug_texture;
  const auto only_here = [](IUnknown* object) {
    object->AddRef();
    return object->Release() == 1;
  };
  sss::Update(&swapchain, on);
  const bool kept = objects.before_foliage == before && objects.after_foliage == after && objects.debug_texture == shown;
  sss::Settings off = on;
  off.foliage_light = 0.f;
  sss::Update(&swapchain, off);
  const bool copies_freed = only_here(before.Get()) && only_here(after.Get()) && !objects.before_foliage_srv && !objects.after_foliage_srv;
  const bool picture_kept = objects.debug_texture == shown;
  off.debug_view = 0;
  sss::Update(&swapchain, off);
  const bool picture_freed = only_here(shown.Get()) && !objects.debug_uav;
  std::printf("   rows on: %s; let go: the foliage's depth copies %s (the picture %s), the Debug View's picture %s\n", kept ? "kept" : "NOT KEPT",
              copies_freed ? "yes" : "NO", picture_kept ? "kept" : "NOT KEPT", picture_freed ? "yes" : "NO");
  CHECK(kept && copies_freed && picture_kept && picture_freed);
  run(box, WIDTH, HEIGHT);
  CHECK(copies_made() && picture_made());

  // The rendered part's share under some red: red over green by 0.6 x cut x max(lit, 0.35) (sss_debug).
  const auto red_share = [&](const Vector& sun, UINT render_width, UINT render_height) {
    const Frame frame = (render_width == WIDTH) ? MakeFrame(WIDTH, HEIGHT, {}, sun) : ScaledFrame(WIDTH, HEIGHT, render_width, render_height, {}, sun);
    twattila::frame_history::render_width = render_width;
    twattila::frame_history::render_height = render_height;
    run(frame, render_width, render_height);
    twattila::frame_history::render_width = 0;
    twattila::frame_history::render_height = 0;
    CHECK(runtime.debug_frame == runtime.frame);
    const auto halves = ReadTexture<std::array<uint16_t, 4>>(picture.texture.Get());
    size_t red = 0;
    for (UINT y = 0; y < render_height; ++y) {
      for (UINT x = 0; x < render_width; ++x) {
        const auto& texel = halves[(size_t{y} * WIDTH) + x];
        // Halves of the same sign compare as their bits; 0.02 apart at least.
        const auto value = [](uint16_t half) {
          return (half < 0x400) ? 0.f : std::ldexp(1.f + (static_cast<float>(half & 0x3FF) / 1024.f), (half >> 10) - 15);
        };
        red += (value(texel[0]) - value(texel[1]) > 0.02f) ? 1 : 0;
      }
    }
    return static_cast<double>(red) / (static_cast<double>(render_width) * render_height);
  };
  const auto older = ReadFile(before_folder + "\\sss_debug.cso");
  ComPtr<ID3D11ComputeShader> render_pixels;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(older.data(), older.size(), nullptr, render_pixels.GetAddressOf())));
  for (const Vector& sun : {BOX_SUN, Vector{0.6f, -0.5f, -0.6f}}) {
    const double whole = red_share(sun, WIDTH, HEIGHT);
    const double half = red_share(sun, WIDTH / 2, HEIGHT / 2);
    const ComPtr<ID3D11ComputeShader> shipped = objects.debug;
    objects.debug = render_pixels;
    const double control = red_share(sun, WIDTH / 2, HEIGHT / 2);
    objects.debug = shipped;
    std::printf("   sun %s the camera: red over %.1f%% of the picture at 100%%, %.1f%% at 50%%; CONTROL %.1f%%\n", (sun[2] > 0.f) ? "behind" : "in front of",
                whole * 100., half * 100., control * 100.);
    CHECK(whole > 0.02 && std::fabs(half - whole) < 0.1 * whole);
    CHECK(std::fabs(control - whole) > 0.3 * whole);
  }

  // The device goes: the filter left at t50 with it.
  sss::Settings coloured = Defaults();
  coloured.thin_light = 0.35f;
  coloured.coloured = true;
  RunFrame(box, coloured, true);
  REQUIRE(objects.tint.srv);
  runtime.bound_tint = objects.tint.srv;
  sss::OnDestroyDevice(&mock_device);
  std::printf("   the device gone: the filter left at t50 %s\n", runtime.bound_tint ? "KEPT" : "let go");
  CHECK(!objects.device && !runtime.bound_tint);
}
#endif

// Shogun 2's sun shadow passes' inputs for `frame` (sss.hlsli): camera_VS_PS, shadowmap_PS over 4 cascades (random depths
// around the ground's and the box's, or all lit), the comparison and border samplers, Bend's sss constants for each dispatch
// sss_setup lists, shader_injection (all 0: the rows' defaults; or one row at a value).
struct ShogunInputs {
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> shadow_map;
  ComPtr<ID3D11Texture2D> map;
  ComPtr<ID3D11ShaderResourceView> map_srv;
  ComPtr<ID3D11SamplerState> comparison;
  ComPtr<ID3D11SamplerState> border;
  std::vector<ComPtr<ID3D11Buffer>> bend_buffers;
  std::vector<std::array<uint32_t, 3>> bend_groups;
};

// shader_injection with `rows` (each a row's offset and value; the rest 0).
static ComPtr<ID3D11Buffer> ShogunInjection(const std::vector<std::pair<size_t, float>>& rows) {
  std::vector<float> floats((sizeof(shogun2::ShaderInjectData) + 15) / 16 * 4, 0.f);
  for (const auto& [offset, value] : rows) floats[offset / sizeof(float)] = value;
  return MakeBuffer(static_cast<UINT>(floats.size() * sizeof(float)), D3D11_BIND_CONSTANT_BUFFER, floats.data());
}

static ShogunInputs MakeShogunInputs(const Frame& frame, bool lit_cascades) {
  ShogunInputs inputs;
  const UINT width = frame.camera.width;
  const UINT height = frame.camera.height;
  // The sun's dispatches as sss_setup lists them for the frame: the light coordinate, 8 dispatches' offsets (x the wave size)
  // and wave counts.
  RunFrame(frame, Defaults());
  auto& objects = sss::internal::runtime.objects;
  const auto parameters = ReadBuffer<std::array<int32_t, 4>>(objects.parameters.Get());
  const auto arguments = ReadBuffer<std::array<uint32_t, 3>>(objects.arguments.Get());
  // camera_VS_PS: view_projection c10, inv_view_projection c30, screen_size c37, g_viewport_dimensions c38,
  // g_render_target_dimensions c40 (each register a matrix's column, as MakeFrame's).
  const auto put = [](std::span<float> constants, UINT base, const Matrix& m) {
    for (int i = 0; i < 4; ++i) {
      for (int j = 0; j < 4; ++j) constants[((base + j) * 4) + i] = m[i][j];
    }
  };
  std::array<float, 44 * 4> camera = {};
  put(camera, 10, frame.camera.view_projection);
  put(camera, 30, Inverse(frame.camera.view_projection));
  for (const UINT at : {37u, 38u, 40u}) {
    camera[at * 4] = static_cast<float>(width);
    camera[(at * 4) + 1] = static_cast<float>(height);
    camera[(at * 4) + 2] = 1.f / static_cast<float>(width);
    camera[(at * 4) + 3] = 1.f / static_cast<float>(height);
  }
  // shadowmap_PS: 4 splits of 128 texels, each a top-down map over twice the last's width; fade ranges, bias, the sun, the
  // splits' distances.
  constexpr UINT MAP_SIZE = 128;
  std::array<float, 24 * 4> shadow_map = {MAP_SIZE, MAP_SIZE, 1.f / MAP_SIZE, 1.f / MAP_SIZE};
  for (UINT split = 0; split < 4; ++split) {
    const float scale = 1.f / (8.f * static_cast<float>(1u << split));
    put(shadow_map, 1 + (split * 4), {{{scale, 0.f, 0.f, 0.f}, {0.f, 0.f, -0.01f, 0.f}, {0.f, scale, 0.f, 0.f}, {0.5f, 0.5f - (10.f * scale), 0.5f, 1.f}}});
  }
  std::copy_n(std::array<float, 4>{0.1f, 0.1f, 0.01f, 4.f}.begin(), 4, shadow_map.begin() + (17 * 4));
  std::copy(frame.sun.begin(), frame.sun.end(), shadow_map.begin() + (18 * 4));
  for (UINT split = 0; split < 5; ++split) shadow_map[(19 + split) * 4] = std::array<float, 5>{0.f, 4.f, 8.f, 16.f, 60.f}[split];
  inputs.camera = MakeBuffer(sizeof(camera), D3D11_BIND_CONSTANT_BUFFER, camera.data());
  inputs.shadow_map = MakeBuffer(sizeof(shadow_map), D3D11_BIND_CONSTANT_BUFFER, shadow_map.data());
  // The cascades' depths: random around the ground's and the box's, or the far plane (nothing in them shadowed).
  std::mt19937 random(8);
  std::uniform_real_distribution<float> map_depth(0.47f, 0.53f);
  std::vector<float> map_texels(MAP_SIZE * MAP_SIZE * 4);
  for (auto& texel : map_texels) texel = lit_cascades ? 1.f : map_depth(random);
  const D3D11_TEXTURE2D_DESC map_desc = {MAP_SIZE, MAP_SIZE, 1, 4, DXGI_FORMAT_R32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  std::array<D3D11_SUBRESOURCE_DATA, 4> map_slices = {};
  for (UINT slice = 0; slice < 4; ++slice) map_slices[slice] = {map_texels.data() + (slice * MAP_SIZE * MAP_SIZE), MAP_SIZE * 4, 0};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&map_desc, map_slices.data(), inputs.map.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(inputs.map.Get(), nullptr, inputs.map_srv.GetAddressOf())));
  const D3D11_SAMPLER_DESC comparison_desc = {D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP,
                                        D3D11_TEXTURE_ADDRESS_CLAMP, 0.f, 1, D3D11_COMPARISON_LESS_EQUAL, {}, 0.f, D3D11_FLOAT32_MAX};
  const D3D11_SAMPLER_DESC border_desc = {D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_BORDER, D3D11_TEXTURE_ADDRESS_BORDER,
                                         D3D11_TEXTURE_ADDRESS_BORDER, 0.f, 1, D3D11_COMPARISON_NEVER, {1.f, 1.f, 1.f, 1.f}, 0.f, D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&comparison_desc, inputs.comparison.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&border_desc, inputs.border.GetAddressOf())));
  // Bend's sss constants for each listed dispatch: the game's thickness, edge threshold and contrast, the light coordinate and
  // the dispatch's offset.
  for (size_t dispatch = 0; dispatch < 8; ++dispatch) {
    if (arguments[dispatch][0] == 0 || arguments[dispatch][1] == 0 || arguments[dispatch][2] == 0) continue;
    std::array<uint32_t, 12> bend = {std::bit_cast<uint32_t>(0.005f), std::bit_cast<uint32_t>(0.02f), std::bit_cast<uint32_t>(4.f), 0u};
    for (int axis = 0; axis < 4; ++axis) bend[4 + axis] = static_cast<uint32_t>(parameters[0][axis]);
    bend[8] = static_cast<uint32_t>(parameters[1 + dispatch][0]);
    bend[9] = static_cast<uint32_t>(parameters[1 + dispatch][1]);
    inputs.bend_buffers.push_back(MakeBuffer(sizeof(bend), D3D11_BIND_CONSTANT_BUFFER, bend.data()));
    inputs.bend_groups.push_back(arguments[dispatch]);
  }
  REQUIRE(!inputs.bend_buffers.empty());
  return inputs;
}

// One of Shogun 2's sun shadow passes (`shader`; with the cascades' layout or without, Bend's dispatches or sss02's) on `frame`
// into `output` (R8, cleared first), with `settings` at b13; the extended passes' banners' depth at t5, colour at t6, filter
// at u2 and split texture at u1 (Softer Away from the Caster's penumbra in its g) where given. The mask after it (none
// without `read`: --block-skip-gpu's times have no read-back in them).
struct ShogunExtras {
  ID3D11ShaderResourceView* thin = nullptr;
  ID3D11ShaderResourceView* colour = nullptr;
  ID3D11UnorderedAccessView* tint = nullptr;
  ID3D11UnorderedAccessView* split = nullptr;
};
static std::vector<uint8_t> RunShogunPass(const Frame& frame, const ShogunInputs& inputs, const Texture& output, ID3D11UnorderedAccessView* output_uav,
                                          ID3D11ComputeShader* shader, bool cascades, bool bend, ID3D11Buffer* settings, const ShogunExtras& extras = {},
                                          bool read = true) {
  constexpr std::array<UINT, 4> CLEAR = {};
  context->ClearUnorderedAccessViewUint(output_uav, CLEAR.data());
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(13, 1, &settings);
  context->CSSetConstantBuffers(0, 1, inputs.camera.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, &output_uav, nullptr);
  if (cascades) {
    context->CSSetConstantBuffers(1, 1, inputs.shadow_map.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 4> views = {inputs.map_srv.Get(), frame.colour.srv.Get(), frame.depth.srv.Get(), frame.depth.srv.Get()};
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    const std::array<ID3D11SamplerState*, 2> samplers = {inputs.comparison.Get(), inputs.border.Get()};
    context->CSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  } else {
    context->CSSetShaderResources(0, 1, frame.depth.srv.GetAddressOf());
    context->CSSetSamplers(0, 1, inputs.border.GetAddressOf());
  }
  const std::array<ID3D11ShaderResourceView*, 2> extra_views = {extras.thin, extras.colour};
  context->CSSetShaderResources(5, static_cast<UINT>(extra_views.size()), extra_views.data());
  context->CSSetUnorderedAccessViews(1, 1, &extras.split, nullptr);
  context->CSSetUnorderedAccessViews(2, 1, &extras.tint, nullptr);
  if (bend) {
    for (size_t dispatch = 0; dispatch < inputs.bend_buffers.size(); ++dispatch) {
      context->CSSetConstantBuffers(cascades ? 2 : 1, 1, inputs.bend_buffers[dispatch].GetAddressOf());
      context->Dispatch(inputs.bend_groups[dispatch][0], inputs.bend_groups[dispatch][1], inputs.bend_groups[dispatch][2]);
    }
  } else {
    context->Dispatch((frame.camera.width + 31) / 32, (frame.camera.height + 31) / 32, 1);
  }
  context->ClearState();
  if (!read) return {};
  return ReadTexture<uint8_t>(output.texture.Get());
}

// 10. Shogun 2's Light Through Banners and Coloured Shadows: its extended passes (sss_distance / sss_distance_cascades, which its
//    screen_space_shadows.hpp swaps in; from this tree, run.ps1's after_cso) on case 3's red banner with its depth at t5 and the
//    G-buffer's colour (linear, as Shogun's sun draws read it) at t6, the cascades lit: the banner's shadow keeps Light Through
//    Banners (0.35) of the sun (Bend's occlusion its solid one's x 0.65, within 0.12), the filter at u2 the banner's colour over
//    its brightest channel (red kept), none in the sun; the cascades' version the same within 0.01. With the rows off the
//    extended pass is sss01's (the game's) to the bit. CONTROLS (must fail): the banners' depth unbound, its shadow solid; the
//    filter's target unbound, no filter written.
static void TestShogun2Banners(const std::string& before_folder) {
  std::printf("10. Shogun 2's Light Through Banners, Coloured Shadows\n");
  MakeDevice();
  const Vector sun = {0.2f, -0.6f, -0.77f};
  const std::array<Box, 1> boxes = {{{.low = {-1.f, -0.6f, 12.f}, .high = {1.f, 1.4f, 12.05f}, .kind = Kind::THIN, .albedo = {0.8f, 0.1f, 0.1f}}}};
  Frame frame = MakeFrame(480, 270, boxes, sun);
  const ShogunInputs inputs = MakeShogunInputs(frame, true);
  const UINT w = frame.camera.width;
  const UINT h = frame.camera.height;
  // Shogun's G-buffer colour as the sun draws read it: linear.
  std::vector<uint32_t> linear(w * h);
  for (size_t pixel = 0; pixel < linear.size(); ++pixel) {
    const int hit = frame.picture.hit[pixel];
    const Vector albedo = (hit >= 0) ? boxes[hit].albedo : Vector{0.5f, 0.5f, 0.5f};
    uint32_t packed = 0xFF000000u;
    for (int channel = 0; channel < 3; ++channel) packed |= static_cast<uint32_t>(std::lround(albedo[channel] * 255.f)) << (8 * channel);
    linear[pixel] = packed;
  }
  frame.colour = MakeTexture(w, h, DXGI_FORMAT_R8G8B8A8_UNORM, linear.data(), w * 4);
  const Texture output = MakeTexture(w, h, DXGI_FORMAT_R8_UNORM, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS);
  const Texture tint = MakeTexture(w, h, DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> output_uav;
  ComPtr<ID3D11UnorderedAccessView> tint_uav;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(output.texture.Get(), nullptr, output_uav.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(tint.texture.Get(), nullptr, tint_uav.GetAddressOf())));
  const std::filesystem::path after_folder = std::filesystem::path(before_folder).parent_path() / "after_cso";
  const auto plain = LoadCso((after_folder / "sss01_0x1B529672.cso").string());
  const auto extended = LoadCso((after_folder / "sss_distance.cso").string());
  const auto extended_cascades = LoadCso((after_folder / "sss_distance_cascades.cso").string());
  const auto defaults = ShogunInjection({});
  const auto banners = ShogunInjection({{offsetof(shogun2::ShaderInjectData, sss_banner_light), 0.35f}});
  const ShogunExtras coloured = {.thin = frame.thin.srv.Get(), .colour = frame.colour.srv.Get(), .tint = tint_uav.Get()};
  const auto clear_tint = [&] {
    constexpr std::array<UINT, 4> CLEAR = {};
    context->ClearUnorderedAccessViewUint(tint_uav.Get(), CLEAR.data());
  };

  // The rows off: the extended pass against the game's.
  std::vector<std::vector<uint8_t>> ours;
  std::vector<std::vector<uint8_t>> theirs;
  for (int round = 0; round < RUNS; ++round) {
    ours.push_back(RunShogunPass(frame, inputs, output, output_uav.Get(), extended.Get(), false, true, defaults.Get()));
    theirs.push_back(RunShogunPass(frame, inputs, output, output_uav.Get(), plain.Get(), false, true, defaults.Get()));
  }
  CompareRuns("sss_distance with the rows off against sss01", ours, theirs);

  // The banner's shadow on the ground, away from its edges (3 pixels in), and the ground in the sun.
  const Vector to_sun = {-frame.sun[0], -frame.sun[1], -frame.sun[2]};
  std::vector<uint8_t> shadow(w * h, 0);
  for (size_t pixel = 0; pixel < shadow.size(); ++pixel) {
    float distance = 0.f;
    if (frame.picture.hit[pixel] == -1 && Occluder(boxes, frame.picture.position[pixel], to_sun, 1e30f, &distance) >= 0) shadow[pixel] = 1;
  }
  struct Means {
    double occlusion = 0.0;
    std::array<double, 3> filter = {};
    int inner = 0;
    uint32_t sunlit_tint = 0;
  };
  // Shogun's mask is the shadow term (1 lit): the occlusion 1 - it.
  const auto measure = [&](const std::vector<uint8_t>& mask, const std::vector<uint32_t>& filter) {
    Means means;
    for (UINT y = 3; y + 3 < h; ++y) {
      for (UINT x = 3; x + 3 < w; ++x) {
        bool all = true;
        bool none = true;
        for (int dy = -3; dy <= 3; ++dy) {
          for (int dx = -3; dx <= 3; ++dx) {
            const uint8_t value = shadow[((y + dy) * w) + x + dx];
            all = all && value != 0;
            none = none && value == 0;
          }
        }
        const size_t pixel = (y * w) + x;
        if (all) {
          means.occlusion += 1.0 - (mask[pixel] / 255.0);
          for (int channel = 0; channel < 3; ++channel) means.filter[channel] += ((filter[pixel] >> (8 * channel)) & 0xFF) / 255.0;
          ++means.inner;
        } else if (none && frame.picture.hit[pixel] == -1) {
          means.sunlit_tint = std::max(means.sunlit_tint, filter[pixel] & 0xFFFFFFu);
        }
      }
    }
    REQUIRE(means.inner > 50);
    means.occlusion /= means.inner;
    for (double& channel : means.filter) channel /= means.inner;
    return means;
  };
  const auto pass = [&](ID3D11ComputeShader* shader, bool cascades, ID3D11Buffer* settings, const ShogunExtras& extras) {
    clear_tint();
    const auto mask = RunShogunPass(frame, inputs, output, output_uav.Get(), shader, cascades, true, settings, extras);
    return measure(mask, ReadTexture<uint32_t>(tint.texture.Get()));
  };
  const Means solid = pass(extended.Get(), false, defaults.Get(), {});
  const Means banner = pass(extended.Get(), false, banners.Get(), coloured);
  const Means banner_cascades = pass(extended_cascades.Get(), true, banners.Get(), coloured);
  const Means unbound = pass(extended.Get(), false, banners.Get(), {.colour = coloured.colour, .tint = coloured.tint});
  const Means no_target = pass(extended.Get(), false, banners.Get(), {.thin = coloured.thin, .colour = coloured.colour});
  std::printf("   %d shadow pixels: occlusion %.3f (solid %.3f), filter %.3f %.3f %.3f (expected 0 0.875 0.875), in the sun %06X; with the "
              "cascades %.3f, %.3f %.3f %.3f; CONTROLS the banners' depth unbound %.3f, the filter's target unbound %.3f %.3f %.3f\n",
              banner.inner, banner.occlusion, solid.occlusion, banner.filter[0], banner.filter[1], banner.filter[2], banner.sunlit_tint,
              banner_cascades.occlusion, banner_cascades.filter[0], banner_cascades.filter[1], banner_cascades.filter[2], unbound.occlusion,
              no_target.filter[0], no_target.filter[1], no_target.filter[2]);
  CHECK(solid.occlusion > 0.3);
  CHECK(std::fabs((banner.occlusion / solid.occlusion) - 0.65) < 0.12);
  CHECK(banner.filter[0] < 0.1 && banner.filter[1] > 0.6 && banner.filter[2] > 0.6);
  CHECK(banner.sunlit_tint == 0);
  CHECK(std::fabs(banner_cascades.occlusion - banner.occlusion) < 0.01);
  for (int channel = 0; channel < 3; ++channel) CHECK(std::fabs(banner_cascades.filter[channel] - banner.filter[channel]) < 0.01);
  CHECK(std::fabs((unbound.occlusion / solid.occlusion) - 1.0) < 0.05);
  CHECK(no_target.filter[1] == 0.0 && no_target.filter[2] == 0.0);
}

// ---- 14. The block skip and the FarFade skip ------------------------------------------------------------------------

// Case 14's builds (run.ps1's e2_cso) of the module's Bend passes: `prefix` + sss_bend, sss_bend_extended (the light mode's
// too) and sss_bend_extended_find.
struct BendPasses {
  ComPtr<ID3D11ComputeShader> plain;
  ComPtr<ID3D11ComputeShader> extended;
  ComPtr<ID3D11ComputeShader> find;
};
static BendPasses LoadBendPasses(const std::filesystem::path& folder, const std::string& prefix) {
  return {.plain = LoadCso((folder / (prefix + "sss_bend.cso")).string()),
          .extended = LoadCso((folder / (prefix + "sss_bend_extended.cso")).string()),
          .find = LoadCso((folder / (prefix + "sss_bend_extended_find.cso")).string())};
}
// In the module's place (its device's objects, made first: they keep them until the device changes), in both of S1's
// tiers and below 100% render scale too (the 1920 tier holds every count, case 13; the *_steps shaders take neither skip),
// and in the block skip's twins' slots (BendShader's below each form's skip Length): `twins` there (--block-skip-gpu's
// shipped side: the passes without the skips), else `passes` (the cases test the passes at every Length).
static void UseBendPasses(const BendPasses& passes, const BendPasses* twins = nullptr) {
  auto& objects = sss::internal::runtime.objects;
  REQUIRE(sss::internal::Prepare(device.Get(), std::max(objects.width, 1u), std::max(objects.height, 1u)));
  for (auto* plain : {std::addressof(objects.bend), std::addressof(objects.bend_short), std::addressof(objects.bend_steps), std::addressof(objects.bend_steps_short)}) {
    *plain = passes.plain;
  }
  for (auto* extended : {&objects.bend_extended, &objects.bend_extended_short, &objects.bend_extended_steps, &objects.bend_extended_steps_short}) {
    (*extended)[0] = passes.extended;
    (*extended)[2] = passes.find;
  }
#ifndef SSS_ROW_BEFORE  // no noskip tiers in 50ba8be34's header
  const BendPasses& below = (twins != nullptr ? *twins : passes);
  for (auto* tier : {&objects.noskip[0], &objects.noskip[1]}) {
    *tier = {below.plain, below.extended, below.find};
  }
#endif
  use_light_forms = UseTodayLightForms;
}

// The sun's travel direction whose screen point (the light coordinate) is `ndc_x`, `ndc_y` (y up) of `camera`: in front of
// it (w > 0) or the point behind it (w < 0) that projects there.
static Vector SunAt(const Camera& camera, float ndc_x, float ndc_y, bool behind) {
  const float tan_half_x = TAN_HALF_Y * static_cast<float>(camera.width) / static_cast<float>(camera.height);
  const Vector view = {ndc_x * tan_half_x, ndc_y * TAN_HALF_Y, 1.f};
  Vector travel = {};
  for (int j = 0; j < 3; ++j) {
    travel[j] = ((view[0] * camera.view[j][0]) + (view[1] * camera.view[j][1]) + (view[2] * camera.view[j][2])) * (behind ? 1.f : -1.f);
  }
  return Normalize(travel);
}

// The lanes the shipped passes march by Bend's loop (fewer quads than BlockSkipQuads) on a case: not checked, all, none,
// the light mode's alone (its sun's march takes the block skip).
enum class BendLoop { UNCHECKED, ALL, NONE, LIGHTS };

// One of case 14's frames: its rows (Length, hard and fade-out samples among them), the render size below 100% (0: full),
// the banners' depth this frame, the foliage's depth pass, the lights (the light mode: settings.lights of them), the
// lanes in Bend's loop.
struct SkipCase {
  std::string name;
  const Frame* frame = nullptr;
  sss::Settings settings = Defaults();
  UINT render_width = 0;
  UINT render_height = 0;
  bool thin = false;
  const Foliage* foliage = nullptr;
  std::span<const LightInstance> lights;
  BendLoop bend_loop = BendLoop::UNCHECKED;
};

// What a frame of the module wrote: the occlusion, what the sun draws read where Softness or Softer smoothed it, the
// penumbra (Softer), the filter (Coloured Shadows), each pixel's lights' bits cleared (the light mode's mask inverted).
struct SkipOutputs {
  std::vector<uint8_t> occlusion;
  std::vector<uint8_t> smoothed;
  std::vector<uint16_t> penumbra;
  std::vector<uint32_t> tint;
  std::vector<uint32_t> shadowed;
};

static SkipOutputs RunSkipCase(const SkipCase& skip_case, const BendPasses& passes) {
  auto& runtime = sss::internal::runtime;
  auto& objects = runtime.objects;
  UseBendPasses(passes);
  twattila::frame_history::render_width = skip_case.render_width;
  twattila::frame_history::render_height = skip_case.render_height;
  SkipOutputs outputs;
  if (skip_case.lights.empty()) {
    ID3D11ShaderResourceView* read = RunFrame(*skip_case.frame, skip_case.settings, skip_case.thin, skip_case.foliage);
    if (read != objects.occlusion_srv.Get()) outputs.smoothed = ReadView<uint8_t>(read);
  } else {
    REQUIRE(LightFrames(*skip_case.frame, skip_case.lights, skip_case.settings.lights, 0.f, 0, skip_case.settings));
    outputs.shadowed = ReadView<uint32_t>(objects.lights.mask_uav.Get());
    for (uint32_t& bits : outputs.shadowed) bits = ~bits;
  }
  outputs.occlusion = ReadView<uint8_t>(objects.occlusion_srv.Get());
  if (skip_case.settings.sun_disk > 0.f) outputs.penumbra = ReadView<uint16_t>(objects.penumbra.srv.Get());
  if (runtime.tint_frame == runtime.frame) outputs.tint = ReadView<uint32_t>(objects.tint.srv.Get());
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;
  return outputs;
}

// The PCSS soft form's reach probe (run.ps1: e2_cso\sss_soft_reach.cso; an add-on that embeds sss_soft_pcss), loaded by
// TestBlockSkip.
static ComPtr<ID3D11ComputeShader> soft_reach;
#ifdef SSS_ROW_BEFORE
constexpr bool SOFT_READS_SUN = false;  // 50ba8be34's header: its soft pass reads no sun
#else
constexpr bool SOFT_READS_SUN = sss::SOFT_READS_SUN;
#endif

// Under Softer Away from the Caster in the PCSS form: the pixels whose soft taps read a pixel whose penumbra or occlusion
// varied. Its taps lie in the light's view on the receiver's plane, stretched up to the screen's edge on receivers grazed
// by the sun, so no box bounds them: the pass's own steps (the reach probe: the shipped pass reading a mark beside each
// read) on the module's inputs as the last run left them (outside the varied pixels the same in every run) and `frame`'s
// camera and sun, as Compute binds them.
static std::vector<uint8_t> SoftReach(const Frame& frame, std::span<const uint8_t> occlusion, std::span<const uint8_t> penumbra) {
  auto& objects = sss::internal::runtime.objects;
  std::vector<uint32_t> marks(occlusion.size());
  for (size_t pixel = 0; pixel < marks.size(); ++pixel) {
    marks[pixel] = ((pixel < penumbra.size() && penumbra[pixel] != 0) ? 1u : 0u) | ((occlusion[pixel] != 0) ? 2u : 0u);
  }
  const UINT width = frame.camera.width;
  const auto height = static_cast<UINT>(marks.size() / width);
  D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT,
                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = marks.data(), .SysMemPitch = width * 4};
  ComPtr<ID3D11Texture2D> marked;
  ComPtr<ID3D11Texture2D> found;
  ComPtr<ID3D11ShaderResourceView> marked_view;
  ComPtr<ID3D11UnorderedAccessView> found_view;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &initial, marked.GetAddressOf())));
  desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, found.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(marked.Get(), nullptr, marked_view.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(found.Get(), nullptr, found_view.GetAddressOf())));
  // A texture made without data holds undefined values; the probe writes only the rendered part (pcss2 N3).
  constexpr std::array<UINT, 4> ZERO = {};
  context->ClearUnorderedAccessViewUint(found_view.Get(), ZERO.data());
  sss::internal::ComputeState::Bind(context.Get(), soft_reach.Get(),
                                    {objects.depth_srv.Get(), objects.occlusion_srv.Get(), objects.penumbra.srv.Get(), objects.parameters_srv.Get(),
                                     nullptr, marked_view.Get()},
                                    {nullptr, found_view.Get()},
                                    {frame.camera_constants.Get(), frame.lighting.Get(), objects.settings.Get(), nullptr, objects.extended_settings.Get()});
  context->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
  sss::internal::ComputeState::Bind(context.Get(), nullptr, {}, {}, {});
  const std::vector<uint32_t> bits = ReadView<uint32_t>(found_view.Get());
  std::vector<uint8_t> reached(bits.size());
  std::ranges::transform(bits, reached.begin(), [](uint32_t bit) { return uint8_t{bit != 0}; });
  return reached;
}

// `ours` against `theirs` on a frame, RUNS times each in turns: every output (CompareRuns: more than 10 stable pixels
// not 0); `same` false: the occlusion must differ. `twice`: the pixels the sun's march wrote more than once a frame (the
// writes builds'), where alone the occlusion, the penumbra and the filter may vary or be apart; the smoothed occlusion
// only within its reach of a pixel whose occlusion or penumbra varied: sss_blur's taps Softness apart, sss_soft's search
// and disc within the larger of Softness and the penumbra's most (the form before), the PCSS form's own taps (SoftReach).
// The lights' bits (InterlockedAnd only clears them, in any order): the same in every run.
static void CompareSkipCase(const SkipCase& skip_case, const BendPasses& ours, const BendPasses& theirs, const char* against, bool same = true,
                            std::span<const uint8_t> twice = {}) {
  std::array<std::vector<SkipOutputs>, 2> sides;
  for (int run = 0; run < RUNS * 2; ++run) sides[run % 2].push_back(RunSkipCase(skip_case, ((run % 2) == 0) ? ours : theirs));
  const auto compare = [&](const char* output, auto member, std::span<const uint8_t> allowed) {
    using Texel = typename std::remove_cvref_t<decltype(sides[0][0].*member)>::value_type;
    if ((sides[0][0].*member).empty()) return std::vector<uint8_t>{};
    std::array<std::vector<std::vector<Texel>>, 2> texels;
    for (int side = 0; side < 2; ++side) {
      for (const auto& outputs : sides[side]) texels[side].push_back(outputs.*member);
    }
    return CompareRuns((skip_case.name + ", " + output + " " + against).c_str(), texels[0], texels[1], same, Texel{0}, 10, allowed);
  };
  std::vector<uint8_t> varied = compare("occlusion", &SkipOutputs::occlusion, twice);
  if (!same) return;
  const std::vector<uint8_t> occlusion_varied = varied;
  const std::vector<uint8_t> penumbra = compare("penumbra", &SkipOutputs::penumbra, twice);
  for (size_t pixel = 0; pixel < penumbra.size(); ++pixel) varied[pixel] |= penumbra[pixel];
  if (!sides[0][0].smoothed.empty() && SOFT_READS_SUN && skip_case.settings.sun_disk > 0.f) {
    const std::vector<uint8_t> near_varied = SoftReach(*skip_case.frame, occlusion_varied, penumbra);
    std::printf("   %s: the PCSS soft taps of %td pixels read one that varied\n", skip_case.name.c_str(), std::ranges::count(near_varied, uint8_t{1}));
    compare("smoothed", &SkipOutputs::smoothed, near_varied);
  } else if (!sides[0][0].smoothed.empty()) {
    const int width = static_cast<int>(skip_case.frame->camera.width);
    const int height = static_cast<int>(varied.size()) / width;
    const auto render_height = static_cast<float>((skip_case.render_height != 0) ? skip_case.render_height : skip_case.frame->camera.height);
    const int reach = static_cast<int>(std::ceil(std::max(skip_case.settings.softness, sss::internal::SOFT_RADIUS_2160 * render_height / 2160.f))) + 1;
    std::vector<uint8_t> near_varied(varied.size());
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        if (varied[(y * width) + x] == 0) continue;
        const int left = std::max(x - reach, 0);
        for (int row = std::max(y - reach, 0); row <= std::min(y + reach, height - 1); ++row) {
          std::fill_n(near_varied.begin() + (row * width) + left, std::min(x + reach, width - 1) - left + 1, uint8_t{1});
        }
      }
    }
    compare("smoothed", &SkipOutputs::smoothed, near_varied);
  }
  compare("filter", &SkipOutputs::tint, twice);
  compare("lights' shadows", &SkipOutputs::shadowed, {});
  if (!sides[0][0].shadowed.empty()) {
    const auto identical = std::ranges::count_if(sides[0], [&](const SkipOutputs& outputs) { return outputs.shadowed == sides[0][0].shadowed; })
                           + std::ranges::count_if(sides[1], [&](const SkipOutputs& outputs) { return outputs.shadowed == sides[0][0].shadowed; });
    std::printf("   %s: the lights' bits of %td of %d runs the same as the first's\n", skip_case.name.c_str(), identical, RUNS * 2);
    CHECK(identical == RUNS * 2);
  }
}

// The counter builds' counts (bend_sss_gpu.hlsli BEND_SSS_TEST_COUNTERS: a raw buffer at u7).
struct SkipCounts {
  uint64_t lanes = 0;          // lanes that marched
  uint64_t flipped = 0;        // of them with depth_scale <= 0
  uint64_t blocks = 0;         // the blocks of their main ranges
  uint64_t skipped = 0;        // of those skipped
  uint64_t false_skips = 0;    // samples within the shadow window (|offset| < 1) in skipped blocks
  uint64_t marched = 0;        // quads marched
  uint64_t quads = 0;          // quads in the main ranges
  uint64_t far_faded = 0;      // lanes FarFade left out
  uint64_t flipped_false = 0;  // false skips in lanes with depth_scale <= 0
  uint64_t near_misses = 0;    // samples in skipped blocks within 1e-3 past the window's edge (the false skips too)
  uint64_t flipped_inside = 0; // samples within the window in lanes with depth_scale <= 0 (any block)
  uint64_t bend_loop = 0;      // lanes Bend's loop marched (fewer quads than BlockSkipQuads)

  SkipCounts& operator+=(const SkipCounts& other) {
    lanes += other.lanes;
    flipped += other.flipped;
    blocks += other.blocks;
    skipped += other.skipped;
    false_skips += other.false_skips;
    marched += other.marched;
    quads += other.quads;
    far_faded += other.far_faded;
    flipped_false += other.flipped_false;
    near_misses += other.near_misses;
    flipped_inside += other.flipped_inside;
    bend_loop += other.bend_loop;
    return *this;
  }
};

// The test builds' raw buffer at u7: the counters (16 words), then the writes builds' 6 words per pixel of case 14's
// frames (480 x 270 or 3840 x 2160: TestBlockSkip sets it; their render sizes within), the sun's
// march's pixels, then the light mode's.
static size_t test_pixels = 480 * 270;
constexpr UINT WRITE_WORDS = 6;
// --writes-diagnosis: TestBlockSkip's GPU writes per word on 4 of its cases, nothing else (SHOULD-1's 4K writes miss).
static bool writes_diagnosis = false;
// Case 14's frames and reference: 480 x 270 against 50ba8be34's passes (the default run, x86 too), 3840 x 2160 against
// them, 3840 x 2160 against this tree's without the skips.
enum class SkipForm { BEFORE_SMALL, BEFORE_4K, NO_SKIP_4K };
struct CounterBuffer {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11UnorderedAccessView> uav;
};
// `words` 4-byte words (case 14's: the counters and two passes' writes of test_pixels; case 16's: 16 + 4 a pixel).
static CounterBuffer MakeCounterBuffer(UINT words) {
  CounterBuffer made = {.buffer = MakeBuffer(words * 4, D3D11_BIND_UNORDERED_ACCESS, nullptr, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS)};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                 .Buffer = {.FirstElement = 0, .NumElements = words, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(made.buffer.Get(), &desc, made.uav.GetAddressOf())));
  return made;
}

// The words `work` (dispatches of a test build) left in the buffer, cleared and bound at u7 first (no pass of the module
// binds it).
template <typename Work>
static std::vector<uint32_t> TestWords(const CounterBuffer& counters, Work work) {
  constexpr std::array<UINT, 4> ZEROS = {};
  context->ClearUnorderedAccessViewUint(counters.uav.Get(), ZEROS.data());
  context->CSSetUnorderedAccessViews(7, 1, counters.uav.GetAddressOf(), nullptr);
  work();
  ID3D11UnorderedAccessView* none = nullptr;
  context->CSSetUnorderedAccessViews(7, 1, &none, nullptr);
  return ReadBuffer<uint32_t>(counters.buffer.Get());
}

// The counts of `work` (dispatches of a counter build).
template <typename Work>
static SkipCounts CountSkips(const CounterBuffer& counters, Work work) {
  const auto values = TestWords(counters, work);
  return {.lanes = values[0], .flipped = values[1], .blocks = values[2], .skipped = values[3], .false_skips = values[4], .marched = values[5],
          .quads = values[6], .far_faded = values[7], .flipped_false = values[8], .near_misses = values[9], .flipped_inside = values[10],
          .bend_loop = values[11]};
}

// The writes builds' sums (BEND_SSS_TEST_WRITES: each pixel's count of writes, the shadow terms' sum, least and most bits,
// the hits and the banner samples WriteExtended reads, the same in any order; the sun's march's and the light mode's
// apart) of `ours` against `theirs` over `frames` frames of the same march: every word the same (`same` false: some
// differ; none: numbers only, INFO). `terms_exact` false (against ref_ at 4K; ATN 12-04, R-621's writes bar): the shadow
// terms' words (their sum, least and most bits) numbers only, the driver rounds a build's term in its last bits (the
// writes diagnosis: counts and hits equal, terms 6.1e-05 at most); the counts, hits and banner samples exact. True
// (against 50ba8be34's): every word.
// Each pixel flagged where the sun's march wrote it more than once a frame.
static std::vector<uint8_t> CompareWrites(const std::string& what, const std::vector<uint32_t>& ours, const std::vector<uint32_t>& theirs,
                                          std::optional<bool> same = true, uint32_t frames = 1, bool terms_exact = true) {
  size_t differ = 0;
  size_t terms_differ = 0;
  std::array<size_t, 2> written = {};
  std::vector<uint8_t> twice(test_pixels);
  for (size_t slot = 0; slot < 2 * test_pixels; ++slot) {
    const size_t first = 16 + (WRITE_WORDS * slot);
    bool exact_same = true;
    bool terms_same = true;
    for (size_t word = 0; word < WRITE_WORDS; ++word) {
      const bool equal = ours[first + word] == theirs[first + word];
      if (word == 1 || word >= 4) {
        terms_same = terms_same && equal;
      } else {
        exact_same = exact_same && equal;
      }
    }
    differ += (exact_same && (terms_same || !terms_exact)) ? 0 : 1;
    terms_differ += terms_same ? 0 : 1;
    written[slot / test_pixels] += ours[first];
    if (slot < test_pixels) twice[slot] = (ours[first] > frames) ? 1 : 0;
  }
  std::printf("   %s: %zu writes (and %zu of the light mode), %td pixels written more than once a frame, %zu pixels' sums differ%s; "
              "the terms' words in %zu\n",
              what.c_str(), written[0], written[1], std::ranges::count(twice, 1), differ, terms_exact ? "" : " (counts, hits, banner samples)",
              terms_differ);
  CHECK(written[0] > 0);
  if (same) CHECK(*same == (differ == 0));
  return twice;
}

// The pixels the sun's march wrote more than once a frame in a writes build's sums (`frames` frames): with
// BEND_SSS_ALL_WRITES (R-621's yield compiled out) those 50ba8be34's waves wrote twice, where its outputs may vary.
static std::vector<uint8_t> WrittenTwice(const std::vector<uint32_t>& words, uint32_t frames = 1) {
  std::vector<uint8_t> twice(test_pixels);
  for (size_t pixel = 0; pixel < test_pixels; ++pixel) twice[pixel] = (words[16 + (WRITE_WORDS * pixel)] > frames) ? 1 : 0;
  return twice;
}

// R-620's round in the shipped occlusion, on one frame against the build without it (what the compares with the older commits
// take): `words` the writes build's sums of the same frame, where a pixel written once holds its shadow term whole (the
// occlusion is 1 - it; Shogun 2's passes write the term itself, without the round: none of theirs here). The shipped code is the term's nearest, the other one within the 0.6 ULP D3D11 allows a conversion
// (the functional spec's 3.2.3.6); so the two are at most 1 code apart, and only within 0.1 of a tie. TERM_SLACK: the
// writes build's own term, up to 6.1e-5 from the shipped one's (CompareWrites), in codes. Returns the pixels at a tie.
static size_t CompareRounded(const std::string& name, std::span<const uint8_t> shipped, std::span<const uint8_t> unrounded, std::span<const uint32_t> words) {
  constexpr float TERM_SLACK = 0.02f;
  size_t written = 0;
  size_t ties = 0;
  size_t apart = 0;
  size_t wrong = 0;
  for (size_t pixel = 0; pixel < shipped.size(); ++pixel) {
    const size_t first = 16 + (WRITE_WORDS * pixel);
    if (words[first] != 1) continue;
    const float codes = (1.f - std::bit_cast<float>(words[first + 4])) * 255.f;
    ++written;
    ties += (std::fabs(codes - std::floor(codes) - 0.5f) <= TERM_SLACK) ? 1 : 0;
    apart += (shipped[pixel] != unrounded[pixel]) ? 1 : 0;
    wrong += (std::fabs(static_cast<float>(shipped[pixel]) - codes) > 0.5f + TERM_SLACK || std::fabs(static_cast<float>(unrounded[pixel]) - codes) > 0.6f + TERM_SLACK) ? 1 : 0;
  }
  std::printf("   %s, the shipped round against none: %zu pixels written once, %zu at a tie, %zu a code apart, %zu not the term's code\n", name.c_str(), written, ties, apart, wrong);
  CHECK(written > 0 && wrong == 0);
  return ties;
}

static void PrintCounts(const std::string& name, const SkipCounts& counts) {
  std::printf("   %s: %llu lanes (%llu with depth_scale <= 0, %llu samples of theirs in the window), %.1f%% of %llu blocks skipped (%llu "
              "samples in them within 1e-3 past the window), %.1f%% of the quads marched, %llu lanes FarFade left out, %llu in Bend's loop; "
              "FALSE SKIPS %llu (%llu with depth_scale <= 0)\n",
              name.c_str(), counts.lanes, counts.flipped, counts.flipped_inside,
              100.0 * static_cast<double>(counts.skipped) / static_cast<double>(std::max<uint64_t>(counts.blocks, 1)), counts.blocks, counts.near_misses,
              100.0 * static_cast<double>(counts.marched) / static_cast<double>(std::max<uint64_t>(counts.quads, 1)), counts.far_faded,
              counts.bend_loop, counts.false_skips, counts.flipped_false);
}

// Case 14's scenes on the ground 2 m below the camera. The box scene: a box, a wall behind it, a pole beside it, a red
// banner 3.5 x 4 m.
static std::vector<Box> SkipBoxScene() {
  return {BOX_SCENE[0], {.low = {-6.f, -2.f, 20.f}, .high = {6.f, 0.f, 22.f}}, {.low = {3.f, -2.f, 10.f}, .high = {3.2f, 2.f, 10.2f}},
          {.low = {-5.f, -1.f, 12.f}, .high = {-1.5f, 3.f, 12.05f}, .kind = Kind::THIN, .albedo = {0.8f, 0.1f, 0.1f}}};
}

// A dense field of pillars 0.3 m wide, 4 m high, 1.2 m apart from 6 to 40 m: depth edges in most of Bend's blocks (its
// worst case for the skip).
static std::vector<Box> SkipDenseScene() {
  std::mt19937 random(9);
  std::uniform_real_distribution<float> jitter(-0.3f, 0.3f);
  std::vector<Box> pillars;
  for (int row = 0; row < 14; ++row) {
    for (int column = 0; column < 20; ++column) {
      const float x = -12.f + (1.2f * static_cast<float>(column)) + jitter(random);
      const float z = 6.f + (2.5f * static_cast<float>(row)) + jitter(random);
      pillars.push_back({.low = {x, -2.f, z}, .high = {x + 0.3f, 2.f, z + 0.3f}});
    }
  }
  return pillars;
}

// The sun ahead, its screen point near the top of the view.
static const Vector SKIP_SUN_IN_VIEW = {0.1f, -0.05f, -1.f};

// 32 torches 0.6 m over the ground in front of the box scene's casters (their screen points on surfaces), their reach 1 m,
// 6 to 18 m away: sss_lights' budget (two screens of groups; Bend's dispatches over a light's rectangle are whole 64 x 64
// pixel tiles, 8 to 12 for each of these at 480 x 270, the budget 63) takes all of 4, all 32 fill it.
static std::vector<LightInstance> SkipTorches() {
  std::vector<LightInstance> torches;
  for (int index = 0; index < 32; ++index) {
    torches.push_back({.colour = {3.f, 1.5f, 0.4f, 0.f},
                       .light = {-6.f + (0.4f * static_cast<float>(index)), -1.4f, 6.f + (3.f * static_cast<float>(index % 5)), 1.f}});
  }
  return torches;
}

// 11. The block skip and the FarFade skip (bend_sss_gpu.hlsli BEND_SSS_BLOCK_SKIP) on the module's Bend passes: this tree's
// (as embedded, checked) against 50ba8be34's (run.ps1's e2_cso) over design 9.2's matrix. The writes builds (this tree's
// with both skips and without them, the latter 50ba8be34's bytes without the sums, run.ps1 checks) on each frame: every
// pixel's writes to the bit, whatever order the waves ran in, with the block skip on every ray (BEND_SSS_TEST_SKIP_QUADS
// 0) and from BlockSkipQuads (the shipped rule); then every output (CompareRuns), varying or apart only where a pixel was
// written more than once (whichever write lands last: the sides' groups take different times, a pixel can be one side's
// in all 8 runs and the other's in all of theirs); the counter builds on each frame: no sample within the shadow window
// in a skipped block (false skips 0) with either, blocks skipped on the box and grass scenes, FarFade's lanes left out
// past 60% of the far plane, lanes with depth_scale <= 0 reached, more lanes with more torches; with BlockSkipQuads each
// pass's lanes all in Bend's loop or none, as the case says (a quad below and at each K: plain and Light Through Banners
// 64, Coloured Shadows 24, Softer 40, the light mode 128). CONTROLS (must fail, every ray skipping):
// margin -1e-3 (false skips on the boundary frames: the sun along a wall), margin -0.25 (the writes builds' sums differ at
// Contrast 1; INFO against ref_ at 4K), every block skipped (the occlusion apart; the sums differ). OBSERVATION
// (not a control): Rev 0's
// sign-blind block test on the sun-in-view and torches' frames can misjudge only samples within the window in lanes with
// depth_scale <= 0, counted: false skips unless there are none (those lanes sit within a pixel of the light's screen
// point; every sample of theirs lies past it, stored 1e10).
static void TestBlockSkip(const std::string& before_folder, SkipForm form) {
  const bool before = form != SkipForm::NO_SKIP_4K;
  const bool low_res = form == SkipForm::BEFORE_SMALL;
  const UINT width = low_res ? 480 : 3840;
  const UINT height = low_res ? 270 : 2160;
  std::printf("14. the block skip and the FarFade skip at %u x %u\n", width, height);
  MakeDevice();
  test_pixels = static_cast<size_t>(width) * height;
  // The GPU's form (SHOULD-1, 4K): against this tree's passes without the skips (ref_, R-620's round in), the same
  // `precise` positions and one writer a pixel (R-621), so the outputs vary only where the owned passes write a pixel
  // twice a frame; against 50ba8be34's (old_, newf_ beside it: the far plane casts there), which vary where its waves wrote a pixel twice (wall_'s
  // writes).
  const std::string against = before ? "against 50ba8be34's" : "against this tree's without the skips";
  const auto folder = std::filesystem::path(before_folder).parent_path() / "e2_cso";
  const auto embedded = [&](std::span<const uint8_t> code, const char* name) {
    const auto file = ReadFile((folder / name).string());
    return std::ranges::equal(code, file);
  };
  const bool embeds = embedded(__sss_bend, "new_sss_bend.cso") && embedded(__sss_bend_extended, "new_sss_bend_extended.cso")
                      && embedded(__sss_bend_extended_find, "new_sss_bend_extended_find.cso")
                      && embedded(__sss_bend_extended_auto, "new_sss_bend_extended_auto.cso")
                      && embedded(__sss_bend_extended_auto_find, "new_sss_bend_extended_auto_find.cso");
  std::printf("   the module's embedded Bend passes this tree's: %s\n", embeds ? "yes" : "NO (rebuild twattila-shaders)");
  CHECK(embeds);
  if (SOFT_READS_SUN) {
    soft_reach = LoadCso((folder / "sss_soft_reach.cso").string());
  }
  const BendPasses shipped_passes = LoadBendPasses(folder, "new_");
  const BendPasses fresh = before ? LoadBendPasses(folder, "newf_") : shipped_passes;
  const BendPasses unrounded = LoadBendPasses(folder, "newu_");
  const BendPasses old = LoadBendPasses(folder, before ? "old_" : "ref_");
  const BendPasses counted = LoadBendPasses(folder, "count_");
  const BendPasses counted_shipped = LoadBendPasses(folder, "countk_");
  const CounterBuffer counters = MakeCounterBuffer(static_cast<UINT>(16 + (WRITE_WORDS * 2 * test_pixels)));

  const std::vector<Box> box_scene = SkipBoxScene();
  std::vector<Box> far_scene = box_scene;
  far_scene.push_back({.low = {-3000.f, -2.f, 1500.f}, .high = {3000.f, 400.f, 1510.f}});  // past FarFade's 60%
  std::vector<Box> bush_scene = box_scene;
  bush_scene.push_back({.low = {2.f, -2.f, 7.f}, .high = {3.f, -1.f, 8.f}, .kind = Kind::FOLIAGE});
  std::vector<Box> grass_scene;  // blades about a render pixel wide at 7 m
  std::mt19937 random(5);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  for (int index = 0; index < 600; ++index) {
    const float x = -8.f + (16.f * unit(random));
    const float z = 5.f + (20.f * unit(random));
    grass_scene.push_back({.low = {x, -2.f, z}, .high = {x + 0.03f, -1.85f + (0.3f * unit(random)), z + 0.03f}});
  }
  const std::vector<Box> dense_scene = SkipDenseScene();
  const std::vector<LightInstance> torches = SkipTorches();
  const std::array<LightInstance, 1> near_torch = {{{.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {0.4f, -1.3f, 1.8f, 4.f}}}};
  const Camera camera = MakeCamera(width, height);
  const Vector low = {0.35f, -0.12f, 0.93f};  // a low sun behind: long shadows
  // The boundary: the sun along a wall's face (its travel in the plane x = -2.9): Bend's rays on it meet only the face, whose
  // depths, divided by their distance to the light's screen point, are the same (light rays are parallel there): offsets
  // +-1 within a few ulps (point-filtered: Edge Threshold 0).
  std::vector<Box> graze_scene = box_scene;
  graze_scene.push_back({.low = {-3.f, -2.f, 5.f}, .high = {-2.9f, 4.f, 40.f}});
  const Vector along_wall = {0.f, -0.5f, 0.8660254f};
  std::deque<Frame> frames;
  const auto frame = [&](Frame made) { return &frames.emplace_back(std::move(made)); };
  const Frame* box = frame(MakeFrame(width, height, box_scene, BOX_SUN));
  const Frame* box_front = frame(MakeFrame(width, height, box_scene, SKIP_SUN_IN_VIEW));
  const Frame* corner_front = frame(MakeFrame(width, height, box_scene, SunAt(camera, -0.95f, 0.95f, false)));
  const Frame* corner_behind = frame(MakeFrame(width, height, box_scene, SunAt(camera, 0.95f, -0.95f, true)));
  const Frame* low_sun = frame(MakeFrame(width, height, box_scene, low));
  const Frame* boundary = frame(MakeFrame(width, height, graze_scene, along_wall));
  const Frame* far_wall = frame(MakeFrame(width, height, far_scene, BOX_SUN));
  const Frame* bush = frame(MakeFrame(width, height, bush_scene, BOX_SUN));
  const Frame* grass = frame(MakeFrame(width, height, grass_scene, BOX_SUN));
  const Frame* grass_front = frame(MakeFrame(width, height, grass_scene, SKIP_SUN_IN_VIEW));
  const Frame* dense = frame(MakeFrame(width, height, dense_scene, BOX_SUN));
  const Foliage foliage = {.before = box->depth, .after = bush->depth};
  // Render scales 77, 67, 58, 50 and 33% (Length 240: 185, 161, 139, 120 and 79 samples); at 4K the add-on's own
  // shares (2561 x 1441: 66.7%, 1279 x 719: 33.3%).
  struct Scale {
    const char* name;
    UINT width;
    UINT height;
  };
  constexpr std::array<Scale, 5> SMALL_SCALES = {{{"77%", 370, 208}, {"67%", 322, 181}, {"58%", 278, 157}, {"50%", 240, 135}, {"33%", 158, 89}}};
  constexpr std::array<Scale, 5> GPU_SCALES = {{{"77%", 2957, 1663}, {"67%", 2561, 1441}, {"58%", 2227, 1253}, {"50%", 1920, 1080}, {"33%", 1279, 719}}};
  const std::array<Scale, 5>& SCALES = (low_res ? SMALL_SCALES : GPU_SCALES);
  std::vector<const Frame*> scaled;
  for (const auto& scale : SCALES) scaled.push_back(frame(ScaledFrame(width, height, scale.width, scale.height, box_scene, BOX_SUN)));
  const Frame* corner_58 = frame(ScaledFrame(width, height, SCALES[2].width, SCALES[2].height, box_scene, SunAt(camera, -0.95f, 0.95f, false)));

  const auto rows = [](auto change) {
    sss::Settings settings = Defaults();
    change(settings);
    return settings;
  };
  const auto length = [&](float samples) { return rows([&](sss::Settings& settings) { settings.samples = samples; }); };
  const auto softer = [&](float samples) {
    return rows([&](sss::Settings& settings) {
      settings.samples = samples;
      settings.sun_disk = 0.5f;
      settings.thin_light = 0.35f;
      settings.coloured = true;
    });
  };
  const auto torch_rows = [&](uint32_t wanted, float samples) {
    return rows([&](sss::Settings& settings) {
      settings.samples = samples;
      settings.lights = wanted;
    });
  };
  std::vector<SkipCase> cases;
  for (const float samples : {60.f, 120.f, 240.f, 480.f, 960.f, 1920.f}) {
    cases.push_back({.name = "box, Length " + std::to_string(static_cast<int>(samples)), .frame = box, .settings = length(samples),
                     .bend_loop = (samples < 480.f) ? BendLoop::ALL : BendLoop::NONE});
  }
  for (size_t index = 0; index < SCALES.size(); ++index) {
    cases.push_back({.name = std::string("box at ") + SCALES[index].name, .frame = scaled[index], .settings = length(240.f),
                     .render_width = SCALES[index].width, .render_height = SCALES[index].height});
  }
  cases.push_back({.name = "box at 77%, Length 480", .frame = scaled[0], .settings = length(480.f), .render_width = SCALES[0].width, .render_height = SCALES[0].height});
  cases.push_back({.name = "box at 58%, Length 1920", .frame = scaled[2], .settings = length(1920.f), .render_width = SCALES[2].width, .render_height = SCALES[2].height});
  cases.push_back({.name = "box at 33%, Length 960", .frame = scaled[4], .settings = length(960.f), .render_width = SCALES[4].width, .render_height = SCALES[4].height});
  cases.push_back({.name = "box, Hard 0, Fade 4", .frame = box, .settings = rows([](sss::Settings& s) { s.hard_samples = 0.f; s.fade_samples = 4.f; })});
  cases.push_back({.name = "box, Hard 32", .frame = box, .settings = rows([](sss::Settings& s) { s.hard_samples = 32.f; })});
  cases.push_back({.name = "box, Fade 64", .frame = box, .settings = rows([](sss::Settings& s) { s.fade_samples = 64.f; })});
  cases.push_back({.name = "box, Length 60, Fade 64 (56 left)", .frame = box, .settings = rows([](sss::Settings& s) { s.samples = 60.f; s.fade_samples = 64.f; })});
  cases.push_back({.name = "box, Length 63, Hard 0, Fade 0", .frame = box, .settings = rows([](sss::Settings& s) { s.samples = 63.f; s.hard_samples = 0.f; s.fade_samples = 0.f; })});
  cases.push_back({.name = "box, Ignore Edges + Precision Offset", .frame = box, .settings = rows([](sss::Settings& s) { s.ignore_edges = true; s.precision_offset = true; })});
  cases.push_back({.name = "box, Along the Ray + Mirror Edges", .frame = box, .settings = rows([](sss::Settings& s) { s.sample_along_ray = true; s.mirror_edges = true; })});
  cases.push_back({.name = "box, Contrast 1", .frame = box, .settings = rows([](sss::Settings& s) { s.contrast = 1.f; })});
  cases.push_back({.name = "box, Contrast 2", .frame = box, .settings = rows([](sss::Settings& s) { s.contrast = 2.f; })});
  cases.push_back({.name = "box, Softness 2", .frame = box, .settings = rows([](sss::Settings& s) { s.softness = 2.f; })});
  cases.push_back({.name = "bush, Light Through Foliage 0.5", .frame = bush, .settings = rows([](sss::Settings& s) { s.foliage_light = 0.5f; }), .foliage = &foliage});
  cases.push_back({.name = "box, Light Through Banners", .frame = box, .settings = rows([](sss::Settings& s) { s.thin_light = 0.35f; }), .thin = true});
  cases.push_back({.name = "box, Banners + Coloured + Softer", .frame = box, .settings = softer(240.f), .thin = true});
  cases.push_back({.name = "box, Softer, Length 480", .frame = box, .settings = rows([](sss::Settings& s) { s.samples = 480.f; s.sun_disk = 0.5f; })});
  cases.push_back({.name = "box at 58%, Banners + Coloured + Softer", .frame = scaled[2], .settings = softer(240.f), .render_width = SCALES[2].width, .render_height = SCALES[2].height, .thin = true});
  cases.push_back({.name = "box, Light Through Banners, Length 1920", .frame = box, .settings = rows([](sss::Settings& s) { s.samples = 1920.f; s.thin_light = 0.35f; }), .thin = true});
  cases.push_back({.name = "far wall", .frame = far_wall, .settings = length(240.f)});
  cases.push_back({.name = "far wall, Banners + Coloured + Softer", .frame = far_wall, .settings = softer(240.f), .thin = true});
  cases.push_back({.name = "sun in view", .frame = box_front, .settings = length(240.f)});
  cases.push_back({.name = "sun in view, Banners + Coloured + Softer", .frame = box_front, .settings = softer(240.f), .thin = true});
  cases.push_back({.name = "sun at the top-left corner, in front", .frame = corner_front, .settings = length(240.f)});
  cases.push_back({.name = "sun at the bottom-right corner, behind", .frame = corner_behind, .settings = length(240.f)});
  cases.push_back({.name = "sun at the top-left corner at 58%", .frame = corner_58, .settings = length(240.f), .render_width = SCALES[2].width, .render_height = SCALES[2].height});
  cases.push_back({.name = "grass", .frame = grass, .settings = length(240.f)});
  cases.push_back({.name = "grass, Softer", .frame = grass, .settings = rows([](sss::Settings& s) { s.sun_disk = 0.5f; })});
  cases.push_back({.name = "grass, sun in view", .frame = grass_front, .settings = length(240.f)});
  cases.push_back({.name = "dense pillars", .frame = dense, .settings = length(240.f)});
  cases.push_back({.name = "dense pillars, Length 1920", .frame = dense, .settings = length(1920.f)});
  cases.push_back({.name = "dense pillars, Softer", .frame = dense, .settings = rows([](sss::Settings& s) { s.sun_disk = 0.5f; })});
  cases.push_back({.name = "low sun", .frame = low_sun, .settings = length(240.f)});
  cases.push_back({.name = "low sun, Contrast 1", .frame = low_sun, .settings = rows([](sss::Settings& s) { s.contrast = 1.f; })});
  cases.push_back({.name = "boundary (the sun along a wall)", .frame = boundary, .settings = rows([](sss::Settings& s) { s.edge_threshold = 0.f; })});
  cases.push_back({.name = "boundary (the sun along a wall), Softer", .frame = boundary,
                   .settings = rows([](sss::Settings& s) { s.edge_threshold = 0.f; s.sun_disk = 0.5f; })});
  cases.push_back({.name = "boundary (the sun along a wall), Contrast 1, Edge Threshold 0.02", .frame = boundary,
                   .settings = rows([](sss::Settings& s) { s.contrast = 1.f; })});
  for (const uint32_t wanted : {1u, 4u, 32u}) {
    cases.push_back({.name = "torches " + std::to_string(wanted), .frame = box, .settings = torch_rows(wanted, 240.f), .lights = torches});
  }
  // A torch whose reach takes in the camera: its dispatches over the whole screen (the budget's most for one light).
  cases.push_back({.name = "a torch 1.8 m away", .frame = box, .settings = torch_rows(1, 240.f), .lights = near_torch});
  cases.push_back({.name = "torches 32, Length 1920", .frame = box, .settings = torch_rows(32, 1920.f), .lights = torches});
  cases.push_back({.name = "torches 32 at 58%", .frame = scaled[2], .settings = torch_rows(32, 240.f), .render_width = SCALES[2].width, .render_height = SCALES[2].height, .lights = torches});
  cases.push_back({.name = "torches 32, sun in view", .frame = box_front, .settings = torch_rows(32, 240.f), .lights = torches});
  // A quad below each BlockSkipQuads and at it (quads = (Length - 12 + 3) / 4 at 100%, Hard 4, Fade 8).
  for (const bool below : {true, false}) {
    const auto at = [&](float samples, int quads) {
      return ", Length " + std::to_string(static_cast<int>(samples)) + " (" + std::to_string(quads) + " quads: " + (below ? "Bend's loop)" : "the block skip)");
    };
    const BendLoop sun_loop = below ? BendLoop::ALL : BendLoop::NONE;
    const float plain = below ? 264.f : 268.f;
    cases.push_back({.name = "box" + at(plain, below ? 63 : 64), .frame = box, .settings = length(plain), .bend_loop = sun_loop});
    cases.push_back({.name = "box, Light Through Banners" + at(plain, below ? 63 : 64), .frame = box,
                     .settings = rows([&](sss::Settings& s) { s.samples = plain; s.thin_light = 0.35f; }), .thin = true, .bend_loop = sun_loop});
    const float coloured = below ? 104.f : 108.f;
    cases.push_back({.name = "box, Banners + Coloured" + at(coloured, below ? 23 : 24), .frame = box,
                     .settings = rows([&](sss::Settings& s) { s.samples = coloured; s.thin_light = 0.35f; s.coloured = true; }), .thin = true,
                     .bend_loop = sun_loop});
    const float soft = below ? 168.f : 172.f;
    cases.push_back({.name = "box, Softer" + at(soft, below ? 39 : 40), .frame = box,
                     .settings = rows([&](sss::Settings& s) { s.samples = soft; s.sun_disk = 0.5f; }), .bend_loop = sun_loop});
    const float lit = below ? 520.f : 524.f;
    cases.push_back({.name = "torches 32" + at(lit, below ? 127 : 128), .frame = box, .settings = torch_rows(32, lit), .lights = torches,
                     .bend_loop = below ? BendLoop::LIGHTS : BendLoop::NONE});
  }

  const BendPasses written = LoadBendPasses(folder, "wnew_");
  const BendPasses written_shipped = LoadBendPasses(folder, "wk_");
  const BendPasses written_before = LoadBendPasses(folder, "wref_");
  const BendPasses written_all = LoadBendPasses(folder, "wall_");
  // A frame marches the lights the frame before drew (LightFrames' first those of the case before): the sums after a
  // frame of the case (the light mode's: LightFrames' two, each with the sun's march).
  const auto writes = [&](const SkipCase& skip_case, const BendPasses& passes) {
    RunSkipCase(skip_case, passes);
    return TestWords(counters, [&] { RunSkipCase(skip_case, passes); });
  };
  SkipCounts total;
  SkipCounts total_shipped;
  size_t ties = 0;
  std::vector<uint64_t> torch_lanes;  // torches 1, 4 and 32's
  for (const auto& skip_case : cases) {
    const uint32_t frames = skip_case.lights.empty() ? 1u : 2u;
    if (writes_diagnosis) {
      // --writes-diagnosis (SHOULD-1's 4K writes miss): the no-skip build against a second run of itself (A/A) and the
      // skipping build against it, per word: the count, the hits (extended), the term's sum and its largest / least bits.
      if (skip_case.name != "low sun" && skip_case.name != "a torch 1.8 m away" && skip_case.name != "sun in view" && skip_case.name != "torches 32") continue;
      const std::vector<uint32_t> reference = writes(skip_case, written_before);
      const auto light = ReadBuffer<float>(sss::internal::runtime.objects.parameters.Get());
      const auto diagnose = [&](const char* what, const std::vector<uint32_t>& ours) {
        std::array<size_t, 2> pixels = {};
        size_t counts = 0;
        size_t hits = 0;
        size_t sums = 0;
        size_t extremes = 0;
        size_t multiple = 0;
        float most = 0.f;
        std::string examples;
        for (size_t slot = 0; slot < 2 * test_pixels; ++slot) {
          const size_t first = 16 + (WRITE_WORDS * slot);
          if (std::equal(ours.begin() + first, ours.begin() + first + WRITE_WORDS, reference.begin() + first)) continue;
          ++pixels[slot / test_pixels];
          const bool count = ours[first] != reference[first];
          counts += count ? 1 : 0;
          hits += (ours[first + 2] != reference[first + 2] || ours[first + 3] != reference[first + 3]) ? 1 : 0;
          sums += (ours[first + 1] != reference[first + 1]) ? 1 : 0;
          extremes += (ours[first + 4] != reference[first + 4] || ours[first + 5] != reference[first + 5]) ? 1 : 0;
          multiple += (reference[first] > frames) ? 1 : 0;
          if (!count) {
            for (const size_t word : {first + 4, first + 5}) {
              float a = 0.f;
              float b = 0.f;
              const uint32_t a_bits = (word == first + 5) ? ~ours[word] : ours[word];
              const uint32_t b_bits = (word == first + 5) ? ~reference[word] : reference[word];
              std::memcpy(&a, &a_bits, 4);
              std::memcpy(&b, &b_bits, 4);
              most = std::max(most, std::abs(a - b));
            }
          }
          if (examples.size() < 400) {
            const size_t pixel = slot % test_pixels;
            examples += std::format(" ({},{} pass {} n {}/{} max {:08X}/{:08X})", pixel % 3840, pixel / 3840, slot / test_pixels, ours[first], reference[first],
                                    ours[first + 4], reference[first + 4]);
          }
        }
        std::printf("   DIAG %s, %s: %zu pixels apart (sun march %zu, light mode %zu); words: count %zu, hits %zu, sum %zu, largest / least %zu; "
                    "written more than once a frame %zu; most term difference where the counts agree %.3g; light (%.0f, %.0f); first:%s\n",
                    skip_case.name.c_str(), what, pixels[0] + pixels[1], pixels[0], pixels[1], counts, hits, sums, extremes, multiple, most, light[0],
                    light[1], examples.c_str());
      };
      diagnose("A/A (no-skip build, a second run)", writes(skip_case, written_before));
      diagnose("A/A again (a third run)", writes(skip_case, written_before));
      diagnose("skipping build (wnew_)", writes(skip_case, written));
      diagnose("skipping build, BlockSkipQuads (wk_)", writes(skip_case, written_shipped));
      continue;
    }
    const std::vector<uint32_t> reference = writes(skip_case, written_before);
    const auto twice = CompareWrites(skip_case.name + ", writes " + against, writes(skip_case, written), reference, true, frames, before);
    const std::vector<uint32_t> shipped_words = writes(skip_case, written_shipped);
    CompareWrites(skip_case.name + ", writes (BlockSkipQuads) " + against, shipped_words, reference, true, frames, before);
    if (before && skip_case.lights.empty()) {
      ties += CompareRounded(skip_case.name, RunSkipCase(skip_case, shipped_passes).occlusion, RunSkipCase(skip_case, unrounded).occlusion, shipped_words);
    }
    CompareSkipCase(skip_case, fresh, old, against.c_str(), true, before ? WrittenTwice(writes(skip_case, written_all), frames) : twice);
    const SkipCounts counts = CountSkips(counters, [&] { RunSkipCase(skip_case, counted); });
    PrintCounts(skip_case.name, counts);
    CHECK(counts.false_skips == 0);
    if (skip_case.name == "box, Length 240" || skip_case.name == "grass") CHECK(counts.skipped > 0);
    if (skip_case.name.starts_with("far wall")) CHECK(counts.far_faded > 0);
    if (skip_case.name == "torches 1" || skip_case.name == "torches 4" || skip_case.name == "torches 32") torch_lanes.push_back(counts.lanes);
    total += counts;
    const SkipCounts shipped = CountSkips(counters, [&] { RunSkipCase(skip_case, counted_shipped); });
    PrintCounts(skip_case.name + " (BlockSkipQuads)", shipped);
    CHECK(shipped.false_skips == 0 && shipped.lanes == counts.lanes);
    switch (skip_case.bend_loop) {
      case BendLoop::ALL:     CHECK(shipped.bend_loop == shipped.lanes && shipped.skipped == 0); break;
      case BendLoop::NONE:    CHECK(shipped.bend_loop == 0 && shipped.skipped > 0); break;
      case BendLoop::LIGHTS:  CHECK(shipped.bend_loop > 0 && shipped.bend_loop < shipped.lanes && shipped.skipped > 0); break;
      case BendLoop::UNCHECKED:
        if (skip_case.lights.empty()) CHECK(shipped.bend_loop == 0 || shipped.bend_loop == shipped.lanes);
        break;
    }
    total_shipped += shipped;
  }
  if (writes_diagnosis) return;
  if (before) CHECK(ties > 0);
  PrintCounts("ALL", total);
  CHECK(total.false_skips == 0 && total.flipped > 0 && total.skipped > 0 && total.far_faded > 0);
  PrintCounts("ALL (BlockSkipQuads)", total_shipped);
  CHECK(total_shipped.false_skips == 0 && total_shipped.skipped > 0 && total_shipped.bend_loop > 0 && total_shipped.bend_loop < total_shipped.lanes);
  CHECK(torch_lanes.size() == 3 && torch_lanes[0] < torch_lanes[1] && torch_lanes[1] < torch_lanes[2]);

  // CONTROLS.
  const auto control_counts = [&](const BendPasses& passes, std::initializer_list<size_t> indexes) {
    SkipCounts sum;
    for (const size_t index : indexes) sum += CountSkips(counters, [&] { RunSkipCase(cases[index], passes); });
    return sum;
  };
  const auto find_case = [&](const char* name) {
    return static_cast<size_t>(std::ranges::find(cases, std::string(name), &SkipCase::name) - cases.begin());
  };
  // OBSERVATION, Rev 0's sign-blind test: lanes with depth_scale <= 0 reached (within a pixel of the light's screen point,
  // its rays past it); a false skip needs a sample of theirs within the window, counted in any block.
  const SkipCounts signed_counts = control_counts(LoadBendPasses(folder, "signed_"), {find_case("sun in view"), find_case("torches 32, sun in view")});
  PrintCounts("OBSERVATION (not a control) Rev 0's sign-blind test, sun in view + 32 torches", signed_counts);
  CHECK(signed_counts.flipped > 0);
  CHECK(signed_counts.false_skips > 0 || signed_counts.flipped_inside == 0);
  const BendPasses margin3 = LoadBendPasses(folder, "margin3_");
  const SkipCounts margin_counts = control_counts(margin3, {find_case("boundary (the sun along a wall)")});
  const SkipCounts margin_find_counts = control_counts(margin3, {find_case("boundary (the sun along a wall), Softer")});
  PrintCounts("CONTROL margin -1e-3, boundary", margin_counts);
  PrintCounts("CONTROL margin -1e-3, boundary, Softer", margin_find_counts);
  CHECK(margin_counts.false_skips > 0 && margin_find_counts.false_skips > 0);
  const SkipCase& margin_case = cases[find_case("low sun, Contrast 1")];
  // ONE RULE (ATN 12-04): the 4K form against ref_ does not judge the terms' words; margin -0.25 differs in them alone: INFO.
  CompareWrites(margin_case.name + (before ? ", writes CONTROL margin -0.25 " : ", writes INFO margin -0.25 (its terms' words GPU-invisible) ") + against,
                writes(margin_case, LoadBendPasses(folder, "wmargin25_")), writes(margin_case, written_before),
                before ? std::optional<bool>(false) : std::nullopt, 1, before);
  CompareSkipCase(cases[find_case("box, Length 240")], LoadBendPasses(folder, "skipall_"), old, ("CONTROL every block skipped " + against).c_str(), false);
  const SkipCase& skip_all_case = cases[find_case("box, Banners + Coloured + Softer")];
  CompareWrites(skip_all_case.name + ", writes CONTROL every block skipped " + against, writes(skip_all_case, LoadBendPasses(folder, "wskipall_")),
                writes(skip_all_case, written_before), false);
  // The module's own passes back.
  sss::internal::runtime.objects = {};
}

static void TestShogun2(const std::string& before_folder) {
  std::printf("8. Shogun 2's sss00-02 at the rows' defaults\n");
  MakeDevice();
  const Frame frame = MakeFrame(480, 270, BOX_SCENE, BOX_SUN);
  const ShogunInputs inputs = MakeShogunInputs(frame, false);
  const Texture output = MakeTexture(frame.camera.width, frame.camera.height, DXGI_FORMAT_R8_UNORM, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> output_uav;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(output.texture.Get(), nullptr, output_uav.GetAddressOf())));
  const auto defaults = ShogunInjection({});
  test_pixels = static_cast<size_t>(frame.camera.width) * frame.camera.height;
  const CounterBuffer counters = MakeCounterBuffer(static_cast<UINT>(16 + (WRITE_WORDS * 2 * test_pixels)));
  struct Pass {
    const char* name;
    bool cascades;
    bool bend;
    size_t control_row;
    const char* writes = nullptr;  // Bend's: case 14's writes build with every writer's write
  };
  constexpr std::array<Pass, 3> PASSES = {{
      {.name = "sss00_0x34ECD06E", .cascades = true, .bend = true, .control_row = offsetof(shogun2::ShaderInjectData, sss_contrast), .writes = "wall_s2_sss00.cso"},
      {.name = "sss01_0x1B529672", .cascades = false, .bend = true, .control_row = offsetof(shogun2::ShaderInjectData, sss_contrast), .writes = "wall_s2_sss01.cso"},
      {.name = "sss02_0x78E88E1D", .cascades = true, .bend = false, .control_row = offsetof(shogun2::ShaderInjectData, shadow_map_stability)},
  }};
  // This tree's with every writer's write (R-621's all_: fc24dbce's racy writes alike).
  const std::filesystem::path after_folder = std::filesystem::path(before_folder).parent_path() / "r621_cso";
  for (const auto& pass : PASSES) {
    const auto before = LoadCso(before_folder + "\\" + pass.name + ".cso");
    const auto after = LoadCso((after_folder / ("all_" + std::string(pass.name) + ".cso")).string());
    const auto control = ShogunInjection({{pass.control_row, 2.f}});
    std::vector<std::vector<uint8_t>> ours;
    std::vector<std::vector<uint8_t>> theirs;
    std::vector<std::vector<uint8_t>> controls;
    const auto run_sides = [&] {
      for (int round = 0; round < RACY_RUNS; ++round) {
        ours.push_back(RunShogunPass(frame, inputs, output, output_uav.Get(), after.Get(), pass.cascades, pass.bend, defaults.Get()));
        theirs.push_back(RunShogunPass(frame, inputs, output, output_uav.Get(), before.Get(), pass.cascades, pass.bend, defaults.Get()));
        controls.push_back(RunShogunPass(frame, inputs, output, output_uav.Get(), after.Get(), pass.cascades, pass.bend, control.Get()));
      }
    };
    run_sides();
    // A pixel written once must never vary (below).
    const auto varying = CompareRacyRuns((std::string(pass.name) + " at the rows' defaults against fc24dbce's").c_str(), ours, theirs, run_sides);
    std::vector<uint8_t> twice(test_pixels);
    if (pass.writes != nullptr) {
      const auto writes = LoadCso((std::filesystem::path(before_folder).parent_path() / "e2_cso" / pass.writes).string());
      twice = WrittenTwice(TestWords(counters, [&] {
        context->CSSetUnorderedAccessViews(7, 1, counters.uav.GetAddressOf(), nullptr);
        RunShogunPass(frame, inputs, output, output_uav.Get(), writes.Get(), pass.cascades, pass.bend, defaults.Get());
      }));
    }
    size_t once = 0;
    for (size_t pixel = 0; pixel < test_pixels; ++pixel) once += (varying[pixel] != 0 && twice[pixel] == 0) ? 1 : 0;
    std::printf("   %s: %td pixels written more than once, %zu varying ones written once\n", pass.name, std::ranges::count(twice, 1), once);
    CHECK(once == 0);
    CompareRuns((std::string("CONTROL ") + pass.name + " with " + (pass.bend ? "Bend's contrast" : "shadow map stability") + " at 2").c_str(),
                controls, theirs, false);
  }
}

// 11 on Shogun 2's sun shadow passes (sss.hlsli, SAMPLE_COUNT 3840): sss00 / sss01, Light Through Foliage's sss_foliage(_cascades)
// (the depth's foliage pixels negative; light casters: blocks of 32 at 3840) and Softer Away from the Caster's
// sss_distance(_cascades) (with the banner, its filter and the split texture's penumbra), 120, 240, 480 and 3840 samples,
// this tree's against 50ba8be34's to the bit: the writes builds' sums (the block skip on every ray and from
// BlockSkipQuads), then the mask, the filter and the split texture (varying or apart only where written twice); the
// counter builds: no false skip, with BlockSkipQuads every lane in Bend's loop below it and none from it.
static void TestBlockSkipShogun2(const std::string& before_folder, SkipForm form) {
  const bool before = form != SkipForm::NO_SKIP_4K;
  const bool low_res = form == SkipForm::BEFORE_SMALL;
  const UINT width = low_res ? 480 : 3840;
  const UINT height = low_res ? 270 : 2160;
  std::printf("14. the block skip on Shogun 2's passes at %u x %u\n", width, height);
  MakeDevice();
  test_pixels = static_cast<size_t>(width) * height;
  // As TestBlockSkip: against this tree's without the skips (ref_), or against 50ba8be34's.
  const std::string against = before ? "against 50ba8be34's" : "against this tree's without the skips";
  const auto folder = std::filesystem::path(before_folder).parent_path() / "e2_cso";
  std::vector<Box> boxes = SkipBoxScene();
  boxes.push_back({.low = {2.f, -2.f, 7.f}, .high = {3.f, -1.f, 8.f}, .kind = Kind::FOLIAGE});
  const Frame frame = MakeFrame(width, height, boxes, BOX_SUN);
  const ShogunInputs inputs = MakeShogunInputs(frame, false);
  const UINT w = frame.camera.width;
  const UINT h = frame.camera.height;
  // Light Through Foliage's depth: the foliage's pixels negative.
  Frame foliage = frame;
  std::vector<float> depth = frame.picture.depth;
  for (size_t pixel = 0; pixel < depth.size(); ++pixel) {
    const int hit = frame.picture.hit[pixel];
    if (hit >= 0 && boxes[hit].kind == Kind::FOLIAGE) depth[pixel] = -depth[pixel];
  }
  foliage.depth = MakeTexture(w, h, DXGI_FORMAT_R32_FLOAT, depth.data(), w * 4);
  const Texture output = MakeTexture(w, h, DXGI_FORMAT_R8_UNORM, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS);
  const Texture tint = MakeTexture(w, h, DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS);
  const Texture split = MakeTexture(w, h, DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> output_uav;
  ComPtr<ID3D11UnorderedAccessView> tint_uav;
  ComPtr<ID3D11UnorderedAccessView> split_uav;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(output.texture.Get(), nullptr, output_uav.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(tint.texture.Get(), nullptr, tint_uav.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(split.texture.Get(), nullptr, split_uav.GetAddressOf())));
  const CounterBuffer counters = MakeCounterBuffer(static_cast<UINT>(16 + (WRITE_WORDS * 2 * test_pixels)));
  struct Pass {
    const char* name;
    bool cascades;
    bool foliage;
    bool distance;
  };
  constexpr std::array<Pass, 6> PASSES = {{{"s2_sss00", true, false, false},
                                           {"s2_sss01", false, false, false},
                                           {"s2_sss_foliage", false, true, false},
                                           {"s2_sss_foliage_cascades", true, true, false},
                                           {"s2_sss_distance", false, true, true},
                                           {"s2_sss_distance_cascades", true, true, true}}};
  using Data = shogun2::ShaderInjectData;
  SkipCounts total;
  SkipCounts total_shipped;
  for (const auto& pass : PASSES) {
    const auto old = LoadCso((folder / (std::string(before ? "old_" : "ref_") + pass.name + ".cso")).string());
    const auto fresh = LoadCso((folder / (std::string(before ? "newf_" : "new_") + pass.name + ".cso")).string());
    const auto counted = LoadCso((folder / (std::string("count_") + pass.name + ".cso")).string());
    const auto counted_shipped = LoadCso((folder / (std::string("countk_") + pass.name + ".cso")).string());
    const auto written = LoadCso((folder / (std::string("wnew_") + pass.name + ".cso")).string());
    const auto written_shipped = LoadCso((folder / (std::string("wk_") + pass.name + ".cso")).string());
    const auto written_before = LoadCso((folder / (std::string("wref_") + pass.name + ".cso")).string());
    const auto written_all = LoadCso((folder / (std::string("wall_") + pass.name + ".cso")).string());
    const Frame& input = pass.foliage ? foliage : frame;
    const ShogunExtras extras = pass.distance ? ShogunExtras{.thin = frame.thin.srv.Get(), .colour = frame.colour.srv.Get(), .tint = tint_uav.Get(), .split = split_uav.Get()}
                                              : ShogunExtras{};
    // 3840 samples (Shogun 2's row at 5), 120 with Hard 4, Fade 4 and Contrast 2, 240 and 480 (rows 1 and 2; Hard 8, Fade
    // 16): their quads 954, 28, 54 and 114, the block skip's from 64 (sss_distance's, banners and their filter bound:
    // FindThin's 24).
    for (const int row : {0, 1, 2, 3}) {
      std::vector<std::pair<size_t, float>> rows;
      if (row == 1) {
        rows = {{offsetof(Data, sss_hard_samples), 4.f}, {offsetof(Data, sss_fade_samples), 4.f}, {offsetof(Data, sss_contrast), 2.f}};
      } else {
        rows = {{offsetof(Data, sss_samples), (row == 0) ? 5.f : static_cast<float>(row - 1)}};
      }
      constexpr std::array<uint32_t, 4> QUADS = {954, 28, 54, 114};
      if (pass.foliage) rows.emplace_back(offsetof(Data, sss_foliage_light), 0.5f);
      if (pass.distance) {
        rows.emplace_back(offsetof(Data, sss_banner_light), 0.35f);
        rows.emplace_back(offsetof(Data, sss_distance_softness), 2.f);
      }
      const auto settings = ShogunInjection(rows);
      const auto run = [&](ID3D11ComputeShader* shader, std::vector<uint32_t>* filter, std::vector<uint32_t>* penumbra) {
        constexpr std::array<UINT, 4> CLEAR = {};
        context->ClearUnorderedAccessViewUint(tint_uav.Get(), CLEAR.data());
        context->ClearUnorderedAccessViewUint(split_uav.Get(), CLEAR.data());
        auto mask = RunShogunPass(input, inputs, output, output_uav.Get(), shader, pass.cascades, true, settings.Get(), extras);
        if (pass.distance) {
          *filter = ReadTexture<uint32_t>(tint.texture.Get());
          *penumbra = ReadTexture<uint32_t>(split.texture.Get());
        }
        return mask;
      };
      std::array<std::vector<std::vector<uint8_t>>, 2> masks;
      std::array<std::vector<std::vector<uint32_t>>, 2> filters;
      std::array<std::vector<std::vector<uint32_t>>, 2> penumbras;
      for (int round = 0; round < RUNS * 2; ++round) {
        const int side = round % 2;
        std::vector<uint32_t> filter;
        std::vector<uint32_t> penumbra;
        masks[side].push_back(run((side == 0) ? fresh.Get() : old.Get(), &filter, &penumbra));
        filters[side].push_back(std::move(filter));
        penumbras[side].push_back(std::move(penumbra));
      }
      constexpr std::array<const char*, 4> ROW_NAMES = {", 3840 samples", ", 120 samples, Hard 4, Fade 4, Contrast 2", ", 240 samples", ", 480 samples"};
      const std::string name = std::string(pass.name) + ROW_NAMES[row];
      std::vector<uint32_t> ignored;
      // RunShogunPass ends with ClearState: the test buffer bound again first.
      const auto bound = [&](ID3D11ComputeShader* shader) {
        return [&, shader] {
          context->CSSetUnorderedAccessViews(7, 1, counters.uav.GetAddressOf(), nullptr);
          run(shader, &ignored, &ignored);
        };
      };
      const std::vector<uint32_t> reference = TestWords(counters, bound(written_before.Get()));
      const auto owned_twice = CompareWrites(name + ", writes " + against, TestWords(counters, bound(written.Get())), reference, true, 1, before);
      CompareWrites(name + ", writes (BlockSkipQuads) " + against, TestWords(counters, bound(written_shipped.Get())), reference, true, 1, before);
      const auto twice = before ? WrittenTwice(TestWords(counters, bound(written_all.Get()))) : owned_twice;
      CompareRuns((name + ", mask " + against).c_str(), masks[0], masks[1], true, uint8_t{127}, 100, twice);
      if (pass.distance) {
        CompareRuns((name + ", filter " + against).c_str(), filters[0], filters[1], true, 0u, 10, twice);
        CompareRuns((name + ", split texture (penumbra) " + against).c_str(), penumbras[0], penumbras[1], true, 0u, 10, twice);
      }
      const SkipCounts counts = CountSkips(counters, bound(counted.Get()));
      PrintCounts(name, counts);
      CHECK(counts.false_skips == 0 && counts.lanes > 0);
      total += counts;
      const SkipCounts shipped = CountSkips(counters, bound(counted_shipped.Get()));
      PrintCounts(name + " (BlockSkipQuads)", shipped);
      const bool bend_loop = QUADS[row] < (pass.distance ? 24u : 64u);
      CHECK(shipped.false_skips == 0 && shipped.lanes == counts.lanes && shipped.bend_loop == (bend_loop ? shipped.lanes : 0));
      total_shipped += shipped;
    }
  }
  PrintCounts("Shogun 2 ALL", total);
  CHECK(total.false_skips == 0 && total.skipped > 0);
  PrintCounts("Shogun 2 ALL (BlockSkipQuads)", total_shipped);
  CHECK(total_shipped.false_skips == 0 && total_shipped.skipped > 0 && total_shipped.bend_loop > 0);
}

// Case 15's outputs at Full, each RACY_RUNS times: FullOutputs' order; `texel` its texels' bytes (0: a buffer, the same
// bytes in every run); `pcss` Softer Away from the Caster's soft pass writes it: in its PCSS form (SOFT_READS_SUN) it must
// differ from 50ba8be34's, whose header runs the form before (tw_sss_pcss judges the PCSS form against its truth).
struct FullOutput {
  const char* name;
  size_t texel;
  bool pcss = false;
};
static constexpr std::array<FullOutput, 9> FULL_OUTPUTS = {{
    {"rows off: the occlusion", 1},
    {"rows off: sss_setup's parameters", 0},
    {"rows off: sss_setup's arguments", 0},
    {"Softness 2 px: the softened occlusion", 1},
    {"banner, Light Through Banners + Coloured Shadows + Softer: the softened occlusion", 1, true},
    {"banner: the occlusion", 1},
    {"banner: the penumbra", 2},
    {"banner: the filter", 4},
    {"Torch and Fire Shadows 4 beside the box: the lit bits", 4},
}};

// Case 15's Full frames, in this build and in run.ps1's on 50ba8be34's header (SSS_ROW_BEFORE, --resolution-dump): the box
// scene with the rows off and Softness 2 px, case 3's banner with Light Through Banners, Coloured Shadows and Softer Away
// from the Caster, a torch beside the box; output i's run r at i x RACY_RUNS + r, its bytes. Both builds embed this
// tree's shaders: Bend every writer's in both (R-621's all_; the owned writes and 50ba8be34's racy ones are not alike).
static std::vector<std::vector<uint8_t>> FullOutputs(const std::string& before_folder) {
  MakeDevice();
  auto& objects = sss::internal::runtime.objects;
  REQUIRE(sss::internal::Prepare(device.Get(), 480, 270));
  UseEveryWriter(before_folder);
  sss::internal::runtime.albedo_power = 2.f;
  const Frame box = MakeFrame(480, 270, BOX_SCENE, BOX_SUN);
  const std::array<Box, 1> banner_scene = {{{.low = {-1.f, -0.6f, 12.f}, .high = {1.f, 1.4f, 12.05f}, .kind = Kind::THIN, .albedo = {0.8f, 0.1f, 0.1f}}}};
  const Frame banner = MakeFrame(480, 270, banner_scene, {0.2f, -0.6f, -0.77f});
  sss::Settings softness = Defaults();
  softness.softness = 2.f;
  sss::Settings extended = Defaults();
  extended.thin_light = 0.35f;
  extended.coloured = true;
  extended.sun_disk = 2.f;
  const LightInstance torch = {.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {2.f, -1.2f, 10.f, 6.f}};
  const auto bytes = [](const auto& texels) {
    std::vector<uint8_t> copied(texels.size() * sizeof(texels[0]));
    std::memcpy(copied.data(), texels.data(), copied.size());
    return copied;
  };
  std::vector<std::vector<uint8_t>> outputs(FULL_OUTPUTS.size() * RACY_RUNS);
  for (int run = 0; run < RACY_RUNS; ++run) {
    size_t output = 0;
    const auto keep = [&](std::vector<uint8_t> kept) { outputs[(output++ * RACY_RUNS) + run] = std::move(kept); };
    keep(ReadView<uint8_t>(RunFrame(box, Defaults())));
    keep(ReadBuffer<uint8_t>(objects.parameters.Get()));
    keep(ReadBuffer<uint8_t>(objects.arguments.Get()));
    keep(ReadView<uint8_t>(RunFrame(box, softness)));
    keep(ReadView<uint8_t>(RunFrame(banner, extended, true)));
    keep(ReadView<uint8_t>(objects.occlusion_srv.Get()));
    keep(bytes(ReadView<uint16_t>(objects.penumbra.srv.Get())));
    keep(bytes(ReadView<uint32_t>(objects.tint.srv.Get())));
    REQUIRE(LightFrames(box, std::span(&torch, 1), 4));
    keep(bytes(ReadView<uint32_t>(objects.lights.mask_uav.Get())));
    REQUIRE(output == FULL_OUTPUTS.size());
  }
  return outputs;
}

#ifndef SSS_ROW_BEFORE
// Pictures (each `width` x `height`, what the sun draws read: 255 in the shadow) side by side as a PGM, the sun's light white.
static void WriteStrip(const std::filesystem::path& path, UINT width, UINT height, std::span<const std::vector<uint8_t>> pictures) {
  std::ofstream file(path, std::ios::binary);
  file << "P5\n" << (width * pictures.size()) << ' ' << height << "\n255\n";
  for (UINT y = 0; y < height; ++y) {
    for (const auto& picture : pictures) {
      for (UINT x = 0; x < width; ++x) file.put(static_cast<char>(255 - picture[(y * width) + x]));
    }
  }
  REQUIRE(file.good());
}

// 15. Resolution (Experimental): at Full the module's outputs (FullOutputs) as 50ba8be34's (the atn-mods tip before the row:
//     run.ps1's build of these tests on its header dumped them; Softer's in its PCSS form other); 3/4, 1/2 and 1/4 against Full: the march's size the
//     render's share rounded up and its samples that share, ground pixels wrong against the reference (under Full's
//     + 25%), the banner's filter (no red, green over 0.5) and its occlusion (Full's within 25%), the penumbra in render
//     pixels (Full's within 30%: median), the torches' bits Full's (their march stays there), Debug View 2's dispatch list
//     Full's, Full (sss::Update) letting the low textures go. CONTROLS (must differ): 1/2's occlusion and its dispatch
//     list without Debug View against Full's. The pictures side by side (Full, 3/4, 1/2, 1/4) into the test's build
//     folder: resolution_box.pgm, _banner.pgm, _pole.pgm.
static void TestResolution(const std::string& before_folder) {
  std::printf("15. Resolution\n");
  const auto dumped = ReadFile(before_folder + "\\resolution_full.bin");
  REQUIRE(!dumped.empty());
  std::vector<std::vector<uint8_t>> theirs;
  for (size_t at = 0; at < dumped.size();) {
    uint64_t size = 0;
    REQUIRE(at + sizeof(size) <= dumped.size());
    std::memcpy(&size, dumped.data() + at, sizeof(size));
    at += sizeof(size);
    REQUIRE(at + size <= dumped.size());
    theirs.emplace_back(dumped.begin() + static_cast<ptrdiff_t>(at), dumped.begin() + static_cast<ptrdiff_t>(at + size));
    at += size;
  }
  const auto ours = FullOutputs(before_folder);
  REQUIRE(theirs.size() == ours.size());
  // Output `index` on both sides as `T` texels, compared as case 1 (`half`: CompareRuns'), up to one in 250 pixels varying
  // (the same code on both sides; Softer's penumbra on the banner varies in about one in 500).
  // While a pixel is apart this side alone runs again (theirs are the other build's, dumped).
  const auto compare = [&]<typename T>(size_t index, T half) {
    std::array<std::vector<std::vector<T>>, 2> sides;
    const auto add_runs = [&](const std::vector<std::vector<uint8_t>>& outputs, std::vector<std::vector<T>>* side) {
      for (int run = 0; run < RACY_RUNS; ++run) {
        const auto& kept = outputs[(index * RACY_RUNS) + run];
        auto& texels = side->emplace_back(kept.size() / sizeof(T));
        std::memcpy(texels.data(), kept.data(), kept.size());
      }
    };
    add_runs(ours, &sides[0]);
    add_runs(theirs, &sides[1]);
    if (SOFT_READS_SUN && FULL_OUTPUTS[index].pcss) {
      CompareRuns(FULL_OUTPUTS[index].name, sides[0], sides[1], false, half);
    } else {
      CompareRacyRuns(FULL_OUTPUTS[index].name, sides[0], sides[1], [&] { add_runs(FullOutputs(before_folder), &sides[0]); }, half, 100, 1.0 / 250);
    }
  };
  std::printf("   Full against 50ba8be34's:\n");
  for (size_t index = 0; index < FULL_OUTPUTS.size(); ++index) {
    if (FULL_OUTPUTS[index].texel == 0) {
      bool same = true;
      for (int run = 0; run < RACY_RUNS; ++run) same = same && ours[(index * RACY_RUNS) + run] == theirs[(index * RACY_RUNS) + run];
      std::printf("   %s: %s\n", FULL_OUTPUTS[index].name, same ? "the same bytes in every run" : "APART");
      CHECK(same);
    } else if (FULL_OUTPUTS[index].texel == 1) {
      compare(index, uint8_t{127});
    } else if (FULL_OUTPUTS[index].texel == 2) {
      compare(index, uint16_t{0});
    } else {
      compare(index, uint32_t{0});
    }
  }

  constexpr std::array<float, 4> RESOLUTIONS = {1.f, 0.75f, 0.5f, 0.25f};
  constexpr std::array<const char*, 4> LABELS = {"Full", "3/4", "1/2", "1/4"};
  const auto folder = std::filesystem::path(before_folder).parent_path();
  MakeDevice();
  auto& objects = sss::internal::runtime.objects;
  sss::internal::runtime.albedo_power = 2.f;
  const auto at = [](sss::Settings settings, float resolution) {
    settings.resolution = resolution;
    return settings;
  };
  // The box, rows off.
  const Frame box = MakeFrame(480, 270, BOX_SCENE, BOX_SUN);
  std::array<std::vector<uint8_t>, 4> plain;
  std::array<int, 4> wrong = {};
  const Vector to_box_sun = {-box.sun[0], -box.sun[1], -box.sun[2]};
  for (size_t index = 0; index < RESOLUTIONS.size(); ++index) {
    plain[index] = ReadView<uint8_t>(RunFrame(box, at(Defaults(), RESOLUTIONS[index])));
    // Ground pixels wrong against the reference: over half where it is lit, under half where it is shadowed.
    for (size_t pixel = 0; pixel < plain[index].size(); ++pixel) {
      if (box.picture.hit[pixel] != -1) continue;
      float distance = 0.f;
      const bool shadowed = Occluder(BOX_SCENE, box.picture.position[pixel], to_box_sun, 1e30f, &distance) >= 0;
      wrong[index] += (shadowed != (plain[index][pixel] > 127)) ? 1 : 0;
    }
    const auto width = static_cast<UINT>(std::ceil(480.f * RESOLUTIONS[index]));
    const auto height = static_cast<UINT>(std::ceil(270.f * RESOLUTIONS[index]));
    const float samples = std::max(std::round(Defaults().samples * RESOLUTIONS[index]), Defaults().hard_samples + 4.f);
    int apart = 0;
    for (size_t pixel = 0; pixel < plain[index].size(); ++pixel) apart += (std::abs(plain[index][pixel] - plain[0][pixel]) > 64) ? 1 : 0;
    std::printf("   the box, rows off, %s: march %u x %u, %.0f samples; %d ground pixels wrong against the reference, %d apart from Full\n",
                LABELS[index], (index == 0) ? 480u : objects.low.width, (index == 0) ? 270u : objects.low.height,
                (index == 0) ? objects.uploaded.samples : objects.uploaded_low.samples, wrong[index], apart);
    if (index == 0) {
      CHECK(!objects.low.depth.uav);
    } else {
      CHECK(objects.low.width == width && objects.low.height == height && objects.uploaded_low.width == static_cast<float>(width)
            && objects.uploaded_low.render_height == static_cast<float>(height) && objects.uploaded_low.samples == samples);
      CHECK(wrong[index] < wrong[0] * 5 / 4);
    }
    if (index == 2) CHECK(apart > 20);  // CONTROL
  }
  WriteStrip(folder / "resolution_box.pgm", 480, 270, plain);

  // Case 3's banner: Light Through Banners + Coloured Shadows.
  const std::array<Box, 1> banner_scene = {{{.low = {-1.f, -0.6f, 12.f}, .high = {1.f, 1.4f, 12.05f}, .kind = Kind::THIN, .albedo = {0.8f, 0.1f, 0.1f}}}};
  const Frame banner = MakeFrame(480, 270, banner_scene, {0.2f, -0.6f, -0.77f});
  std::vector<uint8_t> banner_shadow(480 * 270, 0);
  const Vector to_sun = {-banner.sun[0], -banner.sun[1], -banner.sun[2]};
  for (size_t pixel = 0; pixel < banner_shadow.size(); ++pixel) {
    float distance = 0.f;
    banner_shadow[pixel] = (banner.picture.hit[pixel] == -1 && Occluder(banner_scene, banner.picture.position[pixel], to_sun, 1e30f, &distance) >= 0) ? 1 : 0;
  }
  sss::Settings coloured = Defaults();
  coloured.thin_light = 0.35f;
  coloured.coloured = true;
  std::array<std::vector<uint8_t>, 4> banners;
  double full_occlusion = 0.0;
  for (size_t index = 0; index < RESOLUTIONS.size(); ++index) {
    banners[index] = ReadView<uint8_t>(RunFrame(banner, at(coloured, RESOLUTIONS[index]), true));
    const auto tint = ReadView<uint32_t>(objects.tint.srv.Get());
    double occlusion = 0.0;
    double green = 0.0;
    uint32_t red = 0;
    int shadowed = 0;
    for (size_t pixel = 0; pixel < tint.size(); ++pixel) {
      red = std::max(red, tint[pixel] & 0xFFu);
      if (banner_shadow[pixel] == 0) continue;
      occlusion += banners[index][pixel] / 255.0;
      green += ((tint[pixel] >> 8) & 0xFFu) / 255.0;
      ++shadowed;
    }
    REQUIRE(shadowed > 100);
    occlusion /= shadowed;
    green /= shadowed;
    if (index == 0) full_occlusion = occlusion;
    std::printf("   the banner, %s: occlusion %.3f in its shadow (Full's x %.3f), filter green %.3f there, red at most %.3f\n", LABELS[index], occlusion,
                occlusion / full_occlusion, green, red / 255.0);
    CHECK(red < 26 && green > 0.5 && std::fabs((occlusion / full_occlusion) - 1.0) < 0.25);
  }
  WriteStrip(folder / "resolution_banner.pgm", 480, 270, banners);

  // Case 4's pole: Softer Away from the Caster.
  const std::array<Box, 1> pole_scene = {{{.low = {-0.1f, -2.f, 14.9f}, .high = {0.1f, 2.f, 15.1f}}}};
  const Frame pole = MakeFrame(960, 540, pole_scene, {0.8f, -0.6f, 0.f});
  sss::Settings softer = Defaults();
  softer.sun_disk = 2.f;
  std::array<std::vector<uint8_t>, 4> soft;
  std::vector<uint16_t> full_penumbra;
  for (size_t index = 0; index < RESOLUTIONS.size(); ++index) {
    soft[index] = ReadView<uint8_t>(RunFrame(pole, at(softer, RESOLUTIONS[index])));
    const auto penumbra = ReadView<uint16_t>(objects.penumbra.srv.Get());
    if (index == 0) {
      full_penumbra = penumbra;
      continue;
    }
    std::vector<float> ratios;
    for (size_t pixel = 0; pixel < penumbra.size(); ++pixel) {
      const float full_radius = HalfToFloat(full_penumbra[pixel]);
      const float radius = HalfToFloat(penumbra[pixel]);
      if (full_radius > 0.f && radius > 0.f) ratios.push_back(radius / full_radius);
    }
    REQUIRE(ratios.size() > 50);
    std::ranges::nth_element(ratios, ratios.begin() + static_cast<ptrdiff_t>(ratios.size() / 2));
    const float median = ratios[ratios.size() / 2];
    std::printf("   the pole, Softer 2, %s: penumbra over Full's median %.3f (%zu pixels)\n", LABELS[index], median, ratios.size());
    CHECK(median > 0.7f && median < 1.3f);
  }
  WriteStrip(folder / "resolution_pole.pgm", 960, 540, soft);

  // A torch beside the box at 1/2: its march at Full.
  const LightInstance torch = {.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {2.f, -1.2f, 10.f, 6.f}};
  std::array<std::vector<uint32_t>, 2> masks;
  for (size_t index = 0; index < 2; ++index) {
    REQUIRE(LightFrames(box, std::span(&torch, 1), 4, 0.f, 0, at(Defaults(), RESOLUTIONS[index * 2])));
    masks[index] = ReadView<uint32_t>(objects.lights.mask_uav.Get());
  }
  size_t lights_apart = 0;
  for (size_t pixel = 0; pixel < masks[0].size(); ++pixel) lights_apart += (masks[0][pixel] != masks[1][pixel]) ? 1 : 0;
  std::printf("   Torch and Fire Shadows 4 at 1/2: %zu of %zu pixels' bits apart from Full's\n", lights_apart, masks[0].size());
  CHECK(lights_apart * 500 < masks[0].size());

  // Debug View 2 (its Screen Edge reads the light's point in render pixels) at 1/2: the dispatch list Full's.
  sss::Settings debug = Defaults();
  debug.debug_view = 2;
  RunFrame(box, debug);
  const auto full_parameters = ReadBuffer<uint8_t>(objects.parameters.Get());
  RunFrame(box, at(debug, 0.5f));
  const auto debug_parameters = ReadBuffer<uint8_t>(objects.parameters.Get());
  RunFrame(box, at(Defaults(), 0.5f));
  const auto low_parameters = ReadBuffer<uint8_t>(objects.parameters.Get());
  std::printf("   Debug View 2 at 1/2: the dispatch list %s Full's (CONTROL without it: %s)\n", (debug_parameters == full_parameters) ? "the same as" : "NOT",
              (low_parameters == full_parameters) ? "THE SAME" : "another");
  CHECK(debug_parameters == full_parameters && low_parameters != full_parameters);

  // Full again (sss::Update): the low textures let go.
  mock::Device mock_device;
  mock_device.native = device;
  mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
  mock_device.back_buffer.texture.width = 480;
  mock_device.back_buffer.texture.height = 270;
  mock::Swapchain swapchain;
  swapchain.owner = &mock_device;
  REQUIRE(objects.low.depth.uav && objects.low.occlusion.uav);
  sss::Update(&swapchain, at(Defaults(), 0.5f));
  CHECK(objects.low.depth.uav);
  sss::Update(&swapchain, Defaults());
  std::printf("   Full again: the low textures %s\n", (!objects.low.depth.uav && !objects.low.occlusion.uav && objects.low.width == 0) ? "let go" : "KEPT");
  CHECK(!objects.low.depth.uav && !objects.low.occlusion.uav && objects.low.width == 0);
}
#endif

#ifndef SSS_ROW_BEFORE
// ---- 16. One writer a pixel (R-621) -----------------------------------------------------------------------------------

// 16. One writer a pixel (R-621, round_notes plan_1117 designs\d8_bend_tile_ownership.md 4, G3-G5) on the hardware GPU
// at a 3840 x 2160 display, render shares 100%, 2561 x 1441, 2560 x 1440, 2227 x 1253, 1920 x 1080, 1279 x 719 and
// 1280 x 720 (the *_steps forms below 100%), case 14's box scene with the sun far off screen (right) and in view: plain,
// Light Through Banners (sss_bend_extended) and Softer + Coloured + Banners (sss_bend_extended_find), Length 240 (the
// 512 tier at 100%) and 960 (the 1920 tier). The dispatch-writes builds (BEND_SSS_TEST_DISPATCH_WRITES: each pixel's
// writes in each of the sun's dispatches): (a) no pixel written twice by one dispatch farther than 137 px (Chebyshev)
// from the light's screen point, at most 130 within it (the near-light rest, D-8's Q1); (b) the pixels written are
// those every writer's build (BEND_SSS_ALL_WRITES, Bend's writes) writes: no holes. The real builds, RUNS runs each:
// the owned outputs (occlusion, penumbra, filter) the same in every run outside (a)'s rest; (c) where every writer's
// build writes a pixel at most once a dispatch, the owned outputs its to the byte. CONTROLS (must fail, the sun in view,
// each share): every writer's build > 1000 pixels written twice by one dispatch farther than 137 px, and its outputs
// varying between runs; mutant A (BEND_SSS_OWNER_MUTANT 1: yield two waves back) > 1000 such pixels; mutant B (2: also
// yield to the in-block successor, a 2-cycle) holes. (d) D8-G5, case 13's rule at 4K: where the pick is the 512 tier, the
// owned outputs those of the 1920 tier forced outside (a)'s rest (CONTROL, sun in view: every writer's apart; and some
// config on the 512 tier). (a)-(d) for both forms players choose: the default and Precise (every writer's build of the
// same precision). `precise`'s side effect (Precise's every writer against Bend's bytes), kab2's SHOULD-2 bar, numbers
// for ATN where missed: race-free occlusion at most a code apart, in no more pixels than every writer varies in. The
// default's one writer a pixel is proven on the RTX 5090 alone (its two inlined copies of a position compile alike, but
// another driver may round them apart); Precise's holds on any GPU by the spec's rounding.
static void TestOneWriter(const std::string& before_folder) {
  std::printf("16. one writer a pixel (R-621) on the hardware GPU at 3840 x 2160\n");
  REQUIRE(sizeof(void*) == 8);  // the writes maps (133 MB a run) and RUNS 4K outputs a side: amd64
  MakeDevice();
  const auto folder = std::filesystem::path(before_folder).parent_path() / "r621_cso";
  const auto load = [&](const std::string& prefix) { return LoadBendForms(before_folder, prefix); };
  // own_ / prc_: this tree's as the module embeds them, the default and Precise's (checked).
  const std::array<std::tuple<std::span<const uint8_t>, std::span<const uint8_t>, const char*>, 12> EMBEDDED = {{
      {__sss_bend, __sss_bend_precise, "sss_bend"},
      {__sss_bend_short, __sss_bend_short_precise, "sss_bend_short"},
      {__sss_bend_steps, __sss_bend_steps_precise, "sss_bend_steps"},
      {__sss_bend_steps_short, __sss_bend_steps_short_precise, "sss_bend_steps_short"},
      {__sss_bend_extended, __sss_bend_extended_precise, "sss_bend_extended"},
      {__sss_bend_extended_short, __sss_bend_extended_short_precise, "sss_bend_extended_short"},
      {__sss_bend_extended_steps, __sss_bend_extended_steps_precise, "sss_bend_extended_steps"},
      {__sss_bend_extended_steps_short, __sss_bend_extended_steps_short_precise, "sss_bend_extended_steps_short"},
      {__sss_bend_extended_find, __sss_bend_extended_find_precise, "sss_bend_extended_find"},
      {__sss_bend_extended_find_short, __sss_bend_extended_find_short_precise, "sss_bend_extended_find_short"},
      {__sss_bend_extended_find_steps, __sss_bend_extended_find_steps_precise, "sss_bend_extended_find_steps"},
      {__sss_bend_extended_find_steps_short, __sss_bend_extended_find_steps_short_precise, "sss_bend_extended_find_steps_short"}}};
  const bool embeds = std::ranges::all_of(EMBEDDED, [&](const auto& embedded) {
    const auto& [plain, precise, name] = embedded;
    return std::ranges::equal(plain, ReadFile((folder / (std::string("own_") + name + ".cso")).string()))
           && std::ranges::equal(precise, ReadFile((folder / (std::string("prc_") + name + ".cso")).string()));
  });
  std::printf("   the module's embedded Bend forms this tree's (own_, prc_): %s\n", embeds ? "yes" : "NO (rebuild twattila-shaders)");
  CHECK(embeds);
  // The two forms players choose (Precise off, the default; on): each owned build, its dispatch-writes build, and every
  // writer's (Bend's writes) the same way.
  struct Shipped {
    const char* name;
    bool precise;
    BendForms owned;
    BendForms counted;
    BendForms every_writer;
    BendForms every_writer_counted;
  };
  const std::array<Shipped, 2> SHIPPED = {{
      {.name = "default", .precise = false, .owned = load("own_"), .counted = load("dw_"), .every_writer = load("all_"), .every_writer_counted = load("dwall_")},
      {.name = "Precise", .precise = true, .owned = load("prc_"), .counted = load("dwp_"), .every_writer = load("allp_"), .every_writer_counted = load("dwallp_")},
  }};
  const BendForms mutant_a = load("dwma_");
  const BendForms mutant_b = load("dwmb_");

  auto& runtime = sss::internal::runtime;
  auto& objects = runtime.objects;
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  constexpr size_t PIXELS = static_cast<size_t>(WIDTH) * HEIGHT;
  constexpr int REACH = 137;
  const CounterBuffer counters = MakeCounterBuffer(16 + (4 * static_cast<UINT>(PIXELS)));
  struct Share {
    UINT width;
    UINT height;
  };
  constexpr std::array<Share, 7> SHARES = {{{3840, 2160}, {2561, 1441}, {2560, 1440}, {2227, 1253}, {1920, 1080}, {1279, 719}, {1280, 720}}};
  const std::vector<Box> boxes = SkipBoxScene();
  const Camera camera = MakeCamera(WIDTH, HEIGHT);
  struct Scene {
    const char* name;
    Vector sun;
    bool in_view;
  };
  const std::array<Scene, 2> scenes = {{{"sun far right", SunAt(camera, 3.f, 0.2f, false), false}, {"sun in view", SunAt(camera, 0.1f, 0.3f, false), true}}};
  struct Form {
    const char* name;
    bool thin;
    float sun_disk;
    bool coloured;
  };
  constexpr std::array<Form, 3> FORMS = {{{"plain", false, 0.f, false}, {"Banners", true, 0.f, false}, {"Banners + Coloured + Softer", true, 0.5f, true}}};

  // A frame of `forms` in the module's slots; what it wrote (the occlusion as Bend wrote it, unsoftened).
  const auto run = [&](const Frame& frame, const Share& share, const sss::Settings& settings, bool thin, const BendForms& forms) {
    REQUIRE(sss::internal::Prepare(device.Get(), WIDTH, HEIGHT));
    UseBendForms(forms);
    const bool scaled = share.width != WIDTH;
    twattila::frame_history::render_width = scaled ? share.width : 0u;
    twattila::frame_history::render_height = scaled ? share.height : 0u;
    RunFrame(frame, settings, thin);
    SkipOutputs outputs = {.occlusion = ReadView<uint8_t>(objects.occlusion_srv.Get())};
    if (settings.sun_disk > 0.f) outputs.penumbra = ReadView<uint16_t>(objects.penumbra.srv.Get());
    if (runtime.tint_frame == runtime.frame) outputs.tint = ReadView<uint32_t>(objects.tint.srv.Get());
    twattila::frame_history::render_width = 0u;
    twattila::frame_history::render_height = 0u;
    return outputs;
  };
  // A dispatch-writes build's frame: each pixel's most writes in one dispatch and its writes in all.
  struct Writers {
    std::vector<uint16_t> most;
    std::vector<uint16_t> total;
  };
  const auto count_writers = [&](const Frame& frame, const Share& share, const sss::Settings& settings, bool thin, const BendForms& forms) {
    const auto words = TestWords(counters, [&] { run(frame, share, settings, thin, forms); });
    Writers writers = {.most = std::vector<uint16_t>(PIXELS), .total = std::vector<uint16_t>(PIXELS)};
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      for (size_t word = 0; word < 4; ++word) {
        const uint32_t pair = words[16 + (4 * pixel) + word];
        for (const uint32_t count : {pair & 0xFFFFu, pair >> 16}) {
          writers.most[pixel] = std::max(writers.most[pixel], static_cast<uint16_t>(count));
          writers.total[pixel] = static_cast<uint16_t>(writers.total[pixel] + count);
        }
      }
    }
    return writers;
  };
  // RUNS frames: the first's outputs, and each pixel flagged where an output differs from the first's in a later run.
  const auto repeat = [&](const Frame& frame, const Share& share, const sss::Settings& settings, bool thin, const BendForms& forms) {
    std::pair<SkipOutputs, std::vector<uint8_t>> result = {run(frame, share, settings, thin, forms), std::vector<uint8_t>(PIXELS)};
    const SkipOutputs& first = result.first;
    for (int again = 1; again < RUNS; ++again) {
      const SkipOutputs outputs = run(frame, share, settings, thin, forms);
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const bool apart = outputs.occlusion[pixel] != first.occlusion[pixel] || (!first.penumbra.empty() && outputs.penumbra[pixel] != first.penumbra[pixel])
                           || (!first.tint.empty() && outputs.tint[pixel] != first.tint[pixel]);
        result.second[pixel] |= apart ? 1 : 0;
      }
    }
    return result;
  };
  // The pixels where `a` and `b` differ in any output, of those `where` flags.
  const auto apart = [&](const SkipOutputs& a, const SkipOutputs& b, const auto& where) {
    size_t count = 0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (!where(pixel)) continue;
      count += (a.occlusion[pixel] != b.occlusion[pixel] || (!a.penumbra.empty() && a.penumbra[pixel] != b.penumbra[pixel])
                || (!a.tint.empty() && a.tint[pixel] != b.tint[pixel]))
                   ? 1
                   : 0;
    }
    return count;
  };

  // `forms` with the 1920 tier in the *_short tier's slots too.
  const auto long_tier = [](const BendForms& forms) {
    BendForms forced = forms;
    for (auto* slots : {&forced.plain, &forced.extended, &forced.find}) {
      (*slots)[1] = (*slots)[0];
      (*slots)[3] = (*slots)[2];
    }
    return forced;
  };
  size_t most_rest = 0;
  size_t precise_misses = 0;
  int short_picks = 0;
  for (const Share& share : SHARES) {
    for (const Scene& scene : scenes) {
      const bool scaled = share.width != WIDTH;
      const Frame frame = scaled ? ScaledFrame(WIDTH, HEIGHT, share.width, share.height, boxes, scene.sun) : MakeFrame(WIDTH, HEIGHT, boxes, scene.sun);
      size_t control_varying = 0;
      for (const Form& form : FORMS) {
        for (const float samples : {240.f, 960.f}) {
          sss::Settings settings = Defaults();
          settings.samples = samples;
          settings.thin_light = form.thin ? 0.35f : 0.f;
          settings.sun_disk = form.sun_disk;
          settings.coloured = form.coloured;
          for (const Shipped& shipped : SHIPPED) {
            const Writers owned_writers = count_writers(frame, share, settings, form.thin, shipped.counted);
            const auto parameters = ReadBuffer<float>(objects.parameters.Get());
            const int light_x = static_cast<int>(std::floor(parameters[0]));
            const int light_y = static_cast<int>(std::floor(parameters[1]));
            const auto beyond_reach = [&](size_t pixel) {
              const int x = static_cast<int>(pixel % WIDTH);
              const int y = static_cast<int>(pixel / WIDTH);
              return std::max(std::abs(x - light_x), std::abs(y - light_y)) > REACH;
            };
            const Writers all_writers = count_writers(frame, share, settings, form.thin, shipped.every_writer_counted);
            size_t owned_far = 0;
            size_t owned_rest = 0;
            size_t all_far = 0;
            size_t holes = 0;
            size_t extra = 0;
            std::vector<uint8_t> rest(PIXELS);
            for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
              const bool twice = owned_writers.most[pixel] > 1;
              rest[pixel] = twice ? 1 : 0;
              owned_far += (twice && beyond_reach(pixel)) ? 1 : 0;
              owned_rest += (twice && !beyond_reach(pixel)) ? 1 : 0;
              all_far += (all_writers.most[pixel] > 1 && beyond_reach(pixel)) ? 1 : 0;
              holes += (all_writers.total[pixel] > 0 && owned_writers.total[pixel] == 0) ? 1 : 0;
              extra += (all_writers.total[pixel] == 0 && owned_writers.total[pixel] > 0) ? 1 : 0;
            }
            const auto [owned_first, owned_varied] = repeat(frame, share, settings, form.thin, shipped.owned);
            const auto [all_first, all_varied] = repeat(frame, share, settings, form.thin, shipped.every_writer);
            size_t owned_varying = 0;
            for (size_t pixel = 0; pixel < PIXELS; ++pixel) owned_varying += (owned_varied[pixel] != 0 && rest[pixel] == 0) ? 1 : 0;
            const auto all_varying = static_cast<size_t>(std::ranges::count(all_varied, uint8_t{1}));
            control_varying += all_varying;
            const auto race_free = [&](size_t pixel) { return all_writers.most[pixel] <= 1 && all_varied[pixel] == 0; };
            const size_t picture_apart = apart(owned_first, all_first, race_free);
            // SHOULD-2's bar on Precise (kab2_1204, D-8's FLIP bar in a cheaper form): against Bend's bytes (every writer without
            // `precise`), no race-free occlusion more than a code apart, and no more pixels apart than every writer's own
            // run-to-run varying; else numbers for ATN.
            size_t precise_apart = 0;
            int precise_most = 0;
            if (shipped.precise) {
              const SkipOutputs bend_outputs = run(frame, share, settings, form.thin, SHIPPED[0].every_writer);
              precise_apart = apart(all_first, bend_outputs, race_free);
              for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
                if (race_free(pixel)) precise_most = std::max(precise_most, std::abs(int{all_first.occlusion[pixel]} - int{bend_outputs.occlusion[pixel]}));
              }
            }
            const bool precise_bar = precise_most <= 1 && precise_apart <= all_varying;
            precise_misses += precise_bar ? 0 : 1;
            // D8-G5 (case 13's rule at 4K): the pick's tier against the 1920 tier forced, outside the owned rest.
            const bool extended = form.thin || form.sun_disk > 0.f;
            const size_t variant = (form.sun_disk > 0.f) ? 2 : 0;
            const ID3D11ComputeShader* picked = sss::internal::BendShader(objects, extended, variant);
            const bool short_pick = picked == (extended ? objects.bend_extended_short[variant] : objects.bend_short).Get()
                                    || picked == (extended ? objects.bend_extended_steps_short[variant] : objects.bend_steps_short).Get();
            const size_t tiers_apart = apart(owned_first, run(frame, share, settings, form.thin, long_tier(shipped.owned)), [&](size_t pixel) { return rest[pixel] == 0; });
            short_picks += short_pick ? 1 : 0;
            std::printf("   %s, %ux%u, %s, %s, Length %d: light (%d, %d); one dispatch twice: owned %zu far + %zu within %d px (all writers' %zu far); "
                        "holes %zu, extra %zu; varying in %d runs: owned %zu outside the rest (every writer %zu); race-free pixels apart: owned vs "
                        "every writer %zu, precise vs Bend's bytes %zu (most %d codes: SHOULD-2 bar %s); %s tier vs the 1920 tier forced %zu apart "
                        "outside the rest\n",
                        shipped.name, share.width, share.height, scene.name, form.name, static_cast<int>(samples), light_x, light_y, owned_far, owned_rest,
                        REACH, all_far, holes, extra, RUNS, owned_varying, all_varying, picture_apart, precise_apart, precise_most,
                        precise_bar ? "met" : "MISSED", short_pick ? "512" : "1920", tiers_apart);
            CHECK(!short_pick || tiers_apart == 0);
            CHECK(owned_far == 0 && owned_rest <= 130);
            CHECK(holes == 0 && extra == 0);
            CHECK(owned_varying == 0);
            CHECK(picture_apart == 0);
            most_rest = std::max(most_rest, owned_rest);
            if (scene.in_view) CHECK(all_far > 1000);  // CONTROL
            if (shipped.precise || form.thin || samples != 240.f) continue;
            // CONTROLS: the mutants on the plain form.
            const Writers a_writers = count_writers(frame, share, settings, false, mutant_a);
            const Writers b_writers = count_writers(frame, share, settings, false, mutant_b);
            size_t a_far = 0;
            size_t b_holes = 0;
            for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
              a_far += (a_writers.most[pixel] > 1 && beyond_reach(pixel)) ? 1 : 0;
              b_holes += (all_writers.total[pixel] > 0 && b_writers.total[pixel] == 0) ? 1 : 0;
            }
            const size_t all_tiers_apart = apart(all_first, run(frame, share, settings, false, long_tier(shipped.every_writer)), [](size_t) { return true; });
            std::printf("   %ux%u, %s, CONTROLS: mutant A one dispatch twice %zu far, mutant B holes %zu; every writer's tier vs the 1920 tier "
                        "forced %zu apart\n",
                        share.width, share.height, scene.name, a_far, b_holes, all_tiers_apart);
            if (scene.in_view) CHECK(a_far > 1000 && b_holes > 0 && all_tiers_apart > 0);
          }
        }
      }
      std::printf("   %ux%u, %s: every writer's outputs varying in %zu pixels over its 12 forms (CONTROL%s)\n", share.width, share.height, scene.name,
                  control_varying, scene.in_view ? ", must be > 0" : ": numbers");
      if (scene.in_view) CHECK(control_varying > 0);
    }
  }
  std::printf("   the near-light rest's most: %zu pixels (bar 130); %d configs on the 512 tier (G5, not vacuous: > 0); SHOULD-2's "
              "precise bar missed in %zu configs (numbers for ATN)\n",
              most_rest, short_picks, precise_misses);
  CHECK(short_picks > 0);
  // The module's own passes back.
  runtime.objects = {};
}

// 18. R-817 Step A (round_notes plan_1117 designs\d_sssl_1205.md 3.2 X0a) on the hardware GPU at 3840 x 2160: the torch
// light mode through OnLightDraw with Attila's light forms (L1: the cull spheres; L2: the live rows) against the march
// before them (UseTodayLightForms, sss_lights' pick). run.ps1's light_cso: own_ (the shipped forms' bytes), np_
// (BEND_SSS_TEST_NO_CULL + BEND_SSS_TEST_LDS_POISON: groupshared past the rows read poisoned), npf_ (np_ + L3's first-hit
// exit), the mutants. Scenes: case 14's box (32 and 8 torches) and dense pillars, the far lights (32 at 300-900 m, reach
// 80 m: day1's), all in reach (32 torches, reach 20 m, around the camera), a torch behind the camera (w < 0, reach 40 m:
// its mirrored point at the screen's centre), a cluster (two lights 0.1 m apart, Torches 1: the bright one picked, reach
// 1 m; the dim one reach 3 m) and an unscored neighbour (a light past the Range 0.1 m from a listed one, reach 4 m
// against 1 m), both by the box's pillar; render scale 100% and (F2) 58% (the fallback
// grid), 67%, 50%, 75%, 33% (the exact grids; the dense scene 100% and 58%); Length 60 (the forms by MakeDevice's
// light_forms_cut false: the add-on takes them from the forms' Length), 480, 1920 (both tiers); Auto
// Thickness and Precise off / on. Each: np_'s whole mask word-equal to the march before; the shipped forms with
// L1 off (light_cull 0) word-equal to np_ and every R_j +inf; at 100% with L1 on: light_cull 1, every R_j finite and at
// least its light's reach x 1.1, each listed light's bit the same at every pixel a drawn light matched to it reaches
// (margin 0: what the 40 light shaders read) and nowhere 1 -> 0; below 100% L1 stays off (F1: light_cull 0, word-equal
// to np_). The cull field off for each of its conditions (S0c not passed, a truncated copy, an unreadable draw, a
// multisampled depth, below 100%), the candidate rule's R_j +inf past 4096 candidates. The shipped cut (light_forms_cut
// true): TestLightFormsCut, after. CONTROLS (must fail): margin -0.5
// (BEND_SSS_TEST_REACH_MARGIN), M1 (the vote culls when any lane is out), M3 (the next light's sphere) on the box; M2 (a
// row short) word-equal; M5 (no match window) on the cluster; M7 (scored instances only) on the unscored neighbour.
// INFO: M4 (L2 for w <= 0: the shipped forms keep today's reads there) on the torch behind, npf_ (L3: not exact with
// Precise on, so not shipped), M2b (the read clamp an entry short, poisoned: a row only when floor(D0) + 4 is a multiple
// of 64), M6 (L3's margin 0), M8 (no depth ulps).
// Not here: the counters at write_xy (false culls; the in-reach masks cover them on these scenes). The lit output: the
// next test.
struct LightScene {
  const char* name;
  const std::vector<Box>* boxes;
  std::vector<LightInstance> lights;
  uint32_t wanted = 32;
  float range = 0.f;
  bool scaled = true;  // also below 100%
};
struct LightForms {
  std::array<ComPtr<ID3D11ComputeShader>, 16> forms;
  std::array<ComPtr<ID3D11ComputeShader>, 4> noskip;
};
struct LightRun {
  std::vector<uint32_t> mask;
  std::vector<std::array<int32_t, 4>> dispatches;
  std::vector<std::array<float, 4>> list;
  uint32_t cull = 0;
};
constexpr std::array<const char*, 16> LIGHT_FORM_NAMES = {
    "sss_bend_lights", "sss_bend_lights_auto", "sss_bend_lights_steps", "sss_bend_lights_auto_steps", "sss_bend_lights_short",
    "sss_bend_lights_auto_short", "sss_bend_lights_steps_short", "sss_bend_lights_auto_steps_short", "sss_bend_lights_precise",
    "sss_bend_lights_auto_precise", "sss_bend_lights_steps_precise", "sss_bend_lights_auto_steps_precise", "sss_bend_lights_short_precise",
    "sss_bend_lights_auto_short_precise", "sss_bend_lights_steps_short_precise", "sss_bend_lights_auto_steps_short_precise"};
constexpr std::array<const char*, 4> LIGHT_NOSKIP_NAMES = {"sss_bend_lights_noskip", "sss_bend_lights_short_noskip", "sss_bend_lights_precise_noskip",
                                                           "sss_bend_lights_short_precise_noskip"};

// A light_cso build's forms by prefix; `all` false: the mutants' four (the plain block-skip ones, both tiers, 100% and
// *_steps).
static LightForms LoadLightForms(const std::filesystem::path& folder, const std::string& prefix, bool all = true) {
  LightForms forms;
  for (size_t index = 0; index < forms.forms.size(); ++index) {
    if (all || (index & 9) == 0) forms.forms[index] = LoadCso((folder / (prefix + LIGHT_FORM_NAMES[index] + ".cso")).string());
  }
  for (size_t index = 0; all && index < forms.noskip.size(); ++index) {
    forms.noskip[index] = LoadCso((folder / (prefix + LIGHT_NOSKIP_NAMES[index] + ".cso")).string());
  }
  return forms;
}

// Each dispatch's R_j: +inf (`infinite`), else finite and at least its light's reach x 1.1. The count of wrong ones.
static int WrongRadii(const LightRun& result, bool infinite) {
  int wrong = 0;
  for (int32_t entry = 0; entry < result.dispatches[0][0]; ++entry) {
    const auto light = static_cast<size_t>(result.dispatches[1 + (2 * entry)][3]);
    const float radius = std::bit_cast<float>(result.dispatches[2 + (2 * entry)][2]);
    wrong += (infinite ? std::isinf(radius) : (std::isfinite(radius) && radius >= result.list[light][3] * 1.1f * (1.f - 1e-6f))) ? 0 : 1;
  }
  return wrong;
}

// LightFrames' use_light_forms: `forms` (null: the march before, UseTodayLightForms) with the pick `pick`.
static std::function<void()> UseLightForms(const LightForms* forms, ComPtr<ID3D11ComputeShader> pick) {
  return [forms, pick] {
    auto& lights = sss::internal::runtime.objects.lights;
    if (forms == nullptr) {
      UseTodayLightForms();
    } else {
      lights.forms = forms->forms;
      lights.noskip_forms = forms->noskip;
    }
    lights.shader = pick;
  };
}

// Case 18's light scenes beside SkipTorches: 32 lights 300-900 m away, reach 80 m (day1's); 32 torches around the
// camera, reach 20 m (all in reach); two lights 0.1 m apart 1.5 m from the box's pillar, the bright one reach 1 m, the
// dim one 3 m (a cluster); there a listed light at 10.21 m (reach 1 m) and one 0.1 m past it beyond a 10.25 m Range
// (reach 4 m: an unscored neighbour).
static std::vector<LightInstance> DistantLights() {
  std::vector<LightInstance> lights;
  for (int index = 0; index < 32; ++index) {
    const auto at = static_cast<float>(index);
    lights.push_back({.colour = {3.f, 1.5f, 0.4f, 0.f}, .light = {-150.f + (9.5f * at), -1.f, 300.f + (19.f * at), 80.f}});
  }
  return lights;
}
static std::vector<LightInstance> AroundLights() {
  std::vector<LightInstance> lights;
  for (int index = 0; index < 32; ++index) {
    const auto at = static_cast<float>(index);
    lights.push_back({.colour = {3.f, 1.5f, 0.4f, 0.f}, .light = {-8.f + (0.5f * at), -1.4f, 2.f + (0.3f * at), 20.f}});
  }
  return lights;
}
static std::vector<LightInstance> ClusterLights() {
  return {{.colour = {8.f, 4.f, 1.f, 0.f}, .light = {1.5f, -1.4f, 10.f, 1.f}}, {.colour = {0.5f, 0.25f, 0.1f, 0.f}, .light = {1.6f, -1.4f, 10.f, 3.f}}};
}
static std::vector<LightInstance> NeighbourLights() {
  return {{.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {1.5f, -1.4f, 10.f, 1.f}}, {.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {1.5f, -1.4f, 10.1f, 4.f}}};
}

static void TestLightFormsGpu(const std::string& before_folder) {
  std::printf("18. Torch light forms (R-817 L1 + L2) on the hardware GPU at 3840 x 2160\n");
  MakeDevice();
  auto& objects = sss::internal::runtime.objects;
  const auto folder = std::filesystem::path(before_folder).parent_path() / "light_cso";
  const LightForms own = LoadLightForms(folder, "own_");
  const LightForms poisoned = LoadLightForms(folder, "np_");
  const LightForms poisoned_first_hit = LoadLightForms(folder, "npf_");
  ComPtr<ID3D11ComputeShader> reach;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(__sss_lights_reach.data(), __sss_lights_reach.size(), nullptr, reach.GetAddressOf())));
  // The add-on's embedded light forms run.ps1's own_ bytes (same fxc and flags; case 16 checks the Bend forms so), by
  // LIGHT_FORM_NAMES then LIGHT_NOSKIP_NAMES: the cases below run own_, so they test the bytes that ship.
  const std::array<std::span<const uint8_t>, 20> EMBEDDED_LIGHTS = {
      __sss_bend_lights, __sss_bend_lights_auto, __sss_bend_lights_steps, __sss_bend_lights_auto_steps, __sss_bend_lights_short,
      __sss_bend_lights_auto_short, __sss_bend_lights_steps_short, __sss_bend_lights_auto_steps_short, __sss_bend_lights_precise,
      __sss_bend_lights_auto_precise, __sss_bend_lights_steps_precise, __sss_bend_lights_auto_steps_precise, __sss_bend_lights_short_precise,
      __sss_bend_lights_auto_short_precise, __sss_bend_lights_steps_short_precise, __sss_bend_lights_auto_steps_short_precise,
      __sss_bend_lights_noskip, __sss_bend_lights_short_noskip, __sss_bend_lights_precise_noskip, __sss_bend_lights_short_precise_noskip};
  bool light_embeds = true;
  for (size_t index = 0; index < EMBEDDED_LIGHTS.size(); ++index) {
    const char* name = (index < LIGHT_FORM_NAMES.size() ? LIGHT_FORM_NAMES[index] : LIGHT_NOSKIP_NAMES[index - LIGHT_FORM_NAMES.size()]);
    light_embeds = light_embeds && std::ranges::equal(EMBEDDED_LIGHTS[index], ReadFile((folder / (std::string("own_") + name + ".cso")).string()));
  }
  std::printf("   the module's embedded light forms this tree's (own_): %s\n", light_embeds ? "yes" : "NO (rebuild twattila-shaders)");
  CHECK(light_embeds);

  const auto box_scene = SkipBoxScene();
  const auto dense_scene = SkipDenseScene();
  std::vector<LightScene> scenes;
  scenes.push_back({.name = "box, 32 torches", .boxes = &box_scene, .lights = SkipTorches()});
  scenes.push_back({.name = "box, 8 torches", .boxes = &box_scene, .lights = SkipTorches(), .wanted = 8});
  scenes.push_back({.name = "dense, 32 torches", .boxes = &dense_scene, .lights = SkipTorches(), .scaled = false});
  scenes.push_back({.name = "far lights", .boxes = &box_scene, .lights = DistantLights()});
  scenes.push_back({.name = "all in reach", .boxes = &box_scene, .lights = AroundLights()});
  scenes.push_back({.name = "a torch behind the camera",
                    .boxes = &box_scene,
                    .lights = {{.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {0.3f, 0.85f, -1.8f, 40.f}}, {.colour = {3.f, 1.5f, 0.4f, 0.f}, .light = {-1.f, -1.4f, 7.f, 2.f}}},
                    .wanted = 4});
  scenes.push_back({.name = "a cluster", .boxes = &box_scene, .lights = ClusterLights(), .wanted = 1});
  scenes.push_back({.name = "an unscored neighbour", .boxes = &box_scene, .lights = NeighbourLights(), .wanted = 4, .range = 10.25f});
  // INFO: the add-on's first light draw makes its 21 compute shaders (sss_lights, sss_lights_reach's pick, the 16 + 4
  // light forms) and its buffers; that draw's CPU time on a fresh device (a driver's shader cache can shorten it). The
  // module's objects cleared after, so the cases below start as before.
  {
    sss::Settings at = Defaults();
    at.lights = 32;
    RunFrame(MakeFrame(3840, 2160, box_scene, BOX_SUN), at);
    const auto buffer = MakeBuffer(static_cast<UINT>(scenes[0].lights.size() * sizeof(LightInstance)), D3D11_BIND_VERTEX_BUFFER, scenes[0].lights.data());
    const auto start = std::chrono::steady_clock::now();
    lights::OnLightDraw(context.Get(), {.buffer = buffer.Get(), .count = static_cast<UINT>(scenes[0].lights.size()), .stride = sizeof(LightInstance),
                                        .position = offsetof(LightInstance, light), .colour = offsetof(LightInstance, colour)});
    const std::chrono::duration<double, std::milli> made = std::chrono::steady_clock::now() - start;
    std::printf("   INFO the first light draw (its shaders and buffers made): %.1f ms%s\n", made.count(), objects.lights.shader ? "" : " (NOT MADE)");
    objects = {};
  }

  struct Scale {
    const char* name;
    UINT width;
    UINT height;
  };
  constexpr std::array<Scale, 6> SCALES = {{{"100%", 3840, 2160}, {"58%", 2227, 1253}, {"67%", 2560, 1440}, {"50%", 1920, 1080}, {"75%", 2880, 1620}, {"33%", 1280, 720}}};
  constexpr std::array<float, 3> LENGTHS = {60.f, 480.f, 1920.f};
  const auto run = [&](const Frame& frame, const LightScene& scene, const sss::Settings& settings, const Scale& scale, bool cull,
                       const std::function<void()>& forms) {
    lights::internal::light_cull_test = cull;
    use_light_forms = forms;
    twattila::frame_history::render_width = (scale.width == 3840 ? 0 : scale.width);
    twattila::frame_history::render_height = (scale.width == 3840 ? 0 : scale.height);
    REQUIRE(LightFrames(frame, std::span<const LightInstance>(scene.lights), scene.wanted, scene.range, 0, settings));
    twattila::frame_history::render_width = 0;
    twattila::frame_history::render_height = 0;
    return LightRun{.mask = ReadView<uint32_t>(objects.lights.mask_uav.Get()),
                    .dispatches = ReadBuffer<std::array<int32_t, 4>>(objects.lights.dispatches.Get()),
                    .list = ReadBuffer<std::array<float, 4>>(objects.lights.list.Get()),
                    .cull = objects.lights.uploaded_settings.light_cull};
  };
  const auto equal = [](const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) { return a == b; };
  // `ours` against the march before (`before`) at 100%: bits apart where a drawn light matched to the listed one (its
  // nearest within RT_LIGHT_MATCH_DISTANCE, 0.25 m) reaches, and bits 1 -> 0 anywhere.
  struct Apart {
    size_t in_reach = 0;
    size_t cleared = 0;
    size_t outside = 0;
  };
  const auto apart = [](const Frame& frame, const LightScene& scene, const LightRun& before, const LightRun& ours) {
    uint32_t count = 0;
    std::memcpy(&count, &ours.list[lights::internal::LIST_LIGHTS][0], sizeof(count));
    std::vector<int> matched(scene.lights.size(), -1);
    for (size_t index = 0; index < scene.lights.size(); ++index) {
      const auto& l = scene.lights[index].light;
      float nearest = 0.25f;
      for (uint32_t listed = 0; listed < count; ++listed) {
        const float d = Distance({l[0], l[1], l[2]}, {ours.list[listed][0], ours.list[listed][1], ours.list[listed][2]});
        if (d < nearest) {
          nearest = d;
          matched[index] = static_cast<int>(listed);
        }
      }
    }
    Apart result;
    for (size_t pixel = 0; pixel < ours.mask.size(); ++pixel) {
      const uint32_t differ = before.mask[pixel] ^ ours.mask[pixel];
      result.cleared += std::popcount(differ & before.mask[pixel]);
      if (differ == 0 || frame.picture.hit[pixel] == -2) {
        result.outside += std::popcount(differ);
        continue;
      }
      uint32_t reached = 0;
      for (size_t index = 0; index < scene.lights.size(); ++index) {
        const auto& l = scene.lights[index].light;
        if (matched[index] >= 0 && Distance(frame.picture.position[pixel], {l[0], l[1], l[2]}) <= l[3]) reached |= 1u << matched[index];
      }
      result.in_reach += std::popcount(differ & reached);
      result.outside += std::popcount(differ & ~reached);
    }
    return result;
  };

  int configs = 0;
  int before_apart = 0;   // np_ not word-equal to the march before
  std::array<int, 2> first_hit_apart = {};  // INFO: npf_ not word-equal to the march before, by Precise
  int off_apart = 0;      // the shipped forms with L1 off not word-equal to np_, or an R_j not +inf, or light_cull 1
  int on_wrong = 0;       // at 100% with L1 on: light_cull 0, a wrong R_j, a bit apart in reach or 1 -> 0
  size_t on_outside = 0;  // bits 0 -> 1 outside the reaches (L1's cut)
  std::optional<Frame> box_full;
  for (const LightScene& scene : scenes) {
    for (const Scale& scale : SCALES) {
      if (!scene.scaled && scale.width != 3840 && scale.width != 2227) continue;
      const Frame frame = (scale.width == 3840 ? MakeFrame(3840, 2160, *scene.boxes, BOX_SUN)
                                               : ScaledFrame(3840, 2160, scale.width, scale.height, *scene.boxes, BOX_SUN));
      for (const float length : LENGTHS) {
        for (int variant = 0; variant < 4; ++variant) {
          sss::Settings settings = Defaults();
          settings.samples = length;
          settings.auto_thickness = (variant & 1) != 0;
          settings.precise = (variant & 2) != 0;
          const LightRun before = run(frame, scene, settings, scale, false, UseTodayLightForms);
          const LightRun nocull = run(frame, scene, settings, scale, false, UseLightForms(&poisoned, reach));
          const LightRun first_hit = run(frame, scene, settings, scale, false, UseLightForms(&poisoned_first_hit, reach));
          const bool full = (scale.width == 3840);
          // Below 100% the shipped forms run with L1 asked for: F1 keeps it off.
          const LightRun off = run(frame, scene, settings, scale, !full, UseLightForms(&own, reach));
          ++configs;
          const bool before_same = equal(nocull.mask, before.mask);
          first_hit_apart[variant >> 1] += equal(first_hit.mask, before.mask) ? 0 : 1;
          const bool off_same = equal(off.mask, nocull.mask) && WrongRadii(off, true) == 0 && off.cull == 0;
          before_apart += before_same ? 0 : 1;
          off_apart += off_same ? 0 : 1;
          if (!before_same || !off_same) {
            std::printf("   %s %s L%.0f auto %d precise %d: np_ %s the march before; L1 off %s np_ (R_j wrong %d, light_cull %u)\n", scene.name,
                        scale.name, length, variant & 1, variant >> 1, before_same ? "=" : "NOT =", equal(off.mask, nocull.mask) ? "=" : "NOT =",
                        WrongRadii(off, true), off.cull);
          }
          if (!full) continue;
          const LightRun on = run(frame, scene, settings, scale, true, UseLightForms(&own, reach));
          const Apart found = apart(frame, scene, before, on);
          const bool on_good = on.cull == 1 && WrongRadii(on, false) == 0 && found.in_reach == 0 && found.cleared == 0;
          on_wrong += on_good ? 0 : 1;
          on_outside += found.outside;
          if (!on_good) {
            std::printf("   %s L%.0f auto %d precise %d, L1 on: light_cull %u, R_j wrong %d, %zu bits apart in reach, %zu 1 -> 0\n", scene.name, length,
                        variant & 1, variant >> 1, on.cull, WrongRadii(on, false), found.in_reach, found.cleared);
          }
        }
      }
    }
  }
  std::printf("   %d configurations: np_ apart from the march before in %d; L1 off apart from np_ in %d; at 100%% L1 on wrong in %d "
              "(%zu bits 0 -> 1 outside the reaches)\n", configs, before_apart, off_apart, on_wrong, on_outside);
  std::printf("   INFO npf_ (L3) apart from the march before in %d with Precise off, %d with Precise on\n", first_hit_apart[0], first_hit_apart[1]);
  CHECK(configs > 300 && before_apart == 0 && off_apart == 0 && on_wrong == 0 && on_outside > 0);

  // The mutants (no session floor: it would lift every R_j to the largest reach seen).
  lights::internal::light_reach_floor = false;
  const Scale& full = SCALES[0];
  const auto scene_frame = [&](size_t index) { return MakeFrame(3840, 2160, *scenes[index].boxes, BOX_SUN); };
  const Frame box = scene_frame(0);
  sss::Settings settings = Defaults();
  const auto in_reach = [&](const Frame& frame, const LightScene& scene, const sss::Settings& at, const std::function<void()>& forms) {
    const LightRun before = run(frame, scene, at, full, false, UseTodayLightForms);
    return apart(frame, scene, before, run(frame, scene, at, full, true, forms)).in_reach;
  };
  for (const char* prefix : {"control_", "m1_", "m3_", "m8_"}) {
    const LightForms mutant = LoadLightForms(folder, prefix, false);
    const size_t found = in_reach(box, scenes[0], settings, UseLightForms(&mutant, reach));
    const bool information = std::string(prefix) == "m8_";
    std::printf("   %s%s on the box, L1 on: %zu bits apart in reach (%s)\n", information ? "INFO " : "CONTROL ", prefix, found,
                information ? "may pass" : (found > 0 ? "fails, as it must" : "PASSES"));
    if (!information) CHECK(found > 0);
  }
  for (const char* prefix : {"m2_", "m2b_"}) {
    const bool information = std::string(prefix) == "m2b_";
    const LightForms mutant = LoadLightForms(folder, prefix, false);
    bool differs = false;
    for (const float length : {960.f, 1920.f}) {
      settings.samples = length;
      differs = differs || !equal(run(box, scenes[0], settings, full, false, UseLightForms(&mutant, reach)).mask, run(box, scenes[0], settings, full, false, UseTodayLightForms).mask);
    }
    std::printf("   %s%s on the box, L960 / L1920: %s the march before\n", information ? "INFO " : "CONTROL ", prefix,
                differs ? "apart from" : (information ? "the same as" : "THE SAME AS"));
    if (!information) CHECK(differs);
  }
  settings.samples = 480.f;
  {
    // INFO: the shipped L2 keeps today's reads for w <= 0 (the safe side); M4 shows whether these scenes reach past it.
    const LightForms mutant = LoadLightForms(folder, "m4_", false);
    const Frame behind = scene_frame(5);
    bool differs = false;
    size_t shadowed = 0;  // the march before's pixels the torch behind (the list's first: the best score) shadows
    for (const float length : {480.f, 1920.f}) {
      settings.samples = length;
      const LightRun before = run(behind, scenes[5], settings, full, false, UseTodayLightForms);
      for (const uint32_t bits : before.mask) shadowed += ((bits & 1u) == 0) ? 1 : 0;
      differs = differs || !equal(run(behind, scenes[5], settings, full, false, UseLightForms(&mutant, reach)).mask, before.mask);
    }
    std::printf("   INFO m4_ (L2 for w <= 0) on the torch behind the camera, L480 / L1920: %s the march before (%zu pixels it shadows)\n",
                differs ? "apart from" : "the same as", shadowed);
  }
  settings.samples = 480.f;
  for (const auto& [prefix, index] : {std::pair<const char*, size_t>{"m5_", 6}, std::pair<const char*, size_t>{"m7_", 7}}) {
    const auto pick = LoadCso((folder / (std::string(prefix) + "sss_lights_reach.cso")).string());
    const Frame frame = scene_frame(index);
    const size_t shipped = in_reach(frame, scenes[index], settings, UseLightForms(&own, reach));
    const size_t found = in_reach(frame, scenes[index], settings, UseLightForms(&own, pick));
    std::printf("   CONTROL %s on %s, L1 on: %zu bits apart in reach (the shipped pick %zu): %s\n", prefix, scenes[index].name, found, shipped,
                found > 0 ? "fails, as it must" : "PASSES");
    CHECK(found > 0 && shipped == 0);
  }
  {
    const LightForms mutant = LoadLightForms(folder, "m6_", false);
    const bool same = equal(run(box, scenes[0], settings, full, false, UseLightForms(&mutant, reach)).mask, run(box, scenes[0], settings, full, false, UseTodayLightForms).mask);
    std::printf("   INFO m6_ (L3's margin 0) on the box, L480: %s the march before\n", same ? "the same as" : "apart from");
  }

  // The cull field. A battle's 5120 instances (128 draws of 40): R_j finite with the shipped pick, +inf with the
  // candidate rule's (no cull past the first 4096 lights).
  const auto battle = BattleLights();
  const LightScene battle_scene = {.name = "battle", .boxes = &box_scene, .lights = battle};
  const auto battle_run = [&](ComPtr<ID3D11ComputeShader> pick) {
    lights::internal::light_cull_test = true;
    use_light_forms = UseLightForms(&own, pick);
    REQUIRE(LightFrames(box, std::span<const LightInstance>(battle), 32, 0.f, 40, settings));
    return LightRun{.dispatches = ReadBuffer<std::array<int32_t, 4>>(objects.lights.dispatches.Get()),
                    .list = ReadBuffer<std::array<float, 4>>(objects.lights.list.Get()),
                    .cull = objects.lights.uploaded_settings.light_cull};
  };
  const LightRun battle_shipped = battle_run(reach);
  const LightRun battle_rule = battle_run(LoadCso((folder / "rule_sss_lights_reach.cso").string()));
  std::printf("   battle (%zu instances): R_j wrong %d with the shipped pick; the candidate rule's every R_j +inf: %s\n", battle_scene.lights.size(),
              WrongRadii(battle_shipped, false), WrongRadii(battle_rule, true) == 0 ? "yes" : "NO");
  CHECK(battle_shipped.cull == 1 && WrongRadii(battle_shipped, false) == 0 && WrongRadii(battle_rule, true) == 0);
  // Each condition alone, with L1 asked for: light_cull 0 and every R_j +inf.
  const auto field = [&](const char* what, auto&& frames) {
    lights::internal::light_cull_test = true;
    use_light_forms = UseLightForms(&own, reach);
    frames();
    const LightRun result = {.dispatches = ReadBuffer<std::array<int32_t, 4>>(objects.lights.dispatches.Get()),
                             .list = ReadBuffer<std::array<float, 4>>(objects.lights.list.Get()),
                             .cull = objects.lights.uploaded_settings.light_cull};
    const bool off = result.cull == 0 && result.dispatches[0][0] > 0 && WrongRadii(result, true) == 0;
    std::printf("   cull field, %s: light_cull %u, %s\n", what, result.cull, off ? "every R_j +inf" : "NOT OFF");
    CHECK(off);
  };
  field("S0c not passed", [&] {
    lights::internal::light_cull_test = false;
    REQUIRE(LightFrames(box, std::span<const LightInstance>(scenes[0].lights), 32, 0.f, 0, settings));
  });
  std::vector<LightInstance> many(lights::internal::MAX_DRAWS + 1, scenes[0].lights[0]);
  for (size_t index = 0; index < many.size(); ++index) many[index].light[0] += 0.001f * static_cast<float>(index);
  field("257 draws (a truncated copy)", [&] { REQUIRE(LightFrames(box, std::span<const LightInstance>(many), 32, 0.f, 1, settings)); });
  // An unreadable draw (rt_scene.hpp's buffer null) and a multisampled depth (Compute's msaa): each frame by hand.
  const auto by_hand = [&](bool unreadable, bool msaa) {
    const auto buffer = MakeBuffer(static_cast<UINT>(scenes[0].lights.size() * sizeof(LightInstance)), D3D11_BIND_VERTEX_BUFFER, scenes[0].lights.data());
    sss::Settings at = settings;
    at.lights = 32;
    for (int repeat = 0; repeat < 2; ++repeat) {
      RunFrame(box, at);
      objects.lights.msaa = msaa;
      lights::OnLightDraw(context.Get(), {.buffer = buffer.Get(), .count = static_cast<UINT>(scenes[0].lights.size()), .stride = sizeof(LightInstance),
                                          .position = offsetof(LightInstance, light), .colour = offsetof(LightInstance, colour)});
      if (unreadable) lights::OnLightDraw(context.Get(), {.count = 1, .stride = sizeof(LightInstance)});
      if (repeat == 0) use_light_forms();
    }
  };
  field("an unreadable draw", [&] { by_hand(true, false); });
  field("a multisampled depth", [&] { by_hand(false, true); });

  lights::internal::light_cull_test = false;
  lights::internal::light_reach_floor = true;
}

// 18b. The shipped Length cut (light_forms_cut true; R-861 rule R1, r861_table_1208.md section 5, and Q56 (a)) on case
// 18's box (32 torches) with the module's embedded forms (case 18 holds them to own_'s bytes) at Length 60, 120, 240,
// 400, 480 and 1920: at 100% with L1 on at every Length (Q56 (a)); at 100% with L1 off and at DLSS Balanced (58%: the
// timed rows' 0.58 x the display rounded, and AspectSize's, the add-on's size) from 240; at 67% (Quality) and 50%
// (untimed) from 480. The rule's numbers, not the constants: moved constants fail. The forms: sss_lights_reach (100%
// with L1 on: light_cull 1, every R_j finite and at least its reach x 1.1; else light_cull 0, every R_j +inf); below the
// cut sss_lights (every R_j word 0) and the march before (word-equal to it). Then the add-on's skip twins
// (use_skip_twins true, L1 off): at L480, 100%, Auto off sss_bend_lights_noskip, word-equal to the march before.
// CONTROLS (must fail): the cut before R1 (light_forms_timed_length 480) against R1's 100% L1-off L240; the cut before
// Q56 (a) (light_forms_culled_length 240) against its 100% L1-on L60. `width` x `height`: 960 x 540 in the default cases
// (an x86 process holds them), 3840 x 2160 in --light-forms-gpu.
static void TestLightFormsCut(UINT width, UINT height) {
  std::printf("18b. The torch light forms' Length cut (R-861 R1, Q56 (a)) at %u x %u\n", width, height);
  MakeDevice();
  auto& objects = sss::internal::runtime.objects;
  const auto box_scene = SkipBoxScene();
  const std::vector<LightInstance> torches = SkipTorches();
  struct Share {
    const char* name;
    std::array<uint32_t, 2> size;
    float cut;  // the rule's Length there
    bool cull;  // L1 asked for (the add-on's light_cull_test)
  };
  const std::array<Share, 6> shares = {{{"100%", {width, height}, 60.f, true},
                                        {"100% L1 off", {width, height}, 240.f, false},
                                        {"58% (rounded)", {static_cast<uint32_t>(std::lround(width * 0.58)), static_cast<uint32_t>(std::lround(height * 0.58))}, 240.f, true},
                                        {"58% (AspectSize)", twattila::frame_history::AspectSize(width, height, 0.58f), 240.f, true},
                                        {"67%", twattila::frame_history::AspectSize(width, height, 2.f / 3.f), 480.f, true},
                                        {"50%", {width / 2, height / 2}, 480.f, true}}};
  std::vector<Frame> frames;
  for (const Share& share : shares) {
    frames.push_back(share.size[0] == width ? MakeFrame(width, height, box_scene, BOX_SUN)
                                            : ScaledFrame(width, height, share.size[0], share.size[1], box_scene, BOX_SUN));
  }
  const auto run = [&](size_t index, const sss::Settings& settings, bool cut, bool cull, const std::function<void()>& forms) {
    const bool full = shares[index].size[0] == width;
    lights::internal::light_forms_cut = cut;
    lights::internal::light_cull_test = cull;
    use_light_forms = forms;
    twattila::frame_history::render_width = (full ? 0 : shares[index].size[0]);
    twattila::frame_history::render_height = (full ? 0 : shares[index].size[1]);
    REQUIRE(LightFrames(frames[index], std::span<const LightInstance>(torches), 32, 0.f, 0, settings));
    twattila::frame_history::render_width = 0;
    twattila::frame_history::render_height = 0;
    lights::internal::light_forms_cut = false;
    return LightRun{.mask = ReadView<uint32_t>(objects.lights.mask_uav.Get()),
                    .dispatches = ReadBuffer<std::array<int32_t, 4>>(objects.lights.dispatches.Get()),
                    .list = ReadBuffer<std::array<float, 4>>(objects.lights.list.Get()),
                    .cull = objects.lights.uploaded_settings.light_cull};
  };
  // The module's embedded forms, put back after each march before (UseTodayLightForms takes their slots).
  sss::Settings settings = Defaults();
  run(0, settings, false, false, nullptr);
  const auto embedded = objects.lights.forms;
  const auto embedded_noskip = objects.lights.noskip_forms;
  const auto shipped = [&] {
    objects.lights.forms = embedded;
    objects.lights.noskip_forms = embedded_noskip;
  };
  // The rule's outcome at share `index` and the settings' Length (the forms from its `cut`).
  const auto judge = [&](size_t index) {
    const bool culled = shares[index].size[0] == width && shares[index].cull;
    const LightRun result = run(index, settings, true, shares[index].cull, shipped);
    bool good = result.dispatches[0][0] > 0;
    if (settings.samples >= shares[index].cut) {
      good = good && result.cull == (culled ? 1u : 0u) && WrongRadii(result, !culled) == 0;
    } else {
      for (int32_t entry = 0; entry < result.dispatches[0][0]; ++entry) good = good && result.dispatches[2 + (2 * entry)][2] == 0;
      good = good && result.mask == run(index, settings, false, false, UseTodayLightForms).mask;
    }
    return good;
  };
  int cut_wrong = 0;
  for (size_t index = 0; index < shares.size(); ++index) {
    for (const float length : {60.f, 120.f, 240.f, 400.f, 480.f, 1920.f}) {
      settings.samples = length;
      const bool good = judge(index);
      cut_wrong += (good ? 0 : 1);
      std::printf("   the shipped cut, %s (%u x %u) L%.0f: %s\n", shares[index].name, shares[index].size[0], shares[index].size[1], length,
                  (good ? ((length >= shares[index].cut) ? "the light forms" : "the march before") : "WRONG"));
    }
  }
  // CONTROLS: the cut before R1 at 100% L1-off L240 and the cut before Q56 (a) at 100% L1-on L60 (the march before) miss
  // the forms.
  settings.samples = 240.f;
  const float timed_length = lights::internal::light_forms_timed_length;
  lights::internal::light_forms_timed_length = 480.f;
  const bool control_passes = judge(1);
  lights::internal::light_forms_timed_length = timed_length;
  std::printf("   CONTROL the cut before R1 (from 480 at every share), 100%% L1-off L240 against R1's forms: %s\n",
              (control_passes ? "PASSES" : "fails, as it must"));
  CHECK(!control_passes);
  settings.samples = 60.f;
  const float culled_length = lights::internal::light_forms_culled_length;
  lights::internal::light_forms_culled_length = 240.f;
  const bool culled_control_passes = judge(0);
  lights::internal::light_forms_culled_length = culled_length;
  std::printf("   CONTROL the cut before Q56 (a) (from 240 with L1 on), 100%% L1-on L60 against its forms: %s\n",
              (culled_control_passes ? "PASSES" : "fails, as it must"));
  CHECK(!culled_control_passes);
  // The add-on's skip twins (use_skip_twins true, L1 off as shipped): at L480, 100%, Auto off the cut picks
  // sss_bend_lights_noskip, word-equal to the march before (the skip is exact: no twins there).
  settings.samples = 480.f;
  const LightRun noskip_before = run(0, settings, false, false, UseTodayLightForms);
  sss::internal::use_skip_twins = true;
  const LightRun noskip_shipped = run(0, settings, true, false, shipped);
  sss::internal::use_skip_twins = false;
  const bool noskip_good = noskip_shipped.dispatches[0][0] > 0 && noskip_shipped.cull == 0 && WrongRadii(noskip_shipped, true) == 0
                           && noskip_shipped.mask == noskip_before.mask;
  cut_wrong += (noskip_good ? 0 : 1);
  std::printf("   the shipped cut, 100%% L480 with the noskip twins: %s\n", (noskip_good ? "the march before" : "WRONG"));
  CHECK(cut_wrong == 0);
  lights::internal::light_cull_test = false;
  use_light_forms = nullptr;
}

// 18, the lit output (design 3.2): each of the 40 point light shaders (run.ps1's light_cso\pointlights.txt: the add-on's
// bytes, the slots of their SSAO, point shadow map and comparison sampler) as a full-screen draw at 3840 x 2160 for each
// drawn light (POSITION1 its colour, POSITION2 its position and reach), the G-buffer the scene's depth (channel 4) and
// fixed noise (channels 1-3), SSAO 1, the point shadow map lit (FLT_MAX) and its comparison ALWAYS (the add-on's binding
// with the rays' lights), HDR on, b9 the pick's list, t42 the march before's lit bits against the shipped forms' with L1
// on: every bit of RGBA32F the same in every pixel. Scenes: case 18's box (32 torches), all in reach, a cluster, an
// unscored neighbour (100%, Length 480). CONTROL (must fail): margin -0.5's bits on the box.
static void TestLitOutput(const std::string& before_folder) {
  std::printf("18. The lit output: the 40 point light shaders with the march before's bits against the light forms' (L1 on)\n");
  MakeDevice();
  auto& objects = sss::internal::runtime.objects;
  const auto folder = std::filesystem::path(before_folder).parent_path() / "light_cso";
  struct LightShader {
    std::string name;
    ComPtr<ID3D11PixelShader> shader;
    int ssao = -1;        // its SSAO's slot (a Texture2D)
    int shadow_map = -1;  // its point shadow map's (a Texture2DArray)
    int comparison = -1;  // its comparison sampler's
  };
  std::vector<LightShader> shaders;
  {
    std::ifstream list(folder / "pointlights.txt");
    std::string line;
    while (std::getline(list, line)) {
      std::istringstream fields(line);
      LightShader entry;
      fields >> entry.name >> entry.ssao >> entry.shadow_map >> entry.comparison;
      const auto code = ReadFile((folder / (entry.name + ".cso")).string());
      REQUIRE(!code.empty());
      REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, entry.shader.GetAddressOf())));
      shaders.push_back(std::move(entry));
    }
  }
  REQUIRE(shaders.size() == 40);
  constexpr UINT W = 3840;
  constexpr UINT H = 2160;
  const auto vertex_code = Compile(
      "cbuffer draw : register(b0) { float4 colour; float4 light; };\n"
      "void main(uint id : SV_VertexID, out float4 position : SV_Position, out float4 t : TEXCOORD0, out float4 c : POSITION1,\n"
      "          out float4 l : POSITION2) {\n"
      "  const float2 uv = float2((id << 1) & 2, id & 2);\n"
      "  position = float4((uv * float2(2, -2)) + float2(-1, 1), 0, 1);\n"
      "  t = 0; c = colour; l = light;\n"
      "}\n",
      "vs_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf())));
  // The two outputs' words apart (u0[0]) and the pixels the first lit (finite, some colour not 0: u0[1]).
  const auto compare_code = Compile(
      "Texture2D<float4> a : register(t0);\n"
      "Texture2D<float4> b : register(t1);\n"
      "RWByteAddressBuffer counts : register(u0);\n"
      "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {\n"
      "  const float4 x = a[id.xy];\n"
      "  const float4 y = b[id.xy];\n"
      "  const uint4 apart = asuint(x) != asuint(y);\n"
      "  const uint words = apart.x + apart.y + apart.z + apart.w;\n"
      "  if (words != 0) counts.InterlockedAdd(0, words);\n"
      "  if (all(isfinite(x)) && any(x.rgb != 0)) counts.InterlockedAdd(4, 1);\n"
      "}\n",
      "cs_5_0");
  ComPtr<ID3D11ComputeShader> compare;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(compare_code->GetBufferPointer(), compare_code->GetBufferSize(), nullptr, compare.GetAddressOf())));
  const auto counts = MakeBuffer(8, D3D11_BIND_UNORDERED_ACCESS, nullptr, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
  const D3D11_UNORDERED_ACCESS_VIEW_DESC counts_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                        .Buffer = {.FirstElement = 0, .NumElements = 2, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  ComPtr<ID3D11UnorderedAccessView> counts_uav;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(counts.Get(), &counts_view, counts_uav.GetAddressOf())));
  std::array<Texture, 2> outputs;
  std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
  for (size_t side = 0; side < 2; ++side) {
    outputs[side] = MakeTexture(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, nullptr, 0, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    REQUIRE(SUCCEEDED(device->CreateRenderTargetView(outputs[side].texture.Get(), nullptr, targets[side].GetAddressOf())));
  }
  // The G-buffer's channels 1-3: fixed noise (normal and gloss, colour and specular, channel 3's y).
  std::vector<uint32_t> noise(W * H);
  std::mt19937 random(18);
  std::array<Texture, 3> channels;
  for (Texture& channel : channels) {
    for (uint32_t& texel : noise) texel = random();
    channel = MakeTexture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, noise.data(), W * 4);
  }
  const std::vector<float> ones(W * H, 1.f);
  const Texture ssao = MakeTexture(W, H, DXGI_FORMAT_R32_FLOAT, ones.data(), W * 4);
  ComPtr<ID3D11Texture2D> lit_map;
  ComPtr<ID3D11ShaderResourceView> lit_map_srv;
  {
    const float lit = FLT_MAX;
    const D3D11_TEXTURE2D_DESC desc = {1, 1, 1, 1, DXGI_FORMAT_R32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA initial = {&lit, 4, 0};
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &initial, lit_map.GetAddressOf())));
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY};
    view.Texture2DArray = {.MostDetailedMip = 0, .MipLevels = 1, .FirstArraySlice = 0, .ArraySize = 1};
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(lit_map.Get(), &view, lit_map_srv.GetAddressOf())));
  }
  ComPtr<ID3D11SamplerState> point;
  ComPtr<ID3D11SamplerState> always;
  {
    D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                               .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&desc, point.GetAddressOf())));
    desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
    desc.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&desc, always.GetAddressOf())));
  }
  std::vector<float> lighting_registers(12 * 4, 0.f);
  lighting_registers[11 * 4] = 1.f;  // g_hdr_on
  const auto lighting_constants = MakeBuffer(static_cast<UINT>(lighting_registers.size() * 4), D3D11_BIND_CONSTANT_BUFFER, lighting_registers.data());
  constexpr std::array<float, 4> VIEWPORT = {0.f, 0.f, 1.f, 1.f};  // g_viewport_offset_scale
  const auto point_constants = MakeBuffer(16, D3D11_BIND_CONSTANT_BUFFER, VIEWPORT.data());
  const auto draw_constants = MakeBuffer(32, D3D11_BIND_CONSTANT_BUFFER, nullptr);
  const LightForms own = LoadLightForms(folder, "own_");
  const LightForms control = LoadLightForms(folder, "control_", false);
  ComPtr<ID3D11ComputeShader> reach;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(__sss_lights_reach.data(), __sss_lights_reach.size(), nullptr, reach.GetAddressOf())));
  const auto box_scene = SkipBoxScene();
  struct Scene {
    const char* name;
    std::vector<LightInstance> lights;
    uint32_t wanted;
    float range;
  };
  const std::array<Scene, 4> scenes = {{{"box, 32 torches", SkipTorches(), 32, 0.f},
                                        {"all in reach", AroundLights(), 32, 0.f},
                                        {"a cluster", ClusterLights(), 1, 0.f},
                                        {"an unscored neighbour", NeighbourLights(), 4, 10.25f}}};
  const Frame frame = MakeFrame(W, H, box_scene, BOX_SUN);
  // The camera's constants (c0-c35): the frame's, g_screen_size, g_render_target_dimensions.
  std::vector<float> camera = ReadBuffer<float>(frame.camera_constants.Get());
  camera.resize(36 * 4, 0.f);
  for (const UINT base : {27u, 30u}) {
    camera[(base * 4) + 0] = static_cast<float>(W);
    camera[(base * 4) + 1] = static_cast<float>(H);
    camera[(base * 4) + 2] = 1.f / static_cast<float>(W);
    camera[(base * 4) + 3] = 1.f / static_cast<float>(H);
  }
  const auto camera_constants = MakeBuffer(static_cast<UINT>(camera.size() * 4), D3D11_BIND_CONSTANT_BUFFER, camera.data());
  sss::Settings settings = Defaults();
  settings.samples = 480.f;
  lights::internal::light_reach_floor = false;
  const auto lit_bits = [&](const Scene& scene, const std::function<void()>& forms, bool cull) {
    lights::internal::light_cull_test = cull;
    use_light_forms = forms;
    REQUIRE(LightFrames(frame, std::span<const LightInstance>(scene.lights), scene.wanted, scene.range, 0, settings));
    return ReadView<uint32_t>(objects.lights.mask_uav.Get());
  };
  // Every shader and drawn light with `before` against `after` at t42: the words apart and the lit pixels.
  const auto lit_apart = [&](const Scene& scene, const std::vector<uint32_t>& before, const std::vector<uint32_t>& after, size_t* lit) {
    const std::array<Texture, 2> masks = {MakeTexture(W, H, DXGI_FORMAT_R32_UINT, before.data(), W * 4), MakeTexture(W, H, DXGI_FORMAT_R32_UINT, after.data(), W * 4)};
    const auto buffer = MakeBuffer(static_cast<UINT>(scene.lights.size() * sizeof(LightInstance)), D3D11_BIND_VERTEX_BUFFER, scene.lights.data());
    size_t apart_words = 0;
    *lit = 0;
    const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(W), static_cast<float>(H), 0.f, 1.f};
    for (const LightShader& shader : shaders) {
      for (const LightInstance& light : scene.lights) {
        std::array<float, 8> draw = {};
        std::copy(light.colour.begin(), light.colour.end(), draw.begin());
        std::copy(light.light.begin(), light.light.end(), draw.begin() + 4);
        context->UpdateSubresource(draw_constants.Get(), 0, nullptr, draw.data(), 0, 0);
        for (size_t side = 0; side < 2; ++side) {
          context->ClearState();
          context->OMSetRenderTargets(1, targets[side].GetAddressOf(), nullptr);
          context->RSSetViewports(1, &viewport);
          context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
          context->VSSetShader(vertex_shader.Get(), nullptr, 0);
          context->VSSetConstantBuffers(0, 1, draw_constants.GetAddressOf());
          context->PSSetShader(shader.shader.Get(), nullptr, 0);
          const std::array<ID3D11ShaderResourceView*, 4> gbuffer = {channels[0].srv.Get(), channels[1].srv.Get(), channels[2].srv.Get(), frame.depth.srv.Get()};
          context->PSSetShaderResources(0, 4, gbuffer.data());
          if (shader.ssao >= 0) context->PSSetShaderResources(static_cast<UINT>(shader.ssao), 1, ssao.srv.GetAddressOf());
          if (shader.shadow_map >= 0) context->PSSetShaderResources(static_cast<UINT>(shader.shadow_map), 1, lit_map_srv.GetAddressOf());
          context->PSSetShaderResources(lights::internal::LIGHT_MASK_SLOT, 1, masks[side].srv.GetAddressOf());
          const std::array<ID3D11Buffer*, 3> constants = {camera_constants.Get(), lighting_constants.Get(), point_constants.Get()};
          context->PSSetConstantBuffers(0, 3, constants.data());
          context->PSSetConstantBuffers(lights::internal::LIGHT_CONSTANTS_SLOT, 1, objects.lights.constants.GetAddressOf());
          for (UINT slot = 0; slot < 7; ++slot) context->PSSetSamplers(slot, 1, point.GetAddressOf());
          if (shader.comparison >= 0) context->PSSetSamplers(static_cast<UINT>(shader.comparison), 1, always.GetAddressOf());
          context->Draw(3, 0);
        }
        context->ClearState();
        constexpr std::array<UINT, 4> ZERO = {};
        context->ClearUnorderedAccessViewUint(counts_uav.Get(), ZERO.data());
        context->CSSetShader(compare.Get(), nullptr, 0);
        const std::array<ID3D11ShaderResourceView*, 2> both = {outputs[0].srv.Get(), outputs[1].srv.Get()};
        context->CSSetShaderResources(0, 2, both.data());
        context->CSSetUnorderedAccessViews(0, 1, counts_uav.GetAddressOf(), nullptr);
        context->Dispatch(W / 8, H / 8, 1);
        context->ClearState();
        const auto result = ReadBuffer<uint32_t>(counts.Get());
        apart_words += result[0];
        *lit += result[1];
      }
    }
    return apart_words;
  };
  for (const Scene& scene : scenes) {
    const auto before = lit_bits(scene, UseLightForms(nullptr, reach), false);
    const auto after = lit_bits(scene, UseLightForms(&own, reach), true);
    size_t lit = 0;
    const size_t apart = lit_apart(scene, before, after, &lit);
    size_t bits_apart = 0;
    for (size_t pixel = 0; pixel < before.size(); ++pixel) bits_apart += std::popcount(before[pixel] ^ after[pixel]);
    std::printf("   %s: %zu shaders x %zu lights, %zu lit pixels; %zu lit bits apart, %zu output words apart\n", scene.name, shaders.size(),
                scene.lights.size(), lit, bits_apart, apart);
    CHECK(lit > 0 && apart == 0);
  }
  {
    const auto before = lit_bits(scenes[0], UseLightForms(nullptr, reach), false);
    const auto after = lit_bits(scenes[0], UseLightForms(&control, reach), true);
    size_t lit = 0;
    const size_t apart = lit_apart(scenes[0], before, after, &lit);
    std::printf("   CONTROL margin -0.5 on the box: %zu output words apart (%s)\n", apart, apart > 0 ? "fails, as it must" : "PASSES");
    CHECK(apart > 0);
  }
  lights::internal::light_cull_test = false;
  lights::internal::light_reach_floor = true;
}

// 17. What casts near the sun's screen point (R-2923; NearLightShare: R-689) on the hardware GPU at 3840 x 2160, 100%. A
// sample nearer the light's point meets a caster at z / far of the pixel's own distance to it: Bend's march took the far
// plane there for a wall wherever it is finite (the sky, the border past the screen), and the ground fell in shadow in
// lines. Forms (run.ps1's near_cso): S NearLightShare 0.5, the far plane casting (as before the cure); C 0.5 with the cure
// (as shipped); N 0 (Bend's) with it; P 0 without. A camera 2 m over the ground, tilted 5 degrees, its depth rounded to 24
// bits as the games', far planes 1298.4 m and 5174.4 m (a tenth of a land and a sea battle's, as every length here), the
// CPU's ray-traced shadow for the truth. The sun stands over the horizon in every scene (checked). Bars:
//   B1 C is S to the bit nearer than 0.3 of the far plane, in every scene and Length (beyond 137 px of the light's point,
//      where a pixel can have two writers);
//   B2 open ground: wrong shadow (over 0.1 on lit ground) at most S's + 0.1 points, the change from a row to the next at
//      most S's + 0.05 points: C and N;
//   B3 CONTROL: P's wrong shadow on land at Length 1920 over S's by five times B2's room;
//   B4 a campaign map (far 50.1 m, its backdrop at 37.7 m): the ground darkened by at most 0.1%: C and N;
//   B5 a wall 1.2 m high 12 m away: N finds 95% of its shadow at Length 1920, and nowhere less than S;
//   B6 the sun behind the camera: the four the same to the bit;
//   B7 torches (32): the lit bits of the torch form with and without the cure the same;
//   B9 the campaign map at 50% render scale (the *_steps forms, DLSS): the cure leaves at most a quarter of the darkening the
//      far-casting form gives there. CONTROL: that form over 0.5%.
// Numbers only (B8): hills that hide a low sun, where 0 brings faint lines (Bend's own limit: too few samples meet the
// caster; why 0.5 stays), and Softer's march. PLANTED FAULTS (must fail): the sky's compare asks the near plane's depth (B2;
// without FarFade, as Shogun 2 marches: with it the border keeps the sky out too), sss_setup hands over the light's depth 1
// (B4), no border at FarFade.y (B4, both shares).
static void TestNearLight(const std::string& before_folder) {
  std::printf("17. what casts near the sun's screen point, on the hardware GPU at 3840 x 2160\n");
  REQUIRE(sizeof(void*) == 8);
  MakeDevice();
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  constexpr float TILT = 5.f;
  constexpr float LAND = 1298.4f;
  constexpr float SEA = 5174.4f;
  constexpr float CAMPAIGN = 50.1f;
  const auto folder = std::filesystem::path(before_folder).parent_path() / "near_cso";
  using Tiers = std::array<ComPtr<ID3D11ComputeShader>, 2>;
  const auto load = [&](const std::string& name) {
    return Tiers{LoadCso((folder / (name + ".cso")).string()), LoadCso((folder / (name + "_short.cso")).string())};
  };
  const Tiers form_s = load("casts_s5_sss_bend");
  const Tiers form_c = load("s5_sss_bend");
  const Tiers form_n = load("s0_sss_bend");
  const Tiers form_p = load("casts_s0_sss_bend");
  auto& objects = sss::internal::runtime.objects;
  const bool embeds = std::ranges::equal(__sss_bend, ReadFile((folder / "s5_sss_bend.cso").string()))
                      && std::ranges::equal(__sss_bend_short, ReadFile((folder / "s5_sss_bend_short.cso").string()));
  std::printf("   the module's embedded plain march is C: %s\n", embeds ? "yes" : "NO (rebuild twattila-shaders)");
  CHECK(embeds);

  // The sun `elevation` degrees up, `azimuth` right of the camera's heading; the frame with its depth as a 24-bit buffer
  // holds it, what lies on or past the far plane the sky.
  const auto make_frame = [&](std::span<const Box> boxes, float elevation, float azimuth, float far_plane) {
    const float up = elevation * 3.14159265f / 180.f;
    const float aside = azimuth * 3.14159265f / 180.f;
    Frame frame = MakeFrame(WIDTH, HEIGHT, boxes, {-std::cos(up) * std::sin(aside), -std::sin(up), -std::cos(up) * std::cos(aside)}, 0.f, TILT, far_plane);
    CHECK(-frame.sun[1] > std::sin(1.f * 3.14159265f / 180.f));
    for (size_t pixel = 0; pixel < frame.picture.depth.size(); ++pixel) {
      float& depth = frame.picture.depth[pixel];
      depth = std::min(static_cast<float>(std::round(static_cast<double>(depth) * 16777215.0) / 16777215.0), 1.f);
      if (depth == 1.f) frame.picture.hit[pixel] = -2;
    }
    frame.depth = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, frame.picture.depth.data(), WIDTH * 4);
    return frame;
  };
  std::array<float, 2> light = {};
  const auto march = [&](const Frame& frame, float samples, const Tiers& form, ID3D11ComputeShader* setup = nullptr) {
    sss::Settings settings = Defaults();
    settings.samples = samples;
    REQUIRE(sss::internal::Prepare(device.Get(), WIDTH, HEIGHT));
    const ComPtr<ID3D11ComputeShader> module_setup = objects.setup;
    objects.bend = form[0];
    objects.bend_short = form[1];
    if (setup != nullptr) objects.setup = setup;
    RunFrame(frame, settings);
    objects.setup = module_setup;
    const auto parameters = ReadBuffer<float>(objects.parameters.Get());
    light = {parameters[0], parameters[1]};
    return ReadView<uint8_t>(objects.occlusion_srv.Get());
  };
  const auto ray_traced = [](const Frame& frame, std::span<const Box> boxes) {
    const Vector to_sun = {-frame.sun[0], -frame.sun[1], -frame.sun[2]};
    std::vector<uint8_t> shadowed(frame.picture.hit.size());
    for (size_t pixel = 0; pixel < shadowed.size(); ++pixel) {
      float distance = 0.f;
      shadowed[pixel] = (frame.picture.hit[pixel] == -1 && Occluder(boxes, frame.picture.position[pixel], to_sun, 1e30f, &distance) >= 0) ? 1 : 0;
    }
    return shadowed;
  };
  // Shares of the ground's pixels in percent: shadow over 0.1 on lit ground, the occlusion's mean and its mean change from a
  // row to the next; of the truly shadowed ones, found (over a half) and faint (0.1 to a half).
  struct Shares {
    double wrong = 0.0;
    double darkened = 0.0;
    double rows = 0.0;
    double shadowed = 0.0;
    double found = 0.0;
    double faint = 0.0;
  };
  const auto measure = [&](const Frame& frame, const std::vector<uint8_t>& truth, const std::vector<uint8_t>& occlusion) {
    size_t ground = 0;
    size_t pairs = 0;
    size_t lit = 0;
    Shares shares;
    for (size_t pixel = 0; pixel < occlusion.size(); ++pixel) {
      if (frame.picture.hit[pixel] != -1) continue;
      ++ground;
      const double value = occlusion[pixel] / 255.0;
      shares.darkened += value;
      if (truth[pixel] == 0) {
        ++lit;
        shares.wrong += (value > 0.1) ? 1.0 : 0.0;
      } else {
        shares.shadowed += 1.0;
        shares.found += (value > 0.5) ? 1.0 : 0.0;
        shares.faint += (value > 0.1 && value <= 0.5) ? 1.0 : 0.0;
      }
      const size_t below = pixel + WIDTH;
      if (below < occlusion.size() && frame.picture.hit[below] == -1) {
        ++pairs;
        shares.rows += std::abs(value - (occlusion[below] / 255.0));
      }
    }
    REQUIRE(ground > 100000 && pairs > 0);
    const auto percent = [](double sum, double of) { return (of > 0.0) ? 100.0 * sum / of : 0.0; };
    return Shares{.wrong = percent(shares.wrong, static_cast<double>(lit)),
                  .darkened = percent(shares.darkened, static_cast<double>(ground)),
                  .rows = percent(shares.rows, static_cast<double>(pairs)),
                  .shadowed = percent(shares.shadowed, static_cast<double>(ground)),
                  .found = percent(shares.found, shares.shadowed),
                  .faint = percent(shares.faint, shares.shadowed)};
  };
  // The surface pixels nearer than `within` of the far plane's distance, beyond the near-light rest, where `a` and `b` differ.
  const auto apart = [&](const Frame& frame, const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, float within) {
    size_t count = 0;
    for (size_t pixel = 0; pixel < a.size(); ++pixel) {
      if (a[pixel] == b[pixel] || frame.picture.hit[pixel] == -2) continue;
      const float x = static_cast<float>(pixel % WIDTH) + 0.5f - light[0];
      const float y = static_cast<float>(pixel / WIDTH) + 0.5f - light[1];
      if (std::max(std::abs(x), std::abs(y)) <= 138.f) continue;
      count += (Project(frame.camera, frame.picture.position[pixel])[3] < within) ? 1 : 0;
    }
    return count;
  };
  const auto print = [&](const char* scene, float samples, const char* form, const Shares& shares) {
    std::printf("   %s, Length %.0f, %-28s wrong on lit ground %6.3f%%, row to row %6.3f, darkened %6.3f%%; of the true shadow (%.0f%% of the ground) "
                "found %.1f%%, faint %.1f%%\n",
                scene, samples, form, shares.wrong, shares.rows, shares.darkened, shares.shadowed, shares.found, shares.faint);
  };
  const auto b2 = [](const Shares& form, const Shares& before) { return form.wrong <= before.wrong + 0.1 && form.rows <= before.rows + 0.05; };

  enum class Kind17 { OPEN, WALL, HILL, CAMPAIGN_MAP };
  struct Scene {
    const char* name;
    std::vector<Box> boxes;
    float elevation;
    float azimuth;
    float far_plane;
    Kind17 kind;
  };
  const auto slab = [](float z, float height) { return std::vector<Box>{{.low = {-1000.f, -2.f, z}, .high = {1000.f, height - 2.f, z + 0.3f}}}; };
  const std::vector<Scene> scenes = {{"land, open, sun 8", {}, 8.f, 0.f, LAND, Kind17::OPEN},
                                     {"land, open, sun 15", {}, 15.f, 0.f, LAND, Kind17::OPEN},
                                     {"land, open, sun 8 off the screen", {}, 8.f, 60.f, LAND, Kind17::OPEN},
                                     {"sea, open, sun 8", {}, 8.f, 0.f, SEA, Kind17::OPEN},
                                     {"wall 1.2 m at 12 m, sun 8", slab(12.f, 1.2f), 8.f, 0.f, LAND, Kind17::WALL},
                                     {"hill 6 m at 60 m, sun 3.2", slab(60.f, 6.f), 3.2f, 0.f, LAND, Kind17::HILL},
                                     {"hill 20 m at 200 m, sun 3.2", slab(200.f, 20.f), 3.2f, 0.f, LAND, Kind17::HILL},
                                     {"hill 20 m at 200 m, sun 6", slab(200.f, 20.f), 6.f, 0.f, LAND, Kind17::HILL},
                                     {"campaign, backdrop at 37.7 m, sun 8", slab(37.7f, 30.f), 8.f, 0.f, CAMPAIGN, Kind17::CAMPAIGN_MAP}};
  const auto light1_setup = LoadCso((folder / "light1_sss_setup.cso").string());
  for (const Scene& scene : scenes) {
    const Frame frame = make_frame(scene.boxes, scene.elevation, scene.azimuth, scene.far_plane);
    const auto truth = ray_traced(frame, scene.boxes);
    for (const float samples : {240.f, 480.f, 960.f, 1920.f}) {
      const auto before = march(frame, samples, form_s);
      const auto shipped = march(frame, samples, form_c);
      const Shares s = measure(frame, truth, before);
      const Shares c = measure(frame, truth, shipped);
      const Shares n = measure(frame, truth, march(frame, samples, form_n));
      const Shares p = measure(frame, truth, march(frame, samples, form_p));
      print(scene.name, samples, "S 0.5, far casts", s);
      print(scene.name, samples, "C 0.5 (shipped)", c);
      print(scene.name, samples, "N 0", n);
      print(scene.name, samples, "P 0, far casts", p);
      const size_t near_apart = apart(frame, before, shipped, 0.3f * scene.far_plane);
      const size_t all_apart = apart(frame, before, shipped, 1e30f);
      std::printf("   B1 C against S: %zu pixels apart nearer than 0.3 of the far plane (bar 0), %zu in all; light at (%.0f, %.0f)\n", near_apart, all_apart,
                  light[0], light[1]);
      CHECK(near_apart == 0);
      switch (scene.kind) {
        case Kind17::OPEN:
          CHECK(b2(c, s));
          CHECK(b2(n, s));
          if (samples == 1920.f && scene.far_plane == LAND && scene.azimuth == 0.f) CHECK(p.wrong >= s.wrong + 0.5);  // B3, CONTROL
          break;
        case Kind17::WALL:
          CHECK(n.found >= s.found);
          if (samples == 1920.f) CHECK(n.found >= 95.0);
          break;
        case Kind17::CAMPAIGN_MAP: {
          CHECK(c.darkened <= 0.1);
          CHECK(n.darkened <= 0.1);
          if (samples != 1920.f) break;
          const Shares no_border = measure(frame, truth, march(frame, samples, load("no_border_s5_sss_bend")));
          const Shares no_border_0 = measure(frame, truth, march(frame, samples, load("no_border_s0_sss_bend")));
          const Shares light1 = measure(frame, truth, march(frame, samples, form_n, light1_setup.Get()));
          print(scene.name, samples, "FAULT no border, 0.5", no_border);
          print(scene.name, samples, "FAULT no border, 0", no_border_0);
          print(scene.name, samples, "FAULT the light's depth 1", light1);
          CHECK(no_border.darkened > 0.1);
          CHECK(no_border_0.darkened > 0.1);
          CHECK(light1.darkened > 0.1);
          break;
        }
        case Kind17::HILL: break;
      }
      if (&scene != scenes.data()) continue;
      // Without FarFade (Shogun 2's march): the sky's compare alone.
      const Shares nofade_s = measure(frame, truth, march(frame, samples, load("nofade_casts_s5_sss_bend")));
      const Shares nofade_n = measure(frame, truth, march(frame, samples, load("nofade_s0_sss_bend")));
      const Shares near_plane = measure(frame, truth, march(frame, samples, load("near_plane_s0_sss_bend")));
      print(scene.name, samples, "no FarFade, 0.5, far casts", nofade_s);
      print(scene.name, samples, "no FarFade, 0", nofade_n);
      print(scene.name, samples, "FAULT asks the near plane", near_plane);
      CHECK(b2(nofade_n, nofade_s));
      if (samples == 1920.f) CHECK(!b2(near_plane, nofade_s));
      // Softer's march (numbers).
      std::array<std::vector<uint8_t>, 2> softer;
      for (size_t side = 0; side < softer.size(); ++side) {
        const Tiers find = load(side == 0 ? "casts_s5_sss_bend_extended_find" : "s5_sss_bend_extended_find");
        REQUIRE(sss::internal::Prepare(device.Get(), WIDTH, HEIGHT));
        objects.bend_extended[2] = find[0];
        objects.bend_extended_short[2] = find[1];
        sss::Settings settings = Defaults();
        settings.samples = samples;
        settings.sun_disk = 0.5f;
        RunFrame(frame, settings);
        softer[side] = ReadView<uint8_t>(objects.occlusion_srv.Get());
      }
      std::printf("   Softer's march with the cure against without (numbers): %zu pixels apart nearer than 0.3 of the far plane, %zu in all\n",
                  apart(frame, softer[0], softer[1], 0.3f * scene.far_plane), apart(frame, softer[0], softer[1], 1e30f));
    }
  }

  // B9: below 100% the march is another form (*_steps: a grid pass reads what the read loop stored), so the cure is held there
  // too. The campaign map at 1920 x 1080 in the picture's top-left, as DLSS renders it.
  {
    constexpr UINT RENDER_WIDTH = WIDTH / 2;
    constexpr UINT RENDER_HEIGHT = HEIGHT / 2;
    constexpr float UP = 8.f * 3.14159265f / 180.f;
    const Vector sun = {0.f, -std::sin(UP), -std::cos(UP)};
    const std::vector<Box> backdrop = slab(37.7f, 30.f);
    const Frame render = MakeFrame(RENDER_WIDTH, RENDER_HEIGHT, backdrop, sun, 0.f, TILT, CAMPAIGN);
    Frame display = MakeFrame(WIDTH, HEIGHT, {}, sun, 0.f, TILT, CAMPAIGN);
    std::vector<float> depth(static_cast<size_t>(WIDTH) * HEIGHT, 1.f);
    for (UINT y = 0; y < RENDER_HEIGHT; ++y) {
      std::copy_n(render.picture.depth.begin() + (y * RENDER_WIDTH), RENDER_WIDTH, depth.begin() + (y * WIDTH));
    }
    display.depth = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, depth.data(), WIDTH * 4);
    display.camera_constants = render.camera_constants;
    const auto darkened = [&](const char* name) {
      const Tiers form = load(name);
      REQUIRE(sss::internal::Prepare(device.Get(), WIDTH, HEIGHT));
      objects.bend_steps = form[0];
      objects.bend_steps_short = form[1];
      sss::Settings settings = Defaults();
      settings.samples = 1920.f;
      twattila::frame_history::render_width = RENDER_WIDTH;
      twattila::frame_history::render_height = RENDER_HEIGHT;
      RunFrame(display, settings);
      twattila::frame_history::render_width = 0;
      twattila::frame_history::render_height = 0;
      const auto occlusion = ReadView<uint8_t>(objects.occlusion_srv.Get());
      double sum = 0.0;
      size_t ground = 0;
      for (UINT y = 0; y < RENDER_HEIGHT; ++y) {
        for (UINT x = 0; x < RENDER_WIDTH; ++x) {
          if (render.picture.hit[(static_cast<size_t>(y) * RENDER_WIDTH) + x] != -1) continue;
          ++ground;
          sum += occlusion[(static_cast<size_t>(y) * WIDTH) + x] / 255.0;
        }
      }
      REQUIRE(ground > 100000);
      return 100.0 * sum / static_cast<double>(ground);
    };
    const double casting = darkened("casts_s5_sss_bend_steps");
    const double cured = darkened("s5_sss_bend_steps");
    std::printf("   B9 campaign at 50%% render scale, Length 1920: ground darkened %.3f%% (bar: a quarter of the next), CONTROL the far plane casting %.3f%%\n", cured,
                casting);
    CHECK(casting > 0.5);
    CHECK(cured <= 0.25 * casting);
  }

  // B6 and B7: case 14's box scene, the sun behind the camera; its 32 torches.
  {
    const std::vector<Box> boxes = SkipBoxScene();
    const Frame frame = make_frame(boxes, 30.f, 215.f, LAND);
    for (const float samples : {240.f, 1920.f}) {
      const auto s = march(frame, samples, form_s);
      const auto dark = std::ranges::count_if(s, [](uint8_t value) { return value > 127; });
      const std::array<size_t, 3> others = {apart(frame, march(frame, samples, form_c), s, 1e30f), apart(frame, march(frame, samples, form_n), s, 1e30f),
                                            apart(frame, march(frame, samples, form_p), s, 1e30f)};
      std::printf("   B6 the sun behind the camera, Length %.0f: %td pixels shadowed; apart from S: C %zu, N %zu, P %zu (bar 0)\n", samples, dark, others[0],
                  others[1], others[2]);
      CHECK(dark > 1000);
      CHECK(others[0] == 0 && others[1] == 0 && others[2] == 0);
    }
    const std::vector<LightInstance> torches = SkipTorches();
    for (const float samples : {480.f, 1920.f}) {
      std::array<std::vector<uint32_t>, 2> lit;
      for (size_t side = 0; side < lit.size(); ++side) {
        const Tiers march_form = load(side == 0 ? "casts_s5_sss_bend_lights" : "s5_sss_bend_lights");
        use_light_forms = [&] {
          objects.lights.forms[0] = march_form[0];
          objects.lights.forms[4] = march_form[1];
        };
        sss::Settings settings = Defaults();
        settings.samples = samples;
        REQUIRE(LightFrames(frame, std::span<const LightInstance>(torches), 32, 0.f, 0, settings));
        lit[side] = ReadView<uint32_t>(objects.lights.mask_uav.Get());
      }
      use_light_forms = nullptr;
      size_t bits_apart = 0;
      size_t shadowed = 0;
      for (size_t pixel = 0; pixel < lit[0].size(); ++pixel) {
        bits_apart += (lit[0][pixel] != lit[1][pixel]) ? 1 : 0;
        shadowed += (lit[0][pixel] != UINT32_MAX) ? 1 : 0;
      }
      std::printf("   B7 32 torches, Length %.0f: %zu pixels with a torch's shadow, %zu with other bits with the cure (bar 0)\n", samples, shadowed, bits_apart);
      CHECK(shadowed > 1000);
      CHECK(bits_apart == 0);
    }
  }
  objects = {};
}

// 19. No pixel without a ray (R-2922) on the hardware GPU at 3840 x 2160: sss_dispatch.hlsli's list against Bend's own,
// which rounded the light's pixel where the rays cut it off, and left no room for a ray's lean between two of its blocks: with
// the light just outside the picture a whole outermost line of pixels could stay without one. A frame of ground alone
// (no sky: its pixels are not marched), the sun's point at four places outside; every writer's writes counted (dwall_). Bars:
// each surface pixel written by the add-on's list, there and with case 16's two suns (but the light's own pixel). PLANTED
// FAULTS (must fail): Bend's list (list1_; over 1000 pixels at the first two places), no room (list2_; over 100 at the
// fourth), no cut (list3_; over 500 at the first). A pixel written once by either list has the same occlusion. A torch left
// of the picture whose reach comes into it: every pixel of its rectangle; Bend's list leaves its last column out (over 100).
static void TestRim(const std::string& before_folder) {
  std::printf("19. no pixel without a ray, on the hardware GPU at 3840 x 2160\n");
  REQUIRE(sizeof(void*) == 8);
  MakeDevice();
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  constexpr size_t PIXELS = static_cast<size_t>(WIDTH) * HEIGHT;
  const auto before = std::filesystem::path(before_folder);
  const auto forms = before.parent_path() / "r621_cso";
  const auto load = [](const std::filesystem::path& path) { return LoadCso(path.string()); };
  const std::array<ComPtr<ID3D11ComputeShader>, 3> lists = {load(before / "list1_sss_setup.cso"), load(before / "list2_sss_setup.cso"),
                                                            load(before / "list3_sss_setup.cso")};
  const bool embeds = std::ranges::equal(__sss_setup, ReadFile((before.parent_path() / "after_cso" / "sss_setup.cso").string()));
  std::printf("   the module's embedded sss_setup is this tree's: %s\n", embeds ? "yes" : "NO (rebuild twattila-shaders)");
  CHECK(embeds);
  auto& objects = sss::internal::runtime.objects;
  const CounterBuffer counters = MakeCounterBuffer(16 + (4 * static_cast<UINT>(PIXELS)));
  const auto totals = [&](auto work) {
    const auto words = TestWords(counters, work);
    std::vector<uint32_t> written(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      for (size_t word = 0; word < 4; ++word) {
        const uint32_t pair = words[16 + (4 * pixel) + word];
        written[pixel] += (pair & 0xFFFFu) + (pair >> 16);
      }
    }
    return written;
  };
  // A frame with sss_setup `setup` (null: the module's) and the march `bend`, its short tier `bend_short`.
  const auto run = [&](const Frame& frame, ID3D11ComputeShader* setup, const ComPtr<ID3D11ComputeShader>& bend, const ComPtr<ID3D11ComputeShader>& bend_short) {
    REQUIRE(sss::internal::Prepare(device.Get(), WIDTH, HEIGHT));
    const ComPtr<ID3D11ComputeShader> module_setup = objects.setup;
    if (setup != nullptr) objects.setup = setup;
    objects.bend = bend;
    objects.bend_short = bend_short;
    RunFrame(frame, Defaults());
    objects.setup = module_setup;
  };
  const auto every_writer = load(forms / "dwall_sss_bend.cso");
  const auto every_writer_short = load(forms / "dwall_sss_bend_short.cso");
  const auto shipped = load(forms / "own_sss_bend.cso");
  const auto shipped_short = load(forms / "own_sss_bend_short.cso");

  struct Place {
    const char* name;
    float x;
    float y;
    float tilt;
    bool boxes;
    std::array<size_t, 3> least;  // the planted lists' pixels without a ray, more than these (0: numbers only)
  };
  constexpr std::array<Place, 6> PLACES = {{{"1.2 px left", -1.000625f, 0.199815f, 75.f, false, {1000, 0, 500}},
                                            {"65.2 px left", -1.033958f, 0.199815f, 75.f, false, {1000, 0, 0}},
                                            {"63.7 px right", 1.033177f, 0.199815f, 75.f, false, {}},
                                            {"127.2 px above", -0.199896f, 1.117778f, 75.f, false, {0, 100, 0}},
                                            {"case 16's sun far right", 3.f, 0.2f, 25.f, true, {}},
                                            {"case 16's sun in view", 0.1f, 0.3f, 25.f, true, {}}}};
  const std::vector<Box> box_scene = SkipBoxScene();
  for (const Place& place : PLACES) {
    const Camera camera = MakeCamera(WIDTH, HEIGHT, place.tilt);
    const Frame frame = MakeFrame(WIDTH, HEIGHT, place.boxes ? std::span<const Box>(box_scene) : std::span<const Box>(), SunAt(camera, place.x, place.y, false),
                                  0.f, place.tilt);
    const auto sky = static_cast<size_t>(std::ranges::count(frame.picture.hit, -2));
    CHECK(place.boxes || sky == 0);
    // The light's place wanted, and as sss_setup gives it: within 0.1 px, or the place tests nothing.
    const std::array<float, 2> wanted = {(place.x + 1.f) * 0.5f * WIDTH, (1.f - place.y) * 0.5f * HEIGHT};
    std::array<float, 2> light = {};
    const auto without_ray = [&](ID3D11ComputeShader* setup, std::vector<uint32_t>* written) {
      *written = totals([&] { run(frame, setup, every_writer, every_writer_short); });
      const auto parameters = ReadBuffer<float>(objects.parameters.Get());
      light = {parameters[0], parameters[1]};
      size_t count = 0;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const bool own = static_cast<float>(pixel % WIDTH) == std::floor(light[0]) && static_cast<float>(pixel / WIDTH) == std::floor(light[1]);
        count += ((*written)[pixel] == 0 && frame.picture.hit[pixel] != -2 && !own) ? 1 : 0;
      }
      return count;
    };
    std::vector<uint32_t> written;
    std::vector<uint32_t> bend_written;
    std::vector<uint32_t> ignored;
    const size_t ours = without_ray(nullptr, &written);
    const std::array<size_t, 3> planted = {without_ray(lists[0].Get(), &bend_written), without_ray(lists[1].Get(), &ignored), without_ray(lists[2].Get(), &ignored)};
    run(frame, nullptr, shipped, shipped_short);
    const auto occlusion = ReadView<uint8_t>(objects.occlusion_srv.Get());
    run(frame, lists[0].Get(), shipped, shipped_short);
    const auto bend_occlusion = ReadView<uint8_t>(objects.occlusion_srv.Get());
    size_t once_apart = 0;
    size_t apart = 0;
    size_t twice = 0;
    size_t bend_twice = 0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      twice += (written[pixel] > 1) ? 1 : 0;
      bend_twice += (bend_written[pixel] > 1) ? 1 : 0;
      if (occlusion[pixel] == bend_occlusion[pixel]) continue;
      ++apart;
      once_apart += (written[pixel] == 1 && bend_written[pixel] == 1) ? 1 : 0;
    }
    std::printf("   sun %s: light at (%.3f, %.3f), %zu sky pixels; surface pixels without a ray: the add-on's list %zu (bar 0); PLANTED Bend's %zu, no room "
                "%zu, no cut %zu; written more than once %zu (Bend's list %zu); occlusion apart from Bend's list's in %zu pixels, %zu of them written once by "
                "both (bar 0)\n",
                place.name, light[0], light[1], sky, ours, planted[0], planted[1], planted[2], twice, bend_twice, apart, once_apart);
    CHECK(std::abs(light[0] - wanted[0]) < 0.1f && std::abs(light[1] - wanted[1]) < 0.1f);
    CHECK(ours == 0);
    CHECK(once_apart == 0);
    for (size_t list = 0; list < planted.size(); ++list) CHECK(place.least[list] == 0 || planted[list] > place.least[list]);
  }

  // A torch 65.2 px left of the picture, 3 m ahead, its reach 0.3 m; the torch march every writer's extended form (the light
  // mode writes each pixel its waves meet; its writes counted, the sun's march's not).
  {
    constexpr float TILT = 75.f;
    constexpr float DISTANCE = 3.f;
    constexpr float REACH = 0.3f;
    const Camera camera = MakeCamera(WIDTH, HEIGHT, TILT);
    const Frame frame = MakeFrame(WIDTH, HEIGHT, {}, BOX_SUN, 0.f, TILT);
    const Vector view = {((-65.2f / WIDTH * 2.f) - 1.f) * TAN_HALF_Y * WIDTH / HEIGHT * DISTANCE, 0.199815f * TAN_HALF_Y * DISTANCE, DISTANCE};
    LightInstance torch = {.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {0.f, 0.f, 0.f, REACH}};
    for (int j = 0; j < 3; ++j) torch.light[j] = (view[0] * camera.view[j][0]) + (view[1] * camera.view[j][1]) + (view[2] * camera.view[j][2]);
    // The rectangle its reach covers as sss_lights makes it: its box's corners and a pixel round them.
    std::array<float, 2> low = {1e30f, 1e30f};
    std::array<float, 2> high = {-1e30f, -1e30f};
    for (int corner = 0; corner < 8; ++corner) {
      const auto clip = Project(camera, {torch.light[0] + ((corner & 1) != 0 ? REACH : -REACH), torch.light[1] + ((corner & 2) != 0 ? REACH : -REACH),
                                         torch.light[2] + ((corner & 4) != 0 ? REACH : -REACH)});
      const std::array<float, 2> pixel = {((clip[0] / clip[3] * 0.5f) + 0.5f) * WIDTH, (0.5f - (clip[1] / clip[3] * 0.5f)) * HEIGHT};
      for (int axis = 0; axis < 2; ++axis) {
        low[axis] = std::min(low[axis], pixel[axis]);
        high[axis] = std::max(high[axis], pixel[axis]);
      }
    }
    const auto edge = [](float value, UINT size) { return static_cast<UINT>(std::clamp(value, 0.f, static_cast<float>(size))); };
    const std::array<UINT, 4> inside = {edge(std::floor(low[0]) - 1.f, WIDTH), edge(std::floor(low[1]) - 1.f, HEIGHT), edge(std::ceil(high[0]) + 1.f, WIDTH),
                                        edge(std::ceil(high[1]) + 1.f, HEIGHT)};
    REQUIRE(inside[0] == 0 && inside[2] > 100 && inside[3] > inside[1] + 100);
    const auto every_light_writer = load(forms / "dwall_sss_bend_extended.cso");
    const auto every_light_writer_short = load(forms / "dwall_sss_bend_extended_short.cso");
    const auto torch_without_ray = [&](const ComPtr<ID3D11ComputeShader>& pick) {
      use_light_forms = [&] {
        objects.bend_extended[0] = every_light_writer;
        objects.bend_extended_short[0] = every_light_writer_short;
        UseTodayLightForms();
        if (pick) objects.lights.shader = pick;
      };
      const auto written = totals([&] { REQUIRE(LightFrames(frame, std::span<const LightInstance>(&torch, 1), 4)); });
      use_light_forms = nullptr;
      size_t count = 0;
      for (UINT y = inside[1]; y < inside[3]; ++y) {
        for (UINT x = inside[0]; x < inside[2]; ++x) count += (written[(static_cast<size_t>(y) * WIDTH) + x] == 0) ? 1 : 0;
      }
      return count;
    };
    REQUIRE(sss::internal::Prepare(device.Get(), WIDTH, HEIGHT));
    const size_t ours = torch_without_ray(nullptr);
    const auto coordinate = ReadBuffer<std::array<float, 4>>(objects.lights.coordinates.Get())[0];
    const size_t planted = torch_without_ray(load(before / "list1_sss_lights_reach.cso"));
    std::printf("   a torch at (%.3f, %.3f), its rectangle to (%u, %u): pixels without a ray: the add-on's list %zu (bar 0), PLANTED Bend's %zu\n", coordinate[0],
                coordinate[1], inside[2], inside[3], ours, planted);
    CHECK(std::abs(coordinate[0] + 65.2f) < 0.1f);
    CHECK(ours == 0);
    CHECK(planted > 100);
  }
  objects = {};
}
#endif

// ---- --time -----------------------------------------------------------------------------------------------------------

// The median GPU time (ms) of `work` over 30 frames, after 5 to warm up.
template <typename Work>
static double GpuMilliseconds(Work work) {
  ComPtr<ID3D11Query> disjoint;
  ComPtr<ID3D11Query> start;
  ComPtr<ID3D11Query> end;
  const D3D11_QUERY_DESC disjoint_desc = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
  const D3D11_QUERY_DESC stamp_desc = {D3D11_QUERY_TIMESTAMP, 0};
  REQUIRE(SUCCEEDED(device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateQuery(&stamp_desc, start.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateQuery(&stamp_desc, end.GetAddressOf())));
  std::vector<double> times;
  for (int frame = 0; frame < 35; ++frame) {
    context->Begin(disjoint.Get());
    context->End(start.Get());
    work();
    context->End(end.Get());
    context->End(disjoint.Get());
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT frequency = {};
    while (context->GetData(disjoint.Get(), &frequency, sizeof(frequency), 0) != S_OK) {
    }
    UINT64 begin_time = 0;
    UINT64 end_time = 0;
    while (context->GetData(start.Get(), &begin_time, sizeof(begin_time), 0) != S_OK) {
    }
    while (context->GetData(end.Get(), &end_time, sizeof(end_time), 0) != S_OK) {
    }
    if (frame >= 5 && !frequency.Disjoint) times.push_back(static_cast<double>(end_time - begin_time) * 1000.0 / static_cast<double>(frequency.Frequency));
  }
  std::ranges::sort(times);
  return times.empty() ? -1.0 : times[times.size() / 2];
}

static void Time(const std::string& before) {
  std::printf("--time: the hardware GPU at 3840 x 2160\n");
  MakeDevice();
  const std::array<Box, 4> boxes = {{
      {.low = {-2.f, -2.f, 14.f}, .high = {2.f, 1.f, 18.f}},
      {.low = {-6.f, -2.f, 20.f}, .high = {6.f, 0.f, 22.f}},
      {.low = {3.f, -2.f, 10.f}, .high = {3.2f, 2.f, 10.2f}},
      {.low = {-4.f, -0.6f, 11.f}, .high = {-2.f, 1.4f, 11.05f}, .kind = Kind::THIN, .albedo = {0.8f, 0.1f, 0.1f}},
  }};
  const Frame frame = MakeFrame(3840, 2160, boxes, {0.25f, -0.55f, -0.8f});
  sss::internal::runtime.albedo_power = 2.f;
  struct Row {
    std::string name;
    sss::Settings settings;
    bool thin;
    size_t full;  // its row at Full Resolution
  };
  sss::Settings base = Defaults();
  sss::Settings auto_thickness = base;
  auto_thickness.auto_thickness = true;
  sss::Settings banners = base;
  banners.thin_light = 0.35f;
  sss::Settings coloured = banners;
  coloured.coloured = true;
  sss::Settings softer = base;
  softer.sun_disk = 0.5f;
  sss::Settings softness = base;
  softness.softness = 2.f;
  std::vector<Row> rows = {{"rows off", base, false, 0},
                           {"Softness 2 px (today's blur)", softness, false, 1},
                           {"Auto Thickness", auto_thickness, false, 2},
                           {"Light Through Banners", banners, true, 3},
                           {"+ Coloured Shadows", coloured, true, 4},
                           {"Softer Away from the Caster 0.5", softer, false, 5}};
#ifndef SSS_ROW_BEFORE
  // Resolution (Experimental) below Full: rows off, + Coloured Shadows and Softer, each also against its row at Full.
  for (const auto& [label, resolution] : {std::pair{"3/4", 0.75f}, std::pair{"1/2", 0.5f}, std::pair{"1/4", 0.25f}}) {
    for (const size_t full : {0u, 4u, 5u}) {
      Row row = rows[full];
      row.name = "Resolution " + std::string(label) + ": " + rows[full].name;
      row.settings.resolution = resolution;
      rows.push_back(row);
    }
  }
#endif
  std::vector<double> times;
  for (const auto& row : rows) {
    times.push_back(GpuMilliseconds([&] { RunFrame(frame, row.settings, row.thin); }));
    std::printf("   %-52s %.3f ms (%+.3f)", row.name.c_str(), times.back(), times.back() - times[0]);
    if (row.full + 1 != times.size()) std::printf(", %+.3f against Full", times.back() - times[row.full]);
    std::printf("\n");
  }
  // O-SS5 (G1, plan_1117 designs\sss_scale_thickness.md): sss_bend below 100% render scale, the render's depth in the
  // top-left of the 3840 x 2160 screen's (as the DLSS addon draws it), A' (screen steps, the add-on's) against C (the form
  // before O-SS5: bc423ef9d's sss_bend a sample a render pixel, samples x share, thickness / share), plain and with
  // Softer Away from the Caster (the extended find variant). At 100% both are Bend's (the strict gate: within 1%).
  {
    const auto load = [&](const char* name) {
      const auto code = ReadFile(before + "\\" + name + ".cso");
      REQUIRE(!code.empty());
      ComPtr<ID3D11ComputeShader> shader;
      REQUIRE(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf())));
      return shader;
    };
    const ComPtr<ID3D11ComputeShader> today = load("sss_bend_bc423ef9d");
    const ComPtr<ID3D11ComputeShader> today_find = load("sss_bend_extended_find_bc423ef9d");
    // apd_ O2 (designs\sss_aprime_cheaper.md): the module's steps shaders are O2 (one shared screen grid); today's A'
    // (5c2c5042f, every lane its own samples) a third column. A fourth, numbers for ATN where the folder holds them
    // (o2_'s G1 job compiles them from a scratch copy): O2 with 2304 groupshared slots (18 KB).
    const ComPtr<ID3D11ComputeShader> aprime = load("sss_bend_steps_5c2c5042f");
    const ComPtr<ID3D11ComputeShader> aprime_find = load("sss_bend_extended_find_steps_5c2c5042f");
    const auto load_optional = [&](const char* name) {
      ComPtr<ID3D11ComputeShader> shader;
      const auto code = ReadFile(before + "\\" + name + ".cso");
      if (!code.empty()) REQUIRE(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf())));
      return shader;
    };
    const ComPtr<ID3D11ComputeShader> slots_2304 = load_optional("sss_bend_steps_2304");
    const ComPtr<ID3D11ComputeShader> slots_2304_find = load_optional("sss_bend_extended_find_steps_2304");
    auto& objects = sss::internal::runtime.objects;
    // The add-on's shares at 4K: 2/3 and 1/3 exact (2560, 1280), and the rows G1 had (66.7% and 33.3%: 2561, 1279).
    struct TimeShare {
      const char* name;
      UINT width;
      UINT height;
    };
    for (const TimeShare& share : {TimeShare{"100%", 3840, 2160}, TimeShare{"66.7%", 2561, 1441}, TimeShare{"2/3", 2560, 1440}, TimeShare{"58%", 2227, 1253},
                                   TimeShare{"50%", 1920, 1080}, TimeShare{"33.3%", 1279, 719}, TimeShare{"1/3", 1280, 720}}) {
      const UINT w = share.width;
      const UINT h = share.height;
      const Frame render = MakeFrame(w, h, boxes, {0.25f, -0.55f, -0.8f});
      Frame display = MakeFrame(3840, 2160, {}, render.sun);
      std::vector<float> depth(3840 * 2160, 1.f);
      for (UINT y = 0; y < h; ++y) std::copy_n(render.picture.depth.begin() + (y * w), w, depth.begin() + (y * 3840));
      display.depth = MakeTexture(3840, 2160, DXGI_FORMAT_R32_FLOAT, depth.data(), 3840 * 4);
      display.camera_constants = render.camera_constants;
      display.lighting = render.lighting;
      twattila::frame_history::render_width = (w != 3840) ? w : 0;
      twattila::frame_history::render_height = (w != 3840) ? h : 0;
      for (const auto* row : {&base, &softer}) {
        const double ours = GpuMilliseconds([&] { RunFrame(display, *row); });
        const std::array<ComPtr<ID3D11ComputeShader>, 4> module_shaders = {objects.bend, objects.bend_steps, objects.bend_extended[2],
                                                                           objects.bend_extended_steps[2]};
        // S1: the *_short tier's too (BendShader picks either by the count).
        const std::array<ComPtr<ID3D11ComputeShader>, 4> module_short = {
            objects.bend_short, objects.bend_steps_short, objects.bend_extended_short[2],
            objects.bend_extended_steps_short[2]};
        // A form's shaders in the module's place (the 100% row's plain shaders stay: there the steps ones never run).
        const auto timed = [&](const ComPtr<ID3D11ComputeShader>& plain, const ComPtr<ID3D11ComputeShader>& find) {
          objects.bend_steps = objects.bend_steps_short = plain;
          objects.bend_extended_steps[2] = objects.bend_extended_steps_short[2] = find;
          const double milliseconds = GpuMilliseconds([&] { RunFrame(display, *row); });
          objects.bend_steps = module_shaders[1];
          objects.bend_extended_steps[2] = module_shaders[3];
          objects.bend_steps_short = module_short[1];
          objects.bend_extended_steps_short[2] = module_short[3];
          return milliseconds;
        };
        const double aprime_form = timed(aprime, aprime_find);
        const double slots_form = (slots_2304 != nullptr && slots_2304_find != nullptr) ? timed(slots_2304, slots_2304_find) : -1.0;
        objects.bend = objects.bend_steps = objects.bend_short = objects.bend_steps_short = today;
        objects.bend_extended[2] = objects.bend_extended_steps[2] = today_find;
        objects.bend_extended_short[2] = objects.bend_extended_steps_short[2] = today_find;
        sss::internal::scale_control = {.samples_by_share = true, .thickness_by_share = true};
        const double before_form = GpuMilliseconds([&] { RunFrame(display, *row); });
        sss::internal::scale_control = {};
        objects.bend = module_shaders[0];
        objects.bend_steps = module_shaders[1];
        objects.bend_extended[2] = module_shaders[2];
        objects.bend_extended_steps[2] = module_shaders[3];
        objects.bend_short = module_short[0];
        objects.bend_steps_short = module_short[1];
        objects.bend_extended_short[2] = module_short[2];
        objects.bend_extended_steps_short[2] = module_short[3];
        std::printf("   render scale %-5s (%4u px) %-11s O2 %.3f ms, today's A' %.3f ms, C %.3f ms (O2 / A' %.3f, O2 - C %+.3f)", share.name, w,
                    (row == &base) ? "plain" : "Softer 0.5", ours, aprime_form, before_form, ours / aprime_form, ours - before_form);
        if (slots_form >= 0.0) std::printf(", O2 2304 slots %.3f ms", slots_form);
        std::printf("\n");
      }
    }
    twattila::frame_history::render_width = 0;
    twattila::frame_history::render_height = 0;
  }
  // Torches: the frame's first light draw (the pick and the march over last frame's 16 lights), near (9 to 11 m: each
  // one's reach covers most of the screen) and at a battle's distance (40 to 60 m).
  for (const float distance : {9.f, 40.f}) {
    std::vector<LightInstance> torches;
    for (int index = 0; index < 16; ++index) {
      const float x = (-6.f + (0.8f * static_cast<float>(index))) * distance / 9.f;
      torches.push_back({.colour = {4.f, 2.f, 0.5f, 0.f}, .light = {x, -1.2f, distance + (static_cast<float>(index % 3) * distance / 9.f), 6.f}});
    }
    const auto buffer = MakeBuffer(static_cast<UINT>(torches.size() * sizeof(LightInstance)), D3D11_BIND_VERTEX_BUFFER, torches.data());
    const lights::Instances drawn = {.buffer = buffer.Get(), .first = 0, .count = 16, .stride = sizeof(LightInstance),
                                     .position = offsetof(LightInstance, light), .colour = offsetof(LightInstance, colour)};
    for (const uint32_t wanted : {4u, 8u, 16u}) {
      sss::Settings settings = base;
      settings.lights = wanted;
      RunFrame(frame, settings);
      lights::OnLightDraw(context.Get(), drawn);
      const double march = GpuMilliseconds([&] {
        ++sss::internal::runtime.frame;
        sss::internal::runtime.computed_frame = sss::internal::runtime.frame;
        lights::OnLightDraw(context.Get(), drawn);
      });
      std::printf("   Torch and Fire Shadows %2u, lights %2.0f m away: %.3f ms at the first light draw\n", wanted, distance, march);
    }
    if (distance == 40.f) {
      // CPU: a later light draw (its copy and the binds).
      const auto start = std::chrono::steady_clock::now();
      for (int repeat = 0; repeat < 1000; ++repeat) lights::OnLightDraw(context.Get(), drawn);
      const double light_draw = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / 1000.0;
      std::printf("   a later light draw: %.2f us CPU\n", light_draw);
    }
  }
  // A battle's light count (BattleLights: 4096 candidates in 128 draws): the first light draw with today's sss_lights and
  // with f6408aa1's.
  const auto battle = BattleLights();
  const auto battle_buffer = MakeBuffer(static_cast<UINT>(battle.size() * sizeof(LightInstance)), D3D11_BIND_VERTEX_BUFFER, battle.data());
  const auto old_bytes = ReadFile(before + "\\sss_lights_f6408aa1.cso");
  REQUIRE(!old_bytes.empty());
  for (const bool old : {false, true}) {
    if (old) REQUIRE(SUCCEEDED(device->CreateComputeShader(old_bytes.data(), old_bytes.size(), nullptr, sss::internal::runtime.objects.lights.shader.ReleaseAndGetAddressOf())));
    for (const uint32_t wanted : {8u, 32u}) {
      REQUIRE(LightFrames(frame, std::span<const LightInstance>(battle), wanted, 0.f, 40));
      const double first_draw = GpuMilliseconds([&] {
        ++sss::internal::runtime.frame;
        sss::internal::runtime.computed_frame = sss::internal::runtime.frame;
        for (size_t first = 0; first < battle.size(); first += 40) {
          lights::OnLightDraw(context.Get(), {.buffer = battle_buffer.Get(), .first = static_cast<UINT>(first * sizeof(LightInstance)), .count = 40,
                                              .stride = sizeof(LightInstance), .position = offsetof(LightInstance, light),
                                              .colour = offsetof(LightInstance, colour)});
        }
      });
      std::printf("   Torch and Fire Shadows %2u, %zu lights in %zu draws (%s sss_lights): %.3f ms a frame of light draws\n", wanted, battle.size(),
                  battle.size() / 40, old ? "f6408aa1's" : "today's", first_draw);
      if (old) continue;
      // Its parts: the draws' copies alone (no depth this frame: nothing picked or marched), the pick alone and the march
      // alone (each with the bindings OnLightDraw gives it, over the frame's records just made).
      const double copies = GpuMilliseconds([&] {
        ++sss::internal::runtime.frame;
        for (size_t first = 0; first < battle.size(); first += 40) {
          lights::OnLightDraw(context.Get(), {.buffer = battle_buffer.Get(), .first = static_cast<UINT>(first * sizeof(LightInstance)), .count = 40,
                                              .stride = sizeof(LightInstance), .position = offsetof(LightInstance, light),
                                              .colour = offsetof(LightInstance, colour)});
        }
      });
      REQUIRE(LightFrames(frame, std::span<const LightInstance>(battle), wanted, 0.f, 40));
      auto& objects = sss::internal::runtime.objects;
      auto& torch = objects.lights;
      const size_t last = 1 - torch.current;
      const double pick = GpuMilliseconds([&] {
        const sss::internal::ComputeState kept(context.Get());
        sss::internal::ComputeState::Bind(context.Get(), torch.shader.Get(), {torch.instances_srv[last].Get(), torch.draws_srv.Get()},
                                          {torch.dispatches_uav.Get(), torch.coordinates_uav.Get(), torch.arguments_uav.Get(), torch.list_uav.Get()},
                                          {torch.camera.Get(), nullptr, objects.settings.Get(), nullptr, torch.settings.Get()});
        context->Dispatch(1, 1, 1);
      });
      const double march = GpuMilliseconds([&] {
        const sss::internal::ComputeState kept(context.Get());
        sss::internal::ComputeState::Bind(context.Get(), objects.bend_extended[sss::internal::ExtendedVariant(false, false)].Get(),
                                          {objects.depth_srv.Get(), objects.parameters_srv.Get(), nullptr, nullptr, torch.dispatches_srv.Get(),
                                           torch.coordinates_srv.Get()},
                                          {nullptr, nullptr, nullptr, torch.mask_uav.Get()},
                                          {torch.camera.Get(), nullptr, objects.settings.Get(), torch.mode.Get(), torch.settings.Get()});
        context->CSSetSamplers(0, 1, objects.border.GetAddressOf());
        context->DispatchIndirect(torch.arguments.Get(), 0);
      });
      std::printf("      its parts: %zu copies %.3f ms, the pick %.3f ms, the march %.3f ms\n", battle.size() / 40, copies, pick, march);
    }
  }
}

// ---- 11. Screen steps (O-SS5) ---------------------------------------------------------------------------------------
// plan_1117 designs\sss_scale_thickness.md section 5. Each scene is traced at 960 x 540 (the reference: the 100% march)
// and at 67%, 50% and 33% into the top-left of the display's depth; a render pixel is compared with the reference at
// its centre's screen position. The A/A noise: the 100% march over a depth traced half a render pixel off (DLSS's
// jitter), against the reference. W2, W4 and W6-W8 look straight ahead at walls facing the camera: their depth has no
// step along the rays' minor axis, so Bend's minor-axis bias (the design's F7: a render texel's depth step, 1 / share of
// 100%'s; no fix, W10 numbers it) stays out of what they measure.

// Case 11's other shaders (run.ps1's csos): today's sss_bend and sss_bend_extended_find (bc423ef9d, before O-SS5: a
// sample a render pixel) and the module's with BEND_SSS_STEP_CONTROL 1 (nearest sub-samples), 2 (the near-light window
// in render pixels), 3 (the found caster in render steps), 4 (half a render pixel a sample at any scale), 5 (the grid
// pass's rounds from the first). apd_ O2 (round_notes designs\sss_aprime_cheaper.md: the module's steps shaders, one
// shared screen grid): A' as 5c2c5042f had it (every lane its own samples, `aprime`), the numbers its section 4 bounds.
struct StepShaders {
  ComPtr<ID3D11ComputeShader> today;
  ComPtr<ID3D11ComputeShader> today_find;
  ComPtr<ID3D11ComputeShader> nearest;
  ComPtr<ID3D11ComputeShader> render_window;
  ComPtr<ID3D11ComputeShader> render_find;
  ComPtr<ID3D11ComputeShader> half_step;
  ComPtr<ID3D11ComputeShader> ascending;
  ComPtr<ID3D11ComputeShader> aprime;
  ComPtr<ID3D11ComputeShader> aprime_find;
};

// A march's form: its plain and find shaders (null: the module's) and the host's scale control (the add-on's by default).
struct StepForm {
  ID3D11ComputeShader* plain = nullptr;
  ID3D11ComputeShader* find = nullptr;
  sss::internal::ScaleControl control = {};
};

constexpr UINT DISPLAY_W = 960;
constexpr UINT DISPLAY_H = 540;

struct StepResult {
  std::vector<uint8_t> occlusion;  // the render part's, row by row
  std::vector<uint16_t> penumbra;  // with Softer Away from the Caster
  std::array<float, 4> light = {};  // sss_setup's light coordinate (render pixels)
};

// A 960 x 540 picture's value at each render pixel's centre (w x h render).
static std::vector<uint8_t> AtRenderPixels(const std::vector<uint8_t>& full, UINT w, UINT h) {
  std::vector<uint8_t> values(w * h);
  for (UINT y = 0; y < h; ++y) {
    for (UINT x = 0; x < w; ++x) {
      const auto fx = static_cast<UINT>((static_cast<float>(x) + 0.5f) * static_cast<float>(DISPLAY_W) / static_cast<float>(w));
      const auto fy = static_cast<UINT>((static_cast<float>(y) + 0.5f) * static_cast<float>(DISPLAY_H) / static_cast<float>(h));
      values[(y * w) + x] = full[(fy * DISPLAY_W) + fx];
    }
  }
  return values;
}

// One frame of `render` at its share of 960 x 540 (its depth in the top-left of the display's); `full_steps`: its depth
// nearest-upsampled to 960 x 540 and marched at 100% instead (its result still the render pixels', at their centres).
// `without_foliage` (the same scene without its foliage, at the render size): the foliage's depth copies (Light Through
// Foliage's mark, sss_depth), the render part top-left as the depth's.
static StepResult MarchAt(const Frame& render, const sss::Settings& settings, const StepForm& form = {}, bool full_steps = false,
                          const Frame* without_foliage = nullptr) {
  auto& objects = sss::internal::runtime.objects;
  const UINT w = render.camera.width;
  const UINT h = render.camera.height;
  const Frame* frame = &render;
  Frame display;
  Foliage foliage;
  if (without_foliage != nullptr) foliage = {.before = without_foliage->depth, .after = render.depth};
  if (w != DISPLAY_W) {
    display = MakeFrame(DISPLAY_W, DISPLAY_H, {}, render.sun);
    // A render-size depth in the display's.
    const auto in_display = [&](const std::vector<float>& render_depth) {
      std::vector<float> depth(DISPLAY_W * DISPLAY_H, 1.f);
      if (full_steps) {
        for (UINT y = 0; y < DISPLAY_H; ++y) {
          for (UINT x = 0; x < DISPLAY_W; ++x) depth[(y * DISPLAY_W) + x] = render_depth[((y * h / DISPLAY_H) * w) + (x * w / DISPLAY_W)];
        }
      } else {
        for (UINT y = 0; y < h; ++y) std::copy_n(render_depth.begin() + (y * w), w, depth.begin() + (y * DISPLAY_W));
      }
      return MakeTexture(DISPLAY_W, DISPLAY_H, DXGI_FORMAT_R32_FLOAT, depth.data(), DISPLAY_W * 4);
    };
    display.depth = in_display(render.picture.depth);
    if (without_foliage != nullptr) foliage = {.before = in_display(without_foliage->picture.depth), .after = display.depth};
    display.camera_constants = render.camera_constants;
    display.lighting = render.lighting;
    frame = &display;
  }
  const bool scaled = (w != DISPLAY_W) && !full_steps;
  twattila::frame_history::render_width = scaled ? w : 0;
  twattila::frame_history::render_height = scaled ? h : 0;
  sss::internal::scale_control = form.control;
  REQUIRE(sss::internal::Prepare(device.Get(), DISPLAY_W, DISPLAY_H));
  const std::array<ComPtr<ID3D11ComputeShader>, 4> module_shaders = {objects.bend, objects.bend_steps, objects.bend_extended[2],
                                                                     objects.bend_extended_steps[2]};
  // S1: the *_short tier's too (BendShader picks either by the count): a form runs in both.
  const std::array<ComPtr<ID3D11ComputeShader>, 4> module_short = {objects.bend_short, objects.bend_steps_short,
                                                                   objects.bend_extended_short[2],
                                                                   objects.bend_extended_steps_short[2]};
  if (form.plain != nullptr) {
    objects.bend = objects.bend_steps = form.plain;
    objects.bend_short = objects.bend_steps_short = form.plain;
  }
  if (form.find != nullptr) {
    objects.bend_extended[2] = objects.bend_extended_steps[2] = form.find;
    objects.bend_extended_short[2] = objects.bend_extended_steps_short[2] = form.find;
  }
  RunFrame(*frame, settings, false, (without_foliage != nullptr) ? &foliage : nullptr);
  objects.bend = module_shaders[0];
  objects.bend_steps = module_shaders[1];
  objects.bend_extended[2] = module_shaders[2];
  objects.bend_extended_steps[2] = module_shaders[3];
  objects.bend_short = module_short[0];
  objects.bend_steps_short = module_short[1];
  objects.bend_extended_short[2] = module_short[2];
  objects.bend_extended_steps_short[2] = module_short[3];
  sss::internal::scale_control = {};
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;
  StepResult result;
  const auto occlusion = ReadView<uint8_t>(objects.occlusion_srv.Get());
  std::vector<uint16_t> penumbra;
  if (settings.sun_disk > 0.f) penumbra = ReadView<uint16_t>(objects.penumbra.srv.Get());
  if (full_steps) {
    result.occlusion = AtRenderPixels(occlusion, w, h);
    return result;
  }
  for (UINT y = 0; y < h; ++y) {
    result.occlusion.insert(result.occlusion.end(), occlusion.begin() + (y * DISPLAY_W), occlusion.begin() + (y * DISPLAY_W) + w);
    if (!penumbra.empty()) result.penumbra.insert(result.penumbra.end(), penumbra.begin() + (y * DISPLAY_W), penumbra.begin() + (y * DISPLAY_W) + w);
  }
  const auto parameters = ReadBuffer<float>(objects.parameters.Get());
  std::copy_n(parameters.begin(), 4, result.light.begin());
  return result;
}

// The ground y = GROUND_Y + height(z) alone (W5's slopes), ray-marched into `frame`'s picture and depth (the sky 1).
template <typename Height>
static void TraceHeight(Frame* frame, Height height) {
  const UINT w = frame->camera.width;
  const UINT h = frame->camera.height;
  const float tan_half_x = TAN_HALF_Y * static_cast<float>(w) / static_cast<float>(h);
  auto& picture = frame->picture;
  for (UINT y = 0; y < h; ++y) {
    for (UINT x = 0; x < w; ++x) {
      const float ndc_x = ((static_cast<float>(x) + 0.5f + frame->camera.jitter) / static_cast<float>(w) * 2.f) - 1.f;
      const float ndc_y = 1.f - ((static_cast<float>(y) + 0.5f + frame->camera.jitter) / static_cast<float>(h) * 2.f);
      const Vector view_direction = {ndc_x * tan_half_x, ndc_y * TAN_HALF_Y, 1.f};
      Vector direction = {};
      for (int j = 0; j < 3; ++j) {
        direction[j] = (view_direction[0] * frame->camera.view[j][0]) + (view_direction[1] * frame->camera.view[j][1])
                       + (view_direction[2] * frame->camera.view[j][2]);
      }
      const auto above = [&](float t) { return (direction[1] * t) - (GROUND_Y + height(direction[2] * t)); };
      float t0 = 0.f;
      float t1 = 0.f;
      bool hit = false;
      for (float t = 0.1f; t < 300.f; t += 0.005f + (0.004f * t)) {
        if (above(t) < 0.f) {
          t1 = t;
          hit = true;
          break;
        }
        t0 = t;
      }
      const size_t pixel = (y * w) + x;
      picture.depth[pixel] = 1.f;
      picture.hit[pixel] = -2;
      if (!hit) continue;
      for (int step = 0; step < 30; ++step) {
        const float middle = 0.5f * (t0 + t1);
        if (above(middle) < 0.f) {
          t1 = middle;
        } else {
          t0 = middle;
        }
      }
      const Vector p = {direction[0] * t1, direction[1] * t1, direction[2] * t1};
      const auto clip = Project(frame->camera, p);
      picture.depth[pixel] = clip[2] / clip[3];
      picture.hit[pixel] = -1;
      picture.position[pixel] = p;
    }
  }
  frame->depth = MakeTexture(w, h, DXGI_FORMAT_R32_FLOAT, picture.depth.data(), w * 4);
}

// Case 13 (S1, designs\d3d11_pass_speed.md 7.1): Bend's groupshared tiers. BendShader's pick (the *_short tier where it
// holds the march) against the 1920 tier forced (its shaders in both tiers' place): at 100%, case 11's shares and
// W11's, 220 / 224 / 228 samples (2/3's boundary: its exact grid fits 640 slots at 220, 224 needs 641) and 240 / 480,
// the plain march and Softer's (_find, its penumbra too): equal (case 1's rule, runs of each). CONTROLS (must differ):
// the 512 tier forced at 2/3 and 240 (it would fall back to a point a screen pixel) and at 100% and 1920 samples
// (clamped to 512: a box at the left edge, the sun low from the left, its shadow across the screen).
static void TestTiers() {
  std::printf("13. groupshared tiers (S1)\n");
  MakeDevice();
  auto& objects = sss::internal::runtime.objects;
  REQUIRE(sss::internal::Prepare(device.Get(), DISPLAY_W, DISPLAY_H));
  const Vector low_sun = {0.9f, -0.15f, 0.4f};
  constexpr std::array<std::array<UINT, 2>, 6> SIZES = {
      {{960, 540}, {640, 360}, {480, 270}, {320, 180}, {557, 313}, {641, 361}}};
  // `samples` through BendShader's pick and with `form` forced, RUNS of each; whether the pick was the *_short tier.
  const auto compare = [&](const char* what, const Frame& frame, float samples, const StepForm& form, bool same) {
    sss::Settings plain = Defaults();
    plain.samples = samples;
    sss::Settings softer = plain;
    softer.sun_disk = 0.5f;
    const bool steps = frame.camera.width != DISPLAY_W;
    bool picked_short = false;
    for (const sss::Settings* settings : {&plain, &softer}) {
      std::vector<std::vector<uint8_t>> ours;
      std::vector<std::vector<uint8_t>> theirs;
      std::vector<std::vector<uint16_t>> our_penumbra;
      std::vector<std::vector<uint16_t>> their_penumbra;
      for (int run = 0; run < RUNS; ++run) {
        const StepResult picked = MarchAt(frame, *settings);
        const auto& short_plain = (steps ? objects.bend_steps_short : objects.bend_short);
        picked_short = sss::internal::BendShader(objects, false, 0) == short_plain.Get();
        const StepResult forced = MarchAt(frame, *settings, form);
        ours.push_back(picked.occlusion);
        theirs.push_back(forced.occlusion);
        our_penumbra.push_back(picked.penumbra);
        their_penumbra.push_back(forced.penumbra);
      }
      const std::string label = std::format("{} {}x{} {:.0f} samples{} (pick: {} tier)", what, frame.camera.width,
                                            frame.camera.height, samples, (settings == &softer) ? ", Softer" : "",
                                            picked_short ? "512" : "1920");
      // Not vacuous: more than 100 pixels over half (the smallest frame's 178 at 320 x 180).
      CompareRuns(label.c_str(), ours, theirs, same, uint8_t{127}, 100);
      if (same && settings == &softer) {
        // CompareRuns' apart: no run of one side gives a value a run of the other gave; and over 100 pixels with a
        // penumbra in every run of both (stable, not 0).
        int apart = 0;
        int with_penumbra = 0;
        for (size_t pixel = 0; pixel < our_penumbra[0].size(); ++pixel) {
          bool shared = false;
          bool stable = true;
          for (const auto& our_run : our_penumbra) {
            for (const auto& their_run : their_penumbra) shared = shared || our_run[pixel] == their_run[pixel];
            stable = stable && our_run[pixel] == our_penumbra[0][pixel];
          }
          for (const auto& their_run : their_penumbra) stable = stable && their_run[pixel] == our_penumbra[0][pixel];
          apart += shared ? 0 : 1;
          with_penumbra += (stable && our_penumbra[0][pixel] != 0) ? 1 : 0;
        }
        std::printf("   %s: penumbra %d of %zu pixels apart, %d with one\n", label.c_str(), apart,
                    our_penumbra[0].size(), with_penumbra);
        CHECK(apart == 0 && with_penumbra > 100);
      }
    }
    return picked_short;
  };
  int short_picks = 0;
  for (const auto& [w, h] : SIZES) {
    const Frame frame = MakeFrame(w, h, BOX_SCENE, low_sun);
    const bool steps = w != DISPLAY_W;
    const auto& long_plain = (steps ? objects.bend_steps : objects.bend);
    const auto& long_extended = (steps ? objects.bend_extended_steps : objects.bend_extended);
    const StepForm long_form = {.plain = long_plain.Get(), .find = long_extended[2].Get()};
    for (const float samples : {220.f, 224.f, 228.f, 240.f, 480.f}) {
      short_picks += compare("pick against the 1920 tier", frame, samples, long_form, true) ? 1 : 0;
    }
  }
  std::printf("   %d of %zu cases on the 512 tier\n", short_picks, SIZES.size() * 5);
  // Not vacuous: 100%'s five counts and 2/3's 220 at least.
  CHECK(short_picks >= 7);
  const Frame two_thirds = MakeFrame(640, 360, BOX_SCENE, low_sun);
  compare("CONTROL the 512 tier forced", two_thirds, 240.f,
          {.plain = objects.bend_steps_short.Get(), .find = objects.bend_extended_steps_short[2].Get()}, false);
  const std::array<Box, 1> left_box = {{{.low = {-9.f, -2.f, 9.f}, .high = {-7.f, 1.f, 11.f}}}};
  const Frame full = MakeFrame(DISPLAY_W, DISPLAY_H, left_box, {1.f, -0.1f, 0.05f});
  compare("CONTROL the 512 tier forced", full, 1920.f,
          {.plain = objects.bend_short.Get(), .find = objects.bend_extended_short[2].Get()}, false);
}

// Case 12 (X30, fidelity screen_space.md SS-B5): Softness's sss_blur near the far plane. A projection whose far plane is
// 16 m (A = F / (F - N) = 1.0063), the camera level: flat ground 5 to 9 m out (40% to 55% of the far plane, where Bend's
// shadows fade out and 1 - depth is about half of A - depth), posts' shadows on it. Every ground pixel whose 9 taps
// (Softness 2) all lie on the ground within 2% of its distance (98% of it: float margin) keeps them all: its blurred
// occlusion the tent's mean of the 9 (1 / 255 apart at most). CONTROL (must fail): bc423ef9d's sss_blur (1 / (1 - depth),
// about a 1% test there) rejects taps on that ground.
static void TestSameSurface(const std::string& before_folder) {
  std::printf("12. same surface near the far plane (X30)\n");
  MakeDevice();
  const auto code = ReadFile(before_folder + "\\sss_blur_bc423ef9d.cso");
  REQUIRE(!code.empty());
  ComPtr<ID3D11ComputeShader> today;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, today.GetAddressOf())));
  constexpr UINT W = 960;
  constexpr UINT H = 540;
  constexpr int SPACING = 2;
  const std::array<Box, 4> posts = {{{.low = {-2.f, -2.f, 6.f}, .high = {-1.8f, 0.f, 6.2f}},
                                     {.low = {0.f, -2.f, 7.f}, .high = {0.2f, 0.f, 7.2f}},
                                     {.low = {1.5f, -2.f, 5.5f}, .high = {1.7f, 0.f, 5.7f}},
                                     {.low = {-0.8f, -2.f, 8.f}, .high = {-0.6f, 0.f, 8.2f}}}};
  const Frame frame = MakeFrame(W, H, posts, {1.f, -0.5f, 0.3f}, 0.f, 0.f, 16.f);
  sss::Settings settings = Defaults();
  settings.softness = static_cast<float>(SPACING);
  auto& objects = sss::internal::runtime.objects;
  // Pixels apart from the mean of all 9 taps, of those whose taps all lie on the ground within 2% of its distance; how
  // many of those have taps of other occlusion (`varied`).
  const auto apart = [&](int* checked, int* varied) {
    REQUIRE(sss::internal::Prepare(device.Get(), W, H));
    RunFrame(frame, settings);
    const auto occlusion = ReadView<uint8_t>(objects.occlusion_srv.Get());
    const auto soft = ReadView<uint8_t>(objects.soft_srv.Get());
    int count = 0;
    *checked = 0;
    *varied = 0;
    for (int y = 0; y < static_cast<int>(H); ++y) {
      for (int x = 0; x < static_cast<int>(W); ++x) {
        const size_t pixel = (static_cast<size_t>(y) * W) + x;
        if (frame.picture.hit[pixel] != -1) continue;
        const float distance = frame.picture.position[pixel][2];
        double sum = 0.0;
        double total = 0.0;
        bool kept = true;
        for (int dy = -1; dy <= 1 && kept; ++dy) {
          for (int dx = -1; dx <= 1; ++dx) {
            const int tx = std::clamp(x + (dx * SPACING), 0, static_cast<int>(W) - 1);
            const int ty = std::clamp(y + (dy * SPACING), 0, static_cast<int>(H) - 1);
            const size_t tap = (static_cast<size_t>(ty) * W) + tx;
            if (frame.picture.hit[tap] != -1 || std::abs(frame.picture.position[tap][2] - distance) > 0.98f * 0.02f * distance) {
              kept = false;
              break;
            }
            const double tent = 1.0 / static_cast<double>(1 << (std::abs(dx) + std::abs(dy)));
            sum += tent * occlusion[tap];
            total += tent;
          }
        }
        if (!kept) continue;
        ++*checked;
        *varied += (occlusion[pixel] * total != sum) ? 1 : 0;
        count += (std::abs(static_cast<double>(soft[pixel]) - (sum / total)) > 1.0) ? 1 : 0;
      }
    }
    return count;
  };
  int checked = 0;
  int varied = 0;
  const int ours = apart(&checked, &varied);
  const ComPtr<ID3D11ComputeShader> module_blur = objects.blur;
  objects.blur = today;
  int control_checked = 0;
  int control_varied = 0;
  const int control = apart(&control_checked, &control_varied);
  objects.blur = module_blur;
  std::printf("   ground pixels with every tap on the surface %d (%d with taps of other occlusion): apart from all 9 taps' mean ours %d, CONTROL bc423ef9d's %d\n",
              checked, varied, ours, control);
  CHECK(checked > 10000 && varied > 100 && control_checked == checked);
  CHECK(ours == 0);
  CHECK(control > varied / 10);
}

static void TestScreenSteps(const std::string& before_folder) {
  std::printf("11. screen steps (O-SS5)\n");
  MakeDevice();
  // O2: the module's Bend every writer's (the pinned A', C and today's racy writes alike).
  REQUIRE(sss::internal::Prepare(device.Get(), DISPLAY_W, DISPLAY_H));
  UseEveryWriter(before_folder);
  const auto load = [&](const char* name) { return LoadCso(before_folder + "\\" + name + ".cso"); };
  const StepShaders shaders = {.today = load("sss_bend_bc423ef9d"),
                               .today_find = load("sss_bend_extended_find_bc423ef9d"),
                               .nearest = load("sss_bend_control1"),
                               .render_window = load("sss_bend_control2"),
                               .render_find = load("sss_bend_extended_find_control3"),
                               .half_step = load("sss_bend_control4"),
                               .ascending = load("sss_bend_control5"),
                               .aprime = load("sss_bend_steps_5c2c5042f"),
                               .aprime_find = load("sss_bend_extended_find_steps_5c2c5042f")};
  // Today's A' (5c2c5042f): its steps shaders in the module's place (the host's scale control, the add-on's).
  const StepForm aprime_form = {.plain = shaders.aprime.Get(), .find = shaders.aprime_find.Get()};
  // C, the form before O-SS5: today's sss_bend, samples x share, thickness and threshold / share.
  const StepForm before_form = {.plain = shaders.today.Get(), .find = shaders.today_find.Get(),
                                .control = {.samples_by_share = true, .thickness_by_share = true}};
  // Render steps with the row's thickness (W3's control): today's sss_bend, samples x share, threshold / share.
  const StepForm render_steps = {.plain = shaders.today.Get(), .find = shaders.today_find.Get(), .control = {.samples_by_share = true}};
  const auto ground_pixels = [](const Frame& frame) { return std::ranges::count(frame.picture.hit, -1); };
  // The render sizes at 67%, 50% and 33% of 960 x 540.
  struct Share {
    UINT width;
    UINT height;
    const char* name;
  };
  constexpr std::array<Share, 3> SHARES = {{{640, 360, "67%"}, {480, 270, "50%"}, {320, 180, "33%"}}};
  // W11 (apd_ O2, designs\sss_aprime_cheaper.md 4): shares with no exact grid (one grid point a screen pixel).
  constexpr std::array<Share, 2> W11_SHARES = {{{557, 313, "58%"}, {641, 361, "66.8%"}}};
  // The shader's exact grid (the share p / q with q in 2..4): today's A' sample positions.
  const auto exact_grid = [](UINT width) { return ((width * 2) % DISPLAY_W == 0) || ((width * 3) % DISPLAY_W == 0) || ((width * 4) % DISPLAY_W == 0); };
  // O2 against today's A' (5c2c5042f), runs of each (case 1's rule: a pixel apart only by its nearest pair of runs):
  // the pixels apart by more than `threshold` (of 255).
  const auto apart_by = [](const std::vector<std::vector<uint8_t>>& ours, const std::vector<std::vector<uint8_t>>& theirs, int threshold) {
    int count = 0;
    for (size_t pixel = 0; pixel < ours[0].size(); ++pixel) {
      int nearest = 255;
      for (const auto& run : ours) {
        for (const auto& other : theirs) nearest = std::min(nearest, std::abs(static_cast<int>(run[pixel]) - static_cast<int>(other[pixel])));
      }
      count += (nearest > threshold) ? 1 : 0;
    }
    return count;
  };
  // W11's number for ATN: of the pixels either form shadows by over 0.25, the share apart by over 0.25.
  const auto shadowed_apart = [](const std::vector<uint8_t>& ours, const std::vector<uint8_t>& theirs) {
    int shadowed = 0;
    int apart = 0;
    for (size_t pixel = 0; pixel < ours.size(); ++pixel) {
      if (std::max(ours[pixel], theirs[pixel]) < 64) continue;
      ++shadowed;
      apart += (std::abs(static_cast<int>(ours[pixel]) - static_cast<int>(theirs[pixel])) >= 64) ? 1 : 0;
    }
    return static_cast<double>(apart) / std::max(shadowed, 1);
  };
  // ATN's accepted deviation (Q49 (a), 12-08, R-887): at 58% alone O2 may miss today's A' in W4's posts 1 and 3 and W7's
  // fade start (measured on WARP: 0.205 vs 0.265, 0.546 vs 0.523, 424.8 vs 426.6 screen px). Such a row prints its numbers and
  // ACCEPTED-58 instead of failing; every other row and share (66.8% too) keeps its bar.
  const auto accepted_58 = [](const char* row, double ours, double aprime, double bar) {
    std::printf("   ACCEPTED-58 %s: O2 %.3f, today's A' %.3f, apart %.3f, bar %.3f (ATN Q49 (a))\n", row, ours, aprime, std::abs(ours - aprime), bar);
  };
  // The reference and its A/A noise at a render size: the 100% march resampled at the render pixels, and the 100% march
  // over a depth traced half a render pixel off, resampled. `geometry` (ours, a deviation from the design's reference
  // where the render's geometry dominates: W2, W4): the 100% march over the render's depth nearest-upsampled, so
  // what a render pixel's point sample of thin geometry gains or loses (the design's F8, inherent) is in it too, and
  // the comparison holds the march alone.
  struct Reference {
    std::vector<uint8_t> occlusion;
    std::vector<uint8_t> jittered;
    std::vector<uint8_t> geometry;
  };
  const auto reference = [&](const std::function<Frame(UINT, UINT, float)>& scene, const sss::Settings& settings, UINT w, UINT h) {
    const auto full = MarchAt(scene(DISPLAY_W, DISPLAY_H, 0.f), settings).occlusion;
    const auto jittered = MarchAt(scene(DISPLAY_W, DISPLAY_H, 0.5f * static_cast<float>(DISPLAY_W) / static_cast<float>(w)), settings).occlusion;
    return Reference{.occlusion = AtRenderPixels(full, w, h),
                     .jittered = AtRenderPixels(jittered, w, h),
                     .geometry = MarchAt(scene(w, h, 0.f), settings, {}, true).occlusion};
  };

  // W1 identity: at 100% the plain and the extended march (with what Softer finds) as today's to the bit (case 1's 32 runs),
  // the hosts' 100% shaders (Bend's loops) and the steps' (sss_bend*_steps, ScreenStep 1) both. CONTROL (must differ):
  // half a render pixel a sample at 100%.
  {
    const std::array<Box, 3> casters = {{BOX_SCENE[0], {.low = {-6.f, -2.f, 20.f}, .high = {6.f, 0.f, 22.f}}, {.low = {3.f, -2.f, 10.f}, .high = {3.2f, 2.f, 10.2f}}}};
    const Frame frame = MakeFrame(DISPLAY_W, DISPLAY_H, casters, BOX_SUN);
    sss::Settings softer = Defaults();
    softer.sun_disk = 2.f;
    std::vector<std::vector<uint8_t>> ours;
    std::vector<std::vector<uint8_t>> today;
    std::vector<std::vector<uint8_t>> ours_extended;
    std::vector<std::vector<uint8_t>> today_extended;
    std::vector<std::vector<uint8_t>> steps;
    std::vector<std::vector<uint8_t>> steps_extended;
    std::vector<std::vector<uint8_t>> half_step;
    int penumbra_apart = 0;
    UseEveryWriter(before_folder, "allu_");
    const auto run_sides = [&] {
      for (int run = 0; run < RACY_RUNS; ++run) {
        ours.push_back(MarchAt(frame, Defaults()).occlusion);
        steps.push_back(MarchAt(frame, Defaults(), {.plain = sss::internal::runtime.objects.bend_steps.Get()}).occlusion);
        steps_extended.push_back(MarchAt(frame, softer, {.find = sss::internal::runtime.objects.bend_extended_steps[2].Get()}).occlusion);
        today.push_back(MarchAt(frame, Defaults(), {.plain = shaders.today.Get()}).occlusion);
        const auto extended = MarchAt(frame, softer);
        const auto today_softer = MarchAt(frame, softer, {.find = shaders.today_find.Get()});
        ours_extended.push_back(extended.occlusion);
        today_extended.push_back(today_softer.occlusion);
        // The penumbra: today's (Bend's double writes aside, case 1's 0.2%).
        for (size_t pixel = 0; pixel < extended.penumbra.size(); ++pixel) {
          penumbra_apart += (extended.penumbra[pixel] != today_softer.penumbra[pixel]) ? 1 : 0;
        }
        half_step.push_back(MarchAt(frame, Defaults(), {.plain = shaders.half_step.Get()}).occlusion);
      }
    };
    run_sides();
    std::printf("   W1 at 100%%:\n");
    CompareRacyRuns("   plain against today's (bc423ef9d)", ours, today, run_sides);
    CompareRacyRuns("   extended (Softer's find) against today's", ours_extended, today_extended, run_sides);
    CompareRacyRuns("   steps' plain (sss_bend_steps) against today's", steps, today, run_sides);
    CompareRacyRuns("   steps' extended (sss_bend_extended_find_steps) against today's", steps_extended, today_extended, run_sides);
    std::printf("   extended's penumbra: %d pixel-runs apart from today's\n", penumbra_apart);
    CHECK(penumbra_apart < static_cast<int>(ours.size() * DISPLAY_W * DISPLAY_H / 500));
    CompareRuns("   CONTROL half a render pixel a sample against today's", half_step, today, false);
    UseEveryWriter(before_folder);
  }

  // W2 thickness: a post 0.03 m deep before a wall 0.155 m behind its front (2.6 of Bend's windows at 100%, 0.005 of
  // the depth left), the sun behind the camera's side: the rays from the wall come nearer as they go, and pass behind the
  // post within the window only at some distance from it. Halo pixels: wall pixels occluded where the render geometry's
  // 100% march is lit. A' within the A/A noise's (x 1.5 + 0.1% of the wall) at every share; CONTROL C (thickness /
  // share) over it at 50% and 33%. Against the full depth's reference (numbers): the render's point-sampled post.
  {
    const std::array<Box, 2> post_wall = {{{.low = {-3.f, -2.f, 12.f}, .high = {-2.85f, 1.f, 12.03f}},
                                           {.low = {-4.f, -2.f, 12.155f}, .high = {8.f, 2.f, 12.5f}}}};
    const Vector sun = {1.f, -0.24f, 0.15f};
    const auto scene = [&](UINT w, UINT h, float jitter) { return MakeFrame(w, h, post_wall, sun, jitter, 0.f); };
    for (const auto& share : {SHARES[0], SHARES[1], SHARES[2], W11_SHARES[0], W11_SHARES[1]}) {
      const bool exact = exact_grid(share.width);
      const Frame render = scene(share.width, share.height, 0.f);
      const auto ref = reference(scene, Defaults(), share.width, share.height);
      const auto wall = std::ranges::count(render.picture.hit, 1);
      const auto halo = [&](const std::vector<uint8_t>& occlusion, const std::vector<uint8_t>& lit) {
        int count = 0;
        for (size_t pixel = 0; pixel < occlusion.size(); ++pixel) {
          count += (render.picture.hit[pixel] == 1 && occlusion[pixel] > 127 && lit[pixel] <= 127) ? 1 : 0;
        }
        return count;
      };
      const auto ours_occlusion = MarchAt(render, Defaults()).occlusion;
      const auto aprime_occlusion = MarchAt(render, Defaults(), aprime_form).occlusion;
      const auto before_occlusion = MarchAt(render, Defaults(), before_form).occlusion;
      const int noise = halo(ref.jittered, ref.occlusion);
      const int ours = halo(ours_occlusion, ref.geometry);
      const int aprime = halo(aprime_occlusion, ref.geometry);
      const int before = halo(before_occlusion, ref.geometry);
      const double bound = (1.5 * noise) + (0.001 * static_cast<double>(wall));
      std::printf("   W2%s %s: halo pixels (of %lld wall pixels) O2 %d, today's A' %d, C %d, A/A %d (bound %.0f); against the full depth's O2 %d, C %d",
                  exact ? "" : " (W11)", share.name, static_cast<long long>(wall), ours, aprime, before, noise, bound, halo(ours_occlusion, ref.occlusion),
                  halo(before_occlusion, ref.occlusion));
      CHECK(ours <= bound);
      if (exact) {
        // O2 within 2 pixels of today's A' (designs\sss_aprime_cheaper.md 4).
        std::printf("\n");
        CHECK(ours <= aprime + 2);
        if (share.width < 640) CHECK(before > bound);
      } else {
        std::printf("; shadowed pixels apart from today's A' by over 0.25: %.4f\n", shadowed_apart(ours_occlusion, aprime_occlusion));
      }
    }
  }

  // W3 comb: posts one render pixel wide at 33% (0.064 m) every 0.5 m, the sun low from the side. A comb row: its
  // shadow coverage (occluded ground pixels of the fence's shadow) differs from both neighbours' by more than half. A'
  // within the reference's and A/A's most + 5% of the rows; CONTROL (render steps, the row's thickness) over it.
  // W10 (numbers for ATN): the shadows' mass on it at 33% with Bend's BilinearSamplingOffsetMode off and on.
  {
    std::vector<Box> fence;
    for (float x = -3.f; x <= 3.01f; x += 0.5f) fence.push_back({.low = {x, -2.f, 10.f}, .high = {x + 0.064f, -0.5f, 10.064f}});
    const Vector sun = {0.9f, -0.3f, 0.3f};
    const auto scene = [&](UINT w, UINT h, float jitter) { return MakeFrame(w, h, fence, sun, jitter); };
    const Share& share = SHARES[2];
    const Frame render = scene(share.width, share.height, 0.f);
    const auto ref = reference(scene, Defaults(), share.width, share.height);
    const auto in_shadow_area = [&](size_t pixel) {
      const Vector& p = render.picture.position[pixel];
      return render.picture.hit[pixel] == -1 && p[0] > -3.f && p[0] < 6.f && p[2] > 9.f && p[2] < 14.f;
    };
    const auto comb = [&](const std::vector<uint8_t>& occlusion) {
      std::vector<int> coverage(share.height, 0);
      for (size_t pixel = 0; pixel < occlusion.size(); ++pixel) {
        if (in_shadow_area(pixel) && occlusion[pixel] > 127) ++coverage[pixel / share.width];
      }
      const auto apart = [](int a, int b) { return std::abs(a - b) > (0.5 * std::max(a, b)); };
      int rows = 0;
      int combed = 0;
      for (UINT y = 1; y + 1 < share.height; ++y) {
        if (std::max({coverage[y - 1], coverage[y], coverage[y + 1]}) == 0) continue;
        ++rows;
        combed += (apart(coverage[y], coverage[y - 1]) && apart(coverage[y], coverage[y + 1])) ? 1 : 0;
      }
      return (rows > 0) ? (static_cast<double>(combed) / rows) : 0.0;
    };
    const double reference_comb = comb(ref.occlusion);
    const double noise = comb(ref.jittered);
    const double ours = comb(MarchAt(render, Defaults()).occlusion);
    const double aprime = comb(MarchAt(render, Defaults(), aprime_form).occlusion);
    const double control = comb(MarchAt(render, Defaults(), render_steps).occlusion);
    const double before = comb(MarchAt(render, Defaults(), before_form).occlusion);
    const double bound = std::max(reference_comb, noise) + 0.05;
    std::printf("   W3 33%%: comb rows O2 %.3f, today's A' %.3f, render steps %.3f, C %.3f, reference %.3f, A/A %.3f (bound %.3f)\n", ours, aprime,
                control, before, reference_comb, noise, bound);
    CHECK(ours <= bound);
    CHECK(ours <= aprime + 0.005);
    CHECK(control > bound);
    const auto mass = [&](const std::vector<uint8_t>& occlusion) {
      double sum = 0.0;
      for (size_t pixel = 0; pixel < occlusion.size(); ++pixel) sum += in_shadow_area(pixel) ? (occlusion[pixel] / 255.0) : 0.0;
      return sum;
    };
    sss::Settings along_ray = Defaults();
    along_ray.sample_along_ray = true;
    std::printf("   W10 33%%: the fence's shadow mass (render pixels) BilinearSamplingOffsetMode off O2 %.1f (today's A' %.1f), on O2 %.1f (today's A' %.1f); the reference %.1f\n",
                mass(MarchAt(render, Defaults()).occlusion), mass(MarchAt(render, Defaults(), aprime_form).occlusion), mass(MarchAt(render, along_ray).occlusion),
                mass(MarchAt(render, along_ray, aprime_form).occlusion), mass(ref.occlusion));
  }

  // W4 lanes: one post k = 1..4 render pixels wide at 33% (0.03 m deep, touching a wall behind it), the sun nearly
  // parallel to the wall (towards the camera by 0.03: its rays from the wall run into the post). Its shadow's middle (the
  // wall 0.35 to 1.2 m from the post, past both forms' hard samples): the mean occlusion the render geometry's 100%
  // march's (a 3k-pixel post) within 0.05; CONTROL C at k = 1 apart (k / 4 of a shadow: Bend's 4 lanes).
  // W11: the same at 58% and 66.8% (no exact grid), O2 within 0.02 of today's A'.
  for (int row = 0; row < 12; ++row) {
    const Share& share = (row < 4) ? SHARES[2] : W11_SHARES[(row - 4) / 4];
    const int k = (row % 4) + 1;
    const bool exact = exact_grid(share.width);
    // A render pixel's width at the post (view depth ~11 m).
    const float view_z = 12.f;
    const float width = 2.f * view_z * TAN_HALF_Y * static_cast<float>(share.width) / static_cast<float>(share.height) / static_cast<float>(share.width)
                        * static_cast<float>(k);
    const std::array<Box, 2> post_wall = {{{.low = {-3.f, -2.f, 12.f}, .high = {-3.f + width, 1.f, 12.03f}},
                                           {.low = {-4.f, -2.f, 12.03f}, .high = {8.f, 2.f, 12.5f}}}};
    const Vector sun = {1.f, -0.24f, 0.03f};
    const auto scene = [&](UINT w, UINT h, float jitter) { return MakeFrame(w, h, post_wall, sun, jitter, 0.f); };
    const Frame render = scene(share.width, share.height, 0.f);
    const auto ref = reference(scene, Defaults(), share.width, share.height);
    const Vector to_sun = {-render.sun[0], -render.sun[1], -render.sun[2]};
    const auto middle = [&](const std::vector<uint8_t>& occlusion) {
      double sum = 0.0;
      int count = 0;
      for (size_t pixel = 0; pixel < occlusion.size(); ++pixel) {
        float distance = 0.f;
        if (render.picture.hit[pixel] != 1 || Occluder(std::span(post_wall).first(1), render.picture.position[pixel], to_sun, 1e30f, &distance) < 0) continue;
        if (distance < 0.35f || distance > 1.2f) continue;
        sum += occlusion[pixel] / 255.0;
        ++count;
      }
      return (count > 20) ? (sum / count) : -1.0;
    };
    const double reference_middle = middle(ref.geometry);
    const auto ours_occlusion = MarchAt(render, Defaults()).occlusion;
    const auto aprime_occlusion = MarchAt(render, Defaults(), aprime_form).occlusion;
    const double ours = middle(ours_occlusion);
    const double aprime = middle(aprime_occlusion);
    const double before = middle(MarchAt(render, Defaults(), before_form).occlusion);
    std::printf("   W4%s %s post %d render px (%.3f m): mid-shadow occlusion O2 %.3f, today's A' %.3f, C %.3f, the render geometry's 100%% %.3f; the full depth's %.3f, A/A %.3f",
                exact ? "" : " (W11)", share.name, k, width, ours, aprime, before, reference_middle, middle(ref.occlusion), middle(ref.jittered));
    if (exact) {
      // O2 within 0.005 of today's A' (designs\sss_aprime_cheaper.md 4).
      std::printf("\n");
      CHECK(reference_middle > 0.f && std::abs(ours - reference_middle) <= 0.05);
      CHECK(std::abs(ours - aprime) <= 0.005);
      if (k == 1) CHECK(std::abs(before - reference_middle) > 0.05);
    } else {
      std::printf("; shadowed pixels apart from today's A' by over 0.25: %.4f\n", shadowed_apart(ours_occlusion, aprime_occlusion));
      CHECK(aprime > 0.0);
      const bool within = std::abs(ours - aprime) <= 0.02;
      if (!within && share.width == W11_SHARES[0].width && (k == 1 || k == 3)) {
        accepted_58((k == 1) ? "W4 (W11) 58% post 1" : "W4 (W11) 58% post 3", ours, aprime, 0.02);
      } else {
        CHECK(within);
      }
    }
  }

  // W5 slopes at 33%: a lit 30 degree ramp (the sun 10 degrees over it) and a sine hill (the sun 15 degrees up). False
  // shadow: occluded where the CPU's ray to the sun is free for the pixel and its 8 neighbours (a render pixel off a
  // shadow's edge). A' within the reference's + the A/A noise + 0.1% of the ground; CONTROLS over it: debug14's
  // staircase (the nearer texel's depth at the sample's distance), on the hill the bilinear threshold not / share.
  {
    const float tan30 = 0.57735027f;
    const auto ramp = [tan30](float z) { return (z > 4.f) ? (tan30 * (z - 4.f)) : 0.f; };
    const auto hill = [](float z) { return 0.5f * std::sin(0.8f * z); };
    // The ramp's rays up its slope on screen (debug14's staircase along them), the hill's across it (their minor axis
    // along the slope: Bend's bilinear threshold at work).
    const Vector ramp_sun = {-0.2f, -0.6428f, -0.7661f};
    const Vector hill_sun = {0.6f, -0.26f, -0.76f};
    for (const bool is_ramp : {true, false}) {
      const Vector& sun = is_ramp ? ramp_sun : hill_sun;
      const auto scene = [&](UINT w, UINT h, float jitter) {
        Frame frame = MakeFrame(w, h, {}, sun, jitter);
        if (is_ramp) {
          TraceHeight(&frame, ramp);
        } else {
          TraceHeight(&frame, hill);
        }
        return frame;
      };
      const Share& share = SHARES[2];
      const Frame render = scene(share.width, share.height, 0.f);
      const auto ref = reference(scene, Defaults(), share.width, share.height);
      const Vector to_sun = Normalize({-sun[0], -sun[1], -sun[2]});
      std::vector<bool> lit(render.picture.hit.size(), false);
      for (size_t pixel = 0; pixel < lit.size(); ++pixel) {
        if (render.picture.hit[pixel] != -1) continue;
        const Vector& p = render.picture.position[pixel];
        bool free = true;
        for (float t = 0.02f; t < 60.f && free; t += 0.02f) {
          const float z = p[2] + (to_sun[2] * t);
          free = (p[1] + (to_sun[1] * t)) > (GROUND_Y + (is_ramp ? ramp(z) : hill(z)));
        }
        lit[pixel] = free;
      }
      std::vector<bool> lit_around(lit.size(), false);
      for (UINT y = 1; y + 1 < share.height; ++y) {
        for (UINT x = 1; x + 1 < share.width; ++x) {
          bool all = true;
          for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) all = all && lit[((y + dy) * share.width) + x + dx];
          }
          lit_around[(y * share.width) + x] = all;
        }
      }
      const auto false_share = [&](const std::vector<uint8_t>& occlusion) {
        int count = 0;
        int total = 0;
        for (size_t pixel = 0; pixel < occlusion.size(); ++pixel) {
          if (!lit_around[pixel]) continue;
          ++total;
          count += (occlusion[pixel] > 127) ? 1 : 0;
        }
        return static_cast<double>(count) / std::max(total, 1);
      };
      sss::internal::ScaleControl unscaled_threshold = {.edge_threshold_by_share = false};
      const double reference_share = false_share(ref.occlusion);
      const double noise = std::abs(false_share(ref.jittered) - reference_share);
      const double ours = false_share(MarchAt(render, Defaults()).occlusion);
      const double aprime = false_share(MarchAt(render, Defaults(), aprime_form).occlusion);
      const double nearest = false_share(MarchAt(render, Defaults(), {.plain = shaders.nearest.Get()}).occlusion);
      const double unscaled = false_share(MarchAt(render, Defaults(), {.control = unscaled_threshold}).occlusion);
      const double before = false_share(MarchAt(render, Defaults(), before_form).occlusion);
      const double bound = reference_share + noise + 0.001;
      std::printf("   W5 33%% %s: false shadow on lit ground O2 %.4f, today's A' %.4f, nearest %.4f, threshold not / share %.4f, C %.4f, reference %.4f, A/A %.4f (bound %.4f)\n",
                  is_ramp ? "ramp" : "hill", ours, aprime, nearest, unscaled, before, reference_share, noise, bound);
      CHECK(ours <= bound);
      // designs\sss_aprime_cheaper.md 4: the ramp within 0.0005 over today's A', the hill within 0.002 of it.
      CHECK(is_ramp ? (ours <= aprime + 0.0005) : (std::abs(ours - aprime) <= 0.002));
      CHECK(nearest > bound);
      if (!is_ramp) CHECK(unscaled > bound);
    }
  }

  // W6 near the light: the camera level, a wall facing it 12 m out, three posts 0.2 m before it (3.3 of Bend's windows
  // at 100%), the sun behind the camera (its point on the wall among the posts; a wall seen face on, none of grazing
  // ground's self-shadowing: Bend's acne there, run to run apart, was all W6's first scene measured). Wall
  // pixels within 200 screen pixels of the point whose shadow differs from the reference's (over or under half): A'
  // within the A/A noise's (x 1.5 + 0.1% of them) at every share. No CONTROL fails here (numbers for ATN, deviation from
  // the design's W6): within 200 / k pixels of the point, where Bend's widened window (1 / its distance in pixels, F6)
  // reaches a caster k windows out, the caster's shadow is under k x SurfaceThickness x 200 / k = 1 screen pixel long
  // (a ray's screen length scales with its distance to the point), so the render-pixel distance's window (1 / share
  // wider) adds at most a render pixel's fringe, within the A/A noise.
  {
    const std::array<Box, 4> wall_posts = {{{.low = {-6.f, -2.f, 12.f}, .high = {8.f, 4.f, 12.5f}},
                                            {.low = {1.6f, -0.8f, 11.7f}, .high = {2.f, -0.2f, 11.8f}},
                                            {.low = {3.2f, 0.3f, 11.7f}, .high = {3.6f, 0.9f, 11.8f}},
                                            {.low = {4.6f, -1.5f, 11.7f}, .high = {5.f, -0.9f, 11.8f}}}};
    const Vector sun = Normalize({0.25f, -0.05f, 1.f});
    const auto scene = [&](UINT w, UINT h, float jitter) { return MakeFrame(w, h, wall_posts, sun, jitter, 0.f); };
    for (const auto& share : SHARES) {
      const Frame render = scene(share.width, share.height, 0.f);
      const auto ref = reference(scene, Defaults(), share.width, share.height);
      const auto ours_result = MarchAt(render, Defaults());
      const float radius = 200.f * static_cast<float>(share.width) / static_cast<float>(DISPLAY_W);
      int wall = 0;
      const auto apart = [&](const std::vector<uint8_t>& occlusion) {
        int count = 0;
        wall = 0;
        for (UINT y = 0; y < share.height; ++y) {
          for (UINT x = 0; x < share.width; ++x) {
            const size_t pixel = (y * share.width) + x;
            const float dx = static_cast<float>(x) + 0.5f - ours_result.light[0];
            const float dy = static_cast<float>(y) + 0.5f - ours_result.light[1];
            if (render.picture.hit[pixel] != 0 || ((dx * dx) + (dy * dy)) > radius * radius) continue;
            ++wall;
            count += ((occlusion[pixel] > 127) != (ref.occlusion[pixel] > 127)) ? 1 : 0;
          }
        }
        return count;
      };
      const int noise = apart(ref.jittered);
      const int ours = apart(ours_result.occlusion);
      // O2 against today's A': the medians of 3 runs each (Bend's acne varies run to run), within 3 pixels.
      const auto median3 = [&](const StepForm& form) {
        std::array<int, 3> counts = {};
        for (int& count : counts) count = apart(MarchAt(render, Defaults(), form).occlusion);
        std::ranges::sort(counts);
        return counts[1];
      };
      const int ours_median = median3({});
      const int aprime_median = median3(aprime_form);
      const int control = apart(MarchAt(render, Defaults(), {.plain = shaders.render_window.Get()}).occlusion);
      const int before = apart(MarchAt(render, Defaults(), before_form).occlusion);
      const double bound = (1.5 * noise) + (0.001 * static_cast<double>(wall));
      std::printf("   W6 %s: light at (%.0f, %.0f) render px; wall pixels within 200 screen px apart from the reference (of %d) O2 %d (median of 3 %d), today's A' median %d, render-pixel window %d, C %d, A/A %d (bound %.0f)\n",
                  share.name, ours_result.light[0], ours_result.light[1], wall, ours, ours_median, aprime_median, control, before, noise, bound);
      CHECK(ours_result.light[0] > 0.f && ours_result.light[0] < share.width && ours_result.light[1] > 0.f && ours_result.light[1] < share.height);
      CHECK(ours <= bound);
      CHECK(std::abs(ours_median - aprime_median) <= 3);
    }
  }

  // W7 fade and length: a tall post's shadow on a wall just behind it (0.5 windows), the sun parallel to the wall,
  // past the march's reach (240 screen pixels). On each render row of it, the screen x of its end (over half the row's
  // most occlusion) and of its fade's start (the last at 95% of it): their medians A' within 1 render pixel (+ the
  // A/A's) of the reference's at every share; CONTROL C's fade start (Bend's 8 fade samples in render pixels) apart.
  {
    const std::array<Box, 2> post_wall = {{{.low = {-3.f, -2.f, 12.f}, .high = {-2.85f, 6.f, 12.03f}},
                                           {.low = {-4.f, -2.f, 12.06f}, .high = {8.f, 2.f, 12.5f}}}};
    const Vector sun = {1.f, -0.24f, 0.03f};
    const auto scene = [&](UINT w, UINT h, float jitter) { return MakeFrame(w, h, post_wall, sun, jitter, 0.f); };
    // W11: the same at 58% and 66.8%, O2 within a render pixel of today's A'.
    for (const auto& share : {SHARES[0], SHARES[1], SHARES[2], W11_SHARES[0], W11_SHARES[1]}) {
      const bool exact = exact_grid(share.width);
      const Frame render = scene(share.width, share.height, 0.f);
      const auto ref = reference(scene, Defaults(), share.width, share.height);
      const float to_screen = static_cast<float>(DISPLAY_W) / static_cast<float>(share.width);
      // The medians over the rows of the end and the fade's start, screen pixels.
      const auto ends = [&](const std::vector<uint8_t>& occlusion) {
        std::vector<float> end_x;
        std::vector<float> fade_x;
        for (UINT y = 0; y < share.height; ++y) {
          int most = 0;
          for (UINT x = 0; x < share.width; ++x) {
            const size_t pixel = (y * share.width) + x;
            if (render.picture.hit[pixel] == 1) most = std::max<int>(most, occlusion[pixel]);
          }
          if (most < 64) continue;
          int end = -1;
          int fade = -1;
          for (UINT x = 0; x < share.width; ++x) {
            const size_t pixel = (y * share.width) + x;
            if (render.picture.hit[pixel] != 1) continue;
            if (occlusion[pixel] * 2 > most) end = static_cast<int>(x);
            if (occlusion[pixel] * 100 >= most * 95) fade = static_cast<int>(x);
          }
          end_x.push_back((static_cast<float>(end) + 0.5f) * to_screen);
          fade_x.push_back((static_cast<float>(fade) + 0.5f) * to_screen);
        }
        REQUIRE(end_x.size() > 5);
        std::ranges::nth_element(end_x, end_x.begin() + static_cast<ptrdiff_t>(end_x.size() / 2));
        std::ranges::nth_element(fade_x, fade_x.begin() + static_cast<ptrdiff_t>(fade_x.size() / 2));
        return std::array<float, 2>{end_x[end_x.size() / 2], fade_x[fade_x.size() / 2]};
      };
      const auto reference_ends = ends(ref.occlusion);
      const auto noise_ends = ends(ref.jittered);
      const auto ours_occlusion = MarchAt(render, Defaults()).occlusion;
      const auto aprime_occlusion = MarchAt(render, Defaults(), aprime_form).occlusion;
      const auto ours = ends(ours_occlusion);
      const auto aprime = ends(aprime_occlusion);
      const auto before = ends(MarchAt(render, Defaults(), before_form).occlusion);
      const float bound = to_screen + std::max(std::abs(noise_ends[0] - reference_ends[0]), std::abs(noise_ends[1] - reference_ends[1]));
      std::printf("   W7%s %s: end / fade start (screen px) O2 %.1f / %.1f, today's A' %.1f / %.1f, C %.1f / %.1f, reference %.1f / %.1f, A/A %.1f / %.1f (bound %.1f)",
                  exact ? "" : " (W11)", share.name, ours[0], ours[1], aprime[0], aprime[1], before[0], before[1], reference_ends[0], reference_ends[1],
                  noise_ends[0], noise_ends[1], bound);
      if (exact) {
        std::printf("\n");
        CHECK(std::abs(ours[0] - reference_ends[0]) <= bound && std::abs(ours[1] - reference_ends[1]) <= bound);
        if (share.width < 640) CHECK(std::abs(before[1] - reference_ends[1]) > bound);
      } else {
        std::printf("; shadowed pixels apart from today's A' by over 0.25: %.4f\n", shadowed_apart(ours_occlusion, aprime_occlusion));
      }
      // O2 within a render pixel of today's A' (designs\sss_aprime_cheaper.md 4).
      CHECK(std::abs(ours[0] - aprime[0]) <= to_screen);
      const bool fade_within = std::abs(ours[1] - aprime[1]) <= to_screen;
      if (!fade_within && share.width == W11_SHARES[0].width) {
        accepted_58("W7 (W11) 58% fade start", ours[1], aprime[1], to_screen);
      } else {
        CHECK(fade_within);
      }
    }
  }

  // W8 extended at 50%: Softer Away from the Caster's penumbra over the reference caster's (case 4's rule) on W4's
  // wall behind a 0.29 m post: its median within 25%; CONTROL (the found caster one render pixel a sample) outside.
  {
    const Vector sun = {1.f, -0.24f, 0.03f};
    const std::array<Box, 2> pole = {{{.low = {-3.f, -2.f, 12.f}, .high = {-2.71f, 1.f, 12.03f}},
                                      {.low = {-4.f, -2.f, 12.03f}, .high = {8.f, 2.f, 12.5f}}}};
    const Share& share = SHARES[1];
    const Frame render = MakeFrame(share.width, share.height, pole, sun, 0.f, 0.f);
    sss::Settings settings = Defaults();
    settings.sun_disk = 2.f;
    const auto half_to_float = [](uint16_t half) {
      const uint32_t sign = (half & 0x8000u) << 16;
      const uint32_t exponent = (half >> 10) & 0x1Fu;
      const uint32_t mantissa = half & 0x3FFu;
      const uint32_t bits = (exponent == 0) ? sign : (sign | ((exponent + 112u) << 23) | (mantissa << 13));
      float value = 0.f;
      std::memcpy(&value, &bits, sizeof(value));
      return value;
    };
    const Vector to_sun = {-render.sun[0], -render.sun[1], -render.sun[2]};
    const float tangent = std::tan(1.f * 3.14159265f / 180.f);
    const auto median_ratio = [&](const std::vector<uint16_t>& penumbra) {
      std::vector<float> ratios;
      for (size_t pixel = 0; pixel < penumbra.size(); ++pixel) {
        float distance = 0.f;
        if (render.picture.hit[pixel] != 1 || Occluder(std::span(pole).first(1), render.picture.position[pixel], to_sun, 1e30f, &distance) < 0) continue;
        const float radius = half_to_float(penumbra[pixel]);
        if (radius <= 0.f) continue;
        const Vector& p = render.picture.position[pixel];
        const float view_z = (p[1] * render.camera.view[1][2]) + (p[2] * render.camera.view[2][2]);
        const float expected = distance * tangent * 0.5f * static_cast<float>(share.height) * render.camera.projection[1][1] / view_z;
        if (expected >= sss::internal::SOFT_RADIUS_2160 * static_cast<float>(share.height) / 2160.f) continue;
        ratios.push_back(radius / expected);
      }
      REQUIRE(ratios.size() > 20);
      std::ranges::nth_element(ratios, ratios.begin() + static_cast<ptrdiff_t>(ratios.size() / 2));
      return ratios[ratios.size() / 2];
    };
    const float ours = median_ratio(MarchAt(render, settings).penumbra);
    const float aprime = median_ratio(MarchAt(render, settings, aprime_form).penumbra);
    const float control = median_ratio(MarchAt(render, settings, {.find = shaders.render_find.Get()}).penumbra);
    std::printf("   W8 50%%: Softer's penumbra over the reference O2 %.3f, today's A' %.3f, CONTROL caster in render steps %.3f\n", ours, aprime, control);
    CHECK(ours > 0.75f && ours < 1.25f);
    CHECK(std::abs(ours - aprime) <= 0.02f);
    CHECK(control <= 0.75f || control >= 1.25f);
  }

  // W12 (apd_ O2, designs\sss_aprime_cheaper.md 4): at the exact shares O2 is today's A' (its positions and math; the
  // entry's distance from the grid thread, a few float ulps): on W1's scene, plain and with Softer, case 1's runs, pixels
  // apart by over 1 / 255 at most 0.1%, by over 0.25 at most 0.01% (one-surface ties). CONTROL 5 (must fail it): the grid
  // pass's rounds from the first, over entries later rounds still read.
  {
    const std::array<Box, 3> casters = {{BOX_SCENE[0], {.low = {-6.f, -2.f, 20.f}, .high = {6.f, 0.f, 22.f}}, {.low = {3.f, -2.f, 10.f}, .high = {3.2f, 2.f, 10.2f}}}};
    sss::Settings base_settings = Defaults();
    sss::Settings softer = Defaults();
    softer.sun_disk = 2.f;
    for (const auto& share : SHARES) {
      const Frame render = MakeFrame(share.width, share.height, casters, BOX_SUN);
      const auto pixels = static_cast<double>(share.width * share.height);
      for (const auto* settings : {&base_settings, &softer}) {
        std::vector<std::vector<uint8_t>> ours;
        std::vector<std::vector<uint8_t>> aprime;
        std::vector<std::vector<uint8_t>> ascending;
        for (int run = 0; run < RUNS; ++run) {
          ours.push_back(MarchAt(render, *settings).occlusion);
          aprime.push_back(MarchAt(render, *settings, aprime_form).occlusion);
          if (settings == &base_settings) ascending.push_back(MarchAt(render, *settings, {.plain = shaders.ascending.Get()}).occlusion);
        }
        const int over_one = apart_by(ours, aprime, 1);
        const int over_quarter = apart_by(ours, aprime, 63);
        std::printf("   W12 %s %s: pixels apart from today's A' by over 1 / 255 %d, over 0.25 %d (of %.0f)", share.name,
                    (settings == &base_settings) ? "plain" : "Softer", over_one, over_quarter, pixels);
        CHECK(over_one <= 0.001 * pixels && over_quarter <= 0.0001 * pixels);
        if (settings == &base_settings) {
          const int control = apart_by(ascending, aprime, 1);
          std::printf("; CONTROL rounds from the first %d over 1 / 255", control);
          CHECK(control > 0.001 * pixels);
        }
        std::printf("\n");
      }
      // Light Through Foliage 0.5 (case 1's bush: the steps shader's light copy; the rows above, foliage 0, its light-free
      // one, O2d): the same bounds, and the bush lets light through (case 1's half-lit pixels).
      const std::array<Box, 2> bush_scene = {{BOX_SCENE[0], {.low = {2.f, -2.f, 7.f}, .high = {3.f, -1.f, 8.f}, .kind = Kind::FOLIAGE}}};
      const Frame bush = MakeFrame(share.width, share.height, bush_scene, BOX_SUN);
      const Frame without = MakeFrame(share.width, share.height, std::span(bush_scene).first(1), BOX_SUN);
      sss::Settings foliage_settings = Defaults();
      foliage_settings.foliage_light = 0.5f;
      std::vector<std::vector<uint8_t>> ours;
      std::vector<std::vector<uint8_t>> aprime;
      for (int run = 0; run < RUNS; ++run) {
        ours.push_back(MarchAt(bush, foliage_settings, {}, false, &without).occlusion);
        aprime.push_back(MarchAt(bush, foliage_settings, aprime_form, false, &without).occlusion);
      }
      const int over_one = apart_by(ours, aprime, 1);
      const int over_quarter = apart_by(ours, aprime, 63);
      const auto lit_through = std::ranges::count_if(ours[0], [](uint8_t value) { return value > 40 && value < 200; });
      std::printf("   W12 %s foliage 0.5: pixels apart from today's A' by over 1 / 255 %d, over 0.25 %d (of %.0f); half-lit pixels %zu\n", share.name,
                  over_one, over_quarter, pixels, static_cast<size_t>(lit_through));
      CHECK(over_one <= 0.001 * pixels && over_quarter <= 0.0001 * pixels);
      CHECK(lit_through > 20);
    }
  }
  sss::internal::runtime.objects = {};
}

// `measure(after)`'s GPU times in `turns` turns (before, after, before, after, ...), said as a row: each side's mean, the
// difference and the noise (A/A: the before turns' range, B/B: the after turns'), SLOWER where after is slower by more
// than both. 4 decimals (0.1 us; the times are medians of D3D11 timestamps): 3 printed noise below 0.0005 ms as 0.000 and
// failed 1-microsecond rows.
static void TimeRow(const std::string& name, const char* before_name, const char* after_name, const std::function<double(bool)>& measure,
                    size_t turns = 4) {
  std::array<std::vector<double>, 2> sides;
  for (size_t turn = 0; turn < turns; ++turn) sides[turn % 2].push_back(measure((turn % 2) == 1));
  const double before = std::accumulate(sides[0].begin(), sides[0].end(), 0.0) / static_cast<double>(sides[0].size());
  const double after = std::accumulate(sides[1].begin(), sides[1].end(), 0.0) / static_cast<double>(sides[1].size());
  const double noise_before = std::ranges::max(sides[0]) - std::ranges::min(sides[0]);
  const double noise_after = std::ranges::max(sides[1]) - std::ranges::min(sides[1]);
  std::printf("   %-78s %s %.4f ms, %s %.4f ms (%+.4f; A/A %.4f, B/B %.4f)%s\n", name.c_str(), before_name, before, after_name, after, after - before,
              noise_before, noise_after, (after - before > std::max(noise_before, noise_after)) ? " SLOWER" : "");
}

// --block-skip-gpu's times: this tree's Bend passes without the skips (run.ps1's ref_: BEND_SSS_NO_SKIP, R-620's
// round in, so the rows time the skips alone) against them as shipped (BendShader's pick: below each form's skip Length
// its *_noskip twin, ref_'s bytes; Shogun 2's passes without the skips) on the hardware GPU at 3840 x 2160 (or `width` x
// `height`; --block-skip-time-small, a smoke run whose times mean nothing), each the median of 30 frames of the
// module (the light mode's: its frame's first light draw, the pick and the march), in turns without, with, without,
// with: each row their means, the difference and the noise (A/A: the two without, B/B: the two with),
// SLOWER where this tree's is slower by more than both. Rows: plain (Banners 0), the shipped default (sss_bend_extended:
// Light Through Banners 0.35 + Coloured Shadows, the banners' depth this frame), extended_find (Softer), Banners 0.35
// alone (the sun on the light mode's pass: sss_bend_extended without Find), the light mode with 8 and 32 torches
// (SkipTorches: 32 fill sss_lights' budget); Length 60, 120, 240, 480, 960 and 1920 (BlockSkipQuads' quads at 100%:
// (Length - 9) / 4); 100% and 58% render scale (58%: the module's *_steps shaders on both sides, BendShader's pick there:
// no skip, so the rows are the same bytes twice); the box scene, the dense
// pillars (the skip's worst case) and the box with the sun in view (no light rows). Then Shogun 2's sss00 (the cascades)
// and sss01 (groupshared 15,872 -> 17,856 bytes: 6 -> 5 groups an SM on an RTX 5090) at its default 120 samples, 240,
// 480 and 3840 (its rows 0, 1, 2 and 5: 24, 54, 114 and 954 quads), the box scene.
// R-834: every row prints `picks <row>: same | differ | none` (BendShader's returned objects on the two sides, compared
// pointer by pointer in each side's second turn; none: Shogun 2's rows, which bind their passes without BendShader).
// `rows` (--rows <file>): only the listed rows run, and all of them must (CHECK). `picks_only` (--block-skip-picks): two
// frames a side a row (turns as TimeRow's), untimed, no TimeRow line.
#ifndef SSS_ROW_BEFORE  // skip twins + Settings::resolution: not in 50ba8be34's header; main calls it only outside SSS_ROW_BEFORE
static void TimeBlockSkip(const std::string& before_folder, UINT width, UINT height, const std::set<std::string>* rows,
                          bool picks_only) {
  std::printf("--block-skip-gpu: this tree's Bend passes without the skips against them as shipped at %u x %u%s\n", width, height,
              picks_only ? " (picks only, untimed)" : "");
  if (rows != nullptr) {
    std::printf("--rows: %zu listed\n", rows->size());
  }
  MakeDevice();
  sss::internal::use_skip_twins = true;
  auto& runtime = sss::internal::runtime;
  // Below 100% render scale BendShader takes the *_steps shaders (render width < full width; neither skip, both tiers):
  // the module's own, put back after UseBendPasses (which fills those slots too), so the 58% rows time what players run.
  REQUIRE(sss::internal::Prepare(device.Get(), std::max(runtime.objects.width, 1u), std::max(runtime.objects.height, 1u)));
  const auto shipped_steps = runtime.objects.bend_steps;
  const auto shipped_steps_short = runtime.objects.bend_steps_short;
  const auto shipped_extended_steps = runtime.objects.bend_extended_steps;
  const auto shipped_extended_steps_short = runtime.objects.bend_extended_steps_short;
  const auto use_passes = [&](const BendPasses& passes, const BendPasses* twins) {
    UseBendPasses(passes, twins);
    runtime.objects.bend_steps = shipped_steps;
    runtime.objects.bend_steps_short = shipped_steps_short;
    runtime.objects.bend_extended_steps = shipped_extended_steps;
    runtime.objects.bend_extended_steps_short = shipped_extended_steps_short;
  };
  const auto folder = std::filesystem::path(before_folder).parent_path() / "e2_cso";
  const BendPasses fresh = LoadBendPasses(folder, "new_");
  const BendPasses old = LoadBendPasses(folder, "ref_");
  const std::vector<LightInstance> torches = SkipTorches();
  const auto buffer = MakeBuffer(static_cast<UINT>(torches.size() * sizeof(LightInstance)), D3D11_BIND_VERTEX_BUFFER, torches.data());
  const lights::Instances drawn = {.buffer = buffer.Get(), .first = 0, .count = static_cast<UINT>(torches.size()), .stride = sizeof(LightInstance),
                                   .position = offsetof(LightInstance, light), .colour = offsetof(LightInstance, colour)};
  const auto render_width = static_cast<UINT>(std::lround(width * 0.58));
  const auto render_height = static_cast<UINT>(std::lround(height * 0.58));
  size_t rows_run = 0;
  std::array<size_t, 3> pick_classes = {};  // same, differ, none
  const auto time_row = [&](const std::string& name, const auto& measure_side) {
    if (rows != nullptr && !rows->contains(name)) return;
    ++rows_run;
    std::array<std::vector<ID3D11ComputeShader*>, 2> picks;
    // Each side's second turn only: a process's first light row picks once less in its first turn (a warm-up, not a
    // pick: the same with that row alone).
    size_t turn = 0;
    const auto picked_side = [&](bool fresh_side) {
      sss::internal::pick_log = (turn++ >= 2) ? &picks[fresh_side ? 1 : 0] : nullptr;
      const double milliseconds = measure_side(fresh_side);
      sss::internal::pick_log = nullptr;
      return milliseconds;
    };
    if (picks_only) {
      for (const bool fresh_side : {false, true, false, true}) {
        picked_side(fresh_side);
      }
    } else {
      TimeRow(name, "no skips", "skips", picked_side);
    }
    const size_t pick_class = (picks[0].empty() && picks[1].empty()) ? 2 : ((picks[0] == picks[1]) ? 0 : 1);
    ++pick_classes[pick_class];
    constexpr std::array<const char*, 3> PICK_CLASS_NAMES = {"same", "differ", "none"};
    std::printf("   picks %s: %s (%zu / %zu picks)\n", name.c_str(), PICK_CLASS_NAMES[pick_class], picks[0].size(), picks[1].size());
  };
  // One frame's GPU time, or (picks_only) the frame once, untimed.
  const auto frame_milliseconds = [&](const auto& work) {
    if (picks_only) {
      work();
      return 0.0;
    }
    return GpuMilliseconds(work);
  };
  struct Row {
    const char* name;
    float thin_light;
    bool coloured;
    float sun_disk;
    uint32_t lights;
  };
  constexpr std::array<Row, 6> ROWS = {{{"plain (Banners 0)", 0.f, false, 0.f, 0},
                                        {"extended (Banners 0.35 + Coloured: the default)", 0.35f, true, 0.f, 0},
                                        {"extended_find (Softer)", 0.f, false, 0.5f, 0},
                                        {"extended (Banners 0.35 alone: the light mode's pass)", 0.35f, false, 0.f, 0},
                                        {"light mode, 8 torches", 0.f, false, 0.f, 8},
                                        {"light mode, 32 torches", 0.f, false, 0.f, 32}}};
  struct Scene {
    const char* name;
    std::vector<Box> boxes;
    Vector sun;
    bool lights;  // the light mode's rows too
  };
  const std::array<Scene, 3> scenes = {{{"box", SkipBoxScene(), BOX_SUN, true},
                                        {"dense", SkipDenseScene(), BOX_SUN, true},
                                        {"box, sun in view", SkipBoxScene(), SKIP_SUN_IN_VIEW, false}}};
  // One frame of `row` with the passes in the module's slots (UseBendPasses' way) at 100% or 58% render scale.
  const auto measure = [&](const Row& row, const sss::Settings& settings, const Frame& frame, bool full) {
    twattila::frame_history::render_width = full ? 0 : render_width;
    twattila::frame_history::render_height = full ? 0 : render_height;
    if (row.lights == 0) return frame_milliseconds([&] { RunFrame(frame, settings, row.thin_light > 0.f); });
    REQUIRE(LightFrames(frame, std::span(torches), row.lights, 0.f, 0, settings));
    return frame_milliseconds([&] {
      ++runtime.frame;
      runtime.computed_frame = runtime.frame;
      lights::OnLightDraw(context.Get(), drawn);
    });
  };
  for (const auto& scene : scenes) {
    for (const bool full : {true, false}) {
      const Frame frame = full ? MakeFrame(width, height, scene.boxes, scene.sun)
                               : ScaledFrame(width, height, render_width, render_height, scene.boxes, scene.sun);
      for (const float samples : {60.f, 120.f, 240.f, 480.f, 960.f, 1920.f}) {
        for (const auto& row : ROWS) {
          if (row.lights != 0 && !scene.lights) continue;
          sss::Settings settings = Defaults();
          settings.samples = samples;
          settings.thin_light = row.thin_light;
          settings.coloured = row.coloured;
          settings.sun_disk = row.sun_disk;
          char name[160];
          std::snprintf(name, sizeof(name), "%s %s, Length %4.0f, %s", scene.name, full ? "100%" : " 58%", samples, row.name);
          time_row(name, [&](bool fresh_side) {
            if (fresh_side) {
              use_passes(fresh, &old);
            } else {
              use_passes(old, nullptr);
            }
            return measure(row, settings, frame, full);
          });
        }
      }
    }
  }
  // Resolution below Full (the add-on's 3/4, 1/2 and 1/4; its low march over a smaller texture, fewer samples): BendShader
  // takes the twins there at every Length until this is timed. Each form at its cut Length and the next one up, 100% and
  // 58% render scale, the box scene: "shipped" (ref_ against the pick: the twins, ref_'s bytes; within noise) and "skip
  // forced" (ref_ against new_ in every slot but the *_steps ones, the twins off: numbers for a later cut, nothing ships
  // them).
  constexpr std::array<float, ROWS.size()> CUT_LENGTHS = {480.f, 240.f, 240.f, 960.f, 960.f, 960.f};  // ROWS' order
  const std::array<Frame, 2> box_frames = {MakeFrame(width, height, SkipBoxScene(), BOX_SUN),
                                           ScaledFrame(width, height, render_width, render_height, SkipBoxScene(), BOX_SUN)};
  for (const float resolution : {0.75f, 0.5f, 0.25f}) {
    for (const bool full : {true, false}) {
      for (size_t index = 0; index < ROWS.size(); ++index) {
        const Row& row = ROWS[index];
        for (const float samples : {CUT_LENGTHS[index], CUT_LENGTHS[index] * 2.f}) {
          sss::Settings settings = Defaults();
          settings.samples = samples;
          settings.thin_light = row.thin_light;
          settings.coloured = row.coloured;
          settings.sun_disk = row.sun_disk;
          settings.resolution = resolution;
          char name[160];
          std::snprintf(name, sizeof(name), "box %s, Resolution %.2f, Length %4.0f, %s", full ? "100%" : " 58%", resolution, samples, row.name);
          const Frame& frame = box_frames[full ? 0 : 1];
          time_row(std::string(name) + ", shipped", [&](bool fresh_side) {
            if (fresh_side) {
              use_passes(fresh, &old);
            } else {
              use_passes(old, nullptr);
            }
            return measure(row, settings, frame, full);
          });
          time_row(std::string(name) + ", skip forced (numbers)", [&](bool fresh_side) {
            sss::internal::use_skip_twins = !fresh_side;
            use_passes(fresh_side ? fresh : old, nullptr);
            const double milliseconds = measure(row, settings, frame, full);
            sss::internal::use_skip_twins = true;
            return milliseconds;
          });
        }
      }
    }
  }
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;

  const Frame frame = MakeFrame(width, height, SkipBoxScene(), BOX_SUN);
  const ShogunInputs inputs = MakeShogunInputs(frame, false);
  const Texture output = MakeTexture(width, height, DXGI_FORMAT_R8_UNORM, nullptr, 0, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> output_uav;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(output.texture.Get(), nullptr, output_uav.GetAddressOf())));
  for (const std::string pass : {"s2_sss00", "s2_sss01"}) {
    const auto before = LoadCso((folder / ("ref_" + pass + ".cso")).string());
    const auto after = LoadCso((folder / ("new_" + pass + ".cso")).string());
    for (const float samples_row : {0.f, 1.f, 2.f, 5.f}) {
      const auto settings = ShogunInjection({{offsetof(shogun2::ShaderInjectData, sss_samples), samples_row}});
      const int samples = 120 << static_cast<int>(samples_row);
      time_row("Shogun 2 " + pass + ", " + std::to_string(samples) + " samples" + ((samples_row == 0.f) ? " (the default)" : ""), [&](bool fresh_side) {
        return frame_milliseconds([&] {
          RunShogunPass(frame, inputs, output, output_uav.Get(), fresh_side ? after.Get() : before.Get(), pass == "s2_sss00", true, settings.Get(), {}, false);
        });
      });
    }
  }
  std::printf("rows %s %zu", picks_only ? "picked" : "timed", rows_run);
  if (rows != nullptr) {
    std::printf(" of %zu listed", rows->size());
  }
  std::printf("; picks: %zu same, %zu differ, %zu none\n", pick_classes[0], pick_classes[1], pick_classes[2]);
  CHECK(rows == nullptr || (!rows->empty() && rows_run == rows->size()));
  sss::internal::runtime.objects = {};
}
#endif

#ifndef SSS_ROW_BEFORE
// --light-forms-time (R-817 Step A's timing, run.ps1 -LightFormsTime, exclusive ticket): case 18's builds against the march
// before them on the hardware GPU at 3840 x 2160, each the median of 30 frames of the light mode's first light draw (the
// pick and the march), K = 8 turns (A B A' B' x 2: TimeRow). Pairings: A (the march before and sss_lights against the
// shipped forms and sss_lights_reach, L1 on: what ships once S0c passes), A-off (the same with light_cull 0: the shipped
// path until then, in L1-off frames and with MSAA), L3 (the shipped forms against their first-hit twin, fh_), skip (the
// light forms' noskip twins against the block-skip ones, L1 on: LIGHT_SKIP_LENGTH's cut). Rows: case 18's box, dense,
// far lights and all in reach; 8 and 32 torches; 100% and 58%; Length 60, 240, 480, 960, 1920 (skip: 480, 960, 1920);
// Auto Thickness on: box, 32 torches, Length 240 and 1920; Precise on: box, 32 torches, Length 240 and 1920 (A, A-off);
// sentinels at 67% (DLSS Quality, F2): box and dense, 32 torches, Length 240 and 960 (A, A-off). MakeDevice turns
// the forms' Length cut off: every form at every Length. `shares` (--light-forms-time --shares): R-861's untimed shares
// instead (the rows below, in the branch).
static void TimeLightForms(const std::string& before_folder, bool shares) {
  std::printf("R-817 Step A: the torch light forms' times on the hardware GPU at 3840 x 2160 (K = 8)\n");
  MakeDevice();
  auto& runtime = sss::internal::runtime;
  auto& objects = runtime.objects;
  sss::internal::use_skip_twins = true;
  const auto folder = std::filesystem::path(before_folder).parent_path() / "light_cso";
  const LightForms own = LoadLightForms(folder, "own_");
  const LightForms first_hit = LoadLightForms(folder, "fh_");
  // The noskip twins in the block-skip forms' slots (100%, Auto off): the twin at every Length.
  LightForms noskip = own;
  for (size_t index = 0; index < noskip.forms.size(); ++index) {
    if ((index & 3) == 0) noskip.forms[index] = own.noskip[index >> 2];
  }
  ComPtr<ID3D11ComputeShader> reach;
  ComPtr<ID3D11ComputeShader> plain;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(__sss_lights_reach.data(), __sss_lights_reach.size(), nullptr, reach.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateComputeShader(__sss_lights.data(), __sss_lights.size(), nullptr, plain.GetAddressOf())));
  const auto box_scene = SkipBoxScene();
  const auto dense_scene = SkipDenseScene();
  const auto distant = DistantLights();
  const auto around = AroundLights();
  const auto torches = SkipTorches();
  struct Scene {
    const char* name;
    const std::vector<Box>* boxes;
    const std::vector<LightInstance>* lights;
  };
  const std::array<Scene, 4> scenes = {{{"box", &box_scene, &torches}, {"dense", &dense_scene, &torches}, {"far lights", &box_scene, &distant},
                                        {"all in reach", &box_scene, &around}}};
  struct Pairing {
    const char* name;
    std::function<void()> before;
    std::function<void()> after;
    bool cull;
  };
  const Pairing a = {"A", UseLightForms(nullptr, plain), UseLightForms(&own, reach), true};
  const Pairing a_off = {"A-off", UseLightForms(nullptr, plain), UseLightForms(&own, reach), false};
  const Pairing l3 = {"L3", UseLightForms(&own, reach), UseLightForms(&first_hit, reach), true};
  const Pairing skip = {"skip", UseLightForms(&noskip, reach), UseLightForms(&own, reach), true};
  const auto time = [&](const Scene& scene, const Frame& frame, UINT render_width, UINT render_height, const char* scale, uint32_t wanted,
                        const sss::Settings& settings, const Pairing& pairing) {
    const auto buffer = MakeBuffer(static_cast<UINT>(scene.lights->size() * sizeof(LightInstance)), D3D11_BIND_VERTEX_BUFFER, scene.lights->data());
    const lights::Instances drawn = {.buffer = buffer.Get(), .count = static_cast<UINT>(scene.lights->size()), .stride = sizeof(LightInstance),
                                     .position = offsetof(LightInstance, light), .colour = offsetof(LightInstance, colour)};
    char name[160];
    std::snprintf(name, sizeof(name), "%-5s %s %s, %2u torches, Length %4.0f%s%s", pairing.name, scene.name, scale, wanted, settings.samples,
                  settings.auto_thickness ? ", Auto" : "", settings.precise ? ", Precise" : "");
    TimeRow(name, "before", "after", [&](bool after_side) {
      lights::internal::light_cull_test = pairing.cull;
      use_light_forms = (after_side ? pairing.after : pairing.before);
      twattila::frame_history::render_width = render_width;
      twattila::frame_history::render_height = render_height;
      REQUIRE(LightFrames(frame, std::span<const LightInstance>(*scene.lights), wanted, 0.f, 0, settings));
      const double milliseconds = GpuMilliseconds([&] {
        ++runtime.frame;
        runtime.computed_frame = runtime.frame;
        lights::OnLightDraw(context.Get(), drawn);
      });
      twattila::frame_history::render_width = 0;
      twattila::frame_history::render_height = 0;
      return milliseconds;
    }, 8);
  };
  if (shares) {
    // --shares (R-861 R1's untimed shares, sss42_1208): A (L1 off below 100%, F1: A = A-off) at 67% Length 480 and at
    // 50%, 33% and 75% at Length 240 and 480; the four scenes, 8 and 32 torches.
    struct Share {
      const char* name;
      UINT width;
      UINT height;
      std::vector<float> lengths;
    };
    const std::array<Share, 4> untimed = {{{" 67%", 2560, 1440, {480.f}},
                                           {" 50%", 1920, 1080, {240.f, 480.f}},
                                           {" 33%", 1280, 720, {240.f, 480.f}},
                                           {" 75%", 2880, 1620, {240.f, 480.f}}}};
    for (const Scene& scene : scenes) {
      for (const Share& share : untimed) {
        const Frame frame = ScaledFrame(3840, 2160, share.width, share.height, *scene.boxes, BOX_SUN);
        for (const uint32_t wanted : {8u, 32u}) {
          for (const float length : share.lengths) {
            sss::Settings settings = Defaults();
            settings.samples = length;
            time(scene, frame, share.width, share.height, share.name, wanted, settings, a);
          }
        }
      }
    }
  } else {
    for (const Scene& scene : scenes) {
      for (const bool full : {true, false}) {
        const Frame frame = (full ? MakeFrame(3840, 2160, *scene.boxes, BOX_SUN) : ScaledFrame(3840, 2160, 2227, 1253, *scene.boxes, BOX_SUN));
        const UINT render_width = (full ? 0 : 2227);
        const UINT render_height = (full ? 0 : 1253);
        const char* scale = (full ? "100%" : " 58%");
        for (const uint32_t wanted : {8u, 32u}) {
          for (const float length : {60.f, 240.f, 480.f, 960.f, 1920.f}) {
            sss::Settings settings = Defaults();
            settings.samples = length;
            for (const Pairing* pairing : {&a, &a_off, &l3}) time(scene, frame, render_width, render_height, scale, wanted, settings, *pairing);
            if (full && length >= 480.f) time(scene, frame, render_width, render_height, scale, wanted, settings, skip);
            if (std::string(scene.name) != "box" || wanted != 32 || (length != 240.f && length != 1920.f)) continue;
            settings.auto_thickness = true;
            for (const Pairing* pairing : {&a, &a_off}) time(scene, frame, render_width, render_height, scale, wanted, settings, *pairing);
            settings.auto_thickness = false;
            settings.precise = true;
            for (const Pairing* pairing : {&a, &a_off}) time(scene, frame, render_width, render_height, scale, wanted, settings, *pairing);
          }
        }
      }
      if (scene.lights != &torches) continue;
      const Frame sentinel = ScaledFrame(3840, 2160, 2560, 1440, *scene.boxes, BOX_SUN);
      for (const float length : {240.f, 960.f}) {
        sss::Settings settings = Defaults();
        settings.samples = length;
        for (const Pairing* pairing : {&a, &a_off}) time(scene, sentinel, 2560, 1440, " 67%", 32, settings, *pairing);
      }
    }
  }
  lights::internal::light_cull_test = false;
  sss::internal::use_skip_twins = false;
}
#endif

// --owner-gpu (R-621's speed gate, kab2_1204 MUST-2; run.ps1 -OwnerGpu, exclusive): the module's 12 Bend forms as
// df50b413d had them (base_: before R-621) against this tree's default (own_: the owned yield, the march loops
// df50b413d's) and Precise's (prc_: BEND_SSS_PRECISE_POSITIONS), on the hardware GPU at 3840 x 2160,
// TimeBlockSkip's way (TimeRow: the median of 30 frames, in turns). Rows: plain, the shipped default (Banners 0.35 +
// Coloured), extended_find (Softer), the light mode with 32 torches; Length 240 (the default), 960 and 1920; 100%, 58%
// and 50% render scale; the box scene with the sun off screen and in view (no light rows).
static void TimeOwner(const std::string& before_folder) {
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  std::printf("--owner-gpu: df50b413d's Bend forms against this tree's default and Precise at %u x %u\n", WIDTH, HEIGHT);
  MakeDevice();
  const BendForms base = LoadBendForms(before_folder, "base_");
  const std::array<std::pair<BendForms, const char*>, 2> trees = {{{LoadBendForms(before_folder, "own_"), "default"},
                                                                   {LoadBendForms(before_folder, "prc_"), "Precise"}}};
  const std::vector<LightInstance> torches = SkipTorches();
  const auto buffer = MakeBuffer(static_cast<UINT>(torches.size() * sizeof(LightInstance)), D3D11_BIND_VERTEX_BUFFER, torches.data());
  const lights::Instances drawn = {.buffer = buffer.Get(), .first = 0, .count = static_cast<UINT>(torches.size()), .stride = sizeof(LightInstance),
                                   .position = offsetof(LightInstance, light), .colour = offsetof(LightInstance, colour)};
  auto& runtime = sss::internal::runtime;
  struct Row {
    const char* name;
    float thin_light;
    bool coloured;
    float sun_disk;
    uint32_t lights;
  };
  constexpr std::array<Row, 4> ROWS = {{{"plain (Banners 0)", 0.f, false, 0.f, 0},
                                        {"extended (Banners 0.35 + Coloured: the default)", 0.35f, true, 0.f, 0},
                                        {"extended_find (Softer)", 0.f, false, 0.5f, 0},
                                        {"light mode, 32 torches", 0.f, false, 0.f, 32}}};
  struct Scene {
    const char* name;
    Vector sun;
    bool lights;  // the light mode's rows too
  };
  const std::array<Scene, 2> scenes = {{{"box", BOX_SUN, true}, {"box, sun in view", SKIP_SUN_IN_VIEW, false}}};
  const std::vector<Box> boxes = SkipBoxScene();
  for (const auto& scene : scenes) {
    for (const float share : {1.f, 0.58f, 0.5f}) {
      const auto render_width = static_cast<UINT>(std::lround(WIDTH * share));
      const auto render_height = static_cast<UINT>(std::lround(HEIGHT * share));
      const bool full = share == 1.f;
      const Frame frame = full ? MakeFrame(WIDTH, HEIGHT, boxes, scene.sun) : ScaledFrame(WIDTH, HEIGHT, render_width, render_height, boxes, scene.sun);
      for (const float samples : {240.f, 960.f, 1920.f}) {
        for (const auto& row : ROWS) {
          if (row.lights != 0 && !scene.lights) continue;
          sss::Settings settings = Defaults();
          settings.samples = samples;
          settings.thin_light = row.thin_light;
          settings.coloured = row.coloured;
          settings.sun_disk = row.sun_disk;
          const bool thin = row.thin_light > 0.f;
          for (const auto& [tree, tree_name] : trees) {
            char name[160];
            std::snprintf(name, sizeof(name), "%s %3.0f%%, Length %4.0f, %s", scene.name, share * 100.f, samples, row.name);
            TimeRow(name, "base", tree_name, [&](bool tree_side) {
              REQUIRE(sss::internal::Prepare(device.Get(), WIDTH, HEIGHT));
              UseBendForms(tree_side ? tree : base);
              twattila::frame_history::render_width = full ? 0 : render_width;
              twattila::frame_history::render_height = full ? 0 : render_height;
              if (row.lights == 0) return GpuMilliseconds([&] { RunFrame(frame, settings, thin); });
              REQUIRE(LightFrames(frame, std::span(torches), row.lights, 0.f, 0, settings));
              return GpuMilliseconds([&] {
                ++runtime.frame;
                runtime.computed_frame = runtime.frame;
                lights::OnLightDraw(context.Get(), drawn);
              });
            });
          }
        }
      }
    }
  }
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;
  runtime.objects = {};
}

#ifndef SSS_ROW_BEFORE
static void TestRenderedDepth(UINT render_width, UINT render_height) {
  std::printf("20. the depth copy below 100%%, %u x %u\n", render_width, render_height);
  MakeDevice();
  constexpr UINT WIDTH = 480;
  constexpr UINT HEIGHT = 270;
  const UINT written_width = (render_width + 7) / 8 * 8;  // whole groups
  const UINT written_height = (render_height + 7) / 8 * 8;
  auto& objects = sss::internal::runtime.objects;
  const std::vector<Box> boxes = SkipBoxScene();
  const std::vector<LightInstance> torches = SkipTorches();
  const Camera camera = MakeCamera(render_width, render_height);
  sss::Settings softer = Defaults();
  softer.sun_disk = 0.5f;
  sss::Settings half = Defaults();
  half.resolution = 0.5f;
  sss::Settings blurred = Defaults();
  blurred.softness = 2.f;
  struct Case {
    const char* name;
    Vector sun;
    sss::Settings settings = Defaults();
    uint32_t lights = 0;
    int least = 100;  // pixels in shadow
  };
  const std::array<Case, 7> cases = {{{.name = "box", .sun = BOX_SUN},
                                      {.name = "rays off the right edge", .sun = SunAt(camera, 1.3f, 1.3f, false), .least = -1},
                                      {.name = "rays off the bottom edge", .sun = SunAt(camera, 0.7f, 0.4f, true), .least = -1},
                                      {.name = "Softer", .sun = BOX_SUN, .settings = softer},
                                      {.name = "Softness", .sun = BOX_SUN, .settings = blurred},
                                      {.name = "Resolution 1/2", .sun = BOX_SUN, .settings = half},
                                      {.name = "torches 32", .sun = BOX_SUN, .lights = 32}}};
  constexpr std::array<float, 3> LEFT_OVER = {1.f, 0.f, 0.995f};  // the sky, the near plane, a wall in the scene's range
  REQUIRE(sss::internal::Prepare(device.Get(), WIDTH, HEIGHT));
  twattila::frame_history::render_width = render_width;
  twattila::frame_history::render_height = render_height;
  for (const auto& test : cases) {
    const Frame frame = ScaledFrame(WIDTH, HEIGHT, render_width, render_height, boxes, test.sun);
    const std::vector<float> scene = ReadView<float>(frame.depth.srv.Get());
    std::array<std::vector<std::vector<uint8_t>>, LEFT_OVER.size()> occlusions;
    std::array<std::vector<std::vector<uint32_t>>, LEFT_OVER.size()> lit;
    int wrong_rendered = 0;
    int wrong_rest = 0;
    const auto run_side = [&](size_t side) {
      const std::array<float, 4> left_over = {LEFT_OVER[side], 0.f, 0.f, 0.f};
      context->ClearUnorderedAccessViewFloat(objects.depth_uav.Get(), left_over.data());
      if (test.lights == 0) {
        occlusions[side].push_back(ReadView<uint8_t>(RunFrame(frame, test.settings)));
      } else {
        REQUIRE(LightFrames(frame, std::span<const LightInstance>(torches), test.lights));
        lit[side].push_back(ReadView<uint32_t>(objects.lights.mask_uav.Get()));
        occlusions[side].push_back(ReadView<uint8_t>(objects.occlusion_srv.Get()));
      }
      const std::vector<float> depth = ReadView<float>(objects.depth_srv.Get());
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const size_t pixel = (static_cast<size_t>(y) * WIDTH) + x;
          if (x < render_width && y < render_height) {
            wrong_rendered += (depth[pixel] == scene[pixel]) ? 0 : 1;
          } else if (x >= written_width || y >= written_height) {
            wrong_rest += (depth[pixel] == LEFT_OVER[side]) ? 0 : 1;
          }
        }
      }
    };
    RunFrame(frame, test.settings);  // the rows' textures made
    for (int run = 0; run < RACY_RUNS; ++run) {
      for (size_t side = 0; side < LEFT_OVER.size(); ++side) run_side(side);
    }
    std::printf("  %s: %d rendered pixels not the scene's depth, %d pixels past them written\n", test.name, wrong_rendered, wrong_rest);
    CHECK(wrong_rendered == 0);
    CHECK(wrong_rest == 0);
    for (size_t side = 1; side < LEFT_OVER.size(); ++side) {
      const auto run_sides = [&] {
        for (int run = 0; run < RACY_RUNS; ++run) {
          run_side(side);
          run_side(0);
        }
      };
      CompareRacyRuns("the occlusion, whatever lies past the rendered part", occlusions[side], occlusions[0], run_sides, uint8_t{127}, test.least,
                      1.0 / 250);
    }
    for (const auto& runs : lit) {
      CHECK(std::ranges::all_of(runs, [&](const std::vector<uint32_t>& bits) { return bits == lit[0][0]; }));
    }
  }
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;
}
#endif

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: tests.exe <fc24dbce's plain shaders> [--time]\n");
    return 2;
  }
  const std::string mode = (argc > 2) ? argv[2] : "";
#ifdef SSS_ROW_BEFORE
  // run.ps1's build on 50ba8be34's header: case 15's Full outputs alone, next to the shaders.
  if (mode != "--resolution-dump") return 2;
  std::ofstream file(std::string(argv[1]) + "\\resolution_full.bin", std::ios::binary);
  for (const auto& output : FullOutputs(argv[1])) {
    const uint64_t size = output.size();
    file.write(reinterpret_cast<const char*>(&size), sizeof(size));
    file.write(reinterpret_cast<const char*>(output.data()), static_cast<std::streamsize>(output.size()));
  }
  std::printf("case 15's Full outputs on 50ba8be34's header: %s\n", file.good() ? "written" : "NOT WRITTEN");
  return file.good() ? 0 : 1;
#else
  if (mode == "--block-skip-gpu" || mode == "--block-skip-time-small" || mode == "--block-skip-picks") {
    // R-834: --rows <file> (one row name a line, as the rows print them): only those rows.
    std::set<std::string> listed;
    if (argc > 4 && std::string(argv[3]) == "--rows") {
      std::ifstream file(argv[4]);
      REQUIRE(file.good());
      for (std::string line; std::getline(file, line);) {
        if (!line.empty() && line.back() == '\r') {
          line.pop_back();
        }
        if (!line.empty()) {
          listed.insert(line);
        }
      }
    } else {
      REQUIRE(argc == 3);
    }
    const std::set<std::string>* rows = (argc > 4 ? &listed : nullptr);
    if (mode == "--block-skip-gpu") {
      TimeBlockSkip(argv[1], 3840, 2160, rows, false);
    } else {
      TimeBlockSkip(argv[1], 480, 270, rows, mode == "--block-skip-picks");
    }
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--gpu-cases") {
    TestOneWriter(argv[1]);
    TestBlockSkip(argv[1], SkipForm::NO_SKIP_4K);
    TestBlockSkipShogun2(argv[1], SkipForm::NO_SKIP_4K);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--block-skip-4k") {
    TestBlockSkip(argv[1], SkipForm::NO_SKIP_4K);
    TestBlockSkipShogun2(argv[1], SkipForm::NO_SKIP_4K);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--block-skip-before-4k") {
    TestBlockSkip(argv[1], SkipForm::BEFORE_4K);
    TestBlockSkipShogun2(argv[1], SkipForm::BEFORE_4K);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--writes-diagnosis") {
    writes_diagnosis = true;
    TestBlockSkip(argv[1], SkipForm::NO_SKIP_4K);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--owner-gpu") {
    TimeOwner(argv[1]);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--near-light") {
    TestNearLight(argv[1]);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--rim") {
    TestRim(argv[1]);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--rendered-depth") {
    TestRenderedDepth(278, 157);
    TestRenderedDepth(280, 160);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--leftovers") {
    TestLeftovers(argv[1]);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--light-forms-time") {
    TimeLightForms(argv[1], argc > 3 && std::string(argv[3]) == "--shares");
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--light-forms-gpu") {
    TestLightFormsGpu(argv[1]);
    TestLightFormsCut(3840, 2160);
    TestLitOutput(argv[1]);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--replay") {
    TestReplay();
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--shogun2") {
    TestShogun2(argv[1]);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode == "--block-skip") {
    TestBlockSkip(argv[1], SkipForm::BEFORE_SMALL);
    TestBlockSkipShogun2(argv[1], SkipForm::BEFORE_SMALL);
    std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (mode != "--time-only") {
    TestRowsOff(argv[1]);
    TestAutoThickness();
    TestBanner(argv[1]);
    TestSofter();
    TestTorches();
    TestLightFormsCut(960, 540);
    TestBattleLights(argv[1]);
    TestReplay();
    TestRowsTurnedOff();
    TestLeftovers(argv[1]);
    TestShogun2(argv[1]);
    TestShogun2Banners(argv[1]);
    TestScreenSteps(argv[1]);
    TestSameSurface(argv[1]);
    TestTiers();
    TestBlockSkip(argv[1], SkipForm::BEFORE_SMALL);
    TestBlockSkipShogun2(argv[1], SkipForm::BEFORE_SMALL);
    TestResolution(argv[1]);
    TestRenderedDepth(278, 157);
    TestRenderedDepth(280, 160);
  }
  if (mode == "--time" || mode == "--time-only") Time(argv[1]);
  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
#endif
}
