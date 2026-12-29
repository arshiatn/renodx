// R-2815 S1: NVIDIA's screen-space reflections in Attila (ssr_nvidia.hpp and its shaders), on the graphics card at 3840 x
// 2160, by the add-on's own host code (its hooks around this build's ssr01 / ssr00 and the game's blurs, called as
// addon.cpp and command_action call them). NVIDIA's own march and blur (RTXPT's intro sample, reference.py) are the truth
// of ours. Bars, written before the first run:
// P0 the pyramid: every level the largest of 2 x 2 of the level before, on the processor, bit for bit; 3840 x 2160,
//    1921 x 1079, 3840 x 1600.
// P1 the march against hers (both start off the surface, as her sample's other bounces), over the same pyramid, normals and light: another hit pixel (or one shows something, the other
//    not) on at most 0.1 % of all pixels and 0.3 % of those either shows something on; of the rest, confidence within 2e-3 on
//    99 % of the shown and 99.9 % of all, weight within 1e-3 of its size on 99 % of the shown. Where hers against hers compiled
//    without the optimizer is itself off on more (rounding alone, x 50, of far hits' 1 / depth): 1.1 x that share, and the 99 % for
//    the hits less than 30 times as far away as their ray's start. Three cameras, full and half
//    size, roughness 0 / 0.1 / 0.4 / 0.8, four frames; a turned camera; water; waves (P8's). A cell under 1 % shown is void.
// P1j the same with DLSS's jitter in the projection (hers with it in her two projection lines); and a mirror floor before a
//    wall: the hit within 1 pixel of the exact reflection for 99.9 % of what meets the wall.
// P2 the chain against her blur, level by level on its own input: within 1e-4 of its size (at least 1), light x 1 and x 64;
//    the host's own chain the same within its format (2e-3).
// P3 (S5 for the blurs' own taps) the second blur, full and half size, 100 % and 67 %, no ray tracing objects: over a chain whose levels are numbered and
//    ramped, 16 roughnesses (1 - the gloss as its texture stores it: R-3030) and water: the level roughness x last (half size:
//    one less, at least 0) within 0.02, the ramp
//    within half a texel of 1 / width of its level, the factor the pass's own without its occlusion within 1 %; with no
//    confidence, on water farther than the taps reach from land, both blurs byte for byte the game's shaders, and on land the first and (full size)
//    the second the centre's light alone within 1e-3; half size: what the pass leaves out (the sky) as without the chain.
// P5 20 switches on and off, a new size, the device's end: no reference of ours left on the device; a chain that can not be
//    made: the game's march, one log line, asked for again after a wait (ask_again.hpp), at once when the row is switched or the
//    device goes; the lengths alone refused: the picture without them, the same wait; one of the blurs' shaders refused: neither the pass
//    nor the rays' host (PrepareBlurs, asked in every frame) has them, both by themselves after the same wait. The game's bindings as they were.
// P6 Ray Reconstruction's distance: within 0.5 % of the true length on 99 % of the hits 20 to 60 m away, whatever its roughness
//    guide (over 10000 of them from 0.25 on); 65504 where the confidence is under 0.01. What the pass does not draw (here the
//    sky, given a guide of either kind): 65504 under 0.25, 0 from there on. Full and half size. Water: the same with the bed's
//    guide (1) under it.
// P8 no false hit beside the start: flat water to 600 m with waves in its normal: at most 1 % of its rays end within 2 pixels.
// P9 (S6) the shine at a hit, in closed form: the light with it less the light without = the colour of the filtered sky at the hit's own roughness x 7
//    x the pass's factor x the specular colour within 3e-3 of its size on 99.9 %; the same bits without it where the stencil is 3. (1e-3 while the sky
//    was one plain colour. The card's way between two levels has 8 bits [D3D11], here 1 / 256 of a brightness of 1.7 = 2.3e-3, and a half's step 0.5e-3.)
// P10 the rays' whole reflections with no chain (HoldRays): the first blur gives the rays' own light, every bit, where their mark is 1 and no water is,
//    and the game's blur elsewhere (water keeps it: ruled 12-25); full and half size.
// P11 what the three blur draws have bound with whole ray-traced reflections (rt_scene.hpp's calls: HoldRays, then the chain's draw):
//    the rays alone, over NVIDIA's chain and over AMD's picture: our shader, t47 the rays' light, t48 the material, b10's four words
//    {the water's rays, the rays' form, the chain's kind, its last level}, with a chain the filtered sky at t52, the map at t53, the pass's lighting and
//    parameters at b11 and b12; without either: the draw untouched; after each draw and a frame later the game's own bindings, and none of the
//    rays' views held.
// The sky filtered by roughness for the reflections without rays (R-2839: sky_filter.hpp; sky_reckon.hpp, sky.hpp, whose first lines name NVIDIA's rooms
// looked at). Over a sky of ours and, with run.ps1 -Skies, four saved ones of the game:
// S1 every texel of levels 1 to 7 within 1 % of NVIDIA's 64 draws reckoned on the processor, and level 0 of the held copy.
// S2 against the exact mean of the lobe, texels above and below the horizon apart: levels 1 to 5 mean 1 %, worst 4.5 %; 6 and 7 mean 2.5 %, worst 5 %;
//    the sum of the light 0.985 to 1.01 of the exact. S3 the map's share: mean 0.004, worst 0.012.
// S4 16 roughnesses read the level roughness x 7 within 0.02, in the pass and behind the blurs, both sizes, with a wrapping, biased sampler at s0.
// S5 with P3, S6 with P9.
// S7 half size: a pixel at an outline within 1 % of its own occlusion. S9 brightness: a sky of 1 and a map of 1: every pixel of land is its occlusion
//    within 0.5 %, the game's, ours in its place for the draw alone or a traced one, taken once; 16 roughnesses, both sizes (AMD's method: tw_ssr_amd);
//    nothing where the pass draws nothing. Water at half size: not a bit of it depends on the land's occlusion.
// S8 the host: made once for a change (a draw into the cube, another cube, GenerateMips, an update of it or a copy into it, by the events that Install asks
//    for), not again without; the game's bindings back in every draw; refused or no cube: the game's march, one log line, asked again in the 60th frame; a
//    second view refused: the game's blurs too; no reference on the game's cube left.
// S10 a cube (256 and 1024 a side) whose own further levels are black: the same bits; one bright texel in each 4 x 4 of 1024: their mean within 2 %.
// S11 rays on land, water marched: not a bit of the picture depends on the filtered sky.
// S12 what the half-size blur works out anew, against full size, inside the outlines within 1 %: the place on the sunlit map, the map's level, the occlusion;
//    this also at every drawn pixel to the view's last, each with one of its own, beside skin: at 100 %, at 2560 x 1440, at an odd size, with a far plane;
//    and an occlusion that is of half size itself.
// S13 the map from above under a sky without light: unpainted (plain white) the deep sea's colour, the brightest snow its own, within 0.5 %, both
//    sizes; the game's own reflections there: the same bits as before. Planted: all of it land, a lower bar.
// Planted there ("arm"): the limit on the mixed colour, the lobe of a level more and less, the lower half not held, a left at 0 (S2, S3); the game's level
// 2 copied (S10); the game's sampler, the decoded gloss (at half size in the second blur alone too), roughness x 8 (S4); the occlusion left out and taken
// twice, the view held before ours is there, the rays' not asked, undrawn texels in the factor, the half-size blur without its own read, the land's
// occlusion on water (S9, S7); nine taps on land (S5); the hit's sky at level 0 (S6); the condition
// without the rays (S11); the depth of another pixel, the map at its sharpest, the occlusion at the middle or the first pixel of its 2 x 2, without the
// render share, without a sampler (S12). In the host (sky_host --planted <name>): plain_levels (S3),
// no_build, same_cube, slot_left, update_unasked, built_left (S8), buffers_left (P11).
// NVIDIA's strength in place of the game's factor (Shine on Rough Surfaces, R-2757, R-2839; shine.hpp, whose first lines name NVIDIA's rooms looked at):
// N1 the table of a and b, 64 x 64: every texel within 0.002 of a mean of 1,024 draws reckoned on the processor in doubles, within 0.001 of NVIDIA's own
//    program on this card (reference.py: the root of its half vector kept at 0 or above; as it is, its narrowest lobes lose draws: told, not judged).
// N2 land under a sky and a map of 1, reflectance 0.01, 0.04 and 0.6 of a colour, 16 roughnesses, both sizes: every pixel = the strength in closed form x
//    the game's occlusion within 1 %. N3 the same under a picture of 1 the method is sure of, without the occlusion (AMD's method: N2 in tw_ssr_amd).
// N4 Game's Look: every bit of the picture as with the shaders without the strength, water and land, both sizes. At NVIDIA no bit of water changes but for
//    what its rays met.
// N5 as P9, at a hit of roughness 0.7 and reflectance 0.8: her strength there within 3e-3 on 99.9 %; a hit on water: the same bits as at Game's Look.
// N6 the host: the table made once and only when asked for; refused: the game's march, one log line, there again in the 60th frame; P11 with its bit.
// Planted there: a and b changed round, the table read at roughness squared (N1 to N3, N5), the masking by the roughness, the lobe as wide as it (N1), the
// game's factor (N2, N5), the game's factor left in the pass, the many bounces left out, b whole under an F0 of 0.02 (N2), the occlusion on what the ray met (N3).
// The game's haze between a surface and what its ray met (R-2893: ssr_haze.hlsli, battle_fog.hpp), on a mirror floor before a wall 60 m away in
// a light of 1, the truth in doubles from the exact mirror (haze.hpp, whose first lines name NVIDIA's rooms looked at):
// F1 the light with the haze over the light without = what the haze leaves + its own, in every channel within 0.4 % (half size 0.8 %) on
//    99.9 % of at least 100,000 hits; full and half size, straight on and turned by 60 degrees.
// F1b the same on a floor of roughness 0.9, whose rays weigh about 0.8: the haze's own light stands under the ray's weight too.
// F3 every texel without a hit: the same bits with the haze and without. F4 no numbers, and numbers without the mark: the same bits everywhere.
// F5 Fog Strength 0.5 (0.4 %) and 2 (0.8 %) as F1; 0: the same bits as without the haze.
// F6 the haze lies on the shine at the hit too: (light + shine) x left + own, 0.4 % on 99.9 %.
// H1 the host: a fog draw through the hook with the game's two buffers and its cube (a view from its second level on; the first is black),
//    then the next frame's reflections: the haze within 2 % on 99.9 % of F1's hits, read from the chain's level 0; the view given to the march
//    is an array of cubes, 1 cube, 1 level, from level 1 on; before that draw no haze. (H5: rt_scene never runs in this program.)
// H2 a frame without a fog draw: no views, no reference of ours on the game's cube. H3 the row off: none at once; a new cube of another size: its
//    colour at once; the device's end: no reference left.
// H4 the fog draw leaves the game's compute shader, b0 to b2, t0, u0 and s0 and the draw's own bindings, the march the game's t0 to t9; of two fog
//    draws in one frame the first's numbers count.
// H6 the numbers are the weather's own (1e-5), Fog Strength exactly as handed over, another one from the next fog draw on.
// H7 the texture refused once, and the cube's view: no haze, the reflections stand, one log line each, asked again in the 60th frame behind it; another
//    cube at once.
// Planted faults of the haze's shaders ("arm", each over its bar on more than half of the hits): the fog in front of the surface not taken off;
// its own light left out, dimmed again, behind the ray's weight (F1b); the curve begun anew at the mirror; the sky read from the eye to the hit, in
// the view's axes, the way turned round; WIRING: the eye's place left out; the haze before the shine (F6); the strength not used, or as a factor (F5).
// Planted in the host (run.ps1, a second program: tests.exe .. haze_host --planted <name>), each caught by the bar in brackets: plain_cube (H1), first_level (H1),
// eight_views (H4), every_draw (H4), kept (H2), strength (H6), asked_always, another_waits (H7).
// Must fail, each printed as "arm": P5 a shader refused once never asked for again, and asked for in every frame;
// P11 the rays not held (the early return without a chain), their form left 0 with a chain;
// P1 the ray's depth at the cell's near edge; P3 the pass's occlusion on the reflection, the
// gloss as the G-buffer holds it for the stored one (roughness 1 - w);
// P6 the march's lengths left out from 0.25 on, 65504 without a ray at every roughness; P8 the start on the surface (over 20 %);
// P9 the specular colour left out; P10 the game's blur alone.
// tests.exe <repo root> <reference.py's out folder> <the game's .cso folder> [time | (haze_host | sky_host) [--planted <name>] | skies <folder>]
// time: no bar; the GPU time of the three passes and their shares (a report, beside whatever else runs). haze_host: H1 to H7 alone; sky_host: S8, S3 and P11.
#include <embed/rt_fog_numbers.h>

#include "./haze.hpp"
#include "./pass.hpp"
#include "./shine.hpp"
#include "./sky.hpp"

namespace {

// What the march adds the environment at a hit from: the pass's reflectance (in w), cube, map and stencil, its b1 and b2. Null: none
// added (no stencil), as the cells that read the hit's pixel out of the light need it.
struct Shine {
  ID3D11ShaderResourceView* colour = nullptr;
  ID3D11ShaderResourceView* environment = nullptr;
  ID3D11ShaderResourceView* terrain = nullptr;
  ID3D11ShaderResourceView* stencil = nullptr;
  ID3D11Buffer* lighting = nullptr;
  ID3D11Buffer* parameters = nullptr;
  ID3D11ShaderResourceView* table = nullptr;  // NVIDIA's strength in place of the game's factor
};

// The add-on's march shader alone, into 32-bit textures; `shader`: ours or a changed one.
void March(const Scene& scene, ID3D11ComputeShader* shader, bool half_size, uint32_t frame, const Surface& light, const Surface& length,
           const Shine& shine = {}, const Haze& haze = {}) {
  const auto view = scene.shot.view;
  const UINT by = half_size ? 2 : 1;
  const nv::internal::MarchSettings settings = {.view_size = view, .chain_size = {(view[0] + by - 1) / by, (view[1] + by - 1) / by},
                                                .buffers_scale = 1.f / by, .frame = frame, .steps = 512, .top_level = 11,
                                                .nvidia_shine = (shine.table != nullptr) ? 1u : 0u};
  context->CSSetSamplers(0, 1, linear_clamp.GetAddressOf());
  Dispatch(shader, {scene.camera.Get(), Constants(settings).Get(), shine.lighting, shine.parameters},
           {scene.normal.srv.Get(), nv::internal::runtime.objects.pyramid.view.Get(), scene.light.srv.Get(), scene.material.srv.Get(),
            shine.colour, shine.environment, shine.terrain, shine.stencil, haze.numbers.Get(), haze.sky.Get(), shine.table},
           {light.uav.Get(), length.uav.Get()}, settings.chain_size[0], settings.chain_size[1]);
}

// NVIDIA's own (reference.py), over the same pyramid.
void HerMarch(const Scene& scene, ID3D11ComputeShader* shader, uint32_t frame, const Surface& light) {
  const Matrix view = View(scene.shot);
  const auto offset = Offset(scene.shot);
  struct {
    std::array<std::array<float, 4>, 3> view_rows = {};
    std::array<float, 4> projection = {};
    std::array<float, 4> screen = {};
    std::array<uint32_t, 4> march = {};
    uint32_t frame = 0;
  } push = {.projection = {1.f / SCALE_X, 1.f / SCALE_Y, 1.f, offset[0]},
            .screen = {static_cast<float>(scene.shot.view[0]), static_cast<float>(scene.shot.view[1]), 0.f, offset[1]},
            .march = {512u, 0u, 0u, 11u},
            .frame = frame};
  const std::array<float, 3> diagonal = {SCALE_X, SCALE_Y, 0.f};
  for (int row = 0; row < 3; ++row) push.view_rows[row] = {view[row][0], view[row][1], view[row][2], diagonal[row]};
  const std::array<ID3D11SamplerState*, 2> samplers = {linear_clamp.Get(), point_clamp.Get()};
  context->CSSetSamplers(0, 2, samplers.data());
  const auto& pyramid = nv::internal::runtime.objects.pyramid;
  Dispatch(shader, {Constants(push).Get()},
           {pyramid.view.Get(), pyramid.level_views[0].Get(), scene.octahedral.srv.Get(), scene.roughness.srv.Get(), scene.light.srv.Get()},
           {light.uav.Get()}, scene.shot.view[0], scene.shot.view[1]);
}

constexpr char MARCH[] = "src/games/twattila/ssr_nvidia.cs_5_0.hlsl";

enum Count { ALL, SHOWN, OTHER, CONFIDENCE, WEIGHT, SURFACE, SURE, CONFIDENCE_NEAR, COUNTS };

std::array<uint32_t, COUNTS> Compare(const Scene& scene, const Surface& ours, const Surface& hers, bool half_size) {
  static const auto SHADER = Compute(Compile("test/tw_ssr_nvidia/compare.cs_5_0.hlsl", "cs_5_0"));
  const auto view = scene.shot.view;
  const UINT by = half_size ? 2 : 1;
  struct {
    std::array<uint32_t, 2> view = {};
    std::array<uint32_t, 2> texels = {};
    float scale = 1.f;
  } const settings = {.view = view, .texels = {(view[0] + by - 1) / by, (view[1] + by - 1) / by}, .scale = 1.f / by};
  D3D11_BUFFER_DESC desc = {.ByteWidth = COUNTS * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  std::array<uint32_t, COUNTS> counts = {};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = counts.data()};
  ComPtr<ID3D11Buffer> buffer;
  Must(device->CreateBuffer(&desc, &initial, buffer.GetAddressOf()), "the counts");
  const D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                     .Buffer = {.NumElements = COUNTS, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  ComPtr<ID3D11UnorderedAccessView> uav;
  Must(device->CreateUnorderedAccessView(buffer.Get(), &uav_desc, uav.GetAddressOf()), "the counts' view");
  Dispatch(SHADER.Get(), {Constants(settings).Get()}, {ours.srv.Get(), hers.srv.Get(), scene.depth.srv.Get()}, {uav.Get()}, settings.texels[0], settings.texels[1]);
  desc = {.ByteWidth = COUNTS * 4, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  Must(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()), "a staging buffer");
  context->CopyResource(staging.Get(), buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the counts");
  std::memcpy(counts.data(), mapped.pData, sizeof(counts));
  context->Unmap(staging.Get(), 0);
  return counts;
}

// `confidence_off`: the most of the shown whose confidence may be off.
bool JudgeMarch(const std::array<uint32_t, COUNTS>& counts, bool must_fail, const std::string& name, double confidence_off = 0.01) {
  const double all = counts[ALL];
  const double shown = std::max(counts[SHOWN], 1u);
  const std::string text = std::format("{}: {:.1f} % shown; another hit {:.4f} % of all, {:.4f} % of the shown; confidence off {:.4f} % (at most {:.4f} %; hits near enough {:.4f} %), weight off {:.4f} %", name,
                                       100. * counts[SHOWN] / all, 100. * counts[OTHER] / all, 100. * counts[OTHER] / shown,
                                       100. * counts[CONFIDENCE] / shown, 100. * confidence_off, 100. * counts[CONFIDENCE_NEAR] / shown,
                                       100. * counts[WEIGHT] / shown);
  if (counts[SHOWN] < 0.01 * all) {
    std::printf("VOID %s\n", text.c_str());
    ++failures;
    return false;
  }
  return Bar(counts[OTHER] <= 0.001 * all && counts[OTHER] <= 0.003 * shown && counts[CONFIDENCE] <= confidence_off * shown
                 && counts[CONFIDENCE_NEAR] <= 0.01 * shown && counts[CONFIDENCE] <= 0.001 * all
                 && counts[WEIGHT] <= 0.01 * shown,
             must_fail, text);
}

void TestPyramid() {
  for (const std::array<UINT, 2> size : {std::array<UINT, 2>{W, H}, {1921, 1079}, {3840, 1600}}) {
    const Scene scene = MakeScene({.name = "pyramid", .view = size, .textures = size});
    const Pass pass = MakePass(scene, false);
    NewFrame();
    if (!DrawReflections(scene, pass, false)) {
      Bar(false, false, "P0 the hook made nothing");
      return;
    }
    const auto& pyramid = nv::internal::runtime.objects.pyramid;
    const auto depth = Read<float>(scene.depth.srv.Get());
    std::vector<float> before(depth.size());
    std::ranges::transform(depth, before.begin(), [](float value) { return value < 1.f ? 1.f - value : 0.f; });
    size_t different = 0;
    size_t texels = 0;
    size_t surfaces = 0;
    std::array<UINT, 2> before_size = size;
    for (UINT level = 0; level < pyramid.level_views.size(); ++level) {
      const std::array<UINT, 2> level_size = {std::max(size[0] >> level, 1u), std::max(size[1] >> level, 1u)};
      std::vector<float> expected(size_t{level_size[0]} * level_size[1]);
      if (level == 0) {
        expected = before;
        surfaces = static_cast<size_t>(std::ranges::count_if(before, [](float value) { return value > 0.f; }));
      } else {
        for (UINT y = 0; y < level_size[1]; ++y) {
          for (UINT x = 0; x < level_size[0]; ++x) {
            float nearest = 0.f;
            for (UINT k = 0; k < 4; ++k) {
              const UINT from_x = x * 2 + (k & 1);
              const UINT from_y = y * 2 + (k >> 1);
              if (from_x < before_size[0] && from_y < before_size[1]) nearest = std::max(nearest, before[size_t{from_y} * before_size[0] + from_x]);
            }
            expected[size_t{y} * level_size[0] + x] = nearest;
          }
        }
      }
      const auto made = Read<float>(pyramid.view.Get(), level);
      for (size_t index = 0; index < expected.size(); ++index) different += (std::bit_cast<uint32_t>(made[index]) != std::bit_cast<uint32_t>(expected[index])) ? 1 : 0;
      texels += expected.size();
      before = std::move(expected);
      before_size = level_size;
    }
    Bar(different == 0 && surfaces != 0 && before_size == std::array<UINT, 2>{1, 1}, false,
        std::format("P0 pyramid {} x {}, {} levels: {} of {} texels differ", size[0], size[1], pyramid.level_views.size(), different, texels));
  }
}

void TestMarch() {
  const auto ours = Compute(__ssr_nvidia.data(), __ssr_nvidia.size());
  const auto near_edge = Compute(Compile("src/games/twattila/ssr_nvidia.cs_5_0.hlsl", "cs_5_0", {{"cell_end / line_length", "way / line_length"}}));
  const auto load = [](const char* name) {
    const auto code = ReadFile(reference_folder + "/" + name);
    return Compute(code.data(), code.size());
  };
  const auto hers = load("hers.cso");
  const auto hers_jitter = load("hers_jitter.cso");
  const auto hers_strict = load("hers_strict.cso");
  const Surface our_light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface her_light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface strict_light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, H, DXGI_FORMAT_R32G32_FLOAT);
  std::vector<Shot> shots;
  for (const float roughness : {0.f, 0.1f, 0.4f, 0.8f}) {
    shots.push_back({.name = "eye 1.5 m", .eye = {0.f, 1.5f, 0.f}, .pitch = 4.f, .roughness = roughness});
    shots.push_back({.name = "eye 8 m", .eye = {0.f, 8.f, 0.f}, .pitch = 5.f, .roughness = roughness});
    shots.push_back({.name = "eye 20 m", .eye = {0.f, 20.f, 0.f}, .pitch = 10.f, .roughness = roughness});
  }
  shots.push_back({.name = "eye 8 m, turned 30 degrees", .eye = {-40.f, 8.f, 0.f}, .yaw = 30.f, .roughness = 0.1f});
  shots.push_back({.name = "eye 8 m, water", .roughness = 0.6f, .water = true});
  shots.push_back({.name = "eye 8 m, jitter", .roughness = 0.1f, .jitter = {0.4f, -0.3f}});
  shots.push_back({.name = "eye 8 m, jitter", .roughness = 0.4f, .jitter = {0.4f, -0.3f}});
  shots.push_back({.name = "waves", .kind = 3, .eye = {0.f, 10.f, 0.f}, .roughness = 0.6f, .water = true});
  for (const Shot& shot : shots) {
    const Scene scene = MakeScene(shot);
    NewFrame();
    DrawReflections(scene, MakePass(scene, false), false);  // the pyramid
    const bool jittered = shot.jitter != std::array<float, 2>{};
    std::array<std::array<uint32_t, COUNTS>, 2> sums = {};
    std::array<uint32_t, COUNTS> strict = {};  // hers against hers without the optimizer
    for (uint32_t frame = 0; frame < 4; ++frame) {
      HerMarch(scene, (jittered ? hers_jitter : hers).Get(), frame, her_light);
      if (!jittered) {
        HerMarch(scene, hers_strict.Get(), frame, strict_light);
        const auto counts = Compare(scene, strict_light, her_light, false);
        for (size_t index = 0; index < COUNTS; ++index) strict[index] += counts[index];
      }
      for (const bool half_size : {false, true}) {
        March(scene, ours.Get(), half_size, frame, our_light, length);
        const auto counts = Compare(scene, our_light, her_light, half_size);
        for (size_t index = 0; index < COUNTS; ++index) sums[half_size ? 1 : 0][index] += counts[index];
      }
    }
    for (const bool half_size : {false, true}) {
      JudgeMarch(sums[half_size ? 1 : 0], false,
                 std::format("{} {}, roughness {:.1f}, {} size, 4 frames", jittered ? "P1j" : "P1", shot.name, shot.roughness, half_size ? "half" : "full"),
                 std::max(0.01, 1.1 * strict[CONFIDENCE] / std::max(strict[SHOWN], 1u)));
    }
    if ((shot.kind == 3 || shot.name == "eye 1.5 m") && shot.roughness >= 0.4f) {
      // Reports: what one float step of the ray's start on the screen alone moves, ours against ours; hers against hers with
      // that and one of its depth, and against her march compiled without the optimizer.
      const auto aside = Compute(Compile(MARCH, "cs_5_0", {{"const float2 start_uv = ScreenPlace(start);", "const float2 start_uv = ScreenPlace(start) + 6e-8f;"}}));
      std::array<uint32_t, COUNTS> sum = {};
      for (uint32_t frame = 0; frame < 4; ++frame) {
        March(scene, ours.Get(), false, frame, our_light, length);
        March(scene, aside.Get(), false, frame, her_light, length);
        const auto counts = Compare(scene, our_light, her_light, false);
        for (size_t index = 0; index < COUNTS; ++index) sum[index] += counts[index];
      }
      std::printf("REPORT P1 %s, roughness %.1f, ours against ours with the start one float step aside: another hit %.4f %% of the shown, confidence off %.4f %%\n",
                  shot.name.c_str(), shot.roughness, 100. * sum[OTHER] / std::max(sum[SHOWN], 1u), 100. * sum[CONFIDENCE] / std::max(sum[SHOWN], 1u));
      for (const char* arm : {"hers_aside", "hers_strict"}) {
        const auto other = load((std::string(arm) + ".cso").c_str());
        sum = {};
        for (uint32_t frame = 0; frame < 4; ++frame) {
          HerMarch(scene, hers.Get(), frame, her_light);
          HerMarch(scene, other.Get(), frame, our_light);
          const auto counts = Compare(scene, our_light, her_light, false);
          for (size_t index = 0; index < COUNTS; ++index) sum[index] += counts[index];
        }
        std::printf("REPORT P1 %s, roughness %.1f, hers against %s: another hit %.4f %% of the shown, confidence off %.4f %%\n", shot.name.c_str(), shot.roughness,
                    arm, 100. * sum[OTHER] / std::max(sum[SHOWN], 1u), 100. * sum[CONFIDENCE] / std::max(sum[SHOWN], 1u));
      }
    }
    if (shot.name == "eye 8 m" && shot.roughness == 0.1f) {
      March(scene, near_edge.Get(), false, 3, our_light, length);
      JudgeMarch(Compare(scene, our_light, her_light, false), true, "P1 the ray's depth at the cell's near edge");
    }
  }

  // The mirror floor (y 0) before the wall (z 60): the exact reflection on the screen.
  const Shot shot = {.name = "mirror", .kind = 2, .eye = {0.f, 10.f, 0.f}, .pitch = 5.f, .roughness = 0.1f, .jitter = {0.4f, -0.3f}};
  const Scene scene = MakeScene(shot);
  NewFrame();
  DrawReflections(scene, MakePass(scene, false), false);
  const auto mirror = Compute(Compile("src/games/twattila/ssr_nvidia.cs_5_0.hlsl", "cs_5_0",
                                      {{"HalfVector(to_eye, normal, max(roughness * roughness, 1e-3f), random)", "normal"}}));
  March(scene, mirror.Get(), false, 0, our_light, length);
  const auto light = Read<std::array<float, 4>>(our_light.srv.Get());
  const auto depth = Read<float>(scene.depth.srv.Get());
  const Matrix view = View(shot);
  const auto offset = Offset(shot);
  size_t meets = 0;
  size_t found = 0;
  size_t near_enough = 0;
  double worst = 0.;
  for (UINT y = 0; y < H; ++y) {
    for (UINT x = 0; x < W; ++x) {
      const size_t index = size_t{y} * W + x;
      if (depth[index] >= 1.f) continue;
      // The view ray, its floor point and the wall's point the mirrored ray meets.
      const std::array<double, 3> along = {((x + 0.5) / W * 2. - 1. - offset[0]) / SCALE_X, (1. - (y + 0.5) / H * 2. - offset[1]) / SCALE_Y, 1.};
      std::array<double, 3> direction = {};
      for (int k = 0; k < 3; ++k) direction[k] = along[0] * view[k][0] + along[1] * view[k][1] + along[2] * view[k][2];
      if (direction[1] >= 0.) continue;
      const double way = -10. / direction[1];
      const double lift = 0.001 * way * std::hypot(direction[0], direction[1], direction[2]);  // the ray's start off the floor
      const double floor_z = way * direction[2];
      if (floor_z >= 60.) continue;
      const double further = (60. - floor_z) / direction[2];
      const std::array<double, 3> hit = {(way + further) * direction[0], lift - further * direction[1] - 10., 60.};  // from the eye
      if (hit[1] + 10. > 40.) continue;
      std::array<double, 3> seen = {};
      for (int k = 0; k < 3; ++k) seen[k] = hit[0] * view[0][k] + hit[1] * view[1][k] + hit[2] * view[2][k];
      const double hit_x = ((seen[0] * SCALE_X / seen[2] + offset[0]) * 0.5 + 0.5) * W;
      const double hit_y = (0.5 - (seen[1] * SCALE_Y / seen[2] + offset[1]) * 0.5) * H;
      if (seen[2] <= 0. || hit_x < 1. || hit_x > W - 1. || hit_y < 1. || hit_y > H - 1.) continue;
      ++meets;
      if (light[index][3] <= 0.f || light[index][2] <= 0.f) continue;
      ++found;
      const double apart = std::max(std::abs(light[index][0] / light[index][2] - 0.5 - hit_x), std::abs(light[index][1] / light[index][2] - 0.5 - hit_y));
      worst = std::max(worst, apart);
      near_enough += (apart <= 1.) ? 1 : 0;
    }
  }
  Bar(meets > 100000 && found >= 0.99 * meets && near_enough >= 0.999 * found, false,
      std::format("P1j mirror floor before a wall: {} of {} rays found it, {:.4f} % within a pixel of the exact reflection, the worst {:.2f}", found, meets,
                  100. * near_enough / std::max<size_t>(found, 1), worst));
}

void TestChain() {
  const auto code = ReadFile(reference_folder + "/hers_blur.cso");
  const auto hers = Compute(code.data(), code.size());
  const auto ours = Compute(__ssr_nvidia_blur.data(), __ssr_nvidia_blur.size());
  const auto blur = [&](ID3D11ComputeShader* shader, bool her_own, ID3D11ShaderResourceView* source, UINT source_width, UINT source_height, const Surface& out,
                        UINT width, UINT height) {
    const auto constants = Constants(std::array<uint32_t, 8>{source_width, source_height, width, height});
    context->CSSetSamplers(0, 1, linear_clamp.GetAddressOf());
    Dispatch(shader, {her_own ? constants.Get() : nullptr}, {source}, {out.uav.Get()}, width, height);
  };
  const Scene scene = MakeScene({.name = "chain", .roughness = 0.4f});
  NewFrame();
  DrawReflections(scene, MakePass(scene, false), false);
  const auto& chain = nv::internal::runtime.objects.chain;
  const UINT levels = static_cast<UINT>(chain.level_views.size());
  // Level 0: the march's own confidence, light of all sizes.
  std::vector<std::array<uint16_t, 4>> marched = Read<std::array<uint16_t, 4>>(chain.view.Get(), 0);
  for (const float brightness : {1.f, 64.f}) {
    std::vector<std::array<float, 4>> first(marched.size());
    for (size_t index = 0; index < first.size(); ++index) {
      uint32_t noise = static_cast<uint32_t>(index) * 2654435761u;
      for (int k = 0; k < 3; ++k) {
        noise = (noise ^ (noise >> 15)) * 2246822519u;
        first[index][k] = static_cast<float>(noise >> 8) / 16777216.f * brightness;
      }
      first[index][3] = Half(marched[index][3]);
    }
    Surface our_level = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, first.data(), 16);
    double worst = 0.;
    size_t lit = 0;
    for (UINT level = 1; level < levels; ++level) {
      const UINT width = std::max(W >> level, 1u);
      const UINT height = std::max(H >> level, 1u);
      const Surface next = Storage(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const Surface truth = Storage(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
      blur(ours.Get(), false, our_level.srv.Get(), 0, 0, next, width, height);
      blur(hers.Get(), true, our_level.srv.Get(), std::max(W >> (level - 1), 1u), std::max(H >> (level - 1), 1u), truth, width, height);
      const auto a = Read<std::array<float, 4>>(next.srv.Get());
      const auto b = Read<std::array<float, 4>>(truth.srv.Get());
      for (size_t index = 0; index < a.size(); ++index) {
        lit += (b[index][3] > 0.f) ? 1 : 0;
        for (int k = 0; k < 4; ++k) worst = std::max(worst, std::abs(double{a[index][k]} - b[index][k]) / std::max(std::abs(b[index][k]), 1.f));
      }
      our_level = next;
    }
    Bar(worst <= 1e-4 && lit > 100000, false, std::format("P2 {} blurs against hers, light x {:.0f}: the worst {:.2e} of its size, {} texels lit", levels - 1, brightness, worst, lit));
  }
  double worst = 0.;
  for (UINT level = 1; level < levels; ++level) {
    const UINT width = std::max(W >> level, 1u);
    const UINT height = std::max(H >> level, 1u);
    const Surface truth = Storage(width, height, DXGI_FORMAT_R32G32B32A32_FLOAT);
    blur(hers.Get(), true, chain.level_views[level - 1].Get(), std::max(W >> (level - 1), 1u), std::max(H >> (level - 1), 1u), truth, width, height);
    const auto a = Read<std::array<uint16_t, 4>>(chain.view.Get(), level);
    const auto b = Read<std::array<float, 4>>(truth.srv.Get());
    for (size_t index = 0; index < a.size(); ++index) {
      for (int k = 0; k < 4; ++k) worst = std::max(worst, std::abs(double{Half(a[index][k])} - b[index][k]) / std::max(std::abs(b[index][k]), 1.f));
    }
  }
  Bar(worst <= 2e-3, false, std::format("P2 the host's own chain against her blur: the worst {:.2e} of its size", worst));
}

void TestBlurs() {
  constexpr int BANDS = 17;  // 16 roughnesses, then water
  const auto game = [](const char* hash) {
    const auto code = ReadFile(game_folder + "/" + hash + ".ps_4_0.cso");
    return Pixel(code.data(), code.size());
  };
  const std::array<ComPtr<ID3D11PixelShader>, 3> game_blurs = {game("0xAEA114D4"), game("0xEAF8F13B"), game("0x81D33CEF")};
  for (const bool half_size : {false, true}) {
    for (const std::array<UINT, 2> view : {std::array<UINT, 2>{W, H}, {2572, 1447}}) {
      const std::string where = std::format("{} size at {:.0f} %", half_size ? "half" : "full", 100. * view[0] / W);
      const Scene scene = MakeScene({.name = "blurs", .view = view, .kind = 2, .yaw = 50.f, .roughness = 0.4f});
      const auto stencil = Read<std::array<uint8_t, 2>>(scene.stencil.srv.Get());
      const Pass pass = MakePass(scene, half_size);
      NewFrame();
      DrawReflections(scene, pass, half_size);
      auto& objects = nv::internal::runtime.objects;

      // The G-buffer the blurs read: a band a roughness, noise in the normals and the specular colour; the pass's targets: noise.
      std::vector<uint32_t> normal(size_t{W} * H), colour(size_t{W} * H), material(size_t{W} * H);
      const auto band_of = [&](UINT y) { return std::min(static_cast<int>(y * BANDS / view[1]), BANDS - 1); };
      const auto gloss_of = [](int band) { return static_cast<uint32_t>(std::lround(255. * ReadGloss(1. - (band / 15.)))); };  // roughness about band / 15
      uint32_t noise = 1;
      const auto next = [&noise] { return (noise = noise * 1664525u + 1013904223u) >> 24; };
      for (UINT y = 0; y < H; ++y) {
        const int band = band_of(y);
        for (UINT x = 0; x < W; ++x) {
          const size_t index = size_t{y} * W + x;
          const uint32_t gloss = (band == BANDS - 1) ? 100u : gloss_of(band);
          normal[index] = (118u + next() % 20u) | ((240u + next() % 15u) << 8) | ((118u + next() % 20u) << 16) | (gloss << 24);
          colour[index] = 0x20808080u;
          material[index] = (100u + next() % 100u) | ((100u + next() % 100u) << 8) | ((100u + next() % 100u) << 16) | (((band == BANDS - 1) ? 4u : 0u) << 24);
        }
      }
      const Surface gbuffer_normal = MakeSurface(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, 0, normal.data(), 4);
      const Surface gbuffer_colour = MakeSurface(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, 0, colour.data(), 4);
      const Surface gbuffer_material = MakeSurface(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, 0, material.data(), 4);
      // The first blur has no material of its own: ours reads the one the pass had.
      std::vector<std::array<float, 4>> pass_material(material.size());
      for (size_t index = 0; index < material.size(); ++index) {
        for (int k = 0; k < 4; ++k) pass_material[index][k] = ((material[index] >> (8 * k)) & 255u) / 255.f;
      }
      context->UpdateSubresource(scene.material.texture.Get(), 0, nullptr, pass_material.data(), W * 16, 0);
      const UINT by = half_size ? 2 : 1;
      std::vector<std::array<float, 4>> environment(size_t{W / by} * (H / by));
      for (auto& texel : environment) texel = {next() / 64.f, next() / 64.f, next() / 64.f, 1.f};
      const Surface pass_light = MakeSurface(W / by, H / by, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, environment.data(), 16);
      // Its x the blur's width, its y the factor 0.8 with an occlusion of 0.3 (half size: the occlusion alone).
      constexpr float FACTOR = 0.8f;
      constexpr float OCCLUSION = 0.3f;
      std::vector<std::array<float, 2>> width_factor(environment.size());
      for (auto& texel : width_factor) texel = {next() / 255.f, half_size ? OCCLUSION : (FACTOR * OCCLUSION)};
      const Surface pass_parameters = MakeSurface(W / by, H / by, DXGI_FORMAT_R32G32_FLOAT, 0, width_factor.data(), 8);
      if (!half_size) {
        constexpr FLOAT MARK[4] = {FACTOR, 1.f};
        context->ClearRenderTargetView(objects.mark_rtv.Get(), MARK);
      }
      // The chain: level number, a ramp, 1; its confidence.
      const auto fill_chain = [&](float confidence) {
        ComPtr<ID3D11Resource> texture;
        objects.chain.view->GetResource(texture.GetAddressOf());
        const auto to_half = [](float value) {
          if (value == 0.f) return uint16_t{0};
          int exponent = 0;
          const float mantissa = std::frexp(value, &exponent);
          return static_cast<uint16_t>(((exponent + 14) << 10) + static_cast<int>(std::lround(mantissa * 2048.f)) - 1024);
        };
        for (UINT level = 0; level < objects.chain.level_views.size(); ++level) {
          const UINT width = std::max(objects.chain.size[0] >> level, 1u);
          const UINT height = std::max(objects.chain.size[1] >> level, 1u);
          std::vector<std::array<uint16_t, 4>> texels(size_t{width} * height);
          for (size_t index = 0; index < texels.size(); ++index) {
            texels[index] = {to_half(static_cast<float>(level)), to_half((index % width + 0.5f) / width), to_half(1.f), to_half(confidence)};
          }
          context->UpdateSubresource(texture.Get(), level, nullptr, texels.data(), width * 8, 0);
        }
      };
      struct {
        int32_t flags = 0;
        float min_normal_dot = 0.98f;
        float min_depth = 0.5f;
        float buffers_scale = 1.f;
      } const blur_constants = {.buffers_scale = 1.f / by};
      const auto constants = Constants(blur_constants);
      // One blur draw with the game's shader bound: `hooked` through OnBlurDraw.
      const auto draw = [&](int index, bool hooked, const Surface& target, std::array<UINT, 2> size) {
        context->ClearRenderTargetView(target.rtv.Get(), std::array<FLOAT, 4>{}.data());
        context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);
        BindTriangle(size);
        std::array<ID3D11ShaderResourceView*, 6> views = {};
        if (index == 0) views = {gbuffer_normal.srv.Get(), pass_light.srv.Get(), pass_parameters.srv.Get()};
        if (index == 1) views = {gbuffer_normal.srv.Get(), gbuffer_material.srv.Get(), pass_light.srv.Get(), pass_parameters.srv.Get()};
        if (index == 2) views = {gbuffer_normal.srv.Get(), gbuffer_colour.srv.Get(), gbuffer_material.srv.Get(), scene.depth.srv.Get(), pass_light.srv.Get(), pass_parameters.srv.Get()};
        context->PSSetShaderResources(0, 6, views.data());
        std::array<ID3D11SamplerState*, 6> samplers = {};
        for (UINT slot = 0; slot < 6; ++slot) samplers[slot] = ((slot >= static_cast<UINT>(index == 0 ? 1 : (index == 1 ? 2 : 4))) ? linear_clamp : point_clamp).Get();
        context->PSSetSamplers(0, 6, samplers.data());
        const std::array<ID3D11Buffer*, 2> buffers = {scene.camera.Get(), constants.Get()};
        context->PSSetConstantBuffers(0, 2, buffers.data());
        context->PSSetConstantBuffers(13, 1, injected.GetAddressOf());
        context->PSSetShader(game_blurs[index].Get(), nullptr, 0);
        BlurContext command = {.cmd_list = &commands, .matched_shader_hash = nv::BLUR_SHADERS[index]};
        bool taken = false;
        if (hooked) {
          const auto result = nv::internal::OnBlurDraw(command);
          taken = result.finalize_callback != nullptr;
          context->Draw(3, 0);
          if (taken) result.finalize_callback(command, nullptr);
          ComPtr<ID3D11PixelShader> bound;
          context->PSGetShader(bound.GetAddressOf(), nullptr, nullptr);
          std::array<ID3D11ShaderResourceView*, 8> left = {};
          context->PSGetShaderResources(47, 8, left.data());
          std::array<ComPtr<ID3D11ShaderResourceView>, 2> occlusions;
          context->PSGetShaderResources(46, 1, occlusions[0].GetAddressOf());
          context->PSGetShaderResources(55, 1, occlusions[1].GetAddressOf());
          const bool clean = std::ranges::all_of(left, [](const auto* view) { return view == nullptr; }) && !occlusions[0] && !occlusions[1] && bound == game_blurs[index];
          for (auto* resource : left) {
            if (resource != nullptr) resource->Release();
          }
          if (!taken || !clean) Bar(false, false, std::format("P3 {}: blur {} through the hook (taken {}, the game's bindings back {})", where, index, taken, clean));
        } else {
          context->Draw(3, 0);
        }
        Unbind();
      };
      const Surface small_a = MakeSurface(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
      const Surface small_b = MakeSurface(W, H, DXGI_FORMAT_R11G11B10_FLOAT, D3D11_BIND_RENDER_TARGET);
      const Surface exact = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D11_BIND_RENDER_TARGET);
      const int second = half_size ? 2 : 1;
      fill_chain(0.f);
      const auto no_confidence = [&](int index, bool must_fail) {
        const std::array<UINT, 2> size = (index == 0) ? pass.view : view;
        const UINT scale = (index == 0) ? by : 1;
        draw(index, true, small_a, size);
        draw(index, false, small_b, size);
        const auto a = Read<uint32_t>(small_a.srv.Get());
        const auto b = Read<uint32_t>(small_b.srv.Get());
        draw(index, true, exact, size);
        const auto land = Read<std::array<float, 4>>(exact.srv.Get());
        size_t different = 0;
        size_t water = 0;
        size_t off_centre = 0;
        size_t dry = 0;
        for (UINT y = 0; y < size[1]; ++y) {
          for (UINT x = 0; x < size[0]; ++x) {
            const size_t texel = size_t{y} * W + x;
            if (y * scale >= view[1] * (BANDS - 1) / BANDS + 40u) {
              different += (a[texel] != b[texel]) ? 1 : 0;
              water += (b[texel] != 0u) ? 1 : 0;
            } else if (index != 2 && (y + 1) * scale < view[1] * (BANDS - 1) / BANDS) {  // land: 874480 pixels at half size, the least
              const auto& light = environment[size_t{y} * (W / by) + x];
              const double factor = (index == 0) ? 1. : width_factor[texel][1];
              bool centre = true;
              for (int k = 0; k < 3; ++k) {
                const double expected = light[k] * factor * ((index == 0) ? 1. : ((material[texel] >> (8 * k)) & 255u) / 255.);
                centre = centre && std::abs(land[texel][k] - expected) <= 1e-3 * expected + 1e-6;
              }
              off_centre += centre ? 0 : 1;
              ++dry;
            }
          }
        }
        Bar(different == 0 && water > 10000 && off_centre == 0 && (dry > 500000) == (index != 2), must_fail,
            std::format("P3 S5 {}{}: blur {} without confidence: {} of {} pixels of water differ from the game's shader, {} of {} of land are not the centre's light", where, must_fail ? ", nine taps left on land" : "", index == 0 ? "x" : "y",
                        different, water, off_centre, dry));
      };
      for (const int index : {0, second}) no_confidence(index, false);
      if (view[0] == W && !half_size) {
        const auto taps = Compile(BLUR_FILES[1], "ps_4_0", {}, ChangedInclude("rt_reflection_blur.hlsli", "  if (RtFilteredSky((uint)floor(material * 255.f + 0.5f), pass_flags)) return RT_BLUR_CENTRE;", ""));
        const auto ours = std::exchange(objects.game_blurs[1], Pixel(taps->GetBufferPointer(), taps->GetBufferSize()));
        no_confidence(1, true);
        objects.game_blurs[1] = ours;
      }

      const auto judge = [&](bool must_fail, const std::string& name) {
        fill_chain(0.f);
        draw(second, true, exact, view);
        const auto without = Read<std::array<float, 4>>(exact.srv.Get());
        fill_chain(1.f);
        draw(second, true, exact, view);
        const auto with = Read<std::array<float, 4>>(exact.srv.Get());
        const UINT last = static_cast<UINT>(std::bit_width(std::max(view[0], view[1]))) - 1;
        double worst_level = 0.;
        double worst_ramp = 0.;
        double worst_factor = 0.;
        std::array<size_t, BANDS> judged = {};
        size_t left_out = 0;
        size_t left_out_changed = 0;
        for (UINT y = 0; y < view[1]; ++y) {
          const int band = band_of(y);
          const float roughness = (band == BANDS - 1) ? 0.0300061f : static_cast<float>(1. - StoredGloss(gloss_of(band) / 255.));
          const double level = std::clamp(double{roughness} * last - (half_size ? 1. : 0.), 0., static_cast<double>(objects.chain.level_views.size() - 1));
          const double texel = 1. / std::max(objects.chain.size[0] >> static_cast<UINT>(std::ceil(level)), 1u);
          for (UINT x = 0; x < view[0]; ++x) {
            const size_t index = size_t{y} * W + x;
            const auto& value = with[index];
            if (half_size && stencil[index][1] != 1u) {
              ++left_out;
              left_out_changed += (value != without[index]) ? 1 : 0;
              continue;
            }
            const std::array<float, 3> specular = {(material[index] & 255u) / 255.f, ((material[index] >> 8) & 255u) / 255.f, ((material[index] >> 16) & 255u) / 255.f};
            const double factor = value[2] / specular[2];
            if (factor <= 0.) continue;
            ++judged[band];
            worst_level = std::max(worst_level, std::abs(value[0] / specular[0] / factor - level));
            worst_ramp = std::max(worst_ramp, std::max(std::abs(value[1] / specular[1] / factor - (x + 0.5) / view[0]) - texel * 0.5, 0.));
            if (!half_size) worst_factor = std::max(worst_factor, std::abs(factor / FACTOR - 1.));
          }
        }
        // Half size: the pass's factor from the game's own shader over a white environment, x its occlusion.
        if (half_size) {
          std::vector<std::array<float, 4>> ones(environment.size(), {1.f, 1.f, 1.f, 1.f});
          const Surface kept = pass_light;
          context->UpdateSubresource(pass_light.texture.Get(), 0, nullptr, ones.data(), (W / by) * 16, 0);
          draw(second, false, exact, view);
          context->UpdateSubresource(pass_light.texture.Get(), 0, nullptr, environment.data(), (W / by) * 16, 0);
          const auto game_factor = Read<std::array<float, 4>>(exact.srv.Get());
          for (UINT y = 0; y < view[1]; ++y) {
            for (UINT x = 0; x < view[0]; ++x) {
              const size_t index = size_t{y} * W + x;
              if (game_factor[index][2] > 0.f && stencil[index][1] == 1u) worst_factor = std::max(worst_factor, std::abs(with[index][2] * OCCLUSION / game_factor[index][2] - 1.));
            }
          }
        }
        // Lit by both; the ramp is flat within half a texel of the picture's sides, which the texel's half allows.
        Bar(worst_level <= 0.02 && worst_ramp <= 1e-3 && worst_factor <= 0.01 && std::ranges::min(judged) > 1000 && left_out_changed == 0
                && (left_out > 10000) == half_size && with != without, must_fail,
            std::format("P3 {}{}: 16 roughnesses and water: level off by {:.4f}, place by {:.5f} past half a texel, factor by {:.4f}; {} pixels a roughness at least; {} of {} the pass leaves out changed", where, name, worst_level, worst_ramp, worst_factor,
                        std::ranges::min(judged), left_out_changed, left_out));
      };
      judge(false, "");
      if (view[0] == W) {
        const auto ours = objects.game_blurs[second];
        const auto planted = half_size ? Compile("src/games/twattila/shaders/reflections_blur_y_half_0x81D33CEF.ps_4_0.hlsl", "ps_4_0", {{"chain.rgb * (fresnel * r2.xyz)", "chain.rgb * (r3.y * fresnel * r2.xyz)"}})
                                       : Compile("src/games/twattila/shaders/reflections_blur_y_0xEAF8F13B.ps_4_0.hlsl", "ps_4_0", {{"chain.rgb * (mark.x * r2.xyz)", "chain.rgb * (r3.y * r2.xyz)"}});
        objects.game_blurs[second] = Pixel(planted->GetBufferPointer(), planted->GetBufferSize());
        judge(true, ", the pass's occlusion on the reflection");
        const std::string call = half_size ? "SsrNvidiaRoughness(gbuffer_channel_1_sampler.Load(int3(v0.xy, 0)).w, material)"
                                           : "SsrNvidiaRoughness(gbuffer_channel_1_sampler.Load(pixel).w, material)";
        const std::string gloss = half_size ? "gbuffer_channel_1_sampler.Load(int3(v0.xy, 0)).w" : "gbuffer_channel_1_sampler.Load(pixel).w";
        const auto decoded = Compile(half_size ? "src/games/twattila/shaders/reflections_blur_y_half_0x81D33CEF.ps_4_0.hlsl" : "src/games/twattila/shaders/reflections_blur_y_0xEAF8F13B.ps_4_0.hlsl",
                                     "ps_4_0", {{call, "(SsrNvidiaWater(material) ? SSR_NVIDIA_WATER_ROUGHNESS : (1.f - " + gloss + "))"}});
        objects.game_blurs[second] = Pixel(decoded->GetBufferPointer(), decoded->GetBufferSize());
        judge(true, ", the gloss as the G-buffer holds it");
        objects.game_blurs[second] = ours;
      }

      NewFrame();
      std::vector<std::array<float, 4>> whole(size_t{W} * H);
      for (size_t index = 0; index < whole.size(); ++index) {
        whole[index] = {(next() % 32u) / 4.f, (next() % 32u) / 4.f, (next() % 32u) / 4.f, ((index / 16) % 3 == 0) ? 0.f : 1.f};
      }
      const Surface rays = MakeSurface(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, whole.data(), 16);
      const bool ready = nv::PrepareBlurs(context.Get());
      context->PSSetShaderResources(2, 1, gbuffer_material.srv.GetAddressOf());
      context->PSSetShaderResources(47, 1, rays.srv.GetAddressOf());
      const ComPtr<ID3D11Buffer> whole_flags = Constants(std::array<uint32_t, 4>{1u, 1u, 0u, 0u});
      context->PSSetConstantBuffers(10, 1, whole_flags.GetAddressOf());
      nv::HoldRays(&commands);
      Unbind();
      draw(0, false, small_b, pass.view);
      const auto blurred = Read<uint32_t>(small_b.srv.Get());
      for (const bool hooked : {true, false}) {
        draw(0, hooked, small_a, pass.view);
        const auto rounded = Read<uint32_t>(small_a.srv.Get());
        draw(0, hooked, exact, pass.view);
        const auto shown = Read<std::array<float, 4>>(exact.srv.Get());
        std::array<size_t, 2> different = {};
        std::array<size_t, 2> judged = {};
        for (UINT y = 0; y < pass.view[1]; ++y) {
          for (UINT x = 0; x < pass.view[0]; ++x) {
            const size_t index = size_t{y} * W + x;
            const size_t from = half_size ? (size_t{std::min(y * 2 + (x & 1), view[1] - 1)} * W + std::min(x * 2 + (y & 1), view[0] - 1)) : index;
            const auto& ray = whole[from];
            const size_t marked = (ray[3] != 0.f && ((material[from] >> 24) & 4u) == 0u) ? 1 : 0;
            ++judged[marked];
            different[marked] += (marked != 0) ? ((shown[index][0] != ray[0] || shown[index][1] != ray[1] || shown[index][2] != ray[2]) ? 1 : 0)
                                               : ((rounded[index] != blurred[index]) ? 1 : 0);
          }
        }
        Bar(ready && different[0] == 0 && different[1] == 0 && std::ranges::min(judged) > 100000, !hooked,
            std::format("P10 {}{}: {} of {} pixels are not the rays' light, {} of {} not the game's blur", where, hooked ? "" : ", the game's blur alone", different[1], judged[1],
                        different[0], judged[0]));
      }
    }
  }
}

// ID3D11Device::CreateTexture2D, failing for what `refused` says.
using CreateTexture = HRESULT(__stdcall*)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
CreateTexture real_create = nullptr;
bool refuse = false;
bool refuse_lengths = false;
int refused = 0;
HRESULT __stdcall RefusingCreate(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
  if ((refuse && desc->Format == DXGI_FORMAT_R16G16B16A16_FLOAT && desc->MipLevels > 1 && desc->ArraySize == 1) || (refuse_lengths && desc->Format == DXGI_FORMAT_R16G16_FLOAT)) {
    ++refused;
    return E_OUTOFMEMORY;
  }
  return real_create(self, desc, data, texture);
}

void TestLife() {
  const Scene scene = MakeScene({.name = "life", .roughness = 0.1f});
  const Pass pass = MakePass(scene, false);
  const Pass half_pass = MakePass(scene, true);
  const Scene small_scene = MakeScene({.name = "life", .view = {2560, 1440}, .textures = {2560, 1440}, .roughness = 0.1f});
  const Pass small_pass = MakePass(small_scene, false);
  NewFrame();
  DrawReflections(scene, pass, false);
  Unbind();
  Off();
  context->ClearState();
  context->Flush();
  const ULONG before = References(device.Get());
  bool all_ours = true;
  bool none_off = true;
  bool bindings = true;
  for (int turn = 0; turn < 20; ++turn) {
    NewFrame();
    all_ours = DrawReflections(scene, (turn % 2 == 0) ? pass : half_pass, turn % 2 != 0) && all_ours;
    // The game's two targets back, ours not left.
    std::array<ID3D11RenderTargetView*, 3> targets = {};
    context->OMGetRenderTargets(3, targets.data(), nullptr);
    const Pass& drawn = (turn % 2 == 0) ? pass : half_pass;
    bindings = bindings && targets[0] == drawn.reflection.rtv.Get() && targets[1] == drawn.parameters.rtv.Get() && targets[2] == nullptr;
    for (auto* target : targets) {
      if (target != nullptr) target->Release();
    }
    std::array<ID3D11ShaderResourceView*, nv::internal::MARCH_VIEWS> compute_views = {};
    context->CSGetShaderResources(0, nv::internal::MARCH_VIEWS, compute_views.data());
    for (auto* view : compute_views) {
      bindings = bindings && view == nullptr;
      if (view != nullptr) view->Release();
    }
    Unbind();
    Off();
    none_off = !DrawReflections(scene, pass, false) && none_off;
    Unbind();
  }
  context->ClearState();
  context->Flush();
  Bar(all_ours && none_off && bindings && References(device.Get()) == before, false,
      std::format("P5 20 switches: on every time {}, off every time {}, the game's bindings back {}, references on the device {} before, {} after", all_ours, none_off, bindings, before, References(device.Get())));

  NewFrame();
  const bool large = DrawReflections(scene, pass, false);
  Unbind();
  NewFrame();
  const bool small_one = DrawReflections(small_scene, small_pass, false) && nv::internal::runtime.objects.chain.size == std::array<UINT, 2>{2560, 1440}
                         && nv::internal::runtime.objects.pyramid.size == std::array<UINT, 2>{2560, 1440} && nv::internal::runtime.objects.mark_size == std::array<UINT, 2>{2560, 1440};
  Unbind();
  Bar(large && small_one, false, "P5 a new size: every texture of ours has it");
  for (uint32_t frame = 0; frame <= nv::internal::IDLE_FRAMES; ++frame) NewFrame();
  const auto& objects = nv::internal::runtime.objects;
  const bool gone = !objects.pyramid.view && !objects.chain.view && !objects.lengths.view && !objects.mark_rtv && !objects.mark_view;
  const bool again_small = DrawReflections(small_scene, small_pass, false);
  const bool both = again_small && DrawReflections(scene, pass, false) && objects.chain.size == std::array<UINT, 2>{W, H};
  Unbind();
  Bar(gone && again_small && both, false, std::format("P5 {} frames without a pass: the textures gone {}, made again {}; a second view's pass in one frame gets its own chain {}", nv::internal::IDLE_FRAMES, gone, again_small, both));
  nv::OnDestroyDevice(&mock_device);
  context->ClearState();
  context->Flush();
  Bar(References(device.Get()) == before && !nv::internal::runtime.objects.device, false, "P5 the device's end: nothing of ours left on it");

  auto** table = *reinterpret_cast<void***>(device.Get());
  constexpr size_t CREATE_TEXTURE_2D = 5;  // ID3D11DeviceVtbl
  DWORD protection = 0;
  Must(VirtualProtect(&table[CREATE_TEXTURE_2D], sizeof(void*), PAGE_READWRITE, &protection) ? S_OK : E_FAIL, "the device's table");
  real_create = reinterpret_cast<CreateTexture>(table[CREATE_TEXTURE_2D]);
  table[CREATE_TEXTURE_2D] = reinterpret_cast<void*>(&RefusingCreate);
  refuse = true;
  const int lines = log_lines;
  bool any = false;
  for (int frame = 0; frame < 3; ++frame) {
    NewFrame();
    any = DrawReflections(scene, pass, false) || any;
    Unbind();
  }
  // Asked for again in the 60th frame behind the refused one (ask_again.hpp), then 120 frames later.
  const auto draw_after = [&](int frames) {
    for (int frame = 0; frame < frames; ++frame) NewFrame();
    const bool drawn = DrawReflections(scene, pass, false);
    Unbind();
    return drawn;
  };
  const int tries = refused;
  any = draw_after(57) || any;
  const int waited_tries = refused;
  any = draw_after(1) || any;
  const int second_tries = refused;
  refuse = false;
  const bool stays = !draw_after(119);
  const bool by_itself = draw_after(1);
  refuse = true;
  nv::internal::runtime.asked_sizes = {};  // asked for at once: refused again, for the row's switch
  nv::internal::runtime.objects = {};
  any = draw_after(1) || any;
  const int device_tries = refused;
  nv::OnDestroyDevice(&mock_device);  // nothing of ours is on it: it was refused
  any = draw_after(1) || any;
  const bool device_at_once = refused == device_tries + 1;
  refuse = false;
  Off();
  NewFrame();
  const bool again = DrawReflections(scene, pass, false);
  Unbind();
  const int chain_lines = log_lines - lines;
  // The lengths alone: tried in the 1st and the 61st frame, there in the 181st.
  const Surface distance = Storage(W, H, DXGI_FORMAT_R16_FLOAT);
  const Surface guide = Storage(W, H, DXGI_FORMAT_R32_FLOAT);
  refuse_lengths = true;
  refused = 0;
  bool pictures = true;
  std::array<int, 4> length_tries = {};
  std::array<bool, 4> measured = {};
  for (int frame = 1; frame <= 181; ++frame) {
    if (frame == 62) refuse_lengths = false;
    NewFrame();
    pictures = DrawReflections(scene, pass, false, distance.uav.Get(), guide.srv.Get()) && pictures;
    Unbind();
    constexpr std::array<int, 4> LOOKED_AT = {60, 61, 180, 181};
    for (size_t look = 0; look < LOOKED_AT.size(); ++look) {
      if (LOOKED_AT[look] != frame) continue;
      length_tries[look] = refused;
      measured[look] = nv::internal::runtime.measures;
    }
  }
  table[CREATE_TEXTURE_2D] = reinterpret_cast<void*>(real_create);
  VirtualProtect(&table[CREATE_TEXTURE_2D], sizeof(void*), protection, &protection);
  Bar(!any && tries == 1 && waited_tries == 1 && second_tries == 2 && chain_lines == 3 && stays && by_itself && device_at_once && again, false,
      std::format("P5 a chain that can not be made: ours never drawn {}, tries {} in 3 frames, {} in 60, {} in 61, {} log lines for three refusals, waits on {}, back by itself {}, at once after the device's end {}, back after the row's switch {}",
                  !any, tries, waited_tries, second_tries, chain_lines, stays, by_itself, device_at_once, again));
  Bar(pictures && length_tries == std::array<int, 4>{1, 2, 2, 2} && measured == std::array<bool, 4>{false, false, false, true} && log_lines - lines - chain_lines == 1, false,
      std::format("P5 lengths that can not be made: the picture all the same {}, tries {} in 60 frames, {} in 61, {} log line(s), there in frame 180 {}, in 181 {}", pictures, length_tries[0], length_tries[1],
                  log_lines - lines - chain_lines, measured[2], measured[3]));
}

// ID3D11Device::CreatePixelShader, failing while `refuse_shaders`.
using CreatePixelShader = HRESULT(__stdcall*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11PixelShader**);
CreatePixelShader real_create_shader = nullptr;
bool refuse_shaders = false;
int refused_shaders = 0;
HRESULT __stdcall RefusingCreateShader(ID3D11Device* self, const void* code, SIZE_T bytes, ID3D11ClassLinkage* linkage, ID3D11PixelShader** shader) {
  if (refuse_shaders) {
    ++refused_shaders;
    return E_OUTOFMEMORY;
  }
  return real_create_shader(self, code, bytes, linkage, shader);
}

// P5: refused in the 1st and the 61st frame, there in the 181st, for the rays' host and the pass alike.
void TestShadersRefused() {
  const Scene scene = MakeScene({.name = "life", .view = {2560, 1440}, .textures = {2560, 1440}, .roughness = 0.1f});
  const Pass pass = MakePass(scene, false);
  NewFrame();
  DrawReflections(scene, pass, false);  // the test's own shaders are made
  Unbind();
  auto** table = *reinterpret_cast<void***>(device.Get());
  constexpr size_t CREATE_PIXEL_SHADER = 15;  // ID3D11DeviceVtbl
  DWORD protection = 0;
  Must(VirtualProtect(&table[CREATE_PIXEL_SHADER], sizeof(void*), PAGE_READWRITE, &protection) ? S_OK : E_FAIL, "the device's table");
  real_create_shader = reinterpret_cast<CreatePixelShader>(table[CREATE_PIXEL_SHADER]);
  table[CREATE_PIXEL_SHADER] = reinterpret_cast<void*>(&RefusingCreateShader);
  // `left`: what each refused frame leaves of the wait (null: as it is).
  const auto row = [&](const char* arm, void (*left)(twattila::AskAgain* again)) {
    Off();
    refuse_shaders = true;
    refused_shaders = 0;
    const int lines = log_lines;
    constexpr std::array<int, 4> LOOKED_AT = {60, 61, 180, 181};
    std::array<int, 4> tries = {};
    int host_from = 0;  // the first frame that has them; 0: none
    int pass_from = 0;
    for (int frame = 1; frame <= LOOKED_AT.back(); ++frame) {
      if (frame == 62) refuse_shaders = false;
      NewFrame();
      const bool ready = nv::PrepareBlurs(context.Get());
      const bool drawn = DrawReflections(scene, pass, false);
      Unbind();
      if (ready && host_from == 0) host_from = frame;
      if (drawn && pass_from == 0) pass_from = frame;
      if (!ready && left != nullptr) left(&nv::internal::runtime.objects.again);
      for (size_t look = 0; look < LOOKED_AT.size(); ++look) {
        if (LOOKED_AT[look] == frame) tries[look] = refused_shaders;
      }
    }
    refuse_shaders = true;
    refused_shaders = 0;
    Off();
    const bool at_once = !nv::PrepareBlurs(context.Get()) && refused_shaders == 1;  // the row's switch
    nv::OnDestroyDevice(&mock_device);
    const bool device_at_once = !nv::PrepareBlurs(context.Get()) && refused_shaders == 2;
    refuse_shaders = false;
    Bar(tries == std::array<int, 4>{1, 2, 2, 2} && host_from == 181 && pass_from == 181 && log_lines - lines == 1 && at_once && device_at_once, left != nullptr,
        std::format("P5 a blur's shader refused{}: tries {} in 60 frames, {} in 61, {} in 181; the rays' host has them from frame {}, the pass from {} (0: never); {} log line(s); "
                    "at once after the row's switch {}, after the device's end {}",
                    arm, tries[0], tries[1], tries[3], host_from, pass_from, log_lines - lines, at_once, device_at_once));
    Off();
    nv::OnDestroyDevice(&mock_device);
  };
  row("", nullptr);
  row(", never asked for again", [](twattila::AskAgain* again) { again->at = UINT64_MAX; });
  row(", asked for in every frame", [](twattila::AskAgain* again) { *again = {}; });
  table[CREATE_PIXEL_SHADER] = reinterpret_cast<void*>(real_create_shader);
  VirtualProtect(&table[CREATE_PIXEL_SHADER], sizeof(void*), protection, &protection);
}

// P11: one frame's reflection pass and its two blurs; true: everything bound as `words` and the scene say, and back.
bool RaysBound(const Scene& scene, const Pass& pass, bool half_size, nv::Method drawn, bool rays, bool hold, uint32_t form, const std::array<uint32_t, 4>& words) {
  nv::Update(drawn, 1.f, {}, (words[1] & 4u) != 0u);
  const Surface light = MakeSurface(8, 8, DXGI_FORMAT_R16G16B16A16_FLOAT, 0);
  const ComPtr<ID3D11Buffer> rays_flags = Constants(std::array<uint32_t, 4>{words[0], 3u, 0u, 0u});
  const Surface traced = MakeSurface(8, 8, DXGI_FORMAT_R8_UNORM, 0);  // the rays' occlusion
  const std::array<ULONG, 2> held_before = {References(light.srv.Get()), References(traced.srv.Get())};
  bool right = nv::PrepareBlurs(context.Get());
  SetRenderSize(scene.shot);
  BindReflectionPass(scene, pass);
  if (rays) {
    context->PSSetShaderResources(47, 1, light.srv.GetAddressOf());
    context->PSSetConstantBuffers(10, 1, rays_flags.GetAddressOf());
    if (hold) nv::HoldRays(&commands);
  }
  context->PSSetShaderResources(46, 1, traced.srv.GetAddressOf());
  if (drawn != nv::Method::GAME) {
    right = nv::OnReflectionDraw(&commands, false, form) && right;
    nv::OnReflectionDrawn(&commands, nullptr, nullptr, false);
  }
  Unbind();
  // The game's own things in our slots.
  const Surface other = MakeSurface(8, 8, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
  const ComPtr<ID3D11Buffer> games = Constants(std::array<uint32_t, 4>{});
  std::array<ID3D11ShaderResourceView*, 8> own = {};
  own.fill(other.srv.Get());
  const auto bound = [&] {
    std::array<ComPtr<ID3D11ShaderResourceView>, 8> views;
    for (UINT slot = 0; slot < 8; ++slot) context->PSGetShaderResources(47 + slot, 1, views[slot].GetAddressOf());
    return views;
  };
  const auto occlusions_bound = [&] {
    std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
    context->PSGetShaderResources(46, 1, views[0].GetAddressOf());
    context->PSGetShaderResources(55, 1, views[1].GetAddressOf());
    return views;
  };
  const auto buffer_bound = [&](UINT slot) {
    ComPtr<ID3D11Buffer> buffer;
    context->PSGetConstantBuffers(slot, 1, buffer.GetAddressOf());
    return buffer;
  };
  const auto flags_bound = [&] { return buffer_bound(10); };
  const auto shader_bound = [&] {
    ComPtr<ID3D11PixelShader> shader;
    context->PSGetShader(shader.GetAddressOf(), nullptr, nullptr);
    return shader;
  };
  const auto sampler_bound = [&] {
    ComPtr<ID3D11SamplerState> sampler;
    context->PSGetSamplers(8, 1, sampler.GetAddressOf());
    return sampler;
  };
  const auto& objects = nv::internal::runtime.objects;
  const ComPtr<ID3D11PixelShader> game_shader = Pixel(__0x47D75349.data(), __0x47D75349.size());  // any shader but ours
  const auto blurs = [&](bool taken) {
    bool as_said = true;
    for (const size_t index : {size_t{0}, half_size ? size_t{2} : size_t{1}}) {
      context->PSSetShader(game_shader.Get(), nullptr, 0);
      context->PSSetShaderResources(47, 8, own.data());
      for (const UINT slot : {46u, 55u}) context->PSSetShaderResources(slot, 1, other.srv.GetAddressOf());
      context->PSSetSamplers(8, 1, point_clamp.GetAddressOf());
      for (const UINT slot : {10u, 11u, 12u}) context->PSSetConstantBuffers(slot, 1, games.GetAddressOf());
      BlurContext command = {.cmd_list = &commands, .matched_shader_hash = nv::BLUR_SHADERS[index]};
      const auto result = nv::internal::OnBlurDraw(command);
      as_said = as_said && (result.finalize_callback != nullptr) == taken;
      if (result.finalize_callback != nullptr) {
        const auto views = bound();
        const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
        ComPtr<ID3D11Buffer> staging;
        Must(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()), "a staging buffer");
        context->CopyResource(staging.Get(), flags_bound().Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Must(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "the flags' map");
        as_said = as_said && std::memcmp(mapped.pData, words.data(), sizeof(words)) == 0;
        context->Unmap(staging.Get(), 0);
        as_said = as_said && shader_bound() == objects.game_blurs[index] && sampler_bound() == objects.trilinear_clamp
                  && views[0].Get() == (rays ? light.srv.Get() : nullptr) && views[1] == scene.material.srv
                  && (views[2] != nullptr) == (drawn != nv::Method::GAME)
                  && (views[5] != nullptr && views[5] == twattila::sky_filter::internal::state.filtered.view) == (drawn != nv::Method::GAME)
                  && views[6].Get() == ((drawn != nv::Method::GAME) ? white.Get() : nullptr)
                  && ((words[1] & 4u) == 0u || (views[7] != nullptr && views[7] == objects.shine_table.view))
                  && occlusions_bound() == ((drawn != nv::Method::GAME) ? std::array{traced.srv, white} : std::array<ComPtr<ID3D11ShaderResourceView>, 2>{})
                  && (buffer_bound(11) != nullptr && buffer_bound(11) != games) == (drawn != nv::Method::GAME)
                  && buffer_bound(12) == ((drawn != nv::Method::GAME) ? pass.constants : ComPtr<ID3D11Buffer>{});
        result.finalize_callback(command, nullptr);
      }
      const auto left = bound();
      as_said = as_said && std::ranges::all_of(left, [&](const auto& view) { return view == other.srv; }) && occlusions_bound() == std::array{other.srv, other.srv} && flags_bound() == games && buffer_bound(11) == games && buffer_bound(12) == games
                && shader_bound() == game_shader && sampler_bound() == point_clamp;
    }
    return as_said;
  };
  right = blurs(rays || drawn != nv::Method::GAME) && right;
  nv::Update(drawn, 1.f);  // the next frame, without a reflection pass
  right = blurs(false) && right;
  context->ClearState();
  context->Flush();
  return std::array<ULONG, 2>{References(light.srv.Get()), References(traced.srv.Get())} == held_before && right;
}

void TestBound() {
  for (const bool half_size : {false, true}) {
    const Scene scene = MakeScene({.name = "bound", .roughness = 0.4f});
    const Pass pass = MakePass(scene, half_size);
    const std::string size = half_size ? "half size" : "full size";
    constexpr uint32_t LAST = 11;  // of 3840 x 2160
    const auto method_name = [](nv::Method drawn) {
      switch (drawn) {
        case nv::Method::NVIDIA: return "NVIDIA's chain";
        case nv::Method::AMD: return "AMD's picture";
        default: return "no chain";
      }
    };
    for (const auto drawn : {nv::Method::GAME, nv::Method::NVIDIA, nv::Method::AMD}) {
      const bool chain = drawn != nv::Method::GAME;
      const std::array<uint32_t, 4> words = {chain ? 0u : 1u, 3u, chain ? 1u : 0u, (drawn == nv::Method::NVIDIA) ? LAST : 0u};
      Bar(RaysBound(scene, pass, half_size, drawn, true, true, 3, words), false, std::format("P11 {}, whole rays, {}: the blurs' bindings", size, method_name(drawn)));
      std::array<uint32_t, 4> without = words;
      without[0] = 0;
      without[1] = 0;
      Bar(RaysBound(scene, pass, half_size, drawn, false, false, 0, without), false, std::format("P11 {}, no rays, {}: the blurs' bindings", size, method_name(drawn)));
      if (chain) {
        for (const bool rays : {false, true}) {
          const uint32_t form = rays ? words[1] : without[1];
          const std::array<uint32_t, 4> strength = {0u, form | 4u, words[2], words[3]};
          Bar(RaysBound(scene, pass, half_size, drawn, rays, rays, form, strength), false,
              std::format("P11 N6 {}, {}, {}, NVIDIA's strength: the blurs' bindings, its table and its bit", size, rays ? "whole rays" : "no rays", method_name(drawn)));
        }
      }
      Bar(RaysBound(scene, pass, half_size, drawn, true, chain, chain ? 0 : 3, words), true,
          std::format("P11 {}, {}: {}", size, method_name(drawn), chain ? "the rays' form left 0" : "the rays not held"));
    }
  }
  Off();
}

void TestDistance(bool water) {
  const Shot shot = {.name = "distance", .kind = 2, .eye = {0.f, 10.f, 0.f}, .yaw = 7.f, .pitch = 5.f, .roughness = 0.1f, .water = water};
  const Scene scene = MakeScene(shot);
  const auto depth = Read<float>(scene.depth.srv.Get());
  const Surface distance = Storage(W, H, DXGI_FORMAT_R16_FLOAT);
  const Surface light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, H, DXGI_FORMAT_R32G32_FLOAT);
  // Ray Reconstruction's roughness guide: 0.1 in the left half, 0.3 in the right; water: 1, the bed's.
  std::vector<float> guide(size_t{W} * H);
  for (size_t index = 0; index < guide.size(); ++index) guide[index] = water ? ((depth[index] < 1.f) ? 1.f : 0.f) : ((index % W < W / 2) ? 0.1f : 0.3f);
  const Surface guide_texture = MakeSurface(W, H, DXGI_FORMAT_R32_FLOAT, 0, guide.data(), 4);
  const auto ours = Compute(__ssr_nvidia.data(), __ssr_nvidia.size());
  const Matrix view = View(shot);
  for (const bool half_size : {false, true}) {
    const auto judge = [&](bool must_fail, const char* name) {
      NewFrame();
      DrawReflections(scene, MakePass(scene, half_size), half_size, distance.uav.Get(), guide_texture.srv.Get());
      Unbind();
      // Which pixel this frame's march hit: the same march into 32 bits.
      March(scene, ours.Get(), half_size, nv::internal::runtime.frame, light, length);
      const auto written = Read<uint16_t>(distance.srv.Get());
      const auto hits = Read<std::array<float, 4>>(light.srv.Get());
      // The world place under a pixel's centre: floor, wall or nothing.
      const auto place = [&](double x, double y, std::array<double, 3>* found) {
        const std::array<double, 3> along = {(x / W * 2. - 1.) / SCALE_X, (1. - y / H * 2.) / SCALE_Y, 1.};
        std::array<double, 3> direction = {};
        for (int k = 0; k < 3; ++k) direction[k] = along[0] * view[k][0] + along[1] * view[k][1] + along[2] * view[k][2];
        const double wall = 60. / direction[2];
        double way = wall;
        bool floor_met = false;
        if (direction[1] < 0. && -10. / direction[1] < wall) {
          way = -10. / direction[1];
          floor_met = true;
        }
        *found = {way * direction[0], way * direction[1], way * direction[2]};
        return floor_met ? 1 : 2;
      };
      size_t judged = 0;
      size_t good = 0;
      size_t judged_rough = 0;
      size_t rough = 0;
      size_t rough_zero = 0;
      size_t nothing = 0;
      size_t nothing_far = 0;
      double worst = 0.;
      const UINT by = half_size ? 2 : 1;
      for (UINT y = 0; y < H; ++y) {
        for (UINT x = 0; x < W; ++x) {
          const size_t index = size_t{y} * W + x;
          const float value = Half(written[index]);
          const bool rough_guide = guide[index] >= 0.25f;
          if (depth[index] >= 1.f && rough_guide) {
            ++rough;
            rough_zero += (value == 0.f) ? 1 : 0;
            continue;
          }
          if (half_size && depth[index] < 1.f && (x % 2 != ((y / 2) & 1u) || y % 2 != ((x / 2) & 1u))) continue;  // a texel's own pixel alone
          const auto& hit = hits[size_t{y / by} * W + x / by];
          if (depth[index] >= 1.f || hit[3] < 0.01f) {
            if (depth[index] < 1.f && std::abs(hit[3] - 0.01f) < 1e-4f) continue;
            ++nothing;
            nothing_far += (value == 65504.f) ? 1 : 0;
            continue;
          }
          if (hit[2] <= 0.f) continue;
          std::array<double, 3> from = {};
          std::array<double, 3> to = {};
          if (place(x + 0.5, y + 0.5, &from) != 1 || place(hit[0] / hit[2] - 0.5, hit[1] / hit[2] - 0.5, &to) != 2) continue;
          const double truth = std::sqrt((to[0] - from[0]) * (to[0] - from[0]) + (to[1] - from[1]) * (to[1] - from[1]) + (to[2] - from[2]) * (to[2] - from[2]));
          if (truth < 20. || truth > 60.) continue;
          ++judged;
          judged_rough += rough_guide ? 1 : 0;
          const double apart = std::abs(value / truth - 1.);
          good += (apart <= 0.005) ? 1 : 0;
          worst = std::max(worst, apart);
        }
      }
      Bar(judged > 10000 && judged_rough > 10000 && good >= 0.99 * judged && (rough > 10000) != water && rough == rough_zero && nothing > 10000 && nothing == nothing_far, must_fail,
          std::format("P6 {}distance, {} size{}: {:.3f} % of {} hits 20 to 60 m away within 0.5 % (the worst {:.2f} %), {} of them rough; 0 on {} of {} rough pixels without a ray; 65504 on {} of {} without a hit", water ? "water over a rough bed, " : "",
                      half_size ? "half" : "full", name, 100. * good / std::max<size_t>(judged, 1), judged, 100. * worst, judged_rough, rough_zero, rough, nothing_far, nothing));
    };
    judge(false, "");
    if (water) continue;
    auto& shader = nv::internal::runtime.objects.hit_distance;
    const auto shipped = shader;
    const std::pair<std::string, std::string> nvidia = {"cbuffer camera_VS_PS : register(b0)", "#define SSR_NVIDIA\ncbuffer camera_VS_PS : register(b0)"};  // as ssr_rr_hits_nvidia.cs
    const std::string length_text = "(hit.y >= 0.01f) ? min(hit.x, SKY_HIT_DISTANCE) : SKY_HIT_DISTANCE";
    shader = Compute(Compile("src/games/twattila/ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", {nvidia, {length_text, "(t_roughness.Load(int3(pixel, 0)) >= 0.25f) ? 0.f : (" + length_text + ")"}}));
    judge(true, ", the march's lengths left out from 0.25 on");
    shader = Compute(Compile("src/games/twattila/ssr_rr_hits.cs_5_0.hlsl", "cs_5_0", {nvidia, {"RrHitDistanceWithoutRay(t_roughness.Load(int3(pixel, 0)))", "SKY_HIT_DISTANCE"}}));
    judge(true, ", 65504 without a ray at every roughness");
    shader = shipped;
  }
}

// Without the shine the light is the hit pixel's number + 1 and 1, x the weight.
void TestNearHits() {
  const Scene scene = MakeScene({.name = "waves", .kind = 3, .eye = {0.f, 10.f, 0.f}, .water = true});
  NewFrame();
  DrawReflections(scene, MakePass(scene, false), false);
  Unbind();
  const Surface light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, H, DXGI_FORMAT_R32G32_FLOAT);
  const auto depth = Read<float>(scene.depth.srv.Get());
  const auto normal = Read<std::array<float, 4>>(scene.normal.srv.Get());
  for (const bool on_surface : {false, true}) {
    const auto shader = on_surface ? Compute(Compile(MARCH, "cs_5_0", {{"max(1e-3f * length(surface), 1e-4f)", "0.f"}})) : Compute(__ssr_nvidia.data(), __ssr_nvidia.size());
    March(scene, shader.Get(), false, 0, light, length);
    const auto hits = Read<std::array<float, 4>>(light.srv.Get());
    size_t water = 0;
    size_t met = 0;
    size_t beside = 0;
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        const size_t index = size_t{y} * W + x;
        if (depth[index] >= 1.f || normal[index][1] <= 0.75f) continue;  // the sky, the wall
        ++water;
        const auto& hit = hits[index];
        if (hit[3] <= 0.f || hit[2] <= 0.f) continue;
        ++met;
        beside += (std::abs(hit[0] / hit[2] - 1.f - x) < 2.5f && std::abs(hit[1] / hit[2] - 1.f - y) < 2.5f) ? 1 : 0;
      }
    }
    const double share = 100. * beside / std::max<size_t>(water, 1);
    Bar(water > 1000000 && (on_surface ? (share <= 20.) : (share <= 1.)), on_surface,
        std::format("P8 waves, the ray's start {} the surface: {:.3f} % of {} water pixels' rays end within 2 pixels, {:.3f} % on anything", on_surface ? "on" : "off", share, water, 100. * met / std::max<size_t>(water, 1)));
  }
}

// `nvidia`: N5, her strength at the hit in place of the game's factor (P9).
void TestShine(bool nvidia) {
  // A mirror floor before a wall, turned: the wall seen flat, where the pass's factor rises.
  const Shot shot = {.name = "shine", .kind = 2, .eye = {0.f, 10.f, 0.f}, .yaw = 60.f, .pitch = 5.f, .roughness = nvidia ? 0.7f : 0.1f};
  const Scene scene = MakeScene(shot);
  const Pass pass = MakePass(scene, false);
  nvidia_shine = nvidia;
  NewFrame();
  DrawReflections(scene, pass, false);
  Unbind();
  nvidia_shine = false;
  auto* const table = nvidia ? nv::internal::runtime.objects.shine_table.view.Get() : nullptr;
  const std::array<float, 4> reflectance = {0.f, 0.f, 0.f, nvidia ? 0.8f : 0.005f};
  constexpr std::array<float, 4> SPECULAR = {0.25f, 0.5f, 0.75f, 0.f};
  constexpr std::array<double, 3> CUBE = {0.4, 0.6, 0.9};  // MakeShared
  const Surface colour = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, reflectance);
  Scene shiny = scene;
  shiny.light = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, std::array<float, 4>{1.f, 1.f, 1.f, 1.f});
  shiny.material = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, SPECULAR);
  const Surface skin = Filled(DXGI_FORMAT_R8G8_UINT, std::array<uint8_t, 2>{0, 3});
  const ComPtr<ID3D11Buffer> lighting = Constants(std::array<float, 48>{0.f, 0.f, -1.f});
  const Surface light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, H, DXGI_FORMAT_R32G32_FLOAT);
  const std::pair<std::string, std::string> mirror = {"HalfVector(to_eye, normal, max(roughness * roughness, 1e-3f), random)", "normal"};
  const auto shader = Compute(Compile(MARCH, "cs_5_0", {mirror}));
  const auto grey = Compute(Compile(MARCH, "cs_5_0", {mirror, {"-direction_world) * hit_material.rgb;", "-direction_world);"}}));
  const auto sharp = Compute(Compile(MARCH, "cs_5_0", {mirror, {"hit_place, hit_roughness)", "hit_place, 0.f)"}}));
  const auto games = Compute(Compile(MARCH, "cs_5_0", {mirror, {"g_nvidia_shine != 0u && ", "false && "}}));
  const std::string read = "float2(saturate(n_dot_v), roughness), 0.f));";
  const auto turned = Compute(Compile(MARCH, "cs_5_0", {mirror}, ChangedInclude("ssr_nvidia.hlsli", read, "float2(saturate(n_dot_v), roughness), 0.f).yx);")));
  const auto squared = Compute(Compile(MARCH, "cs_5_0", {mirror}, ChangedInclude("ssr_nvidia.hlsli", read, "float2(saturate(n_dot_v), roughness * roughness), 0.f));")));
  // The sky's level L: 1 + L times the cube's colour.
  auto* const filtered = Filtered(cube.Get());
  Paint(filtered, [&](UINT level) { return Rgba{static_cast<float>(CUBE[0] * (1. + level)), static_cast<float>(CUBE[1] * (1. + level)), static_cast<float>(CUBE[2] * (1. + level)), 0.f}; });
  const double roughness = 1. - StoredGloss(Read<std::array<float, 4>>(scene.normal.srv.Get())[size_t{H / 2} * W + W / 2][3]);
  const double brightness = 1. + 7. * roughness;
  const auto run = [&](ID3D11ComputeShader* march, ID3D11ShaderResourceView* stencil) {
    March(shiny, march, false, 0, light, length,
          {.colour = colour.srv.Get(), .environment = filtered, .terrain = white.Get(), .stencil = stencil, .lighting = lighting.Get(), .parameters = pass.constants.Get(), .table = table});
    return Read<std::array<float, 4>>(light.srv.Get());
  };
  const auto bare = run(shader.Get(), nullptr);
  const auto skins = run(shader.Get(), skin.srv.Get());
  const size_t skin_different = static_cast<size_t>(std::ranges::count_if(std::views::iota(size_t{0}, bare.size()), [&](size_t index) { return std::memcmp(&bare[index], &skins[index], sizeof(bare[index])) != 0; }));
  const Matrix view = View(shot);
  std::vector<std::pair<const char*, ID3D11ComputeShader*>> forms = {{"", shader.Get()}, {", its sky at level 0", sharp.Get()}};
  if (nvidia) {
    forms.insert(forms.end(), {{", the game's factor left there", games.Get()}, {", a and b changed round", turned.Get()}, {", the table read at roughness squared", squared.Get()}});
  } else {
    forms.emplace_back(", the specular colour left out", grey.Get());
  }
  for (const auto& form : forms) {
    const bool planted = form.second != shader.Get();
    const auto lit = run(form.second, scene.stencil.srv.Get());
    size_t judged = 0;
    size_t good = 0;
    double least = 1e9;
    double most = 0.;
    for (UINT y = 0; y < H; ++y) {
      for (UINT x = 0; x < W; ++x) {
        const size_t index = size_t{y} * W + x;
        if (bare[index][3] <= 0.f || bare[index][2] <= 1e-3f) continue;
        const std::array<double, 3> along = {((x + 0.5) / W * 2. - 1.) / SCALE_X, (1. - (y + 0.5) / H * 2.) / SCALE_Y, 1.};
        std::array<double, 3> ray = {};
        for (int k = 0; k < 3; ++k) ray[k] = along[0] * view[k][0] + along[1] * view[k][1] + along[2] * view[k][2];
        const double size = std::hypot(ray[0], ray[1], ray[2]);
        if (ray[1] >= 0. || -10. / ray[1] * ray[2] >= 60.) continue;  // the floor's alone
        // Mirrored on the floor (y up), then met by the wall (its normal -z): the ray and its mirrored one differ in z.
        const double facing = std::max((ray[0] * ray[0] + ray[1] * ray[1] - ray[2] * ray[2]) / (size * size), 0.);
        const double rise = std::sqrt(std::cos(1.53938043 * (1. - ReadGloss(0.9)))) * std::pow(facing, 10.);  // the game's own takes 1 - w
        const double factor = 0.005 + (0.3 - 0.005) * rise;
        least = std::min(least, factor);
        most = std::max(most, factor);
        bool close = true;
        // The wall sees the ray at the cosine it leaves the mirror with.
        const double f0_green = reflectance[3] * SPECULAR[1];
        for (int k = 0; k < 3; ++k) {
          const double strength = nvidia ? TrueShine(reflectance[3] * SPECULAR[k], f0_green, std::abs(ray[2]) / size, roughness) : (factor * SPECULAR[k]);
          const double expected = brightness * CUBE[k] * strength;
          // The lit picture is 1, so what a float of 1 leaves of the shine counts too.
          close = close && std::abs(lit[index][k] / static_cast<double>(bare[index][k]) - 1. - expected) <= 3e-3 * expected + 2.5e-7;
        }
        ++judged;
        good += close ? 1 : 0;
      }
    }
    Bar(judged > 100000 && most > 10. * least && good >= 0.999 * judged && skin_different == 0, planted,
        std::format("{} the shine at {} hits on a wall{}: {:.4f} % as the closed form, its factor {:.4f} to {:.4f}; skin: {} pixels other than without", nvidia ? "N5" : "P9 S6", judged, form.first, 100. * good / std::max<size_t>(judged, 1), least, most, skin_different));
  }
  if (!nvidia) {
    Bar(run(shader.Get(), scene.stencil.srv.Get()) == run(games.Get(), scene.stencil.srv.Get()), false, "N4 Game's Look at a hit: every bit of the march without the strength in it");
    return;
  }
  // A hit on water keeps the game's factor.
  Scene wet = shiny;
  std::array<float, 4> marked = SPECULAR;
  marked[3] = 4.f / 255.f;
  wet.material = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, marked);
  const auto of_water = [&](ID3D11ShaderResourceView* with) {
    March(wet, shader.Get(), false, 0, light, length,
          {.colour = colour.srv.Get(), .environment = filtered, .terrain = white.Get(), .stencil = scene.stencil.srv.Get(), .lighting = lighting.Get(), .parameters = pass.constants.Get(), .table = with});
    return Read<std::array<float, 4>>(light.srv.Get());
  };
  Bar(of_water(table) == of_water(nullptr), false, "N5 a hit on water: the same bits at NVIDIA and at Game's Look");
}

const std::pair<std::string, std::string> MIRROR = {"HalfVector(to_eye, normal, max(roughness * roughness, 1e-3f), random)", "normal"};

// F1 to F6 and the shaders' planted faults.
void TestHaze() {
  using Float4 = std::array<float, 4>;
  const Surface light = Storage(W, H, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, H, DXGI_FORMAT_R32G32_FLOAT);
  const Surface one = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, Float4{1.f, 1.f, 1.f, 1.f});
  const auto mirror = Compute(Compile(MARCH, "cs_5_0", {MIRROR}));
  const auto make = [&one](float yaw, float roughness) {
    Scene scene = MakeScene(HazeShot(yaw, roughness));
    scene.light = one;
    Off();
    NewFrame();
    DrawReflections(scene, MakePass(scene, false), false);  // the pyramid
    Unbind();
    return scene;
  };
  const auto run = [&](const Scene& scene, ID3D11ComputeShader* shader, bool half_size, const Haze& haze, const Shine& shine = {}) {
    March(scene, shader, half_size, 0, light, length, shine, haze);
    // The texels of the chain's size alone, row by row.
    const auto whole = Read<Float4>(light.srv.Get());
    if (!half_size) return whole;
    std::vector<Float4> texels(size_t{W / 2} * (H / 2));
    for (UINT y = 0; y < H / 2; ++y) std::copy_n(whole.begin() + static_cast<ptrdiff_t>(size_t{y} * W), W / 2, texels.begin() + static_cast<ptrdiff_t>(size_t{y} * (W / 2)));
    return texels;
  };
  // `bare`: without the haze, in a light of 1: the ray's weight, and its confidence. `lit`: the light without the haze, x that weight.
  const auto judge = [](const Scene& scene, bool half_size, float strength, double bar, const std::vector<Float4>& bare, const std::vector<Float4>& lit, const std::vector<Float4>& hazed) {
    return JudgeHaze(scene.shot, half_size, strength, bar, [&](size_t index, const Between& haze) {
      if (bare[index][3] <= 0.f || bare[index][0] <= 1e-3f) return -1.;
      std::array<double, 3> got = {};
      std::array<double, 3> truth = {};
      for (int k = 0; k < 3; ++k) {
        got[k] = double{hazed[index][k]} / bare[index][k];
        truth[k] = double{lit[index][k]} / bare[index][k] * haze.left + haze.own[k];
      }
      return Apart(got, truth);
    });
  };
  const auto say = [](const std::string& name, const HazeJudged& judged, double bar) {
    return std::format("{}: {:.4f} % of {} hits within {:.1f} %, the middle error {:.3f} %", name, judged.Share(), judged.count, 100. * bar, 100. * judged.middle);
  };
  for (const float yaw : {0.f, 60.f}) {
    const Scene scene = make(yaw, 0.f);
    for (const bool half_size : {false, true}) {
      const std::string where = std::format("{} size, turned by {} degrees", half_size ? "half" : "full", yaw);
      const auto bare = run(scene, mirror.Get(), half_size, {});
      const auto no_hit = [&bare](size_t index) { return bare[index][3] <= 0.f; };
      const auto always = [](size_t) { return true; };
      const auto hazed = run(scene, mirror.Get(), half_size, MakeHaze(Weather(1.f)));
      const double bar = half_size ? 0.008 : 0.004;
      const HazeJudged judged = judge(scene, half_size, 1.f, bar, bare, bare, hazed);
      Bar(judged.Passes(), false, say("F1 the haze, " + where, judged, bar));
      const size_t without = static_cast<size_t>(std::ranges::count_if(std::views::iota(size_t{0}, bare.size()), no_hit));
      const size_t touched = DifferentTexels<Float4>(bare, hazed, no_hit);
      Bar(touched == 0 && without > 100000, false, std::format("F3 {}: {} of {} texels without a hit changed", where, touched, without));
      const size_t unmarked = DifferentTexels<Float4>(bare, run(scene, mirror.Get(), half_size, MakeHaze(Weather(1.f, false))), always);
      Bar(unmarked == 0, false, std::format("F4 {}: {} texels changed by numbers without the mark", where, unmarked));
      if (half_size) continue;
      for (const float strength : {0.5f, 2.f}) {
        const double strength_bar = (strength > 1.f) ? 0.008 : 0.004;
        const HazeJudged strong = judge(scene, false, strength, strength_bar, bare, bare, run(scene, mirror.Get(), false, MakeHaze(Weather(strength))));
        Bar(strong.Passes(), false, say(std::format("F5 Fog Strength {}, {}", strength, where), strong, strength_bar));
      }
      const size_t none = DifferentTexels<Float4>(bare, run(scene, mirror.Get(), false, MakeHaze(Weather(0.f))), always);
      Bar(none == 0, false, std::format("F5 Fog Strength 0, {}: {} texels changed", where, none));
    }
  }

  // The rest and the faults: turned, full size.
  const Scene scene = make(60.f, 0.f);
  const auto bare = run(scene, mirror.Get(), false, {});
  using Files = std::map<std::string, std::string>;
  const auto planted = [&](const char* name, const Files& files, const std::vector<std::pair<std::string, std::string>>& change = {}, float strength = 1.f) {
    auto changes = change;
    changes.push_back(MIRROR);
    const auto shader = Compute(Compile(MARCH, "cs_5_0", changes, files));
    const double bar = (strength > 1.f) ? 0.008 : 0.004;
    const HazeJudged judged = judge(scene, false, strength, bar, bare, bare, run(scene, shader.Get(), false, MakeHaze(Weather(strength))));
    Bar(judged.Escapes(), true, say(std::format("F{} {}", (strength == 1.f) ? 1 : 5, name), judged, bar));
  };
  constexpr char CURVE[] = "rt_battle_fog.hlsli";
  constexpr char HAZE[] = "ssr_haze.hlsli";
  const std::string sky_way = "float4(leg.x, max(leg.y, 0.f), leg.z, 0.f)";
  planted("the fog in front not taken off", {Changed(CURVE, "/ max(1.f - front, 1.f / 1024.f)", "")});
  planted("its own light left out", {Changed(HAZE, "light * fog.w + fog.rgb", "light * fog.w")});
  planted("its own light dimmed again", {Changed(HAZE, "light * fog.w + fog.rgb", "(light + fog.rgb) * fog.w")});
  planted("the curve begun anew at the mirror", {Changed(HAZE, "camera_position, start, hit,", "start, start, hit,")});
  planted("the sky read from the eye to the hit", {Changed(CURVE, sky_way, "float4(hit.x - camera.x, max(hit.y - camera.y, 0.f), hit.z - camera.z, 0.f)")});
  planted("the sky read in the view's axes", {Changed(CURVE, sky_way, "float4(dot(leg, view._m00_m10_m20), max(dot(leg, view._m01_m11_m21), 0.f), dot(leg, view._m02_m12_m22), 0.f)")});
  planted("the way turned round", {Changed(CURVE, sky_way, "float4(-leg.x, max(-leg.y, 0.f), -leg.z, 0.f)")});
  planted("WIRING: the eye's place left out", {}, {{"camera_position + mul(to_view, start), hit_place);", "mul(to_view, start), mul(to_view, hit));"}});
  planted("the strength not used", {Changed(CURVE, "return (strength == 1.f) ? opacity :", "return true ? opacity :")}, {}, 2.f);
  planted("the strength not used", {Changed(CURVE, "return (strength == 1.f) ? opacity :", "return true ? opacity :")}, {}, 0.5f);
  planted("the strength as a factor", {Changed(CURVE, "1.f - pow(max(1.f - opacity, FOG_SOLID_LEFT), strength)", "saturate(opacity * strength)")}, {}, 2.f);
  planted("the strength as a factor", {Changed(CURVE, "1.f - pow(max(1.f - opacity, FOG_SOLID_LEFT), strength)", "saturate(opacity * strength)")}, {}, 0.5f);

  {
    const Scene rough = make(60.f, 0.9f);
    const auto weights = run(rough, mirror.Get(), false, {});
    const auto shader_behind = Compute(Compile(MARCH, "cs_5_0", {MIRROR, {"max(light, 0.f) * weight", "max(light, 0.f) * weight + own_haze"}},
                                               {Changed(HAZE, "  return light * fog.w + fog.rgb;", "  own_haze = fog.rgb;\n  return light * fog.w;"),
                                                Changed(CURVE, "static const float SKY_FOG_DISTANCE", "static float3 own_haze = 0.f;\nstatic const float SKY_FOG_DISTANCE")}));
    for (const bool behind : {false, true}) {
      const auto hazed = run(rough, (behind ? shader_behind : mirror).Get(), false, MakeHaze(Weather(1.f)));
      const HazeJudged judged = judge(rough, false, 1.f, 0.004, weights, weights, hazed);
      Bar(behind ? judged.Escapes() : judged.Passes(), behind, say(behind ? "F1b its own light behind the ray's weight" : "F1b a floor of roughness 0.9", judged, 0.004));
    }
  }

  const Surface colour = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, Float4{0.f, 0.f, 0.f, 0.3f});
  const ComPtr<ID3D11Buffer> lighting = Constants(std::array<float, 48>{0.f, 0.f, -1.f});
  const Pass pass = MakePass(scene, false);
  const Shine shine = {.colour = colour.srv.Get(), .environment = Filtered(cube.Get()), .terrain = white.Get(), .stencil = scene.stencil.srv.Get(), .lighting = lighting.Get(), .parameters = pass.constants.Get()};
  const auto lit = run(scene, mirror.Get(), false, {}, shine);
  const std::string through = "light = ThroughHaze(light, camera_position + mul(to_view, start), hit_place);";
  const std::string picture = "float3 light = t_light.Load(int3(hit_pixel, 0)).rgb;";
  const auto before_shine = Compute(Compile(MARCH, "cs_5_0", {MIRROR, {through, ""}, {picture, picture + "\n  " + through}}));
  for (const bool before : {false, true}) {
    const auto hazed = run(scene, (before ? before_shine : mirror).Get(), false, MakeHaze(Weather(1.f)), shine);
    const HazeJudged judged = judge(scene, false, 1.f, 0.004, bare, lit, hazed);
    Bar(before ? judged.Escapes() : judged.Passes(), before, say(before ? "F6 the haze before the shine" : "F6 the haze on the light and the shine", judged, 0.004));
  }
}

// ID3D11Device::CreateShaderResourceView, failing for an array of cubes while `refuse_cubes`; CreateTexture2D for the fog's numbers while
// `refuse_numbers`.
using CreateView = HRESULT(__stdcall*)(ID3D11Device*, ID3D11Resource*, const D3D11_SHADER_RESOURCE_VIEW_DESC*, ID3D11ShaderResourceView**);
CreateView real_create_view = nullptr;
CreateTexture real_create_numbers = nullptr;
bool refuse_cubes = false;
bool refuse_numbers = false;
int refused_fog = 0;
HRESULT __stdcall RefusingView(ID3D11Device* self, ID3D11Resource* resource, const D3D11_SHADER_RESOURCE_VIEW_DESC* desc, ID3D11ShaderResourceView** view) {
  if (refuse_cubes && desc != nullptr && desc->ViewDimension == D3D11_SRV_DIMENSION_TEXTURECUBEARRAY) {
    ++refused_fog;
    return E_OUTOFMEMORY;
  }
  return real_create_view(self, resource, desc, view);
}
HRESULT __stdcall RefusingNumbers(ID3D11Device* self, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* data, ID3D11Texture2D** texture) {
  if (refuse_numbers && desc->Width == 16 && desc->Height == 1) {
    ++refused_fog;
    return E_OUTOFMEMORY;
  }
  return real_create_numbers(self, desc, data, texture);
}

// H1 to H7: battle_fog.hpp and the host's two views.
void TestHazeHost() {
  namespace fog = twattila::battle_fog;
  using Float4 = std::array<float, 4>;
  fog::internal::runtime.code = __rt_fog_numbers;
  // The game's two buffers that give haze.hpp's weather (rt_fog_numbers.cs): the sun straight above, white, no HDR.
  const auto game_buffers = [](float height_strength) {
    std::array<Float4, 12> lighting = {};
    lighting[0] = {0.f, 0.f, 1.f, 0.f};
    lighting[1] = {1.f, 1.f, 1.f, 0.f};
    const std::array<Float4, 3> numbers = {{{0.4f / 1.5f, 0.7f / 1.5f, 1.1f / 1.5f, 0.625f}, {0.96f, 0.7f, 0.f, 30.f}, {height_strength, 0.37f, 25.f, 0.f}}};
    return std::array<ComPtr<ID3D11Buffer>, 2>{Constants(lighting), Constants(numbers)};
  };
  const auto buffers = game_buffers(0.45f);
  const auto other_buffers = game_buffers(0.2f);
  const auto game_sky = MakeSky(1);
  const auto fog_draw = [](const std::array<ComPtr<ID3D11Buffer>, 2>& of, ID3D11ShaderResourceView* sky) {
    const std::array<ID3D11Buffer*, 2> bound = {of[0].Get(), of[1].Get()};
    context->PSSetConstantBuffers(1, 2, bound.data());
    context->PSSetShaderResources(1, 1, &sky);
    BlurContext command = {.cmd_list = &commands};
    fog::internal::OnFogDraw(command);
  };
  const auto present = [](float strength, bool wanted = true) {
    NewFrame();
    fog::Update(wanted, strength);
  };
  const auto numbers_now = [] { return Read<Float4>(fog::LastFrames().numbers.Get()); };
  const auto hazy = [] {
    const auto views = fog::LastFrames();
    return views.numbers && views.sky;
  };

  Scene scene = MakeScene(HazeShot(60.f, 0.f));
  scene.light = Filled(DXGI_FORMAT_R32G32B32A32_FLOAT, Float4{1.f, 1.f, 1.f, 1.f});
  const Pass pass = MakePass(scene, false);
  constexpr uint32_t FRAME = 1000;  // the same rays in every frame here
  const auto draw = [&] {
    nv::internal::runtime.frame = FRAME;
    const bool drawn = DrawReflections(scene, pass, false);
    Unbind();
    Bar(drawn, false, "H the reflections stand");
    return Read<std::array<uint16_t, 4>>(nv::internal::runtime.objects.chain.level_views[0].Get());
  };
  const auto same = [](const std::vector<std::array<uint16_t, 4>>& a, const std::vector<std::array<uint16_t, 4>>& b) { return DifferentTexels(a, b, [](size_t) { return true; }) == 0; };

  // H1.
  Off();
  fog::Update(false, 1.f);
  const ULONG sky_before = References(game_sky.Get());
  present(1.f, false);
  const auto bare = draw();
  present(1.f);
  const bool none_yet = same(bare, draw());
  fog_draw(buffers, game_sky.Get());
  present(1.f);
  const auto hazed = draw();
  D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
  if (const auto views = fog::LastFrames(); views.sky) views.sky->GetDesc(&desc);
  const bool described = desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURECUBEARRAY && desc.TextureCubeArray.NumCubes == 1 && desc.TextureCubeArray.MipLevels == 1
                         && desc.TextureCubeArray.MostDetailedMip == 1 && desc.TextureCubeArray.First2DArrayFace == 0;
  const HazeJudged judged = JudgeHaze(scene.shot, false, 1.f, 0.02, [&](size_t index, const Between& haze) {
    if (bare[index][3] == 0) return -1.;
    std::array<double, 3> got = {};
    std::array<double, 3> truth = {};
    for (int k = 0; k < 3; ++k) {
      got[k] = Half(hazed[index][k]);
      truth[k] = Half(bare[index][k]) * haze.left + haze.own[k];
    }
    return Apart(got, truth);
  });
  Bar(judged.Passes() && none_yet, false, std::format("H1 through the hooks: {:.4f} % of {} hits within 2 %, the middle error {:.3f} %; none before the first fog draw {}", judged.Share(), judged.count, 100. * judged.middle, none_yet));
  Bar(described, false, std::format("H1 the view at t9: kind {} (an array of cubes: {}), {} cube(s), {} level(s) from {} on", static_cast<int>(desc.ViewDimension), static_cast<int>(D3D11_SRV_DIMENSION_TEXTURECUBEARRAY),
                                    desc.TextureCubeArray.NumCubes, desc.TextureCubeArray.MipLevels, desc.TextureCubeArray.MostDetailedMip));

  // H6.
  const auto close = [](const std::vector<Float4>& texels, const tw_haze::Fog& truth) {
    bool good = true;
    for (size_t texel = 0; texel < 3; ++texel) {
      for (int k = 0; k < 4; ++k) good = good && std::abs(texels[tw_haze::FOG_TEXEL + texel][k] - truth[texel][k]) <= 1e-5f * std::max(std::abs(truth[texel][k]), 1.f);
    }
    return good;
  };
  present(2.f);
  fog_draw(buffers, game_sky.Get());
  present(0.5f);
  const auto doubled = (hazy() ? numbers_now() : std::vector<Float4>(16));
  fog_draw(buffers, game_sky.Get());
  present(1.f);
  const auto halved = (hazy() ? numbers_now() : std::vector<Float4>(16));
  Bar(close(doubled, Weather(2.f)) && doubled[12][2] == 2.f && close(halved, Weather(0.5f)) && halved[12][2] == 0.5f, false,
      std::format("H6 the numbers of the game's buffers, Fog Strength 2 stands as {}, 0.5 as {}", doubled[12][2], halved[12][2]));

  // H4: what the game has bound for its compute passes and for the draw.
  {
    const auto dummy = Storage(4, 4, DXGI_FORMAT_R32_FLOAT);
    std::array<Surface, nv::internal::MARCH_VIEWS> game_views;
    for (auto& view : game_views) view = MakeSurface(4, 4, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET);
    const std::array<ComPtr<ID3D11Buffer>, 3> game_constants = {Constants(Float4{}), Constants(Float4{}), Constants(Float4{})};
    const auto bind = [&] {
      context->CSSetShader(scene_shader.Get(), nullptr, 0);
      for (UINT slot = 0; slot < 3; ++slot) context->CSSetConstantBuffers(slot, 1, game_constants[slot].GetAddressOf());
      for (UINT slot = 0; slot < game_views.size(); ++slot) context->CSSetShaderResources(slot, 1, game_views[slot].srv.GetAddressOf());
      context->CSSetUnorderedAccessViews(0, 1, dummy.uav.GetAddressOf(), nullptr);
      context->CSSetSamplers(0, 1, point_clamp.GetAddressOf());
    };
    const auto kept = [&] {
      bool all = true;
      ComPtr<ID3D11ComputeShader> shader;
      ComPtr<ID3D11UnorderedAccessView> uav;
      ComPtr<ID3D11SamplerState> sampler;
      context->CSGetShader(shader.GetAddressOf(), nullptr, nullptr);
      context->CSGetUnorderedAccessViews(0, 1, uav.GetAddressOf());
      context->CSGetSamplers(0, 1, sampler.GetAddressOf());
      all = shader == scene_shader && uav == dummy.uav && sampler == point_clamp;
      for (UINT slot = 0; slot < 3; ++slot) {
        ComPtr<ID3D11Buffer> buffer;
        context->CSGetConstantBuffers(slot, 1, buffer.GetAddressOf());
        all = all && buffer == game_constants[slot];
      }
      for (UINT slot = 0; slot < game_views.size(); ++slot) {
        ComPtr<ID3D11ShaderResourceView> view;
        context->CSGetShaderResources(slot, 1, view.GetAddressOf());
        all = all && view == game_views[slot].srv;
      }
      return all;
    };
    bind();
    fog_draw(buffers, game_sky.Get());
    std::array<ComPtr<ID3D11Buffer>, 2> pixel_buffers;
    ComPtr<ID3D11ShaderResourceView> pixel_sky;
    context->PSGetConstantBuffers(1, 1, pixel_buffers[0].GetAddressOf());
    context->PSGetConstantBuffers(2, 1, pixel_buffers[1].GetAddressOf());
    context->PSGetShaderResources(1, 1, pixel_sky.GetAddressOf());
    const bool draws_own = pixel_buffers == buffers && pixel_sky == game_sky;
    const bool behind_fog = kept();
    pixel_sky.Reset();
    fog_draw(other_buffers, game_sky.Get());
    present(1.f);
    const bool first_counts = hazy() && close(numbers_now(), Weather(1.f));
    bind();
    nv::internal::runtime.frame = FRAME;
    DrawReflections(scene, pass, false);
    const bool behind_march = kept();
    Unbind();
    context->ClearState();
    Bar(draws_own && behind_fog && behind_march && first_counts, false,
        std::format("H4 the draw's own bindings back {}, the game's compute bindings behind the fog's numbers {}, behind the march {}; of two fog draws the first's numbers {}", draws_own, behind_fog, behind_march, first_counts));
  }

  // H2: this frame has no fog draw.
  const bool there = hazy();
  present(1.f);
  context->ClearState();
  context->Flush();
  const auto left = fog::LastFrames();
  Bar(there && !left.numbers && !left.sky && References(game_sky.Get()) == sky_before && same(bare, draw()), false,
      std::format("H2 a frame without a fog draw: views before {}, after {}; references on the game's cube {} before, {} after", there, left.numbers || left.sky, sky_before, References(game_sky.Get())));

  // H3.
  fog_draw(buffers, game_sky.Get());
  present(1.f);
  const bool on = hazy();
  fog::Update(false, 1.f);
  const bool off = !hazy();
  present(1.f);
  fog_draw(buffers, game_sky.Get());
  present(1.f);
  fog_draw(buffers, cube.Get());  // 1 texel a side, another format
  present(1.f);
  ComPtr<ID3D11Resource> new_cube;
  ComPtr<ID3D11Resource> seen_cube;
  cube->GetResource(new_cube.GetAddressOf());
  if (const auto views = fog::LastFrames(); views.sky) views.sky->GetResource(seen_cube.GetAddressOf());
  Bar(on && off && new_cube == seen_cube, false, std::format("H3 the row off: none at once {}; a new cube of another size at once {}", on && off, new_cube == seen_cube));
  fog::OnDestroyDevice(&mock_device);
  nv::OnDestroyDevice(&mock_device);
  new_cube.Reset();
  seen_cube.Reset();
  context->ClearState();
  context->Flush();
  const ULONG device_before = References(device.Get());

  // H7.
  auto** table = *reinterpret_cast<void***>(device.Get());
  constexpr size_t CREATE_TEXTURE_2D = 5;            // ID3D11DeviceVtbl
  constexpr size_t CREATE_SHADER_RESOURCE_VIEW = 7;  // and this
  DWORD protection = 0;
  Must(VirtualProtect(&table[CREATE_TEXTURE_2D], 3 * sizeof(void*), PAGE_READWRITE, &protection) ? S_OK : E_FAIL, "the device's table");
  real_create_numbers = reinterpret_cast<CreateTexture>(std::exchange(table[CREATE_TEXTURE_2D], reinterpret_cast<void*>(&RefusingNumbers)));
  real_create_view = reinterpret_cast<CreateView>(std::exchange(table[CREATE_SHADER_RESOURCE_VIEW], reinterpret_cast<void*>(&RefusingView)));
  for (const bool of_view : {false, true}) {
    fog::OnDestroyDevice(&mock_device);
    present(1.f);
    refused_fog = 0;
    const int lines = log_lines;
    (of_view ? refuse_cubes : refuse_numbers) = true;
    int first_haze = -1;
    int tries_meanwhile = 0;
    bool stands = false;
    for (int frame = 0; frame <= 61 && first_haze < 0; ++frame) {
      fog_draw(buffers, game_sky.Get());
      if (frame == 59) {
        tries_meanwhile = refused_fog;
        refuse_cubes = refuse_numbers = false;
      }
      present(1.f);
      if (frame == 0) stands = same(bare, draw());
      if (hazy()) first_haze = frame;
    }
    refuse_cubes = refuse_numbers = false;
    Bar(stands && tries_meanwhile == 1 && first_haze == 60 && log_lines - lines == 1, false,
        std::format("H7 {} refused once: the picture as without the haze {}, {} tries in 60 frames, there again in frame {}, {} log line(s)", of_view ? "the cube's view" : "the numbers' texture", stands, tries_meanwhile, first_haze, log_lines - lines));
  }
  fog::OnDestroyDevice(&mock_device);
  present(1.f);
  refuse_cubes = true;
  fog_draw(buffers, game_sky.Get());
  present(1.f);
  refuse_cubes = false;
  fog_draw(buffers, game_sky.Get());
  present(1.f);
  const bool same_waits = !hazy();
  fog_draw(buffers, cube.Get());
  present(1.f);
  Bar(same_waits && hazy(), false, std::format("H7 another cube behind a refused one: at once {}, the refused one waits {}", hazy(), same_waits));
  table[CREATE_TEXTURE_2D] = reinterpret_cast<void*>(real_create_numbers);
  table[CREATE_SHADER_RESOURCE_VIEW] = reinterpret_cast<void*>(real_create_view);
  VirtualProtect(&table[CREATE_TEXTURE_2D], 3 * sizeof(void*), protection, &protection);

  fog::OnDestroyDevice(&mock_device);
  nv::OnDestroyDevice(&mock_device);
  context->ClearState();
  context->Flush();
  Bar(References(device.Get()) == device_before && !fog::internal::runtime.objects.device, false, std::format("H3 the device's end: {} references on it, {} before", References(device.Get()), device_before));
  fog::Update(false, 1.f);
}

void Report() {
  const auto from_surface = Compute(Compile(MARCH, "cs_5_0", {{"max(1e-3f * length(surface), 1e-4f)", "0.f"}}));
  const auto march = Compute(__ssr_nvidia.data(), __ssr_nvidia.size());
  const auto code = ReadFile(reference_folder + "/hers.cso");
  const auto hers = Compute(code.data(), code.size());
  const Surface light = Storage(W, 2176, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface her_light = Storage(W, 2176, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const Surface length = Storage(W, 2176, DXGI_FORMAT_R32G32_FLOAT);
  for (const float roughness : {0.03f, 0.4f, 0.8f}) {
    const Scene scene = MakeScene({.name = "time", .roughness = roughness});
    for (const bool half_size : {false, true}) {
      const Pass pass = MakePass(scene, half_size);
      SetRenderSize(scene.shot);
      const double whole = Milliseconds([&] {
        NewFrame();
        BindReflectionPass(scene, pass);
        nv::OnReflectionDraw(&commands, false);
        nv::OnReflectionDrawn(&commands, nullptr, nullptr, false);
      });
      const double alone = Milliseconds([&] { March(scene, march.Get(), half_size, 1, light, length); });
      const ComPtr<ID3D11Buffer> lighting = Constants(std::array<float, 48>{0.f, 0.f, -1.f});
      const double shining = Milliseconds([&] {
        March(scene, march.Get(), half_size, 1, light, length,
              {.colour = white.Get(), .environment = Filtered(cube.Get()), .terrain = white.Get(), .stencil = scene.stencil.srv.Get(), .lighting = lighting.Get(), .parameters = pass.constants.Get()});
      });
      const double on_surface = Milliseconds([&] { March(scene, from_surface.Get(), half_size, 1, light, length); });
      const auto& chain = nv::internal::runtime.objects.chain;
      double bytes = 0.;
      for (UINT level = 0; level < chain.level_views.size(); ++level) {
        bytes += 8. * std::max(chain.size[0] >> level, 1u) * std::max(chain.size[1] >> level, 1u) + 4. * std::max(W >> level, 1u) * std::max(H >> level, 1u);
      }
      if (!half_size) bytes += 4. * W * H;
      Unbind();
      std::printf("COST roughness %.2f, %s size: pyramid + march + blurs %.3f ms, the march alone from the surface %.3f ms, off it %.3f ms, with the shine %.3f ms, %.0f MB\n", roughness, half_size ? "half" : "full", whole, on_surface, alone, shining, bytes / 1048576.);
    }
  }
  // The rows an odd level loses: 2160 against 2176 lines, and what the march is sure of.
  for (const UINT lines : {2160u, 2176u}) {
    for (const float height : {1.5f, 8.f, 40.f}) {
      const Scene scene = MakeScene({.name = "loss", .view = {W, lines}, .textures = {W, lines}, .eye = {0.f, height, 0.f}, .pitch = height > 30.f ? 20.f : 5.f, .roughness = 0.03f});
      NewFrame();
      DrawReflections(scene, MakePass(scene, false), false);
      Unbind();
      March(scene, march.Get(), false, 1, light, length);
      HerMarch(scene, hers.Get(), 1, her_light);
      const auto counts = Compare(scene, light, her_light, false);
      std::printf("SHARE %u lines, eye %.1f m: of the surfaces %.3f %% have a hit, %.3f %% one at a confidence over 0.5\n", lines, height,
                  100. * counts[SHOWN] / counts[SURFACE], 100. * counts[SURE] / counts[SURFACE]);
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("FAIL setup: tests.exe <repo root> <reference folder> <the game's .cso folder> [time]\n");
    return 1;
  }
  repo_root = argv[1];
  reference_folder = argv[2];
  game_folder = argv[3];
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
  if (argc > 4 && std::string(argv[4]) == "time") {
    Report();
    return 0;
  }
  if (argc > 4 && std::string(argv[4]) == "haze_host") {
    TestHazeHost();
    std::printf("HAZE HOST: %d failed\n", failures);
    return failures;
  }
  if (argc > 4 && std::string(argv[4]) == "sky_host") {
    TestSkyHost();
    TestBound();
    std::printf("SKY HOST: %d failed\n", failures);
    return failures;
  }
  TestSkyFilter((argc > 5 && std::string(argv[4]) == "skies") ? argv[5] : "");
  TestSkyCopy();
  TestSkyLevels();
  TestSkyBrightness();
  TestUnpaintedMap();
  TestSkyPlace();
  TestSkySecondSurface();
  TestSkyUnderRays();
  TestSkyHost();
  TestShineTable();
  TestShineStrength();
  TestShineGamesLook();
  TestShineHost();
  TestHaze();
  TestHazeHost();
  TestPyramid();
  TestMarch();
  TestChain();
  TestBlurs();
  TestLife();
  TestShadersRefused();
  TestBound();
  TestNearHits();
  TestShine(false);
  TestShine(true);
  TestDistance(false);
  TestDistance(true);
  std::printf("SSR NVIDIA: %s (%d), device %s, peak private %.2f GB\n", failures == 0 ? "ALL PASSED" : "FAILED", failures,
              device->GetDeviceRemovedReason() == S_OK ? "alive" : "LOST", tw_test::PrivateGb(true));
  return failures;
}
