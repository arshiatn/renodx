// The late request (dlaa_bridge.hpp TraceLate, bridge v72; R-2409) against the real helper on the GPU: the sun's shadow on a
// surface drawn over the finished sun light, from that surface's own place. No game, no ReShade: tw_helper_lifetime's host.
// The scene: a lit ground at y 0, a solid plate at y 7 (above the camera, never in the picture), and the late surface at y 2, all
// in the shared textures (3840 x 2160) as the add-on writes them: the places by rt_positions.cs_5_0.hlsl's sums from a float depth.
//   case=hard  the late surface over a part of the ground. The bars (A1's H1, H12): >= 99.5 % of its shadowed pixels 0, >= 99.5 %
//              of its lit ones 1; the ground's own answer there wrong on >= 20 % of the shadowed; tint's alpha 1 on it and 0
//              elsewhere; another frame or another size: alpha 0 everywhere, and the fence answers.
//   inputs=start | exchange (case=hard with view=2560; R-2535): the shared inputs at the render size from the first frame, or by two
//              exchanges in two frames (3840 x 2160, 2880 x 1620, 2560 x 1440). Behind an exchange the places alone are written again: the
//              vertices, the sun and the late surface must have stayed. The bars of case=hard for both, and the same bytes in both (INPUTS;
//              run.ps1 compares them): from the third frame at a size on, the picture of a run at this size from the start.
//   case=soft  the same surface as the ground's own (its places) and as the late one, the sun 1 degree wide, 32 still frames. The bar
//              (H8): the two pictures within 4/255 on >= 99 % of the penumbra (NRD's SIGMA, with its history or, at Built-in, without one:
//              OP-066); under Ray Reconstruction, one ray and no filter, the same answer on >= 99.9 % of the surface.
//   Where the ground is not the late surface's truth in its own frames (bed, start, idle), the truth is made first: the same frames with
//              the ground at the late surface's own place and no late request. NRD turns its blur by the frame's number, one for all
//              denoisers (R-2917), and no turn comes back later: so the late surface's frames get the truth's own numbers again. Both are
//              at the same turn, with the same rays, and one bar holds for every row.
//   bed=1 (case=soft with route=nrd or builtin): the ground 2 m under the late surface, so a filter that read the bed's depths,
//              normals or rays shows. The bar: as above.
//   move=1 (with bed=1 route=nrd): the camera goes 6.7 cm and turns 0.25 degrees a frame, and the shared motion holds each surface's own
//              as the add-on writes it: the ground's for the trace, the late surface's before the late request (anti_aliasing.hpp
//              WriteLateGuides, WriteTraceMotion). The bar: as above.
//   depth=1 (with move=1; R-2381): the shared motion has four channels, its z how much further from the camera each surface was (dlaa_bridge.h
//              RT_SCENE_MOTION_DEPTH), NRD's 2.5D motion. The bar: as above. depth=untold: that z 3 m off and the bit off, which the helper then
//              does not read. The bar: as above.
//   start=apart (case=soft route=nrd): the late request begins one frame after the trace, as water that comes into view. The truth has
//              one frame fewer. The bar: as above.
//   idle=1 (case=soft route=nrd): 735 traces without a late request in between. The bar: the helper's log has the water's denoiser made
//              twice and given back once, the late rays given back once and no denoiser of the ropes, and its pipelines were never made again
//              (the sun's one denoiser makes them, both of the water take them); the shadow after it as above. A frame number that jumps
//              ahead by more than 120 counts as so many frames without the sun's denoiser: it goes too, and is made again.
//   colour=1 (case=soft bed=1 route=nrd; R-2935): the plate a red sheet of cloth at y 4.5, in the picture, for its colour is Ray
//              Reconstruction's albedo guide there. The light a channel, visibility x (1 - tint), within 4/255 of the truth's on >= 99 % of the
//              penumbra. A helper that finishes the late surfaces without their colour must fail.
// route=rr | nrd | builtin   view=2560 (the render size in the textures' corner; else 3840)   far=1 (1.5 km from the map's origin)
//              And the ground under the late surface keeps the sun that comes through it: >= 99.5 % of its own shadow and light right.
//   case=sigma steps=<letter><frames>,... (sigma.ps1 runs the rows and judges them): the camera still, the ground, water 2 m and ropes 4 m over it, both
//              late layers asked in every frame with nothing waited for between them. A step's letter: H hard shadows, B the soft sun of
//              Ray Tracing Denoiser at Built-in (SIGMA without history, OP-066), N at NRD, R under Ray Reconstruction. Each frame's textures
//              as hashes. guides=<up | slope | away>: G-buffer guides sent, their normal up, a slope's, turned from the sun. jitter=: how a
//              host hands its camera over (rt_core.hpp Camera), the rays' places as without. 1: the request's words name a jitter (the Total War
//              games' shared anti-aliasing); rows: the rows hold it, the words are 0 (every other host but R.U.S.E.); half: no jitter, but the rows
//              hold D3D9's half pixel, which the words take out (R.U.S.E.); half_drawn: that and a jitter. softness=<degrees> (else 1). dump=<file>: the last frame's ground, 8 bits a pixel.
//   case=turns the places' textures in turn (dlaa_bridge.hpp TakePlaces; PlacesTurn), the camera as with move=1: six frames of a trace with
//              ambient occlusion, a Light Bounce and reflections that start on a water 2 m over the ground (Softer), the fourth's never
//              sent. places=1 write=1: with the helper's copies, the pictures' hashes into turns_pictures.bin; places=1: again. places=3:
//              in turn. The bars: each request names the texture with this frame's places and the one with last frame's (the water's
//              after a sent water, else the ground's), to the byte; every ambient, bounce, reflection and occlusion is the copies'.
//              fault=own_ground, fault=own_water: the trace, the reflections name this frame's as last frame's. They must fail, by the
//              textures and by the picture (a picture that does not tell: exit 0).
//              nrd=1 (R-2381): the ambient occlusion, the sun and a path traced Light Bounce of half the size under a sky brighter on one side, by
//              NVIDIA's denoiser, whose motion and its z go through the helper's own shaders (rt_nrd_front.hlsl). write=1 first, the motion in two
//              channels. depth=untold: four, a z 3 m off, the bit off: the pictures but the bounce to the byte the same. The bars, on the sixth
//              frame's ambient and bounce (the mean difference beside the mean): nothing moves by itself, so the right z is the camera's own change
//              to half a float's rounding: at most 0.1 % from it, told, not told or once more. fault=depth: that z 3 m off, at least 1 % in each
//              of them and more than 10 % in the bounce. It must fail. The sixth frame's sky and sun are twice as bright: a kept history still shows
//              the light before, a lost one the new light. (Under one light a picture without its history was 1.96 % away, only noisier.)
//              nrd=1 pair=1 (R-2381): the unified path tracing in place of the ambient occlusion and that bounce: ReSTIR PT's light at the render
//              size by the one denoiser that torches and paths share (rt_d3d12.hpp RunPair), under a sky brighter on one side. No reflections.
//              Every row but write=1 is held against that one's bounce, by the bars above.
//              The helper's log says "NRD pair at frame". A helper that keeps the z from the pair must not see fault=depth.
// fault=blocks: the late surface stands in the ray tracing structure as a solid. It must fail (the bed's sun is gone).
// fault=bed (bed=1): the late depth is the bed's. It must fail.
// fault=motion (move=1): the late request finds the ground's motion. It must fail.
// fault=depth (depth=1): the late surface's z 3 m off. It must fail.
// fault=turn (bed=1 route=nrd or builtin): the late surface's frames are numbered 256 after the truth's: the same rays, other turns of NRD's blur. It must fail.
// fault=idle (idle=1): 467 traces in between, too few for the memory to go. It must fail.
// fault=lost (start=apart): every second late request is missing, so its history begins again each time. It must fail.
// fault=rows: the wiring's planted fault, the add-on's older rows (the world's, for the depth and not depth - 1). It must fail.
#define main LifetimeMain
#include "test/tw_helper_lifetime/tests.cpp"
#undef main
#include "test/tw_helper_log.hpp"

#include <DirectXPackedVector.h>
#include <execution>
#include <fstream>
#include <functional>
#include <iterator>
#include <numeric>
#include <sstream>

namespace {

constexpr UINT TEXTURE_WIDTH = 3840;
constexpr UINT TEXTURE_HEIGHT = 2160;
constexpr double NEAR_PLANE = 0.5;
constexpr double FAR_PLANE = 5000.0;
constexpr double PLATE_Y = 2.0;
constexpr double ROPES_Y = 4.0;
constexpr double CASTER_Y = 7.0;
constexpr double EYE_Y = 6.0;

using Vector = std::array<double, 3>;
double Dot(const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

bool HasWord(int argc, char** argv, std::string_view word) {
  return std::any_of(argv + 1, argv + argc, [&](const char* argument) { return argument == word; });
}

// What stands behind `name` ("steps=") in its argument; none: empty.
std::string_view ValueOf(int argc, char** argv, std::string_view name) {
  const auto found = std::find_if(argv + 1, argv + argc, [&](const char* argument) { return std::string_view(argument).starts_with(name); });
  return (found == argv + argc) ? std::string_view() : std::string_view(*found).substr(name.size());
}

// `use(row, its bytes, how many)` for each row of the texture.
template <typename Use>
void ForRows(const Game& game, ID3D11Texture2D* texture, UINT pixel_bytes, const Use& use) {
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
  for (UINT row = 0; row < desc.Height; ++row) {
    use(row, static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), size_t{desc.Width} * pixel_bytes);
  }
  game.context->Unmap(staging.Get(), 0);
}

// Rows of TEXTURE_WIDTH, TEXTURE_HEIGHT of them, whatever the texture's size: 0 beyond it.
std::vector<uint8_t> ReadBack(const Game& game, ID3D11Texture2D* texture, UINT pixel_bytes) {
  std::vector<uint8_t> bytes(size_t{TEXTURE_WIDTH} * TEXTURE_HEIGHT * pixel_bytes);
  ForRows(game, texture, pixel_bytes, [&](UINT row, const uint8_t* from, size_t count) { std::memcpy(bytes.data() + (size_t{row} * TEXTURE_WIDTH * pixel_bytes), from, count); });
  return bytes;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace bridge_api;
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a failed check ends the process
  Check(tw_test::PutHelperLogAway(END_LIMIT), "the last run's helper let go of the log");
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
  const std::string_view depth_word = ValueOf(argc, argv, "depth=");
  const bool four_channels = !depth_word.empty();
  static bool depth_told = false;
  depth_told = depth_word == "1";
  const bool depth_off = HasWord(argc, argv, "fault=depth");
  const bool apart_start = HasWord(argc, argv, "start=apart");
  const bool idle = HasWord(argc, argv, "idle=1");
  const uint32_t idle_end = (HasWord(argc, argv, "fault=idle") ? 500 : 3 * 256);
  const bool losing = HasWord(argc, argv, "fault=lost");
  const bool turned = HasWord(argc, argv, "fault=turn");
  const bool truth_first = bed || apart_start || idle;
  const std::string_view steps = ValueOf(argc, argv, "steps=");  // case=sigma
  const std::string_view guides = ValueOf(argc, argv, "guides=");
  const bool coloured = HasWord(argc, argv, "colour=1");
  const Vector eye = {(far_away ? 1500.0 : 0.0), EYE_Y, (far_away ? -1200.0 : 0.0)};  // the first frame's
  // The helper's lock step: NRD's frame time 16.66 ms, else the clock of this test's frames sets SIGMA's history.
  if (truth_first || turns || !steps.empty()) SetEnvironmentVariableW(L"RENODX_TW_TEST_LOCKSTEP", L"1");

  Game game;
  // The shared inputs' size, as the add-on hands it over.
  const std::string_view inputs_word = ValueOf(argc, argv, "inputs=");
  std::array<UINT, 2> inputs = {TEXTURE_WIDTH, TEXTURE_HEIGHT};
  if (inputs_word == "start") {
    inputs = {width, height};
  }
  // With the guides under NRD and Ray Reconstruction, as the game's sets; with FSR as the upscaler, which is made at its first request: none comes here.
  // DLSS's set would have the helper make Ray Reconstruction's device and NVIDIA's runtime first: 1.2 GB of the card and most of a short row's time.
  const auto prepare = [&] {
    return Prepare(game.device.Get(), TEXTURE_WIDTH, TEXTURE_HEIGHT, by_nrd || reconstructed || turns || !guides.empty(), true, DXGI_FORMAT_UNKNOWN, turns,
                   UPSCALER_FSR, FG_BACKEND_DLSS, 0u, false, {.input_size = inputs, .motion_depth = four_channels, .late_light = true, .places = places});
  };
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
  // The solid plate, its shadow on the late surface 6 m wide and 7 m long, in the middle of the picture. The cloth: its colour is taken
  // where the picture shows it (rt_sun.hlsli ThinColour), so all of it is in view, and nothing of its shadow lies behind it.
  const double caster_y = coloured ? 4.5 : CASTER_Y;
  const std::array<double, 2> slope = {sun[0] / sun[1], sun[2] / sun[1]};
  const std::array<double, 4> caster = coloured ? std::array{eye[0] - 2.0, eye[2] + 3.5, eye[0] + 2.0, eye[2] + 7.5} : std::array{eye[0] - 3.0 + (slope[0] * (CASTER_Y - PLATE_Y)), eye[2] + 4.0 + (slope[1] * (CASTER_Y - PLATE_Y)),
                                        eye[0] + 3.0 + (slope[0] * (CASTER_Y - PLATE_Y)), eye[2] + 11.0 + (slope[1] * (CASTER_Y - PLATE_Y))};
  const auto shadowed = [&](double x, double y, double z) {
    const double at_x = x + (slope[0] * (caster_y - y));
    const double at_z = z + (slope[1] * (caster_y - y));
    return at_x > caster[0] && at_x < caster[2] && at_z > caster[1] && at_z < caster[3];
  };

  // The textures' whole size: beyond the view a wrong surface, which nothing may read.
  constexpr size_t PIXELS = size_t{TEXTURE_WIDTH} * TEXTURE_HEIGHT;
  std::vector<std::array<float, 4>> positions(PIXELS);
  std::vector<float> late_depth(PIXELS, 0.5f);
  std::vector<std::array<int16_t, 4>> late_surface(PIXELS, {0, 32767, 0, 32767});
  // case=sigma's ropes: a strip each half metre, 2 cm wide.
  std::vector<float> rope_depth(steps.empty() ? 0 : PIXELS, 0.5f);
  std::vector<std::array<int16_t, 4>> rope_surface(steps.empty() ? 0 : PIXELS);
  std::vector<uint8_t> expected(PIXELS, 2);  // on the late surface: 0 shadowed, 1 lit
  std::vector<uint8_t> bed_expected(PIXELS, 2);  // on the ground under it
  // Pixels to where each surface was in the frame before: the ground's, the late surface's.
  using HalfMotion = std::array<DirectX::PackedVector::HALF, 2>;
  std::vector<HalfMotion> ground_motion(moving ? PIXELS : 0);
  std::vector<HalfMotion> late_motion(moving ? PIXELS : 0);
  std::vector<float> ground_further(four_channels ? PIXELS : 0);
  std::vector<float> late_further(four_channels ? PIXELS : 0);
  std::vector<UINT> rows(height);
  std::iota(rows.begin(), rows.end(), 0u);
  View view;
  const auto fill = [&](ID3D11Texture2D* texture, const void* data, UINT row_bytes) { game.context->UpdateSubresource(texture, 0, nullptr, data, row_bytes, 0); };
  // One frame's surfaces, the ground at `ground_y`; those of the last call stay as they are.
  std::pair<uint32_t, double> made = {UINT32_MAX, 0.0};
  const auto make = [&](uint32_t step, double ground_y) {
    if (const std::pair<uint32_t, double> asked = {moving ? step : 0u, ground_y}; std::exchange(made, asked) == asked) return;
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
        const auto motion_at = [&](double plane, float* further) {
          const double distance = (plane - EYE_Y) / way[1];
          Vector from_before = {};
          for (size_t axis = 0; axis < 3; ++axis) from_before[axis] = view.eye[axis] + (way[axis] * distance) - before.eye[axis];
          const double depth = Dot(before.forward, from_before);
          if (further != nullptr) *further = static_cast<float>(depth - distance);
          const double was_x = ((Dot(before.right, from_before) / (depth * tan_x)) + 1.0) * 0.5 * width;
          const double was_y = (1.0 - (Dot(before.up, from_before) / (depth * tan_y))) * 0.5 * height;
          return HalfMotion{DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(was_x - (x + 0.5))),
                            DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(was_y - (y + 0.5)))};
        };
        const double cloth_distance = (caster_y - EYE_Y) / way[1];
        const double cloth_x = view.eye[0] + (way[0] * cloth_distance);
        const double cloth_z = view.eye[2] + (way[2] * cloth_distance);
        const bool cloth = coloured && way[1] < 0.0 && cloth_x > caster[0] && cloth_x < caster[2] && cloth_z > caster[1] && cloth_z < caster[3];
        const float plate_depth = cloth ? 0.f : depth_at(PLATE_Y);
        const float ground_depth = depth_at(cloth ? caster_y : ground_y);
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
        if (!steps.empty()) {
          const double rope_distance = (ROPES_Y - EYE_Y) / way[1];
          const double rope_x = way[0] * rope_distance;
          if (depth_at(ROPES_Y) > 0.f && way[2] * rope_distance < 16.0 && (rope_x * 2.0) - std::floor(rope_x * 2.0) < 0.04) {
            rope_depth[pixel] = depth_at(ROPES_Y);
            rope_surface[pixel] = {0, 32767, 0, 32767};
          }
        }
        if (moving) {
          ground_motion[pixel] = (ground_depth > 0.f ? motion_at(ground_y, (four_channels ? &ground_further[pixel] : nullptr)) : HalfMotion{});
          if (four_channels) late_further[pixel] = ground_further[pixel];
          late_motion[pixel] = (covered ? motion_at(PLATE_Y, (four_channels ? &late_further[pixel] : nullptr)) : ground_motion[pixel]);
        }
      }
    });
  };
  // Into the shared textures.
  const auto look = [&](uint32_t step, double ground_y) {
    make(step, ground_y);
    fill(bridge.rt_positions.texture.Get(), positions.data(), TEXTURE_WIDTH * sizeof(positions[0]));
    fill(bridge.rt_late_depth.texture.Get(), late_depth.data(), TEXTURE_WIDTH * sizeof(late_depth[0]));
    fill(bridge.rt_late_surface.texture.Get(), late_surface.data(), TEXTURE_WIDTH * sizeof(late_surface[0]));
  };
  // The ground under the late surface, and the first frame's: a truth made first has it at the late surface's own place.
  const double bed_y = ((soft && !bed) ? PLATE_Y : 0.0);
  make(0, truth_first ? PLATE_Y : bed_y);
  const std::vector<uint8_t> zeros(PIXELS * 8);
  std::string words;
  for (int word = 1; word < argc; ++word) words += std::format("{}{}", (word == 1 ? "" : " "), argv[word]);
  const auto [video_gb, ram_gb] = (turns ? std::pair{5.5, 4.5} : (by_nrd ? std::pair{4.5, 3.5} : std::pair{4.0, 3.0}));
  TakeCard(words.c_str(), video_gb, ram_gb);
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, game.device.GetAddressOf(),
                                    nullptr, game.context.GetAddressOf()))
            && SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
            && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
        "the game's D3D11 device on the GPU");
  prepare();
  Check(Reached([&] {
          return prepare() && std::atomic_ref(bridge.shared->ready).load(std::memory_order_acquire) != 0
                 && bridge.shared->ready != READY_WARMING;
        }, bridge.process),
        "the set published, the helper ready");
  Check(bridge.rt_late_tint.texture != nullptr, "the late textures, shared by D3D11");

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
  quad(caster[0], caster[1], caster[2], caster[3], caster_y);
  if (turns) quad(eye[0] - 8.0, eye[2] + 2.0, eye[0] + 8.0, eye[2] + 20.0, 0.5);  // something near the ground for its ambient occlusion
  if (blocks) quad(eye[0] - 8.0, eye[2] - 2.0, eye[0] + 8.0, eye[2] + 20.0, PLATE_Y);
  const D3D11_BOX corner_box = {.right = static_cast<UINT>(corners.size()), .bottom = 1, .back = 1};
  game.context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &corner_box, corners.data(), RT_TRANSFER_WIDTH * 16, 0);
  std::vector<RtCapture> captures;
  // The ground is terrain: a part's triangle over 200 m is garbage to the helper (rt_scene_data.hlsli MAX_PART) and left out.
  for (uint32_t first = 0; first < corners.size(); first += 6) {
    captures.push_back({.key = 11 + first, .first_vertex = first, .vertex_count = 6, .flags = RT_DYNAMIC | (first == 0 ? RT_TERRAIN : 0u) | ((coloured && first == 6) ? RT_THIN : 0u)});
  }
  const auto clear = [&](ID3D11Texture2D* texture, UINT pixel_bytes) { fill(texture, zeros.data(), TEXTURE_WIDTH * pixel_bytes); };
  // Nothing of this program is on the card any more.
  const auto leave_card = [&] {
    Shutdown();
    CheckClosed();
    game.context->ClearState();
    game.context->Flush();
    game = {};
    FreeCard();
  };

  if (coloured) {
    Check(bridge.diffuse_albedo.texture != nullptr && bridge.rt_tint.texture != nullptr, "the guides' and the colour's textures");
    constexpr std::array<float, 4> RED = {1.f, 0.25f, 0.1f, 1.f};
    game.context->ClearUnorderedAccessViewFloat(bridge.diffuse_albedo.uav.Get(), RED.data());
    bridge.shared->rt_guides = 1u;  // "written this frame": the last bounce or reflections request's word (dlaa_bridge.h)
  }

  // The bridge asks for the motion before each request, as it asks the add-on (WriteTraceMotion).
  static std::function<void()> write_motion;
  if (moving) {
    before_trace = [](ID3D11DeviceContext*) {
      write_motion();
      return RT_SCENE_TRACE_MOTION | (depth_told ? RT_SCENE_MOTION_DEPTH : 0u);
    };
  }
  // The shared motion: `motion`, and `further` as its third channel, `off` metres wrong.
  const auto share_motion = [&](const std::vector<HalfMotion>& motion, const std::vector<float>& further, float off) {
    if (!four_channels) return fill(bridge.motion.texture.Get(), motion.data(), TEXTURE_WIDTH * sizeof(HalfMotion));
    D3D11_TEXTURE2D_DESC desc = {};
    bridge.motion.texture->GetDesc(&desc);
    Check(desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT, "the shared motion's four channels");
    std::vector<std::pair<HalfMotion, std::array<DirectX::PackedVector::HALF, 2>>> texels(PIXELS);
    std::for_each(std::execution::par, rows.begin(), rows.end(), [&](UINT y) {
      for (size_t pixel = size_t{y} * TEXTURE_WIDTH; pixel < (size_t{y} * TEXTURE_WIDTH) + width; ++pixel) {
        texels[pixel] = {motion[pixel], {DirectX::PackedVector::XMConvertFloatToHalf(further[pixel] + off), 0}};
      }
    });
    fill(bridge.motion.texture.Get(), texels.data(), TEXTURE_WIDTH * sizeof(texels[0]));
  };
  const float untold_off = (depth_word == "untold" ? 3.f : 0.f);
  uint32_t frame = (apart_start ? 1 : 0);  // apart: the late surface's first frame has the number before the truth's first
  // What the trace asks for; case=sigma changes it from step to step.
  uint32_t route = (reconstructed ? RT_RECONSTRUCTED : 0u) | (by_nrd ? RT_NRD : 0u);
  float softness = (soft ? 1.f : 0.f);
  std::array<float, 2> jitter = {};
  const auto trace = [&] {
    const uint32_t sets = bridge.sets;
    Check(prepare(), "the set");
    if (bridge.sets != sets) {
      fill(bridge.rt_positions.texture.Get(), positions.data(), TEXTURE_WIDTH * sizeof(positions[0]));
    }
    ++frame;
    write_motion = [&] { share_motion(ground_motion, ground_further, untold_off); };
    if (TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | RT_DETAILS | (coloured ? RT_LEAF_LIGHT | RT_COLOURED_SHADOWS : 0u) | route, .sun_softness = softness, .frame = frame, .width = width, .height = height, .captures = captures,
                                        .view_projection = view.view_projection, .jitter = jitter,
                                        .eye = {static_cast<float>(view.eye[0]), static_cast<float>(view.eye[1]), static_cast<float>(view.eye[2]), 1.f},
                                        .scene_flags = (guides.empty() ? 0u : RT_SCENE_AO_GUIDES)})) {
      return true;
    }
    --frame;  // asked again under the same number until the first answer: the noise of every run's frames is the same
    return false;
  };
  const auto late = [&](uint32_t of_frame, UINT of_width) {
    clear(bridge.rt_late_tint.texture.Get(), 4);
    if (!ground_motion_only) {
      write_motion = [&] { share_motion(late_motion, late_further, (depth_off ? 3.f : untold_off)); };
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
    const bool denoised = HasWord(argc, argv, "nrd=1");
    const bool pair = HasWord(argc, argv, "pair=1");
    Check(bridge.places_count == places, "the places' textures made");
    // Rough, facing up, under a chequered light.
    const auto half = [](float value) { return DirectX::PackedVector::XMConvertFloatToHalf(value); };
    fill(bridge.normals.texture.Get(), std::vector<std::array<DirectX::PackedVector::HALF, 4>>(PIXELS, {0, half(1.f), 0, half(0.4f)}).data(), TEXTURE_WIDTH * 8);
    fill(bridge.roughness.texture.Get(), std::vector<uint8_t>(PIXELS, 102).data(), TEXTURE_WIDTH);
    std::vector<uint32_t> light(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) light[pixel] = ((((pixel % TEXTURE_WIDTH) ^ (pixel / TEXTURE_WIDTH)) & 32) != 0 ? 0x781E03C0u : 0u);  // 1, 1, 1 or 0
    fill(bridge.rt_light.texture.Get(), light.data(), TEXTURE_WIDTH * sizeof(light[0]));
    clear(bridge.color.texture.Get(), 8);
    if (denoised) {
      constexpr std::array<float, 4> GREY = {0.5f, 0.5f, 0.5f, 1.f};
      constexpr std::array<float, 4> DULL = {0.04f, 0.04f, 0.04f, 1.f};
      game.context->ClearUnorderedAccessViewFloat(bridge.diffuse_albedo.uav.Get(), GREY.data());
      game.context->ClearUnorderedAccessViewFloat(bridge.specular_albedo.uav.Get(), DULL.data());
      sun_texels[2] = {1.f, 1.f, 1.f, 1.f};  // the sun's light, the lamps' scale
      std::fill_n(sun_texels.begin() + 3, 6, std::array{0.1f, 0.1f, 0.1f, 1.f});  // the sky from +x, -x, +y, -y, +z, -z
      sun_texels[3] = {4.f, 4.f, 4.f, 1.f};
      fill(bridge.rt_sun.texture.Get(), sun_texels.data(), sizeof(sun_texels));
    }
    const auto eye_now = [&] { return std::array<float, 4>{static_cast<float>(view.eye[0]), static_cast<float>(view.eye[1]), static_cast<float>(view.eye[2]), 1.f}; };
    uint32_t cut = 0;
    const auto trace_turn = [&] {
      return TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | (pair ? 0u : RT_AMBIENT_OCCLUSION) | RT_DETAILS | (denoised ? RT_NRD : 0u), .sun_softness = (denoised ? 1.f : 0.f), .frame = frame, .width = width, .height = height,
                                             .captures = captures, .view_projection = view.view_projection, .eye = eye_now(),
                                             .di_flags = (pair ? RT_DI_UNIFIED | RT_DI_UNIFIED_EXPECTED : 0u) | cut});
    };
    const auto bounce = [&] {
      const uint32_t scale = (pair ? 1u : 2u);
      return TraceBounce(game.context.Get(), {.frame = frame, .width = width, .height = height, .bounce_width = width / scale, .bounce_height = height / scale, .scale = scale,
                                              .view_projection = view.view_projection, .eye = eye_now(),
                                              .path_flags = (denoised ? RT_PATH_TRACING | RT_PATH_AMBIENT | RT_PATH_SUN_LIGHT | RT_PATH_KEPT_CUBE | RT_PATH_NRD : RT_PATH_CACHE_FILL),
                                              .guides = denoised, .restir_flags = (pair ? RT_RESTIR_UNIFIED : 0u)});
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
        bool same = true;
        ForRows(game, bridge.rt_places[texture].texture.Get(), 16, [&](UINT row, const uint8_t* bytes, size_t count) {
          same = same && std::memcmp(bytes, wanted.data() + (size_t{row} * TEXTURE_WIDTH), count) == 0;
        });
        return same;
      };
      const bool now_right = holds(bridge.shared->rt_places_now, positions);
      const bool last_right = holds(bridge.shared->rt_places_last, last);
      if (now_right && last_right) return;
      ++named_wrong;
      std::printf("  frame %u, %s: this frame's places %s, last frame's %s\n", step, request, (now_right ? "right" : "WRONG"), (last_right ? "right" : "WRONG"));
    };
    write_motion = [&] { share_motion(ground_motion, ground_further, (depth_off ? 3.f : untold_off)); };
    look(0, 0.0);
    frame = 1;
    if (pair) {
      // Its pipelines are made beside the frames, which go on meanwhile.
      Check(Reached([&] {
              ++frame;
              return trace_turn() && bounce() && (bridge.shared->rt_di_ok & RT_DI_OK_UNIFIED_PATHS) != 0;
            }, bridge.process),
            "ReSTIR PT runs");
    } else {
      Check(Reached(trace_turn, bridge.process) && Reached(bounce, bridge.process) && Reached(reflect, bridge.process), "every kind of request answered once");
    }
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
    std::array<std::vector<float>, 2> shown;  // with nrd=1, of the last frame's ambient and bounce every 7th pixel
    Places last_ground;
    Places last_water;
    frame = (pair ? 1000000 : 1000);  // no history from the requests before, and never a number before theirs
    for (uint32_t step = 0; step < 6; ++step) {
      Check(prepare(), "the set");
      ++frame;
      TakePlaces(frame);
      look(step, 0.0);
      if (own_ground) {
        bridge.places_turn.trace_last = bridge.places_turn.now;
      }
      cut = ((pair && step == 0) ? RT_DI_RESET : 0u);  // how many frames the pipelines took leaves nothing behind
      if (denoised && step == 5) {
        for (size_t texel = 2; texel < 9; ++texel) {
          for (size_t channel = 0; channel < 3; ++channel) sun_texels[texel][channel] *= 2.f;
        }
        fill(bridge.rt_sun.texture.Get(), sun_texels.data(), sizeof(sun_texels));
      }
      Check(trace_turn(), "the trace");
      named("the trace", step, last_ground);
      Check(bounce(), "the Light Bounce");
      named("the Light Bounce", step, last_ground);
      Check(!pair || (bridge.shared->rt_di_ok & RT_DI_OK_UNIFIED_PATHS) != 0, "ReSTIR PT ran in this frame");
      Places ground = positions;
      TakePlaces(frame, true, true);
      look(step, PLATE_Y);
      if (own_water) {
        bridge.places_turn.reflect_last = bridge.places_turn.now;
      }
      const bool lost = pair || step == 3;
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
        const auto kind = static_cast<size_t>(std::addressof(picture) - pictures.data());
        if (!denoised || step != 5 || kind >= shown.size() || (pair && kind == 0)) continue;
        for (size_t pixel = 0; pixel < PIXELS; pixel += 7) {
          DirectX::PackedVector::HALF red = 0;
          std::memcpy(&red, &bytes[pixel * picture.pixel_bytes], std::min<size_t>(picture.pixel_bytes, sizeof(red)));
          shown[kind].push_back(picture.pixel_bytes == 1 ? static_cast<float>(red) : DirectX::PackedVector::XMConvertHalfToFloat(red));
        }
      }
    }
    leave_card();
    const std::streamsize hash_bytes = static_cast<std::streamsize>(hashes.size() * sizeof(hashes[0]));
    const char* const kept = (pair ? "turns_pictures_pair.bin" : denoised ? "turns_pictures_nrd.bin" : "turns_pictures.bin");
    if (HasWord(argc, argv, "write=1")) {
      std::ofstream file(kept, std::ios::binary);
      file.write(reinterpret_cast<const char*>(hashes.data()), hash_bytes);
      for (const auto& picture : shown) file.write(reinterpret_cast<const char*>(picture.data()), static_cast<std::streamsize>(picture.size() * sizeof(float)));
      Check(static_cast<bool>(file), "the copies' pictures kept");
    } else {
      std::vector<size_t> copies(hashes.size());
      std::ifstream file(kept, std::ios::binary);
      Check(static_cast<bool>(file.read(reinterpret_cast<char*>(copies.data()), hash_bytes)), "the copies' pictures, by the row with write=1 before this one");
      for (size_t index = 0; index < hashes.size(); ++index) pictures[index % pictures.size()].others += (hashes[index] != copies[index] ? 1 : 0);
      if (denoised) {
        std::array<double, 2> away = {};
        const size_t first = (pair ? 1 : 0);
        for (size_t kind = first; kind < shown.size(); ++kind) {
          std::vector<float> flat(shown[kind].size());
          Check(static_cast<bool>(file.read(reinterpret_cast<char*>(flat.data()), static_cast<std::streamsize>(flat.size() * sizeof(float)))), "the flat motion's pictures");
          double difference = 0.0;
          double mean = 0.0;
          for (size_t at = 0; at < flat.size(); ++at) {
            difference += std::abs(double{shown[kind][at]} - double{flat[at]});
            mean += flat[at];
          }
          Check(mean > 0.0, "a picture that is not black");
          away[kind] = difference / mean;
        }
        std::printf("  the view depth's change %s: the ambient occlusion %.3f %%, the bounce %.3f %% from the camera's own\n", (depth_told ? "told" : "not told"), 100.0 * away[0], 100.0 * away[1]);
        if (depth_off) {
          Check(*std::min_element(away.begin() + first, away.end()) < 0.01 || away[1] <= 0.1, "a z 3 m off, told by every picture");
          std::printf("NOT SEEN: a z 3 m off\n");
          return 0;
        }
        Check(std::ranges::max(away) <= 0.001, "NRD keeps its history by the motion's z");
        if (depth_told || pair) {
          std::printf("PASS\n");
          return 0;
        }
        pictures[1].others = 0;  // the paths' light: judged above, not to the byte
      }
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
  // From the first frame on: the two compared start together, so their histories are as long as each other's.
  const auto settle = [&](double ground_y, bool with_late, uint32_t first_step = 0) {
    for (uint32_t step = first_step; step <= settling; ++step) {
      if (moving || step == first_step) look(step, ground_y);
      if (inputs_word == "exchange" && step == 1) {
        inputs = {2880, 1620};
      } else if (inputs_word == "exchange" && step == 2) {
        inputs = {width, height};
      }
      Check(step == first_step ? Reached(trace, bridge.process) : trace(), "a frame traced");
      const bool left_out = (apart_start && step == 0) || (losing && step % 2 != 0);
      if (with_late && !left_out) Check(late(frame, width), "the late request answered");
      // The first trace is asked for until it answers: the two rows' frame numbers start together behind it.
      if (!inputs_word.empty() && step == first_step) {
        frame = 1023;
      }
    }
  };
  // FNV-1a over 8 bytes at a time.
  const auto hash_of = [](const std::vector<uint8_t>& bytes) {
    uint64_t hash = 14695981039346656037ull;
    for (size_t at = 0; at < bytes.size(); at += sizeof(uint64_t)) {
      uint64_t word = 0;
      std::memcpy(&word, bytes.data() + at, sizeof(word));
      hash = (hash ^ word) * 1099511628211ull;
      hash ^= hash >> 32;
    }
    return static_cast<unsigned long long>(hash);
  };
  if (!steps.empty()) {
    look(0, 0.0);
    if (!guides.empty()) {
      const std::array<float, 3> normal = (guides == "up") ? std::array{0.f, 1.f, 0.f} : ((guides == "slope") ? std::array{0.8f, 0.6f, 0.f} : std::array{-0.8f, 0.f, 0.6f});
      const std::array<DirectX::PackedVector::HALF, 4> texel = {DirectX::PackedVector::XMConvertFloatToHalf(normal[0]), DirectX::PackedVector::XMConvertFloatToHalf(normal[1]),
                                                                DirectX::PackedVector::XMConvertFloatToHalf(normal[2]), 0};
      fill(bridge.normals.texture.Get(), std::vector(PIXELS, texel).data(), TEXTURE_WIDTH * sizeof(texel));
    }
    // The scene made by hard shadows, so that no denoiser stands yet; then the frame numbers every row shares.
    Check(Reached(trace, bridge.process), "a frame traced");
    for (uint32_t warm = 0; warm < settling; ++warm) Check(trace(), "a frame traced");
    frame = 1023;
    // The ground's, the water's and the ropes' textures of a frame, copied on the card behind each request.
    std::array<std::array<ComPtr<ID3D11Texture2D>, 2>, 3> copies;
    for (auto& [visibility, tint] : copies) {
      for (const auto& [source, copy] : {std::pair{bridge.rt_visibility.texture.Get(), std::addressof(visibility)}, {bridge.rt_tint.texture.Get(), std::addressof(tint)}}) {
        D3D11_TEXTURE2D_DESC desc = {};
        source->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Check(SUCCEEDED(game.device->CreateTexture2D(&desc, nullptr, copy->GetAddressOf())), "a texture to read back");
      }
    }
    const std::vector<uint8_t> no_tint(PIXELS * 4);
    const std::string_view softness_word = ValueOf(argc, argv, "softness=");
    const float asked_softness = softness_word.empty() ? 1.f : static_cast<float>(std::atof(std::string(softness_word).c_str()));
    const std::string_view hand_over = ValueOf(argc, argv, "jitter=");
    const std::array<float, 2> drawn = ((hand_over.empty() || hand_over == "half") ? std::array<float, 2>{} : std::array{0.375f, -0.125f});
    jitter = drawn;
    if (!hand_over.empty() && hand_over != "1") {
      const float half_pixel = (hand_over.starts_with("half") ? 0.5f : 0.f);
      const std::array<float, 2> to_clip = {2.f / static_cast<float>(width), -2.f / static_cast<float>(height)};
      for (size_t axis = 0; axis < 2; ++axis) {
        float shear = 0.f;
        for (size_t column = 0; column < 4; ++column) {
          float& moved = view.view_projection[(axis * 4) + column];
          moved += (drawn[axis] + half_pixel) * to_clip[axis] * view.view_projection[12 + column];
          if (column < 3) shear += moved * view.view_projection[12 + column];
        }
        // The jitter less what the rows hold (ruse\ray_tracing.hpp).
        jitter[axis] = ((half_pixel != 0.f) ? drawn[axis] - (shear / to_clip[axis]) : 0.f);
      }
    }
    std::istringstream list{std::string(steps)};
    for (std::string step; std::getline(list, step, ',');) {
      route = (step[0] == 'N') ? RT_NRD : ((step[0] == 'R') ? RT_RECONSTRUCTED : 0u);
      softness = (step[0] == 'H') ? 0.f : asked_softness;
      for (int left = std::atoi(step.c_str() + 1); left > 0; --left) {
        Check(trace(), "a frame traced");
        game.context->CopyResource(copies[0][0].Get(), bridge.rt_visibility.texture.Get());
        game.context->CopyResource(copies[0][1].Get(), bridge.rt_tint.texture.Get());
        for (const uint32_t layer : {RT_LATE_WATER, RT_LATE_SOLID}) {
          const bool water = layer == RT_LATE_WATER;
          fill(bridge.rt_late_depth.texture.Get(), (water ? late_depth : rope_depth).data(), TEXTURE_WIDTH * sizeof(late_depth[0]));
          fill(bridge.rt_late_surface.texture.Get(), (water ? late_surface : rope_surface).data(), TEXTURE_WIDTH * sizeof(late_surface[0]));
          fill(bridge.rt_late_tint.texture.Get(), no_tint.data(), TEXTURE_WIDTH * 4);
          Check(TraceLate(game.context.Get(), {.frame = frame, .size = {width, height}, .inverse_view_projection = view.late_rows, .layer = layer}), "the late request answered");
          game.context->CopyResource(copies[1 + layer][0].Get(), bridge.rt_late_visibility.texture.Get());
          game.context->CopyResource(copies[1 + layer][1].Get(), bridge.rt_late_tint.texture.Get());
        }
        game.QueueTail();
        Check(game.TailReached(), "the game's GPU gets past the late requests");
        // A line a frame: of each surface its two textures' hashes, its pixels, those without light, those partly lit.
        std::printf("FRAME %u %c", frame, step[0]);
        for (size_t surface = 0; surface < copies.size(); ++surface) {
          std::array<std::vector<uint8_t>, 2> texels;
          for (size_t kind = 0; kind < 2; ++kind) {
            const size_t row_bytes = size_t{TEXTURE_WIDTH} * (kind == 0 ? 1 : 4);
            D3D11_MAPPED_SUBRESOURCE mapped = {};
            Check(SUCCEEDED(game.context->Map(copies[surface][kind].Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read back");
            texels[kind].resize(row_bytes * TEXTURE_HEIGHT);
            for (UINT row = 0; row < TEXTURE_HEIGHT; ++row) {
              std::memcpy(texels[kind].data() + (row * row_bytes), static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), row_bytes);
            }
            game.context->Unmap(copies[surface][kind].Get(), 0);
            std::printf(" %016llx", hash_of(texels[kind]));
          }
          std::array<size_t, 3> counts = {};
          for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
            if (surface == 0 ? (positions[pixel][3] <= 0.f) : (texels[1][(pixel * 4) + 3] != 255)) continue;
            ++counts[0];
            counts[1] += static_cast<size_t>(texels[0][pixel] == 0);
            counts[2] += static_cast<size_t>(texels[0][pixel] > 4 && texels[0][pixel] < 251);
          }
          std::printf(" %zu/%zu/%zu", counts[0], counts[1], counts[2]);
        }
        std::printf(" |%s\n", TraceStatus().c_str());
      }
    }
    if (const std::string dump(ValueOf(argc, argv, "dump=")); !dump.empty()) {
      const std::vector<uint8_t> shown = ReadBack(game, bridge.rt_visibility.texture.Get(), 1);
      std::ofstream(dump, std::ios::binary).write(reinterpret_cast<const char*>(shown.data()), static_cast<std::streamsize>(shown.size()));
    }
    leave_card();
    std::printf("PASS\n");
    return 0;
  }
  std::vector<uint8_t> truth;
  std::vector<uint8_t> truth_tint;
  uint32_t truth_frame = 0;  // the number of its last frame, and of the late surface's
  if (truth_first) {
    settle(PLATE_Y, false, apart_start ? 1u : 0u);
    truth = ReadBack(game, bridge.rt_visibility.texture.Get(), 1);
    if (coloured) truth_tint = ReadBack(game, bridge.rt_tint.texture.Get(), 4);
    // The truth's frame numbers again: the same points of the sun (rt_sun.hlsli SUN_NOISE_FRAMES) and the same turns of NRD's blur. A
    // number that does not follow the last one starts every history anew.
    truth_frame = frame + (turned ? 256 : 0);
    frame = truth_frame - (settling + 1);
  }
  settle(bed_y, true);
  if (idle) {
    // More than the 600 it is kept, then the truth's frame numbers once more.
    for (uint32_t unused = settling + 1; unused < idle_end; ++unused) Check(trace(), "a frame traced without a late request");
    frame = truth_frame - (settling + 1);
    settle(bed_y, true);
  }
  Check(!truth_first || frame == truth_frame, "the late surface's frames have the truth's numbers");
  const std::vector<uint8_t> traced_ground = ReadBack(game, bridge.rt_visibility.texture.Get(), 1);
  const std::vector<uint8_t>& ground = (truth_first ? truth : traced_ground);
  const std::vector<uint8_t> visibility = ReadBack(game, bridge.rt_late_visibility.texture.Get(), 1);
  const std::vector<uint8_t> tint = ReadBack(game, bridge.rt_late_tint.texture.Get(), 4);
  const std::string status = TraceStatus();
  const bool one_set_a_size = bridge.input_width == width && bridge.input_height == height && bridge.sets == (inputs_word == "exchange" ? 3u : 1u);
  // Another frame's and another size's: nothing traced, and the fence answers.
  bool refused_untraced = true;
  bool traced_after = true;
  if (!soft) {
    for (const auto& [of_frame, of_width] : {std::pair{frame + 1, width}, {frame, width - 8}}) {
      late(of_frame, of_width);
      ForRows(game, bridge.rt_late_tint.texture.Get(), 4, [&](UINT, const uint8_t* bytes, size_t count) {
        refused_untraced = refused_untraced && std::all_of(bytes, bytes + count, [](uint8_t byte) { return byte == 0; });
      });
    }
    traced_after = trace() && late(frame, width);
  }
  leave_card();
  if (bed) {
    size_t apart = 0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      apart += static_cast<size_t>(expected[pixel] != 2 && std::abs(int{truth[pixel]} - int{traced_ground[pixel]}) > 64);
    }
    std::printf("  bed: its shadow and the late surface's apart on %zu pixels\n", apart);
    Check(apart > 100000, "the scene tells the bed from the late surface");
  }
  std::printf("  %s\n", status.c_str());
  if (!inputs_word.empty()) {
    Check(one_set_a_size, "the inputs at the render size, one set a size");
    std::printf("INPUTS %016llx %016llx %016llx\n", hash_of(traced_ground), hash_of(visibility), hash_of(tint));
  }

  size_t alpha_wrong = 0;
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) alpha_wrong += static_cast<size_t>((tint[(pixel * 4) + 3] == 255) != (expected[pixel] != 2));
  Check(alpha_wrong == 0, "traced (alpha 1) on every late pixel of the view and on no other");
  if (coloured) {
    size_t penumbra = 0;
    size_t full = 0;  // the sheet's whole colour: a quarter of the red in the green
    size_t red = 0;
    std::array<size_t, 3> close = {};
    std::array<double, 3> furthest = {};
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (expected[pixel] == 2) continue;
      std::array<double, 3> right = {};
      std::array<double, 3> shown = {};
      for (size_t channel = 0; channel < 3; ++channel) {
        right[channel] = truth[pixel] * (255.0 - truth_tint[(pixel * 4) + channel]) / 255.0;
        shown[channel] = visibility[pixel] * (255.0 - tint[(pixel * 4) + channel]) / 255.0;
      }
      if (expected[pixel] == 0 && right[0] < 94.0) {
        ++full;
        red += static_cast<size_t>(right[0] > 60.0 && right[1] < right[0] * 0.35 && right[2] < right[0] * 0.2);
      }
      if (right[0] < 94.0 || right[0] > 250.0) continue;
      ++penumbra;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double difference = std::abs(shown[channel] - right[channel]);
        close[channel] += static_cast<size_t>(difference <= 4.0);
        furthest[channel] = std::max(furthest[channel], difference);
      }
    }
    const double share = 100.0 / static_cast<double>(std::max<size_t>(penumbra, 1));
    std::printf("  coloured: %zu penumbra pixels, red %.3f %%, green %.3f %%, blue %.3f %% within 4/255 (at most %.1f, %.1f, %.1f apart); %zu of %zu in the shadow are red\n", penumbra,
                static_cast<double>(close[0]) * share, static_cast<double>(close[1]) * share, static_cast<double>(close[2]) * share, furthest[0], furthest[1], furthest[2], red, full);
    Check(full > 100000 && red * 100 >= full * 95, "the cloth's colour is in the light it lets through");
    Check(penumbra > 10000 && std::ranges::all_of(close, [&](size_t count) { return count * 100 >= penumbra * 99; }),
          "the late surface's coloured light is the ground's own at its place");
  } else if (soft) {
    size_t penumbra = 0;
    size_t close = 0;
    size_t of_late = 0;
    int64_t sum = 0;
    std::array<size_t, 6> apart = {};  // more than 0, 4, 8, 16, 32, 64 of 255
    constexpr int BAR = 4;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (expected[pixel] == 2 || ground[pixel] < 5 || ground[pixel] > 250) continue;
      ++penumbra;
      const int difference = int{visibility[pixel]} - int{ground[pixel]};
      close += static_cast<size_t>(std::abs(difference) <= BAR);
      sum += difference;
      for (size_t step = 0; step < apart.size(); ++step) apart[step] += static_cast<size_t>(std::abs(difference) > (step == 0 ? 0 : 2 << step));
      of_late += static_cast<size_t>(visibility[pixel] >= 5 && visibility[pixel] <= 250);
    }
    std::printf("  soft: %zu penumbra pixels, %.3f %% within %d/255 of the ground's own, %.1f %% penumbra in both\n", penumbra,
                100.0 * static_cast<double>(close) / static_cast<double>(std::max<size_t>(penumbra, 1)), BAR,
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
    Check(refused_untraced, "nothing traced for another frame or size");
    Check(traced_after, "the frame after a refused one");
  }
  if (idle) {
    const std::string log = ReadHelperLog();
    Check(tw_test::IsHelperLogOf(log), "the log is this run's own helper's");
    const auto times = [&](std::string_view line) {
      size_t count = 0;
      for (size_t at = log.find(line); at != std::string::npos; at = log.find(line, at + line.size())) ++count;
      return count;
    };
    const std::array<size_t, 6> lines = {times("NRD SIGMA (late light: water): "), times("An NRD denoiser released (unused for 600 frames)"),
                                         times("The late light's rays history released"), times("NRD SIGMA (late light: ropes): "),
                                         times("NRD SIGMA: "), times(" ms (its pipelines kept)")};
    std::printf("  the water's denoiser made %zu, given back %zu; its rays given back %zu; the ropes' denoiser made %zu, the sun's %zu; %zu made with kept pipelines\n", lines[0], lines[1],
                lines[2], lines[3], lines[4], lines[5]);
    Check(lines == std::array<size_t, 6>{2, 1, 1, 0, 1, 2}, "the late light's memory goes 600 frames after its last request and comes back with the next");
  }
  std::printf("PASS\n");
  return 0;
}
