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
//   start=apart (case=soft route=nrd): the late request begins one frame after the trace, as water that comes into view. The truth has
//              one frame fewer. The bar: as above.
//   idle=1 (case=soft route=nrd): 735 traces without a late request in between. The bar: the helper's log has the water's denoiser made
//              twice and given back once, the late rays given back once and no denoiser of the ropes, and no pipeline was made for them
//              (the sun's one denoiser and both of the water take those made ahead); the shadow after it as above. A frame number that jumps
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
//   case=ahead (route=nrd): the player's first battle picture without Ray Reconstruction (R-3403): sun, ambient occlusion, Light Bounce in both
//              of its forms, reflections and specular occlusion with the game's cube; behind the pictures a frame with the specular occlusion
//              alone (beside the light with the cube it is 1 everywhere and gets no denoiser), then a torch that NRD cleans (RT_DI_NRD), in
//              three frames. The bars, by the helper's log: each of NRD's seven denoisers made once, with pipelines made ahead ("its pipelines
//              kept"), and no "A program was made inside a request". PICTURES: a hash of each picture after the last frame before those, for a
//              run beside another helper. A helper whose list lacks one of the seven must fail.
//   shared=1 (with case=ahead route=nrd): the denoisers' shared textures (dlaa_helper/nrd_d3d12.hpp NrdSharedTextures): twelve frames, the camera as with
//              move=1, both late layers behind the requests, Faster AO in four of them, the Light Bounce in SH mode in the last six, the specular
//              occlusion without the reflections in four (its denoiser, by the helper's log), G-buffer normals that are not the depth's. form=private: RENODX_TW_TEST_NRD_PRIVATE, every denoiser with textures of its own. write=1: the
//              pictures' hashes into shared_pictures.bin; without: each picture of each frame must be the one in it. A recorder build:
//              RENODX_TW_TEST_NRD_WHOLE_HISTORY, for what NVIDIA's copy of SIGMA's history leaves out in tiles of sky is not the same in the two
//              forms (nrd_d3d12.hpp Nrd12::whole_history), and the ropes and the water have such tiles. fault=nothing_own: one normal for the sun and the ambient with Faster AO too. It must fail, by the sun's pictures: their front writes the
//              ambient's normal last, so SIGMA reads it and the ambient's REBLUR has the right one.
// fault=blocks: the late surface stands in the ray tracing structure as a solid. It must fail (the bed's sun is gone).
// fault=bed (bed=1): the late depth is the bed's. It must fail.
// fault=motion (move=1): the late request finds the ground's motion. It must fail.
// fault=turn (bed=1 route=nrd or builtin): the late surface's frames are numbered 256 after the truth's: the same rays, other turns of NRD's blur. It must fail.
// fault=idle (idle=1): 467 traces in between, too few for the memory to go. It must fail.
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

// Rows of TEXTURE_WIDTH, TEXTURE_HEIGHT of them, whatever the texture's size: 0 beyond it.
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
  std::vector<uint8_t> bytes(size_t{TEXTURE_WIDTH} * TEXTURE_HEIGHT * pixel_bytes);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(bytes.data() + (size_t{row} * TEXTURE_WIDTH * pixel_bytes), static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch),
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
  const bool ahead = HasWord(argc, argv, "case=ahead");
  const bool shared = HasWord(argc, argv, "shared=1");
  const uint32_t places = (HasWord(argc, argv, "places=3") ? 3 : 1);
  const bool moving = turns || shared || HasWord(argc, argv, "move=1");
  const bool ground_motion_only = HasWord(argc, argv, "fault=motion");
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
  if (truth_first || turns || ahead || !steps.empty()) SetEnvironmentVariableW(L"RENODX_TW_TEST_LOCKSTEP", L"1");
  if (HasWord(argc, argv, "form=private")) SetEnvironmentVariableW(L"RENODX_TW_TEST_NRD_PRIVATE", L"1");
  if (shared) SetEnvironmentVariableW(L"RENODX_TW_TEST_NRD_WHOLE_HISTORY", L"1");
  if (HasWord(argc, argv, "fault=nothing_own")) SetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", L"nothing_own");

  Game game;
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, game.device.GetAddressOf(),
                                    nullptr, game.context.GetAddressOf()))
            && SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
            && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
        "the game's D3D11 device on the GPU");
  // The shared inputs' size, as the add-on hands it over.
  const std::string_view inputs_word = ValueOf(argc, argv, "inputs=");
  std::array<UINT, 2> inputs = {TEXTURE_WIDTH, TEXTURE_HEIGHT};
  if (inputs_word == "start") {
    inputs = {width, height};
  }
  // With the guides under NRD and Ray Reconstruction, as the game's sets.
  const auto prepare = [&] {
    return Prepare(game.device.Get(), TEXTURE_WIDTH, TEXTURE_HEIGHT, by_nrd || reconstructed || turns || !guides.empty(), true, DXGI_FORMAT_UNKNOWN, turns || ahead,
                   UPSCALER_DLSS, FG_BACKEND_DLSS, 0u, false, {.input_size = inputs, .environment = ahead, .torch_di = ahead, .late_light = true, .places = places});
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
  // case=sigma's and shared=1's ropes: a strip each half metre, 2 cm wide.
  const bool ropes = shared || !steps.empty();
  std::vector<float> rope_depth(ropes ? PIXELS : 0, 0.5f);
  std::vector<std::array<int16_t, 4>> rope_surface(ropes ? PIXELS : 0);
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
        if (ropes) {
          rope_surface[pixel] = {};
          const double rope_distance = (ROPES_Y - EYE_Y) / way[1];
          const double rope_x = way[0] * rope_distance;
          if (depth_at(ROPES_Y) > 0.f && way[2] * rope_distance < 16.0 && (rope_x * 2.0) - std::floor(rope_x * 2.0) < 0.04) {
            rope_depth[pixel] = depth_at(ROPES_Y);
            rope_surface[pixel] = {0, 32767, 0, 32767};
          }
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
  quad(caster[0], caster[1], caster[2], caster[3], caster_y);
  if (turns || ahead) quad(eye[0] - 8.0, eye[2] + 2.0, eye[0] + 8.0, eye[2] + 20.0, 0.5);  // something near the ground for its ambient occlusion
  if (blocks) quad(eye[0] - 8.0, eye[2] - 2.0, eye[0] + 8.0, eye[2] + 20.0, PLATE_Y);
  const D3D11_BOX corner_box = {.right = static_cast<UINT>(corners.size()), .bottom = 1, .back = 1};
  game.context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &corner_box, corners.data(), RT_TRANSFER_WIDTH * 16, 0);
  std::vector<RtCapture> captures;
  // The ground is terrain: a part's triangle over 200 m is garbage to the helper (rt_scene_data.hlsli MAX_PART) and left out.
  for (uint32_t first = 0; first < corners.size(); first += 6) {
    captures.push_back({.key = 11 + first, .first_vertex = first, .vertex_count = 6, .flags = RT_DYNAMIC | (first == 0 ? RT_TERRAIN : 0u) | ((coloured && first == 6) ? RT_THIN : 0u)});
  }
  const auto clear = [&](ID3D11Texture2D* texture, UINT pixel_bytes) {
    const std::vector<uint8_t> zeros(PIXELS * pixel_bytes);
    fill(texture, zeros.data(), TEXTURE_WIDTH * pixel_bytes);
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
      return true;
    };
  }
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
    write_motion = [&] { fill(bridge.motion.texture.Get(), ground_motion.data(), TEXTURE_WIDTH * sizeof(HalfMotion)); };
    return TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | RT_DETAILS | (coloured ? RT_LEAF_LIGHT | RT_COLOURED_SHADOWS : 0u) | route, .sun_softness = softness, .frame = frame, .width = width, .height = height, .captures = captures,
                                           .view_projection = view.view_projection, .jitter = jitter,
                                           .eye = {static_cast<float>(view.eye[0]), static_cast<float>(view.eye[1]), static_cast<float>(view.eye[2]), 1.f},
                                           .scene_flags = (guides.empty() ? 0u : RT_SCENE_AO_GUIDES)});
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
  const auto half = [](float value) { return DirectX::PackedVector::XMConvertFloatToHalf(value); };
  const auto eye_now = [&] { return std::array<float, 4>{static_cast<float>(view.eye[0]), static_cast<float>(view.eye[1]), static_cast<float>(view.eye[2]), 1.f}; };
  if (turns || ahead) {
    // Rough, facing up (shared=1: 17 degrees off it), under a chequered light.
    const std::array<DirectX::PackedVector::HALF, 4> up = {half(shared ? 0.3f : 0.f), half(shared ? 0.954f : 1.f), 0, half(0.4f)};
    fill(bridge.normals.texture.Get(), std::vector(PIXELS, up).data(), TEXTURE_WIDTH * 8);
    fill(bridge.roughness.texture.Get(), std::vector<uint8_t>(PIXELS, 102).data(), TEXTURE_WIDTH);
    std::vector<uint32_t> light(PIXELS);
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) light[pixel] = ((((pixel % TEXTURE_WIDTH) ^ (pixel / TEXTURE_WIDTH)) & 32) != 0 ? 0x781E03C0u : 0u);  // 1, 1, 1 or 0
    fill(bridge.rt_light.texture.Get(), light.data(), TEXTURE_WIDTH * sizeof(light[0]));
    clear(bridge.color.texture.Get(), 8);
  }
  if (ahead) {
    Check(bridge.rt_environment.texture != nullptr, "the cube's texture");
    const std::vector<std::array<DirectX::PackedVector::HALF, 4>> sky(size_t{RT_ENVIRONMENT_SIZE} * RT_ENVIRONMENT_SIZE, {half(0.2f), half(0.4f), half(0.8f), half(1.f)});
    for (UINT face = 0; face < 6; ++face) {
      game.context->UpdateSubresource(bridge.rt_environment.texture.Get(), face, nullptr, sky.data(), RT_ENVIRONMENT_SIZE * 8, 0);
    }
    look(0, 0.0);
    bool resolved = false;  // the Light Bounce in SH mode, resolved at the render pixels
    bool lit = true;        // the reflections' light beside the specular occlusion
    bool faster_ao = true;
    const auto trace_all = [&] {
      return TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | RT_AMBIENT_OCCLUSION | RT_DETAILS | RT_NRD, .sun_softness = 1.f, .frame = frame, .width = width, .height = height,
                                             .captures = captures, .view_projection = view.view_projection, .eye = eye_now(),
                                             .scene_flags = RT_SCENE_AO_GUIDES | (faster_ao ? 0u : RT_SCENE_AO_HIT_DISTANCE) | (resolved ? RT_SCENE_BOUNCE_SH : 0u)});
    };
    const auto bounce_all = [&] {
      return TraceBounce(game.context.Get(), {.frame = frame, .width = width, .height = height, .bounce_width = width / 2, .bounce_height = height / 2, .scale = 2,
                                              .view_projection = view.view_projection, .eye = eye_now(), .path_flags = RT_PATH_TRACING | RT_PATH_NRD, .guides = true});
    };
    const auto reflect_all = [&] {
      return TraceReflections(game.context.Get(), {.frame = frame, .width = width, .height = height, .flags = (lit ? RT_REFLECTIONS : 0u) | RT_SPECULAR_OCCLUSION | RT_PATH_NRD,
                                                   .reflection_flags = RT_REFLECTION_WHOLE, .view_projection = view.view_projection, .eye = eye_now(), .guides = true,
                                                   .environment_size = RT_ENVIRONMENT_SIZE, .environment_count = 1});
    };
    write_motion = [&] { fill(bridge.motion.texture.Get(), ground_motion.data(), TEXTURE_WIDTH * sizeof(HalfMotion)); };
    frame = 1000;
    Check(Reached(trace_all) && Reached(bounce_all) && Reached(reflect_all), "every kind of request answered once");
    if (shared) {
      const std::array<std::pair<const char*, std::pair<ID3D11Texture2D*, UINT>>, 7> pictures = {
          {{"sun", {bridge.rt_visibility.texture.Get(), 1u}}, {"ambient", {bridge.rt_ambient.texture.Get(), 1u}}, {"bounce", {bridge.rt_bounce.texture.Get(), 8u}},
           {"reflection", {bridge.rt_reflection.texture.Get(), 8u}}, {"specular", {bridge.rt_specular.texture.Get(), 2u}}, {"water", {bridge.rt_late_visibility.texture.Get(), 1u}},
           {"ropes", {bridge.rt_late_visibility.texture.Get(), 1u}}}};
      std::vector<size_t> hashes;
      const auto keep = [&](size_t picture) {
        const std::vector<uint8_t> bytes = ReadBack(game, pictures[picture].second.first, pictures[picture].second.second);
        Check((picture == 3 && !lit) || std::ranges::any_of(bytes, [&](uint8_t byte) { return byte != bytes[0]; }), "a picture, not one value");
        hashes.push_back(std::hash<std::string_view>{}({reinterpret_cast<const char*>(bytes.data()), bytes.size()}));
      };
      frame = 1050;
      for (uint32_t step = 0; step < 12; ++step) {
        resolved = step >= 6;
        faster_ao = step % 6 >= 2 && step % 6 < 4;
        lit = step % 6 < 4;
        look(step, 0.0);
        write_motion = [&] { fill(bridge.motion.texture.Get(), ground_motion.data(), TEXTURE_WIDTH * sizeof(HalfMotion)); };
        Check(prepare(), "the set");
        ++frame;
        Check(trace_all() && bounce_all() && reflect_all(), "the frame's requests answered");
        for (size_t picture = 0; picture < 5; ++picture) keep(picture);
        write_motion = [&] { fill(bridge.motion.texture.Get(), late_motion.data(), TEXTURE_WIDTH * sizeof(HalfMotion)); };
        for (const uint32_t layer : {RT_LATE_WATER, RT_LATE_SOLID}) {
          const bool water = layer == RT_LATE_WATER;
          fill(bridge.rt_late_depth.texture.Get(), (water ? late_depth : rope_depth).data(), TEXTURE_WIDTH * sizeof(late_depth[0]));
          fill(bridge.rt_late_surface.texture.Get(), (water ? late_surface : rope_surface).data(), TEXTURE_WIDTH * sizeof(late_surface[0]));
          clear(bridge.rt_late_tint.texture.Get(), 4);
          Check(TraceLate(game.context.Get(), {.frame = frame, .size = {width, height}, .inverse_view_projection = view.late_rows, .layer = layer}), "the late request answered");
          keep(water ? 5 : 6);
        }
      }
      std::printf("  %s\n", TraceStatus().c_str());
      Shutdown();
      CheckClosed();
      std::ifstream log("renodx-tw-dlaa64.log", std::ios::binary);
      const std::string said{std::istreambuf_iterator<char>(log), {}};
      Check(said.find("NRD REBLUR (specular occlusion): ") != std::string::npos, "the specular occlusion's denoiser made");
      const std::streamsize hash_bytes = static_cast<std::streamsize>(hashes.size() * sizeof(hashes[0]));
      if (HasWord(argc, argv, "write=1")) {
        std::ofstream file("shared_pictures.bin", std::ios::binary);
        Check(static_cast<bool>(file.write(reinterpret_cast<const char*>(hashes.data()), hash_bytes)), "the pictures kept");
        std::printf("PASS\n");
        return 0;
      }
      std::vector<size_t> kept(hashes.size());
      std::ifstream file("shared_pictures.bin", std::ios::binary);
      Check(static_cast<bool>(file.read(reinterpret_cast<char*>(kept.data()), hash_bytes)), "the pictures of the row with write=1 before this one");
      for (size_t picture = 0; picture < pictures.size(); ++picture) {
        std::printf("  %s: other pictures in the frames", pictures[picture].first);
        for (size_t at = picture; at < hashes.size(); at += pictures.size()) {
          if (hashes[at] != kept[at]) std::printf(" %zu", at / pictures.size());
        }
        std::printf(".\n");
      }
      Check(hashes == kept, "every picture of every frame is the one with each denoiser's own textures");
      std::printf("PASS\n");
      return 0;
    }
    frame = 1050;  // no history from the requests before, and no denoiser given back (a jump of over 120 frames would)
    for (uint32_t step = 0; step < 12; ++step) {
      resolved = step >= 6;
      Check(prepare(), "the set");
      ++frame;
      Check(trace_all() && bounce_all() && reflect_all(), "the frame's requests answered");
      game.QueueTail();
      Check(game.TailReached(), "the game's GPU gets past the frame");
    }
    std::printf("  %s\n", TraceStatus().c_str());
    std::printf("PICTURES");
    for (const auto& [name, texture, pixel_bytes] : {std::tuple{"sun", bridge.rt_visibility.texture.Get(), 1u}, {"ambient", bridge.rt_ambient.texture.Get(), 1u}, {"bounce", bridge.rt_bounce.texture.Get(), 8u},
                                                     {"reflection", bridge.rt_reflection.texture.Get(), 8u}, {"specular", bridge.rt_specular.texture.Get(), 2u}}) {
      const std::vector<uint8_t> bytes = ReadBack(game, texture, pixel_bytes);
      Check(std::ranges::any_of(bytes, [&](uint8_t byte) { return byte != bytes[0]; }), "a picture, not one value");
      std::printf(" %s %016zx", name, std::hash<std::string_view>{}({reinterpret_cast<const char*>(bytes.data()), bytes.size()}));
    }
    std::printf("\n");
    lit = false;
    Check(prepare(), "the set");
    ++frame;
    Check(trace_all() && bounce_all() && reflect_all(), "the requests of the frame with the specular occlusion alone answered");
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the specular occlusion");
    // A torch over the ground: its light in NRD's denoiser for the torches and the paths, alone, for no Light Bounce waits for it.
    constexpr uint32_t TORCHES = RT_DI_LIGHTS | RT_DI_NRD;
    const std::array<std::array<float, 4>, 1> torches = {{{static_cast<float>(view.eye[0]) + 2.f, 2.f, static_cast<float>(view.eye[2]) + 8.f, 12.f}}};
    const std::array<std::array<float, 4>, 1> colours = {{{8.f, 4.f, 2.f, 0.f}}};
    const auto torch_all = [&] {
      return TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | RT_AMBIENT_OCCLUSION | RT_LOCAL_LIGHTS | RT_DETAILS | RT_NRD, .sun_softness = 1.f, .frame = frame, .width = width,
                                             .height = height, .captures = captures, .lights = torches, .light_colours = colours, .view_projection = view.view_projection, .eye = eye_now(),
                                             .scene_flags = RT_SCENE_AO_GUIDES, .di_flags = TORCHES})
             && TraceDi(game.context.Get(), {.frame = frame, .width = width, .height = height, .di_flags = TORCHES});
    };
    for (uint32_t step = 0; step < 3; ++step) {
      Check(prepare(), "the set");
      ++frame;
      Check(torch_all(), "the torch's requests answered");
      game.QueueTail();
      Check(game.TailReached(), "the game's GPU gets past the torch");
    }
    Shutdown();
    CheckClosed();
    std::ifstream file("renodx-tw-dlaa64.log", std::ios::binary);
    std::array<std::pair<std::string_view, std::array<size_t, 2>>, 7> denoisers = {{{"NRD SIGMA: ", {}}, {"NRD REBLUR (AO): ", {}}, {"NRD REBLUR (Light Bounce): ", {}},
                                                                                    {"NRD REBLUR SH (Light Bounce): ", {}}, {"NRD REBLUR (specular occlusion): ", {}}, {"NRD REBLUR (reflections): ", {}},
                                                                                    {"NRD REBLUR (torches and Light Bounce): ", {}}}};
    size_t late_programs = 0;
    for (std::string line; std::getline(file, line);) {
      late_programs += static_cast<size_t>(line.find("A program was made inside a request") != std::string::npos);
      if (line.find(", made in ") == std::string::npos) continue;
      for (auto& [name, count] : denoisers) {
        if (line.find(name) == std::string::npos) continue;
        ++count[0];
        count[1] += static_cast<size_t>(line.find("(its pipelines kept)") != std::string::npos);
      }
    }
    for (const auto& [name, count] : denoisers) std::printf("  %.*smade %zu, with kept pipelines %zu\n", static_cast<int>(name.size()), name.data(), count[0], count[1]);
    std::printf("  programs made inside a request: %zu\n", late_programs);
    Check(std::ranges::all_of(denoisers, [](const auto& denoiser) { return denoiser.second == std::array<size_t, 2>{1, 1}; }), "each of NRD's denoisers made once, its pipelines ahead");
    Check(late_programs == 0, "no program made inside a request");
    std::printf("PASS\n");
    return 0;
  }
  if (turns) {
    using Places = std::vector<std::array<float, 4>>;
    const bool own_ground = HasWord(argc, argv, "fault=own_ground");
    const bool own_water = HasWord(argc, argv, "fault=own_water");
    Check(bridge.places_count == places, "the places' textures made");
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
  // From the first frame on: the two compared start together, so their histories are as long as each other's.
  const auto settle = [&](double ground_y, bool with_late, uint32_t first_step = 0) {
    for (uint32_t step = first_step; step <= settling; ++step) {
      if (moving || step == first_step) look(step, ground_y);
      if (inputs_word == "exchange" && step == 1) {
        inputs = {2880, 1620};
      } else if (inputs_word == "exchange" && step == 2) {
        inputs = {width, height};
      }
      Check(step == first_step ? Reached(trace) : trace(), "a frame traced");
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
    Check(Reached(trace), "a frame traced");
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
    Shutdown();
    CheckClosed();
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
  const double ground_y = ((soft && !bed) ? PLATE_Y : 0.0);
  settle(ground_y, true);
  if (idle) {
    // More than the 600 it is kept, then the truth's frame numbers once more.
    for (uint32_t unused = settling + 1; unused < idle_end; ++unused) Check(trace(), "a frame traced without a late request");
    frame = truth_frame - (settling + 1);
    settle(ground_y, true);
  }
  Check(!truth_first || frame == truth_frame, "the late surface's frames have the truth's numbers");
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
  if (!inputs_word.empty()) {
    Check(bridge.input_width == width && bridge.input_height == height && bridge.sets == (inputs_word == "exchange" ? 3u : 1u), "the inputs at the render size, one set a size");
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
    const std::array<size_t, 6> lines = {times("NRD SIGMA (late light: water): "), times("An NRD denoiser released (unused for 600 frames)"),
                                         times("The late light's rays history released"), times("NRD SIGMA (late light: ropes): "),
                                         times("NRD SIGMA: "), times(" ms (its pipelines kept)")};
    std::printf("  the water's denoiser made %zu, given back %zu; its rays given back %zu; the ropes' denoiser made %zu, the sun's %zu; %zu made with kept pipelines\n", lines[0], lines[1],
                lines[2], lines[3], lines[4], lines[5]);
    Check(lines == std::array<size_t, 6>{2, 1, 1, 0, 1, 3}, "the late light's memory goes 600 frames after its last request and comes back with the next");
  }
  std::printf("PASS\n");
  return 0;
}
