/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// NVIDIA's fog march (dlaa_helper/rt_fog_march.hlsl) and its light cells (rt_fog_cells.hlsl) on the graphics card, a formula in place of
// every ray (formula.hlsli), against sums and copies of the processor's own. The bars, written before any run; each has planted faults:
// F1  the sun's share = a processor copy within 1 / 1024, 64 weathers x 256 rays; a ray on whose way a decision hangs on the rounding of 32
//     bits (three copies, a little moved, differ) is left out: at most a fifth. And at most 1e-5 of the picture outside the stretch, all weathers.
//     (A weather whose height fog has no height is one such decision: it stands under y = 0 alone, where the test's ground lies.)
// F2  fully lit 1, fully dark 0, to the bit, sky rays and a fog without numbers too; no sun sent: 1; no light at all, and a fog that starts
//     behind the surface: (0, 0, 0, 1) on the screen and no ray; a torch with a wall 1 m behind it: as without the wall;
//     a torch 0.3 m behind a wall: no light before it.
// F3  the tent: a constant and a ramp come back within 1 / 512 with all four marched pixels, in textures larger than the picture.
// F5  the history = the processor's step within 1 / 1024 (sun) and 1 / 512 (torches), camera turning and walking, in 32 and in 16 bits; the
//     march's own last camera (L14, the shader's half: the trace's rows are another camera's); what 16 bits store is on average within 0.1 of
//     their steps of it; the sun's bound moves a mean by at most 1 point. A torch put out: of the game's own nothing in the next frame, of
//     real ones 0.92 of the light a frame.
// F8  the scene in units of 25 m = the same in metres within 1 / 1024 (the sun, the game's own torches; real ones have their cells' reach in units).
// F9  far fog beside a near post: glow and sun share of far pixels 40 pixels away, within 2 %, a still camera, 64 frames, rows' means.
// F10 a post over whole texels, the torch out since it stands: after 64 frames the hill beside it has at most 2 % of the old glow.
// L1  a town's torches, no rays, no clamp: each ray's mean over 4,096 frames = every torch on every step (truth.hlsl) within 3 standard errors
//     (blocks of 64 frames) + 1 %, in a middle and a thick weather, with the history too. An error over 2 %: more frames, never a pass.
// L2  the same with only the list's last torch lit. L3 with the list in another order in every frame; a torch taken out is in no cell at once.
// L4  one ray a group = a ray a step within 3 standard errors + 1 %. L7 with the clamp = without it within 1 %.
// L6  the game's own torches, no rays: each ray's glow = a processor sum over the whole list, without a grid (what lies in no cell left out
//     there too), within 1 / 1024 + 1e-5; a ray left out as in F1.
// L6b one of them 1.8 m beside a ray of 3 km, a wall that leaves the first quarter of its stretch lit: = the sum in pieces of 0.1 m within
//     3 standard errors + 1 % of the torch's whole light; with the history too, half of it lit. Its light without shadows is kept beside it
//     within 1 %; when it falls to a fifth, the next frame has 0.32 to 0.45 of the old glow (0.92 x 0.4 + 0.08 x 0.2 = 0.38).
// L8  one lamp 3 m beside a ray, all but the nearest 12 m of it dark: = the sum in pieces of 0.5 m within 5 %.
// L9  8 x 8 x 16 cells, walls, 6 frames with a cut: every pick = cells_reference.hpp's; at most a twentieth left out as in F1. Each of the four
//     passes is judged from what the card gave it, for a doubt handed on from pass to pass reaches nine cells a frame.
// L10 the one-frame noise while the camera turns 1 degree a frame at most 1.5 x a still camera's.
// H4  the older fog pass's far torches (rt_d3d12.hpp CopyAirLights, cut out by run.ps1) = the bytes CopyLights writes for the same torches.
// Not here: L5, M6, F4, F6, F7, H1 (harness, bytes).
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <numeric>
#include <random>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/rt_light_list.hpp"
#include "../tw_rt_neeat/gpu.hpp"
#include "./cells_reference.hpp"
#include "air_lights.hpp"  // run.ps1's: namespaces shipped and planted

namespace {

namespace bridge = twattila::dlaa_bridge;
using cells_reference::Vector;
using cells_reference::operator+;
using cells_reference::operator-;
using cells_reference::operator*;
using Rows = std::array<float, 16>;
using Float4 = std::array<float, 4>;
using Pixel = std::array<uint32_t, 2>;
using twattila::dlaa_helper::TORCH_GRID_CELL;
using twattila::dlaa_helper::TORCH_GRID_CELLS;

constexpr float NEAR_PLANE = 0.3f;
constexpr float FAR_PLANE = 6000.f;
constexpr float DIFFUSE_SCALE = 0.004f;  // the sun texture's, the game's with its HDR on
constexpr uint32_t LISTED_ROOM = 32768;  // rt_scene.hlsli
constexpr uint32_t GRID_STARTS = (TORCH_GRID_CELLS * TORCH_GRID_CELLS) + 1;
constexpr uint32_t GRID_ROOM = 1u << 21;
constexpr uint32_t TRUTH_BLOCK = 64;     // truth.hlsl
constexpr uint32_t BLOCK_FRAMES = 64;
constexpr uint32_t NOISE_FRAMES = 1024;  // the steps' offsets come again after so many
constexpr uint32_t MOST_FRAMES = 131072;
constexpr uint32_t FIRST_FRAME = 4096;
constexpr double BAR = 1. / 1024.;
constexpr uint32_t DIM_FOG_JITTER = 26u << 12u;

enum Wall : uint32_t { WALL_OPEN, WALL_SHUT, WALL_STRIPES, WALL_SHEET, WALL_SQUARES, WALL_NEAREST };  // formula.hlsli

int failures = 0;
void Report(bool passed, const std::string& what) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  std::fflush(stdout);
}
void Caught(bool caught, const std::string& what) { Report(caught, "fault caught: " + what); }

// The sun's share as the march stores it (rt_battle_fog.hlsli FogShareOf): under 0 an older frame's, -1 none.
bool Older(float stored) { return stored < 0.f && stored > -1.f; }
double ShareOf(float stored) { return Older(stored) ? -0.5 - (2. * stored) : stored; }

double Luminance(const Float4& light) { return (0.2126 * light[0]) + (0.7152 * light[1]) + (0.0722 * light[2]); }

struct Camera {
  Vector eye = {};
  Vector forward = {0., 0., 1.};
  Vector right = {1., 0., 0.};
  Vector up = {0., 1., 0.};
  double tangent = 0.5;  // of half the picture's height
  double shape = 1.;     // its width over its height
  static Camera At(const Vector& eye, double yaw, double pitch, double tangent, double shape = 1.) {
    return {.eye = eye,
            .forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)},
            .right = {std::cos(yaw), 0., -std::sin(yaw)},
            .up = {-std::sin(yaw) * std::sin(pitch), std::cos(pitch), -std::cos(yaw) * std::sin(pitch)},
            .tangent = tangent,
            .shape = shape};
  }
  // The registers a game sends, for places as seen from `from`.
  Rows Registers(const Vector& from, double unit = 1.) const {
    const Vector offset = from - eye;
    const double near_plane = NEAR_PLANE * unit;
    const double far_plane = FAR_PLANE * unit;
    const double depth_scale = far_plane / (far_plane - near_plane);
    Rows rows = {};
    const auto row = [&](size_t index, const Vector& axis, double scale, double constant) {
      for (size_t column = 0; column < 3; ++column) rows[(index * 4) + column] = static_cast<float>(axis[column] * scale);
      rows[(index * 4) + 3] = static_cast<float>((cells_reference::Dot(axis, offset) * scale) + constant);
    };
    row(0, right, 1. / (tangent * shape), 0.);
    row(1, up, 1. / tangent, 0.);
    row(2, forward, depth_scale, -near_plane * depth_scale);
    row(3, forward, 1., 0.);
    return rows;
  }
  Vector Direction(double x, double y, const Pixel& size) const {
    const double across = (((x + 0.5) / size[0] * 2.) - 1.) * tangent * shape;
    const double upward = (1. - ((y + 0.5) / size[1] * 2.)) * tangent;
    Vector way = {};
    for (size_t axis = 0; axis < 3; ++axis) way[axis] = forward[axis] + (right[axis] * across) + (up[axis] * upward);
    return way * (1. / cells_reference::Length(way));
  }
  // The pixel (continuous) of a place from `from`, and its view depth.
  Vector Seen(const Vector& place, const Vector& from, const Pixel& size) const {
    const Vector way = place + from - eye;
    const double depth = cells_reference::Dot(way, forward);
    return {((cells_reference::Dot(way, right) / (tangent * shape * depth) * 0.5) + 0.5) * size[0],
            (0.5 - (cells_reference::Dot(way, up) / (tangent * depth) * 0.5)) * size[1], depth};
  }
};

// The fog's numbers as the add-on sends them (rt_fog_numbers.cs_5_0.hlsl).
struct Fog {
  Float4 a = {};
  Float4 b = {};
  Float4 c = {};

  double Opacity(double way, double across, double end_height) const {
    double low = 0.;
    if (a[3] != 0.f) {
      low = std::clamp((a[3] - end_height) / a[3], 0., 1.);
    } else if (end_height < 0.) {
      low = 1.;
    }
    const double far_fog = b[3] - (b[3] / std::exp2(1.44269502 * ((way * b[1]) + b[2])));
    const double amount = (b[0] * low * low * (3. - (2. * low))) + std::clamp(far_fog, 0., 1.);
    const double clear = std::min(across * c[0], 1.);
    return std::clamp(clear * clear * (3. - (2. * clear)) * amount, 0., 1.);  // Fog Strength 1
  }
  Fog Scaled(double unit) const {
    Fog fog = *this;
    fog.a[3] = static_cast<float>(a[3] * unit);
    fog.b[1] = static_cast<float>(b[1] / unit);
    fog.c[0] = static_cast<float>(c[0] / unit);
    return fog;
  }
};

// The game's battle weathers, thinnest at 400 m first.
std::vector<Fog> ReadWeathers(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) gpu::Fail("no " + path);
  std::string line;
  std::vector<std::string> names;
  std::vector<Fog> weathers;
  while (std::getline(file, line)) {
    if (line.ends_with('\r')) line.pop_back();
    std::vector<std::string> cells(1);
    for (const char letter : line) {
      if (letter == '\t') {
        cells.emplace_back();
      } else {
        cells.back() += letter;
      }
    }
    if (names.empty()) {
      names = cells;
      continue;
    }
    cells.resize(names.size());
    const auto cell = [&](std::string_view name) {
      const auto found = std::ranges::find(names, name);
      if (found == names.end()) gpu::Fail(std::format("no column {} in the weathers", name));
      return cells[found - names.begin()];
    };
    if (cell("pack") != "data.pack" || cell("fog_clear_distance").empty()) continue;
    const auto number = [&](std::string_view name) { return static_cast<float>(std::atof(cell(name).c_str())); };
    weathers.push_back({.a = {0.5f, 0.5f, 0.5f, number("fog_height_top")},
                        .b = {number("fog_height_strength"), 1.f / std::max(1000.f * (1.f - std::clamp(number("fog_distance_strength"), 0.f, 1.f)), 1e-6f),
                              ((1.f - std::clamp(number("fog_distance_start"), 0.f, 1.f)) * 8.f) - 4.f, number("fog_distance_scale")},
                        .c = {1.f / std::max(0.001f, number("fog_clear_distance")), 0.5f, 1.f, 2.f}});
  }
  if (weathers.size() < 400) gpu::Fail("too few weathers");
  std::ranges::sort(weathers, {}, [](const Fog& fog) { return fog.Opacity(400., 400., 2.); });
  return weathers;
}

struct Torch {
  Vector place = {};
  float reach = 0.f;
  std::array<float, 3> colour = {};
  bool linear = false;
};

// `file`: a town's torches, 8 floats each (place, reach, colour, falloff); '' = 9,582 of our own.
std::vector<Torch> ReadTown(const std::string& file) {
  std::vector<Torch> torches;
  if (!file.empty()) {
    std::ifstream stream(file, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(stream)), {});
    std::vector<std::array<float, 8>> rows(bytes.size() / 32);
    std::memcpy(rows.data(), bytes.data(), rows.size() * 32);
    for (const auto& row : rows) torches.push_back({{row[0], row[1], row[2]}, row[3], {row[4], row[5], row[6]}, row[7] != 0.f});
  } else {
    std::mt19937 random(1);
    std::uniform_real_distribution<double> even(0., 1.);
    for (int index = 0; index < 9582; ++index) {
      const double kind = even(random);
      const float reach = (kind < 0.8) ? 10.8f : (kind < 0.9) ? 4.1f : (kind < 0.98) ? 25.f : 80.f;
      const float level = (reach == 10.8f) ? 574.f : (reach < 6.f) ? 4000.f : (reach > 60.f) ? 800.f : 250.f;
      torches.push_back({{1200. * (even(random) - 0.5), 30. + (12. * even(random)), 1200. * (even(random) - 0.5)}, reach,
                         {level, level * static_cast<float>(0.5 + (0.3 * even(random))), level * static_cast<float>(0.1 + (0.3 * even(random)))}, index % 5 == 0});
    }
  }
  if (torches.size() < 1000 || torches.size() >= LISTED_ROOM) gpu::Fail("too few or too many torches");
  return torches;
}

struct Change {
  std::string from;
  std::string to;
  size_t times = 1;  // how often `from` stands there
};
using Changes = std::vector<Change>;

struct Paths {
  std::string repository;
  std::string scratch;
  std::string rtxdi;

  static std::string Slashes(std::string path) {
    std::ranges::replace(path, '\\', '/');
    return path;
  }
  std::string Source(const std::string& file) const { return Slashes(repository + "/src/games/twattila/" + file); }
  // A copy of a source file with its changes and its includes by their whole paths.
  std::string Copy(const std::string& file, const std::string& name, const Changes& changes) const {
    std::ifstream stream(Source(file), std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(stream)), {});
    std::erase(text, '\r');
    if (text.empty()) gpu::Fail("no " + file);
    const auto replace = [&](const std::string& from, const std::string& to, size_t times) {
      size_t found = 0;
      for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
        ++found;
      }
      if (times != 0 && found != times) gpu::Fail(std::format("{}: its text stands {} times in {}, not {}: {}", name, found, file, times, from));
    };
    for (const Change& change : changes) replace(change.from, change.to, change.times);
    const std::string source = Source(file);
    replace("#include \"./", "#include \"" + source.substr(0, source.find_last_of('/') + 1), 0);
    std::string path = Slashes(scratch + "/" + name + file.substr(file.find_last_of('.')));
    std::ofstream(path, std::ios::binary) << text;
    return path;
  }
};

const std::string MARCH_FILE = "dlaa_helper/rt_fog_march.hlsl";
const std::string CELLS_FILE = "dlaa_helper/rt_fog_cells.hlsl";
const Change CLAMP_COUNTED = {"light *= TorchSampleShare(light * ((unit > 0.f) ? unit : 1.f));", "light *= TestClampShare(TorchSampleShare(light * ((unit > 0.f) ? unit : 1.f)));"};

// What a build of the five kernels differs in from the shipped one.
struct Build {
  std::string name = "shipped";
  Changes march;
  Changes cells;
  uint32_t slices = 128;
  bool clamp = false;      // the brightness clamp stays
  bool raw_store = false;  // CONTROL_F16_STORE_RAW
};

struct Shot {
  uint32_t frame = FIRST_FRAME;
  Camera camera;
  Camera last;                   // the last march's
  Camera traced;                 // whose rows stand in previous_view_projection
  bool history = false;
  bool picks_hold = false;       // the cells' last picks
  bool torches = false;
  bool game = false;             // they are the game's own (SetGameTorches)
  uint32_t lights = 0;
  uint32_t lights_last = 0;
  float light_size = 0.f;
  double unit = 1.;
  Wall wall = WALL_OPEN;         // the march's rays
  Wall cells_wall = WALL_OPEN;
  Float4 plane = {1.f, 0.f, 0.f, 1.f};
  float dark = 0.5f;             // of the stripes; WALL_NEAREST: units
};

class Card {
 public:
  struct Kernels {
    gpu::Pass march;
    std::array<gpu::Pass, 4> cells;  // pick, walk, last frame, neighbours
  };

  // `render`: the picture's pixels; `cells`: across and down.
  Card(gpu::Device* device, const Paths& paths, const Pixel& render, const Pixel& cells, uint32_t slices = 128, DXGI_FORMAT format = DXGI_FORMAT_R32G32B32A32_FLOAT)
      : gpu_(device), paths_(paths), render_(render), cells_(cells), slices_(slices), format_(format), texels_{(render[0] + 1) / 2, (render[1] + 1) / 2} {
    positions_ = gpu_->Texture(render_[0], render_[1], DXGI_FORMAT_R32G32B32A32_FLOAT);
    sun_ = gpu_->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    march_ = gpu_->Texture(texels_[0], texels_[1], format_);
    last_ = gpu_->Texture(texels_[0], texels_[1], format_);
    whole_ = gpu_->Texture(texels_[0], texels_[1], WholeFormat());
    whole_last_ = gpu_->Texture(texels_[0], texels_[1], WholeFormat());
    for (int set = 0; set < 2; ++set) {
      picks_[set] = gpu_->Buffer(uint64_t{CellCount()} * 16);
      keys_[set] = gpu_->Buffer(uint64_t{CellCount()} * 4);
    }
    list_ = gpu_->Buffer(uint64_t{LISTED_ROOM} * 2 * sizeof(bridge::RtLight));
    maps_ = gpu_->Buffer(uint64_t{LISTED_ROOM} * 2 * 4);
    grid_starts_ = gpu_->Buffer(uint64_t{GRID_STARTS} * 4);
    grid_entries_ = gpu_->Buffer(uint64_t{GRID_ROOM} * 4);
    counts_ = gpu_->Buffer(256);
    sums_ = gpu_->Buffer(uint64_t{Texels()} * 16 * (MOST_FRAMES / BLOCK_FRAMES));
    shown_ = gpu_->Buffer(uint64_t{render_[0]} * render_[1] * 16);
    truth_ = gpu_->Buffer(uint64_t{Texels()} * 16 * (LISTED_ROOM / TRUTH_BLOCK));
    const std::string screen = paths_.repository + "\\test\\tw_fog_march\\screen.hlsl";
    add_ = gpu_->Compile(screen, "Add", {});
    gpu_->Bind(&add_, {{"march_read", {march_.Get(), format_}}, {"sums", {sums_.Get(), DXGI_FORMAT_UNKNOWN, Texels() * (MOST_FRAMES / BLOCK_FRAMES), 16}}});
    tent_ = Tent("");
    exact_ = gpu_->Compile(paths_.repository + "\\test\\tw_fog_march\\truth.hlsl", "main", {"-D", "PATH_REGIR", "-I", paths_.rtxdi});
    Bind(&exact_);
  }

  uint32_t CellCount() const { return cells_[0] * cells_[1] * slices_; }
  uint32_t Texels() const { return texels_[0] * texels_[1]; }
  const Pixel& TexelSize() const { return texels_; }

  Kernels Make(const Build& build) {
    const std::string formula = "#include \"" + Paths::Slashes(paths_.repository) + "/test/tw_fog_march/formula.hlsli\"\n";
    const std::string header = "#include \"./rt_fog_cells.hlsli\"\n";
    std::vector<std::string> flags = {"-D", "PATH_REGIR", "-I", paths_.rtxdi};
    if (build.raw_store || format_ == DXGI_FORMAT_R32G32B32A32_FLOAT) flags.insert(flags.end(), {"-D", "CONTROL_F16_STORE_RAW"});
    if (!build.clamp) flags.insert(flags.end(), {"-D", "TORCH_SAMPLE_UNCUT"});
    std::string cells_header = header;
    if (build.slices != 128) {
      cells_header = "#include \"" + paths_.Copy("dlaa_helper/rt_fog_cells.hlsli", build.name + "_header", {{"FOG_CELL_SLICES = 128u;", std::format("FOG_CELL_SLICES = {}u;", build.slices)}}) + "\"\n";
    }
    Kernels kernels;
    Changes changes = build.march;
    changes.push_back({header, cells_header + formula});
    changes.push_back(CLAMP_COUNTED);
    if (std::ranges::any_of(build.march, [](const Change& change) { return change.from == CLAMP_COUNTED.from; })) changes.pop_back();
    kernels.march = gpu_->Compile(paths_.Copy(MARCH_FILE, build.name + "_march", changes), "main", flags);
    Bind(&kernels.march);
    changes = build.cells;
    changes.push_back({header, cells_header + formula});
    const std::string cells = paths_.Copy(CELLS_FILE, build.name + "_cells", changes);
    constexpr std::array<const char*, 4> PASSES = {"FOG_CELLS_PICK", "FOG_CELLS_WALK", "FOG_CELLS_LAST", "FOG_CELLS_NEIGHBOURS"};
    for (size_t pass = 0; pass < PASSES.size(); ++pass) {
      std::vector<std::string> with = flags;
      with.insert(with.end(), {"-D", PASSES[pass]});
      kernels.cells[pass] = gpu_->Compile(cells, "main", with);
      Bind(&kernels.cells[pass]);
    }
    return kernels;
  }
  gpu::Pass Tent(const std::string& changed) {
    std::vector<std::string> flags;
    if (!changed.empty()) flags = {"-D", "FOG_FILE=\"" + changed + "\""};
    gpu::Pass pass = gpu_->Compile(paths_.repository + "\\test\\tw_fog_march\\screen.hlsl", "Tent", flags);
    gpu_->Bind(&pass, {{"t_rt_fog_lights", {march_.Get(), format_}}, {"shown", {shown_.Get(), DXGI_FORMAT_UNKNOWN, render_[0] * render_[1], 16}}});
    return pass;
  }

  // The surfaces: `distance_of` a pixel's direction along it, 0: the sky.
  void SetPositions(const Camera& camera, const std::function<double(uint32_t x, uint32_t y, const Vector& direction)>& distance_of) {
    seen_.assign(size_t{render_[0]} * render_[1], {});
    for (uint32_t y = 0; y < render_[1]; ++y) {
      for (uint32_t x = 0; x < render_[0]; ++x) {
        const Vector direction = camera.Direction(x, y, render_);
        const double distance = distance_of(x, y, direction);
        if (distance > 0.) {
          seen_[(size_t{y} * render_[0]) + x] = {static_cast<float>(direction[0] * distance), static_cast<float>(direction[1] * distance), static_cast<float>(direction[2] * distance), static_cast<float>(distance)};
        }
      }
    }
    gpu_->WriteTexture(positions_.Get(), seen_.data(), 16);
    gpu_->Execute();
  }
  const Float4& Position(const Pixel& pixel) const { return seen_[(size_t{pixel[1]} * render_[0]) + pixel[0]]; }

  void SetSun(const Vector& toward, bool sent, const Fog& fog, bool numbers = true) {
    std::array<Float4, 16> texels = {};
    texels[0] = {static_cast<float>(toward[0]), static_cast<float>(toward[1]), static_cast<float>(toward[2]), sent ? 1.f : 0.f};
    texels[1] = {0.f, 0.f, 0.f, 1.f};
    texels[2] = {1.f, 1.f, 1.f, DIFFUSE_SCALE};
    if (numbers) {
      texels[10] = fog.a;
      texels[11] = fog.b;
      texels[12] = fog.c;
    }
    gpu_->WriteTexture(sun_.Get(), texels.data(), 16);
    gpu_->Execute();
  }

  // The list from the camera's eye; `last_to_now` and its other way when the numbers changed.
  void SetTorches(const std::vector<Torch>& torches, const Vector& eye, const std::vector<uint32_t>& now_to_last = {}, const std::vector<uint32_t>& last_to_now = {},
                  uint32_t kind = bridge::RT_LIGHT_REAL) {
    std::vector<bridge::RtLight> list;
    for (const Torch& torch : torches) {
      bridge::RtLight light = {.reach = torch.reach, .kind = (torch.linear ? uint32_t{bridge::RT_LIGHT_LINEAR} : uint32_t{bridge::RT_LIGHT_SMOOTH}) | kind};
      for (size_t axis = 0; axis < 3; ++axis) {
        light.place[axis] = static_cast<float>(torch.place[axis] - eye[axis]);
        light.colour[axis] = torch.colour[axis];
      }
      list.push_back(light);
    }
    gpu_->Write(list_.Get(), list.data(), list.size() * sizeof(list[0]));
    std::vector<uint32_t> maps(size_t{LISTED_ROOM} * 2, UINT32_MAX);
    if (now_to_last.empty()) {
      std::iota(maps.begin(), maps.begin() + static_cast<ptrdiff_t>(torches.size()), 0u);
      std::iota(maps.begin() + LISTED_ROOM, maps.begin() + LISTED_ROOM + static_cast<ptrdiff_t>(torches.size()), 0u);
    } else {
      std::ranges::copy(now_to_last, maps.begin());
      std::ranges::copy(last_to_now, maps.begin() + LISTED_ROOM);
    }
    gpu_->Write(maps_.Get(), maps.data(), maps.size() * 4);
    gpu_->Execute();
  }

  // The game's own torches and their ground grid round the camera's eye, as rt_d3d12.hpp KeepListedLights and Record make them.
  void SetGameTorches(const std::vector<Torch>& torches, const Vector& eye) {
    SetTorches(torches, eye, {}, {}, 0);
    const std::array<double, 2> corner = {twattila::dlaa_helper::TorchGridCorner(static_cast<float>(eye[0])), twattila::dlaa_helper::TorchGridCorner(static_cast<float>(eye[2]))};
    std::vector<twattila::dlaa_helper::GridTorch> grid;
    for (uint32_t index = 0; index < torches.size(); ++index) {
      const Torch& torch = torches[index];
      if (torch.colour[0] + torch.colour[1] + torch.colour[2] <= 0.f) continue;
      grid.push_back({.x = static_cast<float>(torch.place[0] - corner[0]), .z = static_cast<float>(torch.place[2] - corner[1]), .reach = torch.reach, .number = index});
    }
    std::vector<uint32_t> starts;
    std::vector<uint32_t> entries;
    if (!twattila::dlaa_helper::MakeTorchGrid(grid, GRID_ROOM, &starts, &entries)) gpu::Fail("the torches' grid has no room");
    entries.push_back(0);  // never an empty write
    gpu_->Write(grid_starts_.Get(), starts.data(), starts.size() * 4);
    gpu_->Write(grid_entries_.Get(), entries.data(), entries.size() * 4);
    gpu_->Execute();
    grid_eye_ = {static_cast<float>(eye[0] - corner[0]), static_cast<float>(eye[2] - corner[1])};
  }

  // The frame's passes in rt_d3d12.hpp's order (Record): the cells, set 0 into set 1 without last frame's picks, last frame's march, the march.
  // `early_last`: a planted fault: last frame's picks as they were before the neighbours joined. `passes`: the cells' picks behind each pass.
  void Run(Kernels* kernels, const Shot& shot, bool early_last = false, std::vector<std::vector<std::array<uint32_t, 4>>>* passes = nullptr) {
    if (shot.torches && !shot.game) {
      if (early_last && shot.picks_hold) {
        gpu_->list->CopyResource(picks_[1].Get(), early_.Get());
        gpu_->Execute();
      }
      for (size_t pass = 0; pass < (shot.picks_hold ? 4 : 2); ++pass) {
        Set(&kernels->cells[pass], shot, shot.cells_wall);
        gpu_->Dispatch(&kernels->cells[pass], (cells_[0] + 7) / 8, (cells_[1] + 7) / 8, slices_ / 4);
        if (passes != nullptr) {
          gpu_->Execute();
          passes->push_back(gpu_->Read<std::array<uint32_t, 4>>(picks_[(pass == 3) ? 1 : 0].Get(), CellCount()));
        }
      }
      gpu_->Execute();
      if (early_last) {
        if (!early_) early_ = gpu_->Buffer(uint64_t{CellCount()} * 16);
        gpu_->list->CopyResource(early_.Get(), picks_[0].Get());
        gpu_->Execute();
      }
      if (!shot.picks_hold) {
        gpu_->list->CopyResource(picks_[1].Get(), picks_[0].Get());
        gpu_->Execute();
      }
    }
    March(&kernels->march, shot);
  }
  void March(gpu::Pass* march, const Shot& shot) {
    Set(march, shot, shot.wall);
    gpu_->Dispatch(march, (texels_[0] + 7) / 8, (texels_[1] + 7) / 8, 1);
    gpu_->Execute();
  }
  // This frame's march is the next one's last. `whole`: with its torches' light without shadows (false, a planted fault: nothing ever stands there).
  void Keep(bool whole = true) {
    gpu_->list->CopyResource(last_.Get(), march_.Get());
    if (whole) {
      gpu_->list->CopyResource(whole_last_.Get(), whole_.Get());
    } else {
      gpu_->WriteTexture(whole_last_.Get(), std::vector<float>(Texels()).data(), 4);
    }
    gpu_->Execute();
  }
  // The game's own torches' mean brightness without their shadows, over a picture of 32-bit texels.
  double MeanWhole() {
    const std::vector<float> texels = gpu_->ReadTexture<float>(whole_.Get());
    return std::accumulate(texels.begin(), texels.end(), 0.) / static_cast<double>(texels.size());
  }

  void ClearSums(uint32_t blocks) {
    const std::vector<Float4> zeros(size_t{Texels()} * blocks);
    gpu_->Write(sums_.Get(), zeros.data(), zeros.size() * 16);
    gpu_->Execute();
  }
  void AddTo(uint32_t block) {
    gpu::Device::Set(&add_, "ScreenNumbers", "screen_size", texels_);
    gpu::Device::Set(&add_, "ScreenNumbers", "screen_block", block);
    gpu::Device::Set(&add_, "ScreenNumbers", "screen_texels", Texels());
    gpu_->Dispatch(&add_, (texels_[0] + 7) / 8, (texels_[1] + 7) / 8, 1);
    gpu_->Execute();
  }
  // Each block's mean, a row of texels a block.
  std::vector<std::vector<Float4>> Sums(uint32_t blocks) {
    const std::vector<Float4> sums = gpu_->Read<Float4>(sums_.Get(), size_t{Texels()} * blocks);
    std::vector<std::vector<Float4>> means(blocks);
    for (uint32_t block = 0; block < blocks; ++block) {
      for (uint32_t texel = 0; texel < Texels(); ++texel) {
        Float4 mean = sums[(size_t{block} * Texels()) + texel];
        for (float& value : mean) value /= static_cast<float>(BLOCK_FRAMES);
        means[block].push_back(mean);
      }
    }
    return means;
  }

  std::vector<Float4> ReadMarch() {
    if (format_ == DXGI_FORMAT_R32G32B32A32_FLOAT) return gpu_->ReadTexture<Float4>(march_.Get());
    std::vector<Float4> texels;
    for (const auto& half : gpu_->ReadTexture<std::array<uint16_t, 4>>(march_.Get())) {
      Float4 texel = {};
      for (size_t channel = 0; channel < 4; ++channel) texel[channel] = static_cast<float>(FromHalf(half[channel]));
      texels.push_back(texel);
    }
    return texels;
  }
  void WriteMarch(const std::vector<Float4>& texels) {
    gpu_->WriteTexture(march_.Get(), texels.data(), 16);
    gpu_->Execute();
  }
  // `size`: the trace's render size, smaller than the textures in F3.
  std::vector<Float4> Shown(gpu::Pass* tent, uint32_t frame, const Pixel& size) {
    gpu::Device::Set(tent, "rt_fog_view", "rt_fog_state", std::array<uint32_t, 4>{1, ((frame & 3u) + 1u) >> 1u & 1u, frame & 1u, frame});
    gpu::Device::Set(tent, "rt_fog_view", "rt_fog_size", std::array<uint32_t, 4>{size[0], size[1], (size[0] + 1) / 2, (size[1] + 1) / 2});
    gpu::Device::Set(tent, "ScreenNumbers", "screen_size", render_);
    gpu_->Dispatch(tent, (render_[0] + 7) / 8, (render_[1] + 7) / 8, 1);
    gpu_->Execute();
    return gpu_->Read<Float4>(shown_.Get(), size_t{render_[0]} * render_[1]);
  }
  gpu::Pass* ShippedTent() { return &tent_; }

  std::array<uint32_t, 3> Counts(bool clear) {
    const std::vector<uint32_t> counts = gpu_->Read<uint32_t>(counts_.Get(), 3);
    if (clear) {
      constexpr std::array<uint32_t, 4> ZEROS = {};
      gpu_->Write(counts_.Get(), ZEROS.data(), sizeof(ZEROS));
      gpu_->Execute();
    }
    return {counts[0], counts[1], counts[2]};
  }
  std::vector<std::array<uint32_t, 4>> Picks() { return gpu_->Read<std::array<uint32_t, 4>>(picks_[1].Get(), CellCount()); }

  // Every torch on every step: each texel's mean over `frames` from shot.frame on (16 a dispatch).
  std::vector<Float4> Truth(const Shot& shot, uint32_t frames) {
    const uint32_t blocks = (shot.lights + TRUTH_BLOCK - 1) / TRUTH_BLOCK;
    std::vector<std::array<double, 4>> sums(Texels());
    for (uint32_t first = 0; first < frames; first += 16) {
      Set(&exact_, shot, WALL_OPEN);
      gpu::Device::Set(&exact_, "TruthNumbers", "truth_texels", texels_);
      gpu::Device::Set(&exact_, "TruthNumbers", "truth_first", shot.frame + first);
      gpu::Device::Set(&exact_, "TruthNumbers", "truth_frames", std::min(frames - first, 16u));
      gpu_->Dispatch(&exact_, (Texels() + 7) / 8, (blocks + 7) / 8, 1);
      gpu_->Execute();
      const std::vector<Float4> parts = gpu_->Read<Float4>(truth_.Get(), size_t{Texels()} * blocks);
      for (size_t part = 0; part < parts.size(); ++part) {
        for (size_t channel = 0; channel < 4; ++channel) sums[part % Texels()][channel] += parts[part][channel];
      }
    }
    std::vector<Float4> means;
    for (const auto& sum : sums) {
      const double scale = 1. / frames;
      means.push_back({static_cast<float>(sum[0] * scale), static_cast<float>(sum[1] * scale), static_cast<float>(sum[2] * scale), static_cast<float>(sum[3] * scale / blocks)});
    }
    return means;
  }

  static double FromHalf(uint16_t half) {
    const int exponent = (half >> 10) & 31;
    const double value = (exponent == 0) ? std::ldexp(half & 1023, -24) : std::ldexp((half & 1023) + 1024, exponent - 25);
    return ((half & 0x8000) != 0) ? -value : value;
  }

 private:
  DXGI_FORMAT WholeFormat() const { return (format_ == DXGI_FORMAT_R32G32B32A32_FLOAT) ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R16_FLOAT; }
  void Bind(gpu::Pass* pass) {
    gpu_->Bind(pass, {{"positions", {positions_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                      {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                      {"march_last", {last_.Get(), format_}},
                      {"march", {march_.Get(), format_}},
                      {"march_whole", {whole_.Get(), WholeFormat()}},
                      {"march_whole_last", {whole_last_.Get(), WholeFormat()}},
                      {"fog_picks[0]", {picks_[0].Get(), DXGI_FORMAT_R32G32B32A32_UINT, CellCount()}},
                      {"fog_picks[1]", {picks_[1].Get(), DXGI_FORMAT_R32G32B32A32_UINT, CellCount()}},
                      {"fog_keys[0]", {keys_[0].Get(), DXGI_FORMAT_R32_UINT, CellCount()}},
                      {"fog_keys[1]", {keys_[1].Get(), DXGI_FORMAT_R32_UINT, CellCount()}},
                      {"lights_all", {list_.Get(), DXGI_FORMAT_UNKNOWN, LISTED_ROOM * 2, sizeof(bridge::RtLight)}},
                      {"light_maps", {maps_.Get(), DXGI_FORMAT_R32_UINT, LISTED_ROOM * 2}},
                      {"torch_grid_starts", {grid_starts_.Get(), DXGI_FORMAT_R32_UINT, GRID_STARTS}},
                      {"torch_grid_torches", {grid_entries_.Get(), DXGI_FORMAT_R32_UINT, GRID_ROOM}},
                      {"test_counts", {counts_.Get(), DXGI_FORMAT_UNKNOWN, 3, 4}},
                      {"truth", {truth_.Get(), DXGI_FORMAT_UNKNOWN, Texels() * (LISTED_ROOM / TRUTH_BLOCK), 16}}});
  }

  void Set(gpu::Pass* pass, const Shot& shot, Wall wall) const {
    const Rows rows = shot.camera.Registers(shot.camera.eye, shot.unit);
    const Rows last = shot.last.Registers(shot.camera.eye, shot.unit);
    std::array<float, 12> last_three = {};
    std::copy_n(last.begin(), 8, last_three.begin());
    std::copy_n(last.begin() + 12, 4, last_three.begin() + 8);
    std::array<float, 3> last_eye = {};
    for (size_t axis = 0; axis < 3; ++axis) last_eye[axis] = static_cast<float>(shot.last.eye[axis] - shot.camera.eye[axis]);
    const auto set = [&](const char* buffer, const char* name, const auto& value) { gpu::Device::Set(pass, buffer, name, value); };
    set("Settings", "frame", shot.frame);
    set("Settings", "width", render_[0]);
    set("Settings", "height", render_[1]);
    set("Settings", "light_size", shot.light_size);
    set("Lights", "listed_lights", shot.lights);
    set("Lights", "listed_lights_last", shot.lights_last);
    set("Paths", "view_projection", rows);
    set("Paths", "previous_view_projection", shot.traced.Registers(shot.camera.eye, shot.unit));
    set("Paths", "eye", Float4{static_cast<float>(shot.camera.eye[0]), static_cast<float>(shot.camera.eye[1]), static_cast<float>(shot.camera.eye[2]), 1.f});
    set("FogMarchPass", "march_size", texels_);
    set("FogMarchPass", "march_bits", (shot.history ? 1u : 0u) | (shot.torches ? 2u : 0u) | ((shot.torches && !shot.game) ? 4u : 0u) | (shot.picks_hold ? 8u : 0u));
    set("FogMarchPass", "torch_grid_eye", grid_eye_);
    set("FogMarchPass", "units_per_metre", static_cast<float>(shot.unit));
    set("FogMarchPass", "march_far", static_cast<float>(FAR_PLANE * shot.unit));
    set("FogMarchLast", "march_last_rows", last_three);
    set("FogMarchLast", "fog_cells", (shot.torches && !shot.game) ? cells_ : Pixel{});
    set("FogMarchLast", "fog_cells_near", static_cast<float>(NEAR_PLANE * shot.unit));
    set("FogMarchLast", "fog_cells_last_near", static_cast<float>(NEAR_PLANE * shot.unit));
    set("FogMarchLast", "march_last_eye", last_eye);
    set("TestNumbers", "test_wall", static_cast<uint32_t>(wall));
    set("TestNumbers", "test_dark", shot.dark);
    set("TestNumbers", "test_plane", shot.plane);
  }

  gpu::Device* gpu_;
  const Paths& paths_;
  Pixel render_;
  Pixel cells_;
  uint32_t slices_;
  DXGI_FORMAT format_;
  Pixel texels_;
  std::vector<Float4> seen_;
  gpu::ComPtr<ID3D12Resource> positions_;
  gpu::ComPtr<ID3D12Resource> sun_;
  gpu::ComPtr<ID3D12Resource> march_;
  gpu::ComPtr<ID3D12Resource> last_;
  gpu::ComPtr<ID3D12Resource> whole_;
  gpu::ComPtr<ID3D12Resource> whole_last_;
  std::array<gpu::ComPtr<ID3D12Resource>, 2> picks_;
  std::array<gpu::ComPtr<ID3D12Resource>, 2> keys_;
  gpu::ComPtr<ID3D12Resource> early_;
  gpu::ComPtr<ID3D12Resource> list_;
  gpu::ComPtr<ID3D12Resource> maps_;
  gpu::ComPtr<ID3D12Resource> grid_starts_;
  gpu::ComPtr<ID3D12Resource> grid_entries_;
  std::array<float, 2> grid_eye_ = {};
  gpu::ComPtr<ID3D12Resource> counts_;
  gpu::ComPtr<ID3D12Resource> sums_;
  gpu::ComPtr<ID3D12Resource> shown_;
  gpu::ComPtr<ID3D12Resource> truth_;
  gpu::Pass add_;
  gpu::Pass tent_;
  gpu::Pass exact_;
};

Pixel MarchedPixel(uint32_t texel_x, uint32_t texel_y, uint32_t frame, const Pixel& size) {
  const uint32_t turn = frame & 3u;
  return {std::min((texel_x * 2) + (((turn + 1) >> 1u) & 1u), size[0] - 1), std::min((texel_y * 2) + (turn & 1u), size[1] - 1)};
}

// One ray of the march with the sun, on the processor: its share, and the distance at which its history is looked up.
struct SunRay {
  double share = -1.;  // below 0: no fog on the ray
  double half_way = 0.;
};

struct SunScene {
  Fog fog;
  bool numbers = true;
  double eye_height = 0.;
  Vector toward_sun = {};
  Vector along = {1., 0., 0.};  // the stripes' (formula.hlsli)
  double period = 1.;
  double dark = 0.5;
};

struct Step {
  double start = 0.;
  double end = 0.;
  double weight = 0.;
};

// `nudge` -1, 0, 1: every decision that hangs on a rounding a little earlier or later, also whether a place lies under a height fog's top.
// `taken`: the steps that count.
SunRay MarchSun(const SunScene& scene, const Vector& direction, double way, const Pixel& pixel, uint32_t frame, double nudge, std::vector<Step>* taken = nullptr) {
  const Fog& fog = scene.fog;
  const double level = std::hypot(direction[0], direction[2]);
  const double climb = direction[1];
  const double eye_height = scene.eye_height + (nudge * 1e-4);  // metres: 32 bits hold a height of 200 to 1.5e-5
  const auto covers = [&](double at) { return fog.Opacity(at, at * level, eye_height + (climb * at)); };
  double from = 0.;
  double to = way;
  double most = 1.;
  if (scene.numbers) {
    // Where the game's fog can stand: from the distance fog's start or the height fog's top, to where both have ended.
    from = way;
    to = 0.;
    if (fog.b[3] > 0.f) {
      from = std::max(-double{fog.b[2]} / fog.b[1], 0.);
      to = std::max(1. / std::max(level * fog.c[0], 1e-9), (12. - fog.b[2]) / fog.b[1]);
    }
    const double over = eye_height - fog.a[3];
    if (fog.b[0] > 0.f && (over < 0. || climb < 0.)) {
      from = std::min(from, std::max(over, 0.) / std::max(-climb, 1e-9));
      to = std::max(to, (climb > 0.) ? -over / climb : way);
    }
    from = std::clamp(from, 0., way);
    to = std::clamp(to, 0., way);
    most = (from < to) ? std::max(covers(0.5 * (from + to)), covers(to)) : 0.;
  }
  SunRay ray = {.half_way = way};
  if (most + (nudge * 1e-6) < 1e-4) return ray;
  ray.half_way = 0.5 * way;
  const auto steps = static_cast<uint32_t>(std::clamp(std::ceil(((to - from) / 30.) + (nudge * 1e-4)), 32., 96.));
  // In 32 bits as the shader's: at frame 1023 the product has only four decimals.
  const float spread = (static_cast<float>(pixel[0]) * 0.06711056f) + (static_cast<float>(pixel[1]) * 0.00583715f);
  const float fold = ((spread - std::floor(spread)) * 52.9829189f) + (static_cast<float>(frame & 1023u) * 0.61803398875f);
  const double turned = fold + (nudge * 1e-4);  // their step there is 6.1e-5: 0.99997 of one is the other's 0, a whole step of the march away
  const double noise = turned - std::floor(turned);
  const uint32_t each = (steps + 11) / 12;
  const uint32_t hash = cells_reference::Pcg4d({pixel[0], pixel[1], frame, DIM_FOG_JITTER})[0];
  const auto place_of = [&](double share) { return from + ((to - from) * (std::exp(3. * share) - 1.) / (std::exp(3.) - 1.)); };
  double covered = 0.;
  double weights = 0.;
  double sum = 0.;
  double seen = 1.;
  bool looked = false;
  bool half_found = !scene.numbers;
  for (uint32_t step = 0; step < steps && covered + (nudge * 1e-6) <= 0.999; ++step) {
    const double at = place_of((step + noise) / steps);
    if (at >= to) break;
    const double start = (step == 0) ? from : at;
    const double end = std::min(place_of(std::min((step + 1. + noise) / steps, 1.)), to);
    const double weight = scene.numbers ? std::max(covers(end) - covered, 0.) : (end - start);
    if (weight + (nudge * 1e-6) < 1e-7) continue;
    if (!half_found && covered + weight >= 0.5 * most) {
      ray.half_way = start + ((end - start) * std::clamp(((0.5 * most) - covered) / weight, 0., 1.));
      half_found = true;
    }
    covered += scene.numbers ? weight : 0.;
    weights += weight;
    if (taken != nullptr) taken->push_back({start, end, weight});
    if (!looked || (step + (hash % each)) % each == 0) {
      double now = 1.;
      if (scene.toward_sun[1] > -0.05) {
        double stripe = 0.;
        for (size_t axis = 0; axis < 3; ++axis) stripe += ((direction[axis] * at) + (scene.toward_sun[axis] * 2.)) * scene.along[axis];
        stripe = (stripe + (nudge * 0.02)) / scene.period;
        now = (stripe - std::floor(stripe) < scene.dark) ? 0. : 1.;
      }
      seen = looked ? seen + ((now - seen) * 0.35) : now;
      looked = true;
    }
    sum += weight * seen;
  }
  if (weights > 0.) ray.share = std::clamp(sum / weights, 0., 1.);
  return ray;
}

// The three copies' agreement: false where a rounding decides.
bool SureSun(const SunScene& scene, const Vector& direction, double way, const Pixel& pixel, uint32_t frame, SunRay* ray) {
  *ray = MarchSun(scene, direction, way, pixel, frame, 0.);
  for (const double nudge : {-1., 1.}) {
    if (std::abs(MarchSun(scene, direction, way, pixel, frame, nudge).share - ray->share) > 0.25 * BAR) return false;
  }
  return true;
}

// The way of a pixel's ray as the march takes it: from the texture's own floats.
std::pair<Vector, double> RayOf(const Card& card, const Camera& camera, const Pixel& pixel, const Pixel& size) {
  const Float4& position = card.Position(pixel);
  if (position[3] > 0.f) {
    const Vector place = {position[0], position[1], position[2]};
    const double way = cells_reference::Length(place);
    return {place * (1. / way), way};
  }
  const Vector direction = camera.Direction(pixel[0], pixel[1], size);
  return {direction, FAR_PLANE / std::max(cells_reference::Dot(direction, camera.forward), 1e-3)};
}

// A fog of our own: the distance fog alone, from `start` metres on.
Fog DistanceFog(float start, float scale) { return {.a = {0.5f, 0.5f, 0.5f, 60.f}, .b = {0.f, 1.f / scale, -start / scale, 0.95f}, .c = {1.f / 100.f, 0.5f, 1.f, 2.f}}; }

// F1.
void SunSum(gpu::Device* device, const Paths& paths, const std::vector<Fog>& weathers) {
  constexpr Pixel SIZE = {32, 32};
  constexpr uint32_t SCENES = 64;
  Card card(device, paths, SIZE, {8, 8}, 16);
  std::mt19937 random(5);
  std::uniform_real_distribution<double> even(0., 1.);
  struct Case {
    SunScene scene;
    Camera camera;
    uint32_t frame = 0;
    std::vector<double> distances;
  };
  std::vector<Case> cases;
  for (uint32_t index = 0; index < SCENES; ++index) {
    Case one;
    const double pitch = 0.15 + (0.1 * even(random));
    one.camera = Camera::At({500. * even(random), 1.7 + (std::pow(even(random), 3.) * 200.), 900. * even(random)}, 6.283 * even(random), pitch, 0.6);
    one.scene.fog = weathers[(weathers.size() - 1) * index / (SCENES - 1)];
    one.scene.numbers = index % 16 != 7;
    one.scene.eye_height = one.camera.eye[1];
    const double height = 0.1 + even(random);
    const double turn = 6.283 * even(random);
    one.scene.toward_sun = {std::cos(height) * std::cos(turn), std::sin(height), std::cos(height) * std::sin(turn)};
    const double way = 6.283 * even(random);
    one.scene.along = {std::cos(way), 0., std::sin(way)};
    one.scene.period = 60. + (400. * even(random));
    one.frame = FIRST_FRAME + (random() % 5000u);
    for (uint32_t pixel = 0; pixel < SIZE[0] * SIZE[1]; ++pixel) one.distances.push_back((even(random) < 0.5) ? 0. : 5. * std::pow(800., even(random)));
    cases.push_back(one);
  }
  const auto judge = [&](const Build& build) {
    Card::Kernels kernels = card.Make(build);
    size_t rays = 0;
    size_t unsure = 0;
    size_t outside = 0;
    size_t fogless = 0;
    double worst = 0.;
    std::string first;
    for (const Case& one : cases) {
      // Below the horizon the ground, or something nearer; above it the sky or a thing on it.
      card.SetPositions(one.camera, [&](uint32_t x, uint32_t y, const Vector& direction) {
        const double thing = one.distances[(size_t{y} * SIZE[0]) + x];
        const double ground = (direction[1] < -1e-3) ? std::min(one.camera.eye[1] / -direction[1], 5000.) : 0.;
        return (thing > 0. && ground > 0.) ? std::min(thing, ground) : std::max(thing, ground);
      });
      card.SetSun(one.scene.toward_sun, true, one.scene.fog, one.scene.numbers);
      Shot shot = {.frame = one.frame, .camera = one.camera, .last = one.camera, .traced = one.camera, .wall = WALL_STRIPES};
      shot.plane = {static_cast<float>(one.scene.along[0]), 0.f, static_cast<float>(one.scene.along[2]), static_cast<float>(one.scene.period)};
      card.Run(&kernels, shot);
      const std::vector<Float4> march = card.ReadMarch();
      for (uint32_t y = 0; y < card.TexelSize()[1]; ++y) {
        for (uint32_t x = 0; x < card.TexelSize()[0]; ++x) {
          const Pixel pixel = MarchedPixel(x, y, one.frame, SIZE);
          const auto [direction, way] = RayOf(card, one.camera, pixel, SIZE);
          SunRay ray;
          ++rays;
          if (!SureSun(one.scene, direction, way, pixel, one.frame, &ray)) {
            ++unsure;
            continue;
          }
          if (ray.share < 0.) ++fogless;
          const double off = std::abs(march[(size_t{y} * card.TexelSize()[0]) + x][3] - ray.share);
          worst = std::max(worst, off);
          if (off <= BAR) continue;
          if (outside++ == 0) {
            first = std::format("; scene {}, pixel {} {}, {:.6g} m: {:.6f}, the processor's {:.6f}", &one - cases.data(), pixel[0], pixel[1], way, march[(size_t{y} * card.TexelSize()[0]) + x][3], ray.share);
          }
        }
      }
    }
    std::printf("INFO F1 %s: %zu rays, %zu left out, %zu without fog, %zu outside, at most %.6f%s\n", build.name.c_str(), rays, unsure, fogless, outside, worst, first.c_str());
    return std::pair<size_t, bool>{outside, unsure * 5 <= rays};
  };
  const auto [outside, enough] = judge({});
  Report(outside == 0 && enough, "F1 the sun's share is the processor's within 1 / 1024");
  const std::vector<Build> faults = {
      {.name = "stretch_left_out", .march = {{"stretch = BattleFogStretch(ray.a, ray.b, ray.c, way, ray.level, ray.eye_height, ray.climb);", ""}}},
      {.name = "metres_as_weights", .march = {{"by_metres ? max(end - start, 0.f) : cover - covered;", "max(end - start, 0.f);"}}},
      {.name = "low_pass_half", .march = {{"lerp(sun_seen, seen, 0.35f)", "lerp(sun_seen, seen, 0.5f)"}}},
      {.name = "first_step_short", .march = {{"(index == 0u) ? from : place;", "place;"}}},
      {.name = "looks_by_counted_steps", .march = {{"(!looked || (index + hash % sun_each)", "(!looked || (test_counted + hash % sun_each)"}, {"weights += weight;", "weights += weight;\n      ++test_counted;"}}},
      {.name = "eye_height_left_out", .march = {{"ray.eye_height = GlobalPlace(camera).y;", "ray.eye_height = camera.y;"}}},
  };
  for (const Build& fault : faults) Caught(judge(fault).first > 16, "F1 " + fault.name);

  // The stretch over all weathers.
  std::vector<Float4> numbers;
  for (const Fog& fog : weathers) numbers.insert(numbers.end(), {fog.a, fog.b, fog.c});
  const auto count = static_cast<uint32_t>(weathers.size());
  const gpu::ComPtr<ID3D12Resource> buffer = device->Upload(numbers.data(), numbers.size() * 16);
  const gpu::ComPtr<ID3D12Resource> result = device->Buffer(uint64_t{count} * 64 * 16);
  gpu::Pass pass = device->Compile(paths.repository + "\\test\\tw_fog_march\\screen.hlsl", "Stretch", {});
  device->Bind(&pass, {{"weathers", {buffer.Get(), DXGI_FORMAT_UNKNOWN, count * 3, 16}}, {"shown", {result.Get(), DXGI_FORMAT_UNKNOWN, count * 64, 16}}});
  gpu::Device::Set(&pass, "ScreenNumbers", "screen_weathers", count);
  device->Dispatch(&pass, 1, count, 1);
  device->Execute();
  double before = 0.;
  double behind = 0.;
  for (const Float4& ray : device->Read<Float4>(result.Get(), size_t{count} * 64)) {
    before = std::max<double>(before, ray[0]);
    behind = std::max<double>(behind, ray[1]);
  }
  Report(before <= 1e-5 && behind <= 1e-5, std::format("F1 outside the stretch, {} weathers x 64 rays: at most {:.7f} before it, {:.7f} behind it", count, before, behind));
}

// F2.
void Ends(gpu::Device* device, const Paths& paths, const std::vector<Fog>& weathers) {
  constexpr Pixel SIZE = {32, 32};
  Card card(device, paths, SIZE, {16, 16}, 32, DXGI_FORMAT_R16G16B16A16_FLOAT);  // the shipped store: a division may leave 1 a step short
  const Camera camera = Camera::At({100., 5., -40.}, 0.3, 0.1, 0.6);
  const Vector sun = {0.6, 0.64, 0.48};
  const Fog middle = weathers[weathers.size() / 2];
  const auto ground = [&](uint32_t, uint32_t, const Vector& direction) { return (direction[1] < -1e-3) ? std::min(camera.eye[1] / -direction[1], 3000.) : 0.; };
  Card::Kernels kernels = card.Make({.slices = 32});
  Shot shot = {.camera = camera, .last = camera, .traced = camera};
  const auto all = [&](float share, const std::vector<Float4>& march, size_t* fogless) {
    size_t wrong = 0;
    for (const Float4& texel : march) {
      if (texel[3] < 0.f) {
        ++*fogless;
      } else if (texel[3] != share || texel[0] != 0.f) {
        ++wrong;
      }
    }
    return wrong;
  };
  card.SetPositions(camera, ground);
  for (const bool numbers : {true, false}) {
    for (const bool dark : {false, true}) {
      card.SetSun(sun, true, middle, numbers);
      shot.wall = dark ? WALL_SHUT : WALL_OPEN;
      card.Run(&kernels, shot);
      size_t fogless = 0;
      const size_t wrong = all(dark ? 0.f : 1.f, card.ReadMarch(), &fogless);
      Report(wrong == 0 && fogless < card.Texels() / 2, std::format("F2 fully {}{}: {} texels wrong, {} without fog", dark ? "dark" : "lit", numbers ? "" : ", no fog numbers yet", wrong, fogless));
    }
  }
  // Without a light, and with a fog that begins behind every surface.
  const auto no_light = [&](const std::vector<Float4>& shown) { return std::ranges::count_if(shown, [](const Float4& pixel) { return pixel != Float4{0.f, 0.f, 0.f, 1.f}; }); };
  shot.wall = WALL_SHUT;
  card.SetSun(sun, false, middle);
  card.Counts(true);
  card.Run(&kernels, shot);
  ptrdiff_t wrong = no_light(card.Shown(card.ShippedTent(), shot.frame, SIZE));
  uint32_t rays = card.Counts(true)[0];
  Report(wrong == 0 && rays == 0, std::format("F2 neither sun nor torch: {} pixels not (0, 0, 0, 1), {} rays", wrong, rays));
  card.SetPositions(camera, [](uint32_t, uint32_t, const Vector&) { return 20.; });
  card.SetSun(sun, true, DistanceFog(50.f, 200.f));
  const auto behind = [&](Card::Kernels* build) {
    card.Counts(true);
    card.Run(build, shot);
    wrong = no_light(card.Shown(card.ShippedTent(), shot.frame, SIZE));
    rays = card.Counts(true)[0];
    return wrong == 0 && rays == 0;
  };
  const bool right = behind(&kernels);
  Report(right, std::format("F2 the fog begins behind the surface: {} pixels not (0, 0, 0, 1), {} rays", wrong, rays));
  Card::Kernels by_metres = card.Make({.name = "metres_without_fog",
                                       .march = {{"const bool by_metres = ray.c.w != BATTLE_FOG_MARK;", "bool by_metres = ray.c.w != BATTLE_FOG_MARK;"},
                                                 {"const bool no_fog = most < MARCH_NO_FOG || way <= 0.f;", "if (most < MARCH_NO_FOG) { by_metres = true; stretch = float2(0.f, way); most = 1.f; }\n  const bool no_fog = way <= 0.f;"}},
                                       .slices = 32});
  Caught(!behind(&by_metres), std::format("F2 metres on a ray without fog: {} rays", rays));

  // One torch beside every ray, a wall 1 m behind it: the same picks, so the same light as without it. Every ray of view ends before that
  // wall: fog behind it would rightly be dark.
  card.SetPositions(camera, [&](uint32_t x, uint32_t y, const Vector& direction) {
    const double way = ground(x, y, direction);
    const double beside = cells_reference::Dot(direction, camera.right);
    return (beside > 1e-3) ? std::min((way > 0.) ? way : 3000., 10.5 / beside) : way;
  });
  card.SetSun(sun, false, middle);
  const Vector place = {camera.eye[0] + (camera.forward[0] * 12.) + (camera.right[0] * 10.), camera.eye[1] + 1., camera.eye[2] + (camera.forward[2] * 12.) + (camera.right[2] * 10.)};
  card.SetTorches({{.place = place, .reach = 40.f, .colour = {574.f, 400.f, 200.f}}}, camera.eye);
  shot.torches = true;
  shot.lights = shot.lights_last = 1;
  shot.light_size = 0.1f;
  const Vector& right_side = camera.right;
  shot.plane = {static_cast<float>(right_side[0]), static_cast<float>(right_side[1]), static_cast<float>(right_side[2]), 11.f};
  const auto torch_light = [&](Card::Kernels* build, Wall wall) {
    double sum = 0.;
    size_t unlit = 0;
    for (uint32_t frame = 0; frame < 16; ++frame) {
      shot.frame = FIRST_FRAME + frame;
      shot.wall = wall;
      card.Run(build, shot);
      for (const Float4& texel : card.ReadMarch()) {
        sum += Luminance(texel);
        if (texel[3] >= 0.f && texel[3] != 1.f) ++unlit;
      }
    }
    return std::pair{sum, unlit};
  };
  const auto [open, unlit] = torch_light(&kernels, WALL_OPEN);
  const auto [walled, unlit_walled] = torch_light(&kernels, WALL_SHEET);
  Report(open > 0. && walled == open && unlit + unlit_walled == 0, std::format("F2 a torch with a wall 1 m behind it: {:.6g} of light, {:.6g} without the wall; {} texels whose sun share is not 1 without a sun", walled, open, unlit + unlit_walled));
  const std::string whole_ray = "OCCLUDED_KIND_A(start, way / lamp_distance, VisibilityReach(lamp_distance, SHADE_RAY_OFFSET), NO_GRASS_SMOKE)";
  Card::Kernels long_ray = card.Make({.name = "ray_past_the_lamp", .march = {{whole_ray, "OCCLUDED_KIND_A(start, way / lamp_distance, lamp_distance + 2.f * units_per_metre, NO_GRASS_SMOKE)"}}, .slices = 32});
  const double too_long = torch_light(&long_ray, WALL_SHEET).first;
  Caught(too_long < 0.99 * open, std::format("F2 the ray 2 m longer than the way to the lamp: {:.6g} of light", too_long));

  // The torch 0.3 m behind a wall that every ray of view ends before: nothing of it comes through.
  const Vector& ahead = camera.forward;
  card.SetPositions(camera, [&](uint32_t, uint32_t, const Vector& direction) { return 7.9 / cells_reference::Dot(direction, ahead); });
  card.SetSun(sun, false, middle, false);
  card.SetTorches({{.place = camera.eye + (ahead * 8.3), .reach = 40.f, .colour = {574.f, 400.f, 200.f}}}, camera.eye);
  shot.plane = {static_cast<float>(ahead[0]), static_cast<float>(ahead[1]), static_cast<float>(ahead[2]), 8.f};
  const double without_wall = torch_light(&kernels, WALL_OPEN).first;
  const double through = torch_light(&kernels, WALL_SHEET).first;
  Report(without_wall > 0. && through == 0., std::format("F2 a torch behind a wall: {:.6g} of light, {:.6g} without the wall", through, without_wall));
  Card::Kernels skipping = card.Make({.name = "first_2_m_left_out", .march = {{whole_ray, "OCCLUDED_KIND_A(start + way * min(MARCH_SKIP * units_per_metre / lamp_distance, 1.f), way / lamp_distance, VisibilityReach(lamp_distance, SHADE_RAY_OFFSET), NO_GRASS_SMOKE)"}}, .slices = 32});
  const double leaked = torch_light(&skipping, WALL_SHEET).first;
  Caught(leaked > 0.01 * without_wall, std::format("F2 the first 2 m of a torch's ray left out: {:.6g} of light through the wall", leaked));
}

// F3: the picture smaller than the textures (as with DLSS: they have the display's size), the texels behind it 1000.
void Tent(gpu::Device* device, const Paths& paths) {
  constexpr Pixel TEXTURES = {192, 108};
  constexpr Pixel SIZE = {128, 72};
  Card card(device, paths, TEXTURES, {8, 8}, 16);
  const auto judge = [&](gpu::Pass* tent, uint32_t wrong_turn) {
    double worst = 0.;
    for (uint32_t frame = 0; frame < 4; ++frame) {
      for (const bool ramp : {false, true}) {
        const auto value = [&](double x, double y) { return ramp ? Float4{static_cast<float>(x / SIZE[0]), static_cast<float>(y / SIZE[1]), static_cast<float>((x + y) / 200.), static_cast<float>(1. - (x / SIZE[0]))} : Float4{3.f, 2.f, 1.f, 0.625f}; };
        std::vector<Float4> texels(card.Texels(), Float4{1000.f, 1000.f, 1000.f, 1000.f});
        for (uint32_t y = 0; y < SIZE[1] / 2; ++y) {
          for (uint32_t x = 0; x < SIZE[0] / 2; ++x) {
            const Pixel marched = MarchedPixel(x, y, frame, SIZE);
            texels[(size_t{y} * card.TexelSize()[0]) + x] = value(marched[0], marched[1]);
          }
        }
        card.WriteMarch(texels);
        const std::vector<Float4> shown = card.Shown(tent, frame + wrong_turn, SIZE);
        // The ramp only between the outermost marched pixels: past them the last one stands.
        const Pixel first = ramp ? MarchedPixel(0, 0, frame, SIZE) : Pixel{};
        const Pixel last = ramp ? MarchedPixel((SIZE[0] / 2) - 1, (SIZE[1] / 2) - 1, frame, SIZE) : Pixel{SIZE[0] - 1, SIZE[1] - 1};
        for (uint32_t y = first[1]; y <= last[1]; ++y) {
          for (uint32_t x = first[0]; x <= last[0]; ++x) {
            const Float4 right = value(x, y);
            for (size_t channel = 0; channel < 4; ++channel) worst = std::max<double>(worst, std::abs(shown[(size_t{y} * TEXTURES[0]) + x][channel] - right[channel]));
          }
        }
      }
    }
    return worst;
  };
  const double worst = judge(card.ShippedTent(), 0);
  Report(worst <= 1. / 512., std::format("F3 a constant and a ramp through the tent, {} x {} in textures for {} x {}: at most {:.6f} off", SIZE[0], SIZE[1], TEXTURES[0], TEXTURES[1], worst));
  Caught(judge(card.ShippedTent(), 1) > 1. / 512., "F3 another frame's marched pixel");
  const std::string by_texture = paths.Copy("rt_fog.hlsli", "tent_by_texture", {{"const int2 last_texel = int2(rt_fog_size.zw) - 1;", "uint2 all_texels;\n  t_rt_fog_lights.GetDimensions(all_texels.x, all_texels.y);\n  const int2 last_texel = int2(all_texels) - 1;"},
                                                                                       {"const int2 last_pixel = int2(rt_fog_size.xy) - 1;", "const int2 last_pixel = 1 << 20;"}});
  gpu::Pass tent = card.Tent(by_texture);
  Caught(judge(&tent, 0) > 1. / 512., "F3 held to the texture, not to the picture");
}

// F5 and the shader's half of L14.
void History(gpu::Device* device, const Paths& paths, const std::vector<Fog>& weathers, const std::vector<Torch>& town) {
  constexpr Pixel SIZE = {48, 48};
  constexpr Pixel CELLS = {16, 16};
  constexpr uint32_t FRAMES = 24;
  std::vector<Torch> torches(town.begin(), town.begin() + 300);
  Vector middle = {};
  for (const Torch& torch : torches) middle = middle + (torch.place * (1. / 300.));
  SunScene scene = {.fog = weathers[weathers.size() / 2], .toward_sun = {0.6, 0.64, 0.48}, .along = {0.8, 0., 0.6}, .period = 120.};
  const auto camera_at = [&](double step) { return Camera::At({middle[0] + (0.4 * step), 40. + (0.05 * step), middle[2] - 200. + (0.6 * step)}, 0.1 + (0.004 * step), -0.05, 0.5); };
  struct Got {
    size_t outside = 0;
    size_t held = 0;
    size_t older = 0;  // rays without fog that took an older frame's value
    double bias = 0.;
  };
  const auto judge = [&](Card* card, const Build& build, bool halves) {
    Card::Kernels kernels = card->Make(build);
    Got result;
    double worst = 0.;
    double steps_off = 0.;  // of a half's steps, the stored value less the processor's
    std::vector<Float4> before;
    for (uint32_t step = 0; step < FRAMES; ++step) {
      // A walk, a stand, a walk.
      const auto way = [](uint32_t at) { return (at < 8) ? double(at) : (at < 16) ? 8. : double(at - 8); };
      const Camera camera = camera_at(way(step));
      Shot shot = {.frame = FIRST_FRAME + step, .camera = camera, .last = camera_at(way(std::max(step, 1u) - 1)), .traced = camera_at(way(step) - 25.), .history = false, .picks_hold = step != 0, .torches = true,
                   .lights = 300, .lights_last = 300, .wall = WALL_STRIPES};
      shot.plane = {static_cast<float>(scene.along[0]), 0.f, static_cast<float>(scene.along[2]), static_cast<float>(scene.period)};
      scene.eye_height = camera.eye[1];
      const double ground = 25.;
      // Near posts, one and a half texels wide: 4 m of this weather hold no fog, so rays without any stand beside rays with it.
      card->SetPositions(camera, [&](uint32_t x, uint32_t, const Vector& direction) {
        if (x % 16 < 3) return 4.;
        return (direction[1] < -1e-3) ? std::min((camera.eye[1] - ground) / -direction[1], 3000.) : 0.;
      });
      card->SetSun(scene.toward_sun, true, scene.fog);
      card->SetTorches(torches, camera.eye);
      card->Run(&kernels, shot);
      const std::vector<Float4> now = card->ReadMarch();
      shot.history = step != 0;
      card->March(&kernels.march, shot);
      const std::vector<Float4> got = card->ReadMarch();
      const Pixel& texels = card->TexelSize();
      for (uint32_t y = 0; y < texels[1] && step != 0; ++y) {
        for (uint32_t x = 0; x < texels[0]; ++x) {
          const Pixel pixel = MarchedPixel(x, y, shot.frame, SIZE);
          const auto [direction, length] = RayOf(*card, camera, pixel, SIZE);
          SunRay ray;
          if (!SureSun(scene, direction, length, pixel, shot.frame, &ray)) continue;
          const size_t index = (size_t{y} * texels[0]) + x;
          std::array<double, 4> right = {now[index][0], now[index][1], now[index][2], now[index][3]};
          const Vector place = direction * std::clamp(ray.half_way, 1., 5000.);
          const Vector then = shot.last.Seen(place, camera.eye, SIZE);
          const Vector here = camera.Seen(place, camera.eye, SIZE);
          const double moved_x = then[0] - here[0];
          const double moved_y = then[1] - here[1];
          const double there_x = pixel[0] + 0.5 + moved_x;
          const double there_y = pixel[1] + 0.5 + moved_y;
          bool older = false;
          bool unsure = false;
          if (std::min({std::abs(there_x), std::abs(there_y), std::abs(there_x - SIZE[0]), std::abs(there_y - SIZE[1])}) < 1e-3) continue;
          if (there_x > 0. && there_y > 0. && there_x < SIZE[0] && there_y < SIZE[1] && then[2] > 1e-4) {
            const double at_x = (there_x * 0.5) - 0.5;
            const double at_y = (there_y * 0.5) - 0.5;
            std::array<double, 4> last = {};
            std::array<std::array<double, 5>, 2> kinds = {};  // of this frame's kind, of an older frame's: light, share, how much
            for (int corner = 0; corner < 4; ++corner) {
              const double low_x = std::floor(at_x);
              const double low_y = std::floor(at_y);
              const double share = (((corner & 1) != 0) ? at_x - low_x : 1. - (at_x - low_x)) * (((corner >> 1) != 0) ? at_y - low_y : 1. - (at_y - low_y));
              const auto tap_x = static_cast<uint32_t>(std::clamp(low_x + (corner & 1), 0., texels[0] - 1.));
              const auto tap_y = static_cast<uint32_t>(std::clamp(low_y + (corner >> 1), 0., texels[1] - 1.));
              const Float4& tap = before[(size_t{tap_y} * texels[0]) + tap_x];
              if (tap[3] <= -1.f) continue;
              std::array<double, 5>& sum = kinds[Older(tap[3]) ? 1 : 0];
              for (size_t channel = 0; channel < 3; ++channel) sum[channel] += share * tap[channel];
              sum[3] += share * ShareOf(tap[3]);
              sum[4] += share;
            }
            unsure = std::abs(kinds[0][4] - 1e-4) < 1e-5;  // which of the two counts hangs on a rounding
            const std::array<double, 5>& kind = kinds[(kinds[0][4] > 1e-4) ? 0 : 1];
            if (kind[4] > 1e-4) {
              for (size_t channel = 0; channel < 4; ++channel) last[channel] = kind[channel] / kind[4];
              if (right[3] < 0.) {
                right = last;
                older = true;
              } else {
                const double shown_now = 0.2 + (0.8 * right[3]);
                last[3] = (std::clamp(0.2 + (0.8 * last[3]), 0.5 * shown_now, 2. * shown_now) - 0.2) / 0.8;
                const double weight = 0.92 * (1. - (0.75 * std::clamp(std::hypot(moved_x, moved_y) * 0.5 / 8., 0., 1.)));
                for (size_t channel = 0; channel < 4; ++channel) right[channel] += (last[channel] - right[channel]) * weight;
              }
              if (older) {
                ++result.older;
              } else {
                ++result.held;
              }
              if (right[3] > 0.01 && !older) steps_off += (got[index][3] - right[3]) / std::ldexp(1., std::ilogb(right[3]) - 10);
            }
          }
          if (unsure) continue;
          double off = (Older(got[index][3]) == older) ? std::abs(ShareOf(got[index][3]) - right[3]) / BAR : 1000.;
          for (size_t channel = 0; channel < 3; ++channel) off = std::max(off, std::abs(got[index][channel] - right[channel]) * 512. / std::max(right[channel], 1e-3));
          worst = std::max(worst, off);
          if (!(off <= 1.)) ++result.outside;
        }
      }
      before = got;
      card->Keep();
    }
    result.bias = steps_off / static_cast<double>(std::max<size_t>(result.held, 1));
    std::printf("INFO F5 %s%s: %zu texels with a history, %zu with an older frame's value, %zu outside, at most %.3f bars off\n", build.name.c_str(), halves ? ", half floats" : "", result.held, result.older, result.outside, worst);
    return result;
  };
  Card whole(device, paths, SIZE, CELLS);
  const Got shipped = judge(&whole, {}, false);
  Report(shipped.outside == 0 && shipped.held + shipped.older > 5000 && shipped.older > 500, "F5 the history is the processor's step, L14 with the march's own last camera (the trace's is another)");
  const Change sun_bound = {"last.a = max((shown_last * KeptShare(shown_last, shown_now) - 0.2f) / 0.8f, 0.f);", "last.a *= KeptShare(last.a, now.a);"};
  const Change last_rows = {"{march_last_rows[0], march_last_rows[1], (float4)0.f, march_last_rows[2]};", "{previous_view_projection[0], previous_view_projection[1], (float4)0.f, previous_view_projection[3]};"};
  Caught(judge(&whole, {.name = "sun_bound_on_plain_share", .march = {sun_bound}}, false).outside > 16, "F5 the bound on the plain share");
  Caught(judge(&whole, {.name = "bound_on_real_torches", .march = {{"if ((march_bits & 4u) == 0u) {\n              const bool lit_before", "{\n              const bool lit_before"}}}, false).outside > 16, "F5 the bound on real torches");
  Caught(judge(&whole, {.name = "older_values_unmarked", .march = {{"    now.a = OldFogShare(now.a);\n", ""}}}, false).outside > 16, "F5 an older frame's value without its mark");
  Caught(judge(&whole, {.name = "traces_last_camera", .march = {last_rows}}, false).outside > 16, "L14 the trace's last camera for the march's");

  // Stored in half floats a running mean must not sink: half a step a frame lost is up to 12 steps in the end.
  Card half(device, paths, SIZE, CELLS, 128, DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Got stored = judge(&half, {}, true);
  Report(stored.outside == 0 && stored.held + stored.older > 5000 && stored.older > 500 && std::abs(stored.bias) <= 0.1, std::format("F5 the same in half floats: {:+.3f} of a step on average", stored.bias));
  const double sinks = judge(&half, {.name = "plain_half_store", .raw_store = true}, true).bias;
  Caught(std::abs(sinks) > 0.1, std::format("F5 the plain half store: {:+.3f} of a step on average", sinks));

  // The sun's bound and the mean: a share of about a quarter.
  const auto mean_share = [&](const Build& build) {
    Card::Kernels kernels = whole.Make(build);
    const Camera camera = camera_at(0.);
    whole.SetPositions(camera, [&](uint32_t, uint32_t, const Vector& direction) { return (direction[1] < -1e-3) ? std::min(15. / -direction[1], 3000.) : 0.; });
    whole.SetSun(scene.toward_sun, true, scene.fog);
    Shot shot = {.camera = camera, .last = camera, .traced = camera, .wall = WALL_STRIPES, .dark = 0.75f};
    shot.plane = {0.8f, 0.f, 0.6f, 120.f};
    constexpr uint32_t BLOCKS = 32;
    whole.ClearSums(BLOCKS);
    for (uint32_t step = 0; step < 64 + (BLOCKS * BLOCK_FRAMES); ++step) {
      shot.frame = FIRST_FRAME + step;
      shot.history = step != 0;
      whole.March(&kernels.march, shot);
      if (step >= 64) whole.AddTo((step - 64) / BLOCK_FRAMES);
      whole.Keep();
    }
    std::vector<double> means(whole.Texels());
    for (const auto& block : whole.Sums(BLOCKS)) {
      for (size_t texel = 0; texel < means.size(); ++texel) means[texel] += block[texel][3] / BLOCKS;
    }
    return means;
  };
  const std::vector<double> free_mean = mean_share({.name = "sun_without_bound", .march = {{sun_bound.from, ""}}});
  const auto apart = [&](const std::vector<double>& means) {
    double sum = 0.;
    size_t count = 0;
    for (size_t texel = 0; texel < means.size(); ++texel) {
      if (free_mean[texel] < 0.) continue;
      sum += means[texel] - free_mean[texel];
      ++count;
    }
    return sum / static_cast<double>(std::max<size_t>(count, 1));
  };
  const double bound = apart(mean_share({}));
  const double plain = apart(mean_share({.name = "sun_bound_on_plain_share", .march = {sun_bound}}));
  Report(std::abs(bound) <= 0.01, std::format("F5 the sun's bound moves the mean share by {:+.4f}", bound));
  Caught(std::abs(plain) > 0.01, std::format("F5 the bound on the plain share moves it by {:+.4f}", plain));
}

// F8.
void Units(gpu::Device* device, const Paths& paths, const std::vector<Fog>& weathers) {
  constexpr Pixel SIZE = {32, 32};
  constexpr double UNIT = 0.04;
  Card card(device, paths, SIZE, {8, 8}, 16);
  const auto outside = [&](const Build& build) {
    Card::Kernels kernels = card.Make(build);
    size_t wrong = 0;
    size_t judged = 0;
    size_t lit = 0;
    for (uint32_t index = 0; index < 16; ++index) {
      SunScene scene = {.fog = weathers[(weathers.size() - 1) * index / 15], .eye_height = 5. + (6. * index), .toward_sun = {0.6, 0.64, 0.48}, .along = {0.8, 0., 0.6}, .period = 90.};
      const Camera camera = Camera::At({20., scene.eye_height, 10.}, 0.4 * index, 0.1, 0.6);
      std::array<std::vector<Float4>, 2> march;
      std::array<std::vector<Float4>, 2> glow;
      std::vector<bool> sure;
      for (const bool in_units : {false, true}) {
        const double unit = in_units ? UNIT : 1.;
        Shot shot = {.frame = FIRST_FRAME + (index * 7), .camera = camera, .unit = unit, .wall = WALL_STRIPES};
        for (double& axis : shot.camera.eye) axis *= unit;
        shot.last = shot.traced = shot.camera;
        shot.plane = {0.8f, 0.f, 0.6f, static_cast<float>(scene.period * unit)};
        card.SetPositions(shot.camera, [&](uint32_t, uint32_t, const Vector& direction) { return (direction[1] < -1e-3) ? std::min(scene.eye_height / -direction[1], 3000.) * unit : 0.; });
        if (!in_units) {
          for (uint32_t texel = 0; texel < card.Texels(); ++texel) {
            const Pixel pixel = MarchedPixel(texel % card.TexelSize()[0], texel / card.TexelSize()[0], shot.frame, SIZE);
            const auto [direction, way] = RayOf(card, camera, pixel, SIZE);
            SunRay ray;
            sure.push_back(SureSun(scene, direction, way, pixel, shot.frame, &ray));
          }
        }
        card.SetSun(scene.toward_sun, true, scene.fog.Scaled(unit));
        card.Run(&kernels, shot);
        march[in_units ? 1 : 0] = card.ReadMarch();
        // The game's own torches, along the picture's middle; no walls: a ray's start is drawn from numbers that round.
        std::vector<Torch> torches;
        for (int torch = 0; torch < 40; ++torch) {
          const double depth = 4. * std::pow(100., torch / 39.);
          const Vector beside = (camera.forward * depth) + (camera.right * (depth * 0.4 * std::sin(torch * 2.4)));
          torches.push_back({.place = (camera.eye + beside) * unit, .reach = static_cast<float>((8. + (torch % 5)) * unit), .colour = {574.f, 400.f, 200.f}, .linear = torch % 3 == 0});
        }
        card.SetGameTorches(torches, shot.camera.eye);
        shot.wall = WALL_OPEN;
        shot.torches = shot.game = true;
        shot.lights = shot.lights_last = 40;
        card.Run(&kernels, shot);
        glow[in_units ? 1 : 0] = card.ReadMarch();
      }
      for (uint32_t texel = 0; texel < card.Texels(); ++texel) {
        if (!sure[texel]) continue;
        ++judged;
        const double light = Luminance(glow[0][texel]);
        if (light > 0.) ++lit;
        if (!(std::abs(march[0][texel][3] - march[1][texel][3]) <= BAR) || !(std::abs(light - Luminance(glow[1][texel])) <= (light * BAR) + 1e-5)) ++wrong;
      }
    }
    std::printf("INFO F8 %s: %zu of %zu rays differ, %zu with torch light\n", build.name.c_str(), wrong, judged, lit);
    return (judged > 2000 && lit > 200) ? wrong : SIZE_MAX;
  };
  Report(outside({}) == 0, "F8 the scene in units of 25 m is the one in metres");
  Caught(outside({.name = "unit_out_of_the_skip", .march = {{"toward_sun.xyz * (MARCH_SKIP * units_per_metre);", "toward_sun.xyz * MARCH_SKIP;"}}}) > 16, "F8 the unit left out of the 2 m");
  Caught(outside({.name = "unit_out_of_the_steps", .march = {{"(to - from) / (30.f * units_per_metre)", "(to - from) / 30.f"}}}) > 16, "F8 the unit left out of the steps' 30 m");
}

// F9.
void BesideAnEdge(gpu::Device* device, const Paths& paths) {
  constexpr Pixel SIZE = {192, 64};
  constexpr uint32_t POST_FROM = 85;  // odd ends: a texel of 2 x 2 has both the post and the hill
  constexpr uint32_t POST_TO = 98;
  Card card(device, paths, SIZE, {8, 8}, 128);
  const Camera camera = Camera::At({0., 5., 0.}, 0., 0., 0.001, 3.);  // so narrow that all rays to the hill are one ray but for their noise: 2.4 m wide at the torch, 0.1 % of its glow
  const auto judge = [&](const Build& build) {
    Card::Kernels kernels = card.Make(build);
    card.SetPositions(camera, [&](uint32_t x, uint32_t, const Vector&) { return (x >= POST_FROM && x < POST_TO) ? 20. : 800.; });
    card.SetSun({0.6, 0.64, 0.48}, true, DistanceFog(50.f, 200.f));
    card.SetTorches({{.place = {20., 5., 400.}, .reach = 40.f, .colour = {574.f, 400.f, 200.f}}}, camera.eye);
    std::array<double, 2> beside = {};  // glow, sun share
    std::array<double, 2> away = {};
    for (uint32_t frame = 0; frame < 64; ++frame) {
      Shot shot = {.frame = FIRST_FRAME + frame, .camera = camera, .last = camera, .traced = camera, .history = frame != 0, .picks_hold = frame != 0, .torches = true, .lights = 1, .lights_last = 1,
                   .wall = WALL_STRIPES, .plane = {0.f, 0.f, 1.f, 500.f}};  // dark up to 250 m and from 500 to 750 m, for the sun and the torch
      card.Run(&kernels, shot);
      if (frame >= 60) {  // each of the four marched pixels once
        const std::vector<Float4> shown = card.Shown(card.ShippedTent(), shot.frame, SIZE);
        const auto add = [&](uint32_t x, std::array<double, 2>* to) {
          for (uint32_t y = 0; y < SIZE[1]; ++y) {
            const Float4& pixel = shown[(size_t{y} * SIZE[0]) + x];
            (*to)[0] += Luminance(pixel);
            (*to)[1] += pixel[3];
          }
        };
        for (uint32_t side = 1; side <= 2; ++side) {
          add(POST_FROM - side, &beside);
          add(POST_TO - 1 + side, &beside);
          add(POST_FROM - side - 40, &away);
          add(POST_TO - 1 + side + 40, &away);
        }
      }
      card.Keep();
    }
    const double glow = (beside[0] / away[0]) - 1.;
    const double share = (beside[1] / away[1]) - 1.;
    std::printf("INFO F9 %s: beside the post %+.2f %% of glow, %+.2f %% of the sun's share (away %.4g, %.4f)\n", build.name.c_str(), glow * 100., share * 100., away[0] / (SIZE[1] * 16.), away[1] / (SIZE[1] * 16.));
    return std::abs(glow) <= 0.02 && std::abs(share) <= 0.02 && away[0] > 0.;
  };
  Report(judge({}), "F9 far fog beside a near post is as far fog elsewhere, within 2 %");
  // The mark of an older frame's value keeps such a texel out of its neighbours by itself, so the fault leaves out both.
  Caught(!judge({.name = "ray_without_fog_writes_lit", .march = {{"            now = last;\n", "            now = float4(0.f, 0.f, 0.f, 1.f);\n"}, {"    now.a = OldFogShare(now.a);\n", ""}}}), "F9 the history thrown away on a ray without fog");
}

// F10.
void BehindAPost(gpu::Device* device, const Paths& paths) {
  constexpr Pixel SIZE = {192, 32};
  constexpr uint32_t POST_FROM = 80;  // whole texels
  constexpr uint32_t POST_TO = 112;
  constexpr uint32_t FRAMES = 64;
  Card card(device, paths, SIZE, {8, 8}, 128);
  const Camera camera = Camera::At({0., 5., 0.}, 0., 0., 0.005, 6.);
  const std::vector<Torch> torch = {{.place = {20., 5., 400.}, .reach = 40.f, .colour = {574.f, 400.f, 200.f}}};
  std::vector<Torch> out = torch;
  out.front().colour = {};
  const auto left = [&](const Build& build) {  // of the old glow, beside the post and away from it
    Card::Kernels kernels = card.Make(build);
    card.SetSun({0.6, 0.64, 0.48}, true, DistanceFog(50.f, 200.f));
    std::array<double, 2> glow = {};
    double before = 0.;
    for (uint32_t frame = 0; frame < 2 * FRAMES; ++frame) {
      if (frame % FRAMES == 0) {
        const bool post = frame != 0;
        card.SetPositions(camera, [&](uint32_t x, uint32_t, const Vector&) { return (post && x >= POST_FROM && x < POST_TO) ? 20. : 800.; });
        card.SetGameTorches(post ? out : torch, camera.eye);
      }
      const Shot shot = {.frame = FIRST_FRAME + frame, .camera = camera, .last = camera, .traced = camera, .history = frame != 0, .torches = true, .game = true, .lights = 1, .lights_last = 1};
      card.Run(&kernels, shot);
      if (frame % FRAMES >= FRAMES - 4) {  // each of the four marched pixels once
        const std::vector<Float4> shown = card.Shown(card.ShippedTent(), shot.frame, SIZE);
        for (uint32_t y = 0; y < SIZE[1]; ++y) {
          const auto light = [&](uint32_t x) { return Luminance(shown[(size_t{y} * SIZE[0]) + x]) / (2. * 4. * SIZE[1]); };
          if (frame < FRAMES) {
            before += light(POST_FROM - 1) + light(POST_TO);
          } else {
            glow[0] += light(POST_FROM - 1) + light(POST_TO);
            glow[1] += light(POST_FROM - 40) + light(POST_TO + 39);
          }
        }
      }
      card.Keep();
    }
    std::printf("INFO F10 %s: %.4g of light, then %.4f %% of it beside the post, %.4f %% away from it\n", build.name.c_str(), before, 100. * glow[0] / before, 100. * glow[1] / before);
    return (before > 0.) ? glow[0] / before : 1.;
  };
  // Without the bound that ends the game's own torches at once, so that what the history hands on shows.
  const Change no_bound = {"const float bound = KeptShare(last_whole, torch_whole);", "const float bound = 1.f;"};
  const double kept = left({.name = "no_bound", .march = {no_bound}});
  Report(kept <= 0.02, std::format("F10 a torch out since a post stands: {:.2f} % of its glow beside the post", kept * 100.));
  const double unmarked = left({.name = "no_bound_unmarked", .march = {no_bound, {"    now.a = OldFogShare(now.a);\n", ""}}});
  Caught(unmarked > 0.02, std::format("F10 an older frame's value without its mark: {:.2f} %", unmarked * 100.));

  // F5: a torch put out, no post.
  card.SetPositions(camera, [](uint32_t, uint32_t, const Vector&) { return 800.; });
  const auto after = [&](const Build& build, bool game) {
    Card::Kernels kernels = card.Make(build);
    std::array<double, 2> glow = {};
    for (uint32_t frame = 0; frame < 9; ++frame) {
      const std::vector<Torch>& list = (frame == 8) ? out : torch;
      if (game) {
        card.SetGameTorches(list, camera.eye);
      } else {
        card.SetTorches(list, camera.eye);
      }
      const Shot shot = {.frame = FIRST_FRAME + frame, .camera = camera, .last = camera, .traced = camera, .history = frame != 0, .picks_hold = !game && frame != 0, .torches = true, .game = game, .lights = 1, .lights_last = 1};
      card.Run(&kernels, shot);
      if (frame >= 7) {
        for (const Float4& texel : card.ReadMarch()) glow[frame - 7] += Luminance(texel);
      }
      card.Keep();
    }
    return glow[1] / glow[0];
  };
  const double game_left = after({}, true);
  const double real_left = after({}, false);
  Report(game_left == 0. && std::abs(real_left - 0.92) <= 0.01, std::format("F5 a torch put out: the next frame has {:.4f} of the light of the game's own, {:.4f} of a real one", game_left, real_left));
  const double unbound = after({.name = "no_bound", .march = {no_bound}}, true);
  Caught(unbound > 0.01, std::format("F5 the game's own torches without the bound: {:.4f}", unbound));
}

constexpr double TOWN_PITCH = -0.06;
constexpr double TOWN_TANGENT = 0.35;  // the lowest ray meets the ground about 100 m away, behind the start of most weathers' fog
struct TownView {
  const std::vector<Torch>& torches;
  Camera camera;
  double ground = 0.;
};

TownView ViewOf(const std::vector<Torch>& torches) {
  std::array<std::vector<double>, 3> places;
  for (const Torch& torch : torches) {
    for (size_t axis = 0; axis < 3; ++axis) places[axis].push_back(torch.place[axis]);
  }
  Vector middle = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    std::ranges::nth_element(places[axis], places[axis].begin() + static_cast<ptrdiff_t>(places[axis].size() / 2));
    middle[axis] = places[axis][places[axis].size() / 2];
  }
  return {.torches = torches, .camera = Camera::At({middle[0], middle[1] + 40., middle[2] - 250.}, 0., TOWN_PITCH, TOWN_TANGENT), .ground = middle[1] - 2.5};
}

struct Means {
  std::vector<double> mean;   // a ray
  std::vector<double> error;  // its standard error, by blocks
};

struct Judged {
  size_t outside = 0;
  size_t noisy = 0;  // an error over 2 %
  double worst = 0.;
  double together = 0.;
  double error = 0.;
  std::string Words() const { return std::format("{} of 64 rays outside, {} too noisy to say, at most {:.2f} % off (standard error up to {:.2f} %), all together {:+.3f} %", outside, noisy, worst * 100., error * 100., together * 100.); }
};

Judged Judge(const Means& got, const std::vector<double>& right) {
  Judged judged;
  double sum = 0.;
  double rights = 0.;
  for (size_t ray = 0; ray < right.size(); ++ray) {
    const double off = (got.mean[ray] / right[ray]) - 1.;
    const double error = got.error[ray] / right[ray];
    if (!(std::abs(off) <= (3. * error) + 0.01)) ++judged.outside;
    if (error > 0.02) ++judged.noisy;
    judged.worst = std::max(judged.worst, std::abs(off));
    judged.error = std::max(judged.error, error);
    sum += got.mean[ray];
    rights += right[ray];
  }
  judged.together = (sum / rights) - 1.;
  return judged;
}

// The town's rays: 8 x 8 of a small picture; the light cells a High of 1080p's.
class TownRays {
 public:
  TownRays(gpu::Device* device, const Paths& paths, const TownView& view) : card(device, paths, SIZE, {60, 34}), view_(view) { Look(view.camera); }

  void Look(const Camera& camera) {
    card.SetPositions(camera, [&](uint32_t, uint32_t, const Vector& direction) {
      const double down = (camera.eye[1] - view_.ground) / -direction[1];
      return (direction[1] < -1e-3 && down < 3000.) ? down : 0.;
    });
    card.SetTorches(view_.torches, camera.eye);
  }
  Shot Still() const {
    const auto count = static_cast<uint32_t>(view_.torches.size());
    return {.camera = view_.camera, .last = view_.camera, .traced = view_.camera, .torches = true, .lights = count, .lights_last = count};
  }
  std::vector<double> Truth(const Shot& shot) {
    std::vector<double> light;
    for (const Float4& texel : card.Truth(shot, NOISE_FRAMES)) light.push_back(Luminance(texel));
    return light;
  }

  struct Asked {
    uint32_t frames = 4096;
    bool history = false;
    std::vector<double> right;  // with it: goes on up to MOST_FRAMES while a ray's error is over 2 % of it
    std::function<void(uint32_t step, Shot* shot)> each;
  };
  Means Average(Card::Kernels* kernels, const Shot& still, const Asked& asked) {
    constexpr uint32_t WARM = 64;
    card.ClearSums(MOST_FRAMES / BLOCK_FRAMES);
    uint32_t done = 0;
    for (uint32_t frames = asked.frames;; frames *= 2) {
      for (; done < frames + WARM; ++done) {
        Shot shot = still;
        shot.frame = FIRST_FRAME + done;
        shot.picks_hold = done != 0;
        shot.history = asked.history && done != 0;
        if (asked.each) asked.each(done, &shot);
        card.Run(kernels, shot);
        if (done >= WARM) card.AddTo((done - WARM) / BLOCK_FRAMES);
        if (asked.history) card.Keep();
      }
      const uint32_t blocks = frames / BLOCK_FRAMES;
      const std::vector<std::vector<Float4>> sums = card.Sums(blocks);
      Means means;
      for (uint32_t ray = 0; ray < card.Texels(); ++ray) {
        double sum = 0.;
        double squares = 0.;
        for (const auto& block : sums) {
          const double light = Luminance(block[ray]);
          sum += light / blocks;
          squares += light * light / blocks;
        }
        means.mean.push_back(sum);
        means.error.push_back(std::sqrt(std::max(squares - (sum * sum), 0.) / (blocks - 1.)));
      }
      if (asked.right.empty() || frames * 2 > MOST_FRAMES || Judge(means, asked.right).noisy == 0) return means;
    }
  }

  static constexpr Pixel SIZE = {16, 16};
  Card card;

 private:
  const TownView& view_;
};

// L1 to L4, L7, L10.
void Torches(gpu::Device* device, const Paths& paths, const std::vector<Fog>& weathers, const std::vector<Torch>& town) {
  const TownView view = ViewOf(town);
  const Fog& middle_fog = weathers[weathers.size() / 2];
  const Fog& thick_fog = weathers[weathers.size() * 9 / 10];
  const Vector sun = {0.6, 0.64, 0.48};
  TownRays rays(device, paths, view);
  Card& card = rays.card;
  const Shot still = rays.Still();
  std::printf("INFO %zu torches; the eye at %.0f %.0f %.0f\n", town.size(), view.camera.eye[0], view.camera.eye[1], view.camera.eye[2]);

  Card::Kernels shipped = card.Make({});
  card.SetSun(sun, false, middle_fog);
  const std::vector<double> middle_truth = rays.Truth(still);
  card.SetSun(sun, false, thick_fog);
  const std::vector<double> thick_truth = rays.Truth(still);
  if (std::ranges::min(middle_truth) <= 0. || std::ranges::min(thick_truth) <= 0.) gpu::Fail("a ray of the town without torch light: another view is needed");
  const auto passes = [](const Judged& judged) { return judged.outside == 0 && judged.noisy == 0; };
  {
    const Judged judged = Judge(rays.Average(&shipped, still, {.right = thick_truth}), thick_truth);
    Report(passes(judged), "L1 a town in thick weather, no rays: " + judged.Words());
    // The history blends neighbouring texels, so here all 64 rays are nearly one.
    const Camera narrow = Camera::At(view.camera.eye, 0., TOWN_PITCH, 0.002);
    rays.Look(narrow);
    Shot one_way = still;
    one_way.camera = one_way.last = one_way.traced = narrow;
    const std::vector<double> narrow_truth = rays.Truth(one_way);
    const Judged with_history = Judge(rays.Average(&shipped, one_way, {.history = true, .right = narrow_truth}), narrow_truth);
    Report(passes(with_history), "L1, F5 the same with the march's history: " + with_history.Words());
    rays.Look(view.camera);
    card.SetSun(sun, false, middle_fog);
    const Judged in_middle = Judge(rays.Average(&shipped, still, {.right = middle_truth}), middle_truth);
    Report(passes(in_middle), "L1 in a middle weather: " + in_middle.Words());
  }
  // Faults of L1, in thick weather. Four rays outside: more than the bar's own chance.
  card.SetSun(sun, false, thick_fog);
  const auto fault = [&](const Build& build, const std::string& what, const Shot& shot, const TownRays::Asked& asked, const std::vector<double>& right) {
    Card::Kernels kernels = card.Make(build);
    const Judged judged = Judge(rays.Average(&kernels, shot, asked), right);
    Caught(judged.outside >= 4, what + ": " + judged.Words());
  };
  Shot short_list = still;
  short_list.lights = short_list.lights_last = 128;
  fault({}, "L1 the list cut at 128", short_list, {.frames = 1024}, thick_truth);
  fault({.name = "torches_out_of_the_weight", .cells = {{"const float weight = target * (float)listed_lights;", "const float weight = target;"}}}, "L1 the number of torches left out of the weight", still, {.frames = 1024}, thick_truth);
  fault({.name = "no_random_start", .cells = {{"first = Random(uint4(seed, frame, DIM_FOG_CELL + 3u)) * (float)listed_lights;", "first = 0.f;"}}}, "L1 strides without a random start", still, {.frames = 1024}, thick_truth);
  fault({.name = "weight_of_another_cell", .march = {{"* pick.weight * TorchFogLeft(", "* UnpackFogPick(fog_picks[1][FogCellIndex(uint3(clamp(found + float3(3.f, 0.f, 0.f), 0.f, size - 1.f)))]).weight * TorchFogLeft("}}}, "L1 another cell's weight", still, {.frames = 1024}, thick_truth);
  fault({.name = "no_fog_on_the_lights_way", .march = {{"pick.weight * TorchFogLeft(true, FogLampPoint(torch, at, pick.uv), at));", "pick.weight);"}}}, "L1 the fog between torch and step left out of the light", still, {.frames = 1024}, thick_truth);

  // L2.
  {
    std::vector<Torch> last_alone = town;
    for (size_t index = 0; index + 1 < last_alone.size(); ++index) last_alone[index].colour = {};
    // Where the rays look: 60 m before the town's middle, over the roofs.
    last_alone.back() = {.place = view.camera.eye + Vector{4., -8., 190.}, .reach = 10.8f, .colour = {574.f, 400.f, 200.f}};
    card.SetTorches(last_alone, view.camera.eye);
    card.SetSun(sun, false, middle_fog);
    const std::vector<double> truth = rays.Truth(still);
    const Judged judged = Judge(rays.Average(&shipped, still, {.frames = 8192, .right = truth}), truth);
    Report(passes(judged), "L2 only the last torch of the list is lit: " + judged.Words());
    fault({}, "L2 the list cut at 128", short_list, {.frames = 1024}, truth);
    // L3's second half: it goes, and is in no cell of the next frame.
    Shot next = still;
    next.frame = FIRST_FRAME + 40000;
    next.picks_hold = true;
    card.Run(&shipped, next);
    size_t held = 0;
    for (const auto& pick : card.Picks()) held += ((pick[0] & 0xFFFFu) == town.size() - 1) ? 1 : 0;
    std::vector<uint32_t> now_to_last(town.size() - 1);
    std::iota(now_to_last.begin(), now_to_last.end(), 0u);
    std::vector<uint32_t> last_to_now = now_to_last;
    last_to_now.push_back(UINT32_MAX);
    last_alone.pop_back();
    card.SetTorches(last_alone, view.camera.eye, now_to_last, last_to_now);
    ++next.frame;
    next.lights = still.lights - 1;
    card.Run(&shipped, next);
    size_t left = 0;
    for (const auto& pick : card.Picks()) left += ((pick[0] & 0xFFFFu) != 0xFFFFu) ? 1 : 0;
    Report(held > 1000 && left == 0, std::format("L3 the only lit torch taken out: {} cells held it, {} hold any torch in the next frame", held, left));
  }

  // L3: another order in every frame.
  {
    card.SetSun(sun, false, thick_fog);
    const auto shuffled = [&](const Build& build, uint32_t frames, bool to_the_end) {
      Card::Kernels kernels = card.Make(build);
      std::mt19937 random(9);
      std::vector<uint32_t> order(town.size());  // a place in the list -> the torch
      std::iota(order.begin(), order.end(), 0u);
      TownRays::Asked asked = {.frames = frames, .each = [&](uint32_t, Shot*) {
                                 const std::vector<uint32_t> last = order;
                                 std::ranges::shuffle(order, random);
                                 std::vector<uint32_t> was(order.size());
                                 std::vector<uint32_t> is(order.size());
                                 std::vector<uint32_t> now_to_last(order.size());
                                 std::vector<uint32_t> last_to_now(order.size());
                                 std::vector<Torch> list;
                                 for (uint32_t place = 0; place < order.size(); ++place) {
                                   was[last[place]] = place;
                                   is[order[place]] = place;
                                   list.push_back(town[order[place]]);
                                 }
                                 for (uint32_t torch = 0; torch < order.size(); ++torch) {
                                   now_to_last[is[torch]] = was[torch];
                                   last_to_now[was[torch]] = is[torch];
                                 }
                                 card.SetTorches(list, view.camera.eye, now_to_last, last_to_now);
                               }};
      if (to_the_end) asked.right = thick_truth;
      return Judge(rays.Average(&kernels, still, asked), thick_truth);
    };
    const Judged judged = shuffled({}, 4096, true);
    Report(passes(judged), "L3 the list in another order in every frame: " + judged.Words());
    const Judged untranslated = shuffled({.name = "last_number_not_translated", .cells = {{"NO_LISTED_LIGHT : OtherListed(other.torch, false);", "NO_LISTED_LIGHT : other.torch;"}}}, 2048, false);
    Caught(untranslated.outside >= 4, "L3 last frame's number not translated: " + untranslated.Words());
    card.SetTorches(town, view.camera.eye);
  }

  // L4: the march's rays by stripes, the cells' none, so both have the same picks.
  {
    card.SetSun(sun, false, middle_fog);
    Shot walled = still;
    walled.wall = WALL_STRIPES;
    walled.plane = {0.f, 0.f, 1.f, 70.f};
    const Change every_step = {"const uint torch_each = max(steps / 12u, 1u);", "const uint torch_each = 1u;"};
    Card::Kernels each = card.Make({.name = "a_ray_a_step", .march = {every_step}});
    constexpr uint32_t WALLED_FRAMES = 16384;
    const Means right = rays.Average(&each, walled, {.frames = WALLED_FRAMES});
    const auto against = [&](Card::Kernels* kernels, uint32_t frames) {
      Means got = rays.Average(kernels, walled, {.frames = frames});
      for (size_t ray = 0; ray < got.error.size(); ++ray) got.error[ray] = std::hypot(got.error[ray], right.error[ray]);
      return Judge(got, right.mean);
    };
    const Judged judged = against(&shipped, WALLED_FRAMES);
    Report(passes(judged), "L4 one ray a group against a ray a step: " + judged.Words());
    Card::Kernels no_share = card.Make({.name = "ray_without_its_share", .march = {{"kept.light * (group / kept.share)", "kept.light"}}});
    const Judged without = against(&no_share, 2048);
    Caught(without.outside >= 4, "L4 the ray counted without its share: " + without.Words());
    Card::Kernels always_first = card.Make({.name = "always_the_first_step", .march = {{"if (group * Random(uint4(pixel, frame, lane + 4u)) < taken.share) {", "if (group == taken.share) {"}}});
    const Judged first = against(&always_first, 2048);
    Caught(first.outside >= 4, "L4 always the group's first step: " + first.Words());
  }

  // L7: the same frames with and without the clamp.
  {
    card.SetSun(sun, false, middle_fog);
    const Means free_light = rays.Average(&shipped, still, {.frames = 4096});
    const auto worst = [&](const Build& build) {
      Card::Kernels kernels = card.Make(build);
      card.Counts(true);
      const Means clamped = rays.Average(&kernels, still, {.frames = 4096});
      const std::array<uint32_t, 3> counts = card.Counts(true);
      double most = 0.;
      for (size_t ray = 0; ray < clamped.mean.size(); ++ray) most = std::max(most, std::abs((clamped.mean[ray] / free_light.mean[ray]) - 1.));
      std::printf("INFO L7 %s: %.4f %% of the steps held\n", build.name.c_str(), 100. * counts[2] / std::max(counts[1], 1u));
      return most;
    };
    const double most = worst({.name = "clamped", .clamp = true});
    Report(most <= 0.01, std::format("L7 the clamp takes at most {:.3f} % of a ray's light", most * 100.));
    const double raw = worst({.name = "clamp_on_raw_colours", .march = {{CLAMP_COUNTED.from, "light *= TestClampShare(TorchSampleShare(light));"}}, .clamp = true});
    Caught(raw > 0.01, std::format("L7 the clamp on raw colours takes {:.2f} %", raw * 100.));
  }

  // L10: one frame's noise against its own exact sum, in the last frame of a turn of 30 and in a camera that always stood there.
  {
    card.SetSun(sun, false, thick_fog);
    constexpr uint32_t TURN_FRAMES = 30;
    const auto camera_at = [&](uint32_t before) { return Camera::At(view.camera.eye, -0.017453292519943295 * before, TOWN_PITCH, TOWN_TANGENT); };
    // The picture and the list are the last frame's all along: only the cells turn, and only the last frame's march is read.
    const auto noise = [&](const Build& build, bool turns) {
      Card::Kernels kernels = card.Make(build);
      double sum = 0.;
      constexpr uint32_t RUNS = 64;
      for (uint32_t run = 0; run < RUNS; ++run) {
        Shot shot = still;
        for (uint32_t step = 0; step < TURN_FRAMES; ++step) {
          const uint32_t before = turns ? TURN_FRAMES - 1 - step : 0;
          shot.frame = FIRST_FRAME + (run * 101) + step;
          shot.camera = camera_at(before);
          shot.last = shot.traced = camera_at(before + ((turns && step != 0) ? 1 : 0));
          shot.picks_hold = step != 0;
          card.Run(&kernels, shot);
        }
        const std::vector<Float4> got = card.ReadMarch();
        const std::vector<Float4> right = card.Truth(shot, 1);
        for (size_t ray = 0; ray < got.size(); ++ray) {
          const double off = (Luminance(got[ray]) / std::max(Luminance(right[ray]), 1e-12)) - 1.;
          sum += std::min(off * off, 1e4) / static_cast<double>(got.size() * RUNS);
        }
      }
      return std::sqrt(sum);
    };
    const double stood = noise({}, false);
    const double turned = noise({}, true);
    Report(turned <= 1.5 * stood, std::format("L10 one frame's noise {:.1f} % after a turn of 1 degree a frame, {:.1f} % of a still camera", turned * 100., stood * 100.));
    const double other_size = noise({.name = "last_cell_by_the_stores_size", .cells = {{"int3 last_cell = int3(last * float3(size));", "int3 last_cell = int3(last * float3(size * int3(4, 4, 1)));"}}}, true);
    Caught(other_size > 1.5 * stood, std::format("L10 the last frame's cell by the smoke store's size: {:.1f} %", other_size * 100.));
    // The next fault in a mist: of all weathers the one that hides the most within 50 m at the camera's height, and not all. In the thick weather above
    // the fog between a torch and a cell takes too little to tell: 33.5 % of noise against 24.2 %.
    const auto within_50 = [&](const Fog& fog) { return fog.Opacity(50., 50., view.camera.eye[1]); };
    card.SetSun(sun, false, *std::ranges::max_element(weathers, {}, [&](const Fog& fog) { return (within_50(fog) < 1.) ? within_50(fog) : 0.; }));
    const double in_mist = noise({}, false);
    const double no_fog = noise({.name = "no_fog_in_the_target", .cells = {{"Luminance(FogLightOn(ListedLightOf(torch, false), at, uv));", "Luminance(FogTorchPower(ListedLightOf(torch, false))) / max(dot(ListedLightOf(torch, false).place.xyz - at, ListedLightOf(torch, false).place.xyz - at), 1e-6f);"},
                                                                            {"Luminance(FogLightOn(ListedLightOf(other.torch, false), at, other.uv));", "Luminance(FogTorchPower(ListedLightOf(other.torch, false))) / max(dot(ListedLightOf(other.torch, false).place.xyz - at, ListedLightOf(other.torch, false).place.xyz - at), 1e-6f);"}}}, false);
    Caught(no_fog > 1.5 * in_mist, std::format("L10, L13 no fog in the picks' target, in a mist: {:.1f} %, {:.1f} % with it", no_fog * 100., in_mist * 100.));
  }
}

// L8.
void OneLamp(gpu::Device* device, const Paths& paths, const std::vector<Fog>& weathers) {
  constexpr Pixel SIZE = {2, 2};
  constexpr double WAY = 428.;
  constexpr double MIDDLE = 150.;
  constexpr double OFF = 3.;
  const Fog& fog = weathers[weathers.size() * 9 / 10];
  Card card(device, paths, SIZE, {8, 8});
  const Camera camera = Camera::At({0., 5., 0.}, 0., 0., 1e-5);  // the four pixels are one ray
  card.SetPositions(camera, [&](uint32_t, uint32_t, const Vector&) { return WAY; });
  card.SetSun({0., 1., 0.}, false, fog);
  const Torch lamp = {.place = camera.eye + Vector{OFF, 0., MIDDLE}, .reach = 10.8f, .colour = {574.f, 574.f, 574.f}};
  card.SetTorches({lamp}, camera.eye);
  Shot shot = {.camera = camera, .last = camera, .traced = camera, .torches = true, .lights = 1, .lights_last = 1, .wall = WALL_NEAREST, .plane = {0.f, 0.f, 1.f, static_cast<float>(MIDDLE)}, .dark = 6.f};
  double right = 0.;
  double whole = 0.;
  constexpr double PIECE = 0.5;
  for (double at = 0.; at < WAY; at += PIECE) {
    const double place = at + (PIECE * 0.5);
    const double weight = std::max(fog.Opacity(at + PIECE, at + PIECE, camera.eye[1]) - fog.Opacity(at, at, camera.eye[1]), 0.);
    whole += weight;
    if (std::abs(place - MIDDLE) > 6.) continue;
    const double distance = std::hypot(OFF, place - MIDDLE);
    right += weight * 574. * cells_reference::FIT_SMOOTH * lamp.reach * lamp.reach / (distance * distance) * (1. - fog.Opacity(distance, distance, camera.eye[1]));
  }
  right /= whole;
  const auto off = [&](const std::string& name, const Changes& changes) {
    Card::Kernels kernels = card.Make({.name = name, .march = changes});
    double sum = 0.;
    constexpr uint32_t FRAMES = 4096;
    card.ClearSums(FRAMES / BLOCK_FRAMES);
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      shot.frame = FIRST_FRAME + frame;
      shot.picks_hold = frame != 0;
      card.Run(&kernels, shot);
      card.AddTo(frame / BLOCK_FRAMES);
    }
    for (const auto& block : card.Sums(FRAMES / BLOCK_FRAMES)) sum += Luminance(block[0]) * BLOCK_FRAMES / FRAMES;
    return (sum / right) - 1.;
  };
  const double form = off("as_shipped", {});
  Report(std::abs(form) <= 0.05, std::format("L8 a lamp 3 m beside the ray, its nearest 12 m lit: {:+.2f} % off the sum in pieces", form * 100.));
  const double even = off("even_start", {{"(from + each * Random(uint4(pixel, frame, lane + 6u)));", "lerp(taken.piece.x, taken.piece.y, Random(uint4(pixel, frame, lane + 6u)));"}});
  Caught(std::abs(even) > 0.05, std::format("L8 an even start over the step: {:+.2f} %", even * 100.));
  const double pieces = off("piece_drawn_evenly", {{"const float light = FalloffMean(float2(from, from + each), middle, off);", "const float light = FalloffMean(taken.piece, middle, off);"}});
  Caught(std::abs(pieces) > 0.05, std::format("L8 the piece drawn evenly: {:+.2f} %", pieces * 100.));
}

// L6.
void GameTorches(gpu::Device* device, const Paths& paths, const std::vector<Fog>& weathers, const std::vector<Torch>& town) {
  constexpr Pixel SIZE = {32, 32};
  const TownView view = ViewOf(town);
  Card card(device, paths, SIZE, {8, 8}, 16);
  struct Case {
    SunScene scene;
    Camera camera;
    uint32_t frame = 0;
    std::vector<double> distances;
    std::vector<double> right;  // a texel; under 0: left out
  };
  std::mt19937 random(17);
  std::uniform_real_distribution<double> even(0., 1.);
  std::vector<Case> cases(3);
  size_t left_out = 0;
  size_t lit = 0;
  for (size_t index = 0; index < cases.size(); ++index) {
    Case& one = cases[index];
    // Over the town, then in its streets: a middle and a thick weather, and a fog whose numbers are not known yet.
    one.camera = (index == 0) ? view.camera : Camera::At({view.camera.eye[0], view.ground + 3., view.camera.eye[2] + 250.}, 1.9 * static_cast<double>(index), 0.02, 0.6);
    one.scene.fog = weathers[(index == 0) ? weathers.size() / 2 : weathers.size() * 9 / 10];
    one.scene.numbers = index != 2;
    one.scene.eye_height = one.camera.eye[1];
    one.frame = FIRST_FRAME + (random() % 5000u);
    for (uint32_t pixel = 0; pixel < SIZE[0] * SIZE[1]; ++pixel) one.distances.push_back((even(random) < 0.4) ? 0. : 5. * std::pow(1000., even(random)));
    card.SetPositions(one.camera, [&](uint32_t x, uint32_t y, const Vector&) { return one.distances[(size_t{y} * SIZE[0]) + x]; });
    const std::array<double, 2> corner = {twattila::dlaa_helper::TorchGridCorner(static_cast<float>(one.camera.eye[0])), twattila::dlaa_helper::TorchGridCorner(static_cast<float>(one.camera.eye[2]))};
    for (uint32_t texel = 0; texel < card.Texels(); ++texel) {
      const Pixel pixel = MarchedPixel(texel % card.TexelSize()[0], texel / card.TexelSize()[0], one.frame, SIZE);
      const auto [direction, way] = RayOf(card, one.camera, pixel, SIZE);
      // Where the ray leaves the grid's ground.
      double grid_end = way;
      for (const size_t axis : {size_t{0}, size_t{2}}) {
        const double from = one.camera.eye[axis] - corner[axis / 2];
        const double side = (direction[axis] > 0.) ? (double{TORCH_GRID_CELL} * TORCH_GRID_CELLS) - from : -from;
        if (std::abs(direction[axis]) > 1e-9) grid_end = std::min(grid_end, side / direction[axis]);
      }
      const auto glow_of = [&](double nudge) {
        std::vector<Step> steps;
        MarchSun(one.scene, direction, way, pixel, one.frame, nudge, &steps);
        double sum = 0.;
        double weights = 0.;
        for (const Step& step : steps) weights += step.weight;
        for (const Torch& torch : town) {
          const Vector to_torch = torch.place - one.camera.eye;
          const double middle = cells_reference::Dot(to_torch, direction);
          const double beside = cells_reference::Length(to_torch - (direction * middle));
          if (beside >= torch.reach) continue;
          const double half = std::sqrt((double{torch.reach} * torch.reach) - (beside * beside));
          double light = 0.;
          for (const Step& step : steps) {
            const double low = std::max(step.start, middle - half);
            const double high = std::min({step.end, middle + half, grid_end});
            // By Simpson's rule, each side of the torch for itself: the falloff bends where the ray passes it.
            for (const auto& [from, to] : {std::pair{low, std::min(high, middle)}, std::pair{std::max(low, middle), high}}) {
              if (to <= from) continue;
              constexpr int PIECES = 32;
              double part = 0.;
              for (int at = 0; at <= PIECES; ++at) {
                const double along = from + ((to - from) * at / PIECES) - middle;
                const double left = std::max(1. - (std::hypot(along, beside) / torch.reach), 0.);
                part += (torch.linear ? left : left * left) * ((at == 0 || at == PIECES) ? 1. : ((at & 1) != 0) ? 4. : 2.);
              }
              light += part * (to - from) / (3. * PIECES) * step.weight / (step.end - step.start);
            }
          }
          sum += light * ((0.2126 * torch.colour[0]) + (0.7152 * torch.colour[1]) + (0.0722 * torch.colour[2]));
        }
        return (weights > 0.) ? sum / weights : 0.;
      };
      const double right = glow_of(0.);
      const bool sure = std::ranges::all_of(std::array{-1., 1.}, [&](double nudge) { return std::abs(glow_of(nudge) - right) <= (0.25 * BAR * right) + 2.5e-6; });
      if (!sure) ++left_out;
      if (sure && right > 0.) ++lit;
      one.right.push_back(sure ? right : -1.);
    }
  }
  const auto outside = [&](const Build& build) {
    Card::Kernels kernels = card.Make(build);
    size_t wrong = 0;
    double worst = 0.;
    for (const Case& one : cases) {
      card.SetPositions(one.camera, [&](uint32_t x, uint32_t y, const Vector&) { return one.distances[(size_t{y} * SIZE[0]) + x]; });
      card.SetSun({0., 1., 0.}, false, one.scene.fog, one.scene.numbers);
      card.SetGameTorches(town, one.camera.eye);
      const auto count = static_cast<uint32_t>(town.size());
      card.Run(&kernels, {.frame = one.frame, .camera = one.camera, .last = one.camera, .traced = one.camera, .torches = true, .game = true, .lights = count, .lights_last = count});
      const std::vector<Float4> march = card.ReadMarch();
      for (size_t texel = 0; texel < march.size(); ++texel) {
        if (one.right[texel] < 0.) continue;
        const double off = std::abs(Luminance(march[texel]) - one.right[texel]) / ((one.right[texel] * BAR) + 1e-5);
        worst = std::max(worst, off);
        if (!(off <= 1.)) ++wrong;
      }
    }
    std::printf("INFO L6 %s: %zu rays outside, at most %.3f bars off\n", build.name.c_str(), wrong, worst);
    return wrong;
  };
  const size_t rays = size_t{card.Texels()} * cases.size();
  const size_t wrong = outside({});
  Report(wrong == 0 && left_out * 5 <= rays && lit > 200, std::format("L6 the game's own torches, all of a town: {} of {} rays outside, {} left out, {} lit", wrong, rays, left_out, lit));
  const std::vector<Build> faults = {
      {.name = "first_8_of_a_cell", .march = {{"entry < last; ++entry", "entry < min(last, torch_grid_starts[cell] + 8u); ++entry"}}},  // our own town has at most 26 in one
      {.name = "grid_without_the_eye", .march = {{"(camera.xz + torch_grid_eye) / TORCH_GRID_CELL", "camera.xz / TORCH_GRID_CELL"}}},
      {.name = "both_sides_at_once", .march = {{"    } else {\n      walk.cell.y += walk.turn.y;", "    }\n    {\n      walk.cell.y += walk.turn.y;"}}},
      {.name = "piece_to_the_steps_end", .march = {{"min(end, middle + sqrt(half_squared))", "min(to, middle + sqrt(half_squared))"}}},
  };
  for (const Build& fault : faults) Caught(outside(fault) > 16, "L6 " + fault.name);
}

// L6b.
void OneGameTorch(gpu::Device* device, const Paths& paths) {
  constexpr double WAY = 3000.;
  constexpr double MIDDLE = 1000.;
  constexpr double OFF = 1.8;
  constexpr double REACH = 6.;
  Card card(device, paths, {2, 2}, {8, 8}, 16);
  const Camera camera = Camera::At({6.2, 5., 0.}, 0., 0., 1e-5);  // the four pixels are one ray; the torch stands in the middle of a ground cell
  card.SetPositions(camera, [&](uint32_t, uint32_t, const Vector&) { return WAY; });
  card.SetSun({0., 1., 0.}, false, {}, false);
  card.SetGameTorches({{.place = camera.eye + Vector{OFF, 0., MIDDLE}, .reach = REACH, .colour = {574.f, 574.f, 574.f}}}, camera.eye);
  const double half = std::sqrt((REACH * REACH) - (OFF * OFF));
  Shot shot = {.camera = camera, .last = camera, .traced = camera, .torches = true, .game = true, .lights = 1, .lights_last = 1, .wall = WALL_NEAREST,
               .plane = {0.f, 0.f, 1.f, static_cast<float>(MIDDLE - (0.75 * half))}, .dark = static_cast<float>(0.25 * half)};
  double right = 0.;
  double half_lit = 0.;
  double whole = 0.;
  constexpr double PIECE = 0.1;
  for (double at = -half; at < half; at += PIECE) {
    const double along = at + (PIECE * 0.5);
    const double left = std::max(1. - (std::hypot(along, OFF) / REACH), 0.);
    const double light = left * left * 574. * PIECE / WAY;
    whole += light;
    if (along < -0.5 * half) right += light;
    if (along < 0.) half_lit += light;
  }
  const auto judge = [&](const std::string& name, const Changes& changes, bool history = false) {
    Card::Kernels kernels = card.Make({.name = name, .march = changes, .slices = 16});
    constexpr uint32_t BLOCKS = 4096 / BLOCK_FRAMES;
    card.ClearSums(BLOCKS);
    for (uint32_t frame = 0; frame < 4096; ++frame) {
      shot.frame = FIRST_FRAME + frame;
      shot.history = history && frame != 0;
      card.Run(&kernels, shot);
      card.AddTo(frame / BLOCK_FRAMES);
      if (history) card.Keep();
    }
    double sum = 0.;
    double squares = 0.;
    for (const auto& block : card.Sums(BLOCKS)) {
      const double light = Luminance(block[0]);
      sum += light / BLOCKS;
      squares += light * light / BLOCKS;
    }
    const double error = std::sqrt(std::max(squares - (sum * sum), 0.) / (BLOCKS - 1.));
    const double wanted = history ? half_lit : right;
    const std::string words = std::format("{:.2f} % of the torch's light, right {:.2f} %, standard error {:.2f} %", 100. * sum / whole, 100. * wanted / whole, 100. * error / whole);
    return std::pair{std::abs(sum - wanted) <= (3. * error) + (0.01 * whole), words};
  };
  const auto [passed, words] = judge("as_shipped", {});
  Report(passed, "L6b one torch, a quarter of its stretch lit: " + words);
  const Change even = {"(from + each * saturate(left / max(light, 1e-20f)))", "lerp(taken.piece.x, taken.piece.y, u)"};
  const auto [even_passed, even_words] = judge("even_over_the_piece", {even});
  Caught(!even_passed, "L6b the start even over the piece: " + even_words);
  const auto [step_passed, step_words] = judge("over_the_whole_step", {{"taken.piece = piece;\n            u /= keep;", "taken.piece = step_piece;\n            u /= keep;"}});
  Caught(!step_passed, "L6b the start over the whole step: " + step_words);
  // Half of the stretch lit, with the history: a frame's one ray sees the torch or not, the mean of the frames is the light that arrives.
  shot.plane[3] = static_cast<float>(MIDDLE - (0.5 * half));
  shot.dark = static_cast<float>(0.5 * half);
  const auto [kept_passed, kept_words] = judge("half_lit_with_the_history", {}, true);
  Report(kept_passed, "L6b half of the stretch lit, with the history: " + kept_words);
  const Change by_the_coin = {"KeptShare(last_whole, torch_whole);", "KeptShare(dot(last.rgb, MARCH_LUMINANCE), dot(now.rgb, MARCH_LUMINANCE));"};
  const auto [coin_passed, coin_words] = judge("bound_by_what_the_ray_let_through", {by_the_coin}, true);
  Caught(!coin_passed, "L6b the history bound by the light behind this frame's one ray: " + coin_words);

  // A quarter of the stretch lit again, 1,024 texels of one ray: after 100 frames the torch falls to a fifth.
  Card wide(device, paths, {64, 64}, {8, 8}, 16);
  wide.SetPositions(camera, [&](uint32_t, uint32_t, const Vector&) { return WAY; });
  wide.SetSun({0., 1., 0.}, false, {}, false);
  shot.plane[3] = static_cast<float>(MIDDLE - (0.75 * half));
  shot.dark = static_cast<float>(0.25 * half);
  const auto falls = [&](const std::string& name, const Changes& changes, bool keep_whole = true) {
    Card::Kernels kernels = wide.Make({.name = name, .march = changes, .slices = 16});
    constexpr uint32_t ROUNDS = 4;
    constexpr uint32_t FRAMES = 101;
    std::array<double, 2> glow = {};
    double kept_whole = 0.;
    for (uint32_t frame = 0; frame < ROUNDS * FRAMES; ++frame) {
      const uint32_t step = frame % FRAMES;
      if (step == 0 || step == FRAMES - 1) {
        const float bright = (step == 0) ? 574.f : 574.f / 5.f;
        wide.SetGameTorches({{.place = camera.eye + Vector{OFF, 0., MIDDLE}, .reach = REACH, .colour = {bright, bright, bright}}}, camera.eye);
      }
      shot.frame = FIRST_FRAME + frame;
      shot.history = step != 0;
      wide.Run(&kernels, shot);
      if (step >= FRAMES - 2) {
        for (const Float4& texel : wide.ReadMarch()) glow[step - (FRAMES - 2)] += Luminance(texel);
      }
      if (step == FRAMES - 2) kept_whole += wide.MeanWhole() / ROUNDS;
      wide.Keep(keep_whole);
    }
    const double left = glow[1] / glow[0];
    const std::string words = std::format("{:.3f} of the old glow in the next frame, {:.2f} % of its light without shadows kept beside it", left, 100. * kept_whole / whole);
    return std::array{std::pair{left >= 0.32 && left <= 0.45, words}, std::pair{std::abs(kept_whole - whole) <= 0.01 * whole, words}};
  };
  const auto fifth = falls("falls_to_a_fifth", {});
  Report(fifth[0].first && fifth[1].first, "L6b the torch falls to a fifth: " + fifth[0].second);
  const auto upper_end = falls("only_the_bands_upper_end", {{"const float bound = KeptShare(last_whole, torch_whole);", "const float bound = min(1.f, 2.f * torch_whole / max(dot(last.rgb, MARCH_LUMINANCE), 1e-12f));"}});
  Caught(!upper_end[0].first, "L6b the shadowed light held under twice the whole one: " + upper_end[0].second);
  const auto not_copied = falls("falls_to_a_fifth", {}, false);
  Caught(!not_copied[0].first, "L6b the light without shadows not handed on to the next frame: " + not_copied[0].second);
  const auto unweighed = falls("whole_without_its_weights", {{"torch_whole = clamp(torch_whole / weights, 0.f, MARCH_HIGHEST);", "torch_whole = clamp(torch_whole, 0.f, MARCH_HIGHEST);"}});
  Caught(!unweighed[1].first, "L6b the light without shadows summed without the steps' weights: " + unweighed[1].second);
}

// L9.
void Passes(gpu::Device* device, const Paths& paths, const std::vector<Fog>& weathers) {
  constexpr cells_reference::Cell CELLS = {8, 8, 16};
  constexpr uint32_t FRAMES = 6;
  constexpr uint32_t CUT = 3;
  constexpr double SHEET = 5.;  // the wall, right of the first eye
  const Fog& fog = weathers[weathers.size() / 2];
  Card card(device, paths, {16, 16}, {8, 8}, 16);
  std::mt19937 random(11);
  std::uniform_real_distribution<double> even(0., 1.);
  std::vector<Torch> all;
  for (int index = 0; index < 80; ++index) {
    const double depth = 4. * std::pow(100., even(random));
    all.push_back({.place = {depth * (even(random) - 0.5) * 1.2, 5. + (depth * (even(random) - 0.5) * 0.6), depth}, .reach = 10.8f, .colour = {574.f, static_cast<float>(300. + (200. * even(random))), 150.f}, .linear = index % 3 == 0});
  }
  const auto camera_at = [](uint32_t step) { return Camera::At({0.3 * step, 5. + (0.1 * step), 0.8 * step}, 0.02 * step, -0.02, 0.5); };
  card.SetPositions(camera_at(0), [](uint32_t, uint32_t, const Vector&) { return 0.; });
  card.SetSun({0., 1., 0.}, false, fog);
  struct Got {
    size_t wrong = 0;
    std::array<size_t, 4> judged = {};  // a pass
    std::array<size_t, 4> unsure = {};
    size_t hidden = 0;
    std::string first;
    bool Enough() const {
      return std::ranges::all_of(std::array{0, 1, 2, 3}, [&](int pass) { return unsure[pass] * 20 <= judged[pass]; });
    }
  };
  // `torches`: of the 80, this many at a time; one goes and one comes in each frame, and the list's order changes.
  const auto judge = [&](const Build& build, uint32_t torches, bool early_last) {
    Card::Kernels kernels = card.Make(build);
    Got got;
    std::vector<uint32_t> order(torches);
    std::iota(order.begin(), order.end(), 0u);
    std::vector<cells_reference::Pick> last_picks(size_t{8} * 8 * 16);
    std::mt19937 mix(3);
    for (uint32_t step = 0; step < FRAMES; ++step) {
      const std::vector<uint32_t> before = order;
      if (step != 0) {
        order[mix() % torches] = (torches + step - 1) % 80;
        std::ranges::shuffle(order, mix);
      }
      std::vector<uint32_t> now_to_last(torches, UINT32_MAX);
      std::vector<uint32_t> last_to_now(torches, UINT32_MAX);
      std::vector<Torch> list;
      for (uint32_t place = 0; place < torches; ++place) {
        list.push_back(all[order[place]]);
        const auto found = std::ranges::find(before, order[place]);
        if (found == before.end()) continue;
        now_to_last[place] = static_cast<uint32_t>(found - before.begin());
        last_to_now[now_to_last[place]] = place;
      }
      const Camera camera = camera_at(step);
      const Camera last_camera = camera_at(std::max(step, 1u) - 1);
      card.SetTorches(list, camera.eye, now_to_last, last_to_now);
      Shot shot = {.frame = FIRST_FRAME + step, .camera = camera, .last = last_camera, .traced = last_camera, .picks_hold = step != 0 && step != CUT, .torches = true, .lights = torches, .lights_last = torches,
                   .light_size = 0.3f, .cells_wall = WALL_SQUARES};
      const double sheet = SHEET - camera.eye[0];
      shot.plane = {1.f, 0.f, 0.f, static_cast<float>(sheet)};
      std::vector<std::vector<std::array<uint32_t, 4>>> cards;
      card.Run(&kernels, shot, early_last, &cards);

      cells_reference::Frame frame = {.size = CELLS, .frame = shot.frame, .far_plane = FAR_PLANE, .unit = DIFFUSE_SCALE, .history = shot.picks_hold, .last_to_now = last_to_now};
      const auto rows_of = [&](const Camera& of) {
        const Rows rows = of.Registers(camera.eye);
        cells_reference::Camera cells = {.near_plane = NEAR_PLANE};
        for (size_t column = 0; column < 4; ++column) {
          cells.row_x[column] = rows[column];
          cells.row_y[column] = rows[4 + column];
          cells.row_w[column] = rows[12 + column];
        }
        return cells;
      };
      frame.camera = rows_of(camera);
      frame.last_camera = rows_of(last_camera);
      for (const Torch& torch : list) {
        frame.torches.push_back({.place = torch.place - camera.eye, .radius = 0.3, .reach = torch.reach, .linear = torch.linear, .colour = {torch.colour[0], torch.colour[1], torch.colour[2]}});
      }
      const uint32_t shuffle = cells_reference::Pcg4d({0u, 0u, shot.frame, cells_reference::KIND_REUSE + 40u})[0];
      frame.shuffle = {static_cast<int>(shuffle & 3u), static_cast<int>((shuffle >> 2u) & 3u)};
      frame.blocked = [&](const Vector& from, const Vector& lamp, bool* close) {
        const double start = from[0] - sheet;
        const double end = lamp[0] - sheet;
        if (std::abs(end) < 0.05 || std::abs(start) < 1e-3) *close = true;  // the ray ends 2 cm before the lamp
        if (start * end >= 0.) return false;
        const double share = start / (start - end);
        const double y = (from[1] + ((lamp[1] - from[1]) * share)) / 8.;
        const double z = (from[2] + ((lamp[2] - from[2]) * share)) / 8.;
        if (std::abs(y - std::round(y)) < 1e-3 || std::abs(z - std::round(z)) < 1e-3) *close = true;
        return ((static_cast<int>(std::floor(y)) + static_cast<int>(std::floor(z))) & 1) == 0;
      };
      frame.fog_left = [&](const Vector& lamp, const Vector& place) {
        const Vector way = place - lamp;
        return 1. - fog.Opacity(cells_reference::Length(way), std::hypot(way[0], way[2]), camera.eye[1] + place[1]);
      };
      size_t pass = 0;
      // Each pass's picks against the card's, which the next pass and the next frame then start from, as the card's own do.
      last_picks = cells_reference::Passes(frame).Run(last_picks, [&](std::vector<cells_reference::Pick>* picks) {
        for (size_t cell = 0; cell < picks->size(); ++cell) {
          const std::array<uint32_t, 4>& words = cards[pass][cell];
          const cells_reference::Pick expected = std::exchange((*picks)[cell], {.torch = ((words[0] & 0xFFFFu) == 0xFFFFu) ? cells_reference::NONE : (words[0] & 0xFFFFu),
                                                                                .count = (words[0] >> 16u) & 0x7FFFu,
                                                                                .seen = (words[0] >> 31u) != 0,
                                                                                .point = {Card::FromHalf(static_cast<uint16_t>(words[1])), Card::FromHalf(static_cast<uint16_t>(words[1] >> 16u))},
                                                                                .weight = std::bit_cast<float>(words[2]),
                                                                                .target = std::bit_cast<float>(words[3])});
          const cells_reference::Pick& cards_own = (*picks)[cell];
          ++got.judged[pass];
          if (expected.doubtful) {
            ++got.unsure[pass];
            continue;
          }
          if (pass + 1 == cards.size() && expected.torch != cells_reference::NONE && !expected.seen) ++got.hidden;
          if (cards_own.torch == expected.torch && cards_own.count == expected.count && cards_own.seen == expected.seen &&
              std::abs(cards_own.weight - expected.weight) <= 2e-3 * std::max(expected.weight, 1e-6)) {
            continue;
          }
          if (got.wrong++ == 0) {
            got.first = std::format("; frame {}, pass {}, cell {}: torch {} count {} seen {} weight {:.6g}, the processor's {} {} {} {:.6g}", step, pass, cell, static_cast<int32_t>(cards_own.torch), cards_own.count,
                                    cards_own.seen, cards_own.weight, static_cast<int32_t>(expected.torch), expected.count, expected.seen, expected.weight);
          }
        }
        ++pass;
      });
    }
    return got;
  };
  const auto say = [](const Got& got) {
    return std::format("{} of {} picks differ, left out {} {} {} {} (a pass), {} hidden{}", got.wrong, std::accumulate(got.judged.begin(), got.judged.end(), size_t{0}), got.unsure[0], got.unsure[1], got.unsure[2],
                       got.unsure[3], got.hidden, got.first);
  };
  const Build base = {.name = "sixteen_slices", .slices = 16};
  const Got even_stride = judge(base, 64, false);
  Report(even_stride.wrong == 0 && even_stride.Enough() && even_stride.hidden > 20, "L9 64 torches, a stride of 2: " + say(even_stride));
  const Got forty = judge(base, 40, false);
  Report(forty.wrong == 0 && forty.Enough(), "L9 40 torches, a stride of 1.25 as in RTXDI: " + say(forty));
  const auto fault = [&](const std::string& name, const Changes& cells, const std::string& what, uint32_t torches = 64) {
    const Got got = judge({.name = name, .cells = cells, .slices = 16}, torches, false);
    Caught(got.wrong > 16, "L9 " + what + ": " + say(got));
  };
  Caught(judge(base, 64, true).wrong > 16, "L9 last frame's picks from before its neighbours");
  fault("whole_stride", {{"stride = (float)listed_lights / (float)candidates;", "stride = (float)(listed_lights / candidates);"}}, "40 torches, the stride cut to 1", 40);
  fault("whole_start", {{"first = Random(uint4(seed, frame, DIM_FOG_CELL + 3u)) * (float)listed_lights;", "first = floor(Random(uint4(seed, frame, DIM_FOG_CELL + 3u)) * (float)listed_lights);"}}, "40 torches, the start cut to a whole number", 40);
  fault("neighbour_rounded", {{"int3(float3(id) + away * FOG_NEIGHBOUR_REACH)", "int3(round(float3(id) + away * FOG_NEIGHBOUR_REACH))"}}, "a neighbour rounded, not cut");
  fault("hidden_last_pick", {{"torch < listed_lights && other.seen && other.weight > 0.f", "torch < listed_lights && other.weight > 0.f"}}, "a hidden last pick counted");
  fault("gone_torch_counted", {{"    if (torch != NO_LISTED_LIGHT && torch < listed_lights", "    if (other.torch != FOG_NO_TORCH && torch == NO_LISTED_LIGHT) pick.count += other.count;\n    if (torch != NO_LISTED_LIGHT && torch < listed_lights"}}, "a gone torch's count");
  fault("cell_without_sign", {{"last_cell = clamp(last_cell, 0, size - 1);", "last_cell = int3(min(uint3(last_cell), uint3(size - 1)));"}}, "the shuffled cell without a sign");
  fault("ray_from_the_middle", {{"pick.seen = SeesLamp(at, ", "pick.seen = SeesLamp(TestMiddle(id), "}}, "the ray from the cell's middle");
  fault("last_camera_left_out", {{"FogCellRows(march_last_rows[0], march_last_rows[1], march_last_rows[2], last_right, last_up);", "FogCellRows(view_projection[0], view_projection[1], view_projection[3], last_right, last_up);"}}, "this frame's camera for the last one's");
}

// H4, the helper's half: the far torches in the older fog pass's constants.
void AirLights() {
  static bridge::Shared shared;  // over a megabyte, a stack's whole room
  constexpr uint32_t COUNT = 32;
  shared.version = bridge::VERSION;
  shared.rt_light_count = shared.rt_air_light_count = COUNT;
  std::mt19937 random(13);
  std::uniform_real_distribution<float> even(0.f, 1.f);
  for (uint32_t index = 0; index < COUNT; ++index) {
    bridge::RtLight& torch = shared.rt_air_lights[index];
    torch = {.reach = 4.f + (20.f * even(random)), .kind = (index % 3 == 0) ? bridge::RT_LIGHT_LINEAR : bridge::RT_LIGHT_SMOOTH};
    for (size_t axis = 0; axis < 3; ++axis) {
      torch.place[axis] = 1000.f * (even(random) - 0.3f);
      torch.colour[axis] = 500.f * even(random);
      shared.rt_lights[index][axis] = torch.place[axis];
      shared.rt_light_colours[index][axis] = torch.colour[axis];
    }
    shared.rt_lights[index][3] = torch.reach;
    shared.rt_light_kinds[index] = static_cast<uint8_t>(torch.kind);
  }
  const std::array<float, 4> eye = {812.25f, 63.5f, -377.125f, 1.f};
  std::vector<uint8_t> right(shipped::LIGHT_KINDS_OFFSET + bridge::RT_ALL_LIGHTS);
  shipped::CopyLights(shared, bridge::VERSION, COUNT, eye, right.data());
  std::vector<uint8_t> got(right.size());
  shipped::CopyAirLights(shared, eye, got.data());
  Report(got == right && right != std::vector<uint8_t>(right.size()), "H4 the far torches' constants are those the same torches have in rt_lights");
  std::ranges::fill(got, uint8_t{0});
  planted::CopyAirLights(shared, eye, got.data());
  Caught(got != right, "H4 the places without the eye");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 6 && argc != 7) {
    std::printf("usage: fog_march.exe <repository> <dxc folder> <RTXDI Include> <weathers.tsv> <scratch folder> [torches: 8 floats each]\n");
    return 2;
  }
  const Paths paths = {argv[1], argv[5], argv[3]};
  const std::vector<Fog> weathers = ReadWeathers(argv[4]);
  const std::vector<Torch> town = ReadTown((argc == 7) ? argv[6] : "");
  std::printf("INFO %zu battle weathers\n", weathers.size());
  AirLights();
  gpu::Device device(argv[2], D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
  SunSum(&device, paths, weathers);
  Ends(&device, paths, weathers);
  Tent(&device, paths);
  History(&device, paths, weathers, town);
  Units(&device, paths, weathers);
  BesideAnEdge(&device, paths);
  BehindAPost(&device, paths);
  GameTorches(&device, paths, weathers, town);
  OneGameTorch(&device, paths);
  Passes(&device, paths, weathers);
  OneLamp(&device, paths, weathers);
  Torches(&device, paths, weathers, town);
  std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
