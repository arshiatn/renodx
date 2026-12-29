// Rigid objects' motion by place and the word "known / not known" (twattila/object_motion.hpp with
// Shaders::past_compute_shader, motion_past.hlsli, motion_past.cs; the design's 3.1 and 3.3), through the add-on's own
// draw, record and resolve code: DrawObjectMotion binds its shaders, views and constants, the harness then draws as the
// game would. Compiled from this tree's shader files; a CONTROL is the same test on a shader with one line changed (its
// text replaced while it is read), on the host without past_compute_shader (today's two searches and the 32-frame gate),
// or on a header with one line changed (run.ps1's planted faults, tw_fault_switch.hpp: 8 rings, no_camera, no_reread, always_known,
// mixed_textures, anchors_bound, views_kept): it must fail.
// The bars, written before any data (the design's section 5; 3840 x 2160 render pixels). Motions are read as 32-bit
// floats: one point an instance, the draw's vertex shader's MOTION0 / MOTION1 through stream output.
//   T-RIG   every motion marked known within 1e-3 px of the object's own (last frame's rows, last frame's camera), 0
//           false; an object whose rows are last frame's writes none (depth 0: the camera's is its own). Known from: a start's first moving frame where its step is <= 0.08 m, else the third; a thing first
//           seen moving from its fourth frame; 200 arrows >= 95 % known. A start, a stop, crossing pairs, a row that speeds
//           up to 12 m/s, a ship's 80 equal parts, a pause (dt = 0), one frame of 0.5 s. Shared places: a part turning on the
//           spot, four blades on one pivot (standing, stood first, carried at 2 m/s). A record asked for twice goes to one
//           object, the other is counted, and the next frame has both right. Three in a row whose nearest old place is another's
//           (the first guess false): 0 false. Twins (equal rows, a thing drawn twice) with a pause: 0 false, their frames "not
//           known" printed. The 1e-3 px on the draws on the screen now and last frame (ruling V30): off it no pixel reads the
//           motion, and float32's floor, k x 2^-24 x |screen position| (k <= 4.7 measured, WARP 4.0 and GPU 4.7: the GPU's
//           divide is not exact), passes 1e-3 px beyond ~1.9 half-widths; those draws print their largest k apart (every word
//           off the screen). The known shares count every draw, as before.
//           CONTROLS: the gate put back (the host without past_compute_shader); velocity per frame; a guess let through
//           (the arrows; the false first guess: wrong > 0);
//           no 1 mm tie and a claim's winner not settled; the claim of step 1 left out.
//   T-RIG0  equal standing objects 0.2 to 2.4 m apart, stacked, at random, at the campaign's scale, entering at the
//           screen's edge (120 frames of pan, 120 still): 0 flagged moved, 0 with a motion of their own; their motion the
//           camera's: 99.9 % within 1e-2 px, none above 0.1 px. The other games' two searches (motion_rigid.cs) at every
//           spacing but 0.2 m, the campaign's scale too, in four frame phases: 0 flagged moved, 0 wrong. (0.2 m: more equal
//           objects in reach of a cell than its 8 slots, its known limit; printed.) CONTROL: the same searches when a record
//           whose object still stands there may be taken, at every spacing (the first of up to 8 frame phases that fails: the
//           records follow the frame number); the first pass left out (run.ps1 stands_unasked).
//           Two at one place, half a turn apart, 40 times, beside one of the mesh that moves (so that each frame has its
//           table): each finds a record of its own in each of the last 20 of 80 frames (motion_rigid.cs's flags alone; the
//           draw knows no turn and takes either of the two). CONTROL: the key with the signs left in its top bits.
//           One of a row 1 m apart starts at frame 40 with 0.1 m a frame: its own motion within 1e-2 px in each of the last 20
//           of 120 frames, nothing else wrong but the first frame it is drawn again in: no table of last frame's yet, the camera's
//           motion as in the frames before it (its own 0.1 m there are 0.27 px at most: 1920 x 1.3 x 0.1 / (30.4 x 30.3)).
//           CONTROL: every record without a velocity taken for one whose object stands.
//   T-SCALE a thing of 2 m a frame on the campaign maps (0.1 units a metre: Pharaoh, Troy; 0.04: Attila, Rome II, Thrones,
//           Warhammer I + II), by place and through today's searches: its own motion within 1e-2 px in each of the last 20 of
//           80 frames. CONTROLS at 0.1: a twentieth for every game (the search ends at 1.25 m), the scale sent as a yes.
//   T-FAR   T-RIG0 and T-RIG where the battles are fought (a recording's eye: -812.8, 92.4, 424.2): the eye and 400 objects 3
//           to 30 m before it 300 m and 1 km from the world's origin, the camera turned, still and moving, a new jitter
//           each frame in the game's rows: T-RIG0's bars (99.9 % within 1e-2 px, none above 0.1 px), >= 95 % of the moving known
//           from their fourth frame; the moving ones within T-RIG's 1e-3 px (ruling V23). CONTROLS at 1 km: the sums as before 12-20
//           (absolute, the jitter taken off in the shader); both sums absolute without the jitter (the eye left at the origin); the
//           standing objects' own motion with those; the movers' difference added to the game's place in clip space (before V23).
//   T-SIZE  65,536 and 131,072 objects: 0 dropped; no list of the place cells longer than 64, of the untaken ones 128; the
//           131,073rd not known, counted; no walk of a list cut short. CONTROL: walks cut short after 2 (the longest list of the
//           places is 5, so the 8 slots a cell of today's tables would leave nothing out), counted. The bars' world: equal objects 1 m
//           apart in all three directions, 32 high. (With untaken cells of 5 m its lists reached 175 and 250, 12-19; the cells
//           are 2.5 m since.) Two more rows: a grid on the ground, 1 m apart.
//   T-RING  5,000 moving draws a frame: no ring taken again within three frames. CONTROL: 8 rings.
//   T-BAN   a banner at rest, the time advancing: its sway within 1e-3 px of the game's shader at both times.
//           CONTROL: no past (the camera's motion alone).
//   T-GRASS the grass's motion where the eye flies towards it (30 m/s at 60 frames a second): a blade is as high as its distance
//           says, so last frame's place is the game's shader's with last frame's clock AND eye, within T-WORD's 1e-2 px, in the draw
//           and in the version for drawing it again; on a cut the camera's motion alone (this frame's clock and eye). Printed: how
//           far this frame's eye would put it off, over 0.1 px or the row says nothing. CONTROLS: this frame's eye in the shader;
//           last frame's eye kept on a cut (run.ps1 eye_kept_on_cut).
//   T-WORD  the word as the design's table has it, on a first frame, with a past, on a cut and after it: rigid objects in the draw
//           and with a refused pixel shader (not drawn again with the word: none of their own, ruling V32), a mover in the draw
//           behind a transparency pass (unordered access views: the pass not drawn again, the mover's word kept; CONTROL: drawn
//           again with the word, run.ps1 redrawn_with_word), through OnMovingDraw: no replay asked with the word (ruling V36;
//           CONTROL: draw_again kept, run.ps1 replay_with_word), and in the draw a leaf (wind), a soldier, a cloth (deformed) and the
//           ocean (two textures; also with one of them without a past), with the tables full. The value within 1e-2 px of the
//           game's shader at last frame's camera: with last frame's time and textures when known, this frame's when not. The
//           cut is told by note_camera, after the draw's first look at the view. CONTROLS: the word always known; the
//           view not read again after note_camera; may_know always true (each kind); the ocean without a past with the textures mixed;
//           the cloth's anchors read while its capture's writes are bound, or their view not set again for a second draw
//           (both ways no cloth had a past before 12-20). The mover's change of depth in the motion's third channel (R-2381): in the draw,
//           behind the blended pass that writes no depth and blended at EQUAL, within 1e-4 m; the same two controls.
//   T-FIGURE a man on a campaign map of 0.04 units a metre, himself at life size (Rome II, Thrones), who walks 0.0233 units a
//           frame (1.4 m/s at 60 fps), through the other games' look-up: his own motion within 1e-2 px from the second frame.
//           CONTROLS: his search at the map's metre too (0.02 units); that in the draw alone, in the records alone (run.ps1).
//   T-WORD32 (ruling V27) the motion in 32 bits: a flat face at ~500 px a frame within 1e-3 px, in the draw.
//           CONTROL: the in-draw motion target in 16 bits (object_motion.hpp, run.ps1 half_motion).
//   T-SLOW (ruling V17) a hull turning 0.3 degrees a second, a moored hull swinging through its turning points, a thing sliding
//           5 mm a second, at the origin and 1 km from it, a still camera: T-RIG's bar at both (ruling V26). CONTROL: the look-up's
//           tolerance deciding what stands. Eight equal things 12 mm apart sliding 5 mm a second, one frame of 2 s: T-RIG's bar.
//           MUTANT: SETTLE's velocity 0 where the rows are within the tolerance (ruling V26).
//   T-OVER  (ruling V18) 24 cloths, 16 sails and 24 ropes a frame in an order of their own each frame, two of each kind equal and
//           0.3 m apart, through NVIDIA's UAV overlap as the game has it (on the GPU; 600 frames): each its own past
//           within 1e-2 px, all known. CONTROL: the draw after each capture reads the anchors from before the frame. Printed: the
//           overlap left open to the frame's end. (ruling V22) 24 equal cloths 0.3 m apart in two rows, four cloths, four and eight
//           ropes from one pin, 12 cloths 0.3 m apart in one row, 24 0.6 m apart: none wrong, the known share printed. CONTROLS, today's
//           code a part at a time: the deformed look-up as before (the crowded cloths), the capture's key without the draw's slot (the
//           cloths from one pin).
//   T-CAM  b11: last frame's b0, byte for byte (its jittered rows), this frame's on the first frame, after a gap and on a
//           cut; after RestoreBindings the game's own b11 again. CONTROL: the camera not kept.
//   T-PIC   the in-draw versions' picture and depth byte-equal to the game's shader: moving, still, cut out, and over a
//           depth pre-pass of the game's with an EQUAL test. CONTROL: one output moved by its last bit.
//   T-OLD   a host without past_compute_shader: a row without an in-draw version drawn again only while it moves (standing,
//           moving, stopped again), as before. CONTROL: past_compute_shader set for it (the count must change: with the
//           word nothing is drawn again, ruling V32).
//   T-KEPT  (R-2372) the vertex stage's slots kept known through a run (object_motion.hpp kept_views): 35 draws a frame of soldiers,
//           rigid objects, a leaf, a cloth and the ocean, between them the game's calls that change a slot (told through what Install
//           registered, as ReShade tells them), another add-on's effects and the add-on's own binds that tell nothing: the motions,
//           their targets, the picture and its depth byte-equal to a run that reads every slot again before each draw, no known slot
//           wrong; in both runs none of the game's own buffers and views at our slots lost (bound, or kept to be put back, after
//           each draw). CONTROLS (run.ps1, part kept): each thing that makes a slot unknown left out, a listener not registered, a
//           binding of the game's not kept. Its digest is the read-again run's: equal to an older header's, whose draws read every
//           slot.
//   T-DUMP  (part "dump") four moving draws in a row in a "draws" frame of the pass dump, its event before the motion's own callback as
//           in the add-on: every event has the game's shaders and its three targets, and the picture, depth and motions are those of a run
//           without a dump. CONTROL: the dump without restore_game_state must keep a shader that is not the game's.
//           The game's clock steps alike from 16 presents before a take until its last frame is read; CONTROL: a host without one.
//   COST    (ruling V34; part "cost", only when named: run.ps1 -Cost) V27's cost: 64 full-screen layers in the draw, the
//           game's draw timed with the motion in 32 and in 16 bits (half_motion's exe). Untimed numbers, no bar.
//   CPU     (R-2372; part "cpu", only when named: this exe and one with the header before) DrawObjectMotion's CPU time a frame over the
//           12-20 stress replay's moving draws, and its push_descriptors listener's an event. Numbers, no bar here.
//   T-PROVOKING (part "provoking") the triangle numbers from meshoptimizer's provoking index buffer: provoking.hpp has its bars.
//   T-SKY   (part "sky") the campaign map's sky dome, which hangs at a fixed step from the eye: sky.hpp has its bars.
//   T-SEA   (parts "sea", "sea_p7") the battle sea's own motion: sea.hpp has its bars; with soldiers in one frame: T-PASSES' last rows.
// tests.exe <twattila folder> <the game's shader dump (0x347F3DD9.vs_4_0.cso)> [a part's name, as main lists them; all] [the name
// of the line this exe's header has changed]
#include <windows.h>
#include <d3d11.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "../part_names.hpp"
#include "../tw_cpu_clock.hpp"
#include "../tw_device.hpp"
#include "../tw_forward_surface.hpp"
#include "../tw_fxc_cache.hpp"
#include "../tw_lobe_normal.hpp"

#include "src/games/twattila/fast_geometry_shader.hpp"
#include "src/games/twattila/object_motion.hpp"
#include "src/games/twattila/pass_dump.hpp"
#include "src/games/twattila/soldier_host.hpp"

#include "../tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Attila rigid motion by place test";
static size_t growth_lines = 0;  // the soldiers' records' (T-NUMBERS)
static size_t pair_lines = 0;    // no second pair of targets (T-PASSES)
static size_t right_lines = 0;    // the picture check of provoking_index.hpp (T-PROVOKING): right
static size_t refusal_lines = 0;  // and given up
static size_t deferred_lines = 0;  // a mesh written on a deferred context
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  std::printf("log: %s\n", message);
  growth_lines += (std::string_view(message).find("soldiers' records have room") != std::string_view::npos ? 1u : 0u);
  pair_lines += (std::string_view(message).find("second pair of targets") != std::string_view::npos ? 1u : 0u);
  right_lines += (std::string_view(message).find("check right.") != std::string_view::npos ? 1u : 0u);
  refusal_lines += (std::string_view(message).find("the card's own from now on") != std::string_view::npos ? 1u : 0u);
  deferred_lines += (std::string_view(message).find("written on a deferred context keeps") != std::string_view::npos ? 1u : 0u);
}

// ReShade's events: who listens to each now, and an event raised to them.
static std::map<reshade::addon_event, std::vector<void*>> listeners;
extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event event, void* listener) { listeners[event].push_back(listener); }
extern "C" __declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event event, void* listener) { std::erase(listeners[event], listener); }

template <reshade::addon_event EVENT, typename... Arguments>
static void Raise(const Arguments&... arguments) {
  for (void* listener : listeners[EVENT]) reinterpret_cast<typename reshade::addon_event_traits<EVENT>::decl>(listener)(arguments...);
}

using Microsoft::WRL::ComPtr;
namespace om = twattila::object_motion;

static void Require(bool good, const char* what) {
  if (!good) throw std::runtime_error(what);
}

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr float FRAME = 1.f / 30.f;
using Rows = std::array<float, 12>;
using Matrix = std::array<float, 16>;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static mock::Device mock_device;
static mock::CommandList cmd_list;
static std::string shader_folder;
static std::string dump_folder;
static std::string rope_folder;  // the .cso and decompiled .hlsl of each of ROPE_SHADERS (TestSurface)
static decltype(om::Shaders::drawn_rows) drawn_rows = nullptr;  // the next Start's

// ---------------------------------------------------------------------------------------------------------------- shaders

// Replacements made in every file as it is read; each must be found (`found` counts).
struct Change {
  std::string from;
  std::string to;
  int found = 0;
};

struct FolderInclude : ID3DInclude {
  std::vector<Change>* changes = nullptr;
  std::map<const void*, std::filesystem::path> folders;  // of the files being read: an include's path is from its own file
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID from, LPCVOID* data, UINT* bytes) override {
    const auto known = folders.find(from);
    const std::filesystem::path path = (known != folders.end() ? known->second : std::filesystem::path(shader_folder)) / name;
    std::string text = Read(path);
    if (text.empty()) return E_FAIL;
    auto* copy = new char[text.size()];
    std::memcpy(copy, text.data(), text.size());
    *data = copy;
    *bytes = static_cast<UINT>(text.size());
    folders[copy] = path.parent_path();
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID data) override {
    folders.erase(data);
    delete[] static_cast<const char*>(data);
    return S_OK;
  }
  std::string Read(const std::filesystem::path& path) const {
    std::ifstream file(path, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (changes == nullptr) return text;
    for (Change& change : *changes) {
      for (size_t at = text.find(change.from); at != std::string::npos; at = text.find(change.from, at + change.to.size())) {
        text.replace(at, change.from.size(), change.to);
        ++change.found;
      }
    }
    return text;
  }
};

static std::vector<uint8_t> CompileText(const std::string& text, const std::string& name, const std::string& target,
                                        std::vector<Change>* changes = nullptr) {
  FolderInclude include;
  include.changes = changes;
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const std::string major = target.substr(3, 1);
  const std::string minor = target.substr(5, 1);
  const std::array<D3D_SHADER_MACRO, 4> macros = {{{"__SHADER_TARGET_MAJOR", major.c_str()}, {"__SHADER_TARGET_MINOR", minor.c_str()}, {"NDEBUG", "1"}, {nullptr, nullptr}}};
  if (FAILED(tw_test::CompileKept(text.data(), text.size(), name.c_str(), macros.data(), &include, "main", target.c_str(),
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s: %s\n", name.c_str(), (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not compiled"));
    throw std::runtime_error("a shader did not compile");
  }
  const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {bytes, bytes + code->GetBufferSize()};
}

// "motion_rigid_sm3.vs_4_0" from the twattila folder.
static std::vector<uint8_t> CompileFile(const std::string& stem, std::vector<Change>* changes = nullptr) {
  FolderInclude include;
  include.changes = changes;
  const std::string text = include.Read(std::filesystem::path(shader_folder) / (stem + ".hlsl"));
  Require(!text.empty(), (stem + " missing").c_str());
  return CompileText(text, stem, stem.substr(stem.find('.') + 1), changes);
}

static std::vector<uint8_t> Load(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// ------------------------------------------------------------------------------------------------------------------- host

// A motion row as the add-on installs it, and the draw it is for.
struct Row {
  std::string name;
  std::string profile;
  uint32_t hash = 0;
  om::MotionKind kind = om::MotionKind::RIGID;
  std::string record = {};        // its record shader's stem (rigid rows: their own)
  uint8_t history_textures = 0;
};
static const Row RIGID_SM3 = {"rigid_sm3", "vs_4_0", 0x347F3DD9};
static const Row BANNER = {"rigid_blend_wind_sm3", "vs_4_0", 0x10FE7EBC};
static const Row GRASS_SM5 = {"grass00", "vs_5_0", 0xF3741248, om::MotionKind::WIND};
static const Row GRASS_SM4 = {"grass01", "vs_4_0", 0x01FA9CDE, om::MotionKind::WIND};
static const Row LEAF = {"leaf_sm3", "vs_4_0", 0x46C616F0, om::MotionKind::WIND};
static const Row SOLDIER = {"unit_sm3", "vs_4_0", 0x5F9CD405, om::MotionKind::UNIT, "motion_unit_point"};
static const Row SOLDIER_FOUR_BONES = {"unit_4_bones_sm3", "vs_4_0", 0x0ECFE74C, om::MotionKind::UNIT, "motion_unit_point_4_bones"};
static const Row CLOTH = {"cloth_sm3", "vs_4_0", 0x772B26FF, om::MotionKind::DEFORMED, "motion_capture_cloth_sm3"};
static const Row SAIL = {"sail_sm3", "vs_4_0", 0xD11B5EC7, om::MotionKind::DEFORMED, "motion_capture_sail_sm3"};
static const Row ROPE = {"rope_sm3", "vs_4_0", 0x8D0D26B9, om::MotionKind::DEFORMED, "motion_capture_rope_sm3"};
static const Row OCEAN = {"ocean_shallow_sm3", "vs_4_0", 0x97101A59, om::MotionKind::HISTORY, {}, 0b1010};

// The host's view (the frame, its cameras and times).
static uint64_t frame_number = 100;
static Matrix camera_now = {};
static Matrix camera_before = {};
static float time_now = 1.f;
static float time_before = 1.f;
static bool camera_cut = false;  // what the view says: last frame's until note_camera tells this frame's
static bool cut_told = false;    // this frame's
static uint64_t noted_cameras = 0;
// The jitter of the game's rows (clip x and y per w), a new one each frame where `camera_jitters`.
static bool camera_jitters = false;
static std::array<float, 2> camera_jitter = {};
static bool camera_eye_left_out = false;  // a control's: the host's view without the eye

// Where a camera's rows put its eye (right, up x 16 / 9 and forward, each with the eye's place along it, negative).
static std::array<float, 4> EyeOf(const Matrix& camera) {
  std::array<float, 4> eye = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    eye[axis] = -((camera[3] * camera[axis]) + (camera[7] * camera[4 + axis] * (81.f / 256.f)) + (camera[15] * camera[12 + axis]));
  }
  return eye;
}

static bool MakeView(ID3D11Buffer*, om::View* view) {
  *view = {.frame = frame_number,
           .width = WIDTH,
           .height = HEIGHT,
           .constants = {.current = camera_now,
                         .previous = camera_before,
                         .times = {time_before, time_now, static_cast<float>(WIDTH), static_cast<float>(HEIGHT)},
                         .game_jitter = {camera_jitter[0], camera_jitter[1], 0.f, 0.f}},
           .camera_cut = camera_cut};
  if (!camera_eye_left_out) {
    view->constants.eye = EyeOf(camera_now);
    view->constants.previous_eye = EyeOf(camera_before);
  }
  return true;
}

// At (x, y, z) looking down +z (x right, y up), near 1, far 1000: clip = (x - cx, 16 / 9 (y - cy), ..., z - cz).
static Matrix Camera(float x, float y, float z) {
  constexpr float FAR_PLANE = 1000.f;
  constexpr float SCALE = FAR_PLANE / (FAR_PLANE - 1.f);
  return {1.f, 0.f, 0.f, -x, 0.f, 16.f / 9.f, 0.f, -y * 16.f / 9.f, 0.f, 0.f, SCALE, -SCALE - (SCALE * z), 0.f, 0.f, 1.f, -z};
}

// An eye turned by `yaw` and `pitch` (right, up, forward), and its camera as Camera's, rounded once (`projection`: x, y and depth scales, near 1).
struct Eye {
  std::array<double, 3> at = {};
  double yaw = 0.0;
  double pitch = 0.0;
  [[nodiscard]] std::array<std::array<double, 3>, 3> Axes() const {
    return {{{std::cos(yaw), 0.0, -std::sin(yaw)},
             {-std::sin(yaw) * std::sin(pitch), std::cos(pitch), -std::cos(yaw) * std::sin(pitch)},
             {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)}}};
  }
};
static Matrix Camera(const Eye& eye, const std::array<double, 3>& projection = {1.0, 16.0 / 9.0, 1000.0 / 999.0}) {
  const auto axes = eye.Axes();
  const auto row = [&](const std::array<double, 3>& axis, double scale, double add) {
    return std::array<float, 4>{static_cast<float>(axis[0] * scale), static_cast<float>(axis[1] * scale), static_cast<float>(axis[2] * scale),
                                static_cast<float>(add - (scale * ((axis[0] * eye.at[0]) + (axis[1] * eye.at[1]) + (axis[2] * eye.at[2]))))};
  };
  Matrix camera = {};
  std::ranges::copy(row(axes[0], projection[0], 0.0), camera.begin());
  std::ranges::copy(row(axes[1], projection[1], 0.0), camera.begin() + 4);
  std::ranges::copy(row(axes[2], projection[2], -projection[2]), camera.begin() + 8);
  std::ranges::copy(row(axes[2], 1.0, 0.0), camera.begin() + 12);
  return camera;
}

struct Host {
  std::vector<uint8_t> motion_code;
  std::vector<uint8_t> record_code;
  std::vector<uint8_t> draw_code;
  std::vector<uint8_t> redraw_pixel_code;
  std::vector<uint8_t> past_code;
  std::vector<uint8_t> rigid_code;
  std::vector<uint8_t> unit_records_code;
  std::vector<uint8_t> capture_code;
  std::vector<uint8_t> places_code;
  std::vector<uint8_t> sea_pixels_code;
  std::array<om::MotionShader, 1> rows;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11GeometryShader> motions_out;  // the draw's MOTION0 / MOTION1
  ComPtr<ID3D11VertexShader> game_shader;
  std::vector<uint8_t> game_code;
  twattila::soldier_motion::InputLayout said_layout;  // `layout`, as object_motion keeps it
  UINT vertex_stride = 0;
  std::map<std::string, UINT> vertex_offsets;  // by semantic ("TEXCOORD0")
};

static ComPtr<ID3D11PixelShader> game_pixel_shader;
static std::vector<uint8_t> game_pixel_code;
static std::vector<uint8_t> game_surface_code;  // where Fog Strength stands in game_pixel_code already (TestSurface): with its surface, as OnInitPipeline makes it; else empty
static ComPtr<ID3D11Buffer> camera_constants;
static ComPtr<ID3D11Buffer> other_constants;
static ComPtr<ID3D11Buffer> animation_constants;  // every value the animation page's width
static ComPtr<ID3D11Buffer> wind_constants;       // a strong wind
static std::vector<uint8_t> camera_uploaded;      // the game's b0 as last written
static ComPtr<ID3D11Texture2D> depth_texture;
static ComPtr<ID3D11DepthStencilView> depth_view;
static ComPtr<ID3D11DepthStencilState> depth_less;
static ComPtr<ID3D11DepthStencilState> depth_equal;
static ComPtr<ID3D11RasterizerState> raster;
static std::array<ComPtr<ID3D11Texture2D>, 3> colors;
static std::array<ComPtr<ID3D11RenderTargetView>, 3> color_views;

static ComPtr<ID3D11Buffer> MakeBuffer(UINT bytes, UINT bind, const void* data = nullptr, D3D11_USAGE usage = D3D11_USAGE_DEFAULT,
                                       UINT access = 0) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = usage, .BindFlags = bind, .CPUAccessFlags = access};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Require(SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr ? &init : nullptr), buffer.GetAddressOf())), "a buffer");
  return buffer;
}

// A host with `row`: by place (the `_past` shaders, motion_past.cs) or today's; with its in-draw version or without.
static Host MakeHost(const Row& row, bool past, bool in_draw, std::vector<Change> changes = {}) {
  Host host;
  const std::string suffix = (past ? "_past." : ".");
  host.motion_code = CompileFile("motion_" + row.name + suffix + row.profile, &changes);
  if (row.kind == om::MotionKind::RIGID) {
    host.record_code = CompileFile("motion_record_" + row.name + "." + row.profile, &changes);
  } else if (!row.record.empty()) {
    host.record_code = CompileFile(row.record + "." + row.profile, &changes);
  }
  if (row.kind == om::MotionKind::UNIT) {
    host.unit_records_code = CompileFile("motion_unit_records.cs_5_0", &changes);
  }
  if (row.kind == om::MotionKind::DEFORMED) {
    host.capture_code = CompileFile("motion_capture" + suffix + "ps_5_0", &changes);
  }
  if (in_draw) {
    host.draw_code = CompileFile("motion_draw_" + row.name + (row.kind == om::MotionKind::SEA ? "_sea." : suffix) + row.profile, &changes);
  }
  if (row.kind == om::MotionKind::SEA) {
    host.places_code = CompileFile("motion_sea_places.cs_5_0", &changes);
    host.sea_pixels_code = CompileFile("motion_sea_pixels.cs_5_0", &changes);
  }
  host.redraw_pixel_code = CompileFile(row.kind == om::MotionKind::UNIT ? "motion_unit_recorded_past.ps_5_0" : (past ? "motion_wind_past.ps_5_0" : "motion_wind.ps_5_0"), &changes);
  if (past) {
    host.past_code = CompileFile("motion_past.cs_5_0", &changes);
  } else {
    host.rigid_code = CompileFile("motion_rigid.cs_5_0", &changes);
  }
  for (const Change& change : changes) {
    Require(change.found != 0, ("a control's text not found: " + change.from).c_str());
  }
  char file[40] = {};
  std::snprintf(file, sizeof(file), "\\0x%08X.%s.cso", row.hash, row.profile.c_str());
  host.game_code = Load(dump_folder + file);
  Require(!host.game_code.empty(), "the game's shader missing in the dump");
  Require(SUCCEEDED(device->CreateVertexShader(host.game_code.data(), host.game_code.size(), nullptr, host.game_shader.GetAddressOf())), "the game's shader");
  // Its inputs: the rows POSITION1-3 by instance, the rest by vertex, four floats each.
  ComPtr<ID3D11ShaderReflection> reflection;
  Require(SUCCEEDED(D3DReflect(host.motion_code.data(), host.motion_code.size(), IID_PPV_ARGS(reflection.GetAddressOf()))), "reflection");
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(index, &input);
    if (input.SystemValueType != D3D_NAME_UNDEFINED) continue;
    const bool placed = std::strcmp(input.SemanticName, "POSITION") == 0 && input.SemanticIndex >= 1 && input.SemanticIndex <= 3;
    elements.push_back({.SemanticName = input.SemanticName,
                        .SemanticIndex = input.SemanticIndex,
                        .Format = (input.ComponentType == D3D_REGISTER_COMPONENT_UINT32 ? DXGI_FORMAT_R32G32B32A32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT),
                        .InputSlot = (placed ? 1u : 0u),
                        .AlignedByteOffset = (placed ? (input.SemanticIndex - 1) * 16 : host.vertex_stride),
                        .InputSlotClass = (placed ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA),
                        .InstanceDataStepRate = (placed ? 1u : 0u)});
    const auto& element = elements.back();
    host.said_layout.elements.push_back({.name = element.SemanticName, .index = element.SemanticIndex, .format = element.Format, .slot = element.InputSlot,
                                         .offset = element.AlignedByteOffset, .step = element.InstanceDataStepRate});
    if (!placed) host.vertex_offsets[std::string(input.SemanticName) + std::to_string(input.SemanticIndex)] = host.vertex_stride;
    host.vertex_stride += (placed ? 0u : 16u);
  }
  Require(SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), host.motion_code.data(), host.motion_code.size(),
                                              host.layout.GetAddressOf())), "the input layout");
  if (in_draw) {
    constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 2> MOTIONS = {{{.SemanticName = "MOTION", .SemanticIndex = 0, .ComponentCount = 4},
                                                                    {.SemanticName = "MOTION", .SemanticIndex = 1, .ComponentCount = 4}}};
    constexpr UINT STRIDE = 32;
    Require(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(host.draw_code.data(), host.draw_code.size(), MOTIONS.data(),
                                                                   static_cast<UINT>(MOTIONS.size()), &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                   host.motions_out.GetAddressOf())), "the motions' stream output");
  }
  return host;
}

// object_motion's Install without ReShade's registrations, its objects made anew.
static void Start(Host* host, const Row& row, bool follows = true) {
  context->ClearState();
  om::internal::state.objects = {};
  om::internal::state.in_draw = {};
  om::internal::state.uav_overlap = {.loaded = true};
  om::internal::targets_kept.store(false);
  om::internal::bindings_kept.store(false);
  host->rows[0] = {.hash = row.hash, .motion_shader = host->motion_code, .kind = row.kind, .record_shader = host->record_code,
                   .history_textures = row.history_textures, .draw_shader = host->draw_code, .places_shader = host->places_code};
  om::internal::state.shaders = {.shaders = host->rows,
                                 .wind_pixel_shader = host->redraw_pixel_code,
                                 .unit_pixel_shader = host->redraw_pixel_code,
                                 .unit_records_compute_shader = host->unit_records_code,
                                 .capture_pixel_shader = host->capture_code,
                                 .rigid_compute_shader = host->rigid_code,
                                 .past_compute_shader = host->past_code,
                                 .sea_pixels_shader = host->sea_pixels_code,
                                 .note_camera = [](ID3D11Buffer*) {
                                   ++noted_cameras;
                                   camera_cut = cut_told;
                                 },
                                 .drawn_rows = drawn_rows};
  om::internal::by_past.store(!host->past_code.empty());
  om::internal::camera_noted_frame.store(UINT64_MAX);
  om::internal::make_view.store(&MakeView);
  auto& signatures = om::internal::pixel_shaders.draw_signatures;
  signatures.assign(1, {});
  om::internal::pixel_shaders.shaders.clear();
  om::internal::pixel_shaders.generation.fetch_add(1);
  if (!host->draw_code.empty()) {
    const auto program = twattila::dxbc::Read(host->draw_code);
    twattila::dxbc::SignatureElement unused;
    twattila::dxbc::FindSignatureElement(host->draw_code, program, "OSGN", [&](const twattila::dxbc::SignatureElement& element, uint32_t reg) {
      if (element.name == "MOTION" && element.index == 0) {
        signatures[0].motion_register = reg;
      }
      signatures[0].outputs.push_back({.name = std::string(element.name), .index = element.index, .reg = reg, .mask = element.mask});
      return false;
    }, &unused);
    if (follows) {
      const auto* row = twattila::surface_export::ExportRow(game_pixel_code);
      om::internal::pixel_shaders.shaders[reinterpret_cast<uint64_t>(game_pixel_shader.Get())] = {
          .code = game_pixel_code,
          .surface_code = (row != nullptr ? twattila::fog_layers::Patch(twattila::surface_export::AddTargets(game_pixel_code, *row)) : game_surface_code)};
    }
  }
  frame_number += 100;  // no frame follows the last test's
  camera_cut = false;
  cut_told = false;
}

// The game's constants (camera_VS_PS c0, c9-c12, c26.x). `seen_from`: another camera's eye in c0.
static void UploadCamera(const Matrix& camera, float time, const Matrix* seen_from = nullptr) {
  std::array<float, 36 * 4> constants = {};
  std::ranges::copy(EyeOf(seen_from != nullptr ? *seen_from : camera), constants.begin());
  std::ranges::copy(camera, constants.begin() + (9 * 4));
  // As anti_aliasing.hpp JitterCamera.
  for (size_t component = 0; component < 4; ++component) {
    constants[(9 * 4) + component] += camera_jitter[0] * constants[(12 * 4) + component];
    constants[(10 * 4) + component] += camera_jitter[1] * constants[(12 * 4) + component];
  }
  constants[26 * 4] = time;
  context->UpdateSubresource(camera_constants.Get(), 0, nullptr, constants.data(), 0, 0);
  camera_uploaded.resize(sizeof(constants));
  std::memcpy(camera_uploaded.data(), constants.data(), sizeof(constants));
}

// The frame's end: object_motion's, then the GPU done with it (a present's flush; the flags' read-back never waits).
static void EndFrame() {
  om::Resolve(context.Get(), frame_number);
  ComPtr<ID3D11Query> done;
  constexpr D3D11_QUERY_DESC DESC = {.Query = D3D11_QUERY_EVENT};
  Require(SUCCEEDED(device->CreateQuery(&DESC, done.GetAddressOf())), "a query");
  context->End(done.Get());
  while (context->GetData(done.Get(), nullptr, 0, 0) == S_FALSE) {}
}

// The frame's camera and time, its depth empty.
static void BeginFrame(const Matrix& camera, float step) {
  ++frame_number;
  camera_before = camera_now;
  camera_now = camera;
  time_before = time_now;
  time_now += step;
  camera_jitter = {};
  if (camera_jitters) {
    const auto phase = static_cast<uint32_t>(frame_number % 16) + 1;
    camera_jitter = {2.f * (twattila::frame_history::Halton(phase, 2) - 0.5f) / WIDTH, 2.f * (twattila::frame_history::Halton(phase, 3) - 0.5f) / HEIGHT};
  }
  UploadCamera(camera, time_now);
  context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
}

// The game's state for a draw of `host`'s row over the vertices and the instances' rows.
static void BindGame(const Host& host, ID3D11Buffer* vertices, ID3D11Buffer* instances, ID3D11DepthStencilState* depth_state) {
  const std::array<ID3D11Buffer*, 2> buffers = {vertices, instances};
  const std::array<UINT, 2> strides = {host.vertex_stride, sizeof(Rows)};
  constexpr std::array<UINT, 2> OFFSETS = {};
  context->IASetInputLayout(host.layout.Get());
  context->IASetVertexBuffers(0, 2, buffers.data(), strides.data(), OFFSETS.data());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(host.game_shader.Get(), nullptr, 0);
  context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
  const om::MotionKind kind = host.rows[0].kind;
  const std::array<ID3D11Buffer*, 4> constants = {camera_constants.Get(), (kind == om::MotionKind::WIND ? wind_constants : other_constants).Get(),
                                                  (kind == om::MotionKind::UNIT ? animation_constants : other_constants).Get(), other_constants.Get()};
  context->VSSetConstantBuffers(0, 4, constants.data());
  std::array<ID3D11RenderTargetView*, 3> targets = {color_views[0].Get(), color_views[1].Get(), color_views[2].Get()};
  context->OMSetRenderTargets(3, targets.data(), depth_view.Get());
  om::internal::targets_kept.store(false);
  context->OMSetDepthStencilState(depth_state, 0);
  context->RSSetState(raster.Get());
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
}

using Command = renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments>;
static Command MakeCommand(const Host& host, UINT vertices, UINT instances, UINT first_instance, UINT mesh = 0) {
  // The mesh: the key is made of the index buffer (none) and the vertex count; `mesh` further vertices tell two apart.
  return {.cmd_list = &cmd_list,
          .arguments = {.vertex_count = vertices + mesh, .instance_count = instances, .first_vertex = 0, .first_instance = first_instance},
          .callback_data = host.rows.data()};
}

static std::vector<uint8_t> ReadBuffer(ID3D11Resource* resource, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  Require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf())), "staging");
  const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1};
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, resource, 0, &box);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map");
  std::vector<uint8_t> data(bytes);
  std::memcpy(data.data(), mapped.pData, bytes);
  context->Unmap(staging.Get(), 0);
  return data;
}

// `count` points of the bound geometry through the stream output `out` into `target`.
static void StreamPoints(ID3D11GeometryShader* out, ID3D11Buffer* target, UINT count, UINT first_instance) {
  constexpr UINT START = 0;
  context->GSSetShader(out, nullptr, 0);
  context->SOSetTargets(1, &target, &START);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  context->DrawInstanced(1, count, 0, first_instance);
  ID3D11Buffer* none = nullptr;
  context->SOSetTargets(1, &none, &START);
  context->GSSetShader(nullptr, nullptr, 0);
}

static std::vector<uint32_t> ReadWords(ID3D11ShaderResourceView* view, UINT count) {
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  const auto bytes = ReadBuffer(resource.Get(), count * 4);
  std::vector<uint32_t> words(count);
  std::memcpy(words.data(), bytes.data(), bytes.size());
  return words;
}

// A 4K texture's texels, `bytes` each, row after row.
static std::vector<uint8_t> ReadTexture(ID3D11Texture2D* texture, UINT bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())), "staging texture");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map texture");
  std::vector<uint8_t> texels(size_t{desc.Width} * desc.Height * bytes);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(&texels[size_t{y} * desc.Width * bytes], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{desc.Width} * bytes);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// --------------------------------------------------------------------------------------------------------------- the worlds

struct Object {
  int number = 0;
  Rows rows = {};
};
struct Frame {
  float step = FRAME;
  std::vector<Object> objects;
};
using World = std::vector<Frame>;

// At (x, y, z), turned round y.
static Rows At(double x, double y, double z, double turn = 0.0) {
  const auto c = static_cast<float>(std::cos(turn));
  const auto s = static_cast<float>(std::sin(turn));
  return {c, 0.f, s, static_cast<float>(x), 0.f, 1.f, 0.f, static_cast<float>(y), -s, 0.f, c, static_cast<float>(z)};
}

// Objects at `place(time, frame)` over the frames; `beside`: 60 standing ones of the same mesh a metre apart.
static World Movers(const std::function<std::vector<Rows>(double, int)>& place, int frames, bool beside = true, std::vector<float> steps = {}) {
  World world;
  double time = 0.0;
  for (int frame = 0; frame < frames; ++frame) {
    Frame made = {.step = (steps.empty() ? FRAME : steps[static_cast<size_t>(frame)])};
    time += made.step;
    if (beside) {
      for (int index = 0; index < 60; ++index) made.objects.push_back({.number = 1000000 + index, .rows = At(index - 30.0, 0.0, 3.0)});
    }
    int number = 0;
    for (const Rows& rows : place(time, frame)) made.objects.push_back({.number = number++, .rows = rows});
    world.push_back(std::move(made));
  }
  return world;
}

// What a run of a world showed.
struct Result {
  size_t draws = 0;         // objects x frames, but the first frame
  size_t moving = 0;        // of them moving ones (with a last frame)
  size_t moving_known = 0;  // known and right
  size_t wrong = 0;         // known and not its own motion
  size_t unknown_value = 0; // not known, but its value not the camera's
  size_t none = 0;          // not drawn with its motion
  size_t own = 0;           // known, with a motion of its own (not standing)
  float largest = 0.f;      // the largest error of a known one, px
  size_t over_hundredth = 0;
  float further = 0.f;      // the largest error of a known one's change of the view depth (MOTION1.z), m
  size_t flagged = 0;       // draws' flags that say "moved" while nothing moved
  size_t lost = 0;          // objects whose record went to another
  std::vector<char> matches;  // with `standing`, by frame, motion_rigid.cs: 'F' all found, 'N' one not, '-' no records or no table of last frame's
  size_t meshes_moving = 0; // meshes MovingMesh answers for
  size_t off_screen = 0;    // with `screen_only`: drawn off the screen now or last frame (their error in none of the above)
  double off_screen_k = 0.0; // of them, the largest error / (2^-24 x |screen position|), every word
  // By object: '-' not drawn, '?' not known, 'K' known, 'S' it stands (depth 0: no motion of its own), 'X' known or standing, and wrong.
  std::map<int, std::vector<char>> words;
};

// The world drawn through the add-on: one draw of all its objects a frame. The truth: each object's own rows of the last
// frame (an object without a last frame stands where it is). `tolerance`: px. `nearest`: only objects on the screen and at
// least this far from the eye, now and last frame, from the fourth frame on (0: all). `screen_only` (T-RIG, ruling V30): the
// error barred only on the screen now and last frame (the others in `off_screen`); every draw's word counted.
// `local`: the vertex, off the object's middle, so its turn shows.
static Result Run(Host* host, const Row& row, const World& world, float tolerance, const std::function<Matrix(int)>& camera, bool standing = false,
                  double nearest = 0.0, bool screen_only = false, const std::array<float, 4>& local = {0.3f, 0.2f, 0.1f, 1.f}) {
  Start(host, row);
  std::vector<float> vertex(size_t{host->vertex_stride} / 4 * 3, 0.f);
  for (size_t index = 0; index < 3; ++index) std::ranges::copy(local, vertex.begin() + static_cast<std::ptrdiff_t>(index * host->vertex_stride / 4));
  const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
  size_t most = 1;
  for (const Frame& frame : world) most = std::max(most, frame.objects.size());
  const auto instances = MakeBuffer(static_cast<UINT>(most * sizeof(Rows)), D3D11_BIND_VERTEX_BUFFER, nullptr, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
  const auto motions = MakeBuffer(static_cast<UINT>(most * 32), D3D11_BIND_STREAM_OUTPUT);
  Result result;
  std::map<int, Rows> last;
  for (size_t index = 0; index < world.size(); ++index) {
    const Frame& frame = world[index];
    BeginFrame(camera(static_cast<int>(index)), frame.step);
    const auto count = static_cast<UINT>(frame.objects.size());
    std::map<int, Rows> now;
    for (const Object& object : frame.objects) now[object.number] = object.rows;
    bool drawn = false;
    if (count != 0) {
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Require(SUCCEEDED(context->Map(instances.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)), "instances");
      for (UINT object = 0; object < count; ++object) std::memcpy(static_cast<Rows*>(mapped.pData) + object, &frame.objects[object].rows, sizeof(Rows));
      context->Unmap(instances.Get(), 0);
      BindGame(*host, vertices.Get(), instances.Get(), depth_less.Get());
      Command command = MakeCommand(*host, 3, count, 0);
      bool draw_again = false;
      drawn = om::internal::DrawObjectMotion(command, &draw_again);
      if (drawn) {
        StreamPoints(host->motions_out.Get(), motions.Get(), count, 0);
      } else if (draw_again) {
        om::internal::RestoreBindings(context.Get());
        om::internal::DrawObjectMotion(command, nullptr);
      }
    }
    EndFrame();
    std::vector<float> read(size_t{count} * 8);
    if (drawn) {
      const auto bytes = ReadBuffer(motions.Get(), count * 32);
      std::memcpy(read.data(), bytes.data(), bytes.size());
    }
    for (UINT object = 0; index != 0 && object < count; ++object) {
      const auto& [number, rows] = frame.objects[object];
      const auto own = last.find(number);
      const Rows& past = (own != last.end() ? own->second : rows);
      const bool moves = past != rows;
      const auto pixels = [&](const Rows& placed, const Matrix& view) {
        std::array<double, 3> world_place = {};
        for (size_t axis = 0; axis < 3; ++axis) {
          for (size_t at = 0; at < 4; ++at) world_place[axis] += static_cast<double>(placed[(axis * 4) + at]) * local[at];
        }
        const auto clip = [&](size_t of) { return (view[of * 4] * world_place[0]) + (view[(of * 4) + 1] * world_place[1]) + (view[(of * 4) + 2] * world_place[2]) + view[(of * 4) + 3]; };
        return std::array<double, 3>{clip(0) / clip(3) * 0.5 * WIDTH, clip(1) / clip(3) * -0.5 * HEIGHT, clip(3)};
      };
      const auto seen = [&](const std::array<double, 3>& at) { return at[2] >= nearest && std::abs(at[0]) <= 0.5 * WIDTH && std::abs(at[1]) <= 0.5 * HEIGHT; };
      const auto here = pixels(rows, camera_now);
      const bool on_screen = seen(here) && seen(pixels(past, camera_before));
      if (nearest != 0.0 && (index < 3 || !on_screen)) continue;
      ++result.draws;
      result.moving += (moves ? 1u : 0u);
      char word = '-';
      if (drawn) {
        const float* motion = &read[size_t{object} * 8];
        const bool stands = motion[2] == 0.f;
        const bool known = motion[2] >= 0.f;
        const auto there = pixels((known ? past : rows), camera_before);
        // A standing one takes the camera's motion where it is.
        const auto camera_there = pixels(rows, camera_before);
        const float off = (stands ? static_cast<float>(std::max(std::abs(camera_there[0] - there[0]), std::abs(camera_there[1] - there[1])))
                                  : static_cast<float>(std::max(std::abs((motion[4] / motion[7]) - (motion[0] / motion[3]) - (there[0] - here[0])),
                                                                std::abs((motion[5] / motion[7]) - (motion[1] / motion[3]) - (there[1] - here[1])))));
        // With `screen_only`, off the screen no pixel reads the motion, and float32's floor there, k x 2^-24 x |screen position|
        // (the sum and the pixel's two divides: k <= 4.7, WARP and GPU), passes 1e-3 px beyond ~1.9 half-widths: its error is
        // not barred, its k printed (every word: known, standing or not known); its word counts as on the screen, and a known
        // one as right (the known share's count, ruling V30).
        const bool barred = !screen_only || on_screen;
        if (!barred) {
          ++result.off_screen;
          result.off_screen_k = std::max(result.off_screen_k, off / (0x1p-24 * std::max({std::abs(here[0]), std::abs(here[1]), std::abs(there[0]), std::abs(there[1]), 1.0})));
        }
        const bool right = !barred || off <= tolerance;
        if (known) {
          if (barred) {
            result.largest = std::max(result.largest, off);
            result.over_hundredth += (off > 1e-2f ? 1u : 0u);
            if (!stands) result.further = std::max(result.further, static_cast<float>(std::abs(motion[6] - (there[2] - here[2]))));
          }
          result.wrong += (right ? 0u : 1u);
          result.own += (stands ? 0u : 1u);
          result.moving_known += (moves && right ? 1u : 0u);
          word = (!right ? 'X' : (stands ? 'S' : 'K'));
        } else {
          result.unknown_value += (right ? 0u : 1u);
          word = '?';
        }
      } else {
        ++result.none;
      }
      if (number < 1000000 && result.words.size() <= 256) result.words[number].push_back(word);
    }
    // The flags as motion_past.cs / motion_rigid.cs left them, and the records another object's claim took.
    const auto& objects = om::internal::state.objects;
    if (objects.past.compute && count != 0) {
      const auto flags = ReadWords(objects.past.flags.srv.Get(), objects.past.flags.count);
      result.lost += flags[objects.past.draw_capacity];
      if (standing) result.flagged += (flags[0] & 1u);
    } else if (standing && objects.rigid_record_count != 0 && objects.previous_placements) {
      ComPtr<ID3D11Resource> flags;
      objects.rigid_flags_uav->GetResource(flags.GetAddressOf());
      result.matches.push_back((ReadBuffer(flags.Get(), 4)[0] & 4u) != 0 ? 'N' : 'F');
    } else if (standing) {
      result.matches.push_back('-');
    }
    last = std::move(now);
  }
  // The meshes seen moving (MovingMesh: the flags read back).
  for (const auto& [mesh, state] : om::internal::state.objects.rigid_meshes) result.meshes_moving += (state.moving_until != 0 ? 1u : 0u);
  if (standing) result.flagged += result.meshes_moving;
  return result;
}

static int failures = 0;
static std::string control_header;  // the planted fault of this run (run.ps1's $Controls), empty: none
static std::string only_scene;      // of TestSoldierNumbers: the one that run.ps1 names for the fault (it must fail there), empty: all
static void Report(bool good, const std::string& name, const Result& result) {
  std::printf("%s %s: %zu draws, %zu moving, %.2f %% of them known, %zu wrong (largest %.2e px), %zu not-known values off, %zu without motion, %zu flagged, %zu lost\n",
              (good ? "PASS" : "FAIL"), name.c_str(), result.draws, result.moving,
              (result.moving != 0 ? 100.0 * static_cast<double>(result.moving_known) / static_cast<double>(result.moving) : 100.0), result.wrong,
              result.largest, result.unknown_value, result.none, result.flagged, result.lost);
  if (result.off_screen != 0) {
    std::printf("     off the screen now or last frame: %zu draws, their error not barred; largest k = %.1f (error / (2^-24 x |screen position|), every word; measured <= 4.7)\n",
                result.off_screen, result.off_screen_k);
  }
  failures += (good ? 0 : 1);
}
static void Check(bool good, const std::string& name, const std::string& what = "") {
  std::printf("%s %s%s%s\n", (good ? "PASS" : "FAIL"), name.c_str(), (what.empty() ? "" : ": "), what.c_str());
  std::fflush(stdout);  // before a later row can end the process
  failures += (good ? 0 : 1);
}

#include "./sea.hpp"

// A slowly moving camera 20 m before the objects.
static Matrix NearCamera(int frame) { return Camera(0.02f * static_cast<float>(frame), 1.5f, -20.f); }

// T-RIG's run: 1e-3 px, the draws on the screen now and last frame (ruling V30).
static Result RunRig(Host* host, const World& world) { return Run(host, RIGID_SM3, world, 1e-3f, NearCamera, false, 0.0, true); }

static bool IsKnown(char word) { return word == 'K' || word == 'S'; }

// The first frame (of the object's words: the world's second frame on) from which object `number` is known for good.
static int KnownFrom(const Result& result, int number) {
  const auto& words = result.words.at(number);
  int from = static_cast<int>(words.size());
  while (from > 0 && IsKnown(words[static_cast<size_t>(from) - 1])) --from;
  return from + 1;
}

// ------------------------------------------------------------------------------------------------------------------ T-RIG

struct Case {
  std::string name;
  World world;
  double known = 0.0;  // the least share of the moving draws
  // `number` known from frame `from` on.
  int number = -1;
  int from = 0;
  bool beside = true;
};

static std::vector<Case> RigCases() {
  std::vector<Case> cases;
  // Starts on frame 16 (time 17 / 30 s: the step of frame 16 is the first).
  for (const auto& [speed, from] : std::to_array<std::pair<double, int>>({{0.5, 16}, {2.0, 16}, {2.3, 16}, {4.0, 18}, {12.0, 18}})) {
    cases.push_back({.name = std::format("a start at {} m/s", speed),
                     .world = Movers([speed](double, int frame) { return std::vector{At(speed * std::max(frame - 15, 0) * FRAME, 1.0, 0.0)}; }, 50),
                     .known = (from == 16 ? 1.0 : 32.0 / 34.0), .number = 0, .from = from});
    cases.push_back({.name = std::format("a stop from {} m/s", speed),
                     .world = Movers([speed](double, int frame) { return std::vector{At((speed * std::min(frame, 30) * FRAME) - 5.0, 1.0, 0.0)}; }, 45),
                     .known = 0.0, .number = 0, .from = 3});
  }
  for (const double speed : {2.0, 12.0}) {
    cases.push_back({.name = std::format("two that cross at {} m/s", speed),
                     .world = Movers([speed](double time, int) { return std::vector{At(speed * (time - 1.5), 1.0, 0.0), At(-speed * (time - 1.5), 1.0, 0.02)}; }, 90),
                     .known = 0.95});
  }
  cases.push_back({.name = "20 in a row 0.4 m apart, 0 to 12 m/s in 1.5 s, then on",
                   .world = Movers([](double time, int) {
                     std::vector<Rows> made;
                     for (int index = 0; index < 20; ++index) made.push_back(At((time < 1.5 ? 4 * time * time : 9 + (12 * (time - 1.5))) + (0.4 * index) - 12.0, 1.0, 0.0));
                     return made;
                   }, 90), .known = 0.95});
  cases.push_back({.name = "a ship's 80 equal parts, 6 m/s, rolling",
                   .world = Movers([](double time, int) {
                     std::vector<Rows> made;
                     const double roll = 0.08 * std::sin(1.1 * time);
                     for (int part = 0; part < 80; ++part) {
                       const double y = 0.3 * (part % 4);
                       const double z = 0.7 * (part % 3);
                       made.push_back(At((6 * time) + (0.5 * part) - 35.0, (y * std::cos(roll)) - (z * std::sin(roll)) + (0.4 * std::sin(0.9 * time)), 20 + (y * std::sin(roll)) + (z * std::cos(roll)), roll));
                     }
                     return made;
                   }, 150), .known = 0.95});
  std::mt19937 random(5);
  const auto uniform = [&random](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
  std::vector<std::array<double, 5>> arrows(200);
  for (auto& arrow : arrows) arrow = {uniform(-30, 0), uniform(0, 6), uniform(10, 25), uniform(49, 51), uniform(9, 11)};
  cases.push_back({.name = "200 arrows at 50 m/s",
                   .world = Movers([arrows](double time, int) {
                     std::vector<Rows> made;
                     for (const auto& [x, y, z, speed, rise] : arrows) made.push_back(At(x + (speed * time), y + (rise * time) - (4.9 * time * time), z));
                     return made;
                   }, 60), .known = 0.95});
  std::vector<float> steps(90, FRAME);
  std::fill(steps.begin() + 40, steps.begin() + 55, 0.f);
  const auto along = [](double time, int) { return std::vector{At((12 * time) - 18.0, 1.0, 0.0)}; };
  cases.push_back({.name = "12 m/s, a pause of 15 frames (dt = 0)", .world = Movers(along, 90, true, steps), .known = 0.95, .number = 0, .from = 3});
  steps.assign(90, FRAME);
  steps[40] = 0.5f;
  cases.push_back({.name = "12 m/s, one frame of 0.5 s", .world = Movers(along, 90, true, steps), .known = 0.95, .number = 0, .from = 3});
  for (float& step : steps) step = static_cast<float>(uniform(0.016, 0.05));
  cases.push_back({.name = "12 m/s, frame times of 16 to 50 ms", .world = Movers(along, 90, true, steps), .known = 0.95, .number = 0, .from = 3});
  // Three in a row 0.45 m apart at 0.6 m a frame: in the second frame the last one's nearest old place is the middle one's, the
  // middle one's the first's (false first guesses), and in the third the last one stands where the middle one's leads.
  cases.push_back({.name = "three in a row whose first guess is false",
                   .world = Movers([](double, int frame) {
                     std::vector<Rows> made;
                     for (int row = 0; row < 8; ++row) {
                       for (int index = 0; index < 3; ++index) made.push_back(At((0.6 * frame) + (0.45 * (index - 1)) - 10.0, 1.0, 5.0 * row));
                     }
                     return made;
                   }, 30, false), .known = 0.0});
  // Things that share a place, alone in the scene.
  constexpr double DEGREE = 0.0175;
  constexpr double QUARTER = 0.5 * std::numbers::pi;
  const auto blades = [](double x, double turn) {
    std::vector<Rows> made;
    for (int blade = 0; blade < 4; ++blade) made.push_back(At(x, 2.0, 0.0, (QUARTER * blade) + turn));
    return made;
  };
  cases.push_back({.name = "shared: a part turns on the spot from its first frame", .world = Movers([](double, int frame) { return std::vector{At(5.0, 2.0, 0.0, DEGREE * frame)}; }, 90, false), .known = 0.95, .number = 0, .from = 3});
  cases.push_back({.name = "shared: a part turns after a second", .world = Movers([](double, int frame) { return std::vector{At(5.0, 2.0, 0.0, DEGREE * std::max(frame - 30, 0))}; }, 90, false), .known = 1.0, .number = 0, .from = 2});
  cases.push_back({.name = "shared: four blades on a standing pivot", .world = Movers([blades](double, int frame) { return blades(5.0, DEGREE * frame); }, 90, false), .known = 0.95, .number = 2, .from = 3});
  cases.push_back({.name = "shared: four blades after a second", .world = Movers([blades](double, int frame) { return blades(5.0, DEGREE * std::max(frame - 30, 0)); }, 90, false), .known = 1.0, .number = 2, .from = 2});
  cases.push_back({.name = "shared: four blades carried at 2 m/s", .world = Movers([blades](double time, int frame) { return blades((2 * time) - 3.0, DEGREE * frame); }, 90, false), .known = 0.95, .number = 2, .from = 3});
  return cases;
}

static bool Passes(const Case& test, const Result& result) {
  return result.wrong == 0 && result.unknown_value == 0 && result.none == 0
         && (result.moving == 0 || static_cast<double>(result.moving_known) >= test.known * static_cast<double>(result.moving))
         && (test.number < 0 || KnownFrom(result, test.number) <= test.from);
}

// A stuck arrow and one that lands 0.05 m beside it on frame 12: both ask for the stuck one's record in that frame.
static World Landing() {
  return Movers([](double, int frame) { return std::vector{At(0.0, 1.0, 0.0), At(0.03 - (std::max(12 - frame, 0) * 50.0 * FRAME), 1.04, 0.0)}; }, 24, false);
}

static std::vector<float> TwinSteps() {
  std::vector<float> steps(90, FRAME);
  std::fill(steps.begin() + 40, steps.begin() + 55, 0.f);
  return steps;
}

static void TestRig() {
  Host host = MakeHost(RIGID_SM3, true, true);
  const auto cases = RigCases();
  for (const Case& test : cases) {
    const Result result = RunRig(&host, test.world);
    // Every case moves, so its mesh is one the ray tracing scene hears of.
    Report(Passes(test, result) && result.meshes_moving == 1, "T-RIG " + test.name, result);
    if (test.number >= 0) std::printf("     object %d known from frame %d (bar %d)\n", test.number, KnownFrom(result, test.number), test.from);
  }
  {
    // Twins: a thing drawn twice with equal rows (two passes), moving, a pause of 15 frames, moving on.
    const World world = Movers([](double time, int) { return std::vector{At((12 * time) - 18.0, 1.0, 0.0), At((12 * time) - 18.0, 1.0, 0.0)}; }, 90, true, TwinSteps());
    const Result result = RunRig(&host, world);
    Report(result.wrong == 0 && result.unknown_value == 0 && result.none == 0, "T-RIG twins at 12 m/s with a pause of 15 frames", result);
    for (const int number : {0, 1}) {
      const auto& words = result.words.at(number);
      std::printf("     twin %d: %td frames not known, %td of them after its fourth: %s\n", number, std::ranges::count(words, '?'),
                  std::ranges::count(words | std::views::drop(3), '?'), std::string(words.begin(), words.end()).c_str());
    }
  }
  {
    const World world = Landing();
    const Result result = RunRig(&host, world);
    // The flying one's past is its own until it lands within the reach of its prediction; what the bar asks: each record one
    // object's, the loser counted, and from the next frame both known and right.
    const auto right_after = [&](int number) { return std::ranges::all_of(result.words.at(number) | std::views::drop(13), IsKnown); };
    Report(result.wrong <= 1 && result.unknown_value == 0 && right_after(0) && right_after(1), "T-RIG an arrow lands within 0.08 m of a stuck one", result);
  }
  const auto control = [&](const std::string& name, const std::vector<Change>& changes, const std::vector<std::string>& names) {
    Host changed = MakeHost(RIGID_SM3, true, true, changes);
    for (const Case& test : cases) {
      if (std::ranges::none_of(names, [&](const std::string& of) { return test.name.find(of) != std::string::npos; })) continue;
      const Result result = RunRig(&changed, test.world);
      Report(!Passes(test, result), "CONTROL T-RIG " + name + " (" + test.name + ") must fail", result);
    }
  };
  control("velocity per frame", {{"/ motion_time_step", "/ 1.f"}, {"* motion_time_step", "* 1.f"}, {"* time", "* 1.f"}}, {"one frame of 0.5 s"});
  control("a guess let through", {{"KeepRecord(id.x, rows, mesh, slot, 0u, 0.f);", "KeepRecord(id.x, rows, mesh, slot, MOTION_TRUSTED, guesses[0].xyz);"}}, {"200 arrows"});
  {
    Host changed = MakeHost(RIGID_SM3, true, true, {{"KeepRecord(id.x, rows, mesh, slot, 0u, 0.f);", "KeepRecord(id.x, rows, mesh, slot, MOTION_TRUSTED, guesses[0].xyz);"}});
    const auto guessed = std::ranges::find(cases, "three in a row whose first guess is false", &Case::name);
    const Result result = RunRig(&changed, guessed->world);
    Report(result.wrong != 0, "CONTROL T-RIG a guess let through (three in a row whose first guess is false) must be wrong", result);
  }
  control("no tie, a claim's winner not settled",
          {{"static const float MOTION_TIE = 0.001f;", "static const float MOTION_TIE = 0.f;"},
           {"KeepRecord(id.x, rows, mesh, slot, MOTION_TRUSTED, (place - MotionPlace(past_rows)) / motion_time_step);",
            "KeepRecord(id.x, rows, mesh, slot, any(place != MotionPlace(past_rows)) ? MOTION_TRUSTED : 0u, (place - MotionPlace(past_rows)) / motion_time_step);"}},
          {"shared: a part turns on the spot from its first frame", "shared: four blades on a standing pivot", "shared: four blades carried"});
  Host today = MakeHost(RIGID_SM3, false, true);
  for (const Case& test : cases) {
    if (test.name.find("a start at 0.5") == std::string::npos && test.name.find("200 arrows") == std::string::npos) continue;
    const Result result = RunRig(&today, test.world);
    Report(!Passes(test, result), "CONTROL T-RIG the 32-frame gate (" + test.name + ") must fail", result);
  }
}

// ------------------------------------------------------------------------------------------------- T-RIG, one record twice

// Two objects of one mesh ask for one record: a stuck arrow that starts to slide 0.05 m as another lands where it stood.
static void TestTwice() {
  const World world = Movers([](double, int frame) {
    const bool landed = frame >= 12;
    std::vector<Rows> made = {At(landed ? 0.05 : 0.0, 1.0, 0.0)};
    if (landed) made.push_back(At(0.02, 1.0, 0.0, 0.3));
    return made;
  }, 24, false);
  const auto good = [&](const Result& result) {
    const auto& stuck = result.words.at(0);
    const auto& other = result.words.at(1);
    return result.lost == 1 && result.wrong <= 1 && result.unknown_value == 0
           && std::ranges::all_of(stuck | std::views::drop(12), IsKnown) && std::ranges::all_of(other | std::views::drop(1), IsKnown);
  };
  Host host = MakeHost(RIGID_SM3, true, true);
  const Result result = RunRig(&host, world);
  Report(good(result), "T-RIG one record asked for twice: one gets it, the other is counted, both right a frame later", result);
  Host changed = MakeHost(RIGID_SM3, true, true, {{"motion_claims[pick - 1u] == claim", "true"}});
  const Result without = RunRig(&changed, world);
  Report(!good(without), "CONTROL T-RIG the claim of step 1 left out must fail", without);
}

// ----------------------------------------------------------------------------------------------------------------- T-RIG0

static void TestStanding() {
  // Objects in view while `low - step x frame <= x < low + width - step x frame`, 120 frames of pan and 120 still.
  struct Standing {
    std::string name;
    std::vector<Rows> objects;
    float scale = 1.f;
    bool control = false;
    bool crowded = false;  // more of them in reach of a cell than it has slots (motion.hlsli PLACEMENT_SLOTS)
  };
  std::vector<Standing> tests;
  const auto place = [](double x, double y, double z, float scale) { return At(x * scale, y * scale, z * scale); };
  for (const double spacing : {0.2, 0.3, 0.45, 0.8, 1.0, 1.5, 2.0, 2.4}) {
    Standing test = {.name = std::format("a row {} m apart", spacing), .control = true, .crowded = spacing < 0.25};
    for (double x = -100.0; x < 100.0; x += spacing) test.objects.push_back(place(x, 0.0, 5.2, 1.f));
    tests.push_back(std::move(test));
  }
  for (const auto& [spacing, layers, rise] : std::to_array<std::tuple<double, int, double>>({{1.0, 3, 0.4}, {0.5, 4, 0.2}, {0.2, 3, 0.2}})) {
    Standing test = {.name = std::format("3 rows {} m apart, {} high by {} m", spacing, layers, rise)};
    for (double x = -100.0; x < 100.0; x += spacing) {
      for (int row = 0; row < 3; ++row) {
        for (int layer = 0; layer < layers; ++layer) test.objects.push_back(place(x, layer * rise, 5.2 + (row * spacing), 1.f));
      }
    }
    tests.push_back(std::move(test));
  }
  std::mt19937 random(1);
  for (const double density : {0.5, 4.0}) {
    Standing test = {.name = std::format("a random field, {} a m2", density)};
    for (int index = 0; index < static_cast<int>(200 * 20 * density); ++index) {
      test.objects.push_back(place(std::uniform_real_distribution<double>(-100, 100)(random), 0.0, std::uniform_real_distribution<double>(0, 20)(random), 1.f));
    }
    tests.push_back(std::move(test));
  }
  for (const float scale : {0.04f, 0.1f}) {
    for (const double spacing : {0.3, 1.0, 2.0}) {
      Standing test = {.name = std::format("a row {} m apart on a campaign map of {} units a metre", spacing, scale), .scale = scale, .control = true};
      for (double x = -100.0; x < 100.0; x += spacing) test.objects.push_back(place(x, 0.0, 5.2, test.scale));
      tests.push_back(std::move(test));
    }
  }
  Host host = MakeHost(RIGID_SM3, true, true);
  Host searches = MakeHost(RIGID_SM3, false, true);
  Host taking = MakeHost(RIGID_SM3, false, true, {{"if (still_there) continue;", ""}});
  for (const Standing& test : tests) {
    if (!control_header.empty() && test.name != "a row 1 m apart") continue;
    // 60 m wide, from x = 30 down to -30 at 0.5 m a frame.
    const auto centre = [&](int frame) { return 30.0 - (0.5 * std::min(frame, 120)); };
    World world;
    for (int frame = 0; frame < 240; ++frame) {
      Frame made;
      for (size_t index = 0; index < test.objects.size(); ++index) {
        const double x = test.objects[index][3] / test.scale;
        if (x >= centre(frame) - 30.0 && x < centre(frame) + 30.0) made.objects.push_back({.number = static_cast<int>(index), .rows = test.objects[index]});
      }
      world.push_back(std::move(made));
    }
    const auto camera = [&](int frame) { return Camera(static_cast<float>(centre(frame)) * test.scale, 1.5f * test.scale, -25.f * test.scale); };
    twattila::frame_history::campaign_frames.store(test.scale != 1.f ? 1000000 : 0);
    twattila::frame_history::campaign_metre.store(test.scale);
    const auto good = [](const Result& result) {
      return result.flagged == 0 && result.none == 0 && result.own == 0 && result.largest <= 0.1f && static_cast<double>(result.over_hundredth) <= 0.001 * static_cast<double>(result.draws)
             && result.unknown_value == 0;
    };
    if (control_header.empty()) {
      // (Not known: the camera's motion all the same, held to the same 1e-2 px.)
      const Result result = Run(&host, RIGID_SM3, world, 1e-2f, camera, true);
      Report(good(result), "T-RIG0 " + test.name, result);
    }
    if (test.control) {
      // The two searches record a mesh every RIGID_SAMPLE_PERIOD frames by the frame number (object_motion.hpp), which runs on
      // from the tests before. Where the pan repeats in a whole number of frames (2 m at 0.5 m a frame: 4), every record can
      // land where both searches happen to pair right (ruling V32's longer T-WORD moved 2 m there): the next frame phases are
      // tried until one fails (+0 to +7, each printed). Ours records every frame (by place), so T-RIG0's own row has no phase.
      const auto fails = [](const Result& result) { return result.flagged != 0 || result.wrong != 0; };
      for (int phase = 0; phase < 4 && control_header.empty(); ++phase) {
        const Result held = Run(&searches, RIGID_SM3, world, 1e-2f, camera, true);
        const std::string name = std::format("T-RIG0 the two searches, {}, frame phase +{}", test.name, phase);
        if (test.crowded) {
          std::printf("     %s (no bar, a cell too full): %zu flagged, %zu wrong\n", name.c_str(), held.flagged, held.wrong);
        } else {
          Report(!fails(held), name, held);
        }
        ++frame_number;
      }
      Host* wrong = (control_header.empty() ? &taking : &searches);
      int phase = 0;
      Result before = Run(wrong, RIGID_SM3, world, 1e-2f, camera, true);
      while (!fails(before) && phase < 7) {
        std::printf("     what stands taken (%s) at frame phase +%d: %zu flagged, %zu wrong; the next phase\n", test.name.c_str(), phase,
                    before.flagged, before.wrong);
        ++phase;
        ++frame_number;
        before = Run(wrong, RIGID_SM3, world, 1e-2f, camera, true);
      }
      Report(fails(before), std::format("CONTROL T-RIG0 {} ({}, frame phase +{}) must fail", (control_header.empty() ? "what stands taken" : control_header), test.name, phase), before);
    }
    twattila::frame_history::campaign_frames.store(0);
  }
  if (!control_header.empty()) return;
  World pairs;
  for (int frame = 0; frame < 80; ++frame) {
    Frame made = {.objects = {{.number = 80, .rows = At(-4.0 + (0.1 * frame), 0.0, 9.0)}}};
    for (int index = 0; index < 40; ++index) {
      const Rows rows = At((2.0 * index) - 39.0, 0.0, 5.2, 0.1 + (0.07 * index));
      Rows turned = rows;
      for (const size_t number : {0, 2, 4, 6, 8, 10}) turned[number] = -turned[number];  // round y
      made.objects.push_back({.number = 2 * index, .rows = rows});
      made.objects.push_back({.number = (2 * index) + 1, .rows = turned});
    }
    pairs.push_back(std::move(made));
  }
  World starter;
  for (int frame = 0; frame < 120; ++frame) {
    Frame made;
    for (int index = 0; index < 60; ++index) made.objects.push_back({.number = index, .rows = At(index - 30.0, 0.0, 5.2 + (index == 30 ? 0.1 * std::max(frame - 39, 0) : 0.0))});
    starter.push_back(std::move(made));
  }
  const auto camera = [](int) { return Camera(0.f, 1.5f, -25.f); };
  Host signs = MakeHost(RIGID_SM3, false, true, {{" ^ (asuint(rows[row]) >> 16u)", ""}});
  Host standing = MakeHost(RIGID_SM3, false, true, {{"if (motion_keys[now] == standing_key) still_there = true;", "still_there = true;"}});
  for (const auto& [host_asked, control] : std::to_array<std::pair<Host*, std::string>>({{&searches, ""}, {&signs, "the signs left in the key's top bits"}})) {
    const Result result = Run(host_asked, RIGID_SM3, pairs, 1e-2f, camera, true);
    const bool good = std::ranges::all_of(result.matches | std::views::drop(result.matches.size() - 20), [](char match) { return match == 'F'; });
    std::printf("     %s\n", std::string(result.matches.begin(), result.matches.end()).c_str());
    Report(good == control.empty(), (control.empty() ? "T-RIG0 the two searches, two at one place, half a turn apart" : "CONTROL T-RIG0 " + control + " must fail"), result);
  }
  for (const auto& [host_asked, control] : std::to_array<std::pair<Host*, std::string>>({{&searches, ""}, {&standing, "every record without a velocity a standing one's"}})) {
    const Result result = Run(host_asked, RIGID_SM3, starter, 1e-2f, camera);
    const auto& words = result.words.at(30);
    // The first frame it is drawn again in; a neighbour's record there would be 60 px off.
    const auto first = std::ranges::find_if(words, [](char word) { return word != '-'; });
    const size_t late = (first != words.end() && *first == 'X') ? 1 : 0;
    const bool good = result.wrong == late && result.largest <= 0.28f && result.unknown_value == 0
                      && std::ranges::all_of(words | std::views::drop(words.size() - 20), [](char word) { return word == 'K'; });
    Report(good == control.empty(), (control.empty() ? "T-RIG0 the two searches, one of a row starts to move" : "CONTROL T-RIG0 " + control + " must fail"), result);
    std::printf("     %s\n", std::string(words.begin(), words.end()).c_str());
  }
}

// ---------------------------------------------------------------------------------------------------------------- T-SCALE

static void TestScale() {
  const auto row = [](bool past, float scale, const std::vector<Change>& changes, const std::string& control) {
    World world;
    for (int frame = 0; frame < 80; ++frame) {
      world.push_back({.objects = {{.number = 0, .rows = At((-79.0 + (2.0 * frame)) * scale, 0.0, 0.0)}}});
    }
    twattila::frame_history::campaign_frames.store(1000000);
    twattila::frame_history::campaign_metre.store(scale);
    Host host = MakeHost(RIGID_SM3, past, true, changes);
    const Result result = Run(&host, RIGID_SM3, world, 1e-2f, [&](int) { return Camera(0.f, 1.5f * scale, -100.f * scale); });
    twattila::frame_history::campaign_frames.store(0);
    const auto& words = result.words.at(0);
    const bool good = std::ranges::all_of(words | std::views::drop(words.size() - 20), [](char word) { return word == 'K'; });
    Report(good == control.empty(), std::format("{}T-SCALE 2 m a frame at {} units a metre, {}{}", (control.empty() ? "" : "CONTROL "), scale,
                                                (past ? "by place" : "today's searches"), (control.empty() ? "" : ", " + control + ", must fail")), result);
    std::printf("     %s\n", std::string(words.begin(), words.end()).c_str());
  };
  if (!control_header.empty()) {
    row(control_header == "scale_yes_past", 0.1f, {}, control_header);
    return;
  }
  for (const bool past : {true, false}) {
    for (const float scale : {0.04f, 0.1f}) row(past, scale, {}, "");
    row(past, 0.1f, {{"asfloat(campaign)", "0.05f"}}, "a twentieth");
  }
}

// ------------------------------------------------------------------------------------------------------------------ T-FAR

static void TestFar() {
  constexpr double NEAREST = 3.0;
  constexpr std::array<double, 3> BATTLE = {-812.8 / 921.5, 92.4 / 921.5, 424.2 / 921.5};
  constexpr int FRAMES = 43;
  const auto run = [&](Host* host, double metres, bool camera_moves, bool objects_move, float tolerance) {
    const auto eye_at = [&](int frame) {
      Eye eye = {.at = {BATTLE[0] * metres, BATTLE[1] * metres, BATTLE[2] * metres}, .yaw = 0.7, .pitch = -0.2};
      if (camera_moves) {
        // 4.5 m/s aside and 2.4 m/s ahead, turning 9 degrees a second.
        const auto axes = eye.Axes();
        for (size_t axis = 0; axis < 3; ++axis) eye.at[axis] += frame * ((0.15 * axes[0][axis]) + (0.08 * axes[2][axis]));
        eye.yaw += 0.005 * frame;
      }
      return eye;
    };
    std::mt19937 random(7);
    const auto uniform = [&random](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
    struct Mover {
      std::array<double, 3> at = {};
      std::array<double, 3> step = {};
      double turn = 0.0;
    };
    std::vector<Mover> movers(400);
    const Eye eye = eye_at(0);
    const auto axes = eye.Axes();
    for (Mover& mover : movers) {
      const double depth = uniform(NEAREST, 30.0);
      const double x = uniform(-0.9, 0.9) * depth;
      const double y = uniform(-0.9, 0.9) * depth * 9.0 / 16.0;
      const double speed = (objects_move ? uniform(0.5, 6.0) : 0.0);
      const double heading = uniform(0.0, 2.0 * std::numbers::pi);
      for (size_t axis = 0; axis < 3; ++axis) mover.at[axis] = eye.at[axis] + (x * axes[0][axis]) + (y * axes[1][axis]) + (depth * axes[2][axis]);
      mover.step = {speed * std::cos(heading) * FRAME, 0.1 * speed * std::sin(3.0 * heading) * FRAME, speed * std::sin(heading) * FRAME};
      mover.turn = uniform(0.0, 2.0 * std::numbers::pi);
    }
    World world;
    for (int frame = 0; frame < FRAMES; ++frame) {
      Frame made;
      for (size_t index = 0; index < movers.size(); ++index) {
        const auto& [at, step, turn] = movers[index];
        made.objects.push_back({.number = static_cast<int>(index), .rows = At(at[0] + (frame * step[0]), at[1] + (frame * step[1]), at[2] + (frame * step[2]), turn)});
      }
      world.push_back(std::move(made));
    }
    camera_jitters = true;
    const Result result = Run(host, RIGID_SM3, world, tolerance, [&](int frame) { return Camera(eye_at(frame)); }, !objects_move, NEAREST);
    camera_jitters = false;
    return result;
  };
  // How much further from the camera each was, NRD's 2.5D motion [NV: NRD README.md:442]: within a millimetre.
  constexpr float FURTHER_BAR = 1e-3f;
  const auto good = [](const Result& result) {
    return result.draws > 5000 && result.further <= FURTHER_BAR && result.wrong == 0 && result.unknown_value == 0 && result.none == 0 && result.flagged == 0
           && (result.moving != 0 || result.own == 0) && static_cast<double>(result.over_hundredth) <= 0.001 * static_cast<double>(result.draws)
           && static_cast<double>(result.moving_known) >= 0.95 * static_cast<double>(result.moving);
  };
  // T-RIG's bar for what moves (ruling V23), T-RIG0's for what stands and for the controls of the sums.
  constexpr float RIG_BAR = 1e-3f;
  constexpr float RIG0_BAR = 0.1f;
  const auto report = [](bool passed, const std::string& name, const Result& result, float bar) {
    Report(passed, name, result);
    std::printf("     %.2f %% of them above 1e-2 px (bar 0.1 %%), the largest %.2e px (bar %.0e); the view depth's change within %.2e m (bar %.0e)\n",
                100.0 * static_cast<double>(result.over_hundredth) / static_cast<double>(std::max(result.draws, size_t{1})), result.largest, bar, result.further, FURTHER_BAR);
  };
  Host host = MakeHost(RIGID_SM3, true, true);
  for (const double metres : {0.0, 300.0, 1000.0}) {
    for (const bool camera_moves : {false, true}) {
      for (const bool objects_move : {false, true}) {
        const float bar = (objects_move ? RIG_BAR : RIG0_BAR);
        const Result result = run(&host, metres, camera_moves, objects_move, bar);
        report(good(result), std::format("T-FAR {} {} m from the origin, a {} camera", (objects_move ? "T-RIG moving objects" : "T-RIG0 standing objects"), metres,
                                         (camera_moves ? "moving" : "still")), result, bar);
      }
    }
  }
  const std::string drawn_return = "  return float4(now.xy * (w / now.w) + moved * w, further, w);";
  // The movers' control: the eye's difference added to the game's `now` in clip space (MotionBefore before 12-20 18:x).
  Host in_clip = MakeHost(RIGID_SM3, true, true, {{drawn_return, "  precise const float4 apart = previous - current;\n  return now + float4(apart.xy * scale, apart.zw);"}});
  for (const bool camera_moves : {false, true}) {
    const Result was = run(&in_clip, 1000.0, camera_moves, true, RIG_BAR);
    report(!good(was), std::format("CONTROL T-FAR the difference added in clip space (moving objects, a {} camera, 1000 m) must fail", (camera_moves ? "moving" : "still")),
           was, RIG_BAR);
  }
  // The third number as it was before R-2381, the stored depth's: everything else is right.
  Host stored_depth = MakeHost(RIGID_SM3, true, true, {{drawn_return, "  return float4(now.xy * (w / now.w) + moved * w, now.z + (previous.z - current.z), w);"}});
  const Result deep = run(&stored_depth, 1000.0, true, true, RIG_BAR);
  report(!good(deep) && deep.wrong == 0, "CONTROL T-FAR the stored depth in place of the view depth's change must fail by that alone", deep, RIG_BAR);
  // The controls of the sums, without the standing objects' "none": their sums are judged.
  camera_eye_left_out = true;
  const Change standing = {"motion_stands = motion_known && MotionStands(past.rows, rows);", "motion_stands = false;"};
  Host absolute = MakeHost(RIGID_SM3, true, true, {standing});
  Host before = MakeHost(RIGID_SM3, true, true, {standing, {drawn_return, "  return float4(previous.xy * scale, previous.zw);"}});
  const auto within = [](const Result& result) { return result.wrong == 0 && static_cast<double>(result.over_hundredth) <= 0.001 * static_cast<double>(result.draws); };
  for (const auto& [camera_moves, objects_move] : std::to_array<std::pair<bool, bool>>({{false, false}, {false, true}, {true, false}, {true, true}})) {
    const std::string name = std::format("{} objects, a {} camera", (objects_move ? "moving" : "standing"), (camera_moves ? "moving" : "still"));
    const Result was = run(&before, 1000.0, camera_moves, objects_move, RIG0_BAR);
    report(!within(was), "CONTROL T-FAR the sums as before 12-20 (" + name + ") must fail", was, RIG0_BAR);
    if (!camera_moves && !objects_move) continue;  // the same two sums: 0
    const Result paired = run(&absolute, 1000.0, camera_moves, objects_move, RIG0_BAR);
    report(!within(paired), "CONTROL T-FAR both sums absolute, without the jitter (" + name + ") must fail", paired, RIG0_BAR);
  }
  camera_eye_left_out = false;
}

// ----------------------------------------------------------------------------------------------------------------- T-SLOW

// Things whose rows change by less than 1e-4 an element a frame (the look-up's tolerance) at 60 frames a second, a still camera: T-RIG's
// bar at the origin and 1 km from it (ruling V26; T-FAR's before). The truth is the rows as they are drawn: where a place's float32 step is
// wider than the frame's, a frame's rows can be last frame's.
static void TestSlow() {
  constexpr float STEP = 1.f / 60.f;
  constexpr float BAR = 1e-3f;
  constexpr double DEGREE = std::numbers::pi / 180.0;
  constexpr std::array<double, 3> BATTLE = {-812.8 / 921.5, 92.4 / 921.5, 424.2 / 921.5};
  struct Slow {
    std::string name;
    std::array<float, 4> local = {};
    double before = 0.0;  // the eye, metres before the thing's place
    std::function<std::array<double, 2>(double)> at;  // x and turn at a time
  };
  const std::vector<Slow> tests = {
      {"a hull that turns 0.3 degrees a second, its bow 15 m from its axis and 10 m from the eye", {0.f, 1.f, -15.f, 1.f}, 25.0,
       [](double time) { return std::array{0.0, 0.3 * DEGREE * time}; }},
      {"a moored hull that swings 2 degrees each way in 6 s, its bow at the same place", {0.f, 1.f, -15.f, 1.f}, 25.0,
       [](double time) { return std::array{0.0, 2.0 * DEGREE * std::sin(2.0 * std::numbers::pi * time / 6.0)}; }},
      {"a thing that slides 5 mm a second, 3 m from the eye", {0.f, 1.f, 0.f, 1.f}, 3.0, [](double time) { return std::array{0.005 * time, 0.0}; }},
  };
  Host host = MakeHost(RIGID_SM3, true, true);
  // As before 12-20: what the look-up takes for equal stands.
  Host tolerant = MakeHost(RIGID_SM3, true, true, {{"all(asuint(past_rows[0]) == asuint(rows[0])) && all(asuint(past_rows[1]) == asuint(rows[1])) && all(asuint(past_rows[2]) == asuint(rows[2]))",
                                                    "MotionSameRows(past_rows, rows)"}});
  for (const double metres : {0.0, 1000.0}) {
    for (const Slow& test : tests) {
      const World world = Movers([&](double time, int) {
        const auto [x, turn] = test.at(time);
        return std::vector{At((BATTLE[0] * metres) + x, BATTLE[1] * metres, BATTLE[2] * metres, turn)};
      }, 400, false, std::vector<float>(400, STEP));
      const Matrix camera = Camera(Eye{.at = {BATTLE[0] * metres, (BATTLE[1] * metres) + 1.5, (BATTLE[2] * metres) - test.before}});
      camera_jitters = metres != 0.0;
      const auto good = [&](const Result& result) {
        return result.wrong == 0 && result.unknown_value == 0 && result.none == 0 && result.meshes_moving == 1
               && static_cast<double>(result.over_hundredth) <= 0.001 * static_cast<double>(result.draws)
               && static_cast<double>(result.moving_known) >= 0.95 * static_cast<double>(result.moving);
      };
      const auto run = [&](Host* of) { return Run(of, RIGID_SM3, world, BAR, [&](int) { return camera; }, false, 0.0, false, test.local); };
      const std::string name = std::format("{}, {} m from the origin", test.name, metres);
      const Result result = run(&host);
      Report(good(result), "T-SLOW " + name, result);
      const Result before = run(&tolerant);
      Report(!good(before), "CONTROL T-SLOW the look-up's tolerance for what stands (" + name + ") must fail", before);
      const auto standing = [](const Result& of) { return std::ranges::count_if(of.words.at(0), [](char word) { return word == 'S' || word == 'X'; }); };
      std::printf("     without a motion of its own on %td frames (the rows the same bits on %zu), with the tolerance on %td\n", standing(result),
                  result.draws - result.moving, standing(before));
      camera_jitters = false;
    }
  }
  // SETTLE's velocity (motion_past.cs) is the place's difference, also where the rows differ by less than the look-up's tolerance. Eight
  // equal things in a row 12 mm apart slide 5 mm a second, then one frame takes 2 s: their records' velocity puts each where it now is.
  // MUTANT: that velocity 0 where the rows are within the tolerance (before 12-20, ruling V26): they look like standing ones there, and
  // each but the front one takes the record of the one ahead of it, 2 mm away (its own is 10 mm away).
  std::vector<float> steps(60, STEP);
  steps[40] = 2.f;
  const World sliders = Movers([](double time, int) {
    std::vector<Rows> made;
    for (int index = 0; index < 8; ++index) made.push_back(At((0.005 * time) + (0.012 * index), 0.0, 0.0));
    return made;
  }, 60, false, steps);
  const Matrix near_camera = Camera(Eye{.at = {0.05, 1.5, -3.0}});
  const auto slide = [&](Host* of) { return Run(of, RIGID_SM3, sliders, BAR, [&](int) { return near_camera; }, false, 0.0, false, {0.f, 1.f, 0.f, 1.f}); };
  const Result slid = slide(&host);
  Report(slid.wrong == 0 && slid.unknown_value == 0 && slid.none == 0 && static_cast<double>(slid.moving_known) >= 0.95 * static_cast<double>(slid.moving),
         "T-SLOW eight equal things 12 mm apart that slide 5 mm a second, one frame of 2 s", slid);
  Host settle = MakeHost(RIGID_SM3, true, true, {{"velocity = (place - MotionPlace(past_rows)) / motion_time_step;",
                                                  "velocity = MotionSameRows(past_rows, rows) ? 0.f : (place - MotionPlace(past_rows)) / motion_time_step;"}});
  const Result mutant = slide(&settle);
  Report(mutant.wrong != 0, "MUTANT T-SLOW SETTLE's velocity 0 where the rows are within the tolerance must give a wrong past", mutant);
}

// ----------------------------------------------------------------------------------------------------------------- T-SIZE

static uint32_t LongestList(const std::vector<uint32_t>& cells, const std::vector<uint32_t>& next) {
  uint32_t longest = 0;
  for (uint32_t entry : cells) {
    uint32_t length = 0;
    for (; entry != 0 && length <= next.size(); entry = next[entry - 1]) ++length;
    longest = std::max(longest, length);
  }
  return longest;
}

static void TestSize() {
  const auto run = [](Host* host, UINT objects, const std::string& name, bool control, bool stacked) {
    Start(host, RIGID_SM3);
    std::vector<float> vertex(size_t{host->vertex_stride} / 4 * 8, 0.f);
    const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
    std::vector<Rows> rows(objects);
    for (UINT index = 0; index < objects; ++index) {
      rows[index] = (stacked ? At((index % 64) - 32.0, (index / 64) % 32, (index / 2048) + 10.0) : At((index % 256) - 128.0, 0.0, (index / 256) + 10.0));
    }
    const auto motions = MakeBuffer(objects * 32, D3D11_BIND_STREAM_OUTPUT);
    UINT known = 0;
    UINT extra_known = 0;
    uint32_t longest = 0;
    uint32_t longest_free = 0;
    uint32_t walks_cut = 0;
    UINT not_tracked = 0;
    const UINT tracked = std::min(objects, om::internal::PAST_RECORDS);
    for (int frame = 0; frame < 5; ++frame) {
      // Room asked for in the first frame, records in the second, all known in the third and fourth; in the fifth every
      // object is 100 m higher, so nobody takes a record.
      BeginFrame(Camera(0.f, 10.f, -20.f), FRAME);
      if (frame == 4) {
        for (Rows& placed : rows) placed[7] += 100.f;
      }
      const auto instances = MakeBuffer(static_cast<UINT>(rows.size() * sizeof(Rows)), D3D11_BIND_VERTEX_BUFFER, rows.data());
      known = (frame == 3 ? 0 : known);
      const auto draw = [&](UINT first, UINT count) {
        BindGame(*host, vertices.Get(), instances.Get(), depth_less.Get());
        Command command = MakeCommand(*host, 3, count, first);
        bool draw_again = false;
        if (!om::internal::DrawObjectMotion(command, &draw_again)) return 0u;
        StreamPoints(host->motions_out.Get(), motions.Get(), count, first);
        const auto bytes = ReadBuffer(motions.Get(), count * 32);
        UINT found = 0;
        for (UINT index = 0; index < count; ++index) {
          float z = 0.f;
          std::memcpy(&z, &bytes[(size_t{index} * 32) + 8], 4);
          found += (z >= 0.f ? 1u : 0u);  // 0: it stands
        }
        return found;
      };
      const UINT found = draw(0, tracked);
      if (frame == 3) known = found;
      if (objects > tracked) {
        const UINT extra = draw(tracked, objects - tracked);
        if (frame == 3) {
          extra_known = extra;
          not_tracked = om::internal::state.objects.past.not_tracked;
        }
      }
      const auto& past = om::internal::state.objects.past;
      if (frame == 3) longest = LongestList(ReadWords(past.cells.srv.Get(), past.cells.count), ReadWords(past.next.srv.Get(), past.next.count));
      EndFrame();
      walks_cut += ReadWords(past.flags.srv.Get(), past.flags.count)[past.draw_capacity + 1];
      if (frame == 4) longest_free = LongestList(ReadWords(past.free_cells.srv.Get(), past.free_cells.count), ReadWords(past.free_next.srv.Get(), past.free_next.count));
    }
    const bool good = known == tracked && longest <= 64 && longest_free <= 128 && extra_known == 0 && not_tracked == objects - tracked && walks_cut == 0;
    Check(control ? (known != tracked && walks_cut != 0) : good, name,
          std::format("{} of {} known, the longest list {} (bar 64), of the untaken {} (bar 128), above the most {} ({} known), {} walks cut short",
                      known, tracked, longest, longest_free, not_tracked, extra_known, walks_cut));
  };
  Host host = MakeHost(RIGID_SM3, true, true);
  run(&host, 65536, "T-SIZE 65,536 objects", false, true);
  run(&host, 131072, "T-SIZE 131,072 objects", false, true);
  run(&host, 131073, "T-SIZE 131,073 objects", false, true);
  run(&host, 65536, "T-SIZE 65,536 objects on the ground", false, false);
  run(&host, 131072, "T-SIZE 131,072 objects on the ground", false, false);
  // As the tables today: what does not fit a cell is left out (2, not their 8: the longest list is 5).
  Host changed = MakeHost(RIGID_SM3, true, true, {{"static const uint MOTION_LIST_STEPS = 1024u;", "static const uint MOTION_LIST_STEPS = 2u;"}});
  run(&changed, 131072, "CONTROL T-SIZE walks cut short must fail and be counted", true, true);
}

// ----------------------------------------------------------------------------------------------------------------- T-RING

static void TestRings(bool control) {
  Host host = MakeHost(RIGID_SM3, true, true);
  Start(&host, RIGID_SM3);
  std::vector<float> vertex(size_t{host.vertex_stride} / 4 * 3, 0.f);
  const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
  constexpr UINT DRAWS = 5000;
  std::vector<Rows> rows(DRAWS);
  for (int frame = 0; frame < 8; ++frame) {
    BeginFrame(NearCamera(frame), FRAME);
    for (UINT index = 0; index < DRAWS; ++index) rows[index] = At((index % 100) - 50.0 + (0.05 * frame), index / 100, 10.0);
    const auto instances = MakeBuffer(static_cast<UINT>(rows.size() * sizeof(Rows)), D3D11_BIND_VERTEX_BUFFER, rows.data());
    BindGame(host, vertices.Get(), instances.Get(), depth_less.Get());
    for (UINT index = 0; index < DRAWS; ++index) {
      Command command = MakeCommand(host, 3, 1, index);
      bool draw_again = false;
      Require(om::internal::DrawObjectMotion(command, &draw_again), "a moving draw");
    }
    EndFrame();
  }
  const auto& objects = om::internal::state.objects;
  const bool good = !objects.motion_rings.empty() && objects.rings_retaken == 0;
  Check(control ? !good : good, control ? "CONTROL T-RING 8 rings must fail" : "T-RING 5,000 moving draws a frame",
        std::format("{} rings, {} taken again within three frames", objects.motion_rings.size(), objects.rings_retaken));
}

// ------------------------------------------------------------------------------------------------------------------ T-BAN

// The host's game shader's clip position of the first vertex at the first instance and the constants bound, by stream output.
static std::array<float, 4> GamePosition(const Host& host, ID3D11Buffer* vertices, ID3D11Buffer* instances) {
  constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 1> POSITION = {{{.SemanticName = "SV_Position", .SemanticIndex = 0, .ComponentCount = 4}}};
  constexpr UINT STRIDE = 16;
  ComPtr<ID3D11GeometryShader> out;
  Require(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(host.game_code.data(), host.game_code.size(), POSITION.data(), 1, &STRIDE, 1,
                                                                 D3D11_SO_NO_RASTERIZED_STREAM, nullptr, out.GetAddressOf())), "the game's position");
  const auto buffer = MakeBuffer(16, D3D11_BIND_STREAM_OUTPUT);
  BindGame(host, vertices, instances, depth_less.Get());
  StreamPoints(out.Get(), buffer.Get(), 1, 0);
  const auto bytes = ReadBuffer(buffer.Get(), 16);
  std::array<float, 4> clip = {};
  std::memcpy(clip.data(), bytes.data(), 16);
  return clip;
}

static void TestBanner() {
  const auto run = [](Host* host, const std::string& name, bool control) {
    Start(host, BANNER);
    std::vector<float> vertex(size_t{host->vertex_stride} / 4 * 3);
    for (size_t index = 0; index < vertex.size(); ++index) vertex[index] = 0.3f + (0.1f * static_cast<float>(index % 4));
    const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
    const Rows rows = At(1.0, 2.0, 3.0, 0.4);
    const auto instances = MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER, &rows);
    const auto motions = MakeBuffer(32, D3D11_BIND_STREAM_OUTPUT);
    float largest = 0.f;
    float sway = 0.f;
    bool known = true;
    std::array<float, 4> last = {};
    for (int frame = 0; frame < 40; ++frame) {
      BeginFrame(Camera(0.02f * static_cast<float>(frame), 1.5f, -3.f), 0.1f);
      // This frame's wind under last frame's camera: what the camera's motion alone would say was there.
      UploadCamera(camera_before, time_now);
      const auto camera_alone = GamePosition(*host, vertices.Get(), instances.Get());
      UploadCamera(camera_now, time_now);
      const auto clip = GamePosition(*host, vertices.Get(), instances.Get());
      BindGame(*host, vertices.Get(), instances.Get(), depth_less.Get());
      Command command = MakeCommand(*host, 3, 1, 0);
      bool draw_again = false;
      Require(om::internal::DrawObjectMotion(command, &draw_again), "the banner's draw");
      StreamPoints(host->motions_out.Get(), motions.Get(), 1, 0);
      EndFrame();
      if (frame >= 1) {
        const auto bytes = ReadBuffer(motions.Get(), 32);
        std::array<float, 8> motion = {};
        std::memcpy(motion.data(), bytes.data(), 32);
        known = known && motion[2] >= 0.f;
        for (size_t axis = 0; axis < 2; ++axis) {
          const double scale = (axis == 0 ? 0.5 * WIDTH : -0.5 * HEIGHT);
          const double expected = ((static_cast<double>(last[axis]) / last[3]) - (static_cast<double>(clip[axis]) / clip[3])) * scale;
          largest = std::max(largest, static_cast<float>(std::abs((static_cast<double>(motion[4 + axis]) / motion[7]) - (static_cast<double>(motion[axis]) / motion[3]) - expected)));
        }
        sway = std::max(sway, static_cast<float>(std::abs((static_cast<double>(last[0]) / last[3]) - (static_cast<double>(camera_alone[0]) / camera_alone[3])) * 0.5 * WIDTH));
      }
      last = clip;
    }
    const bool good = known && largest <= 1e-3f && sway > 0.1f;
    Check(control ? !good : good, name, std::format("the largest error {:.2e} px (bar 1e-3), known {}, the sway up to {:.2f} px", largest, known, sway));
  };
  Host host = MakeHost(BANNER, true, true);
  run(&host, "T-BAN a banner at rest", false);
  Host changed = MakeHost(BANNER, true, true, {{"    MotionSetKnown(past.record != 0u);", "    MotionSetKnown(false);"}});
  run(&changed, "CONTROL T-BAN the camera's motion alone must fail", true);
}

// ---------------------------------------------------------------------------------------------------------------- T-GRASS

static void TestGrass() {
  constexpr int FRAMES = 24;
  constexpr int CUT = 12;
  const auto run = [](const Row& row, const std::string& name, const std::vector<Change>& changes) {
    Host host = MakeHost(row, true, true, changes);
    Start(&host, row);
    // shared.h's SI (b13): Grass Height Distance 1, the game's.
    std::array<float, 1024> injected = {};
    injected.fill(1.f);
    const auto injection = MakeBuffer(sizeof(injected), D3D11_BIND_CONSTANT_BUFFER, injected.data());
    context->VSSetConstantBuffers(13, 1, injection.GetAddressOf());
    // One blade's tip, a metre over its root, that bends in the wind (COLOR0's alpha).
    std::vector<float> vertex(size_t{host.vertex_stride} / 4 * 3, 1.f);
    const auto put = [&](const std::string& semantic, std::span<const float, 4> value) {
      for (size_t of = 0; of < 3; ++of) std::ranges::copy(value, vertex.begin() + static_cast<std::ptrdiff_t>(((of * host.vertex_stride) + host.vertex_offsets.at(semantic)) / 4));
    };
    const Rows rows = At(1.0, 0.5, 0.0, 0.4);
    put("POSITION0", std::array{0.1f, 1.f, 0.05f, 1.f});
    for (size_t at = 0; at < 3; ++at) put("TEXCOORD" + std::to_string(at + 1), std::span(rows).subspan(at * 4).first<4>());
    const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
    const auto instances = MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER, &rows);
    const auto motions = MakeBuffer(32, D3D11_BIND_STREAM_OUTPUT);
    // The version for drawing it again: its two clip positions, the draw's hold render pixels.
    constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 2> CLIPS = {{{.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4},
                                                                 {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .ComponentCount = 4}}};
    constexpr UINT STRIDE = 32;
    ComPtr<ID3D11VertexShader> again;
    ComPtr<ID3D11GeometryShader> again_out;
    Require(SUCCEEDED(device->CreateVertexShader(host.motion_code.data(), host.motion_code.size(), nullptr, again.GetAddressOf())), "the grass's second version");
    Require(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(host.motion_code.data(), host.motion_code.size(), CLIPS.data(), static_cast<UINT>(CLIPS.size()), &STRIDE, 1,
                                                                   D3D11_SO_NO_RASTERIZED_STREAM, nullptr, again_out.GetAddressOf())), "its stream output");
    std::array<double, 2> largest = {};  // the draw's, the second version's
    double eye_apart = 0.0;
    bool words_right = true;
    // A frame without the draw, so that the first one with it has a camera before it.
    BeginFrame(Camera(0.f, 1.5f, -20.5f), 1.f / 60.f);
    EndFrame();
    for (int frame = 0; frame < FRAMES; ++frame) {
      BeginFrame(Camera(0.02f * static_cast<float>(frame), 1.5f, -20.f + (0.5f * static_cast<float>(frame))), 1.f / 60.f);
      cut_told = frame == CUT;
      const auto game_position = [&](const Matrix& camera, float time, const Matrix* seen_from = nullptr) {
        UploadCamera(camera, time, seen_from);
        return GamePosition(host, vertices.Get(), instances.Get());
      };
      const auto then = (cut_told ? game_position(camera_before, time_now, &camera_now) : game_position(camera_before, time_before));
      const auto from_now = game_position(camera_before, time_before, &camera_now);
      const auto now = game_position(camera_now, time_now);
      BindGame(host, vertices.Get(), instances.Get(), depth_less.Get());
      Command command = MakeCommand(host, 3, 1, 0);
      bool draw_again = false;
      Require(om::internal::DrawObjectMotion(command, &draw_again), "the grass's draw");
      std::array<std::array<float, 8>, 2> written = {};
      StreamPoints(host.motions_out.Get(), motions.Get(), 1, 0);
      std::memcpy(written[0].data(), ReadBuffer(motions.Get(), 32).data(), 32);
      ComPtr<ID3D11VertexShader> drawn;
      context->VSGetShader(drawn.GetAddressOf(), nullptr, nullptr);
      context->VSSetShader(again.Get(), nullptr, 0);
      StreamPoints(again_out.Get(), motions.Get(), 1, 0);
      std::memcpy(written[1].data(), ReadBuffer(motions.Get(), 32).data(), 32);
      context->VSSetShader(drawn.Get(), nullptr, 0);
      EndFrame();
      for (size_t axis = 0; axis < 2; ++axis) {
        const double scale = (axis == 0 ? 0.5 * WIDTH : -0.5 * HEIGHT);
        const auto place = [&](const std::array<float, 4>& clip) { return static_cast<double>(clip[axis]) / clip[3] * scale; };
        for (size_t version = 0; version < written.size(); ++version) {
          const auto& motion = written[version];
          const double moved = ((static_cast<double>(motion[4 + axis]) / motion[7]) - (static_cast<double>(motion[axis]) / motion[3])) * (version == 0 ? 1.0 : scale);
          const double error = std::abs(moved - (place(then) - place(now)));
          largest[version] = std::max(largest[version], std::isfinite(error) ? error : 1e9);
          words_right = words_right && (cut_told ? motion[2] < 0.f : motion[2] > 0.f);
        }
        if (!cut_told) eye_apart = std::max(eye_apart, std::abs(place(then) - place(from_now)));
      }
    }
    const bool control = !changes.empty() || !control_header.empty();
    const bool good = words_right && largest[0] <= 1e-2 && largest[1] <= 1e-2 && eye_apart > 0.1;
    Check(control ? !good && eye_apart > 0.1 : good, name,
          std::format("{}: the largest error {:.2e} px in the draw, {:.2e} px in the version for drawing it again (bar 1e-2), known but on the cut {}, this frame's eye would be up to {:.2f} px off",
                      row.name, largest[0], largest[1], words_right, eye_apart));
  };
  for (const Row& row : {GRASS_SM5, GRASS_SM4}) {
    if (!control_header.empty()) {
      run(row, "CONTROL T-GRASS " + control_header + " must fail", {});
      continue;
    }
    run(row, "T-GRASS the eye flies towards a blade", {});
    run(row, "CONTROL T-GRASS this frame's eye must fail", {{"motion_camera = motion_previous_eye.xyz;", "motion_camera = camera_position;"}});
  }
}

// ------------------------------------------------------------------------------------------------- T-WORD, T-PIC, T-OLD

// A box's faces toward the camera and a little depth: two triangles an object, `mesh` unused vertices after them.
static std::vector<float> Quad(UINT stride, float half) {
  std::vector<float> data(size_t{stride} / 4 * 16, 0.f);
  constexpr std::array<std::array<float, 3>, 6> CORNERS = {{{-1.f, -1.f, 0.f}, {1.f, -1.f, 0.3f}, {1.f, 1.f, 0.f}, {-1.f, -1.f, 0.f}, {1.f, 1.f, 0.f}, {-1.f, 1.f, -0.2f}}};
  for (size_t vertex = 0; vertex < CORNERS.size(); ++vertex) {
    float* out = &data[vertex * stride / 4];
    for (size_t at = 0; at < stride / 4; ++at) out[at] = 0.13f + (0.07f * static_cast<float>((vertex * 5 + at * 3) % 11));
    for (size_t axis = 0; axis < 3; ++axis) out[axis] = CORNERS[vertex][axis] * half;
    out[3] = 1.f;
  }
  return data;
}

// A pixel's word and motion: from the in-draw targets, else the redraw's.
struct Texel {
  int word = 0;  // 0 none, 1 not known, 2 known
  float x = 0.f;
  float y = 0.f;
  std::optional<float> z = std::nullopt;  // the change of the view depth, where the target has it (SetDepthChange)
};
static float HalfToFloat(uint32_t half) {
  const uint32_t exponent = (half >> 10) & 0x1Fu;
  const float value = (exponent == 0 ? std::ldexp(static_cast<float>(half & 0x3FFu), -24) : std::ldexp(static_cast<float>((half & 0x3FFu) | 0x400u), static_cast<int>(exponent) - 25));
  return ((half & 0x8000u) != 0 ? -value : value);
}
static std::vector<Texel> ReadWordsAt(const std::vector<std::array<double, 2>>& pixels) {
  std::vector<Texel> texels(pixels.size());
  const auto targets = om::Target(frame_number);
  if (!targets.redrawn && !targets.drawn_motion) return texels;
  // A view's texel (up to sixteen bytes; none without the view) and its format.
  const auto texel_at = [](ID3D11ShaderResourceView* view, const std::array<double, 2>& pixel) {
    std::pair<DXGI_FORMAT, std::array<uint32_t, 4>> texel = {DXGI_FORMAT_UNKNOWN, {}};
    if (view == nullptr) return texel;
    ComPtr<ID3D11Resource> resource;
    view->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> texture;
    Require(SUCCEEDED(resource.As(&texture)), "a texture");
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    desc.Width = 1;
    desc.Height = 1;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())), "staging texture");
    const auto x = static_cast<UINT>(pixel[0]);
    const auto y = static_cast<UINT>(pixel[1]);
    const D3D11_BOX box = {.left = x, .top = y, .front = 0, .right = x + 1, .bottom = y + 1, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, texture.Get(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Require(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map texture");
    texel.first = desc.Format;
    std::memcpy(texel.second.data(), mapped.pData, (desc.Format == DXGI_FORMAT_R32G32B32A32_FLOAT) ? 16 : ((desc.Format == DXGI_FORMAT_R32G32_UINT || desc.Format == DXGI_FORMAT_R32G32_FLOAT) ? 8 : 4));
    context->Unmap(staging.Get(), 0);
    return texel;
  };
  for (size_t index = 0; index < pixels.size(); ++index) {
    // The in-draw targets (the redraw's too with the word: R32G32_FLOAT, or 16 bits in T-WORD32's control), else the
    // redraw's own (motion.hlsli MotionTexel: two halves, the depth).
    auto [format, motion] = texel_at(targets.drawn_motion.Get(), pixels[index]);
    auto stored = std::bit_cast<float>(texel_at(targets.drawn_depth.Get(), pixels[index]).second[0]);
    if (stored == 0.f) {
      const auto redrawn = texel_at(targets.redrawn.Get(), pixels[index]).second;
      format = DXGI_FORMAT_R16G16_FLOAT;
      motion = {redrawn[0], 0u};
      stored = std::bit_cast<float>(redrawn[1]);
    }
    Texel& texel = texels[index];
    // -2 or less: drawn, without a motion of its own (dxbc.hpp STANDING_WORD).
    texel.word = ((stored == 0.f || stored <= -2.f) ? 0 : (stored < 0.f ? 1 : 2));
    if (format == DXGI_FORMAT_R32G32_FLOAT || format == DXGI_FORMAT_R32G32B32A32_FLOAT) {
      texel.x = std::bit_cast<float>(motion[0]);
      texel.y = std::bit_cast<float>(motion[1]);
      if (format == DXGI_FORMAT_R32G32B32A32_FLOAT) texel.z = std::bit_cast<float>(motion[2]);
    } else {
      texel.x = HalfToFloat(motion[0] & 0xFFFFu);
      texel.y = HalfToFloat(motion[0] >> 16);
    }
  }
  return texels;
}

static std::array<double, 2> PixelOf(double x, double y, double z, const Matrix& camera) {
  const double w = z + camera[15];
  return {(((x + camera[3]) / w) * 0.5 + 0.5) * WIDTH, (0.5 - (((y * camera[5]) + camera[7]) / w * 0.5)) * HEIGHT};
}

// What T-WORD draws with the two objects. Behind the draw, in front of the mover, a pass of the row that writes no depth: with an unordered access view bound
// (VIEWS: the vegetation's OIT passes) or blended (SEE_THROUGH). FINISHED: their depth first, then the draw itself blended at EQUAL without a depth write.
enum class WordPass { NONE, VIEWS, SEE_THROUGH, FINISHED };

// Frames of one draw with two objects (one standing, one moving 0.04 m a frame) through the game's own draw, the in-draw
// motion or the redraw; the words and motions at their middles. `depth_change`: the mover comes 0.03 m nearer a frame too, and the motion's
// third channel has its own change of depth.
static void TestWord() {
  struct Step {
    bool cut = false;
    std::array<int, 2> rigid = {};
  };
  // The first frame: no past. Then the standing one known at once to stand (none: the camera's), the mover (first seen moving)
  // from its fourth frame, which here is a cut: not known, yet recorded: the frame after it is whole.
  const std::vector<Step> steps = {{.rigid = {1, 1}}, {.rigid = {0, 1}}, {.rigid = {0, 1}}, {.cut = true, .rigid = {1, 1}}, {.rigid = {0, 2}}, {.rigid = {0, 2}}};
  // A draw the in-draw path cannot take keeps no motion of its own with the word (ruling V32: no word, none). VIEWS: nothing of the pass drawn again (no
  // vertex in its redraw's call). VIEWS and SEE_THROUGH: the mover's word kept. FINISHED: the words of the steps, as without a depth prepass.
  const D3D11_DEPTH_STENCIL_DESC no_write_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_LESS};
  ComPtr<ID3D11DepthStencilState> depth_no_write;
  Require(SUCCEEDED(device->CreateDepthStencilState(&no_write_desc, depth_no_write.GetAddressOf())), "a depth state");
  D3D11_BLEND_DESC see_through_desc = {};
  see_through_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_SRC_ALPHA, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD,
                                      .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                      .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  ComPtr<ID3D11BlendState> see_through;
  Require(SUCCEEDED(device->CreateBlendState(&see_through_desc, see_through.GetAddressOf())), "a blend state");
  const auto pass_buffer = MakeBuffer(256, D3D11_BIND_UNORDERED_ACCESS);
  const D3D11_UNORDERED_ACCESS_VIEW_DESC pass_desc = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = 64}};
  ComPtr<ID3D11UnorderedAccessView> pass_view;
  Require(SUCCEEDED(device->CreateUnorderedAccessView(pass_buffer.Get(), &pass_desc, pass_view.GetAddressOf())), "a pass's view");
  constexpr D3D11_QUERY_DESC STATISTICS = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
  ComPtr<ID3D11Query> statistics;
  Require(SUCCEEDED(device->CreateQuery(&STATISTICS, statistics.GetAddressOf())), "a statistics query");
  const auto run = [&](Host* host, bool follows, const std::string& name, bool control, WordPass word_pass = WordPass::NONE, bool depth_change = false) {
    Start(host, RIGID_SM3, follows);
    om::SetDepthChange(om::DEPTH_CHANGE_RAYS, depth_change);
    const double nearer = (depth_change ? 0.03 : 0.0);
    const auto quad = Quad(host->vertex_stride, 0.5f);
    const auto vertices = MakeBuffer(static_cast<UINT>(quad.size() * 4), D3D11_BIND_VERTEX_BUFFER, quad.data());
    bool good = true;
    std::string words;
    uint64_t passes_drawn = 0;  // the transparency pass's vertices drawn again
    size_t replays = 0;         // draws whose callback asks command_action for a replay after them (ruling V36: none with the word)
    size_t masks_wrong = 0;     // SEE_THROUGH: passes whose bound blend writes our three targets, or not the game's as the game blends them
    // The game's path: OnMovingDraw before the game's draw, its post callback (the redraw) a replay after it.
    const auto on_moving_draw = [&](Command* moving) {
      om::internal::active.store(true);
      const auto callbacks = om::internal::OnMovingDraw.operator()<void>(*moving);
      om::internal::active.store(false);
      // What command_action.hpp replays on.
      if (callbacks.replay || callbacks.post_callback != nullptr || callbacks.finalize_callback != nullptr) {
        ++replays;
      }
      return callbacks;
    };
    const uint64_t noted = noted_cameras;
    for (size_t index = 0; index < steps.size(); ++index) {
      const Step& step = steps[index];
      const Matrix camera = (step.cut ? Camera(0.5f, 1.5f, -20.f) : Camera(0.01f * static_cast<float>(index), 1.5f, -20.f));
      BeginFrame(camera, FRAME);
      cut_told = step.cut;
      const std::array<Rows, 2> rows = {At(-3.1, 1.0, 0.0), At(3.1 + (0.04 * static_cast<double>(index)), 1.0, -nearer * static_cast<double>(index))};
      const auto instances = MakeBuffer(sizeof(rows), D3D11_BIND_VERTEX_BUFFER, rows.data());
      BindGame(*host, vertices.Get(), instances.Get(), depth_less.Get());
      if (word_pass == WordPass::FINISHED) {
        context->PSSetShader(nullptr, nullptr, 0);
        context->DrawInstanced(6, 2, 0, 0);
        context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
        context->OMSetDepthStencilState(depth_equal.Get(), 0);
        context->OMSetBlendState(see_through.Get(), nullptr, 0xFFFFFFFF);
      }
      Command command = MakeCommand(*host, 6, 2, 0);
      const auto draw_callbacks = on_moving_draw(&command);
      context->DrawInstanced(6, 2, 0, 0);
      if (draw_callbacks.post_callback != nullptr) {
        draw_callbacks.post_callback(command, draw_callbacks.post_data);
      }
      if (word_pass == WordPass::SEE_THROUGH) {
        // Two planes that stand: over the mover's middle in every step, one of them at least not cut out there. A mesh of its own.
        const std::array<Rows, 2> front = {At(2.9, 1.0, -2.0), At(2.9, 1.0, -2.5)};
        const auto front_instances = MakeBuffer(sizeof(front), D3D11_BIND_VERTEX_BUFFER, front.data());
        BindGame(*host, vertices.Get(), front_instances.Get(), depth_no_write.Get());
        context->OMSetBlendState(see_through.Get(), nullptr, 0xFFFFFFFF);
        Command pass = MakeCommand(*host, 6, 2, 0, 1);
        on_moving_draw(&pass);
        ComPtr<ID3D11BlendState> bound;
        context->OMGetBlendState(bound.GetAddressOf(), nullptr, nullptr);
        D3D11_BLEND_DESC blend = {};
        if (bound) bound->GetDesc(&blend);
        const auto& targets = blend.RenderTarget;
        masks_wrong += (std::all_of(targets, targets + 3, [](const auto& target) { return target.BlendEnable && target.RenderTargetWriteMask == D3D11_COLOR_WRITE_ENABLE_ALL; })
                                && std::all_of(targets + 5, targets + 8, [](const auto& target) { return target.RenderTargetWriteMask == 0; })
                            ? 0u : 1u);
        context->DrawInstanced(6, 2, 0, 0);
      }
      if (word_pass == WordPass::SEE_THROUGH || word_pass == WordPass::FINISHED) {
        context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      }
      if (word_pass == WordPass::VIEWS) {
        const Rows front = At(3.2, 1.0, -2.0);
        const auto front_instance = MakeBuffer(sizeof(front), D3D11_BIND_VERTEX_BUFFER, &front);
        BindGame(*host, vertices.Get(), front_instance.Get(), depth_no_write.Get());
        context->OMSetRenderTargetsAndUnorderedAccessViews(D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL, nullptr, nullptr, 3, 1, pass_view.GetAddressOf(), nullptr);
        Command pass = MakeCommand(*host, 6, 1, 0);
        on_moving_draw(&pass);
        context->DrawInstanced(6, 1, 0, 0);
        // The redraw's own entry (what a replay would call, asked or not): nothing drawn with the word (CONTROL redrawn_with_word).
        context->Begin(statistics.Get());
        om::internal::DrawObjectMotion(pass, nullptr);
        context->End(statistics.Get());
        D3D11_QUERY_DATA_PIPELINE_STATISTICS counted = {};
        while (context->GetData(statistics.Get(), &counted, sizeof(counted), 0) == S_FALSE) {}
        passes_drawn += counted.VSInvocations;
      }
      EndFrame();
      std::vector<std::array<double, 2>> pixels;
      for (const Rows& placed : rows) pixels.push_back(PixelOf(placed[3], placed[7], placed[11], camera_now));
      const auto texels = ReadWordsAt(pixels);
      for (size_t object = 0; object < 2; ++object) {
        const Texel& texel = texels[object];
        words += static_cast<char>('0' + texel.word);
        good = good && texel.word == (follows ? step.rigid[object] : 0);
        if (texel.word == 0) continue;
        // The motion at the middle (z = 0 there but for the quad's slant: the x motion alone, to a half float's step and the
        // slant's 1.5 %).
        const double moved = (texel.word == 2 && object == 1 ? 0.04 : 0.0);
        const double came = (texel.word == 2 && object == 1 ? nearer : 0.0);
        const auto before = PixelOf(rows[object][3] - moved, rows[object][7], rows[object][11] + came, camera_before);
        const double expected = before[0] - pixels[object][0];
        good = good && std::abs(texel.x - expected) <= 0.0625 + (0.02 * std::abs(expected));
        // Its view depth then less its view depth now [NV: NRD README.md:442], to float32's floor.
        good = good && texel.z.has_value() == depth_change && (!depth_change || std::abs(*texel.z - (came + camera_before[15] - camera_now[15])) <= 1e-4);
      }
      words += ' ';
    }
    good = good && noted_cameras - noted == (host->past_code.empty() ? 0 : steps.size()) && passes_drawn == 0 && replays == 0 && masks_wrong == 0;
    Check(control ? !good : good, name,
          "words (0 none, 1 not known, 2 known) " + words
              + std::format("; the camera noted {} times; the pass's vertices drawn again {}; replays asked {}; passes with wrong write masks {}",
                            noted_cameras - noted, passes_drawn, replays, masks_wrong));
    om::SetDepthChange(om::DEPTH_CHANGE_RAYS, false);
  };
  // T-WORD32 (ruling V27: every motion target RG32_FLOAT [NV: DLSS Programming Guide 3.6.1, RR guide 3.4.6]): a flat face
  // (one depth, so one motion over it) moving 0.04 m a frame under a camera that swings 5.2 m to and fro, ~500 px a frame,
  // where a 16-bit store's step is 0.25 px. The motion at the face's middle against its own in doubles, within 1e-3 px in
  // the draw (with the word nothing is drawn again: ruling V32).
  const auto run32 = [&](Host* host, const std::string& name, bool control) {
    Start(host, RIGID_SM3);
    auto quad = Quad(host->vertex_stride, 0.5f);
    quad[(size_t{host->vertex_stride} / 4) + 2] = 0.f;
    quad[(size_t{host->vertex_stride} / 4 * 5) + 2] = 0.f;
    const auto vertices = MakeBuffer(static_cast<UINT>(quad.size() * 4), D3D11_BIND_VERTEX_BUFFER, quad.data());
    double largest = 0.0;
    double largest_motion = 0.0;
    size_t known = 0;
    for (size_t index = 0; index < 12; ++index) {
      const Matrix camera = Camera((index % 2 == 0 ? -2.6f : 2.6f), 1.5f, -20.f);
      BeginFrame(camera, FRAME);
      cut_told = false;
      const Rows rows = At(3.1 + (0.04 * static_cast<double>(index)), 1.0, 0.0);
      const auto instances = MakeBuffer(sizeof(rows), D3D11_BIND_VERTEX_BUFFER, rows.data());
      BindGame(*host, vertices.Get(), instances.Get(), depth_less.Get());
      Command command = MakeCommand(*host, 6, 1, 0);
      bool draw_again = false;
      const bool drawn = om::internal::DrawObjectMotion(command, &draw_again);
      if (!drawn) {
        om::internal::RestoreBindings(context.Get());
      }
      context->DrawInstanced(6, 1, 0, 0);
      if (!drawn && draw_again) {
        om::internal::DrawObjectMotion(command, nullptr);
      }
      EndFrame();
      const auto pixel = PixelOf(rows[3], rows[7], 0.0, camera_now);
      const Texel texel = ReadWordsAt({pixel})[0];
      if (texel.word != 2) continue;
      ++known;
      const double expected = PixelOf(rows[3] - 0.04, rows[7], 0.0, camera_before)[0] - pixel[0];
      largest = std::max({largest, std::abs(texel.x - expected), std::abs(static_cast<double>(texel.y))});
      largest_motion = std::max(largest_motion, std::abs(expected));
    }
    const bool good = known >= 3 && largest <= 1e-3;
    Check(control ? !good : good, name, std::format("{} of 12 frames known (3 needed), the largest error {:.2e} px (bar 1e-3) at motions up to {:.1f} px", known, largest, largest_motion));
  };
  Host host = MakeHost(RIGID_SM3, true, true);
  if (control_header == "no_reread") {
    run(&host, true, "CONTROL T-WORD the view not read again after note_camera must fail", true);
    return;
  }
  if (control_header == "half_motion") {
    run32(&host, "CONTROL T-WORD32 the in-draw motion target in 16 bits must fail", true);
    return;
  }
  if (control_header == "redrawn_with_word") {
    run(&host, true, "CONTROL T-WORD drawn again with the word (a mover behind a transparency pass) must fail", true, WordPass::VIEWS);
    return;
  }
  if (control_header == "see_through_writes") {
    run(&host, true, "CONTROL T-WORD a blended pass that writes its motion over the mover's must fail", true, WordPass::SEE_THROUGH);
    run(&host, true, "CONTROL T-WORD a blended pass that writes its change of depth over the mover's must fail", true, WordPass::SEE_THROUGH, true);
    return;
  }
  if (control_header == "equal_left_out") {
    run(&host, true, "CONTROL T-WORD a blended draw at EQUAL left without its motion must fail", true, WordPass::FINISHED);
    run(&host, true, "CONTROL T-WORD a blended draw at EQUAL left without its change of depth must fail", true, WordPass::FINISHED, true);
    return;
  }
  if (control_header == "replay_with_word") {
    run(&host, false, "CONTROL T-WORD refused draws ask for a replay with the word (draw_again kept) must fail", true, WordPass::VIEWS);
    return;
  }
  run(&host, true, "T-WORD a rigid draw, in the draw", false);
  run(&host, false, "T-WORD a rigid draw whose pixel shader is not known: not drawn again nor replayed, none of its own (rulings V32, V36)", false);
  run(&host, true, "T-WORD a mover in the draw behind a transparency pass (rulings V32, V36): the pass not drawn again nor replayed, the mover's word kept", false,
      WordPass::VIEWS);
  run(&host, true, "T-WORD a mover in the draw behind a blended pass that writes no depth: the mover's word and motion kept", false, WordPass::SEE_THROUGH);
  run(&host, true, "T-WORD movers whose depth is drawn first, their own draw blended at EQUAL: their words and motions there", false, WordPass::FINISHED);
  run(&host, true, "T-WORD the mover's own change of depth, in the draw", false, WordPass::NONE, true);
  run(&host, true, "T-WORD the same behind a blended pass that writes no depth", false, WordPass::SEE_THROUGH, true);
  run(&host, true, "T-WORD the same blended at EQUAL behind its own depth", false, WordPass::FINISHED, true);
  run32(&host, "T-WORD32 the motion in 32 bits, in the draw", false);
  Host changed = MakeHost(RIGID_SM3, true, true, {{"#define MOTION_WORD(clip) if (!motion_known) clip.z = -clip.z", "#define MOTION_WORD(clip)"}});
  run(&changed, true, "CONTROL T-WORD always known must fail", true);
}

// Ruling V34 (s06d M3): V27's cost on the add-on's side, untimed (not a gate; the in-game number comes through R-2393's
// D3D11 pass timing). T-WORD32's flat face over the whole 3840 x 2160 screen, 64 layers drawn back to front in the draw
// (each passes the depth test: 64 full-screen writes of the in-draw targets with the game's); the game's draw timed by D3D11
// timestamps, the median of 41 frames after 8. Only when named (part "cost"): run.ps1 -Cost runs it in this exe (the motion
// in R32G32_FLOAT) and in half_motion's (R16G16_FLOAT).
static void TestCost() {
  constexpr UINT LAYERS = 64;
  Host host = MakeHost(RIGID_SM3, true, true);
  Start(&host, RIGID_SM3);
  auto quad = Quad(host.vertex_stride, 40.f);
  quad[(size_t{host.vertex_stride} / 4) + 2] = 0.f;
  quad[(size_t{host.vertex_stride} / 4 * 5) + 2] = 0.f;
  const auto vertices = MakeBuffer(static_cast<UINT>(quad.size() * 4), D3D11_BIND_VERTEX_BUFFER, quad.data());
  std::vector<Rows> layers;
  for (UINT layer = 0; layer < LAYERS; ++layer) {
    layers.push_back(At(0.0, 1.5, 9.0 - (0.3 * layer)));
  }
  const auto instances = MakeBuffer(static_cast<UINT>(layers.size() * sizeof(Rows)), D3D11_BIND_VERTEX_BUFFER, layers.data());
  constexpr D3D11_QUERY_DESC DISJOINT = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
  constexpr D3D11_QUERY_DESC STAMP = {.Query = D3D11_QUERY_TIMESTAMP};
  ComPtr<ID3D11Query> disjoint;
  ComPtr<ID3D11Query> start;
  ComPtr<ID3D11Query> end;
  Require(SUCCEEDED(device->CreateQuery(&DISJOINT, disjoint.GetAddressOf())) && SUCCEEDED(device->CreateQuery(&STAMP, start.GetAddressOf()))
              && SUCCEEDED(device->CreateQuery(&STAMP, end.GetAddressOf())),
          "timestamp queries");
  std::vector<double> times;
  for (int frame = 0; frame < 8 + 41; ++frame) {
    BeginFrame(Camera(0.f, 1.5f, -20.f), FRAME);
    BindGame(host, vertices.Get(), instances.Get(), depth_less.Get());
    Command command = MakeCommand(host, 6, LAYERS, 0);
    bool draw_again = false;
    Require(om::internal::DrawObjectMotion(command, &draw_again), "the layers in the draw");
    context->Begin(disjoint.Get());
    context->End(start.Get());
    context->DrawInstanced(6, LAYERS, 0, 0);
    context->End(end.Get());
    context->End(disjoint.Get());
    EndFrame();
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    UINT64 started = 0;
    UINT64 ended = 0;
    while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) == S_FALSE) {}
    while (context->GetData(start.Get(), &started, sizeof(started), 0) == S_FALSE) {}
    while (context->GetData(end.Get(), &ended, sizeof(ended), 0) == S_FALSE) {}
    if (frame >= 8 && !clock.Disjoint && clock.Frequency != 0) {
      times.push_back(1e3 * static_cast<double>(ended - started) / static_cast<double>(clock.Frequency));
    }
  }
  std::ranges::sort(times);
  D3D11_TEXTURE2D_DESC target = {};
  om::internal::state.objects.drawn_motion->GetDesc(&target);
  Check(!times.empty(), "COST (ruling V34) the in-draw targets' writes, untimed (not a gate)",
        std::format("motion target {}: the game's draw of {} full-screen layers at 3840 x 2160 in the draw, median {:.4f} ms, min {:.4f}, max {:.4f} over {} frames",
                    (target.Format == DXGI_FORMAT_R32G32_FLOAT ? "R32G32_FLOAT" : "R16G16_FLOAT"), LAYERS, (times.empty() ? 0.0 : times[times.size() / 2]),
                    (times.empty() ? 0.0 : times.front()), (times.empty() ? 0.0 : times.back()), times.size()));
}

// The other kinds in the draw: the word, and the value against the game's shader.
static void TestKinds() {
  struct Step {
    std::string name;
    bool known = false;
    bool cut = false;
    bool other_texture = false;  // the ocean's second texture is another one from here on
    bool no_unit_tables = false;  // as if only sails and cloths had drawn until now
  };
  constexpr UINT PAGE = 256;
  // `past`: by place, with the word; else the other games' look-up, which writes no word. `stride`: a soldier's and a cloth's a frame.
  const auto run = [](const Row& row, const std::vector<Step>& steps, const std::string& test = "T-WORD", bool past = true, double stride = 0.05,
                      const std::string& control = control_header) {
    Host host = MakeHost(row, past, true);
    Start(&host, row);
    std::vector<float> vertex(size_t{host.vertex_stride} / 4 * 3);
    for (size_t index = 0; index < vertex.size(); ++index) vertex[index] = 0.3f + (0.1f * static_cast<float>(index % 4));
    for (size_t of = 0; of < 3; ++of) vertex[(((of * host.vertex_stride) + host.vertex_offsets.at("POSITION0")) / 4) + 3] = 1.f;
    const Rows rows = At(1.0, 1.0, 0.0);
    // A soldier walks (its rows, its bones from the page's start), the CPU moves a cloth's vertices as far.
    const auto walk = [&](size_t time) {
      const Rows placed = At(1.0 + (stride * static_cast<double>(time)), 1.0, 0.0);
      for (size_t of = 0; of < 3; ++of) {
        const auto value = [&](const std::string& semantic) { return &vertex[((of * host.vertex_stride) + host.vertex_offsets.at(semantic)) / 4]; };
        if (row.kind == om::MotionKind::UNIT) {
          for (size_t at = 0; at < 3; ++at) std::copy_n(placed.begin() + static_cast<std::ptrdiff_t>(at * 4), 4, value("TEXCOORD" + std::to_string(at)));
          std::fill_n(value("TEXCOORD3"), 4, 0.f);
        } else if (row.kind == om::MotionKind::DEFORMED) {
          *value("POSITION0") = placed[3];
        }
      }
    };
    walk(0);
    const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
    const auto instances = MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER, &rows);
    const auto motions = MakeBuffer(32, D3D11_BIND_STREAM_OUTPUT);
    // t0-t3: a soldier's bone rows (three texels each, the identity), or the ocean's textures, remade each frame.
    std::array<ComPtr<ID3D11Texture2D>, 4> textures;
    std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
    std::array<UINT, 4> sizes = {};
    const auto make = [&](size_t slot, UINT width) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                         .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      textures[slot].Reset();
      views[slot].Reset();
      Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, textures[slot].GetAddressOf())), "a vertex texture");
      Require(SUCCEEDED(device->CreateShaderResourceView(textures[slot].Get(), nullptr, views[slot].GetAddressOf())), "its view");
      sizes[slot] = width;
    };
    for (size_t slot = 0; slot < textures.size(); ++slot) make(slot, PAGE);
    const auto fill = [&](size_t time) {
      walk(time);
      context->UpdateSubresource(vertices.Get(), 0, nullptr, vertex.data(), 0, 0);
      for (size_t slot = 0; slot < textures.size(); ++slot) {
        std::vector<std::array<float, 4>> texels(size_t{sizes[slot]} * 4);
        for (size_t texel = 0; texel < texels.size(); ++texel) {
          if (row.kind == om::MotionKind::UNIT) {
            texels[texel][texel % 3] = 1.f;
          } else {
            // The displacements (t1, t3) move; the land's heights (t2) and the gradient (t0) stand.
            const double moved = ((row.history_textures >> slot & 1) != 0 ? 1.3 * static_cast<double>(time) : 0.0);
            for (size_t at = 0; at < 4; ++at) texels[texel][at] = static_cast<float>(4.0 * std::sin(moved + static_cast<double>(slot + at)));
          }
        }
        context->UpdateSubresource(textures[slot].Get(), 0, nullptr, texels.data(), sizes[slot] * 16, 0);
      }
      std::array<ID3D11ShaderResourceView*, 4> bound = {};
      for (size_t slot = 0; slot < bound.size(); ++slot) bound[slot] = views[slot].Get();
      context->VSSetShaderResources(0, 4, bound.data());
    };
    const auto game_position = [&](const Matrix& camera, float time) {
      UploadCamera(camera, time);
      return GamePosition(host, vertices.Get(), instances.Get());
    };
    bool words_right = true;
    float largest = 0.f;
    float apart = 0.f;  // the most the camera's motion alone is off where the motion is known
    std::string errors;
    std::string words;
    // A frame without the draw.
    BeginFrame(Camera(-0.05f, 1.5f, -20.f), 0.1f);
    EndFrame();
    for (size_t index = 0; index < steps.size(); ++index) {
      const Step& step = steps[index];
      BeginFrame(Camera(0.05f * static_cast<float>(index), 1.5f, -20.f), 0.1f);
      cut_told = step.cut;
      if (step.other_texture) make(3, PAGE / 2);
      if (step.no_unit_tables) {
        auto& objects = om::internal::state.objects;
        objects.bone_srvs = {};
        objects.bone_uavs = {};
        objects.bone_key_srvs = {};
        objects.bone_key_uavs = {};
        objects.bone_entry_srvs = {};
        objects.bone_entry_uavs = {};
        objects.unit_records.Reset();
        objects.unit_records_srv.Reset();
        // Nor has any soldier a place in the tables that stand: a unit's draw writes its place and its bones together
        // (motion_unit_records.hlsli RecordUnit); with the place left there its past is known, in this frame's pose.
        constexpr std::array<UINT, 4> EMPTY = {};
        for (const auto& keys : objects.placement_key_uavs) context->ClearUnorderedAccessViewUint(keys.Get(), EMPTY.data());
      }
      // Where the game's shader has the vertex under last frame's camera, as it was then and as it is now.
      fill(index == 0 ? 0 : index - 1);
      const auto then = game_position(camera_before, time_before);
      fill(index);
      const auto camera_alone = game_position(camera_before, time_now);
      const auto now = game_position(camera_now, time_now);
      BindGame(host, vertices.Get(), instances.Get(), depth_less.Get());
      Command command = MakeCommand(host, 3, 1, 0);
      // Twice, as two passes draw it: the second finds the first's bindings.
      for (int pass = 0; pass < 2; ++pass) {
        bool draw_again = false;
        Require(om::internal::DrawObjectMotion(command, &draw_again), "a kind's draw");
      }
      StreamPoints(host.motions_out.Get(), motions.Get(), 1, 0);
      EndFrame();
      std::array<float, 8> motion = {};
      std::memcpy(motion.data(), ReadBuffer(motions.Get(), 32).data(), 32);
      const bool known = motion[2] > 0.f;
      words += (known ? 'K' : (motion[2] < 0.f ? '?' : '-'));
      words_right = words_right && (known == step.known || !past) && motion[2] != 0.f;
      for (size_t axis = 0; axis < 2; ++axis) {
        const double scale = (axis == 0 ? 0.5 * WIDTH : -0.5 * HEIGHT);
        const auto& before = (step.known ? then : camera_alone);
        const double expected = ((static_cast<double>(before[axis]) / before[3]) - (static_cast<double>(now[axis]) / now[3])) * scale;
        const double written = (static_cast<double>(motion[4 + axis]) / motion[7]) - (static_cast<double>(motion[axis]) / motion[3]);
        largest = std::max(largest, static_cast<float>(std::abs(written - expected)));
        errors += std::format(" {:.4f}/{:.4f}", written, expected);
        if (step.known) apart = std::max(apart, static_cast<float>(std::abs((static_cast<double>(then[axis]) / then[3]) - (static_cast<double>(camera_alone[axis]) / camera_alone[3])) * std::abs(scale)));
      }
    }
    // Each moves apart from the camera's motion, so the two values differ.
    const bool good = words_right && largest <= 1e-2f && apart > 0.1f;
    if (!good) std::printf("     written / expected, x then y a frame:%s\n", errors.c_str());
    std::string named;
    for (const Step& step : steps) named += (named.empty() ? "" : ", ") + step.name;
    const bool must_hold = control.empty() || control == "unit_tables_always";
    Check(must_hold ? good : !good, (must_hold ? test + " " : "CONTROL " + test + " " + control + " must fail: ") + row.name,
          std::format("{} ({}), the value's largest error {:.2e} px (bar 1e-2), the camera's alone up to {:.2f} px off where known", words, named, largest, apart));
    // (OLD21 S3, 12-24, before its first run) the units' bone pool and records, 148 MiB: made by a soldier's draw, not by a cloth's.
    if (row.kind == om::MotionKind::UNIT || row.kind == om::MotionKind::DEFORMED) {
      const auto& objects = om::internal::state.objects;
      const bool units = objects.bone_uavs[0] && objects.bone_uavs[1] && objects.unit_records;
      const bool none = !objects.bone_uavs[0] && !objects.bone_uavs[1] && !objects.unit_records;
      const bool right = objects.placement_key_uavs[0] && (row.kind == om::MotionKind::UNIT ? units : none);
      Check(control_header == "unit_tables_always" ? !right : right, (control_header == "unit_tables_always" ? "CONTROL T-WORD unit_tables_always must fail: " : "T-WORD the units' tables only with units: ") + row.name, (none ? "not made" : "made"));
    }
  };
  const std::vector<Step> steps = {{"a first frame"}, {"a past", true}, {"a past", true}, {"a cut", false, true}, {"the frame after it", true}, {"a past", true}};
  // The wind moves a leaf that stands: last frame's time is its past, drawn then or not.
  std::vector<Step> wind = steps;
  wind[0].known = true;
  // The units' tables made when the placements' stand already: that frame has no past, the next has it again.
  std::vector<Step> soldier = steps;
  soldier.push_back({"the units' tables only now", false, false, false, true});
  soldier.push_back({"the frame after it", true});
  std::vector<Step> ocean = steps;
  ocean.push_back({"one texture without a past", false, false, true});
  ocean.push_back({"the frame after it", true});
  const bool cloth_alone = control_header == "anchors_bound" || control_header == "views_kept" || control_header == "unit_tables_always";
  const bool ocean_alone = control_header == "mixed_textures";
  const bool figure_alone = control_header.starts_with("figure_");
  if (control_header.empty() || figure_alone) {
    const std::vector<Step> walk = {{"a first frame"}, {"a past", true}, {"a past", true}, {"a past", true}};
    twattila::frame_history::campaign_frames.store(1000000);
    twattila::frame_history::campaign_metre.store(0.04f);
    twattila::frame_history::campaign_figure_metre.store(1.f);
    run(SOLDIER, walk, "T-FIGURE", false, 0.0233);
    if (!figure_alone) {
      twattila::frame_history::campaign_figure_metre.store(0.04f);
      run(SOLDIER, walk, "T-FIGURE", false, 0.0233, "the map's metre for him too");
    }
    twattila::frame_history::campaign_frames.store(0);
    twattila::frame_history::campaign_metre.store(1.f);
    twattila::frame_history::campaign_figure_metre.store(1.f);
  }
  if (figure_alone) return;
  if (!cloth_alone && !ocean_alone) {
    run(LEAF, wind);
    run(SOLDIER, soldier);
  }
  if (!ocean_alone) run(CLOTH, steps);
  if (!cloth_alone) run(OCEAN, ocean);
}

// ---------------------------------------------------------------------------------------------------------------- T-OVER

// What stands round the capture's draw in place of the overlap's two calls: NVIDIA's own, each answer looked at. The
// control's: the draw that follows the capture reads the anchors as they were before the frame, as if the capture's write had not
// landed (the buffer itself gets them back before the next capture).
struct Overlap {
  decltype(om::internal::UavOverlap::begin) begin = nullptr;
  decltype(om::internal::UavOverlap::end) end = nullptr;
  size_t calls = 0;
  size_t refused = 0;
  bool left_open = false;  // from the frame's first capture to its end (one begin, one end)
  bool open = false;
  ComPtr<ID3D11Buffer> anchors;
  ComPtr<ID3D11Buffer> written;
  ComPtr<ID3D11Buffer> before;  // the control's: the anchors at the frame's start
};
static Overlap overlap;

static int __cdecl BeginOverlap(IUnknown* of, uint32_t wait_flags) {
  ++overlap.calls;
  if (overlap.before) {
    context->CopyResource(overlap.anchors.Get(), overlap.written.Get());
  }
  if (overlap.begin == nullptr || overlap.open) return 0;
  overlap.open = overlap.left_open;
  const int answer = overlap.begin(of, wait_flags);
  overlap.refused += (answer != 0 ? 1u : 0u);
  return answer;
}

static int __cdecl EndOverlap(IUnknown* of) {
  int answer = 0;
  if (overlap.end != nullptr && !overlap.left_open) {
    answer = overlap.end(of);
  }
  overlap.refused += (answer != 0 ? 1u : 0u);
  if (overlap.before) {
    context->CopyResource(overlap.written.Get(), overlap.anchors.Get());
    context->CopyResource(overlap.anchors.Get(), overlap.before.Get());
  }
  return answer;
}

// Things of 48 points the CPU writes each frame, in an order of its own every frame: so a slot of the anchors held another one's in the
// frame before, and a draw that read the old one would take that one's past or none.
struct Sheet {
  size_t kind = 0;  // of the hosts'
  UINT mesh = 0;    // its key (0, 1...: further points of the draw)
  std::array<double, 3> at = {};
  std::array<double, 3> along = {};  // a rope: to its other end
};

static void TestOverlap() {
  constexpr UINT POINTS = 48;
  constexpr UINT MOST = POINTS + 8;
  // The three kinds' hosts, their shaders with `changes` (a control's).
  const auto make_hosts = [](const std::vector<Change>& changes) {
    return std::array<Host, 3>{MakeHost(CLOTH, true, true, changes), MakeHost(SAIL, true, true, changes), MakeHost(ROPE, true, true, changes)};
  };
  std::array<Host, 3> hosts = make_hosts({});
  std::array<float, 64> identity = {};
  for (size_t row = 0; row < 16; ++row) identity[(row * 4) + (row % 4)] = 1.f;
  const auto world_matrix = MakeBuffer(sizeof(identity), D3D11_BIND_CONSTANT_BUFFER, identity.data());
  struct Found {
    size_t points = 0;
    size_t known = 0;
    size_t wrong = 0;
    size_t sheets_wrong = 0;  // sheets x frames with a wrong point
    float largest = 0.f;
  };
  const auto run = [&](const std::vector<Sheet>& sheets, int frames, bool stale, bool left_open) {
    // The three kinds installed together: their draw shaders' outputs are read as Start reads the first's.
    std::vector<om::MotionShader> rows;
    auto& signatures = om::internal::pixel_shaders.draw_signatures;
    std::remove_reference_t<decltype(signatures)> all;
    constexpr std::array<const Row*, 3> KINDS = {&CLOTH, &SAIL, &ROPE};
    for (size_t kind = hosts.size(); kind-- > 0;) {
      Start(&hosts[kind], *KINDS[kind]);
      rows.insert(rows.begin(), hosts[kind].rows[0]);
      all.insert(all.begin(), signatures[0]);
    }
    signatures = all;
    om::internal::state.shaders.shaders = rows;
    overlap = {.left_open = left_open};
    om::internal::state.uav_overlap = {};  // the header's own loading, at the first draw
    const auto instances = MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER, nullptr, D3D11_USAGE_DEFAULT);
    const auto motions = MakeBuffer(static_cast<UINT>(sheets.size()) * MOST * 32, D3D11_BIND_STREAM_OUTPUT);
    std::vector<ComPtr<ID3D11Buffer>> buffers;
    for (const Sheet& sheet : sheets) buffers.push_back(MakeBuffer(hosts[sheet.kind].vertex_stride * MOST, D3D11_BIND_VERTEX_BUFFER));
    std::mt19937 random(3);
    std::vector<size_t> order(sheets.size());
    for (size_t index = 0; index < order.size(); ++index) order[index] = index;
    std::vector<std::array<float, 8>> last;
    Found found;
    for (int frame = 0; frame < frames; ++frame) {
      BeginFrame(Camera(0.02f * static_cast<float>(frame % 100), 3.f, -20.f), FRAME);
      std::ranges::shuffle(order, random);
      if (stale && om::internal::state.objects.anchor_srv) {
        ComPtr<ID3D11Resource> anchors;
        om::internal::state.objects.anchor_srv->GetResource(anchors.GetAddressOf());
        if (!overlap.before) {
          Require(SUCCEEDED(anchors.As(&overlap.anchors)), "the anchors");
          D3D11_BUFFER_DESC desc = {};
          overlap.anchors->GetDesc(&desc);
          Require(SUCCEEDED(device->CreateBuffer(&desc, nullptr, overlap.before.GetAddressOf()))
                      && SUCCEEDED(device->CreateBuffer(&desc, nullptr, overlap.written.GetAddressOf())), "the anchors' copies");
        } else {
          context->CopyResource(overlap.anchors.Get(), overlap.written.Get());
        }
        context->CopyResource(overlap.before.Get(), overlap.anchors.Get());
        context->CopyResource(overlap.written.Get(), overlap.anchors.Get());
      }
      // The CPU's points: the ship goes 1.2 m a second and rolls, each point sways by itself.
      const double time = frame * static_cast<double>(FRAME);
      for (size_t index = 0; index < sheets.size(); ++index) {
        const Sheet& sheet = sheets[index];
        const Host& host = hosts[sheet.kind];
        std::vector<float> vertex(size_t{host.vertex_stride} / 4 * MOST);
        for (size_t at = 0; at < vertex.size(); ++at) vertex[at] = 0.3f + (0.1f * static_cast<float>(at % 4));
        for (UINT point = 0; point < MOST; ++point) {
          const auto value = [&](const std::string& semantic) { return &vertex[((size_t{point} * host.vertex_stride) + host.vertex_offsets.at(semantic)) / 4]; };
          const double share = static_cast<double>(point) / (POINTS - 1);
          const double own = static_cast<double>((index * 131) + (point * 17));
          std::array<double, 3> place = {sheet.at[0] + (1.2 * time), sheet.at[1] + (0.3 * std::sin(0.9 * time)), sheet.at[2]};
          for (size_t axis = 0; axis < 3; ++axis) {
            place[axis] += (sheet.kind == 2 ? share * sheet.along[axis] : (axis == 2 ? 0.0 : 0.8 * ((axis == 0 ? point % 8 : point / 8) / 7.0))) + (0.03 * share * std::sin((7.0 * time) + own + static_cast<double>(axis)));
            value("POSITION0")[axis] = static_cast<float>(place[axis]);
          }
          value("POSITION0")[3] = 1.f;
          if (sheet.kind == 2) {
            for (size_t axis = 0; axis < 3; ++axis) value("NORMAL0")[axis] = static_cast<float>(sheet.along[axis]);
            value("TEXCOORD1")[0] = (point % 2 == 0 ? -0.02f : 0.02f);
          }
        }
        context->UpdateSubresource(buffers[index].Get(), 0, nullptr, vertex.data(), 0, 0);
      }
      size_t bound = hosts.size();
      for (const size_t index : order) {
        const Sheet& sheet = sheets[index];
        const Host& host = hosts[sheet.kind];
        if (bound != sheet.kind) {
          om::internal::RestoreBindings(context.Get());
          BindGame(host, buffers[index].Get(), instances.Get(), depth_less.Get());
          if (sheet.kind == 1) {
            context->VSSetConstantBuffers(1, 1, world_matrix.GetAddressOf());
          }
          bound = sheet.kind;
        } else {
          // The same shader's next draw: the game sets its points alone.
          const UINT stride = host.vertex_stride;
          constexpr UINT OFFSET = 0;
          context->IASetVertexBuffers(0, 1, buffers[index].GetAddressOf(), &stride, &OFFSET);
        }
        Command command = MakeCommand(host, POINTS, 1, 0, sheet.mesh);
        command.callback_data = &rows[sheet.kind];
        bool draw_again = false;
        Require(om::internal::DrawObjectMotion(command, &draw_again), "a sheet's draw");
        if (overlap.calls == 0 && om::internal::state.uav_overlap.begin != &BeginOverlap) {
          auto& used = om::internal::state.uav_overlap;
          overlap.begin = used.begin;
          overlap.end = used.end;
          used = {.loaded = true, .begin = &BeginOverlap, .end = &EndOverlap};
        }
        // The first to read what the capture wrote: the in-draw shader at every point.
        const auto start = static_cast<UINT>(index) * MOST * 32;
        context->GSSetShader(host.motions_out.Get(), nullptr, 0);
        context->SOSetTargets(1, motions.GetAddressOf(), &start);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        context->Draw(POINTS, 0);
        ID3D11Buffer* none = nullptr;
        context->SOSetTargets(1, &none, &start);
        context->GSSetShader(nullptr, nullptr, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      }
      if (overlap.open) {
        overlap.refused += (overlap.end(context.Get()) != 0 ? 1u : 0u);
        overlap.open = false;
      }
      EndFrame();
      const auto bytes = ReadBuffer(motions.Get(), static_cast<UINT>(sheets.size()) * MOST * 32);
      std::vector<std::array<float, 8>> now(bytes.size() / 32);
      std::memcpy(now.data(), bytes.data(), bytes.size());
      // Where a point was: where its own draw had it last frame (its place there is this frame's `before`, in pixels).
      for (size_t index = 0; frame > 1 && index < sheets.size(); ++index) {
        bool right = true;
        for (size_t point = index * MOST; point < (index * MOST) + POINTS; ++point) {
          ++found.points;
          if (!(now[point][2] > 0.f)) continue;
          ++found.known;
          float off = 0.f;
          for (size_t axis = 0; axis < 2; ++axis) {
            off = std::max(off, std::abs((now[point][4 + axis] / now[point][7]) - (last[point][axis] / last[point][3])));
          }
          found.largest = std::max(found.largest, off);
          if (!(off <= 1e-2f)) {
            ++found.wrong;
            right = false;
          }
        }
        found.sheets_wrong += (right ? 0u : 1u);
      }
      last = std::move(now);
    }
    return found;
  };
  // 24 cloths, 16 sails and 24 ropes over a deck, each kind with two that are equal and 0.3 m apart.
  std::vector<Sheet> deck;
  for (size_t index = 0; index < 64; ++index) {
    const size_t kind = (index < 24 ? 0u : (index < 40 ? 1u : 2u));
    deck.push_back({.kind = kind, .mesh = static_cast<UINT>(index % 5), .at = {(1.5 * static_cast<double>(index % 8)) - 6.0, 0.8 * static_cast<double>(index % 3), 1.5 * static_cast<double>(index / 8)},
                    .along = {0.4, 2.5, 0.2 * static_cast<double>(index % 4)}});
  }
  for (const size_t first : {size_t{0}, size_t{24}, size_t{40}}) {
    deck[first + 1] = deck[first];
    deck[first + 1].at[0] += 0.3;
  }
  const auto tell = [](const Found& found) {
    return std::format("{} points, {:.2f} % known, {} wrong by more than 1e-2 px ({} sheets), the largest error {:.2e} px", found.points,
                       100.0 * static_cast<double>(found.known) / static_cast<double>(found.points), found.wrong, found.sheets_wrong, found.largest);
  };
  const int frames = 600;
  const Found found = run(deck, frames, false, false);
  const bool real = overlap.begin != nullptr && overlap.calls >= static_cast<size_t>(frames - 1) * deck.size() && overlap.refused == 0;
  Check(found.wrong == 0 && found.known == found.points && real, "T-OVER 24 cloths, 16 sails and 24 ropes a frame, pairs of equals 0.3 m apart",
        std::format("{} frames, {}; NVIDIA's overlap {}: {} calls, {} refused", frames, tell(found), (overlap.begin != nullptr ? "there" : "not there"), overlap.calls, overlap.refused));
  const Found stale = run(deck, 200, true, false);
  Check(stale.wrong != 0 || stale.known != stale.points, "CONTROL T-OVER a draw that reads the anchors from before its capture must be wrong", tell(stale));
  const Found open = run(deck, frames, false, true);
  std::printf("     for the record, the overlap left open until the frame's end: %s\n", tell(open).c_str());
  // Equal ones close together: 24 cloths 0.3 m apart in a row and in two rows, eight ropes from one pin.
  std::vector<Sheet> crowd;
  for (size_t index = 0; index < 24; ++index) crowd.push_back({.at = {(0.3 * static_cast<double>(index % 12)) - 2.0, 1.0, 0.3 * static_cast<double>(index / 12)}});
  std::vector<Sheet> pin;
  for (size_t index = 0; index < 8; ++index) {
    const double turn = std::numbers::pi * static_cast<double>(index) / 4.0;
    pin.push_back({.kind = 2, .at = {0.0, 4.0, 0.0}, .along = {3.0 * std::cos(turn), -3.0, 3.0 * std::sin(turn)}});
  }
  std::vector<Sheet> wide;
  for (size_t index = 0; index < 24; ++index) wide.push_back({.at = {(0.6 * static_cast<double>(index % 12)) - 2.0, 1.0, 0.6 * static_cast<double>(index / 12)}});
  // Cloths have no widening: those from one pin have the same first point to the bit (the ropes' widened ones differ), each sways by itself.
  // Four: fewer than a cell's slots, so the rival rule answers, not the full cell (eight fill it).
  const std::vector<Sheet> cloth_pin(4, Sheet{.at = {0.0, 4.0, 0.0}});
  const std::vector<Sheet> rope_pin(pin.begin(), pin.begin() + 4);
  // More equal meshes than a cell's PLACEMENT_SLOTS (8) in a cell and its reach (2 m), and sheets that share their first point: none takes
  // another one's past (ruling V22; the crowded cloths and the eight ropes failed before it, result.md V18); those that cannot be told apart
  // are not known (motion_past.hlsli MotionDeformedPast: a full cell, a rival with another point), the share printed. CONTROLS, today's code
  // a part at a time: the look-up as before (the nearest within the reach: the crowded cloths), the capture's key without the draw's slot
  // (the cloths from one pin share one record).
  const std::vector<Sheet> one_row(crowd.begin(), crowd.begin() + 12);
  // The first three: the controls'.
  const std::vector<std::pair<std::string, const std::vector<Sheet>*>> close_cases = {
      {"24 equal cloths 0.3 m apart in two rows", &crowd}, {"four equal cloths from one pin", &cloth_pin}, {"four equal ropes from one pin", &rope_pin},
      {"eight equal ropes from one pin", &pin}, {"12 equal cloths 0.3 m apart in one row", &one_row}, {"24 equal cloths 0.6 m apart in two rows", &wide}};
  for (const auto& [name, sheets] : close_cases) {
    const Found close_found = run(*sheets, 120, false, false);
    Check(close_found.wrong == 0, "T-OVER " + name + ", no other one's past", tell(close_found));
  }
  // The case each control must make wrong.
  const std::array<std::tuple<std::string, Change, size_t>, 2> controls = {{
      {"the capture's key without the draw's slot", {"  key = (key ^ (motion_unit.w * 0x9E3779B9u)) | 1u;", ""}, 1},
      {"the deformed look-up as before", {"MotionSetKnown(MotionDeformedPast(vertex, previous_world));", "MotionSetKnown(MotionPreviousDeformed(vertex, previous_world));"}, 0},
  }};
  for (const auto& [name, change, guarded] : controls) {
    hosts = make_hosts({change});
    std::string told;
    size_t wrong = 0;
    for (size_t at = 0; at < 3; ++at) {
      const Found control_found = run(*close_cases[at].second, 120, false, false);
      told += std::format("{}{}: {}", (told.empty() ? "" : "; "), close_cases[at].first, tell(control_found));
      wrong += (at == guarded ? control_found.wrong : size_t{0});
    }
    Check(wrong != 0, "CONTROL T-OVER " + name + " must give " + close_cases[guarded].first + " another one's past", told);
  }
}

// ----------------------------------------------------------------------------------------------------------------- T-CAM

static void TestCamera() {
  enum class Holds { NOW, BEFORE };
  struct Step {
    std::string name;
    Holds holds = Holds::BEFORE;
    bool gap = false;
    bool cut = false;
  };
  const std::vector<Step> steps = {{"the first frame", Holds::NOW}, {"the next"}, {"the next"}, {"after a gap", Holds::NOW, true}, {"the next"}, {"a cut", Holds::NOW, false, true}, {"the next"}};
  Host host = MakeHost(RIGID_SM3, true, true);
  Start(&host, RIGID_SM3);
  const auto quad = Quad(host.vertex_stride, 0.5f);
  const auto vertices = MakeBuffer(static_cast<UINT>(quad.size() * 4), D3D11_BIND_VERTEX_BUFFER, quad.data());
  const Rows rows = At(1.0, 1.0, 0.0);
  const auto instances = MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER, &rows);
  const std::vector<uint8_t> theirs(256, 0x5A);
  const auto game_b11 = MakeBuffer(static_cast<UINT>(theirs.size()), D3D11_BIND_CONSTANT_BUFFER, theirs.data());
  const auto bound = [] {
    ComPtr<ID3D11Buffer> buffer;
    context->VSGetConstantBuffers(om::internal::CAMERA_SLOT, 1, buffer.GetAddressOf());
    return buffer;
  };
  camera_jitters = true;
  bool held = true;
  bool given_back = true;
  std::string shown;
  for (size_t index = 0; index < steps.size(); ++index) {
    const Step& step = steps[index];
    if (step.gap) ++frame_number;
    const std::vector<uint8_t> last = camera_uploaded;
    BeginFrame(Camera(0.3f * static_cast<float>(index), 1.5f, -20.f), FRAME);
    cut_told = step.cut;
    BindGame(host, vertices.Get(), instances.Get(), depth_less.Get());
    context->VSSetConstantBuffers(om::internal::CAMERA_SLOT, 1, game_b11.GetAddressOf());
    Command command = MakeCommand(host, 6, 1, 0);
    bool draw_again = false;
    Require(om::internal::DrawObjectMotion(command, &draw_again), "the camera's draw");
    context->DrawInstanced(6, 1, 0, 0);
    const auto ours = bound();
    const std::vector<uint8_t> read = (ours && ours != game_b11 ? ReadBuffer(ours.Get(), static_cast<UINT>(camera_uploaded.size())) : std::vector<uint8_t>{});
    const char is = (read == camera_uploaded ? 'n' : (read == last ? 'b' : '-'));
    held = held && is == (step.holds == Holds::NOW ? 'n' : 'b');
    om::internal::RestoreBindings(context.Get());
    given_back = given_back && bound() == game_b11;
    EndFrame();
    shown += std::format("{}{} {}", (shown.empty() ? "" : ", "), step.name, is);
  }
  camera_jitters = false;
  const bool good = held && given_back;
  Check(control_header.empty() ? good : !good, control_header.empty() ? "T-CAM last frame's camera constants at b11" : "CONTROL T-CAM " + control_header + " must fail",
        std::format("b11 holds this frame's b0 (n), last frame's (b): {}; the game's own back each time: {}", shown, given_back));
}

// The tables full: the frame that asks for more objects than there is room for writes none, the next has room.
static void TestFull() {
  Host host = MakeHost(RIGID_SM3, true, true);
  Start(&host, RIGID_SM3);
  std::vector<float> vertex(size_t{host.vertex_stride} / 4 * 3, 0.f);
  const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
  const std::vector<Rows> rows(om::internal::RIGID_RECORDS + 1, At(0.0, 0.0, 10.0));
  const auto instances = MakeBuffer(static_cast<UINT>(rows.size() * sizeof(Rows)), D3D11_BIND_VERTEX_BUFFER, rows.data());
  std::array<bool, 2> drawn = {};
  UINT no_room = 0;
  for (bool& frame_drawn : drawn) {
    BeginFrame(NearCamera(0), FRAME);
    BindGame(host, vertices.Get(), instances.Get(), depth_less.Get());
    Command command = MakeCommand(host, 3, static_cast<UINT>(rows.size()), 0);
    bool draw_again = false;
    frame_drawn = om::internal::DrawObjectMotion(command, &draw_again);
    no_room = std::max(no_room, om::internal::state.objects.past.no_room);
    Require(!draw_again, "a full table asks for no redraw");
    // The records of 65,537 objects at one place: the lists' walk stays bounded, no Resolve of them here.
    om::internal::RestoreBindings(context.Get());
    om::internal::state.objects.past.count = 0;
    EndFrame();
  }
  Check(!drawn[0] && drawn[1] && no_room == rows.size(), "T-WORD a full table: no motion that frame, counted, room in the next", std::format("{} objects without room", no_room));
}

static bool SamePicture(const std::array<std::vector<uint8_t>, 4>& a, const std::array<std::vector<uint8_t>, 4>& b, size_t* differ) {
  *differ = 0;
  for (size_t plane = 0; plane < a.size(); ++plane) {
    for (size_t at = 0; at < a[plane].size(); at += 4) *differ += (std::memcmp(&a[plane][at], &b[plane][at], 4) != 0 ? 1u : 0u);
  }
  return *differ == 0;
}

static void TestPicture() {
  // The picture's first three targets and the depth, of 40 objects turned and moving; `ours`: through the in-draw motion;
  // `prepass`: the game's shader's depth first, the draw with an EQUAL test.
  const auto draw = [](Host* host, const Row& row, bool ours, bool prepass, size_t* written) {
    Start(host, row);
    camera_now = NearCamera(0);
    time_now = 1.f;
    const auto quad = Quad(host->vertex_stride, 0.8f);
    const auto vertices = MakeBuffer(static_cast<UINT>(quad.size() * 4), D3D11_BIND_VERTEX_BUFFER, quad.data());
    std::array<std::vector<uint8_t>, 4> picture;
    for (int frame = 0; frame < 3; ++frame) {
      BeginFrame(NearCamera(frame), FRAME);
      constexpr std::array<float, 4> CLEAR = {};
      for (const auto& view : color_views) context->ClearRenderTargetView(view.Get(), CLEAR.data());
      std::vector<Rows> rows;
      for (int index = 0; index < 40; ++index) {
        rows.push_back(At(((index % 10) * 2.1) - 10.0 + (index % 3 == 0 ? 0.05 * frame : 0.0), (index / 10) * 1.9, (index % 7) * 0.37, 0.3 * index));
      }
      const auto instances = MakeBuffer(static_cast<UINT>(rows.size() * sizeof(Rows)), D3D11_BIND_VERTEX_BUFFER, rows.data());
      const auto count = static_cast<UINT>(rows.size());
      BindGame(*host, vertices.Get(), instances.Get(), depth_less.Get());
      if (prepass) {
        context->PSSetShader(nullptr, nullptr, 0);
        context->DrawInstanced(6, count, 0, 0);
        context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
        context->OMSetDepthStencilState(depth_equal.Get(), 0);
      }
      if (ours) {
        Command command = MakeCommand(*host, 6, count, 0);
        bool draw_again = false;
        Require(om::internal::DrawObjectMotion(command, &draw_again), "a picture's draw");
      }
      context->DrawInstanced(6, count, 0, 0);
      if (ours) EndFrame();
    }
    for (size_t target = 0; target < colors.size(); ++target) picture[target] = ReadTexture(colors[target].Get(), 16);
    picture[3] = ReadTexture(depth_texture.Get(), 4);
    *written = 0;
    for (size_t at = 12; at < picture[0].size(); at += 16) *written += (picture[0][at + 3] != 0 ? 1u : 0u);
    return picture;
  };
  for (const Row& row : {RIGID_SM3, Row{"rigid_sm41", "vs_4_1", 0xD830AD9B}, Row{"rigid_blend_sm3", "vs_4_0", 0xB06CB969}, BANNER}) {
    Host host = MakeHost(row, true, true);
    for (const bool prepass : {false, true}) {
      size_t written = 0;
      size_t differ = 0;
      const auto game = draw(&host, row, false, prepass, &written);
      const auto ours = draw(&host, row, true, prepass, &written);
      const bool same = SamePicture(game, ours, &differ);
      Check(same && written > 10000, std::format("T-PIC {}{}", row.name, (prepass ? ", the game's depth first, EQUAL" : "")),
            std::format("{} values differ, {} pixels drawn", differ, written));
    }
  }
  Host changed = MakeHost(RIGID_SM3, true, true, {{"  draw_o0 = o0.xyzw;", "  draw_o0 = float4(o0.xy, asfloat(asuint(o0.z) + 2u), o0.w);"}});
  size_t written = 0;
  size_t differ = 0;
  const auto game = draw(&changed, RIGID_SM3, false, true, &written);
  const auto ours = draw(&changed, RIGID_SM3, true, true, &written);
  const bool same = SamePicture(game, ours, &differ);
  Check(!same, "CONTROL T-PIC an output off by its last bits must fail", std::format("{} values differ", differ));
}

static void TestDump() {
  namespace dump = twattila::pass_dump::internal;
  Host host = MakeHost(RIGID_SM3, true, true);
  const auto quad = Quad(host.vertex_stride, 0.5f);
  const auto vertices = MakeBuffer(static_cast<UINT>(quad.size() * 4), D3D11_BIND_VERTEX_BUFFER, quad.data());
  std::array<char, MAX_PATH> exe = {};
  GetModuleFileNameA(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
  const std::filesystem::path folder = std::filesystem::path(exe.data()).parent_path() / "dumped";
  std::error_code ignored;
  std::filesystem::remove_all(folder, ignored);
  dump::Start(folder);
  {
    const std::unique_lock lock(dump::state.mutex);
    dump::state.shaders[reinterpret_cast<uintptr_t>(host.game_shader.Get())] = host.game_code;
    dump::state.shaders[reinterpret_cast<uintptr_t>(game_pixel_shader.Get())] = game_pixel_code;
  }
  dump::Present(context.Get());
  // Four frames of four objects of one material, the last one dumped as `label` (null: none).
  const auto run = [&](const char* label, std::vector<Texel>* motions) {
    Start(&host, RIGID_SM3, true);
    camera_now = Camera(0.f, 1.5f, -20.f);
    time_now = 1.f;
    for (int frame = 0; frame < 4; ++frame) {
      if (frame == 3 && label != nullptr) {
        {
          const std::unique_lock lock(dump::state.mutex);
          dump::Arm(std::format("1 {} draws", label));
        }
        dump::Present(context.Get());
        Require(dump::tracking.load(), "a draws frame");
      }
      BeginFrame(Camera(0.01f * static_cast<float>(frame), 1.5f, -20.f), FRAME);
      constexpr std::array<float, 4> CLEAR = {};
      for (const auto& view : color_views) context->ClearRenderTargetView(view.Get(), CLEAR.data());
      std::array<ComPtr<ID3D11Buffer>, 4> instances;
      std::vector<std::array<double, 2>> pixels;
      for (size_t draw = 0; draw < instances.size(); ++draw) {
        const auto place = static_cast<double>(draw);
        const std::array<Rows, 2> rows = {At(-6.1 + place, 1.0, 0.0), At(1.1 + place + (0.04 * frame), 1.0, 0.0)};
        for (const double x : {-6.1 + place, 1.1 + place + (0.04 * frame)}) {
          for (const double off : {-0.2, 0.1, 0.3}) pixels.push_back(PixelOf(x + off, 1.0 + (off * 0.5), 0.1, camera_now));
        }
        instances[draw] = MakeBuffer(sizeof(rows), D3D11_BIND_VERTEX_BUFFER, rows.data());
        if (draw == 0) {
          BindGame(host, vertices.Get(), instances[draw].Get(), depth_less.Get());
        } else {
          // The next object of the same material: the game binds its own instances alone.
          constexpr UINT STRIDE = sizeof(Rows);
          constexpr UINT OFFSET = 0;
          context->IASetVertexBuffers(1, 1, instances[draw].GetAddressOf(), &STRIDE, &OFFSET);
        }
        if (dump::tracking.load()) {
          {
            const std::unique_lock lock(dump::state.mutex);
            dump::state.draw = R"({"kind":"draw","vertex_count":6,"instance_count":2,"first_vertex":0,"first_instance":0})";
          }
          dump::DrawEvent(context.Get(), "draw");
        }
        Command command = MakeCommand(host, 6, 2, 0);
        om::internal::active.store(true);
        om::internal::OnMovingDraw.operator()<void>(command);
        om::internal::active.store(false);
        context->DrawInstanced(6, 2, 0, 0);
      }
      om::internal::RestoreBindings(context.Get());
      EndFrame();
      if (frame == 3) {
        *motions = ReadWordsAt(pixels);
      }
    }
    std::array<std::vector<uint8_t>, 4> picture;
    for (size_t target = 0; target < colors.size(); ++target) picture[target] = ReadTexture(colors[target].Get(), 16);
    picture[3] = ReadTexture(depth_texture.Get(), 4);
    for (int present = 0; present < 3; ++present) dump::Present(context.Get());
    return picture;
  };
  std::vector<Texel> plain_motions;
  std::vector<Texel> motions;
  const auto plain = run(nullptr, &plain_motions);
  dump::restore_game_state = om::internal::RestoreBindings;
  const auto dumped = run("game", &motions);
  dump::restore_game_state = nullptr;
  std::vector<Texel> unused;
  run("ours", &unused);
  // The game's clock around a take: per present its rate then, and which presents were recorded.
  static uint32_t clock_rate;
  static uint64_t clock_set_at;
  static int clock_calls;
  static int clock_on;  // presents that ended with it held
  const auto clock_take = [&](bool has_clock, const char* text, uint64_t trace, int presents) {
    clock_rate = 0;
    clock_set_at = 0;
    clock_calls = 0;
    clock_on = 0;
    dump::constant_frame_rate = (!has_clock ? nullptr : +[](uint32_t rate) {
      clock_rate = rate;
      clock_set_at = (rate != 0 ? dump::state.presents : clock_set_at);
      ++clock_calls;
      return true;
    });
    const uint64_t asked = dump::state.presents;
    {
      const std::unique_lock lock(dump::state.mutex);
      dump::Arm(text);
    }
    std::vector<uint64_t> recorded;
    bool held = true;  // at every recorded frame, and at its reading
    for (int present = 0; present < presents; ++present) {
      held = held && (dump::state.finishing == nullptr || clock_rate == 60);
      dump::Present(context.Get());
      held = held && (!twattila::pass_dump::Recording() || clock_rate == 60);
      clock_on += (clock_rate != 0 ? 1 : 0);
      if (twattila::pass_dump::Recording()) {
        recorded.push_back(dump::state.presents);
        const twattila::pass_dump::Pass pass(context.Get(), "clock.pass");
      }
      twattila::pass_dump::TraceFrame(++trace);
    }
    twattila::pass_dump::TraceFrame(0);
    dump::constant_frame_rate = nullptr;
    dump::state.clock_held = false;
    const bool in_a_row = recorded.size() == 2 && recorded[1] == recorded[0] + 1;
    return std::tuple{held && clock_calls == 2 && clock_rate == 0, in_a_row, (in_a_row ? recorded[0] - clock_set_at : 0),
                      (in_a_row ? recorded[0] - asked : 0)};
  };
  {
    // Asked 150 frames ahead at the ray tracing's frame 1000; the first present after it starts the frame 1001.
    const auto [held, in_a_row, lead, start] = clock_take(true, "2 clock draws @1150", 1000, 200);
    Check(held && in_a_row && lead == 16 && start == 150, "T-DUMP the clock steps alike 16 presents before a pair until it is read",
          std::format("held {}, in a row {}, {} presents before, the pair at present {}", held, in_a_row, lead, start));
    const auto [now_held, now_in_a_row, now_lead, now_start] = clock_take(true, "2 clock draws", 1000, 40);
    Check(now_held && now_in_a_row && now_lead == 16 && now_start == 17, "T-DUMP a pair asked at once waits for the clock",
          std::format("held {}, in a row {}, {} presents before, the pair at present {}", now_held, now_in_a_row, now_lead, now_start));
    clock_take(true, "8 clock @1150", 1000, 170);
    Check(clock_calls == 2 && clock_rate == 0 && clock_on == 25 && !twattila::pass_dump::Recording(), "T-DUMP the clock alone: held 16 presents before, over 8 frames and one more, nothing copied",
          std::format("{} calls, held over {} presents", clock_calls, clock_on));
    const auto [none_held, none_in_a_row, none_lead, none_start] = clock_take(false, "2 clock draws", 1000, 40);
    Check(!none_held && none_in_a_row && none_start == 1, "CONTROL T-DUMP without a clock: the pair at once, no clock held",
          std::format("held {}, in a row {}, the pair at present {}", none_held, none_in_a_row, none_start));
  }
  Check(dump::Stop(60000), "T-DUMP the dump's worker ended");
  size_t differ = 0;
  size_t drawn = 0;
  for (size_t at = 12; at < plain[0].size(); at += 16) drawn += (plain[0][at + 3] != 0 ? 1u : 0u);
  const bool same = SamePicture(plain, dumped, &differ);
  size_t moved = 0;
  size_t apart = 0;
  for (size_t index = 0; index < motions.size(); ++index) {
    const Texel& a = plain_motions[index];
    const Texel& b = motions[index];
    moved += (a.word != 0 ? 1u : 0u);
    apart += (a.word != b.word || a.x != b.x || a.y != b.y ? 1u : 0u);
  }
  Check(same && drawn > 10000 && moved != 0 && apart == 0, "T-DUMP the dumped frame's picture, depth and motions are the plain one's",
        std::format("{} values differ, {} pixels drawn, {} of {} motions apart, {} there", differ, drawn, apart, motions.size(), moved));
  // The manifest's draw events, their shaders that are not the game's, their targets in the motion's slots.
  const auto lost = [&](const char* label) {
    size_t events = 0;
    size_t shaders = 0;
    size_t targets = 0;
    for (const auto& frame : std::filesystem::directory_iterator(folder / label, ignored)) {
      if (!std::filesystem::exists(frame.path() / "done.txt")) continue;
      std::ifstream file(frame.path() / "manifest.json", std::ios::binary);
      const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      const auto count = [&](std::string_view word) {
        size_t found = 0;
        for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) ++found;
        return found;
      };
      events += count(R"("name":"draw")");
      shaders += count(R"("shader":-2)");
      for (size_t at = text.find(R"("rtv":[)"); at != std::string::npos; at = text.find(R"("rtv":[)", at + 1)) {
        const std::string slots = text.substr(at, text.find(R"("dsv")", at) - at);
        const auto holds = [&](const char* slot) { return slots.find(slot) != std::string::npos; };
        targets += (holds("[[0,") && !holds("[6,") && !holds("[7,") ? 0u : 1u);
      }
    }
    return std::array{events, shaders, targets};
  };
  const auto [events, shaders, targets] = lost("game");
  const auto [control_events, control_shaders, control_targets] = lost("ours");
  Check(events == 4 && shaders == 0 && targets == 0, "T-DUMP every event has the game's own shaders and targets",
        std::format("{} events, {} shaders and {} events' targets that are not the game's", events, shaders, targets));
  Check(control_events == 4 && control_shaders != 0 && control_targets != 0, "CONTROL T-DUMP without restore_game_state must fail",
        std::format("{} events, {} shaders and {} events' targets not the game's", control_events, control_shaders, control_targets));
  std::filesystem::remove_all(folder, ignored);
}

// The seven other games' form: a row without an in-draw version, its redraws counted over a stand, a move and a stop. `motions`: the x motion at the
// mover's middle, frame by frame; `behind`: a wide blended plane of the row before it, without a depth write, moving the other way; `solid_from`: the
// mover itself writes no depth before that frame.
static void TestOldHost() {
  const D3D11_DEPTH_STENCIL_DESC no_write_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
  ComPtr<ID3D11DepthStencilState> depth_no_write;
  Require(SUCCEEDED(device->CreateDepthStencilState(&no_write_desc, depth_no_write.GetAddressOf())), "a depth state");
  const auto redraws = [&](Host* host, int* drawn_again, std::vector<float>* motions, bool behind, int solid_from = 0) {
    Start(host, RIGID_SM3);
    const auto quad = Quad(host->vertex_stride, 0.5f);
    // Every run from the same place in the meshes' sampling (every RIGID_SAMPLE_PERIOD frames), so that two runs find the move in the same frame.
    frame_number += om::internal::RIGID_SAMPLE_PERIOD - (frame_number % om::internal::RIGID_SAMPLE_PERIOD);
    const auto vertices = MakeBuffer(static_cast<UINT>(quad.size() * 4), D3D11_BIND_VERTEX_BUFFER, quad.data());
    const auto wide = Quad(host->vertex_stride, 3.f);
    const auto wide_vertices = MakeBuffer(static_cast<UINT>(wide.size() * 4), D3D11_BIND_VERTEX_BUFFER, wide.data());
    // A redraw shades pixels (its records are points without a pixel shader).
    constexpr D3D11_QUERY_DESC STATISTICS = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
    ComPtr<ID3D11Query> statistics;
    Require(SUCCEEDED(device->CreateQuery(&STATISTICS, statistics.GetAddressOf())), "a query");
    std::string made;
    for (int frame = 0; frame < 120; ++frame) {
      BeginFrame(NearCamera(0), FRAME);
      const Rows rows = At(0.05 * std::clamp(frame - 33, 0, 50), 1.0, 0.0);
      const auto instances = MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER, &rows);
      BindGame(*host, vertices.Get(), instances.Get(), (frame < solid_from ? depth_no_write : depth_less).Get());
      Command command = MakeCommand(*host, 6, 1, 0);
      bool draw_again = false;
      om::internal::DrawObjectMotion(command, &draw_again);
      context->DrawInstanced(6, 1, 0, 0);
      context->Begin(statistics.Get());
      if (draw_again) om::internal::DrawObjectMotion(command, nullptr);
      context->End(statistics.Get());
      D3D11_QUERY_DATA_PIPELINE_STATISTICS counted = {};
      while (context->GetData(statistics.Get(), &counted, sizeof(counted), 0) == S_FALSE) {}
      *drawn_again += (counted.PSInvocations != 0 ? 1 : 0);
      if (behind) {
        const Rows front = At(2.25 - (0.05 * std::clamp(frame - 33, 0, 50)), 1.0, -2.0);
        const auto front_instance = MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER, &front);
        BindGame(*host, wide_vertices.Get(), front_instance.Get(), depth_no_write.Get());
        Command pass = MakeCommand(*host, 6, 1, 0, 1);
        bool pass_again = false;
        om::internal::DrawObjectMotion(pass, &pass_again);
        context->DrawInstanced(6, 1, 0, 0);
        if (pass_again) om::internal::DrawObjectMotion(pass, nullptr);
      }
      EndFrame();
      const Texel texel = ReadWordsAt({PixelOf(rows[3], 1.0, 0.0, camera_now)})[0];
      made += static_cast<char>('0' + texel.word);
      motions->push_back(texel.x);
    }
    return made;
  };
  Host host = MakeHost(RIGID_SM3, false, false);
  int before_count = 0;
  std::vector<float> before_motions;
  const std::string before = redraws(&host, &before_count, &before_motions, false);
  {
    // Solid from frame 80 on (it moves from 34 to 83, its sampling frames lie between): none of its own before, known in its first solid frame.
    constexpr int SOLID_FROM = 80;
    int count = 0;
    std::vector<float> motions;
    const std::string words = redraws(&host, &count, &motions, false, SOLID_FROM);
    const bool known = words.find_first_not_of('0') == SOLID_FROM && words.find_first_not_of('2', SOLID_FROM) == std::string::npos
                       && std::abs(motions[SOLID_FROM] - before_motions[SOLID_FROM]) <= 0.0625f && motions[SOLID_FROM] != 0.f;
    if (control_header == "see_through_unrecorded") {
      Check(!known, "CONTROL T-OLD a see-through mover that is not recorded must fail once it is solid", "words " + words);
      return;
    }
    if (control_header.empty()) {
      Check(known, "T-OLD a mover that writes no depth has no motion of its own, and its whole motion in its first solid frame", "words " + words);
    }
  }
  {
    int count = 0;
    std::vector<float> motions;
    const std::string words = redraws(&host, &count, &motions, true);
    float largest = 0.f;
    for (size_t frame = 0; frame < motions.size(); ++frame) largest = std::max(largest, std::abs(motions[frame] - before_motions[frame]));
    const bool kept = words == before && largest <= 0.0625f && *std::ranges::max_element(before_motions, {}, [](float x) { return std::abs(x); }) != 0.f;
    if (control_header == "see_through_redrawn") {
      Check(!kept, "CONTROL T-OLD a pass without a depth write drawn again over the mover must fail", std::format("the largest difference {:.3f} px, words {}", largest, words));
      return;
    }
    Check(kept, "T-OLD a mover behind a moving pass that writes no depth keeps its redraw's word and motion", std::format("the largest difference {:.3f} px (bar 0.0625), words {}", largest, words));
  }
  // Standing (33 frames): none. A sampling frame ((frame + mesh key) % 32 < 2) finds the move (50 frames of it), its flags
  // come back a few frames later, then every frame for 600, through the stop too.
  const size_t first = before.find('2');
  const bool good = first != std::string::npos && first > 33 && before.find_first_not_of('0') == first && before.find('0', first) == std::string::npos
                    && before.find('1') == std::string::npos;
  Check(good && before_count == std::ranges::count(before, '2'), "T-OLD a host without past_compute_shader draws a rigid row again only once it was seen moving",
        std::format("{} redraws, words {}", before_count, before));
  Host past = MakeHost(RIGID_SM3, true, false);
  int after_count = 0;
  std::vector<float> after_motions;
  const std::string after = redraws(&past, &after_count, &after_motions, false);
  Check(after_count != before_count, "CONTROL T-OLD past_compute_shader set for it: the count must change (with the word nothing is drawn again: ruling V32)",
        std::format("{} redraws, words {}", after_count, after));
}

// Another API's command list in the same process (the frame generation's swap chain): nothing read from it, nothing let go.
static void TestOtherApi() {
  struct OtherDevice : mock::Device {
    reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d12; }
  };
  OtherDevice other_device;
  mock::CommandList other;
  other.owner = &other_device;
  int nothing = 0;
  other.native.Attach(reinterpret_cast<ID3D11DeviceContext*>(&nothing));  // never called
  om::internal::targets_kept.store(true);
  const std::array<reshade::api::resource_view, 8> views = {};
  om::internal::OnBindRenderTargets(&other, 8, views.data(), {0});
  const bool good = om::internal::NativeContext(&other) == nullptr && om::internal::targets_kept.load();
  other.native.Detach();
  om::internal::targets_kept.store(false);
  Check(good, "S5 a D3D12 command list is not taken for the game's context");
}

// ---------------------------------------------------------------------------------------------------------------- T-KEPT

// The camera of the main view's draws (T-KEPT's host view answers for it alone: a mirror's has no motion of its own).
static ID3D11Buffer* main_camera = nullptr;

static uint64_t Digest(const std::vector<uint8_t>& bytes) {
  uint64_t digest = 0xCBF29CE484222325ull;
  for (size_t at = 0; at + 8 <= bytes.size(); at += 8) {
    uint64_t word = 0;
    std::memcpy(&word, &bytes[at], sizeof(word));
    digest = (digest ^ word) * 0x100000001B3ull;
  }
  return digest;
}

static void TestKept() {
  enum Kind : size_t { UNITS, RIGID, WIND, DRAPED, SEA, KINDS };
  constexpr std::array<const Row*, KINDS> ROWS = {&SOLDIER, &RIGID_SM3, &LEAF, &CLOTH, &OCEAN};
  constexpr size_t MOST = 40;  // draws a frame
  constexpr int FRAMES = 6;
  constexpr UINT PAGE = 256;
  constexpr UINT VERTICES = 3;
  std::vector<Host> hosts;
  for (const Row* row : ROWS) hosts.push_back(MakeHost(*row, true, true));
  using Stage = reshade::api::shader_stage;
  using Type = reshade::api::descriptor_type;
  // What a run of the frames wrote, and how the kept slots did.
  struct Seen {
    std::vector<std::vector<uint8_t>> motions;  // a frame's draws' MOTION0 / MOTION1
    std::vector<std::array<uint64_t, 6>> targets;  // a frame's motion, its depth, the picture's three targets and depth
    size_t draws = 0;
    size_t in_draw = 0;
    size_t known = 0;  // slots taken as known, over the draws
    size_t wrong = 0;  // of them, holding something else
    size_t lost = 0;   // of the game's buffers and views at our slots, over the draws
    size_t written = 0;  // pixels with a motion of their own
    size_t reused = 0;   // cameras made at the address of one still known
  };
  // `kept`: as the add-on draws; else every slot read again before each draw.
  const auto run = [&](bool kept) {
    std::vector<om::MotionShader> rows;
    for (size_t kind = KINDS; kind-- > 0;) {
      Start(&hosts[kind], *ROWS[kind]);
      rows.insert(rows.begin(), hosts[kind].rows[0]);
    }
    om::Shaders shaders = om::internal::state.shaders;
    shaders.shaders = rows;
    shaders.unit_records_compute_shader = hosts[UNITS].unit_records_code;
    shaders.capture_pixel_shader = hosts[DRAPED].capture_code;
    // As the add-on installs it: the game's calls below reach what it registered.
    om::Install(shaders, [](ID3D11Buffer* camera, om::View* view) { return camera == main_camera && MakeView(camera, view); });
    frame_number = 1000;
    camera_now = Camera(-0.05f, 1.5f, -20.f);
    time_now = 1.f;
    // A thing a draw: its own vertices and its instance's rows.
    std::array<ComPtr<ID3D11Buffer>, MOST> vertices;
    std::array<ComPtr<ID3D11Buffer>, MOST> instances;
    size_t largest = 0;
    for (const Host& host : hosts) largest = std::max<size_t>(largest, host.vertex_stride);
    for (size_t index = 0; index < MOST; ++index) {
      vertices[index] = MakeBuffer(static_cast<UINT>(largest * VERTICES), D3D11_BIND_VERTEX_BUFFER);
      instances[index] = MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER);
    }
    // The soldiers' two pages of bones and the ocean's four textures; a stray one of the game's; its own constants at our slots.
    struct Page {
      ComPtr<ID3D11Texture2D> texture;
      ComPtr<ID3D11ShaderResourceView> view;
      ComPtr<ID3D11RenderTargetView> target;
      ComPtr<ID3D11UnorderedAccessView> output;
    };
    std::array<Page, 7> pages;
    for (Page& page : pages) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = PAGE, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {1, 0},
                                         .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS};
      Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, page.texture.GetAddressOf()))
                  && SUCCEEDED(device->CreateShaderResourceView(page.texture.Get(), nullptr, page.view.GetAddressOf()))
                  && SUCCEEDED(device->CreateRenderTargetView(page.texture.Get(), nullptr, page.target.GetAddressOf()))
                  && SUCCEEDED(device->CreateUnorderedAccessView(page.texture.Get(), nullptr, page.output.GetAddressOf())), "a page");
    }
    const auto& stray = pages[6];
    std::array<float, 256> strange = {};
    strange.fill(3.7f);
    const auto game_constants = MakeBuffer(sizeof(strange), D3D11_BIND_CONSTANT_BUFFER, strange.data());
    const auto mirror_camera = MakeBuffer(36 * 16, D3D11_BIND_CONSTANT_BUFFER, strange.data());
    const auto motion = MakeBuffer(32, D3D11_BIND_STREAM_OUTPUT);
    const auto motions = MakeBuffer(32 * MOST, D3D11_BIND_VERTEX_BUFFER);
    Seen seen;
    // The game's own at the slots that ours take too (b11, b12, t9-t23), as last set by it or, natively, for it.
    std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> game_buffers = {};
    std::array<ID3D11ShaderResourceView*, 32> game_views = {};
    // Each of them must be bound now, or be what is put back for ours that is. Two cases are not made here, as they lose a view of the
    // game's with every slot read again too: under a null of ours (the ocean's slots without a texture, t16-t23: no vertex shader of the
    // games with an ocean's row reads t9 or up), and under a view of ours that D3D11 takes off because its table is bound for writing:
    // by the game (it cannot), or by a frame's first rigid draw (BeginPasts, t14 and t15) with nothing but moving draws since one past
    // the last frame's end.
    const auto count_lost = [&] {
      const auto& kept_bindings = om::internal::state.in_draw;
      const bool ours = om::internal::bindings_kept.load();
      for (const auto& [slot, our, game] : {std::tuple{om::internal::CAMERA_SLOT, kept_bindings.our_vs_camera.Get(), kept_bindings.vs_camera.Get()},
                                            std::tuple{om::internal::MOTION_SLOT, kept_bindings.our_vs_constants.Get(), kept_bindings.vs_constants.Get()}}) {
        ComPtr<ID3D11Buffer> bound;
        context->VSGetConstantBuffers(slot, 1, bound.GetAddressOf());
        seen.lost += ((ours && bound && bound.Get() == our ? game : bound.Get()) != game_buffers[slot] ? 1u : 0u);
      }
      for (UINT slot = 0; slot < om::internal::MOTION_VIEWS; ++slot) {
        ComPtr<ID3D11ShaderResourceView> bound;
        context->VSGetShaderResources(om::internal::DEFORMED_SRV_SLOT + slot, 1, bound.GetAddressOf());
        const auto* game = (ours && bound && bound == kept_bindings.our_views[slot] ? kept_bindings.motion_views[slot] : bound).Get();
        seen.lost += (game != game_views[om::internal::DEFORMED_SRV_SLOT + slot] ? 1u : 0u);
      }
    };
    // The game's calls: made, then told as ReShade tells them.
    const auto tell = [](Stage stages, Type type, UINT first, UINT count) {
      const reshade::api::descriptor_table_update update = {.binding = first, .count = count, .type = type};
      Raise<reshade::addon_event::push_descriptors>(&cmd_list, stages, reshade::api::pipeline_layout{}, 0u, update);
    };
    const auto set_buffer = [&](UINT slot, ID3D11Buffer* buffer) {
      game_buffers[slot] = buffer;
      context->VSSetConstantBuffers(slot, 1, &buffer);
      tell(Stage::vertex, Type::constant_buffer, slot, 1);
    };
    const auto set_views = [&](UINT slot, const std::vector<ID3D11ShaderResourceView*>& views) {
      std::ranges::copy(views, game_views.begin() + slot);
      context->VSSetShaderResources(slot, static_cast<UINT>(views.size()), views.data());
      tell(Stage::vertex, Type::shader_resource_view, slot, static_cast<UINT>(views.size()));
    };
    const auto tell_targets = [](const std::vector<ID3D11RenderTargetView*>& targets) {
      std::vector<reshade::api::resource_view> handles;
      for (auto* target : targets) handles.push_back({reinterpret_cast<uint64_t>(target)});
      Raise<reshade::addon_event::bind_render_targets_and_depth_stencil>(&cmd_list, static_cast<uint32_t>(handles.size()), handles.data(), reshade::api::resource_view{});
    };
    // A buffer the add-on's own code sets at b12 without a call of the game's: from then on it stands for the game's.
    const auto set_natively = [&] {
      game_buffers[om::internal::MOTION_SLOT] = game_constants.Get();
      context->VSSetConstantBuffers(om::internal::MOTION_SLOT, 1, game_constants.GetAddressOf());
    };
    const auto bind_all = [&](size_t kind, size_t index) {
      BindGame(hosts[kind], vertices[index].Get(), instances[index].Get(), depth_less.Get());
      tell(Stage::vertex, Type::constant_buffer, 0, 4);
      tell_targets({color_views[0].Get(), color_views[1].Get(), color_views[2].Get()});
    };
    const auto count_known = [] {
      const auto known = om::internal::KnownSlots(context.Get());
      return static_cast<size_t>(std::popcount(known.views) + std::popcount(known.buffers));
    };
    size_t index = 0;
    size_t bound = KINDS;
    // The next thing, of `kind`: the state of its kind set where another's is bound, its vertices, the add-on's part, the game's draw.
    const auto draw = [&](size_t kind) {
      const Host& host = hosts[kind];
      if (bound != kind) {
        const std::array<ID3D11Buffer*, 4> constants = {camera_constants.Get(), (kind == WIND ? wind_constants : other_constants).Get(),
                                                        (kind == UNITS ? animation_constants : other_constants).Get(), other_constants.Get()};
        context->IASetInputLayout(host.layout.Get());
        context->VSSetShader(host.game_shader.Get(), nullptr, 0);
        context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
        context->VSSetConstantBuffers(0, 4, constants.data());
        tell(Stage::vertex, Type::constant_buffer, 0, 4);
        bound = kind;
      }
      const std::array<ID3D11Buffer*, 2> buffers = {vertices[index].Get(), instances[index].Get()};
      const std::array<UINT, 2> strides = {host.vertex_stride, sizeof(Rows)};
      constexpr std::array<UINT, 2> OFFSETS = {};
      context->IASetVertexBuffers(0, 2, buffers.data(), strides.data(), OFFSETS.data());
      if (!kept) {
        om::internal::kept_views.store(0);
        om::internal::kept_buffers.store(0);
      }
      seen.known += count_known();
      seen.wrong += om::internal::WrongKeptSlots(context.Get());
      Command command = MakeCommand(host, VERTICES, 1, 0, static_cast<UINT>(index));
      command.callback_data = &rows[kind];
      bool draw_again = false;
      const bool drawn = om::internal::DrawObjectMotion(command, &draw_again);
      ++seen.draws;
      if (drawn) {
        ++seen.in_draw;
        StreamPoints(host.motions_out.Get(), motion.Get(), 1, 0);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = 32, .bottom = 1, .back = 1};
        context->CopySubresourceRegion(motions.Get(), 0, static_cast<UINT>(index * 32), 0, 0, motion.Get(), 0, &box);
      } else {
        om::internal::RestoreBindings(context.Get());  // OnMovingDraw
      }
      count_lost();
      context->DrawInstanced(VERTICES, 1, 0, 0);
      ++index;
    };
    // The bones a page holds: the identity, moved aside by the frame (the second page further).
    const auto pack = [&](size_t page, double aside) {
      om::FlushUnitRecords();
      om::internal::OnTextureWritten(reinterpret_cast<uint64_t>(pages[page].texture.Get()));
      std::vector<std::array<float, 4>> texels(size_t{PAGE} * 4);
      for (size_t texel = 0; texel < texels.size(); ++texel) {
        texels[texel][texel % 3] = 1.f;
        texels[texel][3] = (texel % 3 == 0 ? static_cast<float>(aside) : 0.f);
      }
      context->UpdateSubresource(pages[page].texture.Get(), 0, nullptr, texels.data(), PAGE * 16, 0);
    };
    om::SetActive(true);
    for (int frame = 0; frame < FRAMES; ++frame) {
      BeginFrame(Camera(0.05f * static_cast<float>(frame), 1.5f, -20.f), 0.1f);
      main_camera = camera_constants.Get();
      constexpr std::array<float, 4> CLEAR = {};
      for (const auto& view : color_views) context->ClearRenderTargetView(view.Get(), CLEAR.data());
      context->UpdateSubresource(motions.Get(), 0, nullptr, std::vector<UINT>(MOST * 8).data(), 0, 0);
      // Every thing walks 0.05 m a frame, its place along the row its own: whichever kind draws it finds its rows.
      for (size_t thing = 0; thing < MOST; ++thing) {
        const Rows placed = At(-9.0 + (static_cast<double>(thing % 20) * 0.95) + (0.05 * frame), 0.4 + (1.6 * static_cast<double>(thing / 20)), 0.0);
        context->UpdateSubresource(instances[thing].Get(), 0, nullptr, placed.data(), 0, 0);
      }
      const auto fill = [&](size_t kind, size_t thing) {
        const Host& host = hosts[kind];
        std::vector<float> vertex(largest / 4 * VERTICES);
        for (size_t at = 0; at < vertex.size(); ++at) vertex[at] = 0.3f + (0.1f * static_cast<float>(at % 4));
        const Rows placed = At(-9.0 + (static_cast<double>(thing % 20) * 0.95) + (0.05 * frame), 0.4 + (1.6 * static_cast<double>(thing / 20)), 0.0);
        for (size_t of = 0; of < VERTICES; ++of) {
          const auto value = [&](const std::string& semantic) { return &vertex[((of * host.vertex_stride) + host.vertex_offsets.at(semantic)) / 4]; };
          value("POSITION0")[0] = (of == 1 ? 0.8f : 0.f) + (kind == DRAPED ? placed[3] : 0.f);
          value("POSITION0")[1] = (of == 2 ? 1.2f : 0.f) + (kind == DRAPED ? placed[7] : 0.f);
          value("POSITION0")[3] = 1.f;
          if (kind == UNITS) {
            for (size_t at = 0; at < 3; ++at) std::copy_n(placed.begin() + static_cast<std::ptrdiff_t>(at * 4), 4, value("TEXCOORD" + std::to_string(at)));
            std::fill_n(value("TEXCOORD3"), 4, 0.f);
          }
        }
        context->UpdateSubresource(vertices[thing].Get(), 0, nullptr, vertex.data(), 0, 0);
      };
      // The kinds in the order the draws below ask for them.
      constexpr std::array<size_t, 36> ORDER = {UNITS, UNITS, UNITS, UNITS, RIGID, RIGID, WIND, WIND, UNITS, UNITS, UNITS, UNITS, UNITS, UNITS, UNITS, UNITS, UNITS, UNITS,
                                                UNITS, UNITS, UNITS, UNITS, DRAPED, DRAPED, UNITS, UNITS, SEA, SEA, UNITS, UNITS, UNITS, UNITS, UNITS, UNITS, UNITS, UNITS};
      for (size_t thing = 0; thing < ORDER.size(); ++thing) fill(ORDER[thing], thing);
      for (size_t slot = 0; slot < 4; ++slot) {
        std::vector<std::array<float, 4>> texels(size_t{PAGE} * 4);
        for (auto& texel : texels) texel.fill(static_cast<float>(4.0 * std::sin((slot % 2 == 1 ? 1.3 * frame : 0.0) + static_cast<double>(slot))));
        context->UpdateSubresource(pages[2 + slot].texture.Get(), 0, nullptr, texels.data(), PAGE * 16, 0);
      }
      pack(0, 0.02 * frame);
      pack(1, 0.05 * frame);
      index = 0;
      bound = UNITS;
      bind_all(UNITS, 0);
      set_views(0, {pages[0].view.Get()});
      draw(UNITS);
      draw(UNITS);
      draw(UNITS);
      // Another page.
      set_views(0, {pages[1].view.Get()});
      draw(UNITS);
      // Other kinds in the same run.
      draw(RIGID);
      draw(RIGID);
      draw(WIND);
      draw(WIND);
      draw(UNITS);
      // Another view's camera, then the main one's back; then its buffer gone and another made (perhaps at its address).
      set_buffer(0, mirror_camera.Get());
      draw(UNITS);
      set_buffer(0, camera_constants.Get());
      draw(UNITS);
      draw(UNITS);
      const auto* gone = camera_constants.Get();
      camera_constants.Reset();
      camera_constants = MakeBuffer(36 * 16, D3D11_BIND_CONSTANT_BUFFER, camera_uploaded.data());
      seen.reused += (camera_constants.Get() == gone ? 1u : 0u);
      main_camera = camera_constants.Get();
      set_buffer(0, camera_constants.Get());
      draw(UNITS);
      // Buffers and views of the game's at our slots.
      set_buffer(om::internal::MOTION_SLOT, game_constants.Get());
      draw(UNITS);
      set_buffer(om::internal::CAMERA_SLOT, game_constants.Get());
      draw(UNITS);
      set_views(9, {stray.view.Get(), stray.view.Get(), nullptr, stray.view.Get()});
      draw(UNITS);
      // The page bound for writing by a compute shader, then as a target: both take it off the inputs, no call sets it back.
      ID3D11UnorderedAccessView* output = pages[1].output.Get();
      context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
      tell(Stage::compute, Type::unordered_access_view, 0, 1);
      output = nullptr;
      context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
      draw(UNITS);
      set_views(0, {pages[0].view.Get()});
      draw(UNITS);
      // Every slot at once.
      std::vector<ID3D11ShaderResourceView*> many(game_views.begin(), game_views.end());
      many[om::internal::DEFORMED_SRV_SLOT + 2] = stray.view.Get();
      set_views(0, many);
      draw(UNITS);
      context->OMSetRenderTargets(1, pages[0].target.GetAddressOf(), nullptr);
      tell_targets({pages[0].target.Get()});
      bind_all(UNITS, index);
      draw(UNITS);
      set_views(0, {pages[1].view.Get()});
      draw(UNITS);
      draw(UNITS);
      // All state gone (ClearState, a command list run without keeping it), the game's set again.
      context->ClearState();
      game_buffers = {};
      game_views = {};
      tell(Stage::all, Type::shader_resource_view, 0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT);
      tell(Stage::all, Type::constant_buffer, 0, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT);
      tell(Stage::all, Type::unordered_access_view, 0, D3D11_1_UAV_SLOT_COUNT);
      tell_targets({});
      bind_all(DRAPED, index);
      bound = DRAPED;
      // The captures between draws of soldiers.
      draw(DRAPED);
      draw(DRAPED);
      set_views(0, {pages[1].view.Get()});
      draw(UNITS);
      draw(UNITS);
      set_views(0, {pages[2].view.Get(), pages[3].view.Get(), pages[4].view.Get(), pages[5].view.Get()});
      draw(SEA);
      draw(SEA);
      set_views(0, {pages[1].view.Get()});
      draw(UNITS);
      // The bones packed again into the page still bound.
      pack(1, 0.1 + (0.05 * frame));
      draw(UNITS);
      {
        // Another add-on's effects drawn here: ReShade sets the state back after them, no call of it told, the buffers without offsets.
        std::array<ID3D11Buffer*, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> buffers = {};
        context->VSGetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
        Raise<reshade::addon_event::reshade_finish_effects>(static_cast<reshade::api::effect_runtime*>(nullptr), &cmd_list, reshade::api::resource_view{},
                                                            reshade::api::resource_view{});
        context->VSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
        for (auto* buffer : buffers) {
          if (buffer != nullptr) buffer->Release();
        }
      }
      draw(UNITS);
      // A table of ours still bound for writing while it is set (refused), let go without a call of the game's.
      output = om::internal::state.objects.placement_uavs[om::internal::state.objects.placement_index ^ 1].Get();
      context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
      tell(Stage::compute, Type::unordered_access_view, 0, 1);
      draw(UNITS);
      output = nullptr;
      context->CSSetUnorderedAccessViews(0, 1, &output, nullptr);
      draw(UNITS);
      // A draw that is not a moving one: the game's bindings back, a buffer of the add-on's own set without a call of the game's.
      om::internal::RestoreBindings(context.Get());
      count_lost();
      set_natively();
      draw(UNITS);
      if (kept && frame + 1 == FRAMES) {
        // The game's device lost its place to another: nothing is known of that one's context.
        ComPtr<ID3D11Device> other_device;
        ComPtr<ID3D11DeviceContext> other_context;
        Require(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, other_device.GetAddressOf(), nullptr,
                                            other_context.GetAddressOf())), "another device");
        const auto known = om::internal::KnownSlots(other_context.Get());
        seen.wrong += static_cast<size_t>(std::popcount(known.views) + std::popcount(known.buffers));
      }
      EndFrame();
      // A moving draw after the frame's end, still bound at the present, where the add-on sets a buffer without a call of the game's.
      draw(UNITS);
      om::SetActive(true);
      seen.wrong += count_known();  // none is known past it (the views' part: the next frame's targets, bound first, would hide it)
      set_natively();
      Require(index <= ORDER.size(), "more draws than things");
      seen.motions.push_back(ReadBuffer(motions.Get(), 32 * MOST));
      const auto& objects = om::internal::state.objects;
      const std::vector<uint8_t> drawn_depth = ReadTexture(objects.drawn_depth.Get(), 4);
      for (size_t at = 0; at < drawn_depth.size(); at += 4) {
        uint32_t depth = 0;
        std::memcpy(&depth, &drawn_depth[at], 4);
        seen.written += (depth != 0 ? 1u : 0u);
      }
      seen.targets.push_back({Digest(ReadTexture(objects.drawn_motion.Get(), 8)), Digest(drawn_depth), Digest(ReadTexture(colors[0].Get(), 16)),
                              Digest(ReadTexture(colors[1].Get(), 16)), Digest(ReadTexture(colors[2].Get(), 16)), Digest(ReadTexture(depth_texture.Get(), 4))});
    }
    om::internal::RestoreBindings(context.Get());
    count_lost();
    om::SetActive(false);
    om::Uninstall();
    for (const auto& [event, still] : listeners) {
      constexpr std::array EVENTS = {reshade::addon_event::bind_render_targets_and_depth_stencil, reshade::addon_event::push_descriptors,
                                     reshade::addon_event::reshade_finish_effects};
      Require(still.empty() || std::ranges::find(EVENTS, event) == EVENTS.end(), "Uninstall leaves no listener");
    }
    return seen;
  };
  const Seen again = run(false);
  const Seen kept = run(true);
  size_t draws_differ = 0;
  size_t targets_differ = 0;
  for (size_t frame = 0; frame < kept.motions.size(); ++frame) {
    for (size_t at = 0; at < kept.motions[frame].size(); at += 32) draws_differ += (std::memcmp(&kept.motions[frame][at], &again.motions[frame][at], 32) != 0 ? 1u : 0u);
    for (size_t target = 0; target < kept.targets[frame].size(); ++target) targets_differ += (kept.targets[frame][target] != again.targets[frame][target] ? 1u : 0u);
  }
  uint64_t digest = 0;
  for (const auto& frame : again.targets) {
    for (const uint64_t target : frame) digest = (digest ^ target) * 0x100000001B3ull;
  }
  const bool good = draws_differ == 0 && targets_differ == 0 && kept.wrong == 0 && kept.lost == 0 && again.lost == 0 && kept.reused == 0 && again.known == 0;
  const bool drawn = kept.draws == again.draws && kept.in_draw == again.in_draw && kept.written > 100000 && kept.known > kept.draws * 4;
  Check(control_header.empty() ? good && drawn : !good,
        control_header.empty() ? "T-KEPT the slots kept known: every draw as with each slot read again" : "CONTROL T-KEPT " + control_header + " must fail",
        std::format("{} draws ({} in the draw) in {} frames, {} pixels with a motion of their own; {} slots taken as known, {} of them wrong; the game's own lost {} "
                    "(every slot read again: {}); differ: {} draws' motions, {} of {} targets; every slot read again: digest 0x{:016X}",
                    kept.draws, kept.in_draw, FRAMES, kept.written, kept.known, kept.wrong, kept.lost, again.lost, draws_differ, targets_differ,
                    kept.targets.size() * 6, digest));
}

// T-BIND (R-2397): a soldier's draw also binds a geometry shader and its first record at b10 (soldier_motion.hpp). Before every draw both are
// asked for: a soldier's own, else the game's. A draw behind a wrong geometry shader is counted and NEVER sent, nor any after it. The geometry shader here is a
// harmless stand-in, the ordinary one that hands its triangle on: picture and motion must be those without it.
static void TestSoldierBindings() {
  enum Kind : size_t { UNITS, RIGID, WIND, DRAPED, SEA, KINDS };
  constexpr std::array<const Row*, KINDS> ROWS = {&SOLDIER, &RIGID_SM3, &LEAF, &CLOTH, &OCEAN};
  constexpr UINT VERTICES = 3;
  constexpr UINT PAGE = 256;
  constexpr int FRAMES = 4;
  std::vector<Host> hosts;
  for (const Row* row : ROWS) hosts.push_back(MakeHost(*row, true, true));
  // The triangle handed on with every output of the in-draw vertex shader (motion too, past the registers dxbc::FastGeometryShader leaves free).
  const auto signature = [](const std::vector<uint8_t>& code, const char (&tag)[5]) {
    std::vector<std::tuple<std::string, uint32_t, uint32_t, uint32_t, uint8_t>> elements;
    twattila::dxbc::SignatureElement unused;
    twattila::dxbc::FindSignatureElement(code, twattila::dxbc::Read(code), tag, [&](const twattila::dxbc::SignatureElement& element, uint32_t reg) {
      elements.emplace_back(std::string(element.name), element.index, element.component_type, reg, element.mask);
      return false;
    }, &unused);
    return elements;
  };
  const auto outputs = signature(hosts[UNITS].draw_code, "OSGN");
  std::string text = "struct Vertex {\n";
  for (size_t at = 0; at < outputs.size(); ++at) {
    const auto& [name, index, type, reg, mask] = outputs[at];
    text += std::format("  {}{} v{} : {}{};\n", (type == 1 ? "uint" : (type == 2 ? "int" : "float")), std::popcount(mask), at, name, index);
  }
  text += "};\n[maxvertexcount(3)] void main(triangle Vertex corners[3], inout TriangleStream<Vertex> stream) {\n"
          "  for (uint c = 0; c < 3; ++c) stream.Append(corners[c]);\n}\n";
  const auto stand_in_code = CompileText(text, "stand_in", "gs_4_0");
  Require(!outputs.empty() && signature(stand_in_code, "ISGN") == outputs, "the stand-in geometry shader takes what the vertex shader gives");
  ComPtr<ID3D11GeometryShader> stand_in;
  Require(SUCCEEDED(device->CreateGeometryShader(stand_in_code.data(), stand_in_code.size(), nullptr, stand_in.GetAddressOf())), "the stand-in geometry shader");
  ComPtr<ID3D11DeviceContext1> context1;
  Require(SUCCEEDED(context.As(&context1)), "D3D11.1");
  std::vector<uint32_t> first_records(64 * 4);
  for (size_t slot = 0; slot < 4; ++slot) first_records[slot * 64] = static_cast<uint32_t>(slot * 64);
  const auto records = MakeBuffer(static_cast<UINT>(first_records.size() * 4), D3D11_BIND_CONSTANT_BUFFER, first_records.data());
  const std::vector<float> strange(64, 3.7f);
  const auto game_record = MakeBuffer(256, D3D11_BIND_CONSTANT_BUFFER, strange.data());
  const auto mirror_camera = MakeBuffer(36 * 16, D3D11_BIND_CONSTANT_BUFFER);
  struct Seen {
    std::vector<uint64_t> targets;
    size_t draws = 0;
    size_t soldiers = 0;  // in the draw, with our two bindings
    size_t wrong = 0;     // draws with another geometry shader or record than their own
    size_t unsent = 0;
    size_t left = 0;  // after RestoreBindings: not the game's
    size_t kept_wrong = 0;
  };
  // `numbered`: the soldiers' draws bind the stand-in and their records; else as every other game's.
  const auto run = [&](bool numbered) {
    std::vector<om::MotionShader> rows;
    for (size_t kind = KINDS; kind-- > 0;) {
      Start(&hosts[kind], *ROWS[kind]);
      rows.insert(rows.begin(), hosts[kind].rows[0]);
    }
    om::Shaders shaders = om::internal::state.shaders;
    shaders.shaders = rows;
    shaders.unit_records_compute_shader = hosts[UNITS].unit_records_code;
    shaders.capture_pixel_shader = hosts[DRAPED].capture_code;
    om::Install(shaders, [](ID3D11Buffer* camera, om::View* view) { return camera == main_camera && MakeView(camera, view); });
    frame_number = 1000;
    camera_now = Camera(-0.05f, 1.5f, -20.f);
    time_now = 1.f;
    Seen seen;
    std::array<ComPtr<ID3D11Texture2D>, 4> textures;
    std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
    for (size_t slot = 0; slot < textures.size(); ++slot) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = PAGE, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                         .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, textures[slot].GetAddressOf()))
                  && SUCCEEDED(device->CreateShaderResourceView(textures[slot].Get(), nullptr, views[slot].GetAddressOf())), "a page");
      std::vector<std::array<float, 4>> texels(size_t{PAGE} * 4);
      for (size_t texel = 0; texel < texels.size(); ++texel) texels[texel][texel % 3] = 1.f;
      context->UpdateSubresource(textures[slot].Get(), 0, nullptr, texels.data(), PAGE * 16, 0);
    }
    om::SetActive(true);
    for (int frame = 0; frame < FRAMES; ++frame) {
      BeginFrame(Camera(0.05f * static_cast<float>(frame), 1.5f, -20.f), 0.1f);
      main_camera = camera_constants.Get();
      for (const auto& view : color_views) context->ClearRenderTargetView(view.Get(), std::array<float, 4>{}.data());
      context->VSSetConstantBuffers(om::internal::RECORD_SLOT, 1, game_record.GetAddressOf());
      size_t thing = 0;
      // Whether what is bound is `geometry_shader` and `record` from `first` on.
      const auto right = [&](ID3D11GeometryShader* geometry_shader, ID3D11Buffer* record, UINT first) {
        ComPtr<ID3D11GeometryShader> bound;
        context->GSGetShader(bound.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Buffer> buffer;
        UINT at = 0;
        UINT count = 0;
        context1->VSGetConstantBuffers1(om::internal::RECORD_SLOT, 1, buffer.GetAddressOf(), &at, &count);
        return std::pair{bound.Get() == geometry_shader, buffer.Get() == record && at == first};
      };
      // `form`: the soldier's triangles numbered by the stand-in, else by the vertex number (no geometry shader).
      const auto draw = [&](size_t kind, bool form = false, UINT slot = 0, bool portrait = false) {
        if (seen.unsent != 0) return;  // nothing more behind a wrong geometry shader, the add-on's own point draws neither
        const Host& host = hosts[kind];
        std::vector<float> vertex(host.vertex_stride / 4 * VERTICES);
        for (size_t at = 0; at < vertex.size(); ++at) vertex[at] = 0.3f + (0.1f * static_cast<float>(at % 4));
        const Rows placed = At(-9.0 + (static_cast<double>(thing % 20) * 0.95) + (0.05 * frame), 0.4 + (1.6 * static_cast<double>(thing / 20)), 0.0);
        for (size_t of = 0; of < VERTICES; ++of) {
          const auto value = [&](const std::string& semantic) { return &vertex[((of * host.vertex_stride) + host.vertex_offsets.at(semantic)) / 4]; };
          value("POSITION0")[0] = (of == 1 ? 0.8f : 0.f) + (kind == DRAPED ? placed[3] : 0.f);
          value("POSITION0")[1] = (of == 2 ? 1.2f : 0.f) + (kind == DRAPED ? placed[7] : 0.f);
          value("POSITION0")[3] = 1.f;
          if (kind == UNITS) {
            for (size_t at = 0; at < 3; ++at) std::copy_n(placed.begin() + static_cast<std::ptrdiff_t>(at * 4), 4, value("TEXCOORD" + std::to_string(at)));
            std::fill_n(value("TEXCOORD3"), 4, 0.f);
          }
        }
        ++thing;
        const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
        const auto instances = MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER, &placed);
        const std::array<ID3D11Buffer*, 4> constants = {(portrait ? mirror_camera : camera_constants).Get(), (kind == WIND ? wind_constants : other_constants).Get(),
                                                        (kind == UNITS ? animation_constants : other_constants).Get(), other_constants.Get()};
        const std::array<ID3D11Buffer*, 2> buffers = {vertices.Get(), instances.Get()};
        const std::array<UINT, 2> strides = {host.vertex_stride, sizeof(Rows)};
        constexpr std::array<UINT, 2> OFFSETS = {};
        std::array<ID3D11ShaderResourceView*, 4> pages = {};
        std::ranges::transform(views, pages.begin(), [](const auto& view) { return view.Get(); });
        context->IASetInputLayout(host.layout.Get());
        context->IASetVertexBuffers(0, 2, buffers.data(), strides.data(), OFFSETS.data());
        context->VSSetShader(host.game_shader.Get(), nullptr, 0);
        context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
        context->VSSetConstantBuffers(0, 4, constants.data());
        context->VSSetShaderResources(0, 4, pages.data());
        const reshade::api::descriptor_table_update set_buffers = {.binding = 0, .count = 4, .type = reshade::api::descriptor_type::constant_buffer};
        const reshade::api::descriptor_table_update set_pages = {.binding = 0, .count = 4, .type = reshade::api::descriptor_type::shader_resource_view};
        Raise<reshade::addon_event::push_descriptors>(&cmd_list, reshade::api::shader_stage::vertex, reshade::api::pipeline_layout{}, 0u, set_buffers);
        Raise<reshade::addon_event::push_descriptors>(&cmd_list, reshade::api::shader_stage::vertex, reshade::api::pipeline_layout{}, 0u, set_pages);
        om::internal::state.soldier = {};
        if (numbered) {
          om::internal::state.soldier = {.geometry_shader = (form ? stand_in : nullptr), .record = records, .first = slot * 16, .count = 16};
        }
        seen.kept_wrong += om::internal::WrongKeptSlots(context.Get());
        Command command = MakeCommand(host, VERTICES, 1, 0, static_cast<UINT>(thing));
        command.callback_data = &rows[kind];
        bool draw_again = false;
        const bool drawn = om::internal::DrawObjectMotion(command, &draw_again);
        if (!drawn) om::internal::RestoreBindings(context.Get());  // OnMovingDraw
        const bool ours = drawn && numbered && kind == UNITS;
        const auto [geometry_right, record_right] =
            right((ours && form ? stand_in.Get() : nullptr), (ours ? records : game_record).Get(), (ours ? slot * 16 : 0u));
        ++seen.draws;
        seen.soldiers += (ours ? 1u : 0u);
        seen.wrong += (geometry_right && record_right ? 0u : 1u);
        if (!geometry_right) {
          ++seen.unsent;
          context->GSSetShader(nullptr, nullptr, 0);
          return;
        }
        context->DrawInstanced(VERTICES, 1, 0, 0);
      };
      const auto any_draw = [&] {  // OnAnyDraw, before a draw that is not a moving one
        om::internal::RestoreBindings(context.Get());
        const auto [geometry_right, record_right] = right(nullptr, game_record.Get(), 0);
        seen.left += (geometry_right && record_right ? 0u : 1u);
        if (!geometry_right) context->GSSetShader(nullptr, nullptr, 0);
      };
      BindGame(hosts[UNITS], nullptr, nullptr, depth_less.Get());
      draw(UNITS, true, 0);
      draw(UNITS, true, 1);
      draw(RIGID);
      draw(UNITS, true, 2);
      draw(DRAPED);
      draw(UNITS, true, 3);
      draw(SEA);
      draw(UNITS, true, 0);
      draw(WIND);
      draw(UNITS, false, 1);
      draw(UNITS, true, 2);
      draw(UNITS, false, 3);
      draw(UNITS, false, 3);
      draw(UNITS, true, 1);
      draw(UNITS, true, 1, true);  // a portrait's view: no motion there, the game's own draw
      draw(UNITS, true, 2);
      any_draw();
      draw(UNITS, true, 3);
      // The game's own at b10, told.
      context->VSSetConstantBuffers(om::internal::RECORD_SLOT, 1, game_record.GetAddressOf());
      const reshade::api::descriptor_table_update record_set = {.binding = om::internal::RECORD_SLOT, .count = 1, .type = reshade::api::descriptor_type::constant_buffer};
      Raise<reshade::addon_event::push_descriptors>(&cmd_list, reshade::api::shader_stage::vertex, reshade::api::pipeline_layout{}, 0u, record_set);
      draw(UNITS, true, 3);
      any_draw();
      EndFrame();
      const auto& objects = om::internal::state.objects;
      seen.targets.push_back(Digest(ReadTexture(objects.drawn_motion.Get(), 8)));
      seen.targets.push_back(Digest(ReadTexture(objects.drawn_depth.Get(), 4)));
      for (const auto& color : colors) seen.targets.push_back(Digest(ReadTexture(color.Get(), 16)));
      seen.targets.push_back(Digest(ReadTexture(depth_texture.Get(), 4)));
    }
    om::SetActive(false);
    om::Uninstall();
    om::internal::state.soldier = {};
    return seen;
  };
  const Seen plain = run(false);
  const Seen numbered = run(true);
  size_t differ = 0;
  for (size_t target = 0; target < plain.targets.size(); ++target) differ += (plain.targets[target] != numbered.targets[target] ? 1u : 0u);
  const bool good = numbered.wrong == 0 && numbered.unsent == 0 && numbered.left == 0 && numbered.kept_wrong == 0 && differ == 0;
  const bool drawn = plain.wrong == 0 && plain.left == 0 && numbered.soldiers == size_t{FRAMES} * 13;
  Check(control_header.empty() ? good && drawn : !good,
        control_header.empty() ? "T-BIND a soldier's geometry shader and record, every other draw the game's" : "CONTROL T-BIND " + control_header + " must fail",
        std::format("{} draws, {} of soldiers with ours; {} with a wrong binding ({} not sent), {} left bound for the game's draws, {} kept slots wrong; {} of {} targets "
                    "differ from those without",
                    numbered.draws, numbered.soldiers, numbered.wrong, numbered.unsent, numbered.left, numbered.kept_wrong, differ, plain.targets.size()));
}

// The calls on a context since they were last set to 0 (T-NUMBERS' price of a soldier's draw), by kind: its table's slots changed for a while.
struct ContextCalls {
  size_t maps = 0;
  size_t binds = 0;
  size_t draws = 0;
  size_t asks = 0;
  size_t others = 0;  // no bar of T-PRICE's
};
static ContextCalls context_calls;
static std::array<size_t, 134> slot_calls = {};  // the same, each method by itself
static std::array<void*, 134> slot_functions = {};  // the runtime's own, behind the counters
static std::array<void*, 134> slot_counters = {};
static void** counted_table = nullptr;
// Inside a call the D3D11 runtime may put another function of its own into the table: it is the one to call from then on, and its slot is counted again.
struct CountAgain {
  ~CountAgain() {
    static std::array<bool, 134> told = {};
    for (size_t slot = 0; slot < slot_counters.size(); ++slot) {
      if (slot_counters[slot] == nullptr || counted_table[slot] == slot_counters[slot]) continue;
      slot_functions[slot] = std::exchange(counted_table[slot], slot_counters[slot]);
      if (!std::exchange(told[slot], true)) {
        std::printf("the runtime changes slot %zu of the context's table while its calls are counted\n", slot);
      }
    }
  }
};
template <size_t SLOT, size_t ContextCalls::*KIND, typename Function>
struct CountedCall;
template <size_t SLOT, size_t ContextCalls::*KIND, typename Interface, typename Returned, typename... Arguments>
struct CountedCall<SLOT, KIND, Returned (STDMETHODCALLTYPE Interface::*)(Arguments...)> {
  using Function = Returned(STDMETHODCALLTYPE*)(Interface*, Arguments...);
  static Returned STDMETHODCALLTYPE Call(Interface* self, Arguments... arguments) {
    ++(context_calls.*KIND);
    ++slot_calls[SLOT];
    const CountAgain again;
    return reinterpret_cast<Function>(slot_functions[SLOT])(self, arguments...);
  }
  static void Set(void** table, bool counted) {
    slot_counters[SLOT] = reinterpret_cast<void*>(&Call);
    if (counted) {
      slot_functions[SLOT] = std::exchange(table[SLOT], slot_counters[SLOT]);
    } else if (table[SLOT] == slot_counters[SLOT]) {
      table[SLOT] = slot_functions[SLOT];
    }
  }
};
static void CountContextCalls(ID3D11DeviceContext1* counted_context, bool counted) {
  void** const table = *reinterpret_cast<void***>(counted_context);
  counted_table = table;
  DWORD protection = 0;
  Require(VirtualProtect(table, slot_counters.size() * sizeof(void*), PAGE_READWRITE, &protection) != 0, "the context's table");
#define COUNTED(SLOT, KIND, METHOD) CountedCall<SLOT, &ContextCalls::KIND, decltype(&ID3D11DeviceContext1::METHOD)>::Set(table, counted)
  COUNTED(14, maps, Map);
  COUNTED(48, maps, UpdateSubresource);
  COUNTED(7, binds, VSSetConstantBuffers);
  COUNTED(9, binds, PSSetShader);
  COUNTED(11, binds, VSSetShader);
  COUNTED(23, binds, GSSetShader);
  COUNTED(24, binds, IASetPrimitiveTopology);
  COUNTED(25, binds, VSSetShaderResources);
  COUNTED(33, binds, OMSetRenderTargets);
  COUNTED(35, binds, OMSetBlendState);
  COUNTED(36, binds, OMSetDepthStencilState);
  COUNTED(37, binds, SOSetTargets);
  COUNTED(43, binds, RSSetState);
  COUNTED(119, binds, VSSetConstantBuffers1);
  COUNTED(8, others, PSSetShaderResources);
  COUNTED(15, others, Unmap);
  COUNTED(16, others, PSSetConstantBuffers);
  COUNTED(17, others, IASetInputLayout);
  COUNTED(18, others, IASetVertexBuffers);
  COUNTED(19, others, IASetIndexBuffer);
  COUNTED(34, others, OMSetRenderTargetsAndUnorderedAccessViews);
  COUNTED(41, others, Dispatch);
  COUNTED(46, others, CopySubresourceRegion);
  COUNTED(47, others, CopyResource);
  COUNTED(50, others, ClearRenderTargetView);
  COUNTED(67, others, CSSetShaderResources);
  COUNTED(68, others, CSSetUnorderedAccessViews);
  COUNTED(69, others, CSSetShader);
  COUNTED(71, others, CSSetConstantBuffers);
  COUNTED(20, draws, DrawIndexedInstanced);
  COUNTED(21, draws, DrawInstanced);
  COUNTED(72, asks, VSGetConstantBuffers);
  COUNTED(73, asks, PSGetShaderResources);
  COUNTED(74, asks, PSGetShader);
  COUNTED(76, asks, VSGetShader);
  COUNTED(78, asks, IAGetInputLayout);
  COUNTED(79, asks, IAGetVertexBuffers);
  COUNTED(80, asks, IAGetIndexBuffer);
  COUNTED(82, asks, GSGetShader);
  COUNTED(83, asks, IAGetPrimitiveTopology);
  COUNTED(84, asks, VSGetShaderResources);
  COUNTED(89, asks, OMGetRenderTargets);
  COUNTED(90, asks, OMGetRenderTargetsAndUnorderedAccessViews);
  COUNTED(91, asks, OMGetBlendState);
  COUNTED(92, asks, OMGetDepthStencilState);
  COUNTED(93, asks, SOGetTargets);
  COUNTED(94, asks, RSGetState);
  COUNTED(125, asks, VSGetConstantBuffers1);
#undef COUNTED
  VirtualProtect(table, slot_counters.size() * sizeof(void*), protection, &protection);
}

// Every slot of the compute stage.
struct ComputeSlots {
  ComPtr<ID3D11ComputeShader> shader;
  std::array<ComPtr<ID3D11ShaderResourceView>, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT> views;
  std::array<ComPtr<ID3D11UnorderedAccessView>, D3D11_PS_CS_UAV_REGISTER_COUNT> outputs;
  std::array<ComPtr<ID3D11Buffer>, D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT> constants;
};

static void BindComputeSlots(const ComputeSlots& slots) {
  context->CSSetShader(slots.shader.Get(), nullptr, 0);
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(slots.outputs.size()), slots.outputs[0].GetAddressOf(), nullptr);
  context->CSSetShaderResources(0, static_cast<UINT>(slots.views.size()), slots.views[0].GetAddressOf());
  context->CSSetConstantBuffers(0, static_cast<UINT>(slots.constants.size()), slots.constants[0].GetAddressOf());
}

static size_t WrongComputeSlots(const ComputeSlots& slots) {
  ComputeSlots now;
  context->CSGetShader(now.shader.GetAddressOf(), nullptr, nullptr);
  context->CSGetUnorderedAccessViews(0, static_cast<UINT>(now.outputs.size()), now.outputs[0].GetAddressOf());
  context->CSGetShaderResources(0, static_cast<UINT>(now.views.size()), now.views[0].GetAddressOf());
  context->CSGetConstantBuffers(0, static_cast<UINT>(now.constants.size()), now.constants[0].GetAddressOf());
  size_t wrong = (now.shader == slots.shader ? 0u : 1u);
  const auto count = [&wrong](const auto& found, const auto& bound) {
    for (size_t slot = 0; slot < found.size(); ++slot) wrong += (found[slot] == bound[slot] ? 0u : 1u);
  };
  count(now.views, slots.views);
  count(now.outputs, slots.outputs);
  count(now.constants, slots.constants);
  return wrong;
}

// T-NUMBERS (R-2397): the soldiers' draws with the numbers of their record and triangle (object_motion.hpp Shaders::soldiers), from the game's own shader, input
// layout and pages as its events hand them over, between rigid objects and leaves. Read back: every soldier's pixel names the record whose rows put it
// there and the triangle that covers it (by the vertex number, SV_PrimitiveID, or behind an ordinary geometry shader of dxbc::FastGeometryShader's), the picture and
// depth are the game's own draw's, every other pixel's motion is today's; each draw's entry holds its mesh (readable without a copy), its bones as they were at
// the draw and what it is known by; the pages are let go after 8 presents without a soldier; before every draw the shaders and the first record are its own. A draw of 110,003 instances grows the
// records inside the frame; with 16-bit motion asked for too. A soldier whose shader's bytes have not come moves as today, one whose pixel shader has no room for the numbers has none, as today. A device that
// goes takes everything with it. T-PRICE (r2397 brief 3, B-CPU), a row of its own: a draw's calls behind another of the same mesh: no map, no more
// binds and draws than today; and all calls of the frame's soldiers' draws (told, no bar).
// Also in every frame: a soldier's draw from another vertex buffer behind the same indices (another mesh), one of the four bones' vertex shader, one with a
// geometry shader of the game's bound (none known behind a soldier: no entry, and it stays bound). And with NVIDIA's own fast geometry shader, checked by
// fast_geometry_shader.hpp as in the game, its picture and numbers by the same bars; without NVIDIA's functions: the vertex number.
static void TestSoldierNumbers() {
  enum Kind : size_t { UNITS, RIGID, WIND, FOUR_BONES, DRAPED, SEA, BATTLE_SEA, KINDS };
  constexpr std::array<const Row*, KINDS> ROWS = {&SOLDIER, &RIGID_SM3, &LEAF, &SOLDIER_FOUR_BONES, &CLOTH, &OCEAN, &sea::ROW};
  constexpr UINT NUMBERED = 10;  // the soldiers' draws of a frame that can have numbers
  constexpr UINT PAGE = 256;
  constexpr UINT INDEX_OFFSET = 3 * sizeof(uint16_t);
  constexpr int FRAMES = 6;
  constexpr float WIDE = 0.8f;
  constexpr float TALL = 1.2f;
  constexpr double EYE_Z = -20.0;
  std::vector<Host> hosts;
  for (const Row* row : ROWS) hosts.push_back(MakeHost(*row, true, true));
  // A pixel shader whose own target 7 leaves no room for numbers or motion.
  const auto plain_pixel_code = CompileText(R"(void main(float4 position : SV_Position, float4 world : TEXCOORD0, float4 uv : TEXCOORD1, float4 normal : TEXCOORD2,
    out float4 a : SV_Target0, out float4 b : SV_Target1, out float4 c : SV_Target2, out float4 d : SV_Target7) {
    a = float4(world.xyz, 1.f); b = uv; c = normal; d = uv; })", "a pixel shader without room", "ps_4_0");
  // The cloth's and the ocean's: only what both vertex shaders write (the cloth's TEXCOORD2 has no w, the ocean has no TEXCOORD0).
  const auto draped_pixel_code = CompileText(R"(void main(float4 position : SV_Position, float3 uv : TEXCOORD1, float3 normal : TEXCOORD2,
    out float4 a : SV_Target0, out float4 b : SV_Target1, out float4 c : SV_Target2) {
    a = float4(position.xyz, 1.f); b = float4(uv, 1.f); c = float4(normal, 1.f); })", "the cloth's pixel shader", "ps_4_0");
  ComPtr<ID3D11PixelShader> draped_pixel_shader;
  Require(SUCCEEDED(device->CreatePixelShader(draped_pixel_code.data(), draped_pixel_code.size(), nullptr, draped_pixel_shader.GetAddressOf())), "a pixel shader");
  ComPtr<ID3D11PixelShader> plain_pixel_shader;
  Require(SUCCEEDED(device->CreatePixelShader(plain_pixel_code.data(), plain_pixel_code.size(), nullptr, plain_pixel_shader.GetAddressOf())), "a pixel shader");
  ComPtr<ID3D11DeviceContext1> context1;
  Require(SUCCEEDED(context.As(&context1)), "D3D11.1");

  // The game's soldier vertex (28 bytes, a whole mesh in one buffer) and instance.
  struct Vertex {
    std::array<uint16_t, 4> place;
    std::array<uint8_t, 4> bones;
    std::array<uint8_t, 4> weights;
    std::array<uint16_t, 2> uv;
    std::array<uint8_t, 4> normal;
    std::array<uint8_t, 4> tangent;
  };
  static_assert(sizeof(Vertex) == 28);
  using Instance = std::array<float, 32>;
  static const std::array<reshade::api::input_element, 14> ELEMENTS = [] {
    std::array<reshade::api::input_element, 14> made = {};
    constexpr std::array<std::pair<reshade::api::format, uint32_t>, 6> VERTEX = {{{reshade::api::format::r16g16b16a16_float, 0}, {reshade::api::format::b8g8r8a8_unorm, 8},
                                                                                  {reshade::api::format::b8g8r8a8_unorm, D3D11_APPEND_ALIGNED_ELEMENT}, {reshade::api::format::r16g16_float, 16},
                                                                                  {reshade::api::format::b8g8r8a8_unorm, 20}, {reshade::api::format::b8g8r8a8_unorm, 24}}};
    for (uint32_t index = 0; index < 6; ++index) {
      made[index] = {.semantic = "POSITION", .semantic_index = index, .format = VERTEX[index].first, .buffer_binding = 0, .offset = VERTEX[index].second};
    }
    for (uint32_t index = 0; index < 8; ++index) {
      made[6 + index] = {.semantic = "TEXCOORD", .semantic_index = index, .format = (index < 7 ? reshade::api::format::r32g32b32a32_float : reshade::api::format::r32g32_float),
                         .buffer_binding = 1, .offset = index * 16, .instance_step_rate = 1};
    }
    return made;
  }();
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  for (const auto& element : ELEMENTS) {
    elements.push_back({.SemanticName = element.semantic, .SemanticIndex = element.semantic_index, .Format = static_cast<DXGI_FORMAT>(element.format), .InputSlot = element.buffer_binding,
                        .AlignedByteOffset = element.offset, .InputSlotClass = (element.instance_step_rate != 0 ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA),
                        .InstanceDataStepRate = element.instance_step_rate});
  }
  ComPtr<ID3D11InputLayout> soldier_layout;
  Require(SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), hosts[UNITS].game_code.data(), hosts[UNITS].game_code.size(), soldier_layout.GetAddressOf())),
          "the soldiers' layout");
  // The four bones' vertex: 32 bytes, POSITION3 the normal, 4 the place in the texture, 6 one more.
  struct FourBonesVertex {
    std::array<uint16_t, 4> place;
    std::array<uint8_t, 4> bones;
    std::array<uint8_t, 4> weights;
    std::array<uint8_t, 4> normal;
    std::array<uint16_t, 2> uv;
    std::array<uint8_t, 4> tangent;
    std::array<uint8_t, 4> last;
  };
  static_assert(sizeof(FourBonesVertex) == 32);
  static const std::array<reshade::api::input_element, 15> FOUR_ELEMENTS = [] {
    std::array<reshade::api::input_element, 15> made = {};
    for (uint32_t index = 0; index < 7; ++index) {
      made[index] = {.semantic = "POSITION", .semantic_index = index,
                     .format = (index == 0 ? reshade::api::format::r16g16b16a16_float : (index == 4 ? reshade::api::format::r16g16_float : reshade::api::format::b8g8r8a8_unorm)), .buffer_binding = 0,
                     .offset = (index == 0 ? 0 : 4 + (index * 4))};
    }
    std::copy(ELEMENTS.begin() + 6, ELEMENTS.end(), made.begin() + 7);
    return made;
  }();
  elements.clear();
  for (const auto& element : FOUR_ELEMENTS) {
    elements.push_back({.SemanticName = element.semantic, .SemanticIndex = element.semantic_index, .Format = static_cast<DXGI_FORMAT>(element.format), .InputSlot = element.buffer_binding,
                        .AlignedByteOffset = element.offset, .InputSlotClass = (element.instance_step_rate != 0 ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA),
                        .InstanceDataStepRate = element.instance_step_rate});
  }
  ComPtr<ID3D11InputLayout> four_bones_layout;
  Require(SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), hosts[FOUR_BONES].game_code.data(), hosts[FOUR_BONES].game_code.size(), four_bones_layout.GetAddressOf())),
          "the four bones' layout");
  // A geometry shader of the game's behind its soldiers.
  const auto game_geometry_code = twattila::dxbc::FastGeometryShader(hosts[UNITS].game_code, twattila::dxbc::FastGeometryForm::THREE_VERTICES);
  ComPtr<ID3D11GeometryShader> game_geometry;
  Require(!game_geometry_code.empty() && SUCCEEDED(device->CreateGeometryShader(game_geometry_code.data(), game_geometry_code.size(), nullptr, game_geometry.GetAddressOf())), "a geometry shader of the game's");

  // The numbers from a geometry shader: the ordinary form (harmless), made as the versions are, on any thread.
  static std::shared_mutex stand_ins_mutex;
  static std::vector<ComPtr<ID3D11GeometryShader>> stand_ins;
  static size_t handed_out = 0;
  const twattila::soldier_motion::GeometryNumbers with_geometry = {
      .ask = [](std::span<const uint8_t> vertex_code) -> uint32_t {
        const auto code = twattila::dxbc::FastGeometryShader(vertex_code, twattila::dxbc::FastGeometryForm::THREE_VERTICES);
        ComPtr<ID3D11GeometryShader> made;
        if (code.empty() || FAILED(device->CreateGeometryShader(code.data(), code.size(), nullptr, made.GetAddressOf()))) return 0;
        const std::unique_lock lock(stand_ins_mutex);
        stand_ins.push_back(made);
        return static_cast<uint32_t>(stand_ins.size());
      },
      .find = [](uint32_t pattern) -> ID3D11GeometryShader* {
        const std::shared_lock lock(stand_ins_mutex);
        ++handed_out;
        return stand_ins[pattern - 1].Get();
      }};

  // NVIDIA's own, as soldier_host.hpp hands it in; its mark beside this exe is this test's.
  namespace fast = twattila::fast_geometry_shader;
  static const auto check_vertex_code = CompileFile("soldier_check_vs.vs_4_0");
  static const auto check_pixel_code = CompileFile("soldier_check.ps_4_0");
  static const auto check_parts_code = CompileFile("soldier_check_parts.ps_4_0");
  fast::shaders = {.check_vertex_shader = check_vertex_code, .check_pixel_shader = check_pixel_code, .check_parts_pixel_shader = check_parts_code};
  DeleteFileW(fast::internal::MarkPath().c_str());
  twattila::soldier_motion::GeometryNumbers with_nvidia = {
      .primitive_id = twattila::soldier_motion::PrimitiveId::OTHER_CARDS,
      .ask = fast::Ask,
      .find = fast::Find,
      .gone = fast::Gone,
      .step = [](ID3D11Device* of, ID3D11DeviceContext* native, bool drew) {
        if (drew) fast::NoteSoldierFrame();
        fast::Step(of, native);
      },
      .refuse = [] { fast::Refuse("its numbers named other triangles than the drawn ones"); }};

  struct Run {
    std::string name;
    bool motion = true;  // else the game's own draws alone
    std::optional<twattila::soldier_motion::GeometryNumbers> soldiers;
    bool half = false;          // 16-bit motion asked for
    bool view_depth = false;    // the depth's target with the view depth beside its word, as while rays are traced
    bool fetch = false;         // Fast Soldier Vertices
    int bytes_from = 0;         // the frame the vertex shader's bytes come in
    int device_goes_after = -1;
    int resized_before = -1;    // the frame whose first moving draw finds the targets of another size
    int off_after = -1;         // the frame after which the add-on's anti-aliasing is off for a present (anti_aliasing.hpp)
    bool no_pair = false;       // the soldiers' second pair of targets can not be made
    bool keys = false;          // the plugin's table of who each soldier is, handed in before the frame's first draw
    bool last_at_rest = false;  // in the last frame everybody stands, it has no table, and one more soldier is drawn whom the table before knew as moving
    bool mesh_written = false;  // the game writes the soldiers' mesh between their draws and the frame's reader
    uint32_t vendor = 0;  // another card's than this one
    bool wait_checked = false;  // presents after the first frames until NVIDIA's shaders are checked
    bool unchecked = false;     // NVIDIA's shaders as at the first start: none checked, no mark
    // T-PASSES: who reads the motion before the frame's end: the upscaler alone (Resolve, then Target), one in its middle too (the
    // ambient occlusion), or Resolve before the last soldiers.
    enum class Readers : uint8_t { END, MIDDLE, LATE } readers = Readers::END;
    float step = 0.1f;  // the game's seconds a frame
    int frames = FRAMES;
    bool battle_sea = false;       // drawn between the soldiers
    bool sea_alone = false;        // and nothing else
    bool other_triangles = false;  // the passes are told other triangles than the drawn ones in five frames, from the third on (the first with a last frame)
    bool bodies = false;           // the rays are told who is who before each frame's end (WriteBodies)
  };
  struct Seen {
    std::vector<std::vector<uint8_t>> pictures;  // the last frame's colours, depth, motion, its depth
    std::vector<uint64_t> digests;               // every frame's colours and depth
    size_t soldier_draws = 0;
    size_t numbered = 0;
    size_t with_geometry = 0;
    size_t last_with_geometry = 0;  // in the last frame
    size_t by_vertex = 0;           // by the vertex number
    size_t by_primitive_id = 0;     // by SV_PrimitiveID
    size_t trimmed = 0;
    size_t wrong_bindings = 0;
    size_t left = 0;
    size_t kept_wrong = 0;
    size_t pixels = 0;
    size_t wrong_record = 0;
    size_t wrong_triangle = 0;
    size_t wrong_mark = 0;
    size_t instances = 0;
    size_t instances_seen = 0;
    float largest_record = 0.f;
    size_t wrong_entries = 0;
    size_t wrong_pages = 0;
    size_t page_slots = 0;
    bool pages_held = false;    // after PAGE_KEPT_FRAMES presents without a soldiers' draw
    bool pages_let_go = false;  // one later
    UINT grown = 0;
    UINT copied = 0;
    size_t early = 0;  // draws with numbers before the bytes came
    size_t objects_left = 0;
    UINT fetched = 0;         // the last frame's draws whose shader read its vertices itself
    size_t wrong_layouts = 0;  // the input layout bound for a draw, or behind RestoreInputLayout
    ContextCalls calls;        // of one soldier's draw behind another, in the last frame
    ContextCalls frame_calls;  // of all its soldiers' draws
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    size_t bindings_apart = 0;  // of the compute stage's, after Target and Resolve
    size_t resolves = 0;        // times the last frame's pixels went from one pair of targets to the other
    size_t views_apart = 0;     // a pair's targets not among the four that are ours
    size_t last_by_primitive_id = 0;  // the last frame's draws whose pixel shader read SV_PrimitiveID
    bool meshes_let_go = true;        // with `pages_let_go`: the passes' views of the game's meshes
    UINT most_refused = 0;            // frames in a row whose triangles the live check refused
    size_t view_depths = 0;           // the last frame's pixels with a view depth beside the word (`view_depth`)
    size_t view_depths_apart = 0;     // more than 1 mm from the drawn depth's, or one where nothing with motion was drawn
    size_t bodies_known = 0;          // `bodies`: soldiers whose record of the frame before must be named
    size_t bodies_wrong = 0;          // another record, none, or a draw told another first record than its own
    std::string bodies_text;          // the wrong ones, named
  };

  const auto run = [&](const Run& arm) {
    if (arm.unchecked) {
      fast::Uninstall();
      DeleteFileW(fast::internal::MarkPath().c_str());
    }
    std::vector<om::MotionShader> rows;
    for (size_t kind = KINDS; kind-- > 0;) {
      Start(&hosts[kind], *ROWS[kind]);
      rows.insert(rows.begin(), hosts[kind].rows[0]);
    }
    rows.push_back(rows[UNITS]);
    rows.back().hash = 0x12345678;  // a soldier's shader whose bytes never come
    om::Shaders shaders = om::internal::state.shaders;
    shaders.shaders = rows;
    shaders.unit_records_compute_shader = hosts[UNITS].unit_records_code;
    shaders.capture_pixel_shader = hosts[DRAPED].capture_code;
    shaders.soldiers = arm.soldiers;
#if !defined(MOTION_RIGID_BASE)
    const auto answers_code = CompileFile("body_answers.cs_5_0");
    if (arm.bodies) shaders.body_answers_shader = answers_code;
#endif
    if (arm.battle_sea) shaders.sea_pixels_shader = hosts[BATTLE_SEA].sea_pixels_code;
    om::internal::drawn_motion_format.store(arm.half ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R32G32_FLOAT);
    om::internal::drawn_depth_format.store(arm.view_depth ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32_FLOAT);
    const uint32_t own_vendor = twattila::dlaa_bridge::gpu_vendor.load();
    if (arm.vendor != 0) twattila::dlaa_bridge::gpu_vendor.store(arm.vendor);
    using twattila::soldier_motion::PrimitiveId;
    const PrimitiveId primitive_id = (arm.soldiers ? arm.soldiers->primitive_id : PrimitiveId::NEVER);
    const bool own_number = primitive_id == PrimitiveId::EVERY_CARD || (primitive_id == PrimitiveId::OTHER_CARDS && arm.vendor != 0);
    om::Install(shaders, [](ID3D11Buffer*, om::View* view) { return MakeView(nullptr, view); });
    // The game's pipelines, as utils::pipeline and ReShade tell of them.
    const auto tell = [&](reshade::api::pipeline_subobject_type type, reshade::api::pipeline_stage stage, uint32_t hash, const void* handle, const std::vector<uint8_t>& code) {
      reshade::api::shader_desc desc = {};
      desc.code = code.data();
      desc.code_size = code.size();
      const reshade::api::pipeline_subobject subobject = {type, 1, &desc};
      renodx::utils::pipeline::PipelineInfo info;
      info.pipeline = {reinterpret_cast<uint64_t>(handle)};
      info.shader_details.push_back({.subobject_index = 0, .shader_hash = hash, .stage = stage});
      om::internal::OnInitPipeline(&info, 1, &subobject);
    };
    tell(reshade::api::pipeline_subobject_type::pixel_shader, reshade::api::pipeline_stage::pixel_shader, 1, game_pixel_shader.Get(), game_pixel_code);
    tell(reshade::api::pipeline_subobject_type::pixel_shader, reshade::api::pipeline_stage::pixel_shader, 3, draped_pixel_shader.Get(), draped_pixel_code);
    tell(reshade::api::pipeline_subobject_type::pixel_shader, reshade::api::pipeline_stage::pixel_shader, 2, plain_pixel_shader.Get(), plain_pixel_code);
    std::optional<sea::Rig> sea_rig;
    if (arm.battle_sea) {
      sea_rig.emplace(hosts[BATTLE_SEA]);
      tell(reshade::api::pipeline_subobject_type::pixel_shader, reshade::api::pipeline_stage::pixel_shader, 4, sea_rig->pixel_shader.Get(), sea_rig->pixel_code);
    }
    const auto tell_layout = [&](auto told, const ComPtr<ID3D11InputLayout>& layout) {
      const reshade::api::pipeline_subobject subobject = {reshade::api::pipeline_subobject_type::input_layout, static_cast<uint32_t>(told.size()), told.data()};
      const auto* subobjects = &subobject;
      Raise<reshade::addon_event::init_pipeline>(static_cast<reshade::api::device*>(&mock_device), reshade::api::pipeline_layout{}, 1u, subobjects,
                                                 reshade::api::pipeline{reinterpret_cast<uint64_t>(layout.Get())});
    };
    tell_layout(ELEMENTS, soldier_layout);
    tell_layout(FOUR_ELEMENTS, four_bones_layout);
    Raise<reshade::addon_event::init_device>(static_cast<reshade::api::device*>(&mock_device));
    // The third target for motion that a size gets is the second pair's first.
    using CreateTexture = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
    static CreateTexture create_texture = nullptr;
    static int targets_asked = 0;
    targets_asked = 0;
    renodx::utils::vtable::Slot<CreateTexture> create_texture_slot = {
        .object = device.Get(), .index = 5, .original = &create_texture,
        .replacement = [](ID3D11Device* of, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) -> HRESULT {
          constexpr UINT BOTH = D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS;
          if (desc->Width == WIDTH && (desc->BindFlags & BOTH) == BOTH && ++targets_asked == 3) return E_OUTOFMEMORY;
          return create_texture(of, desc, data, texture);
        }};
    if (arm.no_pair) renodx::utils::vtable::Install(&create_texture_slot);
    // Two quads in one mesh (the second for a base vertex), each of two triangles that begin with vertices 0 and 3.
    std::array<Vertex, 9> vertices = {};  // the first one before the buffer's offset
    for (size_t at = 0; at + 1 < vertices.size(); ++at) {
      auto& vertex = vertices[at + 1];
      vertex.place = {static_cast<uint16_t>((at & 1) != 0 ? 0x3A66 : 0), static_cast<uint16_t>((at & 2) != 0 ? 0x3CCD : 0), 0, 0x3C00};  // 0.8, 1.2
      vertex.weights = {0, 0, 255, 255};
      vertex.uv = {static_cast<uint16_t>(0x3800 + at), 0x3400};
      vertex.normal = {static_cast<uint8_t>(100 + at), 128, 255, 255};
      vertex.tangent = {255, static_cast<uint8_t>(10 * at), 128, 255};
    }
    constexpr std::array<uint16_t, 18> INDICES = {9, 9, 9, 0, 1, 2, 3, 2, 1, 0, 1, 2, 3, 2, 1, 0, 1, 2};
    std::array<FourBonesVertex, 9> four_bones_vertices = {};
    for (size_t at = 0; at < vertices.size(); ++at) {
      const auto& vertex = vertices[at];
      four_bones_vertices[at] = {.place = vertex.place, .bones = vertex.bones, .weights = vertex.weights, .normal = vertex.normal, .uv = vertex.uv, .tangent = vertex.tangent, .last = {255, 128, 128, 255}};
    }
    const auto mesh = MakeBuffer(sizeof(vertices), D3D11_BIND_VERTEX_BUFFER, vertices.data(), (arm.mesh_written ? D3D11_USAGE_DEFAULT : D3D11_USAGE_IMMUTABLE));
    const auto mesh_twin = MakeBuffer(sizeof(vertices), D3D11_BIND_VERTEX_BUFFER, vertices.data(), D3D11_USAGE_IMMUTABLE);
    const auto four_bones_mesh = MakeBuffer(sizeof(four_bones_vertices), D3D11_BIND_VERTEX_BUFFER, four_bones_vertices.data(), D3D11_USAGE_IMMUTABLE);
    const auto indices = MakeBuffer(sizeof(INDICES), D3D11_BIND_INDEX_BUFFER, INDICES.data(), D3D11_USAGE_IMMUTABLE);
    std::array<ComPtr<ID3D11Texture2D>, 2> pages;
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> page_views;
    std::array<float, 2> page_marks = {};
    D3D11_RASTERIZER_DESC counterclockwise_desc = {};
    raster->GetDesc(&counterclockwise_desc);
    counterclockwise_desc.CullMode = D3D11_CULL_BACK;
    counterclockwise_desc.FrontCounterClockwise = TRUE;
    ComPtr<ID3D11RasterizerState> counterclockwise_raster;
    Require(SUCCEEDED(device->CreateRasterizerState(&counterclockwise_desc, counterclockwise_raster.GetAddressOf())), "a rasterizer state");
    const auto write_page = [&](size_t page, float mark) {
      std::vector<std::array<float, 4>> texels(size_t{PAGE} * 4);
      for (size_t texel = 0; texel < texels.size(); ++texel) texels[texel][texel % 3] = 1.f;
      texels.back() = {mark, mark, mark, mark};
      context->UpdateSubresource(pages[page].Get(), 0, nullptr, texels.data(), PAGE * 16, 0);
      page_marks[page] = mark;
      om::internal::OnTextureWritten(reinterpret_cast<uint64_t>(pages[page].Get()));
    };
    for (size_t page = 0; page < pages.size(); ++page) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = PAGE, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                         .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, pages[page].GetAddressOf()))
                  && SUCCEEDED(device->CreateShaderResourceView(pages[page].Get(), nullptr, page_views[page].GetAddressOf())), "a page");
    }
    frame_number = 1000;
    camera_now = Camera(-0.05f, 1.5f, static_cast<float>(EYE_Z));
    time_now = 1.f;
    Seen seen;
    om::SetFetchVertices(arm.fetch);
    om::SetActive(arm.motion);
    auto& objects = om::internal::state.objects;
    const bool passes = arm.soldiers && !arm.soldiers->passes.pixels.empty();
    // Every compute slot the game's: a reader's Resolve and Target leave them as they are.
    ComPtr<ID3D11Texture2D> filled;
    ComPtr<ID3D11ShaderResourceView> filled_view;
    ComputeSlots game_slots;
    if (passes) {
      constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = 4, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      Require(SUCCEEDED(device->CreateTexture2D(&DESC, nullptr, filled.GetAddressOf()))
                  && SUCCEEDED(device->CreateShaderResourceView(filled.Get(), nullptr, filled_view.GetAddressOf())), "a view for every slot");
      const auto code = CompileText("RWBuffer<uint> written : register(u0); [numthreads(1, 1, 1)] void main() { written[0] = 1u; }", "a compute shader of the game's", "cs_5_0");
      Require(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, game_slots.shader.GetAddressOf())), "a compute shader");
      game_slots.views.fill(filled_view);
      for (auto& output : game_slots.outputs) {
        const auto buffer = MakeBuffer(16, D3D11_BIND_UNORDERED_ACCESS, nullptr);
        constexpr D3D11_UNORDERED_ACCESS_VIEW_DESC VIEW = {.Format = DXGI_FORMAT_R32_UINT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = 4}};
        Require(SUCCEEDED(device->CreateUnorderedAccessView(buffer.Get(), &VIEW, output.GetAddressOf())), "an output for every slot");
      }
      for (auto& constants : game_slots.constants) constants = MakeBuffer(16, D3D11_BIND_CONSTANT_BUFFER, nullptr);
    }
    const auto read = [&](bool resolve, bool target) {
      if (!passes) return;
      BindComputeSlots(game_slots);
      if (resolve) om::Resolve(context.Get(), frame_number);
      if (target) {
        const auto* before = objects.drawn_motion.Get();
        const auto targets = om::Target(context.Get(), frame_number);
        seen.resolves += (objects.drawn_motion.Get() != before ? 1u : 0u);
        seen.bindings_apart += (targets.drawn_motion != objects.drawn_motion_srv || targets.drawn_depth != objects.drawn_depth_srv ? 1u : 0u);
        seen.views_apart += (om::internal::DrawnTargetView(reinterpret_cast<uint64_t>(objects.drawn_motion_rtv.Get()), twattila::dxbc::MOTION_TARGET)
                                     && om::internal::DrawnTargetView(reinterpret_cast<uint64_t>(objects.drawn_depth_rtv.Get()), twattila::dxbc::MOTION_DEPTH_TARGET)
                                 ? 0u
                                 : 1u);
      }
      seen.bindings_apart += WrongComputeSlots(game_slots);
      BindComputeSlots({});
    };
    std::array<std::map<size_t, uint32_t>, 2> body_records;  // `bodies`: each soldier's record, this frame and the last
    constexpr D3D11_TEXTURE2D_DESC ANSWERS_DESC = {.Width = 1024, .Height = 384, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {1, 0}, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    ComPtr<ID3D11Texture2D> body_texture;
    ComPtr<ID3D11UnorderedAccessView> body_uav;
    Require(SUCCEEDED(device->CreateTexture2D(&ANSWERS_DESC, nullptr, body_texture.GetAddressOf())) && SUCCEEDED(device->CreateUnorderedAccessView(body_texture.Get(), nullptr, body_uav.GetAddressOf())), "the answers");
    for (int frame = 0; frame < arm.frames; ++frame) {
      if (frame == arm.bytes_from) {
        tell(reshade::api::pipeline_subobject_type::vertex_shader, reshade::api::pipeline_stage::vertex_shader, SOLDIER.hash, hosts[UNITS].game_shader.Get(), hosts[UNITS].game_code);
        tell(reshade::api::pipeline_subobject_type::vertex_shader, reshade::api::pipeline_stage::vertex_shader, SOLDIER_FOUR_BONES.hash, hosts[FOUR_BONES].game_shader.Get(), hosts[FOUR_BONES].game_code);
      }
      om::ClearMotionTargets();
      if (objects.soldiers.passes) seen.most_refused = std::max(seen.most_refused, objects.soldiers.passes->frames_refused);
      if (frame == arm.frames - 1) {  // presents without a soldier: this frame's draws copy their pages anew
        for (uint64_t present = 0; present < twattila::soldier_motion::PAGE_KEPT_FRAMES; ++present) om::ClearMotionTargets();
        seen.pages_held = !objects.soldiers.pages.pages.empty();
        om::ClearMotionTargets();
        seen.pages_let_go = objects.soldiers.pages.pages.empty();
        seen.meshes_let_go = !objects.soldiers.passes || objects.soldiers.passes->mesh_views.views.empty();
      }
      om::SetActive(arm.motion);
      if (frame == arm.resized_before) objects.motion_size = {1, 1};
      const float camera_x = 0.05f * static_cast<float>(frame);
      BeginFrame(Camera(camera_x, 1.5f, static_cast<float>(EYE_Z)), arm.step);
      for (const auto& view : color_views) context->ClearRenderTargetView(view.Get(), std::array<float, 4>{}.data());
      const bool last_frame = frame == arm.frames - 1;
      struct Drawn {
        std::vector<std::array<double, 2>> places;  // an instance's x and y; none: not to be seen
        float page_mark = 0.f;
        UINT first_index = 0;
        INT base_vertex = 0;
        size_t mesh = 0;  // draws with one number here are known by the same mesh key, and with one `material` by that
        size_t material = 0;
        ID3D11Buffer* vertices = nullptr;
        UINT stride = 0;
        bool primitive = false;
      };
      std::vector<Drawn> drawn_soldiers;  // those with numbers, as soldiers.draws
      size_t thing = 0;
      const auto place_of = [&](size_t of) { return std::array<double, 2>{-9.0 + (static_cast<double>(of % 18) * 1.0) + (0.02 * (arm.last_at_rest ? (std::min)(frame, arm.frames - 2) : frame)), -3.5 + (1.6 * static_cast<double>(of / 18))}; };
      const auto draw_other = [&](size_t kind) {
        if (arm.sea_alone) return;
        const Host& host = hosts[kind];
        const auto [x, y] = place_of(thing++);
        const Rows placed = At(x, y, 0.0);
        std::vector<float> vertex(host.vertex_stride / 4 * 3);
        for (size_t at = 0; at < vertex.size(); ++at) vertex[at] = 0.3f + (0.1f * static_cast<float>(at % 4));
        for (size_t of = 0; of < 3; ++of) {
          float* position = &vertex[((of * host.vertex_stride) + host.vertex_offsets.at("POSITION0")) / 4];
          position[0] = (of == 1 ? WIDE : 0.f);
          position[1] = (of == 2 ? TALL : 0.f);
          position[3] = 1.f;
        }
        BindGame(host, MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data()).Get(),
                 MakeBuffer(sizeof(Rows), D3D11_BIND_VERTEX_BUFFER, &placed).Get(), depth_less.Get());
        if (kind == DRAPED || kind == SEA) context->PSSetShader(draped_pixel_shader.Get(), nullptr, 0);
        if (kind == SEA) {
          const std::array<ID3D11ShaderResourceView*, 3> waves = {page_views[0].Get(), page_views[1].Get(), page_views[0].Get()};
          context->VSSetShaderResources(1, static_cast<UINT>(waves.size()), waves.data());
        }
        om::internal::ForgetKeptSlots();
        Command command = MakeCommand(host, 3, 1, 0, static_cast<UINT>(thing));
        command.callback_data = &rows[kind];
        bool draw_again = false;
        if (arm.motion && !om::internal::DrawObjectMotion(command, &draw_again)) om::internal::RestoreBindings(context.Get());
        if (arm.motion) {
          ComPtr<ID3D11GeometryShader> bound;
          context->GSGetShader(bound.GetAddressOf(), nullptr, nullptr);
          seen.wrong_bindings += (bound ? 1u : 0u);
          if (bound) context->GSSetShader(nullptr, nullptr, 0);
        }
        context->DrawInstanced(3, 1, 0, 0);
      };
      // `hidden` instances that show nothing before the `shown` ones. `again`: the game's bindings of the draw before stay.
      enum class Special : uint8_t { NONE, TWIN, FOUR, GEOMETRY };
      const auto draw_soldiers = [&](UINT hidden, UINT shown, size_t page, size_t mesh_of, bool numbers_fit = true, bool again = false, size_t row = UNITS, Special special = Special::NONE) {
        if (arm.sea_alone) return;
        const UINT instances = hidden + shown;
        std::vector<Instance> rows_of(size_t{instances} + 2);  // from instance 2 on
        std::vector<std::array<double, 2>> places(instances, std::array<double, 2>{NAN, NAN});
        for (UINT index = hidden; index < instances; ++index) {
          places[index] = place_of(thing++);
          const Rows placed = At(places[index][0], places[index][1], 0.0);
          std::ranges::copy(placed, rows_of[size_t{index} + 2].begin());
        }
        const auto instance_buffer = MakeBuffer(static_cast<UINT>(rows_of.size() * sizeof(Instance)), D3D11_BIND_VERTEX_BUFFER, rows_of.data());
        // Today's draw with it: its pixel shader reads what that geometry shader does not hand on.
        const bool by_the_games = special == Special::GEOMETRY;
        if (by_the_games && arm.motion && (!arm.soldiers || arm.no_pair)) return;
        const bool four = special == Special::FOUR;
        const auto& game_layout = (four ? four_bones_layout : soldier_layout);
        const std::array<ID3D11Buffer*, 2> buffers = {(four ? four_bones_mesh : (special == Special::TWIN ? mesh_twin : mesh)).Get(), instance_buffer.Get()};
        const std::array<UINT, 2> strides = {(four ? static_cast<UINT>(sizeof(FourBonesVertex)) : static_cast<UINT>(sizeof(Vertex))), sizeof(Instance)};
        const UINT first_instance = (arm.fetch ? 0u : 2u);  // a first instance goes the game's way
        const std::array<UINT, 2> offsets = {strides[0], (2 - first_instance) * static_cast<UINT>(sizeof(Instance))};
        if (!again) {
          BindGame(hosts[four ? FOUR_BONES : UNITS], nullptr, nullptr, depth_less.Get());
          context->IASetInputLayout(game_layout.Get());
          if (by_the_games) context->GSSetShader(game_geometry.Get(), nullptr, 0);
          context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, INDEX_OFFSET);
          context->PSSetShaderResources(0, 1, page_views[mesh_of].GetAddressOf());  // the material: each mesh its own
          if (mesh_of != 0) {  // its back sides not drawn, its front named the other way round
            context->RSSetState(counterclockwise_raster.Get());
          }
          context->PSSetShader((numbers_fit ? game_pixel_shader : plain_pixel_shader).Get(), nullptr, 0);
          context->VSSetShaderResources(0, 1, page_views[page].GetAddressOf());
          om::internal::ForgetKeptSlots();
        }
        context->IASetVertexBuffers(0, 2, buffers.data(), strides.data(), offsets.data());
        seen.kept_wrong += om::internal::WrongKeptSlots(context.Get());
        using Indexed = renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments>;
        const UINT first_index = (mesh_of == 0 ? 0u : 6u);  // behind the buffer's INDEX_OFFSET
        const INT base_vertex = (mesh_of == 0 ? 0 : 4);
        Indexed command = {.cmd_list = &cmd_list,
                           .arguments = {.index_count = 6, .instance_count = instances, .first_index = first_index, .vertex_offset = base_vertex, .first_instance = first_instance},
                           .callback_data = &rows[four ? FOUR_BONES : row]};
        ++seen.soldier_draws;
        if (arm.motion) {
          const size_t before = objects.soldiers.draws.size();
          bool draw_again = false;
          if (last_frame) {
            context_calls = {};
            CountContextCalls(context1.Get(), true);
          }
          const bool in_draw = om::internal::DrawObjectMotion(command, &draw_again);
          if (last_frame) {
            CountContextCalls(context1.Get(), false);
            seen.calls = context_calls;
            seen.frame_calls.maps += context_calls.maps;
            seen.frame_calls.binds += context_calls.binds;
            seen.frame_calls.draws += context_calls.draws;
            seen.frame_calls.asks += context_calls.asks;
          }
          if (!in_draw) om::internal::RestoreBindings(context.Get());
          const auto& soldiers = objects.soldiers;
          const bool numbered = soldiers.draws.size() == before + 1;
          ComPtr<ID3D11GeometryShader> bound_geometry;
          context->GSGetShader(bound_geometry.GetAddressOf(), nullptr, nullptr);
          ComPtr<ID3D11VertexShader> bound_vertex;
          context->VSGetShader(bound_vertex.GetAddressOf(), nullptr, nullptr);
          ComPtr<ID3D11Buffer> bound_record;
          UINT first = 0;
          UINT count = 0;
          context1->VSGetConstantBuffers1(om::internal::RECORD_SLOT, 1, bound_record.GetAddressOf(), &first, &count);
          if (numbered) {
            const auto& entry = soldiers.draws.back();
#if !defined(MOTION_RIGID_BASE)
            if (arm.bodies) {
              const auto body = om::TakeBodyRecord(indices.Get(), INDEX_OFFSET, command.arguments);
              seen.bodies_wrong += (body.first == entry.first_record && body.frame == om::internal::BodyFrame(frame_number) ? 0u : 1u);
              for (UINT index = hidden; index < instances; ++index) body_records[0][thing - instances + index] = body.first + index;
            }
#endif
            const bool primitive = entry.number == twattila::soldier_motion::NumberForm::PRIMITIVE;
            const auto version = std::ranges::find_if(soldiers.shaders->versions, [&](const auto& known) {
              const auto& [of, made] = known;
              return bound_vertex == (primitive ? made->with_record : made->with_vertex_number)
                     || (made->fetch && bound_vertex == (primitive ? made->fetch->with_record : made->fetch->with_vertex_number));
            });
            const bool right = version != soldiers.shaders->versions.end() && bound_record == soldiers.records.first_records && first == entry.first_record / 4 && count == 16
                               && (arm.wait_checked || primitive == (own_number || arm.soldiers->find != nullptr))
                               && (entry.by_geometry ? bound_geometry && bound_geometry.Get() == arm.soldiers->find(version->second->pattern) : !bound_geometry)
                               && (arm.wait_checked || entry.by_geometry == (primitive && !own_number && !arm.soldiers->primitive_id_first));
            seen.wrong_bindings += (right ? 0u : 1u);
            const bool fetches = version != soldiers.shaders->versions.end() && version->second->fetch
                                 && (bound_vertex == version->second->fetch->with_record || bound_vertex == version->second->fetch->with_vertex_number);
            ComPtr<ID3D11InputLayout> bound_layout;
            context->IAGetInputLayout(bound_layout.GetAddressOf());
            seen.wrong_layouts += (bound_layout == (fetches ? soldiers.shaders->fetch_layout : game_layout) ? 0u : 1u);
            seen.fetched += (last_frame && fetches ? 1u : 0u);
            seen.trimmed += (right && version->first.second != twattila::soldier_motion::EVERY_PART ? 1u : 0u);
            ++seen.numbered;
            seen.by_vertex += (primitive ? 0u : 1u);
            seen.by_primitive_id += (primitive && !bound_geometry ? 1u : 0u);
            seen.with_geometry += (bound_geometry ? 1u : 0u);
            seen.last_with_geometry += (last_frame && bound_geometry ? 1u : 0u);
            seen.last_by_primitive_id += (last_frame && primitive && !bound_geometry ? 1u : 0u);
            seen.early += (frame < arm.bytes_from ? 1u : 0u);
            drawn_soldiers.push_back({.places = places, .page_mark = page_marks[page], .first_index = first_index, .base_vertex = base_vertex,
                                      .mesh = (special == Special::NONE ? mesh_of : 1 + static_cast<size_t>(special)), .material = mesh_of, .vertices = buffers[0], .stride = strides[0], .primitive = primitive});
          } else {
            seen.wrong_bindings += (bound_geometry != (by_the_games ? game_geometry : nullptr) || bound_record ? 1u : 0u);
          }
          if (bound_geometry && !numbered && !by_the_games) context->GSSetShader(nullptr, nullptr, 0);
        }
        context->DrawIndexedInstanced(6, instances, first_index, base_vertex, first_instance);
        if (by_the_games) context->GSSetShader(nullptr, nullptr, 0);
      };
      write_page(0, 1.f + static_cast<float>(frame));
      if (frame == 0) write_page(1, 100.f);  // rests from here on
      draw_other(RIGID);
      // Behind the first moving draw, which makes the add-on's passes: a table before them is dropped (SetSoldierKeys).
      if (arm.keys && !(arm.last_at_rest && last_frame)) {
        namespace plugin = twattila::attila64_plugin;
        constexpr uint32_t WHO = 512;  // more than the frame's things
        constexpr uint32_t SLOTS = 65536;
        const auto table_frame = static_cast<uint32_t>(frame + 1);
        std::vector<plugin::SoldierKeySlot> keys(SLOTS);
        for (uint32_t who = 0; who < WHO; ++who) {
          const auto [x, y] = place_of(who);
          const auto bits = std::bit_cast<std::array<uint32_t, 12>>(At(x, y, 0.0));
          std::array<uint32_t, 12> words = {};
          std::ranges::transform(bits, words.begin(), [](uint32_t word) { return plugin::SoldierKeyWord(word); });
          const plugin::SoldierKey row_key = plugin::SoldierKeyOf(words.data());
          uint32_t place = row_key.low & (SLOTS - 1);
          for (uint32_t probe = 1; keys[place].frame != 0; ++probe) {
            Require(probe != plugin::SOLDIER_KEY_PROBES, "room in the table");
            place = (place + probe) & (SLOTS - 1);
          }
          keys[place] = {.key_low = row_key.low, .key_high_frame = plugin::SoldierKeyHighFrame(row_key, table_frame), .who = who + 1, .frame = table_frame};
        }
        om::SetSoldierKeys(table_frame, keys, std::vector<std::array<float, 4>>(WHO, {-0.02f, 0.f, 0.f, (frame == 0 ? 0.f : 1.f)}));
      }
      draw_soldiers(0, 5, 0, 0);
      draw_soldiers(0, 3, 0, 1);
      draw_soldiers(0, 2, 1, 0, true, false, UNITS, Special::TWIN);
      draw_other(WIND);
      draw_other(DRAPED);
      draw_soldiers(110000, 3, 1, 1);
      draw_soldiers(1, 4, 0, 0, false);  // no room in its pixel shader
      draw_soldiers(0, 2, 0, 0, true, false, KINDS);  // the old way, from the page of the next one
      draw_soldiers(0, 1, 0, 0);
      if (arm.battle_sea) {
        // Low waves round the eye's own middle: half the things stand in them.
        const double time = time_now;
        sea_rig->Write(sea::MakeGrid({camera_x, EYE_Z + sea::MIDDLE}, time, sea::SPOKES, 0.1), sea::SPOKES, sea::MakeIndices(sea::SPOKES));
        sea_rig->Bind(hosts[BATTLE_SEA], sea::SPOKES);
        sea_rig->Draw(sea::SPOKES, &rows[BATTLE_SEA]);
      }
      seen.resolves = 0;
      if (arm.readers == Run::Readers::MIDDLE) read(false, true);
      write_page(0, 50.f + static_cast<float>(frame));  // packed again inside the frame
      draw_soldiers(0, 6, 0, 1);
      draw_soldiers(0, 2, 0, 0, true, false, UNITS, Special::GEOMETRY);
      draw_other(SEA);
      draw_soldiers(0, 2, 0, 0, true, false, UNITS, Special::FOUR);
      draw_other(DRAPED);
      draw_other(RIGID);
      if (arm.motion) {  // any other draw of the game's
        om::internal::RestoreBindings(context.Get());
        ComPtr<ID3D11GeometryShader> bound_geometry;
        context->GSGetShader(bound_geometry.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Buffer> bound_record;
        context->VSGetConstantBuffers(om::internal::RECORD_SLOT, 1, bound_record.GetAddressOf());
        ComPtr<ID3D11VertexShader> bound_vertex;
        context->VSGetShader(bound_vertex.GetAddressOf(), nullptr, nullptr);
        seen.left += (bound_geometry || bound_record || bound_vertex != hosts[RIGID].game_shader ? 1u : 0u);
      }
      if (arm.readers == Run::Readers::LATE) read(true, false);
      draw_soldiers(0, 2, 0, 0);
      if (arm.fetch) {  // a ray capture behind it
        om::RestoreInputLayout(context.Get());
        ComPtr<ID3D11InputLayout> bound_layout;
        context->IAGetInputLayout(bound_layout.GetAddressOf());
        seen.wrong_layouts += (bound_layout == soldier_layout ? 0u : 1u);
      }
      draw_soldiers(0, 2, 0, 0, true, true);
      draw_soldiers(0, 2, 0, 0, true, true);
      if (arm.last_at_rest && last_frame) draw_soldiers(0, 1, 0, 0);
      if (arm.mesh_written) {
        const auto* before = objects.drawn_motion.Get();
        Raise<reshade::addon_event::update_buffer_region>(static_cast<reshade::api::device*>(&mock_device), static_cast<const void*>(vertices.data()),
                                                          reshade::api::resource{reinterpret_cast<uint64_t>(mesh.Get())}, uint64_t{0}, uint64_t{sizeof(vertices)});
        seen.resolves += (objects.drawn_motion.Get() != before ? 1u : 0u);
        constexpr std::array<uint8_t, sizeof(vertices)> NOTHING = {};
        context->UpdateSubresource(mesh.Get(), 0, nullptr, NOTHING.data(), 0, 0);
      }
#if !defined(MOTION_RIGID_BASE)
      if (arm.bodies) {
        BindComputeSlots(game_slots);
        const auto told = om::WriteBodies(context.Get(), frame_number, body_uav.Get());
        seen.bindings_apart += WrongComputeSlots(game_slots);
        BindComputeSlots({});
        seen.bodies_wrong += (told.frame == om::internal::BodyFrame(frame_number) && told.soldiers_now != 0 && (told.soldiers_last != 0) == (frame != 0) ? 0u : 1u);
        const auto bytes = ReadTexture(body_texture.Get(), 4);
        // The plugin's numbers name a soldier from his second frame on. By place (soldier_past.hlsli SOLDIER_SEEN) one who moves is known from
        // his third: a record only seen, without a velocity, is found by nothing but the same rows, and its guesses are made in the second.
        const bool known = frame >= (arm.keys ? 1 : 2);
        for (const auto& [soldier, record] : body_records[0]) {
          const auto before = body_records[1].find(soldier);
          uint32_t word = 0;
          std::memcpy(&word, &bytes[size_t{record} * 4], 4);
          const uint32_t right = (known && before != body_records[1].end() ? before->second + 1 : 0u);
          seen.bodies_known += (right != 0 ? 1u : 0u);
          seen.bodies_wrong += (word == right ? 0u : 1u);
          if (word != right) seen.bodies_text += std::format(" [frame {}, soldier {}, record {}: 0x{:X} for 0x{:X}]", frame, soldier, record, word, right);
        }
        body_records[1] = std::exchange(body_records[0], {});
      }
#endif
      if (arm.readers != Run::Readers::LATE) EndFrame();
      if (arm.other_triangles && frame >= 2 && frame <= 6) {
        for (auto& draw : objects.soldiers.draws) ++draw.base_vertex;
      }
      // The late ones: their frame's end is the present alone, but for the frame that is looked at.
      if (arm.readers != Run::Readers::LATE || last_frame) read(false, true);
      if (arm.mesh_written) context->UpdateSubresource(mesh.Get(), 0, nullptr, vertices.data(), 0, 0);
      seen.pictures.clear();
      for (const auto& color : colors) seen.pictures.push_back(ReadTexture(color.Get(), 16));
      seen.pictures.push_back(ReadTexture(depth_texture.Get(), 4));
      for (const auto& picture : seen.pictures) seen.digests.push_back(Digest(picture));
      if (!arm.motion) continue;
      seen.format = objects.drawn_motion_format;
      seen.pictures.push_back(ReadTexture(objects.drawn_motion.Get(), (seen.format == DXGI_FORMAT_R16G16_FLOAT ? 4u : 8u)));
      seen.pictures.back().resize(size_t{WIDTH} * HEIGHT * 8);  // read as 32 bits below; 16 bits are a failure of their own (seen.format)
      if (arm.view_depth) {
        // The words alone, as the pictures of the other arms; the view depths against the drawn depth's (Camera: near 1, far 1000; its step at 20 m: 0.02 mm).
        const auto both = ReadTexture(objects.drawn_depth.Get(), 8);
        auto& words = seen.pictures.emplace_back(both.size() / 2);
        const auto& depths = seen.pictures[3];
        seen.view_depths = 0;
        seen.view_depths_apart = 0;
        for (size_t at = 0; at < words.size(); at += 4) {
          std::array<float, 2> texel = {};
          std::memcpy(texel.data(), &both[at * 2], 8);
          std::memcpy(&words[at], texel.data(), 4);
          uint32_t depth = 0;
          std::memcpy(&depth, &depths[at], 4);
          constexpr double SCALE = 1000.0 / 999.0;
          const double truth = (texel[0] == 0.f ? 0.0 : SCALE / (SCALE - (static_cast<double>(depth & 0xFFFFFF) / 16777215.0)));
          seen.view_depths += (texel[0] != 0.f ? 1u : 0u);
          seen.view_depths_apart += (std::fabs(texel[1] - truth) <= 1e-3 ? 0u : 1u);
        }
      } else {
        seen.pictures.push_back(ReadTexture(objects.drawn_depth.Get(), 4));
      }
      const auto& soldiers = objects.soldiers;
      seen.grown = std::max(seen.grown, soldiers.records.grown);
      seen.copied = std::max(seen.copied, soldiers.meshes_copied);
      if (drawn_soldiers.size() != soldiers.draws.size()) {  // another frame's among them
        ++seen.wrong_entries;
      } else if (!drawn_soldiers.empty()) {
        const auto& side = soldiers.records.sides[soldiers.records.index];
        const auto record_bytes = ReadBuffer(side.buffer.Get(), side.count * 64);
        std::map<UINT, float> slots;  // by slot: its last texel
        for (size_t at = 0; at < soldiers.draws.size(); ++at) {
          const auto& entry = soldiers.draws[at];
          const auto& truth = drawn_soldiers[at];
          D3D11_BUFFER_DESC mesh_desc = {};
          if (entry.vertex_buffer) entry.vertex_buffer->GetDesc(&mesh_desc);
          const bool same_mesh = std::ranges::all_of(std::views::iota(size_t{0}, at), [&](size_t other) {
            return (soldiers.draws[other].mesh == entry.mesh) == (drawn_soldiers[other].mesh == truth.mesh)
                   && (soldiers.draws[other].material == entry.material) == (drawn_soldiers[other].material == truth.material);
          });
          const bool right = entry.records == truth.places.size() && entry.first_index == truth.first_index && entry.index_count == 6 && entry.base_vertex == truth.base_vertex
                             && entry.index_buffer == indices && entry.index_format == DXGI_FORMAT_R16_UINT && entry.index_offset == INDEX_OFFSET && entry.vertex_buffer.Get() == truth.vertices
                             && entry.vertex_offset == truth.stride && entry.vertex_stride == truth.stride && entry.layout.position == 0 && entry.layout.bones == 8 && entry.layout.weights == 12
                             && entry.four_bones == (truth.stride == sizeof(FourBonesVertex)) && entry.page_width == PAGE && entry.cull == (truth.material == 0 ? D3D11_CULL_NONE : D3D11_CULL_FRONT) && (mesh_desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0 && same_mesh;
          seen.wrong_entries += (right ? 0u : 1u);
          if (entry.page == twattila::soldier_motion::NO_SLOT) {
            ++seen.wrong_pages;
            continue;
          }
          if (!slots.contains(entry.page)) {
            const D3D11_TEXTURE2D_DESC desc = {.Width = PAGE, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {1, 0}};
            ComPtr<ID3D11Texture2D> slice;
            Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, slice.GetAddressOf())), "a slot's copy");
            context->CopySubresourceRegion(slice.Get(), 0, 0, 0, 0, soldiers.pages.copies.Get(), entry.page, nullptr);
            const auto texels = ReadTexture(slice.Get(), 16);
            std::memcpy(&slots[entry.page], &texels[texels.size() - 4], 4);
          }
          seen.wrong_pages += (slots[entry.page] == truth.page_mark ? 0u : 1u);
        }
        seen.page_slots = std::max(seen.page_slots, slots.size());
        // Every pixel that carries numbers.
        std::vector<bool> shown(side.count, false);
        const auto& motion = seen.pictures[4];
        const auto& marks = seen.pictures[5];
        const auto& depths = seen.pictures[3];
        for (size_t at = 0; at < size_t{WIDTH} * HEIGHT; ++at) {
          float mark = 0.f;
          std::memcpy(&mark, &marks[at * 4], 4);
          if (mark < 2.f) continue;
          ++seen.pixels;
          std::array<float, 2> numbers = {};
          std::memcpy(numbers.data(), &motion[at * 8], 8);
          uint32_t depth = 0;
          std::memcpy(&depth, &depths[at * 4], 4);
          seen.wrong_mark += (std::fabs((mark - 2.f) - (static_cast<double>(depth & 0xFFFFFF) / 16777215.0)) > 4.0e-7 ? 1u : 0u);
          const auto record = static_cast<size_t>(numbers[0]);
          const auto entry = std::ranges::find_if(soldiers.draws, [&](const auto& draw) { return record >= draw.first_record && record < size_t{draw.first_record} + draw.records; });
          if (entry == soldiers.draws.end() || static_cast<float>(record) != numbers[0]) {
            ++seen.wrong_record;
            continue;
          }
          const auto& truth = drawn_soldiers[static_cast<size_t>(entry - soldiers.draws.begin())];
          seen.largest_record = std::max(seen.largest_record, numbers[0]);
          std::array<float, 12> streamed = {};
          std::memcpy(streamed.data(), &record_bytes[record * 64], sizeof(streamed));
          const auto [x, y] = truth.places[record - entry->first_record];
          const double at_x = camera_x + (((2.0 * (static_cast<double>(at % WIDTH) + 0.5) / WIDTH) - 1.0) * -EYE_Z);
          const double at_y = 1.5 + ((1.0 - (2.0 * (static_cast<double>(at / WIDTH) + 0.5) / HEIGHT)) * -EYE_Z * 9.0 / 16.0);
          const double u = (at_x - x) / WIDE;
          const double v = (at_y - y) / TALL;
          constexpr double EDGE = 2e-3;
          const bool here = u > -EDGE && u < 1.0 + EDGE && v > -EDGE && v < 1.0 + EDGE && streamed[3] == static_cast<float>(x) && streamed[7] == static_cast<float>(y);
          seen.wrong_record += (here ? 0u : 1u);
          if (here) shown[record] = true;
          const float second = (truth.primitive ? 1.f : 3.f);
          seen.wrong_triangle += ((u + v < 1.0 - EDGE && numbers[1] != 0.f) || (u + v > 1.0 + EDGE && numbers[1] != second) || (numbers[1] != 0.f && numbers[1] != second) ? 1u : 0u);
        }
        for (size_t at = 0; at < soldiers.draws.size(); ++at) {
          for (size_t index = 0; index < drawn_soldiers[at].places.size(); ++index) {
            if (std::isnan(drawn_soldiers[at].places[index][0])) continue;
            ++seen.instances;
            seen.instances_seen += (shown[soldiers.draws[at].first_record + index] ? 1u : 0u);
          }
        }
      }
      if (frame == arm.device_goes_after) {
        om::OnDestroyDevice(device.Get());
        seen.objects_left += (objects.soldiers.shaders || !objects.soldiers.draws.empty() || objects.soldiers.records.first_records || objects.soldiers.pages.copies || om::internal::state.soldier.record
                                      || om::internal::state.in_draw.our_vs_record
                                  ? 1u
                                  : 0u);
      }
      if (frame == arm.off_after) {
        om::internal::RestoreBindings(context.Get());
        om::SetActive(false);
        om::ClearMotionTargets();
        const std::unique_lock lock(om::internal::state.mutex);
        objects = {};
        for (auto& view : om::internal::drawn_target_views) view.store(0, std::memory_order_relaxed);
      }
      Sleep(20);  // the trimmed versions
      const auto checked = [] {
        const std::shared_lock lock(fast::internal::asked.mutex);
        const auto& state = fast::internal::state;
        return state.phase == fast::internal::Phase::STOPPED || (!fast::internal::asked.patterns.empty() && state.pattern_of.size() == fast::internal::asked.patterns.size()
                                                                 && std::ranges::all_of(state.pattern_of, [&](uint32_t at) { return state.patterns[at].checked; }));
      };
      for (int present = 0; arm.wait_checked && frame < arm.frames - 2 && present < 1000 && !checked(); ++present) {
        om::ClearMotionTargets();
        Sleep(2);
      }
    }
    om::SetActive(false);
    om::ClearMotionTargets();
    seen.objects_left += objects.soldiers.draws.size();
    om::Uninstall();
    om::internal::drawn_motion_format.store(DXGI_FORMAT_R32G32_FLOAT);
    om::internal::drawn_depth_format.store(DXGI_FORMAT_R32_FLOAT);
    if (arm.no_pair) renodx::utils::vtable::Uninstall(&create_texture_slot);
    twattila::dlaa_bridge::gpu_vendor.store(own_vendor);
    return seen;
  };

  const twattila::soldier_motion::GeometryNumbers by_vertex = {};
  // As the add-on hands them in: SV_PrimitiveID on other cards, the geometry shader on NVIDIA's.
  auto by_card = with_geometry;
  by_card.primitive_id = twattila::soldier_motion::PrimitiveId::OTHER_CARDS;
  const twattila::soldier_motion::GeometryNumbers by_primitive_id = {.primitive_id = twattila::soldier_motion::PrimitiveId::EVERY_CARD};
  // The first second after a start (SoldierNumber=first): NVIDIA's shader has no answer yet, nor is it gone.
  const twattila::soldier_motion::GeometryNumbers no_answer_yet = {
      .primitive_id_first = true, .ask = fast::Ask, .find = [](uint32_t) -> ID3D11GeometryShader* { return nullptr; }, .gone = [](uint32_t) { return false; }};
  auto card_first = by_card;
  card_first.primitive_id_first = true;
  auto nvidia_first = with_nvidia;
  nvidia_first.primitive_id_first = true;
  // The pictures of a run (530 MB) are kept no longer than a row reads them: here from target `first` on.
  const auto keep_from = [](Seen seen, size_t first) {
    for (size_t target = 0; target < first; ++target) seen.pictures[target] = {};
    return seen;
  };
  // What the scenes are held against, made for the first that asks.
  const auto once = [&](std::optional<Seen>* made, const Run& arm, size_t first = 0) -> const Seen& {
    if (!*made) made->emplace(keep_from(run(arm), first));
    return **made;
  };
  bool scene_found = false;
  const auto asked = [&scene_found](std::string_view scene) {
    if (!only_scene.empty() && scene != only_scene) return false;
    scene_found = true;
    return true;
  };
  std::optional<Seen> made_game;
  std::optional<Seen> made_today;
  const auto the_game = [&]() -> const Seen& { return once(&made_game, {.name = "the game's own draws", .motion = false}); };
  const auto as_today = [&]() -> const Seen& { return once(&made_today, {.name = "today's"}, 4); };
  // The game's, or in which frame which target (three pictures, the depth) is another one, and where in the last frame.
  const auto picture_text = [](const Seen& seen, const Seen& game) -> std::string {
    if (seen.digests == game.digests) return "the game's";
    std::string text = "NOT the game's (frame/target";
    for (size_t at = 0; at < game.digests.size(); ++at) {
      if (at >= seen.digests.size() || seen.digests[at] != game.digests[at]) text += std::format(" {}/{}", at / 4, at % 4);
    }
    for (size_t target = 0; target < 4; ++target) {
      const size_t bytes = game.pictures[target].size() / (size_t{WIDTH} * HEIGHT);
      size_t apart = 0;
      std::string first;  // as numbers
      std::array<size_t, 4> box = {WIDTH, HEIGHT, 0, 0};
      for (size_t at = 0; at < size_t{WIDTH} * HEIGHT; ++at) {
        if (std::memcmp(&seen.pictures[target][at * bytes], &game.pictures[target][at * bytes], bytes) == 0) continue;
        for (size_t channel = 0; apart == 0 && channel < bytes / 4; ++channel) {
          std::array<float, 2> values = {};
          std::memcpy(&values[0], &seen.pictures[target][(at * bytes) + (channel * 4)], 4);
          std::memcpy(&values[1], &game.pictures[target][(at * bytes) + (channel * 4)], 4);
          first += std::format(" {} for {}", values[0], values[1]);
        }
        ++apart;
        box = {(std::min)(box[0], at % WIDTH), (std::min)(box[1], at / WIDTH), (std::max)(box[2], at % WIDTH), (std::max)(box[3], at / WIDTH)};
      }
      if (apart != 0) text += std::format("; {}: {} pixels in {},{} to {},{}, the first{}", target, apart, box[0], box[1], box[2], box[3], first);
    }
    return text + ")";
  };
  const std::string TITLE = "T-NUMBERS ";
  const int failures_before = failures;
  // Every shader that reads its vertices itself draws with one input layout, made with the first of them: the worker makes later ones while the game's
  // thread draws with it. Here on this thread, one after the other.
  if (asked("the shaders' jobs")) {
    the_game();
    as_today();
    namespace numbers = twattila::soldier_motion;
    const auto said = std::make_shared<numbers::InputLayout>();
    std::array<UINT, 2> next_offsets = {};
    for (const auto& element : ELEMENTS) {
      said->elements.push_back({.name = element.semantic, .index = element.semantic_index, .format = static_cast<DXGI_FORMAT>(element.format), .slot = element.buffer_binding,
                                .offset = twattila::vertex_fetch::ElementOffset(element.offset, reshade::api::format_row_pitch(element.format, 1), &next_offsets[element.buffer_binding]),
                                .step = element.instance_step_rate});
    }
    numbers::NumberShaders shaders;
    shaders.device = device;
    shaders.ordered = true;
    const auto ask = [&] { return numbers::AskFetch(said, sizeof(Vertex), sizeof(Instance), &shaders, shaders.untrimmed.back()); };
    ComPtr<ID3D11InputLayout> fetch_layout;
    ComPtr<ID3D11InputLayout> order_layout;
    size_t made = 0;
    size_t apart = 0;
    constexpr size_t VERSIONS = 3;
    for (size_t version = 0; version < VERSIONS; ++version) {
      numbers::AddNumberShader(hosts[UNITS].game_code, &shaders);
      ask();
      numbers::internal::MakeWanted(&shaders);
      made += (ask() == numbers::GameWay::NONE && shaders.untrimmed.back()->fetch->with_order ? 1u : 0u);
      if (version == 0) {
        fetch_layout = shaders.fetch_layout;
        order_layout = shaders.order_layout;
      }
      apart += (shaders.fetch_layout != fetch_layout ? 1u : 0u) + (shaders.order_layout != order_layout ? 1u : 0u);
    }
    Check(made == VERSIONS && fetch_layout && order_layout && apart == 0, "T-NUMBERS one input layout for all shaders that read their vertices",
          std::format("{} of {} versions made, {} times another layout", made, VERSIONS, apart));
#if !defined(MOTION_RIGID_BASE)  // run.ps1 -Base: an older object_motion.hpp has no FreeObjects
    // ReShade holds the device's lock over a present, and a job's create call waits for it: what a present lets go of never waits for a job. Here another
    // thread holds the lock (2 s at most: one that waits comes back, and is seen), a job stands at its create call, and what a present calls must be back
    // before the lock is; with the lock gone, a later call lets go of it.
    namespace pi = twattila::provoking_index;
    const auto present_waits = [&](const char* name, const std::function<void()>& ask_job, const std::function<void()>& let_go, const std::function<bool()>& held) {
      if (control_header.ends_with("_layout_made_again")) return;  // the row above must catch these two, not a time on a full PC
      ComPtr<ID3D11Multithread> device_lock;
      Require(SUCCEEDED(context.As(&device_lock)), "the device's lock");
      const BOOL was_protected = device_lock->SetMultithreadProtected(TRUE);
      std::promise<void> locked;
      std::promise<void> back;
      std::thread present([&, back_in_time = back.get_future()] {
        device_lock->Enter();
        locked.set_value();
        back_in_time.wait_for(std::chrono::seconds(2));
        device_lock->Leave();
      });
      locked.get_future().wait();
      ask_job();
      Sleep(200);  // the job to its create call
      const auto start = std::chrono::steady_clock::now();
      let_go();
      const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
      const bool kept = held();
      back.set_value();
      present.join();
      for (const auto later = std::chrono::steady_clock::now(); held() && std::chrono::steady_clock::now() - later < std::chrono::seconds(5);) {
        let_go();
        Sleep(1);
      }
      device_lock->SetMultithreadProtected(was_protected);
      Check(took < 1000 && kept && !held(), std::string("T-NUMBERS a present does not wait for a job: ") + name,
            std::format("back after {} ms, {} while the job was at work, {} after it", took, (kept ? "kept" : "gone"), (held() ? "still there" : "gone")));
    };
    const auto make_state = [] {
      constexpr D3D11_RASTERIZER_DESC DESC = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
      ComPtr<ID3D11RasterizerState> made_state;
      device->CreateRasterizerState(&DESC, made_state.GetAddressOf());
    };
    auto& objects = om::internal::state.objects;
    objects.device = device;
    objects.soldiers.shaders = std::make_unique<numbers::NumberShaders>();
    numbers::PrepareNumberShaders(device.Get(), nullptr, objects.soldiers.shaders.get());
    numbers::AddNumberShader(hosts[UNITS].game_code, objects.soldiers.shaders.get());
    present_waits("the soldiers' shaders, anti-aliasing off",
                  [&] { numbers::AskFetch(said, sizeof(Vertex), sizeof(Instance), objects.soldiers.shaders.get(), objects.soldiers.shaders->untrimmed.back()); }, om::FreeObjects,
                  [&] { return objects.device != nullptr; });
    objects.device = device;
    present_waits("the index check's job, anti-aliasing off", [&] { pi::internal::StartJob(make_state); }, om::FreeObjects, [&] { return pi::internal::state.worker != nullptr; });
    pi::internal::state.device = device.Get();
    present_waits("the index check's job, refused", [&] { pi::internal::StartJob(make_state); },
                  [] {
                    pi::Refuse("test");
                    pi::Step(device.Get(), context.Get(), false);
                  },
                  [] { return pi::internal::state.worker != nullptr; });
    pi::End();
    const uint32_t own_vendor = twattila::dlaa_bridge::gpu_vendor.exchange(0x10DE);
    fast::internal::state.device = device.Get();
    present_waits("NVIDIA's geometry shaders, stopped",
                  [&] {
                    fast::internal::state.phase = fast::internal::Phase::MAKING;
                    fast::internal::state.work = std::make_unique<fast::internal::Work>();
                    fast::internal::StartWork(fast::internal::state.work.get(), [make_state](fast::internal::Work*) { make_state(); });
                  },
                  [] {
                    fast::internal::Stop("test");
                    fast::Step(device.Get(), context.Get());
                  },
                  [] { return fast::internal::state.work != nullptr; });
    fast::internal::state = {};
    twattila::dlaa_bridge::gpu_vendor.store(own_vendor);
#endif
  }
  const std::vector<Run> arms = {{.name = "by the vertex number", .soldiers = by_vertex},
                                 {.name = "behind a geometry shader", .soldiers = by_card},
                                 {.name = "by SV_PrimitiveID", .soldiers = by_primitive_id},
                                 {.name = "behind NVIDIA's fast geometry shader", .soldiers = with_nvidia, .wait_checked = true},
                                 {.name = "behind NVIDIA's fast geometry shader, the vertices read by the shader", .soldiers = with_nvidia, .fetch = true, .wait_checked = true},
                                 {.name = "by SV_PrimitiveID, the vertices read by the shader", .soldiers = by_primitive_id, .fetch = true},
                                 {.name = "another card's: SV_PrimitiveID, the vertices the game's way", .soldiers = by_card, .fetch = true, .vendor = 0x1002},
                                 {.name = "another card's, as the add-on installs it", .soldiers = card_first, .fetch = true, .vendor = 0x1002},
                                 {.name = "the vertices read by the shader", .soldiers = by_vertex, .fetch = true},
                                 {.name = "the vertices read by the shader, behind a geometry shader", .soldiers = with_geometry, .fetch = true},
                                 {.name = "by the vertex number, 16-bit motion asked for", .soldiers = by_vertex, .half = true},
                                 {.name = "the shader's bytes only from the 4th frame on, a device that goes after the 5th", .soldiers = by_vertex, .bytes_from = 3, .device_goes_after = 4},
                                 {.name = "SV_PrimitiveID while NVIDIA's shader has no answer", .soldiers = no_answer_yet},
                                 {.name = "SV_PrimitiveID while NVIDIA's shader has no answer, the vertices read by the shader", .soldiers = no_answer_yet, .fetch = true},
                                 {.name = "SV_PrimitiveID first, then behind NVIDIA's fast geometry shader", .soldiers = nvidia_first, .wait_checked = true, .unchecked = true}};
  for (const Run& arm : arms) {
    if (!asked(arm.name)) continue;
    const Seen& game = the_game();
    const Seen& today = as_today();
    growth_lines = 0;
    const Seen seen = run(arm);
    const size_t frames = static_cast<size_t>(FRAMES - arm.bytes_from);
    // The other pixels' motion and depth: today's (after the device went: its first frame's, nothing known).
    size_t others = 0;
    size_t others_apart = 0;
    for (size_t at = 0; at < size_t{WIDTH} * HEIGHT; ++at) {
      float mark = 0.f;
      std::memcpy(&mark, &seen.pictures[5][at * 4], 4);
      if (mark >= 2.f || mark == 0.f) continue;
      ++others;
      others_apart += (std::memcmp(&seen.pictures[5][at * 4], &today.pictures[5][at * 4], 4) != 0 || std::memcmp(&seen.pictures[4][at * 8], &today.pictures[4][at * 8], 8) != 0 ? 1u : 0u);
    }
    const bool compared = arm.device_goes_after < 0;
    const bool by_geometry = arm.soldiers->find != nullptr && arm.vendor == 0 && !arm.soldiers->primitive_id_first;
    // With SV_PrimitiveID first no draw has the vertex number, and those before NVIDIA's shader have it.
    const bool first = !arm.soldiers->primitive_id_first || (seen.by_vertex == 0 && seen.by_primitive_id != 0);
    const bool picture = seen.digests == game.digests;
    const bool numbers = seen.pixels != 0 && seen.wrong_record == 0 && seen.wrong_triangle == 0 && seen.wrong_mark == 0 && seen.instances_seen == seen.instances && seen.largest_record > 100000.f;
    // NVIDIA's: every draw of the last frame behind it, by the name it gives itself (B-FORM of brief 6).
    const bool geometry = (arm.wait_checked ? seen.last_with_geometry == NUMBERED && fast::Name().starts_with("NVIDIA's fast geometry shader") : seen.with_geometry == (by_geometry ? seen.numbered : 0));
    if (arm.wait_checked) std::printf("     %s\n", fast::Name().c_str());
    const bool draws = seen.numbered == frames * NUMBERED && seen.early == 0 && geometry && first && seen.trimmed != 0 && seen.wrong_bindings == 0
                       && seen.left == 0 && seen.kept_wrong == 0;
    const bool entries = seen.wrong_entries == 0 && seen.wrong_pages == 0 && seen.page_slots == 3 && seen.pages_held == (arm.device_goes_after < 0) && seen.pages_let_go && seen.copied == 0 && seen.grown == 1
                         && growth_lines == (arm.device_goes_after < 0 ? 1u : 2u);  // a new device begins again
    const bool price = seen.calls.maps == 0 && seen.calls.binds <= today.calls.binds && seen.calls.draws <= today.calls.draws;
    const bool rest = others != 0 && (!compared || others_apart == 0) && seen.format == DXGI_FORMAT_R32G32_FLOAT && seen.objects_left == 0
                      && seen.wrong_layouts == 0 && seen.fetched == (arm.fetch && arm.vendor == 0 ? NUMBERED : 0u);
    Check(picture && numbers && draws && entries && rest, std::string(TITLE) + arm.name,
          std::format("picture {}; {} pixels: {} of a wrong record, {} of a wrong triangle, {} of a wrong mark; {} of {} soldiers seen, records up to {}; {} draws with numbers ({} trimmed, {} by geometry, {} by SV_PrimitiveID, {} by the vertex number, "
                      "{} too early), {} wrong bindings, {} left bound, {} kept slots wrong; {} wrong entries, {} wrong pages in {} slots (held {}, let go {}), {} meshes copied, grown {} times ({} lines); other pixels {}, {} apart from "
                      "today's; {} objects left; {} of the last frame's draws read their vertices themselves, {} wrong layouts",
                      picture_text(seen, game), seen.pixels, seen.wrong_record, seen.wrong_triangle, seen.wrong_mark, seen.instances_seen, seen.instances, seen.largest_record,
                      seen.numbered, seen.trimmed, seen.with_geometry, seen.by_primitive_id, seen.by_vertex, seen.early, seen.wrong_bindings, seen.left, seen.kept_wrong, seen.wrong_entries, seen.wrong_pages, seen.page_slots, seen.pages_held, seen.pages_let_go, seen.copied,
                      seen.grown, growth_lines, others, others_apart, seen.objects_left, seen.fetched, seen.wrong_layouts));
    Check(price, std::string("T-PRICE ") + arm.name,
          std::format("a draw's calls behind another: maps {}, binds {}, draws {}, asks {} (today {}, {}, {}, {}); the frame's soldiers' draws together: {}, {}, {}, {} (today {}, {}, {}, {})", seen.calls.maps,
                      seen.calls.binds, seen.calls.draws, seen.calls.asks, today.calls.maps, today.calls.binds, today.calls.draws, today.calls.asks, seen.frame_calls.maps, seen.frame_calls.binds,
                      seen.frame_calls.draws, seen.frame_calls.asks, today.frame_calls.maps, today.frame_calls.binds, today.frame_calls.draws, today.frame_calls.asks));
    if (!control_header.empty() && failures != failures_before) break;
  }
  if (made_game) made_game->pictures = {};
  made_today.reset();
  // T-PASSES (R-2397, brief 4): the same frames with the passes behind the draws. What the last reader gets: every soldier known in the
  // last frame, his motion within 1e-3 pixels of the scene's (0.02 m a frame before a camera that goes 0.05 m) and, where today's draw knows him
  // (it records no draw above 65,536 instances: the 3 behind 110,000), of today's; every other pixel's two values today's byte for byte (32 bits asked for);
  // no mark left; the pictures the game's; the compute stage's every slot as it was; the pixels gone over once for a reader at the end,
  // twice with one in the middle and soldiers after him. At 60 frames a second: they stand 1 m apart in straight ranks, and at 0.1 s a
  // frame, where a man may come 4.5 m, nobody could tell them apart by place (soldier_past.hlsli SOLDIER_FASTEST).
  if (control_header.empty() || control_header.starts_with("passes")) {
    std::array<std::vector<uint8_t>, 5> codes;
    for (size_t at = 0; at < codes.size(); ++at) codes[at] = CompileFile(std::array{"soldier_lists.cs_5_0", "soldier_past.cs_5_0", "soldier_corners.cs_5_0", "soldier_pixels.cs_5_0", "soldier_pixels_depth.cs_5_0"}[at]);
    const twattila::soldier_motion::PassShaders passes = {.lists = codes[0], .past = codes[1], .corners = codes[2], .pixels = codes[3], .pixels_depth = codes[4]};
    auto passes_by_geometry = with_geometry;
    passes_by_geometry.passes = passes;
    auto passes_by_nvidia = with_nvidia;
    passes_by_nvidia.passes = passes;
    const twattila::soldier_motion::GeometryNumbers passes_by_vertex = {.passes = passes};
    const twattila::soldier_motion::GeometryNumbers passes_by_primitive = {.primitive_id = twattila::soldier_motion::PrimitiveId::EVERY_CARD, .passes = passes};
    auto passes_no_answer_yet = no_answer_yet;
    passes_no_answer_yet.passes = passes;
    constexpr float STEP = 1.f / 60.f;
    std::optional<Seen> made_slow_game;
    std::optional<Seen> made_today_kept;
    std::optional<Seen> made_today_gone;
    std::array<std::vector<uint8_t>, 2> soldiers_words;  // with their numbers: which pixels are soldiers'; the second: all at rest in the last frame
    constexpr double TRUE_X = (0.05 - 0.02) * WIDTH / (2.0 * -EYE_Z);  // where he was last frame, from here
    // The live check's word: other triangles than the drawn ones for five frames give a geometry shader's numbers up, once; never on the
    // word of frames the vertex number drew.
    // Nor does a shader that the mark's file locks (the four bones') keep NVIDIA's: its draws have SV_PrimitiveID.
    static int refusals = 0;
    static std::vector<bool> locked;  // by pattern - 1
    static size_t locked_inputs = 0;
    static uint32_t (*stand_in)(std::span<const uint8_t>) = nullptr;
    const auto inputs_of = [](std::span<const uint8_t> code) {
      twattila::dxbc::internal::OpenShader shader;
      Require(twattila::dxbc::internal::Open(code, twattila::dxbc::internal::VERTEX_PROGRAM, &shader), "a soldiers' vertex shader");
      return shader.inputs.size();
    };
    static const auto count_inputs = inputs_of;
    locked_inputs = inputs_of(hosts[FOUR_BONES].game_code);
    Require(locked_inputs != inputs_of(hosts[UNITS].game_code), "the two shaders told apart");
    stand_in = with_geometry.ask;
    auto one_locked = passes_by_geometry;
    one_locked.ask = [](std::span<const uint8_t> code) {
      const uint32_t pattern = stand_in(code);
      const std::unique_lock lock(stand_ins_mutex);
      if (locked.size() < pattern) locked.resize(pattern);
      if (pattern != 0) locked[pattern - 1] = count_inputs(code) == locked_inputs;
      return pattern;
    };
    one_locked.find = [](uint32_t pattern) -> ID3D11GeometryShader* {
      const std::shared_lock lock(stand_ins_mutex);
      return locked[pattern - 1] ? nullptr : stand_ins[pattern - 1].Get();
    };
    one_locked.gone = [](uint32_t pattern) {
      const std::shared_lock lock(stand_ins_mutex);
      return pattern == 0 || locked[pattern - 1];
    };
    using Host = std::tuple<const twattila::soldier_motion::GeometryNumbers*, bool, const char*>;
    for (const auto& [host, by_geometry, name] : {Host{&passes_by_vertex, false, "by the vertex number"}, Host{&passes_by_geometry, true, "behind a geometry shader"},
                                                  Host{&one_locked, true, "behind a geometry shader, one shader locked"}}) {
      if (!asked(std::format("other triangles in five frames, {}", name))) continue;
      auto numbers = *host;
      numbers.refuse = [] { ++refusals; };
      refusals = 0;
      const Seen seen = run({.name = "other triangles in five frames", .soldiers = numbers, .step = STEP, .frames = 13, .other_triangles = true});
      const bool draws = host != &one_locked || (seen.with_geometry != 0 && seen.by_primitive_id != 0);
      Check(refusals == (by_geometry ? 1 : 0) && seen.most_refused == 5 && draws, std::format("T-PASSES other triangles in five frames, {}", name),
            std::format("the geometry shader given up {} times, {} frames in a row refused; draws {} by geometry, {} by SV_PrimitiveID, {} by the vertex number", refusals, seen.most_refused, seen.with_geometry,
                        seen.by_primitive_id, seen.by_vertex));
    }
    for (Run arm : {Run{.name = "the upscaler alone reads", .soldiers = passes_by_vertex}, Run{.name = "the upscaler alone reads, behind a geometry shader", .soldiers = passes_by_geometry},
                           Run{.name = "the upscaler alone reads, by SV_PrimitiveID", .soldiers = passes_by_primitive},
                           Run{.name = "the upscaler alone reads, SV_PrimitiveID while NVIDIA's shader has no answer", .soldiers = passes_no_answer_yet},
                           Run{.name = "the upscaler alone reads, behind NVIDIA's fast geometry shader", .soldiers = passes_by_nvidia, .wait_checked = true},
                           Run{.name = "a reader in the middle", .soldiers = passes_by_vertex, .readers = Run::Readers::MIDDLE},
                           Run{.name = "the rays told who is who", .soldiers = passes_by_vertex, .bodies = true},
                           Run{.name = "the rays told who is who, by the plugin's numbers", .soldiers = passes_by_primitive, .keys = true, .bodies = true},
                           Run{.name = "soldiers after Resolve, no reader until the last frame", .soldiers = passes_by_vertex, .readers = Run::Readers::LATE},
                           Run{.name = "a reader in the middle, the view depth beside the depth", .soldiers = passes_by_geometry, .view_depth = true, .readers = Run::Readers::MIDDLE},
                           Run{.name = "a reader in the middle, 16-bit motion asked for", .soldiers = passes_by_geometry, .half = true, .readers = Run::Readers::MIDDLE},
                           Run{.name = "targets of another size in the 4th frame", .soldiers = passes_by_vertex, .resized_before = 3},
                           Run{.name = "anti-aliasing off after the 3rd frame, then on", .soldiers = passes_by_vertex, .off_after = 2},
                           Run{.name = "by the plugin's numbers, at 0.1 s a frame", .soldiers = passes_by_primitive, .keys = true},
                           Run{.name = "by the plugin's numbers, none for the last frame, all at rest in it", .soldiers = passes_by_primitive, .keys = true, .last_at_rest = true},
                           Run{.name = "their mesh written before the reader", .soldiers = passes_by_primitive, .mesh_written = true},
                           Run{.name = "no room for the second pair of targets", .soldiers = passes_by_vertex, .no_pair = true},
                           Run{.name = "a device that goes after the 3rd frame", .soldiers = passes_by_vertex, .device_goes_after = 2}}) {
      if (!asked(arm.name)) continue;
      const Seen& game = once(&made_slow_game, {.name = "the game's own draws", .motion = false, .step = STEP});
      // Beside each other at 0.1 s a frame nobody can be told apart by place (above): the plugin's numbers alone do it.
      arm.step = (arm.keys && !arm.last_at_rest ? 0.1f : STEP);
      const double true_x = (arm.last_at_rest ? 0.05 * WIDTH / (2.0 * -EYE_Z) : TRUE_X);
      const Seen& today = (arm.device_goes_after < 0 && arm.off_after < 0 ? once(&made_today_kept, {.name = "today's", .step = STEP})
                                                                          : once(&made_today_gone, {.name = "today's", .device_goes_after = 2, .step = STEP}, 4));
      const Seen seen = run(arm);
      auto& words = soldiers_words[arm.last_at_rest ? 1 : 0];
      if (words.empty()) words = run({.name = "which pixels are soldiers'", .soldiers = by_vertex, .last_at_rest = arm.last_at_rest, .step = STEP}).pictures[5];
      size_t pixels = 0;
      size_t not_known = 0;
      size_t apart = 0;
      double worst = 0.0;
      size_t today_unknown = 0;
      size_t untrue = 0;
      double most_untrue = 0.0;
      size_t marks = 0;
      size_t others = 0;
      size_t others_apart = 0;
      const auto at_pixel = [](const std::vector<uint8_t>& picture, size_t bytes, size_t at) {
        std::array<float, 2> values = {};
        std::memcpy(values.data(), &picture[at * bytes], bytes);
        return values;
      };
      for (size_t at = 0; at < size_t{WIDTH} * HEIGHT; ++at) {
        const float word = at_pixel(seen.pictures[5], 4, at)[0];
        marks += (word >= 2.f ? 1u : 0u);
        if (at_pixel(words, 4, at)[0] >= 2.f) {
          ++pixels;
          not_known += (word <= 0.f ? 1u : 0u);
          const auto motion = at_pixel(seen.pictures[4], 8, at);
          const auto as_today = at_pixel(today.pictures[4], 8, at);
          const double off_truth = std::hypot(motion[0] - true_x, motion[1]);
          untrue += (off_truth > 1e-3 ? 1u : 0u);
          most_untrue = std::max(most_untrue, off_truth);
          if (at_pixel(today.pictures[5], 4, at)[0] <= 0.f) {
            ++today_unknown;
            continue;
          }
          const double off = std::hypot(motion[0] - as_today[0], motion[1] - as_today[1]);
          apart += (off > 1e-3 ? 1u : 0u);
          worst = std::max(worst, off);
        } else {
          ++others;
          others_apart += (std::memcmp(&seen.pictures[5][at * 4], &today.pictures[5][at * 4], 4) != 0 || std::memcmp(&seen.pictures[4][at * 8], &today.pictures[4][at * 8], 8) != 0 ? 1u : 0u);
        }
      }
      if (arm.bodies) {
        Check(seen.bodies_known != 0 && seen.bodies_wrong == 0, "T-BODIES the soldiers, " + arm.name, std::format("{} soldiers to be known again, {} wrong{}", seen.bodies_known, seen.bodies_wrong, seen.bodies_text.substr(0, 1500)));
      }
      if (arm.keys) {
        const Seen drawn = run({.name = "the game's own draws", .motion = false, .last_at_rest = arm.last_at_rest, .step = STEP});
        // Not known: the one who comes in the last frame, and he alone.
        const bool known_right = (arm.last_at_rest ? not_known != 0 && not_known * 20 < pixels : not_known == 0);
        Check(seen.digests == drawn.digests && pixels != 0 && known_right && untrue * 1000 <= pixels && marks == 0 && seen.resolves == 1 && seen.wrong_bindings == 0 && seen.left == 0 && seen.objects_left == 0,
              "T-PASSES " + arm.name, std::format("picture {}; {} soldiers' pixels: {} not known, {} above 1e-3 px from the scene's (worst {:.2e}), {} marks left", picture_text(seen, drawn), pixels, not_known, untrue,
                                                  most_untrue, marks));
        if (!control_header.empty() && failures != failures_before) break;
        continue;
      }
      if (arm.no_pair) {  // today's path, to the last byte (both without the draw behind the game's own geometry shader)
        const size_t said = pair_lines;
        Check(seen.pictures == today.pictures && seen.digests == today.digests && seen.numbered == 0 && marks == 0 && said == 1 && seen.wrong_bindings == 0 && seen.left == 0 && seen.objects_left == 0,
              "T-PASSES " + arm.name, std::format("motion and pictures {} today's; {} draws with numbers, {} marks left, {} lines", (seen.pictures == today.pictures ? "as" : "NOT as"), seen.numbered, marks, said));
        continue;
      }
      const size_t resolves = (arm.readers == Run::Readers::MIDDLE ? 2 : 1);
      Check(seen.digests == game.digests && pixels != 0 && not_known == 0 && untrue * 1000 <= pixels && today_unknown * 2 < pixels && apart * 1000 <= pixels && marks == 0 && others_apart == 0 && seen.bindings_apart == 0 && seen.resolves == resolves
                && (!arm.wait_checked || seen.last_with_geometry == NUMBERED) && seen.views_apart == 0 && seen.meshes_let_go && seen.wrong_bindings == 0 && seen.left == 0 && seen.kept_wrong == 0 && seen.objects_left == 0,
            "T-PASSES " + arm.name,
            std::format("picture {}; {} soldiers' pixels: {} not known, {} above 1e-3 px from the scene's (worst {:.2e}), {} from today's (worst {:.2e}; {} today's does not know), {} marks left; {} others, {} apart; {} compute slots changed, {} resolves (of {}), {} targets unknown, "
                        "{} wrong bindings, {} left bound, {} kept slots wrong, {} objects left",
                        picture_text(seen, game), pixels, not_known, untrue, most_untrue, apart, worst, today_unknown, marks, others, others_apart, seen.bindings_apart, seen.resolves, resolves,
                        seen.views_apart, seen.wrong_bindings, seen.left, seen.kept_wrong, seen.objects_left));
      if (arm.view_depth) {
        Check(seen.view_depths > pixels && seen.view_depths_apart == 0, "T-PASSES the view depth of every moving draw's pixels",
              std::format("{} pixels ({} soldiers'), {} more than 1 mm from the drawn depth's", seen.view_depths, pixels, seen.view_depths_apart));
      }
      if (!control_header.empty() && failures != failures_before) break;
    }
    // The battle sea among them (sea.hpp): every pixel has the bits it has where the soldiers, or the sea, are drawn alone. In front of the sea a
    // thing without a motion of its own leaves the sea's bits: they are of another depth, no reader takes them (motion.hlsli MotionDepthMatches).
    for (auto* made : {&made_slow_game, &made_today_kept, &made_today_gone}) made->reset();
    soldiers_words = {};
    for (const auto readers : {Run::Readers::END, Run::Readers::MIDDLE}) {
      if (!control_header.empty() && failures != failures_before) break;
      const std::string scene = std::format("T-SEA with soldiers before and behind it, {}", (readers == Run::Readers::END ? "one reader at the end" : "a reader in the middle too"));
      if (!asked(scene)) continue;
      const Seen men = keep_from(run({.name = "soldiers alone", .soldiers = passes_by_vertex, .readers = readers, .step = STEP}), 3);
      const Seen water = keep_from(run({.name = "the sea alone", .soldiers = passes_by_vertex, .readers = readers, .step = STEP, .battle_sea = true, .sea_alone = true}), 3);
      const Seen both = keep_from(run({.name = "both", .soldiers = passes_by_vertex, .readers = readers, .step = STEP, .battle_sea = true}), 3);
      std::array<size_t, 2> pixels = {};
      size_t apart = 0;
      size_t behind = 0;
      size_t marks = 0;
      size_t not_known = 0;
      for (size_t at = 0; at < size_t{WIDTH} * HEIGHT; ++at) {
        std::array<uint32_t, 3> depths = {};
        for (const auto& [of, depth] : {std::pair{&men, &depths[0]}, std::pair{&water, &depths[1]}, std::pair{&both, &depths[2]}}) std::memcpy(depth, &of->pictures[3][at * 4], 4);
        const bool of_the_sea = (depths[1] & 0xFFFFFF) < (depths[0] & 0xFFFFFF);
        float word = 0.f;
        std::memcpy(&word, &both.pictures[5][at * 4], 4);
        float thing_word = 0.f;
        std::memcpy(&thing_word, &men.pictures[5][at * 4], 4);
        const bool left = !of_the_sea && thing_word == 0.f && word != 0.f
                          && std::fabs(std::fabs(double{word}) - (static_cast<double>(depths[2] & 0xFFFFFF) / 16777215.0)) > 3.999358e-6;
        behind += (left ? 1u : 0u);
        const Seen& alone = (of_the_sea || left ? water : men);
        apart += (depths[2] != depths[of_the_sea ? 1 : 0] || std::memcmp(&both.pictures[4][at * 8], &alone.pictures[4][at * 8], 8) != 0
                          || std::memcmp(&both.pictures[5][at * 4], &alone.pictures[5][at * 4], 4) != 0
                      ? 1u
                      : 0u);
        marks += (std::fabs(word) > 1.f ? 1u : 0u);
        if (word == 0.f || left) continue;
        ++pixels[of_the_sea ? 1 : 0];
        not_known += (of_the_sea && word < 0.f ? 1u : 0u);
      }
      Check(pixels[0] != 0 && pixels[1] != 0 && apart == 0 && marks == 0 && not_known == 0 && both.bindings_apart == 0 && both.wrong_bindings == 0 && both.kept_wrong == 0 && both.left == 0,
            scene,
            std::format("{} pixels of things, {} of the sea: {} apart from each drawn alone ({} of things without a motion have the sea's behind them, at its depth), {} marks left, {} of the sea's not known; {} compute slots and {} bindings wrong", pixels[0], pixels[1], apart, behind, marks,
                        not_known, both.bindings_apart, both.wrong_bindings));
    }
  }
  // Without NVIDIA's functions the row of its name fails (B-FORM's planted fault): SV_PrimitiveID numbers the last frame, all else as it was.
  fast::Uninstall();
  if ((control_header.empty() || control_header == "numbers_gone_unasked") && asked("NVIDIA's functions missing")) {
    const Seen& game = the_game();
    DeleteFileW(fast::internal::MarkPath().c_str());
    fast::nvapi_function = [](uint32_t) -> void* { return nullptr; };
    const Seen seen = run({.name = "NVIDIA's functions missing", .soldiers = with_nvidia, .wait_checked = true});
    Check(seen.digests == game.digests && seen.numbered == size_t{FRAMES} * NUMBERED && seen.with_geometry == 0 && seen.wrong_triangle == 0 && seen.wrong_record == 0 && seen.wrong_bindings == 0
              && seen.last_by_primitive_id == NUMBERED && fast::Name().starts_with("SV_PrimitiveID"), "T-NUMBERS NVIDIA's functions missing: SV_PrimitiveID",
          std::format("{}; {} of the last frame's {} draws by it", fast::Name(), seen.last_by_primitive_id, NUMBERED));
    fast::Uninstall();
    fast::nvapi_function = &twattila::nvapi::Function;
  }
  DeleteFileW(fast::internal::MarkPath().c_str());
  Require(scene_found, "the scene that run.ps1 names");
  // The calls say nothing of the time (reviewed 12-22, a null device: 0.32 ms a stress frame today, 0.61 with numbers).
  std::printf("OPEN B-CPU (R-2397 brief 6): the soldiers' draws' processor time against today's, part cpu, timed alone\n");
  if (!control_header.empty()) {
    const bool caught = failures != failures_before;
    failures = failures_before;
    Check(caught, "CONTROL T-NUMBERS " + control_header + " must fail");
  }
}

// CPU (R-2372 M1; part "cpu", only when named, no bar here): DrawObjectMotion's CPU time a frame over the 12-20 stress replay's
// moving draws (its census, 1175 a frame): 848 of soldiers, 105 of rigid objects, 222 without a table, in 3 runs; the game's
// shaders set again before 494 of them, 5 other animation pages, 529 with other constants, the soldiers' records of the first
// ~310 draws. `rebound`: the game sets b0 again before every draw too (the engine skips a slot that holds the object already:
// texture_lod_bias.hpp; not seen for b0). Then OnPushDescriptors' time an event over a mix of the game's.
static void TestCpu() {
  enum Kind : size_t { UNITS, RIGID, WIND, KINDS };
  constexpr std::array<const Row*, KINDS> ROWS = {&SOLDIER, &RIGID_SM3, &LEAF};
  constexpr int WARM = 10;
  constexpr int FRAMES = 60;
  constexpr UINT SOLDIERS = 210;  // a draw's
  std::vector<Host> hosts;
  for (const Row* row : ROWS) hosts.push_back(MakeHost(*row, true, true));
  std::vector<om::MotionShader> rows;
  auto& signatures = om::internal::pixel_shaders.draw_signatures;
  std::remove_reference_t<decltype(signatures)> all;
  for (size_t kind = KINDS; kind-- > 0;) {
    Start(&hosts[kind], *ROWS[kind]);
    rows.insert(rows.begin(), hosts[kind].rows[0]);
    all.insert(all.begin(), signatures[0]);
  }
  signatures = all;
  om::internal::state.shaders.shaders = rows;
  om::internal::state.shaders.unit_records_compute_shader = hosts[UNITS].unit_records_code;
  twattila::soldier_motion::HookMeshBuffers(device.Get(), true);
  const std::vector<float> nothing(4096, 0.f);
  const auto vertices = MakeBuffer(16384, D3D11_BIND_VERTEX_BUFFER, nothing.data());
  const std::vector<Rows> places(SOLDIERS, At(0.0, 0.0, 10.0));
  const auto instances = MakeBuffer(static_cast<UINT>(places.size() * sizeof(Rows)), D3D11_BIND_VERTEX_BUFFER, places.data());
  const auto indices = MakeBuffer(4096, D3D11_BIND_INDEX_BUFFER);
  std::array<ComPtr<ID3D11Texture2D>, 2> pages;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> page_views;
  for (size_t page = 0; page < pages.size(); ++page) {
    constexpr D3D11_TEXTURE2D_DESC DESC = {.Width = 256, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {1, 0},
                                           .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    Require(SUCCEEDED(device->CreateTexture2D(&DESC, nullptr, pages[page].GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(pages[page].Get(), nullptr, page_views[page].GetAddressOf())), "a page");
  }
  std::vector<size_t> order(105, RIGID);
  order.insert(order.end(), 58, WIND);
  order.insert(order.end(), 848, UNITS);
  order.insert(order.end(), 164, WIND);
  using Stage = reshade::api::shader_stage;
  using Type = reshade::api::descriptor_type;
  const auto tell = [](Stage stages, Type type, UINT first, UINT count) {
    om::internal::OnPushDescriptors(&cmd_list, stages, {}, 0, {.binding = first, .count = count, .type = type});
  };
  const double ticks = tw_test::StartCpuClock();
  std::string told;
  // Today's, then the soldiers' draws with their numbers (Shaders::soldiers, R-2397 T-PRICE: the thread's time of one of them), drawn indexed.
  {
    const std::unique_lock lock(om::internal::pixel_shaders.mutex);
    om::internal::pixel_shaders.soldier_codes.try_emplace(SOLDIER.hash, hosts[UNITS].game_code);
    om::internal::pixel_shaders.soldier_layouts.insert_or_assign(reinterpret_cast<uint64_t>(hosts[UNITS].layout.Get()),
                                                                  om::internal::PixelShaders::SoldierLayout{.vertex = {.position = 0, .bones = 8, .weights = 12},
                                                                                                            .said = std::make_shared<twattila::soldier_motion::InputLayout>(hosts[UNITS].said_layout)});
  }
  // And with Fast Soldier Vertices (R-2603: at most 0.15 ms a frame above the numbers alone).
  for (const auto& [numbers, rebound, fetch] : {std::tuple{false, false, false}, {false, true, false}, {true, false, false}, {true, false, true}, {true, true, false}, {false, false, false},
                                                {true, false, false}, {true, false, true}}) {
    om::SetFetchVertices(fetch);
    om::internal::RestoreBindings(context.Get());
    om::internal::state.objects = {};
    om::internal::state.in_draw = {};
    om::internal::state.shaders.soldiers.reset();
    if (numbers) om::internal::state.shaders.soldiers.emplace();
    std::vector<double> times;
    std::vector<double> soldiers_times;
    const auto units = static_cast<double>(std::ranges::count(order, size_t{UNITS}));
    for (int frame = 0; frame < WARM + FRAMES; ++frame) {
      om::ClearMotionTargets();
      BeginFrame(NearCamera(frame), FRAME);
      uint64_t spent = 0;
      uint64_t spent_soldiers = 0;
      size_t bound = KINDS;
      size_t page = 0;
      for (size_t index = 0; index < order.size(); ++index) {
        const size_t kind = order[index];
        const Host& host = hosts[kind];
        if (index == 0 || index == 163 || index == 1011) {
          om::internal::RestoreBindings(context.Get());  // another draw of the game's between the runs
          BindGame(host, vertices.Get(), instances.Get(), depth_less.Get());
          context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
          context->VSSetShaderResources(0, 1, page_views[page].GetAddressOf());
          om::internal::OnBindRenderTargets(&cmd_list, 0, nullptr, {0});
          tell(Stage::vertex, Type::constant_buffer, 0, 4);
          tell(Stage::vertex, Type::shader_resource_view, 0, 1);
        } else if (bound != kind || (index * 494 / order.size()) != ((index + 1) * 494 / order.size())) {
          context->IASetInputLayout(host.layout.Get());
          context->VSSetShader(host.game_shader.Get(), nullptr, 0);
          context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
        }
        bound = kind;
        if (kind == UNITS && index % 170 == 169) {
          page ^= 1;
          context->VSSetShaderResources(0, 1, page_views[page].GetAddressOf());
          tell(Stage::vertex, Type::shader_resource_view, 0, 1);
        }
        if (rebound) {
          context->VSSetConstantBuffers(0, 1, camera_constants.GetAddressOf());
          tell(Stage::vertex, Type::constant_buffer, 0, 1);
        }
        Command command = MakeCommand(host, 3, (kind == UNITS ? SOLDIERS : 1u), 0, static_cast<UINT>(index * 529 / order.size()));
        command.callback_data = &rows[kind];
        bool draw_again = false;
        const renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawIndexedArguments> indexed = {
            .cmd_list = &cmd_list, .arguments = {.index_count = 3, .instance_count = SOLDIERS, .first_index = command.arguments.first_vertex}, .callback_data = &rows[kind]};
        const uint64_t start = __rdtsc();
        const bool drawn = (numbers && kind == UNITS ? om::internal::DrawObjectMotion(indexed, &draw_again) : om::internal::DrawObjectMotion(command, &draw_again));
        const uint64_t took = __rdtsc() - start;
        spent += took;
        spent_soldiers += (kind == UNITS ? took : 0u);
        Require(drawn, "a moving draw");
        context->DrawInstanced(3, 1, 0, 0);
      }
      EndFrame();
      if (frame >= WARM) {
        times.push_back(static_cast<double>(spent) / ticks);
        soldiers_times.push_back(static_cast<double>(spent_soldiers) / ticks * 1000.0 / units);
      }
      Require(!numbers || om::internal::state.objects.soldiers.draws.size() == static_cast<size_t>(units), "every soldier's draw has its numbers");
      if (fetch && frame < WARM) Sleep(20);  // its shaders
      Require(!fetch || frame < WARM || om::internal::state.objects.soldiers.fetch.fetched == static_cast<UINT>(units), "every soldier's shader reads its vertices");
    }
    const auto found = tw_test::Times(times);
    const auto a_soldiers_draw = tw_test::Times(soldiers_times);
    told += std::format("{}{} draws a frame{}{}: DrawObjectMotion {:.4f} ms a frame median, {:.4f} least of {}, a soldiers' draw {:.3f} us median, {:.3f} least", (told.empty() ? "" : "; "), order.size(),
                        (fetch ? ", the soldiers' with numbers and their vertices read by the shader" : (numbers ? ", the soldiers' with numbers" : ", today's")), (rebound ? ", b0 set again before each" : ""), found.median, found.least, times.size(), a_soldiers_draw.median, a_soldiers_draw.least);
  }
  om::SetFetchVertices(false);
  twattila::soldier_motion::UnhookMeshBuffers();
  // A kept run's bits up, the game's events: pixel views and buffers, vertex buffers at b1-b3, samplers.
  om::internal::kept_views.store(0x00FFFE01u);
  om::internal::kept_buffers.store(0x1801u);
  constexpr std::array<std::tuple<Stage, Type, UINT, UINT>, 8> EVENTS = {{{Stage::pixel, Type::shader_resource_view, 0, 4}, {Stage::vertex, Type::constant_buffer, 1, 1},
                                                                         {Stage::pixel, Type::constant_buffer, 2, 1}, {Stage::pixel, Type::sampler, 0, 1},
                                                                         {Stage::pixel, Type::shader_resource_view, 5, 1}, {Stage::vertex, Type::constant_buffer, 3, 1},
                                                                         {Stage::pixel, Type::shader_resource_view, 1, 1}, {Stage::vertex, Type::shader_resource_view, 4, 1}}};
  std::array<reshade::api::descriptor_table_update, 8> updates = {};
  for (size_t event = 0; event < EVENTS.size(); ++event) {
    updates[event] = {.binding = std::get<2>(EVENTS[event]), .count = std::get<3>(EVENTS[event]), .type = std::get<1>(EVENTS[event])};
  }
  // Through a pointer read anew, as ReShade calls it.
  const auto measure = [&](void (*listener)(reshade::api::command_list*, Stage, reshade::api::pipeline_layout, uint32_t, const reshade::api::descriptor_table_update&)) {
    void (*volatile called)(reshade::api::command_list*, Stage, reshade::api::pipeline_layout, uint32_t, const reshade::api::descriptor_table_update&) = listener;
    std::vector<double> events;
    for (int repeat = 0; repeat < 400; ++repeat) {
      const uint64_t start = __rdtsc();
      for (size_t event = 0; event < 8000; ++event) called(&cmd_list, std::get<0>(EVENTS[event % 8]), {}, 0, updates[event % 8]);
      events.push_back(static_cast<double>(__rdtsc() - start) / ticks * 1e6 / 8000);
    }
    return tw_test::Times(events);
  };
  const auto listener = measure(&om::internal::OnPushDescriptors);
  const auto empty = measure([](reshade::api::command_list*, Stage, reshade::api::pipeline_layout, uint32_t, const reshade::api::descriptor_table_update&) {});
  om::internal::kept_views.store(0);
  om::internal::kept_buffers.store(0);
  Check(true, "CPU (not a gate)",
        std::format("{}; a push_descriptors event {:.2f} ns median, {:.2f} least (an empty listener {:.2f})", told, listener.median, listener.least, empty.median));
}

// ------------------------------------------------------------------------------------------- a solid draw's own surface

// A 4 x 4 matrix's inverse (rows; Gauss-Jordan in double).
static Matrix Inverse(const Matrix& matrix) {
  std::array<std::array<double, 8>, 4> rows = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) rows[row][column] = matrix[(row * 4) + column];
    rows[row][row + 4] = 1.0;
  }
  for (size_t pivot = 0; pivot < 4; ++pivot) {
    const auto best = std::max_element(rows.begin() + static_cast<std::ptrdiff_t>(pivot), rows.end(),
                                       [&](const auto& a, const auto& b) { return std::abs(a[pivot]) < std::abs(b[pivot]); });
    std::swap(rows[pivot], *best);
    const double scale = rows[pivot][pivot];
    for (double& value : rows[pivot]) value /= scale;
    for (size_t row = 0; row < 4; ++row) {
      if (row == pivot) continue;
      const double factor = rows[row][pivot];
      for (size_t column = 0; column < 8; ++column) rows[row][column] -= factor * rows[pivot][column];
    }
  }
  Matrix inverse = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) inverse[(row * 4) + column] = static_cast<float>(rows[row][column + 4]);
  }
  return inverse;
}

// The present before `frame`, then its camera, with what a pixel shader of the game's reads of it, and its empty targets.
static void BeginSurfaceFrame(int frame, bool surfaces) {
  om::SetSurfaceTargets(surfaces);
  om::ClearMotionTargets();
  BeginFrame(NearCamera(frame), FRAME);
  std::array<float, 36 * 4> camera = {};
  std::memcpy(camera.data(), camera_uploaded.data(), sizeof(camera));
  const std::array<float, 3> eye = {0.02f * static_cast<float>(frame), 1.5f, -20.f};
  std::ranges::copy(eye, camera.begin());
  const std::array<float, 4> everywhere = {-2.f, -2.f, 2.f, 2.f};  // the rectangle it draws in (clip space)
  std::ranges::copy(everywhere, camera.begin() + (34 * 4));
  context->UpdateSubresource(camera_constants.Get(), 0, nullptr, camera.data(), 0, 0);
  std::memcpy(camera_uploaded.data(), camera.data(), sizeof(camera));
  constexpr std::array<float, 4> NOTHING = {};
  for (const auto& view : color_views) context->ClearRenderTargetView(view.Get(), NOTHING.data());
}

// T-SURFACE  surface_export.hpp through object_motion.hpp and aa_rr_surface_guides, with the game's own 0xDF98CBDF (ropes and
//            nets) after its own vertex shader 0x347F3DD9. Bars, written before the first run:
//            L1  the game's target, the motion and its depth: 0 bytes changed by the surface's targets;
//                roughness, albedo, reflectance and specular colour within 1 step of their packed form of the shader's own (its
//                decompiled first half, compiled again), the normal within 0.01 degrees, the alpha within 1 step of the game's own
//                in its target, the depth within 2 steps of 24 bits, at the same pixels, none left from the frame before; the
//                triangle's normal within 0.1 degrees on 99.9 % (CONTROL: none without the camera).
//            L2  the guides, in the bridge's formats, where the draw is the final surface, its alpha planted at 0.1, 0.5 and 1 in turn over
//                guides of what stands behind: both albedos and the roughness = behind x (1 - alpha) + the terms in double from that surface x
//                alpha within 1 step of their format, so the F0 (its light, not its code, mixed), the normal its own within 1e-3 at every
//                alpha; 0 bytes changed elsewhere (nothing drawn, or something nearer). Its reflection's answer planted in rows of four: none,
//                12.5 m, no ray left, the sky. With one the hit distance is that (0 where no ray left) and the normal, the specular
//                albedo's too, the one the lobe is drawn about (tw_lobe_normal.hpp); without, the rule of a surface no ray left and the
//                normal as drawn. That rope's normals all mirror the eye's way above its flat triangle, so every fourth block of three
//                columns has a triangle planted that they mirror it under (its normal toward the eye): over 0.1 % of the picture is bent.
//                CONTROLS: without the depth's test; its colours whole at every alpha; its normal mixed too; the
//                answer's distance left out; the ground's F0 left; the lobe's normal not taken.
//            L7  switched off: no texture. Also none bound for the next moving draw, nor for a draw that blends.
//            Then the same with The Dawnless Days' three builds, but for L8 (the targets' clears, no shader's).
struct RopeShader {
  const char* file = "";
  size_t first_cube = 0;   // its first cube texture's slot
  const char* lit = "";    // its first line of lighting, decompiled
  const char* surface = "";  // normal and gloss, colour and reflectance, specular colour there
};
constexpr std::array<RopeShader, 4> ROPE_SHADERS = {{
    {.file = "0xDF98CBDF.ps_5_0", .first_cube = 7, .lit = "r4.xyz = -camera_position.xyz + v1.xyz;",
     .surface = "  o1 = float4(asfloat(r3.xyz), asfloat(r0.x)); o2 = float4(asfloat(r1.xyz), asfloat(r0.y)); o3 = float4(asfloat(r2.xyz), 1.f);\n"},
    {.file = "0x6C661E5D.ps_5_0", .first_cube = 6, .lit = "r4.xyz = -camera_position.xyz + v1.xyz;",
     .surface = "  o1 = float4(asfloat(r3.xyz), asfloat(r0.x)); o2 = float4(asfloat(r1.xyz), asfloat(r0.y)); o3 = float4(asfloat(r2.xyz), 1.f);\n"},
    {.file = "0x4EEF7085.ps_4_1", .first_cube = 6, .lit = "r4.xyz = -camera_position.xyz + v1.xyz;",
     .surface = "  o1 = float4(asfloat(r3.xyz), asfloat(r0.x)); o2 = float4(asfloat(r1.xyz), asfloat(r0.y)); o3 = float4(asfloat(r2.xyz), 1.f);\n"},
    {.file = "0x6C704B8B.ps_4_0", .first_cube = 6, .lit = "r3.xyz = -camera_position.xyz + v1.xyz;",
     .surface = "  o1 = float4(asfloat(r2.yzw), asfloat(r2.x)); o2 = float4(asfloat(r0.xyw), asfloat(r0.z)); o3 = float4(asfloat(r1.xyz), 1.f);\n"},
}};
static void TestSurface(const RopeShader& rope) {
  namespace fog = twattila::fog_layers;
  namespace se = twattila::surface_export;
  std::printf("T-SURFACE %s\n", rope.file);
  const std::string folder = rope_folder + "\\" + rope.file + ".";
  const auto games_code = Load(folder + "cso");
  // As the add-on's first create callback hands it on: with Fog Strength.
  reshade::api::shader_desc created = {.code = games_code.data(), .code_size = games_code.size()};
  const reshade::api::pipeline_subobject creation = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = &created};
  fog::internal::OnCreatePipeline(&mock_device, {}, 1, &creation);
  std::vector<uint8_t> rope_code(static_cast<const uint8_t*>(created.code), static_cast<const uint8_t*>(created.code) + created.code_size);
  std::ifstream source(folder + "hlsl", std::ios::binary);
  std::string truth_text{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
  Require(!games_code.empty() && !truth_text.empty(), "the rope shader named above: its .cso and decompiled .hlsl (run.ps1 $Rope)");
  // Its material alone: cut before its first line of lighting.
  const size_t lit = truth_text.find(rope.lit);
  const std::string one_target = "out float4 o0 : SV_Target0";
  const size_t target_at = truth_text.find(one_target);
  Require(lit != std::string::npos && target_at != std::string::npos, "the decompiled shader's form");
  truth_text = truth_text.substr(0, lit) + rope.surface + "  o4 = v0.z;\n}\n";
  truth_text.replace(target_at, one_target.size(),
                     "out float4 o0 : SV_Target4, out float4 o1 : SV_Target0, out float4 o2 : SV_Target1, out float4 o3 : SV_Target2, "
                     "out float o4 : SV_Target3");
  const auto truth_code = CompileText(truth_text, "the shader's material", "ps_5_0");
  ComPtr<ID3D11PixelShader> truth_shader;
  ComPtr<ID3D11PixelShader> rope_shader;
  Require(SUCCEEDED(device->CreatePixelShader(truth_code.data(), truth_code.size(), nullptr, truth_shader.GetAddressOf()))
              && SUCCEEDED(device->CreatePixelShader(rope_code.data(), rope_code.size(), nullptr, rope_shader.GetAddressOf())), "its shaders");
  // object_motion.hpp OnInitPipeline's own words: the record knows the ropes by the game's bytes, Fog Strength goes on its copy too.
  const auto surface_of = [](std::span<const uint8_t> code) {
    const auto games = fog::CodeBefore(code);
    const auto* row = se::ExportRow(games);
    return (row != nullptr ? fog::Patch(se::AddTargets(games, *row)) : std::vector<uint8_t>{});
  };
  auto surface_code = surface_of({static_cast<const uint8_t*>(created.code), created.code_size});
  Check(!rope_code.empty() && rope_code != games_code && !surface_code.empty()
            && surface_code.size() > se::AddTargets(games_code, *se::ExportRow(games_code)).size(),
        "T-SURFACE one of its shaders, behind Fog Strength's patch, and its surface has the strength too");
  Check(surface_of(game_pixel_code).empty(), "T-SURFACE no other shader has a surface");

  Host host = MakeHost(RIGID_SM3, true, true);
  std::mt19937 random(5);
  const auto between = [&](float least, float most) { return std::uniform_real_distribution<float>(least, most)(random); };
  std::vector<float> vertex(size_t{host.vertex_stride} / 4 * 3);
  std::ranges::generate(vertex, [&] { return between(0.1f, 0.9f); });
  constexpr std::array<std::array<float, 4>, 3> PLACES = {{{-9.f, -6.f, 0.f, 1.f}, {9.f, -6.f, 1.f, 1.f}, {0.f, 9.f, 2.f, 1.f}}};
  const size_t place_at = host.vertex_offsets.at("POSITION0") / 4;
  for (size_t index = 0; index < 3; ++index) {
    std::ranges::copy(PLACES[index], vertex.begin() + static_cast<std::ptrdiff_t>((index * host.vertex_stride / 4) + place_at));
  }
  // Its opacity in thousandths: the game writes the texture's alpha x this.
  for (size_t index = 0; index < 3; ++index) vertex[((index * host.vertex_stride) + host.vertex_offsets.at("POSITION4")) / 4 + 3] = 700.f;
  const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
  const std::array<Rows, 3> placed = {At(0.0, 1.0, 5.0, 0.3), At(2.0, 1.0, 5.0, 0.3), At(-4.0, 1.0, -8.0)};
  const auto instances = MakeBuffer(sizeof(placed), D3D11_BIND_VERTEX_BUFFER, placed.data());
  // Its textures (noise; half of the colour's alpha under its cut-out), samplers and constants.
  std::array<ComPtr<ID3D11ShaderResourceView>, 9> views;
  for (size_t slot = 0; slot < views.size(); ++slot) {
    const bool cube = slot >= rope.first_cube;
    constexpr UINT SIDE = 64;
    std::vector<uint32_t> noise(size_t{SIDE} * SIDE * 6);
    std::ranges::generate(noise, random);
    std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {};
    for (size_t face = 0; face < faces.size(); ++face) faces[face] = {.pSysMem = &noise[face * SIDE * SIDE], .SysMemPitch = SIDE * 4};
    const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = (cube ? 6u : 1u),
                                       .Format = (slot < 2 ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM), .SampleDesc = {1, 0},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                       .MiscFlags = (cube ? UINT{D3D11_RESOURCE_MISC_TEXTURECUBE} : 0u)};
    ComPtr<ID3D11Texture2D> texture;
    Require(SUCCEEDED(device->CreateTexture2D(&desc, faces.data(), texture.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, views[slot].GetAddressOf())), "a texture of the draw");
  }
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = 100.f};
  ComPtr<ID3D11SamplerState> sampler;
  Require(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())), "a sampler");
  std::array<std::array<float, 64>, 5> constants = {};
  for (auto& buffer : constants) std::ranges::generate(buffer, [&] { return between(0.1f, 0.9f); });
  constants[2][4] = 0.6f;                               // weather: snow
  constants[2][5] = std::bit_cast<float>(1u);           // its fire branch
  constants[3][1] = constants[3][2] = 0.f;              // rigid_config: neither dissolving nor untextured
  std::array<ComPtr<ID3D11Buffer>, 5> pixel_constants;  // b1-b5
  for (size_t slot = 0; slot < constants.size(); ++slot) pixel_constants[slot] = MakeBuffer(sizeof(constants[slot]), D3D11_BIND_CONSTANT_BUFFER, constants[slot].data());

  bool surfaces_on = false;
  const auto begin = [&](int frame) { BeginSurfaceFrame(frame, surfaces_on); };
  const auto bind = [&] {
    BindGame(host, vertices.Get(), instances.Get(), depth_less.Get());
    context->OMSetRenderTargets(1, color_views[0].GetAddressOf(), depth_view.Get());
    std::array<ID3D11ShaderResourceView*, 9> bound = {};
    std::array<ID3D11SamplerState*, 9> samplers = {};
    std::ranges::transform(views, bound.begin(), [](const auto& view) { return view.Get(); });
    samplers.fill(sampler.Get());
    context->PSSetShaderResources(0, 9, bound.data());
    context->PSSetSamplers(0, 9, samplers.data());
    context->PSSetConstantBuffers(0, 1, camera_constants.GetAddressOf());
    std::array<ID3D11Buffer*, 5> buffers = {};
    std::ranges::transform(pixel_constants, buffers.begin(), [](const auto& buffer) { return buffer.Get(); });
    context->PSSetConstantBuffers(1, 5, buffers.data());
  };
  const auto draw = [&](UINT instance) {
    Command command = MakeCommand(host, 3, 1, instance);
    bool draw_again = false;
    Require(om::internal::DrawObjectMotion(command, &draw_again), "the rope's motion in its own draw");
    context->DrawInstanced(3, 1, 0, instance);
  };
  std::swap(game_pixel_shader, rope_shader);
  std::swap(game_pixel_code, rope_code);
  std::swap(game_surface_code, surface_code);
  const auto start = [&](bool surfaces) {
    Start(&host, RIGID_SM3);
    surfaces_on = surfaces;
    time_now = 1.f;
    // The frame the surface's targets are made in keeps none: what the next one draws must be gone in the last.
    for (const UINT instance : {0u, 0u, 1u}) {
      begin(static_cast<int>(instance));
      bind();
      draw(instance);
      EndFrame();
    }
  };
  const auto& objects = om::internal::state.objects;

  // L7 and L1's first half.
  start(false);
  Check(objects.surface.textures[0] == nullptr && om::Surface(frame_number)[0] == nullptr, "T-SURFACE L7 switched off: no texture");
  const auto digest = [](ID3D11Texture2D* texture, UINT bytes) {
    const auto texels = ReadTexture(texture, bytes);
    uint64_t hash = 14695981039346656037ull;
    for (size_t at = 0; at + 8 <= texels.size(); at += 8) {
      uint64_t word = 0;
      std::memcpy(&word, &texels[at], 8);
      hash = (hash ^ word) * 1099511628211ull;
    }
    return hash;
  };
  const auto output = [&] {
    return std::array<uint64_t, 3>{digest(colors[0].Get(), 16), digest(objects.drawn_motion.Get(), 8), digest(objects.drawn_depth.Get(), 4)};
  };
  const auto without = output();
  start(true);
  const auto with = output();
  Check(without == with, "T-SURFACE L1 the game's target, the motion and its depth unchanged",
        std::format("{:016x} {:016x} {:016x}, with the surface {:016x} {:016x} {:016x}", without[0], without[1], without[2], with[0], with[1], with[2]));

  // L1's second half: the shader's own material of the last frame's draw.
  const auto kept = om::Surface(frame_number);
  const bool there = std::ranges::none_of(kept, [](const auto& view) { return view == nullptr; });
  Check(there, "T-SURFACE the frame's surface is there");
  if (!there) {  // a control's: nothing to judge
    om::SetSurfaceTargets(false);
    std::swap(game_pixel_shader, rope_shader);
    std::swap(game_pixel_code, rope_code);
    std::swap(game_surface_code, surface_code);
    return;
  }
  std::array<ComPtr<ID3D11Texture2D>, 4> truths;
  std::array<ComPtr<ID3D11RenderTargetView>, 4> truth_views;
  bind();
  for (size_t target = 0; target < truths.size(); ++target) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                       .Format = (target == 3 ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT), .SampleDesc = {1, 0},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, truths[target].GetAddressOf()))
                && SUCCEEDED(device->CreateRenderTargetView(truths[target].Get(), nullptr, truth_views[target].GetAddressOf())), "the truth's target");
    constexpr std::array<float, 4> EMPTY = {-1.f};
    context->ClearRenderTargetView(truth_views[target].Get(), EMPTY.data());
  }
  std::array<ID3D11RenderTargetView*, 4> truth_targets = {};
  std::ranges::transform(truth_views, truth_targets.begin(), [](const auto& view) { return view.Get(); });
  context->OMSetRenderTargets(4, truth_targets.data(), nullptr);
  context->PSSetShader(truth_shader.Get(), nullptr, 0);
  context->DrawInstanced(3, 1, 0, 1);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;
  // The two targets' texels, unpacked.
  const auto read_surface = [&] {
    const auto material = ReadTexture(objects.surface.textures[se::MATERIAL].Get(), 16);
    const auto drawn = ReadTexture(objects.surface.textures[se::DRAWN].Get(), 8);
    std::vector<tw_test::ForwardSurface> read(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      std::array<uint32_t, 4> material_texel = {};
      std::array<uint32_t, 2> drawn_texel = {};
      std::memcpy(material_texel.data(), &material[pixel * 16], 16);
      std::memcpy(drawn_texel.data(), &drawn[pixel * 8], 8);
      read[pixel] = tw_test::UnpackForwardSurface(material_texel, drawn_texel);
    }
    return read;
  };
  const auto second_frame = read_surface();
  size_t covered = 0;
  size_t other_pixels = 0;
  double worst_depth = 0.0;
  {
    const auto truth = ReadTexture(truths[3].Get(), 4);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      float own = 0.f;
      std::memcpy(&own, &truth[pixel * 4], 4);
      const float written = second_frame[pixel].depth;
      covered += (own != -1.f ? 1u : 0u);
      other_pixels += ((own != -1.f) != (written != se::NOT_DRAWN) ? 1u : 0u);
      if (own != -1.f && written != se::NOT_DRAWN) worst_depth = std::max(worst_depth, std::abs(double{own} - written));
    }
  }
  Check(covered > PIXELS / 50 && covered < PIXELS / 2 && other_pixels == 0 && worst_depth <= 2.0 / 16777215.0,
        "T-SURFACE L1 the same pixels, their depth", std::format("{} pixels, {} not the shader's, depth {:.2e} off at most", covered, other_pixels, worst_depth));
  {
    const auto normal_gloss = ReadTexture(truths[0].Get(), 16);
    const auto albedo_reflectance = ReadTexture(truths[1].Get(), 16);
    const auto specular = ReadTexture(truths[2].Get(), 16);
    const auto picture = ReadTexture(colors[0].Get(), 16);
    const auto texel = [](const std::vector<uint8_t>& texels, size_t pixel) {
      std::array<float, 4> values = {};
      std::memcpy(values.data(), &texels[pixel * 16], 16);
      return values;
    };
    const auto coded = [](double value) { return std::pow(std::clamp(value, 0.0, 1.0), 1.0 / 2.2); };
    double worst_normal = 0.0;       // degrees
    std::array<double, 5> worst = {};  // steps: albedo, reflectance, specular colour, roughness, alpha
    std::array<double, 2> alphas = {1.0, 0.0};
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const auto& own = second_frame[pixel];
      if (own.depth == se::NOT_DRAWN) continue;
      const auto normal = texel(normal_gloss, pixel);
      const auto albedo = texel(albedo_reflectance, pixel);
      const auto colour = texel(specular, pixel);
      const double alpha = std::clamp(double{texel(picture, pixel)[3]}, 0.0, 1.0);
      double along = 0.0;
      double length = 0.0;
      for (size_t axis = 0; axis < 3; ++axis) {
        along += own.normal[axis] * normal[axis];
        length += double{normal[axis]} * normal[axis];
        worst[0] = std::max(worst[0], std::abs(own.albedo[axis] - std::clamp(double{albedo[axis]}, 0.0, 1.0)) * (axis == 2 ? 1023.0 : 2047.0));
        worst[2] = std::max(worst[2], std::abs(own.coded_specular[axis] - coded(colour[axis])) * 255.0);
      }
      worst_normal = std::max(worst_normal, std::acos(std::clamp(along / std::sqrt(length), -1.0, 1.0)) * 180.0 / std::numbers::pi);
      worst[1] = std::max(worst[1], std::abs(own.reflectance - std::clamp(double{albedo[3]}, 0.0, 1.0)) * 255.0);
      worst[3] = std::max(worst[3], std::abs(own.coded_specular[3] - coded(1.0 - normal[3])) * 255.0);
      worst[4] = std::max(worst[4], std::abs(own.alpha - alpha) * 255.0);
      alphas = {std::min(alphas[0], alpha), std::max(alphas[1], alpha)};
    }
    Check(worst_normal <= 0.01 && std::ranges::all_of(worst, [](double value) { return value <= 1.0; }) && alphas[1] - alphas[0] > 0.1, "T-SURFACE L1 its values",
          std::format("normal {:.4f} degrees; albedo {:.3f}, reflectance {:.3f}, specular colour {:.3f}, roughness {:.3f}, alpha {:.3f} steps at most; alphas {:.2f} to {:.2f}",
                      worst_normal, worst[0], worst[1], worst[2], worst[3], worst[4], alphas[0], alphas[1]));
  }
  truths = {};
  truth_views = {};

  // L2: the third frame: the rope as in the second, then something nearer over a part of it, of no motion.
  begin(2);
  bind();
  draw(1);
  om::internal::RestoreBindings(context.Get());
  context->PSSetShader(rope_shader.Get(), nullptr, 0);  // the plain shader of the other parts
  context->DrawInstanced(3, 1, 0, 2);
  EndFrame();
  // Its alpha planted: 0.1, 0.5 and 1 (26, 128 and 255 of 255), a column each.
  auto own_drawn = ReadTexture(objects.surface.textures[se::DRAWN].Get(), 8);
  constexpr std::array<uint8_t, 3> ALPHAS = {26, 128, 255};
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) own_drawn[(pixel * 8) + 7] = ALPHAS[(pixel % WIDTH) % ALPHAS.size()];
  ComPtr<ID3D11ShaderResourceView> planted_drawn;
  {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = se::FORMATS[se::DRAWN],
                                       .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = own_drawn.data(), .SysMemPitch = WIDTH * 8};
    ComPtr<ID3D11Texture2D> texture;
    Require(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, planted_drawn.GetAddressOf())), "the planted alphas");
  }
  auto third_frame = read_surface();
  const auto final_depth = ReadTexture(depth_texture.Get(), 4);
  struct GuidesConstants {
    Matrix inverse_view_projection;
    std::array<float, 3> eye;
    float padding = 0.f;
    std::array<float, 2> inverse_size = {1.f / WIDTH, 1.f / HEIGHT};
    std::array<float, 10> rest = {};
  };
  const GuidesConstants guides_constants = {.inverse_view_projection = Inverse(camera_now), .eye = {0.04f, 1.5f, -20.f}};
  const auto guides_buffer = MakeBuffer(sizeof(guides_constants), D3D11_BIND_CONSTANT_BUFFER, &guides_constants);
  const D3D11_SHADER_RESOURCE_VIEW_DESC depth_srv_desc = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                          .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11ShaderResourceView> depth_srv;
  Require(SUCCEEDED(device->CreateShaderResourceView(depth_texture.Get(), &depth_srv_desc, depth_srv.GetAddressOf())), "the final depth's view");
  // From a pixel's place to the eye, as the guides' shader has it.
  const auto toward_eye = [&](size_t pixel) {
    const std::array<double, 4> place = {(((pixel % WIDTH) + 0.5) / WIDTH * 2.0) - 1.0, 1.0 - (((pixel / WIDTH) + 0.5) / HEIGHT * 2.0), 0.5, 1.0};
    std::array<double, 4> world = {};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) world[row] += guides_constants.inverse_view_projection[(row * 4) + column] * place[column];
    }
    std::array<double, 3> to_eye = {};
    for (size_t axis = 0; axis < 3; ++axis) to_eye[axis] = guides_constants.eye[axis] - (world[axis] / world[3]);
    return tw_test::Unit(to_eye);
  };
  ComPtr<ID3D11ShaderResourceView> planted_material;
  {
    auto own_material = ReadTexture(objects.surface.textures[se::MATERIAL].Get(), 16);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (((pixel % WIDTH) / ALPHAS.size()) % 4 != 1 || third_frame[pixel].depth == se::NOT_DRAWN) continue;
      const tw_test::Vector view = toward_eye(pixel);
      const tw_test::Vector mirrored = tw_test::Reflected(tw_test::Sum({}, view, -1.0), third_frame[pixel].normal);
      const double between_them = tw_test::Dot(view, mirrored);
      // Seen from behind, or no triangle toward the eye is far enough from both.
      if (tw_test::Dot(third_frame[pixel].normal, view) <= 0.0 || between_them > 0.98) continue;
      const uint32_t face = tw_test::PackForwardOctahedron(tw_test::Unit(tw_test::Sum(view, mirrored, -0.5 * (1.0 + between_them))));
      std::memcpy(&own_material[(pixel * 16) + 4], &face, sizeof(face));
      third_frame[pixel].triangle_normal = tw_test::ForwardOctahedron(face);
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = se::FORMATS[se::MATERIAL],
                                       .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = own_material.data(), .SysMemPitch = WIDTH * 16};
    ComPtr<ID3D11Texture2D> texture;
    Require(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, planted_material.GetAddressOf())), "the planted triangles");
  }
  constexpr std::array<float, 4> ANSWERS = {0.f, 12.5f, -1.f, 65504.f};  // dlaa_bridge.h rt_late_reflection's w, a row each
  ComPtr<ID3D11ShaderResourceView> planted_answer;
  {
    std::vector<DirectX::PackedVector::XMHALF4> texels(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) texels[pixel] = DirectX::PackedVector::XMHALF4(0.5f, 0.5f, 0.5f, ANSWERS[(pixel / WIDTH) % ANSWERS.size()]);
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                       .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = WIDTH * 8};
    ComPtr<ID3D11Texture2D> texture;
    Require(SUCCEEDED(device->CreateTexture2D(&desc, &data, texture.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, planted_answer.GetAddressOf())), "the planted answers");
  }
  struct Guided {
    std::string control;  // empty: the shader as it is
    Change change;
  };
  for (const Guided& row : {Guided{}, Guided{"without the depth's test", {" || !MotionDepthMatches(asfloat(drawn.x), t_depth[id.xy])", ""}},
                            Guided{"its colours whole at every alpha", {"const float cover = surface.alpha;", "const float cover = 1.f;"}},
                            Guided{"its normal mixed too", {"normals[id.xy] = float4(normal, -2.f);",
                                                            "normals[id.xy] = float4(normalize(lerp(normals[id.xy].xyz, normal, cover)), -2.f);"}},
                            Guided{"the answer's distance left out", {"(reflection.w != 0.f) ? max(reflection.w, 0.f) : RrHitDistanceWithoutRay", "RrHitDistanceWithoutRay"}},
                            Guided{"the ground's F0 left", {"lerp(pow(specular_f0[id.xy].rgb, 2.2f), f0, cover)", "pow(specular_f0[id.xy].rgb, 2.2f)"}},
                            Guided{"the lobe's normal not taken", {"if (reflection.w != 0.f) normal = ", "if (false) normal = "}}}) {
    const bool control = !row.control.empty();
    std::vector<Change> changes;
    if (control) changes.push_back(row.change);
    const auto code = CompileFile("aa_rr_surface_guides.cs_5_0", &changes);
    Require(!control || changes[0].found == 1, "the control's text");
    ComPtr<ID3D11ComputeShader> shader;
    Require(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf())), "the guides' shader");
    constexpr std::array GUIDE_FORMATS = {DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT,
                                          DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM};
    constexpr std::array<UINT, GUIDE_FORMATS.size()> GUIDE_BYTES = {4, 4, 8, 1, 2, 4};
    // What stands behind: values each format holds.
    constexpr std::array<std::array<float, 4>, GUIDE_FORMATS.size()> BEHIND = {{{0.25f, 0.5f, 0.75f, 1.f}, {0.75f, 0.25f, 0.0625f, 1.f}, {0.f, 1.f, 0.f, 0.f}, {51.f / 255.f},
                                                                                 {3.5f}, {102.f / 255.f, 51.f / 255.f, 204.f / 255.f, 1.f}}};
    std::array<ComPtr<ID3D11Texture2D>, GUIDE_FORMATS.size()> guides;
    std::array<ComPtr<ID3D11UnorderedAccessView>, GUIDE_FORMATS.size()> guide_views;
    std::array<ID3D11UnorderedAccessView*, GUIDE_FORMATS.size()> uavs = {};
    for (size_t guide = 0; guide < guides.size(); ++guide) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = GUIDE_FORMATS[guide],
                                         .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
      Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, guides[guide].GetAddressOf()))
                  && SUCCEEDED(device->CreateUnorderedAccessView(guides[guide].Get(), nullptr, guide_views[guide].GetAddressOf())), "a guide");
      context->ClearUnorderedAccessViewFloat(guide_views[guide].Get(), BEHIND[guide].data());
      uavs[guide] = guide_views[guide].Get();
    }
    const std::array<ID3D11ShaderResourceView*, 4> inputs = {planted_material.Get(), planted_drawn.Get(), depth_srv.Get(), planted_answer.Get()};
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
    context->CSSetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data(), nullptr);
    context->CSSetConstantBuffers(0, 1, guides_buffer.GetAddressOf());
    context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
    context->ClearState();
    std::array<std::vector<uint8_t>, GUIDE_FORMATS.size()> given;
    for (size_t guide = 0; guide < guides.size(); ++guide) given[guide] = ReadTexture(guides[guide].Get(), GUIDE_BYTES[guide]);
    // An R11G11B10_FLOAT texel's channel and how far apart two values are there.
    const auto channel = [&given](size_t guide, size_t pixel, size_t at) {
      uint32_t texel = 0;
      std::memcpy(&texel, &given[guide][pixel * 4], 4);
      const uint32_t bits = (at == 2 ? 5 : 6);
      const uint32_t exponent = (texel >> ((11 * at) + bits)) & 31u;
      const uint32_t mantissa = (texel >> (11 * at)) & ((1u << bits) - 1);
      const double step = std::ldexp(1.0, static_cast<int>(std::max(exponent, 1u)) - 15 - static_cast<int>(bits));
      return std::array<double, 2>{((exponent != 0 ? (1u << bits) : 0u) + mantissa) * step, step};
    };
    size_t ours = 0;
    size_t behind = 0;
    size_t changed = 0;
    size_t bent = 0;             // whose lobe is not about their normal as drawn
    size_t other_distances = 0;  // or another F0 alpha than 0
    std::array<double, 5> worst = {};
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      const auto& own_surface = third_frame[pixel];
      uint16_t distance = 0;
      std::memcpy(&distance, &given[4][pixel * 2], 2);
      const std::array<uint8_t, 4> f0_code = {given[5][pixel * 4], given[5][(pixel * 4) + 1], given[5][(pixel * 4) + 2], given[5][(pixel * 4) + 3]};
      const float own = own_surface.depth;
      const double cover = own_drawn[(pixel * 8) + 7] / 255.0;
      uint32_t word = 0;
      std::memcpy(&word, &final_depth[pixel * 4], 4);
      const bool final_surface = own != se::NOT_DRAWN && std::abs(double{own} - ((word & 0xFFFFFFu) / 16777215.0)) <= 3.999358e-6;  // motion.hlsli MotionDepthMatches
      std::array<uint16_t, 4> halves = {};
      std::memcpy(halves.data(), &given[2][pixel * 8], 8);
      if (!final_surface) {
        behind += (own != se::NOT_DRAWN ? 1u : 0u);
        bool same = halves == std::array<uint16_t, 4>{0, 0x3C00, 0, 0} && given[3][pixel] == 51 && distance == 0x4300 && f0_code == std::array<uint8_t, 4>{102, 51, 204, 255};
        for (size_t axis = 0; axis < 3; ++axis) same = same && channel(0, pixel, axis)[0] == BEHIND[0][axis] && channel(1, pixel, axis)[0] == BEHIND[1][axis];
        changed += (same ? 0u : 1u);
        continue;
      }
      ++ours;
      const float answer = ANSWERS[(pixel / WIDTH) % ANSWERS.size()];
      const double linear = (own_surface.roughness < 0.05 ? 0.0 : std::sqrt(0.0064 / std::max(std::pow(1.0 - own_surface.roughness, 2.0), 0.0625)));
      const tw_test::Vector view = toward_eye(pixel);
      tw_test::Vector normal = own_surface.normal;
      if (answer != 0.f) {
        const bool plane_known = tw_test::Dot(own_surface.triangle_normal, own_surface.triangle_normal) > 0.0;
        normal = tw_test::ExpectedNormal((plane_known ? own_surface.triangle_normal : normal), normal, view).normal;
        bent += (tw_test::Dot(normal, own_surface.normal) < 0.999 ? 1u : 0u);
      }
      // No ray left a surface whose guide says under 0.25: the sky's (rr_specular.hlsli RrHitDistanceWithoutRay).
      const float want_distance = (answer != 0.f ? std::max(answer, 0.f) : (linear < 0.25 ? 65504.f : 0.f));
      const bool at_the_rule = answer == 0.f && std::abs(linear - 0.25) < 1e-5;
      other_distances += ((!at_the_rule && DirectX::PackedVector::XMConvertHalfToFloat(distance) != want_distance) || f0_code[3] != 0 ? 1u : 0u);
      const double c = std::abs(tw_test::Dot(normal, view));
      // EnvBRDFApprox2 (DLSS-RR Integration Guide's appendix), alpha the linear roughness squared.
      const double a = linear * linear;
      const double a3 = a * a * a;
      const double bias = ((0.99044 - (1.28514 * c)) + (a * (1.29678 - (0.755907 * c))))
                          / ((1.0 + (2.92338 * c) + (59.4188 * c * c * c)) + (a * (20.3225 - (27.0302 * c) + (222.592 * c * c * c)))
                             + (a3 * (121.563 + (626.13 * c) + (316.627 * c * c * c))));
      const double scale = ((0.0365463 + (3.32707 * c)) + (a * (9.0632 - (9.04756 * c))))
                           / ((1.0 + (3.59685 * c * c) - (1.36772 * c * c * c)) + (a * (9.04401 - (16.3174 * c * c) + (9.22949 * c * c * c)))
                              + (a3 * (5.56589 + (19.7886 * c * c) - (20.2123 * c * c * c))));
      const auto mixed = [cover](double stands_behind, double its_own) { return (stands_behind * (1.0 - cover)) + (its_own * cover); };
      for (size_t axis = 0; axis < 3; ++axis) {
        const double f0 = own_surface.reflectance * own_surface.specular[axis];
        // src: RrSpecularAlbedo's own F90 rule, the guide's: saturate(50 x F0's green).
        const double f90 = std::clamp(50.0 * own_surface.reflectance * own_surface.specular[1], 0.0, 1.0);
        const double its_specular = std::clamp((f0 * std::max(0.0, scale)) + (f90 * std::max(0.0, bias)), 0.0, 1.0);
        const auto diffuse = channel(0, pixel, axis);
        const auto specular = channel(1, pixel, axis);
        worst[0] = std::max(worst[0], std::abs(diffuse[0] - mixed(BEHIND[0][axis], own_surface.albedo[axis] * (1.0 - own_surface.reflectance))) / diffuse[1]);
        worst[1] = std::max(worst[1], std::abs(specular[0] - mixed(BEHIND[1][axis], its_specular)) / specular[1]);
        worst[2] = std::max(worst[2], std::abs(DirectX::PackedVector::XMConvertHalfToFloat(halves[axis]) - normal[axis]));
        worst[4] = std::max(worst[4], std::abs(f0_code[axis] - (255.0 * std::pow(mixed(std::pow(double{BEHIND[5][axis]}, 2.2), f0), 1.0 / 2.2))));
      }
      worst[3] = std::max(worst[3], std::abs(given[3][pixel] - (255.0 * mixed(BEHIND[3][0], std::min(linear, 1.0)))));
    }
    const auto told = std::format("{} pixels its own: diffuse {:.3f}, specular {:.3f}, roughness {:.3f}, F0 {:.3f} steps, normal {:.2e} off at most, {} bent, {} another hit "
                                  "distance; {} others changed, {} drawn over", ours, worst[0], worst[1], worst[3], worst[4], worst[2], bent, other_distances, changed, behind);
    // The card cuts a value to its format: up to one whole step, and the double's own last bits over it.
    const bool right = ours > PIXELS / 50 && behind > PIXELS / 1000 && changed == 0 && worst[0] <= 1.01 && worst[1] <= 1.01 && worst[3] <= 1.0 && worst[2] <= 1e-3
                       && worst[4] <= 1.0 && bent > PIXELS / 1000 && other_distances == 0;
    Check(right != control, (control ? "T-SURFACE L2 CONTROL " + row.control + ": seen" : std::string("T-SURFACE L2 the guides")), told);
  }

  // The next moving draw of the run, another shader's: its targets without the surface's; a draw that blends: none.
  begin(3);
  bind();
  draw(1);
  om::internal::pixel_shaders.shaders[reinterpret_cast<uint64_t>(rope_shader.Get())] = {.code = rope_code};
  om::internal::pixel_shaders.generation.fetch_add(1);
  context->PSSetShader(rope_shader.Get(), nullptr, 0);
  draw(2);
  std::array<ID3D11RenderTargetView*, 8> after = {};
  context->OMGetRenderTargets(8, after.data(), nullptr);
  Check(after[0] == color_views[0].Get() && after[1] == nullptr && after[4] == nullptr && after[6] != nullptr,
        "T-SURFACE the next moving draw of the run has the game's targets and the motion's");
  for (auto* view : after) {
    if (view != nullptr) view->Release();
  }
  EndFrame();
  begin(4);
  bind();
  D3D11_BLEND_DESC blend = {};
  blend.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD,
                           .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                           .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  ComPtr<ID3D11BlendState> blending;
  Require(SUCCEEDED(device->CreateBlendState(&blend, blending.GetAddressOf())), "a blend state");
  context->OMSetBlendState(blending.Get(), nullptr, 0xFFFFFFFF);
  draw(1);
  EndFrame();
  Check(om::Surface(frame_number)[0] == nullptr, "T-SURFACE a draw that blends is no surface");
  // A game target at slot 1: the patched shader writes nothing there; the run's next moving draw has it bound again.
  D3D11_TEXTURE2D_DESC game_desc = {};
  colors[0]->GetDesc(&game_desc);
  ComPtr<ID3D11Texture2D> game_texture;
  ComPtr<ID3D11RenderTargetView> game_view;
  Require(SUCCEEDED(device->CreateTexture2D(&game_desc, nullptr, game_texture.GetAddressOf()))
              && SUCCEEDED(device->CreateRenderTargetView(game_texture.Get(), nullptr, game_view.GetAddressOf())), "the game's second target");
  constexpr std::array<float, 4> UNTOUCHED = {};
  context->ClearRenderTargetView(game_view.Get(), UNTOUCHED.data());
  begin(5);
  bind();
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
  const std::array<ID3D11RenderTargetView*, 2> two_targets = {color_views[0].Get(), game_view.Get()};
  context->OMSetRenderTargets(2, two_targets.data(), depth_view.Get());
  draw(1);
  const auto untouched = ReadTexture(game_texture.Get(), 16);
  Check(std::ranges::all_of(untouched, [](auto byte) { return byte == decltype(byte){}; }),
        "T-SURFACE a rope with a game target at slot 1 leaves it alone");
  context->PSSetShader(rope_shader.Get(), nullptr, 0);
  draw(2);
  context->OMGetRenderTargets(8, after.data(), nullptr);
  Check(after[1] == game_view.Get() && after[6] != nullptr, "T-SURFACE the next moving draw has the game's slot 1 again");
  for (auto* view : after) {
    if (view != nullptr) view->Release();
  }
  EndFrame();
  // L9 (R-2397): the motion's own targets hold nothing once the present is done, and the frame's first moving draw does not
  // clear them again: a value written between the two stays where it does not draw.
  begin(1);
  const auto empty = [](const std::vector<uint8_t>& texels) { return std::ranges::all_of(texels, [](uint8_t byte) { return byte == 0; }); };
  Check(empty(ReadTexture(objects.drawn_motion.Get(), 8)) && empty(ReadTexture(objects.drawn_depth.Get(), 4)),
        "T-SURFACE L9 the motion's targets are cleared at the present");
  constexpr std::array<float, 4> MARK = {0.25f, 0.25f, 0.25f, 0.25f};
  context->ClearRenderTargetView(objects.drawn_depth_rtv.Get(), MARK.data());
  bind();
  context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
  draw(1);
  EndFrame();
  float corner = 0.f;
  std::memcpy(&corner, ReadTexture(objects.drawn_depth.Get(), 4).data(), sizeof(corner));
  Check(corner == MARK[0], "T-SURFACE L9 no clear at the frame's first moving draw");

  // L8 (R-2397): the 16 x 16 tiles of the rope's depth, the motion and the motion's depth that kept the clear's value under a
  // finished draw, 352 draws each way behind one to three other pictures of the same submission (alone in it none is lost in
  // either order): cleared at the present, as the add-on does, and once more right before the draw, as it did before
  // (printed: which cards lose some is not ours to demand). Two places in turn: what stands writes no motion of its own.
  if (control_header.empty() && &rope == ROPE_SHADERS.data()) {
    struct Plane {
      ID3D11Texture2D* texture;
      ID3D11RenderTargetView* rtv;
      size_t bytes;
      float cleared;
      ComPtr<ID3D11Texture2D> staging;
      std::array<std::vector<uint8_t>, 2> whole;  // each place's first draw
    };
    std::array<Plane, 3> planes = {{{objects.surface.textures[se::DRAWN].Get(), objects.surface.rtvs[se::DRAWN].Get(), 8, se::NOT_DRAWN},
                                    {objects.drawn_motion.Get(), objects.drawn_motion_rtv.Get(), 8, 0.f},
                                    {objects.drawn_depth.Get(), objects.drawn_depth_rtv.Get(), 4, 0.f}}};
    for (Plane& plane : planes) {
      D3D11_TEXTURE2D_DESC desc = {};
      plane.texture->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, plane.staging.GetAddressOf())), "staging texture");
    }
    std::array<std::array<size_t, 3>, 2> lost_tiles = {};
    std::array<std::array<size_t, 3>, 2> lost_draws = {};
    for (size_t late = 0; late < 2; ++late) {
      for (int turn = -2; turn < 352; ++turn) {  // the first two: the frames before
        const UINT place = static_cast<UINT>(turn + 2) % 2;
        begin(1);
        bind();
        context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        for (int picture = 0; picture <= (turn + 2) % 3; ++picture) {
          constexpr std::array<float, 4> NOTHING = {};
          ID3D11RenderTargetView* other = color_views[1 + (picture % 2)].Get();
          context->ClearRenderTargetView(other, NOTHING.data());
          context->OMSetRenderTargets(1, &other, nullptr);
          context->DrawInstanced(3, 1, 0, 1);
        }
        bind();
        context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        if (late != 0) {
          for (const Plane& plane : planes) {
            const std::array<float, 4> cleared = {plane.cleared};
            context->ClearRenderTargetView(plane.rtv, cleared.data());
          }
        }
        draw(place);
        EndFrame();
        if (turn < 0) continue;
        for (const Plane& plane : planes) context->CopyResource(plane.staging.Get(), plane.texture);
        for (size_t index = 0; index < planes.size(); ++index) {
          Plane& plane = planes[index];
          std::vector<uint8_t>& whole = plane.whole[place];
          D3D11_MAPPED_SUBRESOURCE mapped = {};
          Require(SUCCEEDED(context->Map(plane.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "map texture");
          const auto* texels = static_cast<const uint8_t*>(mapped.pData);
          const size_t row_bytes = WIDTH * plane.bytes;
          if (whole.empty()) {
            for (size_t row = 0; row < HEIGHT; ++row) whole.insert(whole.end(), texels + (row * mapped.RowPitch), texels + (row * mapped.RowPitch) + row_bytes);
          }
          size_t tiles = 0;
          for (size_t top = 0; top < HEIGHT; top += 16) {
            std::array<bool, WIDTH / 16> other = {};
            for (size_t row = top; row < std::min<size_t>(top + 16, HEIGHT); ++row) {
              const uint8_t* now = texels + (row * mapped.RowPitch);
              const uint8_t* first = &whole[row * row_bytes];
              if (std::memcmp(now, first, row_bytes) == 0) continue;
              for (size_t tile = 0; tile < other.size(); ++tile) {
                const size_t at = tile * 16 * plane.bytes;
                other[tile] = other[tile] || std::memcmp(now + at, first + at, 16 * plane.bytes) != 0;
              }
            }
            tiles += static_cast<size_t>(std::ranges::count(other, true));
          }
          context->Unmap(plane.staging.Get(), 0);
          lost_tiles[late][index] += tiles;
          lost_draws[late][index] += (tiles != 0 ? 1u : 0u);
        }
      }
    }
    // The reference: every plane written at the same pixels, the rope's depth of the second place L1's.
    std::array<size_t, 2> drawn = {};
    size_t apart = 0;
    size_t other_depths = 0;
    for (size_t place = 0; place < 2; ++place) {
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        std::array<float, 2> depths = {};
        std::memcpy(&depths[0], &planes[0].whole[place][pixel * 8], 4);
        std::memcpy(&depths[1], &planes[2].whole[place][pixel * 4], 4);
        drawn[place] += (depths[1] != 0.f ? 1u : 0u);
        apart += ((depths[0] != se::NOT_DRAWN) != (depths[1] != 0.f) ? 1u : 0u);
        if (place == 1) other_depths += (depths[0] != second_frame[pixel].depth ? 1u : 0u);
      }
    }
    Check(drawn[0] != 0 && drawn[1] != 0 && apart == 0 && other_depths == 0, "T-SURFACE L8 the first draws are whole",
          std::format("{} and {} pixels, {} in one depth alone, {} not L1's", drawn[0], drawn[1], apart, other_depths));
    const auto text = [&](size_t late) {
      return std::format("rope's depth {} tiles in {}, motion {} in {}, its depth {} in {} of 352 draws", lost_tiles[late][0], lost_draws[late][0],
                         lost_tiles[late][1], lost_draws[late][1], lost_tiles[late][2], lost_draws[late][2]);
    };
    Check(lost_draws[0] == std::array<size_t, 3>{}, "T-SURFACE L8 no tile lost", "cleared at the present: " + text(0) + "; right before the draw: " + text(1));
  }
  // L1's last value. Its rows stand while rays are traced (the drawn depth of two values) and the host knows the camera; before L7's end.
  {
    std::array<double, 3> normal = {};  // of the second frame's triangle, toward its camera
    double toward = 0.0;
    std::array<std::array<double, 3>, 3> corners = {};
    for (size_t corner = 0; corner < 3; ++corner) {
      for (size_t axis = 0; axis < 3; ++axis) {
        for (size_t part = 0; part < 4; ++part) corners[corner][axis] += double{placed[1][(axis * 4) + part]} * PLACES[corner][part];
      }
    }
    constexpr std::array<double, 3> EYE = {0.02, 1.5, -20.0};
    for (size_t axis = 0; axis < 3; ++axis) {
      const size_t next = (axis + 1) % 3;
      const size_t last = (axis + 2) % 3;
      normal[axis] = ((corners[1][next] - corners[0][next]) * (corners[2][last] - corners[0][last])) - ((corners[1][last] - corners[0][last]) * (corners[2][next] - corners[0][next]));
      toward += normal[axis] * (EYE[axis] - corners[0][axis]);
    }
    const double length = std::copysign(std::hypot(normal[0], normal[1], normal[2]), toward);
    om::internal::active.store(true);
    om::internal::drawn_depth_format.store(DXGI_FORMAT_R32G32_FLOAT);
    for (const bool camera_known : {true, false}) {
      if (camera_known) {
        drawn_rows = [](ID3D11Buffer*) -> std::optional<std::array<double, 16>> {
          std::array<double, 16> rows = {};
          std::ranges::copy(camera_now, rows.begin());
          return rows;
        };
      }
      start(true);
      drawn_rows = nullptr;
      size_t pixels = 0;
      size_t none = 0;
      size_t wrong = 0;
      double most = 0.0;
      for (const auto& own : read_surface()) {
        if (own.depth == se::NOT_DRAWN) continue;
        ++pixels;
        const auto& got = own.triangle_normal;
        if (got == std::array<double, 3>{}) {
          ++none;
          continue;
        }
        const double off = std::acos(std::clamp(((got[0] * normal[0]) + (got[1] * normal[1]) + (got[2] * normal[2])) / length, -1.0, 1.0)) * 180.0 / std::numbers::pi;
        most = std::max(most, off);
        wrong += (off > 0.1 ? 1u : 0u);
      }
      const bool right = pixels == covered && none == 0 && wrong * 1000 <= pixels;
      Check(camera_known ? right : none == pixels, (camera_known ? "T-SURFACE L1 the triangle's normal" : "T-SURFACE L1 CONTROL its camera not known: none"),
            std::format("{} pixels, {} without one, {} over 0.1 degrees off, at most {:.4f}", pixels, none, wrong, most));
    }
    om::internal::drawn_depth_format.store(DXGI_FORMAT_R32_FLOAT);
    om::internal::active.store(false);
  }
  om::SetSurfaceTargets(false);
  Check(objects.surface.textures[0] == nullptr, "T-SURFACE switched off again: its memory back");
  std::swap(game_pixel_shader, rope_shader);
  std::swap(game_pixel_code, rope_code);
  std::swap(game_surface_code, surface_code);
}
static void TestSurfaces() {
  const int failures_before = failures;
  for (const RopeShader& rope : ROPE_SHADERS) TestSurface(rope);
  if (!control_header.empty()) {
    const bool caught = failures != failures_before;
    failures = failures_before;
    Check(caught, "CONTROL T-SURFACE " + control_header + " must fail");
  }
}

// T-PORTRAIT  (R-3372, bar L8) with RENODX_TW_FORWARD_LIGHT=1 a figure of the interface (the `_hdr` builds of a thing, a soldier and
//             skin: a camera and a picture of their own, no ground behind them) is drawn as without it: its two targets, the motion and
//             the motion's depth byte for byte, no target of ours bound, no surface kept. Beside them what fades (a soldier's
//             `alpha_overlay` build), so that a test that sees nothing is told: its surface with the switch on, none with it off
//             (bar L7), its picture and motion the same. Bars written before the first run. Printed: against the game's own draw.
//             CONTROLS (run.ps1): a portrait's checksum in the table; the switch not asked.
static void TestPortrait() {
  const int failures_before = failures;
  struct Thing {
    std::string name;
    const Row* row;
    uint32_t hash;
    UINT targets;
    bool fades;
  };
  const std::array<Thing, 4> things = {{{"a thing's portrait", &RIGID_SM3, 0x061015E2, 2, false},
                                        {"a soldier's portrait", &SOLDIER, 0x05B8783B, 2, false},
                                        {"skin's portrait", &SOLDIER, 0x0C0BF110, 2, false},
                                        {"a fading soldier", &SOLDIER, 0x173C681F, 1, true}}};
  std::mt19937 random(11);
  const auto texture = [&](UINT width, UINT height, UINT slices, DXGI_FORMAT format, const void* texels, UINT pitch) {
    std::array<D3D11_SUBRESOURCE_DATA, 6> data = {};
    for (size_t slice = 0; slice < slices; ++slice) data[slice] = {.pSysMem = static_cast<const uint8_t*>(texels) + (slice * pitch * height), .SysMemPitch = pitch};
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = slices, .Format = format, .SampleDesc = {1, 0},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                       .MiscFlags = (slices == 6 ? UINT{D3D11_RESOURCE_MISC_TEXTURECUBE} : 0u)};
    ComPtr<ID3D11Texture2D> made;
    ComPtr<ID3D11ShaderResourceView> view;
    Require(SUCCEEDED(device->CreateTexture2D(&desc, data.data(), made.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(made.Get(), nullptr, view.GetAddressOf())), "a texture of the draw");
    return view;
  };
  // What the pixel shaders read: noise. The vertex stage's t0 to t3: a soldier's bones, the identity.
  constexpr UINT SIDE = 64;
  std::vector<uint32_t> noise(size_t{SIDE} * SIDE * 6);
  std::ranges::generate(noise, random);
  const auto flat = texture(SIDE, SIDE, 1, DXGI_FORMAT_R8G8B8A8_UNORM, noise.data(), SIDE * 4);
  const auto cube = texture(SIDE, SIDE, 6, DXGI_FORMAT_R8G8B8A8_UNORM, noise.data(), SIDE * 4);
  const auto layers = texture(SIDE, SIDE, 4, DXGI_FORMAT_R8G8B8A8_UNORM, noise.data(), SIDE * 4);
  std::vector<float> numbers(size_t{4096} * 4);
  std::ranges::generate(numbers, [&] { return std::uniform_real_distribution<float>(0.1f, 0.9f)(random); });
  const auto pixel_constants = MakeBuffer(static_cast<UINT>(numbers.size() * 4), D3D11_BIND_CONSTANT_BUFFER, numbers.data());
  constexpr UINT PAGE = 256;
  std::vector<std::array<float, 4>> bones(size_t{PAGE} * 4);
  for (size_t texel = 0; texel < bones.size(); ++texel) bones[texel][texel % 3] = 1.f;
  const auto page = texture(PAGE, 4, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, bones.data(), PAGE * 16);
  D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                     .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = 100.f};
  ComPtr<ID3D11SamplerState> smooth;
  ComPtr<ID3D11SamplerState> compared;
  Require(SUCCEEDED(device->CreateSamplerState(&sampler_desc, smooth.GetAddressOf())), "a sampler");
  sampler_desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
  sampler_desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
  Require(SUCCEEDED(device->CreateSamplerState(&sampler_desc, compared.GetAddressOf())), "a comparing sampler");

  for (const Thing& thing : things) {
    auto code = Load(dump_folder + std::format("\\0x{:08X}.ps_4_0.cso", thing.hash));
    ComPtr<ID3D11PixelShader> shader;
    ComPtr<ID3D11ShaderReflection> reflection;
    Require(!code.empty() && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))
                && SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf()))), "a figure's shader");
    std::swap(game_pixel_shader, shader);
    std::swap(game_pixel_code, code);
    Host host = MakeHost(*thing.row, true, true);
    // Two frames' places, 5 cm apart: a soldier's in his vertices, a thing's by instance.
    const std::array<Rows, 2> placed = {At(0.0, 1.0, 5.0, 0.3), At(0.05, 1.0, 5.0, 0.3)};
    std::vector<float> vertex(size_t{host.vertex_stride} / 4 * 6);
    for (size_t at = 0; at < vertex.size(); ++at) vertex[at] = 0.3f + (0.1f * static_cast<float>(at % 4));
    constexpr std::array<std::array<float, 4>, 3> PLACES = {{{-9.f, -6.f, 0.f, 1.f}, {9.f, -6.f, 1.f, 1.f}, {0.f, 9.f, 2.f, 1.f}}};
    for (size_t of = 0; of < 6; ++of) {
      const auto value = [&](const std::string& semantic) {
        return vertex.begin() + static_cast<std::ptrdiff_t>(((of * host.vertex_stride) + host.vertex_offsets.at(semantic)) / 4);
      };
      std::ranges::copy(PLACES[of % 3], value("POSITION0"));
      if (thing.row->kind != om::MotionKind::UNIT) continue;
      for (size_t at = 0; at < 3; ++at) std::copy_n(placed[of / 3].begin() + static_cast<std::ptrdiff_t>(at * 4), 4, value("TEXCOORD" + std::to_string(at)));
      std::fill_n(value("TEXCOORD3"), 4, 0.f);
    }
    const auto vertices = MakeBuffer(static_cast<UINT>(vertex.size() * 4), D3D11_BIND_VERTEX_BUFFER, vertex.data());
    const auto instances = MakeBuffer(sizeof(placed), D3D11_BIND_VERTEX_BUFFER, placed.data());
    struct Seen {
      std::array<std::vector<uint8_t>, 4> planes;  // the game's two targets, the motion, its depth
      bool drawn = true;     // by the in-draw motion
      bool bound = false;    // a target of ours at slot 1 or 2
      bool surface = false;  // kept
    };
    enum class With : uint8_t { GAME_ALONE, SWITCH_OFF, SWITCH_ON };
    const auto run = [&](With with) {
      SetEnvironmentVariableA("RENODX_TW_FORWARD_LIGHT", (with == With::SWITCH_ON ? "1" : nullptr));
      Start(&host, *thing.row);
      om::internal::state.soldier = {};
      time_now = 1.f;
      Seen seen;
      for (UINT frame = 0; frame < 2; ++frame) {
        BeginSurfaceFrame(static_cast<int>(frame), true);
        BindGame(host, vertices.Get(), instances.Get(), depth_less.Get());
        const std::array<ID3D11RenderTargetView*, 2> targets = {color_views[0].Get(), color_views[1].Get()};
        context->OMSetRenderTargets(thing.targets, targets.data(), depth_view.Get());
        const std::array<ID3D11ShaderResourceView*, 4> pages = {page.Get(), page.Get(), page.Get(), page.Get()};
        context->VSSetShaderResources(0, 4, pages.data());
        D3D11_SHADER_DESC desc = {};
        reflection->GetDesc(&desc);
        for (UINT at = 0; at < desc.BoundResources; ++at) {
          D3D11_SHADER_INPUT_BIND_DESC input = {};
          reflection->GetResourceBindingDesc(at, &input);
          for (UINT slot = input.BindPoint; slot < input.BindPoint + input.BindCount; ++slot) {
            if (input.Type == D3D_SIT_CBUFFER) {
              ID3D11Buffer* const buffer = (slot == 0 ? camera_constants.Get() : pixel_constants.Get());
              context->PSSetConstantBuffers(slot, 1, &buffer);
            } else if (input.Type == D3D_SIT_SAMPLER) {
              ID3D11SamplerState* const sampler = ((input.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0 ? compared.Get() : smooth.Get());
              context->PSSetSamplers(slot, 1, &sampler);
            } else {
              const std::map<D3D_SRV_DIMENSION, ID3D11ShaderResourceView*> of_kind = {
                  {D3D_SRV_DIMENSION_TEXTURE2D, flat.Get()}, {D3D_SRV_DIMENSION_TEXTURE2DARRAY, layers.Get()}, {D3D_SRV_DIMENSION_TEXTURECUBE, cube.Get()}};
              Require(input.Type == D3D_SIT_TEXTURE && of_kind.contains(input.Dimension), "a figure's input");
              ID3D11ShaderResourceView* const view = of_kind.at(input.Dimension);
              context->PSSetShaderResources(slot, 1, &view);
            }
          }
        }
        if (with != With::GAME_ALONE) {
          Command command = MakeCommand(host, 3, 1, frame);
          command.arguments.first_vertex = 3 * frame;
          bool draw_again = false;
          seen.drawn = om::internal::DrawObjectMotion(command, &draw_again) && seen.drawn;
          std::array<ID3D11RenderTargetView*, 3> bound = {};
          context->OMGetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), nullptr);
          seen.bound = bound[1] != (thing.targets == 2 ? targets[1] : nullptr) || bound[2] != nullptr;
          for (auto* view : bound) {
            if (view != nullptr) view->Release();
          }
        }
        context->DrawInstanced(3, 1, 3 * frame, frame);
        EndFrame();
      }
      seen.surface = om::Surface(frame_number)[0] != nullptr;
      const auto& objects = om::internal::state.objects;
      const std::array<std::pair<ID3D11Texture2D*, UINT>, 4> planes = {{{colors[0].Get(), 16}, {colors[1].Get(), 16}, {objects.drawn_motion.Get(), 8}, {objects.drawn_depth.Get(), 4}}};
      for (size_t at = 0; at < planes.size(); ++at) {
        if (planes[at].first != nullptr) seen.planes[at] = ReadTexture(planes[at].first, planes[at].second);
      }
      return seen;
    };
    const Seen alone = run(With::GAME_ALONE);
    const Seen off = run(With::SWITCH_OFF);
    const Seen on = run(With::SWITCH_ON);
    size_t covered = 0;
    size_t moved = 0;
    size_t differ = 0;
    for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
      constexpr std::array<uint8_t, 16> NOTHING = {};
      covered += (std::memcmp(&on.planes[0][pixel * 16], NOTHING.data(), 16) != 0 ? 1u : 0u);
      moved += (!on.planes[3].empty() && std::memcmp(&on.planes[3][pixel * 4], NOTHING.data(), 4) != 0 ? 1u : 0u);
      differ += (std::memcmp(&off.planes[0][pixel * 16], &alone.planes[0][pixel * 16], 16) != 0 ? 1u : 0u);
    }
    const bool same = on.planes == off.planes && on.drawn && off.drawn;
    Check(same && covered > 10000 && moved > 10000 && !off.bound && !off.surface && on.bound == thing.fades && on.surface == thing.fades, "T-PORTRAIT " + thing.name,
          std::format("{} pixels drawn, {} with a motion; the switch on and off: {}; with it on a target of ours bound {}, a surface kept {}; with it off {}, {}; {} pixels "
                      "not the game's own draw's",
                      covered, moved, (same ? "the same bytes" : "OTHER BYTES"), on.bound, on.surface, off.bound, off.surface, differ));
    std::swap(game_pixel_shader, shader);
    std::swap(game_pixel_code, code);
  }
  SetEnvironmentVariableA("RENODX_TW_FORWARD_LIGHT", nullptr);
  om::SetSurfaceTargets(false);
  if (!control_header.empty()) {
    const bool caught = failures != failures_before;
    failures = failures_before;
    Check(caught, "CONTROL T-PORTRAIT " + control_header + " must fail");
  }
}

#include "./cards.hpp"
#include "./sky.hpp"
#include "./provoking.hpp"
#if !defined(MOTION_RIGID_BASE)  // run.ps1 -Base: an older object_motion.hpp tells no bodies
#include "./bodies.hpp"
#endif

int main(int argc, char** argv) try {
  Require(argc >= 3, "tests.exe <twattila folder> <the game's shader dump> [parts] [0xDF98CBDF's folder] [control [its scene]]");
  shader_folder = argv[1];
  dump_folder = argv[2];
  const std::string only = (argc > 3 ? argv[3] : "all");
  rope_folder = (argc > 4 ? argv[4] : dump_folder);
  // "--planted <name>" may follow (tw_fault_switch.hpp): no word of the test's own.
  const std::span words(argv, static_cast<size_t>(std::ranges::find_if(argv, argv + argc, [](const char* text) { return std::strcmp(text, "--planted") == 0; }) - argv));
  control_header = (words.size() > 5 && std::string_view(words[5]) != "none" ? words[5] : "");
  only_scene = (words.size() > 6 ? words[6] : "");
  if (only == "cpu") {
    Require(SUCCEEDED(tw_test::CreateNullDevice(&device, &context)), "no null device");
  } else {
    const auto adapter = tw_test::Adapter();
    Require(adapter != nullptr, "no adapter");
    constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
    Require(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (GetEnvironmentVariableA("RENODX_TW_TEST_LAYER", nullptr, 0) != 0 ? D3D11_CREATE_DEVICE_DEBUG : 0), &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf())), "no device");
  }
  mock_device.native = device;
  cmd_list.owner = &mock_device;
  cmd_list.native = context;
  // A pixel shader of the game's kind: three targets from the vertex shader's outputs, with holes.
  game_pixel_code = CompileText(R"(void main(float4 position : SV_Position, float4 world : TEXCOORD0, float4 uv : TEXCOORD1, float4 normal : TEXCOORD2,
    out float4 a : SV_Target0, out float4 b : SV_Target1, out float4 c : SV_Target2) {
    clip(frac(world.x * 3.f + world.y * 2.f) - 0.2f);
    a = float4(world.xyz, 1.f); b = uv; c = normal; })", "the game's pixel shader", "ps_4_0");
  Require(SUCCEEDED(device->CreatePixelShader(game_pixel_code.data(), game_pixel_code.size(), nullptr, game_pixel_shader.GetAddressOf())), "pixel shader");
  camera_constants = MakeBuffer(36 * 16, D3D11_BIND_CONSTANT_BUFFER);
  std::array<float, 64> other = {};
  for (size_t index = 0; index < other.size(); ++index) other[index] = 0.05f * static_cast<float>((index % 5) + 1);
  other_constants = MakeBuffer(sizeof(other), D3D11_BIND_CONSTANT_BUFFER, other.data());
  other.fill(256.f);
  animation_constants = MakeBuffer(sizeof(other), D3D11_BIND_CONSTANT_BUFFER, other.data());
  other.fill(1.5f);
  wind_constants = MakeBuffer(sizeof(other), D3D11_BIND_CONSTANT_BUFFER, other.data());
  for (size_t target = 0; target < colors.size(); ++target) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    Require(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, colors[target].GetAddressOf())), "a target");
    Require(SUCCEEDED(device->CreateRenderTargetView(colors[target].Get(), nullptr, color_views[target].GetAddressOf())), "a target's view");
  }
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS,
                                           .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  constexpr D3D11_DEPTH_STENCIL_VIEW_DESC DEPTH_VIEW_DESC = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  Require(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, depth_texture.GetAddressOf())), "the depth");
  Require(SUCCEEDED(device->CreateDepthStencilView(depth_texture.Get(), &DEPTH_VIEW_DESC, depth_view.GetAddressOf())), "the depth's view");
  D3D11_DEPTH_STENCIL_DESC state = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS};
  Require(SUCCEEDED(device->CreateDepthStencilState(&state, depth_less.GetAddressOf())), "a depth state");
  state = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_EQUAL};
  Require(SUCCEEDED(device->CreateDepthStencilState(&state, depth_equal.GetAddressOf())), "a depth state");
  const D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  Require(SUCCEEDED(device->CreateRasterizerState(&raster_desc, raster.GetAddressOf())), "a rasterizer state");

  const std::vector<std::pair<std::string, std::function<void()>>> parts = {
      {"word", TestWord},   {"kinds", TestKinds}, {"overlap", TestOverlap}, {"camera", TestCamera}, {"full", TestFull}, {"rings", [] { TestRings(control_header == "eight_rings"); }},
      {"banner", TestBanner}, {"grass", TestGrass}, {"picture", TestPicture}, {"old", TestOldHost}, {"api", TestOtherApi}, {"kept", TestKept}, {"soldier", TestSoldierBindings}, {"numbers", TestSoldierNumbers},
      {"twice", TestTwice}, {"rig", TestRig},   {"size", TestSize}, {"standing", TestStanding}, {"scale", TestScale}, {"far", TestFar},
      {"slow", TestSlow},   {"cost", TestCost}, {"cpu", TestCpu},
      {"surface", TestSurfaces}, {"portrait", TestPortrait}, {"dump", TestDump}, {"sky", sky::Test}, {"sea", sea::Test}, {"sea_p7", sea::TestTake}, {"cards", cards::Test}, {"cards_take", cards::TestTake}, {"provoking", provoking::Test}, {"provoking_same", provoking::TestSame},
#if !defined(MOTION_RIGID_BASE)
      {"bodies", bodies::Test},
#endif
  };
  if (only != "all") {
    std::vector<std::string> names;
    for (const auto& [name, part] : parts) names.push_back(name);
    renodx_test::PartNames(only.substr(only.starts_with('-') ? 1 : 0), names);
  }
  for (const auto& [name, part] : parts) {
    // Several: "word,old". "cost" and "cpu" only when named (timing arms: ruling V34, R-2372), "sea_p7" and "cards_take" too (they need a recording).
    // "-sea,far": all but these, as one of the runs that share the whole.
    const bool named = ("," + only.substr(only.starts_with('-') ? 1 : 0) + ",").find("," + name + ",") != std::string::npos;
    const bool wanted = ((only == "all" || only.starts_with('-')) ? name != "cost" && name != "cpu" && name != "sea_p7" && name != "cards_take" && !named : named);
    if (!wanted) continue;
    part();
  }
  context->ClearState();
  std::printf("%s: %d failed\n", (failures == 0 ? "PASS" : "FAIL"), failures);
  return (failures == 0 ? 0 : 1);
} catch (const std::exception& error) {
  std::printf("FAIL: %s\n", error.what());
  return 2;
}
