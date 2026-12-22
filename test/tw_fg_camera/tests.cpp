// Frame generation's camera (R-2381 F, gate E10): the matrices between this frame's clip space and last frame's that the
// helper gives Streamline (dlaa_helper/camera_rows.hpp MotionBetweenClips, called by fg_d3d12.hpp SetConstants) from what the
// add-on's own SetCamera (frame_generation.hpp) writes into the bridge. Truth: the game's absolute float32 rows in plain
// doubles, inverted by cofactors (another path than the tested one; its error is under 1e-8 pixel at 1 km). CPU only.
// Bars (12-22, before any run), pixels of the render size, the 99.9 % worst of a cell's places:
//   new form: at most 1e-2, both ways, at 0 / 300 / 1000 m from the map's middle, still / moving / turning / both, near and
//   far places, the five upscaler sizes at 4K.
//   Controls, at DLAA, each must miss: (1) the float32 form before R-2381 F at 300 and 1000 m in every camera (at 0 m it
//   passes: reported); (2) the rows taken without their transposes in every moving or turning cell, and by over 100 pixels at
//   300 m; (3) each frame's rows from its own eye in every moving cell.
//   InverseMatrix gives its float callers the bits it gave before it became a template (Before::Inverse, the old text).
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <span>
#include <vector>

#include "src/games/twattila/dlaa_helper/camera_rows.hpp"
#include "src/games/twattila/frame_generation.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX frame generation camera test";

namespace {

using Matrix = std::array<float, 16>;
using Exact = std::array<double, 16>;

constexpr double BAR = 1e-2;
constexpr double NEAR_PLANE = 1.;
constexpr double FAR_PLANE = 13008.5;
constexpr size_t PLACES = 200000;

namespace before {

// fg_d3d12.hpp's InverseMatrix and SetConstants' product as they were before R-2381 F.
Matrix Inverse(const float* matrix) {
  std::array<std::array<double, 8>, 4> rows = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) rows[row][column] = matrix[(row * 4) + column];
    rows[row][4 + row] = 1.;
  }
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) pivot = row;
    }
    std::swap(rows[pivot], rows[column]);
    const double scale = (rows[column][column] != 0. ? 1. / rows[column][column] : 0.);
    for (double& value : rows[column]) value *= scale;
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = rows[row][column];
      for (int index = 0; index < 8; ++index) rows[row][index] -= factor * rows[column][index];
    }
  }
  Matrix result = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) result[(row * 4) + column] = static_cast<float>(rows[row][4 + column]);
  }
  return result;
}

Matrix ToPrevious(const float* view_projection, const float* previous_view_projection) {
  const Matrix clip_to_world = Inverse(view_projection);
  Matrix result = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) result[(row * 4) + column] += clip_to_world[(row * 4) + k] * previous_view_projection[(k * 4) + column];
    }
  }
  return result;
}

}  // namespace before

template <typename Element>
std::array<Element, 16> Transposed(const std::array<Element, 16>& matrix) {
  std::array<Element, 16> result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) result[(row * 4) + column] = matrix[(column * 4) + row];
  }
  return result;
}

template <typename Element>
std::array<Element, 16> Product(const std::array<Element, 16>& left, const std::array<Element, 16>& right) {
  std::array<Element, 16> result = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      for (size_t k = 0; k < 4; ++k) result[(row * 4) + column] += left[(row * 4) + k] * right[(k * 4) + column];
    }
  }
  return result;
}

// The truth's inverse: cofactors over the determinant.
Exact CofactorInverse(const Exact& m) {
  Exact result = {};
  double determinant = 0.;
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      std::array<double, 9> minor = {};
      size_t count = 0;
      for (size_t r = 0; r < 4; ++r) {
        for (size_t c = 0; c < 4; ++c) {
          if (r != row && c != column) minor[count++] = m[(r * 4) + c];
        }
      }
      const double value = (minor[0] * ((minor[4] * minor[8]) - (minor[5] * minor[7])))
                           - (minor[1] * ((minor[3] * minor[8]) - (minor[5] * minor[6])))
                           + (minor[2] * ((minor[3] * minor[7]) - (minor[4] * minor[6])));
      const double cofactor = ((row + column) % 2 == 0 ? value : -value);
      result[(column * 4) + row] = cofactor;
      if (row == 0) determinant += m[column] * cofactor;
    }
  }
  for (double& value : result) value /= determinant;
  return result;
}

// A camera as the game holds it: float32 rows that act on column vectors.
struct GameCamera {
  Matrix projection = {};
  Matrix view = {};
  Matrix view_projection = {};
  std::array<float, 3> position = {};
};

GameCamera MakeCamera(const std::array<float, 3>& position, double yaw, double pitch, double aspect) {
  const double cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
  const std::array<std::array<double, 3>, 3> axes = {{{cy, 0., -sy}, {-sp * sy, cp, -sp * cy}, {sy * cp, sp, cy * cp}}};
  GameCamera camera = {.position = position};
  for (size_t row = 0; row < 3; ++row) {
    for (size_t axis = 0; axis < 3; ++axis) {
      camera.view[(row * 4) + axis] = static_cast<float>(axes[row][axis]);
      camera.view[(row * 4) + 3] -= camera.view[(row * 4) + axis] * position[axis];
    }
  }
  camera.view[15] = 1.f;
  camera.projection = {0.8829f, 0.f, 0.f, 0.f, 0.f, static_cast<float>(0.8829 * aspect), 0.f, 0.f,
                       0.f, 0.f, static_cast<float>(FAR_PLANE / (FAR_PLANE - NEAR_PLANE)),
                       static_cast<float>(-NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE)), 0.f, 0.f, 1.f, 0.f};
  camera.view_projection = Product(camera.projection, camera.view);
  return camera;
}

// Where `matrix` (row vectors) puts `clip`, in pixels.
template <typename Element>
std::array<double, 2> Place(const std::array<Element, 16>& matrix, const std::array<double, 3>& clip, double width, double height) {
  std::array<double, 4> out = {};
  for (size_t column = 0; column < 4; ++column) {
    out[column] = matrix[12 + column];
    for (size_t row = 0; row < 3; ++row) out[column] += clip[row] * matrix[(row * 4) + column];
  }
  return {out[0] / out[3] * width * 0.5, out[1] / out[3] * height * 0.5};
}

// The 99.9 % worst distance between two matrices' places.
double Off(const Matrix& matrix, const Exact& truth, std::span<const std::array<double, 3>> clips, double width, double height) {
  std::vector<double> distances(clips.size());
  for (size_t index = 0; index < clips.size(); ++index) {
    const auto place = Place(matrix, clips[index], width, height);
    const auto right = Place(truth, clips[index], width, height);
    const double distance = std::max(std::abs(place[0] - right[0]), std::abs(place[1] - right[1]));
    distances[index] = (std::isfinite(distance) ? distance : 1e30);
  }
  const auto nth = distances.begin() + static_cast<ptrdiff_t>(static_cast<double>(distances.size()) * 0.999);
  std::ranges::nth_element(distances, nth);
  return *nth;
}

bool Same(const Matrix& left, const Matrix& right) {
  return std::ranges::equal(left, right, {}, [](float value) { return std::bit_cast<uint32_t>(value); },
                            [](float value) { return std::bit_cast<uint32_t>(value); });
}

}  // namespace

int main() {
  int failures = 0;
  const auto check = [&](bool passed, const char* what) {
    std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what);
    if (!passed) ++failures;
  };
  struct Size {
    const char* name;
    uint32_t width;
    uint32_t height;
  };
  constexpr Size SIZES[] = {{"DLAA", 3840, 2160}, {"Quality", 2560, 1440}, {"Balanced", 2227, 1253}, {"Performance", 1920, 1080}, {"Ultra Performance", 1280, 720}};
  struct Move {
    const char* name;
    double metres;
    double degrees;
  };
  constexpr Move MOVES[] = {{"still", 0., 0.}, {"moving", 0.5, 0.}, {"turning", 0., 2.}, {"both", 0.5, 2.}};
  constexpr double DISTANCES[] = {0., 300., 1000.};
  constexpr double DEPTHS[][2] = {{3., 30.}, {30., 3000.}};
  std::mt19937_64 random(1222);
  std::uniform_real_distribution<double> unit(0., 1.);
  double worst_new = 0.;
  double least_before = 1e30;
  double worst_before_middle = 0.;
  double least_no_transpose = 1e30;
  double least_no_transpose_300 = 1e30;
  double least_own_eyes = 1e30;
  bool inverse_same = true;
  std::printf("99.9 %% worst place, pixels of the render size; the controls at DLAA\n%-42s%11s%11s%11s%11s%11s\n", "cell", "new", "new back", "before", "no transp.", "own eyes");
  for (const Size& size : SIZES) {
    const double aspect = static_cast<double>(size.width) / size.height;
    for (const double distance : DISTANCES) {
      for (const Move& move : MOVES) {
        const std::array<float, 3> eye = {static_cast<float>(distance * 0.7), 40.f, static_cast<float>(distance * 0.7)};
        const std::array<float, 3> last_eye = {static_cast<float>(eye[0] - move.metres), 40.f, static_cast<float>(eye[2] - (move.metres * 0.3))};
        const GameCamera now = MakeCamera(eye, 0.6, -0.35, aspect);
        const GameCamera last = MakeCamera(last_eye, 0.6 - (move.degrees * 3.14159265358979 / 180.), -0.35, aspect);
        twattila::frame_generation::Inputs inputs = {};
        twattila::frame_generation::SetCamera(&inputs, now.projection, now.view, now.view_projection, last.view_projection, now.position);
        const auto fg_camera = std::span<const float, 3>(inputs.camera.data(), 3);
        const auto motion = twattila::dlaa_helper::MotionBetweenClips(inputs.view_projection.data(), inputs.previous_view_projection.data(), fg_camera);
        inverse_same = inverse_same && Same(twattila::dlaa_helper::InverseMatrix(inputs.view_to_clip.data()), before::Inverse(inputs.view_to_clip.data()));
        // The truth, column vectors: last frame's rows x this frame's inverse, and back.
        Exact now_rows = {};
        Exact last_rows = {};
        std::ranges::copy(now.view_projection, now_rows.begin());
        std::ranges::copy(last.view_projection, last_rows.begin());
        const Exact truth = Transposed(Product(last_rows, CofactorInverse(now_rows)));
        const Exact truth_back = Transposed(Product(now_rows, CofactorInverse(last_rows)));
        for (const auto& [near_metres, far_metres] : DEPTHS) {
          std::vector<std::array<double, 3>> clips(PLACES);
          for (auto& clip : clips) {
            const double depth = near_metres * std::pow(far_metres / near_metres, unit(random));
            clip = {(unit(random) * 2.) - 1., (unit(random) * 2.) - 1., FAR_PLANE / (FAR_PLANE - NEAR_PLANE) * (1. - (NEAR_PLANE / depth))};
          }
          const double off = Off(motion.to_previous, truth, clips, size.width, size.height);
          const double off_back = Off(motion.from_previous, truth_back, clips, size.width, size.height);
          worst_new = std::max({worst_new, off, off_back});
          std::printf("%-18s%5.0f m %-8s%4.0f-%-4.0f m%11.2e%11.2e", size.name, distance, move.name, near_metres, far_metres, off, off_back);
          if (&size == &SIZES[0]) {
            const double off_before = Off(before::ToPrevious(inputs.view_projection.data(), inputs.previous_view_projection.data()), truth, clips, size.width, size.height);
            const auto off_between = [&](const Exact& rows, const Exact& last_frame_rows) {
              const Exact product = Transposed(Product(last_frame_rows, twattila::dlaa_helper::InverseMatrix(rows.data())));
              Matrix rounded = {};
              std::ranges::transform(product, rounded.begin(), [](double value) { return static_cast<float>(value); });
              return Off(rounded, truth, clips, size.width, size.height);
            };
            using twattila::frame_history::RowsFromEye;
            // The bridge's matrices taken for the rows.
            const double off_no_transpose = off_between(RowsFromEye(inputs.view_projection, fg_camera), RowsFromEye(inputs.previous_view_projection, fg_camera));
            const double off_own_eyes = off_between(RowsFromEye(now.view_projection, eye), RowsFromEye(last.view_projection, last_eye));
            std::printf("%11.2e%11.2e%11.2e", off_before, off_no_transpose, off_own_eyes);
            if (distance > 0.) {
              least_before = std::min(least_before, off_before);
            } else {
              worst_before_middle = std::max(worst_before_middle, off_before);
            }
            if (move.metres != 0. || move.degrees != 0.) {
              least_no_transpose = std::min(least_no_transpose, off_no_transpose);
              if (distance == 300.) least_no_transpose_300 = std::min(least_no_transpose_300, off_no_transpose);
            }
            if (move.metres != 0.) least_own_eyes = std::min(least_own_eyes, off_own_eyes);
          }
          std::puts("");
        }
      }
    }
  }
  for (uint32_t count = 0; count < 100000; ++count) {
    Matrix matrix = {};
    for (float& value : matrix) value = static_cast<float>((unit(random) - 0.5) * std::pow(10., (unit(random) * 8.) - 4.));
    if (count % 16 == 0) std::ranges::copy_n(matrix.begin(), 4, matrix.begin() + 4);  // singular
    inverse_same = inverse_same && Same(twattila::dlaa_helper::InverseMatrix(matrix.data()), before::Inverse(matrix.data()));
  }
  std::printf("new form: %.2e pixel at worst; before: at least %.2e at 300 and 1000 m (%.2e at worst in the middle, no control)\n", worst_new, least_before, worst_before_middle);
  std::printf("without the transposes at least %.2e (300 m: %.2e); each from its own eye at least %.2e\n", least_no_transpose, least_no_transpose_300, least_own_eyes);
  check(worst_new <= BAR, "E10 the new form within 1e-2 pixel in every cell, both ways");
  check(least_before > BAR, "control 1: the float32 form before misses at 300 and 1000 m in every camera");
  check(least_no_transpose > BAR && least_no_transpose_300 > 100., "control 2: without the transposes misses in every moving or turning cell");
  check(least_own_eyes > BAR, "control 3: each frame's rows from its own eye misses in every moving cell");
  check(inverse_same, "InverseMatrix: its float callers' bits are the old function's");
  std::printf("FG CAMERA: %s\n", (failures == 0 ? "ALL PASSED" : "FAILED"));
  return (failures == 0 ? 0 : 1);
}
