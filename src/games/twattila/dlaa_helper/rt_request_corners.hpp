#pragma once

#include <algorithm>
#include <cstdint>
#include <numeric>
#include <unordered_map>
#include <vector>

#include "../dlaa_bridge.h"

// A scene request's corners and rows: which are there to be read, and what of them comes into the helper's own piece. Without Direct3D
// (test/tw_rt_pieces).
namespace twattila::dlaa_helper {

// `Pieces`: ScenePieces, or what a test puts in its place (Holds, Rows, Smoke).
template <typename Pieces>
class RequestCorners {
 public:
  static constexpr uint32_t OWN_CORNERS = dlaa_bridge::RT_TRANSFER_WIDTH * dlaa_bridge::RT_TRANSFER_HEIGHT;  // the own piece's room
  static constexpr uint32_t NOT_THERE = OWN_CORNERS + 1;  // a capture's first vertex: its shared buffer could not be opened, or ends before it
  static constexpr uint32_t LEFT_OUT = OWN_CORNERS + 2;   // the card has no memory for it (LeaveOut)

  // A capture's corners on their way into the own piece: from their place in the add-on's pieces, or the smoke's squares from their buffer's front.
  struct Copy {
    uint32_t place = 0;
    uint32_t to_corner = 0;
    uint32_t corners = 0;
    bool smoke = false;
    uint32_t capture = 0;
  };
  // A rope's ribbon that becomes strips (dlaa_bridge.h RT_ROPE): what rt_rope_strips.hlsl is told. Its capture names the strips.
  struct Rope {
    uint32_t source = 0;  // the ribbon's first corner, where the add-on wrote it
    uint32_t pieces = 0;
    uint32_t thing_pieces = 0;  // of one rope
    uint32_t strips = 0;
    uint32_t points = 0;  // behind the strips: pieces + ropes of them
    uint32_t capture = 0;
  };
  static constexpr uint32_t ROPE_PIECE_CORNERS = 12;  // rt_hair_strands.h HAIR_PIECE_CORNERS; the ribbon's piece has half of them

  // `in_pieces`: the request names the add-on's pieces; else everything lies in the shared texture. `texture_corners`: that one's room, for the smoke
  // of an add-on whose device shares no buffer that shaders write. `stood`, on a full card: how many captures of each mesh the last scene had. They
  // get the first places in the own piece, else a new one in front of them would push them past the memory that is there.
  // Ropes become strips out of the pieces alone: in the shared texture they stay the ribbons they are, for everything there has its place.
  RequestCorners(const dlaa_bridge::Shared& shared, uint32_t version, uint32_t capture_count, bool in_pieces, const Pieces& pieces, uint64_t texture_corners,
                 const std::unordered_map<uint64_t, uint64_t>* stood = nullptr)
      : captures(shared.rt_captures, shared.rt_captures + capture_count), capture_rows(capture_count, dlaa_bridge::RT_NO_ROWS), capture_ends(capture_count, 0u), in_pieces_(in_pieces), pieces_(pieces) {
    std::vector<uint32_t> order(capture_count);
    std::iota(order.begin(), order.end(), 0u);
    if (in_pieces && stood != nullptr) {
      std::unordered_map<uint64_t, uint64_t> left = *stood;
      std::vector<bool> stays(capture_count);
      for (uint32_t index = 0; index < capture_count; ++index) {
        const auto had = left.find(captures[index].key);
        if (had == left.end() || had->second == 0) continue;
        --had->second;
        stays[index] = true;
      }
      std::ranges::stable_partition(order, [&](uint32_t index) { return stays[index]; });
    }
    for (const uint32_t index : order) {
      dlaa_bridge::RtCapture& capture = captures[index];
      // A listed thing's capture has no instance, but its build rows (rt_kept_boxes).
      const uint64_t rows = (version >= 10 && (capture.flags & dlaa_bridge::RT_INSTANCED) != 0) ? uint64_t{std::max(capture.instances, 1u)} * 4 : 0;
      if (!in_pieces) {
        capture.flags &= ~dlaa_bridge::RT_ROPE;
        // Past the texture's end: whoever builds it leaves it out and tells, and no memory is asked for it.
        if (uint64_t{capture.first_vertex} + capture.vertex_count > OWN_CORNERS) continue;
        // An add-on that streams into the shared texture has the rows right behind the corners: this rule stands here, in CompactRows and in TakeMovingRows alone.
        if (rows != 0) capture_rows[index] = capture.first_vertex + capture.vertex_count;
        capture_ends[index] = static_cast<uint32_t>(std::min<uint64_t>(uint64_t{capture.first_vertex} + capture.vertex_count + rows, OWN_CORNERS));
        end = std::max(end, capture_ends[index]);
        continue;
      }
      const bool smoke = (capture.flags & dlaa_bridge::RT_SMOKE) != 0;
      // The smoke at a row's start of the texture's, which it may come from.
      const uint32_t first = smoke ? ((end + dlaa_bridge::RT_TRANSFER_WIDTH - 1) / dlaa_bridge::RT_TRANSFER_WIDTH * dlaa_bridge::RT_TRANSFER_WIDTH) : end;
      const uint64_t squares = pieces.Smoke().buffer ? pieces.Smoke().corners : texture_corners;
      const bool held = (smoke ? (capture.vertex_count <= squares) : pieces.Holds(capture.first_vertex, capture.vertex_count))
                        && (rows == 0 || RowsThere(shared.rt_capture_rows[index], rows));
      if (!held || uint64_t{first} + capture.vertex_count > OWN_CORNERS) {
        capture.first_vertex = (held ? OWN_CORNERS : NOT_THERE);  // left out by whoever builds it and told, as one past the end is
        capture.flags &= ~dlaa_bridge::RT_ROPE;  // its corners are the ribbon's still: nobody may halve them
        continue;
      }
      if (const uint32_t corners = RopeCorners(capture); corners != 0 && uint64_t{first} + corners <= OWN_CORNERS) {
        // Read where it lies, as the soldiers' blocks.
        TakeRope(index, first);
        end = capture_ends[index];
        continue;
      }
      capture.flags &= ~dlaa_bridge::RT_ROPE;
      if (rows != 0) capture_rows[index] = shared.rt_capture_rows[index];
      if (capture.vertex_count != 0) {
        copies.push_back({.place = capture.first_vertex, .to_corner = first, .corners = capture.vertex_count, .smoke = smoke, .capture = index});
      }
      capture.first_vertex = first;
      end = first + capture.vertex_count;
      // Out of the texture the smoke comes in whole rows: the next capture starts behind them.
      if (smoke && !pieces.Smoke().buffer) {
        end = std::min((end + dlaa_bridge::RT_TRANSFER_WIDTH - 1) / dlaa_bridge::RT_TRANSFER_WIDTH * dlaa_bridge::RT_TRANSFER_WIDTH, OWN_CORNERS);
      }
      capture_ends[index] = end;
    }
  }

  // A capture that finds no room on the card: whoever builds it leaves it out and tells, and nothing of it comes into the own piece. The end
  // does not fall by itself.
  void LeaveOut(uint32_t index) {
    captures[index].first_vertex = LEFT_OUT;
    capture_ends[index] = 0;
    std::erase_if(copies, [index](const Copy& copy) { return copy.capture == index; });
    std::erase_if(ropes, [index](const Rope& rope) { return rope.capture == index; });
  }

  // The rows' texels from `first` on are there to be read.
  [[nodiscard]] bool RowsThere(uint64_t first, uint64_t texels) const {
    if (!in_pieces_) return first + texels <= std::min(end, OWN_CORNERS);
    return pieces_.Rows().buffer && first + texels <= pieces_.Rows().corners;
  }
  // A compact draw's `corners` from `first` on are: an address, unlike the texture's texel, can be read past its end.
  [[nodiscard]] bool BlockThere(uint32_t first, uint64_t corners) const {
    return in_pieces_ ? pieces_.Holds(first, corners) : uint64_t{first} + corners <= OWN_CORNERS;
  }
  // Where a compact draw's rows start: `index` of the request's list, its set's `vertices`.
  [[nodiscard]] uint32_t CompactRows(const dlaa_bridge::Shared& shared, uint32_t index, uint32_t vertices) const {
    const dlaa_bridge::RtCompactDraw& draw = shared.rt_compact[index];
    if ((draw.flags & dlaa_bridge::RT_INSTANCED) == 0) return dlaa_bridge::RT_NO_ROWS;
    return in_pieces_ ? shared.rt_compact_rows[index] : draw.first_vertex + (vertices * draw.instances);
  }
  // The rows of what moves, `texels` of them, which only its surface tells (Shared::rt_capture_values): in the rows' buffer, or behind its corners in the
  // shared texture. False: they are not there.
  [[nodiscard]] bool TakeMovingRows(const dlaa_bridge::Shared& shared, uint32_t index, uint32_t texels) {
    const uint64_t first = in_pieces_ ? shared.rt_capture_rows[index] : uint64_t{captures[index].first_vertex} + captures[index].vertex_count;
    if (in_pieces_ ? !RowsThere(first, texels) : first + texels > OWN_CORNERS) return false;
    capture_rows[index] = static_cast<uint32_t>(first);
    if (!in_pieces_) {
      capture_ends[index] = std::max(capture_ends[index], capture_rows[index] + texels);
      end = std::max(end, capture_ends[index]);
    }
    return true;
  }
  // The scene data and the compact pass run: whether the own piece holds anything says nothing, a battle without grass and smoke leaves it empty.
  [[nodiscard]] bool PassesRun(uint32_t compact_draws) const { return !captures.empty() || compact_draws != 0; }

  // The captures, their first vertices in the own piece. Out of the add-on's pieces each is copied there [NV: KickstartRT docs/SDK_Reference.md
  // :465-470: the corners of still and of moving geometry go into the SDK's own buffer]: a still one is built and tested there, and what the scene
  // data leaves out of a moving one is written there, for no shader writes a buffer of the game's. The soldiers' blocks, by far the most, are
  // read where they lie [NV: vk_animated_clusters renderer_raytrace_clusters.cpp:962-969].
  std::vector<dlaa_bridge::RtCapture> captures;
  std::vector<uint32_t> capture_rows;  // the texel where each one's rows start (RT_NO_ROWS: it has none)
  std::vector<uint32_t> capture_ends;  // where each one's part of the own piece ends, its rows in the shared texture with it
  std::vector<Copy> copies;
  std::vector<Rope> ropes;
  // The end of what this request brings into the own piece: the shared texture's captures and rows (the draws' and placements' are its caller's to
  // add); of the add-on's pieces the captures alone.
  uint32_t end = 0;

 private:
  // The corners a rope's strips and points take; 0: it is none, or no strip of pairs.
  static uint32_t RopeCorners(const dlaa_bridge::RtCapture& capture) {
    if ((capture.flags & (dlaa_bridge::RT_ROPE | dlaa_bridge::RT_DYNAMIC | dlaa_bridge::RT_INSTANCED)) != (dlaa_bridge::RT_ROPE | dlaa_bridge::RT_DYNAMIC)
        || capture.vertex_count == 0 || capture.vertex_count % (ROPE_PIECE_CORNERS / 2) != 0) {
      return 0;
    }
    const uint32_t pieces = capture.vertex_count / (ROPE_PIECE_CORNERS / 2);
    return (pieces * ROPE_PIECE_CORNERS) + pieces + (pieces / RopePieces(capture));
  }
  // The pieces of each rope in the capture; not told: every piece by itself.
  static uint32_t RopePieces(const dlaa_bridge::RtCapture& capture) {
    const bool told = capture.instances != 0 && capture.instances % 2 == 0 && (capture.vertex_count / 3) % capture.instances == 0;
    return told ? capture.instances / 2 : 1;
  }
  void TakeRope(uint32_t index, uint32_t first) {
    dlaa_bridge::RtCapture& capture = captures[index];
    capture_ends[index] = first + RopeCorners(capture);
    const uint32_t pieces = capture.vertex_count / (ROPE_PIECE_CORNERS / 2);
    ropes.push_back({.source = capture.first_vertex, .pieces = pieces, .thing_pieces = RopePieces(capture), .strips = first, .points = first + (pieces * ROPE_PIECE_CORNERS),
                     .capture = index});
    capture.first_vertex = first;
    capture.vertex_count = pieces * ROPE_PIECE_CORNERS;
  }

  bool in_pieces_ = false;
  const Pieces& pieces_;
};

}  // namespace twattila::dlaa_helper
