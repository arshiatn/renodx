// R-2019 (PA / PA2): screen_space_shadows::PatchAmbient's site in the Total War sun light shaders, on the GPU (D3D11).
// tests.exe <repo> <dumps folder> <base folder> <before folder>
// run.ps1 copies Patch / PatchAmbient out of this tree (ambient_patch) and out of -Base (ambient_patch_base: the code
// before the fix), and view_share.hpp's Reflect / Patch out of this tree (view_share_patch), into ambient_patch.h, and
// -Base's addon.cpp of every game with a LIGHT_BOUNCE_DRAWS table into <base folder>\<game>_addon.cpp.
// 1. Bytes (CPU; PA-W5, PA2's log, PA-C2's bytes): every row of every game's table through screen_space_shadows'
//    OnCreatePipeline chain on the game's bytes (Patch, then PatchAmbient with the row's ambient_final_sites), this tree's
//    code and table against -Base's, and again on the bytes view_share's OnCreatePipeline gives it first (R-2019 SHOULD 1,
//    r2042_shadow\bars_should1.md 12-18 12:55: the runtime's own order; Shared, each game's Install settings from its
//    addon.cpp): S1-1 every row the same verdict there, S1-2 its t51 block after the same instruction; CS1 the PA rows'
//    chain with sites 0 there has another site (all 12). Only the PA rows (AMBIENT_SECOND_CUBE) and the rows -Base leaves without an ambient site
//    (PA2, each listed) may differ. The runtime logs "Its diffuse ambient patched" where PatchAmbient is not empty: the
//    PA2 rows must (each listed), none of them with -Base. A row with SunDraw::shadowless may also differ by that patch
//    alone (its chain without it -Base's bytes; part 3 judges it). AMBIENT_SITES_G2_BASE=1 (run.ps1 -G2Base, -Base
//    R-2019's merged b937f713e): every other row -Base's bytes, every flagged row different by its shadowless patch alone.
// 2. Draws (3840 x 2160 R32G32B32A32_FLOAT, the _ms rows on 4-sample targets with every sample read back, lighting
//    c11.x 1 and 0; drawn and judged in bands of BAND rows, every count summed, one shader at a time): the PA rows, the controls B6DA03C5 / 00D1F51E (Attila) and the PA2 rows. G = the game's shader,
//    Gs = G with G-buffer 3 .x = 0, Gc = G with c2-c7 = 0; Dd = Gs - Gc; P1 / P2 / Ph = the fixed chain with t51 unbound /
//    a texel of 1 / of 0.5 (P2s: P2 at Gs's inputs); tol = 4 x 2^-23 x (|G| + |Gs| + |Gc|) per value.
//    W1 P1 == G bit for bit. W2 P2s == Gc bit for bit (two cube reads), P2 == Gc (one: class A). W3 |P2 - (G - Dd)| <= tol.
//    W4 two cube reads: |Ph - (G - 0.5 Dd)| <= tol; one: Ph == G with c2-c7 halved, bit for bit (the patch halves the cube's
//    colour; the game's own rounding can pass tol there). One cube read (class A, no sheen): Dd = G - Gc, since its G-buffer 3 .xyz is also
//    its sun specular's colour (the Gs form printed beside it). W3 / W4 on rows whose o0 is saturated: only values whose
//    G, Gs and Gc lie in [0, 0.999], at least half the pixels qualifying (else a setup failure). C1 -Base's chain on the
//    PA rows fails W2 on every pixel with Dd > 1e-4 x max(1, |Gc|) and fails W3 (prediction: its P2 and P2s are Gs
//    within tol). C2 the controls pass W1-W4 with -Base's chain too. C3 this tree's chain with sites 0 on the PA rows
//    fails W2 and W3. SHOULD 1 on the PA rows: S1-3 P2s of the chain on view_share's bytes, cb12 unbound (100%), == Gc
//    and == P2s on the game's bytes, bit for bit; CS3 with cb12 bound at 1/3 it differs from Gc (rows view_share changes).
//    After CS3's data (bars_should1.md 13:20; CS3 kept): S1-3' its P2 (G's inputs) == P2 on the game's bytes, bit for
//    bit; CS3' at G's inputs with cb12 at 1/3 it differs from that P2. After data 2 (13:38; all kept): S1-3'' its P1
//    (t51 unbound, where the diffuse ambient and so view_share's AO / projected reads enter) == G bit for bit; CS3''
//    with cb12 at 1/3 it differs from that P1. After data 3 (14:15, a tightening): on rows whose patch has only
//    projected / whole reads (they cancel at any cb12) the control is CSM, view_share's Patch without whole textures
//    drawn at P1 with cb12 at 1/3, which differs from that P1; their cb12 controls print as INFO.
// Synthetic inputs (procedural, the same at every draw of a row): G-buffer 1 a normal over the sphere, 2 the colour in
// [0, 1], 3 x / y / z / w in [0, 1] (1-3 R8G8B8A8_UNORM), 4 the depth in (0.05, 0.95) (R32_FLOAT: .x alone read); s_ssao in [0.2, 1]; the six cube colours distinct and
// positive; g_apply_environment_specular 0 (class A's environment specular, x G-buffer 3 .xyz, left out); other
// textures small random pictures, other constants random in [0.1, 0.9] and integers 1, the matrices a perspective and its
// inverse. A NaN or Inf in G, Gs or Gc is a setup failure.
// 3. R-2042 G2 (3840 x 2160, drawn before part 2): the shadows-off sun builds of Attila, Rome II and Thrones, the
//    _ms ones on 4-sample targets (SunDraw::shadowless, Rome II's and Thrones' skins' shadowless_lobe_reads; part 1: each one's Patch is now
//    not empty, -Base's empty) through part 1's chain, each beside its shadowed twin (the same entry's hardware
//    fetch4 build, its shadow patched) with every constant and picture seeded by name and the twin's shadow maps all lit.
//    Three frames: (a) the sun as part 2's, (b) AGAINST_VIEW (the skins' translucency lobe lit), (c) (b) with FILL's
//    back-lit normals (the lobe lit at most pixels; [OURS]: no game frame or paper gives a back-lit test frame, and (b)
//    alone lit the lobe at too few pixels for the share bar). Each frame prints the (fix, twin) values at B3's largest
//    gap and their float32 steps (the skins: the single factor's too). Bars (coord_1218
//    allshaders_rt\audit.md section 4, 12-18 09:28; r2042_shadow\bars_g2_fix.md, 10:52; each before its data): B1 t49
//    unbound gives the game's shader, 0 values apart. B2 t49 = 1 equals the game with sun_colour = 0, 0 values apart.
//    With t49 = M (per pixel in [0, 1]) against its twin with the same M: B3 max |difference| <= 1e-4; B3' per value
//    |fix - twin| <= 1e-5 R + ulp32(max(|fix|, |twin|)), R = max |twin(t49 = 0) - twin(t49 = 1)|, ulp32 the float32
//    step above (restated after data, ATN's yes 12-18 12:0x: bars_g2_fix.md 12:01; D3D11.3 3.1.3.1 / 3.1.3.2 / 22.3.2
//    allow fused mad and reordering, 1 ULP). Control: nothing on the colour (Patch without shadowless) fails B2; C-B3 it
//    fails B3. C-B3' on frames (b) and (c)'s skins: the other form (Rome II's and Thrones' 8: the lobe shadowed once; since
//    R-2591 Attila's 4, 592DA747, D40229F1, 0969A752 and B8693711, and their twins DF104626, D620D623, 52252829 and 0C1E6AE3 take
//    M once on every read, so there: the lobe shadowed twice) fails B3'. No bar moved. Frame (c)'s lobe share
//    (4 x sum |other - fix| at t49 = 0.5 over sum |G - G0|) >= 10% on the skins, else a setup failure (moved from (b),
//    whose share came out 0.074: bars_g2_fix.md 11:07).
// 4. R-2385 W6 (G5; written before its data, 12-22): RTXPT's multi-bounce occlusion on the kept cube (RENODX_TW_TRACED_GI_FORM,
//    Attila 64 alone: ambient_patch_traced_gi, this tree's code with it; every other namespace here is without). The
//    band from BOUNCE_ROW, lighting c11.x 1 and 0, G-buffer 2 on FILL's 6 x 6 grid (each colour channel and the metalness
//    a random multiple of 1/5). RTXPT's factor over the plain AO, F = 1 / (1 - a (1 - ao)) where ao > 1e-3, else 1
//    (DeferredLightingCombine.hlsl:56-66), a = colour ^ 2 (1 - metalness), in float32 as RTXPT's shader has it; the AO and the
//    colour are what the shader read (its code cut right after that read, the value put out). G = the chain with t51
//    unbound, Gc = G with c2-c7 = 0, Pb = the chain with t51 = (0, 1) (R32G32_FLOAT).
//    B0 (bytes, Attila's rows: no other game's add-on has the macro, part 1 has their bytes): Patch the same with and without
//    the macro; PatchAmbient the same but on the 24 rows of BOUNCES and the 20 of SKIN_BOUNCES, each another; the other 4 of
//    PLAIN_AO (the skins without a shadow: their AO is sampled behind the sum with the sky sheen) seen and the same.
//    B1 |Pb - (Gc + (G - Gc) F)| <= 4 x 2^-23 x (|G| + |Gc|) x F + 2^-24 x (|Lp| + F |L| + |F - 1| |Lc|) per rgb value,
//    o0's alpha G's bit for bit; ao in BOUNCE_AO on a 1 x 1 AO. The second term (R-2385's blind review b, 12-22, written before
//    its data; in the bar since 12-22 03:1x, before this test's next run): the game's last step lays its overlay on the light
//    (B6DA03C5: light + w (overlay - light), where G-buffer 2's w has bit 0) and that subtraction rounds at the size of the light
//    BEFORE it, L in G's draw, Lc in Gc's, Lp = Lc + (L - Lc) F in Pb's: half a unit in the last place for each of the three
//    draws the bar joins. Where the overlay leaves little of the light, that rounding is larger than the whole first term,
//    which knows the result alone: the first term by itself called today's shipped scale (the null) wrong as often as W6.
//    L and Lc: G's and Gc's draws with the overlay's branch off and o0 not saturated (NoOverlay). The first term alone is told
//    beside it. A saturated o0: only values whose G, Gc and expected value lie in [0, 0.999], at least a
//    quarter of them so, else a setup failure. B2 ao = 1: Pb == G bit for bit. B3 traced GI's texel (R32_FLOAT 1): Gc bit for bit,
//    at every pixel. B4 t51 unbound, and R32_FLOAT 0.5: the picture of the chain without the macro, bit for bit (GT-VBGI
//    and the game's AO: the game's picture). B5 B1 again with a random AO picture (per texel, in [0, 1]) of the target's
//    size and of half of it, view_share's patch first with cb12 at 1, 0.67 and 0.5. B6 B1 with g_apply_environment_specular 1. B7 B1 at
//    ao 0.25 with bit 0 of G-buffer 2's w 0 at every pixel (review a's case): no overlay anywhere, so it can neither make nor
//    hide a difference. The null, told, no bar: today's shipped scale by 4 / 3 and 3 at B1's ao 0.25 and at B6, 4 / 3 at B5.
//    Each must FAIL: C1 (B1, B7) the chain without the macro, on every value with a > 0.1, ao < 1 and a cube term above 1e-4 x
//    max(1, |Gc|), at ao 0.5 to 0.05; C2 (B6) the factor on the environment specular too (Pb + its part (F - 1)); C3 (B3) a load
//    of the 1 x 1 texture at the pixel: past its texel (0, 0) it reads 0, as t51 unbound; C4 (B5) the AO one texel to the right
//    (at least a quarter of the values outside).
//    The skins (SKIN_BOUNCES, R-3343; written before their data, 12-26): the same bars with a = colour (the game squares only the
//    others', skin has no metalness), drawn with the sky sheen off (G-buffer 3 .x 0), or G - Gc held the sheen too. Skins have no overlay
//    step: L and Lc are G's and Gc's own draws. B6, C2 (no g_apply_environment_specular) and B7 (no overlay) are left out there. Instead B8,
//    ao 0.5 to 0.05: the sheen keeps the plain AO (:87): Pb - G with the sheen on is Pb - G with it off, within 4 x 2^-23 x (|G| + |Gc|) x F
//    of each of the two added, o0's alpha G's bit for bit (a saturated o0: only values whose G's, Pb with it off and the expected value
//    lie in [0, 0.999], at least a quarter of them so). C5 must FAIL it: the factor on the sheen too (Pb + the sheen's part (F - 1)).
// 5. R-2591: a skin's shadow once on the whole of the sun's light (bars N\smrb\round_1.md, 12-24, before the data). Attila's 24
//    deferred skins (PLAIN_AO's list), t49 the same everywhere, two bands, part 3's frames (a) and (c), lighting c11.x 1 and 0. Now: the
//    row's chain; old: the form before (its own shadow's end; the 4 without a shadow: the lobe's two reads twice).
//    B1 Now is a straight line in t49: |out(v) - (out(0) + v (out(1) - out(0)))| <= 1e-4 |out(0)| at v 0.25, 0.5, 0.75 (a saturated o0:
//    only values whose out(0) and out(1) lie in [0, 0.999], at least a quarter of them so, else a setup failure). Counted apart, not
//    judged: out(v) = 0 where the line itself is below 2 x 2^-126. Direct3D has no numbers below 2^-126, the smallest normal one: they
//    are 0 (D3D11.3 functional spec 3.1.3.2), and these shaders double the highlight after its product with the sun. Control: old
//    at 0.5 on frame (c) is off its line. B2 now(0) == old(0) == the game's shader and now(1) == old(1) == the game's with sun_colour
//    0, bit for bit. B3 the 20 with a shadow of their own, their maps lit or shadowed by chance value by value (MakeFrame; at least 1% of the
//    sunlit values partly shadowed, else a setup failure): now(0) == the game's shader there, now(1) == sun_colour 0, bit for bit,
//    and B1's line between them: the game's own shadow stays. B4 (bytes) every row of every game's table through the chain gives the bytes
//    of the commit before (run.ps1 -Before), but Attila's 24 skins, which all move. B5 t50 = (0.25, 0.5, 0.75), t49 unbound: the
//    game's shader with sun_colour x (1 - t50), within 1e-5 of it; with t49 0.5 too on the line from there to sun_colour 0.
//    Control: t50 moves the picture. None of the 24 reads fog_VS_PS: no fog's read to leave out.
// AMBIENT_SITES_PART=pa: parts 1 and 2; =shadowless: parts 1 and 3; =bounce: part 4 alone; =skins: parts 1 and 5 (default: all).
// AMBIENT_SITES_HASH=<hash>[,<hash>...] (8 upper-case hex digits each): those rows' draws alone. AMBIENT_SITES_DRAWS=0:
// the bytes alone.
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <regex>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "ambient_patch.h"

using Microsoft::WRL::ComPtr;

// The draws go band by band (scissored, BAND rows each, every metric summed): the run stays under 2 GB (12-18).
constexpr UINT W = 3840, H = 2160, MS = 4, BAND = 120;
static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static ComPtr<ID3D11SamplerState> point_clamp, comparison;
static int failures = 0;

static std::vector<uint8_t> ReadBytes(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

static std::string ReadText(const std::filesystem::path& path) {
  const auto bytes = ReadBytes(path);
  return {bytes.begin(), bytes.end()};
}

// How a row's sun takes t49: SunDraw's shadowless, shadowless_lobe_reads and whole_light.
struct SunShadow {
  bool shadowless = false;
  uint32_t lobe_reads = 0;
  bool whole_light = false;
};

struct Row {
  uint32_t hash = 0;
  uint32_t sites = 0;
  SunShadow shadow = {};
};

// A LIGHT_BOUNCE_DRAWS table's rows: hash, ambient_final_sites (0 where unset) and SunShadow's three.
static std::vector<Row> Rows(const std::string& text) {
  const auto start = text.find("LIGHT_BOUNCE_DRAWS = {{");
  if (start == std::string::npos) return {};
  const std::string table = text.substr(start, text.find("}};", start) - start);
  std::vector<Row> rows;
  const std::regex row(R"(\{\.shader_hash = 0x([0-9A-F]{8})([^}]*)\})");
  const std::regex sites(R"(\.ambient_final_sites = (\w+))");
  for (auto found = std::sregex_iterator(table.begin(), table.end(), row); found != std::sregex_iterator(); ++found) {
    const std::string fields = (*found)[2].str();
    std::smatch value;
    uint32_t final_sites = 0;
    if (std::regex_search(fields, value, sites)) {
      const std::string name = value[1].str();
      final_sites = (name == "AMBIENT_AFTER_HARMONICS")     ? twattila::light_bounce::AMBIENT_AFTER_HARMONICS
                    : (name == "AMBIENT_AFTER_HARMONICS_Z") ? twattila::light_bounce::AMBIENT_AFTER_HARMONICS_Z
                    : (name == "AMBIENT_SECOND_CUBE")       ? twattila::light_bounce::AMBIENT_SECOND_CUBE
                                                            : static_cast<uint32_t>(std::stoul(name));
    }
    uint32_t lobe_reads = 0;
    if (std::regex_search(fields, value, std::regex(R"(\.shadowless_lobe_reads = (\d+))"))) lobe_reads = std::stoul(value[1].str());
    rows.push_back({.hash = static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16)), .sites = final_sites,
                    .shadow = {.shadowless = fields.find(".shadowless = true") != std::string::npos, .lobe_reads = lobe_reads,
                               .whole_light = fields.find(".whole_light = true") != std::string::npos}});
  }
  return rows;
}

static std::filesystem::path Cso(const std::filesystem::path& folder, uint32_t hash) {
  char prefix[16];
  std::snprintf(prefix, sizeof(prefix), "0x%08X.", hash);
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    const std::string name = entry.path().filename().string();
    if (name.starts_with(prefix) && name.find(".ps_") != std::string::npos && name.ends_with(".cso")) return entry.path();
  }
  return {};
}

struct Chained {
  std::vector<uint8_t> code;  // what the runtime gives the device (the game's own when nothing patched)
  bool ambient = false;       // PatchAmbient not empty: the runtime's "Its diffuse ambient patched"
  bool foliage = false;
};

// The runtime's chain (screen_space_shadows.hpp OnCreatePipeline): Patch, then PatchAmbient on its result (or the code).
// `sun`: this tree's row's (-Base has none).
static Chained Chain(const std::vector<uint8_t>& code, uint32_t colour_register, uint32_t sites, bool base, const SunShadow& sun = {}) {
  Chained chained;
  const auto shadow = base ? ambient_patch_base::Patch(code, false, colour_register)
                           : ambient_patch::Patch(code, false, colour_register, false, sun.whole_light, sun.shadowless || sun.whole_light, sun.lobe_reads);
  const std::span<const uint8_t> start = shadow.empty() ? std::span<const uint8_t>(code) : std::span<const uint8_t>(shadow);
  auto ambient = base ? ambient_patch_base::PatchAmbient(start, &chained.foliage, sites) : ambient_patch::PatchAmbient(start, &chained.foliage, sites);
  chained.ambient = !ambient.empty();
  if (chained.ambient) {
    chained.code = std::move(ambient);
  } else {
    chained.code = shadow.empty() ? code : shadow;
  }
  return chained;
}

// R-2019 SHOULD 1: the render scale's patch the runtime puts before Patch (view_share.hpp OnCreatePipeline, every pixel
// shader at its creation, at any scale), with each game's Install settings. At 100% the add-on leaves cb12 unbound and
// the patched shader reads it as 1 (view_share.hpp: "unbound it reads 0, which the patch takes as 1").
struct ViewShare {
  bool installed = false;  // anti_aliasing::Install (view_share::Install); Warhammer III has none
  std::vector<std::string> whole;
  std::vector<std::string> target_sizes;
  bool chains = false;
  std::map<uint32_t, uint64_t> region_slots;  // RENDER_SCALE_READS (with Attila's TDD twins), by hash
};

// A game's addon.cpp text's view_share settings.
static ViewShare ViewShareOf(const std::string& text) {
  ViewShare view_share{.installed = text.find("anti_aliasing::Install(") != std::string::npos,
                       .chains = text.find("SetViewportChains(true)") != std::string::npos};
  if (text.find("view_share::WHOLE_TEXTURES,") != std::string::npos) {
    view_share.whole.assign(view_share_patch::WHOLE_TEXTURES.begin(), view_share_patch::WHOLE_TEXTURES.end());
  }
  std::smatch match;
  if (std::regex_search(text, match, std::regex(R"(SetTargetSizes\(std::array<const char\*, \d+>\{([^}]*)\}\))"))) {
    const std::string names = match[1].str();
    const std::regex name(R"re("([^"]+)")re");
    for (auto found = std::sregex_iterator(names.begin(), names.end(), name); found != std::sregex_iterator(); ++found) {
      view_share.target_sizes.push_back((*found)[1].str());
    }
  }
  const auto start = text.find("RENDER_SCALE_READS = ");
  if (start == std::string::npos) return view_share;
  const std::string table = text.substr(start, text.find("}}", start) - start);
  const std::regex row(R"(\{\.shader_hash = 0x([0-9A-F]{8}), \.slots = (0b[01]+|uint64_t\{1\} << \d+|\d+))");
  for (auto found = std::sregex_iterator(table.begin(), table.end(), row); found != std::sregex_iterator(); ++found) {
    const std::string slots = (*found)[2].str();
    uint64_t value = 0;
    if (slots.starts_with("0b")) {
      value = std::stoull(slots.substr(2), nullptr, 2);
    } else if (slots.starts_with("uint64_t")) {
      value = uint64_t{1} << std::stoul(slots.substr(slots.find("<<") + 2));
    } else {
      value = std::stoull(slots);
    }
    view_share.region_slots[static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16))] |= value;
  }
  // Attila's WithTwins: each row whose hash has a TDD twin also under the twin's hash.
  if (text.find("RENDER_SCALE_READS = WithTwins<") != std::string::npos) {
    const auto twins_at = text.find("TDD_TWINS = {{");
    const std::string twins = text.substr(twins_at, text.find("}};", twins_at) - twins_at);
    const std::regex pair(R"(\.game = 0x([0-9A-F]{8}), \.twin = 0x([0-9A-F]{8}))");
    for (auto found = std::sregex_iterator(twins.begin(), twins.end(), pair); found != std::sregex_iterator(); ++found) {
      const auto game_row = view_share.region_slots.find(static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16)));
      if (game_row != view_share.region_slots.end()) {
        view_share.region_slots[static_cast<uint32_t>(std::stoul((*found)[2].str(), nullptr, 16))] |= game_row->second;
      }
    }
  }
  return view_share;
}

// `code` as view_share's OnCreatePipeline gives it on (the game's own where it patches nothing), with the patch's counts
// (its log line's).
static view_share_patch::Patched Shared(const std::vector<uint8_t>& code, uint32_t hash, const ViewShare& view_share) {
  if (!view_share.installed) return {.code = code};
  const auto reflection = view_share_patch::Reflect(code, twattila::dxbc::Read(code), view_share.whole, view_share.target_sizes);
  if (reflection.render_scale) return {.code = code};
  const auto region = view_share.region_slots.find(hash);
  auto patched = view_share_patch::Patch(code, reflection, (region != view_share.region_slots.end()) ? region->second : 0,
                                         view_share.chains);
  if (patched.code.empty()) {
    patched.code = code;
  }
  return patched;
}

static std::string Disassembly(const std::vector<uint8_t>& code) {
  ComPtr<ID3DBlob> text;
  if (FAILED(D3DDisassemble(code.data(), code.size(), 0, nullptr, &text))) return {};
  return static_cast<const char*>(text->GetBufferPointer());
}

// SHOULD 1's site check: the instruction right before PatchAmbient's t51 block (the line before the first line reading
// t51; empty when none) and how many lines read t51.
static std::pair<std::string, int> AmbientSite(const std::vector<uint8_t>& code) {
  std::istringstream text(Disassembly(code));
  std::string line, previous, site;
  int reads = 0;
  while (std::getline(text, line)) {
    if (line.find("t51.") != std::string::npos) {
      if (reads++ == 0) site = previous;
    } else if (line.find_first_not_of(" \t\r") != std::string::npos) {
      previous = line.substr(line.find_first_not_of(" \t"));
    }
  }
  return {site, reads};
}

static ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> blob, errors;
  if (FAILED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors))) {
    std::printf("compile %s failed: %s\n", target, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return nullptr;
  }
  return blob;
}

constexpr const char* VERTEX = R"(float4 main(uint id : SV_VertexID) : SV_Position {
  const float2 corner = float2((id << 1) & 2, id & 2);
  return float4(corner * float2(2, -2) + float2(-1, 1), 0.5, 1);
})";

// The synthetic G-buffer (per pixel and sample) and AO (per pixel).
// `back_lit` (part 3's frame (c), [OURS] as its header says): each normal with z > 0 flipped (facing the camera, away
// from AGAINST_VIEW's sun).
constexpr const char* FILL = R"(cbuffer fill : register(b0) { uint sheen_off; uint width; uint back_lit; uint grid; };
uint Hash(uint x) { x ^= x >> 17; x *= 0xed5ad4bbu; x ^= x >> 11; x *= 0xac4c1b51u; x ^= x >> 15; x *= 0x31848babu; x ^= x >> 14; return x; }
float Unit(uint key, uint index) { return float(Hash(key * 16u + index) >> 8) * (1.0 / 16777216.0); }
struct GBuffer { float4 normal : SV_Target0; float4 colour : SV_Target1; float4 constants : SV_Target2; float4 depth : SV_Target3; };
GBuffer main(float4 position : SV_Position, uint sample_index : SV_SampleIndex) {
  const uint2 pixel = uint2(position.xy);
  const uint key = (pixel.y * width + pixel.x) * 4u + sample_index;
  const float z = Unit(key, 0) * 2.0 - 1.0;
  const float phi = Unit(key, 1) * 6.28318531;
  const float r = sqrt(saturate(1.0 - z * z));
  float3 normal = float3(r * cos(phi), z, r * sin(phi));
  if (back_lit != 0u && normal.z > 0.0) normal = -normal;
  GBuffer o;
  o.normal = float4(normal * 0.5 + 0.5, Unit(key, 2));
  o.colour = float4(Unit(key, 3), Unit(key, 4), Unit(key, 5), Unit(key, 6));
  if (grid != 0u) o.colour = floor(o.colour * 6.0) / 5.0;  // part 4
  o.constants = float4(sheen_off != 0u ? 0.0 : Unit(key, 7), Unit(key, 8), Unit(key, 9), Unit(key, 10));
  if (grid == 2u) o.constants.w = floor(o.constants.w * 127.0) * 2.0 / 255.0;  // part 4's B7: the overlay's bit 0
  o.depth = float4(0.05 + 0.9 * Unit(key, 11), Unit(key, 12), Unit(key, 13), Unit(key, 14));
  return o;
})";

constexpr const char* AO = R"(cbuffer fill : register(b0) { uint sheen_off; uint width; uint2 unused; };
uint Hash(uint x) { x ^= x >> 17; x *= 0xed5ad4bbu; x ^= x >> 11; x *= 0xac4c1b51u; x ^= x >> 15; x *= 0x31848babu; x ^= x >> 14; return x; }
float4 main(float4 position : SV_Position) : SV_Target {
  const uint2 pixel = uint2(position.xy);
  return (0.2 + 0.8 * float(Hash((pixel.y * width + pixel.x) * 16u + 15u) >> 8) * (1.0 / 16777216.0)).xxxx;
})";

// Every sample of a band of a 4-sample target side by side (x * 4 + sample), bit for bit.
constexpr const char* SAMPLES = R"(Texture2DMS<float4> source : register(t0);
RWTexture2D<float4> target : register(u0);
cbuffer band : register(b0) { uint first_row; uint3 unused; };
[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {
  for (uint s = 0; s < 4; ++s) target[uint2(id.x * 4 + s, id.y)] = source.Load(int2(id.x, id.y + first_row), s);
})";

static ComPtr<ID3D11VertexShader> vertex_shader;
static ComPtr<ID3D11PixelShader> fill_shader, ao_shader;
static ComPtr<ID3D11ComputeShader> samples_shader;

static ComPtr<ID3D11Buffer> Constants(const std::vector<uint8_t>& bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(std::max<size_t>(16, (bytes.size() + 15) / 16 * 16)), .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<uint8_t> padded(desc.ByteWidth, 0);
  std::memcpy(padded.data(), bytes.data(), bytes.size());
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &init, &buffer);
  return buffer;
}

struct Surface {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> view;
};

static Surface MakeSurface(UINT samples, DXGI_FORMAT format) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {samples, 0}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
  Surface surface;
  device->CreateTexture2D(&desc, nullptr, &surface.texture);
  device->CreateRenderTargetView(surface.texture.Get(), nullptr, &surface.target);
  device->CreateShaderResourceView(surface.texture.Get(), nullptr, &surface.view);
  return surface;
}

// Random texels in [0, 1], or `constant`'s everywhere; `half`: about half of the values 0 (each channel its own: the fetch4
// builds take four of the map's texels from one read).
static ComPtr<ID3D11ShaderResourceView> Picture(UINT width, UINT height, UINT layers, bool cube, uint32_t seed,
                                                std::optional<float> constant = std::nullopt, bool half = false, UINT channels = 4) {
  std::mt19937 rng(seed);
  std::vector<float> texels(size_t{width} * height * layers * channels);
  for (float& value : texels) value = constant.value_or(std::uniform_real_distribution<float>(0.f, 1.f)(rng));
  for (float& value : texels) {
    if (half && (rng() >> 31) != 0) {
      value = 0.f;
    }
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = layers,
                                     .Format = (channels == 1) ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                     .MiscFlags = cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u};
  std::vector<D3D11_SUBRESOURCE_DATA> init(layers);
  for (UINT layer = 0; layer < layers; ++layer) {
    init[layer] = {.pSysMem = texels.data() + size_t{layer} * width * height * channels, .SysMemPitch = width * channels * 4};
  }
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(device->CreateTexture2D(&desc, init.data(), &texture))) return nullptr;
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

static ComPtr<ID3D11ShaderResourceView> Texel(float value) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {1, 0},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = &value, .SysMemPitch = 4};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, &init, &texture);
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

// The G-buffer (normal, colour, constants as 8-bit unorm, the depth as a float: the game's kinds), the target and a
// band's read-back at one sample count.
struct Targets {
  UINT samples = 0;
  std::array<Surface, 4> gbuffer;
  Surface target;
  ComPtr<ID3D11Texture2D> side_by_side;
  ComPtr<ID3D11UnorderedAccessView> side_by_side_uav;
  ComPtr<ID3D11Texture2D> staging;
};

constexpr std::array<DXGI_FORMAT, 4> GBUFFER_FORMATS = {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM,
                                                        DXGI_FORMAT_R32_FLOAT};

static Targets MakeTargets(UINT samples) {
  Targets targets{.samples = samples};
  for (size_t channel = 0; channel < 4; ++channel) targets.gbuffer[channel] = MakeSurface(samples, GBUFFER_FORMATS[channel]);
  targets.target = MakeSurface(samples, DXGI_FORMAT_R32G32B32A32_FLOAT);
  D3D11_TEXTURE2D_DESC desc = {.Width = W * samples, .Height = BAND, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                               .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  if (samples > 1) {
    device->CreateTexture2D(&desc, nullptr, &targets.side_by_side);
    device->CreateUnorderedAccessView(targets.side_by_side.Get(), nullptr, &targets.side_by_side_uav);
  }
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  device->CreateTexture2D(&desc, nullptr, &targets.staging);
  return targets;
}

static ComPtr<ID3D11RasterizerState> scissored;

// The viewport the whole target, the pixels drawn the band from `first_row` (a whole-target draw when BAND is H).
static void SetBand(UINT first_row) {
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(W), .Height = static_cast<float>(H), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(scissored.Get());
  const D3D11_RECT band = {.left = 0, .top = static_cast<LONG>(first_row), .right = W, .bottom = static_cast<LONG>(first_row + BAND)};
  context->RSSetScissorRects(1, &band);
}

static void FillDraw(ID3D11PixelShader* shader, std::span<ID3D11RenderTargetView* const> outputs, bool sheen_off, UINT first_row,
                     bool back_lit = false, uint32_t grid = 0) {
  const std::array<uint32_t, 4> constants = {sheen_off ? 1u : 0u, W, back_lit ? 1u : 0u, grid};
  std::vector<uint8_t> bytes(16);
  std::memcpy(bytes.data(), constants.data(), 16);
  const auto buffer = Constants(bytes);
  context->PSSetConstantBuffers(0, 1, buffer.GetAddressOf());
  context->OMSetRenderTargets(static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
  SetBand(first_row);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(3, 0);
  context->ClearState();
}

// The band from `first_row`; `sheen_off`: G-buffer 3 .x = 0 (Gs's inputs); `back_lit`: FILL's. The shaders read their own
// pixel's G-buffer.
static void FillGBuffer(const Targets& targets, bool sheen_off, UINT first_row, bool back_lit = false, uint32_t grid = 0) {
  const std::array<ID3D11RenderTargetView*, 4> outputs = {targets.gbuffer[0].target.Get(), targets.gbuffer[1].target.Get(),
                                                          targets.gbuffer[2].target.Get(), targets.gbuffer[3].target.Get()};
  FillDraw(fill_shader.Get(), outputs, sheen_off, first_row, back_lit, grid);
}

struct Buffer {
  UINT slot = 0;
  std::vector<uint8_t> bytes;
  std::vector<std::pair<std::string, UINT>> offsets;
  void Set(const std::string& name, const std::vector<float>& values) {
    for (const auto& [variable, offset] : offsets) {
      if (variable == name) std::memcpy(bytes.data() + offset, values.data(), values.size() * 4);
    }
  }
  void SetInteger(const std::string& name, uint32_t value) {
    for (const auto& [variable, offset] : offsets) {
      if (variable == name) std::memcpy(bytes.data() + offset, &value, 4);
    }
  }
};

// The six cube colours (c2-c7: ambient_cube_lr[2], _tb[2], _fb[2], each float3 in its own register).
static const std::array<std::pair<const char*, std::vector<float>>, 3> CUBES = {{
    {"ambient_cube_lr", {0.20f, 0.10f, 0.05f, 0.f, 0.06f, 0.18f, 0.09f}},
    {"ambient_cube_tb", {0.25f, 0.22f, 0.30f, 0.f, 0.07f, 0.05f, 0.04f}},
    {"ambient_cube_fb", {0.11f, 0.15f, 0.21f, 0.f, 0.17f, 0.08f, 0.13f}},
}};

constexpr std::array<float, 3> SUN_COLOUR = {0.35f, 0.3f, 0.25f};

struct Frame {
  UINT samples = 1;
  std::vector<Buffer> buffers;
  std::array<ComPtr<ID3D11ShaderResourceView>, 64> views = {};
  std::array<ID3D11SamplerState*, 16> samplers = {};
  std::array<UINT, 4> gbuffer_slots = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
  UINT ao_slot = UINT_MAX;
  std::vector<std::string> other_textures;  // random pictures
};

// `by_name` (part 3: a sun build and its shadowed twin see the same inputs): every constant and picture seeded by its
// name, not its place; the twin's shadow maps (every texture named *ShadowBuffer*: the sun's atlas sHardShadowBuffer,
// Rome II's baked sBakedShadowBuffer_30 / g_tBakedShadowBuffer) all lit (FLT_MAX: every receiver is nearer). `half_shadowed`
// (part 5, with it): each of their values lit or shadowed (0) by chance instead, and shadowmap_PS's first split over the whole view.
// Two kinds of map are their own case. One read by a comparison sampler (*ShadowBuffer_SM50) has one channel, as the game's: Direct3D
// compares no R32G32B32A32_FLOAT texture, there every comparison came out lit. One whose shader compares no depth (it reads neither
// the map's size nor the split's z row: Attila's 39BCCAB9, BA04D236, 8414658A, B0B816EB) holds the light that passes itself:
// `half_shadowed` gives it values in [0, 1].
static bool MakeFrame(const std::vector<uint8_t>& code, Frame* frame, bool by_name = false, bool half_shadowed = false) {
  const auto seed = [](const std::string& name) {
    uint32_t value = 2166136261u;  // FNV-1a
    for (const char letter : name) value = (value ^ static_cast<uint8_t>(letter)) * 16777619u;
    return value;
  };
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))) return false;
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  for (UINT index = 0; index < shader_desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(index, &parameter);
    if (parameter.SystemValueType != D3D_NAME_POSITION && parameter.SystemValueType != D3D_NAME_SAMPLE_INDEX) return false;
  }
  constexpr float SX = 1.2f, SY = 1.6f, JX = 0.002f, JY = -0.003f, Z_NEAR = 0.5f, Z_FAR = 1000.f;
  constexpr float A = Z_FAR / (Z_FAR - Z_NEAR), B = -Z_NEAR * Z_FAR / (Z_FAR - Z_NEAR);
  const std::vector<float> perspective = {SX, 0.f, JX, 0.f, 0.f, SY, JY, 0.f, 0.f, 0.f, A, B, 0.f, 0.f, 1.f, 0.f};
  const std::vector<float> inverse_perspective = {1.f / SX, 0.f, 0.f, -JX / SX, 0.f, 1.f / SY, 0.f, -JY / SY,
                                                  0.f,      0.f, 0.f, 1.f,      0.f, 0.f,      1.f / B, -A / B};
  const std::vector<float> identity = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
  const float sun_length = std::sqrt(0.35f * 0.35f + 0.8f * 0.8f + 0.45f * 0.45f);
  const std::vector<float> sun = {0.35f / sun_length, -0.8f / sun_length, 0.45f / sun_length};
  std::mt19937 rng(64 + shader_desc.InstructionCount);
  D3D11_SHADER_VARIABLE_DESC map_size = {};
  reflection->GetConstantBufferByName("shadowmap_PS")->GetVariableByName("g_vHardShadowBufferSize")->GetDesc(&map_size);
  const bool holds_light = (map_size.uFlags & D3D_SVF_USED) == 0;
  for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    const std::string name = bind.Name;
    if (bind.Type == D3D_SIT_SAMPLER) {
      if (bind.BindPoint < frame->samplers.size()) {
        frame->samplers[bind.BindPoint] = ((bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0) ? comparison.Get() : point_clamp.Get();
      }
      continue;
    }
    if (bind.Type == D3D_SIT_TEXTURE) {
      const auto channel = name.find("gbuffer_channel_");
      if (channel != std::string::npos && name.size() > channel + 16 && name[channel + 16] >= '1' && name[channel + 16] <= '4') {
        frame->gbuffer_slots[name[channel + 16] - '1'] = bind.BindPoint;
        if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS) frame->samples = MS;
        continue;
      }
      if (name == "s_ssao") {
        frame->ao_slot = bind.BindPoint;
        continue;
      }
      frame->other_textures.push_back(name);
      const uint32_t picture_seed = by_name ? seed(name) : (900 + bind.BindPoint);
      const bool shadow_map = by_name && name.find("ShadowBuffer") != std::string::npos;
      const bool by_chance = half_shadowed && shadow_map;
      const std::optional<float> lit = ((shadow_map && !(by_chance && holds_light)) ? std::optional<float>(FLT_MAX) : std::nullopt);
      const UINT channels = ((shadow_map && name.find("ShadowBuffer_SM50") != std::string::npos) ? 1 : 4);
      switch (bind.Dimension) {
        case D3D_SRV_DIMENSION_TEXTURECUBE:
          frame->views[bind.BindPoint] = Picture(16, 16, 6, true, picture_seed);
          break;
        case D3D_SRV_DIMENSION_TEXTURE2DARRAY:
          frame->views[bind.BindPoint] = Picture(64, 64, 4, false, picture_seed, lit, by_chance && !holds_light, channels);
          break;
        case D3D_SRV_DIMENSION_TEXTURE2D:
          frame->views[bind.BindPoint] = Picture(64, 64, 1, false, picture_seed, lit, by_chance && !holds_light, channels);
          break;
        default:
          frame->other_textures.back() += "(UNBOUND)";
          break;
      }
      continue;
    }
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
      buffer.offsets.emplace_back(variable_desc.Name, variable_desc.StartOffset);
      const bool integer = type_desc.Type == D3D_SVT_INT || type_desc.Type == D3D_SVT_UINT || type_desc.Type == D3D_SVT_BOOL;
      std::mt19937 named(seed(variable_desc.Name));
      std::mt19937& values = by_name ? named : rng;
      for (UINT offset = 0; offset + 4 <= variable_desc.Size; offset += 4) {
        const float value = std::uniform_real_distribution<float>(0.1f, 0.9f)(values);
        const uint32_t one = 1;
        std::memcpy(buffer.bytes.data() + variable_desc.StartOffset + offset, integer ? static_cast<const void*>(&one) : static_cast<const void*>(&value), 4);
      }
    }
    buffer.Set("view", identity);
    buffer.Set("inv_view", identity);
    buffer.Set("projection", perspective);
    buffer.Set("view_projection", perspective);
    buffer.Set("inv_projection", inverse_perspective);
    buffer.Set("inv_view_projection", inverse_perspective);
    buffer.Set("g_overlay_view_projection", perspective);
    buffer.Set("camera_position", {0.f, 0.f, -0.5f});
    buffer.Set("g_screen_size", {float(W), float(H), 1.f / W, 1.f / H});
    buffer.Set("g_viewport_dimensions", {float(W), float(H), 1.f / W, 1.f / H});
    buffer.Set("g_render_target_dimensions", {float(W), float(H), 1.f / W, 1.f / H});
    buffer.Set("g_vpos_texel_offset", {0.f});
    buffer.Set("sun_direction", sun);
    buffer.Set("sun_colour", {SUN_COLOUR.begin(), SUN_COLOUR.end()});
    buffer.SetInteger("g_apply_environment_specular", 0);
    if (half_shadowed) {
      // The view's own x and y as the map's [0, 1], its depth in (0, 1): between the maps' 0 and FLT_MAX.
      const std::array<float, 16> split = {0.5f * SX, 0.f, 0.5f + (0.5f * JX), 0.f, 0.f, -0.5f * SY, 0.5f - (0.5f * JY), 0.f, 0.f, 0.f, A, B, 0.f, 0.f, 1.f, 0.f};
      std::vector<float> splits;
      for (int index = 0; index < 4; ++index) splits.insert(splits.end(), split.begin(), split.end());
      std::vector<float> distances(17, 0.f);  // float[5], a register each
      for (int index = 1; index < 5; ++index) distances[size_t{4} * index] = 1e6f * static_cast<float>(index);
      buffer.Set("g_amHardSplit", splits);
      buffer.Set("g_amSoftSplit", splits);
      buffer.Set("g_split_distances", distances);
      buffer.Set("g_iSplitCount", {4.f});
      buffer.Set("g_split_uv_texture_bounds", {0.f, 0.f, 1.f, 1.f});
      buffer.Set("g_vHardShadowBufferSize", {64.f, 64.f, 1.f / 64.f, 1.f / 64.f});
      buffer.Set("g_vSoftShadowBufferSize", {64.f, 64.f, 1.f / 64.f, 1.f / 64.f});
      buffer.Set("g_sample_bias", {0.f});
    }
    frame->buffers.push_back(std::move(buffer));
  }
  for (auto& buffer : frame->buffers) buffer.SetInteger("g_num_of_samples", frame->samples);
  return std::ranges::none_of(frame->gbuffer_slots, [](UINT slot) { return slot == UINT_MAX; }) && frame->ao_slot != UINT_MAX;
}

struct Inputs {
  bool hdr = true;
  bool zero_cubes = false;
  bool half_cubes = false;
  float share = -1.f;  // t51's texel (below 0: unbound)
  bool sun_off = false;  // sun_colour 0
  ID3D11ShaderResourceView* occlusion = nullptr;  // t49 (null: unbound)
  bool against_view = false;  // part 3's frame (b): sun_direction AGAINST_VIEW
  float render_share = 0.f;  // SHOULD 1's CS3: cb12's xyzw (0: unbound, as at 100%, which view_share's patch reads as 1)
  ID3D11ShaderResourceView* ambient = nullptr;  // part 4: t51 (else `share`'s)
  ID3D11ShaderResourceView* ao = nullptr;       // part 4: s_ssao (null: ao_view)
  ID3D11ShaderResourceView* tint = nullptr;     // part 5: t50 (null: unbound)
  std::array<float, 3> sun_filter = {1.f, 1.f, 1.f};  // part 5: x sun_colour
};

// Part 3's frame (b): the sun against the view (the camera at z -0.5 looks along +z), V.(-L) > 0: the skins' translucency
// lobe lit. [OURS: any direction against the view lights it; this one is off-axis so N.L and V.L both vary.]
static const float AGAINST_LENGTH = std::sqrt(0.15f * 0.15f + 0.25f * 0.25f + 1.f);
static const std::vector<float> AGAINST_VIEW = {0.15f / AGAINST_LENGTH, 0.25f / AGAINST_LENGTH, -1.f / AGAINST_LENGTH};

static ComPtr<ID3D11ShaderResourceView> ao_view, share_one, share_half;

// One draw of the band from `first_row` at the targets' sample count: its every value (pixel, sample, channel) in order.
static std::vector<float> Draw(const Frame& frame, const Targets& targets, ID3D11PixelShader* shader, const Inputs& inputs, UINT first_row) {
  std::vector<ComPtr<ID3D11Buffer>> made;
  for (Buffer buffer : frame.buffers) {
    buffer.Set("g_hdr_on", {inputs.hdr ? 1.f : 0.f});
    for (const auto& [name, colours] : CUBES) {
      std::vector<float> scaled = colours;
      for (float& value : scaled) value *= inputs.zero_cubes ? 0.f : (inputs.half_cubes ? 0.5f : 1.f);
      buffer.Set(name, scaled);
    }
    if (inputs.sun_filter != std::array{1.f, 1.f, 1.f}) {
      buffer.Set("sun_colour", {SUN_COLOUR[0] * inputs.sun_filter[0], SUN_COLOUR[1] * inputs.sun_filter[1], SUN_COLOUR[2] * inputs.sun_filter[2]});
    }
    if (inputs.sun_off) buffer.Set("sun_colour", {0.f, 0.f, 0.f});
    if (inputs.against_view) buffer.Set("sun_direction", AGAINST_VIEW);
    made.push_back(Constants(buffer.bytes));
    context->PSSetConstantBuffers(buffer.slot, 1, made.back().GetAddressOf());
  }
  if (inputs.render_share > 0.f) {
    std::vector<uint8_t> share(16);
    for (size_t at = 0; at < share.size(); at += 4) std::memcpy(share.data() + at, &inputs.render_share, 4);
    made.push_back(Constants(share));
    context->PSSetConstantBuffers(view_share_patch::SLOT, 1, made.back().GetAddressOf());
  }
  std::array<ID3D11ShaderResourceView*, 64> views = {};
  for (size_t index = 0; index < views.size(); ++index) views[index] = frame.views[index].Get();
  for (size_t channel = 0; channel < 4; ++channel) views[frame.gbuffer_slots[channel]] = targets.gbuffer[channel].view.Get();
  views[frame.ao_slot] = (inputs.ao != nullptr) ? inputs.ao : ao_view.Get();
  if (inputs.share >= 0.f) views[ambient_patch::AMBIENT_SLOT] = (inputs.share == 1.f) ? share_one.Get() : share_half.Get();
  if (inputs.ambient != nullptr) views[ambient_patch::AMBIENT_SLOT] = inputs.ambient;
  if (inputs.occlusion != nullptr) views[ambient_patch::MASK_SLOT] = inputs.occlusion;
  if (inputs.tint != nullptr) views[ambient_patch::TINT_SLOT] = inputs.tint;
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->PSSetSamplers(0, static_cast<UINT>(frame.samplers.size()), frame.samplers.data());
  const float clear[4] = {-7.f, -7.f, -7.f, -7.f};
  context->ClearRenderTargetView(targets.target.target.Get(), clear);
  ID3D11RenderTargetView* target = targets.target.target.Get();
  context->OMSetRenderTargets(1, &target, nullptr);
  SetBand(first_row);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(shader, nullptr, 0);
  context->Draw(3, 0);
  context->ClearState();
  if (targets.samples > 1) {
    std::vector<uint8_t> bytes(16, 0);
    std::memcpy(bytes.data(), &first_row, 4);
    const auto band = Constants(bytes);
    context->CSSetShader(samples_shader.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, band.GetAddressOf());
    ID3D11ShaderResourceView* source = targets.target.view.Get();
    context->CSSetShaderResources(0, 1, &source);
    context->CSSetUnorderedAccessViews(0, 1, targets.side_by_side_uav.GetAddressOf(), nullptr);
    context->Dispatch(W / 8, BAND / 8, 1);
    context->ClearState();
    context->CopyResource(targets.staging.Get(), targets.side_by_side.Get());
  } else {
    const D3D11_BOX box = {.left = 0, .top = first_row, .front = 0, .right = W, .bottom = first_row + BAND, .back = 1};
    context->CopySubresourceRegion(targets.staging.Get(), 0, 0, 0, 0, targets.target.texture.Get(), 0, &box);
  }
  const size_t row_floats = size_t{W} * targets.samples * 4;
  std::vector<float> values(row_floats * BAND);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(targets.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  for (UINT y = 0; y < BAND; ++y) {
    std::memcpy(values.data() + y * row_floats, static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, row_floats * 4);
  }
  context->Unmap(targets.staging.Get(), 0);
  return values;
}

static uint64_t BitsApart(const std::vector<float>& a, const std::vector<float>& b) {
  if (a.size() != b.size() || a.empty()) return UINT64_MAX;
  uint64_t apart = 0;
  for (size_t at = 0; at < a.size(); ++at) apart += (std::bit_cast<uint32_t>(a[at]) != std::bit_cast<uint32_t>(b[at])) ? 1 : 0;
  return apart;
}

struct References {
  std::vector<float> g, gs, gc;
};

// A count summed over the bands (UINT64_MAX, a band not read back, stays).
static void Add(uint64_t* total, uint64_t part) {
  *total = (*total == UINT64_MAX || part == UINT64_MAX) ? UINT64_MAX : *total + part;
}

struct Linear {
  uint64_t outside = 0;    // values beyond tol
  uint64_t judged = 0;     // values judged
  uint64_t pixels = 0;     // pixels (samples) in all
  uint64_t qualified = 0;  // pixels with all four values judged
  double largest = 0.0;    // the largest |p - expected| / tol
  void Add(const Linear& band) {
    ::Add(&outside, band.outside);
    judged += band.judged;
    pixels += band.pixels;
    qualified += band.qualified;
    largest = std::max(largest, band.largest);
  }
};

// |p - (a G + b Gs + c Gc)| against tol = 4 x 2^-23 x (|G| + |Gs| + |Gc|); `clamped`: only values whose G, Gs and Gc lie
// in [0, 0.999].
static Linear Apart(const std::vector<float>& p, const std::vector<float>& g_values, const std::vector<float>& gs_values,
                    const std::vector<float>& gc_values, double a, double b, double c, bool clamped) {
  Linear linear;
  if (p.size() != g_values.size()) {
    linear.outside = UINT64_MAX;
    return linear;
  }
  const auto inside = [](float value) { return value >= 0.f && value <= 0.999f; };
  for (size_t pixel = 0; pixel < p.size(); pixel += 4) {
    ++linear.pixels;
    int judged = 0;
    for (size_t at = pixel; at < pixel + 4; ++at) {
      if (clamped && !(inside(g_values[at]) && inside(gs_values[at]) && inside(gc_values[at]))) continue;
      ++judged;
      const double g = g_values[at], gs = gs_values[at], gc = gc_values[at];
      const double tolerance = 4.0 * std::ldexp(1.0, -23) * (std::fabs(g) + std::fabs(gs) + std::fabs(gc));
      const double difference = std::fabs(static_cast<double>(p[at]) - (a * g + b * gs + c * gc));
      if (difference > tolerance) ++linear.outside;
      if (tolerance > 0.0) {
        linear.largest = std::max(linear.largest, difference / tolerance);
      } else if (difference > 0.0) {
        linear.largest = INFINITY;
      }
    }
    linear.judged += judged;
    linear.qualified += (judged == 4) ? 1 : 0;
  }
  return linear;
}

// PA-C1's W2: the pixels with Dd > 1e-4 x max(1, |Gc|) in a value, and those of them where `p` is not Gc bit for bit.
static std::pair<uint64_t, uint64_t> DiffuseLeft(const std::vector<float>& p, const References& x) {
  uint64_t pixels = 0, apart = 0;
  for (size_t pixel = 0; pixel + 4 <= p.size(); pixel += 4) {
    bool diffuse = false, differs = false;
    for (size_t at = pixel; at < pixel + 4; ++at) {
      diffuse = diffuse || (static_cast<double>(x.gs[at]) - x.gc[at]) > 1e-4 * std::max(1.0, std::fabs(static_cast<double>(x.gc[at])));
      differs = differs || std::bit_cast<uint32_t>(p[at]) != std::bit_cast<uint32_t>(x.gc[at]);
    }
    pixels += diffuse ? 1 : 0;
    apart += (diffuse && differs) ? 1 : 0;
  }
  return {pixels, apart};
}

static uint64_t NotFinite(const std::vector<float>& values) {
  return static_cast<uint64_t>(std::ranges::count_if(values, [](float value) { return !std::isfinite(value); }));
}

static ComPtr<ID3D11PixelShader> Shader(const std::vector<uint8_t>& code) {
  ComPtr<ID3D11PixelShader> shader;
  if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader))) return nullptr;
  return shader;
}

// Part 4 (its bars in the file's head).
constexpr std::array<uint32_t, 24> BOUNCES = {0x4816852C, 0x73310E1D, 0x837C91EB, 0x95A706E4, 0x9A79AB20, 0xB01BD600, 0xB6DA03C5, 0xC64DB947,
                                              0xCA3AAE00, 0xE7BAB48E, 0xFAD02810, 0xFE8DFAA1, 0x32539E8C, 0x54C48CB4, 0x60D325D6, 0x66A4E910,
                                              0x7B036C94, 0xB3D8781B, 0xC7E46DDE, 0xCE8427DD, 0xCF85CE09, 0xDFCD4A25, 0xE86B51A4, 0xEBFFED86};
constexpr std::array<uint32_t, 24> PLAIN_AO = {0x00D1F51E, 0x085807B8, 0x23E4B7D8, 0x39BCCAB9, 0x592DA747, 0x6202730B, 0x94E77C68, 0xBA04D236,
                                               0xCC911898, 0xD40229F1, 0xD620D623, 0xDF104626, 0x0969A752, 0x0C1E6AE3, 0x1B03A9FA, 0x2E104183,
                                               0x44519729, 0x52252829, 0x8414658A, 0x8D6F220D, 0xB0B816EB, 0xB5D97BD8, 0xB8693711, 0xCE41C3F9};
// PLAIN_AO without the 4 skins without a shadow.
constexpr std::array<uint32_t, 20> SKIN_BOUNCES = {0x00D1F51E, 0x085807B8, 0x23E4B7D8, 0x39BCCAB9, 0x6202730B, 0x94E77C68, 0xBA04D236,
                                                   0xCC911898, 0xD620D623, 0xDF104626, 0x0C1E6AE3, 0x1B03A9FA, 0x2E104183, 0x44519729,
                                                   0x52252829, 0x8414658A, 0x8D6F220D, 0xB0B816EB, 0xB5D97BD8, 0xCE41C3F9};
constexpr std::array<float, 5> BOUNCE_AO = {1.f, 0.5f, 0.25f, 0.05f, 0.0005f};
constexpr UINT BOUNCE_ROW = 960;

// The chain with the macro.
static std::vector<uint8_t> BounceChain(const std::vector<uint8_t>& code, uint32_t colour_register, uint32_t sites, const SunShadow& sun) {
  bool foliage = false;
  const auto shadow = ambient_patch_traced_gi::Patch(code, false, colour_register, false, sun.whole_light, sun.shadowless || sun.whole_light, sun.lobe_reads);
  auto ambient = ambient_patch_traced_gi::PatchAmbient(shadow.empty() ? code : shadow, &foliage, sites);
  if (!ambient.empty()) return ambient;
  return shadow.empty() ? code : shadow;
}

// `code` cut right after its first read of the texture at `slot`, what it read put out as o0; `channels`: the component of
// o0 each of the texture's channels is in (4: not read). Empty: no such read outside every branch.
static std::vector<uint8_t> CutAfterRead(const std::vector<uint8_t>& code, UINT slot, std::array<uint32_t, 4>* channels) {
  namespace dxbc = twattila::dxbc;
  constexpr uint32_t TYPE_TEMP = 0, TYPE_OUTPUT = 2, TYPE_RESOURCE = 7;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  size_t depth = 0;
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    depth += (opcode == dxbc::OP_IF) ? 1 : 0;
    depth -= (opcode == dxbc::OP_ENDIF) ? 1 : 0;
    if (opcode != dxbc::OP_CUSTOMDATA && (opcode < dxbc::OP_DCL_RESOURCE || opcode > dxbc::OP_DCL_GLOBAL_FLAGS)) {
      size_t next = at + 1;
      for (uint32_t token = tokens[at]; (token >> 31) != 0; ++next) token = tokens[next];
      dxbc::Operand dest, operand;
      for (size_t index = 0; next < at + length; ++index) {
        const size_t operand_length = dxbc::ParseOperand(tokens, next, at + length, &operand);
        if (operand_length == 0) return {};
        next += operand_length;
        if (index == 0) dest = operand;
        if (operand.type != TYPE_RESOURCE || operand.index[0] != slot) continue;
        if (depth != 0 || dest.type != TYPE_TEMP) return {};
        channels->fill(4);
        for (uint32_t component = 0; component < 4; ++component) {
          if (((dest.select >> component) & 1) != 0) (*channels)[(operand.select >> (2 * component)) & 3] = component;
        }
        const std::array<uint32_t, 6> cut = {dxbc::OP_MOV | (5u << 24), 2u | (0xFu << 4) | (TYPE_OUTPUT << 12) | (1u << 20), 0,
                                             2u | (1u << 2) | (0xE4u << 4) | (1u << 20), dest.index[0], dxbc::OP_RET | (1u << 24)};
        tokens.resize(at + length);
        tokens.insert(tokens.end(), cut.begin(), cut.end());
        tokens[1] = static_cast<uint32_t>(tokens.size());
        return dxbc::Write(code, program);
      }
    }
    at += length;
  }
  return {};
}

// `code` with its last step's branch off (the last if_nz on `and x, y, l(1)`: the overlay on the light) and o0 not saturated.
// Empty: no such branch.
static std::vector<uint8_t> NoOverlay(const std::vector<uint8_t>& code) {
  namespace dxbc = twattila::dxbc;
  constexpr uint32_t OP_AND = 1, TYPE_OUTPUT = 2, SATURATE = 1u << 13;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  size_t mask = 0;  // that l(1)
  size_t last = 0;  // the instruction before: its last token where it is an `and`
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    if (opcode == dxbc::OP_IF && last != 0 && tokens[last] == 1) {
      mask = last;
    }
    if (opcode != dxbc::OP_CUSTOMDATA && (opcode < dxbc::OP_DCL_RESOURCE || opcode > dxbc::OP_DCL_GLOBAL_FLAGS) && length > 2) {
      size_t next = at + 1;
      for (uint32_t token = tokens[at]; (token >> 31) != 0; ++next) token = tokens[next];
      if (dxbc::Operand dest; dxbc::ParseOperand(tokens, next, at + length, &dest) != 0 && dest.type == TYPE_OUTPUT) {
        tokens[at] &= ~SATURATE;
      }
    }
    last = (opcode == OP_AND) ? (at + length - 1) : 0;
    at += length;
  }
  if (mask == 0) return {};
  tokens[mask] = 0;
  return dxbc::Write(code, program);
}

struct BounceCount {
  uint64_t judged = 0, outside = 0, alpha = 0, values = 0;
  uint64_t must_fail = 0, passed = 0;  // C1's values, and those within the tolerance
  uint64_t beyond = 0;                 // outside and more than 2^-23 off (told, no bar)
  uint64_t outside_first = 0;          // of the bar's first term alone (told, no bar)
  double largest = 0.0;                // |p - expected| / tol
  double largest_first = 0.0;
  std::array<double, 4> worst = {};    // there: G, Gc, F, the difference in 2^-24
};

// `p` against the bar B1; `ao_offset`: the AO taken that many pixels to the right (C4). `game_ao` / `colour`: what the shader
// read, its channels at `ao_channels` / `colour_channels`. `lit` / `lit_none`: L and Lc. `skin`: the albedo is the colour itself.
// `fixed_factor`: this factor instead of RTXPT's (the null).
static BounceCount JudgeBounce(const std::vector<float>& p, const std::vector<float>& g, const std::vector<float>& gc, const std::vector<float>& lit,
                               const std::vector<float>& lit_none, const std::vector<float>& ao, const std::array<uint32_t, 4>& ao_channels, const std::vector<float>& colour,
                               const std::array<uint32_t, 4>& colour_channels, bool clamped, bool skin, UINT samples, UINT ao_offset = 0,
                               double fixed_factor = 0.0) {
  BounceCount count;
  if (p.empty() || g.size() != p.size() || gc.size() != p.size() || lit.size() != p.size() || lit_none.size() != p.size() || ao.size() != p.size() || colour.size() != p.size()) {
    count.outside = UINT64_MAX;  // a draw not read back
    return count;
  }
  const auto inside = [](double value) { return value >= 0.0 && value <= 0.999; };
  for (size_t pixel = 0; pixel < p.size(); pixel += 4) {
    if ((pixel / 4 / samples) % W + ao_offset >= W) continue;
    const float occlusion = ao[pixel + size_t{ao_offset} * samples * 4 + ao_channels[0]];
    const float dielectric = (skin ? 1.f : (1.f - colour[pixel + colour_channels[3]]));
    count.alpha += (std::bit_cast<uint32_t>(p[pixel + 3]) != std::bit_cast<uint32_t>(g[pixel + 3])) ? 1 : 0;
    for (size_t channel = 0; channel < 3; ++channel) {
      const float raw = colour[pixel + colour_channels[channel]];
      const float albedo = (skin ? raw : ((raw * raw) * dielectric));
      const float divisor = (occlusion > 1e-3f) ? (1.f - albedo * (1.f - occlusion)) : 1.f;
      // The shader's mad may round once or twice (D3D11 allows both): the divisor each way, the nearer one judged.
      const float fused = (occlusion > 1e-3f) ? std::fma(-albedo, 1.f - occlusion, 1.f) : 1.f;
      const double game = g[pixel + channel], without = gc[pixel + channel];
      const auto with = [&](double by) { return without + (game - without) * by; };
      const auto apart = [&](double by) { return std::fabs(static_cast<double>(p[pixel + channel]) - with(by)); };
      double factor = 1.0 / static_cast<double>(divisor);
      if (apart(1.0 / static_cast<double>(fused)) < apart(factor)) factor = 1.0 / static_cast<double>(fused);
      if (fixed_factor > 0.0) factor = fixed_factor;
      const double expected = with(factor);
      ++count.values;
      if (clamped && !(inside(game) && inside(without) && inside(expected))) continue;
      ++count.judged;
      const double first_term = 4.0 * std::ldexp(1.0, -23) * (std::fabs(game) + std::fabs(without)) * factor;
      const double before = lit[pixel + channel], before_none = lit_none[pixel + channel];
      const double tolerance = first_term
                               + std::ldexp(1.0, -24) * (std::fabs(before_none + (before - before_none) * factor) + factor * std::fabs(before)
                                                         + std::fabs(factor - 1.0) * std::fabs(before_none));
      const double difference = apart(factor);
      const bool outside = !(difference <= tolerance);
      count.outside += outside ? 1 : 0;
      count.outside_first += !(difference <= first_term) ? 1 : 0;
      if (first_term > 0.0) count.largest_first = std::max(count.largest_first, difference / first_term);
      count.beyond += (outside && difference > std::ldexp(1.0, -23)) ? 1 : 0;
      if (tolerance > 0.0 && difference / tolerance > count.largest) {
        count.largest = difference / tolerance;
        count.worst = {game, without, factor, difference / std::ldexp(1.0, -24)};
      }
      if (albedo > 0.1f && occlusion < 1.f && game - without > 1e-4 * std::max(1.0, std::fabs(without))) {
        ++count.must_fail;
        count.passed += outside ? 0 : 1;
      }
    }
  }
  return count;
}

// Part 1's verdict on a row, on the game's bytes or (SHOULD 1) on view_share's patch of them; the kinds in the order
// of the per-game line's counts.
enum Kind { SAME_BYTES, SHADOWLESS_ALONE, PA_SITE, PA2_NEWLY, OTHER_NEWLY, OTHER_BYTES };
struct Judged {
  Chained now;     // this tree's chain
  Chained before;  // -Base's
  Chained without;  // this tree's without SunDraw::whole_light
  bool patched = false;  // this tree's Patch not empty
  Kind kind = SAME_BYTES;
  bool ok = true;
  const char* verdict = nullptr;  // printed when set
};

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  const std::filesystem::path repo = argv[1], dumps = argv[2], base_folder = argv[3], before_folder = argv[4];
  constexpr std::array<const char*, 8> GAMES = {"twattila", "twrome2", "twthronesofbritannia", "twtroy", "twpharaohdynasties", "twwarhammer",
                                                "twwarhammer2", "twwarhammer3"};
  // The proof's lists (coord_1218 r2019_pa\pa_skins.md, r2019_pa3\pa3.md): PA (AMBIENT_SECOND_CUBE) and PA2 (the site's
  // mad not on .xyz).
  const std::set<uint32_t> PA = {0x592DA747, 0xD40229F1, 0x0969A752, 0xB8693711, 0x6DD888D9, 0xB2616A57,
                                 0x6260ABCD, 0xAFDB7895, 0xC8144F27, 0x7BC3D213, 0x220892C3, 0xC4D3B93D};
  const std::set<uint32_t> PA2 = {0x837C91EB, 0xCA3AAE00, 0x9A79AB20, 0xFE8DFAA1, 0x39BCCAB9, 0xBA04D236, 0x94E77C68,
                                  0xCC911898, 0xD620D623, 0xDF104626, 0x8414658A, 0xB0B816EB,              // Attila
                                  0x091A8FCC, 0x86DAA88A, 0x1B6DC4CE, 0x55568999, 0x498A0B2F, 0xFC564308,  // Rome II
                                  0xDB252846, 0x2AFF2B56, 0x071E388A, 0x6D9D01EB, 0x2742D8F3, 0xDB5CAA8F, 0x531B293D,
                                  0x8C667CF0, 0xF1009ADE, 0xADFD3FFB};  // Thrones
  const std::set<uint32_t> CONTROLS = {0xB6DA03C5, 0x00D1F51E};
  // R-2042 G2 (allshaders_rt\audit.md, r2042_shadow\bars_g2_fix.md): the shadows-off sun builds (SunDraw::shadowless;
  // dx11_sm_3_0 and sm_4_1 _ms slm / skinlm high / lowdef) and their shadowed twins, the same entries in the hardware fetch4
  // builds (names.tsv).
  struct ShadowlessTwin {
    std::string game;
    uint32_t hash;
    uint32_t twin;
  };
  const std::array<ShadowlessTwin, 24> SHADOWLESS_TWINS = {{
      {"twattila", 0x837C91EB, 0x95A706E4}, {"twattila", 0xCA3AAE00, 0x73310E1D},
      {"twattila", 0x592DA747, 0xDF104626}, {"twattila", 0xD40229F1, 0xD620D623},
      {"twattila", 0x66A4E910, 0xDFCD4A25}, {"twattila", 0xB3D8781B, 0xCF85CE09},
      {"twattila", 0x0969A752, 0x52252829}, {"twattila", 0xB8693711, 0x0C1E6AE3},
      {"twrome2", 0x9DECD766, 0x4C4B1D0F}, {"twrome2", 0x7A216579, 0x81058A1E},
      {"twrome2", 0x6DD888D9, 0x1B6DC4CE}, {"twrome2", 0xB2616A57, 0x55568999},
      {"twrome2", 0x5167CB92, 0xFA91A41F}, {"twrome2", 0x6B9FD3CD, 0x75650CEB},
      {"twrome2", 0x6260ABCD, 0x25DD62CD}, {"twrome2", 0xAFDB7895, 0x6CCDF7BA},
      {"twthronesofbritannia", 0x3922F24C, 0x70F6E2EA}, {"twthronesofbritannia", 0x6F789EEE, 0x2A84FFA0},
      {"twthronesofbritannia", 0xC8144F27, 0x071E388A}, {"twthronesofbritannia", 0x7BC3D213, 0x6D9D01EB},
      {"twthronesofbritannia", 0x13781D8E, 0x70C16A46}, {"twthronesofbritannia", 0xDBF9617F, 0x94D77BBB},
      {"twthronesofbritannia", 0x220892C3, 0x46D58C5F}, {"twthronesofbritannia", 0xC4D3B93D, 0x576A0891},
  }};

  // 1. Bytes. AMBIENT_SITES_G2_BASE=1 (run.ps1 -G2Base): -Base is R-2019's merged code, only G2's rows may differ.
  const char* g2_base_name = std::getenv("AMBIENT_SITES_G2_BASE");
  const bool g2_base = g2_base_name != nullptr && std::string(g2_base_name) == "1";
  struct Drawn {
    std::string game;
    uint32_t hash;
    uint32_t sites;
    uint32_t colour_register;
    std::filesystem::path path;  // read again at its draws (one shader at a time)
    bool multisampled;
    SunShadow shadow;  // its chain as the runtime's (t49 unbound in part 2: the game's sun)
  };
  std::vector<Drawn> drawn;
  std::set<uint32_t> pa_seen, pa2_seen;
  // Rows with SunDraw::shadowless whose Patch is now not empty (-Base's empty), by game.
  std::set<std::pair<std::string, uint32_t>> shadowless_seen;
  struct GameTable {
    std::vector<Row> rows;
    std::filesystem::path cso;
    uint32_t colour_register = 1;
  };
  std::map<std::string, GameTable> tables;  // part 3's rows and twins
  std::map<std::string, ViewShare> view_shares;  // each game's view_share settings (SHOULD 1; part 2's PA rows too)
  // SHOULD 1 (r2042_shadow\bars_should1.md): rows view_share's patch changes; rows judged otherwise on it (S1-1); rows
  // whose t51 block follows another instruction on it (S1-2); PA rows, and those whose sites-0 chain on it has another
  // site (CS1: all must), of them with no site.
  int shared_rows = 0, s1_verdicts_apart = 0, s1_sites_apart = 0, cs1_rows = 0, cs1_apart = 0, cs1_no_site = 0;
  for (const char* game : GAMES) {
    const std::string text = ReadText(repo / "src/games" / game / "addon.cpp");
    const std::string base_text = ReadText(base_folder / (std::string(game) + "_addon.cpp"));
    const bool attila = std::string(game) == "twattila";
    uint32_t colour_register = 1;
    if (std::smatch match; std::regex_search(text, match, std::regex("sun_colour_register = (\\d+);"))) colour_register = std::stoul(match[1]);
    const auto rows = Rows(text);
    const auto base_rows = Rows(base_text);
    const auto cso = dumps / (std::string("dump_shader_") + game + "_pack") / "cso";
    tables[game] = {.rows = rows, .cso = cso, .colour_register = colour_register};
    const ViewShare& view_share = view_shares[game] = ViewShareOf(text);
    int counted = 0, missing = 0, logged = 0, base_logged = 0, game_shared = 0;
    std::array<int, 6> kinds = {};  // by Kind
    if (rows.empty() || rows.size() != base_rows.size()) {
      std::printf("%s: %zu rows, -Base %zu: FAIL\n", game, rows.size(), base_rows.size());
      ++failures;
      continue;
    }
    for (size_t index = 0; index < rows.size(); ++index) {
      const Row& row = rows[index];
      const Row& base_row = base_rows[index];
      if (base_row.hash != row.hash) {
        std::printf("  %s %08X: -Base's row %zu is %08X: FAIL\n", game, row.hash, index, base_row.hash);
        ++failures;
        continue;
      }
      const auto path = Cso(cso, row.hash);
      if (path.empty()) {
        ++missing;
        std::printf("  %s %08X: not in the dump\n", game, row.hash);
        continue;
      }
      ++counted;
      const auto code = ReadBytes(path);
      const bool second_cube = row.sites == twattila::light_bounce::AMBIENT_SECOND_CUBE;
      // The row's chains and verdict on `bytes`: the game's, or (SHOULD 1) view_share's patch of them first.
      const auto judge = [&](const std::vector<uint8_t>& bytes) {
        Judged judged{.now = Chain(bytes, colour_register, row.sites, false, row.shadow),
                      .before = Chain(bytes, colour_register, base_row.sites, true),
                      .without = Chain(bytes, colour_register, row.sites, false, {.shadowless = row.shadow.shadowless, .lobe_reads = row.shadow.lobe_reads}),
                      .patched = !ambient_patch::Patch(bytes, false, colour_register, false, row.shadow.whole_light,
                                                       row.shadow.shadowless || row.shadow.whole_light, row.shadow.lobe_reads)
                                      .empty()};
        // SunDraw::whole_light's rows are held to -Base without it: it alone may move them (below; part 5 judges it).
        const bool same = judged.without.code == judged.before.code;
        // R-2042 G2's own change (part 3 judges it): the rest of its chain -Base's bytes.
        const bool alone = row.shadow.shadowless && !same && Chain(bytes, colour_register, row.sites, false).code == judged.before.code;
        if (g2_base) {
          // -Base R-2019's merged code (b937f713e): only the flagged rows differ, each by its shadowless patch alone.
          judged.kind = same ? SAME_BYTES : (alone ? SHADOWLESS_ALONE : OTHER_BYTES);
          judged.ok = row.shadow.shadowless ? alone : same;
          judged.verdict = (judged.ok ? (alone ? "G2: its shadowless patch alone" : nullptr) : "not -Base's bytes but for G2");
        } else if (same) {
          // A PA or PA2 row with the same bytes: the fix missed it.
          judged.ok = !second_cube && !PA2.contains(row.hash) && !PA.contains(row.hash);
          judged.verdict = judged.ok ? nullptr : "the same bytes as -Base";
        } else if (alone) {
          judged.kind = SHADOWLESS_ALONE;
          judged.verdict = "G2: its shadowless patch alone";
        } else if (second_cube) {
          judged.kind = PA_SITE;
          judged.ok = PA.contains(row.hash) && judged.now.ambient && judged.before.ambient;
          judged.verdict = "PA: the second cube read's site";
        } else if (!judged.before.ambient && judged.now.ambient) {
          judged.kind = (PA2.contains(row.hash) ? PA2_NEWLY : OTHER_NEWLY);
          judged.verdict = (PA2.contains(row.hash) ? "PA2: newly patched" : "newly patched by the wider mask (not in the PA2 list)");
        } else {
          judged.kind = OTHER_BYTES;
          judged.ok = false;
          judged.verdict = "other bytes than -Base's";
        }
        if (row.shadow.whole_light) {
          if (judged.now.code == judged.without.code || judged.now.ambient != judged.without.ambient || judged.now.foliage != judged.without.foliage) {
            judged.ok = false;
            judged.verdict = "whole_light does not move it, or its ambient site is another";
          } else if (judged.verdict == nullptr) {
            judged.verdict = "its shadow on the whole of the sun's light alone";
          }
        }
        return judged;
      };
      const Judged judged = judge(code);
      if (row.shadow.shadowless && judged.patched && ambient_patch_base::Patch(code, false, colour_register).empty()) {
        shadowless_seen.insert({game, row.hash});
      }
      logged += judged.now.ambient ? 1 : 0;
      base_logged += judged.before.ambient ? 1 : 0;
      ++kinds[judged.kind];
      if (second_cube) pa_seen.insert(row.hash);
      if (PA2.contains(row.hash)) pa2_seen.insert(row.hash);
      if (judged.verdict != nullptr) {
        std::printf("  %s %08X (%s): %s; %s%s\n", game, row.hash, path.filename().string().c_str(), judged.verdict,
                    judged.now.ambient ? (judged.now.foliage ? "Its diffuse ambient patched (foliage)." : "Its diffuse ambient patched.")
                                       : "no ambient site",
                    judged.ok ? "" : ": FAIL");
      }
      failures += judged.ok ? 0 : 1;
      // SHOULD 1: the runtime's chain, view_share's patch first: the same verdict (S1-1), the same site (S1-2), CS1.
      const auto shared = Shared(code, row.hash, view_share);
      game_shared += (shared.code != code) ? 1 : 0;
      const Judged on_shared = judge(shared.code);
      const bool same_verdict = on_shared.kind == judged.kind && on_shared.ok == judged.ok && on_shared.patched == judged.patched
                                && on_shared.now.ambient == judged.now.ambient && on_shared.before.ambient == judged.before.ambient;
      const auto site = AmbientSite(judged.now.code);
      const auto shared_site = AmbientSite(on_shared.now.code);
      const bool same_site = !judged.now.ambient || shared_site == site;
      if (!same_verdict || !same_site) {
        std::printf("  %s %08X: SHOULD 1 view_share first: %s (on the game's bytes %s); the t51 block after \"%s\", %d t51 read(s) "
                    "(on the game's bytes after \"%s\", %d): FAIL\n",
                    game, row.hash, on_shared.verdict != nullptr ? on_shared.verdict : "no verdict",
                    judged.verdict != nullptr ? judged.verdict : "no verdict", shared_site.first.c_str(), shared_site.second,
                    site.first.c_str(), site.second);
        ++failures;
      }
      s1_verdicts_apart += same_verdict ? 0 : 1;
      s1_sites_apart += same_site ? 0 : 1;
      if (second_cube) {
        ++cs1_rows;
        const auto sites_0 = AmbientSite(Chain(shared.code, colour_register, 0, false, row.shadow).code);
        cs1_apart += (sites_0 != shared_site) ? 1 : 0;
        cs1_no_site += (sites_0.second == 0) ? 1 : 0;
        // Info, no bar (bars_should1.md after data): what view_share's patch changes in the PA rows.
        std::printf("  %s %08X: SHOULD 1 view_share's patch: %u positions, %u projected reads, %u region reads, %u whole reads, "
                    "%u offsets\n",
                    game, row.hash, shared.ndc, shared.projected, shared.region, shared.whole, shared.offset);
      }
      const bool control = attila && CONTROLS.contains(row.hash);
      if (control) {
        const bool control_same = judged.without.code == judged.before.code && judged.now.ambient;
        failures += control_same ? 0 : 1;
        std::printf("  CONTROL C2 bytes %08X: this tree's chain%s %s -Base's: %s\n", row.hash, row.shadow.whole_light ? " without whole_light" : "",
                    (judged.without.code == judged.before.code) ? "==" : "!=", control_same ? "ok" : "FAIL");
      }
      if (second_cube || PA2.contains(row.hash) || control) {
        drawn.push_back({.game = game, .hash = row.hash, .sites = row.sites, .colour_register = colour_register, .path = path,
                         .multisampled = Disassembly(code).find("sampleIndex") != std::string::npos, .shadow = row.shadow});
      }
    }
    shared_rows += game_shared;
    std::printf("%s: %zu rows (%d in the dump, %d missing): %d the same bytes, %d PA, %d PA2 newly patched, %d other newly patched, %d "
                "G2 shadowless alone, %d other bytes; 'Its diffuse ambient patched' %d (-Base %d); SHOULD 1: view_share %s, %d rows "
                "its patch changes\n",
                game, rows.size(), counted, missing, kinds[SAME_BYTES], kinds[PA_SITE], kinds[PA2_NEWLY], kinds[OTHER_NEWLY],
                kinds[SHADOWLESS_ALONE], kinds[OTHER_BYTES], logged, base_logged, view_share.installed ? "installed" : "none",
                game_shared);
  }
  const bool should1_bytes_ok = shared_rows > 0 && cs1_rows == static_cast<int>(PA.size()) && cs1_apart == cs1_rows;
  failures += should1_bytes_ok ? 0 : 1;
  std::printf("SHOULD 1 (view_share first): %d rows its patch changes; S1-1 %d rows judged otherwise, S1-2 %d sites moved; CS1 "
              "the PA rows' sites-0 chain another site on %d of %d (%d of them no site): %s\n",
              shared_rows, s1_verdicts_apart, s1_sites_apart, cs1_apart, cs1_rows, cs1_no_site,
              should1_bytes_ok ? "ok (CS1 fails as it must)" : (shared_rows == 0 ? "SETUP FAIL (no row changed)" : "FAIL"));
  const bool lists_seen = pa_seen == PA && pa2_seen == PA2;
  failures += lists_seen ? 0 : 1;
  std::printf("PA rows seen %zu of %zu, PA2 rows seen %zu of %zu: %s\n", pa_seen.size(), PA.size(), pa2_seen.size(), PA2.size(),
              lists_seen ? "ok" : "FAIL");
  std::set<std::pair<std::string, uint32_t>> shadowless_listed;
  for (const auto& listed : SHADOWLESS_TWINS) shadowless_listed.insert({listed.game, listed.hash});
  // Judged by test/tw_warhammer3_shaders part 8 (SunDraw::shadowless_clouds, shadowless_reads: not in this test's Patch calls).
  for (const uint32_t hash : {0x76A707E5u, 0xF9F8CE80u}) shadowless_listed.insert({"twwarhammer3", hash});
  // Judged by test/tw_warhammer_shaders part 39 (Warhammer II's with their shadowless_reads).
  for (const uint32_t hash : {0x2B3F8DC8u, 0x9547FB5Eu, 0x1CE77E85u, 0xC65915B6u, 0xDA9B8767u, 0x0C2B2229u, 0x8647AA2Au}) shadowless_listed.insert({"twwarhammer", hash});
  for (const uint32_t hash : {0xE091B8C4u, 0xF2484739u, 0x1579598Fu, 0xB699C6F8u, 0xEDADD458u, 0x290BE032u, 0xDEEF87D5u}) shadowless_listed.insert({"twwarhammer2", hash});
  // Judged by test/tw_pharaoh part 15.
  for (const uint32_t hash : {0x40BE26E9u, 0x46B411BBu, 0x4CA2F7BAu, 0xA3EA9117u, 0x4F5B587Cu, 0x7B122E81u}) shadowless_listed.insert({"twpharaohdynasties", hash});
  for (const uint32_t hash : {0x0989C3CEu, 0x43A9A4D2u, 0x0EFE48EBu, 0x464036D6u, 0xB9910A51u, 0xD07380B1u}) shadowless_listed.insert({"twtroy", hash});
  const bool shadowless_ok = shadowless_seen == shadowless_listed;
  failures += shadowless_ok ? 0 : 1;
  std::printf("G2: %zu rows with shadowless whose Patch is now not empty (-Base's empty), of %zu listed: %s\n", shadowless_seen.size(),
              shadowless_listed.size(), shadowless_ok ? "ok" : "FAIL");
  if (const char* draws = std::getenv("AMBIENT_SITES_DRAWS"); draws != nullptr && std::string(draws) == "0") {
    std::printf(failures == 0 ? "AMBIENT SITES (BYTES) ALL PASSED\n" : "AMBIENT SITES (BYTES): %d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }

  // 2. Draws.
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) return 1;
  for (const DXGI_FORMAT format : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT}) {
    UINT levels = 0;
    device->CheckMultisampleQualityLevels(format, MS, &levels);
    if (levels == 0) {
      std::printf("no %u-sample targets of DXGI format %d: FAIL\n", MS, static_cast<int>(format));
      return 1;
    }
  }
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE,
                                                 .ScissorEnable = TRUE};
  device->CreateRasterizerState(&rasterizer_desc, &scissored);
  D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, &point_clamp);
  sampler_desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
  sampler_desc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
  device->CreateSamplerState(&sampler_desc, &comparison);
  const auto vs = Compile(VERTEX, "vs_5_0");
  const auto fill = Compile(FILL, "ps_5_0");
  const auto ao = Compile(AO, "ps_5_0");
  const auto copy = Compile(SAMPLES, "cs_5_0");
  if (!vs || !fill || !ao || !copy) return 1;
  device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertex_shader);
  device->CreatePixelShader(fill->GetBufferPointer(), fill->GetBufferSize(), nullptr, &fill_shader);
  device->CreatePixelShader(ao->GetBufferPointer(), ao->GetBufferSize(), nullptr, &ao_shader);
  device->CreateComputeShader(copy->GetBufferPointer(), copy->GetBufferSize(), nullptr, &samples_shader);
  const Surface ao_surface = MakeSurface(1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  ao_view = ao_surface.view;
  const std::array<ID3D11RenderTargetView*, 1> ao_output = {ao_surface.target.Get()};
  for (UINT first_row = 0; first_row < H; first_row += BAND) FillDraw(ao_shader.Get(), ao_output, false, first_row);
  share_one = Texel(1.f);
  share_half = Texel(0.5f);
  // The PC's RAM floor for these runs (7 GB free) before each row: polled every 30 s for at most 20 minutes.
  const auto ram_floor = [](uint32_t hash) {
    for (int polls = 0;; ++polls) {
      MEMORYSTATUSEX memory = {.dwLength = sizeof(memory)};
      GlobalMemoryStatusEx(&memory);
      if (memory.ullAvailPhys >= (7ull << 30)) return true;
      if (polls == 40) {
        std::printf("free RAM below 7 GB for 20 minutes: stopped before %08X (SETUP FAIL)\n", hash);
        return false;
      }
      std::printf("  free RAM %.1f GB, below 7: waiting\n", double(memory.ullAvailPhys) / double(1ull << 30));
      Sleep(30000);
    }
  };
  const char* part_name = std::getenv("AMBIENT_SITES_PART");
  const std::string part = (part_name != nullptr) ? part_name : "";
  if (part.empty() || part == "bounce") {
    const char* only = std::getenv("AMBIENT_SITES_HASH");
    const std::array<float, 2> kept_cube = {0.f, 1.f};
    const D3D11_TEXTURE2D_DESC kept_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32_FLOAT,
                                            .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA kept_data = {.pSysMem = kept_cube.data(), .SysMemPitch = 8};
    ComPtr<ID3D11Texture2D> kept_texture;
    ComPtr<ID3D11ShaderResourceView> kept_view;
    device->CreateTexture2D(&kept_desc, &kept_data, &kept_texture);
    device->CreateShaderResourceView(kept_texture.Get(), nullptr, &kept_view);
    const std::array<ComPtr<ID3D11ShaderResourceView>, 2> pictures = {Picture(W, H, 1, false, 77), Picture(W / 2, H / 2, 1, false, 78)};
    int bad_rows = 0, rows = 0, skin_rows = 0, same_rows = 0, changed_rows = 0, plain_rows = 0;
    std::vector<Drawn> bounces;
    {
      const std::string game = "twattila";
      const GameTable& table = tables[game];
      for (const Row& row : table.rows) {
        const auto path = Cso(table.cso, row.hash);
        if (path.empty()) continue;  // part 1 reports it
        const auto code = ReadBytes(path);
        const auto today = Chain(code, table.colour_register, row.sites, false, row.shadow);
        const auto now = BounceChain(code, table.colour_register, row.sites, row.shadow);
        const bool whole = row.shadow.whole_light, on_colour = whole || row.shadow.shadowless;
        const bool patch_same = ambient_patch::Patch(code, false, table.colour_register, false, whole, on_colour, row.shadow.lobe_reads)
                                == ambient_patch_traced_gi::Patch(code, false, table.colour_register, false, whole, on_colour, row.shadow.lobe_reads);
        const bool skin = std::ranges::find(SKIN_BOUNCES, row.hash) != SKIN_BOUNCES.end();
        const bool bounce = skin || std::ranges::find(BOUNCES, row.hash) != BOUNCES.end();
        const bool plain = !skin && std::ranges::find(PLAIN_AO, row.hash) != PLAIN_AO.end();
        const bool changed = now != today.code;
        ++(changed ? changed_rows : same_rows);
        if (bounce) {
          bounces.push_back({.game = game, .hash = row.hash, .sites = row.sites, .colour_register = table.colour_register, .path = path,
                             .multisampled = Disassembly(code).find("sampleIndex") != std::string::npos, .shadow = row.shadow});
        }
        plain_rows += (plain && !changed) ? 1 : 0;
        if (!patch_same || changed != bounce) {
          std::printf("%s %08X: B0 FAIL (Patch %s, PatchAmbient %s)\n", game.c_str(), row.hash, patch_same ? "the same" : "ANOTHER",
                      changed ? "another" : "the same");
          ++failures;
        }
      }
    }
    constexpr int CHANGED_ROWS = static_cast<int>(BOUNCES.size() + SKIN_BOUNCES.size());
    constexpr int PLAIN_ROWS = static_cast<int>(PLAIN_AO.size() - SKIN_BOUNCES.size());
    std::printf("B0: %d rows another with the macro (%d wanted), %d the same, of them %d of the %d with the plain AO\n", changed_rows, CHANGED_ROWS, same_rows,
                plain_rows, PLAIN_ROWS);
    failures += (changed_rows == CHANGED_ROWS && plain_rows == PLAIN_ROWS) ? 0 : 1;
    std::ranges::stable_partition(bounces, [](const Drawn& row) { return !row.multisampled; });
    Targets targets;
    for (const Drawn& row : bounces) {
      if (only != nullptr && std::string(only).find(std::format("{:08X}", row.hash)) == std::string::npos) continue;
      ++rows;
      const bool skin = std::ranges::find(SKIN_BOUNCES, row.hash) != SKIN_BOUNCES.end();
      skin_rows += skin ? 1 : 0;
      const auto code = ReadBytes(row.path);
      Frame frame;
      std::array<uint32_t, 4> ao_channels = {}, colour_channels = {};
      const auto today = Chain(code, row.colour_register, row.sites, false, row.shadow).code;
      const auto shared = Shared(code, row.hash, view_shares[row.game]).code;
      const auto today_shader = Shader(today);
      const auto shader = Shader(BounceChain(code, row.colour_register, row.sites, row.shadow));
      const auto shared_shader = Shader(BounceChain(shared, row.colour_register, row.sites, row.shadow));
      const auto shared_today_shader = Shader(Chain(shared, row.colour_register, row.sites, false, row.shadow).code);
      bool made = MakeFrame(code, &frame) && today_shader && shader && shared_shader && shared_today_shader;
      ComPtr<ID3D11PixelShader> ao_read, colour_read, shared_ao_read, shared_colour_read;
      if (made) {
        ao_read = Shader(CutAfterRead(code, frame.ao_slot, &ao_channels));
        colour_read = Shader(CutAfterRead(code, frame.gbuffer_slots[1], &colour_channels));
        shared_ao_read = Shader(CutAfterRead(shared, frame.ao_slot, &ao_channels));
        shared_colour_read = Shader(CutAfterRead(shared, frame.gbuffer_slots[1], &colour_channels));
        made = ao_read && colour_read && shared_ao_read && shared_colour_read && ao_channels[0] < 4
               && std::all_of(colour_channels.begin(), colour_channels.begin() + (skin ? 3 : 4), [](uint32_t component) { return component < 4; });
      }
      if (!made) {
        std::printf("%08X: no frame, or a shader not created: SETUP FAIL\n", row.hash);
        ++failures;
        continue;
      }
      if (targets.samples != frame.samples) {
        targets = {};
        targets = MakeTargets(frame.samples);
      }
      const auto light_shader = (skin ? today_shader : Shader(NoOverlay(today)));
      const auto shared_light_shader = (skin ? shared_today_shader : Shader(NoOverlay(Chain(shared, row.colour_register, row.sites, false, row.shadow).code)));
      if (!light_shader || !shared_light_shader) {
        std::printf("%08X: no overlay step found: SETUP FAIL\n", row.hash);
        ++failures;
        continue;
      }
      const bool clamped = std::regex_search(Disassembly(code), std::regex(R"(_sat o0\.)"));
      FillGBuffer(targets, skin, BOUNCE_ROW, false, 1);
      Frame specular = frame;
      for (auto& buffer : specular.buffers) buffer.SetInteger("g_apply_environment_specular", 1);
      const auto draw = [&](const Frame& inputs_frame, ID3D11PixelShader* pixel_shader, const Inputs& inputs) {
        auto values = Draw(inputs_frame, targets, pixel_shader, inputs, BOUNCE_ROW);
        if (const HRESULT removed = device->GetDeviceRemovedReason(); removed != S_OK) {
          std::printf("%08X: the device was removed (0x%08lX): SETUP FAIL\n", row.hash, static_cast<unsigned long>(removed));
          std::fflush(stdout);
          std::exit(2);
        }
        return values;
      };
      bool ok = true;
      std::string line;
      // The row's cases of the bar, and the null's: outside, their largest, the same by the first term alone.
      struct Sum {
        uint64_t cases = 0, outside = 0, outside_first = 0;
        double largest = 0.0, largest_first = 0.0;
        void Add(const BounceCount& count) {
          ++cases;
          outside += count.outside;
          outside_first += count.outside_first;
          largest = std::max(largest, count.largest);
          largest_first = std::max(largest_first, count.largest_first);
        }
        std::string Text() const {
          return std::format("{} cases, outside {} (largest {:.2f} tol), by the first term alone {} ({:.2f})", cases, outside, largest, outside_first, largest_first);
        }
      };
      Sum bar, nulls;
      uint64_t c1_values = 0, c1_passed = 0;
      uint64_t c2_outside = 0, c4_outside = 0, c4_judged = 0;
      uint64_t b8_judged = 0, b8_outside = 0, c5_outside = 0;
      double b8_largest = 0.0;
      for (const bool hdr : {true, false}) {
        for (const float level : BOUNCE_AO) {
          const auto ao = Texel(level);
          const auto g = draw(frame, today_shader.Get(), {.hdr = hdr, .ao = ao.Get()});
          const auto gc = draw(frame, today_shader.Get(), {.hdr = hdr, .zero_cubes = true, .ao = ao.Get()});
          const auto p = draw(frame, shader.Get(), {.hdr = hdr, .ambient = kept_view.Get(), .ao = ao.Get()});
          const auto traced = draw(frame, shader.Get(), {.hdr = hdr, .ambient = share_one.Get(), .ao = ao.Get()});
          const auto unbound = draw(frame, shader.Get(), {.hdr = hdr, .ao = ao.Get()});
          const auto half = draw(frame, shader.Get(), {.hdr = hdr, .share = 0.5f, .ao = ao.Get()});
          const auto half_today = draw(frame, today_shader.Get(), {.hdr = hdr, .share = 0.5f, .ao = ao.Get()});
          const auto ao_values = draw(frame, ao_read.Get(), {.hdr = hdr, .ao = ao.Get()});
          const auto colour_values = draw(frame, colour_read.Get(), {.hdr = hdr, .ao = ao.Get()});
          const auto lit = draw(frame, light_shader.Get(), {.hdr = hdr, .ao = ao.Get()});
          const auto lit_none = draw(frame, light_shader.Get(), {.hdr = hdr, .zero_cubes = true, .ao = ao.Get()});
          const auto count = JudgeBounce(p, g, gc, lit, lit_none, ao_values, ao_channels, colour_values, colour_channels, clamped, skin, frame.samples);
          const auto plain = JudgeBounce(g, g, gc, lit, lit_none, ao_values, ao_channels, colour_values, colour_channels, clamped, skin, frame.samples);
          bar.Add(count);
          if (level != 1.f && level > 1e-3f) {
            c1_values += plain.must_fail;
            c1_passed += plain.passed;
          }
          const uint64_t b2 = (level == 1.f) ? BitsApart(p, g) : 0;
          const uint64_t b3 = BitsApart(traced, gc);
          const uint64_t c3 = BitsApart(unbound, gc);
          const uint64_t b4 = BitsApart(unbound, g) + BitsApart(half, half_today);
          const bool c1 = level == 1.f || level < 1e-3f || (plain.must_fail > 0 && plain.passed == 0);
          const bool setup = NotFinite(g) + NotFinite(gc) == 0 && 4 * count.judged >= count.values;
          const bool case_ok = setup && count.outside == 0 && count.alpha == 0 && b2 == 0 && b3 == 0 && b4 == 0 && c1 && c3 > 0;
          if (!case_ok) {
            line += std::format("\n  hdr {} ao {}: setup {}, B1 outside {} of {} (alpha {}, largest {:.2f} tol), B2 {}, B3 {}, B4 {}, C1 {} of {} passed, C3 {}",
                                hdr, level, setup, count.outside, count.judged, count.alpha, count.largest, b2, b3, b4, plain.passed, plain.must_fail, c3);
          }
          ok = ok && case_ok;
          if (count.outside != 0) {
            line += std::format("\n    its worst: G {:.6f} Gc {:.6f} F {:.4f}, {:.1f} x 2^-24 off; {} more than 2^-23 off", count.worst[0], count.worst[1],
                                count.worst[2], count.worst[3], count.beyond);
          }
          if (skin && level != 1.f && level > 1e-3f) {
            // B8, C5.
            FillGBuffer(targets, false, BOUNCE_ROW, false, 1);
            const auto sheen_g = draw(frame, today_shader.Get(), {.hdr = hdr, .ao = ao.Get()});
            const auto sheen_gc = draw(frame, today_shader.Get(), {.hdr = hdr, .zero_cubes = true, .ao = ao.Get()});
            const auto sheen_p = draw(frame, shader.Get(), {.hdr = hdr, .ambient = kept_view.Get(), .ao = ao.Get()});
            FillGBuffer(targets, true, BOUNCE_ROW, false, 1);
            const auto inside = [](double value) { return value >= 0.0 && value <= 0.999; };
            uint64_t judged = 0, outside = 0, control = 0, alpha = 0, values = 0;
            double largest = 0.0;
            for (size_t pixel = 0; pixel < sheen_p.size(); pixel += 4) {
              const double occlusion = ao_values[pixel + ao_channels[0]];
              alpha += (std::bit_cast<uint32_t>(sheen_p[pixel + 3]) != std::bit_cast<uint32_t>(sheen_g[pixel + 3])) ? 1 : 0;
              for (size_t at = pixel; at < pixel + 3; ++at) {
                const double factor = 1.0 / (1.0 - colour_values[pixel + colour_channels[at - pixel]] * (1.0 - occlusion));
                const double expected = static_cast<double>(sheen_g[at]) + (static_cast<double>(p[at]) - g[at]);
                ++values;
                if (clamped && !(inside(g[at]) && inside(p[at]) && inside(sheen_g[at]) && inside(expected))) continue;
                ++judged;
                const double tolerance = 4.0 * std::ldexp(1.0, -23) * factor
                                         * (std::fabs(sheen_g[at]) + std::fabs(sheen_gc[at]) + std::fabs(g[at]) + std::fabs(gc[at]));
                const double sheen = (static_cast<double>(sheen_g[at]) - sheen_gc[at]) - (static_cast<double>(g[at]) - gc[at]);
                const double difference = std::fabs(sheen_p[at] - expected);
                outside += !(difference <= tolerance) ? 1 : 0;
                control += !(std::fabs(sheen_p[at] + sheen * (factor - 1.0) - expected) <= tolerance) ? 1 : 0;
                if (tolerance > 0.0) largest = std::max(largest, difference / tolerance);
              }
            }
            b8_judged += judged;
            b8_outside += outside;
            c5_outside += control;
            b8_largest = std::max(b8_largest, largest);
            const bool sheen_setup = !sheen_p.empty() && NotFinite(sheen_g) + NotFinite(sheen_gc) == 0 && 4 * judged >= values;
            if (!sheen_setup || outside != 0 || alpha != 0 || control == 0) {
              ok = false;
              line += std::format("\n  hdr {} ao {}: setup {}, B8 outside {} of {} (alpha {}, largest {:.2f} tol), C5 outside {}", hdr, level, sheen_setup, outside,
                                  judged, alpha, largest, control);
            }
          }
          if (level != 0.25f) continue;
          // The null (no bar): the shipped scale (1 - t51's texel, today's bytes) by plain factors, judged as B1.
          for (const float texel : {-1.f / 3.f, -2.f}) {
            const auto scaled_view = Texel(texel);
            const auto scaled = draw(frame, today_shader.Get(), {.hdr = hdr, .ambient = scaled_view.Get(), .ao = ao.Get()});
            nulls.Add(JudgeBounce(scaled, g, gc, lit, lit_none, ao_values, ao_channels, colour_values, colour_channels, clamped, skin, frame.samples, 0,
                                  1.0 - static_cast<double>(texel)));
          }
          if (skin) continue;
          // B6, C2.
          const auto sg = draw(specular, today_shader.Get(), {.hdr = hdr, .ao = ao.Get()});
          const auto sgc = draw(specular, today_shader.Get(), {.hdr = hdr, .zero_cubes = true, .ao = ao.Get()});
          const auto sp = draw(specular, shader.Get(), {.hdr = hdr, .ambient = kept_view.Get(), .ao = ao.Get()});
          const auto specular_lit = draw(specular, light_shader.Get(), {.hdr = hdr, .ao = ao.Get()});
          const auto specular_lit_none = draw(specular, light_shader.Get(), {.hdr = hdr, .zero_cubes = true, .ao = ao.Get()});
          const auto b6 = JudgeBounce(sp, sg, sgc, specular_lit, specular_lit_none, ao_values, ao_channels, colour_values, colour_channels, clamped,
                                      skin, frame.samples);
          bar.Add(b6);
          for (const float texel : {-1.f / 3.f, -2.f}) {
            const auto scaled_view = Texel(texel);
            nulls.Add(JudgeBounce(draw(specular, today_shader.Get(), {.hdr = hdr, .ambient = scaled_view.Get(), .ao = ao.Get()}), sg, sgc, specular_lit,
                                  specular_lit_none, ao_values, ao_channels, colour_values, colour_channels, clamped, skin, frame.samples, 0,
                                  1.0 - static_cast<double>(texel)));
          }
          auto both = sp;
          for (size_t pixel = 0; pixel < both.size(); pixel += 4) {
            for (size_t channel = 0; channel < 3; ++channel) {
              const float raw = colour_values[pixel + colour_channels[channel]];
              const float albedo = raw * raw * (1.f - colour_values[pixel + colour_channels[3]]);
              both[pixel + channel] += (sgc[pixel + channel] - gc[pixel + channel]) * (1.f / (1.f - albedo * 0.75f) - 1.f);
            }
          }
          const auto c2 = JudgeBounce(both, sg, sgc, specular_lit, specular_lit_none, ao_values, ao_channels, colour_values, colour_channels, clamped, skin, frame.samples);
          c2_outside += c2.outside;
          if (b6.outside != 0 || b6.alpha != 0 || c2.outside == 0) {
            ok = false;
            line += std::format("\n  hdr {}: B6 outside {} of {} (alpha {}, largest {:.2f} tol), C2 outside {}", hdr, b6.outside, b6.judged, b6.alpha, b6.largest,
                                c2.outside);
          }
          // B7, its C1: no overlay anywhere.
          FillGBuffer(targets, false, BOUNCE_ROW, false, 2);
          {
            const auto bare = draw(frame, today_shader.Get(), {.hdr = hdr, .ao = ao.Get()});
            const auto bare_none = draw(frame, today_shader.Get(), {.hdr = hdr, .zero_cubes = true, .ao = ao.Get()});
            const auto bare_lit = draw(frame, light_shader.Get(), {.hdr = hdr, .ao = ao.Get()});
            const auto bare_lit_none = draw(frame, light_shader.Get(), {.hdr = hdr, .zero_cubes = true, .ao = ao.Get()});
            const auto b7 = JudgeBounce(draw(frame, shader.Get(), {.hdr = hdr, .ambient = kept_view.Get(), .ao = ao.Get()}), bare, bare_none, bare_lit,
                                        bare_lit_none, ao_values, ao_channels, colour_values, colour_channels, clamped, skin, frame.samples);
            const auto bare_plain = JudgeBounce(bare, bare, bare_none, bare_lit, bare_lit_none, ao_values, ao_channels, colour_values, colour_channels,
                                                clamped, skin, frame.samples);
            bar.Add(b7);
            c1_values += bare_plain.must_fail;
            c1_passed += bare_plain.passed;
            // The bit is off: the light before the overlay step is what a shader without the saturation puts out.
            const uint64_t overlaid = clamped ? 0 : BitsApart(bare, bare_lit);
            if (b7.outside != 0 || b7.alpha != 0 || 4 * b7.judged < b7.values || overlaid != 0 || bare_plain.must_fail == 0 || bare_plain.passed != 0) {
              ok = false;
              line += std::format("\n  hdr {}: B7 outside {} of {} (alpha {}, largest {:.2f} tol), {} still with an overlay, C1 {} of {} passed", hdr, b7.outside,
                                  b7.judged, b7.alpha, b7.largest, overlaid, bare_plain.passed, bare_plain.must_fail);
            }
          }
          FillGBuffer(targets, false, BOUNCE_ROW, false, 1);
        }
        for (size_t picture = 0; picture < pictures.size(); ++picture) {
          for (const float share : {1.f, 0.67f, 0.5f}) {
            const Inputs base{.hdr = hdr, .render_share = share, .ao = pictures[picture].Get()};
            Inputs none = base, bound = base;
            none.zero_cubes = true;
            bound.ambient = kept_view.Get();
            const auto g = draw(frame, shared_shader.Get(), base);
            const auto gc = draw(frame, shared_shader.Get(), none);
            const auto p = draw(frame, shared_shader.Get(), bound);
            const auto ao_values = draw(frame, shared_ao_read.Get(), base);
            const auto colour_values = draw(frame, shared_colour_read.Get(), base);
            const auto lit = draw(frame, shared_light_shader.Get(), base);
            const auto lit_none = draw(frame, shared_light_shader.Get(), none);
            const auto count = JudgeBounce(p, g, gc, lit, lit_none, ao_values, ao_channels, colour_values, colour_channels, clamped, skin, frame.samples);
            const UINT texel = static_cast<UINT>(std::ceil((picture == 0 ? 1.f : 2.f) / share));
            const auto shifted = JudgeBounce(p, g, gc, lit, lit_none, ao_values, ao_channels, colour_values, colour_channels, clamped, skin, frame.samples, texel);
            bar.Add(count);
            c4_outside += shifted.outside;
            c4_judged += shifted.judged;
            const bool setup = NotFinite(g) + NotFinite(gc) == 0 && 4 * count.judged >= count.values;
            if (!setup || count.outside != 0 || count.alpha != 0 || shifted.outside * 4 < shifted.judged) {
              ok = false;
              line += std::format("\n  hdr {} AO picture {} share {}: setup {}, B5 outside {} of {} (alpha {}, largest {:.2f} tol), C4 outside {}", hdr, picture,
                                  share, setup, count.outside, count.judged, count.alpha, count.largest, shifted.outside);
            }
            Inputs scaled = base;
            const auto scaled_view = Texel(-1.f / 3.f);
            scaled.ambient = scaled_view.Get();
            nulls.Add(JudgeBounce(draw(frame, shared_today_shader.Get(), scaled), g, gc, lit, lit_none, ao_values, ao_channels, colour_values, colour_channels,
                                  clamped, skin, frame.samples, 0, 1.0 + static_cast<double>(1.f / 3.f)));
          }
        }
      }
      std::printf("%08X: %u sample(s), o0 %s, C1 %llu of %llu passed, C2 outside %llu, C4 outside %.3f: %s%s\n  W6: %s\n  the null: %s\n", row.hash, frame.samples,
                  clamped ? "saturated" : "not saturated", static_cast<unsigned long long>(c1_passed), static_cast<unsigned long long>(c1_values),
                  static_cast<unsigned long long>(c2_outside), double(c4_outside) / double(std::max<uint64_t>(c4_judged, 1)), ok ? "ok" : "FAIL", line.c_str(),
                  bar.Text().c_str(), nulls.Text().c_str());
      if (skin) {
        std::printf("  a skin: B8 outside %llu of %llu (largest %.2f tol), C5 outside %llu; B6, C2 and B7 left out\n", static_cast<unsigned long long>(b8_outside),
                    static_cast<unsigned long long>(b8_judged), b8_largest, static_cast<unsigned long long>(c5_outside));
      }
      bad_rows += ok ? 0 : 1;
    }
    failures += bad_rows + ((rows == 0) ? 1 : 0);
    std::printf("part 4: %d rows drawn, %d FAIL (%d of them skins, without B6, C2 and B7)\n", rows, bad_rows, skin_rows);
    if (part == "bounce") {
      std::printf(failures == 0 ? "AMBIENT SITES (BYTES, BOUNCE) ALL PASSED\n" : "AMBIENT SITES (BYTES, BOUNCE): %d FAILED\n", failures);
      return failures == 0 ? 0 : 1;
    }
  }

  // 3. G2's draws (before 2's, the shorter): r2042_shadow\bars_g2_fix.md (12-18 10:52).
  if (part != "pa" && part != "skins") {
    // t49 full size (the patch loads it at the pixel): 1, 0 and 0.5 everywhere, M per pixel in [0, 1].
    const auto occlusion = [](const std::vector<float>& texels) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                         .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA init = {.pSysMem = texels.data(), .SysMemPitch = W * 4};
      ComPtr<ID3D11Texture2D> texture;
      device->CreateTexture2D(&desc, &init, &texture);
      ComPtr<ID3D11ShaderResourceView> view;
      device->CreateShaderResourceView(texture.Get(), nullptr, &view);
      return view;
    };
    std::vector<float> texels(size_t{W} * H, 1.f);
    const auto occlusion_one = occlusion(texels);
    std::ranges::fill(texels, 0.f);
    const auto occlusion_zero = occlusion(texels);
    std::ranges::fill(texels, 0.5f);
    const auto occlusion_half = occlusion(texels);
    std::mt19937 rng(2042);
    for (float& value : texels) value = std::uniform_real_distribution<float>(0.f, 1.f)(rng);
    const auto occlusion_m = occlusion(texels);
    texels = {};
    // The largest |a - b| (INFINITY at a NaN or a band not read back); `pair`: the (a, b) values where it is.
    const auto largest_apart = [](const std::vector<float>& a, const std::vector<float>& b, double* largest,
                                  std::array<float, 2>* pair = nullptr) {
      if (a.empty() || a.size() != b.size()) {
        *largest = INFINITY;
        return;
      }
      for (size_t at = 0; at < a.size(); ++at) {
        const double apart = std::fabs(static_cast<double>(a[at]) - b[at]);
        if (std::isnan(apart)) {
          *largest = INFINITY;
        } else if (apart > *largest) {
          *largest = apart;
          if (pair != nullptr) *pair = {a[at], b[at]};
        }
      }
    };
    // B3''s per-value form: the largest |a - b| - ulp32(max(|a|, |b|)) (ulp32 the float32 step above; INFINITY at a NaN
    // or a band not read back). Every value meets |a - b| <= bound + 1 ULP exactly when this is <= bound.
    const auto largest_excess = [](const std::vector<float>& a, const std::vector<float>& b, double* excess) {
      if (a.empty() || a.size() != b.size()) {
        *excess = INFINITY;
        return;
      }
      for (size_t at = 0; at < a.size(); ++at) {
        const float size = std::max(std::fabs(a[at]), std::fabs(b[at]));
        const double over = std::fabs(static_cast<double>(a[at]) - b[at]) - (static_cast<double>(std::nextafter(size, INFINITY)) - size);
        *excess = std::isnan(over) ? INFINITY : std::max(*excess, over);
      }
    };
    // The float32 steps between two finite values (the bits ordered as integers, the negatives below zero).
    const auto float_steps = [](const std::array<float, 2>& pair) {
      const auto ordered = [](float value) {
        const int64_t bits = std::bit_cast<uint32_t>(value);
        return ((bits & 0x80000000) != 0) ? -(bits & 0x7FFFFFFF) : bits;
      };
      return std::llabs(ordered(pair[0]) - ordered(pair[1]));
    };
    const auto sum_apart = [](const std::vector<float>& a, const std::vector<float>& b) {
      double sum = 0.0;
      for (size_t at = 0; at < std::min(a.size(), b.size()); ++at) sum += std::fabs(static_cast<double>(a[at]) - b[at]);
      return sum;
    };
    Targets targets;
    // Cases failing B1, B2, the control, B3, B3', C-B3, C-B3', the lobe share (frame (b), skins).
    std::array<int, 8> g2_failing = {};
    int g2_cases = 0, g2_setup = 0;
    // The single-sampled rows first (the targets are made again when the sample count changes).
    for (const UINT samples : {1u, MS}) {
      for (const auto& [game, hash, twin_hash] : SHADOWLESS_TWINS) {
        const GameTable& table = tables[game];
        const auto row = std::ranges::find(table.rows, hash, &Row::hash);
        // The twin as the runtime patches it where it is a row (else Patch alone: its ambient site matters not with t51
        // unbound).
        const auto twin_row = std::ranges::find(table.rows, twin_hash, &Row::hash);
        const bool twin_listed = twin_row != table.rows.end();
        const auto code = ReadBytes(Cso(table.cso, hash));
        const auto twin_code = ReadBytes(Cso(table.cso, twin_hash));
        Frame frame, twin_frame;
        const bool framed = row != table.rows.end() && MakeFrame(code, &frame, true) && MakeFrame(twin_code, &twin_frame, true)
                            && frame.samples == twin_frame.samples;
        if (!framed) {
          if (samples == 1) {
            std::printf("G2 %s %08X / twin %08X: not in the table and the dump with a frame: SETUP FAIL\n", game.c_str(), hash, twin_hash);
            ++g2_setup;
            ++failures;
          }
          continue;
        }
        if (frame.samples != samples) continue;
        if (!ram_floor(hash)) return 1;
        const auto started = std::chrono::steady_clock::now();
        if (targets.samples != samples) {
          targets = {};
          targets = MakeTargets(samples);
        }
        const bool skin = row->sites == twattila::light_bounce::AMBIENT_SECOND_CUBE;
        const auto fix = Chain(code, table.colour_register, row->sites, false, {.shadowless = true, .lobe_reads = row->shadow.lobe_reads});
        // The other form: the lobe shadowed once where the row has it twice, twice where it has it once.
        const auto single = Chain(code, table.colour_register, row->sites, false, {.shadowless = true, .lobe_reads = (row->shadow.lobe_reads != 0) ? 0u : 2u});
        const auto mutant = Chain(code, table.colour_register, row->sites, false);  // nothing on the colour
        const SunShadow twin_sun = twin_listed ? twin_row->shadow : SunShadow{};
        const auto twin = Chain(twin_code, table.colour_register, twin_listed ? twin_row->sites : 0, false, twin_sun);
        const auto twin_shadow = ambient_patch::Patch(twin_code, false, table.colour_register, false, twin_sun.whole_light, twin_sun.whole_light);
        const auto game_shader = Shader(code);
        const auto fix_shader = Shader(fix.code);
        const auto single_shader = Shader(single.code);
        const auto mutant_shader = Shader(mutant.code);
        const auto twin_shader = Shader(twin.code);
        if (!game_shader || !fix_shader || !single_shader || !mutant_shader || !twin_shader || fix.code == mutant.code || twin_shadow.empty()
            || (skin && fix.code == single.code)) {
          std::printf("G2 %s %08X: a shader not created, nothing on its sun colour (or its lobe) or its twin's shadow not patched: FAIL\n",
                      game.c_str(), hash);
          ++g2_setup;
          ++failures;
          continue;
        }
        std::printf("G2 %s %08X (twin %08X%s%s): %u sample(s), sites %s, lobe reads %u\n", game.c_str(), hash, twin_hash,
                    twin_listed ? "" : ", not a row", twin_sun.whole_light ? ", on the whole light" : "", samples,
                    (row->sites == 0) ? "0" : "AMBIENT_SECOND_CUBE", row->shadow.lobe_reads);
        // Frames (a) the sun as part 2's, (b) AGAINST_VIEW, (c) (b) with back-lit normals.
        for (const char frame_name : {'a', 'b', 'c'}) {
          const bool against = frame_name != 'a';
          for (const bool hdr : {true, false}) {
            ++g2_cases;
            uint64_t b1 = 0, b2 = 0, control = 0, values = 0;
            double b3_largest = 0.0, control_b3_largest = 0.0, single_largest = 0.0, range = 0.0, lobe_sum = 0.0, sun_sum = 0.0;
            double b3_excess = -INFINITY, single_excess = -INFINITY;  // B3' / C-B3': the largest gap over one ULP
            std::array<float, 2> b3_pair = {}, single_pair = {};  // (fix or single factor, twin) at the largest gap
            for (UINT first_row = 0; first_row < H; first_row += BAND) {
              FillGBuffer(targets, false, first_row, frame_name == 'c');
              const Inputs lit = {.hdr = hdr, .against_view = against};
              Inputs sun_off = lit, one = lit, zero = lit, half = lit, m = lit;
              sun_off.sun_off = true;
              one.occlusion = occlusion_one.Get();
              zero.occlusion = occlusion_zero.Get();
              half.occlusion = occlusion_half.Get();
              m.occlusion = occlusion_m.Get();
              const auto g = Draw(frame, targets, game_shader.Get(), lit, first_row);
              const auto g0 = Draw(frame, targets, game_shader.Get(), sun_off, first_row);
              Add(&b1, BitsApart(Draw(frame, targets, fix_shader.Get(), lit, first_row), g));
              Add(&b2, BitsApart(Draw(frame, targets, fix_shader.Get(), one, first_row), g0));
              Add(&control, BitsApart(Draw(frame, targets, mutant_shader.Get(), one, first_row), g0));
              const auto twin_m = Draw(twin_frame, targets, twin_shader.Get(), m, first_row);
              const auto fix_m = Draw(frame, targets, fix_shader.Get(), m, first_row);
              largest_apart(fix_m, twin_m, &b3_largest, &b3_pair);
              largest_excess(fix_m, twin_m, &b3_excess);
              largest_apart(Draw(frame, targets, mutant_shader.Get(), m, first_row), twin_m, &control_b3_largest);
              largest_apart(Draw(twin_frame, targets, twin_shader.Get(), zero, first_row), Draw(twin_frame, targets, twin_shader.Get(), one, first_row),
                            &range);
              if (skin) {
                const auto single_m = Draw(frame, targets, single_shader.Get(), m, first_row);
                largest_apart(single_m, twin_m, &single_largest, &single_pair);
                largest_excess(single_m, twin_m, &single_excess);
                lobe_sum += 4.0 * sum_apart(Draw(frame, targets, single_shader.Get(), half, first_row), Draw(frame, targets, fix_shader.Get(), half, first_row));
                sun_sum += sum_apart(g, g0);
              }
              values += twin_m.size();
            }
            const double share = (sun_sum > 0.0) ? lobe_sum / sun_sum : 0.0;
            const bool b3_ok = b3_largest <= 1e-4;
            // B3' / C-B3' per value (bars_g2_fix.md 12:01): |d| <= 1e-5 R + 1 ULP of the value's size.
            const bool b3_relative_ok = std::isfinite(range) && range > 0.0 && b3_excess <= 1e-5 * range;
            const bool control_b3_ok = control_b3_largest > 1e-4;
            // C-B3': frames (b) and (c), the share: (c), on the skins (the slm builds have no lobe: their single factor is the
            // fix; bars_g2_fix.md's 11:07 addition moved the share from (b) to (c)).
            const bool judged_lobe = against && skin;
            const bool judged_share = frame_name == 'c' && skin;
            const bool single_ok = !judged_lobe || single_excess > 1e-5 * range;
            const bool share_ok = !judged_share || share >= 0.10;
            const bool ok = b1 == 0 && b2 == 0 && control > 0 && b3_ok && b3_relative_ok && control_b3_ok && single_ok && share_ok;
            const std::array<bool, 8> passed = {b1 == 0, b2 == 0, control > 0, b3_ok, b3_relative_ok, control_b3_ok, single_ok, share_ok};
            for (size_t bar = 0; bar < passed.size(); ++bar) g2_failing[bar] += passed[bar] ? 0 : 1;
            failures += ok ? 0 : 1;
            std::printf("  frame (%s) %s: B1 %llu apart; B2 %llu apart from sun_colour 0; control (nothing on the colour) %llu apart from it: %s; "
                        "range R %.4g; B3 largest %.3g (%.3g R; fix %.9g, twin %.9g, %lld float steps) over %llu values, over 1 ULP "
                        "%.3g (%.3g R): B3 %s, B3' %s; C-B3 (nothing on the colour) %.3g: %s",
                        std::string(1, frame_name).c_str(), hdr ? "HDR" : "SDR", static_cast<unsigned long long>(b1),
                        static_cast<unsigned long long>(b2), static_cast<unsigned long long>(control),
                        (control > 0) ? "fails as predicted" : "FAIL (does not fail)", range, b3_largest, b3_largest / range, b3_pair[0],
                        b3_pair[1], float_steps(b3_pair), static_cast<unsigned long long>(values), b3_excess, b3_excess / range,
                        b3_ok ? "ok" : "FAIL", b3_relative_ok ? "ok" : "FAIL", control_b3_largest,
                        control_b3_ok ? "fails as predicted" : "FAIL (does not fail)");
            if (skin) {
              std::printf("; lobe share %.3f%s; other form %.3g (%.3g R; it %.9g, twin %.9g, %lld float steps), over 1 ULP %.3g (%.3g R)%s",
                          share, judged_share ? (share_ok ? " ok" : " SETUP FAIL (below 10%)") : "", single_largest,
                          single_largest / range, single_pair[0], single_pair[1], float_steps(single_pair), single_excess,
                          single_excess / range, judged_lobe ? (single_ok ? ": C-B3' fails as predicted" : ": C-B3' FAIL (does not fail)") : "");
            }
            std::printf("; %s\n", ok ? "ok" : "FAIL");
          }
        }
        std::printf("  (%.1f s, %.2f GB private, peak %.2f)\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(),
                    tw_test::PrivateGb(false), tw_test::PrivateGb(true));
      }
    }
    std::printf("G2 draws: %d cases; failing cases B1 %d, B2 %d, control %d, B3 %d, B3' %d, C-B3 %d, C-B3' %d, lobe share %d; setup failures %d\n",
                g2_cases, g2_failing[0], g2_failing[1], g2_failing[2], g2_failing[3], g2_failing[4], g2_failing[5], g2_failing[6], g2_failing[7],
                g2_setup);
  }
  // 5. The skins' shadow once on the whole of the sun's light (R-2591).
  if (part.empty() || part == "skins") {
    const std::set<uint32_t> skins(PLAIN_AO.begin(), PLAIN_AO.end());
    enum Bar { LINE, ENDS, OWN_SHADOW, OLD_BYTES, TINT, CONTROLS, SETUP, BARS };
    std::array<int, BARS> failing = {};
    int moved = 0, held = 0;
    for (const auto& [game, table] : tables) {
      const auto before_rows = Rows(ReadText(before_folder / (game + "_addon.cpp")));
      for (const Row& row : table.rows) {
        const auto path = Cso(table.cso, row.hash);
        if (path.empty()) continue;  // part 1 reports it
        const auto code = ReadBytes(path);
        const auto before_row = std::ranges::find(before_rows, row.hash, &Row::hash);
        bool changed = before_row == before_rows.end();
        if (!changed) {
          const SunShadow& sun = before_row->shadow;
          const auto shadow = ambient_patch_before::Patch(code, false, table.colour_register, false, sun.whole_light, sun.shadowless || sun.whole_light, sun.lobe_reads);
          bool foliage = false;
          const auto ambient = ambient_patch_before::PatchAmbient(shadow.empty() ? code : shadow, &foliage, before_row->sites);
          const std::vector<uint8_t>& before = (ambient.empty() ? (shadow.empty() ? code : shadow) : ambient);
          changed = Chain(code, table.colour_register, row.sites, false, row.shadow).code != before;
        }
        ++(changed ? moved : held);
        if (changed != (game == "twattila" && skins.contains(row.hash))) {
          std::printf("B4 %s %08X: %s: FAIL\n", game.c_str(), row.hash, changed ? "other bytes than the commit before" : "the bytes of the commit before");
          ++failing[OLD_BYTES];
        }
      }
    }
    if (moved != static_cast<int>(skins.size())) {
      ++failing[OLD_BYTES];
    }
    std::printf("B4: %d rows moved (24 wanted), %d as the commit before: %s\n", moved, held, (failing[OLD_BYTES] == 0) ? "ok" : "FAIL");

    // One value a channel at every pixel (the patch loads t49 and t50 at the pixel).
    const auto everywhere = [](DXGI_FORMAT format, std::span<const float> value) {
      std::vector<float> texels(size_t{W} * H * value.size());
      for (size_t at = 0; at < texels.size(); ++at) texels[at] = value[at % value.size()];
      const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                         .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA init = {.pSysMem = texels.data(), .SysMemPitch = static_cast<UINT>(W * value.size() * 4)};
      ComPtr<ID3D11Texture2D> texture;
      ComPtr<ID3D11ShaderResourceView> view;
      if (SUCCEEDED(device->CreateTexture2D(&desc, &init, &texture))) device->CreateShaderResourceView(texture.Get(), nullptr, &view);
      return view;
    };
    constexpr std::array<float, 5> SHADOWS = {0.f, 1.f, 0.25f, 0.5f, 0.75f};
    constexpr std::array<float, 4> FILTER = {0.25f, 0.5f, 0.75f, 0.f};  // t50: what the light loses
    std::array<ComPtr<ID3D11ShaderResourceView>, SHADOWS.size()> shadow_views;
    for (size_t index = 0; index < SHADOWS.size(); ++index) shadow_views[index] = everywhere(DXGI_FORMAT_R32_FLOAT, std::span(&SHADOWS[index], 1));
    const auto filter_view = everywhere(DXGI_FORMAT_R32G32B32A32_FLOAT, FILTER);
    struct OnLine {
      uint64_t off = 0, judged = 0, values = 0;
      uint64_t flushed = 0;  // 0 where the line is below 2 x 2^-126
      double largest = 0.0;  // in |lit|
    };
    // `p` against lit + share (dark - lit), by `bar` x |lit|.
    const auto line = [](const std::vector<float>& p, const std::vector<float>& lit, const std::vector<float>& dark, double share, double bar,
                         bool clamped, OnLine* sum) {
      if (p.empty() || p.size() != lit.size() || p.size() != dark.size()) {
        sum->off = UINT64_MAX / 2;
        return;
      }
      const auto inside = [](float value) { return value >= 0.f && value <= 0.999f; };
      for (size_t at = 0; at < p.size(); ++at) {
        ++sum->values;
        if (clamped && !(inside(lit[at]) && inside(dark[at]))) continue;
        ++sum->judged;
        const double from = lit[at], wanted = from + (share * (dark[at] - from)), apart = std::fabs(p[at] - wanted);
        if (p[at] == 0.f && wanted != 0.0 && std::fabs(wanted) < 2.0 * FLT_MIN) {
          ++sum->flushed;
          continue;
        }
        if (!(apart <= bar * std::fabs(from))) ++sum->off;
        if (from != 0.0) {
          sum->largest = std::max(sum->largest, apart / std::fabs(from));
        }
      }
    };
    const char* only = std::getenv("AMBIENT_SITES_HASH");
    const GameTable& table = tables["twattila"];
    Targets targets;
    int rows = 0, shadowed_rows = 0, fog_rows = 0;
    for (const UINT samples : {1u, MS}) {
      for (const Row& row : table.rows) {
        if (!skins.contains(row.hash) || (only != nullptr && std::string(only).find(std::format("{:08X}", row.hash)) == std::string::npos)) continue;
        const auto code = ReadBytes(Cso(table.cso, row.hash));
        Frame frame, half_frame;
        const bool framed = MakeFrame(code, &frame, true) && MakeFrame(code, &half_frame, true, true);
        if (framed ? (frame.samples != samples) : (samples != 1)) continue;
        ++rows;
        const std::string text = Disassembly(code);
        const bool clamped = std::regex_search(text, std::regex(R"(_sat o0\.)"));
        fog_rows += (text.find("fog_VS_PS") != std::string::npos) ? 1 : 0;
        const bool own_shadow = std::ranges::any_of(frame.other_textures, [](const std::string& name) { return name.find("ShadowBuffer") != std::string::npos; });
        shadowed_rows += own_shadow ? 1 : 0;
        const auto now_shader = Shader(Chain(code, table.colour_register, row.sites, false, row.shadow).code);
        const auto old_shader = Shader(Chain(code, table.colour_register, row.sites, false,
                                             own_shadow ? SunShadow{} : SunShadow{.shadowless = true, .lobe_reads = 2}).code);
        const auto game_shader = Shader(code);
        if (!framed || !now_shader || !old_shader || !game_shader || !filter_view || std::ranges::any_of(shadow_views, [](const auto& view) { return !view; })) {
          std::printf("part 5 %08X: no frame, a shader or a picture not created: SETUP FAIL\n", row.hash);
          ++failing[SETUP];
          continue;
        }
        if (targets.samples != samples) {
          targets = {};
          targets = MakeTargets(samples);
        }
        std::array<bool, BARS> bad = {};
        for (const char frame_name : {'a', 'c'}) {
          for (const bool hdr : {true, false}) {
            OnLine now_line, old_line, half_line, tint, tint_line;
            uint64_t ends = 0, half_ends = 0, untinted = 0, sunlit = 0, partly = 0;
            for (const UINT first_row : {240u, 960u}) {
              FillGBuffer(targets, false, first_row, frame_name == 'c');
              const Inputs lit = {.hdr = hdr, .against_view = frame_name == 'c'};
              const auto drawn_with = [&](const Frame& maps, const ComPtr<ID3D11PixelShader>& shader, ID3D11ShaderResourceView* shadow,
                                          ID3D11ShaderResourceView* filter = nullptr) {
                Inputs inputs = lit;
                inputs.occlusion = shadow;
                inputs.tint = filter;
                return Draw(maps, targets, shader.Get(), inputs, first_row);
              };
              const auto g = drawn_with(frame, game_shader, nullptr);
              Inputs sun_off = lit;
              sun_off.sun_off = true;
              const auto g0 = Draw(frame, targets, game_shader.Get(), sun_off, first_row);
              const auto now_lit = drawn_with(frame, now_shader, shadow_views[0].Get());
              const auto now_dark = drawn_with(frame, now_shader, shadow_views[1].Get());
              const auto old_lit = drawn_with(frame, old_shader, shadow_views[0].Get());
              const auto old_dark = drawn_with(frame, old_shader, shadow_views[1].Get());
              Add(&ends, BitsApart(now_lit, old_lit));
              Add(&ends, BitsApart(now_dark, old_dark));
              Add(&ends, BitsApart(now_lit, g));
              Add(&ends, BitsApart(now_dark, g0));
              line(drawn_with(frame, old_shader, shadow_views[3].Get()), old_lit, old_dark, SHADOWS[3], 1e-4, clamped, &old_line);
              for (size_t index = 2; index < SHADOWS.size(); ++index) {
                line(drawn_with(frame, now_shader, shadow_views[index].Get()), now_lit, now_dark, SHADOWS[index], 1e-4, clamped, &now_line);
              }
              if (own_shadow) {
                const auto half_g = drawn_with(half_frame, game_shader, nullptr);
                const auto half_lit = drawn_with(half_frame, now_shader, shadow_views[0].Get());
                const auto half_dark = drawn_with(half_frame, now_shader, shadow_views[1].Get());
                Add(&half_ends, BitsApart(half_lit, half_g));
                Add(&half_ends, BitsApart(half_dark, g0));
                for (size_t index = 2; index < SHADOWS.size(); ++index) {
                  line(drawn_with(half_frame, now_shader, shadow_views[index].Get()), half_lit, half_dark, SHADOWS[index], 1e-4, clamped, &half_line);
                }
                for (size_t at = 0; at < std::min({g.size(), g0.size(), half_g.size()}); ++at) {
                  const double sun = static_cast<double>(g[at]) - g0[at];
                  if (sun <= 1e-3) continue;
                  ++sunlit;
                  const double left = (static_cast<double>(half_g[at]) - g0[at]) / sun;
                  partly += (left > 0.05 && left < 0.95) ? 1 : 0;
                }
              }
              Inputs filtered = lit;
              filtered.sun_filter = {1.f - FILTER[0], 1.f - FILTER[1], 1.f - FILTER[2]};
              const auto tinted_g = Draw(frame, targets, game_shader.Get(), filtered, first_row);
              const auto tinted = drawn_with(frame, now_shader, nullptr, filter_view.Get());
              line(tinted, tinted_g, g0, 0.0, 1e-5, false, &tint);
              line(drawn_with(frame, now_shader, shadow_views[3].Get(), filter_view.Get()), tinted_g, g0, SHADOWS[3], 1e-4, clamped, &tint_line);
              Add(&untinted, BitsApart(tinted, g));
            }
            const bool judged_enough = now_line.judged * 4 >= now_line.values && now_line.values != 0;
            const bool half_enough = !own_shadow || (sunlit != 0 && partly * 100 >= sunlit);
            const std::array<bool, BARS> cell = {now_line.off != 0, ends != 0, own_shadow && (half_ends != 0 || half_line.off != 0), false,
                                                 tint.off != 0 || tint_line.off != 0, (frame_name == 'c' && old_line.off == 0) || untinted == 0,
                                                 !judged_enough || !half_enough};
            for (size_t bar = 0; bar < BARS; ++bar) bad[bar] = bad[bar] || cell[bar];
            std::printf("part 5 %08X frame (%c) %s, %u sample(s)%s: B1 %llu of %llu off (largest %.3g; %llu flushed to 0), old form at 0.5 %llu off (largest %.3g); B2 %llu apart; ",
                        row.hash, frame_name, hdr ? "HDR" : "SDR", samples, clamped ? ", o0 saturated" : "", static_cast<unsigned long long>(now_line.off),
                        static_cast<unsigned long long>(now_line.judged), now_line.largest, static_cast<unsigned long long>(now_line.flushed),
                        static_cast<unsigned long long>(old_line.off), old_line.largest,
                        static_cast<unsigned long long>(ends));
            if (own_shadow) {
              std::printf("B3 %llu apart, %llu off (largest %.3g), %.1f%% partly shadowed; ", static_cast<unsigned long long>(half_ends),
                          static_cast<unsigned long long>(half_line.off), half_line.largest,
                          (sunlit != 0) ? 100.0 * static_cast<double>(partly) / static_cast<double>(sunlit) : 0.0);
            }
            std::printf("B5 %llu off (largest %.3g), with t49 %llu off (largest %.3g), %llu moved: %s\n", static_cast<unsigned long long>(tint.off), tint.largest,
                        static_cast<unsigned long long>(tint_line.off), tint_line.largest, static_cast<unsigned long long>(untinted),
                        std::ranges::find(cell, true) == cell.end() ? "ok" : "FAIL");
          }
        }
        for (size_t bar = 0; bar < BARS; ++bar) failing[bar] += bad[bar] ? 1 : 0;
      }
    }
    if (rows == 0 || (only == nullptr && (rows != 24 || shadowed_rows != 20)) || fog_rows != 0) {
      ++failing[SETUP];
    }
    for (const int count : failing) failures += count;
    std::printf("part 5: %d skins drawn, %d with a shadow of their own, %d with fog; rows failing B1 %d, B2 %d, B3 %d, B4 %d, B5 %d, controls %d, setup %d\n",
                rows, shadowed_rows, fog_rows, failing[LINE], failing[ENDS], failing[OWN_SHADOW], failing[OLD_BYTES], failing[TINT], failing[CONTROLS], failing[SETUP]);
    if (part == "skins") {
      std::printf(failures == 0 ? "AMBIENT SITES (BYTES, SKINS) ALL PASSED\n" : "AMBIENT SITES (BYTES, SKINS): %d FAILED\n", failures);
      return failures == 0 ? 0 : 1;
    }
  }
  if (part == "shadowless") {
    std::printf(failures == 0 ? "AMBIENT SITES (BYTES, G2) ALL PASSED\n" : "AMBIENT SITES (BYTES, G2): %d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
  }

  const char* only = std::getenv("AMBIENT_SITES_HASH");
  // The single-sampled rows first (the targets are made again when the sample count changes).
  std::ranges::stable_partition(drawn, [](const Drawn& row) { return !row.multisampled; });
  Targets targets;
  std::array<int, 7> failing = {};  // cases failing W1, W2, W3, W4, C1, C3, SHOULD 1 (S1-3 / CS3)
  int setup = 0, cases = 0;
  for (const Drawn& row : drawn) {
    if (only != nullptr && std::string(only).find(std::format("{:08X}", row.hash)) == std::string::npos) continue;
    if (!ram_floor(row.hash)) return 1;
    const auto started = std::chrono::steady_clock::now();
    const auto code = ReadBytes(row.path);
    Frame frame;
    if (!MakeFrame(code, &frame)) {
      std::printf("%s %08X: no frame (its inputs or G-buffer names): SETUP FAIL\n", row.game.c_str(), row.hash);
      ++setup;
      ++failures;
      continue;
    }
    if (targets.samples != frame.samples) {
      targets = {};
      targets = MakeTargets(frame.samples);
    }
    const std::string text = Disassembly(code);
    const std::regex cube_read(R"(movc[^\n]*cb\d+\[7\]\.[xyzw]+, cb\d+\[6\]\.)");
    const auto cube_reads = std::distance(std::sregex_iterator(text.begin(), text.end(), cube_read), std::sregex_iterator());
    const bool clamped = std::regex_search(text, std::regex(R"(_sat o0\.)"));
    const bool is_pa = row.sites == twattila::light_bounce::AMBIENT_SECOND_CUBE;
    const bool is_control = CONTROLS.contains(row.hash);
    const auto fix = Chain(code, row.colour_register, row.sites, false, row.shadow);
    const auto base = Chain(code, row.colour_register, 0, true);
    const auto mutant = Chain(code, row.colour_register, 0, false, row.shadow);
    const auto game_shader = Shader(code);
    const auto fix_shader = Shader(fix.code);
    const auto base_shader = Shader(base.code);
    const auto mutant_shader = Shader(mutant.code);
    // SHOULD 1 (S1-3): the PA rows' runtime chain, view_share's patch first, drawn at 100% (cb12 unbound).
    const auto shared_patch = is_pa ? Shared(code, row.hash, view_shares[row.game]) : view_share_patch::Patched{.code = code};
    const auto& shared = shared_patch.code;
    const bool view_shared = shared != code;
    const auto shared_fix = Chain(shared, row.colour_register, row.sites, false, row.shadow);
    const auto shared_shader = Shader(shared_fix.code);
    // After data 3 (bars_should1.md 14:15): a row whose patch has only projected / whole reads cancels at any cb12, so
    // its control is CSM: view_share's Patch without whole textures (the projected read's x cb12.xy without the whole
    // read's / cb12.xy), drawn at P1.
    const bool cancelling = view_shared && shared_patch.ndc == 0 && shared_patch.region == 0 && shared_patch.offset == 0;
    ViewShare no_whole = view_shares[row.game];
    no_whole.whole.clear();
    const auto mutant_patch = cancelling ? Shared(code, row.hash, no_whole) : view_share_patch::Patched{.code = code};
    const bool mutant_ok = !cancelling || (mutant_patch.whole == 0 && mutant_patch.projected > 0 && mutant_patch.code != shared);
    const auto mutant_share_shader = Shader(Chain(mutant_patch.code, row.colour_register, row.sites, false, row.shadow).code);
    // CS3 binds cb12: a frame of the game's own at b12 would be a setup failure.
    const bool share_slot_free = std::ranges::none_of(frame.buffers, [](const Buffer& buffer) { return buffer.slot == view_share_patch::SLOT; });
    if (!game_shader || !fix_shader || !base_shader || !mutant_shader || !fix.ambient || !shared_shader || !shared_fix.ambient
        || !mutant_share_shader) {
      std::printf("%s %08X: a shader not created or the fix not patched: FAIL\n", row.game.c_str(), row.hash);
      ++failures;
      continue;
    }
    std::string others;
    for (const auto& name : frame.other_textures) others += " " + name;
    std::printf("%s %08X: %u sample(s), %lld cube read(s), o0 %s, sites %s; other textures:%s\n", row.game.c_str(), row.hash, frame.samples,
                static_cast<long long>(cube_reads), clamped ? "saturated" : "not saturated", is_pa ? "AMBIENT_SECOND_CUBE" : "0", others.c_str());
    for (const bool hdr : {true, false}) {
      ++cases;
      uint64_t bad = 0, diffuse_values = 0, w1 = 0, w2_one_read = 0, w2_two_reads = 0;
      uint64_t c1_w2_pixels = 0, c1_w2_apart = 0, c3_w2 = 0, c2_w1 = 0, c2_w2_one_read = 0, c2_w2_two_reads = 0, ph_half_cubes = 0;
      // SHOULD 1: S1-3's two comparisons, CS3; after its data (bars_should1.md): S1-3' and CS3' at G's inputs; after
      // data 2: S1-3'' and CS3'' at P1.
      // After data 3: CSM, the cancelling rows' mutant control at P1.
      uint64_t shared_gc = 0, shared_game = 0, cs3 = 0, shared_p2_apart = 0, cs3_g = 0, shared_p1_apart = 0, cs3_p1 = 0, csm = 0;
      Linear w3, w4, written_w3, written_w4, prediction_p2s, prediction_p2, c1_w3, c3_w3, c2_w3, c2_w4;
      for (UINT first_row = 0; first_row < H; first_row += BAND) {
        References x;
        FillGBuffer(targets, false, first_row);
        x.g = Draw(frame, targets, game_shader.Get(), {.hdr = hdr}, first_row);
        x.gc = Draw(frame, targets, game_shader.Get(), {.hdr = hdr, .zero_cubes = true}, first_row);
        FillGBuffer(targets, true, first_row);
        x.gs = Draw(frame, targets, game_shader.Get(), {.hdr = hdr}, first_row);
        bad += NotFinite(x.g) + NotFinite(x.gs) + NotFinite(x.gc);
        for (size_t at = 0; at < x.g.size(); ++at) diffuse_values += (x.gs[at] != x.gc[at]) ? 1 : 0;
        // At Gs's inputs: W2 for two cube reads, C1's / C3's / C2's W2.
        const auto p2s = Draw(frame, targets, fix_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row);
        Add(&w2_two_reads, BitsApart(p2s, x.gc));
        if (is_pa) {
          const auto shared_p2s = Draw(frame, targets, shared_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row);
          Add(&shared_gc, BitsApart(shared_p2s, x.gc));
          Add(&shared_game, BitsApart(shared_p2s, p2s));
          if (view_shared && share_slot_free) {
            Add(&cs3, BitsApart(Draw(frame, targets, shared_shader.Get(), {.hdr = hdr, .share = 1.f, .render_share = 1.f / 3.f}, first_row),
                                x.gc));
          }
          const auto base_p2s = Draw(frame, targets, base_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row);
          const auto [pixels, apart] = DiffuseLeft(base_p2s, x);
          c1_w2_pixels += pixels;
          c1_w2_apart += apart;
          prediction_p2s.Add(Apart(base_p2s, x.g, x.gs, x.gc, 0.0, 1.0, 0.0, clamped));
          Add(&c3_w2, BitsApart(Draw(frame, targets, mutant_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row), x.gc));
        }
        if (is_control) Add(&c2_w2_two_reads, BitsApart(Draw(frame, targets, base_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row), x.gc));
        FillGBuffer(targets, false, first_row);
        Add(&w1, BitsApart(Draw(frame, targets, fix_shader.Get(), {.hdr = hdr}, first_row), x.g));
        const auto p2 = Draw(frame, targets, fix_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row);
        Add(&w2_one_read, BitsApart(p2, x.gc));
        if (is_pa) {
          const auto shared_p2 = Draw(frame, targets, shared_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row);
          Add(&shared_p2_apart, BitsApart(shared_p2, p2));
          // After data 2: P1 (t51 unbound), where the game's diffuse ambient and so view_share's reads enter.
          const auto shared_p1 = Draw(frame, targets, shared_shader.Get(), {.hdr = hdr}, first_row);
          Add(&shared_p1_apart, BitsApart(shared_p1, x.g));
          if (view_shared && share_slot_free) {
            Add(&cs3_g, BitsApart(Draw(frame, targets, shared_shader.Get(), {.hdr = hdr, .share = 1.f, .render_share = 1.f / 3.f}, first_row),
                                  shared_p2));
            Add(&cs3_p1, BitsApart(Draw(frame, targets, shared_shader.Get(), {.hdr = hdr, .render_share = 1.f / 3.f}, first_row), shared_p1));
          }
          if (cancelling && mutant_ok && share_slot_free) {
            Add(&csm, BitsApart(Draw(frame, targets, mutant_share_shader.Get(), {.hdr = hdr, .render_share = 1.f / 3.f}, first_row), shared_p1));
          }
        }
        // One cube read (class A): no sheen, so Dd = G - Gc (Gs taken as G). Its G-buffer 3 .xyz is its specular colour
        // too (B6DA03C5 L727: the sun's specular x .xyz), so G-buffer 3 .x = 0 takes more than a sheen there; that form
        // (the bars' as written, R-2019 12-18) is printed beside it.
        const std::vector<float>& sheenless = (cube_reads >= 2) ? x.gs : x.g;
        w3.Add(Apart(p2, x.g, sheenless, x.gc, 1.0, -1.0, 1.0, clamped));
        const auto ph = Draw(frame, targets, fix_shader.Get(), {.hdr = hdr, .share = 0.5f}, first_row);
        w4.Add(Apart(ph, x.g, sheenless, x.gc, 1.0, -0.5, 0.5, clamped));
        if (cube_reads < 2) {
          written_w3.Add(Apart(p2, x.g, x.gs, x.gc, 1.0, -1.0, 1.0, clamped));
          written_w4.Add(Apart(ph, x.g, x.gs, x.gc, 1.0, -0.5, 0.5, clamped));
          Add(&ph_half_cubes, BitsApart(ph, Draw(frame, targets, game_shader.Get(), {.hdr = hdr, .half_cubes = true}, first_row)));
        }
        if (is_pa) {
          const auto base_p2 = Draw(frame, targets, base_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row);
          c1_w3.Add(Apart(base_p2, x.g, sheenless, x.gc, 1.0, -1.0, 1.0, clamped));
          prediction_p2.Add(Apart(base_p2, x.g, x.gs, x.gc, 0.0, 1.0, 0.0, clamped));
          c3_w3.Add(Apart(Draw(frame, targets, mutant_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row), x.g, sheenless, x.gc, 1.0, -1.0, 1.0,
                          clamped));
        }
        if (is_control) {
          Add(&c2_w1, BitsApart(Draw(frame, targets, base_shader.Get(), {.hdr = hdr}, first_row), x.g));
          const auto base_p2 = Draw(frame, targets, base_shader.Get(), {.hdr = hdr, .share = 1.f}, first_row);
          Add(&c2_w2_one_read, BitsApart(base_p2, x.gc));
          c2_w3.Add(Apart(base_p2, x.g, sheenless, x.gc, 1.0, -1.0, 1.0, clamped));
          c2_w4.Add(Apart(Draw(frame, targets, base_shader.Get(), {.hdr = hdr, .share = 0.5f}, first_row), x.g, sheenless, x.gc, 1.0, -0.5, 0.5,
                          clamped));
        }
      }
      const uint64_t w2 = (cube_reads >= 2) ? w2_two_reads : w2_one_read;
      const uint64_t w4_misses = (cube_reads >= 2) ? w4.outside : ph_half_cubes;
      std::string written;
      if (cube_reads < 2) {
        written = std::format("; with Gs as written (G-buffer 3 .x = 0): W3 {} outside, W4 {} outside; W4 here is Ph against G with the cube colours halved: "
                              "{} apart",
                              written_w3.outside, written_w4.outside, ph_half_cubes);
      }
      const bool qualified = !clamped || 2 * w3.qualified >= w3.pixels;
      const bool setup_ok = bad == 0 && qualified && diffuse_values > 0 && (!is_pa || !view_shared || share_slot_free) && mutant_ok;
      std::string controls;
      bool c1_ok = true, c2_ok = true, c3_ok = true, should1_ok = true;
      if (is_pa) {
        c1_ok = c1_w2_pixels > 0 && c1_w2_apart == c1_w2_pixels && c1_w3.outside > 0;
        c3_ok = c3_w2 > 0 && c3_w3.outside > 0;
        // The cb12 controls CS3 (as written), CS3' (after CS3's data) and CS3'' (after data 2) are the verdict's on rows
        // whose patch can move the output; on the cancelling rows (after data 3) CSM is, the cb12 ones INFO.
        const bool cs3_g_ok = !view_shared || cs3_g > 0;
        const bool cs3_p1_ok = !view_shared || cs3_p1 > 0;
        const bool cb12_ok = (!view_shared || cs3 > 0) && cs3_g_ok && cs3_p1_ok;
        const bool csm_ok = mutant_ok && csm > 0;
        should1_ok = shared_gc == 0 && shared_game == 0 && shared_p2_apart == 0 && shared_p1_apart == 0
                     && (cancelling ? csm_ok : cb12_ok);
        const std::string cb12_text = std::format("CS3 cb12 at 1/3 vs Gc {} apart; CS3' at G's inputs vs P2 {} apart; CS3'' at P1 vs P1 {} "
                                                  "apart",
                                                  cs3, cs3_g, cs3_p1);
        const std::string cs3_text =
            !view_shared       ? std::string("none (view_share's patch leaves the game's bytes)")
            : !share_slot_free ? std::string("SETUP FAIL (the frame's own constant buffer at b12)")
            : cancelling       ? std::format("CSM (view_share's patch without whole textures: {} projected, {} whole reads{}) at P1, cb12 at "
                                             "1/3, vs P1: {} apart, {}; INFO (they cancel here): {}",
                                             mutant_patch.projected, mutant_patch.whole, mutant_ok ? "" : ", SETUP FAIL", csm,
                                             csm_ok ? "fails" : "FAIL (does not fail)", cb12_text)
                               : std::format("{}: {}", cb12_text, cb12_ok ? "fail" : "FAIL (one does not fail)");
        controls = std::format("; C1 -Base: W2 {} of {} diffuse pixels apart, W3 {} outside: {}; prediction (-Base P2s / P2 = Gs): {} / {} outside "
                               "(of {} / {}); C3 sites 0: W2 {} apart, W3 {} outside: {}; SHOULD 1 view_share first: P2s vs Gc {} apart, "
                               "vs the chain on the game's bytes {} apart; S1-3' P2 vs the chain on the game's bytes {} apart; S1-3'' P1 "
                               "vs G {} apart; controls: {}: {}",
                               c1_w2_apart, c1_w2_pixels, c1_w3.outside, c1_ok ? "fails as predicted" : "FAIL (does not fail)", prediction_p2s.outside,
                               prediction_p2.outside, prediction_p2s.judged, prediction_p2.judged, c3_w2, c3_w3.outside,
                               c3_ok ? "fails" : "FAIL (does not fail)", shared_gc, shared_game, shared_p2_apart, shared_p1_apart, cs3_text,
                               should1_ok ? "ok" : "FAIL");
      }
      if (is_control) {
        const uint64_t c2_w2 = (cube_reads >= 2) ? c2_w2_two_reads : c2_w2_one_read;
        c2_ok = c2_w1 == 0 && c2_w2 == 0 && c2_w3.outside == 0 && c2_w4.outside == 0;
        controls = std::format("; C2 -Base: W1 {}, W2 {}, W3 {}, W4 {}: {}", c2_w1, c2_w2, c2_w3.outside, c2_w4.outside, c2_ok ? "ok" : "FAIL");
      }
      const bool ok = setup_ok && w1 == 0 && w2 == 0 && w3.outside == 0 && w4_misses == 0 && c1_ok && c2_ok && c3_ok && should1_ok;
      failing[0] += (w1 == 0) ? 0 : 1;
      failing[1] += (w2 == 0) ? 0 : 1;
      failing[2] += (w3.outside == 0) ? 0 : 1;
      failing[3] += (w4_misses == 0) ? 0 : 1;
      failing[4] += c1_ok ? 0 : 1;
      failing[5] += c3_ok ? 0 : 1;
      failing[6] += should1_ok ? 0 : 1;
      setup += setup_ok ? 0 : 1;
      failures += ok ? 0 : 1;
      std::printf("  %s: W1 %llu apart; W2 %llu apart; W3 %llu outside of %llu (largest %.3g tol); W4 %llu outside of %llu (largest %.3g tol); "
                  "pixels judged whole %llu of %llu; diffuse values %llu, not finite %llu%s%s: %s\n",
                  hdr ? "HDR" : "SDR", static_cast<unsigned long long>(w1), static_cast<unsigned long long>(w2),
                  static_cast<unsigned long long>(w3.outside), static_cast<unsigned long long>(w3.judged), w3.largest,
                  static_cast<unsigned long long>(w4.outside), static_cast<unsigned long long>(w4.judged), w4.largest,
                  static_cast<unsigned long long>(w3.qualified), static_cast<unsigned long long>(w3.pixels),
                  static_cast<unsigned long long>(diffuse_values), static_cast<unsigned long long>(bad), written.c_str(), controls.c_str(),
                  ok ? "ok" : (setup_ok ? "FAIL" : "SETUP FAIL"));
    }
    std::printf("  (%.1f s, %.2f GB private, peak %.2f)\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(),
                tw_test::PrivateGb(false), tw_test::PrivateGb(true));
    if (tw_test::PrivateGb(false) > tw_test::MaxPrivateGb()) {
      std::printf("past RENODX_TW_TEST_MAX_PRIVATE_GB: SETUP FAIL\n");
      return 1;
    }
  }
  if (cases == 0 && setup == 0) {
    std::printf("NOTHING RAN: no row %s to draw\n", (only != nullptr ? only : "at all"));
    return 2;
  }
  std::printf("draws: %d cases; failing cases W1 %d, W2 %d, W3 %d, W4 %d, C1 %d, C3 %d, SHOULD 1 %d; setup failures %d\n", cases, failing[0],
              failing[1], failing[2], failing[3], failing[4], failing[5], failing[6], setup);
  std::printf(failures == 0 ? "AMBIENT SITES ALL PASSED\n" : "AMBIENT SITES: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
