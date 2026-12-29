// Far Water From Waves (water_builds.hpp, water_effects.hpp PatchWaterWidths, water_moments, water_lobe_clean, aa_rr_guides) on the graphics card, with
// the game's own water shaders. The rays drawn from what is written here: tw_rt_open_sky, part 17. Bars, written before any number of the code:
// B2 a river far away: the river's map on the plane, eye 4, 30, 90 m up, 300 and 1000 m away, 300 pixels each. The light (a bank of .2 up to 5
//    degrees, a sky of 1) by the card's five numbers: its mean within .02 of the same form in double with the same filter and within .05 of the
//    facets' truth, its spread at most .06 over the truth's. Eye 2 and 4 m, 20, 50 and 100 m away: within .02 of the form; the truth a report.
// B4 close by (a texel over a pixel): the spread at its floor within one code; the mean within 1 / 255 of the shader's own normal. Five shaders.
// B5 the game's bits: row off: not taken, nothing bound or written; row on: >= 99.9 % of the pixels have in all four targets the bits of one of two own
//    drawings, and every binding stands after it. Five shaders.
// B8 a hull and a sea (2BD86A89) drawn over the river after it: no lobe there, Ray Reconstruction's guides there and off the water byte for byte what they
//    are without the lobe (with <parent's guides>: what the parent's shader writes); the river's have the mean's normal and the waves' width, and
//    where no ray is traced the hit distance of the water as the player set it (the sky's, 65504), however wide the waves.
// B9 Softer Water off, row on, no Ray Reconstruction: the request has the water's positions, the lobe and the player's samples, and the next
//    frame's compares with the water's places, not with the river bed's.
// B13 the sky along the rays: row on, the request asks for whole reflections with the cube's size and a count that grows, no Reflection Reuse beside them, and
//    the bridge's six slices are the cube's mip 0, every texel's bits. A refusal: split in the same frame, not asked again until the textures are made
//    again. Row off, a cube over 512, or no depth of the water: split; without that depth its lobe is not asked either.
// B16 the clouds' cover of the mirrored sky (rt_scene.hpp OnSkyDomeDraw, OnSkyCloudDraw), a cube drawn as the game draws it: the dome into each face, then
//    as many clouds of alpha .5 as the face's number: the slices' alpha is .5 to that power, every texel, with every row off and `objects` empty while it is
//    drawn. 0 for a cube nobody saw drawn and one with a face short; 1 where the fog reads the same cube; a dome on the screen changes nothing; the
//    game's target and blend are back behind each cloud. A cube is copied once a frame (the sun's draw), and once more at the reflection pass when the game
//    drew it in between.
// B14 the amount of reflection, through the add-on's own hooks of the reflection pass and of its half-size blur, rays of light 1: at a river's pixel
//    ssr01's (o1.y) and reflections_blur_y_half's are the sum over the 25 slopes in double within .002, and on the mean within .01 of the sum over all
//    slopes (121 x 121); where no river stands (the sky, a rectangle without the lobe) the bits they have without the lobe.
// B15 the game's two blurs over the rays' light on water, through the hook, full and half size, eye 30 and 6 m up, random light: a river whose waves in a pixel are
//    unlike (|spread|^2 of .02 or more) the rays' light x the amount within 1 / 1024; the others the game's own two shaders' on the same light, by the likeness of
//    the waves in double, within 1 / 500; water without a lobe (a sea, a lake) those shaders' within 1 / 500; every pixel without a lobe the bits it has when nothing
//    has one. The half-size blur under a light of 1, eye 30 m up, with the pass's occlusion at .5 against 1: the rays' light alone the same within 1 / 1024, water
//    without a lobe half of it within 1 / 1024, the others by the likeness within 1 / 500. Eye 6 m up, a sky of 1 over a bank of .05: nearer than 30 m at most 3 closed dark rims more than under the game's own blur, and the bare rays at least
//    20 more (else the count is blind).
// The sun's path from all the waves (B5 has the game's bits in all four targets because its scene has no HDR; the product changed, no bar was loosened):
// B16 o3 with the sun less o3 without, eye 30 and 6 m up, the sun ahead 40, 25 and 10 degrees high, five shaders: of the pixels with less than .999 of the
//    game's highlight 99.5 % within 1 / 100 of the form in double from the card's own words (WaveWorks' OceanSurfacePS.hlsl:427-448 with the game's
//    highlights, whose light and widths are worked out here again from the shader's constants), or within 1 / 500 of the waves' brightest there. Why 99.5: by
//    sums before any run the words' own rounding costs up to .07 %, P25 and P31 cost 2 % or more. Of the bright ones (over 1 / 100 of the brightest) 98 %: the
//    rounding costs up to 1.2 % of them, P32 7 % or more at 10 degrees. The sun's light of the waves is asked whether or not the game's one wave looks at it.
// B17 close by (every wave spread at its floor), the sun mirrored by the level water: 99.9 % of the pixels within 1 / 1000 of the brightest highlight of the game's.
// B18 the form against the exact integral over the game's highlights, the waves as the words say (no waves drawn), the game's share taken out of the card's light: sun 40,
//    25, 15 and 8 degrees, eye 30 and 6 m: each band of distance (100, 200, 400 m on) with a mean share under .5 within 10 %.
// B21 the same pixel by pixel, sun 15 and 8 degrees: the differences add up to at most 10 % of the light (by sums 2 to 5 %; round widths 21 to 43 %, P33): the
//    path's width, which a band's mean can not show.
// B19 no sun colour, the sun 5 degrees under the horizon, no HDR, or none of the light let through (no water over the bed: the factor the game's shadow stands in
//    too): 99.9 % of the pixels the game's bits in all four targets; with the sun and HDR those of o0, o1 and o2. Five shaders.
// B20 Flatter Waves, eye 300 m up, 40 degrees down, HDR and the sun ahead: where its wave is the game's (seen at .4 or steeper) 99.9 % the game's bits in all four targets.
// B22 From Waves' build is made from the shaders with the light through the waves (not shown yet) and the wave normal's patch in them. Five shaders.
// B24 the river's draws as the game has them: its shaders with all of the add-on's patches in them (test/made_by_the_game.hpp), targets 5 to 7 bound and not bound, both
//    choices, five shaders: taken; the words within B4's (From Waves) and F1's (Flatter Waves) bars; in 5 and 7 at least 99.9 % of the river's pixels the bits of the
//    game's own build, and none the clear's; every binding stands after it. All other rows run on these shaders too.
// B11 a river draw with blending on, or with a view for writing: not taken, nothing changed, the debug layer silent.
// Flatter Waves (PatchFlatWaves; F4 is tw_rt_open_sky's part 17, F8 tw_unified_paths'), the shaders as in the game:
// F1 the two words, eye 60, 23, 10 and 3 degrees down, five shaders: the shader's own wave through NVIDIA's clampShadingNormal in double, x and z within .001 on
//    every pixel, no spread; 100,000 pixels or more on both sides of the threshold.
// F2 the same draws, 99.9 % of the pixels: seen at .4 or steeper the game's bits in all four targets; lower the game's in o1 (the wave the bed is bent by) and
//    o2, in o0 the half vector of the view and the new normal's ray, within 1.5 / 255.
// F3 for such a draw no moments and no sampler are bound, and every binding stands after it; From Waves, Flatter Waves, From Waves in three frames: each its own words.
// F5 the amount (the pass's and the half-size blur's), eye 6 m up: the game's curve at the one wave's ray before it is turned up, within .002; 1,000 turned rays or more.
// F6 B15's views and light: a river the rays' light x the amount within 1 / 1024, water without a lobe the game's blur within 1 / 500, every pixel without a lobe
//    out of the blurs' reach of a river the bits it has when nothing has one. (A lake's pixel right beside a river takes the river's bare rays into its blur.)
// F7 the guides, eye 6 m up, each setting of the water guide: the ray's own normal within .001, roughness 0, RrSpecularAlbedo at both within 1 / 255; 10,000 turned
//    rays or more.
// F10 the late guides: the bed's weight, read off a white bed 1.5 m deep, by the same normal in double, within 1 / 255; 10,000 turned rays or more.
// (B10, an older helper: it refuses a block of a newer version, main.cpp; tw_bridge_old_block.)
// Planted faults, each must turn its bar red: P1 GGX's slopes in place of Beckmann's, P2 the root of 2 left out, P4 the normal map itself read as the moments
// (B2) | P8 the clean dispatch left out, P13 it asks for the water's flag alone, P14 the hit distance by the waves' width (B8) | P9 Softer Water alone
// asked (B9) | P15 the pass's cube not handed over (the add-on before), P16 one face in all six slices (B13) | P25 the clouds not drawn a second time, P26 the copy's
// alpha always 1, P27 the first face's cover in all six, P38 the copy from before the
// cube's drawing kept (B16) | P17 the lobe not handed to the pass and
// its blur (the add-on before: the one wave's amount), P18 the pass's gloss as its roughness, P19 the blur's (B14) |
// P20 the waves across the first axis left out of the likeness, P21 the lobe not handed to the blurs, P22 no blur on water (the add-on before), P23 the half-size
// blur keeps all of the game's blur far away, P24 it lays the pass's occlusion on the rays' light too (the add-on before) (B15) |
// P25 the highlights' widths left out, P26 the sun's direction not turned round (wiring), P31 their light and widths by a natural logarithm (B16) | P27 the
// game's share taken as 0 (B17) | P28 WaveWorks' own V.y (1 + Lambda V) for the seen area (B18; judged in double) | P29 HDR not asked (B19) | P30 From Waves'
// build in Flatter Waves' place (B20) | P32 the block only where the game's one wave looks at the sun (B16, 10 degrees) | P33 the highlights as wide across the
// sun's direction as along it (B21) | P34 the shader's bytes kept as handed over, P35 targets 5 to 7 asked to be empty, P36 the build without the drawn surface's targets,
// P37 four targets put back (B24; each in a copy of water_builds.hpp that run.ps1 writes) |
// FF1 a threshold of .2, FF2 the game's own wave in the words (F1; the card's words judged by them) | FF3 the bed bent by the flatter wave (F2) | FF4 the choice not
// handed to the frame (F3) | FF5 the lobe not handed over: the amount at the turned ray (F5) | FF6 a flat river blurred as near water (F6) | FF7 the half vector for
// the normal (F7) | FF10 the bed's share by the game's own wave (F10).
// tests.exe <src\games\twattila> <the game's .cso folder> <river_normal.dds> <out> [<the parent's aa_rr_guides_models.cso>]
#include "test/tw_particle_history/mock_reshade.hpp"  // first: scene.hpp has a `device` of its own, the mock means ReShade's

#include "../tw_ssr_shared.hpp"
#include "../tw_water_light/scene.hpp"

#include <DirectXPackedVector.h>

#include <atomic>
#include <thread>

#include "src/games/twattila/water_builds.hpp"
#include "../made_by_the_game.hpp"
#include "water_builds_faults.hpp"  // run.ps1 writes it: P34 to P37

extern "C" __declspec(dllexport) const char* const NAME = "Far water test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {

namespace builds = twattila::water_builds;
namespace faults_p34 = twattila::water_builds_p34;
namespace faults_p35 = twattila::water_builds_p35;
namespace faults_p36 = twattila::water_builds_p36;
namespace faults_p37 = twattila::water_builds_p37;
namespace bridge_ns = twattila::dlaa_bridge;
namespace rt = twattila::rt_scene;
namespace nv = twattila::ssr_nvidia;
constexpr uint32_t SEA = 0x2BD86A89;
constexpr double TIME = 270.5;  // LookFrom's

using Words = std::array<uint32_t, 2>;
using Vec = std::array<double, 3>;
using Slopes = std::array<double, 2>;

fs::path source_folder;
fs::path game_folder;  // the game's .cso
builds::Frame frame;
ComPtr<ID3D11Texture2D> lobe_texture;
ComPtr<ID3D11RenderTargetView> lobe_target;
ComPtr<ID3D11ShaderResourceView> lobe_view;
ComPtr<ID3D11UnorderedAccessView> lobe_writes;

double Dot(const Vec& a, const Vec& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }

struct Lobe {
  Slopes mean = {};   // tilts
  Vec spread = {};    // the root of the slopes' covariance: x, z by x's number, z by its own
};

// water_lobe.hlsli's UnpackWaterLobe.
Lobe Unpack(const Words& words) {
  const double x = (static_cast<double>(words[0] & 0xFFFFu) - 32768.) / 32767.;
  const double z = (static_cast<double>(words[0] >> 16) - 32768.) / 32767.;
  const double y = std::sqrt(std::max(1. - (x * x) - (z * z), 1e-12));
  return {.mean = {x / y, z / y},
          .spread = {(words[1] & 0x7FFu) / 4094., (static_cast<double>((words[1] >> 11) & 0x7FFu) - 1024.) / 2046., (words[1] >> 22) / 2046.}};
}

made_by_the_game::Standing standing;

// What the add-on's patches read at a river draw: the drawn surface's rows, the render scale (0: not scaled), the rays' shadow, its tint and the
// caustics (none). An empty place reads the same, but the debug layer may count it.
void BindInputs(ID3D11DeviceContext* native) {
  native->PSSetConstantBuffers(twattila::dxbc::FACE_ROWS_SLOT, 1, standing.rows.GetAddressOf());
  native->PSSetConstantBuffers(twattila::view_share::internal::SLOT, 1, scene.shadow_constants.GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 3> none = {scene.black.Get(), scene.black.Get(), scene.black.Get()};
  native->PSSetShaderResources(twattila::screen_space_shadows::internal::MASK_SLOT, static_cast<UINT>(none.size()), none.data());
}

// With targets 5 to 7, as they stand at every river draw while rays are traced.
void BindStanding(ID3D11DeviceContext* native) {
  standing.Bind(native);
  BindInputs(native);
}

// The river's targets, shown as the G-buffer.
struct GBuffer {
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
};
GBuffer gbuffer;

void MakeTargets() {
  for (size_t index = 0; index < 4; ++index) {
    const auto texture = Texture(W, H, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    Must(device->CreateRenderTargetView(texture.Get(), nullptr, scene.targets[index].ReleaseAndGetAddressOf()), "a target");
    gbuffer.views[index] = ViewOf(texture.Get());
  }
  lobe_texture = Texture(W, H, DXGI_FORMAT_R32G32B32A32_UINT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  Must(device->CreateRenderTargetView(lobe_texture.Get(), nullptr, lobe_target.GetAddressOf()), "the lobe's target");
  Must(device->CreateUnorderedAccessView(lobe_texture.Get(), nullptr, lobe_writes.GetAddressOf()), "the lobe's view for writing");
  lobe_view = ViewOf(lobe_texture.Get());
  frame = {.number = 1, .lobe_target = lobe_target.Get(), .lobe = lobe_view.Get(), .lobe_writes = lobe_writes.Get(), .width = W, .height = H};
  builds::host = {.frame = [] { return frame; }, .before_shared_writes = [](ID3D11DeviceContext*) {}};
}

// The lobe's two words: the bridge's texture has four numbers (Shared::rt_water_lobe).
std::vector<Words> ReadLobe() {
  const auto texels = Read<std::array<uint32_t, 4>>(lobe_view.Get());
  std::vector<Words> words(texels.size());
  std::ranges::transform(texels, words.begin(), [](const auto& texel) { return Words{texel[0], texel[1]}; });
  return words;
}

void NextFrame() {
  builds::OnPresent();
  ++frame.number;
}

void ClearTargets(float value = 0.f) {
  const std::array<float, 4> all = {value, value, value, value};
  for (const auto& target : scene.targets) context->ClearRenderTargetView(target.Get(), all.data());
}

// What a taken draw changes.
struct Bound {
  ComPtr<ID3D11PixelShader> shader;
  ComPtr<ID3D11SamplerState> sampler;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
  std::array<ComPtr<ID3D11RenderTargetView>, 8> targets;
  ComPtr<ID3D11DepthStencilView> depth;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 4> writes;
  bool operator==(const Bound&) const = default;
};
Bound NowBound() {
  Bound now;
  context->PSGetShader(now.shader.GetAddressOf(), nullptr, nullptr);
  context->PSGetSamplers(water::WATER_SAMPLER_SLOT, 1, now.sampler.GetAddressOf());
  context->PSGetShaderResources(water::WATER_SLOPES_SLOT, 2, now.views[0].GetAddressOf());
  context->OMGetRenderTargets(8, now.targets[0].GetAddressOf(), now.depth.GetAddressOf());
  context->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 4, 4, now.writes[0].GetAddressOf());
  return now;
}

// The river drawn as the add-on's callback does; false: not taken (then the game's own draw).
bool DrawRiver(uint32_t hash) {
  Bind(hash);
  const bool taken = builds::internal::TakeDraw(context.Get(), hash);
  context->Draw(6, 0);
  if (taken) builds::internal::PutBack(context.Get());
  return taken;
}

ComPtr<ID3D11ComputeShader> ComputeShader(const void* code, size_t bytes) {
  ComPtr<ID3D11ComputeShader> shader;
  Must(device->CreateComputeShader(code, bytes, nullptr, shader.GetAddressOf()), "a compute shader");
  return shader;
}

// Where the water is at the pixel's (`x`, `y`) place, from the eye, in metres; none above the horizon.
struct WaterPlaces {
  std::array<double, 16> inverse = *twattila::frame_history::Inverse(twattila::frame_history::RowsFromEye(scene.seen.view_projection, scene.seen.position));

  [[nodiscard]] std::optional<Vec> At(double x, double y) const {
    const std::array<double, 2> ndc = {(x / W * 2.) - 1., 1. - (y / H * 2.)};
    Vec ray;
    for (int axis = 0; axis < 3; ++axis) ray[axis] = (inverse[axis * 4] * ndc[0]) + (inverse[(axis * 4) + 1] * ndc[1]) + inverse[(axis * 4) + 3] + inverse[(axis * 4) + 2];
    if (ray[1] >= -1e-9) return std::nullopt;
    const double by = (SURFACE - scene.seen.position[1]) / ray[1];
    return Vec{by * ray[0], by * ray[1], by * ray[2]};
  }
};

// The river's map as the game reads it: x, z, x x, z z, x z; every level the box of the one above it.
struct Moments {
  using Texel = std::array<double, 5>;
  std::vector<std::vector<Texel>> levels;
  int side = 0;

  explicit Moments(ID3D11ShaderResourceView* map) {
    ComPtr<ID3D11Resource> resource;
    ComPtr<ID3D11Texture2D> texture;
    map->GetResource(resource.GetAddressOf());
    resource.As(&texture);
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    side = static_cast<int>(desc.Width);
    const auto wide = Texture(desc.Width, desc.Width, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> writes;
    Must(device->CreateUnorderedAccessView(wide.Get(), nullptr, writes.GetAddressOf()), "a view for writing");
    const auto copy = Compile("Texture2D<float4> from : register(t0); RWTexture2D<float4> to : register(u0);"
                              "[numthreads(8, 8, 1)] void main(uint2 id : SV_DispatchThreadID) { to[id] = from.Load(uint3(id, 0)); }", "cs_5_0");
    const auto shader = ComputeShader(copy->GetBufferPointer(), copy->GetBufferSize());
    context->ClearState();
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, &map);
    context->CSSetUnorderedAccessViews(0, 1, writes.GetAddressOf(), nullptr);
    context->Dispatch(desc.Width / 8, desc.Width / 8, 1);
    context->ClearState();
    const auto texels = Read<std::array<float, 4>>(writes.Get());
    levels.emplace_back(texels.size());
    std::ranges::transform(texels, levels[0].begin(), [](const auto& texel) {
      const double x = ((texel[3] + 0.5 / 255.) * 2.) - 1.;
      const double z = ((texel[1] + 0.5 / 255.) * 2.) - 1.;
      return Texel{x, z, x * x, z * z, x * z};
    });
    for (int size = side / 2; size >= 1; size /= 2) {
      const auto& above = levels.back();
      std::vector<Texel> level(size_t(size) * size);
      for (int at = 0; at < size * size; ++at) {
        for (int corner = 0; corner < 4; ++corner) {
          const auto& texel = above[(size_t(((at / size) * 2) + (corner / 2)) * size * 2) + ((at % size) * 2) + (corner % 2)];
          for (size_t part = 0; part < 5; ++part) level[at][part] += texel[part] / 4.;
        }
      }
      levels.push_back(std::move(level));
    }
  }

  [[nodiscard]] Texel Bilinear(size_t level, double u, double v) const {
    const int size = side >> level;
    const double x = (u * size) - 0.5;
    const double y = (v * size) - 0.5;
    const auto wrap = [&](double value) { return static_cast<size_t>(((static_cast<long long>(value) % size) + size) % size); };
    Texel sum = {};
    for (int corner = 0; corner < 4; ++corner) {
      const double at_x = std::floor(x) + (corner % 2);
      const double at_y = std::floor(y) + (corner / 2);
      const double weight = (1. - std::abs(x - at_x)) * (1. - std::abs(y - at_y));
      const auto& texel = levels[level][(wrap(at_y) * size) + wrap(at_x)];
      for (size_t part = 0; part < 5; ++part) sum[part] += weight * texel[part];
    }
    return sum;
  }

  // 8 x anisotropic: up to 8 trilinear taps along the pixel's longer side (`along`, `across`: its sides in texture coordinates).
  [[nodiscard]] Texel Anisotropic(double u, double v, Slopes along, double longer, double shorter) const {
    const int taps = static_cast<int>(std::clamp(std::ceil(longer / shorter), 1., 8.));
    const double level = std::clamp(std::log2(std::max(shorter, longer / taps) * side), 0., static_cast<double>(levels.size() - 1));
    const auto upper = std::min(static_cast<size_t>(level), levels.size() - 2);
    Texel sum = {};
    for (int tap = 0; tap < taps; ++tap) {
      const double at = ((tap + 0.5) / taps) - 0.5;
      const auto fine = Bilinear(upper, u + (at * along[0]), v + (at * along[1]));
      const auto coarse = Bilinear(upper + 1, u + (at * along[0]), v + (at * along[1]));
      for (size_t part = 0; part < 5; ++part) sum[part] += (fine[part] + ((coarse[part] - fine[part]) * (level - static_cast<double>(upper)))) / taps;
    }
    return sum;
  }
};

// The plane's three layers over the world (scene.hpp's vertex shader, C9FBACCB's own scales).
constexpr std::array<double, 3> WEIGHTS = {1., 1., 0.3};
constexpr std::array<double, 3> SCALES = {0.015, 0.02, 0.04};
std::array<Slopes, 3> LayersAt(double x, double z) {
  return {{{1.5 * ((x * 0.01) + 0.4), 1.5 * ((z * 0.01) - (0.00375 * TIME) + 0.4)},
           {2. * ((x * 0.01) + 0.4), 2. * ((z * 0.01) + (0.0075 * TIME) + 0.4)},
           {4. * ((x * 0.01) + (0.00375 * TIME)), 4. * z * 0.01}}};
}

double SkyLight(double up) { return std::abs(up) < std::sin(5. * std::numbers::pi / 180.) ? 0.2 : 1.; }

// The light a facet of slopes `tilt` sends to `view`, and the facet's seen area.
std::array<double, 2> Facet(const Vec& view, const Slopes& tilt) {
  const double seen = view[1] + (view[0] * tilt[0]) + (view[2] * tilt[1]);
  const double squared = 1. + (tilt[0] * tilt[0]) + (tilt[1] * tilt[1]);
  return {SkyLight((2. * seen / squared) - view[1]), seen};
}

// Numbers of deviation 1 in pairs and their weights.
struct Pair {
  double first, second, weight;
};
std::vector<Pair> NormalPairs() {
  std::vector<Pair> pairs;
  for (int at = 0; at < 121 * 121; ++at) {
    const double first = ((at % 121) - 60) / 12.;
    const double second = ((at / 121) - 60) / 12.;
    pairs.push_back({first, second, std::exp(-0.5 * ((first * first) + (second * second)))});
  }
  return pairs;
}

double LobeLight(const Vec& view, const Lobe& lobe, const std::vector<Pair>& pairs) {
  double light_sum = 0.;
  double seen_sum = 0.;
  for (const auto& [first, second, weight] : pairs) {
    const auto [light_of, seen] = Facet(view, {lobe.mean[0] + (lobe.spread[0] * first), lobe.mean[1] + (lobe.spread[1] * first) + (lobe.spread[2] * second)});
    const double counts = weight * std::max(seen, 0.001);
    light_sum += counts * light_of;
    seen_sum += counts;
  }
  return light_sum / seen_sum;
}

std::array<double, 2> MeanAndSpread(const std::vector<double>& values) {
  double sum = 0.;
  double squares = 0.;
  for (const double value : values) {
    sum += value;
    squares += value * value;
  }
  const double mean = sum / static_cast<double>(values.size());
  return {mean, std::sqrt(std::max((squares / static_cast<double>(values.size())) - (mean * mean), 0.))};
}

void FarTests() {
  const Moments map(scene.waves.Get());
  const auto normal = NormalPairs();
  std::vector<Pair> ggx;  // P1: slopes of GGX with Beckmann's alpha
  for (int at = 0; at < 120 * 120; ++at) {
    const double u = ((at % 120) + 0.5) / 120.;
    const double turn = ((at / 120) + 0.5) / 120. * 2. * std::numbers::pi;
    const double radius = std::sqrt(2. * u / (1. - u));
    ggx.push_back({radius * std::cos(turn), radius * std::sin(turn), 1.});
  }
  scene.SetWater(EYE[0], EYE[2], SURFACE, 3000., 3000.);
  struct Case {
    double eye, away;
    bool far_away;
  };
  std::array<double, 3> fault_offs = {};  // P1, P2, P4: the largest
  for (const Case& each : {Case{4., 300., true}, {4., 1000., true}, {30., 300., true}, {30., 1000., true}, {90., 300., true}, {90., 1000., true},
                           {2., 20., false}, {2., 50., false}, {2., 100., false}, {4., 20., false}, {4., 50., false}, {4., 100., false}}) {
    LookFrom({EYE[0], SURFACE + each.eye, EYE[2]}, {each.away * 0.8, -each.eye, each.away * 0.6}, SURFACE - 1.5);
    const WaterPlaces places;
    const auto drawn = [&](bool map_itself) {
      NextFrame();
      if (map_itself) {
        for (auto& [resource, kept] : builds::internal::runtime.moments) kept.views = {scene.waves, scene.waves};
      }
      ClearTargets();
      const bool taken = DrawRiver(PLANE);
      if (!taken) Bar(false, "B2: the plane's draw is not taken");
      if (map_itself) builds::internal::runtime.moments.clear();
      return ReadLobe();
    };
    const auto words = drawn(false);
    const auto words_of_map = drawn(true);
    std::vector<double> truth, form, card, card_ggx, card_narrow, card_map;
    for (int pixel = 0; pixel < 300; ++pixel) {
      const int x = 200 + (pixel * (W - 400) / 300);
      const int y = (H / 2) - 2 + (pixel % 5);
      const auto place = places.At(x + 0.5, y + 0.5);
      const auto right = places.At(x + 1.5, y + 0.5);
      const auto down = places.At(x + 0.5, y + 1.5);
      if (!place || !right || !down) continue;
      const double distance = std::sqrt(Dot(*place, *place));
      const Vec view = {-(*place)[0] / distance, -(*place)[1] / distance, -(*place)[2] / distance};
      const std::array<Slopes, 2> sides = {{{(*right)[0] - (*place)[0], (*right)[2] - (*place)[2]}, {(*down)[0] - (*place)[0], (*down)[2] - (*place)[2]}}};
      const std::array<double, 2> lengths = {std::hypot(sides[0][0], sides[0][1]), std::hypot(sides[1][0], sides[1][1])};
      const size_t longer = lengths[1] > lengths[0] ? 1 : 0;

      // The facets in the pixel: 400 by 5 places.
      double light_sum = 0.;
      double seen_sum = 0.;
      for (int part = 0; part < 2000; ++part) {
        const auto at = places.At(x + ((part % 5) + 0.5) / 5., y + ((part / 5) + 0.5) / 400.);
        if (!at) continue;
        const auto layers = LayersAt((*at)[0] + scene.seen.position[0], (*at)[2] + scene.seen.position[2]);
        Vec sum = {0., 1., 0.};
        for (size_t layer = 0; layer < 3; ++layer) {
          const auto texel = map.Bilinear(0, layers[layer][0], layers[layer][1]);
          sum[0] += WEIGHTS[layer] * texel[0];
          sum[1] += WEIGHTS[layer] * std::sqrt(std::max(1. - (texel[0] * texel[0]) - (texel[1] * texel[1]), 0.));
          sum[2] += WEIGHTS[layer] * texel[1];
        }
        const auto [light_of, seen] = Facet(view, {sum[0] / sum[1], sum[2] / sum[1]});
        light_sum += std::max(seen, 0.) * light_of;
        seen_sum += std::max(seen, 0.);
      }
      if (seen_sum > 0.) truth.push_back(light_sum / seen_sum);  // none: every facet of the pixel is seen from behind

      // The form in double, WaveWorks' lines with this filter.
      const auto layers = LayersAt((*place)[0] + scene.seen.position[0], (*place)[2] + scene.seen.position[2]);
      Vec mean = {0., 1., 0.};
      Vec spread = {};
      for (size_t layer = 0; layer < 3; ++layer) {
        const double scale = SCALES[layer];
        const Slopes along = {sides[longer][0] * scale, sides[longer][1] * scale};
        const auto texel = map.Anisotropic(layers[layer][0], layers[layer][1], along, lengths[longer] * scale, lengths[1 - longer] * scale);
        const double fade = std::clamp(0.25 * std::log2(lengths[longer] * scale * map.side), 0., 1.);
        const double weight = WEIGHTS[layer];
        mean[0] += weight * texel[0];
        mean[1] += weight * std::sqrt(std::max(1. - (texel[0] * texel[0]) - (texel[1] * texel[1]), 0.));
        mean[2] += weight * texel[1];
        spread[0] += weight * weight * fade * (texel[2] - (texel[0] * texel[0]));
        spread[1] += weight * weight * fade * (texel[3] - (texel[1] * texel[1]));
        spread[2] += weight * weight * fade * (texel[4] - (texel[0] * texel[1]));
      }
      const double squared = mean[1] * mean[1];
      const double deviation_x = std::sqrt(std::max(spread[0] / squared, 0.) + 1e-5);
      const double deviation_z = std::sqrt(std::max(spread[1] / squared, 0.) + 1e-5);
      const double turned = std::clamp(spread[2] / squared / (deviation_x * deviation_z), -0.999, 0.999);
      const Lobe exact = {.mean = {mean[0] / mean[1], mean[2] / mean[1]},
                          .spread = {deviation_x, turned * deviation_z, std::sqrt(1. - (turned * turned)) * deviation_z}};

      const size_t texel = (size_t(y) * W) + x;
      const Lobe read = Unpack(words[texel]);
      Lobe narrow = read;
      for (double& part : narrow.spread) part /= std::numbers::sqrt2;
      form.push_back(LobeLight(view, exact, normal));
      card.push_back(LobeLight(view, read, normal));
      card_ggx.push_back(LobeLight(view, read, ggx));
      card_narrow.push_back(LobeLight(view, narrow, normal));
      card_map.push_back(LobeLight(view, Unpack(words_of_map[texel]), normal));
    }
    const auto [truth_mean, truth_spread] = MeanAndSpread(truth);
    const auto [form_mean, form_spread] = MeanAndSpread(form);
    const auto [card_mean, card_spread] = MeanAndSpread(card);
    const auto text = std::format("B2 eye {:.0f} m, {:.0f} m away, {} pixels: light {:.3f} (spread {:.3f}), the form in double {:.3f} ({:.3f}), the facets {:.3f} ({:.3f})",
                                  each.eye, each.away, card.size(), card_mean, card_spread, form_mean, form_spread, truth_mean, truth_spread);
    const bool as_form = card.size() == 300 && std::abs(card_mean - form_mean) <= 0.02;
    Bar(as_form && (!each.far_away || (truth.size() == 300 && std::abs(card_mean - truth_mean) <= 0.05 && card_spread - truth_spread <= 0.06)), text);
    if (!each.far_away) continue;
    size_t fault = 0;
    for (const auto* faulty : {&card_ggx, &card_narrow, &card_map}) {
      const double off = std::abs(MeanAndSpread(*faulty)[0] - form_mean);
      fault_offs[fault] = std::max(fault_offs[fault], off);
      ++fault;
    }
  }
  constexpr std::array<const char*, 3> FAULTS = {"P1 GGX's slopes", "P2 the root of 2 left out", "P4 the map itself as the moments"};
  for (size_t fault = 0; fault < FAULTS.size(); ++fault) {
    Bar(fault_offs[fault] > 0.02, std::format("B2 planted fault {}, must be red: up to {:.3f} off the form", FAULTS[fault], fault_offs[fault]));
  }
  scene.SetWater(EYE[0], EYE[2], SURFACE);
}

// The shader's own wave normals in the view that stands; w: 1 where its water is.
std::vector<Half4> OwnWaves(uint32_t hash) {
  ClearTargets();
  Bind(hash);
  ComPtr<ID3D11PixelShader> own;
  const auto& code = water::wave_map_shaders[hash];
  Must(device->CreatePixelShader(code.data(), code.size(), nullptr, own.GetAddressOf()), "the shader's own normal");
  context->PSSetShader(own.Get(), nullptr, 0);
  context->Draw(6, 0);
  return Read<Half4>(scene.targets[0].Get());
}

// B4's bars: every seventh pixel's words against the shader's own wave.
struct NearWords {
  size_t judged = 0, floor = 0, close = 0;
  double off = 0.;
  [[nodiscard]] bool Right() const { return judged > 100000 && floor == judged && close == judged; }
};
NearWords JudgeNear(const std::vector<Words>& words, const std::vector<Half4>& normals) {
  NearWords sum;
  for (size_t at = 0; at < words.size(); at += 7) {
    if (Half(normals[at][3]) != 1.f) continue;
    ++sum.judged;
    const int x = static_cast<int>(words[at][1] & 0x7FFu);
    const int across = static_cast<int>((words[at][1] >> 11) & 0x7FFu);
    const int z = static_cast<int>(words[at][1] >> 22);
    sum.floor += (words[at][0] != 0 && std::abs(x - 13) <= 1 && std::abs(across - 1024) <= 1 && std::abs(z - 6) <= 1) ? 1 : 0;
    const double here = std::max(std::abs(((static_cast<double>(words[at][0] & 0xFFFFu) - 32768.) / 32767.) - Half(normals[at][0])),
                                 std::abs(((static_cast<double>(words[at][0] >> 16) - 32768.) / 32767.) - Half(normals[at][2])));
    sum.off = std::max(sum.off, here);
    sum.close += here <= 1. / 255. ? 1 : 0;
  }
  return sum;
}

// High enough that the water of the whole picture is behind the near plane (1 m), at most 5.2 m away.
void LookNear() { LookFrom({EYE[0], SURFACE + 1.5, EYE[2]}, {0.5, -0.8, 0.2}, SURFACE - 1.5); }

void NearTests() {
  LookNear();
  for (const uint32_t hash : builds::SHADERS) {
    NextFrame();
    ClearTargets();
    const bool taken = DrawRiver(hash);
    const NearWords sum = JudgeNear(ReadLobe(), OwnWaves(hash));
    Bar(taken && sum.Right(),
        std::format("B4 {:08X}: of {} pixels {} have the least spread, {} the shader's normal (at most {:.5f} off)", hash, sum.judged, sum.floor, sum.close, sum.off));
  }
}

void GameBitsTests() {
  LookFrom(EYE, {0.81, -0.36, -0.47}, SURFACE - 1.5);
  const auto sentinels = [] {  // what the game might have there
    context->PSSetShaderResources(water::WATER_SLOPES_SLOT, 1, scene.white.GetAddressOf());
    context->PSSetShaderResources(water::WATER_SQUARES_SLOT, 1, scene.black.GetAddressOf());
  };
  for (const uint32_t hash : builds::SHADERS) {
    const auto texels = [&](bool ours, bool* put_back) {
      NextFrame();
      Bind(hash);
      sentinels();
      ClearTargets(-1.f);
      const Bound before = NowBound();
      const bool taken = ours && builds::internal::TakeDraw(context.Get(), hash);
      context->Draw(6, 0);
      if (taken) builds::internal::PutBack(context.Get());
      if (put_back != nullptr) *put_back = taken && NowBound() == before;
      std::array<std::vector<Half4>, 4> read;
      std::ranges::transform(scene.targets, read.begin(), [](const auto& target) { return Read<Half4>(target.Get()); });
      return read;
    };
    const auto once = texels(false, nullptr);
    const auto again = texels(false, nullptr);
    bool put_back = false;
    const auto ours = texels(true, &put_back);
    const auto words = ReadLobe();
    size_t drawn = 0, same = 0, written = 0, outside = 0;
    for (size_t at = 0; at < words.size(); ++at) {
      if (once[3][at] == Half4{0xBC00, 0xBC00, 0xBC00, 0xBC00}) {
        outside += words[at][0] != 0 ? 1 : 0;
        continue;
      }
      ++drawn;
      const auto equals = [&](const auto& picture) { return std::ranges::all_of(std::array{0, 1, 2, 3}, [&](int target) { return ours[target][at] == picture[target][at]; }); };
      same += (equals(once) || equals(again)) ? 1 : 0;
      written += words[at][0] != 0 ? 1 : 0;
    }
    const double share = 100. * static_cast<double>(same) / static_cast<double>(std::max<size_t>(drawn, 1));
    Bar(drawn > 1000000 && share >= 99.9 && written == drawn && outside == 0 && put_back,
        std::format("B5 {:08X}, on: {:.3f} % of {} pixels have the game's bits, {} a lobe, {} off the water; the bindings are {}", hash, share, drawn, written, outside,
                    put_back ? "back" : "NOT back"));
  }
  // Off: no target.
  NextFrame();
  constexpr std::array<UINT, 4> MARK = {7, 7, 7, 7};
  context->ClearState();
  context->ClearUnorderedAccessViewUint(lobe_writes.Get(), MARK.data());
  const auto kept = std::exchange(frame.lobe_target, nullptr);
  Bind(PLANE);
  const Bound before = NowBound();
  const bool taken = builds::internal::TakeDraw(context.Get(), PLANE);
  const bool untouched = NowBound() == before;
  frame.lobe_target = kept;
  const auto words = ReadLobe();
  Bar(!taken && untouched && std::ranges::all_of(words, [](const Words& each) { return each == Words{7, 7}; }) && !builds::Written(frame.number),
      "B5 off: not taken, nothing bound, nothing written");
}

// To the eye from the water at the texel `at`, of length 1; none above the horizon.
std::optional<Vec> ViewFrom(const WaterPlaces& places, size_t at) {
  const auto place = places.At(static_cast<double>(at % W) + 0.5, static_cast<double>(at / W) + 0.5);
  if (!place) return std::nullopt;
  const double distance = std::sqrt(Dot(*place, *place));
  return Vec{-(*place)[0] / distance, -(*place)[1] / distance, -(*place)[2] / distance};
}

constexpr Vec SUN_COLOUR = {10000., 6000., 4700.};  // about the recorded day's
constexpr double SUN_AHEAD = 36.8698976;            // the azimuth of the views along (.8, .6)

// A sun of the game with HDR on or off, `colour` its strength.
void SetHdrSun(double elevation, double azimuth, double colour, bool hdr) {
  scene.SetSun(elevation, azimuth);
  for (size_t channel = 0; channel < 3; ++channel) scene.lighting[4 + channel] = static_cast<float>(SUN_COLOUR[channel] * colour);
  scene.lighting[11 * 4] = hdr ? 1.f : 0.f;  // g_hdr_on
  scene.lighting_constants = Constants(scene.lighting.data(), sizeof(scene.lighting));
}
Vec ToSun() { return {-scene.lighting[1], -scene.lighting[2], -scene.lighting[3]}; }

// The four targets of a river's draw, the game's or ours; those before `first` are not read.
std::array<std::vector<Half4>, 4> RiverTargets(uint32_t hash, bool ours, size_t first = 0) {
  NextFrame();
  ClearTargets(-1.f);
  if (ours) {
    if (!DrawRiver(hash)) Bar(false, std::format("{:08X} is not taken", hash));
  } else {
    Bind(hash);
    context->Draw(6, 0);
  }
  std::array<std::vector<Half4>, 4> read;
  for (size_t index = first; index < read.size(); ++index) read.at(index) = Read<Half4>(scene.targets[index].Get());
  return read;
}

// The river shaders' two highlights (2E9F5935 :692-797), each the part of a sun .008727 wide that a curve of `sizes` covers; `held`: a highlight's integral over all
// directions; `widths`: its variance along one axis of the slopes (a wave turns the ray by twice its own angle).
constexpr std::array<double, 2> HIGHLIGHT_SHARES = {0.85, 0.15};
constexpr std::array<double, 2> HIGHLIGHT_RISES = {0.804248, 0.660013};
constexpr std::array<double, 2> HIGHLIGHT_FACING = {0.453991, 0.809017};
constexpr double SUN_SIZE = 0.008727;
struct Highlights {
  std::array<double, 2> sizes = {}, held = {}, widths = {};
};
double Covered(double angle, double size) {
  const auto below = [&](double at) {
    const double half = 0.5 * (at / size) * (at / size);
    return 0.5 * (1. + (std::copysign(1., at) * std::sqrt(1. - std::exp(-half * ((half * 0.140012) + 1.273239) / ((half * 0.140012) + 1.)))));
  };
  return std::abs(below(angle + SUN_SIZE) - below(angle - SUN_SIZE));
}
Highlights GameHighlights(double (*logarithm)(double)) {
  Highlights game;
  constexpr std::array<double, 2> GLOSS = {0.487991, 0.159344};
  for (size_t index = 0; index < 2; ++index) {
    const double gloss = GLOSS[index] + 0.004;
    const double log = logarithm(std::max(1. - (gloss * gloss), 0.001));
    const double part = (log * 0.346574) + 4.546885;
    game.sizes[index] = std::max(SUN_SIZE / (std::sqrt(std::max(std::sqrt((part * part) - (log * 4.950617)) - part, 0.)) * 1.414214), 1e-4);
    constexpr double STEP = 1e-5;
    for (int at = 0; at < 60000; ++at) {
      const double angle = (at + 0.5) * STEP;
      const double light = Covered(angle, game.sizes[index]) * std::sin(angle) * 2. * std::numbers::pi * STEP;
      game.held[index] += light;
      game.widths[index] += light * angle * angle;
    }
    game.widths[index] /= game.held[index] * 2. * 4.;
  }
  return game;
}

// The slopes' covariance: x x, z z, x z.
Vec Covariance(const Lobe& lobe) {
  const auto& [x, across, z] = lobe.spread;
  return {x * x, (across * across) + (z * z), x * across};
}

// The mean over the waves of the area they show along `way`, and what it is above the mean wave's own (WaveWorks' way.y Lambda).
std::array<double, 2> SeenArea(const Vec& way, const Lobe& lobe) {
  const Vec covariance = Covariance(lobe);
  const double level = way[1] + (way[0] * lobe.mean[0]) + (way[2] * lobe.mean[1]);
  const double deviation = std::sqrt(std::max((way[0] * way[0] * covariance[0]) + (way[2] * way[2] * covariance[1]) + (2. * way[0] * way[2] * covariance[2]), 1e-10));
  const double seen = (level * 0.5 * std::erfc(-level / deviation / std::numbers::sqrt2))
                      + (deviation * std::exp(-0.5 * (level / deviation) * (level / deviation)) / std::sqrt(2. * std::numbers::pi));
  return {seen, seen - level};
}

// The density of the slope `tilt`, the covariance `more` (x x, z z, x z) added to the waves'.
double SlopeDensity(const Slopes& tilt, const Lobe& lobe, const Vec& more) {
  Vec whole = Covariance(lobe);
  for (size_t part = 0; part < whole.size(); ++part) whole[part] += more[part];
  const auto [x_x, z_z, x_z] = whole;
  const double determinant = (x_x * z_z) - (x_z * x_z);
  const double x = tilt[0] - lobe.mean[0];
  const double z = tilt[1] - lobe.mean[1];
  return std::exp(-0.5 * ((x * x * z_z) + (z * z * x_x) - (2. * x * z * x_z)) / determinant) / (2. * std::numbers::pi * std::sqrt(determinant));
}

// A highlight that is round about the mirrored ray, as a covariance of the slopes: `width` along the sun's direction, (2 / (V.y + L.y))^2 of it across, where
// a wave turns the ray by only 2 V.H of its own angle (Xu and others, "Anisotropic Spherical Gaussians", 2013).
Vec HighlightWidth(const Vec& view, const Vec& sun, double width) {
  const double up = view[1] + sun[1];
  const double across = width * ((4. / (up * up)) - 1.) / std::max((sun[0] * sun[0]) + (sun[2] * sun[2]), 1e-4);
  return {width + (across * sun[2] * sun[2]), width + (across * sun[0] * sun[0]), -across * sun[0] * sun[2]};
}

double HighlightFresnel(const Vec& view, const Vec& sun, size_t index) { return 0.15 + (HIGHLIGHT_RISES[index] * std::pow(std::max(-Dot(view, sun), 0.), 10.)); }

// The part of the sun's colour that all the waves of a pixel send to `view`: NVIDIA's form. `hers`: with her own seen area.
double WavesLight(const Vec& view, const Vec& sun, const Lobe& lobe, const Highlights& game, bool hers = false) {
  Vec half = {view[0] + sun[0], view[1] + sun[1], view[2] + sun[2]};
  const double length = std::sqrt(Dot(half, half));
  for (double& part : half) part /= length;
  const auto [seen, above] = SeenArea(view, lobe);
  const double shaded = std::max(SeenArea(sun, lobe)[1], 0.) * view[1] / sun[1];
  const double under = 4. * std::max((hers ? view[1] + std::max(above, 0.) : seen) + shaded, 1e-6) * std::pow(half[1], 4.);
  double light = 0.;
  for (size_t index = 0; index < 2; ++index) {
    light += HIGHLIGHT_SHARES[index] * HighlightFresnel(view, sun, index) * (1. + ((Dot(half, sun) - 1.) * HIGHLIGHT_FACING[index])) * game.held[index]
             * SlopeDensity({half[0] / half[1], half[2] / half[1]}, lobe, HighlightWidth(view, sun, game.widths[index])) / under;
  }
  return light;
}

// The same without a form: the integral over the directions of the two highlights, each direction by the waves that mirror it to `view`, also over the level water
// (the shaders turn a ray that goes down up again).
double ExactLight(const Vec& view, const Vec& sun, const Lobe& lobe, const Highlights& game, int rings = 9, int turns = 12) {
  const double level = std::hypot(sun[0], sun[2]);
  const Vec side = {-sun[2] / level, 0., sun[0] / level};
  const Vec up = {(sun[1] * side[2]) - (sun[2] * side[1]), (sun[2] * side[0]) - (sun[0] * side[2]), (sun[0] * side[1]) - (sun[1] * side[0])};
  const double seen = std::max(SeenArea(view, lobe)[0], 1e-6);
  double light = 0.;
  for (size_t index = 0; index < 2; ++index) {
    const double reach = 4.2 * game.sizes[index];
    for (int at = 0; at < rings * turns; ++at) {
      const double angle = ((at / turns) + 0.5) / rings * reach;
      const double turn = ((at % turns) + 0.5) / turns * 2. * std::numbers::pi;
      const double here = Covered(angle, game.sizes[index]) * std::sin(angle) * (reach / rings) * 2. * std::numbers::pi / turns;
      Vec way;
      for (size_t axis = 0; axis < 3; ++axis) {
        way[axis] = (std::cos(angle) * sun[axis]) + (std::sin(angle) * ((std::cos(turn) * side[axis]) + (std::sin(turn) * up[axis])));
      }
      if (way[1] <= 0.) continue;
      for (const double turned : {1., -1.}) {
        const Vec half = {view[0] + way[0], view[1] + (turned * way[1]), view[2] + way[2]};
        const double length = std::sqrt(Dot(half, half));
        const double facing = Dot(half, sun) / length;
        if (half[1] <= 1e-5 || facing <= 0.) continue;
        light += HIGHLIGHT_SHARES[index] * here * SlopeDensity({half[0] / half[1], half[2] / half[1]}, lobe, {}) / (4. * seen * std::pow(half[1] / length, 4.))
                 * HighlightFresnel(view, sun, index) * (1. + ((std::min(facing, 1.) - 1.) * HIGHLIGHT_FACING[index]));
      }
    }
  }
  return light;
}

// How much of the game's highlight a pixel keeps: rt_reflection_blur.hlsli RtRiverLight's share.
double GameShare(const Lobe& lobe) {
  const Vec covariance = Covariance(lobe);
  const double at = std::clamp((1. - covariance[0] - covariance[1] - 0.98) / 0.02, 0., 1.);
  return at * at * (3. - (2. * at));
}

// B16 to B22 and their planted faults.
void GlitterTests() {
  const Highlights game_highlights = GameHighlights([](double value) { return std::log2(value); });
  const Highlights slipped = GameHighlights([](double value) { return std::log(value); });  // P31
  const auto percent = [](size_t part, size_t all) { return 100. * static_cast<double>(part) / static_cast<double>(std::max<size_t>(all, 1)); };
  const auto drawn = [](const auto& targets, size_t at) { return targets[3][at] != Half4{0xBC00, 0xBC00, 0xBC00, 0xBC00}; };

  // What the sun adds to o3 at the view and the sun that are set: the game's and ours, and the words of ours.
  struct Sunlit {
    std::vector<Half4> dark, game, ours;
    std::vector<Words> words;
    [[nodiscard]] double Game(size_t at, size_t channel) const { return Half(game[at][channel]) - Half(dark[at][channel]); }
    [[nodiscard]] double Ours(size_t at, size_t channel) const { return Half(ours[at][channel]) - Half(dark[at][channel]); }
  };
  const auto sunlit = [&](uint32_t hash, double elevation, double azimuth) {
    Sunlit here;
    SetHdrSun(elevation, azimuth, 0., true);
    here.dark = RiverTargets(hash, false, 3)[3];
    SetHdrSun(elevation, azimuth, 1., true);
    here.game = RiverTargets(hash, false, 3)[3];
    here.ours = RiverTargets(hash, true, 3)[3];
    here.words = ReadLobe();
    return here;
  };

  struct Judged {
    size_t far_pixels = 0, right = 0, bright = 0, bright_right = 0;
  };
  const auto passes = [&](const Judged& sum) { return percent(sum.right, sum.far_pixels) >= 99.5 && percent(sum.bright_right, sum.bright) >= 98.; };
  // B16's pixels of a picture.
  const auto judge = [&](const Sunlit& picture) {
    const WaterPlaces places;
    const Vec sun = ToSun();
    struct Pixel {
      size_t at;
      double share, waves;
    };
    std::vector<Pixel> pixels;
    double brightest = 0.;
    for (size_t at = 0; at < picture.words.size(); at += 7) {
      const auto view = ViewFrom(places, at);
      if (picture.words[at][0] == 0 || !view) continue;
      const Lobe lobe = Unpack(picture.words[at]);
      const double share = GameShare(lobe);
      if (share >= 0.999) continue;
      pixels.push_back({at, share, (1. - share) * WavesLight(*view, sun, lobe, game_highlights)});
      brightest = std::max(brightest, pixels.back().waves);
    }
    Judged sum = {.far_pixels = pixels.size()};
    for (const auto& [at, share, waves] : pixels) {
      bool right = true;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double expected = (share * picture.Game(at, channel)) + (waves * SUN_COLOUR[channel]);
        right = right && std::abs(picture.Ours(at, channel) - expected) <= std::max(expected / 100., brightest * SUN_COLOUR[channel] / 500.);
      }
      sum.right += right ? 1 : 0;
      const bool bright = waves > brightest / 100.;
      sum.bright += bright ? 1 : 0;
      sum.bright_right += (bright && right) ? 1 : 0;
    }
    return sum;
  };
  const auto look_ahead = [](double eye, double away) { LookFrom({EYE[0], SURFACE + eye, EYE[2]}, {away * 0.8, -eye, away * 0.6}, SURFACE - 1.5); };
  constexpr std::array<std::array<double, 2>, 2> EYES = {{{30., 300.}, {6., 120.}}};
  scene.SetWater(EYE[0], EYE[2], SURFACE, 3000., 3000.);
  for (const uint32_t hash : builds::SHADERS) {
    for (const auto& [eye, away] : EYES) {
      look_ahead(eye, away);
      for (const double elevation : {40., 25., 10.}) {
        const Judged sum = judge(sunlit(hash, elevation, SUN_AHEAD));
        Bar(sum.far_pixels >= 10000 && sum.bright >= 1000 && passes(sum),
            std::format("B16 {:08X}, eye {:.0f} m, sun {:.0f} degrees: {:.3f} % of {} far pixels have the light of all their waves, {:.2f} % of the {} bright ones", hash, eye, elevation,
                        percent(sum.right, sum.far_pixels), sum.far_pixels, percent(sum.bright_right, sum.bright), sum.bright));
      }
    }
  }

  // B17, the level water's mirror of the view's middle (0.5, -0.8, 0.2).
  const double near_elevation = std::atan2(0.8, std::hypot(0.5, 0.2)) * 180. / std::numbers::pi;
  const double near_azimuth = std::atan2(0.2, 0.5) * 180. / std::numbers::pi;
  struct Near {
    size_t river = 0, floor = 0, right = 0, bright = 0;
  };
  const auto judge_near = [&](uint32_t hash) {
    LookFrom({EYE[0], SURFACE + 1.5, EYE[2]}, {0.5, -0.8, 0.2}, SURFACE - 1.5);
    const Sunlit picture = sunlit(hash, near_elevation, near_azimuth);
    double brightest = 0.;
    for (size_t at = 0; at < picture.words.size(); at += 7) brightest = std::max(brightest, picture.words[at][0] != 0 ? picture.Game(at, 0) : 0.);
    Near sum;
    for (size_t at = 0; at < picture.words.size(); at += 7) {
      if (picture.words[at][0] == 0) continue;
      ++sum.river;
      sum.floor += (GameShare(Unpack(picture.words[at])) > 0.9999) ? 1 : 0;
      sum.right += (std::abs(picture.Ours(at, 0) - picture.Game(at, 0)) <= brightest / 1000.) ? 1 : 0;
      sum.bright += (picture.Game(at, 0) > brightest / 100.) ? 1 : 0;
    }
    return sum;
  };
  for (const uint32_t hash : builds::SHADERS) {
    const Near sum = judge_near(hash);
    Bar(sum.river > 100000 && sum.floor == sum.river && sum.bright >= 1000 && percent(sum.right, sum.river) >= 99.9,
        std::format("B17 {:08X}: {:.3f} % of {} pixels close by have the game's highlight ({} of them bright, {} with the least spread)", hash, percent(sum.right, sum.river), sum.river,
                    sum.bright, sum.floor));
  }

  // B21's pixels: the differences between the card's light of the waves and the exact one, over the light. The integral is finer here: 9 x 12 rays leave a single
  // pixel's light uncertain.
  const auto path_error = [&](const Sunlit& picture) {
    const WaterPlaces places;
    const Vec sun = ToSun();
    double off = 0.;
    double light = 0.;
    for (size_t y = 0; y < H; y += 2) {
      for (size_t x = 1240; x < 2600; x += 24) {
        const size_t at = (y * W) + x;
        const auto place = places.At(static_cast<double>(x) + 0.5, static_cast<double>(y) + 0.5);
        if (!place || picture.words[at][0] == 0) continue;
        const double distance = std::sqrt(Dot(*place, *place));
        if (distance < 100. || distance >= 2000.) continue;
        const Vec view = {-(*place)[0] / distance, -(*place)[1] / distance, -(*place)[2] / distance};
        const Lobe lobe = Unpack(picture.words[at]);
        const double share = GameShare(lobe);
        if (share >= 0.5) continue;
        const double exact = (1. - share) * ExactLight(view, sun, lobe, game_highlights, 20, 36);
        off += std::abs(((picture.Ours(at, 0) - (share * picture.Game(at, 0))) / SUN_COLOUR[0]) - exact);
        light += exact;
      }
    }
    return off / light;
  };

  // B18.
  double hers_off = 0.;
  for (const auto& [eye, away] : EYES) {
    look_ahead(eye, away);
    for (const double elevation : {40., 25., 15., 8.}) {
      const Sunlit picture = sunlit(PLANE, elevation, SUN_AHEAD);
      const WaterPlaces places;
      const Vec sun = ToSun();
      struct Band {
        size_t pixels = 0;
        double share = 0., card = 0., exact = 0., hers = 0.;
      };
      std::array<Band, 3> bands;  // from 100, 200 and 400 m on
      for (size_t y = 0; y < H; ++y) {
        for (size_t x = 1240; x < 2600; x += 8) {
          const size_t at = (y * W) + x;
          const auto place = places.At(static_cast<double>(x) + 0.5, static_cast<double>(y) + 0.5);
          if (!place || picture.words[at][0] == 0) continue;
          const double distance = std::sqrt(Dot(*place, *place));
          if (distance < 100. || distance >= 2000.) continue;
          const Vec view = {-(*place)[0] / distance, -(*place)[1] / distance, -(*place)[2] / distance};
          const Lobe lobe = Unpack(picture.words[at]);
          const double share = GameShare(lobe);
          Band& band = bands[distance < 200. ? 0 : (distance < 400. ? 1 : 2)];
          ++band.pixels;
          band.share += share;
          band.card += (picture.Ours(at, 0) - (share * picture.Game(at, 0))) / SUN_COLOUR[0];
          band.exact += (1. - share) * ExactLight(view, sun, lobe, game_highlights);
          band.hers += (1. - share) * WavesLight(view, sun, lobe, game_highlights, true);
        }
      }
      for (size_t index = 0; index < bands.size(); ++index) {
        const Band& band = bands[index];
        const double share = band.share / static_cast<double>(std::max<size_t>(band.pixels, 1));
        if (index == 2) Bar(band.pixels >= 1000 && share < 0.5, std::format("B18 eye {:.0f} m, sun {:.0f} degrees: {} pixels past 400 m, the game's share {:.2f}", eye, elevation, band.pixels, share));
        if (band.pixels < 1000 || share >= 0.5) continue;
        hers_off = std::max(hers_off, std::abs((band.hers / band.exact) - 1.));
        Bar(std::abs((band.card / band.exact) - 1.) <= 0.1,
            std::format("B18 eye {:.0f} m, sun {:.0f} degrees, from {} m on: {} pixels, the card's light {:.3f} of the exact (with her own seen area {:.2f})", eye, elevation, 100 << index,
                        band.pixels, band.card / band.exact, band.hers / band.exact));
      }
      if (elevation < 20.) {
        const double off = path_error(picture);
        Bar(off <= 0.1, std::format("B21 eye {:.0f} m, sun {:.0f} degrees: pixel by pixel {:.3f} of the light is in another place than the exact", eye, elevation, off));
      }
    }
  }
  Bar(hers_off > 0.1, std::format("B18 planted fault P28 WaveWorks' own V.y (1 + Lambda V), must be red: up to {:.2f} off the exact light", hers_off));

  // B19: how many pixels of ours have the game's bits in the first `targets`.
  struct Same {
    size_t river = 0, same = 0;
  };
  const auto same_as_game = [&](uint32_t hash, size_t targets) {
    const auto once = RiverTargets(hash, false);
    const auto again = RiverTargets(hash, false);
    const auto ours = RiverTargets(hash, true);
    Same sum;
    for (size_t at = 0; at < ours[3].size(); ++at) {
      if (!drawn(once, at)) continue;
      ++sum.river;
      const auto equals = [&](const auto& picture) {
        for (size_t target = 0; target < targets; ++target) {
          if (ours[target][at] != picture[target][at]) return false;
        }
        return true;
      };
      sum.same += (equals(once) || equals(again)) ? 1 : 0;
    }
    return sum;
  };
  struct Case {
    const char* name;
    double elevation, colour;
    bool hdr, deep;
    size_t targets;
  };
  constexpr std::array<Case, 5> CASES = {{{"no sun colour", 25., 0., true, true, 4}, {"the sun under the horizon", -5., 1., true, true, 4}, {"no HDR", 25., 1., false, true, 4},
                                          {"no water over the bed", 25., 1., true, false, 4}, {"the sun and HDR, all but the light", 25., 1., true, true, 3}}};
  for (const uint32_t hash : builds::SHADERS) {
    for (const Case& each : CASES) {
      LookFrom({EYE[0], SURFACE + 6., EYE[2]}, {96., -6., 72.}, SURFACE + (each.deep ? -1.5 : 2.));
      SetHdrSun(each.elevation, SUN_AHEAD, each.colour, each.hdr);
      const Same sum = same_as_game(hash, each.targets);
      Bar(sum.river > 1000000 && percent(sum.same, sum.river) >= 99.9,
          std::format("B19 {:08X}, {}: {:.3f} % of {} pixels have the game's bits", hash, each.name, percent(sum.same, sum.river), sum.river));
    }
  }

  // B20 and P30.
  LookFrom({EYE[0], SURFACE + 300., EYE[2]}, {0.8 * std::cos(40. * std::numbers::pi / 180.), -std::sin(40. * std::numbers::pi / 180.), 0.6 * std::cos(40. * std::numbers::pi / 180.)},
           SURFACE - 1.5);
  SetHdrSun(40., SUN_AHEAD, 1., true);
  const WaterPlaces high_places;
  for (const uint32_t hash : builds::SHADERS) {
    const auto once = RiverTargets(hash, false);
    const auto again = RiverTargets(hash, false);
    frame.flat = true;
    const auto flat = RiverTargets(hash, true);
    frame.flat = false;
    const auto from_waves = RiverTargets(hash, true);
    size_t steep = 0;
    std::array<size_t, 2> same = {};
    for (size_t at = 0; at < flat[3].size(); at += 7) {
      const auto view = ViewFrom(high_places, at);
      if (!drawn(once, at) || !view || (*view)[1] < 0.4001) continue;
      ++steep;
      const auto equals = [&](const auto& ours, const auto& picture) { return std::ranges::all_of(std::array{0, 1, 2, 3}, [&](int target) { return ours[target][at] == picture[target][at]; }); };
      same[0] += (equals(flat, once) || equals(flat, again)) ? 1 : 0;
      same[1] += (equals(from_waves, once) || equals(from_waves, again)) ? 1 : 0;
    }
    Bar(steep >= 100000 && percent(same[0], steep) >= 99.9, std::format("B20 {:08X}, Flatter Waves: {:.3f} % of {} pixels have the game's bits", hash, percent(same[0], steep), steep));
    Bar(percent(same[1], steep) < 99.9, std::format("B20 {:08X} planted fault P30 From Waves' build in its place, must be red: {:.3f} % have the game's bits", hash, percent(same[1], steep)));
  }

  // B22.
  for (const uint32_t hash : builds::SHADERS) {
    const auto& shader = *std::ranges::find(WATERS, hash, &water::WaterShader::hash);
    const auto light = water::PatchWaterLight(GameCode(game_folder, hash), shader);
    const auto with_normal = (light.empty() ? light : water::PatchWaveNormal(light, shader.bend));
    const auto code = (with_normal.empty() ? with_normal : water::PatchWaterWidths(with_normal, shader, false));
    ComPtr<ID3D11PixelShader> made;
    Bar(!code.empty() && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, made.GetAddressOf())),
        std::format("B22 {:08X}: From Waves' build on the shader with the caustics and the wave's normal in it", hash));
  }

  // Faults in the shader itself, the plane's.
  const auto bits = [](double value) { return std::bit_cast<uint32_t>(static_cast<float>(value)); };
  const auto patched = water::PatchWaterWidths(builds::internal::codes[PLANE], *std::ranges::find(WATERS, PLANE, &water::WaterShader::hash), false);
  Must(patched.empty() ? E_FAIL : S_OK, "the plane's build of From Waves");
  auto& build = builds::internal::runtime.builds[0][PLANE];
  // `change` gets the tokens and the place of the block's two lights (HELD), of its two widths (WIDTHS) and of its first number (.999); it says whether it found its place.
  const auto with_fault = [&](const auto& change, const auto& measured) {
    auto program = twattila::dxbc::Read(patched);
    auto& tokens = program.tokens;
    const auto pair_at = [&](const std::array<double, 2>& pair) {
      size_t found = 0;
      for (size_t at = 0; at + 1 < tokens.size(); ++at) {
        const bool here = std::abs((std::bit_cast<float>(tokens[at]) / pair[0]) - 1.) < 1e-3 && std::abs((std::bit_cast<float>(tokens[at + 1]) / pair[1]) - 1.) < 1e-3;
        if (here && found == 0) found = at;
      }
      return found;
    };
    const size_t held_at = pair_at(game_highlights.held);
    const size_t widths_at = pair_at(game_highlights.widths);
    const auto first = static_cast<size_t>(std::ranges::find(tokens, bits(0.999)) - tokens.begin());
    if (held_at == 0 || widths_at == 0 || first >= widths_at || !change(&tokens, held_at, widths_at, first)) {
      Bar(false, "a planted fault does not find its place in the shader");
      return;
    }
    const auto code = twattila::dxbc::Write(patched, program);
    ComPtr<ID3D11PixelShader> faulted;
    Must(device->CreatePixelShader(code.data(), code.size(), nullptr, faulted.GetAddressOf()), "a planted fault");
    const auto kept = std::exchange(build, faulted);
    measured();
    build = kept;
  };
  using Tokens = std::vector<uint32_t>;
  const auto far_fault = [&](const char* name, double elevation = 25.) {
    return [&, name, elevation] {
      look_ahead(6., 120.);
      const Judged sum = judge(sunlit(PLANE, elevation, SUN_AHEAD));
      Bar(!passes(sum), std::format("B16 planted fault {}, must be red: {:.3f} % of {} far pixels, {:.2f} % of the {} bright ones", name, percent(sum.right, sum.far_pixels),
                                    sum.far_pixels, percent(sum.bright_right, sum.bright), sum.bright));
    };
  };
  // The two widths and, behind them, their negated pair.
  const auto set_widths = [&](Tokens* tokens, size_t widths_at, const std::array<double, 2>& widths) {
    size_t changed = 0;
    for (size_t at = widths_at; at < std::min(widths_at + 32, tokens->size()); ++at) {
      const float here = std::bit_cast<float>((*tokens)[at]);
      for (size_t index = 0; index < 2; ++index) {
        if (std::abs((std::abs(here) / game_highlights.widths[index]) - 1.) > 1e-3) continue;
        (*tokens)[at] = bits(std::copysign(widths[index], here));
        ++changed;
      }
    }
    return changed == 6;
  };
  with_fault([&](Tokens* tokens, size_t, size_t widths_at, size_t) { return set_widths(tokens, widths_at, {0., 0.}); }, far_fault("P25 the highlights' widths left out"));
  with_fault([](Tokens* tokens, size_t held_at, size_t, size_t first) {
    // -c0 of lighting_VS_PS, wherever the block reads it: c0.
    const UINT slot = std::ranges::find(WATERS, PLANE, &water::WaterShader::hash)->lighting_slot;
    size_t turned = 0;
    for (size_t at = first; at < held_at; ++at) {
      if (((*tokens)[at] & 0xFFFFF00Fu) != 0x80208006u || (*tokens)[at + 1] != 0x41u || (*tokens)[at + 2] != slot || (*tokens)[at + 3] != 0) continue;
      (*tokens)[at + 1] = 0x1u;
      ++turned;
    }
    return turned >= 4;
  }, far_fault("P26 the sun's direction not turned round"));
  with_fault([&](Tokens* tokens, size_t held_at, size_t widths_at, size_t) {
    for (size_t index = 0; index < 2; ++index) (*tokens)[held_at + index] = bits(slipped.held[index]);
    return set_widths(tokens, widths_at, slipped.widths);
  }, far_fault("P31 the highlights by a natural logarithm"));
  with_fault([](Tokens* tokens, size_t held_at, size_t, size_t) {
    // and rS.x, rS.x, rQ.q / or rQ.q, rQ.q, rS.z: rQ.q in rS.z's place
    for (size_t at = held_at; at + 13 < tokens->size(); ++at) {
      if ((*tokens)[at] != (twattila::dxbc::OP_AND | (7u << 24)) || (*tokens)[at + 7] != (twattila::dxbc::OP_OR | (7u << 24)) || (*tokens)[at + 2] != (*tokens)[at + 13]) continue;
      (*tokens)[at + 12] = (*tokens)[at + 10];
      (*tokens)[at + 13] = (*tokens)[at + 11];
      return true;
    }
    return false;
  }, far_fault("P32 the block only where the game's one wave looks at the sun", 10.));
  with_fault([&](Tokens* tokens, size_t held_at, size_t, size_t first) {
    // 4 / (V.y + L.y)^2 - 1: both numbers to 0
    const auto four = std::find(tokens->begin() + static_cast<ptrdiff_t>(first), tokens->begin() + static_cast<ptrdiff_t>(held_at), bits(4.));
    const auto one = std::find(four, tokens->begin() + static_cast<ptrdiff_t>(held_at), bits(-1.));
    if (one == tokens->begin() + static_cast<ptrdiff_t>(held_at)) return false;
    *four = *one = 0;
    return true;
  }, [&] {
    look_ahead(6., 120.);
    const double off = path_error(sunlit(PLANE, 15., SUN_AHEAD));
    Bar(off > 0.1, std::format("B21 planted fault P33 the highlights as wide across the sun's direction as along it, must be red: {:.3f}", off));
  });
  with_fault([&](Tokens* tokens, size_t held_at, size_t, size_t) {
    const auto slope = std::find(tokens->begin() + static_cast<ptrdiff_t>(held_at), tokens->end(), bits(-50.));
    if (slope == tokens->end()) return false;
    *slope = bits(-1e9);
    return true;
  }, [&] {
    const Near sum = judge_near(PLANE);
    Bar(percent(sum.right, sum.river) < 99.9, std::format("B17 planted fault P27 the game's share taken as 0, must be red: {:.3f} % of {} pixels", percent(sum.right, sum.river), sum.river));
  });
  with_fault([](Tokens* tokens, size_t held_at, size_t, size_t) {
    const UINT slot = std::ranges::find(WATERS, PLANE, &water::WaterShader::hash)->lighting_slot;
    for (size_t at = held_at; at + 2 < tokens->size(); ++at) {
      if ((*tokens)[at] != 0x0020800Au || (*tokens)[at + 1] != slot || (*tokens)[at + 2] != 11 || (*tokens)[at - 1] != 0) continue;
      (*tokens)[at - 1] = std::bit_cast<uint32_t>(-1.f);  // -1 < g_hdr_on: always
      return true;
    }
    return false;
  }, [&] {
    look_ahead(6., 120.);
    SetHdrSun(25., SUN_AHEAD, 1., false);
    const Same sum = same_as_game(PLANE, 4);
    Bar(percent(sum.same, sum.river) < 99.9, std::format("B19 planted fault P29 HDR not asked, must be red: {:.3f} % of {} pixels have the game's bits", percent(sum.same, sum.river), sum.river));
  });
  scene.SetSun(45., 40.);
  scene.SetWater(EYE[0], EYE[2], SURFACE);
}

void NotTakenTests() {
  // Without targets 5 to 7: the views for writing take the places of targets 4 up, and a uint target can not be blended (the add-on's own blend states leave 5 to 7 out).
  scene.bind_more = BindInputs;
  LookFrom(EYE, {0.81, -0.36, -0.47}, SURFACE - 1.5);
  const auto blend_state = [](bool independent, bool first, bool last, UINT8 last_mask) {
    D3D11_BLEND_DESC desc = {.IndependentBlendEnable = independent ? TRUE : FALSE};
    for (auto& target : desc.RenderTarget) {
      target = {.BlendEnable = FALSE, .SrcBlend = D3D11_BLEND_SRC_ALPHA, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
    }
    desc.RenderTarget[0].BlendEnable = first ? TRUE : FALSE;
    desc.RenderTarget[4].BlendEnable = last ? TRUE : FALSE;
    desc.RenderTarget[4].RenderTargetWriteMask = last_mask;
    ComPtr<ID3D11BlendState> state;
    Must(device->CreateBlendState(&desc, state.GetAddressOf()), "a blend state");
    return state;
  };
  const auto storage = Texture(W, H, DXGI_FORMAT_R32_UINT, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> writes;
  Must(device->CreateUnorderedAccessView(storage.Get(), nullptr, writes.GetAddressOf()), "a view for writing");
  struct Case {
    const char* name;
    ComPtr<ID3D11BlendState> blend;
    bool writes;
    bool taken;
  };
  for (const Case& each : {Case{"blending on", blend_state(false, true, false, D3D11_COLOR_WRITE_ENABLE_ALL), false, false},
                           Case{"its own fifth target without green", blend_state(true, false, false, D3D11_COLOR_WRITE_ENABLE_RED), false, false},
                           Case{"a view for writing bound", nullptr, true, false},
                           Case{"blending on the first target alone", blend_state(true, true, false, D3D11_COLOR_WRITE_ENABLE_ALL), false, true}}) {
    NextFrame();
    Bind(PLANE);
    if (each.blend) context->OMSetBlendState(each.blend.Get(), nullptr, UINT_MAX);
    if (each.writes) {
      context->OMSetRenderTargetsAndUnorderedAccessViews(D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL, nullptr, nullptr, 4, 1, writes.GetAddressOf(), nullptr);
    }
    const Bound before = NowBound();
    const bool taken = builds::internal::TakeDraw(context.Get(), PLANE);
    const bool untouched = NowBound() == before;
    context->Draw(6, 0);
    if (taken) builds::internal::PutBack(context.Get());
    Bar(taken == each.taken && untouched != taken && NowBound() == before && builds::Written(frame.number) == taken,
        std::format("B11 {}: {}, its bindings {} after it", each.name, taken ? "taken" : "not taken", NowBound() == before ? "stand" : "do NOT stand"));
  }
  scene.bind_more = BindStanding;
}

// What Flatter Waves makes of a wave (`wave`, `view`: of length 1), in double [NV: Godot fork 49a825d shaders/raytracing/brdf_inc.glsl:1005
// clampShadingNormal over the level water].
Vec Flattened(const Vec& view, const Vec& wave, double threshold) {
  if (view[1] >= threshold) return wave;
  const double share = std::max(view[1], 0.) / threshold;
  const Vec mixed = {share * wave[0], 1. + (share * (wave[1] - 1.)), share * wave[2]};
  const double length = std::sqrt(Dot(mixed, mixed));
  return {mixed[0] / length, mixed[1] / length, mixed[2] / length};
}

// The normal in the first word.
Vec NormalOf(const Words& words) {
  const double x = (static_cast<double>(words[0] & 0xFFFFu) - 32768.) / 32767.;
  const double z = (static_cast<double>(words[0] >> 16) - 32768.) / 32767.;
  return {x, std::sqrt(std::max(1. - (x * x) - (z * z), 0.)), z};
}

// The view mirrored by `normal`, turned up at the level water; and whether it had to be.
std::pair<Vec, bool> RayOff(const Vec& view, const Vec& normal) {
  const double twice = 2. * Dot(view, normal);
  const double up = (twice * normal[1]) - view[1];
  return {Vec{(twice * normal[0]) - view[0], std::abs(up), (twice * normal[2]) - view[2]}, up < 0.};
}

constexpr uint32_t ONE_WAVE = 0x200000;  // Flatter Waves' second word: no spread

// F1 to F3.
void FlatTests() {
  constexpr std::array<double, 3> THRESHOLDS = {0.4, 0.2, 0.};  // NVIDIA's; FF1's; FF2: the game's own wave
  struct Judged {
    size_t river = 0, steep = 0, low = 0;                // pixels: all, seen at .4 or steeper, lower
    std::array<size_t, 3> off = {};                      // of all: further than .001 off the normal by each threshold
    double worst = 0.;                                   // by NVIDIA's
    size_t spread = 0;                                   // of all: a second word that is not ONE_WAVE
    size_t as_game = 0, bed_as_game = 0, half_as_hers = 0;  // of the steep: all four targets; of the low: o1 and o2; o0
    bool bound = true;
  };
  const auto judge = [&](uint32_t hash, double degrees, Judged* sum) {
    const double down = degrees * std::numbers::pi / 180.;
    LookFrom({EYE[0], SURFACE + 3., EYE[2]}, {0.8 * std::cos(down), -std::sin(down), 0.6 * std::cos(down)}, SURFACE - 1.5);
    const auto texels = [&](bool ours) {
      NextFrame();
      Bind(hash);
      context->PSSetShaderResources(water::WATER_SLOPES_SLOT, 1, scene.white.GetAddressOf());  // what the game might have there
      context->PSSetShaderResources(water::WATER_SQUARES_SLOT, 1, scene.black.GetAddressOf());
      ClearTargets(-1.f);
      const Bound before = NowBound();
      const bool taken = ours && builds::internal::TakeDraw(context.Get(), hash);
      const Bound during = NowBound();
      context->Draw(6, 0);
      if (taken) builds::internal::PutBack(context.Get());
      if (ours) sum->bound = sum->bound && taken && during.views == before.views && during.sampler == before.sampler && NowBound() == before;
      std::array<std::vector<Half4>, 4> read;
      std::ranges::transform(scene.targets, read.begin(), [](const auto& target) { return Read<Half4>(target.Get()); });
      return read;
    };
    const auto once = texels(false);
    const auto again = texels(false);
    frame.flat = true;
    const auto ours = texels(true);
    frame.flat = false;
    const auto words = ReadLobe();
    const auto waves = OwnWaves(hash);
    const WaterPlaces places;
    for (size_t at = 0; at < words.size(); at += 7) {
      const auto view = ViewFrom(places, at);
      if (Half(waves[at][3]) != 1.f || !view) continue;
      ++sum->river;
      sum->spread += (words[at][1] != ONE_WAVE) ? 1 : 0;
      const double x = Half(waves[at][0]);
      const double z = Half(waves[at][2]);
      const Vec wave = {x, std::sqrt(std::max(1. - (x * x) - (z * z), 0.)), z};
      const Vec normal = NormalOf(words[at]);
      for (size_t index = 0; index < THRESHOLDS.size(); ++index) {
        const Vec expected = Flattened(*view, wave, THRESHOLDS[index]);
        const double off = std::max(std::abs(expected[0] - normal[0]), std::abs(expected[2] - normal[2]));
        sum->off[index] += (off > 0.001) ? 1 : 0;
        if (index == 0) sum->worst = std::max(sum->worst, off);
      }
      if (std::abs((*view)[1] - 0.4) < 1e-4) continue;  // either side, by the last bit
      const auto as_game = [&](std::initializer_list<size_t> targets) {
        const auto equals = [&](const auto& picture) { return std::ranges::all_of(targets, [&](size_t target) { return ours[target][at] == picture[target][at]; }); };
        return equals(once) || equals(again);
      };
      if ((*view)[1] >= 0.4) {
        ++sum->steep;
        sum->as_game += as_game({0, 1, 2, 3}) ? 1 : 0;
        continue;
      }
      ++sum->low;
      sum->bed_as_game += as_game({1, 2}) ? 1 : 0;
      // The shaders store the half vector of the view and the ray over its largest part.
      const auto [ray, turned] = RayOff(*view, normal);
      const Vec half = {(*view)[0] + ray[0], (*view)[1] + ray[1], (*view)[2] + ray[2]};
      const double largest = std::max({std::abs(half[0]), std::abs(half[1]), std::abs(half[2])});
      double half_off = std::abs(Half(ours[0][at][3]) - Half(once[0][at][3]));
      for (size_t axis = 0; axis < 3; ++axis) half_off = std::max(half_off, std::abs((half[axis] / largest * 0.5) + 0.5 - Half(ours[0][at][axis])));
      sum->half_as_hers += (half_off <= 1.5 / 255.) ? 1 : 0;
    }
  };
  const auto share = [](size_t part, size_t all) { return 100. * static_cast<double>(part) / static_cast<double>(std::max<size_t>(all, 1)); };
  std::array<size_t, 3> all_off = {};
  for (const uint32_t hash : builds::SHADERS) {
    Judged sum;
    for (const double degrees : {60., 23., 10., 3.}) judge(hash, degrees, &sum);
    for (size_t index = 0; index < all_off.size(); ++index) all_off[index] += sum.off[index];
    Bar(sum.steep >= 100000 && sum.low >= 100000 && sum.off[0] == 0 && sum.spread == 0,
        std::format("F1 {:08X}: of {} pixels ({} seen at .4 or steeper, {} lower) {} have another normal than NVIDIA's (at most {:.5f} off), {} a spread", hash, sum.river, sum.steep, sum.low,
                    sum.off[0], sum.worst, sum.spread));
    Bar(share(sum.as_game, sum.steep) >= 99.9 && share(sum.bed_as_game, sum.low) >= 99.9 && share(sum.half_as_hers, sum.low) >= 99.9,
        std::format("F2 {:08X}: {:.3f} % of the steep pixels have the game's bits; of the lower {:.3f} % its bed's wave and material, {:.3f} % the half vector of hers", hash,
                    share(sum.as_game, sum.steep), share(sum.bed_as_game, sum.low), share(sum.half_as_hers, sum.low)));
    Bar(sum.bound, std::format("F3 {:08X}: taken, no moments and no sampler bound for it, every binding back after it: {}", hash, sum.bound ? "yes" : "NO"));
  }
  Bar(all_off[1] > 1000, std::format("F1 planted fault FF1 a threshold of .2, must be red: {} pixels off it", all_off[1]));
  Bar(all_off[2] > 1000, std::format("F1 planted fault FF2 the game's own wave in the words, must be red: {} pixels off it", all_off[2]));

  // FF3: the game's wave copied behind the patch, not before it: the bed is bent by hers.
  {
    const auto& code = builds::internal::codes[PLANE];
    const auto patched = water::PatchFlatWaves(code, *std::ranges::find(WATERS, PLANE, &water::WaterShader::hash));
    Must(patched.empty() ? E_FAIL : S_OK, "the plane's build of Flatter Waves");
    auto program = twattila::dxbc::Read(patched);
    auto& tokens = program.tokens;
    uint32_t game = 0;  // the temporary it is copied to: the first of the patch's three, the last three
    size_t copy = 0;
    bool moved = false;
    for (size_t at = 2; at < tokens.size() && !moved; at += twattila::dxbc::Length(tokens, at)) {
      const uint32_t opcode = tokens[at] & 0x7FF;
      if (opcode == twattila::dxbc::OP_DCL_TEMPS) game = tokens[at + 1] - 3;
      if (opcode == twattila::dxbc::OP_MOV && copy == 0 && tokens[at + 2] == game) copy = at;
      if (opcode != twattila::dxbc::OP_MOVC || copy == 0) continue;
      const auto first = tokens.begin() + static_cast<ptrdiff_t>(copy);
      std::rotate(first, first + static_cast<ptrdiff_t>(twattila::dxbc::Length(tokens, copy)), tokens.begin() + static_cast<ptrdiff_t>(at + twattila::dxbc::Length(tokens, at)));
      moved = true;
    }
    const auto late_code = twattila::dxbc::Write(patched, program);
    ComPtr<ID3D11PixelShader> late;
    Must(device->CreatePixelShader(late_code.data(), late_code.size(), nullptr, late.GetAddressOf()), "a planted fault");
    auto& build = builds::internal::runtime.builds[1][PLANE];
    const auto kept = std::exchange(build, late);
    Judged sum;
    judge(PLANE, 10., &sum);
    build = kept;
    Bar(moved && share(sum.bed_as_game, sum.low) < 99.9,
        std::format("F2 planted fault FF3 the bed bent by the flatter wave, must be red: {:.3f} % have the game's", share(sum.bed_as_game, sum.low)));
  }

  // The row's two choices in turns, a frame each.
  const auto chosen = [&](bool flat) {
    NextFrame();
    ClearTargets();
    frame.flat = flat;
    const bool taken = DrawRiver(PLANE);
    frame.flat = false;
    if (!taken) Bar(false, "F3: the plane's draw is not taken");
    return ReadLobe();
  };
  const auto from_waves = chosen(false);
  const auto flatter = chosen(true);
  const auto from_waves_again = chosen(false);
  size_t river = 0, same = 0;
  std::array<size_t, 2> one_wave = {};
  for (size_t at = 0; at < flatter.size(); ++at) {
    if (flatter[at][0] == 0) continue;
    ++river;
    same += (from_waves[at] == from_waves_again[at]) ? 1 : 0;
    one_wave[0] += (from_waves[at][1] == ONE_WAVE) ? 1 : 0;
    one_wave[1] += (flatter[at][1] == ONE_WAVE) ? 1 : 0;
  }
  Bar(river > 100000 && share(same, river) >= 99.9 && one_wave == std::array<size_t, 2>{0, river},
      std::format("F3 From Waves, Flatter Waves, From Waves: {} river pixels, {} and {} say one wave, the third frame has {:.3f} % of the first's words", river, one_wave[0], one_wave[1],
                  share(same, river)));
  Bar(one_wave[0] != river, "F3 planted fault FF4 the choice not handed to the frame (the first frame judged as Flatter Waves), must be red");
}

// A water_builds.hpp as B24 asks it: the product's, or a copy with a planted fault in it (water_builds_faults.hpp, written by run.ps1).
struct Builds {
  void (*start)();  // the test's frame for its host
  bool (*take)(ID3D11DeviceContext*, uint32_t);
  void (*put_back)(ID3D11DeviceContext*);
  void (*present)();
};
#define TW_BUILDS_OF(space)                                                                                                                    \
  Builds {                                                                                                                                     \
    .start = [] { space::host = {.frame = [] { return std::bit_cast<space::Frame>(frame); }, .before_shared_writes = [](ID3D11DeviceContext*) {}}; }, \
    .take = space::internal::TakeDraw, .put_back = space::internal::PutBack, .present = space::OnPresent                                       \
  }


// The five river shaders as the game's device gets them, and what stands at their draws: for every test after it.
void MakeAsTheGame() {
  const std::string order = made_by_the_game::OrderFault(source_folder);
  Bar(order.empty(), "B24 the test's order of the patches is the add-on's: " + (order.empty() ? std::string("yes") : order));
  Must(standing.Make(device.Get(), W, H) ? S_OK : E_FAIL, "the drawn surface's targets");
  made_by_the_game::Start({.waters = WATERS});  // the rivers have no row in RENDER_SCALE_READS
  mock::Device game_device;
  game_device.native = device;
  for (const uint32_t hash : builds::SHADERS) {
    const auto made = made_by_the_game::Make(&game_device, GameCode(game_folder, hash), reshade::api::pipeline_stage::pixel_shader, hash,
                                             {builds::OnInitWater, faults_p34::OnInitWater, faults_p35::OnInitWater, faults_p36::OnInitWater, faults_p37::OnInitWater});
    const bool shadowed = std::ranges::find(twattila::forward_shadows::BATTLE_WATER, hash) != twattila::forward_shadows::BATTLE_WATER.end();
    using namespace made_by_the_game;
    Bar(made.patched[FOG_STRENGTH] == std::ranges::binary_search(twattila::fog_layers::LAYERS, hash) && made.patched[SUN_SHADOW] == shadowed && made.patched[WATER] && !made.patched[GRASS] && made.patched[DRAWN_SURFACE],
        std::format("B24 {:08X} as the game gets it: fog strength {}, render scale {}, sun shadow {}, water {}, grass {}, drawn surface {}", hash, made.patched[FOG_STRENGTH],
                    made.patched[RENDER_SCALE], made.patched[SUN_SHADOW], made.patched[WATER], made.patched[GRASS], made.patched[DRAWN_SURFACE]));
    Must(device->CreatePixelShader(made.code.data(), made.code.size(), nullptr, scene.pixels[hash].ReleaseAndGetAddressOf()), "a river shader as the game gets it");
  }
  scene.bind_more = BindStanding;
}

void MadeByTheGameTests() {
  constexpr std::array<uint32_t, 2> CLEARED = {7, std::bit_cast<uint32_t>(7.f)};  // the face's word, both parts of the depths
  struct Judged {
    bool taken = false, words = false, put_back = false;
    size_t river = 0;
    double surface = 0.;  // the river's pixels with the game's build's bits in 5 and 7, in per cent; 100 where they are not bound
    [[nodiscard]] bool Right() const { return taken && words && put_back && river > 1000000 && surface >= 99.9; }
  };
  const auto judge = [&](const Builds& of, uint32_t hash, bool flat, bool bound) {
    scene.bind_more = (bound ? BindStanding : BindInputs);
    Judged sum;
    const auto drawn = [&](bool ours) {
      of.present();
      ++frame.number;
      frame.flat = flat;
      ClearTargets();
      constexpr std::array<float, 4> SEVEN = {7.f, 7.f, 7.f, 7.f};
      for (const auto& target : standing.targets) context->ClearRenderTargetView(target.Get(), SEVEN.data());
      Bind(hash);
      const Bound before = NowBound();
      const bool taken = ours && of.take(context.Get(), hash);
      context->Draw(6, 0);
      if (taken) of.put_back(context.Get());
      frame.flat = false;
      if (ours) {
        sum.taken = taken;
        sum.put_back = NowBound() == before;
      }
      return std::pair{Read<uint32_t>(standing.targets[0].Get()), Read<std::array<uint32_t, 2>>(standing.targets[2].Get())};
    };
    const auto [game_face, game_depths] = drawn(false);
    const auto [face, depths] = drawn(true);
    if (!sum.taken) return sum;
    const auto words = ReadLobe();
    const auto waves = OwnWaves(hash);
    if (flat) {
      const WaterPlaces places;
      size_t judged = 0, right = 0;
      for (size_t at = 0; at < words.size(); at += 7) {
        const auto view = ViewFrom(places, at);
        if (Half(waves[at][3]) != 1.f || !view) continue;
        ++judged;
        const double x = Half(waves[at][0]);
        const double z = Half(waves[at][2]);
        const Vec expected = Flattened(*view, {x, std::sqrt(std::max(1. - (x * x) - (z * z), 0.)), z}, 0.4);
        const Vec normal = NormalOf(words[at]);
        right += (words[at][1] == ONE_WAVE && std::max(std::abs(expected[0] - normal[0]), std::abs(expected[2] - normal[2])) <= 0.001) ? 1 : 0;
      }
      sum.words = judged > 100000 && right == judged;
    } else {
      sum.words = JudgeNear(words, waves).Right();
    }
    size_t same = 0;
    for (size_t at = 0; at < words.size(); ++at) {
      if (words[at][0] == 0) continue;
      ++sum.river;
      const bool written = face[at] != CLEARED[0] && depths[at] != std::array{CLEARED[1], CLEARED[1]};
      same += (!bound || (written && face[at] == game_face[at] && depths[at] == game_depths[at])) ? 1 : 0;
    }
    sum.surface = 100. * static_cast<double>(same) / static_cast<double>(std::max<size_t>(sum.river, 1));
    return sum;
  };
  const auto told = [](const Judged& sum) {
    return std::format("{}, its words {}, {:.3f} % of {} pixels have the game's surface, the bindings {}", sum.taken ? "taken" : "NOT taken", sum.words ? "right" : "NOT right", sum.surface,
                       sum.river, sum.put_back ? "stand" : "do NOT stand");
  };
  struct Fault {
    const char* name;
    Builds builds;
    bool (*red)(const Judged&);  // the part of the row it must turn red
  };
  const std::array<Fault, 4> faults = {{
      {"P34 the bytes kept as handed over", TW_BUILDS_OF(faults_p34), [](const Judged& sum) { return !sum.taken; }},
      {"P35 targets 5 to 7 asked to be empty", TW_BUILDS_OF(faults_p35), [](const Judged& sum) { return !sum.taken; }},
      {"P36 the build without the drawn surface's targets", TW_BUILDS_OF(faults_p36), [](const Judged& sum) { return sum.taken && sum.surface < 99.9; }},
      {"P37 four targets put back", TW_BUILDS_OF(faults_p37), [](const Judged& sum) { return sum.taken && !sum.put_back; }},
  }};
  for (const auto& fault : faults) fault.builds.start();
  for (const bool flat : {false, true}) {
    if (flat) {
      const double down = 10. * std::numbers::pi / 180.;
      LookFrom({EYE[0], SURFACE + 3., EYE[2]}, {0.8 * std::cos(down), -std::sin(down), 0.6 * std::cos(down)}, SURFACE - 1.5);
    } else {
      LookNear();
    }
    const char* const choice = (flat ? "Flatter Waves" : "From Waves");
    for (const uint32_t hash : builds::SHADERS) {
      for (const bool bound : {true, false}) {
        const Judged sum = judge(TW_BUILDS_OF(builds), hash, flat, bound);
        Bar(sum.Right(), std::format("B24 {:08X}, {}, targets 5 to 7 {}: {}", hash, choice, bound ? "bound" : "not bound", told(sum)));
      }
    }
    for (const auto& fault : faults) {
      const Judged sum = judge(fault.builds, PLANE, flat, true);
      Bar(fault.red(sum), std::format("B24 planted fault {}, {}, must be red: {}", fault.name, choice, told(sum)));
    }
  }
  scene.bind_more = BindStanding;
}

bridge_ns::Texture Storage(DXGI_FORMAT format) {
  bridge_ns::Texture storage;
  storage.texture = Texture(W, H, format, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
  storage.srv = ViewOf(storage.texture.Get());
  Must(device->CreateUnorderedAccessView(storage.texture.Get(), nullptr, storage.uav.GetAddressOf()), "a view for writing");
  return storage;
}

struct Guides {
  std::vector<uint32_t> diffuse, specular;
  std::vector<uint64_t> normals;
  std::vector<uint8_t> roughness;
  std::vector<uint16_t> hit_distance;
  bool operator==(const Guides&) const = default;
};

void GuidesTests(const fs::path& parents_guides) {
  auto& bridge = bridge_ns::bridge;
  bridge.width = W;
  bridge.height = H;
  bridge.input_width = W;
  bridge.input_height = H;
  bridge.guides = true;
  bridge.diffuse_albedo = Storage(DXGI_FORMAT_R8G8B8A8_UNORM);
  bridge.specular_albedo = Storage(DXGI_FORMAT_R8G8B8A8_UNORM);
  bridge.normals = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.roughness = Storage(DXGI_FORMAT_R8_UNORM);
  bridge.rr_hit_distance = Storage(DXGI_FORMAT_R16_FLOAT);
  bridge.hit_distance_fill = true;
  auto& runtime = aa::internal::runtime;
  runtime.objects.device = device;
  const aa::internal::GuidesCamera no_camera;
  runtime.objects.guides_camera = Constants(&no_camera, sizeof(no_camera));
  auto now_guides = ComputeShader(__aa_rr_guides_models.data(), __aa_rr_guides_models.size());
  auto before_guides = now_guides;
  if (!parents_guides.empty()) {
    const auto code = Load<uint8_t>(parents_guides);
    before_guides = ComputeShader(code.data(), code.size());
  }
  runtime.render_width = runtime.display_width = W;
  runtime.render_height = runtime.display_height = H;
  runtime.settings.water_guide = aa::WATER_GUIDE_NVIDIA;
  runtime.frame = 5;
  runtime.objects.guides_frame = 5;

  scene.SetWater(EYE[0], EYE[2], SURFACE, 3000., 3000.);
  const auto look = [&](double up, const Vec& way) {
    LookFrom({EYE[0], SURFACE + up, EYE[2]}, way, SURFACE - 1.5);
    std::copy_n(scene.camera.begin() + (21 * 4), 16, runtime.camera.inverse_view_projection.begin());
    runtime.camera.position = scene.seen.position;
  };
  look(30., {240., -30., 180.});
  const auto hull_code = Compile("struct Targets { float4 a : SV_Target0; float4 b : SV_Target1; float4 c : SV_Target2; float4 d : SV_Target3; };"
                                 "Targets main() { Targets o; o.a = float4(0.5, 1, 0.5, 0.3); o.b = float4(0.4, 0.3, 0.2, 0.04); o.c = float4(0.1, 0.1, 0.1, 0); o.d = 0; return o; }",
                                 "ps_5_0");
  ComPtr<ID3D11PixelShader> hull;
  Must(device->CreatePixelShader(hull_code->GetBufferPointer(), hull_code->GetBufferSize(), nullptr, hull.GetAddressOf()), "the hull");
  constexpr D3D11_RASTERIZER_DESC CUT = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE, .ScissorEnable = TRUE};
  ComPtr<ID3D11RasterizerState> cut;
  Must(device->CreateRasterizerState(&CUT, cut.GetAddressOf()), "a state");
  constexpr D3D11_RECT HULL = {500, 1200, 1300, 1900};
  constexpr D3D11_RECT SEA_RECT = {2000, 1300, 3200, 2000};
  const auto inside = [](const D3D11_RECT& rect, size_t at) {
    const auto x = static_cast<LONG>(at % W);
    const auto y = static_cast<LONG>(at / W);
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
  };
  const auto draw = [&] {
    NextFrame();
    ClearTargets();
    if (!DrawRiver(0x2E9F5935)) Bar(false, "B8: the river's draw is not taken");
    Bind(PLANE);
    context->PSSetShader(hull.Get(), nullptr, 0);
    context->RSSetState(cut.Get());
    context->RSSetScissorRects(1, &HULL);
    context->Draw(6, 0);
    Bind(SEA);
    context->RSSetState(cut.Get());
    context->RSSetScissorRects(1, &SEA_RECT);
    context->Draw(6, 0);
    context->ClearState();
  };
  const auto guides = [&](const ComPtr<ID3D11ComputeShader>& shader) {
    runtime.objects.rr_guides = shader;
    for (const auto* texture : {&bridge.diffuse_albedo, &bridge.specular_albedo, &bridge.normals, &bridge.roughness, &bridge.rr_hit_distance}) {
      constexpr std::array<float, 4> NONE = {0.25f, 0.25f, 0.25f, 0.25f};
      context->ClearUnorderedAccessViewFloat(texture->uav.Get(), NONE.data());
    }
    aa::RewriteGuidesFrom(context.Get(), {gbuffer.views[0].Get(), gbuffer.views[1].Get(), gbuffer.views[2].Get()});
    return Guides{.diffuse = Read<uint32_t>(bridge.diffuse_albedo.uav.Get()), .specular = Read<uint32_t>(bridge.specular_albedo.uav.Get()),
                  .normals = Read<uint64_t>(bridge.normals.uav.Get()), .roughness = Read<uint8_t>(bridge.roughness.uav.Get()),
                  .hit_distance = Read<uint16_t>(bridge.rr_hit_distance.uav.Get())};
  };
  draw();
  aa::internal::water_lobe = nullptr;
  aa::internal::clean_water_lobe = nullptr;
  const Guides before = guides(before_guides);
  const Guides unbound = guides(now_guides);
  Bar(before == unbound,
      std::format("B5 no lobe: the guides are {}'s, every byte", parents_guides.empty() ? "this shader (NO PARENT GIVEN)" : "the parent"));

  const auto judge = [&] {
    draw();
    const Guides now = guides(now_guides);
    const auto words = ReadLobe();
    size_t river = 0, changed = 0, left = 0, other = 0, moved = 0, sea = 0, hulls = 0, wide_river = 0, no_sky = 0;
    double off = 0.;
    double width_off = 0.;
    for (size_t at = 0; at < words.size(); ++at) {
      const bool in_hull = inside(HULL, at);
      const bool in_sea = inside(SEA_RECT, at);
      const bool same = now.diffuse[at] == before.diffuse[at] && now.specular[at] == before.specular[at] && now.normals[at] == before.normals[at]
                        && now.roughness[at] == before.roughness[at] && now.hit_distance[at] == before.hit_distance[at];
      hulls += in_hull ? 1 : 0;
      sea += in_sea ? 1 : 0;
      if (in_hull || in_sea || words[at][0] == 0) {
        ++other;
        left += (words[at][0] != 0) ? 1 : 0;
        moved += same ? 0 : 1;
        continue;
      }
      ++river;
      changed += same ? 0 : 1;
      wide_river += (now.roughness[at] >= 0.26f * 255.f) ? 1 : 0;
      no_sky += (Half(now.hit_distance[at]) != 65504.f) ? 1 : 0;
      if (at % 97 != 0) continue;
      const Lobe lobe = Unpack(words[at]);
      const double wide = std::pow(2. * std::max(lobe.spread[0] * lobe.spread[0], (lobe.spread[1] * lobe.spread[1]) + (lobe.spread[2] * lobe.spread[2])), 0.25);
      width_off = std::max(width_off, std::abs((now.roughness[at] / 255.) - wide));
      // The half vector of the view and the mean's mirrored ray, folded up: at a level enough mean the mean itself.
      const auto parts = std::bit_cast<Half4>(now.normals[at]);
      const WaterPlaces places;
      const auto place = *places.At((at % W) + 0.5, static_cast<double>(at / W) + 0.5);
      const double distance = std::sqrt(Dot(place, place));
      const Vec view = {-place[0] / distance, -place[1] / distance, -place[2] / distance};
      const double steep = 1. / std::sqrt(1. + (lobe.mean[0] * lobe.mean[0]) + (lobe.mean[1] * lobe.mean[1]));
      const Vec mean = {lobe.mean[0] * steep, steep, lobe.mean[1] * steep};
      const double seen = Dot(view, mean);
      Vec half = {(2. * seen * mean[0]) - view[0] + view[0], std::abs((2. * seen * mean[1]) - view[1]) + view[1], (2. * seen * mean[2]) - view[2] + view[2]};
      const double length = std::sqrt(Dot(half, half));
      for (size_t axis = 0; axis < 3; ++axis) off = std::max(off, std::abs((half[axis] / length) - Half(parts[axis])));
    }
    return std::pair{left == 0 && moved == 0 && hulls > 100000 && sea > 100000 && river > 1000000 && changed * 100 >= river * 99 && off <= 0.002 && width_off <= 1.01 / 255.
                         && wide_river > 100000 && no_sky == 0,
                     std::format("{} pixels of hull, sea and sky: {} with a lobe, {} with other guides; {} of the river, {} changed: normal at most {:.5f} off, width {:.4f}, {} wider than .26, {} "
                                 "without the sky's hit distance", other, left, moved, river, changed, off, width_off, wide_river, no_sky)};
  };
  aa::internal::water_lobe = &builds::Lobe;
  aa::internal::clean_water_lobe = &builds::Clean;
  const auto [right, text] = judge();
  Bar(right, "B8 " + text);
  aa::internal::clean_water_lobe = nullptr;
  const auto [uncleaned, uncleaned_text] = judge();
  Bar(!uncleaned, "B8 planted fault P8 the clean dispatch left out, must be red: " + uncleaned_text);
  aa::internal::clean_water_lobe = &builds::Clean;
  const fs::path guides_path = source_folder / "aa_rr_guides.cs_5_0.hlsl";
  const auto guides_text = Load<char>(guides_path);
  std::string guides_source = "#define TW_RR_MODELS\n" + std::string(guides_text.begin(), guides_text.end());
  const std::string as_set = "far_water ? max(0.0300061f, g_water_roughness) : given_roughness";
  if (const size_t found = guides_source.find(as_set); found == std::string::npos) {
    Bar(false, "B8 P14's text is not there");
  } else {
    guides_source.replace(found, as_set.size(), "given_roughness");
    const auto by_width = Compile(guides_source, "cs_5_0", guides_path.string().c_str());
    const auto kept_guides = std::exchange(now_guides, ComputeShader(by_width->GetBufferPointer(), by_width->GetBufferSize()));
    const auto [width_right, width_text] = judge();
    Bar(!width_right, "B8 planted fault P14 the hit distance by the waves' width, must be red: " + width_text);
    now_guides = kept_guides;
  }
  const fs::path clean_path = source_folder / "water_lobe_clean.cs_5_0.hlsl";
  const auto clean_text = Load<char>(clean_path);
  std::string source(clean_text.begin(), clean_text.end());
  const std::string asked = " || gbuffer_colour.Load(place).a <= RIVER_REFLECTANCE";
  const size_t at = source.find(asked);
  if (at == std::string::npos) {
    Bar(false, "B8 P13's text is not there");
    return;
  }
  source.erase(at, asked.size());
  const auto flag_alone = Compile(source, "cs_5_0", clean_path.string().c_str());
  const auto kept = std::exchange(builds::internal::runtime.clean, ComputeShader(flag_alone->GetBufferPointer(), flag_alone->GetBufferSize()));
  const auto [sea_kept, sea_text] = judge();
  Bar(!sea_kept, "B8 planted fault P13 the water's flag alone asked, must be red: " + sea_text);
  builds::internal::runtime.clean = kept;

  // F7 and F10: Flatter Waves, low over the water, where a part of the rays is turned up.
  frame.flat = true;
  look(6., {96., -6., 72.});
  const auto planted_guides = [&](const std::string& defines, const std::string& old_text, const std::string& new_text) {
    std::string faulty = defines + std::string(guides_text.begin(), guides_text.end());
    if (const size_t found = faulty.find(old_text); found == std::string::npos || faulty.find(old_text, found + 1) != std::string::npos) {
      Bar(false, "F7, F10: the planted fault's text is not there once");
    } else {
      faulty.replace(found, old_text.size(), new_text);
    }
    const auto code = Compile(faulty, "cs_5_0", guides_path.string().c_str());
    return ComputeShader(code->GetBufferPointer(), code->GetBufferSize());
  };
  const auto judge_flat = [&](const ComPtr<ID3D11ComputeShader>& shader) {
    draw();
    const Guides now = guides(shader);
    const auto words = ReadLobe();
    const WaterPlaces places;
    size_t river = 0, turned_rays = 0, rough = 0;
    double off = 0.;
    double albedo_off = 0.;
    for (size_t at = 0; at < words.size(); ++at) {
      const auto view = ViewFrom(places, at);
      if (words[at][1] != ONE_WAVE || !view) continue;
      ++river;
      rough += (now.roughness[at] != 0) ? 1 : 0;
      const Vec normal = NormalOf(words[at]);
      turned_rays += RayOff(*view, normal).second ? 1 : 0;
      const auto parts = std::bit_cast<Half4>(now.normals[at]);
      for (size_t axis = 0; axis < 3; ++axis) off = std::max(off, std::abs(normal[axis] - Half(parts[axis])));
      // rr_specular.hlsli RrSpecularAlbedo at roughness 0 and F0 .02.
      const double seen = std::max(Dot(*view, normal), 0.0001);
      const double squared = seen * seen;
      const double bias = (0.99044 - (1.28514 * seen)) / (1. + (2.92338 * seen) + (59.4188 * squared * seen));
      const double scale = (0.0365463 + (3.32707 * seen)) / (1. + (3.59685 * squared) - (1.36772 * squared * seen));
      albedo_off = std::max(albedo_off, std::abs(((now.specular[at] & 0xFFu) / 255.) - std::clamp((0.02 * std::max(scale, 0.)) + std::max(bias, 0.), 0., 1.)));
    }
    return std::pair{river > 1000000 && turned_rays >= 10000 && rough == 0 && off <= 0.001 && albedo_off <= 1.01 / 255.,
                     std::format("{} river pixels, {} rays turned up: normal at most {:.5f} off the ray's own, {} not of roughness 0, specular albedo {:.4f}", river, turned_rays, off, rough, albedo_off)};
  };
  for (const auto& [guide, name] : {std::pair{aa::WATER_GUIDE_NVIDIA, "NVIDIA's"}, std::pair{aa::WATER_GUIDE_CONSTANT, "Constant"}}) {
    runtime.settings.water_guide = guide;
    const auto [flat_right, flat_text] = judge_flat(now_guides);
    Bar(flat_right, std::format("F7 water guide {}: {}", name, flat_text));
  }
  runtime.settings.water_guide = aa::WATER_GUIDE_NVIDIA;
  const auto [half_right, half_text] = judge_flat(planted_guides("#define TW_RR_MODELS\n", "guide_normal = lobe.normal;", ""));
  Bar(!half_right, "F7 planted fault FF7 the half vector for the normal, must be red: " + half_text);

  // F10: the late guides (aa_rr_late_guides) over a white bed 1.5 m deep in clear water: their diffuse albedo is the bed's weight.
  auto& bed = runtime.objects.water_bed;
  bed.frame = runtime.frame;
  bed.river_frame = runtime.frame;  // its lighting constants are a river draw's: without it the bed has no share
  for (auto& texture : bed.textures) texture.srv = scene.white;
  bed.textures[0].srv = scene.bed_depth;
  constexpr double CLEAR = 0.99;  // of a metre
  auto clear_water = scene.lighting;
  std::ranges::copy(std::array{static_cast<float>(CLEAR), static_cast<float>(CLEAR), static_cast<float>(CLEAR), 1.f}, clear_water.begin() + 40);
  bed.lighting = Constants(clear_water.data(), sizeof(clear_water));
  bed.sea = scene.sea_constants;
  runtime.objects.linear_clamp = scene.wrap;
  runtime.water_refraction = scene.white;
  const auto judge_late = [&](const ComPtr<ID3D11ComputeShader>& shader) {
    draw();
    guides(now_guides);
    const auto words = ReadLobe();
    const WaterPlaces places;
    const auto& rows = scene.seen.view_projection;
    std::vector<float> depth(words.size(), 1.f);
    for (size_t at = 0; at < depth.size(); ++at) {
      const auto place = places.At(static_cast<double>(at % W) + 0.5, static_cast<double>(at / W) + 0.5);
      if (!place) continue;
      const double away = (rows[12] * (*place)[0]) + (rows[13] * (*place)[1]) + (rows[14] * (*place)[2]);
      if (away > 1.) depth[at] = static_cast<float>(1. - (1. / away));
    }
    runtime.objects.rr_late_guides = shader;
    aa::internal::WriteGuides(context.Get(), {gbuffer.views[0].Get(), gbuffer.views[1].Get(), gbuffer.views[2].Get()}, nullptr,
                              ViewOf(Texture(W, H, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, depth.data(), W * 4).Get()).Get());
    const auto albedo = Read<uint32_t>(bridge.diffuse_albedo.uav.Get());
    size_t river = 0, darker = 0;
    double off = 0.;
    for (size_t at = 0; at < words.size(); ++at) {
      const auto view = ViewFrom(places, at);
      if (words[at][1] != ONE_WAVE || !view) continue;
      ++river;
      const Vec normal = NormalOf(words[at]);
      const auto [ray, turned] = RayOff(*view, normal);
      const double fold = std::clamp(1. + (turned ? -ray[1] : ray[1]), 0., 1.);
      darker += (fold < 1.) ? 1 : 0;
      const double fresnel = 0.15 + (0.25 * std::pow(std::max(-Dot(*view, ray), 1e-4), 5.));
      const double weight = ((std::pow(CLEAR, 1.5) * (1. - (fresnel * fold)) * 0.2) + 0.01) / 0.27;
      off = std::max(off, std::abs(((albedo[at] & 0xFFu) / 255.) - weight));
    }
    return std::pair{river > 1000000 && darker >= 10000 && off <= 1.01 / 255.,
                     std::format("{} river pixels, {} with a ray turned up: the bed's weight at most {:.4f} off the one by the flatter wave", river, darker, off)};
  };
  const auto [bed_right, bed_text] = judge_late(ComputeShader(__aa_rr_late_guides.data(), __aa_rr_late_guides.size()));
  Bar(bed_right, "F10 " + bed_text);
  const auto [game_bed_right, game_bed_text] =
      judge_late(planted_guides("#define TW_RR_LATE\n#define TW_RR_MODELS\n", "if (flat_waves) fold =", "if (false) fold ="));
  Bar(!game_bed_right, "F10 planted fault FF10 the bed's share by the game's own wave, must be red: " + game_bed_text);
  bed = {};
  runtime.water_refraction.Reset();
  runtime.objects.rr_late_guides.Reset();
  frame.flat = false;
}

// The amount of reflection of the mirrored rays off `lobe`'s slopes, each by the area it shows.
double LobeAmount(const Vec& view, const Lobe& lobe, const std::vector<Pair>& pairs, double reflectance, double roughness) {
  const double rise = (std::clamp(60. * reflectance, 0., 1.) - reflectance) * std::sqrt(std::cos(1.53938043 * roughness));
  double sum = 0.;
  double seen_sum = 0.;
  for (const auto& [first, second, weight] : pairs) {
    const Slopes tilt = {lobe.mean[0] + (lobe.spread[0] * first), lobe.mean[1] + (lobe.spread[1] * first) + (lobe.spread[2] * second)};
    const double seen = view[1] + (view[0] * tilt[0]) + (view[2] * tilt[1]);
    const double twice = 2. * seen / (1. + (tilt[0] * tilt[0]) + (tilt[1] * tilt[1]));
    const Vec ray = {(twice * tilt[0]) - view[0], std::abs(twice - view[1]), (twice * tilt[1]) - view[2]};
    const double counts = weight * std::max(seen, 0.001);
    sum += counts * (reflectance + (rise * std::pow(std::max(-Dot(view, ray), 0.), 10.)));
    seen_sum += counts;
  }
  return sum / seen_sum;
}

// B14 and B15, inside RequestTests: its helper answers.
void AmountTests(ID3D11ShaderResourceView* sky) {
  struct BlurContext {
    reshade::api::command_list* cmd_list = nullptr;
    uint32_t matched_shader_hash = 0;
  };
  static mock::Device owner;
  static mock::CommandList commands;
  owner.native = device;
  commands.owner = &owner;
  commands.native = context;
  auto& runtime = rt::internal::runtime;
  rt::internal::active = true;
  constexpr std::array<uint32_t, 4> WHOLE = {1u, 1u, 0u, 0u};
  runtime.objects.reflection_flags = Constants(WHOLE.data(), sizeof(WHOLE));
  nv::blur_codes = {__0xAEA114D4, __0xEAF8F13B, __0x81D33CEF};
  Bar(nv::PrepareBlurs(context.Get()), "B14 the blurs' builds are made");
  rt::internal::host.whole_blurs = nv::PrepareBlurs;
  runtime.settings.reflection_squared_lobe = true;

  scene.SetWater(EYE[0], EYE[2], SURFACE, 3000., 3000.);
  ComPtr<ID3D11Buffer> camera_constants;
  const auto look = [&](double up, const Vec& way) {
    LookFrom({EYE[0], SURFACE + up, EYE[2]}, way, SURFACE - 1.5);
    auto camera = scene.camera;
    camera[(29 * 4) + 2] = 1.f / W;
    camera[(29 * 4) + 3] = 1.f / H;
    camera_constants = Constants(camera.data(), sizeof(camera));
  };
  look(30., {240., -30., 180.});
  // The recorded frame's parameters (tw_ssr_nvidia's), full size; the second blur's.
  constexpr std::array<float, 24> PASS = {0.f, 1.f, 20.f, 0.f, 0.4f, 1.f, 0.9f, 1.f, 0.1f, 0.996f, 0.99f, 0.f, 2.f, 5.f, 0.06f, 0.f, 0.5f, 0.5f, 28672.f, -28672.f, 1.f};
  const auto pass_constants = Constants(PASS.data(), sizeof(PASS));
  constexpr std::array<float, 4> BLUR = {0.f, 0.98f, 0.5f, 0.5f};
  const auto blur_constants = Constants(BLUR.data(), sizeof(BLUR));
  // Every pixel's place 2 m along its ray, what the passes draw on (stencil 1); water that reflects white.
  const std::vector<uint32_t> depth(size_t{W} * H, 0x01800000);
  const auto depth_stencil = Texture(W, H, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE, depth.data(), W * 4);
  const auto depth_view = ViewOf(depth_stencil.Get(), DXGI_FORMAT_R24_UNORM_X8_TYPELESS);
  const auto stencil_view = ViewOf(depth_stencil.Get(), DXGI_FORMAT_X24_TYPELESS_G8_UINT);
  const std::vector<uint32_t> water_everywhere(size_t{W} * H, 0x04FFFFFF);  // the first blur loads it by the pixel
  const auto material = ViewOf(Texture(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, water_everywhere.data(), W * 4).Get());
  constexpr std::array<float, 4> ONES = {1.f, 1.f, 1.f, 1.f};
  context->ClearUnorderedAccessViewFloat(bridge_ns::bridge.rt_reflection.uav.Get(), ONES.data());
  const auto triangle_code = Compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4(float2((id << 1) & 2, id & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }", "vs_5_0");
  ComPtr<ID3D11VertexShader> triangle;
  Must(device->CreateVertexShader(triangle_code->GetBufferPointer(), triangle_code->GetBufferSize(), nullptr, triangle.GetAddressOf()), "the triangle");
  const D3D11_SAMPLER_DESC point_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                         .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> point;
  Must(device->CreateSamplerState(&point_desc, point.GetAddressOf()), "a sampler");
  auto smooth_desc = point_desc;
  smooth_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  ComPtr<ID3D11SamplerState> smooth;
  Must(device->CreateSamplerState(&smooth_desc, smooth.GetAddressOf()), "a sampler");
  struct Target {
    ComPtr<ID3D11RenderTargetView> writes;
    ComPtr<ID3D11ShaderResourceView> reads;
  };
  const auto shown = [](DXGI_FORMAT format) {
    const auto texture = Texture(W, H, format, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    Target target = {.reads = ViewOf(texture.Get())};
    Must(device->CreateRenderTargetView(texture.Get(), nullptr, target.writes.GetAddressOf()), "a target");
    return target;
  };
  const Target light = shown(DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Target parameters = shown(DXGI_FORMAT_R32G32_FLOAT);
  const Target blurred = shown(DXGI_FORMAT_R32_FLOAT);
  ComPtr<ID3D11PixelShader> pass_shader;
  Must(device->CreatePixelShader(__0x47D75349.data(), __0x47D75349.size(), nullptr, pass_shader.GetAddressOf()), "ssr01");
  const auto bind = [&](std::initializer_list<ID3D11RenderTargetView*> targets, std::initializer_list<ID3D11ShaderResourceView*> views, std::initializer_list<ID3D11Buffer*> constants) {
    context->ClearState();
    constexpr D3D11_VIEWPORT VIEW = {.Width = W, .Height = H, .MaxDepth = 1.f};
    context->RSSetViewports(1, &VIEW);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(triangle.Get(), nullptr, 0);
    context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.begin(), nullptr);
    context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.begin());
    context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.begin());
    context->PSSetConstantBuffers(13, 1, scene.shadow_constants.GetAddressOf());
    for (UINT slot = 0; slot < 8; ++slot) context->PSSetSamplers(slot, 1, point.GetAddressOf());
  };
  ComPtr<ID3D11DeviceContext1> context_1;
  Must(context.As(&context_1), "ID3D11DeviceContext1");
  constexpr D3D11_RECT WITHOUT = {200, 1400, 900, 2000};

  struct Amounts {
    std::vector<std::array<float, 2>> pass;
    std::vector<float> blur;
    bool whole, unbound;
  };
  const auto pass = [&] {
    NextFrame();
    nv::Update(nv::Method::GAME, 1.f);
    ClearTargets();
    DrawRiver(PLANE);
    constexpr std::array<float, 4> NONE = {};
    context_1->ClearView(lobe_writes.Get(), NONE.data(), &WITHOUT, 1);
    runtime.frame = runtime.traced_frame = frame.number;
    runtime.settings.far_water = true;
    bind({light.writes.Get(), parameters.writes.Get()},
         {gbuffer.views[0].Get(), gbuffer.views[1].Get(), material.Get(), depth_view.Get(), sky, scene.white.Get(), nullptr, scene.white.Get(), stencil_view.Get(), scene.white.Get()},
         {camera_constants.Get(), scene.shadow_constants.Get(), pass_constants.Get()});
    context->PSSetShader(pass_shader.Get(), nullptr, 0);
    // By hand, where the game leaves this slot empty: ssr_nvidia.hpp's OnReflectionDraw binds the sampler only for NVIDIA's or AMD's method, and
    // under Game's (as here) ssr01 is drawn without it. That is right: the shader reads through it only where rt_reflection_flags.z is 1, which the
    // same function alone sets, and an empty slot is D3D11's default sampler, linear and clamped as ours. So B11 proves nothing about that empty slot.
    context->PSSetSamplers(nv::internal::CHAIN_SAMPLER_SLOT, 1, smooth.GetAddressOf());
    rt::PrepareReflectionDraw(&commands, true);
    context->Draw(3, 0);
    rt::OnReflectionDrawn(&commands);
  };
  const auto draw = [&] {
    pass();
    Amounts amounts = {.whole = (rt::ReflectionForm() & 1u) != 0u};
    ComPtr<ID3D11ShaderResourceView> left;
    context->PSGetShaderResources(nv::internal::WATER_LOBE_SLOT, 1, left.GetAddressOf());
    amounts.unbound = left == nullptr;
    bind({blurred.writes.Get()}, {gbuffer.views[0].Get(), gbuffer.views[1].Get(), material.Get(), depth_view.Get(), scene.white.Get(), scene.white.Get()},
         {camera_constants.Get(), blur_constants.Get()});
    BlurContext command = {.cmd_list = &commands, .matched_shader_hash = nv::BLUR_SHADERS[2]};
    const auto hooked = nv::internal::OnBlurDraw(command);
    context->Draw(3, 0);
    if (hooked.finalize_callback != nullptr) hooked.finalize_callback(command, nullptr);
    context->PSGetShaderResources(nv::internal::WATER_LOBE_SLOT, 1, left.ReleaseAndGetAddressOf());
    amounts.unbound = amounts.unbound && left == nullptr;
    context->ClearState();
    amounts.pass = Read<std::array<float, 2>>(parameters.writes.Get());
    amounts.blur = Read<float>(blurred.writes.Get());
    return amounts;
  };

  const auto kept_lobe = std::exchange(aa::internal::water_lobe, nullptr);
  const Amounts without = draw();
  aa::internal::water_lobe = kept_lobe;
  const auto all_slopes = NormalPairs();
  std::vector<Pair> slopes;
  for (int at = 0; at < 25; ++at) {
    const double first = ((at % 5) * 0.9) - 1.8;
    const double second = ((at / 5) * 0.9) - 1.8;
    slopes.push_back({first, second, std::exp(-0.5 * ((first * first) + (second * second)))});
  }
  const WaterPlaces places;
  const auto judge = [&](const Amounts& amounts) {
    const auto words = ReadLobe();
    const auto normals = Read<Half4>(scene.targets[0].Get());
    const auto colours = Read<Half4>(scene.targets[1].Get());
    size_t others = 0, changed = 0, river = 0, judged = 0, whole_judged = 0;
    std::array<double, 2> off = {};       // the pass's, the blur's: the most off the 25 slopes
    std::array<double, 2> mean_off = {};  // on the mean off all slopes
    double mean = 0.;
    for (size_t at = 0; at < words.size(); ++at) {
      if (words[at][0] == 0) {
        ++others;
        changed += (std::bit_cast<uint32_t>(amounts.pass[at][1]) != std::bit_cast<uint32_t>(without.pass[at][1])
                    || std::bit_cast<uint32_t>(amounts.blur[at]) != std::bit_cast<uint32_t>(without.blur[at])) ? 1 : 0;
        continue;
      }
      ++river;
      if (at % 97 != 0) continue;
      const auto place = *places.At((at % W) + 0.5, static_cast<double>(at / W) + 0.5);
      const double distance = std::sqrt(Dot(place, place));
      const Vec view = {-place[0] / distance, -place[1] / distance, -place[2] / distance};
      const Lobe lobe = Unpack(words[at]);
      const double reflectance = Half(colours[at][3]);
      const double roughness = 1. - Half(normals[at][3]);
      const std::array<double, 2> card = {amounts.pass[at][1], amounts.blur[at]};
      const double form = LobeAmount(view, lobe, slopes, reflectance, roughness);
      ++judged;
      mean += card[0];
      for (size_t part = 0; part < 2; ++part) off[part] = std::max(off[part], std::isfinite(card[part]) ? std::abs(card[part] - form) : 1e9);
      if (judged % 23 != 0) continue;
      ++whole_judged;
      const double every_slope = LobeAmount(view, lobe, all_slopes, reflectance, roughness);
      for (size_t part = 0; part < 2; ++part) mean_off[part] += std::abs(card[part] - every_slope);
    }
    for (double& sum : mean_off) sum /= static_cast<double>(std::max<size_t>(whole_judged, 1));
    return std::pair{amounts.whole && amounts.unbound && river > 1000000 && others > 420000 && changed == 0 && whole_judged > 400 && off[0] <= 0.002 && off[1] <= 0.002
                         && mean_off[0] <= 0.01 && mean_off[1] <= 0.01,
                     std::format("{} river pixels, {} judged: amount {:.3f}, at most {:.5f} (pass) and {:.5f} (half-size blur) off the 25 slopes, on the mean {:.4f} and {:.4f} off all "
                                 "slopes ({} pixels); {} of {} others changed; whole {}, the lobe {} after the draws",
                                 river, judged, mean / static_cast<double>(std::max<size_t>(judged, 1)), off[0], off[1], mean_off[0], mean_off[1], whole_judged, changed, others,
                                 amounts.whole, amounts.unbound ? "unbound" : "BOUND")};
  };
  const auto [right, text] = judge(draw());
  Bar(right, "B14 " + text);
  const auto [one_wave, one_wave_text] = judge(without);
  Bar(!one_wave, "B14 planted fault P17 the lobe not handed over, must be red: " + one_wave_text);
  // `old_text` of a shader of ours or of the blurs' include in it, once, as `new_text`.
  const auto planted = [](const char* name, const char* profile, const std::string& old_text, const std::string& new_text) {
    const fs::path path = source_folder / "shaders" / name;
    const auto file = Load<char>(path);
    std::string source = std::format("#define __SHADER_TARGET_MAJOR {}\n#define __SHADER_TARGET_MINOR 0\n", profile[3]) + std::string(file.begin(), file.end());
    const std::string include_line = "#include \"../rt_reflection_blur.hlsli\"";
    if (const size_t line = source.find(include_line); line != std::string::npos) {
      const auto include = Load<char>(source_folder / "rt_reflection_blur.hlsli");
      std::string text(include.begin(), include.end());
      const std::string own = "\"./rt_reflection.hlsli\"";
      text.replace(text.find(own), own.size(), "\"../rt_reflection.hlsli\"");
      source.replace(line, include_line.size(), text);
    }
    const size_t found = source.find(old_text);
    if (found == std::string::npos || source.find(old_text, found + 1) != std::string::npos) {
      Bar(false, std::format("B14, B15 {}: the planted fault's text is not there once", name));
    } else {
      source.replace(found, old_text.size(), new_text);
    }
    tw_ssr_test::RelativeInclude includes(path.parent_path());  // the standard one looks for shared.h's own includes beside this file
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> errors;
    const HRESULT made = D3DCompile(source.data(), source.size(), path.string().c_str(), nullptr, &includes, "main", profile, D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY,
                                    0, code.GetAddressOf(), errors.GetAddressOf());
    if (FAILED(made) && errors) std::printf("%s\n", static_cast<const char*>(errors->GetBufferPointer()));
    Must(made, "a planted fault's shader");
    ComPtr<ID3D11PixelShader> shader;
    Must(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()), "a planted fault");
    return shader;
  };
  const auto kept_pass = std::exchange(pass_shader, planted("ssr01_0x47D75349.ps_5_0.hlsl", "ps_5_0", "RtWaterAmount(rt_pixel, r3.xyw, r2.x, r0.y, r1.w)",
                                                            "RtWaterAmount(rt_pixel, r3.xyw, r2.x, 1.f - r0.y, r1.w)"));
  const auto [pass_gloss, pass_gloss_text] = judge(draw());
  Bar(!pass_gloss, "B14 planted fault P18 the pass's gloss as its roughness, must be red: " + pass_gloss_text);
  pass_shader = kept_pass;
  auto& half_blur = nv::internal::runtime.objects.game_blurs[2];
  const auto kept_blur = std::exchange(half_blur, planted("reflections_blur_y_half_0x81D33CEF.ps_4_0.hlsl", "ps_4_0", "RtWaterAmount(v0.xy, to_eye, r2.w, 1.f - r1.w, r0.x)",
                                                          "RtWaterAmount(v0.xy, to_eye, r2.w, r1.w, r0.x)"));
  const auto [blur_gloss, blur_gloss_text] = judge(draw());
  Bar(!blur_gloss, "B14 planted fault P19 the blur's gloss as its roughness, must be red: " + blur_gloss_text);
  half_blur = kept_blur;

  // B15: the game's blur over the rays' light on water, through the hook. The blurs' width is the game's own at each place, their factor 1.
  std::array<ComPtr<ID3D11PixelShader>, nv::BLUR_SHADERS.size()> game_blurs;
  for (size_t index = 0; index < game_blurs.size(); ++index) {
    const auto code = GameCode(game_folder, nv::BLUR_SHADERS[index]);
    Must(device->CreatePixelShader(code.data(), code.size(), nullptr, game_blurs[index].GetAddressOf()), "a blur of the game's");
  }
  constexpr std::array<float, 4> FULL_BLUR = {0.f, 0.98f, 0.5f, 1.f};
  const auto full_blur_constants = Constants(FULL_BLUR.data(), sizeof(FULL_BLUR));
  using Float4 = std::array<float, 4>;
  const auto half = [](double value) { return DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(value)); };
  const Target first = shown(DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Target second = shown(DXGI_FORMAT_R32G32B32A32_FLOAT);
  const std::vector<Half4> ones(size_t{W} * H, Half4{half(1.), half(1.), half(1.), half(1.)});
  std::vector<Half4> noise(ones.size());
  uint32_t seed = 1;
  for (Half4& texel : noise) {
    for (size_t channel = 0; channel < 3; ++channel) texel[channel] = half(std::exp2(((seed = (seed * 1664525u) + 1013904223u) >> 8) / 16777216. * 6. - 3.));
    texel[3] = half(1.);
  }
  std::vector<double> distances;  // of the water, by pixel; above the horizon 1e9
  ComPtr<ID3D11ShaderResourceView> widths;
  const auto look_blurred = [&](double up, const Vec& way, float occlusion = 1.f) {
    look(up, way);
    const WaterPlaces seen_places;
    distances.assign(ones.size(), 1e9);
    std::vector<std::array<float, 2>> texels(ones.size(), {0.f, occlusion});
    for (size_t at = 0; at < texels.size(); ++at) {
      const auto place = seen_places.At((at % W) + 0.5, static_cast<double>(at / W) + 0.5);
      if (!place) continue;
      distances[at] = std::sqrt(Dot(*place, *place));
      const double rest = 1. - std::min(0.88 * (PASS[12] + PASS[13]) / distances[at], 1.);  // ssr01's o1.x, a river's roughness .88
      texels[at][0] = static_cast<float>(1. - (rest * rest));
    }
    widths = ViewOf(Texture(W, H, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_SHADER_RESOURCE, texels.data(), W * 8).Get());
  };
  // The pass over these rays; `lobe`: its lobe handed on to the blurs.
  const auto trace = [&](const std::vector<Half4>& rays, bool lobe) {
    context->UpdateSubresource(bridge_ns::bridge.rt_reflection.texture.Get(), 0, nullptr, rays.data(), W * sizeof(Half4), 0);
    pass();
    if (!lobe) nv::internal::runtime.water_lobe_view = nullptr;
  };
  // Both blurs over the pass's light; `last`: the second one in BLUR_SHADERS (full or half size); `ours`: ours by the hook, else the game's.
  const auto blur = [&](size_t last, bool ours) {
    for (const size_t index : {size_t{0}, last}) {
      auto* normal = gbuffer.views[0].Get();
      if (index == 0) {
        bind({first.writes.Get()}, {normal, light.reads.Get(), widths.Get()}, {camera_constants.Get(), full_blur_constants.Get()});
      } else if (index == 1) {
        bind({second.writes.Get()}, {normal, material.Get(), first.reads.Get(), widths.Get()}, {camera_constants.Get(), full_blur_constants.Get()});
      } else {
        bind({second.writes.Get()}, {normal, gbuffer.views[1].Get(), material.Get(), depth_view.Get(), first.reads.Get(), widths.Get()},
             {camera_constants.Get(), blur_constants.Get()});
      }
      const std::array<ID3D11SamplerState*, 2> both = {smooth.Get(), smooth.Get()};  // the light's and the width's, behind the G-buffer's
      context->PSSetSamplers((index == 0) ? 1u : static_cast<UINT>(index * 2), 2, both.data());
      context->PSSetShader(game_blurs[index].Get(), nullptr, 0);
      BlurContext command = {.cmd_list = &commands, .matched_shader_hash = nv::BLUR_SHADERS[index]};
      auto hooked = decltype(nv::internal::OnBlurDraw(command)){};
      if (ours) hooked = nv::internal::OnBlurDraw(command);
      context->Draw(3, 0);
      if (hooked.finalize_callback != nullptr) hooked.finalize_callback(command, nullptr);
    }
    context->ClearState();
    return Read<Float4>(second.writes.Get());
  };
  struct Blurred {
    std::array<size_t, 4> pixels = {};  // the rays' light alone, a part of the blur, all of it, water without a lobe
    std::array<size_t, 4> off = {};
    std::array<double, 4> worst = {};
    size_t others = 0, changed = 0;
  };
  constexpr LONG REACH = 10;  // of the two blurs' taps: 4 x 2 texels, half a one, the filter's
  const auto in_sea = [&](size_t at) {
    const LONG x = static_cast<LONG>(at % W);
    const LONG y = static_cast<LONG>(at / W);
    return x >= WITHOUT.left + REACH && x < WITHOUT.right - REACH && y >= WITHOUT.top + REACH && y < WITHOUT.bottom - REACH;
  };
  // How much of the game's blur stays on a river whose waves have |spread|^2 `unlike`.
  const auto likeness = [](double unlike) {
    const double alike = std::clamp((1. - unlike - 0.98) / (1. - 0.98), 0., 1.);
    return alike * alike * (3. - (2. * alike));
  };
  // Its place in Blurred's arrays.
  const auto kind_of = [](bool sea, double unlike, double kept) { return size_t{sea ? 3u : ((unlike >= 0.02) ? 0u : ((kept < 0.999) ? 1u : 2u))}; };
  // Adds the view's pixels to `sum`.
  const auto add_view = [&](size_t last, bool lobe, Blurred* sum) {
    trace(ones, lobe);
    const auto amount = blur(last, true);
    const auto game_amount = blur(last, false);
    trace(noise, lobe);
    const auto words = ReadLobe();
    const auto card = blur(last, true);
    const auto game = blur(last, false);
    aa::internal::water_lobe = nullptr;
    trace(noise, lobe);
    aa::internal::water_lobe = kept_lobe;
    const auto bare = blur(last, true);
    std::vector<uint32_t> others((size_t{W} + 1) * (H + 1));  // the pixels without a lobe above and left of a place
    for (size_t at = 0; at < words.size(); ++at) {
      const size_t place = ((at / W) * (W + 1)) + (at % W);
      others[place + W + 2] = others[place + W + 1] + others[place + 1] - others[place] + ((words[at][0] == 0) ? 1 : 0);
    }
    // Whether a river stands in the blurs' reach of a pixel: under Flatter Waves its rays are bare there, and a tap brings them.
    const auto near_river = [&](size_t at) {
      const size_t left = (at % W) - std::min<size_t>(at % W, REACH);
      const size_t top = (at / W) - std::min<size_t>(at / W, REACH);
      const size_t right = std::min<size_t>((at % W) + REACH + 1, W);
      const size_t bottom = std::min<size_t>((at / W) + REACH + 1, H);
      return others[(bottom * (W + 1)) + right] + others[(top * (W + 1)) + left] - others[(top * (W + 1)) + right] - others[(bottom * (W + 1)) + left] != (right - left) * (bottom - top);
    };
    for (size_t at = 0; at < words.size(); ++at) {
      if (words[at][0] == 0 && !(frame.flat && near_river(at))) {
        ++sum->others;
        sum->changed += (std::memcmp(&card[at], &bare[at], 3 * sizeof(float)) != 0) ? 1 : 0;
      }
      const LONG x = static_cast<LONG>(at % W);
      const LONG y = static_cast<LONG>(at / W);
      const bool sea = in_sea(at);
      if (!sea) {
        if (x < REACH || y < REACH || x >= static_cast<LONG>(W) - REACH || y >= static_cast<LONG>(H) - REACH) continue;
        const size_t low = (size_t(y - REACH) * (W + 1)) + (x - REACH);
        const size_t high = low + (((2 * REACH) + 1) * (W + 1));
        constexpr size_t WIDE = (2 * REACH) + 1;
        if (others[high + WIDE] + others[low] != others[high] + others[low + WIDE]) continue;
      }
      const Lobe waves = Unpack(words[at]);
      const double unlike = frame.flat ? 1. : Dot(waves.spread, waves.spread);  // Flatter Waves: no blur
      const double kept = sea ? 1. : likeness(unlike);
      const size_t kind = kind_of(sea, unlike, kept);
      ++sum->pixels[kind];
      double most = 0.;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double ray = Half(noise[at][channel]);
        const double blurred_light = static_cast<double>(game[at][channel]) / game_amount[at][channel];
        const double expected = amount[at][channel] * (ray + ((blurred_light - ray) * kept));
        const double off = std::abs(card[at][channel] - expected) / expected;
        most = std::max(most, std::isfinite(off) ? off : 1e9);
      }
      sum->worst[kind] = std::max(sum->worst[kind], most);
      sum->off[kind] += (most > ((kind == 0) ? 1. / 1024. : 1. / 500.)) ? 1 : 0;
    }
  };
  const auto kinds_text = [](const Blurred& sum) {
    return std::format("the rays' light alone {} pixels, {} off (worst {:.5f}); a part of the game's blur {}, {} off ({:.5f}); all of it {}, {} off ({:.5f}); water without a lobe {}, {} off ({:.5f})",
                       sum.pixels[0], sum.off[0], sum.worst[0], sum.pixels[1], sum.off[1], sum.worst[1], sum.pixels[2], sum.off[2], sum.worst[2], sum.pixels[3], sum.off[3], sum.worst[3]);
  };
  const auto verdict = [&](const Blurred& sum) {
    return std::pair{(frame.flat ? std::min(sum.pixels[0], sum.pixels[3]) : std::ranges::min(sum.pixels)) >= 10000 && sum.off == std::array<size_t, 4>{} && sum.others > 420000
                         && sum.changed == 0,
                     std::format("{}; {} of {} others changed", kinds_text(sum), sum.changed, sum.others)};
  };
  // Closed dark rims: patches of lit river of 4 pixels or more, nearer than 30 m, that dark river closes in on every side.
  const auto rims = [&](const std::vector<Words>& words, const auto& light_at) {
    enum : uint8_t { OUTSIDE, DARK, LIT, SEEN };
    std::vector<uint8_t> state(words.size(), OUTSIDE);
    for (size_t at = 0; at < words.size(); ++at) {
      if (words[at][0] != 0 && distances[at] < 30.) state[at] = (light_at(at) < 0.12 / 0.35) ? DARK : LIT;
    }
    size_t closed = 0;
    std::vector<size_t> patch;
    for (size_t start = 0; start < state.size(); ++start) {
      if (state[start] != LIT) continue;
      state[start] = SEEN;
      patch.assign(1, start);
      bool open = false;
      for (size_t next = 0; next < patch.size(); ++next) {
        const size_t at = patch[next];
        const size_t x = at % W;
        if (x == 0 || x == W - 1 || at < W || at + W >= state.size()) {
          open = true;
          continue;
        }
        for (const size_t beside : {at - 1, at + 1, at - W, at + W}) {
          open = open || state[beside] == OUTSIDE;
          if (state[beside] != LIT) continue;
          state[beside] = SEEN;
          patch.push_back(beside);
        }
      }
      closed += (!open && patch.size() >= 4) ? 1 : 0;
    }
    return closed;
  };
  // A sky of 1 over a bank of .05 up to 4 degrees, along each pixel's own wave: what the rays bring where a pixel holds one.
  const auto count_rims = [&](size_t last) {
    trace(ones, true);
    const auto amount = blur(last, true);
    const auto game_amount = blur(last, false);
    const auto words = ReadLobe();
    const auto normals = Read<Half4>(scene.targets[0].Get());
    const WaterPlaces seen_places;
    std::vector<Half4> bank = ones;
    size_t beside_the_eye = 0;
    for (size_t at = 0; at < bank.size(); ++at) {
      if (words[at][0] == 0) continue;
      beside_the_eye += (distances[at] < 30.) ? 1 : 0;
      const auto place = *seen_places.At((at % W) + 0.5, static_cast<double>(at / W) + 0.5);
      Vec normal = {};
      for (size_t axis = 0; axis < 3; ++axis) normal[axis] = (Half(normals[at][axis]) * 2.) - 1.;
      const double ray_up = ((-2. * Dot(place, normal) * normal[1] / Dot(normal, normal)) + place[1]) / distances[at];
      if (ray_up < std::sin(4. * std::numbers::pi / 180.)) bank[at] = {half(0.05), half(0.05), half(0.05), half(1.)};
    }
    trace(bank, true);
    const auto card = blur(last, true);
    const auto game = blur(last, false);
    const size_t before = rims(words, [&](size_t at) { return game[at][0] / game_amount[at][0]; });
    const size_t now = rims(words, [&](size_t at) { return card[at][0] / amount[at][0]; });
    const size_t bare = rims(words, [&](size_t at) { return Half(bank[at][0]); });
    return std::pair{beside_the_eye > 100000 && bare >= before + 20 && now <= before + 3,
                     std::format("closed dark rims nearer than 30 m ({} pixels): {} in the game's own blur, {} now, {} in the bare rays", beside_the_eye, before, now, bare)};
  };
  constexpr Vec FAR_WAY = {240., -30., 180.};
  constexpr Vec NEAR_WAY = {96., -6., 72.};
  for (const size_t last : {size_t{1}, size_t{2}}) {
    const char* size = (last == 1) ? "full size" : "half size";
    Blurred sum;
    look_blurred(30., FAR_WAY);
    add_view(last, true, &sum);
    look_blurred(6., NEAR_WAY);
    add_view(last, true, &sum);
    const auto [as_formula, formula_text] = verdict(sum);
    Bar(as_formula, std::format("B15 {}: {}", size, formula_text));
    const auto [few, few_text] = count_rims(last);
    Bar(few, std::format("B15 {}: {}", size, few_text));
  }
  // The half-size blur reads the pass's occlusion between texels, so a neighbour's comes in: on the blur's share alone, never on the rays' light.
  const auto judge_occlusion = [&] {
    const auto draw_under = [&](float occlusion) {
      look_blurred(30., FAR_WAY, occlusion);
      trace(ones, true);
      return blur(2, true);
    };
    const auto open = draw_under(1.f);
    const auto occluded = draw_under(0.5f);
    const auto words = ReadLobe();
    Blurred sum;
    for (size_t at = 0; at < words.size(); ++at) {
      const bool sea = in_sea(at);
      if (!sea && words[at][0] == 0) continue;
      const Lobe waves = Unpack(words[at]);
      const double unlike = Dot(waves.spread, waves.spread);
      const double kept = sea ? 1. : likeness(unlike);
      const size_t kind = kind_of(sea, unlike, kept);
      const double expected = 1. - (0.5 * kept);
      ++sum.pixels[kind];
      double most = 0.;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double off = std::abs((static_cast<double>(occluded[at][channel]) / open[at][channel]) - expected) / expected;
        most = std::max(most, std::isfinite(off) ? off : 1e9);
      }
      sum.worst[kind] = std::max(sum.worst[kind], most);
      sum.off[kind] += (most > ((kind == 0 || kind == 3) ? 1. / 1024. : 1. / 500.)) ? 1 : 0;
    }
    return std::pair{std::ranges::min(sum.pixels) >= 10000 && sum.off == std::array<size_t, 4>{}, "the pass's occlusion at .5: " + kinds_text(sum)};
  };
  const auto [on_blur_alone, occlusion_text] = judge_occlusion();
  Bar(on_blur_alone, "B15 half size: " + occlusion_text);
  // The river both ways with something wrong, each judged by the formula in both views.
  const auto wrong = [&](size_t last, bool lobe, const std::string& text) {
    Blurred sum;
    look_blurred(30., FAR_WAY);
    add_view(last, lobe, &sum);
    look_blurred(6., NEAR_WAY);
    add_view(last, lobe, &sum);
    const auto [as_formula, formula_text] = verdict(sum);
    Bar(!as_formula, std::format("B15 planted fault {}, must be red: {}", text, formula_text));
  };
  auto& our_blurs = nv::internal::runtime.objects.game_blurs;
  constexpr std::array<const char*, 3> BLUR_FILES = {"reflections_blur_x_0xAEA114D4.ps_4_0.hlsl", "reflections_blur_y_0xEAF8F13B.ps_4_0.hlsl", "reflections_blur_y_half_0x81D33CEF.ps_4_0.hlsl"};
  const auto right_blurs = our_blurs;
  our_blurs[1] = planted(BLUR_FILES[1], "ps_4_0", "dot(spread, spread)", "dot(spread.xy, spread.xy)");
  wrong(1, true, "P20 the waves across the first axis left out");
  our_blurs = right_blurs;
  wrong(1, false, "P21 the lobe not handed to the blurs");
  our_blurs[2] = planted(BLUR_FILES[2], "ps_4_0", "if (rt_blur == RT_BLUR_LIT && RtRiverWaves(v0.xy).x != 0u) {", "if (false) {");
  wrong(2, true, "P23 the half-size blur keeps all of the game's blur far away");
  our_blurs[2] = planted(BLUR_FILES[2], "ps_4_0", "r3 = float4(RtRiverLight(v0.xy, r3.xzw * r3.y, g_min_normal_dot), 1.f).xwyz;", "r3.xzw = RtRiverLight(v0.xy, r3.xzw, g_min_normal_dot);");
  const auto [bare_occluded, bare_occluded_text] = judge_occlusion();
  Bar(!bare_occluded, "B15 planted fault P24 the pass's occlusion on the rays' light too, must be red: " + bare_occluded_text);
  our_blurs = right_blurs;
  for (const size_t index : {size_t{0}, size_t{1}}) our_blurs[index] = planted(BLUR_FILES[index], "ps_4_0", "  if (water) {", "  if (false) {");
  wrong(1, true, "P22 no blur on water (the add-on before)");
  const auto [bare_few, bare_text] = count_rims(1);
  Bar(!bare_few, "B15 planted fault P22 no blur on water (the add-on before), must be red: " + bare_text);
  our_blurs = right_blurs;
  context->ClearUnorderedAccessViewFloat(bridge_ns::bridge.rt_reflection.uav.Get(), ONES.data());

  // F5: Flatter Waves' amount, in double: the game's curve once, by the one wave's ray before it is turned up.
  frame.flat = true;
  look(6., NEAR_WAY);
  const auto judge_flat = [&] {
    const Amounts amounts = draw();
    const auto words = ReadLobe();
    const auto normals = Read<Half4>(scene.targets[0].Get());
    const auto colours = Read<Half4>(scene.targets[1].Get());
    const WaterPlaces seen_places;
    size_t judged = 0, turned_rays = 0;
    std::array<double, 2> off = {};  // the pass's, the half-size blur's
    for (size_t at = 0; at < words.size(); at += 7) {
      const auto view = ViewFrom(seen_places, at);
      if (words[at][1] != ONE_WAVE || !view) continue;
      ++judged;
      const Vec normal = NormalOf(words[at]);
      turned_rays += RayOff(*view, normal).second ? 1 : 0;
      const double reflectance = Half(colours[at][3]);
      const double rise = (std::clamp(60. * reflectance, 0., 1.) - reflectance) * std::sqrt(std::cos(1.53938043 * (1. - Half(normals[at][3]))));
      const double seen = std::max(Dot(*view, normal), 0.00001);
      const double expected = reflectance + (rise * std::pow(std::max(1. - (2. * seen * seen), 0.), 10.));
      const std::array<double, 2> card = {amounts.pass[at][1], amounts.blur[at]};
      for (size_t part = 0; part < 2; ++part) off[part] = std::max(off[part], std::isfinite(card[part]) ? std::abs(card[part] - expected) : 1e9);
    }
    return std::pair{amounts.whole && amounts.unbound && judged > 100000 && turned_rays >= 1000 && off[0] <= 0.002 && off[1] <= 0.002,
                     std::format("{} river pixels, {} rays turned up: amount at most {:.5f} (pass) and {:.5f} (half-size blur) off the game's curve at the ray before the turn", judged, turned_rays,
                                 off[0], off[1])};
  };
  const auto [flat_amount, flat_amount_text] = judge_flat();
  Bar(flat_amount, "F5 " + flat_amount_text);
  aa::internal::water_lobe = nullptr;
  const auto [turned_amount, turned_amount_text] = judge_flat();
  aa::internal::water_lobe = kept_lobe;
  Bar(!turned_amount, "F5 planted fault FF5 the lobe not handed over (the pass's own amount, at the ray turned up), must be red: " + turned_amount_text);

  // F6: no blur on a river, the game's own on water without a lobe.
  for (const size_t last : {size_t{1}, size_t{2}}) {
    const char* size = (last == 1) ? "full size" : "half size";
    Blurred sum;
    look_blurred(30., FAR_WAY);
    add_view(last, true, &sum);
    look_blurred(6., NEAR_WAY);
    add_view(last, true, &sum);
    const auto [bare_rays, bare_rays_text] = verdict(sum);
    Bar(bare_rays, std::format("F6 {}: {}", size, bare_rays_text));
    for (const size_t index : {size_t{0}, last}) {
      our_blurs[index] = planted(BLUR_FILES[index], "ps_4_0", "if (waves.x != 0u && FlatWaves(UnpackWaterLobe(waves))) return RT_BLUR_NONE;", "");
    }
    wrong(last, true, std::format("FF6 {}: Flatter Waves blurred as near water", size));
    our_blurs = right_blurs;
  }
  frame.flat = false;
  rt::internal::active = false;
}

// The reflections' request behind a river's draw, to a helper that answers at once.
void RequestTests() {
  auto& bridge = bridge_ns::bridge;
  static bridge_ns::Shared shared = {};
  shared.ready = 1;
  bridge.shared = &shared;
  bridge.started = true;
  bridge.ray_tracing = true;
  bridge.reconstructing = false;
  Must(device.As(&bridge.device), "ID3D11Device5");
  bridge.rt_reflection = Storage(DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  Must(bridge.device->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.GetAddressOf())), "the fence");
  std::atomic<bool> stop = false;
  std::atomic<uint32_t> refuses = 0;  // Shared::rt_nrd_off's bits the helper's answers raise
  std::thread helper([&] {
    while (!stop.load()) {
      if (WaitForSingleObject(bridge.request, 50) != WAIT_OBJECT_0) continue;
      shared.evaluated = 1;
      shared.rt_nrd_off |= refuses.load();
      shared.done_value = shared.value;
      SetEvent(bridge.done);
    }
  });
  auto& runtime = rt::internal::runtime;
  const auto nothing = Compile("[numthreads(1, 1, 1)] void main() {}", "cs_5_0");
  runtime.objects.positions_shader = ComputeShader(nothing->GetBufferPointer(), nothing->GetBufferSize());
  constexpr std::array<float, 24> NONE = {};
  runtime.objects.constants = Constants(NONE.data(), sizeof(NONE));
  rt::internal::host.rewrite_guides = [](ID3D11DeviceContext* native) {
    aa::RewriteGuidesFrom(native, {gbuffer.views[0].Get(), gbuffer.views[1].Get(), gbuffer.views[2].Get()});
  };
  rt::internal::host.guides_written = [] { return true; };
  rt::internal::water_lobe_written = &builds::Written;
  constexpr uint32_t SAMPLES = 3;
  bridge.places_count = 3;
  bridge.rt_places.fill(bridge.rt_positions);
  const auto ask = [&](bool far_water, bool river) {
    NextFrame();
    frame.lobe_target = far_water ? lobe_target.Get() : nullptr;
    ClearTargets();
    if (river) DrawRiver(PLANE);
    context->ClearState();
    runtime.frame = frame.number;
    runtime.traced_frame = frame.number;
    runtime.traced_size = {W, H};
    runtime.settings.reflections = true;
    runtime.settings.water_reflections = true;
    runtime.settings.water_soft = false;
    runtime.settings.far_water = far_water;
    runtime.settings.reflection_samples = SAMPLES;
    shared.rt_path_flags = shared.rt_reflection_flags = shared.rt_path_samples = 0;
    // The trace and the Light Bounce of the frame, over the bed.
    bridge_ns::TakePlaces(frame.number);
    bridge.places_turn.ForPaths(frame.number);
    rt::Reflections(context.Get(), scene.bed_depth.Get());
    frame.lobe_target = lobe_target.Get();
    const bool positions = (shared.rt_path_flags & bridge_ns::RT_REFLECTIONS_WATER_POSITIONS) != 0;
    const bool lobe = (shared.rt_reflection_flags & bridge_ns::RT_REFLECTION_WATER_LOBE) != 0;
    return std::tuple{positions, lobe, shared.rt_path_samples,
                      std::format("the water's positions {}, its lobe {}, {} samples", positions ? "asked" : "not asked", lobe ? "asked" : "not asked", shared.rt_path_samples)};
  };
  const auto [positions, lobe, samples, text] = ask(true, true);
  Bar(positions && lobe && samples == SAMPLES, "B9 row on, Softer Water off: " + text);
  const uint32_t water_places = bridge.places_turn.water.texture;
  ask(true, true);
  Bar(bridge.places_turn.water_kept && water_places != bridge_ns::RT_PLACES_NONE && shared.rt_places_last == water_places,
      std::format("B9 the next frame: it compares with places {}, the water's were {}", shared.rt_places_last, water_places));
  const auto [dry_positions, dry_lobe, dry_samples, dry_text] = ask(true, false);
  Bar(dry_positions && !dry_lobe && dry_samples == SAMPLES, "B9 row on, no river in the frame: " + dry_text);
  const auto [off_positions, off_lobe, off_samples, off_text] = ask(false, true);
  Bar(!off_positions && !off_lobe, "B9 row off (and planted fault P9, Softer Water alone asked: these flags with the row on): " + off_text);

  constexpr UINT SIDE = 256;
  constexpr UINT MIPS = 9;
  // An R11G11B10F texel of its own for each place of each face, `level` in the lowest mantissa bits of blue: every one fits a half float.
  const auto texel = [](UINT x, UINT y, UINT face, UINT level) {
    return ((((12 + (x >> 6)) << 6) | (x & 63)) | ((((12 + (y >> 6)) << 6) | (y & 63)) << 11) | (((14u << 5) | (face << 2) | std::min(level, 3u)) << 22));
  };
  std::vector<std::vector<uint32_t>> texels;
  std::vector<D3D11_SUBRESOURCE_DATA> initial;
  for (UINT face = 0; face < 6; ++face) {
    for (UINT level = 0; level < MIPS; ++level) {
      const UINT side = SIDE >> level;
      auto& of = texels.emplace_back();
      for (UINT at = 0; at < side * side; ++at) of.push_back(texel(at % side, at / side, face, level));
      initial.push_back({.pSysMem = of.data(), .SysMemPitch = side * 4});
    }
  }
  const auto cube_of = [&](UINT side, UINT mips, const D3D11_SUBRESOURCE_DATA* data) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = side, .Height = side, .MipLevels = mips, .ArraySize = 6, .Format = DXGI_FORMAT_R11G11B10_FLOAT, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
    ComPtr<ID3D11Texture2D> cube;
    Must(device->CreateTexture2D(&desc, data, cube.GetAddressOf()), "a cube");
    return ViewOf(cube.Get());
  };
  const auto sky = cube_of(SIDE, MIPS, initial.data());
  const auto large_sky = cube_of(2048, 1, nullptr);
  const auto make_slices = [&](UINT room = bridge_ns::RT_ENVIRONMENT_SIZE) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = room, .Height = room, .MipLevels = 1, .ArraySize = 6,
                                       .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    bridge.rt_environment = {};
    Must(device->CreateTexture2D(&desc, nullptr, bridge.rt_environment.texture.GetAddressOf()), "the cube's slices");
    bridge.rt_environment.srv = ViewOf(bridge.rt_environment.texture.Get());
    Must(device->CreateUnorderedAccessView(bridge.rt_environment.texture.Get(), nullptr, bridge.rt_environment.uav.GetAddressOf()), "the slices' view for writing");
  };
  make_slices();
  rt::internal::host.whole_blurs = [](ID3D11DeviceContext*) { return true; };
  runtime.settings.reflection_squared_lobe = true;
  struct Asked {
    bool whole, shares, lobe, taken;
    uint32_t size, count;
    std::string text;
  };
  // `on`: a host that sends the cube. `off`: what stands in Shared::rt_nrd_off from the frames before.
  const auto ask_whole = [&](bool on, ID3D11ShaderResourceView* cube, bool with_depth = true, uint32_t off = 0) {
    NextFrame();
    ClearTargets();
    DrawRiver(PLANE);
    context->ClearState();
    runtime.frame = runtime.traced_frame = frame.number;
    runtime.settings.far_water = true;
    rt::internal::host.environment_copy = (on ? std::span<const uint8_t>(__rt_environment_copy) : std::span<const uint8_t>());
    runtime.settings.reflection_reuse = true;
    shared.rt_path_flags = shared.rt_reflection_flags = shared.rt_environment_size = shared.rt_environment_count = 0;
    shared.rt_nrd_off = off;
    rt::Reflections(context.Get(), with_depth ? scene.bed_depth.Get() : nullptr, nullptr, cube);
    Asked asked = {.whole = (shared.rt_reflection_flags & bridge_ns::RT_REFLECTION_WHOLE) != 0, .shares = (shared.rt_path_flags & bridge_ns::RT_REFLECTIONS_REUSE) != 0,
                   .lobe = (shared.rt_reflection_flags & bridge_ns::RT_REFLECTION_WATER_LOBE) != 0, .taken = (rt::ReflectionForm() & 1u) != 0u, .size = shared.rt_environment_size,
                   .count = shared.rt_environment_count};
    asked.text = std::format("whole {}, Reflection Reuse {}, a cube of {}, count {}, the passes take them as {}", asked.whole ? "asked" : "not asked", asked.shares ? "asked" : "not asked",
                             asked.size, asked.count, asked.taken ? "whole" : "split");
    return asked;
  };
  const auto split = [](const Asked& asked) { return !asked.whole && asked.shares && !asked.taken && asked.size == 0 && asked.count == 0; };
  const auto judge = [&](ID3D11ShaderResourceView* cube) {
    const Asked first = ask_whole(true, cube);
    const Asked second = ask_whole(true, cube);
    size_t wrong = 0;
    for (UINT face = 0; face < 6; ++face) {
      const auto slice = Read<Half4>(bridge.rt_environment.uav.Get(), face);
      for (UINT at = 0; at < SIDE * SIDE; ++at) {
        const uint32_t given = texel(at % SIDE, at / SIDE, face, 0);
        const Half4 as_half = {static_cast<uint16_t>((given & 0x7FF) << 4), static_cast<uint16_t>(((given >> 11) & 0x7FF) << 4), static_cast<uint16_t>((given >> 22) << 5), 0};  // a 0: nobody saw this cube drawn
        wrong += (slice[(size_t{at / SIDE} * bridge_ns::RT_ENVIRONMENT_SIZE) + (at % SIDE)] != as_half) ? 1 : 0;
      }
    }
    return std::pair{first.whole && second.whole && !second.shares && second.lobe && second.taken && second.size == SIDE && first.count != 0 && second.count > first.count && wrong == 0,
                     std::format("{}; {} texels of the six slices are not the cube's", second.text, wrong)};
  };
  const auto [sky_right, sky_text] = judge(sky.Get());
  Bar(sky_right, "B13 row on: " + sky_text);
  make_slices();
  const auto [no_cube_right, no_cube_text] = judge(nullptr);
  Bar(!no_cube_right, "B13 planted fault P15 the pass's cube not handed over, must be red: " + no_cube_text);
  const fs::path copy_path = source_folder / "rt_environment_copy.cs_5_0.hlsl";
  const auto copy_text = Load<char>(copy_path);
  std::string copy_source(copy_text.begin(), copy_text.end());
  const std::string each_face = "id.z, 0)).rgb";
  if (const size_t found = copy_source.find(each_face); found == std::string::npos) {
    Bar(false, "B13 P16's text is not there");
  } else {
    copy_source.replace(found, each_face.size(), "0, 0)).rgb");
    const auto one_face = Compile(copy_source, "cs_5_0", copy_path.string().c_str());
    const auto kept_copy = std::exchange(runtime.objects.environment_copy_shader, ComputeShader(one_face->GetBufferPointer(), one_face->GetBufferSize()));
    const auto [face_right, face_text] = judge(sky.Get());
    Bar(!face_right, "B13 planted fault P16 one face in all six slices, must be red: " + face_text);
    runtime.objects.environment_copy_shader = kept_copy;
  }
  refuses = bridge_ns::RT_NRD_OFF_REFLECT_WHOLE;
  const Asked refused = ask_whole(true, sky.Get());
  refuses = 0;
  const Asked after = ask_whole(true, sky.Get(), true, bridge_ns::RT_NRD_OFF_REFLECT_WHOLE);
  make_slices();
  const Asked made_again = ask_whole(true, sky.Get());
  Bar(refused.whole && !refused.taken && split(after) && made_again.whole && !made_again.shares && made_again.taken,
      std::format("B13 refused: {} | the next frame: {} | the helper takes it again: {}", refused.text, after.text, made_again.text));
  const Asked large = ask_whole(true, large_sky.Get());
  Bar(split(large) && large.lobe, "B13 a cube of 2048: " + large.text);
  {
    // The campaign map's: 1024 a side, RGBA16F, its light above 1. Red, green and blue are a texel's column, row and face. (P39 shows that
    // this judge sees a smaller texture; that the product refuses the cube there: tw_unified_paths fault 235.)
    constexpr UINT MAP_SIDE = 1024;
    const auto map_texel = [](size_t at, UINT face) {
      return Half4{static_cast<uint16_t>(0x3C00 + (at % MAP_SIDE)), static_cast<uint16_t>(0x3C00 + (at / MAP_SIDE)), static_cast<uint16_t>(0x3C00 + face), 0};
    };
    std::array<std::vector<Half4>, 6> map_texels;
    std::array<D3D11_SUBRESOURCE_DATA, 6> map_initial;
    for (UINT face = 0; face < 6; ++face) {
      map_texels[face].resize(size_t{MAP_SIDE} * MAP_SIDE);
      for (size_t at = 0; at < map_texels[face].size(); ++at) map_texels[face][at] = map_texel(at, face);
      map_initial[face] = {.pSysMem = map_texels[face].data(), .SysMemPitch = MAP_SIDE * sizeof(Half4)};
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = MAP_SIDE, .Height = MAP_SIDE, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                       .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
    ComPtr<ID3D11Texture2D> map_cube;
    Must(device->CreateTexture2D(&desc, map_initial.data(), map_cube.GetAddressOf()), "the campaign map's cube");
    const auto map_sky = ViewOf(map_cube.Get());
    const auto judge_map = [&](UINT room) {
      make_slices(room);
      const Asked asked = ask_whole(true, map_sky.Get());
      size_t wrong = 0;
      for (UINT face = 0; face < 6; ++face) {
        const auto slice = Read<Half4>(bridge.rt_environment.uav.Get(), face);
        for (size_t at = 0; at < map_texels[face].size(); ++at) {
          wrong += ((at / MAP_SIDE) >= room || (at % MAP_SIDE) >= room || slice[((at / MAP_SIDE) * room) + (at % MAP_SIDE)] != map_texels[face][at]) ? 1 : 0;
        }
      }
      return std::pair{asked.whole && !asked.shares && asked.taken && asked.size == MAP_SIDE && asked.count != 0 && wrong == 0,
                       std::format("{}; {} texels of the six slices are not the cube's", asked.text, wrong)};
    };
    const auto [map_right, map_text] = judge_map(bridge_ns::RT_ENVIRONMENT_SIZE);
    Bar(map_right, "B13 a cube of 1024, the campaign map's: " + map_text);
    const auto [small_right, small_text] = judge_map(512);
    Bar(!small_right, "B13 planted fault P39 a room of 512, must be red: " + small_text);
    std::string half_source(copy_text.begin(), copy_text.end());
    const std::string whole_side = "any(id.xy >= side)";
    if (const size_t found = half_source.find(whole_side); found == std::string::npos) {
      Bar(false, "B13 P40's text is not there");
    } else {
      half_source.replace(found, whole_side.size(), "any(id.xy >= side / 2u)");
      const auto half_side = Compile(half_source, "cs_5_0", copy_path.string().c_str());
      const auto kept_copy = std::exchange(runtime.objects.environment_copy_shader, ComputeShader(half_side->GetBufferPointer(), half_side->GetBufferSize()));
      const auto [half_right, half_text] = judge_map(bridge_ns::RT_ENVIRONMENT_SIZE);
      Bar(!half_right, "B13 planted fault P40 half of its side copied, must be red: " + half_text);
      runtime.objects.environment_copy_shader = kept_copy;
    }
    make_slices();
  }
  const Asked dry = ask_whole(true, sky.Get(), false);
  Bar(dry.whole && !dry.shares && dry.taken && !dry.lobe, std::format("B13 no depth of the water: {}, its lobe {}", dry.text, dry.lobe ? "asked" : "not asked"));
  const Asked off = ask_whole(false, sky.Get());
  Bar(split(off) && off.lobe, "B13 a host without the cube: " + off.text);

  {
    namespace action = renodx::utils::command_action;
    static mock::Device owner;
    static mock::CommandList commands;
    owner.native = device;
    commands.owner = &owner;
    commands.native = context;
    struct Drawn {
      ComPtr<ID3D11ShaderResourceView> view;
      std::array<ComPtr<ID3D11RenderTargetView>, 6> faces;
    };
    const auto drawn_cube = [&] {
      const D3D11_TEXTURE2D_DESC desc = {.Width = SIDE, .Height = SIDE, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R11G11B10_FLOAT, .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
      ComPtr<ID3D11Texture2D> cube;
      Must(device->CreateTexture2D(&desc, nullptr, cube.GetAddressOf()), "a cube to draw into");
      Drawn drawn = {.view = ViewOf(cube.Get())};
      for (UINT face = 0; face < 6; ++face) {
        const D3D11_RENDER_TARGET_VIEW_DESC view = {.Format = desc.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY, .Texture2DArray = {.FirstArraySlice = face, .ArraySize = 1}};
        Must(device->CreateRenderTargetView(cube.Get(), &view, drawn.faces[face].GetAddressOf()), "a face");
      }
      return drawn;
    };
    const auto vertex_code = Compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 2 ? 3.f : -1.f, id == 1 ? 3.f : -1.f, 0.5f, 1.f); }", "vs_5_0");
    const auto dome_code = Compile("float4 main() : SV_Target0 { return float4(2.f, 2.f, 2.f, 1.f); }", "ps_5_0");
    const auto cloud_code = Compile("float4 main() : SV_Target0 { return float4(3.f, 3.f, 3.f, 0.5f); }", "ps_5_0");
    ComPtr<ID3D11VertexShader> triangle;
    ComPtr<ID3D11PixelShader> dome;
    ComPtr<ID3D11PixelShader> cloud;
    Must(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, triangle.GetAddressOf()), "the sky's triangle");
    Must(device->CreatePixelShader(dome_code->GetBufferPointer(), dome_code->GetBufferSize(), nullptr, dome.GetAddressOf()), "a dome");
    Must(device->CreatePixelShader(cloud_code->GetBufferPointer(), cloud_code->GetBufferSize(), nullptr, cloud.GetAddressOf()), "a cloud");
    D3D11_BLEND_DESC over = CD3D11_BLEND_DESC(D3D11_DEFAULT);
    over.RenderTarget[0].BlendEnable = TRUE;
    over.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    over.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    ComPtr<ID3D11BlendState> cloud_blend;
    Must(device->CreateBlendState(&over, cloud_blend.GetAddressOf()), "the clouds' blend");
    const auto draw_with = [&](const auto& hook) {
      action::CommandContext<action::DrawArguments> command = {.cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
      const auto hooked = hook(command);
      context->Draw(3, 0);
      if (hooked.post_callback != nullptr) {
        hooked.post_callback(command, nullptr);
      }
    };
    size_t not_back = 0;
    const auto draw_dome = [&](ID3D11RenderTargetView* target) {
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(SIDE), .Height = static_cast<float>(SIDE), .MaxDepth = 1.f};
      context->ClearState();
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->RSSetViewports(1, &viewport);
      context->VSSetShader(triangle.Get(), nullptr, 0);
      context->PSSetShader(dome.Get(), nullptr, 0);
      context->OMSetRenderTargets(1, &target, nullptr);
      draw_with(rt::OnSkyDomeDraw);
    };
    const auto draw_sky = [&](const Drawn& cube, UINT faces, bool clouds_again) {
      for (UINT face = 0; face < faces; ++face) {
        draw_dome(cube.faces[face].Get());
        context->PSSetShader(cloud.Get(), nullptr, 0);
        context->OMSetBlendState(cloud_blend.Get(), nullptr, 0xFFFFFFFFu);
        for (UINT layer = 0; layer < face; ++layer) {
          if (clouds_again) {
            draw_with(rt::OnSkyCloudDraw);
          } else {
            context->Draw(3, 0);
          }
          ComPtr<ID3D11RenderTargetView> target;
          ComPtr<ID3D11BlendState> blend;
          context->OMGetRenderTargets(1, target.GetAddressOf(), nullptr);
          context->OMGetBlendState(blend.GetAddressOf(), nullptr, nullptr);
          not_back += (target != cube.faces[face] || blend != cloud_blend) ? 1 : 0;
        }
      }
      context->ClearState();
    };
    // The six slices' alpha: texels that are not .5 to the power of `layers` of their face (none: 0); `wrong_alpha`: after a request with `cube`.
    const auto alpha_off = [&](const std::array<std::optional<UINT>, 6>& layers) {
      size_t wrong = 0;
      for (UINT face = 0; face < 6; ++face) {
        const auto slice = Read<Half4>(bridge.rt_environment.uav.Get(), face);
        const float expected = layers[face] ? std::exp2(-static_cast<float>(*layers[face])) : 0.f;
        for (UINT at = 0; at < SIDE * SIDE; ++at) {
          const float alpha = DirectX::PackedVector::XMConvertHalfToFloat(slice[(size_t{at / SIDE} * bridge_ns::RT_ENVIRONMENT_SIZE) + (at % SIDE)][3]);
          wrong += (std::abs(alpha - expected) > ((layers[face] && *layers[face] > 0) ? 1.f / 128.f : 0.f)) ? 1 : 0;  // the slices are R8, each layer rounds
        }
      }
      return wrong;
    };
    const auto wrong_alpha = [&](const Drawn& cube, const std::array<std::optional<UINT>, 6>& layers) {
      const Asked asked = ask_whole(true, cube.view.Get());
      return alpha_off(layers) + (asked.whole ? 0 : 1);
    };
    constexpr std::array<std::optional<UINT>, 6> UNKNOWN = {};
    constexpr std::array<std::optional<UINT>, 6> BY_FACE = {0u, 1u, 2u, 3u, 4u, 5u};
    constexpr std::array<std::optional<UINT>, 6> ALL_SKY = {0u, 0u, 0u, 0u, 0u, 0u};
    const Drawn cube = drawn_cube();
    const size_t unknown = wrong_alpha(cube, UNKNOWN);
    Bar(unknown == 0, std::format("B16 a cube nobody saw drawn: {} texels with a cover", unknown));
    {
      const rt::Settings kept_settings = std::exchange(runtime.settings, {});
      const bool kept_active = rt::internal::active.exchange(false);
      auto kept_objects = std::exchange(runtime.objects, {});
      draw_sky(cube, 6, true);
      runtime.objects = std::move(kept_objects);
      rt::internal::active = kept_active;
      runtime.settings = kept_settings;
    }
    const size_t drawn = wrong_alpha(cube, BY_FACE);
    Bar(drawn == 0 && not_back == 0, std::format("B16 drawn with every row off: {} texels off, the game's target or blend not back {} times", drawn, not_back));
    const auto screen = Texture(SIDE, SIDE, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
    ComPtr<ID3D11RenderTargetView> on_screen;
    Must(device->CreateRenderTargetView(screen.Get(), nullptr, on_screen.GetAddressOf()), "the screen");
    draw_dome(on_screen.Get());
    context->ClearState();
    const size_t after_screen = wrong_alpha(cube, BY_FACE);
    Bar(after_screen == 0, std::format("B16 a dome on the screen after it: {} texels off", after_screen));
    ComPtr<ID3D11Resource> same;
    cube.view->GetResource(same.GetAddressOf());
    auto* const kept_fog_sky = std::exchange(runtime.objects.fog_sky_resource, same.Get());
    const size_t one_cube = wrong_alpha(cube, ALL_SKY);
    runtime.objects.fog_sky_resource = kept_fog_sky;
    Bar(one_cube == 0, std::format("B16 the fog reads the same cube: {} texels off", one_cube));
    const std::string share = "(seen_kind == 2u) ? seen.Load(int4(id, 0)) : float(seen_kind)";
    const auto with_copy = [&](const std::string& instead, const auto& judged) {
      std::string source(copy_text.begin(), copy_text.end());
      const size_t found = source.find(share);
      if (found == std::string::npos) return size_t{0};  // seen as a fault that is not caught
      source.replace(found, share.size(), instead);
      const auto code = Compile(source, "cs_5_0", copy_path.string().c_str());
      const auto kept_copy = std::exchange(runtime.objects.environment_copy_shader, ComputeShader(code->GetBufferPointer(), code->GetBufferSize()));
      const size_t wrong = judged();
      runtime.objects.environment_copy_shader = kept_copy;
      return wrong;
    };
    const Drawn unseen = drawn_cube();
    const size_t always_one = with_copy("1.f", [&] { return wrong_alpha(unseen, UNKNOWN); });
    Bar(always_one != 0, std::format("B16 planted fault P26 the copy's alpha always 1, must be red: {} texels with a cover", always_one));
    const size_t first_face = with_copy("(seen_kind == 2u) ? seen.Load(int4(id.xy, 0, 0)) : float(seen_kind)", [&] { return wrong_alpha(cube, BY_FACE); });
    Bar(first_face != 0, std::format("B16 planted fault P27 the first face's cover in all six, must be red: {} texels off", first_face));
    const Drawn short_cube = drawn_cube();
    draw_sky(short_cube, 5, true);
    const size_t face_short = wrong_alpha(short_cube, UNKNOWN);
    Bar(face_short == 0, std::format("B16 a cube with a face short: {} texels with a cover", face_short));
    const Drawn once = drawn_cube();
    draw_sky(once, 6, false);
    const size_t without_clouds = wrong_alpha(once, BY_FACE);
    Bar(without_clouds != 0, std::format("B16 planted fault P25 the clouds not drawn a second time, must be red: {} texels off", without_clouds));
    // Drawn between the sun's draw, where the frame's copy is made, and the reflection pass. `kept`: as if the drawing said nothing.
    const auto drawn_between = [&](bool kept) {
      const Drawn late = drawn_cube();
      NextFrame();
      runtime.frame = frame.number;
      const uint32_t before = runtime.environment_count;
      const auto copy = [&] { return rt::internal::CopySkyCube(context.Get(), late.view.Get()) == SIDE; };
      bool taken = copy() && copy();
      const uint32_t at_sun = runtime.environment_count - before;
      draw_sky(late, 6, true);
      if (kept) {
        bridge.rt_environment.frame = runtime.frame;
      }
      taken = copy() && taken;
      return std::tuple{taken && at_sun == 1 && runtime.environment_count - before == 2, alpha_off(BY_FACE)};
    };
    const auto [copied_again, again_off] = drawn_between(false);
    Bar(copied_again && again_off == 0, std::format("B16 drawn between the sun's draw and the reflection pass: {}, {} texels off", copied_again ? "one copy more" : "not one copy more", again_off));
    const auto [kept_again, kept_off] = drawn_between(true);
    Bar(!kept_again && kept_off != 0, std::format("B16 planted fault P38 the copy from before the cube's drawing kept, must be red: {} texels off", kept_off));
  }
  rt::internal::host.environment_copy = __rt_environment_copy;
  AmountTests(sky.Get());
  stop = true;
  helper.join();
  bridge.shared = nullptr;
}

// What pictures.py makes its pictures of: a cut of two far views, the card's words and the shader's own normals.
void Pictures() {
  scene.SetWater(EYE[0], EYE[2], SURFACE, 3000., 3000.);
  const Moments map(scene.waves.Get());
  std::vector<std::array<float, 2>> slopes(map.levels[0].size());
  std::ranges::transform(map.levels[0], slopes.begin(), [](const auto& texel) { return std::array{static_cast<float>(texel[0]), static_cast<float>(texel[1])}; });
  Save("picture_map.bin", slopes);
  ComPtr<ID3D11PixelShader> own;
  const auto& code = water::wave_map_shaders[PLANE];
  Must(device->CreatePixelShader(code.data(), code.size(), nullptr, own.GetAddressOf()), "the shader's own normal");
  constexpr UINT LEFT = 1240, WIDE = 1360, TALL = 640;
  std::string list;
  for (const auto& [name, eye, away] : {std::tuple{"30m", 30., 300.}, std::tuple{"6m", 6., 120.}}) {
    LookFrom({EYE[0], SURFACE + eye, EYE[2]}, {away * 0.8, -eye, away * 0.6}, SURFACE - 1.5);
    NextFrame();
    ClearTargets();
    DrawRiver(PLANE);
    const auto words = ReadLobe();
    Bind(PLANE);
    context->PSSetShader(own.Get(), nullptr, 0);
    context->Draw(6, 0);
    const auto normals = Read<Half4>(scene.targets[0].Get());
    UINT top = 0;
    while (top + TALL < H && words[(size_t{top} * W) + (W / 2)][0] == 0) ++top;
    std::vector<Words> cut_words;
    std::vector<Half4> cut_normals;
    for (UINT y = top; y < top + TALL; ++y) {
      const size_t row = (size_t{y} * W) + LEFT;
      cut_words.insert(cut_words.end(), words.begin() + static_cast<ptrdiff_t>(row), words.begin() + static_cast<ptrdiff_t>(row + WIDE));
      cut_normals.insert(cut_normals.end(), normals.begin() + static_cast<ptrdiff_t>(row), normals.begin() + static_cast<ptrdiff_t>(row + WIDE));
    }
    Save(std::format("picture_{}_words.bin", name), cut_words);
    Save(std::format("picture_{}_normals.bin", name), cut_normals);
    std::string inverse;
    for (const double value : WaterPlaces{}.inverse) inverse += std::format("{}{}", inverse.empty() ? "" : ", ", value);
    list += std::format("{}\"{}\": {{\"size\": [{}, {}], \"at\": [{}, {}], \"eye\": [{}, {}, {}], \"surface\": {}, \"inverse\": [{}]}}", list.empty() ? "" : ", ", name, WIDE, TALL,
                        LEFT, top, scene.seen.position[0], scene.seen.position[1], scene.seen.position[2], SURFACE, inverse);
  }
  std::ofstream(out / "pictures.json") << "{" << list << "}";
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) {
    std::printf("FAIL setup: tests.exe <src\\games\\twattila> <the game's .cso folder> <river_normal.dds> <out> [<the parent's guides .cso>]\n");
    return 1;
  }
  source_folder = argv[1];
  game_folder = argv[2];
  out = argv[4];
  fs::create_directories(out);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_1;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_DEBUG, &LEVEL, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    std::printf("FAIL setup: no D3D11 device\n");
    return 1;
  }
  water::water_shaders = WATERS;
  MakeScene(game_folder, argv[3]);
  MakeTargets();
  MakeAsTheGame();
  scene.refraction = ViewOf(Texture(W / 2, H / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D11_BIND_SHADER_RESOURCE).Get());
  scene.SetWater(EYE[0], EYE[2], SURFACE);
  scene.SetSun(45., 40.);
  FarTests();
  NearTests();
  MadeByTheGameTests();
  GameBitsTests();
  GlitterTests();
  NotTakenTests();
  FlatTests();
  GuidesTests(argc > 5 ? fs::path(argv[5]) : fs::path{});
  RequestTests();
  Pictures();

  ComPtr<ID3D11InfoQueue> messages;
  size_t errors = 0;
  if (SUCCEEDED(device.As(&messages))) {
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages->GetMessage(index, nullptr, &bytes);
      std::vector<std::byte> room(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(room.data());
      messages->GetMessage(index, message, &bytes);
      // The maps' shaders keep the game's other outputs, into nothing: "This is OK" (D3D11).
      if (message->Severity > D3D11_MESSAGE_SEVERITY_WARNING || message->ID == D3D11_MESSAGE_ID_DEVICE_DRAW_RENDERTARGETVIEW_NOT_SET) continue;
      if (++errors <= 12) std::printf("  debug: %s\n", message->pDescription);
    }
  }
  Bar(messages && errors == 0, std::format("B11 the debug layer: {} errors and warnings", errors));
  std::printf("FAR WATER: %s (%d), peak private %.2f GB\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, tw_test::PrivateGb(true));
  return failures;
}
