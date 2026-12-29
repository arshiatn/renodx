/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/format.hpp"
#include "../../utils/hash.hpp"
#include "../../utils/log.hpp"
#include "../../utils/pipeline.hpp"
#include "./ask_again.hpp"
#include "./dxbc.hpp"
#include "./fog_layers.hpp"
#include "./frame_history.hpp"
#include "./light_bounce.hpp"
#include "./pass_timing.hpp"
#include "./surface_export.hpp"
#include "./view_share.hpp"

// Screen-space shadows (Experimental): Bend Studio's screen-space shadows (Apache 2.0, Copyright 2023 Sony Interactive
// Entertainment; sss_setup.cs_5_0.hlsl, bend_sss_gpu.hlsli) on the sun's light.
// The game's shadowed sun light shaders are patched as they are created (their bytecode, on top of the render scale's
// patch (view_share.hpp): after their shadow's saturate, x 1 - t49 at the pixel; t49 unbound reads 0, the game's
// light), so the sun's direct light, and nothing else, gets the screen-space shadow. At the frame's first patched sun
// draw of the main view (the display's size), with compute: the
// scene's depth (the depth-stencil buffer the sun draws keep bound, copied: 24 / 32 bits; the G-buffer's depth channel
// is too coarse far away for Bend's thickness test, whole areas came out shadowed in blocks (ATN debug4); it only without
// one) into a single-channel texture (sss_depth; with the game's MSAA sample 0), the dispatch list for its camera and sun
// (sss_setup, on the GPU: the constants stay there), then Bend's dispatches (sss_bend, indirect) into the occlusion mask
// (Resolution below Full: over a centre pick of the render pixels, sss_downsample, brought up to them by Toru's joint
// bilateral upsample, sss_upsample; with Softness smoothed along surfaces by sss_blur into a second one); every patched
// sun draw of the main view then reads it at t49. Everything the compute binds is put back after. D3D11. Debug View
// (ATN: grass at the screen's border gets none): after the tone mapper, the occlusion as the picture (sss_debug).
namespace twattila::screen_space_shadows {

using Microsoft::WRL::ComPtr;

struct Settings {
  bool enabled = false;
  float samples = 240.f;     // per pixel: the shadow's length in pixels
  float thickness = 0.005f;  // Bend's SurfaceThickness
  float contrast = 4.f;          // Bend's ShadowContrast
  float edge_threshold = 0.02f;  // Bend's BilinearThreshold
  float hard_samples = 4.f;      // Bend's HARD_SHADOW_SAMPLES (a multiple of 4)
  float fade_samples = 8.f;      // Bend's FADE_OUT_SAMPLES (a multiple of 4)
  bool ignore_edges = false;     // Bend's IgnoreEdgePixels
  bool precision_offset = false;  // Bend's UsePrecisionOffset
  bool sample_along_ray = false;  // Bend's BilinearSamplingOffsetMode
  float softness = 0.f;          // sss_blur's tap spacing in pixels, 0 off
  int debug_view = 0;            // 0 off, 1 the occlusion, 2 with the screen edge's limit (sss_debug)
  bool mirror_edges = false;     // past the left, right and bottom edges: the depth mirrored (ours, not Bend's)
  float foliage_light = 0.f;     // the sun's share through the shadows grass and leaves cast (InstallFoliage)
  // The extended march (sss_bend_extended), each off by default: each occluder as thick as it is wide, `thickness` the
  // least; shadows softer away from their casters by a sun's disk of this many degrees (sss_soft); the sun's share through
  // banners, flags, tents and sails (InstallThin) and, with it, their colour (Coloured Shadows, t50); torch and fire
  // shadows for this many lights within `light_range` metres of the camera, 0 any (screen_space_lights.hpp), and with
  // `lights_every` a short one for every other light (torch_march.hlsli).
  bool auto_thickness = false;
  float sun_disk = 0.f;
  float thin_light = 0.f;
  bool coloured = false;
  bool lights_every = false;
  uint32_t lights = 0;
  float light_range = 0.f;
  // Resolution (Experimental): the sun's march over this share of the render pixels across and down (1 Full; 0.75, 0.5,
  // 0.25: a centre pick of them, brought up to the render pixels after). The torches' march stays at Full.
  float resolution = 1.f;
  // Precise Shadows (R-621): Bend's march with its positions `precise` (the *_precise forms: the GPU's rounding by the
  // spec's rule; +0.23 ms on average at 4K, R621-G6). Off: the same march as before R-621 (ATN 12-04: the default).
  bool precise = false;
};

// Precise Shadows' row is shown where the host embeds the *_precise forms (Attila's; the other hosts: off until
// ported).
#if __has_include(<embed/sss_bend_precise.h>)
constexpr bool PRECISE_FORMS = true;
#else
constexpr bool PRECISE_FORMS = false;
#endif

// Softer Away from the Caster's pass: Fernando 2005's percentage-closer soft shadows in its whole form where the host
// embeds it (sss_soft_pcss, Attila's: in the light's space, so it reads the camera at b0 and the sun at b1 as sss_setup);
// the other hosts' sss_soft, as it was until their ports.
#if __has_include(<embed/sss_soft_pcss.h>)
constexpr std::span<const std::uint8_t> SOFT_SHADER = __sss_soft_pcss;
constexpr bool SOFT_READS_SUN = true;
#else
constexpr std::span<const std::uint8_t> SOFT_SHADER = __sss_soft;
constexpr bool SOFT_READS_SUN = false;
#endif

// A vertex shader whose main-view G-buffer draws are banners, flags, tents or sails (InstallThin; `row`: only while it is on).
struct ThinShader {
  uint32_t hash = 0;
  const float* row = nullptr;
};

// Light Through Banners' rows are shown where InstallThin knows the game's banners.
static bool thin_installed = false;
// Resolution's row is shown where this module marches (Install): not on the other games' hosts of Bend's march.
static bool installed = false;
// Light Through Foliage where the G-buffer marks foliage: the bit of its channel 3's alpha byte (the sun draws'
// gbuffer_slot + 2; Warhammer III's 128, which its own contact shadows let the sun through), 0: none (Attila's
// InstallFoliage instead).
static uint32_t foliage_material_bit = 0;
// Coloured Shadows: the register of the sun shaders' lighting_VS_PS holding the sun's colour, which the filter at t50
// multiplies (Attila's, Thrones', Rome II's and Warhammer III's c1; Pharaoh's c3, its c1 the sun's direction). Set before
// the game makes its sun shaders.
static uint32_t sun_colour_register = 1;
// The visibility at t49 may be above 1 at the deferred sun draws (Attila 64: rt_scene::Occlusion's share of the sun out of the torches'
// memory): their patched shadow is not cut at 1 (Patch's `above_one`). Set before the game makes its sun shaders.
static bool share_above_one = false;
// t50's alpha may name a pixel's share of cloth at the standard sun draws (light_bounce::SunDraw::standard; Attila 64: dlaa_bridge.h
// RT_SCENE_SUN_SHEETS): they light both sides of it (Patch's `through_sheets`). Set before the game makes its sun shaders.
static bool split_sheets = false;

// One read of the sun's colour under a rule of its own (Patch's `reads`): its power k (0 to 2) and floor f, the read x
// (f + (1 - f) v)^k at the visibility v = 1 - t49. {1, 0}: the whole light once; {0, 0}: light without the shadow, still
// through t50's filter; {0, 1}: no light, the game's own operand. A pair, spelled out in Patch's signature: the tests take
// Patch's text alone.
using SunRead = std::pair<uint8_t, float>;

namespace internal {

constexpr UINT MASK_SLOT = 49;      // the patched sun shaders' occlusion
constexpr UINT TINT_SLOT = 50;      // their sun colour's filter (Coloured Shadows: 1 - the colour; unbound reads 0, none)
constexpr UINT AMBIENT_SLOT = 51;   // their diffuse ambient's share taken away (texel 0's x; unbound reads 0: the game's)

// Another occlusion of the sun's light (Attila's ray-traced sun shadows: rt_scene::Occlusion): given the screen-space
// shadow's mask this frame (null: off) and whether the main-view draw is a high-definition one (light_bounce::SunDraw), the occlusion
// to bind instead (the darker of both), or null (the mask alone).
using ExtraOcclusion = ID3D11ShaderResourceView* (*)(ID3D11DeviceContext*, ID3D11ShaderResourceView*, bool high_definition);
static ExtraOcclusion extra_occlusion = nullptr;
// The smoke's dimming over all that (Attila: smoke_map::Occlusion): given the occlusion so far (null: none), the draw and
// its G-buffer depth, the occlusion to bind instead, or null (no smoke).
using SmokeOcclusion = ID3D11ShaderResourceView* (*)(ID3D11DeviceContext*, ID3D11ShaderResourceView*, const light_bounce::SunDraw&, ID3D11ShaderResourceView*);
static SmokeOcclusion smoke_occlusion = nullptr;
constexpr UINT DISPATCH_COUNT = 8;  // Bend's most

// sss.hlsli's sss_settings.
struct ShaderSettings {
  float width = 0.f;
  float height = 0.f;
  float inverse_width = 0.f;
  float inverse_height = 0.f;
  float thickness = 0.f;
  float samples = 0.f;
  float contrast = 0.f;
  float edge_threshold = 0.f;
  float hard_samples = 0.f;
  float fade_samples = 0.f;
  float ignore_edges = 0.f;
  float precision_offset = 0.f;
  float sample_along_ray = 0.f;
  float softness = 0.f;
  float debug_view = 0.f;
  float mirror_edges = 0.f;
  float sun_direction = 0.f;  // its first float in the sun draw's lighting_VS_PS
  float render_width = 0.f;   // the 3D image's (DLSS: the top-left corner of the depth)
  float render_height = 0.f;
  float foliage_light = 0.f;  // sss_depth, sss_bend
  float foliage_bit = 0.f;    // sss_depth (foliage_material_bit; 0 with the game's MSAA)
  float debug_upscaled = 0.f;  // sss_debug: OnTonemapDrawn's
  std::array<float, 2> padding = {};
};

// sss.hlsli's sss_extended.
struct ExtendedSettings {
  float auto_thickness = 0.f;
  float sun_tangent = 0.f;
  float thin_light = 0.f;
  float coloured = 0.f;
  float albedo_power = 1.f;
  float soft_radius = 0.f;
  uint32_t lights_wanted = 0;  // screen_space_lights.hpp's
  uint32_t light_draws = 0;
  float light_range = 0.f;
  // sss_lights_reach's (R-817 L1, Attila; screen_space_lights.hpp): 1 where the cull spheres may cut the light march,
  // 0 every R_j +inf; 1 every R_j at least the session's largest reach (Q3 (a)). The other hosts' shaders never read
  // them.
  uint32_t light_cull = 0;
  uint32_t light_reach_floor = 0;
  float units_per_metre = 1.f;  // the lights' places' (sss_lights)
};
static_assert(sizeof(ExtendedSettings) == 48);  // the size and the other hosts' layout kept

// The penumbra's most at 2160 render lines (Softer Away from the Caster; render pixels, by the render's height).
constexpr float SOFT_RADIUS_2160 = 32.f;

// Test only (test/tw_screen_space_shadows case 11's controls; the add-on keeps the defaults): which of Compute's
// sss_bend settings below 100% render scale take the render share. With samples_by_share the test swaps in the sss_bend
// before O-SS5 (one sample a render pixel); all three that and thickness_by_share: the form before O-SS5 (control C).
struct ScaleControl {
  bool samples_by_share = false;
  bool thickness_by_share = false;
  bool edge_threshold_by_share = true;
};
static ScaleControl scale_control;
// Test only (test/tw_screen_space_shadows: its cases put their passes in the forms' slots and test them at every Length;
// --block-skip-gpu turns it back on; the add-on keeps true): BendShader's block-skip twins below each form's Length.
static bool use_skip_twins = true;
// Test only (test/tw_screen_space_shadows --block-skip-gpu / --block-skip-picks: the two sides' picks compared row by
// row; the add-on keeps null): every shader BendShader returns, in order.
static std::vector<ID3D11ComputeShader*>* pick_log = nullptr;

// A shadowed sun light shader with the screen-space shadow, its shadow x (1 - t49 at the pixel), rT = 1 - t49 from
//   ftou rT.xy, vP.xyxx / mov rT.zw, l(0) / ld rT.x, rT.xyzw, t49.xyzw / mad rT.x, rT.x, l(-1), l(1)
// first, with rT one more temp and t49 declared (texture2d, float):
// - Attila, Thrones, Rome II: after its shadow's last step right before div r0.xy, r0.xyxx, r0.wwww (mov_sat rN.c,
//   rN.c; Rome II: min rN.c, rN.c, rM.c, its cascades joined; the one such pair in each shader):
//   mul_sat rN.c, rN.c, rT.xxxx.
// - Else (Troy, Pharaoh, Warhammer: their shadow ends differently in each shader): after each shadow map comparison
//   (sample_c, sample_c_lz, gather4_c, gather4_po_c) mul rX.mask, rX.xyzw, rT.xxxx: the shadow is their filtered
//   average, so it is scaled the same.
// - Warhammer's and Warhammer II's software, hardware pcf and gather 4.1 builds (no comparison: sample_l and their own
//   `lt receiver, stored`, the sample itself as the lit share, or gather4 and their own test): after the first
//   mov_sat rN.c, rN.c past the last read of the atlas (g_tShadowBuffer, g_tHardShadowBuffer_SM41; where both cascades
//   and their fades end, outside every branch in each such build), mul_sat rN.c, rN.c, rT.xxxx as Attila's.
// - With lighting_VS_PS (the RDEF's slot for it; its sun colour at c`colour_register`, Attila's and the others' c1,
//   Pharaoh's c3): every read of that register (`end_site`: but the fog's) from rC (one more temp), the colour x the
//   filter at t50 (Coloured Shadows: light through cloth and sails), before rT's ld: ld rC.xyzw, rT.xyzw, t50.xyzw /
//   mad rC.xyz, rC.xyzx, l(-1), l(1) / mul rC.xyz, rC.xyzx, cbL[colour_register].xyzx. None when one reads it relatively
//   or its w.
// - Else (Warhammer III's shadow mask): rT first, and after each read of the texture named t_shadow (ld / sample) the
//   same mul.
// - A forward pass reading the sun's shadow map (`forward`: Attila's under Ray-Traced Shadows Only) as Troy's.
//   `declare_position` (Warhammer's forward-lit units: SV_Position in the signature, undeclared or only its w): its xy
//   declared first (dcl_input_ps_siv linear noperspective, the input signature's register), so rT reads t49 at the pixel.
// - `end_site` (Attila's forward passes, G1 S2; d_g1_forward_shadow_1218.md): at the shadow's end in every shadow build,
//   past the lit arms (outside a split's bounds or count) and the far fade, as the deferred sun draws are: the atlas also
//   named g_tShadowBuffer_SM50 (gather 5) and sHardShadowBuffer (SM 3 / 4.0), every instruction with it as an operand a
//   read (the comparisons too), the site the first mov_sat after its last read that writes exactly one component from
//   itself (the component its source selects for it: of `mov_sat r3.zw, r3.yyyw` w), scaled on that component alone:
//   mul_sat rN.c, rN.c, rT.xxxx. No such site: each comparison, as without it. The sunlit fog's colour (an instruction
//   with fog_VS_PS's element 0, the volume fog's) keeps the sun's own colour: the filter is the surface's [OURS: the game
//   mixes both reads in one shader and marks the fog's by nothing else].
// - `shadowless` (light_bounce::SunDraw::shadowless: the game's shadows-off sun builds, no shadow of their own): no site,
//   the sun colour's rC x rT after rT's mad, mul rC.xyz, rC.xyzx, rT.xxxx, as the shadowed twins (each entry's hardware
//   fetch4 build) take their shadow once on the sun's sum (slm 95A706E4 L430). `lobe_reads` (SunDraw::
//   shadowless_lobe_reads, the skinlm builds' translucency lobe): its first reads of the sun colour from rC2 = rC x rT
//   (one more temp, mul rC2.xyz, rC.xyzx, rT.xxxx), as the skin twins shadow the lobe twice (DF104626 L292 and L353:
//   lobe x s^2 + (SSS + 2 rim) x s). A `lobe_reads` row with a shadow of its own: empty. With `end_site` a shader with a
//   shadow of its own too: that one stays as the game has it and the whole of the sun's light takes t49 once, as NVIDIA's
//   visibility does (RTXPT PathTracerNEE.hlsli, Remix integrator_direct.slangh); without `forward` SunDraw::whole_light.
// - `reads` (with `end_site` and `shadowless` alone; without `forward` SunDraw::shadowless_reads): a rule (SunRead) for each read
//   of the sun's colour in code order, the fog's counted too (its rule unused). In rC x rT's place each distinct one with a power gets a temp after rC,
//   mad rT.y, rT.x, l(1 - f), l(f) (a floor) / mul rT.y, factor, factor (power 2) / mul rK.xyz, rC.xyzx, factor, and its
//   reads that temp; {0, 0} reads rC, the sun's colour through t50's filter without the shadow; {0, 1} keeps the game's
//   operand, as the fog's read. Another number of reads than the shader has: empty. None given: every read from rC x rT.
//   Without `forward`: each add_sat rN.c, rM.c, cbL[29].x (Warhammer III's environment light: its shadow with N.L, plus
//   g_environment_specular_shadow_ratio) reads min(rM.c, rT), as the shadowed twin (18A84893) has its shadow there.
// - `on_clouds` (with `shadowless` alone; SunDraw::shadowless_clouds): the clouds' shadow (t_cloud_shadow) x rT after its last step
//   (the first min rN.c, rN.c, l(1) past its read), as the shadowed twins have t_shadow x rT there, and the sun colour from rC
//   alone. No such step: empty.
// - `above_one` (not `forward`, without `end_site`): the scale after the shadow's last step without its saturate. The step before it
//   has one, so with rT in 0..1 the number is the same; rT above 1 goes through whole, as the other sites have it.
// - `through_sheets` (Attila's standard sun shaders): t50's alpha is the share s of the matte light that cloth lets through, so the
//   sun's cosine c in that light becomes (1 - s) max(c, 0) + s max(-c, 0), the share of the side the sun stands on x that side's
//   cosine; the shine keeps the front's. [NV: RTXPT 303b408 BxDF.hlsli:845-846, :216-221; nvpro vk_gltf_renderer ec55fd4
//   gltf_raster.slang:463-490, where the rasterizer lights a thin surface so too.] [OURS OP-587: the share comes in that alpha, into the
//   game's own shader; theirs light the surface themselves.] After
//     dp3 rB.b, normal, -cbL[0].yzwy / max rA.a, rB.b, l(0) / lt .., l(0), rB.b
//   (after its max) max rT.y, -rB.b, l(0) / mad rT.z, -rC.w, rA.a, rA.a / mad rT.y, rT.y, rC.w, rT.z, and the one mul rX.xyz, rA.aaaa,
//   rX.xyzx before the sun's colour reads rT.yyyy. Once a shader; else empty. After rT's mad lt rT.y, rC.w, l(0.5) / and rC.w, rC.w, rT.y:
//   an alpha of 1 is an older helper's behind NRD, no share. s = 0: the game's bits.
// Empty: not such a shader.
inline std::vector<uint8_t> Patch(std::span<const uint8_t> code, bool forward = false, uint32_t colour_register = 1,
                                  bool declare_position = false, bool end_site = false, bool shadowless = false,
                                  uint32_t lobe_reads = 0, std::span<const std::pair<uint8_t, float>> reads = {},
                                  bool on_clouds = false, bool above_one = false, bool through_sheets = false) {
  using dxbc::OP_CUSTOMDATA;
  using dxbc::OP_DCL_GLOBAL_FLAGS;
  using dxbc::OP_DCL_TEMPS;
  using dxbc::OP_DIV;
  constexpr uint32_t OP_ADD = 0, OP_AND = 1, OP_DP3 = 16, OP_FTOU = 28, OP_LD = 45, OP_LT = 49, OP_MAD = 50, OP_MIN = 51, OP_MAX = 52, OP_MOV = 54,
                     OP_MUL = 56, OP_SAMPLE = 69, OP_SAMPLE_C = 70,
                     OP_SAMPLE_C_LZ = 71, OP_SAMPLE_L = 72, OP_GATHER4 = 109, OP_GATHER4_C = 126, OP_GATHER4_PO_C = 128;
  constexpr uint32_t OP_DCL_RESOURCE = 88, OP_DCL_INPUT = 95, OP_DCL_INPUT_PS_SIV = 100;
  constexpr uint32_t CUSTOMDATA_IMMEDIATE_CONSTANT_BUFFER = 3;
  constexpr uint32_t ENVIRONMENT_SHADOW_REGISTER = 29;  // Warhammer III's lighting_VS_PS: g_environment_specular_shadow_ratio
  constexpr uint32_t SATURATE = 1u << 13;
  constexpr uint32_t MINUS_ONE = 0xBF800000, HALF = 0x3F000000, ONE = 0x3F800000;
  constexpr uint32_t EXTENDED = 1u << 31;
  constexpr uint32_t NAME_POSITION = 1;
  constexpr uint32_t TYPE_TEMP = 0, TYPE_INPUT = 1, TYPE_IMMEDIATE = 4, TYPE_RESOURCE = 7, TYPE_CONSTANT_BUFFER = 8;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};

  // The shadow mask's slot: the RDEF chunk's texture (shader input type 2) named t_shadow (32-byte bindings, SM 5.0);
  // the sun's shadow atlas (g_tShadowBuffer, g_tHardShadowBuffer_SM41); the lighting constants' (type 0, lighting_VS_PS).
  uint32_t mask_slot = UINT32_MAX;
  uint32_t atlas_slot = UINT32_MAX;
  uint32_t cloud_slot = UINT32_MAX;  // the clouds' shadow, `on_clouds` only
  uint32_t lighting_slot = UINT32_MAX;
  uint32_t fog_slot = UINT32_MAX;  // fog_VS_PS's (its element 0 the volume fog's colour): `end_site` only
  uint32_t signature_position = UINT32_MAX;  // SV_Position's input register (the ISGN chunk's 24-byte elements)
  for (const uint32_t offset : program.offsets) {
    const auto read = [&](size_t at) {
      uint32_t value = 0;
      if (at + 4 <= code.size()) std::memcpy(&value, code.data() + at, 4);
      return value;
    };
    if (declare_position && std::memcmp(code.data() + offset, "ISGN", 4) == 0) {
      const size_t data = offset + 8;
      for (uint32_t index = 0; index < read(data); ++index) {
        const size_t element = data + 8 + (24 * size_t{index});
        if (read(element + 8) == NAME_POSITION) {
          signature_position = read(element + 16);
        }
      }
    }
    if (std::memcmp(code.data() + offset, "RDEF", 4) != 0) continue;
    const size_t data = offset + 8;
    const uint32_t bindings = read(data + 8);
    const size_t binding_at = data + read(data + 12);
    for (uint32_t index = 0; index < bindings && binding_at + 32 * (index + 1) <= code.size(); ++index) {
      const size_t binding = binding_at + 32 * size_t{index};
      const size_t name = data + read(binding);
      // Its name, with the NUL.
      const auto named = [&](std::string_view text) {
        return name + text.size() + 1 <= code.size() && std::memcmp(code.data() + name, text.data(), text.size() + 1) == 0;
      };
      if (read(binding + 4) == 2 && named("t_shadow")) {
        mask_slot = read(binding + 20);
      }
      if (on_clouds && read(binding + 4) == 2 && named("t_cloud_shadow")) {
        cloud_slot = read(binding + 20);
      }
      if (read(binding + 4) == 2
          && (named("g_tShadowBuffer") || named("g_tHardShadowBuffer_SM41")
              || (end_site && (named("g_tShadowBuffer_SM50") || named("sHardShadowBuffer"))))) {
        atlas_slot = read(binding + 20);
      }
      if (read(binding + 4) == 0 && named("lighting_VS_PS")) {
        lighting_slot = read(binding + 20);
      }
      if (end_site && read(binding + 4) == 0 && named("fog_VS_PS")) {
        fog_slot = read(binding + 20);
      }
    }
  }

  // The sun colour's reads (c`colour_register` of lighting_VS_PS) from rC, the temp after rT (the first `lobe_reads` of
  // a shadowless build from rC2, the one after it).
  // dcl_temps by the instructions' lengths: an operand or a constant before it may hold a token that reads as one.
  uint32_t colour_temp = UINT32_MAX;
  for (size_t at = 2; at + 1 < tokens.size() && colour_temp == UINT32_MAX;) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) break;
    if ((tokens[at] & 0x7FF) == OP_DCL_TEMPS) {
      colour_temp = tokens[at + 1] + 1;
    }
    at += length;
  }
  const uint32_t lobe = (shadowless ? lobe_reads : 0u);
  uint32_t colour_reads = 0;
  size_t sun_reads = 0;  // every read of the sun's colour so far, the fog's too: `reads`' order
  std::vector<std::pair<uint8_t, float>> factors;  // `reads`' distinct ones with a power, a temp each after rC
  for (const auto& read : reads) {
    if (read.first != 0 && std::ranges::find(factors, read) == factors.end()) {
      factors.push_back(read);
    }
  }
  bool coloured = lighting_slot != UINT32_MAX && colour_temp != UINT32_MAX;
  const auto declaration = [](uint32_t opcode) {
    return (opcode >= OP_DCL_RESOURCE && opcode <= OP_DCL_GLOBAL_FLAGS) || (opcode >= 143 && opcode <= 162) || opcode == OP_CUSTOMDATA;
  };
  std::vector<uint32_t> recoloured(tokens.begin(), tokens.begin() + 2);
  for (size_t at = 2; at < tokens.size() && coloured;) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    size_t operand_at = at + 1;
    if ((tokens[at] & EXTENDED) != 0 && opcode != OP_CUSTOMDATA && length > 1) {
      while (operand_at < at + length && (tokens[operand_at] & EXTENDED) != 0) ++operand_at;
      ++operand_at;
    }
    if (declaration(opcode)) {
      operand_at = at + length;
    }
    const size_t first = recoloured.size();
    recoloured.insert(recoloured.end(), tokens.begin() + static_cast<ptrdiff_t>(at), tokens.begin() + static_cast<ptrdiff_t>(operand_at));
    bool fog_read = false;
    for (size_t scan_at = operand_at; fog_slot != UINT32_MAX && scan_at < at + length;) {
      dxbc::Operand operand;
      const size_t operand_length = dxbc::ParseOperand(tokens, scan_at, at + length, &operand);
      if (operand_length == 0) break;
      fog_read = fog_read || (operand.type == TYPE_CONSTANT_BUFFER && !operand.relative && operand.index[0] == fog_slot && operand.index[1] == 0);
      scan_at += operand_length;
    }
    bool changed = false;
    while (operand_at < at + length) {
      dxbc::Operand operand;
      const size_t operand_length = dxbc::ParseOperand(tokens, operand_at, at + length, &operand);
      if (operand_length == 0) break;
      const bool sun_colour = operand.type == TYPE_CONSTANT_BUFFER && operand.index[0] == lighting_slot && operand.index[1] == colour_register;
      sun_reads += sun_colour ? 1 : 0;
      const bool no_light = sun_colour && sun_reads <= reads.size() && reads[sun_reads - 1] == std::pair(uint8_t{0}, 1.f);
      if (sun_colour && !fog_read && !no_light) {
        const bool reads_w = (operand.mode == 1) ? std::ranges::any_of(std::array{0u, 2u, 4u, 6u}, [&](uint32_t shift) { return ((operand.select >> shift) & 3) == 3; })
                                                 : (operand.mode == 2 && operand.select == 3);
        if (operand.relative || reads_w) {
          coloured = false;
          break;
        }
        // The same selection from rC: a temp, one immediate index; its modifiers (extended tokens) kept.
        const size_t indices_at = operand_at + operand_length - 2;
        recoloured.push_back((tokens[operand_at] & ~((0xFFu << 12) | (3u << 20) | (0x3Fu << 22))) | (TYPE_TEMP << 12) | (1u << 20));
        recoloured.insert(recoloured.end(), tokens.begin() + static_cast<ptrdiff_t>(operand_at + 1),
                          tokens.begin() + static_cast<ptrdiff_t>(indices_at));
        uint32_t from = (colour_reads < lobe) ? colour_temp + 1 : colour_temp;
        if (!reads.empty()) {
          if (sun_reads > reads.size()) return {};
          if (const auto factor = std::ranges::find(factors, reads[sun_reads - 1]); factor != factors.end()) {
            from = colour_temp + 1 + static_cast<uint32_t>(factor - factors.begin());
          }
        }
        recoloured.push_back(from);
        ++colour_reads;
        changed = true;
      } else {
        recoloured.insert(recoloured.end(), tokens.begin() + static_cast<ptrdiff_t>(operand_at),
                          tokens.begin() + static_cast<ptrdiff_t>(operand_at + operand_length));
      }
      operand_at += operand_length;
    }
    recoloured.insert(recoloured.end(), tokens.begin() + static_cast<ptrdiff_t>(operand_at), tokens.begin() + static_cast<ptrdiff_t>(at + length));
    if (changed) {
      recoloured[first] = (recoloured[first] & ~(0x7Fu << 24)) | (static_cast<uint32_t>(recoloured.size() - first) << 24);
    }
    at += length;
  }
  if (coloured && recoloured.size() != tokens.size()) {
    tokens = std::move(recoloured);
    tokens[1] = static_cast<uint32_t>(tokens.size());
  } else {
    coloured = false;
  }

  if (through_sheets) {
    if (!coloured) return {};
    constexpr uint32_t MASK_XYZ = 0b0111, YZWY = 0x79, SWIZZLE_XYZX = 0x24;
    constexpr uint32_t NEGATED = 1u | (1u << 6);  // an operand's extended token
    struct Step {
      size_t at = 0;
      size_t length = 0;
      uint32_t opcode = 0;
      std::array<dxbc::Operand, 4> operands = {};
    };
    std::vector<Step> steps;
    for (size_t at = 2; at < tokens.size();) {
      Step step = {.at = at, .length = dxbc::Length(tokens, at), .opcode = tokens[at] & 0x7FF};
      if (step.length == 0) return {};
      if (!declaration(step.opcode)) {
        size_t next = dxbc::internal::FirstOperand(tokens, at);
        for (size_t index = 0; index < step.operands.size() && next < at + step.length; ++index) {
          const size_t operand_length = dxbc::ParseOperand(tokens, next, at + step.length, std::addressof(step.operands[index]));
          if (operand_length == 0) break;
          next += operand_length;
        }
        steps.push_back(step);
      }
      at += step.length;
    }
    const auto component_of = [](const dxbc::Operand& mask) { return static_cast<uint32_t>(std::countr_zero(mask.select & 0xFu)); };
    const auto one_component = [](const dxbc::Operand& operand) { return operand.type == TYPE_TEMP && operand.mode == 0 && std::has_single_bit(operand.select & 0xFu); };
    // `operand` reads component `component` of temp `index`, that alone.
    const auto reads_one = [](const dxbc::Operand& operand, uint32_t index, uint32_t component) {
      return operand.type == TYPE_TEMP && !operand.modified && operand.index[0] == index
             && ((operand.mode == 2) ? (operand.select & 3u) == component : (operand.mode == 1 && operand.select == component * 0x55u));
    };
    const auto zero = [](const dxbc::Operand& operand) { return operand.type == TYPE_IMMEDIATE && operand.values[0] == 0; };
    const auto toward_sun = [&](const dxbc::Operand& operand) {
      return operand.type == TYPE_CONSTANT_BUFFER && operand.negated && !operand.relative && operand.index[0] == lighting_slot && operand.index[1] == 0
             && operand.mode == 1 && operand.select == YZWY;
    };
    size_t cosine_at = 0;  // the max's step, and the matte light's
    size_t matte_at = 0;
    for (size_t index = 0; index + 2 < steps.size(); ++index) {
      const auto& cosine = steps[index].operands;
      const auto& lit = steps[index + 1].operands;
      if (steps[index].opcode != OP_DP3 || !one_component(cosine[0]) || (!toward_sun(cosine[1]) && !toward_sun(cosine[2]))
          || steps[index + 1].opcode != OP_MAX || !one_component(lit[0]) || !reads_one(lit[1], cosine[0].index[0], component_of(cosine[0])) || !zero(lit[2])
          || steps[index + 2].opcode != OP_LT || !zero(steps[index + 2].operands[1])
          || !reads_one(steps[index + 2].operands[2], cosine[0].index[0], component_of(cosine[0]))) {
        continue;
      }
      if (cosine_at != 0) return {};
      cosine_at = index + 1;
    }
    if (cosine_at == 0) return {};
    const uint32_t lit_temp = steps[cosine_at].operands[0].index[0];
    const uint32_t lit_component = component_of(steps[cosine_at].operands[0]);
    size_t lit_operand = 0;
    for (size_t index = cosine_at + 1; index < steps.size() && matte_at == 0; ++index) {
      const auto& operands = steps[index].operands;
      if (steps[index].opcode == OP_MUL && operands[0].type == TYPE_TEMP && operands[0].mode == 0 && operands[0].select == MASK_XYZ) {
        for (const size_t source : {size_t{1}, size_t{2}}) {
          if (reads_one(operands[source], lit_temp, lit_component)) {
            matte_at = index;
            lit_operand = operands[source].at;
          }
        }
      }
      // Something else in its place before that.
      if (matte_at == 0 && operands[0].type == TYPE_TEMP && operands[0].mode == 0 && operands[0].index[0] == lit_temp && ((operands[0].select >> lit_component) & 1u) != 0) {
        return {};
      }
    }
    if (matte_at == 0) return {};
    const uint32_t matte = steps[matte_at].operands[0].index[0];
    bool sun_coloured = false;
    for (size_t index = matte_at + 1; index < std::min(matte_at + 4, steps.size()) && !sun_coloured; ++index) {
      const auto& operands = steps[index].operands;
      sun_coloured = steps[index].opcode == OP_MUL && operands[0].type == TYPE_TEMP && operands[0].index[0] == matte && operands[0].select == MASK_XYZ
                     && std::ranges::any_of(std::array{operands[1], operands[2]}, [&](const dxbc::Operand& operand) {
                          return operand.type == TYPE_TEMP && operand.index[0] == colour_temp && operand.mode == 1 && operand.select == SWIZZLE_XYZX;
                        });
    }
    if (!sun_coloured) return {};
    const uint32_t shadow_temp = colour_temp - 1;
    const auto destination = [&](uint32_t component) { return 2u | (1u << (4 + component)) | (1u << 20); };
    const auto component = [](uint32_t selected, bool negated = false) {
      return 2u | (2u << 2) | (selected << 4) | (TYPE_TEMP << 12) | (1u << 20) | (negated ? EXTENDED : 0u);
    };
    const uint32_t cosine_temp = steps[cosine_at].operands[1].index[0];
    const uint32_t cosine_component = component_of(steps[cosine_at - 1].operands[0]);
    const std::array<uint32_t, 27> split = {
        OP_MAX | (8u << 24), destination(1), shadow_temp, component(cosine_component, true), NEGATED, cosine_temp, 1u | (TYPE_IMMEDIATE << 12), 0u,
        OP_MAD | (10u << 24), destination(2), shadow_temp, component(3, true), NEGATED, colour_temp, component(lit_component), lit_temp, component(lit_component), lit_temp,
        OP_MAD | (9u << 24), destination(1), shadow_temp, component(1), shadow_temp, component(3), colour_temp, component(2), shadow_temp};
    tokens[lit_operand] = 2u | (1u << 2) | (0x55u << 4) | (TYPE_TEMP << 12) | (1u << 20);
    tokens[lit_operand + 1] = shadow_temp;
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(steps[cosine_at].at + steps[cosine_at].length), split.begin(), split.end());
    tokens[1] = static_cast<uint32_t>(tokens.size());
  }

  if (declare_position) {
    // Before the first input's declaration (dcl_input .. dcl_input_ps_siv: v0 first, as the compiler orders them).
    size_t declared_at = 0;
    size_t first_input = 0;
    for (size_t at = 2; at < tokens.size() && (tokens[at] & 0x7FF) != OP_DCL_TEMPS;) {
      const uint32_t opcode = tokens[at] & 0x7FF;
      const size_t length = dxbc::Length(tokens, at);
      if (length == 0) return {};
      if (opcode == OP_DCL_INPUT_PS_SIV && length == 4 && tokens[at + 3] == NAME_POSITION) {
        declared_at = at;
      }
      if (opcode >= OP_DCL_INPUT && opcode <= OP_DCL_INPUT_PS_SIV && first_input == 0) {
        first_input = at;
      }
      at += length;
    }
    if (declared_at != 0) {
      tokens[declared_at + 1] |= 0b0011u << 4;
    } else if (first_input != 0 && signature_position != UINT32_MAX) {
      const std::array<uint32_t, 4> declaration = {OP_DCL_INPUT_PS_SIV | (4u << 11) | (4u << 24), 2u | (0b0011u << 4) | (TYPE_INPUT << 12) | (1u << 20),
                                                   signature_position, NAME_POSITION};
      tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(first_input), declaration.begin(), declaration.end());
      tokens[1] = static_cast<uint32_t>(tokens.size());
    }
  }

  // The declarations (where the code starts), the shadow's last step, the comparisons and the shadow mask's reads.
  size_t temps_at = 0;
  size_t code_at = 0;
  uint32_t position = UINT32_MAX;
  size_t saturate_at = 0;
  size_t previous_at = 0;
  std::vector<size_t> comparisons;
  std::vector<size_t> mask_reads;
  std::vector<size_t> environment_shadows;  // `reads`, not `forward`: the add_sat with the environment light's shadow ratio
  bool cloud_read = false;
  bool atlas_read = false;
  size_t atlas_saturate_at = 0;  // the first mov_sat rN.c, rN.c after the atlas's last read
  // Its resource operand: t (type 7), one immediate index.
  const auto reads_texture = [&](size_t at, size_t length, uint32_t slot) {
    for (size_t token = at + 1; token + 1 < at + length; ++token) {
      if ((tokens[token] & 0x003FF000) == 0x00107000 && tokens[token + 1] == slot) return true;
    }
    return false;
  };
  // mov_sat rN.c, rN.c / min rN.c, rN.c, ...: a temp's single component (mask) from itself (select-1 or swizzle).
  const auto from_itself = [&](size_t at) {
    const uint32_t dest = tokens[at + 1];
    const uint32_t source = tokens[at + 3];
    return (dest & 0xFF00F) == 0x00002 && ((source & 0xFF00F) == 0x0000A || (source & 0xFF00F) == 0x00006) && tokens[at + 2] == tokens[at + 4];
  };
  // `end_site`'s: the one component of a mov_sat's mask its source selects from itself (SH-6: the source's selected
  // component compared, not only its register), else UINT32_MAX (none, or more than one).
  const auto own_component = [&](size_t at) {
    const uint32_t dest = tokens[at + 1];
    const uint32_t source = tokens[at + 3];
    const uint32_t mode = (source >> 2) & 3u;  // 1 swizzle, 2 select-1
    if ((dest & 0xFF00F) != 0x00002 || (source & 0xFF003) != 0x00002 || (mode != 1 && mode != 2) || tokens[at + 2] != tokens[at + 4]) {
      return UINT32_MAX;
    }
    uint32_t own = UINT32_MAX;
    for (uint32_t component = 0; component < 4; ++component) {
      if (((dest >> (4 + component)) & 1u) == 0) continue;
      if (((mode == 2) ? ((source >> 4) & 3u) : ((source >> (4 + (2 * component))) & 3u)) != component) continue;
      if (own != UINT32_MAX) return UINT32_MAX;
      own = component;
    }
    return own;
  };
  for (size_t at = 2; at < tokens.size();) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    if ((opcode >= OP_DCL_RESOURCE && opcode <= OP_DCL_GLOBAL_FLAGS)
        || (opcode == OP_CUSTOMDATA && (tokens[at] >> 11) == CUSTOMDATA_IMMEDIATE_CONSTANT_BUFFER)) {
      code_at = at + length;
    }
    if (opcode == OP_DCL_TEMPS) temps_at = at;
    if (opcode == OP_DCL_INPUT_PS_SIV && length == 4 && tokens[at + 3] == NAME_POSITION) position = tokens[at + 2];
    if (opcode == OP_SAMPLE_C || opcode == OP_SAMPLE_C_LZ || opcode == OP_GATHER4_C || opcode == OP_GATHER4_PO_C) {
      comparisons.push_back(at);
    }
    const bool sampled = (opcode == OP_LD || opcode == OP_SAMPLE || opcode == OP_SAMPLE_L);
    if (mask_slot != UINT32_MAX && sampled && reads_texture(at, length, mask_slot)) {
      mask_reads.push_back(at);
    }
    if (cloud_slot != UINT32_MAX && sampled && reads_texture(at, length, cloud_slot)) {
      cloud_read = true;
    } else if (cloud_read && opcode == OP_MIN && length == 7 && from_itself(at) && tokens[at + 5] == (1u | (TYPE_IMMEDIATE << 12)) && tokens[at + 6] == ONE) {
      mask_reads.push_back(at);
      cloud_read = false;
      cloud_slot = UINT32_MAX;
    }
    if (!reads.empty() && !forward && opcode == OP_ADD && (tokens[at] & SATURATE) != 0 && length == 8
        && ((tokens[at + 1] >> 12) & 0xFF) == TYPE_TEMP && std::has_single_bit((tokens[at + 1] >> 4) & 0xFu) && ((tokens[at + 3] >> 12) & 0xFF) == TYPE_TEMP
        && ((tokens[at + 5] >> 12) & 0xFF) == TYPE_CONSTANT_BUFFER && tokens[at + 6] == lighting_slot && tokens[at + 7] == ENVIRONMENT_SHADOW_REGISTER) {
      environment_shadows.push_back(at);
    }
    // The atlas also through gather4 (the gather 4.1 builds; not the t_shadow reads); `end_site`: any instruction with it.
    if (atlas_slot != UINT32_MAX && (end_site ? !declaration(opcode) : (sampled || opcode == OP_GATHER4))
        && reads_texture(at, length, atlas_slot)) {
      atlas_read = true;
      atlas_saturate_at = 0;
    } else if (atlas_read && atlas_saturate_at == 0 && opcode == OP_MOV && (tokens[at] & SATURATE) != 0 && length == 5
               && (end_site ? own_component(at) != UINT32_MAX : from_itself(at))) {
      atlas_saturate_at = at;
    }
    if (opcode == OP_DIV && previous_at != 0) {
      const uint32_t previous = tokens[previous_at];
      const uint32_t previous_length = (previous >> 24) & 0x7F;
      const bool mov_sat = ((previous & 0x7FF) == OP_MOV && (previous & SATURATE) != 0 && previous_length == 5);
      const bool joined = ((previous & 0x7FF) == OP_MIN && (previous & SATURATE) == 0 && previous_length == 7
                           && ((tokens[previous_at + 5] >> 12) & 0xFF) == TYPE_TEMP);
      if ((mov_sat || joined) && from_itself(previous_at)) {
        if (saturate_at != 0) return {};
        saturate_at = previous_at;
      }
    }
    previous_at = at;
    at += length;
  }
  // A shader reading t_shadow has its shadow there: a joined pair in it is its ambient occlusion (Warhammer III).
  if (forward || mask_slot != UINT32_MAX) saturate_at = 0;
  // Warhammer's and Warhammer II's software, hardware pcf and gather 4.1 sun builds (no comparison): their shadow ends
  // at the first mov_sat rN.c, rN.c after the atlas's last read.
  if (saturate_at == 0 && comparisons.empty() && mask_slot == UINT32_MAX && !forward) {
    saturate_at = atlas_saturate_at;
  }
  if (end_site) {
    saturate_at = (shadowless ? 0 : atlas_saturate_at);
    if (shadowless) {
      comparisons.clear();
    }
  }
  const std::vector<size_t>& scaled = (comparisons.empty() && !forward) ? mask_reads : comparisons;
  const bool on_colour = shadowless && coloured && saturate_at == 0 && scaled.empty();
  if (temps_at == 0 || position == UINT32_MAX || (saturate_at == 0 && scaled.empty() && !on_colour)
      || (lobe != 0 && !on_colour)) {
    return {};
  }
  if (on_clouds && (mask_reads.empty() || saturate_at != 0)) return {};
  if (!reads.empty() && (!end_site || !on_colour || lobe != 0 || sun_reads != reads.size())) return {};

  // Operands: temp with a write mask, any register with a swizzle, a 1-component immediate.
  const uint32_t temp = tokens[temps_at + 1];
  const auto masked = [](uint32_t index, uint32_t mask) { return std::array<uint32_t, 2>{2u | (mask << 4) | (1u << 20), index}; };
  const auto swizzled = [](uint32_t type, uint32_t index, uint32_t swizzle) {
    return std::array<uint32_t, 2>{2u | (1u << 2) | (swizzle << 4) | (type << 12) | (1u << 20), index};
  };
  constexpr uint32_t XYXX = 0x04, XYZX = 0x24, XYZW = 0xE4, XXXX = 0x00, YYYY = 0x55;
  const auto instruction = [](std::vector<uint32_t>* added, uint32_t opcode,
                              std::initializer_list<std::array<uint32_t, 2>> operands, uint32_t flags = 0) {
    added->push_back(opcode | flags | (static_cast<uint32_t>(1 + 2 * operands.size()) << 24));
    for (const auto& operand : operands) added->insert(added->end(), operand.begin(), operand.end());
  };
  std::vector<uint32_t> load;
  instruction(&load, OP_FTOU, {masked(temp, 0b0011), swizzled(TYPE_INPUT, position, XYXX)});
  load.insert(load.end(), {OP_MOV | (8u << 24), masked(temp, 0b1100)[0], temp, 2u | (TYPE_IMMEDIATE << 12), 0, 0, 0, 0});
  if (coloured) {
    const uint32_t colour = temp + 1;
    instruction(&load, OP_LD, {masked(colour, 0b1111), swizzled(TYPE_TEMP, temp, XYZW), swizzled(TYPE_RESOURCE, TINT_SLOT, XYZW)});
    load.insert(load.end(), {OP_MAD | (15u << 24), masked(colour, 0b0111)[0], colour, swizzled(TYPE_TEMP, colour, XYZX)[0], colour,
                             2u | (TYPE_IMMEDIATE << 12), MINUS_ONE, MINUS_ONE, MINUS_ONE, MINUS_ONE,
                             2u | (TYPE_IMMEDIATE << 12), ONE, ONE, ONE, ONE});
    load.insert(load.end(), {OP_MUL | (8u << 24), masked(colour, 0b0111)[0], colour, swizzled(TYPE_TEMP, colour, XYZX)[0], colour,
                             (swizzled(TYPE_CONSTANT_BUFFER, lighting_slot, XYZX)[0] & ~(3u << 20)) | (2u << 20), lighting_slot, colour_register});
  }
  instruction(&load, OP_LD, {masked(temp, 0b0001), swizzled(TYPE_TEMP, temp, XYZW), swizzled(TYPE_RESOURCE, MASK_SLOT, XYZW)});
  instruction(&load, OP_MAD, {masked(temp, 0b0001), swizzled(TYPE_TEMP, temp, XXXX), {1u | (TYPE_IMMEDIATE << 12), MINUS_ONE},
                              {1u | (TYPE_IMMEDIATE << 12), ONE}});
  if (through_sheets) {
    const std::array<uint32_t, 2> alpha = {2u | (2u << 2) | (3u << 4) | (TYPE_TEMP << 12) | (1u << 20), temp + 1};
    instruction(&load, OP_LT, {masked(temp, 0b0010), alpha, {1u | (TYPE_IMMEDIATE << 12), HALF}});
    instruction(&load, OP_AND, {masked(temp + 1, 0b1000), alpha, swizzled(TYPE_TEMP, temp, YYYY)});
  }
  if (on_colour) {
    const uint32_t colour = temp + 1;
    if (reads.empty()) {
      instruction(&load, OP_MUL, {masked(colour, 0b0111), swizzled(TYPE_TEMP, colour, XYZX), swizzled(TYPE_TEMP, temp, XXXX)});
    }
    uint32_t factor_temp = colour + 1;
    for (const auto& [power, floor] : factors) {
      uint32_t factor = XXXX;  // rT's component with it: x the visibility itself, y anything else
      if (floor != 0.f) {
        instruction(&load, OP_MAD, {masked(temp, 0b0010), swizzled(TYPE_TEMP, temp, factor),
                                    {1u | (TYPE_IMMEDIATE << 12), std::bit_cast<uint32_t>(1.f - floor)}, {1u | (TYPE_IMMEDIATE << 12), std::bit_cast<uint32_t>(floor)}});
        factor = YYYY;
      }
      if (power == 2) {
        instruction(&load, OP_MUL, {masked(temp, 0b0010), swizzled(TYPE_TEMP, temp, factor), swizzled(TYPE_TEMP, temp, factor)});
        factor = YYYY;
      }
      instruction(&load, OP_MUL, {masked(factor_temp, 0b0111), swizzled(TYPE_TEMP, colour, XYZX), swizzled(TYPE_TEMP, temp, factor)});
      ++factor_temp;
    }
    if (lobe != 0) {
      instruction(&load, OP_MUL,
                  {masked(colour + 1, 0b0111), swizzled(TYPE_TEMP, colour, XYZX), swizzled(TYPE_TEMP, temp, XXXX)});
    }
  }
  if (saturate_at != 0) {
    std::vector<uint32_t> scale;
    if (end_site) {
      // That one component alone, its mask and a select-1 source rebuilt (never the site's tokens: of r3.zw w).
      const uint32_t component = own_component(saturate_at);
      const uint32_t shadow = tokens[saturate_at + 2];
      instruction(&scale, OP_MUL,
                  {masked(shadow, 1u << component), {2u | (2u << 2) | (component << 4) | (TYPE_TEMP << 12) | (1u << 20), shadow},
                   swizzled(TYPE_TEMP, temp, XXXX)},
                  SATURATE);
    } else {
      // The shadow is in the destination's component: Rome II's SM3 sun shaders end `min r4.y, r4.z, r4.y`, whose first
      // source is another component, so the scale reads the destination's (as select-1) where the source selects another.
      const uint32_t dest = tokens[saturate_at + 1];
      const uint32_t component = static_cast<uint32_t>(std::countr_zero((dest >> 4) & 0xFu));
      uint32_t source = tokens[saturate_at + 3];
      const uint32_t read = ((source & 0xCu) == 0x8u) ? ((source >> 4) & 3u) : ((source >> (4 + 2 * component)) & 3u);
      if (read != component) {
        source = (source & ~0xFFCu) | (2u << 2) | (component << 4);
      }
      instruction(&scale, OP_MUL, {{dest, tokens[saturate_at + 2]}, {source, tokens[saturate_at + 4]}, swizzled(TYPE_TEMP, temp, XXXX)},
                  (above_one && !forward) ? 0u : SATURATE);
    }
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(saturate_at + ((tokens[saturate_at] >> 24) & 0x7F)), scale.begin(),
                  scale.end());
  } else {
    // From the last one back (the earlier ones keep their place).
    for (auto at = scaled.rbegin(); at != scaled.rend(); ++at) {
      size_t dest_at = *at + 1;
      if ((tokens[*at] & EXTENDED) != 0) {
        while ((tokens[dest_at] & EXTENDED) != 0) ++dest_at;
        ++dest_at;
      }
      // A temp's components (mask), one immediate index.
      const uint32_t dest = tokens[dest_at];
      if ((dest & 0xFFFFF00F) != 0x00100002) return {};
      std::vector<uint32_t> scale;
      instruction(&scale, OP_MUL, {{dest, tokens[dest_at + 1]}, swizzled(TYPE_TEMP, tokens[dest_at + 1], XYZW),
                                   swizzled(TYPE_TEMP, temp, XXXX)});
      tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(*at + ((tokens[*at] >> 24) & 0x7F)), scale.begin(), scale.end());
    }
  }
  for (auto at = environment_shadows.rbegin(); at != environment_shadows.rend(); ++at) {
    // min rN.c, rM.c, rT.x before it, which then reads rN.c.
    const std::array<uint32_t, 2> dest = {tokens[*at + 1], tokens[*at + 2]};
    std::vector<uint32_t> darker;
    instruction(&darker, OP_MIN, {dest, {tokens[*at + 3], tokens[*at + 4]}, swizzled(TYPE_TEMP, temp, XXXX)});
    tokens[*at + 3] = 2u | (2u << 2) | (static_cast<uint32_t>(std::countr_zero((dest[0] >> 4) & 0xFu)) << 4) | (1u << 20);
    tokens[*at + 4] = dest[1];
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(*at), darker.begin(), darker.end());
  }
  // rT (and rC) where the code starts.
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(code_at), load.begin(), load.end());
  // dcl_resource_texture2d (float,float,float,float) t49 (and t50), before dcl_temps (the declarations come first).
  std::vector<uint32_t> declarations;
  for (const UINT slot : {MASK_SLOT, TINT_SLOT}) {
    if (slot == TINT_SLOT && !coloured) continue;
    declarations.insert(declarations.end(), {OP_DCL_RESOURCE | (3u << 11) | (4u << 24), (TYPE_RESOURCE << 12) | (1u << 20), slot, 0x5555});
  }
  tokens[temps_at + 1] += (coloured ? 2 : 1) + (lobe != 0 ? 1 : 0) + static_cast<uint32_t>(factors.size());
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(temps_at), declarations.begin(), declarations.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

#if defined(RENODX_TW_TRACED_GI_FORM)
// What RTXPT's multi-bounce occlusion (DeferredLightingCombine.hlsl:56-66) takes, in the shader's own registers right after
// its ambient cube's last step: the AO it sampled (s_ssao), the diffuse colour (its components as the ambient's are
// multiplied by it) and the metalness.
struct MultiBounceInputs {
  uint32_t ao_temp;
  uint32_t ao_component;
  uint32_t colour_temp;
  uint32_t colour_swizzle;
  uint32_t metalness_temp;
  uint32_t metalness_component;  // 4: none (skin)
};

// `program`'s, for a cube whose last step ends at `site` in rC (`ambient_temp`, `ambient_mask`):
//   sample rO.c, uv, s_ssao / ... / the site / mul rC, rC, rD (the colour) / add rX.x, -rD.w, l(1) / mul rC, rX.xxxx, rC / ...
// with nothing of them written in between and the AO read again after it. `skin` (ps30_skinlm_*, ps41_skinlm_*): right behind the
// site mul rE, rD, rC, the colour as it is (the game squares only the others') and no metalness; the AO behind it is on the sum
// with the sky sheen, which so keeps the plain one, as RTXPT's specular environment does (:87). Nothing: not this form (the skins
// without a shadow sample the AO behind that sum).
inline std::optional<MultiBounceInputs> FindMultiBounceInputs(const std::vector<uint32_t>& tokens, size_t code_at, size_t site,
                                                              uint32_t ao_slot, uint32_t ambient_temp, uint32_t ambient_mask, bool skin) {
  constexpr uint32_t OP_CUSTOMDATA = 53, OP_ADD = 0, OP_MUL = 56, OP_SAMPLE = 69;
  constexpr uint32_t TYPE_TEMP = 0, TYPE_IMMEDIATE = 4, TYPE_RESOURCE = 7;
  constexpr uint32_t EXTENDED = 1u << 31, ONE = 0x3F800000;
  constexpr uint32_t OP_ENDLOOP = 22, OP_ENDSWITCH = 23, OP_LOOP = 48, OP_SWITCH = 76;
  struct Instruction {
    uint32_t opcode = 0;
    size_t count = 0;
    std::array<dxbc::Operand, 8> operands = {};
  };
  const auto read = [&](size_t at, size_t length) {
    Instruction instruction{.opcode = tokens[at] & 0x7FF};
    if (instruction.opcode == OP_CUSTOMDATA) return instruction;
    size_t next = at + 1;
    for (uint32_t token = tokens[at]; (token & EXTENDED) != 0 && next < at + length; ++next) token = tokens[next];
    while (next < at + length && instruction.count < instruction.operands.size()) {
      const size_t operand_length = dxbc::ParseOperand(tokens, next, at + length, &instruction.operands[instruction.count]);
      if (operand_length == 0) break;
      next += operand_length;
      ++instruction.count;
    }
    return instruction;
  };
  // A masked temp is an instruction's destination (its sources are swizzles or one component).
  const auto writes = [](const Instruction& instruction, uint32_t temp, uint32_t mask) {
    return std::any_of(instruction.operands.begin(), instruction.operands.begin() + static_cast<ptrdiff_t>(instruction.count),
                       [&](const dxbc::Operand& operand) {
                         return operand.type == TYPE_TEMP && operand.mode == 0 && operand.index[0] == temp && (operand.select & mask) != 0;
                       });
  };
  // The one component a temp is read with (4: several, or no temp).
  const auto component = [](const dxbc::Operand& operand) {
    if (operand.type != TYPE_TEMP || operand.relative) return 4u;
    if (operand.mode == 2) return operand.select;
    return (operand.mode == 1 && operand.select == (operand.select & 3) * 0x55) ? (operand.select & 3) : 4u;
  };
  const auto opens = [](uint32_t opcode) { return opcode == dxbc::OP_IF || opcode == OP_LOOP || opcode == OP_SWITCH; };
  const auto closes = [](uint32_t opcode) { return opcode == dxbc::OP_ENDIF || opcode == OP_ENDLOOP || opcode == OP_ENDSWITCH; };
  MultiBounceInputs inputs = {};
  bool sampled = false;
  size_t depth = 0;
  for (size_t at = code_at; at < site;) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const Instruction instruction = read(at, length);
    if (opens(instruction.opcode)) ++depth;
    if (closes(instruction.opcode)) --depth;
    if (instruction.opcode == OP_SAMPLE && instruction.count == 4 && instruction.operands[2].type == TYPE_RESOURCE
        && instruction.operands[2].index[0] == ao_slot) {
      const dxbc::Operand& dest = instruction.operands[0];
      if (sampled || depth != 0 || dest.type != TYPE_TEMP) return {};
      // The component that takes the texture's x (Shader Model 4.0 writes all four).
      inputs.ao_temp = dest.index[0];
      inputs.ao_component = 0;
      while (inputs.ao_component < 4
             && (((dest.select >> inputs.ao_component) & 1) == 0 || ((instruction.operands[2].select >> (2 * inputs.ao_component)) & 3) != 0)) {
        ++inputs.ao_component;
      }
      if (inputs.ao_component == 4) return {};
      sampled = true;
    } else if (sampled && writes(instruction, inputs.ao_temp, 1u << inputs.ao_component)) {
      return {};
    }
    at += length;
  }
  if (!sampled || depth != 0) return {};
  bool coloured = false;
  uint32_t dielectric_temp = 0, dielectric_component = 4;  // 1 - metalness
  bool metal = false;
  // The colour and the metalness as the site has them: not written between it and their use.
  std::vector<std::array<uint32_t, 2>> written;
  const auto kept = [&](uint32_t temp, uint32_t mask) {
    return std::ranges::none_of(written, [&](const std::array<uint32_t, 2>& one) { return one[0] == temp && (one[1] & mask) != 0; });
  };
  if (skin) {
    const size_t length = dxbc::Length(tokens, site);
    if (length == 0) return {};
    const Instruction product = read(site, length);
    if (product.opcode != OP_MUL || product.count != 3 || product.operands[0].type != TYPE_TEMP) return {};
    const bool ambient_first = product.operands[1].index[0] == ambient_temp;
    const dxbc::Operand& ambient = product.operands[ambient_first ? 1 : 2];
    const dxbc::Operand& colour = product.operands[ambient_first ? 2 : 1];
    for (const dxbc::Operand* operand : {&ambient, &colour}) {
      if (operand->type != TYPE_TEMP || operand->mode != 1 || operand->relative || operand->modified) return {};
    }
    if (ambient.index[0] != ambient_temp || colour.index[0] == ambient_temp) return {};
    // Which of the colour's components each of the ambient's is multiplied by (the one the ambient lacks: any).
    uint32_t taken = 0;
    for (uint32_t index = 0; index < 4; ++index) {
      if (((product.operands[0].select >> index) & 1) == 0) continue;
      const uint32_t component_of_ambient = (ambient.select >> (2 * index)) & 3;
      if ((taken & (1u << component_of_ambient)) != 0) return {};
      taken |= 1u << component_of_ambient;
      inputs.colour_swizzle |= ((colour.select >> (2 * index)) & 3) << (2 * component_of_ambient);
    }
    if (taken != ambient_mask) return {};
    inputs.colour_temp = colour.index[0];
    inputs.metalness_component = 4;
    metal = true;
  }
  for (size_t at = site; at < tokens.size();) {
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    const Instruction instruction = read(at, length);
    if (metal) {
      // The AO the ambient's sum is multiplied by, before anything else is in its register.
      for (size_t index = 1; index < instruction.count; ++index) {
        if (instruction.operands[index].index[0] == inputs.ao_temp && component(instruction.operands[index]) == inputs.ao_component) return inputs;
      }
    } else if (opens(instruction.opcode) || closes(instruction.opcode)) {
      return {};
    } else if (instruction.opcode == OP_ADD && coloured && instruction.count == 3 && instruction.operands[0].type == TYPE_TEMP
               && std::popcount(instruction.operands[0].select & 0xF) == 1 && instruction.operands[1].negated
               && component(instruction.operands[1]) != 4 && instruction.operands[2].type == TYPE_IMMEDIATE
               && instruction.operands[2].values[0] == ONE) {
      dielectric_temp = instruction.operands[0].index[0];
      dielectric_component = static_cast<uint32_t>(std::countr_zero(instruction.operands[0].select));
      inputs.metalness_temp = instruction.operands[1].index[0];
      inputs.metalness_component = component(instruction.operands[1]);
      if (!kept(inputs.metalness_temp, 1u << inputs.metalness_component)) return {};
    } else if (instruction.opcode == OP_MUL && instruction.count == 3 && writes(instruction, ambient_temp, 0b1111)) {
      if ((instruction.operands[0].select & 0xF) != ambient_mask) return {};
      const bool ambient_first = instruction.operands[1].index[0] == ambient_temp;
      const dxbc::Operand& factor = instruction.operands[ambient_first ? 2 : 1];
      const uint32_t factor_component = component(factor);
      if (factor.type == TYPE_TEMP && factor.mode == 1 && factor_component == 4 && !factor.modified) {
        if (coloured) return {};
        coloured = true;
        inputs.colour_temp = factor.index[0];
        inputs.colour_swizzle = factor.select;
        uint32_t taken = 0;
        for (uint32_t index = 0; index < 4; ++index) {
          if (((ambient_mask >> index) & 1) != 0) taken |= 1u << ((factor.select >> (2 * index)) & 3);
        }
        if (!kept(inputs.colour_temp, taken)) return {};
      } else if (dielectric_component != 4 && factor.index[0] == dielectric_temp && factor_component == dielectric_component) {
        metal = true;
      }
    }
    if (writes(instruction, inputs.ao_temp, 1u << inputs.ao_component)) return {};
    for (size_t index = 0; index < instruction.count; ++index) {
      const dxbc::Operand& operand = instruction.operands[index];
      if (operand.type == TYPE_TEMP && operand.mode == 0) written.push_back({operand.index[0], operand.select & 0xF});
    }
    at += length;
  }
  return {};
}

#endif

// A sun light shader's diffuse ambient (Attila: the ambient cube at the normal, lighting_VS_PS c2-c7, the first of its
// cube reads; the foliage ones read it again at the reflection for a sky sheen, which stays; `final_sites`
// light_bounce::AMBIENT_SECOND_CUBE: the second read, where the sheen's comes first) x (1 - t51's texel 0 x): after its
// cube's last step (the second mad after the movc of c7 / c6)
//   ld rA.x, l(0, 0, 0, 0), t51.xyzw / mad rA.x, rA.x, l(-1), l(1) / mul rC.xyz, rC.xyzx, rA.xxxx
// with rA one more temp and t51 declared (or on the three components that mad writes, read in place: mul rC.yzw,
// rC.yyzw, rA.xxxx). Path-Traced Ambient binds a texel of 1 there (the paths bring the ambient), the game's ambient
// otherwise. `foliage`: the foliage shaders' (their ambient 0.6 or 0.8 of the others', and the sheen).
// Empty: no such cube read.
// `final_sites` above 0 (Warhammer III, its count per shader): the cube is only one way there (spherical harmonics first, its
// probes' Global Illumination over either), and that second mad is inside one of them. Instead where they all end,
//   movc rA.xyzw, rB.s, rC.xyzw, rA.wxyz / mul rA.yzw, ...   (rA.yzw the irradiance; rA.x its AO is divided by, left alone)
// the same three instructions on rA.yzw between those two. Another number of such places: empty.
// `final_sites` light_bounce::AMBIENT_AFTER_HARMONICS (Warhammer II): the spherical harmonics' if on lighting_VS_PS c11.y (its
// first) makes it on both ways (the harmonics faded to the cube outside the playable area, or the cube), and right after its
// endif
//   mul rA.xyz, rB.xyzx, rA.xyzx   (x the diffuse colour)
// the same three instructions on rA.xyz before that mul. Not so: empty. AMBIENT_AFTER_HARMONICS_Z (Warhammer): its if on c11.z,
// the mul on any three components of rA read in place (mul rA.xzw, rB.xxyz, rA.xxzw).
#if defined(RENODX_TW_TRACED_GI_FORM)
// Attila's cube site where FindMultiBounceInputs has its inputs: t51's texel 0 y above 0 (our AO, no traced GI: (0, 1))
// makes the shader's own x AO after it RTXPT's multi-bounce factor, AO / (1 - albedo (1 - AO)) (albedo: colour x (1 -
// metalness)), on the cube alone; its environment specular keeps the plain AO, as there. After the three instructions:
//   lt rA.z, l(0.001), rO.c / and rA.y, rA.y, rA.z / if_nz rA.y
//     add rA.z, -rD.w, l(1) / add rA.w, -rO.c, l(1) / mul rB.xyz, rD.xyzx, rA.zzzz / mad rB.xyz, -rB, rA.wwww, l(1)
//     div rC.xyz, rC, rB
//   endif
// On skin the albedo is the colour itself: the div's rB is mad rB.xyz, -rD, rA.wwww, l(1), without the add and the mul before it.
// An R32_FLOAT texel's y (traced GI's) and no texture's read 0: the three instructions' picture, bit for bit.
#endif
inline std::vector<uint8_t> PatchAmbient(std::span<const uint8_t> code, bool* foliage, uint32_t final_sites = 0) {
  constexpr uint32_t OP_LD = 45, OP_MAD = 50, OP_MOVC = 55, OP_MUL = 56, OP_CUSTOMDATA = 53;
  constexpr uint32_t OP_ENDIF = 21, OP_IF = 31;
  constexpr uint32_t OP_DCL_TEMPS = 104;
  constexpr uint32_t TYPE_TEMP = 0, TYPE_IMMEDIATE = 4, TYPE_RESOURCE = 7, TYPE_CONSTANT_BUFFER = 8;
  constexpr uint32_t EXTENDED = 1u << 31;
  dxbc::Program program = dxbc::Read(code);
  auto& tokens = program.tokens;
  if (tokens.empty()) return {};
  // The foliage shaders' ambient factors (c11.x > 0: 0.004, 360, 0.6, 1).
  constexpr std::array<uint32_t, 4> FOLIAGE_FACTORS = {0x3B83126F, 0x43B40000, 0x3F19999A, 0x3F800000};
  *foliage = std::ranges::search(tokens, FOLIAGE_FACTORS).begin() != tokens.end();
  uint32_t lighting_slot = UINT32_MAX;
#if defined(RENODX_TW_TRACED_GI_FORM)
  uint32_t ao_slot = UINT32_MAX;
#endif
  for (const uint32_t offset : program.offsets) {
    if (std::memcmp(code.data() + offset, "RDEF", 4) != 0) continue;
    const size_t data = offset + 8;
    const auto read = [&](size_t at) {
      uint32_t value = 0;
      if (at + 4 <= code.size()) std::memcpy(&value, code.data() + at, 4);
      return value;
    };
    const uint32_t bindings = read(data + 8);
    const size_t binding_at = data + read(data + 12);
    for (uint32_t index = 0; index < bindings && binding_at + 32 * (index + 1) <= code.size(); ++index) {
      const size_t binding = binding_at + 32 * size_t{index};
      const size_t name = data + read(binding);
      if (read(binding + 4) == 0 && name + 15 <= code.size() && std::memcmp(code.data() + name, "lighting_VS_PS", 15) == 0) {
        lighting_slot = read(binding + 20);
      }
#if defined(RENODX_TW_TRACED_GI_FORM)
      constexpr uint32_t TEXTURE = 2;
      if (read(binding + 4) == TEXTURE && name + 7 <= code.size() && std::memcmp(code.data() + name, "s_ssao", 7) == 0) {
        ao_slot = read(binding + 20);
      }
#endif
    }
  }
  if (lighting_slot == UINT32_MAX) return {};
  const auto masked = [](uint32_t index, uint32_t mask) { return std::array<uint32_t, 2>{2u | (mask << 4) | (1u << 20), index}; };
  const auto swizzled = [](uint32_t type, uint32_t index, uint32_t swizzle) {
    return std::array<uint32_t, 2>{2u | (1u << 2) | (swizzle << 4) | (type << 12) | (1u << 20), index};
  };
  constexpr uint32_t XYZX = 0x24, XYZW = 0xE4, XXXX = 0x00, WXYZ = 0x93;
  size_t temps_at = 0;
  size_t cube_reads = 0;  // the movcs reading c7 / c6 so far
  size_t cube_at = 0;     // the one whose site it is
  size_t mads = 0;        // after it
  // After the cube's last step, or `final_sites` places: where, the ambient's temp, its components and their read.
  struct Site {
    size_t at;
    uint32_t temp;
    uint32_t mask;
    uint32_t swizzle;
  };
  std::vector<Site> sites;
  const bool after_harmonics = final_sites >= light_bounce::AMBIENT_AFTER_HARMONICS_Z;
  const uint32_t harmonics_component = (final_sites == light_bounce::AMBIENT_AFTER_HARMONICS_Z) ? 2u : 1u;
  // Attila's form: one site, after the first or (AMBIENT_SECOND_CUBE) the second cube read.
  const bool cube_site = final_sites == 0 || final_sites == light_bounce::AMBIENT_SECOND_CUBE;
  const size_t site_cube_read = ((final_sites == light_bounce::AMBIENT_SECOND_CUBE) ? 2 : 1);
  size_t harmonics_depth = 0;  // inside the harmonics' if (its nesting)
  bool harmonics_seen = false;
  for (size_t at = 2; at < tokens.size() && (!cube_site || sites.empty());) {
    const uint32_t opcode = tokens[at] & 0x7FF;
    const size_t length = dxbc::Length(tokens, at);
    if (length == 0) return {};
    if (opcode == OP_DCL_TEMPS) temps_at = at;
    if (after_harmonics) {
      const size_t next = at + length;
      if (harmonics_depth == 0 && !harmonics_seen && opcode == OP_IF) {
        dxbc::Operand test;
        if (dxbc::ParseOperand(tokens, at + 1, next, &test) != 0 && test.type == TYPE_CONSTANT_BUFFER && test.mode == 2
            && test.select == harmonics_component && !test.relative && test.index[0] == lighting_slot && test.index[1] == 11) {
          harmonics_depth = 1;
          harmonics_seen = true;
        }
      } else if (harmonics_depth != 0 && opcode == OP_IF) {
        ++harmonics_depth;
      } else if (harmonics_depth != 0 && opcode == OP_ENDIF && --harmonics_depth == 0 && next + 6 < tokens.size()
                 && (tokens[next] & 0x7FF) == OP_MUL && dxbc::Length(tokens, next) == 7) {
        const uint32_t ambient_temp = tokens[next + 2];
        const uint32_t mask = (tokens[next + 1] >> 4) & 0xF;
        const uint32_t swizzle = (tokens[next + 5] >> 4) & 0xFF;
        // Warhammer II: rA.xyz. Warhammer: any three components read in place (rA.xzw, rA.xxzw).
        bool in_place = std::popcount(mask) == 3;
        for (uint32_t component = 0; component < 4; ++component) {
          if (((mask >> component) & 1) != 0 && ((swizzle >> (2 * component)) & 3) != component) in_place = false;
        }
        if (tokens[next + 1] == masked(ambient_temp, mask)[0] && tokens[next + 5] == swizzled(TYPE_TEMP, 0, swizzle)[0]
            && tokens[next + 6] == ambient_temp && (harmonics_component == 2 ? in_place : (mask == 0b0111 && swizzle == XYZX))) {
          sites.push_back({next, ambient_temp, mask, swizzle});
        }
      }
      at = next;
      continue;
    }
    if (!cube_site) {
      const size_t next = at + length;
      if (opcode == OP_MOVC && length == 9 && next + 2 < tokens.size() && (tokens[next] & 0x7FF) == OP_MUL) {
        const uint32_t irradiance = tokens[at + 2];
        if (tokens[at + 1] == masked(irradiance, 0b1111)[0] && tokens[at + 5] == swizzled(TYPE_TEMP, 0, XYZW)[0]
            && tokens[at + 7] == swizzled(TYPE_TEMP, 0, WXYZ)[0] && tokens[at + 8] == irradiance
            && tokens[next + 1] == masked(irradiance, 0b1110)[0] && tokens[next + 2] == irradiance) {
          sites.push_back({next, irradiance, 0b1110, XYZW});
        }
      }
      at += length;
      continue;
    }
    size_t operand_at = at + 1;
    if ((tokens[at] & EXTENDED) != 0 && opcode != OP_CUSTOMDATA) {
      while (operand_at < at + length && (tokens[operand_at] & EXTENDED) != 0) ++operand_at;
      ++operand_at;
    }
    if (opcode == OP_MOVC && cube_at == 0) {
      // movc rX, rY, cbL[7], cbL[6]: its last two operands.
      std::array<dxbc::Operand, 4> operands = {};
      size_t next = operand_at;
      size_t count = 0;
      while (next < at + length && count < operands.size()) {
        const size_t operand_length = dxbc::ParseOperand(tokens, next, at + length, &operands[count]);
        if (operand_length == 0) return {};
        next += operand_length;
        ++count;
      }
      const auto reads = [&](const dxbc::Operand& operand, uint32_t index) {
        return operand.type == TYPE_CONSTANT_BUFFER && !operand.relative && operand.index[0] == lighting_slot && operand.index[1] == index;
      };
      if (count == 4 && reads(operands[2], 7) && reads(operands[3], 6)) {
        ++cube_reads;
        if (cube_reads == site_cube_read) {
          cube_at = at;
        }
      }
    } else if (opcode == OP_MAD && cube_at != 0 && ++mads == 2) {
      dxbc::Operand dest;
      if (dxbc::ParseOperand(tokens, operand_at, at + length, &dest) == 0 || dest.type != TYPE_TEMP || dest.mode != 0 || dest.relative) {
        return {};
      }
      // The cube's colour in rC.xyz (of rC.xyzw too), else in the three components the mad writes (rC.yzw, rC.xzw), read
      // in place in fxc's form (the other component reads the first: rC.yyzw).
      const uint32_t mask = (((dest.select & 0b0111) == 0b0111) ? 0b0111u : (dest.select & 0xFu));
      if (std::popcount(mask) != 3) return {};
      const uint32_t first = static_cast<uint32_t>(std::countr_zero(mask));
      uint32_t swizzle = 0;
      for (uint32_t component = 0; component < 4; ++component) {
        const uint32_t read = ((((mask >> component) & 1u) != 0) ? component : first);
        swizzle |= read << (2 * component);
      }
      sites.push_back({at + length, dest.index[0], mask, swizzle});
    }
    at += length;
  }
  if (temps_at == 0 || sites.size() != ((cube_site || after_harmonics) ? 1u : final_sites)) return {};
  const uint32_t temp = tokens[temps_at + 1];
  constexpr uint32_t MINUS_ONE = 0xBF800000, ONE = 0x3F800000;
  const std::array<uint32_t, 2> taken = masked(temp, 0b0001);
  const std::array<uint32_t, 2> resource = swizzled(TYPE_RESOURCE, AMBIENT_SLOT, XYZW);
  const std::array<uint32_t, 2> share = swizzled(TYPE_TEMP, temp, XXXX);
#if defined(RENODX_TW_TRACED_GI_FORM)
  std::optional<MultiBounceInputs> multi_bounce;
  if (final_sites == 0 && ao_slot != UINT32_MAX) {
    multi_bounce = FindMultiBounceInputs(tokens, temps_at, sites[0].at, ao_slot, sites[0].temp, sites[0].mask, *foliage);
  }
#endif
  // From the last one back (the earlier ones keep their place).
  for (auto site = sites.rbegin(); site != sites.rend(); ++site) {
    const std::array<uint32_t, 2> ambient = masked(site->temp, site->mask);
    const std::array<uint32_t, 2> ambient_read = swizzled(TYPE_TEMP, site->temp, site->swizzle);
    const std::vector<uint32_t> scale = {
        OP_LD | (10u << 24), taken[0], taken[1], 2u | (TYPE_IMMEDIATE << 12), 0, 0, 0, 0, resource[0], resource[1],
        OP_MAD | (9u << 24), taken[0], taken[1], share[0], share[1], 1u | (TYPE_IMMEDIATE << 12), MINUS_ONE, 1u | (TYPE_IMMEDIATE << 12), ONE,
        OP_MUL | (7u << 24), ambient[0], ambient[1], ambient_read[0], ambient_read[1], share[0], share[1],
    };
#if defined(RENODX_TW_TRACED_GI_FORM)
    if (multi_bounce.has_value()) {
      constexpr uint32_t OP_ADD = 0, OP_AND = 1, OP_DIV = 14, OP_LT = 49, NOT_ZERO = 1u << 18, NEGATE = 1u | (1u << 6);
      constexpr uint32_t LEAST_AO = 0x3A83126F;  // 1e-3
      const auto one_of = [](uint32_t index, uint32_t component) {
        return std::array<uint32_t, 2>{2u | (2u << 2) | (component << 4) | (1u << 20), index};
      };
      const auto ao = one_of(multi_bounce->ao_temp, multi_bounce->ao_component);
      const bool metals = multi_bounce->metalness_component != 4;
      const auto colour = swizzled(TYPE_TEMP, multi_bounce->colour_temp, multi_bounce->colour_swizzle);
      const auto y = one_of(temp, 1), z = one_of(temp, 2);
      const auto divisor = masked(temp + 1, site->mask);
      const auto divisor_read = swizzled(TYPE_TEMP, temp + 1, site->swizzle);
      std::vector<uint32_t> factor = {
          OP_LT | (7u << 24), masked(temp, 0b0100)[0], temp, 1u | (TYPE_IMMEDIATE << 12), LEAST_AO, ao[0], ao[1],
          OP_AND | (7u << 24), masked(temp, 0b0010)[0], temp, y[0], y[1], z[0], z[1],
          OP_IF | NOT_ZERO | (3u << 24), y[0], y[1],
      };
      if (metals) {
        const auto metalness = one_of(multi_bounce->metalness_temp, multi_bounce->metalness_component);
        factor.insert(factor.end(), {OP_ADD | (8u << 24), masked(temp, 0b0100)[0], temp, metalness[0] | EXTENDED, NEGATE, metalness[1],
                                     1u | (TYPE_IMMEDIATE << 12), ONE});
      }
      factor.insert(factor.end(), {OP_ADD | (8u << 24), masked(temp, 0b1000)[0], temp, ao[0] | EXTENDED, NEGATE, ao[1], 1u | (TYPE_IMMEDIATE << 12), ONE});
      if (metals) {
        factor.insert(factor.end(), {OP_MUL | (7u << 24), divisor[0], divisor[1], colour[0], colour[1], swizzled(TYPE_TEMP, temp, 0xAA)[0], temp});
      }
      const auto albedo = (metals ? divisor_read : colour);
      factor.insert(factor.end(), {OP_MAD | (10u << 24), divisor[0], divisor[1], albedo[0] | EXTENDED, NEGATE, albedo[1],
                                   swizzled(TYPE_TEMP, temp, 0xFF)[0], temp, 1u | (TYPE_IMMEDIATE << 12), ONE,
                                   OP_DIV | (7u << 24), ambient[0], ambient[1], ambient_read[0], ambient_read[1], divisor_read[0], divisor_read[1],
                                   OP_ENDIF | (1u << 24)});
      tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(site->at), factor.begin(), factor.end());
    }
#endif
    tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(site->at), scale.begin(), scale.end());
#if defined(RENODX_TW_TRACED_GI_FORM)
    if (multi_bounce.has_value()) tokens[site->at + 1] = masked(temp, 0b0011)[0];  // the load's y too
#endif
  }
  // dcl_resource_texture2d (float,float,float,float) t51 before dcl_temps (the declarations come first); one more temp.
  tokens[temps_at + 1] += 1;
#if defined(RENODX_TW_TRACED_GI_FORM)
  if (multi_bounce.has_value()) tokens[temps_at + 1] += 1;
#endif
  constexpr uint32_t OP_DCL_RESOURCE = 88;
  const std::array<uint32_t, 4> declaration = {OP_DCL_RESOURCE | (3u << 11) | (4u << 24), (TYPE_RESOURCE << 12) | (1u << 20), AMBIENT_SLOT, 0x5555};
  tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(temps_at), declaration.begin(), declaration.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  return dxbc::Write(code, program);
}

// Torch and Fire Shadows' (screen_space_lights.hpp; let go when the row is turned off): the camera kept at the sun's draw;
// sss_lights; the light draws' instances copied on the GPU (two: this frame's filling, last frame's read) and their
// records; the pick's dispatch list, light coordinates, indirect arguments and b9's content; the lights' constants (b9),
// the march's (b4, b3); the lit bits (R32_UINT, rt_local_lights.hlsli's t42).
struct LightObjects {
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11ComputeShader> shader;
  std::array<ComPtr<ID3D11Buffer>, 2> instances;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> instances_srv;
  std::array<std::vector<std::array<uint32_t, 4>>, 2> records;
  std::array<UINT, 2> bytes = {};
  size_t current = 0;
  uint64_t frame = UINT64_MAX;  // the frame the current copies are of
  bool marched = false;         // this frame's lit bits made
  ComPtr<ID3D11Buffer> draws;
  ComPtr<ID3D11ShaderResourceView> draws_srv;
  ComPtr<ID3D11Buffer> dispatches;
  ComPtr<ID3D11UnorderedAccessView> dispatches_uav;
  ComPtr<ID3D11ShaderResourceView> dispatches_srv;
  ComPtr<ID3D11Buffer> coordinates;
  ComPtr<ID3D11UnorderedAccessView> coordinates_uav;
  ComPtr<ID3D11ShaderResourceView> coordinates_srv;
  ComPtr<ID3D11Buffer> arguments;
  ComPtr<ID3D11UnorderedAccessView> arguments_uav;
  ComPtr<ID3D11Buffer> list;
  ComPtr<ID3D11UnorderedAccessView> list_uav;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> settings;
  ExtendedSettings uploaded_settings = {};
  ComPtr<ID3D11Buffer> mode;
  ComPtr<ID3D11UnorderedAccessView> mask_uav;
  ComPtr<ID3D11ShaderResourceView> mask_srv;
  // R-817 (Attila's sss_bend_lights* forms, where embedded): by ((precise x 2 + short) x 2 + steps) x 2 + auto, the
  // plain ones with the block skip; their twins without it by precise x 2 + short.
  std::array<ComPtr<ID3D11ComputeShader>, 16> forms;
  std::array<ComPtr<ID3D11ComputeShader>, 4> noskip_forms;
  ComPtr<ID3D11ComputeShader> noreach_shader;  // with the forms: sss_lights_whole below the forms' Length (`shader`: the reach one)
  std::array<bool, 2> complete = {};  // each copy: every light draw's instances in it (none dropped, cut or unreadable)
  bool msaa = false;                  // the sun draw's depth multisampled (Compute's)
  AskAgain again;                     // the shaders and buffers
};

// A texture's views (MakeTexture's).
struct TextureViews {
  ComPtr<ID3D11UnorderedAccessView> uav;
  ComPtr<ID3D11ShaderResourceView> srv;
};

// Resolution below Full: the march's size (all of it rendered) and its textures there, each made when first needed: the
// depth, the banners' depth and the G-buffer's colour (sss_downsample's), the occlusion, the penumbra and the filter
// (sss_upsample's input).
struct LowObjects {
  UINT width = 0;
  UINT height = 0;
  TextureViews depth;
  TextureViews thin;
  TextureViews colour;
  TextureViews occlusion;
  TextureViews penumbra;
  TextureViews tint;
  AskAgain again;  // any of them
};

struct DeviceObjects {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11ComputeShader> depth_copy;
  ComPtr<ID3D11ComputeShader> depth_copy_ms;
  ComPtr<ID3D11ComputeShader> setup;
  ComPtr<ID3D11ComputeShader> bend;
  // Below 100% render scale sss_bend_steps (O-SS5: one sample a screen pixel); 100% the plain sss_bend, Bend's loops
  // (fx8_ G1: the steps' code cost +58% at 100%).
  ComPtr<ID3D11ComputeShader> bend_steps;
  // S1: these and bend_extended's hold 1920 samples in groupshared (16 KB a group: the twin trace, Bend's occupancy is
  // bound by it), the *_short ones 512 (5 KB); BendShader picks.
  ComPtr<ID3D11ComputeShader> bend_short;
  ComPtr<ID3D11ComputeShader> bend_steps_short;
  ComPtr<ID3D11ComputeShader> blur;
  ComPtr<ID3D11ComputeShader> debug;
  ComPtr<ID3D11Buffer> settings;
  ComPtr<ID3D11Buffer> camera;  // the sun draw's in Attila's layout (frame_history::AttilaCamera)
  std::array<ComPtr<ID3D11Buffer>, DISPATCH_COUNT> dispatch_indexes;
  ComPtr<ID3D11Buffer> arguments;
  ComPtr<ID3D11UnorderedAccessView> arguments_uav;
  ComPtr<ID3D11Buffer> parameters;
  ComPtr<ID3D11UnorderedAccessView> parameters_uav;
  ComPtr<ID3D11ShaderResourceView> parameters_srv;
  ComPtr<ID3D11SamplerState> border;
  // The screen's size: the depth copy and the occlusion.
  UINT width = 0;
  UINT height = 0;
  AskAgain again;
  ComPtr<ID3D11UnorderedAccessView> depth_uav;
  ComPtr<ID3D11ShaderResourceView> depth_srv;
  ComPtr<ID3D11UnorderedAccessView> occlusion_uav;
  ComPtr<ID3D11ShaderResourceView> occlusion_srv;
  // The occlusion after Softness (sss_blur).
  ComPtr<ID3D11UnorderedAccessView> soft_uav;
  ComPtr<ID3D11ShaderResourceView> soft_srv;
  // Debug View: the tone mapper's output's size and format, made when first shown.
  ComPtr<ID3D11Texture2D> debug_texture;
  ComPtr<ID3D11UnorderedAccessView> debug_uav;
  // The scene's depth-stencil buffer and the addon's copy of it (its typeless format, readable).
  ComPtr<ID3D11Texture2D> scene_depth;
  ComPtr<ID3D11Texture2D> scene_depth_copy;
  ComPtr<ID3D11ShaderResourceView> scene_depth_srv;
  // The depth buffer before and after the foliage's depth pass (OnFoliageOrder).
  ComPtr<ID3D11Texture2D> before_foliage;
  ComPtr<ID3D11ShaderResourceView> before_foliage_srv;
  ComPtr<ID3D11Texture2D> after_foliage;
  ComPtr<ID3D11ShaderResourceView> after_foliage_srv;
  bool logged_gbuffer_depth = false;
  ShaderSettings uploaded = {};
  // The extended march (sss_bend_extended; by ExtendedVariant: with Auto Thickness, with what Softer Away from the Caster
  // and Coloured Shadows need found, both), Softer Away from the Caster (sss_soft), Light Through Banners' draws again
  // (sss_thin) and their constants (b4).
  std::array<ComPtr<ID3D11ComputeShader>, 4> bend_extended;
  // Theirs below 100% render scale (the *_steps shaders, as bend_steps).
  std::array<ComPtr<ID3D11ComputeShader>, 4> bend_extended_steps;
  std::array<ComPtr<ID3D11ComputeShader>, 4> bend_extended_short;
  std::array<ComPtr<ID3D11ComputeShader>, 4> bend_extended_steps_short;
  // Precise Shadows' forms (Settings::precise) by tier: bend, bend_steps, bend_short, bend_steps_short; the extended
  // arrays' in that order.
  std::array<ComPtr<ID3D11ComputeShader>, 4> precise_plain;
  std::array<std::array<ComPtr<ID3D11ComputeShader>, 4>, 4> precise_extended;
  // The block skip's twins without it (the *_noskip shaders, BendShader's below the skip's Length) by tier (the 1920,
  // the 512) and form (plain, extended, extended_find; the *_steps and Auto Thickness forms have no skip); Precise's.
  std::array<std::array<ComPtr<ID3D11ComputeShader>, 3>, 2> noskip;
  std::array<std::array<ComPtr<ID3D11ComputeShader>, 3>, 2> precise_noskip;
  ComPtr<ID3D11ComputeShader> soft;
  ComPtr<ID3D11PixelShader> thin_pixel_shader;
  ComPtr<ID3D11Buffer> extended_settings;
  ExtendedSettings uploaded_extended = {};
  // The screen's size, made when first needed: each pixel's penumbra radius (R16F) and its colour filter (Coloured
  // Shadows: 1 - the colour, RGBA8, the sun shaders' t50).
  TextureViews penumbra;
  AskAgain penumbra_again;
  TextureViews tint;
  AskAgain tint_again;
  // The banners' depth (their G-buffer draws again, R32F at the depth-stencil buffer's size) and those draws' states: depth
  // test less-equal, no writes, a little nearer than the game's (DepthBias), by the game's rasterizer state.
  ComPtr<ID3D11Texture2D> thin_texture;
  ComPtr<ID3D11RenderTargetView> thin_rtv;
  ComPtr<ID3D11ShaderResourceView> thin_srv;
  ComPtr<ID3D11DepthStencilState> thin_depth_state;
  std::unordered_map<ID3D11RasterizerState*, std::pair<ComPtr<ID3D11RasterizerState>, ComPtr<ID3D11RasterizerState>>> thin_rasterizers;
  bool logged_thin = false;
  LightObjects lights;
  // Resolution below Full: its passes (sss_downsample, sss_upsample), the march's constants at its size (b2, b4; b3 of
  // those passes) and its textures.
  ComPtr<ID3D11ComputeShader> downsample;
  ComPtr<ID3D11ComputeShader> upsample;
  ComPtr<ID3D11Buffer> low_settings;
  ShaderSettings uploaded_low = {};
  ComPtr<ID3D11Buffer> low_extended_settings;
  ExtendedSettings uploaded_low_extended = {};
  LowObjects low;
};

struct Runtime {
  std::shared_mutex mutex;
  // Set by the addon every present.
  Settings settings = {};
  uint64_t frame = 0;
  UINT display_width = 0;
  UINT display_height = 0;
  // The frame the occlusion is this frame's for (UINT64_MAX: none yet).
  uint64_t computed_frame = UINT64_MAX;
  uint64_t debug_frame = UINT64_MAX;  // the Debug View drawn (OnTonemapDrawn)
  // A report into ReShade.log at the next computed frame (each time the shadows are turned on).
  // The frames those copies are of.
  uint64_t before_foliage_frame = UINT64_MAX;
  uint64_t after_foliage_frame = UINT64_MAX;
  // The patched sun shaders by their original hash (kept: the game may create them again), the forward passes' too.
  std::unordered_map<uint32_t, std::vector<uint8_t>> patched;
  // The sun shaders whose diffuse ambient t51 takes away (PatchAmbient), by hash: whether they are foliage ones.
  std::unordered_map<uint32_t, bool> ambient_patched;
  std::unordered_map<uint32_t, uint32_t> ambient_final_sites;  // light_bounce::SunDraw::ambient_final_sites by hash, where set
  bool ambient_not_as_expected = false;
  std::vector<uint32_t> sheet_hashes;  // light_bounce::SunDraw::standard rows, with split_sheets
  bool sheets_not_as_expected = false;
  std::vector<uint32_t> sun_hashes;
  // light_bounce::SunDraw::shadowless rows by hash: their shadowless_lobe_reads.
  std::unordered_map<uint32_t, uint32_t> shadowless_lobe_reads;
  std::vector<uint32_t> forward_hashes;
  std::vector<uint32_t> position_hashes;  // forward_hashes patched with Patch's declare_position (PatchForwardShadows)
  std::vector<uint32_t> cloud_hashes;  // light_bounce::SunDraw::shadowless_clouds rows
  std::vector<uint32_t> end_site_hashes;  // forward_hashes patched with Patch's end_site (PatchForwardShadows)
  // Those patched with Patch's end_site and shadowless: PatchForwardShadows' `whole_light`, light_bounce::SunDraw::whole_light rows.
  std::vector<uint32_t> whole_light_hashes;
  std::unordered_map<uint32_t, std::span<const SunRead>> sun_reads;  // Patch's `reads` by hash (SetForwardSunReads, SunDraw::shadowless_reads)
  std::vector<uint32_t> twin_hashes;  // forward shaders also built with the shadow on the whole light (KeepWholeLight)
  std::unordered_map<uint32_t, std::vector<uint8_t>> whole_light_twins;  // those builds by the game's hash
  DeviceObjects objects;
  uint32_t off_presents = 0;
  // Light Through Banners (InstallThin): the G-buffer colour's gamma for their colour, the frame their depth is of.
  float albedo_power = 1.f;
  uint64_t thin_frame = UINT64_MAX;
  bool thin_cleared = false;  // the banners' depth since the last draw into it (Update)
  uint64_t tint_frame = UINT64_MAX;  // the frame the colour filter is of (Coloured Shadows)
  // The filter the sun draws left at t50 (taken off at the next where it still is, also once let go or made again).
  ComPtr<ID3D11ShaderResourceView> bound_tint;
  // The frame sss_blur or sss_soft softened the occlusion of: the sun draws read soft_srv in it, else occlusion_srv.
  uint64_t soft_frame = UINT64_MAX;
  // The game's camera layout (the sun draws': screen_space_lights.hpp's for the light draws).
  std::span<const frame_history::CameraRun> camera_layout = {};
};

static Runtime runtime;

// The extended march's variant (DeviceObjects::bend_extended) with Auto Thickness (`auto_thickness`) and with what Softer Away
// from the Caster and Coloured Shadows need found (`find`).
inline size_t ExtendedVariant(bool auto_thickness, bool find) { return (auto_thickness ? 1 : 0) + (find ? 2 : 0); }
// Their shaders' embed names (Time Each Pass's marks, the pass dump's uses.tsv).
constexpr std::array<const char*, 4> EXTENDED_NAMES = {"sss_bend_extended", "sss_bend_extended_auto", "sss_bend_extended_find",
                                                       "sss_bend_extended_auto_find"};

// The march's form for `settings`: below 100% render scale the *_steps one. S1 (designs\d3d11_pass_speed.md 7.1,
// exact): the *_short one (512 samples in groupshared) where it holds what the 1920 tier's march reads. Bend's own header
// sizes groupshared by its compile-time SAMPLE_COUNT (one shader a count); ours: two tiers, picked at run time.
struct BendForm {
  bool steps = false;
  bool short_tier = false;
};
inline BendForm PickBendForm(const ShaderSettings& settings) {
  constexpr uint32_t WAVE_SIZE = 64;
  constexpr uint32_t SHORT_SAMPLES = 512;  // the *_short wrappers' SAMPLE_COUNT
  // bend_sss_gpu.hlsli's READ_COUNT x WAVE_SIZE.
  constexpr uint32_t SHORT_SLOTS = ((SHORT_SAMPLES / WAVE_SIZE) + 2) * WAVE_SIZE;
  const auto render_width = static_cast<uint32_t>(settings.render_width);
  const auto full_width = static_cast<uint32_t>(settings.width);
  const bool steps = render_width < full_width;
  // sss_bend's count: rounded up to fours. Without screen steps its reads reach entry count + 63, within the tier.
  const uint32_t count = (static_cast<uint32_t>(settings.samples) + 3) & ~3u;
  bool short_tier = count <= SHORT_SAMPLES;
  if (short_tier && steps) {
    // WriteScreenSpaceShadow's grid (bend_sss_gpu.hlsli, mirrored): the share p / q with the least q in 2..4, else a
    // point a screen pixel; its G points and 3 entries past them. Where the 512 tier's slots hold them, the 1920 tier's
    // hold them too (neither falls back to a point a screen pixel nor cuts samples): the same grid and count.
    uint32_t grid_u = render_width;
    uint32_t grid_v = full_width;
    uint32_t grid_p = 1;
    for (uint32_t q = 4; q >= 2; --q) {
      if ((render_width * q) % full_width == 0) {
        grid_u = 1;
        grid_v = q;
        grid_p = render_width * q / full_width;
      }
    }
    const uint32_t last_base = ((((WAVE_SIZE - 1) * grid_v) + (grid_u / 2)) / grid_u) + grid_p;
    short_tier = last_base + ((count - 1) * grid_p) + 4 <= SHORT_SLOTS;
  }
  return {.steps = steps, .short_tier = short_tier};
}

// The march for the uploaded settings (the sun's Compute; the torch lights' below the light forms' Length or where no light
// forms are embedded; `march`: another march's uploaded constants, Resolution's below Full; null: objects.uploaded): the
// plain sss_bend or (`extended`) sss_bend_extended's `variant`, in PickBendForm's form.
inline ID3D11ComputeShader* BendShader(const DeviceObjects& objects, bool extended, size_t variant, const ShaderSettings* march = nullptr) {
  const auto [steps, short_tier] = PickBendForm(march != nullptr ? *march : objects.uploaded);
  const auto picked = [](ID3D11ComputeShader* shader) {
    if (pick_log != nullptr) {
      pick_log->push_back(shader);
    }
    return shader;
  };
  // The block skip only from the Length where an RTX 5090 at 4K was faster with it in every row of night 12-04's T2
  // (tw_screen_space_shadows --block-skip-gpu: 100% and 58%, box / dense pillars / sun in view, 8 and 32 torches): the
  // extended march with Find (Coloured Shadows, Softer) from 240, plain from 480, the extended one without Find (Light
  // Through Banners alone, the torch light mode's pass) from 960. Below it the twin without the skip: the skip's code
  // costs +0.03 to +0.38 ms where it skips no block. Resolution below Full (its low march: fewer samples, a smaller
  // texture) was not timed: the twin at every Length until it is (--block-skip-gpu's Resolution rows).
  const bool auto_thickness = extended && (variant & 1) != 0;
  if (use_skip_twins && !steps && !auto_thickness) {
    const bool find = extended && (variant & 2) != 0;
    const float skip_length = (find ? 240.f : (extended ? 960.f : 480.f));
    if (runtime.settings.samples < skip_length || runtime.settings.resolution < 1.f) {
      const auto& twins = (runtime.settings.precise ? objects.precise_noskip : objects.noskip);
      return picked(twins[short_tier ? 1 : 0][extended ? (find ? 2 : 1) : 0].Get());
    }
  }
  if (runtime.settings.precise) {
    const size_t tier = (short_tier ? 2 : 0) + (steps ? 1 : 0);
    if (extended) return picked(objects.precise_extended[tier][variant].Get());
    return picked(objects.precise_plain[tier].Get());
  }
  if (extended) {
    const auto& extended_tier = (short_tier ? (steps ? objects.bend_extended_steps_short : objects.bend_extended_short)
                                            : (steps ? objects.bend_extended_steps : objects.bend_extended));
    return picked(extended_tier[variant].Get());
  }
  const auto& plain = (short_tier ? (steps ? objects.bend_steps_short : objects.bend_short)
                                   : (steps ? objects.bend_steps : objects.bend));
  return picked(plain.Get());
}

// A texture of the screen's `width` x `height` the compute writes and the draws read.
inline bool MakeTexture(ID3D11Device* device, UINT width, UINT height, DXGI_FORMAT format, ComPtr<ID3D11UnorderedAccessView>* uav,
                        ComPtr<ID3D11ShaderResourceView>* srv) {
  const D3D11_TEXTURE2D_DESC desc = {
      .Width = width,
      .Height = height,
      .MipLevels = 1,
      .ArraySize = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE,
  };
  ComPtr<ID3D11Texture2D> texture;
  return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
         && SUCCEEDED(device->CreateUnorderedAccessView(texture.Get(), nullptr, uav->GetAddressOf()))
         && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, srv->GetAddressOf()));
}

// The device's objects (the size-bound ones again when the screen's size changes); false: not available.
inline bool Prepare(ID3D11Device* device, UINT width, UINT height) {
  auto& objects = runtime.objects;
  if (objects.device.Get() != device) {
    objects = {};
    objects.device = device;
    const auto compute = [&](const auto& code, ComPtr<ID3D11ComputeShader>* shader) {
      return SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->GetAddressOf()));
    };
    const D3D11_BUFFER_DESC settings_desc = {.ByteWidth = sizeof(ShaderSettings), .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_BUFFER_DESC extended_desc = {.ByteWidth = sizeof(ExtendedSettings), .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_BUFFER_DESC arguments_desc = {
        .ByteWidth = DISPATCH_COUNT * 12,
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
        .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
    };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC arguments_view = {
        .Format = DXGI_FORMAT_R32_TYPELESS,
        .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
        .Buffer = {.FirstElement = 0, .NumElements = DISPATCH_COUNT * 3, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
    };
    const D3D11_BUFFER_DESC parameters_desc = {
        .ByteWidth = (1 + DISPATCH_COUNT) * 16,
        .Usage = D3D11_USAGE_DEFAULT,
        .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE,
        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
        .StructureByteStride = 16,
    };
    // Off screen: the far depth (Bend reads past the edges on purpose).
    const D3D11_SAMPLER_DESC border_desc = {
        .Filter = D3D11_FILTER_MIN_MAG_MIP_POINT,
        .AddressU = D3D11_TEXTURE_ADDRESS_BORDER,
        .AddressV = D3D11_TEXTURE_ADDRESS_BORDER,
        .AddressW = D3D11_TEXTURE_ADDRESS_BORDER,
        .ComparisonFunc = D3D11_COMPARISON_NEVER,
        .BorderColor = {1.f, 1.f, 1.f, 1.f},
        .MaxLOD = D3D11_FLOAT32_MAX,
    };

    bool made = compute(__sss_depth, &objects.depth_copy) && compute(__sss_depth_ms, &objects.depth_copy_ms)
                && compute(__sss_setup, &objects.setup) && compute(__sss_bend, &objects.bend)
                && compute(__sss_blur, &objects.blur) && compute(__sss_debug, &objects.debug)
                && compute(__sss_bend_extended, &objects.bend_extended[0]) && compute(__sss_bend_extended_auto, &objects.bend_extended[1])
                && compute(__sss_bend_extended_find, &objects.bend_extended[2]) && compute(__sss_bend_extended_auto_find, &objects.bend_extended[3])
                && compute(__sss_bend_steps, &objects.bend_steps) && compute(__sss_bend_extended_steps, &objects.bend_extended_steps[0])
                && compute(__sss_bend_extended_auto_steps, &objects.bend_extended_steps[1])
                && compute(__sss_bend_extended_find_steps, &objects.bend_extended_steps[2])
                && compute(__sss_bend_extended_auto_find_steps, &objects.bend_extended_steps[3])
                && compute(SOFT_SHADER, &objects.soft) && compute(__sss_downsample, &objects.downsample) && compute(__sss_upsample, &objects.upsample)
                && SUCCEEDED(device->CreatePixelShader(__sss_thin.data(), __sss_thin.size(), nullptr, objects.thin_pixel_shader.GetAddressOf()))
                && SUCCEEDED(device->CreateBuffer(&settings_desc, nullptr, objects.settings.GetAddressOf()))
                && SUCCEEDED(device->CreateBuffer(&extended_desc, nullptr, objects.extended_settings.GetAddressOf()))
                && SUCCEEDED(device->CreateBuffer(&settings_desc, nullptr, objects.low_settings.GetAddressOf()))
                && SUCCEEDED(device->CreateBuffer(&extended_desc, nullptr, objects.low_extended_settings.GetAddressOf()))
                && SUCCEEDED(device->CreateBuffer(&arguments_desc, nullptr, objects.arguments.GetAddressOf()))
                && SUCCEEDED(device->CreateUnorderedAccessView(objects.arguments.Get(), &arguments_view,
                                                               objects.arguments_uav.GetAddressOf()))
                && SUCCEEDED(device->CreateBuffer(&parameters_desc, nullptr, objects.parameters.GetAddressOf()))
                && SUCCEEDED(device->CreateUnorderedAccessView(objects.parameters.Get(), nullptr,
                                                               objects.parameters_uav.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(objects.parameters.Get(), nullptr,
                                                              objects.parameters_srv.GetAddressOf()))
                && SUCCEEDED(device->CreateSamplerState(&border_desc, objects.border.GetAddressOf()));
#if __has_include(<embed/sss_bend_short.h>)
    made = made && compute(__sss_bend_short, &objects.bend_short)
           && compute(__sss_bend_steps_short, &objects.bend_steps_short)
           && compute(__sss_bend_extended_short, &objects.bend_extended_short[0])
           && compute(__sss_bend_extended_auto_short, &objects.bend_extended_short[1])
           && compute(__sss_bend_extended_find_short, &objects.bend_extended_short[2])
           && compute(__sss_bend_extended_auto_find_short, &objects.bend_extended_short[3])
           && compute(__sss_bend_extended_steps_short, &objects.bend_extended_steps_short[0])
           && compute(__sss_bend_extended_auto_steps_short, &objects.bend_extended_steps_short[1])
           && compute(__sss_bend_extended_find_steps_short, &objects.bend_extended_steps_short[2])
           && compute(__sss_bend_extended_auto_find_steps_short, &objects.bend_extended_steps_short[3]);
#else
    // A host without the *_short shaders (the other folders until S1's port): both tiers its 1920-sample ones (exact,
    // the base's speed).
    objects.bend_short = objects.bend;
    objects.bend_steps_short = objects.bend_steps;
    objects.bend_extended_short = objects.bend_extended;
    objects.bend_extended_steps_short = objects.bend_extended_steps;
#endif
#if __has_include(<embed/sss_bend_precise.h>)
    made = made && compute(__sss_bend_precise, &objects.precise_plain[0]) && compute(__sss_bend_steps_precise, &objects.precise_plain[1])
           && compute(__sss_bend_short_precise, &objects.precise_plain[2])
           && compute(__sss_bend_steps_short_precise, &objects.precise_plain[3])
           && compute(__sss_bend_extended_precise, &objects.precise_extended[0][0])
           && compute(__sss_bend_extended_auto_precise, &objects.precise_extended[0][1])
           && compute(__sss_bend_extended_find_precise, &objects.precise_extended[0][2])
           && compute(__sss_bend_extended_auto_find_precise, &objects.precise_extended[0][3])
           && compute(__sss_bend_extended_steps_precise, &objects.precise_extended[1][0])
           && compute(__sss_bend_extended_auto_steps_precise, &objects.precise_extended[1][1])
           && compute(__sss_bend_extended_find_steps_precise, &objects.precise_extended[1][2])
           && compute(__sss_bend_extended_auto_find_steps_precise, &objects.precise_extended[1][3])
           && compute(__sss_bend_extended_short_precise, &objects.precise_extended[2][0])
           && compute(__sss_bend_extended_auto_short_precise, &objects.precise_extended[2][1])
           && compute(__sss_bend_extended_find_short_precise, &objects.precise_extended[2][2])
           && compute(__sss_bend_extended_auto_find_short_precise, &objects.precise_extended[2][3])
           && compute(__sss_bend_extended_steps_short_precise, &objects.precise_extended[3][0])
           && compute(__sss_bend_extended_auto_steps_short_precise, &objects.precise_extended[3][1])
           && compute(__sss_bend_extended_find_steps_short_precise, &objects.precise_extended[3][2])
           && compute(__sss_bend_extended_auto_find_steps_short_precise, &objects.precise_extended[3][3]);
#else
    // A host without the *_precise forms (its row hidden): the default ones.
    objects.precise_plain = {objects.bend, objects.bend_steps, objects.bend_short, objects.bend_steps_short};
    objects.precise_extended = {objects.bend_extended, objects.bend_extended_steps, objects.bend_extended_short, objects.bend_extended_steps_short};
#endif
#if __has_include(<embed/sss_bend_noskip.h>)
    made = made && compute(__sss_bend_noskip, &objects.noskip[0][0]) && compute(__sss_bend_extended_noskip, &objects.noskip[0][1])
           && compute(__sss_bend_extended_find_noskip, &objects.noskip[0][2]);
#else
    // A host without the twins: the forms with the skip.
    objects.noskip[0] = {objects.bend, objects.bend_extended[0], objects.bend_extended[2]};
#endif
#if __has_include(<embed/sss_bend_short_noskip.h>)
    made = made && compute(__sss_bend_short_noskip, &objects.noskip[1][0])
           && compute(__sss_bend_extended_short_noskip, &objects.noskip[1][1])
           && compute(__sss_bend_extended_find_short_noskip, &objects.noskip[1][2]);
#else
    // A host without the *_short shaders: both tiers the 1920-sample twins (as bend_short).
    objects.noskip[1] = objects.noskip[0];
#endif
#if __has_include(<embed/sss_bend_precise_noskip.h>)
    made = made && compute(__sss_bend_precise_noskip, &objects.precise_noskip[0][0])
           && compute(__sss_bend_extended_precise_noskip, &objects.precise_noskip[0][1])
           && compute(__sss_bend_extended_find_precise_noskip, &objects.precise_noskip[0][2])
           && compute(__sss_bend_short_precise_noskip, &objects.precise_noskip[1][0])
           && compute(__sss_bend_extended_short_precise_noskip, &objects.precise_noskip[1][1])
           && compute(__sss_bend_extended_find_short_precise_noskip, &objects.precise_noskip[1][2]);
#else
    // A host without the *_precise forms: the default ones' twins (as precise_plain).
    objects.precise_noskip = objects.noskip;
#endif
    // sss_bend's b3: which of the list's dispatches it is.
    for (UINT index = 0; made && index < DISPATCH_COUNT; ++index) {
      const std::array<UINT, 4> value = {index, 0, 0, 0};
      const D3D11_BUFFER_DESC desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = value.data()};
      made = SUCCEEDED(device->CreateBuffer(&desc, &data, objects.dispatch_indexes[index].GetAddressOf()));
    }
    if (!made) {
      renodx::utils::log::w("[Total War] Screen-space shadows: could not create its shaders or buffers.");
      objects = {};
      objects.device = device;
      return false;
    }
  }
  if (!objects.setup) return false;
  // Ones that could not be made: at once at another size or on another device, else after a wait.
  if (objects.width == width && objects.height == height) {
    if (objects.soft_srv) return true;
    if (objects.again.Waits(runtime.frame)) return false;
  } else {
    objects.again = {};
  }
  objects.width = width;
  objects.height = height;
  const auto release = [&objects] {
    objects.depth_uav.Reset();
    objects.depth_srv.Reset();
    objects.occlusion_uav.Reset();
    objects.occlusion_srv.Reset();
    objects.soft_uav.Reset();
    objects.soft_srv.Reset();
  };
  release();
  objects.debug_texture.Reset();
  objects.debug_uav.Reset();
  objects.penumbra = {};
  objects.penumbra_again = {};
  objects.tint = {};
  objects.tint_again = {};
  objects.lights.mask_uav.Reset();
  objects.lights.mask_srv.Reset();
  objects.low = {};
  if (!MakeTexture(device, width, height, DXGI_FORMAT_R32_FLOAT, &objects.depth_uav, &objects.depth_srv)
      || !MakeTexture(device, width, height, DXGI_FORMAT_R8_UNORM, &objects.occlusion_uav, &objects.occlusion_srv)
      || !MakeTexture(device, width, height, DXGI_FORMAT_R8_UNORM, &objects.soft_uav, &objects.soft_srv)) {
    if (objects.again.Failed(runtime.frame)) {
      renodx::utils::log::w("[Total War] Screen-space shadows: could not create its textures (", width, " x ", height, "): off until it can.");
    }
    release();
    return false;
  }
  objects.again = {};
  return true;
}

// A readable copy of a depth-stencil buffer (`desc`) and its depth's view; false: none.
inline bool MakeDepthCopy(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& desc, ComPtr<ID3D11Texture2D>* copy, ComPtr<ID3D11ShaderResourceView>* view) {
  copy->Reset();
  view->Reset();
  const auto [typeless, view_format] = frame_history::DepthFormats(desc.Format);
  D3D11_TEXTURE2D_DESC copy_desc = desc;
  copy_desc.Format = typeless;
  copy_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  copy_desc.CPUAccessFlags = 0;
  copy_desc.MiscFlags = 0;
  copy_desc.Usage = D3D11_USAGE_DEFAULT;
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = view_format};
  if (desc.SampleDesc.Count > 1) {
    view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
  } else {
    view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    view_desc.Texture2D = {.MostDetailedMip = 0, .MipLevels = 1};
  }
  const bool made = (typeless != DXGI_FORMAT_UNKNOWN) && SUCCEEDED(device->CreateTexture2D(&copy_desc, nullptr, copy->GetAddressOf()))
                    && SUCCEEDED(device->CreateShaderResourceView(copy->Get(), &view_desc, view->GetAddressOf()));
  if (!made) {
    copy->Reset();
    view->Reset();
  }
  return made;
}

// The scene's depth-stencil buffer (`depth_stencil`, the sun draw's) copied for the compute (`msaa`: multisampled);
// null: none at the screen's size or not a depth format.
inline ID3D11ShaderResourceView* SceneDepth(ID3D11Device* device, ID3D11DeviceContext* native,
                                            ID3D11DepthStencilView* depth_stencil, bool* msaa) {
  auto& objects = runtime.objects;
  if (depth_stencil == nullptr) return nullptr;
  ComPtr<ID3D11Resource> resource;
  depth_stencil->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (FAILED(resource.As(&texture))) return nullptr;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  if (desc.Width != objects.width || desc.Height != objects.height || desc.ArraySize != 1) return nullptr;
  *msaa = (desc.SampleDesc.Count > 1);
  if (objects.scene_depth.Get() != texture.Get()) {
    objects.scene_depth = texture;
    const bool made = MakeDepthCopy(device, desc, &objects.scene_depth_copy, &objects.scene_depth_srv);
    renodx::utils::log::i("[Total War] Screen-space shadows: the depth-stencil buffer (format ", static_cast<int>(desc.Format),
                          ", ", desc.SampleDesc.Count, " samples) ", (made ? "copied for the shadows." : "unusable."));
  }
  if (!objects.scene_depth_srv) return nullptr;
  const pass_timing::OwnPass mark(native, "sss_scene_depth_copy", pass_timing::Stage::NONE);
  native->CopyResource(objects.scene_depth_copy.Get(), texture.Get());
  return objects.scene_depth_srv.Get();
}

// The compute stage's shader and the slots the addon's passes bind (views t0-t5, unordered access views u0-u3, constants
// b0-b4, sampler s0), kept while it lives and put back after (the unordered access views first: D3D11 drops a view of a
// resource still bound for writing).
class ComputeState {
 public:
  static constexpr UINT VIEWS = 6;
  static constexpr UINT UAVS = 4;
  static constexpr UINT CONSTANTS = 5;
  using Views = std::array<ID3D11ShaderResourceView*, VIEWS>;
  using Uavs = std::array<ID3D11UnorderedAccessView*, UAVS>;
  using Constants = std::array<ID3D11Buffer*, CONSTANTS>;

  explicit ComputeState(ID3D11DeviceContext* native) : native_(native) {
    native->CSGetShader(shader_.GetAddressOf(), nullptr, nullptr);
    native->CSGetShaderResources(0, VIEWS, views_.data());
    native->CSGetUnorderedAccessViews(0, UAVS, uavs_.data());
    native->CSGetConstantBuffers(0, CONSTANTS, constants_.data());
    native->CSGetSamplers(0, 1, sampler_.GetAddressOf());
  }
  ~ComputeState() {
    Bind(native_, shader_.Get(), views_, uavs_, constants_);
    native_->CSSetSamplers(0, 1, sampler_.GetAddressOf());
    for (auto* view : views_) {
      if (view != nullptr) {
        view->Release();
      }
    }
    for (auto* uav : uavs_) {
      if (uav != nullptr) {
        uav->Release();
      }
    }
    for (auto* buffer : constants_) {
      if (buffer != nullptr) {
        buffer->Release();
      }
    }
  }
  ComputeState(const ComputeState&) = delete;
  ComputeState& operator=(const ComputeState&) = delete;

  // A pass's shader and bindings (unbound slots null).
  static void Bind(ID3D11DeviceContext* native, ID3D11ComputeShader* shader, const Views& views, const Uavs& uavs, const Constants& constants) {
    constexpr std::array<UINT, UAVS> KEEP_COUNTS = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
    native->CSSetShader(shader, nullptr, 0);
    native->CSSetUnorderedAccessViews(0, UAVS, uavs.data(), KEEP_COUNTS.data());
    native->CSSetShaderResources(0, VIEWS, views.data());
    native->CSSetConstantBuffers(0, CONSTANTS, constants.data());
  }

 private:
  ID3D11DeviceContext* native_;
  ComPtr<ID3D11ComputeShader> shader_;
  Views views_ = {};
  Uavs uavs_ = {};
  Constants constants_ = {};
  ComPtr<ID3D11SamplerState> sampler_;
};

// This frame's occlusion from the scene's depth (`depth_view`; `msaa`: multisampled), camera and sun constants (and the
// G-buffer's colour, `colour`, for Coloured Shadows; its material channel, `material`, for Light Through Foliage where it
// marks foliage; null: none), with the compute stage's bindings put back after.
inline void Compute(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth_view, bool msaa, ID3D11Buffer* camera, ID3D11Buffer* lighting,
                    UINT sun_direction, ID3D11ShaderResourceView* colour, ID3D11ShaderResourceView* material) {
  auto& objects = runtime.objects;
  // Pass dump (test only): the inputs, the outputs before (and at its end after) and the CPU state the replay sets.
  const pass_dump::Pass dump(native, "sss.compute");
  pass_dump::Camera(native, camera);  // the camera line (every 30 presents while enabled), not only while a frame records
  if (pass_dump::Recording()) {
    pass_dump::Keep("sss.settings_cpu", &runtime.settings, sizeof(runtime.settings));
    pass_dump::Value("sss.frame", runtime.frame);
    pass_dump::Value("sss.thin_frame", runtime.thin_frame);
    pass_dump::Value("sss.before_foliage_frame", runtime.before_foliage_frame);
    pass_dump::Value("sss.after_foliage_frame", runtime.after_foliage_frame);
    pass_dump::Value("sss.albedo_power", runtime.albedo_power);
    pass_dump::Value("sss.foliage_material_bit", foliage_material_bit);
    pass_dump::Value("sss.sun_direction", sun_direction);
    pass_dump::Value("sss.msaa", msaa);
    pass_dump::Value("sss.width", objects.width);
    pass_dump::Value("sss.height", objects.height);
    pass_dump::Value("frame_history.render_width", frame_history::render_width.load());
    pass_dump::Value("frame_history.render_height", frame_history::render_height.load());
    pass_dump::Value("frame_history.effect_share", frame_history::effect_share.load());
    pass_dump::Resource(native, "sss.depth_view", depth_view);
    pass_dump::Resource(native, "sss.camera", camera);
    pass_dump::Resource(native, "sss.lighting", lighting);
    pass_dump::Resource(native, "sss.colour", colour);
    pass_dump::Resource(native, "sss.material", material);
    pass_dump::Resource(native, "sss.before_foliage", objects.before_foliage.Get());
    pass_dump::Resource(native, "sss.after_foliage", objects.after_foliage.Get());
    pass_dump::Resource(native, "sss.thin", objects.thin_texture.Get());
    pass_dump::Resource(native, "sss.depth", objects.depth_srv.Get());
    pass_dump::Resource(native, "sss.arguments", objects.arguments.Get());
    pass_dump::Resource(native, "sss.parameters", objects.parameters.Get());
    pass_dump::Resource(native, "sss.occlusion", objects.occlusion_srv.Get());
    pass_dump::Resource(native, "sss.penumbra", objects.penumbra.srv.Get());
    pass_dump::Resource(native, "sss.tint", objects.tint.srv.Get());
    pass_dump::Resource(native, "sss.soft", objects.soft_srv.Get());
    pass_dump::Resource(native, "sss.lights_camera", objects.lights.camera.Get());
  }
  // DLSS below 100% (O-SS5, plan_1117 designs\sss_scale_thickness.md): sss_bend marches one sample a screen pixel
  // between the render texels (its ScreenStep, the render share), so the samples, hard and fade counts are the rows' in
  // screen pixels, as at 100%: the same shadow length, 4-lane average and fade on screen. The surface thickness is the
  // row's (ours, F1: Bend's window is a share of the depth left to the far plane, no pixel size in it; ATN 11-25:
  // 0.005); its x 1 / share made occluders 1 / share deeper, and render-pixel samples combed thin occluders' shadows
  // (ATN debug19 at Ultra Performance). The bilinear threshold / share stays (F10): it classifies neighbouring render
  // texels, whose depth steps on a plane are 1 / share of 100%'s, else slopes read as edges and shadow themselves
  // (debug19's striped hills).
  const auto render = frame_history::RenderSize(objects.width, objects.height);
  const float share = static_cast<float>(render[0]) / static_cast<float>(objects.width);
  // Resolution below Full (Experimental): the sun's march over a centre pick of that share of the render pixels across and
  // down (sss_downsample), one sample a low pixel (Bend's loops: the low texture is all rendered), brought up to the
  // render pixels after (sss_upsample).
  const float resolution = runtime.settings.resolution;
  const std::array<UINT, 2> low_size = {static_cast<UINT>(std::ceil(static_cast<float>(render[0]) * resolution)),
                                        static_cast<UINT>(std::ceil(static_cast<float>(render[1]) * resolution))};
  // Bend's constants for a march over `size` (`rendered` of it): its samples x `samples_scale`, its thickness and edge
  // threshold / `thickness_scale` and / `edge_scale`.
  const auto march_settings = [&](float samples_scale, float thickness_scale, float edge_scale, std::array<UINT, 2> size, std::array<UINT, 2> rendered) {
    const float samples = std::max(std::round(runtime.settings.samples * samples_scale), runtime.settings.hard_samples + 4.f);
    return ShaderSettings{
        .width = static_cast<float>(size[0]),
        .height = static_cast<float>(size[1]),
        .inverse_width = 1.f / static_cast<float>(size[0]),
        .inverse_height = 1.f / static_cast<float>(size[1]),
        .thickness = runtime.settings.thickness / thickness_scale,
        .samples = samples,
        .contrast = runtime.settings.contrast,
        .edge_threshold = runtime.settings.edge_threshold / edge_scale,
        .hard_samples = runtime.settings.hard_samples,
        // Within the samples left after the hard ones (Bend reads past them otherwise).
        .fade_samples = std::min(runtime.settings.fade_samples, samples - runtime.settings.hard_samples),
        .ignore_edges = (runtime.settings.ignore_edges ? 1.f : 0.f),
        .precision_offset = (runtime.settings.precision_offset ? 1.f : 0.f),
        .sample_along_ray = (runtime.settings.sample_along_ray ? 1.f : 0.f),
        .softness = runtime.settings.softness,
        .debug_view = static_cast<float>(runtime.settings.debug_view),
        .mirror_edges = (runtime.settings.mirror_edges ? 1.f : 0.f),
        .sun_direction = static_cast<float>(sun_direction),
        .render_width = static_cast<float>(rendered[0]),
        .render_height = static_cast<float>(rendered[1]),
        .foliage_light = runtime.settings.foliage_light,
        .foliage_bit = (material != nullptr) ? static_cast<float>(foliage_material_bit) : 0.f,
    };
  };
  // A constant buffer's content (the pass dump's `name`) where it changed; false: the replay expected other bytes (the
  // passes must not run).
  const auto upload = [native](const char* name, ID3D11Buffer* buffer, const auto& value, auto* uploaded) {
    if (!pass_dump::Bytes(name, &value, sizeof(value))) return false;
    if (std::memcmp(&value, uploaded, sizeof(value)) != 0) {
      native->UpdateSubresource(buffer, 0, nullptr, &value, 0, 0);
      *uploaded = value;
    }
    return true;
  };
  if (!upload("sss.shader_settings", objects.settings.Get(),
              march_settings((scale_control.samples_by_share ? share : 1.f), (scale_control.thickness_by_share ? share : 1.f),
                             (scale_control.edge_threshold_by_share ? share : 1.f), {objects.width, objects.height}, render),
              &objects.uploaded)) {
    return;
  }
  // The extended march where one of its rows asks for it: the banners' depth drawn this frame (their draws come before
  // the sun's) at this size, their colour with the G-buffer's; the textures it writes made when first needed.
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  D3D11_TEXTURE2D_DESC thin_desc = {};
  if (objects.thin_texture) {
    objects.thin_texture->GetDesc(&thin_desc);
  }
  const bool thin = runtime.settings.thin_light > 0.f && runtime.thin_frame == runtime.frame && thin_desc.Width == objects.width
                    && thin_desc.Height == objects.height;
  // A texture made when first needed; without it the march goes on without what it is for.
  const auto has_texture = [&](std::array<UINT, 2> size, DXGI_FORMAT format, TextureViews* views, AskAgain* again) {
    if (views->srv) return true;
    if (again->Waits(runtime.frame)) return false;
    *views = {};
    if (MakeTexture(device.Get(), size[0], size[1], format, &views->uav, &views->srv)) {
      *again = {};
      return true;
    }
    if (again->Failed(runtime.frame)) {
      renodx::utils::log::w("[Total War] Screen-space shadows: could not create a texture of format ", static_cast<int>(format), " (", size[0], " x ", size[1],
                            "): its part is off until it can.");
    }
    return false;
  };
  const bool soft = runtime.settings.sun_disk > 0.f
                    && has_texture({objects.width, objects.height}, DXGI_FORMAT_R16_FLOAT, &objects.penumbra, &objects.penumbra_again);
  const bool coloured = thin && runtime.settings.coloured && colour != nullptr
                        && has_texture({objects.width, objects.height}, DXGI_FORMAT_R8G8B8A8_UNORM, &objects.tint, &objects.tint_again);
  const bool extended = runtime.settings.auto_thickness || soft || thin;
  ExtendedSettings extended_settings = {
      .auto_thickness = (runtime.settings.auto_thickness ? 1.f : 0.f),
      .sun_tangent = (soft ? std::tan(runtime.settings.sun_disk * (3.14159265f / 360.f)) : 0.f),
      .thin_light = (thin ? runtime.settings.thin_light : 0.f),
      .coloured = (coloured ? 1.f : 0.f),
      .albedo_power = runtime.albedo_power,
      .soft_radius = SOFT_RADIUS_2160 * static_cast<float>(render[1]) / 2160.f,
  };
  if (!upload("sss.extended_settings", objects.extended_settings.Get(), extended_settings, &objects.uploaded_extended)) return;

  // Resolution below Full: its textures (made again at another size), its constants; else (or without them) the march
  // at the render pixels.
  if (resolution < 1.f && (objects.low.width != low_size[0] || objects.low.height != low_size[1])) {
    objects.low = {.width = low_size[0], .height = low_size[1]};
  }
  const auto low_texture = [&](TextureViews* views, DXGI_FORMAT format) {
    return has_texture(low_size, format, views, &objects.low.again);
  };
  const bool low = resolution < 1.f && low_texture(&objects.low.depth, DXGI_FORMAT_R32_FLOAT)
                   && low_texture(&objects.low.occlusion, DXGI_FORMAT_R8_UNORM) && (!thin || low_texture(&objects.low.thin, DXGI_FORMAT_R32_FLOAT))
                   && (!soft || low_texture(&objects.low.penumbra, DXGI_FORMAT_R16_FLOAT))
                   && (!coloured
                       || (low_texture(&objects.low.colour, DXGI_FORMAT_R8G8B8A8_UNORM) && low_texture(&objects.low.tint, DXGI_FORMAT_R8G8B8A8_UNORM)));
  if (low) {
    // A low pixel spans 1 / (share x resolution) screen pixels: the samples, the thickness and the edge threshold over that
    // (Bend's loops step a low pixel a sample). Ours: a deviation from the plain 0.005 rule, ATN-approved 12-04 for this
    // Experimental row (why: one sample a low pixel, full shadow length; with 0.005 the banner's shadow lost 36-61% at
    // 3/4-1/4, test case 15). Full and every render scale keep 0.005.
    const float low_scale = share * resolution;
    if (!upload("sss.low_shader_settings", objects.low_settings.Get(), march_settings(low_scale, low_scale, low_scale, low_size, low_size),
                &objects.uploaded_low)) {
      return;
    }
    extended_settings.soft_radius = SOFT_RADIUS_2160 * static_cast<float>(low_size[1]) / 2160.f;
    if (!upload("sss.low_extended_settings", objects.low_extended_settings.Get(), extended_settings, &objects.uploaded_low_extended)) return;
  }
  // The march's inputs, outputs and constants: the screen's, or at Resolution below Full the low ones.
  struct March {
    ID3D11ShaderResourceView* depth;
    ID3D11ShaderResourceView* thin;
    ID3D11ShaderResourceView* colour;
    ID3D11UnorderedAccessView* occlusion;
    ID3D11UnorderedAccessView* penumbra;
    ID3D11UnorderedAccessView* tint;
    ID3D11Buffer* settings;
    ID3D11Buffer* extended_settings;
    const ShaderSettings* uploaded;
  };
  const March march = (low ? March{.depth = objects.low.depth.srv.Get(),
                                   .thin = objects.low.thin.srv.Get(),
                                   .colour = objects.low.colour.srv.Get(),
                                   .occlusion = objects.low.occlusion.uav.Get(),
                                   .penumbra = objects.low.penumbra.uav.Get(),
                                   .tint = objects.low.tint.uav.Get(),
                                   .settings = objects.low_settings.Get(),
                                   .extended_settings = objects.low_extended_settings.Get(),
                                   .uploaded = &objects.uploaded_low}
                           : March{.depth = objects.depth_srv.Get(),
                                   .thin = objects.thin_srv.Get(),
                                   .colour = colour,
                                   .occlusion = objects.occlusion_uav.Get(),
                                   .penumbra = objects.penumbra.uav.Get(),
                                   .tint = objects.tint.uav.Get(),
                                   .settings = objects.settings.Get(),
                                   .extended_settings = objects.extended_settings.Get(),
                                   .uploaded = &objects.uploaded});

  // Torch and Fire Shadows (screen_space_lights.hpp): this camera and the depth's samples kept for the light draws.
  if (runtime.settings.lights != 0) {
    frame_history::KeepCamera(device.Get(), native, camera, std::addressof(objects.lights.camera));
    objects.lights.msaa = msaa;
  }

  const ComputeState game_state(native);
  // The occlusion and the filter are written below: not bound for the pixel shaders meanwhile.
  constexpr std::array<ID3D11ShaderResourceView*, 2> NO_VIEWS = {};
  native->PSSetShaderResources(MASK_SLOT, coloured ? 2 : 1, NO_VIEWS.data());
  // The depth (8 x 8 groups over the rendered part, the only one read; with Light Through Foliage its foliage marked), the
  // dispatch list, the occlusion cleared, Bend's dispatches. The unordered access views go first (ComputeState::Bind):
  // with a view of the last pass's output still bound for writing, Bend read null parameters and depth (ATN debug7: one
  // corner fully shadowed).
  const ComPtr<ID3D11ComputeShader>& depth_copy = (msaa ? objects.depth_copy_ms : objects.depth_copy);
  const bool foliage_marked = runtime.before_foliage_frame == runtime.frame && runtime.after_foliage_frame == runtime.frame;
  // Time Each Pass: each pass its own line (its shader's name; the clears one).
  {
    const pass_timing::OwnPass mark(native, msaa ? "sss_depth_ms" : "sss_depth", pass_timing::Stage::COMPUTE);
    ComputeState::Bind(native, depth_copy.Get(),
                       {depth_view, foliage_marked ? objects.before_foliage_srv.Get() : nullptr, foliage_marked ? objects.after_foliage_srv.Get() : nullptr,
                        msaa ? nullptr : material},
                       {objects.depth_uav.Get()}, {nullptr, nullptr, objects.settings.Get()});
    native->Dispatch((render[0] + 7) / 8, (render[1] + 7) / 8, 1);
  }
  if (low) {
    const pass_timing::OwnPass mark(native, "sss_downsample", pass_timing::Stage::COMPUTE);
    ComputeState::Bind(native, objects.downsample.Get(), {objects.depth_srv.Get(), thin ? objects.thin_srv.Get() : nullptr, coloured ? colour : nullptr},
                       {objects.low.depth.uav.Get(), thin ? objects.low.thin.uav.Get() : nullptr, coloured ? objects.low.colour.uav.Get() : nullptr},
                       {nullptr, nullptr, objects.settings.Get(), objects.low_settings.Get(), objects.extended_settings.Get()});
    native->Dispatch((low_size[0] + 7) / 8, (low_size[1] + 7) / 8, 1);
  }
  // The dispatch list and the light's point for a march with `constants` (sss_setup).
  const auto list_dispatches = [&](ID3D11Buffer* constants) {
    const pass_timing::OwnPass mark(native, "sss_setup", pass_timing::Stage::COMPUTE);
    ComputeState::Bind(native, objects.setup.Get(), {}, {objects.arguments_uav.Get(), objects.parameters_uav.Get()}, {camera, lighting, constants});
    native->Dispatch(1, 1, 1);
  };
  list_dispatches(march.settings);
  {
    const pass_timing::OwnPass mark(native, "sss_clear", pass_timing::Stage::NONE);
    constexpr std::array<FLOAT, 4> ZEROS = {};
    native->ClearUnorderedAccessViewFloat(march.occlusion, ZEROS.data());
    // Bend leaves the pixels it skips (the sky) as they were.
    if (extended && soft) {
      native->ClearUnorderedAccessViewFloat(march.penumbra, ZEROS.data());
    }
    if (extended && coloured) {
      native->ClearUnorderedAccessViewFloat(march.tint, ZEROS.data());
    }
  }
  {
    const size_t variant = ExtendedVariant(runtime.settings.auto_thickness, soft || coloured);
    pass_dump::Value("sss.extended_variant", extended ? variant : SIZE_MAX);
    const pass_timing::OwnPass mark(native, extended ? EXTENDED_NAMES[variant] : "sss_bend", pass_timing::Stage::COMPUTE);
    if (extended) {
      ComputeState::Bind(native, BendShader(objects, true, variant, march.uploaded),
                         {march.depth, objects.parameters_srv.Get(), thin ? march.thin : nullptr, coloured ? march.colour : nullptr},
                         {march.occlusion, soft ? march.penumbra : nullptr, coloured ? march.tint : nullptr},
                         {camera, nullptr, march.settings, nullptr, march.extended_settings});
    } else {
      ComputeState::Bind(native, BendShader(objects, false, 0, march.uploaded), {march.depth, objects.parameters_srv.Get()}, {march.occlusion},
                         {nullptr, nullptr, march.settings});
    }
    native->CSSetSamplers(0, 1, objects.border.GetAddressOf());
    for (UINT index = 0; index < DISPATCH_COUNT; ++index) {
      native->CSSetConstantBuffers(3, 1, objects.dispatch_indexes[index].GetAddressOf());
      native->DispatchIndirect(objects.arguments.Get(), index * 12);
    }
  }
  if (low) {
    const pass_timing::OwnPass mark(native, "sss_upsample", pass_timing::Stage::COMPUTE);
    // Every render pixel written (the sky 0), so the screen's textures need no clear.
    ComputeState::Bind(native, objects.upsample.Get(),
                       {objects.depth_srv.Get(), objects.low.occlusion.srv.Get(), soft ? objects.low.penumbra.srv.Get() : nullptr,
                        coloured ? objects.low.tint.srv.Get() : nullptr},
                       {objects.occlusion_uav.Get(), soft ? objects.penumbra.uav.Get() : nullptr, coloured ? objects.tint.uav.Get() : nullptr},
                       {camera, nullptr, objects.settings.Get(), objects.low_settings.Get(), objects.extended_settings.Get()});
    native->Dispatch((render[0] + 7) / 8, (render[1] + 7) / 8, 1);
    // The Debug View's Screen Edge reads the light's point in render pixels.
    if (runtime.settings.debug_view >= 2) {
      list_dispatches(objects.settings.Get());
    }
  }
  // Softer Away from the Caster (sss_soft), else Softness (sss_blur); t3 sss_setup's parameters (X30: the depth at infinity,
  // at Resolution below Full the low march's list's, the same depth).
  if (soft || runtime.settings.softness > 0.f) {
    const pass_timing::OwnPass mark(native, soft ? "sss_soft" : "sss_blur", pass_timing::Stage::COMPUTE);
    const ComPtr<ID3D11ComputeShader>& smooth = (soft ? objects.soft : objects.blur);
    ComputeState::Bind(native, smooth.Get(),
                       {objects.depth_srv.Get(), objects.occlusion_srv.Get(), soft ? objects.penumbra.srv.Get() : nullptr, objects.parameters_srv.Get()},
                       {objects.soft_uav.Get()},
                       {(soft && SOFT_READS_SUN) ? camera : nullptr, (soft && SOFT_READS_SUN) ? lighting : nullptr, objects.settings.Get(), nullptr,
                        objects.extended_settings.Get()});
    native->Dispatch((render[0] + 7) / 8, (render[1] + 7) / 8, 1);
    runtime.soft_frame = runtime.frame;
  }
  runtime.tint_frame = (coloured ? runtime.frame : UINT64_MAX);
}

// The game creates a pipeline: its sun light shaders with the screen-space shadow (renodx keeps their original hash), its
// forward passes reading the sun's shadow map with t49 too.
inline bool OnCreatePipeline(reshade::api::device* device, reshade::api::pipeline_layout,
                             uint32_t subobject_count, const reshade::api::pipeline_subobject* subobjects) {
  if (device->get_api() != reshade::api::device_api::d3d11) return false;
  bool modified = false;
  for (uint32_t index = 0; index < subobject_count; ++index) {
    if (subobjects[index].type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    auto* desc = static_cast<reshade::api::shader_desc*>(subobjects[index].data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    const std::span<const uint8_t> code(static_cast<const uint8_t*>(desc->code), desc->code_size);
    // The game's hash, also of a sun shader the render scale patched first.
    const auto scaled = view_share::OriginalHash(desc->code);
    const uint32_t hash = scaled.value_or(renodx::utils::hash::ComputeCRC32(code.data(), code.size()));
    const std::unique_lock lock(runtime.mutex);
    if (std::ranges::find(runtime.twin_hashes, hash) != runtime.twin_hashes.end()) {
      if (const auto [twin, first] = runtime.whole_light_twins.try_emplace(hash); first) {
        const auto reads = runtime.sun_reads.find(hash);
        // The record knows the game's own bytes. Fog Strength goes on behind the surface, so the share of the fog that is kept there has it.
        const auto games = fog_layers::CodeBefore(code);
        const auto* row = surface_export::ExportRow(games);
        const auto with_surface = (row != nullptr ? fog_layers::Patch(surface_export::AddTargets(games, *row)) : std::vector<uint8_t>{});
        twin->second = Patch((with_surface.empty() ? code : std::span<const uint8_t>(with_surface)), true, sun_colour_register, true, true, true, 0u,
                             (reads != runtime.sun_reads.end() ? reads->second : std::span<const SunRead>()));
      }
    }
    const bool forward = std::ranges::find(runtime.forward_hashes, hash) != runtime.forward_hashes.end();
    if (!forward && std::ranges::find(runtime.sun_hashes, hash) == runtime.sun_hashes.end()) continue;
    auto [entry, added] = runtime.patched.try_emplace(hash);
    if (added) {
      const auto lobe_reads = runtime.shadowless_lobe_reads.find(hash);
      const bool shadowless = !forward && lobe_reads != runtime.shadowless_lobe_reads.end();
      const bool declare_position = forward
                                    && std::ranges::find(runtime.position_hashes, hash) != runtime.position_hashes.end();
      const bool whole_light = std::ranges::find(runtime.whole_light_hashes, hash) != runtime.whole_light_hashes.end();
      const auto sun_reads = runtime.sun_reads.find(hash);
      const bool ruled = (whole_light || shadowless) && sun_reads != runtime.sun_reads.end();
      const bool end_site = (forward ? std::ranges::find(runtime.end_site_hashes, hash) != runtime.end_site_hashes.end() : (ruled || whole_light));
      const bool on_clouds = shadowless && std::ranges::find(runtime.cloud_hashes, hash) != runtime.cloud_hashes.end();
      const auto patch = [&](bool through_sheets) {
        return Patch(code, forward, sun_colour_register, declare_position, end_site, shadowless || whole_light, (shadowless ? lobe_reads->second : 0u),
                     (ruled ? sun_reads->second : std::span<const SunRead>()), on_clouds, share_above_one, through_sheets);
      };
      const bool sheets = !forward && std::ranges::find(runtime.sheet_hashes, hash) != runtime.sheet_hashes.end();
      entry->second = patch(sheets);
      std::stringstream s;
      s << "[Total War] Screen-space shadows: " << (forward ? "forward shader " : "sun shader ") << PRINT_CRC32(hash);
      if (sheets && entry->second.empty()) {
        // (The water's mirror view has no shadow, so no patch either way.)
        entry->second = patch(false);
        if (!entry->second.empty()) {
          runtime.sheets_not_as_expected = true;
          s << " has its matte light not where expected (the sun through cloth stays off),";
        }
      }
      if (entry->second.empty()) {
        s << (ruled ? " does not read the sun's colour as its rule has it: not patched." : " has no shadow to patch.");
      } else {
        s << (on_clouds ? " patched on its clouds' shadow" : ((shadowless || whole_light) ? " patched on its sun colour" : " patched"))
          << (shadowless ? " (a shadows-off build)." : ".");
        if (!forward && whole_light) {
          s << " Once on the whole of the sun's light, its own shadow as the game has it.";
        } else if (shadowless && lobe_reads->second != 0) {
          s << " Twice on its translucency lobe, as the game's shadow.";
        }
      }
      if (sun_reads != runtime.sun_reads.end()) {
        // The strengths tell NVIDIA's form from the game's (forward_shadows.hpp READ_RULES).
        s << (ruled ? " Its rule, each read's power and floor:" : " NOT under its rule (not on the whole light):");
        for (const auto& [power, floor] : sun_reads->second) s << ' ' << uint32_t{power} << '/' << floor;
        s << '.';
      }
      // Its diffuse ambient for Path-Traced Ambient (on the shadow's patch, else on the game's code).
      bool foliage = false;
      const auto final_sites = runtime.ambient_final_sites.find(hash);
      const bool sites_known = final_sites != runtime.ambient_final_sites.end();
      std::vector<uint8_t> ambient = forward ? std::vector<uint8_t>() : PatchAmbient(entry->second.empty() ? code : std::span<const uint8_t>(entry->second), &foliage, sites_known ? final_sites->second : 0u);
      if (!ambient.empty()) {
        entry->second = std::move(ambient);
        runtime.ambient_patched[hash] = foliage;
        s << " Its diffuse ambient patched" << (foliage ? " (foliage)." : ".");
      } else if (sites_known) {
        runtime.ambient_not_as_expected = true;
        s << " Its diffuse ambient not as expected: Path-Traced Ambient stays off.";
      }
      reshade::log::message(reshade::log::level::info, s.str().c_str());
    }
    if (entry->second.empty()) continue;
    desc->code = entry->second.data();
    desc->code_size = entry->second.size();
    view_share::Repatched(code.data(), desc->code, hash);
    modified = true;
  }
  return modified;
}

}  // namespace internal

constexpr auto OnSunDraw = []<typename T, typename Context>(
                               Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return {};
    auto& runtime = internal::runtime;
    std::unique_lock lock(runtime.mutex);
    const auto& sun_draw = command.template GetCallbackData<T>();
    // The patched shaders' occlusion: this frame's on the main view, else none (reads 0: the game's light); with another
    // (extra_occlusion), the darker.
    ComPtr<ID3D11ShaderResourceView> mask;  // ours, held while the lock is not
    ID3D11ShaderResourceView* occlusion = nullptr;
    bool asked = false;  // extra_occlusion, which binds the filter at t50 or none
    const auto patched = runtime.patched.find(sun_draw.shader_hash);
    if ((runtime.settings.enabled || internal::extra_occlusion != nullptr) && patched != runtime.patched.end() && !patched->second.empty()
        && frame_history::MainViewport(native)) {
      ComPtr<ID3D11ShaderResourceView> depth_view;
      native->PSGetShaderResources(sun_draw.gbuffer_slot + 3, 1, depth_view.GetAddressOf());
      D3D11_SHADER_RESOURCE_VIEW_DESC depth_desc = {};
      ComPtr<ID3D11Resource> depth_resource;
      ComPtr<ID3D11Texture2D> depth_texture;
      D3D11_TEXTURE2D_DESC texture_desc = {};
      if (depth_view) {
        depth_view->GetDesc(&depth_desc);
        depth_view->GetResource(depth_resource.GetAddressOf());
      }
      if (depth_resource && SUCCEEDED(depth_resource.As(&depth_texture))) depth_texture->GetDesc(&texture_desc);
      if (texture_desc.Width == runtime.display_width && texture_desc.Height == runtime.display_height
          && texture_desc.Width != 0) {
        if (runtime.settings.enabled && runtime.computed_frame != runtime.frame) {
          ComPtr<ID3D11Device> device;
          native->GetDevice(device.GetAddressOf());
          ComPtr<ID3D11Buffer> camera;
          ComPtr<ID3D11Buffer> lighting;
          native->PSGetConstantBuffers(sun_draw.camera_slot, 1, camera.GetAddressOf());
          native->PSGetConstantBuffers(sun_draw.lighting_slot, 1, lighting.GetAddressOf());
          if (camera && lighting
              && internal::Prepare(device.Get(), texture_desc.Width, texture_desc.Height)) {
            // The scene's depth buffer, else the G-buffer's depth channel.
            ComPtr<ID3D11DepthStencilView> depth_stencil;
            native->OMGetRenderTargets(0, nullptr, depth_stencil.GetAddressOf());
            bool msaa = false;
            ID3D11ShaderResourceView* scene_depth = internal::SceneDepth(device.Get(), native, depth_stencil.Get(), &msaa);
            if (scene_depth == nullptr) {
              scene_depth = depth_view.Get();
              msaa = (depth_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DMS);
              if (!runtime.objects.logged_gbuffer_depth) {
                renodx::utils::log::i("[Total War] Screen-space shadows: the G-buffer's depth channel (format ",
                                      static_cast<int>(texture_desc.Format), ") instead.");
                runtime.objects.logged_gbuffer_depth = true;
              }
            }
            // Coloured Shadows: the G-buffer's colour (not under the game's MSAA).
            ComPtr<ID3D11ShaderResourceView> colour;
            if (runtime.settings.coloured && runtime.settings.thin_light > 0.f) {
              native->PSGetShaderResources(sun_draw.gbuffer_slot + 1, 1, colour.GetAddressOf());
              D3D11_SHADER_RESOURCE_VIEW_DESC colour_desc = {};
              if (colour) {
                colour->GetDesc(&colour_desc);
              }
              if (colour_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) {
                colour.Reset();
              }
            }
            // Light Through Foliage where the G-buffer marks foliage (foliage_material_bit): its channel 3.
            ComPtr<ID3D11ShaderResourceView> material;
            if (foliage_material_bit != 0 && runtime.settings.foliage_light > 0.f) {
              native->PSGetShaderResources(sun_draw.gbuffer_slot + 2, 1, material.GetAddressOf());
              D3D11_SHADER_RESOURCE_VIEW_DESC material_desc = {};
              if (material) {
                material->GetDesc(&material_desc);
              }
              if (material_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) {
                material.Reset();
              }
            }
            internal::Compute(native, scene_depth, msaa,
                              frame_history::AttilaCamera(device.Get(), native, camera.Get(), sun_draw.camera_layout, std::addressof(runtime.objects.camera)),
                              lighting.Get(), sun_draw.sun_direction, colour.Get(), (msaa ? nullptr : material.Get()));
            runtime.computed_frame = runtime.frame;
          }
        }
        if (runtime.settings.enabled && runtime.computed_frame == runtime.frame) {
          mask = ((runtime.soft_frame == runtime.frame) ? runtime.objects.soft_srv : runtime.objects.occlusion_srv);
          occlusion = mask.Get();
        }
        // The rays' and the smoke's masks take their modules' own locks: not under this one.
        lock.unlock();
        if (internal::extra_occlusion != nullptr) {
          asked = true;
          if (auto* combined = internal::extra_occlusion(native, occlusion, !sun_draw.low_definition); combined != nullptr) occlusion = combined;
        }
        if (internal::smoke_occlusion != nullptr) {
          if (auto* smoked = internal::smoke_occlusion(native, occlusion, sun_draw, depth_view.Get()); smoked != nullptr) occlusion = smoked;
        }
        lock.lock();
      }
    }
    native->PSSetShaderResources(internal::MASK_SLOT, 1, &occlusion);
    if (split_sheets && !asked) {
      // Another view's draw: the last one's cloth is not this one's.
      ID3D11ShaderResourceView* none = nullptr;
      native->PSSetShaderResources(internal::TINT_SLOT, 1, &none);
    }
    // Coloured Shadows' filter where the rays bound none at t50 (they bind theirs or none); our last one taken off after.
    if (runtime.objects.tint.srv || runtime.bound_tint) {
      ComPtr<ID3D11ShaderResourceView> tint;
      native->PSGetShaderResources(internal::TINT_SLOT, 1, tint.GetAddressOf());
      if (!tint || tint.Get() == runtime.bound_tint.Get()) {
        ID3D11ShaderResourceView* filter = (occlusion != nullptr && runtime.settings.enabled && runtime.tint_frame == runtime.frame)
                                               ? runtime.objects.tint.srv.Get()
                                               : nullptr;
        native->PSSetShaderResources(internal::TINT_SLOT, 1, &filter);
        runtime.bound_tint = filter;
      } else {
        runtime.bound_tint.Reset();
      }
    }
    return {};
  }
};

// Light Through Foliage: Bend's march has to know what casts a shadow, and neither the game's stencil nor its material byte
// tell foliage apart. Its depth pass follows the terrain's and comes before the rigid objects': the depth buffer copied at
// the frame's first foliage draw (`after` false) and at the first draw of the rest after it (`after` true) differs where it
// drew (sss_depth; branches among the leaves count as leaves).
constexpr auto OnFoliageOrder = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    auto& runtime = internal::runtime;
    const bool after = command.template GetCallbackData<T>();
    const std::unique_lock lock(runtime.mutex);
    if (!runtime.settings.enabled || runtime.settings.foliage_light <= 0.f
        || (after ? (runtime.before_foliage_frame != runtime.frame || runtime.after_foliage_frame == runtime.frame)
                  : runtime.before_foliage_frame == runtime.frame)) {
      return {};
    }
    if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || !frame_history::MainViewport(native)) return {};
    ComPtr<ID3D11DepthStencilView> depth;
    native->OMGetRenderTargets(0, nullptr, depth.GetAddressOf());
    if (!depth) return {};
    ComPtr<ID3D11Resource> resource;
    depth->GetResource(resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(resource.As(&texture))) return {};
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    auto& objects = runtime.objects;
    auto& copy = after ? objects.after_foliage : objects.before_foliage;
    auto& view = after ? objects.after_foliage_srv : objects.before_foliage_srv;
    D3D11_TEXTURE2D_DESC held = {};
    if (copy) copy->GetDesc(&held);
    if ((held.Width != desc.Width || held.Height != desc.Height || held.SampleDesc.Count != desc.SampleDesc.Count)
        && !internal::MakeDepthCopy(device.Get(), desc, &copy, &view)) {
      return {};
    }
    {
      const pass_timing::OwnPass mark(native, "sss_foliage_depth_copy", pass_timing::Stage::NONE);
      native->CopyResource(copy.Get(), texture.Get());
    }
    (after ? runtime.after_foliage_frame : runtime.before_foliage_frame) = runtime.frame;
    return {};
  }
};

// The foliage's vertex shaders and those of the draws after it (OnFoliageOrder; a game without them keeps every shadow
// whole).
inline void InstallFoliage(std::span<const uint32_t> foliage_shaders, std::span<const uint32_t> following_shaders) {
  static constexpr bool BEFORE = false;
  static constexpr bool AFTER = true;
  for (const uint32_t hash : foliage_shaders) {
    renodx::utils::command_action::Register(OnFoliageOrder, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &BEFORE);
  }
  for (const uint32_t hash : following_shaders) {
    renodx::utils::command_action::Register(OnFoliageOrder, {.shader_hash = hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &AFTER);
  }
}

// Light Through Banners: a banner's, flag's, tent's or sail's main-view G-buffer draw drawn again after it (finalize: also
// when another callback drew it) by sss_thin into the banners' depth (cleared to the far plane at the frame's first),
// against the game's depth (less-equal, a little nearer, not written), the game's bindings put back after. Its pixels
// later draws cover keep a depth the scene's no longer is: the march takes a pixel as a banner's where both are the same.
constexpr auto OnThinDraw = []<typename T, typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  if constexpr (!std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>
                && !std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>) {
    return {};
  } else {
    const auto& shader = command.template GetCallbackData<T>();
    {
      const std::shared_lock lock(internal::runtime.mutex);
      const auto& settings = internal::runtime.settings;
      if (!settings.enabled || settings.thin_light <= 0.f || (shader.row != nullptr && *shader.row == 0.f)) return {};
    }
    if (command.cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return {};
    return {.finalize_callback = [](Context& drawn, const void*) {
      auto* native = reinterpret_cast<ID3D11DeviceContext*>(drawn.cmd_list->get_native());
      renodx::utils::directx::TryNativeFromReShadeProxy(&native);
      if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE || !frame_history::MainViewport(native)) return;
      auto& runtime = internal::runtime;
      const std::unique_lock lock(runtime.mutex);
      auto& objects = runtime.objects;
      ComPtr<ID3D11Device> device;
      native->GetDevice(device.GetAddressOf());
      if (objects.device.Get() != device.Get() || !objects.thin_pixel_shader) return;
      // The game's targets, depth and output views (a G-buffer draw writing views is left alone: setting targets drops them).
      std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> game_targets = {};
      ComPtr<ID3D11DepthStencilView> depth_stencil;
      std::array<ID3D11UnorderedAccessView*, D3D11_PS_CS_UAV_REGISTER_COUNT> game_output_views = {};
      native->OMGetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(game_targets.size()), game_targets.data(), depth_stencil.GetAddressOf(), 0,
                                                        static_cast<UINT>(game_output_views.size()), game_output_views.data());
      const bool output_views = std::ranges::any_of(game_output_views, [](auto* view) { return view != nullptr; });
      for (auto* view : game_output_views) {
        if (view != nullptr) {
          view->Release();
        }
      }
      const auto release_targets = [&] {
        for (auto* target : game_targets) {
          if (target != nullptr) {
            target->Release();
          }
        }
      };
      ComPtr<ID3D11Resource> depth_resource;
      if (depth_stencil) {
        depth_stencil->GetResource(depth_resource.GetAddressOf());
      }
      ComPtr<ID3D11Texture2D> depth_texture;
      D3D11_TEXTURE2D_DESC depth_desc = {};
      if (depth_resource && SUCCEEDED(depth_resource.As(&depth_texture))) {
        depth_texture->GetDesc(&depth_desc);
      }
      if (output_views || game_targets[0] == nullptr || depth_desc.Width != runtime.display_width || depth_desc.Height != runtime.display_height
          || depth_desc.ArraySize != 1 || depth_desc.Width == 0) {
        release_targets();
        return;
      }
      if (depth_desc.SampleDesc.Count != 1) {
        if (!objects.logged_thin) {
          renodx::utils::log::i("[Total War] Screen-space shadows: Light Through Banners is off under the game's MSAA.");
          objects.logged_thin = true;
        }
        release_targets();
        return;
      }
      D3D11_TEXTURE2D_DESC thin_desc = {};
      if (objects.thin_texture) {
        objects.thin_texture->GetDesc(&thin_desc);
      }
      if (thin_desc.Width != depth_desc.Width || thin_desc.Height != depth_desc.Height) {
        objects.thin_texture.Reset();
        objects.thin_rtv.Reset();
        objects.thin_srv.Reset();
        const D3D11_TEXTURE2D_DESC desc = {
            .Width = depth_desc.Width,
            .Height = depth_desc.Height,
            .MipLevels = 1,
            .ArraySize = 1,
            .Format = DXGI_FORMAT_R32_FLOAT,
            .SampleDesc = {.Count = 1},
            .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
        };
        runtime.thin_cleared = false;
        const D3D11_DEPTH_STENCIL_DESC depth_state_desc = {
            .DepthEnable = TRUE,
            .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO,
            .DepthFunc = D3D11_COMPARISON_LESS_EQUAL,
        };
        if (FAILED(device->CreateTexture2D(&desc, nullptr, objects.thin_texture.GetAddressOf()))
            || FAILED(device->CreateRenderTargetView(objects.thin_texture.Get(), nullptr, objects.thin_rtv.GetAddressOf()))
            || FAILED(device->CreateShaderResourceView(objects.thin_texture.Get(), nullptr, objects.thin_srv.GetAddressOf()))
            || (!objects.thin_depth_state && FAILED(device->CreateDepthStencilState(&depth_state_desc, objects.thin_depth_state.GetAddressOf())))) {
          objects.thin_texture.Reset();
          objects.thin_rtv.Reset();
          objects.thin_srv.Reset();
          release_targets();
          return;
        }
      }
      // The game's rasterizer state with the replay a little nearer: 4 steps of a 24-bit depth (within the march's match).
      ComPtr<ID3D11RasterizerState> game_rasterizer;
      native->RSGetState(game_rasterizer.GetAddressOf());
      auto& [held, nearer] = objects.thin_rasterizers[game_rasterizer.Get()];
      if (!nearer) {
        D3D11_RASTERIZER_DESC rasterizer_desc = {
            .FillMode = D3D11_FILL_SOLID,
            .CullMode = D3D11_CULL_BACK,
            .DepthClipEnable = TRUE,
        };
        if (game_rasterizer) {
          game_rasterizer->GetDesc(&rasterizer_desc);
        }
        rasterizer_desc.DepthBias -= 4;
        held = game_rasterizer;
        if (FAILED(device->CreateRasterizerState(&rasterizer_desc, nearer.GetAddressOf()))) {
          release_targets();
          return;
        }
      }
      // Cleared at the present (Update); here only in the frame it was made in.
      if (runtime.thin_frame != runtime.frame && !runtime.thin_cleared) {
        const pass_timing::OwnPass mark(native, "sss_thin_clear", pass_timing::Stage::NONE);
        constexpr std::array<FLOAT, 4> FAR_PLANE = {1.f, 1.f, 1.f, 1.f};
        native->ClearRenderTargetView(objects.thin_rtv.Get(), FAR_PLANE.data());
      }
      runtime.thin_frame = runtime.frame;
      runtime.thin_cleared = false;
      ComPtr<ID3D11PixelShader> game_pixel_shader;
      native->PSGetShader(game_pixel_shader.GetAddressOf(), nullptr, nullptr);
      ComPtr<ID3D11BlendState> game_blend;
      std::array<FLOAT, 4> blend_factor = {};
      UINT sample_mask = 0;
      native->OMGetBlendState(game_blend.GetAddressOf(), blend_factor.data(), &sample_mask);
      ComPtr<ID3D11DepthStencilState> game_depth_state;
      UINT stencil_reference = 0;
      native->OMGetDepthStencilState(game_depth_state.GetAddressOf(), &stencil_reference);

      {
        const pass_timing::OwnPass mark(native, "sss_thin", pass_timing::Stage::PIXEL);
        native->OMSetRenderTargets(1, objects.thin_rtv.GetAddressOf(), depth_stencil.Get());
        native->PSSetShader(objects.thin_pixel_shader.Get(), nullptr, 0);
        native->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
        native->OMSetDepthStencilState(objects.thin_depth_state.Get(), 0);
        native->RSSetState(nearer.Get());
        frame_history::DrawAgain(native, drawn.arguments);
      }

      native->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), depth_stencil.Get());
      native->PSSetShader(game_pixel_shader.Get(), nullptr, 0);
      native->OMSetBlendState(game_blend.Get(), blend_factor.data(), sample_mask);
      native->OMSetDepthStencilState(game_depth_state.Get(), stencil_reference);
      native->RSSetState(game_rasterizer.Get());
      release_targets();
    }};
  }
};

// The game's banners, flags, tents and sails (`shaders`: the addon's, kept while installed; Light Through Banners) and the
// gamma of its G-buffer's colour (`albedo_power`: 2 a squared one, 1 linear) for Coloured Shadows.
inline void InstallThin(std::span<const ThinShader> shaders, float albedo_power) {
  {
    const std::unique_lock lock(internal::runtime.mutex);
    internal::runtime.albedo_power = albedo_power;
  }
  thin_installed = true;
  for (const auto& shader : shaders) {
    renodx::utils::command_action::Register(OnThinDraw, {.shader_hash = shader.hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
                                            &shader);
  }
}

// Every present: the settings and the main view's size (the display's).
inline void Update(reshade::api::swapchain* swapchain, const Settings& settings) {
  reshade::api::resource_desc display = {};
  if (settings.enabled || internal::extra_occlusion != nullptr) {
    display = swapchain->get_device()->get_resource_desc(swapchain->get_current_back_buffer());
  }
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.settings = settings;
  internal::runtime.display_width = display.texture.width;
  internal::runtime.display_height = display.texture.height;
  // Off for 600 presents: its memory back (Prepare makes it again; the other occlusions use nothing of it). Not at once: a 4K copy
  // made again at each switch of what replaces it.
  internal::runtime.off_presents = settings.enabled ? 0 : internal::runtime.off_presents + 1;
  auto& objects = internal::runtime.objects;
  if (internal::runtime.off_presents > 600 && objects.device) {
    objects = {};
  }
  // A row turned off: what only it uses let go (made again when it is turned on; the filter at t50 taken off at the next
  // sun draw).
  if (settings.thin_light <= 0.f) {
    objects.thin_texture.Reset();
    objects.thin_rtv.Reset();
    objects.thin_srv.Reset();
    objects.thin_depth_state.Reset();
    objects.thin_rasterizers.clear();
    objects.low.thin = {};
  }
  // Long before the next frame's first banner: right behind its clear this card loses 16 x 16 tiles of a draw into an R32_FLOAT target
  // (object_motion.hpp DeviceObjects::Surface).
  if (objects.thin_rtv && !internal::runtime.thin_cleared) {
    ComPtr<ID3D11DeviceContext> native;
    objects.device->GetImmediateContext(native.GetAddressOf());
    constexpr std::array<FLOAT, 4> FAR_PLANE = {1.f, 1.f, 1.f, 1.f};
    native->ClearRenderTargetView(objects.thin_rtv.Get(), FAR_PLANE.data());
    internal::runtime.thin_cleared = true;
  }
  if (settings.thin_light <= 0.f || !settings.coloured) {
    objects.tint = {};
    objects.tint_again = {};
    objects.low.colour = {};
    objects.low.tint = {};
  }
  if (settings.sun_disk <= 0.f) {
    objects.penumbra = {};
    objects.penumbra_again = {};
    objects.low.penumbra = {};
  }
  if (settings.foliage_light <= 0.f) {
    objects.before_foliage.Reset();
    objects.before_foliage_srv.Reset();
    objects.after_foliage.Reset();
    objects.after_foliage_srv.Reset();
  }
  if (settings.debug_view == 0) {
    objects.debug_texture.Reset();
    objects.debug_uav.Reset();
  }
  if (settings.resolution >= 1.f) {
    objects.low = {};
  }
  if (settings.lights == 0) {
    objects.lights = {};
  }
  ++internal::runtime.frame;
}

// Whether the sun shader `hash` takes its diffuse ambient away at t51 (PatchAmbient; `foliage`: one of the foliage ones).
inline bool AmbientPatched(uint32_t hash, bool* foliage) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto found = internal::runtime.ambient_patched.find(hash);
  if (found == internal::runtime.ambient_patched.end()) return false;
  *foliage = found->second;
  return true;
}

// A sun shader with a known place for its ambient (SunDraw::ambient_final_sites) didn't have it: none is taken away.
inline bool AmbientNotAsExpected() {
  const std::shared_lock lock(internal::runtime.mutex);
  return internal::runtime.ambient_not_as_expected;
}

// The game's sun draws light both sides of cloth by t50's alpha (split_sheets), each standard one made so far as expected.
inline bool SheetsSplit() {
  const std::shared_lock lock(internal::runtime.mutex);
  return split_sheets && !internal::runtime.sheets_not_as_expected;
}

// Another occlusion of the sun's light from now on (null: none).
inline void SetExtraOcclusion(internal::ExtraOcclusion function) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::extra_occlusion = function;
}

// The smoke's dimming from now on (null: none).
inline void SetSmokeOcclusion(internal::SmokeOcclusion function) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::smoke_occlusion = function;
}

// The tone mapper drew (its replaced shaders' on_drawn, before the anti-aliasing): with a Debug View, its target replaced
// by this frame's occlusion (sss_debug), once a frame (not again at a later output pass), the compute stage's bindings
// put back after. With the upscaler after the tone mapper it goes into the render-size part the game's viewport names:
// DLSS then upscales it as it does the shadows in the picture. With the upscaler before it the viewport is the whole
// target's: the occlusion over all of it, interpolated (ATN debug20: stretched by whole pixels it showed as blocks).
inline void OnTonemapDrawn(reshade::api::command_list* cmd_list) {
  if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;
  auto& runtime = internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  if (runtime.settings.debug_view == 0 || runtime.computed_frame != runtime.frame || runtime.debug_frame == runtime.frame
      || !objects.debug) {
    return;
  }
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || native->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return;
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  if (!target_view) return;
  ComPtr<ID3D11Resource> resource;
  target_view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> target;
  if (FAILED(resource.As(&target))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  target->GetDesc(&desc);
  if (desc.Width != objects.width || desc.Height != objects.height || desc.SampleDesc.Count != 1 || desc.ArraySize != 1
      || desc.MipLevels != 1
      || (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && desc.Format != DXGI_FORMAT_R16G16B16A16_TYPELESS)) {
    return;
  }
  if (!objects.debug_uav) {
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    D3D11_TEXTURE2D_DESC debug_desc = desc;
    debug_desc.Usage = D3D11_USAGE_DEFAULT;
    debug_desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    debug_desc.CPUAccessFlags = 0;
    debug_desc.MiscFlags = 0;
    const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                   .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
    if (FAILED(device->CreateTexture2D(&debug_desc, nullptr, objects.debug_texture.GetAddressOf()))
        || FAILED(device->CreateUnorderedAccessView(objects.debug_texture.Get(), &view, objects.debug_uav.GetAddressOf()))) {
      objects.debug_texture.Reset();
      objects.debug_uav.Reset();
      return;
    }
  }

  ComPtr<ID3D11ComputeShader> game_shader;
  native->CSGetShader(game_shader.GetAddressOf(), nullptr, nullptr);
  std::array<ID3D11ShaderResourceView*, 2> game_views = {};
  native->CSGetShaderResources(0, 2, game_views.data());
  ID3D11UnorderedAccessView* game_uav = nullptr;
  native->CSGetUnorderedAccessViews(0, 1, &game_uav);
  ID3D11Buffer* game_constants = nullptr;
  native->CSGetConstantBuffers(2, 1, &game_constants);

  // The next frame's Compute writes its own settings again (its `uploaded` differs then).
  D3D11_VIEWPORT viewport = {};
  UINT viewport_count = 1;
  native->RSGetViewports(&viewport_count, &viewport);
  objects.uploaded.debug_upscaled = (viewport_count != 0 && viewport.Width > objects.uploaded.render_width + 0.5f) ? 1.f : 0.f;
  native->UpdateSubresource(objects.settings.Get(), 0, nullptr, &objects.uploaded, 0, 0);

  const auto& mask = ((runtime.soft_frame == runtime.frame) ? objects.soft_srv : objects.occlusion_srv);
  const std::array<ID3D11ShaderResourceView*, 2> views = {mask.Get(), objects.parameters_srv.Get()};
  constexpr UINT KEEP_COUNT = UINT_MAX;
  native->CSSetShader(objects.debug.Get(), nullptr, 0);
  native->CSSetUnorderedAccessViews(0, 1, objects.debug_uav.GetAddressOf(), &KEEP_COUNT);
  native->CSSetShaderResources(0, 2, views.data());
  native->CSSetConstantBuffers(2, 1, objects.settings.GetAddressOf());
  native->Dispatch((objects.width + 7) / 8, (objects.height + 7) / 8, 1);

  native->CSSetShader(game_shader.Get(), nullptr, 0);
  native->CSSetUnorderedAccessViews(0, 1, &game_uav, &KEEP_COUNT);
  native->CSSetShaderResources(0, 2, game_views.data());
  native->CSSetConstantBuffers(2, 1, &game_constants);
  for (auto* view : game_views) {
    if (view != nullptr) view->Release();
  }
  if (game_uav != nullptr) game_uav->Release();
  if (game_constants != nullptr) game_constants->Release();
  native->CopyResource(target.Get(), objects.debug_texture.Get());
  runtime.debug_frame = runtime.frame;
}

// The game's sun light draws (`draws`: the addon's, kept for as long as it is installed; the Light Bounce's list), their
// shaders patched as the game creates them. Before light_bounce::Install (its callback draws again).
inline void Install(std::span<const light_bounce::SunDraw> draws) {
  {
    const std::unique_lock lock(internal::runtime.mutex);
    if (!draws.empty()) {
      internal::runtime.camera_layout = draws.front().camera_layout;
    }
    for (const auto& draw : draws) {
      internal::runtime.sun_hashes.push_back(draw.shader_hash);
      if (split_sheets && draw.standard) {
        internal::runtime.sheet_hashes.push_back(draw.shader_hash);
      }
      if (draw.shadowless) {
        internal::runtime.shadowless_lobe_reads[draw.shader_hash] = draw.shadowless_lobe_reads;
        if (draw.shadowless_clouds) {
          internal::runtime.cloud_hashes.push_back(draw.shader_hash);
        }
        if (!draw.shadowless_reads.empty()) {
          internal::runtime.sun_reads.insert_or_assign(draw.shader_hash, draw.shadowless_reads);
        }
      }
      if (draw.whole_light) {
        internal::runtime.whole_light_hashes.push_back(draw.shader_hash);
      }
      if (draw.ambient_final_sites != 0) internal::runtime.ambient_final_sites[draw.shader_hash] = draw.ambient_final_sites;
    }
  }
  renodx::utils::pipeline::RegisterOnCreateCallback(internal::OnCreatePipeline);
  for (const auto& draw : draws) {
    renodx::utils::command_action::Register(
        OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW},
        &draw);
  }
  installed = true;
}

// The game's device is going away: the addon's objects on it with it.
inline void OnDestroyDevice(reshade::api::device* device) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  auto* native = reinterpret_cast<ID3D11Device*>(device->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  const std::unique_lock lock(internal::runtime.mutex);
  if (internal::runtime.objects.device.Get() != native) return;
  internal::runtime.objects = {};
  internal::runtime.bound_tint.Reset();
}

// The game's forward passes that read the sun's shadow map (`hashes`), patched as they are created to take its
// occlusion at t49 too (each comparison x (1 - t49 at the pixel); t49 unbound reads 0: the game's shadow); their draws
// bind it themselves (Attila: rt_scene::InstallShadowReaders, under Ray-Traced Shadows Only). After Install.
// `declare_position`: Patch's (their SV_Position's xy declared first; Warhammer's forward-lit units). `end_site`: Patch's
// (at the shadow's end, every shadow build, the fog in the sun's own colour; Attila's, with declare_position).
// `whole_light`: Patch's `shadowless` (with end_site: the whole of the sun's light takes t49, a shader without a shadow of
// its own too).
inline void PatchForwardShadows(std::span<const uint32_t> hashes, bool declare_position = false, bool end_site = false,
                                bool whole_light = false) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.forward_hashes.insert(internal::runtime.forward_hashes.end(), hashes.begin(), hashes.end());
  if (declare_position) {
    internal::runtime.position_hashes.insert(internal::runtime.position_hashes.end(), hashes.begin(), hashes.end());
  }
  if (end_site) {
    internal::runtime.end_site_hashes.insert(internal::runtime.end_site_hashes.end(), hashes.begin(), hashes.end());
  }
  if (whole_light) {
    internal::runtime.whole_light_hashes.insert(internal::runtime.whole_light_hashes.end(), hashes.begin(), hashes.end());
  }
}

// The sun draws in the game's form, after Install and before PatchForwardShadows (a test arm: forward_shadows.hpp): those on the
// whole light (SunDraw::whole_light) take t49 at their own shadow's end, `skins` (shadows-off builds) twice on their translucency
// lobe, its two reads of the sun's colour.
inline void PatchSunAsGame(std::span<const uint32_t> skins) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.whole_light_hashes.clear();
  for (const uint32_t hash : skins) internal::runtime.shadowless_lobe_reads.insert_or_assign(hash, 2u);
}

// The forward shaders `hashes` also built with the shadow on the whole of the sun's light (Patch's end_site and shadowless), beside
// what the game gets (its own bytes for one that PatchForwardShadows does not patch), under its rule of SetForwardSunReads where it
// has one: late_light.hpp's draw in full shadow. A solid thing's writes its surface too (surface_export.hpp).
inline void KeepWholeLight(std::span<const uint32_t> hashes) {
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.twin_hashes.insert(internal::runtime.twin_hashes.end(), hashes.begin(), hashes.end());
}
// One of them (empty: none). A build stays where it is once it is made.
inline std::span<const uint8_t> WholeLight(uint32_t hash) {
  const std::shared_lock lock(internal::runtime.mutex);
  const auto twin = internal::runtime.whole_light_twins.find(hash);
  return twin != internal::runtime.whole_light_twins.end() ? std::span<const uint8_t>(twin->second) : std::span<const uint8_t>();
}

// Patch's `reads` for those of `hashes` that PatchForwardShadows patches on the whole light and for KeepWholeLight's builds. `reads`
// stays the caller's.
inline void SetForwardSunReads(std::span<const uint32_t> hashes, std::span<const SunRead> reads) {
  const std::unique_lock lock(internal::runtime.mutex);
  for (const uint32_t hash : hashes) internal::runtime.sun_reads.insert_or_assign(hash, reads);
}

inline void Uninstall() {
  renodx::utils::pipeline::UnregisterOnCreateCallback(internal::OnCreatePipeline);
  renodx::utils::command_action::Unregister(OnSunDraw);
  renodx::utils::command_action::Unregister(OnFoliageOrder);
  renodx::utils::command_action::Unregister(OnThinDraw);
  thin_installed = false;
  installed = false;
  const std::unique_lock lock(internal::runtime.mutex);
  internal::runtime.objects = {};
  internal::runtime.bound_tint.Reset();
  // Install's and PatchForwardShadows' lists with them: a retained DLL's next attach fills them again, not twice.
  internal::runtime.sun_hashes.clear();
  internal::runtime.shadowless_lobe_reads.clear();
  internal::runtime.ambient_final_sites.clear();
  internal::runtime.forward_hashes.clear();
  internal::runtime.position_hashes.clear();
  internal::runtime.cloud_hashes.clear();
  internal::runtime.end_site_hashes.clear();
  internal::runtime.whole_light_hashes.clear();
  internal::runtime.sun_reads.clear();
  internal::runtime.twin_hashes.clear();
}

}  // namespace twattila::screen_space_shadows
