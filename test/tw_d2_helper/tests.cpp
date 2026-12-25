// Divinity 2's helper route on the GPU (src/games/divinity2originalsindefinitive/dlaa.hpp, ray_tracing.hpp), through the
// module's own hooks and the shaders the addon embeds (build\divinity2originalsindefinitive.include). The camera is R1b's
// PerView b12 (run_r1b_235909, the Arx city frame: View c0-3, Projection c4-7, ViewProjection c8-11 as rows acting on
// column vectors, ViewPos c12, ViewInfo c13 = far 100, near 1, then the size: here 3840 x 2160, the same 16:9 aspect).
// 1. The main camera's upload (map / unmap): noted (unjittered rows, ViewPos as the eye, near / far), jittered in place
//    (rows 0 and 1 of the projection and view-projection + row 3 x the jitter in clip units; everything else as it was),
//    the inverse of the jittered view-projection right (a point back from its jittered clip position; CONTROL: the
//    unjittered inverse misses it).
// 2. Left alone: an orthographic view, another aspect, a size not the display's, rows 8-11 not rows 4-7 x 0-3, a 192-byte
//    buffer, a read-only map, every row off. A 256-byte buffer is PerView too. UpdateSubresource: the jittered camera
//    uploaded instead (its last 16 bytes the game's), true returned; CONTROL: an orthographic one, false.
// 3. The jitter: 0 unless DLAA ran the frame presented; then Halton (2, 3) over 8 frames, centred, all distinct.
//    3b. A camera cut: told at the main view's first upload of a frame that jumped 60 m, kept for the frame, cleared at the
//    present (CONTROLS: 0.1 m a frame, the frame after the jump, a jump after a frame without the view: none).
//    3c. The textures' bias while results come: -1 under DLSS, -2 at Sharpest, 0 under XeSS, with the row off and without
//    a result; the main view's depth takes it (CONTROLS: the shadow atlas' size, no depth).
// 4. aa_dlaa_prepare / finish (TW_AA_FRAME_LINEAR: PPApplyLUT's input is the linear scene): a ground 15 m below the eye
//    drawn with the jittered camera, the camera 0.3 m away the frame before: the camera's motion against the CPU's
//    reprojection; the colour into BT.2020 as it is (CONTROL: not its square, Attila's 2.0 frame); finish(prepare) gives
//    the frame back.
// 5. The game's anti-aliasing under DLAA: SMAA's weights not drawn for the DLAA'd picture's size (CONTROL: another size,
//    the row off, no DLAA this frame); FXAA's input copied into its target bit for bit (CONTROL: another format: the
//    game's draw, its target untouched).
// 6. Ray tracing's writes: the traced visibility into the sun mask (R8, exact) and the AO texture (RGB10A2, within 0.6 of
//    a 10-bit step: the 5090 rounds to 0.54); the game's own PPApplyAO (0xF3A764F3, the census's bytes, argv[1])
//    reading that AO texture gives 1 - visibility in alpha (CONTROL: the texture before the write gives the game's AO);
//    rt_frame_sun takes PerFrame's column-major row 0 (CONTROL: its registers' first three floats point elsewhere).
// 7. The overlays (decals, the ground's surfaces, water) left out of the rays' scene by their shipped pixel shaders'
//    bytes (CONTROL: an opaque material's shader). Walls that open around a hidden character and the terrain's paint layers
//    (WHOLE_PIXEL_SHADERS, each a shipped pixel shader's CRC32) are taken into it whole, each draw anew (CONTROLS: without
//    their note rt_core's test leaves every one out; a surface stays out, a cut-out at t0 (0x197366AF) stays cut out).
// 8. Skip the Game's Shadow Maps: the draws into the cascades' atlas (learned at the replaced mask's draw) skipped under
//    the rays' sun (CONTROLS: another depth target, the row off, no trace this frame).
// 9. Path-Traced Ambient and Global Illumination against the game's DeferredSky (0x518005B9, the census's bytes): the
//    paths' sky (rt_sky through OnAmbientPass at the sky's draw) is each axis's light as the game lights a white
//    non-metal surface facing it (CONTROL: the opposite axis's), zeros without Path-Traced Ambient; under the paths' sky the
//    game's draw with the black cube gives no diffuse and the same specular bit for bit, its own cube bound again after
//    (CONTROL: Path-Traced Ambient off, the game's diffuse); rt_bounce_apply adds the resolved light times the game's own
//    diffuse factor (its o1 under a white cube: 0 on the sky and unlit pixels) and the strength, alpha kept, its
//    neighbours weighed in the world normal's plane (CONTROL: the view's rows transposed), under a denoiser its own texel
//    alone at Full (CONTROL: the 3 x 3 gather is another picture) and the gather at Half; the sun at the lighting's
//    display-size target (CONTROL: another size, nothing written); the G-buffer guides at the lighting draw: its diffuse
//    and specular colours the game's own o1 / o0 under white cubes (a per-pixel camera ray, a LUT ramp), the world normal
//    and roughness it lights with, NVIDIA's on the sky (diffuse 0.5, the rest 0), none (roughness 1) on unlit, once a frame (CONTROLS: F0 without the LUT, the rotation
//    instead of its transpose); the rays' reflections over the game's own IBL specular (o0) at the lighting draw: met
//    everywhere at the game's light gives o0 again, a share a of light 2 gives o0 x (1 + a), share 0 leaves it bit for
//    bit, Specular Occlusion alone dims it by the open share (CONTROL: the rotation transposed); DeferredSSR not drawn and
//    DeferredSSRCombine (0x0FA22D5A) replaced by its scene bit for bit under them (CONTROLS: the game's combine changes
//    the scene; the reflections off: both the game's). The guides before the trace (R-3049; bars before the first run, 12-25): Trace and
//    OnLighting over frames of two G-buffers: drawn into the last frame's textures whole and this frame's at the trace, not written again
//    at the lighting; the first frame, other textures, another table of the sky's and after a frame without a lighting draw: right at
//    the lighting. PLANTED FAULT, the last frame's G-buffer taken for this one's: seen at the trace, put right at the lighting.
// 10. GT-VBAO (screen_space.hpp) against the game's PPSAO_Reinterleave (0x2CA00ABD) and PPSAO_Blur (0x6FFB511E), the
//    census's bytes, on a scene through CITY's camera at 3840 x 2160 (the ground 15 m below the eye, a wall facing it): PPSAO's
//    four draws skipped, the reinterleave's draw with GT-VBAO's shader writes the game's own depth (green) in every pixel
//    and a visibility near 1 on open ground, dark in the corner; the game's shader and bindings back after; the game's blur
//    keeps them so (CONTROLS: GT-VBAO off, the game's reinterleave writes its slices' AO; the world normal in GBuffer1
//    (no View rotation) darkens open ground; the blur changed the texture).
// 11. GT-VBGI (screen_space.hpp OnLit, talesofarise_dlss/ue_light_bounce.hpp's passes on bounce_gbuffer.hlsli) on that
//    scene cast through the jittered camera the upload hook kept: the ground by a lit wall gets the wall's light in its
//    hue, nothing past the radius, alpha kept, the added light in the ratio of the ground's base colour bytes, none on
//    metal; a probe of bounce_gbuffer.hlsli through the camera OnLit uploaded: positions, normals, diffuse colour and
//    pixels per metre as cast, and with the camera moved a frame later the last frame's pixel and distance (CONTROLS: the
//    world normal in GBuffer1, Strength 0 and the rays' bounce leave the scene alone, the rows without the jitter, the
//    moved camera's own view-projection).
// 12. Bend (screen_space.hpp OnSunMaskDrawn, talesofarise_dlss/ue_screen_space_shadows.hpp's passes on ue_sss_depth /
//    ue_sss_setup) on that scene's device depth, PerView and PerFrame's sun: the sun behind the wall shadows the ground
//    by it in the mask, multiplied into the game's mask (half lit keeps half) (CONTROLS: the sun behind the camera
//    shadows nothing there, Bend off leaves the mask alone).
// 13. Through OnApplyLut and LightBounce, a helper of the test's own answering the bridge: the upscaler is told to start its
//    history again on the frame the camera jumped 60 m (CONTROLS: the first frame, a still camera, the frame after); NRD's
//    bounce goes on screen as it is (CONTROL: without NRD the average of two frames). The colour DLSS gets: the scene's
//    light as it is for every preset and Ray Reconstruction, its square root only for L and M with DLSS Square Root on.
// 14. Bloom (bloom.hpp and bloom00): the row multiplies the glow once, in the chain's last draw, onto that chain's scene
//    (CONTROLS: another chain's scene, the row in every pass).
// 15. Fog (fog.hpp): the row in the game's PerFrame upload, read by the game's DeferredFog (0xBEB56048) and a particle's
//    vertex shader (0xD25E3352): 1 - strength x (1 - the game's term) in both (CONTROLS: the game's numbers, the row at 1,
//    another buffer).
// 16. In-game Shadows or SSAO off (OnLighting, game_switches.hpp): the game's ClusteredLightingWithSSAO (0xA6E6A660) with its
//    switches off and nothing at t8 / t9 gives the light of the same pass handed the rays' sun and AO with its switches on,
//    the sky's light times the AO where PPApplyAO wasn't drawn; each alone; its b0, t8 and t9 bound again (CONTROLS: the
//    pass without the fix, a level without sun shadows and AO of its own, the rows off).
// 17. The outline mask of a hovered object under an upscaler (OnOutlineMask, outlines03) at 3840 x 2160 through the game's
//    own vertex shader (0xEE073E36), a body, an arm before it and a wall over a part: over the 8 jitters it stays where the
//    game draws it (0xA26714D6) without a jitter, under the EQUAL depth test and under X-ray, without a jitter bit for bit;
//    the game's viewport and depth state are back after it (CONTROLS: the game's own draw, the moved camera left in, the
//    pixel's own depth texel, y's sign turned, the EQUAL test kept).
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_guide_albedo.hpp"
#include "../tw_tiles.hpp"
#include "src/games/divinity2originalsindefinitive/bloom.hpp"
#include "src/games/divinity2originalsindefinitive/dlaa.hpp"
#include "src/games/divinity2originalsindefinitive/fog.hpp"
#include "src/games/divinity2originalsindefinitive/ray_tracing.hpp"
#include "src/games/divinity2originalsindefinitive/screen_space.hpp"
#include "src/games/divinity2originalsindefinitive/shared.h"
#include "test/tw_particle_history/mock_reshade.hpp"

// utils/settings.hpp's (the graphics page's modules through dlaa.hpp)
extern "C" __declspec(dllexport) const char* const NAME = "Divinity 2 helper test";

using Microsoft::WRL::ComPtr;
namespace dlaa = divinity2::dlaa;
namespace rays = divinity2::ray_tracing;
using PerView = std::array<float, 60>;

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

static std::mutex log_mutex;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::unique_lock lock(log_mutex);
  log_lines.emplace_back(message);
}

static_assert(sizeof(dlaa::internal::ShaderSettings) == 80, "aa.hlsli aa_settings");
static_assert(sizeof(dlaa::internal::TaaConstants) == 224, "aa.hlsli aa_taa");

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
// Items 10-12's wall scene was 256 x 144: its pixel counts and sums by the area (its radii are metres, as in the game).
constexpr int AREA_SCALE = (WIDTH / 256) * (HEIGHT / 144);

// R1b's PerView at EoCSight_HDR (traces/scene_hdr.txt line 3180), ViewInfo's size 3840 x 2160.
constexpr PerView CITY = {-0.896398544f, 0, 0.443248898f, 145.088867f, -0.31779936f, 0.697096646f, -0.642697334f, 256.272064f,
                          -0.308987319f, -0.716977239f, -0.62487644f, 279.228577f, 0, 0, 0, 1,
                          1.35799503f, 0, 0, 0, 0, 2.41421342f, 0, 0, 0, 0, 1.01010096f, -1.01010096f, 0, 0, 1, 0,
                          -1.21730483f, 0, 0.601929784f, 197.029968f, -0.767235458f, 1.68294013f, -1.55160856f, 618.695435f,
                          -0.312108397f, -0.724219382f, -0.631188273f, 281.03894f, -0.308987319f, -0.716977239f, -0.62487644f, 279.228577f,
                          297.778656f, 21.5541191f, 274.878235f, 2, 100, 1, static_cast<float>(WIDTH), static_cast<float>(HEIGHT),
                          4.66596508f, 1, 30, 17};

using Matrix = std::array<double, 16>;
static Matrix Rows(const float* values) {
  Matrix result = {};
  for (int index = 0; index < 16; ++index) result[index] = values[index];
  return result;
}
static Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix result = {};
  for (int row = 0; row < 4; ++row) {
    for (int column = 0; column < 4; ++column) {
      for (int k = 0; k < 4; ++k) result[(row * 4) + column] += a[(row * 4) + k] * b[(k * 4) + column];
    }
  }
  return result;
}
static Matrix Inverse(Matrix m) {
  Matrix inverse = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int row = column + 1; row < 4; ++row) {
      if (std::abs(m[(row * 4) + column]) > std::abs(m[(pivot * 4) + column])) pivot = row;
    }
    for (int index = 0; index < 4; ++index) {
      std::swap(m[(pivot * 4) + index], m[(column * 4) + index]);
      std::swap(inverse[(pivot * 4) + index], inverse[(column * 4) + index]);
    }
    const double scale = 1. / m[(column * 4) + column];
    for (int index = 0; index < 4; ++index) {
      m[(column * 4) + index] *= scale;
      inverse[(column * 4) + index] *= scale;
    }
    for (int row = 0; row < 4; ++row) {
      if (row == column) continue;
      const double factor = m[(row * 4) + column];
      for (int index = 0; index < 4; ++index) {
        m[(row * 4) + index] -= factor * m[(column * 4) + index];
        inverse[(row * 4) + index] -= factor * inverse[(column * 4) + index];
      }
    }
  }
  return inverse;
}
// Rows acting on a column vector (the game's dot products).
static std::array<double, 4> Apply(const Matrix& m, const std::array<double, 4>& v) {
  std::array<double, 4> result = {};
  for (int row = 0; row < 4; ++row) {
    for (int k = 0; k < 4; ++k) result[row] += m[(row * 4) + k] * v[k];
  }
  return result;
}

static mock::Device mock_device;
static mock::CommandList mock_list;

// The queue a present comes with: its device and immediate command list the mocks'.
struct TestQueue : reshade::api::command_queue {
  uint64_t get_native() const override { return mock_list.get_native(); }
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }
  void set_private_data(const uint8_t[16], const uint64_t) override {}
  reshade::api::device* get_device() override { return &mock_device; }
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return &mock_list; }
  void begin_debug_event(const char*, const float[4]) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4]) override {}
  bool wait(reshade::api::fence, uint64_t) override { return false; }
  bool signal(reshade::api::fence, uint64_t) override { return false; }
  uint64_t get_timestamp_frequency() const override { return 0; }
};
static TestQueue test_queue;
static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;

static ComPtr<ID3D11Buffer> MakeBuffer(UINT bytes, D3D11_USAGE usage) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = usage, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                                  .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC ? D3D11_CPU_ACCESS_WRITE : 0u)};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, buffer.GetAddressOf())));
  return buffer;
}

// An upload through the map / unmap hooks (the data the game wrote: `camera`, changed in place by the module).
static void Upload(ID3D11Buffer* buffer, PerView* camera, reshade::api::map_access access = reshade::api::map_access::write_discard) {
  void* data = camera->data();
  const reshade::api::resource resource = {reinterpret_cast<uint64_t>(buffer)};
  dlaa::internal::OnMapBufferRegion(&mock_device, resource, 0, UINT64_MAX, access, &data);
  dlaa::internal::OnUnmapBufferRegion(&mock_device, resource);
}

static ComPtr<ID3D11Texture2D> MakeTexture(UINT width, UINT height, DXGI_FORMAT format, UINT bind, const void* data = nullptr, UINT pitch = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data, .SysMemPitch = pitch};
  ComPtr<ID3D11Texture2D> texture;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, (data != nullptr ? &initial : nullptr), texture.GetAddressOf())));
  return texture;
}

template <typename T>
static std::vector<T> ReadBack(ID3D11Texture2D* texture, UINT width, UINT height) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())));
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
  std::vector<T> values(static_cast<size_t>(width) * height);
  for (UINT row = 0; row < height; ++row) {
    std::memcpy(&values[static_cast<size_t>(row) * width], static_cast<const std::byte*>(mapped.pData) + (row * mapped.RowPitch), width * sizeof(T));
  }
  context->Unmap(staging.Get(), 0);
  return values;
}

static float Half(uint16_t value) {
  const uint32_t sign = (value & 0x8000u) << 16;
  const uint32_t exponent = (value >> 10) & 0x1Fu;
  const uint32_t mantissa = value & 0x3FFu;
  const float result = (exponent == 0) ? std::ldexp(static_cast<float>(mantissa), -24)
                                       : std::ldexp(static_cast<float>(mantissa | 0x400u), static_cast<int>(exponent) - 25);
  return (sign != 0 ? -result : result);
}
static uint16_t ToHalf(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, 4);
  const uint16_t sign = static_cast<uint16_t>((bits >> 16) & 0x8000u);
  const int exponent = static_cast<int>((bits >> 23) & 0xFFu) - 127 + 15;
  if (exponent <= 0) return sign;
  return static_cast<uint16_t>(sign | (exponent << 10) | ((bits >> 13) & 0x3FFu));
}

static ComPtr<ID3D11ShaderResourceView> Srv(ID3D11Texture2D* texture) {
  ComPtr<ID3D11ShaderResourceView> view;
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, view.GetAddressOf())));
  return view;
}
static ComPtr<ID3D11UnorderedAccessView> Uav(ID3D11Texture2D* texture) {
  ComPtr<ID3D11UnorderedAccessView> view;
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(texture, nullptr, view.GetAddressOf())));
  return view;
}
static ComPtr<ID3D11RenderTargetView> Rtv(ID3D11Texture2D* texture) {
  ComPtr<ID3D11RenderTargetView> view;
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(texture, nullptr, view.GetAddressOf())));
  return view;
}

// A ground 15 m below CITY's eye and a wall facing the camera 2 m past where the screen's centre ray meets the ground,
// cast through `to_world` (a view-projection's inverse: as that camera drew it) at the pixels' centres: LinearizeDepth's
// view z / 100 (1: nothing), GBuffer1 as the game's G-buffer writes it (View's rows times the world normal,
// n.xy / (1 + n.z) x 0.281262308 + 0.5) and the world normal so encoded (no View rotation), each pixel's camera-space
// position and normal (View's), its distance from the wall (the ground's; -1 on the wall) and its kind (1 the ground 3 m
// or more from the wall, 2 within 0.25 m of the corner).
struct WallScene {
  std::vector<float> depth;
  std::vector<std::array<uint16_t, 2>> normals;
  std::vector<std::array<uint16_t, 2>> world_normals;
  std::vector<std::array<double, 3>> positions;
  std::vector<std::array<double, 3>> view_normals;
  std::vector<double> from_wall;
  std::vector<int> kind;
};

static WallScene BuildWallScene(const Matrix& to_world, UINT width, UINT height) {
  const size_t pixels = static_cast<size_t>(width) * height;
  WallScene scene = {.depth = std::vector<float>(pixels, 1.f), .normals = std::vector<std::array<uint16_t, 2>>(pixels),
                     .world_normals = std::vector<std::array<uint16_t, 2>>(pixels), .positions = std::vector<std::array<double, 3>>(pixels),
                     .view_normals = std::vector<std::array<double, 3>>(pixels), .from_wall = std::vector<double>(pixels, -1.),
                     .kind = std::vector<int>(pixels, 0)};
  const Matrix view = Rows(CITY.data());
  const std::array<double, 3> eye = {CITY[48], CITY[49], CITY[50]};
  const double ground_y = eye[1] - 15.;
  const auto ray_of = [&](double x, double y) {
    const auto near_point = Apply(to_world, {x, y, 0., 1.});
    const auto far_point = Apply(to_world, {x, y, 1., 1.});
    std::array<double, 3> direction = {};
    for (int k = 0; k < 3; ++k) direction[k] = (far_point[k] / far_point[3]) - (near_point[k] / near_point[3]);
    const double length = std::sqrt((direction[0] * direction[0]) + (direction[1] * direction[1]) + (direction[2] * direction[2]));
    for (double& value : direction) value /= length;
    return direction;
  };
  const double across_length = std::hypot(CITY[8], CITY[10]);
  const std::array<double, 3> across = {CITY[8] / across_length, 0., CITY[10] / across_length};
  const auto centre_ray = ray_of(0., 0.);
  const double centre_t = (ground_y - eye[1]) / centre_ray[1];
  std::array<double, 3> wall_point = {};
  for (int k = 0; k < 3; ++k) wall_point[k] = eye[k] + (centre_t * centre_ray[k]) + (2. * across[k]);
  const std::array<double, 3> wall_normal = {-across[0], 0., -across[2]};
  const auto dot3 = [](const std::array<double, 3>& a, const std::array<double, 3>& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
  for (UINT py = 0; py < height; ++py) {
    for (UINT px = 0; px < width; ++px) {
      const auto direction = ray_of(((px + .5) / width * 2.) - 1., 1. - ((py + .5) / height * 2.));
      double t = 1e30;
      std::array<double, 3> normal = {0., 1., 0.};
      if (direction[1] < 0.) t = (ground_y - eye[1]) / direction[1];
      const double facing = dot3(direction, wall_normal);
      bool on_wall = false;
      if (facing < 0.) {
        const double wall_t = dot3({wall_point[0] - eye[0], wall_point[1] - eye[1], wall_point[2] - eye[2]}, wall_normal) / facing;
        if (wall_t > 0. && wall_t < t) {
          t = wall_t;
          normal = wall_normal;
          on_wall = true;
        }
      }
      if (t > 1e29) continue;
      const std::array<double, 3> hit = {eye[0] + (t * direction[0]), eye[1] + (t * direction[1]), eye[2] + (t * direction[2])};
      const size_t at = (static_cast<size_t>(py) * width) + px;
      std::array<double, 3> view_normal = {};
      for (int row = 0; row < 3; ++row) {
        scene.positions[at][row] = (view[row * 4] * hit[0]) + (view[(row * 4) + 1] * hit[1]) + (view[(row * 4) + 2] * hit[2]) + view[(row * 4) + 3];
        view_normal[row] = (view[row * 4] * normal[0]) + (view[(row * 4) + 1] * normal[1]) + (view[(row * 4) + 2] * normal[2]);
      }
      scene.view_normals[at] = view_normal;
      scene.depth[at] = static_cast<float>(scene.positions[at][2] / 100.);
      const auto encode = [](const std::array<double, 3>& n) {
        return std::array<uint16_t, 2>{ToHalf(static_cast<float>((n[0] / (1. + n[2]) * 0.281262308) + .5)),
                                        ToHalf(static_cast<float>((n[1] / (1. + n[2]) * 0.281262308) + .5))};
      };
      scene.normals[at] = encode(view_normal);
      scene.world_normals[at] = encode(normal);
      if (on_wall) {
        if (hit[1] - ground_y < .25) scene.kind[at] = 2;
      } else {
        scene.from_wall[at] = dot3({hit[0] - wall_point[0], hit[1] - wall_point[1], hit[2] - wall_point[2]}, wall_normal);
        scene.kind[at] = (scene.from_wall[at] >= 3.) ? 1 : ((scene.from_wall[at] < .25) ? 2 : 0);
      }
    }
  }
  return scene;
}

// Each part's line in the log; a PASS needs all of them.
static int parts = 0;
static void begin_part(int number) {
  std::printf("== part %d\n", number);
  CHECK(number == ++parts);
}

int main(int argc, char** argv) {
  REQUIRE(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                      context.GetAddressOf())));
  mock_device.native = device;
  mock_list.owner = &mock_device;
  mock_list.native = context;
  auto& state = dlaa::internal::state;
  state.display = {WIDTH, HEIGHT};
  dlaa::sliders.method = 5.f;
  const std::array<float, 2> jitter = {0.3f, -0.2f};
  state.jitter = jitter;
  const auto camera_buffer = MakeBuffer(240, D3D11_USAGE_DYNAMIC);

  // 1. The main camera.
  begin_part(1);
  {
    PerView upload = CITY;
    state.camera = {};
    Upload(camera_buffer.Get(), &upload);
    CHECK(state.camera.frame == state.frame);
    CHECK(std::equal(state.camera.view_projection.begin(), state.camera.view_projection.end(), CITY.begin() + 32));
    CHECK(std::equal(state.camera.view.begin(), state.camera.view.end(), CITY.begin()));
    CHECK((state.camera.position == std::array<float, 3>{CITY[48], CITY[49], CITY[50]}));
    CHECK((state.camera.planes == std::array<float, 2>{1.f, 100.f}));
    CHECK((state.camera.size == std::array<UINT, 2>{WIDTH, HEIGHT}));
    CHECK(state.camera.jitter == jitter);
    const float jitter_x = 2.f * jitter[0] / WIDTH;
    const float jitter_y = 2.f * jitter[1] / HEIGHT;
    CHECK(std::equal(upload.begin(), upload.begin() + 16, CITY.begin()));
    CHECK(std::equal(upload.begin() + 48, upload.end(), CITY.begin() + 48));
    for (size_t matrix : {size_t{16}, size_t{32}}) {
      for (size_t column = 0; column < 4; ++column) {
        const float w = CITY[matrix + 12 + column];
        CHECK(std::abs(upload[matrix + column] - (CITY[matrix + column] + (jitter_x * w))) <= 1e-6f * (1.f + std::abs(CITY[matrix + column])));
        CHECK(std::abs(upload[matrix + 4 + column] - (CITY[matrix + 4 + column] + (jitter_y * w))) <= 1e-6f * (1.f + std::abs(CITY[matrix + 4 + column])));
        CHECK(upload[matrix + 8 + column] == CITY[matrix + 8 + column] && upload[matrix + 12 + column] == CITY[matrix + 12 + column]);
      }
    }
    // A point's clip position moves by the jitter (x right, y up) in pixels after the division by w.
    const std::array<double, 4> point = {300., 10., 262., 1.};
    const auto before = Apply(Rows(CITY.data() + 32), point);
    const auto after = Apply(Rows(upload.data() + 32), point);
    const double moved_x = ((after[0] / after[3]) - (before[0] / before[3])) * 0.5 * WIDTH;
    const double moved_y = ((after[1] / after[3]) - (before[1] / before[3])) * 0.5 * HEIGHT;
    std::printf("camera: a point moved %.4f, %.4f px by the jitter %.2f, %.2f (off %.2e, %.2e px, the bar 5e-3 px)\n",
                moved_x, moved_y, jitter[0], jitter[1], std::abs(moved_x - jitter[0]), std::abs(moved_y - jitter[1]));
    // CPU math on the uploaded float rows (the same on every device): 1.5e-3 px off at 3840 x 2160, the bar 5e-3 px.
    CHECK(std::abs(moved_x - jitter[0]) < 5e-3 && std::abs(moved_y - jitter[1]) < 5e-3);
    // The point back from its jittered clip position through the kept inverse (floats, as the shaders and the helper read
    // it); CONTROL: the unjittered view-projection's inverse misses it by the jitter's footprint.
    const auto recovered_by = [&](const Matrix& inverse) {
      const auto world = Apply(inverse, after);
      double error = 0.;
      for (int k = 0; k < 3; ++k) error = std::max(error, std::abs((world[k] / world[3]) - point[k]));
      return error;
    };
    const double recovered = recovered_by(Rows(state.camera.inverse_view_projection.data()));
    const double unjittered = recovered_by(Inverse(Rows(CITY.data() + 32)));
    std::printf("camera: the point back through the kept inverse within %.2e m; CONTROL the unjittered inverse: %.3f m off\n", recovered,
                unjittered);
    // The jitter's footprint shrinks with the pixels (0.094 m at 64 wide, 1.6 mm here): the bar 2e-4 m (it was 1e-3), the
    // control over 5 times it.
    CHECK(recovered < 2e-4);
    CHECK(unjittered > 1e-3);
  }

  // 2. Left alone.
  begin_part(2);
  PerView orthographic = CITY;  // a shadow cascade's: its projection's row 3 is 0, 0, 0, 1
  {
    const auto unchanged = [&](PerView upload, const char* what) {
      const PerView before = upload;
      state.camera = {};
      Upload(camera_buffer.Get(), &upload);
      const bool left = upload == before && state.camera.frame == 0;
      if (!left) std::printf("not left alone: %s\n", what);
      CHECK(left);
    };
    const std::array<float, 16> ortho = {0.02f, 0, 0, 0, 0, 0.02f, 0, 0, 0, 0, 0.01f, 0.5f, 0, 0, 0, 1};
    std::copy(ortho.begin(), ortho.end(), orthographic.begin() + 16);
    const Matrix ortho_vp = Multiply(Rows(ortho.data()), Rows(CITY.data()));
    for (int index = 0; index < 16; ++index) orthographic[32 + index] = static_cast<float>(ortho_vp[index]);
    unchanged(orthographic, "an orthographic view");
    PerView square = CITY;  // another aspect (a 1:1 view, a light probe's face)
    square[16] = square[21];
    const Matrix square_vp = Multiply(Rows(square.data() + 16), Rows(square.data()));
    for (int index = 0; index < 16; ++index) square[32 + index] = static_cast<float>(square_vp[index]);
    unchanged(square, "another aspect");
    PerView portrait = CITY;  // the inventory's portrait: 610 x 900 (its own aspect too)
    portrait[54] = 610.f;
    portrait[55] = 900.f;
    portrait[16] = portrait[21] * 900.f / 610.f;
    const Matrix portrait_vp = Multiply(Rows(portrait.data() + 16), Rows(portrait.data()));
    for (int index = 0; index < 16; ++index) portrait[32 + index] = static_cast<float>(portrait_vp[index]);
    unchanged(portrait, "the portrait's size");
    PerView mismatched = CITY;
    mismatched[44] += 5.f;
    unchanged(mismatched, "rows 8-11 not rows 4-7 x 0-3");
    {
      const auto short_buffer = MakeBuffer(192, D3D11_USAGE_DYNAMIC);
      PerView upload = CITY;
      state.camera = {};
      Upload(short_buffer.Get(), &upload);
      CHECK(upload == CITY && state.camera.frame == 0);
      Upload(camera_buffer.Get(), &upload, reshade::api::map_access::read_only);
      CHECK(upload == CITY && state.camera.frame == 0);
      dlaa::sliders.method = 0.f;
      Upload(camera_buffer.Get(), &upload);
      CHECK(upload == CITY && state.camera.frame == 0);
      dlaa::rays = true;  // the rays alone keep the camera too
      Upload(camera_buffer.Get(), &upload);
      CHECK(state.camera.frame == state.frame);
      dlaa::rays = false;
      dlaa::sliders.method = 5.f;
      const auto large = MakeBuffer(256, D3D11_USAGE_DYNAMIC);
      upload = CITY;
      state.camera = {};
      Upload(large.Get(), &upload);
      CHECK(state.camera.frame == state.frame && upload != CITY);
    }
    // UpdateSubresource: the jittered camera instead, a 256-byte buffer's last 16 bytes as the game gave them.
    const auto default_buffer = MakeBuffer(256, D3D11_USAGE_DEFAULT);
    const reshade::api::resource resource = {reinterpret_cast<uint64_t>(default_buffer.Get())};
    std::array<float, 64> game_upload = {};
    std::copy(CITY.begin(), CITY.end(), game_upload.begin());
    game_upload[60] = 7.f;
    game_upload[63] = 9.f;
    CHECK(dlaa::internal::OnUpdateBufferRegion(&mock_device, game_upload.data(), resource, 0, 256));
    PerView expected = CITY;
    Upload(camera_buffer.Get(), &expected);
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf())));
    context->CopyResource(staging.Get(), default_buffer.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    CHECK(std::memcmp(mapped.pData, expected.data(), 240) == 0);
    CHECK(std::memcmp(static_cast<const float*>(mapped.pData) + 60, game_upload.data() + 60, 16) == 0);
    context->Unmap(staging.Get(), 0);
    CHECK(!dlaa::internal::OnUpdateBufferRegion(&mock_device, orthographic.data(), resource, 0, 240));
  }

  // 3. The jitter.
  begin_part(3);
  {
    state.evaluated_frame = 0;
    dlaa::internal::OnPresent(&test_queue, nullptr, nullptr, nullptr, 0, nullptr);
    CHECK(state.jitter[0] == 0.f && state.jitter[1] == 0.f);
    std::vector<std::array<float, 2>> seen;
    for (int frame = 0; frame < 8; ++frame) {
      state.evaluated_frame = state.frame;
      dlaa::internal::OnPresent(&test_queue, nullptr, nullptr, nullptr, 0, nullptr);
      CHECK(std::abs(state.jitter[0]) < 0.5f && std::abs(state.jitter[1]) < 0.5f);
      CHECK(std::ranges::find(seen, state.jitter) == seen.end());
      seen.push_back(state.jitter);
    }
    // Ray Reconstruction off: the 9th position is the 1st again (8 phases).
    state.evaluated_frame = state.frame;
    dlaa::internal::OnPresent(&test_queue, nullptr, nullptr, nullptr, 0, nullptr);
    CHECK(state.jitter == seen[0]);
    // X35: Ray Reconstruction with the rays: 32 distinct positions, the 33rd the 1st again (RRG 3.6); CONTROL: the 8
    // phases before X35 repeat at the 9th.
    {
      dlaa::sliders.ray_reconstruction = 1.f;
      dlaa::rays = true;
      std::vector<std::array<float, 2>> reconstructed;
      for (int frame = 0; frame <= 32; ++frame) {
        state.evaluated_frame = state.frame;
        dlaa::internal::OnPresent(&test_queue, nullptr, nullptr, nullptr, 0, nullptr);
        reconstructed.push_back(state.jitter);
      }
      CHECK(reconstructed[32] == reconstructed[0]);
      CHECK(std::ranges::find(reconstructed.begin() + 1, reconstructed.begin() + 32, reconstructed[0]) == reconstructed.begin() + 32);
      std::printf("jitter: 8 phases, 32 under Ray Reconstruction\n");
      dlaa::rays = false;
      dlaa::sliders.ray_reconstruction = 0.f;
    }
    dlaa::sliders.method = 0.f;
    state.evaluated_frame = state.frame;
    dlaa::internal::OnPresent(&test_queue, nullptr, nullptr, nullptr, 0, nullptr);
    CHECK(state.jitter[0] == 0.f && state.jitter[1] == 0.f);
    dlaa::sliders.method = 5.f;
  }

  // The main camera `metres` along x from CITY's, uploaded; whether the frame is a cut (3b and 13).
  const auto upload_moved = [&](float metres) {
    PerView moved = CITY;
    moved[48] += metres;
    for (int row = 0; row < 3; ++row) moved[(row * 4) + 3] -= CITY[row * 4] * metres;
    const Matrix moved_vp = Multiply(Rows(moved.data() + 16), Rows(moved.data()));
    for (int index = 0; index < 16; ++index) moved[32 + index] = static_cast<float>(moved_vp[index]);
    Sleep(10);
    Upload(camera_buffer.Get(), &moved);
    CHECK(state.camera.frame == state.frame);
    return twattila::camera_cut::frame_cut.load();
  };

  // 3b. The camera cut.
  {
    const auto& cut = twattila::camera_cut::frame_cut;
    const auto next_frame = [&] { dlaa::internal::OnPresent(&test_queue, nullptr, nullptr, nullptr, 0, nullptr); };
    next_frame();
    next_frame();
    const bool from_rest = upload_moved(0.f);
    next_frame();
    const bool walked = upload_moved(.1f);
    next_frame();
    const bool jumped = upload_moved(60.f);
    const bool kept = upload_moved(60.f);
    next_frame();
    const bool cleared = !cut.load();
    const bool after = upload_moved(60.1f);
    next_frame();
    next_frame();
    const bool gap = upload_moved(0.f);
    std::printf("camera cut: a 60 m jump %d, for the whole frame %d, cleared at the present %d; CONTROLS from rest %d, 0.1 m %d, the frame after %d, "
                "over a gap %d\n",
                jumped, kept, cleared, from_rest, walked, after, gap);
    CHECK(jumped && kept && cleared);
    CHECK(!from_rest && !walked && !after && !gap);
  }

  // 3c. The textures' bias.
  {
    const auto bias_after = [&](float method, float choice, bool resulted) {
      dlaa::sliders.method = method;
      dlaa::sliders.texture_lod_bias = choice;
      state.evaluated_frame = resulted ? state.frame : 0;
      dlaa::internal::OnPresent(&test_queue, nullptr, nullptr, nullptr, 0, nullptr);
      return twattila::texture_lod_bias::Bias();
    };
    CHECK(bias_after(7.f, 2.f, true) == 0.f);
    CHECK(bias_after(5.f, 3.f, true) == -2.f);
    CHECK(bias_after(5.f, 0.f, true) == 0.f);
    CHECK(bias_after(5.f, 2.f, false) == 0.f);
    CHECK(bias_after(5.f, 2.f, true) == -1.f);
    const auto bound = [&](UINT width, UINT height) {
      ComPtr<ID3D11DepthStencilView> view;
      if (width != 0) {
        const auto depth_texture = MakeTexture(width, height, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_BIND_DEPTH_STENCIL);
        REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth_texture.Get(), nullptr, view.GetAddressOf())));
      }
      dlaa::internal::OnBindTargets(&mock_list, 0, nullptr, {reinterpret_cast<uint64_t>(view.Get())});
      return dlaa::internal::scene_bound.load();
    };
    const bool main_view = bound(WIDTH, HEIGHT);
    const bool atlas = bound(4096, 4096);
    const bool none = bound(0, 0);
    std::printf("texture LOD bias: DLSS -1, Sharpest -2, XeSS 0; the main view's depth %d; CONTROLS the shadow atlas %d, no depth %d\n", main_view, atlas, none);
    CHECK(main_view && !atlas && !none);
    state.evaluated_frame = 0;
    dlaa::internal::OnPresent(&test_queue, nullptr, nullptr, nullptr, 0, nullptr);
    CHECK(twattila::texture_lod_bias::Bias() == 0.f);
  }

  // 4. The shaders: a ground 15 m below the eye drawn with the jittered camera (points past it or past 90 m: 90 m along
  // the ray; the far plane is 100 m), the camera 0.3 m away the frame before.
  begin_part(4);
  state.jitter = jitter;
  PerView upload = CITY;
  Upload(camera_buffer.Get(), &upload);
  REQUIRE(state.camera.frame == state.frame);
  const Matrix jittered = Rows(upload.data() + 32);
  const Matrix inverse_jittered = Inverse(jittered);
  const Matrix view_projection = Rows(CITY.data() + 32);
  Matrix moved_view = Rows(CITY.data());
  const std::array<double, 3> step = {0.3, 0., -0.1};
  // The eye moved by -step: the view's translation column gains row . step.
  for (int row = 0; row < 3; ++row) {
    for (int k = 0; k < 3; ++k) moved_view[(row * 4) + 3] += moved_view[(row * 4) + k] * step[k];
  }
  const Matrix previous = Multiply(Rows(CITY.data() + 16), moved_view);
  const double ground = CITY[49] - 15.;
  std::vector<float> depth(WIDTH * HEIGHT);
  std::vector<std::array<double, 2>> reference(WIDTH * HEIGHT);
  std::vector<std::array<uint16_t, 4>> frame(WIDTH * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const size_t at = (static_cast<size_t>(y) * WIDTH) + x;
      const double ndc_x = (((x + 0.5) / WIDTH) * 2.) - 1.;
      const double ndc_y = 1. - (((y + 0.5) / HEIGHT) * 2.);
      auto near_point = Apply(inverse_jittered, {ndc_x, ndc_y, 0., 1.});
      auto far_point = Apply(inverse_jittered, {ndc_x, ndc_y, 0.5, 1.});
      for (int k = 0; k < 3; ++k) {
        near_point[k] /= near_point[3];
        far_point[k] /= far_point[3];
      }
      const double ray = std::sqrt(((far_point[0] - near_point[0]) * (far_point[0] - near_point[0])) + ((far_point[1] - near_point[1]) * (far_point[1] - near_point[1]))
                                   + ((far_point[2] - near_point[2]) * (far_point[2] - near_point[2])));
      double along = (ground - near_point[1]) / (far_point[1] - near_point[1]);
      if (along <= 0. || along * ray > 90.) along = 90. / ray;
      std::array<double, 4> world = {};
      for (int k = 0; k < 3; ++k) world[k] = near_point[k] + (along * (far_point[k] - near_point[k]));
      world[3] = 1.;
      const auto drawn = Apply(jittered, world);
      depth[at] = static_cast<float>(drawn[2] / drawn[3]);
      const auto now = Apply(view_projection, world);
      const auto before = Apply(previous, world);
      reference[at] = {((before[0] / before[3]) - (now[0] / now[3])) * 0.5 * WIDTH, ((before[1] / before[3]) - (now[1] / now[3])) * -0.5 * HEIGHT};
      // The 64 x 36 colour ramp, tiled.
      frame[at] = {ToHalf(0.1f + (0.05f * (x % 64))), ToHalf(2.5f - (0.05f * (y % 36))), ToHalf(0.25f), ToHalf(1.f)};
    }
  }
  const auto frame_texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, frame.data(), WIDTH * 8);
  const auto depth_texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depth.data(), WIDTH * 4);
  const auto color_out = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  const auto depth_out = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  const auto motion_out = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  const auto result = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11ComputeShader> prepare;
  ComPtr<ID3D11ComputeShader> finish;
  REQUIRE(SUCCEEDED(device->CreateComputeShader(__aa_dlaa_prepare.data(), __aa_dlaa_prepare.size(), nullptr, prepare.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateComputeShader(__aa_dlaa_finish.data(), __aa_dlaa_finish.size(), nullptr, finish.GetAddressOf())));
  const auto settings_buffer = MakeBuffer(sizeof(dlaa::internal::ShaderSettings), D3D11_USAGE_DEFAULT);
  const auto taa_buffer = MakeBuffer(sizeof(dlaa::internal::TaaConstants), D3D11_USAGE_DEFAULT);
  const dlaa::internal::ShaderSettings shader_settings = {
      .metrics = {1.f / WIDTH, 1.f / HEIGHT, static_cast<float>(WIDTH), static_cast<float>(HEIGHT)},
      .dlaa_debug = {0.f, static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 0.f},
  };
  context->UpdateSubresource(settings_buffer.Get(), 0, nullptr, &shader_settings, 0, 0);
  const auto frame_srv = Srv(frame_texture.Get());
  const auto depth_srv = Srv(depth_texture.Get());
  std::array<float, 16> previous_rows = {};
  for (int index = 0; index < 16; ++index) previous_rows[index] = static_cast<float>(previous[index]);
  const auto run_prepare = [&](bool reset) {
    const dlaa::internal::TaaConstants taa = dlaa::internal::MakeTaaConstants(state.camera, previous_rows, !reset);
    context->UpdateSubresource(taa_buffer.Get(), 0, nullptr, &taa, 0, 0);
    const std::array<ID3D11Buffer*, 2> constants = {settings_buffer.Get(), taa_buffer.Get()};
    context->CSSetConstantBuffers(0, 2, constants.data());
    const std::array<ID3D11ShaderResourceView*, 2> views = {frame_srv.Get(), depth_srv.Get()};
    const auto color_uav = Uav(color_out.Get());
    const auto depth_uav = Uav(depth_out.Get());
    const auto motion_uav = Uav(motion_out.Get());
    const std::array<ID3D11UnorderedAccessView*, 3> uavs = {color_uav.Get(), depth_uav.Get(), motion_uav.Get()};
    context->CSSetShader(prepare.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 2, views.data());
    context->CSSetUnorderedAccessViews(0, 3, uavs.data(), nullptr);
    context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
    const std::array<ID3D11UnorderedAccessView*, 3> none = {};
    context->CSSetUnorderedAccessViews(0, 3, none.data(), nullptr);
  };
  run_prepare(false);
  CHECK(ReadBack<float>(depth_out.Get(), WIDTH, HEIGHT) == depth);
  {
    const auto motion = ReadBack<std::array<float, 2>>(motion_out.Get(), WIDTH, HEIGHT);
    double worst = 0.;
    double total = 0.;
    double largest = 0.;
    for (size_t at = 0; at < motion.size(); ++at) {
      const double error = std::hypot(motion[at][0] - reference[at][0], motion[at][1] - reference[at][1]);
      worst = std::max(worst, error);
      total += error;
      largest = std::max(largest, std::hypot(reference[at][0], reference[at][1]));
    }
    std::printf("camera motion: up to %.2f px, against the CPU worst %.4f px, mean %.5f px\n", largest, worst, total / motion.size());
    CHECK(largest > 0.5);
    CHECK(worst < 0.05);
    CHECK(total / motion.size() < 0.01);
  }
  {
    const auto color = ReadBack<std::array<uint16_t, 4>>(color_out.Get(), WIDTH, HEIGHT);
    double linear_worst = 0.;
    double squared_best = 1e9;
    for (size_t at = 0; at < color.size(); at += 5) {
      const std::array<double, 3> linear = {Half(frame[at][0]), Half(frame[at][1]), Half(frame[at][2])};
      const auto bt2020 = [](const std::array<double, 3>& c) {
        return std::array<double, 3>{(0.6274040 * c[0]) + (0.3292820 * c[1]) + (0.0433136 * c[2]),
                                     (0.0690970 * c[0]) + (0.9195400 * c[1]) + (0.0113612 * c[2]),
                                     (0.0163916 * c[0]) + (0.0880132 * c[1]) + (0.8955950 * c[2])};
      };
      const auto expected = bt2020(linear);
      const auto squared = bt2020({linear[0] * linear[0], linear[1] * linear[1], linear[2] * linear[2]});
      double squared_error = 0.;
      for (int channel = 0; channel < 3; ++channel) {
        linear_worst = std::max(linear_worst, std::abs(Half(color[at][channel]) - expected[channel]) / std::max(expected[channel], 1e-3));
        squared_error = std::max(squared_error, std::abs(Half(color[at][channel]) - squared[channel]) / std::max(squared[channel], 1e-3));
      }
      squared_best = std::min(squared_best, squared_error);
      CHECK(color[at][3] == frame[at][3]);
    }
    std::printf("colour for NVIDIA: linear worst %.2e relative; CONTROL Attila's square: nearest %.2e\n", linear_worst, squared_best);
    CHECK(linear_worst < 2e-3);
    CHECK(squared_best > 1e-2);
    // The ramp's 64 x 36 tiles: every pixel of the prepared colour bit-equal to its first tile's (the 1-in-5 sample
    // above judges the values); CONTROL: a period one texel wider differs.
    const tw_test::TileCheck tiles =
        tw_test::CheckTiles(device.Get(), context.Get(), Srv(color_out.Get()).Get(), 64, 36);
    CHECK(tiles.mismatches == 0);
    CHECK(tiles.shifted > 0);
  }
  {
    const auto color_srv = Srv(color_out.Get());
    const auto motion_srv = Srv(motion_out.Get());
    const auto result_uav = Uav(result.Get());
    const std::array<ID3D11ShaderResourceView*, 3> views = {color_srv.Get(), frame_srv.Get(), motion_srv.Get()};
    // Its own constants, as dlaa.hpp keeps them bound from prepare (the tile check between cleared b0).
    const std::array<ID3D11Buffer*, 2> constants = {settings_buffer.Get(), taa_buffer.Get()};
    context->CSSetConstantBuffers(0, 2, constants.data());
    context->CSSetShader(finish.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 3, views.data());
    context->CSSetUnorderedAccessViews(0, 1, result_uav.GetAddressOf(), nullptr);
    context->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
    const std::array<ID3D11ShaderResourceView*, 3> none = {};
    context->CSSetShaderResources(0, 3, none.data());
    ID3D11UnorderedAccessView* no_uav = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
    const auto back = ReadBack<std::array<uint16_t, 4>>(result.Get(), WIDTH, HEIGHT);
    // Relative to the pixel's brightest channel: the BT.2020 frame between is half floats too, so a dim channel next to a bright
    // one carries the bright one's rounding: three roundings (2^-11 each) through the 2.3x BT.2020 to BT.709 rows, 8 steps.
    // A NaN error reads as the worst (std::max would drop it).
    double round_trip = 0.;
    size_t worst_at = 0;
    int worst_channel = 0;
    for (size_t at = 0; at < back.size(); ++at) {
      const float scale = std::max({Half(frame[at][0]), Half(frame[at][1]), Half(frame[at][2]), 0.1f});
      for (int channel = 0; channel < 4; ++channel) {
        const double error =
            std::abs(Half(back[at][channel]) - Half(frame[at][channel])) / (channel == 3 ? 1.f : scale);
        if (!(error <= round_trip)) {
          round_trip = std::isnan(error) ? INFINITY : error;
          worst_at = at;
          worst_channel = channel;
        }
      }
    }
    std::printf("finish(prepare(frame)): worst %.2e of the pixel's brightest channel off the frame (8 half steps: "
                "%.2e) at %zu, %zu channel %d: %.6g for %.6g\n",
                round_trip, 8. / 2048., worst_at % WIDTH, worst_at / WIDTH, worst_channel,
                Half(back[worst_at][worst_channel]), Half(frame[worst_at][worst_channel]));
    CHECK(round_trip < 8. / 2048.);
  }
  run_prepare(true);
  const auto reset_motion = ReadBack<std::array<float, 2>>(motion_out.Get(), WIDTH, HEIGHT);
  CHECK(std::ranges::all_of(reset_motion, [](const std::array<float, 2>& value) { return value[0] == 0.f && value[1] == 0.f; }));

  // 5. The game's SMAA and FXAA under DLAA.
  begin_part(5);
  {
    const auto target = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
    const auto other = MakeTexture(WIDTH * 2, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
    const auto bind_target = [&](ID3D11Texture2D* texture) {
      const auto view = Rtv(texture);
      context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
    };
    state.evaluated_frame = state.frame;
    state.evaluated_size = {WIDTH, HEIGHT};
    bind_target(target.Get());
    const bool skipped = dlaa::SkipSmaaWeights(&mock_list);
    bind_target(other.Get());
    const bool other_skipped = dlaa::SkipSmaaWeights(&mock_list);
    bind_target(target.Get());
    dlaa::sliders.method = 0.f;
    const bool off_skipped = dlaa::SkipSmaaWeights(&mock_list);
    dlaa::sliders.method = 5.f;
    state.evaluated_frame = state.frame - 1;
    const bool stale_skipped = dlaa::SkipSmaaWeights(&mock_list);
    state.evaluated_frame = state.frame;
    std::printf("SMAA weights: skipped %d; CONTROL another size %d, row off %d, no DLAA this frame %d\n", skipped, other_skipped, off_skipped,
                stale_skipped);
    CHECK(skipped && !other_skipped && !off_skipped && !stale_skipped);

    // FXAA: the PQ picture (RGB10A2) copied into its target.
    std::vector<uint32_t> picture(static_cast<size_t>(WIDTH) * HEIGHT);
    for (size_t at = 0; at < picture.size(); ++at) picture[at] = static_cast<uint32_t>((at * 2654435761u) ^ 0x5A5A5A5Au);
    const auto input = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_SHADER_RESOURCE, picture.data(), WIDTH * 4);
    const auto fxaa_target = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const auto fxaa_other = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const auto input_srv = Srv(input.Get());
    context->PSSetShaderResources(0, 1, input_srv.GetAddressOf());
    bind_target(fxaa_target.Get());
    const bool copied = dlaa::SkipFxaa(&mock_list);
    const auto copy = ReadBack<uint32_t>(fxaa_target.Get(), WIDTH, HEIGHT);
    bind_target(fxaa_other.Get());
    const bool other_copied = dlaa::SkipFxaa(&mock_list);
    const auto untouched = ReadBack<uint32_t>(fxaa_other.Get(), WIDTH, HEIGHT);
    std::printf("FXAA: copied %d, %s; CONTROL another format: copied %d, target %s\n", copied, (copy == picture ? "bit for bit" : "DIFFERS"),
                other_copied, (std::ranges::all_of(untouched, [](uint32_t value) { return value == 0u; }) ? "untouched" : "WRITTEN"));
    CHECK(copied && copy == picture);
    CHECK(!other_copied && std::ranges::all_of(untouched, [](uint32_t value) { return value == 0u; }));
    ID3D11ShaderResourceView* no_view = nullptr;
    context->PSSetShaderResources(0, 1, &no_view);
    context->OMSetRenderTargets(0, nullptr, nullptr);
  }

  // 6. Ray tracing's writes.
  begin_part(6);
  {
    REQUIRE(rays::internal::MakeObjects(device.Get()));
    std::vector<uint8_t> visibility(static_cast<size_t>(WIDTH) * HEIGHT);
    for (size_t at = 0; at < visibility.size(); ++at) visibility[at] = static_cast<uint8_t>((at * 37) % 256);
    const auto visibility_texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, visibility.data(), WIDTH);
    const auto visibility_srv = Srv(visibility_texture.Get());
    const auto mask = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_RENDER_TARGET);
    rays::internal::DrawVisibility(context.Get(), Rtv(mask.Get()).Get(), visibility_srv.Get());
    const bool mask_exact = ReadBack<uint8_t>(mask.Get(), WIDTH, HEIGHT) == visibility;

    // The AO texture: the game's own AO in it first (0.3), the game's PPApplyAO reading it before and after the write.
    std::vector<uint32_t> game_ao(static_cast<size_t>(WIDTH) * HEIGHT, 307u | (307u << 10) | (307u << 20) | (3u << 30));
    const auto ao = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, game_ao.data(), WIDTH * 4);
    const auto ao_srv = Srv(ao.Get());
    std::vector<uint8_t> apply_code;
    if (argc >= 2) {
      std::ifstream file(argv[1], std::ios::binary);
      apply_code.assign(std::istreambuf_iterator<char>(file), {});
    }
    REQUIRE(!apply_code.empty());
    ComPtr<ID3D11PixelShader> apply;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(apply_code.data(), apply_code.size(), nullptr, apply.GetAddressOf())));
    // PPApplyAO's vertex shader's outputs: SV_Position, TexCoord0 (its viewport's uv).
    const char* vertex_source =
        "struct V { float4 position : SV_Position0; float2 uv : TexCoord0; };\n"
        "V main(uint id : SV_VertexID) { V v; v.uv = float2((id << 1) & 2, id & 2); v.position = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1); return v; }\n";
    ComPtr<ID3DBlob> vertex_blob;
    REQUIRE(SUCCEEDED(D3DCompile(vertex_source, std::strlen(vertex_source), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, vertex_blob.GetAddressOf(), nullptr)));
    ComPtr<ID3D11VertexShader> full_screen;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(), nullptr, full_screen.GetAddressOf())));
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
    const auto applied = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto run_apply = [&] {
      const auto target = Rtv(applied.Get());
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->IASetInputLayout(nullptr);
      context->VSSetShader(full_screen.Get(), nullptr, 0);
      context->PSSetShader(apply.Get(), nullptr, 0);
      context->PSSetShaderResources(0, 1, ao_srv.GetAddressOf());
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->RSSetViewports(1, &viewport);
      context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
      context->Draw(3, 0);
      ID3D11ShaderResourceView* no_view = nullptr;
      context->PSSetShaderResources(0, 1, &no_view);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return ReadBack<std::array<uint16_t, 4>>(applied.Get(), WIDTH, HEIGHT);
    };
    const auto before = run_apply();
    rays::internal::DrawVisibility(context.Get(), Rtv(ao.Get()).Get(), visibility_srv.Get());
    const auto written = ReadBack<uint32_t>(ao.Get(), WIDTH, HEIGHT);
    const auto after = run_apply();
    double ao_worst = 0.;
    double apply_worst = 0.;
    double game_worst = 0.;
    for (size_t at = 0; at < visibility.size(); ++at) {
      const double value = visibility[at] / 255.;
      ao_worst = std::max(ao_worst, std::abs(((written[at] & 1023u) / 1023.) - value));
      apply_worst = std::max(apply_worst, std::abs(Half(after[at][3]) - (1. - value)));
      game_worst = std::max(game_worst, std::abs(Half(before[at][3]) - (1. - (307. / 1023.))));
    }
    std::printf("rays: sun mask %s; AO texture within %.5f of the visibility (0.6 of a 10-bit step: %.5f); the game's PPApplyAO "
                "alpha 1 - visibility within %.5f; CONTROL before the write: the game's AO within %.5f\n",
                (mask_exact ? "exact" : "DIFFERS"), ao_worst, 0.6 / 1023., apply_worst, game_worst);
    CHECK(mask_exact);
    CHECK(ao_worst <= 0.6 / 1023.);
    CHECK(apply_worst < 1.5e-3);
    CHECK(game_worst < 1.5e-3);

    // rt_frame_sun: PerFrame's LightPropertyMatrix column-major (register i = column i): row 0 = (c0.x, c1.x, c2.x).
    std::array<float, 32> per_frame = {};
    const std::array<float, 3> toward = {0.3f, 0.8f, -0.5f};
    for (int axis = 0; axis < 3; ++axis) per_frame[axis * 4] = toward[axis];
    for (int index = 1; index < 16; ++index) {
      if (index % 4 != 0) per_frame[index] = 0.1f * static_cast<float>(index);
    }
    const auto frame_constants = MakeBuffer(128, D3D11_USAGE_DEFAULT);
    context->UpdateSubresource(frame_constants.Get(), 0, nullptr, per_frame.data(), 0, 0);
    const auto sun = MakeTexture(3, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    const auto sun_uav = Uav(sun.Get());
    context->CSSetShader(rays::internal::state.objects.sun.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, frame_constants.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, sun_uav.GetAddressOf(), nullptr);
    context->Dispatch(1, 1, 1);
    ID3D11UnorderedAccessView* no_uav = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &no_uav, nullptr);
    const auto sun_back = ReadBack<std::array<float, 4>>(sun.Get(), 3, 1);
    const double length = std::sqrt((toward[0] * toward[0]) + (toward[1] * toward[1]) + (toward[2] * toward[2]));
    double sun_worst = 0.;
    double row_major_nearest = 0.;
    for (int axis = 0; axis < 3; ++axis) {
      sun_worst = std::max(sun_worst, std::abs(sun_back[0][axis] - (toward[axis] / length)));
    }
    const std::array<float, 3> row_major = {per_frame[0], per_frame[1], per_frame[2]};
    const double row_major_length = std::sqrt((row_major[0] * row_major[0]) + (row_major[1] * row_major[1]) + (row_major[2] * row_major[2]));
    for (int axis = 0; axis < 3; ++axis) {
      row_major_nearest = std::max(row_major_nearest, std::abs(sun_back[0][axis] - (row_major[axis] / row_major_length)));
    }
    std::printf("rt_frame_sun: toward the sun within %.2e, w %.1f; CONTROL the registers' first floats: %.3f off\n", sun_worst, sun_back[0][3],
                row_major_nearest);
    CHECK(sun_worst < 1e-5 && sun_back[0][3] == 1.f);
    CHECK(row_major_nearest > 0.1);
  }

  // 7. The overlays left out of the rays' scene: every OVERLAY_PIXEL_SHADERS hash is a shipped pixel shader whose bytes'
  //    CRC32 it is; the game's surface (RS3_Surface_Source3, 141 of the city's G-buffer draws) and decal shaders made on
  //    the device are noted by init_pipeline and let go by destroy_pipeline (CONTROL: Base_GM_PBR's, an opaque wall's, not noted).
  begin_part(7);
  {
    const std::string census = std::string(argv[1]).substr(0, std::string(argv[1]).find_last_of("\\/") + 1);
    const auto read = [&](uint32_t hash) {
      char name[32] = {};
      std::snprintf(name, sizeof(name), "0x%08X.ps_5_0.cso", hash);
      std::ifstream file(census + name, std::ios::binary);
      return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), {});
    };
    int shipped = 0;
    for (const uint32_t hash : rays::internal::OVERLAY_PIXEL_SHADERS) {
      const auto code = read(hash);
      shipped += (!code.empty() && renodx::utils::hash::ComputeCRC32(code.data(), code.size()) == hash) ? 1 : 0;
    }
    const auto made = [&](uint32_t hash) {
      const auto code = read(hash);
      ComPtr<ID3D11PixelShader> shader;
      if (code.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) return shader;
      const reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
      const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = const_cast<reshade::api::shader_desc*>(&desc)};
      rays::internal::OnInitPipeline(&mock_device, {}, 1, &subobject, {reinterpret_cast<uint64_t>(shader.Get())});
      return shader;
    };
    const auto noted = [&](ID3D11PixelShader* shader) {
      return rays::internal::overlay_pixel_shaders.contains(reinterpret_cast<uint64_t>(shader));
    };
    const auto surface = made(0x6DDCE4B0);
    const auto decal = made(0x635DE5BD);
    const auto wall = made(0x81FB65AC);
    REQUIRE(surface && decal && wall);
    const bool surface_noted = noted(surface.Get());
    const bool decal_noted = noted(decal.Get());
    const bool wall_noted = noted(wall.Get());
    rays::internal::OnDestroyPipeline(&mock_device, {reinterpret_cast<uint64_t>(surface.Get())});
    const bool surface_let_go = !noted(surface.Get());
    std::printf("overlays: %d of %zu listed hashes are shipped pixel shaders with that CRC32; surface noted %d, decal noted %d, "
                "let go %d; CONTROL a wall's noted %d\n",
                shipped, rays::internal::OVERLAY_PIXEL_SHADERS.size(), surface_noted, decal_noted, surface_let_go, wall_noted);
    CHECK(shipped == static_cast<int>(rays::internal::OVERLAY_PIXEL_SHADERS.size()));
    CHECK(surface_noted && decal_noted && surface_let_go);
    CHECK(!wall_noted);

    // Through SceneDraw with the G-buffer bound, rt_core's own test told of each shader as in the game.
    namespace core = twattila::rt_scene::internal;
    const auto kept_host = core::host;
    const bool kept_clip = core::clip_captures;
    const bool kept_world = core::world_captures;
    const auto kept_scene = core::scene_shaders;
    auto& scene_size = dlaa::internal::state.depth_size;
    const auto kept_size = scene_size;
    twattila::rt_scene::InstallReplayedScene(rays::HOST);
    scene_size = {WIDTH, HEIGHT};
    std::array<ComPtr<ID3D11RenderTargetView>, 4> gbuffer;
    std::array<ID3D11RenderTargetView*, 4> gbuffer_views = {};
    for (size_t i = 0; i < gbuffer.size(); ++i) {
      gbuffer[i] = Rtv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET).Get());
      gbuffer_views[i] = gbuffer[i].Get();
    }
    ComPtr<ID3D11DepthStencilView> scene_depth;
    REQUIRE(SUCCEEDED(device->CreateDepthStencilView(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_D24_UNORM_S8_UINT, D3D11_BIND_DEPTH_STENCIL).Get(), nullptr,
                                                     scene_depth.GetAddressOf())));
    context->OMSetRenderTargets(4, gbuffer_views.data(), scene_depth.Get());
    struct Drawn {
      bool in = false;
      bool without_note = false;
      twattila::rt_scene::SceneShader shader;
    };
    const auto drawn = [&](uint32_t hash) {
      const auto shader = made(hash);
      REQUIRE(shader);
      const auto code = read(hash);
      const reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
      const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = const_cast<reshade::api::shader_desc*>(&desc)};
      core::OnInitPipeline(&mock_device, {}, 1, &subobject, {reinterpret_cast<uint64_t>(shader.Get())});
      context->PSSetShader(shader.Get(), nullptr, 0);
      Drawn result;
      result.in = rays::internal::SceneDraw(context.Get(), &result.shader);
      rays::internal::OnDestroyPipeline(&mock_device, {reinterpret_cast<uint64_t>(shader.Get())});
      twattila::rt_scene::SceneShader unnoted;
      result.without_note = rays::internal::SceneDraw(context.Get(), &unnoted) && !unnoted.foliage;
      context->PSSetShader(nullptr, nullptr, 0);
      return result;
    };
    size_t whole = 0;
    size_t whole_without_note = 0;
    for (const uint32_t hash : rays::internal::WHOLE_PIXEL_SHADERS) {
      const auto code = read(hash);
      CHECK(!code.empty() && renodx::utils::hash::ComputeCRC32(code.data(), code.size()) == hash);
      const Drawn draw = drawn(hash);
      whole += (draw.in && !draw.shader.foliage && draw.shader.dynamic && draw.shader.every_draw) ? 1 : 0;
      whole_without_note += draw.without_note ? 1 : 0;
    }
    const Drawn blood = drawn(0x77C8D237);
    const Drawn cut_out = drawn(0x197366AF);
    std::printf("whole for the rays: %zu of %zu walls and paint layers in the scene; CONTROLS whole without their note %zu, a surface %d, a cut-out at t0 %d (cut %d)\n",
                whole, rays::internal::WHOLE_PIXEL_SHADERS.size(), whole_without_note, blood.in, cut_out.in, cut_out.shader.foliage);
    CHECK(whole == rays::internal::WHOLE_PIXEL_SHADERS.size());
    // rt_core's own reader gives the 24 walls whole; the six paint layers and the dissolving character need the list.
    CHECK(whole_without_note == rays::internal::WHOLE_PIXEL_SHADERS.size() - 7);
    CHECK(!blood.in);
    CHECK(cut_out.in && cut_out.shader.foliage);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    core::host = kept_host;
    core::clip_captures = kept_clip;
    core::world_captures = kept_world;
    core::scene_shaders = kept_scene;
    scene_size = kept_size;
  }

  // 8. Skip the Game's Shadow Maps: the mask's draw (the cascades' atlas at its t1) under the rays' sun writes the
  //    visibility and notes the atlas; then binding the atlas as the depth target skips the draws into it (an indirect
  //    dispatch not). CONTROLS: the scene's depth bound, the row off, no trace this frame: drawn.
  begin_part(8);
  {
    auto& runtime = twattila::rt_scene::internal::runtime;
    auto& bridge = twattila::dlaa_bridge::bridge;
    std::vector<uint8_t> visibility(static_cast<size_t>(WIDTH) * HEIGHT);
    for (size_t at = 0; at < visibility.size(); ++at) visibility[at] = static_cast<uint8_t>((at * 53) % 256);
    const auto visibility_texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, visibility.data(), WIDTH);
    bridge.rt_visibility.srv = Srv(visibility_texture.Get());
    runtime.traced_frame = runtime.frame;
    rays::sliders.sun_shadows = 1.f;
    rays::skip_shadow_maps = 1.f;
    dlaa::rays = true;
    state.depth_size = {WIDTH, HEIGHT};
    const auto make_depth = [&](UINT size) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = size, .Height = size, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16_TYPELESS,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
      ComPtr<ID3D11Texture2D> texture;
      REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())));
      return texture;
    };
    const auto atlas = make_depth(128);
    const auto scene_depth = make_depth(64);
    const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D16_UNORM, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
    ComPtr<ID3D11DepthStencilView> atlas_dsv;
    ComPtr<ID3D11DepthStencilView> scene_dsv;
    REQUIRE(SUCCEEDED(device->CreateDepthStencilView(atlas.Get(), &dsv_desc, atlas_dsv.GetAddressOf())));
    REQUIRE(SUCCEEDED(device->CreateDepthStencilView(scene_depth.Get(), &dsv_desc, scene_dsv.GetAddressOf())));
    const D3D11_SHADER_RESOURCE_VIEW_DESC srv_desc = {.Format = DXGI_FORMAT_R16_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                                                      .Texture2D = {.MipLevels = 1}};
    ComPtr<ID3D11ShaderResourceView> atlas_srv;
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(atlas.Get(), &srv_desc, atlas_srv.GetAddressOf())));
    const auto mask = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_RENDER_TARGET);
    const auto mask_rtv = Rtv(mask.Get());
    context->PSSetShaderResources(1, 1, atlas_srv.GetAddressOf());
    context->OMSetRenderTargets(1, mask_rtv.GetAddressOf(), nullptr);
    const bool replaced = rays::ReplaceSunMask(&mock_list);
    const bool mask_exact = ReadBack<uint8_t>(mask.Get(), WIDTH, HEIGHT) == visibility;
    const bool atlas_noted = rays::internal::shadow_atlas_address.load() == reinterpret_cast<uintptr_t>(atlas.Get());
    ID3D11ShaderResourceView* no_view = nullptr;
    context->PSSetShaderResources(1, 1, &no_view);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    const auto bound = [&](ID3D11DepthStencilView* dsv) {
      rays::internal::OnBindTargets(&mock_list, 0, nullptr, {reinterpret_cast<uint64_t>(dsv)});
      return rays::internal::OnCasterDraw(&mock_list, 3, 1, 0, 0) && rays::internal::OnCasterDrawIndexed(&mock_list, 3, 1, 0, 0, 0);
    };
    const bool skipped = bound(atlas_dsv.Get());
    const bool dispatch_skipped = rays::internal::OnCasterDrawIndirect(&mock_list, reshade::api::indirect_command::dispatch, {}, 0, 1, 0);
    const bool indirect_skipped = rays::internal::OnCasterDrawIndirect(&mock_list, reshade::api::indirect_command::draw_indexed, {}, 0, 1, 0);
    const bool scene_skipped = bound(scene_dsv.Get());
    rays::skip_shadow_maps = 0.f;
    const bool row_off_skipped = bound(atlas_dsv.Get());
    rays::skip_shadow_maps = 1.f;
    runtime.traced_frame = runtime.frame - 1;
    const bool untraced_skipped = bound(atlas_dsv.Get());
    std::printf("shadow maps: mask %s, atlas noted %d; atlas bound: draws skipped %d (indirect draw %d, indirect dispatch %d); CONTROLS "
                "the scene's depth %d, row off %d, no trace this frame %d\n",
                (replaced && mask_exact ? "the rays' visibility" : "NOT REPLACED"), atlas_noted, skipped, indirect_skipped, dispatch_skipped,
                scene_skipped, row_off_skipped, untraced_skipped);
    CHECK(replaced && mask_exact && atlas_noted);
    CHECK(skipped && indirect_skipped && !dispatch_skipped);
    CHECK(!scene_skipped && !row_off_skipped && !untraced_skipped);
    bound(nullptr);
    bridge.rt_visibility.srv.Reset();
    dlaa::rays = false;
  }

  // A game shader's bytes from the census.
  const auto game_code = [census = std::string(argv[1]).substr(0, std::string(argv[1]).find_last_of("\\/") + 1)](const std::string& name, uint32_t hash) {
    std::ifstream file(census + name, std::ios::binary);
    std::vector<uint8_t> code(std::istreambuf_iterator<char>(file), {});
    REQUIRE(!code.empty() && renodx::utils::hash::ComputeCRC32(code.data(), code.size()) == hash);
    return code;
  };

  // 9. Path-Traced Ambient and Global Illumination against the game's DeferredSky.
  begin_part(9);
  {
    auto& runtime = twattila::rt_scene::internal::runtime;
    auto& bridge = twattila::dlaa_bridge::bridge;
    auto& ray_state = rays::internal::state;
    const auto& objects = ray_state.objects;
    dlaa::rays = true;
    state.depth_size = {WIDTH, HEIGHT};
    const auto sky_code = game_code("0x518005B9.ps_5_0.cso", 0x518005B9);
    ComPtr<ID3D11PixelShader> sky;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(sky_code.data(), sky_code.size(), nullptr, sky.GetAddressOf())));
    // The view's rotation (world to view, rows acting on column vectors): 45 degrees about x, then 30 about z. DeferredSky's
    // invViewMatrix (c9-c11) is its transpose, the camera's View its rows.
    const double c45 = std::sqrt(.5);
    const double c30 = std::sqrt(3.) / 2.;
    const std::array<std::array<double, 3>, 3> rx = {{{1., 0., 0.}, {0., c45, -c45}, {0., c45, c45}}};
    const std::array<std::array<double, 3>, 3> rz = {{{c30, -.5, 0.}, {.5, c30, 0.}, {0., 0., 1.}}};
    std::array<std::array<double, 3>, 3> rotation = {};
    for (int row = 0; row < 3; ++row) {
      for (int column = 0; column < 3; ++column) {
        for (int k = 0; k < 3; ++k) rotation[row][column] += rz[row][k] * rx[k][column];
      }
    }
    // The camera: at EYE, that rotation, a perspective projection (x / P00, y / P11 on the view's z, near 0.1, far 100).
    constexpr double P00 = 1.2;
    constexpr double P11 = 2.1;
    constexpr std::array<double, 3> EYE = {3., 4., 5.};
    // DeferredSky's vertex shader's outputs: SV_Position, TexCoord0 (uv), TexCoord1 (the pixel's ray in the world: the
    // rotation's transpose times (x / P00, y / P11, 1), linear across the screen).
    char vertex_source[1024] = {};
    std::snprintf(vertex_source, sizeof(vertex_source),
                  "struct V { float4 position : SV_Position0; float2 uv : TexCoord0; float3 ray : TexCoord1; };\n"
                  "V main(uint id : SV_VertexID) { V v; v.uv = float2((id << 1) & 2, id & 2); const float2 ndc = v.uv * float2(2, -2) + float2(-1, 1);"
                  " v.position = float4(ndc, 0, 1); const float3 d = float3(ndc.x / %.17g, ndc.y / %.17g, 1);"
                  " v.ray = d.x * float3(%.17g, %.17g, %.17g) + d.y * float3(%.17g, %.17g, %.17g) + d.z * float3(%.17g, %.17g, %.17g); return v; }\n",
                  P00, P11, rotation[0][0], rotation[0][1], rotation[0][2], rotation[1][0], rotation[1][1], rotation[1][2], rotation[2][0],
                  rotation[2][1], rotation[2][2]);
    ComPtr<ID3DBlob> vertex_blob;
    REQUIRE(SUCCEEDED(D3DCompile(vertex_source, std::strlen(vertex_source), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, vertex_blob.GetAddressOf(), nullptr)));
    ComPtr<ID3D11VertexShader> sky_vertex;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(), nullptr, sky_vertex.GetAddressOf())));
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
    // An 8 x 8 cube (a direction near a face's centre takes that face alone), each face one colour (+x, -x, +y, -y, +z, -z).
    const auto make_cube = [&](const std::array<std::array<float, 3>, 6>& faces) {
      constexpr UINT FACE = 8;
      std::vector<std::array<uint16_t, 4>> texels(static_cast<size_t>(FACE) * FACE * 6);
      std::array<D3D11_SUBRESOURCE_DATA, 6> data = {};
      for (UINT face = 0; face < 6; ++face) {
        for (UINT at = 0; at < FACE * FACE; ++at) {
          texels[(face * FACE * FACE) + at] = {ToHalf(faces[face][0]), ToHalf(faces[face][1]), ToHalf(faces[face][2]), ToHalf(1.f)};
        }
        data[face] = {.pSysMem = &texels[face * FACE * FACE], .SysMemPitch = FACE * 8};
      }
      const D3D11_TEXTURE2D_DESC desc = {.Width = FACE, .Height = FACE, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                         .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                         .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
      ComPtr<ID3D11Texture2D> texture;
      REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, data.data(), texture.GetAddressOf())));
      return Srv(texture.Get());
    };
    std::array<std::array<float, 3>, 6> sky_faces = {};
    for (int face = 0; face < 6; ++face) sky_faces[face] = {0.25f * static_cast<float>(face + 1), 0.125f * static_cast<float>(7 - face), 1.f + (0.5f * static_cast<float>(face))};
    const auto diffuse_cube = make_cube(sky_faces);
    const auto white_cube = make_cube({{{1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}, {1.f, 1.f, 1.f}}});
    const auto specular_cube = make_cube({{{.5f, .75f, 1.f}, {1.f, .5f, .25f}, {.25f, .25f, .5f}, {2.f, 1.f, .5f}, {.5f, 1.5f, 1.f}, {1.f, 1.f, 3.f}}});
    const auto exposure_of = [&](float value) { return Srv(MakeTexture(1, 1, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, &value, 4).Get()); };
    const auto exposure = exposure_of(2.f);
    const auto exposure_one = exposure_of(1.f);
    // The LUT: x and y ramps over N.V and the roughness (the specular's scale and bias), z 1 (the diffuse's).
    std::vector<std::array<uint16_t, 4>> lut_texels(16 * 16);
    for (int row = 0; row < 16; ++row) {
      for (int column = 0; column < 16; ++column) {
        lut_texels[(row * 16) + column] = {ToHalf((static_cast<float>(column) + .5f) / 16.f), ToHalf(.05f + (.3f * (static_cast<float>(row) + .5f) / 16.f)),
                                           ToHalf(1.f), ToHalf(1.f)};
      }
    }
    const auto lut = Srv(MakeTexture(16, 16, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, lut_texels.data(), 16 * 8).Get());
    std::array<float, 48> sky_globals = {};
    sky_globals[(3 * 4) + 1] = 1.f;    // ProbeProperties.y: the specular's mip scale
    sky_globals[(3 * 4) + 2] = .01f;   // ProbeProperties.z: the intensity
    for (int row = 0; row < 3; ++row) {
      for (int column = 0; column < 3; ++column) sky_globals[((9 + row) * 4) + column] = static_cast<float>(rotation[column][row]);
    }
    const auto globals = MakeBuffer(192, D3D11_USAGE_DEFAULT);
    context->UpdateSubresource(globals.Get(), 0, nullptr, sky_globals.data(), 0, 0);
    const auto per_view = MakeBuffer(240, D3D11_USAGE_DEFAULT);
    const std::array<float, 60> no_view = {};
    context->UpdateSubresource(per_view.Get(), 0, nullptr, no_view.data(), 0, 0);
    // The G-buffer: GBuffer1 the stereographic view normal (/ 3.5554 + 0.5), GBuffer2 base colour, GBuffer3 roughness,
    // reflectance, metal, shading model << 1; LinearDepth 1 the far plane.
    struct GBuffer {
      ComPtr<ID3D11ShaderResourceView> normals, base, surface, depth;
    };
    const auto encode = [](const std::array<double, 3>& view_normal) {
      const double scale = 1. / (1. + view_normal[2]);
      return std::array<uint16_t, 2>{ToHalf(static_cast<float>(((view_normal[0] * scale) + 1.7777) / 3.5554)),
                                     ToHalf(static_cast<float>(((view_normal[1] * scale) + 1.7777) / 3.5554))};
    };
    const auto to_view = [&](const std::array<double, 3>& world) {
      std::array<double, 3> view = {};
      for (int row = 0; row < 3; ++row) view[row] = (rotation[row][0] * world[0]) + (rotation[row][1] * world[1]) + (rotation[row][2] * world[2]);
      return view;
    };
    const auto make_gbuffer = [&](const std::vector<std::array<uint16_t, 2>>& normals, const std::vector<uint32_t>& base, const std::vector<uint32_t>& surface,
                                  const std::vector<float>& depth) {
      return GBuffer{Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE, normals.data(), WIDTH * 4).Get()),
                     Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, base.data(), WIDTH * 4).Get()),
                     Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, surface.data(), WIDTH * 4).Get()),
                     Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depth.data(), WIDTH * 4).Get())};
    };
    const size_t pixels = static_cast<size_t>(WIDTH) * HEIGHT;
    // Each pixel faces a world axis ((x + y) % 6: +x, -x, +y, -y, +z, -z), white, not metal, shading model 0.
    std::vector<std::array<uint16_t, 2>> axis_normals(pixels);
    std::vector<int> axis_of(pixels);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const int axis = static_cast<int>((x + y) % 6);
        std::array<double, 3> world = {};
        world[axis / 2] = (axis % 2 == 0) ? 1. : -1.;
        axis_of[(y * WIDTH) + x] = axis;
        axis_normals[(y * WIDTH) + x] = encode(to_view(world));
      }
    }
    const auto axes = make_gbuffer(axis_normals, std::vector<uint32_t>(pixels, 0xFFFFFFFFu), std::vector<uint32_t>(pixels, 0x00008080u),
                                   std::vector<float>(pixels, .5f));
    const auto specular_target = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto diffuse_target = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto specular_rtv = Rtv(specular_target.Get());
    const auto diffuse_rtv = Rtv(diffuse_target.Get());
    using Texel = std::array<float, 4>;
    // The game's sky draw (`hooked`: OnAmbientPass before it, OnAmbientPassDrawn after): its o0 (specular) and o1 (diffuse).
    const auto& sky_pass = rays::internal::AMBIENT_PASSES[0];
    ID3D11ShaderResourceView* after_cube = nullptr;
    const auto draw_sky = [&](const GBuffer& gbuffer, ID3D11ShaderResourceView* cube, ID3D11ShaderResourceView* specular, ID3D11ShaderResourceView* exposure_view,
                              bool hooked) {
      const std::array<ID3D11ShaderResourceView*, 8> views = {exposure_view, cube, specular, lut.Get(),
                                                              gbuffer.depth.Get(), gbuffer.normals.Get(), gbuffer.base.Get(), gbuffer.surface.Get()};
      const std::array<ID3D11RenderTargetView*, 2> targets = {specular_rtv.Get(), diffuse_rtv.Get()};
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
      constexpr std::array<float, 4> CLEAR = {-1.f, -1.f, -1.f, -1.f};
      context->ClearRenderTargetView(specular_rtv.Get(), CLEAR.data());
      context->ClearRenderTargetView(diffuse_rtv.Get(), CLEAR.data());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->IASetInputLayout(nullptr);
      context->VSSetShader(sky_vertex.Get(), nullptr, 0);
      context->PSSetShader(sky.Get(), nullptr, 0);
      context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      context->PSSetConstantBuffers(0, 1, globals.GetAddressOf());
      context->PSSetConstantBuffers(12, 1, per_view.GetAddressOf());
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->RSSetState(nullptr);
      context->RSSetViewports(1, &viewport);
      context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      context->OMSetRenderTargets(2, targets.data(), nullptr);
      if (hooked) rays::OnAmbientPass(&mock_list, sky_pass);
      context->Draw(3, 0);
      if (hooked) rays::OnAmbientPassDrawn(&mock_list);
      context->PSGetShaderResources(1, 1, &after_cube);
      if (after_cube != nullptr) after_cube->Release();
      const std::array<ID3D11ShaderResourceView*, 8> no_views = {};
      context->PSSetShaderResources(0, static_cast<UINT>(no_views.size()), no_views.data());
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return std::pair{ReadBack<Texel>(specular_target.Get(), WIDTH, HEIGHT), ReadBack<Texel>(diffuse_target.Get(), WIDTH, HEIGHT)};
    };
    const auto sun = MakeTexture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS);
    bridge.rt_sun.uav = Uav(sun.Get());
    const std::vector<uint8_t> visibility(pixels, 255);
    const auto visibility_texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, visibility.data(), WIDTH);
    bridge.rt_visibility.srv = Srv(visibility_texture.Get());
    runtime.traced_frame = runtime.frame;

    // a. The paths' sky: Path-Traced Ambient on, the paths still learning (the game's cubes stay).
    ray_state.settings.path_ambient = true;
    runtime.path_ambient_on = false;
    const auto [plain_specular, plain_diffuse] = draw_sky(axes, diffuse_cube.Get(), specular_cube.Get(), exposure.Get(), false);
    const auto [learning_specular, learning_diffuse] = draw_sky(axes, diffuse_cube.Get(), specular_cube.Get(), exposure.Get(), true);
    const auto sky_texels = ReadBack<Texel>(sun.Get(), 16, 1);
    double sky_worst = 0.;
    double opposite_nearest = 1e30;
    for (size_t at = 0; at < pixels; ++at) {
      const int axis = axis_of[at];
      double worst = 0.;
      double opposite = 0.;
      for (int channel = 0; channel < 3; ++channel) {
        const double game = plain_diffuse[at][channel];
        worst = std::max(worst, std::abs(sky_texels[3 + axis][channel] - game) / std::max(std::abs(game), 1e-6));
        opposite = std::max(opposite, std::abs(sky_texels[3 + (axis ^ 1)][channel] - game) / std::max(std::abs(game), 1e-6));
      }
      sky_worst = std::max(sky_worst, worst);
      opposite_nearest = std::min(opposite_nearest, opposite);
    }
    const bool sky_w = sky_texels[3][3] == 1.f && sky_texels[4][3] == 1.f && sky_texels[5][3] == 0.f && sky_texels[6][3] == 0.f && sky_texels[7][3] == 0.f
                       && sky_texels[8][3] == 0.f;
    const bool learning_same = learning_specular == plain_specular && learning_diffuse == plain_diffuse;

    // b. The paths bring the sky: the black cube in the diffuse's place, the game's own back after the draw. The passes ask
    //    paths_replace, which rt_core's Update sets at a present (the row, the paths learned, a bounce of theirs shown lately).
    runtime.path_ambient_on = true;
    runtime.paths_replace = true;
    const auto [paths_specular, paths_diffuse] = draw_sky(axes, diffuse_cube.Get(), specular_cube.Get(), exposure.Get(), true);
    const bool cube_back = after_cube == diffuse_cube.Get();
    const bool diffuse_black = std::ranges::all_of(paths_diffuse, [](const Texel& texel) { return texel == Texel{}; });
    const bool specular_same = paths_specular == plain_specular;
    // CONTROL: Path-Traced Ambient off: the game's diffuse, the paths' sky zeros.
    ray_state.settings.path_ambient = false;
    runtime.paths_replace = false;
    const auto [off_specular, off_diffuse] = draw_sky(axes, diffuse_cube.Get(), specular_cube.Get(), exposure.Get(), true);
    const auto off_texels = ReadBack<Texel>(sun.Get(), 16, 1);
    const bool off_game = off_diffuse == plain_diffuse && off_specular == plain_specular
                          && std::ranges::any_of(off_diffuse, [](const Texel& texel) { return texel[0] > 0.f; });
    const bool off_zeros = std::all_of(off_texels.begin() + 3, off_texels.begin() + 9, [](const Texel& texel) { return texel == Texel{}; });
    std::printf("paths' sky: each axis's light within %.2e of the game's diffuse on a white surface facing it, w %s; CONTROL the opposite "
                "axis's: %.3f off at the nearest; still learning: the game's draw %s\n",
                sky_worst, (sky_w ? "1 1 0 0 0 0" : "WRONG"), opposite_nearest, (learning_same ? "as it is" : "CHANGED"));
    std::printf("paths bring the sky: the game's diffuse %s, specular %s, its cube %s after; CONTROL Path-Traced Ambient off: the game's "
                "diffuse %s, the sky texels %s\n",
                (diffuse_black ? "0 everywhere" : "NOT 0"), (specular_same ? "bit for bit" : "CHANGED"), (cube_back ? "bound again" : "NOT BACK"),
                (off_game ? "as it is" : "CHANGED"), (off_zeros ? "zeros" : "NOT ZEROS"));
    CHECK(sky_worst < 1e-5 && sky_w && learning_same);
    CHECK(opposite_nearest > .1);
    CHECK(diffuse_black && specular_same && cube_back);
    CHECK(off_game && off_zeros);

    // c. rt_bounce_apply: one world normal, base colours, metal, the sky and unlit pixels from a pattern; the game's diffuse
    //    factor its o1 under a white cube (intensity x 100 = 1, exposure 1, LUT z 1).
    const std::array<double, 3> world_normal = [] {
      const double length = std::sqrt((.2 * .2) + (.9 * .9) + (.3 * .3));
      return std::array<double, 3>{.2 / length, .9 / length, .3 / length};
    }();
    const auto view_normal = to_view(world_normal);
    const auto stored = encode(view_normal);
    // The world normal as the apply decodes it (floats), the plane's axes from it.
    std::array<double, 3> decoded = {};
    {
      const float ex = (Half(stored[0]) * 3.5554f) - 1.7777f;
      const float ey = (Half(stored[1]) * 3.5554f) - 1.7777f;
      const float g = 2.f / ((ex * ex) + (ey * ey) + 1.f);
      const std::array<double, 3> normal = {g * ex, g * ey, g - 1.f};
      for (int axis = 0; axis < 3; ++axis) decoded[axis] = (rotation[0][axis] * normal[0]) + (rotation[1][axis] * normal[1]) + (rotation[2][axis] * normal[2]);
      const double length = std::sqrt((decoded[0] * decoded[0]) + (decoded[1] * decoded[1]) + (decoded[2] * decoded[2]));
      for (double& value : decoded) value /= length;
    }
    const auto cross = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
      return std::array<double, 3>{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
    };
    std::array<double, 3> u = cross(decoded, {0., 0., 1.});
    const double u_length = std::sqrt((u[0] * u[0]) + (u[1] * u[1]) + (u[2] * u[2]));
    for (double& value : u) value /= u_length;
    const std::array<double, 3> v = cross(decoded, u);
    std::vector<uint32_t> base(pixels);
    std::vector<uint32_t> surface(pixels);
    std::vector<float> depth(pixels, .5f);
    std::vector<Texel> positions(pixels);
    std::vector<Texel> resolved_positions(pixels);
    std::vector<std::array<uint16_t, 4>> resolved(pixels);
    const std::array<float, 3> light_a = {.5f, 1.f, 2.f};
    const std::array<float, 3> light_b = {2.f, .25f, 1.f};
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t at = (static_cast<size_t>(y) * WIDTH) + x;
        const uint32_t seed = static_cast<uint32_t>(at) * 2654435761u;
        base[at] = (seed >> 8) | 0xFF000000u;
        const uint32_t model = ((seed >> 3) % 8 == 0) ? 1u : ((seed >> 5) % 3 == 0 ? 2u : 0u);
        surface[at] = 0x80u | (0x80u << 8) | (((seed >> 13) & 0xFFu) << 16) | (((model << 1) | ((seed >> 21) & 1u)) << 24);
        const bool sky_pixel = (seed >> 17) % 10 == 0;
        if (sky_pixel) depth[at] = 1.f;
        Texel position = {};
        for (int axis = 0; axis < 3; ++axis) {
          position[axis] = static_cast<float>(std::array<double, 3>{100., 5., -40.}[axis] + (((x * u[axis]) + (y * v[axis])) * .5));
        }
        position[3] = 10.f;
        positions[at] = position;
        resolved_positions[at] = position;
        if (sky_pixel) resolved_positions[at][3] = 0.f;
        const auto& light = ((x + y) % 2 == 0) ? light_a : light_b;
        resolved[at] = {ToHalf(light[0]), ToHalf(light[1]), ToHalf(light[2]), 0};
      }
    }
    const auto plane = make_gbuffer(std::vector<std::array<uint16_t, 2>>(pixels, stored), base, surface, depth);
    const auto white = draw_sky(plane, white_cube.Get(), white_cube.Get(), exposure_one.Get(), false);
    const std::vector<Texel>& white_diffuse = white.second;
    const auto resolved_srv = Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, resolved.data(), WIDTH * 8).Get());
    const auto resolved_positions_srv =
        Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, resolved_positions.data(), WIDTH * 16).Get());
    const auto positions_srv = Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, positions.data(), WIDTH * 16).Get());
    const auto scene = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto scene_rtv = Rtv(scene.Get());
    constexpr float STRENGTH = 1.5f;
    constexpr Texel SCENE = {.1f, .2f, .3f, .7f};
    // The apply's constants (ray_tracing.hpp LightBounce's: sizes, settings, the View's rows).
    struct ApplyConstants {
      std::array<uint32_t, 4> sizes;
      std::array<float, 4> settings;
      std::array<float, 16> rows;
    };
    const auto apply = [&](bool transposed, float denoised = 0.f, float scale = 1.f) {
      ApplyConstants constants = {.sizes = {WIDTH, HEIGHT, WIDTH, HEIGHT}, .settings = {STRENGTH, scale, denoised}};
      for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
          constants.rows[(row * 4) + column] = static_cast<float>(transposed ? rotation[column][row] : rotation[row][column]);
        }
      }
      context->UpdateSubresource(objects.bounce_constants.Get(), 0, nullptr, &constants, 0, 0);
      context->ClearRenderTargetView(scene_rtv.Get(), SCENE.data());
      const std::array<ID3D11ShaderResourceView*, 7> views = {resolved_srv.Get(), resolved_positions_srv.Get(), positions_srv.Get(), plane.normals.Get(),
                                                              plane.base.Get(),   plane.surface.Get(),            plane.depth.Get()};
      rays::internal::FullScreen(context.Get(), scene_rtv.Get(), {WIDTH, HEIGHT}, objects.bounce_apply.Get(), views, objects.bounce_constants.Get(),
                                 objects.add.Get());
      return ReadBack<Texel>(scene.Get(), WIDTH, HEIGHT);
    };
    const auto compare = [&](const std::vector<Texel>& out, bool* alpha_kept, int reach = 1) {
      double worst = 0.;
      *alpha_kept = true;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const size_t at = (static_cast<size_t>(y) * WIDTH) + x;
          std::array<double, 3> light = {};
          double weights = 0.;
          for (int dy = -reach; dy <= reach; ++dy) {
            for (int dx = -reach; dx <= reach; ++dx) {
              const int tx = static_cast<int>(x) + dx;
              const int ty = static_cast<int>(y) + dy;
              if (tx < 0 || ty < 0 || tx >= static_cast<int>(WIDTH) || ty >= static_cast<int>(HEIGHT)) continue;
              const size_t there = (static_cast<size_t>(ty) * WIDTH) + tx;
              if (resolved_positions[there][3] <= 0.f) continue;
              const double weight = std::exp(-static_cast<double>((dx * dx) + (dy * dy)));
              for (int channel = 0; channel < 3; ++channel) light[channel] += Half(resolved[there][channel]) * weight;
              weights += weight;
            }
          }
          for (int channel = 0; channel < 3; ++channel) {
            const double factor = std::max(0.f, white_diffuse[at][channel]);
            const double expected = (weights > 0. ? light[channel] / weights : 0.) * factor * STRENGTH;
            const double added = static_cast<double>(out[at][channel]) - SCENE[channel];
            worst = std::max(worst, std::abs(added - expected) / std::max(expected, 1e-3));
          }
          *alpha_kept = *alpha_kept && out[at][3] == SCENE[3];
        }
      }
      return worst;
    };
    bool alpha_kept = false;
    const double apply_worst = compare(apply(false), &alpha_kept);
    bool transposed_alpha = false;
    const double transposed_worst = compare(apply(true), &transposed_alpha);
    const size_t unlit = static_cast<size_t>(std::ranges::count_if(white_diffuse, [](const Texel& texel) { return texel[0] == 0.f && texel[1] == 0.f && texel[2] == 0.f; }));
    std::printf("GI apply: the resolved light x the game's diffuse factor (%zu of %zu pixels 0: sky, unlit or black) x %.1f added within "
                "%.2e, alpha %s; CONTROL the view's rows transposed: %.3f off\n",
                unlit, pixels, STRENGTH, apply_worst, (alpha_kept ? "kept" : "CHANGED"), transposed_worst);
    CHECK(apply_worst < 1e-4 && alpha_kept && unlit > pixels / 10);
    CHECK(transposed_worst > .05);
    bool own_alpha = false;
    const double own_worst = compare(apply(false, 1.f), &own_alpha, 0);
    bool gathered_alpha = false;
    const double gathered_worst = compare(apply(false), &gathered_alpha, 0);
    std::printf("GI apply under a denoiser: the pixel's own texel within %.2e, alpha %s; CONTROL the gather: %.3f off\n", own_worst,
                (own_alpha ? "kept" : "CHANGED"), gathered_worst);
    CHECK(own_worst < 1e-4 && own_alpha);
    CHECK(gathered_worst > .05);
    const auto half_plain = apply(false, 0.f, 2.f);
    const bool half_same = apply(false, 1.f, 2.f) == half_plain;
    const bool full_same = apply(false, 1.f) == half_plain;
    std::printf("GI apply at Half under a denoiser: the gather, %s; CONTROL Full's own texel: %s\n", (half_same ? "bit for bit" : "ANOTHER PICTURE"),
                (full_same ? "THE SAME" : "another picture"));
    CHECK(half_same && !full_same);

    // d. KeepSun at the lighting draw: its target the display's size (its t0 the 1 x 1 exposure); CONTROL: another size.
    std::array<float, 32> per_frame = {};
    const std::array<float, 3> toward = {-.4f, .7f, .2f};
    for (int axis = 0; axis < 3; ++axis) per_frame[axis * 4] = toward[axis];
    const auto frame_constants = MakeBuffer(128, D3D11_USAGE_DEFAULT);
    context->UpdateSubresource(frame_constants.Get(), 0, nullptr, per_frame.data(), 0, 0);
    const auto keep_sun = [&](UINT width, UINT height) {
      const std::array<Texel, 16> zeros = {};
      const auto sun_texture = MakeTexture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_UNORDERED_ACCESS, zeros.data(), 16 * 16);
      bridge.rt_sun.uav = Uav(sun_texture.Get());
      const auto target = MakeTexture(width, height, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
      const auto target_rtv = Rtv(target.Get());
      context->OMSetRenderTargets(1, target_rtv.GetAddressOf(), nullptr);
      context->PSSetShaderResources(0, 1, exposure.GetAddressOf());
      context->PSSetConstantBuffers(13, 1, frame_constants.GetAddressOf());
      rays::OnLighting(&mock_list);
      ID3D11ShaderResourceView* no_srv = nullptr;
      context->PSSetShaderResources(0, 1, &no_srv);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return ReadBack<Texel>(sun_texture.Get(), 16, 1)[0];
    };
    const Texel kept = keep_sun(WIDTH, HEIGHT);
    const Texel other = keep_sun(WIDTH / 2, HEIGHT / 2);
    const double toward_length = std::sqrt((toward[0] * toward[0]) + (toward[1] * toward[1]) + (toward[2] * toward[2]));
    double kept_worst = 0.;
    for (int axis = 0; axis < 3; ++axis) kept_worst = std::max(kept_worst, std::abs(kept[axis] - (toward[axis] / toward_length)));
    std::printf("KeepSun: the lighting draw's sun within %.2e; CONTROL another size: %s\n", kept_worst, (other == Texel{} ? "nothing written" : "WRITTEN"));
    CHECK(kept_worst < 1e-5 && kept[3] == 1.f);
    CHECK(other == Texel{});

    // e. The G-buffer guides at the lighting draw (OnLighting, the sky's LUT kept at its draw): against the game's own
    //    DeferredSky under white cubes (its o1 the diffuse colour, its o0 the specular colour times 1), the decoded world
    //    normal and the roughness it lights with. CONTROLS: the specular without the LUT (F0 alone), the normal turned by
    //    the rotation instead of its transpose; written once a frame.
    Matrix view_matrix = {};
    for (int row = 0; row < 3; ++row) {
      for (int column = 0; column < 3; ++column) view_matrix[(row * 4) + column] = rotation[row][column];
      view_matrix[(row * 4) + 3] = -((rotation[row][0] * EYE[0]) + (rotation[row][1] * EYE[1]) + (rotation[row][2] * EYE[2]));
    }
    view_matrix[15] = 1.;
    constexpr double NEAR_PLANE = .1;
    constexpr double FAR_PLANE = 100.;
    const Matrix projection = {P00, 0., 0., 0., 0., P11, 0., 0., 0., 0., FAR_PLANE / (FAR_PLANE - NEAR_PLANE), -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE),
                               0., 0., 1., 0.};
    const Matrix view_projection = Multiply(projection, view_matrix);
    const Matrix inverse_view_projection = Inverse(view_projection);
    dlaa::internal::Camera camera = {};
    for (int index = 0; index < 16; ++index) {
      camera.view[index] = static_cast<float>(view_matrix[index]);
      camera.projection[index] = static_cast<float>(projection[index]);
      camera.view_projection[index] = static_cast<float>(view_projection[index]);
      camera.jittered_view_projection[index] = static_cast<float>(view_projection[index]);
      camera.inverse_view_projection[index] = static_cast<float>(inverse_view_projection[index]);
    }
    camera.position = {static_cast<float>(EYE[0]), static_cast<float>(EYE[1]), static_cast<float>(EYE[2])};
    camera.size = {WIDTH, HEIGHT};
    camera.frame = state.frame;
    state.camera = camera;
    const auto make_guide = [&](DXGI_FORMAT format) {
      twattila::dlaa_bridge::Texture guide;
      guide.texture = MakeTexture(WIDTH, HEIGHT, format, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
      guide.srv = Srv(guide.texture.Get());
      guide.uav = Uav(guide.texture.Get());
      return guide;
    };
    bridge.diffuse_albedo = make_guide(DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.specular_albedo = make_guide(DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.normals = make_guide(DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.roughness = make_guide(DXGI_FORMAT_R8_UNORM);
    bridge.guides = true;
    dlaa::guides = true;
    rays::internal::guides_written = false;
    const auto white_sky = draw_sky(plane, white_cube.Get(), white_cube.Get(), exposure_one.Get(), true);
    const auto lighting_target = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto lighting_rtv = Rtv(lighting_target.Get());
    const auto lighting = [&](ID3D11ShaderResourceView* glow = nullptr, ID3D11ShaderResourceView* its_exposure = nullptr) {
      context->OMSetRenderTargets(1, lighting_rtv.GetAddressOf(), nullptr);
      const std::array<ID3D11ShaderResourceView*, 7> lighting_views = {(its_exposure != nullptr ? its_exposure : exposure_one.Get()), glow,
                                                                       plane.normals.Get(), plane.base.Get(), plane.surface.Get(), nullptr,
                                                                       plane.depth.Get()};
      context->PSSetShaderResources(0, static_cast<UINT>(lighting_views.size()), lighting_views.data());
      context->PSSetConstantBuffers(13, 1, frame_constants.GetAddressOf());
      rays::OnLighting(&mock_list);
      const std::array<ID3D11ShaderResourceView*, 7> no_lighting_views = {};
      context->PSSetShaderResources(0, static_cast<UINT>(no_lighting_views.size()), no_lighting_views.data());
      context->OMSetRenderTargets(0, nullptr, nullptr);
    };
    lighting();
    const bool noted = rays::internal::guides_written.load() && state.guides_frame == state.frame;
    const auto diffuse_guide = tw_test::AlbedoBytes<uint32_t>(ReadBack<uint64_t>(bridge.diffuse_albedo.texture.Get(), WIDTH, HEIGHT));
    const auto specular_guide = tw_test::AlbedoBytes<uint32_t>(ReadBack<uint64_t>(bridge.specular_albedo.texture.Get(), WIDTH, HEIGHT));
    const auto normal_guide = ReadBack<std::array<uint16_t, 4>>(bridge.normals.texture.Get(), WIDTH, HEIGHT);
    const auto roughness_guide = ReadBack<uint8_t>(bridge.roughness.texture.Get(), WIDTH, HEIGHT);
    const auto unorm = [](uint32_t packed, int channel) { return static_cast<double>((packed >> (8 * channel)) & 0xFFu) / 255.; };
    const std::array<double, 3> view_normal_stored = [&] {
      const float ex = (Half(stored[0]) * 3.5554f) - 1.7777f;
      const float ey = (Half(stored[1]) * 3.5554f) - 1.7777f;
      const float g = 2.f / ((ex * ex) + (ey * ey) + 1.f);
      return std::array<double, 3>{g * ex, g * ey, g - 1.f};
    }();
    std::array<double, 3> turned = {};
    for (int axis = 0; axis < 3; ++axis) {
      turned[axis] = (rotation[axis][0] * view_normal_stored[0]) + (rotation[axis][1] * view_normal_stored[1]) + (rotation[axis][2] * view_normal_stored[2]);
    }
    const double turned_length = std::sqrt((turned[0] * turned[0]) + (turned[1] * turned[1]) + (turned[2] * turned[2]));
    double guide_diffuse_worst = 0.;
    double guide_specular_worst = 0.;
    double guide_normal_worst = 0.;
    double guide_roughness_worst = 0.;
    double f0_worst = 0.;
    double turned_nearest = 1e30;
    bool unlit_zero = true;
    bool sky_nvidia = true;
    size_t sky_pixels = 0;
    size_t lit_pixels = 0;
    for (size_t at = 0; at < pixels; ++at) {
      const uint32_t bits = surface[at] >> 24;
      const bool lit = depth[at] != 1.f && ((bits >> 1) & 3u) != 1u;
      if (depth[at] == 1.f) {
        ++sky_pixels;
        bool half = (diffuse_guide[at] >> 24) == 255u;
        for (int channel = 0; channel < 3; ++channel) half = half && std::abs(unorm(diffuse_guide[at], channel) - .5) <= .6 / 255.;
        sky_nvidia = sky_nvidia && half && (specular_guide[at] & 0xFFFFFFu) == 0u && roughness_guide[at] == 0u && normal_guide[at] == std::array<uint16_t, 4>{};
        continue;
      }
      if (!lit) {
        unlit_zero = unlit_zero && (diffuse_guide[at] & 0xFFFFFFu) == 0u && (specular_guide[at] & 0xFFFFFFu) == 0u && roughness_guide[at] == 255u
                     && normal_guide[at] == std::array<uint16_t, 4>{};
        continue;
      }
      ++lit_pixels;
      const double base_metal = static_cast<double>((surface[at] >> 16) & 0xFFu) / 255.;
      const double reflectance = static_cast<double>((surface[at] >> 8) & 0xFFu) / 255.;
      double f0_off = 0.;
      for (int channel = 0; channel < 3; ++channel) {
        guide_diffuse_worst = std::max(guide_diffuse_worst, std::abs(unorm(diffuse_guide[at], channel) - std::clamp<double>(white.second[at][channel], 0., 1.)));
        const double game_specular = std::clamp<double>(white_sky.first[at][channel], 0., 1.);
        guide_specular_worst = std::max(guide_specular_worst, std::abs(unorm(specular_guide[at], channel) - game_specular));
        const double base_channel = static_cast<double>((base[at] >> (8 * channel)) & 0xFFu) / 255.;
        const double f0 = (base_metal * base_channel) + ((1. - base_metal) * .16 * reflectance * reflectance);
        f0_off = std::max(f0_off, std::abs(f0 - game_specular));
        guide_normal_worst = std::max(guide_normal_worst, std::abs(Half(normal_guide[at][channel]) - decoded[channel]));
      }
      f0_worst = std::max(f0_worst, f0_off);
      double turned_off = 0.;
      for (int channel = 0; channel < 3; ++channel) turned_off = std::max(turned_off, std::abs(Half(normal_guide[at][channel]) - (turned[channel] / turned_length)));
      turned_nearest = std::min(turned_nearest, turned_off);
      const double roughness = std::max(.09, static_cast<double>(surface[at] & 0xFFu) / 255.);
      guide_roughness_worst = std::max(guide_roughness_worst, std::abs((roughness_guide[at] / 255.) - roughness));
    }
    // Once a frame: a second lighting draw leaves them.
    const std::array<float, 4> red = {1.f, 0.f, 0.f, 1.f};
    context->ClearUnorderedAccessViewFloat(bridge.diffuse_albedo.uav.Get(), red.data());
    lighting();
    const bool once = tw_test::AlbedoBytes<uint32_t>(ReadBack<uint64_t>(bridge.diffuse_albedo.texture.Get(), WIDTH, HEIGHT))[0] == 0xFF0000FFu;
    std::printf("guides: %zu lit pixels; diffuse within %.4f of the game's o1, specular within %.4f of its o0 (a unorm step %.4f), normal within "
                "%.2e, roughness within %.4f, unlit %s, NVIDIA's sky in %zu pixels %d, noted %d, once a frame %d; CONTROLS F0 without the LUT %.3f off at the worst, "
                "the rotation instead of its transpose %.3f\n",
                lit_pixels, guide_diffuse_worst, guide_specular_worst, 1. / 255., guide_normal_worst, guide_roughness_worst,
                (unlit_zero ? "none" : "WRITTEN"), sky_pixels, sky_nvidia, noted, once, f0_worst, turned_nearest);
    CHECK(lit_pixels > pixels / 2 && unlit_zero && sky_nvidia && sky_pixels > pixels / 20 && noted && once);
    // Read as 8 bits: within 0.6 of a step.
    CHECK(guide_diffuse_worst <= .6 / 255. + 1e-4 && guide_specular_worst <= 1. / 255. && guide_normal_worst < 2e-3 && guide_roughness_worst <= .5 / 255. + 1e-6);
    CHECK(f0_worst > .05 && turned_nearest > .1);

    // e2. The guides before the trace. PrepareBridge finds the set it asks for: nothing is started or made.
    {
      const auto other = make_gbuffer(axis_normals, std::vector<uint32_t>(pixels, 0xFF4080C0u), std::vector<uint32_t>(pixels, 0x00008080u), std::vector<float>(pixels, .5f));
      const auto other_lut = Srv(MakeTexture(16, 16, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, lut_texels.data(), 16 * 8).Get());
      const auto aa = twattila::feature_settings::AaSettings(dlaa::sliders);
      const bool rays_before = std::exchange(dlaa::rays, true);
      const auto lut_before = ray_state.lut;
      const std::array<UINT, 4> bridge_size = {bridge.width, bridge.height, bridge.input_width, bridge.input_height};
      REQUIRE(SUCCEEDED(device.As(&bridge.device)));
      bridge.started = true;
      bridge.width = WIDTH;
      bridge.height = HEIGHT;
      bridge.input_width = WIDTH;
      bridge.input_height = HEIGHT;
      bridge.ray_tracing = true;
      bridge.reflections = dlaa::reflections;
      bridge.fg_format = twattila::frame_generation::Format();
      bridge.fg_backend = aa.frame_backend;
      bridge.upscaler = twattila::anti_aliasing::UpscalerOf(aa.method);
      bridge.hit_distance_fill = aa.ray_reconstruction && aa.reflection_distance_hint;
      const auto settings_before = std::exchange(runtime.settings, {});
      const auto guides_of = [&] {
        return std::pair{ReadBack<std::array<uint16_t, 4>>(bridge.normals.texture.Get(), WIDTH, HEIGHT), ReadBack<uint64_t>(bridge.diffuse_albedo.texture.Get(), WIDTH, HEIGHT)};
      };
      using Guides = decltype(guides_of());
      constexpr std::array<float, 4> MARKER = {9.f, 9.f, 9.f, 9.f};
      constexpr std::array<float, 4> NONE = {};
      const auto clear = [&] {
        context->ClearUnorderedAccessViewFloat(bridge.normals.uav.Get(), MARKER.data());
        context->ClearUnorderedAccessViewFloat(bridge.diffuse_albedo.uav.Get(), NONE.data());
      };
      clear();
      const Guides cleared = guides_of();
      const auto expected_of = [&](const GBuffer& gbuffer) {
        clear();
        rays::internal::WriteGuides(context.Get(), {gbuffer.depth, gbuffer.normals, gbuffer.base, gbuffer.surface, lut}, rays::internal::MakeIblView(camera), frame_constants.Get());
        return guides_of();
      };
      const Guides plane_guides = expected_of(plane);
      const Guides other_guides = expected_of(other);
      REQUIRE(plane_guides != other_guides && plane_guides != cleared);
      ray_state.guide_inputs = {};
      ray_state.guide_inputs_frame = UINT64_MAX;
      struct Result {
        bool at_trace;
        bool right_at_trace;
        bool at_lighting;
        bool right_at_end;
      };
      // A frame: the game draws into the textures of `noted` (as SceneDraw notes them), then its passes read those of `drawn`.
      const auto frame = [&](const GBuffer& drawn, const Guides& expected, const GBuffer& noted, const ComPtr<ID3D11ShaderResourceView>& table, bool lit = true) {
        ++state.frame;
        ++ray_state.frame;
        state.camera.frame = state.frame;
        state.depth = drawn.depth;
        state.depth_frame = state.frame;
        rays::internal::guides_written = false;
        ray_state.gbuffer_targets = {};
        ray_state.gbuffer_targets[0] = twattila::gbuffer_views::internal::TextureOf(noted.surface.Get());
        ray_state.gbuffer_targets[1] = twattila::gbuffer_views::internal::TextureOf(noted.normals.Get());
        ray_state.gbuffer_targets[2] = twattila::gbuffer_views::internal::TextureOf(noted.base.Get());
        ray_state.gbuffer_targets_frame = ray_state.frame;
        clear();
        rays::Trace(&mock_list);
        const Guides traced = guides_of();
        Result result = {.at_trace = traced != cleared, .right_at_trace = traced == expected};
        CHECK(result.at_trace == rays::internal::guides_written.load());
        if (!lit) return result;
        ray_state.lut = table;
        ray_state.lut_frame = ray_state.frame;
        clear();
        context->OMSetRenderTargets(1, lighting_rtv.GetAddressOf(), nullptr);
        const std::array<ID3D11ShaderResourceView*, 7> views = {exposure_one.Get(), nullptr, drawn.normals.Get(), drawn.base.Get(), drawn.surface.Get(), nullptr, drawn.depth.Get()};
        context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
        context->PSSetConstantBuffers(13, 1, frame_constants.GetAddressOf());
        rays::OnLighting(&mock_list);
        const std::array<ID3D11ShaderResourceView*, 7> no_views = {};
        context->PSSetShaderResources(0, static_cast<UINT>(no_views.size()), no_views.data());
        context->OMSetRenderTargets(0, nullptr, nullptr);
        const Guides after = guides_of();
        result.at_lighting = after != cleared;
        result.right_at_end = (result.at_lighting ? after : traced) == expected;
        return result;
      };
      const auto say_frame = [](const char* name, const Result& result) {
        std::printf("guides before the trace, %-40s at the trace %d (this frame's %d), at the lighting %d, this frame's at the end %d\n", name, result.at_trace,
                    result.right_at_trace, result.at_lighting, result.right_at_end);
        return result;
      };
      const auto early = [&](const char* name, const Result& result) {
        say_frame(name, result);
        CHECK(result.at_trace && result.right_at_trace && !result.at_lighting && result.right_at_end);
      };
      const auto late = [&](const char* name, const Result& result) {
        say_frame(name, result);
        CHECK(!result.at_trace && result.at_lighting && result.right_at_end);
      };
      late("the first frame", frame(plane, plane_guides, plane, lut));
      early("the same textures", frame(plane, plane_guides, plane, lut));
      late("other textures", frame(other, other_guides, other, lut));
      early("those again", frame(other, other_guides, other, lut));
      const Result table = say_frame("another table of the sky's", frame(other, other_guides, other, other_lut));
      CHECK(table.at_trace && table.at_lighting && table.right_at_end);
      const Result unlit = say_frame("no lighting draw", frame(other, other_guides, other, lut, false));
      CHECK(unlit.at_trace && unlit.right_at_trace);
      late("after a frame without a lighting draw", frame(other, other_guides, other, lut));
      const GBuffer mixed = {plane.normals, plane.base, plane.surface, other.depth};  // with the last frame's depth, else Trace sees another texture
      const Guides mixed_guides = expected_of(mixed);
      const Result fault = say_frame("PLANTED FAULT the last frame's taken", frame(mixed, mixed_guides, other, lut));
      CHECK(fault.at_trace && !fault.right_at_trace && fault.at_lighting && fault.right_at_end);
      dlaa::rays = rays_before;
      runtime.settings = settings_before;
      ray_state.lut = lut_before;
      ray_state.lut_frame = ray_state.frame;
      state.depth.Reset();
      ray_state.guide_inputs = {};
      ray_state.guide_inputs_frame = UINT64_MAX;
      bridge.started = false;
      bridge.device.Reset();
      bridge.ray_tracing = false;
      bridge.width = bridge_size[0];
      bridge.height = bridge_size[1];
      bridge.input_width = bridge_size[2];
      bridge.input_height = bridge_size[3];
    }
    // What glows (R-3078; bars before their data): Ray Reconstruction's own diffuse guide is RTXPT's mix of the pixel's diffuse colour and
    // GBuffer0's light as the game adds it (x the exposure, here 2; with the flags' bit 0 x 1, or none with global_Data.y), within 2e-3;
    // light below 0 or not a number is none, light without end 65504; without light it is the rays' guide bit for bit, which never
    // changes; the sky 0.5. CONTROL: the light without its exposure.
    {
      using Halves = std::array<uint16_t, 4>;
      bridge.rr_diffuse_albedo = make_guide(DXGI_FORMAT_R16G16B16A16_FLOAT);
      std::vector<Texel> lights(pixels);
      for (size_t at = 0; at < pixels; ++at) lights[at] = tw_test::GLOW_LIGHTS[at % tw_test::GLOW_LIGHTS.size()];
      const auto glow = Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, lights.data(), WIDTH * 16).Get());
      const auto write = [&](ID3D11ShaderResourceView* light, float no_unexposed) {
        per_frame[29] = no_unexposed;  // global_Data.y
        context->UpdateSubresource(frame_constants.Get(), 0, nullptr, per_frame.data(), 0, 0);
        rays::internal::guides_written = false;
        lighting(light, exposure.Get());
        return std::pair{ReadBack<Halves>(bridge.diffuse_albedo.texture.Get(), WIDTH, HEIGHT),
                         ReadBack<Halves>(bridge.rr_diffuse_albedo.texture.Get(), WIDTH, HEIGHT)};
      };
      const auto [plain_rays, plain_own] = write(nullptr, 0.f);
      const auto speculars = ReadBack<Halves>(bridge.specular_albedo.texture.Get(), WIDTH, HEIGHT);
      const auto colour = [](const Halves& texel) { return std::array<double, 3>{Half(texel[0]), Half(texel[1]), Half(texel[2])}; };
      bool same_without_light = plain_own == plain_rays;
      bool rays_guide_kept = true;
      double glow_worst = 0.;
      double without_exposure = 0.;
      std::array<size_t, 2> glowing = {};  // pixels with light, by the flags' bit 0
      for (const float no_unexposed : {0.f, 1.f}) {
        const auto [rays_guide, own] = write(glow.Get(), no_unexposed);
        rays_guide_kept = rays_guide_kept && rays_guide == plain_rays;
        for (size_t at = 0; at < pixels; ++at) {
          const bool unexposed = ((surface[at] >> 24) & 1u) != 0u;
          const double scale = unexposed ? (no_unexposed == 0.f ? 1. : 0.) : 2.;
          const auto& light = lights[at];
          if (depth[at] == 1.f || scale == 0. || at % tw_test::GLOW_LIGHTS.size() == 1) {
            // Not a number and light without end x 0 stay not a number: none, as here.
            same_without_light = same_without_light && own[at] == plain_rays[at];
            continue;
          }
          ++glowing[unexposed ? 1 : 0];
          const auto wanted = tw_test::GlowAlbedo(colour(plain_rays[at]), {light[0] * scale, light[1] * scale, light[2] * scale}, colour(speculars[at]));
          const auto control = tw_test::GlowAlbedo(colour(plain_rays[at]), {light[0], light[1], light[2]}, colour(speculars[at]));
          for (int channel = 0; channel < 3; ++channel) {
            const double difference = std::abs(Half(own[at][channel]) - wanted[channel]);
            glow_worst = std::max(glow_worst, std::isnan(difference) ? 1e9 : difference);
            without_exposure = std::max(without_exposure, std::abs(control[channel] - wanted[channel]));
          }
        }
      }
      std::printf("what glows: %zu + %zu pixels, Ray Reconstruction's own diffuse guide within %.2e of RTXPT's mix; without light the rays' guide %d, "
                  "which is kept %d; CONTROL without the exposure %.3f off\n",
                  glowing[0], glowing[1], glow_worst, same_without_light, rays_guide_kept, without_exposure);
      CHECK(glowing[0] > pixels / 8 && glowing[1] > pixels / 8);
      CHECK(glow_worst <= 2e-3);
      CHECK(same_without_light);
      CHECK(rays_guide_kept);
      CHECK(without_exposure > .05);
      per_frame[29] = 0.f;
      context->UpdateSubresource(frame_constants.Get(), 0, nullptr, per_frame.data(), 0, 0);
      bridge.rr_diffuse_albedo = {};
    }
    bridge.guides = false;
    dlaa::guides = false;

    // f. The rays' reflections into the IBL specular at the lighting draw (OnLighting; rt_core's Reflections answering
    //    with this frame's textures as after a trace): over the game's own o0 under a white specular cube (its specular
    //    colour x 1), the rays' light 1 met everywhere gives the game's o0 again (our specular colour = the game's); light 2
    //    met at a share a gives o0 x (1 + a); a share 0 leaves it bit for bit; Specular Occlusion alone (the reflections
    //    off) dims it by the open share. CONTROL: the View's rotation transposed (another normal, another N.V on the LUT).
    const auto& game_specular = white_sky.first;
    const auto specular_ibl = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const auto specular_ibl_srv = Srv(specular_ibl.Get());
    std::vector<std::array<uint16_t, 4>> reflection_texels(pixels);
    std::vector<uint8_t> open_texels(pixels);
    const auto make_traced = [&] {
      twattila::dlaa_bridge::Texture traced;
      traced.texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE, reflection_texels.data(), WIDTH * 8);
      traced.srv = Srv(traced.texture.Get());
      return traced;
    };
    const auto reflect = [&](float light, const std::vector<float>& share, float open, bool reflections) {
      for (size_t at = 0; at < pixels; ++at) {
        reflection_texels[at] = {ToHalf(light), ToHalf(light), ToHalf(light), ToHalf(share[at])};
        open_texels[at] = static_cast<uint8_t>(std::lround(open * 255.f));
      }
      bridge.rt_reflection = make_traced();
      bridge.rt_specular.texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, open_texels.data(), WIDTH);
      bridge.rt_specular.srv = Srv(bridge.rt_specular.texture.Get());
      context->UpdateSubresource(specular_ibl.Get(), 0, nullptr, game_specular.data(), WIDTH * 16, 0);
      runtime.settings.reflections = reflections;
      runtime.settings.specular_occlusion = !reflections;
      runtime.reflected_frame = runtime.frame;
      runtime.reflected = true;
      ray_state.settings.reflections = reflections;
      ray_state.settings.specular_occlusion = !reflections;
      ray_state.reflected_frame = UINT64_MAX;
      context->OMSetRenderTargets(1, lighting_rtv.GetAddressOf(), nullptr);
      const std::array<ID3D11ShaderResourceView*, 8> lighting_views = {exposure_one.Get(), nullptr, plane.normals.Get(), plane.base.Get(),
                                                                       plane.surface.Get(), nullptr, plane.depth.Get(), specular_ibl_srv.Get()};
      context->PSSetShaderResources(0, static_cast<UINT>(lighting_views.size()), lighting_views.data());
      context->PSSetConstantBuffers(13, 1, frame_constants.GetAddressOf());
      rays::OnLighting(&mock_list);
      const std::array<ID3D11ShaderResourceView*, 8> no_lighting_views = {};
      context->PSSetShaderResources(0, static_cast<UINT>(no_lighting_views.size()), no_lighting_views.data());
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return ReadBack<Texel>(specular_ibl.Get(), WIDTH, HEIGHT);
    };
    // The worst of |out - expected| relative to the expected (at least 1e-3), RGB, over every pixel.
    const auto off = [&](const std::vector<Texel>& out, const auto& expected) {
      double worst = 0.;
      for (size_t at = 0; at < pixels; ++at) {
        for (int channel = 0; channel < 3; ++channel) {
          const double want = expected(at, channel);
          worst = std::max(worst, std::abs(out[at][channel] - want) / std::max(std::abs(want), 1e-3));
        }
      }
      return worst;
    };
    std::vector<float> shares(pixels);
    for (size_t at = 0; at < pixels; ++at) shares[at] = Half(ToHalf(static_cast<float>((at * 2654435761u) % 1000u) / 999.f));
    const auto game_of = [&](size_t at, int channel) { return static_cast<double>(game_specular[at][channel]); };
    const double met_off = off(reflect(1.f, std::vector<float>(pixels, 1.f), 1.f, true), game_of);
    const double share_off = off(reflect(2.f, shares, 1.f, true), [&](size_t at, int channel) { return game_of(at, channel) * (1. + shares[at]); });
    const bool none_kept = reflect(2.f, std::vector<float>(pixels, 0.f), 1.f, true) == game_specular;
    const float open_value = 64.f / 255.f;
    const double open_off = off(reflect(2.f, shares, open_value, false), [&](size_t at, int channel) { return game_of(at, channel) * open_value; });
    // CONTROL: the View's rotation transposed.
    for (int row = 0; row < 3; ++row) {
      for (int column = 0; column < 3; ++column) state.camera.view[(row * 4) + column] = static_cast<float>(rotation[column][row]);
    }
    const double transposed_off = off(reflect(1.f, std::vector<float>(pixels, 1.f), 1.f, true), game_of);
    state.camera = camera;
    std::printf("reflections: met everywhere at the game's light, the game's o0 within %.2e; light 2 at a share a, o0 x (1 + a) within %.2e; "
                "share 0 %s; Specular Occlusion alone, o0 x the open share within %.2e; CONTROL the rotation transposed %.3f off\n",
                met_off, share_off, (none_kept ? "bit for bit" : "CHANGED"), open_off, transposed_off);
    CHECK(met_off < 1e-4 && share_off < 1e-4 && none_kept && open_off < 1e-4);
    CHECK(transposed_off > .01);

    // g. DeferredSSR and DeferredSSRCombine (0x0FA22D5A, the census's bytes) under the rays' reflections: the march not
    //    drawn, the combine's scene into its target bit for bit in its place. CONTROLS: the game's combine changes the
    //    scene; Ray-Traced Reflections off: both the game's.
    const auto combine_code = game_code("0x0FA22D5A.ps_5_0.cso", 0x0FA22D5A);
    ComPtr<ID3D11PixelShader> combine;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(combine_code.data(), combine_code.size(), nullptr, combine.GetAddressOf())));
    std::vector<Texel> scene_texels(pixels);
    std::vector<Texel> marched_texels(pixels);
    for (size_t at = 0; at < pixels; ++at) {
      for (int channel = 0; channel < 3; ++channel) {
        scene_texels[at][channel] = static_cast<float>(((at * 7) + (channel * 13)) % 97) / 31.f;
        marched_texels[at][channel] = static_cast<float>(((at * 5) + (channel * 3)) % 89) / 17.f;
      }
      scene_texels[at][3] = 1.f;
      marched_texels[at][3] = 1.f;
    }
    const auto scene_srv = Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, scene_texels.data(), WIDTH * 16).Get());
    const auto marched_srv = Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, marched_texels.data(), WIDTH * 16).Get());
    const auto combined = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto combined_rtv = Rtv(combined.Get());
    ray_state.settings.reflections = true;
    const auto run_combine = [&](bool hooked, bool* replaced) {
      constexpr std::array<float, 4> CLEAR = {-1.f, -1.f, -1.f, -1.f};
      context->ClearRenderTargetView(combined_rtv.Get(), CLEAR.data());
      const std::array<ID3D11ShaderResourceView*, 4> views = {scene_srv.Get(), marched_srv.Get(), marched_srv.Get(), plane.surface.Get()};
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->IASetInputLayout(nullptr);
      context->VSSetShader(sky_vertex.Get(), nullptr, 0);
      context->PSSetShader(combine.Get(), nullptr, 0);
      context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->RSSetState(nullptr);
      context->RSSetViewports(1, &viewport);
      context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      context->OMSetRenderTargets(1, combined_rtv.GetAddressOf(), nullptr);
      *replaced = hooked && rays::ReplaceReflectionCombine(&mock_list);
      if (!*replaced) context->Draw(3, 0);
      const std::array<ID3D11ShaderResourceView*, 4> no_views = {};
      context->PSSetShaderResources(0, static_cast<UINT>(no_views.size()), no_views.data());
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return ReadBack<Texel>(combined.Get(), WIDTH, HEIGHT);
    };
    const auto march_skipped = [&] {
      context->PSSetShaderResources(0, 1, plane.normals.GetAddressOf());
      const bool skipped = rays::SkipReflectionMarch(&mock_list);
      ID3D11ShaderResourceView* no_view = nullptr;
      context->PSSetShaderResources(0, 1, &no_view);
      return skipped;
    };
    bool replaced = false;
    const auto copied = run_combine(true, &replaced);
    const bool skipped = march_skipped();
    bool game_replaced = true;
    const auto game_combined = run_combine(false, &game_replaced);
    ray_state.settings.reflections = false;
    bool off_replaced = true;
    run_combine(true, &off_replaced);
    const bool off_skipped = march_skipped();
    const bool copy_exact = std::ranges::equal(copied, scene_texels);
    double game_changed = 0.;
    for (size_t at = 0; at < pixels; ++at) {
      for (int channel = 0; channel < 3; ++channel) game_changed = std::max(game_changed, static_cast<double>(std::abs(game_combined[at][channel] - scene_texels[at][channel])));
    }
    std::printf("screen-space reflections under the rays': march skipped %d, combine replaced %d with its scene %s; CONTROLS the game's combine "
                "changes the scene by up to %.3f, the reflections off: skipped %d, replaced %d\n",
                skipped, replaced, (copy_exact ? "bit for bit" : "DIFFERENT"), game_changed, off_skipped, off_replaced);
    CHECK(skipped && replaced && copy_exact);
    CHECK(!game_replaced && game_changed > .1 && !off_skipped && !off_replaced);
    runtime.settings.reflections = false;
    runtime.settings.specular_occlusion = false;
    runtime.reflected = false;
    ray_state.settings.specular_occlusion = false;
    bridge.rt_reflection = {};
    bridge.rt_specular = {};

    bridge.rt_sun.uav.Reset();
    bridge.rt_visibility.srv.Reset();
    runtime.path_ambient_on = false;
    ray_state.settings.path_ambient = false;
    dlaa::rays = false;
  }

  // 10. GT-VBAO in the game's SSAO's place.
  begin_part(10);
  {
    namespace screen = divinity2::screen_space;
    constexpr UINT AO_WIDTH = WIDTH;
    constexpr UINT AO_HEIGHT = HEIGHT;
    constexpr size_t AO_PIXELS = static_cast<size_t>(AO_WIDTH) * AO_HEIGHT;
    const auto game_shader = [&](const std::string& name, uint32_t hash) {
      const auto code = game_code(name, hash);
      ComPtr<ID3D11PixelShader> shader;
      REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf())));
      return shader;
    };
    const auto reinterleave = game_shader("0x2CA00ABD.ps_5_0.cso", 0x2CA00ABD);
    const auto blur = game_shader("0x6FFB511E.ps_5_0.cso", 0x6FFB511E);
    // The post passes' vertex outputs as the game's pixel shaders read them: SV_Position, TexCoord0 (uv).
    const char* vertex_source =
        "void main(uint id : SV_VertexID, out float4 position : SV_Position0, out float2 uv : TexCoord0) {"
        " uv = float2((id << 1) & 2, id & 2); position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }";
    ComPtr<ID3DBlob> vertex_blob;
    REQUIRE(SUCCEEDED(D3DCompile(vertex_source, std::strlen(vertex_source), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, vertex_blob.GetAddressOf(), nullptr)));
    ComPtr<ID3D11VertexShader> post_vertex;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(), nullptr, post_vertex.GetAddressOf())));
    const D3D11_SAMPLER_DESC point_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> point_clamp;
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&point_desc, point_clamp.GetAddressOf())));
    // The scene (BuildWallScene) through CITY's camera, unjittered.
    const WallScene scene = BuildWallScene(Inverse(Rows(CITY.data() + 32)), AO_WIDTH, AO_HEIGHT);
    const auto& kind = scene.kind;
    const auto depth = Srv(MakeTexture(AO_WIDTH, AO_HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, scene.depth.data(), AO_WIDTH * 4).Get());
    const auto normals = Srv(MakeTexture(AO_WIDTH, AO_HEIGHT, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE, scene.normals.data(), AO_WIDTH * 4).Get());
    const auto world_normals = Srv(MakeTexture(AO_WIDTH, AO_HEIGHT, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE, scene.world_normals.data(), AO_WIDTH * 4).Get());
    // PPSAO's four slices (R8, half size): 0.5, what the game's reinterleave writes as its AO.
    const std::vector<uint8_t> slice_texels(static_cast<size_t>(AO_WIDTH / 2) * (AO_HEIGHT / 2), 128);
    std::array<ComPtr<ID3D11ShaderResourceView>, 4> slices;
    for (auto& slice : slices) slice = Srv(MakeTexture(AO_WIDTH / 2, AO_HEIGHT / 2, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, slice_texels.data(), AO_WIDTH / 2).Get());
    PerView ao_view = CITY;
    ao_view[54] = static_cast<float>(AO_WIDTH);
    ao_view[55] = static_cast<float>(AO_HEIGHT);
    const auto constant_buffer = [&](const void* data, UINT bytes) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
      ComPtr<ID3D11Buffer> buffer;
      REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
      return buffer;
    };
    const auto per_view = constant_buffer(ao_view.data(), 240);
    const auto other_buffer = constant_buffer(CITY.data(), 240);
    const auto target_of = [&] {
      return MakeTexture(AO_WIDTH, AO_HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    };
    const auto first = target_of();
    const auto second = target_of();
    const auto third = target_of();
    const D3D11_VIEWPORT ao_viewport = {.Width = AO_WIDTH, .Height = AO_HEIGHT, .MaxDepth = 1.f};
    const auto post_pass = [&](ID3D11PixelShader* shader, std::span<ID3D11ShaderResourceView* const> views, ID3D11Texture2D* target) {
      const auto rtv = Rtv(target);
      context->IASetInputLayout(nullptr);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(post_vertex.Get(), nullptr, 0);
      context->PSSetShader(shader, nullptr, 0);
      context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      context->PSSetSamplers(0, 1, point_clamp.GetAddressOf());
      context->RSSetState(nullptr);
      context->RSSetViewports(1, &ao_viewport);
      context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
    };
    const auto unbind = [&] {
      const std::array<ID3D11ShaderResourceView*, 6> no_views = {};
      context->PSSetShaderResources(0, static_cast<UINT>(no_views.size()), no_views.data());
      context->OMSetRenderTargets(0, nullptr, nullptr);
      ID3D11Buffer* no_buffer = nullptr;
      context->PSSetConstantBuffers(12, 1, &no_buffer);
    };
    // PPSAO's four draws (GBuffer1 at t0, PerView at b12) through SkipSao, then the reinterleave's draw (its depth, slices,
    // point sampler and target; another buffer at b12) through OnReinterleave / OnReinterleaveDrawn: the texels, how many
    // PPSAO draws were skipped, and whether the game's shader and bindings are back after.
    struct AoRun {
      std::vector<uint32_t> texels;
      int skipped = 0;
      bool restored = false;
    };
    const auto run_chain = [&](ID3D11ShaderResourceView* gbuffer1, float mode) {
      AoRun run;
      rays::lighting_rows.ssao_mode = mode;
      context->PSSetShaderResources(0, 1, &gbuffer1);
      context->PSSetConstantBuffers(12, 1, per_view.GetAddressOf());
      for (int draw = 0; draw < 4; ++draw) run.skipped += screen::SkipSao(&mock_list) ? 1 : 0;
      context->PSSetConstantBuffers(12, 1, other_buffer.GetAddressOf());
      const std::array<ID3D11ShaderResourceView*, 5> views = {depth.Get(), slices[0].Get(), slices[1].Get(), slices[2].Get(), slices[3].Get()};
      post_pass(reinterleave.Get(), views, first.Get());
      screen::OnReinterleave(&mock_list);
      context->Draw(3, 0);
      screen::OnReinterleaveDrawn(&mock_list);
      ComPtr<ID3D11PixelShader> bound;
      context->PSGetShader(bound.GetAddressOf(), nullptr, nullptr);
      ComPtr<ID3D11ShaderResourceView> normals_slot;
      context->PSGetShaderResources(5, 1, normals_slot.GetAddressOf());
      ComPtr<ID3D11Buffer> settings_slot;
      ComPtr<ID3D11Buffer> view_slot;
      context->PSGetConstantBuffers(1, 1, settings_slot.GetAddressOf());
      context->PSGetConstantBuffers(12, 1, view_slot.GetAddressOf());
      run.restored = bound.Get() == reinterleave.Get() && !normals_slot && !settings_slot && view_slot.Get() == other_buffer.Get();
      unbind();
      run.texels = ReadBack<uint32_t>(first.Get(), AO_WIDTH, AO_HEIGHT);
      return run;
    };
    const auto red = [](uint32_t texel) { return static_cast<double>(texel & 1023u) / 1023.; };
    // The mean visibility over the open ground and the corner, and the corner's most.
    struct AoStats {
      double open = 0.;
      double corner = 0.;
      double corner_most = 0.;
    };
    const auto stats_of = [&](const std::vector<uint32_t>& texels) {
      AoStats stats;
      int open_count = 0;
      int corner_count = 0;
      for (size_t at = 0; at < AO_PIXELS; ++at) {
        if (kind[at] == 1) {
          stats.open += red(texels[at]);
          ++open_count;
        } else if (kind[at] == 2) {
          stats.corner += red(texels[at]);
          stats.corner_most = std::max(stats.corner_most, red(texels[at]));
          ++corner_count;
        }
      }
      REQUIRE(open_count > 100 * AREA_SCALE && corner_count > 20 * AREA_SCALE);
      stats.open /= open_count;
      stats.corner /= corner_count;
      return stats;
    };
    rays::lighting_rows = {.ssao_radius = 2.f, .ssao_thickness = .1f, .ssao_quality = 1.f, .ssao_directions = 1.f};
    const AoRun ours = run_chain(normals.Get(), 1.f);
    // The noise's frame: the main view's under an upscaler, 0 for a picture of another size (the inventory's portrait).
    {
      const auto kept_size = state.depth_size;
      const float kept_method = std::exchange(dlaa::sliders.method, 5.f);
      const uint64_t kept_frame = std::exchange(screen::internal::state.frame, 5);
      state.depth_size = {AO_WIDTH, AO_HEIGHT};
      run_chain(normals.Get(), 1.f);
      const float main_noise = screen::internal::state.uploaded.frame;
      state.depth_size = {AO_WIDTH / 2, AO_HEIGHT / 2};
      run_chain(normals.Get(), 1.f);
      const float portrait_noise = screen::internal::state.uploaded.frame;
      std::printf("GT-VBAO's noise under an upscaler: frame %.0f in the main view, %.0f in another picture\n", main_noise, portrait_noise);
      CHECK(main_noise == 5.f && portrait_noise == 0.f);
      state.depth_size = kept_size;
      dlaa::sliders.method = kept_method;
      screen::internal::state.frame = kept_frame;
    }
    const AoRun game = run_chain(normals.Get(), 0.f);
    const AoRun wrong_frame = run_chain(world_normals.Get(), 1.f);
    size_t depth_differs = 0;
    for (size_t at = 0; at < AO_PIXELS; ++at) depth_differs += ((ours.texels[at] >> 10) & 1023u) != ((game.texels[at] >> 10) & 1023u) ? 1 : 0;
    const AoStats ours_stats = stats_of(ours.texels);
    const AoStats game_stats = stats_of(game.texels);
    const AoStats wrong_stats = stats_of(wrong_frame.texels);
    std::printf("GT-VBAO in the reinterleave's place: PPSAO skipped %d / 4, the game's bindings back %d, its depth (green) the game's in all but %zu "
                "pixels; visibility: open ground %.3f, the corner %.3f (most %.3f); CONTROLS the game's (off: %d skipped) %.3f / %.3f, the "
                "world normal in GBuffer1: open ground %.3f\n",
                ours.skipped, ours.restored, depth_differs, ours_stats.open, ours_stats.corner, ours_stats.corner_most, game.skipped,
                game_stats.open, game_stats.corner, wrong_stats.open);
    CHECK(ours.skipped == 4 && ours.restored && game.skipped == 0 && game.restored && depth_differs == 0);
    CHECK(ours_stats.open >= .97 && ours_stats.corner <= .7);
    CHECK(std::abs(game_stats.open - (128. / 255.)) < 1e-3 && std::abs(game_stats.corner - (128. / 255.)) < 1e-3 && wrong_stats.open < .9);
    // The game's PPSAO_Blur twice over GT-VBAO's target (DeltaUV across, then down): the open ground stays open, the corner
    // dark; CONTROL: the blur changed the texture (it ran on it).
    const std::array<float, 4> across_delta = {1.f / AO_WIDTH, 0.f, 0.f, 0.f};
    const std::array<float, 4> down_delta = {0.f, 1.f / AO_HEIGHT, 0.f, 0.f};
    const auto across_buffer = constant_buffer(across_delta.data(), 16);
    const auto down_buffer = constant_buffer(down_delta.data(), 16);
    const auto blur_pass = [&](ID3D11Texture2D* source, ID3D11Buffer* delta, ID3D11Texture2D* target) {
      const auto source_view = Srv(source);
      ID3D11ShaderResourceView* view_pointer = source_view.Get();
      post_pass(blur.Get(), std::span(&view_pointer, 1), target);
      context->PSSetConstantBuffers(0, 1, &delta);
      context->Draw(3, 0);
      unbind();
    };
    run_chain(normals.Get(), 1.f);
    blur_pass(first.Get(), across_buffer.Get(), second.Get());
    blur_pass(second.Get(), down_buffer.Get(), third.Get());
    const auto blurred = ReadBack<uint32_t>(third.Get(), AO_WIDTH, AO_HEIGHT);
    const AoStats blurred_stats = stats_of(blurred);
    double blur_changed = 0.;
    for (size_t at = 0; at < AO_PIXELS; ++at) blur_changed = std::max(blur_changed, std::abs(red(blurred[at]) - red(ours.texels[at])));
    std::printf("the game's blur over it: open ground %.3f, the corner %.3f; CONTROL it changed the texture by up to %.3f\n", blurred_stats.open,
                blurred_stats.corner, blur_changed);
    CHECK(blurred_stats.open >= .97 && blurred_stats.corner <= .7 && blur_changed > .02);
    rays::lighting_rows = {};
    screen::internal::state.device.Reset();
    screen::internal::state.vbao.Reset();
    screen::internal::state.ao_constants.Reset();
  }

  // 11. GT-VBGI at ClusteredLightingWithSSAO's draw.
  begin_part(11);
  {
    namespace screen = divinity2::screen_space;
    constexpr UINT GI_WIDTH = WIDTH;
    constexpr UINT GI_HEIGHT = HEIGHT;
    constexpr size_t GI_PIXELS = static_cast<size_t>(GI_WIDTH) * GI_HEIGHT;
    // The main camera: CITY at 3840 x 2160 through the module's upload hook, jittered (section 1's jitter), wanted for
    // GT-VBGI alone.
    dlaa::sliders.method = 0.f;
    dlaa::rays = false;
    dlaa::screen_effects = true;
    state.display = {GI_WIDTH, GI_HEIGHT};
    state.depth_size = {GI_WIDTH, GI_HEIGHT};
    state.jitter = jitter;
    PerView camera_a = CITY;
    camera_a[54] = static_cast<float>(GI_WIDTH);
    camera_a[55] = static_cast<float>(GI_HEIGHT);
    // A second camera 0.5 m right and 0.3 m back along the ground (View's translation and the view-projection again).
    PerView camera_b = camera_a;
    {
      const std::array<double, 3> moved = {.5, 0., -.3};
      for (int row = 0; row < 3; ++row) {
        camera_b[(row * 4) + 3] -= static_cast<float>((CITY[row * 4] * moved[0]) + (CITY[(row * 4) + 1] * moved[1]) + (CITY[(row * 4) + 2] * moved[2]));
      }
      for (int k = 0; k < 3; ++k) camera_b[48 + k] += static_cast<float>(moved[k]);
      const Matrix moved_vp = Multiply(Rows(CITY.data() + 16), Rows(camera_b.data()));
      for (int index = 0; index < 16; ++index) camera_b[32 + index] = static_cast<float>(moved_vp[index]);
    }
    const auto upload = [&](PerView camera) {
      state.camera = {};
      Upload(camera_buffer.Get(), &camera);
      REQUIRE(state.camera.frame == state.frame);
      return state.camera;
    };
    const dlaa::internal::Camera kept_a = upload(camera_a);
    const WallScene scene = BuildWallScene(Rows(kept_a.inverse_view_projection.data()), GI_WIDTH, GI_HEIGHT);
    // The G-buffer: the ground's base colour 64 / 255 (or `ground_base`, metal `ground_metal`), the wall's 128 / 255, both
    // lit shading model, reflectance 0.5; the scene the sun lit: the wall (1, 0.5, 0.25), the ground black.
    const auto gbuffer_of = [&](uint8_t ground_base, uint8_t ground_metal) {
      std::vector<std::array<uint8_t, 4>> base(GI_PIXELS);
      std::vector<std::array<uint8_t, 4>> material(GI_PIXELS);
      for (size_t at = 0; at < GI_PIXELS; ++at) {
        const bool wall = scene.from_wall[at] < 0.;
        const uint8_t colour = wall ? uint8_t{128} : ground_base;
        base[at] = {colour, colour, colour, 255};
        material[at] = {128, 128, wall ? uint8_t{0} : ground_metal, 0};
      }
      return std::array<ComPtr<ID3D11ShaderResourceView>, 2>{
          Srv(MakeTexture(GI_WIDTH, GI_HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, base.data(), GI_WIDTH * 4).Get()),
          Srv(MakeTexture(GI_WIDTH, GI_HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, material.data(), GI_WIDTH * 4).Get())};
    };
    const auto depth = Srv(MakeTexture(GI_WIDTH, GI_HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, scene.depth.data(), GI_WIDTH * 4).Get());
    const auto normals = Srv(MakeTexture(GI_WIDTH, GI_HEIGHT, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE, scene.normals.data(), GI_WIDTH * 4).Get());
    const auto world_normals =
        Srv(MakeTexture(GI_WIDTH, GI_HEIGHT, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE, scene.world_normals.data(), GI_WIDTH * 4).Get());
    std::vector<std::array<uint16_t, 4>> lit(GI_PIXELS);
    for (size_t at = 0; at < GI_PIXELS; ++at) {
      lit[at] = (scene.from_wall[at] < 0.) ? std::array<uint16_t, 4>{ToHalf(1.f), ToHalf(.5f), ToHalf(.25f), ToHalf(1.f)}
                                           : std::array<uint16_t, 4>{0, 0, 0, ToHalf(1.f)};
    }
    // ClusteredLightingWithSSAO drawn into a copy of the lit scene (its G-buffer at t2-t4 and t6) through OnLit: the scene
    // after, a frame later each time (GT-VBGI runs once a frame).
    const auto run_lit = [&](ID3D11ShaderResourceView* gbuffer1, const std::array<ComPtr<ID3D11ShaderResourceView>, 2>& gbuffer) {
      screen::OnPresent(nullptr, nullptr, nullptr, nullptr, 0, nullptr);
      const auto target = MakeTexture(GI_WIDTH, GI_HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
                                      lit.data(), GI_WIDTH * 8);
      const auto rtv = Rtv(target.Get());
      const std::array<ID3D11ShaderResourceView*, 5> views = {gbuffer1, gbuffer[0].Get(), gbuffer[1].Get(), nullptr, depth.Get()};
      context->PSSetShaderResources(2, static_cast<UINT>(views.size()), views.data());
      context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
      screen::OnLit(&mock_list);
      const std::array<ID3D11ShaderResourceView*, 5> no_views = {};
      context->PSSetShaderResources(2, static_cast<UINT>(no_views.size()), no_views.data());
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return ReadBack<std::array<uint16_t, 4>>(target.Get(), GI_WIDTH, GI_HEIGHT);
    };
    // The light added near the wall (the ground within 0.5 m of it: each channel's sum) and far from it (5 m and more,
    // past the radius: the most of any channel), whether alpha stayed 1, and whether anything changed at all.
    struct Added {
      std::array<double, 3> near_sum = {};
      double far_most = 0.;
      bool alpha_kept = true;
      bool changed = false;
    };
    const auto added_of = [&](const std::vector<std::array<uint16_t, 4>>& after) {
      Added added;
      for (size_t at = 0; at < GI_PIXELS; ++at) {
        for (int channel = 0; channel < 3; ++channel) {
          const double light = Half(after[at][channel]) - Half(lit[at][channel]);
          added.changed = added.changed || after[at][channel] != lit[at][channel];
          if (scene.from_wall[at] >= 0. && scene.from_wall[at] < .5) added.near_sum[channel] += light;
          if (scene.from_wall[at] >= 5.) added.far_most = std::max(added.far_most, std::abs(light));
        }
        added.alpha_kept = added.alpha_kept && after[at][3] == lit[at][3];
      }
      return added;
    };
    auto& rows = rays::lighting_rows;
    // GT-VBGI at full resolution, one frame, no smoothing (a deterministic bounce): Strength 1, Radius 4 m, Quality 32, 4
    // directions.
    rows = {.light_bounce_strength = 1.f, .light_bounce_radius = 4.f, .light_bounce_resolution = 0.f, .light_bounce_quality = 2.f,
            .light_bounce_directions = 2.f, .light_bounce_temporal = 0.f, .light_bounce_denoise = 0.f, .light_bounce_checkerboard = 0.f};
    rays::sliders.light_bounce = 0.f;
    const auto grey = gbuffer_of(64, 0);
    const Added ours = added_of(run_lit(normals.Get(), grey));
    const Added lighter = added_of(run_lit(normals.Get(), gbuffer_of(191, 0)));
    const Added metal = added_of(run_lit(normals.Get(), gbuffer_of(64, 255)));
    const Added wrong_frame = added_of(run_lit(world_normals.Get(), grey));
    rows.light_bounce_strength = 0.f;
    const Added off = added_of(run_lit(normals.Get(), grey));
    rows.light_bounce_strength = 1.f;
    rays::sliders.light_bounce = 1.f;
    const Added rays_bounce = added_of(run_lit(normals.Get(), grey));
    rays::sliders.light_bounce = 0.f;
    const double ratio = lighter.near_sum[0] / ours.near_sum[0];
    const double wrong_change = std::abs(wrong_frame.near_sum[0] - ours.near_sum[0]) / ours.near_sum[0];
    std::printf("GT-VBGI: the ground by the lit wall gets %.3f / %.3f / %.3f (green / red %.3f, blue / red %.3f), past the radius at most %.2e, "
                "alpha kept %d; base 191 / 64 gives %.4f x (the bytes' %.4f), metal %.2e; CONTROLS the world normal in GBuffer1 changes it by "
                "%.0f%%, Strength 0 changed %d, the rays' bounce chosen changed %d\n",
                ours.near_sum[0], ours.near_sum[1], ours.near_sum[2], ours.near_sum[1] / ours.near_sum[0], ours.near_sum[2] / ours.near_sum[0],
                ours.far_most, ours.alpha_kept, ratio, 191. / 64., metal.near_sum[0], 100. * wrong_change, off.changed, rays_bounce.changed);
    CHECK(ours.near_sum[0] > AREA_SCALE && std::abs((ours.near_sum[1] / ours.near_sum[0]) - .5) < .01 && std::abs((ours.near_sum[2] / ours.near_sum[0]) - .25) < .01);
    CHECK(ours.far_most < 1e-3 && ours.alpha_kept && std::abs(ratio - (191. / 64.)) < .01 && std::abs(metal.near_sum[0]) < 1e-3);
    CHECK(wrong_change > .2 && !off.changed && !rays_bounce.changed);

    // bounce_gbuffer.hlsli through the camera OnLit uploaded (b11), its G-buffer at t42-t45: each pixel's camera-space
    // position against the cast's (the jittered rows undone), its normal, its diffuse colour and its pixels per metre;
    // with the camera moved a frame later, its place in the last frame's pixels (the unjittered view-projection) and its
    // distance from the last camera. CONTROLS: the rows without the jitter, GBuffer1's world normal, the moved camera's
    // own view-projection.
    std::string root = __FILE__;
    root = root.substr(0, root.find_last_of("\\/"));
    root = root.substr(0, root.find_last_of("\\/"));
    root = root.substr(0, root.find_last_of("\\/"));
    std::ranges::replace(root, '\\', '/');
    // Named as if in the add-on's folder: its includes are found from there.
    const std::string probe_source =
        "#include \"bounce_gbuffer.hlsli\"\n"
        "void main(float4 v0 : SV_Position, out float4 o0 : SV_Target0, out float4 o1 : SV_Target1, out float4 o2 : SV_Target2) {\n"
        "  const int2 texel = int2(v0.xy); const float3 position = BounceViewPosition(texel);\n"
        "  o0 = float4(position, BounceDepth(texel)); o1 = float4(BounceViewNormal(texel), BouncePixelsPerMetre(length(position)));\n"
        "  o2 = float4(BouncePrevious(position), BounceDiffuseAlbedo(texel).r); }\n";
    ComPtr<ID3DBlob> probe_blob;
    ComPtr<ID3DBlob> probe_errors;
    const HRESULT probe_compiled = D3DCompile(probe_source.data(), probe_source.size(), (root + "/src/games/divinity2originalsindefinitive/probe.hlsl").c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE,
                                              "main", "ps_5_0", 0, 0, probe_blob.GetAddressOf(), probe_errors.GetAddressOf());
    if (FAILED(probe_compiled) && probe_errors) std::printf("%s\n", static_cast<const char*>(probe_errors->GetBufferPointer()));
    REQUIRE(SUCCEEDED(probe_compiled));
    ComPtr<ID3D11PixelShader> probe;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(probe_blob->GetBufferPointer(), probe_blob->GetBufferSize(), nullptr, probe.GetAddressOf())));
    const char* probe_vertex_source =
        "float4 main(uint id : SV_VertexID) : SV_Position { const float2 uv = float2((id << 1) & 2, id & 2); return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }";
    ComPtr<ID3DBlob> probe_vertex_blob;
    REQUIRE(SUCCEEDED(D3DCompile(probe_vertex_source, std::strlen(probe_vertex_source), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0,
                                 probe_vertex_blob.GetAddressOf(), nullptr)));
    ComPtr<ID3D11VertexShader> probe_vertex;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(probe_vertex_blob->GetBufferPointer(), probe_vertex_blob->GetBufferSize(), nullptr, probe_vertex.GetAddressOf())));
    const auto run_probe = [&](ID3D11ShaderResourceView* gbuffer1, ID3D11Buffer* view) {
      std::array<ComPtr<ID3D11Texture2D>, 3> outputs;
      std::array<ComPtr<ID3D11RenderTargetView>, 3> output_rtvs;
      std::array<ID3D11RenderTargetView*, 3> output_pointers = {};
      for (size_t index = 0; index < outputs.size(); ++index) {
        outputs[index] = MakeTexture(GI_WIDTH, GI_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
        output_rtvs[index] = Rtv(outputs[index].Get());
        output_pointers[index] = output_rtvs[index].Get();
      }
      const std::array<ID3D11ShaderResourceView*, 4> views = {gbuffer1, grey[0].Get(), grey[1].Get(), depth.Get()};
      const D3D11_VIEWPORT viewport = {.Width = GI_WIDTH, .Height = GI_HEIGHT, .MaxDepth = 1.f};
      context->IASetInputLayout(nullptr);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(probe_vertex.Get(), nullptr, 0);
      context->PSSetShader(probe.Get(), nullptr, 0);
      context->PSSetShaderResources(42, static_cast<UINT>(views.size()), views.data());
      context->PSSetConstantBuffers(11, 1, &view);
      context->RSSetState(nullptr);
      context->RSSetViewports(1, &viewport);
      context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      context->OMSetRenderTargets(3, output_pointers.data(), nullptr);
      context->Draw(3, 0);
      const std::array<ID3D11ShaderResourceView*, 4> no_views = {};
      context->PSSetShaderResources(42, static_cast<UINT>(no_views.size()), no_views.data());
      context->OMSetRenderTargets(0, nullptr, nullptr);
      std::array<std::vector<std::array<float, 4>>, 3> values;
      for (size_t index = 0; index < outputs.size(); ++index) values[index] = ReadBack<std::array<float, 4>>(outputs[index].Get(), GI_WIDTH, GI_HEIGHT);
      return values;
    };
    // Frame 1 (camera A, as cast): positions, normals, diffuse colour, pixels per metre.
    run_lit(normals.Get(), grey);
    const auto probed = run_probe(normals.Get(), screen::internal::state.bounce_view.Get());
    const auto probed_world = run_probe(world_normals.Get(), screen::internal::state.bounce_view.Get());
    double position_worst = 0.;
    double unjittered_worst = 0.;
    double normal_worst = 0.;
    double world_normal_worst = 0.;
    double albedo_worst = 0.;
    double scale_worst = 0.;
    for (UINT py = 0; py < GI_HEIGHT; ++py) {
      for (UINT px = 0; px < GI_WIDTH; ++px) {
        const size_t at = (static_cast<size_t>(py) * GI_WIDTH) + px;
        if (!(scene.depth[at] < 1.f)) continue;
        const auto& expected = scene.positions[at];
        const double z = static_cast<double>(scene.depth[at]) * 100.;
        const double ndc_x = ((px + .5) / GI_WIDTH * 2.) - 1.;
        const double ndc_y = 1. - ((py + .5) / GI_HEIGHT * 2.);
        const double length = std::sqrt((expected[0] * expected[0]) + (expected[1] * expected[1]) + (expected[2] * expected[2]));
        for (int k = 0; k < 3; ++k) {
          position_worst = std::max(position_worst, std::abs(probed[0][at][k] - expected[k]) / length);
          normal_worst = std::max(normal_worst, std::abs(probed[1][at][k] - scene.view_normals[at][k]));
          world_normal_worst = std::max(world_normal_worst, std::abs(probed_world[1][at][k] - scene.view_normals[at][k]));
        }
        unjittered_worst = std::max(unjittered_worst, std::max(std::abs((ndc_x * z / CITY[16]) - expected[0]), std::abs((ndc_y * z / CITY[21]) - expected[1])) / length);
        const double albedo = ((scene.from_wall[at] < 0.) ? 128. : 64.) / 255.;
        albedo_worst = std::max(albedo_worst, std::abs(probed[2][at][3] - albedo));
        scale_worst = std::max(scale_worst, std::abs((probed[1][at][3] / (.5 * GI_HEIGHT * CITY[21] / length)) - 1.));
      }
    }
    // Frame 2 (camera B, the same textures): the last frame's pixel and distance against the CPU's (A's unjittered
    // view-projection on the world point B's View puts there).
    const dlaa::internal::Camera kept_b = upload(camera_b);
    run_lit(normals.Get(), grey);
    const auto moved = run_probe(normals.Get(), screen::internal::state.bounce_view.Get());
    const Matrix view_b = Rows(kept_b.view.data());
    double previous_worst = 0.;
    double distance_worst = 0.;
    double own_camera_least = 1e30;
    for (size_t at = 0; at < GI_PIXELS; ++at) {
      if (!(scene.depth[at] < 1.f)) continue;
      // The world point: B's rotation transposed on the position less its translation.
      std::array<double, 4> world = {0., 0., 0., 1.};
      for (int k = 0; k < 3; ++k) {
        for (int row = 0; row < 3; ++row) world[k] += view_b[(row * 4) + k] * (moved[0][at][row] - view_b[(row * 4) + 3]);
      }
      const auto pixel_through = [&](const std::array<float, 16>& view_projection) {
        const auto clip = Apply(Rows(view_projection.data()), world);
        return std::array<double, 2>{((clip[0] / clip[3] * .5) + .5) * GI_WIDTH, ((clip[1] / clip[3] * -.5) + .5) * GI_HEIGHT};
      };
      const auto expected = pixel_through(kept_a.view_projection);
      const auto own = pixel_through(kept_b.view_projection);
      previous_worst = std::max(previous_worst, std::max(std::abs(moved[2][at][0] - expected[0]), std::abs(moved[2][at][1] - expected[1])));
      own_camera_least = std::min(own_camera_least, std::max(std::abs(moved[2][at][0] - own[0]), std::abs(moved[2][at][1] - own[1])));
      const double distance = std::sqrt(((world[0] - kept_a.position[0]) * (world[0] - kept_a.position[0])) + ((world[1] - kept_a.position[1]) * (world[1] - kept_a.position[1]))
                                        + ((world[2] - kept_a.position[2]) * (world[2] - kept_a.position[2])));
      distance_worst = std::max(distance_worst, std::abs(moved[2][at][2] - distance));
    }
    std::printf("GT-VBGI's view of the G-buffer: positions within %.2e of the cast (relative), normals %.2e, diffuse "
                "colour %.2e, pixels per metre %.2e; the last frame's pixel %.2e px (the bar 0.03 px), distance "
                "%.2e m; CONTROLS the rows without the jitter %.2e, the world normal %.3f, the moved camera's own "
                "view-projection %.2f px off at least\n",
                position_worst, normal_worst, albedo_worst, scale_worst, previous_worst, distance_worst,
                unjittered_worst, world_normal_worst, own_camera_least);
    // The jitter's footprint shrinks with the pixels (1.75e-3 at 256 wide, 1.2e-4 here): the positions' bar 2e-5 (it was
    // 1e-4), the control over twice it. The last frame's pixel through the kept float rows: 0.0120 px off on the 5090,
    // 0.0123 on WARP at 3840 x 2160, the bar 0.03 px.
    CHECK(position_worst < 2e-5 && normal_worst < 2e-3 && albedo_worst < 1e-6 && scale_worst < 1e-4);
    CHECK(previous_worst < 0.03 && distance_worst < 1e-3);
    CHECK(unjittered_worst > 5e-5 && world_normal_worst > .1 && own_camera_least > 1.);
    // Strength at 0: the next present lets its textures go.
    CHECK(talesofarise::ue_light_bounce::internal::objects.device != nullptr);
    rows.light_bounce_strength = 0.f;
    screen::OnPresent(nullptr, nullptr, nullptr, nullptr, 0, nullptr);
    const bool bounce_gone = talesofarise::ue_light_bounce::internal::objects.device == nullptr;
    std::printf("GT-VBGI off: its textures %s\n", (bounce_gone ? "gone" : "KEPT"));
    CHECK(bounce_gone);
    rows = {};
    dlaa::screen_effects = false;
    talesofarise::ue_light_bounce::Release(device.Get());
    screen::internal::state.device.Reset();
    screen::internal::state.bounce_view.Reset();
    screen::internal::state.scene.Reset();
    screen::internal::state.scene_view.Reset();
  }

  // 12. Bend's screen-space shadows into the sun's mask.
  begin_part(12);
  {
    namespace screen = divinity2::screen_space;
    constexpr UINT SSS_WIDTH = WIDTH;
    constexpr UINT SSS_HEIGHT = HEIGHT;
    constexpr size_t SSS_PIXELS = static_cast<size_t>(SSS_WIDTH) * SSS_HEIGHT;
    const WallScene scene = BuildWallScene(Inverse(Rows(CITY.data() + 32)), SSS_WIDTH, SSS_HEIGHT);
    // The G-buffer pass's depth as the projection writes it (near 0, far 1), kept for this frame as LinearizeDepth's
    // on_draw keeps it.
    std::vector<float> device_depth(SSS_PIXELS, 1.f);
    for (size_t at = 0; at < SSS_PIXELS; ++at) {
      if (scene.depth[at] < 1.f) {
        const double z = static_cast<double>(scene.depth[at]) * 100.;
        device_depth[at] = static_cast<float>(((CITY[26] * z) + CITY[27]) / z);
      }
    }
    dlaa::screen_effects = true;
    state.display = {SSS_WIDTH, SSS_HEIGHT};
    state.depth_size = {SSS_WIDTH, SSS_HEIGHT};
    state.depth = Srv(MakeTexture(SSS_WIDTH, SSS_HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, device_depth.data(), SSS_WIDTH * 4).Get());
    state.depth_frame = state.frame;
    PerView sss_view = CITY;
    sss_view[54] = static_cast<float>(SSS_WIDTH);
    sss_view[55] = static_cast<float>(SSS_HEIGHT);
    const auto constant_buffer = [&](const void* data, UINT bytes) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
      ComPtr<ID3D11Buffer> buffer;
      REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
      return buffer;
    };
    const auto per_view = constant_buffer(sss_view.data(), 240);
    // PerFrame with the sun toward `toward` (LightPropertyMatrix column-major: row 0 in c0-c2's x).
    const auto per_frame_toward = [&](std::array<double, 3> toward) {
      const double length = std::sqrt((toward[0] * toward[0]) + (toward[1] * toward[1]) + (toward[2] * toward[2]));
      std::array<float, 36> registers = {};
      for (int k = 0; k < 3; ++k) registers[static_cast<size_t>(k) * 4] = static_cast<float>(toward[k] / length);
      return constant_buffer(registers.data(), sizeof(registers));
    };
    // The view's forward on the ground (toward the wall) and up.
    const double across_length = std::hypot(CITY[8], CITY[10]);
    const std::array<double, 3> across = {CITY[8] / across_length, 0., CITY[10] / across_length};
    // Behind the wall 27 degrees up (in front of the camera: 45 degrees up would lie in its plane), and behind the camera.
    const auto behind_wall = per_frame_toward({across[0], .5, across[2]});
    const auto behind_camera = per_frame_toward({-across[0], 1., -across[2]});
    // The mask's draw done (R8 at `lit`), its PerFrame at b13 and PerView at b12, then OnSunMaskDrawn: the mask after.
    const auto run_mask = [&](ID3D11Buffer* per_frame, uint8_t lit) {
      const std::vector<uint8_t> texels(SSS_PIXELS, lit);
      const auto mask = MakeTexture(SSS_WIDTH, SSS_HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, texels.data(), SSS_WIDTH);
      const auto rtv = Rtv(mask.Get());
      context->PSSetConstantBuffers(13, 1, &per_frame);
      context->PSSetConstantBuffers(12, 1, per_view.GetAddressOf());
      context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
      screen::OnSunMaskDrawn(&mock_list);
      ID3D11Buffer* no_buffer = nullptr;
      context->PSSetConstantBuffers(13, 1, &no_buffer);
      context->PSSetConstantBuffers(12, 1, &no_buffer);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return ReadBack<uint8_t>(mask.Get(), SSS_WIDTH, SSS_HEIGHT);
    };
    // The share of the ground within 0.5 m of the wall darker than half (Bend's contact shadow: past it the rays run more
    // than its thickness behind the wall), and of every pixel.
    const auto shadowed_share = [&](const std::vector<uint8_t>& mask, uint8_t lit) {
      std::array<double, 2> shares = {};
      int near_count = 0;
      for (size_t at = 0; at < SSS_PIXELS; ++at) {
        const bool dark = mask[at] < lit / 2;
        shares[1] += dark ? 1. : 0.;
        if (scene.from_wall[at] >= 0. && scene.from_wall[at] < .5) {
          shares[0] += dark ? 1. : 0.;
          ++near_count;
        }
      }
      REQUIRE(near_count > 100 * AREA_SCALE);
      return std::array<double, 2>{shares[0] / near_count, shares[1] / static_cast<double>(SSS_PIXELS)};
    };
    screen::shadow_rows = {.enabled = 1.f};
    const auto behind = run_mask(behind_wall.Get(), 255);
    const auto half = run_mask(behind_wall.Get(), 128);
    const auto front = run_mask(behind_camera.Get(), 255);
    screen::shadow_rows.enabled = 0.f;
    const auto off = run_mask(behind_wall.Get(), 255);
    const auto behind_shares = shadowed_share(behind, 255);
    const auto front_shares = shadowed_share(front, 255);
    // The game's mask x (1 - the occlusion): half the light gives half of each result (within an 8-bit step and a half).
    int half_worst = 0;
    for (size_t at = 0; at < SSS_PIXELS; ++at) half_worst = std::max(half_worst, std::abs((2 * static_cast<int>(half[at])) - static_cast<int>(behind[at])));
    const bool off_kept = std::ranges::all_of(off, [](uint8_t texel) { return texel == 255; });
    std::printf("Bend into the sun's mask: the sun behind the wall shadows %.1f%% of the ground within 0.5 m of it (%.1f%% of the picture); the "
                "game's half-lit mask keeps half (within %d / 255); CONTROLS the sun behind the camera: %.1f%% / %.1f%%, Bend off: the mask "
                "%s\n",
                100. * behind_shares[0], 100. * behind_shares[1], half_worst, 100. * front_shares[0], 100. * front_shares[1],
                (off_kept ? "kept" : "CHANGED"));
    CHECK(behind_shares[0] > .9 && half_worst <= 3);
    CHECK(front_shares[0] < .05 && front_shares[1] < .02 && off_kept);
    // On, a present keeps its textures; off, the next one lets them go.
    screen::shadow_rows.enabled = 1.f;
    screen::OnPresent(nullptr, nullptr, nullptr, nullptr, 0, nullptr);
    CHECK(talesofarise::ue_screen_space_shadows::internal::objects.device != nullptr);
    screen::shadow_rows.enabled = 0.f;
    screen::OnPresent(nullptr, nullptr, nullptr, nullptr, 0, nullptr);
    const bool bend_gone = talesofarise::ue_screen_space_shadows::internal::objects.device == nullptr;
    std::printf("Bend off: its textures %s\n", (bend_gone ? "gone" : "KEPT"));
    CHECK(bend_gone);
    screen::shadow_rows = {};
    dlaa::screen_effects = false;
    state.depth.Reset();
    talesofarise::ue_screen_space_shadows::Release(device.Get());
    screen::internal::state.device.Reset();
    screen::internal::state.private_state.Reset();
  }

  // 13. The upscaler's reset and the rays' bounce under NRD through the module's own passes, a helper of the test's own
  // answering the bridge.
  begin_part(13);
  {
    auto& bridge = twattila::dlaa_bridge::bridge;
    auto& runtime = twattila::rt_scene::internal::runtime;
    auto& ray_state = rays::internal::state;
    static twattila::dlaa_bridge::Shared shared = {};
    shared.ready = twattila::dlaa_bridge::READY_UP;
    bridge.started = true;
    bridge.failed = false;
    bridge.shared = &shared;
    bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);  // never set: the helper never ends
    REQUIRE(bridge.request != nullptr && bridge.done != nullptr && bridge.process != nullptr);
    REQUIRE(SUCCEEDED(device.As(&bridge.device)));
    REQUIRE(SUCCEEDED(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
    std::atomic<bool> stop = false;
    std::thread helper([&] {
      while (!stop.load()) {
        if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
        shared.evaluated = 1u;
        shared.done_value = shared.value;  // no value of its own: every request waits for its answer
        SetEvent(bridge.done);
      }
    });
    constexpr UINT IN_AND_OUT = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    const auto shared_texture = [&](DXGI_FORMAT format) {
      twattila::dlaa_bridge::Texture made = {.texture = MakeTexture(WIDTH, HEIGHT, format, IN_AND_OUT)};
      made.srv = Srv(made.texture.Get());
      made.uav = Uav(made.texture.Get());
      return made;
    };

    // The set PrepareBridge finds: what one effect alone fills (PrepareOptions) belongs to it with ray tracing only.
    const auto set_ray_tracing = [&](bool on) {
      bridge.ray_tracing = on;
      bridge.options.bounce = on;
      bridge.options.light_mask = on;
      bridge.options.tint = on;
    };

    // a. The upscaler: its history starts again on the frame the camera jumped (Shared::reset), goes on after it.
    dlaa::sliders = {.method = 5.f};
    dlaa::rays = false;
    const auto aa = twattila::feature_settings::AaSettings(dlaa::sliders);
    bridge.width = WIDTH;
    bridge.height = HEIGHT;
    bridge.input_width = WIDTH;
    bridge.input_height = HEIGHT;
    bridge.guides = false;
    set_ray_tracing(false);
    bridge.reflections = false;
    bridge.fg_format = twattila::frame_generation::Format();
    bridge.fg_backend = aa.frame_backend;
    bridge.upscaler = twattila::anti_aliasing::UpscalerOf(aa.method);
    bridge.color = shared_texture(DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.depth = shared_texture(DXGI_FORMAT_R32_FLOAT);
    bridge.motion = shared_texture(DXGI_FORMAT_R16G16_FLOAT);
    bridge.output = shared_texture(DXGI_FORMAT_R16G16B16A16_FLOAT);
    const auto lut_input = shared_texture(DXGI_FORMAT_R16G16B16A16_FLOAT);
    const auto lut_target = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_RENDER_TARGET);
    const auto lut_rtv = Rtv(lut_target.Get());
    const auto next_frame = [&] { dlaa::internal::OnPresent(&test_queue, nullptr, nullptr, nullptr, 0, nullptr); };
    const auto reset_sent = [&](float metres) {
      next_frame();
      upload_moved(metres);
      state.depth = bridge.depth.srv;
      state.depth_size = {WIDTH, HEIGHT};
      state.depth_frame = state.frame;
      context->OMSetRenderTargets(1, lut_rtv.GetAddressOf(), nullptr);
      context->PSSetShaderResources(0, 1, lut_input.srv.GetAddressOf());
      shared.reset = 7u;
      dlaa::OnApplyLut(&mock_list);
      dlaa::OnApplyLutDrawn(&mock_list);
      ID3D11ShaderResourceView* no_view = nullptr;
      context->PSSetShaderResources(0, 1, &no_view);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      CHECK(state.evaluated_frame == state.frame);
      return shared.reset;
    };
    state.evaluated_frame = 0;  // no upscaled frame before the first
    const uint32_t first = reset_sent(0.f);
    const uint32_t still = reset_sent(0.f);
    const uint32_t jumped = reset_sent(60.f);
    const uint32_t after = reset_sent(60.1f);
    std::printf("the upscaler's reset: a 60 m jump %u; CONTROLS the first frame %u, a still camera %u, the frame after the jump %u\n", jumped, first, still,
                after);
    CHECK(jumped == 1u);
    CHECK(first == 1u && still == 0u && after == 0u);

    // Another encoding than the last frame's starts the upscaler's history again; the root is squared back.
    {
      dlaa::sliders.dlaa_preset = 2.f;
      reset_sent(60.1f);
      const auto result_red = [&](float answer) {
        const std::array<float, 4> value = {answer, answer, answer, 1.f};
        context->ClearUnorderedAccessViewFloat(bridge.output.uav.Get(), value.data());
        const uint32_t sent = reset_sent(60.1f);
        const double got = Half(ReadBack<std::array<uint16_t, 4>>(dlaa::internal::objects.result.Get(), WIDTH, HEIGHT)[0][0]);
        return std::pair<uint32_t, double>(sent, got);
      };
      const auto plain = result_red(.5f);
      dlaa::dlss_square_root = 1.f;
      const auto on = result_red(.5f);
      const auto on_next = result_red(.5f);
      dlaa::dlss_square_root = 0.f;
      const auto off = result_red(.5f);
      const auto negative = result_red(-.5f);
      std::printf("DLSS Square Root: the reset as the row goes on %u (want 1), the next frame %u (want 0), off again %u (want 1); an answer of 0.5 comes back as %.4f off, %.4f on "
                  "(want 0.50, 0.25); -0.5 as %.4f\n", on.first, on_next.first, off.first, plain.second, on.second, negative.second);
      CHECK(on.first == 1u && on_next.first == 0u && off.first == 1u);
      CHECK(std::abs(plain.second - .5) < 2e-3 && std::abs(on.second - .25) < 2e-3 && std::abs(off.second - .5) < 2e-3);
      dlaa::sliders = {.method = 5.f};
    }

    // The colour DLSS gets of a grey 0.25, and what the bridge says of it (RT_PATH_COLOR_SQUARE_ROOT for the paths).
    {
      constexpr std::array<float, 4> GREY = {.25f, .25f, .25f, 1.f};
      context->ClearUnorderedAccessViewFloat(lut_input.uav.Get(), GREY.data());
      struct Feed {
        const char* name;
        float method;
        float preset;  // the row's: K, M, L, NVIDIA's
        bool reconstruct;
        bool root_with_row;
      };
      constexpr std::array<Feed, 6> FEEDS = {{
          {"DLSS K", 5.f, 0.f, false, false},
          {"DLSS M", 5.f, 1.f, false, true},
          {"DLSS L", 5.f, 2.f, false, true},
          {"DLSS NVIDIA's (K at 100%)", 5.f, 3.f, false, false},
          {"Ray Reconstruction, L picked", 5.f, 2.f, true, false},
          {"FSR, L picked", 6.f, 2.f, false, false},
      }};
      for (const Feed& feed : FEEDS) {
        for (const float row : {0.f, 1.f}) {
          dlaa::sliders = {.method = feed.method, .dlaa_preset = feed.preset, .ray_reconstruction = (feed.reconstruct ? 1.f : 0.f), .reflection_distance_hint = 0.f};
          dlaa::dlss_square_root = row;
          dlaa::rays = feed.reconstruct;
          dlaa::guides = feed.reconstruct;
          bridge.guides = feed.reconstruct;
          bridge.options.glow_guide = feed.reconstruct;  // PrepareBridge asks it with Ray Reconstruction
          set_ray_tracing(feed.reconstruct);
          bridge.upscaler = twattila::anti_aliasing::UpscalerOf(twattila::feature_settings::AaSettings(dlaa::sliders).method);
          next_frame();
          if (feed.reconstruct) dlaa::NoteGuides();
          upload_moved(60.1f);
          state.depth = bridge.depth.srv;
          state.depth_size = {WIDTH, HEIGHT};
          state.depth_frame = state.frame;
          context->OMSetRenderTargets(1, lut_rtv.GetAddressOf(), nullptr);
          context->PSSetShaderResources(0, 1, lut_input.srv.GetAddressOf());
          dlaa::OnApplyLut(&mock_list);
          dlaa::OnApplyLutDrawn(&mock_list);
          ID3D11ShaderResourceView* no_view = nullptr;
          context->PSSetShaderResources(0, 1, &no_view);
          context->OMSetRenderTargets(0, nullptr, nullptr);
          CHECK(state.evaluated_frame == state.frame);
          const double got = Half(ReadBack<std::array<uint16_t, 4>>(bridge.color.texture.Get(), WIDTH, HEIGHT)[0][0]);
          const bool root = row != 0.f && feed.root_with_row;
          std::printf("%s, DLSS Square Root %s: grey 0.25 reaches it as %.4f (want %.2f), Ray Reconstruction asked %u, the bridge says root %d\n", feed.name,
                      (row != 0.f ? "on" : "off"), got, (root ? .5 : .25), shared.ray_reconstruction, bridge.color_square_root ? 1 : 0);
          CHECK(std::abs(got - (root ? .5 : .25)) < 2e-3);
          CHECK(bridge.color_square_root == root);
          CHECK((shared.ray_reconstruction != 0u) == feed.reconstruct);
        }
      }
      dlaa::sliders = {.method = 5.f};
      dlaa::dlss_square_root = 0.f;
      dlaa::rays = false;
      dlaa::guides = false;
      bridge.guides = false;
      bridge.options.glow_guide = false;
      set_ray_tracing(false);
      bridge.color_square_root = false;
      bridge.upscaler = twattila::anti_aliasing::UpscalerOf(aa.method);
    }

    // b. LightBounce at Full, a still camera, the light 1 and then 3: NRD's result as it is (one frame, the apply's own
    //    texel); CONTROL without NRD: the two frames' average, the apply's gather.
    dlaa::rays = true;
    set_ray_tracing(true);
    bridge.rt_light.texture = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_SHADER_RESOURCE);
    bridge.rt_bounce = shared_texture(DXGI_FORMAT_R16G16B16A16_FLOAT);
    twattila::rt_scene::internal::host.guides_written = [] { return false; };
    runtime.settings.light_bounce = true;
    runtime.traced_size = {WIDTH, HEIGHT};
    ray_state.settings = {};
    ray_state.settings.light_bounce = true;
    ray_state.settings.light_bounce_resolution = 0;
    rays::lighting_rows.light_bounce_strength = 1.f;
    // Every pixel's surface 10 m deep, where the camera drew it.
    const size_t pixels = static_cast<size_t>(WIDTH) * HEIGHT;
    std::vector<std::array<float, 4>> surfaces(pixels);
    const Matrix to_world = Inverse(Rows(CITY.data() + 32));
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const auto world = Apply(to_world, {((((x + .5) / WIDTH) * 2.) - 1.) * 10., (1. - (((y + .5) / HEIGHT) * 2.)) * 10., (CITY[26] * 10.) + CITY[27], 10.});
        surfaces[(static_cast<size_t>(y) * WIDTH) + x] = {static_cast<float>(world[0]), static_cast<float>(world[1]), static_cast<float>(world[2]), 10.f};
      }
    }
    bridge.rt_positions.srv =
        Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, surfaces.data(), WIDTH * 16).Get());
    const std::vector<uint32_t> flat_normals(pixels, (static_cast<uint32_t>(ToHalf(.5f)) << 16) | ToHalf(.5f));
    const std::vector<uint32_t> white(pixels, 0xFFFFFFFFu);
    const std::vector<uint32_t> plain(pixels, 0x00008080u);
    const std::vector<float> near_depth(pixels, .5f);
    const auto read_only = [&](DXGI_FORMAT format, const void* data) {
      return Srv(MakeTexture(WIDTH, HEIGHT, format, D3D11_BIND_SHADER_RESOURCE, data, WIDTH * 4).Get());
    };
    const std::array<ComPtr<ID3D11ShaderResourceView>, 3> gbuffer = {read_only(DXGI_FORMAT_R16G16_FLOAT, flat_normals.data()),
                                                                     read_only(DXGI_FORMAT_R8G8B8A8_UNORM, white.data()),
                                                                     read_only(DXGI_FORMAT_R8G8B8A8_UNORM, plain.data())};
    const auto linear_depth = read_only(DXGI_FORMAT_R32_FLOAT, near_depth.data());
    const auto lit = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const auto lit_rtv = Rtv(lit.Get());
    const auto& objects = ray_state.objects;
    REQUIRE(objects.bounce_apply);
    const auto bounce_frame = [&](float light) {
      next_frame();
      ++ray_state.frame;
      ++runtime.frame;
      runtime.traced_frame = runtime.frame;
      upload_moved(0.f);
      const std::array<float, 4> colour = {light, light, light, 0.f};
      context->ClearUnorderedAccessViewFloat(bridge.rt_bounce.uav.Get(), colour.data());
      constexpr std::array<float, 4> BLACK = {};
      context->ClearRenderTargetView(lit_rtv.Get(), BLACK.data());
      for (UINT slot = 0; slot < 3; ++slot) context->PSSetShaderResources(slot + 2, 1, gbuffer[slot].GetAddressOf());
      context->PSSetShaderResources(6, 1, linear_depth.GetAddressOf());
      context->OMSetRenderTargets(1, lit_rtv.GetAddressOf(), nullptr);
      rays::LightBounce(&mock_list);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      CHECK(ray_state.bounce.resolved_frame == ray_state.frame);
    };
    struct Resolved {
      double worst = 0.;        // the added light against `expected`, the most
      float own_texel = -1.f;   // the apply's settings.z
    };
    const auto two_frames = [&](bool nrd, double expected) {
      bridge.nrd_bounce = nrd;
      ray_state.bounce.resolved_frame = UINT64_MAX;
      bounce_frame(1.f);
      bounce_frame(3.f);
      Resolved result;
      // The base colour is white and the strength 1: the scene got the resolved light as it is.
      for (const auto& texel : ReadBack<std::array<uint16_t, 4>>(lit.Get(), WIDTH, HEIGHT)) {
        result.worst = std::max(result.worst, std::abs(Half(texel[0]) - expected));
      }
      D3D11_BUFFER_DESC desc = {};
      objects.bounce_constants->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Buffer> staging;
      REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf())));
      context->CopyResource(staging.Get(), objects.bounce_constants.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
      result.own_texel = static_cast<const float*>(mapped.pData)[6];
      context->Unmap(staging.Get(), 0);
      return result;
    };
    const Resolved denoised = two_frames(true, 3.);
    const Resolved averaged = two_frames(false, 2.);
    std::printf("LightBounce, the light 1 then 3: under NRD the second frame's alone within %.2e, its own texel %.0f; CONTROL without a denoiser the "
                "two frames' average within %.2e, own texel %.0f\n",
                denoised.worst, denoised.own_texel, averaged.worst, averaged.own_texel);
    CHECK(denoised.worst < 2e-3 && denoised.own_texel == 1.f);
    CHECK(averaged.worst < 5e-2 && averaged.own_texel == 0.f);

    stop.store(true);
    helper.join();
    CloseHandle(bridge.request);
    CloseHandle(bridge.done);
    CloseHandle(bridge.process);
    bridge.request = nullptr;
    bridge.done = nullptr;
    bridge.process = nullptr;
    bridge.shared = nullptr;
    bridge.started = false;
    bridge.width = 0;
    bridge.height = 0;
    bridge.input_width = 0;
    bridge.input_height = 0;
    bridge.nrd_bounce = false;
    bridge.ray_tracing = false;
    for (auto* texture : {&bridge.color, &bridge.depth, &bridge.motion, &bridge.output, &bridge.rt_light, &bridge.rt_bounce, &bridge.rt_positions}) {
      *texture = {};
    }
    bridge.fence.Reset();
    bridge.device.Reset();
    runtime.settings = {};
    ray_state.settings = {};
    rays::lighting_rows = {};
    // c. All off (the bridge's own set above is gone already): the upscaled picture, the scene's depth and the rays' bounce are
    //    let go at the next present; on, the picture stays.
    {
      state.depth = linear_depth;
      CHECK(dlaa::internal::objects.result && ray_state.bounce.size[0] != 0);
      next_frame();
      CHECK(dlaa::internal::objects.result && state.depth);
      dlaa::sliders.method = 0.f;
      dlaa::rays = false;
      dlaa::screen_effects = false;
      next_frame();
      rays::internal::OnPresent(nullptr, nullptr, nullptr, nullptr, 0, nullptr);
      const bool result_gone = !dlaa::internal::objects.result;
      const bool depth_gone = !state.depth;
      const bool rays_bounce_gone = ray_state.bounce.size[0] == 0 && !ray_state.bounce.traced.texture;
      std::printf("all off: the upscaled picture %s, the scene's depth %s, the rays' bounce %s\n", (result_gone ? "gone" : "KEPT"),
                  (depth_gone ? "gone" : "KEPT"), (rays_bounce_gone ? "gone" : "KEPT"));
      CHECK(result_gone);
      CHECK(depth_gone);
      CHECK(rays_bounce_gone);
      runtime.settings = {};
      ray_state.settings = {};
      ray_state.bounce = {};
    }
    state.depth.Reset();
    dlaa::rays = false;
  }

  // The full-screen draws below: the vertex outputs as the game's pixel shaders read them (SV_Position, TexCoord0, TexCoord1:
  // the pixel's ray).
  const auto vertex_shader = [&] {
    constexpr const char* SOURCE =
        "void main(uint id : SV_VertexID, out float4 position : SV_Position0, out float2 uv : TexCoord0, out float3 ray : TexCoord1) {"
        " uv = float2((id << 1) & 2, id & 2); position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); ray = float3(position.xy * .4, 1); }";
    ComPtr<ID3DBlob> blob;
    REQUIRE(SUCCEEDED(D3DCompile(SOURCE, std::strlen(SOURCE), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, blob.GetAddressOf(), nullptr)));
    ComPtr<ID3D11VertexShader> shader;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, shader.GetAddressOf())));
    return shader;
  }();
  const auto draw_over = [&](ID3D11PixelShader* shader, ID3D11RenderTargetView* target, UINT width, UINT height) {
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetInputLayout(nullptr);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(shader, nullptr, 0);
    context->RSSetState(nullptr);
    context->RSSetViewports(1, &viewport);
    context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    context->OMSetDepthStencilState(nullptr, 0);
    context->OMSetRenderTargets(1, &target, nullptr);
    context->Draw(3, 0);
    context->OMSetRenderTargets(0, nullptr, nullptr);
  };
  const auto constants_of = [&](const void* data, UINT bytes) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf())));
    return buffer;
  };
  using Colour = std::array<float, 4>;

  // 14. Bloom once: the portrait's chain, then the main view's, each five bloom00 draws with the last onto its own scene.
  begin_part(14);
  {
    namespace bloom = divinity2::bloom;
    constexpr UINT SIZE = 16;
    constexpr float ROW = .44f;
    constexpr float SCENE = .5f;
    const auto filled = [&](float value) {
      const std::vector<Colour> texels(static_cast<size_t>(SIZE) * SIZE, Colour{value, value, value, value});
      return MakeTexture(SIZE, SIZE, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, texels.data(), SIZE * 16);
    };
    ComPtr<ID3D11PixelShader> shader;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(__0xB2119AB1.data(), __0xB2119AB1.size(), nullptr, shader.GetAddressOf())));
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
    constexpr std::array<float, 4> AMOUNT = {1.f, 0.f, 0.f, 0.f};
    const auto amount = constants_of(AMOUNT.data(), sizeof(AMOUNT));
    PerView view = CITY;
    view[54] = SIZE;
    view[55] = SIZE;
    const auto per_view = constants_of(view.data(), sizeof(view));
    context->PSSetConstantBuffers(0, 1, amount.GetAddressOf());
    context->PSSetConstantBuffers(12, 1, per_view.GetAddressOf());
    context->PSSetSamplers(0, 1, sampler.GetAddressOf());
    ID3D11ShaderResourceView* no_views[2] = {};
    // A chain from `start`: its glow 1 through four empty levels and onto `last`; how many draws took the row, the scene after.
    const auto chain = [&](ID3D11Texture2D* start, ID3D11Texture2D* last, bool every_pass) {
      context->PSSetShaderResources(0, 1, Srv(start).GetAddressOf());
      bloom::KeepScene(&mock_list);
      ComPtr<ID3D11Texture2D> glow = filled(1.f);
      int taken = 0;
      for (int pass = 0; pass < 5; ++pass) {
        const auto base = Srv(pass == 4 ? last : filled(0.f).Get());
        const auto below = Srv(glow.Get());
        context->PSSetShaderResources(0, 1, base.GetAddressOf());
        context->PSSetShaderResources(1, 1, below.GetAddressOf());
        const bool onto_scene = bloom::OntoScene(&mock_list);
        taken += onto_scene ? 1 : 0;
        ShaderInjectData injection = {};
        injection.bloom = ROW;
        injection.bloom_onto_scene = (onto_scene || every_pass) ? 1.f : 0.f;
        // A constant buffer is whole registers.
        std::array<std::byte, (sizeof(ShaderInjectData) + 15) / 16 * 16> registers = {};
        std::memcpy(registers.data(), &injection, sizeof(injection));
        const auto injected = constants_of(registers.data(), sizeof(registers));
        context->PSSetConstantBuffers(10, 1, injected.GetAddressOf());
        glow = filled(0.f);
        draw_over(shader.Get(), Rtv(glow.Get()).Get(), SIZE, SIZE);
        context->PSSetShaderResources(0, 2, no_views);
      }
      return std::pair{taken, ReadBack<Colour>(glow.Get(), SIZE, SIZE)[0][0]};
    };
    const auto portrait_scene = filled(SCENE);
    const auto main_scene = filled(SCENE);
    const auto portrait = chain(portrait_scene.Get(), portrait_scene.Get(), false);
    const auto main_view = chain(main_scene.Get(), main_scene.Get(), false);
    const auto stranger = chain(main_scene.Get(), portrait_scene.Get(), false);
    const auto every = chain(main_scene.Get(), main_scene.Get(), true);
    std::printf("Bloom %.2f on a glow of 1 over %.1f: %.4f, %d of 5 draws took it (the portrait's chain %.4f, %d); CONTROLS onto another chain's scene %d, "
                "in every pass %.4f\n",
                ROW, SCENE, main_view.second, main_view.first, portrait.second, portrait.first, stranger.first, every.second);
    CHECK(main_view.first == 1 && portrait.first == 1 && stranger.first == 0);
    CHECK(std::abs(main_view.second - (SCENE + ROW)) < 1e-5f && std::abs(portrait.second - (SCENE + ROW)) < 1e-5f);
    CHECK(std::abs(every.second - (SCENE + ROW)) > .1f);
  }

  // 15. Fog: the numbers the row changes in the game's upload, through the game's own DeferredFog and a particle's vertex
  // shader (it hands its pixel shader the two shares), against 1 - strength x (1 - the game's term).
  begin_part(15);
  {
    namespace fog = divinity2::fog;
    constexpr UINT FOG_WIDTH = 960;
    constexpr UINT FOG_HEIGHT = 540;
    constexpr double START = 20.;
    constexpr double END = 120.;
    constexpr double HEIGHT_START = 5.;
    constexpr double HEIGHT_END = 60.;
    constexpr double BASE = 9.;
    constexpr double RANGE = 12.;
    constexpr std::array<double, 3> DISTANCE_COLOUR = {.2, .3, .5};
    constexpr std::array<double, 3> HEIGHT_COLOUR = {.6, .5, .4};
    constexpr std::array<double, 3> SCENE = {1., 2., .5};
    using PerFrame = std::array<float, 36>;
    const PerFrame game = [&] {
      PerFrame values = {};
      for (int channel = 0; channel < 3; ++channel) {
        values[16 + (channel * 4)] = static_cast<float>(DISTANCE_COLOUR[channel]);
        values[17 + (channel * 4)] = static_cast<float>(HEIGHT_COLOUR[channel]);
      }
      values[18] = static_cast<float>(START);
      values[22] = static_cast<float>(END);
      values[26] = static_cast<float>(BASE);
      values[19] = static_cast<float>(HEIGHT_START);
      values[23] = static_cast<float>(HEIGHT_END);
      values[27] = static_cast<float>(RANGE);
      values[28] = 123.f;  // the clock
      values[32] = static_cast<float>(1. / (END - START));
      values[33] = static_cast<float>(END / (END - START));
      values[34] = static_cast<float>(1. / (HEIGHT_END - HEIGHT_START));
      values[35] = static_cast<float>(HEIGHT_END / (HEIGHT_END - HEIGHT_START));
      return values;
    }();
    // The two shares left (1: no fog) at a distance and a height, the row at `strength`: {height fog, distance fog}.
    const auto shares = [&](double distance, double height, double strength) {
      const auto scaled = [&](double term) { return 1. - (strength * (1. - term)); };
      const double distance_share = std::clamp(scaled((END - distance) / (END - START)), 0., 1.);
      const double near_share = std::clamp(scaled((HEIGHT_END - distance) / (HEIGHT_END - HEIGHT_START)), 0., 1.);
      return std::array<double, 2>{std::min(1., std::max(near_share, scaled((height - BASE) / RANGE))), distance_share};
    };
    const auto per_frame = MakeBuffer(sizeof(PerFrame), D3D11_USAGE_DYNAMIC);
    const auto stranger = MakeBuffer(sizeof(PerFrame), D3D11_USAGE_DYNAMIC);
    context->PSSetConstantBuffers(13, 1, per_frame.GetAddressOf());
    const auto upload = [&](ID3D11Buffer* buffer, float strength) {
      fog::strength = strength;
      PerFrame values = game;
      void* data = values.data();
      const reshade::api::resource resource = {reinterpret_cast<uint64_t>(buffer)};
      fog::internal::OnMapBufferRegion(&mock_device, resource, 0, UINT64_MAX, reshade::api::map_access::write_discard, &data);
      fog::internal::OnUnmapBufferRegion(&mock_device, resource);
      return values;
    };
    const bool before_the_fog = upload(per_frame.Get(), .5f) == game;
    fog::KeepPerFrame(&mock_list);
    const bool other_buffer = upload(stranger.Get(), .5f) == game;
    const bool at_one = upload(per_frame.Get(), 1.f) == game;
    const PerFrame half = upload(per_frame.Get(), .5f);
    bool rest_kept = true;
    for (const size_t index : {16, 17, 18, 19, 20, 21, 24, 25, 28}) rest_kept = rest_kept && half[index] == game[index];

    // DeferredFog: every pixel its own distance.
    const auto fog_code = game_code("0xBEB56048.ps_5_0.cso", 0xBEB56048);
    ComPtr<ID3D11PixelShader> deferred_fog;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(fog_code.data(), fog_code.size(), nullptr, deferred_fog.GetAddressOf())));
    constexpr size_t FOG_PIXELS = static_cast<size_t>(FOG_WIDTH) * FOG_HEIGHT;
    std::vector<float> depths(FOG_PIXELS);
    for (size_t at = 0; at < FOG_PIXELS; ++at) depths[at] = static_cast<float>((at * 7919) % 16001) * .01f;
    const std::vector<Colour> lit(FOG_PIXELS, Colour{static_cast<float>(SCENE[0]), static_cast<float>(SCENE[1]), static_cast<float>(SCENE[2]), .25f});
    const auto depth_view = Srv(MakeTexture(FOG_WIDTH, FOG_HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depths.data(), FOG_WIDTH * 4).Get());
    const auto lit_view = Srv(MakeTexture(FOG_WIDTH, FOG_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE, lit.data(), FOG_WIDTH * 16).Get());
    const auto fogged = MakeTexture(FOG_WIDTH, FOG_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto fogged_rtv = Rtv(fogged.Get());
    const auto per_view = constants_of(CITY.data(), sizeof(CITY));
    const auto deferred_worst = [&](const PerFrame& values, double strength) {
      const auto constants = constants_of(values.data(), sizeof(values));
      context->PSSetConstantBuffers(13, 1, constants.GetAddressOf());
      context->PSSetConstantBuffers(12, 1, per_view.GetAddressOf());
      context->PSSetShaderResources(0, 1, depth_view.GetAddressOf());
      context->PSSetShaderResources(1, 1, lit_view.GetAddressOf());
      draw_over(deferred_fog.Get(), fogged_rtv.Get(), FOG_WIDTH, FOG_HEIGHT);
      const auto drawn = ReadBack<Colour>(fogged.Get(), FOG_WIDTH, FOG_HEIGHT);
      double worst = 0.;
      for (UINT y = 0; y < FOG_HEIGHT; ++y) {
        for (UINT x = 0; x < FOG_WIDTH; ++x) {
          const size_t at = (static_cast<size_t>(y) * FOG_WIDTH) + x;
          const double ray_x = ((((x + .5) / FOG_WIDTH) * 2.) - 1.) * .4;
          const double ray_y = (1. - (((y + .5) / FOG_HEIGHT) * 2.)) * .4;
          const auto [height_share, distance_share] =
              shares(std::sqrt((ray_x * ray_x) + (ray_y * ray_y) + 1.) * depths[at], (ray_y * depths[at]) + CITY[49], strength);
          for (int channel = 0; channel < 3; ++channel) {
            const double after_height = std::lerp(HEIGHT_COLOUR[channel], SCENE[channel], height_share);
            worst = std::max(worst, std::abs(drawn[at][channel] - std::lerp(DISTANCE_COLOUR[channel], after_height, distance_share)));
          }
        }
      }
      return worst;
    };

    // The particles' vertex shader (RS3_FX_PBR_Particles_EmissiveFX_01, 28 draws in the city's frame), its shares streamed out.
    const auto particle_code = game_code("0xD25E3352.vs_4_0.cso", 0xD25E3352);
    ComPtr<ID3D11VertexShader> particle;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(particle_code.data(), particle_code.size(), nullptr, particle.GetAddressOf())));
    constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 3> ELEMENTS = {{{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                                   {"COLOR", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                                   {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}}};
    ComPtr<ID3D11InputLayout> layout;
    REQUIRE(SUCCEEDED(device->CreateInputLayout(ELEMENTS.data(), static_cast<UINT>(ELEMENTS.size()), particle_code.data(), particle_code.size(), layout.GetAddressOf())));
    constexpr std::array<D3D11_SO_DECLARATION_ENTRY, 2> OUTPUTS = {{{0, "TEXCOORD", 2, 0, 1, 0}, {0, "TEXCOORD", 3, 0, 1, 0}}};
    constexpr UINT OUTPUT_STRIDE = 8;
    ComPtr<ID3D11GeometryShader> stream;
    REQUIRE(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(particle_code.data(), particle_code.size(), OUTPUTS.data(), static_cast<UINT>(OUTPUTS.size()),
                                                                   &OUTPUT_STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, stream.GetAddressOf())));
    constexpr UINT VERTICES = 4096;
    std::vector<std::array<float, 3>> positions(VERTICES);
    for (UINT index = 0; index < VERTICES; ++index) {
      positions[index] = {CITY[48] + (static_cast<float>((index * 37) % 2003) * .07f), static_cast<float>((index * 101) % 397) * .1f,
                          CITY[50] + (static_cast<float>((index * 59) % 1009) * .02f)};
    }
    const D3D11_BUFFER_DESC vertex_desc = {.ByteWidth = VERTICES * 12, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    const D3D11_SUBRESOURCE_DATA vertex_data = {.pSysMem = positions.data()};
    ComPtr<ID3D11Buffer> vertices;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&vertex_desc, &vertex_data, vertices.GetAddressOf())));
    D3D11_BUFFER_DESC stream_desc = {.ByteWidth = VERTICES * OUTPUT_STRIDE, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
    ComPtr<ID3D11Buffer> streamed;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&stream_desc, nullptr, streamed.GetAddressOf())));
    stream_desc.Usage = D3D11_USAGE_STAGING;
    stream_desc.BindFlags = 0;
    stream_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> stream_staging;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&stream_desc, nullptr, stream_staging.GetAddressOf())));
    constexpr std::array<float, 16> IDENTITY = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
    const auto world_matrix = constants_of(IDENTITY.data(), sizeof(IDENTITY));
    const auto particle_worst = [&](const PerFrame& values, double strength) {
      const auto constants = constants_of(values.data(), sizeof(values));
      constexpr UINT STRIDE = 12;
      constexpr UINT OFFSET = 0;
      context->IASetInputLayout(layout.Get());
      context->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
      context->VSSetShader(particle.Get(), nullptr, 0);
      context->VSSetConstantBuffers(0, 1, world_matrix.GetAddressOf());
      context->VSSetConstantBuffers(12, 1, per_view.GetAddressOf());
      context->VSSetConstantBuffers(13, 1, constants.GetAddressOf());
      context->GSSetShader(stream.Get(), nullptr, 0);
      context->PSSetShader(nullptr, nullptr, 0);
      context->SOSetTargets(1, streamed.GetAddressOf(), &OFFSET);
      context->Draw(VERTICES, 0);
      context->SOSetTargets(0, nullptr, nullptr);
      context->GSSetShader(nullptr, nullptr, 0);
      context->IASetInputLayout(nullptr);
      context->CopyResource(stream_staging.Get(), streamed.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      REQUIRE(SUCCEEDED(context->Map(stream_staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
      const auto* out = static_cast<const std::array<float, 2>*>(mapped.pData);
      double worst = 0.;
      for (UINT index = 0; index < VERTICES; ++index) {
        double squared = 0.;
        for (int axis = 0; axis < 3; ++axis) squared += std::pow(static_cast<double>(CITY[48 + axis]) - positions[index][axis], 2.);
        const auto expected = shares(std::sqrt(squared), positions[index][1], strength);
        worst = std::max({worst, std::abs(out[index][0] - expected[0]), std::abs(out[index][1] - expected[1])});
      }
      context->Unmap(stream_staging.Get(), 0);
      return worst;
    };

    double deferred = 0.;
    double particles = 0.;
    for (const float strength : {0.f, .5f, 1.f, 2.f}) {
      const PerFrame values = upload(per_frame.Get(), strength);
      deferred = std::max(deferred, deferred_worst(values, strength));
      particles = std::max(particles, particle_worst(values, strength));
    }
    const double deferred_game = deferred_worst(game, .5);
    const double particles_game = particle_worst(game, .5);
    fog::internal::OnDestroyDevice(&mock_device);
    const bool device_gone = upload(per_frame.Get(), .5f) == game;
    fog::strength = 1.f;
    std::printf("Fog at 0, 0.5, 1 and 2: DeferredFog within %.2e, a particle's shares within %.2e; CONTROLS the game's numbers at 0.5 %.3f and %.3f off; the "
                "upload left alone at 1 (%d), before the first fog draw (%d), another buffer's (%d), after the device went (%d)\n",
                deferred, particles, deferred_game, particles_game, at_one, before_the_fog, other_buffer, device_gone);
    CHECK(deferred < 1e-3 && particles < 1e-3);
    CHECK(deferred_game > .1 && particles_game > .1);
    CHECK(at_one && before_the_fog && other_buffer && device_gone && rest_kept && half != game);
  }

  // 16. In-game Shadows or SSAO off.
  begin_part(16);
  {
    namespace switches = divinity::game_switches;
    auto& runtime = twattila::rt_scene::internal::runtime;
    auto& bridge = twattila::dlaa_bridge::bridge;
    auto& ray_state = rays::internal::state;
    const size_t pixels = static_cast<size_t>(WIDTH) * HEIGHT;
    dlaa::rays = true;
    dlaa::guides = false;
    rays::sliders.sun_shadows = 1.f;
    rays::sliders.ambient_occlusion = 1.f;
    state.display = {WIDTH, HEIGHT};
    state.depth_size = {WIDTH, HEIGHT};
    bridge.width = WIDTH;
    bridge.height = HEIGHT;
    bridge.input_width = WIDTH;
    bridge.input_height = HEIGHT;
    REQUIRE(rays::internal::MakeObjects(device.Get()));
    std::vector<uint8_t> sun(pixels);
    std::vector<uint8_t> open(pixels);
    for (size_t at = 0; at < pixels; ++at) {
      sun[at] = static_cast<uint8_t>((at * 37) % 256);
      open[at] = static_cast<uint8_t>(64 + ((at * 11) % 192));
    }
    bridge.rt_visibility.srv = Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, sun.data(), WIDTH).Get());
    bridge.rt_ambient.srv = Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_SHADER_RESOURCE, open.data(), WIDTH).Get());
    // The game's lighting pass on a random G-buffer (no lamps: its cluster lists unbound), added onto the sky's light.
    const auto lighting_code = game_code("0xA6E6A660.ps_5_0.cso", 0xA6E6A660);
    ComPtr<ID3D11PixelShader> lighting;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(lighting_code.data(), lighting_code.size(), nullptr, lighting.GetAddressOf())));
    const char* vertex_source =
        "struct V { float4 position : SV_Position0; float2 uv : TexCoord0; float3 ray : TexCoord1; };\n"
        "V main(uint id : SV_VertexID) { V v; v.uv = float2((id << 1) & 2, id & 2);\n"
        "  v.position = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1); v.ray = float3(v.uv - .5f, 1.f); return v; }\n";
    ComPtr<ID3DBlob> vertex_blob;
    REQUIRE(SUCCEEDED(D3DCompile(vertex_source, std::strlen(vertex_source), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, vertex_blob.GetAddressOf(), nullptr)));
    ComPtr<ID3D11VertexShader> vertex;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_blob->GetBufferPointer(), vertex_blob->GetBufferSize(), nullptr, vertex.GetAddressOf())));
    uint32_t random_state = 12345u;
    const auto random = [&] {
      random_state = (random_state * 1664525u) + 1013904223u;
      return static_cast<float>(random_state >> 8) / 16777216.f;
    };
    // t1-t7: GBuffer0-4, LinearDepth, the IBL specular (none: the reflections' part is another test's).
    std::array<ComPtr<ID3D11ShaderResourceView>, 6> surfaces;
    for (size_t index = 0; index < surfaces.size(); ++index) {
      std::vector<std::array<uint8_t, 4>> texels(pixels);
      for (auto& texel : texels) texel = {static_cast<uint8_t>(random() * 255.f), static_cast<uint8_t>(random() * 255.f), static_cast<uint8_t>(random() * 255.f), 0};
      if (index == 5) {
        for (auto& texel : texels) texel[0] = std::min<uint8_t>(texel[0], 250);  // the distance: 255 is the sky
      }
      surfaces[index] = Srv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, texels.data(), WIDTH * 4).Get());
    }
    constexpr float one = 1.f;
    const auto exposure = Srv(MakeTexture(1, 1, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, &one, 4).Get());
    const auto constants_of = [&](const auto& values) {
      const auto buffer = MakeBuffer(sizeof(values), D3D11_USAGE_DEFAULT);
      context->UpdateSubresource(buffer.Get(), 0, nullptr, values.data(), 0, 0);
      return buffer;
    };
    PerView view = CITY;
    view[54] = static_cast<float>(WIDTH);
    view[55] = static_cast<float>(HEIGHT);
    const auto per_view = constants_of(view);
    // PerFrame: toward the sun in c0-c2's x, the sun's colour in their z and w.
    std::array<float, 36> frame_values = {};
    const std::array<float, 3> toward = {-.4f, .8f, -.45f};
    for (size_t axis = 0; axis < 3; ++axis) {
      frame_values[axis * 4] = toward[axis];
      frame_values[(axis * 4) + 2] = frame_values[(axis * 4) + 3] = 1.f;
    }
    const auto per_frame = constants_of(frame_values);
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf())));
    using Texel = std::array<float, 4>;
    const auto scene = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
    const auto scene_target = Rtv(scene.Get());
    constexpr float SKY = .25f;
    bool put_back = true;
    // The pass as the game draws it: shaderProperties (c2) `properties`, t8 and t9 as given, the sky's light in its target;
    // `hooked` with the add-on's callbacks around it.
    const auto draw = [&](const std::array<float, 4>& properties, float sky, ID3D11ShaderResourceView* occlusion, ID3D11ShaderResourceView* shadow, bool hooked) {
      std::array<float, 24> values = {};
      std::ranges::copy(properties, values.begin() + 8);
      values[12] = values[17] = values[22] = 1.f;  // invViewMatrix
      const auto globals = constants_of(values);
      const std::array<ID3D11ShaderResourceView*, 10> views = {exposure.Get(), surfaces[0].Get(), surfaces[1].Get(), surfaces[2].Get(), surfaces[3].Get(),
                                                               surfaces[4].Get(), surfaces[5].Get(), nullptr, occlusion, shadow};
      const std::array<float, 4> clear = {sky, sky, sky, 0.f};
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
      context->ClearState();
      context->ClearRenderTargetView(scene_target.Get(), clear.data());
      context->OMSetRenderTargets(1, scene_target.GetAddressOf(), nullptr);
      context->OMSetBlendState(ray_state.objects.add.Get(), nullptr, 0xFFFFFFFF);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex.Get(), nullptr, 0);
      context->PSSetShader(lighting.Get(), nullptr, 0);
      context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      context->PSSetConstantBuffers(0, 1, globals.GetAddressOf());
      context->PSSetConstantBuffers(12, 1, per_view.GetAddressOf());
      context->PSSetConstantBuffers(13, 1, per_frame.GetAddressOf());
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->RSSetViewports(1, &viewport);
      if (hooked) rays::OnLighting(&mock_list);
      context->Draw(3, 0);
      if (hooked) {
        rays::OnLightingDrawn(&mock_list);
        ComPtr<ID3D11Buffer> bound_constants;
        std::array<ComPtr<ID3D11ShaderResourceView>, 2> bound;
        context->PSGetConstantBuffers(0, 1, bound_constants.GetAddressOf());
        context->PSGetShaderResources(8, 1, bound[0].GetAddressOf());
        context->PSGetShaderResources(9, 1, bound[1].GetAddressOf());
        put_back = put_back && bound_constants == globals && bound[0].Get() == occlusion && bound[1].Get() == shadow;
      }
      context->ClearState();
      return ReadBack<Texel>(scene.Get(), WIDTH, HEIGHT);
    };
    const auto next_frame = [&](bool rows) {
      ray_state.settings = {.sun_shadows = rows, .ambient_occlusion = rows};
      ++ray_state.frame;
      ++runtime.frame;
      runtime.traced_frame = runtime.frame;
    };
    // The largest of |a - (b + sky x AO)|; `sky` 0: of |a - b|.
    const auto largest = [&](const std::vector<Texel>& a, const std::vector<Texel>& b, float sky) {
      float worst = 0.f;
      for (size_t at = 0; at < pixels; ++at) {
        for (size_t channel = 0; channel < 3; ++channel) {
          const float difference = std::abs(a[at][channel] - b[at][channel] - (sky * static_cast<float>(open[at]) / 255.f));
          if (std::isnan(difference)) return difference;
          // The driver's versions of one shader round a little apart: 4e-6 of the light is allowed.
          worst = std::max(worst, difference - (4e-6f * std::abs(b[at][channel])));
        }
      }
      return worst;
    };
    const auto settings_file = std::filesystem::path(argv[0]).parent_path() / "graphicSettings_test.lsx";
    // In-game Shadows and SSAO both `value`.
    const auto shadows_in_file = [&](int value) {
      {
        std::ofstream file(settings_file, std::ios::binary);
        for (const char* key : {"SSAOEnabled", "ShadowsEnabled"}) {
          file << "<attribute id=\"MapKey\" value=\"" << key << "\" type=\"22\" />\r\n<attribute id=\"Type\" value=\"0\" type=\"5\" />\r\n<attribute id=\"Value\" value=\""
               << value << "\" type=\"4\" />\r\n";
        }
      }
      switches::state.file = settings_file;
      switches::state.written = {};
      switches::state.checked = 0;
    };
    constexpr float BAR = 1e-3f;
    auto* rays_open = bridge.rt_ambient.srv.Get();
    auto* rays_sun = bridge.rt_visibility.srv.Get();
    shadows_in_file(0);
    // a. Both off, PPApplyAO not drawn: the rays' sun and AO in the lights' part, the AO on the sky's light too.
    const auto expected = draw({1.f, .5f, .7f, 1.f}, 0.f, rays_open, rays_sun, false);
    const auto without = draw({0.f, .5f, .7f, 0.f}, SKY, nullptr, nullptr, false);
    next_frame(true);
    const float both = largest(draw({0.f, .5f, .7f, 0.f}, SKY, nullptr, nullptr, true), expected, SKY);
    const float both_today = largest(without, expected, SKY);
    // b. PPApplyAO drawn by the game: the sky's light is left to it.
    next_frame(true);
    context->OMSetRenderTargets(1, scene_target.GetAddressOf(), nullptr);
    rays::NoteAppliedAo(&mock_list);
    const float applied = largest(draw({0.f, .5f, .7f, 0.f}, 0.f, nullptr, nullptr, true), expected, 0.f);
    next_frame(true);
    context->OMSetRenderTargets(1, scene_target.GetAddressOf(), nullptr);
    rays::NoteAppliedAo(&mock_list);
    const float applied_twice = largest(draw({0.f, .5f, .7f, 0.f}, SKY, nullptr, nullptr, true), expected, SKY);
    // c. Shadows off alone (the AO's blur drawn): the AO at t8 stays the game's, its sky's light too.
    next_frame(true);
    {
      const auto blur_target = Rtv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_RENDER_TARGET).Get());
      context->PSSetShaderResources(0, 1, surfaces[0].GetAddressOf());
      context->OMSetRenderTargets(1, blur_target.GetAddressOf(), nullptr);
      REQUIRE(rays::ReplaceAmbientBlur(&mock_list));
    }
    const float shadows_alone = largest(draw({1.f, .5f, .7f, 0.f}, 0.f, rays_open, nullptr, true), expected, 0.f);
    // d. SSAO off alone (the sun's mask drawn): t9 stays the game's.
    next_frame(true);
    {
      const auto mask_target = Rtv(MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, D3D11_BIND_RENDER_TARGET).Get());
      context->OMSetRenderTargets(1, mask_target.GetAddressOf(), nullptr);
      REQUIRE(rays::ReplaceSunMask(&mock_list));
    }
    const float occlusion_alone = largest(draw({0.f, .5f, .7f, 1.f}, SKY, nullptr, rays_sun, true), expected, SKY);
    // e. The rays' rows off; a level without sun shadows and AO of its own (both on in the file, no mask and no blur).
    next_frame(false);
    const float rows_off = largest(draw({0.f, .5f, .7f, 0.f}, SKY, nullptr, nullptr, true), without, 0.f);
    shadows_in_file(1);
    next_frame(true);
    const float no_sun_shadow = largest(draw({0.f, .5f, .7f, 0.f}, SKY, nullptr, nullptr, true), without, 0.f);
    std::printf("in-game Shadows and SSAO off: the light against the rays' sun and AO %.2g (CONTROL without the fix %.3f); PPApplyAO drawn: the lights' part %.2g "
                "(CONTROL the sky's light left alone %.3f); Shadows off alone %.2g; SSAO off alone %.2g; the rows off %.2g and a level without sun "
                "shadows and AO %.2g off the game's light; the game's b0, t8, t9 bound again %d\n",
                both, both_today, applied, applied_twice, shadows_alone, occlusion_alone, rows_off, no_sun_shadow, put_back);
    CHECK(both < BAR && both_today > .1f);
    CHECK(applied < BAR && applied_twice > .1f);
    CHECK(shadows_alone < BAR && occlusion_alone < BAR);
    CHECK(rows_off < BAR && no_sun_shadow < BAR);
    CHECK(put_back);
    // A PPApplyAO of another size (the portrait's) does not count; the settings file is read again when written.
    {
      shadows_in_file(0);
      next_frame(true);
      const auto portrait_target = Rtv(MakeTexture(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET).Get());
      context->OMSetRenderTargets(1, portrait_target.GetAddressOf(), nullptr);
      rays::NoteAppliedAo(&mock_list);
      const float portrait = largest(draw({0.f, .5f, .7f, 0.f}, SKY, nullptr, nullptr, true), expected, SKY);
      shadows_in_file(1);
      const bool on = !switches::ShadowsOff(L"x");
      std::ofstream(settings_file, std::ios::binary) << "<attribute id=\"MapKey\" value=\"ShadowsEnabled\" type=\"22\" />\r\n<attribute id=\"Value\" value=\"0\" type=\"4\" />\r\n";
      // Both writes can fall into one tick of the file system's clock; the game's Apply comes later than the last look.
      std::filesystem::last_write_time(settings_file, switches::state.written + std::chrono::seconds(1));
      const bool soon = !switches::ShadowsOff(L"x");
      Sleep(1100);
      const bool later = switches::ShadowsOff(L"x");
      std::printf("the portrait's PPApplyAO first: %.2g off; the file: on %d, within the second %d, read again %d\n", portrait, on, soon,
                  later);
      CHECK(portrait < BAR);
      CHECK(on && soon && later);
    }
    std::error_code error;
    std::filesystem::remove(settings_file, error);
    bridge.rt_visibility.srv.Reset();
    bridge.rt_ambient.srv.Reset();
    dlaa::rays = false;
  }

  // 17. The outline mask of a hovered object under an upscaler.
  begin_part(17);
  {
    dlaa::sliders.method = 5.f;
    state.display = {WIDTH, HEIGHT};
    struct Vertex {
      std::array<float, 3> position;
      std::array<float, 2> uv;
    };
    // Planes in the view's space (metres, x right, y up, z ahead), turned about their middle: a sloped body, an arm 1 m
    // before it across its left edge and past its top, and a wall nearer than both over the body's right part (not
    // hovered: in the scene's depth alone).
    std::vector<Vertex> vertices;
    const auto plane = [&](const std::array<float, 3>& middle, const std::array<float, 2>& half, const std::array<float, 2>& slope, float degrees) {
      const float turn = degrees * 3.14159265f / 180.f;
      for (const auto& [x, y] : std::initializer_list<std::array<float, 2>>{{-1, -1}, {-1, 1}, {1, -1}, {1, -1}, {-1, 1}, {1, 1}}) {
        const float across = (std::cos(turn) * x * half[0]) - (std::sin(turn) * y * half[1]);
        const float up = (std::sin(turn) * x * half[0]) + (std::cos(turn) * y * half[1]);
        vertices.push_back({.position = {middle[0] + across, middle[1] + up, middle[2] + (slope[0] * across) + (slope[1] * up)}, .uv = {.5f, .5f}});
      }
    };
    plane({0.f, 0.f, 12.f}, {2.f, 2.5f}, {.3f, .2f}, 10.f);
    plane({-1.2f, .8f, 10.5f}, {.3f, 2.6f}, {.05f, -.05f}, 17.f);
    plane({1.1f, 0.f, 5.f}, {.5f, 2.f}, {0.f, 0.f}, 5.f);
    constexpr UINT OBJECT_VERTICES = 12;
    constexpr UINT SCENE_VERTICES = 18;

    const D3D11_BUFFER_DESC vertex_desc = {.ByteWidth = static_cast<UINT>(vertices.size() * sizeof(Vertex)), .Usage = D3D11_USAGE_IMMUTABLE,
                                           .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    const D3D11_SUBRESOURCE_DATA vertex_data = {.pSysMem = vertices.data()};
    ComPtr<ID3D11Buffer> vertex_buffer;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&vertex_desc, &vertex_data, vertex_buffer.GetAddressOf())));
    // The game's own vertex shader (its depth pass' positions are the same arithmetic, or its EQUAL test would not hold).
    const auto vertex_code = game_code("0xEE073E36.vs_4_0.cso", 0xEE073E36);
    ComPtr<ID3D11VertexShader> game_vertex;
    REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code.data(), vertex_code.size(), nullptr, game_vertex.GetAddressOf())));
    constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 2> ELEMENTS = {{
        {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32B32_FLOAT, .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA},
        {.SemanticName = "TEXCOORD", .Format = DXGI_FORMAT_R32G32_FLOAT, .AlignedByteOffset = 12, .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA},
    }};
    ComPtr<ID3D11InputLayout> layout;
    REQUIRE(SUCCEEDED(device->CreateInputLayout(ELEMENTS.data(), 2, vertex_code.data(), vertex_code.size(), layout.GetAddressOf())));
    const auto mask_code = game_code("0xA26714D6.ps_5_0.cso", 0xA26714D6);
    ComPtr<ID3D11PixelShader> game_mask;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(mask_code.data(), mask_code.size(), nullptr, game_mask.GetAddressOf())));
    ComPtr<ID3D11PixelShader> our_mask;
    REQUIRE(SUCCEEDED(device->CreatePixelShader(__0xA26714D6.data(), __0xA26714D6.size(), nullptr, our_mask.GetAddressOf())));
    ComPtr<ID3D11PixelShader> linear_depth_shader;
    {
      constexpr const char* SOURCE = "float main(float4 position : SV_Position0, float2 uv : TEXCOORD0, float view_z : TEXCOORD1) : SV_Target0 { return view_z / 100; }";
      ComPtr<ID3DBlob> blob;
      REQUIRE(SUCCEEDED(D3DCompile(SOURCE, std::strlen(SOURCE), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, blob.GetAddressOf(), nullptr)));
      REQUIRE(SUCCEEDED(device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, linear_depth_shader.GetAddressOf())));
    }

    const auto device_depth = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL);
    ComPtr<ID3D11DepthStencilView> depth_view;
    REQUIRE(SUCCEEDED(device->CreateDepthStencilView(device_depth.Get(), nullptr, depth_view.GetAddressOf())));
    const auto linear_depth = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    const auto linear_depth_target = Rtv(linear_depth.Get());
    const auto linear_depth_view = Srv(linear_depth.Get());
    const auto mask = MakeTexture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
    const auto mask_target = Rtv(mask.Get());
    constexpr uint32_t WHITE = 0xFFFFFFFFu;
    const auto white_view = Srv(MakeTexture(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, &WHITE, 4).Get());
    const auto depth_state = [&](bool enabled, D3D11_DEPTH_WRITE_MASK write, D3D11_COMPARISON_FUNC function) {
      const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = enabled, .DepthWriteMask = write, .DepthFunc = function};
      ComPtr<ID3D11DepthStencilState> result;
      REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&desc, result.GetAddressOf())));
      return result;
    };
    const auto scene_state = depth_state(true, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS_EQUAL);
    const auto equal_state = depth_state(true, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_EQUAL);
    const auto x_ray_state = depth_state(false, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_ALWAYS);
    constexpr D3D11_RASTERIZER_DESC RASTERIZER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
    ComPtr<ID3D11RasterizerState> rasterizer;
    REQUIRE(SUCCEEDED(device->CreateRasterizerState(&RASTERIZER, rasterizer.GetAddressOf())));
    constexpr D3D11_SAMPLER_DESC POINT_MIRROR = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_MIRROR,
                                                 .AddressV = D3D11_TEXTURE_ADDRESS_MIRROR, .AddressW = D3D11_TEXTURE_ADDRESS_MIRROR,
                                                 .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&POINT_MIRROR, sampler.GetAddressOf())));

    // The vertices stand in the view's space, so the world matrix is the view's inverse.
    std::array<float, 16> world = {};
    std::ranges::transform(Inverse(Rows(CITY.data())), world.begin(), [](double value) { return static_cast<float>(value); });
    const auto world_constants = constants_of(world.data(), sizeof(world));
    // PerFrame: the fog's near and far colours the outline's (alpha tells the mask), its distances 0 and 1000 m, its
    // height's 0 and 1 m.
    constexpr std::array<float, 3> OUTLINE = {1.f, .5f, .25f};
    std::array<float, 32> frame_values = {};
    for (int row = 0; row < 3; ++row) {
      frame_values[16 + (row * 4)] = OUTLINE[row];
      frame_values[17 + (row * 4)] = OUTLINE[row];
    }
    frame_values[22] = frame_values[23] = 1000.f;
    frame_values[27] = 1.f;
    const auto frame_constants = constants_of(frame_values.data(), sizeof(frame_values));

    constexpr float GAME_ALPHA = 1.f;
    const D3D11_VIEWPORT game_viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
    enum class Arm : uint8_t { GAME, OURS, CAMERA_LEFT_IN, OWN_TEXEL, SIGN_TURNED, EQUAL_KEPT };
    bool put_back = true;
    bool taken = true;
    std::vector<float> depth_drawn;
    // One frame: the scene's depth with the jittered camera (0, 0: the reference), then the mask. Returns its alpha.
    const auto run = [&](const std::array<float, 2>& camera_jitter, bool x_ray, Arm arm) {
      ++state.frame;
      state.evaluated_frame = state.frame;
      state.evaluated_size = {WIDTH, HEIGHT};
      state.jitter = camera_jitter;
      PerView upload = CITY;
      Upload(camera_buffer.Get(), &upload);
      const auto view_constants = constants_of(upload.data(), sizeof(upload));
      const std::array<float, 8> outline_values = {(x_ray ? 1.f : 0.f), GAME_ALPHA, 0.f, 0.f, OUTLINE[0], OUTLINE[1], OUTLINE[2], 1.f};
      const auto outline_constants = constants_of(outline_values.data(), sizeof(outline_values));

      constexpr UINT STRIDE = sizeof(Vertex);
      constexpr UINT OFFSET = 0;
      ID3D11ShaderResourceView* const no_view = nullptr;
      context->PSSetShaderResources(1, 1, &no_view);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->IASetInputLayout(layout.Get());
      context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &STRIDE, &OFFSET);
      context->VSSetShader(game_vertex.Get(), nullptr, 0);
      context->VSSetConstantBuffers(0, 1, world_constants.GetAddressOf());
      context->VSSetConstantBuffers(12, 1, view_constants.GetAddressOf());
      context->VSSetConstantBuffers(13, 1, frame_constants.GetAddressOf());
      context->RSSetState(rasterizer.Get());
      context->RSSetViewports(1, &game_viewport);
      context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
      constexpr std::array<float, 4> FAR_AWAY = {1.f, 1.f, 1.f, 1.f};
      context->ClearRenderTargetView(linear_depth_target.Get(), FAR_AWAY.data());
      context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
      context->OMSetRenderTargets(1, linear_depth_target.GetAddressOf(), depth_view.Get());
      context->OMSetDepthStencilState(scene_state.Get(), 0);
      context->PSSetShader(linear_depth_shader.Get(), nullptr, 0);
      context->Draw(SCENE_VERTICES, 0);

      constexpr std::array<float, 4> NOTHING = {};
      context->ClearRenderTargetView(mask_target.Get(), NOTHING.data());
      context->OMSetRenderTargets(1, mask_target.GetAddressOf(), depth_view.Get());
      ID3D11DepthStencilState* const game_state = (x_ray ? x_ray_state.Get() : equal_state.Get());
      context->OMSetDepthStencilState(game_state, 7);
      context->PSSetConstantBuffers(0, 1, outline_constants.GetAddressOf());
      context->PSSetConstantBuffers(12, 1, view_constants.GetAddressOf());
      context->PSSetConstantBuffers(13, 1, frame_constants.GetAddressOf());
      context->PSSetShaderResources(0, 1, white_view.GetAddressOf());
      context->PSSetShaderResources(1, 1, linear_depth_view.GetAddressOf());
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->PSSetSamplers(1, 1, sampler.GetAddressOf());
      if (arm == Arm::GAME) {
        context->PSSetShader(game_mask.Get(), nullptr, 0);
        context->Draw(OBJECT_VERTICES, 0);
      } else {
        const auto ours = dlaa::OnOutlineMask(&mock_list);
        taken = taken && ours.jitter == std::array<float, 2>{camera_jitter[0], -camera_jitter[1]} && ours.visible_only == (!x_ray && camera_jitter[1] != 0.f);
        ShaderInjectData injected = {};
        injected.outline_jitter_x = ours.jitter[0];
        injected.outline_jitter_y = ours.jitter[1];
        injected.outline_visible_only = (ours.visible_only ? 1.f : 0.f);
        if (arm == Arm::OWN_TEXEL) {
          injected.outline_jitter_x = injected.outline_jitter_y = 0.f;
        }
        if (arm == Arm::CAMERA_LEFT_IN) {
          context->RSSetViewports(1, &game_viewport);
        }
        if (arm == Arm::SIGN_TURNED) {
          D3D11_VIEWPORT turned = game_viewport;
          turned.TopLeftX = -camera_jitter[0];
          turned.TopLeftY = -camera_jitter[1];
          context->RSSetViewports(1, &turned);
        }
        if (arm == Arm::EQUAL_KEPT) {
          context->OMSetDepthStencilState(game_state, 7);
        }
        std::array<std::byte, (sizeof(injected) + 15) / 16 * 16> injected_bytes = {};
        std::memcpy(injected_bytes.data(), &injected, sizeof(injected));
        const auto injected_constants = constants_of(injected_bytes.data(), static_cast<UINT>(injected_bytes.size()));
        context->PSSetConstantBuffers(10, 1, injected_constants.GetAddressOf());
        context->PSSetShader(our_mask.Get(), nullptr, 0);
        context->Draw(OBJECT_VERTICES, 0);
        dlaa::OnOutlineMaskDrawn(&mock_list);
        UINT count = 1;
        D3D11_VIEWPORT viewport_after = {};
        context->RSGetViewports(&count, &viewport_after);
        ComPtr<ID3D11DepthStencilState> state_after;
        UINT reference_after = 0;
        context->OMGetDepthStencilState(state_after.GetAddressOf(), &reference_after);
        put_back = put_back && std::memcmp(&viewport_after, &game_viewport, sizeof(game_viewport)) == 0 && state_after.Get() == game_state && reference_after == 7;
      }
      context->OMSetRenderTargets(0, nullptr, nullptr);
      depth_drawn = ReadBack<float>(linear_depth.Get(), WIDTH, HEIGHT);
      const auto drawn = ReadBack<uint32_t>(mask.Get(), WIDTH, HEIGHT);
      std::vector<uint8_t> alpha(drawn.size());
      std::ranges::transform(drawn, alpha.begin(), [](uint32_t value) { return static_cast<uint8_t>(value >> 24); });
      return alpha;
    };

    // Halton (2, 3) over 8 frames, centred, as the module's (part 3).
    constexpr std::array<std::array<float, 2>, 8> PHASES = {{{0.f, -1.f / 6.f}, {-.25f, 1.f / 6.f}, {.25f, -7.f / 18.f}, {-.375f, -1.f / 18.f},
                                                             {.125f, 5.f / 18.f}, {-.125f, -5.f / 18.f}, {.375f, 1.f / 18.f}, {-.4375f, 7.f / 18.f}}};
    for (const bool x_ray : {false, true}) {
      const auto reference = run({}, x_ray, Arm::GAME);
      // Without a jitter our shader is the game's draw, bit for bit, through its own viewport and depth state.
      const auto unjittered = run({}, x_ray, Arm::OURS);
      CHECK(unjittered == reference);
      CHECK(depth_drawn.size() == reference.size());
      // Each pixel's place in the reference: OUTER and ARM within a pixel of a step in the scene's depth (an edge of the
      // mask, or the arm's edge inside it), WALL within 2 pixels of the wall (the farthest of 2 x 2 texels reaches a pixel
      // past its edge: reported alone), INSIDE the rest.
      enum Place : uint8_t { INSIDE, OUTER, ARM, WALL };
      std::vector<uint8_t> place(reference.size(), INSIDE);
      std::array<size_t, 4> edge_length = {};
      size_t covered = 0;
      for (UINT y = 2; y < HEIGHT - 2; ++y) {
        for (UINT x = 2; x < WIDTH - 2; ++x) {
          const size_t at = (static_cast<size_t>(y) * WIDTH) + x;
          covered += (reference[at] != 0 ? 1 : 0);
          for (const size_t next : {at + 1, at + WIDTH}) {
            if (std::abs(depth_drawn[at] - depth_drawn[next]) < .003f) continue;
            const bool object_both = depth_drawn[at] < .2f && depth_drawn[next] < .2f;
            const Place edge = (std::min(depth_drawn[at], depth_drawn[next]) < .07f) ? WALL : (object_both ? ARM : OUTER);
            ++edge_length[edge];
            const int reach = (edge == WALL ? 2 : 1);
            for (int down = -reach; down <= reach; ++down) {
              for (int across = -reach; across <= reach; ++across) {
                auto& here = place[at + (static_cast<ptrdiff_t>(down) * static_cast<ptrdiff_t>(WIDTH)) + across];
                here = std::max(here, static_cast<uint8_t>(edge));
              }
            }
          }
        }
      }
      // The share of each edge's crossings that differ from the reference (for INSIDE: the pixels).
      const auto differ = [&](const std::vector<uint8_t>& drawn) {
        std::array<double, 4> result = {};
        for (size_t at = 0; at < drawn.size(); ++at) {
          if (std::abs(static_cast<int>(drawn[at]) - static_cast<int>(reference[at])) > 2) result[place[at]] += 1.;
        }
        for (int edge = OUTER; edge <= WALL; ++edge) result[edge] /= static_cast<double>(std::max<size_t>(edge_length[edge], 1));
        return result;
      };
      constexpr std::array<const char*, 6> NAMES = {"the game's own draw", "ours", "CONTROL the moved camera left in", "CONTROL the pixel's own texel",
                                                    "CONTROL y's sign turned", "CONTROL the EQUAL test kept"};
      std::array<std::array<double, 4>, 6> worst = {};
      double equal_covered = 0.;
      for (const auto& phase : PHASES) {
        for (int arm = 0; arm < 6; ++arm) {
          const auto drawn = run(phase, x_ray, static_cast<Arm>(arm));
          const auto off = differ(drawn);
          for (int edge = 0; edge < 4; ++edge) worst[arm][edge] = std::max(worst[arm][edge], off[edge]);
          if (static_cast<Arm>(arm) == Arm::EQUAL_KEPT) {
            equal_covered = std::max(equal_covered, static_cast<double>(std::ranges::count_if(drawn, [](uint8_t value) { return value != 0; })) / static_cast<double>(covered));
          }
        }
      }
      std::printf("the outline mask%s: %zu pixels, edges %zu / %zu / %zu crossings (outer, the arm's, the wall's)\n", (x_ray ? " under X-ray" : ""), covered,
                  edge_length[OUTER], edge_length[ARM], edge_length[WALL]);
      for (int arm = 0; arm < 6; ++arm) {
        std::printf("  %s: over 8 jitters at most %.0f pixels inside, %.4f of the outer edge, %.4f of the arm's, %.4f of the wall's\n", NAMES[arm],
                    worst[arm][INSIDE], worst[arm][OUTER], worst[arm][ARM], worst[arm][WALL]);
      }
      // Bars set before the first run: nothing inside; along the edges the raster's 1/256 pixel for the viewport and the
      // vertices and about 0.01 - 0.02 pixels of float noise in positions some 300 m from the world's origin: 0.05 pixels.
      constexpr double EDGE_BAR = .05;
      const auto& ours = worst[static_cast<size_t>(Arm::OURS)];
      CHECK(covered > 500000 && edge_length[OUTER] > 1000 && edge_length[ARM] > 500 && edge_length[WALL] > 500);
      CHECK(ours[INSIDE] == 0.);
      CHECK(ours[OUTER] <= EDGE_BAR);
      CHECK(ours[ARM] <= EDGE_BAR);
      // The wall's edge: a pixel at most.
      CHECK(ours[WALL] <= 1.);
      CHECK(worst[static_cast<size_t>(Arm::GAME)][OUTER] > 2. * EDGE_BAR);
      CHECK(worst[static_cast<size_t>(Arm::CAMERA_LEFT_IN)][OUTER] > 2. * EDGE_BAR);
      CHECK(worst[static_cast<size_t>(Arm::OWN_TEXEL)][ARM] > 2. * EDGE_BAR);
      CHECK(worst[static_cast<size_t>(Arm::SIGN_TURNED)][OUTER] > 2. * EDGE_BAR);
      if (!x_ray) {
        std::printf("  the EQUAL test kept covers %.4f of the mask\n", equal_covered);
        CHECK(equal_covered < .5);
      }
    }
    CHECK(taken);
    CHECK(put_back);

    // Left to the game: no upscaler, a picture the upscaler didn't make, another depth test.
    const auto left_alone = [&] {
      const auto result = dlaa::OnOutlineMask(&mock_list);
      UINT count = 1;
      D3D11_VIEWPORT viewport = {};
      context->RSGetViewports(&count, &viewport);
      dlaa::OnOutlineMaskDrawn(&mock_list);
      return result.jitter == std::array<float, 2>{} && !result.visible_only && std::memcmp(&viewport, &game_viewport, sizeof(viewport)) == 0;
    };
    context->OMSetRenderTargets(1, mask_target.GetAddressOf(), depth_view.Get());
    context->OMSetDepthStencilState(equal_state.Get(), 0);
    CHECK(!left_alone());
    dlaa::sliders.method = 0.f;
    CHECK(left_alone());
    dlaa::sliders.method = 5.f;
    state.evaluated_frame = 0;
    CHECK(left_alone());
    state.evaluated_frame = state.frame;
    context->OMSetDepthStencilState(scene_state.Get(), 0);
    CHECK(left_alone());
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->IASetInputLayout(nullptr);
    context->RSSetState(nullptr);
  }

  CHECK(parts == 17);
  std::printf("%s: %d failure(s), %d of 17 parts\n", (failures == 0 ? "PASS" : "FAIL"), failures, parts);
  return failures == 0 ? 0 : 1;
}
