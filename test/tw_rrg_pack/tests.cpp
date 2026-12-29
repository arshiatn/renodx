/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
// AMD FSR Ray Regeneration's passes of ours (dlaa_helper/rt_rrg_pack.hlsl, rt_rrg_finish.hlsl, rt_rrg_check.hlsl; R-2413) on
// the card, against AMD's own packing and unpacking (amd_reference.hlsl, DenoisingPrepare.cs.hlsl from the kit). No AMD card
// is needed: AMD's denoiser is not loaded. Rows (a group each, `groups` picks some):
// bindings: the registers rt_rrg_constants.h promises the host; no finite test on a result a compiler may take for a number.
// normals: every code, the axes, random ones: AMD's encoder's bits; AMD's decoder back.
// guides: roughness (G-buffer's and lobes'), albedos. shine: the shine colour's noise. signals: distances, light, occlusion. extremes: bad values in each input.
// scene: depth, motion, AMD's position from the host's matrices, last frame's depth, the jitter; the host's own faults must
// fail there (CONTROL lines); AMD's view along -z; small: its short form, the mutants'. campaign: the same picture in units of 25 m. smoke, reflect, finish, check: their rows' names.
// material (R-2757): a reflections' light with its material: divided in the pack by the stored specular albedo, at least 0.01, multiplied
// by the same in the finish (its alpha 2), so what went in comes out; water (the F0's alpha 1), a mark of 1 and no flag: untouched.
// mutants: planted faults in the shaders, each caught by the row it names. recording <file>: scene's rows on a recorded frame (recording.py writes the file).
// usage: tests.exe <repository> <dxc folder> <AMD's shader folder> [groups, comma separated | all] [recording file]...
// Exit code 1: a row failed ("FAIL <row>: ...").
#include <cstdarg>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <tuple>

#include "./card.hpp"
#include "./scene.hpp"

#include "../../src/games/twattila/dlaa_helper/rt_rrg_constants.h"

#pragma warning(push)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#include <PackedData.h>
#pragma clang diagnostic pop
#pragma warning(pop)

using namespace tw_rrg;
using namespace twattila::dlaa_helper;

namespace {

constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
constexpr float ENDLESS = std::numeric_limits<float>::infinity();
constexpr std::array<const char*, 4> PLACES = {"TRACE", "BOUNCE", "REFLECT", "TORCHES"};
constexpr size_t TRACE = 0;
constexpr size_t BOUNCE = 1;
constexpr size_t REFLECT = 2;
constexpr size_t TORCHES = 3;
constexpr std::array<uint32_t, 4> SIGNALS = {RRG_SIGNAL_DOMINANT_LIGHT | RRG_SIGNAL_AMBIENT_OCCLUSION, RRG_SIGNAL_INDIRECT_DIFFUSE,
                                             RRG_SIGNAL_INDIRECT_SPECULAR | RRG_SIGNAL_SPECULAR_OCCLUSION,
                                             RRG_SIGNAL_DIRECT_DIFFUSE | RRG_SIGNAL_DIRECT_SPECULAR};

int failures = 0;
bool quiet = false;  // a mutant's run: its failed rows are kept, not printed
std::set<std::string> failed_rows;

void Row(bool passed, const char* row, const char* format, ...) {
  std::array<char, 512> text = {};
  va_list values;
  va_start(values, format);
  std::vsnprintf(text.data(), text.size(), format, values);
  va_end(values);
  if (quiet) {
    if (!passed) failed_rows.insert(row);
    return;
  }
  std::printf("%s %s: %s\n", passed ? "ok  " : "FAIL", row, text.data());
  if (!passed) ++failures;
}

// A fault of the host's, made on purpose: its row must see it.
void Control(bool seen, const char* row, const char* fault) {
  if (quiet) return;
  std::printf("%s %s: CONTROL %s %s\n", seen ? "ok  " : "FAIL", row, fault, seen ? "is seen" : "passes");
  if (!seen) ++failures;
}

double Quantile(std::vector<double> values, double share) {
  if (values.empty()) return NOT_A_NUMBER;
  const auto at = values.begin() + static_cast<ptrdiff_t>(std::min<double>(share * static_cast<double>(values.size()), static_cast<double>(values.size() - 1)));
  std::nth_element(values.begin(), at, values.end());
  return *at;
}

struct Settings {
  std::array<uint32_t, 12> words = {};
};

// A pack's inputs, four floats a texel whatever the register reads. The first two at render pixels, the signals at the grid.
struct Inputs {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t scale = 1;
  std::vector<Float4> positions;
  Float4 camera = {};
  std::vector<Float4> normals;
  std::vector<Float4> roughness;
  std::vector<Float4> diffuse;
  std::vector<Float4> specular;
  std::vector<Float4> motion;
  std::vector<Float4> first;
  std::vector<Float4> second;
  std::vector<Float4> f0;  // at render pixels; empty: not bound

  uint32_t GridWidth() const { return (width + scale - 1) / scale; }
  uint32_t GridHeight() const { return (height + scale - 1) / scale; }
  size_t Pixels() const { return static_cast<size_t>(width) * height; }
  size_t Texels() const { return static_cast<size_t>(GridWidth()) * GridHeight(); }
};

struct Packed {
  uint32_t width = 0;
  uint32_t height = 0;
  std::array<Texture, 7> textures;  // u0 to u6
  std::vector<float> depth;
  std::vector<Half4> motion;
  std::vector<uint32_t> normals;
  std::vector<uint32_t> specular;
  std::vector<uint32_t> diffuse;
  std::vector<uint16_t> sun;
  std::vector<Half4> light;
  std::vector<uint8_t> open;
  std::vector<Half4> second_light;
};

// rt_scene.hlsli's Random once more: pcg4d of (x, y, frame, dimension), its lane .y.
float Random(uint32_t x, uint32_t y, uint32_t frame, uint32_t dimension) {
  std::array<uint32_t, 4> v = {x, y, frame, dimension};
  for (uint32_t& lane : v) lane = lane * 1664525u + 1013904223u;
  const auto mix = [&] {
    v[0] += v[1] * v[3];
    v[1] += v[2] * v[0];
    v[2] += v[0] * v[1];
    v[3] += v[1] * v[2];
  };
  mix();
  for (uint32_t& lane : v) lane ^= lane >> 16;
  mix();
  return static_cast<float>(v[1] >> 8) * (1.f / 16777216.f);
}

Inputs Flat(uint32_t width, uint32_t height, uint32_t scale = 1) {
  Inputs inputs = {.width = width, .height = height, .scale = scale};
  inputs.positions.assign(inputs.Pixels(), {0.f, 0.f, 10.f, 10.f});
  // A wall 10 units before the camera at the origin, looking along z.
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      const float px = ((static_cast<float>(x) + 0.5f) / static_cast<float>(width) * 2.f - 1.f) * 10.f;
      const float py = (1.f - (static_cast<float>(y) + 0.5f) / static_cast<float>(height) * 2.f) * 10.f;
      inputs.positions[(static_cast<size_t>(y) * width) + x] = {px, py, 10.f, std::sqrt((px * px) + (py * py) + 100.f)};
    }
  }
  inputs.normals.assign(inputs.Pixels(), {0.f, 0.f, -1.f, 0.f});
  inputs.roughness.assign(inputs.Pixels(), {0.5f});
  inputs.diffuse.assign(inputs.Pixels(), {0.4f, 0.5f, 0.6f, 1.f});
  inputs.specular.assign(inputs.Pixels(), {0.04f, 0.05f, 0.06f, 1.f});
  inputs.motion.assign(inputs.Pixels(), {});
  inputs.first.assign(inputs.Texels(), {1.f, 0.f, 0.f, 0.f});
  inputs.second.assign(inputs.Texels(), {1.f, 0.f, 0.f, 0.f});
  return inputs;
}

RrgConstants FlatConstants(const Inputs& inputs, size_t place) {
  RrgConstants constants = {};
  const Registers rows = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.0001f, -0.50005f}, {0.f, 0.f, 1.f, 0.f}}};
  for (size_t row = 0; row < 4; ++row) {
    constants.view_projection[row] = rows[row];
    constants.previous_view_projection[row] = rows[row];
  }
  constants.size = {inputs.GridWidth(), inputs.GridHeight()};
  constants.render_size = {inputs.width, inputs.height};
  constants.scale = inputs.scale;
  constants.flags = RRG_LAST_CAMERA | RRG_GUIDES;
  constants.metres_per_unit = 1.f;
  constants.first_range = 100.f;
  constants.signals = SIGNALS[place];
  return constants;
}

class Suite {
 public:
  Suite(std::string repository, std::string amd) : repository_(std::move(repository)), amd_(std::move(amd)) {}

  bool Open(const std::string& dxc) {
    if (!card.Open(dxc)) return false;
    const std::string helper = Helper();
    const std::string reference = repository_ + "\\test\\tw_rrg_pack\\amd_reference.hlsl";
    for (size_t place = 0; place < PLACES.size(); ++place) {
      const std::string define = std::string("RRG_") + PLACES[place];
      pack[place] = card.Compile(helper + "rt_rrg_pack.hlsl", {define});
      finish[place] = card.Compile(helper + "rt_rrg_finish.hlsl", {define});
      if (pack[place].code == nullptr || finish[place].code == nullptr) return false;
    }
    check = card.Compile(helper + "rt_rrg_check.hlsl", {});
    amd_light = card.Compile(reference, {"AMD_PACK"}, amd_);
    amd_sun = card.Compile(reference, {"AMD_PACK", "AMD_SUN"}, amd_);
    amd_decode = card.Compile(reference, {"AMD_DECODE"}, amd_);
    amd_prepare = card.Compile(amd_ + "\\DenoisingPrepare.cs.hlsl", {}, amd_, "Main");
    return check.code != nullptr && amd_light.code != nullptr && amd_sun.code != nullptr && amd_decode.code != nullptr && amd_prepare.code != nullptr;
  }

  // One changed shader in place of its builds (`places`; none: the check's), until Restore. False: `before` is not there
  // once, or it does not compile.
  bool Plant(const std::string& file, const std::vector<size_t>& places, const std::string& before, const std::string& after) {
    planted_ = {pack, finish, check};
    const auto text_of = [&](const std::string& name) {
      std::ifstream stream(Helper() + name, std::ios::binary);
      std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
      std::erase(text, '\r');
      return text;
    };
    const auto changed = [](std::string text, const std::string& from, const std::string& to) {
      const size_t at = text.find(from);
      if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) return std::string();
      return text.replace(at, from.size(), to);
    };
    const std::string mutant = changed(text_of(file), before, after);
    if (mutant.empty()) return false;
    const bool shared = file == "rt_rrg.hlsli";
    const std::string shader = shared ? "rt_rrg_pack.hlsl" : file;
    const std::string text = shared ? changed(text_of(shader), "#include \"./rt_rrg.hlsli\"\n", mutant) : mutant;
    if (places.empty()) check = card.Compile(Helper() + shader, {}, "", "main", &text);
    std::array<Shader, 4>& builds = (shader == "rt_rrg_finish.hlsl") ? finish : pack;
    for (const size_t place : places) {
      builds[place] = card.Compile(Helper() + shader, {std::string("RRG_") + PLACES[place]}, "", "main", &text);
      if (builds[place].code == nullptr) return false;
    }
    return check.code != nullptr;
  }
  void Restore() { std::tie(pack, finish, check) = planted_; }

  // `shader`: a pack of ours or AMD's; `place` says the signals' formats.
  Packed Pack(const Shader& shader, size_t place, const Inputs& inputs, const RrgConstants& constants) {
    Packed out = {.width = inputs.GridWidth(), .height = inputs.GridHeight()};
    const auto plane = [&](const std::vector<Float4>& texels, uint32_t width, uint32_t height) { return card.Make(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT, texels.data()); };
    std::vector<Float4> sun(16);
    sun[0] = {0.f, 1.f, 0.f, 1.f};
    sun[1] = inputs.camera;
    const Texture positions = plane(inputs.positions, inputs.width, inputs.height);
    const Texture sun_texture = plane(sun, 16, 1);
    const Texture normals = plane(inputs.normals, inputs.width, inputs.height);
    const Texture roughness = plane(inputs.roughness, inputs.width, inputs.height);
    const Texture diffuse = plane(inputs.diffuse, inputs.width, inputs.height);
    const Texture specular = plane(inputs.specular, inputs.width, inputs.height);
    const Texture motion = plane(inputs.motion, inputs.width, inputs.height);
    const Texture first = plane(inputs.first, out.width, out.height);
    const Texture second = plane(inputs.second, out.width, out.height);
    // The sample's random number, ours: DIM_RRG_ALBEDO.
    std::vector<Float4> rolls(inputs.Texels());
    for (size_t index = 0; index < rolls.size(); ++index) {
      rolls[index][0] = Random(static_cast<uint32_t>(index % out.width), static_cast<uint32_t>(index / out.width), constants.frame, 62u << 12);
    }
    const Texture roll = plane(rolls, out.width, out.height);
    const Texture f0 = inputs.f0.empty() ? Texture{} : plane(inputs.f0, inputs.width, inputs.height);
    // The formats the host gives (denoiserconfig.json's).
    const std::array<DXGI_FORMAT, 7> formats = {DXGI_FORMAT_R32_FLOAT,
                                                DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                DXGI_FORMAT_R10G10B10A2_UNORM,
                                                DXGI_FORMAT_R10G10B10A2_UNORM,
                                                DXGI_FORMAT_R10G10B10A2_UNORM,
                                                (place == TRACE) ? DXGI_FORMAT_R16_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                (place == TORCHES) ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8_UNORM};
    Bindings bindings = {{"t1", &positions}, {"t2", &sun_texture}, {"t40", &normals}, {"t41", &roughness}, {"t42", &diffuse}, {"t43", &specular}, {"t44", &motion}, {"t45", &first}, {"t46", &second}, {"t49", &roll}};
    if (!inputs.f0.empty()) bindings["t47"] = &f0;
    for (size_t index = 0; index < out.textures.size(); ++index) {
      out.textures[index] = card.Make(out.width, out.height, formats[index]);
      if (index == 6 && place == BOUNCE) continue;
      bindings["u" + std::to_string(index)] = &out.textures[index];
    }
    Settings settings;
    settings.words[0] = constants.frame;
    settings.words[4] = inputs.width;
    settings.words[5] = inputs.height;
    card.Run(shader, settings, constants, bindings, (out.width + 7) / 8, (out.height + 7) / 8);
    out.depth = card.Read<float>(out.textures[0]);
    out.motion = card.Read<Half4>(out.textures[1]);
    out.normals = card.Read<uint32_t>(out.textures[2]);
    out.specular = card.Read<uint32_t>(out.textures[3]);
    out.diffuse = card.Read<uint32_t>(out.textures[4]);
    if (place == TRACE) {
      out.sun = card.Read<uint16_t>(out.textures[5]);
    } else {
      out.light = card.Read<Half4>(out.textures[5]);
    }
    if (place == TORCHES) {
      out.second_light = card.Read<Half4>(out.textures[6]);
    } else if (place != BOUNCE) {
      out.open = card.Read<uint8_t>(out.textures[6]);
    }
    return out;
  }

  struct Decoded {
    std::vector<Float4> normal_roughness;
    std::vector<Float4> specular_material;
    std::vector<Float4> diffuse;
  };
  Decoded Decode(const Packed& packed) {
    std::array<Texture, 3> out;
    for (Texture& texture : out) texture = card.Make(packed.width, packed.height, DXGI_FORMAT_R32G32B32A32_FLOAT);
    card.Run(amd_decode, Settings{}, RrgConstants{}, {{"t40", packed.textures.data() + 2}, {"t41", packed.textures.data() + 3}, {"t42", packed.textures.data() + 4}, {"u0", out.data()}, {"u1", out.data() + 1}, {"u2", out.data() + 2}},
             (packed.width + 7) / 8, (packed.height + 7) / 8);
    return {card.Read<Float4>(out[0]), card.Read<Float4>(out[1]), card.Read<Float4>(out[2])};
  }

  Card card;
  std::array<Shader, 4> pack;
  std::array<Shader, 4> finish;
  Shader check;
  Shader amd_light;
  Shader amd_sun;
  Shader amd_decode;
  Shader amd_prepare;

 private:
  std::string Helper() const { return repository_ + "\\src\\games\\twattila\\dlaa_helper\\"; }

  std::string repository_;
  std::string amd_;
  std::tuple<std::array<Shader, 4>, std::array<Shader, 4>, Shader> planted_;
};

// A normal's ten-bit codes: D3D lets a card store a value up to 0.6 of a code off, not 0.5 (11.3 spec 3.2.3.6), and AMD's
// decoder then gives it back this many degrees off (0.2371 at 0.5, over 4e7 random ones).
constexpr double NORMAL_CODES = 0.6;
constexpr double NORMAL_DEGREES = 0.2371 * NORMAL_CODES / 0.5;

double AngleOf(const Float4& a, const Vec3& b) {
  const Vec3 unit = Unit({a[0], a[1], a[2]});
  return std::atan2(Length(Cross(unit, Unit(b))), Dot(unit, Unit(b))) * 180.0 / 3.14159265358979;
}

void TestBindings(Suite& suite) {
  std::set<std::string> promised = {"b0", "b7", "t1", "t2", "t48"};
  for (int index = 0; index < 8; ++index) {
    promised.insert("t" + std::to_string(40 + index));
    promised.insert("u" + std::to_string(index));
  }
  std::vector<const Shader*> all = {&suite.check};
  for (size_t place = 0; place < PLACES.size(); ++place) all.insert(all.end(), {&suite.pack[place], &suite.finish[place]});
  for (const Shader* shader : all) {
    std::string strange;
    for (const std::string& bound : shader->registers) {
      if (!promised.contains(bound.substr(0, bound.find(' ')))) strange += bound + "; ";
    }
    Row(strange.empty(), "bindings", "%s: %zu registers, %s", shader->name.c_str(), shader->registers.size(), strange.empty() ? "all promised" : strange.c_str());
    // Each value a finite test reads, and what it was made of through phis and selects: no operation a compiler may take
    // for finite (`fast`), or the test could be dropped.
    std::map<std::string, std::string> made;
    std::vector<std::string> tested;
    std::istringstream lines(shader->listing);
    for (std::string line; std::getline(lines, line);) {
      const size_t equals = line.find(" = ");
      const size_t start = line.find('%');
      if (equals == std::string::npos || start == std::string::npos || start > equals) continue;
      made[line.substr(start, equals - start)] = line.substr(equals + 3);
      if (line.find("isSpecialFloat") == std::string::npos) continue;
      const size_t value = line.find("float %");
      if (value != std::string::npos) tested.push_back(line.substr(value + 6, line.find(')', value) - value - 6));
    }
    std::set<std::string> seen;
    int fast = 0;
    const std::function<void(const std::string&)> walk = [&](const std::string& name) {
      if (!seen.insert(name).second) return;
      const std::string& text = made[name];
      if (text.find(" fast ") != std::string::npos) ++fast;
      if (!text.starts_with("phi") && !text.starts_with("select")) return;
      for (size_t at = text.find('%'); at != std::string::npos; at = text.find('%', at + 1)) walk(text.substr(at, text.find_first_of(",] )", at) - at));
    };
    for (const std::string& name : tested) walk(name);
    Row(fast == 0 && !tested.empty(), "finite tests", "%s: %zu, %d of them on a result a compiler may take for finite", shader->name.c_str(), tested.size(), fast);
  }
}

void TestNormals(Suite& suite) {
  std::mt19937 random(5);
  std::normal_distribution<float> gauss;
  for (int part = 0; part < 2; ++part) {
    Inputs inputs = Flat(1024, 1024);
    size_t index = 0;
    if (part == 0) {
      for (Float4& normal : inputs.normals) {
        const double u = static_cast<double>(index % 1024) / 1023.0 * 2.0 - 1.0;
        const double v = static_cast<double>(index / 1024) / 1023.0 * 2.0 - 1.0;
        Vec3 n = {u, v, 1.0 - std::abs(u) - std::abs(v)};
        const double t = std::max(-n[2], 0.0);
        n[0] += (n[0] >= 0.0) ? -t : t;
        n[1] += (n[1] >= 0.0) ? -t : t;
        n = Unit(n);
        normal = {static_cast<float>(n[0]), static_cast<float>(n[1]), static_cast<float>(n[2]), 0.f};
        ++index;
      }
    } else {
      for (int code = 0; code < 27; ++code) {
        if (code != 13) inputs.normals[index++] = {static_cast<float>(code % 3 - 1), static_cast<float>(code / 3 % 3 - 1), static_cast<float>(code / 9 - 1), 0.f};
      }
      for (; index < inputs.normals.size(); ++index) inputs.normals[index] = {gauss(random), gauss(random), gauss(random), 0.f};
      for (Float4& normal : inputs.normals) {
        if (normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2] < 0.6f) normal = {normal[0] * 100.f, normal[1] * 100.f, normal[2] * 100.f, 0.f};
      }
    }
    RrgConstants constants = FlatConstants(inputs, BOUNCE);
    constants.flags |= RRG_LOBE_GUIDE;  // the guide holds linear roughness, as AMD's sample's
    const Packed ours = suite.Pack(suite.pack[BOUNCE], BOUNCE, inputs, constants);
    const Packed amds = suite.Pack(suite.amd_light, BOUNCE, inputs, constants);
    size_t different = 0;
    for (size_t texel = 0; texel < ours.normals.size(); ++texel) different += (ours.normals[texel] != amds.normals[texel]) ? 1 : 0;
    const Suite::Decoded decoded = suite.Decode(ours);
    double worst = 0.0;
    double worst_code = 0.0;
    for (size_t texel = 0; texel < ours.normals.size(); ++texel) {
      const Float4& held = inputs.normals[texel];
      const double sum = std::abs(static_cast<double>(held[0])) + std::abs(static_cast<double>(held[1])) + std::abs(static_cast<double>(held[2]));
      std::array<double, 2> flat = {held[0] / sum, held[1] / sum};
      if (held[2] < 0.f) flat = {(1.0 - std::abs(flat[1])) * ((flat[0] > 0.0) ? 1.0 : -1.0), (1.0 - std::abs(flat[0])) * ((flat[1] > 0.0) ? 1.0 : -1.0)};
      for (size_t k = 0; k < 2; ++k) worst_code = std::max(worst_code, std::abs(static_cast<double>((ours.normals[texel] >> (10 * k)) & 1023u) - (flat[k] * 0.5 + 0.5) * 1023.0));
      const double angle = AngleOf(decoded.normal_roughness[texel], {inputs.normals[texel][0], inputs.normals[texel][1], inputs.normals[texel][2]});
      worst = (angle <= worst) ? worst : angle;  // a NaN stays
    }
    Row(different == 0, "normals", "%s: %zu of %zu differ from AMD's encoder", (part == 0) ? "every code" : "axes, diagonals, random", different, ours.normals.size());
    Row(worst <= NORMAL_DEGREES && worst_code <= NORMAL_CODES, "normals", "%s: at most %.4f codes off, AMD's decoder %.4f degrees", (part == 0) ? "every code" : "axes, diagonals, random", worst_code, worst);
  }
}

void TestGuides(Suite& suite) {
  std::mt19937 random(6);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  Inputs inputs = Flat(512, 512);
  for (size_t index = 0; index < inputs.Pixels(); ++index) {
    inputs.roughness[index] = {(index < 4096) ? (static_cast<float>(index) / 4095.f) : ((index < 4352) ? (static_cast<float>(index - 4096) / 255.f) : uniform(random))};
    for (size_t k = 0; k < 3; ++k) {
      inputs.diffuse[index][k] = (index % 7 == 0) ? (uniform(random) * 0.01f) : uniform(random);
      inputs.specular[index][k] = (index % 5 == 0) ? (uniform(random) * 0.05f) : uniform(random);
    }
  }
  for (size_t place = 0; place < PLACES.size(); ++place) {
    for (uint32_t kind = 0; kind < 4; ++kind) {
      const bool lobe_guide = (kind & 1u) != 0;
      const bool squared = (kind & 2u) != 0;
      RrgConstants constants = FlatConstants(inputs, place);
      constants.flags |= (lobe_guide ? RRG_LOBE_GUIDE : 0u) | (squared ? RRG_SQUARED_LOBE : 0u);
      constants.frame = 1234;
      const Packed ours = suite.Pack(suite.pack[place], place, inputs, constants);
      // The formulas of rr_specular.hlsli once more, in double.
      double worst = 0.0;
      for (size_t index = 0; index < inputs.Pixels(); ++index) {
        const double guide = inputs.roughness[index][0];
        double roughness = guide;
        if (lobe_guide && (place == TRACE || place == BOUNCE)) {
          roughness = std::max(guide, squared ? 0.04 : 0.08);
        } else {
          if (lobe_guide && !squared && guide >= 0.08) roughness = std::max(1.0 - 0.08 / guide, 0.05);
          roughness = squared ? std::max(roughness, 0.04) : (0.08 / std::max(1.0 - roughness, 0.25));
        }
        worst = std::max(worst, std::abs(static_cast<double>((ours.normals[index] >> 20) & 1023u) - roughness * 1023.0));
      }
      Row(worst <= 0.6, "roughness", "%s, %s, %s lobe: at most %.3f codes off", PLACES[place], lobe_guide ? "lobe guide" : "G-buffer guide", squared ? "squared" : "default", worst);
      // The lobe guide holds linear roughness, as the sample's. The sample has no second light in the occlusion's format.
      if (kind != 1 || place == TORCHES) continue;
      const Packed amds = suite.Pack((place == TRACE) ? suite.amd_sun : suite.amd_light, place, inputs, constants);
      size_t specular = 0;
      size_t diffuse = 0;
      size_t rough = 0;
      for (size_t index = 0; index < inputs.Pixels(); ++index) {
        if (place == REFLECT) {
          // Rounded by the pass, as its light is divided by it: the nearest of the 10 bits' steps, where the card may take the one beside it.
          for (size_t k = 0; k < 3; ++k) {
            const double steps = std::sqrt(static_cast<double>(inputs.specular[index][k])) * 1023.0;
            specular += (std::abs(static_cast<double>((ours.specular[index] >> (10 * k)) & 1023u) - steps) > 0.501) ? 1 : 0;
          }
        } else {
          specular += (ours.specular[index] != amds.specular[index]) ? 1 : 0;
        }
        diffuse += (ours.diffuse[index] != amds.diffuse[index]) ? 1 : 0;
        rough += (inputs.roughness[index][0] >= 0.081f && ours.normals[index] != amds.normals[index]) ? 1 : 0;  // the lobes' least: 0.08
      }
      Row(specular == 0, "specular albedo", (place == REFLECT) ? "%s: %zu channels not the nearest step" : "%s: %zu texels differ from the sample's", PLACES[place], specular);
      Row(diffuse == 0, "diffuse albedo", "%s: %zu texels differ from the sample's", PLACES[place], diffuse);
      if (place == TRACE || place == BOUNCE) Row(rough == 0, "roughness", "%s: %zu texels differ from the sample's", PLACES[place], rough);
      const Suite::Decoded decoded = suite.Decode(ours);
      double albedo_error = 0.0;
      double shine_error = 0.0;
      for (size_t index = 0; index < inputs.Pixels(); ++index) {
        for (size_t k = 0; k < 3; ++k) {
          albedo_error = std::max(albedo_error, std::abs(static_cast<double>(decoded.diffuse[index][k]) - inputs.diffuse[index][k]));
          shine_error = std::max(shine_error, std::abs(static_cast<double>(decoded.specular_material[index][k]) - inputs.specular[index][k]));
        }
      }
      // sqrt in 1023 steps, squared again: 2 x sqrt x half a step, at most 1 / 1023; the shine colour's noise adds up to 1 / 1024.
      Row(albedo_error <= 1.2 / 1023.0 && shine_error <= 1.2 / 1023.0 + ((place == REFLECT) ? 0.0 : 1.0 / 1024.0), "specular albedo",
          "%s: AMD's Square gives the matte colour back within %.5f, the shine colour within %.5f", PLACES[place], albedo_error, shine_error);
    }
  }
}

// The shine colour's noise: 64 colours, each on 4,096 pixels, come back on the average where the steps alone are up to .00096 off,
// and two frames differ. The reflections, whose light is divided by the stored steps, have none.
void TestShineNoise(Suite& suite) {
  Inputs inputs = Flat(512, 512);
  const auto colour = [](size_t index) { return 0.01f + (0.98f * static_cast<float>((index / 512 / 64 * 8) + (index % 512 / 64)) / 63.f); };
  for (size_t index = 0; index < inputs.Pixels(); ++index) inputs.specular[index] = {colour(index), colour(index), colour(index), 0.f};
  for (size_t place = 0; place < PLACES.size(); ++place) {
    RrgConstants constants = FlatConstants(inputs, place);
    constants.frame = 77;
    const Packed first = suite.Pack(suite.pack[place], place, inputs, constants);
    constants.frame = 78;
    const Packed second = suite.Pack(suite.pack[place], place, inputs, constants);
    std::array<double, 64> sums = {};
    size_t changed = 0;
    size_t torn = 0;
    for (size_t index = 0; index < inputs.Pixels(); ++index) {
      const double root = static_cast<double>(first.specular[index] & 1023u) / 1023.0;
      sums[(index / 512 / 64 * 8) + (index % 512 / 64)] += root * root / 4096.0;
      changed += (first.specular[index] != second.specular[index]) ? 1 : 0;
      torn += ((first.specular[index] & 1023u) != ((first.specular[index] >> 10) & 1023u)) ? 1 : 0;
    }
    double worst = 0.0;
    for (size_t index = 0; index < sums.size(); ++index) worst = std::max(worst, std::abs(sums[index] - (0.01 + (0.98 * static_cast<double>(index) / 63.0))));
    if (place == REFLECT) {
      Row(changed == 0, "shine noise", "%s: %zu texels of two frames differ", PLACES[place], changed);
      continue;
    }
    Row(worst <= 0.0002, "shine noise", "%s: the mean of 4,096 pixels at most %.6f off its colour", PLACES[place], worst);
    Row(torn == 0 && changed > inputs.Pixels() / 4, "shine noise", "%s: %zu of %zu texels differ between two frames, grey stays grey but on %zu", PLACES[place], changed, inputs.Pixels(), torn);
  }
}

void TestSignals(Suite& suite) {
  std::mt19937 random(7);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  Inputs inputs = Flat(512, 512);
  // The same distances and shares as AMD's sample would send: equal bits.
  for (size_t index = 0; index < inputs.Texels(); ++index) {
    inputs.second[index] = {(index < 256) ? (static_cast<float>(index) / 255.f) : uniform(random)};
    inputs.first[index] = {0.f, (index % 9 == 0) ? 0.f : std::exp2(uniform(random) * 17.f - 7.f), 0.f, 0.f};  // blocked rays, up to 1024 m
  }
  RrgConstants constants = FlatConstants(inputs, TRACE);
  {
    const Packed ours = suite.Pack(suite.pack[TRACE], TRACE, inputs, constants);
    const Packed amds = suite.Pack(suite.amd_sun, TRACE, inputs, constants);
    Row(ours.sun == amds.sun, "sun distance", "blocked rays' distances have the sample's bits");
    Row(ours.open == amds.open, "ambient", "the occlusion has the sample's bits");
  }
  // A ray that met nothing (share 1, distance 0): AMD's 65504. One turned away or blocked at the surface: 0.
  for (size_t index = 0; index < inputs.Texels(); ++index) inputs.first[index] = {(index % 2 == 0) ? 1.f : 0.f, 0.f};
  {
    const Packed ours = suite.Pack(suite.pack[TRACE], TRACE, inputs, constants);
    size_t wrong = 0;
    for (size_t index = 0; index < inputs.Texels(); ++index) wrong += (FromHalf(ours.sun[index]) != ((index % 2 == 0) ? 65504.f : 0.f)) ? 1 : 0;
    Row(wrong == 0, "sun distance", "open 65504, turned away 0: %zu texels wrong", wrong);
  }
  // The Light Bounce: a stored mean of the rays' reach is a miss, one a hundredth nearer a hit; metres on the campaign map.
  for (const float metres : {1.f, 25.f}) {
    for (const float range : {100.f, 40.f, 33.3f}) {
      Inputs bounce = Flat(256, 256);
      RrgConstants bounce_constants = FlatConstants(bounce, BOUNCE);
      bounce_constants.metres_per_unit = metres;
      bounce_constants.first_range = range;
      const float step = static_cast<float>(HalfStep(range));
      for (size_t index = 0; index < bounce.Texels(); ++index) {
        const float stored = (index % 4 == 0)   ? (std::floor(range / step) * step)  // the range in R16F, cut or rounded up
                             : (index % 4 == 1) ? (std::ceil(range / step) * step)
                             : (index % 4 == 2) ? (range * 0.99f)
                                                : (uniform(random) * range * 0.98f);
        bounce.first[index] = {uniform(random), uniform(random) * 100.f, uniform(random) * 60000.f, 7.f};
        bounce.second[index] = {stored};
      }
      const Packed ours = suite.Pack(suite.pack[BOUNCE], BOUNCE, bounce, bounce_constants);
      size_t miss_wrong = 0;
      size_t hit_wrong = 0;
      size_t light_wrong = 0;
      for (size_t index = 0; index < bounce.Texels(); ++index) {
        const float got = FromHalf(ours.light[index][3]);
        if (index % 4 < 2) {
          miss_wrong += (got != 65504.f) ? 1 : 0;
        } else {
          const double wanted = static_cast<double>(bounce.second[index][0]) * metres;
          hit_wrong += (std::abs(got - wanted) > HalfStep(wanted)) ? 1 : 0;
        }
        for (size_t k = 0; k < 3; ++k) light_wrong += (std::abs(FromHalf(ours.light[index][k]) - bounce.first[index][k]) > HalfStep(bounce.first[index][k])) ? 1 : 0;
      }
      Row(miss_wrong == 0, "bounce miss", "reach %.1f units of %.0f m: %zu misses are not 65504", range, metres, miss_wrong);
      Row(hit_wrong == 0, "bounce distance", "reach %.1f units of %.0f m: %zu hits are not in metres", range, metres, hit_wrong);
      Row(light_wrong == 0, "bounce light", "reach %.1f units of %.0f m: %zu values off", range, metres, light_wrong);
      if (metres != 1.f || range != 100.f) continue;
      // The host's fault: the paths' NRD builds, whose hit distances end at REBLUR's own range (3 m + 0.1 x depth).
      for (size_t index = 0; index < bounce.Texels(); ++index) bounce.second[index][0] = std::min(bounce.second[index][0], 4.f);
      const Packed clamped = suite.Pack(suite.pack[BOUNCE], BOUNCE, bounce, bounce_constants);
      size_t open = 0;
      for (size_t index = 0; index < bounce.Texels(); index += 4) open += (FromHalf(clamped.light[index][3]) == 65504.f) ? 1 : 0;
      Control(open == 0, "bounce miss", "the clamped build's distances");
    }
  }
  // On the campaign map a blocker or a surface farther than 65504 m is still one, not "open" and not the sky.
  {
    Inputs far_away = Flat(64, 64);
    for (Float4& texel : far_away.first) texel = {0.f, 5000.f};
    for (Float4& position : far_away.positions) position[2] = 3000.f;
    RrgConstants far_constants = FlatConstants(far_away, TRACE);
    far_constants.metres_per_unit = 25.f;
    const Packed packed = suite.Pack(suite.pack[TRACE], TRACE, far_away, far_constants);
    Row(std::ranges::all_of(packed.sun, [](uint16_t distance) { return FromHalf(distance) < 65504.f && FromHalf(distance) > 60000.f; }), "far blocker", "125 km away: %.0f", FromHalf(packed.sun[0]));
    Row(std::ranges::all_of(packed.depth, [](float depth) { return depth < 65504.f && depth > RRG_LARGEST_DEPTH; }), "far surface", "75 km away: %.0f", packed.depth[0]);
  }
  // The reflections' light and distance: AMD's bits where the light is there.
  for (Float4& texel : inputs.first) texel = {uniform(random) * 30.f, uniform(random), uniform(random) * 0.01f, (uniform(random) < 0.2f) ? 65504.f : std::exp2(uniform(random) * 17.f - 7.f)};
  constants = FlatConstants(inputs, REFLECT);
  constants.signals = RRG_SIGNAL_INDIRECT_SPECULAR;
  {
    const Packed ours = suite.Pack(suite.pack[REFLECT], REFLECT, inputs, constants);
    const Packed amds = suite.Pack(suite.amd_light, REFLECT, inputs, constants);
    Row(ours.light == amds.light, "reflection light", "light and distance have the sample's bits");
  }
  // The specular occlusion alone (no reflections' signal, its registers null): it passes as it is, and no type marks it.
  constants.signals = RRG_SIGNAL_SPECULAR_OCCLUSION;
  {
    std::vector<Float4> nothing(inputs.Texels(), Float4{});
    inputs.first.swap(nothing);
    const Packed ours = suite.Pack(suite.pack[REFLECT], REFLECT, inputs, constants);
    const Packed amds = suite.Pack(suite.amd_light, REFLECT, inputs, constants);
    size_t typed = 0;
    for (const uint32_t normal : ours.normals) typed += ((normal >> 30) != 0) ? 1 : 0;
    Row(ours.open == amds.open && typed == 0, "specular occlusion alone", "the sample's bits, %zu texels with a type", typed);
  }
  // The torches: both lights, alpha 0.
  for (size_t index = 0; index < inputs.Texels(); ++index) {
    inputs.first[index] = {uniform(random), uniform(random) * 500.f, uniform(random), 3.f};
    inputs.second[index] = {uniform(random) * 60000.f, uniform(random), uniform(random), 3.f};
  }
  constants = FlatConstants(inputs, TORCHES);
  {
    const Packed ours = suite.Pack(suite.pack[TORCHES], TORCHES, inputs, constants);
    size_t wrong = 0;
    for (size_t index = 0; index < inputs.Texels(); ++index) {
      for (size_t k = 0; k < 4; ++k) {
        const double diffuse = (k < 3) ? inputs.first[index][k] : 0.f;
        const double specular = (k < 3) ? inputs.second[index][k] : 0.f;
        wrong += (std::abs(FromHalf(ours.light[index][k]) - diffuse) > HalfStep(diffuse) || std::abs(FromHalf(ours.second_light[index][k]) - specular) > HalfStep(specular)) ? 1 : 0;
      }
    }
    Row(wrong == 0, "torches light", "%zu values off", wrong);
  }
}

// Everything AMD gets, whatever came in.
size_t BadOutputs(const Packed& packed, size_t place, const Suite::Decoded& decoded, std::string* first_bad) {
  size_t bad = 0;
  const auto note = [&](bool fine, const char* what, size_t index) {
    if (fine) return;
    if (bad++ == 0) *first_bad = std::string(what) + " at " + std::to_string(index % packed.width) + ", " + std::to_string(index / packed.width);
  };
  const auto light = [](const Half4& texel) {
    return std::ranges::all_of(texel, [](uint16_t half) { return std::isfinite(FromHalf(half)) && FromHalf(half) >= 0.f; });
  };
  for (size_t index = 0; index < packed.depth.size(); ++index) {
    note(std::isfinite(packed.depth[index]) && std::abs(packed.depth[index]) <= 65504.f, "depth", index);
    note(std::ranges::all_of(packed.motion[index], [](uint16_t half) { return std::isfinite(FromHalf(half)); }), "motion", index);
    const Float4& normal = decoded.normal_roughness[index];
    note(std::abs(std::sqrt((normal[0] * normal[0]) + (normal[1] * normal[1]) + (normal[2] * normal[2])) - 1.f) < 1e-3f, "normal", index);
    if (place == TRACE) {
      note(std::isfinite(FromHalf(packed.sun[index])) && FromHalf(packed.sun[index]) >= 0.f, "sun", index);
    } else {
      note(light(packed.light[index]), "light", index);
    }
    if (place == TORCHES) note(light(packed.second_light[index]), "second light", index);
  }
  return bad;
}

void TestExtremes(Suite& suite) {
  const std::array<float, 12> values = {NOT_A_NUMBER, ENDLESS, -ENDLESS, -1.f, -65504.f, 65504.f, 70000.f, 1e30f, -1e30f, 3e38f, 1e-42f, 0.f};
  struct Input {
    const char* name;
    std::vector<Float4> Inputs::* plane;
    size_t channel;
  };
  const std::array<Input, 19> places = {{{"position x", &Inputs::positions, 0}, {"position z", &Inputs::positions, 2}, {"distance", &Inputs::positions, 3},
                                         {"normal x", &Inputs::normals, 0}, {"normal z", &Inputs::normals, 2}, {"roughness", &Inputs::roughness, 0},
                                         {"diffuse", &Inputs::diffuse, 1}, {"specular", &Inputs::specular, 2}, {"motion x", &Inputs::motion, 0}, {"motion y", &Inputs::motion, 1},
                                         {"first x", &Inputs::first, 0}, {"first y", &Inputs::first, 1}, {"first z", &Inputs::first, 2}, {"first a", &Inputs::first, 3},
                                         {"second x", &Inputs::second, 0}, {"second y", &Inputs::second, 1}, {"second z", &Inputs::second, 2}, {"second a", &Inputs::second, 3},
                                         {"motion z", &Inputs::motion, 2}}};
  for (size_t place = 0; place < PLACES.size(); ++place) {
    // Bit 0: the game's motion; bit 1: no guides; bit 2: last frame's camera broken; bit 3: the campaign's metres; bit 4: the game's change of depth.
    for (const uint32_t kind : {0u, 1u, 2u, 4u, 8u, 9u, 17u}) {
      Inputs inputs = Flat(static_cast<uint32_t>(values.size()) * 5, static_cast<uint32_t>(places.size()) * 5);
      for (Float4& texel : inputs.first) texel = (place == TRACE) ? Float4{0.5f, 3.f} : Float4{0.5f, 0.5f, 0.5f, 3.f};
      for (Float4& texel : inputs.second) texel = {(place == BOUNCE) ? 3.f : 0.5f, 0.5f, 0.5f, 0.5f};
      for (size_t row = 0; row < places.size(); ++row) {
        for (size_t column = 0; column < values.size(); ++column) (inputs.*places[row].plane)[((row * 5 + 2) * inputs.width) + column * 5 + 2][places[row].channel] = values[column];
      }
      RrgConstants constants = FlatConstants(inputs, place);
      if ((kind & 1u) != 0) constants.flags |= RRG_GAME_MOTION;
      if ((kind & 2u) != 0) constants.flags &= ~RRG_GUIDES;
      if ((kind & 4u) != 0) constants.previous_view_projection[3] = {0.f, 0.f, 0.f, 0.f};
      if ((kind & 8u) != 0) constants.metres_per_unit = 25.f;
      if ((kind & 16u) != 0) constants.flags |= RRG_GAME_DEPTH;
      const Packed ours = suite.Pack(suite.pack[place], place, inputs, constants);
      const Suite::Decoded decoded = suite.Decode(ours);
      std::string first_bad;
      const size_t bad = BadOutputs(ours, place, decoded, &first_bad);
      Row(bad == 0, "extremes", "%s, kind %u: %zu bad values out %s", PLACES[place], kind, bad, first_bad.c_str());
      // What each rule says: values[0] to [2] are not finite.
      const auto at = [&](size_t row, size_t column) { return ((row * 5 + 2) * inputs.width) + column * 5 + 2; };
      size_t wrong = 0;
      for (size_t column = 0; column < 3; ++column) {
        for (const size_t row : {size_t{0}, size_t{1}}) wrong += (ours.depth[at(row, column)] != 65504.f) ? 1 : 0;
        if ((kind & 1u) != 0) {
          for (const size_t row : {size_t{8}, size_t{9}}) wrong += (ours.motion[at(row, column)] != Half4{}) ? 1 : 0;
        }
        if ((kind & 16u) != 0) wrong += (ours.motion[at(18, column)] != Half4{}) ? 1 : 0;
        if ((kind & 2u) == 0) {
          for (const size_t row : {size_t{3}, size_t{4}}) wrong += (AngleOf(decoded.normal_roughness[at(row, column)], {0.0, 0.0, -1.0}) > 0.24) ? 1 : 0;
        }
        if (place == BOUNCE || place == REFLECT || place == TORCHES) {
          for (const size_t row : {size_t{10}, size_t{11}, size_t{12}}) {
            const Half4& texel = ours.light[at(row, column)];
            wrong += (texel[0] != 0 || texel[1] != 0 || texel[2] != 0) ? 1 : 0;
          }
        }
      }
      if (kind == 4u) wrong += static_cast<size_t>(std::ranges::count_if(ours.motion, [](const Half4& motion) { return motion != Half4{}; }));
      if (place == TRACE) {
        // No share known: open. No distance known: at the surface. The ambient's: 1. (the coin: share 0.5 or above it)
        for (size_t column = 0; column < 3; ++column) {
          wrong += (FromHalf(ours.sun[at(10, column)]) != 65504.f) ? 1 : 0;
          wrong += (ours.open[at(14, column)] != 255) ? 1 : 0;
        }
      }
      if (place == REFLECT) {
        wrong += (FromHalf(ours.light[at(13, 0)][3]) != 65504.f || FromHalf(ours.light[at(13, 1)][3]) != 65504.f) ? 1 : 0;
        for (const size_t column : {size_t{2}, size_t{3}, size_t{4}}) wrong += ((ours.normals[at(13, column)] >> 30) != RRG_MATERIAL_LIGHT_LEFT_OUT || ours.light[at(13, column)][0] != 0) ? 1 : 0;
      }
      if (place == BOUNCE) wrong += (FromHalf(ours.light[at(14, 0)][3]) != 65504.f || FromHalf(ours.light[at(14, 1)][3]) != 65504.f) ? 1 : 0;
      Row(wrong == 0, "extremes rules", "%s, kind %u: %zu values not as the rules say", PLACES[place], kind, wrong);
    }
  }
}

// The render pixels a grid covers, rounded up.
std::array<double, 2> Covered(const View& view, uint32_t scale) {
  return {static_cast<double>((view.width + scale - 1) / scale * scale), static_cast<double>((view.height + scale - 1) / scale * scale)};
}

// The jitter the host sends, in AMD's clip units (brief section 2): less half a render pixel where a grid's texel stands for
// several, and against the middle of what the grid covers.
std::array<double, 2> SentJitter(const View& view, uint32_t scale) {
  const double inside = (scale > 1) ? 1.0 : 0.0;
  const std::array<double, 2> covered = Covered(view, scale);
  return {(2.0 * view.jitter[0] - inside - (covered[0] - view.width)) / covered[0], (-2.0 * view.jitter[1] + inside + (covered[1] - view.height)) / covered[1]};
}

// The host's camera for a grid: the projection of what it covers.
SentCamera GridCamera(const View& view, uint32_t scale, const Registers& rows, double view_metres, double projection_metres) {
  SentCamera camera = CameraOf(rows, view_metres, projection_metres);
  const std::array<double, 2> covered = Covered(view, scale);
  camera.projection[0][0] = static_cast<float>(camera.projection[0][0] * view.width / covered[0]);
  camera.projection[1][1] = static_cast<float>(camera.projection[1][1] * view.height / covered[1]);
  return camera;
}

struct Measures {
  size_t surfaces = 0;
  double depth_error = 0.0;          // the largest, relative
  double depth_error_99 = 0.0;
  double largest_depth = 0.0;
  size_t outside = 0;                // surfaces past the depth bounds
  size_t past_edge = 0;              // left out of AMD's position and the jitter
  size_t sky_wrong = 0;
  double motion_steps = 0.0;         // xy, the largest, in the larger of a half-float step and 1/1000 pixel
  double motion_beyond = 0.0;        // xy, 1/1000 pixels, what is left without the store's own step (D3D cuts toward zero)
  double motion_z_steps = 0.0;
  // AMD's position over the distance from the camera, and AMD's linear depth against the packed one, both out of the depth
  // the game drew, to 300 m: beyond, a float's last bit in projection[2][2] alone moves the depth by z / near x 6e-8.
  double position_99 = 0.0;
  double amd_depth_99 = 0.0;
  double sent_position_99 = 0.0;     // AMD's position at every distance out of what it gets: the packed depth
  double kept_share = 0.0;           // last frame's depth where motion says, within 1 %
  double turned_share = 0.0;         // the same with z's sign turned
  double moving_share = 0.0;         // the same on what moves, with the game's motion
  double jitter_x = 0.0;             // measured less sent, render pixels
  double jitter_y = 0.0;
};

Measures Measure(const View& view, const Packed& packed, uint32_t scale, const SentCamera& camera, const std::array<double, 2>& sent, bool game_motion, bool game_depth = false) {
  Measures out;
  const Matrix clip_to_world = Inverse(Multiply(camera.view, camera.projection));
  const Matrix clip_to_view = Inverse(camera.projection);
  std::vector<double> depth_errors;
  std::vector<double> position_errors;
  std::vector<double> sent_position_errors;
  std::vector<double> amd_depth_errors;
  std::vector<double> jitter_x;
  std::vector<double> jitter_y;
  size_t smooth = 0;
  size_t kept = 0;
  size_t turned = 0;
  size_t moving = 0;
  size_t moving_kept = 0;
  const double grid_width = static_cast<double>(packed.width) * scale;
  const double grid_height = static_cast<double>(packed.height) * scale;
  for (uint32_t y = 0; y < packed.height; ++y) {
    for (uint32_t x = 0; x < packed.width; ++x) {
      const size_t texel = (static_cast<size_t>(y) * packed.width) + x;
      const uint32_t px = std::min(x * scale + scale / 2, view.width - 1);
      const uint32_t py = std::min(y * scale + scale / 2, view.height - 1);
      const size_t pixel = (static_cast<size_t>(py) * view.width) + px;
      const Float4& position = view.positions[pixel];
      const double depth = packed.depth[texel];
      if (!(position[3] > 0.f)) {
        out.sky_wrong += (depth != 65504.0) ? 1 : 0;
        continue;
      }
      ++out.surfaces;
      // The last texels of a size the scale does not divide: their middle lies past the picture, the pixel at its edge.
      const bool past_edge = x * scale + scale / 2 >= view.width || y * scale + scale / 2 >= view.height;
      out.past_edge += past_edge ? 1 : 0;
      const std::array<double, 4> now = Clip(view.now, position);
      const std::array<double, 4> before = Clip(view.before, position);
      const double z = now[3] * view.metres;
      out.largest_depth = std::max(out.largest_depth, z);
      out.outside += (std::abs(depth) > RRG_LARGEST_DEPTH) ? 1 : 0;
      depth_errors.push_back(std::abs(depth - z) / std::abs(z));
      // The motion, from the same registers.
      std::array<double, 3> motion = {(before[0] / before[3] - now[0] / now[3]) * 0.5 * view.width / grid_width, (before[1] / before[3] - now[1] / now[3]) * -0.5 * view.height / grid_height, (before[3] - now[3]) * view.metres};
      if (game_motion) {
        motion[0] = view.motion[pixel][0] / grid_width;
        motion[1] = view.motion[pixel][1] / grid_height;
      }
      if (game_depth) motion[2] = view.motion[pixel][2] * view.metres;
      const std::array<double, 3> got = {FromHalf(packed.motion[texel][0]), FromHalf(packed.motion[texel][1]), FromHalf(packed.motion[texel][2])};
      out.motion_steps = std::max({out.motion_steps, std::abs(got[0] - motion[0]) / std::max(HalfStep(motion[0]), 1e-3 / view.width), std::abs(got[1] - motion[1]) / std::max(HalfStep(motion[1]), 1e-3 / view.height)});
      out.motion_beyond = std::max({out.motion_beyond, (std::abs(got[0] - motion[0]) - HalfStep(motion[0])) * grid_width * 1000.0, (std::abs(got[1] - motion[1]) - HalfStep(motion[1])) * grid_height * 1000.0});
      out.motion_z_steps = std::max(out.motion_z_steps, std::abs(got[2] - motion[2]) / std::max(HalfStep(motion[2]), 1e-5 * std::abs(z)));
      // AMD's own way from a texel to the world, with what we send and the depth the game drew: the texel's middle by the size
      // of the grid, the only one it knows (DenoisingPrepare.cs.hlsl:106).
      const Vec3 ndc = {((x + 0.5) / packed.width * 2.0) - 1.0, 1.0 - ((y + 0.5) / packed.height * 2.0), now[2] / now[3]};
      const Vec3 unshifted = {ndc[0] - sent[0], ndc[1] - sent[1], ndc[2]};
      const Vec3 world = NdcSpaceTo(unshifted, clip_to_world);
      const Vec3 truth = Vec3{position[0], position[1], position[2]} * view.metres;
      if (!past_edge && z < 300.0) position_errors.push_back(Length(world - truth) / (position[3] * view.metres));
      const Vec3 sent_ndc = {unshifted[0], unshifted[1], camera.projection[2][2] + camera.projection[3][2] / depth};
      if (!past_edge) sent_position_errors.push_back(Length(NdcSpaceTo(sent_ndc, clip_to_world) - truth) / (position[3] * view.metres));
      if (z < 300.0) amd_depth_errors.push_back(std::abs(NdcSpaceTo(unshifted, clip_to_view)[2] - depth) / std::abs(z));
      if (!past_edge) jitter_x.push_back((ndc[0] - (now[0] / now[3] * view.width / grid_width) - sent[0]) * 0.5 * grid_width);
      if (!past_edge) jitter_y.push_back((ndc[1] - (now[1] / now[3] * view.height / grid_height) - sent[1]) * -0.5 * grid_height);
      // Last frame's picture there, on still, smooth ground, and on what moves where its own motion says.
      const bool moves = !view.moving.empty() && view.moving[pixel] != 0;
      if (moves && !game_motion) continue;
      const auto last_x = static_cast<int64_t>(std::floor(px + 0.5 + got[0] * grid_width));
      const auto last_y = static_cast<int64_t>(std::floor(py + 0.5 + got[1] * grid_height));
      if (last_x < 1 || last_y < 1 || last_x >= view.width - 1 || last_y >= view.height - 1 || !(depth < 3000.0)) continue;
      if (!view.moving_before.empty() && (view.moving_before[static_cast<size_t>(last_y * view.width + last_x)] != 0) != moves) continue;
      double nearest = 1e30;
      double farthest = 0.0;
      for (int64_t dy = -1; dy <= 1; ++dy) {
        for (int64_t dx = -1; dx <= 1; ++dx) {
          const double other = view.depth_before[static_cast<size_t>((last_y + dy) * view.width + last_x + dx)];
          nearest = std::min(nearest, (other > 0.0) ? other : 0.0);
          farthest = std::max(farthest, other);
        }
      }
      if (nearest <= 0.0 || farthest - nearest > 0.02 * nearest) continue;
      const double last = view.depth_before[static_cast<size_t>(last_y * view.width + last_x)];
      if (moves) {
        ++moving;
        moving_kept += (std::abs(last - depth - got[2]) < 0.01 * last) ? 1 : 0;
        continue;
      }
      ++smooth;
      kept += (std::abs(last - depth - got[2]) < 0.01 * last) ? 1 : 0;
      turned += (std::abs(last - depth + got[2]) < 0.01 * last) ? 1 : 0;
    }
  }
  out.depth_error = Quantile(depth_errors, 1.0);
  out.depth_error_99 = Quantile(depth_errors, 0.99);
  out.position_99 = Quantile(position_errors, 0.99);
  out.amd_depth_99 = Quantile(amd_depth_errors, 0.99);
  out.sent_position_99 = Quantile(sent_position_errors, 0.99);
  out.kept_share = static_cast<double>(kept) / static_cast<double>(std::max<size_t>(smooth, 1));
  out.turned_share = static_cast<double>(turned) / static_cast<double>(std::max<size_t>(smooth, 1));
  out.moving_share = static_cast<double>(moving_kept) / static_cast<double>(std::max<size_t>(moving, 1));
  out.jitter_x = Quantile(jitter_x, 0.5);
  out.jitter_y = Quantile(jitter_y, 0.5);
  return out;
}

Inputs InputsOf(const View& view, size_t place, uint32_t scale) {
  Inputs inputs = {.width = view.width, .height = view.height, .scale = scale, .positions = view.positions, .camera = view.camera};
  inputs.normals.assign(inputs.Pixels(), {});
  inputs.roughness.assign(inputs.Pixels(), {0.5f});
  inputs.diffuse.assign(inputs.Pixels(), {0.4f, 0.5f, 0.6f, 1.f});
  inputs.specular.assign(inputs.Pixels(), {0.04f, 0.05f, 0.06f, 1.f});
  inputs.motion = view.motion.empty() ? std::vector<Float4>(inputs.Pixels(), Float4{}) : view.motion;
  inputs.first.assign(inputs.Texels(), (place == TRACE) ? Float4{0.f, 3.f} : Float4{1.f, 1.f, 1.f, 3.f});
  inputs.second.assign(inputs.Texels(), {3.f / 4.f});
  return inputs;
}

RrgConstants ConstantsOf(const View& view, const Inputs& inputs, size_t place) {
  RrgConstants constants = FlatConstants(inputs, place);
  for (size_t row = 0; row < 4; ++row) {
    constants.view_projection[row] = view.now[row];
    constants.previous_view_projection[row] = view.before[row];
  }
  constants.metres_per_unit = static_cast<float>(view.metres);
  return constants;
}

// The rows of a frame at each grid. `made_up`: the exact ones too. `history_shown`: no: last frame's picture hid much of this
// one (grass two metres away), its depth has no bar.
void MeasureView(Suite& suite, const View& view, bool made_up, bool jitter_known, bool history_shown = true) {
  for (const uint32_t scale : {1u, 2u, 4u}) {
    const size_t place = (scale == 1) ? TRACE : BOUNCE;
    const Inputs inputs = InputsOf(view, place, scale);
    RrgConstants constants = ConstantsOf(view, inputs, place);
    const SentCamera camera = GridCamera(view, scale, view.now, view.metres, view.metres);
    const std::array<double, 2> sent = SentJitter(view, scale);
    const Packed packed = suite.Pack(suite.pack[place], place, inputs, constants);
    const Measures m = Measure(view, packed, scale, camera, sent, false);
    const std::string name = view.name + ", " + std::to_string(view.width) + " x " + std::to_string(view.height) + " / " + std::to_string(scale);
    Row((made_up ? m.depth_error : m.depth_error_99) <= (made_up ? 1e-5 : 1e-4) && m.sky_wrong == 0, "depth", "%s: %zu surfaces, relative error at most %.2e, 99 %% %.2e, sky not 65504: %zu", name.c_str(), m.surfaces, m.depth_error, m.depth_error_99, m.sky_wrong);
    Row(m.outside == 0 && m.largest_depth < 50000.0, "depth bounds", "%s: the farthest surface %.0f m, %zu outside the bounds", name.c_str(), m.largest_depth, m.outside);
    if (made_up) Row(m.motion_beyond <= 1.0 && m.motion_z_steps <= 1.01, "motion", "%s: xy at most %.3f steps off, %.3f thousandths of a pixel past the store's own; z %.2f steps", name.c_str(), m.motion_steps, m.motion_beyond, m.motion_z_steps);
    if (history_shown) {
      Row(m.kept_share >= 0.99, "motion back", "%s: last frame's depth found at %.2f %% (z's sign turned: %.2f %%)", name.c_str(), m.kept_share * 100.0, m.turned_share * 100.0);
    } else {
      std::printf("info motion back: %s: last frame's depth found at %.2f %% (no bar on this frame)\n", name.c_str(), m.kept_share * 100.0);
    }
    Row(m.amd_depth_99 <= 1e-4, "AMD depth", "%s: 99 %% within %.2e", name.c_str(), m.amd_depth_99);
    if (jitter_known) {
      Row(m.position_99 <= 1e-4 && m.sent_position_99 <= 1e-4, "AMD position", "%s: 99 %% within %.2e of the distance to 300 m, %.2e at every distance out of the packed depth (%zu texels past the edge left out)", name.c_str(), m.position_99, m.sent_position_99, m.past_edge);
      Row(std::abs(m.jitter_x) <= 0.02 && std::abs(m.jitter_y) <= 0.02, "jitter", "%s: measured less sent %.4f, %.4f render pixels", name.c_str(), m.jitter_x, m.jitter_y);
    } else {
      std::printf("info AMD position: %s: 99 %% within %.2e, %.2e out of the packed depth; jitter: measured less sent %.4f, %.4f render pixels (no bar on this frame)\n", name.c_str(), m.position_99, m.sent_position_99, m.jitter_x, m.jitter_y);
    }
    if (!view.motion.empty()) {
      constants.flags |= RRG_GAME_MOTION;
      const Measures game = Measure(view, suite.Pack(suite.pack[place], place, inputs, constants), scale, camera, sent, true);
      Row(game.motion_steps <= 1.01, "game motion", "%s: xy at most %.2f steps off", name.c_str(), game.motion_steps);
      Row(game.kept_share >= 0.99, "game motion back", "%s: last frame's depth found at %.2f %%", name.c_str(), game.kept_share * 100.0);
      if (made_up) {
        // AMD: motionVectors' B is the last linear depth less this one's, the moving ball's too (ffx_denoiser.h:184-190).
        constants.flags |= RRG_GAME_DEPTH;
        const Measures deep = Measure(view, suite.Pack(suite.pack[place], place, inputs, constants), scale, camera, sent, true, true);
        Row(deep.motion_z_steps <= 1.01 && deep.kept_share >= 0.99 && deep.moving_share >= 0.99, "game depth", "%s: z at most %.2f steps off, last frame's depth found at %.2f %%, on the moving ball at %.2f %% (with the camera's part alone: %.2f %%)", name.c_str(),
            deep.motion_z_steps, deep.kept_share * 100.0, deep.moving_share * 100.0, game.moving_share * 100.0);
      }
      constants.flags &= ~(RRG_GAME_MOTION | RRG_GAME_DEPTH);
    }
    if (!made_up || quiet || (view.width != 1280 && scale != 4)) continue;
    // The host's faults (brief section 5, T13 and T2b).
    const auto shifted = [&](const std::array<double, 2>& wrong) {
      const Measures bad = Measure(view, packed, scale, camera, wrong, false);
      return std::abs(bad.jitter_x) > 0.02 || std::abs(bad.jitter_y) > 0.02;
    };
    Control(shifted({view.jitter[0], view.jitter[1]}), "jitter", "sent in pixels");
    Control(shifted({sent[0], -sent[1]}), "jitter", "its y sign");
    Control(shifted({0.0, 0.0}), "jitter", "left out (last frame's 0)");
    if (scale > 1) {
      Control(shifted({2.0 * view.jitter[0] / view.width, -2.0 * view.jitter[1] / view.height}), "jitter", "the texel's half pixel missing");
      Control(shifted({2.0 * view.jitter[0] * scale / view.width - 1.0 / view.width, -2.0 * view.jitter[1] * scale / view.height + 1.0 / view.height}), "jitter", "divided by the grid's size");
    }
    if (view.name.find("still") == std::string::npos) {
      RrgConstants late = constants;
      for (size_t row = 0; row < 4; ++row) late.previous_view_projection[row] = view.now[row];
      Control(Measure(view, suite.Pack(suite.pack[place], place, inputs, late), scale, camera, sent, false).kept_share < 0.99, "motion back", "this frame's camera as last frame's");
      late = constants;
      for (size_t row = 0; row < 4; ++row) {
        late.view_projection[row] = view.before[row];
        late.previous_view_projection[row] = view.before[row];
      }
      Control(Measure(view, suite.Pack(suite.pack[place], place, inputs, late), scale, GridCamera(view, scale, view.before, view.metres, view.metres), sent, false).position_99 > 1e-4, "AMD position", "the camera a frame late");
    }
    if (packed.width * scale != view.width || packed.height * scale != view.height) {
      // What the host sent first: the picture's own projection and jitter on a grid that covers more.
      const std::array<double, 2> first = {(2.0 * view.jitter[0] - 1.0) / view.width, (-2.0 * view.jitter[1] + 1.0) / view.height};
      Control(Measure(view, packed, scale, CameraOf(view.now, view.metres, view.metres), first, false).position_99 > 1e-4, "AMD position", "the grid taken for the picture");
    }
    SentCamera turned = camera;
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) turned.view[row][column] = camera.view[column][row];
    }
    Control(!(Measure(view, packed, scale, turned, sent, false).position_99 <= 1e-4), "AMD position", "the view transposed");
    if (view.metres != 1.0) {
      Control(Measure(view, packed, scale, GridCamera(view, scale, view.now, 1.0, view.metres), sent, false).position_99 > 1e-4, "AMD position", "the metres missing in the view");
      const Measures bad = Measure(view, packed, scale, GridCamera(view, scale, view.now, view.metres, 1.0), sent, false);
      Control(bad.position_99 > 1e-4 && bad.amd_depth_99 > 1e-4, "AMD position", "the metres missing in the projection");
    }
  }
}

// The kit's own DenoisingPrepare.cs.hlsl, whole: its linear depth out of the game's depth buffer and our projection. `down_z`:
// the host's view_down_z, the projection's third row turned.
void RunAmdPrepare(Suite& suite, const View& view, bool down_z) {
  const Inputs inputs = InputsOf(view, TRACE, 1);
  RrgConstants sent = ConstantsOf(view, inputs, TRACE);
  sent.flags |= (down_z ? RRG_VIEW_DOWN_Z : 0u);
  const Packed packed = suite.Pack(suite.pack[TRACE], TRACE, inputs, sent);
  std::vector<float> drawn(inputs.Pixels(), 1.f);
  for (size_t index = 0; index < drawn.size(); ++index) {
    if (!(view.positions[index][3] > 0.f)) continue;
    const std::array<double, 4> clip = Clip(view.now, view.positions[index]);
    drawn[index] = static_cast<float>(clip[2] / clip[3]);
  }
  const Texture depth = suite.card.Make(view.width, view.height, DXGI_FORMAT_R32_FLOAT, drawn.data());
  const Texture linear = suite.card.Make(view.width, view.height, DXGI_FORMAT_R32_FLOAT);
  const auto frame = std::make_unique<rr::PackedFrame>();
  std::memset(static_cast<void*>(frame.get()), 0, sizeof(*frame));
  frame->renderSize = {view.width, view.height};
  frame->invRenderSize = {1.f / static_cast<float>(view.width), 1.f / static_cast<float>(view.height)};
  Matrix projection = CameraOf(view.now, view.metres, view.metres).projection;
  for (size_t column = 0; column < 4; ++column) projection[2][column] *= (down_z ? -1.0 : 1.0);
  const Matrix clip_to_view = Inverse(projection);
  // Row-major row vectors are column-major column vectors in memory (ffx_denoiser.h `view`): AMD's "direct copy".
  std::array<float, 16> memory = {};
  for (size_t index = 0; index < memory.size(); ++index) memory[index] = static_cast<float>(clip_to_view[index / 4][index % 4]);
  std::memcpy(static_cast<void*>(&frame->camera.clipToView), memory.data(), sizeof(memory));
  suite.card.Run(suite.amd_prepare, *frame, RrgConstants{}, {{"t0", &depth}, {"u0", &linear}}, (view.width + 7) / 8, (view.height + 7) / 8);
  const std::vector<float> amds = suite.card.Read<float>(linear);
  std::vector<double> errors;
  for (size_t index = 0; index < drawn.size(); ++index) {
    if (view.positions[index][3] > 0.f && std::abs(packed.depth[index]) < 300.f * view.metres) errors.push_back(std::abs(amds[index] - packed.depth[index]) / std::abs(packed.depth[index]));
  }
  Row(Quantile(errors, 0.99) <= 1e-3, "AMD prepare", "%s, along %sz: the kit's DenoisingPrepare.cs.hlsl gives our depth within %.2e at 99 %% of %zu", view.name.c_str(), down_z ? "-" : "+", Quantile(errors, 0.99), errors.size());
}

// The host's view_down_z: the depth and its change turned, nothing else.
void TestDownZ(Suite& suite, const View& view) {
  for (size_t place = 0; place < PLACES.size(); ++place) {
    const Inputs inputs = InputsOf(view, place, 1);
    RrgConstants constants = ConstantsOf(view, inputs, place);
    const Packed ahead = suite.Pack(suite.pack[place], place, inputs, constants);
    constants.flags |= RRG_VIEW_DOWN_Z;
    const Packed down = suite.Pack(suite.pack[place], place, inputs, constants);
    size_t wrong = 0;
    size_t moved = 0;
    for (size_t index = 0; index < ahead.depth.size(); ++index) {
      const Half4& motion = ahead.motion[index];
      wrong += (down.depth[index] != -ahead.depth[index] || ahead.depth[index] <= 0.f || down.motion[index][0] != motion[0] || down.motion[index][1] != motion[1]
                || FromHalf(down.motion[index][2]) != -FromHalf(motion[2]))
                   ? 1
                   : 0;
      moved += (FromHalf(motion[2]) != 0.f) ? 1 : 0;
    }
    const bool same = down.normals == ahead.normals && down.specular == ahead.specular && down.diffuse == ahead.diffuse && down.sun == ahead.sun && down.light == ahead.light && down.open == ahead.open
                      && down.second_light == ahead.second_light;
    Row(wrong == 0 && moved != 0 && same, "down z", "%s: %zu of %zu texels not turned, %zu with a depth change; the other planes %s", PLACES[place], wrong, ahead.depth.size(), moved, same ? "the same" : "differ");
  }
}

// The normals of a frame: the G-buffer's as the rays took it.
void TestSceneNormals(Suite& suite, const View& view) {
  Inputs inputs = InputsOf(view, TRACE, 1);
  // By fourths: none held, the surface's own, its back (a sail seen from behind), a leaning one (grass, not turned).
  for (size_t index = 0; index < inputs.Pixels(); ++index) {
    const Float4& own = view.normals[index];
    const size_t kind = index % 4;
    if (kind == 1) inputs.normals[index] = own;
    if (kind == 2) inputs.normals[index] = {-own[0], -own[1], -own[2], 0.f};
    if (kind == 3) inputs.normals[index] = {own[1], -own[0], own[2], 0.f};
  }
  for (const size_t place : {TRACE, BOUNCE, REFLECT, TORCHES}) {
    inputs.first = InputsOf(view, place, 1).first;
    const Suite::Decoded decoded = suite.Decode(suite.Pack(suite.pack[place], place, inputs, ConstantsOf(view, inputs, place)));
    std::array<std::vector<double>, 4> angles;
    for (size_t index = 0; index < inputs.Pixels(); ++index) {
      if (!(view.positions[index][3] > 0.f) || view.positions[index][3] * view.metres > 60.f) continue;
      const Float4& own = view.normals[index];
      const Vec3 to_camera = Vec3{view.camera[0], view.camera[1], view.camera[2]} - Vec3{view.positions[index][0], view.positions[index][1], view.positions[index][2]};
      if (Dot(Unit(to_camera), {own[0], own[1], own[2]}) < 0.2) continue;  // a ball's rim: the depth's normal is no guide there
      const bool turned = index % 4 == 2 && place == TRACE;
      const Float4& wanted = (index % 4 == 0 || turned) ? own : inputs.normals[index];
      if (index % 4 == 3 && wanted[0] * own[0] + wanted[1] * own[1] + wanted[2] * own[2] < -0.4f) continue;
      angles[index % 4].push_back(AngleOf(decoded.normal_roughness[index], {wanted[0], wanted[1], wanted[2]}));
    }
    // The depth's own: the made-up ground is flat, the positions are floats.
    Row(Quantile(angles[0], 0.5) <= 0.5, "depth's normal", "%s: median %.3f degrees off where no guide is held", PLACES[place], Quantile(angles[0], 0.5));
    Row(Quantile(angles[1], 1.0) <= NORMAL_DEGREES, "guide's normal", "%s: at most %.3f degrees off", PLACES[place], Quantile(angles[1], 1.0));
    Row(Quantile(angles[2], 0.99) <= NORMAL_DEGREES, "back's normal", "%s, %s: 99 %% within %.3f degrees", PLACES[place], (place == TRACE) ? "turned to the camera" : "as it is", Quantile(angles[2], 0.99));
    Row(Quantile(angles[3], 0.99) <= NORMAL_DEGREES, "leaning normal", "%s: 99 %% within %.3f degrees", PLACES[place], Quantile(angles[3], 0.99));
  }
}

constexpr std::array<double, 2> JITTER = {0.3125, -0.2407};

Eye Moved(const Eye& eye, double yaw, const Vec3& step) {
  Eye out = eye;
  out.yaw += yaw;
  out.place = eye.place + step;
  return out;
}

void TestScene(Suite& suite) {
  const Eye now;
  const double degree = 3.14159265358979 / 180.0;
  const Vec3 forward = {std::sin(now.yaw), 0.0, std::cos(now.yaw)};
  const Vec3 aside = {std::cos(now.yaw), 0.0, -std::sin(now.yaw)};
  const View walk = MakeView("walk 1.5 m", 1280, 720, now, Moved(now, 0.0, forward * -1.5), JITTER);
  MeasureView(suite, walk, true, true);
  MeasureView(suite, MakeView("still", 1280, 720, now, now, JITTER), true, true);
  MeasureView(suite, MakeView("turn 0.39 degrees", 1280, 720, now, Moved(now, -0.39 * degree, {}), JITTER), true, true);
  MeasureView(suite, MakeView("aside 1.7 m", 1280, 720, now, Moved(now, 0.0, aside * -1.7), JITTER), true, true);
  for (const std::array<uint32_t, 2>& size : std::to_array<std::array<uint32_t, 2>>({{640, 360}, {480, 270}, {1477, 831}, {321, 181}})) {
    MeasureView(suite, MakeView("walk 1.5 m", size[0], size[1], now, Moved(now, 0.2 * degree, forward * -1.5), JITTER), true, true);
  }
  RunAmdPrepare(suite, walk, false);
  RunAmdPrepare(suite, walk, true);
  TestDownZ(suite, walk);
  TestSceneNormals(suite, walk);
}

void TestCampaign(Suite& suite) {
  const Eye now;
  const Eye before = Moved(now, 0.0, {-0.5, 0.0, -1.4});
  const View metres = MakeView("campaign", 1280, 720, now, before, JITTER);
  const View units = MakeView("campaign, units of 25 m", 1280, 720, now, before, JITTER, 25.0);
  MeasureView(suite, units, true, true);
  RunAmdPrepare(suite, units, false);
  const SentCamera sent_metres = CameraOf(metres.now, 1.0, 1.0);
  const SentCamera sent_units = CameraOf(units.now, 25.0, 25.0);
  double matrix_error = 0.0;
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      matrix_error = std::max({matrix_error, std::abs(sent_metres.view[row][column] - sent_units.view[row][column]) / std::max(1.0, std::abs(sent_metres.view[row][column])),
                               std::abs(sent_metres.projection[row][column] - sent_units.projection[row][column]) / std::max(1.0, std::abs(sent_metres.projection[row][column]))});
    }
  }
  Row(matrix_error <= 1e-4, "campaign matrices", "the two scales' matrices differ by %.2e", matrix_error);
  for (const size_t place : {TRACE, BOUNCE, REFLECT}) {
    std::array<Packed, 2> packed;
    for (const bool campaign : {false, true}) {
      const View& view = campaign ? units : metres;
      const auto scale = static_cast<float>(campaign ? (1.0 / 25.0) : 1.0);
      Inputs inputs = InputsOf(view, place, 1);
      std::mt19937 random(8);
      std::uniform_real_distribution<float> uniform(0.f, 1.f);
      for (size_t index = 0; index < inputs.Texels(); ++index) {
        const float distance = uniform(random) * 90.f;
        if (place == TRACE) inputs.first[index] = {0.f, distance * scale};
        if (place == BOUNCE) inputs.second[index] = {(index % 3 == 0) ? (100.f * scale) : (distance * scale)};
        if (place == REFLECT) inputs.first[index] = {1.f, 1.f, 1.f, (index % 3 == 0) ? 65504.f : (distance * scale)};
      }
      RrgConstants constants = ConstantsOf(view, inputs, place);
      constants.first_range = 100.f * scale;
      packed[campaign ? 1 : 0] = suite.Pack(suite.pack[place], place, inputs, constants);
    }
    double depth_error = 0.0;
    double distance_error = 0.0;
    double motion_error = 0.0;
    for (size_t index = 0; index < packed[0].depth.size(); ++index) {
      depth_error = std::max(depth_error, std::abs(static_cast<double>(packed[0].depth[index]) - packed[1].depth[index]) / packed[0].depth[index]);
      const double here = (place == TRACE) ? FromHalf(packed[0].sun[index]) : FromHalf(packed[0].light[index][3]);
      const double there = (place == TRACE) ? FromHalf(packed[1].sun[index]) : FromHalf(packed[1].light[index][3]);
      distance_error = std::max(distance_error, std::abs(here - there) / std::max(HalfStep(here), 1e-4 * here));
      const double z = FromHalf(packed[0].motion[index][2]);
      motion_error = std::max(motion_error, std::abs(z - FromHalf(packed[1].motion[index][2])) / std::max({HalfStep(z), 1e-4 * std::abs(z), 1e-5 * packed[0].depth[index]}));
    }
    Row(depth_error <= 1e-4 && distance_error <= 1.01 && motion_error <= 1.01, "campaign", "%s: depth within %.2e, distances %.2f steps, motion z %.2f steps", PLACES[place], depth_error, distance_error, motion_error);
  }
}

// The mutants' short scene, in units of 25 m.
void TestSmall(Suite& suite) {
  const View view = MakeView("small walk", 480, 270, Eye{}, Moved(Eye{}, 0.003, {-0.5, 0.0, -1.4}), JITTER, 25.0);
  MeasureView(suite, view, true, true);
  TestDownZ(suite, view);
  TestSceneNormals(suite, view);
}

// A finish of `place`: what the game reads. `denoised` as AMD's two outputs, `held` as the shared textures before.
std::array<std::vector<Float4>, 2> Finish(Suite& suite, size_t place, const Packed& packed, const RrgConstants& constants, const std::array<std::vector<Float4>, 2>& denoised, const std::array<std::vector<Float4>, 2>& held) {
  const auto plane = [&](const std::vector<Float4>& texels) { return suite.card.Make(packed.width, packed.height, DXGI_FORMAT_R32G32B32A32_FLOAT, texels.data()); };
  const std::array<Texture, 4> textures = {plane(denoised[0]), plane(denoised[1]), plane(held[0]), plane(held[1])};
  suite.card.Run(suite.finish[place], Settings{}, constants,
                 {{"t40", textures.data()}, {"t41", textures.data() + 1}, {"t42", packed.textures.data() + 5}, {"t43", packed.textures.data() + 6}, {"t44", packed.textures.data()}, {"t45", packed.textures.data() + 3}, {"t46", packed.textures.data() + 2}, {"u0", textures.data() + 2}, {"u1", textures.data() + 3}},
                 (packed.width + 7) / 8, (packed.height + 7) / 8);
  return {suite.card.Read<Float4>(textures[2]), suite.card.Read<Float4>(textures[3])};
}

void TestSmoke(Suite& suite) {
  constexpr uint32_t SIDE = 64;
  constexpr uint32_t FRAMES = 256;
  // Four quarters: smoke alone, leaves alone, leaves in smoke, clear sun. The rays as the trace hands them over (rt_scene.hlsli
  // SMOKE_BY_CHANCE): smoke lets 0.7 of them through whole and stops the others at its own distance.
  constexpr float SMOKE_AT = 12.5f;
  constexpr float SMOKE_BEFORE_LEAVES_AT = 5.f;
  Inputs inputs = Flat(SIDE, SIDE);
  const auto quarter = [&](size_t index) { return ((index % SIDE) / (SIDE / 2)) + (((index / SIDE) / (SIDE / 2)) * 2); };
  RrgConstants constants = FlatConstants(inputs, TRACE);
  std::mt19937 random(11);
  std::bernoulli_distribution through(0.7);
  std::vector<double> open(inputs.Texels(), 0.0);
  std::vector<std::vector<float>> coins;
  size_t stopped = 0;
  size_t wrong_distance = 0;
  Packed packed;
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    for (size_t index = 0; index < inputs.Texels(); ++index) {
      const bool passes = through(random);
      const std::array<Float4, 4> rays = {passes ? Float4{1.f, 0.f} : Float4{0.f, SMOKE_AT}, Float4{0.7f, SMOKE_AT}, passes ? Float4{0.7f, SMOKE_AT} : Float4{0.f, SMOKE_BEFORE_LEAVES_AT}, Float4{1.f, 0.f}};
      inputs.first[index] = rays[quarter(index)];
    }
    constants.frame = 1000 + frame;
    packed = suite.Pack(suite.pack[TRACE], TRACE, inputs, constants);
    std::vector<float> lit(inputs.Texels());
    for (size_t index = 0; index < lit.size(); ++index) {
      const float distance = FromHalf(packed.sun[index]);
      lit[index] = (distance == 65504.f) ? 1.f : 0.f;
      open[index] += lit[index] / FRAMES;
      if (inputs.first[index][0] == 0.f) {
        ++stopped;
        wrong_distance += (distance != inputs.first[index][1]) ? 1 : 0;
      }
    }
    coins.push_back(std::move(lit));
  }
  Row(wrong_distance == 0 && stopped > 0, "smoke", "%zu of %zu rays smoke stopped do not carry its distance", wrong_distance, stopped);
  // Neighbours beside, below and a frame later in the leaves' quarter.
  std::array<double, 3> correlation = {};
  double variance = 0.0;
  size_t pairs = 0;
  for (uint32_t frame = 0; frame + 1 < FRAMES; ++frame) {
    for (uint32_t y = 1; y < SIDE / 2 - 1; ++y) {
      for (uint32_t x = SIDE / 2 + 1; x < SIDE - 1; ++x) {
        const size_t index = (static_cast<size_t>(y) * SIDE) + x;
        const double here = coins[frame][index] - 0.7;
        correlation[0] += here * (coins[frame][index + 1] - 0.7);
        correlation[1] += here * (coins[frame][index + SIDE] - 0.7);
        correlation[2] += here * (coins[frame + 1][index] - 0.7);
        variance += here * here;
        ++pairs;
      }
    }
  }
  Row(std::ranges::all_of(correlation, [&](double sum) { return std::abs(sum / variance) < 0.02; }), "smoke noise", "leaves' coins: r %.4f beside, %.4f below, %.4f a frame later (%zu pairs)", correlation[0] / variance, correlation[1] / variance, correlation[2] / variance, pairs);
  std::vector<Float4> denoised(inputs.Texels());
  for (size_t index = 0; index < denoised.size(); ++index) denoised[index] = {static_cast<float>(open[index])};
  const std::vector<Float4> none(inputs.Texels(), Float4{});
  const auto shown = Finish(suite, TRACE, packed, constants, {denoised, none}, {none, none});
  constexpr std::array<double, 4> WANTED = {0.7, 0.7, 0.49, 1.0};
  constexpr std::array<const char*, 4> NAMES = {"smoke", "leaves", "leaves in smoke", "clear"};
  std::array<double, 4> sums = {};
  for (size_t index = 0; index < denoised.size(); ++index) sums[quarter(index)] += shown[0][index][0];
  for (size_t part = 0; part < sums.size(); ++part) {
    const double mean = sums[part] / static_cast<double>(denoised.size() / sums.size());
    Row(std::abs(mean - WANTED[part]) <= 0.02, "smoke", "%s: the game reads %.4f of %.2f in the mean of %u frames", NAMES[part], mean, WANTED[part], FRAMES);
  }
}

void TestReflect(Suite& suite) {
  // Half smooth (light, share 1), half too rough for rays (its occlusion alone), the sky above.
  View view = MakeView("reflect", 640, 360, Eye{}, Eye{}, JITTER);
  Inputs inputs = InputsOf(view, REFLECT, 1);
  std::vector<uint8_t> rough(inputs.Texels());
  std::mt19937 random(9);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  for (size_t index = 0; index < inputs.Texels(); ++index) {
    rough[index] = ((index / 40) % 2 == 0) ? 1 : 0;
    inputs.first[index] = (rough[index] != 0) ? Float4{0.f, 0.f, 0.f, -1.f} : Float4{uniform(random), uniform(random), 2.f, uniform(random) * 50.f};
    inputs.second[index] = {(rough[index] != 0) ? uniform(random) : 0.25f};  // 0.25: never to be read at a pixel with light
  }
  const RrgConstants constants = ConstantsOf(view, inputs, REFLECT);
  const Packed packed = suite.Pack(suite.pack[REFLECT], REFLECT, inputs, constants);
  size_t outside = 0;
  size_t types = 0;
  size_t light = 0;
  size_t open = 0;
  for (size_t index = 0; index < inputs.Texels(); ++index) {
    const bool sky = !(view.positions[index][3] > 0.f);
    const uint32_t type = packed.normals[index] >> 30;
    if (sky) {
      types += (type != 0) ? 1 : 0;
      continue;
    }
    outside += (std::abs(packed.depth[index]) > RRG_LARGEST_DEPTH) ? 1 : 0;
    types += (type != ((rough[index] != 0) ? RRG_MATERIAL_LIGHT_LEFT_OUT : 0u)) ? 1 : 0;
    const Half4 left_out = {0, 0, 0, 0x7BFF};
    light += (rough[index] != 0 && packed.light[index] != left_out) ? 1 : 0;
    light += (rough[index] == 0 && std::abs(FromHalf(packed.light[index][3]) - inputs.first[index][3]) > HalfStep(inputs.first[index][3])) ? 1 : 0;
    const double wanted = (rough[index] != 0) ? inputs.second[index][0] : 1.0;
    open += (std::abs(packed.open[index] - wanted * 255.0) > 0.6) ? 1 : 0;
  }
  Row(outside == 0, "reflect depth", "%zu surface texels outside the depth bounds", outside);
  Row(types == 0, "reflect type", "%zu texels with a wrong material type", types);
  Row(light == 0, "reflect light", "%zu texels wrong", light);
  Row(open == 0, "reflect occlusion", "%zu texels wrong", open);
}

void TestFinish(Suite& suite) {
  std::mt19937 random(10);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  const View view = MakeView("finish", 320, 180, Eye{}, Eye{}, JITTER);
  for (size_t turn = 0; turn < 2 * PLACES.size(); ++turn) {  // the second half: a view along -z
    const size_t place = turn % PLACES.size();
    Inputs inputs = InputsOf(view, place, 1);
    std::array<std::vector<Float4>, 2> denoised;
    std::array<std::vector<Float4>, 2> held;
    for (size_t part = 0; part < 2; ++part) {
      denoised[part].resize(inputs.Texels());
      held[part].resize(inputs.Texels());
    }
    for (size_t index = 0; index < inputs.Texels(); ++index) {
      if (place == TRACE) inputs.first[index] = (index % 3 == 0) ? Float4{0.f, 4.f} : Float4{1.f, 0.f};
      if (place == REFLECT) inputs.first[index] = (index % 4 == 0) ? Float4{0.f, 0.f, 0.f, -1.f} : Float4{uniform(random), uniform(random), uniform(random), 5.f};
      if (place == TORCHES || place == BOUNCE) inputs.first[index] = {uniform(random), uniform(random), uniform(random), 5.f};
      inputs.second[index] = {uniform(random), uniform(random), uniform(random), 0.f};
      const float bad = (index % 11 == 0) ? NOT_A_NUMBER : ((index % 11 == 1) ? -ENDLESS : 0.f);
      for (auto& output : denoised) output[index] = {uniform(random) + bad, uniform(random), uniform(random), (index % 2 == 0) ? NOT_A_NUMBER : 123.f};
      denoised[1][index][1] += (place == TORCHES && index % 13 == 0) ? ENDLESS : 0.f;
      if (index % 17 == 0) denoised[0][index] = {-0.5f, 2.f, 1e6f, 0.f};
      const bool sky = !(view.positions[index][3] > 0.f);
      held[0][index] = {9.f, 9.f, 9.f, (place == REFLECT) ? ((index % 4 == 0) ? ((index % 8 == 0) ? 1.f : 0.f) : (0.2f + 0.8f * uniform(random))) : (sky ? 0.f : 7.f)};
      held[1][index] = {9.f, 9.f, 9.f, 6.f};
    }
    RrgConstants constants = ConstantsOf(view, inputs, place);
    if (turn != place) constants.flags |= RRG_VIEW_DOWN_Z;
    const Packed packed = suite.Pack(suite.pack[place], place, inputs, constants);
    const auto shown = Finish(suite, place, packed, constants, denoised, held);
    size_t wrong = 0;
    size_t sky_wrong = 0;
    size_t alpha_wrong = 0;
    size_t noisy_wrong = 0;
    size_t sky_in = 0;
    const auto off = [](double got, double wanted) { return !(std::abs(got - wanted) <= 1e-5 * std::max(1.0, std::abs(wanted))); };
    for (size_t index = 0; index < inputs.Texels(); ++index) {
      const bool sky = !(view.positions[index][3] > 0.f);
      const Float4& first = denoised[0][index];
      const Float4& second = denoised[1][index];
      // The sample's values of a ray that met nothing.
      if (sky && (place == TRACE || place == REFLECT)) sky_in += (packed.open[index] != 255) ? 1 : 0;
      if (sky && (place == BOUNCE || place == REFLECT)) sky_in += (packed.light[index] != Half4{0, 0, 0, 0x7BFF}) ? 1 : 0;
      if (place == TRACE) {
        if (sky) {
          sky_wrong += (shown[0][index][0] != 1.f || shown[1][index][0] != 1.f) ? 1 : 0;
          continue;
        }
        const double sun = std::isfinite(first[0]) ? std::clamp(first[0], 0.f, 1.f) : ((index % 3 == 0) ? 0.f : 1.f);
        const double ambient = std::isfinite(second[0]) ? std::clamp(second[0], 0.f, 1.f) : (packed.open[index] / 255.f);
        size_t& counter = (std::isfinite(first[0]) && std::isfinite(second[0])) ? wrong : noisy_wrong;
        counter += (off(shown[0][index][0], sun) || off(shown[1][index][0], ambient)) ? 1 : 0;
        continue;
      }
      if (sky) {
        const bool kept = std::memcmp(&shown[0][index], &held[0][index], sizeof(Float4)) == 0;
        sky_wrong += (!kept || (place == REFLECT && shown[1][index][0] != 1.f) || (place == TORCHES && std::memcmp(&shown[1][index], &held[1][index], sizeof(Float4)) != 0)) ? 1 : 0;
        continue;
      }
      alpha_wrong += (shown[0][index][3] != held[0][index][3] || (place == TORCHES && shown[1][index][3] != held[1][index][3])) ? 1 : 0;
      const bool finite = std::isfinite(first[0]) && std::isfinite(first[1]) && std::isfinite(first[2]);
      for (size_t k = 0; k < 3; ++k) {
        double wanted = finite ? std::clamp(first[k], 0.f, 65504.f) : FromHalf(packed.light[index][k]);
        if (place == REFLECT) wanted = (index % 4 != 0 && held[0][index][3] > 0.f) ? std::min(wanted / held[0][index][3], 65504.0) : 0.0;
        (finite ? wrong : noisy_wrong) += off(shown[0][index][k], wanted) ? 1 : 0;
      }
      if (place == REFLECT) {
        const double wanted = (index % 4 != 0) ? 1.0 : (std::isfinite(second[0]) ? std::clamp(second[0], 0.f, 1.f) : (packed.open[index] / 255.f));
        (std::isfinite(second[0]) ? wrong : noisy_wrong) += off(shown[1][index][0], wanted) ? 1 : 0;
      }
      if (place == TORCHES) {
        const bool second_finite = std::isfinite(second[0]) && std::isfinite(second[1]) && std::isfinite(second[2]);
        for (size_t k = 0; k < 3; ++k) (second_finite ? wrong : noisy_wrong) += off(shown[1][index][k], second_finite ? std::clamp(second[k], 0.f, 65504.f) : FromHalf(packed.second_light[index][k])) ? 1 : 0;
      }
    }
    Row(wrong == 0, "finish", "%s: %zu values off", PLACES[place], wrong);
    Row(noisy_wrong == 0, "finish not finite", "%s: %zu values are not the noisy pixel's", PLACES[place], noisy_wrong);
    Row(sky_wrong == 0, "finish sky", "%s: %zu sky texels wrong", PLACES[place], sky_wrong);
    Row(sky_in == 0, "sky signals", "%s: %zu sky texels hold more than a ray that met nothing", PLACES[place], sky_in);
    Row(alpha_wrong == 0, "finish alpha", "%s: %zu alphas not kept", PLACES[place], alpha_wrong);
  }
}

void TestMaterial(Suite& suite) {
  std::mt19937 random(12);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  Inputs inputs = Flat(320, 180);
  inputs.f0.resize(inputs.Pixels());
  std::array<std::vector<Float4>, 2> held;
  held[0].resize(inputs.Texels());
  held[1].assign(inputs.Texels(), Float4{});
  std::vector<uint8_t> kind(inputs.Texels());  // 0, 1: with its material; 2: water; 3: without it (the game's look)
  for (size_t index = 0; index < inputs.Texels(); ++index) {
    kind[index] = static_cast<uint8_t>(index % 4);
    for (size_t k = 0; k < 3; ++k) {
      // A channel in four without any albedo, a few between it and the floor.
      const float albedo = uniform(random);
      inputs.specular[index][k] = (index / 4 % 4 == k) ? 0.f : ((index % 7 == 0) ? (albedo * 0.02f) : albedo);
      inputs.first[index][k] = std::exp2(uniform(random) * 12.f - 6.f);
    }
    inputs.first[index][3] = 5.f;
    inputs.f0[index] = {0.2f, 0.2f, 0.2f, (kind[index] == 2) ? 1.f : 0.f};
    held[0][index] = {9.f, 9.f, 9.f, (kind[index] < 2) ? 2.f : 1.f};
  }
  RrgConstants constants = FlatConstants(inputs, REFLECT);
  const Packed without = suite.Pack(suite.pack[REFLECT], REFLECT, inputs, constants);
  size_t untouched = 0;
  for (size_t index = 0; index < inputs.Texels(); ++index) {
    for (size_t k = 0; k < 3; ++k) untouched += (std::abs(FromHalf(without.light[index][k]) - inputs.first[index][k]) > HalfStep(inputs.first[index][k])) ? 1 : 0;
  }
  Row(untouched == 0, "material flag", "without the flag %zu values are not the rays'", untouched);
  constants.flags |= RRG_REFLECT_MATERIAL;
  const Packed packed = suite.Pack(suite.pack[REFLECT], REFLECT, inputs, constants);
  const auto root = [&](size_t index, size_t k) { return static_cast<double>((packed.specular[index] >> (10 * k)) & 1023u) / 1023.0; };
  const auto divided = [&](size_t index, size_t k) { return (kind[index] == 2) ? 1.0 : std::max(root(index, k) * root(index, k), 0.01); };
  size_t pack_wrong = 0;
  size_t albedo_wrong = 0;
  for (size_t index = 0; index < inputs.Texels(); ++index) {
    for (size_t k = 0; k < 3; ++k) {
      albedo_wrong += (std::abs(root(index, k) - std::sqrt(inputs.specular[index][k])) > 0.6 / 1023.0) ? 1 : 0;
      const double wanted = inputs.first[index][k] / divided(index, k);
      pack_wrong += (std::abs(FromHalf(packed.light[index][k]) - wanted) > (HalfStep(wanted) + wanted * 1e-5)) ? 1 : 0;
    }
  }
  Row(albedo_wrong == 0, "material pack", "%zu stored albedos off", albedo_wrong);
  Row(pack_wrong == 0, "material pack", "%zu values are not the light over the stored albedo", pack_wrong);
  std::array<std::vector<Float4>, 2> denoised = {std::vector<Float4>(inputs.Texels()), std::vector<Float4>(inputs.Texels())};
  for (const bool ones : {false, true}) {
    for (size_t index = 0; index < inputs.Texels(); ++index) {
      for (size_t k = 0; k < 3; ++k) denoised[0][index][k] = ones ? 1.f : FromHalf(packed.light[index][k]);
    }
    const auto shown = Finish(suite, REFLECT, packed, constants, denoised, held);
    size_t wrong = 0;
    size_t alpha_wrong = 0;
    for (size_t index = 0; index < inputs.Texels(); ++index) {
      alpha_wrong += (shown[0][index][3] != held[0][index][3]) ? 1 : 0;
      // Without the material the finish hands the denoiser's light on: the pack divided the game's look here all the same.
      for (size_t k = 0; k < 3; ++k) {
        double wanted = denoised[0][index][k];
        if (kind[index] < 2) wanted = ones ? divided(index, k) : inputs.first[index][k];
        wrong += (std::abs(shown[0][index][k] - wanted) > (wanted * (ones ? 1e-5 : 1.0 / 1000.0))) ? 1 : 0;
      }
    }
    Row(wrong == 0 && alpha_wrong == 0, ones ? "material finish" : "material round trip", "%s: %zu values off, %zu marks not kept", ones ? "a light of 1" : "nothing between pack and finish", wrong, alpha_wrong);
  }
}

struct Verdict {
  uint32_t lit = 0;
  uint32_t black = 0;
  uint32_t dim_enough = 0;
  uint32_t all_lit = 0;
  double not_finite = 0.0;
  uint32_t enough = 16;  // the host's; 256: the design's first number
  bool Switches() const { return not_finite > 0.001 || (lit >= enough && black >= 0.9 * lit) || (dim_enough >= enough && all_lit >= 0.9 * dim_enough); }
};

// The host's judgement (rrg_place.hpp has the real one): 16 tiles, an eighth of a tile's pixels, a light against the median
// tile. `first`: as design_r3.md 7 words it, 256 tiles, half of one, against the mean.
Verdict Judge(const std::vector<RrgTile>& tiles, size_t slot, const std::array<uint32_t, 2>& size, uint32_t frames, bool light, bool first) {
  Verdict verdict = {.enough = first ? 256u : 16u};
  const uint32_t tile_pixels = ((size[0] + RRG_TILES_X - 1) / RRG_TILES_X) * ((size[1] + RRG_TILES_Y - 1) / RRG_TILES_Y);
  double input = 0.0;
  double pixels = 0.0;
  double not_finite = 0.0;
  for (size_t tile = 0; tile < RRG_TILES; ++tile) {
    const RrgTile& sums = tiles[(slot * RRG_TILES) + tile];
    input += sums.input_sum;
    pixels += sums.pixels;
    not_finite += sums.not_finite;
  }
  verdict.not_finite = not_finite / std::max(pixels, 1.0);
  const uint32_t share = first ? 2 : 8;
  double usual = input / std::max(pixels, 1.0);
  if (!first) {
    std::vector<double> means;
    for (size_t tile = 0; tile < RRG_TILES; ++tile) {
      const RrgTile& sums = tiles[(slot * RRG_TILES) + tile];
      if (sums.pixels != 0 && sums.pixels * share >= tile_pixels * frames) means.push_back(sums.input_sum / sums.pixels);
    }
    std::ranges::sort(means);
    usual = means.empty() ? 0.0 : means[means.size() / 2];
  }
  for (size_t tile = 0; tile < RRG_TILES; ++tile) {
    const RrgTile& sums = tiles[(slot * RRG_TILES) + tile];
    if (sums.pixels * share < tile_pixels * frames || sums.pixels == 0) continue;
    const double in = sums.input_sum / sums.pixels;
    const double out = sums.output_sum / sums.pixels;
    if (light ? (in >= usual / 100.0 && in > 0.0) : (in >= 0.2)) {
      ++verdict.lit;
      verdict.black += (out < in / 100.0) ? 1 : 0;
    }
    if (!light && in < 0.8) {
      ++verdict.dim_enough;
      verdict.all_lit += (out >= 0.99) ? 1 : 0;
    }
  }
  return verdict;
}

// Packed inputs made by hand (R8, R16F and R10G10B10A2 as the pack leaves them) and outputs, through the check.
struct Picture {
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<float> depth;
  std::vector<Float4> normals;
  std::array<std::vector<Float4>, 2> input;
  std::array<std::vector<Float4>, 2> output;
};

void RunCheck(Suite& suite, const Picture& picture, uint32_t signals, bool first, const Texture& tiles, uint32_t flags = 0) {
  const auto plane = [&](const std::vector<Float4>& texels) { return suite.card.Make(picture.width, picture.height, DXGI_FORMAT_R32G32B32A32_FLOAT, texels.data()); };
  const std::array<Texture, 5> textures = {plane(picture.output[0]), plane(picture.output[1]), plane(picture.input[0]), plane(picture.input[1]), plane(picture.normals)};
  const Texture depth = suite.card.Make(picture.width, picture.height, DXGI_FORMAT_R32_FLOAT, picture.depth.data());
  RrgConstants constants = {};
  constants.size = {picture.width, picture.height};
  constants.signals = signals;
  constants.flags = flags | (first ? RRG_CHECK_FIRST : 0u);
  suite.card.Run(suite.check, Settings{}, constants, {{"t40", textures.data()}, {"t41", textures.data() + 1}, {"t42", textures.data() + 2}, {"t43", textures.data() + 3}, {"t44", &depth}, {"t46", textures.data() + 4}, {"u0", &tiles}}, RRG_TILES_X, RRG_TILES_Y);
}

void TestCheck(Suite& suite) {
  std::mt19937 random(11);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  const Texture tiles = suite.card.Make(2 * RRG_TILES, sizeof(RrgTile), DXGI_FORMAT_UNKNOWN);
  for (const std::array<uint32_t, 2>& size : std::to_array<std::array<uint32_t, 2>>({{3840, 2160}, {1280, 720}, {960, 540}, {640, 360}, {480, 270}, {1477, 831}, {370, 208}, {320, 180}, {64, 36}, {33, 17}, {1, 1}})) {
    for (const size_t place : {TRACE, BOUNCE, REFLECT, TORCHES}) {
      if (size[0] > (quiet ? 500 : 2000) && (quiet || place != TRACE)) continue;
      const uint32_t signals = SIGNALS[place];
      const size_t count = static_cast<size_t>(size[0]) * size[1];
      std::vector<RrgTile> wanted(static_cast<size_t>(2) * RRG_TILES);
      std::vector<double> sums(wanted.size() * 2, 0.0);
      const uint32_t tile_width = (size[0] + RRG_TILES_X - 1) / RRG_TILES_X;
      const uint32_t tile_height = (size[1] + RRG_TILES_Y - 1) / RRG_TILES_Y;
      for (int frame = 0; frame < 3; ++frame) {
        if (frame == 0 || frame == 2) {
          // A FIRST frame forgets what was there (frame 0: the buffer's garbage; 2: two frames' sums).
          std::ranges::fill(wanted, RrgTile{});
          std::ranges::fill(sums, 0.0);
        }
        Picture picture = {.width = size[0], .height = size[1]};
        picture.depth.resize(count);
        picture.normals.resize(count);
        for (size_t part = 0; part < 2; ++part) {
          picture.input[part].resize(count);
          picture.output[part].resize(count);
        }
        for (size_t index = 0; index < count; ++index) {
          picture.depth[index] = ((frame == 1) ? -1.f : 1.f) * ((uniform(random) < 0.2f) ? 65504.f : (uniform(random) * 60000.f));  // 1: a view along -z
          const bool left_out = uniform(random) < 0.5f;
          picture.normals[index] = {0.5f, 0.5f, 0.3f, left_out ? (1.f / 3.f) : 0.f};
          for (size_t part = 0; part < 2; ++part) {
            picture.input[part][index] = {uniform(random), uniform(random), uniform(random), 5.f};
            picture.output[part][index] = {uniform(random), uniform(random), uniform(random), NOT_A_NUMBER};
            if (uniform(random) < 0.1f) picture.output[part][index][index % 3] = (index % 2 == 0) ? NOT_A_NUMBER : ENDLESS;
          }
          if (place == TRACE) picture.input[0][index][0] = (uniform(random) < 0.5f) ? 65504.f : (uniform(random) * 900.f);
          if (std::abs(picture.depth[index]) > RRG_LARGEST_DEPTH) continue;
          const size_t tile = ((index / size[0]) / tile_height) * RRG_TILES_X + ((index % size[0]) / tile_width);
          for (size_t part = 0; part < 2; ++part) {
            if (part == 1 && place == BOUNCE) continue;
            if (place == REFLECT && left_out != (part == 1)) continue;
            const bool light = place == BOUNCE || place == TORCHES || (place == REFLECT && part == 0);
            const Float4& in = picture.input[part][index];
            const Float4& out = picture.output[part][index];
            const size_t slot = (part * RRG_TILES) + tile;
            ++wanted[slot].pixels;
            sums[slot * 2] += light ? ((static_cast<double>(in[0]) + in[1] + in[2]) / 3.0) : ((place == TRACE && part == 0) ? ((in[0] >= 65504.f) ? 1.0 : 0.0) : in[0]);
            if (light ? (std::isfinite(out[0]) && std::isfinite(out[1]) && std::isfinite(out[2])) : std::isfinite(out[0])) {
              sums[slot * 2 + 1] += light ? ((static_cast<double>(out[0]) + out[1] + out[2]) / 3.0) : out[0];
            } else {
              ++wanted[slot].not_finite;
            }
          }
        }
        RunCheck(suite, picture, signals, frame != 1, tiles);
        const std::vector<RrgTile> got = suite.card.Read<RrgTile>(tiles);
        size_t counts_wrong = 0;
        double worst = 0.0;
        for (size_t slot = 0; slot < got.size(); ++slot) {
          counts_wrong += (got[slot].pixels != wanted[slot].pixels || got[slot].not_finite != wanted[slot].not_finite) ? 1 : 0;
          const double in = std::abs(got[slot].input_sum - sums[slot * 2]) / std::max(sums[slot * 2], 1e-3);
          const double out = std::abs(got[slot].output_sum - sums[slot * 2 + 1]) / std::max(sums[slot * 2 + 1], 1e-3);
          for (const double error : {in, out}) worst = (error <= worst) ? worst : error;
        }
        if (counts_wrong != 0 || !(worst <= 1e-4) || frame == 2) {
          Row(counts_wrong == 0 && worst <= 1e-4, "check", "%s, %u x %u, frame %d: %zu tiles' counts wrong, sums within %.1e", PLACES[place], size[0], size[1], frame, counts_wrong, worst);
        }
      }
    }
  }
  if (quiet) return;  // no planted fault is the self-check's alone
  // The six bad pictures and a good one, 8 frames summed, by the design's bars.
  // The last two in the reflections alone: 1 / 16 of the pixels hold their light, as on land.
  const std::array<const char*, 9> names = {"good", "black", "not a number", "all lit", "frozen", "4 x bright", "shifted", "good, few pixels", "black light, few pixels"};
  for (const std::array<uint32_t, 2>& size : std::to_array<std::array<uint32_t, 2>>({{640, 360}, {1280, 720}, {3840, 2160}})) {
    for (const size_t place : {TRACE, BOUNCE, REFLECT}) {
      if (size[0] > 2000 && place != TRACE) continue;
      for (size_t kind = 0; kind < ((place == REFLECT) ? names.size() : 7); ++kind) {
        const uint32_t frames = (size[0] > 640) ? 1 : 8;  // the larger ones: the sums are the same kind
        for (uint32_t frame = 0; frame < frames; ++frame) {
          Picture picture = {.width = size[0], .height = size[1]};
          const size_t count = static_cast<size_t>(size[0]) * size[1];
          picture.depth.assign(count, 20.f);
          picture.normals.assign(count, {});
          for (size_t part = 0; part < 2; ++part) {
            picture.input[part].resize(count);
            picture.output[part].resize(count);
          }
          for (uint32_t y = 0; y < size[1]; ++y) {
            for (uint32_t x = 0; x < size[0]; ++x) {
              const size_t index = (static_cast<size_t>(y) * size[0]) + x;
              // Shadows' and lights' shapes over the picture, moving a little each frame; the top tenth is sky.
              const auto shape = [&](float move) { return 0.5f + 0.5f * std::sin((static_cast<float>(x) / static_cast<float>(size[0]) * 25.f) + move) * std::sin((static_cast<float>(y) / static_cast<float>(size[1]) * 17.f) + move); };
              const float truth = shape(static_cast<float>(frame) * 0.02f);
              if (y * 10 < size[1]) picture.depth[index] = 65504.f;
              const uint32_t block = size[0] / 16;
              if (place == REFLECT && (kind < 7 ? (x / 80) % 2 == 0 : (x / block) % 4 != 0 || (y / block) % 4 != 1)) picture.normals[index][3] = 1.f / 3.f;
              float shown = truth;
              if (kind == 1) shown = 0.f;
              if (kind == 2 && index % 50 == 0) shown = NOT_A_NUMBER;
              if (kind == 3) shown = 1.f;
              if (kind == 4) shown = shape(-0.6f);
              if (kind == 5) shown = std::min(truth * 4.f, (place == BOUNCE) ? 1e9f : 65504.f);
              if (kind == 6) shown = shape(0.8f);
              const float noise = uniform(random);
              for (size_t part = 0; part < 2; ++part) {
                const bool light = place == BOUNCE || (place == REFLECT && part == 0);
                const float noisy = light ? (truth * 2.f * noise) : ((noise < truth) ? 1.f : 0.f);
                const float in = (place == TRACE && part == 0) ? ((noisy > 0.f) ? 65504.f : 5.f) : noisy;
                const float out = (kind == 8 && part == 0) ? 0.f : (light || !(shown > 1.f)) ? shown : 1.f;
                picture.input[part][index] = {in, in, in, 0.f};
                picture.output[part][index] = {out, out, out, 0.f};
              }
            }
          }
          RunCheck(suite, picture, SIGNALS[place], frame == 0, tiles);
        }
        const std::vector<RrgTile> got = suite.card.Read<RrgTile>(tiles);
        for (size_t part = 0; part < ((place == BOUNCE) ? 1u : 2u); ++part) {
          const bool light = place == BOUNCE || (place == REFLECT && part == 0);
          const Verdict verdict = Judge(got, part, size, frames, light, false);
          // A light that is all white is no fault the bars know; 4 x a share is cut at 1.
          const bool must = kind == 1 || kind == 2 || (kind == 3 && !light) || (kind == 8 && part == 0);
          Row(verdict.Switches() == must, "self-check", "%s signal %zu, %u x %u, %s: %s (%u lit tiles, %u black, %u of %u all lit, not finite %.4f)", PLACES[place], part + 1, size[0], size[1], names[kind], verdict.Switches() ? "switches" : "stays", verdict.lit, verdict.black, verdict.all_lit, verdict.dim_enough, verdict.not_finite);
          // The first numbers beside them: the same but for the black light that few pixels hold, which they never saw.
          const Verdict first = Judge(got, part, size, frames, light, true);
          Row(first.Switches() == (must && kind != 8), "self-check, first numbers", "%s signal %zu, %u x %u, %s: %s (%u lit tiles, %u black)", PLACES[place], part + 1, size[0], size[1], names[kind], first.Switches() ? "switches" : "stays", first.lit, first.black);
        }
      }
    }
  }
}

// recording.py's file: "RRGS", width, height, flags (1: the jitter has a bar, 2: motion follows, 4: last
// frame's depth has none), metres a unit, jitter (2),
// camera (4), both cameras' registers (32), positions (4 floats a pixel), last frame's view z in metres, motion (2 floats).
bool TestRecording(Suite& suite, const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::array<char, 4> magic = {};
  std::array<uint32_t, 3> head = {};
  std::array<float, 7 + 32> numbers = {};
  file.read(magic.data(), sizeof(magic));
  file.read(reinterpret_cast<char*>(head.data()), sizeof(head));
  file.read(reinterpret_cast<char*>(numbers.data()), sizeof(numbers));
  if (!file || std::memcmp(magic.data(), "RRGS", 4) != 0) return false;
  View view = {.name = path.substr(path.find_last_of("\\/") + 1), .width = head[0], .height = head[1], .metres = numbers[0], .jitter = {numbers[1], numbers[2]}};
  std::memcpy(view.camera.data(), numbers.data() + 3, sizeof(view.camera));
  std::memcpy(view.now.data(), numbers.data() + 7, sizeof(view.now));
  std::memcpy(view.before.data(), numbers.data() + 23, sizeof(view.before));
  const size_t count = static_cast<size_t>(view.width) * view.height;
  view.positions.resize(count);
  view.depth_before.resize(count);
  file.read(reinterpret_cast<char*>(view.positions.data()), static_cast<std::streamsize>(count * sizeof(Float4)));
  file.read(reinterpret_cast<char*>(view.depth_before.data()), static_cast<std::streamsize>(count * sizeof(float)));
  if ((head[2] & 2u) != 0) {
    std::vector<std::array<float, 2>> motion(count);
    file.read(reinterpret_cast<char*>(motion.data()), static_cast<std::streamsize>(count * sizeof(motion[0])));
    view.motion.resize(count);
    for (size_t index = 0; index < count; ++index) view.motion[index] = {motion[index][0], motion[index][1]};
  }
  if (!file) return false;
  MeasureView(suite, view, false, (head[2] & 1u) != 0, (head[2] & 4u) == 0);
  // The whole frame again in units of 25 m.
  View units = view;
  units.metres = 25.0;
  for (Float4& position : units.positions) {
    for (float& value : position) value *= 0.04f;
  }
  for (float& value : units.camera) value *= 0.04f;
  for (Registers* rows : {&units.now, &units.before}) {
    for (Float4& row : *rows) row[3] *= 0.04f;
  }
  const Inputs inputs = InputsOf(view, TRACE, 1);
  const Inputs rewritten = InputsOf(units, TRACE, 1);
  const Packed here = suite.Pack(suite.pack[TRACE], TRACE, inputs, ConstantsOf(view, inputs, TRACE));
  const Packed there = suite.Pack(suite.pack[TRACE], TRACE, rewritten, ConstantsOf(units, rewritten, TRACE));
  std::vector<double> errors;
  for (size_t index = 0; index < count; ++index) errors.push_back(std::abs(static_cast<double>(here.depth[index]) - there.depth[index]) / here.depth[index]);
  Row(Quantile(errors, 0.99) <= 1e-4, "campaign", "%s in units of 25 m: depth within %.2e at 99 %%, %.2e at most", view.name.c_str(), Quantile(errors, 0.99), Quantile(errors, 1.0));
  const SentCamera sent = CameraOf(units.now, 25.0, 25.0);
  const std::array<double, 2> jitter = SentJitter(units, 1);
  Row(Measure(units, there, 1, sent, jitter, false).amd_depth_99 <= 1e-4, "campaign", "%s: AMD's depth from the scaled projection", view.name.c_str());
  Control(Measure(units, there, 1, CameraOf(units.now, 25.0, 1.0), jitter, false).amd_depth_99 > 1e-4, "campaign", "the metres missing in the projection");
  Control(Measure(units, there, 1, CameraOf(units.now, 1.0, 25.0), jitter, false).position_99 > 10.0 * Measure(units, there, 1, sent, jitter, false).position_99, "campaign", "the metres missing in the view");
  return true;
}

// AMD's checkerboard: a pixel is traced where (x ^ y) & 1 is the origin, its value lies at (x >> 1, y) (denoising.md 2.5.1; S
// PathTracing.cs.hlsl:383-386, 524-533); our fallback and self-check take it for both pixels of its pair.
void TestCheckerboard(Suite& suite) {
  std::mt19937 random(12);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  const Texture tiles = suite.card.Make(2 * RRG_TILES, sizeof(RrgTile), DXGI_FORMAT_UNKNOWN);
  for (const uint32_t origin : {0u, 1u}) {
    Inputs inputs = Flat(320, 180);
    const size_t count = inputs.Texels();
    for (size_t index = 0; index < count; ++index) {
      inputs.second[index] = {uniform(random)};
      if (index % 7 == 0) inputs.positions[index][3] = 0.f;  // the sky
    }
    RrgConstants constants = FlatConstants(inputs, TRACE);
    constants.flags |= RRG_CHECKERBOARD | (origin != 0 ? RRG_CHECKERBOARD_ODD : 0u);
    const Packed packed = suite.Pack(suite.pack[TRACE], TRACE, inputs, constants);
    const std::vector<Float4> broken(count, Float4{NOT_A_NUMBER, 0.f, 0.f, 0.f});
    const std::vector<Float4> held(count, Float4{9.f, 9.f, 9.f, 9.f});
    const auto shown = Finish(suite, TRACE, packed, constants, {broken, broken}, {held, held});
    Picture picture = {.width = inputs.width, .height = inputs.height, .depth = std::vector<float>(count, 10.f), .normals = std::vector<Float4>(count, Float4{0.5f, 0.5f, 0.3f, 0.f})};
    picture.input = {held, std::vector<Float4>(count, Float4{77.f, 0.f, 0.f, 0.f})};  // the right half is nobody's
    picture.output = {held, held};
    size_t pack_wrong = 0;
    size_t shown_wrong = 0;
    double sum = 0.0;
    for (size_t index = 0; index < count; ++index) {
      const size_t x = index % inputs.width;
      const size_t y = index / inputs.width;
      const size_t traced = (y * inputs.width) + (x & ~size_t{1}) + ((y ^ origin) & 1u);
      const size_t at = (y * inputs.width) + (x / 2);
      const double wanted = (traced % 7 == 0) ? 1.0 : inputs.second[traced][0];
      pack_wrong += (std::abs(packed.open[at] - (wanted * 255.0)) > 0.6) ? 1 : 0;
      shown_wrong += (std::abs(shown[1][index][0] - ((index % 7 == 0) ? 1.0 : (packed.open[at] / 255.0))) > 1e-5) ? 1 : 0;
      picture.input[1][at] = {static_cast<float>(wanted)};
      sum += wanted;
    }
    RunCheck(suite, picture, SIGNALS[TRACE], true, tiles, RRG_CHECKERBOARD);
    const std::vector<RrgTile> got = suite.card.Read<RrgTile>(tiles);
    double got_sum = 0.0;
    for (size_t tile = 0; tile < RRG_TILES; ++tile) got_sum += got[RRG_TILES + tile].input_sum;
    Row(pack_wrong == 0, "checkerboard pack", "origin %u: %zu texels are not their pair's traced pixel", origin, pack_wrong);
    Row(shown_wrong == 0, "checkerboard finish", "origin %u: %zu texels do not fall back to their pair's", origin, shown_wrong);
    Row(std::abs(got_sum - sum) <= 1e-3 * sum, "checkerboard check", "origin %u: the noisy sum %.1f, %.1f wanted", origin, got_sum, sum);
  }
}

constexpr std::array<std::pair<const char*, void (*)(Suite&)>, 15> GROUPS = {{{"bindings", TestBindings}, {"normals", TestNormals}, {"guides", TestGuides}, {"shine", TestShineNoise}, {"signals", TestSignals}, {"extremes", TestExtremes}, {"scene", TestScene}, {"campaign", TestCampaign}, {"smoke", TestSmoke}, {"reflect", TestReflect}, {"finish", TestFinish}, {"material", TestMaterial}, {"check", TestCheck}, {"checkerboard", TestCheckerboard}, {"small", TestSmall}}};

// Planted faults: a changed shader, and the row of a group that must fail with it. `places`: the builds the group runs.
struct Mutant {
  const char* row;
  const char* group;
  const char* file;
  std::vector<size_t> places;
  const char* before;
  const char* after;
};

const std::vector<Mutant> MUTANTS = {
    // The depth and the motion.
    {"depth", "small", "rt_rrg_pack.hlsl", {TRACE}, "view_z = dot(world, rrg.view_projection[3]);", "view_z = position.w;"},
    {"depth", "small", "rt_rrg_pack.hlsl", {TRACE}, "clamp(view_z * rrg.metres_per_unit, 1.f - RRG_FAR, RRG_FAR - 1.f)", "clamp(view_z, 1.f - RRG_FAR, RRG_FAR - 1.f)"},
    {"extremes", "extremes", "rt_rrg_pack.hlsl", {TRACE}, "clamp(view_z * rrg.metres_per_unit, 1.f - RRG_FAR, RRG_FAR - 1.f)", "min(view_z * rrg.metres_per_unit, RRG_FAR - 1.f)"},
    {"depth", "small", "rt_rrg_pack.hlsl", {TRACE}, "packed_depth[id.xy] = ahead * RRG_FAR;", "packed_depth[id.xy] = 0.f;"},
    {"depth", "small", "rt_rrg_pack.hlsl", {BOUNCE}, "id.xy * rrg.scale + rrg.scale / 2u", "id.xy * rrg.scale"},
    {"far surface", "signals", "rt_rrg_pack.hlsl", {TRACE}, "RRG_FAR - 1.f)", "RRG_FAR)"},
    {"motion", "small", "rt_rrg_pack.hlsl", {TRACE}, "(before.xy / before.z - now.xy / now.z)", "(now.xy / now.z - before.xy / before.z)"},
    {"motion", "small", "rt_rrg_pack.hlsl", {TRACE}, "* float2(0.5f, -0.5f)", "* float2(0.5f, 0.5f)"},
    {"motion", "small", "rt_rrg_pack.hlsl", {TRACE}, "* (float2(rrg.render_size) / grid_pixels)", "* float2(rrg.render_size)"},
    {"motion", "small", "rt_rrg_pack.hlsl", {BOUNCE}, "float2(rrg.size * rrg.scale)", "float2(rrg.size)"},
    {"game motion", "small", "rt_rrg_pack.hlsl", {TRACE}, "game_motion[pixel].xy / grid_pixels", "game_motion[pixel].xy"},
    {"game motion", "small", "rt_rrg_pack.hlsl", {TRACE}, "game_motion[pixel].xy / grid_pixels", "-game_motion[pixel].xy / grid_pixels"},
    {"motion back", "small", "rt_rrg_pack.hlsl", {TRACE}, "motion.z = ahead * (((rrg.flags & RRG_GAME_DEPTH) != 0u) ? game_motion[pixel].z : (before.z - now.z)) * rrg.metres_per_unit;", "motion.z = 0.f;"},
    {"motion back", "small", "rt_rrg_pack.hlsl", {TRACE}, "motion.z = ahead * (((rrg.flags & RRG_GAME_DEPTH) != 0u) ? game_motion[pixel].z : (before.z - now.z)) * rrg.metres_per_unit;", "motion.z = (now.z - before.z) * rrg.metres_per_unit;"},
    {"motion back", "small", "rt_rrg_pack.hlsl", {TRACE}, "motion.z = ahead * (((rrg.flags & RRG_GAME_DEPTH) != 0u) ? game_motion[pixel].z : (before.z - now.z)) * rrg.metres_per_unit;", "motion.z = before.z - now.z;"},
    {"game depth", "small", "rt_rrg_pack.hlsl", {TRACE}, "((rrg.flags & RRG_GAME_DEPTH) != 0u) ? game_motion[pixel].z : (before.z - now.z)", "before.z - now.z"},
    {"game depth", "small", "rt_rrg_pack.hlsl", {BOUNCE}, "? game_motion[pixel].z :", "? game_motion[pixel].z / rrg.metres_per_unit :"},
    {"down z", "small", "rt_rrg_pack.hlsl", {TRACE}, "= ahead * clamp(", "= clamp("},
    {"down z", "small", "rt_rrg_pack.hlsl", {TRACE}, "packed_depth[id.xy] = ahead * RRG_FAR;", "packed_depth[id.xy] = RRG_FAR;"},
    {"down z", "small", "rt_rrg_pack.hlsl", {TRACE}, "motion.z = ahead * (", "motion.z = ("},
    {"extremes rules", "extremes", "rt_rrg_pack.hlsl", {TRACE}, "all(isfinite(motion)) ? clamp(motion, -RRG_FAR, RRG_FAR) : 0.f, 0.f)", "clamp(motion, -RRG_FAR, RRG_FAR), 0.f)"},
    {"extremes", "extremes", "rt_rrg_pack.hlsl", {TRACE}, "all(isfinite(motion)) ? clamp(motion, -RRG_FAR, RRG_FAR) : 0.f, 0.f)", "motion, 0.f)"},
    {"finite tests", "bindings", "rt_rrg_pack.hlsl", {TRACE}, "precise float3 motion = 0.f;", "float3 motion = 0.f;"},
    {"finite tests", "bindings", "rt_rrg_pack.hlsl", {TRACE}, "precise float3 normal = NrdNormal(", "float3 normal = NrdNormal("},
    {"finite tests", "bindings", "rt_rrg_pack.hlsl", {BOUNCE}, "precise float3 normal = (dot", "float3 normal = (dot"},
    // The guides.
    {"normals", "normals", "rt_rrg_pack.hlsl", {BOUNCE}, "float4(0.5f * octahedron + 0.5f, roughness, material)", "float4(normal * 0.5f + 0.5f, material)"},
    {"normals", "normals", "rt_rrg_pack.hlsl", {BOUNCE}, "select(flattened > 0.f, 1.f, -1.f)", "sign(flattened)"},
    {"normals", "normals", "rt_rrg_pack.hlsl", {BOUNCE}, "0.5f * octahedron + 0.5f", "octahedron"},
    {"back's normal", "small", "rt_rrg_pack.hlsl", {TRACE}, "NrdNormal(guide, surface_normal, eye - position.xyz)", "((dot(guide, guide) > 0.5f) ? normalize(guide) : surface_normal)"},
    {"extremes rules", "extremes", "rt_rrg_pack.hlsl", {BOUNCE}, "(guides && all(isfinite(stored_guide))) ? stored_guide : 0.f", "stored_guide"},
    {"roughness", "guides", "rt_rrg_pack.hlsl", {BOUNCE}, "0.5f, roughness, material)", "0.5f, roughness * roughness, material)"},
    {"roughness", "guides", "rt_rrg_pack.hlsl", {REFLECT}, "roughness = sqrt(ReflectAlphaOf(roughness, squared_lobe));", ""},
    {"roughness", "guides", "rt_rrg_pack.hlsl", {REFLECT}, "roughness = sqrt(ReflectAlphaOf(roughness, squared_lobe));", "roughness = ReflectAlphaOf(roughness, squared_lobe);"},
    {"roughness", "guides", "rt_rrg_pack.hlsl", {BOUNCE}, "max(held, sqrt(ReflectAlphaOf(0.f, squared_lobe)))", "held"},
    {"roughness", "guides", "rt_rrg_pack.hlsl", {BOUNCE}, "ReflectAlphaOf(0.f, squared_lobe)", "LEAST_REFLECT_ALPHA"},
    {"roughness", "guides", "rt_rrg_pack.hlsl", {TRACE}, "sqrt(ReflectAlphaOf(held, squared_lobe))", "held"},
    {"specular albedo", "guides", "rt_rrg_pack.hlsl", {REFLECT}, "sqrt(specular_share)", "specular_share"},
    {"diffuse albedo", "guides", "rt_rrg_pack.hlsl", {BOUNCE}, "sqrt(HeldShare(guide_diffuse_albedo[pixel].rgb))", "HeldShare(guide_diffuse_albedo[pixel].rgb)"},
    {"specular albedo", "guides", "rt_rrg_pack.hlsl", {REFLECT}, "guide_specular_albedo[pixel]", "guide_diffuse_albedo[pixel]"},
    // Its noise: behind the root, a number for each colour, WIRING: every frame alike, in the reflections too.
    {"specular albedo", "guides", "rt_rrg_pack.hlsl", {BOUNCE}, "sqrt(saturate(abs(specular_share + dither)))", "saturate(abs(sqrt(specular_share) + dither))"},
    {"shine noise", "shine", "rt_rrg_pack.hlsl", {TRACE}, "const float dither = lerp(-1.f, 1.f, Random(uint4(id.xy, rrg.frame, DIM_RRG_ALBEDO))) / 1024.f;",
     "const float3 dither = lerp(-1.f, 1.f, float3(Random(uint4(id.xy, rrg.frame, DIM_RRG_ALBEDO)), Random(uint4(id.xy, rrg.frame, DIM_RRG_ALBEDO + 1u)), Random(uint4(id.xy, rrg.frame, DIM_RRG_ALBEDO + 2u)))) / 1024.f;"},
    {"shine noise", "shine", "rt_rrg_pack.hlsl", {TORCHES}, "Random(uint4(id.xy, rrg.frame, DIM_RRG_ALBEDO))", "Random(uint4(id.xy, 0u, DIM_RRG_ALBEDO))"},
    {"shine noise", "shine", "rt_rrg_pack.hlsl", {BOUNCE}, "sqrt(saturate(abs(specular_share + dither)))", "sqrt(specular_share)"},
    {"specular albedo", "guides", "rt_rrg_pack.hlsl", {REFLECT}, "round(1023.f * sqrt(specular_share)) / 1023.f",
     "sqrt(saturate(abs(specular_share + lerp(-1.f, 1.f, Random(uint4(id.xy, rrg.frame, DIM_RRG_ALBEDO))) / 1024.f)))"},
    // The signals.
    {"bounce miss", "signals", "rt_rrg_pack.hlsl", {BOUNCE}, "met ? HitMetres(hit) : RRG_FAR", "HitMetres(hit)"},
    {"bounce miss", "signals", "rt_rrg_pack.hlsl", {BOUNCE}, "met ? HitMetres(hit) : RRG_FAR", "met ? HitMetres(hit) : 0.f"},
    {"bounce distance", "signals", "rt_rrg_pack.hlsl", {BOUNCE}, "hit < rrg.first_range *", "hit * rrg.metres_per_unit < rrg.first_range *"},
    {"bounce distance", "signals", "rt_rrg_pack.hlsl", {BOUNCE}, "met ? HitMetres(hit) : RRG_FAR", "met ? hit : RRG_FAR"},
    {"bounce miss", "signals", "rt_rrg_pack.hlsl", {BOUNCE}, "rrg.first_range * (1.f - 1.f / 512.f)", "rrg.first_range"},
    {"far blocker", "signals", "rt_rrg_pack.hlsl", {TRACE}, "RRG_FARTHEST_HIT = 65472.f", "RRG_FARTHEST_HIT = 65504.f"},
    {"sun distance", "signals", "rt_rrg_pack.hlsl", {TRACE}, "packed_sun[id.xy] = open ? RRG_FAR : HitMetres(ray.y);", "packed_sun[id.xy] = open ? 0.f : HitMetres(ray.y);"},
    {"smoke", "smoke", "rt_rrg_pack.hlsl", {TRACE}, "open ? RRG_FAR : HitMetres(ray.y);", "RRG_FAR;"},
    {"smoke noise", "smoke", "rt_rrg_pack.hlsl", {TRACE}, "uint4(id.xy, rrg.frame, DIM_RRG_LEAF)", "uint4(id.xy, 0u, DIM_RRG_LEAF)"},
    {"smoke noise", "smoke", "rt_rrg_pack.hlsl", {TRACE}, "Random(uint4(id.xy, rrg.frame, DIM_RRG_LEAF))", "InterleavedGradientNoise(float2(id.xy) + 5.588238f * float(rrg.frame & 7u))"},
    {"reflect depth", "reflect", "rt_rrg_pack.hlsl", {REFLECT}, "packed_depth[id.xy] = ahead * clamp(", "packed_depth[id.xy] = (traced_light[id.xy].a < 0.f) ? RRG_FAR : clamp("},
    {"reflect type", "reflect", "rt_rrg_pack.hlsl", {REFLECT}, "light_left_out ? (float(RRG_MATERIAL_LIGHT_LEFT_OUT) / 3.f) : 0.f", "0.f"},
    {"reflect light", "reflect", "rt_rrg_pack.hlsl", {REFLECT}, "traced.a < RRG_FAR && !light_left_out", "traced.a < RRG_FAR"},
    {"reflect occlusion", "reflect", "rt_rrg_pack.hlsl", {REFLECT}, "(light_signal && !light_left_out) ? 1.f : HeldOcclusion", "HeldOcclusion"},
    {"specular occlusion alone", "signals", "rt_rrg_pack.hlsl", {REFLECT}, "light_signal = (rrg.signals & RRG_SIGNAL_INDIRECT_SPECULAR) != 0u", "light_signal = true"},
    {"extremes rules", "extremes", "rt_rrg.hlsli", {BOUNCE}, "all(isfinite(light)) ? clamp(light, 0.f, RRG_FAR) : 0.f", "clamp(light, 0.f, RRG_FAR)"},
    {"extremes", "extremes", "rt_rrg.hlsli", {BOUNCE}, "all(isfinite(light)) ? clamp(light, 0.f, RRG_FAR) : 0.f", "light"},
    // The finish.
    {"finish", "finish", "rt_rrg_finish.hlsl", {BOUNCE}, "Shown(denoised_light[id.xy].rgb, packed_light[id.xy].rgb), camera_distance", "Shown(denoised_light[id.xy].aaa, packed_light[id.xy].rgb), camera_distance"},
    {"finish alpha", "finish", "rt_rrg_finish.hlsl", {BOUNCE}, "packed_light[id.xy].rgb), camera_distance)", "packed_light[id.xy].rgb), 0.f)"},
    {"finish alpha", "finish", "rt_rrg_finish.hlsl", {REFLECT}, ": 0.f, share);", ": 0.f, 1.f);"},
    {"finish", "finish", "rt_rrg_finish.hlsl", {REFLECT}, "min(light / max(min(share, 1.f), 1e-3f), RRG_FAR)", "light"},
    // The light with its material: each end alone, the stored root for the albedo, the floor on one side only, the mark as a share, water.
    {"material pack", "material", "rt_rrg_pack.hlsl", {REFLECT}, "if (with_material) light /= RrgMaterial(albedo_root);", ""},
    {"material round trip", "material", "rt_rrg_pack.hlsl", {REFLECT}, "if (with_material) light /= RrgMaterial(albedo_root);", ""},
    {"material pack", "material", "rt_rrg_pack.hlsl", {REFLECT}, " && specular_f0_guide[pixel].a < 0.5f", ""},
    {"material flag", "material", "rt_rrg_pack.hlsl", {REFLECT}, "(rrg.flags & RRG_REFLECT_MATERIAL) != 0u && ", ""},
    {"material round trip", "material", "rt_rrg_pack.hlsl", {REFLECT}, "RrgMaterial(albedo_root)", "max(albedo_root * albedo_root, 1e-6f)"},
    {"material round trip", "material", "rt_rrg_finish.hlsl", {REFLECT}, "  if (share > 1.75f) light *= RrgMaterial(packed_specular_albedo[id.xy].rgb);\n", ""},
    {"material finish", "material", "rt_rrg_finish.hlsl", {REFLECT}, "RrgMaterial(packed_specular_albedo[id.xy].rgb)", "packed_specular_albedo[id.xy].rgb"},
    {"material finish", "material", "rt_rrg_finish.hlsl", {REFLECT}, "RrgMaterial(packed_specular_albedo[id.xy].rgb)", "(packed_specular_albedo[id.xy].rgb * packed_specular_albedo[id.xy].rgb)"},
    {"material finish", "material", "rt_rrg_finish.hlsl", {REFLECT}, "max(min(share, 1.f), 1e-3f)", "max(share, 1e-3f)"},
    {"finish", "finish", "rt_rrg_finish.hlsl", {REFLECT}, "holds_light ? 1.f : ", ""},
    {"finish", "finish", "rt_rrg_finish.hlsl", {REFLECT}, "holds_light && share > 0.f", "share > 0.f"},  // a pixel left out with share 1 keeps an older frame's light
    {"finish not finite", "finish", "rt_rrg_finish.hlsl", {TRACE, BOUNCE}, "all(isfinite(denoised)) ? HeldLight(denoised) : noisy", "HeldLight(denoised)"},
    {"finish sky", "finish", "rt_rrg_finish.hlsl", {TRACE}, "    visibility[id.xy] = 1.f;\n", ""},
    {"finish sky", "finish", "rt_rrg_finish.hlsl", {BOUNCE}, "if (!(camera_distance > 0.f)) return;", ""},
    {"finish sky", "finish", "rt_rrg_finish.hlsl", {TRACE}, "return abs(packed_depth[pixel]) < RRG_FAR;", "return packed_depth[pixel] < RRG_FAR;"},
    {"finish sky", "finish", "rt_rrg_finish.hlsl", {REFLECT}, "if (abs(packed_depth[id.xy]) >= RRG_FAR) {", "if (packed_depth[id.xy] >= RRG_FAR) {"},
    {"finish sky", "finish", "rt_rrg_finish.hlsl", {TORCHES}, "if (abs(packed_depth[id.xy]) >= RRG_FAR) return;", "if (packed_depth[id.xy] >= RRG_FAR) return;"},
    {"sky signals", "finish", "rt_rrg_pack.hlsl", {TRACE}, "    StoreAmbient(id.xy, 1.f);", "    StoreAmbient(id.xy, 0.f);"},
    {"checkerboard pack", "checkerboard", "rt_rrg_pack.hlsl", {TRACE}, "((rrg.flags & RRG_CHECKERBOARD_ODD) != 0u) ? 1u : 0u", "((rrg.flags & RRG_CHECKERBOARD_ODD) != 0u) ? 0u : 1u"},
    {"checkerboard pack", "checkerboard", "rt_rrg_pack.hlsl", {TRACE}, "packed_ambient[uint2(pixel.x >> 1u, pixel.y)] = open;", "packed_ambient[pixel] = open;"},
    {"checkerboard finish", "checkerboard", "rt_rrg_finish.hlsl", {TRACE}, "((rrg.flags & RRG_CHECKERBOARD) != 0u) ? (id.x >> 1u) : id.x", "id.x"},
    {"checkerboard check", "checkerboard", "rt_rrg_check.hlsl", {}, "((rrg.flags & RRG_CHECKERBOARD) != 0u) ? (x >> 1u) : x", "x"},
    {"sky signals", "finish", "rt_rrg_pack.hlsl", {BOUNCE}, "    packed_light[id.xy] = float4(0.f, 0.f, 0.f, RRG_FAR);", "    packed_light[id.xy] = 0.f;"},
    // The check.
    {"check", "check", "rt_rrg_check.hlsl", {}, "abs(packed_depth[pixel]) > RRG_LARGEST_DEPTH", "packed_depth[pixel] > RRG_LARGEST_DEPTH"},
    {"check", "check", "rt_rrg_check.hlsl", {}, "(rrg.size + uint2(RRG_TILES_X, RRG_TILES_Y) - 1u)", "rrg.size"},
    {"check", "check", "rt_rrg_check.hlsl", {}, "if ((rrg.flags & RRG_CHECK_FIRST) == 0u) total = tiles[slot];", "total = tiles[slot];"},
    {"check", "check", "rt_rrg_check.hlsl", {}, "if ((rrg.flags & RRG_CHECK_FIRST) == 0u) total = tiles[slot];", ""},
    {"check", "check", "rt_rrg_check.hlsl", {}, "      if (abs(packed_depth[pixel]) > RRG_LARGEST_DEPTH) continue;\n", ""},
    {"check", "check", "rt_rrg_check.hlsl", {}, "(!both_reflections || light_left_out)", "true"},
    {"check", "check", "rt_rrg_check.hlsl", {}, "light ? all(isfinite(output)) : isfinite(output.r)", "isfinite(output.r)"},
    {"check", "check", "rt_rrg_check.hlsl", {}, "light ? dot(output, 1.f / 3.f) : output.r", "dot(output, light ? (1.f / 3.f) : float3(1.f, 0.f, 0.f))"},
};

// Each mutant alone in place of its builds, its group once, quietly.
void TestMutants(Suite& suite) {
  size_t missed = 0;
  for (const Mutant& mutant : MUTANTS) {
    if (!suite.Plant(mutant.file, mutant.places, mutant.before, mutant.after)) {
      Row(false, "mutants", "%s: not compiled: %s", mutant.row, mutant.before);
      suite.Restore();
      continue;
    }
    quiet = true;
    failed_rows.clear();
    for (const auto& [name, test] : GROUPS) {
      if (std::string(name) == mutant.group) test(suite);
    }
    quiet = false;
    suite.Restore();
    const bool caught = failed_rows.contains(mutant.row);
    missed += caught ? 0 : 1;
    std::printf("%s mutant %s: %s -> %s\n", caught ? "ok  " : "FAIL", mutant.row, mutant.before, mutant.after);
  }
  Row(missed == 0, "mutants", "%zu, %zu not caught by their row", MUTANTS.size(), missed);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: tests.exe <repository> <dxc folder> <AMD's shader folder> [groups | all] [recording file]...\n");
    return 2;
  }
  const std::string groups = std::string(",") + ((argc > 4) ? argv[4] : "all") + ",";
  Suite suite(argv[1], argv[3]);
  if (!suite.Open(argv[2])) {
    std::printf("FAIL setup: no device, compiler or shader\n");
    return 1;
  }
  for (const auto& [name, test] : GROUPS) {
    if (groups.find(",all,") == std::string::npos && groups.find(std::string(",") + name + ",") == std::string::npos) continue;
    const ULONGLONG start = GetTickCount64();
    test(suite);
    std::printf("group %s: %.1f s\n", name, static_cast<double>(GetTickCount64() - start) / 1000.0);
    if (!suite.card.Alive()) {
      std::printf("FAIL setup: the device is gone after %s\n", name);
      return 1;
    }
  }
  if (groups.find(",mutants,") != std::string::npos) TestMutants(suite);
  for (int index = 5; index < argc; ++index) {
    if (!TestRecording(suite, argv[index])) Row(false, "recording", "%s can't be read", argv[index]);
  }
  if (suite.card.HasLayer()) {
    const uint64_t errors = suite.card.LayerErrors();
    Row(errors == 0, "debug layer", "%llu errors", static_cast<unsigned long long>(errors));
  }
  std::printf("%d rows failed\n", failures);
  return (failures != 0) ? 1 : 0;
}
