// The late request (dlaa_bridge.hpp TraceLate, bridge v73; R-2409) against the real helper on the GPU: the sun's shadow on a
// surface drawn over the finished sun light, from that surface's own place. No game, no ReShade: tw_helper_lifetime's host.
// The scene: a lit ground at y 0, a solid plate at y 7 (above the camera, never in the picture), and the late surface at y 2, all
// in the shared textures (3840 x 2160) as the add-on writes them: the places by rt_positions.cs_5_0.hlsl's sums from a float depth.
//   case=hard  the late surface over a part of the ground. The bars (A1's H1, H12): >= 99.5 % of its shadowed pixels 0, >= 99.5 %
//              of its lit ones 1; the ground's own answer there wrong on >= 20 % of the shadowed; tint's alpha 1 on it and 0
//              elsewhere; another frame or another size: alpha 0 everywhere, and the fence answers.
//   case=soft  the same surface as the ground's own (its places) and as the late one, the sun 1 degree wide, 32 still frames. The bar
//              (H8): the two pictures within 1/255 (built-in, no filter under Ray Reconstruction) or 4/255 (NRD) on >= 99 % of
//              the penumbra.
// route=rr | nrd | builtin   view=2560 (the render size in the textures' corner; else 3840)   far=1 (1.5 km from the map's origin)
//              And the ground under the late surface keeps the sun that comes through it: >= 99.5 % of its own shadow and light right.
// fault=blocks: the late surface stands in the ray tracing structure as a solid. It must fail (the bed's sun is gone).
// fault=rows: the wiring's planted fault, the add-on's older rows (the world's, for the depth and not depth - 1). It must fail.
#define main LifetimeMain
#include "test/tw_helper_lifetime/tests.cpp"
#undef main

namespace {

constexpr UINT TEXTURE_WIDTH = 3840;
constexpr UINT TEXTURE_HEIGHT = 2160;
constexpr double NEAR_PLANE = 0.5;
constexpr double FAR_PLANE = 5000.0;
constexpr double PLATE_Y = 2.0;
constexpr double CASTER_Y = 7.0;
constexpr double EYE_Y = 6.0;

using Vector = std::array<double, 3>;
double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

bool HasWord(int argc, char** argv, std::string_view word) {
  return std::any_of(argv + 1, argv + argc, [&](const char* argument) { return argument == word; });
}

std::vector<uint8_t> ReadBack(const Game& game, ID3D11Texture2D* texture, UINT pixel_bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Check(SUCCEEDED(game.device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())), "a texture to read back");
  game.context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Check(SUCCEEDED(game.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read back");
  std::vector<uint8_t> bytes(size_t{desc.Width} * desc.Height * pixel_bytes);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(bytes.data() + (size_t{row} * desc.Width * pixel_bytes), static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch),
                size_t{desc.Width} * pixel_bytes);
  }
  game.context->Unmap(staging.Get(), 0);
  return bytes;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace bridge_api;
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a failed check ends the process
  auto& bridge = bridge_api::bridge;
  const bool soft = HasWord(argc, argv, "case=soft");
  const bool by_nrd = HasWord(argc, argv, "route=nrd");
  const bool reconstructed = HasWord(argc, argv, "route=rr");
  const bool old_rows = HasWord(argc, argv, "fault=rows");
  const UINT width = (HasWord(argc, argv, "view=2560") ? 2560 : TEXTURE_WIDTH);
  const UINT height = width * 9 / 16;
  const bool blocks = HasWord(argc, argv, "fault=blocks");
  const bool far_away = HasWord(argc, argv, "far=1");
  const Vector eye = {(far_away ? 1500.0 : 0.0), EYE_Y, (far_away ? -1200.0 : 0.0)};

  Game game;
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, game.device.GetAddressOf(),
                                    nullptr, game.context.GetAddressOf()))
            && SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
            && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
        "the game's D3D11 device on the GPU");
  // With the guides under NRD and Ray Reconstruction, as the game's sets.
  const auto prepare = [&] {
    return Prepare(game.device.Get(), TEXTURE_WIDTH, TEXTURE_HEIGHT, by_nrd || reconstructed, true, DXGI_FORMAT_UNKNOWN, false, UPSCALER_DLSS, FG_BACKEND_DLSS,
                   0u, false, {.late_light = true});
  };
  Check(Reached([&] {
          return prepare() && std::atomic_ref(bridge.shared->ready).load(std::memory_order_acquire) != 0
                 && bridge.shared->ready != READY_WARMING;
        }),
        "the set published, the helper ready");
  Check(bridge.rt_late_tint.texture != nullptr, "the late textures, shared by D3D11");

  // The camera, 35 degrees down, along +z.
  const double pitch = 35.0 * 3.14159265358979 / 180.0;
  const Vector right = {1, 0, 0};
  const Vector up = {0, std::cos(pitch), std::sin(pitch)};
  const Vector forward = {0, -std::sin(pitch), std::cos(pitch)};
  const double tan_y = std::tan(25.0 * 3.14159265358979 / 180.0);
  const double tan_x = tan_y * 16.0 / 9.0;
  const double depth_scale = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);  // depth = depth_scale x (1 - NEAR_PLANE / view depth)
  // rt_positions_eye's rows: (ndc, depth - 1, 1) to (the place from the eye, 1) / view depth.
  std::array<float, 16> from_eye = {};
  std::array<float, 16> view_projection = {};
  for (size_t axis = 0; axis < 3; ++axis) {
    from_eye[(axis * 4) + 0] = static_cast<float>(right[axis] * tan_x);
    from_eye[(axis * 4) + 1] = static_cast<float>(up[axis] * tan_y);
    from_eye[(axis * 4) + 3] = static_cast<float>(forward[axis]);
    view_projection[axis] = static_cast<float>(right[axis] / tan_x);
    view_projection[4 + axis] = static_cast<float>(up[axis] / tan_y);
    view_projection[8 + axis] = static_cast<float>(forward[axis] * depth_scale);
    view_projection[12 + axis] = static_cast<float>(forward[axis]);
  }
  from_eye[14] = static_cast<float>(-1.0 / (depth_scale * NEAR_PLANE));
  from_eye[15] = static_cast<float>(1.0 / FAR_PLANE);
  view_projection[3] = static_cast<float>(-Dot(right, eye) / tan_x);
  view_projection[7] = static_cast<float>(-Dot(up, eye) / tan_y);
  view_projection[11] = static_cast<float>((-Dot(forward, eye) - NEAR_PLANE) * depth_scale);
  view_projection[15] = static_cast<float>(-Dot(forward, eye));
  std::array<float, 16> late_rows = from_eye;
  if (old_rows) {
    // (ndc, depth, 1) to the place in the world, as the add-on's inverse_view_projection was before the places came from the eye.
    late_rows[15] = static_cast<float>(1.0 / NEAR_PLANE);
    for (size_t axis = 0; axis < 3; ++axis) {
      late_rows[(axis * 4) + 2] = static_cast<float>(eye[axis] * from_eye[14]);
      late_rows[(axis * 4) + 3] = static_cast<float>(forward[axis] + (eye[axis] / NEAR_PLANE));
    }
  }

  const double sun_length = std::sqrt((0.5 * 0.5) + (0.7 * 0.7) + (0.3 * 0.3));
  const Vector sun = {0.5 / sun_length, 0.7 / sun_length, -0.3 / sun_length};
  // The solid plate, its shadow on the late surface 6 m wide and 7 m long, in the middle of the picture.
  const std::array<double, 2> slope = {sun[0] / sun[1], sun[2] / sun[1]};
  const std::array<double, 4> caster = {eye[0] - 3.0 + (slope[0] * (CASTER_Y - PLATE_Y)), eye[2] + 4.0 + (slope[1] * (CASTER_Y - PLATE_Y)),
                                        eye[0] + 3.0 + (slope[0] * (CASTER_Y - PLATE_Y)), eye[2] + 11.0 + (slope[1] * (CASTER_Y - PLATE_Y))};
  const auto shadowed = [&](double x, double y, double z) {
    const double at_x = x + (slope[0] * (CASTER_Y - y));
    const double at_z = z + (slope[1] * (CASTER_Y - y));
    return at_x > caster[0] && at_x < caster[2] && at_z > caster[1] && at_z < caster[3];
  };

  // The textures' whole size: beyond the view a wrong surface, which nothing may read.
  constexpr size_t PIXELS = size_t{TEXTURE_WIDTH} * TEXTURE_HEIGHT;
  std::vector<std::array<float, 4>> positions(PIXELS);
  std::vector<float> late_depth(PIXELS, 0.5f);
  std::vector<std::array<int16_t, 4>> late_surface(PIXELS, {0, 32767, 0, 32767});
  std::vector<uint8_t> expected(PIXELS, 2);  // on the late surface: 0 shadowed, 1 lit
  std::vector<uint8_t> bed_expected(PIXELS, 2);  // on the ground under it
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const size_t pixel = (size_t{y} * TEXTURE_WIDTH) + x;
      const double ndc_x = ((x + 0.5) / width * 2.0) - 1.0;
      const double ndc_y = 1.0 - ((y + 0.5) / height * 2.0);
      Vector way = {};
      for (size_t axis = 0; axis < 3; ++axis) way[axis] = forward[axis] + (right[axis] * ndc_x * tan_x) + (up[axis] * ndc_y * tan_y);
      const auto depth_at = [&](double plane) {
        const double view_depth = (plane - EYE_Y) / way[1];
        return (way[1] < 0.0 && view_depth < FAR_PLANE) ? static_cast<float>(depth_scale * (1.0 - (NEAR_PLANE / view_depth))) : 0.f;
      };
      // rt_positions_eye.cs_5_0.hlsl's sums.
      const auto place_at = [&](float depth) {
        const std::array<float, 4> clip = {static_cast<float>(ndc_x), static_cast<float>(ndc_y), depth - 1.f, 1.f};
        std::array<float, 4> along = {};
        for (size_t row = 0; row < 4; ++row) {
          for (size_t column = 0; column < 4; ++column) along[row] += from_eye[(row * 4) + column] * clip[column];
        }
        const std::array<float, 3> place = {along[0] / along[3], along[1] / along[3], along[2] / along[3]};
        return std::array<float, 4>{place[0], place[1], place[2], std::hypot(place[0], place[1], place[2])};
      };
      const float plate_depth = depth_at(PLATE_Y);
      const float ground_depth = (soft ? plate_depth : depth_at(0.0));
      if (ground_depth > 0.f) positions[pixel] = place_at(ground_depth);
      const double distance = (PLATE_Y - EYE_Y) / way[1];
      const double plate_x = way[0] * distance;
      const double plate_z = way[2] * distance;
      if (plate_depth > 0.f && (soft || (std::abs(plate_x) < 6.0 && plate_z > 2.0 && plate_z < 16.0))) {
        late_depth[pixel] = plate_depth;
        expected[pixel] = shadowed(eye[0] + plate_x, PLATE_Y, eye[2] + plate_z) ? 0 : 1;
        const double bed_distance = (soft ? PLATE_Y - EYE_Y : -EYE_Y) / way[1];
        bed_expected[pixel] = shadowed(eye[0] + (way[0] * bed_distance), (soft ? PLATE_Y : 0.0), eye[2] + (way[2] * bed_distance)) ? 0 : 1;
      } else {
        late_surface[pixel] = {};
      }
    }
  }
  const auto fill = [&](ID3D11Texture2D* texture, const void* data, UINT row_bytes) { game.context->UpdateSubresource(texture, 0, nullptr, data, row_bytes, 0); };
  fill(bridge.rt_positions.texture.Get(), positions.data(), TEXTURE_WIDTH * sizeof(positions[0]));
  fill(bridge.rt_late_depth.texture.Get(), late_depth.data(), TEXTURE_WIDTH * sizeof(late_depth[0]));
  fill(bridge.rt_late_surface.texture.Get(), late_surface.data(), TEXTURE_WIDTH * sizeof(late_surface[0]));
  std::array<std::array<float, 4>, 16> sun_texels = {};
  sun_texels[0] = {static_cast<float>(sun[0]), static_cast<float>(sun[1]), static_cast<float>(sun[2]), 1.f};
  sun_texels[1] = {0.f, 0.f, 0.f, 1.f};
  fill(bridge.rt_sun.texture.Get(), sun_texels.data(), sizeof(sun_texels));
  // The ground and the solid plate, in the world: two triangles each.
  std::vector<std::array<float, 4>> corners;
  const auto quad = [&](double x0, double z0, double x1, double z1, double y) {
    for (const auto& [x, z] : {std::pair{x0, z0}, {x1, z0}, {x1, z1}, {x0, z0}, {x1, z1}, {x0, z1}}) {
      corners.push_back({static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), 1.f});
    }
  };
  quad(eye[0] - 500.0, eye[2] - 500.0, eye[0] + 500.0, eye[2] + 500.0, 0.0);
  quad(caster[0], caster[1], caster[2], caster[3], CASTER_Y);
  if (blocks) quad(eye[0] - 8.0, eye[2] - 2.0, eye[0] + 8.0, eye[2] + 20.0, PLATE_Y);
  const D3D11_BOX corner_box = {.right = static_cast<UINT>(corners.size()), .bottom = 1, .back = 1};
  game.context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &corner_box, corners.data(), RT_TRANSFER_WIDTH * 16, 0);
  std::vector<RtCapture> captures;
  for (uint32_t first = 0; first < corners.size(); first += 6) captures.push_back({.key = 11 + first, .first_vertex = first, .vertex_count = 6, .flags = RT_DYNAMIC});
  const auto clear = [&](ID3D11Texture2D* texture, UINT pixel_bytes) {
    const std::vector<uint8_t> zeros(PIXELS * pixel_bytes);
    fill(texture, zeros.data(), TEXTURE_WIDTH * pixel_bytes);
  };

  uint32_t frame = 0;
  const auto trace = [&] {
    Check(prepare(), "the set");
    ++frame;
    return TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | RT_DETAILS | (reconstructed ? RT_RECONSTRUCTED : 0u) | (by_nrd ? RT_NRD : 0u),
                                           .sun_softness = (soft ? 1.f : 0.f), .frame = frame, .width = width, .height = height, .captures = captures,
                                           .view_projection = view_projection,
                                           .eye = {static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2]), 1.f}});
  };
  const auto late = [&](uint32_t of_frame, UINT of_width) {
    clear(bridge.rt_late_tint.texture.Get(), 4);
    const bool answered = TraceLate(game.context.Get(), {.frame = of_frame, .size = {of_width, height}, .inverse_view_projection = late_rows});
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the late request");
    return answered;
  };
  Check(Reached(trace), "a frame traced");
  // From the first frame on: NRD turns its blur by each denoiser's own frame count, so the two compared start together.
  Check(late(frame, width), "the first late request answered");
  for (unsigned settled = 0; settled < (soft ? 32u : 4u); ++settled) {
    Check(trace(), "a frame traced");
    Check(late(frame, width), "the late request answered");
  }
  const std::vector<uint8_t> ground = ReadBack(game, bridge.rt_visibility.texture.Get(), 1);
  const std::vector<uint8_t> visibility = ReadBack(game, bridge.rt_late_visibility.texture.Get(), 1);
  const std::vector<uint8_t> tint = ReadBack(game, bridge.rt_late_tint.texture.Get(), 4);
  std::printf("  %s\n", TraceStatus().c_str());

  size_t alpha_wrong = 0;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) alpha_wrong += static_cast<size_t>((tint[(pixel * 4) + 3] == 255) != (expected[pixel] != 2));
  Check(alpha_wrong == 0, "traced (alpha 1) on every late pixel of the view and on no other");
  if (soft) {
    size_t penumbra = 0;
    size_t close = 0;
    size_t of_late = 0;
    int64_t sum = 0;
    std::array<size_t, 6> apart = {};  // more than 0, 4, 8, 16, 32, 64 of 255
    const int bar = (by_nrd ? 4 : 1);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (expected[pixel] == 2 || ground[pixel] < 5 || ground[pixel] > 250) continue;
      ++penumbra;
      const int difference = int{visibility[pixel]} - int{ground[pixel]};
      close += static_cast<size_t>(std::abs(difference) <= bar);
      sum += difference;
      for (size_t step = 0; step < apart.size(); ++step) apart[step] += static_cast<size_t>(std::abs(difference) > (step == 0 ? 0 : 2 << step));
      of_late += static_cast<size_t>(visibility[pixel] >= 5 && visibility[pixel] <= 250);
    }
    std::printf("  soft: %zu penumbra pixels, %.3f %% within %d/255 of the ground's own, %.1f %% penumbra in both\n", penumbra,
                100.0 * static_cast<double>(close) / static_cast<double>(std::max<size_t>(penumbra, 1)), bar,
                100.0 * static_cast<double>(of_late) / static_cast<double>(std::max<size_t>(penumbra, 1)));
    std::printf("  soft: %.3f / 255 brighter on the mean; over 0, 4, 8, 16, 32, 64: %zu %zu %zu %zu %zu %zu\n",
                static_cast<double>(sum) / static_cast<double>(std::max<size_t>(penumbra, 1)), apart[0], apart[1], apart[2], apart[3], apart[4], apart[5]);
    if (reconstructed) {
      // One ray a pixel and no filter: every pixel 0 or 1, both from the same random point of the sun. Told over the whole surface.
      size_t same = 0;
      size_t surface = 0;
      size_t dark = 0;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (expected[pixel] == 2) continue;
        ++surface;
        dark += static_cast<size_t>(ground[pixel] == 0);
        same += static_cast<size_t>(ground[pixel] == visibility[pixel]);
      }
      std::printf("  one ray: %.4f %% of %zu the same, %.1f %% dark\n", 100.0 * static_cast<double>(same) / static_cast<double>(surface), surface,
                  100.0 * static_cast<double>(dark) / static_cast<double>(surface));
      Check(dark > surface / 100 && same * 1000 >= surface * 999, "the late surface's rays are the ground's own at its place");
    } else {
      Check(penumbra > 10000 && close * 100 >= penumbra * 99, "the late surface's soft shadow is the ground's own at its place");
    }
  } else {
    std::array<size_t, 2> count = {};
    std::array<size_t, 2> right_ones = {};
    size_t ground_wrong = 0;
    size_t bed_right = 0;
    size_t bed_lit = 0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (expected[pixel] == 2) continue;
      ++count[expected[pixel]];
      right_ones[expected[pixel]] += static_cast<size_t>(visibility[pixel] == expected[pixel] * 255);
      ground_wrong += static_cast<size_t>(expected[pixel] == 0 && ground[pixel] == 255);
      bed_right += static_cast<size_t>(ground[pixel] == bed_expected[pixel] * 255);
      bed_lit += static_cast<size_t>(ground[pixel] == 255);
    }
    std::printf("  hard: shadowed %.3f %% of %zu, lit %.3f %% of %zu; the ground's own answer lit on %.1f %% of the shadowed\n",
                100.0 * static_cast<double>(right_ones[0]) / static_cast<double>(std::max<size_t>(count[0], 1)), count[0],
                100.0 * static_cast<double>(right_ones[1]) / static_cast<double>(std::max<size_t>(count[1], 1)), count[1],
                100.0 * static_cast<double>(ground_wrong) / static_cast<double>(std::max<size_t>(count[0], 1)));
    std::printf("  the bed under it: %.3f %% right, %zu of %zu lit\n", 100.0 * static_cast<double>(bed_right) / static_cast<double>(count[0] + count[1]), bed_lit,
                count[0] + count[1]);
    Check(bed_right * 1000 >= (count[0] + count[1]) * 995, "the bed's sun comes through the late surface");
    Check(count[0] > 100000 && count[1] > 100000 && ground_wrong * 5 >= count[0], "the scene tells the two surfaces apart");
    Check(right_ones[0] * 1000 >= count[0] * 995 && right_ones[1] * 1000 >= count[1] * 995, "the shadow of the late surface's own place");
    // Another frame's and another size's: nothing traced, and the fence answers.
    for (const auto& [of_frame, of_width] : {std::pair{frame + 1, width}, {frame, width - 8}}) {
      late(of_frame, of_width);
      const std::vector<uint8_t> refused = ReadBack(game, bridge.rt_late_tint.texture.Get(), 4);
      Check(std::ranges::all_of(refused, [](uint8_t byte) { return byte == 0; }), "nothing traced for another frame or size");
    }
    Check(trace() && late(frame, width), "the frame after a refused one");
  }
  Shutdown();
  CheckClosed();
  std::printf("PASS\n");
  return 0;
}
