/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Do the rays follow the chances they claim? NVIDIA Falcor 2's checks (Apache-2.0) on the helper's own samplers (probe.hlsl):
// 1. chi-square: the drawn directions fall where the claimed chance says [slang/falcor2/utils/chi2.slang:177-272,
//    falcor2/utils/chi2.py:395-448 (cells under 5 pooled), :559-603, :634-692];
// 2. contract: weight x chance = the lobe x the cosine, written here a second time in doubles; the chance asked again is the
//    same; finite, unit length [tests/python/render/scattering_tests.slang:27-97];
// 3. mean: the mean weight = the lobe's integral from other random numbers, 6 standard errors + 2e-5; a rejected draw counts
//    as 0 [scattering_tests.py:143-188].
// The bounce's first ray goes the whole way: the surface's normal from its neighbours' places, the shipped random numbers, and the
// chance by ReSTIR GI's lobe through the packed surface (the sample's own W is written again in the probe). Every planted fault must
// fail its legs. The shader writes the draws, everything is judged here in doubles.
// SLOT: what a hit draws and is worth by its own material (rt_material_slot.hlsli), both forms; the mean is the white furnace too: all that
// the surface sends back of a sky of 1. `value`: a light sample's answer from the drawn direction is the lobe too. A mirror's
// draw has no density: its share, its direction and its weight are asked instead. `furnace`: white plastic, a white half metal and, seen as steeply as here, a leaf
// at its bound give back 1.
// NVIDIA room: none for the lobes alone; the rooms of balls ask the whole picture.
// Not here: the leaf's coin written inline in the paths, the sun ray's own text (rt_sun_pixel.hlsli), the bounce with the G-buffer's normal.
// [OURS: 1. a narrow lobe's own square of cells: a lobe of alpha 0.03 is smaller than one cell of the sphere (Falcor 2 tests
//  broad ones alone, test_bsdfs.py:322-323). 2. The sphere's cells summed to 10 x 3 as well: a claim 2 % too large passes among
//  5,100 cells. 3. The contract's tolerance + 1e-6 / alpha^2: a narrow lobe magnifies the rounding of n.h. No official test has
//  such narrow lobes. 4. A p between 1e-6 and the level asks three more seeds, all of which must pass; Falcor 2 rejects at once. No row
//  has needed it.]
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/rt_lobe_weight.h"
#include "../tw_hit_value.hpp"
#include "../tw_rt_neeat/gpu.hpp"

namespace {

using namespace tw_hit;

constexpr uint32_t DRAWS = 500000u;  // test_phase_functions.py:95-97, as the sphere's cells and points
constexpr uint32_t SEED = 20261223u;
constexpr int CHI_SQUARES = 115;  // all rows'; Sidak's level for a family of them (chi2.py:634-692)
constexpr double RETRY_ABOVE = 1e-6;  // a p between this and the level: three more seeds, each must pass

using Vector32 = std::array<float, 3>;
Vector Wide(const Vector32& a) { return {a[0], a[1], a[2]}; }
Vector32 Narrow(const Vector& a) { return {static_cast<float>(a[0]), static_cast<float>(a[1]), static_cast<float>(a[2])}; }

struct Verdict {
  std::string leg;
  bool passed;
  std::string text;
  double p = -1.;  // a chi-square's; below 0: not one, or no seed can help
};
using Verdicts = std::vector<Verdict>;

struct Drawn {
  Vector32 place;
  float chance;
  float weight;
  float again;
  std::array<float, 2> side;  // SLOT: the chance of the lobe drawn, 1 for a mirror's
  float value;                // SLOT: a light sample's from that direction
};
static_assert(sizeof(Drawn) == 36);

// The regularized lower incomplete gamma function [chi2.py:308-392, Cephes].
double Rlgamma(double a, double x) {
  constexpr double EPSILON = 1e-15;
  constexpr double BIG = 4503599627370496.;
  if (x == 0.) return 0.;
  const double ax = a * std::log(x) - x - std::lgamma(a);
  if (ax < -709.78271289338399) return (a < x) ? 1. : 0.;
  if (x <= 1. || x <= a) {
    double r2 = a;
    double c2 = 1.;
    double sum = 1.;
    do {
      r2 += 1.;
      c2 *= x / r2;
      sum += c2;
    } while (c2 / sum > EPSILON);
    return std::exp(ax) * sum / a;
  }
  double c = 0.;
  double y = 1. - a;
  double z = x + y + 1.;
  double p3 = 1.;
  double q3 = x;
  double p2 = x + 1.;
  double q2 = z * x;
  double answer = p2 / q2;
  double error = 1.;
  while (error > EPSILON) {
    c += 1.;
    y += 1.;
    z += 2.;
    const double yc = y * c;
    const double p = p2 * z - p3 * yc;
    const double q = q2 * z - q3 * yc;
    if (q != 0.) {
      const double next = p / q;
      error = std::abs((answer - next) / next);
      answer = next;
    } else {
      error = 1.;
    }
    p3 = p2;
    p2 = p;
    q3 = q2;
    q2 = q;
    if (std::abs(p) > BIG) {
      for (double* const value : {&p3, &p2, &q3, &q2}) *value /= BIG;
    }
  }
  return 1. - std::exp(ax) * answer;
}

int chi_squares = 0;

Verdict ChiSquare(const std::string& leg, const std::vector<double>& observed, const std::vector<double>& expected, int outside = 0) {
  ++chi_squares;
  if (outside != 0) return {leg, false, std::format("{} draws outside", outside)};
  double sum = 0.;
  std::vector<std::pair<double, double>> cells;
  for (size_t cell = 0; cell < expected.size(); ++cell) {
    if (!std::isfinite(expected[cell]) || expected[cell] < 0.) return {leg, false, "a chance below 0 or not finite"};  // chi2.py:319-322
    if (expected[cell] == 0. && observed[cell] != 0.) return {leg, false, "draws where the chance is 0"};
    sum += expected[cell] / DRAWS;
    if (expected[cell] != 0.) cells.emplace_back(expected[cell], observed[cell]);
  }
  if (sum > 1.1) return {leg, false, std::format("the chances' sum is {:.4f}", sum)};
  std::ranges::stable_sort(cells, {}, &std::pair<double, double>::first);
  double value = 0.;
  double pooled_expected = 0.;
  double pooled_observed = 0.;
  int counted = 0;
  for (const auto& [wanted, found] : cells) {
    if (wanted < 5.) {
      pooled_expected += wanted;
      pooled_observed += found;
      if (pooled_expected <= 5.) continue;
      value += (pooled_observed - pooled_expected) * (pooled_observed - pooled_expected) / pooled_expected;
      pooled_expected = pooled_observed = 0.;
    } else {
      value += (found - wanted) * (found - wanted) / wanted;
    }
    ++counted;
  }
  const int freedom = counted - 1;
  if (freedom < 1) return {leg, false, "fewer than two cells"};
  const double p = 1. - Rlgamma(freedom / 2., value / 2.);
  return {leg, p >= 1. - std::pow(0.99, 1. / CHI_SQUARES), std::format("chi2 {:.0f} of {}, p {:.3g}, sum {:.4f}", value, freedom, p, sum), p};
}

// The cells of a square [0, 1)^2, 16 x 16; `expected` empty: even.
class Square {
 public:
  static constexpr int SIDE = 16;
  void Add(double x, double y) {
    if (!(x >= -1e-4 && x <= 1.0001 && y >= -1e-4 && y <= 1.0001)) {  // chi2.py:559-563
      ++outside_;
      return;
    }
    const auto cell = [](double value) { return std::min(static_cast<int>(std::clamp(value, 0., 1.) * SIDE), SIDE - 1); };
    observed_[static_cast<size_t>(cell(y) * SIDE + cell(x))] += 1.;
  }
  Verdict Judge(const std::string& leg, const std::vector<double>& expected = std::vector<double>(SIDE * SIDE, static_cast<double>(DRAWS) / (SIDE * SIDE))) const {
    return ChiSquare(leg, observed_, expected, outside_);
  }

 private:
  std::vector<double> observed_ = std::vector<double>(SIDE * SIDE);
  int outside_ = 0;
};

// `points` a side a cell of a grid of WIDTH x HEIGHT cells that share their edges; the trapezoid rule over each cell.
std::vector<double> CellSums(const std::vector<double>& values, int width, int height, int points) {
  const int step = points - 1;
  const size_t row = static_cast<size_t>(width) * step + 1;
  std::vector<double> sums(static_cast<size_t>(width) * height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      double sum = 0.;
      for (int j = 0; j < points; ++j) {
        for (int i = 0; i < points; ++i) {
          sum += values[(static_cast<size_t>(y) * step + j) * row + static_cast<size_t>(x) * step + i] * ((i == 0 || i == step) ? 0.5 : 1.) * ((j == 0 || j == step) ? 0.5 : 1.);
        }
      }
      sums[static_cast<size_t>(y) * width + x] = sum;
    }
  }
  return sums;
}

constexpr double EDGE = 1e-6;  // so close to a plane the shader's 32 bits may stand on its other side

// A row's constants (probe.hlsl's Case) and its lobe.
struct Row {
  std::string sampler;  // CASE_*
  std::string name;
  Vector32 axis = {0.f, 0.f, 1.f};
  float a = 0.f;
  Vector32 view = {0.f, 0.f, 1.f};
  bool real = false;
  bool whole_cap = false;
  std::function<double(const Vector&)> lobe = nullptr;  // the value, over solid angle
  double tolerance = 1e-3;
  double absolute = 1e-8;  // scattering_tests.slang's
  std::function<void(gpu::Pass*)> constants = nullptr;
  Hit hit = {};
  bool white = false;  // SLOT: gives back all of a light of 1
};

struct Fault {
  std::string name;
  std::vector<std::string> flags;
  double claim_scale = 1.;
};

std::string Text(const std::string& path) {
  std::ifstream stream(path, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(stream)), {});
  std::erase(text, '\r');
  if (text.empty()) gpu::Fail("no " + path);
  return text;
}

// The place of `mark` in `text`, where it must stand exactly once.
size_t Once(const std::string& text, const std::string& mark, const std::string& what) {
  const size_t at = text.find(mark);
  if (at == std::string::npos || text.find(mark, at + 1) != std::string::npos) gpu::Fail(std::format("{}: its text is not there exactly once: {}", what, mark));
  return at;
}

class Test {
 public:
  Test(gpu::Device* gpu, std::string repository, std::string rtxdi, std::string out)
      : gpu_(gpu), repository_(std::move(repository)), rtxdi_(std::move(rtxdi)), out_(std::move(out)) {
    WriteCap(out_, "");
    draws_ = gpu_->Buffer(DRAWS * sizeof(Drawn));
    claims_ = gpu_->Buffer(LOBE_POINTS * sizeof(float));
    sun_ = gpu_->Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    positions_ = gpu_->Texture(5, 5, DXGI_FORMAT_R32G32B32A32_FLOAT);
    namespace table = twattila::dlaa_helper::lobe_weight;
    lobe_weight_ = gpu_->Texture(table::SIZE, table::SIZE, DXGI_FORMAT_R16G16_UNORM);
    gpu_->WriteTexture(lobe_weight_.Get(), table::TEXELS.data(), 4);
    // The sphere's cells [chi2.slang:104-130 SphericalDomain].
    std::vector<std::array<float, 4>> points;
    for (int y = 0; y <= SPHERE_HEIGHT * SPHERE_STEP; ++y) {
      const double row = -1. + 2. * y / (SPHERE_HEIGHT * SPHERE_STEP);
      const double sine = std::sqrt(std::max(1. - row * row, 0.));
      for (int x = 0; x <= SPHERE_WIDTH * SPHERE_STEP; ++x) {
        const double phi = -PI + 2. * PI * x / (SPHERE_WIDTH * SPHERE_STEP);
        points.push_back({static_cast<float>(std::cos(phi) * sine), static_cast<float>(std::sin(phi) * sine), static_cast<float>(-row), 0.f});
      }
    }
    sphere_count_ = static_cast<uint32_t>(points.size());
    sphere_points_ = gpu_->Upload(points.data(), points.size() * 16);
  }

  // ReflectPixel's lines for the bounded cap as a function, into `folder`; `share` not empty: a fault's line for cap_share.
  void WriteCap(const std::string& folder, const std::string& share) const {
    const std::string first = "  float cap_k = 1.f;\n";
    const std::string whole = "  float cap_share = 1.f;\n";
    const std::string last = "    cap_share = (cap_k * n_dot_v + t) / (n_dot_v + t);\n  }\n";
    const std::string text = Text(Source("rt_path.hlsli"));
    const size_t from = Once(text, first, "the bounded cap");
    std::string body = text.substr(from, Once(text, last, "the bounded cap") + last.size() - from);
    body.replace(0, first.size(), "  cap_k = 1.f;\n");
    body.replace(Once(body, whole, "the bounded cap"), whole.size(), "  cap_share = 1.f;\n");
    if (!share.empty()) body.replace(Once(body, last, "the bounded cap"), last.size(), "    " + share + "\n  }\n");
    CreateDirectoryA(folder.c_str(), nullptr);
    std::ofstream(folder + "\\lobe_cap.hlsli", std::ios::binary)
        << "void LobeCap(float3 view_local, float n_dot_v, float alpha, bool bounded, out float cap_k, out float cap_share) {\n  const bool mirror = false;\n" + body + "}\n";
  }

  // A copy of one of the helper's files with a planted fault, to be included in its place: its path in quotes.
  std::string Faulty(const std::string& file, const std::string& name, const std::vector<std::pair<std::string, std::string>>& changes) const {
    std::string text = Text(Source(file));
    for (const auto& [from, to] : changes) text.replace(Once(text, from, name), from.size(), to);
    std::string folder = Source("");
    std::ranges::replace(folder, '\\', '/');
    for (const std::string mark : {"#include \"./", "#include \"../"}) {
      for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + folder.size())) text.insert(at + 10, folder);
    }
    std::string path = std::format("{}\\{}_{}", out_, name, file.substr(file.find_last_of('/') + 1));
    std::ofstream(path, std::ios::binary) << text;
    std::ranges::replace(path, '\\', '/');
    return "\"" + path + "\"";
  }

  const std::string& Out() const { return out_; }

  // The legs of a row's sampler.
  Verdicts Judge(const Row& row, uint32_t seed, const Fault& fault = {}) {
    const std::vector<Drawn> draws = Draw(row, seed, fault);
    for (const Drawn& drawn : draws) {
      if (!std::isfinite(drawn.place[0] + drawn.place[1] + drawn.place[2] + drawn.chance + drawn.weight + drawn.again + drawn.side[0] + drawn.value)) return {{"contract", false, "a draw that is not finite"}};
    }
    if (row.sampler == "SUN") return {Disk(row, draws)};
    if (row.sampler == "LAMP") return Lamp(row, draws);
    if (row.sampler == "PICK") return Pick(draws);
    if (row.sampler == "ROULETTE") return {Ends(draws)};
    Verdicts verdicts;
    const bool lobe = row.sampler == "LOBE";
    if (!lobe || row.a >= 0.3f) {
      Sphere(row, seed, fault, draws, &verdicts);
      verdicts.push_back(Mean(row, draws));
    }
    if (lobe) verdicts.push_back(LobeSquare(row, seed, fault, draws));
    verdicts.push_back(Contract(row, draws));
    if (row.sampler == "SLOT") verdicts.push_back(LightSample(row, draws));
    if (row.white) verdicts.push_back(Furnace(draws));
    if (row.hit.Mirror()) verdicts.push_back(OneDirection(row, draws));
    return verdicts;
  }

  // The lamps of PICK: the game's light, half of them with the linear falloff, all above the surface and within reach.
  void SetLamps(gpu::Pass* pass) const {
    std::mt19937 random(7);
    const auto even = [&random](double from, double to) { return from + (to - from) * (random() / 4294967296.); };
    std::array<std::array<float, 4>, 128> lights = {};
    std::array<std::array<float, 4>, 128> colours = {};
    std::array<uint8_t, 128> kinds = {};
    for (size_t lamp = 0; lamp < 32; ++lamp) {
      const double x = even(-5., 5.);
      const double z = even(-5., 5.);
      lights[lamp] = {static_cast<float>(x), static_cast<float>(even(1., 5.)), static_cast<float>(z), 20.f};
      const double normal = std::sqrt(-2. * std::log(even(1e-9, 1.))) * std::cos(2. * PI * even(0., 1.));
      const float colour = (lamp == 3 || lamp == 17) ? 0.f : static_cast<float>(1000. * std::exp(2. * normal));
      colours[lamp] = {colour, colour * 0.6f, colour * 0.3f, 0.f};
      kinds[lamp] = static_cast<uint8_t>((lamp % 2 == 0) ? twattila::dlaa_bridge::RT_LIGHT_LINEAR : twattila::dlaa_bridge::RT_LIGHT_SMOOTH);
    }
    gpu::Device::Set(pass, "Lights", "lights", lights);
    gpu::Device::Set(pass, "Lights", "light_colours", colours);
    gpu::Device::Set(pass, "Lights", "light_kinds", kinds);
    gpu::Device::Set(pass, "Lights", "light_count", 32u);
  }

  // BOUNCE: 5 x 5 pixels of a 4K picture round its centre, of a plane through `distance` metres straight ahead.
  void SetPlane(const Vector& normal, const Vector& ahead, double distance) {
    const Vector forward = Unit(ahead);
    const Vector right = Unit(Cross({0., 1., 0.}, forward));
    const Vector up = Cross(forward, right);
    const double scale_y = 1.6;
    const double scale_x = scale_y * 9. / 16.;
    const auto as_row = [](const Vector& axis) { return std::array<float, 4>{static_cast<float>(axis[0]), static_cast<float>(axis[1]), static_cast<float>(axis[2]), 0.f}; };
    camera_ = {as_row(Scaled(right, scale_x)), as_row(Scaled(up, scale_y)), as_row(Scaled(forward, 1e-4)), as_row(forward)};
    std::array<std::array<float, 4>, 25> places = {};
    for (int y = 0; y < 5; ++y) {
      for (int x = 0; x < 5; ++x) {
        const Vector ray = Sum(forward, Sum(Scaled(right, (x - 2) * 2. / 3840. / scale_x), Scaled(up, -(y - 2) * 2. / 2160. / scale_y)));
        const Vector place = Scaled(ray, distance * Dot(normal, forward) / Dot(normal, ray));
        places[static_cast<size_t>(y * 5 + x)] = {static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2]), static_cast<float>(std::sqrt(Dot(place, place)))};
      }
    }
    gpu_->WriteTexture(positions_.Get(), places.data(), 16);
    gpu_->Execute();
  }

 private:
  static constexpr int SPHERE_WIDTH = 100;
  static constexpr int SPHERE_HEIGHT = 51;
  static constexpr int SPHERE_STEP = 15;  // 16 points a side a cell
  static constexpr int LOBE_STEP = 127;   // 128
  static constexpr int LOBE_ROW = Square::SIDE * LOBE_STEP + 1;
  static constexpr uint32_t LOBE_POINTS = static_cast<uint32_t>(LOBE_ROW) * LOBE_ROW;

  std::string Source(const std::string& file) const { return repository_ + "\\src\\games\\twattila\\dlaa_helper\\" + file; }

  gpu::Pass& Pass(const std::string& sampler, const std::string& entry, const Fault& fault) {
    const std::string key = sampler + entry + fault.name;
    const auto found = passes_.find(key);
    if (found != passes_.end()) return found->second;
    std::vector<std::string> flags = {"-D", "CASE_" + sampler, "-I", rtxdi_};
    if (sampler != "BOUNCE") flags.insert(flags.end(), {"-D", "PATH_REGIR", "-D", "UNIFIED_PT", "-D", "PATH_PROBE", "-D", "PATH_ROULETTE"});
    flags.insert(flags.end(), fault.flags.begin(), fault.flags.end());
    flags.insert(flags.end(), {"-I", out_});
    return passes_[key] = gpu_->Compile(repository_ + "\\test\\tw_rt_chances\\probe.hlsl", entry, flags);
  }

  void Dispatch(gpu::Pass* pass, const Row& row, uint32_t seed, uint32_t count) {
    gpu::Device::Set(pass, "Case", "axis", row.axis);
    gpu::Device::Set(pass, "Case", "a", row.a);
    gpu::Device::Set(pass, "Case", "view", row.view);
    gpu::Device::Set(pass, "Case", "seed", seed);
    gpu::Device::Set(pass, "Case", "count", count);
    gpu::Device::Set(pass, "Case", "real_light", row.real ? 1u : 0u);
    gpu::Device::Set(pass, "Case", "whole_cap", row.whole_cap ? 1u : 0u);
    gpu::Device::Set(pass, "Settings", "frame", seed);
    gpu::Device::Set(pass, "Settings", "width", 5u);
    gpu::Device::Set(pass, "Settings", "height", 5u);
    gpu::Device::Set(pass, "Paths", "view_projection", camera_);
    if (row.sampler == "SLOT") {
      gpu::Device::Set(pass, "Case", "slot_base", Narrow(row.hit.base));
      gpu::Device::Set(pass, "Case", "slot_kind", static_cast<uint32_t>(row.hit.kind));
      gpu::Device::Set(pass, "Case", "slot_f0", Narrow(row.hit.f0));
      gpu::Device::Set(pass, "Case", "slot_roughness", static_cast<float>(row.hit.roughness));
      gpu::Device::Set(pass, "Case", "slot_face", Narrow(row.hit.face));
      gpu::Device::Set(pass, "Case", "slot_opacity", static_cast<float>(row.hit.opacity));
      gpu::Device::Set(pass, "Case", "slot_through", static_cast<float>(row.hit.Through()));
      gpu::Device::Set(pass, "Case", "slot_leaf_light", static_cast<float>(row.hit.leaf_light));
      gpu::Device::Set(pass, "Case", "slot_with_shine", row.hit.with_shine ? 1u : 0u);
      gpu::Device::Set(pass, "Case", "slot_plain", row.hit.plain ? 1u : 0u);
    }
    if (row.constants) row.constants(pass);
    const uint32_t groups = (count + 63u) / 64u;
    gpu_->Dispatch(pass, std::min(groups, 1024u), (groups + 1023u) / 1024u, 1);
    gpu_->Execute();
  }

  std::vector<Drawn> Draw(const Row& row, uint32_t seed, const Fault& fault) {
    gpu::Pass& pass = Pass(row.sampler, "DrawMain", fault);
    // [0] toward the sun, [1] the camera, [2] its w: the game's scale of the lamps' light.
    std::vector<std::array<float, 4>> sun(16);
    sun[0] = {row.axis[0], row.axis[1], row.axis[2], 1.f};
    sun[2] = {1.f, 1.f, 1.f, 0.004f};
    gpu_->WriteTexture(sun_.Get(), sun.data(), 16);
    gpu_->Execute();
    gpu_->Bind(&pass, {{"draws", {draws_.Get(), DXGI_FORMAT_UNKNOWN, DRAWS, sizeof(Drawn)}},
                       {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                       {"reflect_lobe_weight", {lobe_weight_.Get(), DXGI_FORMAT_R16G16_UNORM}},
                       {"positions", {positions_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}}});
    Dispatch(&pass, row, seed, DRAWS);
    return gpu_->Read<Drawn>(draws_.Get(), DRAWS);
  }

  std::vector<double> Claims(const Row& row, uint32_t seed, const Fault& fault, ID3D12Resource* points, uint32_t count) {
    gpu::Pass& pass = Pass(row.sampler, "ClaimMain", fault);
    gpu_->Bind(&pass, {{"claims", {claims_.Get(), DXGI_FORMAT_UNKNOWN, count, 4}},
                       {"points", {points, DXGI_FORMAT_UNKNOWN, count, 16}},
                       {"sun", {sun_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                       {"reflect_lobe_weight", {lobe_weight_.Get(), DXGI_FORMAT_R16G16_UNORM}},
                       {"positions", {positions_.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}}});
    Dispatch(&pass, row, seed, count);
    const std::vector<float> claims = gpu_->Read<float>(claims_.Get(), count);
    std::vector<double> wide(claims.begin(), claims.end());
    for (double& claim : wide) claim *= fault.claim_scale;
    return wide;
  }

  void Sphere(const Row& row, uint32_t seed, const Fault& fault, const std::vector<Drawn>& draws, Verdicts* verdicts) {
    std::vector<double> observed(static_cast<size_t>(SPHERE_WIDTH) * SPHERE_HEIGHT);
    for (const Drawn& drawn : draws) {
      if (drawn.chance < 0.f || drawn.side[1] != 0.f) continue;
      const double phi = std::atan2(static_cast<double>(drawn.place[1]), static_cast<double>(drawn.place[0]));
      const int x = std::min(static_cast<int>((phi + PI) / (2. * PI) * SPHERE_WIDTH), SPHERE_WIDTH - 1);
      const int y = std::min(static_cast<int>(std::clamp((1. - drawn.place[2]) / 2., 0., 1.) * SPHERE_HEIGHT), SPHERE_HEIGHT - 1);
      observed[static_cast<size_t>(y) * SPHERE_WIDTH + x] += 1.;
    }
    std::vector<double> expected = CellSums(Claims(row, seed, fault, sphere_points_.Get(), sphere_count_), SPHERE_WIDTH, SPHERE_HEIGHT, SPHERE_STEP + 1);
    for (double& cell : expected) cell *= 2. * PI / (SPHERE_WIDTH * SPHERE_STEP) * 2. / (SPHERE_HEIGHT * SPHERE_STEP) * DRAWS;
    verdicts->push_back(ChiSquare("sphere", observed, expected));
    const auto grouped = [](const std::vector<double>& cells) {
      std::vector<double> groups(30);
      for (size_t cell = 0; cell < cells.size(); ++cell) groups[cell / SPHERE_WIDTH / 17 * 10 + cell % SPHERE_WIDTH / 10] += cells[cell];
      return groups;
    };
    verdicts->push_back(ChiSquare("coarse", grouped(observed), grouped(expected)));
  }

  // The lobe's own square: q = sqrt(1 - xi), xi the share of the lobe's normals nearer to the axis, and the angle. A cell by the
  // claim: chance x 4 v.h dh, dh = 2 q dq dphi / (2 pi D(h) h.z).
  Verdict LobeSquare(const Row& row, uint32_t seed, const Fault& fault, const std::vector<Drawn>& draws) {
    const double alpha_squared = static_cast<double>(row.a) * row.a;
    const Vector view = Wide(row.view);
    std::vector<std::array<float, 4>> points;
    std::vector<double> scales;
    for (int y = 0; y < LOBE_ROW; ++y) {
      const double phi = -PI + 2. * PI * y / (LOBE_ROW - 1);
      for (int x = 0; x < LOBE_ROW; ++x) {
        const double q = std::max(static_cast<double>(x) / (LOBE_ROW - 1), 1e-6);
        const double nearer = 1. - q * q;
        const double base = 1. + (alpha_squared - 1.) * nearer;
        const double cosine = q / std::sqrt(base);
        const double sine = std::sqrt(alpha_squared * nearer / base);
        const Vector half = {sine * std::cos(phi), sine * std::sin(phi), cosine};
        const double view_cosine = Dot(half, view);
        const Vector light = Sum(Scaled(half, 2. * view_cosine), Scaled(view, -1.));
        const double spread = cosine * cosine * (alpha_squared - 1.) + 1.;
        const bool drawn = light[2] > 0. && view_cosine > 0.;
        scales.push_back(drawn ? 4. * view_cosine * 2. * q / (2. * PI * alpha_squared / (PI * spread * spread) * cosine) : 0.);
        const Vector32 narrow = Narrow(light);
        points.push_back({narrow[0], narrow[1], narrow[2], 0.f});
      }
    }
    std::vector<double> values = Claims(row, seed, fault, gpu_->Upload(points.data(), points.size() * 16).Get(), LOBE_POINTS);
    for (size_t point = 0; point < values.size(); ++point) values[point] *= scales[point];
    std::vector<double> expected = CellSums(values, Square::SIDE, Square::SIDE, LOBE_STEP + 1);
    for (double& cell : expected) cell *= 1. / (LOBE_ROW - 1) * 2. * PI / (LOBE_ROW - 1) * DRAWS;
    Square square;
    for (const Drawn& drawn : draws) {
      if (drawn.chance < 0.f) continue;
      const Vector half = Unit(Sum(view, Wide(drawn.place)));
      const double sine_squared = half[0] * half[0] + half[1] * half[1];
      square.Add(std::sqrt(alpha_squared * (1. - sine_squared) / (sine_squared + alpha_squared * (1. - sine_squared))), (std::atan2(half[1], half[0]) + PI) / (2. * PI));
    }
    return square.Judge("lobe", expected);
  }

  static Verdict Mean(const Row& row, const std::vector<Drawn>& draws) {
    std::mt19937_64 random(SEED + 77u);  // not the draws' numbers
    std::normal_distribution<double> normal;
    double weight_sum = 0.;
    double weight_squares = 0.;
    double value_sum = 0.;
    double value_squares = 0.;
    for (const Drawn& drawn : draws) {
      const double x = normal(random);
      const double y = normal(random);
      const double z = normal(random);
      const double value = row.lobe(Unit({x, y, z})) * 4. * PI;
      weight_sum += drawn.weight;
      weight_squares += static_cast<double>(drawn.weight) * drawn.weight;
      value_sum += value;
      value_squares += value * value;
    }
    const double weight = weight_sum / DRAWS;
    const double value = value_sum / DRAWS + (row.hit.Mirror() ? Hit::Luminance(row.hit.Fresnel(Dot(row.hit.normal, row.hit.view))) : 0.);
    const double value_mean = value_sum / DRAWS;
    const double allowed = 6. * std::sqrt((weight_squares / DRAWS - weight * weight + value_squares / DRAWS - value_mean * value_mean) / (DRAWS - 1.)) + 2e-5;
    return {"mean", std::abs(weight - value) <= allowed, std::format("{:.5f}, the lobe's integral {:.5f}, 6 standard errors {:.5f}", weight, value, allowed)};
  }

  // So close to one of a hit's two planes that the shader may stand on its other side.
  static bool OnEdge(const Row& row, const Vector& direction) {
    return row.sampler == "SLOT" && (std::abs(Dot(row.hit.normal, direction)) < 2. * EDGE || std::abs(Dot(row.hit.face, direction)) < EDGE);
  }

  // What a light sample gets from the drawn directions, a mirror's matte part alone.
  static Verdict LightSample(const Row& row, const std::vector<Drawn>& draws) {
    double value_off = 0.;
    for (const Drawn& drawn : draws) {
      const Vector direction = Wide(drawn.place);
      if (drawn.chance < 0.f || drawn.side[1] != 0.f || OnEdge(row, direction)) continue;
      const double value = row.lobe(direction);
      value_off = std::max(value_off, std::abs(drawn.value - value) / (row.absolute + row.tolerance * std::max(static_cast<double>(drawn.value), value)));
    }
    return {"value", value_off <= 1., std::format("a light sample's value off by {:.3g} of the tolerance {:.2g}", value_off, row.tolerance)};
  }

  static Verdict Contract(const Row& row, const std::vector<Drawn>& draws) {
    double weight_off = 0.;
    double again_off = 0.;
    double unit_off = 0.;
    for (const Drawn& drawn : draws) {
      if (drawn.chance < 0.f || drawn.side[1] != 0.f) continue;
      if (drawn.chance == 0.f) return {"contract", false, "a draw of chance 0"};  // scattering_tests.slang:44-46
      const Vector direction = Wide(drawn.place);
      unit_off = std::max(unit_off, std::abs(Dot(direction, direction) - 1.));
      const auto off = [&row](double one, double other) { return std::abs(one - other) / (row.absolute + row.tolerance * std::max(one, other)); };
      if (!OnEdge(row, direction)) weight_off = std::max(weight_off, off(static_cast<double>(drawn.weight) * drawn.chance, row.lobe(direction)));
      if (row.sampler == "BOUNCE" || row.sampler == "SLOT") again_off = std::max(again_off, off(drawn.chance, drawn.again));
    }
    return {"contract", weight_off <= 1. && again_off <= 1. && unit_off <= 1e-5,
            std::format("weight x chance off by {:.3g} of the tolerance {:.2g}{}", weight_off, row.tolerance,
                        (row.sampler == "BOUNCE") ? std::format(", the reuse's own chance by {:.3g}", again_off) : (row.sampler == "SLOT") ? std::format(", the chance asked again by {:.3g}", again_off) : "")};
  }

  // The mean weight against 1: 6 standard errors, and 0.001 for the table and NVIDIA's fitted means.
  static Verdict Furnace(const std::vector<Drawn>& draws) {
    double sum = 0.;
    double squares = 0.;
    for (const Drawn& drawn : draws) {
      sum += drawn.weight;
      squares += static_cast<double>(drawn.weight) * drawn.weight;
    }
    const double mean = sum / DRAWS;
    const double allowed = (6. * std::sqrt((squares / DRAWS - mean * mean) / (DRAWS - 1.))) + 1e-3;
    return {"furnace", std::abs(mean - 1.) <= allowed, std::format("{:.5f} of a light of 1, allowed {:.5f}", mean, allowed)};
  }

  // A mirror's draws: as many as their claimed share, each along the one direction, worth its Fresnel over the share.
  static Verdict OneDirection(const Row& row, const std::vector<Drawn>& draws) {
    const Vector toward = Sum(Scaled(row.hit.normal, 2. * Dot(row.hit.normal, row.hit.view)), Scaled(row.hit.view, -1.));
    const double worth = Hit::Luminance(row.hit.Fresnel(Dot(row.hit.normal, row.hit.view)));
    double count = 0.;
    double share = 0.;
    double off = 0.;
    for (const Drawn& drawn : draws) {
      if (drawn.side[1] == 0.f) continue;
      count += 1.;
      share = drawn.side[0];
      off = std::max({off, std::abs(static_cast<double>(drawn.weight) * share / worth - 1.), 1. - Dot(Wide(drawn.place), toward), std::abs(drawn.chance - 1.)});
    }
    return {"mirror", count > 0. && off <= 1e-4 && std::abs(count / DRAWS - share) <= 6. * std::sqrt(share * (1. - share) / DRAWS) + 1e-6,
            std::format("{:.4f} of the draws, claimed {:.4f}; direction and weight off by {:.2g}", count / DRAWS, share, off)};
  }

  static Verdict Disk(const Row& row, const std::vector<Drawn>& draws) {
    const Around around(Wide(row.axis));
    Square square;
    for (const Drawn& drawn : draws) {
      const Vector direction = Wide(drawn.place);
      const double sine_squared = around.SineSquared(direction);
      square.Add(sine_squared / (1. - sine_squared) / (static_cast<double>(row.a) * row.a), around.Turn(direction));
    }
    return square.Judge("disk");
  }

  static Verdicts Lamp(const Row& row, const std::vector<Drawn>& draws) {
    const Vector center = Wide(row.axis);
    const Around around(center);
    const double distance_squared = Dot(center, center);
    const double radius_squared = row.real ? std::min(static_cast<double>(row.a) * row.a, 0.99 * distance_squared) : static_cast<double>(row.a) * row.a;
    const double edge = radius_squared / distance_squared / (1. + std::sqrt(1. - radius_squared / distance_squared));  // 1 - its cosine
    const double chance = 1. / (2. * PI * edge);
    double chance_off = 0.;
    Square square;
    for (const Drawn& drawn : draws) {
      const Vector direction = Wide(drawn.place);
      const double sine_squared = around.SineSquared(direction);
      square.Add(sine_squared / (1. + std::sqrt(1. - sine_squared)) / edge, around.Turn(direction));
      chance_off = std::max(chance_off, std::abs(drawn.chance / chance - 1.));
    }
    return {square.Judge("cone"), {"chance", chance_off <= 1e-3, std::format("off by {:.2g}", chance_off)}};
  }

  static Verdicts Pick(const std::vector<Drawn>& draws) {
    std::vector<double> observed(32);
    std::vector<double> expected(32);
    for (const Drawn& drawn : draws) {
      if (drawn.chance < 0.f) return {{"lamps", false, "no lamp picked"}};
      const size_t lamp = static_cast<size_t>(drawn.place[0]);
      observed[lamp] += 1.;
      expected[lamp] = static_cast<double>(drawn.chance) * DRAWS;
    }
    double sum = 0.;
    for (const double share : expected) sum += share / DRAWS;
    return {ChiSquare("lamps", observed, expected),
            {"chance", std::abs(sum - 1.) <= 1e-4 && observed[3] == 0. && observed[17] == 0., std::format("the sum {:.6f}, {:.0f} draws of a dark lamp", sum, observed[3] + observed[17])}};
  }

  static Verdict Ends(const std::vector<Drawn>& draws) {
    std::vector<double> observed(2);
    for (const Drawn& drawn : draws) observed[(drawn.place[0] > 0.5f) ? 0 : 1] += 1.;
    return ChiSquare("ends", observed, {static_cast<double>(draws[0].chance) * DRAWS, (1. - draws[0].chance) * DRAWS});
  }

  gpu::Device* gpu_;
  std::string repository_;
  std::string rtxdi_;
  std::string out_;
  std::map<std::string, gpu::Pass> passes_;
  gpu::ComPtr<ID3D12Resource> draws_;
  gpu::ComPtr<ID3D12Resource> claims_;
  gpu::ComPtr<ID3D12Resource> sun_;
  gpu::ComPtr<ID3D12Resource> positions_;
  gpu::ComPtr<ID3D12Resource> lobe_weight_;
  gpu::ComPtr<ID3D12Resource> sphere_points_;
  uint32_t sphere_count_ = 0;
  std::array<std::array<float, 4>, 4> camera_ = {};
};

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc != 5) {
    std::printf("usage: rt_chances.exe <repository> <dxc folder> <RTXDI Include> <scratch folder>\n");
    return 2;
  }
  gpu::Device gpu(argv[2]);
  Test test(&gpu, argv[1], argv[3], argv[4]);

  const auto cosine_row = [](const Vector& normal) {
    Row row = {.sampler = "COSINE", .name = std::format("cosine round ({:.2f} {:.2f} {:.2f})", normal[0], normal[1], normal[2]), .axis = Narrow(Unit(normal))};
    row.lobe = [axis = Wide(row.axis)](const Vector& direction) { return std::max(Dot(axis, direction), 0.) / PI; };
    return row;
  };
  const Vector tilted = {0.6, 0.48, -0.64};
  const auto leaf_row = [&tilted](double share) {
    Row row = {.sampler = "LEAF", .name = std::format("leaf, {:.1f} through", share), .axis = Narrow(Unit(tilted)), .a = static_cast<float>(share)};
    row.lobe = [axis = Wide(row.axis), share](const Vector& direction) {
      const double cosine = Dot(axis, direction);
      return ((cosine >= 0.) ? (1. - share) * cosine : -share * cosine) / PI;
    };
    return row;
  };
  const auto lobe_row = [](double alpha, double cosine) {
    Row row = {.sampler = "LOBE", .name = std::format("shine, alpha {}, n.v {}", alpha, cosine), .a = static_cast<float>(alpha), .view = Narrow({std::sqrt(1. - cosine * cosine), 0., cosine})};
    row.lobe = [view = Wide(row.view), alpha = static_cast<double>(row.a)](const Vector& direction) { return Shine(view, direction, alpha); };
    row.tolerance += 1e-6 / (alpha * alpha);
    return row;
  };
  const auto lamp_row = [](double distance, bool real) {
    return Row{.sampler = "LAMP", .name = std::format("{} lamp of 0.25 m, {} m away", real ? "real" : "the game's", distance), .axis = Narrow(Scaled(Unit({0.36, -0.48, 0.8}), distance)), .a = 0.25f, .real = real};
  };
  // What a ray met, seen from 40 degrees off its normal; the triangle's own normal lies `bent` off that, away from the eye.
  const auto slot_row = [&tilted](Hit hit) {
    const Around frame(tilted);
    hit.normal = Wide(Narrow(frame.axis));
    const double turned = hit.bent * PI / 180.;
    hit.face = Wide(Narrow(Unit(Sum(Scaled(frame.axis, std::cos(turned)), Scaled(frame.tangent, std::sin(turned))))));
    hit.view = Wide(Narrow(Unit(Sum(Sum(Scaled(frame.axis, 0.766), Scaled(frame.tangent, -0.3)), Scaled(frame.bitangent, 0.568)))));
    Row row = {.sampler = "SLOT", .name = "a hit: " + hit.name, .axis = Narrow(hit.normal), .view = Narrow(hit.view)};
    row.lobe = [hit](const Vector& direction) { return hit.Value(direction); };
    row.hit = hit;
    if (hit.with_shine && !hit.plain) {  // the table's own error and NVIDIA's fitted means', at most 0.0011 of the matte light
      row.tolerance = 2e-3;
      // A mirror here is a perfect one, the shader's takes the table's smoothest row (alpha 0.0016): in light nearly in the plane it leaves the
      // matte light up to 0.0003 of its lobe's peak more.
      row.absolute = hit.Mirror() ? 4e-5 : 5e-6;
    }
    return row;
  };
  const Vector gold = {0.9, 0.7, 0.4};
  const Hit leaf = {.name = "half-open leaf", .kind = Hit::LEAF, .base = {0.3, 0.4, 0.2}, .opacity = 0.5, .leaf_light = 0.38};
  const Hit metal = {.name = "metal, with its shine", .base = {0.02, 0.02, 0.02}, .with_shine = true, .f0 = gold};
  const Hit bright_leaf = {.name = "bright leaf at full light, held to what arrives", .kind = Hit::LEAF, .base = {0.8, 0.8, 0.8}, .opacity = 0.5};
  const Hit shiny_sheet = {.name = "sheet of F0 0.5", .kind = Hit::SHEET, .with_shine = true, .roughness = 0.88, .f0 = {0.5, 0.5, 0.5}};
  const Hit dark_matte = {.name = "dark plaster without a shine, in the shine's form", .base = {0.05, 0.05, 0.05}, .with_shine = true, .f0 = {}};
  const Hit dark_shine = {.name = "dark wood with a dark shine", .base = {0.05, 0.04, 0.03}, .with_shine = true, .roughness = 0.4, .f0 = {0.012, 0.008, 0.004}};
  const Hit white_plastic = {.name = "white plastic", .base = {1., 1., 1.}, .with_shine = true, .bent = 0.};
  // Its far side sends all that its front leaves of a light of 1: with its shine still no more than arrives.
  const Hit whole_leaf = {.name = "half-open leaf at full light, with its shine", .kind = Hit::LEAF, .base = {0.5, 0.5, 0.5}, .opacity = 0.5, .with_shine = true, .roughness = 0.3};
  const Hit white_half_metal = {.name = "white half metal", .base = {0.5, 0.5, 0.5}, .with_shine = true, .roughness = 0.88, .f0 = {0.52, 0.52, 0.52}, .bent = 0.};
  const std::vector<Hit> hits = {
      {.name = "stone, flat", .bent = 0.},
      {.name = "stone"},
      {.name = "closed leaf", .kind = Hit::LEAF, .base = {0.3, 0.4, 0.2}, .leaf_light = 0.38},
      leaf,
      bright_leaf,
      {.name = "sheet of base 1", .kind = Hit::SHEET, .base = {1., 1., 1.}},
      {.name = "black closed leaf", .kind = Hit::LEAF, .base = {}},
      {.name = "stone, with its shine", .with_shine = true},
      metal,
      {.name = "half-open leaf, with its shine", .kind = Hit::LEAF, .base = {0.3, 0.4, 0.2}, .opacity = 0.5, .leaf_light = 0.38, .with_shine = true},
      {.name = "sheet, with its shine", .kind = Hit::SHEET, .with_shine = true},
      {.name = "black half-open leaf, with its shine", .kind = Hit::LEAF, .base = {}, .opacity = 0.5, .with_shine = true},
      {.name = "black half-open leaf without a shine, in the shine's form", .kind = Hit::LEAF, .base = {}, .opacity = 0.5, .with_shine = true, .f0 = {}},
      dark_matte,
      dark_shine,
      {.name = "polished stone", .with_shine = true, .roughness = 0.02, .bent = 10.},
      {.name = "polished metal", .base = {0.02, 0.02, 0.02}, .with_shine = true, .roughness = 0., .f0 = gold, .bent = 10.},
      {.name = "stone without a material, in the shine's form", .with_shine = true, .plain = true},
  };
  Row sun_row = {.sampler = "SUN", .name = "the sun's disk", .axis = Narrow(Unit({0.3, 0.8, 0.52})), .a = 0.00465f};
  sun_row.constants = [](gpu::Pass* pass) { gpu::Device::Set(pass, "Settings", "sun_cone", 0.00465f); };
  Row pick_row = {.sampler = "PICK", .name = "one of 32 lamps", .axis = {0.f, 1.f, 0.f}};
  pick_row.constants = [&test](gpu::Pass* pass) { test.SetLamps(pass); };
  const auto end_row = [](float throughput) {
    Row row = {.sampler = "ROULETTE", .name = std::format("path end by chance, throughput {}", throughput), .a = throughput};
    row.constants = [](gpu::Pass* pass) { gpu::Device::Set(pass, "Paths", "path_bounces", 1u); };
    return row;
  };
  // The Light Bounce's first ray: a floor, a wall and a slope 10 m away, a floor at a grazing angle 60 m away.
  struct Plane {
    std::string name;
    Vector normal;
    Vector ahead;
    double distance;
  };
  const std::vector<Plane> planes = {{"a floor 10 m away", {0., 1., 0.}, {0.2, -0.5, 0.84}, 10.},
                                     {"a wall 10 m away", {-0.8, 0., -0.6}, {0.5, -0.1, 0.85}, 10.},
                                     {"a slope 10 m away", {0.36, 0.8, -0.48}, {0.1, -0.3, 0.95}, 10.},
                                     {"a floor 60 m away, grazing", {0., 1., 0.}, {0.3, -0.08, 0.95}, 60.}};
  const auto plane_row = [](const Plane& plane) {
    Row row = {.sampler = "BOUNCE", .name = "the bounce's first ray from " + plane.name, .axis = Narrow(Unit(plane.normal))};
    row.lobe = [axis = Unit(plane.normal)](const Vector& direction) { return std::max(Dot(axis, direction), 0.) / PI; };
    row.absolute = 1e-3 / PI;  // the normal from places in 32 bits, and its 2 x 16 bits
    return row;
  };

  int failures = 0;
  const auto say = [&failures](bool passed, const std::string& what) {
    if (!passed) ++failures;
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  };
  const double level = 1. - std::pow(0.99, 1. / CHI_SQUARES);
  int planned = 0;
  const auto run = [&](const Row& row) {
    const int before = chi_squares;
    const Verdicts verdicts = test.Judge(row, SEED);
    planned += chi_squares - before;
    bool again = false;
    for (const Verdict& verdict : verdicts) again |= !verdict.passed && verdict.p > RETRY_ABOVE;
    std::map<std::string, bool> kept;
    for (uint32_t more = 1; again && more <= 3; ++more) {
      for (const Verdict& verdict : test.Judge(row, SEED + more)) kept.try_emplace(verdict.leg, true).first->second &= verdict.passed;
    }
    for (const Verdict& verdict : verdicts) {
      const bool retried = !verdict.passed && verdict.p > RETRY_ABOVE;
      say(verdict.passed || (retried && kept[verdict.leg]),
          std::format("{}, {}: {}{}", row.name, verdict.leg, verdict.text, retried ? (kept[verdict.leg] ? "; under the level, three more seeds pass" : "; under the level, a further seed too") : ""));
    }
  };
  std::printf("%u draws a row, level %.3g for each of %d chi-squares\n", DRAWS, level, CHI_SQUARES);
  for (const Vector& normal : {Vector{0., 0., 1.}, {0., 0.9989, 0.0469}, {0., -1., 0.}, tilted}) run(cosine_row(normal));
  for (const Plane& plane : planes) {
    test.SetPlane(plane.normal, plane.ahead, plane.distance);
    run(plane_row(plane));
  }
  for (const double share : {0.3, 0.5, 1.}) run(leaf_row(share));
  for (const Hit& hit : hits) run(slot_row(hit));
  run(slot_row(shiny_sheet));
  const auto white_row = [&slot_row](const Hit& hit) {
    Row row = slot_row(hit);
    row.white = true;
    return row;
  };
  for (const Hit& hit : {white_plastic, white_half_metal, whole_leaf}) run(white_row(hit));
  run(lobe_row(0.0064, 0.5));
  for (const double alpha : {0.03, 0.12, 0.3, 1.}) {
    for (const double cosine : {0.05, 0.5, 0.98}) run(lobe_row(alpha, cosine));
  }
  for (const double alpha : {0.12, 0.3, 1.}) {
    Row row = lobe_row(alpha, 0.5);
    row.name += ", the whole cap";
    row.whole_cap = true;
    run(row);
  }
  run(sun_row);
  for (const double distance : {0.3, 1., 5., 20., 40., 60.}) run(lamp_row(distance, false));
  for (const double distance : {0.1, 0.3, 1., 5., 20., 40., 60.}) run(lamp_row(distance, true));
  run(pick_row);
  for (const float throughput : {0.05f, 0.4f}) run(end_row(throughput));
  say(planned <= CHI_SQUARES, std::format("{} chi-squares judged, the level is for {}", planned, CHI_SQUARES));

  // A fault must fail every one of its legs.
  const auto fault = [&](const std::string& name, const Row& row, const std::vector<std::string>& legs, const std::vector<std::string>& flags, double claim_scale = 1.) {
    const Verdicts verdicts = test.Judge(row, SEED, {.name = name, .flags = flags, .claim_scale = claim_scale});
    for (const std::string& leg : legs) {
      const auto found = std::ranges::find(verdicts, leg, &Verdict::leg);
      say(found != verdicts.end() && !found->passed, std::format("fault {}, {}, {}: {}", name, row.name, leg, (found != verdicts.end()) ? found->text : "not judged"));
    }
  };
  const auto changed = [&test](const std::string& macro, const std::string& file, const std::string& name, const std::string& from, const std::string& to) {
    return std::vector<std::string>{"-D", macro + "=" + test.Faulty(file, name, {{from, to}})};
  };
  fault("cosine_without_its_root", cosine_row(tilted), {"sphere", "coarse"}, changed("SCENE_FILE", "rt_scene.hlsli", "cosine_without_its_root", "const float radius = sqrt(u);", "const float radius = u;"));
  fault("claim_2_percent_too_large", cosine_row(tilted), {"coarse"}, {}, 1.02);
  fault("leaf_coin_the_wrong_way", leaf_row(0.3), {"sphere", "coarse"},
        changed("BRIDGE_FILE", "rt_rtxdi_pt_bridge.hlsli", "leaf_coin_the_wrong_way", "const bool through = RTXDI_GetNextRandom(rng) < surface.transmittance;", "const bool through = RTXDI_GetNextRandom(rng) >= surface.transmittance;"));
  // rt_material_slot.hlsli's own planted lines.
  fault("the leaf's constant and power half each", slot_row(leaf), {"sphere", "coarse"}, {"-D", "MUTANT_SLOT_LEAF_HALF"});
  fault("the chance without the odds of the sides", slot_row(leaf), {"sphere", "coarse", "contract"}, {"-D", "MUTANT_SLOT_DENSITY_WHOLE"});
  fault("the leaf without its pi", slot_row(leaf), {"mean", "contract", "value"}, {"-D", "MUTANT_SLOT_LEAF_PI"});
  fault("a leaf that sends more than arrives", slot_row(bright_leaf), {"mean", "contract"}, {"-D", "MUTANT_SLOT_LEAF_UNBOUND"});
  fault("a black leaf's odds 0 / 0", slot_row(hits[6]), {"contract"}, {"-D", "MUTANT_SLOT_BLACK"});
  fault("Frostbite in the plain form", slot_row(hits[0]), {"value"}, {"-D", "MUTANT_SLOT_PLAIN_FROSTBITE"});
  fault("the shine without its pi", slot_row(metal), {"mean", "contract", "value"}, {"-D", "MUTANT_SLOT_SHINE_PI"});
  // How the matte light and the shine share the light (material_shine.hlsli).
  const std::string shine = "../material_shine.hlsli";
  fault("the mean left out", white_row(white_plastic), {"mean", "contract", "value", "furnace"},
        changed("SHINE_FILE", shine, "the_mean_left_out", " / max(1.f - MaterialShineAll(f0, f90, MaterialShineMeans(roughness)), 1e-4f);", ";"));
  fault("one bounce between the facets", white_row(white_half_metal), {"mean", "contract", "value", "furnace"}, changed("SHINE_FILE", shine, "one_bounce", "split.lost = MaterialLost(shares.x);", "split.lost = 0.f;"));
  fault("the square of the mixed F0", white_row(white_half_metal), {"mean", "contract", "value", "furnace"}, changed("SHINE_FILE", shine, "square_of_the_mix", "split.f0_square = MaterialF0Square(bright_matte, f0);", "split.f0_square = f0 * f0;"));
  fault("the matte light beside the mixed F0", white_row(white_half_metal), {"mean", "contract", "value", "furnace"},
        changed("SHINE_FILE", shine, "beside_the_mix", "split.f0 = min(max(f0.r, max(f0.g, f0.b)), MATERIAL_DIELECTRIC);", "split.f0 = max(f0.r, max(f0.g, f0.b));"));
  fault("a half metal's whole F0 on the light from behind", slot_row(shiny_sheet), {"mean", "contract", "value"},
        changed("SLOT_FILE", "rt_material_slot.hlsli", "whole_f0_from_behind", "MaterialMatteBehind(slot.split, saturate(dot(slot.normal, view)));", "(1.f - MaterialShineFresnel(slot.f0, saturate(dot(slot.normal, view))).g);"));
  // An F0 under 0.04 is what it is (rt_material.hlsli MaterialConvert): plaster without a shine is plain matte light.
  for (const Hit& hit : {dark_matte, dark_shine}) {
    fault("no F0 under 0.04", slot_row(hit), {"mean", "contract", "value"}, changed("SLOT_FILE", "rt_material_slot.hlsli", "no_f0_under_004", "  slot.base = base;", "  slot.base = base; f0 = max(f0, MATERIAL_DIELECTRIC);"));
  }
  fault("a leaf's far side whole beside its shine", white_row(whole_leaf), {"mean", "contract", "value", "furnace"},
        changed("SLOT_FILE", "rt_material_slot.hlsli", "leaf_whole_from_behind", "if (slot_unified && !slot.plain) matte *= MaterialMatteBehind(", "if (slot_unified && !slot.plain && slot.kind == SLOT_SHEET) matte *= MaterialMatteBehind("));
  test.WriteCap(test.Out() + "\\cap_share_forgotten", "cap_share = 1.f;");
  fault("cap_share_forgotten", lobe_row(1., 0.5), {"sphere", "coarse", "mean", "lobe"}, {"-I", test.Out() + "\\cap_share_forgotten"});
  fault("disk_without_its_root", sun_row, {"disk"}, changed("SCENE_FILE", "rt_scene.hlsli", "disk_without_its_root", "(sqrt(u.x) * radius)", "(u.x * radius)"));
  fault("lamp_uneven", lamp_row(1., false), {"cone"}, changed("POINT_FILE", "rt_light_point.hlsli", "lamp_uneven", "random.y", "random.y * random.y"));
  // The bridge stops where rt_path came first: a copy of it takes the changed one.
  const std::string path = test.Faulty("rt_path.hlsli", "number_not_stretched", {{"      u /= odds;\n", ""}});
  fault("number_not_stretched", pick_row, {"lamps"}, changed("BRIDGE_FILE", "rt_rtxdi_pt_bridge.hlsli", "number_not_stretched", "\"./rt_path.hlsli\"", path));
  // The direction round one normal, the chance by another: the reuse's 1.8 degrees off; both 6 % off the surface's own.
  const Plane& slope = planes[2];
  test.SetPlane(slope.normal, slope.ahead, slope.distance);
  fault("reuse_with_another_normal", plane_row(slope), {"coarse", "contract"}, changed("GI_FILE", "rt_gi_bridge.hlsli", "reuse_with_another_normal", "OctahedralDecode(packed.x);", "OctahedralDecode(packed.x + 1024u);"));
  const std::string normal = test.Faulty("rt_surface_normal.hlsli", "normal_off_the_surface", {{"float3 normal = cross(along_y, along_x);", "float3 normal = cross(along_y, along_x) * float3(1.f, 1.f, 0.9f);"}});
  fault("normal_off_the_surface", plane_row(slope), {"contract"}, changed("SCENE_FILE", "rt_scene.hlsli", "normal_off_the_surface", "\"./rt_surface_normal.hlsli\"", normal));

  std::printf("%s\n", (failures == 0) ? "ALL OK" : std::format("FAILED: {}", failures).c_str());
  return (failures == 0) ? 0 : 1;
}
