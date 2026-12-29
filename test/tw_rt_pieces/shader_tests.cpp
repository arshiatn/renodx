// What the shared pieces ask of three shaders, on their own text as C++ (shaders.py, hlsl_as_cpp.hpp), without a card:
//   rt_sway: its four modes over random marks, runs' borders inside a group of 64, runs that end empty: every kept cluster once, in its own run, in order;
//   rt_own_skies against rt_skies: the same captures are skies, with the reach of the helper's camera (rt_camera.hpp) against the add-on's.
//   the two readers of a hit's corner values (rt_material_hits.hlsli ReadHitEntry, rt_hit_read.hlsl): the draw's corner by its record's place, with
//   the helper's own piece in either half (rt_d3d12.hpp own_turn_ on top of the place) and in the add-on's pieces.
// Every planted fault must be found.
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "./hlsl_as_cpp.hpp"
#include "src/games/twattila/dlaa_helper/rt_corner_places.h"
using twattila::dlaa_helper::CORNER_IN_PIECE;
using twattila::dlaa_helper::CORNER_PLACES_OFFSET;
#include "shaders.inc"  // written by shaders.py
#include "src/games/twattila/dlaa_helper/rt_camera.hpp"
#include "src/games/twattila/dlaa_helper/rt_cluster_places.hpp"

namespace {

int failures = 0;
void Check(bool good, const std::string& name) {
  std::printf("%s %s\n", good ? "ok  " : "FAIL", name.c_str());
  failures += good ? 0 : 1;
}

constexpr uint32_t PLACE = 0x10000000;  // an instantiated cluster's address: its place
constexpr uint32_t BUILT = 0x20000000;  // a built one's

struct Clusters {
  uint32_t count = 0;
  uint32_t templated = 0;
  std::array<uint32_t, 3> borders = {};  // grass_first, grass_end, units_end
  uint32_t room = 0;
  std::vector<bool> marked;
};

Clusters Roll(std::mt19937* random) {
  const auto roll = [&](uint32_t sides) { return std::uniform_int_distribution<uint32_t>(0, sides - 1)(*random); };
  Clusters made = {.count = 1 + roll((roll(4) == 0) ? 5000 : 400)};
  made.templated = (roll(5) == 0) ? 0 : roll(made.count + 1);
  for (uint32_t& border : made.borders) border = (roll(3) == 0) ? (roll((made.count / 64) + 1) * 64) : roll(made.count + 1);
  std::ranges::sort(made.borders);
  made.room = made.count + roll(200);
  const uint32_t share = roll(5);  // of four: none, some, all of them marked
  for (uint32_t cluster = 0; cluster < made.count; ++cluster) made.marked.push_back(roll(4) < share);
  // A whole run out of range.
  if (roll(2) == 0) {
    const std::array<uint32_t, 5> ends = {0, made.borders[0], made.borders[1], made.borders[2], made.count};
    const uint32_t run = roll(4);
    std::fill(made.marked.begin() + ends[run], made.marked.begin() + ends[run + 1], true);
  }
  return made;
}

// The helper's passes in their order (rt_d3d12.hpp sway_pass). `BIND` puts a shader's constants and buffers where its text reads them.
#define SWAY(NAME)                                                                                                                        \
  std::string Run_##NAME(const Clusters& of, std::mt19937* random) {                                                                      \
    const twattila::dlaa_helper::ArgumentsLayout layout = {.room = of.room};                                                              \
    hlsl::RWByteAddressBuffer given, kept, lists, counts, addresses;                                                                      \
    given.words->assign(layout.Bytes() / 4, 0);                                                                                           \
    kept.words->assign(layout.Bytes() / 4, 0);                                                                                            \
    lists.words->assign(size_t{of.room} * 2, 0);                                                                                          \
    addresses.words->assign(size_t{of.room} * 4, 0);                                                                                      \
    counts.words->resize((NAME::GROUPS / 4) + ((size_t{of.count} + 63) / 64 * 4));                                                        \
    /* An older request's words stand in all but what the upload writes. */                                                                \
    for (uint32_t& word : *counts.words) word = (*random)() % 5000;                                                                       \
    std::fill_n(counts.words->begin(), 18, 0u);                                                                                           \
    for (uint32_t cluster = 0; cluster < of.count; ++cluster) {                                                                           \
      const bool instantiated = cluster < of.templated;                                                                                   \
      const auto at = static_cast<uint32_t>(instantiated ? cluster * 32u : layout.Built() + ((cluster - of.templated) * 64u));            \
      given.Store(at, cluster);                                                                                                           \
      given.Store(at + (instantiated ? 28u : 60u), of.marked[cluster] ? 1u : 0u);                                                         \
      if (instantiated) given.Store(static_cast<uint32_t>(layout.Places()) + (cluster * 8u), PLACE + cluster);                            \
    }                                                                                                                                     \
    NAME::cluster_count = of.count;                                                                                                       \
    NAME::templated_clusters = of.templated;                                                                                              \
    NAME::built_arguments = static_cast<uint32_t>(layout.Built());                                                                        \
    NAME::grass_first = of.borders[0];                                                                                                    \
    NAME::grass_end = of.borders[1];                                                                                                      \
    NAME::units_end = of.borders[2];                                                                                                      \
    NAME::templated_room = of.room;                                                                                                       \
    NAME::counts = counts;                                                                                                                \
    NAME::addresses = addresses;                                                                                                          \
    const auto pass = [&](uint32_t mode, const hlsl::RWByteAddressBuffer& from, const hlsl::RWByteAddressBuffer& to) {                    \
      NAME::mode = mode;                                                                                                                  \
      NAME::arguments = from;                                                                                                             \
      NAME::written = to;                                                                                                                 \
      if (mode == NAME::MODE_FIRSTS) {                                                                                                    \
        hlsl::RunGroup(64, [](uint32_t thread) { NAME::Main(hlsl::uint3(thread, 0u, 0u)); });                                             \
        return;                                                                                                                           \
      }                                                                                                                                   \
      for (uint32_t thread = 0; thread < (of.count + 63) / 64 * 64; ++thread) NAME::Main(hlsl::uint3(thread, 0u, 0u));                    \
    };                                                                                                                                    \
    pass(NAME::MODE_MASKS, given, kept);                                                                                                  \
    pass(NAME::MODE_FIRSTS, given, kept);                                                                                                 \
    pass(NAME::MODE_KEPT, given, kept);                                                                                                   \
    /* The builds: each built cluster's address behind the instantiated ones' room. */                                                    \
    for (uint32_t slot = 0; slot < counts.Load(NAME::CLAS_COUNTS); ++slot) {                                                              \
      addresses.Store((of.room + slot) * 8u, BUILT + kept.Load(static_cast<uint32_t>(layout.Built()) + (slot * 64u)));                    \
    }                                                                                                                                     \
    pass(NAME::MODE_LISTS, kept, lists);                                                                                                  \
    return Wrong(of, counts, kept, lists, addresses);                                                                                     \
  }

std::string Wrong(const Clusters& of, const hlsl::RWByteAddressBuffer& counts, const hlsl::RWByteAddressBuffer& kept, const hlsl::RWByteAddressBuffer& lists,
                  const hlsl::RWByteAddressBuffer& addresses) {
  if (*counts.outside + *kept.outside + *lists.outside + *addresses.outside != 0) return "a store past a buffer's end";
  const std::array<uint32_t, 5> ends = {0, of.borders[0], of.borders[1], of.borders[2], of.count};
  uint32_t listed = 0;
  for (uint32_t run = 0; run < 4; ++run) {
    uint32_t place = ends[run];
    for (uint32_t cluster = ends[run]; cluster < ends[run + 1]; ++cluster) {
      if (of.marked[cluster]) continue;
      const uint32_t wanted = (cluster < of.templated ? PLACE : BUILT) + cluster;
      if (lists.Load(place * 8) != wanted) {
        return std::format("run {} holds {:X} at its place {}, not cluster {}", run, lists.Load(place * 8), place - ends[run], cluster);
      }
      ++place;
    }
    if (counts.Load(run * 16) != place - ends[run]) return std::format("run {} counts {} clusters, {} are kept", run, counts.Load(run * 16), place - ends[run]);
    listed += place - ends[run];
  }
  const auto written = std::ranges::count_if(*lists.words, [](uint32_t word) { return word != 0; });
  if (written != listed) return std::format("{} addresses in the lists, {} clusters kept", written, listed);
  return {};
}

SWAY(sway)
SWAY(sway_exceptions)
SWAY(sway_run_places)
#undef SWAY

template <typename Run>
std::string FirstWrong(const Run& run, uint32_t rounds) {
  std::string wrong;
  std::mt19937 random(20261225);
  for (uint32_t round = 0; round < rounds && wrong.empty(); ++round) wrong = run(Roll(&random), &random);
  return wrong;
}

// A capture as rt_skies.cs_5_0.hlsl sees it in the game's captured buffer, and as rt_own_skies.hlsl sees it in the helper's own piece.
struct Sky {
  std::array<float, 16> view_projection = {};  // rows on column vectors
  std::array<float, 16> inverse = {};
  std::array<float, 3> camera = {};
  float reach = 0.f;  // the add-on's
  std::vector<hlsl::float4> corners;
};

std::array<double, 16> InverseOf(std::array<double, 16> of) {
  std::array<double, 16> made = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (size_t column = 0; column < 4; ++column) {
    size_t pivot = column;
    for (size_t row = column + 1; row < 4; ++row) {
      if (std::abs(of[(row * 4) + column]) > std::abs(of[(pivot * 4) + column])) pivot = row;
    }
    const double scale = 1.0 / of[(pivot * 4) + column];
    for (size_t part = 0; part < 4; ++part) {
      std::swap(of[(pivot * 4) + part], of[(column * 4) + part]);
      std::swap(made[(pivot * 4) + part], made[(column * 4) + part]);
      of[(column * 4) + part] *= scale;
      made[(column * 4) + part] *= scale;
    }
    for (size_t row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double by = of[(row * 4) + column];
      for (size_t part = 0; part < 4; ++part) {
        of[(row * 4) + part] -= by * of[(column * 4) + part];
        made[(row * 4) + part] -= by * made[(column * 4) + part];
      }
    }
  }
  return made;
}

Sky RollSky(std::mt19937* random) {
  const auto between = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(*random); };
  const auto roll = [&](uint32_t sides) { return std::uniform_int_distribution<uint32_t>(0, sides - 1)(*random); };
  Sky made = {.camera = {between(-900.f, 900.f), between(0.f, 200.f), between(-900.f, 900.f)}};
  const double yaw = between(0.f, 6.28f);
  const double pitch = between(-1.4f, 1.4f);
  const std::array<double, 3> forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const std::array<double, 3> right = {std::cos(yaw), 0.0, -std::sin(yaw)};
  const std::array<double, 3> up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]),
                                    (forward[0] * right[1]) - (forward[1] * right[0])};
  const double near_plane = between(0.5f, 2.f);
  const double far_plane = between(300.f, 6000.f);
  const bool endless = roll(5) == 0;
  const double z_scale = endless ? 1.0 : far_plane / (far_plane - near_plane);
  const auto row = [&](const std::array<double, 3>& axis, double scale, double shift, size_t index, std::array<double, 16>* into) {
    double moved = shift;
    for (size_t part = 0; part < 3; ++part) {
      (*into)[(index * 4) + part] = axis[part] * scale;
      moved -= axis[part] * scale * made.camera[part];
    }
    (*into)[(index * 4) + 3] = moved;
  };
  std::array<double, 16> view_projection = {};
  row(right, 1.1, 0.0, 0, &view_projection);
  row(up, 1.9, 0.0, 1, &view_projection);
  row(forward, z_scale, -near_plane * z_scale, 2, &view_projection);
  row(forward, 1.0, 0.0, 3, &view_projection);
  const std::array<double, 16> inverse = InverseOf(view_projection);
  for (size_t part = 0; part < 16; ++part) {
    made.view_projection[part] = static_cast<float>(view_projection[part]);
    made.inverse[part] = static_cast<float>(inverse[part]);
  }
  // As rt_core.hpp's skies reckon it, from the inverse.
  for (const float depth : {0.f, 1.f}) {
    const float w = (made.inverse[14] * depth) + made.inverse[15];
    if (std::abs(w) < 9.997584e-13f) {
      made.reach = std::numeric_limits<float>::max();
      break;
    }
    const float x = (((made.inverse[2] * depth) + made.inverse[3]) / w) - made.camera[0];
    const float y = (((made.inverse[6] * depth) + made.inverse[7]) / w) - made.camera[1];
    const float z = (((made.inverse[10] * depth) + made.inverse[11]) / w) - made.camera[2];
    made.reach = std::max(made.reach, std::sqrt((x * x) + (y * y) + (z * z)));
  }
  // A thing of the map, a dome around the camera, a box that holds the camera off its centre.
  const uint32_t kind = roll(3);
  const float size = (roll(2) == 0) ? between(20.f, 900.f) : between(3000.f, 20000.f);
  std::array<float, 3> centre = made.camera;
  if (kind == 0) centre = {between(-900.f, 900.f), between(-20.f, 60.f), between(-900.f, 900.f)};
  if (kind == 2) centre = {made.camera[0] + (size * between(-0.4f, 0.4f)), made.camera[1], made.camera[2] + (size * between(-0.4f, 0.4f))};
  const uint32_t corners = 36 + (roll(60) * 3);
  for (uint32_t corner = 0; corner < corners; ++corner) {
    // Its first eight span it whole.
    const auto side = [&](uint32_t bit) { return (corner < 8) ? (((corner >> bit) & 1u) != 0 ? 0.5f : -0.5f) : between(-0.5f, 0.5f); };
    made.corners.emplace_back(centre[0] + (size * side(0)), centre[1] + (size * side(1)), centre[2] + (size * side(2)), 0.f);
  }
  if (roll(3) == 0) made.corners[8 + roll(corners - 8)].x = (roll(2) == 0) ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
  return made;
}

bool AddOnSays(const Sky& of) {
  constexpr uint32_t WIDTH = 64;
  skies::captured.texels = of.corners;
  skies::vertices.width = WIDTH;
  skies::vertices.texels.assign(((of.corners.size() / WIDTH) + 1) * WIDTH, hlsl::float4(1.f));
  skies::rt_skies = hlsl::uint4(0u, static_cast<uint32_t>(of.corners.size()), 0u, WIDTH);
  skies::camera = hlsl::float4(of.camera[0], of.camera[1], of.camera[2], of.reach);
  hlsl::RunGroup(64, [](uint32_t thread) { skies::Main(thread); });
  return std::isnan(skies::vertices.texels[0].x);
}

#define OWN_SKIES(NAME)                                                                                                                   \
  bool Says_##NAME(const Sky& of) {                                                                                                       \
    constexpr uint32_t FIRST = 5;                                                                                                         \
    hlsl::RWByteAddressBuffer piece;                                                                                                      \
    piece.words->assign((FIRST + of.corners.size() + 1) * 4, 0x3F800000u);                                                                \
    for (size_t corner = 0; corner < of.corners.size(); ++corner) {                                                                       \
      for (size_t part = 0; part < 4; ++part) (*piece.words)[((FIRST + corner) * 4) + part] = std::bit_cast<uint32_t>(of.corners[corner][part]); \
    }                                                                                                                                     \
    const std::array<float, 3> camera = twattila::dlaa_helper::CameraAt(of.view_projection.data());                                       \
    NAME::vertices_written = piece;                                                                                                       \
    NAME::first_vertex = FIRST;                                                                                                           \
    NAME::vertex_count = static_cast<uint32_t>(of.corners.size());                                                                        \
    NAME::camera = hlsl::float3(camera[0], camera[1], camera[2]);                                                                         \
    NAME::reach = twattila::dlaa_helper::ReachFrom(of.view_projection.data(), camera);                                                    \
    hlsl::RunGroup(64, [](uint32_t thread) { NAME::Main(thread); });                                                                      \
    const auto empty = [&](size_t corner) { return std::isnan(std::bit_cast<float>((*piece.words)[(FIRST + corner) * 4])); };             \
    uint32_t emptied = 0;                                                                                                                 \
    for (size_t corner = 0; corner < of.corners.size(); ++corner) emptied += empty(corner) ? 1 : 0;                                       \
    /* All of them or none, and nobody else's corner. */                                                                                  \
    neighbours_kept = neighbours_kept && (*piece.words)[(FIRST * 4) - 1] == 0x3F800000u && (*piece.words)[(FIRST + of.corners.size()) * 4] == 0x3F800000u; \
    return emptied == of.corners.size();                                                                                                  \
  }
bool neighbours_kept = true;
OWN_SKIES(own_skies)
OWN_SKIES(own_skies_not_centred)
#undef OWN_SKIES

void TestSkies() {
  std::mt19937 random(1225);
  uint32_t found = 0;
  uint32_t others = 0;
  uint32_t planted = 0;
  float farthest = 0.f;  // the two reaches apart, of the larger one
  for (uint32_t round = 0; round < 600; ++round) {
    const Sky sky = RollSky(&random);
    const bool wanted = AddOnSays(sky);
    found += wanted ? 1 : 0;
    others += (Says_own_skies(sky) != wanted) ? 1 : 0;
    planted += (Says_own_skies_not_centred(sky) != wanted) ? 1 : 0;
    const float reach = twattila::dlaa_helper::ReachFrom(sky.view_projection.data(), twattila::dlaa_helper::CameraAt(sky.view_projection.data()));
    if (sky.reach < 1.0e5f) farthest = std::max(farthest, std::abs(reach - sky.reach) / sky.reach);
  }
  Check(found > 100 && found < 500 && others == 0, std::format("600 captures, {} of them skies: the helper's shader says of {} something else than the add-on's", found, others));
  Check(neighbours_kept, "no corner before or behind a capture is touched");
  Check(farthest < 0.01f, std::format("the view's reach, from the view-projection against its inverse: at most {:.5f} of it apart", farthest));
  Check(planted != 0, std::format("planted, a dome around the camera counts by its size alone: {} captures differ", planted));
}

// A draw's corners begin at `first` of the own piece (its surface keeps that number alone, its records' places have the half on top) or of an
// add-on's (both have the piece); a record of it is one cluster, which begins further on.
uint32_t WrongCorners(uint32_t (*corner)(const PlacePool&, uint32_t, uint32_t, uint32_t), uint32_t half) {
  using namespace twattila::dlaa_helper;
  std::mt19937 random(8);
  const auto roll = [&](uint32_t sides) { return std::uniform_int_distribution<uint32_t>(0, sides - 1)(random); };
  uint32_t wrong = 0;
  for (uint32_t draw = 0; draw < 1000; ++draw) {
    const bool own = roll(2) == 0;
    const uint32_t first = roll(1u << 25);
    const uint32_t cluster = 3 * roll(1000);
    const uint32_t triangle = roll(128);
    const uint32_t piece = (own ? half : CORNER_STREAMED_PIECE + roll(CORNER_LAYERS_PIECE - CORNER_STREAMED_PIECE)) << CORNER_PIECE_SHIFT;
    wrong += (corner({.place = piece + first + cluster}, roll(1000), own ? first : piece + first, triangle) != cluster + (3 * triangle)) ? 1 : 0;
  }
  return wrong;
}

void TestHitCorners() {
  for (const auto& [name, corner] : {std::pair{"ReadHitEntry", &Corner_hit_entry}, std::pair{"rt_hit_read", &Corner_hit_read}}) {
    const uint32_t first = WrongCorners(corner, 0);
    const uint32_t second = WrongCorners(corner, 1);
    Check(first == 0 && second == 0, std::format("{}: 1,000 hits' corners with the own piece in its first half {} wrong, in its second {}", name, first, second));
  }
  const uint32_t planted = WrongCorners(&Corner_hit_entry_turn_left, 1);
  Check(planted != 0, std::format("planted, the place's piece left on: {} of 1,000 wrong", planted));
}

}  // namespace

int main() {
  const std::string wrong = FirstWrong(Run_sway, 600);
  Check(wrong.empty(), "rt_sway, 600 rounds: every kept cluster once, in its run, in order" + (wrong.empty() ? std::string() : " (" + wrong + ")"));
  const std::string exceptions = FirstWrong(Run_sway_exceptions, 600);
  Check(!exceptions.empty(), "planted, a run's first cluster stays against its mark: " + (exceptions.empty() ? std::string("NOT FOUND") : exceptions));
  const std::string run_places = FirstWrong(Run_sway_run_places, 600);
  Check(!run_places.empty(), "planted, a run's start written by its first cluster alone: " + (run_places.empty() ? std::string("NOT FOUND") : run_places));
  TestSkies();
  TestHitCorners();
  std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
