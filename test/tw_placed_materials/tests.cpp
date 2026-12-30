/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The materials of placed draws at a ray's hit (R-2386 step S4a), end to end: the add-on's table (rt_material_table.hpp) and texture
// pages, the bridge and the real helper (a recorder build), whose rt_hit_read pass sends the asked rays into the scene each trace built
// and gives back what a hit reads there. The truth is the processor's own: what the test bound at each draw; for a texture's colours what the
// game's own view of it reads (MakeTextures). The pixel shaders' maps
// are of two of the game's writers, read from their code: 0x05EB66BA (a rigid object's) and 0x14F490DA (a blend of textures').
// The meshes stand out of the camera's view, so what is not drawn stays. Cells:
//   draws  one mesh drawn twice in a frame, other textures and constants, two placements each, a blend of textures beside it; then
//          one draw left out, the other, both, a frame number skipped (a frame without a trace): each placement has its own draw's
//          texture words, constants, instance's words and rows, its corners are the stream output's bit for bit, its frame's values too
//          (the textures' level bias for an output of twice the render size: -2);
//          seen from below the same. Every texture has another colour in each mip, every second one an sRGB view; some slots are empty (the
//          word 0), some hold a texture no page can take (0xFFFF).
//          Fault: half (the entries' half by the frame's number).
//   kept   two houses, one a blend, drawn once, then 2,000 frames of 3,000 draws with other materials: every word of the houses as at
//          first, their colour map's texel too. The processor's instances go 5, 40, 5: a tile's and a soldier's hit never has a surface.
//          Faults: ring (the surface by its number of the first frame), half.
//   grow   the houses, then a draw of 420,000 instances: the placed room grows, the houses stay.
//   Each cell ends with its scene let go of: no placed mesh is left, and no tile may find an entry of before at its index.
//   debug  draws' scene for 300 frames under D3D12's debug layer: not one error of it in the helper's log.
//   refused         draws' scene, from REFUSED_FROM on no memory for the materials' pools: every frame is traced, every hit right before that
//                   frame and without a surface from it on, the same scene. Fault: late (the helper refuses a frame later than the test
//                   expects, as a refused trace whose hits still find entries).
//   refused_first   the same under the debug layer from the first request with materials on: its list writes to tiles never mapped.
//   refused_rays    all of draws' in each frame, from REFUSED_FROM on no memory for the rays' own pools while the materials hold some: one new
//                   scene, without materials, and it goes on.
//   refused_reset   all of draws' in each frame, ray tracing's device removed at the REMOVED_AT-th trace (RENODX_TW_TEST_REMOVAL): one new scene
//                   on a new device, without materials for good, and it goes on.
//   refused_growth  grow's under the debug layer, no memory for the materials' pools in the request before the grown room goes in.
//   refused_room         draws' scene on a card with 900 MB free: they are never made, for 896 stay free (R-2987).
//   refused_room_growth  grow's, with 520 MB from the 20th trace on (512 stay free beside growth): the rays' own room grows, the materials go.
//   refused_steps        a new mesh of 48,000 triangles in every frame, on a card with 1,000 MB left at the 30th trace: more is asked for where
//                        the corners need another heap, it is given below 896 MB, and at 512 all of them go. The new meshes' hits are held
//                        against theirs too.
//   In every refused cell the add-on is told so (Shared::rt_room), in the others never. The new battle at the end takes that word back (rt_d3d12.hpp,
//   rt_kept_frames 1), except where a failed request left the materials out (refused_rays, refused_reset).
//   told         as refused, and the add-on goes by the word as rt_core.hpp does: it sends no materials, its four shared buffers go once the helper is
//                done with the last request that named them, not before, and the helper holds none of them: nobody can open them any more.
//   told_failed  that last request fails, and no other trace follows it: the buffers go all the same. Fault: failed_untold.
//   again        refused as told until a new battle comes (NEXT_BATTLE), then there is memory: the materials are made a second time, every hit has its draw's
//                own again, the corners' words too, and a cut-out that came with that battle's first trace fades. Faults: again_corners, again_solid.
//   again_late   the memory lacks in the old battle's last trace alone: the same. Fault: again_order.
//   row_off      the row off and on again, under the debug layer: as told; then new buffers, every hit right. Fault: held_open.
//   ahead        path-traced and ray-traced bounce light and reflections in turn, without torches and with NEE-AT's, without SHaRC and with it, the row off
//                and on: the start made every program that they run (R-3403), the tests' own three (RT_HIT_READ, RT_HIT_DECODED, RT_MATERIAL_DRAWS_CHECK) are all a request makes.
//                Fault: ahead_left_out. (Own scene: it asks which programs a request makes, no light; NVIDIA's rooms have none of the game's materials.)
//   battles_full four battles one after the other on a card without room for the materials (z907 "Small cards"): refused once in each, the helper's video
//                memory (Windows' own number) after the fourth is that after the first, and no path runs a program that reads materials.
//   battles_room the same battles with room: they read them in each. The control of both words above, and nothing grows here either.
// placed_materials.exe <the game's shaders (cso)> <cell> [fault]. A fault must end in exit code 1. The faults planted in the product's code
// (the add-on's headers, the helper) are run.ps1's.

// The game's own writers (tw_rt_material/bench.hpp), a triangle each of their own words, met by a path's ray through rt_hit_decoded.hlsl:
//   decoded  each writer of the dump, 225 hits in two states of weather and instance: colour, normal, gloss, specular colour, F0 and cut as the
//            game's pixel shader draws them from the same textures, address modes and constants, tw_rt_material's bars; all 13 layouts; the
//            geometric normal and the shading one toward the ray. A writer whose corners' vectors the
//            placement turns (a unit's, grass') is met a third time, on a second copy of the mesh that stands turned beside the first. How thick a leaf is: the alpha
//            of its colour texture where a ray of its length reads 16 pixels of the camera's [NV: dx12_forest_ray_tracing 86e32b7 raytrace_utils.h:
//            52-58], each mip of another alpha, under the cut-off and over it, to .05 of a mip; whatever the rain, the fire and the fade make of the
//            alpha that cuts it, and however wide the path's cone is there.
//            All sixteen pairs of address modes. With DXR 1.2, where a hit reads once with the game's own sampler out of the heap.
//            Faults (run.ps1's, in the helper): roles, address, address_axes, corners, opacity, placement, leaf_width, leaf_reach.
//   decoded_dxr11   the same with DXR 1.1 (RENODX_TW_NO_DXR12), whose builds pick one of the static samplers. Faults: address, address_axes.
//   second   the second colour map (s_ambient_map) of a wall is read at the level of its own UV, and that mip is on the card.
//            Faults (the helper's): second_level, second_count.
//   clean_mask  the same of tiled dirt's clean mask (s_alpha_mask), the other map at the second UV. Faults (the helper's): clean_level, clean_count.
//   counted  40 s of a still view: every texture the hits read keeps its finest mip. Faults: not_counted, slice.
// The ground (rt_terrain_join.hlsli at a hit):
//   ground   tiles of ground, one of the sea's bed and two squares that are neither (a wall whose word holds a mask's bits, a masked leaf), met
//            in each of the join's twelve forms: colour, normal, gloss, reflectance and the third target as the same join gives them over the
//            add-on's own textures, the bed also as the game's own pixel shader 0x11866356 draws it; the join's own array constants name another
//            layer than the bed's; the levels let go of, sent again, new ones, a frame without the join, no draw of the bed. Then wide cones over
//            maps of 256 x 256, each mip of another brightness, on flat ground, a slope of 60 degrees and the bed, straight down and slanted: the
//            footprint is worked out here.
//            Faults: sea_as_ground, ground_constants, ground_maps, ground_kept, sea_slice, ground_slope, ground_bias, ground_mips, record_word;
//            sea_join (the add-on's).
//            Then in the campaign's fog of war (rt_shroud.hlsli), its map a ramp, rays on each of its world's four edges, inside and outside: the
//            ground as the join of tw_terrain_bake, the bed as the game's own shader too. Faults: shroud_inset, shroud_wrap; shroud_alpha,
//            shroud_constants (the add-on's).
//   shroud   things with MATERIAL_SHROUD on ground in the fog of war: as the game's own shader draws them in it; without it in a frame whose join was
//            not drawn, after one that had it; with a colour map that is not on the card once, not twice (the colour in its place is the picture's).
//            Faults: shroud_no_join, shroud_twice.
//   rock     a triangle of the rocks' own writers (the game's, the TDD mod's) over the ground's sums, by its depth draw's place in the frame and its material draw later: as the
//            same join gives it over the game's own three targets there, also where the two passes share the mesh's instances out otherwise; the
//            ground's camera stands 20 m off, where the far maps have not taken the ground over;
//            without the material draw it is the ground, without the join it has no material.
//            Faults: rock_blends, rock_normal, rock_bare, rock_front; rock_split (the add-on's).
//   curved   a bent triangle (three corners' normals) of a campaign tree, whose normal the game does not turn with the tree: it lies on its head, and
//            its shading normal turns by the side the placed normal lies on, worked out here from the corners' bytes; seen from both sides.
//            Fault: tree_front.
//   fade     what the rays' own alpha test meets of a thing that the game fades out: the share of 64 x 64 pixels that the game's own shader keeps of
//            it, also through two walls one behind the other, of the second placement of a draw, out of the view and undrawn; a leaf card's and a far
//            tree's by the pattern; with its mask, without the pattern: each ray as the game's own pixel there. Faults: fade_share, fade_opaque,
//            fade_face, fade_instance, fade_lost, fade_mask. How many of the pixels it is in that very frame: as RTX Remix picks them out of its 64
//            masks. Faults: fade_turn, fade_cycle. And where its micromaps say opaque, once they are baked (DXR 1.2: the Agility SDK's
//            D3D12\ beside the helper). Fault: fade_omms.
// The materials come while the scene stands (R-2987):
//   added    four meshes captured and 60 frames without them, then they come: each gets its corners' values beside its next draw, in a request without
//            one capture too, by another of its placements than the captured one; what is not drawn has no surface until then; two of them beside a new
//            mesh in one request; values of another size under a mesh's key are not taken; every ray meets the record it met first.
//            Faults (the helper's): added_alone, added_place, added_size.
// What moves (captured as drawn, every frame, many draws in one BLAS):
//   moving   a cart of 3 instances of 200 triangles, 60 flags of 2, a blend of textures of 2 x 130 whose constants are others in each frame, their order
//            turning, one of them left out at times, their places too; at first without one placed thing in the scene, then beside a house: each hit has its
//            own draw's material, constants and instance's words, its own corners and its instance's rows, the house its own, the soldier none.
//            Only a rigid object's hit brings rows.
//            Then a triangle of each kind of writer that moves (rigid, blend, cloth, sail, rope), one of 100 instances in two draws, of the second one
//            and in its second cluster: what a path reads of it is what it reads of a placed copy of it at the same place. The two draws of the rope,
//            whose shader has no constants, share a surface and a capture, the others' have their own.
//            Faults: moving_triangle, moving_instance, moving_order, moving_records, moving_rows, moving_rows_all, moving_frame, moving_value.
//   moving_whole   the same without Mega Geometry (RENODX_TW_NO_CLUSTERS). Fault: moving_record.
// What the game mixes into its picture (see-through layers, R-3373), streamed once more for a late request with a scene of its own:
//   layers   240 frames of three or four draws in another order each, their corners, instances' values, constants, materials another frame's in none:
//            each ray meets the triangle it is sent to, from the side that the draw's flags say, once where a blade is there twice, and finds that
//            draw's own words; two triangles of garbage are left out and hurt nobody. Under the debug layer.
//            Faults: turned (a draw's side told wrong); piece, order, constants, values, garbage (the helper's: RENODX_TW_TEST_SIGMA_FAULT).
//   layers_refused   for 30 frames numbers that do not fit, then a scene too large, then handles of nothing, 30 good frames between: no answer, one
//            line each reason in the log, and every hit right again.
//   layers_room      the card has no room for that scene: never an answer, one line. layers_make: its buffers are not made; layers_handles: the add-on's
//            do not open: the same, a line of its own.
//   layers_order     the next frame's draws are streamed and asked behind it before a frame's answer is looked at: it is that frame's in every hit. (That
//            the game's card waits before it writes the buffers again is Request's: nothing is owed behind a late request, dlaa_bridge.hpp deferred.)
//   layers_still     240 frames of the same draws under other frame numbers: the same hits in each. The fault `cull` leaves a draw out every fourth frame.
//   layers_plates, layers_tree, layers_lists: what their rays answer (layer_rays.hpp).
// As addon.cpp: without it the bridge makes no mapping for the materials.
#define TWATTILA_HIT_MATERIALS

#include "../no_dialogs.hpp"

#include <DirectXPackedVector.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_helper_log.hpp"
#include "../tw_ssr_shared.hpp"

#include "src/games/twattila/dlaa_bridge.hpp"
#include "src/games/twattila/dlaa_helper/rt_hit_read.hpp"
#include "src/games/twattila/hit_texture_writes.hpp"
#include "src/games/twattila/kept_casters.hpp"
#include "src/games/twattila/rt_material_table.hpp"

#include "../tw_rt_material/bench.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "TW placed materials test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {
namespace bridge_api = twattila::dlaa_bridge;
namespace hit = twattila::hit_textures;
namespace material = twattila::rt_material;
namespace helper = twattila::dlaa_helper;
using Microsoft::WRL::ComPtr;

constexpr uint32_t WIDTH = 640;
constexpr uint32_t HEIGHT = 360;
constexpr uint32_t RIGID_WRITER = 0x05EB66BA;
constexpr uint32_t BLEND_WRITER = 0x14F490DA;
constexpr uint32_t VALUES_SHADER = 1;  // the name of ours in the table's list
constexpr uint32_t SHARED_TEXTURES = 48;
constexpr uint32_t OWN_TEXTURES = 12;  // the houses' alone, while their draws' seeds are under OWN_SEEDS: only the walk holds them
constexpr uint32_t TEXTURES = SHARED_TEXTURES + OWN_TEXTURES;
constexpr uint32_t TEXTURE_SIDE = 64;
constexpr uint32_t TEXTURE_MIPS = 7;
constexpr uint32_t EMPTY_SLOT = UINT32_MAX;       // in place of a texture's index: the game binds nothing
constexpr uint32_t NO_PAGE = EMPTY_SLOT - 1;  // a texture of a format the pages do not take
constexpr uint32_t OWN_SEEDS = 4;
constexpr uint32_t CONSTANT_SETS = 64;
constexpr uint32_t CONSTANT_WORDS = 1024;
constexpr uint32_t CORNERS = 24;  // a mesh: 2 x 2 squares of two triangles
constexpr uint32_t TILES = 40;
constexpr uint32_t REFUSED_FROM = 1300;  // past the frames until the helper traces
constexpr uint32_t NEXT_BATTLE = 1500;   // cells again and again_late
constexpr uint32_t REMOVED_AT = 60;      // the helper counts its traces from the first one it could run
constexpr uint32_t TEXELS_BY = 60;  // frames until every texture must be there

[[noreturn]] void End(const std::string& what, HRESULT result = S_OK) {
  std::printf("FAIL: %s (0x%08lX)\n", what.c_str(), static_cast<unsigned long>(result));
  std::fflush(stdout);
  std::_Exit(3);
}
void Check(HRESULT result, const char* what) {
  if (FAILED(result)) End(what, result);
}
uint32_t Noise(uint32_t seed) {
  seed ^= seed >> 16;
  seed *= 0x7FEB352Du;
  seed ^= seed >> 15;
  seed *= 0x846CA68Bu;
  return seed ^ (seed >> 16);
}

using Rows = std::array<std::array<float, 4>, 3>;
using InstanceWords = std::array<std::array<uint32_t, 4>, 4>;

Rows PlaceAt(float x, float z, float turn) {
  const float c = std::cos(turn) * 1.25f;
  const float s = std::sin(turn) * 1.25f;
  return {{{c, 0.f, s, x}, {0.f, 1.25f, 0.f, 2.f}, {-s, 0.f, c, z}}};
}

// A mesh of one triangle that a writer of the game's draws (cells decoded, counted), the writer's resources bound by the caller.
struct Given {
  uint32_t hash = 0;
  material::Layout layout = {};
  std::array<std::array<uint32_t, material::VERTEX_WORDS>, 3> corners = {};
  std::array<std::array<float, 3>, 3> places = {};  // the mesh's own space
  bool is_rock = false;
  // Its opacity mask (dlaa_bridge.h RT_MASK_*; 0: none), kept from an alpha of a half on, and where each corner reads it: U and V as two halves.
  uint32_t mask = 0;
  std::array<uint32_t, 3> mask_uvs = {};
};

struct Mesh {
  uint64_t key = 0;
  bool blend = false;
  uint32_t seed = 0;
  bool captured = false;
  bool has_values = false;  // its corners' values went with it, or beside a draw since (Scene::Trace)
  material::Surfaces::Held held;
  const Given* given = nullptr;
  uint32_t corners = CORNERS;  // more: small triangles beside the squares, that no ray meets
  std::array<std::array<uint32_t, 8>, CORNERS> words = {};  // as the stream output gave them
};
struct Copy {
  Rows rows = {};
  InstanceWords words = {};
};
struct Draw {
  Mesh* mesh = nullptr;
  uint32_t textures = 0;   // a seed: which one each slot has
  uint32_t constants = 0;  // which set
  std::vector<Copy> copies;
};
// What a hit on a copy must read.
struct Expected {
  std::string name;
  const Mesh* mesh = nullptr;
  Copy copy;
  uint32_t triangle = 0;
  bool surface = false;
  bridge_api::RtMaterial record;
  uint32_t flags = 0;
  std::array<uint32_t, 24> constants = {};
  std::array<uint32_t, 104> blend = {};
  std::array<uint32_t, 104> blend_known = {};  // the words the game's shader has
  uint32_t colour_map = EMPTY_SLOT;  // the texture's index
  uint32_t ring = 0;  // its surface's number in its frame + 1
};

// A draw of what moves: its instances' corners one behind the other, in the world.
struct Moving {
  uint64_t key = 0;
  uint32_t instance_corners = 0;
  std::vector<std::array<float, 3>> places;
  std::vector<std::array<uint32_t, material::VERTEX_WORDS>> corners;
  std::vector<Copy> copies;       // the instances' words and rows
  bool has_rows = true;           // its vertex shader's: without them no instance's words
  std::optional<Draw> draw;       // what it binds, `mesh`: whether a blend; not set: the caller has bound `writer`'s
  uint32_t writer = 0;
  material::Layout layout = {};
  bool told = false;  // its capture tells the triangles of a thing (RtCapture::instances): clusters of its own for each
};

// A draw of the see-through layers.
struct Layer {
  Moving thing;
  uint32_t flags = 0;  // dlaa_bridge.h RT_LAYER_*
  std::function<void()> bind;  // binds what the draw of `thing.writer` has, where `thing.draw` is not set
};

struct Program {
  material::Map map;
  std::vector<uint8_t> code;
};

class Scene {
 public:
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  material::Surfaces surfaces;
  uint32_t frame = 1000;
  uint32_t kept_frames = twattila::kept_casters::KEPT_FOREVER;
  bool grass_whole = false;  // the caller has set Grass Height Distance
  std::optional<std::vector<UINT>> rock_materials;  // the instances of the rocks' material draws; not set: one for each depth draw, as many
  uint32_t sea_tile = TILES;             // the tile that is the sea's bed; before the first trace
  uint32_t steep_tile = TILES;           // the tile that rises by STEEP a metre along x; before the first trace
  bool keeps_undrawn = true;             // false: what the trace before drew and this one does not is gone at once (kept_frames 1 keeps it for one trace more)
  bool micromaps = false;                // Opacity Micromaps are on
  bool asks_materials = true;            // false: this trace is one without them (the row off, the helper's word)
  bool shows_leaf = false;               // a masked leaf's square at x 904, and mask words with every bit of how a mask is read
  static constexpr float STEEP = 1.7320508f;
  bool soldier = true;                   // false: a frame without one capture where nothing is new
  const Mesh* without_values = nullptr;  // its draws have no surface at a hit: the caller has seen to it that the helper has no values of it
  std::vector<Moving> moving;            // the next traces'
  std::vector<bridge_api::RtLight> torches;  // the next traces', for Path-Traced Torch Light
  std::function<void()> before_request;  // right before each trace's request
  std::function<void()> behind_trace;    // while the frame's table still stands
  bool layers = false;                   // the add-on was started with the see-through layers' rays; before Open
  bool late_bounce = false;              // the add-on was started with the bounced light on what is drawn late
  uint32_t layer_cap = 4;                // the most see-through layers of a pixel
  std::array<float, 16> layer_unproject = {};  // TraceLayers' camera (LateRequest::inverse_view_projection)
  std::array<float, 4> eye = {};         // the place that the frame's places are from; w 0: the map's origin
  std::array<float, 16> view_projection = VIEW_PROJECTION;
  uint32_t values_shift = 0;             // onto the number of the table's buffers: a table made anew
  bool sends_materials = true;           // false: this trace names none, the table keeps its buffers (the row off for one frame)
  bool traces_light = false;             // before Open: the set has the bounce light's, the reflections' and the torches' textures, each trace names an eye

  void Open(const std::filesystem::path& shaders) {
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter1> adapter;
    Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "factory");
    Check(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)), "adapter");
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    Check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11 device");

    mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(helper::HitReadBlock), READ_NAME.c_str());
    read_ = static_cast<helper::HitReadBlock*>(mapping_ != nullptr ? MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, 0) : nullptr);
    if (read_ == nullptr) End("the rays' mapping");
    SetEnvironmentVariableW(L"RENODX_TW_TEST_HIT_READ", READ_NAME.c_str());
    if (layers) {
      const std::wstring name = READ_NAME + L"_layers";
      const HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(helper::HitReadBlock), name.c_str());
      layer_read_ = static_cast<helper::HitReadBlock*>(mapping != nullptr ? MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0) : nullptr);
      if (layer_read_ == nullptr) End("the layers' rays' mapping");
      SetEnvironmentVariableW(L"RENODX_TW_TEST_LAYER_READ", name.c_str());
    }

    for (const auto& [hash, model] : {std::pair{RIGID_WRITER, "ps_4_1"}, std::pair{BLEND_WRITER, "ps_4_0"}}) {
      Program& program = programs_[hash == BLEND_WRITER ? 1 : 0];
      std::ifstream file(shaders / std::format("0x{:08X}.{}.cso", hash, model), std::ios::binary);
      program.code.assign(std::istreambuf_iterator<char>(file), {});
      const auto reflection = twattila::dxbc::ReadReflection(program.code);
      const auto family = material::FamilyOf(hash);
      if (!reflection || !family) End(std::format("the game's shader 0x{:08X} is not there", hash));
      program.map = material::ReadMap(*reflection, *family, material::FormOf(hash));
      material::internal::maps.insert_or_assign(hash, program.map);
    }

    constexpr char CORNER_SHADER[] =
        "StructuredBuffer<uint4> given : register(t0); void main(uint id : SV_VertexID, out float4 world : TEXCOORD0, out uint4 low : RT_VALUES0, out uint4 high : RT_VALUES1) {"
        " world = asfloat(given[id * 3]); low = given[id * 3 + 1]; high = given[id * 3 + 2]; }";
    constexpr char ROWS_SHADER[] =
        "StructuredBuffer<uint4> given : register(t0); void main(uint id : SV_VertexID, out float4 rows[4] : TEXCOORD0, out uint4 values[4] : RT_VALUES0) {"
        " for (uint i = 0; i < 4; ++i) { rows[i] = 0.f; values[i] = given[id * 4 + i]; } }";
    constexpr char LAYOUT_SHADER[] = "float4 main(float4 position : POSITION) : SV_Position { return position; }";
    corner_code_ = Compile(CORNER_SHADER, "vs_5_0");
    rows_code_ = Compile(ROWS_SHADER, "vs_5_0");
    const ComPtr<ID3DBlob> layout_code = Compile(LAYOUT_SHADER, "vs_5_0");
    constexpr D3D11_INPUT_ELEMENT_DESC ELEMENT = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
    Check(device->CreateInputLayout(&ELEMENT, 1, layout_code->GetBufferPointer(), layout_code->GetBufferSize(), &layout_), "input layout");
    material::internal::exact_layouts.insert_or_assign(layout_.Get(), ~0u);
    const auto bytes = [](const ComPtr<ID3DBlob>& blob) { return std::span(static_cast<const uint8_t*>(blob->GetBufferPointer()), blob->GetBufferSize()); };
    values_[0] = {.hash = VALUES_SHADER, .layout = material::Layout::RIGID, .capture = bytes(corner_code_), .rows = bytes(rows_code_)};
    surfaces.row = 1.f;
    surfaces.Install(values_, __rt_surface_constants, layers);

    MakeTextures();
    for (uint32_t set = 0; set < CONSTANT_SETS; ++set) {
      auto& words = constant_words_.emplace_back(CONSTANT_WORDS);
      // One in four is 0: the three switches are on and off, each by itself.
      for (uint32_t word = 0; word < CONSTANT_WORDS; ++word) {
        const uint32_t noise = Noise((set * CONSTANT_WORDS) + word + 77u);
        words[word] = ((noise >> 10) & 3u) == 0u ? 0u : std::bit_cast<uint32_t>(static_cast<float>(noise & 1023u) / 256.f);
      }
      constants_.push_back(MakeBuffer(words.data(), CONSTANT_WORDS * 4, D3D11_BIND_CONSTANT_BUFFER, 0));
    }
    constexpr std::array<D3D11_TEXTURE_ADDRESS_MODE, 4> MODES = {D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_MIRROR, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_BORDER};
    for (uint32_t index = 0; index < samplers_.size(); ++index) {
      const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = MODES[index % 4], .AddressV = MODES[(index / 4) % 4], .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = 100.f};
      Check(device->CreateSamplerState(&desc, &samplers_[index]), "sampler");
    }

    bridge_api::fill_trace.store([] { hit::pages.Fill(); });
    constexpr DWORD READY_MS = 300000;  // as tw_mask_rays: against a hang only, its pipelines take minutes on a full PC. So counted from the last program made:
                                        // without DXR 1.2 the driver had 45 of 230 new ones done after 300 s beside a full chain (12-30)
    bridge_api::first_answer_ms = READY_MS;
    if (!Prepare()) End("the bridge");
    auto& bridge = bridge_api::bridge;
    uint32_t made = 0;
    ULONGLONG until = GetTickCount64() + READY_MS;
    for (; std::atomic_ref(bridge.shared->ready).load() != bridge_api::READY_WARMED; Sleep(20)) {
      if (WaitForSingleObject(bridge.process, 0) != WAIT_TIMEOUT) End("the helper ended before it was ready");
      if (GetTickCount64() <= until) continue;
      // The helper's own count, a line every 10 s (dlaa_helper/main.cpp say_scene_making).
      const std::string log = tw_test::ReadHelperLog();
      const size_t line = log.rfind("still being made after ");
      uint32_t now = 0;
      if (line != std::string::npos) std::sscanf(log.c_str() + line, "still being made after %*u s (%u of", &now);
      if (now <= made) End(std::format("the helper was not ready, and in {} s it made no program more than {}", READY_MS / 1000, now));
      made = now;
      until = GetTickCount64() + READY_MS;
    }
    if (!UseSet()) End("the bridge's set");
  }

  bool Prepare() const {
    return bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, true, DXGI_FORMAT_UNKNOWN, traces_light, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0u, false,
                               {.torch_di = traces_light, .late_light = layers, .late_bounce = late_bounce, .see_through = layers});
  }
  // As the add-on in each frame: a GPU reset leaves the set's fence at all ones, and the bridge makes a new set, empty. False: not yet.
  bool UseSet() {
    if (!Prepare()) return false;
    auto& bridge = bridge_api::bridge;
    if (filled_ == bridge.rt_positions.texture) return true;
    filled_ = bridge.rt_positions.texture;
    // The ground under the camera at the world's middle, which looks down on it: what is hundreds of metres off is out of its view.
    std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) positions[(size_t{y} * WIDTH) + x] = {(static_cast<float>(x) + 0.5f) * PIXEL, 0.f, (static_cast<float>(y) + 0.5f) * PIXEL, 5.f};
    }
    const std::array<std::array<float, 4>, 2> sun = {{{0.f, 1.f, 0.f, 1.f}, {MIDDLE[0], EYE_HEIGHT, MIDDLE[1], 1.f}}};
    context->UpdateSubresource(bridge.rt_positions.texture.Get(), 0, nullptr, positions.data(), WIDTH * 16, 0);
    const D3D11_BOX sun_box = {0, 0, 0, 2, 1, 1};
    context->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, &sun_box, sun.data(), 32, 0);
    return true;
  }

  // One traced frame: `draws` placed (their meshes captured with their first draw), `tiles` tiles of ground, a soldier. False: not traced.
  bool Trace(std::span<const Draw> draws, uint32_t tiles) {
    if (!UseSet()) return false;
    bool fresh = false;
    const float grass_fade = (frame % 2 == 0 ? -0.5f : 0.f);
    if (!grass_whole) {
      surfaces.grass_fade = grass_fade;
    }
    const float leaf_light = (frame % 2 == 0 ? 0.38f : 0.f);
    surfaces.leaf_light = leaf_light;
    if (surfaces.Begin(device.Get(), asks_materials, false, !asks_materials, &fresh) != asks_materials) End("the table does not take the frame");
    std::vector<std::array<float, 4>> vertices;
    std::vector<bridge_api::RtCapture> captures;
    std::vector<bridge_api::RtPlacement> placements;
    std::vector<uint64_t> drawn;
    std::vector<std::array<uint32_t, 4>> instance_words;
    std::vector<std::array<uint32_t, 4>> corner_words;
    std::vector<Mesh*> new_meshes;
    expected_.clear();
    context->IASetInputLayout(layout_.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    const auto square = [&](float x, float y, float z, float side) {
      for (const auto& [u, v] : {std::pair{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}}) vertices.push_back({x + (u * side), y, z + (v * side), 0.f});
    };
    for (uint32_t tile = 0; tile < TILES; ++tile) {
      if (!tiles_captured_) {
        captures.push_back({.key = 5000 + tile, .first_vertex = static_cast<uint32_t>(vertices.size()), .vertex_count = 6,
                            .flags = bridge_api::RT_TERRAIN | (tile == sea_tile ? bridge_api::RT_SEA_FLOOR : 0u)});
        square(1000.f + (3.f * static_cast<float>(tile)), 0.f, 0.f, 2.f);
        if (tile == steep_tile) {
          for (auto& vertex : std::span(vertices).last(6)) vertex[1] = STEEP * (vertex[0] - (1000.f + (3.f * static_cast<float>(tile))));
        }
      }
      if (tile < tiles) drawn.push_back(5000 + tile);
    }
    if (soldier) {
      captures.push_back({.key = 4000, .first_vertex = static_cast<uint32_t>(vertices.size()), .vertex_count = 6, .flags = bridge_api::RT_DYNAMIC});
      square(900.f, 0.f, 0.f, 2.f);
      drawn.push_back(4000);
    }
    // The wall names no mask, but its word has the bits: rt_d3d12.hpp RecordWord must leave them out, they are the ground's marks there.
    std::vector<uint32_t> slices(captures.size());
    if (shows_leaf) {
      constexpr uint32_t ALL_READ_BITS = bridge_api::RT_MASK_REWRITTEN - (1u << bridge_api::RT_MASK_CHANNEL_SHIFT);
      slices.back() = ALL_READ_BITS;
      captures.push_back({.key = 4001, .first_vertex = static_cast<uint32_t>(vertices.size()), .vertex_count = 6, .flags = bridge_api::RT_DYNAMIC | bridge_api::RT_FOLIAGE});
      slices.push_back(ALL_READ_BITS);
      square(904.f, 0.f, 0.f, 2.f);
      drawn.push_back(4001);
    }
    std::vector<float> cutoffs(captures.size());
    surfaces.capture_surfaces.assign(captures.size(), 0u);
    surfaces.capture_values.assign(captures.size(), bridge_api::RT_NO_CORNERS);

    uint32_t copies = 0;
    for (const Draw& draw : draws) copies += static_cast<uint32_t>(draw.copies.size());
    if (!surfaces.InstancesFit(copies)) End("no room for the instances' values");
    uint32_t first_instance = surfaces.TakeInstances(copies);
    std::vector<UINT> rock_instances;
    for (const Draw& draw : draws) {
      Program& program = programs_[draw.mesh->blend ? 1 : 0];
      const Given* const given = draw.mesh->given;
      const bool is_masked = given != nullptr && given->mask != 0;
      Expected expected = (given != nullptr ? Expected{.mesh = draw.mesh} : Bind(draw, program));
      material::Surfaces::Draw taken = {};
      const bool is_rock = given != nullptr && given->is_rock;
      if (!asks_materials) {
        // Placed as it stands.
      } else if (is_rock) {
        // As rt_core.hpp's depth draw.
        rock_instances.push_back(static_cast<UINT>(draw.copies.size()));
        taken = surfaces.ReserveRock({.count = 3, .instances = rock_instances.back()}, draw.mesh->key, given->layout);
      } else if (given != nullptr) {
        taken = surfaces.Take(context.Get(), given->hash, given->layout);
      } else {
        taken = surfaces.Take(context.Get(), draw.mesh->blend ? BLEND_WRITER : RIGID_WRITER, draw.mesh->blend ? material::Layout::BLEND : material::Layout::RIGID);
      }
      if (asks_materials && taken.number == 0) End("a draw got no surface");
      taken.first_instance = first_instance;
      first_instance += static_cast<uint32_t>(draw.copies.size());
      expected.ring = taken.number;
      expected.surface = asks_materials && draw.mesh != without_values;
      if (asks_materials && !is_rock) {
        if (!surfaces.Hold(&draw.mesh->held, taken.material)) End("a texture is gone");
        surfaces.WriteConstants(context.Get(), taken);
      }
      if (given == nullptr && !frame_values_known_) {
        frame_values_known_ = true;
        const auto value = [&](material::Constant constant, uint32_t word) {
          const auto& [slot, offset] = program.map.constants[static_cast<size_t>(constant)];
          return slot == material::NO_SLOT ? 0.f : std::bit_cast<float>(constant_words_[(draw.constants + slot) % CONSTANT_SETS][(offset / 4u) + word]);
        };
        frame_value_known_ = {};
        const auto note = [&](material::Constant constant, uint32_t word, uint32_t words) {
          for (uint32_t index = 0; index < words; ++index) {
            frame_values_[word + index] = value(constant, index);
            frame_value_known_[word + index] = program.map.constants[static_cast<size_t>(constant)].slot != material::NO_SLOT;
          }
        };
        for (const auto& [constant, word, words] : material::FRAME_CONSTANTS) note(constant, word, words);
        // Grass Height Distance at 200 % and 100 % in turn: the word is this frame's, also where it is 0.
        frame_values_[bridge_api::RT_FRAME_GRASS_FADE] = grass_fade;
        frame_value_known_[bridge_api::RT_FRAME_GRASS_FADE] = true;
        frame_values_[bridge_api::RT_FRAME_LEAF_LIGHT] = leaf_light;
        frame_value_known_[bridge_api::RT_FRAME_LEAF_LIGHT] = true;
      }

      const auto first_row = [&] {
        const auto at = static_cast<uint32_t>(vertices.size());
        for (const Copy& copy : draw.copies) {
          vertices.insert(vertices.end(), copy.rows.begin(), copy.rows.end());
          vertices.push_back({});
        }
        return at;
      };
      const uint32_t corners = (given != nullptr ? 3u : draw.mesh->corners);
      if (asks_materials && draw.mesh->captured && !draw.mesh->has_values) {
        // As rt_core.hpp's draw of a mesh that stands without its corners' values.
        if (!surfaces.AddedFit(corners)) End("no room for the added corners");
        surfaces.added_corners.push_back({.key = draw.mesh->key, .first_corner = surfaces.TakeCorners(corners), .triangles = corners / 3});
        for (uint32_t corner = 0; corner < corners; ++corner) {
          corner_words.push_back({});
          for (uint32_t half = 0; half < 2; ++half) {
            if (given == nullptr) {
              corner_words.push_back(CornerWords(*draw.mesh, corner, half));
              continue;
            }
            const auto& words = given->corners[corner];
            corner_words.push_back({words[half * 4], words[(half * 4) + 1], words[(half * 4) + 2], words[(half * 4) + 3]});
          }
        }
        new_meshes.push_back(draw.mesh);
        draw.mesh->has_values = true;
      }
      if (!draw.mesh->captured) {
        draw.mesh->captured = true;
        draw.mesh->has_values = asks_materials;
        if (!surfaces.CornersFit(corners)) End("no room for the corners");
        captures.push_back({.key = draw.mesh->key, .first_vertex = static_cast<uint32_t>(vertices.size()), .vertex_count = corners,
                            .flags = bridge_api::RT_INSTANCED | (is_masked ? bridge_api::RT_FOLIAGE : 0u), .instances = static_cast<uint32_t>(draw.copies.size())});
        slices.resize(captures.size());
        cutoffs.resize(captures.size());
        if (is_masked) {
          slices.back() = given->mask;
          cutoffs.back() = 0.5f;
        }
        surfaces.capture_surfaces.push_back(taken.Word());
        surfaces.capture_values.push_back(asks_materials ? surfaces.TakeCorners(corners) : bridge_api::RT_NO_CORNERS);
        for (uint32_t corner = 0; corner < corners; ++corner) {
          const std::array<float, 3> place = (given != nullptr ? given->places[corner] : CornerOf(corner));
          std::array<float, 4> world = {};
          for (uint32_t row = 0; row < 3; ++row) {
            const auto& rows = draw.copies[0].rows[row];
            world[row] = (rows[0] * place[0]) + (rows[1] * place[1]) + (rows[2] * place[2]) + rows[3];
          }
          if (is_masked) world[3] = std::bit_cast<float>(given->mask_uvs[corner]);
          vertices.push_back(world);
          corner_words.push_back(std::bit_cast<std::array<uint32_t, 4>>(world));
          for (uint32_t half = 0; half < 2; ++half) {
            std::array<uint32_t, 4> words = {};
            for (uint32_t word = 0; word < 4 && given != nullptr; ++word) words[word] = given->corners[corner][(half * 4) + word];
            corner_words.push_back(given == nullptr ? CornerWords(*draw.mesh, corner, half) : words);
          }
        }
        new_meshes.push_back(draw.mesh);
        first_row();
      } else {
        placements.push_back({.key = draw.mesh->key, .first_vertex = first_row(), .instances = static_cast<uint32_t>(draw.copies.size()), .surface = taken.Word()});
      }
      drawn.push_back(draw.mesh->key);
      for (const Copy& copy : draw.copies) {
        instance_words.insert(instance_words.end(), copy.words.begin(), copy.words.end());
      }
      expected_.push_back(std::move(expected));
    }
    // As rt_core.hpp's FillRock: the rocks of a frame are one mesh's.
    for (const UINT instances : rock_materials.value_or(rock_instances)) {
      const twattila::rt_terrain::RockKey key = {.count = 3, .instances = instances};
      Mesh* const mesh = draws.front().mesh;
      uint32_t material = 0;
      const auto meshes = (surfaces.HasRock(key) ? surfaces.FillRock(context.Get(), mesh->given->hash, key, &material) : std::vector<uint64_t>{});
      if (std::ranges::any_of(meshes, [&](uint64_t filled) { return filled != mesh->key; })) End("the rock's material went to another mesh");
      if (!meshes.empty() && !surfaces.Hold(&mesh->held, material)) End("a texture is gone");
    }
    if (!rock_materials && !rock_instances.empty() && surfaces.HasRock({.count = 3})) End("a rock has no material though its material draw came");
    struct MovingWords {
      uint32_t first = 0;  // where the add-on's ring lays them (rt_moving_values.hpp)
      std::vector<std::array<uint32_t, 4>> words;
    };
    std::vector<MovingWords> moving_words;  // a draw's each
    moving_expected_.clear();
    for (const Moving& thing : moving) {
      const bool blend = thing.draw && thing.draw->mesh->blend;
      const uint32_t writer = (thing.draw ? (blend ? BLEND_WRITER : RIGID_WRITER) : thing.writer);
      const material::Layout layout = (thing.draw ? (blend ? material::Layout::BLEND : material::Layout::RIGID) : thing.layout);
      Expected& expected = moving_expected_.emplace_back(thing.draw ? Bind(*thing.draw, programs_[blend ? 1 : 0]) : Expected{});
      expected.surface = true;
      const auto corners = static_cast<uint32_t>(thing.corners.size());
      const auto instances = static_cast<uint32_t>(thing.copies.size());
      const auto& shaders = *surfaces.ShadersOf(VALUES_SHADER);
      const auto look = surfaces.LookOf(context.Get(), writer, layout);
      const bool goes_on = surfaces.MovingGoesOn(look, shaders, corners, thing.instance_corners, captures);
      if (!surfaces.MovingFits(writer, shaders, corners, instances, captures.size(), goes_on)) End("a moving draw does not fit");
      auto taken = surfaces.TakeMoving(look, corners, thing.instance_corners, goes_on);
      if (goes_on) {
        captures.back().vertex_count += corners;
      } else {
        captures.push_back({.key = thing.key, .first_vertex = static_cast<uint32_t>(vertices.size()), .vertex_count = corners, .flags = bridge_api::RT_DYNAMIC,
                            .instances = (thing.told ? thing.instance_corners / 3 : 0u)});
        slices.resize(captures.size());
        cutoffs.resize(captures.size());
        drawn.push_back(thing.key);
      }
      for (const auto& [x, y, z] : thing.places) vertices.push_back({x, y, z, 1.f});
      if (thing.has_rows) {
        taken.first_instance = surfaces.TakeInstances(instances);
        for (const Copy& copy : thing.copies) {
          instance_words.insert(instance_words.end(), copy.words.begin(), copy.words.end());
          if (layout == material::Layout::RIGID) {
            vertices.insert(vertices.end(), copy.rows.begin(), copy.rows.end());
            vertices.push_back({});
          }
        }
      }
      if (!goes_on) {
        surfaces.capture_surfaces.push_back(taken.number);
        surfaces.capture_values.push_back(thing.has_rows ? taken.first_instance : bridge_api::RT_NO_CORNERS);
      }
      surfaces.WriteConstants(context.Get(), taken);
      auto& own = moving_words.emplace_back(MovingWords{.first = taken.first_value}).words;
      for (const auto& words : thing.corners) {
        own.push_back({});
        for (size_t half = 0; half < 2; ++half) own.push_back({words[half * 4], words[(half * 4) + 1], words[(half * 4) + 2], words[(half * 4) + 3]});
      }
    }
    for (const auto& [first, words] : moving_words) {
      Give(words);
      Stream(surfaces.ShadersOf(VALUES_SHADER)->capture, surfaces.MovingValues(), static_cast<UINT>(words.size() / 3), 16, nullptr, first * bridge_api::RT_VERTEX_VALUE_BYTES);
    }
    // Without materials the table has no buffers yet, and nothing asks for the words.
    if (asks_materials && !corner_words.empty()) StreamCorners(corner_words, new_meshes);
    if (asks_materials && !instance_words.empty()) StreamInstances(instance_words);

    vertices.resize((vertices.size() + bridge_api::RT_TRANSFER_WIDTH - 1) / bridge_api::RT_TRANSFER_WIDTH * bridge_api::RT_TRANSFER_WIDTH);
    const D3D11_BOX box = {0, 0, 0, bridge_api::RT_TRANSFER_WIDTH, static_cast<UINT>(vertices.size() / bridge_api::RT_TRANSFER_WIDTH), 1};
    context->UpdateSubresource(bridge_api::bridge.rt_vertices.texture.Get(), 0, &box, vertices.data(), bridge_api::RT_TRANSFER_WIDTH * 16, 0);
    if (before_request) before_request();
    hit::pages.Write(context.Get());
    bridge_api::bridge.shared->output_width = WIDTH * 2;
    bridge_api::bridge.shared->output_height = HEIGHT * 2;
    std::ranges::sort(drawn);
    const auto repeated = std::ranges::unique(drawn);
    drawn.erase(repeated.begin(), repeated.end());
    std::vector<std::array<float, 4>> lights;
    std::vector<std::array<float, 4>> light_colours;
    for (const auto& torch : torches) {
      lights.push_back({torch.place[0], torch.place[1], torch.place[2], torch.reach});
      light_colours.push_back({torch.colour[0], torch.colour[1], torch.colour[2], 1.f});
    }
    bridge_api::MaterialRequest materials;
    if (sends_materials) {
      materials = surfaces.Request();
      materials.values_generation += values_shift;
    }
    const bool traced = bridge_api::TraceScene(context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS | bridge_api::RT_DETAILS | bridge_api::RT_DRAWN_PLACED | (micromaps ? bridge_api::RT_MICROMAPS : 0u)
                                                                        | (torches.empty() ? 0u : bridge_api::RT_LOCAL_LIGHTS)
                                                                        | (keeps_undrawn ? 0u : bridge_api::RT_NO_KEPT),
                                                               .kept_frames = kept_frames,
                                                               .frame = frame,
                                                               .width = WIDTH,
                                                               .height = HEIGHT,
                                                               .captures = captures,
                                                               .slices = slices,
                                                               .cutoffs = cutoffs,
                                                               .drawn = drawn,
                                                               .lights = lights,
                                                               .light_colours = light_colours,
                                                               .view_projection = view_projection,
                                                               .eye = (eye[3] != 0.f || !traces_light) ? eye : Eye(),
                                                               .placements = placements,
                                                               .di_flags = (torches.empty() ? 0u : bridge_api::RT_DI_LIGHTS),
                                                               .all_lights = torches,
                                                               .middle_grey = 0.18f,
                                                               .materials = materials});
    if (bridge_api::bridge.failed) End(bridge_api::bridge.status);
    if (traced && behind_trace) behind_trace();
    surfaces.EndFrame();
    hit::pages.Present();
    frame_values_known_ = false;
    tiles_captured_ = tiles_captured_ || traced;
    return traced;
  }

  // A light request without its trace's eye is refused (rt_d3d12.hpp Paths, kept_eyes_).
  static constexpr std::array<float, 4> Eye() { return {EYE[0], EYE[1], EYE[2], 1.f}; }
  // A new scene in the helper has no mesh.
  void CaptureTilesAgain() { tiles_captured_ = false; }
  // The helper's first traces, of the scene without a placed mesh.
  void WaitForTraces() {
    for (uint32_t tries = 0; !Trace({}, 5); ++tries, ++frame) {
      if (tries == 200) End("the helper traces nothing");
      Sleep(20);
    }
    ++frame;
  }

  // The last Trace's draws.
  [[nodiscard]] const std::vector<Expected>& Drawn() const { return expected_; }
  // And its `moving`'s.
  [[nodiscard]] const std::vector<Expected>& Moved() const { return moving_expected_; }

  // The frame's rays: before Trace.
  void Ask(std::span<const helper::HitReadRay> rays, uint32_t planted, bool decoded = false) {
    std::ranges::copy(rays, read_->rays.begin());
    if (traces_light) {  // the helper's scene then stands around the eye
      for (auto& ray : std::span(read_->rays).first(rays.size())) {
        for (size_t axis = 0; axis < 3; ++axis) ray.origin[axis] -= EYE[axis];
      }
    }
    read_->ray_count = static_cast<uint32_t>(rays.size());
    read_->planted = planted;
    read_->decoded = decoded ? 1u : 0u;
    std::atomic_ref(read_->asked_frame).store(frame, std::memory_order_release);
  }
  std::span<const helper::HitReadAnswer> Answers(size_t count) {
    for (const ULONGLONG until = GetTickCount64() + 30000; std::atomic_ref(read_->answered_frame).load(std::memory_order_acquire) != frame; Sleep(0)) {
      if (GetTickCount64() > until) End(std::format("no answer to frame {}'s rays: {}", frame, bridge_api::bridge.shared->rt_status));
    }
    return {read_->answers.data(), count};
  }
  std::vector<helper::HitReadDecoded> Decoded(size_t count) {
    std::vector<helper::HitReadDecoded> answers(count);
    std::memcpy(answers.data(), Answers(count).data(), count * sizeof(helper::HitReadDecoded));
    return answers;
  }
  // Whether the last Trace was recorded (its answer to the bridge may still be the one before's).
  [[nodiscard]] bool Answered() const {
    const ULONGLONG until = GetTickCount64() + 2000;
    while (std::atomic_ref(read_->answered_frame).load(std::memory_order_acquire) != frame) {
      if (GetTickCount64() > until) return false;
      Sleep(0);
    }
    return true;
  }
  [[nodiscard]] uint32_t RingFirst() const { return read_->ring_first; }

  // The see-through layers' draws of this frame, as see_through_capture.hpp streams the game's (test/tw_captured_materials has that), and the request
  // that asks their light; `change`: what the helper is told otherwise.
  void TraceLayers(std::span<const Layer> drawn, const std::function<void(bridge_api::LayerScene*, std::vector<bridge_api::RtLayerDraw>*)>& change) {
    if (!layer_values_) {
      layer_corners_ = MakeShared(16, &layer_handles_[0]);
      layer_values_ = MakeShared(bridge_api::RT_VERTEX_VALUE_BYTES, &layer_handles_[1]);
    }
    std::vector<bridge_api::RtLayerDraw> draws;
    std::vector<bridge_api::RtSurface> own;
    std::vector<std::array<uint32_t, 4>> words;
    std::vector<std::array<uint32_t, 4>> values;
    layer_expected_.clear();
    uint32_t corners = 0;
    for (const auto& [thing, flags, bind] : drawn) {
      if (bind) bind();
      context->IASetInputLayout(layout_.Get());  // its exact inputs, as Trace's
      Expected& expected = layer_expected_.emplace_back(thing.draw ? Bind(*thing.draw, programs_[0]) : Expected{});
      expected.surface = true;
      const auto look = thing.draw ? surfaces.LookOf(context.Get(), RIGID_WRITER, material::Layout::RIGID) : surfaces.LookOf(context.Get(), thing.writer, thing.layout);
      if (look.writer == nullptr) End("a layer's draw got no material");
      const auto count = static_cast<uint32_t>(thing.corners.size());
      draws.push_back({.first_corner = corners, .corners = count, .first_instance = surfaces.TakeInstances(static_cast<uint32_t>(thing.copies.size())), .flags = flags});
      own.push_back(surfaces.LayerSurface(look, static_cast<uint32_t>(own.size()), corners, thing.instance_corners));
      surfaces.WriteConstants(context.Get(), *look.writer, own.back());
      for (uint32_t corner = 0; corner < count; ++corner) {
        const auto& [x, y, z] = thing.places[corner];
        words.push_back(std::bit_cast<std::array<uint32_t, 4>>(std::array{x, y, z, 0.f}));
        for (size_t half = 0; half < 2; ++half) words.push_back({thing.corners[corner][half * 4], thing.corners[corner][(half * 4) + 1], thing.corners[corner][(half * 4) + 2], thing.corners[corner][(half * 4) + 3]});
      }
      for (const Copy& copy : thing.copies) values.insert(values.end(), copy.words.begin(), copy.words.end());
      corners += count;
    }
    hit::pages.Write(context.Get());
    bridge_api::BeforeSharedWrites(context.Get());
    const auto& shaders = *surfaces.ShadersOf(VALUES_SHADER);
    Give(words);
    Stream(shaders.capture, layer_values_.Get(), corners, 16, layer_corners_.Get());
    Give(values);
    Stream(shaders.rows, surfaces.InstanceValues(), static_cast<UINT>(values.size() / 4), 64, nullptr, draws.front().first_instance * bridge_api::RT_INSTANCE_VALUE_BYTES);
    bridge_api::LayerScene request = {.corners = layer_handles_[0], .values = layer_handles_[1], .generation = 1, .corner_count = corners, .materials = surfaces.LayerRequest()};
    if (change) change(&request, &draws);
    request.draws = draws;
    request.surfaces = own;
    bridge_api::TraceLate(context.Get(), {.frame = frame, .size = {WIDTH, HEIGHT}, .inverse_view_projection = layer_unproject, .layer = bridge_api::RT_LATE_SEE_THROUGH, .see_through_layers = layer_cap, .layers = request});
    if (bridge_api::bridge.failed) End(bridge_api::bridge.status);
  }
  // What the last TraceLayers' draws have at a hit.
  [[nodiscard]] const std::vector<Expected>& Layered() const { return layer_expected_; }
  void AskLayers(std::span<const helper::HitReadRay> rays) const {
    std::ranges::copy(rays, layer_read_->rays.begin());
    layer_read_->ray_count = static_cast<uint32_t>(rays.size());
    std::atomic_ref(layer_read_->asked_frame).store(frame, std::memory_order_release);
  }
  [[nodiscard]] bool LayersAnswered(ULONGLONG limit_ms) const {
    for (const ULONGLONG until = GetTickCount64() + limit_ms; std::atomic_ref(layer_read_->answered_frame).load(std::memory_order_acquire) != frame; Sleep(0)) {
      if (GetTickCount64() > until) return false;
    }
    return true;
  }
  [[nodiscard]] std::span<const helper::HitReadAnswer> LayerAnswers() const { return layer_read_->answers; }

  // Down onto the middle of `triangle` of the copy.
  static helper::HitReadRay RayOnto(const Rows& rows, uint32_t triangle) {
    std::array<float, 3> middle = {};
    for (uint32_t corner = 0; corner < 3; ++corner) {
      const std::array<float, 3> place = CornerOf((triangle * 3) + corner);
      for (uint32_t axis = 0; axis < 3; ++axis) middle[axis] += place[axis] / 3.f;
    }
    helper::HitReadRay ray = {.reach = 2.f, .direction = {0.f, -1.f, 0.f}};
    for (uint32_t row = 0; row < 3; ++row) ray.origin[row] = (rows[row][0] * middle[0]) + (rows[row][1] * middle[1]) + (rows[row][2] * middle[2]) + rows[row][3];
    ray.origin[1] += 1.f;
    return ray;
  }

  // What the answer has otherwise than the truth; empty: nothing.
  [[nodiscard]] std::string Differs(const Expected& want, const helper::HitReadAnswer& got, bool texel, bool frame_values) const {
    std::string text;
    const auto differ = [&](bool same, const char* what) {
      if (!same) text += std::string(text.empty() ? "" : ", ") + what;
    };
    differ(got.hit[0] == 1, "met");
    differ(got.hit[3] == want.triangle, "triangle");
    differ((got.entry_surface != 0) == want.surface, "surface");
    if (!want.surface) return text;
    differ(got.record.form == want.record.form, "form");
    differ(std::memcmp(got.record.textures, want.record.textures, sizeof(want.record.textures)) == 0, "texture words");
    differ(got.flags == want.flags, "switches");
    differ(got.layout == static_cast<uint32_t>(want.mesh->blend ? material::Layout::BLEND : material::Layout::RIGID), "mesh's layout");
    differ(got.constants == want.constants, "constants");
    differ(got.instance == want.copy.words, "instance's words");
    differ(std::memcmp(got.rows.data(), want.copy.rows.data(), sizeof(want.copy.rows)) == 0, "rows");
    differ(std::ranges::equal(got.corners, std::span(want.mesh->words).subspan(size_t{want.triangle} * 3, 3)), "corners");
    differ((got.blend != 0) == want.mesh->blend, "blend's place");
    bool blend = true;
    for (size_t word = 0; word < want.blend.size(); ++word) blend = blend && (want.blend_known[word] == 0 || got.blend_constants[word] == want.blend[word]);
    differ(blend, "blend's constants");
    if (texel) {
      const auto same = [](const std::array<float, 4>& a, const std::array<float, 4>& b) {
        return std::ranges::equal(a, b, [](float x, float y) { return std::abs(x - y) < 0.5f / 255.f; });
      };
      if (want.colour_map == EMPTY_SLOT || want.colour_map == NO_PAGE) {
        differ(got.texture[2] == 0 && same(got.texel, {}) && same(got.fine, {}), "a texel where there is no texture");
      } else {
        const auto& mips = colours_[want.colour_map];
        differ(got.texture[2] == TEXTURE_MIPS && got.texture[3] == (TEXTURE_SIDE | (TEXTURE_SIDE << 16u)), "texture's mips and size");
        differ(same(got.texel, mips[TEXTURE_MIPS - 1]), "texel of the coarsest mip");
        differ(got.texture[1] < TEXTURE_MIPS && same(got.fine, mips[got.texture[1] % TEXTURE_MIPS]), "texel of the finest mip there");
      }
    }
    if (frame_values) {
      differ(got.level_bias == -2.f, "textures' level bias");
      bool same = true;
      for (size_t word = 0; word < frame_values_.size(); ++word) same = same && (!frame_value_known_[word] || std::bit_cast<uint32_t>(got.frame_values[word]) == std::bit_cast<uint32_t>(frame_values_[word]));
      differ(same, "frame's values");
    }
    return text;
  }
  void Report() const {
    uint32_t known = 0;
    for (const bool value : frame_value_known_) known += value ? 1u : 0u;
    uint32_t blend = 0;
    for (const auto& expected : expected_) blend = std::max(blend, static_cast<uint32_t>(std::ranges::count(expected.blend_known, 1u)));
    std::printf("  %u of the frame's 8 values are named by the last frame's first writer; the blend's shader has %u of 104 words; registers %u and %u; helper: %s\n", known, blend,
                programs_[0].map.registers, programs_[1].map.registers, bridge_api::bridge.shared->rt_status);
  }

 private:
  ComPtr<ID3D11Texture2D> filled_;  // the set's positions that UseSet filled last, held: a new one never has its address
  static constexpr float PIXEL = 1.f / 64.f;  // metres
  static constexpr float EYE_HEIGHT = 5.f;
  static constexpr float NEAR_PLANE = 0.1f;
  static constexpr std::array<float, 2> MIDDLE = {WIDTH * PIXEL / 2.f, HEIGHT * PIXEL / 2.f};

 public:
  static constexpr std::array<float, 3> EYE = {MIDDLE[0], EYE_HEIGHT, MIDDLE[1]};
  static constexpr std::array<float, 16> VIEW_PROJECTION = {EYE_HEIGHT / MIDDLE[0], 0.f, 0.f, -EYE_HEIGHT,
                                                            0.f, 0.f, -EYE_HEIGHT / MIDDLE[1], EYE_HEIGHT,
                                                            0.f, -1.f, 0.f, EYE_HEIGHT - NEAR_PLANE,
                                                            0.f, -1.f, 0.f, EYE_HEIGHT};
  static ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (const HRESULT result = D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors); FAILED(result)) {
      End(errors ? static_cast<const char*>(errors->GetBufferPointer()) : "a shader does not compile", result);
    }
    return code;
  }

 private:
  const std::wstring READ_NAME = std::format(L"Local\\tw_placed_materials_{}", GetCurrentProcessId());

  // Four of the eight words that a mesh of ours has at a corner, some of them NaNs.
  static std::array<uint32_t, 4> CornerWords(const Mesh& mesh, uint32_t corner, uint32_t half) {
    std::array<uint32_t, 4> words = {};
    for (uint32_t word = 0; word < 4; ++word) words[word] = Noise((mesh.seed * 4096u) + (corner * 8u) + (half * 4u) + word) | (word == 3 ? 0x7F800001u : 0u);
    return words;
  }
  static std::array<float, 3> CornerOf(uint32_t corner) {
    constexpr std::array<std::array<float, 2>, 6> SQUARE = {{{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}}};
    if (const uint32_t more = corner / CORNERS; more != 0) {
      const std::array<float, 3> place = CornerOf(corner % CORNERS);
      return {-4.f + (0.025f * static_cast<float>(more % 80)) + (0.01f * place[0]), 0.f, -1.f + (0.025f * static_cast<float>(more / 80)) + (0.01f * place[2])};
    }
    const uint32_t cell = corner / 6;
    return {-1.f + static_cast<float>(cell % 2) + SQUARE[corner % 6][0], 0.f, -1.f + static_cast<float>(cell / 2) + SQUARE[corner % 6][1]};
  }
  // As see_through_capture.hpp HasBuffers.
  ComPtr<ID3D11Buffer> MakeShared(UINT stride, uint64_t* shared) const {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bridge_api::RT_LAYER_CORNERS * stride, .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_SHARED};
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<IDXGIResource> resource;
    HANDLE handle = nullptr;
    Check(device->CreateBuffer(&desc, nullptr, &buffer), "a layer buffer");
    Check(buffer.As(&resource), "a layer buffer's resource");
    Check(resource->GetSharedHandle(&handle), "a layer buffer's handle");
    *shared = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
    return buffer;
  }
  ComPtr<ID3D11Buffer> MakeBuffer(const void* data, UINT bytes, UINT bind, UINT stride) const {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = stride != 0 ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u, .StructureByteStride = stride};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    Check(device->CreateBuffer(&desc, &initial, &buffer), "a buffer");
    return buffer;
  }

  // A colour for each mip, 30 codes apart; every second texture is an sRGB one: a hit reads linear light there.
  void MakeTextures() {
    for (uint32_t index = 0; index < TEXTURES; ++index) {
      const bool srgb = index % 2 == 1;
      auto& colours = colours_.emplace_back();
      std::array<std::vector<uint32_t>, TEXTURE_MIPS> texels;
      std::array<D3D11_SUBRESOURCE_DATA, TEXTURE_MIPS> data = {};
      for (uint32_t mip = 0; mip < TEXTURE_MIPS; ++mip) {
        const std::array<uint8_t, 4> colour = {static_cast<uint8_t>(20 + (index * 3)), static_cast<uint8_t>(255 - (mip * 30) - (index % 25)), static_cast<uint8_t>(Noise(index) & 0xFFu), 255};
        const uint32_t side = TEXTURE_SIDE >> mip;
        texels[mip].assign(size_t{side} * side, std::bit_cast<uint32_t>(colour));
        data[mip] = {.pSysMem = texels[mip].data(), .SysMemPitch = side * 4};
        for (size_t channel = 0; channel < 4; ++channel) {
          const float code = static_cast<float>(colour[channel]) / 255.f;
          colours[mip][channel] = (!srgb || channel == 3) ? code : (code <= 0.04045f ? (code / 12.92f) : std::pow((code + 0.055f) / 1.055f, 2.4f));
        }
      }
      MakeTexture(srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM, data, textures_.emplace_back().ReleaseAndGetAddressOf());
    }
    constexpr std::array<uint64_t, 1> TEXEL = {0x3C003C003C003C00u};
    MakeTexture(DXGI_FORMAT_R16G16B16A16_FLOAT, std::array{D3D11_SUBRESOURCE_DATA{.pSysMem = TEXEL.data(), .SysMemPitch = 8}}, no_page_.GetAddressOf());

    // A card may read an sRGB texel up to half a code beside the formula, measured on the sRGB side (D3D11.3 functional spec 3.2.3.7): near
    // white that is more in linear light than Differs allows. So a hit is held against what the game's own view reads, and that against the spec.
    constexpr char COLOUR_SHADER[] =
        "Texture2D<float4> given : register(t0); RWStructuredBuffer<float4> colours : register(u0);"
        " [numthreads(7, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { colours[id.x] = given.Load(int3(0, 0, id.x)); }";
    static_assert(TEXTURE_MIPS == 7);
    using Colours = std::array<std::array<float, 4>, TEXTURE_MIPS>;
    const ComPtr<ID3DBlob> code = Compile(COLOUR_SHADER, "cs_5_0");
    ComPtr<ID3D11ComputeShader> shader;
    Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), "the colours' shader");
    constexpr Colours NOTHING = {};
    const ComPtr<ID3D11Buffer> read = MakeBuffer(NOTHING.data(), sizeof(Colours), D3D11_BIND_UNORDERED_ACCESS, sizeof(NOTHING[0]));
    ComPtr<ID3D11UnorderedAccessView> read_view;
    Check(device->CreateUnorderedAccessView(read.Get(), nullptr, &read_view), "the colours' view");
    const D3D11_BUFFER_DESC desc = {.ByteWidth = TEXTURES * sizeof(Colours), .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    Check(device->CreateBuffer(&desc, nullptr, &staging), "the colours' staging");
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetUnorderedAccessViews(0, 1, read_view.GetAddressOf(), nullptr);
    for (uint32_t index = 0; index < TEXTURES; ++index) {
      context->CSSetShaderResources(0, 1, textures_[index].GetAddressOf());
      context->Dispatch(1, 1, 1);
      context->CopySubresourceRegion(staging.Get(), 0, index * sizeof(Colours), 0, 0, read.Get(), 0, nullptr);
    }
    context->ClearState();
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the colours' map");
    const std::span game(static_cast<const Colours*>(mapped.pData), TEXTURES);
    const auto code_of = [](float value) { return 255.f * ((value <= 0.0031308f) ? (value * 12.92f) : ((1.055f * std::pow(value, 1.f / 2.4f)) - 0.055f)); };
    float most_codes = 0.f;
    float most_light = 0.f;
    for (uint32_t index = 0; index < TEXTURES; ++index) {
      for (uint32_t mip = 0; mip < TEXTURE_MIPS; ++mip) {
        for (size_t channel = 0; channel < 4; ++channel) {
          const float formula = colours_[index][mip][channel];
          const float light = std::abs(game[index][mip][channel] - formula) * 255.f;
          const bool srgb = index % 2 == 1 && channel != 3;
          most_codes = std::max(most_codes, srgb ? std::abs(code_of(game[index][mip][channel]) - code_of(formula)) : light);
          most_light = std::max(most_light, light);
        }
      }
    }
    std::ranges::copy(game, colours_.begin());
    context->Unmap(staging.Get(), 0);
    std::printf("  the game's own views: at most %.3f of a code from the formula, %.3f / 255 in linear light\n", most_codes, most_light);
    if (!(most_codes <= 0.5f)) End("the game's own views read other colours than the textures were given");
  }
  // Its smallest mip is one texel.
  void MakeTexture(DXGI_FORMAT format, std::span<const D3D11_SUBRESOURCE_DATA> mips, ID3D11ShaderResourceView** view) const {
    const UINT side = 1u << (mips.size() - 1);
    const D3D11_TEXTURE2D_DESC desc = {.Width = side, .Height = side, .MipLevels = static_cast<UINT>(mips.size()), .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    Check(device->CreateTexture2D(&desc, mips.data(), &texture), "a texture");
    Check(device->CreateShaderResourceView(texture.Get(), nullptr, view), "its view");
  }
  // Which texture `map` of a draw has. The houses' own colour maps are textures always: what `kept` holds.
  static uint32_t TextureOf(uint32_t seed, uint32_t map) {
    const uint32_t noise = Noise((seed * 64u) + map + 5u);
    const bool own = seed < OWN_SEEDS;
    if (const uint32_t kind = (noise >> 16u) % 16u; kind < 2 && !(own && map == MATERIAL_MAP_DIFFUSE)) return kind == 0 ? EMPTY_SLOT : NO_PAGE;
    return own ? SHARED_TEXTURES + (noise % OWN_TEXTURES) : noise % SHARED_TEXTURES;
  }

  // The draw's textures, samplers and constants bound as the game would for `program`, and what a hit on its copies must read.
  Expected Bind(const Draw& draw, const Program& program) {
    Expected expected = {.mesh = draw.mesh, .record = {.form = program.map.form}};
    std::array<ID3D11ShaderResourceView*, 64> views = {};
    std::array<ID3D11SamplerState*, 16> samplers = {};
    for (uint32_t slot = 0; slot < samplers.size(); ++slot) samplers[slot] = samplers_[(slot + draw.textures) % samplers_.size()].Get();
    for (uint32_t map = 0; map < MATERIAL_MAP_MIDDLE_COLOUR; ++map) {
      const uint8_t slot = program.map.textures[map];
      if (slot == material::NO_SLOT) continue;
      const uint32_t texture = TextureOf(draw.textures, map);
      views[slot] = texture == EMPTY_SLOT ? nullptr : (texture == NO_PAGE ? no_page_ : textures_[texture]).Get();
      if (map == MATERIAL_MAP_DIFFUSE) {
        expected.colour_map = texture;
      }
    }
    for (uint32_t map = 0; map < MATERIAL_MAP_MIDDLE_COLOUR; ++map) {
      const uint8_t slot = program.map.textures[map];
      if (slot == material::NO_SLOT || views[slot] == nullptr) continue;  // 0: a hit reads what the game does there
      D3D11_SAMPLER_DESC sampler = {};
      if (const uint8_t sampler_slot = program.map.samplers[map]; sampler_slot != material::NO_SLOT) samplers[sampler_slot]->GetDesc(&sampler);
      const bool cuts = (program.map.form & MATERIAL_CUTS) != 0 && (map == MATERIAL_MAP_DIFFUSE || map == MATERIAL_MAP_ALPHA_MASK || map == MATERIAL_MAP_ALPHA || map == MATERIAL_MAP_DISSOLVE || map == MATERIAL_MAP_BURNT);
      const uint32_t number = hit::pages.Use(views[slot], cuts ? hit::DEFINE_KEEP_TOP : 0u);
      if ((number == HIT_TEXTURE_NONE) != (views[slot] == no_page_.Get())) End("a texture has no number, or the one without a page has one");
      expected.record.textures[map] =
          material::PackMaterialTexture(number == HIT_TEXTURE_NONE ? 0xFFFFu : number, static_cast<uint32_t>(sampler.AddressU), static_cast<uint32_t>(sampler.AddressV), 0);
    }
    context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    std::array<ID3D11Buffer*, 14> buffers = {};
    for (uint32_t slot = 0; slot < buffers.size(); ++slot) buffers[slot] = constants_[(draw.constants + slot) % CONSTANT_SETS].Get();
    context->PSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());

    const auto word = [&](material::Constant constant, uint32_t index) {
      const auto& [slot, offset] = program.map.constants[static_cast<size_t>(constant)];
      return slot == material::NO_SLOT ? 0u : constant_words_[(draw.constants + slot) % CONSTANT_SETS][(offset / 4u) + index];
    };
    const auto on = [&](material::Constant constant, uint32_t bit) { return std::bit_cast<float>(word(constant, 0)) != 0.f ? bit : 0u; };
    expected.flags = on(material::Constant::UNLIT, 1u) | on(material::Constant::DISSOLVE_ENABLE, 2u) | on(material::Constant::UNTEXTURED, 4u);
    if (!draw.mesh->blend) {
      for (uint32_t index = 0; index < 12; ++index) expected.constants[index] = word(material::Constant::FACTION_COLOURS, (index / 3 * 4) + (index % 3));
      for (uint32_t index = 0; index < 4; ++index) expected.constants[12 + index] = word(material::Constant::DECAL_UV_RECT, index);
      for (uint32_t index = 0; index < 2; ++index) expected.constants[16 + index] = word(material::Constant::SECOND_UV_TILE_INTERVAL, index);
    } else {
      for (const auto& [constant, first, words] : {std::tuple{material::Constant::BLEND_SCALES_BUFFER, 0u, 36u}, std::tuple{material::Constant::BLEND_BUFFER, 36u, 68u}}) {
        const auto& [slot, offset] = program.map.constants[static_cast<size_t>(constant)];
        for (uint32_t index = 0; index < words && slot != material::NO_SLOT; ++index) {
          const uint32_t reg = (offset / 16u) + (index / 4);
          expected.blend[first + index] = word(constant, index);
          expected.blend_known[first + index] = std::ranges::any_of(std::span(program.map.ranges).first(program.map.range_count),
                                                                    [&](const material::ConstantRange& range) { return range.slot == slot && reg >= range.first && reg < uint32_t{range.first} + range.count; })
                                                    ? 1u
                                                    : 0u;
        }
      }
    }
    return expected;
  }

  void Give(std::span<const std::array<uint32_t, 4>> words) {
    if (given_ == nullptr || given_count_ < words.size()) {
      given_count_ = std::max<size_t>(words.size(), 65536);
      std::vector<std::array<uint32_t, 4>> whole(given_count_);
      given_ = MakeBuffer(whole.data(), static_cast<UINT>(given_count_ * 16), D3D11_BIND_SHADER_RESOURCE, 16);
      const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER, .Buffer = {.FirstElement = 0, .NumElements = static_cast<UINT>(given_count_)}};
      Check(device->CreateShaderResourceView(given_.Get(), &desc, given_view_.ReleaseAndGetAddressOf()), "the given words' view");
    }
    const D3D11_BOX box = {0, 0, 0, static_cast<UINT>(words.size() * 16), 1, 1};
    context->UpdateSubresource(given_.Get(), 0, &box, words.data(), 0, 0);
    context->VSSetShaderResources(0, 1, given_view_.GetAddressOf());
  }
  // As rt_core.hpp's capture: the first target the vertices, the second the values, from the frame's first on.
  // `first`: the first target, one of the scene's own where the test needs none; `offset`: the second one's first byte.
  void Stream(const material::Surfaces::Streamed& shaders, ID3D11Buffer* values, UINT count, UINT stride, ID3D11Buffer* first = nullptr, UINT offset = 0) {
    if (!shaders.output) End("the table has no shader for this");
    if (first_target_ == nullptr || first_target_bytes_ < count * stride) {
      first_target_bytes_ = std::max(count * stride, 1u << 20);
      const D3D11_BUFFER_DESC desc = {.ByteWidth = first_target_bytes_, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
      Check(device->CreateBuffer(&desc, nullptr, first_target_.ReleaseAndGetAddressOf()), "the first target");
    }
    const std::array<ID3D11Buffer*, 2> targets = {first != nullptr ? first : first_target_.Get(), values};
    const std::array<UINT, 2> offsets = {0, offset};
    context->VSSetShader(shaders.shader.Get(), nullptr, 0);
    context->GSSetShader(shaders.output.Get(), nullptr, 0);
    context->SOSetTargets(static_cast<UINT>(targets.size()), targets.data(), offsets.data());
    context->Draw(count, 0);
    context->SOSetTargets(0, nullptr, nullptr);
    context->GSSetShader(nullptr, nullptr, 0);
  }
  void StreamInstances(std::span<const std::array<uint32_t, 4>> words) {
    Give(words);
    Stream(surfaces.ShadersOf(VALUES_SHADER)->rows, surfaces.InstanceValues(), static_cast<UINT>(words.size() / 4), 64);
  }
  // The new meshes' corners, and what the stream output made of them: the truth a hit's are held against.
  void StreamCorners(std::span<const std::array<uint32_t, 4>> words, std::span<Mesh* const> meshes) {
    Give(words);
    const auto count = static_cast<UINT>(words.size() / 3);
    Stream(surfaces.ShadersOf(VALUES_SHADER)->capture, surfaces.VertexValues(), count, 16);
    const D3D11_BUFFER_DESC desc = {.ByteWidth = count * 32, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    Check(device->CreateBuffer(&desc, nullptr, &staging), "staging");
    const D3D11_BOX box = {0, 0, 0, count * 32, 1, 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, surfaces.VertexValues(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
    size_t first = 0;
    for (Mesh* const mesh : meshes) {
      const size_t corners = (mesh->given != nullptr ? 3 : mesh->corners);
      std::memcpy(mesh->words.data(), static_cast<const uint8_t*>(mapped.pData) + (first * 32), std::min<size_t>(corners, CORNERS) * 32);
      if (std::memcmp(mesh->words[0].data(), words[(first * 3) + 1].data(), 32) != 0) End("the stream output is not what its shader was given");
      first += corners;
    }
    context->Unmap(staging.Get(), 0);
  }

  std::array<Program, 2> programs_;  // the rigid writer, the blend's
  std::array<material::ValuesShaders, 1> values_;
  ComPtr<ID3DBlob> corner_code_;
  ComPtr<ID3DBlob> rows_code_;
  ComPtr<ID3D11InputLayout> layout_;
  std::vector<ComPtr<ID3D11ShaderResourceView>> textures_;
  ComPtr<ID3D11ShaderResourceView> no_page_;
  std::vector<std::array<std::array<float, 4>, TEXTURE_MIPS>> colours_;  // as the game's own views read them
  std::vector<std::vector<uint32_t>> constant_words_;
  std::vector<ComPtr<ID3D11Buffer>> constants_;
  std::array<ComPtr<ID3D11SamplerState>, 16> samplers_;
  ComPtr<ID3D11Buffer> given_;
  ComPtr<ID3D11ShaderResourceView> given_view_;
  size_t given_count_ = 0;
  ComPtr<ID3D11Buffer> first_target_;
  UINT first_target_bytes_ = 0;
  HANDLE mapping_ = nullptr;
  helper::HitReadBlock* read_ = nullptr;
  helper::HitReadBlock* layer_read_ = nullptr;
  ComPtr<ID3D11Buffer> layer_corners_;
  ComPtr<ID3D11Buffer> layer_values_;
  std::array<uint64_t, 2> layer_handles_ = {};
  std::vector<Expected> layer_expected_;
  std::vector<Expected> expected_;
  std::vector<Expected> moving_expected_;
  bool tiles_captured_ = false;
  bool frame_values_known_ = false;
  std::array<float, bridge_api::RT_FRAME_VALUES> frame_values_ = {};
  std::array<bool, bridge_api::RT_FRAME_VALUES> frame_value_known_ = {};
};

Copy MakeCopy(float x, float z, uint32_t seed) {
  Copy copy = {.rows = PlaceAt(x, z, static_cast<float>(seed % 7) * 0.4f)};
  for (uint32_t index = 0; index < 16; ++index) copy.words[index / 4][index % 4] = Noise((seed * 16u) + index + 9001u) | (index == 5 ? 0x7F800001u : 0u);
  copy.words[0][3] = std::bit_cast<uint32_t>(800.5f + static_cast<float>(copy.words[0][3] % 200u));  // a rigid object's fade: none, or no ray meets it (cell fade)
  return copy;
}

// What the scene must show at each copy, as the last draw of it left it.
class Standing {
 public:
  void Take(std::span<const Draw> draws, const std::vector<Expected>& drawn, uint32_t ring_first) {
    for (size_t draw = 0; draw < draws.size(); ++draw) {
      for (size_t copy = 0; copy < draws[draw].copies.size(); ++copy) {
        const Copy& at = draws[draw].copies[copy];
        const std::pair key = {draws[draw].mesh->key, std::pair{at.rows[0][3], at.rows[2][3]}};
        Expected now = drawn[draw];
        now.copy = at;
        const auto known = copies_.find(key);
        now.name = (known != copies_.end()) ? known->second.name : std::format("mesh {} at {:.0f}, {:.0f}", draws[draw].mesh->key, at.rows[0][3], at.rows[2][3]);
        now.triangle = (known != copies_.end()) ? known->second.triangle : static_cast<uint32_t>(copies_.size() * 3 % 8);
        now.ring = (known != copies_.end()) ? known->second.ring : ring_first + drawn[draw].ring - 1;
        copies_.insert_or_assign(key, std::move(now));
      }
    }
  }
  [[nodiscard]] const auto& Copies() const { return copies_; }

 private:
  std::map<std::pair<uint64_t, std::pair<float, float>>, Expected> copies_;
};

struct Bars {
  uint32_t frames = 0;
  uint32_t hits = 0;
  uint32_t wrong = 0;
  uint32_t said = 0;
  uint32_t strange = 0;  // hits on a tile or a soldier with a surface
  uint32_t most_wrong = 0;  // in one frame
  std::array<uint32_t, 4> colour_maps = {};  // right hits whose texel was asked: a linear colour map, an sRGB one, none bound, one without a page
};
// ---------------------------------------------------------------- the game's own writers at a path's hit (decoded, counted)

// Smooth textures, one a role and 16 slices for the arrays: a filter's or a UV's rounding moves them by less than a code, a wrong place, map
// or address mode by many. Most alphas over the cut-offs; the emblem, which a hit never shows: none.
class SmoothMaps {
 public:
  static uint8_t Texel(uint32_t map, uint32_t slice, uint32_t channel, float u, float v) {
    if (map == MATERIAL_MAP_SYMBOL) return 0;
    const uint32_t noise = Noise((((map * 16u) + slice) * 4u) + channel + 31u);
    const bool alpha = channel == 3 || (map == MATERIAL_MAP_ALPHA && channel == 0);
    const float wave = std::sin(6.2831853f * ((static_cast<float>(1u + (noise & 1u)) * u) + (static_cast<float>(1u + ((noise >> 1u) & 1u)) * v) + (static_cast<float>((noise >> 8u) & 255u) / 256.f)));
    return static_cast<uint8_t>(std::lround((alpha ? 180.f : 128.f) + ((alpha ? 70.f : 90.f) * wave)));
  }
  // `modes`: of wrap, mirror, clamp and border, for each axis by itself.
  // `colour_alphas`: the colour map alone has a mip for each, down to one texel, with that alpha all over it in place of its wave.
  void Make(ID3D11Device* device, UINT side, UINT mips, uint32_t modes = 3, std::span<const uint8_t> colour_alphas = {}) {
    for (uint32_t map = 0; map < MATERIAL_MAPS; ++map) {
      const bool array = map == MATERIAL_MAP_DECAL_DIFFUSES || map == MATERIAL_MAP_DECAL_NORMALS;
      const UINT slices = (array ? static_cast<UINT>(decode_bench::SLICES) : 1u);
      const bool by_mip = map == MATERIAL_MAP_DIFFUSE && !colour_alphas.empty();
      const UINT map_mips = (by_mip ? static_cast<UINT>(colour_alphas.size()) : mips);
      const UINT map_side = (by_mip ? 1u << (map_mips - 1u) : side);
      std::vector<std::vector<std::array<uint8_t, 4>>> texels;
      std::vector<D3D11_SUBRESOURCE_DATA> data;
      for (uint32_t slice = 0; slice < slices; ++slice) {
        for (UINT mip = 0; mip < map_mips; ++mip) {
          const UINT width = map_side >> mip;
          auto& level = texels.emplace_back(size_t{width} * width);
          for (size_t at = 0; at < level.size(); ++at) {
            const float u = (static_cast<float>(at % width) + 0.5f) / static_cast<float>(width);
            const float v = (static_cast<float>(at / width) + 0.5f) / static_cast<float>(width);
            for (uint32_t channel = 0; channel < 4; ++channel) level[at][channel] = Texel(map, slice, channel, u, v);
            if (by_mip) {
              level[at][3] = colour_alphas[mip];
            }
          }
          data.push_back({.pSysMem = level.data(), .SysMemPitch = width * 4});
        }
      }
      const D3D11_TEXTURE2D_DESC desc = {.Width = map_side, .Height = map_side, .MipLevels = map_mips, .ArraySize = slices, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0},
                                         .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      ComPtr<ID3D11Texture2D> texture;
      Check(device->CreateTexture2D(&desc, data.data(), &texture), "a smooth map");
      Check(device->CreateShaderResourceView(texture.Get(), nullptr, views_[map].ReleaseAndGetAddressOf()), "a smooth map's view");
    }
    samplers_.resize(size_t{modes} * modes);
    for (uint32_t index = 0; index < samplers_.size(); ++index) {
      constexpr std::array<D3D11_TEXTURE_ADDRESS_MODE, 4> MODES = {D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_MIRROR, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_BORDER};
      const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = MODES[index % modes], .AddressV = MODES[index / modes], .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = 100.f};
      Check(device->CreateSamplerState(&desc, &samplers_[index]), "a smooth map's sampler");
    }
  }
  [[nodiscard]] ID3D11ShaderResourceView* View(uint32_t map) const { return views_[map].Get(); }
  void Put(uint32_t map, const ComPtr<ID3D11ShaderResourceView>& view) { views_[map] = view; }
  // At the slots where the writer reads each role; `turn` picks the address modes.
  void Bind(ID3D11DeviceContext* context, const material::Map& map, uint32_t turn) const {
    for (uint32_t role = 0; role < MATERIAL_MAPS; ++role) {
      constexpr std::array<material::Role, MATERIAL_MAPS - MATERIAL_MAP_MIDDLE_COLOUR> LAST = {material::Role::TERRAIN_MIDDLE_COLOUR, material::Role::TERRAIN_MIDDLE_NORMAL,
                                                                                             material::Role::TERRAIN_NEAR_COLOUR, material::Role::TERRAIN_FAR_DIFFUSE};
      const auto slot = map.Slot(role < MATERIAL_MAP_MIDDLE_COLOUR ? static_cast<material::Role>(role) : LAST[role - MATERIAL_MAP_MIDDLE_COLOUR]);
      if (slot != material::NO_SLOT) context->PSSetShaderResources(slot, 1, views_[role].GetAddressOf());
    }
    for (UINT slot = 0; slot < D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT; ++slot) {
      ComPtr<ID3D11SamplerState> bound;
      context->PSGetSamplers(slot, 1, &bound);
      if (!bound) continue;
      D3D11_SAMPLER_DESC desc = {};
      bound->GetDesc(&desc);
      if (!D3D11_DECODE_IS_COMPARISON_FILTER(desc.Filter)) context->PSSetSamplers(slot, 1, samplers_[(slot + turn) % samplers_.size()].GetAddressOf());
    }
  }

 private:
  std::array<ComPtr<ID3D11ShaderResourceView>, MATERIAL_MAPS> views_;
  std::vector<ComPtr<ID3D11SamplerState>> samplers_;
};

// A triangle of one writer: the words of its corners and its instance, placed so that the scene's eye is where the case has it.
struct WriterCase {
  Given given;
  decode_bench::Shader shader;
  decode_bench::Case made;
  std::array<std::vector<uint32_t>, 14> constants;
  std::array<decode_bench::Floats, 96> values = {};
  std::vector<uint8_t> code;
  Copy copy;
  uint32_t turn = 0;
  uint32_t form = 0;  // as the add-on sends it

  // The campaign's fog of war, and a colour map in the place of its own: bound where the writer reads them.
  ID3D11ShaderResourceView* shroud = nullptr;
  ID3D11SamplerState* shroud_sampler = nullptr;
  ID3D11ShaderResourceView* colour = nullptr;

  bool all_packs = false;  // before Make: a writer that `shaders` lacks from the shader census: blood.pack's, and the TDD mod's
  bool turned = false;  // before Make: the case is a second copy of the mesh, turned by TURN about the scene's eye; `first` is the one it was captured from
  Copy first;
  // 127 degrees about the upright axis after a lean of 16.
  static constexpr std::array<decode_bench::Vector, 3> TURN = {{{-0.6, 0.224, 0.768}, {0., 0.96, -0.28}, {-0.8, -0.168, -0.576}}};
  bool no_alpha = false;  // before Make: the corners' colour (rt_material_inputs.hpp's layout RIGID, word 4) has alpha 0
  std::vector<std::pair<size_t, float>> own_words;  // before Make: words of its instance in place of the case's
  // False: a writer that this cell leaves out (`error`: why, where it should not be).
  bool Make(decode_bench::Bench* bench, const std::filesystem::path& shaders, const material::WriterForm& writer, const decode_bench::Run& run, std::optional<float> slice, std::string* error) {
    const auto family = material::FamilyOf(writer.hash);
    if (!family || (writer.form & MATERIAL_KIND) == MATERIAL_KIND_FLOOR || material::LayoutOf(*family) == material::Layout::NONE
        || std::ranges::find(decode_bench::NO_MATERIAL, writer.hash) != decode_bench::NO_MATERIAL.end()) return false;
    std::vector<std::filesystem::path> folders = {shaders};
    if (std::array<wchar_t, MAX_PATH> home = {}; all_packs && GetEnvironmentVariableW(L"USERPROFILE", home.data(), static_cast<DWORD>(home.size())) != 0) {
      const auto census = std::filesystem::path(home.data()) / ".claude/projects/D--Dev-renodx/tools/tw/testbin/scratch/coord_1218/shader_census/packs";  // tw_rt_material's run.ps1
      for (const char* pack : {"twattila", "twattila_tdd"}) folders.push_back(census / pack / "cso");
    }
    for (const auto& folder : folders) {
      for (const char* model : {"4_0", "4_1", "5_0"}) {
        if (!code.empty()) break;
        std::ifstream file(folder / std::format("0x{:08X}.ps_{}.cso", writer.hash, model), std::ios::binary);
        if (file) code.assign(std::istreambuf_iterator<char>(file), {});
      }
    }
    if (code.empty()) return false;  // one that the dump of the game's shaders lacks
    if (!bench->Bind(writer.hash, writer.form, code, &shader, error)) return false;
    shader.cut_before = std::ranges::find(decode_bench::CUT_BEFORE, writer.hash, &std::pair<uint32_t, uint32_t>::first) != decode_bench::CUT_BEFORE.end();
    const auto reflection = twattila::dxbc::ReadReflection(code);
    const material::Map map = material::ReadMap(*reflection, *family, writer.form);
    form = map.form;
    material::internal::maps.insert_or_assign(writer.hash, map);
    turn = writer.hash % 144u;  // over all of 9 pairs and of 16

    std::mt19937 rng((static_cast<uint32_t>(&run - decode_bench::RUNS.data() + 1) * 7919u) ^ writer.hash);
    made = decode_bench::MakeCase(shader.layout, run, &rng);
    if (slice) made.instance[4] = std::bit_cast<uint32_t>(*slice);
    for (const auto& [word, value] : own_words) made.instance[word] = std::bit_cast<uint32_t>(value);
    for (auto& words : made.vertex) {
      if (no_alpha) {
        words[4] &= 0x00FFFFFFu;
      }
    }
    decode_bench::Vector step = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      step[axis] = Scene::EYE[axis] - made.camera[axis];
      made.camera[axis] = Scene::EYE[axis];
      for (auto& place : made.places) place[axis] += step[axis];
    }
    // The copy's rows: the case's placement, its origin at the first corner. They are its own rows too, as in the game.
    const auto& p = made.placement;
    const double whole = (p[0][0] * ((p[1][1] * p[2][2]) - (p[1][2] * p[2][1]))) - (p[0][1] * ((p[1][0] * p[2][2]) - (p[1][2] * p[2][0]))) + (p[0][2] * ((p[1][0] * p[2][1]) - (p[1][1] * p[2][0])));
    for (size_t row = 0; row < 3; ++row) {
      for (size_t i = 0; i < 3; ++i) made.own_rows[(row * 4) + i] = p[row][i];
      made.own_rows[(row * 4) + 3] = static_cast<float>(made.places[0][row]);
      for (size_t i = 0; i < 4; ++i) copy.rows[row][i] = static_cast<float>(made.own_rows[(row * 4) + i]);
    }
    for (size_t corner = 0; corner < 3; ++corner) {
      decode_bench::Vector apart = {};
      for (size_t axis = 0; axis < 3; ++axis) apart[axis] = made.places[corner][axis] - copy.rows[axis][3];
      for (size_t i = 0; i < 3; ++i) {
        const size_t a = (i + 1) % 3;
        const size_t b = (i + 2) % 3;
        // Row i of the inverse: the cofactors of the placement's column i.
        double sum = 0;
        for (size_t row = 0; row < 3; ++row) sum += ((p[(row + 1) % 3][a] * p[(row + 2) % 3][b]) - (p[(row + 1) % 3][b] * p[(row + 2) % 3][a])) * apart[row];
        given.places[corner][i] = static_cast<float>(sum / whole);
      }
    }
    for (size_t word = 0; word < made.instance.size(); ++word) copy.words[word / 4][word % 4] = made.instance[word];
    // A mesh is kept as its first copy's rows have placed it, its corners' vectors with it (rt_material_inputs.hpp Turn::BY_ROWS): these words
    // lie in the world already.
    made.placement = {{{1., 0., 0.}, {0., 1., 0.}, {0., 0., 1.}}};
    if (turned) {
      // The second copy's rows are TURN and a shift after the first one's: that is what the scene places the kept mesh by, its vectors with it.
      // The first one stands over it, out of the rays' way: that turns no vector.
      first = copy;
      first.rows[1][3] += 400.f;
      made.placement = TURN;
      const auto turn = [](const decode_bench::Vector& v, const std::array<float, 3>& about) {
        decode_bench::Vector result = {};
        for (size_t row = 0; row < 3; ++row) {
          result[row] = about[row];
          for (size_t i = 0; i < 3; ++i) result[row] += TURN[row][i] * (v[i] - about[i]);
        }
        return result;
      };
      for (auto& place : made.places) place = turn(place, Scene::EYE);
      made.facing = turn(made.facing, {});
      for (size_t column = 0; column < 4; ++column) {
        const auto there = turn({made.own_rows[column], made.own_rows[4 + column], made.own_rows[8 + column]}, column == 3 ? Scene::EYE : std::array<float, 3>{});
        for (size_t row = 0; row < 3; ++row) {
          made.own_rows[(row * 4) + column] = there[row];
          copy.rows[row][column] = static_cast<float>(there[row]);
        }
      }
    }
    constants = decode_bench::Bench::MakeConstants(shader, run, made, &rng);
    // The game's writer hands the blade alone to its blend with the ground (tw_rt_material D9): the whole blade here too.
    if (const auto alpha = shader.variables.find("g_alpha"); alpha != shader.variables.end()) {
      constants[alpha->second.slot][alpha->second.offset / 4] = 0;
      constants[alpha->second.slot][(alpha->second.offset / 4) + 1] = std::bit_cast<uint32_t>(1.f);
    }
    // The far trees' cut by the camera is step S4b's: whole here, for the camera is farther off than its end.
    for (const std::string_view name : {"g_billboard_cull_distance_begin", "g_billboard_cull_distance_end"}) {
      if (const auto found = shader.variables.find(name); found != shader.variables.end()) constants[found->second.slot][found->second.offset / 4] = std::bit_cast<uint32_t>(name.ends_with("begin") ? 0.f : 1.f);
    }
    given = {.hash = writer.hash, .layout = shader.layout, .corners = made.vertex, .places = given.places, .is_rock = (form & MATERIAL_KIND) == MATERIAL_KIND_ROCK};
    const auto parameters = decode_bench::Bench::MakeParameters(shader, made, constants);
    if (!decode_bench::Bench::MakeValues(shader, made, parameters, &values, error)) return false;
    // The clip position that a dissolving shader finds its place in the screen's pattern by: the pixel of the truth's target it draws there.
    if (const auto screen = shader.variables.find("g_screen_size"); screen != shader.variables.end()) {
      const auto& registers = constants[screen->second.slot];
      const std::array<float, 2> size = {std::bit_cast<float>(registers[screen->second.offset / 4]), std::bit_cast<float>(registers[(screen->second.offset / 4) + 1])};
      for (const decode_bench::InputElement& element : shader.inputs) {
        const auto inputs = material::LAYOUT_INPUTS[static_cast<size_t>(shader.layout)];
        if (std::ranges::none_of(inputs, [&](const material::Input& input) { return input.source == material::Source::SCREEN && input.semantic == element.semantic && input.index == element.index; })) continue;
        constexpr float WHOLE = 2.f * truth::SIDE;  // the triangle's legs, in pixels: TexelOf's
        for (size_t corner = 0; corner < 3; ++corner) {
          auto& value = values[(corner * 32) + element.place];
          value[0] = (2.f * (corner == 1 ? WHOLE : 0.f) / size[0]) - 1.f;
          value[1] = 1.f - (2.f * (corner == 2 ? WHOLE : 0.f) / size[1]);
          value[2] = 1.f;
        }
      }
    }
    return true;
  }

  // The game's own answer, and its resources left bound for the scene's draw. Without `truth`: the resources alone.
  void DrawGame(Scene* scene, decode_bench::Bench* bench, const SmoothMaps& maps, std::vector<decode_bench::Truth>* truth, std::vector<uint8_t>* left_out) {
    std::string error;
    decode_bench::Shader again;
    if (!bench->Bind(given.hash, shader.form, code, &again, &error)) End(error);
    maps.Bind(scene->context.Get(), shader.map, turn);
    if (shroud != nullptr) {
      scene->context->PSSetShaderResources(shader.shroud_texture, 1, &shroud);
      scene->context->PSSetSamplers(shader.shroud_sampler, 1, &shroud_sampler);
    }
    if (colour != nullptr) {
      scene->context->PSSetShaderResources(shader.map.Slot(material::Role::DIFFUSE), 1, &colour);
    }
    if (truth != nullptr) {
      for (uint32_t i = 0; i < decode_bench::MOVED; ++i) bench->DrawTruth(i + 1, values, shader, constants, (i & 1) == 0 ? 1 : -1, i / 2);
    }
    bench->DrawTruth(0, values, shader, constants, 0, 0);
    if (truth != nullptr) {
      *truth = bench->ReadTruth(0, shader.skin);
      std::array<std::vector<decode_bench::Truth>, decode_bench::MOVED> moved;
      for (size_t i = 0; i < moved.size(); ++i) moved[i] = bench->ReadTruth(i + 1, shader.skin);
      *left_out = decode_bench::LeftOut(shader, *truth, moved);
    }
    scene->context->OMSetRenderTargets(0, nullptr, nullptr);
    scene->context->PSSetShader(nullptr, nullptr, 0);
  }

  static constexpr uint32_t RAYS_BY = 15;  // squared
  static size_t TexelOf(uint32_t ray) { return (((ray / RAYS_BY) * 4 + 2) * truth::SIDE) + ((ray % RAYS_BY) * 4) + 2; }
  // Onto the middles of the truth's texels, from the case's camera's side.
  [[nodiscard]] std::vector<helper::HitReadRay> Rays() const {
    std::vector<helper::HitReadRay> rays(size_t{RAYS_BY} * RAYS_BY);
    for (uint32_t ray = 0; ray < rays.size(); ++ray) {
      const double u = (static_cast<double>(TexelOf(ray) % truth::SIDE) + 0.5) / 128;
      const double v = (static_cast<double>(TexelOf(ray) / truth::SIDE) + 0.5) / 128;
      for (size_t axis = 0; axis < 3; ++axis) {
        const double place = ((1 - u - v) * made.places[0][axis]) + (u * made.places[1][axis]) + (v * made.places[2][axis]);
        rays[ray].origin[axis] = static_cast<float>(place + (0.5 * made.facing[axis]));
        rays[ray].direction[axis] = static_cast<float>(-made.facing[axis]);
      }
      rays[ray].reach = 1.f;
    }
    return rays;
  }
};

// The scene's next frame with the case's triangle alone (or `draws` of it), its textures on the card.
std::vector<helper::HitReadDecoded> TraceCase(Scene* scene, WriterCase* writer, Mesh* mesh, decode_bench::Bench* bench, const SmoothMaps& maps, std::span<const helper::HitReadRay> rays, bool wait,
                                              std::vector<Draw> draws = {}) {
  if (draws.empty()) {
    draws.push_back({.mesh = mesh, .copies = {writer->copy}});
  }
  for (uint32_t tries = 0; tries < 400; ++tries) {
    if (tries != 0) writer->DrawGame(scene, bench, maps, nullptr, nullptr);
    scene->Ask(rays, 0u, true);
    if (!scene->Trace(draws, 8)) End(std::format("0x{:08X} was not traced: {}", writer->given.hash, bridge_api::bridge.status));
    const auto answers = scene->Decoded(rays.size());
    ++scene->frame;
    if (!wait || std::ranges::none_of(answers, [](const auto& answer) { return (answer.state & helper::HIT_READ_MISSING) != 0; })) return answers;
    Sleep(5);
  }
  End(std::format("0x{:08X}: its textures never came", writer->given.hash));
}

constexpr uint32_t MIP_WAIT_FRAMES = 2000;  // every mip of the ground's 43 textures comes in steps

// Whether each of the writers' surfaces reads at a path's hit as the game's own pixel shader draws it: tw_rt_material's bars (D1, D2), with
// the words, textures, address modes and constants that came through the add-on, the bridge and the helper.
int DecodedCell(Scene* scene, const std::filesystem::path& shaders) {
  const std::string_view wanted = (GetEnvironmentVariableW(L"RENODX_TW_NO_DXR12", nullptr, 0) == 0 ? "DXR 1.2" : "DXR 1.1");
  if (const std::string status = bridge_api::bridge.shared->rt_status; status.find(wanted) == std::string::npos) {
    std::printf("  BAD: this cell is for %s, the helper: %s\n", wanted.data(), status.c_str());
    return 1;
  }
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 64, 1, 4);
  // A leaf's colour map: 512 texels wide, 20 of alpha more from mip to mip. Half of the rays are as long as makes 16 pixels of the camera's
  // LEAF_LEVELS[0] there, half LEAF_LEVELS[1]; the path's cone is so wide that the colour is read from the last mip a hit reads, 5.
  constexpr std::array<uint8_t, 10> LEAF_ALPHAS = {60, 80, 100, 120, 140, 160, 180, 200, 220, 240};
  constexpr std::array<double, 2> LEAF_LEVELS = {2.4, 4.6};
  constexpr float WIDE_CONE = 6.f;
  constexpr uint32_t LEAF_WAIT_FRAMES = 400;
  const double pixel_angle = std::atan(2. / (HEIGHT * std::hypot(Scene::VIEW_PROJECTION[4], Scene::VIEW_PROJECTION[5], Scene::VIEW_PROJECTION[6])));
  SmoothMaps leaf_maps;
  leaf_maps.Make(scene->device.Get(), 64, 1, 3, LEAF_ALPHAS);
  uint32_t leaves = 0;
  uint32_t thick_wrong = 0;  // hits on leaves
  uint32_t cut_other = 0;    // those whose cutting alpha is another one: the control that the two can be told apart
  double longest = 0;        // of the rays onto leaves
  scene->grass_whole = true;
  scene->surfaces.grass_fade = -1.f;
  scene->kept_frames = 1;
  scene->keeps_undrawn = false;  // the case before stands on in some of the next one's rays, whose textures are there at once
  std::array<uint32_t, material::LAYOUT_COUNT> layouts = {};
  std::array<uint32_t, material::LAYOUT_COUNT> turned_layouts = {};
  uint32_t turned_wrong = 0;
  uint32_t failed = 0;
  uint32_t asked = 0;
  uint32_t key = 20000;
  constexpr uint32_t TOLD = 30;  // more are not told, and the run is red whatever the other writers give: it ends there
  for (const auto& writer : material::WRITER_FORMS) {
    if (failed > TOLD) break;
    if ((writer.form & MATERIAL_KIND) == MATERIAL_KIND_ROCK) continue;  // cell rock
    decode_bench::Differences all;
    uint32_t strange = 0;
    bool made = true;
    const auto turns = [](const material::Input& input) {
      return input.source == material::Source::VERTEX && (input.turn == material::Turn::BY_ROWS || input.turn == material::Turn::GRASS)
             && (input.encoding == material::Encoding::DIRECTION || input.encoding == material::Encoding::VECTOR || input.encoding == material::Encoding::FLOAT_VECTOR);
    };
    // Dry; rain and half faded, snow, or snow with rain where the instance takes none; dry again, on the turned second copy.
    for (const auto& [run, turned] : {std::pair{size_t{0}, false}, {std::array<size_t, 3>{1, 2, 9}[asked % 3], false}, {size_t{0}, true}}) {
      if (turned && std::ranges::none_of(material::LAYOUT_INPUTS[static_cast<size_t>(material::LayoutOf(*material::FamilyOf(writer.hash)))], turns)) continue;
      WriterCase one;
      one.all_packs = true;
      one.turned = turned;
      std::string error;
      made = one.Make(&bench, shaders, writer, decode_bench::RUNS[run], {}, &error);
      if (!made) {
        if (!error.empty()) {
          ++failed;
          std::printf("  0x%08X not drawn: %s\n", writer.hash, error.c_str());
        }
        break;
      }
      ++layouts[static_cast<size_t>(one.shader.layout)];
      std::vector<decode_bench::Truth> truth;
      std::vector<uint8_t> left_out;
      one.DrawGame(scene, &bench, maps, &truth, &left_out);
      Mesh mesh = {.key = ++key, .given = &one.given};
      auto rays = one.Rays();
      const auto first = static_cast<uint32_t>(rays.size());
      const auto answers = TraceCase(scene, &one, &mesh, &bench, maps, rays, true, turned ? std::vector<Draw>{{.mesh = &mesh, .copies = {one.first, one.copy}}} : std::vector<Draw>{});
      std::vector<decode_bench::Truth> there;
      std::vector<uint8_t> out;
      std::vector<decode_bench::Result> results;
      const uint32_t strange_before = strange;
      for (uint32_t ray = 0; ray < first; ++ray) {
        const auto& answer = answers[ray];
        const auto toward = [&](const std::array<float, 3>& normal) { return -((normal[0] * rays[ray].direction[0]) + (normal[1] * rays[ray].direction[1]) + (normal[2] * rays[ray].direction[2])); };
        if ((answer.state & helper::HIT_READ_THERE) == 0 || answer.form != one.form || !(toward(answer.face) > 0.9999f) || !(toward(answer.shading) > 0.f)) ++strange;
        there.push_back(truth[WriterCase::TexelOf(ray)]);
        out.push_back(left_out[WriterCase::TexelOf(ray)]);
        results.push_back(std::bit_cast<decode_bench::Result>(answer.result));
      }
      const auto differences = decode_bench::Compare(one.shader, there, out, results);
      if (turned) {
        ++turned_layouts[static_cast<size_t>(one.shader.layout)];
        turned_wrong += (strange != strange_before || differences.wrong + differences.cut_wrong != 0) ? 1u : 0u;
      }
      all.Add(differences);
    }
    if (!made) continue;
    const uint32_t kind = writer.form & MATERIAL_KIND;
    if (kind == MATERIAL_KIND_LEAF || kind == MATERIAL_KIND_GRASS || kind == MATERIAL_KIND_BILLBOARD || kind == MATERIAL_KIND_CAMPAIGN_PLANT || kind == MATERIAL_KIND_CAMPAIGN_TREE) {
      WriterCase leaf;
      leaf.all_packs = true;
      std::string error;
      if (!leaf.Make(&bench, shaders, writer, decode_bench::RUNS[1], {}, &error)) End(error);
      leaf.DrawGame(scene, &bench, leaf_maps, nullptr, nullptr);
      Mesh mesh = {.key = ++key, .given = &leaf.given};
      // Texels a metre: the root of the triangle's area in the map over that in the world.
      const bool halves = leaf.shader.layout == material::Layout::BRANCH || leaf.shader.layout == material::Layout::LEAF;
      const auto uv_of = [&](size_t corner) {
        const auto& words = leaf.given.corners[corner];
        using DirectX::PackedVector::XMConvertHalfToFloat;
        if (halves) return std::array<double, 2>{XMConvertHalfToFloat(static_cast<uint16_t>(words[0])), XMConvertHalfToFloat(static_cast<uint16_t>(words[0] >> 16))};
        return std::array<double, 2>{std::bit_cast<float>(words[0]), std::bit_cast<float>(words[1])};
      };
      const std::array<std::array<double, 2>, 3> uvs = {uv_of(0), uv_of(1), uv_of(2)};
      const double uv_area = std::abs(((uvs[1][0] - uvs[0][0]) * (uvs[2][1] - uvs[0][1])) - ((uvs[2][0] - uvs[0][0]) * (uvs[1][1] - uvs[0][1])));
      const auto& places = leaf.made.places;
      double squared = 0;
      for (size_t axis = 0; axis < 3; ++axis) {
        const size_t a = (axis + 1) % 3;
        const size_t b = (axis + 2) % 3;
        const double part = ((places[1][a] - places[0][a]) * (places[2][b] - places[0][b])) - ((places[1][b] - places[0][b]) * (places[2][a] - places[0][a]));
        squared += part * part;
      }
      const double texels = static_cast<double>(1u << (LEAF_ALPHAS.size() - 1)) * std::sqrt(uv_area / std::sqrt(squared));
      auto rays = leaf.Rays();
      for (size_t ray = 0; ray < rays.size(); ++ray) {
        const double length = std::exp2(LEAF_LEVELS[ray % 2]) / (16. * pixel_angle * texels);
        for (size_t axis = 0; axis < 3; ++axis) rays[ray].origin[axis] += static_cast<float>((length - 0.5) * leaf.made.facing[axis]);
        rays[ray].reach = static_cast<float>(length + 0.5);
        rays[ray].ring = std::bit_cast<uint32_t>(WIDE_CONE);
        longest = std::max(longest, length);
      }
      auto answers = TraceCase(scene, &leaf, &mesh, &bench, leaf_maps, rays, true);
      const auto coarse = [](const helper::HitReadDecoded& answer) { return answer.finest[0] != 0; };
      for (uint32_t frame = 0; frame < LEAF_WAIT_FRAMES && std::ranges::any_of(answers, coarse); ++frame) {
        Sleep(5);
        leaf.DrawGame(scene, &bench, leaf_maps, nullptr, nullptr);
        answers = TraceCase(scene, &leaf, &mesh, &bench, leaf_maps, rays, false);
      }
      uint32_t wrong = 0;
      double off = 0;
      for (size_t ray = 0; ray < answers.size(); ++ray) {
        const double want = LEAF_ALPHAS[0] + (LEAF_LEVELS[ray % 2] * (LEAF_ALPHAS[1] - LEAF_ALPHAS[0]));
        const double apart = ((answers[ray].state & helper::HIT_READ_THERE) != 0 ? std::abs((answers[ray].opacity * 255.) - want) : 255.);
        off = std::max(off, apart);
        wrong += apart <= 1. && !coarse(answers[ray]) ? 0u : 1u;
        cut_other += std::abs((std::bit_cast<decode_bench::Result>(answers[ray].result).alpha * 255.) - want) > 8. ? 1u : 0u;
      }
      ++leaves;
      thick_wrong += wrong;
      if (wrong != 0) std::printf("  0x%08X form %08X: %u hits without its colour map's finest mip or with another opacity than the map's at their length, %.1f of 255 off at most\n", writer.hash, writer.form, wrong, off);
    }
    ++asked;
    const bool loose = static_cast<double>(all.left_out) > decode_bench::LEFT_OUT * static_cast<double>(all.left_out + all.texels + all.cut);
    if (strange + all.wrong + all.cut_wrong == 0 && !loose) continue;
    if (++failed <= TOLD) {
      std::printf("  0x%08X form %08X: %u strange, %zu of %zu wrong, %zu cuts, %zu left out; off %.3f %.3f %.3f %.3f %.3f %.1f\n", writer.hash, writer.form, strange, all.wrong, all.texels, all.cut_wrong,
                  all.left_out, all.worst[0], all.worst[1], all.worst[2], all.worst[3], all.worst[4], all.worst[5]);
    }
  }
  const auto met = std::ranges::count_if(layouts, [](uint32_t count) { return count != 0; });
  std::printf("  %u writers over %td layouts, %u failed\n", asked, met, failed);
  const auto turned_of = [&](material::Layout layout) { return turned_layouts[static_cast<size_t>(layout)]; };
  std::printf("  %u units' writers, %u of grass, %u others on a turned second copy: %u wrong there\n", turned_of(material::Layout::UNIT), turned_of(material::Layout::GRASS),
              std::accumulate(turned_layouts.begin(), turned_layouts.end(), 0u) - turned_of(material::Layout::UNIT) - turned_of(material::Layout::GRASS), turned_wrong);
  std::printf("  %u writers of leaves, met from up to %.1f m: %u hits with a wrong opacity; %u whose cutting alpha is another one\n", leaves, longest, thick_wrong, cut_other);
  // Every layout but NONE and WATER, which no writer has.
  const bool passed = failed == 0 && leaves != 0 && thick_wrong == 0 && cut_other != 0 && turned_of(material::Layout::UNIT) != 0 && turned_of(material::Layout::GRASS) != 0 && asked > 300 && met == static_cast<ptrdiff_t>(material::LAYOUT_COUNT) - 2;
  std::printf("decoded: %s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// A still view of one opaque wall with a decal of an array's slice 2, for 40 s: the read mips stay on the card, the colour map's by its own
// count, the normal map's by its relation to that, the slices' by theirs.
int CountedCell(Scene* scene, const std::filesystem::path& shaders) {
  constexpr ULONGLONG STILL_MS = 40000;
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 512, 10);
  WriterCase wall;
  bool found = false;
  for (const auto& writer : material::WRITER_FORMS) {
    if ((writer.form & MATERIAL_KIND) != MATERIAL_KIND_RIGID || (writer.form & MATERIAL_DECAL_ARRAY) == 0 || (writer.form & MATERIAL_CUTS) != 0) continue;
    std::string error;
    WriterCase one;
    if (!one.Make(&bench, shaders, writer, decode_bench::RUNS[0], 2.f, &error)) continue;
    const auto has = [&](uint32_t map) { return one.shader.map.Slot(static_cast<material::Role>(map)) != material::NO_SLOT; };
    if (!has(MATERIAL_MAP_DIFFUSE) || !has(MATERIAL_MAP_NORMAL) || !has(MATERIAL_MAP_DECAL_DIFFUSES) || !has(MATERIAL_MAP_DECAL_NORMALS)) continue;
    wall = std::move(one);
    found = true;
    break;
  }
  if (!found) End("no opaque rigid writer with a decal array");
  wall.DrawGame(scene, &bench, maps, nullptr, nullptr);
  Mesh mesh = {.key = 20000, .given = &wall.given};
  const auto rays = wall.Rays();
  std::array<uint32_t, 4> now = {};
  std::array<uint32_t, 4> first = {};
  bool whole = false;
  ULONGLONG until = GetTickCount64() + STILL_MS;
  for (uint32_t frame = 0; GetTickCount64() < until; ++frame) {
    if (frame != 0) wall.DrawGame(scene, &bench, maps, nullptr, nullptr);
    if (frame % 64 == 0) {
      for (const uint32_t held : mesh.held.materials) {
        if (!scene->surfaces.KeepAll(held)) End("a held texture is gone");
      }
    }
    now = TraceCase(scene, &wall, &mesh, &bench, maps, rays, frame == 0)[rays.size() / 2].finest;
    if (!whole && std::ranges::all_of(now, [](uint32_t mip) { return mip == 0; })) {
      whole = true;
      first = now;
      until = GetTickCount64() + STILL_MS;
    }
    Sleep(15);
  }
  std::printf("  0x%08X: the finest mips of colour, normal, decal colour and decal normal after %llu s: %u %u %u %u (all there once: %s)\n", wall.given.hash, STILL_MS / 1000, now[0], now[1], now[2], now[3],
              whole ? "yes" : "no");
  const bool passed = whole && now == first;
  std::printf("counted: %s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}
// A wall of a writer with a map at the second UV under cones of known width: a second colour map (s_ambient_map) or, `dirt`, tiled dirt's clean mask (s_alpha_mask).
// That map has another brightness in each mip and lies four times as wide on the wall as the colour map: the mip a hit reads, out of its brightness against the same
// wall with a white map there, is worked out here from the second UV [RTXPT TexLODHelpers.hlsli:131-165]; the first UV's is two mips coarser.
// The mask x dims the colour by lerp(dirt.rgb, 1, saturate(x * lerp(1, dirt.a, x))) (the game's 0x5D0CAACC, instructions 36 to 43): under black dirt of alpha 1 by x
// itself, as the second colour map does.
// Bar, written before the first run: BAR of a mip at every ray.
int SecondCell(Scene* scene, const std::filesystem::path& shaders, bool dirt) {
  constexpr double BAR = 0.1;
  constexpr double LEVEL_BIAS = -2.;  // the textures', of the scene's request (Ground::Cones)
  constexpr UINT SIDE = 256;
  constexpr uint32_t MIPS = 9;
  constexpr int BRIGHTEST = 240;
  constexpr int STEP = 40;  // from one mip to the next, down to the fifth: no hit reads a coarser one
  constexpr float WIDER = 0.25f;
  const uint32_t form = (dirt ? MATERIAL_TILED_DIRT : MATERIAL_SECOND_COLOUR);
  const uint32_t map = (dirt ? MATERIAL_MAP_ALPHA_MASK : MATERIAL_MAP_SECOND_COLOUR);
  const char* const name = (dirt ? "clean mask" : "second colour map");
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 64, 1);
  scene->kept_frames = 1;
  scene->keeps_undrawn = false;
  WriterCase wall;
  for (const auto& writer : material::WRITER_FORMS) {
    if ((writer.form & form) == 0 || (writer.form & (MATERIAL_CUTS | MATERIAL_FIRE)) != 0) continue;
    WriterCase one;
    one.all_packs = true;
    std::string error;
    if (!one.Make(&bench, shaders, writer, decode_bench::RUNS[12], {}, &error)) End(error);  // dry, not burning
    wall = std::move(one);
    break;
  }
  if (wall.code.empty()) End(std::format("no opaque writer with a {}", name));
  std::array<std::array<double, 2>, 3> uvs = {};
  for (size_t corner = 0; corner < 3; ++corner) {
    for (size_t axis = 0; axis < 2; ++axis) {
      const float second = WIDER * std::bit_cast<float>(wall.given.corners[corner][axis]);
      wall.given.corners[corner][2 + axis] = std::bit_cast<uint32_t>(second);
      uvs[corner][axis] = second;
    }
  }
  std::array<decode_bench::Vector, 2> edges = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    edges[0][axis] = wall.made.places[1][axis] - wall.made.places[0][axis];
    edges[1][axis] = wall.made.places[2][axis] - wall.made.places[0][axis];
  }
  const double area = std::hypot((edges[0][1] * edges[1][2]) - (edges[0][2] * edges[1][1]), (edges[0][2] * edges[1][0]) - (edges[0][0] * edges[1][2]),
                                 (edges[0][0] * edges[1][1]) - (edges[0][1] * edges[1][0]));
  const double texels = SIDE * double{SIDE} * std::abs(((uvs[1][0] - uvs[0][0]) * (uvs[2][1] - uvs[0][1])) - ((uvs[2][0] - uvs[0][0]) * (uvs[1][1] - uvs[0][1])));

  const auto by_mip = [&](const std::function<uint8_t(uint32_t)>& brightness) {
    std::vector<std::vector<uint32_t>> levels;
    std::vector<D3D11_SUBRESOURCE_DATA> data;
    for (uint32_t mip = 0; mip < MIPS; ++mip) {
      const auto& level = levels.emplace_back(size_t{SIDE >> mip} * (SIDE >> mip), 0xFF000000u | (brightness(mip) * 0x010101u));
      data.push_back({.pSysMem = level.data(), .SysMemPitch = (SIDE >> mip) * 4});
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = MIPS, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_IMMUTABLE,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    Check(scene->device->CreateTexture2D(&desc, data.data(), &texture), name);
    Check(scene->device->CreateShaderResourceView(texture.Get(), nullptr, &view), "its view");
    return view;
  };
  const auto white = by_mip([](uint32_t) { return uint8_t{255}; });
  const auto stepped = by_mip([](uint32_t mip) { return static_cast<uint8_t>(BRIGHTEST - (STEP * std::min(static_cast<int>(mip), 5))); });
  if (dirt) {
    maps.Put(MATERIAL_MAP_DETAIL, by_mip([](uint32_t) { return uint8_t{0}; }));
  }
  auto rays = wall.Rays();
  uint32_t key = 20000;
  bool passed = true;
  for (const double level : {1.5, 2.5}) {
    // The cone is half a metre long, straight onto the wall.
    const double width = std::exp2(level - LEVEL_BIAS) / std::sqrt(texels / area);
    for (auto& ray : rays) ray.ring = std::bit_cast<uint32_t>(static_cast<float>(width / 0.5));
    Mesh white_wall = {.key = ++key, .given = &wall.given};
    maps.Put(map, white);
    wall.DrawGame(scene, &bench, maps, nullptr, nullptr);
    const auto under_white = TraceCase(scene, &wall, &white_wall, &bench, maps, rays, true);
    Mesh stepped_wall = {.key = ++key, .given = &wall.given};
    maps.Put(map, stepped);
    double worst = 0;
    double mean = 0;
    for (uint32_t frame = 0; frame < MIP_WAIT_FRAMES; ++frame) {
      wall.DrawGame(scene, &bench, maps, nullptr, nullptr);
      const auto answers = TraceCase(scene, &wall, &stepped_wall, &bench, maps, rays, frame == 0);
      worst = 0;
      mean = 0;
      for (size_t ray = 0; ray < rays.size(); ++ray) {
        const auto& plain = under_white[ray];
        const auto channel = static_cast<size_t>(std::ranges::max_element(plain.result.begin(), plain.result.begin() + 3) - plain.result.begin());
        const double brightness = 255. * answers[ray].result[channel] / plain.result[channel];
        const double read = (BRIGHTEST - brightness) / STEP;
        const double off = std::abs(read - level);
        worst = (off <= worst ? worst : off);  // no number is the worst
        mean += read / static_cast<double>(rays.size());
        if ((plain.state & answers[ray].state & helper::HIT_READ_THERE) == 0) worst = MIPS;
      }
      if (worst <= BAR) break;
      Sleep(5);
    }
    std::printf("  0x%08X: mip %.1f of the %s asked, %.3f read, %.3f off at the most of %zu rays\n", wall.given.hash, level, name, mean, worst, rays.size());
    passed = passed && worst <= BAR;
  }
  std::printf("%s: %s\n", dirt ? "clean_mask" : "second", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// The ground's hits against the same join (rt_terrain_join.hlsli, whose formulas test\tw_terrain_bake holds against the game's own) run by D3D11
// over the add-on's own sums, constants and textures at the same places: what came through the bridge and the helper reads the same.
class Ground {
 public:
  static constexpr uint32_t SIDE = 64;  // a level's
  static constexpr uint32_t SLICES = 3;
  static constexpr uint32_t RAYS_BY = 5;       // a tile, each way
  static constexpr uint32_t SEA_TILE = 4;      // of the tiles that TraceCase draws
  static constexpr uint32_t TILES_SHOWN = 6;   // the first two over level 0 and 1, the last over level 2
  static constexpr uint32_t STEEP_TILE = 6;    // Cones' alone
  static constexpr uint32_t NO_GROUND = 2;     // Rays' last: the soldier's square, the leaf's
  static constexpr std::array<float, 3> VIEW = {0.f, -0.5f, 0.866f};  // the camera's, as the TDD mod's join measures its depth
  bridge_api::GroundRequest request;
  bool sea_was_drawn = true;
  std::array<float, 3> camera = {1006.f, 12.f, -20.f};  // before SetConstants
  // The campaign's fog of war, as shroud_PS has it.
  struct Fog {
    std::array<float, 4> bounds;
    std::array<float, 2> inset;
  };

  void Make(Scene* scene) {
    device_ = scene->device;
    context_ = scene->context;
    MakeSums(1);
    MakeMaps(false);
    const std::filesystem::path path = std::filesystem::path(__FILE__).parent_path().parent_path() / "tw_terrain_bake" / "join_probe.cs_5_0.hlsl";
    tw_ssr_test::RelativeInclude includes(path.parent_path());
    const D3D_SHADER_MACRO macros[] = {{"HITS", "1"}, {}};
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    if (const HRESULT result = D3DCompileFromFile(path.c_str(), macros, &includes, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors); FAILED(result)) {
      End(errors ? static_cast<const char*>(errors->GetBufferPointer()) : "the join's probe does not compile", result);
    }
    Check(device_->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &probe_), "the join's probe");
    for (const bool wraps : {true, false}) {
      const auto mode = wraps ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
      const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = mode, .AddressV = mode, .AddressW = mode, .MaxLOD = D3D11_FLOAT32_MAX};
      Check(device_->CreateSamplerState(&sampler, &samplers_[wraps ? 0 : 1]), "a sampler");
    }
  }

  // The maps: whole colours from texel to texel; the arrays' slices differ; the whole map's blend names layers 0 to 3. `by_mip`: 256 texels a side,
  // nearly one brightness a mip, a step of STEP from one to the next.
  void MakeMaps(bool by_mip) {
    constexpr uint32_t STEP = 45;
    for (uint32_t map = 0; map < maps_.size(); ++map) {
      const bool is_array = map == 9 || map == 10;
      const bool is_blend = map == GROUND_MAP_GLOBAL_BLEND;
      const bool is_shroud = map == GROUND_MAP_SHROUD;  // a ramp to the far corner
      const uint32_t texels = (is_shroud ? 64u : by_mip ? 256u : 16u);
      const uint32_t mips = (is_shroud ? 1u : by_mip ? 9u : 5u);
      const uint32_t layers = is_array ? 16u : 1u;
      const uint32_t bytes = is_blend || is_shroud ? 1u : 4u;
      std::vector<std::vector<uint8_t>> levels;
      std::vector<D3D11_SUBRESOURCE_DATA> data;
      for (uint32_t layer = 0; layer < layers; ++layer) {
        for (uint32_t mip = 0; mip < mips; ++mip) {
          const uint32_t side = texels >> mip;
          auto& level = levels.emplace_back(size_t{side} * side * bytes);
          for (uint32_t at = 0; at < level.size(); ++at) {
            const uint32_t noise = Noise((map * 1000003u) + (layer * 10007u) + (mip * 1009u) + at);
            const uint32_t colour = (by_mip ? 30u + (STEP * std::min(mip, 4u)) + (noise % 24u) : 40u + (noise % 176u));
            level[at] = static_cast<uint8_t>(is_shroud ? 60u + (195u * ((at % side) + (at / side)) / (2u * (side - 1u))) : is_blend ? noise % 4u : colour);
          }
          data.push_back({.pSysMem = level.data(), .SysMemPitch = side * bytes});
        }
      }
      const D3D11_TEXTURE2D_DESC desc = {.Width = texels, .Height = texels, .MipLevels = mips, .ArraySize = layers, .Format = is_shroud ? DXGI_FORMAT_A8_UNORM : is_blend ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      ComPtr<ID3D11Texture2D> texture;
      Check(device_->CreateTexture2D(&desc, data.data(), &texture), "a ground map");
      const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY, .Texture2DArray = {.MipLevels = mips, .ArraySize = layers}};
      Check(device_->CreateShaderResourceView(texture.Get(), is_array ? &view : nullptr, maps_[map].ReleaseAndGetAddressOf()), "a ground map's view");
    }
  }

  // New sums, as after a change of the levels' number.
  void MakeSums(uint32_t generation) {
    request.generation = generation;
    request.size = SIDE;
    request.levels = {{{1006.f, 1.f, 4.f, 1.f}, {1006.f, 1.f, 8.f, 1.f}, {1006.f, 1.f, 16.f, 1.f}}};
    for (uint32_t sum = 0; sum < sums_.size(); ++sum) {
      std::vector<std::vector<uint16_t>> levels;
      std::vector<D3D11_SUBRESOURCE_DATA> data;
      for (uint32_t slice = 0; slice < SLICES; ++slice) {
        auto& level = levels.emplace_back(size_t{SIDE} * SIDE * 4);
        for (uint32_t at = 0; at < level.size(); ++at) {
          const uint32_t channel = at % 4;
          // Blocks of 8 texels alike, so that the values stay far from the steps between them; every seventh block has nothing.
          const uint32_t block = ((at / 4 % SIDE) / 8) + ((at / 4 / SIDE / 8) * 8);
          const float noise = static_cast<float>(Noise((generation * 7919u) + (sum * 104729u) + (slice * 1299709u) + (block * 31u) + channel) % 1000u) * 0.001f;
          float value = 0.2f + (0.6f * noise);
          if (sum == 1 && channel != 1) {
            value = noise - 0.5f;
          }
          if (channel == 3) {
            value = 1.f + noise;
          }
          level[at] = DirectX::PackedVector::XMConvertFloatToHalf(block % 7 == 3 ? 0.f : value);
        }
        data.push_back({.pSysMem = level.data(), .SysMemPitch = SIDE * 8});
      }
      const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = SLICES, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
                                         .MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED};
      Check(device_->CreateTexture2D(&desc, data.data(), sums_[sum].ReleaseAndGetAddressOf()), "a sum");
      Check(device_->CreateShaderResourceView(sums_[sum].Get(), nullptr, sum_views_[sum].ReleaseAndGetAddressOf()), "a sum's view");
      request.sums[sum] = sums_[sum].Get();
    }
  }

  // The game's constants for one state of the weather.
  void SetConstants(bool rains, bool snows, const Fog* fog = nullptr) {
    std::array<std::vector<std::array<float, 4>>, GROUND_BUFFER.size()> values;
    for (size_t index = 0; index < values.size(); ++index) values[index].resize(GROUND_BUFFER[index]);
    values[0][0] = {camera[0], camera[1], camera[2], 0.f};
    for (size_t axis = 0; axis < VIEW.size(); ++axis) values[0][13 + axis] = {0.f, 0.f, VIEW[axis], 0.f};
    values[1][0] = {0.3f, 0.2f, 0.f, 0.f};
    values[1][1] = {snows ? 0.8f : 0.f, std::bit_cast<float>(rains ? 1u : 0u), 0.f, 0.f};
    values[1][2] = {0.f, 0.f, 0.3f, 0.2f};
    values[1][3] = {0.4f, 0.f, 0.f, 0.f};
    values[2][3] = {2400.f, 2000.f, 1900.f, 1700.f};
    values[2][4] = {0.f, 2.f, 1.f, 1.f};
    values[3][0] = {30.f, 3.1f, 0.f, 0.6f};
    values[3][1] = {60.f, 1.7f, 0.5f, 0.f};
    values[3][2] = {0.5f, 0.3f, 0.f, 0.f};
    values[3][4] = {0.8f, 0.6f, 0.f, 0.f};
    values[3][5] = {0.f, 10.f, 60.f, 0.f};
    values[3][7] = {0.5f, 0.f, 200.f, 0.f};
    for (size_t at = 1; at < 404; ++at) values[4][at][0] = 2.3f + (0.7f * static_cast<float>(at % 5));
    // g_sea_texture_index: no join reads it, the game's buffer there may hold anything.
    values[4][404] = {0.f, 0.f, 0.f, 0.f};
    for (size_t at = 0; at < values[5].size(); ++at) values[5][at][0] = static_cast<float>(at % 3);
    for (size_t at = 0; at < values[6].size(); ++at) values[6][at][0] = static_cast<float>((at * 5) % 13);
    if (fog != nullptr) {
      values[7][0][0] = 1.f;
      values[7][1] = fog->bounds;
      values[7][4] = {fog->inset[0], fog->inset[1], 0.f, 0.f};
    }
    for (size_t index = 0; index < values.size(); ++index) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(values[index].size() * 16), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values[index].data()};
      Check(device_->CreateBuffer(&desc, &data, constants_[index].ReleaseAndGetAddressOf()), "the ground's constants");
      if (index != 4) continue;
      values[4][404] = {2.f, 1.f, 0.f, 0.f};
      Check(device_->CreateBuffer(&desc, &data, sea_constants_.ReleaseAndGetAddressOf()), "the sea bed's constants");
    }
  }

  // As addon.cpp TakeGround, for the frame that is sent next.
  void Give(Scene* scene) const {
    bridge_api::GroundRequest given = request;
    const uint32_t held = std::atomic_ref(bridge_api::bridge.shared->rt_ground_held).load(std::memory_order_acquire);
    given.send_sums = given.size != 0 && held != given.generation;
    std::array<ID3D11Buffer*, GROUND_BUFFER.size()> constants;
    std::array<ID3D11ShaderResourceView*, GROUND_MAP_COUNT> maps;
    std::ranges::transform(constants_, constants.begin(), [](const auto& buffer) { return buffer.Get(); });
    std::ranges::transform(maps_, maps.begin(), [](const auto& view) { return view.Get(); });
    scene->surfaces.TakeGround(scene->context.Get(), given, constants, sea_was_drawn ? sea_constants_.Get() : nullptr, maps);
  }

  [[nodiscard]] ID3D11ShaderResourceView* ShroudMap() const { return maps_[GROUND_MAP_SHROUD].Get(); }
  [[nodiscard]] ID3D11SamplerState* Clamping() const { return samplers_[1].Get(); }

  // A place a ray meets and the width of its cone on the ground in metres, negative on the sea's bed.
  using Place = std::array<float, 4>;
  static Place PlaceOf(const helper::HitReadRay& ray, float distance, float footprint) {
    return {ray.origin[0] + (distance * ray.direction[0]), ray.origin[1] + (distance * ray.direction[1]), ray.origin[2] + (distance * ray.direction[2]), footprint};
  }
  struct Cast {
    std::vector<helper::HitReadRay> rays;
    std::vector<Place> places;  // of the rays that meet ground, the first ones
  };

  // Straight down onto the tiles, then onto NO_GROUND squares that are none.
  [[nodiscard]] static Cast Rays() {
    Cast cast;
    for (uint32_t ray = 0; ray < (TILES_SHOWN * RAYS_BY * RAYS_BY) + NO_GROUND; ++ray) {
      const uint32_t tile = ray / (RAYS_BY * RAYS_BY);
      const uint32_t beside = ray - std::min(ray, TILES_SHOWN * RAYS_BY * RAYS_BY);
      const float x = (tile == TILES_SHOWN ? 900.f + (4.f * static_cast<float>(beside)) : 1000.f + (3.f * static_cast<float>(tile))) + 0.23f + (0.37f * static_cast<float>(ray % RAYS_BY));
      cast.rays.push_back({.origin = {x, 1.f, 0.21f + (0.39f * static_cast<float>(ray / RAYS_BY % RAYS_BY))}, .reach = 2.f, .direction = {0.f, -1.f, 0.f}});
      if (tile != TILES_SHOWN) {
        cast.places.push_back(PlaceOf(cast.rays.back(), 1.f, tile == SEA_TILE ? -1e-5f : 1e-5f));
      }
    }
    return cast;
  }

  // Cones of `angle` a metre long onto flat ground, the steep tile and the sea's bed, straight down and slanted. Their width over the world's x and
  // z [RTXPT TexLODHelpers.hlsli:131-165]: the cone's, by the textures' level bias of the scene's request (an output of twice the render size: -2),
  // by the root of the triangle's share of the flat ground over its share across the ray.
  [[nodiscard]] static Cast Cones(float angle) {
    constexpr float LEVEL_BIAS = -2.f;
    constexpr uint32_t BY = 3;
    Cast cast;
    for (const uint32_t tile : {0u, STEEP_TILE, SEA_TILE}) {
      const float steep = (tile == STEEP_TILE ? Scene::STEEP : 0.f);
      const float up = 1.f / std::sqrt(1.f + (steep * steep));  // its normal: -steep * up, up, 0
      for (const auto& direction : {std::array{0.f, -1.f, 0.f}, std::array{0.6f, -0.8f, 0.f}}) {
        for (uint32_t at = 0; at < BY * BY; ++at) {
          const float along = 0.31f + (0.57f * static_cast<float>(at % BY));
          const std::array<float, 3> place = {1000.f + (3.f * static_cast<float>(tile)) + along, steep * along, 0.27f + (0.61f * static_cast<float>(at / BY))};
          cast.rays.push_back({.origin = {place[0] - direction[0], place[1] - direction[1], place[2] - direction[2]}, .reach = 2.f, .direction = direction,
                               .ring = std::bit_cast<uint32_t>(angle)});
          const float across = std::abs((-steep * up * direction[0]) + (up * direction[1]));
          const float footprint = angle * std::exp2(LEVEL_BIAS) * std::sqrt(up / across);
          cast.places.push_back({place[0], place[1], place[2], tile == SEA_TILE ? -footprint : footprint});
        }
      }
    }
    return cast;
  }

  // A rock's own targets at the rays, and rt_terrain_bake.hpp's word of its blend state.
  struct Rock {
    std::array<std::vector<decode_bench::Floats>, 3> targets;
    uint32_t blends = 0;
  };

  using Answer = std::array<float, 12>;  // colour and gloss; normal and reflectance; the third target
  static Answer AnswerOf(const helper::HitReadDecoded& decoded) {
    // bench.hpp Result: colour, alpha, normal, gloss, specular, reflectance.
    const auto& got = decoded.result;
    return {got[0], got[1], got[2], got[7], got[4], got[5], got[6], got[11], got[8], got[9], got[10], 0.f};
  }
  // The one colour of a hit without metal against colour x (1 - reflectance) / (1 - F0), and how far the weight 1 - F0 would be from that.
  static std::array<float, 2> SurfaceOff(const helper::HitReadDecoded& decoded) {
    const auto& got = decoded.result;  // specular 8 to 10, reflectance 11, base colour 16 to 18, metalness 19
    if (got[19] != 0.f) return {};
    const float f0 = got[11] * std::max({got[8], got[9], got[10]});
    const float rest = 1.f - std::min(f0, 0.04f);
    std::array<float, 2> off = {};
    for (size_t channel = 0; channel < 3; ++channel) {
      const float right = std::min(got[channel] * (1.f - got[11]) / rest, 1.f);
      off[0] = std::max(off[0], std::abs(got[16 + channel] - right));
      off[1] = std::max(off[1], std::abs(std::min(got[channel] * (1.f - f0) / rest, 1.f) - right));
    }
    return off;
  }
  // The largest difference of a value, and the degrees between the normals.
  static std::array<float, 2> Apart(const Answer& a, const Answer& b) {
    float value = 0.f;
    for (const size_t at : {0, 1, 2, 3, 7, 8, 9, 10}) {
      const float difference = std::abs(a[at] - b[at]);
      value = std::max(value, std::isfinite(difference) ? difference : 1.f);
    }
    const float cosine = (a[4] * b[4]) + (a[5] * b[5]) + (a[6] * b[6]);
    return {value, std::isfinite(cosine) ? std::acos(std::clamp(cosine, -1.f, 1.f)) * 57.29578f : 180.f};
  }

  // The game's own pixel shader of the sea's bed.
  void OpenSea(const std::filesystem::path& shaders) {
    std::ifstream file(shaders / "0x11866356.ps_4_1.cso", std::ios::binary);
    const std::vector<char> code(std::istreambuf_iterator<char>(file), {});
    if (code.empty()) End("the game's shader 0x11866356 is not there");
    Check(device_->CreatePixelShader(code.data(), code.size(), nullptr, &sea_shader_), "the sea bed's pixel shader");
    // Two by two pixels a place: the first lies on it, its neighbours a footprint further along x and z, so the game's own derivatives ask for the
    // level of that width.
    constexpr char CORNERS_OF_PLACES[] =
        "StructuredBuffer<float4> places : register(t0);"
        "void main(uint corner : SV_VertexID, uint place : SV_InstanceID, out float4 position : SV_Position, out float4 world : TEXCOORD0, out float fog : TEXCOORD1) {"
        "  uint count, stride; places.GetDimensions(count, stride);"
        "  float2 side = float2(corner & 1u, corner >> 1u);"
        "  position = float4((2.f * (float(place) + side.x) / float(count)) - 1.f, 1.f - (2.f * side.y), 0.5f, 1.f);"
        "  float2 off = abs(places[place].w) * ((2.f * side) - 0.5f);"
        "  world = float4(places[place].xyz + float3(off.x, 0.f, off.y), 1.f); fog = 0.f; }";
    const ComPtr<ID3DBlob> corners = Scene::Compile(CORNERS_OF_PLACES, "vs_5_0");
    Check(device_->CreateVertexShader(corners->GetBufferPointer(), corners->GetBufferSize(), nullptr, &sea_corners_), "the places' vertex shader");
    constexpr D3D11_RASTERIZER_DESC BOTH_SIDES = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    Check(device_->CreateRasterizerState(&BOTH_SIDES, &both_sides_), "a rasterizer state");
  }

  // What the game's own shader draws at each place as the sea's bed, out of its G-buffer: the root of the colour, the normal from 0 to 1.
  [[nodiscard]] std::vector<Answer> GameSea(std::span<const Place> places) const {
    const auto count = static_cast<UINT>(places.size());
    const D3D11_BUFFER_DESC places_desc = {.ByteWidth = count * 16, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
                                           .StructureByteStride = 16};
    const D3D11_SUBRESOURCE_DATA places_data = {.pSysMem = places.data()};
    ComPtr<ID3D11Buffer> places_buffer;
    ComPtr<ID3D11ShaderResourceView> places_view;
    Check(device_->CreateBuffer(&places_desc, &places_data, &places_buffer), "the bed's places");
    Check(device_->CreateShaderResourceView(places_buffer.Get(), nullptr, &places_view), "the bed's places");
    std::array<ComPtr<ID3D11Texture2D>, 3> textures;
    std::array<ComPtr<ID3D11RenderTargetView>, 3> targets;
    D3D11_TEXTURE2D_DESC desc = {.Width = count * 2, .Height = 2, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                 .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
    for (size_t target = 0; target < targets.size(); ++target) {
      Check(device_->CreateTexture2D(&desc, nullptr, &textures[target]), "the bed's target");
      Check(device_->CreateRenderTargetView(textures[target].Get(), nullptr, &targets[target]), "the bed's target");
    }
    context_->ClearState();
    const std::array<ID3D11RenderTargetView*, 3> bound = {targets[0].Get(), targets[1].Get(), targets[2].Get()};
    context_->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), nullptr);
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(desc.Width), .Height = static_cast<float>(desc.Height), .MaxDepth = 1.f};
    context_->RSSetViewports(1, &viewport);
    context_->RSSetState(both_sides_.Get());
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    context_->VSSetShader(sea_corners_.Get(), nullptr, 0);
    context_->VSSetShaderResources(0, 1, places_view.GetAddressOf());
    context_->PSSetShader(sea_shader_.Get(), nullptr, 0);
    const std::array<ID3D11Buffer*, 3> buffers = {constants_[0].Get(), constants_[7].Get(), sea_constants_.Get()};
    context_->PSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
    context_->PSSetShaderResources(0, 1, maps_[GROUND_MAP_SHROUD].GetAddressOf());
    context_->PSSetSamplers(0, 1, samplers_[1].GetAddressOf());
    context_->PSSetShaderResources(1, 1, maps_[9].GetAddressOf());
    context_->PSSetSamplers(1, 1, samplers_[0].GetAddressOf());
    context_->DrawInstanced(4, count, 0, 0);
    context_->ClearState();
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    std::array<std::vector<std::array<float, 4>>, 3> rows;
    for (size_t target = 0; target < targets.size(); ++target) {
      ComPtr<ID3D11Texture2D> staging;
      Check(device_->CreateTexture2D(&desc, nullptr, &staging), "the bed's answers");
      context_->CopyResource(staging.Get(), textures[target].Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Check(context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the bed's answers");
      const auto* const texels = static_cast<const std::array<float, 4>*>(mapped.pData);
      rows[target].assign(texels, texels + desc.Width);
      context_->Unmap(staging.Get(), 0);
    }
    std::vector<Answer> answers;
    for (size_t place = 0; place < places.size(); ++place) {
      const auto& normal = rows[0][place * 2];
      const auto& colour = rows[1][place * 2];
      const auto& third = rows[2][place * 2];
      answers.push_back({colour[0] * colour[0], colour[1] * colour[1], colour[2] * colour[2], normal[3], (normal[0] * 2.f) - 1.f, (normal[1] * 2.f) - 1.f, (normal[2] * 2.f) - 1.f, colour[3],
                         third[0], third[1], third[2], 0.f});
    }
    return answers;
  }

  // The reviewed join's answer at each place.
  [[nodiscard]] std::vector<Answer> Truth(std::span<const Place> places, bool has_levels, const Rock* rock = nullptr) const {
    struct Probe {
      std::array<std::array<float, 4>, 8> levels = {};
      std::array<std::array<float, 4>, 8> ranges = {};
      std::array<uint32_t, 2> size = {};
      float sum_size = 0.f;
      uint32_t join = 0;
      uint32_t rock_blends = 0;
      uint32_t global_blends = 0;
      uint32_t flags = 0;
      float spread = 0.f;
    } probe = {.join = request.join - 1, .global_blends = request.blends};
    if (has_levels) {
      probe.levels = request.levels;
    }
    if (rock != nullptr) {
      probe.rock_blends = rock->blends;
      probe.flags = 4;  // join_probe's FLAG_ROCK
    }
    const auto make = [&](const void* data, size_t bytes, UINT bind, UINT stride, D3D11_USAGE usage) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = usage, .BindFlags = bind, .CPUAccessFlags = usage == D3D11_USAGE_STAGING ? UINT{D3D11_CPU_ACCESS_READ} : 0u,
                                      .MiscFlags = stride != 0 ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u, .StructureByteStride = stride};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
      ComPtr<ID3D11Buffer> buffer;
      Check(device_->CreateBuffer(&desc, data != nullptr ? &initial : nullptr, &buffer), "a buffer of the probe's");
      return buffer;
    };
    std::vector<Answer> answers(places.size());
    const size_t bytes = answers.size() * sizeof(answers[0]);
    const auto probe_buffer = make(&probe, sizeof(probe), D3D11_BIND_CONSTANT_BUFFER, 0, D3D11_USAGE_DEFAULT);
    const auto places_buffer = make(places.data(), places.size() * 16, D3D11_BIND_SHADER_RESOURCE, 16, D3D11_USAGE_DEFAULT);
    const auto written = make(nullptr, bytes, D3D11_BIND_UNORDERED_ACCESS, 16, D3D11_USAGE_DEFAULT);
    const auto read = make(nullptr, bytes, 0, 0, D3D11_USAGE_STAGING);
    ComPtr<ID3D11ShaderResourceView> places_view;
    ComPtr<ID3D11UnorderedAccessView> written_view;
    Check(device_->CreateShaderResourceView(places_buffer.Get(), nullptr, &places_view), "the places");
    Check(device_->CreateUnorderedAccessView(written.Get(), nullptr, &written_view), "the probe's answers");
    std::array<ID3D11Buffer*, GROUND_BUFFER.size() + 1> buffers;
    std::ranges::transform(constants_, buffers.begin(), [](const auto& buffer) { return buffer.Get(); });
    buffers[4] = sea_constants_.Get();  // the join's own but for the sea's number
    buffers.back() = probe_buffer.Get();
    // join_probe's t0 to t2 the sums, t3 to t11 the maps up to the snow's, then both arrays, the low normals and the whole map's blend; t33 the fog of war's.
    std::array<ID3D11ShaderResourceView*, 16> views;
    std::ranges::transform(sum_views_, views.begin(), [](const auto& view) { return view.Get(); });
    std::ranges::transform(std::span(maps_).first(GROUND_MAP_SHROUD), views.begin() + 3, [](const auto& view) { return view.Get(); });
    context_->CSSetShader(probe_.Get(), nullptr, 0);
    context_->CSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
    context_->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    context_->CSSetShaderResources(32, 1, places_view.GetAddressOf());
    context_->CSSetShaderResources(33, 1, maps_[GROUND_MAP_SHROUD].GetAddressOf());
    for (UINT target = 0; rock != nullptr && target < 3; ++target) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = static_cast<UINT>(places.size()), .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = rock->targets[target].data(), .SysMemPitch = desc.Width * 16};
      ComPtr<ID3D11Texture2D> texture;
      ComPtr<ID3D11ShaderResourceView> view;
      Check(device_->CreateTexture2D(&desc, &data, &texture), "a rock's target");
      Check(device_->CreateShaderResourceView(texture.Get(), nullptr, &view), "a rock's target");
      context_->CSSetShaderResources(29 + target, 1, view.GetAddressOf());
    }
    const std::array<ID3D11SamplerState*, 2> samplers = {samplers_[0].Get(), samplers_[1].Get()};
    context_->CSSetSamplers(0, 2, samplers.data());
    context_->CSSetUnorderedAccessViews(3, 1, written_view.GetAddressOf(), nullptr);
    context_->Dispatch(static_cast<UINT>(places.size() + 63) / 64, 1, 1);
    context_->ClearState();
    context_->CopyResource(read.Get(), written.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Check(context_->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the probe's answers");
    std::memcpy(answers.data(), mapped.pData, bytes);
    context_->Unmap(read.Get(), 0);
    return answers;
  }

 private:
  static constexpr auto GROUND_BUFFER = material::GROUND_BUFFER_REGISTERS;
  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  std::array<ComPtr<ID3D11Texture2D>, 3> sums_;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> sum_views_;
  std::array<ComPtr<ID3D11ShaderResourceView>, GROUND_MAP_COUNT> maps_;
  std::array<ComPtr<ID3D11Buffer>, GROUND_BUFFER.size()> constants_;
  ComPtr<ID3D11Buffer> sea_constants_;  // the array's, as the sea bed's own draw has them
  ComPtr<ID3D11PixelShader> sea_shader_;
  ComPtr<ID3D11VertexShader> sea_corners_;
  ComPtr<ID3D11RasterizerState> both_sides_;
  std::array<ComPtr<ID3D11SamplerState>, 2> samplers_;  // wrapping, clamping
  ComPtr<ID3D11ComputeShader> probe_;
};

// A run that has said BAD is red whatever comes: a later wait lasts this many frames at most (a planted fault waited each one out, 2.5 min).
constexpr uint32_t RED_WAIT_FRAMES = 20;

// Bars, written before the first run: every value within one 8-bit code (1/255), the normal within half a degree, at every ray; against the game's
// own shader of the sea's bed 2/255 and a degree (its colour is a root).
int GroundCell(Scene* scene, const std::filesystem::path& shaders) {
  constexpr float VALUE_BAR = 1.f / 255.f;
  constexpr float NORMAL_BAR = 0.5f;
  constexpr float GAME_VALUE_BAR = 2.f / 255.f;
  constexpr float GAME_NORMAL_BAR = 1.f;
  constexpr uint32_t WAIT_FRAMES = 400;
  constexpr uint32_t SENT_AGAIN_FRAMES = bridge_api::GROUND_RESEND_FRAMES + 8;
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 512, 10);
  // Any placed draw: the helper makes the materials' room with the first one.
  WriterCase wall;
  bool found = false;
  for (const auto& writer : material::WRITER_FORMS) {
    std::string error;
    if ((writer.form & MATERIAL_KIND) == MATERIAL_KIND_RIGID && wall.Make(&bench, shaders, writer, decode_bench::RUNS[0], 2.f, &error)) {
      found = true;
      break;
    }
    wall = {};
  }
  if (!found) End("no rigid writer");
  Mesh mesh = {.key = 20000, .given = &wall.given};
  Ground ground;
  ground.Make(scene);
  ground.OpenSea(shaders);
  scene->before_request = [&] { ground.Give(scene); };
  Ground::Cast cast = Ground::Rays();
  const auto trace = [&] {
    wall.DrawGame(scene, &bench, maps, nullptr, nullptr);
    return TraceCase(scene, &wall, &mesh, &bench, maps, cast.rays, false);
  };
  const auto is_there = [](const helper::HitReadDecoded& answer) { return (answer.state & helper::HIT_READ_THERE) != 0; };
  const auto held = [] { return std::atomic_ref(bridge_api::bridge.shared->rt_ground_held).load(std::memory_order_acquire); };
  bool passed = true;
  const auto say = [&](bool good, const std::string& what) {
    std::printf("  %s: %s\n", good ? "ok" : "BAD", what.c_str());
    passed = passed && good;
  };
  // The largest differences to the truth, of the ground's rays and the sea bed's apart. A ray without a material counts as 1 and 180.
  struct Off {
    std::array<float, 2> value = {};
    std::array<float, 2> degrees = {};
    std::array<float, 2> spread = {};  // of the truth's own red: a truth that is one colour shows nothing
  };
  const auto compare = [&](std::span<const helper::HitReadDecoded> answers, std::span<const Ground::Answer> truth) {
    Off off;
    std::array<std::array<float, 2>, 2> ends = {{{2.f, -1.f}, {2.f, -1.f}}};
    for (size_t ray = 0; ray < cast.places.size(); ++ray) {
      const size_t part = cast.places[ray][3] < 0.f ? 1 : 0;
      ends[part] = {std::min(ends[part][0], truth[ray][0]), std::max(ends[part][1], truth[ray][0])};
      if (!is_there(answers[ray])) {
        off.value[part] = 1.f;
        off.degrees[part] = 180.f;
        continue;
      }
      const auto [value, degrees] = Ground::Apart(Ground::AnswerOf(answers[ray]), truth[ray]);
      off.value[part] = std::max(off.value[part], value);
      off.degrees[part] = std::max(off.degrees[part], degrees);
    }
    for (size_t part = 0; part < 2; ++part) off.spread[part] = ends[part][1] - ends[part][0];
    return off;
  };
  float other_weight = 0.f;
  const auto judge = [&](const std::string& what, std::span<const helper::HitReadDecoded> answers, bool has_levels) {
    const Off off = compare(answers, ground.Truth(cast.places, has_levels));
    for (size_t part = 0; part < 2; ++part) {
      say(off.value[part] <= VALUE_BAR && off.degrees[part] <= NORMAL_BAR && off.spread[part] > 4.f * VALUE_BAR,
          std::format("{}, {}: {:.5f} off at most, normals {:.3f} degrees, the truth spans {:.3f}", what, part == 0 ? "the ground" : "the sea's bed", off.value[part], off.degrees[part], off.spread[part]));
    }
    float surface_off = 0.f;
    for (const auto& answer : answers.first(cast.places.size())) {
      const auto [ours, other] = Ground::SurfaceOff(answer);
      surface_off = std::max(surface_off, std::isfinite(ours) ? ours : 1.f);
      other_weight = std::max(other_weight, other);
    }
    say(surface_off <= 1e-5f, std::format("{}: the matte light by the reflectance, {:.1e} off", what, surface_off));
    const Off game = compare(answers, ground.GameSea(cast.places));
    say(game.value[1] <= GAME_VALUE_BAR && game.degrees[1] <= GAME_NORMAL_BAR && game.spread[1] > 2.f * GAME_VALUE_BAR,
        std::format("{}, the sea's bed against the game's own shader: {:.5f} off at most, normals {:.3f} degrees, the truth spans {:.3f}", what, game.value[1], game.degrees[1], game.spread[1]));
    if (answers.size() == cast.places.size()) return;
    constexpr auto NAMES = std::to_array<const char*>({"a wall whose word holds a mask's bits", "a masked leaf"});
    static_assert(NAMES.size() == Ground::NO_GROUND);
    for (size_t at = 0; at < NAMES.size(); ++at) {
      say((answers[cast.places.size() + at].state & (helper::HIT_READ_MET | helper::HIT_READ_THERE)) == helper::HIT_READ_MET, std::format("{}: {} is met and has no ground's material", what, NAMES[at]));
    }
  };

  // Every form of the join, the game's and the TDD mod's, dry, in rain and in snow; the whole-map layer under the sums once.
  uint32_t state = 0;
  for (uint32_t form = 0; form < 6; ++form) {
    for (const uint32_t tdd : {0u, 8u}) {
      ground.request.join = (form | tdd) + 1;
      ground.request.blends = (form == 4 && tdd != 0) ? 0u : UINT32_MAX;
      ground.SetConstants(state % 3 == 1, state % 3 == 2);
      std::vector<helper::HitReadDecoded> answers;
      // The first maps and sums are on their way, a form's own maps are asked for with it.
      for (uint32_t frame = 0; frame < (passed ? WAIT_FRAMES : RED_WAIT_FRAMES); ++frame) {
        answers = trace();
        const bool there = held() == ground.request.generation && std::ranges::all_of(std::span(answers).first(cast.places.size()), is_there);
        // One frame more: the hold is said after the frame that opened them.
        if (there && frame != 0) break;
        Sleep(5);
      }
      judge(std::format("form {}{}{}", form, tdd != 0 ? ", TDD" : "", state % 3 == 0 ? "" : (state % 3 == 1 ? ", rain" : ", snow")), answers, true);
      ++state;
    }
  }

  say(other_weight > VALUE_BAR, std::format("control, the matte light by 1 - F0: {:.4f} off", other_weight));

  // In the campaign's fog of war. Its world and inset put the first and last rows of rays .4 of an edge's ramp outside it, along z, and the second
  // and the last column but one, along x; the first and last columns see nothing at all.
  constexpr Ground::Fog FOG = {.bounds = {1001.44321f, 0.370952f, 1015.49679f, 1.609048f}, .inset = {0.05f, 0.1f}};
  ground.request.blends = UINT32_MAX;
  for (uint32_t form = 0; form < 6; ++form) {
    for (const bool snows : {false, true}) {
      ground.request.join = form + 1;
      ground.SetConstants(false, snows);
      const auto clear = ground.Truth(cast.places, true);
      ground.SetConstants(false, snows, &FOG);
      const auto truth = ground.Truth(cast.places, true);
      std::vector<helper::HitReadDecoded> answers;
      for (uint32_t frame = 0; frame < (passed ? WAIT_FRAMES : RED_WAIT_FRAMES); ++frame) {
        answers = trace();
        // (Its map comes with the first of these: until then every hit is in sight.)
        if (const Off off = compare(answers, truth); std::max(off.value[0], off.value[1]) <= VALUE_BAR) break;
        Sleep(5);
      }
      judge(std::format("form {}{}, fog of war", form, snows ? ", snow" : ""), answers, true);
      if (form != 0 || snows) continue;
      std::array<size_t, 3> seen = {};  // not at all, partly, nearly whole
      for (size_t ray = 0; ray < truth.size(); ++ray) {
        const float share = truth[ray][0] / clear[ray][0];
        ++seen[share < 0.001f ? 0 : share < 0.8f ? 1 : 2];
      }
      say(std::ranges::all_of(seen, [](size_t rays) { return rays != 0; }), std::format("the fog of war's rays: {} in the dark, {} between, {} in sight", seen[0], seen[1], seen[2]));
    }
  }

  // Without a size the helper lets go of the sums, and the hits read the far maps; the same textures again: they are sent again.
  ground.request.join = 1;
  ground.request.blends = UINT32_MAX;
  ground.SetConstants(false, false);
  const uint32_t size = std::exchange(ground.request.size, 0u);
  std::vector<helper::HitReadDecoded> answers;
  for (uint32_t frame = 0; frame < 3; ++frame) answers = trace();
  say(held() == 0, std::format("no levels: the helper holds sums {}", held()));
  judge("no levels", answers, false);
  ground.request.size = size;
  for (uint32_t frame = 0; frame < SENT_AGAIN_FRAMES; ++frame) answers = trace();
  say(held() == ground.request.generation, std::format("the same levels again: the helper holds sums {}", held()));
  judge("the same levels again", answers, true);
  // New textures under a new number.
  ground.MakeSums(2);
  for (uint32_t frame = 0; frame < SENT_AGAIN_FRAMES; ++frame) answers = trace();
  say(held() == 2, std::format("new levels: the helper holds sums {}", held()));
  judge("new levels", answers, true);
  // No draw of the sea's bed has named its layer: no guess.
  ground.sea_was_drawn = false;
  answers = trace();
  bool right = true;
  for (size_t ray = 0; ray < cast.places.size(); ++ray) right = right && is_there(answers[ray]) == (cast.places[ray][3] > 0.f);
  say(right, "no draw of the sea's bed: it has no material, the ground has its own");
  ground.sea_was_drawn = true;
  // The mips, by the cone's width; narrow ones ask for the finest. Nobody counts these reads: every mip must come all the same.
  ground.MakeMaps(true);
  for (const float angle : {0.24f, 1e-5f}) {
    cast = Ground::Cones(angle);
    const auto truth = ground.Truth(cast.places, true);
    const auto game = ground.GameSea(cast.places);
    for (uint32_t frame = 0; frame < (passed ? MIP_WAIT_FRAMES : RED_WAIT_FRAMES); ++frame) {
      answers = trace();
      const Off off = compare(answers, truth);
      const Off off_game = compare(answers, game);
      if (std::max(off.value[0], off.value[1]) <= VALUE_BAR && off_game.value[1] <= GAME_VALUE_BAR) break;
      Sleep(5);
    }
    judge(std::format("a cone of {} rad", angle), answers, true);
  }
  cast = Ground::Rays();
  // A frame without the game's join: no ground has a material.
  ground.request.join = 0;
  answers = trace();
  say(std::ranges::none_of(answers, is_there), "no join: no material");
  scene->before_request = nullptr;
  std::printf("ground: %s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// Bars, written before the first run: tw_rt_material's against the game's own shader; the two answers without a colour map within 1/255.
int ShroudCell(Scene* scene, const std::filesystem::path& shaders) {
  constexpr uint32_t WALLS = 6;
  constexpr uint32_t PLANTS = 2;
  constexpr uint32_t WAIT_FRAMES = 400;
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 64, 1);
  scene->kept_frames = 1;
  Ground ground;
  ground.Make(scene);
  scene->before_request = [&] { ground.Give(scene); };
  constexpr std::array<uint16_t, 4> TEXEL = {0x3800, 0x3800, 0x3800, 0x3C00};
  constexpr D3D11_TEXTURE2D_DESC NO_PAGE_DESC = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1},
                                                 .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA texel = {.pSysMem = TEXEL.data(), .SysMemPitch = sizeof(TEXEL)};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> no_page;
  Check(scene->device->CreateTexture2D(&NO_PAGE_DESC, &texel, &texture), "a texture that no page takes");
  Check(scene->device->CreateShaderResourceView(texture.Get(), nullptr, &no_page), "a texture that no page takes");
  bool passed = true;
  const auto say = [&](bool good, const std::string& what) {
    std::printf("  %s: %s\n", good ? "ok" : "BAD", what.c_str());
    passed = passed && good;
  };
  uint32_t walls = 0;
  uint32_t plants = 0;
  uint64_t key = 20000;
  for (const auto& writer : material::WRITER_FORMS) {
    const bool plant = (writer.form & MATERIAL_KIND) == MATERIAL_KIND_CAMPAIGN_PLANT;
    if ((writer.form & MATERIAL_SHROUD) == 0 || (plant ? plants == PLANTS : walls == WALLS)) continue;
    WriterCase one;
    std::string error;
    // Every second wall with snow on it and chosen by the player.
    if (!one.Make(&bench, shaders, writer, decode_bench::RUNS[walls % 2 != 0 && !plant ? 2 : 0], {}, &error)) {
      if (!error.empty()) End(error);
      continue;
    }
    (plant ? plants : walls) += 1;
    const Ground::Fog fog = {.bounds = decode_bench::ShroudBounds(one.made), .inset = {0.02f, 0.03f}};
    one.shroud = ground.ShroudMap();
    one.shroud_sampler = ground.Clamping();
    const auto set = [&](std::string_view name, std::span<const float> values) {
      const auto& variable = one.shader.variables.find(name)->second;
      std::memcpy(&one.constants[variable.slot][variable.offset / 4], values.data(), values.size_bytes());
    };
    set("g_campaign_world_bounds", fog.bounds);
    set("g_uv_offset", fog.inset);
    std::array<std::vector<decode_bench::Truth>, 2> truth;  // without the fog of war, in it
    std::array<std::vector<uint8_t>, 2> left_out;
    for (const size_t on : {0, 1}) {
      set("g_shroud_enabled", std::array{static_cast<float>(on)});
      one.DrawGame(scene, &bench, maps, &truth[on], &left_out[on]);
    }
    const auto rays = one.Rays();
    Mesh mesh = {.key = ++key, .given = &one.given};
    std::vector<helper::HitReadDecoded> answers;
    decode_bench::Differences off;
    uint32_t strange = 0;
    const auto is_as_drawn = [&](size_t on, uint32_t frames) {
      for (uint32_t frame = 0; frame < frames; ++frame) {
        if (frame != 0) Sleep(5);
        one.DrawGame(scene, &bench, maps, nullptr, nullptr);
        answers = TraceCase(scene, &one, &mesh, &bench, maps, rays, true);
        strange = 0;
        std::vector<decode_bench::Truth> there;
        std::vector<uint8_t> out;
        std::vector<decode_bench::Result> results;
        for (uint32_t ray = 0; ray < rays.size(); ++ray) {
          strange += (answers[ray].state & helper::HIT_READ_THERE) == 0 || answers[ray].form != one.form ? 1 : 0;
          there.push_back(truth[on][WriterCase::TexelOf(ray)]);
          out.push_back(left_out[on][WriterCase::TexelOf(ray)]);
          results.push_back(std::bit_cast<decode_bench::Result>(answers[ray].result));
        }
        off = decode_bench::Compare(one.shader, there, out, results);
        if (strange + off.wrong + off.cut_wrong == 0 && off.texels != 0) return true;
      }
      return false;
    };
    size_t darker = 0;
    size_t brighter = 0;
    for (uint32_t ray = 0; ray < rays.size(); ++ray) {
      const float change = truth[1][WriterCase::TexelOf(ray)].colour[1] - truth[0][WriterCase::TexelOf(ray)].colour[1];
      darker += change < -4.f * decode_bench::COLOUR_BAR ? 1 : 0;
      brighter += change > 4.f * decode_bench::COLOUR_BAR ? 1 : 0;
    }
    say(darker > rays.size() / 10 && brighter == 0, std::format("0x{:08X}: the game's own shader is darker in the fog of war at {} of {} rays, brighter at {}", writer.hash, darker, rays.size(), brighter));
    const auto judge = [&](size_t on, uint32_t frames, const char* what) {
      const bool good = is_as_drawn(on, frames);
      say(good, std::format("0x{:08X}, {}: {} strange, {} of {} wrong, colour {:.3f} off", writer.hash, what, strange, off.wrong, off.texels, off.worst[0]));
    };
    ground.request.join = 1;
    ground.SetConstants(false, false, &fog);
    judge(1, passed ? WAIT_FRAMES : RED_WAIT_FRAMES, "in the fog of war");
    ground.request.join = 0;
    judge(0, 1, "in the next frame, which has no join");
    ground.request.join = 1;
    judge(1, 1, "in the fog of war again");
    if (plant) continue;
    // Without its own colour: the one in its place is the same in the fog of war and out of it.
    one.colour = no_page.Get();
    Mesh bare = {.key = ++key, .given = &one.given};
    const auto colours = [&](const Ground::Fog* in) {
      ground.SetConstants(false, false, in);
      one.DrawGame(scene, &bench, maps, nullptr, nullptr);
      return TraceCase(scene, &one, &bare, &bench, maps, rays, false);
    };
    colours(&fog);  // (a new material's textures are asked for by its first frame)
    const auto in_fog = colours(&fog);
    const auto in_sight = colours(nullptr);
    float apart = 0;
    float brightest = 0;
    for (uint32_t ray = 0; ray < rays.size(); ++ray) {
      const bool there = (in_fog[ray].state & in_sight[ray].state & helper::HIT_READ_THERE) != 0;
      for (size_t c = 0; c < 3; ++c) {
        apart = std::max(apart, there ? std::abs(in_fog[ray].result[c] - in_sight[ray].result[c]) : 1.f);
        brightest = std::max(brightest, in_sight[ray].result[c]);
      }
    }
    say(apart <= 1.f / 255.f && brightest > 0.05f, std::format("0x{:08X} without its colour map: the fog of war changes its colour by {:.4f}, at most {:.3f}", writer.hash, apart, brightest));
  }
  say(walls == WALLS && plants != 0, std::format("{} walls and {} plants", walls, plants));
  scene->before_request = nullptr;
  std::printf("shroud: %s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// The cosine between a hit's shading normal and its material's, `turned` round or not, then pulled towards the view alone (rt_material.hlsli
// MaterialTurnNormals).
double ShadingCosine(const helper::HitReadDecoded& answer, const std::array<float, 3>& direction, bool turned) {
  constexpr size_t NORMAL = 4;  // of bench.hpp's Result
  decode_bench::Vector want;
  double along = 0;
  for (size_t axis = 0; axis < 3; ++axis) {
    want[axis] = (turned ? -1.0 : 1.0) * answer.result[NORMAL + axis];
    along += want[axis] * direction[axis];
  }
  const double away = (std::max(-0.05, along + 1e-4) + 0.05) / 1.05;
  for (size_t axis = 0; axis < 3; ++axis) want[axis] -= away * direction[axis];
  want = decode_bench::Normalized(want);
  const double cosine = (want[0] * answer.shading[0]) + (want[1] * answer.shading[1]) + (want[2] * answer.shading[2]);
  return std::isfinite(cosine) ? cosine : -1.0;
}
constexpr double SHADING_BAR = 0.9999;

// Bar, written before the first run: SHADING_BAR at every ray.
int CurvedCell(Scene* scene, const std::filesystem::path& shaders) {
  constexpr size_t NORMAL_WORD = 5;  // rt_material_inputs.hpp's layout CAMPAIGN_TREE: a byte each of x, y and z
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 64, 1);
  scene->kept_frames = 1;
  uint32_t trees = 0;
  size_t hits = 0;
  double tree_shading = 1;
  for (const auto& writer : material::WRITER_FORMS) {
    if (trees != 0) break;
    WriterCase one;
    std::string error;
    if ((writer.form & MATERIAL_KIND) != MATERIAL_KIND_CAMPAIGN_TREE || !one.Make(&bench, shaders, writer, decode_bench::RUNS[0], {}, &error)) continue;
    ++trees;
    // Half a turn about x: at each of the rays the placed normal lies on the other side of the triangle than the one the mesh has.
    for (size_t row = 1; row < 3; ++row) {
      for (size_t axis = 0; axis < 3; ++axis) one.copy.words[row][axis] ^= 0x80000000u;
    }
    one.DrawGame(scene, &bench, maps, nullptr, nullptr);
    auto rays = one.Rays();
    const size_t side = rays.size();
    // 256 rays are the most the helper takes: every other one from behind.
    for (size_t ray = 1; ray < side; ray += 2) {
      for (size_t axis = 0; axis < 3; ++axis) {
        rays[ray].origin[axis] += rays[ray].direction[axis];
        rays[ray].direction[axis] = -rays[ray].direction[axis];
      }
    }
    std::array<decode_bench::Vector, 3> normals;
    for (size_t corner = 0; corner < 3; ++corner) {
      const uint32_t word = one.given.corners[corner][NORMAL_WORD];
      decode_bench::Vector own;
      for (size_t axis = 0; axis < 3; ++axis) own[axis] = (static_cast<double>((word >> (8 * axis)) & 0xFFu) / 127.5) - 1.0;
      // A tree's rows are its instance's first twelve words, and the game's normal is not of unit length before it is interpolated.
      const auto of_row = [&](size_t row, size_t axis) -> double { return std::bit_cast<float>(one.copy.words[row][axis]); };
      for (size_t row = 0; row < 3; ++row) normals[corner][row] = (of_row(row, 0) * own[0]) + (of_row(row, 1) * own[1]) + (of_row(row, 2) * own[2]);
    }
    Mesh mesh = {.key = 20000 + trees, .given = &one.given};
    const auto answers = TraceCase(scene, &one, &mesh, &bench, maps, rays, true);
    for (uint32_t ray = 0; ray < side; ++ray) {
      const double u = (static_cast<double>(WriterCase::TexelOf(ray) % truth::SIDE) + 0.5) / 128;
      const double v = (static_cast<double>(WriterCase::TexelOf(ray) / truth::SIDE) + 0.5) / 128;
      decode_bench::Vector want;
      for (size_t axis = 0; axis < 3; ++axis) want[axis] = ((1 - u - v) * normals[0][axis]) + (u * normals[1][axis]) + (v * normals[2][axis]);
      want = decode_bench::Normalized(want);
      const auto& face = answers[ray].face;
      const double along_face = (want[0] * face[0]) + (want[1] * face[1]) + (want[2] * face[2]);
      tree_shading = std::min(tree_shading, ShadingCosine(answers[ray], rays[ray].direction, along_face < 0));
      ++hits;
    }
  }
  std::printf("  the tree's shading normal turns by the side of its placed normal: cosine %.5f at the least of %zu hits\n", tree_shading, hits);
  const bool passed = trees == 1 && hits != 0 && tree_shading > SHADING_BAR;
  std::printf("curved: %s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// ---------------------------------------------------------------- what moves (moving, moving_whole)

// `count` instances of `triangles` triangles each, two metres apart along x, an instance a row along z; each corner's words are its own.
Moving Rowed(uint64_t key, uint32_t count, uint32_t triangles, float x, float z) {
  Moving thing = {.key = key, .instance_corners = triangles * 3};
  for (uint32_t instance = 0; instance < count; ++instance) {
    thing.copies.push_back(MakeCopy(x, z, static_cast<uint32_t>((key * 512u) + instance)));
    for (uint32_t corner = 0; corner < triangles * 3; ++corner) {
      thing.places.push_back({x + (3.f * static_cast<float>(corner / 3)) + (corner % 3 != 0 ? 2.f : 0.f), 5.f, z + (4.f * static_cast<float>(instance)) + (corner % 3 == 2 ? 2.f : 0.f)});
      auto& words = thing.corners.emplace_back();
      for (uint32_t word = 0; word < words.size(); ++word) words[word] = Noise(static_cast<uint32_t>(key << 20) + (((instance * triangles * 3) + corner) * 8) + word);
    }
  }
  return thing;
}

// Bars, written before the first run: every word of every hit; CODE at every float a path reads of a moving triangle against the placed one's.
int MovingCell(Scene* scene, const std::filesystem::path& shaders) {
  constexpr uint32_t FRAMES = 160;
  constexpr uint32_t ALONE = 40;  // frames without a placed thing
  constexpr float CODE = 1.f / 255.f;
  Mesh solid = {.key = 200};
  Mesh blended = {.key = 201, .blend = true};
  Mesh house = {.key = 100, .seed = 1};
  const std::vector<Draw> placed = {{.mesh = &house, .textures = 1, .constants = 3, .copies = {MakeCopy(300.f, 100.f, 10)}}};
  std::vector<Moving> things = {Rowed(210, 3, 200, 2000.f, 0.f), Rowed(211, 60, 2, 2000.f, 40.f), Rowed(212, 2, 130, 2000.f, 400.f)};
  // A path's lookup is not the recorder's (rt_hit_read.hlsl): the triangle it meets stands in the draw's second cluster too, not at its first corner.
  constexpr uint32_t COPIES = 100;
  constexpr uint32_t OWN = 90;
  constexpr uint32_t FIRST_DRAWS = 4;
  static_assert(OWN - FIRST_DRAWS > bridge_api::RT_CAPTURE_CLUSTER_TRIANGLES && OWN < COPIES);
  uint32_t asked = 0;
  uint32_t wrong = 0;
  uint32_t next = 0;
  std::array<uint32_t, 3> hits = {};
  for (uint32_t index = 0; index < FRAMES; ++index) {
    scene->moving.clear();
    for (uint32_t turn = 0; turn < things.size(); ++turn) {
      const uint32_t which = (turn + index) % static_cast<uint32_t>(things.size());
      if (index % 5 == 4 && turn == 1) continue;
      Moving& thing = scene->moving.emplace_back(things[which]);
      thing.draw = Draw{.mesh = (which == 2 ? &blended : &solid), .textures = 10 + (which * 7) + (index % 3), .constants = (which * 11) + index};
      thing.told = index % 2 != 0;  // as the add-on sends it; the other frames as an older one did
      for (auto& place : thing.places) place[0] += static_cast<float>(index % 7);
    }
    // A thing's triangles in turn, then the house and the soldier.
    struct Ray {
      size_t thing = 0;
      uint32_t triangle = 0;
    };
    std::vector<Ray> onto;
    std::vector<helper::HitReadRay> rays;
    while (rays.size() < 200) {
      const size_t thing = next % scene->moving.size();
      const auto& places = scene->moving[thing].places;
      const auto triangle = static_cast<uint32_t>((uint64_t{next} * 7919u) % (places.size() / 3));
      ++next;
      onto.push_back({thing, triangle});
      const auto& corner = places[size_t{triangle} * 3];
      rays.push_back({.origin = {corner[0] + (4.f / 3.f), 6.f, corner[2] + (2.f / 3.f)}, .reach = 2.f, .direction = {0.f, -1.f, 0.f}});
    }
    const bool alone = index < ALONE;
    rays.push_back(Scene::RayOnto(placed[0].copies[0].rows, 0));
    rays.push_back({.origin = {901.5f, 1.f, 0.5f}, .reach = 2.f, .direction = {0.f, -1.f, 0.f}});
    scene->Ask(rays, 0u);
    if (!scene->Trace(alone ? std::span<const Draw>{} : std::span(placed), 5)) End(std::format("frame {} was not traced: {}", scene->frame, bridge_api::bridge.status));
    const auto answers = scene->Answers(rays.size());
    const auto say = [&](const std::string& what, const std::string& differs) {
      if (wrong++ < 12) std::printf("  frame %u, %s: %s\n", index, what.c_str(), differs.c_str());
    };
    for (size_t ray = 0; ray < onto.size(); ++ray) {
      const Moving& thing = scene->moving[onto[ray].thing];
      const uint32_t instance = onto[ray].triangle / (thing.instance_corners / 3);
      Mesh truth = {.blend = thing.draw->mesh->blend};
      for (size_t corner = 0; corner < 3; ++corner) truth.words[corner] = thing.corners[(size_t{onto[ray].triangle} * 3) + corner];
      Expected want = scene->Moved()[onto[ray].thing];
      want.mesh = &truth;
      want.copy = thing.copies[instance];
      if (truth.blend) want.copy.rows = {};
      // The triangle's number is its cluster's; whose corners it has says which one it is.
      helper::HitReadAnswer got = answers[ray];
      got.hit[3] = 0;
      ++asked;
      const std::string differs = scene->Differs(want, got, false, !alone);
      if (!differs.empty()) say(std::format("draw {} instance {} triangle {}", thing.key, instance, onto[ray].triangle), differs);
      hits[thing.key - 210] += differs.empty() ? 1 : 0;
    }
    const auto& soldier = answers[onto.size() + 1];
    if (soldier.hit[0] != 1 || soldier.entry_surface != 0) say("the soldier", "a surface");
    if (!alone) {
      Expected want = scene->Drawn()[0];
      want.copy = placed[0].copies[0];
      const std::string differs = scene->Differs(want, answers[onto.size()], false, true);
      if (!differs.empty()) say("the house", differs);
    } else if (answers[onto.size()].hit[0] != 0) {
      say("the house", "there before its first draw");
    }
    ++scene->frame;
  }
  std::printf("  %u hits on what moves in %u frames (right: cart %u, flags %u, blend %u), %u wrong answers\n", asked, FRAMES, hits[0], hits[1], hits[2], wrong);
  bool passed = wrong == 0 && std::ranges::all_of(hits, [](uint32_t right) { return right > 4000; });

  // As a path reads it, against the placed copy.
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 64, 1);
  scene->kept_frames = 1;
  uint32_t seen = 0;  // a bit a kind
  uint64_t key = 30000;
  size_t compared = 0;
  float worst = 0.f;
  for (const auto& writer : material::WRITER_FORMS) {
    const uint32_t kind = writer.form & MATERIAL_KIND;
    const bool sheet = kind == MATERIAL_KIND_CLOTH || kind == MATERIAL_KIND_SAIL;
    const uint32_t bit = (kind == MATERIAL_KIND_RIGID ? 1u : kind == MATERIAL_KIND_BLEND ? 2u : kind == MATERIAL_KIND_CLOTH ? 4u : kind == MATERIAL_KIND_SAIL ? 8u : kind == MATERIAL_KIND_ROPE ? 16u : 0u);
    WriterCase one;
    std::string error;
    if (bit == 0 || (seen & bit) != 0 || !one.Make(&bench, shaders, writer, decode_bench::RUNS[0], {}, &error)) continue;
    seen |= bit;
    key += 2;
    Moving thing = {.key = key, .instance_corners = 3, .has_rows = !sheet, .writer = one.given.hash, .layout = one.given.layout};
    for (uint32_t instance = 0; instance < COPIES; ++instance) {
      const bool own = instance == OWN;
      thing.copies.push_back(own ? one.copy : MakeCopy(2500.f, 0.f, 70 + instance));
      for (size_t corner = 0; corner < 3; ++corner) {
        const auto& place = one.made.places[corner];
        thing.places.push_back({static_cast<float>(place[0]) + (own ? 0.f : 500.f + static_cast<float>(instance)), static_cast<float>(place[1]), static_cast<float>(place[2])});
        thing.corners.push_back(one.given.corners[own ? corner : 2 - corner]);
      }
    }
    Moving second = thing;
    second.copies.erase(second.copies.begin(), second.copies.begin() + FIRST_DRAWS);
    second.places.erase(second.places.begin(), second.places.begin() + (FIRST_DRAWS * 3));
    second.corners.erase(second.corners.begin(), second.corners.begin() + (FIRST_DRAWS * 3));
    second.key = key + 1000;
    thing.copies.resize(FIRST_DRAWS);
    thing.places.resize(FIRST_DRAWS * 3);
    thing.corners.resize(FIRST_DRAWS * 3);
    const auto rays = one.Rays();
    // The placed copy of the writer before goes first.
    for (uint32_t empty = 0; empty < 3; ++empty, ++scene->frame) {
      scene->moving.clear();
      if (!scene->Trace({}, 8)) End("an empty frame was not traced");
    }
    std::vector<helper::HitReadDecoded> moved;
    for (uint32_t tries = 0; moved.empty(); ++tries) {
      if (tries == 400) End(std::format("0x{:08X}: its textures never came", one.given.hash));
      one.DrawGame(scene, &bench, maps, nullptr, nullptr);
      scene->moving = {thing, second};
      scene->Ask(rays, 0u, true);
      if (!scene->Trace({}, 8)) End(std::format("0x{:08X} was not traced: {}", one.given.hash, bridge_api::bridge.status));
      moved = scene->Decoded(rays.size());
      ++scene->frame;
      if (bridge_api::bridge.shared->rt_moving_surface_count != (kind == MATERIAL_KIND_ROPE ? 1u : 2u)) End(std::format("0x{:08X}: {} surfaces for two draws", one.given.hash, bridge_api::bridge.shared->rt_moving_surface_count));
      if (std::ranges::any_of(moved, [](const auto& answer) { return (answer.state & helper::HIT_READ_MISSING) != 0; })) {
        moved.clear();
        Sleep(5);
      }
    }
    scene->moving.clear();
    Mesh mesh = {.key = key + 1, .given = &one.given};
    one.DrawGame(scene, &bench, maps, nullptr, nullptr);
    const auto copied = TraceCase(scene, &one, &mesh, &bench, maps, rays, true);
    float case_worst = 0.f;
    const auto apart = [](float a, float b) { return std::isfinite(a - b) ? std::abs(a - b) / std::max(1.f, std::abs(b)) : (std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b) ? 0.f : 1.f); };
    for (size_t ray = 0; ray < rays.size(); ++ray) {
      const bool there = (moved[ray].state & helper::HIT_READ_THERE) != 0 && (copied[ray].state & helper::HIT_READ_THERE) != 0 && moved[ray].form == copied[ray].form;
      for (size_t value = 0; value < moved[ray].result.size(); ++value) case_worst = std::max(case_worst, there ? apart(moved[ray].result[value], copied[ray].result[value]) : 1.f);
      ++compared;
    }
    std::printf("  0x%08X (kind 0x%X): %.5f apart at most\n", one.given.hash, kind, case_worst);
    worst = std::max(worst, case_worst);
  }
  std::printf("  %zu hits as a path reads them against a placed copy: %.5f apart at most (bar %.5f); kinds 0x%X\n", compared, worst, CODE, seen);
  passed = passed && seen == 31u && worst <= CODE;
  std::printf("moving: %s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// RTX Remix's 64 masks (dlaa_helper\blue_noise\LICENSE.md): mask n is slice n % 32, byte n / 32 of each pixel.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
constexpr uint8_t FADE_MASKS[] = {
#embed "../../src/games/twattila/dlaa_helper/blue_noise/stbn_128x128x64.bin"
};
#pragma clang diagnostic pop
static_assert(sizeof(FADE_MASKS) == size_t{128} * 128 * 64);

constexpr size_t RIGID_FADE_WORD = 3;  // rt_material_inputs.hpp's layout RIGID: the fade in thousandths among an instance's words
// A thing with an opacity mask, its colour map's alpha, which the pattern of a fade cuts in the mask's place; no micromap is made of it.
// ---------------------------------------------------------------- the see-through layers' own scene (layers, layers_refused, layers_room)
// Its bars ask for no light: NVIDIA's rooms have none of the game's draws in a shared buffer.
struct LayerDraws {
  std::vector<Layer> layers;
  std::vector<helper::HitReadRay> rays;
  struct Onto {
    size_t layer = 0;
    std::optional<uint32_t> triangle;  // not set: nothing is met there
  };
  std::vector<Onto> onto;
};
// Four draws in another order each frame: a sheet that is drawn from both sides, with two triangles that are garbage; flags of the counter-clockwise
// side; blades whose every triangle stands there twice, once for each side; a second sheet of both sides. Every corner's words have the frame in them.
LayerDraws DrawLayers(uint32_t index) {
  constexpr uint32_t GARBAGE = 7;
  constexpr uint32_t FAR_OUT = 9;
  constexpr uint32_t DRAWS = 4;
  static const std::array<Moving, DRAWS> things = [] {
    std::array<Moving, DRAWS> made = {Rowed(310, 3, 40, 3000.f, 0.f), Rowed(311, 60, 2, 3000.f, 40.f), Rowed(312, 10, 40, 3000.f, 400.f), Rowed(313, 2, 130, 3000.f, 600.f)};
    made[0].places[(GARBAGE * 3) + 1][0] = std::numeric_limits<float>::quiet_NaN();
    made[0].places[(FAR_OUT * 3) + 2][2] = 200000.f;
    for (size_t corner = 0; corner < made[2].places.size(); corner += 6) {
      auto* const pair = &made[2].places[corner];
      pair[3] = pair[0];
      pair[4] = pair[2];
      pair[5] = pair[1];
    }
    return made;
  }();
  constexpr std::array<uint32_t, DRAWS> FLAGS = {bridge_api::RT_LAYER_BOTH_SIDES, bridge_api::RT_LAYER_COUNTER_CLOCKWISE, 0u, bridge_api::RT_LAYER_BOTH_SIDES};
  static Mesh solid = {.key = 300};
  LayerDraws drawn;
  std::vector<uint32_t> which;
  for (uint32_t turn = 0; turn < DRAWS; ++turn) {
    if (index % 5 == 4 && turn == 1) continue;
    const uint32_t thing = (turn + index) % DRAWS;
    which.push_back(thing);
    Layer& layer = drawn.layers.emplace_back(Layer{.thing = things[thing], .flags = FLAGS[thing]});
    layer.thing.draw = Draw{.mesh = &solid, .textures = 20 + (thing * 7) + (index % 11), .constants = (thing * 11) + index};
    for (auto& place : layer.thing.places) place[0] += static_cast<float>(index % 7);
    for (auto& words : layer.thing.corners) words[7] ^= index;
  }
  for (uint32_t ray = 0; ray < 200; ++ray) {
    const size_t layer = ray % drawn.layers.size();
    const uint32_t thing = which[layer];
    const auto& places = drawn.layers[layer].thing.places;
    const uint32_t noise = Noise((index * 200u) + ray);
    auto triangle = static_cast<uint32_t>((noise >> 1) % (places.size() / 3));
    const bool below = (noise & 1u) != 0;
    if (ray < drawn.layers.size() * 2 && thing == 0) triangle = (ray < drawn.layers.size() ? GARBAGE : FAR_OUT);
    if (thing == 2) triangle &= ~1u;  // the one that runs as every other draw's
    // From above each triangle's corners run counter-clockwise [spec: DirectX-Specs d3d\Raytracing.md, instance flags: the front is clockwise from
    // the ray's origin, in left-handed space]: x to the right, z up.
    std::optional<uint32_t> met = triangle;
    if (thing == 0 && (triangle == GARBAGE || triangle == FAR_OUT)) met.reset();
    if (thing == 1 && below) met.reset();
    if (thing == 2 && !below) met = triangle + 1;
    const size_t instance_corner = size_t{triangle} * 3;
    const float x = 3000.f + static_cast<float>(index % 7) + (3.f * static_cast<float>(triangle % (drawn.layers[layer].thing.instance_corners / 3)));
    drawn.onto.push_back({layer, met});
    drawn.rays.push_back({.origin = {x + (4.f / 3.f), below ? 4.f : 6.f, places[instance_corner][2] + (2.f / 3.f)}, .reach = 2.f, .direction = {0.f, below ? 1.f : -1.f, 0.f}});
  }
  return drawn;
}
// The helper takes the layers only behind a trace whose hits have materials, as every battle's have: a house to stand in each, once its own came.
std::vector<Draw> StandingHouse(Scene* scene) {
  static Mesh house = {.key = 100, .seed = 1};
  std::vector<Draw> draws = {{.mesh = &house, .textures = 1, .constants = 3, .copies = {MakeCopy(300.f, 100.f, 10)}}};
  const std::vector<helper::HitReadRay> rays = {Scene::RayOnto(draws[0].copies[0].rows, 0)};
  for (uint32_t tries = 0; tries < 400; ++tries, Sleep(5)) {
    scene->Ask(rays, 0u);
    if (!scene->Trace(draws, 5)) End(std::format("frame {} was not traced: {}", scene->frame, bridge_api::bridge.status));
    const bool there = scene->Answers(rays.size())[0].entry_surface != 0;
    ++scene->frame;
    if (there) return draws;
  }
  End("the house's material never came");
}
int LayersCell(Scene* scene, std::string_view cell, std::string_view fault) {
  const bool refuses = cell == "layers_refused";
  const bool unopened = cell == "layers_handles";
  const bool never = unopened || cell == "layers_room" || cell == "layers_make";  // a switch of the helper's refuses each
  const bool at_once = cell == "layers_order";
  const bool still = cell == "layers_still";
  constexpr uint32_t FRAMES = 240;
  constexpr uint32_t REFUSED = 30;   // frames of each of the three refusals, that many good ones behind each
  const bool turned = fault == "turned";
  uint32_t asked = 0;
  uint32_t wrong = 0;
  uint32_t answered = 0;
  uint32_t expected_answers = 0;
  std::array<uint32_t, 4> hits = {};
  uint32_t missed = 0;
  const std::vector<Draw> house = StandingHouse(scene);
  for (uint32_t index = 0; index < FRAMES; ++index) {
    LayerDraws drawn = DrawLayers(still ? 0 : index);
    if (still && fault == "cull" && index % 4 == 3) drawn.layers.back().thing.places.assign(drawn.layers.back().thing.places.size(), {});
    const uint32_t part = index / REFUSED;
    const bool refused = never || (refuses && part % 2 == 1);
    scene->behind_trace = [&] {
      if (turned) {
        for (Layer& layer : drawn.layers) layer.flags = (layer.flags == bridge_api::RT_LAYER_COUNTER_CLOCKWISE ? 0u : layer.flags);
      }
      scene->AskLayers(drawn.rays);
      scene->TraceLayers(drawn.layers, [&](bridge_api::LayerScene* request, std::vector<bridge_api::RtLayerDraw>* draws) {
        if (!refused || never) {
          request->generation += (refuses ? part : 0u);
          return;
        }
        // An odd corner, a scene past the buffers' end, two handles of nothing.
        if (part % 6 == 1) {
          draws->back().corners -= 1;
        } else if (part % 6 == 3) {
          request->corner_count = bridge_api::RT_LAYER_CORNERS + 3;
        } else {
          request->corners = 0;
          request->values = 0;
        }
        request->generation += part;
      });
    };
    if (!scene->Trace(house, 5)) End(std::format("frame {} was not traced: {}", scene->frame, bridge_api::bridge.status));
    scene->behind_trace = {};
    expected_answers += refused ? 0u : 1u;
    if (refused) {
      // The next good one's answer comes behind this request's, so it is known by then whether this one was answered.
      answered += scene->LayersAnswered(50) ? 1u : 0u;
      ++scene->frame;
      continue;
    }
    std::vector<Expected> layered = scene->Layered();
    if (at_once) {
      const LayerDraws next = DrawLayers(index + 1);
      scene->behind_trace = [&] { scene->TraceLayers(next.layers, {}); };
      ++scene->frame;
      if (!scene->Trace(house, 5)) End(std::format("frame {} was not traced: {}", scene->frame, bridge_api::bridge.status));
      --scene->frame;
      scene->behind_trace = {};
      if (fault == "old") layered = scene->Layered();
    }
    if (!scene->LayersAnswered(30000)) End(std::format("no answer to frame {}'s layers: {}", scene->frame, bridge_api::bridge.shared->rt_status));
    ++answered;
    const auto answers = scene->LayerAnswers();
    for (size_t ray = 0; ray < drawn.onto.size(); ++ray) {
      const auto& [number, triangle] = drawn.onto[ray];
      const Moving& thing = drawn.layers[number].thing;
      helper::HitReadAnswer got = answers[ray];
      ++asked;
      std::string differs;
      if (!triangle) {
        differs = (got.hit[0] == 0 ? "" : "met");
        missed += differs.empty() ? 1 : 0;
      } else {
        Mesh truth;
        for (size_t corner = 0; corner < 3; ++corner) truth.words[corner] = thing.corners[(size_t{*triangle} * 3) + corner];
        Expected want = layered[number % layered.size()];
        want.mesh = &truth;
        want.copy = thing.copies[*triangle / (thing.instance_corners / 3)];
        want.copy.rows = {};
        if (got.hit[0] == 1 && got.hit[3] != *triangle) {
          differs = std::format("triangle {}", got.hit[3]);
        }
        got.hit[3] = 0;
        const std::string others = scene->Differs(want, got, false, false);
        differs += (differs.empty() || others.empty() ? "" : ", ") + others;
        hits[thing.key - 310] += differs.empty() ? 1 : 0;
      }
      if (!differs.empty() && wrong++ < 12) std::printf("  frame %u, draw %llu, triangle %d: %s\n", index, static_cast<unsigned long long>(thing.key), triangle ? static_cast<int>(*triangle) : -1, differs.c_str());
    }
    scene->frame += at_once ? 2 : 1;
  }
  std::printf("  %u rays into the layers' scene (right: %u, %u, %u, %u; nothing met %u), %u wrong; %u frames of %u answered, %u expected; helper: %s\n", asked, hits[0], hits[1], hits[2], hits[3],
              missed, wrong, answered, FRAMES, expected_answers, bridge_api::bridge.shared->rt_status);
  bool passed = wrong == 0 && answered == expected_answers;
  passed = passed && (never || (std::ranges::all_of(hits, [](uint32_t right) { return right > 1000; }) && missed > 1000));
  bridge_api::Shutdown();
  const std::string helper_log = tw_test::ReadHelperLog();
  if (!tw_test::IsHelperLogOf(helper_log)) End("the log is not this run's own helper's");
  const auto lines = [&helper_log](std::string_view text) {
    uint32_t count = 0;
    for (size_t at = helper_log.find(text); at != std::string::npos; at = helper_log.find(text, at + 1)) ++count;
    return count;
  };
  const uint32_t numbers = lines("See-through layers: numbers that do not fit");
  const uint32_t handles = lines("See-through layers: their buffers would not open");
  const uint32_t memory = lines("See-through layers: no room");
  const uint32_t errors = lines("D3D12: ERROR") + lines("D3D12: CORRUPTION");
  const bool layer = lines("(D3D12 debug layer on") != 0;
  std::printf("  the helper's log: %u times numbers, %u handles, %u memory, %u errors of the debug layer (%s)\n", numbers, handles, memory, errors, layer ? "on" : "OFF");
  passed = passed && numbers == (refuses ? 1u : 0u) && handles == ((refuses || unopened) ? 1u : 0u) && memory == ((never && !unopened) ? 1u : 0u) && layer && errors == 0;
  std::printf("%s: %s\n", passed ? "PASS" : "FAIL", std::string(cell).c_str());
  return passed ? 0 : 1;
}

void GiveMask(WriterCase* one, const SmoothMaps& maps) {
  one->given.mask = hit::pages.Use(maps.View(MATERIAL_MAP_DIFFUSE), hit::DEFINE_KEEP_TOP) | (3u << bridge_api::RT_MASK_CHANNEL_SHIFT) | bridge_api::RT_MASK_REWRITTEN;
  for (size_t corner = 0; corner < 3; ++corner) {
    const auto& words = one->given.corners[corner];  // layout RIGID: its UV first
    one->given.mask_uvs[corner] = decode_bench::Half(std::bit_cast<float>(words[0])) | (decode_bench::Half(std::bit_cast<float>(words[1])) << 16u);
  }
}

// Bars, written before the first run: BAR of the pixels, exact where the game keeps all or none. Its share must be other than the fade itself by more
// than twice BAR in OTHER rows of each rigid writer. Of the pixels that a share between leaves, exactly as many as under a share of 255 within BAR of
// the game's have a smaller number in that frame's mask; rows in both halves of the 64 masks and in more than one cycle of them.
int FadeCell(Scene* scene, const std::filesystem::path& shaders) {
  constexpr double BAR = 0.04;  // five sigma of 4,096 random numbers
  constexpr uint32_t RIGID_CASES = 2;
  constexpr std::array<float, 7> FADES = {0.49f, 0.55f, 0.6f, 0.65f, 0.7f, 0.74f, 0.76f};
  constexpr uint32_t OTHER = 3;
  constexpr float HALF_GONE = 0.65f;
  constexpr float BEHIND = 0.1f;
  constexpr float ABOVE = 8.f;
  constexpr float OUT_OF_VIEW = 300.f;
  constexpr size_t RIGID_FADE = RIGID_FADE_WORD;  // and in the other layouts a leaf card's and its burn, a far tree's
  constexpr size_t LEAF_FADE = 1;
  constexpr size_t LEAF_BURN = 2;
  constexpr size_t TREE_FADE = 2;
  const decode_bench::Run& plain = decode_bench::RUNS[0];
  const decode_bench::Run& dissolving = *std::ranges::find_if(decode_bench::RUNS, &decode_bench::Run::dissolves);
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 64, 1);
  scene->kept_frames = 1;
  bool passed = true;
  const auto say = [&](bool good, const std::string& what) {
    std::printf("  %s: %s\n", good ? "ok" : "BAD", what.c_str());
    passed = passed && good;
  };
  const auto is_right = [](double met, double want) { return (want == 0.0 || want == 1.0) ? met == want : std::abs(met - want) <= BAR; };
  uint64_t key = 20000;
  const auto rigid = [&](const material::WriterForm& writer, const decode_bench::Run& run, float fade) {
    auto one = std::make_unique<WriterCase>();
    one->own_words = {{RIGID_FADE, (fade * 1000.f) + 0.5f}};
    std::string error;
    return one->Make(&bench, shaders, writer, run, {}, &error) ? std::move(one) : nullptr;
  };
  // The share of its target's 64 x 64 pixels, one turn of the pattern, that the game's own shader writes.
  const auto kept_by_game = [&](WriterCase* one) {
    std::vector<decode_bench::Truth> pixels;
    std::vector<uint8_t> left_out;
    one->DrawGame(scene, &bench, maps, &pixels, &left_out);
    return static_cast<double>(std::ranges::count_if(pixels, &decode_bench::Truth::written)) / static_cast<double>(pixels.size());
  };
  const auto rays_of = [](const WriterCase& one, const std::array<float, 3>& step) {
    const auto all = one.Rays();
    std::vector<helper::HitReadRay> rays = {all.front(), all[all.size() / 2], all.back()};
    for (auto& ray : rays) {
      for (size_t axis = 0; axis < 3; ++axis) ray.origin[axis] += step[axis];
    }
    return rays;
  };
  const auto moved = [](Copy copy, const std::array<float, 3>& step) {
    for (size_t axis = 0; axis < 3; ++axis) copy.rows[axis][3] += step[axis];
    return copy;
  };
  const auto trace = [&](WriterCase* one, const std::vector<helper::HitReadRay>& rays, const std::vector<Draw>& draws) {
    std::vector<helper::HitReadDecoded> answers;
    for (const bool wait : {true, false}) {  // the second time its textures are there before it is placed
      one->DrawGame(scene, &bench, maps, nullptr, nullptr);
      answers = TraceCase(scene, one, nullptr, &bench, maps, rays, wait, draws);
    }
    return answers;
  };
  // How much of the pixels meets something, at the ray with the least and at the one with the most.
  const auto met = [&](WriterCase* one, const std::vector<helper::HitReadRay>& rays, const std::vector<Draw>& draws) {
    const auto answers = trace(one, rays, draws);
    const auto [least, most] = std::ranges::minmax(answers, {}, &helper::HitReadDecoded::met_numbers);
    return std::pair{least.met_numbers / static_cast<double>(helper::HIT_READ_NUMBERS), most.met_numbers / static_cast<double>(helper::HIT_READ_NUMBERS)};
  };
  std::array<uint32_t, 2> mask_halves = {};  // the rows in the first and in the second 32 masks
  std::set<uint32_t> mask_cycles;
  const auto compare = [&](const std::pair<double, double>& share, double want, const std::string& what) {
    say(is_right(share.first, want) && is_right(share.second, want), std::format("{}: {:.4f} to {:.4f} of the pixels meet it, the game keeps {:.4f}", what, share.first, share.second, want));
    if (want == 0.0 || want == 1.0) return;
    // The choice of the pixels [NV: dxvk-remix a437ee8 noise.slangh:149-157, :173-180, :227-242; opaque_surface_material_interaction.slangh:571-574, :599].
    const uint32_t frame = scene->frame - 1;  // the answers'
    const auto moved = [index = static_cast<float>((frame / 64) + 1033)](float step) { return static_cast<uint32_t>(((index / step) - std::floor(index / step)) * 128.f); };
    constexpr float R2 = 1.32471795724474602596f;
    std::array<uint32_t, 256> values = {};
    for (uint32_t pixel = 0; pixel < helper::HIT_READ_NUMBERS; ++pixel) {
      const uint32_t x = ((pixel % 64) + moved(R2)) % 128;
      const uint32_t y = ((pixel / 64) + moved(R2 * R2)) % 128;
      ++values[FADE_MASKS[((((((frame % 32) * 128) + y) * 128) + x) * 2) + ((frame / 32) % 2)]];
    }
    uint32_t kept = 0;  // of 255, as an instance's word has it
    for (uint32_t tried = 1; tried < 255; ++tried) {
      if (std::abs((tried / 255.0) - want) > BAR) continue;
      const uint32_t meets = std::accumulate(values.begin(), values.begin() + ((tried * 256) + 254) / 255, 0u);
      if (share.first * helper::HIT_READ_NUMBERS == meets && share.second * helper::HIT_READ_NUMBERS == meets) kept = tried;
    }
    say(kept != 0, std::format("  frame {}: {}", frame, kept != 0 ? std::format("mask {} has as many numbers under {} of 255", frame % 64, kept) : "not as many as RTX Remix's mask lets through"));
    ++mask_halves[(frame / 32) % 2];
    mask_cycles.insert(frame / 64);
  };

  // The share by the pattern's own texels.
  const auto pattern_keeps = [](const auto& keeps) {
    uint32_t kept = 0;
    for (uint32_t at = 0; at < 64 * 64; ++at) {
      kept += keeps(static_cast<float>(SmoothMaps::Texel(MATERIAL_MAP_DISSOLVE, 0, 0, (static_cast<float>(at % 64) + 0.5f) / 64.f, (static_cast<float>(at / 64) + 0.5f) / 64.f)) / 255.f) ? 1 : 0;
    }
    return kept / 4096.0;
  };

  uint32_t cases = 0;
  std::unique_ptr<WriterCase> half;  // the first one's at HALF_GONE
  const material::WriterForm* half_writer = nullptr;
  for (const auto& writer : material::WRITER_FORMS) {
    if (cases == RIGID_CASES) break;
    if ((writer.form & (MATERIAL_KIND | MATERIAL_CUTS | MATERIAL_UNLIT)) != (MATERIAL_KIND_RIGID | MATERIAL_CUTS)) continue;
    auto first = rigid(writer, dissolving, HALF_GONE);
    if (!first || first->shader.cut_before || !first->shader.variables.contains("g_dissolve_enable")) continue;
    ++cases;
    uint32_t other = 0;
    for (const float fade : FADES) {
      const auto one = rigid(writer, dissolving, fade);
      // A writer of the game's MSAA covers samples by its alpha, the first of four from .15 on: a hit takes it as the same material without MSAA
      // (rt_material.hlsli), which keeps a pixel from a half on.
      const double want = one->shader.covers > 0 ? pattern_keeps([fade](float texel) { return fade - (texel * (1.f - fade)) >= 0.5f; }) : kept_by_game(one.get());
      other += std::abs(want - fade) > 2 * BAR ? 1 : 0;
      Mesh mesh = {.key = ++key, .given = &one->given};
      compare(met(one.get(), rays_of(*one, {}), {{.mesh = &mesh, .copies = {one->copy}}}), want, std::format("0x{:08X} dissolves at {:.2f}", writer.hash, fade));
    }
    say(other >= OTHER, std::format("{} of its shares are not its fade", other));
    // Without the pattern the game tests its texture's alpha times the fade against a half: a mesh without a mask is there, or it is not.
    for (const auto& [fade, want] : {std::pair{0.6f, 1.0}, std::pair{0.4f, 0.0}}) {
      const auto one = rigid(writer, plain, fade);
      Mesh mesh = {.key = ++key, .given = &one->given};
      compare(met(one.get(), rays_of(*one, {}), {{.mesh = &mesh, .copies = {one->copy}}}), want, std::format("0x{:08X} without the pattern at {:.2f}", writer.hash, fade));
    }
    if (!half) {
      half = std::move(first);
      half_writer = &writer;
    }
  }
  say(cases == RIGID_CASES, std::format("{} rigid writers", cases));
  if (!half) return 1;

  // By the pattern's own texels: these two are cut by their textures' alpha beside it, which no mesh here has.
  for (const auto& [kind, words, want, name] : {std::tuple{MATERIAL_KIND_LEAF, std::vector<std::pair<size_t, float>>{{LEAF_FADE, 0.6f}, {LEAF_BURN, 0.f}},
                                                           pattern_keeps([](float pattern) { return pattern >= 0.05f && 0.6f * std::min(pattern + 0.6f, 1.f) <= 0.5f; }), "a leaf card at .6"},
                                                std::tuple{MATERIAL_KIND_LEAF, std::vector<std::pair<size_t, float>>{{LEAF_FADE, 0.f}, {LEAF_BURN, 0.6f}},
                                                           pattern_keeps([](float pattern) { return pattern >= 0.05f + (0.6f * 0.6f); }), "a leaf card that has burnt to .6"},
                                                std::tuple{MATERIAL_KIND_BILLBOARD, std::vector<std::pair<size_t, float>>{{TREE_FADE, 0.5f}}, pattern_keeps([](float pattern) { return pattern >= 0.5f; }),
                                                           "a far tree at .5"}}) {
    bool made = false;
    for (const auto& writer : material::WRITER_FORMS) {
      WriterCase one;
      one.own_words = words;
      std::string error;
      if ((writer.form & MATERIAL_KIND) != kind || !one.Make(&bench, shaders, writer, plain, {}, &error)) continue;
      made = true;
      Mesh mesh = {.key = ++key, .given = &one.given};
      compare(met(&one, rays_of(one, {}), {{.mesh = &mesh, .copies = {one.copy}}}), want, std::format("0x{:08X}, {}", writer.hash, name));
      break;
    }
    say(made, std::string(name) + " was drawn");
  }

  const double want = kept_by_game(half.get());
  {
    const auto one = rigid(*half_writer, dissolving, HALF_GONE);
    GiveMask(one.get(), maps);
    Mesh mesh = {.key = ++key, .given = &one->given};
    compare(met(one.get(), one->Rays(), {{.mesh = &mesh, .copies = {one->copy}}}), want, "with a mask, over all of it");
  }
  // Its micromaps' opaque parts ask no ray by themselves. It is drawn whole until they are there: then rays meet it without a question.
  {
    constexpr uint32_t MOST_FRAMES = 2000;
    constexpr size_t OPAQUE_RAYS = 20;
    const auto one = rigid(*half_writer, dissolving, HALF_GONE);
    GiveMask(one.get(), maps);
    one->given.mask &= ~bridge_api::RT_MASK_REWRITTEN;
    Copy undissolved = one->copy;
    undissolved.words[RIGID_FADE / 4][RIGID_FADE % 4] = std::bit_cast<uint32_t>(1000.5f);
    const auto rays = one->Rays();
    Mesh mesh = {.key = ++key, .given = &one->given};
    std::vector<helper::HitReadRay> opaque;
    const std::string status = bridge_api::bridge.shared->rt_status;
    const bool bakes = status.find("DXR 1.2") != std::string::npos;
    say(bakes, std::format("micromaps need DXR 1.2, the helper: {}", status.substr(0, 40)));
    scene->micromaps = true;
    for (uint32_t tried = 0; bakes && tried < MOST_FRAMES && opaque.size() < OPAQUE_RAYS; ++tried) {
      one->DrawGame(scene, &bench, maps, nullptr, nullptr);
      const auto answers = TraceCase(scene, one.get(), nullptr, &bench, maps, rays, tried == 0, {{.mesh = &mesh, .copies = {undissolved}}});
      opaque.clear();
      for (size_t ray = 0; ray < rays.size(); ++ray) {
        if (answers[ray].met_numbers == helper::HIT_READ_NUMBERS && (answers[ray].state & helper::HIT_READ_ASKED) == 0) opaque.push_back(rays[ray]);
      }
      Sleep(5);
    }
    say(opaque.size() >= OPAQUE_RAYS, std::format("{} of {} rays meet its micromaps' opaque parts while it is whole", opaque.size(), rays.size()));
    if (!opaque.empty()) compare(met(one.get(), opaque, {{.mesh = &mesh, .copies = {one->copy}}}), want, "where its micromaps are opaque");
    scene->micromaps = false;
  }
  // And without it the game's alpha times the fade: its own pixel at each ray. UVs of 11 bits move a mask's edge by a ray or two.
  {
    constexpr uint32_t WRONG = 5;
    constexpr uint32_t EACH_WAY = 20;
    const auto one = rigid(*half_writer, plain, 0.6f);
    GiveMask(one.get(), maps);
    std::vector<decode_bench::Truth> pixels;
    std::vector<uint8_t> left_out;
    one->DrawGame(scene, &bench, maps, &pixels, &left_out);
    const auto rays = one->Rays();
    Mesh mesh = {.key = ++key, .given = &one->given};
    const auto answers = trace(one.get(), rays, {{.mesh = &mesh, .copies = {one->copy}}});
    uint32_t there = 0;
    uint32_t wrong = 0;
    for (uint32_t ray = 0; ray < rays.size(); ++ray) {
      const bool written = pixels[WriterCase::TexelOf(ray)].written;
      there += written ? 1 : 0;
      wrong += answers[ray].met_numbers != (written ? helper::HIT_READ_NUMBERS : 0u) ? 1 : 0;
    }
    say(wrong <= WRONG && there >= EACH_WAY && rays.size() - there >= EACH_WAY, std::format("with a mask, without the pattern at .60: {} of {} rays not as the game's pixel, which is there at {}", wrong, rays.size(), there));
  }
  const auto& facing = half->made.facing;
  Mesh front = {.key = ++key, .given = &half->given};
  Mesh back = {.key = ++key, .given = &half->given};
  const Copy behind = moved(half->copy, {static_cast<float>(-BEHIND * facing[0]), static_cast<float>(-BEHIND * facing[1]), static_cast<float>(-BEHIND * facing[2])});
  compare(met(half.get(), rays_of(*half, {}), {{.mesh = &front, .copies = {half->copy}}, {.mesh = &back, .copies = {behind}}}), want, "two walls, one behind the other");

  // The draw's first placement is whole, its second one fades.
  Mesh pair = {.key = ++key, .given = &half->given};
  Copy whole = half->copy;
  whole.words[RIGID_FADE / 4][RIGID_FADE % 4] = std::bit_cast<uint32_t>(1000.5f);
  const std::vector<Draw> both = {{.mesh = &pair, .copies = {whole, moved(half->copy, {0.f, ABOVE, 0.f})}}};
  compare(met(half.get(), rays_of(*half, {}), both), 1.0, "the first placement of two");
  compare(met(half.get(), rays_of(*half, {0.f, ABOVE, 0.f}), both), want, "the second one, which fades alone");

  // Out of the view a thing that the game stops drawing stays as it drew it last.
  scene->kept_frames = twattila::kept_casters::KEPT_FOREVER;
  Mesh kept = {.key = ++key, .given = &half->given};
  Mesh other = {.key = ++key, .given = &half->given};
  const auto far_rays = rays_of(*half, {OUT_OF_VIEW, 0.f, 0.f});
  compare(met(half.get(), far_rays, {{.mesh = &kept, .copies = {moved(half->copy, {OUT_OF_VIEW, 0.f, 0.f})}}}), want, "out of the view, drawn");
  compare(met(half.get(), far_rays, {{.mesh = &other, .copies = {moved(whole, {OUT_OF_VIEW, 4 * ABOVE, 0.f})}}}), want, "out of the view, drawn no more");
  say(mask_halves[0] != 0 && mask_halves[1] != 0 && mask_cycles.size() > 1, std::format("{} and {} rows in the two halves of the masks, {} cycles", mask_halves[0], mask_halves[1], mask_cycles.size()));
  std::printf("fade: %s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// Bars, written before the first run: tw_rt_material's (2/255 a value, a degree of the normal) at every ray, but those where the game's own answer
// moves by half of that when its inputs move by a millionth, at most LEFT_OUT of all. The truth lies four bars off the rock's own and off the ground's.
// The ground's camera looks at the rock from CAMERA_AWAY: from the far maps' end (60 m) on the game shows neither where the weights stay under 9.
int RockCell(Scene* scene, const std::filesystem::path& shaders) {
  constexpr uint32_t WAIT_FRAMES = 400;
  constexpr uint32_t FAR_MAP_FRAMES = 100;
  constexpr double CAMERA_AWAY = 20;  // metres
  // rt_terrain_join.hlsli's TERRAIN_BLEND_*, three bits a part: colour and alpha of the colour's, the normal's and the gloss' target.
  constexpr uint32_t ALL_ADD = 0b001'001'001'001'001'001;
  constexpr uint32_t NORMAL_BY_ALPHA = 0b001'001'001'010'001'001;
  constexpr uint32_t BLENDS_UNKNOWN = 0b100'100'100'100'100'100;  // rt_terrain_bake.hpp's: no material draw came
  struct State {
    uint32_t join;
    uint32_t blends;
    size_t run;
    bool no_alpha = false;  // most of the game's rocks: the ground's colour with the rock's normal added to its own
    bool own_normal = false;  // the infield's join (1) takes the mask's share alone from the sums, no normal: only its values can differ
  };
  constexpr auto STATES = std::to_array<State>({{0, ALL_ADD, 0}, {3, NORMAL_BY_ALPHA, 1}, {4, NORMAL_BY_ALPHA, 2}, {8, ALL_ADD, 9}, {0, ALL_ADD, 0, true}, {1, ALL_ADD, 0, false, true}});
  // How the game shares a mesh's rocks out: the instances of its depth draws and of its material draws.
  struct Shares {
    std::vector<UINT> depth;
    std::vector<UINT> materials;
  };
  const std::array<Shares, 2> SPLIT = {{{.depth = {2, 3}, .materials = {5}}, {.depth = {5}, .materials = {2, 3}}}};
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 64, 1);
  scene->kept_frames = 1;
  Ground ground;
  ground.Make(scene);
  uint32_t blends = 0;
  scene->before_request = [&] {
    ground.Give(scene);
    scene->surfaces.SetRockBlends(std::vector<uint32_t>(scene->surfaces.RockKeys().size(), blends));
  };
  bool passed = true;
  const auto say = [&](bool good, const std::string& what) {
    std::printf("  %s: %s\n", good ? "ok" : "BAD", what.c_str());
    passed = passed && good;
  };
  uint64_t key = 20000;
  size_t compared = 0;
  size_t left_out = 0;
  uint32_t writers = 0;
  uint32_t rocks = 0;  // in the table
  for (const auto& writer : material::WRITER_FORMS) {
    if ((writer.form & MATERIAL_KIND) != MATERIAL_KIND_ROCK) continue;
    ++rocks;
    for (const State& state : STATES) {
      WriterCase rock;
      rock.all_packs = true;
      rock.no_alpha = state.no_alpha;
      std::string error;
      if (!rock.Make(&bench, shaders, writer, decode_bench::RUNS[state.run], {}, &error)) {
        if (!error.empty()) End(error);
        std::printf("  0x%08X is neither in the dump nor in the census\n", writer.hash);
        break;
      }
      writers += (&state == STATES.data() ? 1u : 0u);
      std::vector<decode_bench::Truth> unused;
      std::vector<uint8_t> unused_too;
      rock.DrawGame(scene, &bench, maps, &unused, &unused_too);
      ground.request.join = state.join + 1;
      ground.request.blends = UINT32_MAX;
      for (size_t axis = 0; axis < ground.camera.size(); ++axis) {
        ground.camera[axis] = static_cast<float>(((rock.made.places[0][axis] + rock.made.places[1][axis] + rock.made.places[2][axis]) / 3) - (CAMERA_AWAY * Ground::VIEW[axis]));
      }
      ground.SetConstants(state.run == 1, state.run == 2);
      for (auto& level : ground.request.levels) {
        level[0] = static_cast<float>(rock.made.places[0][0]);
        level[1] = static_cast<float>(rock.made.places[0][2]);
      }
      blends = state.blends;
      const auto rays = rock.Rays();
      std::vector<Ground::Place> places;
      for (const auto& ray : rays) places.push_back(Ground::PlaceOf(ray, 0.5f, 1e-5f));
      const auto truth_of = [&](size_t which, uint32_t word, float share) {
        const auto whole = bench.ReadTargets(which);
        Ground::Rock given = {.blends = word};
        for (size_t target = 0; target < 3; ++target) {
          for (uint32_t ray = 0; ray < rays.size(); ++ray) {
            auto& texel = given.targets[target].emplace_back(whole[target][WriterCase::TexelOf(ray)]);
            for (float& value : texel) value *= share;
          }
        }
        return ground.Truth(places, true, &given);
      };
      const auto truth = truth_of(0, state.blends, 1.f);
      const auto rock_alone = truth_of(0, 0u, 1.f);
      const auto ground_alone = truth_of(0, ALL_ADD, 0.f);
      std::vector<uint8_t> moves(rays.size());
      for (size_t which = 1; which <= decode_bench::MOVED; ++which) {
        const auto moved = truth_of(which, state.blends, 1.f);
        for (size_t ray = 0; ray < rays.size(); ++ray) {
          const auto [value, degrees] = Ground::Apart(truth[ray], moved[ray]);
          moves[ray] |= (value > decode_bench::COLOUR_BAR / 2 || degrees > decode_bench::NORMAL_BAR / 2) ? 1 : 0;
        }
      }

      Mesh mesh = {.key = ++key, .given = &rock.given};
      const auto trace = [&] {
        rock.DrawGame(scene, &bench, maps, nullptr, nullptr);
        return TraceCase(scene, &rock, &mesh, &bench, maps, rays, false);
      };
      const auto is_there = [](const auto& answer) { return (answer.state & helper::HIT_READ_THERE) != 0; };
      std::vector<helper::HitReadDecoded> answers;
      const auto widen = [](std::array<float, 2>* most, const std::array<float, 2>& apart) { *most = {std::max((*most)[0], apart[0]), std::max((*most)[1], apart[1])}; };
      // `answers` against `right`, without the rays left out.
      const auto off_from = [&](const std::vector<Ground::Answer>& right) {
        std::array<float, 2> off = {};
        for (size_t ray = 0; ray < rays.size(); ++ray) {
          if (moves[ray] != 0) continue;
          widen(&off, is_there(answers[ray]) ? Ground::Apart(Ground::AnswerOf(answers[ray]), right[ray]) : std::array{1.f, 180.f});
        }
        return off;
      };
      const auto within = [](const std::array<float, 2>& off) { return off[0] <= decode_bench::COLOUR_BAR && off[1] <= decode_bench::NORMAL_BAR; };
      for (uint32_t frame = 0; frame < WAIT_FRAMES; ++frame) {
        answers = trace();
        // Once more after all are there: the ground's sums are said to be held after the frame that opened them. Its maps, whose mips nothing here
        // names, may still be on their way then: until the answer is right.
        if (frame != 0 && std::atomic_ref(bridge_api::bridge.shared->rt_ground_held).load(std::memory_order_acquire) == ground.request.generation
            && std::ranges::all_of(answers, [&](const auto& answer) { return is_there(answer) && (answer.state & helper::HIT_READ_MISSING) == 0; })
            && within(off_from(truth))) break;
        Sleep(5);
      }
      std::array<float, 2> to_rock = {};
      std::array<float, 2> to_ground = {};
      for (size_t ray = 0; ray < rays.size(); ++ray) {
        widen(&to_rock, Ground::Apart(truth[ray], rock_alone[ray]));
        widen(&to_ground, Ground::Apart(truth[ray], ground_alone[ray]));
        if (moves[ray] != 0) {
          ++left_out;
        } else {
          ++compared;
        }
      }
      const auto differs = [&](const std::array<float, 2>& apart) { return apart[0] > 4.f * decode_bench::COLOUR_BAR && (state.own_normal || apart[1] > 4.f * decode_bench::NORMAL_BAR); };
      const auto off = off_from(truth);
      say(within(off) && (state.no_alpha ? to_ground[1] > 4.f * decode_bench::NORMAL_BAR : differs(to_rock) && differs(to_ground)),
          std::format("0x{:08X}, join {}, blends {:05X}, run {}{}: {:.5f} off at most, normals {:.3f} degrees; the truth is {:.3f}, {:.1f} from the rock's own and {:.3f}, {:.1f} from the ground's", writer.hash,
                      state.join, state.blends, state.run, state.no_alpha ? ", no alpha" : "", off[0], off[1], to_rock[0], to_rock[1], to_ground[0], to_ground[1]));

      // Its depth draw's surface alone, and what rt_terrain_bake.hpp's EndFrame says then.
      scene->rock_materials.emplace();
      blends = BLENDS_UNKNOWN;
      std::array<float, 2> off_ground = {};
      for (uint32_t frame = 0; frame < FAR_MAP_FRAMES; ++frame) {
        answers = trace();
        off_ground = off_from(ground_alone);
        if (within(off_ground)) break;
        Sleep(5);
      }
      say(within(off_ground), std::format("a rock whose material draw does not come is the ground: {:.5f} off at most, normals {:.3f} degrees", off_ground[0], off_ground[1]));
      // Its outside may look down (0x17F0F5DC's run 2 does): the map's normal is not turned round there either. Fault rock_front.
      double least = 1;
      for (size_t ray = 0; ray < rays.size(); ++ray) least = std::min(least, ShadingCosine(answers[ray], rays[ray].direction, false));
      say(least > SHADING_BAR, std::format("its normal is not turned round, the side the rays meet looks {}: cosine {:.5f} at the least", rock.made.facing[1] < 0 ? "down" : "up", least));
      if (&state != STATES.data()) {
        scene->rock_materials.reset();
        continue;
      }
      const uint32_t join = std::exchange(ground.request.join, 0u);
      answers = trace();
      say(std::ranges::none_of(answers, is_there), "nor has it a material without the game's join");
      ground.request.join = join;
      blends = state.blends;
      for (const Shares& shares : SPLIT) {
        for (size_t met = 0; met < shares.depth.size(); ++met) {
          // The rays meet the first copy of depth draw `met`; the others stand over it, out of their way.
          std::vector<Draw> draws;
          uint32_t above = 0;
          for (size_t draw = 0; draw < shares.depth.size(); ++draw) {
            draws.push_back({.mesh = &mesh, .copies = std::vector<Copy>(shares.depth[draw], rock.copy)});
            for (UINT copy = 0; copy < shares.depth[draw]; ++copy) {
              if (draw != met || copy != 0) {
                draws.back().copies[copy].rows[1][3] += 8.f * static_cast<float>(++above);
              }
            }
          }
          scene->rock_materials = shares.materials;
          rock.DrawGame(scene, &bench, maps, nullptr, nullptr);
          answers = TraceCase(scene, &rock, &mesh, &bench, maps, rays, false, draws);
          const auto off_split = off_from(truth);
          say(within(off_split), std::format("{} depth draws, {} material draws, a rock of depth draw {}: {:.5f} off at most, normals {:.3f} degrees", shares.depth.size(), shares.materials.size(), met,
                                             off_split[0], off_split[1]));
        }
      }
      scene->rock_materials.reset();
      ground.request.join = 0;
      answers = trace();
      say(std::ranges::none_of(answers, is_there), "a rock without the game's join has no material");
    }
  }
  say(writers == rocks && static_cast<double>(left_out) <= decode_bench::LEFT_OUT * static_cast<double>(left_out + compared), std::format("{} of {} writers, {} rays compared, {} left out", writers, rocks, compared, left_out));
  scene->before_request = nullptr;
  std::printf("rock: %s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// The add-on's four shared buffers without materials: it lets them go once the helper is done with the last request that named them
// (rt_material_table.hpp Begin), the helper lets go of its own hold on them.
int LetGoCell(Scene* scene, std::string_view cell) {
  constexpr uint32_t WITH = 20;  // frames with materials
  const bool fails = cell == "told_failed";
  const bool by_row = cell == "row_off";
  scene->frame = REFUSED_FROM - WITH;
  auto& shared = *bridge_api::bridge.shared;
  const auto done = [&] { return std::atomic_ref(shared.rt_trace_frame).load(std::memory_order_acquire); };
  uint32_t failed = 0;
  const auto bar = [&failed](const char* what, bool good) {
    std::printf("%s %s\n", (good ? "PASS" : "FAIL"), what);
    failed += good ? 0u : 1u;
  };
  ComPtr<IDXGIDevice> own;
  ComPtr<IDXGIAdapter> adapter;
  ComPtr<ID3D11Device> other;
  Check(scene->device.As(&own), "the device");
  Check(own->GetAdapter(&adapter), "its adapter");
  Check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &other, nullptr, nullptr), "another device");
  // Whether anybody still holds the buffer, asked for 5 s: the card has its memory back only when nobody does.
  const auto nobody_has = [&](uint64_t handle) {
    for (uint32_t tries = 0; tries < 250; ++tries) {
      scene->context->Flush();
      ComPtr<ID3D11Buffer> buffer;
      if (FAILED(other->OpenSharedResource(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handle)), IID_PPV_ARGS(&buffer)))) return true;
      Sleep(20);
    }
    return false;
  };
  Mesh house = {.key = 100, .seed = 1};
  Mesh barn = {.key = 101, .blend = true, .seed = 2};
  const std::vector<Draw> draws = {{.mesh = &house, .textures = 1, .constants = 3, .copies = {MakeCopy(300.f, 100.f, 10), MakeCopy(300.f, 160.f, 11)}},
                                   {.mesh = &barn, .textures = 3, .constants = 29, .copies = {MakeCopy(500.f, 100.f, 30)}}};
  uint32_t last_named = 0;
  uint64_t handle = 0;
  uint32_t early = 0;
  uint32_t late = 0;
  bool there = false;
  uint32_t right = 0;  // the last frame's hits: a surface with its draw's own words, or a hit without one
  uint32_t bare = 0;
  constexpr uint32_t HITS = 3;
  const auto trace = [&](bool asks) {
    scene->asks_materials = asks;
    std::vector<helper::HitReadRay> rays;
    for (const Draw& draw : draws) {
      for (const Copy& copy : draw.copies) rays.push_back(Scene::RayOnto(copy.rows, 0));
    }
    scene->Ask(rays, 0u);
    const uint32_t before = done();
    const bool traced = scene->Trace(draws, 5);
    const uint32_t after = done();
    there = scene->surfaces.VertexValues() != nullptr;
    if (scene->surfaces.On()) {
      last_named = scene->frame;
      handle = shared.rt_vertex_values;
    } else if (there) {
      late += (static_cast<int32_t>(before - last_named) >= 0) ? 1u : 0u;
    } else {
      early += (static_cast<int32_t>(after - last_named) < 0) ? 1u : 0u;
    }
    right = 0;
    bare = 0;
    if (traced && scene->Answered()) {
      const auto answers = scene->Answers(rays.size());
      for (size_t draw = 0, ray = 0; draw < draws.size(); ++draw) {
        for (const Copy& copy : draws[draw].copies) {
          Expected want = scene->Drawn()[draw];
          want.copy = copy;
          want.triangle = 0;
          const helper::HitReadAnswer& got = answers[ray++];
          right += (got.entry_surface != 0 && scene->Differs(want, got, false, true).empty()) ? 1u : 0u;
          bare += (got.hit[0] == 1 && got.entry_surface == 0) ? 1u : 0u;
        }
      }
    }
    ++scene->frame;
    Sleep(20);
  };
  for (uint32_t index = 0; index < WITH; ++index) trace(true);
  bar("CONTROL: with materials every hit has its draw's own", right == HITS && there);
  const uint32_t generation = shared.rt_values_generation;

  if (fails) {
    // The trace of REFUSED_FROM fails, and no other follows it.
    scene->asks_materials = true;
    scene->Trace(draws, 5);
    last_named = scene->frame++;
    handle = shared.rt_vertex_values;
    bool fresh = false;
    for (uint32_t tries = 0; tries < 500 && scene->surfaces.VertexValues() != nullptr; ++tries) {
      Sleep(20);
      const uint32_t before = done();
      scene->surfaces.Begin(scene->device.Get(), false, false, true, &fresh);
      late += (scene->surfaces.VertexValues() != nullptr && static_cast<int32_t>(before - last_named) >= 0) ? 1u : 0u;
      early += (scene->surfaces.VertexValues() == nullptr && static_cast<int32_t>(done() - last_named) < 0) ? 1u : 0u;
    }
    std::printf("  the last request that named them: frame %u, the helper done with frame %u\n", last_named, done());
    bar("a failed last request lets them go too", scene->surfaces.VertexValues() == nullptr && done() == last_named);
    // The new scene is captured again.
    for (uint32_t tries = 0; tries < 200 && !(bare == HITS); ++tries) {
      scene->CaptureTilesAgain();
      house.captured = false;
      barn.captured = false;
      trace(false);
    }
  } else {
    uint32_t word_frame = 0;
    uint32_t surfaces_sent = 0;
    for (uint32_t index = 0; index < 60; ++index) {
      const bool asks = by_row ? false : !bridge_api::RefusesHitMaterials();
      if (!asks && word_frame == 0) {
        word_frame = scene->frame;
      }
      trace(asks);
      surfaces_sent += (!asks && (shared.rt_surface_count != 0 || shared.rt_values_generation != 0)) ? 1u : 0u;
    }
    std::printf("  no materials from frame %u on, the last request that named them: frame %u, the helper done with frame %u\n", word_frame, last_named, done());
    bar("the add-on is told within 16 traces", word_frame != 0 && word_frame <= REFUSED_FROM + 16);
    bar("it sends none from then on", surfaces_sent == 0);
    bar("its buffers are gone", !there);
  }
  bar("not before the helper is done with the last request that named them", early == 0);
  bar("and not later", late == 0);
  bar("the helper does not hold them either", nobody_has(handle));
  bar("every hit goes on without a surface", bare == HITS);
  if (by_row) {
    // The row on again: the scene comes in once more (rt_core.hpp, Begin's `fresh`).
    scene->kept_frames = 1;
    scene->CaptureTilesAgain();
    house.captured = false;
    barn.captured = false;
    trace(true);
    scene->kept_frames = twattila::kept_casters::KEPT_FOREVER;
    for (uint32_t index = 0; index < WITH; ++index) trace(true);
    bar("the row on again: new buffers under the next number", there && shared.rt_values_generation == generation + 1);
    bar("and every hit has its draw's own", right == HITS);
  }
  uint32_t restarted = 0;
  uint32_t let_go = 0;
  uint32_t unopened = 0;
  uint32_t layer_errors = 0;
  bool layer = false;
  const std::string helper_log = tw_test::ReadHelperLog();
  if (!tw_test::IsHelperLogOf(helper_log)) End("the log is not this run's own helper's");  // the set-up's end, no bar (main)
  std::istringstream log(helper_log);
  for (std::string line; std::getline(log, line);) {
    restarted += line.find("Started again after a failed request") != std::string::npos ? 1u : 0u;
    let_go += line.find("no memory for their pools: the rays go on without") != std::string::npos ? 1u : 0u;
    unopened += line.find("the add-on's buffers could not be opened") != std::string::npos ? 1u : 0u;
    layer = layer || line.find("(D3D12 debug layer on") != std::string::npos;
    const bool error = line.find("D3D12: ERROR") != std::string::npos || line.find("D3D12: CORRUPTION") != std::string::npos;
    layer_errors += error ? 1u : 0u;
    if (error || line.find("Hit materials") != std::string::npos || line.find("Started again") != std::string::npos) std::printf("  helper: %s\n", line.substr(0, 400).c_str());
  }
  bar("the helper opened every buffer that a request named", unopened == 0);
  bar(fails ? "CONTROL: that request failed" : by_row ? "CONTROL: the helper refused nothing" : "CONTROL: the helper refused them once",
      restarted == (fails ? 1u : 0u) && let_go == ((fails || by_row) ? 0u : 1u));
  if (by_row) bar("D3D12's debug layer ran, not one error of it", layer && layer_errors == 0);
  std::printf("%s: %s\n", std::string(cell).c_str(), (failed == 0 ? "PASS" : "FAIL"));
  return failed == 0 ? 0 : 1;
}

// The materials come while the scene stands (R-2987): meshes captured without them get their corners' values beside a draw, by the list of their own in
// the bridge, and nothing is built again. Written before the first run: every ray is right in every frame, and what a ray meets has the record it had.
int AddedCell(Scene* scene) {
  constexpr uint32_t STILL_FRAMES = 60;
  constexpr uint32_t LAST_FRAMES = 40;
  uint32_t wrong = 0;
  bool passed = true;
  const auto say = [&](bool good, const std::string& what) {
    std::printf("  %s: %s\n", good ? "ok" : "BAD", what.c_str());
    passed = passed && good;
  };
  Mesh house = {.key = 100, .seed = 1};
  Mesh barn = {.key = 101, .blend = true, .seed = 2};
  Mesh tower = {.key = 102, .seed = 3};
  Mesh shed = {.key = 103, .seed = 4};
  Mesh later = {.key = 104, .seed = 5};
  // Each draw has two places. The house's second draw stands turned otherwise: what brings its values is another instance than the first captured one.
  const auto copies = [](float x, uint32_t seed) { return std::vector{MakeCopy(x, 100.f, seed), MakeCopy(x, 160.f, seed + 1)}; };
  const std::vector<Draw> all = {{.mesh = &house, .textures = 1, .constants = 3, .copies = copies(300.f, 10)}, {.mesh = &house, .textures = 2, .constants = 17, .copies = copies(400.f, 21)},
                                 {.mesh = &barn, .textures = 3, .constants = 29, .copies = copies(500.f, 32)}, {.mesh = &tower, .textures = 5, .constants = 31, .copies = copies(600.f, 43)},
                                 {.mesh = &shed, .textures = 6, .constants = 37, .copies = copies(700.f, 54)}, {.mesh = &later, .textures = 7, .constants = 41, .copies = copies(800.f, 65)}};
  constexpr size_t LATER = 5;  // of `all`: not in the scene before the materials are
  Standing standing;
  std::map<std::pair<uint64_t, std::pair<float, float>>, uint32_t> records;  // what a ray met at each place, the first time
  // One frame with `drawn` of `all`, then a ray onto each copy that stands.
  const auto frame = [&](std::initializer_list<size_t> drawn, const char* what) {
    std::vector<Draw> draws;
    for (const size_t draw : drawn) draws.push_back(all[draw]);
    std::vector<helper::HitReadRay> rays;
    std::vector<std::pair<uint64_t, std::pair<float, float>>> asked;
    for (const auto& [key, want] : standing.Copies()) {
      rays.push_back(Scene::RayOnto(want.copy.rows, want.triangle));
      asked.push_back(key);
    }
    if (!rays.empty()) scene->Ask(rays, 0u);
    if (!scene->Trace(draws, 5)) End(std::format("{}: not traced: {}", what, bridge_api::bridge.status));
    const auto answers = (rays.empty() ? std::span<const helper::HitReadAnswer>() : scene->Answers(rays.size()));
    standing.Take(draws, scene->Drawn(), 0u);
    uint32_t bad = 0;
    for (size_t ray = 0; ray < rays.size(); ++ray) {
      const Expected& want = standing.Copies().at(asked[ray]);
      const std::string differs = scene->Differs(want, answers[ray], false, false);
      const auto [record, first] = records.try_emplace(asked[ray], answers[ray].hit[2]);
      if (differs.empty() && record->second == answers[ray].hit[2]) continue;
      if (bad++ < 4) std::printf("  %s, %s: %s%s\n", what, want.name.c_str(), differs.c_str(), record->second != answers[ray].hit[2] ? ", another record" : "");
    }
    ++scene->frame;
    Sleep(10);
    wrong += bad;
    return bad;
  };

  // The helper says that they wait; the add-on sends none.
  scene->asks_materials = false;
  frame({0, 1, 2, 3, 4}, "captured without materials");
  uint32_t bad = 0;
  for (uint32_t index = 1; index < STILL_FRAMES; ++index) bad += (index % 4 == 0 ? frame({0, 1, 2, 3, 4}, "without materials") : frame({}, "without materials"));
  say(bad == 0, "60 frames without materials: every place stands, without a surface");

  scene->asks_materials = true;
  scene->soldier = false;
  say(frame({}, "with materials, nothing drawn") == 0, "with materials what is not drawn stands as it did");
  // The still camera: no capture in the request.
  say(frame({0}, "the house's first draw alone") == 0, "a request without one capture: the house's first draw has its material and its own corners, its second one, not drawn yet, none");
  say(frame({1}, "the house's second draw alone") == 0, "its second draw has them too, without values of its own");
  // A mesh of another size under the key, in a request that is right otherwise: the helper leaves it out.
  scene->before_request = [&] { scene->surfaces.added_corners.push_back({.key = shed.key, .first_corner = 0, .triangles = (CORNERS / 3) - 4}); };
  shed.has_values = true;  // no values with this draw
  scene->without_values = &shed;
  say(frame({4}, "the shed under another size") == 0, "values of another size under the shed's key are not taken");
  scene->before_request = nullptr;
  scene->without_values = nullptr;
  shed.has_values = false;
  // Two that stand beside a new one, in one request: one round of copies.
  scene->soldier = true;
  say(frame({3, LATER, 2}, "two that stand and a new one") == 0, "two that stand get theirs beside a new mesh's");
  say(frame({4}, "the shed") == 0, "the shed gets its own at its next draw");
  bad = 0;
  for (uint32_t index = 0; index < LAST_FRAMES; ++index) bad += (index % 4 == 0 ? frame({0, 1, 2, 3, 4, LATER}, "behind it") : frame({}, "behind it"));
  say(bad == 0, "40 frames more: every place has its own draw's material, words, rows and corners");
  say(std::ranges::all_of(standing.Copies(), [](const auto& copy) { return copy.second.surface; }) && standing.Copies().size() == all.size() * 2, "all twelve places have one");
  std::printf("  %zu places, %u rays wrong\n", standing.Copies().size(), wrong);
  std::printf("added: %s\n", passed ? "PASS" : "FAIL");
  return passed ? 0 : 1;
}

// Refused in one battle, asked for again in the next (rt_d3d12.hpp, rt_kept_frames 1), with the add-on going by the helper's word as rt_core.hpp does.
// Written before the first run: every hit has its draw's own or, while the materials are out, no surface, never another's.
int AgainCell(Scene* scene, const std::filesystem::path& shaders, std::string_view cell) {
  constexpr uint32_t WITH = 40;      // frames with materials before
  constexpr uint32_t BACK_IN = 60;   // and until they must be back
  constexpr uint32_t AFTER = 60;     // and behind that
  constexpr double BAR = 0.04;       // FadeCell's
  constexpr size_t FADE = 3;         // a rigid object's fade in thousandths (rt_material_inputs.hpp)
  constexpr uint32_t MOST_FRAMES = 2000;
  constexpr size_t OPAQUE_RAYS = 20;
  const uint32_t refused_from = (cell == "again_late") ? NEXT_BATTLE - 1 : REFUSED_FROM;
  uint32_t failed = 0;
  const auto bar = [&failed](const std::string& what, bool good) {
    std::printf("%s %s\n", (good ? "PASS" : "FAIL"), what.c_str());
    failed += good ? 0u : 1u;
  };

  // A fence that the game fades out, whole at first. It comes with the new battle.
  decode_bench::Bench bench(scene->device.Get(), scene->context.Get(), {});
  SmoothMaps maps;
  maps.Make(scene->device.Get(), 64, 1);
  const decode_bench::Run& dissolving = *std::ranges::find_if(decode_bench::RUNS, &decode_bench::Run::dissolves);
  std::unique_ptr<WriterCase> fence;
  for (const auto& writer : material::WRITER_FORMS) {
    if ((writer.form & (MATERIAL_KIND | MATERIAL_CUTS | MATERIAL_UNLIT)) != (MATERIAL_KIND_RIGID | MATERIAL_CUTS)) continue;
    fence = std::make_unique<WriterCase>();
    fence->own_words = {{FADE, 650.5f}};
    std::string error;
    if (fence->Make(&bench, shaders, writer, dissolving, {}, &error) && !fence->shader.cut_before && fence->shader.variables.contains("g_dissolve_enable") && fence->shader.covers == 0) break;
    fence.reset();
  }
  if (!fence) End("no writer that dissolves");
  fence->given.mask = hit::pages.Use(maps.View(MATERIAL_MAP_DIFFUSE), hit::DEFINE_KEEP_TOP) | (3u << bridge_api::RT_MASK_CHANNEL_SHIFT);
  for (size_t corner = 0; corner < 3; ++corner) {
    const auto& words = fence->given.corners[corner];  // layout RIGID: its UV first
    fence->given.mask_uvs[corner] = decode_bench::Half(std::bit_cast<float>(words[0])) | (decode_bench::Half(std::bit_cast<float>(words[1])) << 16u);
  }
  Copy whole = fence->copy;
  whole.words[FADE / 4][FADE % 4] = std::bit_cast<uint32_t>(1000.5f);
  Mesh fence_mesh = {.key = 102, .given = &fence->given};
  scene->micromaps = true;

  Mesh house = {.key = 100, .seed = 1};
  Mesh barn = {.key = 101, .blend = true, .seed = 2};
  // Behind the fence: Trace takes the fence's textures as DrawGame has left them bound.
  std::vector<Draw> draws = {{.mesh = &house, .textures = 1, .constants = 3, .copies = {MakeCopy(300.f, 100.f, 10), MakeCopy(300.f, 160.f, 11)}},
                             {.mesh = &barn, .textures = 3, .constants = 29, .copies = {MakeCopy(500.f, 100.f, 30)}}};
  constexpr uint32_t HITS = 3;
  uint32_t strange = 0;
  uint32_t right_from = 0;  // the first frame of the present run of frames whose every hit is right
  uint32_t bare_from = 0;
  uint32_t right_frames = 0;
  const bool bakes = std::string(bridge_api::bridge.shared->rt_status).find("DXR 1.2") != std::string::npos;
  const auto fence_rays = fence->Rays();
  std::vector<helper::HitReadRay> opaque;  // those that meet the whole fence without a question
  const auto find_opaque = [&](const std::vector<helper::HitReadDecoded>& answers) {
    opaque.clear();
    for (size_t ray = 0; ray < answers.size(); ++ray) {
      if (answers[ray].met_numbers == helper::HIT_READ_NUMBERS && (answers[ray].state & helper::HIT_READ_ASKED) == 0) opaque.push_back(fence_rays[ray]);
    }
  };
  uint32_t returns = NEXT_BATTLE;  // the frame from which the add-on hears the helper's word
  scene->frame = refused_from - WITH;
  for (; scene->frame < returns + BACK_IN + AFTER; ++scene->frame) {
    if (scene->frame == NEXT_BATTLE) {
      bar("CONTROL: the materials were there, then out to the old battle's end", right_frames >= WITH / 2 && bare_from != 0 && bare_from <= refused_from + 16);
      scene->CaptureTilesAgain();
      house.captured = false;
      barn.captured = false;
      draws.insert(draws.begin(), {.mesh = &fence_mesh, .copies = {whole}});
    }
    scene->kept_frames = (scene->frame == NEXT_BATTLE) ? 1u : twattila::kept_casters::KEPT_FOREVER;
    // The add-on hears late: the fence's micromaps are in before one surface comes. What they were built with is the new battle's first trace's alone.
    const bool deaf = cell == "again" && bakes && scene->frame >= NEXT_BATTLE && scene->frame < NEXT_BATTLE + MOST_FRAMES && opaque.size() < OPAQUE_RAYS;
    scene->asks_materials = !deaf && !bridge_api::RefusesHitMaterials();
    if (deaf) {
      returns = scene->frame + 1;
      scene->Ask(fence_rays, 0u, true);
      if (!scene->Trace(draws, 5)) End(std::format("frame {} was not traced: {}", scene->frame, bridge_api::bridge.status));
      find_opaque(scene->Decoded(fence_rays.size()));
      Sleep(5);
      continue;
    }
    std::vector<helper::HitReadRay> rays;
    for (const Draw& draw : draws) {
      if (draw.mesh == &fence_mesh) continue;
      for (const Copy& copy : draw.copies) rays.push_back(Scene::RayOnto(copy.rows, 0));
    }
    if (draws.front().mesh == &fence_mesh) fence->DrawGame(scene, &bench, maps, nullptr, nullptr);
    scene->Ask(rays, 0u);
    if (!scene->Trace(draws, 5)) End(std::format("frame {} was not traced: {}", scene->frame, bridge_api::bridge.status));
    const auto answers = scene->Answers(rays.size());
    uint32_t right = 0;
    uint32_t bare = 0;
    size_t ray = 0;
    for (size_t draw = 0; draw < draws.size(); ++draw) {
      if (draws[draw].mesh == &fence_mesh) continue;
      for (const Copy& copy : draws[draw].copies) {
        Expected want = scene->Drawn()[draw];
        want.copy = copy;
        want.triangle = 0;
        want.surface = true;
        const helper::HitReadAnswer& got = answers[ray++];
        const bool out = got.hit[0] == 1 && got.entry_surface == 0;
        // The frame's own values are its first writer's (rt_material_table.hpp): the fence's, once it is drawn.
        const std::string differs = out ? "" : scene->Differs(want, got, false, scene->asks_materials && draws.front().mesh != &fence_mesh);
        right += (!out && differs.empty()) ? 1u : 0u;
        bare += out ? 1u : 0u;
        if (!differs.empty() && strange++ < 12) std::printf("  frame %u: %s\n", scene->frame, differs.c_str());
      }
    }
    if (scene->frame == returns) {
      right_from = 0;
      bare_from = 0;
    }
    right_frames += (right == HITS) ? 1u : 0u;
    right_from = (right == HITS) ? (right_from != 0 ? right_from : scene->frame) : 0u;
    bare_from = (bare == HITS) ? (bare_from != 0 ? bare_from : scene->frame) : 0u;
    Sleep(20);
  }
  std::printf("  every hit has its own again from frame %u on, the new battle's first is %u, the add-on hears of it from %u on\n", right_from, NEXT_BATTLE, returns);
  bar("the new battle has them again, and keeps them", right_from != 0 && right_from <= returns + BACK_IN);
  bar("no hit had another's or half of its own", strange == 0);

  // The fence, built in the new battle's first trace, whole until rays meet its micromaps' opaque parts without a question. Then it fades there too.
  for (uint32_t tried = 0; bakes && right_from != 0 && tried < MOST_FRAMES && opaque.size() < OPAQUE_RAYS; ++tried) {
    fence->DrawGame(scene, &bench, maps, nullptr, nullptr);
    find_opaque(TraceCase(scene, fence.get(), nullptr, &bench, maps, fence_rays, tried == 0, {{.mesh = &fence_mesh, .copies = {whole}}}));
    Sleep(5);
  }
  bar("CONTROL: rays meet the fence's micromaps' opaque parts (DXR 1.2)", opaque.size() >= OPAQUE_RAYS);
  if (!opaque.empty()) {
    std::vector<decode_bench::Truth> pixels;
    std::vector<uint8_t> left_out;
    fence->DrawGame(scene, &bench, maps, &pixels, &left_out);
    const double want = static_cast<double>(std::ranges::count_if(pixels, &decode_bench::Truth::written)) / static_cast<double>(pixels.size());
    const auto answers = TraceCase(scene, fence.get(), nullptr, &bench, maps, opaque, true, {{.mesh = &fence_mesh, .copies = {fence->copy}}});
    const auto [least, most] = std::ranges::minmax(answers, {}, &helper::HitReadDecoded::met_numbers);
    const std::array<double, 2> met = {least.met_numbers / static_cast<double>(helper::HIT_READ_NUMBERS), most.met_numbers / static_cast<double>(helper::HIT_READ_NUMBERS)};
    bar(std::format("a cut-out of the new battle's first trace fades: {:.4f} to {:.4f} of the pixels meet it, the game keeps {:.4f}", met[0], met[1], want),
        want > BAR && want < 1. - BAR && std::abs(met[0] - want) <= BAR && std::abs(met[1] - want) <= BAR);
  }

  uint32_t made = 0;
  uint32_t let_go = 0;
  uint32_t restarted = 0;
  const std::string helper_log = tw_test::ReadHelperLog();
  if (!tw_test::IsHelperLogOf(helper_log)) End("the log is not this run's own helper's");  // the set-up's end, no bar (main)
  std::istringstream log(helper_log);
  for (std::string line; std::getline(log, line);) {
    made += line.find("Hit materials: made") != std::string::npos ? 1u : 0u;
    let_go += line.find("no memory for their pools: the rays go on without") != std::string::npos ? 1u : 0u;
    restarted += line.find("Started again") != std::string::npos ? 1u : 0u;
    if (line.find("Hit materials") != std::string::npos || line.find("Started again") != std::string::npos) std::printf("  helper: %s\n", line.substr(0, 400).c_str());
  }
  std::printf("  made %u times, let go %u, started again %u\n", made, let_go, restarted);
  bar("made twice, let go once, the same scene object", made == 2 && let_go == 1 && restarted == 0);
  std::printf("%s: %s\n", std::string(cell).c_str(), (failed == 0 ? "PASS" : "FAIL"));
  return failed == 0 ? 0 : 1;
}

int AheadCell(Scene* scene) {
  constexpr uint32_t COMES_IN = 200;  // frames until the first materials must be there
  uint32_t failed = 0;
  const auto bar = [&failed](const std::string& what, bool good) {
    std::printf("%s %s\n", (good ? "PASS" : "FAIL"), what.c_str());
    failed += good ? 0u : 1u;
  };
  Mesh house = {.key = 100, .seed = 1};
  const std::vector<Draw> draws = {{.mesh = &house, .textures = 1, .constants = 3, .copies = {MakeCopy(300.f, 100.f, 10), MakeCopy(300.f, 160.f, 11)}}};
  const std::vector<helper::HitReadRay> rays = {Scene::RayOnto(draws[0].copies[0].rows, 0)};
  const std::array<float, 4> eye = Scene::Eye();
  std::vector<bridge_api::RtLight> torches;
  for (uint32_t torch = 0; torch < 200; ++torch) {  // more than the 128 of the light grid
    torches.push_back({.place = {Scene::EYE[0] + static_cast<float>(torch % 20) - 10.f, 1.5f, Scene::EYE[2] + static_cast<float>(torch / 20) - 5.f}, .reach = 9.f, .colour = {8.f, 5.f, 3.f}});
  }
  // One frame of the game; whether the ray's hit had its material. `path_flags`: 0 = no bounce light of paths, ray-traced bounce light in its place.
  const auto frame = [&](uint32_t path_flags) {
    scene->Ask(rays, 0u);
    if (!scene->Trace(draws, 5)) End(std::format("frame {} was not traced: {}", scene->frame, bridge_api::bridge.status));
    const bool there = scene->Answers(rays.size())[0].entry_surface != 0;
    auto* const context = scene->context.Get();
    if (!scene->torches.empty() && !bridge_api::TraceDi(context, {.frame = scene->frame, .width = WIDTH, .height = HEIGHT, .di_flags = bridge_api::RT_DI_LIGHTS})) End("the torches were not traced");
    if (!bridge_api::TraceBounce(context, {.frame = scene->frame, .width = WIDTH, .height = HEIGHT, .bounce_width = WIDTH / 2, .bounce_height = HEIGHT / 2, .scale = 2, .rays = 1, .range = 50.f,
                                           .view_projection = Scene::VIEW_PROJECTION, .eye = eye, .path_flags = path_flags})) {
      End("the bounce light was not traced");
    }
    if (!bridge_api::TraceReflections(context, {.frame = scene->frame, .width = WIDTH, .height = HEIGHT, .flags = bridge_api::RT_REFLECTIONS | (path_flags & ~bridge_api::RT_PATH_TRACING),
                                                .view_projection = Scene::VIEW_PROJECTION, .eye = eye})) {
      End("the reflections were not traced");
    }
    ++scene->frame;
    Sleep(20);
    return there;
  };
  uint32_t waited = 0;
  while (waited < COMES_IN && !frame(bridge_api::RT_PATH_TRACING)) ++waited;
  bar(std::format("CONTROL: the hits' materials came ({} frames)", waited), waited < COMES_IN);
  const auto turns = [&] {
    for (const uint32_t cache : {0u, bridge_api::RT_PATH_SHARC}) {
      for (const bool lit : {false, true}) {
        scene->torches = (lit ? torches : std::vector<bridge_api::RtLight>());
        const uint32_t paths = bridge_api::RT_PATH_TRACING | cache | (lit ? bridge_api::RT_PATH_TORCH_LIGHT : 0u);
        for (const uint32_t path_flags : {paths, paths, paths, 0u, 0u, 0u, paths, paths, paths}) frame(path_flags);
      }
    }
  };
  turns();
  scene->asks_materials = false;
  for (uint32_t off = 0; off < 3; ++off) frame(bridge_api::RT_PATH_TRACING);
  scene->asks_materials = true;
  // New buffers of the add-on, and what stands gets its textures with its next draw.
  for (waited = 0; waited < COMES_IN && !frame(bridge_api::RT_PATH_TRACING);) ++waited;
  bar("CONTROL: the row on again, its materials too", waited < COMES_IN);
  turns();

  const std::string helper_log = tw_test::ReadHelperLog();
  if (!tw_test::IsHelperLogOf(helper_log)) End("the log is not this run's own helper's");  // the set-up's end, no bar (main)
  uint32_t inside = 0;
  uint32_t not_made = 0;
  bool read = false;
  bool neeat = false;
  std::istringstream log(helper_log);
  for (std::string line; std::getline(log, line);) {
    const bool late = line.find("A program was made inside a request") != std::string::npos;
    inside += late ? 1u : 0u;
    not_made += line.find("a build of the paths' hits failed") != std::string::npos ? 1u : 0u;
    read = read || line.find("Hit materials: the paths' hits read them") != std::string::npos;
    neeat = neeat || line.find("NEE-AT picks the torches at the paths' hits") != std::string::npos;
    if (late || line.find("Hit materials") != std::string::npos || line.find("NEE-AT") != std::string::npos || line.find("the pipelines") != std::string::npos
        || line.find("Memory at ray tracing opened") != std::string::npos) {
      std::printf("  helper: %s\n", line.substr(0, 400).c_str());
    }
  }
  bar("CONTROL: the paths' hits read them", read);
  bar("CONTROL: NEE-AT picked the torches at the hits", neeat);
  // The recorder build's own, which no player's helper has: RT_HIT_READ, RT_HIT_DECODED and RT_MATERIAL_DRAWS_CHECK.
  bar(std::format("three programs were made inside a request, the tests' own ({})", inside), inside == 3);
  bar("every build of the paths' hits was made", not_made == 0);
  std::printf("ahead: %s\n", (failed == 0 ? "PASS" : "FAIL"));
  return failed == 0 ? 0 : 1;
}

// Video memory of the helper by Windows' own count, 0: not known.
uint64_t HelperVideoBytes() {
  PDH_HQUERY query = nullptr;
  if (PdhOpenQueryW(nullptr, 0, &query) != ERROR_SUCCESS) return 0;
  uint64_t sum = 0;
  PDH_HCOUNTER counter = nullptr;
  const std::wstring path = std::format(L"\\GPU Process Memory(pid_{}_*)\\Dedicated Usage", GetProcessId(bridge_api::bridge.process));
  DWORD bytes = 0;
  DWORD count = 0;
  if (PdhAddEnglishCounterW(query, path.c_str(), 0, &counter) == ERROR_SUCCESS && PdhCollectQueryData(query) == ERROR_SUCCESS
      && PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &count, nullptr) == static_cast<PDH_STATUS>(PDH_MORE_DATA)) {
    std::vector<uint8_t> memory(bytes);
    auto* const items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(memory.data());
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_LARGE, &bytes, &count, items) == ERROR_SUCCESS) {
      for (const auto& item : std::span(items, count)) sum += static_cast<uint64_t>(item.FmtValue.largeValue);
    }
  }
  PdhCloseQuery(query);
  return sum;
}

// Bars, written before the first run. The path-traced bounce light runs in every frame.
int BattlesCell(Scene* scene, bool full) {
  constexpr uint32_t BATTLES = 4;
  constexpr uint32_t FRAMES = 100;               // of one battle
  constexpr double MOST_GROWTH_MB = 4.;          // from the first battle's end to the last one's
  constexpr double LEAST_ROOM_MB = 200.;         // what the materials take at least: 264 MB for the placed things alone
  uint32_t failed = 0;
  const auto bar = [&failed](const std::string& what, bool good) {
    std::printf("%s %s\n", (good ? "PASS" : "FAIL"), what.c_str());
    failed += good ? 0u : 1u;
  };
  Mesh house = {.key = 100, .seed = 1};
  const std::vector<Draw> draws = {{.mesh = &house, .textures = 1, .constants = 3, .copies = {MakeCopy(300.f, 100.f, 10), MakeCopy(300.f, 160.f, 11)}}};
  const std::vector<helper::HitReadRay> rays = {Scene::RayOnto(draws[0].copies[0].rows, 0)};
  const auto video_mb = [] {
    Sleep(300);
    return static_cast<double>(HelperVideoBytes()) / (1 << 20);
  };
  // One frame of the game; whether the ray's hit had its material.
  const auto frame = [&](bool asks) {
    scene->asks_materials = asks;
    scene->Ask(rays, 0u);
    if (!scene->Trace(draws, 5)) End(std::format("frame {} was not traced: {}", scene->frame, bridge_api::bridge.status));
    const bool there = scene->Answers(rays.size())[0].entry_surface != 0;
    if (!bridge_api::TraceBounce(scene->context.Get(), {.frame = scene->frame, .width = WIDTH, .height = HEIGHT, .bounce_width = WIDTH / 2, .bounce_height = HEIGHT / 2, .scale = 2, .rays = 1, .range = 50.f,
                                                        .view_projection = Scene::VIEW_PROJECTION, .eye = Scene::Eye(), .path_flags = bridge_api::RT_PATH_TRACING})) {
      End("the bounce light was not traced");
    }
    ++scene->frame;
    Sleep(10);
    return there;
  };
  for (uint32_t before = 0; before < FRAMES; ++before) frame(false);
  const double without = video_mb();
  std::array<double, BATTLES> after = {};
  uint32_t refusals = 0;
  uint32_t with = 0;     // battles whose last frame read the materials
  uint32_t bare = 0;     // and those where it did not
  for (uint32_t battle = 0; battle < BATTLES; ++battle) {
    scene->CaptureTilesAgain();
    house.captured = false;
    bool refused = bridge_api::RefusesHitMaterials();  // the last battle's word goes with the new one's first trace
    bool there = false;
    uint32_t frames_with = 0;
    for (uint32_t index = 0; index < FRAMES; ++index) {
      scene->kept_frames = (index == 0) ? 1u : twattila::kept_casters::KEPT_FOREVER;
      there = frame(!bridge_api::RefusesHitMaterials());
      const bool now = bridge_api::RefusesHitMaterials();
      refusals += (now && !refused) ? 1u : 0u;
      refused = now;
      frames_with += there ? 1u : 0u;
    }
    std::printf("  battle %u: the ray's hit had its material in %u of %u frames, in the last one %s\n", battle + 1, frames_with, FRAMES, there ? "yes" : "no");
    (there ? with : bare) += 1;
    after[battle] = video_mb();
  }
  std::printf("  the helper's video memory: %.1f MB without materials, %.1f, %.1f, %.1f, %.1f after the battles\n", without, after[0], after[1], after[2], after[3]);
  const std::string helper_log = tw_test::ReadHelperLog();
  if (!tw_test::IsHelperLogOf(helper_log)) End("the log is not this run's own helper's");  // the set-up's end, no bar (main)
  std::istringstream log(helper_log);
  for (std::string line; std::getline(log, line);) {
    if (line.find("Hit materials") != std::string::npos || line.find("A program was made inside a request") != std::string::npos) std::printf("  helper: %s\n", line.substr(0, 400).c_str());
  }
  const bool read = helper_log.find("Hit materials: the paths' hits read them") != std::string::npos;
  bar("CONTROL: Windows counts the helper's video memory", without > 0.);
  bar(std::format("the fourth battle leaves the memory of the first ({:+.1f} MB)", after.back() - after.front()), std::abs(after.back() - after.front()) <= MOST_GROWTH_MB);
  if (full) {
    bar(std::format("refused once in each battle ({}), every hit without", refusals), refusals == BATTLES && bare == BATTLES);
    bar("no path ran a program that reads materials", !read);
    bar(std::format("the refused materials leave nothing behind ({:+.1f} MB)", after.front() - without), after.front() - without < LEAST_ROOM_MB);
  } else {
    bar(std::format("CONTROL: with room each battle reads them ({} refused)", refusals), refusals == 0 && with == BATTLES);
    bar("CONTROL: the log names the programs that read them", read);
    bar(std::format("CONTROL: the count sees their memory ({:+.1f} MB)", after.front() - without), after.front() - without >= LEAST_ROOM_MB);
  }
  std::printf("%s: %s\n", (full ? "battles_full" : "battles_room"), (failed == 0 ? "PASS" : "FAIL"));
  return failed == 0 ? 0 : 1;
}

#include "./takes.hpp"
#include "./layer_rays.hpp"

}  // namespace

int main(int argc, char** arguments) {
  if (argc > 2 && std::string_view(arguments[2]).starts_with("take_")) {
    const int code = TakeMain(std::span(arguments, argc));
    std::fflush(stdout);
    std::_Exit(code);
  }
  const std::string_view cell = (argc > 2 ? arguments[2] : "");
  const std::string_view fault = (argc > 3 ? arguments[3] : "");
  constexpr std::array<std::string_view, 43> CELLS = {"layers", "layers_refused", "layers_room", "layers_make", "layers_handles", "layers_order", "layers_still", "layers_plates", "layers_tree", "layers_lists", "decoded", "decoded_dxr11", "second", "clean_mask", "counted", "ground", "shroud", "rock", "curved", "fade", "added", "moving", "moving_whole", "draws", "kept", "grow", "debug", "refused", "refused_first", "refused_rays", "refused_reset", "refused_growth", "refused_room", "refused_room_growth", "refused_steps", "told", "told_failed", "row_off", "again", "again_late", "ahead", "battles_full", "battles_room"};
  constexpr std::array<std::string_view, 16> FAULTS = {"", "half", "ring", "gone", "late", "turned", "piece", "order", "constants", "values", "garbage", "cap", "end", "both", "cull", "old"};
  if (std::ranges::find(CELLS, cell) == CELLS.end() || std::ranges::find(FAULTS, fault) == FAULTS.end()) End("placed_materials.exe <cso folder> layers | layers_refused | layers_room | layers_make | layers_handles | layers_order | layers_still | layers_plates | layers_tree | layers_lists | decoded | decoded_dxr11 | second | clean_mask | counted | ground | shroud | rock | curved | fade | added | moving | moving_whole | draws | kept | grow | debug | refused | refused_first | refused_rays | refused_reset | refused_growth | refused_room | refused_room_growth | refused_steps | told | told_failed | row_off | again | again_late | ahead | battles_full | battles_room [half | ring | gone | late]");
  const bool grows = cell == "grow" || cell == "refused_growth" || cell == "refused_room_growth";
  const bool steps = cell == "refused_steps";
  const bool lets_go = cell == "told" || cell == "told_failed" || cell == "row_off";
  const bool debugs = cell == "debug" || cell == "refused_first" || cell == "refused_growth" || cell == "row_off" || cell.starts_with("layers");
  const bool refuses = cell.starts_with("refused");
  const bool restarts = cell == "refused_rays" || cell == "refused_reset";
  constexpr uint32_t REFUSED_AFTER = 40;  // frames of the loop
  const bool never_made = cell == "refused_room";
  const uint32_t refused_from = REFUSED_FROM - ((cell == "refused_first" || never_made) ? REFUSED_AFTER : 0u);
  if (debugs) {
    SetEnvironmentVariableW(L"RENODX_TW_D3D12_DEBUG", L"1");
  }
  if (cell == "refused" || cell == "refused_first") {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_MATERIAL_POOLS", std::to_wstring(refused_from + (fault == "late" ? 1u : 0u)).c_str());
  } else if (cell == "told") {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_MATERIAL_POOLS", std::to_wstring(REFUSED_FROM).c_str());
  } else if (cell.starts_with("again")) {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_MATERIAL_POOLS", std::format(L"{},0,{}", (cell == "again_late") ? NEXT_BATTLE - 1 : REFUSED_FROM, NEXT_BATTLE).c_str());
  } else if (cell == "refused_rays" || cell == "told_failed") {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_MATERIAL_POOLS", (std::to_wstring(REFUSED_FROM) + L",1").c_str());
  } else if (cell == "refused_reset") {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_REMOVAL", std::to_wstring(REMOVED_AT).c_str());
  } else if (cell == "refused_growth") {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_MATERIAL_POOLS", L"0,2");
  } else if (never_made || cell == "battles_full" || cell == "refused_room_growth") {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_VIDEO_ROOM_MB", (cell == "refused_room_growth") ? L"520,20" : L"900");
  } else if (steps) {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_VIDEO_CARD_MB", L"+1000,30");
  }
  if (!tw_test::PutHelperLogAway()) End("the helper of the play before still holds its log");
  if (cell == "moving_whole") {
    SetEnvironmentVariableW(L"RENODX_TW_NO_CLUSTERS", L"1");
  }
  if (cell == "decoded_dxr11") {
    SetEnvironmentVariableW(L"RENODX_TW_NO_DXR12", L"1");
  }
  static Scene scene;
  if (cell == "ground") {
    scene.sea_tile = Ground::SEA_TILE;
    scene.steep_tile = Ground::STEEP_TILE;
    scene.shows_leaf = true;
  }
  scene.layers = cell.starts_with("layers");
  scene.traces_light = cell == "ahead" || cell.starts_with("battles") || cell == "layers_plates" || cell == "layers_tree" || cell == "layers_lists";
  scene.late_bounce = cell == "layers_lists";
  if (cell == "layers_room" || cell == "layers_make" || cell == "layers_handles" || (cell == "layers" && !fault.empty() && fault != "turned")) {
    const std::string_view of = (fault.empty() ? cell.substr(std::string_view("layers_").size()) : fault);
    SetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", (L"layer_" + std::wstring(of.begin(), of.end())).c_str());
  }
  scene.Open(arguments[1]);

  // The scene without a placed mesh first: its tiles and its soldier have no surface either.
  scene.WaitForTraces();
  if (scene.layers) {
    const int code = scene.traces_light ? LayerRaysCell(&scene, arguments[1], cell, fault) : LayersCell(&scene, cell, fault);
    std::fflush(stdout);
    std::_Exit(code);
  }
  if (cell == "added" || cell == "ahead" || cell.starts_with("battles")) {
    const int code = (cell == "added" ? AddedCell(&scene) : cell == "ahead" ? AheadCell(&scene) : BattlesCell(&scene, cell == "battles_full"));
    bridge_api::Shutdown();
    std::fflush(stdout);
    std::_Exit(code);
  }
  if (cell.starts_with("decoded") || cell == "second" || cell == "clean_mask" || cell == "counted" || cell == "ground" || cell == "shroud" || cell == "rock" || cell == "curved" || cell == "fade" || cell.starts_with("moving")) {
    const auto run = (cell.starts_with("decoded") ? &DecodedCell : cell == "counted" ? &CountedCell : cell == "ground" ? &GroundCell : cell == "shroud" ? &ShroudCell : cell == "rock" ? &RockCell : cell == "curved" ? &CurvedCell : cell == "fade" ? &FadeCell : &MovingCell);
    const int code = (cell == "second" || cell == "clean_mask") ? SecondCell(&scene, arguments[1], cell == "clean_mask") : run(&scene, arguments[1]);
    bridge_api::Shutdown();
    std::fflush(stdout);
    std::_Exit(code);
  }
  if (lets_go || cell.starts_with("again")) {
    const int code = lets_go ? LetGoCell(&scene, cell) : AgainCell(&scene, arguments[1], cell);
    bridge_api::Shutdown();
    std::fflush(stdout);
    std::_Exit(code);
  }
  if (refuses && !grows && !steps) {
    scene.frame = REFUSED_FROM - REFUSED_AFTER;
  }

  Mesh house = {.key = 100, .seed = 1};
  Mesh barn = {.key = 101, .blend = true, .seed = 2};
  Mesh common = {.key = 102, .seed = 3};
  constexpr uint64_t FIRST_STEP = 3000;
  std::deque<Mesh> step_meshes;
  const auto copies = [](float x, uint32_t seed) { return std::vector{MakeCopy(x, 100.f, seed), MakeCopy(x, 160.f, seed + 1)}; };
  const std::vector<Draw> houses = {{.mesh = &house, .textures = 1, .constants = 3, .copies = copies(300.f, 10)},
                                    {.mesh = &house, .textures = 2, .constants = 17, .copies = copies(400.f, 20)},
                                    {.mesh = &barn, .textures = 3, .constants = 29, .copies = copies(500.f, 30)}};
  std::vector<Draw> others(cell == "kept" ? 3000 : 0);
  for (uint32_t index = 0; index < others.size(); ++index) {
    others[index] = {.mesh = &common, .textures = 100 + index, .copies = {MakeCopy(-300.f - (4.f * static_cast<float>(index % 100)), 200.f + (4.f * static_cast<float>(index / 100)), 1000 + index)}};
  }
  Standing standing;
  Bars bars;
  bool without = false;  // the materials are gone: a hit has no surface
  uint32_t without_from = UINT32_MAX;  // the first such frame of the loop
  const uint32_t first_device = bridge_api::RayTracingDevice();
  uint32_t planted_half = helper::HIT_READ_HALF_EVEN;
  const uint32_t frames = (cell == "kept") ? 2000 : (cell == "debug" ? 300 : steps ? 240 : 120);
  // As rt_core.hpp KeepMasks' walk: what stands holds its textures, drawn or not. The fault: nobody does.
  const auto keep_textures = [&] {
    if (fault == "gone") return;
    for (const Mesh* mesh : {&house, &barn}) {
      for (const uint32_t held : mesh->held.materials) {
        if (!scene.surfaces.KeepAll(held)) End("a held texture is gone");
      }
    }
    for (const Mesh& mesh : step_meshes) {
      if (!std::ranges::all_of(mesh.held.materials, [&](uint32_t held) { return scene.surfaces.KeepAll(held); })) End("a held texture is gone");
    }
  };
  for (uint32_t index = 0; index < frames; ++index, ++scene.frame) {
    // A frame of the game without a trace: the halves do not turn.
    const bool skipped = index == frames / 2;
    if (skipped) ++scene.frame;
    if (index % 64 == 0) keep_textures();
    std::vector<Draw> draws;
    uint32_t tiles = (index >= frames / 4 && index < frames * 3 / 4) ? TILES : 5;
    if (cell == "kept" || grows) {
      if (index == 0) draws = houses;
      for (uint32_t other = 0; other < others.size(); ++other) others[other].constants = (index * 7) + other;
      draws.insert(draws.end(), others.begin(), others.end());
      if (grows && index >= 40) {
        static const std::vector<Copy> CROWD = [] {
          std::vector<Copy> crowd(420000);
          for (uint32_t copy = 0; copy < crowd.size(); ++copy) crowd[copy] = MakeCopy(-300.f - (3.f * static_cast<float>(copy % 700)), 200.f + (3.f * static_cast<float>(copy / 700)), 5000 + copy);
          return crowd;
        }();
        draws = {{.mesh = &common, .textures = 9, .constants = index, .copies = CROWD}};
      }
    } else if (steps) {
      if (index == 0) {
        draws = houses;
      } else if (!without) {
        step_meshes.push_back({.key = FIRST_STEP + index, .seed = 10 + index, .corners = 144000});
        draws.push_back({.mesh = &step_meshes.back(), .textures = 1, .constants = index,
                         .copies = {MakeCopy(-300.f - (16.f * static_cast<float>(index % 50)), 200.f + (16.f * static_cast<float>(index / 50)), 1000 + index)}});
      }
    } else {
      // Both of the house's, one, the other, none, and again with other textures and constants.
      for (uint32_t draw = 0; draw < houses.size(); ++draw) {
        const bool drawn = index == 0 || restarts || (draw == 2 ? index % 5 == 1 : ((index % 4) != 3 && (index % 4 == 0 || index % 4 == draw + 1)));
        if (!drawn) continue;
        draws.push_back(houses[draw]);
        draws.back().textures += index * 3;
        draws.back().constants += index * 5;
      }
    }
    // Each frame's rays go before its trace: where the copies will stand is known.
    const bool near_change = cell != "kept" || index < 8 || std::ranges::any_of(std::array{frames / 4, frames / 2, frames * 3 / 4, frames - 1}, [&](uint32_t change) { return index + 2 >= change && index < change + 6; });
    const bool asks = near_change || index % 16 == 0;
    std::vector<helper::HitReadRay> rays;
    std::vector<std::pair<uint64_t, std::pair<float, float>>> asked;
    if (asks) {
      const auto ask = [&](const std::pair<uint64_t, std::pair<float, float>>& key, const Rows& rows, uint32_t triangle, uint32_t ring) {
        if (rays.size() + 4 >= helper::HIT_READ_RAYS || std::ranges::find(asked, key) != asked.end()) return;
        rays.push_back(Scene::RayOnto(rows, triangle));
        rays.back().ring = ring;
        asked.push_back(key);
      };
      for (const auto& [key, want] : standing.Copies()) {
        if (want.mesh->key >= FIRST_STEP && want.mesh->key + 40 < FIRST_STEP + index) continue;  // the last 40 of them: HIT_READ_RAYS
        if (want.mesh != &common) ask(key, want.copy.rows, want.triangle, fault == "ring" ? want.ring : 0u);
      }
      // From below too: a two-sided triangle that is in the scene once (grass) gives its one side's corners and material there.
      for (size_t ray = 0, from_above = rays.size(); ray < from_above; ++ray) {
        rays.push_back(rays[ray]);
        rays.back().origin[1] -= 2.f;
        rays.back().direction[1] = 1.f;
        asked.push_back(asked[ray]);
      }
      uint32_t place = static_cast<uint32_t>(standing.Copies().size());
      for (const Draw& draw : draws) {
        const size_t step = std::max<size_t>(draw.copies.size() / 16, 1);
        for (size_t copy = 0; copy < draw.copies.size(); copy += step) {
          const Copy& at = draw.copies[copy];
          const std::pair key = {draw.mesh->key, std::pair{at.rows[0][3], at.rows[2][3]}};
          if (draw.mesh == &common && draw.copies.size() == 1 && place++ % 150 != 0) continue;
          if (index == 0) {
            ask(key, at.rows, static_cast<uint32_t>(asked.size() * 3 % 8), 0u);
          } else if (!standing.Copies().contains(key) || draw.mesh == &common) {
            ask(key, at.rows, (steps ? static_cast<uint32_t>(standing.Copies().size() * 3 % 8) : 0u), 0u);  // Standing::Take's triangle
          }
        }
      }
    }
    const size_t placed_rays = rays.size();
    if (asks) {
      for (const uint32_t tile : {0u, 4u, tiles - 1}) rays.push_back({.origin = {1000.5f + (3.f * static_cast<float>(tile)), 1.f, 1.5f}, .reach = 2.f, .direction = {0.f, -1.f, 0.f}});
      rays.push_back({.origin = {900.5f, 1.f, 1.5f}, .reach = 2.f, .direction = {0.f, -1.f, 0.f}});
      scene.Ask(rays, fault == "half" ? planted_half : 0u);
    }
    bool traced = scene.Trace(draws, tiles);
    // The helper's new scene is captured again (rt_core.hpp at a new Shared::rt_device), with the same rays.
    for (const ULONGLONG until = GetTickCount64() + 90000; restarts && index != 0 && (cell == "refused_reset" || scene.frame >= REFUSED_FROM) && !(traced && scene.Answered()) && GetTickCount64() < until;) {
      Sleep(20);
      ++scene.frame;
      if (scene.frame % 64 == 0) keep_textures();  // the helper's new device takes seconds: frames of the game too
      scene.CaptureTilesAgain();
      house.captured = false;
      barn.captured = false;
      scene.Ask(rays, 0u);
      traced = scene.Trace(draws, tiles);
    }
    if (!traced) End(std::format("frame {} was not traced: {}", index, bridge_api::bridge.status));
    const std::span<const helper::HitReadAnswer> answers = asks ? scene.Answers(rays.size()) : std::span<const helper::HitReadAnswer>();
    // The copies by their places, each as its last draw left it; the crowd's and the common ones only where a ray asks.
    std::map<std::pair<uint64_t, std::pair<float, float>>, Expected> now;
    std::vector<Draw> lasting;
    std::vector<Expected> lasting_drawn;
    for (size_t draw = 0; draw < draws.size(); ++draw) {
      if (draws[draw].mesh != &common) {
        lasting.push_back(draws[draw]);
        lasting_drawn.push_back(scene.Drawn()[draw]);
        continue;
      }
      if (!asks) continue;
      for (const Copy& copy : draws[draw].copies) {
        const std::pair key = {draws[draw].mesh->key, std::pair{copy.rows[0][3], copy.rows[2][3]}};
        if (std::ranges::find(asked, key) == asked.end()) continue;
        Expected want = scene.Drawn()[draw];
        want.copy = copy;
        want.name = std::format("draw {}'s copy", draw);
        now.insert_or_assign(key, std::move(want));
      }
    }
    standing.Take(lasting, lasting_drawn, asks ? scene.RingFirst() : 0u);
    if (cell != "kept" || index < TEXELS_BY) Sleep(cell == "debug" ? 5 : 20);
    if (!asks) continue;

    ++bars.frames;
    if (refuses && !without) {
      without = ((grows || steps)          ? (index >= REFUSED_AFTER && answers[0].entry_surface == 0)
                 : cell == "refused_reset" ? (bridge_api::RayTracingDevice() != first_device)
                                           : (scene.frame >= refused_from));
      without_from = (without ? index : UINT32_MAX);
    }
    uint32_t wrong = 0;
    for (size_t ray = 0; ray < placed_rays; ++ray) {
      const auto here = now.find(asked[ray]);
      Expected want = (here != now.end()) ? here->second : standing.Copies().at(asked[ray]);
      const helper::HitReadAnswer& got = answers[ray];
      if (index == 0) {
        want.triangle = static_cast<uint32_t>(ray * 3 % 8);
      }
      std::string differs;
      if (without) {
        differs = (got.hit[0] == 1 && got.entry_surface == 0) ? "" : std::format("met {}, surface 0x{:08X} without materials", got.hit[0], got.entry_surface);
      } else {
        differs = scene.Differs(want, got, index >= TEXELS_BY, !draws.empty());
      }
      ++bars.hits;
      if (differs.empty()) {
        if (!without && index >= TEXELS_BY && !want.mesh->blend) {
          ++bars.colour_maps[want.colour_map == EMPTY_SLOT ? 2 : want.colour_map == NO_PAGE ? 3 : want.colour_map % 2];
        }
        continue;
      }
      ++wrong;
      if (bars.said++ < 12) std::printf("  frame %u: %s: %s\n", index, want.name.c_str(), differs.c_str());
    }
    for (size_t ray = placed_rays; ray < rays.size(); ++ray) {
      const bool strange = answers[ray].hit[0] != 1 || answers[ray].entry_surface != 0;
      bars.strange += strange ? 1u : 0u;
      if (strange && bars.said++ < 12) std::printf("  frame %u: the tile's or soldier's ray %zu: met %u, surface 0x%08X\n", index, ray - placed_rays, answers[ray].hit[0], answers[ray].entry_surface);
    }
    // The fault is right until the skipped frame: the first frame says which numbers have which half.
    if (fault == "half" && index == 0 && wrong != 0) {
      planted_half = helper::HIT_READ_HALF_ODD;
      wrong = 0;
      bars.said = 0;
    }
    bars.wrong += wrong;
    bars.most_wrong = std::max(bars.most_wrong, wrong);
    // Wrong before that frame: something else is, and the fault proves nothing.
    if (fault == "half" && index + 1 == frames / 2 && bars.wrong != 0) End(std::format("the half by the frame's number: {} hits wrong before the frame without a trace", bars.wrong));
    if (index == 0) {
      std::printf("  the first frame: %u of %zu placed hits wrong\n", wrong, placed_rays);
      scene.Report();
    }
  }

  const bool told_out = bridge_api::RefusesHitMaterials();
  // The scene let go of (a new battle): rt_place does not run, its last entries still stand in both halves.
  scene.kept_frames = 1;
  uint32_t left = 0;
  constexpr uint32_t EMPTY_FRAMES = 8;
  for (uint32_t index = 0; index < EMPTY_FRAMES; ++index, ++scene.frame) {
    std::vector<helper::HitReadRay> rays;
    for (uint32_t tile = 0; tile < TILES; ++tile) rays.push_back({.origin = {1000.5f + (3.f * static_cast<float>(tile)), 1.f, 1.5f}, .reach = 2.f, .direction = {0.f, -1.f, 0.f}});
    const bool last = index + 1 == EMPTY_FRAMES;
    if (last) {
      scene.Ask(rays, 0u);
    }
    if (!scene.Trace({}, TILES)) End("the empty scene was not traced");
    if (!last) continue;
    for (const helper::HitReadAnswer& answer : scene.Answers(rays.size())) {
      left += (answer.hit[0] != 1 || answer.entry_surface != 0 || (!refuses && answer.entries_first != UINT32_MAX)) ? 1u : 0u;
    }
  }

  uint32_t failed = 0;
  const auto bar = [&failed](const char* what, bool good) {
    std::printf("%s %s\n", (good ? "PASS" : "FAIL"), what);
    failed += good ? 0u : 1u;
  };
  // The helper's rays read the materials while the request has this number: also in a frame that placed nothing, never with the row off.
  if (cell == "draws") {
    bar("a frame that placed nothing says that the row is on", scene.surfaces.Request().values_generation != 0);
    scene.surfaces.row = 0.f;
    bool fresh = false;
    bar("with the row off the request says nothing", !scene.surfaces.Begin(scene.device.Get(), true, false, false, &fresh) && scene.surfaces.Request().values_generation == 0);
  }
  scene.Report();
  std::printf("%s: %u frames asked, %u placed hits, %u wrong (%u at most in one frame), %u of the tiles' and the soldier's\n", arguments[2], bars.frames, bars.hits, bars.wrong, bars.most_wrong, bars.strange);
  bar("every placed hit reads its own draw's material, words, rows and corners", bars.wrong == 0 && bars.hits >= frames / 4);
  std::printf("  colour maps read: %u linear, %u sRGB, %u empty slots, %u without a page\n", bars.colour_maps[0], bars.colour_maps[1], bars.colour_maps[2], bars.colour_maps[3]);
  if (cell == "draws") bar("each kind of colour map was read", std::ranges::all_of(bars.colour_maps, [](uint32_t read) { return read >= 8; }));
  bar("a tile and a soldier have no surface", bars.strange == 0);
  bar("no placed mesh, no entry: every tile without a surface", left == 0);
  // The helper's own lines.
  const std::string helper_log = tw_test::ReadHelperLog();
  // The set-up's end (3), no bar: a planted fault must end in 1 by a bar of its own.
  if (!tw_test::IsHelperLogOf(helper_log)) End("the log is not this run's own helper's");
  std::istringstream log(helper_log);
  uint32_t layer_errors = 0;
  uint32_t made = 0;
  uint32_t refused = 0;
  uint32_t restarted = 0;
  uint32_t restarted_without = 0;
  uint32_t reset = 0;
  bool off = false;
  bool grown = false;
  bool layer = false;
  uint32_t said = 0;
  std::vector<std::array<uint32_t, 3>> asked_for;  // MB more, at which trace, how many are free
  for (std::string line; std::getline(log, line);) {
    if (const size_t at = line.find("Test: the hits' materials asked for "); at != std::string::npos) {
      auto& [more, trace, free] = asked_for.emplace_back();
      if (std::sscanf(line.c_str() + at, "Test: the hits' materials asked for %u MB more at trace %u: %u MB are free.", &more, &trace, &free) != 3) End("a line about video memory reads otherwise");
      if (steps) std::printf("  asked for %u MB more at trace %u, %u are free\n", more, trace, free);
      continue;
    }
    made += line.find("Hit materials: made") != std::string::npos ? 1u : 0u;
    refused += (line.find("Hit materials: ") != std::string::npos && line.find("the rays go on without") != std::string::npos) ? 1u : 0u;
    restarted += line.find("Started again after a failed request") != std::string::npos ? 1u : 0u;
    restarted_without += line.find("without the hits' materials") != std::string::npos ? 1u : 0u;
    reset += line.find("and Hit Materials paused until") != std::string::npos ? 1u : 0u;
    off = off || line.find("Off until the game restarts") != std::string::npos;
    grown = grown || line.find("placed instances now") != std::string::npos;
    layer = layer || line.find("(D3D12 debug layer on") != std::string::npos;
    const bool error = line.find("D3D12: ERROR") != std::string::npos || line.find("D3D12: CORRUPTION") != std::string::npos;
    layer_errors += error ? 1u : 0u;
    if ((error || line.find("Hit materials") != std::string::npos || line.find("debug layer") != std::string::npos || line.find("Blends of textures") != std::string::npos || line.find("room") != std::string::npos)
        && said++ < 24) {
      std::printf("  helper: %s\n", line.substr(0, 400).c_str());
    }
  }
  if (refuses) {
    const bool rays = cell == "refused_rays";
    const bool removed = cell == "refused_reset";
    std::printf("  without materials from frame %u of the loop; made %u times, let go %u, new scenes %u (%u without materials)\n", without_from, made, refused, restarted, restarted_without);
    bar(never_made ? "the materials were never made" : "the materials were made once, and are gone from that frame on",
        made == (never_made ? 0u : 1u) && without_from >= ((cell == "refused_first" || never_made) ? 0u : removed ? 1u : REFUSED_AFTER) && without_from < frames - 20);
    bar(removed ? "one new device, the materials paused" : rays ? "one new scene, without materials" : "the same scene, the materials let go of once",
        removed ? (reset == 1 && restarted == 0 && refused == 0)
        : rays  ? (reset == 0 && restarted == 1 && restarted_without == 1 && refused == 0)
                : (reset == 0 && restarted == 0 && refused == 1));
    bar("ray tracing never off", !off);
  } else {
    bar("the helper made its materials and kept them", made != 0 && refused == 0);
  }
  bar(refuses ? "the add-on is told that they are out" : "the add-on is told nothing", told_out == refuses);
  bar(restarts ? "a new battle does not ask for them again" : "a new battle takes materials", bridge_api::RefusesHitMaterials() == restarts);
  if (grows) bar("the placed room grew", grown);
  if (steps) {
    // rt_d3d12.hpp MaterialsGrow. The rays' own pools start some of the heaps, unasked: the no can come two of them late.
    const auto given = [](const std::array<uint32_t, 3>& ask) { return ask[2] >= ask[0] + 512; };
    // The last one is the no.
    bar("more was given with less than 896 MB beside it",
        std::any_of(asked_for.begin(), asked_for.end() - (asked_for.empty() ? 0 : 1), [](const auto& ask) { return ask[2] < ask[0] + 896; }));
    bar("the last one asked for was the only no, just below 512", !asked_for.empty() && std::ranges::count_if(asked_for, given) + 1 == std::ssize(asked_for)
                                                                      && !given(asked_for.back()) && asked_for.back()[2] >= 256);
  }
  if (debugs) {
    bar("D3D12's debug layer ran", layer);
    bar("not one error of it", layer_errors == 0);
  }
  std::printf("%s%s%s: %s\n", arguments[2], fault.empty() ? "" : " ", std::string(fault).c_str(), (failed == 0 ? "PASS" : "FAIL"));
  bridge_api::Shutdown();
  std::fflush(stdout);
  std::_Exit(failed == 0 ? 0 : 1);
}
