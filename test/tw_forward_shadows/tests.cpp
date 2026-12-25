// G1 (d_g1_forward_shadow_1218.md, the Opus check R-2129): screen_space_shadows' Patch on the game's bytes, CPU only.
// W0 (SH-3): every Patch input of every add-on that patches with it (each one's LIGHT_BOUNCE_DRAWS sun list and its
// forward lists: SHADOW_READER_SHADERS in the other add-ons' addon.cpp, Attila's FORWARD_SHADOW_READERS (end site) and
// PARTICLE_SHADOW_READERS in rt_scene.hpp; Shogun 2 has its own patch: none), each from its game's
// dump, with that add-on's arguments (sun_colour_register, PatchForwardShadows's declare_position). `golden` writes each
// row's output (empty or its size and FNV-1a 64) from the tree before S2 (run.ps1 -Golden <commit>); `check` holds every
// row to it with S2's parameter off (0 rows differ), then with the arguments the add-ons pass (Attila 64's forward list
// forward_shadows.hpp's: BATTLE_WATER at the shadow's end, CAMPAIGN_SEA on the whole of the sun's light): exactly those 11, Warhammer's
// 12 and Warhammer II's 32 waters at the shadow's end, every game's shadows-off sun builds and Attila's 20 skins on the whole light
// (SunDraw::whole_light) change, no other row. Must fail: Thrones' C9FBACCB with Attila's parameter on differs from its golden row.
// `draw` (S2 on Attila's readers, design rev 2.3.1's two loaded sets: VANILLA, and the TDD set as the game loads it with
// TDD; site_rows.tsv, gen_forward_census.py's join of the design lane's site lists with the census: each reader's bytes,
// site and whether it loads with TDD):
// - Site (CPU, every reader of forward_census_rows.h): S2's site is site_flow.py's (the same instruction and component),
//   the taint proof's site (atlas-derived, cut clean there); a census reader with no site row fails (no site proof), as
//   does a site row that is no census reader of its set or loaded set.
// - On the card, the game's bytes on three frames (each bar holds on each; each control and must-fail fires on one at least):
//   SMOOTH (one triangle over the view, its inputs linear along it), VARIED (a quad a pixel, each input hashed per pixel
//   with a slope: the shaders' discard tests, the sun's side of the normal and the water's depth gate met apart, some
//   pixels all at once; its constants from another seed, a partial fog) and VARIED LDR (the same, g_hdr_on = 0); on a row
//   whose controls the three leave blind GLINT (flat textures, the camera on the sun's mirror) and RESEED (VARIED LDR on
//   a third seed) too; then on every row CAPTURED (a battle frame's own camera, shadow map and lighting constants) and,
//   where that leaves a control blind, CAPTURED GLINT: the same bars, W3 and its controls relative to the value past 1 (the
//   captured sun is 12500), their must-fails counted apart ("Captured constants"). Each with an atlas of +1e30 (lit) / -1e30 (shadowed) / both in a checker (half; the fetch4
//   build's in all four channels), t49 = 1 - v, the camera's clip rectangle open, the screen size the target's, the sun
//   shining down (unit length). The OIT rows (no render target) by their node words: each pixel's list (its fragments'
//   colour and depth words as a set; or its head: empty, past the budget) or, AOIT, its per-pixel words and the counter
//   buffer's elements as a set (the allocation order is not fixed); equal means bit for bit.
//   W1 (t49 and t50 unbound: equal to the unpatched shader on the three atlases, 0 values differ; must fail: t49 at
//   visibility 0), W2 (inside the first split, short of the far fade: lit atlas at v = 0 equals the unpatched shader on
//   the shadowed atlas, 0 values differ; control: the unpatched shader's lit and shadowed outputs differ), W2b (no split:
//   lit atlas at v = 0 equals the unpatched bytes with the site's component set to 0, 0 values differ; must fail: today's
//   comparisons form, or today's empty patch), W3 (v in 0.25 / 0.5 / 0.75, lit atlas: equal to the unpatched bytes with
//   the site's component set to v, max abs diff <= 1e-6; control: that reference at 0.5 moves the lit game > 1e-5; must
//   fail: v 0.0001 off, the bar's own reach), W3P (t49 a picture of 0 / 0.25 / 0.5 / 0.75 by pixel, no two neighbours alike:
//   each pixel equal to that v's reference; must fail: the picture read with x and y exchanged, or one texel off). Both on
//   the render target rows: the OIT rows' node words hold a colour in 4 to 5 bits a channel and are not by pixel;
//   W4 (the 16 M rows: today's scale, the site's two-component mask and the lowest component's select-1 source, fails W3
//   and W1; a create refusal counts and is named).
//   W8 (the fog keeps the sun's own colour: every row with a fog read, the 240 readers and the 545 shadowless rows below): fog
//   on (the frames' fog constants), visibility 1, t50 = 0.25: equal to the test-only reference (the unpatched bytes with
//   sun_colour x 0.75 at the census's sun-term reads alone, the fog's read kept) <= 1e-6; controls: the reference at t50 = 0
//   equals the game, at 0.25 it moves the picture (an OIT row whose node words are too coarse for that: at 1, the bar there too); must fail: the tint at every read, the fog's too (Patch on a copy of the
//   bytes whose RDEF calls the fog's buffer another name) > 1e-3 from the reference on rev 2.3.1 SH-3's 38 rows and the extra
//   2E9F5935, the other rows' number printed.
//   W8T (every row the patch gives t50's tint): the same bar on the rows without a fog read (their reference tints every
//   read); must fail on the 38 + 1: the reference with the fog's read tinted too.
//   The shadowless rows (forward_census_rows.h's TWIN and NEVER_SHADOWED; drawn: those with a fog read) by W1, one atlas
//   or none, and W8. Patch gives them back empty until it folds the shadow into their reads (S3), so the test passes
//   `shadowless` with the end site: the shadow lies on the sun's colour then, which visibility 1 leaves alone. No add-on
//   passes the two together.
// - C3 (tokens, CPU): on all 2039 sun-lit rows of the census the reads of lighting_VS_PS c1 left after the patch's own load
//   are as many as W8's reference counts by reflection (it knows the fog's read by both constants of its instruction): 785
//   (621 a loaded set; 240 readers, 50 twins, 495 never-shadowed), 0 on the 1254 others; each stands in the game's own
//   tokens; and the every-read tint's bytes (above) equal the patch's on the rows without one alone.
// - The whole light (R-2041 step 5: the end site and `shadowless` together, t49 on the sun's colour at every read but the
//   fog's, the shader's own shadow left as it is), v = 1 - t49, on all 2039 sun-lit rows:
//   C3w: C3 with it on the readers too, no instruction added but the load's eight, all before the game's own.
//   W1w (t49 and t50 unbound, the readers on the three atlases: 0 values differ from the game; must fail: v 0), W10 (lit
//   atlas, v 0 / 0.25 / 0.5 / 0.75 / 1: W8's reference with v in the tint's place <= 1e-6; must fail, > 1e-3: the shadow at
//   the site in its place on the 400 skins (v 0.5) and the 18 waters with a map (v 0), no patch at all on the 758 rows
//   without a map (v 0); a row that does not fire is named, and one outside SILENT_AT_SITE fails), W10P (W3P's
//   picture against W10's references, its must-fails) and W8w (the 240 readers with a fog read: W8's bar and must-fail). Reported, no bar: on the other 852 readers, how many the
//   site form and the whole light tell apart by more than 1e-4 at v 0 or 0.5.
// - A rule for each read of the sun's colour (R-2041 step 6: Patch's `reads`, forward_shadows.hpp's READ_RULES):
//   C4 (tokens, CPU; fold_table.tsv, each read's strength (f + (1 - f) v)^k in the game's own shadowed builds, judged from
//   two blind tables: the 764 rows without a map): the game's rules equal the table read for read, and so does what each
//   read gets in the patch (its load worked out at v 0.25 and the sails' filter t50 0.25: every light x 1 - t50); in NVIDIA's
//   form every read is (1, 0). In both the 11 brightness reads (dp3 of the sun's colour with 0.2126 .., no light) stay the
//   game's own operand, the 5 readers' too. Must fail: each of the 97 rows under another of the
//   patterns, the sea's last read taken for its fourth, and the right factors on the wrong reads (the rule one read on).
//   Count: a rule one read longer or shorter, or given without the whole light: empty.
//   W1w, W10, W10P on the 11 overlay seas in NVIDIA's form (must fail: the overlay's read shadowed too, v 0), W6a (the 97 in
//   the game's form, v 0 / 0.25 / 0.5 / 0.75 / 1, against the unpatched bytes with each read's own factor <= 1e-6; must fail,
//   > 1e-3: the 9 bare reads shadowed, v 0; the 80 skins' squared reads once, v 0.5), W6c (its v 0 on the 13 never shadowed:
//   must fail without the patch, and without the floors) and W10 apart (the game's form in NVIDIA's place: 480 skins v 0.5,
//   40 waters v 0). A row that does not fire is named and, outside SILENT_SQUARED (the square and W10 apart) and SILENT_AT_SITE
//   (W10 apart), fails.
// - By loaded set (rev 2.3.1 section 8): each set's rows, bar failures and the rows each must-fail fires on; with `all`
//   each must-fail is held to its count (VANILLA 1019 / 204 / 815 / 16 / 38 + 1, the TDD set the same, the union
//   1275 / 256 / 1019 / 16 / 38 + 1), the rows it misses named.
// - Two proofs over every row (R-2041 step 6b; twins_and_chain.hpp has their bars; the scopes `twins` and `chain`): a build with
//   the game's shadows off comes out as its shadowed sibling once the rays shadow both, and the add-on's patches one on
//   top of the other.
// tests.exe <source root> <dumps folder> <golden tsv> golden|check
// tests.exe <source root> <dumps folder> <site_rows.tsv> draw <all | design | rows:<hash>,<hash>> <census packs folder> <fold_table.tsv>
//   (design: the M rows, the comparison rows, W8's 38 + 1 and one row a class, set and build on every bar, every other row
//   with a fog read on W1 and W8; all: every reader on every bar; rows: those rows alone, on every bar)
//   or in the scope's place twins[:<hash>,<hash>] | chain[:<hash>,<hash> | :<part>/<parts>]
#include <windows.h>

#include <d3d11.h>
#include <d3d11shader.h>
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
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <ranges>
#include <regex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_device.hpp"

#include "../../src/games/twattila/forward_census_rows.h"
#include "ambient_patch.h"
#include "captured_constants.h"
#include "skin_readers.h"

namespace {

using Microsoft::WRL::ComPtr;

std::string ReadText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

std::vector<uint8_t> ReadBytes(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// A folder's pixel shaders (0x<hash>.ps_<model>.cso) by hash; a hash already there keeps its file.
void AddShaderFiles(const std::filesystem::path& folder, std::map<uint32_t, std::filesystem::path>* files) {
  for (const auto& found : std::filesystem::directory_iterator(folder)) {
    const auto name = found.path().filename().string();
    if (name.starts_with("0x") && name.find(".ps_") == 10 && name.ends_with(".cso")) {
      files->try_emplace(static_cast<uint32_t>(std::stoul(name.substr(2, 8), nullptr, 16)), found.path());
    }
  }
}

// The hashes of `name = {...};` (an array of uint32_t or of {.shader_hash = 0x...} rows) in `text`; an element
// `OTHER[n]` is OTHER's n-th hash in the same text.
std::vector<uint32_t> Hashes(const std::string& text, const std::string& name, const std::string& row_prefix) {
  const size_t at = text.find(name + " = {");
  if (at == std::string::npos) return {};
  const bool rows = !row_prefix.empty();
  const size_t end = text.find(rows ? "}};" : "};", at);
  const std::string block = text.substr(at, end - at);
  std::vector<uint32_t> hashes;
  const std::regex element(rows ? row_prefix + "([0-9A-Fa-f]{8})" : "0x([0-9A-Fa-f]{8})|([A-Z_]+)\\[(\\d+)\\]");
  for (auto match = std::sregex_iterator(block.begin(), block.end(), element); match != std::sregex_iterator(); ++match) {
    if ((*match)[1].matched) {
      hashes.push_back(static_cast<uint32_t>(std::stoul((*match)[1], nullptr, 16)));
    } else {
      hashes.push_back(Hashes(text, (*match)[2], "").at(std::stoul((*match)[3])));
    }
  }
  return hashes;
}

uint64_t Fnv(std::span<const uint8_t> bytes) {
  uint64_t value = 0xCBF29CE484222325ull;
  for (const uint8_t byte : bytes) value = (value ^ byte) * 0x100000001B3ull;
  return value;
}

#ifdef PATCH_END_SITE
using twattila::screen_space_shadows::SunRead;

// forward_shadows.hpp's rule for each read of the sun's colour of a shader on the whole light (empty: the whole light once
// at each), in NVIDIA's form or the game's.
std::span<const SunRead> Rule(uint32_t hash, bool game) {
  for (const auto& rule : twattila::forward_shadows::READ_RULES) {
    if (std::ranges::count(rule.hashes, hash) != 0) return game ? rule.game : rule.nvidia;
  }
  return {};
}

constexpr uint32_t RULED_ROWS = 97;  // those with a rule in the game's form

// What a read under `rule` keeps of the sun at visibility v.
float Factor(const SunRead& rule, float v) {
  const float once = rule.second + ((1.f - rule.second) * v);
  if (rule.first == 0) return 1.f;
  return (rule.first == 2) ? once * once : once;
}
#endif

struct Row {
  std::string game;
  bool forward = false;
  uint32_t hash = 0;
  std::filesystem::path file;
  uint32_t colour_register = 1;
  bool declare_position = false;
  bool end_site = false;  // the add-on's S2 parameter (Attila's forward list; SunDraw::whole_light)
  bool shadowless = false;  // SunDraw::shadowless (R-2042 G2: the game's shadows-off sun builds)
  uint32_t lobe_reads = 0;  // SunDraw::shadowless_lobe_reads
};

// `shadowless`: the row's own, as the add-on installs it.
std::string Output(const Row& row, bool declare_position, bool end_site, bool shadowless = false) {
  if (row.file.empty()) return "nodump";
  const auto code = ReadBytes(row.file);
#ifdef PATCH_END_SITE
  const auto patched = ambient_patch::Patch(code, row.forward, row.colour_register, declare_position, end_site, shadowless && row.shadowless,
                                            (shadowless && row.shadowless) ? row.lobe_reads : 0u,
                                            (shadowless && row.shadowless && row.forward) ? Rule(row.hash, false) : std::span<const SunRead>());
#else
  if (end_site || shadowless) return "no S2 in this tree";
  const auto patched = ambient_patch::Patch(code, row.forward, row.colour_register, declare_position);
#endif
  if (patched.empty()) return "empty";
  return std::format("{} {:016X}", patched.size(), Fnv(patched));
}

std::string Key(const Row& row) { return std::format("{}\t{}\t{:08X}", row.game, row.forward ? "forward" : "sun", row.hash); }

#ifdef PATCH_END_SITE
constexpr UINT W = 32, H = 16;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<ID3D11SamplerState> point_clamp, comparison;

// The loaded sets of design rev 2.3.1 section 8: VANILLA (the game without mods), the TDD set (the game with TDD, as it
// loads it) and their union (each row once).
enum LoadedSet : uint8_t { VANILLA_SET, TDD_SET, UNION_SET, LOADED_SETS };
constexpr std::array<const char*, LOADED_SETS> SET_NAMES = {"VANILLA", "TDD set", "UNION"};

// Section 8's must-fail counts (rev 2.3.1, written before data), each loaded set: the readers (W1: t49 at visibility 0),
// the comparison rows (W2b: today's comparisons form), the other readers (W2b: today's empty patch), the M rows (W4:
// today's scale fails W3), W8's rows (the every-read tint) and W8's extra.
struct MustFailCounts {
  uint32_t readers = 0;
  uint32_t comparisons = 0;
  uint32_t others = 0;
  uint32_t m = 0;
  uint32_t w8 = 0;
  uint32_t w8_extra = 0;
};
constexpr std::array<MustFailCounts, LOADED_SETS> DESIGN_COUNTS = {{
    {.readers = 1019, .comparisons = 204, .others = 815, .m = 16, .w8 = 38, .w8_extra = 1},
    {.readers = 1019, .comparisons = 204, .others = 815, .m = 16, .w8 = 38, .w8_extra = 1},
    {.readers = 1275, .comparisons = 256, .others = 1019, .m = 16, .w8 = 38, .w8_extra = 1},
}};

// W8's must-fail rows (rev 2.3.1 section 8, SH-3): the 38 comparison readers with a fog read whose drawn controls all
// fired before W8 (23 dump + 15 blood: the gather 5 ps30 skin LDR readers, one fog read each, all in both sets), and the
// extra, the shipped battle river.
constexpr std::array<uint32_t, 38> W8_ROWS = {
    0x20565201, 0x22E3D001, 0x29E16AEB, 0x392CDE4C, 0x3FC16C8C, 0x46B9EB74, 0x4DEABD73, 0x61A2C79A, 0x745ABB21, 0x754A3DBE,
    0x7B292F79, 0x85AD78B8, 0xABD14B1B, 0xACCC29E4, 0xB134086A, 0xB5BFB7B2, 0xD443D01A, 0xD47DB34A, 0xD62F7606, 0xDB128408,
    0xE28BC906, 0xE5BC45D6, 0xFE95FFF8, 0x0DE669DE, 0x1D448952, 0x22598A8B, 0x35DDB46F, 0x478D513D, 0x716058B5, 0x98AC805A,
    0x9C61DB23, 0xB147C896, 0xBE8274DE, 0xCE1D8F1C, 0xD279B6BD, 0xDCEC86C2, 0xE4C479AF, 0xFFE25180};
constexpr uint32_t W8_EXTRA = 0x2E9F5935;
// C3's and W8's rows with a fog read (one read each), by loaded set and by kind (READER, TWIN, NEVER_SHADOWED).
constexpr std::array<uint32_t, LOADED_SETS> FOG_ROWS = {621, 621, 785};
constexpr std::array<uint32_t, 3> FOG_KINDS = {240, 50, 495};
constexpr uint32_t SUN_LIT_ROWS = 2039;
constexpr double TOLERANCE = 1e-6;  // W3's, W3P's, W8's and W8T's bar
constexpr float W8_TINT = 0.25f;  // 1 - 0.25 exact in float: the patch's (1 - t50) x sun_colour equals the reference's

// A reader of site_rows.tsv (gen_forward_census.py: the design lane's site lists, VANILLA and TDD, joined with the
// census): its origin set, its bytes, comparisons, the M form, the site's instruction ordinal and component, its class,
// whether the game loads it with TDD (in the TDD set).
struct Reader {
  uint32_t hash = 0;
  std::string set;
  std::filesystem::path bytes;
  bool comparisons = false;
  bool m = false;
  uint32_t ordinal = 0;
  uint32_t component = 0;
  std::string kind;  // family, set and builds: one drawn row each by default
  bool loads_with_tdd = false;
};

// Its rows; `unread`: its lines (not comments) that are no row.
std::vector<Reader> Readers(const std::filesystem::path& site_rows, uint32_t* unread) {
  std::vector<Reader> readers;
  std::ifstream in(site_rows);
  // The loaded-set field its own group (rev 2.3.1 N-5): the class takes no tab.
  const std::regex row("^([0-9A-F]{8})\\t(\\w+)\\t([^\\t]+)\\t([01])\\t([01])\\t(\\d+)\\t([xyzw])\\t([^\\t]+)\\t([01])$");
  for (std::string line; std::getline(in, line);) {
    if (line.starts_with('#')) continue;
    std::smatch match;
    if (!std::regex_match(line, match, row)) {
      ++*unread;
      continue;
    }
    readers.push_back({.hash = static_cast<uint32_t>(std::stoul(match[1], nullptr, 16)), .set = match[2], .bytes = match[3].str(),
                       .comparisons = match[4] == "1", .m = match[5] == "1", .ordinal = static_cast<uint32_t>(std::stoul(match[6])),
                       .component = static_cast<uint32_t>(std::string_view("xyzw").find(match[7].str()[0])), .kind = match[8],
                       .loads_with_tdd = match[9] == "1"});
  }
  return readers;
}

// A program's instructions (past its declarations) by token position; `temps`: its dcl_temps count.
std::vector<size_t> Instructions(const std::vector<uint32_t>& tokens, uint32_t* temps) {
  size_t temps_at = 0;
  std::vector<size_t> list;
  for (size_t at = twattila::dxbc::internal::FirstInstruction(tokens, &temps_at); at != 0 && at < tokens.size();) {
    const size_t length = twattila::dxbc::Length(tokens, at);
    if (length == 0) return {};
    list.push_back(at);
    at += length;
  }
  *temps = (temps_at != 0) ? tokens[temps_at] : 0;
  return list;
}

// S2's scale in patched tokens (mul_sat rN.c, rN.c, rT.xxxx; rT the unpatched program's temp count) and the site before it.
struct Scale {
  size_t ordinal = SIZE_MAX;  // the site's
  size_t site_at = 0;
  size_t scale_at = 0;
  uint32_t component = 0;
};

Scale FindScale(const std::vector<uint32_t>& tokens, const std::vector<size_t>& list, uint32_t temp) {
  for (size_t index = 1; index < list.size(); ++index) {
    const size_t at = list[index];
    if ((tokens[at] & 0x7FF) == 56 && (tokens[at] & (1u << 13)) != 0 && ((tokens[at] >> 24) & 0x7F) == 7 && tokens[at + 5] == 0x00100006u
        && tokens[at + 6] == temp) {
      return {.ordinal = index - 1, .site_at = list[index - 1], .scale_at = at,
              .component = static_cast<uint32_t>(std::countr_zero((tokens[at + 1] >> 4) & 0xFu))};
    }
  }
  return {};
}

// The unpatched bytes with the site's component set to `value` right after it (mov rN.c, l(value)).
std::vector<uint8_t> Forced(std::span<const uint8_t> code, size_t ordinal, uint32_t component, float value) {
  auto program = twattila::dxbc::Read(code);
  auto& tokens = program.tokens;
  uint32_t temps = 0;
  const auto list = Instructions(tokens, &temps);
  const size_t site = list.at(ordinal);
  const std::array<uint32_t, 5> mov = {54u | (5u << 24), 2u | ((1u << component) << 4) | (1u << 20), tokens[site + 2],
                                       twattila::dxbc::IMMEDIATE_SCALAR, std::bit_cast<uint32_t>(value)};
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(site + twattila::dxbc::Length(tokens, site)), mov.begin(), mov.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return twattila::dxbc::Write(code, program);
}

// W4: S2's patch with today's scale instead (Patch before S2 at a site: the site's destination token, the source a
// select-1 of the mask's lowest component where it selects another: mul_sat r3.zw, r3.z, rT.xxxx).
std::vector<uint8_t> TodaysScale(std::span<const uint8_t> patched, uint32_t temp) {
  auto program = twattila::dxbc::Read(patched);
  auto& tokens = program.tokens;
  uint32_t temps = 0;
  const Scale scale = FindScale(tokens, Instructions(tokens, &temps), temp);
  if (scale.scale_at == 0) return {};
  const uint32_t dest = tokens[scale.site_at + 1];
  const uint32_t lowest = static_cast<uint32_t>(std::countr_zero((dest >> 4) & 0xFu));
  uint32_t source = tokens[scale.site_at + 3];
  const uint32_t read = ((source & 0xCu) == 0x8u) ? ((source >> 4) & 3u) : ((source >> (4 + 2 * lowest)) & 3u);
  if (read != lowest) source = (source & ~0xFFCu) | (2u << 2) | (lowest << 4);
  tokens[scale.scale_at + 1] = dest;
  tokens[scale.scale_at + 3] = source;
  return twattila::dxbc::Write(patched, program);
}

// W8's reference (test only): the unpatched bytes with sun_colour x (1 - tint) at the census's sun-term reads alone. Each
// read of lighting_VS_PS's sun_colour from rC = sun_colour x l(1 - tint, 1 - tint, 1 - tint, 1) (one more temp, made where
// the code starts), but the fog's read keeps sun_colour (gen_forward_census / sets_check.py's rule: an instruction whose
// constant operands are sun_colour and fog_VS_PS's g_volume_fog_colour alone). `fog_reads`: the fog's reads kept. Empty:
// no sun_colour, or a read of it the patch would not take either (relative). `every_read`: the fog's read tinted too (W8T's
// must-fail). `factors`: in 1 - tint's place one for each read in code order, the fog's too (unused), a temp each; empty also:
// another number of reads.
std::vector<uint8_t> SunTermsTinted(std::span<const uint8_t> code, float tint, uint32_t* fog_reads, bool every_read = false,
                                    std::span<const float> factors = {}) {
  constexpr uint32_t OP_CUSTOMDATA = 53, OP_MUL = 56, TYPE_TEMP = 0, TYPE_IMMEDIATE = 4, TYPE_CONSTANT_BUFFER = 8;
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))) return {};
  // A constant buffer's slot and a variable's register in it ({UINT32_MAX, UINT32_MAX}: none).
  const auto find = [&](const char* buffer, const char* variable) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    D3D11_SHADER_VARIABLE_DESC desc = {};
    if (FAILED(reflection->GetResourceBindingDescByName(buffer, &bind))
        || FAILED(reflection->GetConstantBufferByName(buffer)->GetVariableByName(variable)->GetDesc(&desc))) {
      return std::pair{UINT32_MAX, UINT32_MAX};
    }
    return std::pair{bind.BindPoint, desc.StartOffset / 16};
  };
  const auto sun = find("lighting_VS_PS", "sun_colour");
  const auto fog = find("fog_VS_PS", "g_volume_fog_colour");
  if (sun.first == UINT32_MAX) return {};
  auto program = twattila::dxbc::Read(code);
  const auto& tokens = program.tokens;
  size_t temps_at = 0;
  const size_t first = twattila::dxbc::internal::FirstInstruction(tokens, &temps_at);
  if (first == 0 || temps_at == 0) return {};
  const uint32_t colour = tokens[temps_at];
  const std::vector<float> scales = factors.empty() ? std::vector{1.f - tint} : std::vector(factors.begin(), factors.end());
  std::vector<uint32_t> rebuilt(tokens.begin(), tokens.begin() + static_cast<ptrdiff_t>(first));
  for (uint32_t index = 0; index < scales.size(); ++index) {
    const uint32_t scale = std::bit_cast<uint32_t>(scales[index]);
    rebuilt.insert(rebuilt.end(), {OP_MUL | (11u << 24), 2u | (0xFu << 4) | (TYPE_TEMP << 12) | (1u << 20), colour + index,
                                   2u | (1u << 2) | (0xE4u << 4) | (TYPE_CONSTANT_BUFFER << 12) | (2u << 20), sun.first, sun.second,
                                   2u | (TYPE_IMMEDIATE << 12), scale, scale, scale, std::bit_cast<uint32_t>(1.f)});
  }
  size_t sun_reads = 0;
  *fog_reads = 0;
  for (size_t at = first; at < tokens.size();) {
    const size_t length = twattila::dxbc::Length(tokens, at);
    if (length == 0) return {};
    const size_t start = rebuilt.size();
    if ((tokens[at] & 0x7FF) == OP_CUSTOMDATA) {
      rebuilt.insert(rebuilt.end(), tokens.begin() + static_cast<ptrdiff_t>(at), tokens.begin() + static_cast<ptrdiff_t>(at + length));
      at += length;
      continue;
    }
    const size_t operands_at = twattila::dxbc::internal::FirstOperand(tokens, at);
    std::vector<twattila::dxbc::Operand> operands;
    std::set<std::pair<uint32_t, uint32_t>> constants;
    for (size_t operand_at = operands_at; operand_at < at + length;) {
      twattila::dxbc::Operand operand;
      if (twattila::dxbc::ParseOperand(tokens, operand_at, at + length, &operand) == 0) return {};
      if (operand.type == TYPE_CONSTANT_BUFFER) constants.insert(operand.relative ? std::pair{UINT32_MAX, operand.index[0]} : std::pair{operand.index[0], operand.index[1]});
      operands.push_back(operand);
      operand_at += operand.length;
    }
    const auto reads_sun = [&](const twattila::dxbc::Operand& operand) {
      return operand.type == TYPE_CONSTANT_BUFFER && operand.index[0] == sun.first && operand.index[1] == sun.second;
    };
    const bool fog_read = fog.first != UINT32_MAX && constants == std::set{sun, fog};
    *fog_reads += fog_read ? 1 : 0;
    rebuilt.insert(rebuilt.end(), tokens.begin() + static_cast<ptrdiff_t>(at), tokens.begin() + static_cast<ptrdiff_t>(operands_at));
    for (const auto& operand : operands) {
      sun_reads += reads_sun(operand) ? 1 : 0;
      if (!factors.empty() && sun_reads > factors.size()) return {};
      if (!reads_sun(operand) || (fog_read && !every_read)) {
        rebuilt.insert(rebuilt.end(), tokens.begin() + static_cast<ptrdiff_t>(operand.at),
                       tokens.begin() + static_cast<ptrdiff_t>(operand.at + operand.length));
        continue;
      }
      if (operand.relative) return {};
      // The same selection from rC (Patch's form): a temp with one immediate index, its modifiers kept.
      rebuilt.push_back((tokens[operand.at] & ~((0xFFu << 12) | (3u << 20) | (0x3Fu << 22))) | (TYPE_TEMP << 12) | (1u << 20));
      rebuilt.insert(rebuilt.end(), tokens.begin() + static_cast<ptrdiff_t>(operand.at + 1),
                     tokens.begin() + static_cast<ptrdiff_t>(operand.at + operand.length - 2));
      rebuilt.push_back(colour + (factors.empty() ? 0 : static_cast<uint32_t>(sun_reads) - 1));
    }
    rebuilt[start] = (rebuilt[start] & ~(0x7Fu << 24)) | (static_cast<uint32_t>(rebuilt.size() - start) << 24);
    at += length;
  }
  if (!factors.empty() && sun_reads != factors.size()) return {};
  rebuilt[temps_at] += static_cast<uint32_t>(scales.size());
  rebuilt[1] = static_cast<uint32_t>(rebuilt.size());
  program.tokens = std::move(rebuilt);
  return twattila::dxbc::Write(code, program);
}

// What the patch does to one read of the sun's colour: left as it is in the game's code (`constant`), or a factor on it at the
// visibility and filter the load was worked out for (NaN: neither); `brightness`: dp3 of it with a luminance's weights.
struct ReadSite {
  bool constant = false;
  bool brightness = false;
  float factor = std::numeric_limits<float>::quiet_NaN();
};

// Each read of lighting_VS_PS c1 of `code` in code order beside its operand in `patched_code` (the whole light's patch: its
// load, then the game's instructions one for one), whose load is worked out with t49 = 1 - v, t50 = W8_TINT and the sun's
// colour 1. Empty: not that form.
std::vector<ReadSite> ReadSites(std::span<const uint8_t> code, std::span<const uint8_t> patched_code, float v) {
  constexpr uint32_t OP_DP3 = 16, OP_FTOU = 28, OP_LD = 45, OP_MAD = 50, OP_MOV = 54, OP_MUL = 56;
  constexpr uint32_t TYPE_TEMP = 0, TYPE_IMMEDIATE = 4, TYPE_RESOURCE = 7, TYPE_CONSTANT_BUFFER = 8;
  ComPtr<ID3D11ShaderReflection> reflection;
  D3D11_SHADER_INPUT_BIND_DESC lighting = {};
  if (patched_code.empty() || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))
      || FAILED(reflection->GetResourceBindingDescByName("lighting_VS_PS", &lighting))) {
    return {};
  }
  const auto original = twattila::dxbc::Read(code);
  const auto patched = twattila::dxbc::Read(patched_code);
  uint32_t temps = 0;
  const auto original_list = Instructions(original.tokens, &temps);
  const auto patched_list = Instructions(patched.tokens, &temps);
  if (patched_list.size() <= original_list.size()) return {};
  const auto operands_of = [](const std::vector<uint32_t>& tokens, size_t at) {
    std::vector<twattila::dxbc::Operand> operands;
    if ((tokens[at] & 0x7FF) == twattila::dxbc::OP_CUSTOMDATA) return operands;
    const size_t end = at + twattila::dxbc::Length(tokens, at);
    for (size_t operand_at = twattila::dxbc::internal::FirstOperand(tokens, at); operand_at < end;) {
      twattila::dxbc::Operand operand;
      if (twattila::dxbc::ParseOperand(tokens, operand_at, end, &operand) == 0) break;
      operands.push_back(operand);
      operand_at += operand.length;
    }
    return operands;
  };
  std::map<uint32_t, std::array<float, 4>> registers;
  const size_t load = patched_list.size() - original_list.size();
  for (size_t index = 0; index < load; ++index) {
    const uint32_t opcode = patched.tokens[patched_list[index]] & 0x7FF;
    const auto operands = operands_of(patched.tokens, patched_list[index]);
    const auto source = [&](size_t operand_index, uint32_t component) {
      const auto& operand = operands.at(operand_index);
      if (operand.type == TYPE_IMMEDIATE) return std::bit_cast<float>(operand.values[component]);
      if (operand.type == TYPE_CONSTANT_BUFFER) return 1.f;
      return registers[operand.index[0]][(operand.mode == 2) ? operand.select : ((operand.select >> (2 * component)) & 3)];
    };
    std::array<float, 4> result = {};
    for (uint32_t component = 0; component < 4; ++component) {
      switch (opcode) {
        case OP_FTOU: break;
        case OP_MOV:  result[component] = source(1, component); break;
        case OP_LD:
          if (operands.at(2).type != TYPE_RESOURCE) return {};
          if (operands[2].index[0] == ambient_patch::MASK_SLOT) {
            result[component] = 1.f - v;
          } else if (operands[2].index[0] == ambient_patch::TINT_SLOT) {
            result[component] = W8_TINT;
          }
          break;
        case OP_MAD:  result[component] = (source(1, component) * source(2, component)) + source(3, component); break;
        case OP_MUL:  result[component] = source(1, component) * source(2, component); break;
        default:      return {};
      }
    }
    for (uint32_t component = 0; component < 4; ++component) {
      if (((operands.at(0).select >> component) & 1) != 0) registers[operands[0].index[0]][component] = result[component];
    }
  }
  std::vector<ReadSite> sites;
  for (size_t index = 0; index < original_list.size(); ++index) {
    const auto before = operands_of(original.tokens, original_list[index]);
    const auto after = operands_of(patched.tokens, patched_list[load + index]);
    if (before.size() != after.size()) return {};
    for (size_t at = 0; at < before.size(); ++at) {
      const auto sun = [&lighting](const twattila::dxbc::Operand& operand) {
        return operand.type == TYPE_CONSTANT_BUFFER && operand.index[0] == lighting.BindPoint && operand.index[1] == 1;
      };
      if (!sun(before[at])) continue;
      ReadSite site = {.constant = sun(after[at]),
                       .brightness = (original.tokens[original_list[index]] & 0x7FF) == OP_DP3
                                     && std::ranges::any_of(before, [](const auto& operand) { return operand.type == TYPE_IMMEDIATE && std::bit_cast<float>(operand.values[0]) == 0.2126f; })};
      if (after[at].type == TYPE_TEMP && registers.contains(after[at].index[0])) {
        const auto& value = registers[after[at].index[0]];
        if (value[0] == value[1] && value[1] == value[2]) site.factor = value[0];
      }
      sites.push_back(site);
    }
  }
  return sites;
}

// C4 and the count bar (tokens, CPU); the failures.
int ReadRules(const std::filesystem::path& fold_table, const std::map<uint32_t, std::filesystem::path>& files) {
  using twattila::forward_census::ForwardKind;
  constexpr float V = 0.25f;  // tells every strength of the table from the others
  constexpr uint32_t TABLE_ROWS = 764, OVERLAY_ROWS = 11;
  constexpr SunRead ONCE = {uint8_t{1}, 0.f};
  // The table's reads by row; a fog read: none.
  std::map<uint32_t, std::vector<std::optional<SunRead>>> table;
  int failures = 0;
  std::ifstream in(fold_table);
  const std::regex element("#\\d+ L\\d+ (?:k=(\\d) f=([\\d.]+)|(fog))");
  size_t column = SIZE_MAX;
  for (std::string line; std::getline(in, line);) {
    std::vector<std::string> fields;
    for (const auto part : std::views::split(line, '\t')) fields.emplace_back(part.begin(), part.end());
    if (column == SIZE_MAX) {
      column = static_cast<size_t>(std::ranges::find(fields, "reads (k, f)") - fields.begin());
      continue;
    }
    if (fields.size() <= column) continue;
    auto& reads = table[static_cast<uint32_t>(std::stoul(fields[0], nullptr, 16))];
    for (auto match = std::sregex_iterator(fields[column].begin(), fields[column].end(), element); match != std::sregex_iterator(); ++match) {
      reads.push_back((*match)[3].matched ? std::nullopt : std::optional<SunRead>({static_cast<uint8_t>(std::stoul((*match)[1])), std::stof((*match)[2])}));
    }
  }
  // Whether `rule` (empty: every read once) is the table's, read for read.
  const auto same = [&](std::span<const SunRead> rule, const std::vector<std::optional<SunRead>>& reads) {
    if (!rule.empty() && rule.size() != reads.size()) return false;
    for (size_t index = 0; index < reads.size(); ++index) {
      const SunRead read = rule.empty() ? ONCE : rule[index];
      // Power 0 in the table is one strength; whether the read is light, `given` tells from the shader.
      if (reads[index].has_value() ? (reads[index]->first != read.first || (read.first != 0 && reads[index]->second != read.second)) : (!rule.empty() && read.first != 0)) return false;
    }
    return true;
  };
  // Whether the patch under `rule` gives every read what `wanted` says, through the sails' filter; the fog's and a brightness
  // read the game's own operand.
  const auto given = [&](const std::vector<uint8_t>& code, std::span<const SunRead> rule, const std::vector<std::optional<SunRead>>& wanted) {
    const auto sites = ReadSites(code, ambient_patch::Patch(code, true, 1, true, true, true, 0, rule), V);
    if (sites.empty() || sites.size() != wanted.size()) return false;
    for (size_t index = 0; index < sites.size(); ++index) {
      const bool light = wanted[index].has_value() && !sites[index].brightness;
      if (light ? !(std::fabs(sites[index].factor - ((1.f - W8_TINT) * Factor(*wanted[index], V))) <= 1e-6f) : !sites[index].constant) return false;
    }
    return true;
  };
  const auto rotated = [](std::span<const SunRead> rule) {
    std::vector<SunRead> reads(rule.begin(), rule.end());
    std::ranges::rotate(reads, reads.begin() + 1);
    return reads;
  };
  std::map<SunRead, uint32_t> strengths;
  uint32_t rows = 0, ruled = 0, other_patterns = 0, order = 0, sea_order = 0, seas = 0, overlay = 0, overlay_order = 0, brightness = 0, counted = 0, count_rows = 0;
  const auto fail = [&failures](uint32_t hash, const char* what) {
    if (++failures <= 20) std::printf("  C4 %08X: %s: FAIL\n", hash, what);
  };
  for (const auto& row : twattila::forward_census::FORWARD_ROWS) {
    const auto nvidia = Rule(row.hash, false);
    const auto game = Rule(row.hash, true);
    if (row.kind == ForwardKind::NOT_SUN_LIT || (row.kind == ForwardKind::READER && nvidia.empty())) continue;
    const auto code = files.contains(row.hash) ? ReadBytes(files.at(row.hash)) : std::vector<uint8_t>();
    if (code.empty()) {
      fail(row.hash, "no bytes");
      continue;
    }
    if (row.kind != ForwardKind::READER) {
      ++rows;
      const auto& reads = table[row.hash];
      if (!same(game, reads)) fail(row.hash, "the game's rule is not the table's");
      if (!given(code, game, reads)) fail(row.hash, "a read does not get the table's strength");
      for (const auto& read : reads) {
        if (read.has_value()) ++strengths[*read];
      }
      if (!game.empty()) {
        ++ruled;
        bool every = true;
        for (const auto& rule : twattila::forward_shadows::READ_RULES) {
          every = every && (std::ranges::equal(rule.game, game) || !same(rule.game, reads));
        }
        other_patterns += every ? 1 : 0;
        order += given(code, rotated(game), reads) ? 0 : 1;
        if (!nvidia.empty()) {
          ++seas;
          std::vector<SunRead> swapped(game.begin(), game.end());
          std::swap(swapped[3], swapped[4]);
          sea_order += (same(swapped, reads) || given(code, swapped, reads)) ? 0 : 1;
        }
      }
    }
    // NVIDIA's form: once at every read, but a brightness read bare; the fog's left as it is.
    const auto sites = ReadSites(code, ambient_patch::Patch(code, true, 1, true, true, true), V);
    const std::vector<std::optional<SunRead>> in_table = table.contains(row.hash) ? table[row.hash] : std::vector<std::optional<SunRead>>(sites.size(), ONCE);
    std::vector<std::optional<SunRead>> wanted;
    for (size_t index = 0; index < std::min(sites.size(), in_table.size()); ++index) {
      const bool fog = !in_table[index].has_value();
      wanted.push_back(fog ? std::nullopt : std::optional<SunRead>(sites[index].brightness ? SunRead{uint8_t{0}, 0.f} : ONCE));
      brightness += sites[index].brightness ? 1 : 0;
    }
    if (!given(code, nvidia, wanted)) fail(row.hash, "NVIDIA's form: a read is not the whole light once, or the brightness not bare");
    if (!nvidia.empty()) {
      ++overlay;
      overlay_order += given(code, rotated(nvidia), wanted) ? 0 : 1;
    }
    for (const auto& rule : {nvidia, game}) {
      if (rule.empty()) continue;
      ++count_rows;
      std::vector<SunRead> longer(rule.begin(), rule.end());
      longer.push_back(ONCE);
      const bool refused = ambient_patch::Patch(code, true, 1, true, true, true, 0, longer).empty()
                           && ambient_patch::Patch(code, true, 1, true, true, true, 0, rule.first(rule.size() - 1)).empty()
                           && ambient_patch::Patch(code, true, 1, true, true, false, 0, rule).empty() && ambient_patch::Patch(code, true, 1, true, false, true, 0, rule).empty();
      counted += refused ? 1 : 0;
      if (!refused) fail(row.hash, "count: patched with a rule one read longer or shorter, or without the whole light");
    }
  }
  const std::map<SunRead, uint32_t> want_strengths = {{{uint8_t{0}, 0.f}, 9}, {{uint8_t{1}, 0.f}, 1528}, {{uint8_t{1}, 0.15f}, 14}, {{uint8_t{1}, 0.2f}, 6}, {{uint8_t{2}, 0.f}, 160}};
  const bool pass = failures == 0 && table.size() == TABLE_ROWS && rows == TABLE_ROWS && strengths == want_strengths && ruled == RULED_ROWS && other_patterns == RULED_ROWS
                    && order == RULED_ROWS && seas == 6 && sea_order == seas && overlay == OVERLAY_ROWS && overlay_order == OVERLAY_ROWS && brightness == OVERLAY_ROWS
                    && count_rows == RULED_ROWS + OVERLAY_ROWS && counted == count_rows;
  std::printf("C4: %u rows (the table has %zu), %u under a rule of the game's, %u in NVIDIA's; the table's reads:", rows, table.size(), ruled, overlay);
  for (const auto& [read, number] : strengths) std::printf(" %u with k %u f %.2f,", number, uint32_t{read.first}, read.second);
  std::printf(" %u brightness reads\n", brightness);
  std::printf("  must-fails: another pattern on %u of %u rows, the sea's last read for its fourth on %u of %u, the right factors on the wrong reads on %u of %u and in NVIDIA's form on %u of %u\n",
              other_patterns, RULED_ROWS, sea_order, seas, order, RULED_ROWS, overlay_order, OVERLAY_ROWS);
  std::printf("  count: refused on %u of %u rules: %s\n", counted, count_rows, pass ? "PASS" : "FAIL");
  return pass ? 0 : std::max(failures, 1);
}

// The tint at every read of the sun's colour, the fog's too (W8's must-fail): Patch on a copy of the bytes whose RDEF calls
// fog_VS_PS by another name.
std::vector<uint8_t> EveryReadPatch(std::vector<uint8_t> code, bool shadowless, std::span<const SunRead> reads = {}) {
  constexpr std::string_view NAME("fog_VS_PS\0", 10);
  for (const uint32_t offset : twattila::dxbc::Read(code).offsets) {
    if (std::memcmp(code.data() + offset, "RDEF", 4) != 0) continue;
    uint32_t size = 0;
    std::memcpy(&size, code.data() + offset + 4, 4);
    const auto end = code.begin() + static_cast<ptrdiff_t>(size_t{offset} + 8 + size);
    for (auto at = code.begin() + static_cast<ptrdiff_t>(size_t{offset} + 8); (at = std::search(at, end, NAME.begin(), NAME.end())) != end; ++at) {
      at[8] = 'X';
    }
  }
  return ambient_patch::Patch(code, true, 1, true, true, shadowless, 0, reads);
}

struct Buffer {
  UINT slot = 0;
  std::vector<uint8_t> bytes;
  std::map<std::string, UINT> offsets;
  void Put(const std::string& name, UINT offset, float value) {
    if (const auto at = offsets.find(name); at != offsets.end() && at->second + offset + 4 <= bytes.size()) {
      std::memcpy(bytes.data() + at->second + offset, &value, 4);
    }
  }
};

// The three frames a drawn row runs on. SMOOTH (round 1's): one triangle over the view, each input linear along it (z
// along y: a test of x against z, the units' cut-outs, keeps about half the view). VARIED [OURS]: a quad a pixel, each
// input's components hashed per pixel (x, y, z in -1..1, w in 0.5..1.5, integers 0..3) with a hashed slope, the
// constants from another seed and a partial fog: on the smooth frame a unit's discard tests and the sun's side of its
// normal, or the water's depth gate, never met on one pixel (round 1's 27 rows whose W1 / W2b must-fails did not fire),
// and its W3 misses are pixels at the edge of the sun's side. VARIED_LDR [OURS]: VARIED with g_hdr_on = 0. The flag
// scales the sun's terms by 0.004 and the ambient by 360 (FE95FFF8 L657): on constants of 0.1-0.9 the sun's share then
// sits under the OIT colour's quantum (0F7F49E2 L719-726) and the LDR rows saturate, so the grass and W8 need it off; the
// water's sun glint needs it on (off, its lobe narrows to a point: 0D72F8E1 L369, L423).
// GLINT [OURS], only on a row whose controls the three left blind: VARIED with flat textures (0.5: a normal map's normal
// is up), the inverse view projection the identity (the water's depth gate: its pixels above the depth's point, about
// half) and the camera 1 km out along the sun's mirror (each pixel's view reflects into the sun). The ultra water's glint
// is the sun's 0.5 degree disc in a lobe of a few degrees (0D72F8E1 L353-479): on random normals no pixel meets it.
// RESEED [OURS], with GLINT: VARIED_LDR with constants from a third seed (a row whose random constants close its
// discard tests or its sun's share on the other seeds).
// CAPTURED: VARIED with the constants of captured_constants.h (a battle frame's; every reader has these three buffers) but
// the camera's position, VARIED's own (the inputs lie around the origin). CAPTURED_GLINT: GLINT's camera, depth and
// textures on them.
enum class FrameKind : uint8_t { SMOOTH, VARIED, VARIED_LDR, GLINT, RESEED, CAPTURED, CAPTURED_GLINT };
constexpr std::array<FrameKind, 3> FRAME_KINDS = {FrameKind::SMOOTH, FrameKind::VARIED, FrameKind::VARIED_LDR};
constexpr std::array<const char*, 7> FRAME_NAMES = {"smooth", "varied", "varied LDR", "glint", "reseed", "captured", "captured glint"};
// The sun's direction in every frame, unit length (the glint's lobe reads its angle to the reflection: round 1's
// (0.3, -0.85, 0.4) had length 0.986, 9.6 degrees off at best); it shines down: an up-facing surface is sun-lit.
constexpr std::array<float, 3> SUN = {0.36f, -0.8f, 0.48f};

// One reader's frame from its reflection: a vertex shader feeding its inputs, its constants (random; shadowmap_PS's
// splits set per case), its bindings.
struct Frame {
  std::vector<D3D11_SHADER_INPUT_BIND_DESC> binds;
  std::vector<std::string> names;
  std::vector<Buffer> buffers;
  ComPtr<ID3D11VertexShader> vertex_shader;
  UINT vertices = 3;
  UINT targets = 0;
  // The fetch4 build reads the atlas's four channels as four depths (a plain sample): its atlas holds each value in all
  // four (an R32_FLOAT one gives 0, 0, 1 there, a part shadow on the lit atlas); the comparison builds need R32_FLOAT.
  bool replicate_atlas = false;
  // GLINT: every texture but the atlas 0.5.
  bool flat_textures = false;
  // Set before MakeFrame. The values drawn from names alone (a constant's from its buffer's and its own, a texture's from
  // its own, an input's from its semantic), so two builds of one shader get the same scene: the other frames' come from the
  // instruction count and the order of the bindings.
  bool by_name = false;
  // Set before MakeFrame. Not 0: the vertex shader writes the in-draw motion's MOTION0 and MOTION1 at this register and the next.
  UINT motion_register = 0;
  // Its bindings' textures and each atlas (by Atlas), made at its first draw: every draw of the frame reads the same ones.
  mutable std::map<size_t, ComPtr<ID3D11ShaderResourceView>> textures;
};

uint32_t NameHash(std::string_view name) {
  return static_cast<uint32_t>(Fnv({reinterpret_cast<const uint8_t*>(name.data()), name.size()}));
}

bool MakeFrame(std::span<const uint8_t> code, FrameKind kind, Frame* frame) {
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))) return false;
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  const bool varied = kind != FrameKind::SMOOTH;
  const bool captured = kind == FrameKind::CAPTURED || kind == FrameKind::CAPTURED_GLINT;
  const bool glint = kind == FrameKind::GLINT || kind == FrameKind::CAPTURED_GLINT;
  std::string vs = "struct Out {\n  float4 position : SV_Position;\n";
  std::string body;
  UINT registers = 1;  // the outputs' so far, one each
  for (UINT index = 0; index < shader_desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(index, &parameter);
    if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
    const std::string field = "v" + std::to_string(index);
    ++registers;
    // The key of the input's values: a semantic's first eight indices never share one (Unit takes six bits).
    const UINT key = frame->by_name ? ((NameHash(parameter.SemanticName) % 7) * 8) + (parameter.SemanticIndex % 8) : index;
    const bool integer = parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32 || parameter.ComponentType == D3D_REGISTER_COMPONENT_SINT32;
    const std::string type = (parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32)   ? "uint4"
                             : (parameter.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? "int4"
                                                                                          : "float4";
    vs += std::format("  {}{} {} : {}{};\n", integer ? "nointerpolation " : "", type, field, parameter.SemanticName, parameter.SemanticIndex);
    if (varied && integer) {
      body += std::format("  o.{} = {}(float4(Unit(pixel, {}, 0), Unit(pixel, {}, 1), Unit(pixel, {}, 2), Unit(pixel, {}, 3)) * 4);\n", field, type,
                          key, key, key, key);
    } else if (varied) {
      body += std::format(
          "  o.{0} = float4(Unit(pixel, {1}, 0) * 2 - 1, Unit(pixel, {1}, 1) * 2 - 1, Unit(pixel, {1}, 2) * 2 - 1, 0.5 + Unit(pixel, {1}, 3))"
          " + ((offset.x - 0.5f) * Slope(pixel, {1}, 0)) + ((offset.y - 0.5f) * Slope(pixel, {1}, 1));\n",
          field, key);
    } else {
      // z runs along y (x along x): a test of x against z (the units' cut-outs) keeps about half the view.
      body += std::format("  o.{} = float4(ndc.x * {} + {}, ndc.y * {} - {}, 0.5 + 0.45 * ndc.y, {});\n", field, 0.8f - (0.03f * key),
                          0.01f * key, 0.7f + (0.02f * key), 0.01f * key, 1.f + (0.05f * key));
    }
  }
  if (frame->motion_register != 0) {
    if (registers > frame->motion_register) return false;
    for (; registers < frame->motion_register; ++registers) vs += std::format("  float4 filler{0} : FILLER{0};\n", registers);
    vs += "  float4 motion0 : MOTION0;\n  float4 motion1 : MOTION1;\n";
    body += "  o.motion0 = o.position;\n  o.motion1 = o.position + float4(0.25, 0.125, 0, 0);\n";
  }
  if (varied) {
    // Six vertices a pixel (its quad: corners 0 1 2, 1 3 2). Each input is its hashed value at the pixel's centre and
    // runs with a hashed slope (-0.05..0.05 a pixel) across the quad: the derivatives the grass builds its normal from.
    vs += std::format(
        "}};\nuint Hash(uint x) {{\n  x ^= x >> 16;\n  x *= 0x7FEB352Du;\n  x ^= x >> 15;\n  x *= 0x846CA68Bu;\n  x ^= x >> 16;\n  return x;\n}}\n"
        "float Unit(uint pixel, uint field, uint component) {{ return Hash((pixel << 8) | (field << 2) | component) * 2.3283064e-10f; }}\n"
        "float4 Slope(uint pixel, uint field, uint axis) {{\n  const uint salted = pixel | (0x10000u << axis);\n"
        "  return (float4(Unit(salted, field, 0), Unit(salted, field, 1), Unit(salted, field, 2), Unit(salted, field, 3)) * 2 - 1) * 0.05f;\n}}\n"
        "Out main(uint id : SV_VertexID) {{\n  Out o = (Out)0;\n  const uint pixel = id / 6u;\n  const uint corner = id % 6u;\n"
        "  const float2 offset = float2((0x1Au >> corner) & 1u, (0x34u >> corner) & 1u);\n"
        "  const float2 at = float2(pixel % {0}u, pixel / {0}u) + offset;\n"
        "  o.position = float4(at.x * (2.0f / {0}) - 1, 1 - at.y * (2.0f / {1}), 0.5, 1);\n",
        W, H);
    vs += body + "  return o;\n}\n";
    frame->vertices = 6 * W * H;
  } else {
    vs += "};\nOut main(uint id : SV_VertexID) {\n  Out o = (Out)0;\n  const float2 corner = float2((id << 1) & 2, id & 2);\n"
          "  const float2 ndc = corner * float2(2, -2) + float2(-1, 1);\n  o.position = float4(ndc, 0.5, 1);\n" + body + "  return o;\n}\n";
    frame->vertices = 3;
  }
  // Compiled once a source: the rows share a few input signatures, and compiling was most of the test's time.
  static std::map<std::string, ComPtr<ID3D11VertexShader>> compiled;
  auto& vertex_shader = compiled[vs];
  if (!vertex_shader) {
    ComPtr<ID3DBlob> vs_blob, errors;
    if (FAILED(D3DCompile(vs.data(), vs.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vs_blob, &errors))) {
      std::printf("  vertex shader not compiled: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      return false;
    }
    device->CreateVertexShader(vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), nullptr, &vertex_shader);
  }
  frame->vertex_shader = vertex_shader;
  for (UINT index = 0; index < shader_desc.OutputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetOutputParameterDesc(index, &parameter);
    if (parameter.SystemValueType == D3D_NAME_TARGET) frame->targets = std::max(frame->targets, parameter.Register + 1);
  }
  const uint32_t seed = (kind == FrameKind::SMOOTH) ? 64 : (kind == FrameKind::RESEED ? 646464 : 6464);
  std::mt19937 rng(seed + shader_desc.InstructionCount);
  frame->binds.resize(shader_desc.BoundResources);
  for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
    reflection->GetResourceBindingDesc(index, &frame->binds[index]);
    const auto& bind = frame->binds[index];
    frame->names.emplace_back(bind.Name);
    if (bind.Type != D3D_SIT_CBUFFER) continue;
    auto* constant_buffer = reflection->GetConstantBufferByName(bind.Name);
    D3D11_SHADER_BUFFER_DESC buffer_desc = {};
    constant_buffer->GetDesc(&buffer_desc);
    Buffer buffer{.slot = bind.BindPoint, .bytes = std::vector<uint8_t>(buffer_desc.Size)};
    for (UINT variable_index = 0; variable_index < buffer_desc.Variables; ++variable_index) {
      auto* variable = constant_buffer->GetVariableByIndex(variable_index);
      D3D11_SHADER_VARIABLE_DESC variable_desc = {};
      variable->GetDesc(&variable_desc);
      D3D11_SHADER_TYPE_DESC type_desc = {};
      variable->GetType()->GetDesc(&type_desc);
      buffer.offsets[variable_desc.Name] = variable_desc.StartOffset;
      const bool integer = type_desc.Type == D3D_SVT_INT || type_desc.Type == D3D_SVT_UINT || type_desc.Type == D3D_SVT_BOOL;
      if (frame->by_name) {
        rng.seed(seed + NameHash(std::format("{}/{}", bind.Name, variable_desc.Name)));
      }
      for (UINT offset = 0; offset + 4 <= variable_desc.Size; offset += 4) {
        // Integers 1 (counts, flags: no endless loop), floats random.
        const float value = std::uniform_real_distribution<float>(0.1f, 0.9f)(rng);
        const uint32_t one = 1;
        std::memcpy(buffer.bytes.data() + variable_desc.StartOffset + offset, integer ? static_cast<const void*>(&one) : &value, 4);
      }
    }
    if (varied) {
      // [OURS] A partial fog (W6b / W8: "fog on"): distance fog about 0.28 and its colour blend about 0.28, no height
      // fog, no clear zone (the forward fog: 0F7F49E2 L679-718, FE95FFF8 L761-802).
      for (const auto& [name, value] : std::array<std::pair<const char*, float>, 6>{{{"g_fog_distance_start", 0.4f},
                                                                                     {"g_fog_distance_strength", 0.5f},
                                                                                     {"g_fog_distance_scale", 0.5f},
                                                                                     {"g_fog_height_strength", 0.f},
                                                                                     {"g_fog_colour_blend", 0.5f},
                                                                                     {"g_fog_clear_distance", 0.01f}}}) {
        buffer.Put(name, 0, value);
      }
    }
    if (kind == FrameKind::VARIED_LDR || kind == FrameKind::RESEED) buffer.Put("g_hdr_on", 0, 0.f);
    if (captured) {
      for (const auto& constant : CAPTURED_CONSTANTS) {
        if (frame->names.back() != constant.buffer || std::string_view(constant.variable) == "camera_position") continue;
        for (UINT word = 0; word < constant.words.size(); ++word) buffer.Put(constant.variable, 4 * word, std::bit_cast<float>(constant.words[word]));
      }
    }
    if (glint) {
      // The view direction whose mirror in the up plane is the way to the sun: (sun.x, -sun.y, sun.z).
      for (UINT component = 0; component < 3; ++component) {
        buffer.Put("camera_position", 4 * component, 1000.f * (component == 1 ? -SUN[component] : SUN[component]));
      }
      for (UINT at = 0; at < 16; ++at) buffer.Put("inv_view_projection", 4 * at, (at % 5 == 0) ? 1.f : 0.f);
    }
    frame->buffers.push_back(std::move(buffer));
  }
  frame->flat_textures = glint;
  return true;
}

ComPtr<ID3D11ShaderResourceView> Texture(UINT width, UINT height, UINT layers, bool cube, DXGI_FORMAT format, const std::vector<float>& values) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = layers, .Format = format, .SampleDesc = {1, 0},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                     .MiscFlags = cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u};
  const UINT texel = (format == DXGI_FORMAT_R32_FLOAT) ? 4 : 16;
  std::vector<D3D11_SUBRESOURCE_DATA> init(layers);
  for (UINT layer = 0; layer < layers; ++layer) {
    init[layer] = {.pSysMem = values.data() + (size_t{layer} * width * height * texel / 4), .SysMemPitch = width * texel};
  }
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(device->CreateTexture2D(&desc, init.data(), &texture))) return {};
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

// A resource's words, read back (a texture's rows of W 32-bit texels); empty: not read.
std::vector<uint32_t> ReadWords(ID3D11Resource* resource) {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11Resource> staging;
  UINT bytes = 0;
  if (SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&buffer)))) {
    D3D11_BUFFER_DESC desc = {};
    buffer->GetDesc(&desc);
    bytes = desc.ByteWidth;
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> made;
    if (FAILED(device->CreateBuffer(&staging_desc, nullptr, &made))) return {};
    const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(made.Get(), 0, 0, 0, 0, buffer.Get(), 0, &box);
    staging = made;
  } else if (SUCCEEDED(resource->QueryInterface(IID_PPV_ARGS(&texture)))) {
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> made;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &made))) return {};
    context->CopyResource(made.Get(), texture.Get());
    staging = made;
  } else {
    return {};
  }
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::vector<uint32_t> words;
  if (buffer) {
    words.resize(bytes / 4);
    std::memcpy(words.data(), mapped.pData, size_t{bytes / 4} * 4);
  } else {
    words.resize(size_t{W} * H);
    for (UINT y = 0; y < H; ++y) std::memcpy(words.data() + (size_t{y} * W), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), W * 4);
  }
  context->Unmap(staging.Get(), 0);
  return words;
}

enum class Atlas : uint8_t { LIT, SHADOWED, HALF };
constexpr std::array<const char*, 4> ATLAS_NAMES = {"g_tShadowBuffer", "g_tShadowBuffer_SM50", "g_tHardShadowBuffer_SM41", "sHardShadowBuffer"};
constexpr uint32_t EMPTY_HEAD = 0xFFFFFFFF;  // 6FB93650's empty list (I0's EMPTY_HEAD)

// A draw's values: every render target channel, or (the OIT rows, no render target) its UAVs' node words.
struct Values {
  std::vector<float> floats;
  std::vector<uint32_t> words;
};

// W3P's visibility at a pixel, in quarters: it changes with x and with y, and otherwise with each.
constexpr size_t Quarters(size_t x, size_t y) { return (x + (2 * y) + (y / 4)) % 4; }
// W3P's and W10P's must-fails: that picture with x and y exchanged, and one texel off.
constexpr size_t Exchanged(size_t x, size_t y) { return Quarters(y, x); }
constexpr size_t OneOff(size_t x, size_t y) { return Quarters(x + 1, y); }

// Each pixel's render target values from the draw at its visibility (`quarters`): `at_quarter` at 0, 0.25, 0.5 and 0.75.
Values PictureOf(std::span<const Values> at_quarter, size_t (*quarters)(size_t x, size_t y)) {
  Values values = at_quarter[0];
  for (size_t at = 0; at < values.floats.size(); ++at) {
    const size_t pixel = (at / 4) % (size_t{W} * H);
    values.floats[at] = at_quarter[quarters(pixel % W, pixel / W)].floats.at(at);
  }
  return values;
}

// One draw over the W x H target: the atlas `atlas`, t49 at `occlusion` (< 0: unbound; PICTURE: 1 - W3P's visibility a
// pixel), t50 at `tint` (< 0: unbound),
// shadowmap_PS inside the first of four splits far from their fades (`in_range`) or with no split. Empty: not run.
constexpr float PICTURE = 2.f;
Values Run(const Frame& frame, ID3D11PixelShader* shader, Atlas atlas, float occlusion, bool in_range, float tint = -1.f) {
  std::array<ComPtr<ID3D11ShaderResourceView>, 64> views = {};
  std::array<ID3D11SamplerState*, 16> samplers = {};
  // The OIT rows' UAVs as the game's clears leave them [OURS]: the lists' heads empty, every counter 0, the AOIT clear
  // mask set (1: each pixel's first fragment), the rest 0. A counter's buffer holds the lists' budget (the screen x 8 a
  // pixel: 6FB93650 L935-938) and more.
  constexpr UINT NODES = (W * H * 8) + 8;
  std::array<ComPtr<ID3D11UnorderedAccessView>, D3D11_PS_CS_UAV_REGISTER_COUNT> uavs = {};
  std::array<ComPtr<ID3D11Resource>, D3D11_PS_CS_UAV_REGISTER_COUNT> uav_resources = {};
  std::array<D3D_SHADER_INPUT_TYPE, D3D11_PS_CS_UAV_REGISTER_COUNT> uav_types = {};
  std::array<UINT, D3D11_PS_CS_UAV_REGISTER_COUNT> uav_strides = {};
  UINT uav_count = 0;
  constexpr UINT ATLAS = 64;
  for (size_t index = 0; index < frame.binds.size(); ++index) {
    const auto& bind = frame.binds[index];
    if (bind.Type == D3D_SIT_SAMPLER) {
      samplers[bind.BindPoint] = ((bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0) ? comparison.Get() : point_clamp.Get();
      continue;
    }
    if (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS
        || bind.Type == D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER) {
      if (bind.BindPoint >= uavs.size()) return {};
      const bool raw = bind.Type == D3D_SIT_UAV_RWBYTEADDRESS;
      const bool counter = bind.Type == D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER;
      D3D11_UNORDERED_ACCESS_VIEW_DESC view_desc = {};
      ComPtr<ID3D11Resource> resource;
      if (bind.Type == D3D_SIT_UAV_RWTYPED) {
        if (bind.Dimension != D3D_SRV_DIMENSION_TEXTURE2D || bind.ReturnType != D3D_RETURN_TYPE_UINT) return {};
        const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {1, 0},
                                           .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
        const std::vector<uint32_t> set(size_t{W} * H, 1u);
        const D3D11_SUBRESOURCE_DATA init = {.pSysMem = set.data(), .SysMemPitch = W * 4};
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(device->CreateTexture2D(&desc, &init, &texture))) return {};
        resource = texture;
        view_desc.Format = DXGI_FORMAT_R32_UINT;
        view_desc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
      } else {
        // A structured buffer's stride: the reflection's NumSamples there.
        const UINT stride = raw ? 4 : bind.NumSamples;
        if (stride == 0 || stride % 4 != 0 || stride > 2048) return {};
        const UINT elements = counter ? NODES : (W * H);
        const std::vector<uint32_t> fill(size_t{elements} * stride / 4, raw ? EMPTY_HEAD : 0u);
        const D3D11_BUFFER_DESC desc = {.ByteWidth = elements * stride, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                        .MiscFlags = static_cast<UINT>(raw ? D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS : D3D11_RESOURCE_MISC_BUFFER_STRUCTURED),
                                        .StructureByteStride = raw ? 0 : stride};
        const D3D11_SUBRESOURCE_DATA init = {.pSysMem = fill.data()};
        ComPtr<ID3D11Buffer> buffer;
        if (FAILED(device->CreateBuffer(&desc, &init, &buffer))) return {};
        resource = buffer;
        view_desc.Format = raw ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN;
        view_desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        view_desc.Buffer = {.FirstElement = 0, .NumElements = elements,
                            .Flags = raw ? static_cast<UINT>(D3D11_BUFFER_UAV_FLAG_RAW) : (counter ? static_cast<UINT>(D3D11_BUFFER_UAV_FLAG_COUNTER) : 0u)};
        uav_strides[bind.BindPoint] = stride;
      }
      if (FAILED(device->CreateUnorderedAccessView(resource.Get(), &view_desc, &uavs[bind.BindPoint]))) return {};
      uav_resources[bind.BindPoint] = resource;
      uav_types[bind.BindPoint] = bind.Type;
      uav_count = std::max(uav_count, bind.BindPoint + 1);
      continue;
    }
    if (bind.Type != D3D_SIT_TEXTURE || bind.BindPoint >= views.size()) continue;
    const bool array = bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY;
    const bool is_atlas = std::ranges::find(ATLAS_NAMES, frame.names[index]) != ATLAS_NAMES.end();
    auto& made = frame.textures[(index * 4) + (is_atlas ? 1 + static_cast<size_t>(atlas) : 0)];
    if (made) {
      views[bind.BindPoint] = made;
      continue;
    }
    if (is_atlas) {
      const UINT layers = array ? 4 : 1;
      const size_t channels = frame.replicate_atlas ? 4 : 1;
      std::vector<float> texels(size_t{ATLAS} * ATLAS * layers * channels);
      for (size_t at = 0; at < texels.size(); ++at) {
        const size_t texel = at / channels;
        const bool lit = (atlas == Atlas::LIT) || (atlas == Atlas::HALF && ((texel % ATLAS) + (texel / ATLAS)) % 2 == 0);
        texels[at] = lit ? 1e30f : -1e30f;
      }
      made = views[bind.BindPoint] = Texture(ATLAS, ATLAS, layers, false, frame.replicate_atlas ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32_FLOAT, texels);
      continue;
    }
    std::mt19937 rng(640 + (frame.by_name ? NameHash(frame.names[index]) : static_cast<uint32_t>(index)));
    const auto random = [&](size_t count) {
      std::vector<float> values(count);
      for (float& value : values) value = frame.flat_textures ? 0.5f : std::uniform_real_distribution<float>(0.f, 1.f)(rng);
      return values;
    };
    switch (bind.Dimension) {
      case D3D_SRV_DIMENSION_TEXTURE2D:
      case D3D_SRV_DIMENSION_TEXTURE2DARRAY:
        made = views[bind.BindPoint] = Texture(W, H, array ? 4 : 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, random(size_t{W} * H * 4 * (array ? 4 : 1)));
        break;
      case D3D_SRV_DIMENSION_TEXTURECUBE:
        made = views[bind.BindPoint] = Texture(8, 8, 6, true, DXGI_FORMAT_R32G32B32A32_FLOAT, random(size_t{8} * 8 * 4 * 6));
        break;
      case D3D_SRV_DIMENSION_TEXTURE3D: {
        const D3D11_TEXTURE3D_DESC desc = {.Width = 8, .Height = 8, .Depth = 8, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                           .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
        const auto texels = random(size_t{8} * 8 * 8 * 4);
        const D3D11_SUBRESOURCE_DATA init = {.pSysMem = texels.data(), .SysMemPitch = 8 * 16, .SysMemSlicePitch = 8 * 8 * 16};
        ComPtr<ID3D11Texture3D> texture;
        device->CreateTexture3D(&desc, &init, &texture);
        device->CreateShaderResourceView(texture.Get(), nullptr, &made);
        views[bind.BindPoint] = made;
        break;
      }
      default:
        break;
    }
  }
  if (occlusion >= 0.f) {
    std::vector<float> texels(size_t{W} * H, occlusion);
    for (size_t pixel = 0; occlusion == PICTURE && pixel < texels.size(); ++pixel) {
      texels[pixel] = 1.f - (0.25f * static_cast<float>(Quarters(pixel % W, pixel / W)));
    }
    views[ambient_patch::MASK_SLOT] = Texture(W, H, 1, false, DXGI_FORMAT_R32_FLOAT, texels);
  }
  if (tint >= 0.f) {
    views[ambient_patch::TINT_SLOT] = Texture(W, H, 1, false, DXGI_FORMAT_R32G32B32A32_FLOAT, std::vector<float>(size_t{W} * H * 4, tint));
  }
  std::vector<ComPtr<ID3D11Buffer>> made;
  for (Buffer buffer : frame.buffers) {
    buffer.Put("g_iSplitCount", 0, in_range ? 4.f : 0.f);
    for (UINT split = 0; split < 5; ++split) buffer.Put("g_split_distances", 16 * split, 1e6f * static_cast<float>(split));
    for (UINT split = 0; split < 4; ++split) {
      for (UINT component = 0; component < 4; ++component) {
        buffer.Put("g_split_uv_texture_bounds", (16 * split) + (4 * component), (component < 2) ? -1e30f : 1e30f);
      }
    }
    buffer.Put("g_fFadeRange", 0, 0.f);
    buffer.Put("g_fFadeRange", 4, 0.1f);
    // camera_VS_PS's clip rectangle (the forward passes discard outside it: min xy, max zw) open: the whole view.
    for (UINT component = 0; component < 4; ++component) buffer.Put("g_clip_rect", 4 * component, (component < 2) ? -1e30f : 1e30f);
    // The screen size the target's (the OIT lists' heads at y x size.x + x and their budget, the screen's UV from vPos).
    for (const auto& [offset, value] : std::array<std::pair<UINT, float>, 4>{{{0, W}, {4, H}, {8, 1.f / W}, {12, 1.f / H}}}) {
      buffer.Put("g_screen_size", offset, value);
    }
    // The sun shines down (the light's direction y < 0: an up-facing surface is sun-lit, -sun_direction . n > 0; the
    // water's sun glint runs only there).
    for (const char* name : {"sun_direction", "g_shadow_light_direction"}) {
      for (UINT component = 0; component < 3; ++component) buffer.Put(name, 4 * component, SUN[component]);
    }
    buffer.bytes.resize(std::max<size_t>(16, (buffer.bytes.size() + 15) / 16 * 16));
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(buffer.bytes.size()), .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA init = {.pSysMem = buffer.bytes.data()};
    made.emplace_back();
    device->CreateBuffer(&desc, &init, &made.back());
    context->PSSetConstantBuffers(buffer.slot, 1, made.back().GetAddressOf());
  }
  // A row with render targets and UAVs both: none in the census (its UAV slots would follow the targets).
  if (uav_count != 0 && frame.targets != 0) return {};
  D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                               .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  std::vector<ComPtr<ID3D11Texture2D>> textures(frame.targets);
  std::vector<ComPtr<ID3D11RenderTargetView>> targets(frame.targets);
  std::vector<ID3D11RenderTargetView*> raw_targets(frame.targets);
  const float clear[4] = {-7.f, -7.f, -7.f, -7.f};
  for (UINT index = 0; index < frame.targets; ++index) {
    device->CreateTexture2D(&desc, nullptr, &textures[index]);
    device->CreateRenderTargetView(textures[index].Get(), nullptr, &targets[index]);
    context->ClearRenderTargetView(targets[index].Get(), clear);
    raw_targets[index] = targets[index].Get();
  }
  std::array<ID3D11ShaderResourceView*, 64> raw_views = {};
  for (size_t index = 0; index < views.size(); ++index) raw_views[index] = views[index].Get();
  context->PSSetShaderResources(0, static_cast<UINT>(raw_views.size()), raw_views.data());
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  if (uav_count != 0) {
    std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> raw_uavs = {};
    for (size_t slot = 0; slot < uavs.size(); ++slot) raw_uavs[slot] = uavs[slot].Get();
    const std::array<UINT, D3D11_PS_CS_UAV_REGISTER_COUNT> counts = {};
    context->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, uav_count, raw_uavs.data(), counts.data());
  } else {
    context->OMSetRenderTargets(frame.targets, raw_targets.data(), nullptr);
  }
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(W), .Height = static_cast<float>(H), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(frame.vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(frame.vertices, 0);
  Values values;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  for (UINT index = 0; index < frame.targets; ++index) {
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&desc, nullptr, &staging);
    context->CopyResource(staging.Get(), textures[index].Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    const size_t at = values.floats.size();
    values.floats.resize(at + (size_t{W} * H * 4));
    for (UINT y = 0; y < H; ++y) {
      std::memcpy(values.floats.data() + at + (size_t{y} * W * 4), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), W * 16);
    }
    context->Unmap(staging.Get(), 0);
  }
  // The UAVs' words. A counter's buffer: its count, then its elements as a set (sorted). The linked lists (a raw heads
  // buffer and a 12-byte node buffer with its counter, 6FB93650: {colour, depth << 8 | alpha, next}): each pixel's list
  // length and its nodes' colour and depth words as a set, or its head where it has no node (empty, past the budget).
  const auto count_of = [](ID3D11UnorderedAccessView* view) -> uint32_t {
    const D3D11_BUFFER_DESC count_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> count;
    if (FAILED(device->CreateBuffer(&count_desc, nullptr, &count))) return UINT32_MAX;
    context->CopyStructureCount(count.Get(), 0, view);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(count.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return UINT32_MAX;
    const uint32_t value = *static_cast<const uint32_t*>(mapped.pData);
    context->Unmap(count.Get(), 0);
    return value;
  };
  UINT heads_slot = UINT32_MAX;
  UINT nodes_slot = UINT32_MAX;
  UINT bound = 0;
  for (UINT slot = 0; slot < uav_count; ++slot) {
    if (!uavs[slot]) continue;
    ++bound;
    if (uav_types[slot] == D3D_SIT_UAV_RWBYTEADDRESS) heads_slot = slot;
    if (uav_types[slot] == D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER && uav_strides[slot] == 12) nodes_slot = slot;
  }
  if (bound == 2 && heads_slot != UINT32_MAX && nodes_slot != UINT32_MAX) {
    const auto heads = ReadWords(uav_resources[heads_slot].Get());
    const auto nodes = ReadWords(uav_resources[nodes_slot].Get());
    const uint32_t allocated = count_of(uavs[nodes_slot].Get());
    if (heads.size() < size_t{W} * H || allocated == UINT32_MAX) return {};
    const uint32_t kept = std::min<uint32_t>(allocated, static_cast<uint32_t>(nodes.size() / 3));
    for (size_t pixel = 0; pixel < size_t{W} * H; ++pixel) {
      std::vector<std::pair<uint32_t, uint32_t>> list;
      for (uint32_t node = heads[pixel]; node < kept && list.size() < 64; node = nodes[(size_t{node} * 3) + 2]) {
        list.emplace_back(nodes[size_t{node} * 3], nodes[(size_t{node} * 3) + 1]);
      }
      std::ranges::sort(list);
      values.words.push_back(static_cast<uint32_t>(list.size()));
      if (list.empty()) values.words.push_back(heads[pixel]);
      for (const auto& [colour, depth] : list) values.words.insert(values.words.end(), {colour, depth});
    }
  } else {
    for (UINT slot = 0; slot < uav_count; ++slot) {
      if (!uavs[slot]) continue;
      auto words = ReadWords(uav_resources[slot].Get());
      if (words.empty()) return {};
      if (uav_types[slot] == D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER) {
        const uint32_t allocated = count_of(uavs[slot].Get());
        const size_t stride = uav_strides[slot] / 4;
        if (allocated == UINT32_MAX) return {};
        std::vector<std::vector<uint32_t>> elements;
        for (size_t element = 0; element < words.size() / stride; ++element) {
          elements.emplace_back(words.begin() + static_cast<ptrdiff_t>(element * stride), words.begin() + static_cast<ptrdiff_t>((element + 1) * stride));
        }
        std::ranges::sort(elements);
        values.words.push_back(allocated);
        for (const auto& element : elements) values.words.insert(values.words.end(), element.begin(), element.end());
      } else {
        values.words.insert(values.words.end(), words.begin(), words.end());
      }
    }
  }
  context->ClearState();
  context->Flush();
  return values;
}

// Values that differ (bit for bit) and the largest difference (a NaN against a number, or a word: infinite).
struct Apart {
  uint64_t values = 0;
  double largest = 0.0;
  double relative = 0.0;  // the largest difference over the second's value, or over 1 where that is under 1
};

Apart Compare(const Values& a, const Values& b) {
  Apart apart;
  if (a.floats.size() != b.floats.size() || a.words.size() != b.words.size() || (a.floats.empty() && a.words.empty())) {
    return {.values = UINT64_MAX, .largest = INFINITY, .relative = INFINITY};
  }
  for (size_t at = 0; at < a.floats.size(); ++at) {
    if (std::memcmp(&a.floats[at], &b.floats[at], 4) == 0) continue;
    ++apart.values;
    const double difference = (std::isnan(a.floats[at]) || std::isnan(b.floats[at])) ? INFINITY : std::fabs(static_cast<double>(a.floats[at]) - b.floats[at]);
    apart.largest = std::max(apart.largest, difference);
    apart.relative = std::max(apart.relative, std::isinf(difference) ? difference : difference / std::max(1.0, std::fabs(static_cast<double>(b.floats[at]))));
  }
  for (size_t at = 0; at < a.words.size(); ++at) {
    if (a.words[at] == b.words[at]) continue;
    ++apart.values;
    apart.largest = INFINITY;
    apart.relative = INFINITY;
  }
  return apart;
}

ComPtr<ID3D11PixelShader> Shader(std::span<const uint8_t> code) {
  ComPtr<ID3D11PixelShader> shader;
  if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader))) return {};
  return shader;
}

// W8's and W8T's shaders of one row beside its patch.
struct TintShaders {
  ComPtr<ID3D11PixelShader> reference;  // the sun terms' reads x (1 - W8_TINT), the fog's kept
  ComPtr<ID3D11PixelShader> reference_whole;  // an OIT row's (4 to 5 bits a channel in its node words): the same at t50 = 1
  // With a fog read alone: the reference at t50 = 0, and the two forms with the tint at every read.
  ComPtr<ID3D11PixelShader> reference_zero;
  ComPtr<ID3D11PixelShader> every_reference;
  ComPtr<ID3D11PixelShader> every_patch;
};

TintShaders MakeTintShaders(const std::vector<uint8_t>& code, bool shadowless, bool oit) {
  uint32_t fog_reads = 0;
  TintShaders shaders = {.reference = Shader(SunTermsTinted(code, W8_TINT, &fog_reads))};
  if (oit) {
    shaders.reference_whole = Shader(SunTermsTinted(code, 1.f, &fog_reads));
  }
  if (fog_reads != 0) {
    shaders.reference_zero = Shader(SunTermsTinted(code, 0.f, &fog_reads));
    shaders.every_reference = Shader(SunTermsTinted(code, W8_TINT, &fog_reads, true));
    shaders.every_patch = Shader(EveryReadPatch(code, shadowless));
  }
  return shaders;
}

// One frame's W8 / W8T: the patch at t50 = W8_TINT and visibility 1 against the reference, and that against the rest.
struct TintDraws {
  Apart bar;
  Apart control;  // the reference against the game: it moves the picture
  Apart zero;     // the reference at t50 = 0 against the game
  Apart every_reference;  // the patch against the reference with the tint at every read
  Apart every_patch;      // the patch with the tint at every read against the reference
};

TintDraws DrawTint(const Frame& frame, const TintShaders& shaders, ID3D11PixelShader* patched, const Values& game_lit) {
  const auto reference = Run(frame, shaders.reference.Get(), Atlas::LIT, -1.f, true);
  const auto ours = Run(frame, patched, Atlas::LIT, 0.f, true, W8_TINT);
  TintDraws draws = {.bar = Compare(ours, reference), .control = Compare(reference, game_lit)};
  if (shaders.reference_whole && draws.bar.values == 0 && draws.control.values == 0) {
    const auto whole = Run(frame, shaders.reference_whole.Get(), Atlas::LIT, -1.f, true);
    draws.bar = Compare(Run(frame, patched, Atlas::LIT, 0.f, true, 1.f), whole);
    draws.control = Compare(whole, game_lit);
  }
  if (shaders.reference_zero) {
    draws.zero = Compare(Run(frame, shaders.reference_zero.Get(), Atlas::LIT, -1.f, true), game_lit);
    draws.every_reference = Compare(ours, Run(frame, shaders.every_reference.Get(), Atlas::LIT, -1.f, true));
    draws.every_patch = Compare(Run(frame, shaders.every_patch.Get(), Atlas::LIT, 0.f, true, W8_TINT), reference);
  }
  return draws;
}

// The whole light's drawn bars (W1w, W10, W10P, W8w), those of the game's strengths (W6a, W6c, W10 apart) and the report
// beside the site form; the failures. `all`: every sun-lit row, else the waters (or `only`).
int WholeLight(const std::map<uint32_t, std::filesystem::path>& files, const std::set<uint32_t>& fog_rows, bool all,
               const std::set<uint32_t>& only) {
  using twattila::forward_census::ForwardFamily;
  using twattila::forward_census::ForwardKind;
  constexpr double SEEN = 1e-3;      // W10's and W8w's must-fails
  constexpr double REPORTED = 1e-4;  // the site form beside the whole light
  // W10's must-fail is another form by the row's class.
  enum RowClass : uint8_t { SKIN, WATER_WITH_MAP, NO_MAP, ORDER_OVERLAY, OTHER_READER, ROW_CLASSES };
  constexpr std::array<const char*, ROW_CLASSES> CLASS_NAMES = {"skins, the shadow at the site, v 0.5", "waters with a map, the shadow at the site, v 0",
                                                                "rows without a map, no patch, v 0", "seas with an order overlay, its read shadowed too, v 0", "other readers"};
  constexpr std::array<uint32_t, ROW_CLASSES> CLASS_ROWS = {400, 18, 758, 11, 852};
  // The skins on which one must-fail stays under SEEN on every frame: named in the report. Any other row, and any other
  // must-fail on these, that does not fire fails. SILENT_AT_SITE: the shadow at the site; SILENT_SQUARED: the squared reads
  // once; both: the two forms apart.
  constexpr std::array<uint32_t, 4> SILENT_AT_SITE = {0x0C228EF6, 0x153FEE18, 0x1D448952, 0x653428C4};
  constexpr std::array<uint32_t, 2> SILENT_SQUARED = {0x4FBA1780, 0x8618B70D};
  // The must-fails of the game's strengths, each on its rows.
  enum Strength : uint8_t { BARE_SHADOWED, NOT_SQUARED, NO_PATCH, NO_FLOOR, APART_SKINS, APART_WATERS, STRENGTHS };
  constexpr std::array<const char*, STRENGTHS> STRENGTH_NAMES = {
      "W6a must-fail (the bare read shadowed, v 0)", "W6a must-fail (the squared reads once, v 0.5)", "W6c must-fail (never-shadowed rows, no patch, v 0)",
      "W6c must-fail (never-shadowed rows, no floor, v 0)", "W10 apart (skins, the game's form in NVIDIA's place, v 0.5)", "W10 apart (waters, the game's form in NVIDIA's place, v 0)"};
  constexpr std::array<uint32_t, STRENGTHS> STRENGTH_ROWS = {9, 80, 13, 13, 480, 40};
  std::array<uint32_t, STRENGTHS> strength_rows = {};
  std::array<uint32_t, STRENGTHS> strength_fires = {};
  std::array<std::string, STRENGTHS> strength_misses;
  std::string unexpected;  // must-fails that did not fire on a row not named for them
  uint32_t game_rows = 0;
  std::array<uint32_t, ROW_CLASSES> class_rows = {};
  std::array<uint32_t, ROW_CLASSES> class_fires = {};
  std::array<std::string, ROW_CLASSES> class_misses;
  uint32_t rows = 0, w1_fires = 0, picture_rows = 0, picture_fires = 0, fog_drawn = 0, fog_fires = 0;
  int failures = 0;
  double most = 0.0;      // W10's, W10P's, W8w's and W6a's largest difference on a passing or failing frame
  std::string reported;   // OTHER_READER rows over REPORTED, each with its largest difference
  for (const auto& row : twattila::forward_census::FORWARD_ROWS) {
    if (row.kind == ForwardKind::NOT_SUN_LIT || !(only.empty() ? (all || row.family == ForwardFamily::WATER) : only.contains(row.hash))) continue;
    ++rows;
    const bool reader = row.kind == ForwardKind::READER;
    const auto nvidia_reads = Rule(row.hash, false);
    const auto game_reads = Rule(row.hash, true);
    const bool fog_row = reader && fog_rows.contains(row.hash);
    const RowClass row_class = !nvidia_reads.empty() ? ORDER_OVERLAY
                               : !reader ? NO_MAP
                               : (row.family == ForwardFamily::WATER) ? WATER_WITH_MAP
                               : std::ranges::binary_search(SKIN_READERS, row.hash) ? SKIN : OTHER_READER;
    const auto code = files.contains(row.hash) ? ReadBytes(files.at(row.hash)) : std::vector<uint8_t>();
    const auto game = Shader(code);
    const auto ours = Shader(ambient_patch::Patch(code, true, 1, true, true, true, 0, nvidia_reads));
    // The form without a rule for each read (an order overlay's must-fail); the game's form: at a reader's site, else by its rule.
    const auto every_read = nvidia_reads.empty() ? ours : Shader(ambient_patch::Patch(code, true, 1, true, true, true));
    const auto game_form = reader ? Shader(ambient_patch::Patch(code, true, 1, true, true))
                                : (game_reads.empty() ? game : Shader(ambient_patch::Patch(code, true, 1, true, true, true, 0, game_reads)));
    std::array<ComPtr<ID3D11PixelShader>, 5> references;  // v = 0, 0.25, 0.5, 0.75, 1
    TintShaders tint_shaders;
    uint32_t fog_reads = 0;
    // The reference of `reads` (empty: every read once) at visibility v.
    const auto reference_of = [&](std::span<const SunRead> reads, float v) {
      std::vector<float> factors;
      for (const auto& read : reads) factors.push_back(Factor(read, v));
      return Shader(SunTermsTinted(code, 1.f - v, &fog_reads, false, factors));
    };
    if (!code.empty()) {
      for (size_t index = 0; index < references.size(); ++index) {
        references[index] = reference_of(nvidia_reads, 0.25f * static_cast<float>(index));
      }
      if (fog_row) {
        tint_shaders = MakeTintShaders(code, true, row.family == ForwardFamily::OIT_FOLIAGE);
      }
    }
    // The game's strengths on a row without a map: its references, and at one visibility those of its must-fails (`asked`).
    std::array<ComPtr<ID3D11PixelShader>, 5> game_references;
    std::array<ComPtr<ID3D11PixelShader>, STRENGTHS> wrong_references;
    std::array<bool, STRENGTHS> asked = {};
    bool made = true;
    if (!code.empty() && !game_reads.empty()) {
      for (size_t index = 0; index < game_references.size(); ++index) {
        game_references[index] = reference_of(game_reads, 0.25f * static_cast<float>(index));
        made = made && game_references[index];
      }
      const auto own_reads = game_reads.first(game_reads.size() - fog_reads);  // the fog's is the last
      const auto wrong = [&](Strength strength, float v, auto&& from, SunRead to) {
        std::vector<SunRead> reads(game_reads.begin(), game_reads.end());
        std::ranges::replace_if(reads, from, to);
        asked[strength] = std::ranges::any_of(own_reads, from);
        wrong_references[strength] = reference_of(reads, v);
        made = made && wrong_references[strength];
      };
      wrong(BARE_SHADOWED, 0.f, [](const SunRead& read) { return read.first == 0; }, {uint8_t{1}, 0.f});
      wrong(NOT_SQUARED, 0.5f, [](const SunRead& read) { return read.first == 2; }, {uint8_t{1}, 0.f});
      wrong(NO_FLOOR, 0.f, [](const SunRead& read) { return read.second != 0.f; }, {uint8_t{1}, 0.f});
      asked[NO_FLOOR] = asked[NO_FLOOR] && row.kind == ForwardKind::NEVER_SHADOWED;
      asked[NO_PATCH] = row.kind == ForwardKind::NEVER_SHADOWED;
    }
    asked[APART_SKINS] = row_class == SKIN || (!game_reads.empty() && row.family == ForwardFamily::UNITS);
    asked[APART_WATERS] = row.family == ForwardFamily::WATER && (reader || !game_reads.empty());
    if (!game || !ours || !every_read || !game_form || std::ranges::any_of(references, [](const auto& shader) { return !shader; })
        || !made || (fog_row && !(tint_shaders.reference && tint_shaders.reference_zero && tint_shaders.every_reference && tint_shaders.every_patch))) {
      std::printf("  %08X whole light: a shader not made: FAIL\n", row.hash);
      ++failures;
      continue;
    }
    std::string text;
    const auto fail = [&](const std::string& note) {
      text += note + "; ";
      ++failures;
    };
    bool w1 = false, w10 = false, picture = false, w8 = false, has_targets = false;
    double apart_from_site = 0.0;
    std::array<double, STRENGTHS> strength = {};  // each must-fail's largest difference
    std::vector<FrameKind> frame_kinds(FRAME_KINDS.begin(), FRAME_KINDS.end());
    for (size_t frame_index = 0; frame_index < frame_kinds.size(); ++frame_index) {
      const FrameKind frame_kind = frame_kinds[frame_index];
      const char* tag = FRAME_NAMES[static_cast<size_t>(frame_kind)];
      const bool captured = frame_kind == FrameKind::CAPTURED || frame_kind == FrameKind::CAPTURED_GLINT;
      const auto size = [captured](const Apart& apart) { return captured ? apart.relative : apart.largest; };
      const auto hold = [&](const char* bar, const Apart& apart) {
        most = std::max(most, size(apart));
        if (size(apart) > TOLERANCE) fail(std::format("{} {}: {} values differ, at most {:.3g}", bar, tag, apart.values, size(apart)));
      };
      Frame frame;
      if (!MakeFrame(code, frame_kind, &frame)) {
        fail(std::format("{}: no frame", tag));
        break;
      }
      frame.replicate_atlas = std::string_view(row.builds).find("fetch4/") != std::string_view::npos;
      has_targets = frame.targets != 0;
      // W1w: unbound, the readers on three atlases; must fail: v 0.
      Values game_lit;
      for (const Atlas atlas : {Atlas::LIT, Atlas::SHADOWED, Atlas::HALF}) {
        if (!reader && atlas != Atlas::LIT) continue;
        const auto game_out = Run(frame, game.Get(), atlas, -1.f, true);
        if (const Apart apart = Compare(Run(frame, ours.Get(), atlas, -1.f, true), game_out); apart.values != 0) {
          fail(std::format("W1w {} atlas {}: {} values differ", tag, static_cast<int>(atlas), apart.values));
        }
        if (atlas == Atlas::LIT) game_lit = game_out;
      }
      const auto ours_zero = Run(frame, ours.Get(), Atlas::LIT, 1.f, true);
      w1 = w1 || Compare(ours_zero, game_lit).values != 0;
      // W10: each v against its reference; must fail: the row's other form.
      std::array<Values, 5> reference_out;
      Values ours_half;
      for (size_t index = 0; index < references.size(); ++index) {
        reference_out[index] = Run(frame, references[index].Get(), Atlas::LIT, -1.f, true);
        const auto out = (index == 0) ? ours_zero : Run(frame, ours.Get(), Atlas::LIT, 1.f - (0.25f * static_cast<float>(index)), true);
        hold(std::format("W10 v {}", 0.25f * static_cast<float>(index)).c_str(), Compare(out, reference_out[index]));
        if (index == 2) ours_half = out;
      }
      if (row_class == ORDER_OVERLAY) {
        w10 = w10 || size(Compare(Run(frame, every_read.Get(), Atlas::LIT, 1.f, true), reference_out[0])) > SEEN;
      } else if (row_class == NO_MAP) {
        w10 = w10 || size(Compare(game_lit, reference_out[0])) > SEEN;
      } else if (row_class == SKIN) {
        w10 = w10 || size(Compare(Run(frame, game_form.Get(), Atlas::LIT, 0.5f, true), reference_out[2])) > SEEN;
      } else {
        const double at_zero = size(Compare(Run(frame, game_form.Get(), Atlas::LIT, 1.f, true), ours_zero));
        w10 = w10 || row_class == OTHER_READER || at_zero > SEEN;
        if (row_class == OTHER_READER) {
          apart_from_site = std::max({apart_from_site, at_zero, size(Compare(Run(frame, game_form.Get(), Atlas::LIT, 0.5f, true), ours_half))});
        }
      }
      // W6a and W6c: the game's strengths at each v; must fail: a read's strength left out. W10 apart: the two forms.
      if (!game_reads.empty()) {
        std::array<Values, 5> game_out;
        for (size_t index = 0; index < game_out.size(); ++index) {
          const float v = 0.25f * static_cast<float>(index);
          game_out[index] = Run(frame, game_form.Get(), Atlas::LIT, 1.f - v, true);
          hold(std::format("W6a v {}", v).c_str(), Compare(game_out[index], Run(frame, game_references[index].Get(), Atlas::LIT, -1.f, true)));
        }
        for (const Strength at : {BARE_SHADOWED, NOT_SQUARED, NO_FLOOR}) {
          if (!asked[at]) continue;
          strength[at] = std::max(strength[at], size(Compare(game_out[(at == NOT_SQUARED) ? 2 : 0], Run(frame, wrong_references[at].Get(), Atlas::LIT, -1.f, true))));
        }
        strength[NO_PATCH] = std::max(strength[NO_PATCH], size(Compare(game_lit, game_out[0])));
        strength[APART_SKINS] = std::max(strength[APART_SKINS], size(Compare(game_out[2], ours_half)));
        strength[APART_WATERS] = std::max(strength[APART_WATERS], size(Compare(game_out[0], ours_zero)));
      } else if (asked[APART_SKINS]) {
        strength[APART_SKINS] = std::max(strength[APART_SKINS], size(Compare(Run(frame, game_form.Get(), Atlas::LIT, 0.5f, true), ours_half)));
      } else if (asked[APART_WATERS]) {
        strength[APART_WATERS] = std::max(strength[APART_WATERS], size(Compare(Run(frame, game_form.Get(), Atlas::LIT, 1.f, true), ours_zero)));
      }
      // W10P: each pixel its own v; must fail: x and y exchanged, and one texel off.
      if (frame.targets != 0) {
        const Values pictured = Run(frame, ours.Get(), Atlas::LIT, PICTURE, true);
        hold("W10P", Compare(pictured, PictureOf(reference_out, Quarters)));
        picture = picture
                  || (size(Compare(pictured, PictureOf(reference_out, Exchanged))) > TOLERANCE
                      && size(Compare(pictured, PictureOf(reference_out, OneOff))) > TOLERANCE);
      }
      // W8w: v 1, t50 0.25; must fail: the tint on the fog's read too.
      if (fog_row) {
        const TintDraws draws = DrawTint(frame, tint_shaders, ours.Get(), game_lit);
        hold("W8w", draws.bar);
        w8 = w8 || size(draws.every_patch) > SEEN;
      }
      // The other frames for a row these left blind, the captured one for every row.
      bool fired = w1 && w10 && (picture || !has_targets) && (w8 || !fog_row);
      for (size_t index = 0; index < STRENGTHS; ++index) fired = fired && (strength[index] > SEEN || !asked[index]);
      if (frame_index + 1 == FRAME_KINDS.size()) {
        if (!fired) {
          frame_kinds.insert(frame_kinds.end(), {FrameKind::GLINT, FrameKind::RESEED});
        }
        frame_kinds.push_back(FrameKind::CAPTURED);
      } else if (frame_kind == FrameKind::CAPTURED && !fired) {
        frame_kinds.push_back(FrameKind::CAPTURED_GLINT);
      }
    }
    if (!w1) fail("W1w MUST-FAIL: v 0 equal");
    w1_fires += w1 ? 1 : 0;
    game_rows += game_reads.empty() ? 0 : 1;
    for (size_t index = 0; index < STRENGTHS; ++index) {
      if (!asked[index]) continue;
      ++strength_rows[index];
      strength_fires[index] += (strength[index] > SEEN) ? 1 : 0;
      if (strength[index] > SEEN) continue;
      strength_misses[index] += std::format(" {:08X} ({:.2g})", row.hash, strength[index]);
      const bool named = (index == NOT_SQUARED || index == APART_SKINS) && std::ranges::count(SILENT_SQUARED, row.hash) != 0;
      if (!named && !(index == APART_SKINS && std::ranges::count(SILENT_AT_SITE, row.hash) != 0)) unexpected += std::format(" {:08X}", row.hash);
    }
    ++class_rows[row_class];
    class_fires[row_class] += w10 ? 1 : 0;
    if (!w10) {
      class_misses[row_class] += std::format(" {:08X}", row.hash);
      if (row_class != SKIN || std::ranges::count(SILENT_AT_SITE, row.hash) == 0) unexpected += std::format(" {:08X}", row.hash);
    }
    if (has_targets) {
      ++picture_rows;
      picture_fires += picture ? 1 : 0;
      if (!picture) fail("W10P MUST-FAIL: the picture with x and y exchanged, or one texel off, passes");
    }
    if (fog_row) {
      ++fog_drawn;
      fog_fires += w8 ? 1 : 0;
      if (!w8) fail("W8w MUST-FAIL: the every-read tint within 1e-3 of the reference");
    }
    if (row_class == OTHER_READER && apart_from_site > REPORTED) reported += std::format(" {:08X} {:.2g}", row.hash, apart_from_site);
    if (!text.empty() || !only.empty()) {
      std::printf("  %08X whole light%s: %s\n", row.hash, game_reads.empty() ? "" : " and the game's strengths", text.empty() ? "pass" : (text + "FAIL").c_str());
    }
  }
  std::printf("Whole light: %u rows; W1w's must-fail fires on %u; W10, W10P, W8w and W6a (%u rows) differ by at most %.3g\n",
              rows, w1_fires, game_rows, most);
  if (all && game_rows != RULED_ROWS) {
    std::printf("  W6a: want %u rows: FAIL\n", RULED_ROWS);
    ++failures;
  }
  for (size_t index = 0; index < STRENGTHS; ++index) {
    const bool count_differs = all && strength_rows[index] != STRENGTH_ROWS[index];
    std::printf("  %s: over 1e-3 on %u of %u rows (want %u)%s%s%s\n", STRENGTH_NAMES[index], strength_fires[index], strength_rows[index], STRENGTH_ROWS[index],
                strength_misses[index].empty() ? "" : ", not on", strength_misses[index].c_str(), count_differs ? ": FAIL" : "");
    failures += count_differs ? 1 : 0;
  }
  for (size_t index = 0; index < ROW_CLASSES; ++index) {
    const bool count_differs = all && class_rows[index] != CLASS_ROWS[index];
    if (index == OTHER_READER) {
      std::printf("  %s: %u rows%s; the site form and the whole light more than 1e-4 apart at v 0 or 0.5 on %td:%s\n", CLASS_NAMES[index], class_rows[index],
                  count_differs ? " (want 852): FAIL" : "", std::ranges::count(reported, ' ') / 2, reported.c_str());
    } else {
      std::printf("  W10 must-fail (%s): over 1e-3 on %u of %u rows (want %u)%s%s%s\n", CLASS_NAMES[index], class_fires[index], class_rows[index],
                  CLASS_ROWS[index], class_misses[index].empty() ? "" : ", not on", class_misses[index].c_str(), count_differs ? ": FAIL" : "");
    }
    failures += count_differs ? 1 : 0;
  }
  if (!unexpected.empty()) {
    std::printf("  a must-fail of W10, W6a or W6c does not fire on%s: FAIL\n", unexpected.c_str());
    ++failures;
  }
  std::printf("  W10P must-fail: fires on %u of %u render target rows; W8w: %u readers with a fog read, its must-fail fires on %u\n",
              picture_fires, picture_rows, fog_drawn, fog_fires);
  if (all && fog_drawn != FOG_KINDS[0]) {
    std::printf("  W8w: want %u readers: FAIL\n", FOG_KINDS[0]);
    ++failures;
  }
  std::printf("Whole light: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures;
}

// The device, its context and the samplers; false: none.
bool CreateDevice() {
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                               nullptr, &context))) {
    std::printf("no device: FAIL\n");
    return false;
  }
  D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, &point_clamp);
  sampler_desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
  sampler_desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
  device->CreateSamplerState(&sampler_desc, &comparison);
  return true;
}

// The census rows' bytes by hash: the site rows', then the dumps' and the packs'.
std::map<uint32_t, std::filesystem::path> CensusFiles(const std::vector<Reader>& readers, const std::filesystem::path& dumps,
                                                      const std::filesystem::path& packs) {
  std::map<uint32_t, std::filesystem::path> files;
  for (const auto& reader : readers) files[reader.hash] = reader.bytes;
  for (const auto& folder : {dumps / "dump_shader_twattila_pack", packs / "twattila", packs / "twattila_tdd"}) AddShaderFiles(folder / "cso", &files);
  return files;
}

int Draws(const std::filesystem::path& site_rows, const std::filesystem::path& dumps, const std::filesystem::path& packs, bool all,
          const std::set<uint32_t>& only, const std::filesystem::path& fold_table) {
  if (!CreateDevice()) return 1;
  uint32_t unread = 0;
  const auto readers = Readers(site_rows, &unread);
  int failures = 0;
  if (unread != 0) {
    std::printf("site_rows.tsv: %u lines are no row (its fields changed?): FAIL\n", unread);
    ++failures;
  }
  uint32_t sites = 0, drawn_rows = 0, glint_rows = 0, census_readers = 0;
  std::string unproven;  // the census's readers with no site row (no site proof)
  for (const auto& row : twattila::forward_census::FORWARD_ROWS) {
    if (row.kind != twattila::forward_census::ForwardKind::READER) continue;
    ++census_readers;
    if (std::ranges::none_of(readers, [&row](const Reader& reader) { return reader.hash == row.hash; })) unproven += std::format(" {:08X}", row.hash);
  }
  // C3: the sun-lit rows' bytes, and each one's reads of the sun's colour left by the patch against the reference's fog reads.
  const auto files = CensusFiles(readers, dumps, packs);
  using twattila::forward_census::ForwardKind;
  std::set<uint32_t> fog_rows;
  // C3, then C3w: the whole light on every row, the readers' too.
  for (const bool whole_light : {false, true}) {
    const char* name = whole_light ? "C3w" : "C3";
    fog_rows.clear();
    uint32_t token_rows = 0, token_failures = 0, reads_left = 0;
    std::array<uint32_t, LOADED_SETS> fog_sets = {};
    std::array<uint32_t, 3> fog_kinds = {};
    for (const auto& row : twattila::forward_census::FORWARD_ROWS) {
      if (row.kind == ForwardKind::NOT_SUN_LIT) continue;
      ++token_rows;
      const bool shadowless = whole_light || row.kind != ForwardKind::READER;
      const auto code = files.contains(row.hash) ? ReadBytes(files.at(row.hash)) : std::vector<uint8_t>();
      const auto original = twattila::dxbc::Read(code);
      const auto patched = twattila::dxbc::Read(ambient_patch::Patch(code, true, 1, true, true, shadowless));
      uint32_t fog_reads = 0, temps = 0;
      ComPtr<ID3D11ShaderReflection> reflection;
      D3D11_SHADER_INPUT_BIND_DESC lighting = {};
      if (code.empty() || patched.tokens.empty() || SunTermsTinted(code, W8_TINT, &fog_reads).empty()
          || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))
          || FAILED(reflection->GetResourceBindingDescByName("lighting_VS_PS", &lighting))) {
        std::printf("  %s %08X: %s: FAIL\n", name, row.hash, code.empty() ? "no bytes" : (patched.tokens.empty() ? "the patch is empty" : "no reference"));
        ++token_failures;
        continue;
      }
      // An instruction's reads of lighting_VS_PS c1.
      const auto sun_reads = [&lighting](const std::vector<uint32_t>& tokens, size_t at) {
        uint32_t reads = 0;
        if ((tokens[at] & 0x7FF) == twattila::dxbc::OP_CUSTOMDATA) return reads;
        const size_t end = at + twattila::dxbc::Length(tokens, at);
        for (size_t operand_at = twattila::dxbc::internal::FirstOperand(tokens, at); operand_at < end;) {
          twattila::dxbc::Operand operand;
          if (twattila::dxbc::ParseOperand(tokens, operand_at, end, &operand) == 0) break;
          reads += (operand.type == 8 && operand.index[0] == lighting.BindPoint && operand.index[1] == 1) ? 1 : 0;
          operand_at += operand.length;
        }
        return reads;
      };
      const auto instruction = [](const std::vector<uint32_t>& tokens, size_t at) {
        return std::vector<uint32_t>(tokens.begin() + static_cast<ptrdiff_t>(at),
                                     tokens.begin() + static_cast<ptrdiff_t>(at + twattila::dxbc::Length(tokens, at)));
      };
      const auto original_list = Instructions(original.tokens, &temps);
      const auto patched_list = Instructions(patched.tokens, &temps);
      std::set<std::vector<uint32_t>> own_reads;  // the game's instructions with the sun's colour
      for (const size_t at : original_list) {
        if (sun_reads(original.tokens, at) != 0) own_reads.insert(instruction(original.tokens, at));
      }
      // The patch's own instructions: its loads where the code starts (t50's three, t49's four and with the whole light the
      // sun's colour x rT), and at a reader's site the scale.
      const size_t loads = shadowless ? 8 : 7;
      const bool added = patched_list.size() == original_list.size() + 8;
      // On the sun's colour all eight come before the game's own, which follow in their order.
      bool in_order = added;
      for (size_t index = 0; shadowless && in_order && index < original_list.size(); ++index) {
        in_order = ((patched.tokens[patched_list[index + loads]] ^ original.tokens[original_list[index]]) & 0x7FF) == 0;
      }
      uint32_t load_reads = 0, left = 0;
      bool own_tokens = true;
      for (size_t index = 0; index < patched_list.size(); ++index) {
        const uint32_t reads = sun_reads(patched.tokens, patched_list[index]);
        if (index < loads) {
          load_reads += reads;
        } else {
          left += reads;
          own_tokens = own_tokens && (reads == 0 || own_reads.contains(instruction(patched.tokens, patched_list[index])));
        }
      }
      const bool every_equal = twattila::dxbc::Read(EveryReadPatch(code, shadowless)).tokens == patched.tokens;
      reads_left += left;
      if (!in_order || left != fog_reads || load_reads != 1 || !own_tokens || every_equal != (fog_reads == 0)) {
        if (++token_failures <= 12) {
          std::printf("  %s %08X: %zu instructions added (want 8), %s, %u reads of the sun's colour left (the reference keeps %u), the load reads it %u times, %s tokens, the every-read tint's bytes %s: FAIL\n",
                      name, row.hash, patched_list.size() - original_list.size(), in_order ? "the game's in order" : "NOT all before the game's", left, fog_reads, load_reads, own_tokens ? "the game's" : "OTHER", every_equal ? "equal" : "differ");
        }
      }
      if (fog_reads == 0) continue;
      fog_rows.insert(row.hash);
      fog_sets[VANILLA_SET] += (row.set == twattila::forward_census::ForwardSet::VANILLA) ? 1 : 0;
      fog_sets[TDD_SET] += row.loads_with_tdd ? 1 : 0;
      ++fog_sets[UNION_SET];
      ++fog_kinds[static_cast<size_t>(row.kind)];
    }
    const bool tokens_pass = token_failures == 0 && token_rows == SUN_LIT_ROWS && reads_left == FOG_ROWS[UNION_SET] && fog_sets == FOG_ROWS && fog_kinds == FOG_KINDS;
    std::printf("%s: %u rows, %u reads of the sun's colour left; rows with a fog read %u / %u / %u (want %u / %u / %u), readers %u, twins %u, never shadowed %u; %u rows fail: %s\n",
                name, token_rows, reads_left, fog_sets[0], fog_sets[1], fog_sets[2], FOG_ROWS[0], FOG_ROWS[1], FOG_ROWS[2], fog_kinds[0], fog_kinds[1], fog_kinds[2],
                token_failures, tokens_pass ? "PASS" : "FAIL");
    failures += tokens_pass ? 0 : 1;
  }
  failures += ReadRules(fold_table, files);
  // Each row's results: drawn (`full`: on every bar); a bar failed; each control and must-fail fired on one frame at least.
  struct Result {
    bool site = false;
    bool compared = false;
    bool full = false;
    bool bar_failed = false;
    bool w1 = false;
    bool w2 = false;
    bool w2b = false;
    bool w3 = false;
    bool w3_reach = false;
    bool w3_picture = false;
    bool w4 = false;
    bool w8 = false;
    bool w8_tint = false;
    bool w8_every = false;
    double w8_most = 0.0;  // the every-read tint's largest distance to the reference
  };
  std::vector<Result> results(readers.size());
  std::vector<Result> captured_results(readers.size());  // on the captured frames alone
  std::set<std::string> classes;  // one row a class, set and build
  for (size_t reader_index = 0; reader_index < readers.size(); ++reader_index) {
    const Reader& reader = readers[reader_index];
    Result& result = results[reader_index];
    const auto code = ReadBytes(reader.bytes);
    if (code.empty()) {
      std::printf("  %08X: no bytes at %s: FAIL\n", reader.hash, reader.bytes.string().c_str());
      ++failures;
      continue;
    }
    const auto patched = ambient_patch::Patch(code, true, 1, true, true);
    const auto original = twattila::dxbc::Read(code);
    uint32_t temps = 0;
    const auto original_list = Instructions(original.tokens, &temps);
    const auto patched_program = twattila::dxbc::Read(patched);
    uint32_t patched_temps = 0;
    const auto patched_list = Instructions(patched_program.tokens, &patched_temps);
    const Scale scale = patched.empty() ? Scale{} : FindScale(patched_program.tokens, patched_list, temps);
    // The loads before the game's first instruction: rT's four, rC's three more where t50 is declared (its tint).
    bool tint = false;
    for (size_t at = 2; !patched_list.empty() && at < patched_list.front(); at += twattila::dxbc::Length(patched_program.tokens, at)) {
      tint = tint || ((patched_program.tokens[at] & 0x7FF) == 88 && patched_program.tokens[at + 2] == ambient_patch::TINT_SLOT);
    }
    const size_t loads = tint ? 7 : 4;
    const uint32_t expected = reader.ordinal;
    result.site = scale.ordinal != SIZE_MAX && scale.ordinal >= loads && scale.ordinal - loads == expected
                  && scale.component == reader.component && expected < original_list.size()
                  && std::equal(original.tokens.begin() + static_cast<ptrdiff_t>(original_list[expected]),
                                original.tokens.begin() + static_cast<ptrdiff_t>(original_list[expected] + twattila::dxbc::Length(original.tokens, original_list[expected])),
                                patched_program.tokens.begin() + static_cast<ptrdiff_t>(scale.site_at));
    sites += result.site ? 1 : 0;
    if (!result.site) {
      std::printf("  site %08X %s: S2's at %zd .%c, site_flow's ordinal %u .%c: FAIL\n", reader.hash, reader.set.c_str(),
                  scale.ordinal == SIZE_MAX ? -1 : static_cast<ptrdiff_t>(scale.ordinal - loads), "xyzw"[scale.component], expected,
                  "xyzw"[reader.component]);
      ++failures;
      continue;
    }
    // On every bar: the M rows, the comparison rows, W8's rows, one row a class, set and build; or all. The other rows with a
    // fog read on W1 and W8.
    const std::string& kind = reader.kind;
    const bool w8_row = std::ranges::find(W8_ROWS, reader.hash) != W8_ROWS.end() || reader.hash == W8_EXTRA;
    const bool fog_row = fog_rows.contains(reader.hash);
    const bool full = only.empty() ? (all || reader.m || reader.comparisons || w8_row || classes.insert(kind).second) : only.contains(reader.hash);
    if (!full && !(fog_row && only.empty())) continue;
    result.full = full;
    const auto game = Shader(code);
    const auto ours = Shader(patched);
    const auto todays = ambient_patch::Patch(code, true, 1, true, false);
    const auto todays_shader = Shader(todays);
    std::array<ComPtr<ID3D11PixelShader>, 4> forced;  // v = 0, 0.25, 0.5, 0.75
    for (size_t index = 0; index < forced.size(); ++index) {
      forced[index] = Shader(Forced(code, expected, reader.component, 0.25f * static_cast<float>(index)));
    }
    if (!game || !ours || std::ranges::any_of(forced, [](const auto& shader) { return !shader; })) {
      std::printf("  %08X: a shader not made: FAIL\n", reader.hash);
      ++failures;
      continue;
    }
    std::vector<std::string> notes;
    bool captured = false;  // the frame at hand is a captured one
    const auto fail = [&](const std::string& note) {
      notes.push_back(note);
      ++failures;
      (captured ? captured_results[reader_index] : result).bar_failed = true;
    };
    ComPtr<ID3D11PixelShader> today_scale;
    if (reader.m) {
      today_scale = Shader(TodaysScale(patched, temps));
      // A refusal at create counts as W4's failure (named).
      if (!today_scale) {
        notes.push_back("W4: today's scale refused at create (counts as its failure)");
        result.w4 = true;
        captured_results[reader_index].w4 = true;
      }
    }
    // W8 and W8T: t50's tint against the reference.
    TintShaders tint_shaders;
    if (tint || fog_row) {
      tint_shaders = MakeTintShaders(code, false, kind.starts_with("OIT_FOLIAGE"));
      if (!tint_shaders.reference || (fog_row && !(tint_shaders.reference_zero && tint_shaders.every_reference && tint_shaders.every_patch))) {
        fail("W8: a reference not made");
        tint_shaders = {};
      }
    }
    if (fog_row && !tint) fail("W8: the patch gives no tint");
    bool w4_w1 = false;
    std::string w3_moves;  // each frame's W3 control move (named where it misses)
    std::vector<FrameKind> frame_kinds(FRAME_KINDS.begin(), FRAME_KINDS.end());
    for (size_t frame_index = 0; frame_index < frame_kinds.size(); ++frame_index) {
      const FrameKind frame_kind = frame_kinds[frame_index];
      const char* tag = FRAME_NAMES[static_cast<size_t>(frame_kind)];
      captured = frame_kind == FrameKind::CAPTURED || frame_kind == FrameKind::CAPTURED_GLINT;
      // The frame's own result, and its measure of a difference.
      Result& hit = captured ? captured_results[reader_index] : result;
      const auto size = [captured](const Apart& apart) { return captured ? apart.relative : apart.largest; };
      Frame frame;
      if (!MakeFrame(code, frame_kind, &frame)) {
        fail(std::format("{}: no frame", tag));
        break;
      }
      frame.replicate_atlas = kind.find("fetch4/") != std::string::npos;
      hit.compared = true;
      // W1: unbound, three atlases; must fail: visibility 0.
      std::array<Values, 3> game_at;  // LIT, SHADOWED, HALF
      for (const Atlas atlas : {Atlas::LIT, Atlas::SHADOWED, Atlas::HALF}) {
        game_at[static_cast<size_t>(atlas)] = Run(frame, game.Get(), atlas, -1.f, true);
        const Apart apart = Compare(Run(frame, ours.Get(), atlas, -1.f, true), game_at[static_cast<size_t>(atlas)]);
        if (apart.values != 0) fail(std::format("W1 {} atlas {}: {} values differ", tag, static_cast<int>(atlas), apart.values));
      }
      const Values& game_lit = game_at[static_cast<size_t>(Atlas::LIT)];
      const Values& game_shadowed = game_at[static_cast<size_t>(Atlas::SHADOWED)];
      const auto ours_zero = Run(frame, ours.Get(), Atlas::LIT, 1.f, true);
      hit.w1 = hit.w1 || Compare(ours_zero, game_lit).values != 0;
      if (full) {
        // W2: in range, v = 0 on a lit atlas against the shadowed atlas; control: the inputs reach the shadow.
        if (Compare(game_lit, game_shadowed).values != 0) {
          hit.w2 = true;
          if (const Apart apart = Compare(ours_zero, game_shadowed); apart.values != 0) fail(std::format("W2 {}: {} values differ", tag, apart.values));
        }
        // W2b: no split, v = 0 on a lit atlas against the site set to 0; must fail: today's form (comparisons or empty).
        const auto forced_zero = Run(frame, forced[0].Get(), Atlas::LIT, -1.f, false);
        if (const Apart apart = Compare(Run(frame, ours.Get(), Atlas::LIT, 1.f, false), forced_zero); apart.values != 0) {
          fail(std::format("W2b {}: {} values differ", tag, apart.values));
        }
        const auto todays_out = Run(frame, todays_shader ? todays_shader.Get() : game.Get(), Atlas::LIT, todays_shader ? 1.f : -1.f, false);
        hit.w2b = hit.w2b || Compare(todays_out, forced_zero).values != 0;
        // W3: v = 0.25, 0.5, 0.75 against the site set to v.
        std::array<Values, 4> forced_out;
        for (size_t index = 1; index < forced.size(); ++index) {
          const float v = 0.25f * static_cast<float>(index);
          forced_out[index] = Run(frame, forced[index].Get(), Atlas::LIT, -1.f, true);
          const Apart apart = Compare(Run(frame, ours.Get(), Atlas::LIT, 1.f - v, true), forced_out[index]);
          if (size(apart) > TOLERANCE) fail(std::format("W3 {} v {}: {} values differ, at most {:.3g}", tag, v, apart.values, size(apart)));
        }
        // W3's reach (must fail: a visibility 0.0001 off) and W3P: each pixel its own v; must fail: the same picture's pixels
        // with x and y exchanged, and one texel off.
        if (frame.targets != 0) {
          hit.w3_reach = hit.w3_reach || size(Compare(Run(frame, ours.Get(), Atlas::LIT, 0.5f + 1e-4f, true), forced_out[2])) > TOLERANCE;
          forced_out[0] = Run(frame, forced[0].Get(), Atlas::LIT, -1.f, true);
          const Values pictured = Run(frame, ours.Get(), Atlas::LIT, PICTURE, true);
          if (const Apart apart = Compare(pictured, PictureOf(forced_out, Quarters)); size(apart) > TOLERANCE) {
            fail(std::format("W3P {}: {} values differ, at most {:.3g}", tag, apart.values, size(apart)));
          }
          hit.w3_picture = hit.w3_picture
                           || (size(Compare(pictured, PictureOf(forced_out, Exchanged))) > TOLERANCE
                               && size(Compare(pictured, PictureOf(forced_out, OneOff))) > TOLERANCE);
        } else {
          hit.w3_reach = true;
          hit.w3_picture = true;
        }
        // Control: the reference moves by more than ten times W3's tolerance at v = 0.5 (W3's pass is not within its noise).
        const Apart move = Compare(forced_out[2], game_lit);
        w3_moves += std::format(" {} {:.3g} ({} values)", tag, size(move), move.values);
        hit.w3 = hit.w3 || size(move) > 1e-5;
        // W4 (the M rows): today's scale fails W3 (and W1, noted).
        if (today_scale) {
          for (size_t index = 1; index < forced.size(); ++index) {
            const float v = 0.25f * static_cast<float>(index);
            hit.w4 = hit.w4 || size(Compare(Run(frame, today_scale.Get(), Atlas::LIT, 1.f - v, true), forced_out[index])) > TOLERANCE;
          }
          w4_w1 = w4_w1 || Compare(Run(frame, today_scale.Get(), Atlas::LIT, -1.f, true), game_lit).values != 0;
        }
      }
      // W8 (a fog read) or W8T, and W8's controls.
      if (tint_shaders.reference) {
        const TintDraws draws = DrawTint(frame, tint_shaders, ours.Get(), game_lit);
        if (size(draws.bar) > TOLERANCE) {
          fail(std::format("{} {}: {} values differ, at most {:.3g}", fog_row ? "W8" : "W8T", tag, draws.bar.values, size(draws.bar)));
        }
        if (draws.zero.values != 0) {
          fail(std::format("W8 {}: the reference at t50 0 differs from the game in {} values", tag, draws.zero.values));
        }
        hit.w8_tint = hit.w8_tint || draws.control.values != 0;
        hit.w8 = hit.w8 || size(draws.every_patch) > 1e-3;
        hit.w8_every = hit.w8_every || size(draws.every_reference) > TOLERANCE;
        hit.w8_most = std::max(hit.w8_most, size(draws.every_patch));
      } else {
        hit.w8_tint = true;
      }
      // GLINT and RESEED after the three on a row whose controls they left blind, then CAPTURED, and CAPTURED GLINT where that
      // leaves one blind.
      const bool fired = hit.w1 && (!w8_row || hit.w8) && (captured || hit.w8_tint)
                         && (!full || (hit.w2 && hit.w2b && hit.w3 && (!today_scale || hit.w4) && (captured || (hit.w3_reach && hit.w3_picture))));
      if (frame_index + 1 == FRAME_KINDS.size()) {
        if (!fired) {
          frame_kinds.insert(frame_kinds.end(), {FrameKind::GLINT, FrameKind::RESEED});
          ++glint_rows;
        }
        frame_kinds.push_back(FrameKind::CAPTURED);
      } else if (frame_kind == FrameKind::CAPTURED && !fired) {
        frame_kinds.push_back(FrameKind::CAPTURED_GLINT);
      }
    }
    captured = false;
    if (!result.compared) continue;
    ++drawn_rows;
    // The controls and must-fails on no frame: named (each a failure).
    const auto missed = [&](bool fired, const std::string& note) {
      if (fired) return;
      notes.push_back(note);
      ++failures;
    };
    missed(result.w1, "W1 CONTROL: t49 at visibility 0 equal");
    missed(!full || result.w2, "W2 CONTROL: lit and shadowed atlas alike");
    missed(!full || result.w2b, std::format("W2b CONTROL: today's {} equal", todays_shader ? "comparisons form" : "empty patch"));
    missed(!full || result.w3, "W3 CONTROL: the reference at v 0.5 moves the lit game by 1e-5 or less (at most:" + w3_moves + ")");
    missed(!full || result.w3_reach, "W3 MUST-FAIL: a visibility 0.0001 off passes W3's bar");
    missed(!full || result.w3_picture, "W3P MUST-FAIL: the picture with x and y exchanged, or one texel off, passes");
    missed(result.w8_tint, "W8 CONTROL: t50's tint moves nothing");
    if (reader.m) {
      missed(result.w4, "W4: today's scale passes W3");
      notes.push_back(std::format("W4: today's scale fails W3 {}, W1 {}", result.w4 ? "yes" : "NO", w4_w1 ? "yes" : "no"));
    }
    if (w8_row) {
      missed(result.w8, "W8 MUST-FAIL: the every-read tint within 1e-3 of the reference");
      missed(result.w8_every, "W8T MUST-FAIL: the reference with the fog's read tinted too passes the bar");
    }
    if (fog_row) {
      notes.push_back(std::format("W8: the every-read tint {:.3g} from the reference", result.w8_most));
    }
    std::string text = notes.empty() ? "pass" : "";
    for (const auto& note : notes) text += note + "; ";
    std::printf("  %08X %s%s%s%s%s%s: %s\n", reader.hash, full ? "" : "W1 W8 alone ", reader.m ? "M " : "", reader.comparisons ? "cmp " : "", w8_row ? "W8 " : "", kind.c_str(),
                reader.loads_with_tdd ? "" : " (not with TDD)", text.c_str());
  }
  // The rows with a fog read, the readers' and the shadowless ones': by loaded set below.
  struct FogRow {
    uint32_t hash = 0;
    std::array<bool, LOADED_SETS> sets = {};
    Result result;
  };
  std::vector<FogRow> fog_results;
  for (size_t index = 0; index < readers.size(); ++index) {
    if (!fog_rows.contains(readers[index].hash)) continue;
    fog_results.push_back({.hash = readers[index].hash, .sets = {readers[index].set == "VANILLA", readers[index].loads_with_tdd, true}, .result = results[index]});
  }
  for (const auto& row : twattila::forward_census::FORWARD_ROWS) {
    if (row.kind == ForwardKind::READER || !fog_rows.contains(row.hash)) continue;
    fog_results.push_back({.hash = row.hash, .sets = {row.set == twattila::forward_census::ForwardSet::VANILLA, row.loads_with_tdd, true}});
    if (!only.empty() && !only.contains(row.hash)) continue;
    Result& result = fog_results.back().result;
    const auto code = ReadBytes(files.at(row.hash));
    const auto game = Shader(code);
    const auto ours = Shader(ambient_patch::Patch(code, true, 1, true, true, true));
    const TintShaders tint_shaders = MakeTintShaders(code, true, row.family == twattila::forward_census::ForwardFamily::OIT_FOLIAGE);
    if (!game || !ours || !tint_shaders.reference || !tint_shaders.reference_zero || !tint_shaders.every_reference || !tint_shaders.every_patch) {
      std::printf("  %08X shadowless: a shader not made: FAIL\n", row.hash);
      ++failures;
      result.bar_failed = true;
      continue;
    }
    std::string text;
    const auto fail = [&](const std::string& note) {
      text += note + "; ";
      ++failures;
      result.bar_failed = true;
    };
    std::vector<FrameKind> frame_kinds(FRAME_KINDS.begin(), FRAME_KINDS.end());
    frame_kinds.push_back(FrameKind::CAPTURED);
    for (size_t frame_index = 0; frame_index < frame_kinds.size(); ++frame_index) {
      const char* tag = FRAME_NAMES[static_cast<size_t>(frame_kinds[frame_index])];
      const bool captured = frame_kinds[frame_index] == FrameKind::CAPTURED;
      const auto size = [captured](const Apart& apart) { return captured ? apart.relative : apart.largest; };
      Frame frame;
      if (!MakeFrame(code, frame_kinds[frame_index], &frame)) {
        fail(std::format("{}: no frame", tag));
        break;
      }
      result.compared = true;
      const Values game_lit = Run(frame, game.Get(), Atlas::LIT, -1.f, true);
      if (const Apart apart = Compare(Run(frame, ours.Get(), Atlas::LIT, -1.f, true), game_lit); apart.values != 0) {
        fail(std::format("W1 {}: {} values differ, at most {:.3g}", tag, apart.values, size(apart)));
      }
      const TintDraws draws = DrawTint(frame, tint_shaders, ours.Get(), game_lit);
      if (size(draws.bar) > TOLERANCE) {
        fail(std::format("W8 {}: {} values differ, at most {:.3g}", tag, draws.bar.values, size(draws.bar)));
      }
      if (draws.zero.values != 0) {
        fail(std::format("W8 {}: the reference at t50 0 differs from the game in {} values", tag, draws.zero.values));
      }
      if (!captured) {
        result.w1 = result.w1 || Compare(Run(frame, ours.Get(), Atlas::LIT, 1.f, true), game_lit).values != 0;
        result.w8_tint = result.w8_tint || draws.control.values != 0;
        result.w8 = result.w8 || size(draws.every_patch) > 1e-3;
        result.w8_every = result.w8_every || size(draws.every_reference) > TOLERANCE;
        result.w8_most = std::max(result.w8_most, size(draws.every_patch));
      }
      // The two frames for a row its frames left blind, as the readers'.
      if (captured && !(result.w1 && result.w8_tint)) {
        frame_kinds.insert(frame_kinds.end(), {FrameKind::GLINT, FrameKind::RESEED});
      }
    }
    if (!result.w1) fail("W1 CONTROL: t49 at visibility 0 equal");
    if (!result.w8_tint) fail("W8 CONTROL: t50's tint moves nothing");
    std::printf("  %08X %s: %sW8: the every-read tint %.3g from the reference\n", row.hash, row.kind == ForwardKind::TWIN ? "twin" : "never shadowed",
                text.c_str(), result.w8_most);
  }
  // Every reader of the census (forward_census_rows.h, both sets) needs its site row; every site row is a census reader
  // of its own set and loaded set.
  for (const auto& reader : readers) {
    const auto row = std::ranges::lower_bound(twattila::forward_census::FORWARD_ROWS, reader.hash, {}, &twattila::forward_census::ForwardRow::hash);
    if (row == twattila::forward_census::FORWARD_ROWS.end() || row->hash != reader.hash || row->kind != twattila::forward_census::ForwardKind::READER
        || (row->set == twattila::forward_census::ForwardSet::TDD) != (reader.set == "TDD") || row->loads_with_tdd != reader.loads_with_tdd) {
      std::printf("  site row %08X %s: no reader of that set and loaded set in the census: FAIL\n", reader.hash, reader.set.c_str());
      ++failures;
    }
  }
  if (!unproven.empty()) {
    std::printf("Site proof: %zu of the census's %u readers have no site row: FAIL:%s\n", unproven.size() / 9, census_readers, unproven.c_str());
    ++failures;
  }
  // By loaded set: its rows, sites, rows compared, bar failures and each must-fail's rows that fired; with `all` each
  // must-fail held to section 8's count, the rows it misses named.
  const auto in_set = [](const Reader& reader, size_t set) {
    return (set == VANILLA_SET) ? reader.set == "VANILLA" : (set == TDD_SET) ? reader.loads_with_tdd : true;
  };
  for (size_t set = 0; set < LOADED_SETS; ++set) {
    MustFailCounts rows, fired;
    uint32_t set_sites = 0, compared = 0, bar_failed = 0, w2 = 0, w3 = 0;
    std::array<std::string, 6> misses;  // W1, W2b comparisons, W2b empty, W4, W8, W8 extra
    for (size_t index = 0; index < readers.size(); ++index) {
      const Reader& reader = readers[index];
      const Result& result = results[index];
      if (!in_set(reader, set)) continue;
      const bool w8_row = std::ranges::find(W8_ROWS, reader.hash) != W8_ROWS.end();
      const std::string hash = std::format(" {:08X}", reader.hash);
      set_sites += result.site ? 1 : 0;
      compared += result.compared ? 1 : 0;
      bar_failed += result.bar_failed ? 1 : 0;
      w2 += result.w2 ? 1 : 0;
      w3 += result.w3 ? 1 : 0;
      ++rows.readers;
      fired.readers += result.w1 ? 1 : 0;
      if (!result.w1) misses[0] += hash;
      if (reader.comparisons) {
        ++rows.comparisons;
        fired.comparisons += result.w2b ? 1 : 0;
        if (!result.w2b) misses[1] += hash;
      } else {
        ++rows.others;
        fired.others += result.w2b ? 1 : 0;
        if (!result.w2b) misses[2] += hash;
      }
      if (reader.m) {
        ++rows.m;
        fired.m += result.w4 ? 1 : 0;
        if (!result.w4) misses[3] += hash;
      }
      if (w8_row) {
        ++rows.w8;
        fired.w8 += result.w8 ? 1 : 0;
        if (!result.w8) misses[4] += hash;
      }
      if (reader.hash == W8_EXTRA) {
        ++rows.w8_extra;
        fired.w8_extra += result.w8 ? 1 : 0;
        if (!result.w8) misses[5] += hash;
      }
    }
    const MustFailCounts& design = DESIGN_COUNTS[set];
    std::printf("%s: %u readers (%u at their site), %u drawn, %u with a bar failure; W2 control %u, W3 control %u\n", SET_NAMES[set],
                rows.readers, set_sites, compared, bar_failed, w2, w3);
    const std::array<std::tuple<const char*, uint32_t, uint32_t, uint32_t>, 6> lines = {{
        {"W1 must-fail (t49 at visibility 0)", fired.readers, rows.readers, design.readers},
        {"W2b must-fail (today's comparisons form)", fired.comparisons, rows.comparisons, design.comparisons},
        {"W2b must-fail (today's empty patch)", fired.others, rows.others, design.others},
        {"W4 must-fail (today's scale fails W3)", fired.m, rows.m, design.m},
        {"W8 must-fail (the every-read tint)", fired.w8, rows.w8, design.w8},
        // Section 8 asks it "with its captured constants": its line under "Captured constants".
        {"W8 extra 2E9F5935 (the synthetic frames)", fired.w8_extra, rows.w8_extra, design.w8_extra},
    }};
    for (size_t line = 0; line < lines.size(); ++line) {
      const auto& [name, fires, set_rows, count] = lines[line];
      // The site rows' own count of the set against section 8's; with `all` the must-fail on each of them.
      const bool rows_differ = set_rows != count;
      // W4's, W8's and its extra's rows are drawn unless `only` names others.
      const bool short_of = (all || (only.empty() && line >= 3)) && fires != count;
      std::printf("  %s: fires on %u of %u rows (section 8: %u)%s%s\n", name, fires, set_rows, count, rows_differ ? ": the set's rows differ from section 8: FAIL" : "",
                  short_of ? std::format(": FAIL, missed:{}", misses[line]).c_str() : "");
      failures += (rows_differ || short_of) ? 1 : 0;
    }
    uint32_t fog_drawn = 0, fog_failed = 0, fog_shadow = 0, fog_moved = 0, fog_every = 0, fog_every_reference = 0;
    std::string unmoved;
    for (const auto& row : fog_results) {
      if (!row.sets[set] || !row.result.compared) continue;
      ++fog_drawn;
      fog_failed += row.result.bar_failed ? 1 : 0;
      fog_shadow += row.result.w1 ? 1 : 0;
      fog_moved += row.result.w8_tint ? 1 : 0;
      if (!row.result.w8_tint) unmoved += std::format(" {:08X}", row.hash);
      fog_every += row.result.w8 ? 1 : 0;
      fog_every_reference += row.result.w8_every ? 1 : 0;
    }
    const bool fog_short = (only.empty() && fog_drawn != FOG_ROWS[set]) || (all && fog_every != FOG_ROWS[set]);
    std::printf("  W8, the rows with a fog read: %u of %u drawn, %u with a bar failure; W1's must-fail fires on %u, the reference moves %u%s, the every-read"
                " tint is over 1e-3 on %u, its reference fails W8's bar on %u%s\n",
                fog_drawn, FOG_ROWS[set], fog_failed, fog_shadow, fog_moved, unmoved.empty() ? "" : std::format(" (not{})", unmoved).c_str(), fog_every, fog_every_reference, fog_short ? ": FAIL" : "");
    failures += fog_short ? 1 : 0;
  }
  // The captured frames: their bars count above (a failure each); their controls and must-fails on the rows each asks for: a
  // miss fails, but on an HDR-off build (gamma_correct_ldr: its frame is not this HDR one, whose sun saturates it) it is named.
  std::array<uint32_t, 7> captured_fires = {};
  std::array<uint32_t, 7> captured_rows = {};
  std::array<std::string, 7> captured_misses;
  uint32_t captured_failed = 0;
  std::array<uint32_t, 7> hdr_misses = {};
  for (size_t index = 0; index < readers.size(); ++index) {
    const Result& result = captured_results[index];
    if (!result.compared) continue;
    captured_failed += result.bar_failed ? 1 : 0;
    const Reader& reader = readers[index];
    const bool full = results[index].full;
    const std::array<std::pair<bool, bool>, 7> asked = {{{true, result.w1}, {full, result.w2}, {full, result.w2b}, {full, result.w3}, {reader.m, result.w4},
                                                         {std::ranges::find(W8_ROWS, reader.hash) != W8_ROWS.end(), result.w8}, {reader.hash == W8_EXTRA, result.w8}}};
    for (size_t line = 0; line < asked.size(); ++line) {
      if (!asked[line].first) continue;
      ++captured_rows[line];
      captured_fires[line] += asked[line].second ? 1 : 0;
      if (asked[line].second) continue;
      const auto row = std::ranges::lower_bound(twattila::forward_census::FORWARD_ROWS, reader.hash, {}, &twattila::forward_census::ForwardRow::hash);
      const bool hdr_off = row != twattila::forward_census::FORWARD_ROWS.end() && row->hash == reader.hash && row->ldr;
      captured_misses[line] += std::format(" {:08X}{}", reader.hash, hdr_off ? "" : "!");
      hdr_misses[line] += hdr_off ? 0 : 1;
    }
  }
  std::printf("Captured constants (camera, shadow map, lighting of a day battle frame): %u rows, %u with a bar failure\n", captured_rows[0], captured_failed);
  constexpr std::array<const char*, 7> CAPTURED_NAMES = {"W1 must-fail", "W2 control", "W2b must-fail", "W3 control", "W4 must-fail", "W8 must-fail", "W8 extra 2E9F5935"};
  for (size_t line = 0; line < CAPTURED_NAMES.size(); ++line) {
    std::printf("  %s: fires on %u of %u rows%s%s%s\n", CAPTURED_NAMES[line], captured_fires[line], captured_rows[line],
                captured_misses[line].empty() ? "" : ", not on (HDR-off builds; ! another's):", captured_misses[line].c_str(),
                hdr_misses[line] != 0 ? ": FAIL" : "");
    failures += hdr_misses[line] != 0 ? 1 : 0;
  }
  const auto fired = [&results](auto member) { return std::ranges::count_if(results, [member](const Result& result) { return result.compared && result.*member; }); };
  std::printf("On the synthetic frames, of %u rows (%td on every bar): W3's reach (0.0001) fires on %td, W3P's pixel order on %td, t50's tint moves %td\n",
              drawn_rows, fired(&Result::full), fired(&Result::w3_reach), fired(&Result::w3_picture), fired(&Result::w8_tint));
  std::printf("Site: %u of %u census readers at site_flow.py's site (%zu site rows)\n", sites, census_readers, readers.size());
  std::printf("Drawn: %u rows on %zu frames each, the glint and reseed frames on %u of them\n", drawn_rows, FRAME_KINDS.size(), glint_rows);
  failures += WholeLight(files, fog_rows, all, only);
  std::printf("S2 draws: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
#endif

}  // namespace

#ifdef PATCH_END_SITE
// Uses the functions above: one translation unit.
#include "twins_and_chain.hpp"
#endif

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  const std::filesystem::path repo = argv[1], dumps = argv[2], golden_path = argv[3];
  const std::string mode = argv[4];
#ifdef PATCH_END_SITE
  if (mode == "draw") {
    // "all", "design" or "rows:<hash>,<hash>" (those rows alone: a look at a row, its per-set counts short).
    if (argc < 8) return 2;
    const std::string scope = argv[5];
    const std::string name = scope.substr(0, scope.find(':'));
    const std::string rest = (name.size() < scope.size()) ? scope.substr(name.size() + 1) : "";
    const size_t slash = rest.find('/');
    std::set<uint32_t> only;
    if (!rest.empty() && slash == std::string::npos) {
      for (const auto part : std::views::split(rest, ',')) only.insert(std::stoul(std::string(part.begin(), part.end()), nullptr, 16));
      for (const uint32_t hash : only) {
        if (std::ranges::binary_search(twattila::forward_census::FORWARD_ROWS, hash, {}, &twattila::forward_census::ForwardRow::hash)) continue;
        std::printf("NOTHING RAN: %08X is no row of the census\n", hash);
        return 2;
      }
    }
    if (name == "twins" || name == "chain") {
      uint32_t unread = 0;
      const auto files = CensusFiles(Readers(golden_path, &unread), dumps, argv[6]);
      if (!CreateDevice()) return 1;
      if (name == "twins") return Twins(files, argv[7], only);
      const auto part = (slash == std::string::npos) ? std::pair(1u, 1u) : std::pair(static_cast<uint32_t>(std::stoul(rest)), static_cast<uint32_t>(std::stoul(rest.substr(slash + 1))));
      return Chain(files, only, part.first, part.second);
    }
    return Draws(golden_path, dumps, argv[6], scope == "all", only, argv[7]);
  }
#endif
  const std::string attila_rt = ReadText(repo / "src/games/twattila/rt_scene.hpp");
  std::vector<Row> rows;
  for (const char* game : {"twattila", "twpharaohdynasties", "twrome2", "twthronesofbritannia", "twtroy", "twwarhammer",
                           "twwarhammer2", "twwarhammer3"}) {
    const std::string text = ReadText(repo / "src/games" / game / "addon.cpp");
    if (text.find("screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS)") == std::string::npos) {
      std::printf("%s: no screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS): FAIL (update the test)\n", game);
      return 1;
    }
    uint32_t colour_register = 1;
    if (std::smatch match; std::regex_search(text, match, std::regex("screen_space_shadows::sun_colour_register = (\\d+);"))) {
      colour_register = std::stoul(match[1]);
    }
    std::map<uint32_t, std::filesystem::path> files;
    AddShaderFiles(dumps / (std::string("dump_shader_") + game + "_pack") / "cso", &files);
    const auto file = [&](uint32_t hash) { return files.contains(hash) ? files[hash] : std::filesystem::path(); };
    for (const uint32_t hash : Hashes(text, "LIGHT_BOUNCE_DRAWS", "\\{\\.shader_hash = 0x")) {
      const size_t at = text.find(std::format("{{.shader_hash = 0x{:08X}", hash), text.find("LIGHT_BOUNCE_DRAWS = {"));
      const std::string entry = text.substr(at, text.find('}', at) - at);
      std::smatch lobe;
      const bool whole_light = entry.find(".whole_light = true") != std::string::npos;
      rows.push_back({.game = game, .hash = hash, .file = file(hash), .colour_register = colour_register, .end_site = whole_light,
                      .shadowless = whole_light || entry.find(".shadowless = true") != std::string::npos,
                      .lobe_reads = std::regex_search(entry, lobe, std::regex("\\.shadowless_lobe_reads = (\\d+)"))
                                        ? static_cast<uint32_t>(std::stoul(lobe[1])) : 0u});
    }
    // Each forward list: PatchForwardShadows(<list>[, declare_position[, end_site]]); ATTILA64 as the 64-bit add-on has it.
    const std::regex call("screen_space_shadows::PatchForwardShadows\\(([\\w:]+)(, (true|false|ATTILA64))?(, (true|false|ATTILA64))?\\);");
    for (auto found = std::sregex_iterator(text.begin(), text.end(), call); found != std::sregex_iterator(); ++found) {
      const std::string list = (*found)[1];
      const bool in_rt_scene = list.starts_with("twattila::rt_scene::");
      for (const uint32_t hash : Hashes(in_rt_scene ? attila_rt : text, list.substr(list.rfind(':') + 1), "")) {
        rows.push_back({.game = game, .forward = true, .hash = hash, .file = file(hash), .colour_register = colour_register,
                        .declare_position = (*found)[3] == "true" || (*found)[3] == "ATTILA64",
                        .end_site = (*found)[5] == "true" || (*found)[5] == "ATTILA64"});
      }
    }
  }

  // Shogun 2 patches with its own screen_space_shadows (twshogun2::), none of its shaders goes through this Patch.
  if (ReadText(repo / "src/games/twshogun2completeedition/addon.cpp").find("twattila::screen_space_shadows::") != std::string::npos) {
    std::printf("twshogun2completeedition calls twattila::screen_space_shadows: FAIL (add its lists to the test)\n");
    return 1;
  }

  int failures = 0;
  // A golden row: its key, the declare_position it was patched with, its output.
  if (mode == "golden") {
    std::ofstream out(golden_path, std::ios::binary);
    std::map<std::string, std::array<int, 3>> counts;  // patched, empty, no dump
    for (const auto& row : rows) {
      const auto output = Output(row, row.declare_position, false);
      out << Key(row) << '\t' << int{row.declare_position} << '\t' << output << '\n';
      ++counts[row.game + (row.forward ? " forward" : " sun")][output == "empty" ? 1 : output == "nodump" ? 2 : 0];
    }
    for (const auto& [list, count] : counts) std::printf("  %s: %d patched, %d empty, %d not in the dump\n", list.c_str(), count[0], count[1], count[2]);
    std::printf("W0 golden: %zu rows written\n", rows.size());
    return 0;
  }
  std::map<std::string, std::pair<bool, std::string>> golden;
  {
    std::ifstream in(golden_path, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
      // A checkout with core.autocrlf has the file's lines end in CRLF: the row's output without the CR.
      if (line.ends_with('\r')) {
        line.pop_back();
      }
      const size_t output = line.rfind('\t');
      const size_t declare = line.rfind('\t', output - 1);
      golden[line.substr(0, declare)] = {line[declare + 1] == '1', line.substr(output + 1)};
    }
  }
  if (golden.size() != rows.size() || !std::ranges::all_of(rows, [&](const Row& row) { return golden.contains(Key(row)); })) {
    std::printf("W0: %zu golden rows, %zu now, not the same rows: FAIL\n", golden.size(), rows.size());
    return 1;
  }
  // As installed: Attila 64's forward list is forward_shadows.hpp's, its own calls (the test switch's two lists have no
  // array there), in FORWARD_SHADOW_READERS' place (the 32-bit add-on's).
  auto installed = rows;
  {
    const auto frozen = Hashes(attila_rt, "FORWARD_SHADOW_READERS", "");
    std::erase_if(installed, [&](const Row& row) { return row.game == "twattila" && row.forward && std::ranges::find(frozen, row.hash) != frozen.end(); });
    std::map<uint32_t, std::filesystem::path> files;
    AddShaderFiles(dumps / "dump_shader_twattila_pack" / "cso", &files);
    const std::string text = ReadText(repo / "src/games/twattila/forward_shadows.hpp");
    const std::regex call("screen_space_shadows::PatchForwardShadows\\((\\w+)(, true)?(, true)?(, true)?\\);");
    for (auto found = std::sregex_iterator(text.begin(), text.end(), call); found != std::sregex_iterator(); ++found) {
      for (const uint32_t hash : Hashes(text, (*found)[1], "")) {
        installed.push_back({.game = "twattila", .forward = true, .hash = hash, .file = files.contains(hash) ? files[hash] : std::filesystem::path(),
                             .declare_position = (*found)[2].matched, .end_site = (*found)[3].matched, .shadowless = (*found)[4].matched});
      }
    }
  }
  // S2's and the shadows-off builds' parameters off, the golden run's arguments: every row as before.
  int same = 0;
  for (const auto& row : rows) {
    const auto& [declare_position, before] = golden[Key(row)];
    const auto now = Output(row, declare_position, false);
    if (before == now) {
      ++same;
    } else {
      std::printf("  W0 off %s: %s, golden %s: FAIL\n", Key(row).c_str(), now.c_str(), before.c_str());
      ++failures;
    }
  }
  std::printf("W0 S2 off: %d of %zu rows as golden\n", same, rows.size());
  // The add-ons' own arguments: only Attila's 2 battle waters and 9 campaign seas, Warhammer's 12 and Warhammer II's 32 waters, the
  // shadows-off sun builds (R-2042 G2: 8 each in Attila, Thrones and Rome II; 7 each in Warhammer I and II, 6 each in Troy and
  // Pharaoh, 2 in Warhammer III) and Attila's 20 skins on the whole light (R-2591) change.
  std::set<std::string> expected;
  for (const auto& row : installed) {
    if (row.end_site || row.shadowless) expected.insert(Key(row));
  }
  const std::map<std::string, int> wanted = {
      {"twattila\tforward", 2 + 9}, {"twattila\tsun", 8 + 20}, {"twpharaohdynasties\tsun", 6}, {"twrome2\tsun", 8},
      {"twthronesofbritannia\tsun", 8}, {"twtroy\tsun", 6}, {"twwarhammer\tforward", 12}, {"twwarhammer\tsun", 7},
      {"twwarhammer2\tforward", 32}, {"twwarhammer2\tsun", 7}, {"twwarhammer3\tsun", 2}};
  std::map<std::string, int> found;
  for (const auto& key : expected) ++found[key.substr(0, key.rfind('\t'))];
  if (found != wanted) {
    std::printf("W0: the rows at the shadow's end or on the sun's colour are not the wanted ones: FAIL\n");
    for (const auto& [list, count] : found) std::printf("  %s: %d\n", list.c_str(), count);
    ++failures;
  }
  std::set<std::string> changed;
  for (const auto& row : installed) {
    const std::string before = golden.contains(Key(row)) ? golden[Key(row)].second : "no row";
    const auto now = Output(row, row.declare_position, row.end_site, row.shadowless);
    if (before != now) {
      changed.insert(Key(row));
      std::printf("  W0 as installed %s: %s (golden %s)%s\n", Key(row).c_str(), now.c_str(), before.c_str(),
                  expected.contains(Key(row)) && now != "empty" ? "" : ": FAIL");
      if (!expected.contains(Key(row)) || now == "empty") ++failures;
    }
  }
  for (const auto& key : expected) {
    if (!changed.contains(key)) {
      std::printf("  W0 as installed %s: as golden (its own patch must move it): FAIL\n", key.c_str());
      ++failures;
    }
  }
  // Must fail: Thrones' C9FBACCB with Attila's parameter on.
  const auto thrones = std::ranges::find_if(rows, [](const Row& row) { return row.game == "twthronesofbritannia" && row.forward && row.hash == 0xC9FBACCB; });
  if (thrones == rows.end() || Output(*thrones, thrones->declare_position, true) == golden[Key(*thrones)].second) {
    std::printf("W0 CONTROL: Thrones' C9FBACCB with S2 on as golden (the test cannot see S2): FAIL\n");
    ++failures;
  } else {
    std::printf("W0 CONTROL: Thrones' C9FBACCB with S2 on differs from golden (as it must)\n");
  }
  std::printf("W0: %s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
