// The bridge's one unit of length through the helper's constants (units.py builds and runs this). Bars, set before the first run:
// 1. each host (hosts.h): NRD's hit distance constant is NVIDIA's 3 metres [NV: NRDSettings.h HitDistanceParameters::A] in the
//    unit of the positions the host traces, within 1e-6 of it, in both of REBLUR's settings and in the ends of the rays;
// 2. the Total War games' and every other host's numbers in metres are 3.f bit for bit, the two campaign maps' the bits below
//    (worked out apart from the helper: 3 x (1 / (1 / campaign_metre)) in single floats), and so is an add-on's before v33;
// 3. FSR's view depth in metres [REF: ffx_fsr3upscaler.cpp:717-760, ffx_fsr3upscaler_common.h:309-320;
//    ffx_frameinterpolation.cpp:858] of a camera sent in metres with 1 is that of the same camera in centimetres with 0.01,
//    for Unreal's infinite and R.U.S.E.'s finite projection, within 1e-5 of it and two float steps of the device depth (2^-22
//    x the depth in near planes: what FSR can tell apart there at all): such a host loses nothing.
// Planted fault: 0.01 beside positions in metres must read 300.
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string_view>

#include "nrd_d3d12.hpp"

#include "../dlaa_bridge.h"

using namespace twattila;
#include "units_per_metre.h"

struct HostRow {
  const char* name;
  float sent;               // metres_per_unit
  float positions_in_metres;  // a unit of its traced positions
};
#include "hosts.h"

namespace {

int failed = 0;

// The hit distance constant in metres; NaN where the helper's three users differ.
double ConstantInMetres(const HostRow& host, uint32_t version, float* constant) {
  static dlaa_bridge::Shared shared;
  shared.metres_per_unit = host.sent;
  const float units = UnitsPerMetre(shared, version);
  *constant = dlaa_helper::NRD_HIT_DISTANCE_METRES * units;
  for (const bool quarter : {false, true}) {
    if (dlaa_helper::NrdRadianceSettings(60.f, 10, units, quarter).hitDistanceParameters.A != *constant
        || dlaa_helper::NrdOcclusionSettings(60.f, 10, units, quarter).hitDistanceParameters.A != *constant) {
      return std::numeric_limits<double>::quiet_NaN();
    }
  }
  return static_cast<double>(*constant) * host.positions_in_metres;
}

void Check(bool passed, const char* name, const char* what, double value) {
  std::printf("%s %s: %s %.9g\n", passed ? "ok" : "FAIL", name, what, value);
  failed += (passed ? 0 : 1);
}

// FSR's view depth in metres at a device depth (0 near, 1 far, not reversed as the bridge's cameras).
float FsrMetres(float near_plane, float far_plane, bool infinite, float factor, float device_depth) {
  const float q = far_plane / (near_plane - far_plane);
  const float c = (infinite ? -1.f - std::numeric_limits<float>::epsilon() : q);
  const float e = (infinite ? -near_plane - std::numeric_limits<float>::epsilon() : q * near_plane);
  return (e / (device_depth - (-1.f * c))) * factor;
}

}  // namespace

int main() {
  for (const HostRow& host : HOSTS) {
    float constant = 0.f;
    const double metres = ConstantInMetres(host, dlaa_bridge::VERSION, &constant);
    Check(std::abs(metres - 3.0) < 3e-6, host.name, "NRD's hit distance constant in metres", metres);
    const std::string_view name = host.name;
    const uint32_t expected = (name == "twattila, campaign map" ? 0x3DF5C28Fu : (name == "twwarhammer3, campaign map" ? 0x3E99999Au : 0x40400000u));
    if (std::bit_cast<uint32_t>(constant) != expected) {
      ++failed;
      std::printf("FAIL %s: the constant's bits %08X, not %08X\n", host.name, std::bit_cast<uint32_t>(constant), expected);
    }
    ConstantInMetres(host, 32, &constant);
    if (constant != 3.f) Check(false, host.name, "an add-on before v33 has the constant", constant);
  }
  float planted = 0.f;
  const double before = ConstantInMetres({"planted", 0.01f, 1.f}, dlaa_bridge::VERSION, &planted);
  Check(std::abs(before - 300.0) < 0.01, "planted fault (0.01 beside positions in metres)", "is seen: metres", before);

  struct View {
    const char* name;
    float near_plane;  // centimetres
    float far_plane;
    bool infinite;
  };
  for (const View& view : {View{"Unreal's camera", 10.f, 2097152.f, true}, View{"R.U.S.E.'s camera", 5000.f, 5e7f, false}}) {
    double worst = 0.0;
    double wrong = std::numeric_limits<double>::max();
    for (int step = 0; step <= 1000; ++step) {
      // The device depth of 1 to 9,000 near planes (R.U.S.E.'s far plane is at 10,000).
      const double ahead = view.near_plane * std::pow(9000.0, step / 1000.0);
      const float device = static_cast<float>(view.infinite ? 1.0 - (view.near_plane / ahead)
                                                            : (view.far_plane / (view.far_plane - view.near_plane)) * (1.0 - (view.near_plane / ahead)));
      const float centimetres = FsrMetres(view.near_plane, view.far_plane, view.infinite, 0.01f, device);
      worst = std::max(worst, std::abs((FsrMetres(view.near_plane * 0.01f, view.far_plane * 0.01f, view.infinite, 1.f, device) / centimetres) - 1.0)
                                  / (1e-5 + (0x1p-22 * ahead / view.near_plane)));
      wrong = std::min(wrong, std::abs((FsrMetres(view.near_plane, view.far_plane, view.infinite, 1.f, device) / centimetres) - 1.0));
    }
    Check(worst < 1.0, view.name, "FSR's depth in metres, sent in metres against centimetres, off by this share of its allowance", worst);
    Check(wrong > 1.0, view.name, "planted fault (centimetres with 1) is seen, off by a share of", wrong);
  }
  std::printf("%d failed\n", failed);
  return failed == 0 ? 0 : 1;
}
