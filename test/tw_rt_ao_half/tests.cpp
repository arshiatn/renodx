// RT AO at Half Resolution (NVIDIA)'s two filters against RTXPT 1.9.0 (R-1994 T-1, brief_a2_1221.md section 5): the
// helper's own rt_ao_filter.hlsl (AO_SPATIAL, AO_TEMPORAL, compiled as build.ps1 compiles them) and its own history rule
// (rt_d3d12.hpp's lines, cut out by run.ps1) over made-up frames, against a CPU reference written from RTXPT's text
// (rtxpt_ao.hpp).
// Bar: every texel of the filtered, history and final image equals the reference, or is one 8-bit step apart where the
// reference's value before rounding lies within 1e-4 of the half step. 0 exceptions. The set of the history a run only
// reads must stay as it was. On the graphics card (T-1 and T-2 in one run) the half step is 0.1 step wide on each side:
// Direct3D lets a float become a UNORM with 0.6 ULP (D3D11.3 functional spec 3.2.3.6), and `camera` takes `turned`'s range
// too: a division may be off by an ULP there (3.1.3.1). Both named before any run on a card.
// The log counts the texels that needed more than the brief's 1e-4. With 1e-4 and no range in `camera`, the software
// device (used until 12-22) had 0 texels past the bar in all three plays.
// Not RTXPT's own, so not shown by a difference here:
//   [OURS-9b] the camera-only motion of `camera` and `turned`: RTXPT always reads its motion texture.
//   [OURS-10] every frame without history but a play's first: RTXPT's AO has no such rule (its depth test alone decides).
//   Left out: RTXPT's min with the material's AO (AOTemporalUpscale.hlsl:166-172), which the game does not have.
// Not covered: the trace pass (it writes ao_view_z), the barriers, the registers of the textures (bound by name; the
// constants stand in the helper's own order), the rule's UINT32_MAX term (a restored scene's frame 0).
// Plays, 15 frames each, 3840 x 2160 then 2227 x 1253 (half 1114 x 627):
//   camera  no motion texture: a camera stepping sideways and up with a new jitter each frame, at 2227 x 1253 turned by 90
//           degrees. Exact in float32: places on a grid of 1/2048 of the screen, depths and steps that divide without a rest.
//   motion  the motion texture (1/16 pixel steps, some off the screen or on its very edge; its z, in blocks, the camera's change of
//           depth and up to 8% or 30% of the pixel's depth more), a turned camera that rolls and moves forward. Every fifth frame's
//           motion says no depth (an older add-on's): then the static world's is expected, what stands in z never read.
//   turned  no motion texture, the same camera: its last places are not exact in float32, so the bar takes
//           the reference's range over a last place moved by up to 1/256 pixel [OURS: the brief's bar names no such play]. A float32 copy of
//           the formula was off by 1/467 pixel at worst over these frames (a2_tests_check, 12-22).
// Each scene: a ragged sky, a floor in terraces, a step edge, posts 1 to 3 pixels wide, a patch whose depth
// changes from pixel to pixel, one whose depth changes from frame to frame (some within 10%, some not); 1-ray AO (0 or 1)
// and any 8-bit AO in turn. No history on: the first frame, Ray Reconstruction turned on or off, a gap in the frames, a new
// size, a camera that is not rigid and the frame after it.
// Two of the patch's depths lie 1.0513 apart: within 5% of the farther one (RTXPT's device-depth test seen in view z), past
// 5% of the nearer one.
// Setup checks: no depth test within 1e-5 (relative) of its threshold; values at 1/10, 1/6, 3/10, 1/2, 7/10, 5/6 and 9/10 of
// a step (T-2's list) in the final images; else the scene is void.
// CONTROLS, each must fail the bar somewhere, or the test is void: MUTANTS below, the history taken on each frame that must
// have none, the two sets never swapped.
// And without the card, first: when the helper starts its denoisers' and the upscaler's histories again, who does at a cut, and which
// readers of the shared motion are told that its z is the change of the view depth (ResetRules).
// rt_ao_half.exe <repository> <folder of dxcompiler.dll and dxil.dll>, or "rules": those lines alone
#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/camera_rows.hpp"
#include "../../src/games/twattila/dlaa_helper/nrd_d3d12.hpp"
#include "../../src/games/twattila/dlaa_helper/rt_reuse_bits.h"
#include "../../src/games/twattila/dlaa_helper/rt_rrg_constants.h"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "./rtxpt_ao.hpp"

using Microsoft::WRL::ComPtr;

namespace twattila::dlaa_helper {

#include "host_types.inc"  // run.ps1: AoDenoiser, AoDenoising, AoDenoisingOf

// The helper's history rule for the chain: rt_d3d12.hpp's own lines over the members they name.
struct HostRule {
#include "host_bits.inc"  // AO_FORM_*
  std::array<float, 4> eye_ = {};  // none: the pictures' places are from the map's origin, the rows go out as sent
#include "host_eye.inc"  // EyeRows
  std::optional<AoDenoising> ao_denoising_;
  uint32_t ao_half_frame_ = UINT32_MAX;
  std::array<uint32_t, 2> ao_half_size_ = {};
  std::array<float, 16> ao_half_view_projection_ = {};
  uint32_t ao_half_parity_ = 0;

  // The pass's b2 words for this frame; the chain then counts as run.
  std::array<uint32_t, 20> Run(const dlaa_bridge::Shared& shared, uint32_t frame, bool ao_moved, bool ao_motion_depth) {
    constexpr struct {
      bool truth = false;
    } ao_test;
    constexpr bool ao_guides = false;
    constexpr bool rrg_shows = false;  // AMD's Ray Regeneration draws nothing here
    constexpr uint32_t version = dlaa_bridge::VERSION;
    // clang-format off: in the helper's order
#include "host_reset.inc"      // denoisers_restart
#include "host_history.inc"    // continued, cameras_rigid
#include "host_constants.inc"  // ao_constants
#include "host_kept.inc"       // this run kept as the last one
    // clang-format on
    return ao_constants;
  }
};

// Who starts again at a camera cut by the add-on's words (RT_SCENE_RESET, RT_DI_RESET): BeginRrg's line, ReSTIR GI's, Path-Traced
// Ambient's kept sky and NEE-AT's lists.
struct CutRule {
#include "host_scene_reset.inc"  // SceneReset

  static bool Rrg(const dlaa_bridge::Shared& shared, uint32_t version = dlaa_bridge::VERSION) {
    struct {
      bool cut = false;
    } ask;
#include "host_rrg_cut.inc"
    return ask.cut;
  }

  // last_faces_fit: the drawn normals of the last frame are there, or none are kept.
  static bool GiGoesOn(const dlaa_bridge::Shared& shared, bool last_faces_fit = true) {
    constexpr bool history_valid_ = true;
    constexpr bool no_temporal = false;
    constexpr uint32_t frame = 7;
    constexpr uint32_t reuse_frame_ = 6;
    constexpr std::array<uint32_t, 2> reuse_size = {1920, 1080};
    constexpr std::array<uint32_t, 2> reuse_size_ = reuse_size;
    constexpr uint32_t PATH_REUSE_HISTORY = 1;
    uint32_t flags = 0;
#include "host_gi_history.inc"
    return flags != 0;
  }

  static bool SkyGoesOn(const dlaa_bridge::Shared& shared) {
    constexpr bool history_valid_ = true;
    constexpr uint32_t frame = 7;
    constexpr uint32_t sky_frame_ = 6;
    constexpr std::array<uint32_t, 3> sky_size = {1920, 1080, 2};
    constexpr std::array<uint32_t, 3> sky_size_ = sky_size;
#include "host_sky_history.inc"
    return sky_history;
  }

  // Its state's own rule is tw_rt_neeat's (part 1); here a trace after a whole one, unless the host makes it forget.
  struct Neeat12 {
    static constexpr size_t TO_PREVIOUS_OFFSET = 0;
  };
  struct Neeat {
    struct State {
      bool forgotten = false;
      void Forget() { forgotten = true; }
      bool StartsOver(uint32_t, uint32_t, uint32_t, uint32_t) const { return forgotten; }
    } state;
    uint32_t ListSize() const { return 0; }
  };
  static bool NeeatGoesOn(const dlaa_bridge::Shared& shared) {
    constexpr uint32_t frame = 7;
    constexpr uint32_t NO_MATCHING_LIGHT = 0xFFFFFFFFu;
    std::array<uint32_t, 3> last_torches = {0, 1, 2};
    const uint32_t listed_lights_ = static_cast<uint32_t>(last_torches.size());
    struct {
      uint8_t* neeat_data;
    } upload = {.neeat_data = reinterpret_cast<uint8_t*>(last_torches.data())};
    const auto* slot = &upload;
    Neeat neeat_;
#include "host_neeat_cut.inc"
    return std::ranges::find(last_torches, NO_MATCHING_LIGHT) == last_torches.end();
  }
};

#include "di_bits.inc"  // DI_OBJECT_MOTION, DI_OBJECT_DEPTH

// Which readers of the shared motion hear, each by its own request's line, that its z holds the change of the view depth.
struct DepthRule {
  struct Heard {
    bool motion = false;
    bool depth = false;
    bool operator==(const Heard&) const = default;
  };

  // The shared motion texture: its format, and that it is there.
  struct Motion {
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    ID3D12Resource* Get() const { return reinterpret_cast<ID3D12Resource*>(uintptr_t{64}); }
    const Motion* operator->() const { return this; }
    D3D12_RESOURCE_DESC GetDesc() const { return {.Format = format}; }
  };
  Motion motion_;
  std::array<ID3D12Resource*, 1> bounce_motion_views_ = {motion_.Get()};  // named already

#include "host_nrd_motion.inc"    // NrdMotion
#include "host_motion_depth.inc"  // MotionHasDepth
  ID3D12Resource* NamedMotion(const dlaa_bridge::Shared& shared) const { return NrdMotion(shared); }

  Heard ReservoirPt(const dlaa_bridge::Shared& shared) const {
    ID3D12Resource* const gi_motion = NrdMotion(shared);
    struct {
      bool game_motion;
      bool game_depth;
    } pt_frame;
#include "host_pt_motion.inc"
    return {.motion = pt_frame.game_motion, .depth = pt_frame.game_depth};
  }

  Heard ReservoirGi(const dlaa_bridge::Shared& shared) const {
    ID3D12Resource* const gi_motion = NrdMotion(shared);
    const uint32_t roles = 0u
#include "host_gi_motion.inc"
        ;
    return {.motion = (roles & GI_OBJECT_MOTION) != 0, .depth = (roles & GI_OBJECT_DEPTH) != 0};
  }

  Heard ReservoirDi(const dlaa_bridge::Shared& shared) const {
    constexpr bool passes = true;
    struct {
      ID3D12PipelineState* neeat = nullptr;
      std::vector<std::pair<ID3D12Resource*, D3D12_RESOURCE_STATES>> textures;
      std::array<uint32_t, 3> di_pass = {};
    } decided;
#include "host_di_motion.inc"
    return {.motion = (decided.di_pass[2] & DI_OBJECT_MOTION) != 0, .depth = (decided.di_pass[2] & DI_OBJECT_DEPTH) != 0};
  }

  Heard AmbientFilter(const dlaa_bridge::Shared& shared) const {
#include "host_ao_motion.inc"  // ao_moved, ao_motion_depth
    const uint32_t form = HostRule().Run(shared, 7, ao_moved, ao_motion_depth)[18];
    return {.motion = (form & HostRule::AO_FORM_MOTION) != 0, .depth = (form & HostRule::AO_FORM_MOTION_DEPTH) != 0};
  }

  Heard Rrg(const dlaa_bridge::Shared& shared) const {
    constexpr bool lobe_guide = false;
    constexpr bool rrg_squared_lobe_ = false;
    ID3D12Resource* const moved = NrdMotion(shared);
    struct {
      uint32_t flags;
    } request = {
#include "host_rrg_flags.inc"
    };
    return {.motion = (request.flags & RRG_GAME_MOTION) != 0, .depth = (request.flags & RRG_GAME_DEPTH) != 0};
  }
};

}  // namespace twattila::dlaa_helper

namespace {

namespace bridge = twattila::dlaa_bridge;
using rtxpt_ao::Size;

constexpr Size SCREEN = {.width = 3840, .height = 2160};
constexpr Size ODD = {.width = 2227, .height = 1253};
constexpr double TIE = 0.1;  // 8-bit steps from the half step
constexpr double TIE_BRIEF = 1e-4;
constexpr double LEAST_MARGIN = 1e-5;  // relative
constexpr double PLACE_ERROR = 1.0 / 256.0;
constexpr std::array<double, 7> STEP_PARTS = {1.0 / 10.0, 1.0 / 6.0, 3.0 / 10.0, 1.0 / 2.0, 7.0 / 10.0, 5.0 / 6.0, 9.0 / 10.0};
constexpr float NOT_RIGID_SCALE = 2.f;  // a camera's depth row that is not of unit length

enum class Play {
  CAMERA,
  MOTION,
  TURNED,
};
constexpr std::array<const char*, 3> PLAY_NAMES = {"camera", "motion", "turned"};

struct Frame {
  uint32_t number = 0;
  Size size;
  bool reconstructed = false;
  bool rigid = true;
  bool history = false;  // the design's 4.5 by hand: NRD-Sample's reset on a switch, not RTXPT's [OURS-10]
  const char* what = "";
};
constexpr std::array<Frame, 15> FRAMES = {{
    {.number = 100, .size = SCREEN, .history = false, .what = "the first frame"},
    {.number = 101, .size = SCREEN, .history = true, .what = "the next"},
    {.number = 102, .size = SCREEN, .history = true, .what = "the next"},
    {.number = 103, .size = SCREEN, .reconstructed = true, .history = false, .what = "Ray Reconstruction turned on"},
    {.number = 104, .size = SCREEN, .reconstructed = true, .history = true, .what = "the next"},
    {.number = 106, .size = SCREEN, .reconstructed = true, .history = false, .what = "after a gap"},
    {.number = 107, .size = SCREEN, .reconstructed = true, .history = true, .what = "the next"},
    {.number = 108, .size = ODD, .reconstructed = true, .history = false, .what = "a new size"},
    {.number = 109, .size = ODD, .reconstructed = true, .history = true, .what = "the next"},
    {.number = 110, .size = ODD, .reconstructed = true, .history = true, .what = "the next"},
    {.number = 111, .size = ODD, .reconstructed = true, .rigid = false, .history = false, .what = "a camera not rigid"},
    {.number = 112, .size = ODD, .reconstructed = true, .history = false, .what = "after a camera not rigid"},
    {.number = 113, .size = ODD, .reconstructed = true, .history = true, .what = "the next"},
    {.number = 114, .size = ODD, .history = false, .what = "Ray Reconstruction turned off"},
    {.number = 115, .size = ODD, .history = true, .what = "the next"},
}};

constexpr bool MotionHasDepth(Play play, const Frame& frame) { return play == Play::MOTION && frame.number % 5 != 0; }

constexpr size_t FIRST_ODD = 7;  // where the controls start (the smaller size; its last half texels stand past the edge)

struct Edit {
  const char* file;
  const char* from;  // must stand there exactly once
  const char* to;
};
struct Mutant {
  const char* name;
  std::vector<Edit> edits;
  Play first_play = Play::CAMERA;  // the plays before it are left out: they do not reach what it breaks
};
const std::vector<Edit> JITTER_KEPT = {
    {"rt_camera.hlsli", "registers[0] - (dot(registers[0].xyz, forward) / dot(forward, forward)) * registers[3]", "registers[0]"},
    {"rt_camera.hlsli", "registers[1] - (dot(registers[1].xyz, forward) / dot(forward, forward)) * registers[3]", "registers[1]"},
};
const std::vector<Mutant> MUTANTS = {
    {"the 4 x 4 filter's depth test 0.05 -> 0.5", {{"rt_ao_filter.hlsl", "abs(z - centre) < 0.05f * z", "abs(z - centre) < 0.5f * z"}}},
    {"the upscale's depth test 0.05 -> 0.5", {{"rt_ao_filter.hlsl", "abs(sample_z - z) < 0.05f * sample_z", "abs(sample_z - z) < 0.5f * sample_z"}}},
    {"pixel pattern (x & 1, y & 1)", {{"rt_ao_half.hlsli", "uint2(texel.y & 1u, texel.x & 1u)", "uint2(texel.x & 1u, texel.y & 1u)"}}},
    {"alpha 0.8", {{"rt_ao_filter.hlsl", "const float alpha = 0.9f;", "const float alpha = 0.8f;"}}},
    {"the 4 x 4 window from -2",
     {{"rt_ao_filter.hlsl", "for (int y = -1; y <= 2; ++y)", "for (int y = -2; y <= 1; ++y)"},
      {"rt_ao_filter.hlsl", "for (int x = -1; x <= 2; ++x)", "for (int x = -2; x <= 1; ++x)"}}},
    {"the jitter kept in the motion", JITTER_KEPT},
    {"the jitter kept in the motion, `turned` alone (its range must not hide it)", JITTER_KEPT, Play::TURNED},
    {"P(h) not clamped",
     {{"rt_ao_half.hlsli", "min(texel * 2u + uint2(texel.y & 1u, texel.x & 1u), uint2(width, height) - 1u)", "(texel * 2u + uint2(texel.y & 1u, texel.x & 1u))"}}},
    {"the history written by the wrong pixel", {{"rt_ao_filter.hlsl", "all(id.xy == HalfToFull(id.xy / 2u))", "all((id.xy & 1u) == 0u)"}}},
    {"the 10% test left out", {{"rt_ao_filter.hlsl", "abs(expected - last_z) / max(abs(expected), 1e-4f) < 0.1f", "true"}}},
    {"the body's own change of depth left out", {{"rt_ao_filter.hlsl", "((ao_form & AO_MOTION_DEPTH) != 0u) ? (z + render_motion[id.xy].z) : ", ""}}, Play::MOTION},
    {"the motion's depth taken where it says none", {{"rt_ao_filter.hlsl", "((ao_form & AO_MOTION_DEPTH) != 0u)", "((ao_form & AO_MOTION) != 0u)"}}, Play::MOTION},
    // Beyond the brief's eight: the 5% as a share of the wrong depth, a little too wide; the helper's constants in another
    // order; the branches the scenes must reach.
    {"the 4 x 4 filter's 5% of the centre's z", {{"rt_ao_filter.hlsl", "abs(z - centre) < 0.05f * z", "abs(z - centre) < 0.05f * centre"}}, Play::MOTION},
    {"the upscale's 5% of the pixel's z", {{"rt_ao_filter.hlsl", "abs(sample_z - z) < 0.05f * sample_z", "abs(sample_z - z) < 0.05f * z"}}, Play::MOTION},
    {"the 4 x 4 filter's depth test 0.052", {{"rt_ao_filter.hlsl", "abs(z - centre) < 0.05f * z", "abs(z - centre) < 0.052f * z"}}, Play::MOTION},
    {"the 4 x 4 filter's depth test 0.06", {{"rt_ao_filter.hlsl", "abs(z - centre) < 0.05f * z", "abs(z - centre) < 0.06f * z"}}, Play::MOTION},
    {"the upscale's depth test 0.052", {{"rt_ao_filter.hlsl", "abs(sample_z - z) < 0.05f * sample_z", "abs(sample_z - z) < 0.052f * sample_z"}}, Play::MOTION},
    {"the upscale's depth test 0.06", {{"rt_ao_filter.hlsl", "abs(sample_z - z) < 0.05f * sample_z", "abs(sample_z - z) < 0.06f * sample_z"}}, Play::MOTION},
    {"half_width and half_height swapped", {{"rt_ao_half.hlsli", "  uint half_width;\n  uint half_height;\n", "  uint half_height;\n  uint half_width;\n"}}},
    {"no texel within 5%: 0", {{"rt_ao_filter.hlsl", ": ao_filtered[uint2(clamp(base, 0, half_last))]", ": 0.f"}}},
    {"the history taken off the screen", {{"rt_ao_filter.hlsl", " && all(last_pixel >= 0.f) && all(last_pixel < float2(width, height))", ""}}},
    {"the expected depth by this frame's camera", {{"rt_ao_filter.hlsl", "ClipOf(position.xyz, ao_previous_view_projection).w", "ClipOf(position.xyz, view_projection).w"}}, Play::MOTION},
};

// Where a play starts, and what a control changes on the helper's side: FRAMES[history_on]'s history taken, the sets
// never swapped.
struct Start {
  size_t first_frame = 0;
  size_t history_on = FRAMES.size();
  bool parity_kept = false;
};

uint32_t Hash(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t value = (a * 0x9E3779B1u) ^ (b * 0x85EBCA77u) ^ (c * 0xC2B2AE3Du);
  value = (value ^ (value >> 15)) * 0x2C1B3C6Du;
  value = (value ^ (value >> 12)) * 0x297A2D39u;
  return value ^ (value >> 15);
}

using Vec3 = std::array<double, 3>;
double Dot(const Vec3& a, const Vec3& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

// A camera as the bridge sends it: clip = (dot(position, row 0), ...), row 3 its forward axis, the jitter a share of row 3
// in rows 0 and 1.
struct Camera {
  Vec3 place = {};
  Vec3 right = {1.0, 0.0, 0.0};
  Vec3 up = {0.0, 1.0, 0.0};
  Vec3 forward = {0.0, 0.0, 1.0};
  double scale_x = 1.0;
  double scale_y = 1.0;
  std::array<double, 2> jitter = {};  // clip units
  double depth_scale = 1.0;           // row 3's length

  std::array<float, 16> Registers() const {
    std::array<float, 16> rows = {};
    const auto set = [&](size_t row, const Vec3& axis, double scale, double share) {
      Vec3 sum = {};
      for (size_t part = 0; part < 3; ++part) {
        sum[part] = (axis[part] * scale) + (forward[part] * share);
        rows[(row * 4) + part] = static_cast<float>(sum[part]);
      }
      rows[(row * 4) + 3] = static_cast<float>(-Dot(sum, place));
    };
    set(0, right, scale_x, jitter[0]);
    set(1, up, scale_y, jitter[1]);
    set(2, forward, 1.0, 0.0);
    rows[11] -= 0.5f;
    set(3, forward, depth_scale, 0.0);
    return rows;
  }
};

Camera CameraOf(Play play, const Frame& frame) {
  const double step = frame.number - 100.0;
  Camera camera;
  // Three jitters of whole 1/8192 clip units, a new one each frame.
  camera.jitter = {((frame.number % 3) - 1.0) * 5.0 / 8192.0, ((frame.number % 5) - 2.0) * 3.0 / 8192.0};
  camera.depth_scale = (frame.rigid ? 1.0 : NOT_RIGID_SCALE);
  if (play == Play::CAMERA) {
    // A step over a depth is whole in 1/2^15 (1/2^11 at ODD): DEPTHS divide 20160 (2880).
    if (frame.size == SCREEN) {
      camera.place = {step * 20160.0 / 32768.0, step * -20160.0 / 32768.0, 0.0};
    } else {
      camera.right = {0.0, 0.0, -1.0};
      camera.forward = {1.0, 0.0, 0.0};
      camera.place = {0.0, step * 2880.0 / 2048.0, step * 2880.0 / 2048.0};
    }
    return camera;
  }
  // Turned and rolling about its forward axis: a depth then changes by the step alone, so the depth tests stay few enough
  // to keep them all off their thresholds.
  constexpr double YAW = 0.3;
  constexpr double PITCH = -0.19;
  const Vec3 level = {std::cos(YAW), 0.0, -std::sin(YAW)};
  const Vec3 upright = {-std::sin(YAW) * std::sin(PITCH), std::cos(PITCH), -std::cos(YAW) * std::sin(PITCH)};
  const double roll = 0.05 + (step * 0.004);
  camera.place = {5.0 + (step * 0.4), 10.0 + (step * 0.02), -3.0 + (step * 0.37)};
  camera.forward = {std::sin(YAW) * std::cos(PITCH), std::sin(PITCH), std::cos(YAW) * std::cos(PITCH)};
  for (size_t part = 0; part < 3; ++part) {
    camera.right[part] = (level[part] * std::cos(roll)) + (upright[part] * std::sin(roll));
    camera.up[part] = (upright[part] * std::cos(roll)) - (level[part] * std::sin(roll));
  }
  camera.scale_y = 1.0 / std::tan(0.5236);
  camera.scale_x = camera.scale_y * frame.size.height / frame.size.width;
  return camera;
}

struct Scene {
  rtxpt_ao::Input input;
  std::vector<std::array<float, 4>> positions;
  std::vector<std::array<float, 4>> motion;
  std::array<float, 16> registers = {};
};

Scene SceneOf(Play play, const Frame& frame, const std::array<float, 16>& last_registers) {
  const auto [width, height] = frame.size;
  const Camera camera = CameraOf(play, frame);
  const size_t pixels = static_cast<size_t>(width) * height;
  Scene scene = {.input = {.size = frame.size,
                           .depth = std::vector<double>(pixels),
                           .motion = std::vector<rtxpt_ao::Motion>(pixels),
                           .history = frame.history,
                           .place_error = ((play != Play::MOTION) ? PLACE_ERROR : 0.0)},
                 .positions = std::vector<std::array<float, 4>>(pixels),
                 .motion = std::vector<std::array<float, 4>>(pixels),
                 .registers = camera.Registers()};
  // The depths of the exact scenes, near to far, none of them 5% or 10% from another.
  std::vector<double> depths;
  const int whole = (frame.size == SCREEN) ? 20160 : 2880;
  for (int depth = 20; depth <= 720; ++depth) {
    if (whole % depth == 0 && std::ranges::none_of(depths, [&](double other) {
          return std::ranges::any_of(std::array<double, 4>{0.95, 1.05, 0.9, 1.1}, [&](double ratio) {
            return std::abs((depth / other) - ratio) < 1e-4 || std::abs((other / depth) - ratio) < 1e-4;
          });
        })) {
      depths.push_back(depth);
    }
  }
  const auto rung = [&](size_t index) { return depths[std::min(index, depths.size() - 1)]; };
  // Where `position` lies on the screen (pixels) and its view z, by registers less their jitter.
  const auto project = [&](const std::array<float, 4>& position, const std::array<float, 16>& rows) {
    const Vec3 forward = {rows[12], rows[13], rows[14]};
    const auto along = [&](size_t row) {
      return (static_cast<double>(position[0]) * rows[row * 4]) + (static_cast<double>(position[1]) * rows[(row * 4) + 1])
             + (static_cast<double>(position[2]) * rows[(row * 4) + 2]) + rows[(row * 4) + 3];
    };
    const auto share = [&](size_t row) {
      return Dot({rows[row * 4], rows[(row * 4) + 1], rows[(row * 4) + 2]}, forward) / Dot(forward, forward);
    };
    const double z = along(3);
    return rtxpt_ao::Motion{.x = ((((along(0) - (share(0) * z)) / z) * 0.5) + 0.5) * width,
                            .y = ((((along(1) - (share(1) * z)) / z) * -0.5) + 0.5) * height,
                            .z = z};
  };
  const int sky_rows = height / 8;
  double margin = 0.0;
  rtxpt_ao::ForRows(height, &margin, [&](int y, double*) {
    for (int x = 0; x < width; ++x) {
      const size_t index = (static_cast<size_t>(y) * width) + x;
      const double u = static_cast<double>(x) / width;
      const double v = static_cast<double>(y) / height;
      const bool post = v > 0.05 && v < 0.9
                        && ((x >= width * 3 / 10 && x < (width * 3 / 10) + 3) || x == width * 35 / 100 || x / 2 == width * 2 / 10);
      const bool patch = u > 0.5 && u < 0.6 && v > 0.4 && v < 0.6;
      const bool changing = u > 0.08 && u < 0.18 && v > 0.4 && v < 0.6;
      if (y < sky_rows + ((x / 3) % 4) && !post) continue;  // the ragged sky's edge
      double z = 0.0;
      if (play == Play::CAMERA) {
        // Terraces, far to near downwards.
        const size_t terrace = depths.size() - 1 - std::min<size_t>(depths.size() - 1, (y - std::min(y, sky_rows)) * depths.size() / (height - sky_rows));
        if (post) {
          z = rung(0);
        } else if (patch) {
          z = rung(3 + (Hash(x, y, 1) % 9));
        } else if (changing) {
          z = rung(4 + ((x / 40) % 7) + ((frame.number & 1) * (1 + ((y / 40) % 2))));
        } else if (u > 0.7 && v > 0.3 && v < 0.8) {
          z = rung(2);
        } else {
          z = rung(terrace);
        }
      } else {
        // Terraces, their steps in turn within and past the tests' 5% and 10%.
        const int terrace = 19 - std::min(19, (y - std::min(y, sky_rows)) * 20 / (height - sky_rows));
        if (post) {
          z = 3.17;
        } else if (patch) {
          z = 4.13 * std::pow(1.0513, Hash(x, y, 1) % 5);
        } else if (changing) {
          z = 7.29 * (1.0 + (((x / 40) % 3) * 0.171)) * (1.0 + ((frame.number & 1) * (0.0713 + (((y / 40) % 2) * 0.0531))));
        } else if (u > 0.7 && v > 0.3 && v < 0.8) {
          z = 3.973;
        } else {
          z = 2.413 * std::pow(1.2117, terrace / 2) * (((terrace & 1) != 0) ? 1.0341 : 1.0);
        }
      }
      // The place on the screen at that depth: the pixel's centre, in the exact scenes the grid's nearest place.
      double clip_x = ((x + 0.5) / width * 2.0) - 1.0;
      double clip_y = 1.0 - ((y + 0.5) / height * 2.0);
      if (play == Play::CAMERA) {
        clip_x = std::round(clip_x * 2048.0) / 2048.0;
        clip_y = std::round(clip_y * 2048.0) / 2048.0;
      }
      std::array<float, 4>& position = scene.positions[index];
      for (size_t part = 0; part < 3; ++part) {
        position[part] = static_cast<float>(camera.place[part] + (camera.forward[part] * z) + (camera.right[part] * (z * clip_x / camera.scale_x))
                                            + (camera.up[part] * (z * clip_y / camera.scale_y)));
      }
      position[3] = static_cast<float>(z * std::sqrt(1.0 + (clip_x * clip_x) + (clip_y * clip_y)));
      const rtxpt_ao::Motion here = project(position, scene.registers);
      const rtxpt_ao::Motion last = project(position, last_registers);
      scene.input.depth[index] = rtxpt_ao::NEAR_Z / here.z;
      rtxpt_ao::Motion& motion = scene.input.motion[index];
      motion = {.x = last.x - here.x, .y = last.y - here.y, .z = last.z - here.z};
      if (play == Play::MOTION) {
        const uint32_t block = Hash(x / 16, y / 16, frame.number);
        const double part_x = static_cast<int>((block >> 4) % 1281) - 640;
        const double part_y = static_cast<int>((block >> 16) % 1281) - 640;
        switch (block % 8) {
          case 0:  // none
            motion.x = 0.0;
            motion.y = 0.0;
            break;
          case 1:  // within 2.5 pixels
            motion.x = part_x / 256.0;
            motion.y = part_y / 256.0;
            break;
          case 2:  // far, off the screen at places
            motion.x = part_x * 4.0;
            motion.y = part_y * 2.0;
            break;
          case 3:  // the screen's first edge: on it
            motion.x = -(x + 0.5);
            motion.y = part_y / 16.0;
            break;
          case 4:  // its last edge: past it
            motion.x = part_x / 16.0;
            motion.y = height - (y + 0.5);
            break;
          case 5:  // the last sixteenth of a pixel before it
            motion.x = width - (x + 0.5) - 0.0625;
            motion.y = part_y / 16.0;
            break;
          default:  // within 40 pixels
            motion.x = part_x / 16.0;
            motion.y = part_y / 16.0;
            break;
        }
        // In 1/16 pixels: every place and weight whole in float32.
        motion.x = std::round(motion.x * 16.0) / 16.0;
        motion.y = std::round(motion.y * 16.0) / 16.0;
        if (block % 8 == 3) motion.x = -(x + 0.5);
        if (block % 8 == 4) motion.y = height - (y + 0.5);
        // The body's own way toward the camera or from it.
        constexpr std::array<double, 5> OWN_SHARES = {0.0, 0.043, -0.0793, 0.2971, -0.3037};
        const bool has_depth = MotionHasDepth(play, frame);
        if (has_depth) motion.z += here.z * OWN_SHARES[Hash(x / 24, y / 24, frame.number + 3) % OWN_SHARES.size()];
        scene.motion[index] = {static_cast<float>(motion.x), static_cast<float>(motion.y), has_depth ? static_cast<float>(motion.z) : 1000.f, 0.f};
      }
    }
  });
  const Size half = rtxpt_ao::HalfOf(frame.size);
  scene.input.raw.resize(static_cast<size_t>(half.width) * half.height);
  for (int y = 0; y < half.height; ++y) {
    for (int x = 0; x < half.width; ++x) {
      const uint32_t draw = Hash(x, y, frame.number + 7);
      const uint32_t open = 40 + ((Hash(x / 32, y / 32, 3)) % 176);  // the block's share of open rays, of 256
      scene.input.raw[(static_cast<size_t>(y) * half.width) + x] =
          static_cast<uint8_t>((frame.number & 1) != 0 ? (((draw & 255) < open) ? 255 : 0) : (draw & 255));
    }
  }
  return scene;
}

struct Texture {
  ComPtr<ID3D12Resource> resource;
  uint32_t texel_size = 0;
};

// The helper's shader files with a mutant's edits, each of which must be found exactly once.
class Files : public IDxcIncludeHandler {
 public:
  Files(IDxcUtils* utils, const std::vector<Edit>& edits) : utils_(utils), edits_(edits), found_(edits.size()) {}

  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    std::ifstream file(name, std::ios::binary);
    if (!file) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::erase(text, '\r');  // an edit may span lines
    const std::wstring path = name;
    for (size_t index = 0; index < edits_.size(); ++index) {
      const Edit& edit = edits_[index];
      const std::string edited = edit.file;
      if (!path.ends_with(std::wstring(edited.begin(), edited.end()))) continue;
      const std::string from = edit.from;
      for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + std::strlen(edit.to))) {
        text.replace(at, from.size(), edit.to);
        ++found_[index];
      }
    }
    ComPtr<IDxcBlobEncoding> blob;
    const HRESULT result = utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &blob);
    if (SUCCEEDED(result)) *source = blob.Detach();
    return result;
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
    if (id != __uuidof(IDxcIncludeHandler) && id != __uuidof(IUnknown)) return E_NOINTERFACE;
    *object = this;
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }  // on the stack
  ULONG STDMETHODCALLTYPE Release() override { return 1; }

  bool EachFoundOnce() const {
    return std::ranges::all_of(found_, [](int count) { return count == 1; });
  }

 private:
  IDxcUtils* utils_;
  const std::vector<Edit>& edits_;
  std::vector<int> found_;
};

struct Pass {
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12ShaderReflection> reflection;
  std::vector<D3D12_SHADER_INPUT_BIND_DESC> binds;
};

struct Verdict {
  bool ran = false;
  uint64_t bad = 0;                                       // texels past the bar
  uint64_t ties = 0;                                      // texels a step apart at a half step (or within the last place's range)
  uint64_t loose = 0;                                     // those that need more than TIE_BRIEF
  std::string first;                                      // the first texel past the bar
  std::array<uint64_t, STEP_PARTS.size()> at_parts = {};  // texels whose value stands at STEP_PARTS
};

// The denoisers' reset (AoDenoisingOf, and main.cpp's for the upscaler) over made-up requests, no graphics card. A line each.
bool ResetRules() {
  struct Request {
    bool ao, half, nrd, reblur, reconstructed;
  };
  const auto chosen = [](const Request& request) {
    static bridge::Shared shared;  // over a megabyte: more than a thread's stack
    shared.rt_flags = (request.ao ? bridge::RT_AMBIENT_OCCLUSION : 0u) | (request.nrd ? bridge::RT_NRD : 0u) | (request.reblur ? bridge::RT_AO_REBLUR : 0u)
                      | (request.reconstructed ? bridge::RT_RECONSTRUCTED : 0u);
    shared.rt_scene_flags = request.half ? bridge::RT_SCENE_AO_HALF : 0u;
    return twattila::dlaa_helper::AoDenoisingOf(shared, false);
  };
  const auto changed = [&](const Request& before, const Request& after) { return chosen(before) != chosen(after); };
  bool pass = true;
  const auto judge = [&](bool held, const char* what) {
    std::printf("%s reset: %s\n", held ? "PASS" : "FAIL", what);
    pass = pass && held;
  };

  // The Denoiser row's bit: RT_NRD, under Ray Reconstruction RT_AO_REBLUR; the AO's own: none, Half's, NRD's, the built-in one.
  const auto denoiser_bit = [](const Request& request) { return request.reconstructed ? request.reblur : request.nrd; };
  const auto own = [&](const Request& request) {
    if (!request.ao) return 0;
    if (request.half) return 1;
    return denoiser_bit(request) ? 2 : 3;
  };
  const auto request_of = [](uint32_t bits) {
    return Request{.ao = (bits & 1) != 0, .half = (bits & 2) != 0, .nrd = (bits & 4) != 0, .reblur = (bits & 8) != 0, .reconstructed = (bits & 16) != 0};
  };
  uint32_t wrong = 0;
  for (uint32_t pair = 0; pair < 32 * 32; ++pair) {
    const Request before = request_of(pair % 32);
    const Request after = request_of(pair / 32);
    const bool expected = before.reconstructed != after.reconstructed || denoiser_bit(before) != denoiser_bit(after) || own(before) != own(after);
    wrong += (changed(before, after) != expected) ? 1u : 0u;
  }
  judge(wrong == 0, "all pairs: exactly with Ray Reconstruction, the Denoiser row or the AO's own denoiser");
  judge(changed({}, {.nrd = true}) && changed({.nrd = true}, {}), "the Denoiser row, no rays' AO");
  judge(changed({.ao = true, .half = true}, {.ao = true, .half = true, .nrd = true}), "the Denoiser row, the rays' AO at Half Resolution");
  bool kept = true;
  for (const Request& request : {Request{}, Request{.ao = true}, Request{.ao = true, .half = true}}) {
    Request before = request;
    before.reconstructed = true;
    Request after = before;
    after.nrd = true;
    kept = kept && !changed(before, after);
  }
  judge(kept, "under Ray Reconstruction RT_NRD alone: none");

  // A cut's two words: the trace's, a DI request's own word written over rt_di_flags behind it, an add-on from before RT_SCENE_RESET.
  using twattila::dlaa_helper::CutRule;
  const auto words = [](uint32_t scene, uint32_t di) {
    auto shared = std::make_unique<bridge::Shared>();
    shared->rt_scene_flags = scene;
    shared->rt_di_flags = di;
    return shared;
  };
  const auto cut_trace = words(bridge::RT_SCENE_RESET, bridge::RT_DI_LIGHTS | bridge::RT_DI_RESET);
  const auto cut_after_di = words(bridge::RT_SCENE_RESET, bridge::RT_DI_LIGHTS);
  const auto cut_before_its_word = words(0u, bridge::RT_DI_LIGHTS | bridge::RT_DI_RESET);
  const auto no_cut = words(0u, bridge::RT_DI_LIGHTS);
  judge(CutRule::Rrg(*cut_trace) && CutRule::Rrg(*cut_after_di) && CutRule::Rrg(*cut_before_its_word) && !CutRule::Rrg(*no_cut) && !CutRule::Rrg(*cut_before_its_word, 31),
        "AMD's denoisers at a cut, in every request of its frame");
  judge(!CutRule::GiGoesOn(*cut_after_di) && CutRule::GiGoesOn(*no_cut), "ReSTIR GI's history ends at a cut");
  judge(!CutRule::GiGoesOn(*no_cut, false), "ReSTIR GI's reuse waits for the last frame's drawn normals");
  judge(!CutRule::SkyGoesOn(*cut_after_di) && CutRule::SkyGoesOn(*no_cut), "Path-Traced Ambient's kept sky ends at a cut");
  judge(!CutRule::NeeatGoesOn(*cut_after_di) && CutRule::NeeatGoesOn(*no_cut), "NEE-AT's lists and votes end at a cut");

  // The motion's z: told in a texture of four channels, told in one of two, not told, no motion.
  using twattila::dlaa_helper::DepthRule;
  const auto hears = [&words](DepthRule::Heard (DepthRule::*reader)(const bridge::Shared&) const) {
    const auto told = words(bridge::RT_SCENE_TRACE_MOTION | bridge::RT_SCENE_MOTION_DEPTH, 0u);
    const auto untold = words(bridge::RT_SCENE_TRACE_MOTION, 0u);
    const auto no_motion = words(bridge::RT_SCENE_MOTION_DEPTH, 0u);
    const DepthRule four = {.motion_ = {.format = DXGI_FORMAT_R16G16B16A16_FLOAT}};
    const DepthRule four_whole = {.motion_ = {.format = DXGI_FORMAT_R32G32B32A32_FLOAT}};
    const DepthRule two = {.motion_ = {.format = DXGI_FORMAT_R16G16_FLOAT}};
    constexpr DepthRule::Heard WHOLE = {.motion = true, .depth = true};
    constexpr DepthRule::Heard FLAT = {.motion = true, .depth = false};
    return (four.*reader)(*told) == WHOLE && (four_whole.*reader)(*told) == WHOLE && (two.*reader)(*told) == FLAT && (four.*reader)(*untold) == FLAT
           && (four.*reader)(*no_motion) == DepthRule::Heard{};
  };
  judge(hears(&DepthRule::ReservoirPt), "ReSTIR PT hears of the motion's depth");
  judge(hears(&DepthRule::ReservoirGi), "ReSTIR GI hears of the motion's depth");
  judge(hears(&DepthRule::ReservoirDi), "ReSTIR DI hears of the motion's depth");
  judge(hears(&DepthRule::AmbientFilter), "the ambient filter hears of the motion's depth");
  judge(hears(&DepthRule::Rrg), "AMD's pack hears of the motion's depth");

  // main.cpp's own lines: a request of the rays, and an upscale that takes the reset.
  std::optional<twattila::dlaa_helper::AoDenoising> ao_denoising;
  bool ao_denoiser_reset = false;
  const auto trace = [&](const Request& request) {
    const twattila::dlaa_helper::AoDenoising asked = chosen(request);
#include "main_change.inc"
  };
  const auto upscale = [&] {
#include "main_take.inc"
    return denoiser_changed;
  };
  trace({.ao = true});
  const bool at_start = upscale();
  trace({.ao = true, .nrd = true});
  trace({.ao = true, .nrd = true});
  const bool at_switch = upscale();
  const bool after_it = upscale();
  judge(!at_start && at_switch && !after_it, "the upscaler's: a switch, a frame not upscaled, one reset at the next upscale");
  return pass;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::string(argv[1]) == "rules") return ResetRules() ? 0 : 1;
  if (argc < 3) {
    std::printf("usage: rt_ao_half.exe <repository> <dxc folder>\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))));

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  uint64_t fence_value = 0;
  std::vector<ComPtr<ID3D12Resource>> staging;  // the uploads the recorded work reads
  const auto execute = [&]() {
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    staging.clear();
    return device->GetDeviceRemovedReason() == S_OK;
  };
  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                      .Width = std::max<uint64_t>(size, 256),
                                      .Height = 1,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto texture = [&](const Size& size, DXGI_FORMAT format, uint32_t texel_size) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                      .Width = static_cast<UINT64>(size.width),
                                      .Height = static_cast<UINT>(size.height),
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .Format = format,
                                      .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    Texture out = {.texel_size = texel_size};
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&out.resource));
    return out;
  };
  // A texture's texels in (rows packed; recorded, the caller executes), or out after the work recorded so far.
  const auto copy = [&](const Texture& target, void* texels, bool in) {
    const D3D12_RESOURCE_DESC desc = target.resource->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    const ComPtr<ID3D12Resource> between =
        buffer(total, in ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_READBACK, in ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST);
    if (between == nullptr) return false;
    const D3D12_TEXTURE_COPY_LOCATION texture_place = {.pResource = target.resource.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION buffer_place = {.pResource = between.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    uint8_t* mapped = nullptr;
    const size_t row = static_cast<size_t>(desc.Width) * target.texel_size;
    if (in) {
      between->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
      for (uint32_t y = 0; y < desc.Height; ++y) std::memcpy(mapped + (static_cast<size_t>(y) * footprint.Footprint.RowPitch), static_cast<uint8_t*>(texels) + (y * row), row);
      between->Unmap(0, nullptr);
      list->CopyTextureRegion(&texture_place, 0, 0, 0, &buffer_place, nullptr);
      staging.push_back(between);
      return true;
    }
    list->CopyTextureRegion(&buffer_place, 0, 0, 0, &texture_place, nullptr);
    if (!execute()) return false;
    between->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    for (uint32_t y = 0; y < desc.Height; ++y) std::memcpy(static_cast<uint8_t*>(texels) + (y * row), mapped + (static_cast<size_t>(y) * footprint.Footprint.RowPitch), row);
    between->Unmap(0, nullptr);
    return true;
  };

  // One of the filters, as build.ps1 compiles it, with a mutant's edits.
  const auto compile = [&](const wchar_t* define, const std::vector<Edit>& edits, bool* edited) {
    Pass pass;
    Files files(utils.Get(), edits);
    const std::wstring path = std::wstring(repository.begin(), repository.end()) + L"\\src\\games\\twattila\\dlaa_helper\\rt_ao_filter.hlsl";
    ComPtr<IDxcBlob> source;
    if (FAILED(files.LoadSource(path.c_str(), &source))) return pass;
    const std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3", L"-D", define};
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_UTF8};
    ComPtr<IDxcResult> result;
    LPCWSTR* const list_of_arguments = const_cast<LPCWSTR*>(arguments.data());
    compiler->Compile(&source_buffer, list_of_arguments, static_cast<UINT32>(arguments.size()), &files, IID_PPV_ARGS(&result));
    *edited = files.EachFoundOnce();
    HRESULT status = E_FAIL;
    if (result != nullptr) result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      if (result != nullptr) result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("compile failed: %s\n", (errors != nullptr) ? errors->GetStringPointer() : "");
      return pass;
    }
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection_blob;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection_blob), nullptr);
    const DxcBuffer reflection_buffer = {.Ptr = reflection_blob->GetBufferPointer(), .Size = reflection_blob->GetBufferSize()};
    if (FAILED(utils->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&pass.reflection)))) return pass;
    D3D12_SHADER_DESC shader_desc = {};
    pass.reflection->GetDesc(&shader_desc);
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass.reflection->GetResourceBindingDesc(index, &bind);
      const D3D12_DESCRIPTOR_RANGE_TYPE type = (bind.Type == D3D_SIT_CBUFFER)       ? D3D12_DESCRIPTOR_RANGE_TYPE_CBV
                                               : (bind.Type == D3D_SIT_UAV_RWTYPED) ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV
                                                                                    : D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      ranges.push_back({.RangeType = type, .NumDescriptors = bind.BindCount, .BaseShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space, .OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND});
      pass.binds.push_back(bind);
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 1, .pParameters = &table};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> root_errors;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))) return pass;
    if (FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&pass.root)))) return pass;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = pass.root.Get(),
                                                             .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pass.pipeline));
    return pass;
  };

  // One dispatch over `size`: every binding of the pass by its name (an array's textures in order); a constant buffer whole
  // where `constants` has its name, as the helper writes it, else its variables by theirs.
  const auto dispatch = [&](const Pass& pass, const Size& size, const std::map<std::string, std::vector<ID3D12Resource*>>& bound,
                            const std::map<std::string, std::pair<const void*, size_t>>& constants) {
    ComPtr<ID3D12DescriptorHeap> heap;
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 32, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap)))) return false;
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
    for (const D3D12_SHADER_INPUT_BIND_DESC& bind : pass.binds) {
      if (bind.Type == D3D_SIT_CBUFFER) {
        ID3D12ShaderReflectionConstantBuffer* const cbuffer = pass.reflection->GetConstantBufferByName(bind.Name);
        D3D12_SHADER_BUFFER_DESC cbuffer_desc = {};
        cbuffer->GetDesc(&cbuffer_desc);
        const UINT bytes = (cbuffer_desc.Size + 255u) & ~255u;
        const ComPtr<ID3D12Resource> values = buffer(bytes, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        uint8_t* mapped = nullptr;
        values->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
        std::memset(mapped, 0, bytes);
        if (const auto whole = constants.find(bind.Name); whole != constants.end()) {
          if (whole->second.second != cbuffer_desc.Size) {
            std::printf("%s: %u bytes in the shader, %zu in the helper\n", bind.Name, cbuffer_desc.Size, whole->second.second);
            return false;
          }
          std::memcpy(mapped, whole->second.first, whole->second.second);
        }
        for (const auto& [name, value] : constants) {
          D3D12_SHADER_VARIABLE_DESC variable = {};
          if (SUCCEEDED(cbuffer->GetVariableByName(name.c_str())->GetDesc(&variable))) {
            std::memcpy(mapped + variable.StartOffset, value.first, std::min<size_t>(value.second, variable.Size));
          }
        }
        values->Unmap(0, nullptr);
        const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = values->GetGPUVirtualAddress(), .SizeInBytes = bytes};
        device->CreateConstantBufferView(&view, handle);
        handle.ptr += step;
        staging.push_back(values);
        continue;
      }
      // A host without the drawn triangles' normals (rt_scene.hlsli geo_normals): nothing there, 0.
      if (std::string_view(bind.Name) == "geo_normals") {
        const D3D12_SHADER_RESOURCE_VIEW_DESC none = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                      .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
        device->CreateShaderResourceView(nullptr, &none, handle);
        handle.ptr += step;
        continue;
      }
      const auto found = bound.find(bind.Name);
      if (found == bound.end() || found->second.size() != bind.BindCount) {
        std::printf("no texture for the pass's %s\n", bind.Name);
        return false;
      }
      for (ID3D12Resource* const resource : found->second) {
        if (bind.Type == D3D_SIT_UAV_RWTYPED) {
          device->CreateUnorderedAccessView(resource, nullptr, nullptr, handle);
        } else {
          device->CreateShaderResourceView(resource, nullptr, handle);
        }
        handle.ptr += step;
      }
    }
    ID3D12DescriptorHeap* const heaps[] = {heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(pass.root.Get());
    list->SetPipelineState(pass.pipeline.Get());
    list->SetComputeRootDescriptorTable(0, heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch((size.width + 7) / 8, (size.height + 7) / 8, 1);
    return execute();
  };

  // A tested image against the reference's.
  const auto judge = [&](const std::vector<uint8_t>& tested, const rtxpt_ao::Image& image, int width, Verdict* verdict) {
    for (size_t texel = 0; texel < tested.size(); ++texel) {
      if (tested[texel] == image.texels[texel]) continue;
      if (image.least[texel] <= image.most[texel] && tested[texel] >= rtxpt_ao::Unorm8(image.least[texel] - TIE)
          && tested[texel] <= rtxpt_ao::Unorm8(image.most[texel] + TIE)) {
        ++verdict->ties;
        verdict->loose += (tested[texel] < rtxpt_ao::Unorm8(image.least[texel] - TIE_BRIEF) || tested[texel] > rtxpt_ao::Unorm8(image.most[texel] + TIE_BRIEF)) ? 1 : 0;
      } else {
        if (verdict->bad == 0) {
          verdict->first = std::format("({}, {}): {}, the reference {} to {}", texel % width, texel / width, tested[texel], image.least[texel], image.most[texel]);
        }
        ++verdict->bad;
      }
    }
  };

  // A play with the two passes; it ends at the first frame past the bar, or after every frame.
  const auto run_play = [&](Play play, const std::array<Pass, 2>& passes, const Start& control, bool speak) {
    Verdict total;
    twattila::dlaa_helper::HostRule host;
    rtxpt_ao::State state = {.read = 1};  // the helper's first run writes set 0
    std::array<float, 16> last_registers = {};
    std::array<Texture, 2> history;
    std::array<Texture, 2> view_z;
    Texture raw;
    Texture filtered;
    Texture ambient;
    Texture positions;
    Texture motion;
    Size size;
    for (size_t index = control.first_frame; index < FRAMES.size(); ++index) {
      const Frame& frame = FRAMES[index];
      const Size half = rtxpt_ao::HalfOf(frame.size);
      const size_t half_texels = static_cast<size_t>(half.width) * half.height;
      if (index == control.first_frame) {
        last_registers = CameraOf(play, frame).Registers();
      }
      Scene scene = SceneOf(play, frame, last_registers);
      const std::vector<double> half_depth = rtxpt_ao::DepthOfHalf(scene.input);
      std::vector<float> half_z(half_texels);
      std::ranges::transform(half_depth, half_z.begin(), [](double depth) { return (depth > 0.0) ? static_cast<float>(rtxpt_ao::NEAR_Z / depth) : 0.f; });
      bool ok = true;
      if (size != frame.size) {
        size = frame.size;
        raw = texture(half, DXGI_FORMAT_R8_UNORM, 1);
        filtered = texture(half, DXGI_FORMAT_R8_UNORM, 1);
        ambient = texture(size, DXGI_FORMAT_R8_UNORM, 1);
        positions = texture(size, DXGI_FORMAT_R32G32B32A32_FLOAT, 16);
        motion = texture(size, DXGI_FORMAT_R32G32B32A32_FLOAT, 16);
        // What stands in new textures must never show: a history of noise over a last depth that fits this frame's.
        for (uint32_t set = 0; set < 2; ++set) {
          history[set] = texture(half, DXGI_FORMAT_R8_UNORM, 1);
          view_z[set] = texture(half, DXGI_FORMAT_R32_FLOAT, 4);
          state.history[set].resize(half_texels);
          for (size_t texel = 0; texel < half_texels; ++texel) state.history[set][texel] = static_cast<uint8_t>(Hash(static_cast<uint32_t>(texel), set, 11));
          ok = ok && copy(history[set], state.history[set].data(), true) && copy(view_z[set], half_z.data(), true);
        }
        state.last_depth = half_depth;
      }
      const auto shared_block = std::make_unique<bridge::Shared>();  // near 1 MB: on the stack no room is left for the driver
      bridge::Shared& shared = *shared_block;
      shared.rt_width = size.width;
      shared.rt_height = size.height;
      shared.rt_flags = bridge::RT_AMBIENT_OCCLUSION | (frame.reconstructed ? bridge::RT_RECONSTRUCTED : 0u);
      shared.rt_scene_flags = bridge::RT_SCENE_AO_HALF;
      std::ranges::copy(scene.registers, shared.rt_view_projection);
      std::array<uint32_t, 20> words = host.Run(shared, frame.number, play == Play::MOTION, MotionHasDepth(play, frame));
      if (control.history_on == index) {
        words[18] |= twattila::dlaa_helper::HostRule::AO_FORM_HISTORY;
        // A play's first frame has no last camera: this frame's.
        if (index == control.first_frame) std::memcpy(words.data(), last_registers.data(), sizeof(last_registers));
      }
      if (control.parity_kept) {
        words[18] &= ~twattila::dlaa_helper::HostRule::AO_FORM_PARITY;
      }
      const uint32_t now = ((words[18] & twattila::dlaa_helper::HostRule::AO_FORM_PARITY) != 0) ? 1u : 0u;
      ok = ok && copy(raw, scene.input.raw.data(), true) && copy(view_z[now], half_z.data(), true)
           && copy(positions, scene.positions.data(), true) && copy(motion, scene.motion.data(), true) && execute();
      const std::map<std::string, std::vector<ID3D12Resource*>> bound = {
          {"positions", {positions.resource.Get()}},
          {"render_motion", {motion.resource.Get()}},
          {"ambient", {ambient.resource.Get()}},
          {"ao_raw", {raw.resource.Get()}},
          {"ao_filtered", {filtered.resource.Get()}},
          {"ao_history", {history[0].resource.Get(), history[1].resource.Get()}},
          {"ao_view_z", {view_z[0].resource.Get(), view_z[1].resource.Get()}},
      };
      const std::map<std::string, std::pair<const void*, size_t>> constants = {
          {"width", {&size.width, 4}},
          {"height", {&size.height, 4}},
          {"view_projection", {scene.registers.data(), 64}},
          {"AoHalf", {words.data(), sizeof(words)}},
      };
      ok = ok && dispatch(passes[0], half, bound, constants) && dispatch(passes[1], size, bound, constants);
      std::vector<uint8_t> filtered_texels(half_texels);
      std::vector<uint8_t> ambient_texels(static_cast<size_t>(size.width) * size.height);
      std::array<std::vector<uint8_t>, 2> history_texels = {std::vector<uint8_t>(half_texels), std::vector<uint8_t>(half_texels)};
      ok = ok && copy(filtered, filtered_texels.data(), false) && copy(ambient, ambient_texels.data(), false)
           && copy(history[0], history_texels[0].data(), false) && copy(history[1], history_texels[1].data(), false);
      if (!ok) return total;

      double margin = std::numeric_limits<double>::infinity();
      Verdict spatial;
      judge(filtered_texels, rtxpt_ao::Spatial(scene.input, &margin), half.width, &spatial);
      // The upscale from the tested filtered image, the next frame from the tested history: a tie is judged once.
      const rtxpt_ao::Accumulated accumulated = rtxpt_ao::Temporal(scene.input, filtered_texels, &state, &margin);
      for (const double value : accumulated.ambient.least) {
        for (size_t part = 0; part < STEP_PARTS.size(); ++part) {
          if (std::abs(value - std::floor(value) - STEP_PARTS[part]) < TIE_BRIEF) ++total.at_parts[part];
        }
      }
      Verdict final_image;
      judge(ambient_texels, accumulated.ambient, size.width, &final_image);
      Verdict kept;
      judge(history_texels[state.read], accumulated.history, half.width, &kept);
      const uint32_t other = 1u - state.read;
      for (size_t texel = 0; texel < half_texels; ++texel) {
        if (history_texels[other][texel] != state.history[other][texel]) ++kept.bad;
      }
      state.history[state.read] = history_texels[state.read];
      last_registers = scene.registers;
      if (margin < LEAST_MARGIN) {
        std::printf("VOID: %s frame %u: a depth test %.2e from its threshold\n", PLAY_NAMES[static_cast<size_t>(play)], frame.number, margin);
        return total;
      }
      total.bad += spatial.bad + final_image.bad + kept.bad;
      total.ties += spatial.ties + final_image.ties + kept.ties;
      total.loose += spatial.loose + final_image.loose + kept.loose;
      if (speak || total.bad != 0) {
        std::printf("  %s %u (%s, %d x %d, %s): past the bar: filtered %llu, final %llu, history %llu; at a half step %llu, %llu, %llu; margin %.1e\n",
                    PLAY_NAMES[static_cast<size_t>(play)], frame.number, frame.what, size.width, size.height, frame.history ? "history" : "no history",
                    spatial.bad, final_image.bad, kept.bad, spatial.ties, final_image.ties, kept.ties, margin);
      }
      if (total.bad != 0) {
        for (const auto& [image, verdict] : {std::pair{"filtered", spatial}, std::pair{"final", final_image}, std::pair{"history", kept}}) {
          if (!verdict.first.empty()) std::printf("    %s, the first past the bar: %s\n", image, verdict.first.c_str());
        }
        break;
      }
    }
    total.ran = true;
    return total;
  };
  const auto build = [&](const std::vector<Edit>& edits, std::array<Pass, 2>* passes) {
    std::array<bool, 2> edited = {};
    *passes = {compile(L"AO_SPATIAL", edits, &edited[0]), compile(L"AO_TEMPORAL", edits, &edited[1])};
    return edited[0] && edited[1] && (*passes)[0].pipeline != nullptr && (*passes)[1].pipeline != nullptr;
  };

  const auto start = std::chrono::steady_clock::now();
  const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
  std::array<Pass, 2> passes;
  CHECK(build({}, &passes));
  std::printf("the half step is %g of a step wide on each side\n", TIE);
  bool pass = ResetRules();
  for (const Play play : {Play::CAMERA, Play::MOTION, Play::TURNED}) {
    const Verdict verdict = run_play(play, passes, {}, true);
    CHECK(verdict.ran);
    std::printf("%s %s: %llu texels past the bar, %llu a step apart at a half step, %llu of them past 1e-4 (%.0f s)\n", (verdict.bad == 0) ? "PASS" : "FAIL",
                PLAY_NAMES[static_cast<size_t>(play)], verdict.bad, verdict.ties, verdict.loose, seconds());
    std::printf("  final values at 1/10, 1/6, 3/10, 1/2, 7/10, 5/6, 9/10 of a step:");
    for (const uint64_t count : verdict.at_parts) std::printf(" %llu", count);
    std::printf("\n");
    CHECK(play != Play::MOTION || verdict.bad != 0 || std::ranges::min(verdict.at_parts) != 0);
    pass = pass && verdict.bad == 0;
  }

  // A control fails the bar in some play.
  bool controls = true;
  const auto control = [&](const char* name, const std::array<Pass, 2>& control_passes, Play first_play, const Start& start_at) {
    std::printf("CONTROL %s\n", name);
    bool failed = false;
    for (const Play play : {Play::CAMERA, Play::MOTION, Play::TURNED}) {
      if (play < first_play) continue;
      const Verdict verdict = run_play(play, control_passes, start_at, false);
      if (!verdict.ran) return false;
      failed = verdict.bad != 0;
      if (failed) break;
    }
    std::printf("%s (%.0f s)\n", failed ? "  fails the bar, as it must" : "  VOID: it passes the bar", seconds());
    controls = controls && failed;
    return true;
  };
  for (const Mutant& mutant : MUTANTS) {
    std::array<Pass, 2> mutant_passes;
    if (!build(mutant.edits, &mutant_passes)) {
      std::printf("VOID: %s: its lines are not in the shader once\n", mutant.name);
      return 1;
    }
    CHECK(control(mutant.name, mutant_passes, mutant.first_play, {.first_frame = FIRST_ODD}));
  }
  size_t before = 0;  // the last frame without history: nothing before it reaches the control's
  for (size_t index = 0; index < FRAMES.size(); ++index) {
    if (!FRAMES[index].history) {
      CHECK(control((std::string("the history taken on: ") + FRAMES[index].what).c_str(), passes, Play::CAMERA, {.first_frame = before, .history_on = index}));
      before = index;
    }
  }
  CHECK(control("the history's sets never swapped", passes, Play::CAMERA, {.first_frame = FIRST_ODD, .parity_kept = true}));
  std::printf("peak private memory %.2f GB, %.0f s\n", tw_test::PrivateGb(true), seconds());
  std::printf("%s\n", !pass ? "RT AO HALF: FAIL" : (controls ? "RT AO HALF: PASS (every control fails)" : "RT AO HALF: VOID (a control passes)"));
  return (pass && controls) ? 0 : 1;
}
