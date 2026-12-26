// R.U.S.E.'s camera for the rays and the replay (src/games/ruse/bridge.hpp FindCamera, bridge_replay.hpp Replay and CaptureScene's
// arithmetic), no device: numbers alone. The two cameras are recorded (tools\nontw\ruse\u0 run_rn2_rt_084045 and
// run_rn3_rt_093315, one frame each): the rows every scene draw had in bits, and the camera pass's c4-c7, the game's own float
// inverse of them. Bars written before the first run.
// 15a. Forty draws stand (houses at world places, parts of the far ground, units with a matrix) and the camera changes every
//    frame: after the first frame no draw is at a new place, and from PLACE_STILL_FRAMES on each is a still mesh.
// 15b. One more unit moves in every frame: its old places go (Placement seen in one frame), the keys stay below the standing
//    draws' + PLACE_STILL_FRAMES + 64 (Replay looks every 64 frames) + 1 over 700 frames.
// 15c. A point of a house captured under one camera (the last frame's, moved into this one's as CaptureScene moves it) and the
//    same point as this frame's camera drew it come back to the world at most 1 unit (1 cm) apart, and 1 unit from where it is.
// 15d. Where the rays start: rt_positions.cs's sums in float32 with the rows of PixelOffsets, the eye added last, against the same
//    pixel and the same float depth through the drawn rows' inverse in doubles, for both cameras at view depths of 100 m to 9 km:
//    1 cm at most.
// Faults (run.ps1 -Camera -Fault): half (the draws' jitter and D3D9's half pixel left out of the rows: 15d red), rounded (the game's float inverse everywhere: 15a and 15c red), hoard (every place kept
// PLACE_RELEASE_FRAMES: 15b red).
#include "test/tw_ruse_bridge/scene.hpp"

namespace replay = ruse::replay;

namespace {

struct Recorded {
  std::array<float, 16> rows;
  std::array<float, 16> inverse;
};
constexpr std::array<Recorded, 2> CAMERAS = {{
    {.rows = {0.696776092f, 1.16561294f, -1.01178506e-08f, -3488671.25f, 0.454782993f, -0.271858573f, 2.35535359f, 99146.4609f,
              0.837428749f, -0.500595272f, -0.219474286f, 293713.250f, 0.837407112f, -0.500582337f, -0.219468608f, 295001.875f},
     .inverse = {0.377830952f, 0.0780251622f, -820.348633f, 821.207214f, 0.632061839f, -0.0466570258f, -1818.62927f, 1818.17566f,
                 -1.43321046e-07f, 0.404114783f, -19.0377007f, 18.8187218f, 4.37381121e-12f, -6.17822937e-12f, -0.000771473453f,
                 0.000771493360f}},
    {.rows = {0.696776032f, 1.16561294f, 1.01178506e-08f, -3488671.25f, 0.487397105f, -0.291354597f, 2.34648299f, 56464.4141f,
              0.834336698f, -0.498746961f, -0.235231012f, 377595.438f, 0.834253252f, -0.498697072f, -0.235207483f, 382557.688f},
     .inverse = {0.377821803f, 0.0836231932f, -198.825745f, 199.679886f, 0.632043540f, -0.0499905348f, -479.669708f, 479.218964f,
                 -5.73284183e-07f, 0.402592897f, -13.4479656f, 13.2141027f, -6.56071681e-12f, 0.f, -0.000199974762f, 0.000199994771f}},
}};
// Units of the two frames, 4.5 to 9.3 km from the eye.
constexpr std::array<std::array<float, 3>, 6> PLACES = {{{1457935.f, 2113209.5f, 10509.0771f},
                                                         {1559844.5f, 1883007.25f, 11431.0146f},
                                                         {1669573.875f, 1996939.25f, 10496.8057f},
                                                         {1470858.5f, 1346415.625f, 18937.3945f},
                                                         {1539567.125f, 2209539.25f, 11322.6719f},
                                                         {1660715.625f, 1989024.875f, 10497.1875f}}};

constexpr uint32_t HOUSE = 0xD5E3CD80;  // camera c0, stands in the world
constexpr uint32_t UNIT = 0x022A2A5A;   // camera c0, object matrix c4
constexpr uint32_t STANDING = 40;

// The matrix a unit at `place` has, turned a little.
std::array<float, 12> MatrixAt(const std::array<float, 3>& place) {
  return {0.8f, -0.6f, 0.f, place[0], 0.6f, 0.8f, 0.f, place[1], 0.f, 0.f, 1.f, place[2]};
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  mock::Device proxy_device;  // Replay leaves without one; with the rays alone it makes no call on it
  renodx::utils::device_proxy::proxy_device_reshade = &proxy_device;
  auto& state = bridge::state;
  auto& kept = replay::state;
  kept.enabled = true;
  kept.rays = true;
  kept.declaration = 0xDEC1;

  // A frame's camera, as the game's draws and its camera pass leave it.
  const auto begin_frame = [&](const Recorded& camera) {
    ++state.frame;
    state.scene_rows = camera.rows;
    state.scene_rows_frame = state.frame;
    std::ranges::copy(camera.inverse, state.camera.begin() + 16);
  };
  const auto record = [&](uint32_t hash, uint32_t part, const Recorded& camera, std::span<const float> others = {}) {
    const auto shader = std::ranges::lower_bound(replay::SHADERS, hash, {}, &replay::ReplayShader::hash);
    REQUIRE(shader != replay::SHADERS.end() && shader->hash == hash && shader->clip == 0);
    std::ranges::copy(camera.rows, state.vertex_constants.begin());
    std::ranges::copy(others, state.vertex_constants.begin() + 16);
    replay::Record(&*shader, 0u, 36, part * 36, 0);
  };
  const auto replay_frame = [&] {
    std::array<double, 16> view_projection = {};
    std::array<double, 16> inverse = {};
    REQUIRE(bridge::FindCamera(state.camera, &view_projection, &inverse));
    replay::Replay(inverse);
  };
  const auto record_standing = [&](const Recorded& camera) {
    for (uint32_t index = 0; index < STANDING; ++index) {
      // Every fourth: a unit with a matrix; every fifth of the others: a part of the far ground (its constants c7, c8).
      if (index % 4 == 3) {
        record(UNIT, index, camera, MatrixAt(PLACES[(index / 4) % PLACES.size()]));
      } else if (index % 5 == 0) {
        std::array<float, 20> part = {};
        part[12] = static_cast<float>(index) * 8192.f;
        part[17] = 1.f;
        record(replay::TERRAIN_SHADER, index, camera, part);
      } else {
        record(HOUSE, index, camera);
      }
    }
  };

  // 15a.
  size_t moved = 0;
  for (uint32_t frame = 0; frame < 64; ++frame) {
    const Recorded& camera = CAMERAS[frame % 2];
    begin_frame(camera);
    record_standing(camera);
    replay_frame();
    REQUIRE(kept.previous.size() == STANDING);
    moved += (frame == 0 ? 0 : std::ranges::count_if(kept.previous, [](const replay::Draw& draw) { return !draw.placed; }));
    if (frame == 0) {
      CHECK(kept.serials == STANDING);
    }
  }
  size_t still = 0;
  for (const auto& draw : kept.previous) {
    still += (kept.frame >= kept.placements.at(draw.place_key)[draw.place_index].made_frame + 63) ? 1 : 0;
  }
  std::printf("15a: %u draws stand, 63 camera changes: %zu times one at a new place, %u places made, %zu there since the first frame\n", STANDING,
              moved, kept.serials, still);
  CHECK(moved == 0 && kept.serials == STANDING && still == STANDING);

  // 15b.
  size_t most = 0;
  for (uint32_t frame = 0; frame < 700; ++frame) {
    const Recorded& camera = CAMERAS[frame % 2];
    begin_frame(camera);
    record_standing(camera);
    record(UNIT, STANDING, camera, MatrixAt({PLACES[0][0] + (12.f * static_cast<float>(frame)), PLACES[0][1], PLACES[0][2]}));
    replay_frame();
    most = std::max(most, kept.placements.size());
  }
  const size_t bar = STANDING + replay::PLACE_STILL_FRAMES + 64 + 1;
  std::printf("15b: a unit that moves for 700 frames: %zu placement keys at most (bar %zu)\n", most, bar);
  CHECK(most <= bar);

  // 15c.
  for (const size_t last : {size_t{0}, size_t{1}}) {
    begin_frame(CAMERAS[last]);
    record_standing(CAMERAS[last]);
    replay_frame();  // its inverse kept: State::previous_inverse
    const Recorded& now = CAMERAS[1 - last];
    begin_frame(now);
    std::array<double, 16> view_projection = {};
    std::array<double, 3> eye = {};
    std::array<double, 16> inverse = {};
    REQUIRE(bridge::CurrentCamera(&view_projection, &eye, &inverse));
    // The last frame's rows as CaptureScene writes them into the replay's constants.
    const Matrix moved_rows = ToDouble(ToFloat(Multiply(Multiply(view_projection, kept.previous_inverse), ToDouble(CAMERAS[last].rows))));
    double apart = 0;
    double off = 0;
    for (const auto& place : PLACES) {
      const Vector point = {place[0], place[1], place[2], 1};
      // As rt_vertices with RT_VERTICES_RELATIVE brings a captured corner back: its offset from the eye, no division.
      const auto back = [&](const Vector& clip) {
        std::array<double, 3> world = eye;
        for (size_t axis = 0; axis < 3; ++axis) {
          for (size_t k = 0; k < 4; ++k) world[axis] += (inverse[(axis * 4) + k] - (inverse[12 + k] * eye[axis])) * clip[k];
        }
        return world;
      };
      const auto captured = back(Transform(moved_rows, point));
      const auto drawn = back(Transform(ToDouble(now.rows), point));
      apart = std::max(apart, std::hypot(captured[0] - drawn[0], captured[1] - drawn[1], captured[2] - drawn[2]));
      off = std::max(off, std::hypot(drawn[0] - point[0], drawn[1] - point[1], drawn[2] - point[2]));
    }
    std::printf("15c: captured under camera %zu, drawn under the other: %.3f units apart at most, the drawn one %.3f from its place\n", last, apart, off);
    CHECK(apart <= 1.0 && off <= 1.0);
  }

  // 15d.
  constexpr double PICTURE_WIDTH = 3840;
  constexpr double PICTURE_HEIGHT = 2160;
  constexpr std::array<double, 2> SHIFT = {1.625 / PICTURE_WIDTH, -0.125 / PICTURE_HEIGHT};  // a jitter of (0.3125, -0.4375) pixels
  for (size_t index = 0; index < CAMERAS.size(); ++index) {
    begin_frame(CAMERAS[index]);
    std::array<double, 16> view_projection = {};
    std::array<double, 3> eye = {};
    std::array<double, 16> inverse = {};
    REQUIRE(bridge::CurrentCamera(&view_projection, &eye, &inverse));
    const std::array<float, 16> rows = bridge::PixelOffsets(inverse, eye, SHIFT);
    // Clip z = `slope` x the view depth + `offset`.
    const double slope = std::hypot(view_projection[8], view_projection[9], view_projection[10])
                         / std::hypot(view_projection[12], view_projection[13], view_projection[14]);
    const double offset = view_projection[11] - (slope * view_projection[15]);
    for (const double metres : {100.0, 300.0, 1000.0, 3000.0, 9000.0}) {
      const auto depth = static_cast<float>(slope + (offset * ruse::HELPER_METRES / metres));
      double worst = 0;
      for (int y = 0; y <= 2159; y += 127) {
        for (int x = 0; x <= 3839; x += 349) {
          const std::array<float, 4> clip = {((static_cast<float>(x) + 0.5f) / 3840.f * 2.f) - 1.f, ((static_cast<float>(y) + 0.5f) / 2160.f * -2.f) + 1.f,
                                             1.f - depth, 1.f};
          const auto along = [&](size_t row) {
            return (rows[row * 4] * clip[0]) + (rows[(row * 4) + 1] * clip[1]) + (rows[(row * 4) + 2] * clip[2]) + (rows[(row * 4) + 3] * clip[3]);
          };
          const Vector place = Transform(inverse, {((x + 0.5) / PICTURE_WIDTH * 2) - 1 - SHIFT[0], 1 - ((y + 0.5) / PICTURE_HEIGHT * 2) - SHIFT[1], depth, 1});
          std::array<double, 3> off = {};
          for (size_t axis = 0; axis < 3; ++axis) {
            const float start = (along(axis) / along(3)) + static_cast<float>(eye[axis] * ruse::HELPER_METRES);
            off[axis] = start - (place[axis] / place[3] * ruse::HELPER_METRES);
          }
          worst = std::max(worst, std::hypot(off[0], off[1], off[2]));
        }
      }
      std::printf("15d: camera %zu, view depth %.0f m: the rays start %.4f m from the pixel's place at most\n", index, metres, worst);
      CHECK(worst <= 0.01);
    }
  }
  renodx::utils::device_proxy::proxy_device_reshade = nullptr;
  std::printf("%s\n", failures == 0 ? "PASS" : (std::to_string(failures) + " FAILURES").c_str());
  return failures == 0 ? 0 : 1;
}
