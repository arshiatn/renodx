/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module's kernels on a small picture: a ground, a wall and a box under open sky with three lamps, its
// G-buffer from camera rays (picture.hlsl), then the module's own passes as the host will bind them. Behind the camera a wall
// 200 m away, a plate 5 cm before its left half. Its second scene (CreateFarCorners): two planes 3 m apart, their corners 3 km
// away, level or tilted (level, a point's height takes no rounding from its triangle's size). The box is an instance of its
// own, so that it can move between two frames; or there are more of it, each with a whole pose (PlaceBodies). HangSheet: a sheet of cloth (or sail) or of leaves, 1.2 m high along the
// view between the two halves of the ground, through which a share of the paths passes; or leaves with holes, squares of
// 0.3 m, solid or clear, which the kernels find by their alpha test or, in their _omm form, as known micromap states; or the same
// squares with slanted holes, still or as clusters that move. HalfThin: a card, cloth on its left half and solid on its right.
// CreateUnderSky: the scenes whose light from the sky alone has a known answer (sky.hpp).

#pragma once

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <Rtxdi/ReGIR/ReGIRParameters.h>
#include <Rtxdi/RtxdiUtils.h>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/rt_corner_places.h"
#include "../../src/games/twattila/dlaa_helper/rt_lobe_weight.h"
#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "../../src/games/twattila/hit_textures.h"
#include "../tw_haze_curve.hpp"
#include "../tw_smoke_scene.hpp"
#include "./gpu.hpp"

namespace tw_rt_pt {

// PICTURE_ODD (a program of its own): no whole blocks of 8 or 16 either way, as DLSS's Balanced 2227 x 1253. PICTURE_LARGE (another):
// 25 times the paths a frame for about the same waits, for the light of the shine's faint tiles.
#if defined(PICTURE_ODD)
inline constexpr bool ODD_PICTURE = true;
inline constexpr bool LARGE_PICTURE = false;
inline constexpr uint32_t PICTURE_WIDTH = 251;
inline constexpr uint32_t PICTURE_HEIGHT = 141;
#elif defined(PICTURE_LARGE)
inline constexpr bool ODD_PICTURE = false;
inline constexpr bool LARGE_PICTURE = true;
inline constexpr uint32_t PICTURE_WIDTH = 1280;
inline constexpr uint32_t PICTURE_HEIGHT = 720;
#else
inline constexpr bool ODD_PICTURE = false;
inline constexpr bool LARGE_PICTURE = false;
inline constexpr uint32_t PICTURE_WIDTH = 256;
inline constexpr uint32_t PICTURE_HEIGHT = 144;
#endif
inline constexpr uint32_t PICTURE_PIXELS = PICTURE_WIDTH * PICTURE_HEIGHT;

// Whether a rule had enough to judge: `least` was written for 256 x 144 and holds there; at another size there must be some,
// printed beside that number.
inline bool EnoughOf(size_t count, size_t least) {
  if constexpr (ODD_PICTURE) {
    std::printf("     %zu judged by the next line (at 256 x 144 at least %zu)\n", count, least);
    return count > 0;
  } else {
    return count >= least;
  }
}

using Row4 = std::array<float, 4>;

// A mean base colour which the guide (R11G11B10_FLOAT, the add-on's and RTXPT's: 6, 6 and 5 bits behind the first) holds as it is, so that the
// picture's edge (PICTURE_EVEN_HITS) and the kept mean are one colour.
// src: spec:rtxpt@303b408:Rtxpt/SampleCommon/RenderTargets.cpp:185.
inline constexpr Row4 EVEN_MEAN = {102.f / 256.f, 92.f / 256.f, 76.f / 256.f, 1.f};
// The colour of a mirror's record (rt_pt_psr.hlsli pt_psr_albedo).
inline std::array<double, 3> ColourOf(uint32_t packed) { return {(packed & 2047u) / 2047., ((packed >> 11) & 2047u) / 2047., (packed >> 22) / 1023.}; }
// Whether it is one of the room's (CreateRoom, `hit_colour` EVEN_MEAN), within a step of 10 bits: that mean, or the walls' 128 / 255, which
// the guide holds as 0.5.
inline bool IsRoomColour(uint32_t packed) {
  const std::array<double, 3> colour = ColourOf(packed);
  return std::ranges::any_of(std::array<std::array<double, 3>, 2>{{{0.5, 0.5, 0.5}, {EVEN_MEAN[0], EVEN_MEAN[1], EVEN_MEAN[2]}}}, [&](const std::array<double, 3>& one) {
    return std::abs(one[0] - colour[0]) <= 1e-3 && std::abs(one[1] - colour[1]) <= 1e-3 && std::abs(one[2] - colour[2]) <= 1e-3;
  });
}

// b3 (rt_camera.hlsli Paths) and b4's part before ReGIR's (rt_scene.hlsli Lights).
struct PathConstants {
  std::array<Row4, 4> view_projection = {};
  std::array<Row4, 4> previous_view_projection = {};
  uint32_t bounce_width = PICTURE_WIDTH;
  uint32_t bounce_height = PICTURE_HEIGHT;
  uint32_t bounce_scale = 1;
  uint32_t path_flags = 0;
  uint32_t path_bounces = 1;
  uint32_t path_samples = 1;
  float bounce_range = 50.f;
  float reflection_range = 0.f;
  float sky_range = 6.f;
  uint32_t previous_square_root = 0;
  uint32_t previous_positions_slice = 0;
  uint32_t lights_in_bounce = 0;
  uint32_t reuse_tests = 0;
  std::array<uint32_t, 16> others = {};
  uint32_t probe_mode = 0;  // word 61
  uint32_t bounce_field = 0;
  uint32_t smoke_store = 0;
};
// HangSheet's sheets. rt_scene.hlsli RECORD_MASKED (leaves without holes: their triangles are opaque) and RECORD_THIN.
inline constexpr uint32_t LEAVES = 1;
inline constexpr uint32_t CLOTH = 2;
inline constexpr uint32_t WATER = 1024;  // rt_scene.hlsli RECORD_WATER
inline constexpr uint32_t HOLED_LEAVES = 4;
// The same squares, every corner with a UV of its own (slanted holes; for the alpha test alone): a still mesh, its corners and UVs in the
// pools, and four clusters that move, both read from the scene's vertices.
inline constexpr uint32_t SLANTED_LEAVES = 8;
inline constexpr uint32_t MOVING_LEAVES = 16;
// A card of 10 x 6 m in place of a scene under the sky, or in the middle of the room: standing at z 4 or level at y 3. Its half at x under 0 is
// cloth (CLOTH), the other one solid.
enum class HalfThin : uint8_t { NONE,
                                STANDING,
                                LEVEL };
// How the kernels see the holes. MICROMAPS_SOLID: every state solid, a control.
enum class LeafForm : uint8_t { ALPHA_TESTED,
                                MICROMAPS,
                                MICROMAPS_SOLID };

// CreateUnderSky's scenes. WALL: a wall 4 m high along z at x 0 on the ground. BANK: FIELD's squares and such a wall of the like, 120 m long. HOUSE: the corner of two walls 12 m high at
// x 0 (z above 0) and z 0 (x under 0), on the ground. RIDGE: two roof planes that meet at 45 degrees along z, no ground. GRASS: a mat of it
// 0.1 m above the ground (x -4 to 0, z 0 to 7), met only by the rays that ask for grass.
// With `grass` in WALL or HOUSE a level plate of GRASS_SIDE from GRASS_CORNER on, which only the rays that ask for grass meet.
// OPEN's ground is two triangles of 6 km. The card finds a hit's distance from a triangle's corners, so its error there is that of kilometres,
// larger than the step a ray takes off its drawn triangle (rt_scene.hlsli OffsetRay: the place's distance / 65536). FIELD: the same ground, its
// triangles 4 m long up to 60 m around, for rays that leave from a drawn triangle.
enum class SkyScene : uint8_t { OPEN,
                                GRASS,
                                FIELD,
                                WALL,
                                BANK,
                                HOUSE,
                                RIDGE };

inline constexpr std::array<float, 3> GRASS_CORNER = {-6.f, 0.2f, 6.f};
inline constexpr float GRASS_SIDE = 4.f;

struct LightConstants {
  std::array<Row4, 128> lights = {};
  uint32_t light_count = 0;
  uint32_t listed_lights = 0;
  uint32_t listed_first = 0;
  uint32_t listed_lights_last = 0;
  std::array<Row4, 128> light_colours = {};
  std::array<uint8_t, 128> light_previous = {};
  std::array<uint8_t, 128> light_kinds = {};
  // The torch cells' first words, zeros behind them: an onion without layers, which every surface lies outside of. RTXDI's pick for a
  // surface there is one of the whole list, each as likely.
  ReGIR_CommonParameters regir = {.cellSize = 1.f};
};

// A torch of the whole list (rt_scene.hlsli ListedLight) and the room of a trace's half of it.
struct ListedTorch {
  Row4 place = {};
  std::array<float, 3> colour = {};
  uint32_t kind = 0;
};
inline constexpr uint32_t LISTED_ROOM = 32768;

// A stored path (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Reservoir.hlsli:253-281 RTXDI_PackPTReservoir's words).
struct Stored {
  std::array<uint32_t, 16> words = {};

  float Weight() const { return std::bit_cast<float>(words[3]); }
  float M() const { return DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(words[5] >> 16)); }
  uint32_t Age() const { return words[11] & 31u; }
  bool Flag() const { return (words[11] & 0x80u) != 0; }
  uint32_t ReconnectionLength() const { return (words[11] >> 8) & 255u; }
  uint32_t PathLength() const { return (words[11] >> 16) & 255u; }
  uint32_t Seed() const { return words[15]; }
  Row4 Target() const { return {std::bit_cast<float>(words[12]), std::bit_cast<float>(words[13]), std::bit_cast<float>(words[14]), 0.f}; }
  // spec:rtxdi-lib@b67f61c:Include/Rtxdi/Utils/Color.hlsli:17-20.
  float Luminance() const { return ((Target()[0] * 0.2126f) + (Target()[1] * 0.7152f) + (Target()[2] * 0.0722f)) * Weight(); }
  // Its last vertex is a sampled light the reconnection joins (:195-198).
  bool AtLight() const { return ReconnectionLength() == PathLength() && std::isinf(std::bit_cast<float>(words[8])); }
};

template <typename T>
std::vector<uint8_t> BytesOf(const T& data) {
  const auto* first = reinterpret_cast<const uint8_t*>(&data);
  return {first, first + sizeof(data)};
}

// A frame's camera: PathConstants' registers without jitter (clip = (dot(position, [0]), ...)) and its eye.
struct PictureCamera {
  std::array<Row4, 4> registers = {};
  Row4 eye = {};
};
inline PictureCamera PictureCameraAt(const std::array<double, 3>& eye, double yaw, double pitch) {
  const double scale_y = 1. / std::tan(3.14159265358979 / 6.);
  const double scale_x = scale_y * PICTURE_HEIGHT / PICTURE_WIDTH;
  const std::array<std::array<double, 3>, 4> rows = {{{std::cos(yaw) * scale_x, 0., -std::sin(yaw) * scale_x},
                                                      {-std::sin(yaw) * std::sin(pitch) * scale_y, std::cos(pitch) * scale_y, -std::cos(yaw) * std::sin(pitch) * scale_y},
                                                      {0., 0., 0.},
                                                      {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)}}};
  PictureCamera camera = {.eye = {static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2]), 0.f}};
  for (size_t row = 0; row < 4; ++row) {
    double offset = 0.;
    for (size_t axis = 0; axis < 3; ++axis) {
      camera.registers[row][axis] = static_cast<float>(rows[row][axis]);
      offset -= rows[row][axis] * camera.eye[axis];
    }
    camera.registers[row][3] = static_cast<float>(offset);
  }
  camera.registers[2][3] = 1.f;
  return camera;
}

// The box's mesh (3 x 2.5 x 3 m, its low corner at BOX_CORNER) with the rows of its instance. `name`: which body it is, whatever its
// place in the frame's order.
struct BodyPose {
  uint32_t name = 0;
  std::array<Row4, 3> rows = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}}};
  std::optional<uint32_t> share = std::nullopt;  // what is left of it while it fades, of 255 (rt_fade_word.hlsli); else it does not

  bool operator==(const BodyPose&) const = default;
};
// What Picture::WriteCluster stands there. CUT: a soldier's, his upper part cut off at a height that each step changes (rt_scene.hlsli StandsAt).
// LEAVES: a masked plant, half of it holes, in stripes that each step moves. CARD: no cluster but a flat far soldier's box with one card
// (rt_cards.hlsl), of whose eight pictures some are clear, other ones after each step.
enum class ClusterLook : uint8_t { SOLID,
                                   CUT,
                                   LEAVES,
                                   CARD };
inline constexpr std::array<double, 3> BOX_CORNER = {2., 0., 2.};
inline constexpr std::array<double, 3> BOX_SIZE = {3., 2.5, 3.};
inline constexpr uint32_t BODY_INSTANCE = 1;  // the first body's place in the TLAS; the ground and the walls are 0

// The picture's scene and its buffers under the shaders' names.
class Picture {
  using Vector = std::array<float, 3>;

 public:
  static constexpr float SHEET_HEIGHT = 1.2f;  // at x 0, z -4 to 8

  // The player's frame: Path-Traced Ambient with the game's sun light, whose rule in the helper's older light bounce leaves
  // the lamps out of the paths unless Torch Light in Path-Traced GI (the row, off by default) is on.
  bool game_sun_given = false;
  bool game_ambient_kept = false;  // another ambient occlusion method than the path-traced one: the screen's light is the game's own (none here)
  bool torch_light_in_paths = false;
  bool torch_cells = false;  // the paths pick their lamps as with Torch Light's cells (rt_path.hlsli PickTorchLight), not by their own picks
  uint32_t proof_gain = 0;   // what PT_POINT_PROOF multiplies the light of a wrong point by
  // This frame's lamps in the order opposite to the last frame's, and b4's map from one list to the other.
  bool lamps_turned = false;
  bool lamps_mapped = true;
  // What each lamp's light is multiplied by, and a test's own buffers by their shader names (they go before the picture's).
  std::array<float, 3> lamp_power = {1.f, 1.f, 1.f};
  std::array<float, 3> lamp_shift = {};  // all three lamps this far from their places
  std::array<Row4, 3> lamp_colours = {{{9.f, 5.f, 2.f, 0.f}, {2.f, 5.f, 9.f, 0.f}, {6.f, 6.f, 6.f, 0.f}}};
  Row4 sun_light = {3.f, 2.8f, 2.4f, 1.f};  // before Create*
  bool thin = false;                        // the still surfaces are cloth (RECORD_THIN); before Create*
  std::map<std::string, Bound> added;
  // Last frame's list of the lamps where it is told (else this frame's lamps in their own order): their light, places and order.
  struct LampList {
    std::array<float, 3> power = {1.f, 1.f, 1.f};
    std::array<float, 3> shift = {};
    bool turned = false;
  };
  std::optional<LampList> lamps_before;
  // Every place the shaders read stands from the camera (PathConstants' eye.w 1), the scene from here on from `scene_eye`; last frame's
  // from its own camera. Not told: from the map's origin.
  std::optional<Row4> scene_eye;
  // How far this frame's (xy) and the last frame's picture (zw) is drawn beside its camera's rows, pixels, x right, y down.
  Row4 jitter_beside = {};
  bool lamps_lit = true;
  bool sun_up = true;
  bool leaf_card = false;  // a card of 10 x 5.8 m at z 4 (picture.hlsl PICTURE_LEAVES): in CreateRoom's room, alone under CreateUnderSky's
  HalfThin half_thin = HalfThin::NONE;  // for CreateRoom and CreateUnderSky
  bool ground_below = false;            // with half_thin under CreateUnderSky's: the open ground at y `ground_height`
  float ground_height = 0.f;
  std::vector<float> water_heights;     // under CreateUnderSky's: level sheets everywhere, lowest first, which rays for water alone meet (rt_scene.hlsli WATER_AT_HITS)
  std::optional<float> plate_height;    // and a level plate of 4 m there
  std::array<float, 3> sun_direction = {0.36f, 0.8f, 0.48f};
  // The game's ambient cube (+x, -x, +y, -y, +z, -z), grey, at scale 1, its normals taken as Attila's shaders take them; without
  // it the sky is the learned shade.
  std::optional<std::array<float, 6>> sky_cube;
  bool paths_sky = true;  // PATH_AMBIENT: the paths bring the first surface's sky; without it that is the game's own ambient, which no pass here shows
  std::array<Row4, 5> leg_fog = {};                    // the sun texture's from texel 9 on (rt_leg_fog.hlsli); texel 0's w 0: none known
  std::vector<std::string> more_defines;               // every kernel's, on top of its own
  Row4 hit_colour = {0.40f, 0.36f, 0.30f, 1.f};        // the base colour of the paths' hits off the screen; before Create*
  // The module's passes are built with these too (not the picture's own).
  std::vector<std::string> module_defines;
  std::vector<TextChange> changes;    // and with these planted faults
  // The passes that walk paths as compute shaders, the reuse passes' tests of a group inside: RTXDI's other form, which the helper does not run
  // (rt_pt_spatial.hlsl says why). `group_tests`, false a planted fault: the helper's form without its passes behind them.
  bool compute_form = false;
  bool group_tests = true;
  bool changed_units = false;         // the picture's own units too
  std::map<std::string, std::vector<uint8_t>> more_constants;  // a pass's own cbuffers by their names
  std::optional<tw_haze::Fog> haze;  // the game's battle fog on every part of the paths (its sky's share 0: a black cube is enough)
  float bare_sky = 0.f;               // of the fog's cube, which is the sky without its clouds; before Create*
  std::vector<uint8_t> hits_room;  // hits_room.hlsli's constants, for passes built with it
  uint32_t probe_mode = 0;  // rt_path.hlsli ProbeKind's, for passes built with PATH_PROBE
  uint32_t path_bounces = 1;  // PathConstants'
  uint32_t more_flags = 0;    // path_flags beside the picture's own
  float cone_voxels = 0.f;    // rt_camera.hlsli sharc_cone_voxels
  // Metres. The spatial pass gets the address of the still corners, moved up by this much, in the two numbers of last frame's camera that only
  // the mirrors' motion reads there: a driver that takes them for a hit's corners' place (AsLonePixels) then draws another picture and loses no card.
  std::optional<float> corners_beside;

  // Where the lamps are, and their reach.
  std::array<Row4, 3> LampPlaces() const {
    std::array<Row4, 3> places = {{{-6.f, 2.5f, 6.f, 14.f}, {3.f, 4.f, -2.f, 12.f}, {-20.f, 3.f, 20.f, 18.f}}};
    for (Row4& place : places) {
      for (size_t axis = 0; axis < 3; ++axis) place[axis] += lamp_shift[axis];
    }
    return places;
  }
  uint32_t smoke_store = 0;   // rt_camera.hlsli's: whether a pass meets PutSmoke's cards, and what lights them
  uint32_t more_lights_in_bounce = 0;  // PathConstants', beside the picture's own
  // The Light Bounce's own paths and ReSTIR GI's passes (sheet_hybrid.hpp) in ReSTIR PT's place: built without its defines, these flags beside the
  // rest. And the reaches of the paths (PathConstants').
  std::optional<uint32_t> hybrid_flags;
  float bounce_range = 50.f;
  float sky_range = 6.f;
  // For the helper's other kernels (faces.hpp): the family's defines in place of the module's, more of b3.
  std::vector<std::string> shared_defines = {"UNIFIED_PT", "PATH_REGIR"};  // every pass's
  uint32_t more_path_flags = 0;
  uint32_t path_samples = 1;
  std::optional<Fault> fault;  // in every kernel run from here on

  // The lamps as real torches, spheres of 1.5 m whose light comes from the point a path picked (rt_light_point.hlsli); or not.
  void LightWithRealTorches(bool real) {
    lamp_kind_ = real ? twattila::dlaa_bridge::RT_LIGHT_REAL : 0;
    lamp_radius_ = real ? 1.5f : 0.f;
  }
  // The lamps' radius alone, metres; and the sun as a disk of this angular radius (0: a direction).
  void SizeLamps(float radius) { lamp_radius_ = radius; }
  void LightWithSoftSun(float degrees) { sun_cone_ = std::tan(degrees * 3.14159265f / 180.f); }

  Picture(Gpu* gpu, std::string repository, std::string include)
      : gpu_(gpu), helper_(repository + "\\src\\games\\twattila\\dlaa_helper\\"), units_(repository + "\\test\\tw_rt_pt\\picture.hlsl"), include_(std::move(include)) {}

  // The passes from here on are another tree's.
  void TakePassesOf(const std::string& repository) { helper_ = repository + "\\src\\games\\twattila\\dlaa_helper\\"; }

  bool Create() {
    Quad({-60.f, 0.f, -60.f}, {0.f, 0.f, 120.f}, {120.f, 0.f, 0.f});
    Quad({-14.f, 0.f, 9.f}, {0.f, 6.f, 0.f}, {20.f, 0.f, 0.f});
    Quad({-4.f, 0.f, -209.f}, {0.f, 8.f, 0.f}, {8.f, 0.f, 0.f});
    Quad({-4.f, 0.f, -208.95f}, {0.f, 8.f, 0.f}, {4.f, 0.f, 0.f});
    box_triangle_ = ClusterTriangle();
    for (const float side : {0.f, 3.f}) Quad({2.f + side, 0.f, 2.f}, {0.f, 2.5f, 0.f}, {0.f, 0.f, 3.f});
    for (const float side : {0.f, 3.f}) Quad({2.f, 0.f, 2.f + side}, {0.f, 2.5f, 0.f}, {3.f, 0.f, 0.f});
    Quad({2.f, 2.5f, 2.f}, {0.f, 0.f, 3.f}, {3.f, 0.f, 0.f});
    sheet_triangle_ = ClusterTriangle();
    Quad({0.f, 0.f, -4.f}, {0.f, SHEET_HEIGHT, 0.f}, {0.f, 0.f, 12.f});
    holed_triangle_ = ClusterTriangle();
    constexpr float SQUARE = 0.3f;
    std::vector<uint32_t> slanted_uvs;
    // Neither the first vertex nor the first byte: a place read wrongly gives other corners.
    leaf_vertices_.assign(LEAF_FIRST_VERTEX, {});
    leaf_bytes_.assign(LEAF_FIRST_BYTE, 0);
    for (uint32_t row = 0; row < LEAF_ROWS; ++row) {
      for (uint32_t column = 0; column < LEAF_COLUMNS; ++column) {
        Quad({0.f, static_cast<float>(row) * SQUARE, -4.f + (static_cast<float>(column) * SQUARE)}, {0.f, SQUARE, 0.f}, {0.f, 0.f, SQUARE});
        const bool clear = ((column * column) + (3 * row * column) + (5 * row)) % 7 < 3;
        // One place of the alpha texture for the whole square, as two halves: its solid part's middle or its clear one's.
        uvs_.insert(uvs_.end(), 6, DirectX::PackedVector::XMConvertFloatToHalf(clear ? 0.75f : 0.25f) | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(0.5f)} << 16));
        micromap_states_.insert(micromap_states_.end(), 2, static_cast<int32_t>(clear ? D3D12_RAYTRACING_OPACITY_MICROMAP_SPECIAL_INDEX_FULLY_TRANSPARENT : D3D12_RAYTRACING_OPACITY_MICROMAP_SPECIAL_INDEX_FULLY_OPAQUE));
        // Quad's six vertices are the square's corners 0, 1, 2, 0, 2, 3: once with a UV each, once as four vertices and their bytes.
        constexpr std::array<uint8_t, 6> CORNERS = {0, 1, 2, 0, 2, 3};
        constexpr std::array<std::array<float, 2>, 4> UP_ALONG = {{{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}}};
        for (size_t vertex = 0; vertex < CORNERS.size(); ++vertex) {
          const auto& [up, along] = UP_ALONG[CORNERS[vertex]];
          const float u = (0.13f * static_cast<float>(column)) + (0.29f * static_cast<float>(row)) + (0.35f * up) + (0.9f * along);
          slanted_uvs.push_back(DirectX::PackedVector::XMConvertFloatToHalf(u) | (uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(0.5f)} << 16));
          leaf_bytes_.push_back(static_cast<uint8_t>((column * 4) + CORNERS[vertex]));
          if (vertex == 3 || vertex == 4) continue;
          const float* place = corners_.data() + corners_.size() - 18 + (vertex * 3);
          leaf_vertices_.push_back({std::bit_cast<uint32_t>(place[0]), std::bit_cast<uint32_t>(place[1]), std::bit_cast<uint32_t>(place[2]), slanted_uvs.back()});
        }
      }
    }
    // The moving ones stand for clusters: their structure has not the low bits TriangleCorners cuts, nor have the still ones, with the same hits.
    for (size_t number = size_t{holed_triangle_} * 9; number < corners_.size(); ++number) {
      corners_[number] = std::bit_cast<float>(std::bit_cast<uint32_t>(corners_[number]) & ~((1u << twattila::dlaa_helper::CLUSTER_POSITION_BITS) - 1u));
    }
    slanted_uv_ = static_cast<uint32_t>(uvs_.size());
    uvs_.insert(uvs_.end(), slanted_uvs.begin(), slanted_uvs.end());
    return Fill();
  }

  bool CreateFarCorners(bool tilted) {
    constexpr Vector FAR_ACROSS = {0.36f, 0.8f, 0.48f};
    const Vector across = tilted ? FAR_ACROSS : Vector{0.f, 1.f, 0.f};
    const float length = std::hypot(across[1], across[0]);
    const Vector along = {across[1] / length, -across[0] / length, 0.f};
    const Vector side = {along[1] * across[2] - along[2] * across[1], along[2] * across[0] - along[0] * across[2], along[0] * across[1] - along[1] * across[0]};
    const auto scaled = [](const Vector& a, float x, const Vector& b, float y, const Vector& c, float z) { return Vector{a[0] * x + b[0] * y + c[0] * z, a[1] * x + b[1] * y + c[1] * z, a[2] * x + b[2] * y + c[2] * z}; };
    for (const float height : {0.f, 3.f}) Quad(scaled(across, height, along, -3000.f, side, -3000.f), scaled(along, 6000.f, side, 0.f, across, 0.f), scaled(side, 6000.f, along, 0.f, across, 0.f));
    return Fill();
  }

  // A floor with a soft shadow edge along x, near z 2 to 3.5: its light comes from a panel in the sun (z 0, 1.5 to 3.5 m up,
  // long along x), and the box is a slab between them, 0.9 m up, whose edge lies at z 1.5. Or, `overhead`, the box is a board
  // 1.5 m wide at 4.5 m, whose shadow falls on the panel alone.
  bool CreateSoftEdge(bool overhead) {
    Quad({-60.f, 0.f, -60.f}, {0.f, 0.f, 120.f}, {120.f, 0.f, 0.f});
    Quad({-20.f, 1.5f, 0.f}, {0.f, 2.f, 0.f}, {40.f, 0.f, 0.f});
    box_triangle_ = ClusterTriangle();
    const float half = overhead ? 0.75f : 20.f;
    Quad({-half, overhead ? 4.5f : 0.9f, overhead ? 0.5f : 0.1f}, {0.f, 0.f, 1.4f}, {2.f * half, 0.f, 0.f});
    sheet_triangle_ = holed_triangle_ = ClusterTriangle();
    return Fill();
  }

  // A plate of 0.1 m at the map's origin, facing up, and beside it a wall that sees it (z 0.15, 0.3 m wide and high), clear of light from
  // within 9 degrees of straight up. `edge`: a half plane 5 m up, from x -20 to there.
  bool CreatePlate(std::optional<float> edge) {
    Quad({-0.05f, 0.f, -0.05f}, {0.f, 0.f, 0.1f}, {0.1f, 0.f, 0.f});
    Quad({-0.15f, 0.f, 0.15f}, {0.f, 0.3f, 0.f}, {0.3f, 0.f, 0.f});
    if (edge) {
      Quad({-20.f, 5.f, -20.f}, {0.f, 0.f, 40.f}, {20.f + *edge, 0.f, 0.f});
    }
    return Fill();
  }

  // HangSheet's sheet alone, one solid quad that both sides are met of.
  bool CreateLoneSheet() {
    Quad({0.f, 0.f, -4.f}, {0.f, SHEET_HEIGHT, 0.f}, {0.f, 0.f, 12.f});
    return Fill();
  }

  bool CreateUnderSky(SkyScene scene, bool grass = false) {
    if (leaf_card) {
      HangLeafCard();
      return Fill();
    }
    constexpr float FAR_AWAY = 3000.f;
    if (half_thin != HalfThin::NONE) {
      if (ground_below) {
        Quad({-FAR_AWAY, ground_height, -FAR_AWAY}, {0.f, 0.f, 2.f * FAR_AWAY}, {2.f * FAR_AWAY, 0.f, 0.f});
      }
      return HangHalves();
    }
    if (scene == SkyScene::RIDGE) {
      constexpr Vector DOWN = {0.92387953f * 60.f, -0.38268343f * 60.f, 0.f};
      for (const float side : {1.f, -1.f}) Quad({0.f, 0.f, -60.f}, {0.f, 0.f, 120.f}, {DOWN[0] * side, DOWN[1], 0.f});
      return Fill();
    }
    if (scene == SkyScene::FIELD || scene == SkyScene::BANK) {
      constexpr float AROUND = 60.f;
      constexpr float SIDE = 4.f;
      for (float z = -AROUND; z < AROUND; z += SIDE) {
        for (float x = -AROUND; x < AROUND; x += SIDE) Quad({x, 0.f, z}, {0.f, 0.f, SIDE}, {SIDE, 0.f, 0.f});
      }
      for (const float z : {-FAR_AWAY, AROUND}) Quad({-FAR_AWAY, 0.f, z}, {0.f, 0.f, FAR_AWAY - AROUND}, {2.f * FAR_AWAY, 0.f, 0.f});
      for (const float x : {-FAR_AWAY, AROUND}) Quad({x, 0.f, -AROUND}, {0.f, 0.f, 2.f * AROUND}, {FAR_AWAY - AROUND, 0.f, 0.f});
      if (scene == SkyScene::FIELD) return Fill();
      for (float z = -AROUND; z < AROUND; z += SIDE) Quad({0.f, 0.f, z}, {0.f, SIDE, 0.f}, {0.f, 0.f, SIDE});
    } else {
      Quad({-FAR_AWAY, 0.f, -FAR_AWAY}, {0.f, 0.f, 2.f * FAR_AWAY}, {2.f * FAR_AWAY, 0.f, 0.f});
    }
    if (scene == SkyScene::GRASS) {
      constexpr uint32_t GRASS_STILL_COPIES = 0x20;  // rt_scene.hlsli GRASS_STILL's
      box_triangle_ = ClusterTriangle();
      Quad({-4.f, 0.1f, 0.f}, {0.f, 0.f, 7.f}, {4.f, 0.f, 0.f});
      sheet_triangle_ = holed_triangle_ = ClusterTriangle();
      body_mask_ = GRASS_STILL_COPIES;
    } else if (scene == SkyScene::WALL) {
      Quad({0.f, 0.f, -FAR_AWAY}, {0.f, 4.f, 0.f}, {0.f, 0.f, 2.f * FAR_AWAY});
    } else if (scene == SkyScene::HOUSE) {
      Quad({0.f, 0.f, 0.f}, {0.f, 12.f, 0.f}, {0.f, 0.f, 60.f});
      Quad({0.f, 0.f, 0.f}, {0.f, 12.f, 0.f}, {-60.f, 0.f, 0.f});
    }
    if (plate_height) {
      Quad({-2.f, *plate_height, -2.f}, {0.f, 0.f, 4.f}, {4.f, 0.f, 0.f});
    }
    if (!water_heights.empty()) {
      box_triangle_ = ClusterTriangle();
      for (const float height : water_heights) Quad({-FAR_AWAY, height, -FAR_AWAY}, {0.f, 0.f, 2.f * FAR_AWAY}, {2.f * FAR_AWAY, 0.f, 0.f});
      sheet_triangle_ = holed_triangle_ = ClusterTriangle();
      body_mask_ = 0x02;
    }
    if (grass) {
      box_triangle_ = ClusterTriangle();
      Quad(GRASS_CORNER, {0.f, 0.f, GRASS_SIDE}, {GRASS_SIDE, 0.f, 0.f});
      sheet_triangle_ = holed_triangle_ = ClusterTriangle();
      body_mask_ = 0x20;  // the still blades' (rt_scene.hlsli GRASS_STILL's own bit)
    }
    return Fill();
  }

  // Open ground and a wall across it 10 m ahead, so high and wide that every mirror's ray from the ground before it meets it.
  bool CreateWallAhead() {
    Quad({-3000.f, 0.f, -3000.f}, {0.f, 0.f, 6000.f}, {6000.f, 0.f, 0.f});
    Quad({-60.f, 0.f, 10.f}, {0.f, 40.f, 0.f}, {120.f, 0.f, 0.f});
    return Fill();
  }

  // A closed room of 16 x 6 x 14 m.
  bool CreateRoom() {
    if (leaf_card) {
      HangLeafCard();
    }
    for (const float height : {0.f, 6.f}) Quad({-8.f, height, -4.f}, {0.f, 0.f, 14.f}, {16.f, 0.f, 0.f});
    for (const float side : {-8.f, 8.f}) Quad({side, 0.f, -4.f}, {0.f, 6.f, 0.f}, {0.f, 0.f, 14.f});
    for (const float end : {-4.f, 10.f}) Quad({-8.f, 0.f, end}, {0.f, 6.f, 0.f}, {16.f, 0.f, 0.f});
    return (half_thin != HalfThin::NONE) ? HangHalves() : Fill();
  }

  // A pass of the module (`file`, "" the picture's own units) with `constants` in b6, seen by `now` after `before`: as the helper runs it, the
  // passes that walk paths by ray generation shaders and rt_pt_group_tests.hlsl behind the reuse passes where rt_pt_host.hpp PtPassesOf has it.
  bool Run(const std::string& file, std::vector<std::string> defines, const twattila::dlaa_helper::PtConstants& constants, const PictureCamera& now, const PictureCamera& before) {
    const bool temporal_pass = file == "rt_pt_temporal.hlsl" || file.ends_with("last_scene.hlsl");  // the test's file around it
    const std::string spatial_pass = "rt_pt_spatial.hlsl";
    const std::string group_pass = "rt_pt_group_tests.hlsl";
    // build.ps1 makes the group's tests once for all the forms of the passes before them: they get no define of a scene, a fault or a form, but those
    // that say how the tests' own sums are done.
    const bool group_test = file == group_pass;
    if (!group_test) {
      defines.insert(defines.end(), more_defines.begin(), more_defines.end());
    }
    if (file.empty()) {
      defines.insert(defines.end(), {"UNIFIED_PT", "PATH_REGIR"});  // the picture's own units read the module's functions
    } else if (!hybrid_flags) {
      defines.insert(defines.end(), shared_defines.begin(), shared_defines.end());
      if (file.starts_with("rt_reference")) std::erase(defines, "UNIFIED_PT");  // as the recorder builds the exact picture (build.ps1)
    }
    if (!file.empty() && !group_test) {
      defines.insert(defines.end(), module_defines.begin(), module_defines.end());
    }
    const bool ray_generation = !compute_form && (file == "rt_pt_initial.hlsl" || temporal_pass || file == spatial_pass || file == "rt_pt_water.hlsl");
    std::vector<std::string> group_defines;
    if (ray_generation) {
      std::ranges::copy_if(defines, std::back_inserter(group_defines), [](const std::string& define) { return define == STRICT_DEFINE || define == "CONTROL_BOIL_NARROW"; });
      defines.emplace_back(RAY_GENERATION_DEFINE);
    }
    const bool micromaps = form_ != LeafForm::ALPHA_TESTED;
    if (micromaps && !group_test) {
      defines.emplace_back(MICROMAPS_DEFINE);
    }
    std::string name = file;
    for (const std::string& define : defines) name += " " + define;
    std::vector<TextChange> planted;
    if (!file.empty() || changed_units) planted = changes;
    if (fault) planted.push_back(*fault);
    for (const TextChange& change : planted) name += " " + change.from + change.to;
    auto kernel = kernels_.find(name);
    if (kernel == kernels_.end()) {
      Kernel compiled;
      if (!gpu_->Compile(file.empty() ? units_ : helper_ + file, include_, defines, &compiled, planted)) return false;
      kernel = kernels_.emplace(name, std::move(compiled)).first;
    }
    std::array<Row4, 16> sun = {};
    sun[0] = {sun_direction[0], sun_direction[1], sun_direction[2], sun_up ? 1.f : 0.f};
    sun[1] = scene_eye ? Row4{} : now.eye;
    if (game_sun_given) sun[2] = {3.f, 2.8f, 2.4f, 1.f};
    if (sky_cube) {
      for (size_t side = 0; side < 6; ++side) sun[3 + side] = {(*sky_cube)[side], (*sky_cube)[side], (*sky_cube)[side], 1.f};  // w: known (3), the scale (4), Attila's normal (6)
    }
    std::ranges::copy(leg_fog, sun.begin() + 9);
    if (haze) {
      std::ranges::copy(*haze, sun.begin() + tw_haze::FOG_TEXEL);
    }
    gpu_->Fill(sun_.Get(), 0, sun.data(), 16);
    constexpr uint32_t PATH_TRACING = 1;
    constexpr uint32_t PATH_GUIDES = 64;
    constexpr uint32_t PATH_LIGHT = 256;
    constexpr uint32_t PATH_LOCAL_LIGHTS = 8192;
    constexpr uint32_t PATH_REFLECT_FOG = 16384;
    constexpr uint32_t PATH_AMBIENT = 262144;
    constexpr uint32_t PATH_KEEP_LIGHT = 524288;
    constexpr uint32_t PATH_SUN_LIGHT = 2097152;
    constexpr uint32_t LIGHTS_IN_PATHS = 128;
    constexpr uint32_t LIGHTS_REGIR = 512;
    PathConstants paths = {.view_projection = now.registers,
                                 .previous_view_projection = before.registers,
                                 .path_flags = PATH_TRACING | PATH_GUIDES | PATH_LOCAL_LIGHTS | (paths_sky ? PATH_AMBIENT : 0u) | (game_ambient_kept ? 0u : PATH_KEEP_LIGHT) | PATH_SUN_LIGHT | (game_sun_given ? PATH_LIGHT : 0u) | ((haze || leg_fog[0][3] != 0.f) ? PATH_REFLECT_FOG : 0u) | hybrid_flags.value_or(0u) | more_flags | more_path_flags,
                                 .path_bounces = path_bounces,
                                 .bounce_range = bounce_range,
                                 .sky_range = sky_range,
                                 .path_samples = path_samples,
                                 .lights_in_bounce = ((torch_light_in_paths || torch_cells) ? LIGHTS_IN_PATHS : 0u) | (torch_cells ? LIGHTS_REGIR : 0u) | more_lights_in_bounce,
                                 .probe_mode = probe_mode,
                                 .smoke_store = smoke_store};
    paths.others[6] = std::bit_cast<uint32_t>(cone_voxels);
    std::vector<uint8_t> path_bytes(1024);
    std::array<float, 3> stands = {};
    std::array<float, 3> stood = {};
    if (scene_eye) {
      Row4 step = {0.f, 0.f, 0.f, 1.f};
      for (size_t axis = 0; axis < 3; ++axis) {
        stands[axis] = now.eye[axis];
        stood[axis] = before.eye[axis];
        step[axis] = stood[axis] - stands[axis];
      }
      for (std::array<Row4, 4>* rows : {&paths.view_projection, &paths.previous_view_projection}) {
        for (Row4& row : *rows) row[3] = static_cast<float>((double{row[0]} * stands[0]) + (double{row[1]} * stands[1]) + (double{row[2]} * stands[2]) + row[3]);
      }
      const std::array<Row4, 3> places = {{{stands[0], stands[1], stands[2], 1.f}, step, step}};  // rt_camera.hlsli eye, history_step, trace_step
      std::memcpy(path_bytes.data() + 256, places.data(), sizeof(places));
    }
    const std::array<Row4, 3> jitters = {{{jitter_beside[0], jitter_beside[1], 0.f, 0.f}, {jitter_beside[2], jitter_beside[3], 0.f, 0.f}, jitter_beside}};
    std::memcpy(path_bytes.data() + 304, jitters.data(), sizeof(jitters));  // rt_camera.hlsli jitter, last_jitter, jitter_words
    std::memcpy(path_bytes.data(), &paths, sizeof(paths));
    if (corners_beside && file == "rt_pt_spatial.hlsl") {
      if (beside_ == nullptr) {
        std::vector<float> corners = corners_;
        for (size_t height = 1; height < corners.size(); height += 3) corners[height] += *corners_beside;
        beside_ = gpu_->Upload(corners.data(), corners.size() * sizeof(float));
      }
      const D3D12_GPU_VIRTUAL_ADDRESS place = beside_->GetGPUVirtualAddress();
      std::memcpy(path_bytes.data() + offsetof(PathConstants, previous_view_projection), &place, sizeof(place));
    }
    LightConstants lights;
    lights.light_count = lamps_lit ? 3 : 0;
    std::ranges::copy(LampPlaces(), lights.lights.begin());
    std::ranges::copy(lamp_colours, lights.light_colours.begin());
    for (size_t lamp = 0; lamp < lamp_power.size(); ++lamp) {
      for (float& channel : lights.light_colours[lamp]) channel *= lamp_power[lamp];
    }
    lights.light_kinds.fill(lamp_kind_);
    lights.light_previous.fill(255);
    lights.light_previous[0] = 0;
    lights.light_previous[1] = 1;
    lights.light_previous[2] = 2;
    // The whole list: the last frame's lamps in the second half, this frame's in the first, and their numbers there and back.
    lights.listed_lights = lights.listed_lights_last = lights.light_count;
    const auto list_lamps = [&](uint32_t half) {
      for (uint32_t lamp = 0; lamp < lights.light_count; ++lamp) {
        const Row4& colour = lights.light_colours[lamp];
        listed_written_[half + lamp] = {.place = lights.lights[lamp], .colour = {colour[0], colour[1], colour[2]}, .kind = lamp_kind_};
      }
    };
    list_lamps(LISTED_ROOM);
    if (lamps_before) {
      for (uint32_t lamp = 0; lamp < lights.light_count; ++lamp) {
        ListedTorch& torch = listed_written_[LISTED_ROOM + (lamps_before->turned ? 2 - lamp : lamp)];
        torch = {.place = lights.lights[lamp], .colour = {lights.light_colours[lamp][0], lights.light_colours[lamp][1], lights.light_colours[lamp][2]}, .kind = lamp_kind_};
        for (size_t axis = 0; axis < 3; ++axis) {
          torch.place[axis] += lamps_before->shift[axis] - lamp_shift[axis] - stood[axis];
          torch.colour[axis] *= (lamp_power[lamp] > 0.f) ? lamps_before->power[lamp] / lamp_power[lamp] : 1.f;
        }
        lights.light_previous[lamps_turned ? 2 - lamp : lamp] = static_cast<uint8_t>(lamps_before->turned ? 2 - lamp : lamp);
        for (size_t axis = 0; axis < 3; ++axis) lights.lights[lamp][axis] -= stands[axis];
      }
    }
    if (lamps_turned) {
      std::swap(lights.lights[0], lights.lights[2]);
      std::swap(lights.light_colours[0], lights.light_colours[2]);
      if (lamps_mapped && !lamps_before) {
        std::swap(lights.light_previous[0], lights.light_previous[2]);
      }
    }
    list_lamps(0);
    for (uint32_t lamp = 0; lamp < lights.light_count; ++lamp) {
      maps_written_[lamp] = lights.light_previous[lamp];
      maps_written_[LISTED_ROOM + lights.light_previous[lamp]] = lamp;
    }
    constexpr uint32_t LEAF_MICROMAPS = 128;  // rt_scene.hlsli
    constexpr uint32_t CARDS_MET = 1024;      // the same
    const std::array<uint32_t, 12> settings = {constants.runtime.frameIndex, (micromaps ? LEAF_MICROMAPS : 0u) | (cluster_look_ == ClusterLook::CARD ? CARDS_MET : 0u), 0, 0, PICTURE_WIDTH, PICTURE_HEIGHT, std::bit_cast<uint32_t>(sun_cone_), 0, std::bit_cast<uint32_t>(lamp_radius_), 0, 0, proof_gain};
    const auto texture = [](const ComPtr<ID3D12Resource>& resource) { return Bound{.resource = resource.Get(), .format = resource->GetDesc().Format}; };
    std::map<std::string, Bound> bound = {
        {"scene", {.resource = top_.Get()}},
        {"positions", texture(positions_)},
        {"picture_positions", texture(positions_)},
        {"previous_positions", texture(previous_positions_)},
        {"sun", texture(sun_)},
        {"fog_sky", texture(fog_sky_)},
        {"records", {.resource = records_.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = RECORDS}},
        {"uv_pool", {.resource = uv_pool_.Get(), .elements = static_cast<UINT>(uvs_.size())}},
        {"hit_texture_table", {.resource = mask_table_.Get(), .elements = 2, .stride = sizeof(HitTextureEntry)}},
        {"hit_texture_views", texture(alpha_)},
        {"position_pool", (moving_leaves_ != nullptr || cluster_ != nullptr) ? Bound{.resource = position_pool_.Get(), .elements = static_cast<UINT>(POSITION_POOL_BYTES / 4)}
                                                      : Bound{.resource = pool_.Get(), .elements = static_cast<UINT>(corners_.size())}},
        {"scene_pieces[0]", {.resource = scene_vertices_.Get(), .elements = static_cast<UINT>(std::max<size_t>(leaf_vertices_.size(), 1) * 4)}},
        {"cluster_sets", {.resource = cluster_sets_.Get(), .elements = static_cast<UINT>(std::max<size_t>(leaf_bytes_.size() / 4, 1))}},
        {"guide_normals", texture(guide_normals_)},
        {"picture_normals", texture(guide_normals_)},
        {"guide_albedo", texture(guide_albedo_)},
        {"picture_albedo", texture(guide_albedo_)},
        {"guide_roughness", texture(guide_roughness_)},
        {"picture_roughness", texture(guide_roughness_)},
        {"specular_f0", texture(specular_f0_)},
        {"specular_f0_guide", texture(specular_f0_)},  // rt_path.hlsli's name for it
        {"reflect_lobe_weight", texture(lobe_weight_)},
        {"picture_f0", texture(specular_f0_)},
        {"reflection", texture(reflection_)},
        {"specular_hit_distance", texture(hit_distance_)},
        {"light_kept", {.resource = kept_light_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT, .elements = 4}},
        {"bounce", texture(bounce_)},
        {"own_sky[0]", texture(own_sky_)},
        {"pt_reservoirs", {.resource = reservoirs_.Get(), .elements = slice_ * 3, .stride = 64}},
        {"pt_sample_ids", texture(sample_ids_)},
        {"pt_dup_map", texture(duplication_map_)},
        {"pt_smoothed[0]", texture(smoothed_[0])},
        {"pt_smoothed[1]", texture(smoothed_[1])},
        {"lights_all", {.resource = torch_list_.Get(), .elements = LISTED_ROOM * 2, .stride = sizeof(ListedTorch)}},
        {"light_maps", {.resource = torch_maps_.Get(), .format = DXGI_FORMAT_R32_UINT, .elements = LISTED_ROOM * 2}},
        {"pt_neighbour_offsets", {.resource = offsets_buffer_.Get(), .format = DXGI_FORMAT_R8G8_SNORM, .elements = twattila::dlaa_helper::PT_NEIGHBOUR_OFFSETS}},
        {"pt_selection", {.resource = selection_.Get(), .elements = slice_ * 4}},
        {"render_motion", texture(motion_)},
        {"pt_previous_normals", texture(previous_[0])},
        {"pt_previous_base_colour", texture(previous_[1])},
        {"pt_previous_specular_rough", texture(previous_[2])},
        {"picture_rows", {.resource = rows_.Get(), .elements = PICTURE_PIXELS * 6, .stride = 16}}};
    for (const auto& [name, view] : added) bound[name] = view;
    sent_dispatch = std::format("{} of frame {}", file.empty() ? "picture.hlsl" : file, constants.runtime.frameIndex);
    std::map<std::string, std::vector<uint8_t>> cbuffers = {{"Settings", BytesOf(settings)}, {"Paths", path_bytes}, {"Lights", BytesOf(lights)}, {"g_Const", BytesOf(constants)}, {"HitsRoom", hits_room}};
    cbuffers.insert(more_constants.begin(), more_constants.end());
    // The helper sends the rays of ReSTIR PT's passes for whole blocks of 8 pixels, the water's for the picture's own (rt_d3d12.hpp).
    const uint32_t block = (ray_generation && file != "rt_pt_water.hlsl") ? 8 : 1;
    const auto groups = [block](uint32_t pixels, uint32_t group) { return (((pixels + block - 1) / block * block) + group - 1) / group; };
    // The sky's tiles: 128 of 1,024 picks, 256 a group (rt_d3d12.hpp BuildSkyTiles).
    if (file == "rt_sky_tiles.hlsl") return gpu_->Run(kernel->second, bound, cbuffers, {4, 128, 1});
    if (!gpu_->Run(kernel->second, bound, cbuffers, {groups(PICTURE_WIDTH, kernel->second.group[0]), groups(PICTURE_HEIGHT, kernel->second.group[1]), 1})) return false;
    const twattila::dlaa_helper::PtPasses passes = twattila::dlaa_helper::PtPassesOf(constants.restirPT);
    if (!ray_generation || !group_tests || !((temporal_pass && passes.boiling_filter) || (file == spatial_pass && passes.firefly_test))) return true;
    if (file == spatial_pass) {
      group_defines.emplace_back("PT_FIREFLIES");
    }
    return Run(group_pass, group_defines, constants, now, before);
  }

  // This frame's positions as the last frame's.
  bool KeepPositions() {
    gpu_->List()->CopyResource(previous_positions_.Get(), positions_.Get());
    return gpu_->Execute();
  }

  // The box this far along x and z from where it was built.
  bool MoveBox(float along_x, float along_z = 0.f) {
    BodyPose box;
    box.rows[0][3] = along_x;
    box.rows[2][3] = along_z;
    return PlaceBodies({box});
  }
  // HangHalves' card, alone under the sky, this far along x from where it was built.
  bool SlideCard(float along_x) {
    card_x_ = along_x;
    return BuildTopLevel();
  }
  // These in the box's place, in this order.
  bool PlaceBodies(const std::vector<BodyPose>& bodies) {
    bodies_ = bodies;
    return BuildTopLevel();
  }
  const std::vector<D3D12_RAYTRACING_INSTANCE_DESC>& Instances() const { return instances_; }
  // Last frame's scene for the temporal pass (-D PT_BODY_POINTS=3): its top level, its records and their corners' places. The corners themselves
  // stand in the other piece (WriteCluster), as the helper keeps them.
  struct Scene {
    ComPtr<ID3D12Resource> top, records, places, cluster;
  };
  Scene Kept() const { return {.top = top_, .records = records_, .places = places_, .cluster = cluster_}; }
  void TellLastScene(Scene scene) {
    last_ = std::move(scene);
    added["smoke_scene"] = {.resource = last_.top.Get()};
    added["records_last"] = {.resource = last_.records.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = RECORDS};
    added["places_last"] = {.resource = last_.places.Get(), .elements = RECORDS * 2};
  }
  // The smoke's cards for the passes from here on: their boxes in a structure of their own, their corners and words behind the scene's in its
  // pools. The scene is one mesh (CreateRoom, CreateUnderSky's OPEN), its record the first there, and a sheet, the third: no box.
  void PutSmoke(const std::vector<tw_test::SmokeCard>& cards) {
    std::vector<tw_test::Place> solids(corners_.size() / 3);
    std::memcpy(solids.data(), corners_.data(), corners_.size() * sizeof(float));
    const std::array<std::array<uint32_t, 4>, 1> sheet = {{SheetRecord()}};
    smoke_ = tw_test::MakeSmokeScene(
        gpu_->Device(), gpu_->List(), solids, cards, sun_direction, [&](const void* data, size_t bytes) { return gpu_->Upload(data, bytes); },
        [&](uint64_t bytes, bool structure) {
          return structure ? gpu_->Buffer(bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) : gpu_->Writable(bytes);
        },
        [&] { gpu_->Execute(); }, sheet);
    const auto corners = static_cast<UINT>(solids.size() + (cards.size() * 6));
    added["smoke_scene"] = {.resource = smoke_.tlas.Get()};
    added["records"] = {.resource = smoke_.records.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = 3};
    added["uv_pool"] = {.resource = smoke_.uv_pool.Get(), .elements = corners};
    added["position_pool"] = {.resource = smoke_.position_pool.Get(), .elements = corners * 3};
  }
  // The box as `pose` has it (its axes kept) as a compact cluster: its corners written anew at their places in the world, into one of two
  // pieces in turn (rt_scene_pieces.hlsli), under one of two records in turn. The other record's place is today's piece too, so whoever asks
  // last frame's record by today's places gets today's corners. With the next PlaceBodies. `step`: what of its `look` changes.
  bool other_record_apart = false;  // the other record's place is one triangle on: whoever asks a scene by the other one's record gets another triangle
  uint32_t ClusterTriangle() const { return Triangles(); }
  uint32_t ClusterRecord() const { return CLUSTER_RECORD + cluster_turn_; }
  bool WriteCluster(const BodyPose& pose, ClusterLook look = ClusterLook::SOLID, uint32_t step = 0) {
    const auto half = [](double value) { return uint32_t{DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(value))}; };
    const uint32_t count = sheet_triangle_ - box_triangle_;
    std::vector<float> cluster_corners(corners_.begin() + (size_t{box_triangle_} * 9), corners_.begin() + (size_t{sheet_triangle_} * 9));
    std::vector<Row4> piece(CLUSTER_FIRST_VERTEX, Row4{});
    std::vector<uint32_t> fourth(cluster_corners.size() / 3);
    for (size_t corner = 0; corner < cluster_corners.size(); corner += 3) {
      const Vector p = {cluster_corners[corner], cluster_corners[corner + 1], cluster_corners[corner + 2]};
      for (size_t axis = 0; axis < 3; ++axis) cluster_corners[corner + axis] = (pose.rows[axis][0] * p[0]) + (pose.rows[axis][1] * p[1]) + (pose.rows[axis][2] * p[2]) + pose.rows[axis][3];
      if (look == ClusterLook::CUT) {
        fourth[corner / 3] = std::bit_cast<uint32_t>(static_cast<float>(((step & 1u) != 0 ? 0.75 : 0.45) - ((p[1] - BOX_CORNER[1]) / BOX_SIZE[1])));
      } else if (look == ClusterLook::LEAVES) {
        fourth[corner / 3] = half((0.8 * (p[0] - BOX_CORNER[0] + p[1] + p[2] - BOX_CORNER[2])) + (0.25 * (step & 3u))) | (half(0.5) << 16);
      }
    }
    if (look == ClusterLook::CARD) {
      // A's UV (the low left of the picture the sun sees), CARD_CELL (a picture's size), CARD_TURN (which picture that is; how deep he is: 0).
      fourth.assign(6, 0);
      cluster_corners.resize(18);
      fourth[0] = half(0.125) | (half(0.5) << 16);
      fourth[1] = half(0.25) | (half(0.25) << 16);
      fourth[5] = (step & 7u) << 26;
    }
    for (size_t corner = 0; corner < cluster_corners.size(); corner += 3) piece.push_back({cluster_corners[corner], cluster_corners[corner + 1], cluster_corners[corner + 2], std::bit_cast<float>(fourth[corner / 3])});
    if (other_record_apart) {
      piece.insert(piece.end(), 3, Row4{});  // the last triangle's next one
    }
    cluster_look_ = look;
    cluster_turn_ ^= 1u;
    pieces_[cluster_turn_] = gpu_->Upload(piece.data(), piece.size() * sizeof(Row4));
    added[std::format("scene_pieces[{}]", twattila::dlaa_helper::CORNER_STREAMED_PIECE + cluster_turn_)] = {.resource = pieces_[cluster_turn_].Get(), .elements = static_cast<UINT>(piece.size() * 4)};
    std::array<std::array<uint32_t, 2>, RECORDS> places = {};
    for (uint32_t turn = 0; turn < 2; ++turn) {
      places[CLUSTER_RECORD + turn] = {((twattila::dlaa_helper::CORNER_STREAMED_PIECE + cluster_turn_) << twattila::dlaa_helper::CORNER_PIECE_SHIFT) + CLUSTER_FIRST_VERTEX + ((other_record_apart && turn != cluster_turn_) ? 3u : 0u), twattila::dlaa_helper::CORNERS_IN_ORDER};
    }
    places_ = gpu_->Upload(places.data(), sizeof(places));
    if (!MakePositionPool()) return false;
    gpu_->List()->CopyBufferRegion(position_pool_.Get(), twattila::dlaa_helper::CORNER_PLACES_OFFSET + (CLUSTER_RECORD * 8), places_.Get(), CLUSTER_RECORD * 8, 2 * 8);
    if (!gpu_->Execute()) return false;
    SetRecords();
    if (look == ClusterLook::CARD) {
      // The box from -1 to 1 where the body's stands: as wide as the card needs at every side (RtSpriteBox), upright.
      for (size_t axis = 0; axis < 3; ++axis) {
        const double middle = BOX_CORNER[axis] + (0.5 * BOX_SIZE[axis]);
        card_box_[axis] = {};
        card_box_[axis][axis] = static_cast<float>(0.5 * BOX_SIZE[axis] * pose.rows[axis][axis]);
        card_box_[axis][3] = static_cast<float>((pose.rows[axis][axis] * middle) + pose.rows[axis][3]);
      }
      constexpr D3D12_RAYTRACING_AABB BOX = {-1.f, -1.f, -1.f, 1.f, 1.f, 1.f};
      const ComPtr<ID3D12Resource> box = gpu_->Upload(&BOX, sizeof(BOX));
      const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_PROCEDURAL_PRIMITIVE_AABBS,
                                                       .AABBs = {.AABBCount = 1, .AABBs = {.StartAddress = box->GetGPUVirtualAddress(), .StrideInBytes = sizeof(BOX)}}};
      return Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry}, &cluster_);
    }
    const ComPtr<ID3D12Resource> built_from = gpu_->Upload(cluster_corners.data(), cluster_corners.size() * 4);
    return BuildMesh(0, count, &cluster_, look == ClusterLook::SOLID ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE, nullptr, built_from.Get());
  }
  static constexpr uint32_t NEXT_TRIANGLE_RECORD = 4;  // tests only: the box's, one triangle on

  void DropCluster() {
    cluster_ = nullptr;
    cluster_look_ = ClusterLook::SOLID;
  }
  // The sheet hung up as one of the kinds above, or taken down (0).
  bool HangSheet(uint32_t sheet) {
    if (sheet == MOVING_LEAVES && moving_leaves_ == nullptr && !BuildMovingLeaves()) return false;
    sheet_ = sheet;
    SetRecords();
    return BuildTopLevel();
  }
  std::string SheetName() const {
    if (sheet_ == CLOTH) return "a cloth";
    if (sheet_ == LEAVES) return "leaves";
    return (form_ == LeafForm::ALPHA_TESTED) ? "leaves with holes" : "leaves with holes, _omm";
  }
  // The kernels' form from here on, and the leaves with holes built for it.
  bool TakeForm(LeafForm form) {
    form_ = form;
    return BuildTopLevel();
  }

  // A slot's stored paths, a pixel's at y x width + x, and back.
  std::vector<Stored> Reservoirs(uint32_t slot) {
    const std::vector<Stored> all = As<Stored>(gpu_->ReadBuffer(reservoirs_.Get(), uint64_t{slice_} * 3 * sizeof(Stored)));
    std::vector<Stored> pixels(PICTURE_PIXELS);
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) pixels[pixel] = all[Place(slot, pixel)];
    return pixels;
  }
  bool SetReservoirs(uint32_t slot, const std::vector<Stored>& pixels) {
    std::vector<Stored> slice(slice_);
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) slice[Place(0, pixel)] = pixels[pixel];
    const ComPtr<ID3D12Resource> upload = gpu_->Upload(slice.data(), slice.size() * sizeof(Stored));
    gpu_->List()->CopyBufferRegion(reservoirs_.Get(), uint64_t{slot} * slice_ * sizeof(Stored), upload.Get(), 0, slice.size() * sizeof(Stored));
    return gpu_->Execute();
  }

  // The game's motion: pixels to the last place, the last view depth less this one's (read with PtFrame::game_depth), 0.
  bool SetMotion(const std::vector<Row4>& motion) { return Set(motion_.Get(), motion); }
  bool SetSampleIds(const std::vector<uint32_t>& ids) { return Set(sample_ids_.Get(), ids); }
  bool SetDuplicationMap(const std::vector<std::array<uint8_t, 2>>& map) { return Set(duplication_map_.Get(), map); }
  // The draws' triangle normals by pixel (tw_drawn_normal.hpp), this frame's and beside last frame's places; empty: a host without them.
  bool SetDrawnNormals(const std::vector<uint32_t>& texels) {
    if (texels.empty()) {
      added.erase("geo_normals");
      added.erase("previous_geo_normals");
      return true;
    }
    if (geo_normals_ == nullptr) {
      geo_normals_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32_UINT);
      previous_geo_normals_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32_UINT, 3);
    }
    gpu_->Fill(geo_normals_.Get(), 0, texels.data(), 4);
    for (uint32_t slice = 0; slice < 3; ++slice) gpu_->Fill(previous_geo_normals_.Get(), slice, texels.data(), 4);
    added["geo_normals"] = {.resource = geo_normals_.Get(), .format = DXGI_FORMAT_R32_UINT};
    added["previous_geo_normals"] = {.resource = previous_geo_normals_.Get(), .format = DXGI_FORMAT_R32_UINT};
    return gpu_->Execute();
  }
  // One of the two smoothed duplication maps (a frame's own: PtFrame::smoothed_set).
  bool SetSmoothed(uint32_t set, const std::vector<float>& map) { return Set(smoothed_[set].Get(), map); }
  std::vector<float> Smoothed(uint32_t set) { return As<float>(gpu_->ReadTexture(smoothed_[set].Get(), 4)); }
  // NVIDIA's ring of offsets (RG8_SNORM), and the neighbour choice's four words a pixel.
  const std::vector<std::array<int8_t, 2>>& Offsets() const { return offsets_; }
  void SetOffsets(const std::vector<std::array<int8_t, 2>>& offsets) {
    offsets_ = offsets;
    offsets_buffer_ = gpu_->Upload(offsets_.data(), offsets_.size() * 2);
    torch_list_ = gpu_->Buffer(sizeof(ListedTorch) * LISTED_ROOM * 2, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    torch_maps_ = gpu_->Buffer(sizeof(uint32_t) * LISTED_ROOM * 2, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    torch_list_->Map(0, nullptr, reinterpret_cast<void**>(&listed_written_));
    torch_maps_->Map(0, nullptr, reinterpret_cast<void**>(&maps_written_));
  }
  std::vector<uint32_t> Picks() { return As<uint32_t>(gpu_->ReadBuffer(selection_.Get(), uint64_t{PICTURE_PIXELS} * 16)); }
  std::vector<uint32_t> SampleIds() { return As<uint32_t>(gpu_->ReadTexture(sample_ids_.Get(), 4)); }
  std::vector<std::array<uint8_t, 2>> DuplicationMap() { return As<std::array<uint8_t, 2>>(gpu_->ReadTexture(duplication_map_.Get(), 2)); }

  std::vector<Row4> Rows(size_t count) { return As<Row4>(gpu_->ReadBuffer(rows_.Get(), count * 16)); }
  std::vector<Row4> Positions() { return As<Row4>(gpu_->ReadTexture(positions_.Get(), 16)); }
  std::vector<Row4> Bounce() { return gpu_->ReadTexture<Row4>(bounce_.Get(), 16); }
  std::vector<Row4> OwnSky() { return As<Row4>(gpu_->ReadTexture(own_sky_.Get(), 16)); }
  std::vector<Row4> Normals() { return As<Row4>(gpu_->ReadTexture(guide_normals_.Get(), 16)); }
  std::vector<uint8_t> Roughness() { return gpu_->ReadTexture(guide_roughness_.Get(), 1); }
  std::vector<std::array<uint8_t, 4>> SpecularF0() { return As<std::array<uint8_t, 4>>(gpu_->ReadTexture(specular_f0_.Get(), 4)); }
  std::vector<Row4> Reflection() { return gpu_->ReadTexture<Row4>(reflection_.Get(), 16); }
  std::vector<float> HitDistance() { return gpu_->ReadTexture<float>(hit_distance_.Get(), 4); }
  // The base colour guide in the module's eight bits a channel, rounded as RAB_GetGBufferSurface does (XMStoreUByteN4 cuts).
  std::vector<std::array<uint8_t, 4>> Albedo() {
    const auto words = As<uint32_t>(gpu_->ReadTexture(guide_albedo_.Get(), 4));
    std::vector<std::array<uint8_t, 4>> texels(words.size());
    std::ranges::transform(words, texels.begin(), [](uint32_t word) {
      const DirectX::PackedVector::XMFLOAT3PK packed(word);
      DirectX::PackedVector::XMUBYTEN4 bytes;
      DirectX::PackedVector::XMStoreUByteN4(&bytes, DirectX::XMVectorAdd(DirectX::PackedVector::XMLoadFloat3PK(&packed), DirectX::XMVectorReplicate(0.5f / 255.f)));
      return std::array<uint8_t, 4>{bytes.x, bytes.y, bytes.z, 255};
    });
    return texels;
  }

 private:
  template <typename T>
  bool Set(ID3D12Resource* texture, const std::vector<T>& texels) {
    gpu_->Fill(texture, 0, texels.data(), sizeof(T));
    return gpu_->Execute();
  }

  // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/Utils/ReservoirAddressing.hlsli:34-47.
  uint32_t Place(uint32_t slot, uint32_t pixel) const {
    constexpr uint32_t BLOCK = RTXDI_RESERVOIR_BLOCK_SIZE;
    const uint32_t x = pixel % PICTURE_WIDTH;
    const uint32_t y = pixel / PICTURE_WIDTH;
    const uint32_t row = (PICTURE_WIDTH + BLOCK - 1) / BLOCK * BLOCK * BLOCK;
    return (slot * slice_) + (y / BLOCK * row) + (x / BLOCK * BLOCK * BLOCK) + (y % BLOCK * BLOCK) + (x % BLOCK);
  }

  template <typename T>
  static std::vector<T> As(const std::vector<uint8_t>& bytes) {
    std::vector<T> values(bytes.size() / sizeof(T));
    std::memcpy(values.data(), bytes.data(), values.size() * sizeof(T));
    return values;
  }

  uint32_t Triangles() const { return static_cast<uint32_t>(corners_.size() / 9); }

  // Two triangles, in records' order: position_pool's corners (rt_scene.hlsli).
  void Quad(const Vector& corner, const Vector& along, const Vector& across) {
    const auto add = [](const Vector& a, const Vector& b) { return Vector{a[0] + b[0], a[1] + b[1], a[2] + b[2]}; };
    const Vector far_corner = add(add(corner, along), across);
    for (const Vector& vertex : {corner, add(corner, along), far_corner, corner, far_corner, add(corner, across)}) corners_.insert(corners_.end(), vertex.begin(), vertex.end());
  }

  void HangLeafCard() { Quad({-5.f, 0.1f, 4.f}, {0.f, 5.8f, 0.f}, {10.f, 0.f, 0.f}); }
  bool HangHalves() {
    const auto half = [this](float x) {
      if (half_thin == HalfThin::LEVEL) {
        Quad({x, 3.f, 1.f}, {0.f, 0.f, 6.f}, {5.f, 0.f, 0.f});
      } else {
        Quad({x, 0.f, 4.f}, {0.f, 6.f, 0.f}, {5.f, 0.f, 0.f});
      }
    };
    half(0.f);
    box_triangle_ = sheet_triangle_ = ClusterTriangle();
    half(-5.f);
    holed_triangle_ = ClusterTriangle();
    return Fill() && HangSheet(CLOTH);
  }

  // The scene's buffers and the picture's.
  bool Fill() {
    vertices_ = pool_ = gpu_->Upload(corners_.data(), corners_.size() * 4);
    const std::array<std::array<uint32_t, 2>, RECORDS> no_places = {};
    places_ = gpu_->Upload(no_places.data(), sizeof(no_places));
    const uint32_t triangles = ClusterTriangle();
    if (box_triangle_ == 0) box_triangle_ = sheet_triangle_ = holed_triangle_ = triangles;
    SetRecords();
    if (!uvs_.empty()) uv_pool_ = gpu_->Upload(uvs_.data(), uvs_.size() * 4);
    constexpr uint32_t ALPHA_SIZE = 16;
    std::vector<uint8_t> alpha(size_t{ALPHA_SIZE} * ALPHA_SIZE);
    for (size_t texel = 0; texel < alpha.size(); ++texel) alpha[texel] = (texel % ALPHA_SIZE < ALPHA_SIZE / 2) ? 255 : 0;
    alpha_ = gpu_->Texture(ALPHA_SIZE, ALPHA_SIZE, DXGI_FORMAT_R8_UNORM);
    gpu_->Fill(alpha_.Get(), 0, alpha.data(), 1);
    std::array<HitTextureEntry, 2> table = {};
    table[HOLED_MASK] = {.mips = 1, .size = ALPHA_SIZE | (ALPHA_SIZE << 16)};
    mask_table_ = gpu_->Upload(table.data(), sizeof(table));
    // light_kept: the light in shade, the sun's (known), and the mean base colour.
    const std::array<Row4, 4> kept = {{{0.10f, 0.12f, 0.16f, 1.f}, sun_light, {}, hit_colour}};
    kept_light_ = gpu_->Writable(sizeof(kept));
    const ComPtr<ID3D12Resource> kept_upload = gpu_->Upload(kept.data(), sizeof(kept));
    gpu_->List()->CopyBufferRegion(kept_light_.Get(), 0, kept_upload.Get(), 0, sizeof(kept));
    sun_ = gpu_->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    fog_sky_ = gpu_->Texture(1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);  // the fog's cube; without one there is no haze
    const uint16_t bare = DirectX::PackedVector::XMConvertFloatToHalf(bare_sky);
    const std::array<uint16_t, 4> bare_texel = {bare, bare, bare, 0};
    for (uint32_t side = 0; side < 6; ++side) gpu_->Fill(fog_sky_.Get(), side, bare_texel.data(), 8);
    slice_ = twattila::dlaa_helper::PtSizesOf(PICTURE_WIDTH, PICTURE_HEIGHT).slice_reservoirs;
    reservoirs_ = gpu_->Writable(uint64_t{slice_} * 3 * 64);
    rows_ = gpu_->Writable(uint64_t{PICTURE_PIXELS} * 6 * 16);
    positions_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    previous_positions_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    guide_normals_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    guide_albedo_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT);
    guide_roughness_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R8_UNORM);
    specular_f0_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
    namespace lobes = twattila::dlaa_helper::lobe_weight;
    lobe_weight_ = gpu_->Texture(lobes::SIZE, lobes::SIZE, DXGI_FORMAT_R16G16_UNORM);
    gpu_->Fill(lobe_weight_.Get(), 0, lobes::TEXELS.data(), 4);
    reflection_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    hit_distance_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32_FLOAT);
    bounce_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    own_sky_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    for (ComPtr<ID3D12Resource>& texture : previous_) texture = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32_UINT);
    sample_ids_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32_UINT);
    duplication_map_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R8G8_UNORM);
    for (ComPtr<ID3D12Resource>& texture : smoothed_) texture = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32_FLOAT);
    std::vector<std::array<int8_t, 2>> ring(twattila::dlaa_helper::PT_NEIGHBOUR_OFFSETS);
    rtxdi::FillNeighborOffsetBuffer(reinterpret_cast<uint8_t*>(ring.data()), twattila::dlaa_helper::PT_NEIGHBOUR_OFFSETS);
    SetOffsets(ring);
    selection_ = gpu_->Writable(uint64_t{slice_} * 16);
    motion_ = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    if (!gpu_->Execute()) return false;
    const uint32_t holed_triangles = triangles - holed_triangle_;
    if (!BuildMesh(0, box_triangle_, &bottom_[0]) || !BuildMesh(box_triangle_, sheet_triangle_ - box_triangle_, &bottom_[1])
        || !BuildMesh(sheet_triangle_, holed_triangle_ - sheet_triangle_, &bottom_[2]) || !BuildMesh(holed_triangle_, holed_triangles, &bottom_[HOLED_MESH], D3D12_RAYTRACING_GEOMETRY_FLAG_NONE)) {
      return false;
    }
    if (gpu_->HasMicromaps() && holed_triangles != 0) {
      for (const bool solid : {false, true}) {
        if (solid) {
          std::ranges::fill(micromap_states_, static_cast<int32_t>(D3D12_RAYTRACING_OPACITY_MICROMAP_SPECIAL_INDEX_FULLY_OPAQUE));
        }
        const ComPtr<ID3D12Resource> states = gpu_->Upload(micromap_states_.data(), micromap_states_.size() * 4);
        if (!BuildMesh(holed_triangle_, holed_triangles, &bottom_[HOLED_MESH + (solid ? 2 : 1)], D3D12_RAYTRACING_GEOMETRY_FLAG_NONE, states.Get())) return false;
      }
    }
    return BuildTopLevel();
  }

  static constexpr uint32_t HOLED_MASK = 1;  // the leaves with holes' mask: its id in the table of hit textures
  std::array<uint32_t, 4> SheetRecord() const { return {0, sheet_triangle_, sheet_ << 16, 0}; }
  void SetRecords() {
    constexpr uint32_t HOLED = HOLED_MASK | (LEAVES << 16);
    const auto cutoff = std::bit_cast<uint32_t>(0.5f);
    std::array<std::array<uint32_t, 4>, RECORDS> records = {{{0, 0, thin ? CLOTH << 16 : 0u, 0}, {0, box_triangle_, water_heights.empty() ? 0u : WATER << 16, 0}, SheetRecord(), {0, holed_triangle_, HOLED, cutoff}, {0, box_triangle_ + 1, 0, 0}, {slanted_uv_, holed_triangle_, HOLED, cutoff}}};
    for (uint32_t row = 0; row < LEAF_ROWS; ++row) {
      records[MOVING_RECORD + row] = {0xFFFFFFFFu, twattila::dlaa_helper::CORNER_STATIC_TRIANGLES + (row * LEAF_COLUMNS * 2), HOLED, cutoff};
    }
    // rt_scene.hlsli's words: RECORD_SEVERED; RECORD_MASKED; RECORD_MASKED, RECORD_GRASS and RECORD_LEAF, a flat soldier's.
    const std::array<std::array<uint32_t, 2>, 4> looks = {{{0, 0}, {0, 0x80000000u}, {HOLED, cutoff}, {HOLED_MASK | (25u << 16), cutoff}}};
    const auto [mask, limit] = looks[static_cast<size_t>(cluster_look_)];
    records[ClusterRecord()] = {0, twattila::dlaa_helper::CORNER_STATIC_TRIANGLES + (LEAF_ROWS * LEAF_COLUMNS * 2), mask, limit};
    if (other_record_apart) {
      records[CLUSTER_RECORD + (cluster_turn_ ^ 1u)] = records[ClusterRecord()];  // an empty one's place lies behind the eye: motion 0, which would be right by chance
    }
    records_ = gpu_->Upload(records.data(), sizeof(records));
  }

  bool Build(const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs, ComPtr<ID3D12Resource>* target) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
    gpu_->Device()->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);
    const ComPtr<ID3D12Resource> scratch = gpu_->Writable(info.ScratchDataSizeInBytes);
    *target = gpu_->Buffer(info.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {.DestAccelerationStructureData = (*target)->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    gpu_->List()->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    return gpu_->Execute();
  }

  // `micromap_states`: each triangle's, whole (no micromap array, as the helper builds a mesh whose states are all whole).
  bool BuildMesh(uint32_t first_triangle, uint32_t triangles, ComPtr<ID3D12Resource>* target, D3D12_RAYTRACING_GEOMETRY_FLAGS flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE, ID3D12Resource* micromap_states = nullptr, ID3D12Resource* corners = nullptr) {
    if (triangles == 0) return true;
    const D3D12_RAYTRACING_GEOMETRY_TRIANGLES_DESC mesh = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                                                           .VertexCount = triangles * 3,
                                                           .VertexBuffer = {.StartAddress = (corners != nullptr ? corners : vertices_.Get())->GetGPUVirtualAddress() + (uint64_t{first_triangle} * 36), .StrideInBytes = 12}};
    D3D12_RAYTRACING_GEOMETRY_OMM_LINKAGE_DESC linkage = {};
    D3D12_RAYTRACING_GEOMETRY_DESC geometry = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, .Flags = flags, .Triangles = mesh};
    if (micromap_states != nullptr) {
      linkage = {.OpacityMicromapIndexBuffer = {.StartAddress = micromap_states->GetGPUVirtualAddress(), .StrideInBytes = 4}, .OpacityMicromapIndexFormat = DXGI_FORMAT_R32_UINT};
      geometry = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_OMM_TRIANGLES, .Flags = flags, .OmmTriangles = {.pTriangles = &mesh, .pOmmLinkage = &linkage}};
    }
    return Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry}, target);
  }

  // The helper's pool: the still corners, and behind them the places of what moves (rt_corner_places.h).
  bool MakePositionPool() {
    if (position_pool_ != nullptr) return true;
    position_pool_ = gpu_->Buffer(POSITION_POOL_BYTES, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
    if (position_pool_ == nullptr) return false;
    gpu_->List()->CopyBufferRegion(position_pool_.Get(), 0, vertices_.Get(), 0, corners_.size() * 4);
    return gpu_->Execute();
  }
  // MOVING_LEAVES: a cluster (a geometry of one mesh) a row of squares. Its vertices with their UVs are the scene's, its triangles bytes in the
  // sets, and where both begin stands at its record's place behind the still corners (rt_corner_places.h).
  bool BuildMovingLeaves() {
    leaf_bytes_.resize((leaf_bytes_.size() + 11) / 4 * 4);  // two whole words are read around a triangle's three bytes
    scene_vertices_ = gpu_->Upload(leaf_vertices_.data(), leaf_vertices_.size() * sizeof(leaf_vertices_[0]));
    cluster_sets_ = gpu_->Upload(leaf_bytes_.data(), leaf_bytes_.size());
    std::array<std::array<uint32_t, 2>, LEAF_ROWS> places = {};
    std::array<D3D12_RAYTRACING_GEOMETRY_DESC, LEAF_ROWS> clusters = {};
    for (uint32_t row = 0; row < LEAF_ROWS; ++row) {
      places[row] = {LEAF_FIRST_VERTEX + (row * LEAF_COLUMNS * 4), LEAF_FIRST_BYTE + (row * LEAF_COLUMNS * 6)};
      clusters[row] = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                       .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NONE,
                       .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                                     .VertexCount = LEAF_COLUMNS * 6,
                                     .VertexBuffer = {.StartAddress = vertices_->GetGPUVirtualAddress() + (uint64_t{holed_triangle_ + (row * LEAF_COLUMNS * 2)} * 36), .StrideInBytes = 12}}};
    }
    if (!MakePositionPool()) return false;
    const ComPtr<ID3D12Resource> upload = gpu_->Upload(places.data(), sizeof(places));
    gpu_->List()->CopyBufferRegion(position_pool_.Get(), twattila::dlaa_helper::CORNER_PLACES_OFFSET + (MOVING_RECORD * 8), upload.Get(), 0, sizeof(places));
    return gpu_->Execute() && Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = LEAF_ROWS, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = clusters.data()}, &moving_leaves_);
  }

  // The scene's meshes, each with its record's number as its instance's (`records`).
  bool BuildTopLevel() {
    instances_.clear();
    for (size_t mesh = 0; mesh <= HOLED_MESH; ++mesh) {
      const bool holed = mesh == HOLED_MESH;
      const bool moving = holed && sheet_ == MOVING_LEAVES;
      const bool slanted = holed && sheet_ == SLANTED_LEAVES;
      const ComPtr<ID3D12Resource>& built = moving ? moving_leaves_ : bottom_[holed ? mesh + static_cast<size_t>(form_) : mesh];
      if (built == nullptr || (mesh == 2 && sheet_ != LEAVES && sheet_ != CLOTH) || (holed && sheet_ != HOLED_LEAVES && !moving && !slanted)) continue;
      // The holed leaves' mask: rt_scene.hlsli LEAVES.
      D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceID = moving ? MOVING_RECORD : (slanted ? SLANTED_RECORD : static_cast<UINT>(mesh)), .InstanceMask = holed ? 4u : 1u, .AccelerationStructure = built->GetGPUVirtualAddress()};
      for (size_t axis = 0; axis < 3; ++axis) instance.Transform[axis][axis] = 1.f;
      if (mesh == BODY_INSTANCE) {
        instance.InstanceMask = body_mask_;
        for (const BodyPose& body : bodies_) {
          std::memcpy(instance.Transform, body.rows.data(), sizeof(instance.Transform));
          // rt_fade_word.hlsli's FADE_MARK, FADE_BY_NUMBER and FADE_SHARE_SHIFT; every ray has to ask.
          instance.InstanceContributionToHitGroupIndex = body.share ? (0x800000u | 0x200000u | (*body.share << 13)) : 0u;
          instance.Flags = body.share ? D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE : D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
          instances_.push_back(instance);
        }
      } else {
        instance.Transform[0][3] = card_x_;
        instances_.push_back(instance);
      }
    }
    if (cluster_ != nullptr) {
      D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceID = ClusterRecord(), .InstanceMask = 1u, .AccelerationStructure = cluster_->GetGPUVirtualAddress()};
      if (cluster_look_ == ClusterLook::LEAVES) {
        instance.InstanceMask = 4u;
      }
      for (size_t axis = 0; axis < 3; ++axis) instance.Transform[axis][axis] = 1.f;
      if (cluster_look_ == ClusterLook::CARD) {
        std::memcpy(instance.Transform, card_box_.data(), sizeof(instance.Transform));
      }
      instances_.push_back(instance);
    }
    // `instances_` stay from the map's origin, as the helper keeps its rows.
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> placed = instances_;
    if (scene_eye) {
      for (D3D12_RAYTRACING_INSTANCE_DESC& instance : placed) {
        for (size_t axis = 0; axis < 3; ++axis) instance.Transform[axis][3] -= (*scene_eye)[axis];
      }
    }
    const ComPtr<ID3D12Resource> upload = gpu_->Upload(placed.data(), placed.size() * sizeof(placed[0]));
    return Build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = static_cast<UINT>(instances_.size()), .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .InstanceDescs = upload->GetGPUVirtualAddress()}, &top_);
  }

  Gpu* gpu_;
  std::string helper_;
  std::string units_;
  std::string include_;
  Scene last_;
  tw_test::SmokeScene smoke_;
  std::vector<float> corners_;
  ComPtr<ID3D12Resource> beside_;       // corners_beside's
  uint32_t cluster_turn_ = 0;
  ClusterLook cluster_look_ = ClusterLook::SOLID;
  std::array<Row4, 3> card_box_ = {};  // ClusterLook::CARD's rows
  std::vector<uint32_t> uvs_;             // the leaves with holes', then SLANTED_LEAVES'
  uint32_t slanted_uv_ = 0;               // where they begin
  static constexpr uint32_t LEAF_ROWS = 4;
  static constexpr uint32_t LEAF_COLUMNS = 40;
  static constexpr uint32_t LEAF_FIRST_VERTEX = 3;
  static constexpr uint32_t LEAF_FIRST_BYTE = 5;
  static constexpr uint32_t CLUSTER_FIRST_VERTEX = 7;
  static constexpr uint32_t SLANTED_RECORD = NEXT_TRIANGLE_RECORD + 1;
  static constexpr uint32_t MOVING_RECORD = SLANTED_RECORD + 1;  // MOVING_LEAVES' first cluster's
  static constexpr uint32_t CLUSTER_RECORD = MOVING_RECORD + LEAF_ROWS;  // WriteCluster's, one of two in turn
  static constexpr uint32_t RECORDS = CLUSTER_RECORD + 2;
  static constexpr uint64_t POSITION_POOL_BYTES = twattila::dlaa_helper::CORNER_PLACES_OFFSET + (uint64_t{RECORDS} * 8);
  std::vector<std::array<uint32_t, 4>> leaf_vertices_;  // MOVING_LEAVES'
  std::vector<uint8_t> leaf_bytes_;
  std::vector<int32_t> micromap_states_;  // a triangle's
  std::map<std::string, Kernel> kernels_;  // a pass's by its file and defines
  uint32_t slice_ = 0;
  uint32_t box_triangle_ = 0;    // the box's first
  uint32_t sheet_triangle_ = 0;  // the sheet's
  uint32_t holed_triangle_ = 0;  // the leaves with holes'
  uint32_t sheet_ = 0;           // HangSheet's; 0: not there
  float card_x_ = 0.f;           // SlideCard's
  LeafForm form_ = LeafForm::ALPHA_TESTED;
  std::vector<BodyPose> bodies_ = {BodyPose{}};
  uint32_t body_mask_ = 1;  // which rays meet them: the solids'
  std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instances_;  // the TLAS's
  static constexpr size_t HOLED_MESH = 3;           // and its record; built once a LeafForm from here on
  std::array<ComPtr<ID3D12Resource>, 6> bottom_;
  std::array<ComPtr<ID3D12Resource>, 2> pieces_;  // WriteCluster's corners, this frame's and last frame's
  ComPtr<ID3D12Resource> moving_leaves_, position_pool_, scene_vertices_, cluster_sets_;  // MOVING_LEAVES' (BuildMovingLeaves)
  ComPtr<ID3D12Resource> vertices_, records_, kept_light_, sun_, fog_sky_, top_, pool_, places_, cluster_, reservoirs_, rows_, sample_ids_, duplication_map_, motion_;
  ComPtr<ID3D12Resource> positions_, previous_positions_, geo_normals_, previous_geo_normals_, guide_normals_, guide_albedo_, guide_roughness_, specular_f0_, lobe_weight_, reflection_, hit_distance_, bounce_, own_sky_;
  std::array<ComPtr<ID3D12Resource>, 3> previous_;
  std::array<ComPtr<ID3D12Resource>, 2> smoothed_;
  uint8_t lamp_kind_ = 0;
  float lamp_radius_ = 0.f;
  float sun_cone_ = 0.f;
  ComPtr<ID3D12Resource> offsets_buffer_, selection_, uv_pool_, alpha_, mask_table_, torch_list_, torch_maps_;
  ListedTorch* listed_written_ = nullptr;
  uint32_t* maps_written_ = nullptr;
  std::vector<std::array<int8_t, 2>> offsets_;
};

}  // namespace tw_rt_pt
