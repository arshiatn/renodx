// Attila's materials at ray hits (R-2386: src/games/twattila/rt_material*.hpp, rt_capture_values.hlsli), D3D11 (D3D12 too for
// V4) against the game's own shaders' bytes.
// R. The names to roles: for each of the 637 G-buffer writers and terrain accumulators (vanilla's and TDD's), ReadMap's slot
//   of each role and place of each constant against the shader census's (census_places.py: fxc's listing, read by other code):
//   R1 0 different, and no writer the census has and the list lacks; R2 each texture and used constant of a writer has a role or a reason in the lists below; no two bound
//   names of one role in a shader; R3 CONTROL: every slot one off fails.
//   R4 the leaves and grass that the game blends (blended_foliage.hpp): each of the 40 has its G-buffer shader's family and form, still that form
//   out of its own bytes (ReadMap keeps it), the same textures at the same slots, a sampler for each that one samples, and every constant that one
//   reads: one material near the camera and far. CONTROL: the materials' two tables themselves have none of them.
// V. The values versions (rt_capture_*_values) against the game's vertex shaders, streamed out on the same data: 64 instances
//   of 192 random vertices (three different ones a triangle), UVs to 32 either way, instance rows skewed and mirrored:
//   V0 the values version's slot 0 is its capture's stream output bit for bit (the rows versions' too);
//   V1 every word LAYOUT_INPUTS lists: a UV or another passed-on number, a colour code and an instance's vector bit for bit; a
//      direction within 0.01 degrees, and unit where it is kept as a direction alone (within 1e-4); a vector's length within
//      1e-4 of itself; a texture-blend tile's UV, worked out of the kept UV and the draw's constants, within 1e-6 of itself;
//      an input the game does not hand out fails but for NOT_HANDED_OUT's. In every bar a value that is not finite fails;
//   V1n the vectors interpolated and normalized as the pixel shaders do, at 1,000 random points of each triangle, 0.01 degrees:
//      the exact kinds (Exact() below) at most one point in a million past it, which is the game's own last float bit; the
//      packed kinds' are information, V1m is their bar: random corners cancel out where no mesh of the game's does;
//   V1m the same on the game's own meshes (real_corners.py: 4,096 triangles of each vertex kind, evenly picked), at 100 points a
//      triangle: the exact kinds no point past 0.01 degrees (the texture blends and the rocks on the rigid objects' corners),
//      the packed ones 99.9 % within it, the worst told; a triangle moves with its first corner's bones;
//   V1p a placed copy: instance A's words turned to instance B by the rows (the input's Turn: rt_place's rows B x inverse(rows
//      A), or B's own rows) against the game's vectors of B, within 0.01 degrees: rows that turn, scale and mirror, then ones
//      that scale each axis on its own, by no more than the game's do (MOST_UNEVEN), then by 0.5 to 2 (a copy's turn from
//      another's is then skewed); grass at distances up to 100 m;
//   V1f the far trees' rows (rt_core.hpp SceneShader::card_rows_shader): the instance's own numbers by place, size, facing and share, the leaf's
//       values in LEAF's order; a tree the game has faded out has no place, nor one nearer than its cut (a missing constant buffer cuts none).
//   V1u the trees stand upright with their values (rt_core.hpp SceneShader::upright_rows_shader): a corner of the rest form's
//      values version, moved from instance A to B by the upright rows' values version, lies within 1 mm of the game's own at B
//      where the vertex follows the upright rows alone (no sway); the same along the ground;
//   V1c every capture and cut-out capture of addon.cpp's SCENE_SHADERS but the terrain's has its values version and a case here,
//      TDD's twins too; so has every rest form of a tree, with the rows it stands by;
//   V1r the rocks' depth capture (0xE03E161C's) holds what their material's vertex shader (0x758C250B) hands out;
//   V2 Batched Unit Capture's compute (rt_batch_unit_*_values) makes the unit captures' words and the rows versions the
//      instances', bit for bit, over three draws of two meshes;
//   V3 every input a writer's code reads (its input signature's read mask) is in its layout's table;
//   V5 a flat soldier's card for a camera and a sun anywhere: the corners are as wide as the picture the sun sees, A's and C's UVs are its two in the
//      atlas (half a step of a 16-bit float), B's fourth number is a picture's size, D's how he stands to the sun (one of its 1024 steps a picture) and
//      how deep he is (0.002, where the camera's picture and the sun's tell), all by the game's own rules in doubles. PLANTED: the camera's width, the
//      camera's picture, the depth's sign turned round;
//   V4 the words survive the stream output into a buffer shared by an old-kind handle, and D3D12 (among them NaNs, quiet and
//      signalling); a second case: a copy into a 16384 x 4096 R32G32B32A32_UINT texture shared by an NT handle;
//   CONTROLS (each must fail): an instance's words one instance off; two words swapped; the lengths left out (units, trees,
//   cloth, sails, campaign plants); one input dropped from the table; the copy through a colour's clamp to 8 bits; a tile's UV
//   by the next tile's constants; the grass turned by its rows alone; the cases without the cut-outs; the camera looking down
//   on the leaning cards and plants; V1m's directions cut to 12 bits a number, its codes to 7 bits; an upright rest form placed
//   by the ground's rows (V1u: the values version leans again); the rows beside the words one instance off, and left out; a
//   kept vector that is no number.
// Which form a kind's vectors have, and its bar (the review's rulings, 12-22; NVIDIA keeps a game's vector as three floats of the
// mesh and turns it by the instance at the hit, dxvk-remix surface_interaction.slangh:269-279, RTXPT the same with three 8-bit
// codes, DonutGeometryHelpers.hlsli:203-217):
//   rigid objects, rocks, texture blends: the mesh's own codes, the instance's rows at the hit: exact, NVIDIA's form;
//   trees: the mesh's own 16-bit floats, all eight words, turned by the rows along the ground: the game turns a tree's normal by
//     them alone, whichever rows its shape stands by: exact;
//   campaign trees: the mesh's own codes, summed by the rows' components as the game does: exact;
//   grass, cloth, campaign plants: one vector and three free words: the game's own floats: exact;
//   soldiers: packed. Bones blend a corner's vectors, so no instance's rows can turn the mesh's own; three vectors as floats are 9
//     words, and every packed form of NVIDIA's leaves out their lengths, which the game weighs its corners by: V1m's bar;
//   sails: packed. Their UV, scroll and three colours leave two words, a pair and a length: V1m's bar as the soldiers' same words,
//     not measured on a sail's own mesh;
//   ropes: packed. Three vectors of a ribbon that the shader itself turns to the camera, in three words: V1m's bar, as the sails.
// Card families turned to the sun instead of the camera (far trees, sprite soldiers) are held with the camera far away in the
// sun's direction; the far trees' card values (computed twice over, from the camera and from the sun) within 1e-3.
// tests.exe <tree root> <packs: the folder holding twattila\cso and twattila_tdd\cso> <census_places.py's file> <the dump's cso folder>
//           <real_corners.py's file> [parts: RV; R, V1c and V3 with it, only reads code: no graphics card]
#include <windows.h>

#include <d3d11_4.h>
#include <d3d11shader.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <regex>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "../part_names.hpp"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

#include "../../src/games/twattila/rt_material.hpp"

using Microsoft::WRL::ComPtr;
namespace material = twattila::rt_material;
namespace dxbc = twattila::dxbc;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static std::filesystem::path tree_root;
static std::filesystem::path packs_root;
static std::filesystem::path dump_root;
static int failures = 0;

static void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  if (!passed) ++failures;
}

// Of values that must be small the largest; one that is not finite counts as the worst there is.
static void Worst(double* worst, double value) {
  if (!(value <= *worst)) *worst = (std::isfinite(value) ? value : 1e30);
}

static std::vector<uint8_t> Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// A game shader's bytes: the census's cuts (vanilla's, TDD's: the shaders the older dump lacks), else the dump's.
static std::vector<uint8_t> GameShader(uint32_t hash, const char* target) {
  for (const auto& folder : {packs_root / "twattila" / "cso", packs_root / "twattila_tdd" / "cso", dump_root}) {
    for (const char* model : {"4_0", "4_1", "5_0"}) {
      auto code = Load(folder / std::format("0x{:08X}.{}_{}.cso", hash, target, model));
      if (!code.empty()) return code;
    }
  }
  return {};
}

// ---------------------------------------------------------------- R

struct CensusConstant {
  std::string buffer;
  std::string name;
  uint32_t offset = 0;
};
struct CensusShader {
  std::map<std::string, uint32_t> textures;
  std::map<std::string, uint32_t> buffers;
  std::vector<CensusConstant> constants;
};

// Textures of writers that are no material of a hit, each with its reason.
constexpr auto OTHER_TEXTURES = std::to_array<std::pair<std::string_view, std::string_view>>({
    {"s_shroud", "the campaign's fog of war: from the ground's join (MATERIAL_SHROUD)"},
    {"s_depth_map", "the frame's depth"},
    {"s_gbuffer_normal", "a projected decal reads the surface under it"},
    {"t_gbuffer_normal_ms", "a projected decal reads the surface under it"},
    {"gbuffer_channel_4_sampler", "the frame's depth"},
    {"gbuffer_channel_4_texture_ms", "the frame's depth"},
    {"s_diffuse_map_clamp", "a projected decal's, no mesh"},
    {"s_diffuse_map_wrap", "a projected decal's, no mesh"},
    {"s_normal_wrap", "a projected decal's, no mesh"},
    {"g_emitter_instances", "particle simulation"},
    {"g_particle_instances", "particle simulation"},
    {"g_tex_sea_surface_anim", "particle simulation"},
    {"g_tex_vector_field", "particle simulation"},
    {"s_editor_vis", "the editor's"},
    {"s_texel_density_map", "the editor's"},
    {"t_diffuse_map", "the editor's texel density"},
    {"t_diffuse_map_tree", "the editor's texel density"},
    {"s_sky", "the sky's cube"},
    {"s_environment", "water"},
    {"s_land_colors_sampler", "water"},
    {"s_terrain_refraction", "water"},
    {"s_lf_colour", "water"},
    {"s_overlay", "water"},
    {"colour_overlay_texture_sampler", "water"},
    {"ui_colour_overlay_texture_sampler", "water"},
    {"detail_normal_sampler", "water"},
    {"g_foam_anim_texture", "water"},
    {"g_static_foam_texture", "water"},
    {"refraction_texture_sampler", "water"},
    {"sea_surface_sampler", "water"},
    {"swell_surface_sampler", "water"},
    {"sHardShadowBuffer", "water: the sun's shadow"},
    {"g_tHardShadowBuffer_SM41", "water: the sun's shadow"},
    {"g_tShadowBuffer_SM50", "water: the sun's shadow"},
});

// Constants that no material of a hit reads, each with its reason (a name, or a whole buffer: "buffer."); with a family: in that
// one alone. The way the picture's camera looks is named for each family that reads it: a hit has no such direction.
struct OtherConstant {
  std::string_view name;
  std::string_view reason;
  std::optional<material::Family> family;
};
constexpr auto OTHER_CONSTANTS = std::to_array<OtherConstant>({
    {"camera_VS_PS.camera_position", "the view vector and the distance: the ray's own at a hit"},
    {"camera_VS_PS.view_projection", "the pixel's depth, its fourth target"},
    {"camera_VS_PS.g_screen_size", "the dissolve's pattern on the screen"},
    {"camera_VS_PS.g_num_of_samples", "how many of the pixel's samples the alpha covers"},
    {"camera_VS_PS.view", "a sprite soldier's normal: the card's own facing at a hit (IMPOSTER_INPUTS)", material::Family::IMPOSTER},
    {"camera_VS_PS.inv_view", "the place behind a blade, by the frame's depth, for its fade", material::Family::RIGIDGRASS},
    {"camera_VS_PS.inv_view", "a join's place, by the frame's depth: the hit's own", material::Family::RIGIDTERRAIN},
    {"camera_VS_PS.inv_view_projection", "a layer's place, by the frame's depth: the hit's own", material::Family::RIGIDTERRAIN},
    {"camera_VS_PS.g_vpos_texel_offset", "the pixel's place on the screen", material::Family::RIGIDTERRAIN},
    {"camera_VS_PS.g_viewport_dimensions", "the pixel's place on the screen", material::Family::RIGIDTERRAIN},
    {"shroud_PS.", "the campaign's fog of war: from the ground's join (MATERIAL_SHROUD)"},
    {"texel_density_PS.", "the editor's"},
    {"rigid_config_PS.g_texel_density_uv_scale", "the editor's"},
    {"ps_editor_vis_cb.", "the editor's"},
    {"tree_billboard_constants.g_billboard_cull_camera_position", "TDD hides cards near the picture's camera: by the camera's distance"},
    {"tree_billboard_constants.g_billboard_cull_distance_begin", "TDD hides cards near the picture's camera"},
    {"tree_billboard_constants.g_billboard_cull_distance_end", "TDD hides cards near the picture's camera"},
    {"vegetation_tint_colours.g_billboard_params", "the pass that bakes a tree's card (its depth)"},
    {"vegetation_tint_colours.g_leaf_cull_distance", "TDD hides leaves near the picture's camera"},
});

// Inputs a pixel shader reads that its layout leaves out, each with its reason.
struct LeftOut {
  material::Family family;
  std::string_view semantic;
  UINT index = 0;
  UINT component = 0;
  std::string_view reason;
};
constexpr auto LEFT_OUT = std::to_array<LeftOut>({
    {material::Family::SAILSYMBOL, "TEXCOORD", 3, 2, "the emblem's UV: a hit shows the cloth without it"},
    {material::Family::SAILSYMBOL, "TEXCOORD", 3, 3, "the emblem's UV"},
    {material::Family::SAILSYMBOL, "COLOR", 1, 0, "the emblem's colour"},
    {material::Family::SAILSYMBOL, "COLOR", 1, 1, "the emblem's colour"},
    {material::Family::SAILSYMBOL, "COLOR", 1, 2, "the emblem's colour"},
});

// Inputs of a layout that a vertex shader does not hand out, each with its reason.
struct NotHandedOut {
  uint32_t vertex_shader = 0;
  std::string_view semantic;
  UINT index = 0;
  UINT first = 0;
  std::string_view reason;
};
constexpr auto NOT_HANDED_OUT = std::to_array<NotHandedOut>({
    {0x9AEE504E, "NORMAL", 0, 0, "nor does its domain shader 0x1C0B3B3A: 0 at a hit (RIGID_INPUTS)"},
    {0xD11B5EC7, "TEXCOORD", 4, 3, "a plain sail's scroll is in z"},
    {0x202FA188, "TEXCOORD", 4, 3, "a plain sail's scroll is in z"},
    {0xB2CCA764, "TEXCOORD", 4, 2, "an emblem sail's scroll is in w"},
    {0xE9C34FAB, "TEXCOORD", 4, 2, "an emblem sail's scroll is in w"},
});

static bool ReadCensus(const std::filesystem::path& path, std::map<uint32_t, CensusShader>* census) {
  std::ifstream file(path);
  std::string line;
  while (std::getline(file, line)) {
    std::vector<std::string> cells;
    std::istringstream row(line);
    for (std::string cell; std::getline(row, cell, '\t');) cells.push_back(cell);
    if (cells.size() < 4) return false;
    CensusShader& shader = (*census)[static_cast<uint32_t>(std::stoul(cells[0], nullptr, 16))];
    if (cells[1] == "texture") shader.textures[cells[2]] = static_cast<uint32_t>(std::stoul(cells[3]));
    if (cells[1] == "buffer") shader.buffers[cells[2]] = static_cast<uint32_t>(std::stoul(cells[3]));
    if (cells[1] == "constant") shader.constants.push_back({cells[2], cells[3], static_cast<uint32_t>(std::stoul(cells[4]))});
  }
  return !census->empty();
}

// Roles and constants of `map` that are not the census's.
static size_t Different(const material::Map& map, const CensusShader& shader) {
  size_t different = 0;
  std::array<uint8_t, material::ROLE_COUNT> slots;
  slots.fill(material::NO_SLOT);
  for (const auto& [name, role] : material::ROLE_NAMES) {
    if (const auto found = shader.textures.find(std::string(name)); found != shader.textures.end()) {
      slots[static_cast<size_t>(role)] = static_cast<uint8_t>(found->second);
    }
  }
  for (size_t role = 0; role < slots.size(); ++role) different += (slots[role] != map.textures[role] ? 1 : 0);
  std::array<material::Place, material::CONSTANT_COUNT> places = {};
  for (const auto& [buffer, name, constant] : material::CONSTANT_NAMES) {
    for (const CensusConstant& used : shader.constants) {
      if (used.buffer != buffer || !(name.empty() || used.name == name)) continue;
      places[static_cast<size_t>(constant)] = {.slot = static_cast<uint8_t>(shader.buffers.at(used.buffer)),
                                               .offset = static_cast<uint16_t>(name.empty() ? 0 : used.offset)};
    }
  }
  for (size_t constant = 0; constant < places.size(); ++constant) {
    const auto& place = map.constants[constant];
    different += (places[constant].slot != place.slot || places[constant].offset != place.offset ? 1 : 0);
  }
  return different;
}

static void CheckBlended() {
  size_t different = 0;
  size_t listed = 0;
  for (const auto& [hash, solid] : twattila::blended_foliage::SHADERS) {
    listed += (std::ranges::binary_search(material::WRITERS, hash, {}, &material::Writer::hash) || std::ranges::binary_search(material::WRITER_FORMS, hash, {}, &material::WriterForm::hash)) ? 1 : 0;
    const auto code = GameShader(hash, "ps");  // the reflections' names lie in the bytes
    const auto solid_code = GameShader(solid, "ps");
    const auto reflection = dxbc::ReadReflection(code);
    const auto solid_reflection = dxbc::ReadReflection(solid_code);
    const auto family = material::FamilyOf(solid);
    const uint32_t form = material::FormOf(solid);
    if (!reflection || !solid_reflection || !family || material::FamilyOf(hash) != family || material::FormOf(hash) != form || form == MATERIAL_KIND_FLOOR) {
      std::printf("  0x%08X: no shader, no definitions, or not the family and form of 0x%08X\n", hash, solid);
      ++different;
      continue;
    }
    const material::Map map = material::ReadMap(*reflection, *family, form);
    const material::Map solid_map = material::ReadMap(*solid_reflection, *family, form);
    size_t lacks = (map.form == form && solid_map.form == form && map.textures == solid_map.textures) ? 0 : 1;
    for (size_t role = 0; role < material::ROLE_COUNT; ++role) {
      lacks += (solid_map.samplers[role] != material::NO_SLOT && map.samplers[role] == material::NO_SLOT) ? 1 : 0;
    }
    for (size_t constant = 0; constant < material::CONSTANT_COUNT; ++constant) {
      lacks += (solid_map.constants[constant].slot != material::NO_SLOT && map.constants[constant].slot == material::NO_SLOT) ? 1 : 0;
    }
    if (lacks != 0) std::printf("  0x%08X: %zu differences from 0x%08X\n", hash, lacks, solid);
    different += lacks != 0 ? 1 : 0;
  }
  Check(different == 0, std::format("R4 {} blended leaf and grass shaders: {} not their G-buffer shader's material", twattila::blended_foliage::SHADERS.size(), different));
  Check(listed == 0, std::format("R4 control, the tables without blended_foliage.hpp: {} of them known", listed));
}

static void CheckRoles(const std::filesystem::path& places) {
  std::map<uint32_t, CensusShader> census;
  if (!ReadCensus(places, &census)) return Check(false, "R the census's places are missing");
  size_t different = 0;
  size_t shifted_same = 0;
  size_t roles = 0;
  size_t constants = 0;
  std::set<std::string> unknown;
  size_t doubled = 0;
  for (const auto& [hash, family] : material::WRITERS) {
    const auto code = GameShader(hash, "ps");
    const auto reflection = dxbc::ReadReflection(code);
    const auto shader = census.find(hash);
    if (!reflection || shader == census.end() || material::FamilyOf(hash) != family) {
      std::printf("  0x%08X: no shader, no definitions, not in the census or not found by its hash\n", hash);
      ++different;
      continue;
    }
    material::Map map = material::ReadMap(*reflection, family);
    different += Different(map, shader->second);
    std::array<int, material::ROLE_COUNT> bound = {};
    for (const auto& [name, slot] : shader->second.textures) {
      const auto role = std::ranges::find(material::ROLE_NAMES, name, &material::RoleName::name);
      if (role != material::ROLE_NAMES.end()) {
        doubled += (++bound[static_cast<size_t>(role->role)] > 1 ? 1 : 0);
        ++roles;
      } else if (std::ranges::find(OTHER_TEXTURES, name, &std::pair<std::string_view, std::string_view>::first) == OTHER_TEXTURES.end()) {
        unknown.insert(name);
      }
    }
    // Water, the sky, particles and the projected decals have no decode of ours.
    const bool decoded = material::LayoutOf(family) != material::Layout::NONE || family == material::Family::RIGIDTERRAIN;
    for (const CensusConstant& used : shader->second.constants) {
      const std::string whole = used.buffer + "." + used.name;
      const bool named = std::ranges::any_of(material::CONSTANT_NAMES, [&](const material::ConstantName& known) {
        return known.buffer == used.buffer && (known.name.empty() || known.name == used.name);
      });
      constants += (named ? 1 : 0);
      const bool other = std::ranges::any_of(OTHER_CONSTANTS, [&](const auto& known) {
        return (!known.family || known.family == family) && (known.name.back() == '.' ? whole.starts_with(known.name) : whole == known.name);
      });
      if (decoded && !named && !other) unknown.insert(whole);
    }
    if (!shader->second.textures.empty()) {
      for (uint8_t& slot : map.textures) slot = static_cast<uint8_t>(slot != material::NO_SLOT ? slot + 1 : slot);
      shifted_same += (std::ranges::any_of(map.textures, [](uint8_t slot) { return slot != material::NO_SLOT; })
                               && Different(map, shader->second) == 0
                           ? 1
                           : 0);
    }
  }
  Check(different == 0 && census.size() == material::WRITERS.size(),
        std::format("R1 {} writers ({} in the census), {} role textures, {} constants: {} different from the census", material::WRITERS.size(),
                    census.size(), roles, constants, different));
  for (const std::string& name : unknown) std::printf("  no role and no reason: %s\n", name.c_str());
  Check(unknown.empty() && doubled == 0,
        std::format("R2 names with no role and no reason: {}; roles bound twice in a shader: {}", unknown.size(), doubled));
  Check(shifted_same == 0, std::format("R3 control, every slot one off: {} writers still the census's", shifted_same));
}

// ---------------------------------------------------------------- V: the draws

static std::mt19937 rng(2386);
static float Range(float low, float high) { return std::uniform_real_distribution<float>(low, high)(rng); }

static uint16_t Half(float value) {
  const uint32_t bits = std::bit_cast<uint32_t>(value);
  const int exponent = static_cast<int>((bits >> 23) & 0xFFu) - 112;
  if (exponent <= 0) return static_cast<uint16_t>((bits >> 16) & 0x8000u);
  return static_cast<uint16_t>(((bits >> 16) & 0x8000u) | (static_cast<uint32_t>(exponent) << 10) | ((bits >> 13) & 0x3FFu));
}

class IncludeFiles : public ID3DInclude {
 public:
  explicit IncludeFiles(std::filesystem::path root) : root_(std::move(root)) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) noexcept override {
    const auto from = (parent != nullptr ? folders_.at(parent) : root_);
    auto text = Load(from / name);
    if (text.empty()) return E_FAIL;
    files_.push_back(std::make_unique<std::vector<uint8_t>>(std::move(text)));
    *data = files_.back()->data();
    *bytes = static_cast<UINT>(files_.back()->size());
    folders_[*data] = (from / name).parent_path();
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) noexcept override { return S_OK; }

 private:
  std::filesystem::path root_;
  std::vector<std::unique_ptr<std::vector<uint8_t>>> files_;
  std::map<LPCVOID, std::filesystem::path> folders_;
};

static std::vector<uint8_t> Compile(std::span<const uint8_t> source, const std::filesystem::path& folder, const std::string& target) {
  IncludeFiles includes(folder);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, &includes, "main", target.c_str(),
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("  compile: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
    return {};
  }
  const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {bytes, bytes + code->GetBufferSize()};
}

// One of the add-on's shaders, compiled as its build does (fxc /O3), by its name without the target.
static const std::vector<uint8_t>& AddonShader(const std::string& name) {
  static std::map<std::string, std::vector<uint8_t>> made;
  const auto found = made.find(name);
  if (found != made.end()) return found->second;
  const auto folder = tree_root / "src" / "games" / "twattila";
  std::vector<uint8_t> code;
  for (const char* target : {"vs_4_0", "vs_4_1", "vs_5_0", "cs_5_0"}) {
    const auto source = Load(folder / std::format("{}.{}.hlsl", name, target));
    if (!source.empty()) code = Compile(source, folder, target);
  }
  if (code.empty()) std::printf("  no shader %s\n", name.c_str());
  return made.emplace(name, std::move(code)).first->second;
}

struct SignatureParameter {
  std::string semantic;
  UINT index = 0;
  UINT register_index = 0;
  BYTE mask = 0;
  BYTE read_mask = 0;
  D3D_NAME system = D3D_NAME_UNDEFINED;
};
static std::vector<SignatureParameter> Signature(const std::vector<uint8_t>& code, bool inputs) {
  std::vector<SignatureParameter> parameters;
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())))) return parameters;
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT i = 0; i < (inputs ? desc.InputParameters : desc.OutputParameters); ++i) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    inputs ? reflection->GetInputParameterDesc(i, &parameter) : reflection->GetOutputParameterDesc(i, &parameter);
    std::string semantic = parameter.SemanticName;
    std::ranges::transform(semantic, semantic.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    parameters.push_back({semantic, parameter.SemanticIndex, parameter.Register, parameter.Mask, parameter.ReadWriteMask, parameter.SystemValueType});
  }
  return parameters;
}

constexpr UINT INSTANCES = 64;
constexpr UINT VERTICES = 192;  // 64 triangles
constexpr UINT CORNERS = INSTANCES * VERTICES;
constexpr UINT ANIMATION_WIDTH = 512;
constexpr UINT ANIMATION_HEIGHT = 32;
constexpr std::array<float, 3> SUN = {0.48f, 0.6f, 0.64f};
constexpr float FAR_CAMERA = 1e6f;

// What a layout's vertex shaders take a vertex and an instance, in the formats their vertex buffers have.
struct LayoutStreams {
  const char* instance_semantic;  // of its inputs these, from this index on, an instance
  UINT instance_from;
  UINT rows_from;  // the first of the three that place the instance
};
static LayoutStreams StreamsOf(material::Layout layout) {
  switch (layout) {
    case material::Layout::RIGID:
    case material::Layout::BLEND:
    case material::Layout::ROPE:
    case material::Layout::CAMPAIGN_TREE:       return {"POSITION", 1, 1};
    case material::Layout::BRANCH:
    case material::Layout::LEAF:
    case material::Layout::UNIT:                return {"TEXCOORD", 0, 0};
    case material::Layout::GRASS:               return {"TEXCOORD", 1, 1};
    case material::Layout::BILLBOARD:           return {"TEXCOORD", 1, ~0u};
    case material::Layout::CAMPAIGN_VEGETATION: return {"POSITION", 1, ~0u};
    default:                                    return {"", 0, ~0u};
  }
}

struct Streams {
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  std::vector<std::string> semantics;  // the elements' names
  std::array<UINT, 2> strides = {};
  std::array<ComPtr<ID3D11Buffer>, 2> buffers;
  ComPtr<ID3D11InputLayout> input_layout;
};

static ComPtr<ID3D11Buffer> MakeBuffer(const void* data, UINT bytes, UINT bind, UINT misc = 0) {
  const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_DEFAULT, bind, 0, misc, 0};
  const D3D11_SUBRESOURCE_DATA init = {data, 0, 0};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, (data != nullptr ? &init : nullptr), buffer.GetAddressOf());
  return buffer;
}

static std::vector<uint32_t> ReadBack(ID3D11Buffer* buffer, UINT bytes) {
  std::vector<uint32_t> values(bytes / 4);
  const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  ComPtr<ID3D11Buffer> staging;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  const D3D11_BOX whole = {0, 0, 0, bytes, 1, 1};
  if (SUCCEEDED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) {
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, buffer, 0, &whole);
    if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::memcpy(values.data(), mapped.pData, bytes);
      context->Unmap(staging.Get(), 0);
    }
  }
  return values;
}

// The longest over the shortest axis of a placed copy's rows in the game: 3.4 million copies of 64 recorded frames, battles and
// the campaign, 12-22; the grass's shrink apart, which is the capture's own.
constexpr float MOST_UNEVEN = 1.4782f;

using RealCorner = std::array<std::array<uint8_t, 8>, 3>;  // a mesh corner's normal, tangent and bitangent as its vertex has them

// For V1p, V1u and V1m: the instances stand at places of their own (grass within 100 m of the camera).
struct Placed {
  float uneven = 1.f;  // the turn after a scale of its own for each axis, the longest at most this over the shortest. Every other one mirrored
  std::optional<bool> upright = {};  // the trees: every vertex follows the upright rows alone, or the ground's; no sway
  std::span<const RealCorner> corners = {};  // the vertices' vectors: a mesh's
};

// Random vertices and instances for a game vertex shader (`vertices`, `instances`), as its input signature orders them.
static bool MakeStreams(const std::vector<uint8_t>& vs, material::Layout layout, UINT vertices, UINT instances, Streams* streams,
                        const std::optional<Placed>& placed = {}) {
  // The codes' and the halves' below.
  static_assert(std::ranges::find(material::CODE_FORMATS, DXGI_FORMAT_R8G8B8A8_UNORM) != material::CODE_FORMATS.end());
  static_assert(material::HALF_FORMATS == std::array<uint32_t, 2>{DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16_FLOAT});
  const LayoutStreams form = StreamsOf(layout);
  const auto inputs = Signature(vs, true);
  const bool four_bones = std::ranges::any_of(inputs, [](const auto& input) { return input.semantic == "POSITION" && input.index == 6; });
  const bool tree = layout == material::Layout::BRANCH || layout == material::Layout::LEAF;
  const auto format_of = [&](const SignatureParameter& input) {
    const bool two = (input.mask & 0xC) == 0;
    if (layout == material::Layout::UNIT && input.semantic == "POSITION") {
      if (input.index == 0) return DXGI_FORMAT_R16G16B16A16_FLOAT;
      return (input.index == (four_bones ? 4u : 3u) ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM);
    }
    if ((layout == material::Layout::RIGID || layout == material::Layout::BLEND || layout == material::Layout::GRASS
         || layout == material::Layout::CAMPAIGN_TREE)
        && (input.semantic == "NORMAL" || input.semantic == "COLOR")) {
      return DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    if (tree && input.semantic == "POSITION") return two ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT;
    return two ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT;
  };
  streams->semantics.reserve(inputs.size());
  for (const auto& input : inputs) {
    if (input.system != D3D_NAME_UNDEFINED) continue;
    // The blended rigid objects' TEXCOORD1 is the instance's too (their rows' record reads it).
    const bool instanced = (input.semantic == form.instance_semantic && input.index >= form.instance_from)
                           || (layout == material::Layout::BLEND && input.semantic == "TEXCOORD" && input.index == 1);
    const DXGI_FORMAT format = format_of(input);
    const UINT bytes = (format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 16u
                        : format == DXGI_FORMAT_R32G32_FLOAT || format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 8u : 4u);
    streams->semantics.push_back(input.semantic);
    streams->elements.push_back({streams->semantics.back().c_str(), input.index, format, instanced ? 1u : 0u, streams->strides[instanced],
                                 instanced ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA, instanced ? 1u : 0u});
    streams->strides[instanced] += bytes;
  }
  const std::array<UINT, 2> counts = {vertices, instances};
  for (UINT slot = 0; slot < 2; ++slot) {
    if (streams->strides[slot] == 0) continue;
    std::vector<uint8_t> data(size_t{counts[slot]} * streams->strides[slot]);
    for (UINT row = 0; row < counts[slot]; ++row) {
      const auto random_turn = [&] {
        std::array<std::array<float, 3>, 3> turned;
        std::array<float, 4> q;
        for (float& value : q) value = Range(-1.f, 1.f);
        const float square = (q[0] * q[0]) + (q[1] * q[1]) + (q[2] * q[2]) + (q[3] * q[3]);
        std::array<float, 3> scales;
        const float even = Range(0.5f, 2.f);
        for (float& scale : scales) scale = (placed->uneven == 1.f ? even : Range(1.f, placed->uneven) / std::sqrt(placed->uneven));
        for (size_t i = 0; i < 3; ++i) {
          for (size_t k = 0; k < 3; ++k) {
            const float cross = (i == k ? 0.f : ((k + 3 - i) % 3 == 1 ? -1.f : 1.f) * q[3] * q[3 - i - k]);
            const float whole = (i == k ? 1.f : 0.f) + (2.f * ((q[i] * q[k]) + cross - (i == k ? square - (q[3] * q[3]) : 0.f)) / square);
            turned[i][k] = whole * scales[k] * (k == 0 && row % 2 == 1 ? -1.f : 1.f);
          }
        }
        return turned;
      };
      // The trees' second set of rows, upright: another turn at the same place.
      std::array<std::array<std::array<float, 3>, 3>, 2> turned = {};
      std::array<float, 3> place_of_row = {};
      if (slot == 1 && placed) {
        turned[0] = random_turn();
        if (tree) turned[1] = random_turn();
      }
      for (const auto& element : streams->elements) {
        if (element.InputSlot != slot) continue;
        const std::string_view semantic = element.SemanticName;
        const UINT index = element.SemanticIndex;
        std::array<float, 4> values;
        for (float& value : values) value = Range(-2.f, 2.f);
        const bool two = element.Format == DXGI_FORMAT_R32G32_FLOAT || element.Format == DXGI_FORMAT_R16G16_FLOAT;
        // UVs: the two-component ones, the rigid objects' two sets.
        if (slot == 0 && (two || semantic == "TEXCOORD")) {
          for (float& value : values) value = Range(-32.f, 32.f);
        }
        if (slot == 1 && form.rows_from != ~0u && index >= form.rows_from && index < form.rows_from + 3) {
          if (placed) std::ranges::copy(turned[0][index - form.rows_from], values.begin());
          // Grass within reach of the camera: its capture shrinks a blade another way than the game does with the distance.
          values[3] = (layout != material::Layout::GRASS ? Range(-500.f, 500.f) : placed ? Range(-60.f, 60.f) : 0.f);
          place_of_row[index - form.rows_from] = values[3];
        }
        if (slot == 1 && placed && tree && index >= 3 && index <= 5) {
          std::ranges::copy(turned[1][index - 3], values.begin());
          values[3] = place_of_row[index - 3];
        }
        if (slot == 0 && placed && placed->upright) {
          if (index <= 1) values[3] = 1.f;
          if (index == 6) values = {*placed->upright ? 0.f : 1.f, *placed->upright ? 1.f : 0.f, 0.f, 0.f};
          if (index == 7) values[3] = 0.f;
        }
        if (layout == material::Layout::UNIT && slot == 1 && index == 3) values[0] = static_cast<float>((rng() % 2400u) * 3u);
        if (layout == material::Layout::IMPOSTER) {
          if (semantic == "TEXCOORD" && index == 3) values = {static_cast<float>(rng() % 2u), static_cast<float>(rng() % 2u), 0.f, 0.f};
          // The camera stands toward the sun (MakeFrame): what the game's processor writes for it is what the capture shows, the picture
          // by the way there less the soldier's facing (POSITION1.z), its half width in both places.
          if (semantic == "POSITION" && index == 1) {
            const double turns = ((std::atan2(double(SUN[0]), double(SUN[2])) - values[2]) / 6.283185307179586) + 0.0625;
            const auto picture = static_cast<float>(std::floor(8.0 * (turns - std::floor(turns))));
            std::memcpy(data.data() + (size_t{row} * streams->strides[slot]) + 12, &picture, 4);  // POSITION0.w, the row's first input
          }
          if (semantic == "POSITION" && index == 2) values[2] = 1.f;
          if (semantic == "TEXCOORD" && index == 0) values[0] = 1.f;
        }
        // The far trees: every eighth faded out by the game (a share of 0: it has no place, its captured card no position).
        if (layout == material::Layout::BILLBOARD && semantic == "TEXCOORD" && index == 1) values[3] = Range(0.1f, 1.f) * (row % 8 == 0 ? 0.f : 1.f);
        uint8_t* place = data.data() + (size_t{row} * streams->strides[slot]) + element.AlignedByteOffset;
        switch (element.Format) {
          case DXGI_FORMAT_R32G32B32A32_FLOAT: std::memcpy(place, values.data(), 16); break;
          case DXGI_FORMAT_R32G32_FLOAT:       std::memcpy(place, values.data(), 8); break;
          case DXGI_FORMAT_R16G16B16A16_FLOAT: {
            if (!tree) values[3] = 1.f;
            for (size_t i = 0; i < 4; ++i) {
              const uint16_t half = Half(values[i]);
              std::memcpy(place + (i * 2), &half, 2);
            }
            break;
          }
          case DXGI_FORMAT_R16G16_FLOAT:
            for (size_t i = 0; i < 2; ++i) {
              const uint16_t half = Half(values[i]);
              std::memcpy(place + (i * 2), &half, 2);
            }
            break;
          default:
            for (size_t i = 0; i < 4; ++i) place[i] = static_cast<uint8_t>(rng() & 0xFFu);
        }
      }
    }
    if (slot == 0 && placed && !placed->corners.empty()) {
      const UINT first = (tree || (layout == material::Layout::UNIT && !four_bones) ? 2u : layout == material::Layout::UNIT ? 3u : 0u);
      for (const auto& element : streams->elements) {
        if (element.InputSlot != 0) continue;
        const UINT index = element.SemanticIndex;
        const bool vector = (layout == material::Layout::RIGID || layout == material::Layout::BLEND ? std::string_view(element.SemanticName) == "NORMAL" : index >= first);
        // The soldiers' second and third stand behind their UV.
        const UINT which = (layout == material::Layout::UNIT && index > first + 1 ? index - first - 1 : index - first);
        const bool bones = layout == material::Layout::UNIT && index == 1;
        for (UINT row = 0; row < vertices; ++row) {
          uint8_t* place = data.data() + (size_t{row} * streams->strides[0]) + element.AlignedByteOffset;
          if (vector && which < 3 && !(layout == material::Layout::UNIT && index == first + 1)) {
            std::memcpy(place, placed->corners[row][which].data(), tree ? 8 : 4);
          }
          // (Of two bones the first byte is the weight.)
          if (bones && row % 3 != 0) std::memcpy(place + (four_bones ? 0 : 1), place - (size_t{row % 3} * streams->strides[0]) + (four_bones ? 0 : 1), four_bones ? 4 : 2);
        }
      }
    }
    streams->buffers[slot] = MakeBuffer(data.data(), static_cast<UINT>(data.size()), D3D11_BIND_VERTEX_BUFFER);
  }
  return SUCCEEDED(device->CreateInputLayout(streams->elements.data(), static_cast<UINT>(streams->elements.size()), vs.data(), vs.size(),
                                             streams->input_layout.GetAddressOf()));
}

// The game's constants (random but the camera's place and the animation's size) and textures at the slots `vs` declares.
struct Frame {
  std::array<ComPtr<ID3D11Buffer>, 4> constants;
  std::array<std::array<float, 4>, 8> tiles = {};  // the texture-blend families' g_texture<n>_output_offset_scale
  ComPtr<ID3D11Buffer> injected;  // the add-on's own settings
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
};
static ComPtr<ID3D11ShaderResourceView> MakeView(const std::vector<float>& texels, UINT width, DXGI_FORMAT format, UINT texel_bytes) {
  const D3D11_TEXTURE2D_DESC desc = {width, static_cast<UINT>(texels.size() * 4 / texel_bytes / width), 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA init = {texels.data(), width * texel_bytes, 0};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (SUCCEEDED(device->CreateTexture2D(&desc, &init, texture.GetAddressOf()))) {
    device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
  }
  return view;
}
constexpr size_t VIEW_DOWN_WORD = (14 * 4) + 2;
using Vector = std::array<double, 3>;
static double Length(const Vector& v) { return std::sqrt((v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2])); }

struct FrameForm {
  float view_down = 0.f;         // how far the picture's camera looks down on the far trees
  float camera_height = -1000.f;  // over the campaign's plants: under them, the game leans none
  bool wind = true;
  bool real_bones = false;  // each turned by up to 45 degrees, no scale; else random numbers
};
static Frame MakeFrame(const std::vector<uint8_t>& vs, material::Layout layout, const FrameForm& form = {}) {
  Frame frame;
  const auto reflection = dxbc::ReadReflection(vs);
  if (!reflection) return frame;
  for (const auto& binding : reflection->bindings) {
    if (binding.kind == dxbc::Reflection::KIND_CONSTANT_BUFFER && binding.slot < frame.constants.size()) {
      const auto buffer = std::ranges::find(reflection->buffers, binding.name, &dxbc::Reflection::ConstantBuffer::name);
      std::vector<float> values((buffer->size + 15) / 16 * 4);
      for (float& value : values) value = Range(-1.f, 1.f);
      if (binding.name == "camera_VS_PS") {
        const bool cards = layout == material::Layout::BILLBOARD || layout == material::Layout::IMPOSTER;
        for (size_t i = 0; i < 3; ++i) values[i] = (cards ? SUN[i] * FAR_CAMERA : 0.f);
        // TDD's far trees lean back by the cube of how far the picture's camera looks down (inv_view's forward axis, its height:
        // c14.z); a card turned to the sun stands.
        if (layout == material::Layout::BILLBOARD) values[VIEW_DOWN_WORD] = form.view_down;
        if (layout == material::Layout::CAMPAIGN_VEGETATION) values[1] = form.camera_height;
      }
      if (binding.name == "wind_VS" && !form.wind) std::ranges::fill(values, 0.f);
      if (binding.name == "variant_animation_size") values = {float(ANIMATION_HEIGHT), 0.f, float(ANIMATION_WIDTH), 0.f};
      frame.constants[binding.slot] = MakeBuffer(values.data(), static_cast<UINT>(values.size() * 4), D3D11_BIND_CONSTANT_BUFFER);
      for (const auto& variable : reflection->variables) {
        if (reflection->buffers[variable.buffer].name != binding.name || !variable.name.ends_with("_output_offset_scale")) continue;
        std::copy_n(values.begin() + (variable.offset / 4), 4, frame.tiles[variable.name[std::string_view("g_texture").size()] - '0'].begin());
      }
    }
    if (binding.kind == dxbc::Reflection::KIND_TEXTURE && binding.slot < frame.views.size()) {
      if (binding.name == "t_animation_map") {
        std::vector<float> texels(size_t{ANIMATION_WIDTH} * ANIMATION_HEIGHT * 4);
        for (float& texel : texels) texel = Range(-1.f, 1.f);
        for (size_t bone = 0; form.real_bones && bone < texels.size() / 12; ++bone) {
          Vector axis = {Range(-1.f, 1.f), Range(-1.f, 1.f), Range(-1.f, 1.f)};
          const double length = Length(axis);
          for (double& value : axis) value /= length;
          const double angle = Range(0.f, 0.785f);
          for (size_t row = 0; row < 3; ++row) {
            for (size_t i = 0; i < 3; ++i) {
              const double cross = (i == row ? 0.0 : ((i + 3 - row) % 3 == 1 ? -1.0 : 1.0) * axis[3 - row - i]);
              texels[(bone * 12) + (row * 4) + i] = static_cast<float>(((i == row ? 1.0 : 0.0) * std::cos(angle)) + (cross * std::sin(angle))
                                                                       + (axis[row] * axis[i] * (1.0 - std::cos(angle))));
            }
          }
        }
        frame.views[binding.slot] = MakeView(texels, ANIMATION_WIDTH, DXGI_FORMAT_R32G32B32A32_FLOAT, 16);
      } else {
        frame.views[binding.slot] = MakeView(std::vector<float>(16), 4, DXGI_FORMAT_R32_UINT, 4);
      }
    }
  }
  // The grass captures' own setting (how far the grass stands): 1, the game's.
  if (layout == material::Layout::GRASS) {
    const std::vector<float> ones(1024, 1.f);
    frame.injected = MakeBuffer(ones.data(), static_cast<UINT>(ones.size() * 4), D3D11_BIND_CONSTANT_BUFFER);
  }
  // The captures' sun, where the game's shader has no texture.
  if (!frame.views[0]) frame.views[0] = MakeView({SUN[0], SUN[1], SUN[2], 0.f}, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 16);
  return frame;
}

static void BindFrame(const Frame& frame) {
  for (UINT slot = 0; slot < frame.constants.size(); ++slot) context->VSSetConstantBuffers(slot, 1, frame.constants[slot].GetAddressOf());
  context->VSSetConstantBuffers(13, 1, frame.injected.GetAddressOf());
  for (UINT slot = 0; slot < frame.views.size(); ++slot) context->VSSetShaderResources(slot, 1, frame.views[slot].GetAddressOf());
}

struct Range1D {
  UINT vertices = 0;
  UINT instances = 0;
  UINT first_vertex = 0;
  UINT first_instance = 0;
};

// One point draw of `streams` through `vs`, its `entries` streamed out: a buffer a slot, their words.
static std::vector<ComPtr<ID3D11Buffer>> StreamOut(const std::vector<uint8_t>& vs, const Streams& streams, const Frame& frame,
                                                   std::span<const D3D11_SO_DECLARATION_ENTRY> entries, const std::vector<UINT>& strides,
                                                   const Range1D& range, UINT extra_bind = 0, UINT misc = 0) {
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11GeometryShader> stream;
  if (vs.empty() || FAILED(device->CreateVertexShader(vs.data(), vs.size(), nullptr, shader.GetAddressOf()))
      || FAILED(device->CreateGeometryShaderWithStreamOutput(vs.data(), vs.size(), entries.data(), static_cast<UINT>(entries.size()), strides.data(),
                                                             static_cast<UINT>(strides.size()), D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                             stream.GetAddressOf()))) {
    std::printf("  no stream output for a vertex shader of %zu bytes\n", vs.size());
    return buffers;
  }
  std::vector<ID3D11Buffer*> targets;
  for (const UINT stride : strides) {
    buffers.push_back(MakeBuffer(nullptr, stride * range.vertices * range.instances, D3D11_BIND_STREAM_OUTPUT | extra_bind, misc));
    targets.push_back(buffers.back().Get());
  }
  const std::array<ID3D11Buffer*, 2> vertex_buffers = {streams.buffers[0].Get(), streams.buffers[1].Get()};
  constexpr std::array<UINT, 4> OFFSETS = {};
  context->IASetInputLayout(streams.input_layout.Get());
  context->IASetVertexBuffers(0, 2, vertex_buffers.data(), streams.strides.data(), OFFSETS.data());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  BindFrame(frame);
  context->VSSetShader(shader.Get(), nullptr, 0);
  context->GSSetShader(stream.Get(), nullptr, 0);
  context->SOSetTargets(static_cast<UINT>(targets.size()), targets.data(), OFFSETS.data());
  context->DrawInstanced(range.vertices, range.instances, range.first_vertex, range.first_instance);
  context->SOSetTargets(0, nullptr, nullptr);
  return buffers;
}

static std::vector<uint32_t> WordsOf(const std::vector<ComPtr<ID3D11Buffer>>& buffers, size_t slot, UINT bytes) {
  return (slot < buffers.size() && buffers[slot]) ? ReadBack(buffers[slot].Get(), bytes) : std::vector<uint32_t>();
}

constexpr D3D11_SO_DECLARATION_ENTRY WORLD_ENTRY = {0, "TEXCOORD", 0, 0, 4, 0};
static std::vector<D3D11_SO_DECLARATION_ENTRY> Entries(UINT rows, UINT values) {
  std::vector<D3D11_SO_DECLARATION_ENTRY> entries;
  for (UINT row = 0; row < rows; ++row) entries.push_back({0, "TEXCOORD", row, 0, 4, 0});
  for (UINT value = 0; value < values; ++value) entries.push_back({0, "RT_VALUES", value, 0, 4, BYTE(rows == 0 ? 0 : 1)});
  return entries;
}

// ---------------------------------------------------------------- V: the checks

static Vector Direction(uint32_t word) {
  const double x = std::max(double(int16_t(word & 0xFFFF)) / 32767.0, -1.0);
  const double y = std::max(double(int16_t(word >> 16)) / 32767.0, -1.0);
  Vector v = {x, y, 1.0 - std::abs(x) - std::abs(y)};
  if (v[2] < 0.0) {
    v[0] = (1.0 - std::abs(y)) * (x >= 0.0 ? 1.0 : -1.0);
    v[1] = (1.0 - std::abs(x)) * (y >= 0.0 ? 1.0 : -1.0);
  }
  const double length = Length(v);
  for (double& component : v) component /= length;
  return v;
}

// Of the two 16-bit floats in a word.
static float HalfOf(uint32_t word, size_t which) {
  const uint32_t code = (word >> (16 * which)) & 0xFFFF;
  const float size = ((code & 0x7C00) == 0 ? std::ldexp(static_cast<float>(code & 0x3FF), -24)
                                           : std::ldexp(static_cast<float>((code & 0x3FF) | 0x400), static_cast<int>((code >> 10) & 31) - 25));
  return (code & 0x8000) != 0 ? -size : size;
}

static bool IsVector(const material::Input& input) {
  return input.source == material::Source::VERTEX && input.encoding != material::Encoding::FLOAT && input.encoding != material::Encoding::UNORM8
         && input.encoding != material::Encoding::HALF;
}
// No vector of the layout's is rounded to a direction.
static bool Exact(material::Layout layout) {
  return std::ranges::none_of(material::LAYOUT_INPUTS[static_cast<size_t>(layout)], [](const material::Input& input) {
    return input.encoding == material::Encoding::DIRECTION || input.encoding == material::Encoding::VECTOR;
  });
}
// The vector's length is the game's too, no unit's.
static bool KeepsLength(const material::Input& input) {
  return input.encoding == material::Encoding::VECTOR || input.encoding == material::Encoding::HALF_VECTOR
         || (input.encoding == material::Encoding::FLOAT_VECTOR && input.turn != material::Turn::GRASS)
         || (input.encoding == material::Encoding::CODES && input.turn == material::Turn::NONE);
}

// A corner's vector as its `words` hold it, and turned where the instance's own rows do that at the hit: `instance` its INSTANCE
// words, `rows` the rows version's first three outputs for it. What a placement turns (Turn::BY_ROWS, GRASS) is left as kept.
static Vector KeptVector(const material::Input& input, const uint32_t* words, const uint32_t* instance, const uint32_t* rows) {
  std::array<double, 4> kept = {};
  const uint32_t* word = words + input.word;
  switch (input.encoding) {
    case material::Encoding::HALF_VECTOR:
      for (size_t i = 0; i < 4; ++i) kept[i] = HalfOf(word[i / 2], i % 2);
      break;
    case material::Encoding::FLOAT_VECTOR:
      for (size_t i = 0; i < 3; ++i) kept[i] = std::bit_cast<float>(word[i]);
      break;
    case material::Encoding::CODES:
      for (size_t i = 0; i < 3; ++i) kept[i] = (double((*word >> (i * 8)) & 0xFF) * 2.0 / 255.0) - 1.0;
      break;
    default:
      std::ranges::copy(Direction(*word), kept.begin());
      if (input.encoding == material::Encoding::VECTOR) {
        const uint64_t lengths = words[material::LENGTHS_WORD] | (uint64_t{words[material::LENGTHS_WORD + 1]} << 32);
        for (double& component : kept) component *= std::bit_cast<float>(static_cast<uint32_t>((lengths >> (21 * input.length)) & 0x1FFFFF) << 10);
      }
      break;
  }
  Vector v = {kept[0], kept[1], kept[2]};
  const uint32_t* own_rows = (input.turn == material::Turn::ROWS_BESIDE    ? rows
                              : input.turn == material::Turn::OWN_ROWS     ? instance + material::OWN_ROWS
                              : input.turn == material::Turn::BACK_BY_ROWS ? instance
                                                                           : nullptr);
  if (own_rows == nullptr) return v;
  const bool back = input.turn == material::Turn::BACK_BY_ROWS;
  v = {};
  for (size_t row = 0; row < 3; ++row) {
    for (size_t i = 0; i < (back ? 3 : 4); ++i) {
      v[back ? i : row] += kept[back ? row : i] * std::bit_cast<float>(own_rows[(row * 4) + i]);
    }
  }
  if (input.encoding == material::Encoding::CODES) {
    const double length = Length(v);
    for (double& component : v) component /= length;
  }
  return v;
}

static double Angle(const Vector& a, const Vector& b) {
  const Vector cross = {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
  const double across = Length(cross);
  const double along = (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
  if (across == 0 && along == 0) return std::numeric_limits<double>::quiet_NaN();  // one of them is nothing
  return std::atan2(across, along) * 57.29577951308232;
}

// The game's outputs a corner: a semantic's four components' place in its stream.
struct GameOutputs {
  std::vector<D3D11_SO_DECLARATION_ENTRY> entries;
  std::vector<SignatureParameter> parameters;
  std::map<std::pair<std::string, UINT>, std::array<int, 4>> places;
  UINT stride = 0;
};
static void ReadOutputs(const std::vector<uint8_t>& vs, GameOutputs* outputs) {
  outputs->parameters = Signature(vs, false);
  for (const auto& parameter : outputs->parameters) {
    const auto first = static_cast<BYTE>(std::countr_zero(parameter.mask));
    const auto count = static_cast<BYTE>(std::popcount(parameter.mask));
    // (An entry's start component counts from the output's own first.)
    outputs->entries.push_back({0, parameter.semantic.c_str(), parameter.index, 0, count, 0});
    auto& place = outputs->places.try_emplace({parameter.semantic, parameter.index}, std::array<int, 4>{-1, -1, -1, -1}).first->second;
    for (int i = 0; i < count; ++i) place[first + i] = static_cast<int>(outputs->stride / 4) + i;
    outputs->stride += count * 4u;
  }
}

struct Result {
  size_t compared = 0;   // table entries the game's shader hands out
  size_t bits = 0;       // words or codes not the game's
  double near_off = 0;   // the far trees' card values
  size_t view = 0;       // corners whose card shows another of the atlas's views
  double angle = 0;      // degrees
  double length = 0;     // of a kept length, or of a direction's from 1
  double tile = 0;       // of a texture-blend tile's UV, relative
  double next_tile = 1e9;  // the same with the next tile's constants (a control)
  std::string missing;
  // V1n: the vectors at points inside the triangles.
  size_t points = 0;
  size_t points_off = 0;      // by more than 0.01 degrees
  double inside = 0;          // degrees
  double inside_clear = 0;    // where the interpolated vector keeps half its corners' weighted lengths

  [[nodiscard]] bool Passed() const {
    return compared != 0 && bits == 0 && near_off <= 1e-3 && view == 0 && angle <= 0.01 && length <= 1e-4 && tile <= 1e-6 && missing.empty();
  }
  [[nodiscard]] std::string Text() const {
    return std::format("{} inputs; {} words off; direction {:.5f} deg, length {:.1e}{}{}{}", compared, bits, angle, length,
                       near_off != 0 ? std::format(", card {:.1e}, {} other views", near_off, view) : "",
                       next_tile != 1e9 ? std::format(", tiles' UVs {:.1e} (the next tile's {:.1e})", tile, next_tile) : "",
                       missing.empty() ? "" : ", not handed out:" + missing);
  }
};

struct Kept {
  std::vector<uint32_t> vertex;    // VERTEX_WORDS a corner
  std::vector<uint32_t> instance;  // INSTANCE_WORDS an instance
  std::vector<uint32_t> rows;      // the rows version's rows and record, 16 words an instance
};

// `weights`: the points inside each triangle for V1n.
static Result Compare(material::Layout layout, uint32_t hash, const GameOutputs& outputs, const std::vector<uint32_t>& game, const Kept& kept,
                      const Frame& frame, std::span<const std::array<double, 3>> weights = {}, bool with_lengths = true) {
  Result result;
  for (const material::Input& input : material::LAYOUT_INPUTS[static_cast<size_t>(layout)]) {
    if (input.source != material::Source::VERTEX && input.source != material::Source::INSTANCE && input.source != material::Source::DERIVED) continue;
    // 0x9AEE504E's vertex colour is its COLOR1 (its domain shader hands it on as COLOR2; its own COLOR2 is the tessellation's).
    const UINT index = (hash == 0x9AEE504E && input.semantic == "COLOR" && input.index == 2) ? 1u : input.index;
    const auto found = outputs.places.find({std::string(input.semantic), index});
    if (found == outputs.places.end() || found->second[input.first] < 0) {
      if (std::ranges::none_of(NOT_HANDED_OUT, [&](const NotHandedOut& known) {
            return known.vertex_shader == hash && known.semantic == input.semantic && known.index == input.index && known.first == input.first;
          })) {
        result.missing += std::format(" {}{}.{}", input.semantic, input.index, "xyzw"[input.first]);
      }
      continue;
    }
    ++result.compared;
    const auto game_word = [&](size_t corner, size_t component) {
      return game[(corner * outputs.stride / 4) + static_cast<size_t>(found->second[input.first + component])];
    };
    const auto game_vector = [&](size_t corner) {
      Vector v;
      for (size_t i = 0; i < 3; ++i) v[i] = std::bit_cast<float>(game_word(corner, i));
      return v;
    };
    if (input.source == material::Source::DERIVED) {
      // COLOR0-3: two tiles each, (UV - offset) / scale by the tile's constants, in the shader's precision.
      result.next_tile = std::min(result.next_tile, 1e8);
      double next_off = 0;
      for (size_t corner = 0; corner < CORNERS; ++corner) {
        for (size_t i = 0; i < input.count; ++i) {
          const float uv = std::bit_cast<float>(kept.vertex[(corner * material::VERTEX_WORDS) + (i % 2)]);
          const double truth = std::bit_cast<float>(game_word(corner, i));
          const auto off = [&](size_t tile) {
            const auto& row = frame.tiles[tile % 8];
            return std::abs(((uv - row[i % 2]) / row[2 + (i % 2)]) - truth) / std::max(std::abs(truth), 1e-3);
          };
          const size_t tile = (size_t{input.index} * 2) + (i / 2);
          Worst(&result.tile, off(tile));
          next_off = std::max(next_off, off(tile + 1));
        }
      }
      result.next_tile = std::min(result.next_tile, next_off);
      continue;
    }
    if (input.source == material::Source::INSTANCE) {
      for (size_t corner = 0; corner < CORNERS; ++corner) {
        for (size_t i = 0; i < input.count; ++i) {
          // The ropes the CPU moves have no instances: 0.
          const uint32_t word = kept.instance.empty() ? 0u : kept.instance[(corner / VERTICES * material::INSTANCE_WORDS) + input.word + i];
          result.bits += (word != game_word(corner, i) ? 1 : 0);
        }
      }
      continue;
    }
    std::vector<Vector> ours(CORNERS);
    for (size_t corner = 0; corner < CORNERS; ++corner) {
      const uint32_t* words = &kept.vertex[corner * material::VERTEX_WORDS];
      if (input.encoding == material::Encoding::FLOAT) {
        for (size_t i = 0; i < input.count; ++i) {
          if (layout == material::Layout::BILLBOARD && (input.index == 0 || i >= 2)) continue;
          result.bits += (words[input.word + i] != game_word(corner, i) ? 1 : 0);
        }
        if (layout == material::Layout::BILLBOARD) {
          const auto value = [&](size_t i) { return double(std::bit_cast<float>(words[input.word + i])); };
          const auto truth = [&](size_t i) { return double(std::bit_cast<float>(game_word(corner, i))); };
          if (input.index == 0) {
            for (size_t i = 0; i < 4; ++i) Worst(&result.near_off, std::abs(value(i) - truth(i)));
          } else {
            // Which view and how far to the next: one number round the circle of four.
            Worst(&result.near_off, std::abs(std::remainder(value(2) + value(3) - truth(2) - truth(3), 4.0)));
            // The view alone, where a last bit can not turn it into the next one.
            if (truth(3) > 1e-3 && truth(3) < 1.0 - 1e-3) result.view += (value(2) != truth(2) ? 1 : 0);
          }
        }
      } else if (input.encoding == material::Encoding::HALF) {
        for (size_t i = 0; i < input.count; ++i) {
          result.bits += (std::bit_cast<uint32_t>(HalfOf(words[input.word], (input.byte / 2) + i)) != game_word(corner, i) ? 1 : 0);
        }
      } else if (input.encoding == material::Encoding::UNORM8) {
        for (size_t i = 0; i < input.count; ++i) {
          const float code = static_cast<float>((words[input.word] >> ((input.byte + i) * 8)) & 0xFF);
          result.bits += (std::abs((std::bit_cast<float>(game_word(corner, i)) * 255.f) - code) > 1e-3f ? 1 : 0);
        }
      } else {
        const size_t instance = corner / VERTICES;
        Vector v = KeptVector(input, words, kept.instance.empty() ? nullptr : &kept.instance[instance * material::INSTANCE_WORDS],
                              kept.rows.empty() ? nullptr : &kept.rows[instance * 16]);
        const Vector truth = game_vector(corner);
        const double length = Length(truth);
        const double made = Length(v);  // 1 but of a vector kept with its length
        if (length == 0 && made == 0) continue;  // a few of the game's trees have corners without a tangent, all zeros: ours[corner] is
        for (double& value : v) value /= made;
        const double kept_length = (with_lengths ? made : 1.0);
        Worst(&result.angle, Angle(v, truth));
        Worst(&result.length, std::abs(kept_length - length) / length);
        for (size_t i = 0; i < 3; ++i) ours[corner][i] = v[i] * kept_length;
      }
    }
    if (!IsVector(input)) continue;
    // An angle's tangent, squared: no root a point.
    const double bar = std::pow(std::tan(0.01 / 57.29577951308232), 2);
    double most = 0;
    double most_clear = 0;
    for (size_t corner = 0; corner < CORNERS && !weights.empty(); corner += 3) {
      const std::array<Vector, 3> game_corners = {game_vector(corner), game_vector(corner + 1), game_vector(corner + 2)};
      const std::array<double, 3> lengths = {Length(game_corners[0]), Length(game_corners[1]), Length(game_corners[2])};
      for (const auto& weight : weights) {
        Vector truth = {};
        Vector mine = {};
        for (size_t i = 0; i < 3; ++i) {
          for (size_t axis = 0; axis < 3; ++axis) {
            truth[axis] += weight[i] * game_corners[i][axis];
            mine[axis] += weight[i] * ours[corner + i][axis];
          }
        }
        const Vector cross = {(mine[1] * truth[2]) - (mine[2] * truth[1]), (mine[2] * truth[0]) - (mine[0] * truth[2]),
                              (mine[0] * truth[1]) - (mine[1] * truth[0])};
        const double along = (mine[0] * truth[0]) + (mine[1] * truth[1]) + (mine[2] * truth[2]);
        const double across = (cross[0] * cross[0]) + (cross[1] * cross[1]) + (cross[2] * cross[2]);
        // Three corners without a tangent: ours is right if it is nothing too.
        const bool nothing = truth == Vector{} && mine == Vector{};
        const double tangent = (along > 0 ? across / (along * along) : nothing ? 0 : 1e30);
        const double whole = 0.5 * ((weight[0] * lengths[0]) + (weight[1] * lengths[1]) + (weight[2] * lengths[2]));
        Worst(&most, tangent);
        if ((truth[0] * truth[0]) + (truth[1] * truth[1]) + (truth[2] * truth[2]) > whole * whole) Worst(&most_clear, tangent);
        result.points_off += (tangent <= bar ? 0 : 1);
      }
      result.points += weights.size();
    }
    result.inside = std::max(result.inside, std::atan(std::sqrt(most)) * 57.29577951308232);
    result.inside_clear = std::max(result.inside_clear, std::atan(std::sqrt(most_clear)) * 57.29577951308232);
  }
  return result;
}

struct Case {
  uint32_t game = 0;  // the vertex shader whose outputs are the truth
  const char* capture = "";
  const char* rows = "";  // "": the family keeps no instance values
  const char* values_rows = "";
};
// Each scene shader whose hits need values, vanilla's and TDD's. E03E161C draws the rocks' depth, 758C250B their material.
constexpr auto CASES = std::to_array<Case>({
    {0x347F3DD9, "rt_capture_rigid_sm3", "motion_record_rigid_sm3", "rt_rows_rigid_values"},
    {0xD830AD9B, "rt_capture_rigid_sm41", "motion_record_rigid_sm41", "rt_rows_rigid_values"},
    {0x9AEE504E, "rt_capture_rigid_sm41", "motion_record_rigid_sm41", "rt_rows_rigid_values"},
    {0x758C250B, "rt_capture_rigid_terrain_blend_sm3", "motion_record_rigid_terrain_blend_sm3", "rt_rows_rigid_values"},
    {0xB06CB969, "rt_capture_rigid_blend_sm3", "motion_record_rigid_blend_sm3", "rt_rows_rigid_blend_values"},
    {0x10FE7EBC, "rt_capture_rigid_blend_wind_sm3", "motion_record_rigid_blend_wind_sm3", "rt_rows_rigid_blend_values"},
    {0x77B993FD, "rt_capture_branch_sm3", "motion_record_tree", "rt_rows_tree_values"},
    {0xB8C3E83D, "rt_capture_branch_sm41", "motion_record_tree", "rt_rows_tree_values"},
    {0x6EEF4062, "rt_capture_branch_sm5", "motion_record_tree", "rt_rows_tree_values"},
    {0x46C616F0, "rt_capture_leaf_sm3", "motion_record_tree", "rt_rows_tree_values"},
    {0x5B880546, "rt_capture_leaf_sm41", "motion_record_tree", "rt_rows_tree_values"},
    {0xCABCB9D1, "rt_capture_leaf_sm5", "motion_record_tree", "rt_rows_tree_values"},
    // A tree's still copy, along the ground or upright (SceneShader::rest_shaders): each with its own rows.
    {0x77B993FD, "rt_capture_branch_rest_upright", "rt_rows_tree_upright", "rt_rows_tree_upright_values"},
    {0xB8C3E83D, "rt_capture_branch_rest_upright", "rt_rows_tree_upright", "rt_rows_tree_upright_values"},
    {0x6EEF4062, "rt_capture_branch_rest_upright", "rt_rows_tree_upright", "rt_rows_tree_upright_values"},
    {0x46C616F0, "rt_capture_leaf_rest_upright", "rt_rows_tree_upright", "rt_rows_tree_upright_values"},
    {0x5B880546, "rt_capture_leaf_rest_upright", "rt_rows_tree_upright", "rt_rows_tree_upright_values"},
    {0xCABCB9D1, "rt_capture_leaf_rest_upright", "rt_rows_tree_upright", "rt_rows_tree_upright_values"},
    {0x77B993FD, "rt_capture_branch_rest_ground", "motion_record_tree", "rt_rows_tree_values"},
    {0xB8C3E83D, "rt_capture_branch_rest_ground", "motion_record_tree", "rt_rows_tree_values"},
    {0x6EEF4062, "rt_capture_branch_rest_ground", "motion_record_tree", "rt_rows_tree_values"},
    {0x46C616F0, "rt_capture_leaf_rest_ground", "motion_record_tree", "rt_rows_tree_values"},
    {0x5B880546, "rt_capture_leaf_rest_ground", "motion_record_tree", "rt_rows_tree_values"},
    {0xCABCB9D1, "rt_capture_leaf_rest_ground", "motion_record_tree", "rt_rows_tree_values"},
    {0x5F9CD405, "rt_capture_unit_sm3", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0xA691CFF4, "rt_capture_unit_sm41", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0xDAC80ECC, "rt_capture_unit_dismember_sm3", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0xEA1AEB0E, "rt_capture_unit_dismember_sm41", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0x0ECFE74C, "rt_capture_unit_4_bones_sm3", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0x372628AB, "rt_capture_unit_4_bones_sm41", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0xC2AA8FDA, "rt_capture_unit_4_bones_dismember_sm3", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0x31B66A15, "rt_capture_unit_4_bones_dismember_sm41", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0xDC9FBA4A, "rt_capture_unit_sm3", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0x25839CC5, "rt_capture_unit_sm41", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0x0D8C2A96, "rt_capture_unit_dismember_sm3", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0xC9F9DBA5, "rt_capture_unit_dismember_sm41", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0x76682C60, "rt_capture_unit_4_bones_sm3", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0xFF473BE8, "rt_capture_unit_4_bones_sm41", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0x61DED001, "rt_capture_unit_4_bones_dismember_sm3", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0x65C0AE28, "rt_capture_unit_4_bones_dismember_sm41", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0x01FA9CDE, "rt_capture_grass_sm4", "rt_rows_grass", "rt_rows_grass_values"},
    {0xF3741248, "rt_capture_grass_sm5", "rt_rows_grass", "rt_rows_grass_values"},
    {0x772B26FF, "rt_capture_cloth_sm3"},
    {0x902253FD, "rt_capture_cloth_sm41"},
    {0xD11B5EC7, "rt_capture_sail_sm3"},
    {0x202FA188, "rt_capture_sail_sm41"},
    {0x8D0D26B9, "rt_capture_rope_sm3"},
    {0x3926A823, "rt_capture_rope_rigid_sm3", "", "rt_rows_rope_rigid_values"},
    {0x1B9E7692, "rt_capture_imposter"},
    {0xE42AE09F, "rt_capture_imposter"},
    {0x4D50E1C7, "rt_capture_billboard", "", "rt_rows_billboard_values"},
    {0x398BD3DF, "rt_capture_billboard", "", "rt_rows_billboard_values"},
    {0xB2585ABA, "rt_capture_billboard", "", "rt_rows_billboard_values"},
    {0x17ABBE84, "rt_capture_billboard", "", "rt_rows_billboard_values"},
    {0x235B26C7, "rt_capture_billboard", "", "rt_rows_billboard_values"},
    {0x5818842F, "rt_capture_billboard", "", "rt_rows_billboard_values"},
    {0x924D7813, "rt_capture_campaign_vegetation", "rt_rows_campaign_vegetation"},
    {0x819A414C, "rt_capture_campaign_vegetation", "rt_rows_campaign_vegetation"},
    {0x4657DA8A, "rt_capture_campaign_tree", "rt_rows_campaign_tree", "rt_rows_campaign_tree_values"},
    // Sails with an emblem, drawn whole: the sail's captures take their vertices (V1s: the position too).
    {0xB2CCA764, "rt_capture_sail_sm3"},
    {0xE9C34FAB, "rt_capture_sail_sm41"},
    // The cut-out versions (SceneShader::cut_out_shader): a draw whose pixel shader clips.
    {0x347F3DD9, "rt_capture_rigid_cut_out_sm3", "motion_record_rigid_sm3", "rt_rows_rigid_values"},
    {0xD830AD9B, "rt_capture_rigid_cut_out_sm41", "motion_record_rigid_sm41", "rt_rows_rigid_values"},
    {0x5F9CD405, "rt_capture_unit_cut_out_sm3", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0xA691CFF4, "rt_capture_unit_cut_out_sm41", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0xDAC80ECC, "rt_capture_unit_dismember_cut_out_sm3", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0xEA1AEB0E, "rt_capture_unit_dismember_cut_out_sm41", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0x0ECFE74C, "rt_capture_unit_4_bones_cut_out_sm3", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0x372628AB, "rt_capture_unit_4_bones_cut_out_sm41", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0xC2AA8FDA, "rt_capture_unit_4_bones_dismember_cut_out_sm3", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0x31B66A15, "rt_capture_unit_4_bones_dismember_cut_out_sm41", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0xDC9FBA4A, "rt_capture_unit_cut_out_sm3", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0x25839CC5, "rt_capture_unit_cut_out_sm41", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0x0D8C2A96, "rt_capture_unit_dismember_cut_out_sm3", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0xC9F9DBA5, "rt_capture_unit_dismember_cut_out_sm41", "rt_batch_unit_rows", "rt_batch_unit_rows_values"},
    {0x76682C60, "rt_capture_unit_4_bones_cut_out_sm3", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0xFF473BE8, "rt_capture_unit_4_bones_cut_out_sm41", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0x61DED001, "rt_capture_unit_4_bones_dismember_cut_out_sm3", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
    {0x65C0AE28, "rt_capture_unit_4_bones_dismember_cut_out_sm41", "rt_batch_unit_4_bones_rows", "rt_batch_unit_4_bones_rows_values"},
});

static material::Layout LayoutOfCapture(std::string_view capture) {
  constexpr auto LAYOUTS = std::to_array<std::pair<std::string_view, material::Layout>>({
      {"rt_capture_rigid_blend", material::Layout::BLEND},
      {"rt_capture_rigid", material::Layout::RIGID},
      {"rt_capture_branch", material::Layout::BRANCH},
      {"rt_capture_leaf", material::Layout::LEAF},
      {"rt_capture_unit", material::Layout::UNIT},
      {"rt_capture_grass", material::Layout::GRASS},
      {"rt_capture_cloth", material::Layout::CLOTH},
      {"rt_capture_sail", material::Layout::SAIL},
      {"rt_capture_rope", material::Layout::ROPE},
      {"rt_capture_imposter", material::Layout::IMPOSTER},
      {"rt_capture_billboard", material::Layout::BILLBOARD},
      {"rt_capture_campaign_vegetation", material::Layout::CAMPAIGN_VEGETATION},
      {"rt_capture_campaign_tree", material::Layout::CAMPAIGN_TREE},
  });
  return std::ranges::find_if(LAYOUTS, [&](const auto& known) { return capture.starts_with(known.first); })->second;
}

// Points inside a triangle, for V1n and V1m.
static std::vector<std::array<double, 3>> PointWeights(size_t count) {
  std::vector<std::array<double, 3>> weights(count);
  for (auto& weight : weights) {
    for (double& value : weight) value = Range(0.f, 1.f);
    const double sum = weight[0] + weight[1] + weight[2];
    for (double& value : weight) value /= sum;
  }
  return weights;
}

static void CheckValues() {
  const auto weights = PointWeights(1000);
  const Range1D corners = {VERTICES, INSTANCES, 0, 0};
  const Range1D points = {1, INSTANCES, 0, 0};
  std::map<std::string, std::array<int, 2>> controls;  // by its name: cases it was tried on, cases it passed
  for (const Case& test : CASES) {
    const material::Layout layout = LayoutOfCapture(test.capture);
    const auto vs = GameShader(test.game, "vs");
    Streams streams;
    if (vs.empty() || !MakeStreams(vs, layout, VERTICES, INSTANCES, &streams)) {
      Check(false, std::format("V1 0x{:08X} ({}): no shader or no input layout", test.game, test.capture));
      continue;
    }
    const Frame frame = MakeFrame(vs, layout);
    GameOutputs outputs;
    ReadOutputs(vs, &outputs);
    const auto game = WordsOf(StreamOut(vs, streams, frame, outputs.entries, {outputs.stride}, corners), 0, outputs.stride * CORNERS);
    const auto old_capture = WordsOf(StreamOut(AddonShader(test.capture), streams, frame, {&WORLD_ENTRY, 1}, {16}, corners), 0, 16 * CORNERS);
    const auto made = StreamOut(AddonShader(std::string(test.capture) + "_values"), streams, frame, Entries(1, 2), {16, 32}, corners);
    const auto world = WordsOf(made, 0, 16 * CORNERS);
    Kept kept = {.vertex = WordsOf(made, 1, 32 * CORNERS)};
    size_t same_rows = 0;
    size_t rows_compared = 0;
    if (*test.values_rows != '\0') {
      const bool has_rows = layout != material::Layout::BILLBOARD;
      const auto rows = StreamOut(AddonShader(test.values_rows), streams, frame, Entries(has_rows ? 4 : 0, 4),
                                  has_rows ? std::vector<UINT>{64, 64} : std::vector<UINT>{64}, points);
      kept.instance = WordsOf(rows, has_rows ? 1 : 0, 64 * INSTANCES);
      if (has_rows) kept.rows = WordsOf(rows, 0, 64 * INSTANCES);
      if (*test.rows != '\0') {
        // The batch's row carries one number more for the values version, which its own compute reads.
        const auto old_rows = WordsOf(StreamOut(AddonShader(test.rows), streams, frame, Entries(4, 0), {64}, points), 0, 64 * INSTANCES);
        for (size_t i = 0; i < old_rows.size() && i < kept.rows.size(); ++i) {
          if (layout == material::Layout::UNIT && i % 16 == 14) continue;
          ++rows_compared;
          same_rows += (old_rows[i] == kept.rows[i] ? 1 : 0);
        }
      }
    }
    if (game.empty() || kept.vertex.empty() || (*test.values_rows != '\0' && kept.instance.empty())) {
      Check(false, std::format("V1 0x{:08X} ({}): a draw failed", test.game, test.capture));
      continue;
    }
    size_t other_words = 0;
    float farthest = 0;
    for (size_t i = 0; i < world.size() && i < old_capture.size(); ++i) {
      other_words += (world[i] != old_capture[i] ? 1 : 0);
      if (i % 4 != 3) farthest = std::max(farthest, std::abs(std::bit_cast<float>(world[i]) - std::bit_cast<float>(old_capture[i])));
    }
    Check(!world.empty() && world == old_capture && same_rows == rows_compared,
          std::format("V0 0x{:08X} {}: slot 0 as before ({} of {} words off, by {:.1e} at most; {} rows' words)", test.game, test.capture, other_words,
                      world.size(), farthest, rows_compared));
    const Result result = Compare(layout, test.game, outputs, game, kept, frame, weights);
    Check(result.Passed(), std::format("{} 0x{:08X} {}: {}", test.game == 0x758C250B ? "V1r" : "V1", test.game, test.capture, result.Text()));
    if (result.points != 0) {
      const std::string told = std::format("V1n 0x{:08X} {}: {:.4f} deg at most, {} of {} points past 0.01; {:.4f} where the corners leave half their length",
                                           test.game, test.capture, result.inside, result.points_off, result.points, result.inside_clear);
      if (Exact(layout)) {
        Check(result.points_off * 1'000'000 <= result.points, told);
      } else {
        std::printf("INFO %s (packed: V1m's bar)\n", told.c_str());
      }
    }
    if (layout == material::Layout::BLEND) {
      Check(result.next_tile > 0.01, std::format("V1 0x{:08X} control, each tile's UV by the next tile's constants: {:.1e} off", test.game, result.next_tile));
    }
    const auto control = [&](const std::string& name, const Kept& wrong, bool with_lengths) {
      auto& counts = controls.try_emplace(name, std::array<int, 2>{}).first->second;
      ++counts[0];
      if (Compare(layout, test.game, outputs, game, wrong, frame, {}, with_lengths).Passed()) {
        ++counts[1];
        std::printf("  the control '%s' passed on 0x%08X\n", name.c_str(), test.game);
      }
    };
    if (layout == material::Layout::CAMPAIGN_VEGETATION) {
      const auto leaning = WordsOf(StreamOut(vs, streams, MakeFrame(vs, layout, {.camera_height = 60.f}), outputs.entries, {outputs.stride}, corners), 0,
                                   outputs.stride * CORNERS);
      const Result leant = Compare(layout, test.game, outputs, leaning, kept, frame);
      Check(leant.angle > 1.0, std::format("V1 0x{:08X} control, the picture's camera 60 units over the plants: {}", test.game, leant.Text()));
    }
    if (test.game == 0x17ABBE84 || test.game == 0x235B26C7 || test.game == 0x5818842F) {
      const auto leaning = WordsOf(StreamOut(vs, streams, MakeFrame(vs, layout, {.view_down = -0.9f}), outputs.entries, {outputs.stride}, corners), 0,
                                   outputs.stride * CORNERS);
      const Result leant = Compare(layout, test.game, outputs, leaning, kept, frame);
      Check(leant.near_off > 0.1, std::format("V1 0x{:08X} control, the picture's camera looks down: {}", test.game, leant.Text()));
    }
    if (!kept.instance.empty()) {
      Kept wrong = kept;
      std::ranges::rotate(wrong.instance, wrong.instance.begin() + material::INSTANCE_WORDS);
      control("an instance off", wrong, true);
    }
    if (layout == material::Layout::RIGID) {
      Kept wrong = kept;
      std::ranges::rotate(wrong.rows, wrong.rows.begin() + 16);
      control("the rows beside the words an instance off", wrong, true);
      for (size_t i = 0; i < wrong.rows.size(); ++i) wrong.rows[i] = std::bit_cast<uint32_t>(i % 16 < 12 && i % 16 % 5 == 0 ? 1.f : 0.f);
      control("the rows beside the words left out", wrong, true);
    }
    for (const material::Input& input : material::LAYOUT_INPUTS[static_cast<size_t>(layout)]) {
      if (input.encoding != material::Encoding::FLOAT_VECTOR) continue;
      Kept wrong = kept;
      wrong.vertex[input.word + 1] = 0x7FC00000u;
      control("one corner's vector is no number", wrong, true);
    }
    Kept wrong = kept;
    for (size_t corner = 0; corner < CORNERS; ++corner) {
      std::swap(wrong.vertex[corner * material::VERTEX_WORDS], wrong.vertex[(corner * material::VERTEX_WORDS) + 5]);
    }
    control("two words swapped", wrong, true);
    if (std::ranges::any_of(material::LAYOUT_INPUTS[static_cast<size_t>(layout)], KeepsLength)) {
      control("the lengths left out", kept, false);
    }
  }
  // A sail with an emblem draws the whole sail: the sail's captures take its vertices (addon.cpp's scene table), the position
  // within 1e-5 of the game's.
  for (const auto& [game, capture] : {std::pair(0xB2CCA764u, "rt_capture_sail_sm3"), std::pair(0xE9C34FABu, "rt_capture_sail_sm41")}) {
    const auto vs = GameShader(game, "vs");
    Streams streams;
    if (vs.empty() || !MakeStreams(vs, material::Layout::SAIL, VERTICES, INSTANCES, &streams)) {
      Check(false, std::format("V1s 0x{:08X}: no shader or no input layout", game));
      continue;
    }
    const Frame frame = MakeFrame(vs, material::Layout::SAIL);
    GameOutputs outputs;
    ReadOutputs(vs, &outputs);
    const auto truth = WordsOf(StreamOut(vs, streams, frame, outputs.entries, {outputs.stride}, corners), 0, outputs.stride * CORNERS);
    const auto world = WordsOf(StreamOut(AddonShader(capture), streams, frame, {&WORLD_ENTRY, 1}, {16}, corners), 0, 16 * CORNERS);
    const auto place = outputs.places.find({"TEXCOORD", 1});
    double off = (truth.empty() || world.empty() || place == outputs.places.end() ? 1e9 : 0.0);
    float reach = 0;
    for (size_t i = 0; off < 1e9 && i < size_t{CORNERS} * 3; ++i) {
      const float value = std::bit_cast<float>(truth[(i / 3 * outputs.stride / 4) + static_cast<size_t>(place->second[i % 3])]);
      Worst(&off, std::abs(double(value) - std::bit_cast<float>(world[(i / 3 * 4) + (i % 3)])));
      reach = std::max(reach, std::abs(value));
    }
    Check(off <= 1e-5 && reach > 0.5f, std::format("V1s 0x{:08X} {}: the position off by {:.1e} at most, of {:.1f}", game, capture, off, reach));
  }
  for (const auto& [name, counts] : controls) {
    Check(counts[0] != 0 && counts[1] == 0, std::format("V1 control, {}: fails on {} of {} shaders", name, counts[0] - counts[1], counts[0]));
  }
}

// ---------------------------------------------------------------- V1p, V1u

// What places a mesh captured from instance `a` where instance `b` stands: rows b x inverse(rows a) of a rows version's stream
// (16 words an instance), rounded as the acceleration structure keeps it.
static std::array<std::array<double, 4>, 3> PlacementOf(const std::vector<uint32_t>& rows, size_t a, size_t b) {
  const auto row = [&](size_t instance, size_t r, size_t c) { return double(std::bit_cast<float>(rows[(instance * 16) + (r * 4) + c])); };
  std::array<std::array<double, 3>, 3> inverse;
  double determinant = 0;
  for (size_t c = 0; c < 3; ++c) determinant += row(a, 0, c) * ((row(a, 1, (c + 1) % 3) * row(a, 2, (c + 2) % 3)) - (row(a, 1, (c + 2) % 3) * row(a, 2, (c + 1) % 3)));
  for (size_t r = 0; r < 3; ++r) {
    for (size_t c = 0; c < 3; ++c) {
      inverse[c][r] = ((row(a, (r + 1) % 3, (c + 1) % 3) * row(a, (r + 2) % 3, (c + 2) % 3)) - (row(a, (r + 1) % 3, (c + 2) % 3) * row(a, (r + 2) % 3, (c + 1) % 3)))
                      / determinant;
    }
  }
  std::array<std::array<double, 4>, 3> placement;
  for (size_t r = 0; r < 3; ++r) {
    placement[r][3] = row(b, r, 3);
    for (size_t c = 0; c < 3; ++c) {
      const double turn = (row(b, r, 0) * inverse[0][c]) + (row(b, r, 1) * inverse[1][c]) + (row(b, r, 2) * inverse[2][c]);
      placement[r][c] = static_cast<float>(turn);
      placement[r][3] -= turn * row(a, c, 3);
    }
    placement[r][3] = static_cast<float>(placement[r][3]);
  }
  return placement;
}

static void CheckPlaced() {
  constexpr auto PLACED_LAYOUTS = std::to_array<material::Layout>({material::Layout::RIGID, material::Layout::BLEND, material::Layout::BRANCH, material::Layout::LEAF,
                                                                   material::Layout::GRASS, material::Layout::CAMPAIGN_VEGETATION, material::Layout::CAMPAIGN_TREE});
  for (const Case& test : CASES) {
    const material::Layout layout = LayoutOfCapture(test.capture);
    if (std::ranges::find(PLACED_LAYOUTS, layout) == PLACED_LAYOUTS.end() || std::string_view(test.capture).find("cut_out") != std::string_view::npos) continue;
    const auto vs = GameShader(test.game, "vs");
    for (const float uneven : {1.f, MOST_UNEVEN, 4.f}) {
      if (uneven != 1.f && layout == material::Layout::CAMPAIGN_VEGETATION) continue;  // its rows turn round the vertical alone
      Streams streams;
      if (vs.empty() || !MakeStreams(vs, layout, VERTICES, INSTANCES, &streams, Placed{.uneven = uneven})) {
        Check(false, std::format("V1p 0x{:08X}: no shader or no input layout", test.game));
        continue;
      }
      const Frame frame = MakeFrame(vs, layout, {.wind = false});
      GameOutputs outputs;
      ReadOutputs(vs, &outputs);
      const Range1D corners = {VERTICES, INSTANCES, 0, 0};
      const auto game = WordsOf(StreamOut(vs, streams, frame, outputs.entries, {outputs.stride}, corners), 0, outputs.stride * CORNERS);
      const auto kept = WordsOf(StreamOut(AddonShader(std::string(test.capture) + "_values"), streams, frame, Entries(1, 2), {16, 32}, corners), 1, 32 * CORNERS);
      const bool has_values = *test.values_rows != '\0';
      const auto streamed = StreamOut(AddonShader(has_values ? test.values_rows : test.rows), streams, frame, Entries(4, has_values ? 4 : 0),
                                      has_values ? std::vector<UINT>{64, 64} : std::vector<UINT>{64}, {1, INSTANCES, 0, 0});
      const auto rows = WordsOf(streamed, 0, 64 * INSTANCES);
      const auto values = WordsOf(streamed, 1, 64 * INSTANCES);
      if (game.empty() || kept.empty() || rows.empty() || (has_values && values.empty())) {
        Check(false, std::format("V1p 0x{:08X} {}: a draw failed", test.game, test.capture));
        continue;
      }
      double angle = 0;
      double length_off = 0;
      double rows_alone = 0;   // the control: every input turned by the rows and no more
      double unturned = 0;     // the control: instance A's words as they are
      float least_shrink = 1;  // the grass's planted range
      float most_shrink = 0;
      for (const material::Input& input : material::LAYOUT_INPUTS[static_cast<size_t>(layout)]) {
        if (!IsVector(input)) continue;
        const auto place = outputs.places.find({std::string(input.semantic), input.index});
        for (size_t b = 0; b < INSTANCES; ++b) {
          const size_t a = ((b * 7) + 13) % INSTANCES;  // never b
          const auto transform = PlacementOf(rows, a, b);
          const auto value = [&](size_t word) { return double(std::bit_cast<float>(values[(b * material::INSTANCE_WORDS) + word])); };
          for (size_t vertex = 0; vertex < VERTICES; ++vertex) {
            const uint32_t* words = &kept[((a * VERTICES) + vertex) * material::VERTEX_WORDS];
            const auto kept_at = [&](size_t instance) {
              return KeptVector(input, words, has_values ? &values[instance * material::INSTANCE_WORDS] : nullptr, &rows[instance * 16]);
            };
            const Vector v = kept_at(a);
            Vector by_rows = {};
            for (size_t r = 0; r < 3; ++r) by_rows[r] = (transform[r][0] * v[0]) + (transform[r][1] * v[1]) + (transform[r][2] * v[2]);
            const bool placed = input.turn == material::Turn::BY_ROWS || input.turn == material::Turn::GRASS;
            Vector turned = (placed ? by_rows : kept_at(b));
            if (input.turn == material::Turn::GRASS) {
              const double built = std::bit_cast<float>(words[material::GRASS_BUILT_SHRINK]);
              double up = 0;
              for (size_t i = 0; i < 3; ++i) up += value(material::GRASS_INVERSE_UP + i) * by_rows[i];
              for (size_t i = 0; i < 3; ++i) turned[i] += ((built / value(material::GRASS_SHRINK)) - 1.0) * up * value(material::GRASS_UP + i);
              least_shrink = std::min(least_shrink, static_cast<float>(built));
              most_shrink = std::max(most_shrink, static_cast<float>(built));
            }
            Vector truth;
            for (size_t i = 0; i < 3; ++i) {
              truth[i] = std::bit_cast<float>(game[(((b * VERTICES) + vertex) * outputs.stride / 4) + static_cast<size_t>(place->second[i])]);
            }
            Worst(&angle, Angle(turned, truth));
            rows_alone = std::max(rows_alone, Angle(by_rows, truth));
            unturned = std::max(unturned, Angle(v, truth));
            if (KeepsLength(input)) Worst(&length_off, std::abs((Length(turned) / Length(truth)) - 1.0));
          }
        }
      }
      Check(angle <= 0.01 && length_off <= 1e-4,
            std::format("V1p 0x{:08X} {}, {} rows: {:.5f} deg, lengths {:.1e}{}", test.game, test.capture,
                        uneven == 1.f ? "turned" : uneven == MOST_UNEVEN ? "the game's most uneven" : "skewed", angle, length_off,
                        layout == material::Layout::GRASS ? std::format("; the blades' shrink {:.2f} to {:.2f}", least_shrink, most_shrink) : ""));
      Check((layout == material::Layout::GRASS ? rows_alone : unturned) > 1.0,
            std::format("V1p 0x{:08X} control, {}: {:.1f} deg", test.game, layout == material::Layout::GRASS ? "the rows alone" : "not turned",
                        layout == material::Layout::GRASS ? rows_alone : unturned));
    }
  }
}

// V1m: `path` real_corners.py's file.
static void CheckRealCorners(const std::filesystem::path& path) {
  const auto bytes = Load(path);
  uint32_t kinds = 0;
  if (bytes.size() >= 8) std::memcpy(&kinds, bytes.data() + 4, 4);
  // Each kind's captures.
  constexpr std::array<std::array<std::string_view, 5>, 5> CAPTURES = {{
      {"rt_capture_rigid_sm3", "rt_capture_rigid_sm41", "rt_capture_rigid_terrain_blend_sm3", "rt_capture_rigid_blend_sm3", "rt_capture_rigid_blend_wind_sm3"},
      {"rt_capture_unit_sm3"},
      {"rt_capture_unit_4_bones_sm3"},
      {"rt_capture_branch_rest_upright"},
      {"rt_capture_leaf_rest_upright"},
  }};
  Check(kinds == CAPTURES.size(), std::format("V1m {} kinds of vertex in {}", kinds, path.string()));
  if (kinds != CAPTURES.size()) return;
  const auto weights = PointWeights(100);
  const Range1D range = {VERTICES, INSTANCES, 0, 0};
  size_t at = 8;
  for (const auto& captures : CAPTURES) {
    uint32_t triangles = 0;
    std::memcpy(&triangles, bytes.data() + at, 4);
    std::vector<RealCorner> corners(size_t{triangles} * 3);
    std::memcpy(corners.data(), bytes.data() + at + 4, corners.size() * sizeof(RealCorner));
    at += 4 + (corners.size() * sizeof(RealCorner));
    for (const std::string_view capture : captures) {
      if (capture.empty()) continue;
      const Case& test = *std::ranges::find(CASES, capture, &Case::capture);
      const material::Layout layout = LayoutOfCapture(capture);
      const auto vs = GameShader(test.game, "vs");
      GameOutputs outputs;
      ReadOutputs(vs, &outputs);
      const Frame frame = MakeFrame(vs, layout, {.real_bones = true});
      const bool exact = Exact(layout);
      const bool halves = layout == material::Layout::BRANCH || layout == material::Layout::LEAF;
      Result whole;
      Result cut;  // the control
      for (size_t first = 0; first + VERTICES <= corners.size(); first += VERTICES) {
        Streams streams;
        if (!MakeStreams(vs, layout, VERTICES, INSTANCES, &streams, Placed{.corners = std::span(corners).subspan(first, VERTICES)})) break;
        const auto game = WordsOf(StreamOut(vs, streams, frame, outputs.entries, {outputs.stride}, range), 0, outputs.stride * CORNERS);
        const auto rows = StreamOut(AddonShader(test.values_rows), streams, frame, Entries(4, 4), {64, 64}, {1, INSTANCES, 0, 0});
        Kept kept = {.vertex = WordsOf(StreamOut(AddonShader(std::string(capture) + "_values"), streams, frame, Entries(1, 2), {16, 32}, range), 1, 32 * CORNERS),
                     .instance = WordsOf(rows, 1, 64 * INSTANCES),
                     .rows = WordsOf(rows, 0, 64 * INSTANCES)};
        if (game.empty() || kept.vertex.empty() || kept.instance.empty()) break;
        const auto add = [&](Result* sum) {
          const Result result = Compare(layout, test.game, outputs, game, kept, frame, weights);
          sum->points += result.points;
          sum->points_off += result.points_off;
          Worst(&sum->inside, result.inside);
          Worst(&sum->angle, result.angle);
        };
        add(&whole);
        if (!halves) {
          for (size_t word = 0; word < kept.vertex.size(); ++word) {
            if (word % material::VERTEX_WORDS >= 5) kept.vertex[word] &= (exact ? 0xFEFEFEFEu : 0xFFF0FFF0u);
          }
          add(&cut);
        }
      }
      // Every triangle of the file, 64 copies of each, three vectors.
      const size_t expected = size_t{triangles} / (VERTICES / 3) * (CORNERS / 3) * weights.size() * 3;
      const auto share = [](const Result& result) { return 100.0 * static_cast<double>(result.points_off) / static_cast<double>(std::max<size_t>(result.points, 1)); };
      Check(whole.points == expected && (exact ? whole.points_off == 0 : share(whole) <= 0.1),
            std::format("V1m 0x{:08X} {}: {} triangles of the game's meshes, {:.5f} % of {} points past 0.01 deg, {:.4f} at most; at the corners {:.5f}", test.game,
                        capture, triangles, share(whole), whole.points, whole.inside, whole.angle));
      if (!halves) {
        Check(share(cut) > 0.1, std::format("V1m 0x{:08X} control, {}: {:.2f} % of the points past 0.01 deg", test.game, exact ? "7 bits a code" : "12 bits a number", share(cut)));
      }
    }
  }
}

static void CheckStanding() {
  const Range1D corners = {VERTICES, INSTANCES, 0, 0};
  for (const Case& test : CASES) {
    const std::string_view capture = test.capture;
    const bool upright = capture.ends_with("_rest_upright");
    if (!upright && !capture.ends_with("_rest_ground")) continue;
    const material::Layout layout = LayoutOfCapture(capture);
    const auto vs = GameShader(test.game, "vs");
    Streams streams;
    if (vs.empty() || !MakeStreams(vs, layout, VERTICES, INSTANCES, &streams, Placed{.upright = upright})) {
      Check(false, std::format("V1u 0x{:08X}: no shader or no input layout", test.game));
      continue;
    }
    const Frame frame = MakeFrame(vs, layout);
    GameOutputs outputs;
    ReadOutputs(vs, &outputs);
    const auto world = outputs.places.find({"TEXCOORD", 0});
    const auto game = WordsOf(StreamOut(vs, streams, frame, outputs.entries, {outputs.stride}, corners), 0, outputs.stride * CORNERS);
    const auto shape = WordsOf(StreamOut(AddonShader(std::string(capture) + "_values"), streams, frame, Entries(1, 2), {16, 32}, corners), 0, 16 * CORNERS);
    // Metres: the farthest corner of every instance's copy from the game's, placed by a rows version's rows.
    const auto farthest = [&](const char* rows_version) {
      const auto rows = WordsOf(StreamOut(AddonShader(rows_version), streams, frame, Entries(4, 4), {64, 64}, {1, INSTANCES, 0, 0}), 0, 64 * INSTANCES);
      if (game.empty() || shape.empty() || rows.empty() || world == outputs.places.end()) return std::pair(1e9, 0.0);
      std::pair<double, double> off = {0.0, 1e9};  // of all corners; of the instance that is nearest to right
      for (size_t b = 0; b < INSTANCES; ++b) {
        const size_t a = ((b * 7) + 13) % INSTANCES;  // never b
        const auto placement = PlacementOf(rows, a, b);
        double most = 0;
        for (size_t vertex = 0; vertex < VERTICES; ++vertex) {
          Vector apart;
          for (size_t r = 0; r < 3; ++r) {
            apart[r] = placement[r][3] - std::bit_cast<float>(game[(((b * VERTICES) + vertex) * outputs.stride / 4) + static_cast<size_t>(world->second[r])]);
            for (size_t c = 0; c < 3; ++c) apart[r] += placement[r][c] * std::bit_cast<float>(shape[(((a * VERTICES) + vertex) * 4) + c]);
          }
          Worst(&most, Length(apart));
        }
        off = {std::max(off.first, most), std::min(off.second, most)};
      }
      return off;
    };
    const double right = farthest(test.values_rows).first;
    Check(right <= 1e-3, std::format("V1u 0x{:08X} {} placed by {}: {:.6f} m off at most", test.game, test.capture, test.values_rows, right));
    if (upright) {
      const double leaning = farthest("rt_rows_tree_values").second;
      Check(leaning > 0.1 && leaning < 1e9, std::format("V1u 0x{:08X} control, placed by the ground's rows (it leans again): every copy {:.2f} m off or more", test.game, leaning));
    }
  }
}

// ---------------------------------------------------------------- V1f

static void CheckFarTrees() {
  constexpr float CUT = 1.9f;                                // metres from the constants' camera: some of the instances' places (2 m about the origin) are nearer
  constexpr std::array<float, 3> CAMERA = {1.f, -0.75f, 0.5f};  // not the origin, which a camera read from another place of the constants would be
  std::array<float, 20> cut = {};
  std::ranges::copy(CAMERA, cut.begin() + 13);
  cut[17] = CUT;
  const auto cut_constants = MakeBuffer(cut.data(), sizeof(cut), D3D11_BIND_CONSTANT_BUFFER);
  for (const uint32_t game : {0x4D50E1C7u, 0x398BD3DFu, 0xB2585ABAu}) {
    const auto vs = GameShader(game, "vs");
    Streams streams;
    if (vs.empty() || !MakeStreams(vs, material::Layout::BILLBOARD, VERTICES, INSTANCES, &streams)) {
      Check(false, std::format("V1f 0x{:08X}: no shader or no input layout", game));
      continue;
    }
    const auto instances = ReadBack(streams.buffers[1].Get(), streams.strides[1] * INSTANCES);
    const auto number = [&](UINT instance, UINT semantic_index, UINT component) {
      const auto element = std::ranges::find_if(streams.elements, [&](const auto& entry) { return entry.InputSlot == 1 && entry.SemanticIndex == semantic_index; });
      return std::bit_cast<float>(instances[((instance * streams.strides[1]) + element->AlignedByteOffset) / 4 + component]);
    };
    Frame frame = MakeFrame(vs, material::Layout::BILLBOARD);
    for (const bool with_cut : {false, true}) {
      frame.injected = with_cut ? cut_constants : nullptr;
      const auto plain = WordsOf(StreamOut(AddonShader("rt_rows_far_tree"), streams, frame, Entries(4, 0), {64}, {1, INSTANCES, 0, 0}), 0, 64 * INSTANCES);
      const auto made = StreamOut(AddonShader("rt_rows_far_tree_values"), streams, frame, Entries(4, 4), {64, 64}, {1, INSTANCES, 0, 0});
      const auto rows = WordsOf(made, 0, 64 * INSTANCES);
      const auto values = WordsOf(made, 1, 64 * INSTANCES);
      if (plain.empty() || rows.empty() || values.empty()) {
        Check(false, std::format("V1f 0x{:08X}: a draw failed", game));
        continue;
      }
      double off = 0.;
      size_t wrong = 0;
      size_t by_camera = 0;              // whose answer the origin would turn round
      std::array<size_t, 2> count = {};  // left out, placed
      for (UINT instance = 0; instance < INSTANCES; ++instance) {
        const auto word = [&](size_t at) { return std::bit_cast<float>(rows[(instance * 16) + at]); };
        const float x = number(instance, 1, 0);
        const float y = number(instance, 1, 1);
        const float z = number(instance, 1, 2);
        const float share = number(instance, 1, 3);
        const float size = number(instance, 2, 3);
        const double across = std::hypot(number(instance, 2, 0), number(instance, 2, 2));
        const double sine = number(instance, 2, 0) / across;
        const double cosine = number(instance, 2, 2) / across;
        const bool near_camera = std::hypot(x - CAMERA[0], y - CAMERA[1], z - CAMERA[2]) < CUT;
        const bool there = share > 0.f && !(with_cut && near_camera);
        by_camera += near_camera != (std::hypot(x, y, z) < CUT) ? 1 : 0;
        ++count[there ? 1 : 0];
        if (!there) {
          wrong += std::isnan(word(0)) ? 0 : 1;
          continue;
        }
        const std::array<double, 16> right = {size * cosine, 0., size * sine, x, 0., size, 0., y, -size * sine, 0., size * cosine, z, 0., 0., 0., 1.f - share};
        for (size_t at = 0; at < right.size(); ++at) Worst(&off, std::abs(word(at) - right[at]));
        const std::array<double, 4> leaf = {number(instance, 2, 1), 0., number(instance, 3, 0), 0.};
        for (size_t at = 0; at < leaf.size(); ++at) Worst(&off, std::abs(std::bit_cast<float>(values[(instance * 16) + at]) - leaf[at]));
        for (size_t at = 0; at < 12; ++at) wrong += values[(instance * 16) + 4 + at] == rows[(instance * 16) + at] ? 0 : 1;
      }
      Check(plain == rows && wrong == 0 && off <= 1e-5 && count[0] != 0 && count[1] != 0 && by_camera != 0,
            std::format("V1f 0x{:08X}{}: {} placed, {} left out, {} wrong, {:.1e} off at most, both versions {}; {} would answer otherwise from the origin", game,
                        with_cut ? " with a cut" : "", count[1], count[0], wrong, off, plain == rows ? "alike" : "APART", by_camera));
    }
  }
}

// ---------------------------------------------------------------- V1c

// The scene's shaders as addon.cpp lists them, against CASES and the shader files.
static void CheckSceneTable() {
  const auto read = [](const char* name) {
    const auto bytes = Load(tree_root / "src" / "games" / "twattila" / name);
    return std::string(bytes.begin(), bytes.end());
  };
  const std::string text = read("addon.cpp");
  const auto section = [&](const std::string& from) {
    const size_t start = text.find(from);
    return (start == std::string::npos ? std::string() : text.substr(start, text.find("}};", start) - start));
  };
  std::multimap<uint32_t, uint32_t> twins;
  const std::string twin_rows = section("TDD_TWINS = {{");
  const std::regex twin_row(R"(\{\.game = 0x([0-9A-F]{8}), \.twin = 0x([0-9A-F]{8})\})");
  for (std::sregex_iterator match(twin_rows.begin(), twin_rows.end(), twin_row), end; match != end; ++match) {
    twins.emplace(static_cast<uint32_t>(std::stoul((*match)[1], nullptr, 16)), static_cast<uint32_t>(std::stoul((*match)[2], nullptr, 16)));
  }
  // The rocks' depth draw is captured, their material's vertex shader is the case's.
  constexpr std::pair<uint32_t, uint32_t> ROCKS = {0xE03E161C, 0x758C250B};
  const std::string scene_rows = section("auto SCENE_SHADERS");
  const std::regex scene_row(R"(\{\.hash = 0x([0-9A-F]{8}), \.capture_shader = __(\w+)([^{}]*(?:\{[^{}]*\}[^{}]*)*)\})");
  const std::regex cut_out(R"(\.cut_out_shader = __(\w+))");
  const std::regex rest_forms(R"(\.rows_shader = __(\w+), \.upright_rows_shader = __(\w+),\s+\.rest_shaders = \{__(\w+), __(\w+)\})");
  struct Captured {
    uint32_t game = 0;
    std::string capture;
    std::string rows;  // a tree's rest form: the rows it stands by
  };
  std::vector<Captured> captures;
  size_t rows = 0;
  for (std::sregex_iterator match(scene_rows.begin(), scene_rows.end(), scene_row), end; match != end; ++match) {
    ++rows;
    const std::string rest = (*match)[3];
    if (rest.find(".terrain = true") != std::string::npos) continue;
    const auto listed = static_cast<uint32_t>(std::stoul((*match)[1], nullptr, 16));
    std::vector<uint32_t> hashes = {listed == ROCKS.first ? ROCKS.second : listed};
    for (auto [twin, last] = twins.equal_range(listed); twin != last; ++twin) hashes.push_back(twin->second);
    std::smatch found;
    for (const uint32_t hash : hashes) {
      captures.push_back({.game = hash, .capture = (*match)[2]});
      if (std::regex_search(rest, found, cut_out)) captures.push_back({.game = hash, .capture = found[1]});
      if (std::regex_search(rest, found, rest_forms)) {
        captures.push_back({.game = hash, .capture = found[3], .rows = found[1]});
        captures.push_back({.game = hash, .capture = found[4], .rows = found[2]});
      }
    }
  }
  const auto lacking = [&](bool with_cut_outs, bool print) {
    size_t missing = 0;
    for (const auto& [hash, capture, stands_by] : captures) {
      const bool tested = std::ranges::any_of(CASES, [&](const Case& test) {
        return test.game == hash && test.capture == capture && (stands_by.empty() || test.rows == stands_by)
               && (with_cut_outs || capture.find("cut_out") == std::string::npos);
      });
      if (tested && !AddonShader(capture + "_values").empty()) continue;
      ++missing;
      if (print) std::printf("  0x%08X %s: no case or no values version\n", hash, capture.c_str());
    }
    return missing;
  };
  const size_t missing = lacking(true, true);
  const auto rest_captures = std::ranges::count_if(captures, [](const Captured& captured) { return !captured.rows.empty(); });
  Check(rows >= 44 && rest_captures == 12 && missing == 0,
        std::format("V1c {} scene rows, {} captures with TDD's twins, the cut-outs and {} trees' rest forms: {} without a values version or a case", rows,
                    captures.size(), rest_captures, missing));
  Check(lacking(false, false) >= 10, std::format("V1c control, the cases without the cut-outs: {} missing", lacking(false, false)));
}

// ---------------------------------------------------------------- V2

static void CheckBatch() {
  struct Family {
    uint32_t game;
    const char* form;  // of rt_capture_unit_<form>, rt_batch_unit_<form>
    bool four_bones;
  };
  constexpr auto FAMILIES = std::to_array<Family>({
      {0x5F9CD405, "sm3", false},
      {0xA691CFF4, "sm41", false},
      {0xDAC80ECC, "dismember_sm3", false},
      {0xEA1AEB0E, "dismember_sm41", false},
      {0x0ECFE74C, "4_bones_sm3", true},
      {0x372628AB, "4_bones_sm41", true},
      {0xC2AA8FDA, "4_bones_dismember_sm3", true},
      {0x31B66A15, "4_bones_dismember_sm41", true},
  });
  constexpr std::array<Range1D, 3> DRAWS = {{{96, 33, 0, 0}, {41, 1, 96, 33}, {55, 30, 137, 34}}};
  for (const Family& family : FAMILIES) {
    const auto vs = GameShader(family.game, "vs");
    Streams streams;
    if (vs.empty() || !MakeStreams(vs, material::Layout::UNIT, VERTICES, INSTANCES, &streams)) {
      Check(false, std::format("V2 0x{:08X}: no shader", family.game));
      continue;
    }
    const Frame frame = MakeFrame(vs, material::Layout::UNIT);
    const std::string bones = (family.four_bones ? "rt_batch_unit_4_bones" : "rt_batch_unit");
    const UINT texels = (family.four_bones ? 3 : 2);
    // The meshes and rows of all three draws one after another, as the flush's buffers hold them, a mesh of another vertex
    // size before them (4 texels: rt_batch_meshes' offsets are then no multiple of this one's).
    constexpr UINT TEXELS_BEFORE = 4;
    constexpr UINT VERTICES_BEFORE = 7;
    std::vector<uint32_t> mesh(TEXELS_BEFORE * 4);
    std::vector<uint32_t> mesh_values(VERTICES_BEFORE * 12);
    std::vector<uint32_t> rows;
    std::vector<uint32_t> expected;
    std::vector<uint32_t> expected_world;
    std::vector<std::array<uint32_t, 4>> table;
    UINT vertices = 0;
    UINT instances = 0;
    UINT place = 0;
    UINT groups = 0;
    const auto append = [](std::vector<uint32_t>* to, const std::vector<uint32_t>& from) { to->insert(to->end(), from.begin(), from.end()); };
    std::vector<D3D11_SO_DECLARATION_ENTRY> mesh_entries;
    for (UINT texel = 0; texel < texels; ++texel) mesh_entries.push_back({0, "TEXCOORD", texel, 0, 4, 0});
    for (UINT texel = 0; texel < 3; ++texel) mesh_entries.push_back({0, "RT_MESH", texel, 0, 4, 1});
    for (const Range1D& draw : DRAWS) {
      const UINT count = draw.vertices * draw.instances;
      const auto capture = StreamOut(AddonShader("rt_capture_unit_" + std::string(family.form) + "_values"), streams, frame, Entries(1, 2), {16, 32}, draw);
      append(&expected_world, WordsOf(capture, 0, 16 * count));
      append(&expected, WordsOf(capture, 1, 32 * count));
      const auto meshes = StreamOut(AddonShader(bones + "_mesh_values"), streams, frame, mesh_entries, {texels * 16, 48},
                                    {draw.vertices, 1, draw.first_vertex, draw.first_instance});
      append(&mesh, WordsOf(meshes, 0, texels * 16 * draw.vertices));
      append(&mesh_values, WordsOf(meshes, 1, 48 * draw.vertices));
      append(&rows, WordsOf(StreamOut(AddonShader(bones + "_rows_values"), streams, frame, Entries(4, 4), {64, 64},
                                      {1, draw.instances, draw.first_vertex, draw.first_instance}), 0, 64 * draw.instances));
      table.push_back({TEXELS_BEFORE + (vertices * texels), draw.vertices, instances, draw.instances});
      table.push_back({place, groups, 0, VERTICES_BEFORE + vertices});
      vertices += draw.vertices;
      instances += draw.instances;
      place += count;
      groups += (count + 63) / 64;
    }
    const auto view = [](const std::vector<uint32_t>& data, DXGI_FORMAT format) {
      ComPtr<ID3D11ShaderResourceView> made;
      const auto buffer = MakeBuffer(data.data(), static_cast<UINT>(data.size() * 4), D3D11_BIND_SHADER_RESOURCE);
      D3D11_SHADER_RESOURCE_VIEW_DESC desc = {format, D3D11_SRV_DIMENSION_BUFFER};
      desc.Buffer.NumElements = static_cast<UINT>(data.size() / 4);
      if (buffer) device->CreateShaderResourceView(buffer.Get(), &desc, made.GetAddressOf());
      return made;
    };
    std::vector<uint32_t> table_words;
    for (const auto& row : table) table_words.insert(table_words.end(), row.begin(), row.end());
    const std::array<ComPtr<ID3D11ShaderResourceView>, 5> views = {view(mesh, DXGI_FORMAT_R32G32B32A32_FLOAT), view(rows, DXGI_FORMAT_R32G32B32A32_FLOAT),
                                                                   view(table_words, DXGI_FORMAT_R32G32B32A32_UINT),
                                                                   view(mesh_values, DXGI_FORMAT_R32G32B32A32_FLOAT)};
    std::array<ComPtr<ID3D11Buffer>, 2> results;
    std::array<ComPtr<ID3D11UnorderedAccessView>, 2> result_views;
    for (UINT slot = 0; slot < 2; ++slot) {
      results[slot] = MakeBuffer(nullptr, place * (slot == 0 ? 16u : 32u), D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS);
      D3D11_UNORDERED_ACCESS_VIEW_DESC desc = {DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER};
      desc.Buffer = {0, place * (slot == 0 ? 4u : 8u), D3D11_BUFFER_UAV_FLAG_RAW};
      device->CreateUnorderedAccessView(results[slot].Get(), &desc, result_views[slot].GetAddressOf());
    }
    const auto& code = AddonShader("rt_batch_unit_" + std::string(family.form) + "_values");
    ComPtr<ID3D11ComputeShader> compute;
    if (code.empty() || FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, compute.GetAddressOf()))) {
      Check(false, std::format("V2 0x{:08X}: no compute shader", family.game));
      continue;
    }
    const std::array<uint32_t, 4> run = {0, static_cast<uint32_t>(DRAWS.size()), groups, std::bit_cast<uint32_t>(float(ANIMATION_WIDTH))};
    const auto run_buffer = MakeBuffer(run.data(), 16, D3D11_BIND_CONSTANT_BUFFER);
    context->CSSetShader(compute.Get(), nullptr, 0);
    context->CSSetConstantBuffers(2, 1, frame.constants[2].GetAddressOf());
    context->CSSetConstantBuffers(3, 1, run_buffer.GetAddressOf());
    context->CSSetShaderResources(0, 1, frame.views[0].GetAddressOf());
    for (UINT slot = 0; slot < 4; ++slot) context->CSSetShaderResources(2 + slot, 1, views[slot].GetAddressOf());
    const std::array<ID3D11UnorderedAccessView*, 2> targets = {result_views[0].Get(), result_views[1].Get()};
    context->CSSetUnorderedAccessViews(0, 2, targets.data(), nullptr);
    context->Dispatch(groups, 1, 1);
    constexpr std::array<ID3D11UnorderedAccessView*, 2> NONE = {};
    context->CSSetUnorderedAccessViews(0, 2, NONE.data(), nullptr);
    const auto world = ReadBack(results[0].Get(), place * 16);
    const auto words = ReadBack(results[1].Get(), place * 32);
    size_t off = (words.size() == expected.size() ? 0 : expected.size());
    size_t swapped_off = off;
    for (size_t i = 0; off != expected.size() && i < words.size(); ++i) {
      off += (words[i] != expected[i] ? 1 : 0);
      swapped_off += (words[i ^ 1] != expected[i] ? 1 : 0);
    }
    Check(off == 0 && world == expected_world,
          std::format("V2 0x{:08X} rt_batch_unit_{}_values: {} of {} words off, positions {}", family.game, family.form, off, expected.size(),
                      world == expected_world ? "the same" : "OFF"));
    Check(swapped_off != 0, std::format("V2 control, two words swapped: {} off", swapped_off));
  }
}

// ---------------------------------------------------------------- V3

static void CheckInputs() {
  // The inputs of `inputs` that the writers' code reads and the table lacks (rows an input drops: `dropped`).
  std::set<const LeftOut*> left_out;
  const auto lacking = [&](size_t dropped_layout, size_t dropped, size_t* components, size_t* writers, std::string* names) {
    size_t missing = 0;
    for (const auto& [hash, family] : material::WRITERS) {
      const material::Layout layout = material::LayoutOf(family);
      if (layout == material::Layout::NONE) continue;
      ++*writers;
      for (const auto& input : Signature(GameShader(hash, "ps"), true)) {
        // The rasterizer's own: the pixel's place, which side.
        if (input.system != D3D_NAME_UNDEFINED) continue;
        for (UINT component = 0; component < 4; ++component) {
          if ((input.read_mask >> component & 1) == 0) continue;
          ++*components;
          const auto& table = material::LAYOUT_INPUTS[static_cast<size_t>(layout)];
          bool known = false;
          for (size_t i = 0; i < table.size(); ++i) {
            if (static_cast<size_t>(layout) == dropped_layout && i == dropped) continue;
            known |= table[i].semantic == input.semantic && table[i].index == input.index && component >= table[i].first
                     && component < table[i].first + size_t{table[i].count};
          }
          for (const LeftOut& out : LEFT_OUT) {
            if (out.family != family || out.semantic != input.semantic || out.index != input.index || out.component != component) continue;
            known = true;
            left_out.insert(&out);
          }
          if (!known) {
            ++missing;
            if (names != nullptr && names->size() < 400) *names += std::format(" 0x{:08X}:{}{}.{}", hash, input.semantic, input.index, "xyzw"[component]);
          }
        }
      }
    }
    return missing;
  };
  size_t components = 0;
  size_t writers = 0;
  std::string names;
  const size_t missing = lacking(~size_t{0}, 0, &components, &writers, &names);
  Check(missing == 0 && writers != 0 && left_out.size() == LEFT_OUT.size(),
        std::format("V3 {} components the code of {} writers reads: {} not in their layout's table{}; {} of the {} left out by name are read", components,
                    writers, missing, names, left_out.size(), LEFT_OUT.size()));
  for (const material::Layout layout : {material::Layout::RIGID, material::Layout::UNIT, material::Layout::LEAF}) {
    size_t unused = 0;
    const size_t dropped = lacking(static_cast<size_t>(layout), 0, &unused, &unused, nullptr);
    Check(dropped != 0, std::format("V3 control, layout {}'s first input dropped: {} lacking", static_cast<int>(layout), dropped));
  }
}

// ---------------------------------------------------------------- V4

// D3D12 on the D3D11 device's adapter: what it reads of the buffers and textures D3D11 shares.
class Reader12 {
 public:
  bool Make() {
    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> adapter;
    constexpr D3D12_COMMAND_QUEUE_DESC QUEUE = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (FAILED(device.As(&dxgi_device)) || FAILED(dxgi_device->GetAdapter(adapter.GetAddressOf()))
        || FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device_.GetAddressOf())))
        || FAILED(device_->CreateCommandQueue(&QUEUE, IID_PPV_ARGS(queue_.GetAddressOf())))
        || FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator_.GetAddressOf())))
        || FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(list_.GetAddressOf())))
        || FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence_.GetAddressOf())))) {
      return false;
    }
    return SUCCEEDED(list_->Close());
  }

  HRESULT Open(HANDLE handle, ComPtr<ID3D12Resource>* resource) { return device_->OpenSharedHandle(handle, IID_PPV_ARGS(resource->GetAddressOf())); }

  // `bytes` of a buffer from its start; of a texture (`width` texels of 16 bytes a row) from the start of `first_row`.
  std::vector<uint32_t> Read(ID3D12Resource* resource, uint64_t bytes, UINT width = 0, UINT first_row = 0) {
    std::vector<uint32_t> words(bytes / 4);
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK, .CreationNodeMask = 1, .VisibleNodeMask = 1};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                      .Width = bytes,
                                      .Height = 1,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .SampleDesc = {1, 0},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12Resource> readback;
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                IID_PPV_ARGS(readback.GetAddressOf())))) {
      return {};
    }
    allocator_->Reset();
    list_->Reset(allocator_.Get(), nullptr);
    if (width == 0) {
      list_->CopyBufferRegion(readback.Get(), 0, resource, 0, bytes);
    } else {
      const UINT rows = static_cast<UINT>(bytes / 16 / width);
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = resource, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
      const D3D12_TEXTURE_COPY_LOCATION to = {
          .pResource = readback.Get(),
          .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
          .PlacedFootprint = {.Offset = 0, .Footprint = {DXGI_FORMAT_R32G32B32A32_UINT, width, rows, 1, width * 16}}};
      const D3D12_BOX box = {0, first_row, 0, width, first_row + rows, 1};
      list_->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
    }
    list_->Close();
    ID3D12CommandList* lists[] = {list_.Get()};
    tw_test::EndIfAsked();
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), ++fence_value_);
    if (fence_->GetCompletedValue() < fence_value_) fence_->SetEventOnCompletion(fence_value_, nullptr);
    void* mapped = nullptr;
    if (FAILED(readback->Map(0, nullptr, &mapped))) return {};
    std::memcpy(words.data(), mapped, words.size() * 4);
    readback->Unmap(0, nullptr);
    return words;
  }

 private:
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  uint64_t fence_value_ = 0;
};

// The CPU waits until D3D11 has done all it was given (D3D12 reads after).
static void WaitForD3D11() {
  constexpr D3D11_QUERY_DESC DESC = {D3D11_QUERY_EVENT, 0};
  ComPtr<ID3D11Query> query;
  device->CreateQuery(&DESC, query.GetAddressOf());
  context->End(query.Get());
  context->Flush();
  while (context->GetData(query.Get(), nullptr, 0, 0) == S_FALSE) SwitchToThread();
}

struct Survived {
  size_t words = 0;
  size_t off = 0;
  size_t nans = 0;
  size_t signalling = 0;

  void Add(const std::vector<uint32_t>& truth, std::span<const uint32_t> read) {
    words += truth.size();
    for (size_t i = 0; i < truth.size(); ++i) {
      off += (i >= read.size() || read[i] != truth[i] ? 1 : 0);
      const bool nan = (truth[i] & 0x7FFFFFFFu) > 0x7F800000u;
      nans += (nan ? 1 : 0);
      signalling += (nan && (truth[i] & 0x00400000u) == 0 ? 1 : 0);
    }
  }
  void Report(const std::string& way) const {
    Check(off == 0 && nans != 0 && signalling != 0,
          std::format("V4 {} words {} into D3D12, {} of them NaNs ({} signalling): {} off", words, way, nans, signalling, off));
  }
};

static void CheckCarrier() {
  Reader12 reader;
  if (!reader.Make()) return Check(false, "V4 no D3D12 device on the adapter");
  // Planted words, every kind of NaN, infinities, denormals and -0 among them, streamed out by a vertex shader as the values
  // versions stream theirs: a buffer of points of 8 words.
  std::vector<uint32_t> planted = {0x7FC00000u, 0xFFC00000u, 0x7F800001u, 0xFF800001u, 0x7FBFFFFFu, 0xFFFFFFFFu, 0x7F800000u, 0xFF800000u,
                                   0x00000001u, 0x807FFFFFu, 0x80000000u, 0x7FFFFFFFu};
  while (planted.size() < 4096) planted.push_back((rng() & 0x807FFFFFu) | 0x7F800000u);
  constexpr UINT PLANTED_POINTS = 4096 / 8;
  constexpr std::string_view SOURCE = R"(
Buffer<uint4> words : register(t0);
cbuffer form : register(b0) { uint clamped; }
void main(uint id : SV_VertexID, out float4 world : TEXCOORD0, out uint4 low : RT_VALUES0, out uint4 high : RT_VALUES1)
{
  world = 1.f;
  low = words[id * 2];
  high = words[(id * 2) + 1];
  if (clamped != 0) {
    low = asuint(round(saturate(asfloat(low)) * 255.f) / 255.f);
    high = asuint(round(saturate(asfloat(high)) * 255.f) / 255.f);
  }
}
)";
  const auto planter = Compile({reinterpret_cast<const uint8_t*>(SOURCE.data()), SOURCE.size()}, tree_root, "vs_4_0");
  const auto planted_buffer = MakeBuffer(planted.data(), static_cast<UINT>(planted.size() * 4), D3D11_BIND_SHADER_RESOURCE);
  D3D11_SHADER_RESOURCE_VIEW_DESC words_desc = {DXGI_FORMAT_R32G32B32A32_UINT, D3D11_SRV_DIMENSION_BUFFER};
  words_desc.Buffer.NumElements = static_cast<UINT>(planted.size() / 4);
  Frame plant_frame;
  device->CreateShaderResourceView(planted_buffer.Get(), &words_desc, plant_frame.views[0].GetAddressOf());

  const auto vs = GameShader(0x347F3DD9, "vs");
  Streams streams;
  if (vs.empty() || planter.empty() || !MakeStreams(vs, material::Layout::RIGID, VERTICES, INSTANCES, &streams)) return Check(false, "V4 no shader");
  const Frame frame = MakeFrame(vs, material::Layout::RIGID);
  // The rays' form: the second stream-output slot into a buffer shared by an old-kind handle (D3D11 refuses every NT one for a
  // buffer), which D3D12 opens.
  for (const uint32_t clamped : {0u, 1u}) {
    const std::array<uint32_t, 4> form = {clamped};
    plant_frame.constants[0] = MakeBuffer(form.data(), 16, D3D11_BIND_CONSTANT_BUFFER);
    Survived survived;
    for (const bool plant : {false, true}) {
      if (!plant && clamped != 0) continue;
      const UINT bytes = (plant ? static_cast<UINT>(planted.size() * 4) : 32 * CORNERS);
      const auto made = (plant ? StreamOut(planter, {}, plant_frame, Entries(1, 2), {16, 32}, {PLANTED_POINTS, 1, 0, 0}, D3D11_BIND_SHADER_RESOURCE, D3D11_RESOURCE_MISC_SHARED)
                               : StreamOut(AddonShader("rt_capture_rigid_sm3_values"), streams, frame, Entries(1, 2), {16, 32}, {VERTICES, INSTANCES, 0, 0},
                                           D3D11_BIND_SHADER_RESOURCE, D3D11_RESOURCE_MISC_SHARED));
      ComPtr<IDXGIResource> shared;
      HANDLE handle = nullptr;
      ComPtr<ID3D12Resource> opened;
      if (made.size() < 2 || !made[1] || FAILED(made[1].As(&shared)) || FAILED(shared->GetSharedHandle(&handle)) || FAILED(reader.Open(handle, &opened))) {
        return Check(false, "V4 no shared stream-output buffer, or D3D12 does not open it");
      }
      WaitForD3D11();
      survived.Add(plant ? planted : ReadBack(made[1].Get(), bytes), reader.Read(opened.Get(), bytes));
    }
    if (clamped == 0) {
      survived.Report("streamed into a shared buffer and");
    } else {
      Check(survived.off != 0, std::format("V4 control, through a colour's clamp to 8 bits: {} off", survived.off));
    }
  }
  // The design's first form, kept as a second case: a copy pass into a texture shared by an NT handle.
  constexpr UINT WIDTH = 16384;
  constexpr UINT HEIGHT = 4096;
  const D3D11_TEXTURE2D_DESC desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R32G32B32A32_UINT, {1, 0}, D3D11_USAGE_DEFAULT,
                                     D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE, 0,
                                     D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE};
  constexpr std::string_view COPY = R"(
Buffer<uint4> words : register(t0);
RWTexture2D<uint4> carrier : register(u0);
[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
  const uint texel = ((16384 * 4096) - 1024) + id.x;
  carrier[uint2(texel % 16384, texel / 16384)] = words[id.x];
}
)";
  const auto code = Compile({reinterpret_cast<const uint8_t*>(COPY.data()), COPY.size()}, tree_root, "cs_5_0");
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11UnorderedAccessView> target;
  ComPtr<IDXGIResource1> shared;
  ComPtr<ID3D11ComputeShader> copy;
  ComPtr<ID3D12Resource> opened;
  HANDLE handle = nullptr;
  if (code.empty() || FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, copy.GetAddressOf()))
      || FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(texture.Get(), nullptr, target.GetAddressOf())) || FAILED(texture.As(&shared))
      || FAILED(shared->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &handle)) || FAILED(reader.Open(handle, &opened))) {
    return Check(false, "V4 no shared texture, or D3D12 does not open it");
  }
  CloseHandle(handle);
  context->CSSetShader(copy.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, plant_frame.views[0].GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, target.GetAddressOf(), nullptr);
  context->Dispatch(1024 / 64, 1, 1);
  constexpr std::array<ID3D11UnorderedAccessView*, 1> NONE = {};
  context->CSSetUnorderedAccessViews(0, 1, NONE.data(), nullptr);
  WaitForD3D11();
  const auto row = reader.Read(opened.Get(), WIDTH * 16, WIDTH, HEIGHT - 1);
  Survived survived;
  survived.Add(planted, row.empty() ? std::span<const uint32_t>() : std::span(row).last(planted.size()));
  survived.Report("through a copy pass and a shared texture");
}

static void CheckCards() {
  constexpr size_t MEN = 4096;
  constexpr double PI = 3.14159265358979323846;
  // The game's four corners of a card: which is the left one, which the upper (POSITION2.xy).
  constexpr std::array<std::array<float, 2>, 4> CARD_CORNERS = {{{1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}, {0.f, 0.f}}};
  struct Man {
    double turn;    // from which side the sun sees him, in pictures
    double deeper;  // 0 where the two pictures are of one kind
    double half_width;
    std::array<float, 3> place;
    float half_height;
    std::array<float, 2> cell;
    std::array<std::array<double, 2>, 2> uv;  // A's and C's
  };
  const std::array<double, 2> toward_sun = {SUN[0] / std::hypot(SUN[0], SUN[2]), SUN[2] / std::hypot(SUN[0], SUN[2])};
  std::vector<Man> men(MEN);
  std::vector<float> vertices;
  for (Man& man : men) {
    float facing = 0.f;
    do {
      facing = Range(-3.14f, 3.14f);
      const double turns = ((std::atan2(toward_sun[0], toward_sun[1]) - facing) / (2.0 * PI)) + 0.0625;
      man.turn = 8.0 * (turns - std::floor(turns));
    } while (std::abs(man.turn - std::round(man.turn)) < 0.01);
    const auto sunlit = static_cast<int>(man.turn);
    const auto drawn = static_cast<int>(rng() % 8u);
    const double deep = (rng() % 3u == 0) ? 0.165 : 0.0;
    const double mean = Range(0.3f, 2.4f);
    const auto width = [&](int picture) { return mean * ((picture % 2 == 1) ? std::sqrt(2.0) : (picture % 4 == 2) ? 1.0 + deep : 1.0 - deep); };
    const auto kind = [](int picture) { return (picture % 2 == 1) ? 1 : (picture % 4); };
    man.deeper = (kind(drawn) != kind(sunlit)) ? deep : 0.0;
    man.half_width = width(sunlit);
    man.half_height = Range(0.8f, 3.f);
    man.place = {Range(-900.f, 900.f), Range(-50.f, 50.f), Range(-900.f, 900.f)};
    man.cell = {1.f / static_cast<float>(16u << (rng() % 3u)), 1.f / 32.f};
    const auto frame = static_cast<float>(rng() % 4u);
    const float first_u = static_cast<float>(1u + (rng() % static_cast<uint32_t>(1.f / man.cell[0]))) * man.cell[0];
    const float first_v = static_cast<float>(20u + (rng() % 11u)) * man.cell[1];
    double right = first_u - ((sunlit + (frame * 8.0)) * man.cell[0]);
    double rows = 0.0;
    for (; right < man.cell[0] * 0.5; right += 1.0) rows += 1.0;  // on over the atlas' edge
    const double high = first_v - (rows * man.cell[1]);
    man.uv = {{{right - (0.98 * man.cell[0]), high + man.cell[1]}, {right, high + (0.01 * man.cell[1])}}};
    for (const auto& [left, upper] : CARD_CORNERS) {
      const float side = (left > 0.5f) ? -1.f : 1.f;
      const std::array<float, 26> vertex = {man.place[0], man.place[1], man.place[2], static_cast<float>(drawn), first_u, first_v, facing, frame,
                                            left, upper, side * static_cast<float>(width(drawn)), 0.f,
                                            side * static_cast<float>(man.half_width), 0.f, 0.f, (upper > 0.5f) ? man.half_height : -man.half_height,
                                            0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, man.cell[0], man.cell[1]};
      vertices.insert(vertices.end(), vertex.begin(), vertex.end());
    }
  }
  const auto folder = tree_root / "src" / "games" / "twattila";
  const auto loaded = Load(folder / "rt_capture_imposter.vs_4_0.hlsl");
  const std::string source(loaded.begin(), loaded.end());
  Streams streams;
  for (const auto& [semantic, index, format] : {std::tuple{"POSITION", 0u, DXGI_FORMAT_R32G32B32A32_FLOAT}, std::tuple{"POSITION", 1u, DXGI_FORMAT_R32G32B32A32_FLOAT},
                                                std::tuple{"POSITION", 2u, DXGI_FORMAT_R32G32B32A32_FLOAT}, std::tuple{"TEXCOORD", 0u, DXGI_FORMAT_R32G32B32A32_FLOAT},
                                                std::tuple{"TEXCOORD", 1u, DXGI_FORMAT_R32G32B32A32_FLOAT}, std::tuple{"TEXCOORD", 2u, DXGI_FORMAT_R32G32B32A32_FLOAT},
                                                std::tuple{"TEXCOORD", 3u, DXGI_FORMAT_R32G32_FLOAT}}) {
    streams.elements.push_back({semantic, index, format, 0, streams.strides[0], D3D11_INPUT_PER_VERTEX_DATA, 0});
    streams.strides[0] += (format == DXGI_FORMAT_R32G32_FLOAT) ? 8u : 16u;
  }
  streams.buffers[0] = MakeBuffer(vertices.data(), static_cast<UINT>(vertices.size() * 4), D3D11_BIND_VERTEX_BUFFER);
  Frame frame;
  frame.views[0] = MakeView({SUN[0], SUN[1], SUN[2], 0.f}, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 16);
  // The men with a corner out of place, a wrong UV, a wrong size, a wrong turn, a wrong depth.
  const auto wrong = [&](const std::string& text) {
    std::array<size_t, 5> off = {MEN, MEN, MEN, MEN, MEN};
    const auto code = Compile({reinterpret_cast<const uint8_t*>(text.data()), text.size()}, folder, "vs_4_0");
    streams.input_layout.Reset();
    if (code.empty() || FAILED(device->CreateInputLayout(streams.elements.data(), static_cast<UINT>(streams.elements.size()), code.data(), code.size(), streams.input_layout.GetAddressOf()))) return off;
    constexpr UINT POINTS = MEN * 4;
    const auto words = WordsOf(StreamOut(code, streams, frame, {&WORLD_ENTRY, 1}, {16}, {POINTS, 1, 0, 0}), 0, 16 * POINTS);
    if (words.size() != MEN * 16) return off;
    off = {};
    for (size_t index = 0; index < MEN; ++index) {
      const Man& man = men[index];
      const uint32_t* corners = &words[index * 16];
      double farthest = 0.0;
      for (size_t corner = 0; corner < 4; ++corner) {
        const double side = (CARD_CORNERS[corner][0] > 0.5f) ? -man.half_width : man.half_width;
        const std::array<double, 3> place = {man.place[0] - (toward_sun[1] * side), man.place[1] + ((CARD_CORNERS[corner][1] > 0.5f) ? man.half_height : -man.half_height),
                                             man.place[2] + (toward_sun[0] * side)};
        for (size_t axis = 0; axis < 3; ++axis) farthest = std::max(farthest, std::abs(std::bit_cast<float>(corners[(corner * 4) + axis]) - place[axis]));
      }
      off[0] += (farthest <= 5e-4) ? 0u : 1u;
      const uint32_t size = corners[(1 * 4) + 3];
      const uint32_t stands = corners[(3 * 4) + 3];
      bool same = true;
      for (const size_t corner : {0u, 1u}) {  // A, C
        for (size_t axis = 0; axis < 2; ++axis) {
          const double wanted = man.uv[corner][axis];
          same = same && std::abs(HalfOf(corners[(corner * 8) + 3], axis) - wanted) <= (0.505 * std::exp2(std::floor(std::log2(wanted)) - 10.0)) + 2e-7;
        }
      }
      off[1] += same ? 0u : 1u;
      off[2] += (HalfOf(size, 0) == man.cell[0] && HalfOf(size, 1) == man.cell[1]) ? 0u : 1u;
      off[3] += ((stands >> 29) == 1u && std::abs(static_cast<double>((stands >> 16) & 0x1FFFu) + 0.5 - (man.turn * 1024.0)) <= 1.0) ? 0u : 1u;
      off[4] += (std::abs(HalfOf(stands, 0) - man.deeper) <= 0.002) ? 0u : 1u;
    }
    return off;
  };
  const auto told = [&](const std::array<size_t, 5>& off) {
    return std::format("corners off {}, UVs {}, a picture's size {}, the turn {}, the depth {}, of {} men", off[0], off[1], off[2], off[3], off[4], MEN);
  };
  const auto shipped = wrong(source);
  Check(shipped == std::array<size_t, 5>{}, "V5 the flat soldiers' cards: " + told(shipped));
  struct Planted {
    const char* name;
    std::string from;
    std::string to;
    size_t row;  // of the five
  };
  for (const auto& [name, from, to, row] : {Planted{"the camera's width", "right * v3.x + v0.xyz", "right * v2.z + v0.xyz", 0}, Planted{"the camera's picture", "-floor(turn) * v6.x", "-v0.w * v6.x", 1},
                                            Planted{"the depth's sign", "(drawn_half - sunlit_half) /", "(sunlit_half - drawn_half) /", 4}}) {
    const size_t at = source.find(from);
    if (at == std::string::npos) {
      Check(false, std::format("V5 PLANTED {}: its text is not in the shader", name));
      continue;
    }
    std::string text = source;
    const auto off = wrong(text.replace(at, from.size(), to));
    Check(off[row] > MEN / 10 && off[row] < MEN, std::format("V5 PLANTED {} is found: {}", name, told(off)));
  }
}

int main(int argc, char** argv) {
  if (argc < 6) {
    std::printf("tests.exe <tree root> <packs> <census_places.py's file> <dump> <real_corners.py's file> [parts]\n");
    return 2;
  }
  tree_root = argv[1];
  packs_root = argv[2];
  dump_root = argv[4];
  const std::string parts = (argc > 6 ? argv[6] : "RV");
  renodx_test::PartNames(parts, {"R", "V"});
  if (parts.find('R') != std::string::npos) {
    CheckRoles(argv[3]);
    CheckBlended();
    CheckInputs();
    CheckSceneTable();
  }
  if (parts.find('V') != std::string::npos) {
    const auto adapter = tw_test::Adapter();
    constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
    if (!adapter
        || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                    context.GetAddressOf()))) {
      std::printf("FAIL no device\n");
      return 1;
    }
    CheckValues();
    CheckPlaced();
    CheckStanding();
    CheckFarTrees();
    CheckRealCorners(argv[5]);
    CheckBatch();
    CheckCards();
    CheckCarrier();
  }
  std::printf("%s: %d failed; peak %.2f GB\n", failures == 0 ? "ALL PASS" : "FAILED", failures, tw_test::PrivateGb(true));
  return failures == 0 ? 0 : 1;
}
