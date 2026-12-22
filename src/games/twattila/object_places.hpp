/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <intrin.h>
#include <smmintrin.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <mutex>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include "./dxbc.hpp"

// Where a draw's object stands, for the games whose objects have a matrix each (CryEngine, Unreal): what tells two copies of one
// mesh apart in the rays' scene (rt_core.hpp, Host::object_engine). The Total War games' rigid objects need none of it: their
// instances' rows are in the draw's own stream, which places them.
// NVIDIA's form (RTX Remix, dxvk-remix a437ee8, rtx_draw_call_tracker.cpp): an instance is its geometry, material and
// objectToWorld (:84-138); a draw is matched to the instance with the same one (:225-300), else to the nearest of the same geometry
// not drawn yet this frame within uniqueObjectDistance, which moved there (:300-366; rtx_options.h:527, 300 units), else it is new.
// [OURS] the matrix comes from the game's own constants: Remix is told it by the fixed function's SetTransform, a D3D11 shader's
// place is in a buffer the game writes (the tests in test/tw_object_places draw all three ways).
namespace twattila::object_places {

using Microsoft::WRL::ComPtr;

// How an engine's vertex shaders take their object's matrix.
struct Engine {
  // The matrix's name in the shader's definitions: three rows with the place in their w (CryEngine). Null: a constant buffer's rows
  // 0-2 as the axes and 3 as the place, found by their use (Unreal's Primitive).
  const char* matrix = nullptr;
  // A shader that uses this constant has the matrix's place counted from the camera (CryEngine).
  const char* camera_relative = nullptr;
  float metres = 1.f;  // a unit of the matrix
  // The vertex shaders' other constant buffers shape the mesh too (Unreal: a spline's bends, a cluster's first instance): an object
  // is one with their content, too. CryEngine's are rewritten with things that don't.
  bool other_constants = false;
  // An object has another vertex shader while it moves (CryEngine: one that gives its motion, too): no part of its mesh.
  bool moving_shaders = false;
  // Unreal 4.23: the objects' rows in the structured buffer t0, `OBJECT_ROWS` an object, its number in a stream of the draw; the
  // compute shader that writes the changed rows there (t0 the rows, t1 their numbers, b0[1].w their count, u0 that buffer).
  uint32_t scatter_shader = 0;
};
constexpr Engine CRYENGINE = {.matrix = "ObjWorldMatrix", .camera_relative = "g_VS_ViewProjZeroMatr", .moving_shaders = true};
constexpr Engine UNREAL_4_21 = {.metres = 0.01f, .other_constants = true};
constexpr Engine UNREAL_4_23 = {.metres = 0.01f, .other_constants = true, .scatter_shader = 0x0F4690B3u};

struct Place {
  std::array<float, 3> position = {};  // metres
  std::array<float, 9> axes = {};      // the matrix's rows, without the place
  uint64_t shape = 0;                  // Engine::other_constants' content
};

// The same place: within a millimetre and what a float holds that far out (a place from the camera is a sum of two), the matrix
// within a ten-thousandth of its scale (a millimetre at ten metres).
inline bool SamePlace(const Place& first, const Place& second) {
  constexpr float MILLIMETRE = 0.001f;
  constexpr float AXIS = 0.0001f;
  if (first.shape != second.shape) return false;
  for (size_t axis = 0; axis < first.position.size(); ++axis) {
    const float room = MILLIMETRE + (4.f * std::numeric_limits<float>::epsilon() * std::abs(first.position[axis]));
    if (!(std::abs(first.position[axis] - second.position[axis]) <= room)) return false;
  }
  float longest = 0.f;
  float apart = 0.f;
  for (size_t value = 0; value < first.axes.size(); ++value) {
    longest = std::max(longest, std::abs(first.axes[value]));
    apart = std::max(apart, std::abs(first.axes[value] - second.axes[value]));
  }
  return apart <= AXIS * longest;
}

// The very same place alone: an object's draws within a frame.
inline uint64_t PlaceKey(const Place& place) {
  uint64_t key = 14695981039346656037ull;
  const auto mix = [&key](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
  for (const float value : place.position) mix(std::bit_cast<uint32_t>(value));
  for (const float value : place.axes) mix(std::bit_cast<uint32_t>(value));
  mix(place.shape);
  return key;
}

inline float DistanceSquared(const Place& first, const Place& second) {
  float sum = 0.f;
  for (size_t axis = 0; axis < first.position.size(); ++axis) {
    const float apart = first.position[axis] - second.position[axis];
    sum += apart * apart;
  }
  return sum;
}

// An object's rows as the helper's rt_place reads them: rows 0-2 in four texels.
constexpr uint32_t ROW_TEXELS = 4;
using Rows = std::array<float, ROW_TEXELS * 4>;
inline Rows PlaceRows(const Place& place) {
  Rows rows = {};
  for (size_t row = 0; row < place.position.size(); ++row) {
    std::copy_n(place.axes.begin() + (row * 3), 3, rows.begin() + (row * 4));
    rows[(row * 4) + 3] = place.position[row];
  }
  return rows;
}

// One object.
struct Copy {
  Place place;
  uint64_t mesh = 0;           // its mesh's key in the rays' scene
  uint64_t buffers = 0;        // that mesh's buffers: the same in all its parts
  uint64_t first_frame = 0;    // drawn first
  uint64_t drawn_frame = 0;    // drawn last
  uint64_t view_frame = 0;     // by the main view (0: only its shadow was, SceneShader::cascade_keep)
  uint64_t noted_until = 0;    // ViewPlaces::Note's last
  uint64_t alone_frame = 0;    // captured for that frame alone last (ChangesShape)
  uint64_t moved_frame = 0;    // came to another place last (0: never)
  uint64_t changed_frame = 0;  // came in another shape last
  uint32_t changes = 0;        // in a row
};
// The objects of one mesh in all its shapes. A frame draws them in about the last one's order: the next one is looked for from `next`.
struct Copies {
  std::vector<Copy> list;
  size_t next = 0;
  std::vector<uint64_t> placed;  // the meshes the last frame placed, sorted
};

// How far an object goes in a frame at most, metres (Remix's uniqueObjectDistance: 300 units). [OURS] from rest less, once it stood
// for RESTED_FRAMES: a fence's next piece coming into view as this one goes behind a wall is no movement, and taken for one its
// shadow went (tests F: lost under Remix's distance alone). Remix lets an instance out of view go, so nothing is lost there.
constexpr float MOVE_DISTANCE = 3.f;
constexpr float START_DISTANCE = 0.5f;
constexpr uint64_t RESTED_FRAMES = 60;
// [OURS] an object not drawn stays that long (the helper's RECENT_FRAMES, every other mesh's): these engines leave out what stands behind
// a wall, and its shadow can lie where the player looks. Remix's keep 1 frame in view (rtx_options.h:631) and turn such culling off.
constexpr uint64_t KEPT_FRAMES = 300;
// [OURS] an object whose shape changes in SHAPE_CHANGES frames in a row (wind by a constant) is captured every frame as a skinned one,
// until its shape held for SHAPE_FRAMES: it is a new mesh each time, Remix's input has no such thing.
constexpr uint32_t SHAPE_CHANGES = 4;
constexpr uint64_t SHAPE_FRAMES = 64;

// Whether the main view draws it, or did as long as ViewPlaces tells of it: to its shadow maps' draws it is whole in the rays.
inline bool InView(const Copy& copy, uint64_t frame) { return copy.noted_until != 0 && copy.noted_until + KEPT_FRAMES >= frame; }

inline bool ChangesShape(const Copy& copy, uint64_t frame) {
  return copy.changes >= SHAPE_CHANGES && copy.changed_frame + SHAPE_FRAMES > frame;
}

inline Copy* FindPlace(Copies* copies, const Place& place) {
  const size_t count = copies->list.size();
  size_t at = copies->next;
  for (size_t step = 0; step < count; ++step, ++at) {
    if (at >= count) {
      at = 0;
    }
    if (!SamePlace(copies->list[at].place, place)) continue;
    copies->next = at + 1;
    return &copies->list[at];
  }
  return nullptr;
}

// The object that stands at `place` now: the nearest one not drawn in `frame` but in `last_frame` (EndFrame's last) within its reach.
inline Copy* FindMoved(Copies* copies, const Place& place, uint64_t frame, uint64_t last_frame) {
  Copy* nearest = nullptr;
  float nearest_distance = 0.f;
  for (Copy& copy : copies->list) {
    if (copy.drawn_frame == frame || copy.drawn_frame < last_frame) continue;
    const float reach = (std::max(copy.first_frame, copy.moved_frame) + RESTED_FRAMES > frame ? MOVE_DISTANCE : START_DISTANCE);
    const float distance = DistanceSquared(copy.place, place);
    if (distance > reach * reach || (nearest != nullptr && distance >= nearest_distance)) continue;
    nearest = &copy;
    nearest_distance = distance;
  }
  return nearest;
}

// The one at `place` whose shape changes, in whatever shape; null: none.
inline Copy* FindChanging(Copies* copies, Place place, uint64_t frame) {
  const auto found = std::ranges::find_if(copies->list, [&](const Copy& copy) {
    if (!ChangesShape(copy, frame) || copy.drawn_frame == frame) return false;
    place.shape = copy.place.shape;
    return SamePlace(copy.place, place);
  });
  return (found != copies->list.end() ? &*found : nullptr);
}

// [OURS] Where the main view draws objects, and which meshes at a place are one object's levels of detail (Remix is told no such thing: its
// instances in view end a frame after their last draw, which here would take the shadow of all that goes behind a wall):
// - a shadow map's draw of another mesh than the view's at such a place: whole it would shadow the one in view, so only its triangles outside
//   the view are taken;
// - an object that the view stops drawing as another mesh begins at its very place: replaced by it, or for KEPT_FRAMES the coarser one
//   would lie on the finer (surfaces black while the camera nears them, as Total War's were before rt_place's KEPT_IN_VIEW_FRAMES).
class ViewPlaces {
 public:
  static constexpr uint64_t NOTE_FRAMES = 16;  // an object that stands is noted again after so many
  static constexpr uint64_t FADE_FRAMES = 64;  // two levels of detail are drawn together at most (the engines fade for up to half a second)

  // `copy` is drawn; `arrives`: not in the frame before. Until which frame that is told: the same one for all at a place, so an object's parts
  // and levels of detail go together.
  uint64_t Note(const Copy& copy, bool arrives, uint64_t frame) {
    const uint64_t cell = Cell(copy.place, 0);
    const uint64_t phase = cell % NOTE_FRAMES;
    Spot& spot = spots_[cell];
    spot.until = ((frame + phase) | (NOTE_FRAMES - 1)) - phase;
    if (!SameStand(spot.place, copy.place)) {
      spot = {.until = spot.until, .place = copy.place};
    }
    const auto drawn = [frame](const Mesh& mesh) { return mesh.noted + NOTE_FRAMES >= frame && mesh.replaced < mesh.noted; };
    const auto known = std::ranges::find(spot.meshes, copy.buffers, &Mesh::buffers);
    Mesh& mesh = (known != spot.meshes.end() ? *known : *std::ranges::min_element(spot.meshes, {}, &Mesh::noted));
    const Mesh& other = (&mesh == spot.meshes.data() ? spot.meshes[1] : spot.meshes[0]);
    if (known == spot.meshes.end()) {
      spot.shared = spot.shared || drawn(mesh);  // a third one
      mesh = {.buffers = copy.buffers};
    }
    if (arrives) {
      mesh.arrived = frame;
    }
    mesh.noted = frame;
    spot.shared = spot.shared || (drawn(other) && std::max(mesh.arrived, other.arrived) + FADE_FRAMES < frame);
    return spot.until;
  }
  // Whether the view drew `copy` last as another mesh began at its place, and the two are not two things that stand there together.
  bool Replaced(const Copy& copy) {
    const auto found = spots_.find(Cell(copy.place, 0));
    if (found == spots_.end() || found->second.shared || !SameStand(found->second.place, copy.place)) return false;
    auto& meshes = found->second.meshes;
    const auto own = std::ranges::find(meshes, copy.buffers, &Mesh::buffers);
    if (own == meshes.end()) return false;
    const Mesh& other = (own == meshes.begin() ? meshes[1] : meshes[0]);
    if (other.arrived <= own->arrived || other.arrived + FADE_FRAMES < copy.view_frame) return false;
    own->replaced = copy.view_frame + 1;
    return true;
  }
  // Whether one stands within ROOM of `place` (more often than not, within the same cell), or did while its shadow stays.
  [[nodiscard]] bool Near(const Place& place, uint64_t frame) const {
    uint64_t before = 0;
    for (uint32_t side = 1; side <= 8; ++side) {
      const uint64_t cell = Cell(place, side);
      if (cell == before) continue;
      before = cell;
      const auto found = spots_.find(cell);
      if (found != spots_.end() && found->second.until + KEPT_FRAMES >= frame) return true;
    }
    return false;
  }
  void EndFrame(uint64_t frame) {
    if (frame % 64 != 0) return;
    std::erase_if(spots_, [&](const auto& spot) { return spot.second.until + KEPT_FRAMES < frame; });
  }
  void Clear() { spots_.clear(); }

 private:
  static constexpr float CELL = 0.25f;  // metres
  static constexpr float ROOM = 0.01f;

  struct Mesh {
    uint64_t buffers = 0;
    uint64_t arrived = 0;  // came into view there last
    uint64_t noted = 0;
    uint64_t replaced = 0;
  };
  struct Spot {
    uint64_t until = 0;  // Note's last
    Place place;         // of the last one noted
    std::array<Mesh, 2> meshes;
    bool shared = false;  // several things stand there, not one in its levels of detail
  };

  // The same matrix, whatever its shape's constants.
  static bool SameStand(const Place& first, Place second) {
    second.shape = first.shape;
    return SamePlace(first, second);
  }

  // The cell of `place`, or of a corner of the box ROOM around it (`side` 1-8).
  static uint64_t Cell(const Place& place, uint32_t side) {
    uint64_t cell = 14695981039346656037ull;
    for (size_t axis = 0; axis < place.position.size(); ++axis) {
      const float off = (side == 0 ? 0.f : ((((side - 1) >> axis) & 1) != 0 ? ROOM : -ROOM));
      cell = (cell ^ static_cast<uint64_t>(static_cast<int64_t>(std::floor((place.position[axis] + off) / CELL)))) * 1099511628211ull;
    }
    return cell;
  }

  std::unordered_map<uint64_t, Spot> spots_;  // by their cell
};

// A frame's draws are all known: the objects drawn for the first time in `frame` that are ones that went (FindMoved) take their history,
// the old ones end; so do those not drawn for KEPT_FRAMES, those another level of detail replaced (ViewPlaces) and those that moved as they
// were drawn last (Remix's: gone; kept they would stand on the way). How many moved.
inline uint32_t EndFrame(Copies* copies, ViewPlaces* view_places, uint64_t frame, uint64_t last_frame) {
  uint32_t moved = 0;
  for (size_t index = 0; index < copies->list.size(); ++index) {
    if (copies->list[index].first_frame != frame) continue;
    const Copy* gone = FindMoved(copies, copies->list[index].place, frame, last_frame);
    if (gone == nullptr) continue;
    Copy& copy = copies->list[index];
    copy.first_frame = gone->first_frame;
    copy.moved_frame = frame;
    if (gone->place.shape != copy.place.shape) {
      copy.changes = (gone->changed_frame + 2 > frame ? gone->changes : 0) + 1;
      copy.changed_frame = frame;
    }
    ++moved;
    const auto at = static_cast<size_t>(gone - copies->list.data());
    copies->list.erase(copies->list.begin() + static_cast<ptrdiff_t>(at));
    if (at < index) {
      --index;
    }
  }
  constexpr uint64_t JUST = 3;  // frames, the last ones may have had no trace
  std::erase_if(copies->list, [&](const Copy& copy) {
    return std::max(copy.drawn_frame, copy.noted_until) + KEPT_FRAMES < frame
           || (copy.drawn_frame < frame && copy.moved_frame != 0 && copy.moved_frame >= copy.drawn_frame)
           || (copy.view_frame < frame && copy.view_frame + JUST >= frame && copy.view_frame != 0 && view_places->Replaced(copy));
  });
  return moved;
}

// The triangles of new meshes a frame may take: Remix's BLAS build budget (rtx_blas_build_budget.h:51-72: 30 million a second,
// by the frame's time within 1/240 to 1/20 s, four times as many for 30 frames after a cut), so a new scene comes in over a few frames
// and no frame waits for all of it. The mesh that reaches it still goes in, however large.
struct Budget {
  static constexpr double TRIANGLES_A_SECOND = 30.0e6;
  static constexpr double SHORTEST = 1.0 / 240.0;
  static constexpr double LONGEST = 1.0 / 20.0;
  static constexpr uint64_t CUT_FACTOR = 4;
  static constexpr uint64_t CUT_FRAMES = 30;

  void Begin(uint64_t frame, double seconds, bool cut) {
    if (cut) {
      cut_until = frame + CUT_FRAMES;
    }
    const auto share = static_cast<uint64_t>(TRIANGLES_A_SECOND * std::clamp(seconds, SHORTEST, LONGEST));
    room = (frame < cut_until ? share * CUT_FACTOR : share);
    taken = 0;
  }
  [[nodiscard]] bool Full() const { return taken >= room; }

  uint64_t room = 0;
  uint64_t taken = 0;
  uint64_t cut_until = 0;
};

// Where a vertex shader takes its object's matrix from, and what else of its inputs shapes its mesh.
struct Source {
  enum class Kind : uint8_t { NONE, CONSTANTS, OBJECT_BUFFER };
  static constexpr uint32_t NO_REGISTER = UINT32_MAX;
  struct Other {
    uint32_t slot = 0;
    uint32_t rows = 0;  // the first 32 it reads, a bit each
  };
  Kind kind = Kind::NONE;
  bool from_camera = false;
  uint32_t slot = 0;                // the matrix's constant buffer
  uint32_t number_attribute = NO_REGISTER;  // the object's number: ATTRIBUTE<this>
  uint32_t textures = 0;            // the resource slots it declares (the first 32), a bit each
  std::vector<Other> others;
};

// What a draw's object is told apart by; `read` false: it isn't known, and the draw is taken as before.
struct Object {
  bool read = false;
  bool unsure = false;  // not read, its rows are on their way back (Unreal 4.23): the draw is this frame's alone
  bool apart = false;  // its instances are objects of their own: each a draw of its own
  Place place;
  uint32_t number_slot = UINT32_MAX;  // the vertex slot of the objects' numbers: no part of the mesh
  uint32_t vertex_slots = UINT32_MAX;  // the slots the input layout reads
  uint32_t textures = 0;
};

namespace internal {

constexpr uint32_t OBJECT_ROWS = 35;
constexpr uint32_t PLACE_ROWS = 4;
constexpr uint32_t PLACE_BYTES = PLACE_ROWS * 16;
// The constant buffers kept: those an object can have its own of (Unreal's Primitive is 560 bytes, CryEngine's 256 or 512) and those
// written by UpdateSubresource (Unreal's loose constants, a few buffers). Of each the matrix's rows, or with Engine::other_constants the
// first 32, those Source::Other tells of.
constexpr uint32_t MAX_OBJECT_BYTES = 1024;
constexpr uint32_t SHAPE_BYTES = 512;
constexpr uint32_t MAX_NUMBER_BYTES = 64 * 1024;
// The scatter's inputs are kept from the start on, twice what the last one used (half as much again a frame later when it used
// less): after a new scene the game's buffers stay megabytes large, a frame's changes are a few objects.
constexpr size_t SCATTER_BYTES = 16 * 1024;
// Objects of a whole read-back taken over in a frame.
constexpr uint32_t OBJECTS_A_FRAME = 4096;
constexpr uint32_t SCATTER_THREADS = 64;
constexpr size_t MAX_READBACKS = 32;

struct Content {
  std::vector<std::byte> bytes;  // the buffer's first
  const std::byte* mapping = nullptr;
  bool valid = false;
};
struct ObjectRow {
  std::array<float, 16> rows = {};
  uint64_t scatter = 0;  // which one wrote it
  bool valid = false;
};
struct Table {
  std::vector<ObjectRow> objects;
  uint32_t coming = 0;  // scatters being read back: what they wrote isn't known yet
  bool whole_asked = false;
};
struct Layout {
  uint32_t slots = 0;
  std::array<uint8_t, 16> attribute_slots = {};  // ATTRIBUTE<n>'s vertex slot (0xFF: none)
};

static const Engine* engine = nullptr;
// The game's writes come in from its own threads (creation) and the context's; nothing under it calls D3D11, whose creations and
// releases fire the events that take it.
static std::mutex mutex;
static std::unordered_map<uint64_t, Content> contents;
static std::unordered_map<uint64_t, Table> tables;  // by the objects' buffer
static std::unordered_map<uint64_t, Layout> layouts;
static std::unordered_map<uint32_t, Source> sources;
static uint64_t scatters = 0;  // so far
static std::atomic_uint64_t copied_bytes = 0;
static std::atomic_uint32_t read_back = 0;

// The copies of a scatter's inputs, or of a whole buffer, on their way back, in the order they were made.
struct Readback {
  ComPtr<ID3D11Buffer> staging;
  uint64_t target = 0;
  uint64_t scatter = 0;  // the last one it holds
  bool whole = false;
  uint32_t objects = 0;  // the whole buffer's, else the scatter's rows
  uint32_t taken = 0;
};
static std::mutex readback_mutex;  // before `mutex`
static std::deque<Readback> readbacks;
static std::vector<ComPtr<ID3D11Buffer>> spare_staging;

// A mapped dynamic buffer is write-combined: read by streaming loads, a whole line each (plain loads take a bus read each).
__attribute__((target("sse4.1"))) inline void CopyMapped(std::byte* target, const std::byte* source, size_t bytes) {
  size_t at = 0;
  if ((reinterpret_cast<uintptr_t>(source) & 15) == 0) {
    for (; at + 16 <= bytes; at += 16) {
      _mm_storeu_si128(reinterpret_cast<__m128i*>(target + at), _mm_stream_load_si128(reinterpret_cast<__m128i*>(const_cast<std::byte*>(source + at))));
    }
  }
  std::memcpy(target + at, source + at, bytes - at);
}

inline void OnInitResource(reshade::api::device*, const reshade::api::resource_desc& desc, const reshade::api::subresource_data* initial,
                           reshade::api::resource_usage, reshade::api::resource resource) {
  if (desc.type != reshade::api::resource_type::buffer || (desc.usage & reshade::api::resource_usage::constant_buffer) == 0) return;
  const bool loose = desc.heap == reshade::api::memory_heap::gpu_only && (desc.flags & reshade::api::resource_flags::immutable) == 0;
  if (!loose && desc.buffer.size > MAX_OBJECT_BYTES) return;
  Content content = {.bytes = std::vector<std::byte>(std::min<uint64_t>(desc.buffer.size, (engine->other_constants ? SHAPE_BYTES : PLACE_BYTES)))};
  if (initial != nullptr && initial->data != nullptr) {
    std::memcpy(content.bytes.data(), initial->data, content.bytes.size());
    content.valid = true;
  }
  const std::unique_lock lock(mutex);
  contents.insert_or_assign(resource.handle, std::move(content));
}

inline void OnDestroyResource(reshade::api::device*, reshade::api::resource resource) {
  const std::unique_lock lock(mutex);
  contents.erase(resource.handle);
  tables.erase(resource.handle);
}

inline void OnMapBuffer(reshade::api::device*, reshade::api::resource resource, uint64_t offset, uint64_t, reshade::api::map_access access,
                        void** data) {
  if (access == reshade::api::map_access::read_only || data == nullptr || *data == nullptr) return;
  const std::unique_lock lock(mutex);
  if (const auto content = contents.find(resource.handle); content != contents.end()) {
    content->second.mapping = (offset == 0 ? static_cast<const std::byte*>(*data) : nullptr);
    content->second.valid = false;
  }
}

inline void OnUnmapBuffer(reshade::api::device*, reshade::api::resource resource) {
  const std::unique_lock lock(mutex);
  const auto found = contents.find(resource.handle);
  if (found == contents.end() || found->second.mapping == nullptr) return;
  Content& content = found->second;
  CopyMapped(content.bytes.data(), std::exchange(content.mapping, nullptr), content.bytes.size());
  content.valid = true;
  copied_bytes.fetch_add(content.bytes.size(), std::memory_order_relaxed);
}

inline bool OnUpdateBuffer(reshade::api::device*, const void* data, reshade::api::resource dest, uint64_t offset, uint64_t size) {
  const std::unique_lock lock(mutex);
  if (const auto found = contents.find(dest.handle); found != contents.end() && data != nullptr && offset < found->second.bytes.size()) {
    Content& content = found->second;
    const auto bytes = static_cast<size_t>(std::min<uint64_t>(size, content.bytes.size() - offset));
    std::memcpy(content.bytes.data() + offset, data, bytes);
    content.valid = content.valid || (offset == 0 && bytes == content.bytes.size());
  }
  return false;
}

inline bool OnUpdateBufferCommand(reshade::api::command_list*, const void* data, reshade::api::resource dest, uint64_t offset, uint64_t size) {
  return OnUpdateBuffer(nullptr, data, dest, offset, size);
}

inline void OnInitPipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t count,
                           const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& subobject : std::span(subobjects, count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::input_layout) continue;
    Layout layout;
    layout.attribute_slots.fill(0xFF);
    for (const auto& element : std::span(static_cast<const reshade::api::input_element*>(subobject.data), subobject.count)) {
      layout.slots |= 1u << std::min(element.buffer_binding, 31u);
      if (element.semantic != nullptr && std::string_view(element.semantic) == "ATTRIBUTE" && element.semantic_index < layout.attribute_slots.size()) {
        layout.attribute_slots[element.semantic_index] = static_cast<uint8_t>(element.buffer_binding);
      }
    }
    const std::unique_lock lock(mutex);
    layouts.insert_or_assign(pipeline.handle, layout);
  }
}

inline void OnDestroyPipeline(reshade::api::device*, reshade::api::pipeline pipeline) {
  const std::unique_lock lock(mutex);
  layouts.erase(pipeline.handle);
}

// One operand a component of which goes to all of an instruction's (a coordinate times an axis).
inline bool Replicated(const dxbc::Operand& operand) {
  return operand.mode == 2 || (operand.mode == 1 && operand.select == (operand.select & 3) * 0x55);
}

inline Source Analyse(std::span<const uint8_t> code) {
  constexpr uint32_t OPERAND_INPUT = 1;
  constexpr uint32_t OPERAND_CONSTANT_BUFFER = 8;
  constexpr uint32_t OP_IMAD = 35;
  const dxbc::Program program = dxbc::Read(code);
  const auto& tokens = program.tokens;
  Source source;
  if (tokens.empty()) return source;
  struct Use {
    uint32_t rows = 0;   // read, the first 32
    uint32_t axes = 0;   // of rows 0-2: multiplied by one coordinate into three components
  };
  std::array<Use, 14> buffers = {};
  uint32_t number_register = Source::NO_REGISTER;
  std::vector<dxbc::Operand> operands;
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const size_t end = at + length;
    if (opcode == dxbc::OP_CUSTOMDATA) {
      at = end;
      continue;
    }
    // dcl_resource, dcl_resource_raw, dcl_resource_structured: their operand's slot.
    const bool resource = opcode == dxbc::OP_DCL_RESOURCE || opcode == 161 || opcode == 162;
    if (!resource && ((opcode >= dxbc::OP_DCL_RESOURCE && opcode <= dxbc::OP_DCL_GLOBAL_FLAGS) || (opcode >= 143 && opcode <= 162))) {
      at = end;
      continue;
    }
    operands.clear();
    size_t next = at + 1;
    for (uint32_t extended = tokens[at]; (extended >> 31) != 0 && next < end; ++next) extended = tokens[next];
    while (next < end) {
      dxbc::Operand operand;
      const size_t taken = dxbc::ParseOperand(tokens, next, end, &operand);
      if (taken == 0) break;
      operands.push_back(operand);
      next += taken;
      if (resource) break;
    }
    if (resource) {
      if (!operands.empty() && operands[0].index[0] < 32) {
        source.textures |= 1u << operands[0].index[0];
      }
      at = end;
      continue;
    }
    for (const dxbc::Operand& operand : operands) {
      if (operand.type != OPERAND_CONSTANT_BUFFER || operand.index[0] >= buffers.size()) continue;
      Use& use = buffers[operand.index[0]];
      if (operand.relative) {
        use.rows = UINT32_MAX;
      } else if (operand.index[1] < 32) {
        use.rows |= 1u << operand.index[1];
      }
    }
    if ((opcode == dxbc::OP_MUL || opcode == dxbc::OP_MAD) && operands.size() >= 3 && std::popcount(operands[0].select & 0xF) == 3) {
      for (size_t side = 1; side <= 2; ++side) {
        const dxbc::Operand& axis = operands[side];
        const dxbc::Operand& coordinate = operands[3 - side];
        if (axis.type == OPERAND_CONSTANT_BUFFER && !axis.relative && axis.index[0] < buffers.size() && axis.index[1] < 3 && Replicated(coordinate)
            && coordinate.type != OPERAND_CONSTANT_BUFFER) {
          buffers[axis.index[0]].axes |= 1u << axis.index[1];
        }
      }
    }
    if (opcode == dxbc::OP_IMUL || opcode == OP_IMAD) {
      const bool times_rows = std::ranges::any_of(operands, [](const dxbc::Operand& operand) {
        return operand.type == dxbc::OPERAND_IMMEDIATE && operand.values[0] == OBJECT_ROWS;
      });
      const auto input = std::ranges::find(operands, OPERAND_INPUT, &dxbc::Operand::type);
      if (times_rows && input != operands.end()) {
        number_register = input->index[0];
      }
    }
    at = end;
  }
  if (engine->matrix != nullptr) {
    const auto reflection = dxbc::ReadReflection(code);
    if (!reflection.has_value()) return source;
    for (const auto& variable : reflection->variables) {
      if (!variable.used) continue;
      if (variable.name == engine->matrix && variable.offset == 0) {
        if (const auto* binding = reflection->FindBinding(reflection->buffers[variable.buffer].name, dxbc::Reflection::KIND_CONSTANT_BUFFER);
            binding != nullptr) {
          source.kind = Source::Kind::CONSTANTS;
          source.slot = binding->slot;
        }
      } else if (engine->camera_relative != nullptr && variable.name == engine->camera_relative) {
        source.from_camera = true;
      }
    }
  } else if (dxbc::SignatureElement number; engine->scatter_shader != 0 && number_register != Source::NO_REGISTER
                                            && dxbc::FindSignatureElement(code, program, "ISGN", [&](const dxbc::SignatureElement& element, uint32_t found) {
                                                 return found == number_register && element.name == "ATTRIBUTE";
                                               }, &number)) {
    source.kind = Source::Kind::OBJECT_BUFFER;
    source.number_attribute = number.index;
    source.textures &= ~1u;
  } else if (const auto matrix = std::ranges::find_if(buffers, [](const Use& use) { return use.axes == 7 && (use.rows & 8) != 0; });
             matrix != buffers.end()) {
    source.kind = Source::Kind::CONSTANTS;
    source.slot = static_cast<uint32_t>(matrix - buffers.begin());
  }
  for (uint32_t slot = 0; engine->other_constants && slot < buffers.size(); ++slot) {
    if (buffers[slot].rows != 0 && (source.kind != Source::Kind::CONSTANTS || slot != source.slot)) {
      source.others.push_back({.slot = slot, .rows = buffers[slot].rows});
    }
  }
  return source;
}

// A scatter's inputs, or the whole of a buffer whose rows were written before: their copy on its way to the CPU. False: not made.
inline bool AskReadback(ID3D11DeviceContext* native, Readback readback, UINT bytes, const auto& copy) {
  {
    const std::unique_lock lock(readback_mutex);
    if (readbacks.size() >= MAX_READBACKS) return false;
    const auto spare = std::ranges::find_if(spare_staging, [bytes](const auto& buffer) {
      D3D11_BUFFER_DESC desc = {};
      buffer->GetDesc(&desc);
      return desc.ByteWidth >= bytes;
    });
    if (spare != spare_staging.end()) {
      readback.staging = std::move(*spare);
      spare_staging.erase(spare);
    }
  }
  if (!readback.staging) {
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    const D3D11_BUFFER_DESC desc = {.ByteWidth = std::bit_ceil(bytes), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    if (FAILED(device->CreateBuffer(&desc, nullptr, readback.staging.GetAddressOf()))) return false;
  }
  copy(readback.staging.Get());
  const std::unique_lock lock(readback_mutex);
  readbacks.push_back(std::move(readback));
  read_back.fetch_add(1, std::memory_order_relaxed);
  return true;
}

inline uint64_t ResourceOf(ID3D11View* view) {
  ComPtr<ID3D11Resource> resource;
  if (view != nullptr) {
    view->GetResource(resource.GetAddressOf());
  }
  return reinterpret_cast<uint64_t>(resource.Get());
}

// A row `scatter` wrote, unless a later one's is here.
inline void TakeRow(Table* table, uint32_t object, uint32_t row, const float* values, uint64_t scatter) {
  if (object >= table->objects.size()) {
    table->objects.resize(std::bit_ceil(object + 1u));
  }
  ObjectRow& taken = table->objects[object];
  if (taken.scatter > scatter) return;
  std::copy_n(values, 4, taken.rows.begin() + (size_t{row} * 4));
  taken.scatter = scatter;
  taken.valid = taken.valid || row == PLACE_ROWS - 1;
}

inline void TakeScatter(Table* table, const float* values, const uint32_t* numbers, uint32_t count, uint64_t scatter) {
  constexpr uint32_t LAST_ROW = 1u << 26;
  for (uint32_t row = 0; row < count; ++row) {
    if (numbers[row] % OBJECT_ROWS < PLACE_ROWS && numbers[row] < LAST_ROW) {
      TakeRow(table, numbers[row] / OBJECT_ROWS, numbers[row] % OBJECT_ROWS, values + (size_t{row} * 4), scatter);
    }
  }
}

}  // namespace internal

// The engine's scatter of changed object rows is dispatched (`groups` of its threads): what it writes, from the copies of what the game
// put into its inputs, else read back. Not `wanted` (no rays) or without room: the buffer's rows are not known any more, and read
// whole when a draw asks for one.
inline void Scattered(ID3D11DeviceContext* native, uint32_t groups, bool wanted) {
  using namespace internal;
  constexpr UINT CONSTANTS_BYTES = 32;
  constexpr size_t COUNT_AT = 28;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> inputs;
  ComPtr<ID3D11UnorderedAccessView> output;
  ComPtr<ID3D11Buffer> constants;
  native->CSGetUnorderedAccessViews(0, 1, output.GetAddressOf());
  if (!output || groups == 0) return;
  const uint64_t target = ResourceOf(output.Get());
  const auto forget = [target] {
    const std::unique_lock lock(mutex);
    tables.erase(target);
  };
  if (!wanted) {
    forget();
    return;
  }
  native->CSGetShaderResources(0, 1, inputs[0].GetAddressOf());
  native->CSGetShaderResources(1, 1, inputs[1].GetAddressOf());
  native->CSGetConstantBuffers(0, 1, constants.GetAddressOf());
  if (!inputs[0] || !inputs[1] || !constants) return;
  std::array<ComPtr<ID3D11Buffer>, 2> buffers;
  std::array<D3D11_BUFFER_DESC, 2> descs = {};
  for (size_t input = 0; input < inputs.size(); ++input) {
    ComPtr<ID3D11Resource> resource;
    inputs[input]->GetResource(resource.GetAddressOf());
    if (FAILED(resource.As(&buffers[input]))) return;
    buffers[input]->GetDesc(&descs[input]);
  }
  constexpr std::array<size_t, 2> ROW_BYTES = {16, 4};
  const UINT room = std::min({groups * SCATTER_THREADS, descs[0].ByteWidth / 16, descs[1].ByteWidth / 4});
  uint64_t scatter = 0;
  {
    const std::unique_lock lock(mutex);
    scatter = ++scatters;
    uint32_t count = room;
    const auto counted = contents.find(reinterpret_cast<uint64_t>(constants.Get()));
    bool kept = counted != contents.end() && counted->second.valid && counted->second.bytes.size() >= CONSTANTS_BYTES;
    if (kept) {
      std::memcpy(&count, counted->second.bytes.data() + COUNT_AT, sizeof(count));
      count = std::min(count, room);
    }
    std::array<const std::byte*, 2> bytes = {};
    for (size_t input = 0; input < buffers.size(); ++input) {
      Content& content = contents[reinterpret_cast<uint64_t>(buffers[input].Get())];
      const size_t used = count * ROW_BYTES[input];
      kept = kept && content.valid && content.bytes.size() >= used;
      bytes[input] = content.bytes.data();
    }
    if (kept) {
      TakeScatter(&tables[target], reinterpret_cast<const float*>(bytes[0]), reinterpret_cast<const uint32_t*>(bytes[1]), count, scatter);
    }
    for (size_t input = 0; input < buffers.size(); ++input) {
      Content& content = contents[reinterpret_cast<uint64_t>(buffers[input].Get())];
      const size_t before = content.bytes.size();
      content.bytes.resize(std::min<size_t>(descs[input].ByteWidth, std::max({SCATTER_BYTES, count * ROW_BYTES[input] * 2, before / 2})));
      content.valid = content.valid && content.bytes.size() <= before;
    }
    if (kept) return;
  }
  const bool asked = AskReadback(native, {.target = target, .scatter = scatter, .objects = room}, CONSTANTS_BYTES + (room * 20), [&](ID3D11Buffer* staging) {
    const auto range = [](UINT bytes) { return D3D11_BOX{.left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1}; };
    const D3D11_BOX count = range(CONSTANTS_BYTES);
    const D3D11_BOX numbers = range(room * 4);
    const D3D11_BOX values = range(room * 16);
    native->CopySubresourceRegion(staging, 0, 0, 0, 0, constants.Get(), 0, &count);
    native->CopySubresourceRegion(staging, 0, CONSTANTS_BYTES, 0, 0, buffers[0].Get(), 0, &values);
    native->CopySubresourceRegion(staging, 0, CONSTANTS_BYTES + (room * 16), 0, 0, buffers[1].Get(), 0, &numbers);
  });
  if (!asked) {
    forget();
    return;
  }
  const std::unique_lock lock(mutex);
  ++tables[target].coming;
}

// The rows that are back from the graphics card, without a wait. Once a frame, on the immediate context's thread.
inline void TakeReadbacks(ID3D11DeviceContext* native) {
  using namespace internal;
  const std::unique_lock readback_lock(readback_mutex);
  while (!readbacks.empty()) {
    Readback& readback = readbacks.front();
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    const HRESULT result = native->Map(readback.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
    if (result == DXGI_ERROR_WAS_STILL_DRAWING) return;
    bool done = true;
    {
      const std::unique_lock lock(mutex);
      // A buffer that went, or whose rows were given up since: nothing of it.
      const auto table = tables.find(readback.target);
      if (table != tables.end() && FAILED(result)) {
        tables.erase(table);
      } else if (table != tables.end() && !readback.whole) {
        const auto* bytes = static_cast<const std::byte*>(mapped.pData);
        const auto* values = reinterpret_cast<const float*>(bytes + 32);
        TakeScatter(&table->second, values, reinterpret_cast<const uint32_t*>(values + (size_t{readback.objects} * 4)),
                    std::min(reinterpret_cast<const uint32_t*>(bytes)[7], readback.objects), readback.scatter);
        table->second.coming -= std::min(table->second.coming, 1u);
      } else if (table != tables.end()) {
        const auto* values = static_cast<const float*>(mapped.pData);
        const uint32_t end = std::min(readback.taken + OBJECTS_A_FRAME, readback.objects);
        for (; readback.taken < end; ++readback.taken) {
          for (uint32_t row = 0; row < PLACE_ROWS; ++row) {
            TakeRow(&table->second, readback.taken, row, values + (((size_t{readback.taken} * OBJECT_ROWS) + row) * 4), readback.scatter);
          }
        }
        done = end == readback.objects;
      }
    }
    if (SUCCEEDED(result)) {
      native->Unmap(readback.staging.Get(), 0);
    }
    if (!done) return;
    if (spare_staging.size() < MAX_READBACKS) {
      spare_staging.push_back(std::move(readback.staging));
    }
    readbacks.pop_front();
  }
}

// A vertex shader's source, by its hash; null: not looked at yet (AddShader).
inline const Source* FindShader(uint32_t hash) {
  const std::unique_lock lock(internal::mutex);
  const auto found = internal::sources.find(hash);
  return (found != internal::sources.end() ? &found->second : nullptr);
}

inline const Source* AddShader(uint32_t hash, std::span<const uint8_t> code) {
  Source source = internal::Analyse(code);
  const std::unique_lock lock(internal::mutex);
  return &internal::sources.insert_or_assign(hash, std::move(source)).first->second;
}

// `key` with the 16 bytes `buffer` holds from byte `at` on (a constant register), or with their address where they aren't kept.
inline uint64_t MixConstant(uint64_t key, ID3D11Buffer* buffer, uint32_t at) {
  std::array<uint64_t, 2> values = {reinterpret_cast<uintptr_t>(buffer), at};
  {
    const std::unique_lock lock(internal::mutex);
    if (const auto content = internal::contents.find(values[0]);
        content != internal::contents.end() && content->second.valid && size_t{at} + sizeof(values) <= content->second.bytes.size()) {
      std::memcpy(values.data(), content->second.bytes.data() + at, sizeof(values));
    }
  }
  for (const uint64_t value : values) key = (key ^ value) * 1099511628211ull;
  return key;
}

// The object of the draw as bound on `native`: instances `first_instance` on, `instances` of them. `camera_position` (metres) gives the
// view's own place for a matrix that counts from it (false: not known).
inline Object ReadObject(ID3D11DeviceContext* native, ID3D11DeviceContext1* native1, const Source& source, UINT first_instance, UINT instances,
                         const auto& camera_position) {
  using namespace internal;
  Object object = {.textures = source.textures};
  if (source.kind == Source::Kind::NONE) return object;
  ComPtr<ID3D11InputLayout> bound_layout;
  native->IAGetInputLayout(bound_layout.GetAddressOf());
  std::array<ID3D11Buffer*, 14> constant_buffers = {};
  UINT constant_slots = (source.kind == Source::Kind::CONSTANTS ? source.slot + 1 : 0);
  if (!source.others.empty()) {
    constant_slots = std::max(constant_slots, source.others.back().slot + 1);
  }
  // A range of a buffer (D3D11.1) is another object's or none that is kept: not read.
  std::array<UINT, 14> first_constants = {};
  std::array<UINT, 14> constant_counts = {};
  if (constant_slots != 0 && native1 != nullptr) {
    native1->VSGetConstantBuffers1(0, constant_slots, constant_buffers.data(), first_constants.data(), constant_counts.data());
  } else if (constant_slots != 0) {
    native->VSGetConstantBuffers(0, constant_slots, constant_buffers.data());
  }
  // Only compared: the context holds them.
  for (auto* buffer : constant_buffers) {
    if (buffer != nullptr) {
      buffer->Release();
    }
  }
  if (std::ranges::any_of(first_constants, [](UINT first) { return first != 0; })) return object;
  ComPtr<ID3D11ShaderResourceView> objects_view;
  uint64_t objects_buffer = 0;
  if (source.kind == Source::Kind::OBJECT_BUFFER) {
    native->VSGetShaderResources(0, 1, objects_view.GetAddressOf());
    objects_buffer = ResourceOf(objects_view.Get());
    if (objects_buffer == 0) return object;
  }
  ComPtr<ID3D11Buffer> numbers;
  UINT stride = 0;
  UINT offset = 0;
  std::array<float, 16> rows = {};
  bool whole_wanted = false;
  uint64_t scatter = 0;
  {
    std::unique_lock lock(mutex);
    if (const auto layout = layouts.find(reinterpret_cast<uint64_t>(bound_layout.Get())); layout != layouts.end()) {
      object.vertex_slots = layout->second.slots;
      if (source.number_attribute < layout->second.attribute_slots.size() && layout->second.attribute_slots[source.number_attribute] != 0xFF) {
        object.number_slot = layout->second.attribute_slots[source.number_attribute];
      }
    }
    if (source.kind == Source::Kind::CONSTANTS) {
      const auto content = contents.find(reinterpret_cast<uint64_t>(constant_buffers[source.slot]));
      if (content == contents.end() || !content->second.valid || content->second.bytes.size() < PLACE_BYTES) return object;
      std::memcpy(rows.data(), content->second.bytes.data(), PLACE_BYTES);
    } else {
      if (object.number_slot == UINT32_MAX) return object;
      lock.unlock();
      native->IAGetVertexBuffers(object.number_slot, 1, numbers.GetAddressOf(), &stride, &offset);
      D3D11_BUFFER_DESC desc = {};
      if (!numbers) return object;
      numbers->GetDesc(&desc);
      lock.lock();
      const auto [content, first] = contents.try_emplace(reinterpret_cast<uint64_t>(numbers.Get()));
      if (first && desc.Usage != D3D11_USAGE_IMMUTABLE && desc.ByteWidth <= MAX_NUMBER_BYTES) {
        content->second.bytes.resize(desc.ByteWidth);  // kept from its next write on
      }
      object.unsure = !content->second.valid && !content->second.bytes.empty();
      if (!content->second.valid) return object;
      const auto number = [&](UINT instance) {
        const size_t at = offset + (size_t{stride} * (first_instance + instance));
        uint32_t value = UINT32_MAX;
        if (at + 4 <= content->second.bytes.size()) std::memcpy(&value, content->second.bytes.data() + at, 4);
        return value;
      };
      const uint32_t object_number = number(0);
      if (object_number == UINT32_MAX) return object;
      for (UINT instance = 1; instance < instances && !object.apart; ++instance) object.apart = number(instance) != object_number;
      if (object.apart) return object;
      Table& table = tables[objects_buffer];
      if (object_number < table.objects.size() && table.objects[object_number].valid) {
        rows = table.objects[object_number].rows;
        object.unsure = table.coming != 0;
      } else {
        object.unsure = true;
        whole_wanted = !std::exchange(table.whole_asked, true);
        scatter = scatters;
      }
    }
    uint64_t mixed = 14695981039346656037ull;
    for (const Source::Other& other : source.others) {
      const auto content = contents.find(reinterpret_cast<uint64_t>(constant_buffers[other.slot]));
      if (content == contents.end() || !content->second.valid) continue;  // the view's, or one too large to be an object's
      for (uint32_t left = other.rows; left != 0; left &= left - 1) {
        const size_t at = size_t{static_cast<uint32_t>(std::countr_zero(left))} * 16;
        if (at + 16 > content->second.bytes.size()) break;
        std::array<uint64_t, 2> values = {};
        std::memcpy(values.data(), content->second.bytes.data() + at, sizeof(values));
        for (const uint64_t value : values) mixed = (mixed ^ value) * 1099511628211ull;
      }
      mixed = (mixed ^ other.slot) * 1099511628211ull;
    }
    object.place.shape = mixed;
  }
  if (whole_wanted) {
    ComPtr<ID3D11Resource> resource;
    objects_view->GetResource(resource.GetAddressOf());
    if (ComPtr<ID3D11Buffer> buffer; SUCCEEDED(resource.As(&buffer))) {
      D3D11_BUFFER_DESC desc = {};
      buffer->GetDesc(&desc);
      AskReadback(native, {.target = objects_buffer, .scatter = scatter, .whole = true, .objects = desc.ByteWidth / 16 / OBJECT_ROWS}, desc.ByteWidth, [&](ID3D11Buffer* staging) {
        const D3D11_BOX all = {.left = 0, .top = 0, .front = 0, .right = desc.ByteWidth, .bottom = 1, .back = 1};
        native->CopySubresourceRegion(staging, 0, 0, 0, 0, buffer.Get(), 0, &all);
      });
    }
  }
  if (object.unsure) return object;
  if (engine->matrix != nullptr) {
    for (size_t row = 0; row < 3; ++row) {
      std::copy_n(rows.begin() + (row * 4), 3, object.place.axes.begin() + (row * 3));
      object.place.position[row] = rows[(row * 4) + 3] * engine->metres;
    }
    if (source.from_camera) {
      std::array<float, 3> camera = {};
      if (!camera_position(&camera)) return object;
      for (size_t axis = 0; axis < camera.size(); ++axis) object.place.position[axis] += camera[axis];
    }
  } else {
    // Its rows are what each axis becomes: the matrix's columns.
    for (size_t row = 0; row < 3; ++row) {
      for (size_t axis = 0; axis < 3; ++axis) object.place.axes[(row * 3) + axis] = rows[(axis * 4) + row];
      object.place.position[row] = rows[12 + row] * engine->metres;
    }
  }
  object.read = std::ranges::all_of(object.place.position, [](float value) { return std::isfinite(value); });
  return object;
}

// A device is going away: the buffers made on it. What stands for the game's own goes with their events.
inline void ReleaseReadbacks() {
  const std::unique_lock lock(internal::readback_mutex);
  internal::readbacks.clear();
  internal::spare_staging.clear();
}

inline void SetEngine(const Engine* engine) {
  const std::unique_lock lock(internal::mutex);
  internal::engine = engine;
  internal::sources.clear();
}

// From before the game's first buffers on: Unreal writes a standing object's constants once.
inline void Install() {
  reshade::register_event<reshade::addon_event::init_resource>(internal::OnInitResource);
  reshade::register_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
  reshade::register_event<reshade::addon_event::map_buffer_region>(internal::OnMapBuffer);
  reshade::register_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBuffer);
  reshade::register_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBuffer);
  reshade::register_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateBufferCommand);
  reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  reshade::register_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
}

inline void Uninstall() {
  reshade::unregister_event<reshade::addon_event::init_resource>(internal::OnInitResource);
  reshade::unregister_event<reshade::addon_event::destroy_resource>(internal::OnDestroyResource);
  reshade::unregister_event<reshade::addon_event::map_buffer_region>(internal::OnMapBuffer);
  reshade::unregister_event<reshade::addon_event::unmap_buffer_region>(internal::OnUnmapBuffer);
  reshade::unregister_event<reshade::addon_event::update_buffer_region>(internal::OnUpdateBuffer);
  reshade::unregister_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateBufferCommand);
  reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  reshade::unregister_event<reshade::addon_event::destroy_pipeline>(internal::OnDestroyPipeline);
}

}  // namespace twattila::object_places
