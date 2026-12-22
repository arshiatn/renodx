// The truth of Attila's materials (truth.hpp) for every G-buffer writer and terrain accumulator of rt_material_writers.hpp,
// vanilla's and TDD's, on the GPU: each drawn once from its pack's bytes over planted textures, constants and inputs.
// P1 each shader draws: its inputs at their registers, some texels written, every written one finite.
// P2 the same values twice: the same texels within 1e-4 (the driver may run one of two compiled variants).
// P3 the campaign's fog of war on, and s_ambient_map (baked light) not white: each changes only the colour, and only in
//    shaders that read it (vanilla 81 and 16, TDD 145 and 32: the design's section 1b), and the colour sum of 2 terrain
//    accumulators, their first target (the design's "normal of 2": its count took every first target for a normal).
// P4 CONTROL: the reflectance read from another channel differs on every decoded writer but the 5 that write zeros alone (the
//    game's wireframe view).
// truth_tests.exe <the census's packs: the shaders the dump lacks> <the dump of the game's shaders>
#include "../tw_device.hpp"

#include "./truth.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

static int failures = 0;
static void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  if (!passed) ++failures;
}

static std::vector<uint8_t> Load(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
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
  constexpr uint32_t SEEDS = 32;
  size_t reseeded = 0;
  size_t drawn_count = 0;
  size_t failed = 0;
  size_t empty = 0;
  size_t not_finite = 0;
  size_t unrepeated = 0;
  size_t control_same = 0;
  size_t control_tried = 0;
  size_t blank = 0;  // decoded writers of zeros alone
  size_t wrong_channel = 0;
  // By set (vanilla, TDD): the writers whose colour the fog and the baked light change, and the accumulators whose colour sum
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
    // seed that draws a sixteenth of the picture, or the best of them.
    uint32_t seed = 1;
    size_t most = 0;
    for (uint32_t tried = 1; tried <= SEEDS && most < truth::TEXELS / 16; ++tried) {
      const size_t texels = std::ranges::count_if(painter.Draw(hash, code, {.seed = tried}).texels, &truth::Texel::written);
      if (texels <= most) continue;
      seed = tried;
      most = texels;
    }
    if (seed > 1) ++reseeded;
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
    if (!drawn.sums && decoded && zeros) {
      ++blank;
    } else if (!drawn.sums && decoded) {
      ++control_tried;
      control_same += (control > SAME ? 0 : 1);
    }
    const Change again = Between(drawn, painter.Draw(hash, code, {.seed = seed}));
    if (std::max({again.albedo, again.normal, again.gloss, again.reflectance, again.specular, std::ranges::max(again.raw)}) > SAME || again.written != 0) {
      ++unrepeated;
      std::printf("  0x%08X family %d: the same values again differ\n", hash, static_cast<int>(family));
    }
    const auto reflection = twattila::dxbc::ReadReflection(code);
    for (const bool shroud : {true, false}) {
      const bool reads = reflection->FindBinding(shroud ? "s_shroud" : "s_ambient_map", twattila::dxbc::Reflection::KIND_TEXTURE) != nullptr;
      const Change change = Between(drawn, painter.Draw(hash, code, {.seed = seed, .shroud = shroud, .ambient_white = shroud}));
      const bool colour = change.albedo > SAME;
      const bool normal = change.normal > SAME;
      const bool sum = change.raw[0] > SAME;
      const bool other = std::max({change.gloss, change.reflectance, change.specular, change.raw[1], change.raw[2]}) > SAME || change.written != 0;
      if (!reads && (colour || normal || sum || other)) {
        ++wrong_channel;
        std::printf("  0x%08X family %d: %s changes it, which it does not read\n", hash, static_cast<int>(family), shroud ? "the fog" : "the baked light");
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
                    static_cast<int>(family), shroud ? "the fog" : "the baked light", change.albedo, change.normal, change.gloss, change.reflectance,
                    change.specular, change.raw[0], change.raw[1], change.raw[2], change.written);
      }
    }
  }
  Check(failed == 0 && empty == 0 && not_finite == 0,
        std::format("P1 {} shaders drawn; {} not made, {} wrote nothing, {} with values not finite; {} by another seed than the first", drawn_count, failed, empty,
                    not_finite, reseeded));
  Check(unrepeated == 0, std::format("P2 the same values again: {} differ", unrepeated));
  Check(wrong_channel == 0 && fog[0] == 81 && fog[1] == 145 && ambient[0] == 16 && ambient[1] == 32 && fog_sums[0] == 2 && fog_sums[1] == 2,
        std::format("P3 the fog changes the colour of {} / {} (vanilla / TDD) and the sum of {} / {} accumulators, the baked light the colour of {} / {}; {} more",
                    fog[0], fog[1], fog_sums[0], fog_sums[1], ambient[0], ambient[1], wrong_channel));
  Check(control_same == 0 && control_tried != 0 && blank == 5,
        std::format("P4 control, the reflectance from another channel: the same on {} of {}; {} more write zeros alone", control_same, control_tried, blank));
  std::printf("%s: %d failed; %.1f s, peak %.2f GB\n", failures == 0 ? "ALL PASS" : "FAILED", failures, double(GetTickCount64() - start) / 1000.0,
              tw_test::PrivateGb(true));
  return failures == 0 ? 0 : 1;
}
