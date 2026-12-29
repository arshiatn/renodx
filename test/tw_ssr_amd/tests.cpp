// R-2815 S2: AMD's screen-space reflections in Attila (ssr_amd.hpp and its shaders), on the graphics card at 3840 x 2160, by
// the add-on's own host code. AMD's own files (reference.cs: the FidelityFX SDK's march as it came, its denoiser over
// textures of the test's) are the truth; nothing here compares AMD's method with NVIDIA's. Bars, written before the first run:
// P0 the camera: every matrix ssr_amd.hlsli makes against the same in doubles, over a place 2 to 500 m away: on the screen
//    within 0.01 pixels from this frame's eye and from the kept copy of the last camera (3 km from the map's origin), in the
//    view within 1e-4 of its distance; a map of 1 and of 0.05 units a metre. A ray's step of a metre away from the eye, 100 to
//    3,000 m off, in the depth of 32 bits: within 1 % of the same in doubles (the depth with 1 far: 7 % and more off at 1,500 m,
//    the planted fault; the campaign map's near plane, 20 m away, leaves it the digits).
// P0n the random pairs: the sequence and the table on the processor, every one of 128 x 128 within one step of 8 bits, 3 frames.
// P0i the inputs: the depth turned round, each level the nearest of 2 x 2 below, bit for bit; the roughness squared in 8 bits, 1 on the sky.
// P1 the march against AMD's, every pixel with a ray and every pixel it lights: another confidence, another light or a length off
//    by more than 1e-5 of its size on no pixel, or, where AMD's own compiled without the optimizer differs from itself, on at
//    most 1.1 x that share; the same again by more than a step of 16 bits (1/1024 of its size), where the optimizer's noise is
//    small (added after the first run: at 1e-5 it is half the picture and hides a fault), and once more of the light alone (added
//    after the second: a ray that finds nothing ends anywhere near the sky's depth, and its length tells nothing). Two scenes, full and half size, roughness 0 / 0.2 / 0.35 / 0.44, 1, 2 and 4 rays a quad, a turned
//    camera, waves, 0.05 units a metre, 32 steps. A cell under 1 % met is void.
// P1s a ray whose steps end is a miss: at Quality 0.25x, 1x and 4x every ray with a confidence ends, to the bit, where the same ray
//    ends with 4096 steps.
// P1c which pixels have a ray and whose light it is too: the rule on the processor, every pixel. AMD counts a tile's pixels
//    outside the view as the sky (they read 0, the farthest).
// S9 the brightness of the sky filtered by roughness in this method's picture (tw_ssr_nvidia/tests.cpp; sky.hpp). N2, N4 NVIDIA's strength under it (shine.hpp).
// P2 the denoiser over 32 frames of a moving camera, full size and half: the picture within one step of its 16 bits on every
//    pixel AMD's own (same rays, the 1.3 sample's order of textures) shows, or on all but 1.1 x the share by which AMD's own without the
//    optimizer differs from itself; its fourth value 1 on every pixel smoother than the threshold and 0 on every other.
// P2c the first frame after a camera cut, in a room where every way has one light [a furnace; NVIDIA room: none of tools\nvsdk\nv_rooms
//    runs AMD's denoiser, so the test's own scene], ten times as bright before the cut: pixel by pixel AMD's own first frame over the same
//    rays, by P2's rule, and no darker than the frame behind it by more than 1/64. Roughness 0, 0.1 and 0.35, both sizes.
// P2m an upscaler's motion instead of the camera's: the same reprojection within 1 % on 99 %.
// P3 the picture laid over the game's (half size): light x the pass's factor where the method lit one of the four texels, the
//    game's own elsewhere, within 1e-3; the pixel's own roughness over the threshold: the game's.
// P4 20 switches between the three choices, a new size, a second view in one frame, the device's end: no reference of ours left on
//    the device; all seven histories, by a mark in each: kept from frame to frame, empty at a camera cut, after a gap, at a new size, for a second view of
//    a frame (of the same size too) and behind it.
// P6 Ray Reconstruction's distance on a mirror: within 0.5 % of the true length on 99 % of the hits 20 to 60 m away; 1 and 0.05
//    units a metre.
// The game's haze between a surface and what its ray met (R-2893, ssr_haze.hlsli; the scene, the weather and the truth in doubles: tw_ssr_nvidia\haze.hpp):
// F2 what AMD's march hands on = lerp(the sky, the wall's light through the haze, its own confidence), in every channel within 0.8 % (half size
//    1.2 %) on 99.9 % of at least 100,000 hits; full and half size, straight on and turned by 60 degrees, 1 and 0.04 units a metre, 4 rays a quad.
// F3 every pixel without a hit: the same bits with the haze and without; so a hit whose own pixel is the sky's (asked of FFX_SSSR_LoadInputColor
//    with its pixel nailed to one of the sky's). F4 numbers without the mark: the same bits everywhere.
// Their planted faults: AMD's metres not turned into the map's units (0.04, F2), the eye's place left out (F2), the haze on AMD's finished mix (F3: at
//    least 100,000 pixels without a hit change), the sky's test at the hit left out (F3).
// Must fail, each printed as "arm": P1 and P1s with AMD's own valid_hit (a ray whose steps end counts as a hit); P1 with a wrong wire: the
// campaign map's units told as metres; P1 with a thickness that does not grow with the ray; P2c with the textures of the SDK's host
// (the last frame's average), with the old place's surfaces kept, and with the cut not told to the pass.
// Planted in the host (run.ps1, a second program: tests.exe .. life --planted <name>), each caught by P4's histories: surfaces_left (depth, normals and
// roughness stay after a gap), lights_left (the light and its variance stay).
// tests.exe <repo root> <the SDK's ffx_sssr_intersect.h> <the 1.3 sample's Common.hlsl> <the game's .cso folder> [time | life [--planted <name>]]
// time: no bar; the GPU time of each pass and the memory (a report, beside whatever else runs). life: P4 alone.
#include "../tw_ssr_nvidia/haze.hpp"
#include "../tw_ssr_nvidia/pass.hpp"
#include "../tw_ssr_nvidia/shine.hpp"
#include "../tw_ssr_nvidia/sky.hpp"

namespace {

namespace amd = twattila::ssr_amd;
using twattila::LevelledTexture;

constexpr char INTERSECT[] = "src/games/twattila/ssr_amd_intersect.cs_5_0.hlsl";
constexpr float ROUGHNESS_THRESHOLD = 0.2f;

std::map<std::string, std::string> amd_files;

void LoadAmd(const std::string& intersect, const std::string& common) {
  const auto text = [](const std::string& path) {
    const auto bytes = ReadFile(path);
    return std::string(bytes.begin(), bytes.end());
  };
  amd_files["ffx_sssr_common.h"] = "";
  std::string sample = text(common);
  const auto replace = [](const std::string& from, const std::string& to, std::string* in) {
    size_t count = 0;
    for (size_t at = 0; (at = in->find(from, at)) != std::string::npos; at += to.size(), ++count) in->replace(at, from.size(), to);
    if (count == 0) {
      std::printf("FAIL setup: '%s' not in AMD's text\n", from.c_str());
      std::exit(1);
    }
  };
  replace("[[vk::binding(0, 0)]] ", "", &sample);
  replace("0b111111111111111", "0x7FFF", &sample);
  replace("0b11111111111111", "0x3FFF", &sample);
  replace("0b1;", "0x1;", &sample);
  // The two changes of the march's text: the thickness grows with the ray, as in AMD's hybrid sample; a ray out of steps is no hit.
  std::string march = text(intersect);
  replace("DepthBufferThickness()", "DepthBufferThickness() + 0.01f * length(world_space_ray)", &march);
  replace("valid_hit = (i <= max_traversal_intersections);", "valid_hit = (current_mip < most_detailed_mip);", &march);
  amd_files["amd_intersect.h"] = march;
  amd_files["amd_common.hlsl"] = sample;
  amd_files["amd_constants.hlsl"] = sample.substr(0, sample.find("//=== Common functions"));
}

ComPtr<ID3D11ComputeShader> Amd(int pass, bool optimized) {
  const std::string path = "test/tw_ssr_amd/reference.cs_5_0.hlsl";
  return Compute(Compile(path, "cs_5_0", {{"#define FFX_MATRIX_MULTIPLY", std::format("#define PASS {}\n#define FFX_MATRIX_MULTIPLY", pass)}}, amd_files, optimized));
}

amd::internal::Objects& Ours() { return amd::internal::state.objects; }

LevelledTexture Texture(std::array<UINT, 2> size, DXGI_FORMAT format, UINT levels = 1) {
  LevelledTexture made;
  Must(twattila::MakeLevels(device.Get(), size, levels, format, &made) ? S_OK : E_FAIL, "a texture");
  return made;
}

ID3D11UnorderedAccessView* Out(const LevelledTexture& texture) { return texture.level_uavs[0].Get(); }

// The camera and the settings of the last pass, as ssr_amd.hlsli makes them: InvViewProjection, Projection, InvProjection,
// ViewMatrix, InvView, PrevViewProjection (rows for a row vector). `far_is_1`: the planted fault, the projection's depth the game's.
std::array<Matrix, 6> Cameras(ID3D11Buffer* camera, ID3D11Buffer* settings, ID3D11Buffer* last_camera, bool far_is_1 = false) {
  static const std::string PATH = "test/tw_ssr_amd/matrices.cs_5_0.hlsl";
  static const auto TURNED = Compute(Compile(PATH, "cs_5_0"));
  static const auto NOT_TURNED = [] {
    const auto bytes = ReadFile(repo_root + "/src/games/twattila/ssr_amd.hlsli");
    std::string text(bytes.begin(), bytes.end());
    const std::string line = "projection._m03_m13_m23_m33 - projection._m02_m12_m22_m32;";
    const size_t at = text.find(line);
    Must(at != std::string::npos ? S_OK : E_FAIL, "the turned projection's line");
    text.replace(at, line.size(), "projection._m02_m12_m22_m32;");
    return Compute(Compile(PATH, "cs_5_0", {}, {{"../../src/games/twattila/ssr_amd.hlsli", text}}));
  }();
  const auto& SHADER = far_is_1 ? NOT_TURNED : TURNED;
  const Surface rows = Storage(8, 4, DXGI_FORMAT_R32G32B32A32_FLOAT);
  Dispatch(SHADER.Get(), {camera, settings, nullptr, nullptr, last_camera}, {}, {rows.uav.Get()}, 8, 8);
  const auto read = Read<std::array<float, 4>>(rows.srv.Get());
  std::array<Matrix, 6> matrices = {};
  for (size_t index = 0; index < 6; ++index) {
    for (size_t row = 0; row < 4; ++row) matrices[index][row] = read[row * 8 + index];
  }
  return matrices;
}

// The sample's constant buffer of this frame (its matrices left of a column: ours by rows, as they lie).
struct AmdConstants {
  std::array<Matrix, 6> matrices = {};
  std::array<uint32_t, 2> size = {};
  std::array<float, 2> inverse_size = {};
  float stability = 0.7f;
  float thickness = amd::internal::THICKNESS;
  float roughness_threshold = ROUGHNESS_THRESHOLD;
  float variance_threshold = 0.f;
  uint32_t frame = 0;
  uint32_t steps = 128;
  uint32_t min_occupancy = 0;
  uint32_t most_detailed_mip = 0;
  uint32_t samples_per_quad = 1;
  uint32_t variance_guided = 1;
};

AmdConstants ConstantsFor(const std::array<Matrix, 6>& matrices, std::array<UINT, 2> size, uint32_t steps) {
  return {.matrices = matrices, .size = size, .inverse_size = {1.f / size[0], 1.f / size[1]}, .steps = steps};
}

// A sky of six colours.
ComPtr<ID3D11ShaderResourceView> SixSkies() {
  static const std::array<std::array<float, 4>, 6> COLOURS = {{{0.4f, 0.6f, 0.9f, 1.f}, {0.9f, 0.2f, 0.1f, 1.f}, {0.1f, 0.8f, 0.3f, 1.f},
                                                               {0.7f, 0.7f, 0.1f, 1.f}, {0.2f, 0.3f, 0.5f, 1.f}, {1.f, 0.5f, 0.8f, 1.f}}};
  const D3D11_TEXTURE2D_DESC desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {};
  for (size_t face = 0; face < 6; ++face) faces[face] = {.pSysMem = COLOURS[face].data(), .SysMemPitch = 16};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  Must(device->CreateTexture2D(&desc, faces.data(), texture.GetAddressOf()), "the skies");
  Must(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf()), "the skies' view");
  return view;
}

void Start(uint32_t rays, bool denoise, float units = 1.f) {
  Off();
  method = nv::Method::AMD;
  amd_settings = {.samples_per_quad = rays, .denoise = denoise, .units_per_metre = units};
}

void TestCamera() {
  using Double = std::array<std::array<double, 4>, 4>;
  const auto wide = [](const Matrix& matrix) {
    Double made = {};
    for (int row = 0; row < 4; ++row) std::ranges::copy(matrix[row], made[row].begin());
    return made;
  };
  const auto apply = [](const std::array<double, 4>& place, const Double& matrix) {
    std::array<double, 4> moved = {};
    for (int column = 0; column < 4; ++column) {
      for (int row = 0; row < 4; ++row) moved[column] += place[row] * matrix[row][column];
    }
    return moved;
  };
  for (const float units : {1.f, 0.05f}) {
    // Now and the frame before, 3 km from the origin.
    const Shot now = {.name = "camera", .view = {64, 64}, .textures = {64, 64}, .eye = {3000.f, 8.f, -2500.f}, .yaw = 33.f, .pitch = 7.f, .jitter = {0.3f, -0.4f}};
    Shot before = now;
    before.eye = {3000.4f, 8.f, -2500.2f};
    before.yaw = 33.4f;
    const Scene scene = MakeScene(now);
    const Scene last = MakeScene(before);
    for (const bool from_eye : {true, false}) {
      amd::internal::ShaderSettings settings = {.view_size = {64, 64}, .size = {64, 64}, .units_per_metre = units, .from_eye = from_eye ? 1u : 0u};
      // The previous rows for places from this frame's eye, in doubles, as HistoryCamerasNow's.
      const Double view = wide(View(before));
      Double shifted = view;
      for (int column = 0; column < 3; ++column) {
        shifted[3][column] = 0.;
        for (int row = 0; row < 3; ++row) shifted[3][column] += (double{now.eye[row]} - double{before.eye[row]}) * view[row][column];
      }
      const auto offset = Offset(before);
      const Double projection = {{{SCALE_X, 0., 0., 0.}, {0., SCALE_Y, 0., 0.}, {offset[0], offset[1], 1., 1.}, {0., 0., -1., 0.}}};
      Double previous = {};
      for (int row = 0; row < 4; ++row) previous[row] = apply(shifted[row], projection);
      // As the game stores them: a column a register.
      for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) settings.previous_view_projection[column * 4 + row] = static_cast<float>(previous[row][column]);
      }
      const auto made = Cameras(scene.camera.Get(), Constants(settings).Get(), last.camera.Get());
      double worst_screen = 0.;
      double worst_view = 0.;
      double worst_round = 0.;
      const auto to_screen = [&](const std::array<double, 4>& clip) { return std::array<double, 2>{clip[0] / clip[3] * W / 2., clip[1] / clip[3] * H / 2.}; };
      const Double view_now = wide(View(now));
      for (const double distance : {2., 20., 100., 500.}) {
        for (const std::array<double, 2> way : {std::array<double, 2>{0., 0.}, {0.7, 0.3}, {-0.8, -0.4}}) {
          // A place of the view, metres from the eye.
          const std::array<double, 3> of_view = {way[0] * distance, way[1] * distance, distance};
          std::array<double, 4> place = {0., 0., 0., 1.};
          for (int k = 0; k < 3; ++k) place[k] = of_view[0] * view_now[k][0] + of_view[1] * view_now[k][1] + of_view[2] * view_now[k][2];
          std::array<double, 4> game = place;
          for (int k = 0; k < 3; ++k) game[k] *= units;
          const auto truth = to_screen(apply(game, previous));
          const auto ours = to_screen(apply(place, wide(made[5])));
          worst_screen = std::max(worst_screen, std::hypot(truth[0] - ours[0], truth[1] - ours[1]));
          // Into the picture and back: the view place, the world place.
          const auto clip = apply({of_view[0], of_view[1], of_view[2], 1.}, wide(made[1]));
          const std::array<double, 4> seen = {clip[0] / clip[3], clip[1] / clip[3], clip[2] / clip[3], 1.};
          const auto view_back = apply(seen, wide(made[2]));
          const auto world_back = apply(seen, wide(made[0]));
          for (int k = 0; k < 3; ++k) {
            worst_view = std::max(worst_view, std::abs(view_back[k] / view_back[3] - of_view[k]) / distance);
            worst_round = std::max(worst_round, std::abs(world_back[k] / world_back[3] - place[k]) / distance);
          }
        }
      }
      // The worst share a metre's step in the depth is off by, `sign`: the way it grows.
      const auto step_off = [&](const Matrix& projected, double sign) {
        double worst = 0.;
        for (const float distance : {100.f, 500.f, 1500.f, 3000.f}) {
          const auto depth = [&](float away) -> float { return (away * projected[2][2] + projected[3][2]) / (away * projected[2][3] + projected[3][3]); };
          const float step = depth(distance + 1.f) - depth(distance);
          const double truth = 1. / (double{units} * (double{distance} + 1.)) - 1. / (double{units} * double{distance});
          worst = std::max(worst, std::abs(sign * step / truth - 1.));
        }
        return worst;
      };
      const double worst_step = step_off(made[1], 1.);
      Bar(worst_screen <= 0.01 && worst_view <= 1e-4 && worst_round <= 1e-4 && worst_step <= 0.01, false,
          std::format("P0 the camera, {} units a metre, {}: the last frame's place off by {:.5f} pixels, the view's by {:.1e} and the world's by {:.1e} of the distance, a metre's step in the depth by {:.1e} of itself",
                      units, from_eye ? "from this eye" : "the kept copy", worst_screen, worst_view, worst_round, worst_step));
      if (from_eye && units == 1.f) {
        const double far_is_1 = step_off(Cameras(scene.camera.Get(), Constants(settings).Get(), last.camera.Get(), true)[1], -1.);
        Bar(far_is_1 <= 0.01, true, std::format("P0 the depth with 1 far: a metre's step in it off by {:.1e} of itself", far_is_1));
      }
    }
  }
}

void TestNoise() {
  const Scene scene = MakeScene({.name = "noise", .roughness = 0.3f});
  const Pass pass = MakePass(scene, false);
  Start(1, false);
  int worst = 0;
  for (int frame = 0; frame < 3; ++frame) {
    NewFrame();
    DrawReflections(scene, pass, false);
    Unbind();
    const auto noise = Read<std::array<uint8_t, 2>>(Ours().noise.view.Get());
    for (size_t index = 0; index < noise.size(); ++index) {
      constexpr std::array<int, 2> SEQUENCE = {32, 226};
      for (int k = 0; k < 2; ++k) {
        const double value = ((SEQUENCE[k] ^ FFX_SSSR_SCRAMBLING_TILE[index * 2 + k]) + 0.5) / 256. + (nv::internal::runtime.frame & 255u) * 1.61803398875;
        const int step = static_cast<int>(std::floor((value - std::floor(value)) * 255. + 0.5));
        const int apart = std::abs(step - noise[index][k]);
        worst = std::max(worst, std::min(apart, 255 - apart));
      }
    }
  }
  Bar(worst <= 1, false, std::format("P0n 3 frames of random pairs: at most {} steps of 8 bits off", worst));
}

void TestInputs(bool half_size) {
  const Scene scene = MakeScene({.name = "inputs", .view = {3001, 1711}, .roughness = 0.35f});
  Start(1, false);
  NewFrame();
  DrawReflections(scene, MakePass(scene, half_size), half_size);
  Unbind();
  const auto& pyramid = Ours().depth[amd::internal::state.now];
  auto below = Read<float>(pyramid.view.Get(), 0);
  std::array<UINT, 2> size = pyramid.size;
  const auto full = Read<float>(scene.depth.srv.Get());
  const auto roughness = Read<uint8_t>(Ours().roughness[amd::internal::state.now].view.Get());
  size_t wrong = 0;
  size_t wrong_roughness = 0;
  size_t surfaces = 0;
  for (UINT y = 0; y < size[1]; ++y) {
    for (UINT x = 0; x < size[0]; ++x) {
      const std::array<UINT, 2> own = half_size ? std::array<UINT, 2>{std::min(x * 2 + (y & 1), 3000u), std::min(y * 2 + (x & 1), 1710u)} : std::array<UINT, 2>{x, y};
      const float depth = full[size_t{own[1]} * W + own[0]];
      const size_t index = size_t{y} * size[0] + x;
      wrong += (below[index] != 1.f - depth) ? 1 : 0;
      surfaces += (depth < 1.f) ? 1 : 0;
      wrong_roughness += (std::abs(roughness[index] - ((depth < 1.f) ? 0.35 * 0.35 * 255. : 255.)) > 0.51) ? 1 : 0;
    }
  }
  for (UINT level = 1; level < pyramid.level_views.size(); ++level) {
    const std::array<UINT, 2> next = {std::max(size[0] / 2, 1u), std::max(size[1] / 2, 1u)};
    const auto above = Read<float>(pyramid.view.Get(), level);
    for (UINT y = 0; y < next[1]; ++y) {
      for (UINT x = 0; x < next[0]; ++x) {
        const size_t at = size_t{y} * 2 * size[0] + size_t{x} * 2;
        wrong += (above[size_t{y} * next[0] + x] != std::max({below[at], below[at + 1], below[at + size[0]], below[at + size[0] + 1]})) ? 1 : 0;
      }
    }
    below = above;
    size = next;
  }
  Bar(wrong == 0 && wrong_roughness == 0 && surfaces > 100000 && pyramid.level_views.size() == 7, false,
      std::format("P0i the inputs, {} size: {} depths of {} levels wrong, {} roughnesses wrong", half_size ? "half" : "full", wrong, pyramid.level_views.size(), wrong_roughness));
}

struct MarchCell {
  Shot shot;
  bool half_size = false;
  uint32_t rays = 1;
  float units = 1.f;
  float quality = 1.f;
};

enum class Planted { NONE, VALID_HIT, UNITS, THICKNESS };

// Our march with AMD's own valid_hit.
ComPtr<ID3D11ComputeShader> WithAmdsValidHit() {
  const auto bytes = ReadFile(repo_root + "/src/games/twattila/ffx_sssr/ffx_sssr_intersect.h");
  std::string text(bytes.begin(), bytes.end());
  const std::string line = "valid_hit = (current_mip < most_detailed_mip);";
  const size_t at = text.find(line);
  Must(at != std::string::npos ? S_OK : E_FAIL, "the march's valid_hit");
  text.replace(at, line.size(), "valid_hit = (i <= max_traversal_intersections);");
  return Compute(Compile(INTERSECT, "cs_5_0", {}, {{"./ffx_sssr/ffx_sssr_intersect.h", text}}));
}

// P1s: our march alone, with the steps of `quality` and with 4096.
void TestSteps(float quality, bool with_amds) {
  const Scene scene = MakeScene({.name = "steps", .kind = 0, .roughness = 0.35f});
  const Pass pass = MakePass(scene, false);
  Start(4, true);
  nv::Update(method, quality, amd_settings);
  DrawReflections(scene, pass, false);
  Unbind();
  const auto& objects = Ours();
  const size_t now = amd::internal::state.now;
  const auto size = objects.radiance[now].size;
  const auto shader = (with_amds ? WithAmdsValidHit() : Compute(__ssr_amd_intersect.data(), __ssr_amd_intersect.size()));
  const ComPtr<ID3D11Buffer> lighting = Constants(std::array<float, 48>{0.f, 0.f, -1.f});
  const auto run = [&](uint32_t steps) {
    const auto settings = Constants(amd::internal::ShaderSettings{.view_size = scene.shot.view, .size = size, .steps = steps, .samples_per_quad = 4, .denoise = 1});
    const LevelledTexture light = Texture(size, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const LevelledTexture length = Texture(size, DXGI_FORMAT_R32G32_FLOAT);
    context->CSSetSamplers(0, 1, linear_clamp.GetAddressOf());
    Dispatch(shader.Get(), {scene.camera.Get(), settings.Get(), lighting.Get(), pass.constants.Get()},
             {objects.roughness[now].view.Get(), objects.depth[now].view.Get(), objects.normals[now].view.Get(), objects.noise.view.Get(),
              scene.light.srv.Get(), Filtered(cube.Get()), white.Get(), objects.rays.view.Get()},
             {Out(light), Out(length)}, size[0], size[1]);
    return Read<std::array<float, 2>>(length.view.Get());
  };
  const uint32_t steps = nv::internal::runtime.steps;
  const auto capped = run(steps);
  const auto whole = run(4096);
  size_t hits = 0;
  size_t wrong = 0;
  for (size_t index = 0; index < capped.size(); ++index) {
    if (!(capped[index][1] > 0.f)) continue;
    ++hits;
    wrong += (capped[index] != whole[index]) ? 1 : 0;
  }
  Bar(wrong == 0 && hits > 100000, with_amds,
      std::format("P1s Quality {}x, {} steps{}: {} of {} rays with a hit end elsewhere with 4096 steps", quality, steps, with_amds ? ", AMD's own valid_hit" : "", wrong, hits));
}

// Ours and AMD's over the pass's own inputs, into 32 bits. `planted`: ours with AMD's own valid_hit, told 1 unit a metre, or as thick
// at a ray's end as at its start.
void TestMarch(const MarchCell& cell, Planted planted) {
  static const auto OURS = Compute(__ssr_amd_intersect.data(), __ssr_amd_intersect.size());
  static const auto AMDS = Amd(0, true);
  static const auto AMDS_STRICT = Amd(0, false);
  static const auto SKIES = SixSkies();
  auto ours = OURS;
  if (planted == Planted::VALID_HIT) {
    ours = WithAmdsValidHit();
  } else if (planted == Planted::THICKNESS) {
    ours = Compute(Compile(INTERSECT, "cs_5_0", {{" + 0.01f * length(ray)", ""}}));
  }
  const Scene scene = MakeScene(cell.shot);
  const Pass pass = MakePass(scene, cell.half_size);
  Start(cell.rays, true, cell.units);
  nv::Update(method, cell.quality, amd_settings);
  DrawReflections(scene, pass, cell.half_size);
  Unbind();
  auto& objects = Ours();
  const size_t now = amd::internal::state.now;
  const auto size = objects.radiance[now].size;
  const ComPtr<ID3D11Buffer> lighting = Constants(std::array<float, 48>{0.f, 0.f, -1.f});
  const auto matrices = Cameras(scene.camera.Get(), objects.settings.Get(), objects.last_camera.Get());
  const auto amd_constants = Constants(ConstantsFor(matrices, size, nv::internal::runtime.steps));
  const std::vector<ID3D11ShaderResourceView*> views = {objects.roughness[now].view.Get(), objects.depth[now].view.Get(), objects.normals[now].view.Get(),
                                                        objects.noise.view.Get(), scene.light.srv.Get(), Filtered(SKIES.Get()), white.Get(), objects.rays.view.Get()};
  struct Result {
    std::vector<std::array<float, 4>> light;
    std::vector<std::array<float, 2>> length;
  };
  const auto run = [&](ID3D11ComputeShader* shader, const std::vector<ID3D11Buffer*>& constants) {
    const LevelledTexture light = Texture(size, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const LevelledTexture length = Texture(size, DXGI_FORMAT_R32G32_FLOAT);
    context->CSSetSamplers(0, 1, linear_clamp.GetAddressOf());
    Dispatch(shader, constants, views, {Out(light), Out(length)}, size[0], size[1]);
    return Result{Read<std::array<float, 4>>(light.view.Get()), Read<std::array<float, 2>>(length.view.Get())};
  };
  const auto wrong_units = Constants(amd::internal::ShaderSettings{.view_size = cell.shot.view, .size = size, .buffers_scale = cell.half_size ? 0.5f : 1.f,
                                                                   .steps = nv::internal::runtime.steps, .samples_per_quad = cell.rays, .denoise = 1});
  const Result mine = run(ours.Get(), {scene.camera.Get(), (planted == Planted::UNITS) ? wrong_units.Get() : objects.settings.Get(), lighting.Get(), pass.constants.Get()});
  const Result amds = run(AMDS.Get(), {amd_constants.Get()});
  const Result strict = run(AMDS_STRICT.Get(), {amd_constants.Get()});
  size_t lit = 0;
  size_t met = 0;
  // AMD's untouched text stores no confidence: the light, whose sky and scene differ, and the length tell it.
  const auto different = [&](const Result& a, const Result& b, double step, int parts = 4) {
    size_t count = 0;
    for (size_t index = 0; index < a.light.size(); ++index) {
      bool same = true;
      for (int k = 0; k < parts; ++k) same = same && std::abs(double{a.light[index][k]} - b.light[index][k]) <= step * std::max(std::abs(double{b.light[index][k]}), 1e-3);
      count += same ? 0 : 1;
    }
    return count;
  };
  for (size_t index = 0; index < amds.light.size(); ++index) {
    lit += (amds.light[index][3] > 0.f) ? 1 : 0;
    met += (amds.light[index][0] > 1.5f || amds.light[index][1] > 1.5f) ? 1 : 0;
  }
  const size_t other = different(mine, amds, 1e-5);
  const size_t self = different(strict, amds, 1e-5);
  const size_t other_steps = different(mine, amds, 1. / 1024.);
  const size_t self_steps = different(strict, amds, 1. / 1024.);
  const size_t other_light = different(mine, amds, 1. / 1024., 3);
  const size_t self_light = different(strict, amds, 1. / 1024., 3);
  const std::string text = std::format("P1 {} at roughness {}, {} size, {} rays a quad, {} units a metre, {} steps{}: {} of {} lit pixels differ from AMD's ({:.4f} %), {} ({:.4f} %) of AMD's own without the optimizer; by a step of 16 bits {} and {}, the light alone {} and {}; {:.1f} % met something",
                                       cell.shot.name, cell.shot.roughness, cell.half_size ? "half" : "full", cell.rays, cell.units, nv::internal::runtime.steps,
                                       std::array{"", ", AMD's own valid_hit", ", told 1 unit a metre", ", as thick at the ray's end as at its start"}[static_cast<size_t>(planted)], other, lit, 100. * other / std::max<size_t>(lit, 1), self, 100. * self / std::max<size_t>(lit, 1), other_steps, self_steps, other_light, self_light, 100. * met / amds.light.size());
  if (met < amds.light.size() / 100) {
    std::printf("VOID %s\n", text.c_str());
    ++failures;
    return;
  }
  Bar(static_cast<double>(other) <= 1.1 * self && static_cast<double>(other_steps) <= 1.1 * self_steps && static_cast<double>(other_light) <= 1.1 * self_light, planted != Planted::NONE, text);
}

// F2 to F4.
void TestHaze(float yaw, bool half_size, float units) {
  using Float4 = std::array<float, 4>;
  static constexpr std::array<double, 3> SKY = {0.4, 0.6, 0.9};  // the cube's, above the horizon
  Scene scene = MakeScene(HazeShot(yaw, 0.f));
  scene.light = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, Float4{1.f, 1.f, 1.f, 1.f});
  const Pass pass = MakePass(scene, half_size);
  Start(4, true, units);
  NewFrame();
  DrawReflections(scene, pass, half_size);
  Unbind();
  const auto& objects = Ours();
  const size_t now = amd::internal::state.now;
  const auto size = objects.radiance[now].size;
  const ComPtr<ID3D11Buffer> lighting = Constants(std::array<float, 48>{0.f, 0.f, -1.f});
  struct Result {
    std::vector<Float4> light;
    std::vector<std::array<float, 2>> length;  // and the confidence
  };
  const auto run = [&](ID3D11ComputeShader* shader, const Haze& haze) {
    const LevelledTexture light = Texture(size, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const LevelledTexture length = Texture(size, DXGI_FORMAT_R32G32_FLOAT);
    context->CSSetSamplers(0, 1, linear_clamp.GetAddressOf());
    Dispatch(shader, {scene.camera.Get(), objects.settings.Get(), lighting.Get(), pass.constants.Get()},
             {objects.roughness[now].view.Get(), objects.depth[now].view.Get(), objects.normals[now].view.Get(), objects.noise.view.Get(), scene.light.srv.Get(),
              Filtered(cube.Get()), white.Get(), objects.rays.view.Get(), haze.numbers.Get(), haze.sky.Get()},
             {Out(light), Out(length)}, size[0], size[1]);
    return Result{Read<Float4>(light.view.Get()), Read<std::array<float, 2>>(length.view.Get())};
  };
  const auto ours = Compute(__ssr_amd_intersect.data(), __ssr_amd_intersect.size());
  const Haze haze = MakeHaze(Weather(1.f));
  const Result bare = run(ours.Get(), {});
  const Result hazed = run(ours.Get(), haze);
  const double bar = half_size ? 0.012 : 0.008;
  const auto judge = [&](const Result& result) {
    return JudgeHaze(scene.shot, half_size, 1.f, bar, [&](size_t index, const Between& between) {
      const double confidence = result.length[index][1];
      if (confidence <= 0.) return -1.;
      std::array<double, 3> truth = {};
      for (int k = 0; k < 3; ++k) truth[k] = SKY[k] + confidence * (between.left + between.own[k] - SKY[k]);
      return Apart({result.light[index][0], result.light[index][1], result.light[index][2]}, truth);
    });
  };
  const std::string where = std::format("{} size, turned by {} degrees, {} units a metre", half_size ? "half" : "full", yaw, units);
  const auto say = [&](const std::string& name, const HazeJudged& judged) {
    return std::format("{}, {}: {:.4f} % of {} hits within {:.1f} %, the middle error {:.3f} %", name, where, judged.Share(), judged.count, 100. * bar, 100. * judged.middle);
  };
  const HazeJudged judged = judge(hazed);
  Bar(judged.Passes(), false, say("F2 the haze", judged));
  const std::function<bool(size_t)> no_hit = [&bare](size_t index) { return bare.length[index][1] <= 0.f; };
  const std::function<bool(size_t)> hit = [&bare](size_t index) { return bare.length[index][1] > 0.f; };
  const size_t touched = DifferentTexels(bare.light, hazed.light, no_hit);
  const size_t unmarked = DifferentTexels(bare.light, run(ours.Get(), MakeHaze(Weather(1.f, false))).light, [](size_t) { return true; });
  // The bits: AMD's length of a ray that met nothing may be no number.
  const size_t lengths = DifferentTexels(bare.length, hazed.length, [](size_t) { return true; });
  Bar(touched == 0 && lengths == 0, false, std::format("F3 {}: {} pixels without a hit changed, {} lengths", where, touched, lengths));
  Bar(unmarked == 0, false, std::format("F4 {}: {} pixels changed by numbers without the mark", where, unmarked));
  if (half_size || yaw == 0.f) return;

  using Files = std::map<std::string, std::string>;
  const auto planted = [](const Files& files, const std::vector<std::pair<std::string, std::string>>& change = {}) { return Compute(Compile(INTERSECT, "cs_5_0", change, files)); };
  constexpr char SCENE[] = "ssr_amd_scene.hlsli";
  if (units != 1.f) {
    const HazeJudged metres = judge(run(planted({Changed(SCENE, "place.xyz / place.w * g_units_per_metre", "place.xyz / place.w")}).Get(), haze));
    Bar(metres.Escapes(), true, say("F2 WIRING: AMD's metres not turned into the map's units", metres));
    return;
  }
  const HazeJudged no_eye = judge(run(planted({Changed(SCENE, "return camera_position + place.xyz", "return place.xyz")}).Get(), haze));
  Bar(no_eye.Escapes(), true, say("F2 WIRING: the eye's place left out", no_eye));
  const size_t mixed = DifferentTexels(bare.light, run(planted({}, {{"float4(value.rgb, (g_denoise", "float4(ThroughHaze(value.rgb, own_place, own_place + float3(0.f, 0.f, value.w * g_units_per_metre)), (g_denoise"}}).Get(), haze).light, no_hit);
  Bar(mixed < 100000, true, std::format("F3 the haze on AMD's finished mix, {}: {} pixels without a hit changed", where, mixed));
  // Every hit's own pixel one of the sky's.
  const auto depth = Read<float>(objects.depth[now].view.Get());
  const size_t sky = static_cast<size_t>(std::ranges::find(depth, 0.f) - depth.begin());
  Must(sky < depth.size() ? S_OK : E_FAIL, "a pixel of the sky");
  const std::string first = "const float3 light = max(";
  const std::pair<std::string, std::string> nailed = {first, std::format("pixel.xy = int2({}, {});\n  {}", sky % size[0], sky / size[0], first)};
  const std::pair<std::string, std::string> no_test = {"if (t_pyramid.Load(int3(pixel.xy, 0)) <= 0.f)", "if (t_pyramid.Load(int3(pixel.xy, 0)) < -1.f)"};
  const auto shader = planted({}, {nailed});
  const size_t of_sky = DifferentTexels(run(shader.Get(), {}).light, run(shader.Get(), haze).light, hit);
  const auto untested = planted({}, {nailed, no_test});
  const size_t of_sky_untested = DifferentTexels(run(untested.Get(), {}).light, run(untested.Get(), haze).light, hit);
  const auto hits = std::ranges::count_if(bare.length, [](const std::array<float, 2>& length) { return length[1] > 0.f; });
  Bar(of_sky == 0 && hits > 100000, false, std::format("F3 {} hits on a pixel of the sky: {} changed", hits, of_sky));
  Bar(of_sky_untested == 0, true, std::format("F3 the sky's test at the hit left out: {} of {} changed", of_sky_untested, hits));
}

// Which pixels trace, by the rule.
void TestClassify(const MarchCell& cell) {
  const Scene scene = MakeScene(cell.shot);
  const Pass pass = MakePass(scene, cell.half_size);
  Start(cell.rays, true);
  NewFrame();
  DrawReflections(scene, pass, cell.half_size);
  Unbind();
  auto& objects = Ours();
  // The second frame reads the first's variance: some of it made 0, so that both ways are there.
  const size_t first = amd::internal::state.now;
  const auto size = objects.radiance[first].size;
  std::vector<uint16_t> variance(size_t{size[0]} * size[1]);
  for (size_t index = 0; index < variance.size(); ++index) variance[index] = ((index * 2654435761u) >> 13) % 3 == 0 ? 0x3800 : 0;
  ComPtr<ID3D11Resource> texture;
  objects.variance[first].view->GetResource(texture.GetAddressOf());
  context->UpdateSubresource(texture.Get(), 0, nullptr, variance.data(), size[0] * 2, 0);
  NewFrame();
  DrawReflections(scene, pass, cell.half_size);
  Unbind();
  const size_t now = amd::internal::state.now;
  const auto roughness = Read<uint8_t>(objects.roughness[now].view.Get());
  const auto depth = Read<float>(objects.depth[now].view.Get());
  const auto rays = Read<uint8_t>(objects.rays.view.Get());
  const auto tiles = Read<uint8_t>(objects.tiles.view.Get());
  const auto at = [&size](UINT x, UINT y) { return size_t{y} * size[0] + x; };
  const auto denoised = [&](UINT x, UINT y) { return x < size[0] && y < size[1] && depth[at(x, y)] > 0.f && roughness[at(x, y)] < 51; };
  const auto mirror = [&](UINT x, UINT y) { return roughness[at(x, y)] == 0; };
  const auto base = [&](UINT x, UINT y) { return cell.rays == 4 || (cell.rays == 2 ? ((x ^ y) & 1u) == 0u : ((x | y) & 1u) == 0u); };
  const auto traced = [&](UINT x, UINT y) { return denoised(x, y) && (mirror(x, y) || base(x, y) || variance[at(x, y)] != 0); };
  const auto wants = [&](UINT x, UINT y) { return denoised(x, y) && !mirror(x, y) && !traced(x, y); };
  size_t wrong = 0;
  size_t count = 0;
  size_t copies = 0;
  size_t wrong_tiles = 0;
  for (UINT y = 0; y < size[1]; ++y) {
    for (UINT x = 0; x < size[0]; ++x) {
      uint32_t expected = 0;
      if (traced(x, y)) {
        expected = 1;
        if (base(x, y) && cell.rays != 4) expected |= wants(x ^ 1, y) ? 2 : 0;
        if (base(x, y) && cell.rays == 1) expected |= (wants(x, y ^ 1) ? 4 : 0) | (wants(x ^ 1, y ^ 1) ? 8 : 0);
      }
      count += expected != 0 ? 1 : 0;
      copies += expected > 1 ? 1 : 0;
      wrong += (rays[at(x, y)] != expected) ? 1 : 0;
      if (x % 8 == 0 && y % 8 == 0) {
        bool any = false;
        for (UINT down = 0; down < 8; ++down) {
          for (UINT across = 0; across < 8; ++across) any = any || denoised(x + across, y + down);
        }
        wrong_tiles += (tiles[size_t{y / 8} * ((size[0] + 7) / 8) + x / 8] != (any ? 1 : 0)) ? 1 : 0;
      }
    }
  }
  Bar(wrong == 0 && wrong_tiles == 0 && count > 10000, false,
      std::format("P1c {} at roughness {}, {} size, {} rays a quad: {} pixels and {} tiles otherwise than the rule; {:.1f} % trace, {} rays light a neighbour too", cell.shot.name, cell.shot.roughness,
                  cell.half_size ? "half" : "full", cell.rays, wrong, wrong_tiles, 100. * count / rays.size(), copies));
}

// AMD's denoiser with the test's own textures, in the order of AMD's 1.3 sample [SSSR.cpp:1115-1170]. `of_sdk`: as the SDK 1.1.4's host
// binds them, the last frame's average for the last two passes.
struct Denoiser {
  std::array<ComPtr<ID3D11ComputeShader>, 4> shaders;
  std::array<LevelledTexture, 2> depth, normals, roughness, radiance, variance, samples, average;
  LevelledTexture reprojected, lengths;

  Denoiser(std::array<UINT, 2> size, bool optimized) {
    static std::map<std::pair<int, bool>, ComPtr<ID3D11ComputeShader>> compiled;
    for (int pass = 0; pass < 4; ++pass) {
      auto& shader = compiled[{pass, optimized}];
      if (!shader) shader = Amd(pass, optimized);
      shaders[pass] = shader;
    }
    for (int index = 0; index < 2; ++index) {
      depth[index] = Texture(size, DXGI_FORMAT_R32_FLOAT);
      normals[index] = Texture(size, normal_format);
      roughness[index] = Texture(size, DXGI_FORMAT_R8_UNORM);
      radiance[index] = Texture(size, DXGI_FORMAT_R16G16B16A16_FLOAT);
      variance[index] = Texture(size, DXGI_FORMAT_R16_FLOAT);
      samples[index] = Texture(size, DXGI_FORMAT_R16_FLOAT);
      average[index] = Texture({(size[0] + 7) / 8, (size[1] + 7) / 8}, DXGI_FORMAT_R11G11B10_FLOAT);
    }
    reprojected = Texture(size, DXGI_FORMAT_R16G16B16A16_FLOAT);
    lengths = Texture(size, DXGI_FORMAT_R32G32_FLOAT);
    // The first frame reads the last one's: a new texture may hold an old one's memory.
    constexpr std::array<FLOAT, 4> NONE = {};
    for (const auto* pair : {&depth, &normals, &roughness, &radiance, &variance, &samples, &average}) {
      for (const auto& texture : *pair) context->ClearUnorderedAccessViewFloat(Out(texture), NONE.data());
    }
  }

  // Frame `frame` (from 0) of what the host was given. The rays' list and the random pairs are the host's (P1c, P0n).
  const LevelledTexture& Run(uint32_t frame, const Scene& scene, ID3D11Buffer* constants, ID3D11ShaderResourceView* sky, bool of_sdk = false, bool old_place = false) {
    const auto& host = Ours();
    const size_t of_host = amd::internal::state.now;
    const size_t now = frame & 1u;
    const size_t last = now ^ 1u;
    const auto [width, height] = radiance[now].size;
    const auto& light_around = average[of_sdk ? last : now];
    const auto copy = [](const LevelledTexture& to, const LevelledTexture& from) {
      ComPtr<ID3D11Resource> target;
      ComPtr<ID3D11Resource> source;
      to.view->GetResource(target.GetAddressOf());
      from.view->GetResource(source.GetAddressOf());
      context->CopySubresourceRegion(target.Get(), 0, 0, 0, 0, source.Get(), 0, nullptr);
    };
    copy(depth[now], host.depth[of_host]);
    copy(normals[now], host.normals[of_host]);
    copy(roughness[now], host.roughness[of_host]);
    if (old_place) {
      copy(depth[last], host.depth[of_host]);
      copy(normals[last], host.normals[of_host]);
      copy(roughness[last], host.roughness[of_host]);
    }
    constexpr std::array<FLOAT, 4> NONE = {};
    context->ClearUnorderedAccessViewFloat(Out(radiance[now]), NONE.data());
    context->CSSetSamplers(0, 1, linear_clamp.GetAddressOf());
    const auto read = [](const LevelledTexture& texture) { return texture.view.Get(); };
    Dispatch(shaders[0].Get(), {constants},
             {read(roughness[now]), host.depth[of_host].view.Get(), read(normals[now]), host.noise.view.Get(), scene.light.srv.Get(), sky, nullptr, host.rays.view.Get()},
             {Out(radiance[now]), Out(lengths)}, width, height);
    Dispatch(shaders[1].Get(), {constants},
             {read(roughness[now]), host.tiles.view.Get(), read(depth[now]), read(normals[now]), read(roughness[last]), read(depth[last]), read(normals[last]),
              read(radiance[now]), read(radiance[last]), read(variance[last]), read(samples[last])},
             {Out(reprojected), Out(average[now]), Out(variance[now]), Out(samples[now])}, width, height);
    Dispatch(shaders[2].Get(), {constants},
             {read(roughness[now]), host.tiles.view.Get(), read(depth[now]), read(normals[now]), read(radiance[now]), read(variance[now]), read(light_around)},
             {Out(radiance[last]), Out(variance[last])}, width, height);
    Dispatch(shaders[3].Get(), {constants},
             {read(roughness[now]), host.tiles.view.Get(), read(radiance[last]), read(reprojected), read(variance[last]), read(samples[last]), read(light_around)},
             {Out(radiance[now]), Out(variance[now])}, width, height);
    return radiance[now];
  }
};

// Two halves' distance in steps of their format.
int Steps(uint16_t a, uint16_t b) {
  const auto order = [](uint16_t half) { return ((half & 0x8000u) != 0u) ? -static_cast<int>(half & 0x7FFFu) : static_cast<int>(half); };
  return std::abs(order(a) - order(b));
}

void TestDenoiser(bool half_size) {
  constexpr uint32_t FRAMES = 32;
  Start(1, true);
  std::optional<Denoiser> amds;
  std::optional<Denoiser> strict;
  double worst_share = 0.;
  double worst_self = 0.;
  size_t wrong_marks = 0;
  bool passed = true;
  size_t least = SIZE_MAX;
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    const Scene scene = MakeScene({.name = "walk", .eye = {0.12f * frame, 8.f + 0.01f * frame, 0.2f * frame}, .yaw = 0.15f * frame, .roughness = 0.35f});
    const Pass pass = MakePass(scene, half_size);
    NewFrame();
    const bool drawn = DrawReflections(scene, pass, half_size);
    Unbind();
    const auto& host = Ours();
    const size_t now = amd::internal::state.now;
    const auto size = host.radiance[now].size;
    if (!amds) {
      amds.emplace(size, true);
      strict.emplace(size, false);
    }
    // The host kept this frame's camera already: the last one is the test's.
    static ComPtr<ID3D11Buffer> last_camera;
    if (frame == 0) last_camera = scene.camera;
    const auto constants = Constants(ConstantsFor(Cameras(scene.camera.Get(), host.settings.Get(), last_camera.Get()), size, 128));
    last_camera = scene.camera;
    const auto ours = Read<std::array<uint16_t, 4>>(host.radiance[now].view.Get());
    ID3D11ShaderResourceView* const sky = Filtered(cube.Get());
    const auto hers = Read<std::array<uint16_t, 4>>(amds->Run(frame, scene, constants.Get(), sky).view.Get());
    const auto other = Read<std::array<uint16_t, 4>>(strict->Run(frame, scene, constants.Get(), sky).view.Get());
    const auto roughness = Read<uint8_t>(host.roughness[now].view.Get());
    size_t shown = 0;
    size_t apart = 0;
    size_t self = 0;
    for (size_t index = 0; index < ours.size(); ++index) {
      const bool glossy = roughness[index] < 51;
      wrong_marks += (ours[index][3] != (glossy ? 0x3C00 : 0)) ? 1 : 0;
      if (!glossy) continue;
      ++shown;
      int most = 0;
      int most_self = 0;
      for (int k = 0; k < 3; ++k) {
        most = std::max(most, Steps(ours[index][k], hers[index][k]));
        most_self = std::max(most_self, Steps(other[index][k], hers[index][k]));
      }
      apart += (most > 1) ? 1 : 0;
      self += (most_self > 1) ? 1 : 0;
    }
    const double share = 100. * apart / std::max<size_t>(shown, 1);
    const double self_share = 100. * self / std::max<size_t>(shown, 1);
    passed = passed && drawn && static_cast<double>(apart) <= 1.1 * self;
    worst_share = std::max(worst_share, share);
    worst_self = std::max(worst_self, self_share);
    least = std::min(least, shown);
    if (frame % 8 == 7) std::printf("  frame %u: %.4f %% apart from AMD's, %.4f %% of AMD's own without the optimizer\n", frame, share, self_share);
  }
  Bar(passed && wrong_marks == 0 && least > 100000, false,
      std::format("P2 {} size, 32 frames of a moving camera: at most {:.4f} % of the pixels over one step from AMD's own denoiser, {:.4f} % of AMD's own without the optimizer; {} marks wrong; {} pixels at least", half_size ? "half" : "full",
                  worst_share, worst_self, wrong_marks, least));

  // P2m: the last frame's reprojection again, with the camera's motion given as an upscaler's (pixels, 16 bits).
  auto& host = Ours();
  const size_t now = amd::internal::state.now;
  const size_t last = now ^ 1u;
  const auto size = host.radiance[now].size;
  const Scene scene = MakeScene({.name = "walk", .eye = {0.12f * (FRAMES - 1), 8.f + 0.01f * (FRAMES - 1), 0.2f * (FRAMES - 1)}, .yaw = 0.15f * (FRAMES - 1), .roughness = 0.35f});
  const Scene before = MakeScene({.name = "walk", .eye = {0.12f * (FRAMES - 2), 8.f + 0.01f * (FRAMES - 2), 0.2f * (FRAMES - 2)}, .yaw = 0.15f * (FRAMES - 2), .roughness = 0.35f});
  constexpr char MOTION[] = "cbuffer a : register(b0) { float4x4 now : packoffset(c21); } cbuffer b : register(b1) { float4x4 last : packoffset(c9); }"
                            "Texture2D<float> depth : register(t0); RWTexture2D<float2> motion : register(u0);"
                            "[numthreads(8, 8, 1)] void main(uint2 p : SV_DispatchThreadID) { float2 uv = (p + 0.5f) / float2(3840, 2160);"
                            "float4 w = mul(float4(uv * float2(2, -2) + float2(-1, 1), depth.Load(int3(p, 0)), 1), now); float4 c = mul(w / w.w, last);"
                            "motion[p] = (c.xy / c.w * float2(0.5f, -0.5f) + 0.5f - uv) * float2(3840, 2160); }";
  ComPtr<ID3DBlob> code;
  Must(D3DCompile(MOTION, sizeof(MOTION) - 1, nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, code.GetAddressOf(), nullptr), "the motion");
  const Surface motion = Storage(W, H, DXGI_FORMAT_R16G16_FLOAT);
  Dispatch(Compute(code).Get(), {scene.camera.Get(), before.camera.Get()}, {scene.depth.srv.Get()}, {motion.uav.Get()}, W, H);
  const auto reproject = Compute(__ssr_amd_reproject.data(), __ssr_amd_reproject.size());
  std::array<std::vector<std::array<uint16_t, 4>>, 2> results;
  for (const uint32_t given : {0u, 1u}) {
    const amd::internal::ShaderSettings settings = {.view_size = {W, H}, .size = size, .buffers_scale = half_size ? 0.5f : 1.f, .denoise = 1, .has_motion = given};
    const std::array<LevelledTexture, 4> out = {Texture(size, DXGI_FORMAT_R16G16B16A16_FLOAT), Texture({(size[0] + 7) / 8, (size[1] + 7) / 8}, DXGI_FORMAT_R11G11B10_FLOAT),
                                                Texture(size, DXGI_FORMAT_R16_FLOAT), Texture(size, DXGI_FORMAT_R16_FLOAT)};
    context->CSSetSamplers(0, 1, linear_clamp.GetAddressOf());
    // The newest picture stands as the history: only the ways to it are compared.
    Dispatch(reproject.Get(), {scene.camera.Get(), Constants(settings).Get(), nullptr, nullptr, before.camera.Get()},
             {host.roughness[now].view.Get(), host.tiles.view.Get(), host.depth[now].view.Get(), host.normals[now].view.Get(), host.roughness[last].view.Get(),
              host.depth[last].view.Get(), host.normals[last].view.Get(), host.radiance[last].view.Get(), host.radiance[now].view.Get(), host.variance[now].view.Get(),
              host.samples[now].view.Get(), motion.srv.Get()},
             {Out(out[0]), Out(out[1]), Out(out[2]), Out(out[3])}, size[0], size[1]);
    results[given] = Read<std::array<uint16_t, 4>>(out[0].view.Get());
  }
  size_t judged = 0;
  size_t close = 0;
  for (size_t index = 0; index < results[0].size(); ++index) {
    const float truth = Half(results[0][index][0]);
    if (truth <= 0.f) continue;
    ++judged;
    close += (std::abs(Half(results[1][index][0]) / truth - 1.f) <= 0.01f) ? 1 : 0;
  }
  Bar(judged > 100000 && close >= 0.99 * judged, false,
      std::format("P2m {} size, an upscaler's motion: {:.3f} % of {} pixels' last light within 1 % of the camera's way", half_size ? "half" : "full", 100. * close / std::max<size_t>(judged, 1), judged));
}

// P2c.
void TestCut(bool half_size, float roughness) {
  using Picture = std::vector<std::array<uint16_t, 4>>;
  static constexpr std::array<float, 4> ROOM = {0.4f, 0.6f, 0.9f, 1.f};  // the cube's
  Start(1, true);
  const Scene scene = MakeScene({.name = "cut", .roughness = roughness});
  const Pass pass = MakePass(scene, half_size);
  const auto draw = [&](bool cut) {
    twattila::camera_cut::frame_cut.store(cut);
    NewFrame();
    DrawReflections(scene, pass, half_size);
    twattila::camera_cut::frame_cut.store(false);
    Unbind();
    return Read<std::array<uint16_t, 4>>(Ours().radiance[amd::internal::state.now].view.Get());
  };
  // The old place has another light: a history that stays shows it.
  const auto old_place = [&] {
    constexpr std::array<float, 4> OLD_LIGHT = {4.f, 6.f, 9.f, 1.f};
    context->ClearUnorderedAccessViewFloat(scene.light.uav.Get(), OLD_LIGHT.data());
    for (int frame = 0; frame < 3; ++frame) draw(false);
    context->ClearUnorderedAccessViewFloat(scene.light.uav.Get(), ROOM.data());
  };
  // AMD's own first frame over the rays of the host's last one: by each host's order, and with the surfaces of the frame before.
  const auto hers_now = [&](bool optimized, bool of_sdk, bool surfaces_kept) -> Picture {
    const auto size = Ours().radiance[0].size;
    const auto constants = Constants(ConstantsFor(Cameras(scene.camera.Get(), Ours().settings.Get(), scene.camera.Get()), size, 128));
    Denoiser denoiser(size, optimized);
    return Read<std::array<uint16_t, 4>>(denoiser.Run(0, scene, constants.Get(), Filtered(cube.Get()), of_sdk, surfaces_kept).view.Get());
  };
  struct Seen {
    size_t shown = 0;
    size_t apart = 0;  // from AMD's own by more than one step of 16 bits
    double mean = 0.;  // of the room's light
  };
  std::vector<uint8_t> gloss;
  const auto judge = [&gloss](const Picture& picture, const Picture& truth) {
    Seen seen;
    for (size_t index = 0; index < picture.size(); ++index) {
      if (gloss[index] >= 51) continue;
      int most = 0;
      for (int k = 0; k < 3; ++k) {
        most = std::max(most, Steps(picture[index][k], truth[index][k]));
        seen.mean += Half(picture[index][k]) / ROOM[k] / 3.;
      }
      ++seen.shown;
      seen.apart += (most > 1) ? 1 : 0;
    }
    seen.mean /= static_cast<double>(std::max<size_t>(seen.shown, 1));
    return seen;
  };
  old_place();
  Paint(Filtered(cube.Get()), [](UINT) { return Rgba{ROOM[0], ROOM[1], ROOM[2], 0.f}; });  // below the horizon too
  const auto untold = draw(false);
  gloss = Read<uint8_t>(Ours().roughness[amd::internal::state.now].view.Get());
  const Picture hers_untold = hers_now(true, false, false);
  const Seen not_told = judge(untold, hers_untold);
  const size_t self_untold = judge(hers_now(false, false, false), hers_untold).apart;
  old_place();
  const auto cut = draw(true);
  const Picture hers = hers_now(true, false, false);
  const size_t self = judge(hers_now(false, false, false), hers).apart;
  const Seen of_sdk = judge(hers_now(true, true, false), hers);
  const Seen surfaces_kept = judge(hers_now(true, false, true), hers);
  const double next = judge(draw(false), hers).mean;
  const auto row = [&](const char* whose, const Seen& seen, size_t of_self, bool must_fail) {
    Bar(seen.shown > 100000 && static_cast<double>(seen.apart) <= 1.1 * static_cast<double>(of_self) && seen.mean >= next - 1. / 64., must_fail,
        std::format("P2c {} size, roughness {}, the frame of a camera cut{}: {} of {} pixels over one step from AMD's own first frame, {} of AMD's own without the optimizer; {:.3f} of the room's light, the next frame {:.3f}",
                    half_size ? "half" : "full", roughness, whose, seen.apart, seen.shown, of_self, seen.mean, next));
  };
  row("", judge(cut, hers), self, false);
  row(", AMD's own as the SDK's host binds it", of_sdk, self, true);
  row(", the old place's surfaces kept", surfaces_kept, self, true);
  row(", the cut not told to the pass", not_told, self_untold, true);
  Off();
}

// The half-size picture over the game's, by the game's second blur as the add-on's hook draws it.
void TestOverlay() {
  const auto game_code = ReadFile(game_folder + "/0x81D33CEF.ps_4_0.cso");
  const auto game_blur = Pixel(game_code.data(), game_code.size());
  const Scene scene = MakeScene({.name = "overlay", .view = {2573, 1447}, .kind = 2, .yaw = 50.f, .roughness = 0.4f});
  const Pass pass = MakePass(scene, true);
  Start(1, true);
  NewFrame();
  DrawReflections(scene, pass, true);
  Unbind();
  const auto& picture = Ours().radiance[amd::internal::state.now];
  const auto [width, height] = picture.size;
  // The G-buffer: stripes smoother and rougher than the threshold, water; the picture: noise, on two texels of three.
  constexpr std::array<uint32_t, 4> GLOSS = {81, 55, 255, 40};  // roughness 0.4, 0.5, a mirror: 1 - the gloss as its texture stores it
  std::vector<uint32_t> normal(size_t{W} * H), material(size_t{W} * H);
  uint32_t noise = 1;
  const auto next = [&noise] { return (noise = noise * 1664525u + 1013904223u) >> 16; };
  for (size_t index = 0; index < normal.size(); ++index) {
    const size_t stripe = (index / W / 16) % 4;
    normal[index] = 0x0080FF80u | (GLOSS[stripe] << 24);
    material[index] = 0x00C08040u | ((stripe == 3) ? 0x04000000u : 0u);  // the rough stripe is water
  }
  const Surface gbuffer_normal = MakeSurface(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, 0, normal.data(), 4);
  const Surface gbuffer_material = MakeSurface(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, 0, material.data(), 4);
  std::vector<std::array<uint16_t, 4>> texels(size_t{width} * height);
  for (auto& texel : texels) {
    const bool own = next() % 3 != 0;
    for (int k = 0; k < 3; ++k) texel[k] = static_cast<uint16_t>(0x3400 + next() % 0x1000);  // 0.25 to 4
    texel[3] = own ? 0x3C00 : 0;
  }
  ComPtr<ID3D11Resource> texture;
  picture.view->GetResource(texture.GetAddressOf());
  const std::vector<std::array<float, 4>> half_grey(size_t{W / 2} * (H / 2), {0.5f, 0.5f, 0.5f, 1.f});
  const std::vector<std::array<float, 2>> half_wide(half_grey.size(), {0.5f, 0.6f});
  const Surface pass_light = MakeSurface(W / 2, H / 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, half_grey.data(), 16);
  const Surface pass_parameters = MakeSurface(W / 2, H / 2, DXGI_FORMAT_R32G32_FLOAT, 0, half_wide.data(), 8);
  struct {
    int32_t flags = 0;
    float min_normal_dot = 0.98f;
    float min_depth = 0.5f;
    float buffers_scale = 0.5f;
  } const blur_constants;
  const auto constants = Constants(blur_constants);
  const auto draw = [&](const std::vector<std::array<uint16_t, 4>>& of) {
    context->UpdateSubresource(texture.Get(), 0, nullptr, of.data(), width * 8, 0);
    const Surface target = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
    context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
    BindTriangle(scene.shot.view);
    const std::array<ID3D11ShaderResourceView*, 6> views = {gbuffer_normal.srv.Get(), white.Get(), gbuffer_material.srv.Get(), scene.depth.srv.Get(), pass_light.srv.Get(), pass_parameters.srv.Get()};
    context->PSSetShaderResources(0, 6, views.data());
    std::array<ID3D11SamplerState*, 6> samplers = {};
    for (UINT slot = 0; slot < 6; ++slot) samplers[slot] = ((slot >= 4) ? linear_clamp : point_clamp).Get();
    context->PSSetSamplers(0, 6, samplers.data());
    const std::array<ID3D11Buffer*, 2> buffers = {scene.camera.Get(), constants.Get()};
    context->PSSetConstantBuffers(0, 2, buffers.data());
    context->PSSetConstantBuffers(13, 1, injected.GetAddressOf());
    context->PSSetShader(game_blur.Get(), nullptr, 0);
    BlurContext command = {.cmd_list = &commands, .matched_shader_hash = nv::BLUR_SHADERS[2]};
    const auto result = nv::internal::OnBlurDraw(command);
    context->Draw(3, 0);
    if (result.finalize_callback != nullptr) {
      result.finalize_callback(command, nullptr);
    } else {
      Bar(false, false, "P3 the hook did not take the blur");
    }
    Unbind();
    return Read<std::array<float, 4>>(target.srv.Get());
  };
  const auto mixed = draw(texels);
  auto same = texels;
  for (auto& texel : same) texel = {0x3C00, 0x3C00, 0x3C00, 0x3C00};
  const auto factor = draw(same);  // the light 1 everywhere: the pass's factor
  for (auto& texel : same) texel = {};
  const auto without = draw(same);
  const auto stencil = Read<std::array<uint8_t, 2>>(scene.stencil.srv.Get());
  std::array<size_t, 4> judged = {};
  size_t wrong = 0;
  size_t none = 0;
  for (UINT y = 0; y < scene.shot.view[1]; ++y) {
    const size_t stripe = (y / 16) % 4;
    for (UINT x = 0; x < scene.shot.view[0]; ++x) {
      const size_t index = size_t{y} * W + x;
      std::array<double, 3> expected = {without[index][0], without[index][1], without[index][2]};
      if (stencil[index][1] == 1u && stripe != 1) {
        const double across = (x + 0.5) / 2. - 0.5;
        const double down = (y + 0.5) / 2. - 0.5;
        const double part_x = across - std::floor(across);
        const double part_y = down - std::floor(down);
        std::array<double, 4> sum = {};
        for (int corner = 0; corner < 4; ++corner) {
          const int at_x = std::clamp(static_cast<int>(std::floor(across)) + (corner & 1), 0, static_cast<int>(width) - 1);
          const int at_y = std::clamp(static_cast<int>(std::floor(down)) + (corner >> 1), 0, static_cast<int>(height) - 1);
          const auto& texel = texels[size_t{static_cast<UINT>(at_y)} * width + at_x];
          if (texel[3] == 0) continue;
          const double weight = ((corner & 1) != 0 ? part_x : 1. - part_x) * ((corner >> 1) != 0 ? part_y : 1. - part_y);
          for (int k = 0; k < 3; ++k) sum[k] += weight * Half(texel[k]);
          sum[3] += weight;
        }
        if (sum[3] > 0.) {
          for (int k = 0; k < 3; ++k) expected[k] = sum[k] / sum[3] * factor[index][k];
          ++judged[stripe];
        } else {
          ++none;
        }
      }
      bool close = true;
      for (int k = 0; k < 3; ++k) close = close && std::abs(mixed[index][k] - expected[k]) <= 1e-3 * std::max(std::abs(expected[k]), 1e-3);
      wrong += close ? 0 : 1;
    }
  }
  Bar(wrong == 0 && judged[0] > 100000 && judged[2] > 100000 && judged[3] > 100000 && none > 1000, false,
      std::format("P3 half size over the game's at 67 %: {} pixels wrong; {} at roughness 0.4, {} mirrors, {} water with the method's light, {} between texels without", wrong, judged[0], judged[2], judged[3], none));
}

void TestLife() {
  const Scene scene = MakeScene({.name = "life", .roughness = 0.35f});
  const Scene small_scene = MakeScene({.name = "life", .view = {2560, 1440}, .textures = {2560, 1440}, .roughness = 0.35f});
  const std::array<Pass, 2> passes = {MakePass(scene, false), MakePass(scene, true)};
  const Pass small_pass = MakePass(small_scene, false);
  Start(1, true);
  NewFrame();
  DrawReflections(scene, passes[0], false);
  Unbind();
  Off();
  context->ClearState();
  context->Flush();
  const ULONG before = References(device.Get());
  bool all_ours = true;
  bool none_off = true;
  bool bindings = true;
  for (int turn = 0; turn < 20; ++turn) {
    method = (turn % 3 == 2) ? nv::Method::NVIDIA : nv::Method::AMD;
    const bool half_size = turn % 2 != 0;
    for (int frame = 0; frame < 2; ++frame) {
      NewFrame();
      all_ours = DrawReflections(scene, passes[turn % 2], half_size) && all_ours;
      all_ours = all_ours && (nv::internal::runtime.last_level == 0) == (method == nv::Method::AMD) && static_cast<bool>(Ours().device) == (method == nv::Method::AMD)
                 && static_cast<bool>(nv::internal::runtime.objects.chain.view) == (method == nv::Method::NVIDIA);
    }
    for (UINT slot = 0; slot < amd::internal::VIEWS; ++slot) {
      ComPtr<ID3D11ShaderResourceView> view;
      context->CSGetShaderResources(slot, 1, view.GetAddressOf());
      bindings = bindings && !view;
    }
    for (UINT slot = 0; slot < amd::internal::UAVS; ++slot) {
      ComPtr<ID3D11UnorderedAccessView> view;
      context->CSGetUnorderedAccessViews(slot, 1, view.GetAddressOf());
      bindings = bindings && !view;
    }
    Unbind();
    if (turn % 4 == 3) {
      Off();
      none_off = !DrawReflections(scene, passes[0], false) && none_off;
      Unbind();
    }
  }
  Off();
  context->ClearState();
  context->Flush();
  Bar(all_ours && none_off && bindings && References(device.Get()) == before, false,
      std::format("P4 20 switches: the row's method every time {}, off every time {}, the game's bindings back {}, references on the device {} before, {} after", all_ours, none_off, bindings, before, References(device.Get())));

  // The denoiser off after frames with it (Ray Reconstruction switched on): its textures and every last frame's go, the rays
  // stay lit; and back.
  Start(1, true);
  for (int frame = 0; frame < 3; ++frame) {
    NewFrame();
    DrawReflections(scene, passes[0], false);
  }
  const auto held = [] {
    const auto& objects = Ours();
    std::array<int, 2> count = {};  // the denoiser's alone, the last frame's of the others
    for (const auto* texture : {&objects.reprojected, &objects.motion, &objects.variance[0], &objects.variance[1], &objects.samples[0], &objects.samples[1], &objects.average[0], &objects.average[1]}) {
      count[0] += texture->view ? 1 : 0;
    }
    for (const auto* pair : {&objects.depth, &objects.normals, &objects.roughness, &objects.radiance}) count[1] += (*pair)[1].view ? 1 : 0;
    return count;
  };
  const auto with = held();
  amd_settings = {.samples_per_quad = 4, .denoise = false};
  NewFrame();
  const bool drawn_without = DrawReflections(scene, passes[0], false);
  const auto without = held();
  const auto rays = Read<std::array<uint16_t, 4>>(Ours().radiance[0].view.Get());
  const auto lit = std::ranges::count_if(rays, [](const std::array<uint16_t, 4>& texel) { return (texel[0] | texel[1] | texel[2]) != 0; });
  amd_settings = {.samples_per_quad = 1, .denoise = true};
  NewFrame();
  const bool drawn_again = DrawReflections(scene, passes[0], false);
  Unbind();
  Bar(drawn_without && drawn_again && with == std::array<int, 2>{8, 4} && without == std::array<int, 2>{0, 0} && held() == with && lit > 1000000, false,
      std::format("P4 the denoiser off and on again: its textures {} -> {} -> {}, last frame's {} -> {} -> {}, {} pixels lit without it", with[0], without[0], held()[0], with[1], without[1], held()[1], lit));

  // What a pass's seven histories are after it, by a mark planted in the last frame's that no scene has: a corner of the sky, where the
  // prefilter, which writes into the last frame's light and variance, leaves its tiles alone.
  using Mark = std::array<uint8_t, 16>;
  const auto histories = [] {
    const auto& objects = Ours();
    return std::array{&objects.radiance, &objects.variance, &objects.samples, &objects.average, &objects.depth, &objects.normals, &objects.roughness};
  };
  const auto corner = [](const LevelledTexture& texture) {
    ComPtr<ID3D11Resource> resource;
    texture.view->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> source;
    Must(resource.As(&source), "a texture");
    D3D11_TEXTURE2D_DESC desc = {};
    source->GetDesc(&desc);
    desc = {.Width = 16, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = desc.Format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Texture2D> staging;
    Must(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "a staging texture");
    constexpr D3D11_BOX CORNER = {.left = 0, .top = 0, .front = 0, .right = 16, .bottom = 1, .back = 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source.Get(), 0, &CORNER);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a read");
    Mark bytes = {};
    std::memcpy(bytes.data(), mapped.pData, bytes.size());
    context->Unmap(staging.Get(), 0);
    return bytes;
  };
  std::array<Mark, 7> marks = {};
  const auto plant = [&] {
    constexpr std::array<FLOAT, 4> MARK = {2.f, 2.f, 2.f, 2.f};
    const auto pairs = histories();
    for (size_t index = 0; index < pairs.size(); ++index) {
      const auto& texture = (*pairs[index])[amd::internal::state.now];
      context->ClearUnorderedAccessViewFloat(Out(texture), MARK.data());
      marks[index] = corner(texture);
    }
  };
  const auto kept = [&] {
    const auto pairs = histories();
    int count = 0;
    for (size_t index = 0; index < pairs.size(); ++index) count += (corner((*pairs[index])[amd::internal::state.now ^ 1u]) == marks[index]) ? 1 : 0;
    return count;
  };
  method = nv::Method::AMD;
  NewFrame();
  DrawReflections(scene, passes[0], false);
  Unbind();
  plant();
  NewFrame();
  DrawReflections(scene, passes[0], false);
  Unbind();
  const int joined = kept();
  plant();
  twattila::camera_cut::frame_cut.store(true);
  NewFrame();
  DrawReflections(scene, passes[0], false);
  twattila::camera_cut::frame_cut.store(false);
  Unbind();
  const int cut = kept();
  NewFrame();
  DrawReflections(scene, passes[0], false);
  Unbind();
  plant();
  NewFrame();  // a frame without the pass
  NewFrame();
  DrawReflections(scene, passes[0], false);
  Unbind();
  const int gap = kept();
  plant();
  NewFrame();
  const bool small_one = DrawReflections(small_scene, small_pass, false) && Ours().radiance[0].size == std::array<UINT, 2>{2560, 1440}
                         && Ours().depth[1].size == std::array<UINT, 2>{2560, 1440} && Ours().tiles.size == std::array<UINT, 2>{320, 180};
  const int new_size = kept();
  plant();
  const bool other_drawn = DrawReflections(scene, passes[0], false);
  Unbind();
  const int other_view = kept();
  plant();
  const bool twin_drawn = DrawReflections(scene, MakePass(scene, false), false);
  Unbind();
  const int twin_view = kept();
  plant();
  NewFrame();
  DrawReflections(scene, passes[0], false);
  Unbind();
  const int after_two = kept();
  Bar(joined == 7 && cut == 0 && gap == 0 && small_one && new_size == 0 && other_drawn && other_view == 0 && twin_drawn && twin_view == 0 && after_two == 0, false,
      std::format("P4 the history: of its 7 textures {} stay from frame to frame; {} at a camera cut, {} after a gap, {} at a new size (its textures' sizes {}), {} for another view of a frame, {} for one of the same size, {} behind them", joined, cut, gap,
                  new_size, small_one, other_view, twin_view, after_two));
  for (uint32_t frame = 0; frame <= nv::internal::IDLE_FRAMES; ++frame) NewFrame();
  const bool gone = !Ours().device && !nv::internal::runtime.objects.mark_rtv;
  NewFrame();
  const bool again = DrawReflections(scene, passes[0], false);
  Unbind();
  nv::OnDestroyDevice(&mock_device);
  context->ClearState();
  context->Flush();
  Bar(gone && again && References(device.Get()) == before && !Ours().device, false, std::format("P4 long without a pass: the memory back {}, made again {}; the device's end: nothing of ours left on it", gone, again));
}

void TestDistance(float units) {
  const Shot shot = {.name = "distance", .kind = 2, .eye = {0.f, 10.f, 0.f}, .yaw = 7.f, .pitch = 5.f, .roughness = 0.f};
  const Scene scene = MakeScene(shot);
  const auto depth = Read<float>(scene.depth.srv.Get());
  const Surface guide = Filled(DXGI_FORMAT_R32_FLOAT, 0.03f);
  const Matrix view = View(shot);
  for (const bool half_size : {false, true}) {
    const Surface distance = Storage(W, H, DXGI_FORMAT_R16_FLOAT);
    Start(4, false, units);
    NewFrame();
    DrawReflections(scene, MakePass(scene, half_size), half_size, distance.uav.Get(), guide.srv.Get());
    Unbind();
    const auto written = Read<uint16_t>(distance.srv.Get());
    size_t judged = 0;
    size_t good = 0;
    size_t nothing = 0;
    size_t nothing_far = 0;
    double worst = 0.;
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        const size_t index = size_t{y} * W + x;
        const float value = Half(written[index]);
        if (depth[index] >= 1.f) {
          ++nothing;
          nothing_far += (value == 65504.f) ? 1 : 0;
          continue;
        }
        if (half_size && (x % 2 != ((y / 2) & 1u) || y % 2 != ((x / 2) & 1u))) continue;  // a texel's own pixel alone
        if (value >= 65000.f) continue;
        // The floor's pixels, mirrored, meet the wall.
        const std::array<double, 3> along = {((x + 0.5) / W * 2. - 1.) / SCALE_X, (1. - (y + 0.5) / H * 2.) / SCALE_Y, 1.};
        std::array<double, 3> ray = {};
        for (int k = 0; k < 3; ++k) ray[k] = along[0] * view[k][0] + along[1] * view[k][1] + along[2] * view[k][2];
        if (ray[1] >= 0. || -10. / ray[1] * ray[2] >= 60.) continue;
        const double truth = (60. + 10. / ray[1] * ray[2]) / ray[2] * std::hypot(ray[0], ray[1], ray[2]);
        if (truth < 20. || truth > 60.) continue;
        ++judged;
        const double apart = std::abs(value / truth - 1.);
        good += (apart <= 0.005) ? 1 : 0;
        worst = std::max(worst, apart);
      }
    }
    Bar(judged > 10000 && good >= 0.99 * judged && nothing > 10000 && nothing == nothing_far, false,
        std::format("P6 distance, {} size, {} units a metre: {:.3f} % of {} hits 20 to 60 m away within 0.5 % (the worst {:.2f} %); 65504 on {} of {} of the sky", half_size ? "half" : "full", units,
                    100. * good / std::max<size_t>(judged, 1), judged, 100. * worst, nothing_far, nothing));
  }
}

void Report() {
  for (const std::array<UINT, 2> view : {std::array<UINT, 2>{W, H}, {W / 2, H / 2}}) {
    for (const float roughness : {0.03f, 0.35f}) {
      const Scene scene = MakeScene({.name = "time", .view = view, .roughness = roughness});
      for (const bool half_size : {false, true}) {
        const Pass pass = MakePass(scene, half_size);
        for (const uint32_t rays : {1u, 4u}) {
          double whole[2] = {};
          for (const bool denoise : {false, true}) {
            Start(rays, denoise);
            whole[denoise ? 1 : 0] = Milliseconds([&] {
              NewFrame();
              SetRenderSize(scene.shot);
              BindReflectionPass(scene, pass);
              nv::OnReflectionDraw(&commands, false);
              nv::OnReflectionDrawn(&commands, nullptr, nullptr, false);
            });
            Unbind();
          }
          double bytes = 0.;
          const auto add = [&bytes](const LevelledTexture& texture, double texel) {
            for (UINT level = 0; level < texture.level_views.size(); ++level) bytes += texel * std::max(texture.size[0] >> level, 1u) * std::max(texture.size[1] >> level, 1u);
          };
          const auto& objects = Ours();
          for (int index = 0; index < 2; ++index) {
            add(objects.depth[index], 4);
            add(objects.normals[index], 4);  // the game's format, 32 bits
            add(objects.roughness[index], 1);
            add(objects.radiance[index], 8);
            add(objects.variance[index], 2);
            add(objects.samples[index], 2);
            add(objects.average[index], 4);
          }
          add(objects.reprojected, 8);
          add(objects.motion, 4);
          add(objects.rays, 1);
          add(objects.tiles, 1);
          std::printf("COST %u x %u, roughness %.2f, %s size, %u rays a quad: %.3f ms, with the denoiser %.3f ms, %.0f MB\n", view[0], view[1], roughness, half_size ? "half" : "full", rays, whole[0], whole[1], bytes / 1048576.);
        }
      }
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) {
    std::printf("FAIL setup: tests.exe <repo root> <ffx_sssr_intersect.h> <Common.hlsl> <the game's .cso folder> [time]\n");
    return 1;
  }
  repo_root = argv[1];
  LoadAmd(argv[2], argv[3]);
  game_folder = argv[4];
  normal_format = DXGI_FORMAT_R16G16B16A16_UNORM;  // the passes write a history of the game's normals, whose format is of this kind
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  mock_device.native = device;
  commands.owner = &mock_device;
  commands.native = context;
  nv::blur_codes = {__0xAEA114D4, __0xEAF8F13B, __0x81D33CEF};
  MakeShared();
  if (argc > 5 && std::string(argv[5]) == "time") {
    Report();
    return 0;
  }
  if (argc > 5 && std::string(argv[5]) == "life") {
    TestLife();
    std::printf("LIFE: %d failed\n", failures);
    return failures;
  }
  TestCamera();
  TestNoise();
  TestInputs(false);
  TestInputs(true);
  const std::array<MarchCell, 11> cells = {{
      {.shot = {.name = "city", .roughness = 0.f}},
      {.shot = {.name = "city", .roughness = 0.2f}},
      {.shot = {.name = "field", .kind = 0, .roughness = 0.35f}, .rays = 2},
      {.shot = {.name = "field", .kind = 0, .roughness = 0.44f}, .rays = 4},
      {.shot = {.name = "field", .kind = 0, .roughness = 0.35f}, .half_size = true},
      {.shot = {.name = "field", .kind = 0, .roughness = 0.35f}},
      {.shot = {.name = "field", .kind = 0, .roughness = 0.f}, .half_size = true},
      {.shot = {.name = "turned", .yaw = 30.f, .roughness = 0.f}},
      {.shot = {.name = "waves", .kind = 3, .eye = {0.f, 10.f, 0.f}, .water = true}},
      {.shot = {.name = "campaign", .kind = 0, .roughness = 0.35f}, .units = 0.05f},
      {.shot = {.name = "few steps", .kind = 0, .roughness = 0.35f}, .quality = 0.25f},
  }};
  for (const auto& cell : cells) TestMarch(cell, Planted::NONE);
  TestMarch(cells.back(), Planted::VALID_HIT);
  TestMarch(cells[cells.size() - 2], Planted::UNITS);
  TestMarch(cells.back(), Planted::THICKNESS);
  for (const float quality : {0.25f, 1.f, 4.f}) TestSteps(quality, false);
  TestSteps(0.25f, true);
  TestClassify({.shot = {.name = "city", .view = {3837, 2155}, .roughness = 0.35f}, .rays = 1});
  TestClassify({.shot = {.name = "city", .roughness = 0.35f}, .half_size = true, .rays = 2});
  TestClassify({.shot = {.name = "city", .roughness = 0.35f}, .rays = 4});
  TestClassify({.shot = {.name = "city", .roughness = 0.f}, .rays = 1});
  for (const float yaw : {0.f, 60.f}) {
    for (const bool half_size : {false, true}) {
      for (const float units : {1.f, 0.04f}) TestHaze(yaw, half_size, units);
    }
  }
  Start(1, true);
  TestSkyBrightness();
  TestShineStrength();
  TestShineGamesLook();
  TestDenoiser(false);
  TestDenoiser(true);
  for (const bool half_size : {false, true}) {
    for (const float roughness : {0.35f, 0.1f, 0.f}) TestCut(half_size, roughness);
  }
  TestOverlay();
  TestLife();
  TestDistance(1.f);
  TestDistance(0.05f);
  std::printf("SSR AMD: %s (%d), device %s, peak private %.2f GB\n", failures == 0 ? "ALL PASSED" : "FAILED", failures,
              device->GetDeviceRemovedReason() == S_OK ? "alive" : "LOST", tw_test::PrivateGb(true));
  return failures;
}
