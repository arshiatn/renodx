# RenoDX — Ryse: Son of Rome (CryEngine 3, DX11)

The game has no HDR option; RenoDX outputs HDR10/scRGB through a swap chain proxy.

## Next release: notes draft

- Changed: at the first start RenoDX turns off ReShade's own add-ons **Generic Depth** and **Effect Runtime Sync**, once, from the
  next game start on. RenoDX uses neither, and Generic Depth costs a little speed. ReShade effects that need depth (MXAO, ray-traced
  GI) need Generic Depth: turn it on again on ReShade's Add-ons page and restart; it then stays on. (Not run in game.)
- Fixed: with Ray-Traced Reflections or Specular Occlusion on, path-traced bounce light no longer loses the sun, the sky and surface
  colours out of view. (Not run in game.)
- Fixed: with either of them on, Path-Traced Ambient no longer goes black while Steady Bounce Light is off. (Not run in game.)
- Removed: **Lean ReSTIR reuse**, **Near ReSTIR reuse**, **Bounce History Check** and the Own ReSTIR step of **Reflection Reuse**. NVIDIA's
  ReSTIR GI, already the default, does their work. On a card without room for it bounce light has more noise, and the bounce's number
  of rays counts again. (Not run in game.)
- Changed: **Reflection Reuse** saved at **Own ReSTIR** goes to Off. (Not run in game.)

## Rendering modes

| Mode | What it does |
|---|---|
| SDR | The game's native tonemapper (Hable / Uncharted 2 filmic) and color chart, scaled by Paper White. |
| HDR (Extended) | Default. UC2 Extended (Musa/Jon) on the game's Hable: Hable up to its knee (third derivative root), its tangent above it, per channel (Hue Correction, fix29-41, removed in fix42: it moved hues by 0-3 degrees, the knee is low and the tangent above it keeps the channels' ratios); above 1 each channel rolls off to Peak on its own (Neutwo, fix32), as SDR clips each channel, so bright fire gets a yellow / white core. Until fix31 the brightest channel rolled off and the color kept its saturation: bright fire stayed a flat salmon orange ([1, 0.47, 0.25] at its core; PsychoV31 [1, 0.87, 0.77], SDR white). No "colors from SDR" since fix28 (below). |
| HDR (PsychoV31) | PsychoV31 replaces Hable, anchored on Hable's mid gray. Exposure, bloom, saturation / color balance, sun shafts and the color chart stay. Falls back to target-only, then Extended, where V31 returns black. |
| HDR (PsychoV35) | Recommended (2026-11-12). Musa's custom PsychoV35 (`twattila/psycho_test35.hlsli`, shared with Attila and WH3) with its own sliders (`v35_*`) and **Hue Clip Emulation** (`twattila/psycho35.hlsli`, `psycho35_settings.hpp`), anchored on Hable's mid gray; Hue Clip Emulation (default 80) toward Hable on each channel, clipped; V31's highlight and fire hue shifts not used. Contrast 1.15, Shadows 1.35, Saturation 1 by default (rows, Reset, Recommended; shared.h RYSE_V35_*): the game's grey within 4.8 % at 0.05 - 15 nits and its chroma within 4.7 %, Musa's own 2.05x the game's grey at 0.1 nits (test/tw_ryse_tonemap, level B: assumed time-of-day constants; the frame trace logs tonemap00's PER_BATCH for level A). Hue Clip default from test/tw_psychov35 part 5 (WARP): its kind of stock curve on the scene, PsychoV35 right after, the OkLab hue error against the per-channel SDR clip where it clips; not measured on this game's own chain (Hable on each channel). Built only, not run in game. |

**Removed in fix28: "colors from SDR" (Extended).** Until fix27, Extended pulled its color toward SDR's:
`MatchSDRColor` scaled the SDR color (Hable, saturated) to the HDR luminance and kept the HDR color only for
the light HDR adds (`hdr_share = max(1 - y_sdr / y_hdr, the share that keeps the scaled SDR color below
Peak)`), then `renodx::color::correct::HueOKLab(color, sdr_display, y_sdr_display / y_color)` matched SDR's
displayed hue (after shafts, chart and the 2.2 emulation) for SDR's share. Why removed: SDR clips each channel
at white, so bright fire turns yellow / white there; pulling HDR fire toward that, with the mix changing fast
across a flame, looked broken (tester; PsychoV31's fire was fine). The same step was in Expeditions: Rome's old
Extended (also removed). To bring it back: restore those two steps in `tonemap00` (`ApplyExtended(untonemapped,
sdr, peak)` with `sdr = saturate(FilmCurve(untonemapped))`, both in the Extended branch and the PsychoV31
fallback), as in the fix27 zip.

```hlsl
float3 MatchSDRColor(float3 sdr, float3 hdr, float peak) {
  float y_sdr = renodx::color::y::from::BT709(sdr);
  float y_hdr = renodx::color::y::from::BT709(hdr);
  if (!(y_sdr > 0.f && y_hdr > 0.f)) return hdr;
  if (y_hdr <= y_sdr) return sdr;
  float3 scaled = sdr * (y_hdr / y_sdr);
  float3 need = max(scaled - max(peak, hdr), 0.f) / max(scaled - hdr, 1e-10f);
  float hdr_share = max(saturate(1.f - y_sdr / y_hdr), saturate(max(need.r, max(need.g, need.b))));
  return lerp(scaled, hdr, hdr_share);
}
// Extended branch, after GammaSafe(ApplyShaftsAndChart(ApplyExtended(untonemapped, sdr, peak), shafts)):
float3 sdr_display = renodx::color::correct::GammaSafe(ApplyShaftsAndChart(sdr, shafts));
float y_color = renodx::color::y::from::BT709(color);
color = renodx::color::correct::HueOKLab(
    color, sdr_display, (y_color > 0.f) ? saturate(renodx::color::y::from::BT709(sdr_display) / y_color) : 1.f);
```

HDR: sun shafts and lens flares use the stock screen blend (base + s x (1 - base), encoded) with
(1 - base) replaced past 0.5 by a C1 exponential tail that never reaches 0 (`RyseScreen`). The stock
saturate made a flat plateau at white and a crease where the HDR image passes 1: near the sun the
HDR bloom showed as a half circle with colored fringes (R, G, B crossing 1 at different radii; gone
with bloom off). Shaft values past 1 are saturated as stock (unclamped they pushed edges in front
of the sun to Peak). The 16³ color chart is applied as stock in the SDR range; colors past 1 are
normalized by their max channel, graded and scaled back. sRGB-on-2.2 display emulation, gamma 2.2
encoded.

HDR effects:
- Sun shaft highlights (always on in both HDR modes since fix24; a toggle in fix21-23): the stock saturates the shaft value; near
  the sun it passes 1. The luminance of the part past 1 is added in the pixel's own (SDR's) hue,
  rolled off (Neutwo) into the headroom left below Peak (`RyseAddLight`). fix10 added it per channel:
  the excess was red only -> orange sun area. Sun Shafts HDR toggle until fix13, always on fix14-20.
- Upgrade aspect tolerance 0.03: the game rounds its reduced targets down (2960x1665 -> 1480x832,
  740x416); with an exact match those stayed 8-bit at DLSS sizes like 77% (2960x1665) and 58%
  (2224x1251), so the sun shafts' quarter target clipped at white (fix20 test, debugForClaude11).
- Lens flares HDR was tried (fix10/11) and removed: each flare sprite (AC3155D8, BE5D77E6, 92DFB7F1,
  3468E47B) goes through its own filmic curve x(ax + b) / (x(ax + 1.7) + c) and is saturated; no
  visible change in game.
- Sun Glow (fix36, Extra slider) was tried and removed (fix37, ATN: doesn't look good). ATN saw the sun stay at
  203-250 nits whatever Peak / Exposure / Highlights (chapter 3, debugForClaude37): the sky dome's sun (0x74F62697, 18)
  is under an opaque sky texture (0x1C896707, about 0.2) and the shafts' mask is full around the sun, so the screen
  blend pins it near white. It added, as light, what the blend cuts off past white (decode(max(base + s, 1)) -
  decode(max(screen, 1))).
- Video variants 0x0ABA0C5A (YUV) / 0x67F12AF3 (YUVA) are Scaleform's multiply mode (lerp(1, video, alpha), then
  multiplied with the screen): a factor, not a color, so stock (no Paper White gain, no ITM).
- Film Grain HDR was tried (fix10-12) and removed (not faithful: it moved the overlay's white to Peak).
  Grain is the stock overlay up to white.
- Video Highlights (slider, default 0): inverse tone mapping (ITM) of the 8-bit SDR videos; luminance
  above mid gray stretched so video white reaches lerp(1, Peak, amount). Video Dithering (On, only with
  Video Highlights above 0): 1 code value of interleaved gradient noise before the stretch.
- Sharpening defaults to 0 (the game's own = 1).
- Chromatic Aberration (default 0, 0-2; 1 = amount 12, 2x the game's r_FlaresChromaShift 6, key
  chromatic_aberration_strength): the game's full-screen one, rebuilt in the post pass (after
  TAA / DLSS). The game's CA_Sharpening pass (0xC53CE326, PostAA, psParams.x = r_ChromaticAberration,
  run only above 0; the game ships 0): red sampled at (uv - 0.5) x (1 + 2 x amount x PS_ScreenSize.zw)
  + 0.5, blue at (1 - ...), green in place. The lens flare red shift (vLensOpticsParams.w =
  r_FlaresChromaShift, 6) is stock.
- UI gain: the Paper White-UI gain (RYSE_ENCODED_SCALE) is applied at the post pass's output, not at the
  tonemap: the TAA / DLSS history then does not change while the UI slider moves (objects flickered
  brighter/darker while dragging it). The tonemap, SMAA and TAA run at Paper White = 1; the upscale
  reads the scaled post output.

Config files: the game has a cvar whitelist (code at +0x1594B40..+0x15967AA, which also prints the
"[Warning] Unknown command: %s" for everything else). Allowed: the 14 sys_spec_* groups (ObjectDetail,
Shading, VolumetricEffects, Shadows, Texture, Physics, Animation, PostProcessing, Particles, Sound,
Water, GameEffects, Light, TextureResolution; 4 = very high, the PC maximum; all accepted in game),
r_MotionBlur, r_PostAASharpening, r_VSync, r_MultiGPU(_TemporalAAMode), r_FullscreenWindow,
r_FullscreenPreemption, r_NumBackbuffers, r_overrideDXGIOutput/Adapter, cl_fov, cl_sensitivity,
cl_bobHud, sys_MaxFps, sound volumes and a few commands. The other cvars (e_ShadowsMaxTexRes default
1024, r_TexMaxAnisotropy default 8, e_LodRatio, e_ViewDistRatio, r_SSReflections, ...) are registered
but only settable from code (IConsole +0xB0 GetCVar; ICVar +0x10 GetIVal, +0x20 GetFVal, +0x28
GetString, +0x38 Set(int), +0x40 Set(float)).

## Shaders

| File | Pass |
|---|---|
| `tonemap00_0xB9B672AA` | HDRFinalPass: auto exposure, vignette, bloom, color balance, Hable, sun shafts, color chart. |
| `smaa00_0xF2D692D1` | SMAA neighborhood blending, signed (wide-gamut negatives pass). |
| `taa00_0x121C45E4` | TAA (SMAA 1TX style). |
| `post00_0xD0B247FF`, `post01_0xB022AFEA`, `post02_0xC3A469C1`, `post03_0xCC6DF78E` | Film grain, with or without sharpening and lens flares (red-channel shift). `post.hlsli`. Texel offsets (sharpening taps, lens flare shift, chromatic aberration) from t0's size, not PS_ScreenSize: the DLSS addon draws this pass again at the display size with the render size there (7x too strong at 14%, fix25). |
| `upscale00_0xCD8548F6` | Native upscaling (Rendering Resolution below 100%). |
| `mb00_0x799A5EB8` | Motion blur velocity pack (its own target; the TAA's velocity is untouched). Camera part (static scenery at that depth) and object part (object velocity minus it) scaled apart, before the stock length limit. With DLSS / DLAA on, objects past the game's 32 m blur by the camera alone, as in the game (`motion_blur_range`). |
| `dof00_0x910E0E0C` | Depth of field composite (before the tonemap). Depth of Field slider. |
| `skin00_0xEDDDA22B`, `skin01_0xAF8CB4F0` | The skin's light blurred (across, then down onto the picture). Only with Natural Skin Light: Burley's curve in the second, a small bell its outer points read in the first (`skin_curve.hlsli`). |
| `shafts00_0x4DFAE399`, `shafts01_0xF1FCED4E` | Sun shafts mask (sky depth x 1.32 x (r + g + b)) and radial blur (run twice). Stock, saturated: their quarter-size RGBA8 targets clamped to 0-1; upgraded to FP16 (back buffer aspect) the mask passed 1 far and the shafts were about 4x larger and blinding, also in SDR (ATN, fix22). |
| `video00_0x37ABF6CF`, `video01_0xC1F889A4` | Scaleform YUV / YUVA videos (8-bit planes, BT.601 limited), shown at Paper White; Video Highlights. |

RGBA8 / BGRA8 / RGB10A2 render targets at back-buffer aspect are upgraded to FP16 at creation
(no hot swap): CryEngine copies between them and the back buffer (CopyResource), which needs
the same format on both sides. The game reads the post-tonemap frame through UNORM views
(SMAA, sharpening: encoded) and sRGB views (TAA, upscaling: linear). FP16 views have no
hardware sRGB decode, so the TAA and the upscaler decode by hand, filtering after decoding
like an sRGB view. Other stock passes that used sRGB views now see encoded values.

The game renders into a persistent FP16 clone of the back buffer
(`swapchain_proxy_compatibility_mode = false`): menus draw over the last frame, and an in-place
scRGB conversion at Present was applied again every frame (black or posterized menu, overlay trails).
Main menu black (windowed), frozen after alt-tab (fullscreen): RenoDX makes the swap chain flip
model, where Present unbinds the back buffer from the pipeline (the game's blt model kept it bound).
The menu binds its back buffer once and keeps drawing, so after the first Present it drew into
nothing; an alt-tab rebinds it for one frame. Gameplay rebinds every frame. At the first draw after
each Present, if the game's last binding was the back buffer and nothing is bound, it is bound again;
back buffer binds (current or older, kept after a resize) go to RenoDX's FP16 clone of the current
one, which the proxy presents. Logged as `[Ryse] back buffer unbound by Present ...`.
Not yet seen in game.

## Hotkeys (fix27)

Polled at Present (GetAsyncKeyState) while the game window is in front; not saved, all shown again at
the next start.

- F6 or Caps Lock: HUD. The draws of Scaleform's text (`0x96675B77`) and flat shapes (`0x1B59F534`, in
  OnDrawUi / OnDrawIndexedUi) are skipped, so the menus are hidden too; since fix32 not the execution skull (the
  largest flat shape), which only F5 hides.
- F7 or Tab: execution highlights on enemies (yellow / blue). Since fix33 every pixel shader with `VisionMtlParams`
  in its constant buffers, found when the game creates it (OnInitPipelineHighlights, logged as "[Ryse UI] Execution
  highlight shader"): seen `0xD2063417` (body), `0xF495DD17` (head), `0x6B40240A` (fix32 missed it); the shader
  cache's permutations are not readable offline (CryEngine's packed format), so the name decides.
- F5: the execution skull above enemies (not the key above Tab: the game's command key; not F8: Print on some
  keyboards). It is the largest
  `0x1B59F534` draw: 3744 indices far to 4401-4539 near at 4K, every other HUD shape at most 3219.
  Draws from 3500 indices are skipped, the cut scaled by (back buffer height / 2160)^0.23 (the skull's
  growth with size; untested below 4K). Found with the F9 logger (`RYSE_UI_DRAW_LOG`, off).

## Verification

No shader compiler was available, so the HLSL was translated to C++ (HLSL-like vector
shim) and compared against the translated 3Dmigoto originals on random inputs:
tonemap SDR, sharpening/grain/lens SDR, SMAA blend, videos: bit-identical. TAA and upscale
vs the originals with emulated sRGB views: max difference 1.9e-6 / 0. Extended: monotonic,
never darker than SDR, no NaN/Inf (Neutwo and V31 were stand-ins there). The addon passed a
g++ syntax check against stub headers. In game (Oct 4 build): gameplay correct in HDR; the
main menu was black/posterized (fixed above, not yet seen in game).

## Known limits

- Two tonemapper permutations among the 6421 shaders the game ships (0xB9B672AA, 0xC3970136), both replaced.
- Untested: UI gamma (Scaleform), supersampling and Native Upscaling off paths, other AA
  permutations, the color chart behavior past white in HDR, stock passes that read sRGB views.
- DevKit together with this add-on hangs at start unless this add-on loads first (file name
  sorted before the DevKit's, e.g. `0renodx-rysesonofrome.addon64`, `1renodx-devkit.addon64`).
- Rendering Resolution 50% + Supersampling 1.5x: black scene with an engine error
  ('$StereoL' render target vs depth surface size). Same without the add-on (game bug).
- `0x437BA5AF` is the composite of the game's screen-space reflections: not replaced, nothing to do there.
- Extra sliders: Bloom, Vignette, Sun Shafts, Lens Flares, Chromatic Aberration, Film Grain,
  Sharpening (default 0), Motion Blur (Camera), Motion Blur (Objects), Depth of Field, Video Highlights
  (+ Video Dithering) (HDR only).
fix34: both Recommended presets set Bloom to 0.5 (ATN).
fix38: less CPU. Back buffer binds: the game's every render target bind compared its target with the back buffers under
a mutex; now lock-free copies (back_buffer_fix::back_buffers, at most 16, the oldest earlier ones dropped; the
immediate context and its last binding atomic): the mutex only when the back buffer is bound. A new resource checks the
same copies before locking. The HUD / execution skull / highlight draw events are registered only while one of them is
hidden (F5 / F6 / F7, Caps Lock, Tab), else every draw went through them. Debug logging (DEBUG_LEVEL_0) off.
fix39: PsychoV31 sliders as Tales / Attila: Highlight / Shadow Contrast, Flare, Dechroma, Gamut Compression + Mode, and
under "Fire too pink, too orange or too pale?" Highlight Saturation (1), Highlight Hue Shift (0), Highlight Saturation
Shift (0) toward the game's SDR (Hable, clipped). Output SDR + Auto (default), Video AutoHDR tooltip as Attila's,
About: credits, Ko-fi and NexusMods (nexusmods.com/rysesonofrome/mods/59), section titles coloured. psycho_test31.hlsli:
ShiftSaturationToward / FitToTargetGamut (ATN's additions, as Attila's copy).

fix40: PsychoV31 Highlight Hue Shift default 0.08 (ATN; Reset and the presets too).

fix41: fire controls (ATN: some fires too yellow, some pink; dim fires did not react to the three fire sliders: V31's
Highlight Saturation / Dechroma reach full strength only ~2.75 decades above mid gray, and the Highlight Hue Shift's
target, Hable's hue, equals ours below SDR white). Dechroma moved under "Fire too pink, too yellow or too pale?". New
there: Fire Hue (-1 to 1, 0 off: warm colors turned up to 30 degrees, redder / more yellow) and Fire Hue Focus (0 to 1:
pink and yellow pulled toward orange, OkLCh 55 degrees); both on the screen's colors after the game's color chart
(AdjustFireHue in tonemap00), warm hues within 70 degrees of orange (none past 100), from mid gray (full from Paper
White), saturated colors only; PsychoV31 only. PsychoV31 Last (experimental, ATN's theory): the sun shafts and the color
chart on the untonemapped scene (colors past 1 normalized as for the chart), PsychoV31 after them; off = as before.

fix42: Extended's Hue Correction removed (ATN: no visible effect): the per-channel UC2 Extended moves hues by 0-3 degrees
(standard Hable constants: skin +1.7, dim fire +2.0, fire at 1.2 +2.7, mid orange -2.5), its knee is low (0.40) and
the tangent above it keeps the channels' ratios; bright fire's yellow core comes from the per-channel shoulder above 1,
which ran after it anyway. Setting, field and the About line's "Hue Correction as in Musa's Batman" gone; the result is
Hue Correction 0 (clamped at 0 as before).

fix43 (ATN): PsychoV31 Last removed. Game Shadows (experimental) under Gamut Compression Mode. The fire line yellow, with
two buttons: Default (Dechroma 0.41, Highlight Saturation 1, Highlight Hue / Saturation Shift 0, Fire Hue -0.05, Fire
Hue Focus 0.75: also the sliders' defaults, Reset and both Recommended presets) and Less Red (Fire Hue 0.05, Focus
0.70). Extended has its own Fire Hue / Fire Hue Focus (ext_fire_hue / ext_fire_hue_focus, default off) under a yellow
fire line. Both Recommended presets keep Bloom at 1. Section titles in one colour (Attila's green), Output and About
their own.

fix44 (ATN): fire buttons Option 1 (Default: Highlight Hue Shift 0.03, Highlight Saturation Shift 0.10, Fire Hue 0,
Fire Hue Focus 0.50, Dechroma 0, Highlight Saturation 1; the sliders' defaults, Reset and the Recommended presets) and
Option 2 (0.11, 0.07, -0.05, 0.75). Extended (its fire also yellow / green / pink against SDR's): its own Highlight Hue
Shift / Highlight Saturation Shift (ShiftHighlightHue toward Hable clipped, on Extended's result) with Fire Hue / Focus
and the same two buttons and defaults. Recommended (Less Post Processing): Sharpening 0.25; new Recommended (Less Post
Processing, Vanilla-like Shadows): the same with PsychoV31 Flare 0.41.

fix45 (ATN): presets renamed Recommended (was Less Post Processing) and Recommended (Vanilla-like Shadows): Shadows 0.75,
Flare 0.25; Depth of Field 2 in all three Recommended presets (Reset keeps 1).

fix46 (ATN): Recommended (Vanilla-like Shadows) renamed Recommended (with Deeper Shadows).

fix47 (ATN): Fire Hue / Fire Hue Focus labelled Fire Hue (OkLCh) / Fire Hue Focus (OkLCh) (AdjustFireHue turns the
OkLCh hue; Highlight Hue / Saturation Shift are OkLab too but keep their names, as in the other games).

fix48 (ATN's batch, untested in game): **Ambient Occlusion** (Game's SSDO / GT-VBAO, AO Radius / Strength / Thickness /
Quality / Directions; default Game's): the SSDO pass (ssdo00 0xD1106E8B, half resolution; decompiled from the DevKit
dump, bit-identical to the game's on WARP with GT-VBAO off) runs the visibility bitmask (ssdo_bitmask.hlsli on
twattila/bitmask.hlsli) on its own linear depth and normals in its camera space, and hands the game what its SSDO
does: the direction toward what covers the pixel (world space, through SSDO_CameraMatrixInv) and the amount, in the
units the tiled lighting (cs 0x897232B5, t5) turns into ambient (1 - 0.35 x amount x SSDOParams.z, at least 0.3), light
and reflection occlusion; the terrain's large-scale LSDO is added as the game's. Positions from depth texel centres,
off-screen samples skipped. WARP (tools\ryse\warp_ssdo): open floor 0.03, the floor in front of a wall 0.19 -> 0.05
over a metre, pointing at the wall; the wall's foot pointing at the floor. **Contact Shadows** (0-1, Length, Thickness;
default off; contact_shadows.hpp): before the tiled lighting, the sun's slice and channels from its light list (t32,
lightType 8: 0x52C5E001), then a full-screen march toward the sun through its linear depth (0x52C5E002 / 0x52C5E003,
its own camera constants: far-plane corners) max-blended into the shadow mask's slice 0 (1 = shadow), in the addon's
own context state. WARP (tools\ryse\warp_contact): the floor beside a 0.5 m pole in shadow, farther floor, the other
channels and slice 1 untouched. Not yet: SSR (the tiled lighting reads the game's SSR at t6: a hierarchical march could replace it).

fix49 (ATN's batch, untested in game): **Light Bounce** (GT-VBGI; Light Bounce 0-2, default 0 = off, Radius, Quality,
Directions, Resolution, Multi-Bounce, Denoiser; light_bounce.hpp): after the tiled lighting (on_drawn of cs
0x897232B5), the Total War games' Light Bounce passes (twattila/light_bounce_*.hlsli: prepare + levels, visibility
bitmask trace, temporal resolve, edge-aware denoiser, apply) on Ryse's G-buffer (light_bounce.hlsli: positions from
PER_BATCH's far-plane corners x the linear depth t0, world normals t1 into a view space of the frustum's axes, albedo t3
squared, the last frame's PER_BATCH for the history's reprojection), the lit HDR scene (u1, copied) as the light, the
bounce x albedo added to u1 through a render target view, in the addon's own context state. AO Thickness is the
occluders' thickness. GPU test (tools\ryse\light_bounce_test.cpp: floor + red-lit wall, 30 frames): the floor at the
wall's foot 0.10 -> 0.49 red (green 0.11), near the camera 0.101, the sky untouched, the game's compute bindings back.

fix50 (ATN's batch 2, tested in game: Ryse's first combat, DLSS + FG): **Sun Shadow Softness** (Contact Shadows
section, 0-5 degrees, default 0 = the game's filter): contact-hardening sun shadows (PCSS,
twattila/pcss.hlsli, now with a Texture2D version) in the sun shadow mask's cascade passes
(sunshadow00-04: 0xE9264ADE, 0xB5DC6E36, 0xF2B4EF30, 0xF864A048, 0xF81C7168; CryEngine draws each cascade into the
mask with a rotated 12-tap kernel, found with the one-frame trace: the five cascade draws before the tiled lighting,
the far cached 16384 map 0x10C1DA12 keeps the game's filter). The blockers' depth around the receiver, the penumbra
the sun's size makes across the gap, then a filter that wide (1-32 texels). The cascade's world scale comes from its
screen-to-shadow basis (sun_shadow_pcss.hlsli: CryEngine's vWBasisX / Y / Z are the screen's pixel steps and corner ray
in the cascade's space; the orthographic map's u and v rows are orthogonal with equal length in camera space, which
gives the field of view's tangent, then texels per unit of depth), so every cascade gets the same world-size penumbra.
In game at 3 degrees (an overcast scene): railing shadows on the floor softer, no acne or seams; 45 -> 43 fps.


fix51 (ATN's batch 3, untested in game; the helper GPU-tested): **Ray tracing (Experimental)**, section "Ray Tracing
(Experimental)": Ray-Traced Sun Shadows (softness 0-3 degrees), Ray-Traced Light Bounce (rays, range) and Path Tracing
(bounces) through the Total War helper (renodx-tw-dlaa64.exe, D3D12\D3D12Core.dll next to the addon; restart after
turning on; ray_tracing.hpp, twattila/rt_core.hpp). The scene: every G-buffer draw (three RGBA16F targets and the depth)
streamed out through the game's own vertex shaders (alpha-tested foliage with its UV, tested against its diffuse alpha;
characters every frame), the camera from VS PER_FRAME's uploads. Before the tiled lighting each pixel's world position
(from the linear depth) and the sun go to the helper; the traced sun goes into the sun's shadow mask with the contact
shadows (the darker; their screen-space march steps aside while the rays run), the Light Bounce's trace goes through
rays (path traced when on).

fix52 (ATN's batch 4, untested in game; the helper GPU-tested): **Ray-Traced Ambient Occlusion** (restart; range,
rate: every pixel or a quarter) into the tiled lighting's directional occlusion (t5, which it reads as 1 - w x
SSDOParams.z): the darker of SSDO / GT-VBAO and the rays', through the contact shadows' pass (its second target).
**Ray-Traced Reflections** (restart; samples 1-8) in place of the screen-space ones: the tiled lighting blends them over
the probes as it does the screen-space reflections (t6: reflected light, the share of rays that met something), and the
game's screen-space trace (ps 0xE0B7E115) is left out while they run. The helper's G-buffer guides come from Ryse's
G-buffer (0x52C5E005: world normals, roughness 1 - gloss, the specular colour from its luma and chroma, the diffuse
colour), and the game's HDR scene at the end of the frame is kept for the next frame's reflections and paths
(0x52C5E006). Path Tracing also bounces the reflections' rays. Fix: path-traced rays that met what last frame saw took
black light (no scene colour was kept). helper21 (in the zip): the last zip's helper19 stalled each request (its
partitioned TLAS, now off); ReSTIR GI for Path Tracing (about a quarter of the noise). Needs DLSS addon v115 for the
Light Bounce with the raised light limit (below).

fix53 (ATN's batch 5, untested in game; the helper GPU-tested): helper22 (in the zip; bridge v11): ReSTIR GI v2
(compared with Embark Studios' kajiya, MIT / Apache 2.0, not copied: a light switched on or off shows within 3
frames), the partitioned TLAS fixed and on again.

fix54 (draft, 2026-11-15, built only, not run in game; DLSS add-on v116 draft): the fast draw dispatch
(both add-ons opted in; off while the DevKit or an older partner build is loaded, the log says so); one constant mirror
for both add-ons (cross_addon, its events once); a red full-download note on General and Ray Tracing while
renodx-tw-dlaa64.exe is missing, a GitHub (Downloads) button; an **SDR (monitors without HDR)** preset, applied on a
first start with Output Auto on a display without Windows HDR; ray tracing installs only with the helper beside the
add-on; the output decided at each new swap chain and GPU resets handled as in the Total War add-ons (device_loss).
Builds against bridge v32. The release must carry, from one commit: both add-ons, renodx-tw-dlaa64.exe built from the
same commit (no older helper: the shipped helper22 speaks bridge v11), D3D12\D3D12Core.dll with AGILITY_SDK_LICENSE.txt
(the helper's ray tracing), nvngx_dlss.dll (DLSS; 310.5 or newer for presets M / L), for frame generation Streamline
2.14.16 (sl.interposer.dll, sl.common.dll, sl.dlss_g.dll, sl.reflex.dll, sl.pcl.dll) with nvngx_dlssg.dll, the licence
files (RENODX_LICENSE.txt, NVIDIA's, Agility SDK's).

fix55 (draft, 2026-11-15, rym_ merge round, built only, not run in game): **one add-on** (ATN's decision): the DLSS
add-on (`rysesonofrome_dlss`, v116 draft) moved into this folder: its addon.cpp is `graphics.hpp`
(`rysesonofrome::graphics`, Install after this add-on's attach, Uninstall before its detach, so every event and
command_action callback keeps the order the two add-ons had by name), its headers and shaders (0x52594501-08;
Tales' in-process frame generation shaders 0x7A1E0D40-42 dropped 11-16: Ryse's FG is the helper's) beside this
add-on's; its notes in `README_DLSS.md`. The `renodx-rysesonofrome_dlss.addon64` target is
gone (and from step 3 this target no longer links NGX). Settings keep their keys and sections: the HDR rows in the renodx
section, the anti-aliasing / frame generation keys in `[Ryse AA]`, the game settings in `[Ryse Game Settings]`. An old
`renodx-rysesonofrome_dlss.addon64` next to this one would run everything twice: the install renames it aside
(`tools/tw/install/tw_install.py`, `.retired-<time>`), and without it this add-on stays off and names the file to delete
(`twattila/old_addon_files.hpp`, every game). An older file of the add-on itself (`renodx-rysesonofrome-v1.01.addon64`) must be
deleted before the new one goes in: ReShade starts only one RenoDX add-on, the first by name, which can be the old one; the new
one can then only name it in ReShade's log. Pages as the Total War add-ons': **Settings Mode** is HDR & Effects
/ Graphics 1 of 2 / Graphics 2 of 2; Graphics 1 of 2 holds Anti-Aliasing and Upscaling (DLSS, frame generation, Reflex,
their status, with Advanced the diagnostics and debug buttons: the overlay's top half), Ambient Occlusion, Contact
Shadows, Light Bounce and Ray Tracing; Graphics 2 of 2 the game's settings above its High with their presets, the
Experimental ones and Audio. The DLSS overlay's own tab is gone. Simple / Advanced is its own row, Options
(`SettingsAdvanced`, every page): a saved Advanced (Settings Mode's 1, or the overlay's `[Ryse AA] SettingsMode` 1)
moves there once, and Settings Mode starts on HDR & Effects.
**Helper route** (as the Total War games and Shogun 2): the AA modes run in renodx-tw-dlaa64.exe beside the add-on
(`twattila/dlaa_bridge.hpp`, `upscaling.hpp`) in place of the in-process NGX D3D11 path (`ngx_backend.hpp` gone): the
preparation pass's colour, depth (turned to 0 near) and motion go into the bridge (`upscale_inputs`), the helper's DLSS /
DLAA, FSR or XeSS (`[Ryse AA] Upscaler`) evaluates, its result comes back (`upscale_output`, `twattila/upscale_output.hlsli`) for the copy and
the post pass as before. Ray Reconstruction (Experimental, `[Ryse AA] RayReconstructionPreset`: Off, Default or F; off by default) from the ray
tracing's guides while a ray-traced effect is on, the colour linear (DLSS Input, After, Square Root: its square root). Frame generation is the helper's
(`twattila/frame_generation.hpp`; DLSS, FSR or XeSS, `FrameGenerationMethod` Auto; HUD recomposition, its preset, Reflex
through `twattila/reflex.hpp`) in place of Streamline in process, Tales' keys kept (FrameGeneration,
FrameGenerationMultiplier, ReflexBoost, FrameGenerationFrameLimit); it starts without a restart. The bridge is the
upscaler's output size while it upscales: the rays at the render size in its top-left (`ray_tracing.hpp`
`depth_at_render_size`, the traced reflections copied out for the lighting), the kept HDR scene in its own texture until
the next trace. Without the helper (the HDR-only download) the AA mode stays Off (the game's TAA), the rows hidden, the
download note shown; no wait. Not the same as before: the helper's DLSS measures exposure itself (the in-process path
gave 1) and picks its model from the sizes (Custom below 100%).
**Ray Tracing rows at Attila's parity** (all Experimental, off by default, their keys Attila's): the **RT/PT** button
(Attila's values in this section's rows: sun shadows at 0.8° softness, ray-traced AO, the Light Bounce on and ray-traced
with path tracing, 1 ray a texel, 50 m, 1 bounce, reflections with 1 sample, NRD; Ray Reconstruction F where DLSS runs
without it), **No RT/PT (Recommended)** and **Reset**; the ray tracing denoiser (`RayTracingDenoiser`: built-in or NRD,
with an AA mode on), Rays a Pixel (`RayTracingOutputResolution` with Match Output, and which effects take them), SHaRC,
Lean ReSTIR reuse and SER for the paths, Log Details and Record Ray Tracing Profile (tw_rt_profile.csv), and ray-traced
specular occlusion (`RayTracedSpecularOcclusion`, restart): the game's tiled lighting lerps its probes' reflection to its
screen-space reflections (t6) by their alpha, so without the traced reflections `rt_specular_merge` writes a t6 whose
lerp gives the probes times the occlusion (alpha 1 - occlusion x (1 - alpha), colour x alpha / that); with them the
rays already stand in for the probes where they meet something. Since 2026-11-18 (Attila's, built only) it works only
with another ray-traced effect on (sun shadows, AO, reflections, or the Light Bounce / Path Tracing with Light Bounce
above 0): alone it is off and greyed out, as with the row off (no ray tracing installed at launch, no guides, no Ray
Reconstruction); alone it started the whole ray tracing for itself. Without the helper the section shows its download note
alone. Not yet: the Debug View (Ryse has no hook for it before the data run shows where its tone mapper's output is).

fix57 (draft, 2026-11-15 night parity round, built only, not run in game): the non-TW skills audit's Ryse gaps.
**Time Each Pass (One Frame)** (Graphics 1 of 2, Advanced; `twattila/pass_timing.hpp`, the add-on's first draw hooks):
one frame's GPU time per pass and shader into `ryse_pass_timing.txt` next to the exe. **Scripted runs**
(`twattila/test_hooks.hpp`, log name `[Ryse]`): `RENODX_TW_SET` / `SHOT` / `PROFILE` (or the same lines in
`renodx_test_hooks.txt` next to the exe), clock from the first present; PROFILE is Record Ray Tracing Profile; SET's
`trace` key writes the `renodx_trace_now` file the present already polls for (the one-frame trace). Only the renodx page's
keys are reachable (the `[Ryse AA]` / `[Ryse Game Settings]` rows are drawn by `graphics.hpp`, not settings).
`RENODX_TW_CVARS=<name>=<value>[;...]` (shell or that file) sets console variables once the game draws its world, through
the console (system.cfg's lines come before the cvars exist), each logged: `sys_spec=1` for a Low run,
`r_ShadersLogCacheMisses=1`; the quality options then take them as the game's.
**Ray tracing**: the **Debug View** (Sun Shadows, Ambient Occlusion, Light Bounce, Reflections, Specular Occlusion, All;
saved as its row's item, All = rt_core's 9) drawn over tonemap00's output (its RGBA16F target at the render size) by
rt_core's `DrawDebugView`, tonemap00's on_drawn set only with the ray tracing installed (no replayed draw otherwise), and
the **Scene Test** with it; the rows Attila has and Ryse lacked: **Ray-Traced AO Rays** (`RayTracedAORays`, 1-8, default 2:
the rays as before), **Reflection Reuse** (`RayTracedReflectionReuse`: From ReSTIR GI with path tracing, Own ReSTIR),
**Ray-Traced Light Bounce Resolution** (`RayTracedLightBounceResolution`: the traced bounce at its own resolution, no
Checkerboard under rays, as Attila's), **AO under Ray Reconstruction** (`RayTracedAoReblur`: Light History as before, or
REBLUR). The **RT/PT** button writes the section's defaults, then the one list every game's RT/PT writes
(`twattila/rays_preset.hpp`, `graphics_page::RAYS_PRESET`; keys Ryse lacks are skipped), then Ryse's own keys (the Light
Bounce on and traced, Path Tracing, Light Bounce 1, ray-traced AO over the game's SSDO: no path-traced ambient here).
New from the list: the traced bounce at full resolution and Own ReSTIR reflection reuse. Left out: Path-Traced Ambient,
its Sky Apart and Kept Cube (nothing takes the game's ambient out of the tiled lighting; the two act only with it).
**Light Bounce**: Temporal Smoothing (on: as before), Checkerboard, Back-Face Rejection and Auto Thickness (Experimental,
off; the shared passes' constants). **Ambient Occlusion**: AO Auto Thickness for GT-VBAO (Experimental, off;
`bitmask.hlsli`'s occluders, as Attila's). **Texture LOD Bias on All Textures** (Experimental, off): the game's wrapping
trilinear samplers take the bias too. **Half-resolution particles** (Graphics 2 of 2, Experimental, in-game by default):
the game's `r_ParticlesHalfRes` (flags 0x30080: the console sets it; `r_ParticlesHalfResForce` is refused, 0x800000).
Tooltips without the maintainer's name; the full-download note names FSR and XeSS (`twattila/credits.hpp`'s).
tonemap00 includes `twattila/psycho_test31.hlsli` (Ryse's copy was the same function). Ryse's facts from the R0 data
run's `ReShade.log` (the game's requests as ReShade logs them, before the add-ons change the chain): 64-bit, ReShade
6.8.0 as `dxgi.dll`; three probe devices (`D3D11CreateDevice`, 6 feature levels) before the game's own (1 level, 11_0),
all Flags 0 (multithreaded); its swap chain from `IDXGIFactory::CreateSwapChain`: windowed, R8G8B8A8_UNORM, 3 buffers,
SwapEffect 0 (DISCARD: blt), Flags 0x2 (ALLOW_MODE_SWITCH), then `SetFullscreenState(TRUE)` and `ResizeBuffers` to the
display (the swap chain mod fakes the fullscreen); one deferred context. Tests: `test/tw_ryse_tonemap` (Rendering Mode
SDR against the game's bytes on WARP), `test/tw_device_loss` 3b (Ryse's chain and output hook).

fix58 (draft, 2026-11-16 rys_ round, built only, not run in game): **Skip the Game's Sun Shadow Maps (Experimental)**
(Ray Tracing, `RayTracedSkipSunShadowMaps`: Off / Past the Near Ones / All; acts live with Ray-Traced Sun Shadows on and
the ray tracing on at launch; `shadow_skip.hpp`). The game stops drawing its sun shadow maps and the rays alone shadow the
sun. Census of the R0 traces (`tools/nontw/ryse/r0/shadow_readers.py`: the bound maps against each shader's declared
slots): the sun has three cascades redrawn every frame plus the character's own map (all 8192, R16) and a kept far map
(drawn only when it moves); the 16384 atlas is the lights' shadow pool (torches, fires), not the sun's, and stays. The
maps' readers: the mask passes (sunshadow00-04, which the rays already join at the tiled lighting), the hair's blended
strands (six forward permutations sampling depthMapSampler0 / 1 themselves), the water's fog (ps 0x91A72BC2, one test at
its surface) and smoke and dust, in their vertex or domain shaders (corrected 2026-12-22: 312 + 44 of them in the packs,
ten in the traces); the eyes and the hair's first pass read the mask. Past the Near Ones leaves out the middle
cascade (72-80% of the sun's caster draws in the nine traces): near you hair, smoke, dust, water fog and what is out of
view keep the game's shadows. All leaves out every map but the kept far one: hair strands, smoke, dust and water fog lose
the sun's shadow, and things out of view cast none (the rays see only what is drawn on screen). Under the skip a frame without the rays' shadow draws
the maps again. Test: `test/tw_ryse_shadow_skip` (WARP: the game's five mask passes and the built ones, PCSS too, write
no shadow on a map cleared to 1, full shadow with a caster).
**Path-Traced Ambient (Experimental, off; RT/PT keeps it off)** with Attila's two sub-rows (Own Sky Rays, Steady Bounce
Light), live, with Path Tracing and the Light Bounce on. fix57's "nothing takes the game's ambient out of the tiled
lighting" was wrong: the decompile of cs 0x897232B5 takes its diffuse ambient from the probes alone (the lightType 1 loop:
DiffuseCubeArray t34 x the entry's colour and falloff, then x the SSDO and colour bleeding), so while the paths bring the
sky (Attila's gate: 150 frames of paths, last frame bounced) `ray_tracing.hpp` binds a one-layer black cube at t34 for the
dispatch (the raised light-limit cs takes the game's bindings too) and the Light Bounce's apply adds the paths' light x
albedo in its place; the probes' reflections (t33) and the eyes', hair's and particles' forward ambient stay the game's.
The paths' sky: `rt_probe_sky` writes the level's widest probe before the sun (the list's last frame entry) toward the six
axes into the sun texture's ambient cube (texels 3-8, zeros without the row). Ray-traced AO is off under it, as Attila's.
Test: `test/tw_ryse_path_ambient` (WARP: the game's and the raised lighting with only probe lights and their reflections
black give a lit scene with the game's cubes and exactly 0 in u1 and u2 with the black cube; with the reflections on the
black cube keeps them; `rt_probe_sky` picks the widest probe before the sun and writes zeros without a list).

fix59 (draft, 2026-11-16 fix round ryf_, built only, not run in game): **one method per effect**. Ray-traced AO in place
of the game's SSDO amount (`shader_injection.ao_method`, set at each present: Path-Traced Ambient, else the rays' AO once
they went into a lighting, else the row's SSDO / GT-VBAO; ssdo00 writes the SSDO amount 0 under it, LSDO and the direction
kept, and the contact shadows' pass adds the rays' amount onto t5's alpha). The lighting's own SSDO reflection occlusion is
left out while the traced reflections or specular occlusion are bound (a copy of PER_BATCH with SSDOParams.y 0). The
game's Indirect light (r_SSII) is off while the Light Bounce runs. Skip the Game's Sun Shadow Maps now really leaves the
draws out (command_action's bypass: rt_core replays every draw while the scene is traced, so a draw event's skip was
defeated: the R2 cost runs counted 862 draws in every state); the HUD / highlight / skull hotkeys likewise. Kept textures
no longer remade every frame (`std::addressof`, not ComPtr's releasing `&`). Video Highlights and Dithering only on an HDR
output. A saved DLSS becomes XeSS on Intel, else FSR. NVIDIA Reflex is its own row with any AA mode; the frame rate limit
shows on NVIDIA or under XeSS frame generation. Lean ReSTIR on by default (ATN). Characters Ray Tracing Range
(Experimental, off: rt_core's units_range). AA modes labelled by scale; Ryse's own Scene Test list; the About page's
bitmask credit; with the AA mode Off no jitter diagnostics a frame unless Advanced is open; Tales' FG shaders dropped.
Tests: `test/tw_ryse_path_ambient` parts 3-4 (WARP on the game's ssdo00 and lighting bytes), `test/tw_ryse_video` (WARP:
SDR output against the game's bytes), `test/tw_ryse_patterns` (every byte pattern once in `Bin64\ryse_image.bin`, with a
one-byte CONTROL), `test/tw_ryse_shadow_skip` events.cpp (the skip under rt_core's replay).

fix60 (draft, 2026-11-16 rys2_ round, built only, not run in game): **Rays Replace Shadow Maps** (Ray Tracing,
`RayTracedReplaceShadowMaps`, the TW games' key; off by default until an in-game coverage run, Off = the darker of the rays' and the game's as before):
`rt_sun_keep` multiplies the sun's mask channels by 0 (the others and the sky by 1) right before 0x52C5E003's max, so
the sun's channels hold the rays' shadow alone; what is out of view casts no sun shadow then (the rays see the
G-buffer's draws). Ambient Occlusion's methods also in ssdo00's two dumped permutations (0xC17645D2: depth samples from
t5; 0xA65B60AF: no LSDO), one function (`RyseSsdoTerm`); the tiled lighting's permutations 0x488BF732 / 0xCDB59F36 get
the rays, contact shadows and Light Bounce. The game's edge mask (ps 0x292F2865, quarter size, 16 taps) is left out
under Sun Shadow Softness (PCSS doesn't read it; six unreplaced near-mask permutations bring it back). Texture LOD bias:
the shared `twattila::texture_lod_bias` with a main-view gate (shadow maps keep the game's levels), also with AA mode
Off while the game renders below the display (Native Upscaling); Texture LOD Bias on All Textures on by default. DLSS
presets L and M and Ray Reconstruction get the colour linear, NVIDIA's form, since 2026-12-22 (`test/tw_linear_dlss`). DLSS now
runs before bloom, motion blur and depth of field, as NVIDIA recommends: they are as sharp as at 100 % at every render scale
(**DLSS Input (Experimental)**, `[Ryse AA] AntiAliasingDlssInput`: Before Tone Mapping by default; After, Linear and After, Square
Root: behind the tone mapper as until now, the latter with the colour's square root for L, M and Ray Reconstruction;
README_DLSS.md). No RT/PT turns GT-VBAO, the Light Bounce and the
Contact Shadows on in the rays' place, as Attila's (one button; ATN 2026-11-16). Into windowed: the game's own size at once. No per-frame work for debug features: the
frame trace is a button (renodx_trace_now only in scripted runs), the jitter diagnostics only while the AA section
shows, back_buffer_fix matches a bind by its view. rt_specular_merge exact where open. `rt_probe_sky` writes texel 6's
w 0: the helper's open sky takes Ryse's cube at the normal as it is (w 1 stretched y, Attila's y-up habit). Tests (WARP,
all PASS): `test/tw_ryse_sun_replace`, `test/tw_ryse_specular_merge`, `test/tw_ryse_shadow_skip` part 2,
`test/tw_ryse_path_ambient` 2 and 3a (three SSDO shaders), `test/tw_ryse_tonemap` (V35 against the game below white:
Ryse's V35 defaults Contrast 1.15 / Shadows 1.35 / Saturation 1 within 4.8 % of the game's grey and 4.7 % of its chroma, Musa's own 111.9 % off as the control),
`test/tw_vanilla_exact` Ryse (14 replaced shaders exact with their control).

fix61 (draft, 2026-11-16 rys2_ round, built only, not run in game): **Shadow Casters Out of View (Experimental)** (Ray
Tracing, `RayTracedUnitsOutOfView`, the TW games' key; off): the sun's casters from the game's own sun maps, so what is
behind the camera or off screen stays in the rays' scene and Rays Replace Shadow Maps can keep its shadow. `SceneDraw`
takes a depth-only draw into one of the maps the mask passes read the frame before (`shadow_skip::SunMap`: the cascades
and the characters' maps, not the far map the game keeps) as rt_core's cascade draw, every frame: the game's shadow
vertex shader with the main view's matrix in PER_FRAME (rt_core `Host::cascade_view_slot` 2 / `cascade_view_row` 0;
the TW games keep b0 / c10), a triangle in the view collapsed (the G-buffer's draw has it): Warhammer III's
`rt_outside_view` for the solid casters (ps 0x78B445B5), `rt_outside_view_uv` (TEXCOORD0) for the alpha-tested ones
(ps 0x9112241F, cut out by their diffuse map). The R0 traces' sun maps: 773-837 draws, nine vertex shaders, 10.2 M
indices a frame (7.5 M in the middle cascade) all streamed out every frame with the row on: its cost is the run's to
measure. The rest of the shadow pass's PER_FRAME is 0 there: hair strands (0xDF6E8CD1) face the world's origin and bending
foliage (0xCFE96F1E) stands still. Readers of the maps besides the mask passes (`r0/shadow_readers.txt`): the hair's
forward strands, the water's fog (ps 0x91A72BC2), and smoke and dust in their vertex shaders. Test (WARP, PASS):
`test/tw_ryse_cascade_casters` (the game's 0x7EB6531F / 0x48CE820A through the geometry shaders: 0 of 1536 corners off
the main view, outside triangles kept bit for bit, the rest collapsed, UV unchanged; CONTROLS: the light's PER_FRAME and
row 10 put every corner off, the uncollapsed stream fails the rule: 532 corners).


### F1 helper lifetime repair (2026-11-09, GPT-6 Astra)

AddonUninit now shuts down the shared helper bridge after unregistering its users. The watcher exits before module unload; child process and IPC ownership are released. Shutdown drains outstanding GPU fence generations, with ordered CPU fence recovery only after confirmed helper exit. Failed launches clean up partial ownership and existing IPC sessions are not overwritten.

Offline checks: x86/x64 production-header tests cover process/thread cleanup, failure injection, 20 reloads with stable handle counts, and three interleaved D3D11/D3D12 WARP fence generations under normal completion and forced shutdown. No game was launched. Manually check helper-enabled unload/reload and device recreation, then repeat the reported battle. The original battle freeze is not proven fixed; unexpected mid-run helper failures remain audit F7.

Exact Depth Samples (shared round 2, 2026-11-17; built only, not run in game): AO Exact Depth Samples (Experimental,
off) under GT-VBAO: each sample takes the depth at its own place between pixels where the four around it lie on one
plane (twattila/bitmask.hlsli BitmaskPlaneDepth), so open ground seen at a low angle no longer shades itself; off the
nearest texel's depth as before. `tw_gtvbao_exact` (WARP): ssdo00-02 off the build before's bits; CONTROL on changes
47532 / 47532 / 50953 values.

Texture LOD bias (bug3_, 2026-11-17; built only, not run in game): the Ray Tracing presets RT/PT, No RT/PT and Reset
also turn Texture LOD Bias on All Textures on (ATN: the LOD bias for everything on in every game; on by default
already). The bias's level stays the player's; the row set off by hand stays off until a preset is pressed.

Open items (g08_, 2026-11-22; not built yet, not run in game):
New: one log line per render target the resource upgrades take (`[Ryse] upgrade 0x<handle> <width>x<height>
<format> -> <format> view clone`, at most 256), for the census of the upgraded targets' readers: the handle is the
game's resource, which the frame trace prints as `clone of <handle>` for a RenoDX clone view.
New: Recommended (with Deeper Shadows) removed (ATN: after the V35 fit it changed PsychoV31 only); both Recommended
presets set Video AutoHDR 0.2 (was 0.25; ATN: the porting rules' 0.2).
Fixed: the back buffer check after Present (back_buffer_fix::CheckBound) runs before RenoDX's draw callbacks: it ran
after them, so a custom shader's callback on the first draw after Present saw the target Present had unbound.

Settings rows (g19_, 2026-11-22; page dump only, not run in game):
New: AO Auto Thickness and Light Bounce Auto Thickness on by default, without "(Experimental)" (ATN: on in every game).
New: the Ray Tracing section's Reset and first start give the ray-traced Light Bounce and the paths RT/PT's values: Rays 1,
Range 50 m, Resolution Full, Path Tracing Bounces 1 (were 4, 10 m, Half, 2; ATN: Reset as RT/PT).
New: rows saved at the old defaults (both Auto Thickness rows off, Texture LOD Bias on All Textures off) cleared once
(SettingsRevision 1).
New: the Settings Mode pages, section colours and notes from the Total War add-ons' twattila/settings_pages.hpp (same pages
and colours as before).

NVIDIA's denoiser by default (2026-12-11; built only, not run in game):
Changed: Ray tracing denoiser is NRD by default and after the Ray Tracing section's Reset (was Built-in), as in the Total
War games. A row saved at Built-in is cleared once.
Changed: Path tracing's ReSTIR GI uses RTXDI's Basic bias correction (no row here). About 0.2 ms heavier.

NRD's hit-distance AO and Faster AO (2026-12-11; built only, not run in game):
Changed: NRD's AO (Ray tracing denoiser NRD, or REBLUR under Ray Reconstruction) reads each AO ray's hit distance,
NVIDIA's input for it. Needs the new helper; older helpers keep the old AO.
New: Faster AO (Experimental) (RayTracedFasterAo; Off / On; default Off): the old, cheaper AO input: up to 4 ms faster
in forests, slightly darker on sides and under objects. Shown only while NRD's AO runs (not with Path-traced AO).

Light Bounce under Ray Reconstruction (2026-12-13; built only, not run in game):
Changed: **Ray-Traced Light Bounce Resolution** Half / Quarter under DLSS Ray Reconstruction trace Full, as NVIDIA's Ray
Reconstruction guide asks (a sample in every pixel) and as Attila's: Full's cost. Without Ray Reconstruction nothing
changes. Half / Quarter stay for a look compare: ReShade.ini `[Total War] LightBounceResolutionUnderRR=1` (the Total War
add-ons' section, read once at the start).
To check in game (not done yet): with Half, **Time Each Pass (One Frame)** shows the ray-traced Light Bounce's targets
at the render size with Ray Reconstruction on, at half of it with Ray Reconstruction off, and at half of it under Ray
Reconstruction with the look key set.

Radiance Cache Depth and Bounce History Check (2026-12-15; built only, not run in game):
New: Radiance Cache Depth (Experimental) (RayTracedSharcDepth; 2 / 3; default 2), with SHaRC radiance cache: 3 passes
SHaRC's learned light back one path step further (NVIDIA RTXPT's setting). In Attila's tests the same in early frames
and mixed once settled; about 0.06 ms heavier at 4K on an RTX 5090. Needs the new helper; older helpers stay at 2.
New: Bounce History Check (Experimental) (RayTracedBounceHistory; Default / RTXDI / kajiya; default Default): how path
tracing's bounce light checks what it kept from past frames. RTXDI skips the check (faster); kajiya refreshes it.

AO under Ray Reconstruction removed (2026-12-18; built only, not run in game):
Removed: AO under Ray Reconstruction (RayTracedAoReblur): under Ray Reconstruction the AO always keeps Light
History, as in NVIDIA's samples (no NRD under Ray Reconstruction). A saved REBLUR is ignored.

The reviews' faults (2026-12-22; built only, not run in game):
Fixed: every setting of the game gets the add-on's work, not only the ones seen in a trace: HDR on the tone mapper without
its colour chart (it stayed SDR), GT-VBAO and Ray-Traced AO on the ambient occlusion setting that got double dark corners,
Sun Shadow Softness and the shadow map savers on 13 more shadow settings, highlights above Paper White with the game's
other TAA, the light limit on all three lighting shaders. One shadow mask (0x671B02E5) stays the game's: it holds its depth
another way and no trace shows it yet.
Fixed: with the game's own reflections Off, Ray-Traced Reflections and Specular Occlusion show, and nothing loses a shade.
Fixed: Ray Reconstruction and the traced reflections took metal for rougher than it is (blurry reflections); the guides now
hold the game's own roughness, NVIDIA's specular albedo and NVIDIA's values for the sky.
Changed: Rays Replace Shadow Maps and Shadow Casters Out of View on by default (the rays' sun shadows alone, not the darker
of rays and maps). Rows saved Off are cleared once.
Changed: sun shafts and lens flares are as bright as the game's up to 90 % of Paper White (they were brighter from 50 %).
Fixed: GT-VBAO's, Contact Shadows' and Sun Shadow Softness's noise stands still without TAA / DLSS (it crawled).
Fixed: Tab does nothing with Shift, Ctrl, Alt or Windows held (Shift + Tab is Steam's overlay).
Fixed: the textures of Light Bounce and of the ray-traced effects are given back when their row is off; a feature that can
not start says why in ReShade.log ("[Ryse] ... off: could not create ...").
Fixed: moving soldiers, doors, carts and everything else that moves now casts ray-traced shadows and shows in ray-traced AO,
bounce light and reflections (it was missing), and leaves no copy of itself where it stood.
Fixed: the ray-traced shadows of flags, tents, cloth and trees move with them (they stood still).
Fixed: of flags, soldiers or carts that look the same, every one is in the rays (only one of them was).
Fixed: Rays Replace Shadow Maps keeps the clouds' shadow (it was gone).
Fixed: with ray-traced sun shadows, light through ears and noses keeps the game's shadow: they glow again with the sun behind
them (not with Skip the Game's Sun Shadow Maps: there is no shadow of the game's to keep).
Fixed: walls and ground with parallax and holes (grates, broken walls) are in the rays; objects that fade between two detail
levels no longer get holes in their ray-traced shadows.
New: Specular Anti-Aliasing (Experimental) (specular_anti_aliasing; default Off): calms small sparkles on armour and wet
stone; some highlights get wider and softer.
Fixed: soldiers, flags and carts out of view that look the same all keep their sun shadow (only one of them did), also while
nothing in the picture moves (then none did).
Fixed: of still things that look the same every one is in the rays (only the first one drawn was, and with Rays Replace Shadow
Maps the others cast no sun shadow). While the rays run the game draws what a wall hides from the camera too (e_CoverageBuffer,
e_OcclusionVolumes, e_TerrainOcclusionCulling, e_ShadowsLodBiasFixed at 0; the log says so), so that its shadow is there.
Use the add-on and `renodx-tw-dlaa64.exe` of one download together: with an older helper things behind the camera can lose a
twin's shadow, and shadows of things that are gone can stay for a while.
Tests: `test/tw_ryse_permutations` (the built shaders against the game's bytes), `test/tw_ryse_tiled_lights` (the light
limit's shaders, and their headers made again from the game's), `test/tw_ryse_movers` (what moves and waves in the rays'
scene), `test/tw_object_places` (the list of things), `test/tw_ryse_sun_replace` (the clouds' shadow beside the rays'), `test/tw_scene_coverage` parts 7 and 8 (cut-outs).
To check in game: metal and wet stone with Ray-Traced Reflections (sharper than before), the sun's shadows of things
behind the camera, a cutscene and an execution with DLSS (no ghost of the last shot), the clouds' shadow passing over the ground
(ReShade.log: "the clouds' shadow kept", with the game's blend), a door or cart in motion, flags in the sun.

Torch and Lamp Shadows (2026-12-22; built and tested on the graphics card, not run in game):
New: Torch and Lamp Shadows (Experimental) (RayTracedTorchShadows; Off / 8 / 16 / 32 / 64 / 128; default Off): torches,
fires and lamps that cast a shadow in the game cast a ray-traced one, one ray per lamp and pixel, put into the game's own
shadow mask. Needs Ray-Traced Sun Shadows, Rays Replace Shadow Maps, Shadow Casters Out of View and Ray Reconstruction (the
rays have no other denoiser yet). Lamps without a shadow in the game stay as they are.
With more lamps than the row allows, the ones that count are chosen the way NVIDIA does: bright and near ones first, those behind
you last (2026-12-25, not run in game).
The game's own shadow stays where the rays can't answer: a lamp the helper did not trace, a map the game did not draw this
frame, a caster the rays can't take, a surface turned away from the lamp (light through leaves, cloth and ears).
Not yet: someone inside the picture but hidden behind a wall or pillar casts no shadow from a traced lamp (the game does not
draw them where the rays look). The row stays off by default until that is closed.
With the row on a mesh in several of the sun's maps and the lamps' goes into the rays once a frame.
Tests: `test/tw_ryse_torch_shadows` (the header and its pass with the game's own lighting and caster shaders),
`test/tw_ryse_torch_casters` (the casters through the ray scene's own code).
The rays end 2 cm before the flame (NVIDIA RTXDI's ray end): what stands near it (a fire basket's bars, the arm that holds the torch)
casts a shadow, as in the game. Not measured on this game's lamps yet.
To check in game: a torch in someone's hand, a fire basket, a person behind the camera between a fire and a wall, people behind a pillar,
the sun's shadows of the same people with the row on and off.

Natural Skin Light (2026-12-22; tested on made surfaces, not run in game):
New: Natural Skin Light (Experimental) (skin_curve; default Off, section Extra): the light inside skin spreads with Burley's
curve (NVIDIA's RTX Character Rendering guide; Christensen and Burley 2015) instead of the game's two bell-curve passes:
sharper pores, a soft warm edge where shadow begins. On skin that faces the camera as wide as the game's for each colour,
kind of skin and strength the artists set; wider on cheeks turned away, narrower on noses, lips and fingers.
Works on every graphics card and with every upscaler; with Ray Reconstruction it takes one random point a pixel, NVIDIA's
form and count (it cleans the noise), else one fixed set. Light stays on its own surface (within about 5 mm): not across an
arm's edge onto the chest behind it, and not from or into eyes, hair and clothes. Off: the game's own two shaders.
Test key in ReShade.ini, [Ryse AA] SkinDiscToCamera=1: with Ray Reconstruction every second disc of points faces the camera, as
in NVIDIA's sample (wider on skin turned away); without it all lie on the skin, as in RTX Remix.
Tests: `test/tw_ryse_skin` (against the game's two shaders and the exact curve; `-Pictures`, `-Time`, `-Ball`, `-Arms`).
To check in game: a face close up in a cutscene with the row off and on: the shadow's edge on the cheek, the nostrils, the
hairline and the eyelids (no dark or bright rim), an arm in front of a body; the same with Ray Reconstruction (no grain).

Two looks in published forms (2026-12-23; tested on made pictures, not run in game; both still default Off):
Changed: Contact Shadows are Bend Studio's screen-space shadows (Apache 2.0), as in the Total War games, instead of 16 steps
along the ray: finer, without noise. Length is in screen pixels now (60 to 1920, default 240) and Thickness a share of the
depth (default 0.005); the old values in metres are not taken over, the strength is.
Fixed: with Contact Shadows, light through ears, noses and leaves keeps the game's shadow (it was dark).
Changed: Specular Anti-Aliasing follows NVIDIA's method (its paper of 2016, the neighbours as in RTX Remix): stronger on small
folds, unchanged at edges in depth.
Tests: `test/tw_ryse_forms`, `test/tw_ryse_sun_replace` (the light through ears and leaves).
To check in game: an ear with the sun behind it, the same with ray-traced sun shadows and Contact Shadows on and off;
Contact Shadows on feet, armour folds and stones; Specular Anti-Aliasing on armour in motion.

Broken pixels (2026-12-25; built, not run in game): one broken pixel could stay as a growing black or bright spot in Global
Illumination and reflections. Fixed.

Rows and memory (2026-12-24; not run in game):
Fixed: Reset, SDR and both Recommended presets turn Natural Skin Light off (it stayed on).
Fixed: AO Thickness can be moved while the Light Bounce uses it.
Fixed: a graphics setting stays ours after several level loads (it could be left alone as refused until a restart).
Changed: Contact Shadows and Specular Anti-Aliasing give their textures back when off (about 41 and 66 MB at 4K).
Changed: the Graphics page also says that its settings need the game's Temporal Anti-Aliasing.
To check in game: Natural Skin Light on, then Reset: Off. Draw distance 2x and four checkpoint loads: Advanced still shows both values.
