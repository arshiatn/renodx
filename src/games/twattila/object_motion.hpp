/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <set>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "../../utils/command_action.hpp"
#include "../../utils/command_action_fast.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "../../utils/state.hpp"
#include "./camera_cut.hpp"
#include "./dxbc.hpp"
#include "./dlaa_bridge.hpp"
#include "./dlaa_helper/rt_body_map.h"
#include "./fog_layers.hpp"
#include "./frame_history.hpp"
#include "./frame_trace.hpp"
#include "./nvapi.hpp"
#include "./provoking_index.hpp"
#include "./reflex.hpp"
#include "./soldier_motion.hpp"
#include "./soldier_passes.hpp"
#include "./surface_export.hpp"
#include "./surface_targets.hpp"
#include "./vertex_fetch.hpp"

// Object motion (DLSS's motion vectors of what moves on its own): swaying grass, leaves and branches, units, moving
// rigid objects, deformed meshes and the ocean. Each of their draws is drawn again with its motion vertex shader
// (tools\tw\attila_motion\make_wind_motion_vs.py: the game's code at this frame's and last frame's time for the wind, at
// this frame's and last frame's placement for units and rigid objects, which a placement table carries from one frame
// to the next: motion.hlsli) into the motion target (motion, depth, written), which the host uses where its depth is the
// final one (Attila: DLAA's preparation, Shogun 2: merged into the game's motion vectors).
// Rigid objects (buildings, rocks, ships, siege engines, projectiles: mostly standing) are recorded (their instances'
// rows through stream output; motion_rigid.cs matches them at the frame's end: Resolve) two frames when first seen and
// every RIGID_SAMPLE_PERIOD frames, and while moving, which their records' flags (read back) tell; only moving ones are
// drawn again. The host gives each draw its view (MakeView: the frame, the main depth's size, the cameras).
// A host with Shaders::past_compute_shader (Attila): every rigid draw is recorded and writes its motion, every frame, its
// objects' last placement found by place (motion_past.hlsli, finished by motion_past.cs: FinishPasts), every motion says
// whether it is known (motion.hlsli MOTION_NOT_KNOWN), and a camera cut's frame knows none.
// In-draw (a shader with its motion_draw_*.vs, Attila): the game's own draw writes the motion instead, with that vertex
// shader (the game's outputs and both frames' clip positions) and the game's pixel shader patched to write them
// (dxbc.hpp AddMotionTargets) into targets 6 (motion) and 7 (depth): nothing drawn again, the motion exactly where the
// game's pixels are. The game's pixel shaders that can follow such a vertex shader are kept as the game creates them;
// draws whose pixel shader cannot be patched are drawn again, but with the word (none of their own: ruling V32).
namespace twattila::object_motion {

using Microsoft::WRL::ComPtr;

enum class MotionKind : uint8_t {
  WIND = 0,      // swaying: its wind at camera_VS_PS's time_in_sec
  UNIT = 1,      // skinned: its instance's world rows in TEXCOORD0-2
  RIGID = 2,     // its instance's world rows in POSITION1-3
  DEFORMED = 3,  // cloth, sails, ropes: vertices the CPU moves each frame
  HISTORY = 4,   // the ocean: displaced by textures the game remakes each frame
  SPRITE = 5,    // a soldier drawn as a card
  STRIP = 6,     // a projectile's trail
  PARTICLE = 7,  // a particle's card
  SEA = 8,       // the battle sea: a grid the CPU makes anew each frame round a middle that goes with the camera (motion_sea.hlsli)
};

// A game's vertex shader whose draws move on their own and its motion version; rigid: and its record version
// (motion_record_*.vs: its instances' rows for stream output), deformed: its capture version (motion_capture_*.vs);
// history: the game's vertex shader texture slots (bits) whose last frame's copies the motion shader reads (at
// HISTORY_SRV_SLOT + slot); its in-draw version (motion_draw_*.vs), if any. Without a motion version (a row with the in-draw
// one alone) a draw whose pixel shader cannot be patched has no motion of its own. sea: the compute shader that puts its vertices
// where the draw does (motion_sea_places.cs).
struct MotionShader {
  uint32_t hash = 0;
  std::span<const uint8_t> motion_shader;
  MotionKind kind = MotionKind::WIND;
  std::span<const uint8_t> record_shader;
  uint8_t history_textures = 0;
  std::span<const uint8_t> draw_shader;
  std::span<const uint8_t> places_shader;
};

// The game's moving shaders, the motion pixel shaders (motion_wind.ps, motion_unit.ps, motion_capture.ps) and the rigid
// objects' matching (motion_rigid.cs).
struct Shaders {
  std::span<const MotionShader> shaders;
  std::span<const uint8_t> wind_pixel_shader;
  std::span<const uint8_t> unit_pixel_shader;
  // With it (motion_unit_records.cs) each unit draw streams its soldiers out (a point per instance: their
  // MotionShader::record_shader), recorded at the frame's end (Resolve), and their redraw (unit_pixel_shader without
  // records: motion_unit_recorded.ps) skips hidden pixels early.
  std::span<const uint8_t> unit_records_compute_shader;
  std::span<const uint8_t> capture_pixel_shader;
  std::span<const uint8_t> rigid_compute_shader;
  // With it (motion_past.cs; the rows' shaders their `_past` versions) the rigid objects' pasts are found by place, every
  // frame, instead of rigid_compute_shader's, and every motion says whether it is known. Without it nothing changes.
  std::span<const uint8_t> past_compute_shader;
  // With past_compute_shader: body_answers.cs, which hands on who is who to the ray-traced scene (WriteBodies).
  std::span<const uint8_t> body_answers_shader;
  // With past_compute_shader and a row of MotionKind::SEA: motion_sea_pixels.cs, which finds each sea pixel's water in last frame's
  // grid after the draws (Target).
  std::span<const uint8_t> sea_pixels_shader;
  // With past_compute_shader: told the camera constants of the frame's first moving draw of the main view (it comes before
  // the draws that tell the camera cut: anti_aliasing.hpp NoteMainCamera).
  void (*note_camera)(ID3D11Buffer* camera) = nullptr;
  // With past_compute_shader: the rows this frame's main view is drawn with, for places from its eye (frame_history::UploadedRowsFromEye), by the
  // camera constants of a draw of its own. None: not that view's, or not known in this frame.
  std::optional<std::array<double, 16>> (*drawn_rows)(ID3D11Buffer* camera) = nullptr;
  // With it (Attila, R-2397) a unit's draw keeps the game's own vertex shader, which hands on the numbers of its record and its
  // triangle, for the passes that make the soldiers' motion of them after the draws (soldier_motion.hpp). The rows' in-draw
  // versions are then drawn only while the game's vertex shader's bytes have not come. Empty: nothing changes.
  std::optional<soldier_motion::GeometryNumbers> soldiers;
};

// motion.hlsli's motion_VS (b12): the cameras' view-projection rows, last frame's time, this frame's, the render size;
// the draw's mesh key, whether last frame's placements were recorded (with Shaders::past_compute_shader: whether the draw
// may have a past), its animation texture's key (units) or slot (rigid, deformed); deformed: its first position, positions
// and first vertex, rigid objects by place: the last of the place cells; the cameras' jitter in clip space (this frame's
// xy, last frame's zw) when their rows have it, else 0; this frame's eye, from which both cameras' rows then take places, and last
// frame's (both with Shaders::past_compute_shader).
struct MotionConstants {
  std::array<float, 16> current = {};
  std::array<float, 16> previous = {};
  std::array<float, 4> times = {};
  std::array<uint32_t, 4> unit = {};
  std::array<uint32_t, 4> draw = {};
  std::array<float, 4> jitter = {};
  std::array<float, 4> game_jitter = {};
  std::array<float, 4> eye = {};
  std::array<float, 4> previous_eye = {};
};

// A draw's view (the host's): the frame, the main view's depth size (and its depth texture when known: only draws
// against it, compared only), the motion constants' cameras, times and jitter (the rest the draw's), and parts of the
// draw's camera constants (its vertex shader's b0) copied over them on the GPU (Shogun 2: its camera has last frame's);
// whether the camera cut from last frame's (read with Shaders::past_compute_shader only).
struct View {
  uint64_t frame = 0;
  UINT width = 0;
  UINT height = 0;
  ID3D11Resource* depth = nullptr;
  MotionConstants constants = {};
  std::span<const frame_history::CameraRun> camera_copies = {};
  bool camera_cut = false;
};

// The host's view for a draw with the camera constants `camera`; false: no motion for it.
using MakeView = bool (*)(ID3D11Buffer* camera, View* view);

// A draw of the main view that the game puts into lists of its own in place of a picture, and what it has bound for its tests (the main depth and its
// state, neither null).
struct LayerDraw {
  uint32_t kind = 0;  // LayerPass::kind's answer
  ID3D11DepthStencilView* depth = nullptr;
  D3D11_TEXTURE2D_DESC depth_texture = {};
  ID3D11DepthStencilState* depth_state = nullptr;
  UINT stencil_reference = 0;
};

// Such draws (swaying ones, with Shaders::past_compute_shader) drawn once more behind the game's with their in-draw vertex shader: into what `begin` binds
// (targets, depth, blend state, pixel shader), never into the motion's own targets. All of that is put back here, with the game's lists and their
// counts; what else `begin` changed, `end` puts back. `begin` false: nothing bound, nothing drawn. All three run under this module's lock.
struct LayerPass {
  std::optional<uint32_t> (*kind)(reshade::api::command_list* cmd_list) = nullptr;  // of the bound draw; none: it is no such draw
  bool (*begin)(ID3D11DeviceContext* native, const LayerDraw& draw) = nullptr;
  void (*end)(ID3D11DeviceContext* native) = nullptr;
};

// A draw's mesh: its index buffer (as bound, with its offset) and range (a soldier's body, shield, horse... each its own).
template <typename Arguments>
uint32_t MeshKey(ID3D11Buffer* index_buffer, UINT index_offset, const Arguments& arguments) {
  uint64_t hashed = reinterpret_cast<uintptr_t>(index_buffer) ^ (uint64_t{index_offset} << 32);
  uint32_t vertex_count = 0;
  if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    hashed = hashed * 1099511628211ull ^ arguments.first_index;
    hashed = hashed * 1099511628211ull ^ static_cast<uint32_t>(arguments.vertex_offset);
    vertex_count = arguments.index_count;
  } else {
    vertex_count = arguments.vertex_count;
  }
  hashed = hashed * 1099511628211ull ^ vertex_count;
  return static_cast<uint32_t>(hashed ^ (hashed >> 32));
}

namespace internal {

constexpr UINT MOTION_SLOT = 12;
// The battle sea's vertex: where it is, its resting place, its share of the waves (motion_sea_places.cs).
constexpr UINT SEA_VERTEX_FLOATS = 7;
// Last frame's camera constants, whole (DeviceObjects::cameras), beside them: with Shaders::past_compute_shader. As the game's
// buffer held them: its projection and view-projection with last frame's jitter (anti_aliasing.hpp JitterCamera writes it
// into the buffer).
constexpr UINT CAMERA_SLOT = 11;
// Where a soldier's draw reads its first record (soldier_motion::Bindings): no soldier shader of the game's reads it.
constexpr UINT RECORD_SLOT = dxbc::RECORD_BUFFER;
// The motion constants' rings (DeviceObjects::motion_rings): slots of 16 constants (D3D11.1's unit of offsets and
// counts), room for MOTION_RING_FRAMES frames of them [OURS: as many as DXGI lets wait for the GPU by default
// (IDXGIDevice1::SetMaximumFrameLatency)], at most MOTION_RINGS rings [OURS: 5,000 moving draws a frame
// (tw_motion_rigid T-RING) take 15 over those frames; 64 leave room for four times as many, 16 MB].
constexpr UINT MOTION_RING_SLOT_CONSTANTS = 16;
constexpr UINT MOTION_RING_SLOT_BYTES = MOTION_RING_SLOT_CONSTANTS * 16;
constexpr UINT MOTION_RING_SLOTS = 1024;
constexpr size_t MOTION_RINGS = 64;
constexpr uint64_t MOTION_RING_FRAMES = 3;
static_assert(sizeof(MotionConstants) <= MOTION_RING_SLOT_BYTES);
// motion.hlsli's placement table: cells (a power of two) x slots, each slot a key and four rows; and its bone pool
// (BONE_SOLDIERS x BONE_TEXELS), found by bone key (BONE_SLOTS keys, then the pool's count; and their entries). Last
// frame's bone keys, entries, pool, placement keys and rows at t11-t15 for the units' motion vertex shaders, this frame's
// at u4, u5, u3, u1, u2 for motion_unit.ps, which reads the draw's animation texture at t15.
constexpr UINT PLACEMENT_CELLS = 1u << 16;
constexpr UINT PLACEMENT_SLOTS = 8;
constexpr UINT BONE_TEXELS = 288;
constexpr UINT BONE_SOLDIERS = 16384;
constexpr UINT BONE_SLOTS = 32768;
constexpr UINT PLACEMENT_SRV_SLOT = 11;
constexpr UINT ANIMATION_SRV_SLOT = 15;
// Rigid objects: a frame's records (an instance's rows and (mesh key, draw slot), 64 bytes) and draws (each a slot of
// flags: motion_rigid.cs), how often a standing mesh is sampled, how long a mesh seen moving is kept moving, the flags'
// copies read back in turn, the meshes remembered.
constexpr UINT RIGID_RECORDS = 1u << 16;
constexpr UINT RIGID_RECORD_BYTES = 64;
constexpr UINT RIGID_DRAWS = 8192;
constexpr uint64_t RIGID_SAMPLE_PERIOD = 32;
constexpr uint64_t RIGID_MOVING_FRAMES = 600;
constexpr size_t RIGID_READBACKS = 3;
constexpr size_t RIGID_MESHES = 1u << 16;
// Rigid objects by place (motion_past.hlsli): a frame's objects and draws start with room for RIGID_RECORDS and
// RIGID_DRAWS, doubled for the next frame when one asked for more, up to PAST_RECORDS (a claim's 17 bits); a kept record's
// texels, the lists' cells and entries a record; the counts after the draws' flags.
constexpr UINT PAST_RECORDS = 1u << 17;
constexpr UINT PAST_RECORD_TEXELS = 9;
constexpr UINT PAST_CELLS_PER_RECORD = 4;
constexpr UINT PAST_ENTRIES_PER_RECORD = 2;
constexpr UINT PAST_COUNTS = 2;
constexpr UINT PAST_SRV_SLOT = 14;
// Deformed meshes: a frame's positions (motion.hlsli: last frame's at t9, this frame's anchors at t10) and draws.
constexpr UINT DEFORMED_POSITIONS = 1u << 20;
constexpr UINT DEFORMED_DRAWS = 4096;
constexpr UINT DEFORMED_SRV_SLOT = 9;
// The ocean: last frame's displacement textures at t16 + their slot.
constexpr UINT HISTORY_SRV_SLOT = 16;
constexpr UINT HISTORY_SLOTS = 8;
// The motion draws' vertex shader views (t9-t23), kept for the game.
constexpr UINT MOTION_VIEWS = HISTORY_SRV_SLOT + HISTORY_SLOTS - DEFORMED_SRV_SLOT;
// Units (motion_unit_records.cs): a frame's records (an instance's rows, then its bone base, the animation texture's
// width, the draw's mesh and animation texture keys: 64 bytes), streamed out by motion_unit_point.vs (TEXCOORD2-5).
constexpr UINT UNIT_RECORDS = 1u << 16;
constexpr UINT UNIT_RECORD_BYTES = 64;
constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 4> UNIT_RECORD_OUTPUT = {{
    {.SemanticName = "TEXCOORD", .SemanticIndex = 2, .ComponentCount = 4},
    {.SemanticName = "TEXCOORD", .SemanticIndex = 3, .ComponentCount = 4},
    {.SemanticName = "TEXCOORD", .SemanticIndex = 4, .ComponentCount = 4},
    {.SemanticName = "TEXCOORD", .SemanticIndex = 5, .ComponentCount = 4},
}};
// The stream output of motion_record_*.vs: TEXCOORD0-3.
constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 4> RIGID_RECORD_OUTPUT = {{
    {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4},
    {.SemanticName = "TEXCOORD", .SemanticIndex = 1, .ComponentCount = 4},
    {.SemanticName = "TEXCOORD", .SemanticIndex = 2, .ComponentCount = 4},
    {.SemanticName = "TEXCOORD", .SemanticIndex = 3, .ComponentCount = 4},
}};

// A unit draw's records this frame (motion_unit_records.cs at the frame's end, or before the game packs its bones again:
// FlushUnitRecords) and the animation texture they read; `stale`: the game wrote that texture since, its bones are other
// soldiers' (the records keep their placements, without bones).
struct UnitRecordDraw {
  UINT first = 0;
  UINT count = 0;
  ComPtr<ID3D11ShaderResourceView> animation_map;
  ID3D11Resource* animation_texture = nullptr;  // compared only
  bool stale = false;
};

// A rigid mesh: recorded until `sample_until` (first seen), recorded and drawn again until `moving_until`.
struct RigidMesh {
  uint64_t sample_until = 0;
  uint64_t moving_until = 0;
};

// A texture the game remakes each frame (the ocean's displacement), copied at its first motion draw each frame, in turn.
struct TextureHistory {
  std::array<ComPtr<ID3D11Texture2D>, 2> copies;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
  uint64_t frame = UINT64_MAX;  // the frame copies[frame & 1] is from
  bool continued = false;       // and the other is from the frame before
};

// A frame's draw flags copied for the CPU, and its draws' meshes (none: read).
struct RigidReadback {
  ComPtr<ID3D11Buffer> flags;
  std::vector<uint32_t> meshes;
  uint64_t frame = 0;
};

// A buffer's views (a typed buffer of `count` elements).
struct BufferViews {
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
  UINT count = 0;
};

// The rigid objects' pasts by place (motion_past.cs): this frame's objects as their draws stream them out (an instance's
// rows and (mesh key, draw slot)), this frame's and last frame's records (in turn; a side's `records` finished in `frame`),
// the lists of last frame's records by place (read by the draws at t14, t15; the records at t16) and of those nobody took,
// the records' claims and the objects' picks.
struct PastObjects {
  struct Side {
    BufferViews kept;
    UINT records = 0;
    uint64_t frame = UINT64_MAX;
  };
  ComPtr<ID3D11ComputeShader> compute;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> streamed;
  ComPtr<ID3D11ShaderResourceView> streamed_srv;
  std::array<Side, 2> sides;
  BufferViews cells;
  BufferViews next;
  BufferViews free_cells;
  BufferViews free_next;
  BufferViews claims;
  BufferViews picks;
  BufferViews flags;
  UINT capacity = 0;       // objects
  UINT draw_capacity = 0;  // draws
  size_t index = 0;        // this frame's side
  uint64_t frame = UINT64_MAX;
  bool previous = false;   // last frame's records are listed
  float time_step = 0.f;   // this frame's time_in_sec - last frame's, at least 0
  UINT count = 0;          // this frame's objects
  std::vector<uint32_t> draws;  // and their draws' meshes
  UINT asked = 0;          // the objects and draws that asked for room
  UINT draws_asked = 0;
  // The trace's: objects without room (a larger frame than the last: no motion; above PAST_RECORDS: not known), those
  // another object's claim took the record from, and the walks of a list cut short, in the last frame read back.
  UINT no_room = 0;
  UINT not_tracked = 0;
  uint32_t lost = 0;
  uint32_t cut = 0;
};

// motion_past.cs's constants and phases.
struct PastConstants {
  uint32_t count = 0;
  uint32_t phase = 0;
  uint32_t has_past = 0;
  uint32_t campaign = 0;
  uint32_t last_cell = 0;
  float time_step = 0.f;
  uint32_t counts_at = 0;
  uint32_t unused = 0;
};
enum class PastPhase : uint32_t { LISTS = 0, CLAIM = 1, SETTLE = 2, FREE = 3, FIT = 4, WIN = 5 };

// The last moving draw's records among its frame's (TakeBodyRecord): its mesh and its range of instances.
struct DrawnBody {
  uint32_t mesh = 0;
  uint32_t first_instance = 0;
  uint32_t instances = 0;
  dlaa_bridge::BodyRecord record;
};

// An in-draw vertex shader's outputs (the game's; MOTION0 / MOTION1 at `motion_register` and the next): the game's
// pixel shaders that can follow it read only these.
struct DrawOutput {
  std::string name;
  uint32_t index = 0;
  uint32_t reg = 0;
  uint8_t mask = 0;
};
struct DrawSignature {
  std::vector<DrawOutput> outputs;
  uint32_t motion_register = 0;  // 0: no in-draw version
};

// A game pixel shader that can follow an in-draw vertex shader: its code and its patched versions by MOTION register
// (null: not patchable there). `surface_code`: its code with its surface in targets 1 and 2 (surface_export.hpp; empty: not one
// of those), whose patched versions have SURFACE_COPY in their register.
constexpr uint32_t SURFACE_COPY = 1u << 31;
// The patched version that writes a soldier's two numbers instead (no MOTION register; Shaders::soldiers), the
// triangle's in a register.
constexpr uint32_t NUMBER_COPY = 1u << 30;
// With it: the triangle's number from SV_PrimitiveID where its shader can take it.
constexpr uint32_t PRIMITIVE_COPY = 1u << 29;
struct GamePixelShader {
  uint32_t hash = 0;
  std::vector<uint8_t> code;
  std::vector<uint8_t> surface_code;
  dxbc::PartMasks read_parts = {};  // of the inputs, by the code above that reads more; known with a NUMBER_COPY
  std::vector<size_t> by_primitive_id;  // the motion shaders (index) before it whose geometry shader is gone (GeometryNumbers::gone)
  struct Patched {
    uint32_t copy = 0;
    ComPtr<ID3D11PixelShader> shader;
    dxbc::NumberSource number_source = dxbc::NumberSource::REGISTER;  // where a NUMBER_COPY finds the triangle's number
  };
  std::vector<Patched> patched;
};

// The bindings in-draw motion draws leave bound for the next one (the game's put back before any other draw:
// RestoreBindings; switching them twice a draw cost the driver ~1 us a moving draw): the game's and ours (a binding still
// ours stands for the game's). The game's targets and depth with targets 6 and 7 (`targets_kept`: until the game binds
// its own).
struct InDraw {
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11VertexShader> our_vertex_shader;
  ComPtr<ID3D11GeometryShader> geometry_shader;  // a soldier's draw alone (soldier_motion::Bindings), ours null after any other
  ComPtr<ID3D11GeometryShader> our_geometry_shader;
  ComPtr<ID3D11InputLayout> input_layout;  // where the soldier's shader reads its vertices itself (vertex_fetch.hpp), ours null after any other
  ComPtr<ID3D11InputLayout> our_input_layout;
  ComPtr<ID3D11Buffer> index_buffer;  // where provoking_index.hpp's stands in for it, likewise (vertex_fetch::GameIndexBuffer)
  ComPtr<ID3D11Buffer> our_index_buffer;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  UINT index_offset = 0;
  ComPtr<ID3D11Buffer> vs_record;  // at RECORD_SLOT, a soldier's draw alone too
  ComPtr<ID3D11Buffer> our_vs_record;
  UINT our_vs_record_first = 0;  // as our_vs_first
  UINT our_vs_record_count = 0;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11PixelShader> our_pixel_shader;
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11BlendState> our_blend;
  ComPtr<ID3D11Buffer> vs_constants;  // ours: the motion constants
  ComPtr<ID3D11Buffer> our_vs_constants;
  UINT our_vs_first = 0;  // where they start and how many (D3D11.1's offsets; both 0: bound without)
  UINT our_vs_count = 0;
  ComPtr<ID3D11Buffer> vs_camera;  // at CAMERA_SLOT; ours: DeviceObjects::cameras
  ComPtr<ID3D11Buffer> our_vs_camera;
  ComPtr<ID3D11Buffer> camera;  // the game's at b0 (never changed here)
  std::array<ComPtr<ID3D11ShaderResourceView>, MOTION_VIEWS> motion_views;  // t9-t23
  std::array<ComPtr<ID3D11ShaderResourceView>, MOTION_VIEWS> our_views;
  std::array<ComPtr<ID3D11RenderTargetView>, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets;
  ComPtr<ID3D11DepthStencilView> depth_stencil;
  D3D11_TEXTURE2D_DESC depth_desc = {};  // its texture's (checked at the targets' first draw)
  std::array<ID3D11RenderTargetView*, surface_export::TARGETS> surface_slots = {};  // bound at slots 1 and 2 (compared only)
  bool standing = false;  // targets 5 to 7 stay behind the draw: what stands writes its surface there too (BindStandingTargets)
};

// The last in-draw draw's look-up of its pixel shader (in PixelShaders, under its lock at its `generation`): the game's
// pixel shader (compared only) and the motion shader, whether that pixel shader can follow it and its version patched
// for the motion shader's MOTION register or for a soldier's numbers (null: not patchable there).
struct InDrawLookup {
  uint64_t game_key = 0;
  size_t index = SIZE_MAX;
  bool numbers = false;
  uint64_t generation = UINT64_MAX;
  bool follows = false;
  bool surface = false;  // `patched` writes its surface too (SURFACE_COPY)
  dxbc::PartMasks read_parts = {};  // GamePixelShader's
  bool by_primitive_id = false;     // `patched` is a PRIMITIVE_COPY
  dxbc::NumberSource number_source = dxbc::NumberSource::REGISTER;
  ComPtr<ID3D11PixelShader> patched;
};

// A binding of the game's: `bound` (held by the caller), or where that is still ours from the last in-draw motion draw, the
// game's then (held by the kept bindings).
template <typename T>
T* GameBinding(T* bound, const ComPtr<T>& ours, const ComPtr<T>& game) {
  return (bound != nullptr && bound == ours.Get()) ? game.Get() : bound;
}

// A ring of the motion constants (dynamic) and an event after the last draw that read it, ended when the next ring took
// over (the GPU may read the ring until that event); the last frame that wrote it.
struct MotionRing {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11Query> read_done;
  bool ended = false;
  uint64_t frame = 0;
};

inline HRESULT MakeMotionRing(ID3D11Device* device, MotionRing* ring) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = MOTION_RING_SLOTS * MOTION_RING_SLOT_BYTES, .Usage = D3D11_USAGE_DYNAMIC,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
  const D3D11_QUERY_DESC query_desc = {.Query = D3D11_QUERY_EVENT};
  if (const HRESULT result = device->CreateBuffer(&desc, nullptr, ring->buffer.GetAddressOf()); FAILED(result)) {
    return result;
  }
  return device->CreateQuery(&query_desc, ring->read_done.GetAddressOf());
}

// The fallbacks that went on without a word (G23 2i-5): each says once per process what it gave up and the failed
// creation's HRESULT; no per-frame lines.
enum class Fallback : uint32_t { RING, RING_GROWN, TARGETS, TABLES, HISTORY, DEPTH_STATE, RASTERIZER, BLEND, SURFACE, SOLDIER_RECORDS, SOLDIER_MESH, SOLDIER_PASSES, SOLDIER_TARGETS, SEA, FACE_TARGET, DEPTH_CHANGE };
static std::atomic<uint32_t> fallbacks_said = 0;

inline void SayFallback(Fallback fallback, std::string_view what, HRESULT result) {
  const uint32_t bit = 1u << static_cast<uint32_t>(fallback);
  if ((fallbacks_said.fetch_or(bit, std::memory_order_relaxed) & bit) != 0u) return;
  renodx::utils::log::w(
      std::format("[Total War] Object motion: {} (HRESULT 0x{:08X}).", what, static_cast<uint32_t>(result)));
}

// The immediate context under ReShade's command list (looked up again when that changes); null: another API's (the frame
// generation's D3D12 swap chain in the same process).
inline ID3D11DeviceContext* NativeContext(reshade::api::command_list* cmd_list) {
  thread_local uint64_t wrapped = 0;
  thread_local ID3D11DeviceContext* native = nullptr;
  if (const uint64_t current = cmd_list->get_native(); current != wrapped) {
    auto* const device = cmd_list->get_device();
    native = nullptr;
    if (device == nullptr || device->get_api() == reshade::api::device_api::d3d11) {
      native = reinterpret_cast<ID3D11DeviceContext*>(current);
      renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    }
    wrapped = current;
  }
  return native;
}

// The device's motion objects: the shaders, their constants, the redraw's target without the word (the main depth's size;
// R32G32_UINT: the motion as two halves and the depth, motion.hlsli MotionTexel; with the word nothing is drawn again),
// the depth-stencil states (the game's comparison, no writes) and rasterizer states (the game's, biased toward
// the camera) it draws with; the units' placement tables (this frame's and last frame's, in turn).
struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  // The immediate context DrawObjectMotion last prepared `device` for (no reference: `device` holds it, so a context at
  // this address is that device's).
  ID3D11DeviceContext* context = nullptr;
  bool made = false;
  std::vector<ComPtr<ID3D11VertexShader>> motion_shaders;  // as Shaders::shaders
  ComPtr<ID3D11PixelShader> wind_pixel_shader;
  ComPtr<ID3D11PixelShader> unit_pixel_shader;
  ComPtr<ID3D11Buffer> motion_constants;
  // The motion constants of the draws that take none of the camera's on the GPU (a copy cannot write a dynamic buffer),
  // a slot each in a ring (a dynamic buffer) bound by its offset (D3D11.1), written with Map no-overwrite: no
  // UpdateSubresource into a buffer the GPU may still read. A full ring hands over to the next in turn
  // where the GPU never had that one (discarded: its first map) or it is MOTION_RING_FRAMES frames old and the GPU has
  // finished its draws (its event: no-overwrite from its first slot), else to a new one (discarded) up to MOTION_RINGS,
  // and there to the next discarded (the driver may wait for its draws). Empty where the device has no constant offsets
  // or no-overwrite maps of constant buffers (motion_constants then). The ring written, its next slot, the last one's
  // first constant (UINT_MAX: none yet) and its constants.
  std::vector<MotionRing> motion_rings;
  ID3D11DeviceContext1* context1 = nullptr;  // `context`'s (the same object: no reference)
  size_t current_ring = 0;
  UINT ring_next = MOTION_RING_SLOTS;
  UINT ring_first = UINT_MAX;
  MotionConstants ring_uploaded = {};
  uint32_t rings_retaken = 0;  // the trace's: rings taken again within MOTION_RING_FRAMES frames (at the cap)
  ComPtr<ID3D11Texture2D> motion;
  std::array<UINT, 2> motion_size = {};  // the targets' width and height, kept at their creation (no GetDesc per moving draw)
  DXGI_FORMAT drawn_motion_format = DXGI_FORMAT_UNKNOWN;  // the in-draw motion target's, likewise (internal::drawn_motion_format)
  DXGI_FORMAT drawn_depth_format = DXGI_FORMAT_UNKNOWN;   // and the depth's beside it (internal::drawn_depth_format)
  ComPtr<ID3D11RenderTargetView> motion_rtv;
  ComPtr<ID3D11ShaderResourceView> motion_srv;
  std::array<ComPtr<ID3D11DepthStencilState>, 9> motion_depth_states;  // by D3D11_COMPARISON_FUNC
  std::vector<std::pair<D3D11_RASTERIZER_DESC, ComPtr<ID3D11RasterizerState>>> motion_rasterizer_states;
  uint64_t motion_frame = UINT64_MAX;  // the frame the targets were last written in
  uint64_t targets_made_frame = UINT64_MAX;  // standing draws wait for the next: a clear right before a draw loses tiles (Surface)
  bool motion_cleared = false;         // since their last draw (ClearMotionTargets)
  bool depth_change_refused = false;   // no room for motion targets of four channels: two on this device (MakeMotionTargets)
  MotionConstants motion_uploaded = {};
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> placement_key_srvs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> placement_key_uavs;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> placement_srvs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> placement_uavs;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> bone_srvs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> bone_uavs;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> bone_key_srvs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> bone_key_uavs;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> bone_entry_srvs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> bone_entry_uavs;
  // This frame's animation textures the units' draws read (their position + 1: the bone pool's key with the bone base),
  // compared only. One the game writes again (it packs, draws and packs again into the same pages until all its soldiers
  // are drawn) is null from then on, so its next draws take a new key: two packs' soldiers at one place of one page never
  // share a key.
  std::vector<ID3D11Resource*> animation_textures;
  // The last draw's animation view, its texture and key, its depth state and that's description, and its depth view
  // (held: no other view takes its address; a view's texture and description never change), that's texture (null: none
  // or not 2D; compared only) and description (consecutive draws share them).
  ComPtr<ID3D11ShaderResourceView> last_animation_map;
  ID3D11Resource* last_animation_texture = nullptr;
  uint32_t last_animation_key = 0;
  ComPtr<ID3D11DepthStencilState> last_depth_state;
  D3D11_DEPTH_STENCIL_DESC last_depth_desc = {};
  ComPtr<ID3D11DepthStencilView> last_depth_view;
  ID3D11Resource* last_depth_texture = nullptr;
  D3D11_TEXTURE2D_DESC last_depth_texture_desc = {};
  size_t placement_index = 0;            // this frame's table
  uint64_t placement_frame = UINT64_MAX;  // the frame it was cleared in
  bool previous_placements = false;      // last frame's table was written last frame
  // Rigid objects: the record shaders (as Shaders::shaders; the vertex shader and its stream output), the matching, its
  // constants, this frame's records and draws (their meshes), their flags and copies, the meshes seen.
  std::vector<ComPtr<ID3D11VertexShader>> record_shaders;
  std::vector<ComPtr<ID3D11GeometryShader>> record_outputs;
  ComPtr<ID3D11ComputeShader> rigid_compute;
  ComPtr<ID3D11Buffer> rigid_constants;
  ComPtr<ID3D11Buffer> rigid_records;
  ComPtr<ID3D11ShaderResourceView> rigid_records_srv;
  ComPtr<ID3D11UnorderedAccessView> rigid_flags_uav;
  std::array<RigidReadback, RIGID_READBACKS> rigid_readbacks;
  UINT rigid_record_count = 0;
  std::vector<uint32_t> rigid_draws;
  std::unordered_map<uint32_t, RigidMesh> rigid_meshes;
  // With Shaders::past_compute_shader: the rigid objects' pasts by place, and the main view's whole camera constants, this
  // frame's and last frame's (in turn: cameras[camera_frame & 1] is from camera_frame).
  PastObjects past;
  // Who is who, for the ray-traced scene (WriteBodies; null: not handed in), the frame it was written for and the last moving draw.
  ComPtr<ID3D11ComputeShader> body_answers;
  ComPtr<ID3D11Buffer> body_constants;
  uint64_t bodies_frame = UINT64_MAX;
  DrawnBody drawn_body;
  std::array<ComPtr<ID3D11Buffer>, 2> cameras;
  uint64_t camera_frame = UINT64_MAX;
  bool previous_camera = false;  // and the other one from the frame before, without a cut between them
  // Deformed meshes: the capture's pixel shader and states (no depth, every point drawn), the positions (this frame's
  // and last frame's, with the tables), this frame's anchors, positions and draws.
  ComPtr<ID3D11PixelShader> capture_pixel_shader;
  ComPtr<ID3D11DepthStencilState> capture_depth_state;
  ComPtr<ID3D11RasterizerState> capture_rasterizer;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> deformed_position_srvs;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 2> deformed_position_uavs;
  ComPtr<ID3D11ShaderResourceView> anchor_srv;
  ComPtr<ID3D11UnorderedAccessView> anchor_uav;
  UINT deformed_position_count = 0;
  UINT deformed_draw_count = 0;
  // The ocean: its displacement textures by slot.
  std::array<TextureHistory, HISTORY_SLOTS> texture_histories;
  // The battle sea (MotionKind::SEA): the compute shaders (as Shaders::shaders; `pixels` null: no sea), a copy of the vertices the
  // game's buffer holds at the frame's first sea draw, where that draw puts them and their resting places (in turn:
  // places[frame & 1] is of `frame`), that draw's buffer (compared only) and grid, whether the other places are of the same grid a
  // frame before, and the constants of the pixels that wait for their pass.
  struct Sea {
    std::vector<ComPtr<ID3D11ComputeShader>> places_shaders;
    ComPtr<ID3D11ComputeShader> pixels;
    ComPtr<ID3D11Buffer> pixel_constants;
    BufferViews vertices;
    std::array<BufferViews, 2> places;
    const ID3D11Buffer* drawn_vertices = nullptr;
    UINT drawn_offset = 0;
    uint32_t spokes = 0;
    uint32_t rings = 0;
    uint64_t frame = UINT64_MAX;
    bool continued = false;
    bool waiting = false;
    MotionConstants constants = {};
  } sea;
  // Units' streamed records (Shaders::unit_records_compute_shader): the recording, its range, this frame's records, the
  // draws they came from (the first `unit_record_draws_recorded` of them recorded) and the thread that drew them (the
  // immediate context's).
  ComPtr<ID3D11ComputeShader> unit_records_compute;
  ComPtr<ID3D11Buffer> unit_record_constants;
  ComPtr<ID3D11Buffer> unit_records;
  ComPtr<ID3D11ShaderResourceView> unit_records_srv;
  UINT unit_record_count = 0;
  std::vector<UnitRecordDraw> unit_record_draws;
  size_t unit_record_draws_recorded = 0;
  std::thread::id unit_record_thread;
  // In-draw: the vertex shaders (as Shaders::shaders; null: none), the targets (the motion in render pixels in
  // drawn_motion_format's format, R32G32_FLOAT by default [NV: DLSS Programming Guide 3.6.1, RR guide 3.4.6: RG32_FLOAT or
  // RG16_FLOAT]; R32_FLOAT: the depth, 0 not written; the main depth's size, cleared each frame) and the blend states
  // (the game's, targets 6 and 7 without blending: by the game's state, kept so no other takes its address).
  std::vector<ComPtr<ID3D11VertexShader>> draw_shaders;
  ComPtr<ID3D11Texture2D> drawn_motion;
  ComPtr<ID3D11RenderTargetView> drawn_motion_rtv;
  ComPtr<ID3D11ShaderResourceView> drawn_motion_srv;
  ComPtr<ID3D11Texture2D> drawn_depth;
  ComPtr<ID3D11RenderTargetView> drawn_depth_rtv;
  ComPtr<ID3D11ShaderResourceView> drawn_depth_srv;
  // While rays are traced, the drawn triangle's own normal (dxbc.hpp FACE_TARGET; R32_UINT, 0: none), and the rows its place comes from
  // (FACE_ROWS_SLOT). The draws alone write it: the passes below leave it, so it has no second one.
  ComPtr<ID3D11Texture2D> drawn_face;
  ComPtr<ID3D11RenderTargetView> drawn_face_rtv;
  ComPtr<ID3D11ShaderResourceView> drawn_face_srv;
  ComPtr<ID3D11Buffer> face_rows;
  // With the soldiers' passes (Soldiers::passes) or the sea's (Sea::pixels) a second pair: they read the one the draws wrote and write
  // the other, which is then the frame's; the draws after them go on in it (Target).
  ComPtr<ID3D11UnorderedAccessView> drawn_motion_uav;
  ComPtr<ID3D11UnorderedAccessView> drawn_depth_uav;
  struct OtherDrawn {
    ComPtr<ID3D11Texture2D> motion;
    ComPtr<ID3D11RenderTargetView> motion_rtv;
    ComPtr<ID3D11ShaderResourceView> motion_srv;
    ComPtr<ID3D11UnorderedAccessView> motion_uav;
    ComPtr<ID3D11Texture2D> depth;
    ComPtr<ID3D11RenderTargetView> depth_rtv;
    ComPtr<ID3D11ShaderResourceView> depth_srv;
    ComPtr<ID3D11UnorderedAccessView> depth_uav;
  } drawn_other;
  // Ours for each of the game's: its own on its targets; DRAWN_SLOTS never blended, and written by a final surface alone.
  struct DrawnBlend {
    ComPtr<ID3D11BlendState> game;
    bool final_surface = false;
    ComPtr<ID3D11BlendState> ours;
  };
  std::vector<DrawnBlend> drawn_blend_states;
  // The surfaces of the frame's solid draws of surface_export.hpp's shaders (surface_targets): made at the first such draw
  // at the main depth's size, NOT_DRAWN in the depth between the frames (SetSurfaceTargets). Never cleared right before a
  // draw: the card then left whole 16 x 16 tiles of it at the clear's value in 75 to 86 of 352 draws, cleared earlier in
  // none (R-2397; legal D3D11, its cause not known), so the frame they are made in keeps none.
  struct Surface {
    std::array<ComPtr<ID3D11Texture2D>, surface_export::TARGETS> textures;
    std::array<ComPtr<ID3D11RenderTargetView>, surface_export::TARGETS> rtvs;
    std::array<ComPtr<ID3D11ShaderResourceView>, surface_export::TARGETS> srvs;
    std::array<UINT, 2> size = {};  // the size they were last made or refused at
    bool cleared = false;           // since the last draw into them
    uint64_t frame = UINT64_MAX;
  } surface;
  InDrawLookup in_draw_lookup;
  // The soldiers' draws with numbers (Shaders::soldiers; without: `shaders` null): the vertex shaders' versions, by row the
  // game's one among them (none: its bytes have not come yet), and what the frame's draws left for the passes.
  struct Soldiers {
    struct VertexShader {
      size_t index = 0;  // NumberShaders::codes'
      bool four_bones = false;
    };
    std::unique_ptr<soldier_motion::NumberShaders> shaders;
    std::vector<std::optional<VertexShader>> vertex_shaders;
    bool primitive_id = false;     // GeometryNumbers::primitive_id on this card
    bool provoking = false;        // GeometryNumbers::provoking on this card (provoking_index.hpp, until it is refused)
    std::set<std::tuple<uint32_t, uint32_t, bool>> second_passes;  // with it: the vertex and pixel shaders told of (depth tested again, not written), numbered or not
    bool targets_missing = false;  // no second pair of targets at this size: their draws as before
    soldier_motion::Records records;
    ComPtr<ID3D11Buffer> one_record;  // without D3D11.1's offsets
    soldier_motion::BonePages pages;
    // The slot of last_animation_map's page as the frame's last soldiers' draw took it (the game wrote it or another map was
    // drawn since: none).
    UINT last_page = soldier_motion::NO_SLOT;
    std::vector<soldier_motion::Draw> draws;  // of `frame`; let go at the present (ClearMotionTargets)
    uint64_t frame = UINT64_MAX;
    std::thread::id thread;      // of `draws`
    uint64_t idle_presents = 0;  // since a soldiers' draw
    soldier_motion::MeshCopies mesh_copies;
    soldier_motion::FetchBuffers fetch;
    UINT meshes_copied = 0;
    // The passes after the draws (none: not handed in, or refused): the frame's camera as its first of these draws had it, and
    // how many of `draws` have their pixels' motion.
    std::optional<soldier_motion::Passes> passes;
    MotionConstants view;
    bool camera_cut = false;
    size_t resolved_draws = 0;
    // The plugin's table of the frame's soldiers, until the present (SetSoldierKeys; empty: found by place).
    std::vector<attila64_plugin::SoldierKeySlot> keys;
    std::vector<std::array<float, 4>> moves;
    uint32_t key_frame = 0;
  } soldiers;
};

// The motion's targets as where nothing moved.
inline void ClearMotion(ID3D11DeviceContext* native, DeviceObjects* objects) {
  constexpr std::array<float, 4> NONE = {};
  for (ID3D11RenderTargetView* view : {objects->motion_rtv.Get(), objects->drawn_motion_rtv.Get(), objects->drawn_depth_rtv.Get(), objects->drawn_face_rtv.Get()}) {
    if (view != nullptr) {
      native->ClearRenderTargetView(view, NONE.data());
    }
  }
  objects->motion_cleared = true;
}

// A constant buffer bound at MOTION_SLOT is ours: the one buffer or a ring.
inline bool MotionConstantsOurs(const DeviceObjects& objects, const ComPtr<ID3D11Buffer>& bound) {
  return bound
         && (bound == objects.motion_constants
             || std::ranges::any_of(objects.motion_rings, [&](const MotionRing& ring) { return bound == ring.buffer; }));
}

inline bool CameraOurs(const DeviceObjects& objects, ID3D11Buffer* bound) {
  return bound != nullptr && (bound == objects.cameras[0].Get() || bound == objects.cameras[1].Get());
}

// NVIDIA's UAV overlap (nvapi's NvAPI_D3D11_BeginUAVOverlapEx without a wait for idle, NvAPI_D3D11_EndUAVOverlap),
// loaded at the first record draw; null: unavailable.
struct UavOverlap {
  bool loaded = false;
  int(__cdecl* begin)(IUnknown* context, uint32_t wait_flags) = nullptr;
  int(__cdecl* end)(IUnknown* context) = nullptr;
};

// The frame trace's census of the moving draws (PKG-C R13, ours: what T1 / T2 could skip), counted only in a traced frame
// and written by Resolve: each moving draw's reads compared with the previous moving draw's (no read of its own but the
// bind sequence). `calls`: DrawObjectMotion past its lock; `moving`: those that reached the state reads. A run: in-draw
// draws in a row, each finding the last one's bindings kept.
struct MotionCensus {
  uint32_t calls = 0;
  uint32_t moving = 0;
  uint32_t in_draw = 0;
  uint32_t units = 0;
  uint32_t rigid = 0;
  uint32_t deformed = 0;
  uint32_t runs = 0;
  uint32_t longest_run = 0;
  uint32_t run = 0;
  uint32_t same_sequence = 0;
  uint32_t same_vertex_shader = 0;
  uint32_t same_pixel_shader = 0;
  uint32_t same_blend = 0;
  uint32_t same_depth = 0;
  uint32_t same_vs_constants = 0;
  uint32_t same_views = 0;
  uint32_t same_index_buffer = 0;   // of the tabled draws (the only ones that read it), against the last tabled one
  uint32_t same_animation_map = 0;  // of the unit draws (the only ones that read it), against the last unit one
  uint32_t same_targets = 0;
  uint32_t ring_maps = 0;
  uint32_t record_draws = 0;
  uint32_t equal_redraws = 0;  // drawn again after a game draw that tests EQUAL (its redraw's bias cannot pass that test)
  uint32_t refused = 0;        // a row without a motion version whose pixel shader could not be patched; with the word, any not in the draw
  uint32_t no_depth = 0;       // writes no depth and is no pass at EQUAL: the motion behind it stays (final_surface)
  uint32_t kept_wrong = 0;     // slots kept known (kept_views, kept_buffers) that held something else: 0, or the motion is wrong
  // The far soldiers' cards (MotionKind::SPRITE) by the places in their own corners: drawn, of them named by the plugin's table, known
  // (drawn last frame too), and in draws whose corners could not be read.
  uint32_t cards = 0;
  uint32_t cards_named = 0;
  uint32_t cards_known = 0;
  uint32_t cards_unread = 0;
  bool cards_cut = false;    // a camera cut: the draw used none of the movements
  uint32_t cards_asked = 0;  // with the main view's camera, the ones left to the game too
  uint32_t cards_fallen = 0;
  uint32_t cards_fallen_named = 0;
  float cards_farthest = 0.f;  // the longest movement of a known one, metres
  std::string cards_unnamed;   // the first ones' places, their bits
  uint32_t standing_binds = 0;  // how often what stands got its targets (BindStandingTargets): 0 with ray tracing on, places from the depth
  uint32_t face_rows_asked = 0;  // CountFaceRows'
  uint32_t face_rows_gone = 0;   // of them: 0, or drawn normals are missing
  // The previous moving draw's (compared only).
  uint64_t sequence = 0;
  ID3D11VertexShader* vertex_shader = nullptr;
  ID3D11PixelShader* pixel_shader = nullptr;
  ID3D11BlendState* blend = nullptr;
  ID3D11DepthStencilState* depth = nullptr;
  ID3D11Buffer* vs_constants = nullptr;
  std::array<ID3D11ShaderResourceView*, MOTION_VIEWS> views = {};
  ID3D11Buffer* index_buffer = nullptr;
  ID3D11ShaderResourceView* animation_map = nullptr;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  ID3D11DepthStencilView* depth_stencil = nullptr;
};

struct State {
  std::shared_mutex mutex;
  Shaders shaders;              // the addon's (Install), kept while installed
  uint64_t frame = 0;           // the last view's
  DeviceObjects objects;
  InDraw in_draw;  // the in-draw draw in progress
  soldier_motion::Bindings soldier;  // the next soldier's draw takes them
  UavOverlap uav_overlap;
  MotionCensus census;
  ComPtr<ID3D11Texture2D> scene_depth;  // NoteSceneDepth's
};

static State state;
// The host's view (Install, before its draws are registered; Uninstall clears it), read by every moving draw.
static std::atomic<MakeView> make_view = nullptr;
static std::atomic<const LayerPass*> layer_pass = nullptr;  // SetLayerPass; none: no draw is a layer

// In-draw: the vertex shaders' outputs (as Shaders::shaders) and the game's pixel shaders that can follow one (by their
// pipeline handle: the shader). Their own lock, never held across a D3D11 call or a release: the pipeline callbacks
// (OnInitPipeline inside utils::pipeline's map lock, OnDestroyPipeline also inside D3D11 calls and releases made under
// state.mutex, when D3D11 destroys a game shader) take only this one.
struct PixelShaders {
  std::shared_mutex mutex;
  std::vector<DrawSignature> draw_signatures;
  std::unordered_map<uint64_t, GamePixelShader> shaders;
  // With Shaders::soldiers: the game's vertex shaders of the unit rows by their hash, as it made them, and its input layouts of
  // soldiers' meshes, by their handle.
  std::unordered_map<uint32_t, std::vector<uint8_t>> soldier_codes;
  struct SoldierLayout {
    soldier_motion::VertexLayout vertex;
    std::shared_ptr<const soldier_motion::InputLayout> said;  // one of `said_layouts`
  };
  std::unordered_map<uint64_t, SoldierLayout> soldier_layouts;
  std::vector<std::shared_ptr<const soldier_motion::InputLayout>> said_layouts;  // every different one
  // Where a vertex of slot 0 has its place and its POSITION1 (none: UINT_MAX), of the layouts whose POSITION0 is four whole floats there (a
  // card's corner; the trace's count).
  std::unordered_map<uint64_t, std::array<UINT, 2>> card_layouts;
  // Raised by every write, inside the lock: a lookup made under the lock at this value still holds (InDrawLookup).
  std::atomic_uint64_t generation = 0;
};

static PixelShaders pixel_shaders;

// The host draws motion this frame (else the moving draws return at once).
static std::atomic_bool active = false;
// The in-draw motion target's format from the next moving draw on (a change makes the targets again): R32G32_FLOAT (the
// default) or R16G16_FLOAT (anti_aliasing.hpp's Update: MotionFormatsFor).
static std::atomic<DXGI_FORMAT> drawn_motion_format = DXGI_FORMAT_R32G32_FLOAT;
// Who reads the motion's third channel, last frame's view depth less this one's (dxbc.hpp AddMotionTargets): while anyone does, a
// host with the word has targets of four channels (SetDepthChange; a change makes them again).
static std::atomic_uint32_t depth_change_readers = 0;
// The depth target's likewise: R32_FLOAT, or while rays are traced R32G32_FLOAT, the view depth in its second channel (dxbc.hpp FACE_TARGET).
static std::atomic<DXGI_FORMAT> drawn_depth_format = DXGI_FORMAT_R32_FLOAT;
// The in-draw draws of surface_export.hpp's shaders write their surface too (SetSurfaceTargets).
static std::atomic_bool surface_targets = false;
// The host's shaders have past_compute_shader (Install), and the last frame it was told its camera in (note_camera).
static std::atomic_bool by_past = false;
static std::atomic_uint64_t camera_noted_frame = UINT64_MAX;
static std::atomic_bool targets_kept = false;
static std::atomic_bool bindings_kept = false;
// The vertex stage's slots (a bit each: t0, t9-t23; b0, b10-b12) known, while `bindings_kept`, to hold what the last in-draw motion draw saw
// or left there (InDraw's; t0: DeviceObjects::last_animation_map), so that the next one neither gets nor releases them [OURS:
// the same bindings, less CPU; NVIDIA has no form of an add-on's own draw hook]. All are read again in the first moving draw of
// a run (RestoreBindings, before any other draw and at the frame's end, clears `bindings_kept`), of another context, of a
// frame (SetActive) and after ReShade's effects (OnFinishEffects). Within a run a bit goes with whatever can change its slot:
//   the game's own calls, ClearState and a command list run without its state kept: ReShade's push_descriptors after them
//     (OnPushDescriptors), as `targets_kept` goes with its bind_render_targets_and_depth_stencil;
//   a view's resource bound for writing (D3D11 then takes the view off the inputs): both of those events. Here the captures
//     alone write what the vertex stage reads (the anchors): their draw sets its views again, and a view set is known only once
//     a Get saw it in its slot (D3D11 refuses one still bound for writing);
//   the add-on's own natively set buffers and views (no event): only in a draw that is not a moving one, after OnAnyDraw (the
//     command-wide callbacks run first), or at a present: view_share's b12, particle_layer's b0, rt_core's t0 and b0.
// Not told by anything (as for `targets_kept`): another DLL's binds on the context under ReShade's, SwapDeviceContextState.
// What a known slot holds is referenced, so no other object can come to its address. The shaders, the blend, depth and index
// bindings are read each draw: utils::pipeline and the captures after the draw bind shaders without an event.
static std::atomic_uint32_t kept_views = 0;
static std::atomic_uint32_t kept_buffers = 0;

// The soldiers' vertex buffers' views (vertex_fetch.hpp) are bound as DeviceObjects::Soldiers::fetch says, likewise.
static std::atomic_bool kept_fetch_views = false;
// Fast Soldier Vertices (SetFetchVertices).
static std::atomic_bool fetch_vertices = false;

inline void ForgetKeptSlots() {
  kept_fetch_views.store(false, std::memory_order_relaxed);
  kept_views.store(0, std::memory_order_relaxed);
  kept_buffers.store(0, std::memory_order_relaxed);
}

// Unit records streamed out this frame and not yet recorded (FlushUnitRecords returns at once without).
static std::atomic_bool unit_records_pending = false;
// The slots beside the game's targets that a draw writes for the add-on.
constexpr std::array<uint32_t, 3> DRAWN_SLOTS = {dxbc::FACE_TARGET, dxbc::MOTION_TARGET, dxbc::MOTION_DEPTH_TARGET};
// Their views (MakeMotionTargets), then those of the soldiers' passes' second pair (0 for the normal's): the game binding them back
// (a set it read while they were kept) drops them.
static std::array<std::atomic_uint64_t, 2 * DRAWN_SLOTS.size()> drawn_target_views = {};

inline bool DrawnTargetView(uint64_t view, uint32_t slot) {
  const size_t kind = slot - DRAWN_SLOTS[0];
  return view != 0
         && (view == drawn_target_views[kind].load(std::memory_order_relaxed)
             || view == drawn_target_views[kind + DRAWN_SLOTS.size()].load(std::memory_order_relaxed));
}

// The frame whose rows DeviceObjects::face_rows holds.
static std::atomic_uint64_t face_rows_frame = UINT64_MAX;

static std::atomic_uint64_t surface_target_view = 0;  // the first of DeviceObjects::surface's

// While rays are traced (the depth target has its view depth) what stands writes targets 5 to 7 too: the draws of surface_targets.hpp's shaders
// into the scene's depth (compared only; State::scene_depth holds it). They are bound at the first such draw after the game bound its
// targets, or after Target took them off.
static std::atomic<const ID3D11Resource*> scene_depth = nullptr;
static std::atomic_bool standing_due = false;
static std::atomic_bool standing_bound = false;

// The depth texture a trace request's motion was last written from (anti_aliasing.hpp WriteMotion; compared only), until a draw writes it or the
// objects' motion over it, a copy goes into it or another list runs: that motion still stands. Null: write again. Its clears and copies of a
// part of it are not seen (none between a frame's requests in 58 traced frames). A request in a draw's callback comes after OnAnyDraw's look at
// that draw: the ambient occlusion's, the sun's, the torches' and the reflections' draws write neither; torch_di_host.hpp OnSunEnd ends it itself.
static std::atomic<const ID3D11Resource*> undrawn_depth = nullptr;
static std::atomic_bool draws_watched = false;  // OnAnyDraw is registered: without it nothing takes undrawn_depth back

inline bool StandingDraws() {
  return active.load(std::memory_order_relaxed) && by_past.load(std::memory_order_relaxed) && drawn_depth_format.load(std::memory_order_relaxed) == DXGI_FORMAT_R32G32_FLOAT;
}

inline bool IsSceneDepth(ID3D11DepthStencilView* view) {
  const auto* known = scene_depth.load(std::memory_order_relaxed);
  if (view == nullptr || known == nullptr) return false;
  ComPtr<ID3D11Resource> resource;
  view->GetResource(resource.GetAddressOf());
  return resource.Get() == known;
}

// Whether the soldiers' triangles are numbered by provoking_index.hpp on this card (written at attach and detach alone: no lock).
inline bool WantsProvoking(const dlaa_bridge::Gpu& gpu) {
  const auto& soldiers = state.shaders.soldiers;
  if (!soldiers || provoking_index::sources.make == nullptr) return false;
  return soldiers->provoking == soldier_motion::ProvokingIndex::EVERY_CARD
         || (soldiers->provoking == soldier_motion::ProvokingIndex::LISTED_CARDS && provoking_index::Listed(gpu));
}

// The device's shaders and constants; false: not available.
inline bool PrepareDevice(ID3D11Device* device) {
  auto& objects = state.objects;
  if (objects.device.Get() == device) return objects.made;
  objects = {};
  objects.device = device;
  const auto pixel = [&](std::span<const uint8_t> code, ComPtr<ID3D11PixelShader>* shader) {
    return code.empty() || SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader->GetAddressOf()));
  };
  const auto compute = [&](std::span<const uint8_t> code, ComPtr<ID3D11ComputeShader>* shader) {
    return code.empty() || SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->GetAddressOf()));
  };
  const D3D11_BUFFER_DESC motion_desc = {.ByteWidth = sizeof(MotionConstants), .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC rigid_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC& body_desc = rigid_desc;
  const D3D11_BUFFER_DESC past_desc = {.ByteWidth = sizeof(PastConstants), .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  // A motion shader, its record or capture shader (rigid: with its stream output) and its in-draw version.
  const auto motion = [&](const MotionShader& shader) {
    auto& record_shader = objects.record_shaders.emplace_back();
    auto& record_output = objects.record_outputs.emplace_back();
    auto& draw_shader = objects.draw_shaders.emplace_back();
    constexpr UINT STRIDE = RIGID_RECORD_BYTES;
    constexpr UINT UNIT_STRIDE = UNIT_RECORD_BYTES;
    auto& motion_shader = objects.motion_shaders.emplace_back();
    return compute(shader.places_shader, &objects.sea.places_shaders.emplace_back())
           && (shader.motion_shader.empty()
            || SUCCEEDED(device->CreateVertexShader(shader.motion_shader.data(), shader.motion_shader.size(), nullptr,
                                                    motion_shader.GetAddressOf())))
           && (shader.record_shader.empty()
               || SUCCEEDED(device->CreateVertexShader(shader.record_shader.data(), shader.record_shader.size(), nullptr,
                                                       record_shader.GetAddressOf())))
           && (shader.draw_shader.empty()
               || SUCCEEDED(device->CreateVertexShader(shader.draw_shader.data(), shader.draw_shader.size(), nullptr,
                                                       draw_shader.GetAddressOf())))
           && (shader.kind != MotionKind::RIGID
               || SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(
                   shader.record_shader.data(), shader.record_shader.size(), RIGID_RECORD_OUTPUT.data(),
                   static_cast<UINT>(RIGID_RECORD_OUTPUT.size()), &STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                   record_output.GetAddressOf())))
           && (shader.kind != MotionKind::UNIT || shader.record_shader.empty()
               || SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(
                   shader.record_shader.data(), shader.record_shader.size(), UNIT_RECORD_OUTPUT.data(),
                   static_cast<UINT>(UNIT_RECORD_OUTPUT.size()), &UNIT_STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                   record_output.GetAddressOf())));
  };
  // Deformed meshes' capture: no depth, every point drawn.
  const D3D11_DEPTH_STENCIL_DESC capture_depth_desc = {.DepthEnable = FALSE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO,
                                                       .DepthFunc = D3D11_COMPARISON_ALWAYS};
  const D3D11_RASTERIZER_DESC capture_rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE};
  const auto& shaders = state.shaders;
  objects.made = std::ranges::all_of(shaders.shaders, motion)
                 && pixel(shaders.wind_pixel_shader, &objects.wind_pixel_shader)
                 && pixel(shaders.unit_pixel_shader, &objects.unit_pixel_shader)
                 && (shaders.unit_records_compute_shader.empty()
                     || (SUCCEEDED(device->CreateComputeShader(shaders.unit_records_compute_shader.data(),
                                                               shaders.unit_records_compute_shader.size(), nullptr,
                                                               objects.unit_records_compute.GetAddressOf()))
                         && SUCCEEDED(device->CreateBuffer(&rigid_desc, nullptr, objects.unit_record_constants.GetAddressOf()))))
                 && (shaders.capture_pixel_shader.empty()
                     || (pixel(shaders.capture_pixel_shader, &objects.capture_pixel_shader)
                         && SUCCEEDED(device->CreateDepthStencilState(&capture_depth_desc, objects.capture_depth_state.GetAddressOf()))
                         && SUCCEEDED(device->CreateRasterizerState(&capture_rasterizer_desc, objects.capture_rasterizer.GetAddressOf()))))
                 && (shaders.rigid_compute_shader.empty()
                     || (SUCCEEDED(device->CreateComputeShader(shaders.rigid_compute_shader.data(), shaders.rigid_compute_shader.size(),
                                                               nullptr, objects.rigid_compute.GetAddressOf()))
                         && SUCCEEDED(device->CreateBuffer(&rigid_desc, nullptr, objects.rigid_constants.GetAddressOf()))))
                 && (shaders.past_compute_shader.empty()
                     || (SUCCEEDED(device->CreateComputeShader(shaders.past_compute_shader.data(), shaders.past_compute_shader.size(),
                                                               nullptr, objects.past.compute.GetAddressOf()))
                         && SUCCEEDED(device->CreateBuffer(&past_desc, nullptr, objects.past.constants.GetAddressOf()))))
                 && compute(shaders.body_answers_shader, &objects.body_answers)
                 && (!objects.body_answers || SUCCEEDED(device->CreateBuffer(&body_desc, nullptr, objects.body_constants.GetAddressOf())))
                 && compute(shaders.sea_pixels_shader, &objects.sea.pixels)
                 && (!objects.sea.pixels || SUCCEEDED(device->CreateBuffer(&motion_desc, nullptr, objects.sea.pixel_constants.GetAddressOf())))
                 && SUCCEEDED(device->CreateBuffer(&motion_desc, nullptr, objects.motion_constants.GetAddressOf()));
  if (!objects.made) {
    renodx::utils::log::w("[Total War] Object motion: could not create its shaders.");
    objects = {};
    objects.device = device;
    return false;
  }
  D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
  if (SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options)))
      && options.ConstantBufferOffsetting && options.MapNoOverwriteOnDynamicConstantBuffer) {
    if (const HRESULT result = MakeMotionRing(device, &objects.motion_rings.emplace_back()); FAILED(result)) {
      SayFallback(Fallback::RING, "its constants' ring could not be made, the moving draws' constants in one buffer", result);
      objects.motion_rings.clear();
    }
  }
  if (shaders.soldiers) {
    objects.soldiers.shaders = std::make_unique<soldier_motion::NumberShaders>();
    objects.soldiers.vertex_shaders.resize(shaders.shaders.size());
    soldier_motion::PrepareNumberShaders(device, shaders.soldiers->ask, objects.soldiers.shaders.get());
    dlaa_bridge::ReadGpuVendor(device);
    // This device's own card: the process' first device, whose vendor ReadGpuVendor keeps, may stand on another.
    const dlaa_bridge::Gpu gpu = dlaa_bridge::ReadGpu(device);
    const std::string card = std::format("card 0x{:04X} 0x{:04X}", gpu.vendor, gpu.device);
    objects.soldiers.provoking = WantsProvoking(gpu);
    if (objects.soldiers.provoking && !soldier_motion::internal::raw_vertices.load(std::memory_order_relaxed)) {
      renodx::utils::log::i("[Total War] Soldier numbers: this driver gives no views of buffers written on, so the card's own on ", card, ".");
      objects.soldiers.provoking = false;
    }
    objects.soldiers.primitive_id = !objects.soldiers.provoking
                                    && (shaders.soldiers->primitive_id == soldier_motion::PrimitiveId::EVERY_CARD
                                        || (shaders.soldiers->primitive_id == soldier_motion::PrimitiveId::OTHER_CARDS && !dlaa_bridge::OnNvidia()));
    objects.soldiers.shaders->ordered = objects.soldiers.provoking;
    if (objects.soldiers.provoking) {
      provoking_index::Begin(device, gpu);
    } else {
      provoking_index::End();
      if (objects.soldiers.primitive_id) {
        renodx::utils::log::i("[Total War] Soldier numbers: the card's own (SV_PrimitiveID), ", card, ".");
      }
    }
    if (const auto& passes = shaders.soldiers->passes; !passes.pixels.empty()) {
      if (const HRESULT result = soldier_motion::MakePasses(device, passes, &objects.soldiers.passes.emplace()); FAILED(result)) {
        SayFallback(Fallback::SOLDIER_PASSES, "the soldiers' passes could not be made, their motion as before", result);
        objects.soldiers.passes.reset();
        objects.soldiers.shaders.reset();
      }
    }
  }
  return true;
}

// The device's objects for the immediate context `native` (theirs while they were prepared for it); false: not available. The caller
// holds the lock.
inline bool PrepareContext(ID3D11DeviceContext* native) {
  auto& objects = state.objects;
  if (objects.context != native) {
    ComPtr<ID3D11Device> context_device;
    native->GetDevice(context_device.GetAddressOf());
    const bool new_device = (objects.device.Get() != context_device.Get());
    PrepareDevice(context_device.Get());
    objects.context = native;
    ComPtr<ID3D11DeviceContext1> context1;  // none: no rings
    native->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()));
    objects.context1 = context1.Get();
    if (objects.context1 == nullptr) {
      objects.motion_rings.clear();
    }
    // Said once a device, after the context's check (a context without ID3D11DeviceContext1 drops the rings).
    if (new_device && objects.made) {
      if (objects.motion_rings.empty()) {
        renodx::utils::log::i("[Total War] Object motion: the moving draws' constants in one buffer (no D3D11.1 constant offsets).");
      } else {
        renodx::utils::log::i("[Total War] Object motion: the moving draws' constants in a pool of rings (D3D11.1 offsets; up to ",
                              MOTION_RINGS, " of ", MOTION_RING_SLOTS * MOTION_RING_SLOT_BYTES / 1024,
                              " KB, a new one only while the GPU still reads the others).");
      }
    }
  }
  return objects.made;
}

// A target of `size`'s size and its views; the first failure.
inline HRESULT MakeTarget(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& size, DXGI_FORMAT format, ComPtr<ID3D11Texture2D>* texture,
                          ComPtr<ID3D11RenderTargetView>* rtv, ComPtr<ID3D11ShaderResourceView>* srv, ComPtr<ID3D11UnorderedAccessView>* uav = nullptr) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = size.Width,
      .Height = size.Height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | (uav != nullptr ? UINT{D3D11_BIND_UNORDERED_ACCESS} : 0u),
  };
  if (const HRESULT result = device->CreateTexture2D(&desc, nullptr, texture->GetAddressOf()); FAILED(result)) return result;
  if (const HRESULT result = device->CreateRenderTargetView(texture->Get(), nullptr, rtv->GetAddressOf()); FAILED(result)) return result;
  if (const HRESULT result = device->CreateShaderResourceView(texture->Get(), nullptr, srv->GetAddressOf()); FAILED(result)) return result;
  return (uav != nullptr ? device->CreateUnorderedAccessView(texture->Get(), nullptr, uav->GetAddressOf()) : S_OK);
}

// The motion's targets at the main depth's `size` and of today's formats (made in `frame` where they are not there yet): the in-draw ones
// where the addon has in-draw shaders, the redraw's own without the word. False: no room. The caller holds the lock.
inline bool MakeMotionTargets(const D3D11_TEXTURE2D_DESC& size, uint64_t frame) {
  auto& objects = state.objects;
  auto& soldiers = objects.soldiers;
  const bool has_word = static_cast<bool>(objects.past.compute);
  HRESULT failure = S_OK;
  const auto make_target = [&](DXGI_FORMAT format, ComPtr<ID3D11Texture2D>* texture, ComPtr<ID3D11RenderTargetView>* rtv, ComPtr<ID3D11ShaderResourceView>* srv,
                               ComPtr<ID3D11UnorderedAccessView>* uav = nullptr) {
    failure = MakeTarget(objects.device.Get(), size, format, texture, rtv, srv, uav);
    return SUCCEEDED(failure);
  };
  // Whole numbers of records and triangles, and the sea's resting places, need 32 bits.
  DXGI_FORMAT drawn_format = ((soldiers.shaders || objects.sea.pixels) ? DXGI_FORMAT_R32G32_FLOAT : drawn_motion_format.load(std::memory_order_relaxed));
  if (has_word && !objects.depth_change_refused && depth_change_readers.load(std::memory_order_relaxed) != 0) {
    drawn_format = (drawn_format == DXGI_FORMAT_R32G32_FLOAT ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT);
  }
  const DXGI_FORMAT depth_format = drawn_depth_format.load(std::memory_order_relaxed);
  if (objects.motion_size[0] == size.Width && objects.motion_size[1] == size.Height
      && (!objects.drawn_motion || (objects.drawn_motion_format == drawn_format && objects.drawn_depth_format == depth_format))) {
    return true;
  }
  const bool has_in_draw = std::ranges::any_of(objects.draw_shaders, [](const auto& draw_shader) { return draw_shader != nullptr; });
  objects.motion.Reset();
  objects.motion_rtv.Reset();
  objects.motion_srv.Reset();
  objects.drawn_motion.Reset();
  objects.drawn_motion_rtv.Reset();
  objects.drawn_motion_srv.Reset();
  objects.drawn_depth.Reset();
  objects.drawn_depth_rtv.Reset();
  objects.drawn_depth_srv.Reset();
  objects.drawn_face.Reset();
  objects.drawn_face_rtv.Reset();
  objects.drawn_face_srv.Reset();
  objects.drawn_motion_uav.Reset();
  objects.drawn_depth_uav.Reset();
  objects.drawn_other = {};
  auto& other = objects.drawn_other;
  const bool passes = soldiers.passes.has_value() || objects.sea.pixels;
  soldiers.targets_missing = false;
  objects.sea.waiting = false;
  // No room for four channels: two, so that what moves keeps its motion for the upscaler and NRD takes the camera's change of depth
  // (the bit is off by the targets' format: anti_aliasing.hpp WriteMotion), as dlaa_bridge.hpp motion_depth_refused.
  const auto without_depth_change = [&] {
    if (drawn_format != DXGI_FORMAT_R32G32B32A32_FLOAT && drawn_format != DXGI_FORMAT_R16G16B16A16_FLOAT) return false;
    SayFallback(Fallback::DEPTH_CHANGE, "no room for motion targets of four channels, two on this device: NRD gets the camera's change of depth", failure);
    objects.depth_change_refused = true;
    objects.motion_size = {};
    return true;
  };
  if ((!has_word && !make_target(DXGI_FORMAT_R32G32_UINT, &objects.motion, &objects.motion_rtv, &objects.motion_srv))
      || (has_in_draw
          && (!make_target(drawn_format, &objects.drawn_motion, &objects.drawn_motion_rtv, &objects.drawn_motion_srv,
                           (passes ? std::addressof(objects.drawn_motion_uav) : nullptr))
              || !make_target(depth_format, &objects.drawn_depth, &objects.drawn_depth_rtv, &objects.drawn_depth_srv,
                              (passes ? std::addressof(objects.drawn_depth_uav) : nullptr))))) {
    if (without_depth_change()) return MakeMotionTargets(size, frame);
    SayFallback(Fallback::TARGETS, "its targets could not be made, no motion for what moves on its own", failure);
    objects.motion.Reset();
    objects.motion_rtv.Reset();
    objects.motion_srv.Reset();
    objects.motion_size = {};
    return false;
  }
  if (has_in_draw && passes
      && (!make_target(drawn_format, &other.motion, &other.motion_rtv, &other.motion_srv, &other.motion_uav)
          || !make_target(depth_format, &other.depth, &other.depth_rtv, &other.depth_srv, &other.depth_uav))) {
    if (without_depth_change()) return MakeMotionTargets(size, frame);
    SayFallback(Fallback::SOLDIER_TARGETS, "no room for the second pair of targets, the soldiers' motion as before and the sea's not known at this size", failure);
    other = {};
    soldiers.targets_missing = true;
  }
  if (has_in_draw && depth_format == DXGI_FORMAT_R32G32_FLOAT && !make_target(DXGI_FORMAT_R32_UINT, &objects.drawn_face, &objects.drawn_face_rtv, &objects.drawn_face_srv)) {
    SayFallback(Fallback::FACE_TARGET, "no room for the target of the drawn normals, the rays' normals from the neighbouring pixels as before", failure);
    objects.drawn_face.Reset();
    objects.drawn_face_rtv.Reset();
    objects.drawn_face_srv.Reset();
  }
  objects.motion_size = {size.Width, size.Height};
  objects.drawn_motion_format = drawn_format;
  objects.drawn_depth_format = depth_format;
  objects.motion_frame = UINT64_MAX;
  objects.targets_made_frame = frame;
  objects.motion_cleared = false;
  const std::array<ID3D11RenderTargetView*, 2 * DRAWN_SLOTS.size()> views = {objects.drawn_face_rtv.Get(), objects.drawn_motion_rtv.Get(), objects.drawn_depth_rtv.Get(),
                                                                             nullptr, other.motion_rtv.Get(), other.depth_rtv.Get()};
  for (size_t view = 0; view < views.size(); ++view) {
    drawn_target_views[view].store(reinterpret_cast<uint64_t>(views[view]), std::memory_order_relaxed);
  }
  return true;
}

// The motion's targets are written in `frame`. The caller holds the lock.
inline void BeginMotionFrame(ID3D11DeviceContext* native, uint64_t frame) {
  auto& objects = state.objects;
  if (objects.motion_frame == frame) return;
  // Cleared at the present (ClearMotionTargets); here only the targets made since, and a host's that does not call it.
  if (!objects.motion_cleared) {
    ClearMotion(native, &objects);
  }
  objects.motion_cleared = false;
  objects.motion_frame = frame;
}

// The rows of dxbc.hpp FACE_ROWS_SLOT, in the order of the shader's registers: a pixel's place from the eye is
// dot(row.xyz, float3(SV_Position.xy, 1)) x its view depth, a row each for x, y and z [NV: RTXDI FullSample GBufferHelpers.hlsli:101-113
// viewDepthToWorldPos, the pixel's way through the inverse of the matrix the frame was drawn with].
using FaceRows = std::array<std::array<float, 4>, 3>;

// Those of `frame`, by the camera constants of a draw of its main view into the bound viewport (all 0: not known, so no normal); none: the
// buffer has them already. Without the lock: the host takes its own, under which it asks for Target.
inline std::optional<FaceRows> DrawnFaceRows(ID3D11DeviceContext* native, ID3D11Buffer* camera, uint64_t frame) {
  if (!StandingDraws() || face_rows_frame.load(std::memory_order_relaxed) == frame) return std::nullopt;
  FaceRows face_rows = {};
  D3D11_VIEWPORT viewport = {};
  UINT viewports = 1;
  native->RSGetViewports(&viewports, &viewport);
  // Read without the lock: written at attach and detach alone (Install, Uninstall).
  const auto drawn_rows = state.shaders.drawn_rows;
  if (viewports == 0 || viewport.Width <= 0.f || viewport.Height <= 0.f || camera == nullptr || drawn_rows == nullptr) return face_rows;
  const auto rows = drawn_rows(camera);
  if (!rows) return face_rows;
  // Clip x, y and w alone: (x, y, w) = w x (ndc x, ndc y, 1), and at the eye all three are 0.
  std::array<double, 16> clip = *rows;
  for (size_t column = 0; column < 3; ++column) {
    clip[8 + column] = clip[12 + column];
    clip[12 + column] = 0.;
    clip[(4 * column) + 3] = 0.;
  }
  clip[15] = 1.;
  const auto inverse = frame_history::Inverse(clip);
  if (!inverse) return face_rows;
  for (size_t axis = 0; axis < face_rows.size(); ++axis) {
    const auto* way = &(*inverse)[4 * axis];
    const double right = way[0] * 2. / viewport.Width;
    const double down = way[1] * -2. / viewport.Height;
    face_rows[axis] = {static_cast<float>(right), static_cast<float>(down),
                       static_cast<float>(way[2] - way[0] + way[1] - (right * viewport.TopLeftX) - (down * viewport.TopLeftY)), 0.f};
  }
  return face_rows;
}

// They into their buffer, which is bound with the normal's target. No shader of the games has a buffer at this slot (their 4,247 dumped
// ones), so nothing of theirs is put back. The caller holds the lock.
inline void BindFaceRows(ID3D11DeviceContext* native, const std::optional<FaceRows>& face_rows, uint64_t frame) {
  auto& objects = state.objects;
  if (!objects.face_rows) {
    constexpr D3D11_BUFFER_DESC DESC = {.ByteWidth = sizeof(FaceRows), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    constexpr FaceRows NONE = {};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = &NONE};
    if (FAILED(objects.device->CreateBuffer(&DESC, &initial, objects.face_rows.GetAddressOf()))) return;
  }
  if (face_rows_frame.load(std::memory_order_relaxed) != frame) {
    // Never another frame's: while this one's are not known they are 0, and asked for again.
    const FaceRows rows = face_rows.value_or(FaceRows{});
    native->UpdateSubresource(objects.face_rows.Get(), 0, nullptr, &rows, 0, 0);
    if (rows != FaceRows{}) {
      face_rows_frame.store(frame, std::memory_order_relaxed);
    }
  }
  native->PSSetConstantBuffers(dxbc::FACE_ROWS_SLOT, 1, objects.face_rows.GetAddressOf());
}

// A traced frame's, where the targets of what stands come off: are the rows still at their slot, and this frame's (else 0, as without a
// known camera)? They are bound with the targets alone, a few times a frame, and every draw between counts on the game leaving the slot. Not
// asked once the targets are off (`standing_bound`): Light Bounce has a buffer of its own there while it asks for the rays. Without the lock.
inline void CountFaceRows(ID3D11DeviceContext* native) {
  if (!frame_trace::Tracing() || !standing_bound.load(std::memory_order_relaxed) || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  ComPtr<ID3D11Buffer> bound;
  native->PSGetConstantBuffers(dxbc::FACE_ROWS_SLOT, 1, bound.GetAddressOf());
  const std::unique_lock lock(state.mutex);
  ++state.census.face_rows_asked;
  state.census.face_rows_gone += (bound && bound == state.objects.face_rows
                                          && face_rows_frame.load(std::memory_order_relaxed) == camera_cut::frame_number.load(std::memory_order_relaxed)
                                      ? 0u
                                      : 1u);
}

// Targets 5 to 7 for what stands beside the game's targets, which have the scene's depth. The immediate context's thread.
inline void BindStandingTargets(ID3D11DeviceContext* native) {
  standing_due.store(false, std::memory_order_relaxed);
  if (!StandingDraws()) return;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> output_views = {};
  ComPtr<ID3D11DepthStencilView> depth_view;
  native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(targets.size()), targets.data(), depth_view.GetAddressOf(), 0, static_cast<UINT>(output_views.size()),
                                                    output_views.data());
  const auto held = targets;
  const auto free_slot = [&](size_t slot) {
    const auto view = reinterpret_cast<uint64_t>(targets[slot]);
    return view == 0 || std::ranges::any_of(DRAWN_SLOTS, [view](uint32_t drawn) { return DrawnTargetView(view, drawn); });
  };
  if (std::ranges::none_of(output_views, [](const auto* view) { return view != nullptr; }) && std::ranges::all_of(DRAWN_SLOTS, free_slot)
      && IsSceneDepth(depth_view.Get())) {
    const uint64_t frame = camera_cut::frame_number.load(std::memory_order_relaxed);
    ComPtr<ID3D11Buffer> camera;
    native->VSGetConstantBuffers(0, 1, camera.GetAddressOf());
    const auto face_rows = DrawnFaceRows(native, camera.Get(), frame);
    const std::unique_lock lock(state.mutex);
    D3D11_TEXTURE2D_DESC size = {};
    if (state.scene_depth) {
      state.scene_depth->GetDesc(&size);
    }
    const auto& objects = state.objects;
    if (size.SampleDesc.Count == 1 && PrepareContext(native) && MakeMotionTargets(size, frame) && objects.targets_made_frame != frame && objects.drawn_motion_rtv) {
      BeginMotionFrame(native, frame);
      BindFaceRows(native, face_rows, frame);
      targets[dxbc::FACE_TARGET] = objects.drawn_face_rtv.Get();
      targets[dxbc::MOTION_TARGET] = objects.drawn_motion_rtv.Get();
      targets[dxbc::MOTION_DEPTH_TARGET] = objects.drawn_depth_rtv.Get();
      native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth_view.Get());
      standing_bound.store(true, std::memory_order_relaxed);
      state.census.standing_binds += (frame_trace::Tracing() ? 1u : 0u);
    }
  }
  for (auto* target : held) {
    if (target != nullptr) {
      target->Release();
    }
  }
  for (auto* output_view : output_views) {
    if (output_view != nullptr) {
      output_view->Release();
    }
  }
}

// They leave, before anything reads, swaps or clears them; the next draw of what stands binds them again. Also where another pass put
// back what it had found bound, a pair from before a swap (`standing_due`).
inline void UnbindStandingTargets(ID3D11DeviceContext* native) {
  if (!standing_bound.load(std::memory_order_relaxed) && !standing_due.load(std::memory_order_relaxed)) return;
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets = {};
  ComPtr<ID3D11DepthStencilView> depth_view;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth_view.GetAddressOf());
  bool ours = false;
  for (const uint32_t slot : DRAWN_SLOTS) {
    if (!DrawnTargetView(reinterpret_cast<uint64_t>(targets[slot]), slot)) continue;
    targets[slot]->Release();
    targets[slot] = nullptr;
    ours = true;
  }
  if (ours) {
    native->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth_view.Get());
  }
  for (auto* target : targets) {
    if (target != nullptr) {
      target->Release();
    }
  }
  standing_bound.store(false, std::memory_order_relaxed);
  standing_due.store(StandingDraws(), std::memory_order_relaxed);
}

// The slots `native`'s next moving draw takes as known (kept_views); read without the lock, as written: by its draws alone.
struct KeptSlots {
  uint32_t views = 0;
  uint32_t buffers = 0;
  bool fetch_views = false;  // kept_fetch_views
};

inline KeptSlots KnownSlots(const ID3D11DeviceContext* native) {
  if (!bindings_kept.load(std::memory_order_relaxed) || state.objects.context != native) return {};
  return {.views = kept_views.load(std::memory_order_relaxed), .buffers = kept_buffers.load(std::memory_order_relaxed),
          .fetch_views = kept_fetch_views.load(std::memory_order_relaxed)};
}

// How many slots kept known hold something else than they are known for (0; an on-demand trace's census and the tests ask).
// The caller holds the lock.
inline uint32_t WrongKeptSlots(ID3D11DeviceContext* native) {
  const auto& kept = state.in_draw;
  const auto [known_views, known_buffers, known_fetch_views] = KnownSlots(native);
  if (known_views == 0 && known_buffers == 0 && !known_fetch_views) return 0;
  uint32_t wrong = 0;
  if (known_fetch_views) {
    const auto& fetch_views = state.objects.soldiers.fetch.bound;
    std::array<ID3D11ShaderResourceView*, 3> bound = {};
    native->VSGetShaderResources(vertex_fetch::RAW_VERTICES, static_cast<UINT>(bound.size()), bound.data());
    for (size_t slot = 0; slot < bound.size(); ++slot) {
      wrong += (bound[slot] != fetch_views[slot] ? 1u : 0u);
      if (bound[slot] != nullptr) {
        bound[slot]->Release();
      }
    }
  }
  std::array<ID3D11ShaderResourceView*, DEFORMED_SRV_SLOT + MOTION_VIEWS> views = {};
  native->VSGetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  for (size_t slot = 0; slot < views.size(); ++slot) {
    if ((known_views & (1u << slot)) != 0) {
      const auto* known = (slot < DEFORMED_SRV_SLOT ? state.objects.last_animation_map : kept.our_views[slot - DEFORMED_SRV_SLOT]).Get();
      // An animation page written since: asked for again.
      wrong += (views[slot] != known && (slot >= DEFORMED_SRV_SLOT || known != nullptr) ? 1u : 0u);
    }
    if (views[slot] != nullptr) {
      views[slot]->Release();
    }
  }
  for (const auto& [slot, known, known_first, known_count] :
       {std::tuple{0u, kept.camera.Get(), 0u, 0u}, std::tuple{CAMERA_SLOT, kept.our_vs_camera.Get(), 0u, 0u},
        std::tuple{RECORD_SLOT, kept.our_vs_record.Get(), kept.our_vs_record_first, kept.our_vs_record_count},
        std::tuple{MOTION_SLOT, kept.our_vs_constants.Get(), kept.our_vs_first, kept.our_vs_count}}) {
    if ((known_buffers & (1u << slot)) == 0) continue;
    ComPtr<ID3D11Buffer> bound;
    UINT first = 0;
    UINT count = 0;
    if (known_count != 0) {
      state.objects.context1->VSGetConstantBuffers1(slot, 1, bound.GetAddressOf(), &first, &count);
      wrong += (first != known_first || count != known_count ? 1u : 0u);
    } else {
      native->VSGetConstantBuffers(slot, 1, bound.GetAddressOf());
    }
    wrong += (bound.Get() != known ? 1u : 0u);
  }
  return wrong;
}

// A frame as the helper counts the bodies' (dlaa_bridge.h rt_bodies_frame): never 0, one higher each frame.
inline uint32_t BodyFrame(uint64_t frame) { return static_cast<uint32_t>(frame % UINT32_MAX) + 1u; }

// The index and vertex buffers of the soldiers' draws that wait for their passes, a bit each by its address (OnMeshWritten).
inline std::atomic<uint64_t> waiting_meshes = 0;
inline uint64_t MeshBit(const void* buffer) { return uint64_t{1} << (std::hash<const void*>{}(buffer) % 64); }

// The frame's soldiers for their passes. The caller holds the lock.
inline soldier_motion::FrameDraws SoldierDraws() {
  const auto& soldiers = state.objects.soldiers;
  return {.frame = soldiers.frame, .draws = soldiers.draws, .records = &soldiers.records, .pages = &soldiers.pages,
          .time_step = soldiers.view.times[1] - soldiers.view.times[0], .campaign = soldiers.view.unit[2], .cut = soldiers.camera_cut};
}

// The last frame of the soldiers drawn since the last look-up, if there are any. The compute bindings are put back; the caller
// holds the lock.
inline void LookUpSoldiers(ID3D11DeviceContext* native) {
  auto& soldiers = state.objects.soldiers;
  if (!soldiers.passes || !soldier_motion::Waiting(SoldierDraws(), *soldiers.passes)) return;
  const auto game = soldier_motion::SaveComputeState(native);
  if (const HRESULT result = soldier_motion::LookUp(state.objects.device.Get(), native, SoldierDraws(),
                                                    {.keys = soldiers.keys, .moves = soldiers.moves, .frame = soldiers.key_frame}, &*soldiers.passes);
      FAILED(result)) {
    SayFallback(Fallback::SOLDIER_PASSES, "no memory for the soldiers' passes, no motion of its own for what moves", result);
  }
  soldier_motion::RestoreComputeState(native, game);
}

// The game's index buffer back where a soldier's draw left provoking_index.hpp's bound; the caller holds the lock.
inline void RestoreIndexBuffer(ID3D11DeviceContext* native) {
  const auto& kept = state.in_draw;
  ComPtr<ID3D11Buffer> bound;
  native->IAGetIndexBuffer(bound.GetAddressOf(), nullptr, nullptr);
  if (bound == kept.our_index_buffer) {
    native->IASetIndexBuffer(kept.index_buffer.Get(), kept.index_format, kept.index_offset);
  }
}

// Ours is bound no more: what stood for it is let go with its address (vertex_fetch::GameIndexBuffer).
inline void ForgetIndexBuffer() {
  vertex_fetch::order_indices.store(nullptr, std::memory_order_relaxed);
  state.in_draw.index_buffer.Reset();
  state.in_draw.our_index_buffer.Reset();
}

// The game's geometry shader and constants at RECORD_SLOT back where a soldier's draw left ours bound: before any other draw, a
// moving one too (a wrong geometry shader is not refused by D3D11). The caller holds the lock.
inline void RestoreSoldierBindings(ID3D11DeviceContext* native) {
  auto& kept = state.in_draw;
  if (kept.our_geometry_shader) {
    ComPtr<ID3D11GeometryShader> bound;
    native->GSGetShader(bound.GetAddressOf(), nullptr, nullptr);
    if (bound == kept.our_geometry_shader) {
      native->GSSetShader(kept.geometry_shader.Get(), nullptr, 0);
    }
    kept.geometry_shader.Reset();
    kept.our_geometry_shader.Reset();
  }
  if (kept.our_input_layout) {
    ComPtr<ID3D11InputLayout> bound;
    native->IAGetInputLayout(bound.GetAddressOf());
    if (bound == kept.our_input_layout) {
      native->IASetInputLayout(kept.input_layout.Get());
    }
    kept.input_layout.Reset();
    kept.our_input_layout.Reset();
  }
  if (kept.our_index_buffer) {
    RestoreIndexBuffer(native);
    ForgetIndexBuffer();
  }
  if (kept.our_vs_record) {
    ComPtr<ID3D11Buffer> bound;
    native->VSGetConstantBuffers(RECORD_SLOT, 1, bound.GetAddressOf());
    if (bound == kept.our_vs_record) {
      ID3D11Buffer* game_record = kept.vs_record.Get();
      native->VSSetConstantBuffers(RECORD_SLOT, 1, &game_record);
    }
    kept.vs_record.Reset();
    kept.our_vs_record.Reset();
    kept_buffers.fetch_and(~(1u << RECORD_SLOT), std::memory_order_relaxed);
  }
}

// The game's bindings back where in-draw motion draws left theirs bound (before any other draw, a redraw and the frame's
// end): its targets (unless it bound its own since) and each binding still ours.
inline void RestoreBindings(ID3D11DeviceContext* native) {
  const bool targets = targets_kept.exchange(false, std::memory_order_relaxed);
  if (!bindings_kept.exchange(false, std::memory_order_relaxed) && !targets) return;
  const std::unique_lock lock(state.mutex);
  const auto& kept = state.in_draw;
  if (targets) {
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
    for (size_t slot = 0; slot < game_targets.size(); ++slot) {
      game_targets[slot] = kept.targets[slot].Get();
    }
    if (kept.standing) {
      game_targets[dxbc::FACE_TARGET] = state.objects.drawn_face_rtv.Get();
      game_targets[dxbc::MOTION_TARGET] = state.objects.drawn_motion_rtv.Get();
      game_targets[dxbc::MOTION_DEPTH_TARGET] = state.objects.drawn_depth_rtv.Get();
      standing_due.store(false, std::memory_order_relaxed);
      standing_bound.store(true, std::memory_order_relaxed);
    }
    // Nothing to put back where ours stay and the draw had no surface of its own.
    if (!kept.standing || !std::ranges::equal(kept.surface_slots, std::span(game_targets).subspan(surface_export::FIRST_TARGET, size_t{surface_export::TARGETS}))) {
      native->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), kept.depth_stencil.Get());
    }
  }
  ComPtr<ID3D11VertexShader> vertex_shader;
  native->VSGetShader(vertex_shader.GetAddressOf(), nullptr, nullptr);
  if (vertex_shader && vertex_shader == kept.our_vertex_shader) {
    native->VSSetShader(kept.vertex_shader.Get(), nullptr, 0);
  }
  RestoreSoldierBindings(native);
  ComPtr<ID3D11PixelShader> pixel_shader;
  native->PSGetShader(pixel_shader.GetAddressOf(), nullptr, nullptr);
  if (pixel_shader && pixel_shader == kept.our_pixel_shader) {
    native->PSSetShader(kept.pixel_shader.Get(), nullptr, 0);
  }
  ComPtr<ID3D11BlendState> blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  if (blend && blend == kept.our_blend) {
    native->OMSetBlendState(kept.blend.Get(), blend_factor.data(), sample_mask);
  }
  ComPtr<ID3D11Buffer> constants;
  native->VSGetConstantBuffers(MOTION_SLOT, 1, constants.GetAddressOf());
  if (MotionConstantsOurs(state.objects, constants)) {
    ID3D11Buffer* game_constants = kept.vs_constants.Get();
    native->VSSetConstantBuffers(MOTION_SLOT, 1, &game_constants);
  }
  if (state.objects.past.compute) {
    ComPtr<ID3D11Buffer> camera;
    native->VSGetConstantBuffers(CAMERA_SLOT, 1, camera.GetAddressOf());
    if (CameraOurs(state.objects, camera.Get())) {
      ID3D11Buffer* game_camera = kept.vs_camera.Get();
      native->VSSetConstantBuffers(CAMERA_SLOT, 1, &game_camera);
    }
  }
  std::array<ID3D11ShaderResourceView*, MOTION_VIEWS> views = {};
  native->VSGetShaderResources(DEFORMED_SRV_SLOT, MOTION_VIEWS, views.data());
  bool views_changed = false;
  for (size_t slot = 0; slot < views.size(); ++slot) {
    if (views[slot] != nullptr && views[slot] == kept.our_views[slot].Get()) {
      views[slot]->Release();
      views[slot] = kept.motion_views[slot].Get();
      if (views[slot] != nullptr) {
        views[slot]->AddRef();
      }
      views_changed = true;
    }
  }
  if (views_changed) {
    native->VSSetShaderResources(DEFORMED_SRV_SLOT, MOTION_VIEWS, views.data());
  }
  for (auto* view : views) {
    if (view != nullptr) {
      view->Release();
    }
  }
}

// The game's compute bindings the records' recordings change (the shader, b0, t0, t14-t16 and u0-u5), put back after them.
struct GameComputeBindings {
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> constants;
  std::array<ID3D11ShaderResourceView*, 4> views = {};       // t0, t14-t16 (held)
  std::array<ID3D11UnorderedAccessView*, 6> output_views = {};  // u0-u5 (held)
};

inline GameComputeBindings SaveComputeBindings(ID3D11DeviceContext* native) {
  GameComputeBindings game;
  native->CSGetShader(game.shader.GetAddressOf(), nullptr, nullptr);
  native->CSGetConstantBuffers(0, 1, game.constants.GetAddressOf());
  native->CSGetShaderResources(0, 1, game.views.data());
  native->CSGetShaderResources(PAST_SRV_SLOT, 3, game.views.data() + 1);
  native->CSGetUnorderedAccessViews(0, static_cast<UINT>(game.output_views.size()), game.output_views.data());
  return game;
}

inline void RestoreComputeBindings(ID3D11DeviceContext* native, const GameComputeBindings& game) {
  native->CSSetShader(game.shader.Get(), nullptr, 0);
  ID3D11Buffer* constants = game.constants.Get();
  native->CSSetConstantBuffers(0, 1, &constants);
  native->CSSetShaderResources(0, 1, game.views.data());
  native->CSSetShaderResources(PAST_SRV_SLOT, 3, game.views.data() + 1);
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(game.output_views.size()), game.output_views.data(), nullptr);
  for (auto* view : game.views) {
    if (view != nullptr) {
      view->Release();
    }
  }
  for (auto* output_view : game.output_views) {
    if (output_view != nullptr) {
      output_view->Release();
    }
  }
}

// A typed buffer of `count` elements and its views, made where `*views` has fewer.
inline HRESULT MakeBufferViews(ID3D11Device* device, DXGI_FORMAT format, UINT element_bytes, UINT count, BufferViews* views) {
  if (views->count >= count) return S_OK;
  *views = {};
  const D3D11_BUFFER_DESC desc = {.ByteWidth = count * element_bytes, .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
  srv_desc.Buffer.NumElements = count;
  D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = format, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  uav_desc.Buffer.NumElements = count;
  ComPtr<ID3D11Buffer> buffer;
  if (const HRESULT result = device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()); FAILED(result)) return result;
  if (const HRESULT result = device->CreateShaderResourceView(buffer.Get(), &srv_desc, views->srv.GetAddressOf()); FAILED(result)) {
    return result;
  }
  if (const HRESULT result = device->CreateUnorderedAccessView(buffer.Get(), &uav_desc, views->uav.GetAddressOf()); FAILED(result)) {
    return result;
  }
  views->count = count;
  return S_OK;
}

// The pasts' buffers with room for `capacity` objects in `draw_capacity` draws (last frame's records stay as they are).
inline HRESULT MakePastBuffers(ID3D11Device* device, UINT capacity, UINT draw_capacity) {
  auto& objects = state.objects;
  auto& past = objects.past;
  if (past.capacity < capacity) {
    past.streamed.Reset();
    past.streamed_srv.Reset();
    const D3D11_BUFFER_DESC desc = {.ByteWidth = capacity * RIGID_RECORD_BYTES, .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE};
    D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
    view.Buffer.NumElements = capacity * RIGID_RECORD_BYTES / 16;
    if (const HRESULT result = device->CreateBuffer(&desc, nullptr, past.streamed.GetAddressOf()); FAILED(result)) return result;
    if (const HRESULT result = device->CreateShaderResourceView(past.streamed.Get(), &view, past.streamed_srv.GetAddressOf());
        FAILED(result)) {
      return result;
    }
  }
  for (const auto& [views, count] : std::to_array<std::pair<BufferViews*, UINT>>({
           {&past.cells, capacity * PAST_CELLS_PER_RECORD},
           {&past.next, capacity * PAST_ENTRIES_PER_RECORD},
           {&past.free_cells, capacity * PAST_CELLS_PER_RECORD},
           {&past.free_next, capacity},
           {&past.claims, capacity},
           {&past.picks, capacity * 2},
           {&past.flags, draw_capacity + PAST_COUNTS},
       })) {
    if (const HRESULT result = MakeBufferViews(device, DXGI_FORMAT_R32_UINT, 4, count, views); FAILED(result)) return result;
  }
  auto& side = past.sides[past.index];
  if (const HRESULT result =
          MakeBufferViews(device, DXGI_FORMAT_R32G32B32A32_UINT, 16, capacity * PAST_RECORD_TEXELS, &side.kept);
      FAILED(result)) {
    return result;
  }
  if (past.draw_capacity < draw_capacity) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = (draw_capacity + PAST_COUNTS) * 4, .Usage = D3D11_USAGE_STAGING,
                                    .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    for (auto& readback : objects.rigid_readbacks) {
      readback = {};
      if (const HRESULT result = device->CreateBuffer(&desc, nullptr, readback.flags.GetAddressOf()); FAILED(result)) return result;
    }
  }
  past.capacity = capacity;
  past.draw_capacity = draw_capacity;
  return S_OK;
}

// One pass of motion_past.cs over `count` objects or records, its shader, constant buffer and views bound.
inline void DispatchPast(ID3D11DeviceContext* native, PastPhase phase, UINT count) {
  const auto& past = state.objects.past;
  const PastConstants constants = {
      .count = count,
      .phase = static_cast<uint32_t>(phase),
      .has_past = (past.previous ? 1u : 0u),
      .campaign = frame_history::PlacementWord(frame_history::campaign_metre),
      .last_cell = past.cells.count - 1,
      .time_step = past.time_step,
      .counts_at = past.draw_capacity,
  };
  native->UpdateSubresource(past.constants.Get(), 0, nullptr, &constants, 0, 0);
  native->Dispatch((count + 63) / 64, 1, 1);
}

// The frame's first rigid draw by place: room as last frame asked for, and last frame's records listed by place at this
// frame's time. False: no room could be made (no motion for them this frame).
inline bool BeginPasts(ID3D11DeviceContext* native, ID3D11Device* device, const View& view) {
  auto& past = state.objects.past;
  if (past.frame == view.frame) return past.capacity != 0;
  past.frame = view.frame;
  past.index ^= 1;
  // A time that stands or steps back: 0, the places compared as they are and the records' state kept.
  past.time_step = std::max(view.constants.times[1] - view.constants.times[0], 0.f);
  past.count = 0;
  past.draws.clear();
  const auto room = [](UINT now, UINT least, UINT asked) {
    UINT made = std::max(now, least);
    while (made < asked && made < PAST_RECORDS) {
      made *= 2;
    }
    return made;
  };
  const UINT capacity = room(past.capacity, RIGID_RECORDS, std::exchange(past.asked, 0));
  const UINT draw_capacity = room(past.draw_capacity, RIGID_DRAWS, std::exchange(past.draws_asked, 0));
  if (const HRESULT result = MakePastBuffers(device, capacity, draw_capacity); FAILED(result)) {
    SayFallback(Fallback::TABLES, "its placement tables could not be made, no motion for rigid objects", result);
    const PastObjects none = {.compute = past.compute, .constants = past.constants, .frame = view.frame};
    past = none;
    // The flags on their way back keep their counts where the tables said: let go with them.
    state.objects.rigid_readbacks = {};
    return false;
  }
  const auto& last = past.sides[past.index ^ 1];
  past.previous = last.frame + 1 == view.frame && last.records != 0;
  if (!past.previous) return true;
  const GameComputeBindings game = SaveComputeBindings(native);
  constexpr std::array<UINT, 4> EMPTY = {};
  native->ClearUnorderedAccessViewUint(past.cells.uav.Get(), EMPTY.data());
  const std::array<ID3D11ShaderResourceView*, 3> views = {nullptr, nullptr, last.kept.srv.Get()};
  const std::array<ID3D11UnorderedAccessView*, 2> lists = {past.cells.uav.Get(), past.next.uav.Get()};
  ID3D11Buffer* constants = past.constants.Get();
  native->CSSetShader(past.compute.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, 1, &constants);
  native->CSSetShaderResources(PAST_SRV_SLOT, static_cast<UINT>(views.size()), views.data());
  native->CSSetUnorderedAccessViews(4, static_cast<UINT>(lists.size()), lists.data(), nullptr);
  DispatchPast(native, PastPhase::LISTS, last.records);
  RestoreComputeBindings(native, game);
  return true;
}

// The past that each of the frame's objects had, claimed (PastPhase::CLAIM alone), every view of motion_past.cs left bound: FinishPasts goes on
// from it after the frame's draws, WriteBodies asks it before. The caller holds the lock and keeps the game's compute bindings.
inline void ClaimPasts(ID3D11DeviceContext* native) {
  auto& past = state.objects.past;
  auto& side = past.sides[past.index];
  const auto& last = past.sides[past.index ^ 1];
  constexpr std::array<UINT, 4> EMPTY = {};
  constexpr std::array<UINT, 4> UNCLAIMED = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
  native->ClearUnorderedAccessViewUint(past.claims.uav.Get(), UNCLAIMED.data());
  native->ClearUnorderedAccessViewUint(past.flags.uav.Get(), EMPTY.data());
  constexpr std::array<ID3D11ShaderResourceView*, 3> NO_VIEWS = {};
  const std::array<ID3D11ShaderResourceView*, 3> views = {past.cells.srv.Get(), past.next.srv.Get(), last.kept.srv.Get()};
  const std::array<ID3D11UnorderedAccessView*, 6> outputs = {past.claims.uav.Get(), past.picks.uav.Get(), side.kept.uav.Get(),
                                                             past.flags.uav.Get(), past.free_cells.uav.Get(), past.free_next.uav.Get()};
  ID3D11ShaderResourceView* streamed = past.streamed_srv.Get();
  ID3D11Buffer* constants = past.constants.Get();
  native->CSSetShader(past.compute.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, 1, &constants);
  native->CSSetShaderResources(PAST_SRV_SLOT, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
  native->CSSetShaderResources(0, 1, &streamed);
  native->CSSetShaderResources(PAST_SRV_SLOT, static_cast<UINT>(views.size()), views.data());
  DispatchPast(native, PastPhase::CLAIM, past.count);
}

// After the frame's draws: its objects' pasts settled (a record goes to one object), those without one looked for further
// out, and their records written for the next frame. The caller holds the lock and keeps the game's compute bindings.
inline void FinishPasts(ID3D11DeviceContext* native) {
  auto& past = state.objects.past;
  auto& side = past.sides[past.index];
  const auto& last = past.sides[past.index ^ 1];
  constexpr std::array<UINT, 4> EMPTY = {};
  native->ClearUnorderedAccessViewUint(past.free_cells.uav.Get(), EMPTY.data());
  ClaimPasts(native);
  DispatchPast(native, PastPhase::SETTLE, past.count);
  if (past.previous) {
    DispatchPast(native, PastPhase::FREE, last.records);
  }
  DispatchPast(native, PastPhase::FIT, past.count);
  if (past.previous) {
    DispatchPast(native, PastPhase::WIN, past.count);
  }
  constexpr std::array<ID3D11UnorderedAccessView*, 6> NO_OUTPUTS = {};
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(NO_OUTPUTS.size()), NO_OUTPUTS.data(), nullptr);
  side.records = past.count;
  side.frame = past.frame;
}

// A moving draw of the main view (the host's view). `draw_again` (before the draw: true when it then writes the motion
// itself, its bindings set and left bound, RestoreBindings putting the game's back before the next other draw; false:
// nothing done yet, `*draw_again` set when it has to be called again after the draw): the draw's in-draw vertex shader
// and its pixel shader patched, targets 6 and 7 for the motion. Null (after the draw): the same draw again with its
// motion vertex shader into the motion target, against the game's depth (not written), every other binding the game's.
// Units, rigid objects and deformed meshes with
// last frame's placement table; units record theirs for the next frame (streamed out, recorded at the frame's end where
// the addon has Shaders::unit_records_compute_shader; else from every pixel of the redraw). Rigid objects: their
// instances recorded through stream output while sampled or moving, drawn again only while moving (by place, with
// Shaders::past_compute_shader: every draw, every frame). Deformed meshes:
// captured first (their vertices' world positions and anchor), then drawn with last frame's. The ocean: its
// displacement textures copied (last frame's for its motion shader).
template <typename Context>
bool DrawObjectMotion(Context& command, bool* draw_again) {
  const bool in_draw = (draw_again != nullptr);
  const auto& shader = command.template GetCallbackData<MotionShader>();
  auto* native = NativeContext(command.cmd_list);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return false;
  const auto [known_views, known_buffers, known_fetch_views] = KnownSlots(native);
  ComPtr<ID3D11Buffer> bound_camera;
  if ((known_buffers & 1u) == 0) {
    native->VSGetConstantBuffers(0, 1, bound_camera.GetAddressOf());
  }
  ID3D11Buffer* const camera = ((known_buffers & 1u) != 0 ? state.in_draw.camera.Get() : bound_camera.Get());
  const MakeView host_view = make_view.load(std::memory_order_relaxed);
  View view;
  if (camera == nullptr || host_view == nullptr || !host_view(camera, &view)) return false;
  // The frame's first moving draw of the main view tells the host its camera (a cut is known from here on), outside the
  // lock: the host takes its own, under which it asks for Target.
  if (by_past.load(std::memory_order_relaxed) && camera_noted_frame.load(std::memory_order_relaxed) != view.frame) {
    // The main view's draw: its depth has View's size (and is its texture where the host knows it).
    D3D11_TEXTURE2D_DESC depth_desc = {};
    ComPtr<ID3D11Resource> depth;
    ComPtr<ID3D11DepthStencilView> depth_view;
    native->OMGetRenderTargets(0, nullptr, depth_view.GetAddressOf());
    if (depth_view) {
      depth_view->GetResource(depth.GetAddressOf());
      if (ComPtr<ID3D11Texture2D> texture; SUCCEEDED(depth.As(&texture))) {
        texture->GetDesc(&depth_desc);
      }
    }
    if (depth_desc.Width == view.width && depth_desc.Height == view.height && (view.depth == nullptr || view.depth == depth.Get())) {
      // Read without the lock: written at attach and detach alone (Install, Uninstall).
      if (const auto note_camera = state.shaders.note_camera; note_camera != nullptr) {
        note_camera(camera);
        if (!host_view(camera, &view)) return false;
      }
      camera_noted_frame.store(view.frame, std::memory_order_relaxed);
    }
  }
  // The main view's camera is known (above): another view's draw notes none.
  const auto face_rows = (camera_noted_frame.load(std::memory_order_relaxed) == view.frame ? DrawnFaceRows(native, camera, view.frame) : std::nullopt);
  const bool traced = frame_trace::Tracing();
  const std::unique_lock lock(state.mutex);
  auto& objects = state.objects;
  auto& census = state.census;
  if (traced) {
    ++census.calls;
    census.kept_wrong += WrongKeptSlots(native);
  }
  if (&shader < state.shaders.shaders.data() || &shader >= state.shaders.shaders.data() + state.shaders.shaders.size()) return false;
  const size_t index = static_cast<size_t>(&shader - state.shaders.shaders.data());
  state.frame = view.frame;
  const uint64_t frame = view.frame;
  constexpr bool INDEXED = std::is_same_v<typename Context::ArgumentType, renodx::utils::command_action::DrawIndexedArguments>;
  constexpr uint32_t CARD_INDICES = 6;
  const auto& arguments = command.arguments;
  objects.drawn_body = {};
  if constexpr (INDEXED) {
    census.cards_asked += (traced && shader.kind == MotionKind::SPRITE ? arguments.index_count / CARD_INDICES : 0u);
  }
  UINT vertex_count = 0;
  UINT first_vertex = 0;
  if constexpr (INDEXED) {
    vertex_count = arguments.index_count;
  } else {
    vertex_count = arguments.vertex_count;
    first_vertex = arguments.first_vertex;
  }
  if (!PrepareContext(native)) return false;
  ID3D11Device* const device = objects.device.Get();
  const bool has_word = static_cast<bool>(objects.past.compute);
  // A moving draw the in-draw path cannot take: drawn again after the game's draw, but with the word not at all: the in-draw
  // targets are its only ones, and a redraw (its pixel shader never discards) would take what lies behind a cut-out or
  // transparent draw [OURS: NVIDIA writes the motion in the geometry pass itself (RTXDI RasterizedGBuffer.hlsl:125) and has
  // no pass it cannot patch]; nor is a replay asked of command_action for it (ruling V36). Of the 46 shipped Attila pixel
  // shaders the in-draw path refuses (ruling V35's census), 40 are the grass and leaf OIT passes: no depth written, so the
  // opaque background's motion stands where they show [NV: DLSS-RR guide 3.4.1 p14, depth and motion consistent on the
  // opaque background]. The other 6 write SV_Depth and read no vertex output (0x16AF9BF7, 0x1CE6FB06, 0x4346006F,
  // 0x43C5AE07, 0x4617BD0E, 0xD35E2888: full-screen depth passes, not expected with a motion vertex shader); drawn with one
  // they would take the camera's motion [OURS: NVIDIA gives every visible object its own (DLSS PG p68 d); a traced frame
  // marks each refused draw's shaders and its depth state's write: the batch line S06:V32].
  const auto not_in_draw = [&] {
    *draw_again = !has_word;
    if (has_word && traced) {
      ++census.refused;
      ComPtr<ID3D11DepthStencilState> bound_depth_state;
      UINT bound_stencil_reference = 0;
      native->OMGetDepthStencilState(bound_depth_state.GetAddressOf(), &bound_stencil_reference);
      // None bound: D3D11's default state, which writes depth.
      D3D11_DEPTH_STENCIL_DESC bound_depth = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
      if (bound_depth_state) {
        bound_depth_state->GetDesc(&bound_depth);
      }
      const uint32_t pixel_hash = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader);
      frame_trace::Mark(std::format("object motion: refused with the word, vs 0x{:08X} ps 0x{:08X}, depth state writes: {}", shader.hash, pixel_hash,
                                    ((bound_depth.DepthEnable && bound_depth.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO) ? "yes" : "no")));
    }
    return false;
  };
  // A layer: the game's draw as it is, its own behind it.
  const LayerPass* const pass = ((has_word && shader.kind == MotionKind::WIND && objects.draw_shaders[index]) ? layer_pass.load(std::memory_order_relaxed) : nullptr);
  const std::optional<uint32_t> layer = (pass != nullptr ? pass->kind(command.cmd_list) : std::nullopt);
  if (in_draw && layer) {
    *draw_again = true;
    return false;
  }
  if (in_draw && !objects.draw_shaders[index]) return not_in_draw();
  // A card's soldier is known by his number alone: until the plugin hands its table over (ROW_SOLDIER_ID) the draw stays the game's.
  if (shader.kind == MotionKind::SPRITE && (!objects.soldiers.passes || objects.soldiers.key_frame == 0)) return false;
  const bool tabled = (shader.kind == MotionKind::UNIT || shader.kind == MotionKind::RIGID || shader.kind == MotionKind::DEFORMED);
  // With the word the redraw is never asked for (not_in_draw), nor drawn, but for a layer's.
  if (!in_draw && has_word && !layer) {
    return false;
  }
  const bool by_place = has_word && shader.kind == MotionKind::RIGID;
  // A soldier's draw with its numbers: the versions of its vertex shader are begun at its first draw.
  auto& soldiers = objects.soldiers;
  bool numbered = in_draw && shader.kind == MotionKind::UNIT && soldiers.shaders && !soldiers.targets_missing && objects.record_outputs[index];
  if (numbered) {
    auto& vertex_shader = soldiers.vertex_shaders[index];
    if (!vertex_shader) {
      std::vector<uint8_t> code;
      {
        const std::shared_lock pixel_lock(pixel_shaders.mutex);
        if (const auto game = pixel_shaders.soldier_codes.find(shader.hash); game != pixel_shaders.soldier_codes.end()) {
          code = game->second;
        }
      }
      if (!code.empty()) {
        dxbc::SignatureElement unused;
        vertex_shader = DeviceObjects::Soldiers::VertexShader{
            .index = soldier_motion::AddNumberShader(code, soldiers.shaders.get()),
            .four_bones = dxbc::FindSignatureElement(code, dxbc::Read(code), "ISGN", [](const dxbc::SignatureElement& element, uint32_t) {
              return element.name == "POSITION" && element.index == 6;  // the two bones' shaders end at 5
            }, &unused)};
      }
    }
    numbered = vertex_shader && soldiers.shaders->untrimmed[vertex_shader->index]->state.load(std::memory_order_relaxed) == soldier_motion::NumberShaders::State::READY;
  }
  // Units, rigid objects and deformed meshes: the mesh.
  uint32_t mesh_key = 0;
  ComPtr<ID3D11Buffer> index_buffer;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  UINT index_offset = 0;
  bool our_indices_bound = false;  // the last soldier's draw's (provoking_index.hpp)
  if (tabled) {
    native->IAGetIndexBuffer(index_buffer.GetAddressOf(), &index_format, &index_offset);
    if (const auto game = vertex_fetch::GameIndexBuffer({.buffer = index_buffer.Get(), .format = index_format, .offset = index_offset}); game.buffer != index_buffer.Get()) {
      index_buffer = game.buffer;
      index_format = game.format;
      index_offset = game.offset;
      our_indices_bound = true;
    }
    mesh_key = MeshKey(index_buffer.Get(), index_offset, arguments);
  }
  // Rigid objects: recorded while sampled (first seen, every RIGID_SAMPLE_PERIOD frames) or moving, drawn again while
  // moving.
  bool record = by_place;
  bool redraw = true;
  if (shader.kind == MotionKind::RIGID && !by_place) {
    if (!objects.rigid_compute) return false;
    if (objects.rigid_meshes.size() >= RIGID_MESHES) {
      objects.rigid_meshes.clear();
    }
    const auto& mesh = objects.rigid_meshes.try_emplace(mesh_key, RigidMesh{.sample_until = frame + 2}).first->second;
    redraw = frame < mesh.moving_until;
    record = redraw || frame < mesh.sample_until || (frame + mesh_key) % RIGID_SAMPLE_PERIOD < 2;
    if (!record) return false;
  }
  // Deformed meshes: one instance (its vertices by vertex).
  if (shader.kind == MotionKind::DEFORMED && (arguments.instance_count != 1 || !objects.capture_pixel_shader)) return false;
  // In-draw: only draws with motion (rigid objects: moving; the rest recorded after the draw).
  if (in_draw && !redraw) {
    *draw_again = true;
    return false;
  }

  // The game's output: its targets, depth and unordered access views (transparency passes write some), all put back
  // together (a target set alone drops the views); a draw with views gets no in-draw motion (targets 6 and 7 would
  // take their slots).
  std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
  ComPtr<ID3D11DepthStencilView> bound_depth_stencil;
  std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> game_output_views = {};
  // Kept from the last in-draw motion draw (bound with targets 6 and 7, held there; the game set none since, nor views).
  const bool kept_targets = targets_kept.load(std::memory_order_relaxed);
  if (kept_targets) {
    for (size_t slot = 0; slot < game_targets.size(); ++slot) {
      game_targets[slot] = state.in_draw.targets[slot].Get();
    }
  } else {
    native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(game_targets.size()), game_targets.data(),
                                                      bound_depth_stencil.GetAddressOf(), 0, static_cast<UINT>(game_output_views.size()),
                                                      game_output_views.data());
  }
  // Ours beside them (BindStandingTargets) are none of the game's; `standing_there`: this frame's pair, bound now.
  const bool standing_there = !kept_targets && objects.drawn_motion_rtv && game_targets[dxbc::FACE_TARGET] == objects.drawn_face_rtv.Get()
                              && game_targets[dxbc::MOTION_TARGET] == objects.drawn_motion_rtv.Get()
                              && game_targets[dxbc::MOTION_DEPTH_TARGET] == objects.drawn_depth_rtv.Get();
  bool standing_taken = false;
  for (const uint32_t slot : DRAWN_SLOTS) {
    if (kept_targets || !DrawnTargetView(reinterpret_cast<uint64_t>(game_targets[slot]), slot)) continue;
    game_targets[slot]->Release();
    game_targets[slot] = nullptr;
    standing_taken = true;
  }
  ID3D11DepthStencilView* const depth_stencil = (kept_targets ? state.in_draw.depth_stencil : bound_depth_stencil).Get();
  const auto release_targets = [&] {
    if (kept_targets) return;
    for (auto* target : game_targets) {
      if (target != nullptr) {
        target->Release();
      }
    }
    for (auto* output_view : game_output_views) {
      if (output_view != nullptr) {
        output_view->Release();
      }
    }
  };
  const auto first_output_view = static_cast<UINT>(
      std::ranges::find_if(game_output_views, [](auto* output_view) { return output_view != nullptr; }) - game_output_views.begin());
  const auto restore_output = [&] {
    if (standing_taken) {
      standing_bound.store(false, std::memory_order_relaxed);
      standing_due.store(true, std::memory_order_relaxed);
    }
    if (first_output_view == game_output_views.size()) {
      native->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), depth_stencil);
      return;
    }
    constexpr std::array<UINT, D3D11_PS_CS_UAV_REGISTER_COUNT> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX,
                                                                              UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
    native->OMSetRenderTargetsAndUnorderedAccessViews(
        first_output_view, game_targets.data(), depth_stencil, first_output_view,
        static_cast<UINT>(game_output_views.size()) - first_output_view, game_output_views.data() + first_output_view,
        KEEP_COUNTS.data());
  };
  if (in_draw && first_output_view != game_output_views.size()) {
    static bool logged = false;
    if (!logged) {
      renodx::utils::log::i("[Total War] Object motion: a moving draw with unordered access views (its motion drawn again; with the word none of its own).");
      logged = true;
    }
    release_targets();
    return not_in_draw();
  }
  ComPtr<ID3D11DepthStencilState> game_depth_state;
  UINT stencil_reference = 0;
  native->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &stencil_reference);
  if (game_depth_state != objects.last_depth_state) {
    objects.last_depth_desc = {};
    if (game_depth_state) {
      game_depth_state->GetDesc(&objects.last_depth_desc);
    }
    objects.last_depth_state = game_depth_state;
  }
  const D3D11_DEPTH_STENCIL_DESC& depth_desc = objects.last_depth_desc;
  // The main view's depth (the kept targets': checked at their first draw).
  D3D11_TEXTURE2D_DESC texture_desc = state.in_draw.depth_desc;
  if (!kept_targets) {
    if (depth_stencil != objects.last_depth_view.Get()) {
      ComPtr<ID3D11Resource> depth_resource;
      if (depth_stencil != nullptr) {
        depth_stencil->GetResource(depth_resource.GetAddressOf());
      }
      ComPtr<ID3D11Texture2D> depth_texture;
      objects.last_depth_texture = nullptr;
      objects.last_depth_texture_desc = {};
      if (depth_resource && SUCCEEDED(depth_resource.As(&depth_texture))) {
        depth_texture->GetDesc(&objects.last_depth_texture_desc);
        objects.last_depth_texture = depth_resource.Get();
      }
      objects.last_depth_view = depth_stencil;
    }
    if (objects.last_depth_texture == nullptr || (view.depth != nullptr && objects.last_depth_texture != view.depth)) {
      release_targets();
      return false;
    }
    texture_desc = objects.last_depth_texture_desc;
  }
  if (!game_depth_state || !depth_desc.DepthEnable) {
    release_targets();
    return false;
  }
  // A second pass over soldiers needs the first one's depth to the bit, and turned corners may move the last one: which shaders draw so shows in a log alone.
  const auto note_second_pass = [&](bool with_numbers) {
    if (!soldiers.provoking || !in_draw || shader.kind != MotionKind::UNIT || depth_desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO
        || (depth_desc.DepthFunc != D3D11_COMPARISON_LESS_EQUAL && depth_desc.DepthFunc != D3D11_COMPARISON_EQUAL)) return;
    const uint32_t pixel_hash = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader);
    if (soldiers.second_passes.emplace(shader.hash, pixel_hash, with_numbers).second) {
      renodx::utils::log::i("[Total War] Soldier numbers: a second pass on soldiers, ",
                            std::format("vs 0x{:08X} ps 0x{:08X}, {}.", shader.hash, pixel_hash, (with_numbers ? "numbered" : "not numbered")));
    }
  };
  // A draw that writes no depth is not what its pixels end with: its motion would only wipe that of the surface behind it, which stays [NV: godot_nvidia
  // render_forward_clustered.cpp:2701-2702; Donut ForwardShadingPass.cpp:304-328: a blended material writes neither depth nor motion]. At EQUAL it is the
  // surface of the pass before it.
  const bool final_surface = depth_desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO || depth_desc.DepthFunc == D3D11_COMPARISON_EQUAL;
  if (!in_draw && !final_surface && !layer) {
    census.no_depth += (traced ? 1u : 0u);
    redraw = false;
    // A rigid mesh is recorded all the same: solid in the next frame, it finds its last place [NV: Donut SceneGraph.cpp:984 keeps every node's].
    if (shader.kind != MotionKind::RIGID || !record) {
      release_targets();
      return false;
    }
  }
  ID3D11PixelShader* pixel_shader = (shader.kind == MotionKind::UNIT ? objects.unit_pixel_shader : objects.wind_pixel_shader).Get();
  if (pixel_shader == nullptr || texture_desc.Width != view.width || texture_desc.Height != view.height
      || texture_desc.SampleDesc.Count != 1) {
    release_targets();
    return false;
  }
  // In-draw: the game's pixel shader patched for the vertex shader's MOTION register (made at its first such draw), the
  // draw's targets 6 and 7 free.
  ComPtr<ID3D11PixelShader> bound_pixel_shader;
  native->PSGetShader(bound_pixel_shader.GetAddressOf(), nullptr, nullptr);
  ID3D11PixelShader* const game_pixel_shader = GameBinding(bound_pixel_shader.Get(), state.in_draw.our_pixel_shader, state.in_draw.pixel_shader);
  ComPtr<ID3D11PixelShader> patched_pixel_shader;  // one not of the last draw's look-up (which holds its own)
  ID3D11PixelShader* drawn_pixel_shader = nullptr;
  bool surface = false;  // drawn_pixel_shader writes its surface too
  dxbc::PartMasks read_parts = {};  // with a soldier's numbers: what the game's pixel shader reads
  bool by_primitive_id = false;     // drawn_pixel_shader is a PRIMITIVE_COPY
  dxbc::NumberSource number_source = dxbc::NumberSource::REGISTER;
  // The version `copy` of the game's pixel shader, made at its first draw and kept with its others (no shader: refused).
  // Attila's write their view depth too, whether the target has room for it now or not.
  const auto patch_pixel_shader = [&](uint32_t copy, uint32_t motion_register, std::span<const uint8_t> game_code) {
    const bool view_depth = by_past.load(std::memory_order_relaxed);
    const uint32_t hash = [&] {
      const std::shared_lock pixel_lock(pixel_shaders.mutex);
      const auto game = pixel_shaders.shaders.find(reinterpret_cast<uint64_t>(game_pixel_shader));
      return game != pixel_shaders.shaders.end() ? game->second.hash : 0u;
    }();
    const bool plant = drawn_surface::Plant(hash);
    const uint32_t face_mark = drawn_surface::FaceMark(hash);
    GamePixelShader::Patched patched = {.copy = copy};
    std::vector<uint8_t> code;
    if ((copy & PRIMITIVE_COPY) != 0) {
      patched.number_source = dxbc::NumberSource::PRIMITIVE_ID;
      code = dxbc::AddDrawNumbersToPixel(game_code, patched.number_source, view_depth, plant, face_mark);
    }
    if (code.empty()) {
      patched.number_source = dxbc::NumberSource::REGISTER;
      code = (numbered ? dxbc::AddDrawNumbersToPixel(game_code, patched.number_source, view_depth, plant, face_mark)
                       : dxbc::AddMotionTargets(game_code, motion_register, view_depth, plant, face_mark));
    }
    if (!code.empty() && FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, patched.shader.GetAddressOf()))) {
      renodx::utils::log::w("[Total War] Object motion: a patched pixel shader was refused (its draws drawn again; with the word none of their own).");
      patched.shader.Reset();
    }
    const std::unique_lock pixel_lock(pixel_shaders.mutex);
    if (const auto game = pixel_shaders.shaders.find(reinterpret_cast<uint64_t>(game_pixel_shader)); game != pixel_shaders.shaders.end()) {
      game->second.patched.push_back(patched);
      if (numbered) {
        // The surface reads SV_Position whole, else only what the game's code reads.
        const auto& reads_most = (game->second.surface_code.empty() ? game->second.code : game->second.surface_code);
        read_parts = dxbc::ReadParts(reads_most).value_or(soldier_motion::EVERY_PART);
        game->second.read_parts = read_parts;
      }
      pixel_shaders.generation.fetch_add(1, std::memory_order_release);
    }
    return patched;
  };
  if (in_draw) {
    const uint64_t game_key = reinterpret_cast<uint64_t>(game_pixel_shader);
    bool follows = false;
    bool patched_known = false;
    uint32_t motion_register = 0;
    uint32_t copy = 0;  // the patched version's register, with SURFACE_COPY where it writes its surface
    std::vector<uint8_t> game_code;  // without a patched copy for this register yet
    // The last draw's look-up while pixel_shaders is unchanged since (the game's pixel shader bound for this draw cannot
    // be destroyed meanwhile: another at its address raised the generation), else made under its lock.
    auto& lookup = objects.in_draw_lookup;
    if (lookup.game_key == game_key && lookup.index == index && lookup.numbers == numbered
        && lookup.generation == pixel_shaders.generation.load(std::memory_order_acquire)) {
      follows = lookup.follows;
      surface = lookup.surface;
      read_parts = lookup.read_parts;
      by_primitive_id = lookup.by_primitive_id;
      number_source = lookup.number_source;
      patched_known = true;
      drawn_pixel_shader = lookup.patched.Get();
    } else {
      uint64_t generation = 0;
      {
        const std::shared_lock pixel_lock(pixel_shaders.mutex);
        generation = pixel_shaders.generation.load(std::memory_order_relaxed);
        if (const auto game = pixel_shaders.shaders.find(game_key); game != pixel_shaders.shaders.end()) {
          follows = true;
          motion_register = pixel_shaders.draw_signatures[index].motion_register;
          surface = surface_targets.load(std::memory_order_relaxed) && !game->second.surface_code.empty();
          const auto& own_numbers = game->second.by_primitive_id;
          by_primitive_id = numbered && (soldiers.primitive_id || std::ranges::find(own_numbers, index) != own_numbers.end());
          copy = (numbered ? NUMBER_COPY : motion_register) | (by_primitive_id ? PRIMITIVE_COPY : 0u) | (surface ? SURFACE_COPY : 0u);
          read_parts = game->second.read_parts;
          const auto& patched = game->second.patched;
          const auto known = std::ranges::find(patched, copy, &GamePixelShader::Patched::copy);
          patched_known = known != patched.end();
          if (patched_known) {
            patched_pixel_shader = known->shader;
            number_source = known->number_source;
          } else {
            game_code = (surface ? game->second.surface_code : game->second.code);
          }
        }
      }
      // Kept only when complete (a patched version still to make: its first draw writes it, the next keeps it), set after
      // the lock (it releases the last one's).
      if (!follows || patched_known) {
        lookup = {.game_key = game_key, .index = index, .numbers = numbered, .generation = generation, .follows = follows, .surface = surface,
                  .read_parts = read_parts, .by_primitive_id = by_primitive_id, .number_source = number_source, .patched = patched_pixel_shader};
      }
      drawn_pixel_shader = patched_pixel_shader.Get();
    }
    if (!follows || game_targets[dxbc::MOTION_TARGET] != nullptr || game_targets[dxbc::MOTION_DEPTH_TARGET] != nullptr) {
      note_second_pass(false);
      release_targets();
      return not_in_draw();
    }
    if (!patched_known) {
      const auto patched = patch_pixel_shader(copy, motion_register, game_code);
      patched_pixel_shader = patched.shader;
      number_source = patched.number_source;
      drawn_pixel_shader = patched_pixel_shader.Get();
    }
    if (drawn_pixel_shader == nullptr) {
      note_second_pass(false);
      release_targets();
      return not_in_draw();
    }
  }
  if (drawn_pixel_shader == nullptr && !layer && !objects.motion_shaders[index]) {
    static bool said = false;
    if (!said) {
      renodx::utils::log::i("[Total War] Object motion: a moving draw whose pixel shader cannot be patched has no motion of its own.");
      said = true;
    }
    census.refused += (traced ? 1u : 0u);
    release_targets();
    return false;
  }
  // What this draw does besides the game's: the motion in the draw itself or drawn again after it; the units' records
  // streamed out (Attila) or written from every pixel of the redraw; the deformed meshes' captures. The pixel stage's
  // motion constants serve the redraw and the captures, which alone change the rasterizer and depth states.
  const bool drawn = drawn_pixel_shader != nullptr;
  const bool captures = shader.kind == MotionKind::DEFORMED;
  const bool unit_stream = shader.kind == MotionKind::UNIT && !numbered && objects.unit_records_compute && objects.record_outputs[index];
  const bool unit_table = shader.kind == MotionKind::UNIT && !numbered && !unit_stream;
  const bool pixel_constants = (!drawn && !layer) || captures;
  // The last failed creation's result below, for its fallback's line (SayFallback).
  HRESULT failure = S_OK;
  const auto succeeded = [&failure](HRESULT result) {
    if (FAILED(result)) failure = result;
    return SUCCEEDED(result);
  };
  if (!layer && !MakeMotionTargets(texture_desc, frame)) {
    release_targets();
    return false;
  }
  if (in_draw && (!objects.drawn_motion_rtv || (numbered && soldiers.targets_missing))) {
    note_second_pass(false);
    release_targets();
    return not_in_draw();
  }
  if (!layer) {
    BeginMotionFrame(native, frame);
  }
  // The placement tables (made at the first such draw; rigid objects: and their records and flags; deformed meshes: and
  // their positions and anchors), this frame's cleared at the frame's first.
  uint32_t draw_word = 0;  // units: the animation texture's key; rigid objects, deformed meshes: the draw's slot
  std::array<uint32_t, 4> draw_range = {};
  ComPtr<ID3D11ShaderResourceView> bound_animation_map;
  ID3D11ShaderResourceView* animation_map = nullptr;
  if (tabled && !by_place && !numbered) {
    // The units' part (their bone pool and records, 148 MiB) only for a unit's draw that reads it: in Attila the soldiers have their
    // numbers, and a naval battle's sails need the rest alone.
    const bool placements_missing = !objects.placement_key_uavs[0];
    const bool units_missing = shader.kind == MotionKind::UNIT && objects.unit_pixel_shader && !objects.bone_key_uavs[0];
    if (placements_missing || units_missing) {
      const auto make = [&](DXGI_FORMAT format, UINT elements, UINT element_bytes, ComPtr<ID3D11ShaderResourceView>* srv,
                            ComPtr<ID3D11UnorderedAccessView>* uav) {
        const D3D11_BUFFER_DESC desc = {.ByteWidth = elements * element_bytes, .Usage = D3D11_USAGE_DEFAULT,
                                        .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
        D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
        srv_desc.Buffer.NumElements = elements;
        D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = format, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
        uav_desc.Buffer.NumElements = elements;
        ComPtr<ID3D11Buffer> buffer;
        return succeeded(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf()))
               && (srv == nullptr
                   || succeeded(device->CreateShaderResourceView(buffer.Get(), &srv_desc, srv->GetAddressOf())))
               && succeeded(device->CreateUnorderedAccessView(buffer.Get(), &uav_desc, uav->GetAddressOf()));
      };
      // The bone pool in full floats (half ones moved a still horse's armour by ~1 mm: DLSS shifted it every frame).
      bool made = true;
      for (size_t table = 0; table < 2 && made; ++table) {
        if (placements_missing) {
          made = make(DXGI_FORMAT_R32_UINT, PLACEMENT_CELLS * PLACEMENT_SLOTS, 4, &objects.placement_key_srvs[table],
                      &objects.placement_key_uavs[table])
                 && make(DXGI_FORMAT_R32G32B32A32_UINT, PLACEMENT_CELLS * PLACEMENT_SLOTS * 4, 16, &objects.placement_srvs[table],
                         &objects.placement_uavs[table])
                 && (!objects.capture_pixel_shader
                     || make(DXGI_FORMAT_R32G32B32A32_FLOAT, DEFORMED_POSITIONS, 16, &objects.deformed_position_srvs[table],
                             &objects.deformed_position_uavs[table]));
        }
        if (made && units_missing) {
          made = make(DXGI_FORMAT_R32G32B32A32_FLOAT, BONE_SOLDIERS * BONE_TEXELS, 16, &objects.bone_srvs[table], &objects.bone_uavs[table])
                 && make(DXGI_FORMAT_R32_UINT, BONE_SLOTS + 1, 4, &objects.bone_key_srvs[table], &objects.bone_key_uavs[table])
                 && make(DXGI_FORMAT_R32_UINT, BONE_SLOTS, 4, &objects.bone_entry_srvs[table], &objects.bone_entry_uavs[table]);
        }
      }
      if (made && placements_missing && objects.capture_pixel_shader) {
        made = make(DXGI_FORMAT_R32G32B32A32_FLOAT, DEFORMED_DRAWS, 16, &objects.anchor_srv, &objects.anchor_uav);
      }
      if (made && units_missing && objects.unit_records_compute) {
        const D3D11_BUFFER_DESC records_desc = {.ByteWidth = UNIT_RECORDS * UNIT_RECORD_BYTES, .Usage = D3D11_USAGE_DEFAULT,
                                                .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE};
        D3D11_SHADER_RESOURCE_VIEW_DESC records_view = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                                        .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
        records_view.Buffer.NumElements = UNIT_RECORDS * UNIT_RECORD_BYTES / 16;
        made = succeeded(device->CreateBuffer(&records_desc, nullptr, objects.unit_records.GetAddressOf()))
               && succeeded(device->CreateShaderResourceView(objects.unit_records.Get(), &records_view,
                                                             objects.unit_records_srv.GetAddressOf()));
      }
      if (made && placements_missing && objects.rigid_compute && !has_word) {
        const D3D11_BUFFER_DESC records_desc = {.ByteWidth = RIGID_RECORDS * RIGID_RECORD_BYTES, .Usage = D3D11_USAGE_DEFAULT,
                                                .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE};
        D3D11_SHADER_RESOURCE_VIEW_DESC records_view = {.Format = DXGI_FORMAT_R32G32B32A32_UINT,
                                                        .ViewDimension = D3D11_SRV_DIMENSION_BUFFER};
        records_view.Buffer.NumElements = RIGID_RECORDS * RIGID_RECORD_BYTES / 16;
        const D3D11_BUFFER_DESC readback_desc = {.ByteWidth = RIGID_DRAWS * 4, .Usage = D3D11_USAGE_STAGING,
                                                 .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
        made = succeeded(device->CreateBuffer(&records_desc, nullptr, objects.rigid_records.GetAddressOf()))
               && succeeded(device->CreateShaderResourceView(objects.rigid_records.Get(), &records_view,
                                                             objects.rigid_records_srv.GetAddressOf()))
               && make(DXGI_FORMAT_R32_UINT, RIGID_DRAWS, 4, nullptr, &objects.rigid_flags_uav)
               && std::ranges::all_of(objects.rigid_readbacks, [&](RigidReadback& readback) {
                    return succeeded(device->CreateBuffer(&readback_desc, nullptr, readback.flags.GetAddressOf()));
                  });
      }
      if (!made) {
        SayFallback(Fallback::TABLES, "its placement tables could not be made, no motion for units and objects", failure);
        objects.placement_key_srvs = {};
        objects.placement_key_uavs = {};
        objects.placement_srvs = {};
        objects.placement_uavs = {};
        objects.bone_srvs = {};
        objects.bone_uavs = {};
        objects.bone_key_srvs = {};
        objects.bone_key_uavs = {};
        objects.bone_entry_srvs = {};
        objects.bone_entry_uavs = {};
        objects.deformed_position_srvs = {};
        objects.deformed_position_uavs = {};
        objects.anchor_srv.Reset();
        objects.anchor_uav.Reset();
        objects.unit_records.Reset();
        objects.unit_records_srv.Reset();
        objects.rigid_records.Reset();
        objects.rigid_records_srv.Reset();
        objects.rigid_flags_uav.Reset();
        objects.rigid_readbacks = {};
        objects.placement_frame = UINT64_MAX;  // this frame's draws have nothing left to be recorded into
        release_targets();
        return false;
      }
      if (placements_missing) {
        objects.placement_frame = UINT64_MAX;
      } else {
        // Made within a running frame, whose tables are cleared already: both start empty, last frame's too.
        constexpr std::array<UINT, 4> EMPTY = {};
        for (size_t table = 0; table < 2; ++table) {
          native->ClearUnorderedAccessViewUint(objects.bone_key_uavs[table].Get(), EMPTY.data());
          native->ClearUnorderedAccessViewUint(objects.bone_entry_uavs[table].Get(), EMPTY.data());
        }
      }
    }
    if (objects.placement_frame != frame) {
      objects.previous_placements = (objects.placement_frame + 1 == frame);
      objects.placement_index ^= 1;
      constexpr std::array<UINT, 4> EMPTY = {};
      native->ClearUnorderedAccessViewUint(objects.placement_key_uavs[objects.placement_index].Get(), EMPTY.data());
      if (objects.bone_key_uavs[0]) {
        native->ClearUnorderedAccessViewUint(objects.bone_key_uavs[objects.placement_index].Get(), EMPTY.data());
        native->ClearUnorderedAccessViewUint(objects.bone_entry_uavs[objects.placement_index].Get(), EMPTY.data());
      }
      objects.rigid_record_count = 0;
      objects.rigid_draws.clear();
      objects.deformed_position_count = 0;
      objects.deformed_draw_count = 0;
      objects.unit_record_count = 0;
      objects.unit_record_draws.clear();
      objects.unit_record_draws_recorded = 0;
      unit_records_pending.store(false, std::memory_order_relaxed);
      objects.animation_textures.clear();
      objects.last_animation_map.Reset();
      objects.last_animation_texture = nullptr;
      objects.placement_frame = frame;
    }
  }
  if (shader.kind == MotionKind::UNIT) {
    // The draw's animation texture (its bones), and its key for the pool: this frame's, new since the game last wrote it (0: a
    // draw with numbers, which needs none, asked last).
    if ((known_views & 1u) != 0 && objects.last_animation_map) {
      animation_map = objects.last_animation_map.Get();
    } else {
      native->VSGetShaderResources(0, 1, bound_animation_map.GetAddressOf());
      animation_map = bound_animation_map.Get();
    }
    const bool same_map = animation_map != nullptr && animation_map == objects.last_animation_map.Get();
    if (same_map && (numbered || objects.last_animation_key != 0)) {
      draw_word = (numbered ? 0u : objects.last_animation_key);
    } else if (animation_map != nullptr) {
      ComPtr<ID3D11Resource> animation_texture;
      animation_map->GetResource(animation_texture.GetAddressOf());
      if (!numbered) {
        auto known = std::ranges::find(objects.animation_textures, animation_texture.Get());
        if (known == objects.animation_textures.end()) {
          known = objects.animation_textures.insert(objects.animation_textures.end(), animation_texture.Get());
        }
        draw_word = static_cast<uint32_t>(known - objects.animation_textures.begin()) + 1;
      }
      objects.last_animation_map = animation_map;
      objects.last_animation_texture = animation_texture.Get();
      objects.last_animation_key = draw_word;
      objects.soldiers.last_page = soldier_motion::NO_SLOT;
    }
  }
  // Rigid objects by place: room for the draw's objects, else no motion this frame (the next one has it), above the most
  // there can be a motion that is not known.
  bool tracked = true;
  if (by_place) {
    auto& past = objects.past;
    if (!BeginPasts(native, device, view)) {
      release_targets();
      return false;
    }
    past.asked += arguments.instance_count;
    ++past.draws_asked;
    tracked = past.count + uint64_t{arguments.instance_count} <= past.capacity && past.draws.size() < past.draw_capacity;
    if (tracked) {
      draw_word = static_cast<uint32_t>(past.draws.size());
      draw_range = {past.cells.count - 1, 0, 0, 0};
    } else if (past.capacity < PAST_RECORDS && past.draw_capacity < PAST_RECORDS) {
      past.no_room += arguments.instance_count;
      release_targets();
      return false;
    } else {
      past.not_tracked += arguments.instance_count;
    }
    record = tracked;
  }
  // Rigid objects: a slot for the draw's flags and room for its records, else not recorded this frame.
  if (record && !by_place) {
    record = objects.rigid_draws.size() < RIGID_DRAWS
             && objects.rigid_record_count + uint64_t{arguments.instance_count} <= RIGID_RECORDS;
    if (record) {
      draw_word = static_cast<uint32_t>(objects.rigid_draws.size());
    }
    if (!record && !redraw) {
      release_targets();
      return false;
    }
  }
  // Deformed meshes: room for a position per index (or vertex) and a slot for the anchor, else no motion this frame.
  if (shader.kind == MotionKind::DEFORMED) {
    if (objects.deformed_draw_count >= DEFORMED_DRAWS
        || objects.deformed_position_count + uint64_t{vertex_count} > DEFORMED_POSITIONS) {
      release_targets();
      return false;
    }
    draw_word = objects.deformed_draw_count++;
    draw_range = {objects.deformed_position_count, vertex_count, first_vertex, 0};
    objects.deformed_position_count += vertex_count;
  }
  if (shader.kind == MotionKind::SPRITE) {
    // motion_draw_imposter.hlsli's motion_draw: the plugin's table, if this frame has one.
    const soldier_motion::KeyTable table = {.keys = soldiers.keys, .moves = soldiers.moves, .frame = soldiers.key_frame};
    if (const HRESULT result = soldier_motion::UploadKeys(device, native, table, &*soldiers.passes); FAILED(result)) {
      SayFallback(Fallback::SOLDIER_PASSES, "no memory for the soldiers' table, no motion of its own for the far ones", result);
    } else {
      draw_range = {static_cast<uint32_t>(table.keys.size()), table.frame, static_cast<uint32_t>(table.moves.size()), 0};
    }
    if constexpr (INDEXED) {
      if (traced) {
        // How many of the draw's cards the table names, looked up as the shader does and in the buffers it reads: whether the place in a card's
        // corners is the game's record's to the bit shows here alone. The GPU is waited for, in a traced frame only.
        const uint32_t cards = arguments.index_count / CARD_INDICES;
        ComPtr<ID3D11Buffer> corner_indices;
        DXGI_FORMAT corner_index_format = DXGI_FORMAT_UNKNOWN;
        UINT corner_index_offset = 0;
        native->IAGetIndexBuffer(corner_indices.GetAddressOf(), &corner_index_format, &corner_index_offset);
        if (const auto game = vertex_fetch::GameIndexBuffer({.buffer = corner_indices.Get(), .format = corner_index_format, .offset = corner_index_offset});
            game.buffer != corner_indices.Get()) {
          corner_indices = game.buffer;
          corner_index_format = game.format;
          corner_index_offset = game.offset;
        }
        ComPtr<ID3D11Buffer> corners;
        UINT corner_stride = 0;
        UINT corner_offset = 0;
        native->IAGetVertexBuffers(0, 1, corners.GetAddressOf(), &corner_stride, &corner_offset);
        ComPtr<ID3D11InputLayout> layout;
        native->IAGetInputLayout(layout.GetAddressOf());
        const auto read = [&](ID3D11Buffer* buffer, uint64_t first_byte, uint64_t bytes) {
          std::vector<uint8_t> data;
          D3D11_BUFFER_DESC desc = {};
          buffer->GetDesc(&desc);
          if (bytes == 0 || first_byte + bytes > desc.ByteWidth) return data;
          desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
          ComPtr<ID3D11Buffer> staging;
          if (FAILED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) return data;
          const D3D11_BOX box = {.left = static_cast<UINT>(first_byte), .top = 0, .front = 0, .right = static_cast<UINT>(first_byte + bytes), .bottom = 1, .back = 1};
          native->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, buffer, 0, &box);
          D3D11_MAPPED_SUBRESOURCE mapped = {};
          if (FAILED(native->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return data;
          const auto* const first = static_cast<const uint8_t*>(mapped.pData);
          data.assign(first, first + bytes);
          native->Unmap(staging.Get(), 0);
          return data;
        };
        std::vector<uint8_t> index_bytes;
        if (corner_indices && corner_index_format == DXGI_FORMAT_R16_UINT) {
          index_bytes = read(corner_indices.Get(), corner_index_offset + (uint64_t{arguments.first_index} * sizeof(uint16_t)),
                             uint64_t{cards} * CARD_INDICES * sizeof(uint16_t));
        }
        // Each card's first corner.
        std::vector<int64_t> first_corners(index_bytes.size() / (CARD_INDICES * sizeof(uint16_t)));
        for (size_t card = 0; card < first_corners.size(); ++card) {
          uint16_t corner = 0;
          std::memcpy(&corner, &index_bytes[card * CARD_INDICES * sizeof(uint16_t)], sizeof(corner));
          first_corners[card] = int64_t{corner} + arguments.vertex_offset;
        }
        std::optional<std::array<UINT, 2>> offsets;
        {
          const std::shared_lock pixel_lock(pixel_shaders.mutex);
          if (const auto known = pixel_shaders.card_layouts.find(reinterpret_cast<uint64_t>(layout.Get())); known != pixel_shaders.card_layouts.end()) {
            offsets = known->second;
          }
        }
        std::vector<uint8_t> corner_bytes;
        int64_t lowest = 0;
        if (!first_corners.empty() && corners && offsets) {
          const auto [least, most] = std::ranges::minmax(first_corners);
          lowest = least;
          if (lowest >= 0) {
            corner_bytes = read(corners.Get(), corner_offset + (static_cast<uint64_t>(lowest) * corner_stride),
                                static_cast<uint64_t>(most - lowest + 1) * corner_stride);
          }
        }
        census.cards += cards;
        census.cards_cut = view.camera_cut;
        census.cards_unread += (corner_bytes.empty() ? cards : 0u);
        std::vector<attila64_plugin::SoldierKeySlot> keys;
        std::vector<std::array<float, 4>> moves;
        if (draw_range[0] != 0) {
          const auto key_bytes = read(soldiers.passes->keys.buffer.Get(), 0, table.keys.size_bytes());
          const auto move_bytes = read(soldiers.passes->moves.buffer.Get(), 0, table.moves.size_bytes());
          if (key_bytes.empty() || move_bytes.empty()) {
            census.cards_unread += (corner_bytes.empty() ? 0u : cards);
            corner_bytes.clear();
          } else {
            keys.resize(table.keys.size());
            std::memcpy(keys.data(), key_bytes.data(), key_bytes.size());
            moves.resize(table.moves.size());
            std::memcpy(moves.data(), move_bytes.data(), move_bytes.size());
          }
        }
        if (!corner_bytes.empty()) {
          constexpr size_t HALF_BYTES = 2;
          constexpr size_t UNNAMED_SAID = 480;  // characters: about sixteen places
          for (const int64_t corner : first_corners) {
            const uint8_t* const vertex = &corner_bytes[static_cast<size_t>(corner - lowest) * corner_stride];
            std::array<uint32_t, 3> place = {};
            std::memcpy(place.data(), vertex + (*offsets)[0], sizeof(place));
            uint16_t lies = 0;  // POSITION1's w: the game's shader lays him down below 0 (-0 is none)
            if ((*offsets)[1] != UINT_MAX) {
              std::memcpy(&lies, vertex + (*offsets)[1] + (3 * HALF_BYTES), sizeof(lies));
            }
            const bool fallen = lies > 0x8000u;
            std::array<uint32_t, 12> words = {attila64_plugin::SoldierKeyWord(place[0]), attila64_plugin::SoldierKeyWord(place[2]), attila64_plugin::SOLDIER_SPRITE_WORD};
            const uint32_t who = (keys.empty() ? 0u
                                               : attila64_plugin::SoldierFind(keys.data(), static_cast<uint32_t>(keys.size()), table.frame, attila64_plugin::SoldierKeyOf(words.data()))
                                                     & ((1u << attila64_plugin::SOLDIER_INDEX_BITS) - 1u));
            census.cards_named += (who != 0 ? 1u : 0u);
            census.cards_fallen += (fallen ? 1u : 0u);
            census.cards_fallen_named += (fallen && who != 0 ? 1u : 0u);
            if (who != 0 && who <= moves.size() && moves[who - 1][3] != 0.f) {
              const auto& move = moves[who - 1];
              ++census.cards_known;
              census.cards_farthest = std::max(census.cards_farthest, std::hypot(move[0], move[1], move[2]));
            } else if (who == 0 && census.cards_unnamed.size() < UNNAMED_SAID) {
              census.cards_unnamed += std::format(" {:08x} {:08x} {:08x}{}", place[0], place[1], place[2], (fallen ? " fallen," : ","));
            }
          }
        }
      }
    }
  }
  // The main view's whole camera constants, kept for the next frame at the frame's first moving draw.
  if (has_word && objects.camera_frame != frame) {
    objects.previous_camera = objects.camera_frame + 1 == frame && !view.camera_cut;
    objects.camera_frame = frame;
    // ComPtr's own & would let go of the buffer first: one made anew each frame, and the old one, still at b11 after a draw past the
    // frame's end, taken for the game's.
    frame_history::KeepCamera(device, native, camera, std::addressof(objects.cameras[frame & 1]));
  }
  // Whether the draw may have a past (with Shaders::past_compute_shader; the shader answers for each of its objects).
  bool may_know = !view.camera_cut;
  uint8_t history_known = 0;  // the ocean's slots with last frame's texture
  // The ocean: its displacement textures copied at the frame's first draw, last frame's copies for the motion shader.
  std::array<ID3D11ShaderResourceView*, HISTORY_SLOTS> history_views = {};
  if (shader.kind == MotionKind::HISTORY) {
    std::array<ID3D11ShaderResourceView*, HISTORY_SLOTS> game_textures = {};
    std::array<ID3D11ShaderResourceView*, HISTORY_SLOTS> textures_now = {};  // this frame's, still bound by the game
    native->VSGetShaderResources(0, HISTORY_SLOTS, game_textures.data());
    for (UINT slot = 0; slot < HISTORY_SLOTS; ++slot) {
      auto& history = objects.texture_histories[slot];
      ComPtr<ID3D11ShaderResourceView> texture_view;
      texture_view.Attach(game_textures[slot]);
      if ((shader.history_textures & (1u << slot)) == 0 || !texture_view) continue;
      history_views[slot] = texture_view.Get();
      textures_now[slot] = texture_view.Get();
      ComPtr<ID3D11Resource> resource;
      texture_view->GetResource(resource.GetAddressOf());
      ComPtr<ID3D11Texture2D> texture;
      if (FAILED(resource.As(&texture))) continue;
      if (history.frame != frame) {
        D3D11_TEXTURE2D_DESC desc = {};
        texture->GetDesc(&desc);
        if (D3D11_TEXTURE2D_DESC copy = {}; history.copies[0]) {
          history.copies[0]->GetDesc(&copy);
          if (copy.Width != desc.Width || copy.Height != desc.Height || copy.MipLevels != desc.MipLevels
              || copy.ArraySize != desc.ArraySize || copy.Format != desc.Format) {
            history = {};
          }
        }
        if (!history.copies[0]) {
          desc.Usage = D3D11_USAGE_DEFAULT;
          desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
          desc.CPUAccessFlags = 0;
          desc.MiscFlags = 0;
          D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
          texture_view->GetDesc(&view_desc);
          for (size_t copy = 0; copy < 2; ++copy) {
            if (!succeeded(device->CreateTexture2D(&desc, nullptr, history.copies[copy].GetAddressOf()))
                || !succeeded(device->CreateShaderResourceView(history.copies[copy].Get(), &view_desc,
                                                               history.views[copy].GetAddressOf()))) {
              SayFallback(Fallback::HISTORY, "the ocean's displacement copies could not be made, its motion without them", failure);
              history = {};
              break;
            }
          }
          if (!history.copies[0]) continue;
        }
        history.continued = (history.frame + 1 == frame);
        native->CopyResource(history.copies[frame & 1].Get(), texture.Get());
        history.frame = frame;
      }
      if (history.continued && (!has_word || !view.camera_cut)) {
        history_views[slot] = history.views[(frame - 1) & 1].Get();
        history_known |= static_cast<uint8_t>(1u << slot);
      }
    }
    may_know = may_know && history_known == shader.history_textures;
    // Not known: the camera's motion, so no texture of last frame's beside this frame's.
    if (has_word && !may_know) {
      history_views = textures_now;
    }
  }
  // The battle sea: its vertices kept at the frame's first draw, whether it may be known or not (the next frame looks into them), as
  // the draw puts them: the game's own function with its constants, sea bed and clock. The game writes the buffer again next frame.
  // [NV: RTX Mega Geometry's sample, demo/shaders/motion_vectors.hlsl:122-156, last frame's surface at the pixel's own surface place]
  if (shader.kind == MotionKind::SEA) {
    auto& sea = objects.sea;
    ComPtr<ID3D11Buffer> vertex_buffer;
    UINT stride = 0;
    UINT offset = 0;
    native->IAGetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &stride, &offset);
    D3D11_BUFFER_DESC buffer_desc = {};
    if (vertex_buffer) {
      vertex_buffer->GetDesc(&buffer_desc);
    }
    bool whole = stride == SEA_VERTEX_FLOATS * sizeof(float) && buffer_desc.ByteWidth > offset;
    if constexpr (INDEXED) {
      whole = whole && arguments.instance_count == 1 && arguments.first_index == 0 && arguments.vertex_offset == 0;
    } else {
      whole = false;
    }
    // Spokes x rings vertices make spokes x (2 rings - 3) triangles: both from the draw's own sizes.
    const uint32_t vertices = (whole ? (buffer_desc.ByteWidth - offset) / stride : 0);
    const uint32_t beyond = (2 * vertices > vertex_count / 3 ? (2 * vertices) - (vertex_count / 3) : 0);
    const uint32_t spokes = beyond / 3;
    const bool fits = vertex_count % 3 == 0 && beyond % 3 == 0 && spokes >= 3 && vertices % spokes == 0 && vertices / spokes >= 2;
    const uint32_t rings = (fits ? vertices / spokes : 0);
    if (!fits) {
      static bool said = false;
      if (!said) {
        renodx::utils::log::i("[Total War] Object motion: a sea that is no grid of spokes and rings has the camera's motion.");
        said = true;
      }
    } else if (sea.frame != frame) {
      auto& places = sea.places[frame & 1];
      if (succeeded(MakeBufferViews(device, DXGI_FORMAT_R32_FLOAT, sizeof(float), vertices * SEA_VERTEX_FLOATS, &sea.vertices))
          && succeeded(MakeBufferViews(device, DXGI_FORMAT_R32G32B32A32_FLOAT, 4 * sizeof(float), vertices * 2, &places))) {
        sea.continued = sea.frame + 1 == frame && sea.spokes == spokes && sea.rings == rings;
        sea.drawn_vertices = vertex_buffer.Get();
        sea.drawn_offset = offset;
        sea.spokes = spokes;
        sea.rings = rings;
        sea.frame = frame;
        ComPtr<ID3D11Resource> copy;
        sea.vertices.srv->GetResource(copy.GetAddressOf());
        const D3D11_BOX box = {.left = offset, .top = 0, .front = 0, .right = offset + (vertices * stride), .bottom = 1, .back = 1};
        native->CopySubresourceRegion(copy.Get(), 0, 0, 0, 0, vertex_buffer.Get(), 0, &box);
        const auto game = soldier_motion::SaveComputeState(native);
        ComPtr<ID3D11SamplerState> game_sampler;
        native->CSGetSamplers(0, 1, game_sampler.GetAddressOf());
        ComPtr<ID3D11Buffer> sea_constants;
        native->VSGetConstantBuffers(1, 1, sea_constants.GetAddressOf());
        ComPtr<ID3D11ShaderResourceView> sea_bed;
        native->VSGetShaderResources(0, 1, sea_bed.GetAddressOf());
        ComPtr<ID3D11SamplerState> sea_bed_sampler;
        native->VSGetSamplers(0, 1, sea_bed_sampler.GetAddressOf());
        const std::array<ID3D11Buffer*, 2> draw_constants = {camera, sea_constants.Get()};
        native->CSSetConstantBuffers(0, static_cast<UINT>(draw_constants.size()), draw_constants.data());
        native->CSSetSamplers(0, 1, sea_bed_sampler.GetAddressOf());
        const std::array<ID3D11ShaderResourceView*, 2> read = {sea_bed.Get(), sea.vertices.srv.Get()};
        soldier_motion::internal::BindPass(native, sea.places_shaders[index].Get(), read, std::span(places.uav.GetAddressOf(), 1));
        native->Dispatch((vertices + 63) / 64, 1, 1);
        native->CSSetSamplers(0, 1, game_sampler.GetAddressOf());
        soldier_motion::RestoreComputeState(native, game);
      } else {
        SayFallback(Fallback::SEA, "no memory for the sea's vertices, it has the camera's motion", failure);
      }
    }
    // A further draw of the frame's grid is known like the first.
    may_know = may_know && fits && sea.frame == frame && sea.continued && sea.drawn_vertices == vertex_buffer.Get() && sea.drawn_offset == offset
               && sea.spokes == spokes && sea.rings == rings && objects.drawn_other.motion_uav && objects.drawn_other.depth_uav;
    draw_range = {spokes, rings, 0, 0};
  }
  if (by_place) {
    may_know = may_know && tracked && objects.past.previous;
  } else if (tabled) {
    may_know = may_know && objects.previous_placements;
  }
  MotionConstants constants = view.constants;
  // A draw with numbers has its mesh and page in its entry (soldier_motion::Draw): the same constants for all.
  constants.unit = {(numbered ? 0u : mesh_key), ((has_word ? may_know : objects.previous_placements) ? 1u : 0u),
                    frame_history::PlacementWord((shader.kind == MotionKind::UNIT ? frame_history::campaign_figure_metre : frame_history::campaign_metre)),
                    draw_word};
  constants.draw = draw_range;
  if (has_word) {
    // Both cameras' rows for places from the eye: their last elements what they give there (motion_past.hlsli MotionClip).
    for (auto* rows : {&constants.current, &constants.previous}) {
      std::ranges::transform(frame_history::RowsFromEye(*rows, std::span(constants.eye).first<3>()), rows->begin(),
                             [](double element) { return static_cast<float>(element); });
    }
    if (!may_know) {
      // Drawn at this frame's time and seen from this frame's eye twice: the camera's motion.
      constants.times[0] = constants.times[1];
      constants.previous_eye = constants.eye;
    } else if (shader.kind == MotionKind::SEA) {
      objects.sea.constants = constants;
      objects.sea.waiting = true;
    }
  }
  // A ring's slot of these constants (written unless the last one holds them), or the one buffer written in place for
  // draws that take parts of the camera's.
  const bool ring = !objects.motion_rings.empty() && view.camera_copies.empty();
  ID3D11Buffer* motion_constants = objects.motion_constants.Get();
  if (ring) {
    if (objects.ring_first == UINT_MAX || std::memcmp(&constants, &objects.ring_uploaded, sizeof(constants)) != 0) {
      // The next slot. A ring's slots since it took over are new to the GPU (discarded, or the GPU done with its draws):
      // written without a wait. A full one hands over (its event ended here: every draw that read it was issued, this one
      // reads the next): DeviceObjects::motion_rings.
      auto& rings = objects.motion_rings;
      const bool hands_over = objects.ring_next == MOTION_RING_SLOTS;
      size_t next = objects.current_ring;
      D3D11_MAP map_type = D3D11_MAP_WRITE_NO_OVERWRITE;
      bool retaken = false;
      if (hands_over) {
        if (objects.ring_first != UINT_MAX) {
          // An event never read back ended again (at the cap, after a failed map): the debug layer may warn
          // QUERY_END_ABANDONING_PREVIOUS_RESULTS, harmless.
          native->End(rings[objects.current_ring].read_done.Get());
          rings[objects.current_ring].ended = true;
          next = (objects.current_ring + 1) % rings.size();
        }
        const bool recent = rings[next].ended && rings[next].frame + MOTION_RING_FRAMES > frame;
        if (!rings[next].ended) {
          map_type = D3D11_MAP_WRITE_DISCARD;
        } else if (recent || native->GetData(rings[next].read_done.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
          map_type = D3D11_MAP_WRITE_DISCARD;
          retaken = recent;
          if (rings.size() < MOTION_RINGS) {
            MotionRing grown;
            if (const HRESULT result = MakeMotionRing(device, &grown); SUCCEEDED(result)) {
              next = objects.current_ring + 1;
              rings.insert(rings.begin() + static_cast<std::ptrdiff_t>(next), std::move(grown));
              retaken = false;
            } else {
              SayFallback(Fallback::RING_GROWN, "one more constants ring could not be made, the next one discarded instead", result);
            }
          }
        }
      }
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (FAILED(native->Map(rings[next].buffer.Get(), 0, map_type, 0, &mapped))) {
        release_targets();
        return false;
      }
      if (hands_over) {
        objects.current_ring = next;
        objects.ring_next = 0;
        objects.rings_retaken += (retaken ? 1u : 0u);
      }
      rings[next].frame = frame;
      // The slot's constants past MotionConstants 0, as past the one buffer's end.
      auto* slot = static_cast<uint8_t*>(mapped.pData) + (size_t{objects.ring_next} * MOTION_RING_SLOT_BYTES);
      std::memcpy(slot, &constants, sizeof(constants));
      std::memset(slot + sizeof(constants), 0, MOTION_RING_SLOT_BYTES - sizeof(constants));
      native->Unmap(rings[next].buffer.Get(), 0);
      if (traced) {
        ++census.ring_maps;
      }
      objects.ring_first = objects.ring_next * MOTION_RING_SLOT_CONSTANTS;
      ++objects.ring_next;
      objects.ring_uploaded = constants;
    }
    motion_constants = objects.motion_rings[objects.current_ring].buffer.Get();
  } else if (std::memcmp(&constants, &objects.motion_uploaded, sizeof(constants)) != 0 || !view.camera_copies.empty()) {
    native->UpdateSubresource(objects.motion_constants.Get(), 0, nullptr, &constants, 0, 0);
    objects.motion_uploaded = constants;
    for (const auto& run : view.camera_copies) {
      const D3D11_BOX box = {.left = run.source, .top = 0, .front = 0, .right = run.source + run.bytes, .bottom = 1, .back = 1};
      native->CopySubresourceRegion(objects.motion_constants.Get(), 0, run.destination, 0, 0, camera, 0, &box);
    }
  }
  // The redraw's: the game's comparison made inclusive, without writes or stencil; its rasterizer state moved 4 depth
  // units toward the camera (the redrawn depth can differ from the game's in the last bits).
  ComPtr<ID3D11RasterizerState> game_rasterizer;
  if (!drawn || captures) {
    native->RSGetState(game_rasterizer.GetAddressOf());
  }
  ID3D11DepthStencilState* motion_depth_state = nullptr;
  ID3D11RasterizerState* motion_rasterizer = nullptr;
  if (redraw && !drawn && !layer) {
    const bool reversed = depth_desc.DepthFunc == D3D11_COMPARISON_GREATER || depth_desc.DepthFunc == D3D11_COMPARISON_GREATER_EQUAL;
    D3D11_COMPARISON_FUNC comparison = depth_desc.DepthFunc;
    if (comparison == D3D11_COMPARISON_LESS) {
      comparison = D3D11_COMPARISON_LESS_EQUAL;
    }
    if (comparison == D3D11_COMPARISON_GREATER) {
      comparison = D3D11_COMPARISON_GREATER_EQUAL;
    }
    auto& depth_state = objects.motion_depth_states[std::clamp(static_cast<int>(comparison), 0, 8)];
    if (!depth_state) {
      const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = comparison};
      if (const HRESULT result = device->CreateDepthStencilState(&desc, depth_state.GetAddressOf()); FAILED(result)) {
        SayFallback(Fallback::DEPTH_STATE, "a depth state could not be made, those draws without motion", result);
        release_targets();
        return false;
      }
    }
    D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthClipEnable = TRUE};
    if (game_rasterizer) {
      game_rasterizer->GetDesc(&rasterizer_desc);
    }
    rasterizer_desc.DepthBias = (reversed ? 4 : -4);
    rasterizer_desc.SlopeScaledDepthBias = 0.f;
    rasterizer_desc.DepthBiasClamp = 0.f;
    auto rasterizer = std::ranges::find_if(objects.motion_rasterizer_states, [&](const auto& entry) {
      return std::memcmp(&entry.first, &rasterizer_desc, sizeof(rasterizer_desc)) == 0;
    });
    if (rasterizer == objects.motion_rasterizer_states.end()) {
      ComPtr<ID3D11RasterizerState> rasterizer_state;
      if (const HRESULT result = device->CreateRasterizerState(&rasterizer_desc, rasterizer_state.GetAddressOf());
          FAILED(result)) {
        SayFallback(Fallback::RASTERIZER, "a rasterizer state could not be made, those draws without motion", result);
        release_targets();
        return false;
      }
      rasterizer = objects.motion_rasterizer_states.insert(objects.motion_rasterizer_states.end(),
                                                           {rasterizer_desc, std::move(rasterizer_state)});
    }
    motion_depth_state = depth_state.Get();
    motion_rasterizer = rasterizer->second.Get();
  }

  // The game's bindings this changes (put back after it; the in-draw's before the next draw that is not one,
  // RestoreBindings), and what is bound (ours still bound are not set again). Its vertex shader views: the tables at
  // t9-t15 (units, rigid objects, deformed meshes) or the ocean's history at t16-t23.
  const auto& kept = state.in_draw;
  ComPtr<ID3D11VertexShader> bound_vertex_shader;
  native->VSGetShader(bound_vertex_shader.GetAddressOf(), nullptr, nullptr);
  ID3D11VertexShader* const game_vertex_shader = GameBinding(bound_vertex_shader.Get(), kept.our_vertex_shader, kept.vertex_shader);
  ComPtr<ID3D11Buffer> bound_vs_constants;
  UINT bound_vs_first = 0;
  UINT bound_vs_count = 0;
  ID3D11Buffer* game_vs_constants = kept.vs_constants.Get();
  if ((known_buffers & (1u << MOTION_SLOT)) != 0) {
    bound_vs_first = kept.our_vs_first;
    bound_vs_count = kept.our_vs_count;
  } else {
    if (ring) {
      objects.context1->VSGetConstantBuffers1(MOTION_SLOT, 1, bound_vs_constants.GetAddressOf(), &bound_vs_first, &bound_vs_count);
    } else {
      native->VSGetConstantBuffers(MOTION_SLOT, 1, bound_vs_constants.GetAddressOf());
    }
    if (!MotionConstantsOurs(objects, bound_vs_constants)) {
      game_vs_constants = bound_vs_constants.Get();
    }
  }
  ComPtr<ID3D11Buffer> game_ps_constants;
  if (pixel_constants) {
    native->PSGetConstantBuffers(MOTION_SLOT, 1, game_ps_constants.GetAddressOf());
  }
  ComPtr<ID3D11BlendState> bound_blend;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(bound_blend.GetAddressOf(), blend_factor.data(), &sample_mask);
  ID3D11BlendState* const game_blend = GameBinding(bound_blend.Get(), kept.our_blend, kept.blend);
  const UINT first_view = (shader.kind == MotionKind::HISTORY ? HISTORY_SRV_SLOT - DEFORMED_SRV_SLOT
                                                              : (by_place ? PAST_SRV_SLOT - DEFORMED_SRV_SLOT : 0u));
  const UINT view_count = (shader.kind == MotionKind::HISTORY ? HISTORY_SLOTS : (by_place ? 3u : (shader.kind == MotionKind::SPRITE ? 2u : (tabled && !numbered ? 7u : 0u))));
  const bool camera_known = (known_buffers & (1u << CAMERA_SLOT)) != 0;
  ComPtr<ID3D11Buffer> got_vs_camera;
  if (has_word && !camera_known) {
    native->VSGetConstantBuffers(CAMERA_SLOT, 1, got_vs_camera.GetAddressOf());
  }
  ID3D11Buffer* const bound_vs_camera = (camera_known ? kept.our_vs_camera : got_vs_camera).Get();
  ID3D11Buffer* const game_vs_camera = (CameraOurs(objects, bound_vs_camera) ? kept.vs_camera.Get() : bound_vs_camera);
  const uint32_t view_slots = ((1u << view_count) - 1u) << (DEFORMED_SRV_SLOT + first_view);
  const bool views_known = (known_views & view_slots) == view_slots;
  std::array<ID3D11ShaderResourceView*, MOTION_VIEWS> bound_views = {};  // held here unless known
  std::array<ID3D11ShaderResourceView*, MOTION_VIEWS> game_motion_views = {};
  if (view_count != 0 && !views_known) {
    native->VSGetShaderResources(DEFORMED_SRV_SLOT + first_view, view_count, bound_views.data() + first_view);
  }
  for (UINT slot = first_view; slot < first_view + view_count; ++slot) {
    if (views_known) {
      bound_views[slot] = kept.our_views[slot].Get();
    }
    game_motion_views[slot] = GameBinding(bound_views[slot], kept.our_views[slot], kept.motion_views[slot]);
  }
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  native->IAGetPrimitiveTopology(&topology);
  ComPtr<ID3D11GeometryShader> bound_geometry_shader;
  ComPtr<ID3D11GeometryShader> game_geometry_shader;
  if (numbered || (drawn && shader.kind == MotionKind::UNIT && state.soldier.record)) {
    native->GSGetShader(bound_geometry_shader.GetAddressOf(), nullptr, nullptr);
    game_geometry_shader = GameBinding(bound_geometry_shader.Get(), kept.our_geometry_shader, kept.geometry_shader);
  }
  // Where its shader reads its vertices itself (R-2603): what it draws with, else null.
  ComPtr<ID3D11InputLayout> bound_input_layout;
  ComPtr<ID3D11InputLayout> game_input_layout;
  const soldier_motion::NumberShaders::Fetch* fetch = nullptr;
  std::array<UINT, 2> fetch_offsets = {};
  std::optional<provoking_index::Place> order;  // with it: the indices its triangles' numbers come from
  std::array<ID3D11ShaderResourceView*, 3> fetch_views = {};
  // A soldier's draw with its numbers: room for its records, its shaders and its entry for the passes [OURS: NVIDIA writes the
  // motion here (RTXDI RasterizedGBuffer.hlsl:125), see soldier_motion.hpp]. One the numbers can not follow (a geometry shader of
  // the game's, a pixel shader AddDrawNumbersToPixel refuses) keeps the camera's motion at its depth [OURS: NVIDIA gives every
  // visible object its own (DLSS PG p68 d); none is known behind a soldier].
  ID3D11VertexShader* drawn_vertex_shader = objects.draw_shaders[index].Get();
  note_second_pass(numbered);
  if (numbered) {
    // A geometry shader of the game's (none seen behind a soldier) would not hand the numbers on.
    if (game_geometry_shader) {
      release_targets();
      return not_in_draw();
    }
    if (soldiers.frame != frame) {
      // Of a host that has no present for them (ClearMotionTargets): last frame's soldiers drawn after its readers.
      LookUpSoldiers(native);
      soldiers.frame = frame;
      soldiers.thread = std::this_thread::get_id();
      soldiers.last_page = soldier_motion::NO_SLOT;
      soldiers.draws.clear();
      soldiers.resolved_draws = 0;
      soldiers.view = constants;
      soldiers.view.times = view.constants.times;
      soldiers.camera_cut = view.camera_cut;
      soldier_motion::StepNumberShaders(soldiers.shaders.get());
    }
    const auto& vertex_shader = *soldiers.vertex_shaders[index];
    UINT first_record = 0;
    const UINT records_grown = soldiers.records.grown;
    HRESULT result = soldier_motion::TakeRecords(device, native, frame, arguments.instance_count, &soldiers.records, &first_record);
    if (SUCCEEDED(result)) {
      result = soldier_motion::BindFirstRecord(device, native, !objects.motion_rings.empty(), first_record, soldiers.records, std::addressof(soldiers.one_record), &state.soldier);
    }
    if (FAILED(result)) {
      SayFallback(Fallback::SOLDIER_RECORDS, "no room for a soldiers' draw's records, no motion of its own", result);
      release_targets();
      return not_in_draw();
    }
    if (soldiers.records.grown != records_grown) {
      renodx::utils::log::i("[Total War] Object motion: the soldiers' records have room for ", soldiers.records.sides[soldiers.records.index].capacity, " now.");
    }
    auto& version = soldier_motion::TakeVersion(vertex_shader.index, read_parts, soldiers.shaders.get());
    const auto find_geometry_shader = state.shaders.soldiers->find;
    bool own_number = number_source == dxbc::NumberSource::PRIMITIVE_ID;
    state.soldier.geometry_shader = (!own_number && version.pattern != 0 && find_geometry_shader != nullptr ? find_geometry_shader(version.pattern) : nullptr);
    // The vertices, then the instances' rows.
    std::array<ID3D11Buffer*, 2> bound_vertex_buffers = {};
    std::array<UINT, 2> strides = {};
    std::array<UINT, 2> offsets = {};
    native->IAGetVertexBuffers(0, static_cast<UINT>(bound_vertex_buffers.size()), bound_vertex_buffers.data(), strides.data(), offsets.data());
    ComPtr<ID3D11Buffer> vertex_buffer;
    ComPtr<ID3D11Buffer> row_buffer;
    vertex_buffer.Attach(bound_vertex_buffers[0]);
    row_buffer.Attach(bound_vertex_buffers[1]);
    const auto [vertex_stride, row_stride] = strides;
    const auto [vertex_offset, row_offset] = offsets;
    std::shared_ptr<const soldier_motion::InputLayout> said_layout;
    soldier_motion::VertexLayout vertex_layout;
    INT base_vertex = 0;
    if constexpr (INDEXED) {
      base_vertex = arguments.vertex_offset;
      native->IAGetInputLayout(bound_input_layout.GetAddressOf());
      game_input_layout = GameBinding(bound_input_layout.Get(), kept.our_input_layout, kept.input_layout);
      const std::shared_lock pixel_lock(pixel_shaders.mutex);
      if (const auto layout = pixel_shaders.soldier_layouts.find(reinterpret_cast<uint64_t>(game_input_layout.Get())); layout != pixel_shaders.soldier_layouts.end()) {
        vertex_layout = layout->second.vertex;
        said_layout = layout->second.said;
      }
    }
    // Fast Soldier Vertices is NVIDIA's cards' alone; the draw's indices from provoking_index.hpp need the same loads whatever that row says. D3D11 adds a
    // base vertex to the order table's stream too, but not to SV_VertexID.
    const bool by_provoking = soldiers.provoking && provoking_index::Wanted();
    const bool asks_order = INDEXED && by_provoking && !own_number && !state.soldier.geometry_shader && topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST
                            && base_vertex == 0 && index_buffer;
    const bool asks_fetch = fetch_vertices.load(std::memory_order_relaxed) && dlaa_bridge::OnNvidia();
    if ((asks_order || asks_fetch) && soldier_motion::internal::raw_vertices.load(std::memory_order_relaxed)) {
      using soldier_motion::GameWay;
      auto& buffers = soldiers.fetch;
      if (buffers.frame != frame) {
        buffers.frame = frame;
        buffers.draws = 0;
        buffers.fetched = 0;
        ++buffers.frames;
      }
      auto way = GameWay::NO_LAYOUT;
      const vertex_fetch::Draw places = {.vertex_offset = vertex_offset, .vertex_stride = vertex_stride, .base_vertex = base_vertex,
                                         .row_offset = row_offset, .first_instance = arguments.first_instance};
      if (said_layout && vertex_buffer && row_buffer) {
        way = soldier_motion::AskFetch(said_layout, vertex_stride, row_stride, soldiers.shaders.get(), &version);
      }
      if (way == GameWay::NONE) {
        const auto& vertices = soldier_motion::TakeFetchBuffer(device, vertex_buffer.Get(), &buffers);
        const auto& rows = soldier_motion::TakeFetchBuffer(device, row_buffer.Get(), &buffers);
        if (!vertices.raw || !rows.raw || FAILED(soldier_motion::TakeFetchNumbers(device, std::max(vertices.numbers, rows.numbers), &buffers))) {
          way = GameWay::NOT_READABLE;
        } else if (const auto placed = vertex_fetch::PlaceNumbers(places, buffers.count)) {
          fetch = version.fetch.get();
          fetch_offsets = *placed;
          fetch_views = {vertices.raw.Get(), vertices.bytes.Get(), rows.raw.Get()};
        } else {
          way = (arguments.first_instance != 0 ? GameWay::FIRST_INSTANCE
                 : (vertex_offset | vertex_stride | row_offset) % vertex_fetch::UNIT_BYTES != 0 ? GameWay::OFFSET
                                                                                                 : GameWay::BEFORE_BUFFER);
        }
      }
      if constexpr (INDEXED) {
        if (way == GameWay::NONE && asks_order && fetch->with_order) {
          order = provoking_index::Find({.buffer = index_buffer.Get(), .format = index_format, .offset = index_offset, .first_index = arguments.first_index, .index_count = arguments.index_count});
        }
      }
      if (!order && !asks_fetch) {
        fetch = nullptr;
      }
      buffers.draws += (asks_fetch ? 1u : 0u);
      buffers.fetched += (asks_fetch && way == GameWay::NONE ? 1u : 0u);
      const auto reason = static_cast<uint32_t>(way);
      if (way != GameWay::NONE && way != GameWay::NOT_READY && (buffers.told & (1u << reason)) == 0) {
        buffers.told |= 1u << reason;
        constexpr std::array<std::string_view, static_cast<size_t>(GameWay::WAYS)> REASONS = {
            "", "", "its shader could not be changed", "another layout or stride than its shader was made for", "a first instance",
            "a start between two units of 4 bytes", "a start before its buffer", "a buffer that can not be read", "a layout or a buffer not known"};
        std::string elements;
        if (said_layout) {
          for (const auto& element : said_layout->elements) {
            elements += std::format(" {}{} format {} slot {} at {} step {},", element.name, element.index, static_cast<uint32_t>(element.format), element.slot, element.offset, element.step);
          }
        }
        renodx::utils::log::i((asks_fetch ? "[Total War] Fast Soldier Vertices: a draw goes the game's way, " : "[Total War] Soldier numbers: a draw keeps the card's own, "), REASONS[reason],
                              std::format(" (vs 0x{:08X}, vertices at {} stride {}, base {}, rows at {} stride {}, first instance {};{})", shader.hash, vertex_offset, vertex_stride,
                                          base_vertex, row_offset, row_stride, arguments.first_instance, elements));
      }
    }
    // No answer yet (the shader's checks, a pair's first draws, a range not made yet): SV_PrimitiveID in this draw, NVIDIA's own form (RTXDI
    // RasterizedGBuffer.hlsl:109).
    if (state.shaders.soldiers->primitive_id_first && !own_number && !state.soldier.geometry_shader && !order) {
      const uint32_t copy = NUMBER_COPY | PRIMITIVE_COPY | (surface ? SURFACE_COPY : 0u);
      GamePixelShader::Patched by_card;
      std::vector<uint8_t> game_code;  // without that copy yet
      {
        const std::shared_lock pixel_lock(pixel_shaders.mutex);
        if (const auto game = pixel_shaders.shaders.find(reinterpret_cast<uint64_t>(game_pixel_shader)); game != pixel_shaders.shaders.end()) {
          const auto& patched = game->second.patched;
          if (const auto known = std::ranges::find(patched, copy, &GamePixelShader::Patched::copy); known != patched.end()) {
            by_card = *known;
          } else {
            game_code = (surface ? game->second.surface_code : game->second.code);
          }
        }
      }
      if (!game_code.empty()) {
        by_card = patch_pixel_shader(copy, 0, game_code);
      }
      if (by_card.shader && by_card.number_source == dxbc::NumberSource::PRIMITIVE_ID) {
        patched_pixel_shader = by_card.shader;
        drawn_pixel_shader = patched_pixel_shader.Get();
        own_number = true;
      }
    }
    const bool by_triangle = own_number || state.soldier.geometry_shader || order;
    // NVIDIA's can't be had for good (no function in the driver, locked, a lost device): from the next draw of these two shaders on
    // SV_PrimitiveID, which NVIDIA's samples read too (GeometryNumbers). Not by the untrimmed version's, which stands in for a moment.
    // Not while provoking_index.hpp numbers them: on a card that is not NVIDIA's hers is gone from the start.
    if (const auto gone = state.shaders.soldiers->gone; !by_provoking && !by_primitive_id && gone != nullptr && version.parts == read_parts && gone(version.pattern)) {
      const std::unique_lock pixel_lock(pixel_shaders.mutex);
      if (const auto game = pixel_shaders.shaders.find(reinterpret_cast<uint64_t>(game_pixel_shader)); game != pixel_shaders.shaders.end()) {
        game->second.by_primitive_id.push_back(index);
        pixel_shaders.generation.fetch_add(1, std::memory_order_release);
      }
    }
    if (order) {
      drawn_vertex_shader = fetch->with_order.Get();
    } else if (fetch != nullptr) {
      drawn_vertex_shader = (by_triangle ? fetch->with_record : fetch->with_vertex_number).Get();
    } else {
      drawn_vertex_shader = (by_triangle ? version.with_record : version.with_vertex_number).Get();
    }
    // By what Remix knows a draw's kind of (rtx_draw_call_tracker.cpp:266-272): its mesh, vertex buffer and material.
    const auto mix = [](uint64_t hashed, uint64_t next) { return (hashed * 1099511628211ull) ^ next; };
    const auto fold = [](uint64_t hashed) { return static_cast<uint32_t>(hashed ^ (hashed >> 32)); };
    std::array<ID3D11ShaderResourceView*, 4> material_views = {};
    native->PSGetShaderResources(0, static_cast<UINT>(material_views.size()), material_views.data());
    uint64_t material = reinterpret_cast<uintptr_t>(game_pixel_shader);
    for (auto* material_view : material_views) {
      material = mix(material, reinterpret_cast<uintptr_t>(material_view));
      if (material_view != nullptr) {
        material_view->Release();
      }
    }
    soldier_motion::Draw soldier_draw = {.first_record = first_record,
                                         .records = arguments.instance_count,
                                         .index_count = vertex_count,
                                         .four_bones = vertex_shader.four_bones,
                                         .number = (by_triangle ? soldier_motion::NumberForm::PRIMITIVE : soldier_motion::NumberForm::VERTEX),
                                         .by_geometry = state.soldier.geometry_shader != nullptr || order,
                                         .mesh = fold(mix(mix(mesh_key, reinterpret_cast<uintptr_t>(vertex_buffer.Get())), vertex_offset)),
                                         .material = fold(material)};
    if constexpr (INDEXED) {
      soldier_draw.first_index = arguments.first_index;
      soldier_draw.base_vertex = base_vertex;
      soldier_draw.index_offset = index_offset;
      soldier_draw.index_format = index_format;
      soldier_draw.vertex_offset = vertex_offset;
      soldier_draw.vertex_stride = vertex_stride;
      ComPtr<ID3D11RasterizerState> rasterizer;
      native->RSGetState(rasterizer.GetAddressOf());
      if (rasterizer) {
        D3D11_RASTERIZER_DESC rasterizer_desc = {};
        rasterizer->GetDesc(&rasterizer_desc);
        // As with the clockwise side in front, which the passes take.
        soldier_draw.cull = (rasterizer_desc.FrontCounterClockwise == FALSE || rasterizer_desc.CullMode == D3D11_CULL_NONE ? rasterizer_desc.CullMode
                             : rasterizer_desc.CullMode == D3D11_CULL_BACK                                                  ? D3D11_CULL_FRONT
                                                                                                                            : D3D11_CULL_BACK);
      }
      soldier_draw.layout = vertex_layout;
      const bool readable = topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST && index_buffer && vertex_buffer && said_layout;
      const UINT meshes_copied = soldiers.meshes_copied;
      const UINT pages_grown = soldiers.pages.grown;
      if (readable && animation_map != nullptr
          && SUCCEEDED(soldier_motion::TakeMeshBuffer(device, native, frame, index_buffer.Get(), &soldiers.mesh_copies, &soldier_draw.index_buffer, &soldiers.meshes_copied))
          && SUCCEEDED(soldier_motion::TakeMeshBuffer(device, native, frame, vertex_buffer.Get(), &soldiers.mesh_copies, &soldier_draw.vertex_buffer, &soldiers.meshes_copied))) {
        if (ComPtr<ID3D11Texture2D> page; soldiers.last_page == soldier_motion::NO_SLOT
                                          && SUCCEEDED(objects.last_animation_texture->QueryInterface(IID_PPV_ARGS(page.GetAddressOf())))) {
          D3D11_SHADER_RESOURCE_VIEW_DESC page_view = {};
          animation_map->GetDesc(&page_view);
          result = soldier_motion::TakePage(device, native, frame, page.Get(), page_view.Format, &soldiers.pages, &soldiers.last_page);
        }
        soldier_draw.page = soldiers.last_page;
        soldier_draw.page_width = soldiers.pages.desc.Width;
      }
      if (meshes_copied == 0 && soldiers.meshes_copied != 0) {
        renodx::utils::log::i("[Total War] Object motion: a soldiers' mesh the passes can not read, copied once a frame.");
      }
      if (soldiers.pages.grown != pages_grown) {
        renodx::utils::log::i("[Total War] Object motion: room for ", soldiers.pages.free_from.size(), " copies of the soldiers' bone pages now.");
      }
    }
    // The passes then know no motion for it, nor for a draw without room for its records (above) [OURS: NVIDIA gives every visible
    // object its own (DLSS PG p68 d); without its mesh, its bones or memory there is nothing to make it from. Said once].
    if (soldier_draw.page == soldier_motion::NO_SLOT) {
      SayFallback(Fallback::SOLDIER_MESH, "a soldiers' draw whose mesh or bones can not be read, its motion not known", result);
    }
    waiting_meshes.fetch_or(MeshBit(soldier_draw.index_buffer.Get()) | MeshBit(soldier_draw.vertex_buffer.Get()), std::memory_order_relaxed);
    objects.drawn_body = {.mesh = mesh_key, .first_instance = arguments.first_instance, .instances = arguments.instance_count,
                          .record = {.frame = BodyFrame(frame), .first = first_record}};
    soldiers.draws.push_back(std::move(soldier_draw));
  }
  // A soldier's draw: its geometry shader (else the game's) and its first record; any other draw: the game's of both. Set before
  // the records and captures: they put back what is bound here.
  const bool soldier_bound = drawn && shader.kind == MotionKind::UNIT && state.soldier.record != nullptr;
  if (soldier_bound) {
    const auto& soldier = state.soldier;
    ID3D11GeometryShader* const geometry_shader = (soldier.geometry_shader ? soldier.geometry_shader : game_geometry_shader).Get();
    if (bound_geometry_shader.Get() != geometry_shader) {
      native->GSSetShader(geometry_shader, nullptr, 0);
    }
    ComPtr<ID3D11Buffer> bound_record = kept.our_vs_record;
    UINT bound_first = kept.our_vs_record_first;
    UINT bound_count = kept.our_vs_record_count;
    if ((known_buffers & (1u << RECORD_SLOT)) == 0) {
      if (soldier.count != 0) {
        objects.context1->VSGetConstantBuffers1(RECORD_SLOT, 1, bound_record.ReleaseAndGetAddressOf(), &bound_first, &bound_count);
      } else {
        native->VSGetConstantBuffers(RECORD_SLOT, 1, bound_record.ReleaseAndGetAddressOf());
        bound_first = 0;
        bound_count = 0;
      }
    }
    const ComPtr<ID3D11Buffer> game_record = GameBinding(bound_record.Get(), kept.our_vs_record, kept.vs_record);
    if (bound_record != soldier.record || bound_first != soldier.first || bound_count != soldier.count) {
      if (soldier.count != 0) {
        objects.context1->VSSetConstantBuffers1(RECORD_SLOT, 1, soldier.record.GetAddressOf(), &soldier.first, &soldier.count);
      } else {
        native->VSSetConstantBuffers(RECORD_SLOT, 1, soldier.record.GetAddressOf());
      }
    }
    auto& keep = state.in_draw;
    keep.geometry_shader = (soldier.geometry_shader ? game_geometry_shader : nullptr);
    keep.our_geometry_shader = soldier.geometry_shader;
    keep.vs_record = game_record;
    keep.our_vs_record = soldier.record;
    keep.our_vs_record_first = soldier.first;
    keep.our_vs_record_count = soldier.count;
  } else {
    RestoreSoldierBindings(native);
  }
  // Records or captures change the shaders (bound again after them).
  bool shaders_changed = false;
  ComPtr<ID3D11ShaderResourceView> game_animation_view;
  if (unit_table) {
    native->PSGetShaderResources(ANIMATION_SRV_SLOT, 1, game_animation_view.GetAddressOf());
  }
  if (traced) {
    ++census.moving;
    census.units += (shader.kind == MotionKind::UNIT ? 1u : 0u);
    census.rigid += (shader.kind == MotionKind::RIGID ? 1u : 0u);
    census.deformed += (shader.kind == MotionKind::DEFORMED ? 1u : 0u);
    if (in_draw) {
      ++census.in_draw;
      if (census.run != 0 && bindings_kept.load(std::memory_order_relaxed)) {
        ++census.run;
      } else {
        ++census.runs;
        census.run = 1;
      }
      census.longest_run = std::max(census.longest_run, census.run);
    } else {
      census.run = 0;
    }
    uint64_t sequence = 0;
    if (const auto* list_state = renodx::utils::state::internal::GetCommandListStateHandle(command.cmd_list); list_state != nullptr) {
      sequence = renodx::utils::state::internal::WithCommandListState(list_state, [](const auto& tracked) { return tracked.bind_sequence; });
    }
    const bool previous = (census.moving > 1);
    census.same_sequence += (previous && sequence == census.sequence ? 1u : 0u);
    census.sequence = sequence;
    census.same_vertex_shader += (previous && game_vertex_shader == census.vertex_shader ? 1u : 0u);
    census.vertex_shader = game_vertex_shader;
    census.same_pixel_shader += (previous && game_pixel_shader == census.pixel_shader ? 1u : 0u);
    census.pixel_shader = game_pixel_shader;
    census.same_blend += (previous && game_blend == census.blend ? 1u : 0u);
    census.blend = game_blend;
    census.same_depth += (previous && game_depth_state.Get() == census.depth ? 1u : 0u);
    census.depth = game_depth_state.Get();
    census.same_vs_constants += (previous && game_vs_constants == census.vs_constants ? 1u : 0u);
    census.vs_constants = game_vs_constants;
    census.same_views += (previous && game_motion_views == census.views ? 1u : 0u);
    census.views = game_motion_views;
    if (tabled) {
      census.same_index_buffer += (previous && index_buffer.Get() == census.index_buffer ? 1u : 0u);
      census.index_buffer = index_buffer.Get();
    }
    if (shader.kind == MotionKind::UNIT) {
      census.same_animation_map += (previous && animation_map == census.animation_map ? 1u : 0u);
      census.animation_map = animation_map;
    }
    census.same_targets += (previous && game_targets == census.targets && depth_stencil == census.depth_stencil ? 1u : 0u);
    census.targets = game_targets;
    census.depth_stencil = depth_stencil;
  }

  const size_t last = objects.placement_index ^ 1;
  const size_t current = objects.placement_index;
  // Last frame's whole camera; without one this frame's.
  ID3D11Buffer* const last_camera = (has_word ? objects.cameras[(frame & 1) ^ (objects.previous_camera ? 1u : 0u)].Get() : nullptr);
  if (has_word && bound_vs_camera != last_camera) {
    native->VSSetConstantBuffers(CAMERA_SLOT, 1, &last_camera);
  }
  const bool constants_bound =
      ((known_buffers & (1u << MOTION_SLOT)) != 0 ? kept.our_vs_constants : bound_vs_constants).Get() == motion_constants;
  if (ring) {
    if (!constants_bound || bound_vs_first != objects.ring_first || bound_vs_count != MOTION_RING_SLOT_CONSTANTS) {
      objects.context1->VSSetConstantBuffers1(MOTION_SLOT, 1, &motion_constants, &objects.ring_first, &MOTION_RING_SLOT_CONSTANTS);
    }
    if (pixel_constants) {
      objects.context1->PSSetConstantBuffers1(MOTION_SLOT, 1, &motion_constants, &objects.ring_first, &MOTION_RING_SLOT_CONSTANTS);
    }
  } else {
    if (!constants_bound) {
      native->VSSetConstantBuffers(MOTION_SLOT, 1, &motion_constants);
    }
    if (pixel_constants) {
      native->PSSetConstantBuffers(MOTION_SLOT, 1, &motion_constants);
    }
  }
  // The deformed meshes' captures write the same tables draw after draw (and the units' records at the frame's end,
  // dispatch after dispatch): NVIDIA's UAV overlap (DLSS: an NVIDIA GPU) keeps the driver from waiting for the GPU to
  // idle before each. nvapi loaded at the first.
  auto& overlap = state.uav_overlap;
  if (!overlap.loaded && (shader.kind == MotionKind::UNIT || shader.kind == MotionKind::DEFORMED)) {
    overlap.loaded = true;
    overlap.begin = reinterpret_cast<decltype(overlap.begin)>(nvapi::Function(0xBA08208A));
    overlap.end = reinterpret_cast<decltype(overlap.end)>(nvapi::Function(0x2216A357));
    if (overlap.begin == nullptr || overlap.end == nullptr) {
      overlap.begin = nullptr;
      overlap.end = nullptr;
    }
    renodx::utils::log::i("[Total War] Object motion: NVIDIA's UAV overlap ", (overlap.begin != nullptr ? "used." : "unavailable."));
  }
  // Records (rigid objects, units): one point per instance (its first vertex) through its record shader's stream output
  // into `records` at `offset`, not rasterized (the game's targets stay bound: a pixel shader writing them cost ~4 ms a
  // frame with a unit of cavalry on screen). The game's stream output back at once: the records' left bound through the
  // game's draws cost ~10 us of GPU time a unit draw.
  const auto stream_records = [&](ID3D11Buffer* records, UINT offset) {
    if (traced) {
      ++census.record_draws;
    }
    ComPtr<ID3D11GeometryShader> drawn_geometry_shader;
    if (soldier_bound) {
      drawn_geometry_shader = (state.soldier.geometry_shader ? state.soldier.geometry_shader : game_geometry_shader);
    } else {
      native->GSGetShader(drawn_geometry_shader.GetAddressOf(), nullptr, nullptr);
    }
    ComPtr<ID3D11Buffer> game_output;
    native->SOGetTargets(1, game_output.GetAddressOf());
    shaders_changed = true;
    native->VSSetShader(objects.record_shaders[index].Get(), nullptr, 0);
    native->GSSetShader(objects.record_outputs[index].Get(), nullptr, 0);
    // A soldier's draw leaves the pixel shader bound: the record's geometry shader has no rasterized stream, so none runs.
    if (!numbered) {
      native->PSSetShader(nullptr, nullptr, 0);
    }
    native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    native->SOSetTargets(1, &records, &offset);
    if constexpr (INDEXED) {
      native->DrawIndexedInstanced(1, arguments.instance_count, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
    } else {
      native->DrawInstanced(1, arguments.instance_count, arguments.first_vertex, arguments.first_instance);
    }
    ID3D11Buffer* output = game_output.Get();
    constexpr UINT APPEND = UINT_MAX;
    native->SOSetTargets(1, &output, &APPEND);
    native->IASetPrimitiveTopology(topology);
    native->GSSetShader(drawn_geometry_shader.Get(), nullptr, 0);
  };
  if (record && by_place) {
    auto& past = objects.past;
    stream_records(past.streamed.Get(), past.count * RIGID_RECORD_BYTES);
    objects.drawn_body = {.mesh = mesh_key, .first_instance = arguments.first_instance, .instances = arguments.instance_count,
                          .record = {.frame = BodyFrame(frame), .first = past.count}};
    past.count += arguments.instance_count;
    past.draws.push_back(mesh_key);
  } else if (record) {
    // Its rows and (mesh key, slot) after the frame's records.
    stream_records(objects.rigid_records.Get(), objects.rigid_record_count * RIGID_RECORD_BYTES);
    objects.rigid_record_count += arguments.instance_count;
    objects.rigid_draws.push_back(mesh_key);
  }
  if (captures) {
    // One point per index on one pixel (no depth, no target): the vertices' world positions and the anchor.
    const std::array<ID3D11UnorderedAccessView*, 4> capture = {objects.deformed_position_uavs[current].Get(),
                                                               objects.anchor_uav.Get(), objects.placement_key_uavs[current].Get(),
                                                               objects.placement_uavs[current].Get()};
    shaders_changed = true;
    native->VSSetShader(objects.record_shaders[index].Get(), nullptr, 0);
    native->PSSetShader(objects.capture_pixel_shader.Get(), nullptr, 0);
    native->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    native->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, static_cast<UINT>(capture.size()), capture.data(), nullptr);
    native->OMSetDepthStencilState(objects.capture_depth_state.Get(), 0);
    native->RSSetState(objects.capture_rasterizer.Get());
    if (overlap.begin != nullptr) {
      overlap.begin(native, 0);
    }
    if constexpr (INDEXED) {
      native->DrawIndexedInstanced(vertex_count, 1, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
    } else {
      native->DrawInstanced(vertex_count, 1, arguments.first_vertex, arguments.first_instance);
    }
    if (overlap.end != nullptr) {
      overlap.end(native);
    }
    // Let go before the anchors are read below: a view of what is bound for writing is refused (and a kept one was let go when the
    // capture bound it), and without its anchor a mesh had no past.
    constexpr std::array<ID3D11UnorderedAccessView*, capture.size()> NO_CAPTURE = {};
    native->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, static_cast<UINT>(NO_CAPTURE.size()), NO_CAPTURE.data(), nullptr);
    native->IASetPrimitiveTopology(topology);
  }
  // t9-t15: last frame's positions, this frame's anchors, last frame's bone keys, entries, pool, placement keys and rows;
  // the ocean's t16-t23: its history.
  // Rigid objects by place: last frame's records and their lists at t14-t16.
  std::array<ID3D11ShaderResourceView*, MOTION_VIEWS> motion_views = {};
  if (by_place) {
    const std::array<ID3D11ShaderResourceView*, 3> past_views = {objects.past.cells.srv.Get(), objects.past.next.srv.Get(),
                                                                 objects.past.sides[objects.past.index ^ 1].kept.srv.Get()};
    std::ranges::copy(past_views, motion_views.begin() + first_view);
  } else if (tabled && !numbered) {
    motion_views = {objects.deformed_position_srvs[last].Get(), objects.anchor_srv.Get(),     objects.bone_key_srvs[last].Get(),
                    objects.bone_entry_srvs[last].Get(),        objects.bone_srvs[last].Get(), objects.placement_key_srvs[last].Get(),
                    objects.placement_srvs[last].Get()};
  }
  if (shader.kind == MotionKind::HISTORY) {
    std::ranges::copy(history_views, motion_views.begin() + first_view);
  }
  if (shader.kind == MotionKind::SPRITE) {
    motion_views[0] = soldiers.passes->keys.srv.Get();
    motion_views[1] = soldiers.passes->moves.srv.Get();
  }
  const bool set_views = captures || !std::ranges::equal(std::span(bound_views).subspan(first_view, view_count), std::span(motion_views).subspan(first_view, view_count));
  if (set_views) {
    native->VSSetShaderResources(DEFORMED_SRV_SLOT + first_view, view_count, motion_views.data() + first_view);
  }
  // Units: their records (placement, bones) for this frame's table. Streamed out where the addon records them at the
  // frame's end (Shaders::unit_records_compute_shader: the draw's soldiers after the frame's records, with the
  // animation texture they read), else written from every pixel of the redraw (the table bound with it, the animation
  // texture at ANIMATION_SRV_SLOT).
  const std::array<ID3D11UnorderedAccessView*, 5> table = {
      objects.placement_key_uavs[current].Get(), objects.placement_uavs[current].Get(), objects.bone_uavs[current].Get(),
      objects.bone_key_uavs[current].Get(), objects.bone_entry_uavs[current].Get()};
  constexpr std::array<ID3D11UnorderedAccessView*, 5> NO_TABLE = {};
  if (unit_table) {
    native->PSSetShaderResources(ANIMATION_SRV_SLOT, 1, &animation_map);
  }
  if (numbered) {
    // The record's shader reads its rows through the bound layout: the game's.
    if (bound_input_layout != game_input_layout) {
      native->IASetInputLayout(game_input_layout.Get());
    }
    // And its one index is the game's.
    if (our_indices_bound) {
      native->IASetIndexBuffer(index_buffer.Get(), index_format, index_offset);
    }
    stream_records(soldiers.records.sides[soldiers.records.index].buffer.Get(), soldiers.draws.back().first_record * soldier_motion::RECORD_BYTES);
  }
  if (unit_stream && animation_map != nullptr
      && objects.unit_record_count + uint64_t{arguments.instance_count} <= UNIT_RECORDS) {
    stream_records(objects.unit_records.Get(), objects.unit_record_count * UNIT_RECORD_BYTES);
    objects.unit_record_draws.push_back({.first = objects.unit_record_count,
                                         .count = arguments.instance_count,
                                         .animation_map = animation_map,
                                         .animation_texture = objects.last_animation_texture});
    objects.unit_record_count += arguments.instance_count;
    objects.unit_record_thread = std::this_thread::get_id();
    unit_records_pending.store(true, std::memory_order_relaxed);
  }
  if (drawn) {
    // The game's draw writes the motion: its in-draw vertex shader, its pixel shader patched, targets 6 and 7 with
    // blending off there (the game's for the rest), the motion constants and tables bound; all left bound for the next
    // moving draw (RestoreBindings puts the game's back before any other).
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> drawn_targets = game_targets;
    if (objects.drawn_face_rtv) {
      drawn_targets[dxbc::FACE_TARGET] = objects.drawn_face_rtv.Get();
    }
    drawn_targets[dxbc::MOTION_TARGET] = objects.drawn_motion_rtv.Get();
    drawn_targets[dxbc::MOTION_DEPTH_TARGET] = objects.drawn_depth_rtv.Get();
    const auto surface_slots = std::span(drawn_targets).subspan(surface_export::FIRST_TARGET, size_t{surface_export::TARGETS});
    if (surface) {
      // Solid: no blending and the depth written, so the last fragment there is the surface; else, or without room, the
      // shader's targets 1 and 2 are unbound (the game's own there would get the surface).
      D3D11_BLEND_DESC blend = {};
      blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
      if (game_blend) {
        game_blend->GetDesc(&blend);
      }
      surface = depth_desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL
                && std::ranges::none_of(surface_slots, [](const auto* target) { return target != nullptr; })
                && std::ranges::all_of(
                    std::span(blend.RenderTarget).first(blend.IndependentBlendEnable ? 1 + size_t{surface_export::TARGETS} : 1),
                    [](const D3D11_RENDER_TARGET_BLEND_DESC& target) {
                      return !target.BlendEnable && target.RenderTargetWriteMask == D3D11_COLOR_WRITE_ENABLE_ALL;
                    });
      auto& own = objects.surface;
      if (const std::array<UINT, 2> size = {texture_desc.Width, texture_desc.Height}; surface && own.size != size) {
        own = {.size = size};
        bool made = true;
        for (size_t target = 0; target < surface_export::TARGETS && made; ++target) {
          made = succeeded(MakeTarget(device, texture_desc, surface_export::FORMATS[target], &own.textures[target], &own.rtvs[target], &own.srvs[target]));
        }
        if (!made) {
          SayFallback(Fallback::SURFACE, "a solid draw's surface could not be kept, Ray Reconstruction gets the ground's there", failure);
          own = {.size = size};
        }
        surface_target_view.store(reinterpret_cast<uint64_t>(own.rtvs[0].Get()), std::memory_order_relaxed);
      }
      surface = surface && (own.cleared || own.frame == frame);
      if (surface) {
        std::ranges::transform(own.rtvs, surface_slots.begin(), [](const auto& rtv) { return rtv.Get(); });
        own.cleared = false;
        own.frame = frame;
      } else {
        std::ranges::fill(surface_slots, nullptr);
      }
    }
    // One that is no final surface is drawn with our vertex shader all the same (its depth test needs the last bits of the draw behind it), and leaves
    // DRAWN_SLOTS as they are (as surface_targets.hpp's own states).
    census.no_depth += (traced && !final_surface ? 1u : 0u);
    auto drawn_blend = std::ranges::find_if(objects.drawn_blend_states, [&](const auto& entry) {
      return entry.game.Get() == game_blend && entry.final_surface == final_surface;
    });
    if (drawn_blend == objects.drawn_blend_states.end()) {
      D3D11_BLEND_DESC desc = {};
      desc.RenderTarget[0] = {.SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO, .BlendOp = D3D11_BLEND_OP_ADD,
                              .SrcBlendAlpha = D3D11_BLEND_ONE, .DestBlendAlpha = D3D11_BLEND_ZERO,
                              .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
      if (game_blend) {
        game_blend->GetDesc(&desc);
      }
      if (!desc.IndependentBlendEnable) {
        std::fill(std::begin(desc.RenderTarget) + 1, std::end(desc.RenderTarget), desc.RenderTarget[0]);
        desc.IndependentBlendEnable = TRUE;
      }
      for (const uint32_t target : DRAWN_SLOTS) {
        desc.RenderTarget[target] = {.BlendEnable = FALSE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO,
                                     .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                                     .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                                     .RenderTargetWriteMask = static_cast<UINT8>(final_surface ? D3D11_COLOR_WRITE_ENABLE_ALL : 0)};
      }
      ComPtr<ID3D11BlendState> blend_state;
      if (const HRESULT result = device->CreateBlendState(&desc, blend_state.GetAddressOf()); FAILED(result)) {
        SayFallback(Fallback::BLEND, "an in-draw blend state could not be made, those draws with the game's", result);
        blend_state = game_blend;
      }
      if (objects.drawn_blend_states.size() >= 256) {
        objects.drawn_blend_states.clear();
      }
      drawn_blend = objects.drawn_blend_states.insert(objects.drawn_blend_states.end(),
                                                         DeviceObjects::DrawnBlend{.game = game_blend, .final_surface = final_surface, .ours = std::move(blend_state)});
    }
    // Still bound when kept, or where what stands left them (but after the captures, which unbind them).
    const bool still_bound = (kept_targets ? std::ranges::equal(surface_slots, state.in_draw.surface_slots)
                                           : standing_there && std::ranges::equal(surface_slots, std::span(game_targets).subspan(surface_export::FIRST_TARGET, size_t{surface_export::TARGETS})));
    if (captures || !still_bound) {
      native->OMSetRenderTargets(static_cast<UINT>(drawn_targets.size()), drawn_targets.data(), depth_stencil);
    }
    if (objects.drawn_face_rtv && (face_rows || captures || !still_bound)) {
      BindFaceRows(native, face_rows, frame);
    }
    if (bound_blend != drawn_blend->ours) {
      native->OMSetBlendState(drawn_blend->ours.Get(), blend_factor.data(), sample_mask);
    }
    if (captures) {
      native->OMSetDepthStencilState(game_depth_state.Get(), stencil_reference);
      native->RSSetState(game_rasterizer.Get());
    }
    if (shaders_changed || bound_vertex_shader.Get() != drawn_vertex_shader) {
      native->VSSetShader(drawn_vertex_shader, nullptr, 0);
    }
    if ((shaders_changed && !numbered) || bound_pixel_shader.Get() != drawn_pixel_shader) {
      native->PSSetShader(drawn_pixel_shader, nullptr, 0);
    }
    auto& keep = state.in_draw;
    if (fetch != nullptr) {
      auto& buffers = soldiers.fetch;
      ID3D11InputLayout* const layout = (order ? soldiers.shaders->order_layout : soldiers.shaders->fetch_layout).Get();
      // The third, vertex_fetch::ORDER_SLOT's, with `order` alone.
      const std::array<ID3D11Buffer*, 3> numbers = {buffers.numbers.Get(), buffers.numbers.Get(), (order ? order->order.Get() : nullptr)};
      const std::array<UINT, 3> number_offsets = {fetch_offsets[0], fetch_offsets[1], (order ? order->order_offset : 0)};
      constexpr std::array<UINT, 3> STRIDES = {vertex_fetch::NUMBER_BYTES, vertex_fetch::NUMBER_BYTES, vertex_fetch::NUMBER_BYTES};
      native->IASetInputLayout(layout);
      native->IASetVertexBuffers(vertex_fetch::FIRST_VERTEX_SLOT, (order ? 3u : 2u), numbers.data(), STRIDES.data(), number_offsets.data());
      if (!known_fetch_views || buffers.bound != fetch_views) {
        native->VSSetShaderResources(vertex_fetch::RAW_VERTICES, static_cast<UINT>(fetch_views.size()), fetch_views.data());
        buffers.bound = fetch_views;
      }
      kept_fetch_views.store(true, std::memory_order_relaxed);
      keep.input_layout = game_input_layout;
      keep.our_input_layout = layout;
      vertex_fetch::number_layout.store(layout, std::memory_order_relaxed);
      vertex_fetch::replaced_layout.store(game_input_layout.Get(), std::memory_order_relaxed);
    } else if (numbered) {
      keep.input_layout.Reset();
      keep.our_input_layout.Reset();
    }
    if (order) {
      native->IASetIndexBuffer(order->indices.Get(), DXGI_FORMAT_R32_UINT, order->index_offset);
      keep.index_buffer = index_buffer;
      keep.our_index_buffer = order->indices;
      keep.index_format = index_format;
      keep.index_offset = index_offset;
      vertex_fetch::replaced_indices.store(index_buffer.Get(), std::memory_order_relaxed);
      vertex_fetch::replaced_index_format.store(index_format, std::memory_order_relaxed);
      vertex_fetch::replaced_index_offset.store(index_offset, std::memory_order_relaxed);
      vertex_fetch::order_indices.store(order->indices.Get(), std::memory_order_relaxed);
    } else if (numbered && keep.our_index_buffer) {
      ForgetIndexBuffer();  // the game's came back before the record
    }
    keep.vertex_shader = game_vertex_shader;
    keep.our_vertex_shader = drawn_vertex_shader;
    keep.pixel_shader = game_pixel_shader;
    keep.our_pixel_shader = drawn_pixel_shader;
    keep.blend = game_blend;
    keep.our_blend = drawn_blend->ours;
    keep.vs_constants = game_vs_constants;
    keep.our_vs_constants = motion_constants;
    keep.our_vs_first = (ring ? objects.ring_first : 0u);
    keep.our_vs_count = (ring ? MOTION_RING_SLOT_CONSTANTS : 0u);
    keep.vs_camera = game_vs_camera;
    keep.our_vs_camera = last_camera;
    keep.camera = camera;
    if (!views_known || set_views) {
      for (UINT slot = first_view; slot < first_view + view_count; ++slot) {
        keep.motion_views[slot] = game_motion_views[slot];
        keep.our_views[slot] = motion_views[slot];
      }
    }
    for (size_t slot = 0; slot < game_targets.size(); ++slot) {
      keep.targets[slot] = game_targets[slot];
    }
    keep.depth_stencil = depth_stencil;
    keep.depth_desc = texture_desc;
    std::ranges::copy(surface_slots, keep.surface_slots.begin());
    keep.standing = StandingDraws() && objects.targets_made_frame != frame && objects.last_depth_texture == scene_depth.load(std::memory_order_relaxed);
    targets_kept.store(true, std::memory_order_relaxed);
    bindings_kept.store(true, std::memory_order_relaxed);
    // Known from here on (kept_views): the buffers as set or seen, the views as seen (set now: the next draw's Get sees them).
    kept_views.store((set_views ? (known_views & ~view_slots) : (known_views | view_slots)) | (animation_map != nullptr ? 1u : 0u),
                     std::memory_order_relaxed);
    kept_buffers.store(1u | (has_word ? (1u << CAMERA_SLOT) : 0u) | (soldier_bound ? (1u << RECORD_SLOT) : 0u) | (1u << MOTION_SLOT),
                       std::memory_order_relaxed);
  } else if (layer) {
    if (pass->begin(native, {.kind = *layer, .depth = depth_stencil, .depth_texture = texture_desc, .depth_state = game_depth_state.Get(), .stencil_reference = stencil_reference})) {
      native->VSSetShader(drawn_vertex_shader, nullptr, 0);
      frame_history::DrawAgain(native, arguments);
      pass->end(native);
    }
  } else if (redraw) {
    census.equal_redraws += (traced && depth_desc.DepthFunc == D3D11_COMPARISON_EQUAL ? 1u : 0u);
    ID3D11RenderTargetView* motion_target = objects.motion_rtv.Get();
    native->VSSetShader(objects.motion_shaders[index].Get(), nullptr, 0);
    native->PSSetShader(pixel_shader, nullptr, 0);
    if (unit_table) {
      native->OMSetRenderTargetsAndUnorderedAccessViews(1, &motion_target, depth_stencil, 1, static_cast<UINT>(table.size()),
                                                        table.data(), nullptr);
    } else {
      native->OMSetRenderTargets(1, &motion_target, depth_stencil);
    }
    native->OMSetDepthStencilState(motion_depth_state, 0);
    native->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    native->RSSetState(motion_rasterizer);
    if constexpr (INDEXED) {
      native->DrawIndexedInstanced(vertex_count, arguments.instance_count, arguments.first_index, arguments.vertex_offset,
                                   arguments.first_instance);
    } else {
      native->DrawInstanced(vertex_count, arguments.instance_count, arguments.first_vertex, arguments.first_instance);
    }
    if (unit_table) {
      native->OMSetRenderTargetsAndUnorderedAccessViews(D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL, nullptr, nullptr, 1,
                                                        static_cast<UINT>(NO_TABLE.size()), NO_TABLE.data(), nullptr);
    }
  }
  // The game's bindings back, but for the in-draw's (left bound).
  if (unit_table) {
    ID3D11ShaderResourceView* game_animation = game_animation_view.Get();
    native->PSSetShaderResources(ANIMATION_SRV_SLOT, 1, &game_animation);
  }
  if (!drawn && (redraw || shader.kind == MotionKind::DEFORMED)) {
    restore_output();
    native->OMSetDepthStencilState(game_depth_state.Get(), stencil_reference);
    native->OMSetBlendState(game_blend, blend_factor.data(), sample_mask);
    native->RSSetState(game_rasterizer.Get());
  }
  if (!drawn && view_count != 0) {
    std::array<ID3D11ShaderResourceView*, MOTION_VIEWS> views = {};
    for (UINT slot = first_view; slot < first_view + view_count; ++slot) {
      views[slot] = game_motion_views[slot];
    }
    native->VSSetShaderResources(DEFORMED_SRV_SLOT + first_view, view_count, views.data() + first_view);
  }
  if (!drawn) {
    native->VSSetShader(game_vertex_shader, nullptr, 0);
    native->PSSetShader(game_pixel_shader, nullptr, 0);
    ID3D11Buffer* vs_constants = game_vs_constants;
    native->VSSetConstantBuffers(MOTION_SLOT, 1, &vs_constants);
  }
  if (layer) {
    native->VSSetConstantBuffers(CAMERA_SLOT, 1, &game_vs_camera);
  }
  if (pixel_constants) {
    ID3D11Buffer* ps_constants = game_ps_constants.Get();
    native->PSSetConstantBuffers(MOTION_SLOT, 1, &ps_constants);
  }
  if (!views_known) {
    for (auto* view : bound_views) {
      if (view != nullptr) {
        view->Release();
      }
    }
  }
  if (numbered) {
    state.soldier = {};  // the next draw's own
  }
  release_targets();
  return drawn;
}

// After a moving draw that did not write its motion: drawn again with it.
template <typename Context>
void RedrawObjectMotion(Context& command, const void*) {
  DrawObjectMotion(command, nullptr);
}

// A moving draw: its motion written by the draw itself where it can (its bindings set now, left bound for the next
// moving draw), else drawn again after it (the game's bindings back first).
constexpr auto OnMovingDraw = []<typename T, typename Context>(
                                  Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    bool draw_again = false;
    if (active.load(std::memory_order_relaxed) && DrawObjectMotion(command, &draw_again)) return {};
    if (targets_kept.load(std::memory_order_relaxed) || bindings_kept.load(std::memory_order_relaxed)) {
      if (auto* native = NativeContext(command.cmd_list); native != nullptr) {
        RestoreBindings(native);
      }
    }
    if (!draw_again) return {};
    // With the word it is a layer: behind the rays' capture of the same draw (a post callback), which tells whether they have it.
    if (by_past.load(std::memory_order_relaxed)) return {.finalize_callback = RedrawObjectMotion<Context>};
    return {.post_callback = RedrawObjectMotion<Context>};
  }
};

// Any draw: the game's bindings back first where in-draw motion draws left theirs bound, but for a moving draw (which
// keeps them or puts them back itself, OnMovingDraw). And undrawn_depth's end: a draw over that depth which writes it, or
// can write the objects' motion (a moving one; one of surface_targets.hpp's while their targets are bound or due).
constexpr auto OnAnyDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const bool kept = targets_kept.load(std::memory_order_relaxed) || bindings_kept.load(std::memory_order_relaxed);
  const auto* const undrawn = undrawn_depth.load(std::memory_order_relaxed);
  if (!kept && undrawn == nullptr) return {};
  auto* native = NativeContext(command.cmd_list);
  if (native == nullptr) return {};
  const auto moving = [&command] {
    using Arguments = typename Context::ArgumentType;
    if constexpr (std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                  || std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
      const uint32_t hash = renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::vertex_shader);
      return std::ranges::any_of(state.shaders.shaders, [hash](const MotionShader& shader) { return shader.hash == hash; });
    } else {
      return false;
    }
  };
  if (kept && !moving()) {
    RestoreBindings(native);
  }
  if (undrawn == nullptr) return {};
  if (native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    ComPtr<ID3D11DepthStencilView> depth_view;
    native->OMGetRenderTargets(0, nullptr, depth_view.GetAddressOf());
    if (!depth_view) return {};
    ComPtr<ID3D11Resource> depth;
    depth_view->GetResource(depth.GetAddressOf());
    if (depth.Get() != undrawn) return {};
    ComPtr<ID3D11DepthStencilState> depth_state;
    UINT stencil_reference = 0;
    native->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil_reference);
    D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};  // no state: D3D11's default
    if (depth_state) {
      depth_state->GetDesc(&depth_desc);
    }
    const bool standing = standing_bound.load(std::memory_order_relaxed) || standing_due.load(std::memory_order_relaxed);
    if ((!depth_desc.DepthEnable || depth_desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ZERO) && !moving()
        && !(standing && drawn_surface::Listed(renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader)))) {
      return {};
    }
  }
  undrawn_depth.store(nullptr, std::memory_order_relaxed);
  return {};
};

// Another list's draws run now: OnAnyDraw saw them when they were recorded.
inline void OnExecuteList(reshade::api::command_list*, reshade::api::command_list*) {
  undrawn_depth.store(nullptr, std::memory_order_relaxed);
}

// A draw of what stands while its targets are due.
constexpr auto OnStandingDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!standing_due.load(std::memory_order_relaxed)
      || !drawn_surface::Listed(renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader))) {
    return {};
  }
  if (auto* native = NativeContext(command.cmd_list); native != nullptr && native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    BindStandingTargets(native);
  }
  return {};
};

// The game binds targets: kept ones are gone with it; targets 5 to 7 bound back (a set it read while they were kept)
// are dropped (the rest as bound: the swap chain module's upgrades).
inline void OnBindRenderTargets(reshade::api::command_list* cmd_list, uint32_t count, const reshade::api::resource_view* targets,
                                reshade::api::resource_view depth) {
  auto* native = NativeContext(cmd_list);
  if (native == nullptr) return;
  CountFaceRows(native);
  targets_kept.store(false, std::memory_order_relaxed);
  standing_bound.store(false, std::memory_order_relaxed);
  standing_due.store(StandingDraws() && IsSceneDepth(reinterpret_cast<ID3D11DepthStencilView*>(depth.handle)), std::memory_order_relaxed);
  kept_views.store(0, std::memory_order_relaxed);  // a target leaves the vertex shader's views
  if (targets == nullptr || std::ranges::none_of(DRAWN_SLOTS, [&](uint32_t slot) { return slot < count && DrawnTargetView(targets[slot].handle, slot); })) return;
  std::array<ID3D11RenderTargetView*, DRAWN_SLOTS[0]> bound = {};
  ComPtr<ID3D11DepthStencilView> bound_depth;
  native->OMGetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), bound_depth.GetAddressOf());
  if (const auto surface = bound[surface_export::FIRST_TARGET];
      surface != nullptr && reinterpret_cast<uint64_t>(surface) == surface_target_view.load(std::memory_order_relaxed)) {
    for (auto*& target : std::span(bound).subspan(surface_export::FIRST_TARGET, size_t{surface_export::TARGETS})) {
      target->Release();
      target = nullptr;
    }
  }
  native->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), bound_depth.Get());
  for (auto* target : bound) {
    if (target != nullptr) {
      target->Release();
    }
  }
}

// The game binds views or buffers (any context: a deferred one's cost only a Get): the vertex stage's slots among them are
// read again; with views for writing (any stage) every view is.
inline void OnPushDescriptors(reshade::api::command_list*, reshade::api::shader_stage stages, reshade::api::pipeline_layout, uint32_t,
                              const reshade::api::descriptor_table_update& update) {
  if (update.type == reshade::api::descriptor_type::unordered_access_view) {
    kept_views.store(0, std::memory_order_relaxed);
    kept_fetch_views.store(false, std::memory_order_relaxed);
    return;
  }
  const bool views = update.type == reshade::api::descriptor_type::shader_resource_view;
  if (views && (stages & reshade::api::shader_stage::vertex) != 0 && uint64_t{update.binding} + update.count > vertex_fetch::RAW_VERTICES) {
    kept_fetch_views.store(false, std::memory_order_relaxed);
  }
  if ((stages & reshade::api::shader_stage::vertex) == 0 || (!views && update.type != reshade::api::descriptor_type::constant_buffer)
      || update.binding >= 32u) {
    return;
  }
  const uint32_t slots = (update.count >= 32u ? UINT32_MAX : ((1u << update.count) - 1u)) << update.binding;
  auto& known = (views ? kept_views : kept_buffers);
  if ((known.load(std::memory_order_relaxed) & slots) != 0) {
    known.fetch_and(~slots, std::memory_order_relaxed);
  }
}

// Effects drawn between two moving draws (another add-on's render_effects or render_technique): ReShade then sets the game's
// state back natively, no event after it, and the vertex shader's buffers without D3D11.1's offsets.
inline void OnFinishEffects(reshade::api::effect_runtime*, reshade::api::command_list*, reshade::api::resource_view, reshade::api::resource_view) {
  ForgetKeptSlots();
}

// The game's pixel shaders as it creates them: kept where one can follow an in-draw vertex shader (its inputs, but
// system values, among that shader's outputs: same semantic, register, components within). With Shaders::soldiers its soldiers'
// vertex shaders too.
inline void OnInitPipeline(renodx::utils::pipeline::PipelineInfo* info, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects) {
  for (uint32_t subobject = 0; subobject < subobject_count; ++subobject) {
    const bool vertex_shader = subobjects[subobject].type == reshade::api::pipeline_subobject_type::vertex_shader;
    if (!vertex_shader && subobjects[subobject].type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobjects[subobject].data);
    if (desc == nullptr || desc->code == nullptr) continue;
    // Without the surface of a standing draw: a moving one's is written by its own patch.
    const std::span<const uint8_t> code = drawn_surface::CodeBefore({static_cast<const uint8_t*>(desc->code), desc->code_size});
    const auto details = std::ranges::find(info->shader_details, subobject, &renodx::utils::pipeline::PipelineShaderHashEntry::subobject_index);
    if (vertex_shader) {
      // The host's shaders, read without the lock: written at attach and detach alone.
      if (!state.shaders.soldiers) continue;
      if (details == info->shader_details.end()
          || std::ranges::none_of(state.shaders.shaders, [&](const MotionShader& shader) { return shader.kind == MotionKind::UNIT && shader.hash == details->shader_hash; })) {
        continue;
      }
      const std::unique_lock lock(pixel_shaders.mutex);
      pixel_shaders.soldier_codes.try_emplace(details->shader_hash, code.begin(), code.end());
      continue;
    }
    const dxbc::Program program = dxbc::Read(code);
    if (program.tokens.empty()) continue;
    std::vector<std::pair<dxbc::SignatureElement, uint32_t>> inputs;
    dxbc::SignatureElement unused;
    dxbc::FindSignatureElement(code, program, "ISGN", [&](const dxbc::SignatureElement& element, uint32_t reg) {
      if (element.system_value == 0) {
        inputs.emplace_back(element, reg);
      }
      return false;
    }, &unused);
    const auto same_name = [](std::string_view a, std::string_view b) {
      return std::ranges::equal(a, b, [](char x, char y) { return (x | 0x20) == (y | 0x20); });
    };
    GamePixelShader replaced;  // a stale entry of the handle: its patched copies released after the lock
    const std::unique_lock lock(pixel_shaders.mutex);
    const bool follows = std::ranges::any_of(pixel_shaders.draw_signatures, [&](const DrawSignature& signature) {
      return signature.motion_register != 0 && std::ranges::all_of(inputs, [&](const auto& input) {
               const auto& [element, reg] = input;
               return std::ranges::any_of(signature.outputs, [&](const DrawOutput& output) {
                 return output.index == element.index && output.reg == reg && (element.mask & ~output.mask) == 0
                        && same_name(output.name, element.name);
               });
             });
    });
    if (follows) {
      // The record knows the game's own bytes; Fog Strength goes on this copy too, behind the surface: the share of the fog kept there has it.
      const auto games = fog_layers::CodeBefore(code);
      const auto* row = surface_export::ExportRow(games);
      replaced = std::exchange(pixel_shaders.shaders[info->pipeline.handle],
                               GamePixelShader{.hash = (details != info->shader_details.end() ? details->shader_hash : 0u),
                                               .code = {code.begin(), code.end()},
                                               .surface_code = (row != nullptr ? fog_layers::Patch(surface_export::AddTargets(games, *row)) : std::vector<uint8_t>{})});
      pixel_shaders.generation.fetch_add(1, std::memory_order_release);
    }
  }
}

// The game's input layouts: where a soldier's vertex has its place, bones and weights (POSITION0 to 2, all in slot 0), kept by
// their handle where they are of the kinds the passes read. A layout made at the address of one that went replaces it.
inline void OnInitInputLayout(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                              const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::input_layout) continue;
    std::array<UINT, 3> offsets = {};
    uint32_t found = 0;
    std::optional<UINT> card_place;
    UINT card_frame = UINT_MAX;
    std::array<UINT, D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT> next_offsets = {};  // D3D11_APPEND_ALIGNED_ELEMENT's
    soldier_motion::InputLayout said;
    for (const auto& element : std::span(static_cast<const reshade::api::input_element*>(subobject.data), subobject.count)) {
      if (element.buffer_binding >= next_offsets.size()) continue;
      const UINT offset = vertex_fetch::ElementOffset(element.offset, reshade::api::format_row_pitch(element.format, 1), &next_offsets[element.buffer_binding]);
      auto& kept = said.elements.emplace_back(soldier_motion::InputLayout::Element{.name = (element.semantic != nullptr ? element.semantic : ""),
                                                                                   .index = element.semantic_index,
                                                                                   .format = static_cast<DXGI_FORMAT>(element.format),
                                                                                   .slot = element.buffer_binding,
                                                                                   .offset = offset,
                                                                                   .step = element.instance_step_rate});
      std::ranges::transform(kept.name, kept.name.begin(), [](char letter) { return (letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 0x20) : letter); });
      if (element.buffer_binding != 0) continue;
      if (element.semantic == nullptr || _stricmp(element.semantic, "POSITION") != 0 || element.semantic_index >= offsets.size()) continue;
      if (element.semantic_index == 0 && element.format == reshade::api::format::r32g32b32a32_float) {
        card_place = offset;
      } else if (element.semantic_index == 1 && element.format == reshade::api::format::r16g16b16a16_float) {
        card_frame = offset;
      }
      const auto format = (element.semantic_index == 0 ? reshade::api::format::r16g16b16a16_float : reshade::api::format::b8g8r8a8_unorm);
      if (element.format != format || element.instance_step_rate != 0) continue;
      offsets[element.semantic_index] = offset;
      found |= 1u << element.semantic_index;
    }
    const std::unique_lock lock(pixel_shaders.mutex);
    if (card_place) {
      pixel_shaders.card_layouts.insert_or_assign(pipeline.handle, std::array{*card_place, card_frame});
    } else {
      pixel_shaders.card_layouts.erase(pipeline.handle);
    }
    if (found == 0b111u) {
      auto same = std::ranges::find_if(pixel_shaders.said_layouts, [&said](const auto& known) { return known->elements == said.elements; });
      if (same == pixel_shaders.said_layouts.end()) {
        same = pixel_shaders.said_layouts.insert(same, std::make_shared<const soldier_motion::InputLayout>(std::move(said)));
      }
      pixel_shaders.soldier_layouts.insert_or_assign(
          pipeline.handle, PixelShaders::SoldierLayout{.vertex = {.position = offsets[0], .bones = offsets[1], .weights = offsets[2]}, .said = *same});
    } else {
      pixel_shaders.soldier_layouts.erase(pipeline.handle);
    }
  }
}

// The game's device: its meshes are made readable for the passes (the game makes a first one and drops it: the last counts).
inline void OnInitDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  // [OURS OP-142: which form on which card] The soldiers' shaders read their vertices themselves on NVIDIA's cards and where provoking_index.hpp numbers their
  // triangles (its indices need it) alone: Donut does it on every card, but on AMD's and Intel's neither the last bit nor the speed was measured yet.
  dlaa_bridge::ReadGpuVendor(native);
  D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
  const bool dynamic_views = SUCCEEDED(native->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options))) && options.MapNoOverwriteOnDynamicBufferSRV != FALSE;
  if (dlaa_bridge::OnNvidia() && !dynamic_views) {
    renodx::utils::log::i("[Total War] Fast Soldier Vertices: off, this driver gives no views of buffers written on.");
  }
  const bool provoking = WantsProvoking(dlaa_bridge::ReadGpu(native));
  if (provoking) {
    provoking_index::Listen(true);  // before the game loads: its writes on deferred contexts. Never off for another device's start: ranges may stand
  }
  soldier_motion::HookMeshBuffers(native, (dlaa_bridge::OnNvidia() || provoking) && dynamic_views);
}

inline void OnDestroyPipeline(const renodx::utils::pipeline::PipelineInfo& info) {
  // Its patched copies released after the lock (a release can raise this callback again).
  decltype(pixel_shaders.shaders)::node_type erased;
  {
    const std::unique_lock lock(pixel_shaders.mutex);
    erased = pixel_shaders.shaders.extract(info.pipeline.handle);
    if (!erased.empty()) {
      pixel_shaders.generation.fetch_add(1, std::memory_order_release);
    }
  }
}

// The units' records not yet recorded (streamed out by their draws) into this frame's table and bone pool
// (motion_unit_records.cs: u1-u5 as motion_unit_records.hlsli), consecutive draws on one animation texture in one dispatch
// (its bones as they are now), those whose texture the game wrote since their draw (stale) without bones, under NVIDIA's
// UAV overlap. The caller holds the lock and keeps the game's compute bindings.
inline void RecordUnits(ID3D11DeviceContext* native) {
  auto& objects = state.objects;
  const auto& draws = objects.unit_record_draws;
  unit_records_pending.store(false, std::memory_order_relaxed);
  if (objects.unit_record_draws_recorded >= draws.size()) return;
  const size_t current = objects.placement_index;
  const uint32_t campaign = frame_history::PlacementWord(frame_history::campaign_figure_metre);
  const std::array<ID3D11UnorderedAccessView*, 6> unit_outputs = {
      nullptr, objects.placement_key_uavs[current].Get(), objects.placement_uavs[current].Get(), objects.bone_uavs[current].Get(),
      objects.bone_key_uavs[current].Get(), objects.bone_entry_uavs[current].Get()};
  ID3D11Buffer* unit_constants = objects.unit_record_constants.Get();
  ID3D11ShaderResourceView* unit_records = objects.unit_records_srv.Get();
  native->CSSetShader(objects.unit_records_compute.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, 1, &unit_constants);
  native->CSSetShaderResources(0, 1, &unit_records);
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(unit_outputs.size()), unit_outputs.data(), nullptr);
  const auto& overlap = state.uav_overlap;
  if (overlap.begin != nullptr) {
    overlap.begin(native, 0);
  }
  for (size_t first = objects.unit_record_draws_recorded; first < draws.size();) {
    size_t next = first + 1;
    UINT count = draws[first].count;
    while (next < draws.size() && draws[next].animation_map == draws[first].animation_map && draws[next].stale == draws[first].stale
           && draws[next].first == draws[first].first + count) {
      count += draws[next].count;
      ++next;
    }
    const std::array<uint32_t, 4> range = {draws[first].first, count, campaign, (draws[first].stale ? 1u : 0u)};
    native->UpdateSubresource(unit_constants, 0, nullptr, range.data(), 0, 0);
    ID3D11ShaderResourceView* animation_map = draws[first].animation_map.Get();
    native->CSSetShaderResources(ANIMATION_SRV_SLOT, 1, &animation_map);
    native->Dispatch((count + 63) / 64, 1, 1);
    first = next;
  }
  if (overlap.end != nullptr) {
    overlap.end(native);
  }
  constexpr std::array<ID3D11UnorderedAccessView*, 6> NO_UNIT_OUTPUTS = {};
  native->CSSetUnorderedAccessViews(0, static_cast<UINT>(NO_UNIT_OUTPUTS.size()), NO_UNIT_OUTPUTS.data(), nullptr);
  objects.unit_record_draws_recorded = draws.size();
}

// The game writes a texture (after its Map, before its UpdateSubresource; any thread): where it is one of this frame's
// animation pages, it holds other soldiers' bones from now on. Its next draws take a new key, and its draws' records not
// yet recorded (FlushUnitRecords did not run before the write) record their placements without bones: this frame's pose
// at last frame's place next frame, never another soldier's. A page of the soldiers' draws with numbers, of whatever frame:
// its next draw copies it.
inline void OnTextureWritten(uint64_t resource) {
  auto* texture = reinterpret_cast<ID3D11Resource*>(resource);
  if (texture == nullptr) return;
  {
    const std::shared_lock lock(state.mutex);
    if (std::ranges::find(state.objects.animation_textures, texture) == state.objects.animation_textures.end()
        && std::ranges::none_of(state.objects.soldiers.pages.pages, [texture](const auto& page) { return page.texture.Get() == texture; })) {
      return;
    }
  }
  const std::unique_lock lock(state.mutex);
  auto& objects = state.objects;
  soldier_motion::NotePageWritten(texture, &objects.soldiers.pages);
  if (objects.last_animation_texture == texture) {
    objects.last_animation_map.Reset();
    objects.last_animation_texture = nullptr;
  }
  const auto page = std::ranges::find(objects.animation_textures, texture);
  if (page == objects.animation_textures.end()) return;
  *page = nullptr;
  uint32_t stale = 0;
  for (auto& draw : objects.unit_record_draws | std::views::drop(objects.unit_record_draws_recorded)) {
    if (draw.animation_texture == texture && !draw.stale) {
      draw.stale = true;
      ++stale;
    }
  }
  if (frame_trace::Tracing()) {
    frame_trace::Mark(std::format("object motion: an animation page written again, {} unit draws' records without bones", stale));
  }
}

inline void OnMapTextureRegion(reshade::api::device* device, reshade::api::resource resource, uint32_t, const reshade::api::subresource_box*,
                               reshade::api::map_access access, reshade::api::subresource_data*) {
  reflex::internal::OnFrameCall(device);
  if (access == reshade::api::map_access::read_only) return;
  OnTextureWritten(resource.handle);
}

inline bool OnUpdateTextureRegion(reshade::api::device* device, const reshade::api::subresource_data&, reshade::api::resource resource, uint32_t,
                                  const reshade::api::subresource_box*) {
  reflex::internal::OnFrameCall(device);
  OnTextureWritten(resource.handle);
  return false;
}

}  // namespace internal

// Whether the host draws motion now, and whether its shaders say what is known (Shaders::past_compute_shader).
inline bool Active() { return internal::active.load(std::memory_order_relaxed); }
inline bool KnowsPast() { return internal::by_past.load(std::memory_order_relaxed); }

// Fast Soldier Vertices (R-2603): the soldiers' vertex shaders read their vertices themselves (vertex_fetch.hpp), on NVIDIA's cards.
inline void SetFetchVertices(bool fetch) { internal::fetch_vertices.store(fetch, std::memory_order_relaxed); }

// The game's input layout and index buffer back behind a soldier's draw, his shader still bound: before a draw of another feature's own vertex shader
// for that layout (rt_core.hpp Host::game_input_layout).
inline void RestoreInputLayout(ID3D11DeviceContext* native) {
  if (!internal::bindings_kept.load(std::memory_order_relaxed)) return;
  const std::shared_lock lock(internal::state.mutex);
  const auto& kept = internal::state.in_draw;
  if (!kept.our_input_layout) return;
  ComPtr<ID3D11InputLayout> bound;
  native->IAGetInputLayout(bound.GetAddressOf());
  if (bound == kept.our_input_layout) {
    native->IASetInputLayout(kept.input_layout.Get());
  }
  if (kept.our_index_buffer) {
    internal::RestoreIndexBuffer(native);
  }
}

// The game's soldier vertex shader `hash` as the game made it; empty: not made yet.
inline std::vector<uint8_t> SoldierCode(uint32_t hash) {
  const std::shared_lock lock(internal::pixel_shaders.mutex);
  const auto code = internal::pixel_shaders.soldier_codes.find(hash);
  return (code != internal::pixel_shaders.soldier_codes.end() ? code->second : std::vector<uint8_t>());
}

// The host draws motion from now on (true) or not. Turned off, the last draw's depth view (the game's, held) is let go:
// a host that keeps the motion objects meanwhile (Shogun 2) would keep an old depth alive after a resolution change.
inline void SetActive(bool active) {
  // A present may bind anything natively: every slot is read again (internal::kept_views).
  internal::ForgetKeptSlots();
  if (!internal::active.exchange(active, std::memory_order_relaxed) || active) return;
  ComPtr<ID3D11DepthStencilView> released;  // after the lock
  const std::unique_lock lock(internal::state.mutex);
  auto& objects = internal::state.objects;
  released = std::move(objects.last_depth_view);
  objects.last_depth_texture = nullptr;
  objects.last_depth_texture_desc = {};
}

// The scene's depth as the host knows it (null: none yet), held until another: what stands writes its surface beside this one alone (the
// game has a second depth of its size). Any time on the immediate context's thread.
inline void NoteSceneDepth(ID3D11Texture2D* texture) {
  if (internal::scene_depth.load(std::memory_order_relaxed) == texture) return;
  ComPtr<ID3D11Texture2D> released;  // after the lock
  const std::unique_lock lock(internal::state.mutex);
  released = std::exchange(internal::state.scene_depth, texture);
  internal::scene_depth.store(texture, std::memory_order_relaxed);
}

// Every present, on the immediate context's thread: the in-draw draws of surface_export.hpp's shaders write their surface too
// from now on (true; what the last frame drew is cleared here, long before the next one's first), or as the others (their
// targets' memory back).
inline void SetSurfaceTargets(bool wanted) {
  const bool changed = internal::surface_targets.exchange(wanted, std::memory_order_relaxed) != wanted;
  if (changed) {
    const std::unique_lock pixel_lock(internal::pixel_shaders.mutex);
    internal::pixel_shaders.generation.fetch_add(1, std::memory_order_release);  // the last look-up is of the other version
  }
  if (!wanted && !changed) return;
  const std::unique_lock lock(internal::state.mutex);
  auto& own = internal::state.objects.surface;
  if (!wanted) {
    own = {};
  } else if (const auto& depth = own.rtvs[surface_export::DRAWN]; depth && !own.cleared) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> native;
    depth->GetDevice(device.GetAddressOf());
    device->GetImmediateContext(native.GetAddressOf());
    constexpr std::array<float, 4> NOT_DRAWN = {surface_export::NOT_DRAWN};
    native->ClearRenderTargetView(depth.Get(), NOT_DRAWN.data());
    own.cleared = true;
  }
}

// Every present, on the immediate context's thread, after the frame's last reader: what its moving draws wrote is cleared
// here, long before the next frame's first one (DeviceObjects::Surface: a clear right before a draw loses tiles of it), and the
// game's meshes its soldiers' draws held are let go.
inline void ClearMotionTargets() {
  std::unique_lock lock(internal::state.mutex);
  auto& objects = internal::state.objects;
  if (!objects.device) return;
  ComPtr<ID3D11DeviceContext> native;
  objects.device->GetImmediateContext(native.GetAddressOf());
  // The game's vertex buffers are held by no slot and no view of ours while no soldier draws from them.
  auto& fetch = objects.soldiers.fetch;
  constexpr UINT FRAMES_TO_COUNT = 600;
  if (fetch.frames == FRAMES_TO_COUNT && fetch.draws != 0) {
    renodx::utils::log::i("[Total War] Fast Soldier Vertices: ", fetch.fetched, " of ", fetch.draws, " soldiers' draws of this frame.");
    ++fetch.frames;
  }
  fetch.draws = 0;
  fetch.fetched = 0;
  if (std::ranges::any_of(fetch.bound, [](const auto* view) { return view != nullptr; })) {
    fetch.bound = {};
    internal::kept_fetch_views.store(false, std::memory_order_relaxed);
    native->VSSetShaderResources(vertex_fetch::RAW_VERTICES, static_cast<UINT>(fetch.bound.size()), fetch.bound.data());
  }
  if (!fetch.buffers.empty()) {
    ++fetch.presents;
    std::erase_if(fetch.buffers, [&fetch](const auto& entry) { return entry.second.asked + soldier_motion::MESH_KEPT_FRAMES < fetch.presents; });
  }
  // Those drawn after the last reader: next frame looks for them.
  internal::LookUpSoldiers(native.Get());
  auto& soldiers = objects.soldiers;
  const auto host = internal::state.shaders.soldiers;
  bool refused = false;
  bool refused_by_geometry = false;
  if (soldiers.passes) {
    auto& passes = *soldiers.passes;
    const UINT counted = passes.frames_counted;
    // Its word counts for a geometry shader's numbers where none of the frame's are the vertex number's: SV_PrimitiveID's are the raster's own.
    const bool by_geometry = std::ranges::any_of(soldiers.draws, &soldier_motion::Draw::by_geometry)
                             && std::ranges::none_of(soldiers.draws, [](const auto& draw) { return draw.number == soldier_motion::NumberForm::VERTEX; });
    refused = soldier_motion::ReadChecked(native.Get(), soldiers.records, by_geometry, &passes);
    refused_by_geometry = passes.refused_by_geometry;
    if (counted < soldier_motion::COUNTED_FRAMES && passes.frames_counted == soldier_motion::COUNTED_FRAMES) {
      // soldier_past.hlsli's COUNT_...
      const auto& counts = passes.counted;
      renodx::utils::log::i("[Total War] Object motion: soldiers' last frames in this battle's first ", soldier_motion::COUNTED_FRAMES,
                            " frames: by number ", counts[0] + counts[1] + counts[2] + counts[3], ", by place ", counts[6] + counts[7] + counts[8] + counts[10],
                            ", by a guess ", counts[16], ", by another part ", counts[9], ", not known ", counts[4] + counts[11], ".");
    }
  }
  const bool drew = !soldiers.draws.empty();
  soldiers.idle_presents = (drew ? 0 : soldiers.idle_presents + 1);
  if (soldiers.idle_presents > soldier_motion::PAGE_KEPT_FRAMES) {
    soldiers.pages.pages.clear();  // the game's textures held; the next draw copies its page anew
    if (soldiers.passes) {
      soldiers.passes->mesh_views.views.clear();  // the game's meshes held (ReleaseMeshViews runs in frames with soldiers alone)
    }
  }
  soldiers.draws.clear();
  soldiers.mesh_copies = {};
  internal::waiting_meshes.store(0, std::memory_order_relaxed);
  soldiers.keys.clear();
  soldiers.moves.clear();
  internal::UnbindStandingTargets(native.Get());
  if (!objects.motion_cleared && objects.motion_size[0] != 0) {
    internal::ClearMotion(native.Get(), &objects);
  }
  const auto device = objects.device;
  lock.unlock();
  if (!host) return;
  if (refused && refused_by_geometry) {
    // Of a geometry shader or of provoking_index.hpp, whichever numbered them here.
    renodx::utils::log::w("[Total War] Object motion: soldiers' triangles were not where they were drawn, SV_PrimitiveID numbers them now.");
    if (host->refuse != nullptr) {
      host->refuse();
    }
  } else if (refused) {
    renodx::utils::log::w("[Total War] Object motion: soldiers' triangles were not where they were drawn, those pixels have the camera's motion.");
  }
  if (host->step != nullptr) {
    host->step(device.Get(), native.Get(), drew);
  }
}

// The plugin's table of who the soldiers of the frame now drawn are (attila64_plugin_link.hpp SoldierMovesReader), copied: before
// its first soldiers' draw, any thread. A frame without a call has none.
inline void SetSoldierKeys(uint32_t frame, std::span<const attila64_plugin::SoldierKeySlot> keys, std::span<const std::array<float, 4>> moves) {
  const std::unique_lock lock(internal::state.mutex);
  auto& soldiers = internal::state.objects.soldiers;
  if (!soldiers.passes) return;
  soldiers.keys.assign(keys.begin(), keys.end());
  soldiers.moves.assign(moves.begin(), moves.end());
  soldiers.key_frame = frame;
}

// The frame's end, after its last motion draw: the rigid objects' flags of a few frames back read (which meshes move),
// the units' streamed records not yet recorded into this frame's table (motion_unit_records.cs; FlushUnitRecords recorded
// those drawn before the game packed its bones again), then the rigid objects' records matched with last frame's table
// into this frame's (motion_rigid.cs; by place: FinishPasts), their draws' flags copied to be read back. The compute bindings
// it changes are put back.
inline void Resolve(ID3D11DeviceContext* native, uint64_t frame) {
  using namespace internal;
  RestoreBindings(native);
  const std::unique_lock lock(state.mutex);
  auto& objects = state.objects;
  if (frame_trace::Tracing()) {
    const MotionCensus& census = state.census;
    frame_trace::Mark(std::format(
        "object motion census: moving {} (in-draw {}, drawn again {}, early {}; units {}, rigid {}, deformed {}); runs {} (longest {}, "
        "mean {:.1f}); bind sequence same as the previous moving draw {} of {}; left alone since the previous moving draw: VS {}, "
        "PS {}, blend {}, depth {}, VS constants {}, t9-t15 {}, targets {}; index buffer left alone since the previous tabled draw "
        "{} of {}; animation map left alone since the previous unit draw {} of {}; ring maps {} of {}, {} rings, {} taken again "
        "within {} frames so far; record draws {}; drawn again after an EQUAL test {}; refused {}; slots kept known but wrong {}; what "
        "stands got its targets {} times; the drawn normals' rows gone from their slot {} of {} times; no depth written, the motion behind left {}",
        census.moving, census.in_draw, census.moving - census.in_draw, census.calls - census.moving, census.units, census.rigid,
        census.deformed, census.runs, census.longest_run,
        (census.runs != 0 ? static_cast<double>(census.in_draw) / census.runs : 0.0), census.same_sequence, census.moving,
        census.same_vertex_shader, census.same_pixel_shader, census.same_blend, census.same_depth, census.same_vs_constants,
        census.same_views, census.same_targets, census.same_index_buffer, census.units + census.rigid + census.deformed,
        census.same_animation_map, census.units, census.ring_maps, census.moving, objects.motion_rings.size(), objects.rings_retaken,
        MOTION_RING_FRAMES, census.record_draws, census.equal_redraws, census.refused, census.kept_wrong,
        census.standing_binds, census.face_rows_gone, census.face_rows_asked, census.no_depth));
    if (const auto& past = objects.past; past.compute) {
      frame_trace::Mark(std::format(
          "object motion by place: {} objects in {} draws (room for {} and {}), last frame's {}, a step of {:.5f} s; without room {}, "
          "above the most {}, their record gone to another {}, walks cut short {} (both of a few frames back)",
          past.count, past.draws.size(), past.capacity, past.draw_capacity, (past.previous ? past.sides[past.index ^ 1].records : 0u),
          past.time_step, past.no_room, past.not_tracked, past.lost, past.cut));
    }
    if (census.cards_asked != 0) {
      frame_trace::Mark(std::format("object motion cards: {} drawn, {} named, {} known ({} in draws not read)", census.cards, census.cards_named,
                                    census.cards_known, census.cards_unread));
      const auto& soldiers = objects.soldiers;
      frame_trace::Mark(std::format(
          "object motion cards, more: {} asked for ({} left to the game); fallen {}, {} of them named; the farthest movement {:.3f} m; the plugin's frame {} "
          "(0: never a table), {} slots, {} movements; {}; not named (x, y, z as bits):{}",
          census.cards_asked, census.cards_asked - census.cards, census.cards_fallen, census.cards_fallen_named, census.cards_farthest, soldiers.key_frame,
          soldiers.keys.size(), soldiers.moves.size(),
          (census.cards_cut ? "a camera cut, none used" : "no camera cut"),
          (census.cards_unnamed.empty() ? " none" : census.cards_unnamed)));
    }
    state.census = {};
  }
  for (auto& readback : objects.rigid_readbacks) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (readback.meshes.empty() || readback.frame + 2 > frame
        || FAILED(native->Map(readback.flags.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
      continue;
    }
    const auto* flags = static_cast<const uint32_t*>(mapped.pData);
    for (size_t slot = 0; slot < readback.meshes.size(); ++slot) {
      if ((flags[slot] & 1u) == 0) continue;
      if (objects.past.compute && objects.rigid_meshes.size() >= RIGID_MESHES) {
        objects.rigid_meshes.clear();
      }
      // By place: its draws leave no entry of their own.
      if (auto mesh = objects.past.compute ? objects.rigid_meshes.try_emplace(readback.meshes[slot]).first
                                           : objects.rigid_meshes.find(readback.meshes[slot]);
          mesh != objects.rigid_meshes.end()) {
        mesh->second.moving_until = frame + RIGID_MOVING_FRAMES;
      }
    }
    if (objects.past.compute) {
      objects.past.lost = flags[objects.past.draw_capacity];
      objects.past.cut = flags[objects.past.draw_capacity + 1];
    }
    native->Unmap(readback.flags.Get(), 0);
    readback.meshes.clear();
  }
  LookUpSoldiers(native);
  auto& past = objects.past;
  past.no_room = 0;
  past.not_tracked = 0;
  const bool placed = past.frame == frame && past.count != 0;
  const bool units = objects.placement_frame == frame && objects.unit_record_draws_recorded < objects.unit_record_draws.size();
  const bool rigid_records = objects.placement_frame == frame && objects.rigid_record_count != 0;
  if (!units && !rigid_records && !placed) return;
  const size_t current = objects.placement_index;
  const GameComputeBindings game = SaveComputeBindings(native);
  if (units) {
    RecordUnits(native);
  }
  // This frame's keys end with its records (the next frame's first packs then find no page here).
  objects.animation_textures.clear();
  objects.last_animation_map.Reset();
  objects.last_animation_texture = nullptr;

  if (placed) {
    FinishPasts(native);
  }
  if (rigid_records) {
    constexpr std::array<UINT, 4> EMPTY = {};
    native->ClearUnorderedAccessViewUint(objects.rigid_flags_uav.Get(), EMPTY.data());
    const std::array<ID3D11ShaderResourceView*, 2> previous_table = {objects.placement_key_srvs[current ^ 1].Get(),
                                                                     objects.placement_srvs[current ^ 1].Get()};
    ID3D11ShaderResourceView* records = objects.rigid_records_srv.Get();
    const std::array<ID3D11UnorderedAccessView*, 3> outputs = {
        objects.placement_key_uavs[current].Get(), objects.placement_uavs[current].Get(), objects.rigid_flags_uav.Get()};
    ID3D11Buffer* rigid_constants = objects.rigid_constants.Get();
    native->CSSetShader(objects.rigid_compute.Get(), nullptr, 0);
    native->CSSetConstantBuffers(0, 1, &rigid_constants);
    native->CSSetShaderResources(0, 1, &records);
    native->CSSetShaderResources(PLACEMENT_SRV_SLOT + 3, 2, previous_table.data());
    native->CSSetUnorderedAccessViews(0, 3, outputs.data(), nullptr);
    // What stands first, then the rest, which takes nothing of what stands (motion_rigid.cs).
    for (uint32_t pass = 0; pass < 2; ++pass) {
      const std::array<uint32_t, 4> rigid = {objects.rigid_record_count, (objects.previous_placements ? 1u : 0u),
                                             frame_history::PlacementWord(frame_history::campaign_metre), pass};
      native->UpdateSubresource(objects.rigid_constants.Get(), 0, nullptr, rigid.data(), 0, 0);
      native->Dispatch((objects.rigid_record_count + 63) / 64, 1, 1);
    }
    constexpr std::array<ID3D11UnorderedAccessView*, 3> NO_OUTPUTS = {};
    native->CSSetUnorderedAccessViews(0, 3, NO_OUTPUTS.data(), nullptr);
  }

  RestoreComputeBindings(native, game);

  if (placed || rigid_records) {
    auto& readback = objects.rigid_readbacks[frame % RIGID_READBACKS];
    ComPtr<ID3D11Resource> flags;
    (placed ? past.flags.uav : objects.rigid_flags_uav)->GetResource(flags.GetAddressOf());
    native->CopyResource(readback.flags.Get(), flags.Get());
    readback.meshes = (placed ? past.draws : objects.rigid_draws);
    readback.frame = frame;
  }
}

// Before the game packs its soldiers' bones into its animation pages again (graphics_hooks.hpp PackAnimations: its main
// pass packs, draws and packs again into the same pages until all its soldiers are drawn): this frame's unit records drawn
// so far recorded while the pages still hold the bones they were drawn with, and every page's next draws take a new key.
// Only on the thread of those draws (the immediate context's); elsewhere the pages' writes leave their records without
// bones (OnTextureWritten). The compute bindings it changes are put back.
inline void FlushUnitRecords() {
  using namespace internal;
  if (!unit_records_pending.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(state.mutex);
  auto& objects = state.objects;
  if (!objects.device || objects.unit_record_thread != std::this_thread::get_id()
      || objects.unit_record_draws_recorded >= objects.unit_record_draws.size()) {
    return;
  }
  ComPtr<ID3D11DeviceContext> native;
  objects.device->GetImmediateContext(native.GetAddressOf());
  const size_t draws = objects.unit_record_draws.size() - objects.unit_record_draws_recorded;
  const GameComputeBindings game = SaveComputeBindings(native.Get());
  RecordUnits(native.Get());
  RestoreComputeBindings(native.Get(), game);
  std::ranges::fill(objects.animation_textures, nullptr);
  objects.last_animation_map.Reset();
  objects.last_animation_texture = nullptr;
  if (frame_trace::Tracing()) {
    frame_trace::Mark(std::format("object motion: {} unit draws' records recorded before the bones' next pack", draws));
  }
}

// The motion targets written in `frame` (none: nothing moved): the redrawn draws' (motion.hlsli MotionTexel; none with
// the word: nothing is drawn again), the in-draw ones' (the motion in render pixels, the depth: 0 not written). `depth_change`: the
// motion's z is how much further from the camera each pixel's own point was.
struct Targets {
  ComPtr<ID3D11ShaderResourceView> redrawn;
  ComPtr<ID3D11ShaderResourceView> drawn_motion;
  ComPtr<ID3D11ShaderResourceView> drawn_depth;
  ComPtr<ID3D11ShaderResourceView> drawn_face;  // the triangles' normals (dxbc.hpp FACE_TARGET); none: no rays, or no room
  bool depth_change = false;
};

namespace internal {

// The caller holds the lock.
inline Targets TargetsNow() {
  const auto& objects = state.objects;
  return {
      .redrawn = objects.motion_srv,
      .drawn_motion = objects.drawn_motion_srv,
      .drawn_depth = objects.drawn_depth_srv,
      .drawn_face = objects.drawn_face_srv,
      .depth_change = objects.drawn_motion && (objects.drawn_motion_format == DXGI_FORMAT_R32G32B32A32_FLOAT || objects.drawn_motion_format == DXGI_FORMAT_R16G16B16A16_FLOAT),
  };
}

}  // namespace internal

// The readers of the motion's third channel, a bit each.
constexpr uint32_t DEPTH_CHANGE_RAYS = 1;           // the helper's (dlaa_bridge.h RT_SCENE_MOTION_DEPTH)
constexpr uint32_t DEPTH_CHANGE_SCREEN_BOUNCE = 2;  // light_bounce_nrd.hpp

// Whether `reader` reads it from the next moving draw on.
inline void SetDepthChange(uint32_t reader, bool reads) {
  if (reads) {
    internal::depth_change_readers.fetch_or(reader, std::memory_order_relaxed);
  } else {
    internal::depth_change_readers.fetch_and(~reader, std::memory_order_relaxed);
  }
}

inline Targets Target(uint64_t frame) {
  const std::shared_lock lock(internal::state.mutex);
  return internal::state.objects.motion_frame == frame ? internal::TargetsNow() : Targets{};
}

// The same on the immediate context's thread, the soldiers' (soldier_passes.hpp) and the sea's pixels (motion_sea_pixels.cs) made
// motions first (a host without both: as above): before every reader, those drawn since the last one. Either pass hands the other's
// pixels on. The game's bindings are put back.
inline Targets Target(ID3D11DeviceContext* native, uint64_t frame) {
  using namespace internal;
  CountFaceRows(native);
  const bool passes = [] {
    const std::shared_lock lock(state.mutex);
    return state.objects.soldiers.passes.has_value() || state.objects.sea.pixels;
  }();
  // What is handed out is no target any more.
  if (passes) {
    RestoreBindings(native);
  }
  UnbindStandingTargets(native);
  if (!passes) return Target(frame);
  const std::unique_lock lock(state.mutex);
  auto& objects = state.objects;
  auto& soldiers = objects.soldiers;
  if (objects.motion_frame != frame) return {};
  auto& other = objects.drawn_other;
  const auto swap_pairs = [&] {
    auto drawn = std::tie(objects.drawn_motion, objects.drawn_motion_rtv, objects.drawn_motion_srv, objects.drawn_motion_uav, objects.drawn_depth,
                          objects.drawn_depth_rtv, objects.drawn_depth_srv, objects.drawn_depth_uav);
    auto resolved = std::tie(other.motion, other.motion_rtv, other.motion_srv, other.motion_uav, other.depth, other.depth_rtv, other.depth_srv,
                             other.depth_uav);
    drawn.swap(resolved);
  };
  if (soldiers.passes && soldiers.frame == frame && soldiers.resolved_draws < soldiers.draws.size()) {
    LookUpSoldiers(native);
    const auto game = soldier_motion::SaveComputeState(native);
    const HRESULT result = soldier_motion::ResolvePixels(
        objects.device.Get(), native, SoldierDraws(), std::as_bytes(std::span(&soldiers.view, 1)), objects.motion_size,
        {objects.drawn_motion_srv.Get(), objects.drawn_depth_srv.Get()}, {other.motion_uav.Get(), other.depth_uav.Get()}, &*soldiers.passes);
    soldier_motion::RestoreComputeState(native, game);
    if (FAILED(result)) {
      // Their numbers are no motion.
      SayFallback(Fallback::SOLDIER_PASSES, "no memory for the soldiers' passes, no motion of its own for what moves", result);
      return {.redrawn = objects.motion_srv};
    }
    swap_pairs();
    soldiers.resolved_draws = soldiers.draws.size();
    waiting_meshes.store(0, std::memory_order_relaxed);
  }
  if (auto& sea = objects.sea; sea.waiting && sea.frame == frame) {
    sea.waiting = false;
    const auto game = soldier_motion::SaveComputeState(native);
    native->UpdateSubresource(sea.pixel_constants.Get(), 0, nullptr, &sea.constants, 0, 0);
    native->CSSetConstantBuffers(MOTION_SLOT, 1, sea.pixel_constants.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 4> read = {objects.drawn_motion_srv.Get(), objects.drawn_depth_srv.Get(), sea.places[frame & 1].srv.Get(),
                                                           sea.places[(frame & 1) ^ 1].srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 2> written = {other.motion_uav.Get(), other.depth_uav.Get()};
    soldier_motion::internal::BindPass(native, sea.pixels.Get(), read, written);
    native->Dispatch((objects.motion_size[0] + 7) / 8, (objects.motion_size[1] + 7) / 8, 1);
    soldier_motion::RestoreComputeState(native, game);
    swap_pairs();
  }
  return TargetsNow();
}

namespace internal {

// The game writes a buffer: the soldiers' draws of this frame that read it as their mesh get their passes first, while it holds
// what they were drawn with [OURS: NVIDIA's applications own their meshes. None was written so in 353 traced frames; a dynamic
// one's draws read copies]. On another thread than the draws' the passes' live check refuses what was changed.
// `later`: on a deferred context, whose list runs some time after this.
inline void OnMeshWritten(uint64_t resource, bool later) {
  provoking_index::Forget(reinterpret_cast<ID3D11Resource*>(resource), later);
  const auto* buffer = reinterpret_cast<const ID3D11Resource*>(resource);
  if (buffer == nullptr || (waiting_meshes.load(std::memory_order_relaxed) & MeshBit(buffer)) == 0) return;
  ComPtr<ID3D11DeviceContext> native;
  uint64_t frame = 0;
  {
    const std::shared_lock lock(state.mutex);
    const auto& soldiers = state.objects.soldiers;
    if (!state.objects.device || soldiers.thread != std::this_thread::get_id()
        || std::ranges::none_of(soldiers.draws | std::views::drop(soldiers.resolved_draws),
                                [buffer](const auto& draw) { return draw.index_buffer.Get() == buffer || draw.vertex_buffer.Get() == buffer; })) {
      return;
    }
    state.objects.device->GetImmediateContext(native.GetAddressOf());
    frame = soldiers.frame;
  }
  Target(native.Get(), frame);
}

inline bool OnUpdateMesh(reshade::api::device*, const void*, reshade::api::resource resource, uint64_t, uint64_t) {
  OnMeshWritten(resource.handle, false);
  return false;
}

inline bool OnDeferredContext(reshade::api::command_list* cmd_list) {
  auto* const native = NativeContext(cmd_list);
  return native != nullptr && native->GetType() == D3D11_DEVICE_CONTEXT_DEFERRED;
}

// UpdateSubresource on a deferred context (ReShade tells of the immediate one's by the event above).
inline bool OnUpdateMeshCommand(reshade::api::command_list*, const void*, reshade::api::resource destination, uint64_t, uint64_t) {
  provoking_index::Forget(reinterpret_cast<ID3D11Resource*>(destination.handle), true);
  return false;
}

inline bool OnCopyMesh(reshade::api::command_list* cmd_list, reshade::api::resource, reshade::api::resource destination) {
  OnMeshWritten(destination.handle, OnDeferredContext(cmd_list));
  return false;
}

inline bool OnCopyMeshRegion(reshade::api::command_list* cmd_list, reshade::api::resource, uint64_t, reshade::api::resource destination, uint64_t, uint64_t) {
  OnMeshWritten(destination.handle, OnDeferredContext(cmd_list));
  return false;
}

}  // namespace internal

// The surfaces drawn in `frame` (surface_export.hpp's targets; null: none).
inline std::array<ComPtr<ID3D11ShaderResourceView>, surface_export::TARGETS> Surface(uint64_t frame) {
  const std::shared_lock lock(internal::state.mutex);
  const auto& surface = internal::state.objects.surface;
  if (surface.frame != frame) return {};
  return surface.srvs;
}

// Whether a rigid mesh (MeshKey) was seen moving lately.
inline bool MovingMesh(uint32_t mesh_key) {
  const std::shared_lock lock(internal::state.mutex);
  const auto& meshes = internal::state.objects.rigid_meshes;
  const auto mesh = meshes.find(mesh_key);
  return mesh != meshes.end() && internal::state.frame < mesh->second.moving_until;
}

// The records that the moving draw just drawn took, for the ray-traced scene's capture of the same draw (its mesh and instances): once, by the
// draw right behind it. None: it is not followed in this frame.
template <typename Arguments>
dlaa_bridge::BodyRecord TakeBodyRecord(ID3D11Buffer* index_buffer, UINT index_offset, const Arguments& arguments) {
  const std::unique_lock lock(internal::state.mutex);
  const auto drawn = std::exchange(internal::state.objects.drawn_body, {});
  if (drawn.mesh != MeshKey(index_buffer, index_offset, arguments) || drawn.first_instance != arguments.first_instance
      || drawn.instances != arguments.instance_count) {
    return {};
  }
  return drawn.record;
}

// Which of last frame's soldiers and rigid things is which of `frame`'s, drawn so far, into `answers` (rt_body_map.h BODY_ANSWERS_*), once a
// frame: before the request that traces them. Nothing the motion reads is changed: Resolve claims anew. A thing found further out
// alone (PastPhase::FIT) counts as new here, as it has no motion either. {}: nothing written.
inline dlaa_bridge::BodyAnswers WriteBodies(ID3D11DeviceContext* native, uint64_t frame, ID3D11UnorderedAccessView* answers) {
  using namespace internal;
  const std::unique_lock lock(state.mutex);
  auto& objects = state.objects;
  if (answers == nullptr || !objects.body_answers || objects.bodies_frame == frame) return {};
  objects.bodies_frame = frame;
  LookUpSoldiers(native);
  const auto& past = objects.past;
  const auto& soldiers = objects.soldiers;
  const auto records_of = [&](uint64_t of) {
    const auto side = std::ranges::find(soldiers.records.sides, of, &soldier_motion::Records::Side::frame);
    return side != soldiers.records.sides.end() ? side->count : 0u;
  };
  const bool placed = past.frame == frame && past.count != 0;
  const auto* looked = soldiers.passes ? &soldiers.passes->sides[soldiers.records.index] : nullptr;
  const bool soldiers_known = looked != nullptr && looked->frame == frame;
  const dlaa_bridge::BodyAnswers bodies = {.frame = BodyFrame(frame), .soldiers_now = records_of(frame), .soldiers_last = records_of(frame - 1),
                                           .rigid_now = (placed ? past.count : 0u),
                                           .rigid_last = (placed && past.previous ? past.sides[past.index ^ 1].records : 0u)};
  if (bodies.rigid_last != 0) {
    const GameComputeBindings game = SaveComputeBindings(native);
    ClaimPasts(native);
    RestoreComputeBindings(native, game);
  }
  const auto game = soldier_motion::SaveComputeState(native);
  const std::array<uint32_t, 4> constants = {(soldiers_known ? looked->looked_up : 0u), bodies.rigid_last};
  native->UpdateSubresource(objects.body_constants.Get(), 0, nullptr, constants.data(), 0, 0);
  std::array<ID3D11ShaderResourceView*, 7> views = {};
  if (soldiers_known) {
    views[1] = looked->blocks.srv.Get();
    views[5] = soldiers.passes->pasts.srv.Get();
  }
  views[6] = (bodies.rigid_last != 0 ? past.claims.srv.Get() : nullptr);
  native->CSSetConstantBuffers(1, 1, objects.body_constants.GetAddressOf());
  soldier_motion::internal::BindPass(native, objects.body_answers.Get(), views, std::array{answers});
  native->Dispatch(dlaa_helper::BODY_ANSWERS_WIDTH / 8, dlaa_helper::BODY_ANSWERS_HEIGHT / 8, 1);
  soldier_motion::RestoreComputeState(native, game);
  return bodies;
}

// The moving draws' motion (`shaders`: the addon's, kept while installed) with the host's views; with in-draw shaders,
// the game's pixel shaders that can follow them kept as the game creates them.
inline void Install(const Shaders& shaders, MakeView make_view) {
  std::vector<internal::DrawSignature> signatures;
  for (const auto& shader : shaders.shaders) {
    auto& signature = signatures.emplace_back();
    const dxbc::Program program = dxbc::Read(shader.draw_shader);
    if (program.tokens.empty()) continue;
    dxbc::SignatureElement unused;
    dxbc::FindSignatureElement(shader.draw_shader, program, "OSGN", [&](const dxbc::SignatureElement& element, uint32_t reg) {
      if (element.name == "MOTION" && element.index == 0) {
        signature.motion_register = reg;
      }
      signature.outputs.push_back({.name = std::string(element.name), .index = element.index, .reg = reg, .mask = element.mask});
      return false;
    }, &unused);
  }
  const bool in_draw = std::ranges::any_of(signatures, [](const auto& signature) { return signature.motion_register != 0; });
  {
    const std::unique_lock lock(internal::state.mutex);
    internal::state.shaders = shaders;
  }
  internal::by_past.store(!shaders.past_compute_shader.empty(), std::memory_order_relaxed);
  internal::make_view.store(make_view, std::memory_order_relaxed);
  {
    const std::unique_lock lock(internal::pixel_shaders.mutex);
    internal::pixel_shaders.draw_signatures = std::move(signatures);
    internal::pixel_shaders.generation.fetch_add(1, std::memory_order_release);
  }
  for (const auto& shader : shaders.shaders) {
    renodx::utils::command_action::Register(
        internal::OnMovingDraw,
        {.shader_hash = shader.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &shader);
  }
  if (in_draw) {
    renodx::utils::pipeline::RegisterOnInitCallback(internal::OnInitPipeline);
    renodx::utils::pipeline::RegisterOnDestroyCallback(internal::OnDestroyPipeline);
    renodx::utils::command_action::Register(
        internal::OnAnyDraw,
        {.shader_hash = 0u, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW
                                             | renodx::utils::command_action::COMMAND_TYPE_INDIRECT});
    // OnAnyDraw acts only while a moving draw left the game's targets or bindings changed, or until undrawn_depth is drawn into.
    renodx::utils::command_action::fast::SetGate(internal::OnAnyDraw, {.active = [](reshade::api::command_list*) {
                                                   return internal::targets_kept.load(std::memory_order_relaxed)
                                                          || internal::bindings_kept.load(std::memory_order_relaxed)
                                                          || internal::undrawn_depth.load(std::memory_order_relaxed) != nullptr;
                                                 }});
    reshade::register_event<reshade::addon_event::execute_secondary_command_list>(internal::OnExecuteList);
    internal::draws_watched.store(true, std::memory_order_relaxed);
    renodx::utils::command_action::Register(
        internal::OnStandingDraw,
        {.shader_hash = 0u, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW
                                             | renodx::utils::command_action::COMMAND_TYPE_INDIRECT});
    renodx::utils::command_action::fast::SetGate(internal::OnStandingDraw,
                                                 {.active = [](reshade::api::command_list*) { return internal::standing_due.load(std::memory_order_relaxed); }});
    reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindRenderTargets);
    reshade::register_event<reshade::addon_event::push_descriptors>(internal::OnPushDescriptors);
    reshade::register_event<reshade::addon_event::reshade_finish_effects>(internal::OnFinishEffects);
  }
  // Units: the game's writes of their animation pages.
  if (std::ranges::any_of(shaders.shaders, [](const MotionShader& shader) { return shader.kind == MotionKind::UNIT; })) {
    reshade::register_event<reshade::addon_event::map_texture_region>(internal::OnMapTextureRegion);
    reshade::register_event<reshade::addon_event::update_texture_region>(internal::OnUpdateTextureRegion);
  }
  if (shaders.soldiers) {
    reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitInputLayout);
    reshade::register_event<reshade::addon_event::init_device>(internal::OnInitDevice);
    const bool provoking = shaders.soldiers->provoking != soldier_motion::ProvokingIndex::NEVER;
    if (provoking) {
      reshade::register_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateMeshCommand);
    }
    if (provoking || !shaders.soldiers->passes.pixels.empty()) {
      reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateMesh);
      reshade::register_event<reshade::addon_event::copy_resource>(internal::OnCopyMesh);
      reshade::register_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyMeshRegion);
    }
  }
}

// The layers' pass (kept while set); null: none.
inline void SetLayerPass(const LayerPass* pass) { internal::layer_pass.store(pass, std::memory_order_relaxed); }

inline void Uninstall() {
  renodx::utils::command_action::Unregister(internal::OnMovingDraw);
  internal::draws_watched.store(false, std::memory_order_relaxed);
  internal::undrawn_depth.store(nullptr, std::memory_order_relaxed);
  reshade::unregister_event<reshade::addon_event::execute_secondary_command_list>(internal::OnExecuteList);
  renodx::utils::command_action::fast::ClearGate(internal::OnAnyDraw);
  renodx::utils::command_action::Unregister(internal::OnAnyDraw);
  renodx::utils::command_action::fast::ClearGate(internal::OnStandingDraw);
  renodx::utils::command_action::Unregister(internal::OnStandingDraw);
  reshade::unregister_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(internal::OnBindRenderTargets);
  reshade::unregister_event<reshade::addon_event::push_descriptors>(internal::OnPushDescriptors);
  reshade::unregister_event<reshade::addon_event::reshade_finish_effects>(internal::OnFinishEffects);
  reshade::unregister_event<reshade::addon_event::map_texture_region>(internal::OnMapTextureRegion);
  reshade::unregister_event<reshade::addon_event::update_texture_region>(internal::OnUpdateTextureRegion);
  reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitInputLayout);
  reshade::unregister_event<reshade::addon_event::init_device>(internal::OnInitDevice);
  reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateMesh);
  reshade::unregister_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateMeshCommand);
  reshade::unregister_event<reshade::addon_event::copy_resource>(internal::OnCopyMesh);
  reshade::unregister_event<reshade::addon_event::copy_buffer_region>(internal::OnCopyMeshRegion);
  soldier_motion::UnhookMeshBuffers();
  renodx::utils::pipeline::UnregisterOnInitCallback(internal::OnInitPipeline);
  renodx::utils::pipeline::UnregisterOnDestroyCallback(internal::OnDestroyPipeline);
  SetActive(false);
  internal::targets_kept.store(false, std::memory_order_relaxed);
  internal::bindings_kept.store(false, std::memory_order_relaxed);
  decltype(internal::pixel_shaders.shaders) released_shaders;  // released after pixel_shaders' lock
  {
    const std::unique_lock pixel_lock(internal::pixel_shaders.mutex);
    internal::pixel_shaders.draw_signatures.clear();
    released_shaders.swap(internal::pixel_shaders.shaders);
    internal::pixel_shaders.soldier_codes.clear();
    internal::pixel_shaders.soldier_layouts.clear();
    internal::pixel_shaders.said_layouts.clear();
    internal::pixel_shaders.card_layouts.clear();
    internal::pixel_shaders.generation.fetch_add(1, std::memory_order_release);
  }
  const std::unique_lock lock(internal::state.mutex);
  internal::by_past.store(false, std::memory_order_relaxed);
  internal::make_view.store(nullptr, std::memory_order_relaxed);
  internal::state.shaders = {};
  internal::state.objects = {};
  internal::ForgetIndexBuffer();
  internal::state.in_draw = {};
  internal::state.scene_depth.Reset();
  internal::scene_depth.store(nullptr, std::memory_order_relaxed);
  internal::standing_due.store(false, std::memory_order_relaxed);
  internal::standing_bound.store(false, std::memory_order_relaxed);
  internal::face_rows_frame.store(UINT64_MAX, std::memory_order_relaxed);
  for (auto& view : internal::drawn_target_views) {
    view.store(0, std::memory_order_relaxed);
  }
}

// A present of a picture without object motion: its objects' memory back (made again with its next draw; the views' zeros as before its first), at the
// first one that finds nothing of it bound in the game's draws and none of its jobs at work. A present never waits for a job: ReShade holds the device's
// lock over it (dxgi_swapchain.cpp on_present: ID3D11Multithread::Enter), and a job's CreateInputLayout waits for that lock. It asks again at the next
// one, as NVRHI frees what is through (nvrhi.h ICommandListLifetimeTracker::runGarbageCollection).
inline void FreeObjects() {
  if (internal::targets_kept.load(std::memory_order_relaxed) || internal::bindings_kept.load(std::memory_order_relaxed)) return;
  const std::unique_lock lock(internal::state.mutex);
  auto& objects = internal::state.objects;
  if (!objects.device) return;
  if ((objects.soldiers.shaders && objects.soldiers.shaders->at_work != 0) || provoking_index::internal::at_work != 0) return;
  objects = {};
  // No present steps it from here on: it holds none of the game's index buffers. A refusal stays (Begin).
  provoking_index::internal::Release();
  for (auto& view : internal::drawn_target_views) {
    view.store(0, std::memory_order_relaxed);
  }
}

// The game's device is going away: the motion objects on it with it.
inline void OnDestroyDevice(ID3D11Device* device) {
  const std::unique_lock lock(internal::state.mutex);
  const bool objects_device = internal::state.objects.device.Get() == device;
  if (objects_device) {
    internal::state.objects = {};
    internal::face_rows_frame.store(UINT64_MAX, std::memory_order_relaxed);
    for (auto& view : internal::drawn_target_views) {
      view.store(0, std::memory_order_relaxed);
    }
    internal::targets_kept.store(false, std::memory_order_relaxed);
    internal::bindings_kept.store(false, std::memory_order_relaxed);
  }
  // The scene's depth, the last in-draw draw's bindings and the patched pixel shaders stay held after the motion's objects went
  // with its anti-aliasing (anti_aliasing.hpp): with nothing kept bound they are only references on a device.
  if (objects_device || (!internal::state.objects.device && !internal::targets_kept.load(std::memory_order_relaxed)
                         && !internal::bindings_kept.load(std::memory_order_relaxed))) {
    internal::state.scene_depth.Reset();
    internal::scene_depth.store(nullptr, std::memory_order_relaxed);
    internal::standing_due.store(false, std::memory_order_relaxed);
    internal::standing_bound.store(false, std::memory_order_relaxed);
    internal::ForgetIndexBuffer();
    internal::state.in_draw = {};
    std::vector<decltype(internal::GamePixelShader::patched)> released_patched;  // released after pixel_shaders' lock
    const std::unique_lock pixel_lock(internal::pixel_shaders.mutex);
    for (auto& [pipeline, shader] : internal::pixel_shaders.shaders) {
      released_patched.push_back(std::move(shader.patched));
      shader.patched.clear();
      shader.by_primitive_id.clear();
    }
    internal::pixel_shaders.generation.fetch_add(1, std::memory_order_release);
  }
}

}  // namespace twattila::object_motion
