/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// One roughness for the gloss of Attila's G-buffer (R-3030, rr_specular.hlsli GlossRoughness): 1 - the gloss as its texture stores
// it [NV: RTXPT PathTracerSurfaceBridgeDonut.hlsli:115]. The G-buffer holds what the game's sRGB view reads of it. On the graphics
// card, the shaders' own functions and the guides' own passes at every byte of the G-buffer. Bars, written before any run:
// G1 pins: byte 0, 3, 13, 32, 51, 115, 212, 255 -> 1, 0.8893, 0.7497, 0.6107, 0.5155, 0.2979, 0.0781, 0 within 0.0005; and every
//    byte's within 2e-6 of the sRGB formula in doubles. A gloss over 1 (the forward surfaces' in rain) 0, one under 0: 1.
// G2 one number: at all 256 bytes the screen-space reflections' roughness, a hit's (armour and skin) and, with Squared Lobe, both
//    of Ray Reconstruction's guides are GlossRoughness (the guides 0 under 0.04) within 1e-6, the guides
//    within their 16 bits (the ropes' and nets': of the roughness their draw packed in 8 bits, within 4 steps). Water 0.0300061; the
//    floor 0.7; grass, which has no shine, 1 (12-29; 0.7 before).
// G3 without Squared Lobe the guides are the game's own highlight's lobe of 1 - the G-buffer's gloss, as before; and with it a
//    game with TW_RR_PLAIN_GLOSS keeps 1 - the gloss.
// G4 the lobes (R-2541), each byte taken for a roughness: with Squared Lobe a mirror where roughness^2 < 0.0016, alpha else roughness^2
//    within 1e-6 [NV: RTXPT BxDF.hlsli:52-54, :741-742, :824]; without it a mirror under 0.05 and alpha 0.0064 / gloss^2 (gloss at
//    least 0.25) within 1e-6, as before.
// G5 the game's own torch look (aa_rr_guides' GAME_SHINE, Attila's with the skin): the guide is the width of the game's highlight as its
//    shader works it out (tw_point_light.hlsli lobe_sigma, in doubles, with the light's half degree in it), as Phong's exponent and four
//    times it round the half vector: within 0.001 under byte 230 and 0.007 above; skin's by its exponent 63 gloss + 1.6 within the
//    guide's step. Byte 0, 26, 128: 0.881, 0.569, 0.139.
// Planted faults, each of which must fail its bar: the game's highlight stopped at gloss 0.25 as the reflections' rays are, skin as every
// other surface, the bit not read (G5 each); Squared Lobe's limit back at 0.0064, the other lobe's scale lowered to 0.0016,
// Squared Lobe's mirrors up to 0.05 (G4 each); the ropes' guide alone with mirrors up to 0.05 (G2); the wiring: ssr_nvidia.hlsli alone keeps 1 - the G-buffer's gloss (G2, byte 51:
// 0.8 for 0.5155); Remix's gloss 0.3 on grass (G2); GlossRoughness that everywhere (G1); encoded twice (G1, byte 51: 0.2749); no saturate (G1).
// gloss_roughness.exe <repository> <the folder of dxcompiler.dll and dxil.dll>; exit 0 when all of it holds.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "../tw_rt_neeat/gpu.hpp"

namespace {

constexpr uint32_t BYTES = 256;
constexpr uint32_t WIDTH = BYTES + 8;  // then the glosses out of range, whole groups of 8
constexpr uint32_t HEIGHT = 8;
constexpr double LEAST_LINEAR = 0.08;  // sqrt(LEAST_REFLECT_ALPHA)
constexpr double MIRROR = 0.05;        // MIRROR_ROUGHNESS
constexpr double MIRROR_ALPHA = 0.0016;

int failures = 0;
void Check(bool passed, bool must_fail, const std::string& text) {
  const bool good = passed != must_fail;
  std::printf("%s %s%s\n", good ? "PASS" : "FAIL", must_fail ? "arm " : "", text.c_str());
  failures += good ? 0 : 1;
}

double Expected(double gloss) {
  return 1. - ((gloss <= 0.0031308) ? (12.92 * gloss) : ((1.055 * std::pow(gloss, 1. / 2.4)) - 0.055));
}

// probe.hlsl's results.
struct Row {
  float function;
  float screen;
  float water;
  float armour;
  float skin;
  float floor;
  float grass;
  float unused;
  float squared_alpha;
  float alpha;
  float squared_mirror;
  float mirror;
};
static_assert(sizeof(Row) == 48);

// A copy of a shared file in the working folder with `from`, found exactly once, replaced; its own includes still the
// repository's. Without a change: the shipped one's path.
std::string File(const std::string& folder, const std::string& file, const std::string& name = "", const std::string& from = "", const std::string& to = "") {
  if (name.empty()) return folder + file;
  std::ifstream stream(folder + file, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(stream)), {});
  const size_t at = text.find(from);
  if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail(std::format("fault {}: its text is not once in {}", name, file));
  text.replace(at, from.size(), to);
  for (size_t include = 0; (include = text.find("#include \"./", include)) != std::string::npos;) text.replace(include, 12, "#include \"" + folder);
  for (size_t include = 0; (include = text.find("#include \"../", include)) != std::string::npos; include += folder.size()) text.insert(include + 10, folder);
  const std::string path = name + "_" + file;
  std::ofstream(path, std::ios::binary) << text;
  std::array<char, MAX_PATH> whole = {};
  GetFullPathNameA(path.c_str(), MAX_PATH, whole.data(), nullptr);
  std::string result = whole.data();
  std::ranges::replace(result, '\\', '/');
  return result;
}

struct Files {
  std::string specular;
  std::string screen;
  std::string material;
};

std::vector<Row> Probe(gpu::Device* device, const std::string& root, const std::vector<float>& glosses, const Files& files) {
  gpu::Pass pass = device->Compile(root + "/test/tw_gloss_roughness/probe.hlsl", "main",
                                   {"-D", "RR_SPECULAR_FILE=\"" + files.specular + "\"", "-D", "SSR_NVIDIA_FILE=\"" + files.screen + "\"",
                                    "-D", "MATERIAL_FILE=\"" + files.material + "\""});
  const auto count = static_cast<uint32_t>(glosses.size());
  const auto input = device->Upload(glosses.data(), glosses.size() * sizeof(float));
  const auto output = device->Buffer(glosses.size() * sizeof(Row));
  device->Bind(&pass, {{"test_glosses", {.resource = input.Get(), .elements = count, .stride = 4}},
                       {"test_results", {.resource = output.Get(), .elements = count * 12, .stride = 4}}});
  device->Dispatch(&pass, count, 1, 1);
  device->Execute();
  return device->Read<Row>(output.Get(), glosses.size());
}

// As surface_export.hpp packs 1 - `gloss`.
uint32_t PackedRoughness(double gloss) { return static_cast<uint32_t>((std::pow(std::clamp(1. - gloss, 0., 1.), 1. / 2.2) * 255.) + 0.5); }

// The first row of a guides pass's roughness guide over a G-buffer whose gloss at (x, any) is glosses[x], a normal up. `layers`:
// aa_rr_guides' g_late_layers; `stencil`: the game's everywhere (3: skin).
std::vector<double> Guide(gpu::Device* device, const std::string& path, const std::vector<std::string>& flags, const std::vector<float>& glosses, bool squared,
                          uint32_t layers = 0, uint32_t stencil = 1) {
  gpu::Pass pass = device->Compile(path, "main", flags);
  std::vector<std::array<float, 4>> gbuffer(size_t{WIDTH} * HEIGHT);    // the sun's: x 0.5 + 0.5
  std::vector<std::array<uint32_t, 4>> surface(gbuffer.size());         // surface_export.hpp's MATERIAL: a normal up, the roughness 1 - gloss
  const std::vector<std::array<uint32_t, 2>> drawn(gbuffer.size(), {0x3F000000u, 0xFF00FFFFu});  // its DRAWN: depth 0.5, the alpha 1
  for (size_t index = 0; index < gbuffer.size(); ++index) {
    gbuffer[index] = {0.5f, 1.f, 0.5f, glosses[index % WIDTH]};
    surface[index] = {32767u | (65534u << 16), 0u, 0u, PackedRoughness(glosses[index % WIDTH]) << 24};
  }
  const std::vector<float> depth(gbuffer.size(), 0.5f);
  const auto gbuffer_texture = device->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const auto surface_texture = device->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
  const auto drawn_texture = device->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_UINT);
  const auto depth_texture = device->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
  const auto roughness = device->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_UNORM);
  const auto albedo = device->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
  const auto specular = device->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
  const auto normals = device->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
  device->WriteTexture(gbuffer_texture.Get(), gbuffer.data(), 16);
  device->WriteTexture(surface_texture.Get(), surface.data(), 16);
  device->WriteTexture(drawn_texture.Get(), drawn.data(), 8);
  device->WriteTexture(depth_texture.Get(), depth.data(), 4);
  const auto stencil_texture = device->Texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_UINT);
  device->WriteTexture(stencil_texture.Get(), std::vector<std::array<uint32_t, 2>>(gbuffer.size(), {0u, stencil}).data(), 8);
  device->Execute();
  gpu::Device::Set(&pass, "guides_camera", "g_inverse_view_projection",
                   std::array<float, 16>{1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f});
  gpu::Device::Set(&pass, "guides_camera", "g_camera_position", std::array<float, 3>{0.f, 10.f, 0.f});
  gpu::Device::Set(&pass, "guides_camera", "g_inverse_render_size", std::array<float, 2>{1.f / WIDTH, 1.f / HEIGHT});
  gpu::Device::Set(&pass, "guides_camera", "g_reflection_squared_lobe", squared ? 1u : 0u);
  if (layers != 0) gpu::Device::Set(&pass, "guides_camera", "g_late_layers", layers);
  const gpu::View colour = {.resource = nullptr, .format = DXGI_FORMAT_R8G8B8A8_UNORM};
  device->Bind(&pass, {{"gbuffer_normal", {.resource = gbuffer_texture.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                       {"t_material", {.resource = surface_texture.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT}},
                       {"t_drawn", {.resource = drawn_texture.Get(), .format = DXGI_FORMAT_R32G32_UINT}},
                       {"t_depth", {.resource = depth_texture.Get(), .format = DXGI_FORMAT_R32_FLOAT}},
                       {"game_stencil", {.resource = stencil_texture.Get(), .format = DXGI_FORMAT_R32G32_UINT}},
                       {"gbuffer_colour", colour},
                       {"gbuffer_material", colour},
                       {"roughness", {.resource = roughness.Get(), .format = DXGI_FORMAT_R16_UNORM}},
                       {"diffuse_albedo", {.resource = albedo.Get(), .format = DXGI_FORMAT_R8G8B8A8_UNORM}},
                       {"specular_albedo", {.resource = specular.Get(), .format = DXGI_FORMAT_R8G8B8A8_UNORM}},
                       {"normals", {.resource = normals.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT}}});
  device->Dispatch(&pass, WIDTH / 8, HEIGHT / 8, 1);
  device->Execute();
  const auto texels = device->ReadTexture<uint16_t>(roughness.Get());
  std::vector<double> guide(WIDTH);
  for (size_t x = 0; x < guide.size(); ++x) guide[x] = texels[x] / 65535.;
  return guide;
}

// The largest difference of `got` from `expected` (a NaN: 1e9), over the glosses.
template <typename Got, typename Wanted>
double Worst(size_t count, const Got& got, const Wanted& wanted) {
  double worst = 0.;
  for (size_t index = 0; index < count; ++index) {
    const double off = std::abs(double{got(index)} - wanted(index));
    worst = std::isnan(off) ? 1e9 : std::max(worst, off);
  }
  return worst;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  std::string root = argv[1];
  std::ranges::replace(root, '\\', '/');
  const std::string games = root + "/src/games/";
  const std::string shared = games + "twattila/";
  gpu::Device device(argv[2]);

  std::vector<float> glosses(WIDTH);
  for (uint32_t byte = 0; byte < BYTES; ++byte) glosses[byte] = static_cast<float>(byte) / 255.f;
  constexpr std::array<float, WIDTH - BYTES> OUTSIDE = {1.001f, 1.1f, 1.3f, 2.f, -0.001f, -0.1f, -1.f, -5.f};
  std::ranges::copy(OUTSIDE, glosses.begin() + BYTES);
  constexpr std::array<std::pair<uint32_t, double>, 8> PINS = {{{0, 1.}, {3, 0.8893}, {13, 0.7497}, {32, 0.6107}, {51, 0.5155}, {115, 0.2979}, {212, 0.0781}, {255, 0.}}};
  const auto expected = [&glosses](size_t index) { return Expected(std::clamp(double{glosses[index]}, 0., 1.)); };

  const auto pins = [&](const std::vector<Row>& rows, bool must_fail, const std::string& name) {
    double pin = 0.;
    for (const auto& [byte, roughness] : PINS) pin = std::max(pin, std::abs(rows[byte].function - roughness));
    const double formula = Worst(BYTES, [&](size_t index) { return rows[index].function; }, expected);
    const double outside = Worst(OUTSIDE.size(), [&](size_t index) { return rows[BYTES + index].function; }, [&](size_t index) { return expected(BYTES + index); });
    Check(pin <= 0.0005 && formula <= 2e-6 && outside <= 2e-6, must_fail,
          std::format("G1{}: the 8 pins {:.4f} off at most, all bytes {:.1e} off the formula, glosses out of range {:.4f}; byte 51: {:.4f}", name, pin, formula, outside, rows[51].function));
  };
  const auto one_number = [&](const std::vector<Row>& rows, bool must_fail, const std::string& name) {
    const auto function = [&](size_t index) { return double{rows[index].function}; };
    const double screen = Worst(WIDTH, [&](size_t index) { return rows[index].screen; }, function);
    const double armour = Worst(WIDTH, [&](size_t index) { return rows[index].armour; }, function);
    const double skin = Worst(WIDTH, [&](size_t index) { return rows[index].skin; }, function);
    const double water = Worst(WIDTH, [&](size_t index) { return rows[index].water; }, [](size_t) { return double{0.0300061f}; });
    const double legacy = Worst(WIDTH, [&](size_t index) { return std::max(std::abs(rows[index].floor - 0.7f), std::abs(rows[index].grass - 1.f)); }, [](size_t) { return 0.; });
    Check(std::max({screen, armour, skin, water, legacy}) <= 1e-6, must_fail,
          std::format("G2{}: screen-space reflections {:.1e}, a hit's armour {:.1e} and skin {:.1e} off GlossRoughness; water {:.1e} off its own, the floor and grass {:.1e} off 0.7 and 1; byte 51: {:.4f}, "
                      "{:.4f}, {:.4f}",
                      name, screen, armour, skin, water, legacy, rows[51].screen, rows[51].armour, rows[51].skin));
  };

  const Files shipped = {.specular = File(shared, "rr_specular.hlsli"), .screen = File(shared, "ssr_nvidia.hlsli"), .material = File(shared + "dlaa_helper/", "rt_material.hlsli")};
  const auto rows = Probe(&device, root, glosses, shipped);
  pins(rows, false, "");
  one_number(rows, false, "");
  one_number(Probe(&device, root, glosses,
                   {shipped.specular, File(shared, "ssr_nvidia.hlsli", "screen_decoded", "SSR_NVIDIA_WATER_ROUGHNESS : GlossRoughness(gloss);", "SSR_NVIDIA_WATER_ROUGHNESS : (1.f - gloss);"), shipped.material}),
             true, ", the wiring: the screen-space reflections alone keep 1 - the G-buffer's gloss");
  one_number(Probe(&device, root, glosses,
                   {shipped.specular, shipped.screen,
                    File(shared + "dlaa_helper/", "rt_material.hlsli", "grass_gloss", "  FireInputs unused = (FireInputs)0;  // no fire light from grass", "  decoded.gloss = 0.3f;  FireInputs unused = (FireInputs)0;  //")}),
             true, ", Remix's gloss 0.3 on grass");
  const std::string value = "const float value = saturate(gloss);";
  pins(Probe(&device, root, glosses, {File(shared, "rr_specular.hlsli", "decoded", value, value + " return 1.f - value;"), shipped.screen, shipped.material}), true, ", 1 - the G-buffer's gloss");
  pins(Probe(&device, root, glosses,
             {File(shared, "rr_specular.hlsli", "twice", value,
                   "const float once = saturate(gloss); const float value = (once <= 0.0031308f) ? (12.92f * once) : (1.055f * pow(once, 1.f / 2.4f) - 0.055f);"),
              shipped.screen, shipped.material}),
       true, ", encoded twice");
  pins(Probe(&device, root, glosses, {File(shared, "rr_specular.hlsli", "unbounded", value, "const float value = gloss;"), shipped.screen, shipped.material}), true, ", no saturate");

  const auto lobes = [&](const std::vector<Row>& rows, bool must_fail, const std::string& name) {
    const auto roughness = [&glosses](size_t index) { return double{glosses[index]}; };
    const double squared = Worst(BYTES, [&](size_t index) { return rows[index].squared_alpha; }, [&](size_t index) { return std::max(roughness(index) * roughness(index), MIRROR_ALPHA); });
    const double game = Worst(BYTES, [&](size_t index) { return rows[index].alpha; }, [&](size_t index) {
      const double gloss = std::max(1. - roughness(index), 0.25);
      return LEAST_LINEAR * LEAST_LINEAR / (gloss * gloss);
    });
    const double squared_mirrors = Worst(BYTES, [&](size_t index) { return rows[index].squared_mirror; }, [&](size_t index) { return (roughness(index) * roughness(index) < MIRROR_ALPHA) ? 1. : 0.; });
    const double mirrors = Worst(BYTES, [&](size_t index) { return rows[index].mirror; }, [&](size_t index) { return (roughness(index) < MIRROR) ? 1. : 0.; });
    Check(std::max(squared, game) <= 1e-6 && squared_mirrors == 0. && mirrors == 0., must_fail,
          std::format("G4{}: alpha {:.1e} off with Squared Lobe, {:.1e} without; the mirrors {} and {}", name, squared, game, (squared_mirrors == 0.) ? "right" : "WRONG", (mirrors == 0.) ? "right" : "WRONG"));
  };
  lobes(rows, false, "");
  lobes(Probe(&device, root, glosses, {File(shared, "rr_specular.hlsli", "wide", "MIRROR_ALPHA = 0.0016f;", "MIRROR_ALPHA = 0.0064f;"), shipped.screen, shipped.material}), true, ", Squared Lobe's limit back at 0.0064");
  lobes(Probe(&device, root, glosses, {File(shared, "rr_specular.hlsli", "scale", "LEAST_REFLECT_ALPHA = 0.0064f;", "LEAST_REFLECT_ALPHA = 0.0016f;"), shipped.screen, shipped.material}), true,
        ", the other lobe's scale lowered");
  lobes(Probe(&device, root, glosses, {File(shared, "rr_specular.hlsli", "one_limit", "(roughness * roughness < MIRROR_ALPHA)", "(roughness < MIRROR_ROUGHNESS)"), shipped.screen, shipped.material}), true,
        ", Squared Lobe's mirrors up to 0.05");

  // The guides' own roughness of a surface's: the lobe's linear roughness, 0 for a mirror.
  constexpr double STEP = 1.1 / 65535.;  // their 16 bits here
  const auto lobe = [](double roughness, bool squared) {
    if (squared) return (roughness * roughness < MIRROR_ALPHA) ? 0. : roughness;
    return (roughness < MIRROR) ? 0. : (LEAST_LINEAR / std::max(1. - roughness, 0.25));
  };
  struct Pass {
    const char* name;
    std::string path;
    std::vector<std::string> flags;
    bool plain = false;   // TW_RR_PLAIN_GLOSS
    bool packed = false;  // the roughness in 8 bits, to the power 1 / 2.2: the pass's own power of it is off by a few of these 16 bits
    bool faulty = false;
  };
  const std::array<Pass, 6> passes = {{{"Attila's guides", shared + "aa_rr_guides.cs_5_0.hlsl", {}},
                                       {"Attila's with the skin", shared + "aa_rr_guides_models.cs_5_0.hlsl", {}},
                                       {"the ropes' and nets'", shared + "aa_rr_surface_guides.cs_5_0.hlsl", {}, false, true},
                                       {"Thrones of Britannia's", games + "twthronesofbritannia/aa_rr_guides.cs_5_0.hlsl", {}},
                                       {"Warhammer III's", games + "twwarhammer3/aa_rr_guides.cs_5_0.hlsl", {}, true},
                                       {"the ropes' and nets', their mirrors up to 0.05",
                                        File(shared, "aa_rr_surface_guides.cs_5_0.hlsl", "ropes_limit", "ReflectGuideRoughness(game_roughness, g_reflection_squared_lobe != 0u)",
                                             "((game_roughness < MIRROR_ROUGHNESS) ? 0.f : sqrt(ReflectAlphaOf(game_roughness, g_reflection_squared_lobe != 0u)))"),
                                        {}, false, true, true}}};
  for (const Pass& pass : passes) {
    for (const bool squared : {true, false}) {
      if (pass.faulty && !squared) continue;  // the same there
      const auto guide = Guide(&device, pass.path, pass.flags, glosses, squared);
      const bool stored = squared && !pass.plain;
      const double off = Worst(WIDTH, [&](size_t index) { return guide[index]; }, [&](size_t index) {
        const double gloss = std::clamp(double{glosses[index]}, 0., 1.);
        const double plain = pass.packed ? std::pow(PackedRoughness(gloss) / 255., 2.2) : (1. - gloss);
        return lobe(stored ? Expected(1. - plain) : plain, squared);
      });
      Check(off <= (pass.packed ? 4. * STEP : STEP), pass.faulty,
            std::format("{} {} {} Squared Lobe: {:.1e} off {}; byte 51: {:.4f}", stored ? "G2" : "G3", pass.name, squared ? "with" : "without", off,
                        stored ? "GlossRoughness" : "the lobe of 1 - the G-buffer's gloss", guide[51]));
    }
  }

  // G5.
  constexpr uint32_t GAME_SHINE = 128;  // anti_aliasing.hpp GAME_SHINE
  const auto game_shine = [](double gloss, bool skin) {
    constexpr double HALF_DEGREE = 0.00872664619;
    const double t = 0.004 + (0.995899975 * gloss * gloss);
    const double log_q = std::log2(std::max(1. - (t * t), 0.001));
    const double b = (log_q * 0.346573591) + 4.54688501;
    const double sigma = HALF_DEGREE / (std::sqrt(2.) * std::sqrt(std::sqrt((b * b) - (log_q * 4.95061684)) - b));
    const double exponent = skin ? ((63. * gloss) + 1.6) : (1. / ((sigma * sigma) + (HALF_DEGREE * HALF_DEGREE / 3.)));
    return std::pow(2. / ((4. * exponent) + 2.), 0.25);
  };
  const auto shine = [&](const std::string& path, const std::vector<std::string>& flags, bool skin, bool must_fail, const std::string& name, bool packed = false) {
    const auto guide = Guide(&device, path, flags, glosses, false, GAME_SHINE, skin ? 3u : 1u);
    const auto off = [&](size_t index) { return std::abs(guide[index] - game_shine(packed ? (1. - std::pow(PackedRoughness(glosses[index]) / 255., 2.2)) : double{glosses[index]}, skin)); };
    const double low = Worst(230, off, [](size_t) { return 0.; });
    const double high = Worst(BYTES - 230, [&](size_t index) { return off(230 + index); }, [](size_t) { return 0.; });
    Check(low <= (skin ? 0. : 0.001) + STEP && high <= (skin ? 0. : 0.007) + STEP, must_fail,
          std::format("G5{} {}: {:.1e} off the game's own highlight under byte 230, {:.1e} above; byte 0, 26, 128: {:.4f}, {:.4f}, {:.4f}", name, skin ? "skin" : "the rest", low, high, guide[0],
                      guide[26], guide[128]));
  };
  const std::string models = shared + "aa_rr_guides_models.cs_5_0.hlsl";
  const std::string solid = shared + "aa_rr_surface_guides.cs_5_0.hlsl";
  const std::vector<std::string> as_models = {"-D", "TW_RR_MODELS", "-D", "TW_RR_GAME_SHINE"};
  const std::string told = "linear_roughness = GameShineRoughness(normal.a, skin);";
  shine(models, {}, false, false, "");
  shine(models, {}, true, false, "");
  // What lights itself in its own draw, its roughness in 8 bits: judged against the gloss it stands for.
  shine(solid, {}, false, false, ", the ropes' and nets',", true);
  shine(File(shared, "aa_rr_surface_guides.cs_5_0.hlsl", "solid_shine_unread", "(g_late_layers & GAME_SHINE) != 0u", "false"), {}, false, true, ", the ropes' and nets', the bit not read,", true);
  shine(File(shared, "aa_rr_guides.cs_5_0.hlsl", "shine_stop", told, "linear_roughness = GameShineRoughness(max(normal.a, 0.25f), skin);"), as_models, false, true,
        ", stopped at gloss 0.25 as the reflections' rays,");
  shine(File(shared, "aa_rr_guides.cs_5_0.hlsl", "shine_skin", told, "linear_roughness = GameShineRoughness(normal.a, false);"), as_models, true, true, ", skin as every other surface,");
  shine(File(shared, "aa_rr_guides.cs_5_0.hlsl", "shine_unread", "(g_late_layers & GAME_SHINE) != 0u", "false"), as_models, false, true, ", the bit not read,");
  std::printf("%s: %d failed\n", failures == 0 ? "ALL PASS" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
