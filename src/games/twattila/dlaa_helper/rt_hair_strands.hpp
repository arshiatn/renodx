/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The processor's part of the hair strands (rt_hair_strands.h; R-2955, R-2953): a hair mesh made ready for the walk, and how many of
// the walked strands are kept and how wide they are.
#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_STRANDS_HPP_
#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_STRANDS_HPP_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <numeric>
#include <span>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "rt_hair_strands.h"

namespace twattila::dlaa_helper {

struct HairMesh {
  std::vector<HairTriangle> triangles;  // one for each of the caller's; empty: no strands from this mesh
  float area = 0.f;                     // that may grow, m2
};

// `corners`: three a triangle. `grows`: whether each triangle may; a strand ends at one that may not as at the mesh's edge.
inline HairMesh MakeHairMesh(std::span<const HairCorner> corners, std::span<const uint8_t> grows) {
  using Vector = std::array<double, 3>;
  const auto dot = [](const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
  // a x + b y
  const auto mix = [](const Vector& a, double x, const Vector& b, double y) {
    return Vector{(a[0] * x) + (b[0] * y), (a[1] * x) + (b[1] * y), (a[2] * x) + (b[2] * y)};
  };
  const auto narrow = [](const Vector& a) { return std::array<float, 3>{static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])}; };

  const size_t count = corners.size() / 3;
  if (count > HAIR_MOST_TRIANGLES) return {};

  // Corners at one place are one: the texture's seams split them in the game's mesh. The places lie in a grid of cells twice as wide
  // as the joining distance, so all that are near enough are in at most eight cells.
  constexpr double JOINED = 1e-5;
  constexpr double FARTHEST = 1e6;  // a cell's number stays far below 2^63
  std::unordered_multimap<uint64_t, uint32_t> cells;
  std::vector<Vector> places;
  const auto cell_of = [](const Vector& place) {
    uint64_t cell = 0;
    for (const double axis : place) cell = (cell * 0x9E3779B97F4A7C15u) + static_cast<uint64_t>(static_cast<int64_t>(std::floor(axis / (2. * JOINED))));
    return cell;
  };

  HairMesh mesh = {.triangles = std::vector<HairTriangle>(count, HairTriangle{.next = {HAIR_NO_NEIGHBOUR, HAIR_NO_NEIGHBOUR, HAIR_NO_NEIGHBOUR}})};
  std::vector<std::array<uint32_t, 3>> joined(count);  // each corner's number in `places`
  std::vector<Vector> faces(count);                    // unit normals
  std::vector<double> areas(count);
  std::vector<uint8_t> stands(count);
  std::map<std::array<uint32_t, 3>, uint32_t> known;       // the first triangle of these three places
  std::vector<uint32_t> behind(count, HAIR_NO_NEIGHBOUR);  // of that one: the first after it whose normals look the other way
  Vector middle = {};                                      // of all that may grow, x its area
  double all_areas = 0.;
  const auto up = [&](uint32_t number) {
    Vector sum = {};
    for (const HairCorner& corner : corners.subspan(size_t{number} * 3, 3)) sum = mix(sum, 1., Vector{corner.normal[0], corner.normal[1], corner.normal[2]}, 1.);
    return sum;
  };
  const auto middle_of = [&](uint32_t number) {
    const std::array<uint32_t, 3>& at = joined[number];
    return mix(mix(places[at[0]], 1. / 3., places[at[1]], 1. / 3.), 1., places[at[2]], 1. / 3.);
  };
  for (uint32_t number = 0; number < count; ++number) {
    const std::span<const HairCorner> own = corners.subspan(size_t{number} * 3, 3);
    const bool usable = grows[number] != 0 && std::ranges::all_of(own, [](const HairCorner& corner) {
      return std::ranges::all_of(corner.place, [](float axis) { return std::abs(axis) < FARTHEST; })  // false for a NaN too
             && std::ranges::all_of(corner.texture_place, [](float axis) { return std::isfinite(axis); });
    });
    if (!usable) continue;
    std::array<uint32_t, 3>& at = joined[number];
    for (size_t corner = 0; corner < 3; ++corner) {
      const Vector place = {own[corner].place[0], own[corner].place[1], own[corner].place[2]};
      at[corner] = static_cast<uint32_t>(places.size());
      for (uint32_t side = 0; side < 8; ++side) {
        const Vector beside = {(side & 1) != 0 ? JOINED : -JOINED, (side & 2) != 0 ? JOINED : -JOINED, (side & 4) != 0 ? JOINED : -JOINED};
        const auto [first, last] = cells.equal_range(cell_of(mix(place, 1., beside, 1.)));
        const auto found = std::find_if(first, last, [&](const auto& other) {
          const Vector apart = mix(place, 1., places[other.second], -1.);
          return dot(apart, apart) <= JOINED * JOINED;
        });
        if (found == last) continue;
        at[corner] = found->second;
        break;
      }
      if (at[corner] != places.size()) continue;
      cells.emplace(cell_of(place), at[corner]);
      places.push_back(place);
    }
    // No area in space or in the texture: no way over it.
    const Vector edge_1 = mix(places[at[1]], 1., places[at[0]], -1.);
    const Vector edge_2 = mix(places[at[2]], 1., places[at[0]], -1.);
    const Vector face = {(edge_1[1] * edge_2[2]) - (edge_1[2] * edge_2[1]), (edge_1[2] * edge_2[0]) - (edge_1[0] * edge_2[2]), (edge_1[0] * edge_2[1]) - (edge_1[1] * edge_2[0])};
    const double doubled_area = std::sqrt(dot(face, face));
    const std::array<double, 2> texture_1 = {double{own[1].texture_place[0]} - own[0].texture_place[0], double{own[1].texture_place[1]} - own[0].texture_place[1]};
    const std::array<double, 2> texture_2 = {double{own[2].texture_place[0]} - own[0].texture_place[0], double{own[2].texture_place[1]} - own[0].texture_place[1]};
    const double texture_area = (texture_1[0] * texture_2[1]) - (texture_1[1] * texture_2[0]);
    if (at[0] == at[1] || at[1] == at[2] || at[2] == at[0] || doubled_area <= JOINED * JOINED || std::abs(texture_area) <= 1e-8) continue;
    faces[number] = mix(face, 1. / doubled_area, face, 0.);
    areas[number] = doubled_area / 2.;
    const double squared = doubled_area * doubled_area;
    HairTriangle& made = mesh.triangles[number];
    made.along_u = narrow(mix(edge_1, texture_2[1] / texture_area, edge_2, -texture_1[1] / texture_area));
    made.along_v = narrow(mix(edge_2, texture_1[0] / texture_area, edge_1, -texture_2[0] / texture_area));
    made.weight_1 = narrow(mix(edge_1, dot(edge_2, edge_2) / squared, edge_2, -dot(edge_1, edge_2) / squared));
    made.weight_2 = narrow(mix(edge_2, dot(edge_1, edge_1) / squared, edge_1, -dot(edge_1, edge_2) / squared));
    for (size_t corner = 0; corner < 3; ++corner) made.texture_places[corner] = own[corner].texture_place;

    middle = mix(middle, 1., middle_of(number), areas[number]);
    all_areas += areas[number];
    std::array<uint32_t, 3> sorted = at;
    std::ranges::sort(sorted);
    const auto [first, is_first] = known.try_emplace(sorted, number);
    stands[number] = is_first ? 1 : 0;
    if (!is_first && behind[first->second] == HAIR_NO_NEIGHBOUR && dot(up(first->second), up(number)) < 0.) behind[first->second] = number;
  }

  // Front and back drawn as two triangles: one stands for both. A joined piece of such pairs turns over as a whole (the file lists each
  // piece's sides in one order), so that its strands, lifted along the normals, grow outside: away from a centre, summed by area [PUB:
  // libigl, orient_outward]. [OURS OP-363: the centre is the whole mesh's: a lock is an open sheet, its own centre lies in it]
  if (all_areas <= 0.) return {};
  std::vector<uint32_t> piece(places.size());
  std::iota(piece.begin(), piece.end(), 0u);
  const auto piece_of = [&](uint32_t place) {
    while (piece[place] != place) place = piece[place] = piece[piece[place]];
    return place;
  };
  std::vector<double> outwards(places.size());
  for (uint32_t number = 0; number < count; ++number) {
    if (behind[number] == HAIR_NO_NEIGHBOUR) continue;
    for (const size_t corner : {1, 2}) piece[piece_of(joined[number][corner])] = piece_of(joined[number][0]);
  }
  for (uint32_t number = 0; number < count; ++number) {
    if (behind[number] == HAIR_NO_NEIGHBOUR) continue;
    outwards[piece_of(joined[number][0])] += areas[number] * dot(mix(up(number), 1., up(behind[number]), -1.), mix(middle_of(number), 1., middle, -1. / all_areas));
  }
  for (uint32_t number = 0; number < count; ++number) {
    if (behind[number] != HAIR_NO_NEIGHBOUR && outwards[piece_of(joined[number][0])] < 0.) std::swap(stands[number], stands[behind[number]]);
  }

  double whole = 0.;
  std::vector<std::tuple<uint32_t, uint32_t, uint32_t>> edges;  // its two places, the lower one first; 4 x triangle + corner opposite
  for (uint32_t number = 0; number < count; ++number) {
    if (stands[number] == 0) {
      areas[number] = 0.;
      continue;
    }
    whole += areas[number];
    for (uint32_t corner = 0; corner < 3; ++corner) {
      const auto [low, high] = std::minmax(joined[number][(corner + 1) % 3], joined[number][(corner + 2) % 3]);
      edges.emplace_back(low, high, (number * 4) + corner);
    }
  }

  // Two triangles with an edge in common are neighbours, if neither has one there yet and they don't lie on each other.
  std::ranges::sort(edges);
  for (size_t index = 1; index < edges.size(); ++index) {
    const auto [low, high, first] = edges[index - 1];
    const auto [other_low, other_high, second] = edges[index];
    if (low != other_low || high != other_high) continue;
    uint32_t& first_next = mesh.triangles[first / 4].next[first % 4];
    uint32_t& second_next = mesh.triangles[second / 4].next[second % 4];
    if (first_next != HAIR_NO_NEIGHBOUR || second_next != HAIR_NO_NEIGHBOUR || dot(faces[first / 4], faces[second / 4]) <= -0.5) continue;
    const auto link = [&](uint32_t from, uint32_t to) {
      const std::array<uint32_t, 3>& there = joined[to / 4];
      const auto number_there = [&](uint32_t corner) { return static_cast<uint32_t>(std::ranges::find(there, joined[from / 4][corner % 3]) - there.begin()); };
      return (to / 4) | (number_there((from % 4) + 1) << 16u) | (number_there((from % 4) + 2) << 18u);
    };
    first_next = link(first, second);
    second_next = link(second, first);
  }

  double up_to = 0.;
  for (size_t number = 0; number < count; ++number) {
    up_to += areas[number];
    mesh.triangles[number].area_end = static_cast<uint32_t>(std::min(up_to / whole, 1.) * 4294967295.);
  }
  mesh.area = static_cast<float>(whole);
  return mesh;
}

struct HairNumber {
  uint32_t strands = 0;  // the walk's first ones; 0: the game's hair stays
  float width = 0.f;
};

// How many strands cover the hair and how wide [PUB: fibres thrown evenly leave e^-c bare, c = their length x width / the area: Kallmes +
// Corte, "The Structure of Paper", 1960; fewer = wider: Cook et al., "Stochastic Simplification of Aggregate Detail", SIGGRAPH 2007].
// [OURS OP-320: c = 3, 0.12 mm or half a pixel wide, 0.08 to 0.4 mm or one pixel]
// `sums`: the walk's; `area`: the mesh's; `pixel`: how much of the hair one pixel of the picture sees; `room`: the most strands;
// `factor`: x the width aimed at (1), one for all meshes of a picture when they are too many together.
inline HairNumber HairCount(std::span<const HairBlock> sums, float area, float pixel, uint32_t room, float factor) {
  uint64_t throws = 0;
  uint64_t hits = 0;
  for (const HairBlock& block : sums) {
    throws += block.throws;
    hits += block.hits;
  }
  if (hits == 0) return {};
  const double hair_area = double{area} * static_cast<double>(hits) / static_cast<double>(throws);
  const double widest = std::max(0.4e-3, double{pixel});
  const double aim = std::min(factor * std::max(0.12e-3, 0.5 * pixel), widest);
  const double wanted = HAIR_FULL_COVER * hair_area / aim;
  double covered = 0.;
  HairNumber number;
  for (const HairBlock& block : sums) {
    if (covered >= wanted || number.strands >= room) break;
    // Inside a block every strand counts for the same.
    const double length = block.micrometres * (1e-6 / HAIR_BLOCK);
    uint32_t taken = std::min(HAIR_BLOCK, room - number.strands);
    if (length * taken > wanted - covered) taken = static_cast<uint32_t>(std::ceil((wanted - covered) / length));
    number.strands += taken;
    covered += length * taken;
  }
  const double width = HAIR_FULL_COVER * hair_area / covered;  // infinite where all strands are dead
  if (!(width <= widest * (1. + 1e-9))) return {};
  number.width = std::max(static_cast<float>(width), HAIR_LEAST_WIDTH);
  return number;
}

}  // namespace twattila::dlaa_helper

#endif  // SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_STRANDS_HPP_
