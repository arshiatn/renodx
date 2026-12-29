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
//              waits=1 (R-3372, L9): the helper writes its profile, and half of each layer's late requests waited at most 0.02 ms on the
//              processor (the first of a trace slot makes its command list in that time). fault=one_list (a recorder's helper): one list
//              for both layers, so the second waits for the card. It must fail.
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
//   case=bounce limit=1 (route=rr, without reuse=1): both surfaces lie past Bounced Light Distance (1 m): the bars are the same, so the late one gets the sky
//              alone as the other does. A helper whose rt_late_path.hlsl does not set past_bounce_range must fail.
//   case=bounce (route=rr; R-3372, L5): the light that bounces onto a solid late surface (bridge v111, `rt_late_bounce`), a path a pixel in twelve
//              frames, beside the Light Bounce's own on a G-buffer surface of the same place, triangle, normal and colour. A wall in the sun and
//              the solid plate stand off the picture; the sky's six colours differ. The bar, for each colour in each part of 240 x 240 pixels: the
//              difference's mean within 3 of its standard errors + 1 % of the light. Every late pixel traced (w 1), no other touched; a request that
//              does not ask, one of another frame: nothing written.
//              Without bed=1 both are at one place in one frame. bed=1: the G-buffer surface's frames first, then the late surface over the ground
//              2 m under it with the same frame numbers, the traced ground 1 m lower, in neither picture; the ground's own light must be another
//              one. bed=1 reuse=1: those frames with ReSTIR GI, whose reservoirs the late surface has no part in. sharc=1: with the SHaRC
//              Radiance Cache. reflect=1: a reflections request in
//              between, as the game has it. slope=1: the late surface's drawn normal 40 degrees off its triangle's, away from the camera, on what
//              is seen at 15 degrees or less; the G-buffer surface has that normal and its triangle's (rt_geo_normal), as every solid the game
//              draws: the helper bends it itself, for its rays and its denoiser. Without its triangle its rays went on below it, where the late
//              surface's end.
//              fault=bed must fail here too (the light of the surface behind). So must slope=1 with a helper of CONTROL_LATE_NORMAL_NOT_BENT.
//              route=nrd | builtin | amd (bridge v112): the late surface's light behind a REBLUR of its own (NVIDIA's one denoiser a layer, RTXPT 303b408
//              Sample.cpp:3598-3633), beside the G-buffer surface's behind the ground's. That one runs at NRD alone: at Built-in and with AMD's word
//              the G-buffer surface's frames come first, at NRD, then the late surface's with the same numbers. Both surfaces end at the same pixels
//              here. The bar above, and pixel by pixel in the last frame: within 4/255 of the picture's mean light on >= 99 % of the late pixels.
//              move=1 (with bed=1), start=apart, fault=motion, fault=lost: as with case=soft. stripes=1: every second 32 pixels lean 40 degrees to the
//              camera, triangle and all: the filter must know this surface's own normal. idle=1: 700 frames without a late request: the log has
//              its denoiser made twice and given back once (fault=idle: 467 frames, which must fail). room=1: 600 MB free on the card by its own word:
//              nobody asks for them, the denoiser is made at the first request (RULED (240)). refused=1: the last of its textures can not be made
//              (RENODX_TW_TEST_SIGMA_FAULT=late_bounce_texture): no answer (w 0), said once, not tried again in 400 frames, and the trace and the
//              Light Bounce go on. Every such row: its memory at most 63 bytes a pixel, and none of it under Ray Reconstruction. fault=raw: the denoiser does not run (RENODX_TW_TEST_SIGMA_FAULT=bounce_run_refused). It must fail.
//              move=1: the first late request comes in motion, and the shared motion behind it is the bytes that were written before it: the
//              denoiser's restart clears what REBLUR binds for writing, and the frame's reflections read the motion next. skew=1: at the end the
//              camera's rows 1.1 times as long, the same picture, but clip w is no view depth: NRD takes no such camera, so no answer (w 0), never
//              the raw light. away=1: at the end 122 frames of Ray Reconstruction, which ask no denoiser: it goes as the ground's do, and the
//              next request at NRD makes it again. A helper without the cure of one of them must fail in its row.
//              pt=1 (route=rr): frames whose Light Bounce is ReSTIR PT's, one bounce asked; the truth is the G-buffer surface's in plain frames with the
//              same numbers, run first. A helper that gives the late paths the ground's own count (in those frames the first of the ground's surfaces
//              is ReSTIR PT's) must fail: too dark, by 7 % on the mean. torches=1 (route=rr): case=torches' eight torches light what the paths hit, by
//              NEE-AT's picks, and on >= 97 % of the late pixels the last frame has the same light within 4/255. A helper whose late paths stay with the
//              light grid's build must fail. materials=1: the plate and the wall in the sun are black by a material of the game's, so a helper whose
//              late paths run the build without materials must fail: too bright, by 16 %. Both rows first show that the scene tells the difference.
//              units=25 roof=1 (route=nrd): the campaign's unit of 25 m, under a roof 7 units up so that nearly every ray hits something, sun and
//              sky four times as bright, or the surface is too dark to judge. A helper that
//              gives the late paths' hit distances the scale of a unit of 1 m must fail pixel by pixel: the filter takes them for four times as near.
//              cut=1 (route=nrd): the light is four times as bright until the tenth frame, whose trace says that the camera was cut (RT_DI_RESET). A
//              helper whose late denoiser keeps its history there must fail: too bright, by 25 % or more.
//              near=1 depth=1 (route=nrd bed=1): the thing comes 5 % nearer in each frame and stays at its pixels, over a ground that stands still: its
//              motion is the change of its view depth alone (NRD's 2.5D motion, IN_MV.z [NV: NRD 8f54396 README.md "IN_MV"]). fault=flat
//              (RENODX_TW_TEST_SIGMA_FAULT=late_no_depth in a helper that has it: the late denoiser is not told of that z): each frame loses its
//              history, which must fail by the light (89 of 124 parts over the bar in the first run), and pixel by pixel too.
//              smoke=1 (route=rr): a sheet of smoke with a light of its own over the surface, before the wall in the sun and the plate, in the game's
//              haze. The bar above, on the same frames of the ground's own pixel. A helper that lays the whole way's haze over the smoke's light too
//              must fail (fault=haze, its kernel): too bright, for the haze's colour is brighter than the smoke. The row first shows that the smoke
//              changes the light, and the haze once more (>= 5 % in one part: our number, set before the first run).
//   case=reflect (route=rr; R-3372, bridge v113, `rt_late_reflection`): what a solid late surface mirrors, one GGX ray a pixel in twelve frames
//              with its Fresnel in it, beside the whole reflections' own on a G-buffer surface of the same place, triangle, normal, gloss and F0,
//              in case=bounce's scene under a cube of the game's whose faces have a colour each. The bar above, and in the last frame the hit
//              distance within 1 % of the G-buffer surface's (rr_hit_distance) on >= 99 % of the late pixels, some of them at the plate, some at
//              the sky. Every late pixel answered (w not 0), no other touched. gloss=mirror | matte: its two ends (else a lobe between them).
//              material=0: without NVIDIA's material the light over the lobe's mean weight, x the game's own Fresnel form, which the game's own
//              pass multiplies on the G-buffer surface's. bed=1: the G-buffer under it has another gloss and F0 too, so a kernel that reads the
//              ground's guides (a helper of plant_helper.py's kind) must fail. sharc=1, slope=1, fault=bed: as with case=bounce.
//              wall=1 bounce=0: no Light Bounce in any frame, as without path-traced Global Illumination, and a wall across the view behind the
//              late surface, in the picture and in the structure: what mirrors it takes the light that the picture shows there, on both
//              surfaces. In the frames that are not counted the picture is four times as bright. A helper whose late start takes that light out of
//              the reflections' own constants (rt_d3d12.hpp trace_again) must fail by the light, too bright: its hits then ask the radiance cache,
//              which is filled from the same picture and goes a fifth of the way to a new light in a frame (rt_path.hlsli CACHE_BLEND). Under a
//              light that never changes the two are one. Without the wall nothing that the late surface mirrors is in the picture.
//   case=parts (route=rr | nrd; R-3372, bridge v115, RT_DI_PARTS): case=torches' torches on the G-buffer surface alone, asked in their two parts and
//              then as the one sum, in frames of the same numbers: matte x the matte colour + shine is the sum, within the three textures'
//              steps, on >= 99.9 % of the pixels, each part at least 2 % of the light (both shares our numbers, set before the first run). mode=<RENDER_SIZES_*> chooses NEE-AT's build, picks=rtxdi RTXDI's; nrd: behind NVIDIA's
//              denoiser, where RTXDI picks them too.
//              leaf=1 slope=1: the surface a plant's, two torches under its triangle, which its normal still sees: they give it no shine, in the sum
//              and in the parts. A helper whose parts do not ask that must fail: brighter than the sum.
//              parts=refused: the program of the parts can not be made: no torches and one line in the log, never the sum (fault=sum: a helper
//              that falls back to it must fail).
//   case=torches (route=rr; R-3372, bridge v114, `rt_late_torches`): the path-traced torches' light on a solid late surface, in twelve frames, beside
//              the DI request's own (rt_di_light) on a G-buffer surface of the same place, triangle, normal and material (the game's light
//              surface). Five torches as sphere lights and three of the game's, all over the surface, two behind the caster. The bar as with
//              case=bounce. Without a word NEE-AT picks both surfaces' torches (the whole list). picks=rtxdi: RTXDI, from its cells;
//              picks=tiles: from b4's list, as without Torch and Fire Lights "All"; sun=1: RTXDI with the sun in the torches' memory; pt=1: a frame of ReSTIR
//              PT, whose torches RTXDI picks too. In these four the G-buffer surface's light is that of RTXDI's first and last pass alone, as the late
//              one's (RENODX_TW_DI_TEST); reuse=1: of all four, and the late one's with two finished picks of the G-buffer beside it. That is the
//              same light with less noise: in a frame at most 9/10 of what the row picks=rtxdi alone, run before it in the same folder, left in
//              torches_noise.txt. With bed=1 the ground beside it is another place, so nothing is taken from it: the same light. There, with
//              water=1 and with sun=1 the truth is the G-buffer surface's light of that row before (torches_truth.bin), in frames of the same
//              numbers. Not its light with the memory: there the flicker filter takes the weak torches from a strong one's shine by NVIDIA's own
//              rule (rt_di_presets.hpp), 5 % of a colour in the worst part, and the late surface's first picks have no filter. The same frames,
//              for the bar counts every pixel as a draw of its own, but all pixels of a cell pick from the torches that it drew in this frame.
//              batches=16: the G-buffer surface's light with the memory beside the light without, which the row batches=16 without reuse=1
//              leaves (torches_truth_batches.bin), each 16 batches of other frames that begin with a jump of the frame's number (no last frame),
//              both without the filter. The mean of 16 is at most half as far off as one batch (the same light: 0.3; another one: as far; red from
//              0.2 % of the whole light on, or 0.7 % in 9 parts of 124). fault=filter: with it. fault=same_batch: the same numbers in each. Both
//              must fail. fault=alone: reuse=1 without any neighbours: as noisy as alone, so it must fail by the noise. A helper that asks a
//              neighbour on the ground what only a late surface can answer (is the light behind your triangle) must fail reuse=1 by the noise too:
//              noisier than with no neighbour at all, the mean the same. drawn=1: the draw gave the G-buffer surface's triangles (rt_geo_normal),
//              so its rays start at the drawn place, which the kept start says beside the neighbour's distance (rt_di_surface.hlsli AtDrawnPlace): as
//              little noise. A helper whose kept start has a mark in place of that distance must fail reuse=1 drawn=1 by the noise. sun=1 reuse=1: a sun about a hundred times a torch's light in
//              the ground's memory, whose picks the late surface leaves alone: at most 1.1 times the noise that the row sun=1, run before it, left
//              in torches_noise_sun.txt, and the light of a G-buffer surface without the sun. fault=sun_picks: it takes them; it must
//              fail by the noise. reuse=1 water=1: the ground is a bed half a metre under the late surface, a sheet between the two hides every
//              torch from half of it, and behind the DI request the places are written again with the water's, at the late surface's height, as the
//              reflections of water do: the same light. A helper that takes the bed's picks for the water's must fail by the light: too dark.
//              grey=1: with NEE-AT's firefly filter at a grey where it takes light from the G-buffer
//              surface. A DI request that did not come in this frame: nothing written.
//              bed=1: the G-buffer under it has another material too. slope=1: as with case=bounce, and two more torches a metre under the
//              surface, which its normal still sees; the G-buffer surface's frames have its triangles among the traced ones, which block them, the late
//              one's not (what fades is in no ray). So a helper of CONTROL_LATE_BEHIND_ITSELF must fail there, and one whose kernel leaves the
//              shine out everywhere. behind=1: a sheet seen from behind: its drawn normal is its front's, away from the camera, as the game's
//              shaders leave it; the G-buffer surface has the side the camera sees. A helper of CONTROL_LATE_TORCHES_NOT_TURNED must fail there.
//              fault=bed: as above. fault=words: the late torches without their pass's words (b2). Both must fail.
// fault=blocks: the late surface stands in the ray tracing structure as a solid. It must fail (the bed's sun is gone).
// fault=bed (bed=1): the late depth is the bed's. It must fail.
// fault=motion (move=1): the late request finds the ground's motion. It must fail.
// fault=depth (depth=1): the late surface's z 3 m off. It must fail.
// fault=turn (bed=1 route=nrd or builtin): the late surface's frames are numbered 256 after the truth's: the same rays, other turns of NRD's blur. It must fail.
// fault=idle (idle=1): 467 traces in between, too few for the memory to go. It must fail.
// fault=lost (start=apart): every second late request is missing, so its history begins again each time. It must fail.
// fault=rows: the wiring's planted fault, the add-on's older rows (the world's, for the depth and not depth - 1). It must fail.
#define TWATTILA_HIT_MATERIALS  // Attila 64's bridge: the hit materials' mapping (case=bounce materials=1)
#define main LifetimeMain
#include "test/tw_helper_lifetime/tests.cpp"
#undef main
#include "src/games/twattila/rt_material_forms.h"
#include "test/tw_haze_curve.hpp"
#include "test/tw_helper_log.hpp"
#include "test/tw_smoke_scene.hpp"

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
constexpr double BED_Y = 1.5;  // water=1
constexpr double ROPES_Y = 4.0;
constexpr double NEARER = 0.05;  // near=1: of the late surface's way to the camera, in each frame
constexpr double CASTER_Y = 7.0;
constexpr double EYE_Y = 6.0;
constexpr double WALL_AHEAD = 17.0;  // wall=1: from the first frame's eye along +z, a metre behind the late surface
constexpr double WALL_HEIGHT = 3.0;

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

// How far a normal leans from the plane's (0, 1, 0) along +z at most, and no further than `leaning`, before `to_camera` mirrored about it goes
// under the plane [what RTX Remix's getBentNormal does, math.slangh:528-599: the mirrored direction at least min(0.98 x the camera's own height,
// 0.01) over it], by halving.
double BentTilt(const Vector& to_camera, double leaning) {
  const auto over_plane = [&](double tilt) {
    const double facing = (std::cos(tilt) * to_camera[1]) + (std::sin(tilt) * to_camera[2]);
    return (2.0 * facing * std::cos(tilt)) - to_camera[1] >= std::min(0.98 * to_camera[1], 0.01);
  };
  if (over_plane(leaning)) return leaning;
  double low = 0.0;
  for (double step = leaning * 0.5; step > 1e-9; step *= 0.5) low += (over_plane(low + step) ? step : 0.0);
  return low;
}

// forward_surface.hlsli's two words of a normal and a colour, the wrong way round.
uint32_t PackedNormal(const Vector& normal) {
  const double sum = std::abs(normal[0]) + std::abs(normal[1]) + std::abs(normal[2]);
  std::array<double, 2> folded = {normal[0] / sum, normal[1] / sum};
  if (normal[2] < 0.0) folded = {std::copysign(1.0 - std::abs(folded[1]), normal[0]), std::copysign(1.0 - std::abs(folded[0]), normal[1])};
  const auto word = [](double value) { return static_cast<uint32_t>(std::lround((value + 1.0) * 32767.0)); };
  return word(folded[0]) | (word(folded[1]) << 16);
}
uint32_t PackedColour(double grey) {
  return static_cast<uint32_t>(std::lround(grey * 2047.0)) | (static_cast<uint32_t>(std::lround(grey * 2047.0)) << 11) | (static_cast<uint32_t>(std::lround(grey * 1023.0)) << 22);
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
  const bool by_amd = HasWord(argc, argv, "route=amd");
  const bool reconstructed = HasWord(argc, argv, "route=rr");
  const bool old_rows = HasWord(argc, argv, "fault=rows");
  const UINT width = (HasWord(argc, argv, "view=2560") ? 2560 : TEXTURE_WIDTH);
  const UINT height = width * 9 / 16;
  const bool blocks = HasWord(argc, argv, "fault=blocks");
  const bool bed_depths = HasWord(argc, argv, "fault=bed");
  const bool far_away = HasWord(argc, argv, "far=1");
  const bool turns = HasWord(argc, argv, "case=turns");
  const uint32_t places = (HasWord(argc, argv, "places=3") ? 3 : 1);
  const bool reflects = HasWord(argc, argv, "case=reflect");  // in case=bounce's scene, by its bars
  const bool in_parts = HasWord(argc, argv, "case=parts");
  const bool lit = in_parts || HasWord(argc, argv, "case=torches");  // the same
  const bool bounces = reflects || lit || HasWord(argc, argv, "case=bounce");
  const bool leaning = bounces && HasWord(argc, argv, "slope=1");
  const bool striped = bounces && HasWord(argc, argv, "stripes=1");
  const bool behind = lit && HasWord(argc, argv, "behind=1");
  const bool leaf = in_parts && HasWord(argc, argv, "leaf=1");
  const bool leaning_paths = leaning && !lit && !reflects;  // case=bounce slope=1
  const bool drawn_faces = leaf || leaning_paths || (lit && HasWord(argc, argv, "drawn=1"));
  const bool watered = lit && HasWord(argc, argv, "water=1");
  const bool walled = reflects && HasWord(argc, argv, "wall=1");
  const bool unbounced = reflects && HasWord(argc, argv, "bounce=0");
  const bool paths_alone = bounces && !reflects && !lit;  // case=bounce itself
  const bool torch_hits = paths_alone && HasWord(argc, argv, "torches=1");
  const bool with_torches = lit || torch_hits;
  const bool with_materials = paths_alone && HasWord(argc, argv, "materials=1");
  const bool smoky = paths_alone && HasWord(argc, argv, "smoke=1");
  const bool limited = paths_alone && HasWord(argc, argv, "limit=1");
  const bool roofed = paths_alone && HasWord(argc, argv, "roof=1");
  const bool cut = paths_alone && HasWord(argc, argv, "cut=1");
  if (const std::string_view units = ValueOf(argc, argv, "units="); !units.empty()) bridge.metres_per_unit = static_cast<float>(std::atof(std::string(units).c_str()));
  const bool cleaned = bounces && !reconstructed;  // the light on the late surface has a denoiser of its own
  const bool roomless = HasWord(argc, argv, "room=1");
  const bool textures_refused = HasWord(argc, argv, "refused=1");
  const bool skewed = HasWord(argc, argv, "skew=1");
  const bool away = HasWord(argc, argv, "away=1");
  const bool nearing = HasWord(argc, argv, "near=1");
  const bool moving = turns || nearing || HasWord(argc, argv, "move=1");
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
  const bool waits = HasWord(argc, argv, "waits=1");
  if (HasWord(argc, argv, "fault=one_list")) SetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", L"one_late_list");
  if (HasWord(argc, argv, "fault=raw")) SetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", L"bounce_run_refused");
  if (HasWord(argc, argv, "fault=flat")) SetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", L"late_no_depth");
  if (HasWord(argc, argv, "fault=sum")) SetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", L"parts_sum");
  const bool refused = HasWord(argc, argv, "parts=refused");
  if (refused) SetEnvironmentVariableW(L"RENODX_TW_TEST_PARTS_REFUSED", L"1");
  if (const std::string_view mode = ValueOf(argc, argv, "mode="); !mode.empty()) SetEnvironmentVariableA("RENODX_TW_TEST_DLSS_MODE", std::string(mode).c_str());
  if (HasWord(argc, argv, "fault=words")) SetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", L"late_torch_words");
  if (HasWord(argc, argv, "fault=sun_picks")) SetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", L"late_torch_sun_picks");
  // case=torches: who picks them.
  const bool tiles = HasWord(argc, argv, "picks=tiles");
  const bool in_memory = HasWord(argc, argv, "sun=1");
  const bool unified = HasWord(argc, argv, "pt=1");
  const bool by_rtxdi = lit && (tiles || in_memory || unified || HasWord(argc, argv, "picks=rtxdi"));
  const bool pt_bounce = paths_alone && unified;  // case=bounce: the Light Bounce alone by ReSTIR PT
  if (by_rtxdi) {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_TORCH_PICKER", L"rtxdi");
    if (!HasWord(argc, argv, "reuse=1")) {
      SetEnvironmentVariableW(L"RENODX_TW_DI_TEST", L"152");  // no last frame's, no neighbour's, no flicker filter
    } else if (HasWord(argc, argv, "fault=alone")) {
      SetEnvironmentVariableW(L"RENODX_TW_DI_TEST", L"16");  // no neighbour's
    } else if (!ValueOf(argc, argv, "batches=").empty() && !HasWord(argc, argv, "fault=filter")) {
      SetEnvironmentVariableW(L"RENODX_TW_DI_TEST", L"128");  // no flicker filter
    }
  }
  if (roomless) SetEnvironmentVariableW(L"RENODX_TW_TEST_VIDEO_ROOM_MB", L"600");
  if (textures_refused) SetEnvironmentVariableW(L"RENODX_TW_TEST_SIGMA_FAULT", L"late_bounce_texture");
  const std::string_view guides = ValueOf(argc, argv, "guides=");
  const bool coloured = HasWord(argc, argv, "colour=1");
  const Vector eye = {(far_away ? 1500.0 : 0.0), EYE_Y, (far_away ? -1200.0 : 0.0)};  // the first frame's
  // The helper's lock step: NRD's frame time 16.66 ms, else the clock of this test's frames sets SIGMA's history. Not with pt=1: in it the request
  // behind the first one that asks for ReSTIR PT waits for all its programs (rt_d3d12.hpp TakePipelines), longer than the bridge waits for an
  // answer (20 s) on a busy processor. Without it the frames go on by RTXDI until they are made, as in the game.
  if ((truth_first || turns || bounces || !steps.empty()) && !unified) SetEnvironmentVariableW(L"RENODX_TW_TEST_LOCKSTEP", L"1");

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
    return Prepare(game.device.Get(), TEXTURE_WIDTH, TEXTURE_HEIGHT, by_nrd || reconstructed || turns || bounces || !guides.empty(), true, DXGI_FORMAT_UNKNOWN, turns || bounces,
                   UPSCALER_FSR, FG_BACKEND_DLSS, 0u, false, {.input_size = inputs, .motion_depth = four_channels, .environment = reflects || smoky, .fog_sky = smoky, .specular_f0 = reflects, .torch_di = with_torches,
                                                              .sun_share = in_memory, .geo_normal = drawn_faces, .late_light = true, .late_bounce = bounces && !reflects && !lit, .late_reflection = reflects,
                                                              .late_torches = lit, .water_lobe = bounces, .places = places});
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
  const auto view_at = [&](uint32_t of_step) {
    const uint32_t step = (nearing ? 0 : of_step);  // near=1: the camera stands still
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

  // stripes=1: the late surface's and the G-buffer's normal there, 40 degrees off the plane's, toward the camera.
  const auto stripe = [&](UINT x) { return striped && (x / 32) % 2 != 0; };
  const Vector stripe_normal = {0.0, std::cos(40.0 * 3.14159265358979 / 180.0), -std::sin(40.0 * 3.14159265358979 / 180.0)};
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
  std::vector<uint8_t> on_wall(PIXELS);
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
    const double plate_y = (nearing ? EYE_Y - ((EYE_Y - PLATE_Y) * std::pow(1.0 - NEARER, step)) : PLATE_Y);
    const double ground_plane = (ground_y == PLATE_Y ? plate_y : ground_y);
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
          const double was_distance = ((nearing && plane == plate_y) ? distance / (1.0 - NEARER) : distance);  // along its own pixel's ray
          Vector from_before = {};
          for (size_t axis = 0; axis < 3; ++axis) from_before[axis] = view.eye[axis] + (way[axis] * was_distance) - before.eye[axis];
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
        // The wall is as wide as the picture there.
        const double wall_y = view.eye[1] + (way[1] * (eye[2] + WALL_AHEAD - view.eye[2]) / way[2]);
        on_wall[pixel] = static_cast<uint8_t>(walled && wall_y > ground_plane && wall_y < WALL_HEIGHT);
        const float plate_depth = (cloth || (on_wall[pixel] != 0 && wall_y > PLATE_Y)) ? 0.f : depth_at(plate_y);
        const float ground_depth = depth_at(cloth ? caster_y : (on_wall[pixel] != 0 ? wall_y : ground_plane));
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
        const bool covered = plate_depth > 0.f && (soft || leaning || (std::abs(plate_x) < 6.0 && plate_z > 2.0 && plate_z < 16.0));
        late_surface[pixel] = {};
        expected[pixel] = 2;
        if (cleaned && ground_y == PLATE_Y && !covered) positions[pixel] = {};  // the two surfaces' filters meet the same edges
        if (covered) {
          late_surface[pixel] = {0, 32767, 0, 32767};
          if (stripe(x)) {
            late_surface[pixel] = {0, static_cast<int16_t>(std::lround(stripe_normal[1] * 32767.0)), static_cast<int16_t>(std::lround(stripe_normal[2] * 32767.0)), 32767};
          }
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
          ground_motion[pixel] = (ground_depth > 0.f ? motion_at(ground_plane, (four_channels ? &ground_further[pixel] : nullptr)) : HalfMotion{});
          if (four_channels) late_further[pixel] = ground_further[pixel];
          late_motion[pixel] = (covered ? motion_at(plate_y, (four_channels ? &late_further[pixel] : nullptr)) : ground_motion[pixel]);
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
  const auto [video_gb, ram_gb] = ((turns || unified) ? std::pair{5.5, 4.5} : (by_nrd ? std::pair{4.5, 3.5} : std::pair{4.0, 3.0}));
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
  // case=bounce bed=1: 1 m under the picture's ground, or a path that lands on it takes its light from the picture where the ground is drawn and
  // from the scene where the plate is (rt_path.hlsli HitLight): two lights of one place, 1 % apart on the mean.
  quad(eye[0] - 500.0, eye[2] - 500.0, eye[0] + 500.0, eye[2] + 500.0, ((bounces && bed) ? -1.0 : 0.0));
  quad(caster[0], caster[1], caster[2], caster[3], caster_y);
  if (turns) quad(eye[0] - 8.0, eye[2] + 2.0, eye[0] + 8.0, eye[2] + 20.0, 0.5);  // something near the ground for its ambient occlusion
  if (bounces) {
    // A wall in the sun, 8 m to the left, whose every part in front of the camera is off the picture.
    const float x = static_cast<float>(eye[0] - 8.0);
    const std::array<float, 2> z = {static_cast<float>(eye[2] - 10.0), static_cast<float>(eye[2] + 6.0)};
    for (const auto& [high, far_end] : {std::pair{false, false}, {false, true}, {true, true}, {false, false}, {true, true}, {true, false}}) {
      corners.push_back({x, (high ? 8.f : 0.f), z[far_end ? 1 : 0], 1.f});
    }
  }
  if (smoky) {
    // One sheet that stands in the world, brighter than what is behind it, as the add-on's rt_smoke_cards hands it over.
    const tw_test::SmokeCard card = {.middle = {static_cast<float>(eye[0]), 4.5f, static_cast<float>(eye[2] + 9.0)}, .side = {7.5f, 0.f, 0.f}, .up = {0.f, 0.f, 9.f}, .own_light = 2.f};
    const std::array<uint32_t, 6> packed = tw_test::PackSmokeWords(card);
    constexpr std::array<std::array<float, 2>, 6> ENDS = {{{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}}};
    for (size_t corner = 0; corner < ENDS.size(); ++corner) {
      std::array<float, 4> place = {0.f, 0.f, 0.f, std::bit_cast<float>(packed[corner])};
      for (size_t axis = 0; axis < 3; ++axis) {
        place[axis] = card.middle[axis] + (ENDS[corner][0] * card.side[axis]) + (ENDS[corner][1] * card.up[axis]) + (static_cast<float>(sun[axis]) * card.radius);
      }
      corners.push_back(place);
    }
  }
  if (roofed) quad(eye[0] - 30.0, eye[2] - 30.0, eye[0] + 30.0, eye[2] + 60.0, 9.0);
  if (walled) {
    for (const auto& [right, high] : {std::pair{false, false}, {true, false}, {true, true}, {false, false}, {true, true}, {false, true}}) {
      corners.push_back({static_cast<float>(eye[0] + (right ? 30.0 : -30.0)), static_cast<float>(high ? WALL_HEIGHT : 0.0), static_cast<float>(eye[2] + WALL_AHEAD), 1.f});
    }
  }
  if (blocks) quad(eye[0] - 8.0, eye[2] - 2.0, eye[0] + 8.0, eye[2] + 20.0, PLATE_Y);
  if (watered) quad(eye[0], eye[2] - 2.0, eye[0] + 8.0, eye[2] + 20.0, (BED_Y + PLATE_Y) * 0.5);  // no torch reaches the bed under it
  if (lit && leaning) quad(eye[0] - 40.0, eye[2] - 5.0, eye[0] + 40.0, eye[2] + 60.0, PLATE_Y);  // the G-buffer surface's own triangles, in its frames alone
  const D3D11_BOX corner_box = {.right = static_cast<UINT>(corners.size()), .bottom = 1, .back = 1};
  game.context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &corner_box, corners.data(), RT_TRANSFER_WIDTH * 16, 0);
  std::vector<RtCapture> captures;
  // The ground is terrain: a part's triangle over 200 m is garbage to the helper (rt_scene_data.hlsli MAX_PART) and left out.
  for (uint32_t first = 0; first < corners.size(); first += 6) {
    captures.push_back({.key = 11 + first, .first_vertex = first, .vertex_count = 6, .flags = RT_DYNAMIC | (first == 0 ? RT_TERRAIN : 0u) | ((coloured && first == 6) ? RT_THIN : 0u)});
  }
  if (smoky) captures.back().flags = RT_DYNAMIC | RT_FOLIAGE | RT_SMOKE | RT_SMOKE_CARDS | RT_SMOKE_NOT_SUN;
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
  uint32_t route = (reconstructed ? RT_RECONSTRUCTED : 0u) | ((by_nrd || by_amd) ? RT_NRD : 0u);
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
    if (TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | RT_DETAILS | (coloured ? RT_LEAF_LIGHT | RT_COLOURED_SHADOWS : 0u) | (waits ? RT_PROFILE : 0u) | route, .sun_softness = softness, .frame = frame, .width = width, .height = height, .captures = captures,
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
  if (bounces) {
    constexpr uint32_t WARM_FRAMES = 4;
    constexpr uint32_t COUNTED_FRAMES = 12;
    constexpr uint32_t CUT_STEP = 10;  // cut=1
    constexpr UINT PART = 240;
    constexpr double GREY = 0.35;  // rt_path.hlsli UNSEEN_ALBEDO: what is in the picture has the colour of what is not
    const bool reused = HasWord(argc, argv, "reuse=1");
    const bool sunny_reuse = lit && in_memory && reused;
    const bool mirrored = HasWord(argc, argv, "reflect=1");
    const uint32_t cached = (HasWord(argc, argv, "sharc=1") ? RT_PATH_SHARC : 0u);
    Check(bridge.rt_water_lobe.texture != nullptr, "the rivers' waves, shared by D3D11");
    ID3D11Texture2D* const late_answer = (lit ? bridge.rt_late_torches : (reflects ? bridge.rt_late_reflection : bridge.rt_late_bounce)).texture.Get();
    Check(late_answer != nullptr && bridge.rt_late_material.texture != nullptr && bridge.rt_late_drawn.texture != nullptr, "the late answer's textures, shared by D3D11");
    Check((!reflects && !lit) || ((reconstructed || in_parts) && bridge.rt_late_bounce.texture == nullptr), "case=reflect and case=torches under Ray Reconstruction, their light alone asked for");
    Check(!with_torches || (bridge.rt_light_surface.texture != nullptr && bridge.rt_di_light[0].texture != nullptr && bridge.rt_late_reflection.texture == nullptr), "the torches' textures");
    // The game's sun light, its sky's six colours (+x, -x, +y, -y, +z, -z), their scales (rt_sun.cs_5_0.hlsl).
    sun_texels[2] = (sunny_reuse ? std::array{300.f, 270.f, 210.f, 1.f} : std::array{3.f, 2.7f, 2.1f, 1.f});
    sun_texels[3] = {0.4f, 0.5f, 0.6f, 1.f};
    sun_texels[4] = {0.3f, 0.4f, 0.8f, 1.f};
    sun_texels[5] = {0.7f, 0.9f, 1.2f, 0.8f};
    sun_texels[6] = {0.2f, 0.15f, 0.1f, 1.f};
    sun_texels[7] = {1.6f, 1.2f, 0.8f, 1.f};
    sun_texels[8] = {0.1f, 0.2f, 0.3f, 1.f};
    if (roofed) {  // little of the light gets under it: 0.042 on the mean by the light above
      for (size_t texel = 2; texel <= 8; ++texel) {
        for (size_t channel = 0; channel < 3; ++channel) sun_texels[texel][channel] *= 4.f;
      }
    }
    fill(bridge.rt_sun.texture.Get(), sun_texels.data(), sizeof(sun_texels));
    constexpr std::array<float, 4> COLOUR = {static_cast<float>(GREY), static_cast<float>(GREY), static_cast<float>(GREY), 1.f};
    game.context->ClearUnorderedAccessViewFloat(bridge.diffuse_albedo.uav.Get(), COLOUR.data());
    const auto light_picture = [&](uint32_t light) { fill(bridge.rt_light.texture.Get(), std::vector<uint32_t>(PIXELS, light).data(), TEXTURE_WIDTH * sizeof(light)); };
    constexpr uint32_t PICTURE_LIGHT = 0x701C0380u;         // 0.5, 0.5, 0.5
    constexpr uint32_t PICTURE_LIGHT_BEFORE = 0x80200400u;  // 2, 2, 2
    light_picture(PICTURE_LIGHT);
    clear(bridge.color.texture.Get(), 8);
    // case=reflect: how a surface shines, in the late draw's words and in the guides (aa_rr_surface_guides.cs_5_0.hlsl): of the codes near the
    // wanted ones those whose value both can hold, so that no rounding stands between the two surfaces.
    struct Shine {
      uint32_t specular = 0;  // forward_surface.hlsli's fourth word
      uint32_t reflectance = 0;
      std::array<double, 4> value = {};  // the specular colour, the game's roughness
      std::array<float, 4> f0 = {};      // the guide's codes
      uint8_t linear_roughness = 0;
    };
    const auto shine_of = [](const std::array<uint32_t, 4>& wanted, uint32_t reflectance) {
      Shine shine = {.reflectance = reflectance};
      for (size_t part = 0; part < 4; ++part) {
        // The F0's code for a part of the colour's; the lobe's linear roughness, 1 - the gloss as its texture stores it (rr_specular.hlsli).
        const auto guide = [&](uint32_t code) {
          if (part < 3) return std::pow(reflectance / 255.0, 1.0 / 2.2) * code;
          const double gloss = 1.0 - std::pow(code / 255.0, 2.2);
          return 255.0 * (1.0 - ((gloss <= 0.0031308) ? (12.92 * gloss) : ((1.055 * std::pow(gloss, 1.0 / 2.4)) - 0.055)));
        };
        const auto off = [&](uint32_t code) { return std::abs(guide(code) - std::round(guide(code))); };
        uint32_t code = wanted[part];
        if (code != 0 && code != 255) {
          for (uint32_t other = code - 12; other <= std::min(wanted[part] + 12, 254u); ++other) code = (off(other) < off(code) ? other : code);
        }
        shine.specular |= code << (8 * part);
        shine.value[part] = std::pow(code / 255.0, 2.2);
        if (part < 3) {
          shine.f0[part] = static_cast<float>(std::round(guide(code)) / 255.0);
        } else {
          shine.linear_roughness = static_cast<uint8_t>(std::lround(guide(code)));
        }
      }
      return shine;
    };
    const std::string_view gloss = ValueOf(argc, argv, "gloss=");
    const bool whole_material = !HasWord(argc, argv, "material=0");
    const Shine own_shine = ((reflects || lit) ? shine_of({230, 160, 90, (gloss == "mirror" ? 0u : (gloss == "matte" ? 255u : 195u))}, 128) : Shine{});
    const Shine other_shine = shine_of({60, 90, 40, 120}, 128);
    const auto ground_shines = [&](const Shine& shine) {
      fill(bridge.roughness.texture.Get(), std::vector<uint8_t>(PIXELS, shine.linear_roughness).data(), TEXTURE_WIDTH);
      game.context->ClearUnorderedAccessViewFloat(bridge.specular_f0.uav.Get(), shine.f0.data());
    };
    if (reflects) {
      Check(bridge.rt_environment.texture != nullptr && bridge.specular_f0.texture != nullptr && bridge.rr_hit_distance.texture != nullptr, "the whole reflections' textures");
      constexpr std::array<std::array<float, 3>, 6> FACES = {{{1.5f, 0.3f, 0.2f}, {0.2f, 1.2f, 0.4f}, {0.5f, 0.7f, 1.8f}, {0.3f, 0.3f, 0.3f}, {1.1f, 1.f, 0.4f}, {0.4f, 0.9f, 1.f}}};
      for (UINT face = 0; face < FACES.size(); ++face) {
        std::vector<std::array<DirectX::PackedVector::HALF, 4>> texels(size_t{RT_ENVIRONMENT_SIZE} * RT_ENVIRONMENT_SIZE);
        for (size_t texel = 0; texel < texels.size(); ++texel) {
          const float share = 0.5f + (static_cast<float>(texel % RT_ENVIRONMENT_SIZE) / RT_ENVIRONMENT_SIZE);
          for (size_t channel = 0; channel < 3; ++channel) texels[texel][channel] = DirectX::PackedVector::XMConvertFloatToHalf(FACES[face][channel] * share);
        }
        game.context->UpdateSubresource(bridge.rt_environment.texture.Get(), face, nullptr, texels.data(), RT_ENVIRONMENT_SIZE * sizeof(texels[0]), 0);
      }
    }
    // The late surface's and the G-buffer's normals.
    constexpr double LEANING = 40.0 * 3.14159265358979 / 180.0;
    const Vector drawn = [&] {
      Vector normal = (leaning ? Vector{0.0, std::cos(LEANING), std::sin(LEANING)} : Vector{0.0, 1.0, 0.0});
      if (lit) {
        // No part of it 0: that lies between two of the light surface's codes, and the two surfaces' roundings would part there.
        normal[0] += 0.1;
        normal[2] += 0.07;
        const double length = std::sqrt(Dot(normal, normal));
        for (double& part : normal) part /= length;
      }
      return normal;
    }();
    const Vector late_drawn = (behind ? Vector{-drawn[0], -drawn[1], -drawn[2]} : drawn);  // the late draw's own word of it
    // case=torches: sphere lights (torch_falloff.hlsli) and the game's. All reach every pixel, or the game would light it itself with
    // picks=tiles (four torches at most).
    std::vector<std::array<float, 4>> torch_places;
    std::vector<std::array<float, 4>> torch_colours;
    std::vector<uint8_t> torch_kinds;
    std::vector<RtLight> torch_list;
    if (with_torches) {
      const double ahead = (leaning ? 9.0 : 0.0);  // where its pixels are
      const auto torch = [&](const Vector& place, const std::array<float, 3>& colour, uint8_t kind) {
        const std::array<float, 4> at = {static_cast<float>(eye[0] + place[0]), static_cast<float>(place[1]), static_cast<float>(eye[2] + place[2] + ahead), 40.f};
        torch_places.push_back(at);
        torch_colours.push_back({colour[0], colour[1], colour[2], 1.f});
        torch_kinds.push_back(kind);
        torch_list.push_back({.place = {at[0], at[1], at[2]}, .reach = at[3], .colour = {colour[0], colour[1], colour[2]}, .kind = kind});
      };
      torch({-3.0, 4.5, 6.0}, {2.f, 1.2f, 0.5f}, RT_LIGHT_REAL);
      torch({3.5, 3.8, 9.0}, {1.6f, 1.1f, 0.6f}, RT_LIGHT_REAL | RT_LIGHT_LINEAR);
      torch({-4.5, 5.0, 13.0}, {0.5f, 0.9f, 1.4f}, RT_LIGHT_REAL);
      torch({0.5, 9.0, 8.0}, {2.4f, 2.f, 1.5f}, RT_LIGHT_REAL);  // over the caster
      torch({5.0, 4.0, 15.0}, {1.8f, 0.8f, 0.4f}, RT_LIGHT_REAL);
      torch({-5.0, 3.5, 9.5}, {0.6f, 0.5f, 0.9f}, RT_LIGHT_SMOOTH);
      torch({1.0, 4.2, 14.0}, {0.7f, 0.9f, 0.4f}, RT_LIGHT_LINEAR);
      torch({-1.0, 10.0, 6.0}, {0.9f, 0.7f, 0.5f}, RT_LIGHT_SMOOTH);  // over the caster
      if (leaning) {
        torch({-3.0, 1.0, 13.0}, {2.6f, 1.8f, 1.f}, RT_LIGHT_REAL);
        torch({4.0, 1.0, 15.0}, {1.4f, 1.f, 0.8f}, RT_LIGHT_SMOOTH);
      }
    }
    // The game's light surface (rt_light_surface.cs_5_0.hlsl) of a material.
    const auto light_surface_of = [&](const Shine& shine, double grey) {
      const auto bytes = [](const std::array<double, 4>& value) {
        uint32_t word = 0;
        for (size_t part = 0; part < 4; ++part) word |= static_cast<uint32_t>(std::lround(std::clamp(value[part], 0.0, 1.0) * 255.0)) << (8 * part);
        return word;
      };
      const double root = std::sqrt(grey);
      return std::array<uint32_t, 4>{bytes({(drawn[0] * 0.5) + 0.5, (drawn[1] * 0.5) + 0.5, (drawn[2] * 0.5) + 0.5, 1.0 - shine.value[3]}),
                                     bytes({root, root, root, shine.reflectance / 255.0}), bytes({shine.value[0], shine.value[1], shine.value[2], 0.0}), 1u};
    };
    if (torch_hits) {
      fill(bridge.rt_light_surface.texture.Get(), std::vector(PIXELS, light_surface_of(other_shine, GREY)).data(), TEXTURE_WIDTH * sizeof(std::array<uint32_t, 4>));
    }
    bool burning = with_torches;  // the torches are sent, and light what the paths hit
    // materials=1: what rt_material_table.hpp sends for two things that move, both of one material without textures: black.
    std::array<ComPtr<ID3D11Buffer>, 4> value_buffers;
    MaterialRequest black;
    constexpr RtMaterial BLACK = {.form = MATERIAL_KIND_FLOOR};
    constexpr std::array<uint8_t, RT_CONSTANT_ROW_BYTES> NO_PLACES = {};
    constexpr uint32_t CLOTH = 7;  // rt_material_inputs.hpp Layout
    constexpr std::array<RtSurface, 2> BLACK_SURFACES = {{{.layout = CLOTH, .instance_corners = 6}, {.layout = CLOTH, .first_value = 6, .instance_corners = 6}}};
    constexpr std::array<uint32_t, 3> BLACK_CAPTURES = {0, RT_SURFACES + 1, RT_SURFACES + 2};  // the ground, the plate, the wall in the sun
    if (with_materials) {
      Check(bridge.material_data != nullptr && captures.size() == BLACK_CAPTURES.size(), "the hit materials' mapping, the scene's three things");
      constexpr std::array<UINT, 4> BYTES = {RT_VERTEX_VALUES * RT_VERTEX_VALUE_BYTES, RT_INSTANCE_VALUES * RT_INSTANCE_VALUE_BYTES, RT_MATERIAL_CONSTANT_BYTES,
                                             RT_MOVING_VALUES * RT_VERTEX_VALUE_BYTES};
      std::array<uint64_t, 4> handles = {};
      for (size_t index = 0; index < BYTES.size(); ++index) {
        const D3D11_BUFFER_DESC desc = {.ByteWidth = BYTES[index], .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE,
                                        .MiscFlags = D3D11_RESOURCE_MISC_SHARED};
        ComPtr<IDXGIResource> resource;
        HANDLE handle = nullptr;
        Check(SUCCEEDED(game.device->CreateBuffer(&desc, nullptr, value_buffers[index].GetAddressOf())) && SUCCEEDED(value_buffers[index].As(&resource))
                  && SUCCEEDED(resource->GetSharedHandle(&handle)),
              "the materials' buffers, shared by D3D11");
        handles[index] = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(handle));
        const std::vector<uint8_t> zeros(std::min(BYTES[index], 65536u));  // more than anything here reads
        const D3D11_BOX start = {.right = static_cast<UINT>(zeros.size()), .bottom = 1, .back = 1};
        game.context->UpdateSubresource(value_buffers[index].Get(), 0, &start, zeros.data(), 0, 0);
      }
      black = {.vertex_values = handles[0], .instance_values = handles[1], .constants = handles[2], .values_generation = 1, .material_generation = 1,
               .materials = {&BLACK, 1}, .places = {&NO_PLACES, 1}, .moving_values = handles[3], .moving_surfaces = BLACK_SURFACES, .capture_surfaces = BLACK_CAPTURES};
    }
    bool dressed = with_materials;  // they are sent
    bool misty = smoky;             // the haze is there
    const RtCapture sheet = captures.back();
    const auto weather = [&](bool there, bool haze) {
      misty = haze;
      captures.resize((corners.size() / 6) - (there ? 0 : 1), sheet);
      if (there) captures.back() = sheet;
      std::ranges::copy((haze ? tw_haze::MISTY_HIGH : tw_haze::Fog{}), sun_texels.begin() + tw_haze::FOG_TEXEL);
      fill(bridge.rt_sun.texture.Get(), sun_texels.data(), sizeof(sun_texels));
    };
    if (smoky) weather(true, true);
    bool by_pt = false;             // the frames' Light Bounce is ReSTIR PT's
    bool camera_cut = false;        // the next trace says so
    bool new_scene = false;         // the next trace says so: the helper lets its radiance cache go
    float middle_grey = 0.f;
    std::vector<uint8_t> counted(PIXELS);
    std::vector<std::array<DirectX::PackedVector::HALF, 4>> guide(PIXELS);
    std::vector<std::array<uint32_t, 4>> material(PIXELS);
    std::vector<std::array<uint32_t, 4>> own(PIXELS);  // xy
    fill(bridge.roughness.texture.Get(), std::vector<uint8_t>(PIXELS, 102).data(), TEXTURE_WIDTH);
    // One frame's surfaces: look()'s, and what the G-buffer and the late draw say of them.
    const auto place = [&](uint32_t step, double ground_y) {
      look(step, ground_y);
      std::for_each(std::execution::par, rows.begin(), rows.end(), [&](UINT y) {
        for (UINT x = 0; x < width; ++x) {
          const size_t pixel = (size_t{y} * TEXTURE_WIDTH) + x;
          Vector normal = (stripe(x) ? stripe_normal : Vector{0.0, 1.0, 0.0});
          const Vector plane = normal;
          counted[pixel] = static_cast<uint8_t>(expected[pixel] != 2);
          if (leaning) {
            Vector to_camera = {-positions[pixel][0], -positions[pixel][1], -positions[pixel][2]};
            const double away = std::sqrt(Dot(to_camera, to_camera));
            for (double& part : to_camera) part /= std::max(away, 1e-6);
            const double tilt = (leaning_paths ? LEANING : BentTilt(to_camera, LEANING));
            normal = {0.0, std::cos(tilt), std::sin(tilt)};
            counted[pixel] = static_cast<uint8_t>(counted[pixel] != 0 && to_camera[1] < std::sin(15.0 * 3.14159265358979 / 180.0));
          }
          if (on_wall[pixel] != 0) normal = {0.0, 0.0, -1.0};
          // Its fourth: NRD's material id, the ground's.
          guide[pixel] = {0, DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(normal[1])), DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(normal[2])),
                          DirectX::PackedVector::XMConvertFloatToHalf(cleaned ? 0.f : 0.4f)};
          material[pixel] = {};
          own[pixel] = {};
          if (expected[pixel] == 2) continue;
          material[pixel] = {PackedNormal((leaning || lit) ? late_drawn : normal), PackedNormal(plane), PackedColour(GREY), own_shine.specular};
          own[pixel] = {std::bit_cast<uint32_t>(late_depth[pixel]), 0xFF00FFFFu | (own_shine.reflectance << 16)};
        }
      });
      fill(bridge.normals.texture.Get(), guide.data(), TEXTURE_WIDTH * sizeof(guide[0]));
      fill(bridge.rt_late_material.texture.Get(), material.data(), TEXTURE_WIDTH * sizeof(material[0]));
      fill(bridge.rt_late_drawn.texture.Get(), own.data(), TEXTURE_WIDTH * sizeof(own[0]));
    };
    place(0, (bed ? 0.0 : PLATE_Y));
    if (drawn_faces) {
      Check(bridge.rt_geo_normal.texture != nullptr, "the drawn triangles' normals, shared by D3D11");
      // Straight up, as rt_positions.cs_5_0.hlsl packs it: the upper half's lowest bit a plant's.
      const uint32_t up = (PackedNormal({0.0, 1.0, 0.0}) & 0xFFFFu) | ((leaf ? 0xFFFDu : 0xFFFEu) << 16);
      fill(bridge.rt_geo_normal.texture.Get(), std::vector<uint32_t>(PIXELS, up).data(), TEXTURE_WIDTH * sizeof(up));
    }

    const auto eye_now = [&] { return std::array<float, 4>{static_cast<float>(view.eye[0]), static_cast<float>(view.eye[1]), static_cast<float>(view.eye[2]), 1.f}; };
    // Whose light the frames are for: the G-buffer surface's always behind the ground's own denoiser, NVIDIA's at NRD.
    const uint32_t own_route = (reconstructed ? RT_PATH_RECONSTRUCTED : ((by_nrd || by_amd) ? RT_PATH_NRD : 0u));
    uint32_t path_route = own_route;
    const auto bounce = [&](uint32_t reuse) {
      return TraceBounce(game.context.Get(), {.frame = frame, .width = width, .height = height, .bounce_width = width, .bounce_height = height, .rays = 1, .range = 60.f,
                                              .view_projection = view.view_projection, .eye = eye_now(),
                                              .path_flags = RT_PATH_TRACING | path_route | RT_PATH_AMBIENT | RT_PATH_KEPT_CUBE | RT_PATH_SUN_LIGHT | cached | reuse | (burning ? RT_PATH_TORCH_LIGHT : 0u) | (misty ? RT_REFLECTIONS_FOG : 0u),
                                              .path_bounces = (pt_bounce ? 1u : 2u), .path_samples = 1, .guides = true,
                                              .restir_flags = (1u << RT_RESTIR_SKY_FORM_SHIFT) | (by_pt ? RT_RESTIR_PT_BOUNCE : 0u),
                                              // The haze comes with its cube alone (rt_d3d12.hpp FogSky). Black here: this haze takes no colour from it.
                                              .environment_size = (smoky ? RT_ENVIRONMENT_SIZE : 0u), .environment_count = (smoky ? 1u : 0u),
                                              .camera_range = limited ? 1.f : 0.f});
    };
    // case=bounce reflect=1's, or the whole ones as the add-on asks for them under Ray Reconstruction (rt_core.hpp Reflections).
    const auto reflect = [&] {
      return TraceReflections(game.context.Get(),
                              {.frame = frame, .width = width, .height = height,
                               .flags = RT_REFLECTIONS | RT_REFLECTIONS_RAW | RT_REFLECTIONS_LIGHT | (reflects ? (RT_REFLECTIONS_SQUARED_LOBE | cached) : RT_SPECULAR_OCCLUSION),
                               .reflection_flags = (reflects ? (RT_REFLECTION_WHOLE | RT_REFLECTION_LOBE_GUIDE | RT_REFLECTION_OCCLUSION_NORMAL | (whole_material ? RT_REFLECTION_MATERIAL : 0u)) : 0u),
                               .range = 60.f, .view_projection = view.view_projection, .eye = eye_now(), .guides = true,
                               .environment_size = (reflects ? RT_ENVIRONMENT_SIZE : 0u), .environment_count = (reflects ? 1u : 0u)});
    };
    uint32_t amd_word = (by_amd ? RT_SCENE_RAY_REGENERATION : 0u);
    const auto traced = [&] {
      Check(prepare(), "the set");
      ++frame;
      if (moving) {
        write_motion = [&] { share_motion(ground_motion, ground_further, untold_off); };
      }
      return TraceScene(game.context.Get(), {.flags = RT_SUN_SHADOWS | RT_DETAILS | (burning ? RT_LOCAL_LIGHTS : 0u) | route, .kept_frames = (new_scene ? 1u : 0u), .ambient_range = 60.f, .frame = frame, .width = width, .height = height,
                                             .captures = captures, .lights = (burning ? std::span(torch_places) : std::span<std::array<float, 4>>()), .light_colours = torch_colours, .light_kinds = torch_kinds,
                                             .view_projection = view.view_projection, .eye = eye_now(), .light_size = (burning ? 0.1f : 0.f), .scene_flags = amd_word | (in_memory ? RT_SCENE_KEEP_LAST : 0u),
                                             .di_flags = (burning ? (RT_DI_LIGHTS | (in_memory ? RT_DI_SUN : 0u) | (unified ? (RT_DI_UNIFIED | RT_DI_UNIFIED_RR) : 0u) | ((in_parts && by_nrd) ? RT_DI_NRD : 0u)) : 0u) | (camera_cut ? RT_DI_RESET : 0u),
                                             .all_lights = ((tiles || !burning) ? std::span<const RtLight>() : std::span<const RtLight>(torch_list)), .middle_grey = middle_grey,
                                             .materials = (dressed ? black : MaterialRequest{})});
    };
    // The frame's DI request, as the add-on's at its first light draw (torch_di.hpp).
    const auto torches = [&] {
      clear(bridge.rt_di_light[0].texture.Get(), 4);
      return TraceDi(game.context.Get(), {.frame = frame, .width = width, .height = height, .di_flags = RT_DI_LIGHTS | (in_memory ? RT_DI_SUN : 0u)});
    };
    // What the G-buffer surface asks for in a frame, the torches first, as the game.
    const auto own_light = [&](uint32_t reuse) { return (!burning || torches()) && (lit || unbounced || bounce(reuse)); };
    const auto late_bounce = [&](uint32_t of_frame, bool asked) {
      clear(bridge.rt_late_tint.texture.Get(), 4);
      clear(late_answer, 8);
      if (moving && !ground_motion_only) {
        write_motion = [&] { share_motion(late_motion, late_further, untold_off); };
      }
      return TraceLate(game.context.Get(), {.frame = of_frame, .size = {width, height}, .inverse_view_projection = view.late_rows, .layer = RT_LATE_SOLID,
                                             .bounced = asked && !reflects && !lit, .reflected = asked && reflects, .torched = asked && lit});
    };
    const auto finished = [&] {
      game.QueueTail();
      Check(game.TailReached(), "the game's GPU gets past the request");
    };
    const auto untouched = [&] {
      const std::vector<uint8_t> bytes = ReadBack(game, late_answer, 8);
      return std::ranges::all_of(bytes, [](uint8_t byte) { return byte == 0; });
    };
    using Light = std::array<float, 3>;
    struct Lights {
      std::vector<Light> sum = std::vector<Light>(PIXELS);  // of the counted frames
      std::vector<Light> last = std::vector<Light>(PIXELS);
      std::vector<float> distance;  // case=reflect: the last frame's to what it mirrors
    };
    // material=0: what the game multiplies on the G-buffer surface's reflection, a flat one's (forward_surface.hlsli ForwardGameShine).
    const auto game_shine = [&](size_t pixel) {
      const double facing = positions[pixel][1] / std::max(double{positions[pixel][3]}, 1e-6);
      const double reflectance = own_shine.reflectance / 255.0;
      const double grazing = std::pow(std::max(1.0 - (2.0 * facing * facing), 0.0), 10.0) * std::sqrt(std::cos(1.53938 * own_shine.value[3]));
      return reflectance + ((std::min(60.0 * reflectance, 1.0) - reflectance) * grazing);
    };
    // A texture's light into `lights`; how many pixels' w is another one than 0 where no late surface is, or not the answer's on it.
    const auto add = [&](ID3D11Texture2D* texture, Lights* lights) -> size_t {
      if (texture == bridge.rt_di_light[0].texture.Get()) {
        const std::vector<uint8_t> bytes = ReadBack(game, texture, 4);
        const auto* texels = reinterpret_cast<const DirectX::PackedVector::XMFLOAT3PK*>(bytes.data());
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          if (counted[pixel] == 0) continue;
          DirectX::XMFLOAT3 light;
          DirectX::XMStoreFloat3(&light, DirectX::PackedVector::XMLoadFloat3PK(texels + pixel));
          lights->last[pixel] = {light.x, light.y, light.z};
          for (size_t channel = 0; channel < 3; ++channel) lights->sum[pixel][channel] += lights->last[pixel][channel];
        }
        return 0;
      }
      const std::vector<uint8_t> bytes = ReadBack(game, texture, 8);
      const auto* texels = reinterpret_cast<const std::array<DirectX::PackedVector::HALF, 4>*>(bytes.data());
      size_t wrong = 0;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const float answer = DirectX::PackedVector::XMConvertHalfToFloat(texels[pixel][3]);
        wrong += static_cast<size_t>(reflects ? ((answer != 0.f) != (expected[pixel] != 2)) : (answer != ((expected[pixel] != 2) ? 1.f : 0.f)));
        if (counted[pixel] == 0) continue;
        const double shine = ((!whole_material && texture != late_answer) ? game_shine(pixel) : 1.0);
        for (size_t channel = 0; channel < 3; ++channel) {
          lights->last[pixel][channel] = DirectX::PackedVector::XMConvertHalfToFloat(texels[pixel][channel]);
          if (shine != 1.0) lights->last[pixel][channel] *= static_cast<float>(shine * own_shine.value[channel]);
          lights->sum[pixel][channel] += lights->last[pixel][channel];
        }
      }
      if (reflects) {
        const std::vector<uint8_t> written = (texture == late_answer ? std::vector<uint8_t>() : ReadBack(game, bridge.rr_hit_distance.texture.Get(), 2));
        lights->distance.resize(PIXELS);
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          DirectX::PackedVector::HALF distance = texels[pixel][3];
          if (!written.empty()) std::memcpy(&distance, &written[pixel * 2], sizeof(distance));
          lights->distance[pixel] = std::max(DirectX::PackedVector::XMConvertHalfToFloat(distance), 0.f);
        }
      }
      return wrong;
    };
    // The frames from `first` on, the G-buffer surface at `ground_y`: its light, and the late one's (null: its own alone, the truth of a run
    // that comes after it with the same numbers).
    const auto run = [&](uint32_t first, double ground_y, uint32_t reuse, Lights* ground, Lights* late_light) {
      const uint32_t first_step = ((apart_start && late_light == nullptr) ? 1u : 0u);
      frame = first + first_step;
      if (reflects) {
        ground_shines((bed && late_light != nullptr) ? other_shine : own_shine);
      }
      if (lit) {
        const std::array<uint32_t, 4> texel = ((bed && late_light != nullptr) ? light_surface_of(other_shine, 0.12) : light_surface_of(own_shine, GREY));
        fill(bridge.rt_light_surface.texture.Get(), std::vector(PIXELS, texel).data(), TEXTURE_WIDTH * sizeof(texel));
        if (leaning) {
          captures.resize((corners.size() / 6) - (late_light == nullptr ? 0 : 1), captures.back());
          if (late_light == nullptr) captures.back() = {.key = static_cast<uint64_t>(11 + corners.size() - 6), .first_vertex = static_cast<uint32_t>(corners.size() - 6), .vertex_count = 6, .flags = RT_DYNAMIC};
        }
      }
      if (!reconstructed) {
        path_route = (late_light == nullptr ? static_cast<uint32_t>(RT_PATH_NRD) : own_route);
        amd_word = ((by_amd && late_light != nullptr) ? RT_SCENE_RAY_REGENERATION : 0u);
      }
      by_pt = pt_bounce && late_light != nullptr;
      const bool over_bed = watered && late_light != nullptr;
      size_t wrong = 0;
      for (uint32_t step = first_step; step < WARM_FRAMES + COUNTED_FRAMES; ++step) {
        if (moving || step == first_step) {
          place(step, ground_y);
        } else if (over_bed) {
          look(step, ground_y);
        }
        if (walled && (step == first_step || step == WARM_FRAMES)) {
          light_picture((step < WARM_FRAMES) ? PICTURE_LIGHT_BEFORE : PICTURE_LIGHT);
        }
        if (in_memory && step == first_step) {
          // The sun is in that memory only while last frame's scene is kept, which the helper makes beside these frames (dlaa_bridge.h RT_DI_SUN).
          constexpr uint32_t SCENE_FRAMES = 60;
          frame -= SCENE_FRAMES;
          for (uint32_t before = 0; before < SCENE_FRAMES; ++before) {
            Check(traced() && own_light(reuse), "a frame before the counted ones");
            finished();
          }
          Check((std::atomic_ref(bridge.shared->rt_di_ok).load(std::memory_order_acquire) & RT_DI_OK_SUN) != 0, "the sun is in the torches' memory before the counted frames");
        }
        // The light without and with the torches or the materials, each from an empty cache: its cells keep what an unseen surface sent before.
        new_scene = (torch_hits || with_materials || smoky) && step == first_step;
        camera_cut = cut && step == CUT_STEP;
        if (camera_cut || (cut && step == first_step)) {
          auto texels = sun_texels;
          for (size_t texel = 2; texel <= 8 && !camera_cut; ++texel) {
            for (size_t channel = 0; channel < 3; ++channel) texels[texel][channel] *= 4.f;
          }
          fill(bridge.rt_sun.texture.Get(), texels.data(), sizeof(texels));
        }
        Check(traced(), "a frame traced");
        Check(own_light(reuse), "the Light Bounce or the DI request answered");
        if (over_bed) look(step, PLATE_Y);
        if (mirrored || reflects) Check(reflect(), "the reflections answered");
        const bool left_out = (apart_start && step == 0) || (losing && step % 2 == 0);
        if (late_light != nullptr && !left_out) Check(late_bounce(frame, true), "the late request answered");
        finished();
        if (step < WARM_FRAMES || left_out) continue;
        if (by_pt) Check(Reached([&] { return (std::atomic_ref(bridge.shared->rt_di_ok).load(std::memory_order_acquire) & RT_DI_OK_UNIFIED_PATHS) != 0; }), "ReSTIR PT ran in a counted frame");
        add((lit ? bridge.rt_di_light[0] : (reflects ? bridge.rt_reflection : bridge.rt_bounce)).texture.Get(), ground);
        if (late_light != nullptr) wrong += add(late_answer, late_light);
      }
      return wrong;
    };
    // The parts whose two sums differ by more than the bar, and the furthest apart.
    struct Compared {
      size_t parts = 0;
      size_t apart = 0;
      double furthest = 0.0;  // of the light
      double mean = 0.0;
      double squares = 0.0;  // of the parts' differences in each colour, of the light: their mean
    };
    const auto compare = [&](const std::vector<Light>& truth_light, const std::vector<Light>& shown) {
      Compared result;
      std::array<double, 2> whole = {};
      for (UINT top = 0; top < height; top += PART) {
        for (UINT left = 0; left < width; left += PART) {
          size_t count = 0;
          std::array<std::array<double, 3>, 3> sums = {};  // a colour's light, difference and its square
          for (UINT y = top; y < std::min(top + PART, height); ++y) {
            for (UINT x = left; x < std::min(left + PART, width); ++x) {
              const size_t pixel = (size_t{y} * TEXTURE_WIDTH) + x;
              if (counted[pixel] == 0) continue;
              ++count;
              for (size_t channel = 0; channel < 3; ++channel) {
                const double right = double{truth_light[pixel][channel]} / COUNTED_FRAMES;
                const double difference = (double{shown[pixel][channel]} / COUNTED_FRAMES) - right;
                sums[channel][0] += right;
                sums[channel][1] += difference;
                sums[channel][2] += difference * difference;
              }
            }
          }
          if (count < 10000) continue;
          ++result.parts;
          bool within = true;
          for (const auto& [right, difference, square] : sums) {
            const double pixels = static_cast<double>(count);
            const double off = difference / pixels;
            const double error = std::sqrt(std::max(0.0, (square / pixels) - (off * off)) / pixels);
            within = within && std::abs(off) <= (3.0 * error) + (0.01 * right / pixels);
            result.furthest = std::max(result.furthest, std::abs(difference / right));
            result.squares += (difference / right) * (difference / right);
            whole[0] += right;
            whole[1] += difference;
          }
          result.apart += static_cast<size_t>(!within);
        }
      }
      result.mean = whole[1] / whole[0];
      result.squares /= 3.0 * static_cast<double>(std::max<size_t>(result.parts, 1));
      return result;
    };
    // The G-buffer surface's light without a memory and neighbours, the counted frames' sum: the row picks=rtxdi leaves it.
    constexpr const char* TRUTH_FILE = "torches_truth.bin";
    constexpr const char* BATCHES_TRUTH_FILE = "torches_truth_batches.bin";  // the mean of the batches' sums
    const auto keep_truth = [](const char* name, const std::vector<Light>& truth) {
      std::ofstream file(name, std::ios::binary);
      file.write(reinterpret_cast<const char*>(truth.data()), static_cast<std::streamsize>(truth.size() * sizeof(Light)));
      file.close();
      Check(!file.fail(), "the light without the ground's memory kept");
    };
    const auto read_truth = [&](const char* name, Lights* truth) {
      std::ifstream file(name, std::ios::binary);
      Check(static_cast<bool>(file.read(reinterpret_cast<char*>(truth->sum.data()), static_cast<std::streamsize>(truth->sum.size() * sizeof(Light)))),
            "the light without the ground's memory, by the same row without reuse=1 before this one");
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        for (size_t channel = 0; channel < 3; ++channel) truth->last[pixel][channel] = truth->sum[pixel][channel] / COUNTED_FRAMES;
      }
    };

    if (in_parts) {
      constexpr uint32_t FRAMES = 6;
      fill(bridge.rt_light_surface.texture.Get(), std::vector(PIXELS, light_surface_of(own_shine, GREY)).data(), TEXTURE_WIDTH * sizeof(std::array<uint32_t, 4>));
      for (const auto& light : bridge.rt_di_light) {
        D3D11_TEXTURE2D_DESC desc = {};
        light.texture->GetDesc(&desc);
        Check(desc.Format == DXGI_FORMAT_R11G11B10_FLOAT, "the torches' two textures in R11G11B10");
      }
      // A frame whose torches are asked in parts or as the one sum; whether the helper lit them.
      const auto asked = [&](uint32_t form) {
        if (!traced()) return false;
        for (const auto& light : bridge.rt_di_light) clear(light.texture.Get(), 4);
        const bool answered = TraceDi(game.context.Get(), {.frame = frame, .width = width, .height = height, .di_flags = RT_DI_LIGHTS | form | (by_nrd ? RT_DI_NRD : 0u)});
        finished();
        return answered && (std::atomic_ref(bridge.shared->rt_di_ok).load(std::memory_order_acquire) & RT_DI_OK_LIGHTS) != 0;
      };
      using Pair = std::array<std::vector<uint8_t>, 2>;
      const auto both = [&] { return Pair{ReadBack(game, bridge.rt_di_light[0].texture.Get(), 4), ReadBack(game, bridge.rt_di_light[1].texture.Get(), 4)}; };
      const auto texel = [](const std::vector<uint8_t>& bytes, size_t pixel) {
        DirectX::XMFLOAT3 light;
        DirectX::XMStoreFloat3(&light, DirectX::PackedVector::XMLoadFloat3PK(reinterpret_cast<const DirectX::PackedVector::XMFLOAT3PK*>(bytes.data()) + pixel));
        return Light{light.x, light.y, light.z};
      };
      Check(Reached([&] { return asked(0u); }), "the torches' one sum answered once");
      if (refused) {
        for (uint32_t step = 0; step < FRAMES; ++step) {
          const bool shone = asked(RT_DI_PARTS);
          const Pair light = both();
          Check(!shone && std::ranges::all_of(light, [](const std::vector<uint8_t>& bytes) { return std::ranges::all_of(bytes, [](uint8_t byte) { return byte == 0; }); }),
                "no torches where the program of their parts can not be made");
        }
        Check(asked(0u), "the one sum still answered");
      } else {
        Check(Reached([&] { return asked(RT_DI_PARTS); }), "the torches' two parts answered once");
        std::array<Pair, 2> pictures;  // in parts, the one sum
        for (size_t form = 0; form < pictures.size(); ++form) {
          frame = 1000;  // no last frame, and the same numbers
          for (uint32_t step = 0; step < FRAMES; ++step) Check(asked(form == 0 ? RT_DI_PARTS : 0u), "a frame with torches");
          pictures[form] = both();
        }
        // TwPointLightMatteColour of the surface's words.
        const double root = std::lround(std::sqrt(GREY) * 255.0) / 255.0;
        const double colour = root * root * (1.0 - (own_shine.reflectance / 255.0));
        size_t pixels = 0;
        size_t wrong = 0;
        std::array<double, 3> means = {};  // matte x colour, shine, the sum
        double furthest = 0.0;             // in steps
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          if (counted[pixel] == 0) continue;
          ++pixels;
          const std::array<Light, 2> parts = {texel(pictures[0][0], pixel), texel(pictures[0][1], pixel)};
          const std::array<Light, 2> sums = {texel(pictures[1][0], pixel), texel(pictures[1][1], pixel)};  // a texture a light model
          bool within = true;
          for (size_t channel = 0; channel < 3; ++channel) {
            const auto step_at = [&](double value) { return std::exp2(std::floor(std::log2(std::max(value, std::exp2(-14.0)))) - (channel == 2 ? 5.0 : 6.0)); };
            const double sum = double{sums[0][channel]} + sums[1][channel];
            const double matte = parts[0][channel] * colour;
            const double steps_off = std::abs(matte + parts[1][channel] - sum) / ((step_at(parts[0][channel]) * colour) + step_at(parts[1][channel]) + step_at(sum));
            within = within && steps_off <= 1.0;
            furthest = std::max(furthest, steps_off);
            means[0] += matte;
            means[1] += parts[1][channel];
            means[2] += sum;
          }
          wrong += static_cast<size_t>(!within);
        }
        for (double& mean : means) mean /= 3.0 * static_cast<double>(std::max<size_t>(pixels, 1));
        std::printf("  parts: matte x colour %.4f + shine %.4f, the one sum %.4f on the mean; %zu of %zu pixels further apart than the textures' steps, at most %.2f of them\n", means[0], means[1],
                    means[2], wrong, pixels, furthest);
        Check(pixels > 1000000 && means[0] > 0.02 * means[2] && means[1] > 0.02 * means[2] && means[2] > 0.0, "both parts have light");
        Check(wrong * 1000 <= pixels, "the matte light x its colour + the shine is the one sum");
      }
      std::printf("  %s\n", TraceStatus().c_str());
      leave_card();
      const std::string log = ReadHelperLog();
      Check(tw_test::IsHelperLogOf(log), "the log is this run's own helper's");
      size_t said = 0;
      for (size_t at = log.find("The torches' light in two parts: its program could not be made"); at != std::string::npos; at = log.find("The torches' light in two parts: its program could not be made", at + 1)) ++said;
      Check(said == (refused ? 1u : 0u), "the log says once that the parts' program could not be made, and only then");
      const std::string_view mode = ValueOf(argc, argv, "mode=");
      const bool by_neeat = !by_rtxdi && !by_nrd;  // behind NRD the torches are RTXDI's (rt_d3d12.hpp di_nrd_asked)
      Check((log.find("NEE-AT ran: ") != std::string::npos) == by_neeat && (!by_neeat || mode.empty() || log.find(mode == "2" ? ": 5 looked at, 1 rays" : (mode == "3" ? ": 3 looked at, 1 rays" : ": 3 looked at, 2 rays")) != std::string::npos),
            "the row's own picker");
      Check((log.find(": torches alone.") != std::string::npos) == by_nrd, "NVIDIA's denoiser cleaned the torches with route=nrd alone");
      std::printf("PASS\n");
      return 0;
    }
    Check(Reached(traced) && Reached([&] { return traced() && own_light(0u); }), "every kind of request answered once");
    constexpr ULONGLONG PROGRAMS = 420000;  // ReSTIR PT's, on a busy processor
    if (pt_bounce) {
      by_pt = true;
      Check(Reached([&] { return traced() && own_light(0u) && (std::atomic_ref(bridge.shared->rt_di_ok).load(std::memory_order_acquire) & RT_DI_OK_UNIFIED_PATHS) != 0; }, nullptr, PROGRAMS),
            "a Light Bounce by ReSTIR PT");
    }
    // Its denoiser is made here: from a frame number past the runs' (as room=1), or their first frame, number 1001, finds it unused for 600.
    if (cleaned && with_materials) frame = 3000;
    if (pt_bounce || torch_hits || with_materials || smoky) Check(Reached([&] { return traced() && own_light(0u) && late_bounce(frame, true); }), "this form's late request answered once");
    if (unified && lit) {
      Check(Reached([&] { return traced() && torches() && (std::atomic_ref(bridge.shared->rt_di_ok).load(std::memory_order_acquire) & RT_DI_OK_UNIFIED) != 0; }, nullptr, PROGRAMS),
            "a frame of ReSTIR PT");
    }
    if (mirrored || reflects) Check(Reached([&] { return traced() && (unbounced || bounce(0u)) && reflect(); }), "the reflections answered once");
    if (reused && !lit) Check(Reached([&] { return traced() && bounce(RT_PATH_REUSE | RT_PATH_REUSE_BALANCED | RT_PATH_REUSE_BALANCED_RAYTRACED); }), "ReSTIR GI answered once");
    if (cleaned && !by_nrd) {
      path_route = RT_PATH_NRD;
      amd_word = 0u;
      Check(Reached([&] { return traced() && bounce(0u); }), "the G-buffer surface's Light Bounce at NRD answered once");
      path_route = own_route;
      amd_word = (by_amd ? RT_SCENE_RAY_REGENERATION : 0u);
    }
    if (roomless) {
      frame = 3000;
      Check(traced() && bounce(0u) && late_bounce(frame, true), "a frame on a full card");
      finished();
      Check(!untouched(), "an answer without a question for free memory");
    }
    if (textures_refused) {
      frame = 3000;
      for (uint32_t step = 0; step < 400; ++step) {
        Check(traced() && bounce(0u) && late_bounce(frame, true), "a frame without the late denoiser");
        if (step % 100 != 0 && step != 399) continue;
        finished();
        Check(untouched(), "no answer where the denoiser can not be made");
      }
      leave_card();
      const std::string log = ReadHelperLog();
      Check(tw_test::IsHelperLogOf(log), "the log is this run's own helper's");
      constexpr std::string_view NAME = "NRD REBLUR (late light: solid things): ";
      const size_t said = log.find(NAME);
      Check(said != std::string::npos && log.compare(said + NAME.size(), 9, "no memory") == 0 && log.find(NAME, said + 1) == std::string::npos,
            "the log says once that the late denoiser can not be made, and it is not tried again");
      std::printf("PASS\n");
      return 0;
    }
    if (cleaned && moving && !nearing) {
      frame = 3000;
      place(1, PLATE_Y);
      Check(std::ranges::count_if(late_motion, [](const HalfMotion& motion) { return motion != HalfMotion{}; }) > 1000000, "the picture moves");
      Check(traced() && bounce(0u) && late_bounce(frame, true), "the first late request, in motion");
      finished();
      Check(!untouched(), "an answer in motion");
      Check(std::memcmp(ReadBack(game, bridge.motion.texture.Get(), sizeof(HalfMotion)).data(), late_motion.data(), PIXELS * sizeof(HalfMotion)) == 0,
            "the shared motion as it was written, behind the late denoiser's restart");
    }
    Lights right;
    if (const uint32_t batches = (lit ? static_cast<uint32_t>(std::atoi(std::string(ValueOf(argc, argv, "batches=")).c_str())) : 0u); batches != 0) {
      if (reused) read_truth(BATCHES_TRUTH_FILE, &right);
      std::vector<Light> all(PIXELS);
      size_t over = 0;
      double squares = 0.0;
      for (uint32_t batch = 0; batch < batches; ++batch) {
        Lights ground;
        run((HasWord(argc, argv, "fault=same_batch") ? 1000 : 1000 * (batch + 1)) + (reused ? 0 : 500), PLATE_Y, 0u, &ground, nullptr);
        if (reused) {
          const Compared one = compare(right.sum, ground.sum);
          std::printf("  batch %u: %zu of %zu parts over the bar, at most %.3f %% apart, %.3f %% as a root mean square\n", batch, one.apart, one.parts, 100.0 * one.furthest,
                      100.0 * std::sqrt(one.squares));
          over += one.apart;
          squares += one.squares / batches;
        }
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          for (size_t channel = 0; channel < 3; ++channel) all[pixel][channel] += ground.sum[pixel][channel] / static_cast<float>(batches);
        }
      }
      if (reused) {
        const Compared whole = compare(right.sum, all);
        const double left = std::sqrt(whole.squares / squares);
        std::printf("  all %u: %zu parts over the bar, at most %.3f %% apart, %.4f %% brighter on the mean, %.3f %% as a root mean square: %.3f of one batch's\n", batches, whole.apart,
                    100.0 * whole.furthest, 100.0 * whole.mean, 100.0 * std::sqrt(whole.squares), left);
        Check(over != 0, "one batch with the ground's memory is over the bar for pixels that each draw for themselves");
        Check(left <= 0.5, "with more batches the light with the ground's memory comes to the light without");
      } else {
        keep_truth(BATCHES_TRUTH_FILE, all);
      }
      leave_card();
      std::printf("PASS\n");
      return 0;
    }
    Lights shown;
    size_t wrong = 0;
    const bool filtered = HasWord(argc, argv, "grey=1");
    // The G-buffer surface's light without and with the torches or the materials, no late paths beside it: they add to the ground's cache.
    Lights plain;
    Lights changed;
    Lights unhazed;  // smoke=1: with the smoke alone
    if (torch_hits || with_materials || smoky) {
      burning = false;
      dressed = false;
      if (smoky) weather(false, false);
      run(1000, PLATE_Y, 0u, &plain, nullptr);
      burning = with_torches;
      dressed = with_materials;
      if (smoky) {
        weather(true, false);
        run(1000, PLATE_Y, 0u, &unhazed, nullptr);
        weather(true, true);
      }
      run(1000, PLATE_Y, 0u, &changed, nullptr);
    }
    if (bed || moving || apart_start || idle || filtered || watered || sunny_reuse || pt_bounce || (lit && leaning) || (cleaned && !by_nrd)) {
      Lights unfiltered;
      if (filtered) {
        run(1000, PLATE_Y, 0u, &unfiltered, nullptr);
        double light = 0.0;
        for (const Light& pixel : unfiltered.sum) light += (pixel[0] + pixel[1] + pixel[2]) / (3.0 * COUNTED_FRAMES);
        // About 0.7 of a pixel's light, for one looked-at torch's (rt_neeat_host.hpp FireflyThresholdsOf at full size).
        middle_grey = static_cast<float>(0.0003 * light / static_cast<double>(std::ranges::count(counted, uint8_t{1})));
      }
      if (lit && reused) {
        Check(!leaning && !behind, "the kept light is this scene's");
        read_truth(TRUTH_FILE, &right);
      } else {
        run(1000, PLATE_Y, 0u, &right, nullptr);
      }
      if (filtered) {
        const Compared cut = compare(unfiltered.sum, right.sum);
        std::printf("  the firefly filter: %.2f %% of the light on the mean\n", 100.0 * cut.mean);
        Check(cut.mean < -0.03, "the firefly filter takes light from the G-buffer surface");
      }
      if (idle) {
        Lights unread;
        Lights unread_late;
        run(5000, PLATE_Y, 0u, &unread, &unread_late);
        frame += (HasWord(argc, argv, "fault=idle") ? 467 : 700);
        Check(traced(), "a frame after the pause");
      }
      Lights under;
      wrong = run(1000, (bed ? 0.0 : (watered ? BED_Y : PLATE_Y)), (reused ? (RT_PATH_REUSE | RT_PATH_REUSE_BALANCED | RT_PATH_REUSE_BALANCED_RAYTRACED) : 0u), &under, &shown);
      if (bed) {
        const Compared other = compare(right.sum, under.sum);
        std::printf("  the ground under it: %zu of %zu parts another light, at most %.2f %% apart\n", other.apart, other.parts, 100.0 * other.furthest);
        Check(other.apart * 2 >= other.parts && other.furthest > 0.03, "the scene tells the ground's light from the late surface's");
      }
      if (watered) {
        const Compared other = compare(right.sum, under.sum);
        std::printf("  the bed under it: %.2f %% of the light on the mean\n", 100.0 * other.mean);
        Check(other.mean < -0.3, "the sheet hides the torches from half of the bed");
      }
    } else {
      wrong = run(1000, PLATE_Y, 0u, &right, &shown);
    }
    std::printf("  %s\n", TraceStatus().c_str());
    if (torch_hits || with_materials) {
      const double brighter = compare(plain.sum, changed.sum).mean;
      std::printf("  the G-buffer surface's light against one without the %s: %.2f %% brighter on the mean\n", (torch_hits ? "torches" : "materials"), 100.0 * brighter);
      Check(torch_hits ? brighter >= 0.05 : brighter <= -0.05, "what the paths hit is lit by the torches (torches=1), black by its material (materials=1)");
    }
    if (smoky) {
      const Compared other = compare(plain.sum, changed.sum);
      std::printf("  the G-buffer surface's light against one without smoke and haze: at most %.2f %% apart, %.2f %% on the mean\n", 100.0 * other.furthest, 100.0 * other.mean);
      Check(other.furthest >= 0.1, "smoke and haze change the light on the surface");
      const Compared hazed = compare(unhazed.sum, changed.sum);
      std::printf("  with the smoke, the haze alone: at most %.2f %% apart, %.2f %% on the mean\n", 100.0 * hazed.furthest, 100.0 * hazed.mean);
      Check(hazed.furthest >= 0.05, "the haze alone changes the light on the surface");
    }
    const Compared result = compare(right.sum, shown.sum);
    // The last frame, pixel by pixel.
    size_t pixels = 0;
    size_t close = 0;
    double brightness = 0.0;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (counted[pixel] == 0) continue;
      ++pixels;
      for (const float part : right.last[pixel]) brightness += part / 3.0;
    }
    brightness /= static_cast<double>(std::max<size_t>(pixels, 1));
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (counted[pixel] == 0) continue;
      bool within = true;
      for (size_t channel = 0; channel < 3; ++channel) within = within && std::abs(double{shown.last[pixel][channel]} - right.last[pixel][channel]) <= brightness * 4.0 / 255.0;
      close += static_cast<size_t>(within);
    }
    std::printf("  the last frame: %.3f %% of %zu pixels within 4/255 of its mean light, %.4f\n", 100.0 * static_cast<double>(close) / static_cast<double>(std::max<size_t>(pixels, 1)), pixels,
                brightness);
    std::printf("  bounce: %zu parts, %zu over the bar, at most %.3f %% apart, %.4f %% brighter on the mean; %zu pixels with a wrong w\n", result.parts, result.apart, 100.0 * result.furthest,
                100.0 * result.mean, wrong);
    Check(result.parts >= 12, "parts enough");
    Check(brightness > 0.05, "light on the surfaces at all");  // two black pictures are the same too
    Check(wrong == 0, "traced (w 1; case=reflect: not 0) on every late pixel and on no other");
    bool mirrored_as_far = true;
    if (reflects) {
      Check((bridge.shared->rt_nrd_off & RT_NRD_OFF_REFLECT_WHOLE) == 0u && bridge.late_reflection_written, "the whole reflections, and the add-on knows of the answer");
      std::array<size_t, 3> count = {};  // within 1 %, at a surface, at the sky
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (counted[pixel] == 0) continue;
        const float wanted = right.distance[pixel];
        count[0] += static_cast<size_t>(std::abs(shown.distance[pixel] - wanted) <= 0.01f * wanted);
        count[1] += static_cast<size_t>(wanted > 0.f && wanted < 65504.f);
        count[2] += static_cast<size_t>(wanted == 65504.f);
      }
      std::printf("  hit distance: %zu of %zu pixels within 1 %%; %zu at a surface, %zu at the sky\n", count[0], pixels, count[1], count[2]);
      Check(leaning || (count[1] * 50 >= pixels && count[2] * 50 >= pixels), "the surface mirrors both the plate and the sky");
      mirrored_as_far = count[0] * 100 >= pixels * 99;
      if (walled) {
        // Over 11 m ahead the plate and the wall in the sun are 5 m away or more: what is nearer is the wall across the view.
        size_t mirrors = 0;
        size_t shines = 0;
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          if (counted[pixel] == 0 || positions[pixel][2] < 11.f || right.distance[pixel] <= 0.f || right.distance[pixel] >= 4.9f) continue;
          ++mirrors;
          shines += static_cast<size_t>(std::ranges::all_of(right.last[pixel], [](float part) { return part > 0.f; }));
        }
        std::printf("  the wall in the picture: %zu pixels of the G-buffer surface mirror it, %zu with its light\n", mirrors, shines);
        Check(mirrors * 100 >= pixels && shines * 100 >= mirrors * 99, "the G-buffer surface mirrors the light that the picture shows on the wall");
      }
    }
    for (const auto& [of_frame, asked] : {std::pair{frame, false}, {frame + 1, true}}) {
      late_bounce(of_frame, asked);
      finished();
      Check(untouched(), "nothing written for a request that does not ask, or of another frame");
    }
    if (lit) {
      Check((bridge.shared->rt_di_ok & RT_DI_OK_LIGHTS) != 0 && ((bridge.shared->rt_di_ok & RT_DI_OK_SUN) != 0) == in_memory
                && ((bridge.shared->rt_di_ok & RT_DI_OK_UNIFIED) != 0) == unified,
            "the DI requests ran as the row asks them");
      Check(traced(), "a frame without its DI request");
      late_bounce(frame, true);
      finished();
      Check(untouched(), "nothing written in a frame whose DI request did not come");
    }
    if (skewed) {
      for (float& part : view.view_projection) part *= 1.1f;
      Check(traced() && bounce(0u) && late_bounce(frame, true), "a frame of a camera NRD refuses");
      finished();
      Check(untouched(), "no light behind a camera NRD refuses");
    }
    if (away) {
      route = RT_RECONSTRUCTED;
      for (uint32_t step = 0; step < 122; ++step) Check(traced(), "a frame under Ray Reconstruction");
      route = RT_NRD;
      Check(traced() && bounce(0u) && late_bounce(frame, true), "a frame at NRD again");
      finished();
    }
    leave_card();
    // The denoiser's life, by the helper's log.
    const std::string log = ReadHelperLog();
    Check(tw_test::IsHelperLogOf(log), "the log is this run's own helper's");
    const auto times = [&](std::string_view line) {
      size_t count = 0;
      for (size_t at = log.find(line); at != std::string::npos; at = log.find(line, at + line.size())) ++count;
      return count;
    };
    Check(!with_torches || (times("NEE-AT ran: ") != 0) == !by_rtxdi, "the row's own picker");
    Check(!smoky || times("Smoke in the Light Bounce: on") != 0, "the paths met the smoke's cards");
    Check((times("NEE-AT picks the torches at the paths' hits") != 0) == torch_hits && times("a build of the paths' hits failed") == 0, "NEE-AT's builds of the paths' hits with torches=1 alone");
    Check((times("Hit materials: the paths' hits read them") != 0) == with_materials, "the builds that read materials with materials=1 alone");
    constexpr std::string_view MADE = "NRD REBLUR (late light: solid things): ";
    const std::array<size_t, 2> life = {times(MADE), times("An NRD denoiser released (unused for 600 frames)")};
    uint64_t megabytes = 0;
    if (const size_t at = log.find(MADE); at != std::string::npos) megabytes = std::strtoull(log.c_str() + at + MADE.size(), nullptr, 10);
    std::printf("  its denoiser made %zu, given back %zu; %llu MB\n", life[0], life[1], static_cast<unsigned long long>(megabytes));
    Check(life == std::array<size_t, 2>{(cleaned ? ((idle || away) ? 2u : 1u) : 0u), (idle ? 1u : 0u)},
          "the denoiser made at its first request, given back 600 frames after its last one or 120 into Ray Reconstruction, none under Ray Reconstruction");
    Check(!cleaned || (megabytes << 20) <= uint64_t{63} * inputs[0] * inputs[1], "the denoiser's memory at most 63 bytes a pixel");
    const char* const noise_file = (in_memory ? "torches_noise_sun.txt" : "torches_noise.txt");
    double noise = 0.0;  // 0: a row that does not measure it
    if (by_rtxdi && !tiles && !unified && !bed && !leaning && !behind && !watered) {
      // How far a pixel of the last frame lies from the light around it (16 x 16 pixels of the G-buffer surface in all frames), of that light.
      // By its luminance, which the picks are weighed by: the colour of the one torch a pixel shows is as noisy with every kind of pick.
      constexpr UINT AROUND = 16;
      const auto luminance = [](const Light& light) { return (0.2126 * light[0]) + (0.7152 * light[1]) + (0.0722 * light[2]); };
      double squares = 0.0;
      double whole = 0.0;
      size_t compared = 0;
      for (UINT top = 0; top + AROUND <= height; top += AROUND) {
        for (UINT left = 0; left + AROUND <= width; left += AROUND) {
          double around = 0.0;
          size_t count = 0;
          for (UINT at = 0; at < AROUND * AROUND; ++at) {
            const size_t pixel = (size_t{top + (at / AROUND)} * TEXTURE_WIDTH) + left + (at % AROUND);
            count += counted[pixel];
            around += luminance(right.sum[pixel]) / COUNTED_FRAMES;
          }
          if (count != AROUND * AROUND) continue;
          around /= AROUND * AROUND;
          for (UINT at = 0; at < AROUND * AROUND; ++at) {
            const double off = luminance(shown.last[(size_t{top + (at / AROUND)} * TEXTURE_WIDTH) + left + (at % AROUND)]) - around;
            squares += off * off;
          }
          whole += around * AROUND * AROUND;
          compared += count;
        }
      }
      Check(compared * 2 >= pixels, "pixels enough for the noise");
      noise = std::sqrt(squares / static_cast<double>(compared)) / (whole / static_cast<double>(compared));
      std::printf("  noise in a frame: %.4f of the light\n", noise);
    }
    // Before the light: noise alone can take a part over the light's bar, and a planted fault that only makes noise must fail by its own sentence.
    if (noise != 0.0 && reused) {
      double alone = 0.0;
      Check(static_cast<bool>(std::ifstream(noise_file) >> alone) && alone > 0.0, "the noise without the ground's picks, by the same row without reuse=1 before this one");
      std::printf("  without the ground's picks: %.4f\n", alone);
      if (in_memory) {
        Check(noise <= 1.1 * alone, "with the sun in the ground's memory the late surface's light is no noisier than by its first picks alone");
      } else {
        Check(noise <= 0.9 * alone, "the ground's picks beside the late surface take noise from its light");
      }
    }
    Check(result.apart == 0, "the light on the late surface is a G-buffer surface's of the same place, triangle, normal and colour");
    // Behind the light: a surface with the ground's place or an unbent normal is wrong in both, and must fail by the light's sentence.
    Check(mirrored_as_far, "what the late surface mirrors is as far away as what a G-buffer surface there does");
    Check(!cleaned || close * 100 >= pixels * 99, "the late surface's cleaned light is the G-buffer surface's own at its place");
    Check(!torch_hits || close * 100 >= pixels * 97, "the late paths pick the torches that the G-buffer surface's paths pick");
    if (noise != 0.0 && !reused) {
      Check(static_cast<bool>(std::ofstream(noise_file) << noise), "the noise kept");
      if (!in_memory && !filtered) keep_truth(TRUTH_FILE, right.sum);
    }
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
    if (waits) {
      // A line a request: its number, its frame, "late <layer>", the milliseconds it waited on the processor, ...
      std::ifstream profile(std::filesystem::path(bridge_api::internal::HelperPath()).replace_filename(L"tw_rt_profile_helper.csv"));
      std::array<std::vector<double>, RT_LATE_LAYERS> waited;
      for (std::string line; std::getline(profile, line);) {
        constexpr std::string_view KIND = ",late ";
        const size_t kind = line.find(KIND);
        if (kind == std::string::npos) continue;
        waited.at(static_cast<size_t>(line[kind + KIND.size()] - '0')).push_back(std::atof(line.c_str() + kind + KIND.size() + 2));
      }
      bool none = true;
      for (size_t layer = 0; layer < waited.size(); ++layer) {
        auto& times = waited[layer];
        if (times.empty()) continue;
        std::ranges::sort(times);
        const double middle = times[times.size() / 2];
        none = none && middle <= 0.02;
        std::printf("  layer %zu: %zu late requests, waited on the processor %.3f ms in the middle, %.3f ms at most\n", layer, times.size(), middle, times.back());
      }
      Check(none, "no late request waits for the other layer's");
      Check(std::ranges::none_of(waited, [](const auto& times) { return times.size() < 8; }), "both layers' late requests in the helper's profile");
    }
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
                                         times("The late light's rays history released"), times("NRD SIGMA (late light: solid things): "),
                                         times("NRD SIGMA: "), times(" ms (its pipelines kept)")};
    std::printf("  the water's denoiser made %zu, given back %zu; its rays given back %zu; the ropes' denoiser made %zu, the sun's %zu; %zu made with kept pipelines\n", lines[0], lines[1],
                lines[2], lines[3], lines[4], lines[5]);
    Check(lines == std::array<size_t, 6>{2, 1, 1, 0, 1, 2}, "the late light's memory goes 600 frames after its last request and comes back with the next");
  }
  std::printf("PASS\n");
  return 0;
}
