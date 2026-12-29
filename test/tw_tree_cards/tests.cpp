/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
// Far trees 7b (R-2584): NVIDIA's three cards with micromaps, baked by the helper's class (rt_tree_cards.hpp) on the card, from trees of the
// player's own packs. Run by run.ps1; the first run with RENODX_TW_D3D12_DEBUG. Bars, written before any run:
//   bake    Every tree against NVIDIA's own processor bake (ommlod_omm_bake_cpu.cpp) on the same mesh, its tracer given the same alpha test.
//           First both WITHOUT the alpha test: the share that differs there is the two bakes' own rounding. The bar of the opacity bits and of
//           the fragments with a record = that share and a quarter, 0.1 % at least; it is printed before ours is run. The first share itself
//           (of each number, the light ratio's by more than a step too) must stay under 5 %, or the wiring is wrong.
//           The records themselves (UV, normal, material; one of them apart = the record is): 0.1 % asked of one tree is less than one record
//           of most trees, so one ray that flips by rounding was red. All leafy trees of the cell together: 0.1 % of the RAYS, as for the light
//           below: a record hangs on every ray of its fragment up to the first closed one, n of them, so 1 - 0.999^n of the records; a bad
//           tree among good ones: no tree with more than two records or 0.2 % of its own, whichever is more.
//           The processor's bake stores the triangle's material; a leaf record of it gets the band of the crown value at its own hit here, by
//           the same 8-bit corners as the card's, after a row has proven that the hit of every record is the one found here.
//           The light has bars of its own: a record holds 32 rays into the tree, and one ray more or less is already "a record apart", so the
//           0.1 % is of RAYS, as it is for the opacity bits (a bit = a ray). Over all leafy trees together 1 - 0.999^32 = 3.15 % of the records
//           apart at most; each tree's whole light within 0.2 % of the processor's, over the records that stand on the same hit (UV and normal: a
//           flipped ray moves two records to another hit, 1.5 % of a small tree's; the row above counts them); no tree with more than 6.2 % of its records apart (0.2 % of
//           its rays: five good trees would hide a bad one). The leaves' holes make rays flip that whole leaves don't: 0.03 % of them in a model
//           of the same rays in 32 and in 64 bits. Judged on six trees nobody had baked when the bars were written (`others`: the first six `_a`
//           names of the game's own pack with a trunk that no cell had used); the first six had been seen, their light is told and judged in the
//           planted faults alone; six more that were seen since are a cell that only tells (`seen`).
//           One bit of cypress_a differs in every run, and it is no rounding of a ray: the weight of a triangle on a card that fits it badly is
//           exp(-86), and times the area that is left it falls under the smallest normal 32-bit number. The card makes that 0 (D3D11.3 3.1.3.2), NVIDIA's
//           processor bake keeps it [NV: ommlod_omm_bake.hlsl:665, :683; ommlod_omm_bake_cpu.cpp candidateCoverage].
//           The picture's texel at a leaf record's UV or one of its 8 neighbours passes the alpha test: 99 % of the records.
//           The mean crown value over the records: within 0.02 of the processor's.
//           The crown value corner by corner: what a ray will read (the band's value in the tree's row, by the material number of the record in
//           the store) against the exact one at the hit the record stands for (the file's own corner values, in the processor's bake: the
//           nearest and the farthest hit of the last ray that met something, up to and with the first closed one). The tree's means over
//           all leaf records of ours within 0.02. The mean of the exact values of each band's records within half the band's width of its value
//           and 1/510 (the row's 8 bits), over the records with the same material number in both bakes; bands with fewer than 64 records are
//           told. A band's width: the leaves' corners from least to most over the number of bands. Each leaf record of ours, whatever the
//           processor's says: its band's value within half a band and 2/510 (the corners' 8 bits too) of the exact one, but for two records or
//           0.2 % of them, whichever is more; one whose hit lies on the trunk is outside.
//           Triangle 0 lies at 3/4 of the box's height, 1 and 2 stand through its middle, square to x and to z (NVIDIA's plant, turned y up).
//           No ray meets a triangle twice: with a kernel that leaves a micro-triangle open only there, every one is closed.
//           Told: light let through by the cards against the mesh over 26 directions, records, requests; and how far the processor's bake moves
//           from itself when its light rays turn by 0.00001 and by 0.0000001 (the leaves' holes make more of a ray's last bits than whole
//           leaves do), and when a record has 512 rays instead of NVIDIA's 32.
//   life    A list that never ran: the tree is baked all the same. A new scene: every state is NONE at once and the add-on's rule (a tree goes
//           only at NONE) brings each back. A tree with an index past its corners: refused, not baked; and refused it stays when an older tree
//           under its number is still being baked. A leafy tree whose picture's finest mip goes between the two passes: no cards and no state
//           but READ until it is whole again, then the cards of an undisturbed bake (as far apart as two of those, 0.1 % at least).
//   stump   The trees' height against the game's own card: 0.8 of it at least. 9 of 10 leaf triangles have an area (the upright places alone
//           keep the height, but a mountain pine's leaves all fall into one point).
// Planted faults (run.ps1, which looks for the line each must fail at; exit 2: a row before the fault's own was red): solid (change (a) left
// out), picture (another tree's leaves), shade (change (b) left out: darker), bands (a hit's band read one place off: the date palm, whose
// crown values lie furthest apart, must show it), weights (the kernel takes a hit's three weights in another order: the same tree must show it
// record by record), flag (no micromap flag at the cards' ray: told only, undefined behaviour), and as builds of their own Gone writing READ
// and the leaves asked for once (life), the upright places alone (stump), and the box as it is, y up, for the library and triangles that a
// ray may meet twice (bake).
// The helper's own half (rt_d3d12.hpp) is helper.cpp's.
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../tw_device.hpp"

#include "src/games/twattila/dlaa_helper/ommlod/ommlod_omm_bake_cpu.cpp"  // whole: its micro2bary is wanted too

#include "embed/bake.h"
#include "embed/bake_flag.h"
#include "embed/bake_met_twice.h"
#include "embed/bake_open.h"
#include "embed/bake_shade.h"
#include "embed/bake_solid.h"
#include "embed/bake_weights.h"
#include "src/games/twattila/dlaa_helper/rt_hit_textures.hpp"
#include "src/games/twattila/dlaa_helper/rt_tree_cards.hpp"
#include "src/games/twattila/tree_species.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "TW tree cards test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace twattila::dlaa_helper {
// What the class lets go of after a bake: the cards' opacity bits.
struct TreeCardsTest {
  struct Opacity {
    ID3D12Resource* buffer = nullptr;
    uint64_t at = 0;
    uint64_t bytes = 0;
    uint32_t species = 0;
  };
  static Opacity OfBake(const TreeCards& cards) {
    if (!cards.bake_ || cards.bake_->step != TreeCards::Step::OPACITY || cards.bake_->failed) return {};
    return {cards.bake_->work.Get(), cards.bake_->opacity_at, cards.bake_->blocks_at - cards.bake_->opacity_at, cards.bake_->tree->head.species};
  }
};
}  // namespace twattila::dlaa_helper

namespace {
namespace trees = twattila::tree_species;
using twattila::dlaa_helper::HitTextures;
using twattila::dlaa_helper::TreeCards;
using twattila::dlaa_helper::TreeCardsTest;
using DirectX::PackedVector::XMConvertHalfToFloat;
using Microsoft::WRL::ComPtr;
using Point = std::array<double, 3>;

int failures = 0;
void Check(bool right, const std::string& what) {
  std::printf("%s %s\n", right ? "ok  " : "FAIL", what.c_str());
  if (!right) ++failures;
}
bool planted = false;  // a fault of the command line
// A row that must be right with a planted fault too: red, the fault was never asked, and that is not "caught".
void Need(bool right, const std::string& what) {
  Check(right, what);
  if (planted && !right) std::exit(2);
}

// ---- the trees ---------------------------------------------------------------------------------------------------------------------------
struct Subject {
  std::string name;
  trees::Tree tree;
  std::optional<trees::Picture> leaves;
  std::vector<float> alpha;  // its finest mip's
  std::vector<float> crowns;  // of each corner, read here from the file: ReadTree's order, the trunk's meshes and then the leaves'
  float card_height = 0.f;
};

std::vector<float> Alpha(const trees::Picture& picture) {
  std::vector<float> alpha(size_t{picture.width} * picture.height, 1.f);
  const auto blocks = picture.Mip(0);
  const uint32_t across = (picture.width + 3) / 4;
  for (uint32_t y = 0; y < picture.height; ++y) {
    for (uint32_t x = 0; x < picture.width; ++x) {
      const uint8_t* block = blocks.data() + (((size_t{y / 4} * across) + (x / 4)) * picture.block_bytes);
      const uint32_t texel = ((y % 4) * 4) + (x % 4);
      float& value = alpha[(size_t{y} * picture.width) + x];
      if (picture.format == DXGI_FORMAT_BC1_UNORM) {
        const uint32_t first = block[0] | (block[1] << 8);
        const uint32_t second = block[2] | (block[3] << 8);
        value = (first <= second && ((block[4 + (texel / 4)] >> ((texel % 4) * 2)) & 3) == 3) ? 0.f : 1.f;
      } else if (picture.format == DXGI_FORMAT_BC2_UNORM) {
        value = static_cast<float>((block[texel / 2] >> ((texel % 2) * 4)) & 15) / 15.f;
      } else {
        uint64_t bits = 0;
        std::memcpy(&bits, block + 2, 6);
        const auto index = static_cast<uint32_t>((bits >> (texel * 3)) & 7);
        const float a = static_cast<float>(block[0]) / 255.f;
        const float b = static_cast<float>(block[1]) / 255.f;
        if (index < 2) {
          value = (index == 0 ? a : b);
        } else if (block[0] > block[1]) {
          value = ((a * static_cast<float>(8 - index)) + (b * static_cast<float>(index - 1))) / 7.f;
        } else {
          value = (index == 6 ? 0.f : (index == 7 ? 1.f : ((a * static_cast<float>(6 - index)) + (b * static_cast<float>(index - 1))) / 5.f));
        }
      }
    }
  }
  return alpha;
}

std::vector<Subject> ReadSubjects(const trees::Index& index, size_t most, const std::string& set) {
  // All corners on the ground place; leaves that stand twice; the widest spread of crown values; a season's twin; no leaves; the weather mod's.
  struct Wanted {
    const char* name;
    size_t season;
    size_t pack;
    bool leafless;
  };
  constexpr std::array<Wanted, 6> WANTED = {{{"mountainpine_a", 0, 0, false}, {"beech_a", 0, 0, false}, {"palm_date_a", 0, 0, false}, {"pistacia_b", 2, 0, false}, {"", 0, 0, true}, {"", 0, 1, false}}};
  // The first six `_a` names of terrain.pack with a trunk that are in neither of the other lists: they judge.
  constexpr std::array<Wanted, 6> OTHERS = {{{"\\cypress_a.", 0, 0, false}, {"\\haloxylon_a.", 0, 0, false}, {"\\larch_a.", 0, 0, false}, {"\\oak_a.", 0, 0, false}, {"\\olive_a.", 0, 0, false}, {"\\palm_argun_a.", 0, 0, false}}};
  // Judged before the bars had their present form: told.
  constexpr std::array<Wanted, 6> SEEN = {{{"\\acacia_a.", 0, 0, false}, {"\\almond_a.", 0, 0, false}, {"\\birch_a.", 0, 0, false}, {"\\calamus_a.", 0, 0, false}, {"\\chenopod_a.", 0, 0, false}, {"\\chestnut_a.", 0, 0, false}}};
  std::vector<Subject> subjects;
  for (const Wanted& wanted : (set == "others" ? OTHERS : (set == "seen" ? SEEN : WANTED))) {
    if (subjects.size() == most) break;
    bool found = false;
    for (const auto& file : index.files) {
      if (file.name.find(wanted.name) == std::string::npos || file.leaf_picture.empty() != wanted.leafless || (wanted.pack != 0 && file.entry.pack != wanted.pack)) continue;
      const trees::Bytes bytes = index.packs.ReadFile(file.entry);
      const trees::Model model = trees::ReadModel(bytes);
      Subject subject = {.name = file.name.substr(file.name.rfind('\\') + 1), .tree = trees::ReadTree(bytes, model)};
      if (!wanted.leafless) {
        const auto* twin = index.packs.Search(trees::SeasonTwin(subject.tree.leaf_picture, wanted.season), file.entry.pack);
        const auto* entry = (twin != nullptr ? twin : index.packs.Search(subject.tree.leaf_picture, file.entry.pack));
        if (entry != nullptr) {
          subject.leaves = trees::Picture::Parse(index.packs.ReadFile(*entry));
        }
        if (!subject.leaves) continue;
        subject.alpha = Alpha(*subject.leaves);
      }
      for (const uint32_t material : {trees::MATERIAL_BARK, trees::MATERIAL_LEAVES}) {
        for (const trees::Part& part : model.finest) {
          if (part.material != material) continue;
          for (uint32_t corner = 0; corner < part.corners; ++corner) {
            uint16_t crown = 0;
            std::memcpy(&crown, bytes.data() + part.corners_at + (size_t{corner} * trees::TREE_STRIDE) + (29 * sizeof(crown)), sizeof(crown));
            subject.crowns.push_back(XMConvertHalfToFloat(crown));
          }
        }
      }
      std::array<uint16_t, 24> corners = {};
      std::memcpy(corners.data(), bytes.data() + model.card->corners_at, sizeof(corners));
      float low = 1e9f;
      float high = -1e9f;
      for (size_t corner = 0; corner < 4; ++corner) {
        low = std::min(low, XMConvertHalfToFloat(corners[(corner * 6) + 1]));
        high = std::max(high, XMConvertHalfToFloat(corners[(corner * 6) + 1]));
      }
      subject.card_height = high - low;
      std::printf("tree %s: %u triangles (%u of the trunk), %u bands, leaves %u x %u\n", subject.name.c_str(), subject.tree.head.indices / 3, subject.tree.head.trunk_triangles,
                  subject.tree.head.bands, subject.leaves ? subject.leaves->width : 0, subject.leaves ? subject.leaves->height : 0);
      subjects.push_back(std::move(subject));
      found = true;
      break;
    }
    Check(found || wanted.leafless, std::format("a tree of the packs: \"{}\"{}{}", wanted.name, (wanted.leafless ? " without leaves" : ""), (wanted.pack != 0 ? " of the weather mod" : "")));
  }
  return subjects;
}

// ---- the processor's bake ------------------------------------------------------------------------------------------------------------------
double Dot(const Point& a, const Point& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Point Sub(const Point& a, const Point& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Point Cross(const Point& a, const Point& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }

// Triangles in a tree of boxes; `hit` is asked for every one a segment meets and ends the walk with true.
struct Triangles {
  struct Node {
    Point low;
    Point high;
    uint32_t first = 0;
    uint32_t count = 0;  // 0: two nodes from `first` on
  };
  std::vector<std::array<Point, 3>> triangles;
  std::vector<uint32_t> order;
  std::vector<Node> nodes;

  void Build() {
    order.resize(triangles.size());
    for (uint32_t index = 0; index < order.size(); ++index) order[index] = index;
    nodes = {{.first = 0, .count = static_cast<uint32_t>(order.size())}};
    for (size_t at = 0; at < nodes.size(); ++at) {
      Node node = nodes[at];
      node.low = {1e30, 1e30, 1e30};
      node.high = {-1e30, -1e30, -1e30};
      for (uint32_t item = node.first; item < node.first + node.count; ++item) {
        for (const Point& corner : triangles[order[item]]) {
          for (size_t axis = 0; axis < 3; ++axis) {
            node.low[axis] = std::min(node.low[axis], corner[axis] - 1e-5);
            node.high[axis] = std::max(node.high[axis], corner[axis] + 1e-5);
          }
        }
      }
      if (node.count > 4) {
        const Point size = Sub(node.high, node.low);
        const size_t axis = std::max_element(size.begin(), size.end()) - size.begin();
        const auto middle = [&](uint32_t item) { return triangles[item][0][axis] + triangles[item][1][axis] + triangles[item][2][axis]; };
        const auto begin = order.begin() + node.first;
        std::nth_element(begin, begin + (node.count / 2), begin + node.count, [&](uint32_t a, uint32_t b) { return middle(a) < middle(b); });
        const auto children = static_cast<uint32_t>(nodes.size());
        nodes.push_back({.first = node.first, .count = node.count / 2});
        nodes.push_back({.first = node.first + (node.count / 2), .count = node.count - (node.count / 2)});
        node.first = children;
        node.count = 0;
      }
      nodes[at] = node;
    }
  }
  template <typename Hit>
  bool Walk(const Point& origin, const Point& direction, double end, const Hit& hit) const {
    std::array<uint32_t, 64> stack = {};
    size_t depth = 1;
    while (depth != 0) {
      const Node& node = nodes[stack[--depth]];
      double enter = 0.0;
      double leave = end;
      for (size_t axis = 0; axis < 3; ++axis) {
        if (direction[axis] == 0.0) {
          if (origin[axis] < node.low[axis] || origin[axis] > node.high[axis]) leave = -1.0;
          continue;
        }
        const double a = (node.low[axis] - origin[axis]) / direction[axis];
        const double b = (node.high[axis] - origin[axis]) / direction[axis];
        enter = std::max(enter, std::min(a, b));
        leave = std::min(leave, std::max(a, b));
      }
      if (enter > leave) continue;
      if (node.count == 0) {
        stack[depth++] = node.first;
        stack[depth++] = node.first + 1;
        continue;
      }
      for (uint32_t item = node.first; item < node.first + node.count; ++item) {
        const auto& [a, b, c] = triangles[order[item]];
        const Point u = Sub(b, a);
        const Point v = Sub(c, a);
        const Point p = Cross(direction, v);
        const double area = Dot(u, p);
        if (area == 0.0) continue;
        const Point s = Sub(origin, a);
        const double b1 = Dot(s, p) / area;
        const Point q = Cross(s, u);
        const double b2 = Dot(direction, q) / area;
        const double t = Dot(v, q) / area;
        if (b1 < 0.0 || b2 < 0.0 || b1 + b2 > 1.0 || t < 0.0 || t > end) continue;
        if (hit(order[item], t, b1, b2)) return true;
      }
    }
    return false;
  }
};

// Which micro-triangle of a card a hit lies in: NVIDIA's own order, turned round.
struct MicroOrder {
  uint32_t level = 0;
  std::vector<uint32_t> index_of;
  static size_t Slot(uint32_t level, double u, double v) {
    const auto side = static_cast<double>(1u << level);
    const auto x = std::min(static_cast<uint32_t>(u * side), (1u << level) - 1);
    const auto y = std::min(static_cast<uint32_t>(v * side), (1u << level) - 1);
    const bool upper = ((u * side) - x) + ((v * side) - y) > 1.0;
    return (((size_t{y} << level) | x) * 2) + (upper ? 1 : 0);
  }
  explicit MicroOrder(uint32_t of_level) : level(of_level), index_of(size_t{2} << (2 * of_level), UINT32_MAX) {
    for (uint32_t index = 0; index < (1u << (2 * level)); ++index) {
      float corners[3][2] = {};
      micro2bary(index, level, corners);
      index_of[Slot(level, (double{corners[0][0]} + corners[1][0] + corners[2][0]) / 3.0, (double{corners[0][1]} + corners[1][1] + corners[2][1]) / 3.0)] = index;
    }
  }
};

struct Baked {  // of either bake
  std::array<std::vector<uint8_t>, 3> opacity;
  std::array<std::vector<uint32_t>, 3> has;                              // a bit a fragment
  std::array<std::vector<std::array<ommlod_GpuOmmSparseData, 2>>, 3> records;  // a fragment's, both faces
  std::array<uint32_t, 3> levels = {};
  std::array<uint32_t, 3> micro_levels = {};
  std::array<uint8_t, trees::MAX_BANDS> band_crowns = {};  // of the tree's row, as a ray reads them; the processor's bake has none
};

// What the coverage rays of the processor's bake met: a card's rays come one after the other in one thread, micro-triangle by micro-triangle
// [NV: ommlod_omm_bake_cpu.cpp bakeOmm, bakeFragmentCoverage], the nearest and the farthest hit by her own order (emitCoverageHit).
struct Met {
  struct Hit {
    uint32_t triangle = UINT32_MAX;
    float b1 = 0.f;
    float b2 = 0.f;
  };
  std::array<std::vector<std::array<Hit, 2>>, 3> rays;
};

// The hits of a fragment's two records in the bake `met` was taken from.
std::array<Met::Hit, 2> HitsOf(const Baked& baked, const Met& met, size_t card, size_t fragment) {
  const uint32_t rays = 1u << (2 * (baked.micro_levels[card] - baked.levels[card]));
  std::array<Met::Hit, 2> hits;
  for (size_t ray = fragment * rays; ray < (fragment + 1) * rays && ray < met.rays[card].size(); ++ray) {
    for (size_t face = 0; face < 2; ++face) {
      if (met.rays[card][ray][face].triangle != UINT32_MAX) {
        hits[face] = met.rays[card][ray][face];
      }
    }
    if (((baked.opacity[card][ray / 8] >> (ray % 8)) & 1) != 0) break;
  }
  return hits;
}

// A leaf record of the processor's bake holds its triangle's number: it gets the band of the crown value at its own hit, as the card's.
void BandsAtHits(const Subject& subject, const Met& met, Baked* baked) {
  const trees::Tree& tree = subject.tree;
  size_t records = 0;
  size_t lost = 0;  // records whose own hit is not the one found here
  for (size_t card = 0; card < 3; ++card) {
    for (size_t fragment = 0; fragment < baked->records[card].size(); ++fragment) {
      if (((baked->has[card][fragment / 32] >> (fragment % 32)) & 1) == 0) continue;
      const std::array<Met::Hit, 2> hits = HitsOf(*baked, met, card, fragment);
      for (size_t face = 0; face < 2; ++face) {
        const Met::Hit& hit = hits[face];
        uint32_t& packed = baked->records[card][fragment][face].nrmMtrl;
        ++records;
        if (hit.triangle == UINT32_MAX || tree.materials[hit.triangle] != packed >> 28) {
          ++lost;
          continue;
        }
        if (hit.triangle < tree.head.trunk_triangles) continue;
        const uint8_t* corners = tree.corner_crowns.data() + (size_t{hit.triangle} * 3);
        const double along = (((1.0 - hit.b1 - hit.b2) * corners[0]) + (hit.b1 * corners[1]) + (hit.b2 * corners[2])) / 255.0;
        const auto band = std::min(static_cast<uint32_t>(std::clamp(along, 0.0, 1.0) * tree.head.bands), tree.head.bands - 1);
        packed = (packed & 0x0FFFFFFFu) | ((tree.head.barks + band) << 28);
      }
    }
  }
  Need(records != 0 && lost == 0, std::format("{}: the hit of every record is found again: {} records, {} lost", subject.name, records, lost));
}

struct Scene {
  const Subject* subject = nullptr;
  bool alpha = false;
  Triangles mesh;
  Triangles cards;
  std::vector<MicroOrder> orders;  // of each card
  const Baked* cover = nullptr;    // the cards' opacity; none: closed
  double turn = 0.0;               // of the light rays into the tree
  uint32_t light_rays = 0;         // of a record; 0: NVIDIA's 32
  Met* met = nullptr;              // wanted of the next bake

  [[nodiscard]] bool Passes(uint32_t triangle, double b1, double b2) const {
    const trees::Tree& tree = subject->tree;
    if (!alpha || triangle < tree.head.trunk_triangles) return true;
    double u = 0.0;
    double v = 0.0;
    const std::array<double, 3> weights = {1.0 - b1 - b2, b1, b2};
    for (size_t corner = 0; corner < 3; ++corner) {
      const uint32_t uv = tree.attributes[tree.indices[(size_t{triangle} * 3) + corner]].uv;
      u += weights[corner] * XMConvertHalfToFloat(static_cast<uint16_t>(uv));
      v += weights[corner] * XMConvertHalfToFloat(static_cast<uint16_t>(uv >> 16));
    }
    // Linear, wrapped, with the card's 8 bits of place between two texels.
    const auto width = static_cast<int64_t>(subject->leaves->width);
    const auto height = static_cast<int64_t>(subject->leaves->height);
    const double x = std::round(((u * static_cast<double>(width)) - 0.5) * 256.0) / 256.0;
    const double y = std::round(((v * static_cast<double>(height)) - 0.5) * 256.0) / 256.0;
    const auto texel = [&](int64_t column, int64_t row) {
      return static_cast<double>(subject->alpha[static_cast<size_t>(((((row % height) + height) % height) * width) + (((column % width) + width) % width))]);
    };
    const auto left = static_cast<int64_t>(std::floor(x));
    const auto top = static_cast<int64_t>(std::floor(y));
    const double fx = x - static_cast<double>(left);
    const double fy = y - static_cast<double>(top);
    return ((((texel(left, top) * (1.0 - fx)) + (texel(left + 1, top) * fx)) * (1.0 - fy)) + (((texel(left, top + 1) * (1.0 - fx)) + (texel(left + 1, top + 1) * fx)) * fy)) >= tree.head.leaf_cutoff;
  }
  [[nodiscard]] bool CardCloses(uint32_t card, double b1, double b2) const {
    if (cover == nullptr) return true;
    const uint32_t micro = orders[card].index_of[MicroOrder::Slot(orders[card].level, b1, b2)];
    return micro != UINT32_MAX && ((cover->opacity[card][micro / 8] >> (micro % 8)) & 1) != 0;
  }
};

Point ToPoint(const float* values) { return {values[0], values[1], values[2]}; }

// NVIDIA's bake with our tracer. `cover`: the cards as the first of its two runs closed them (the kernel's second pass meets the cards with
// their micromaps).
bool BakeOnProcessor(Scene* scene, ommlod_OmmResult* cards, Baked* baked) {
  const trees::Tree& tree = scene->subject->tree;
  std::vector<float> uvs;
  std::vector<uint32_t> normals;
  for (const auto& attributes : tree.attributes) {
    normals.push_back(attributes.normal);
    uvs.push_back(XMConvertHalfToFloat(static_cast<uint16_t>(attributes.uv)));
    uvs.push_back(XMConvertHalfToFloat(static_cast<uint16_t>(attributes.uv >> 16)));
  }
  const std::vector<uint32_t> materials(tree.materials.begin(), tree.materials.end());
  const ommlod_MeshDesc mesh = {.vertexPositions = tree.places.data()->data(), .vertexCount = tree.places.size(), .vertexPositionsStride = 12, .vertexNormals = normals.data(), .vertexNormalsStride = 4,
                                .vertexTexCoords = uvs.data(), .vertexTexCoordsStride = 8, .indices = tree.indices.data(), .triangleCount = tree.indices.size() / 3, .materialIds = materials.data()};
  const ommlod_OmmSourceEntry source = {};
  ommlod_CpuSourceGeometry* geometry = ommlod_createCpuSourceGeometry(&mesh, 1, &source, 1);
  const ommlod_CpuTracer tracer = {
      .user = scene,
      .enumerate =
          [](void* user, const float origin[3], const float dir[3], float, float end, uint32_t, ommlod_CpuEmitHitFn emit, void* emit_user) {
            const Scene& self = *static_cast<const Scene*>(user);
            std::array<Met::Hit, 2> met;
            float nearest = end;
            float farthest = 0.f;
            self.mesh.Walk(ToPoint(origin), ToPoint(dir), end, [&](uint32_t triangle, double t, double b1, double b2) {
              if (self.Passes(triangle, b1, b2)) {
                const ommlod_CpuRayHit hit = {.primitiveId = triangle, .t = static_cast<float>(t), .baryU = static_cast<float>(b1), .baryV = static_cast<float>(b2)};
                emit(emit_user, &hit);
                if (hit.t < nearest || (hit.t == nearest && met[0].triangle != UINT32_MAX && triangle < met[0].triangle)) {
                  nearest = hit.t;
                  met[0] = {triangle, hit.baryU, hit.baryV};
                }
                if (hit.t > farthest || (hit.t == farthest && met[1].triangle != UINT32_MAX && triangle < met[1].triangle)) {
                  farthest = hit.t;
                  met[1] = {triangle, hit.baryU, hit.baryV};
                }
              }
              return false;
            });
            if (self.met == nullptr) return;
            // The card by the way its rays go: 0 lies, 1 and 2 stand square to x and to z.
            const size_t card = (std::abs(dir[1]) > 0.5f ? 0 : (std::abs(dir[0]) > 0.5f ? 1 : 2));
            self.met->rays[card].push_back(met);
          },
      .occluded = [](void* user, const float origin[3], const float dir[3], float, float end, uint32_t mask) -> int {
        const Scene& self = *static_cast<const Scene*>(user);
        if (mask == OMMLOD_BAKE_MASK_SOURCE) {
          const Point turned = {dir[0] + self.turn, dir[1] - self.turn, dir[2] + self.turn};
          return self.mesh.Walk(ToPoint(origin), turned, end, [&](uint32_t triangle, double, double b1, double b2) { return self.Passes(triangle, b1, b2); }) ? 1 : 0;
        }
        return self.cards.Walk(ToPoint(origin), ToPoint(dir), end, [&](uint32_t card, double, double b1, double b2) { return self.CardCloses(card, b1, b2); }) ? 1 : 0;
      }};
  const ommlod_CpuOmmBakeParams params = {.frontAndBack = 1, .ommsPerPlane = 1, .numAoSamples = scene->light_rays, .parallelFor = [](void*, size_t count, ommlod_CpuOmmBakeBodyFn body, void* body_user) {
                                            std::vector<std::jthread> threads;
                                            for (size_t index = 0; index < count; ++index) threads.emplace_back([=] { body(body_user, index); });
                                          }};
  ommlod_CpuOmmBakeResult result = {};
  const int32_t code = (geometry != nullptr ? ommlod_bakeOmmCpu(cards, geometry, &tracer, &params, &result) : -1);
  ommlod_destroyCpuSourceGeometry(geometry);
  if (code != 0 || result.ommCount != 3) {
    std::printf("NVIDIA's processor bake: %d\n", code);
    return false;
  }
  for (size_t card = 0; card < 3; ++card) {
    baked->levels[card] = cards->ommDescs[card].subdivisionLevel;
    baked->micro_levels[card] = cards->ommDescs[card].micromapSubdivisionLevel;
    const uint8_t* bits = result.opacity + result.ommOpacityOffset[card];
    baked->opacity[card].assign(bits, bits + (result.ommOpacityBits[card] / 8));
    const uint32_t fragments = 1u << (2 * baked->levels[card]);
    baked->has[card].assign((fragments + 31) / 32, 0);
    baked->records[card].assign(fragments, {});
    for (uint32_t fragment = 0; fragment < fragments; ++fragment) {
      const auto& block = result.sparseBlocks[result.ommSparseBlockOffset[card] + (fragment / 32)];
      if (((block.bitmask >> (fragment % 32)) & 1) == 0) continue;
      baked->has[card][fragment / 32] |= 1u << (fragment % 32);
      const size_t record = result.ommSparseDataOffset[card] + ((block.baseIndex + std::popcount(block.bitmask & ((1u << (fragment % 32)) - 1))) * size_t{2});
      baked->records[card][fragment] = {result.sparseData[record], result.sparseData[record + 1]};
    }
  }
  ommlod_destroyCpuOmmBakeResult(&result);
  return true;
}

// ---- the card ----------------------------------------------------------------------------------------------------------------------------
struct Card {
  ComPtr<ID3D12Device5> device;
  ComPtr<ID3D12InfoQueue> messages;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList4> list;
  ComPtr<ID3D12Fence> fence;
  ComPtr<ID3D12DescriptorHeap> heap;
  ComPtr<ID3D12Resource> table;
  std::vector<ComPtr<ID3D12Resource>> pictures;
  uint64_t value = 0;
  static constexpr UINT BAKE_FIRST = 1;
  static constexpr UINT PICTURES_FIRST = BAKE_FIRST + TreeCards::DESCRIPTORS;
  static constexpr UINT PICTURES = 16;

  bool Create() {
    const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
    DXGI_ADAPTER_DESC1 description = {};
    if (!adapter || FAILED(adapter->GetDesc1(&description)) || (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) return false;
    // D3D12\D3D12Core.dll beside the exe (run.ps1): the Agility SDK's runtime, as in the helper.
    std::array<wchar_t, MAX_PATH> path = {};
    GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    const std::string agility = (std::filesystem::path(path.data()).parent_path() / "D3D12").string() + "\\";
    ComPtr<ID3D12SDKConfiguration1> configuration;
    ComPtr<ID3D12DeviceFactory> factory;
    if (FAILED(D3D12GetInterface(CLSID_D3D12SDKConfiguration, IID_PPV_ARGS(&configuration))) || FAILED(configuration->CreateDeviceFactory(621, agility.c_str(), IID_PPV_ARGS(&factory)))) return false;
    if (ComPtr<ID3D12Debug> debug; GetEnvironmentVariableW(L"RENODX_TW_D3D12_DEBUG", nullptr, 0) != 0 && SUCCEEDED(factory->GetConfigurationInterface(CLSID_D3D12Debug, IID_PPV_ARGS(&debug)))) {
      debug->EnableDebugLayer();
    }
    if (FAILED(factory->CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device)))) return false;
    device.As(&messages);
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = PICTURES_FIRST + 2 + PICTURES, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))) || FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))
        || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))) || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))
        || FAILED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap)))) {
      return false;
    }
    list->Close();
    return true;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE Place(UINT descriptor) const {
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += SIZE_T{descriptor} * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return handle;
  }
  ComPtr<ID3D12Resource> Buffer(uint64_t bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON) const {
    const D3D12_HEAP_PROPERTIES properties = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> buffer;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&buffer));
    return buffer;
  }
  void Begin() {
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
  }
  bool Run() {
    if (FAILED(list->Close())) return false;
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++value);
    for (int waited = 0; fence->GetCompletedValue() < value && waited < 20000; ++waited) Sleep(1);
    return fence->GetCompletedValue() >= value && SUCCEEDED(device->GetDeviceRemovedReason());
  }
  std::vector<uint8_t> Read(ID3D12Resource* source, uint64_t at, uint64_t bytes) {
    const ComPtr<ID3D12Resource> back = Buffer(bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    Begin();
    list->CopyBufferRegion(back.Get(), 0, source, at, bytes);
    std::vector<uint8_t> result(bytes);
    void* data = nullptr;
    if (!Run() || FAILED(back->Map(0, nullptr, &data))) return {};
    std::memcpy(result.data(), data, bytes);
    back->Unmap(0, nullptr);
    return result;
  }
  // Picture `id` of the table: the finest mip of each subject's leaves at 1 + its place.
  bool PutPictures(const std::vector<Subject>& subjects) {
    std::vector<HitTextureEntry> entries(PICTURES);
    const auto put = [&](uint32_t id, const D3D12_RESOURCE_DESC& desc, const uint8_t* bytes, uint32_t row_bytes, uint32_t rows) {
      const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      ComPtr<ID3D12Resource> picture;
      if (FAILED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&picture)))) return false;
      D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
      uint64_t size = 0;
      device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &size);
      const ComPtr<ID3D12Resource> upload = Buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
      uint8_t* data = nullptr;
      upload->Map(0, nullptr, reinterpret_cast<void**>(&data));
      for (uint32_t row = 0; row < rows; ++row) std::memcpy(data + (size_t{row} * footprint.Footprint.RowPitch), bytes + (size_t{row} * row_bytes), row_bytes);
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = picture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
      const D3D12_RESOURCE_BARRIER read = {.Transition = {.pResource = picture.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = D3D12_RESOURCE_STATE_COPY_DEST, .StateAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE}};
      Begin();
      list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      list->ResourceBarrier(1, &read);
      if (!Run()) return false;
      device->CreateShaderResourceView(picture.Get(), nullptr, Place(PICTURES_FIRST + 2 + id));
      entries[id] = {.descriptor = id, .mips = 1, .size = static_cast<uint32_t>(desc.Width) | (desc.Height << 16)};
      pictures.push_back(picture);
      return true;
    };
    for (size_t index = 0; index < subjects.size(); ++index) {
      if (!subjects[index].leaves) continue;
      const trees::Picture& leaves = *subjects[index].leaves;
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = leaves.width, .Height = leaves.height, .DepthOrArraySize = 1, .MipLevels = 1, .Format = leaves.format, .SampleDesc = {.Count = 1}};
      if (!put(static_cast<uint32_t>(index) + 1, desc, leaves.Mip(0).data(), ((leaves.width + 3) / 4) * leaves.block_bytes, (leaves.height + 3) / 4)) return false;
    }
    table = Buffer(entries.size() * sizeof(entries[0]), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    void* data = nullptr;
    table->Map(0, nullptr, &data);
    std::memcpy(data, entries.data(), entries.size() * sizeof(entries[0]));
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Buffer = {.NumElements = PICTURES, .StructureByteStride = sizeof(entries[0])}};
    device->CreateShaderResourceView(table.Get(), &view, Place(PICTURES_FIRST));
    const D3D12_UNORDERED_ACCESS_VIEW_DESC none = {.ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = 1, .StructureByteStride = 4}};
    device->CreateUnorderedAccessView(nullptr, nullptr, &none, Place(PICTURES_FIRST + 1));
    return true;
  }
  size_t Messages() const {
    size_t bad = 0;
    if (!messages) return bad;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      if (FAILED(messages->GetMessage(index, message, &size)) || message->Severity > D3D12_MESSAGE_SEVERITY_WARNING || message->ID == 1328 || message->ID == 989) continue;
      if (++bad <= 12) std::printf("  D3D12 %d: %s\n", static_cast<int>(message->ID), message->pDescription);
    }
    return bad;
  }
};

// The class with the add-on's half of the block played here: a tree goes only at STATE_NONE (tree_species.hpp Send).
struct Player {
  Card* card;
  const std::vector<Subject>* subjects;
  HANDLE mapping = nullptr;
  trees::Block* block = nullptr;
  std::map<uint32_t, ComPtr<ID3D12Resource>> places;
  std::map<uint32_t, TreeCards::Card> standing;
  std::array<std::vector<uint8_t>, 16> opacity;
  TreeCards cards;
  uint32_t requests = 0;
  bool other_leaves = false;  // the planted fault: the next tree's picture
  bool leaves_whole = true;

  bool Create(std::span<const uint8_t> kernel) {
    mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(trees::Block), trees::BlockName(GetCurrentProcessId()).c_str());
    block = static_cast<trees::Block*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(trees::Block)));
    std::memset(block, 0, sizeof(trees::Block));
    block->version = trees::BLOCK_VERSION;
    const std::string refusal = TreeCards::Refusal(card->device.Get(), true);
    if (!refusal.empty()) std::printf("refused: %s\n", refusal.c_str());
    return refusal.empty() && cards.Open(GetCurrentProcessId())
           && cards.Create(card->device.Get(), card->queue.Get(), card->heap.Get(), Card::BAKE_FIRST, HitTextures::RANGES, kernel,
                           {
                               .whole = [this](uint32_t) { return leaves_whole; },
                               .bind =
                                   [this](ID3D12GraphicsCommandList* list) {
                                     D3D12_GPU_DESCRIPTOR_HANDLE pictures = card->heap->GetGPUDescriptorHandleForHeapStart();
                                     pictures.ptr += uint64_t{Card::PICTURES_FIRST} * card->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                                     list->SetComputeRootDescriptorTable(TreeCards::ROOT_PICTURES, pictures);
                                   },
                               .place =
                                   [this](uint32_t species, uint64_t bytes) {
                                     places[species] = card->Buffer((bytes + 255) & ~uint64_t{255}, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
                                     return places[species]->GetGPUVirtualAddress();
                                   },
                               .unplace = [this](uint32_t species) { places.erase(species); },
                               .stands =
                                   [this](ID3D12GraphicsCommandList*, TreeCards::Card&& stands) {
                                     standing[stands.species] = std::move(stands);
                                     return true;
                                   },
                               .say = [](const std::string& line) { std::printf("  %s\n", line.c_str()); },
                           });
  }
  ~Player() {
    if (block != nullptr) UnmapViewOfFile(block);
    if (mapping != nullptr) CloseHandle(mapping);
  }
  void Send(uint32_t species, uint32_t broken_index = 0) {
    const trees::Tree& tree = (*subjects)[species - 1].tree;
    block->head = tree.head;
    block->head.species = species;
    block->head.leaf_texture = (tree.head.bands == 0 ? 0 : (other_leaves ? (species % static_cast<uint32_t>(subjects->size())) + 1 : species));
    uint8_t* data = block->data.data();
    const auto put = [&](const void* bytes, size_t count) {
      std::memcpy(data, bytes, count);
      data += count;
    };
    put(tree.places.data(), tree.places.size() * 12);
    put(tree.attributes.data(), tree.attributes.size() * 8);
    std::vector<uint32_t> indices = tree.indices;
    if (broken_index != 0) indices.front() = broken_index;
    put(indices.data(), indices.size() * 4);
    put(tree.materials.data(), tree.materials.size());
    put(tree.corner_crowns.data(), tree.corner_crowns.size());
    if (data != block->data.data() + trees::DataBytes(tree.head.vertices, tree.head.indices)) {
      Need(false, "a tree's bytes in the block are as many as the helper reads");  // else it bakes from what the last tree left there
    }
    ++block->sent;
  }
  // One request; `runs` false: its list is made and never sent.
  bool Request(bool runs = true) {
    if (block->taken == block->sent) {
      for (uint32_t species = 1; species <= subjects->size(); ++species) {
        if (block->states[species - 1] != trees::STATE_NONE) continue;
        Send(species);
        break;
      }
    }
    ++requests;
    card->Begin();
    cards.Advance(card->list.Get(), card->value + 1, card->fence->GetCompletedValue());
    if (!runs) {
      card->list->Close();
      cards.NotRun(card->value + 1);
      return true;
    }
    if (!card->Run()) return false;
    if (const auto bits = TreeCardsTest::OfBake(cards); bits.buffer != nullptr) {
      opacity[bits.species] = card->Read(bits.buffer, bits.at, bits.bytes);
    }
    return true;
  }
  bool Settle(uint32_t most) {
    for (uint32_t request = 0; request < most; ++request) {
      if (!Request()) return false;
      if (std::ranges::all_of(std::span(block->states).first(subjects->size()), [](uint32_t state) { return state == trees::STATE_BAKED || state == trees::STATE_REFUSED; })) return true;
    }
    return false;
  }
  // What the store holds of a species, as the rays will read it.
  bool Take(uint32_t species, const ommlod_OmmResult& reference, Baked* baked) {
    if (block->states[species - 1] != trees::STATE_BAKED || opacity[species].empty()) return false;
    const auto row_bytes = card->Read(cards.Rows(), uint64_t{species} * sizeof(TreeCards::Row), sizeof(TreeCards::Row));
    const auto store = card->Read(cards.Store(), uint64_t{species - 1} * TreeCards::TREE_ROOM, TreeCards::TREE_ROOM);
    if (row_bytes.empty() || store.empty()) return false;
    TreeCards::Row row;
    std::memcpy(&row, row_bytes.data(), sizeof(row));
    baked->band_crowns = row.band_crowns;
    const uint64_t room = (uint64_t{species - 1} * TreeCards::TREE_ROOM) / 8;
    size_t bits_at = 0;
    for (size_t index = 0; index < 3; ++index) {
      baked->levels[index] = (row.levels >> (4 * index)) & 15;
      baked->micro_levels[index] = reference.ommDescs[index].micromapSubdivisionLevel;
      const size_t bits = size_t{1} << (2 * baked->micro_levels[index]);
      baked->opacity[index].assign(opacity[species].begin() + bits_at, opacity[species].begin() + bits_at + (bits / 8));
      bits_at += bits / 8;
      const uint32_t fragments = 1u << (2 * baked->levels[index]);
      baked->has[index].assign((fragments + 31) / 32, 0);
      baked->records[index].assign(fragments, {});
      for (uint32_t fragment = 0; fragment < fragments; ++fragment) {
        ommlod_GpuOmmSparseBlock block_of = {};
        std::memcpy(&block_of, store.data() + ((row.first_block[index] + (fragment / 32) - room) * 8), 8);
        if (((block_of.bitmask >> (fragment % 32)) & 1) == 0) continue;
        baked->has[index][fragment / 32] |= 1u << (fragment % 32);
        const uint64_t record = row.first_record - room + ((block_of.baseIndex + std::popcount(block_of.bitmask & ((1u << (fragment % 32)) - 1))) * uint64_t{2});
        if ((record + 2) * 8 > store.size()) return false;
        std::memcpy(baked->records[index][fragment].data(), store.data() + (record * 8), 16);
      }
    }
    return true;
  }
};

// ---- the comparison ------------------------------------------------------------------------------------------------------------------------
constexpr std::array<const char*, 6> NUMBERS = {"opacity bits", "fragments with a record", "UV", "normal", "light ratio", "material"};
constexpr size_t LIGHT = 4;
using Shares = std::array<double, NUMBERS.size()>;
struct Comparison {
  Shares shares = {1, 1, 1, 1, 1, 1};
  // With a record in both bakes; `other`: its UV, its normal or its material is apart. Bakes that can't be compared: no small count.
  uint64_t records = 1000;
  uint64_t other = 1000;
  double flipped = 0.0;  // records apart where 0.1 % of the rays they hang on flip
};

bool StepsApart(uint32_t a, uint32_t b, uint32_t steps, bool wraps) {
  const uint32_t distance = (a > b ? a - b : b - a);
  return (wraps ? std::min(distance, steps - distance) : distance) > 1;
}
bool OtherUv(const ommlod_GpuOmmSparseData& a, const ommlod_GpuOmmSparseData& b) {
  return StepsApart(a.uvAo & 0xFFF, b.uvAo & 0xFFF, 4096, true) || StepsApart((a.uvAo >> 12) & 0xFFF, (b.uvAo >> 12) & 0xFFF, 4096, true);
}
bool OtherNormal(const ommlod_GpuOmmSparseData& a, const ommlod_GpuOmmSparseData& b) {
  return StepsApart(a.nrmMtrl & 0x3FFF, b.nrmMtrl & 0x3FFF, 16383, false) || StepsApart((a.nrmMtrl >> 14) & 0x3FFF, (b.nrmMtrl >> 14) & 0x3FFF, 16383, false);
}

Comparison Compare(const Baked& ours, const Baked& reference) {
  std::array<uint64_t, NUMBERS.size()> other = {};
  std::array<uint64_t, NUMBERS.size()> all = {};
  uint64_t other_records = 0;
  double flipped = 0.0;
  for (size_t card = 0; card < 3; ++card) {
    const uint32_t rays = 1u << (2 * (reference.micro_levels[card] - reference.levels[card]));
    if (ours.levels[card] != reference.levels[card] || ours.opacity[card].size() != reference.opacity[card].size()) return {};
    for (size_t byte = 0; byte < ours.opacity[card].size(); ++byte) other[0] += std::popcount(static_cast<uint8_t>(ours.opacity[card][byte] ^ reference.opacity[card][byte]));
    all[0] += ours.opacity[card].size() * 8;
    all[1] += ours.records[card].size();
    for (size_t fragment = 0; fragment < ours.records[card].size(); ++fragment) {
      const uint32_t bit = 1u << (fragment % 32);
      const bool here = (ours.has[card][fragment / 32] & bit) != 0;
      const bool there = (reference.has[card][fragment / 32] & bit) != 0;
      other[1] += (here != there ? 1 : 0);
      if (!here || !there) continue;
      // Up to and with the first closed one, as HitsOf.
      uint32_t used = 1;
      for (size_t ray = fragment * rays; used < rays && ((reference.opacity[card][ray / 8] >> (ray % 8)) & 1) == 0; ++ray) ++used;
      flipped += 2.0 * (1.0 - std::pow(0.999, used));
      for (size_t face = 0; face < 2; ++face) {
        const auto& a = ours.records[card][fragment][face];
        const auto& b = reference.records[card][fragment][face];
        for (size_t number = 2; number < NUMBERS.size(); ++number) ++all[number];
        const bool uv = OtherUv(a, b);
        const bool normal = OtherNormal(a, b);
        const bool material = (a.nrmMtrl >> 28) != (b.nrmMtrl >> 28);
        other[2] += uv ? 1 : 0;
        other[3] += normal ? 1 : 0;
        other[LIGHT] += StepsApart(a.uvAo >> 24, b.uvAo >> 24, 256, false) ? 1 : 0;
        other[5] += material ? 1 : 0;
        other_records += (uv || normal || material) ? 1 : 0;
      }
    }
  }
  Comparison result = {.records = all[2], .other = other_records, .flipped = flipped};
  for (size_t number = 0; number < result.shares.size(); ++number) result.shares[number] = static_cast<double>(other[number]) / static_cast<double>(std::max<uint64_t>(all[number], 1));
  return result;
}
// `left_out`: a number that has a row of its own.
std::string Text(std::span<const double> shares, size_t left_out = NUMBERS.size()) {
  std::string text;
  for (size_t number = 0; number < shares.size(); ++number) {
    if (number == left_out) continue;
    text += std::format("{}{} {:.3f} %", (number == 0 ? "" : ", "), NUMBERS[number], shares[number] * 100.0);
  }
  return text;
}

// The records whose light is more than a step apart, and what the eye gets of it: how much brighter or darker a record is, and the whole tree.
struct Apart {
  size_t records = 0;
  size_t other = 0;
  double whole = 1.0;  // the tree's light against the processor's, less 1, over the records that stand on the same hit
  std::string text;
};
Apart LightApart(const Baked& ours, const Baked& reference) {
  if (ours.levels != reference.levels) return {.text = "cards of other levels"};  // other fragments: a read past the smaller one's
  std::array<double, 2> sum = {};
  std::array<double, 2> same_hit = {};
  size_t records = 0;
  size_t other = 0;
  double apart = 0.0;
  double most = 0.0;
  for (size_t card = 0; card < 3; ++card) {
    for (size_t fragment = 0; fragment < ours.records[card].size(); ++fragment) {
      if (((ours.has[card][fragment / 32] & reference.has[card][fragment / 32]) >> (fragment % 32) & 1) == 0) continue;
      for (size_t face = 0; face < 2; ++face) {
        const auto& record = ours.records[card][fragment][face];
        const auto& other_record = reference.records[card][fragment][face];
        const uint32_t a = record.uvAo >> 24;
        const uint32_t b = other_record.uvAo >> 24;
        ++records;
        sum[0] += a;
        sum[1] += b;
        // Another hit has another light; how many there are is the row before's.
        if (!OtherUv(record, other_record) && !OtherNormal(record, other_record)) {
          same_hit[0] += a;
          same_hit[1] += b;
        }
        const double share = std::abs(static_cast<double>(a) - b) / std::max(b, 1u);
        other += (std::max(a, b) - std::min(a, b) > 1) ? 1 : 0;
        apart += share;
        most = std::max(most, share);
      }
    }
  }
  return {.records = records,
          .other = other,
          .whole = (same_hit[1] == 0.0 ? 1.0 : (same_hit[0] / same_hit[1]) - 1.0),
          .text = std::format("{} of {} records, a record {:.3f} % on average and {:.0f} % at most, the whole tree {:+.3f} %", other, records, apart * 100.0 / static_cast<double>(std::max<size_t>(records, 1)), most * 100.0,
                              ((sum[0] / std::max(sum[1], 1.0)) - 1.0) * 100.0)};
}

// The crown value corner by corner: `off` is the planted fault, the band read so many places on. False: a row of it is red.
bool Crowns(const Subject& subject, const Baked& ours, const Baked& reference, const Met& met, uint32_t off) {
  const trees::Tree& tree = subject.tree;
  if (tree.head.bands == 0) return true;
  if (ours.levels != reference.levels) {
    Check(false, std::format("{}: crown value corner by corner: cards of other levels", subject.name));
    return false;
  }
  struct Band {
    size_t records = 0;
    double exact = 0.0;
  };
  std::array<Band, trees::MAX_BANDS> bands = {};
  double least = 1e9;
  double most = -1e9;
  for (size_t at = size_t{tree.head.trunk_triangles} * 3; at < tree.indices.size(); ++at) {
    least = std::min(least, double{subject.crowns[tree.indices[at]]});
    most = std::max(most, double{subject.crowns[tree.indices[at]]});
  }
  const double bar = ((most - least) / (2.0 * tree.head.bands)) + (1.0 / 510.0);
  size_t records = 0;
  size_t outside = 0;  // of them, farther from the exact value than its band allows
  size_t on_trunk = 0;  // of those, with a hit that has no crown value (or, after a red row above, none at all)
  double read = 0.0;
  double exact = 0.0;
  for (size_t card = 0; card < 3; ++card) {
    for (size_t fragment = 0; fragment < reference.records[card].size(); ++fragment) {
      if (((ours.has[card][fragment / 32] & reference.has[card][fragment / 32]) >> (fragment % 32) & 1) == 0) continue;
      const std::array<Met::Hit, 2> hits = HitsOf(reference, met, card, fragment);
      for (size_t face = 0; face < 2; ++face) {
        const Met::Hit& hit = hits[face];
        const uint32_t material = ours.records[card][fragment][face].nrmMtrl >> 28;
        if (material < tree.head.barks) continue;
        ++records;
        if (hit.triangle < tree.head.trunk_triangles || hit.triangle == UINT32_MAX) {
          ++outside;
          ++on_trunk;
          continue;
        }
        const std::array<double, 3> weights = {1.0 - hit.b1 - hit.b2, hit.b1, hit.b2};
        double value = 0.0;
        for (size_t corner = 0; corner < 3; ++corner) value += weights[corner] * subject.crowns[tree.indices[(size_t{hit.triangle} * 3) + corner]];
        const uint32_t band = material - tree.head.barks;
        const double of_band = ours.band_crowns[(band + off) % ours.band_crowns.size()] / 255.0;
        exact += value;
        read += of_band;
        outside += (std::abs(of_band - value) > bar + (1.0 / 510.0)) ? 1 : 0;
        if ((reference.records[card][fragment][face].nrmMtrl >> 28) != material || band >= bands.size()) continue;
        ++bands[band].records;
        bands[band].exact += value;
      }
    }
  }
  Need(records != 0, std::format("{}: {} leaf records", subject.name, records));
  read /= static_cast<double>(std::max<size_t>(records - on_trunk, 1));
  exact /= static_cast<double>(std::max<size_t>(records - on_trunk, 1));
  bool within = std::abs(read - exact) <= 0.02;
  Check(within, std::format("{}: crown value corner by corner, the tree: {:.4f} read, {:.4f} exact", subject.name, read, exact));
  const bool each = static_cast<double>(outside) <= std::max(2.0, 0.002 * static_cast<double>(records));
  Check(each, std::format("{}: crown value corner by corner, each record: {} of {} farther than half a band + 2/510 ({:.4f}); {} of them on the trunk", subject.name, outside, records, bar + (1.0 / 510.0), on_trunk));
  within = within && each;
  for (uint32_t band = 0; band < tree.head.bands; ++band) {
    if (bands[band].records == 0) continue;
    const double mean = bands[band].exact / static_cast<double>(bands[band].records);
    const double value = ours.band_crowns[(band + off) % ours.band_crowns.size()] / 255.0;
    const std::string text = std::format("{}: crown value corner by corner, band {}: {:.4f} read, {:.4f} exact over {} records (bar {:.4f})", subject.name, band, value, mean, bands[band].records, bar);
    if (bands[band].records < 64) {
      std::printf("     told: %s\n", text.c_str());
      continue;
    }
    const bool right = std::abs(value - mean) <= bar;
    Check(right, text);
    within = within && right;
  }
  return within;
}

struct Means {
  size_t records = 0;
  double light = 0.0;
  double crown = 0.0;
  double solid = 0.0;  // share of the leaf records whose texel, or one beside it, passes
};
Means Average(const Baked& baked, const Subject& subject) {
  Means means;
  size_t leaves = 0;
  size_t passes = 0;
  for (size_t card = 0; card < 3; ++card) {
    for (size_t fragment = 0; fragment < baked.records[card].size(); ++fragment) {
      if (((baked.has[card][fragment / 32] >> (fragment % 32)) & 1) == 0) continue;
      for (const auto& record : baked.records[card][fragment]) {
        ++means.records;
        means.light += static_cast<double>(record.uvAo >> 24) / 255.0 * OMMLOD_SPARSE_AO_SCALE;
        const uint32_t material = record.nrmMtrl >> 28;
        if (material < subject.tree.head.barks) continue;
        ++leaves;
        means.crown += subject.tree.head.band_crowns[std::min<uint32_t>(material - subject.tree.head.barks, trees::MAX_BANDS - 1)];
        if (!subject.leaves) continue;
        const auto width = static_cast<int64_t>(subject.leaves->width);
        const auto height = static_cast<int64_t>(subject.leaves->height);
        const auto x = static_cast<int64_t>(static_cast<double>(record.uvAo & 0xFFF) / 4095.0 * static_cast<double>(width));
        const auto y = static_cast<int64_t>(static_cast<double>((record.uvAo >> 12) & 0xFFF) / 4095.0 * static_cast<double>(height));
        bool passed = false;
        for (int64_t row = -1; row <= 1; ++row) {
          for (int64_t column = -1; column <= 1; ++column) {
            passed = passed || subject.alpha[static_cast<size_t>((((y + row + height) % height) * width) + ((x + column + width) % width))] >= subject.tree.head.leaf_cutoff;
          }
        }
        passes += passed ? 1 : 0;
      }
    }
  }
  means.light /= static_cast<double>(std::max<size_t>(means.records, 1));
  means.crown /= static_cast<double>(std::max<size_t>(leaves, 1));
  means.solid = (leaves == 0 ? 1.0 : static_cast<double>(passes) / static_cast<double>(leaves));
  return means;
}

// Light let through: the mesh's and the cards' share of rays over the box's circle, 26 directions.
std::array<double, 3> LightThrough(const Scene& scene) {
  const auto& head = scene.subject->tree.head;
  Point middle = {};
  double radius = 0.0;
  for (size_t axis = 0; axis < 3; ++axis) {
    middle[axis] = (double{head.box_low[axis]} + head.box_high[axis]) / 2.0;
    radius += std::pow((double{head.box_high[axis]} - head.box_low[axis]) / 2.0, 2.0);
  }
  radius = std::sqrt(radius);
  std::array<double, 3> result = {};  // the mesh's closed share, the cards', the greatest difference
  for (int direction = 0; direction < 27; ++direction) {
    if (direction == 13) continue;
    Point to = {static_cast<double>((direction % 3) - 1), static_cast<double>(((direction / 3) % 3) - 1), static_cast<double>((direction / 9) - 1)};
    const double length = std::sqrt(Dot(to, to));
    for (double& value : to) value /= length;
    Point side = Cross(to, std::abs(to[1]) < 0.9 ? Point{0.0, 1.0, 0.0} : Point{1.0, 0.0, 0.0});
    const double side_length = std::sqrt(Dot(side, side));
    for (double& value : side) value /= side_length;
    const Point up = Cross(side, to);
    int mesh = 0;
    int cards = 0;
    constexpr int SIDE = 48;
    for (int ray = 0; ray < SIDE * SIDE; ++ray) {
      const double x = ((((ray % SIDE) + 0.5) / SIDE) * 2.0) - 1.0;
      const double y = ((((ray / SIDE) + 0.5) / SIDE) * 2.0) - 1.0;
      Point from = {};
      for (size_t axis = 0; axis < 3; ++axis) from[axis] = middle[axis] + (radius * ((side[axis] * x) + (up[axis] * y) - (to[axis] * 2.0)));
      mesh += scene.mesh.Walk(from, to, radius * 4.0, [&](uint32_t triangle, double, double b1, double b2) { return scene.Passes(triangle, b1, b2); }) ? 1 : 0;
      cards += scene.cards.Walk(from, to, radius * 4.0, [&](uint32_t card, double, double b1, double b2) { return scene.CardCloses(card, b1, b2); }) ? 1 : 0;
    }
    result[0] += mesh / (26.0 * SIDE * SIDE);
    result[1] += cards / (26.0 * SIDE * SIDE);
    result[2] = std::max(result[2], std::abs(mesh - cards) / static_cast<double>(SIDE * SIDE));
  }
  return result;
}

// The class's own cards (rt_tree_cards.hpp Opacity), from the box turned as there.
void MakeCards(const trees::Tree& tree, ommlod_OmmResult* cards) {
  ommlod_OmmOptions options = ommlod_getDefaultOmmOptions();
  options.targetOmmSubdivisionLevel = 4.f;
  options.targetOmmScale = 5.f;
  options.superSampleSubdivisionLevel = 2;
  options.flags = ommlod_OmmFlagTriangle;
  const std::array<float, 3> low = {tree.head.box_low[2], tree.head.box_low[0], tree.head.box_low[1]};
  const std::array<float, 3> high = {tree.head.box_high[2], tree.head.box_high[0], tree.head.box_high[1]};
  ommlod_createOmmFromAABB(cards, low.data(), high.data(), 0, &options);
  for (size_t corner = 0; corner < 9; ++corner) {
    float* place = cards->vertexPositions + (corner * 3);
    std::rotate(place, place + 1, place + 3);
  }
}

void Bake(Card* card, const std::vector<Subject>& subjects, const std::string& fault, const std::string& set) {
  struct Reference {
    ommlod_OmmResult cards = {};
    Scene scene;
    Baked solid;
    Baked alpha;
    Met met;  // of `alpha`
    std::array<double, 2> bar = {};  // of the opacity bits and the fragments with a record
  };
  std::vector<Reference> references(subjects.size());
  for (size_t index = 0; index < subjects.size(); ++index) {
    Reference& reference = references[index];
    const trees::Tree& tree = subjects[index].tree;
    MakeCards(tree, &reference.cards);
    reference.cards.sourceTriangleCount = tree.indices.size() / 3;
    reference.cards.perSourceTriangleGroup = static_cast<uint32_t*>(std::calloc(reference.cards.sourceTriangleCount, 4));
    reference.cards.perSourceTriangleMaterial = static_cast<uint32_t*>(std::calloc(reference.cards.sourceTriangleCount, 4));
    std::ranges::copy(tree.materials, reference.cards.perSourceTriangleMaterial);
    Scene& scene = reference.scene;
    scene.subject = &subjects[index];
    for (size_t at = 0; at < tree.indices.size(); at += 3) {
      scene.mesh.triangles.push_back({ToPoint(tree.places[tree.indices[at]].data()), ToPoint(tree.places[tree.indices[at + 1]].data()), ToPoint(tree.places[tree.indices[at + 2]].data())});
    }
    for (size_t at = 0; at < 3; ++at) {
      const float* corners = reference.cards.vertexPositions + (at * 9);
      scene.cards.triangles.push_back({ToPoint(corners), ToPoint(corners + 3), ToPoint(corners + 6)});
      scene.orders.emplace_back(reference.cards.ommDescs[at].micromapSubdivisionLevel);
    }
    scene.mesh.Build();
    scene.cards.Build();
    bool right = true;
    for (const bool alpha : {false, true}) {
      Baked& baked = (alpha ? reference.alpha : reference.solid);
      scene.alpha = alpha;
      scene.cover = nullptr;
      Baked first;
      right = right && BakeOnProcessor(&scene, &reference.cards, &first);
      scene.cover = &first;
      reference.met = {};
      scene.met = &reference.met;
      right = right && BakeOnProcessor(&scene, &reference.cards, &baked);
      scene.met = nullptr;
      scene.cover = nullptr;
      if (right) {
        BandsAtHits(subjects[index], reference.met, &baked);
      }
    }
    Need(right, subjects[index].name + ": NVIDIA's bake on the processor");
    if (!right) return;
    scene.cover = &reference.alpha;
    for (const auto& [turn, light_rays] : {std::pair{1e-5, 0u}, {1e-7, 0u}, {0.0, 512u}}) {
      scene.turn = turn;
      scene.light_rays = light_rays;
      if (Baked again; fault.empty() && set.empty() && BakeOnProcessor(&scene, &reference.cards, &again)) {
        std::printf("     told: its light rays turned by %.7f, %u a record: light ratio %.3f %%; %s\n", turn, (light_rays == 0 ? 32u : light_rays), Compare(again, reference.alpha).shares[LIGHT] * 100.0, LightApart(again, reference.alpha).text.c_str());
      }
    }
    scene.turn = 0.0;
    scene.light_rays = 0;
    scene.cover = nullptr;
  }

  // First without the alpha test, neither in the coverage nor in the crown's shade: the two bakes' own rounding.
  {
    Player solid = {.card = card, .subjects = &subjects};
    if (!solid.Create({std::data(TREE_CARD_BAKE_OPEN), std::size(TREE_CARD_BAKE_OPEN)}) || !solid.Settle(400)) {
      Need(false, "the bake without the alpha test ran");
      return;
    }
    for (uint32_t index = 0; index < subjects.size(); ++index) {
      Baked baked;
      Shares shares = Comparison().shares;
      if (solid.Take(index + 1, references[index].cards, &baked)) {
        shares = Compare(baked, references[index].solid).shares;
      }
      Need(std::ranges::max(shares) < 0.05, std::format("{}: without the alpha test like NVIDIA's processor bake: {}", subjects[index].name, Text(shares)));
      std::ranges::transform(std::span(shares).first(references[index].bar.size()), references[index].bar.begin(), [](double share) { return std::max(share * 1.25, 0.001); });
      std::printf("     its bar: %s\n", Text(references[index].bar).c_str());
    }
  }
  {
    Player once = {.card = card, .subjects = &subjects};
    if (!once.Create({std::data(TREE_CARD_BAKE_MET_TWICE), std::size(TREE_CARD_BAKE_MET_TWICE)}) || !once.Settle(400)) {
      Need(false, "the bake that looks for triangles met twice ran");
      return;
    }
    for (uint32_t index = 0; index < subjects.size(); ++index) {
      Baked baked;
      const bool there = once.Take(index + 1, references[index].cards, &baked);
      size_t bits = 0;
      size_t closed = 0;
      for (const auto& of_card : baked.opacity) {  // the three cards' own: the class rounds their room up to 256 bytes, which no ray fills
        bits += of_card.size() * 8;
        for (const uint8_t byte : of_card) closed += std::popcount(byte);
      }
      Check(there && closed == bits, std::format("{}: no ray meets a triangle twice: {} of {} did", subjects[index].name, bits - closed, bits));
    }
  }
  std::fflush(stdout);

  std::span<const uint8_t> kernel = {std::data(TREE_CARD_BAKE), std::size(TREE_CARD_BAKE)};
  if (fault == "solid") kernel = {std::data(TREE_CARD_BAKE_SOLID), std::size(TREE_CARD_BAKE_SOLID)};
  if (fault == "flag") kernel = {std::data(TREE_CARD_BAKE_FLAG), std::size(TREE_CARD_BAKE_FLAG)};
  if (fault == "shade") kernel = {std::data(TREE_CARD_BAKE_SHADE), std::size(TREE_CARD_BAKE_SHADE)};
  if (fault == "weights") kernel = {std::data(TREE_CARD_BAKE_WEIGHTS), std::size(TREE_CARD_BAKE_WEIGHTS)};
  Player player = {.card = card, .subjects = &subjects, .other_leaves = fault == "picture"};
  if (!player.Create(kernel) || !player.Settle(400)) {
    Need(false, "the bake ran");
    return;
  }
  std::printf("%zu trees in %u requests\n", subjects.size(), player.requests);
  uint32_t leafy = 0;
  uint32_t leafy_caught = 0;
  Comparison leafy_records = {.records = 0, .other = 0};
  Apart leafy_light;
  bool palm_right = true;
  for (uint32_t index = 0; index < subjects.size(); ++index) {
    const Subject& subject = subjects[index];
    Reference& reference = references[index];
    Baked baked;
    if (!player.Take(index + 1, reference.cards, &baked)) {
      Need(false, subject.name + ": baked");
      continue;
    }
    const Comparison comparison = Compare(baked, reference.alpha);
    const Means ours = Average(baked, subject);
    const Means theirs = Average(reference.alpha, subject);
    // A row of its own: the light of a record hangs on 64 rays past the leaves' holes, the rest on the coverage rays alone.
    const Apart light_apart = LightApart(baked, reference.alpha);
    const bool light_within = std::abs(light_apart.whole) <= 0.002 && static_cast<double>(light_apart.other) <= 0.062 * static_cast<double>(light_apart.records);
    bool within = static_cast<double>(comparison.other) <= std::max(2.0, 0.002 * static_cast<double>(comparison.records));
    for (size_t number = 0; number < reference.bar.size(); ++number) within = within && comparison.shares[number] <= reference.bar[number];
    Check(within, std::format("{}: cards and records like NVIDIA's processor bake with the alpha test: {}; {} of {} records apart", subject.name, Text(comparison.shares, LIGHT), comparison.other, comparison.records));
    const std::string light_row = std::format("{}: whole light like NVIDIA's processor bake, where the hit is the same: {:+.3f} %; told: all records {:+.3f} %, {}", subject.name, light_apart.whole * 100.0,
                                              ((ours.light / theirs.light) - 1.0) * 100.0, light_apart.text);
    if (set == "others" || !fault.empty()) {
      Check(light_within, light_row);
    } else {
      std::printf("     told: %s\n", light_row.c_str());
    }
    within = within && light_within;
    Check(ours.solid >= 0.99, std::format("{}: {:.2f} % of its leaf records lie on a solid texel (the processor's {:.2f} %)", subject.name, ours.solid * 100.0, theirs.solid * 100.0));
    Check(std::abs(ours.crown - theirs.crown) <= 0.02, std::format("{}: mean crown value {:.4f}, the processor's {:.4f}", subject.name, ours.crown, theirs.crown));
    // Another picture's or whole leaves' records are hits of their own.
    const bool crowns_right = (!fault.empty() && fault != "bands" && fault != "weights") || Crowns(subject, baked, reference.alpha, reference.met, (fault == "bands" ? 1 : 0));
    if (subject.name.starts_with("palm_date_a")) {
      palm_right = crowns_right;
    }
    if (subject.tree.head.bands != 0) {
      leafy_records.records += comparison.records;
      leafy_records.other += comparison.other;
      leafy_records.flipped += comparison.flipped;
      leafy_light.records += light_apart.records;
      leafy_light.other += light_apart.other;
      ++leafy;
      leafy_caught += (within && ours.solid >= 0.99) ? 0 : 1;
    }
    reference.scene.alpha = true;
    reference.scene.cover = &baked;
    const auto light = LightThrough(reference.scene);
    const TreeCards::Card& stands = player.standing.at(index + 1);
    // 7c takes a face's axis by this order.
    constexpr std::array<size_t, 3> AXIS = {1, 0, 2};
    const auto& box = subject.tree.head;
    for (size_t at = 0; at < AXIS.size(); ++at) {
      const size_t axis = AXIS[at];
      const float share = (at == 0 ? 0.75f : 0.5f);
      const float place = (box.box_low[axis] * (1.f - share)) + (box.box_high[axis] * share);
      bool there = true;
      for (size_t corner = 0; corner < 3; ++corner) there = there && std::abs(stands.corners[(at * 9) + (corner * 3) + axis] - place) < 1e-3f;
      Check(there, std::format("{}: card {} stands square to {} at {:.3f}", subject.name, at, "xyz"[axis], place));
    }
    std::printf("     told: %zu records, mean light ratio %.4f (the processor's %.4f); closed over 26 directions: mesh %.4f, cards %.4f, most apart %.4f; bottom level %llu B\n", ours.records, ours.light,
                theirs.light, light[0], light[1], light[2], static_cast<unsigned long long>(stands.bytes));
  }
  Check(static_cast<double>(leafy_records.other) <= leafy_records.flipped,
        std::format("records like NVIDIA's processor bake with the alpha test, all leafy trees: {} of {}, {:.1f} where 0.1 % of their rays flip", leafy_records.other, leafy_records.records, leafy_records.flipped));
  if (set == "others") {
    Check(static_cast<double>(leafy_light.other) <= static_cast<double>(leafy_light.records) * (1.0 - std::pow(0.999, 32)),
          std::format("light like NVIDIA's processor bake with the alpha test, all leafy trees: {} of {} records apart, {:.3f} %", leafy_light.other, leafy_light.records,
                      static_cast<double>(leafy_light.other) * 100.0 / static_cast<double>(std::max<size_t>(leafy_light.records, 1))));
  }
  if (!fault.empty()) std::printf("FAULT %s: %u of %u leafy trees caught\n", fault.c_str(), leafy_caught, leafy);
  // The planted faults that must show do so on every leafy tree: here "caught" is the failure run.ps1 wants.
  if ((fault == "solid" || fault == "picture" || fault == "shade") && (leafy == 0 || leafy_caught != leafy)) failures = 0;
  if ((fault == "bands" || fault == "weights") && palm_right) failures = 0;
}

// The first tree's picture loses its finest mip between the two passes.
void LeavesGo(Card* card, const std::vector<Subject>& subjects) {
  const std::vector<Subject> one = {subjects.front()};
  ommlod_OmmResult cards = {};
  MakeCards(one[0].tree, &cards);
  std::array<Baked, 3> baked;  // two undisturbed, then the disturbed one
  for (size_t play = 0; play < baked.size(); ++play) {
    Player player = {.card = card, .subjects = &one};
    if (!player.Create({std::data(TREE_CARD_BAKE), std::size(TREE_CARD_BAKE)})) {
      Check(false, "the class was made for one tree");
      return;
    }
    if (play == 2) {
      player.Request();
      Check(one[0].tree.head.bands != 0 && !player.opacity[1].empty() && player.block->states[0] == trees::STATE_READ, "a leafy tree's first pass ran");
      player.leaves_whole = false;
      for (int request = 0; request < 4; ++request) player.Request();
      Check(player.block->states[0] == trees::STATE_READ && player.standing.empty(), "leaves that go between the two passes: no cards without them");
      player.leaves_whole = true;
    }
    Check(player.Settle(100) && player.Take(1, cards, &baked[play]), std::format("one tree's bake {} ends with cards", play));
  }
  const Shares undisturbed = Compare(baked[1], baked[0]).shares;
  const Shares disturbed = Compare(baked[2], baked[0]).shares;
  bool within = true;
  for (size_t number = 0; number < disturbed.size(); ++number) within = within && disturbed[number] <= std::max(undisturbed[number], 0.001);
  Check(within, std::format("whole again, an undisturbed bake's cards: {} (two of those: {})", Text(disturbed), Text(undisturbed)));
  ommlod_destroyOmmResult(&cards);
}

void Life(Card* card, const std::vector<Subject>& subjects) {
  LeavesGo(card, subjects);
  Player player = {.card = card, .subjects = &subjects};
  if (!player.Create({std::data(TREE_CARD_BAKE), std::size(TREE_CARD_BAKE)})) {
    Check(false, "the class was made");
    return;
  }
  // Each of a tree's three requests once without its list running.
  for (uint32_t steps = 0; steps < 3; ++steps) {
    bool ran = true;
    for (uint32_t request = 0; request <= steps; ++request) ran = ran && player.Request();
    player.Request(false);
    Check(ran, std::format("a request that never ran after {} that did", steps + 1));
  }
  Check(player.Settle(400), "every tree is baked all the same");
  Check(player.standing.size() == subjects.size() && std::ranges::all_of(player.standing, [](const auto& entry) { return entry.second.bottom_level != 0 && entry.second.micromaps; }),
        "each has its bottom level and its micromaps");
  // A new scene in the middle of a bake.
  player.cards.Gone(1);
  Check(player.block->states[0] == trees::STATE_NONE, "a card let go of: NONE at once");
  player.Request();
  player.Request();
  player.standing.clear();
  player.cards.Forget(card->value);
  Check(std::ranges::all_of(player.block->states, [](uint32_t state) { return state == trees::STATE_NONE; }), "a new scene: every state is NONE at once");
  Check(player.Settle(400) && player.standing.size() == subjects.size(), "and every tree comes again and is baked again");
  player.Send(1, 0x7FFFFFFFu);
  for (int request = 0; request < 3; ++request) player.Request();
  Check(player.block->states[0] == trees::STATE_REFUSED, "a tree with an index past its corners is refused");
  // The same while the older tree under its number is baked: that one's end changes nothing.
  player.cards.Gone(1);
  player.Request();
  Check(player.block->states[0] == trees::STATE_READ, "the tree comes again");
  player.Send(1, 0x7FFFFFFFu);
  for (int request = 0; request < 8; ++request) player.Request();
  Check(player.block->states[0] == trees::STATE_REFUSED, "refused it stays when the older bake ends");
}
}  // namespace

int main(int argc, char** argv) {
  const std::string cell = (argc > 1 ? argv[1] : "");
  if (argc < 4) {
    std::printf("tests <bake|life|stump> <trees, 6 at most> <packs...> [others|seen] [fault=solid|picture|flag|shade|bands|weights]\n");
    return 2;
  }
  std::string fault;
  std::string set;
  std::vector<std::filesystem::path> packs;
  for (int index = 3; index < argc; ++index) {
    const std::string argument = argv[index];
    if (argument.starts_with("fault=")) {
      fault = argument.substr(6);
    } else if (argument == "others" || argument == "seen") {
      set = argument;
    } else {
      packs.emplace_back(argument);
    }
  }
  planted = !fault.empty();
  const trees::Index index(packs);
  const std::vector<Subject> subjects = ReadSubjects(index, std::clamp<size_t>(std::strtoul(argv[2], nullptr, 10), 1, 6), set);
  if (subjects.empty()) return 2;
  if (cell == "stump") {
    for (const Subject& subject : subjects) {
      const float height = subject.tree.head.box_high[1] - subject.tree.head.box_low[1];
      Check(height >= 0.8f * subject.card_height, std::format("{}: {:.1f} m high, the game's card {:.1f} m", subject.name, height, subject.card_height));
      const trees::Tree& tree = subject.tree;
      if (tree.head.bands == 0) continue;
      size_t with_area = 0;
      for (size_t at = size_t{tree.head.trunk_triangles} * 3; at < tree.indices.size(); at += 3) {
        const Point first = ToPoint(tree.places[tree.indices[at]].data());
        const Point twice_area = Cross(Sub(ToPoint(tree.places[tree.indices[at + 1]].data()), first), Sub(ToPoint(tree.places[tree.indices[at + 2]].data()), first));
        with_area += (Dot(twice_area, twice_area) > 1e-12) ? 1 : 0;
      }
      const size_t leaves = (tree.indices.size() / 3) - tree.head.trunk_triangles;
      Check(with_area * 10 >= leaves * 9, std::format("{}: {} of {} leaf triangles have an area", subject.name, with_area, leaves));
    }
  } else {
    Card card;
    if (!card.Create() || !card.PutPictures(subjects)) {
      std::printf("FAIL no graphics card for it\n");
      return 2;
    }
    if (cell == "life") {
      Life(&card, subjects);
    } else {
      Bake(&card, subjects, fault, set);
    }
    if (GetEnvironmentVariableW(L"RENODX_TW_D3D12_DEBUG", nullptr, 0) != 0) {
      Check(card.messages && card.Messages() == 0, "the debug layer has nothing to say");
    }
  }
  std::printf("%s %s: %s\n", cell.c_str(), fault.c_str(), (failures == 0 ? "PASS" : "FAIL"));
  return failures == 0 ? 0 : 1;
}
