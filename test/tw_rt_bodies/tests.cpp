/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which of last frame's bodies is which of this one's (R-2735): the helper's rt_compact and rt_place with BODIES and rt_body_links on the
// graphics card, in the helper's order (rt_d3d12.hpp), over four small frames, against the table made here from who is who. Frame 2
// draws in another order: soldiers new, gone, with another cluster set, left out by the range, two with one past, one of whom the game
// draws nothing any more and one it draws in part (RT_SEVERED); carts that move, a row of equal stakes that moves up by one, a thing drawn twice at one place, meshes captured again, things kept undrawn; and the
// processor's meshes: one that stays, one of three instances, one new, one gone, one of other triangles. Frame 3 comes after a frame that no trace saw, frame 4 repeats it.
// Each planted fault has to change the table of the last frame it plays: frame 2, or 5 for the table's reset, whose lines in the
// helper are looked at too. Then a kept point on a triangle that a cut crosses: there on the part that stands, gone on the other; and the
// rays' own test (AlphaPasses) at the same points. Then the corners a hit reads: a cluster's without the low bits it is built without, a plain
// structure's whole.
// Last, rt_compact as a player's helper has it, on a tree drawn three times (whole, fading, all but gone to its card) and a grass: with far trees'
// cards in the rays the swaying copies of the two that fade are left out, their still ones stand or go by their share (tw_tree_places, `sways`);
// without cards none is, and grass, whose number there means something else, never. Where the trees sway at any distance the range takes the
// grass alone.
// tests.exe <repository> <dxc folder>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_body_map.h"
#include "../../src/games/twattila/dlaa_helper/rt_body_pairs.hpp"
#include "../../src/games/twattila/dlaa_helper/rt_compact_draws.h"
#include "../../src/games/twattila/dlaa_helper/rt_corner_places.h"
#include "../tw_rt_pt/check.hpp"
#include "../tw_rt_pt/gpu.hpp"

namespace tw_rt_pt {

using namespace twattila::dlaa_helper;

constexpr uint32_t CAPACITY = 1024;  // placed instances
constexpr uint32_t ENTRIES = CAPACITY * 2;
constexpr uint32_t RECORDS = 64;
constexpr uint32_t ROOM = 4096;  // vertices, and the texels of the placed things' rows
constexpr uint32_t FIRST_RECORD = 500;
constexpr uint32_t UNIT = 2048;  // dlaa_bridge.h RT_UNIT
constexpr uint32_t SEVERED = 1048576;  // RT_SEVERED
constexpr uint32_t UNKNOWN = 0;
constexpr uint32_t MOVED = 0x80000000;  // soldier_past.cs_5_0.hlsl: none, with a number below it that means nothing
constexpr uint32_t FREE = 0xFFFFFFFF;

struct ClusterSet {
  uint32_t clusters;
  uint32_t number;
};
constexpr std::array<ClusterSet, 3> SETS = {{{3, 7}, {2, 9}, {3, 8}}};

struct Soldier {
  uint32_t id;
  bool far_off = false;             // past the units' range
  uint32_t past = 0;                // whose past the add-on gives him (0: his own)
  uint32_t no_answer = UNKNOWN;     // what it writes where he has none
  bool cut = false;                 // all of him is cut off (SEVERED): in the lists, without a past
  bool across = false;              // the cut crosses each of his triangles: he keeps his past
};
struct Unit {
  uint32_t set;
  bool bodies;  // false: cloth
  std::vector<Soldier> soldiers;
  bool severed = false;  // its soldiers may be cut
};
struct Thing {
  uint32_t id;
  float x;
  float z = 0.f;
};
struct RigidDraw {
  uint32_t mesh;
  std::vector<Thing> things;
  bool built = false;     // its mesh captured in this request
  bool answered = true;   // false: the add-on has no records of it (grass)
  bool whole = true;      // false: some of its mesh's may stand undrawn
  bool moving = false;    // its mesh is drawn moving
};
struct GroundMesh {
  uint32_t mesh;
  uint32_t instances;
  uint32_t record;
  uint32_t triangles;
};
struct Frame {
  std::vector<Unit> units;
  std::vector<RigidDraw> rigid;
  std::vector<GroundMesh> ground;
  bool answers = true;  // the add-on's frame follows the last one's
  bool cloth = false;   // the cloth's clusters are paired by a run
  bool reset = false;   // the table is a new one (a new set of textures, or its memory was given back), the meshes are the same
};

enum class BodyFault { NONE, FIRST_RECORD_ONE_ON, PAIRS_AFTER_PLACE, NO_UNLINK, LISTS_SWAPPED, COUNT_FROM_NOTHING };

struct Desc {
  std::array<float, 12> rows;
  uint32_t id_and_mask;
  uint32_t frame_and_flags;
  uint64_t blas;
};
static_assert(sizeof(Desc) == 64);

using Table = std::vector<uint32_t>;
size_t Pair(uint32_t number) {
  return (((number & BODY_CLUSTER) != 0) ? BODY_MAP_CLUSTERS + (size_t{number & ~BODY_CLUSTER} * BODY_PAIR_BYTES) : BODY_MAP_PLACED + (size_t{number} * BODY_PAIR_BYTES)) / 4;
}

template <class T>
std::vector<uint8_t> Bytes(const T& value) {
  const auto* first = reinterpret_cast<const uint8_t*>(&value);
  return {first, first + sizeof(value)};
}

struct Kernels {
  Kernel compact;
  Kernel place;
  Kernel links;
};

// What a frame leaves for the next one's table.
struct Seen {
  std::map<uint32_t, uint32_t> soldier_records;  // by id
  std::map<uint32_t, uint32_t> thing_records;
  std::map<uint32_t, std::array<uint32_t, 2>> soldiers;  // in the rays: his first cluster, his set
  std::map<uint32_t, std::array<uint32_t, 2>> things;    // drawn: the mesh's record, the place's bits
  std::vector<Desc> descs;
  uint32_t processor = 0;
  uint32_t cloth = 0;  // the cloth's first cluster
};

class Scene {
 public:
  Scene(Gpu* gpu, const Kernels* kernels, BodyFault fault) : gpu_(gpu), kernels_(kernels), fault_(fault) {
    map_ = gpu_->Writable(MapBytes());
    answers_ = gpu_->Texture(BODY_ANSWERS_WIDTH, BODY_ANSWERS_HEIGHT, DXGI_FORMAT_R32_UINT);
    for (auto& descs : descs_) descs = gpu_->Writable(uint64_t{CAPACITY} * 64);
    state_ = gpu_->Writable(16 + (uint64_t{ENTRIES} * 4));
    scratch_ = gpu_->Writable((uint64_t{ENTRIES} * 13) + 4096);
    vertices_ = gpu_->Writable(uint64_t{ROOM} * 16);
    std::vector<std::array<float, 4>> rows;
    for (uint32_t record = 0; record < RECORDS; ++record) rows.insert(rows.end(), {{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}});
    build_rows_ = gpu_->Writable(rows.size() * 16);
    Copy(build_rows_.Get(), 0, rows.data(), rows.size() * 16);
    const std::array<uint32_t, 4> empty = {};
    Copy(state_.Get(), 0, empty.data(), sizeof(empty));
    // The sets: a triangle a cluster.
    for (const ClusterSet& set : SETS) {
      set_offsets_.push_back(static_cast<uint32_t>(sets_.size() * 4));
      for (uint32_t cluster = 0; cluster < set.clusters; ++cluster) sets_.insert(sets_.end(), {cluster * 3, 3, cluster, 1});
      sets_.insert(sets_.end(), 4, 0x01000201u);
    }
  }

  // One request; its table, and beside it the one it should be.
  std::optional<std::array<Table, 2>> Play(const Frame& frame) {
    if (frame.reset) {
      map_ = gpu_->Writable(MapBytes());
      scene_ = ((fault_ == BodyFault::COUNT_FROM_NOTHING) ? 0 : scene_) + 1;
      last_.processor = 0;  // it knows none of the processor's meshes; what is placed is still found by its place
    }
    ++scene_;
    const uint32_t list = 1 - list_;
    const uint32_t written = 1 - placed_last_;
    Seen now;
    Table expected(MapBytes() / 4, BODY_NONE);
    for (uint32_t cluster = 0; cluster < BODY_MAP_CLUSTER_ROOM; ++cluster) expected[Pair(BODY_CLUSTER | cluster) + 1] = BODY_STILL;

    // The add-on's records and answers: a number a soldier and a thing, in the order they are drawn.
    std::vector<uint32_t> answers(size_t{BODY_ANSWERS_WIDTH} * BODY_ANSWERS_HEIGHT, UNKNOWN);
    std::fill(answers.begin() + (size_t{BODY_ANSWERS_RIGID_ROW} * BODY_ANSWERS_WIDTH), answers.end(), FREE);
    std::vector<std::array<uint32_t, RT_DRAW_ROWS * 4>> draws;  // built from triangles: no places
    std::vector<std::array<float, 4>> vertices;
    uint32_t clusters = 0;
    for (const Unit& unit : frame.units) {
      const ClusterSet& set = SETS[unit.set];
      const auto first_soldier = static_cast<uint32_t>(now.soldier_records.size());
      draws.push_back({clusters, static_cast<uint32_t>(vertices.size()), set_offsets_[unit.set], set.clusters, set.clusters * 3, set.clusters, 0, 0xFFFFFFFF,
                       0, static_cast<uint32_t>(draws.size()), 2u | (unit.bodies ? UNIT : 0u) | (unit.severed ? SEVERED : 0u), 0,
                       0xFFFFFFFF, 0, unit.bodies ? first_soldier + ((fault_ == BodyFault::FIRST_RECORD_ONE_ON) ? 1u : 0u) : BODY_NONE, set.number, 0, 0, 0, 0xFFFFFFFF});
      if (!unit.bodies) now.cloth = clusters;
      for (const Soldier& soldier : unit.soldiers) {
        for (uint32_t vertex = 0; vertex < set.clusters * 3; ++vertex) {
          vertices.push_back({static_cast<float>(vertex % 3), static_cast<float>(vertex % 2), soldier.far_off ? 500.f : 10.f, (soldier.cut || (soldier.across && vertex % 3 == 0)) ? -1.f : 1.f});
        }
        if (unit.bodies) {
          const auto record = static_cast<uint32_t>(now.soldier_records.size());
          now.soldier_records[soldier.id] = record;
          const uint32_t past = (soldier.past != 0) ? soldier.past : soldier.id;
          const auto last = last_.soldier_records.find(past);
          answers[record] = (last != last_.soldier_records.end()) ? last->second + 1 : soldier.no_answer;
          if (!soldier.far_off) now.soldiers[soldier.id] = {clusters, unit.set};
          for (uint32_t cluster = 0; cluster < set.clusters; ++cluster) expected[Pair(BODY_CLUSTER | (clusters + cluster)) + 1] = BODY_NONE;
          if (const auto there = last_.soldiers.find(past); frame.answers && !soldier.far_off && !soldier.cut && there != last_.soldiers.end() && there->second[1] == unit.set) {
            for (uint32_t cluster = 0; cluster < set.clusters; ++cluster) Link(BODY_CLUSTER | (there->second[0] + cluster), BODY_CLUSTER | (clusters + cluster), &expected);
          }
        }
        clusters += set.clusters;
      }
    }
    if (frame.cloth) {
      for (uint32_t cluster = 0; cluster < 4; ++cluster) {
        expected[Pair(BODY_CLUSTER | (now.cloth + cluster)) + 1] = BODY_NONE;
        Link(BODY_CLUSTER | (last_.cloth + cluster), BODY_CLUSTER | (now.cloth + cluster), &expected);
      }
    }

    // The placed things: rt_place's table and jobs.
    std::vector<uint32_t> table(RECORDS * 2);
    std::vector<std::array<uint32_t, 8>> jobs;
    std::vector<std::array<float, 4>> rows;
    uint32_t drawn = 0;
    for (uint32_t record = 0; record < RECORDS; ++record) {
      if (!std::ranges::contains(released_, record)) table[record * 2] = (record + 1) << 16;
    }
    for (const RigidDraw& draw : frame.rigid) {
      table[draw.mesh * 2] |= (draw.whole ? 12 : 4) | (draw.moving ? 17 : 0);
      constexpr uint32_t NO_INSTANCE_VALUES = 0xFFFFF;  // rt_place's: the two bits over them are the bodies'
      jobs.push_back({drawn, static_cast<uint32_t>(draw.things.size()), static_cast<uint32_t>(rows.size()), 0, draw.mesh, 0,
                      NO_INSTANCE_VALUES | (list << 30) | (draw.built ? BODY_RIGID_NEW : 0u),
                      draw.answered ? static_cast<uint32_t>(now.thing_records.size()) + ((fault_ == BodyFault::FIRST_RECORD_ONE_ON) ? 1u : 0u) : BODY_NONE});
      for (const Thing& thing : draw.things) {
        rows.insert(rows.end(), {{1.f, 0.f, 0.f, thing.x}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, thing.z}, {}});
        if (!draw.answered) continue;
        const auto record = static_cast<uint32_t>(now.thing_records.size());
        now.thing_records[thing.id] = record;
        now.things[thing.id] = {draw.mesh, std::bit_cast<uint32_t>(thing.x)};
        if (const auto last = last_.thing_records.find(thing.id); last != last_.thing_records.end()) {
          answers[(size_t{BODY_ANSWERS_RIGID_ROW} * BODY_ANSWERS_WIDTH) + last->second] = (5u << 17) | record;  // the match's cost above it
        }
      }
      drawn += static_cast<uint32_t>(draw.things.size());
    }

    // The processor's meshes, at the start of the TLAS.
    std::vector<std::array<uint32_t, 2>> pairs;
    std::vector<Desc> processor;
    for (const GroundMesh& mesh : frame.ground) {
      PairMeshPlaces({.scene = scene_, .first = static_cast<uint32_t>(processor.size()), .count = mesh.instances, .record = mesh.record, .triangles = mesh.triangles},
                     &ground_[mesh.mesh], &pairs);
      for (uint32_t instance = 0; instance < mesh.instances; ++instance) {
        // His place says who he is, the mesh's number in its hundreds.
        const float place = static_cast<float>((mesh.mesh * 100) + instance);
        const auto same = std::ranges::find_if(last_.descs.begin(), last_.descs.begin() + last_.processor,
                                               [&](const Desc& desc) { return desc.rows[3] == place && (desc.id_and_mask & 0xFFFFFF) == mesh.record && desc.blas == mesh.triangles; });
        if (same != last_.descs.begin() + last_.processor) Link(static_cast<uint32_t>(same - last_.descs.begin()), static_cast<uint32_t>(processor.size()), &expected);
        processor.push_back({.rows = {1.f, 0.f, 0.f, place, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f}, .id_and_mask = mesh.record, .blas = mesh.triangles});
      }
    }
    now.processor = static_cast<uint32_t>(processor.size());

    // The passes, as rt_d3d12.hpp's Record.
    gpu_->Fill(answers_.Get(), 0, answers.data(), 4);
    Copy(vertices_.Get(), 0, vertices.data(), vertices.size() * 16);
    if (!Links(BODY_PASS_CLEAR, list, frame.answers ? 0u : 1u, 0, written, (MapBytes() - BODY_MAP_CLUSTERS) / 16, nullptr)) return {};
    const std::array<uint32_t, 8> header = {FIRST_RECORD, now.processor, written, scene_, FIRST_RECORD};
    const auto copy_pairs = [&] {
      Copy(map_.Get(), 0, header.data(), sizeof(header));
      Copy(map_.Get(), BODY_MAP_PLACED, pairs.data(), pairs.size() * 8);
    };
    struct Templates {
      std::array<uint32_t, 5> places = {};
      uint32_t sway_flags = 1u | (0x5640u << 16);  // SWAY_CUT, 100 metres as a half float
      std::array<float, 2> ranges = {};
      std::array<std::array<float, 4>, 3> view = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}};
    };
    static_assert(sizeof(Templates) == 80);
    const ComPtr<ID3D12Resource> set_data = gpu_->Upload(sets_.data(), sets_.size() * 4);
    const ComPtr<ID3D12Resource> draw_data = gpu_->Upload(draws.data(), draws.size() * sizeof(draws[0]));
    const ComPtr<ID3D12Resource> arguments = gpu_->Writable(uint64_t{clusters} * 64);
    std::map<std::string, Bound> bound = {
        {"sets", {.resource = set_data.Get(), .elements = static_cast<UINT>(sets_.size())}},
        {"draws", {.resource = draw_data.Get(), .elements = static_cast<UINT>(draws.size() * RT_DRAW_ROWS), .stride = 16}},
        {"template_offsets", {.resource = set_data.Get(), .elements = static_cast<UINT>(sets_.size())}},
        {"vertices_written", {.resource = vertices_.Get(), .elements = ROOM * 4}},
        {"cluster_args", {.resource = arguments.Get(), .elements = clusters * 16}},
        {"body_map_out", MapView()},
        {"body_answers", {.resource = answers_.Get(), .format = DXGI_FORMAT_R32_UINT}},
    };
    const std::array<uint32_t, 8> compact_dispatch = {static_cast<uint32_t>(draws.size()), clusters, FIRST_RECORD, list};
    if (!gpu_->Run(kernels_->compact, bound, {{"Dispatch", Bytes(compact_dispatch)}, {"Templates", Bytes(Templates{})}}, {clusters, 1, 1})) return {};
    if (fault_ != BodyFault::PAIRS_AFTER_PLACE) copy_pairs();

    Copy(descs_[written].Get(), 0, processor.data(), processor.size() * 64);
    std::vector<uint32_t> table_and_jobs = table;
    for (const auto& job : jobs) table_and_jobs.insert(table_and_jobs.end(), job.begin(), job.end());
    const ComPtr<ID3D12Resource> table_data = gpu_->Upload(table_and_jobs.data(), table_and_jobs.size() * 4);
    const ComPtr<ID3D12Resource> row_data = gpu_->Upload(rows.data(), rows.size() * 16);
    bound = {
        {"instances_before", {.resource = descs_[placed_last_].Get(), .elements = CAPACITY * 16}},
        {"rows_streamed", {.resource = row_data.Get(), .elements = static_cast<UINT>(rows.size() * 4)}},
        {"table", {.resource = table_data.Get(), .elements = static_cast<UINT>(table_and_jobs.size())}},
        {"instances_written", {.resource = descs_[written].Get(), .elements = CAPACITY * 16}},
        {"build_rows", {.resource = build_rows_.Get(), .elements = RECORDS * 3, .stride = 16}},
        {"state", {.resource = state_.Get(), .elements = 4 + ENTRIES}},
        {"scratch", {.resource = scratch_.Get(), .elements = ((ENTRIES * 13) + 4096) / 4}},
        {"body_map_out", MapView()},
        {"body_answers", {.resource = answers_.Get(), .format = DXGI_FORMAT_R32_UINT}},
    };
    std::array<uint32_t, 20> camera = {};  // in view: 25 metres to every side; there a thing of a mesh drawn whole is not kept
    camera[0] = camera[5] = std::bit_cast<uint32_t>(1.f);
    camera[15] = std::bit_cast<uint32_t>(25.f);
    camera[16] = 8;  // PLACE_OWN_MOTION, as the add-on asks: no guess by a thing's neighbours that it moved
    camera[18] = ENTRIES;
    const uint32_t items = drawn + CAPACITY;
    for (const auto& [mode, threads] : {std::pair{0u, CAPACITY}, std::pair{1u, items}, std::pair{2u, items}, std::pair{3u, items}}) {
      const std::array<uint32_t, 8> dispatch = {mode | 16u, static_cast<uint32_t>(jobs.size()), drawn, now.processor, scene_, CAPACITY, 100000u, RECORDS};
      if (!gpu_->Run(kernels_->place, bound, {{"Dispatch", Bytes(dispatch)}, {"Camera", Bytes(camera)}}, {(threads + 63) / 64, 1, 1})) return {};
    }
    if (fault_ == BodyFault::PAIRS_AFTER_PLACE) copy_pairs();
    const auto records_last = static_cast<uint32_t>(last_.thing_records.size());
    if (frame.answers && records_last != 0) {
      const uint32_t of_list = (fault_ == BodyFault::LISTS_SWAPPED) ? 1 - list : list;
      if (fault_ != BodyFault::NO_UNLINK && !Links(BODY_PASS_UNLINK, of_list, 0, records_last, written, records_last, nullptr)) return {};
      if (!Links(BODY_PASS_LINK, of_list, 0, records_last, written, records_last, nullptr)) return {};
    }
    if (frame.cloth) {
      const std::array<uint32_t, 4> run = {last_.cloth, now.cloth, 4, 0};
      const ComPtr<ID3D12Resource> runs = gpu_->Upload(run.data(), sizeof(run));
      if (!Links(BODY_PASS_CLOTH, list, 0, 1, written, 64, runs.Get())) return {};
    }

    // What stands where now, and by it the placed things' pairs.
    const std::vector<uint8_t> desc_bytes = gpu_->ReadBuffer(descs_[written].Get(), uint64_t{CAPACITY} * 64);
    const std::vector<uint8_t> map_bytes = gpu_->ReadBuffer(map_.Get(), MapBytes());
    if (desc_bytes.empty() || map_bytes.empty()) return {};
    now.descs.resize(CAPACITY);
    std::memcpy(now.descs.data(), desc_bytes.data(), desc_bytes.size());
    std::erase_if(now.descs, [&](const Desc& desc) { return desc.blas == 0; });  // the room's end
    const auto number_of = [](const Seen& seen, const std::array<uint32_t, 2>& thing) {
      for (uint32_t number = seen.processor; number < seen.descs.size(); ++number) {
        if ((seen.descs[number].id_and_mask & 0xFFFFFF) == thing[0] && std::bit_cast<uint32_t>(seen.descs[number].rows[3]) == thing[1]) return number;
      }
      return BODY_NONE;
    };
    const auto built = [&](uint32_t mesh) { return std::ranges::any_of(frame.rigid, [&](const RigidDraw& draw) { return draw.built && draw.mesh == mesh; }); };
    std::vector<uint32_t> answered_last;
    std::vector<uint32_t> answered_now;
    for (const auto& [id, thing] : now.things) {
      const auto last = last_.things.find(id);
      if (!frame.answers || last == last_.things.end() || built(thing[0]) || last->second[0] != thing[0]) continue;
      answered_last.push_back(number_of(last_, last->second));
      answered_now.push_back(number_of(now, thing));
      Link(answered_last.back(), answered_now.back(), &expected);
    }
    // The same mesh where it stood, of whom no answer speaks.
    for (uint32_t number = last_.processor; number < last_.descs.size(); ++number) {
      const uint32_t mesh = last_.descs[number].id_and_mask & 0xFFFFFF;
      const uint32_t still = number_of(now, {mesh, std::bit_cast<uint32_t>(last_.descs[number].rows[3])});
      if (still == BODY_NONE || built(mesh) || std::ranges::contains(answered_last, number) || std::ranges::contains(answered_now, still)) continue;
      Link(number, still, &expected);
    }
    std::array<Table, 2> tables = {Table(MapBytes() / 4), std::move(expected)};
    std::memcpy(tables[0].data(), map_bytes.data(), map_bytes.size());
    placed_ = static_cast<uint32_t>(now.descs.size()) - now.processor;
    last_ = std::move(now);
    list_ = list;
    placed_last_ = written;
    return tables;
  }

  // These meshes' structures are given back.
  void Release(const std::vector<uint32_t>& meshes) { released_ = meshes; }
  uint32_t Placed() const { return placed_; }
  static constexpr uint64_t MapBytes() { return uint64_t{BODY_MAP_PLACED} + (uint64_t{CAPACITY} * BODY_PAIR_BYTES); }

 private:
  // Where two have one past, or one two of today, the lowest number stays.
  static void Link(uint32_t last, uint32_t now, Table* table) {
    (*table)[Pair(last)] = std::min((*table)[Pair(last)], now);
    (*table)[Pair(now) + 1] = std::min((*table)[Pair(now) + 1], last);
  }

  Bound MapView() const { return {.resource = map_.Get(), .elements = static_cast<UINT>(MapBytes() / 4)}; }

  void Copy(ID3D12Resource* target, uint64_t offset, const void* data, size_t size) {
    if (size == 0) return;
    const ComPtr<ID3D12Resource> upload = gpu_->Upload(data, size);
    gpu_->List()->CopyBufferRegion(target, offset, upload.Get(), 0, size);
    gpu_->Execute();
  }

  bool Links(uint32_t pass, uint32_t list, uint32_t last_unknown, uint32_t count, uint32_t placed_last, uint64_t threads, ID3D12Resource* runs) {
    const std::array<uint32_t, 8> dispatch = {pass, list, last_unknown, count, placed_last};
    const auto groups = static_cast<UINT>((threads + 63) / 64);
    return gpu_->Run(kernels_->links,
                     {{"body_map_out", MapView()},
                      {"body_answers", {.resource = answers_.Get(), .format = DXGI_FORMAT_R32_UINT}},
                      {"cloth_runs", {.resource = runs, .elements = 4}},
                      {"scene_instances[0]", {.resource = descs_[0].Get(), .elements = CAPACITY * 16}},
                      {"scene_instances[1]", {.resource = descs_[1].Get(), .elements = CAPACITY * 16}}},
                     {{"Dispatch", Bytes(dispatch)}}, {std::min(groups, 65535u), (groups + 65534) / 65535, 1});
  }

  Gpu* gpu_;
  const Kernels* kernels_;
  BodyFault fault_;
  ComPtr<ID3D12Resource> map_;
  ComPtr<ID3D12Resource> answers_;
  std::array<ComPtr<ID3D12Resource>, 2> descs_;
  ComPtr<ID3D12Resource> state_;
  ComPtr<ID3D12Resource> scratch_;
  ComPtr<ID3D12Resource> vertices_;
  ComPtr<ID3D12Resource> build_rows_;
  std::vector<uint32_t> sets_;
  std::vector<uint32_t> set_offsets_;
  std::vector<uint32_t> released_;
  std::map<uint32_t, MeshPlaces> ground_;
  Seen last_;
  uint32_t scene_ = 0;
  uint32_t list_ = 0;
  uint32_t placed_last_ = 0;
  uint32_t placed_ = 0;
};

// The meshes' records: fences 10, stakes 11, carts 12, one drawn twice 13, one captured again 14, one under a new record 15 then 16,
// walls that are drawn no more 17, a new one 18, one gone with its mesh 19, plants without a record 20, one
// without a record that stands while its mesh is drawn moving 21, two plants whose places' keys have the same first half 28.
inline std::vector<Frame> Frames() {
  const Frame first = {
      .units = {{0, true, {{1}, {2}, {3}, {4}, {5}, {6, true}}}, {1, true, {{7}, {8}, {9}, {10}, {11}, {12}}}, {1, false, {{0}, {0}}}},
      .rigid = {{10, {{1, 0.f}, {2, 5.f}, {3, 10.f}}}, {11, {{4, 0.f}, {5, 1.f}, {6, 2.f}, {7, 3.f}}}, {12, {{8, 0.f}, {9, 20.f}}, false, true, false}, {13, {{10, 7.f}}}, {13, {{11, 7.f}}},
                {14, {{12, 0.f}}}, {15, {{13, 0.f}}}, {17, {{14, 100.f}, {15, 104.f}}}, {19, {{16, 0.f}}},
                {20, {{0, 30.f}, {0, 40.f}, {0, 12.f}}, false, false}, {21, {{0, 14.f}}, false, false, true, true}, {28, {{0, 2.775f, -16.965f}, {0, 13.075f, 3.265f}}, false, false}},
      .ground = {{1, 1, 40, 900}, {2, 3, 41, 20}, {3, 1, 42, 30}, {4, 1, 43, 50}, {5, 3, 44, 60}},
  };
  // The processor's: mesh 2 is gone, 6 is new, 3 has other triangles, 4 was built again; mesh 5's stood where the plants stand now, whom no
  // answer links again: pairs copied too late would take theirs.
  const Frame second = {
      .units = {{1, true, {{20}, {9}, {7}, {8, true}}}, {1, false, {{0}, {0}}}, {2, true, {{2}, {21}, {10}}},
                {0, true, {{22, false, 0, MOVED | 3}, {5}, {.id = 1, .across = true}, {.id = 3, .cut = true}, {6}}, true}, {1, true, {{30, false, 7}}}},
      .rigid = {{20, {{0, 40.f}, {0, 30.f}, {0, 12.f}}, false, false}, {12, {{9, 21.f}, {8, 2.f}}, false, true, false}, {10, {{3, 10.f}, {1, 0.f}, {2, 5.f}}}, {18, {{17, 0.f}}}, {11, {{4, 1.f}, {7, 4.f}, {5, 2.f}, {6, 3.f}}}, {13, {{11, 7.f}}},
                {13, {{10, 7.f}}}, {14, {{12, 0.f}}, true}, {16, {{13, 0.f}}, true}, {21, {{0, 14.f}}, false, false, true, true}, {28, {{0, 2.775f, -16.965f}, {0, 13.075f, 3.265f}}, false, false}},
      .ground = {{6, 1, 45, 70}, {1, 1, 40, 900}, {5, 3, 44, 60}, {3, 1, 42, 31}, {4, 1, 46, 50}},
      .cloth = true,
  };
  Frame third = second;
  for (RigidDraw& draw : third.rigid) draw.built = false;
  third.cloth = false;
  third.answers = false;
  Frame fourth = third;
  fourth.answers = true;
  // Mesh 2 again, last seen in scene 1: a count that starts anew makes that the scene just before.
  Frame fifth = third;
  fifth.reset = true;
  fifth.ground.push_back({2, 3, 41, 20});
  return {first, second, third, fourth, fifth};
}

// The shaders with one text changed, in a folder of their own beside the program: the helper's, and those of the folder above it that
// they include.
inline std::string Changed(const std::filesystem::path& sources, const std::string& name, const std::string& file, const std::string& from, const std::string& to) {
  const std::filesystem::path above = std::filesystem::current_path() / "changed" / name;
  const std::filesystem::path folder = above / "helper";
  std::filesystem::create_directories(folder);
  for (const auto& [source, target] : {std::pair{sources, folder}, std::pair{sources.parent_path(), above}}) {
    for (const auto& entry : std::filesystem::directory_iterator(source)) {
      const std::filesystem::path extension = entry.path().extension();
      if (extension != ".hlsl" && extension != ".hlsli" && extension != ".h") continue;
      std::filesystem::copy_file(entry.path(), target / entry.path().filename(), std::filesystem::copy_options::overwrite_existing);
    }
  }
  std::ifstream input(sources / file, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(input)), {});
  const size_t at = text.find(from);
  if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) return {};
  text.replace(at, from.size(), to);
  std::ofstream(folder / file, std::ios::binary) << text;
  return folder.string();
}

inline bool CompileAll(Gpu* gpu, const std::string& folder, Kernels* kernels) {
  return !folder.empty() && gpu->Compile(folder + "\\rt_compact.cs_6_5.hlsl", folder, {"BODIES"}, &kernels->compact)
         && gpu->Compile(folder + "\\rt_place.cs_6_5.hlsl", folder, {"BODIES"}, &kernels->place) && gpu->Compile(folder + "\\rt_body_links.hlsl", folder, {}, &kernels->links);
}

// The numbers of the pairs that differ: a cluster's (BODY_CLUSTER) or a place in the TLAS. The lists by record are not looked at.
inline std::vector<uint32_t> Different(const std::array<Table, 2>& tables) {
  std::vector<uint32_t> numbers;
  const auto look = [&](uint32_t number) {
    if (!std::ranges::equal(std::span(tables[0]).subspan(Pair(number), 2), std::span(tables[1]).subspan(Pair(number), 2))) numbers.push_back(number);
  };
  for (uint32_t cluster = 0; cluster < BODY_MAP_CLUSTER_ROOM; ++cluster) look(BODY_CLUSTER | cluster);
  for (uint32_t placed = 0; placed < CAPACITY; ++placed) look(placed);
  return numbers;
}

inline uint32_t Known(const Table& table, bool clusters) {
  uint32_t known = 0;
  for (uint32_t number = 0; number < (clusters ? 1000u : CAPACITY); ++number) {
    const uint32_t now = (clusters ? BODY_CLUSTER : 0u) | number;
    const uint32_t last = table[Pair(now) + 1];
    known += (last < BODY_STILL && table[Pair(last)] == now) ? 1u : 0u;
  }
  return known;
}

inline void Faulty(Gpu* gpu, const Kernels& kernels, const std::string& name, BodyFault fault, size_t played = 2) {
  Scene scene(gpu, &kernels, fault);
  size_t different = 0;
  const std::vector<Frame> frames = Frames();
  for (size_t index = 0; index < played; ++index) {
    if (index == 1) scene.Release({15, 19});
    const auto tables = scene.Play(frames[index]);
    if (!tables) {
      Check(false, name + ": played");
      return;
    }
    different = Different(*tables).size();
  }
  Check(different != 0, std::format("planted fault '{}' is seen: {} pairs differ", name, different));
}

// How many of the kept points on a triangle whose first corner is cut off (-1; the others 1: gone where they weigh less than half together) get
// another answer than by hand: as a cluster that may be cut, as one that may not, as an alpha-tested one with its first corner marked and
// without a mark (no texture is bound: solid, as one that is not on the card yet); on one whose second corner is cut off (gone where that
// weighs more than half); and as the marked one once more, while the game fades it out. BodyPlace's answer (1) and AlphaPasses' (2). FREE: not run.
inline uint32_t KeptPoints(Gpu* gpu, const std::filesystem::path& test, const std::string& helper) {
  Kernel kernel;
  if (helper.empty() || !gpu->Compile((test / "kept_point.hlsl").string(), helper, {}, &kernel)) return FREE;
  constexpr uint32_t MASKED = 1u << 16;  // rt_scene.hlsli RECORD_MASKED, in a record's third word
  constexpr uint32_t CUT = 0x80000000u;  // RECORD_SEVERED
  constexpr uint32_t FADES = 0x800000u | 0x200000u | (255u << 13u);  // rt_fade_word.hlsli: by a number a pixel, all of them, without its mask
  // The clusters' records from 1 on, as the map says.
  constexpr std::array<std::array<uint32_t, 4>, 7> RECORDS_HELD = {{{}, {0, CORNER_STATIC_TRIANGLES, 0, CUT}, {0, CORNER_STATIC_TRIANGLES, 0, 0},
                                                                   {0, CORNER_STATIC_TRIANGLES, MASKED, CUT}, {0, CORNER_STATIC_TRIANGLES, MASKED, CUT},
                                                                   {0, CORNER_STATIC_TRIANGLES, 0, CUT}, {0, CORNER_STATIC_TRIANGLES, MASKED, CUT}}};
  std::vector<std::array<float, 4>> corners;
  for (const auto& [first, second] : {std::pair{-1.f, 1.f}, std::pair{-1.f, 1.f}, std::pair{std::bit_cast<float>(RT_SEVERED_UV), 1.f}, std::pair{1.f, 1.f}, std::pair{1.f, -1.f}, std::pair{std::bit_cast<float>(RT_SEVERED_UV), 1.f}}) {
    corners.insert(corners.end(), {{0.f, 0.f, 0.f, first}, {1.f, 0.f, 0.f, second}, {0.f, 1.f, 0.f, 1.f}});
  }
  // The still meshes' pool: what a planted fault reads there stands.
  constexpr std::array<float, 3> STILL = {1.f, 1.f, 1.f};
  std::array<std::array<uint32_t, 2>, RECORDS_HELD.size()> places = {};
  std::vector<std::array<uint32_t, 4>> points;
  std::vector<uint32_t> expected;
  for (uint32_t cluster = 0; cluster < 6; ++cluster) {
    places[cluster + 1] = {cluster * 3, CORNERS_IN_ORDER};
    for (const auto& [second, third] : {std::pair{0.05f, 0.05f}, std::pair{0.4f, 0.05f}, std::pair{0.2f, 0.25f}, std::pair{0.3f, 0.3f}, std::pair{0.9f, 0.05f}, std::pair{0.05f, 0.9f}}) {
      const auto step = [](float value) { return static_cast<uint32_t>(std::lround(value * 65535.f)); };
      points.push_back({BODY_CLUSTER | cluster, 0, step(second) | (step(third) << 16), (cluster == 5) ? FADES : 0u});
      expected.push_back((cluster == 1 || cluster == 3 || (cluster == 0 && second + third > 0.5f) || (cluster == 4 && second < 0.5f)) ? 3u : 0u);
    }
  }
  const auto count = static_cast<UINT>(points.size());
  const uint32_t first_record = 1;
  const uint64_t pool_bytes = uint64_t{CORNER_PLACES_OFFSET} + sizeof(places);
  const ComPtr<ID3D12Resource> record_data = gpu->Upload(RECORDS_HELD.data(), sizeof(RECORDS_HELD));
  const ComPtr<ID3D12Resource> corner_data = gpu->Upload(corners.data(), corners.size() * 16);
  const ComPtr<ID3D12Resource> still_data = gpu->Upload(STILL.data(), sizeof(STILL));
  const ComPtr<ID3D12Resource> point_data = gpu->Upload(points.data(), points.size() * 16);
  const ComPtr<ID3D12Resource> place_data = gpu->Upload(places.data(), sizeof(places));
  const ComPtr<ID3D12Resource> first_data = gpu->Upload(&first_record, sizeof(first_record));
  const ComPtr<ID3D12Resource> pool = gpu->Writable(pool_bytes);
  const ComPtr<ID3D12Resource> map = gpu->Writable(BODY_MAP_CLUSTERS);
  const ComPtr<ID3D12Resource> unused = gpu->Writable(256);
  const ComPtr<ID3D12Resource> answers = gpu->Writable(uint64_t{count} * 4);
  gpu->List()->CopyBufferRegion(pool.Get(), CORNER_PLACES_OFFSET, place_data.Get(), 0, sizeof(places));
  gpu->List()->CopyBufferRegion(map.Get(), BODY_MAP_FIRST_CLUSTER_RECORD, first_data.Get(), 0, sizeof(first_record));
  gpu->Execute();
  if (!gpu->Run(kernel,
                {{"records", {.resource = record_data.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = static_cast<UINT>(RECORDS_HELD.size())}},
                 {"scene_pieces[0]", {.resource = corner_data.Get(), .elements = static_cast<UINT>(corners.size() * 4)}},
                 {"uv_pool", {.resource = still_data.Get(), .elements = static_cast<UINT>(STILL.size())}},
                 {"position_pool", {.resource = pool.Get(), .elements = static_cast<UINT>(pool_bytes / 4)}},
                 {"cluster_sets", {.resource = unused.Get(), .elements = 64}},
                 {"body_map", {.resource = map.Get(), .elements = BODY_MAP_CLUSTERS / 4}},
                 {"scene_instances[0]", {.resource = unused.Get(), .elements = 64}},
                 {"scene_instances[1]", {.resource = unused.Get(), .elements = 64}},
                 {"kept_points", {.resource = point_data.Get(), .elements = count, .stride = 16}},
                 {"answers_written", {.resource = answers.Get(), .elements = count, .stride = 4}}},
                {}, {count, 1, 1})) {
    return FREE;
  }
  const std::vector<uint8_t> bytes = gpu->ReadBuffer(answers.Get(), uint64_t{count} * 4);
  if (bytes.empty()) return FREE;
  std::vector<uint32_t> said(count);
  std::memcpy(said.data(), bytes.data(), bytes.size());
  uint32_t wrong = 0;
  for (uint32_t point = 0; point < count; ++point) wrong += (said[point] != expected[point]) ? 1u : 0u;
  return wrong;
}

// The last words of the clusters' arguments (1: left out): a tree of one triangle at three places, their rows' 4th texels saying 0, 0.3 and 1 of
// it are gone, then a grass that says 0.3.
inline std::optional<std::array<uint32_t, 4>> LeftOut(Gpu* gpu, const Kernel& compact, uint32_t sway_flags, float sway_range = 0.f) {
  constexpr uint32_t CORNERS = 12;  // three an instance, the rows behind them
  constexpr uint32_t NO_UVS = 0xFFFFFFFF;
  constexpr uint32_t GRASS = 64;  // dlaa_bridge.h RT_GRASS
  constexpr std::array<uint32_t, 6> SET = {0, 3, 0, 1, 0x00020100, 0};
  constexpr uint32_t NO_TWIN = 0xFFFFFFFF;
  constexpr std::array<std::array<uint32_t, RT_DRAW_ROWS * 4>, 2> DRAWS = {{{0, 0, 0, 1, 3, 1, 0, NO_UVS, 0, 0, 0, 0, RT_ROWS_IN_PIECE | CORNERS, 0, BODY_NONE, 0, 0, 0, 0, NO_TWIN},
                                                                            {3, 9, 0, 1, 3, 1, 0, NO_UVS, 0, 1, GRASS, 0, RT_ROWS_IN_PIECE | (CORNERS + 12), 0, BODY_NONE, 0, 0, 0, 0, NO_TWIN}}};
  std::vector<std::array<float, 4>> texels;
  for (uint32_t corner = 0; corner < CORNERS; ++corner) texels.push_back({static_cast<float>(corner % 3), static_cast<float>(corner % 2), 0.f, 0.f});
  for (const float gone : {0.f, 0.3f, 1.f, 0.3f}) texels.insert(texels.end(), {{1.f, 0.f, 0.f, 5.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 5.f}, {0.f, 0.f, 0.f, gone}});
  const ComPtr<ID3D12Resource> set = gpu->Upload(SET.data(), sizeof(SET));
  const ComPtr<ID3D12Resource> draws = gpu->Upload(DRAWS.data(), sizeof(DRAWS));
  const ComPtr<ID3D12Resource> rows = gpu->Upload(texels.data(), texels.size() * 16);
  const ComPtr<ID3D12Resource> vertices = gpu->Writable(texels.size() * 16);
  const ComPtr<ID3D12Resource> arguments = gpu->Writable(uint64_t{4} * 64);
  gpu->List()->CopyBufferRegion(vertices.Get(), 0, rows.Get(), 0, texels.size() * 16);
  gpu->Execute();
  const std::array<uint32_t, 8> dispatch = {static_cast<uint32_t>(DRAWS.size()), 4, FIRST_RECORD};
  std::array<uint32_t, 20> templates = {};
  templates[5] = sway_flags;
  templates[6] = std::bit_cast<uint32_t>(sway_range);
  templates[18] = std::bit_cast<uint32_t>(1.f);  // the view looks along z: all four stand five metres off
  if (!gpu->Run(compact,
                {{"sets", {.resource = set.Get(), .elements = static_cast<UINT>(SET.size())}},
                 {"draws", {.resource = draws.Get(), .elements = static_cast<UINT>(DRAWS.size() * RT_DRAW_ROWS), .stride = 16}},
                 {"vertices_written", {.resource = vertices.Get(), .elements = static_cast<UINT>(texels.size() * 4)}},
                 {"cluster_args", {.resource = arguments.Get(), .elements = 4 * 16}}},
                {{"Dispatch", Bytes(dispatch)}, {"Templates", Bytes(templates)}}, {4, 1, 1})) {
    return {};
  }
  const std::vector<uint8_t> bytes = gpu->ReadBuffer(arguments.Get(), uint64_t{4} * 64);
  if (bytes.empty()) return {};
  std::array<uint32_t, 4> left_out;
  for (size_t cluster = 0; cluster < left_out.size(); ++cluster) std::memcpy(&left_out[cluster], bytes.data() + (cluster * 64) + 60, 4);
  return left_out;
}

// How many corner words TriangleCorners reads otherwise than their structure has them, 9 a record: a cluster by its bytes, one in order, a plain
// structure in order. FREE: not run.
inline uint32_t CornerBits(Gpu* gpu, const std::filesystem::path& test, const std::string& helper) {
  Kernel kernel;
  if (helper.empty() || !gpu->Compile((test / "corner_bits.hlsl").string(), helper, {}, &kernel)) return FREE;
  constexpr uint32_t KEPT = ~((1u << CLUSTER_POSITION_BITS) - 1u);
  constexpr std::array<uint8_t, 3> BYTES = {2, 0, 1};
  constexpr uint32_t FIRST_BYTE = 6;  // the three lie in two words
  constexpr uint32_t WORDS = 27;
  // Each number with all of its last seven bits: a bit cut or kept wrongly shows.
  std::array<std::array<uint32_t, 4>, 3> corners = {};
  for (uint32_t corner = 0; corner < 3; ++corner) {
    for (uint32_t axis = 0; axis < 3; ++axis) {
      const float place = 900.f + static_cast<float>((corner * 3) + axis);
      corners[corner][axis] = std::bit_cast<uint32_t>((axis == 2) ? -place : place) | 0x7Fu;
    }
  }
  std::array<uint8_t, 16> bytes = {};
  std::ranges::copy(BYTES, bytes.begin() + FIRST_BYTE);
  constexpr std::array<std::array<uint32_t, 2>, 3> PLACES = {{{0, FIRST_BYTE}, {0, CORNERS_IN_ORDER_CUT}, {0, CORNERS_IN_ORDER}}};
  constexpr std::array<uint32_t, 4> MOVES = {0, CORNER_STATIC_TRIANGLES, 0, 0};
  const std::array<std::array<uint32_t, 4>, 3> records = {MOVES, MOVES, MOVES};
  std::vector<uint32_t> expected;
  for (uint32_t record = 0; record < 3; ++record) {
    for (uint32_t corner = 0; corner < 3; ++corner) {
      for (uint32_t axis = 0; axis < 3; ++axis) expected.push_back(corners[record == 0 ? BYTES[corner] : corner][axis] & (record == 2 ? 0xFFFFFFFFu : KEPT));
    }
  }
  const uint64_t pool_bytes = uint64_t{CORNER_PLACES_OFFSET} + sizeof(PLACES);
  const ComPtr<ID3D12Resource> record_data = gpu->Upload(records.data(), sizeof(records));
  const ComPtr<ID3D12Resource> corner_data = gpu->Upload(corners.data(), sizeof(corners));
  const ComPtr<ID3D12Resource> byte_data = gpu->Upload(bytes.data(), sizeof(bytes));
  const ComPtr<ID3D12Resource> place_data = gpu->Upload(PLACES.data(), sizeof(PLACES));
  const ComPtr<ID3D12Resource> pool = gpu->Writable(pool_bytes);
  const ComPtr<ID3D12Resource> read = gpu->Writable(WORDS * 4);
  gpu->List()->CopyBufferRegion(pool.Get(), CORNER_PLACES_OFFSET, place_data.Get(), 0, sizeof(PLACES));
  if (!gpu->Execute()
      || !gpu->Run(kernel,
                   {{"records", {.resource = record_data.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = 3}},
                    {"scene_pieces[0]", {.resource = corner_data.Get(), .elements = 12}},
                    {"position_pool", {.resource = pool.Get(), .elements = static_cast<UINT>(pool_bytes / 4)}},
                    {"cluster_sets", {.resource = byte_data.Get(), .elements = 4}},
                    {"corners_read", {.resource = read.Get(), .elements = WORDS, .stride = 4}}},
                   {}, {3, 1, 1})) {
    return FREE;
  }
  const std::vector<uint8_t> answer = gpu->ReadBuffer(read.Get(), WORDS * 4);
  if (answer.empty()) return FREE;
  std::array<uint32_t, WORDS> words = {};
  std::memcpy(words.data(), answer.data(), sizeof(words));
  uint32_t wrong = 0;
  for (uint32_t word = 0; word < WORDS; ++word) wrong += (words[word] != expected[word]) ? 1u : 0u;
  return wrong;
}

// The helper's lines that give the table a new value: all of them, and those that lose the count of the scenes.
inline std::array<uint32_t, 2> Resets(const std::string& host) {
  constexpr std::string_view RESET = "body_table_ = {";
  std::array<uint32_t, 2> resets = {};
  for (size_t at = host.find(RESET); at != std::string::npos; at = host.find(RESET, at + 1)) {
    ++resets[0];
    resets[1] += host.substr(at, host.find("};", at) - at).contains(".scene = body_table_.scene") ? 0u : 1u;
  }
  return resets;
}

}  // namespace tw_rt_pt

int main(int count, char** arguments) {
  using namespace tw_rt_pt;
  if (count < 3) return 2;
  const std::filesystem::path sources = std::filesystem::path(arguments[1]) / "src\\games\\twattila\\dlaa_helper";
  Gpu gpu;
  Kernels kernels;
  if (!gpu.Create(arguments[2]) || !CompileAll(&gpu, sources.string(), &kernels)) {
    std::printf("FAIL no device or no shader\n");
    return 1;
  }
  {
    Scene scene(&gpu, &kernels, BodyFault::NONE);
    const std::vector<Frame> frames = Frames();
    // Counted by hand. Clusters: frame 2: soldiers 9 and 7 (2 each; 30 has 7's past too), 5 and 1 (3 each; 1 is cut across, 3 is cut off), the cloth's 4; frame 4: the
    // 11 in the rays but 30 and 3, 3 of 2 clusters and 7 of 3. The TLAS: frame 2: 4 of the processor's, 3 plants (one in view), the 2 whose keys are alike, 2 carts,
    // 3 fences, 4 stakes, the one drawn twice, 2 walls out of view, the one of a moving mesh; frames 3 and 4: the processor's 7, and all 23 that
    // are placed (the carts' old places too); frame 5, with a new table: those that are placed.
    constexpr std::array<uint32_t, 5> CLUSTERS_KNOWN = {0, 14, 0, 27, 0};
    constexpr std::array<uint32_t, 5> THINGS_KNOWN = {0, 22, 30, 30, 23};
    for (size_t index = 0; index < frames.size(); ++index) {
      if (index == 1) scene.Release({15, 19});
      const auto tables = scene.Play(frames[index]);
      if (!tables) {
        Check(false, "the card played the frame");
        return 1;
      }
      const std::vector<uint32_t> different = Different(*tables);
      Check(different.empty(), std::format("frame {}: every pair is the one made here from who is who ({} differ{})", index + 1, different.size(),
                                           different.empty() ? "" : std::format("; the first {:08x}: {:08x} {:08x} for {:08x} {:08x}", different[0], (*tables)[0][Pair(different[0])],
                                                                                (*tables)[0][Pair(different[0]) + 1], (*tables)[1][Pair(different[0])], (*tables)[1][Pair(different[0]) + 1])));
      const std::array<uint32_t, 2> known = {Known((*tables)[0], true), Known((*tables)[0], false)};
      Check(known[0] == CLUSTERS_KNOWN[index] && known[1] == THINGS_KNOWN[index],
            std::format("frame {}: known clusters {} ({} by hand), things in the TLAS {} ({} by hand), {} placed", index + 1, known[0], CLUSTERS_KNOWN[index], known[1],
                        THINGS_KNOWN[index], scene.Placed()));
    }
  }
  Faulty(&gpu, kernels, "every draw's first record one too high", BodyFault::FIRST_RECORD_ONE_ON);
  Faulty(&gpu, kernels, "wiring: the processor's pairs copied after rt_place", BodyFault::PAIRS_AFTER_PLACE);
  Faulty(&gpu, kernels, "wiring: the links by place not taken back before the answers'", BodyFault::NO_UNLINK);
  Faulty(&gpu, kernels, "wiring: this frame's list and last frame's swapped", BodyFault::LISTS_SWAPPED);
  Faulty(&gpu, kernels, "wiring: the count of the scenes starts anew with a new table", BodyFault::COUNT_FROM_NOTHING, 5);
  {
    std::ifstream input(sources / "rt_d3d12.hpp", std::ios::binary);
    std::string host((std::istreambuf_iterator<char>(input)), {});
    const std::array<uint32_t, 2> resets = Resets(host);
    Check(resets[0] >= 4 && resets[1] == 0, std::format("the helper keeps the count of the scenes at each of the table's {} resets ({} lose it)", resets[0], resets[1]));
    host += "body_table_ = {};";
    Check(Resets(host)[1] == 1, "planted fault 'a reset that loses the count' is seen");
  }
  for (const auto& [name, file, from, to] :
       {std::array<std::string, 4>{"set", "rt_compact.cs_6_5.hlsl", "there.x != BODY_NONE && there.y == body.y", "there.x != BODY_NONE"},
        std::array<std::string, 4>{"left_out", "rt_compact.cs_6_5.hlsl", "if (left_out || record >= BODY_SOLDIER_ROOM) return;", "if (record >= BODY_SOLDIER_ROOM) return;"},
        std::array<std::string, 4>{"gone", "rt_compact.cs_6_5.hlsl", "set_cluster, left_out, !gone);", "set_cluster, left_out, true);"},
        std::array<std::string, 4>{"cut_across", "rt_compact.cs_6_5.hlsl", "set_cluster, left_out, !gone);", "set_cluster, left_out, !cut);"},
        std::array<std::string, 4>{"half_key", "rt_place.cs_6_5.hlsl", "scratch.Load(ScratchChecks() + slot * 4u) == key.y) return slot + 1u;", "true) return slot + 1u;"},
        std::array<std::string, 4>{"in_view", "rt_place.cs_6_5.hlsl", "if (slot_word == 0u && item >= instance_count", "if (false && item >= instance_count"},
        std::array<std::string, 4>{"moving", "rt_place.cs_6_5.hlsl", "if ((blas.x | blas.y) != 0u) {", "if ((blas.x | blas.y) != 0u && (blas.x & 1u) == 0u) {"}}) {
    Kernels changed;
    if (!CompileAll(&gpu, Changed(sources, name, file, from, to), &changed)) {
      Check(false, "the planted fault '" + name + "' compiles");
      continue;
    }
    Faulty(&gpu, changed, name + " not looked at", BodyFault::NONE);
  }
  const std::filesystem::path test = std::filesystem::path(arguments[1]) / "test\\tw_rt_bodies";
  const uint32_t wrong = KeptPoints(&gpu, test, sources.string());
  Check(wrong == 0, std::format("a kept point is gone where the cut took it, and only there ({:d} of 36 wrong)", static_cast<int32_t>(wrong)));
  // How many of the 36 each planted fault has to get wrong, by hand.
  struct KeptFault {
    std::string name;
    std::string file;
    std::string from;
    std::string to;
    uint32_t wrong = 0;
  };
  for (const auto& [name, file, from, to, by_hand] :
       {KeptFault{"kept_not_asked", "rt_body_place.hlsli", " && (!MayBeCut(held) || StandsAt(TriangleUvs(record, primitive), ((held.z >> 16) & RECORD_MASKED) != 0u, barycentrics))", "", 16},
        KeptFault{"weights_turned", "rt_scene.hlsli", "float3(1.f - barycentrics.x - barycentrics.y, barycentrics)", "float3(1.f - barycentrics.x - barycentrics.y, barycentrics.yx)", 2},
        KeptFault{"mark_not_asked", "rt_scene.hlsli", "  if (!or(asks_mask, MayBeCut(record))) return true;", "", 3},
        KeptFault{"leaf_as_solid", "rt_scene.hlsli", "StandsAt(packed_uvs, leaf, barycentrics)", "StandsAt(packed_uvs, asks_mask, barycentrics)", 6},
        KeptFault{"fade_keeps_cut_off", "rt_scene.hlsli", "if ((instance_word & FADE_ASKS_MASK) == 0u) asks_mask = false;", "if ((instance_word & FADE_ASKS_MASK) == 0u) return true;", 6},
        KeptFault{"still_pool_for_all", "rt_scene.hlsli", "if (record.y + primitive < CORNER_STATIC_TRIANGLES) {", "if (true) {", 16}}) {
    const uint32_t planted = KeptPoints(&gpu, test, Changed(sources, name, file, from, to));
    Check(planted == by_hand, std::format("planted fault '{}': {} of 36 points wrong ({:d})", name, by_hand, static_cast<int32_t>(planted)));
  }
  const uint32_t bits_wrong = CornerBits(&gpu, test, sources.string());
  Check(bits_wrong == 0, std::format("a hit's corners are its structure's, bit for bit ({:d} of 27 words wrong)", static_cast<int32_t>(bits_wrong)));
  // The two clusters' 18 words; the plain structure's 9.
  for (const auto& [name, to, words] : {std::tuple{"corners_uncut", "false ? ", 18u}, std::tuple{"plain_cut_too", "true ? ", 9u}}) {
    const uint32_t seen = CornerBits(&gpu, test, Changed(sources, name, "rt_scene.hlsli", "(place.y != CORNERS_IN_ORDER) ? ", to));
    Check(seen == words, std::format("planted fault '{}': {} words wrong ({:d})", name, words, static_cast<int32_t>(seen)));
  }
  {
    constexpr uint32_t SWAY = 1;    // rt_sway.hlsli SWAY_CUT
    constexpr uint32_t CARDS = 64;  // rt_compact's PLACE_CARDS
    constexpr uint32_t TREES_WHOLE = 128;  // its SWAY_TREES_WHOLE
    constexpr std::array<uint32_t, 4> NONE_OUT = {0, 0, 0, 0};
    constexpr std::array<uint32_t, 4> FADING_OUT = {0, 1, 1, 0};
    constexpr std::array<uint32_t, 4> ALL_OUT = {1, 1, 1, 1};
    constexpr std::array<uint32_t, 4> ALL_BUT_WHOLE_OUT = {0, 1, 1, 1};
    const auto compile = [&](const std::string& folder, Kernel* kernel) { return !folder.empty() && gpu.Compile(folder + "\\rt_compact.cs_6_5.hlsl", folder, {}, kernel); };
    Kernel compact;
    Kernel changed;
    Kernel ranged;
    if (!compile(sources.string(), &compact)
        || !compile(Changed(sources, "swaying_copy", "rt_compact.cs_6_5.hlsl", "(sway_flags & PLACE_CARDS) != 0u && !grass", "false && !grass"), &changed)
        || !compile(Changed(sources, "any_distance", "rt_compact.cs_6_5.hlsl", "(grass || (sway_flags & SWAY_TREES_WHOLE) == 0u)", "true"), &ranged)) {
      Check(false, "rt_compact as a player's helper has it compiles, and with its planted fault");
    } else {
      Check(LeftOut(&gpu, compact, SWAY | CARDS) == FADING_OUT, "with cards in the rays the swaying copies of the two fading trees are left out, the whole one's and the grass's are not");
      Check(LeftOut(&gpu, compact, SWAY) == NONE_OUT, "without cards none is left out");
      Check(LeftOut(&gpu, changed, SWAY | CARDS) == NONE_OUT, "planted fault 'a fading tree keeps its swaying copy' is seen");
      Check(LeftOut(&gpu, compact, SWAY | CARDS, 1.f) == ALL_OUT, "past the range all four are left out");
      Check(LeftOut(&gpu, compact, SWAY | CARDS | TREES_WHOLE, 1.f) == ALL_BUT_WHOLE_OUT, "at any distance the range takes the grass alone, the share the fading trees");
      Check(LeftOut(&gpu, ranged, SWAY | CARDS | TREES_WHOLE, 1.f) == ALL_OUT, "planted fault 'the range takes trees that sway at any distance' is seen");
    }
  }
  gpu.PrintMessages();
  std::printf("%s: %d failures\n", (failures == 0) ? "PASS" : "FAIL", failures);
  return (failures == 0) ? 0 : 1;
}
