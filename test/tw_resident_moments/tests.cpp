// The resident's moments file (rt_serve.h MomentsFile, resident protocol v1.3 `planes`), on the CPU: "mean" and
// "mean+m2" files are the "all" file's header (planes 1 / 2) and the first 1 / 2 of its planes byte for byte, and the
// "all" file holds the seven planes an independent copy of the v1.1 formulas gives (d_water_1210 B1a). CONTROL: the
// prefix check must catch a file whose mean plane differs in one value, or it tests nothing.
// tests.exe: exit 0 when every case passes and the CONTROL fails.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

#include "src/games/twattila/dlaa_helper/rt_serve.h"

namespace {

namespace serve = twattila::dlaa_helper::serve;

constexpr size_t WIDTH = 5;
constexpr size_t HEIGHT = 3;
constexpr size_t VALUES = WIDTH * HEIGHT * 4;

float At(const std::vector<uint8_t>& bytes, size_t offset) {
  float value = 0.f;
  std::memcpy(&value, bytes.data() + offset, sizeof(value));
  return value;
}

}  // namespace

int main() {
  int failures = 0;
  const auto check = [&](bool passed, const char* what) {
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", what);
    failures += passed ? 0 : 1;
  };
  // rt_moments.hlsl's six planes: mean about s, M2, s, C, the last frame, travel; distinct values per plane and texel.
  std::vector<std::vector<uint8_t>> planes(6, std::vector<uint8_t>(VALUES * sizeof(float)));
  for (size_t plane = 0; plane < planes.size(); ++plane) {
    for (size_t at = 0; at < VALUES; ++at) {
      const float value = (0.25f * static_cast<float>(plane + 1)) + (0.001f * static_cast<float>(at)) - 0.03f;
      std::memcpy(planes[plane].data() + (at * sizeof(float)), &value, sizeof(value));
    }
  }
  const serve::MomentsHeader header = {.frames = 256, .width = WIDTH, .height = HEIGHT, .active_width = WIDTH, .active_height = HEIGHT, .format = 10};
  const auto all = serve::MomentsFile(header, planes, serve::MOMENTS_FILE_PLANES);
  const size_t plane_bytes = VALUES * sizeof(float);
  check(all.size() == sizeof(serve::MomentsHeader) + (7 * plane_bytes), "all: header + 7 planes");
  serve::MomentsHeader read = {};
  std::memcpy(&read, all.data(), sizeof(read));
  check(read.planes == 7 && read.frames == 256 && read.version == 1, "all: header planes 7, frames 256, version 1");
  // The v1.1 formulas, written again here (not MomentsFile's code): mean, M2, last, travel, co-moment, pair means.
  bool formulas = true;
  const double pairs = 255.0;
  for (size_t at = 0; at < VALUES; ++at) {
    const auto in = [&](size_t plane) { return static_cast<double>(At(planes[plane], at * sizeof(float))); };
    const double sum_x = 256.0 * in(0);
    const double sum_y = sum_x - (in(4) - in(2));
    const double expected[7] = {in(2) + in(0), in(1), in(4), in(5), in(3) - (sum_x * sum_y / pairs), in(2) + (sum_x / pairs), in(2) + (sum_y / pairs)};
    for (size_t plane = 0; plane < 7; ++plane) {
      formulas = formulas && At(all, sizeof(serve::MomentsHeader) + (plane * plane_bytes) + (at * sizeof(float))) == static_cast<float>(expected[plane]);
    }
  }
  check(formulas, "all: the seven planes equal the v1.1 formulas");
  const auto prefix_of_all = [&](const std::vector<uint8_t>& file, uint32_t kept) {
    if (file.size() != sizeof(serve::MomentsHeader) + (kept * plane_bytes)) return false;
    serve::MomentsHeader expected_header = read;
    expected_header.planes = kept;
    return std::memcmp(file.data(), &expected_header, sizeof(expected_header)) == 0
           && std::memcmp(file.data() + sizeof(serve::MomentsHeader), all.data() + sizeof(serve::MomentsHeader), kept * plane_bytes) == 0;
  };
  for (const auto& [name, kept] : serve::MOMENTS_PLANE_CHOICES) {
    const auto file = serve::MomentsFile(header, planes, kept);
    std::printf("  %.*s: %u planes, %zu bytes\n", static_cast<int>(name.size()), name.data(), kept, file.size());
    check(prefix_of_all(file, kept), "choice: the all file's header with its plane count + its first planes");
  }
  check(serve::MOMENTS_PLANE_CHOICES[0].first == "all" && serve::MOMENTS_PLANE_CHOICES[0].second == 7
            && serve::MOMENTS_PLANE_CHOICES[1].first == "mean" && serve::MOMENTS_PLANE_CHOICES[1].second == 1
            && serve::MOMENTS_PLANE_CHOICES[2].first == "mean+m2" && serve::MOMENTS_PLANE_CHOICES[2].second == 2,
        "choices: all 7, mean 1, mean+m2 2");
  // CONTROL: one mean value off must fail the prefix check.
  auto changed = planes;
  const float off = At(changed[0], 7 * sizeof(float)) + 0.5f;
  std::memcpy(changed[0].data() + (7 * sizeof(float)), &off, sizeof(off));
  const bool control_caught = !prefix_of_all(serve::MomentsFile(header, changed, 1), 1);
  check(control_caught, "CONTROL: a changed mean value fails the prefix check");
  std::printf("%s\n", failures == 0 ? "ALL PASS" : "FAILED");
  return failures == 0 ? 0 : 1;
}
