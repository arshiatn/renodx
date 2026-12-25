// The late request (dlaa_bridge.hpp TraceLate, bridge v72; R-2409) against the real helper on the GPU: the sun's shadow on a
// surface drawn over the finished sun light, from that surface's own place. No game, no ReShade: tw_helper_lifetime's host.
// The scene: a lit ground at y 0, a solid plate at y 7 (above the camera, never in the picture), and the late surface at y 2, all
// in the shared textures (3840 x 2160) as the add-on writes them: the places by rt_positions.cs_5_0.hlsl's sums from a float depth.
//   case=hard  the late surface over a part of the ground. The bars (A1's H1, H12): >= 99.5 % of its shadowed pixels 0, >= 99.5 %
//              of its lit ones 1; the ground's own answer there wrong on >= 20 % of the shadowed; tint's alpha 1 on it and 0
//              elsewhere; another frame or another size: alpha 0 everywhere, and the fence answers.
//   case=soft  the same surface as the ground's own (its places) and as the late one, the sun 1 degree wide, 32 still frames. The bar
//              (H8): the two pictures within 1/255 (built-in, no filter under Ray Reconstruction) or 4/255 (NRD) on >= 99 % of
//              the penumbra.
//   Where the late surface's denoiser and the ground's are not at the same frame of theirs (bed, start, idle), the truth is made first:
//              the same frames with the ground at the late surface's own place and no late request. NRD turns its blur by each denoiser's
//              own frame count: so both are at the same turn, with the same rays, and one bar holds for every row.
//   bed=1 (case=soft with route=nrd or builtin): the ground 2 m under the late surface, so a filter that read the bed's depths,
//              normals or rays shows. The bar: as above.
//   move=1 (with bed=1 route=nrd): the camera goes 6.7 cm and turns 0.25 degrees a frame, and the shared motion holds each surface's own
//              as the add-on writes it: the ground's for the trace, the late surface's before the late request (anti_aliasing.hpp
//              WriteLateGuides, WriteTraceMotion). The bar: as above.
//   start=apart (case=soft route=nrd): the late request begins one frame after the trace, as water that comes into view. The truth has
//              one frame fewer. The bar: as above.
//   idle=1 (case=soft route=nrd): 735 traces without a late request in between. The bar: the helper's log has the water's denoiser made
//              twice and given back once, the late rays given back once and no denoiser of the ropes, and its pipelines were never made again
//              (the sun's first denoiser makes them; its second and both of the water take them); the shadow after it as above.
// route=rr | nrd | builtin   view=2560 (the render size in the textures' corner; else 3840)   far=1 (1.5 km from the map's origin)
//              And the ground under the late surface keeps the sun that comes through it: >= 99.5 % of its own shadow and light right.
//   case=turns the places' textures in turn (dlaa_bridge.hpp TakePlaces; PlacesTurn), the camera as with move=1: six frames of a trace with
//              ambient occlusion, a Light Bounce and reflections that start on a water 2 m over the ground (Softer), the fourth's never
//              sent. places=1 write=1: with the helper's copies, the pictures' hashes into turns_pictures.bin; places=1: again. places=3:
//              in turn. The bars: each request names the texture with this frame's places and the one with last frame's (the water's
//              after a sent water, else the ground's), to the byte; every ambient, bounce, reflection and occlusion is the copies'.
//              fault=own_ground, fault=own_water: the trace, the reflections name this frame's as last frame's. They must fail, by the
//              textures and by the picture (a picture that does not tell: exit 0).
// fault=blocks: the late surface stands in the ray tracing structure as a solid. It must fail (the bed's sun is gone).
// fault=bed (bed=1): the late depth is the bed's. It must fail.
// fault=motion (move=1): the late request finds the ground's motion. It must fail.
// fault=lost (start=apart): every second late request is missing, so its history begins again each time. It must fail.
// fault=rows: the wiring's planted fault, the add-on's older rows (the world's, for the depth and not depth - 1). It must fail.
#define main LifetimeMain
#include "test/tw_helper_lifetime/tests.cpp"
#undef main

#include <DirectXPackedVector.h>
#include <execution>
#include <fstream>
#include <functional>
#include <iterator>
#include <numeric>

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
  const bool bed = HasWord(argc, argv, "bed=1");
  const bool by_nrd = HasWord(argc, argv, "route=nrd");
  const bool reconstructed = HasWord(argc, argv, "route=rr");
  const bool old_rows = HasWord(argc, argv, "fault=rows");
  const UINT width = (HasWord(argc, argv, "view=2560") ? 2560 : TEXTURE_WIDTH);
  const UINT height = width * 9 / 16;
  const bool blocks = HasWord(argc, argv, "fault=blocks");
  const bool bed_depths = HasWord(argc, argv, "fault=bed");
  const bool far_away = HasWord(argc, argv, "far=1");
  const bool turns = HasWord(argc, argv, "case=turns");
  const uint32_t places = (HasWord(argc, argv, "places=3") ? 3 : 1);
  const bool moving = turns || HasWord(argc, argv, "move=1");
  const bool ground_motion_only = HasWord(argc, argv, "fault=motion");
  const bool apart_start = HasWord(argc, argv, "start=apart");
  const bool idle = HasWord(argc, argv, "idle=1");
  const bool losing = HasWord(argc, argv, "fault=lost");
  const bool truth_first = bed || apart_start || idle;
  const Vector eye = {(far_away ? 1500.0 : 0.0), EYE_Y, (far_away ? -1200.0 : 0.0)};  // the first frame's
  // The helper's lock step: NRD's frame time 16.66 ms, else the clock of this test's frames sets SIGMA's history.
  if (truth_first || turns) SetEnvironmentVariableW(L"RENODX_TW_TEST_LOCKSTEP", L"1");

  Game game;
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, game.device.GetAddressOf(),
                                    nullptr, game.context.GetAddressOf()))
            && SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
            && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
        "the game's D3D11 device on the GPU");
  // With the guides under NRD and Ray Reconstruction, as the game's sets.
  const auto prepare = [&] {
    return Prepare(game.device.Get(), TEXTURE_WIDTH, TEXTURE_HEIGHT, by_nrd || reconstructed || turns, true, DXGI_FORMAT_UNKNOWN, turns, UPSCALER_DLSS,
                   FG_BACKEND_DLSS, 0u, false, {.late_light = true, .places = places});
  };
  Check(Reached([&] {
          return prepare() && std::atomic_ref(bridge.shared->ready).load(std::memory_order_acquire) != 0
                 && bridge.shared->ready != READY_WARMING;
        }),
        "the set published, the helper ready");
  Check(bridge.rt_late_tint.texture != nullptr, "the late textures, shared by D3D11");

  // The camera, 35 degrees down, along +z in the first frame.
  const double tan_y = std::tan(25.0 * 3.14159265358979 / 180.0);
  const double tan_x = tan_y * 16.0 / 9.0;
  const double depth_scale = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);  // depth = depth_scale x (1 - NEAR_PLANE / view depth)
  struct View {
    Vector eye = {};
    Vector right = {};
    Vector up = {};
    Vector forward = {};
    std::array<float, 16> from_eye = {};  // rt_positions_eye's rows: (ndc, depth - 1, 1) to (the place from the eye, 1) / view depth
    std::array<float, 16> view_projection = {};
    std::array<float, 16> late_rows = {};
  };
  const auto view_at = [&](uint32_t step) {
    const double pitch = 35.0 * 3.14159265358979 / 180.0;
    const double yaw = (moving ? step * 0.25 : 0.0) * 3.14159265358979 / 180.0;
    View view = {.eye = {eye[0] + (moving ? step * 0.06 : 0.0), eye[1], eye[2] + (moving ? step * 0.03 : 0.0)},
                 .right = {std::cos(yaw), 0.0, -std::sin(yaw)},
                 .up = {std::sin(pitch) * std::sin(yaw), std::cos(pitch), std::sin(pitch) * std::cos(yaw)},
                 .forward = {std::cos(pitch) * std::sin(yaw), -std::sin(pitch), std::cos(pitch) * std::cos(yaw)}};
    for (size_t axis = 0; axis < 3; ++axis) {
      view.from_eye[(axis * 4) + 0] = static_cast<float>(view.right[axis] * tan_x);
      view.from_eye[(axis * 4) + 1] = static_cast<float>(view.up[axis] * tan_y);
      view.from_eye[(axis * 4) + 3] = static_cast<float>(view.forward[axis]);
      view.view_projection[axis] = static_cast<float>(view.right[axis] / tan_x);
      view.view_projection[4 + axis] = static_cast<float>(view.up[axis] / tan_y);
      view.view_projection[8 + axis] = static_cast<float>(view.forward[axis] * depth_scale);
      view.view_projection[12 + axis] = static_cast<float>(view.forward[axis]);
    }
    view.from_eye[14] = static_cast<float>(-1.0 / (depth_scale * NEAR_PLANE));
    view.from_eye[15] = static_cast<float>(1.0 / FAR_PLANE);
    view.view_projection[3] = static_cast<float>(-Dot(view.right, view.eye) / tan_x);
    view.view_projection[7] = static_cast<float>(-Dot(view.up, view.eye) / tan_y);
    view.view_projection[11] = static_cast<float>((-Dot(view.forward, view.eye) - NEAR_PLANE) * depth_scale);
    view.view_projection[15] = static_cast<float>(-Dot(view.forward, view.eye));
    view.late_rows = view.from_eye;
    if (old_rows) {
      // (ndc, depth, 1) to the place in the world, as the add-on's inverse_view_projection was before the places came from the eye.
      view.late_rows[15] = static_cast<float>(1.0 / NEAR_PLANE);
      for (size_t axis = 0; axis < 3; ++axis) {
        view.late_rows[(axis * 4) + 2] = static_cast<float>(view.eye[axis] * view.from_eye[14]);
        view.late_rows[(axis * 4) + 3] = static_cast<float>(view.forward[axis] + (view.eye[axis] / NEAR_PLANE));
      }
    }
    return view;
  };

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
  // Pixels to where each surface was in the frame before: the ground's, the late surface's.
  using HalfMotion = std::array<DirectX::PackedVector::HALF, 2>;
  std::vector<HalfMotion> ground_motion(moving ? PIXELS : 0);
  std::vector<HalfMotion> late_motion(moving ? PIXELS : 0);
  std::vector<UINT> rows(height);
  std::iota(rows.begin(), rows.end(), 0u);
  View view;
  const auto fill = [&](ID3D11Texture2D* texture, const void* data, UINT row_bytes) { game.context->UpdateSubresource(texture, 0, nullptr, data, row_bytes, 0); };
  // One frame's surfaces into the shared textures, the ground at `ground_y`.
  const auto look = [&](uint32_t step, double ground_y) {
    view = view_at(step);
    const View before = view_at(step == 0 ? 0 : step - 1);
    std::for_each(std::execution::par, rows.begin(), rows.end(), [&](UINT y) {
      for (UINT x = 0; x < width; ++x) {
        const size_t pixel = (size_t{y} * TEXTURE_WIDTH) + x;
        const double ndc_x = ((x + 0.5) / width * 2.0) - 1.0;
        const double ndc_y = 1.0 - ((y + 0.5) / height * 2.0);
        Vector way = {};
        for (size_t axis = 0; axis < 3; ++axis) way[axis] = view.forward[axis] + (view.right[axis] * ndc_x * tan_x) + (view.up[axis] * ndc_y * tan_y);
        const auto depth_at = [&](double plane) {
          const double view_depth = (plane - EYE_Y) / way[1];
          return (way[1] < 0.0 && view_depth < FAR_PLANE) ? static_cast<float>(depth_scale * (1.0 - (NEAR_PLANE / view_depth))) : 0.f;
        };
        const auto motion_at = [&](double plane) {
          const double distance = (plane - EYE_Y) / way[1];
          Vector from_before = {};
          for (size_t axis = 0; axis < 3; ++axis) from_before[axis] = view.eye[axis] + (way[axis] * distance) - before.eye[axis];
          const double depth = Dot(before.forward, from_before);
          const double was_x = ((Dot(before.right, from_before) / (depth * tan_x)) + 1.0) * 0.5 * width;
          const double was_y = (1.0 - (Dot(before.up, from_before) / (depth * tan_y))) * 0.5 * height;
          return HalfMotion{DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(was_x - (x + 0.5))),
                            DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(was_y - (y + 0.5)))};
        };
        const float plate_depth = depth_at(PLATE_Y);
        const float ground_depth = depth_at(ground_y);
        positions[pixel] = {};
        if (ground_depth > 0.f) {
          // rt_positions_eye.cs_5_0.hlsl's sums.
          const std::array<float, 4> clip = {static_cast<float>(ndc_x), static_cast<float>(ndc_y), ground_depth - 1.f, 1.f};
          std::array<float, 4> along = {};
          for (size_t row = 0; row < 4; ++row) {
            for (size_t column = 0; column < 4; ++column) along[row] += view.from_eye[(row * 4) + column] * clip[column];
          }
          const std::array<float, 3> place = {along[0] / along[3], along[1] / along[3], along[2] / along[3]};
          positions[pixel] = {place[0], place[1], place[2], std::hypot(place[0], place[1], place[2])};
        }
        const double distance = (PLATE_Y - EYE_Y) / way[1];
        const double plate_x = way[0] * distance;
        const double plate_z = way[2] * distance;
        const bool covered = plate_depth > 0.f && (soft || (std::abs(plate_x) < 6.0 && plate_z > 2.0 && plate_z < 16.0));
        late_surface[pixel] = {};
        expected[pixel] = 2;
        if (covered) {
          late_surface[pixel] = {0, 32767, 0, 32767};
          late_depth[pixel] = (bed_depths ? depth_at(0.0) : plate_depth);
          expected[pixel] = shadowed(view.eye[0] + plate_x, PLATE_Y, view.eye[2] + plate_z) ? 0 : 1;
          const double bed_distance = (ground_y - EYE_Y) / way[1];
          bed_expected[pixel] = shadowed(view.eye[0] + (way[0] * bed_distance), ground_y, view.eye[2] + (way[2] * bed_distance)) ? 0 : 1;
        }
        if (moving) {
          ground_motion[pixel] = (ground_depth > 0.f ? motion_at(ground_y) : HalfMotion{});
          late_motion[pixel] = (covered ? motion_at(PLATE_Y) : ground_motion[pixel]);
        }
      }
    });
    fill(bridge.rt_positions.texture.Get(), positions.data(), TEXTURE_WIDTH * sizeof(positions[0]));
    fill(bridge.rt_late_depth.texture.Get(), late_depth.data(), TEXTURE_WIDTH * sizeof(late_depth[0]));
    fill(bridge.rt_late_surface.texture.Get(), late_surface.data(), TEXTURE_WIDTH * sizeof(late_surface[0]));
  };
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
  if (turns) quad(eye[0] - 8.0, eye[2] + 2.0, eye[0] + 8.0, eye[2] + 20.0, 0.5);  // something near the ground for its ambient occlusion
  if (blocks) quad(eye[0] - 8.0, eye[2] - 2.0, eye[0] + 8.0, eye[2] + 20.0, PLATE_Y);
  const D3D11_BOX corner_box = {.right = static_cast<UINT>(corners.size()), .bottom = 1, .back = 1};
  game.context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &corner_box, corners.data(), RT_TRANSFER_WIDTH * 16, 0);
  std::vector<RtCapture> captures;
  for (uint32_t first = 0; first < corners.size(); first += 6) captures.push_back({.key = 11 + first, .first_vertex = first, .vertex_count = 6, .flags = RT_DYNAMIC});
  const auto clear = [&](ID3D11Texture2D* texture, UINT pixel_bytes) {
    const std::vector<uint8_t> zeros(PIXELS * pixel_bytes);
    fill(texture, zeros.data(), TEXTURE_WIDTH * pixel_bytes);
  };

  // The bridge asks for the motion before each request, as it asks the add-on (WriteTraceMotion).
  static std::function<void()> write_motion;
  if (moving) {
    before_trace = [](ID3D11DeviceContext*) {
      write_motion();
      return true;
    };
  }
  uint32_t frame = 0;
  const auto trace = [&] {
    Check(prepare(), "the set");
    ++frame;
    write_motion = [&] { fill(bridge.motion.texture.Get(), ground_motion.data(), TEXTURE_WIDTH * sizeof(HalfMotion)); };
    return TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | RT_DETAILS | (reconstructed ? RT_RECONSTRUCTED : 0u) | (by_nrd ? RT_NRD : 0u),
                                           .sun_softness = (soft ? 1.f : 0.f), .frame = frame, .width = width, .height = height, .captures = captures,
                                           .view_projection = view.view_projection,
                                           .eye = {static_cast<float>(view.eye[0]), static_cast<float>(view.eye[1]), static_cast<float>(view.eye[2]), 1.f}});
  };
  const auto late = [&](uint32_t of_frame, UINT of_width) {
    clear(bridge.rt_late_tint.texture.Get(), 4);
    if (!ground_motion_only) {
      write_motion = [&] { fill(bridge.motion.texture.Get(), late_motion.data(), TEXTURE_WIDTH * sizeof(HalfMotion)); };
    }
    const bool answered = TraceLate(game.context.Get(), {.frame = of_frame, .size = {of_width, height}, .inverse_view_projection = view.late_rows});
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the late request");
    return answered;
  };
  if (turns) {
    using Places = std::vector<std::array<float, 4>>;
    const bool own_ground = HasWord(argc, argv, "fault=own_ground");
    const bool own_water = HasWord(argc, argv, "fault=own_water");
    Check(bridge.places_count == places, "the places' textures made");
    // Rough, facing up, under a chequered light.
    const auto half = [](float value) { return DirectX::PackedVector::XMConvertFloatToHalf(value); };
    fill(bridge.normals.texture.Get(), std::vector<std::array<DirectX::PackedVector::HALF, 4>>(PIXELS, {0, half(1.f), 0, half(0.4f)}).data(), TEXTURE_WIDTH * 8);
    fill(bridge.roughness.texture.Get(), std::vector<uint8_t>(PIXELS, 102).data(), TEXTURE_WIDTH);
    std::vector<uint32_t> light(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) light[pixel] = ((((pixel % TEXTURE_WIDTH) ^ (pixel / TEXTURE_WIDTH)) & 32) != 0 ? 0x781E03C0u : 0u);  // 1, 1, 1 or 0
    fill(bridge.rt_light.texture.Get(), light.data(), TEXTURE_WIDTH * sizeof(light[0]));
    clear(bridge.color.texture.Get(), 8);
    const auto eye_now = [&] { return std::array<float, 4>{static_cast<float>(view.eye[0]), static_cast<float>(view.eye[1]), static_cast<float>(view.eye[2]), 1.f}; };
    const auto trace_turn = [&] {
      return TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | RT_AMBIENT_OCCLUSION | RT_DETAILS, .frame = frame, .width = width, .height = height,
                                             .captures = captures, .view_projection = view.view_projection, .eye = eye_now()});
    };
    const auto bounce = [&] {
      return TraceBounce(game.context.Get(), {.frame = frame, .width = width, .height = height, .bounce_width = width / 2, .bounce_height = height / 2, .scale = 2,
                                              .view_projection = view.view_projection, .eye = eye_now(), .path_flags = RT_PATH_CACHE_FILL});
    };
    const auto reflect = [&] {
      return TraceReflections(game.context.Get(), {.frame = frame, .width = width, .height = height,
                                                   .flags = RT_REFLECTIONS | RT_SPECULAR_OCCLUSION | RT_REFLECTIONS_WATER_POSITIONS,
                                                   .view_projection = view.view_projection, .eye = eye_now(), .guides = true});
    };
    const auto finished = [&] {
      game.QueueTail();
      Check(game.TailReached(), "the game's GPU gets past the request");
    };
    size_t named_wrong = 0;
    // The last request's textures hold `positions` and `last` (empty: it names none).
    const auto named = [&](const char* request, uint32_t step, const Places& last) {
      if (places == 1) return;
      finished();
      const auto holds = [&](uint32_t texture, const Places& wanted) {
        if (texture >= places || wanted.empty()) return texture >= places && wanted.empty();
        return std::memcmp(ReadBack(game, bridge.rt_places[texture].texture.Get(), 16).data(), wanted.data(), PIXELS * 16) == 0;
      };
      const bool now_right = holds(bridge.shared->rt_places_now, positions);
      const bool last_right = holds(bridge.shared->rt_places_last, last);
      if (now_right && last_right) return;
      ++named_wrong;
      std::printf("  frame %u, %s: this frame's places %s, last frame's %s\n", step, request, (now_right ? "right" : "WRONG"), (last_right ? "right" : "WRONG"));
    };
    write_motion = [&] { fill(bridge.motion.texture.Get(), ground_motion.data(), TEXTURE_WIDTH * sizeof(HalfMotion)); };
    look(0, 0.0);
    frame = 1;
    Check(Reached(trace_turn) && Reached(bounce) && Reached(reflect), "every kind of request answered once");
    struct Picture {
      const char* name;
      ID3D11Texture2D* texture;
      UINT pixel_bytes;
      size_t others = 0;
    };
    std::array<Picture, 4> pictures = {{{"ambient", bridge.rt_ambient.texture.Get(), 1},
                                        {"bounce", bridge.rt_bounce.texture.Get(), 8},
                                        {"reflection", bridge.rt_reflection.texture.Get(), 8},
                                        {"specular", bridge.rt_specular.texture.Get(), 1}}};
    std::vector<size_t> hashes;
    Places last_ground;
    Places last_water;
    frame = 1000;  // no history from the requests before
    for (uint32_t step = 0; step < 6; ++step) {
      Check(prepare(), "the set");
      ++frame;
      TakePlaces(frame);
      look(step, 0.0);
      if (own_ground) {
        bridge.places_turn.trace_last = bridge.places_turn.now;
      }
      Check(trace_turn(), "the trace");
      named("the trace", step, last_ground);
      Check(bounce(), "the Light Bounce");
      named("the Light Bounce", step, last_ground);
      Places ground = positions;
      TakePlaces(frame, true, true);
      look(step, PLATE_Y);
      if (own_water) {
        bridge.places_turn.reflect_last = bridge.places_turn.now;
      }
      const bool lost = step == 3;
      if (!lost) {
        Check(reflect(), "the reflections");
        named("the reflections", step, last_water.empty() ? last_ground : last_water);
      }
      last_ground = std::move(ground);
      last_water = (lost ? Places{} : positions);
      finished();
      for (const Picture& picture : pictures) {
        const std::vector<uint8_t> bytes = ReadBack(game, picture.texture, picture.pixel_bytes);
        hashes.push_back(std::hash<std::string_view>{}({reinterpret_cast<const char*>(bytes.data()), bytes.size()}));
      }
    }
    Shutdown();
    CheckClosed();
    const std::streamsize hash_bytes = static_cast<std::streamsize>(hashes.size() * sizeof(hashes[0]));
    if (HasWord(argc, argv, "write=1")) {
      std::ofstream file("turns_pictures.bin", std::ios::binary);
      Check(static_cast<bool>(file.write(reinterpret_cast<const char*>(hashes.data()), hash_bytes)), "the copies' pictures kept");
    } else {
      std::vector<size_t> copies(hashes.size());
      std::ifstream file("turns_pictures.bin", std::ios::binary);
      Check(static_cast<bool>(file.read(reinterpret_cast<char*>(copies.data()), hash_bytes)), "the copies' pictures, by the row with write=1 before this one");
      for (size_t index = 0; index < hashes.size(); ++index) pictures[index % pictures.size()].others += (hashes[index] != copies[index] ? 1 : 0);
    }
    for (const Picture& picture : pictures) std::printf("  %s: %zu of 6 frames other than with the helper's copies\n", picture.name, picture.others);
    std::printf("  %zu requests named a wrong texture\n", named_wrong);
    if (own_ground || own_water) {
      const bool pictured = (own_ground ? pictures[0].others : pictures[2].others + pictures[3].others) != 0;
      Check(named_wrong == 0 || !pictured, "the planted fault, told by the textures and by the picture");
      std::printf("NOT SEEN: the planted fault, by the textures %s, by the picture %s\n", (named_wrong != 0 ? "told" : "not told"), (pictured ? "told" : "not told"));
      return 0;
    }
    Check(named_wrong == 0, "each request names this frame's places and last frame's");
    Check(std::ranges::all_of(pictures, [](const Picture& picture) { return picture.others == 0; }), "every picture is the one with the helper's copies");
    std::printf("PASS\n");
    return 0;
  }
  const uint32_t settling = (soft ? 32u : 4u);
  // From the first frame on: NRD turns its blur by each denoiser's own frame count, so the two compared start together.
  const auto settle = [&](double ground_y, bool with_late, uint32_t first_step = 0) {
    for (uint32_t step = first_step; step <= settling; ++step) {
      if (moving || step == first_step) look(step, ground_y);
      Check(step == first_step ? Reached(trace) : trace(), "a frame traced");
      const bool left_out = (apart_start && step == 0) || (losing && step % 2 != 0);
      if (with_late && !left_out) Check(late(frame, width), "the late request answered");
    }
  };
  std::vector<uint8_t> truth;
  if (truth_first) {
    settle(PLATE_Y, false, apart_start ? 1u : 0u);
    truth = ReadBack(game, bridge.rt_visibility.texture.Get(), 1);
    // The late surface's first frame is 256 after the truth's: the same points of the sun again (rt_sun.hlsli SUN_NOISE_FRAMES), and
    // every history starts anew.
    frame += 255 - settling;
  }
  const double ground_y = ((soft && !bed) ? PLATE_Y : 0.0);
  settle(ground_y, true);
  if (idle) {
    // More than the 600 it is kept, and the frames after them 3 x 256 from the ones before: the same points of the sun again.
    for (uint32_t unused = settling + 1; unused < 3 * 256; ++unused) Check(trace(), "a frame traced without a late request");
    settle(ground_y, true);
  }
  const std::vector<uint8_t> traced_ground = ReadBack(game, bridge.rt_visibility.texture.Get(), 1);
  const std::vector<uint8_t>& ground = (truth_first ? truth : traced_ground);
  const std::vector<uint8_t> visibility = ReadBack(game, bridge.rt_late_visibility.texture.Get(), 1);
  if (bed) {
    size_t apart = 0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      apart += static_cast<size_t>(expected[pixel] != 2 && std::abs(int{truth[pixel]} - int{traced_ground[pixel]}) > 64);
    }
    std::printf("  bed: its shadow and the late surface's apart on %zu pixels\n", apart);
    Check(apart > 100000, "the scene tells the bed from the late surface");
  }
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
  if (idle) {
    std::ifstream file("renodx-tw-dlaa64.log", std::ios::binary);
    const std::string log((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto times = [&](std::string_view line) {
      size_t count = 0;
      for (size_t at = log.find(line); at != std::string::npos; at = log.find(line, at + line.size())) ++count;
      return count;
    };
    const std::array<size_t, 5> lines = {times("NRD SIGMA (late light: water): "), times("An NRD denoiser released (unused for 600 frames)"),
                                         times("The late light's rays history released"), times("NRD SIGMA (late light: ropes): "),
                                         times(" ms (its pipelines kept)")};
    std::printf("  the water's denoiser made %zu, given back %zu; its rays given back %zu; the ropes' denoiser made %zu; %zu made with kept pipelines\n", lines[0], lines[1], lines[2],
                lines[3], lines[4]);
    Check(lines == std::array<size_t, 5>{2, 1, 1, 0, 3}, "the late light's memory goes 600 frames after its last request and comes back with the next");
  }
  std::printf("PASS\n");
  return 0;
}
