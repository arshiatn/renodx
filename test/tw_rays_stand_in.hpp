/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

// The rays' helper for the capture tests: what the add-on sends goes to the helper's own shaders on the graphics card (rt_kept_boxes and
// rt_place, tw_kept_casters/place_card.hpp) and their instance list is read back. Around them, as dlaa_helper/rt_d3d12.hpp has it: a
// still mesh by its key with its record, captured again under its key it is replaced, one not placed stays until it isn't drawn for 300
// frames; dynamic ones are the frame's alone; the records' bits and the jobs' flags. No ray structure is built. Its rooms for still meshes
// (TestRoom) are as large as a test says; what has none is refused and told `answer_late` traces later (ReadRoomForTest).
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"
#include "test/tw_kept_casters/place_card.hpp"

namespace twattila::dlaa_bridge {
// rt_d3d12.hpp's rooms for still meshes and what it tells of them: ranges by first fit, a mesh's places back PLACES_BACK traces after it
// went, its structure STRUCTURES_BACK after.
struct TestRoom {
  static constexpr uint64_t PLACES_BACK = 2;
  static constexpr uint64_t STRUCTURES_BACK = 4;
  struct Pool {
    std::map<uint32_t, uint32_t> free;  // first -> count
    bool Take(uint32_t count, uint32_t* first) {
      if (count == 0) return true;
      const auto range = std::ranges::find_if(free, [&](const auto& entry) { return entry.second >= count; });
      if (range == free.end()) return false;
      *first = range->first;
      const uint32_t left = range->second - count;
      free.erase(range);
      if (left != 0) free[*first + count] = left;
      return true;
    }
    void Give(uint32_t first, uint32_t count) {
      if (count == 0) return;
      auto range = free.emplace(first, count).first;
      if (const auto next = std::next(range); next != free.end() && range->first + range->second == next->first) {
        range->second += next->second;
        free.erase(next);
      }
      if (range != free.begin()) {
        if (const auto before = std::prev(range); before->first + before->second == range->first) {
          before->second += range->second;
          free.erase(range);
        }
      }
    }
    [[nodiscard]] uint32_t Left() const {
      uint32_t sum = 0;
      for (const auto& [first, count] : free) sum += count;
      return sum;
    }
    [[nodiscard]] uint32_t Run() const {
      uint32_t most = 0;
      for (const auto& [first, count] : free) most = std::max(most, count);
      return most;
    }
  };
  struct Taken {
    uint32_t first = 0;
    uint32_t triangles = 0;
    uint32_t first_corner = 0;
    uint32_t corners = 0;
  };
  struct Leaving {
    uint64_t trace = 0;
    uint32_t frame = 0;  // of the add-on
    Taken taken;
    bool places_back = false;
  };
  struct Refused {
    uint32_t frame = 0;
    uint64_t trace = 0;
    uint64_t key = 0;
  };
  struct LetGo {
    uint64_t key = 0;
    uint64_t drawn = 0;  // the trace it was last drawn in
    uint64_t trace = 0;
  };
  bool on = false;  // false: room for everything
  uint32_t records = 0;
  Pool triangles;
  Pool corners;
  uint64_t structures = UINT64_MAX;  // the memory for them, in triangles
  uint32_t answer_late = 1;          // 1: the Update right behind a trace knows its answer
  std::function<bool(const RtCapture&)> refuse;  // these have no room, whatever is free
  std::map<uint64_t, Taken> taken;
  std::vector<Leaving> leaving;
  std::deque<RoomAnswer> answers;  // not told yet, the oldest first
  bool no_structures = false;
  std::vector<Refused> refused;  // all so far
  std::vector<LetGo> let_go;     // by TraceRequest::kept_frames and room_cut

  void Leave(uint64_t key, uint64_t trace, uint32_t frame) {
    const auto had = taken.find(key);
    if (had == taken.end()) return;
    leaving.push_back({.trace = trace, .frame = frame, .taken = had->second});
    taken.erase(had);
  }
  void GiveBack(uint64_t trace) {
    for (Leaving& mesh : leaving) {
      if (!mesh.places_back && mesh.trace + PLACES_BACK <= trace) {
        mesh.places_back = true;
        ++records;
        triangles.Give(mesh.taken.first, mesh.taken.triangles);
        corners.Give(mesh.taken.first_corner, mesh.taken.corners);
      }
      if (mesh.trace + STRUCTURES_BACK <= trace && structures != UINT64_MAX) structures += mesh.taken.triangles;
    }
    std::erase_if(leaving, [&](const Leaving& mesh) { return mesh.trace + STRUCTURES_BACK <= trace; });
  }
  // A new place for `capture`, the old one still there [rt_d3d12.hpp: the new one is built before the old one goes].
  bool Take(const RtCapture& capture, Taken* place) {
    if (refuse && refuse(capture)) return false;
    *place = {.triangles = capture.vertex_count / 3, .corners = ((capture.flags & RT_FOLIAGE) != 0 ? capture.vertex_count : 0u)};
    if (records == 0 || !triangles.Take(place->triangles, &place->first)) return false;
    const bool cut_out_room = corners.Take(place->corners, &place->first_corner);
    if (cut_out_room && structures >= place->triangles) {
      if (structures != UINT64_MAX) structures -= place->triangles;
      --records;
      no_structures = false;
      return true;
    }
    no_structures = no_structures || cut_out_room;
    triangles.Give(place->first, place->triangles);
    if (cut_out_room) corners.Give(place->first_corner, place->corners);
    return false;
  }
};
struct TestScene {
  using Corner = std::array<float, 3>;
  using Triangle = std::array<Corner, 3>;
  struct Still {
    uint64_t drawn = 0;
    std::vector<Triangle> triangles;  // as captured, in the world
    bool placed = false;
    bool listed = false;
    bool moved = false;
    bool drawn_again = false;
    place_card::Mesh mesh;
  };
  std::map<uint64_t, Still> still;
  std::vector<Triangle> moving;
  std::vector<place_card::Desc> instances;  // after the last trace
  uint64_t frame = 0;
  uint32_t records = 0;
  uint32_t still_captures = 0;  // this frame's, with triangles
  uint32_t moving_triangles = 0;
  bool read = true;     // the vertices, not the counts alone
  bool refuse = false;  // the helper is busy
  TestRoom room;
  // Planted faults of the helper's own code (rt_d3d12.hpp), which isn't built here.
  bool never_listed = false;         // RT_PLACE_LISTED not known
  bool listed_while_placed = false;  // a listed mesh's mark only in a request that places it
};
static TestScene test_scene;
struct TestCard {
  place_card::Card card;
  Microsoft::WRL::ComPtr<ID3D12PipelineState> place;
  Microsoft::WRL::ComPtr<ID3D12PipelineState> boxes;
};
static std::unique_ptr<TestCard> test_card;

inline void StartCard(std::span<const BYTE> place, std::span<const BYTE> boxes) {
  test_card = std::make_unique<TestCard>();
  test_card->place = test_card->card.Pipeline(place);
  test_card->boxes = test_card->card.Pipeline(boxes);
}

inline void ResetScene() {
  test_scene = {};
  test_card->card.Clear();
}

// Prepare's own words: a host gives its last ones by name.
inline bool PrepareForTest(ID3D11Device*, UINT, UINT, bool = false, bool = false, DXGI_FORMAT = DXGI_FORMAT_UNKNOWN, bool = false, uint32_t = UPSCALER_DLSS,
                           uint32_t = FG_BACKEND_DLSS, uint32_t = 0u, bool = false, const PrepareOptions& = {}) {
  return true;
}

inline bool TraceSceneForTest(ID3D11DeviceContext* context, const TraceRequest& request) {
  uint32_t end = 0;
  for (const RtCapture& capture : request.captures) {
    // Of a dynamic one the word tells its things' triangles.
    end = std::max(end, capture.first_vertex + capture.vertex_count + (((capture.flags & RT_INSTANCED) != 0 ? std::max(capture.instances, 1u) : 1u) * 4u));
  }
  for (const RtPlacement& placement : request.placements) end = std::max(end, placement.first_vertex + (placement.instances * 4u));
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  static Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
  context->GetDevice(device.GetAddressOf());
  if (!staging) {
    D3D11_TEXTURE2D_DESC desc = {};
    bridge.rt_vertices.texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return false;
  }
  // Waits for the card in every trace, a refused one's too: a box asked for in one is there in the next.
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  const D3D11_BOX used = {.left = 0, .top = 0, .front = 0, .right = RT_TRANSFER_WIDTH, .bottom = (end / RT_TRANSFER_WIDTH) + 1, .back = 1};
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, bridge.rt_vertices.texture.Get(), 0, &used);
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
  if (test_scene.refuse) {
    context->Unmap(staging.Get(), 0);
    return false;
  }
  ++test_scene.frame;
  test_scene.moving.clear();
  test_scene.still_captures = 0;
  test_scene.moving_triangles = 0;
  const auto texel = [&](uint32_t vertex) {
    std::array<float, 4> value = {};
    std::memcpy(value.data(), static_cast<const uint8_t*>(mapped.pData) + (size_t{vertex / RT_TRANSFER_WIDTH} * mapped.RowPitch) + (size_t{vertex % RT_TRANSFER_WIDTH} * 16), 16);
    return value;
  };
  const auto rows_at = [&](uint32_t first) {
    place_card::Rows rows = {};
    for (uint32_t row = 0; row < 3; ++row) std::ranges::copy(texel(first + row), rows.begin() + (row * 4));
    return rows;
  };
  std::vector<place_card::Draw> draws;
  std::map<uint32_t, uint32_t> bits;
  const auto place = [&](uint64_t key, uint32_t first_vertex, uint32_t instances, uint32_t flags) {
    const auto found = test_scene.still.find(key);
    if (found == test_scene.still.end() || !found->second.placed || instances == 0) return;
    TestScene::Still& mesh = found->second;
    mesh.drawn_again = mesh.drawn_again || mesh.drawn != test_scene.frame;
    mesh.drawn = test_scene.frame;
    if (!test_scene.read) return;
    const bool listed = (flags & RT_PLACE_LISTED) != 0 && !test_scene.never_listed;
    mesh.listed = mesh.listed || listed;
    place_card::Draw draw = {.mesh = &mesh.mesh, .bits = place_card::DRAWN, .job_flags = (listed ? 64u : 0u)};
    if ((flags & RT_PLACE_MOVING) != 0) {
      mesh.moved = true;
      draw.bits |= place_card::MOVING_NOW | place_card::MOVED;
    }
    if (listed) draw.bits |= place_card::MOVING_NOW;
    if ((flags & RT_PLACE_WHOLE) != 0) draw.bits |= place_card::WHOLE;
    for (uint32_t instance = 0; instance < instances; ++instance) draw.places.push_back(rows_at(first_vertex + (instance * 4)));
    draws.push_back(std::move(draw));
  };
  TestRoom& room = test_scene.room;
  RoomAnswer answer = {.frame = request.frame, .back = request.frame};
  room.GiveBack(test_scene.frame);
  std::vector<place_card::Mesh> built;
  std::vector<std::vector<std::array<float, 4>>> built_corners;
  for (const RtCapture& capture : request.captures) {
    std::vector<TestScene::Triangle> triangles;
    std::vector<std::array<float, 4>> corners;
    for (uint32_t first = 0; test_scene.read && first + 2 < capture.vertex_count; first += 3) {
      TestScene::Triangle triangle;
      for (uint32_t corner = 0; corner < 3; ++corner) {
        corners.push_back(texel(capture.first_vertex + first + corner));
        std::copy_n(corners.back().begin(), 3, triangle[corner].begin());
      }
      // No ray meets one without an area (rt_outside_view's in the view lie on their first corner).
      if (!std::isnan(triangle[0][0]) && (triangle[1] != triangle[0] || triangle[2] != triangle[0])) triangles.push_back(triangle);
    }
    if ((capture.flags & RT_DYNAMIC) != 0) {
      test_scene.moving_triangles += capture.vertex_count / 3;
      test_scene.moving.insert(test_scene.moving.end(), triangles.begin(), triangles.end());
      continue;
    }
    ++test_scene.still_captures;
    if (room.on) {
      TestRoom::Taken place;
      const bool in = room.Take(capture, &place);
      if (in || (capture.flags & RT_NEW_MESH) != 0) room.Leave(capture.key, test_scene.frame, request.frame);
      if (!in) {
        // rt_d3d12.hpp RefuseStill: another mesh came under the key, or it stays as it was.
        if ((capture.flags & RT_NEW_MESH) != 0) test_scene.still.erase(capture.key);
        answer.refused.push_back({.key = capture.key, .frame = request.frame, .stands = (test_scene.still.contains(capture.key) ? 1u : 0u)});
        room.refused.push_back({.frame = request.frame, .trace = test_scene.frame, .key = capture.key});
        // What stays is drawn with the capture's rows [rt_d3d12.hpp stood_placed].
        if ((capture.flags & RT_INSTANCED) != 0) place(capture.key, capture.first_vertex + capture.vertex_count, capture.instances, 0);
        continue;
      }
      room.taken[capture.key] = place;
    }
    const auto [found, first] = test_scene.still.try_emplace(capture.key);
    TestScene::Still& mesh = found->second;
    if (first) mesh.mesh.record = test_scene.records++;
    mesh.drawn_again = !first;
    mesh.drawn = test_scene.frame;
    mesh.triangles = std::move(triangles);
    mesh.placed = (capture.flags & RT_INSTANCED) != 0;
    if (mesh.placed && test_scene.read) {
      const uint32_t rows = capture.first_vertex + capture.vertex_count;
      mesh.mesh.build = rows_at(rows);
      built.push_back(mesh.mesh);
      built_corners.push_back(std::move(corners));
      place(capture.key, rows, capture.instances, 0);
    }
  }
  if (!built.empty()) test_card->card.Build(built, built_corners, test_card->boxes.Get());
  for (const RtPlacement& placement : request.placements) {
    place(placement.key, placement.first_vertex, placement.instances, placement.flags);
  }
  context->Unmap(staging.Get(), 0);
  for (const uint64_t key : request.drawn) {
    if (const auto mesh = test_scene.still.find(key); mesh != test_scene.still.end()) {
      mesh->second.drawn_again = mesh->second.drawn_again || mesh->second.drawn != test_scene.frame;
      mesh->second.drawn = test_scene.frame;
    }
  }
  if (room.on) {
    // Of the placed ones, by the add-on's numbers [rt_d3d12.hpp: rt_kept_frames, rt_room_cut].
    const uint32_t cut = std::min(request.kept_frames, request.room_cut != 0 ? request.room_cut : UINT32_MAX);
    std::erase_if(test_scene.still, [&](const auto& entry) {
      const auto& [key, mesh] = entry;
      if (!mesh.placed || request.kept_frames == 0 || mesh.drawn + cut >= test_scene.frame) return false;
      room.let_go.push_back({.key = key, .drawn = mesh.drawn, .trace = test_scene.frame});
      room.Leave(key, test_scene.frame, request.frame);
      return true;
    });
    answer.no_structures = room.no_structures;
    answer.left = {room.records, room.triangles.Left(), room.corners.Left()};
    answer.run = {room.triangles.Run(), room.corners.Run()};
    for (const TestRoom::Leaving& mesh : room.leaving) {
      answer.back = std::min(answer.back, mesh.frame - 1);
      if (mesh.places_back) continue;
      ++answer.coming[0];
      answer.coming[1] += mesh.taken.triangles;
      answer.coming[2] += mesh.taken.corners;
    }
  }
  room.answers.push_back(std::move(answer));
  if (!test_scene.read) return true;
  for (const auto& [key, mesh] : test_scene.still) {
    if (!mesh.placed) continue;
    const bool listed = mesh.listed && (!test_scene.listed_while_placed || mesh.drawn == test_scene.frame);
    bits[mesh.mesh.record] = (listed ? place_card::MOVING_NOW : 0u) | (mesh.drawn == test_scene.frame ? place_card::DRAWN : 0u) | (mesh.moved ? place_card::MOVED : 0u)
                             | (mesh.drawn_again ? 0u : place_card::DRAWN_ONCE);
  }
  const place_card::View view = {.rows = request.view_projection};
  test_card->card.Frame(test_card->place.Get(), static_cast<uint32_t>(test_scene.frame), draws, &view, (room.on && request.kept_frames != 0) ? request.kept_frames : place_card::FOREVER,
                        place_card::OWN_MOTION, bits);
  test_scene.instances = test_card->card.Scene();
  return true;
}

// The helper's answers up to `answer_late` traces ago, as ReadRoom gives them.
inline bool ReadRoomForTest(RoomAnswer* answer) {
  static RoomAnswer last;  // the numbers stand in the block until the next ones
  TestRoom& room = test_scene.room;
  if (test_scene.frame == 0) last = {};
  std::vector<RtRefused> refused;
  while (!room.answers.empty() && room.answers.size() >= room.answer_late) {
    last = std::move(room.answers.front());
    room.answers.pop_front();
    std::ranges::move(last.refused, std::back_inserter(refused));
    last.refused.clear();
  }
  *answer = last;
  answer->refused = std::move(refused);
  return true;
}

// All that casts now.
inline std::vector<TestScene::Triangle> SceneTriangles() {
  std::vector<TestScene::Triangle> scene = test_scene.moving;
  std::map<uint32_t, const TestScene::Still*> by_record;
  for (const auto& [key, mesh] : test_scene.still) {
    by_record[mesh.mesh.record] = &mesh;
    if (!mesh.placed && mesh.drawn + 300 >= test_scene.frame) scene.insert(scene.end(), mesh.triangles.begin(), mesh.triangles.end());
  }
  for (const place_card::Desc& desc : test_scene.instances) {
    const auto mesh = by_record.find(desc.Record());
    if (mesh == by_record.end() || (desc.id_and_mask >> 24) == 0) continue;
    for (TestScene::Triangle triangle : mesh->second->triangles) {
      for (auto& corner : triangle) {
        const auto from = corner;
        for (size_t axis = 0; axis < 3; ++axis) {
          const float* row = desc.rows.data() + (axis * 4);
          corner[axis] = (row[0] * from[0]) + (row[1] * from[1]) + (row[2] * from[2]) + row[3];
        }
      }
      // A point after its transform: "degenerate triangles ... do not generate any intersections" (DirectX-Specs Raytracing.md).
      if (triangle[1] == triangle[0] && triangle[2] == triangle[0]) continue;
      scene.push_back(triangle);
    }
  }
  return scene;
}

}  // namespace twattila::dlaa_bridge
