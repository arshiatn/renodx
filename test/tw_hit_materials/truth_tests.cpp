// The truth of Attila's materials (truth.hpp) for every G-buffer writer and terrain accumulator of rt_material_writers.hpp,
// vanilla's and TDD's, on the GPU: each drawn once from its pack's bytes over planted textures, constants and inputs.
// P1 each shader draws: its inputs at their registers, a sixteenth of the texels or more written, every written one finite.
// P2 the same values twice: the same texels within 1e-4 (the driver may run one of two compiled variants).
// P3 the campaign's fog of war on, and s_ambient_map (the second colour map) white: each changes only the colour, and only in
//    shaders that read it (vanilla 81 and 16, TDD 145 and 32: the design's section 1b), and the colour sum of 2 terrain
//    accumulators, their first target (the design's "normal of 2": its count took every first target for a normal).
// P4 CONTROL: the reflectance read from another channel differs on every decoded writer but the game's wireframe view's five
//    (WIREFRAME), whose code moves literal zeros into every target and does no more (no other decoded writer's code or picture is
//    so), and WHITE's.
// P5 the terrain's accumulators (truth::WritesSums) are the terrain's and rocks' writers with three targets: the joins and the
//    whole G-buffer writers among them have four or more.
// P6 what a role's name says (rt_material.hpp's ROLE_NAMES): another diffuse map changes the colour, a normal map the normal (the
//    texture-blend families': the colour, which they light with the sun themselves; they write no normal), a gloss map the gloss
//    and never the specular colour, a specular colour map the specular colour and never the gloss.
// truth_tests.exe <the census's packs: the shaders the dump lacks> <the dump of the game's shaders>
#include "../tw_device.hpp"

#include "./truth.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>

static int failures = 0;
static void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  if (!passed) ++failures;
}

static std::vector<uint8_t> Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

constexpr std::array<uint32_t, 5> WIREFRAME = {0x0294692C, 0x6E634CBA, 0x8EC2FF64, 0xB60E543A, 0xE74FA5EF};
// The emblem sail's multisampled builds: colour and reflectance are the literal 1 (mov o1.xyzw, l(1, 1, 1, 1)).
constexpr std::array<uint32_t, 2> WHITE = {0x8575BBE1, 0xF7E3D5C9};

// The program is declarations, mov oN.xyzw, l(0, 0, 0, 0) and ret.
static bool MovesZerosAlone(const std::vector<uint8_t>& code) {
  constexpr uint32_t OP_MOV = 0x36;
  constexpr uint32_t OP_RET = 0x3E;
  constexpr uint32_t FIRST_DECLARATION = 0x58;
  constexpr uint32_t LAST_DECLARATION = 0x6A;
  constexpr uint32_t WHOLE_OUTPUT = 0x001020F2;
  constexpr uint32_t FOUR_LITERALS = 0x00004002;
  const auto program = twattila::dxbc::Read(code);
  size_t moves = 0;
  for (size_t at = 2; at < program.tokens.size();) {
    const uint32_t opcode = program.tokens[at] & 0x7FF;
    const size_t length = twattila::dxbc::Length(program.tokens, at);
    if (length == 0) return false;
    if (opcode == OP_MOV) {
      const std::array<uint32_t, 5> zeros = {FOUR_LITERALS};
      if (length != 8 || program.tokens[at + 1] != WHOLE_OUTPUT || !std::equal(zeros.begin(), zeros.end(), program.tokens.begin() + at + 3)) return false;
      ++moves;
    } else if (opcode != OP_RET && (opcode < FIRST_DECLARATION || opcode > LAST_DECLARATION)) {
      return false;
    }
    at += length;
  }
  return moves >= 3;
}

struct Change {
  float albedo = 0;
  float normal = 0;
  float gloss = 0;
  float reflectance = 0;
  float specular = 0;
  std::array<float, 3> raw = {};  // a terrain accumulator's three targets
  size_t written = 0;             // texels one run discards and the other not
};
static Change Between(const truth::Drawn& a, const truth::Drawn& b) {
  Change change;
  for (size_t i = 0; i < a.texels.size(); ++i) {
    const truth::Texel& x = a.texels[i];
    const truth::Texel& y = b.texels[i];
    change.written += (x.written != y.written ? 1 : 0);
    if (!x.written || !y.written) continue;
    for (size_t c = 0; c < 3; ++c) {
      change.albedo = std::max(change.albedo, std::abs(x.albedo[c] - y.albedo[c]));
      change.normal = std::max(change.normal, std::abs(x.normal[c] - y.normal[c]));
      change.specular = std::max(change.specular, std::abs(x.specular[c] - y.specular[c]));
      if (a.sums) {
        for (size_t k = 0; k < 4; ++k) change.raw[c] = std::max(change.raw[c], std::abs(x.raw[c][k] - y.raw[c][k]));
      }
    }
    change.gloss = std::max(change.gloss, std::abs(x.gloss - y.gloss));
    change.reflectance = std::max(change.reflectance, std::abs(x.reflectance - y.reflectance));
  }
  return change;
}

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::filesystem::path packs = argv[1];
  const std::filesystem::path dump = argv[2];
  Microsoft::WRL::ComPtr<ID3D11Device> device;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
  const auto adapter = tw_test::Adapter();
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (!adapter
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                  context.GetAddressOf()))) {
    std::printf("FAIL no device\n");
    return 1;
  }
  truth::Painter painter(device.Get(), context.Get());
  constexpr float SAME = 1e-4f;
  constexpr uint32_t SEEDS = 256;
  constexpr size_t FEWEST = truth::TEXELS / 16;
  constexpr uint32_t ROLE_SEEDS = 64;  // blood covers all but a few per cent of the random draws
  size_t reseeded = 0;
  size_t drawn_count = 0;
  size_t failed = 0;
  size_t empty = 0;
  size_t not_finite = 0;
  size_t unrepeated = 0;
  std::set<uint32_t> control_same;
  size_t control_tried = 0;
  std::set<uint32_t> blank;       // decoded writers that wrote zeros alone
  std::set<uint32_t> blank_code;  // and those whose code does no more
  size_t fewest = truth::TEXELS;  // texels a writer drew
  size_t scarce = 0;              // writers that drew fewer than FEWEST
  size_t sums = 0;
  size_t other_sums = 0;  // P5: writers the list and the shader disagree on
  std::array<std::array<size_t, 2>, 4> roles = {};  // P6: tried, and not as the name says
  size_t wrong_channel = 0;
  // By set (vanilla, TDD): the writers whose colour the fog and the second colour map change, and the accumulators whose colour sum
  // the fog does.
  std::array<size_t, 2> fog = {};
  std::array<size_t, 2> fog_sums = {};
  std::array<size_t, 2> ambient = {};
  const ULONGLONG start = GetTickCount64();
  for (const auto& [hash, family] : truth::material::WRITERS) {
    std::array<bool, 2> sets = {false, true};  // TDD's list holds all of vanilla's
    std::vector<uint8_t> code;
    for (const char* model : {"4_0", "4_1", "5_0"}) {
      const std::string name = std::format("0x{:08X}.ps_{}.cso", hash, model);
      for (const auto& folder : {dump, packs / "twattila" / "cso", packs / "twattila_tdd" / "cso"}) {
        if (!code.empty() || !std::filesystem::exists(folder / name)) continue;
        sets[0] = folder != packs / "twattila_tdd" / "cso";
        code = Load(folder / name);
      }
    }
    // The game's own discards (a cut limb's side, an instance's alpha, a decal's box) can leave a random draw empty: the first
    // seed that draws FEWEST, or the best of them.
    uint32_t seed = 1;
    size_t most = 0;
    for (uint32_t tried = 1; tried <= SEEDS && most < FEWEST; ++tried) {
      const size_t texels = std::ranges::count_if(painter.Draw(hash, code, {.seed = tried}).texels, &truth::Texel::written);
      if (texels <= most) continue;
      seed = tried;
      most = texels;
    }
    if (seed > 1) ++reseeded;
    fewest = std::min(fewest, most);
    if (most < FEWEST) {
      ++scarce;
      std::printf("  0x%08X family %d: %zu texels at most\n", hash, static_cast<int>(family), most);
    }
    const auto drawn = painter.Draw(hash, code, {.seed = seed});
    if (!drawn.made) {
      ++failed;
      std::printf("  0x%08X family %d: %s\n", hash, static_cast<int>(family), drawn.error.c_str());
      continue;
    }
    ++drawn_count;
    const bool decoded = truth::material::LayoutOf(family) != truth::material::Layout::NONE;
    size_t written = 0;
    size_t bad = 0;
    float control = 0;
    bool zeros = true;
    for (const truth::Texel& texel : drawn.texels) {
      if (!texel.written) continue;
      ++written;
      bool finite = true;
      for (const auto& target : texel.raw) finite = finite && std::ranges::all_of(target, [](float value) { return std::isfinite(value); });
      bad += (finite ? 0 : 1);
      for (const auto& target : texel.raw) zeros = zeros && std::ranges::all_of(target, [](float value) { return value == 0.f; });
      control = std::max(control, std::abs(texel.reflectance - texel.raw[1][0]));
    }
    if (written == 0 || bad != 0) std::printf("  0x%08X family %d: %zu texels written, %zu not finite\n", hash, static_cast<int>(family), written, bad);
    empty += (written == 0 ? 1 : 0);
    not_finite += (bad != 0 ? 1 : 0);
    const bool terrain = family == truth::material::Family::RIGIDTERRAIN || family == truth::material::Family::RIGIDTERRAINBLEND;
    sums += (drawn.sums ? 1 : 0);
    if (drawn.sums != (terrain && drawn.targets == 3)) {
      ++other_sums;
      std::printf("  0x%08X family %d: %zu targets, %s the accumulators' list\n", hash, static_cast<int>(family), drawn.targets, drawn.sums ? "in" : "not in");
    }
    if (decoded && MovesZerosAlone(code)) blank_code.insert(hash);
    if (!drawn.sums && decoded && zeros) {
      blank.insert(hash);
    } else if (!drawn.sums && decoded) {
      ++control_tried;
      if (control <= SAME) control_same.insert(hash);
    }
    const Change again = Between(drawn, painter.Draw(hash, code, {.seed = seed}));
    if (std::max({again.albedo, again.normal, again.gloss, again.reflectance, again.specular, std::ranges::max(again.raw)}) > SAME || again.written != 0) {
      ++unrepeated;
      std::printf("  0x%08X family %d: the same values again differ\n", hash, static_cast<int>(family));
    }
    const auto reflection = twattila::dxbc::ReadReflection(code);
    // P6. Rain, burning and blood put other numbers in the maps' places: dry, and more seeds until the map shows.
    constexpr std::array<truth::material::Role, 4> ROLES = {truth::material::Role::DIFFUSE, truth::material::Role::NORMAL, truth::material::Role::GLOSS,
                                                            truth::material::Role::SPECULAR_COLOUR};
    const bool lights_itself = truth::material::LayoutOf(family) == truth::material::Layout::BLEND;
    std::array<std::string_view, ROLES.size()> names;
    for (size_t role = 0; role < ROLES.size() && decoded && !drawn.sums && !zeros; ++role) {
      for (const auto& [name, named] : truth::material::ROLE_NAMES) {
        if (named == ROLES[role] && reflection->FindBinding(name, twattila::dxbc::Reflection::KIND_TEXTURE) != nullptr) names[role] = name;
      }
      roles[role][0] += (names[role].empty() ? 0 : 1);
    }
    for (uint32_t tried = seed; tried < seed + ROLE_SEEDS && std::ranges::any_of(names, [](std::string_view name) { return !name.empty(); }); ++tried) {
      truth::Planted dry = {.seed = tried, .rain = false, .snow = 0.f};
      const auto plain = painter.Draw(hash, code, dry);
      for (size_t role = 0; role < ROLES.size(); ++role) {
        if (names[role].empty()) continue;
        dry.other_texture = names[role];
        const Change change = Between(plain, painter.Draw(hash, code, dry));
        const std::array<float, 4> moved = {change.albedo, change.normal, change.gloss, change.specular};
        const bool crossed = role >= 2 && moved[5 - role] > SAME;
        const bool shown = moved[role == 1 && lights_itself ? 0 : role] > SAME;
        if (crossed || (!shown && tried + 1 == seed + ROLE_SEEDS)) {
          ++roles[role][1];
          std::printf("  0x%08X family %d: another %.*s changes albedo %.4f normal %.4f gloss %.4f specular %.4f\n", hash, static_cast<int>(family),
                      static_cast<int>(names[role].size()), names[role].data(), change.albedo, change.normal, change.gloss, change.specular);
        }
        if (crossed || shown) names[role] = {};
      }
    }
    for (const bool shroud : {true, false}) {
      const bool reads = reflection->FindBinding(shroud ? "s_shroud" : "s_ambient_map", twattila::dxbc::Reflection::KIND_TEXTURE) != nullptr;
      const Change change = Between(drawn, painter.Draw(hash, code, {.seed = seed, .shroud = shroud, .ambient_white = !shroud}));
      const bool colour = change.albedo > SAME;
      const bool normal = change.normal > SAME;
      const bool sum = change.raw[0] > SAME;
      const bool other = std::max({change.gloss, change.reflectance, change.specular, change.raw[1], change.raw[2]}) > SAME || change.written != 0;
      if (!reads && (colour || normal || sum || other)) {
        ++wrong_channel;
        std::printf("  0x%08X family %d: %s changes it, which it does not read\n", hash, static_cast<int>(family), shroud ? "the fog" : "the second colour map");
      }
      if (!reads) continue;
      for (size_t set = 0; set < 2; ++set) {
        if (!sets[set]) continue;
        (shroud ? fog : ambient)[set] += (colour ? 1 : 0);
        if (shroud) fog_sums[set] += (sum ? 1 : 0);
      }
      if (normal || other || (sum && !shroud)) {
        ++wrong_channel;
        std::printf("  0x%08X family %d: %s changes albedo %.3f normal %.3f gloss %.3f reflectance %.3f specular %.3f raw %.3f %.3f %.3f, written %zu\n", hash,
                    static_cast<int>(family), shroud ? "the fog" : "the second colour map", change.albedo, change.normal, change.gloss, change.reflectance,
                    change.specular, change.raw[0], change.raw[1], change.raw[2], change.written);
      }
    }
  }
  Check(failed == 0 && empty == 0 && not_finite == 0 && scarce == 0,
        std::format("P1 {} shaders drawn; {} not made, {} wrote nothing, {} with values not finite; {} by another seed than the first; {} texels at the fewest, {} "
                    "shaders under {}",
                    drawn_count, failed, empty, not_finite, reseeded, fewest, scarce, FEWEST));
  Check(unrepeated == 0, std::format("P2 the same values again: {} differ", unrepeated));
  Check(wrong_channel == 0 && fog[0] == 81 && fog[1] == 145 && ambient[0] == 16 && ambient[1] == 32 && fog_sums[0] == 2 && fog_sums[1] == 2,
        std::format("P3 the fog changes the colour of {} / {} (vanilla / TDD) and the sum of {} / {} accumulators, the second colour map the colour of {} / {}; {} more",
                    fog[0], fog[1], fog_sums[0], fog_sums[1], ambient[0], ambient[1], wrong_channel));
  const std::set<uint32_t> wireframe(WIREFRAME.begin(), WIREFRAME.end());
  Check(control_same == std::set<uint32_t>(WHITE.begin(), WHITE.end()) && control_tried != 0 && blank == wireframe && blank_code == wireframe,
        std::format("P4 control, the reflectance from another channel: the same on {} of {} (the white ones); {} more write zeros alone, {} by their code, the wireframe view's: {}",
                    control_same.size(), control_tried, blank.size(), blank_code.size(), blank == wireframe && blank_code == wireframe));
  Check(other_sums == 0 && sums != 0, std::format("P5 {} terrain accumulators; {} writers the list has wrong", sums, other_sums));
  Check(roles[0][1] + roles[1][1] + roles[2][1] + roles[3][1] == 0 && roles[0][0] * roles[1][0] * roles[2][0] * roles[3][0] != 0,
        std::format("P6 another diffuse / normal / gloss / specular colour map: tried on {} / {} / {} / {} writers, not what its name says on {} / {} / {} / {}",
                    roles[0][0], roles[1][0], roles[2][0], roles[3][0], roles[0][1], roles[1][1], roles[2][1], roles[3][1]));
  std::printf("%s: %d failed; %.1f s, peak %.2f GB\n", failures == 0 ? "ALL PASS" : "FAILED", failures, double(GetTickCount64() - start) / 1000.0,
              tw_test::PrivateGb(true));
  return failures == 0 ? 0 : 1;
}
