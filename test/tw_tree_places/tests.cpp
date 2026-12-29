/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Far trees (R-2584): the game draws a tree as its mesh and as its card while it fades from one to the other. rt_place.cs_6_5.hlsl on the
// card, as rt_d3d12.hpp binds it: which of the two stands in the rays.
// shares  50 trees each whose card has 0.1, 0.4, 0.6 and 0.9 of the tree, the mesh the rest: mesh, mesh, card, card, one a place.
// walk    547 trees fading back and forth over 40 frames, then 200 still ones; cards placed every frame, meshes every 4th or when what is drawn
//         of them changes, as the add-on does. At every place, every frame, exactly one. With and without a view, with and without RT_SCENE_OWN_MOTION.
// flags   every one of those frames: a card, drawn or kept, is forced opaque and never culled by its side, as NVIDIA's (dx12_forest_ray_tracing
//         forest_6_write_instances.comp.hlsl:259).
// head    every one of those frames: the cards counted by the shader and its largest radius are the processor's; a frame without trees says 0, 0.
// room    the longest way to a key of the trees in the table, and the keys that found no room: none.
// sways   547 swaying trees fading back and forth over 60 frames, their meshes drawn every frame and hidden, as the helper hides them behind their
//         swaying copies. At every place, every frame: a whole tree has its still copy once, hidden, and no card; one with less than half of its
//         share on the card its still copy once, shown (its swaying copy is left out: tw_rt_bodies), and no card; every other exactly its card.
//         More than 1,000 of each, else VOID.
// fades   200 trees whose card has 0, 0.1, 0.4 and 1 of them: the game's fade is asked of the 50 whole meshes alone, never of a mesh that stands for a
//         tree whose card shows too (dx12_forest_ray_tracing forest_2_update_groups.comp.hlsl:60-134, a hard change). The fade is a mark here.
// hosts   without RT_SCENE_CARDS, and with numbers where the shares stand (Warhammer III's fade of 1000): the same bytes as before the cards.
// A guard before every verdict: trees stood there as cards and as meshes, else VOID. Each cell has a planted fault it must fail with.
#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <random>
#include <string>
#include <vector>

#include "test/tw_kept_casters/place_card.hpp"

#include "kept_boxes.h"
#include "place.h"
#include "place_base.h"
#include "place_card_asked.h"
#include "place_fades.h"
#include "place_fades_standing.h"
#include "place_head_kept.h"
#include "place_kept_mute.h"
#include "place_share_always.h"
#include "place_share_lost.h"
#include "place_still_hidden.h"

using namespace place_card;

namespace {

// rt_place's PLACE_*.
constexpr uint32_t FOLIAGE = 1;
constexpr uint32_t HIDDEN = 2;
constexpr uint32_t FAR_TREE = 32;
// In its sway_flags.
constexpr uint32_t SWAY_CUT = 1;
constexpr uint32_t CARDS = 64;
constexpr uint32_t CARD_MASK = 0x80;
constexpr uint32_t FADE_MARK = 1u << 23;  // rt_fade_word.hlsli, in a desc's frame
constexpr uint32_t CARD_FLAGS = 1 | 4;  // D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE, _FORCE_OPAQUE
constexpr size_t SPECIES = 8;
constexpr uint32_t KEPT_FRAMES = 300;

struct Tree {
  size_t species = 0;
  Rows place = {};
  Rows card_place = {};  // up to 1.2 cm beside it
  double distance = 0.;
};

int failures = 0;
void Report(const char* cell, bool pass, const std::string& text) {
  std::printf("%s %s: %s\n", pass ? "PASS" : "FAIL", cell, text.c_str());
  failures += pass ? 0 : 1;
}

// The meshes' records are the species' numbers, their cards' follow.
struct Forest {
  std::vector<Mesh> meshes = std::vector<Mesh>(SPECIES * 2);
  std::vector<Tree> trees;
};

Forest MakeForest(size_t count, uint32_t seed) {
  std::mt19937 random(seed);
  const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
  Forest forest;
  for (uint32_t index = 0; index < forest.meshes.size(); ++index) {
    Mesh& mesh = forest.meshes[index];
    mesh.record = index;
    mesh.card = index >= SPECIES;
    const auto wide = static_cast<float>(uniform(2., 5.));
    mesh.box = {.low = {-wide, 0.f, -wide}, .high = {wide, static_cast<float>(uniform(6., 18.)), wide}};
    // A mesh is built where its first instance stood; the cards at the origin.
    if (!mesh.card) mesh.build = Place(uniform(-900., 900.), uniform(0., 60.), uniform(-900., 900.), uniform(-3.1, 3.1), uniform(0.8, 1.3));
  }
  for (size_t index = 0; index < count; ++index) {
    const double x = (static_cast<double>(index % 24) * 9.) - 700. + uniform(-3., 3.);
    const double y = uniform(0., 60.);
    const double z = (static_cast<double>(index / 24) * 9.) + 300. + uniform(-3., 3.);
    const double yaw = uniform(-3.1, 3.1);
    const double size = uniform(0.8, 1.3);
    forest.trees.push_back({.species = index % SPECIES, .place = Place(x, y, z, yaw, size),
                            .card_place = Place(x + uniform(-0.012, 0.012), y + uniform(-0.012, 0.012), z + uniform(-0.012, 0.012), yaw, size), .distance = uniform(120., 320.)});
  }
  return forest;
}

struct Seen {
  size_t cards = 0;
  size_t meshes = 0;
  size_t none = 0;  // places
  size_t two = 0;
  size_t wrong = 0;     // the other one than `wanted`
  size_t strangers = 0;  // descs at no tree
  size_t flags = 0;      // cards without CARD_FLAGS
  bool head = true;
  size_t longest = 0;  // probes
  size_t no_room = 0;
};

// rt_place's TreeKey, both halves.
std::array<uint32_t, 2> TreeKey(uint32_t kind, const std::array<int32_t, 3>& cell) {
  const uint32_t record = 0xC0000000u + kind;
  const auto word = [&](size_t axis) { return static_cast<uint32_t>(cell[axis]); };
  uint32_t key = record * 0x9E3779B1u;
  key = (key ^ word(0)) * 0x85EBCA77u;
  key = (key ^ word(1)) * 0xC2B2AE3Du;
  key = (key ^ word(2)) * 0x27D4EB2Fu;
  uint32_t check = (record ^ 0x165667B1u) * 0x27D4EB2Fu;
  check = (check ^ (check >> 15) ^ word(0)) * 0x9E3779B1u;
  check = (check ^ (check >> 15) ^ word(1)) * 0x85EBCA77u;
  check = (check ^ (check >> 15) ^ word(2)) * 0xC2B2AE3Du;
  return {(key ^ (key >> 15)) | 1u, (check ^ (check >> 15)) | 1u};
}

// The tree a desc stands for, by its place, its mesh and its mask (none: the trees' count).
size_t TreeAt(const Forest& forest, const Desc& desc) {
  const Mesh& mesh = forest.meshes[desc.Record()];
  std::array<double, 3> foot;
  for (size_t row = 0; row < 3; ++row) {
    const float* values = &desc.rows[row * 4];
    foot[row] = (double{values[0]} * mesh.build[3]) + (double{values[1]} * mesh.build[7]) + (double{values[2]} * mesh.build[11]) + values[3];
  }
  size_t nearest = forest.trees.size();
  for (size_t index = 0; index < forest.trees.size(); ++index) {
    const Rows& place = forest.trees[index].place;
    if (std::abs(foot[0] - place[3]) < 0.05 && std::abs(foot[1] - place[7]) < 0.05 && std::abs(foot[2] - place[11]) < 0.05) nearest = index;
  }
  if (nearest == forest.trees.size() || ((desc.id_and_mask >> 24) == CARD_MASK) != mesh.card || desc.Record() % SPECIES != forest.trees[nearest].species) return forest.trees.size();
  return nearest;
}

// A frame's scene against the forest. `wanted` (a tree each, or none): 1 its card, 0 its mesh.
void Judge(Card* card, const Forest& forest, std::span<const uint8_t> wanted, Seen* seen) {
  std::vector<std::array<uint32_t, 2>> at(forest.trees.size());
  uint32_t cards = 0;
  float radius = 0.f;
  for (const Desc& desc : card->Scene()) {
    const Mesh& mesh = forest.meshes[desc.Record()];
    const size_t nearest = TreeAt(forest, desc);
    if (nearest == forest.trees.size()) {
      ++seen->strangers;
      continue;
    }
    ++at[nearest][mesh.card ? 1 : 0];
    if (mesh.card) {
      ++cards;
      seen->flags += (desc.frame_and_flags >> 24) == CARD_FLAGS ? 0 : 1;
      const std::array<float, 3> size = {mesh.box.high[0] - mesh.box.low[0], mesh.box.high[1] - mesh.box.low[1], mesh.box.high[2] - mesh.box.low[2]};
      radius = std::max(radius, 0.5f * std::hypot(size[0], size[1], size[2]) * std::hypot(desc.rows[4], desc.rows[5], desc.rows[6]));
    }
  }
  for (size_t index = 0; index < at.size(); ++index) {
    const uint32_t there = at[index][0] + at[index][1];
    seen->none += there == 0 ? 1 : 0;
    seen->two += there > 1 ? 1 : 0;
    seen->cards += at[index][1];
    seen->meshes += at[index][0];
    if (!wanted.empty() && there == 1 && at[index][1] != wanted[index]) ++seen->wrong;
  }
  const std::array<uint32_t, 2> head = card->Cards();
  if (head[0] != cards || std::abs(std::bit_cast<float>(head[1]) - radius) > radius * 1e-5f) seen->head = false;
}

// The draws of a frame: the trees' cards of which something shows, and the meshes whose turn it is or whose drawn trees changed. `sways`: the
// meshes sway, so they are drawn every frame and hidden.
class Game {
 public:
  explicit Game(const Forest* forest, bool sways = false) : forest_(forest), sways_(sways), drawn_(SPECIES) {}
  std::vector<Draw> Frame(uint32_t frame, const std::vector<double>& card_shares) {
    std::vector<Draw> draws;
    strong_.clear();
    for (size_t species = 0; species < SPECIES; ++species) {
      Draw mesh = {.mesh = &forest_->meshes[species], .job_flags = FOLIAGE | (sways_ ? HIDDEN : 0u)};
      Draw card = {.mesh = &forest_->meshes[SPECIES + species], .job_flags = FOLIAGE | FAR_TREE};
      std::vector<size_t> drawn;
      for (size_t index = 0; index < forest_->trees.size(); ++index) {
        const Tree& tree = forest_->trees[index];
        if (tree.species != species) continue;
        const auto share = static_cast<float>(card_shares[index]);
        if (share < 1.f) {
          drawn.push_back(index);
          mesh.places.push_back(tree.place);
          mesh.gone.push_back(share);
        }
        if (share > 0.f) {
          card.places.push_back(tree.card_place);
          card.gone.push_back(1.f - share);
          Cell(tree.card_place, (1.f - card.gone.back()) >= 0.5f ? 2u : 3u);
        }
      }
      if (!drawn.empty()) {
        if (!sways_ && (frame + species) % 4 != 0 && drawn == drawn_[species]) {
          mesh.places.clear();
          mesh.gone.clear();
          mesh.bits = DRAWN | RESTED;
        }
        for (size_t index = 0; index < mesh.places.size(); ++index) {
          if (1.f - mesh.gone[index] > 0.5f) Cell(mesh.places[index], 1u);
        }
        draws.push_back(std::move(mesh));
      }
      drawn_[species] = std::move(drawn);
      if (!card.places.empty()) draws.push_back(std::move(card));
    }
    return draws;
  }
  // The keys of this frame's draws in the table.
  void Room(Card* card, Seen* seen) const {
    const std::vector<uint32_t> state = card->State();
    const std::vector<uint32_t> checks = card->Checks();
    for (const auto& [kind, cell] : strong_) {
      const auto key = TreeKey(kind, cell);
      size_t probe = 0;
      while (probe < 32 && (state[4 + ((key[0] + probe) % ENTRIES)] != key[0] || checks[(key[0] + probe) % ENTRIES] != key[1])) ++probe;
      if (probe == 32) {
        ++seen->no_room;
      } else {
        seen->longest = std::max(seen->longest, probe + 1);
      }
    }
  }

 private:
  void Cell(const Rows& place, uint32_t kind) {
    const auto along = [](float metres) { return static_cast<int32_t>(std::floor(metres * 20.f)); };
    strong_.push_back({kind, {along(place[3]), along(place[7]), along(place[11])}});
  }
  const Forest* forest_;
  bool sways_;
  std::vector<std::vector<size_t>> drawn_;  // a species' trees drawn as meshes last frame
  std::vector<std::pair<uint32_t, std::array<int32_t, 3>>> strong_;
};

void Build(Card* card, const Forest& forest, ID3D12PipelineState* boxes) {
  std::vector<std::vector<std::array<float, 4>>> corners;
  for (const Mesh& mesh : forest.meshes) corners.push_back(Captured(Corners(mesh.box), mesh.build));
  card->Clear();
  card->Build(forest.meshes, corners, boxes);
}

Seen Shares(Card* card, ID3D12PipelineState* boxes, ID3D12PipelineState* place) {
  constexpr std::array<double, 4> CARD_SHARES = {0.1, 0.4, 0.6, 0.9};
  const Forest forest = MakeForest(200, 21);
  Build(card, forest, boxes);
  std::vector<double> shares;
  std::vector<uint8_t> wanted;
  for (size_t index = 0; index < forest.trees.size(); ++index) {
    shares.push_back(CARD_SHARES[index / 50]);
    wanted.push_back(shares.back() > 0.5 ? 1 : 0);
  }
  Game game(&forest);
  card->Frame(place, 1000, game.Frame(1000, shares), nullptr, KEPT_FRAMES, CARDS);
  Seen seen;
  Judge(card, forest, wanted, &seen);
  game.Room(card, &seen);
  return seen;
}

Seen Walk(Card* card, ID3D12PipelineState* boxes, ID3D12PipelineState* place, bool view, uint32_t flags) {
  const Forest forest = MakeForest(547, 22);
  const View behind = MakeView({-600., 90., 0.}, 0., -0.1, 0.8, 16. / 9., 1., 5000.);
  Build(card, forest, boxes);
  Game game(&forest);
  Seen seen;
  for (uint32_t step = 0; step < 240; ++step) {
    const double walked = 25. * std::sin(std::min(step, 40u) / 40. * 6.2831853 * 1.3);
    std::vector<double> shares;
    for (const Tree& tree : forest.trees) shares.push_back(std::clamp((tree.distance + walked - 200.) / 40., 0., 1.));
    card->Frame(place, 1000 + step, game.Frame(1000 + step, shares), view ? &behind : nullptr, KEPT_FRAMES, CARDS | flags);
    Judge(card, forest, {}, &seen);
    if (step % 10 == 0) game.Room(card, &seen);
  }
  // Nothing drawn and nothing kept: no cards any more.
  card->Frame(place, 1240 + KEPT_FRAMES + 10, {}, nullptr, 0, flags);
  if (card->Cards() != std::array<uint32_t, 2>{}) seen.head = false;
  return seen;
}

// Of the trees' meshes: the whole ones and those that stand for a fading tree, each with how many were asked for the game's fade.
std::array<size_t, 4> Fades(Card* card, ID3D12PipelineState* boxes, ID3D12PipelineState* place) {
  constexpr std::array<double, 4> CARD_SHARES = {0., 0.1, 0.4, 1.};
  const Forest forest = MakeForest(200, 25);
  Build(card, forest, boxes);
  std::vector<double> shares;
  for (size_t index = 0; index < forest.trees.size(); ++index) shares.push_back(CARD_SHARES[index / 50]);
  Game game(&forest);
  card->Frame(place, 1000, game.Frame(1000, shares), nullptr, KEPT_FRAMES, CARDS);
  std::array<size_t, 4> seen = {};
  for (const Desc& desc : card->Scene()) {
    const size_t tree = TreeAt(forest, desc);
    if (tree == forest.trees.size() || forest.meshes[desc.Record()].card) continue;
    const size_t kind = (shares[tree] == 0.) ? 0 : 2;
    ++seen[kind];
    seen[kind + 1] += (desc.frame_and_flags & FADE_MARK) != 0 ? 1 : 0;
  }
  return seen;
}

struct Swaying {
  size_t hidden = 0;  // trees that must have their still copy hidden, shown, and their card
  size_t shown = 0;
  size_t cards = 0;
  size_t wrong = 0;
  size_t strangers = 0;
};
Swaying Sways(Card* card, ID3D12PipelineState* boxes, ID3D12PipelineState* place) {
  const Forest forest = MakeForest(547, 24);
  Build(card, forest, boxes);
  Game game(&forest, true);
  Swaying seen;
  for (uint32_t step = 0; step < 60; ++step) {
    const double walked = 25. * std::sin(std::min(step, 40u) / 40. * 6.2831853 * 1.3);
    std::vector<double> shares;
    for (const Tree& tree : forest.trees) shares.push_back(std::clamp((tree.distance + walked - 200.) / 40., 0., 1.));
    card->Frame(place, 1000 + step, game.Frame(1000 + step, shares), nullptr, KEPT_FRAMES, CARDS | SWAY_CUT);
    std::vector<std::array<uint32_t, 3>> at(forest.trees.size());  // the still copy hidden, shown, the card
    for (const Desc& desc : card->Scene()) {
      const size_t tree = TreeAt(forest, desc);
      if (tree == forest.trees.size()) {
        ++seen.strangers;
        continue;
      }
      const size_t still = ((desc.id_and_mask >> 24) == 0 ? 0 : 1);
      ++at[tree][forest.meshes[desc.Record()].card ? 2 : still];
    }
    for (size_t tree = 0; tree < at.size(); ++tree) {
      const auto share = static_cast<float>(shares[tree]);
      // As the shader reads them: 1 - what the rows' 4th texel holds.
      const bool by_card = 1.f - (1.f - share) >= 0.5f;
      const bool whole = 1.f - share == 1.f;
      seen.cards += by_card ? 1 : 0;
      seen.hidden += whole ? 1 : 0;
      seen.shown += (!by_card && !whole) ? 1 : 0;
      seen.wrong += (at[tree] == std::array<uint32_t, 3>{whole ? 1u : 0u, (!by_card && !whole) ? 1u : 0u, by_card ? 1u : 0u}) ? 0 : 1;
    }
  }
  return seen;
}

std::string Text(const Seen& seen) {
  return std::format("{} cards, {} meshes; {} places with none, {} with both, {} with the wrong one, {} strangers; {} cards with other flags; head {}; longest way {}, {} keys without room", seen.cards,
                     seen.meshes, seen.none, seen.two, seen.wrong, seen.strangers, seen.flags, seen.head ? "right" : "WRONG", seen.longest, seen.no_room);
}
bool OneEach(const Seen& seen) { return seen.none == 0 && seen.two == 0 && seen.wrong == 0 && seen.strangers == 0; }

// The draws of other hosts: no cards, any number behind the rows.
std::vector<std::vector<Desc>> Hosts(Card* card, ID3D12PipelineState* boxes, ID3D12PipelineState* place) {
  std::vector<std::vector<Desc>> scenes;
  for (const uint32_t flags : {0u, SWAY_CUT, ONE_AT_A_PLACE, SWAY_CUT | ONE_AT_A_PLACE | OWN_MOTION}) {
    Forest forest = MakeForest(547, 23);
    for (Mesh& mesh : forest.meshes) mesh.card = false;
    Build(card, forest, boxes);
    Game game(&forest);
    for (uint32_t step = 0; step < 24; ++step) {
      std::vector<double> shares;
      for (const Tree& tree : forest.trees) shares.push_back(std::clamp((tree.distance + (step * 6.) - 260.) / 40., 0., 1.));
      std::vector<Draw> draws = game.Frame(1000 + step, shares);
      for (Draw& draw : draws) {
        draw.job_flags = (draw.mesh->record % 3 == 0) ? 0u : (draw.mesh->record % 3 == 1) ? FOLIAGE : (FOLIAGE | HIDDEN);
        for (size_t index = 0; index < draw.gone.size(); ++index) {
          if (index % 5 == 0) draw.gone[index] = 1000.f;
        }
      }
      card->Frame(place, 1000 + step, draws, nullptr, KEPT_FRAMES, flags);
      scenes.push_back(card->Scene());
    }
  }
  return scenes;
}

size_t Different(const std::vector<std::vector<Desc>>& a, const std::vector<std::vector<Desc>>& b) {
  size_t different = 0;
  for (size_t index = 0; index < a.size(); ++index) {
    different += (a[index].size() == b[index].size() && std::memcmp(a[index].data(), b[index].data(), a[index].size() * sizeof(Desc)) == 0) ? 0 : 1;
  }
  return different;
}

}  // namespace

int main() {
  Card card;
  const auto boxes = card.Pipeline(KEPT_BOXES);
  const auto place = card.Pipeline(PLACE);
  const auto kept_mute = card.Pipeline(PLACE_KEPT_MUTE);
  const auto share_lost = card.Pipeline(PLACE_SHARE_LOST);
  const auto head_kept = card.Pipeline(PLACE_HEAD_KEPT);

  const Seen shares = Shares(&card, boxes.Get(), place.Get());
  if (shares.cards == 0 || shares.meshes == 0) {
    Report("shares", false, "VOID, " + Text(shares));
  } else {
    Report("shares", OneEach(shares) && shares.flags == 0 && shares.head && shares.cards == 100 && shares.meshes == 100 && shares.no_room == 0, Text(shares));
  }
  const Seen lost = Shares(&card, boxes.Get(), share_lost.Get());
  Report("fault, the share not handed over", lost.two == 200, std::format("{} of 200 places with both", lost.two));

  for (const bool view : {false, true}) {
    for (const uint32_t flags : {0u, OWN_MOTION}) {
      const Seen walk = Walk(&card, boxes.Get(), place.Get(), view, flags);
      const bool there = walk.cards > 10000 && walk.meshes > 10000;
      Report("walk", there && OneEach(walk) && walk.flags == 0 && walk.head && walk.no_room == 0,
             std::format("{}{}{}", there ? "" : "VOID, ", view ? "in view" : "no view", flags != 0 ? ", own motion: " : ": ") + Text(walk));
    }
  }
  const Seen mute = Walk(&card, boxes.Get(), kept_mute.Get(), false, 0);
  Report("fault, a kept mesh's key left out", mute.two > 1000, Text(mute));
  const Seen head = Walk(&card, boxes.Get(), head_kept.Get(), false, 0);
  Report("fault, the head not cleared", OneEach(head) && !head.head, Text(head));

  const Seen asked = Walk(&card, boxes.Get(), card.Pipeline(PLACE_CARD_ASKED).Get(), false, 0);
  Report("fault, the cards not forced opaque", OneEach(asked) && asked.flags == asked.cards && asked.cards != 0, Text(asked));

  const auto say = [](const Swaying& seen) {
    return std::format("{} whole trees, {} fading ones, {} cards; {} places wrong, {} strangers", seen.hidden, seen.shown, seen.cards, seen.wrong, seen.strangers);
  };
  const Swaying sways = Sways(&card, boxes.Get(), place.Get());
  const bool all_there = sways.hidden > 1000 && sways.shown > 1000 && sways.cards > 1000;
  Report("sways", all_there && sways.wrong == 0 && sways.strangers == 0, (all_there ? "" : "VOID, ") + say(sways));
  const Swaying still = Sways(&card, boxes.Get(), card.Pipeline(PLACE_STILL_HIDDEN).Get());
  Report("fault, a fading swaying tree's still copy stays hidden", still.wrong > 1000 && still.strangers == 0, say(still));

  const auto say_fades = [](const std::array<size_t, 4>& seen) { return std::format("{} of {} whole trees asked, {} of {} that stand for a fading one", seen[1], seen[0], seen[3], seen[2]); };
  const auto fades = Fades(&card, boxes.Get(), card.Pipeline(PLACE_FADES).Get());
  Report("fades", fades == std::array<size_t, 4>{50, 50, 100, 0}, say_fades(fades));
  const auto standing = Fades(&card, boxes.Get(), card.Pipeline(PLACE_FADES_STANDING).Get());
  Report("fault, a tree that stands for its card is still faded by number", standing == std::array<size_t, 4>{50, 50, 100, 100}, say_fades(standing));

  const auto before = Hosts(&card, boxes.Get(), card.Pipeline(PLACE_BASE).Get());
  size_t descs = 0;
  for (const auto& scene : before) descs += scene.size();
  const size_t now = Different(before, Hosts(&card, boxes.Get(), place.Get()));
  const size_t always = Different(before, Hosts(&card, boxes.Get(), card.Pipeline(PLACE_SHARE_ALWAYS).Get()));
  Report("hosts", descs > 10000 && now == 0, std::format("{} of {} frames differ from before the cards ({} instances)", now, before.size(), descs));
  Report("fault, the shares heard by every host", always != 0, std::format("{} frames differ", always));
  std::printf("%s\n", failures == 0 ? "ALL PASS" : std::format("{} ROWS FAILED", failures).c_str());
  return failures == 0 ? 0 : 1;
}
