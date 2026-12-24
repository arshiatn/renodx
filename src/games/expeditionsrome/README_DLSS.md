# Expeditions: Rome — experimental DLAA / DLSS

History of the former DLSS add-on. Since the UE4 merge round (2026-11-15) it is part of `renodx-expeditionsrome.addon64`
and upscaling / frame generation go through the TW helper: the in-process NGX and Streamline setup below (`nvngx_dlss.dll`,
the `sl.*.dll` files, `ngx_backend.hpp`, `tests/ngx_backend_smoke.cpp`) is gone; see `README.md`.

Separate DX11/x64 AA addon. The `expeditionsrome` HDR folder and the user's
other HDR copy are not changed. This supports **native-resolution DLAA** and
experimental **DLSS Ultra Quality, Quality, Balanced, Performance, Ultra
Performance and Custom upscaling**, not frame generation or a finished release. Custom follows the
game's actual 1–100% Screen Percentage; native 100% uses DLAA. Temporal
Upscaling must be on below 100%. The Temporal Upscaling-off path is not enabled.

### Fix round (2026-12-22; built and card-tested, not run in game)

- New (2026-12-24, untested in game): **leaves, grass, banners and cloth in the wind have their own motion** under every upscaler and frame
  generation, with and without rays (twattila/unreal_motion.hpp, shared with Tales of Arise): the game's velocity holds only what moves itself.
  Each such mesh of the base pass is drawn once more into a picture of ours with last frame's rows of the View, as the game's 1,534 velocity
  shaders read them; none while the game is paused. `RENODX_UE_LEAF_MOTION=0`: off, for tests. By hand: the camp's banners and trees, standing
  and turning; the motion debug view shows them in their own colour; a paused game stays sharp.
- Changed: **DLSS motion** (`0xB69D8215`): each pixel's own velocity and depth, NVIDIA's shader for Unreal 4 (DLSS programming
  guide 3.6.1.1); before, the nearest neighbour's velocity with the pixel's own depth, which DLSS widened a second time.
- Changed: **Texture LOD Bias** also at 100% (Sharper: -1, the guide's 3.5): Unreal's code asks for temporal upscaling, not for
  a scale below 100%; only while the upscaler really runs (with the game's TAA standing in, the game's own bias).
- Changed: **Ray Reconstruction's inputs**: the specular albedo through NVIDIA's EnvBRDFApprox2, the guide's own values for the
  sky, a camera matrix with the camera's position; both matrices in metres, as the reflections' hit distance (before,
  centimetres: every reflection counted as 100 times too near, so it could smear while the camera moves).
- Changed: **Ray-traced sun shadows** take the place of the game's shadow maps (before: the darker of the two). Light
  through leaves comes from the rays too, as NVIDIA's RTXCR does it: a ray from the leaf's shaded side starts past the leaf
  (all 971 of the dumped shaders with Unreal's two-sided foliage model are cut out by a mask, none is solid). The baked shadows far
  away, cloud shadows (the light function) and light through skin, wax, hair and eyes stay the game's: its shadow maps hold how
  thick a body is, a ray does not. What the rays do not have (masks read another way than the first texture at a plain or tiled
  UV, particles) casts no sun shadow under them. **Shadow Map Size** stays on the page under the rays for what still uses the maps.
- Fixed: under both kinds of sun shadows, light through leaves, skin and hair no longer goes out in a line where the game's
  shadow maps start to fade with the distance: the written shadows hold the fade, the sun's draw gets none.
- Fixed: **NRD** (the rays' denoiser without Ray Reconstruction) now runs in this game: the rays' camera gave its view depth in
  centimetres while the scene is in metres, so NRD refused it and the add-on's older filters stood in. Shadows, ambient
  occlusion, light bounce and reflections of the rays look different: look at them.
- Fixed: **cut-out surfaces with a tiled texture** are in the rays (19 % of the camp's triangles; before, no sun shadow at all under
  them), and most leaves are cut where the game cuts them (alpha 0.42 on average, not 0.5).
- Fixed: **ray-traced reflections** at each of the game's four reflection qualities (before, at one). With the game's
  Effects at Low or Medium there are no reflections to replace: set Screen-space reflections on the graphics page.
- Fixed: **GT-VBAO** also where a level asks for a lower ambient occlusion quality (r.AmbientOcclusionMaxQuality -100 and one level
  meanwhile, the game's values back after); the rays' ambient occlusion leaves the lower qualities' passes out too.
  With Post Processing at Low the game has no ambient occlusion pass, so none of ours runs: set Ambient occlusion levels on the
  graphics page.
- Changed: the sun's soft round **capsule shadows** under characters are left out while the rays shadow the sun (they darkened a
  second time); torches keep theirs.
- Fixed (Path-Traced Ambient, Experimental): no second sky on maps whose sky light uses another shader. **Volumetric Fog**
  also works in the third form of the game's fog shader (6F6AF864).
- Changed: **Ray-traced light bounce under NRD**: NRD's result as it is, without our average over 24 frames after it (less
  trailing), and at Full without our 3 x 3 filter, under Ray Reconstruction too.
- Changed: **Bend's screen-space shadows** darken by the rule Unreal's light has for its own contact shadows: skin and leaves lit
  from behind half as much, eyes not at all.
- Fixed: jitter x and y in one store; a pre-exposed scene or an impossible jitter leaves the frame to the game's TAA with a status
  line; the add-on's views of the game's textures no longer pile up; an effect that can not start says so in ReShade.log.
- To check in game: edges of moving soldiers with DLSS; wet stone and metal with Ray Reconstruction while the camera moves; the
  horizon with Ray Reconstruction; ray-traced sun shadows under trees (is anything without its shadow?); faces and foliage in
  Bend's shadows; leaves lit from behind under the rays; the light bounce's noise at Half and Quarter with NRD; textures at DLAA (shimmer?).
- Tests on the graphics card: `tests/sun_attenuation.cpp` (the game's own sun light shader on what we write),
  `tests/utility_shaders.cpp`, `tests/hue_clip_sky.cpp`, `tests/sun_light_texel.cpp`, `tests/base_pass_ao.cpp`.

### Light Bounce under Ray Reconstruction (2026-12-13; built only, not run in game)

- Changed: **Ray-Traced Light Bounce Resolution** Half / Quarter under DLSS Ray Reconstruction trace Full, as NVIDIA's
  Ray Reconstruction guide asks (a sample in every pixel) and as Attila's: Full's cost. Without Ray Reconstruction
  nothing changes. Half / Quarter stay for a look compare: ReShade.ini `[Total War] LightBounceResolutionUnderRR=1` (read
  once at the start).
- To check in game (not done yet): with Half, **Time Each Pass (One Frame)** shows the ray-traced Light Bounce's targets
  at the render size with Ray Reconstruction on, at half of it with Ray Reconstruction off, and at half of it under Ray
  Reconstruction with the look key set.

### Open items G09 (2026-11-22; built only, not run in game)

- New: a WARP test (`tests/sun_light_texel.cpp`) runs the game's sun light shader (0xC38C91CD) and proves the sun light
  the rays get (colour x output scale / pi) gives the game's diffuse sun to 1e-4.
- Changed: **Auto Thickness** (GT-VBAO and GT-VBGI) is on by default and no longer Experimental; saved value cleared once
  (the graphics page's `GraphicsPageRevision`, every game).
- Fixed: the colour-grading shaders (lutbuilder + lut00-04) used -3.141593 where the game has -pi to the bit: now
  -3.14159274, the game's constant.
- Changed: the fog-shadows row stays hidden (`has_fog_shadows = false`).
- New: a WARP test (`tests/v35_fit.cpp`, level B: Unreal 4.23's default film settings, no trace has the game's) fits
  PsychoV35's Contrast / Shadows / Saturation / Highlight Contrast to the game's SDR (lut00). Unchanged: the defaults stay
  Musa's own. Musa's own vs the game's SDR: grey x5.43..x20.5 (0.05 - 1 nits), x1.43..x4.28 (1 - 15), x0.90..x1.29
  (15 - 100); colour x0.81 (1 - 30 nits), x1.38 (30 - 150). No fit within 5 % keeps the highlights within 15 % at
  1000 / 203 (the shared rule; 10 %: 282 % off, 15 %: 82 %, both at the Shadows bound 0.3). Only at 20 % does one fit
  (1.47 / 0.43 / 0.87 / 0.73): grey x0.96..x1.00 / x1.00..x1.04 / x0.99..x1.10, colour x1.02 / x1.23, highlights 19.8 %
  at 1000 / 203, 29.1 % at 2500 / 275. Shipping it would take two exceptions: the 15 % guard and the recipe's 20 % bound
  at 2500 / 275. With Shadows pinned at 0.3, the next step is a fifth knob (Shadow Contrast or Exposure), with the
  coordinator's OK. A question for ATN; the HDR (Extended) control is 0.04 % off.
- Unchanged (ATN 11-22): "Brightness 40" stays the in-game line, the ten TAA hooks stay. (Ray-traced shadows were still the darker
  of the game's map and the rays: replaced 2026-12-22.)

### Specular Occlusion with other rays (2026-11-18; built only, not run in game)

- Changed: **Ray-Traced Specular Occlusion** works only with another ray-traced effect on (shadows, AO, Light Bounce,
  reflections), as Attila's; alone it is off and greyed out, the game's look as with the row off, and at launch it
  installs no ray tracing (no ray tracing textures held; restart after turning a ray-traced effect on, as before).

### Ray-Traced AO in place of the game's (2026-11-16; built only, not run in game)

- **Ray-Traced AO replaces Unreal's screen-space AO and GT-VBAO** (ATN: never on top of them): the traced visibility is
  written over the R8 screen-space AO at the sun's light draw (no blend) instead of the darker of the two, so every later
  reader (the sky light and reflections) gets the rays' AO alone. Picking the rays still turns GT-VBAO off (no gate in the
  shaders' constants yet).
- In game: Ray-Traced AO: corners lighter than before where the game's SSAO was darker than the rays'.
- **The trace at Unreal's AO passes** (ATN 2026-11-16 23:0x: the base pass AO takes ours, the game's AO skipped): with
  Ray-Traced AO the trace runs at the first of Unreal's AO passes (setups 73FDC01C / FB43A251, levels 2491478D /
  A45907DE, final ao00 31A1C68C / ao01 BD381E21) when it reads the last sun draw's scene depth and G-buffer A (t0, t1),
  from that draw's G-buffer and sun (one frame old: the sun barely moves) and this frame's View (ps b1); those passes are
  then left out (0.97 ms at 4K DLAA with the rays, run_epic_173834) and the traced ambient goes into the AO right
  before the base pass AO 192686A0 (the scene colour so far x lerp(1, AO, the static fraction)), its first reader, so
  the baked light takes ours too (before: the game's SSAO there, ours only from the sun draw on). The G-buffer is
  complete there (Unreal 4.23 draws its decals before its AO; nothing writes the G-buffer from the AO passes to the sun
  draw), so no deferred multiply. Not traced there (other AO setting, no sun draw last frame, other textures): the game's
  AO and the trace at the sun draw as before. tests/base_pass_ao (WARP): the game's 192686A0 after 0x7A1E0D46 gives the
  scene colour x lerp(1, ours, 0.8) exactly; the control (192686A0 on the game's AO) is caught.

## Install of the former separate add-on (history; today `README.md`: one add-on, no `nvngx_dlss.dll` beside it)

1. Put `renodx-expeditionsrome_dlss.addon64` and NVIDIA's latest
   `nvngx_dlss.dll` (310.5 or newer; TechPowerUp or `lib/Windows_x86_64/rel` of
   NVIDIA's DLSS GitHub) in `ExpeditionsRome\Binaries\Win64`, next to ReShade.
2. In the game: Anti-Aliasing Fast or Ultra, Temporal Upscaling on.
3. ReShade overlay -> Add-ons -> Rome DLAA: pick the AA mode. The render scale
   follows it live; the preset defaults to L. **Texture LOD bias** (Off /
   Matched / Sharper (default) / Sharpest, as Ryse): see below.
4. **Graphics**: Game's own / High / Ultra / Extreme / Maximum,
   then any setting on its own. A preset never lowers what the game already
   sets. Some settings apply after loading a new area. Volumetric fog (the most
   expensive effect) is in no preset: Fog and effects -> Volumetric fog 0 turns
   it off, its cell size / depth slices / samples only go lower than the game's.
5. Windows display scaling above 100%: "ExpeditionsRome-Win64-Shipping.exe" (`ExpeditionsRome\Binaries\Win64`) ->
   Properties -> Compatibility -> Change high DPI settings -> Override high DPI scaling behavior, scaled by Application.
   Without it the game renders at the scaled size (4K at 175%: 2194x1234), Unreal's buffers are rounded up to 4 pixels
   (2196x1236). HDR works there since 2026-12-22, the upscalers since 2026-12-24 (built only, not run in game).

The overlay warns when `nvngx_dlss.dll` is missing or older than 310.5 (its file
version; an NVIDIA app or Profile Inspector override may load another one). The
log names the version and folder. Build: `cmake --build --preset
clang-x64-release --target expeditionsrome_dlss`.

## v20: v19 reverted (ATN: shadows above 4096 disappeared; the game's 8192 atlas stays)

v19 doubled the sun shadow atlas (Tales of Arise's one-byte patch at exe+0x139CBAE) and allowed 8192 per cascade:
in game the sun shadows disappeared above 4096. Back to v18: Sun shadow resolution at most what fits the game's
8192 atlas for the cascade count (4 cascades: 4096). Not worth the risk here (ATN).

## v18 (untested): D3D11 limits of Effects at output resolution

Checked against D3D11's limits (Tales of Arise crashed creating a 3840-wide volume texture; at most 2048 per side).
The only volume texture it touches is the volumetric fog grid (render width / cell size): cells now stay at least
max(output width, widest monitor mode) / 2048 (as Tales v58), so a window or monitor change (e.g. the small startup
window) cannot reach the limit; the depth slices are not scaled. Everything else stays as large as at 100%: shadow
maps are projected render pixels x texels per pixel (texels / s keeps the 100% size), capped by Light shadow
resolution (at most 8192, D3D11 allows 16384); full-resolution switches mean the render size; the light shaft divisor
stays at least 1.

## v17 (untested): exact render sizes, NVIDIA's jitter, effects at output resolution

- **Render sizes at the output's exact aspect ratio** (as Tales of Arise / Shogun 2): whole units of the aspect in
  UE's buffer multiples (16:9 at 4K: 64x36, 60 steps; 8-pixel multiples once the game pads to 8), nearest to the
  mode's scale; r.ScreenPercentage is written a quarter pixel below the exact size (UE renders ceil(size x %)). Before,
  58% gave 2228x1253 (x and y scaled differently: the custom-scale shimmer of Shogun 2); now 2240x1260.
  Since 2026-12-24 (built only, not run in game): NVIDIA's own size for the mode and the screen instead, from NGX's
  optimal-settings query (Programming Guide 3.2.1; Balanced at 4K: 2227x1253), asked before the first evaluation (the
  frames until the answer keep the game's TAA; the log names the size). FSR, XeSS, Ultra Quality, Custom and the first
  frames before NGX has answered: the mode's share of each side, rounded up. The game's temporal pass writes the whole output itself, so the view need not
  fill its buffer; a still camera's motion comes from the camera matrices alone, so Shogun 2's shimmer has no way in here.
- **NVIDIA's Halton (2, 3) jitter for DLAA and every DLSS scale**, 8 x (output / input)^2 positions, any length: UE's
  own is Halton only while it upscales and stops at 255 positions (below 18% it repeated early), and at 100% (DLAA) a
  Gaussian of r.TemporalAASamples positions. Every path of UE's jitter setup ends at the TemporalJitterPixels store
  (exe+0x1369279, pattern `F3 0F 11 BF .. .. 00 00 48 8D 9F .. .. 00 00 F3 44 0F 11 87 .. .. 00 00 F3 0F 58 FF`): while
  DLAA / DLSS is on (render size known: DLAA or the live scale), a 5-byte jump (one atomic 8-byte store) leads to a
  block next to the code that loads the addon's sample into xmm7 / xmm8, stores x as the game did and jumps back. Off
  or unload puts the game's bytes back.
- **Effects at output resolution (Recommended, on by default)**: while DLSS renders below 100%, settings sized in
  render pixels follow the render scale s: volumetric fog cell size and light shaft divisor x s (at least 1; fog cells
  keep output width / cell <= 2048), object / spot / point / rect light shadow texels per pixel / s, skin (SSS),
  capsule and distance field shadows at full resolution. New rows (Shadows): Character soft shadows at full
  resolution (r.CapsuleShadowsFullResolution), Distance field shadows at full resolution (r.DFFullResolution).
  Post-processing after the TAA (bloom, motion blur) already runs at the output size.

## This build: graphics settings (not yet tested in game)

Same as Tales of Arise's DLAA + Graphics addon (`talesofarise_dlss`), ported to
this exe (`engine_cvars.hpp`, `GRAPHICS_SETTINGS` in `addon.cpp`, 47 settings).

- Cvars by name through the engine's console manager: the singleton all 1722
  `FindConsoleVariable` sites load (`48 8B 0D .. 48 8B 01 48 8D 15 .. 41 B0 ..
  FF 90 A0 00 00 00`: UE 4.23 passes `bTrackFrequentCalls`, slot 0xA0 instead of
  4.21's 0x90). Value layout read from this exe's cvar vtables: `AsVariableInt`
  / `AsVariableFloat` slots 9 / 10 (`lea rax, [rcx+0x38]`), FConsoleVariableRef
  `GetInt` / `GetFloat` slots 15 / 16 (MainValue at 0x40, the global's pointer
  at 0x38); 4.21 had 7 / 8 and 13 / 14 (`IsVariableFloat` / `IsVariableString`
  are new). Checked at runtime on `r.ScreenPercentage`.
- Written directly (no change callbacks), raise-only (higher-is-better: max of
  the game's and the choice; LOD scales, thresholds, cell sizes: min), the
  game's value restored on "Game's own" and unload. Choices saved in
  ReShade.ini, "Rome Graphics Settings", per cvar name.
- Groups: Distance and detail, Shadows, Lighting and reflections (AO levels and
  detail, DFAO, SSR, skin), Fog and effects (volumetric fog, light shafts, motion
  blur, depth of field, bloom blur), Density (grass), Loading (Shaders on load).
- Not in this exe: `fx.Niagara.QualityLevel`, `r.SkyAtmosphere.*`,
  `r.SSR.HalfResSceneColor`, `r.ForceHighestMipOnCharacterTextures`. Left out:
  `r.SSGI.Quality` (would turn SSGI on: no `r.SSGI.Enable` here),
  `r.LensFlareQuality` 3 / `r.EmitterSpawnRateScale` (change the look),
  `foliage.DensityScale` (UE uses it to thin foliage out; above 1 most likely no effect).
- v5: volumetric fog only cheaper (ATN): `r.VolumetricFog` 0 (off; the grid
  cvars clamp 0 to 1, the most expensive), `GridPixelSize` 12 / 16 (game 8),
  `GridSizeZ` 96 / 64 (game 128), `HistoryMissSupersampleCount` 2 / 1 (game 4),
  Better::EXACT, in no preset (GraphicsSetting::more_extras for a second
  list-only value). Presets skip settings that are in no preset, except "Game's
  own". The Recommended preset is gone (it only differed in fog).
- No choice above 8192 shadow resolution or 3 texels per pixel: in Tales (UE
  4.21) those crashed when written live (a null shadow atlas).
- **Settings refresh (v3)**: Unreal keeps a cached copy of r.Shadow.MaxResolution,
  r.Shadow.MaxCSMResolution, r.ViewDistanceScale, r.StaticMeshLODDistanceScale,
  r.DetailMode, r.MaxAnisotropy (and r.MaterialQualityLevel), refreshed by
  `ScalabilityCVarsSinkCallback` (exe+0x1FFF590; nothing else reads the shadow
  resolutions or draw distance). Direct writes did not run it, so these applied
  only when the game set a variable itself. Now each write raises
  FConsoleManager's `bCallAllConsoleVariableSinks` (+0xCC, the byte
  `CallAllConsoleVariableSinks`, vtable slot 8, tests every game-thread frame),
  as setting a variable does.
- **Sun shadow cascades vs resolution (v3, corrected in v4)**: all cascades
  share one CSM atlas of `1 << (GMaxTextureMipCount - 1)` (exe+0x139CBAE);
  GMaxTextureMipCount is min(log2(16384) + 1, 14) = 14 (exe+0xFD12C8), so the
  atlas is **8192**. `FTextureLayout::AddElement` failing leaves a cascade
  unallocated: not drawn. At 8192 only one cascade fits (ATN, v3: shadows only
  on part of the screen, changing with the camera). The written resolution is
  limited to `8192 / ceil(sqrt(cascades))` (never below the game's own);
  presets use up to 4 cascades (game: 2) at 4096. ATN's old Engine.ini (10
  cascades at 4096) only works if the sun has at most 4.
- r.Shadow.DistanceScale is clamped to 2 by the engine (exe+0x1A3FFD8):
  Beyond Maximum now says 2 instead of 3.
- v6: presets High / Ultra / Extreme / Maximum (the old Maximum column dropped,
  Beyond Maximum renamed). Volumetric fog 0 greys out the r.VolumetricFog.*
  settings. Shaders on load EXACT 0 / 1 (the engine's default is 0).
- The log lists each setting's type and the game's value at the search
  (`[Rome graphics]`).

## Previous build: Ultra Quality, preset E, live scale retry

- **DLSS Ultra Quality (77%)** after DLAA in the menu. Not an NVIDIA SDK mode
  (NVIDIA removed it): NVIDIA's Quality model at 77% (2957x1664 at 4K). Saved
  values of the other modes are unchanged.
- **Presets**, in order: E (CNN, Fastest, Worst looking, not recommended), K
  (Transformer 1, Slower but better than E), M (Transformer 2, Slower than E,
  recommended for HDR), L (Transformer 2, Slowest, best looking, recommended for
  HDR). L stays the default. E is deprecated in NVIDIA's SDK but still there.
- **Live render scale recovers by itself**: a problem (the game's menu writing
  the scale many times, e.g. dragging its slider; a moved or unreadable
  variable; no effect) now pauses it, puts the game's value back and retries
  after 3 s (the variable is searched again if needed). It stops for good only
  after 5 retries without a verified write. Before, it needed untick/tick. No
  per-frame cost beyond the existing one read.
- Status texts: "keep Fast or Ultra TAA" (Fast works too).

## Earlier build: Simple/Advanced, presets, DLL lookup, pulse diagnostics

- **Settings mode** (top of the overlay, saved): **Simple** shows the AA mode,
  the Custom render scale, the DLSS preset, Replace TAA and a short status.
  **Advanced** adds the live render scale checkbox, explanations, statistics,
  diagnostics and the input capture.
- **Live render scale is on by default** (confirmed working in game). The
  restart-based "Render scale (restart required)" Apply/Restore and
  `saved_scale.hpp` are removed; delete that file. A value saved by it stays in
  the game's own setting until the game's menu changes it; the
  `GameUserSettings.ini.renodx-aa.bak`/`.renodx-aa.txt` files can be deleted.
- **DLSS preset**: K, M or L for every mode, **L by default** (NVIDIA's own
  defaults are K for DLAA/Quality/Balanced, M for Performance, L for Ultra
  Performance). Changing it re-creates the feature. A preset forced in the NVIDIA
  app or NVIDIA Profile Inspector overrides it (the DLSS indicator then shows
  `nvapp_override`). Before, the addon always asked for K.
- AA mode menu order: Off, DLAA, Ultra Quality, Quality, Balanced,
  Performance, Ultra Performance, Custom (saved values unchanged).
- **nvngx_dlss.dll lookup**: next to the addon, then next to the game's exe,
  then (development builds only) `RENODX_NGX_RUNTIME_PATH`. The log names the
  folder used. For a release: put NVIDIA's production `nvngx_dlss.dll`
  (`lib/Windows_x86_64/rel` of the DLSS SDK) next to the addon. Wine test of the
  lookup order passed.
- **Texture LOD bias** (v14): with temporal upscaling UE 4.23 biases material
  textures itself (`View.MaterialTextureMipBias`, `cb0[137].y` in 599 of the
  game's pixel shaders): max(log2(scale) + `r.ViewTextureMipBias.Offset`,
  `r.ViewTextureMipBias.Min`), computed every frame in PreVisibilityFrameSetup
  (exe+0x1369008). The game's -0.3 / -1 stop at one
  level, blurrier than NVIDIA's log2(scale) - 1 below about 57%. While DLSS
  renders below 100% the addon writes Offset 0 / -1 / -2 (Matched / Sharper /
  Sharpest) and Min -16; Off, DLAA, Custom 100% and unload put the game's values
  back. Advanced shows the bias in use. Saved as `[Rome AA] TextureLodBias`.
- **Blur/sharp pulsing at low scales**: UE 4.23 picks its TAAU jitter pattern
  length as 8 × (output/input)², NVIDIA's own formula, but caps it at 255
  positions, and keeps the position in a signed byte (`FSceneViewState`
  +0x4AA, loaded with `movsx`). Past 128 positions (below 25%) the position
  turns negative, `Halton(position + 1 <= 0)` is 0 and the jitter stops for 127
  of every 256 frames: the image pulses. **Jitter fix** (always while the addon
  is loaded, restored on unload): both loads (the jitter setup, exe+0x1368EC0,
  and `GetCurrentTemporalAASampleIndex`, exe+0x132D120 in the Steam build) read
  it unsigned (`0F BE` -> `0F B6`, one byte each, patterns
  `JITTER_POSITION_LOADS`; identical for up to 128 positions). Then the pattern
  is right down to about 18%; below that it is shorter than NVIDIA wants (800
  at 10%) and repeats too soon (255 frames). The warning shows below 18% (25%
  if the fix was not found). Advanced shows the measured **Game jitter
  pattern**, whether the jitter fix is on, and **NVIDIA history resets**
  (camera cuts, skipped frames, restarts).

## Replacing the game's TAA pass (in game: faster, especially when CPU-bound)

**Replace the game's TAA pass (faster)** (overlay, on by default): once the CPU
copy of the constants is trusted, all values are known before the TAA/TAAU
dispatch. The addon then runs input preparation and NVIDIA evaluation inside
that dispatch call and skips the stock dispatch (`command_action` bypass); the
overlay's "GPU stock TAA" reads about 0. If anything fails before NVIDIA runs,
the stock dispatch runs as usual. While learning, after a CPU-copy mismatch, or
with the checkbox off, the previous order applies: stock TAA, then DLSS merged
with its alpha.

New in this build (not yet tested in game):

- NVIDIA writes straight into the game's TAA output; the 4K resolve pass
  (about 0.08 ms) is gone. Non-finite input pixels are now cleaned by the
  preparation pass at render resolution (written to a private copy that NVIDIA
  reads), so they also never enter NVIDIA's history. Output alpha is NVIDIA's;
  the stock pass only uses it as its own history flag, and its history is not
  used while replacing.
- Fewer state resets per frame: no ClearState when entering the private
  context state (it is always left cleared) and none between preparation and
  NVIDIA (only the three views are unbound); the merge path keeps one.
- GPU/CPU timings (timestamp queries) and the constants text are only
  collected while the overlay is drawn.
- The private 4K output/merge textures are only created for the merge path.
- Switching AA modes (or the render scale changing) no longer shuts NVIDIA's
  runtime down: only its feature is re-created (about 20 ms). Before, every
  switch re-initialized it (about 1.3 s freeze in the log). AA Off still frees it.
- The preparation shader passed a Wine/D3D11 test: depth and motion are
  bit-identical to the previous version with and without the color copy;
  non-finite colors (NaN, ±Inf, half overflow) become 0.

## Live render scale (in game: works; mode switches no longer freeze)

The first version searched the game's heap (over 6 GB at 20–30 FPS for
minutes, never finished). The new search (`engine_scale.hpp`) reads only the
game's exe image (tens of MB), about 1 ms per frame, well under a second:

1. Every `TAutoConsoleVariable`-like static in the exe's data:
   {vtable in the exe's read-only data, heap object, value pointer just past it}.
2. The variable whose object's help text starts with "To render in lower
   resolution and upscale for better performance" (r.ScreenPercentage's help;
   same in UE5's docs).
3. If that is not exactly one: the UTF-16 name `r.ScreenPercentage` in the
   exe's read-only data, the code that loads it (RIP-relative references), and
   in that function (bounds from the exe's unwind table) the static the code
   stores the registered object into, after loading the name.

It needs a value of 1–400% (game and render thread copies). Every write
re-checks the static's link. The log line `Found r.ScreenPercentage` or the
warning says how it was found (or what was seen) with exe offsets.

- DLAA 100%, Ultra Quality 77%, Quality 66.66% and Ultra Performance 33.33% (UE renders
  ceil(size × percentage / 100): exactly 2560x1440 and 1280x720 at 4K;
  66.666667 would give 2561 wide), Balanced 58%, Performance 50%, Custom its
  own 1–100% slider. AA Off, or the checkbox off, puts the game's own value
  back.
- A change from the game's menu becomes the value to restore; ours is written
  back. More than 20 such rewrites in about 600 frames pauses it (retried after 3 s).
- 60 temporal passes after a write: no change in the input width pauses it
  ("no effect", retried); a different width than expected is only noted (engine limits).
- Wine test with UE 4.23-like statics in the test exe (GCC puts all
  initializers in one function, with decoys at the same value on both sides):
  found by help text; by name when the help differs; by name when two help
  texts match; moved link refused; implausible value; nothing found when the
  name is gone. 32 MB of random data, read-only data and code: under 0.3 s
  in this slow VM, longest step a few ms (VM scheduling; about 1 ms normally).

## Settings at launch

The AA mode, live render scale, Custom value, preset, settings mode and Replace
setting are read from ReShade.ini when the addon loads, so DLSS runs without
opening the overlay.

## Custom 1–100%

Custom (live slider) goes down to 1%. Below 33% is beyond
NVIDIA's modes; the closest mode is created at the actual input size. NVIDIA
may refuse very small inputs: the status then shows the creation error and
stock TAA runs until the scale changes.

## No GPU wait for constants (in game: constants about 0.01 ms)

The jitter, camera-cut, size and camera constants used to come from a GPU
readback that made the CPU wait every frame (about 1.0 ms at 33%, 1.8–2.2 ms
at Quality, 5.2–6.0 ms native, plus lost CPU/GPU overlap). `constant_mirror.hpp`
now keeps a CPU copy of the game's own uploads of the two buffers the TAA pass
binds: UpdateSubresource (ReShade reports it for the immediate context only),
Map/Unmap and initial data. Only buffers with the same ByteWidth and D3D11
usage as the bound ones are copied, and only the bytes the pass reads (432 and
2080 at offset 0; larger ring-buffer offsets are not copied).

`ConstantReadback` decides when it may replace the wait:

1. Learning: the exact waiting readback stays in use and is compared with the
   CPU copy of the same frame. After 30 identical frames in a row the wait is
   removed (logged: `CPU copy matched 30 exact readbacks; GPU wait removed`).
2. In use: every frame also queues whole-buffer GPU copies that are compared
   later with `Map(DO_NOT_WAIT)`, so nothing waits. Map events do not say which
   context wrote, so a write the CPU copy did not see is caught by the next
   comparison (usually one to three frames later).
3. Any difference turns the CPU copy off for the session and logs the first
   differing constant (three differences while learning). A frame without
   CPU-copy data uses the waiting readback; GPU copies into a watched buffer
   invalidate it.

Overlay: **Constants** shows the source and counts; **CPU copy uploads** shows
the KB copied per frame. The Wine/D3D11 test (UE-style 512-byte DEFAULT and
pooled 8192-byte DYNAMIC buffers) checked learning, 49 frames without waiting
with all GPU checks equal, usage separation, initial/partial/mapped data, copy
invalidation and detection of an unseen write within one check.

Test: same scene and setting, compare FPS and **CPU constants** with the
previous build, Off vs DLSS (33%) and Off vs DLAA (100%). Send `ReShade.log`
if **Constants** stays on the GPU readback or turns the CPU copy off.

## Ultra Performance and saved Screen Percentage (saved percentage removed in a later build)

- **Ultra Performance (~33%)**: NVIDIA reports no dynamic range below 50%
  (Ultra Performance min = max = 1280x720 at 4K), and the game's whole-number
  setting cannot hit 1/3: 33% renders 1268x713. Inputs outside NVIDIA's
  reported range no longer fall back to stock TAA; the closest mode is created
  at exactly the active input size. The same applies to Custom below 50%.
  Inputs inside the range (all tested modes) are unchanged.
- **Render scale (restart required)** in the overlay: Apply writes only the
  `ScreenPercentage` digits under `[/Script/ExpeditionsRome.RomeUserSettings]`
  in `%LOCALAPPDATA%\ExpeditionsRome\Saved\Config\WindowsNoEditor\GameUserSettings.ini`
  (1–100%). The first Apply saves `GameUserSettings.ini.renodx-aa.bak` and a
  `.renodx-aa.txt` record next to it; Restore writes the previous value back
  (only if the addon's value is still there) and removes both. Encoding, line
  endings and all other bytes are kept; unknown formats (UTF-16, decimals,
  duplicate or missing key) are refused without changes.
- The game writes the value it loaded at startup (or last set in its menu)
  back when it quits. The addon then writes its last Apply/Restore value again
  when it unloads, only if exactly that game value is in the file; a value set
  in the game's menu is kept. (Fixed 2026-10-02: the first version compared
  against the original value, so a second Apply such as 33 -> 100, or Restore
  in a later session, was undone by the game.)
- `saved_scale.hpp` was missing from the handed-over files and was rewritten.
  Its file logic passed a Windows (Wine) test simulating the game's startup
  load, menu changes and write-back on quit across sessions, plus BOM/LF files,
  refused formats and the recovery record.

Confirmed in game (2026-10-02): Custom at a saved 33% created DLSS Ultra
Performance at **1268x713 -> 3840x2160** (driver indicator `UltraPerf(0.3302)`)
with both Fast `0x4B43383D` and Ultra `0xCCB4A156` TAAU. Arena: 148 FPS with
DLSS versus 157 FPS native Off at 100% (157 matches a driver frame cap). NVIDIA
evaluation was about 0.99 ms; the per-frame CPU cost (constants queue + wait
about 1.0 ms, submission about 0.16 ms) is what keeps the 33% path below native.

## Current in-game test: Custom high-scale input detection

This revision fixes the Custom holes reported at 53/54/56/59/63/64/66/69%:
the allocation guard now accepts exact, four-pixel-rounded or eight-pixel-rounded
textures. It also recognizes both low/high-scale compute TAAU permutations for
Ultra and Fast TAA. All finite-value, actual-input bounds, format, zero-origin,
full-output and NVIDIA runtime-range checks remain enabled. Unknown or different
pixel TAA paths still fall back to stock; below 100%, keep Temporal Upscaling on.
The earlier 50–70% holes matched four-pixel-rounded UE allocations. The new
`ReShadeDLSS85test.log` identifies a separate reason for the 71–99% failures:
at 85%, Fast uses `0x201C3D3D` and Ultra uses `0x29C140B2`, previously treated
as native-only hashes. All three captures completed four snapshots with zero
readback failures and show actual 3264x1836 scene/depth/velocity inputs and
3840x2160 history/output. CB input extents, scale, jitter and exposure agree.
This revision determines the preparation convention from the validated active
input/output dimensions, not the hash. Exact 100% retains zero-offset native
preparation; reduced inputs use the captured input-pixel jitter. All six hashes
retain the same format, rectangle and scale safeguards. The user has now
confirmed correct Custom operation with both Fast and Ultra TAA using the
rebuilt addon. Further scene/motion and live-transition testing remains useful;
this confirmation is not a performance measurement.

1. Close the game completely. Build target `expeditionsrome_dlss` with configure
   preset `clang-x64` and build preset `clang-x64-debug` in `D:\Dev\renodx`.
2. Keep the existing game-folder AA symlink to that artifact; it automatically
   uses the rebuilt file after a fresh game launch. The current link is named
   `1renodx-expeditionsrome_dlss.addon64`. If using a copied DLL instead, replace
   only that previous AA DLL. Do not add a second active copy, overwrite the HDR
   addon, or replace the ReShade loader.
3. Leave `src\streamline` alone. No Streamline DLL installation is needed. This
   development build locates `nvngx_dlss.dll` in
   `external\DLSS\lib\Windows_x86_64\rel` under the repository automatically.
   Keep that folder available; this is not yet a portable distribution package.
4. Start the game afresh. Keep Ultra TAA enabled and dynamic resolution disabled
   if exposed. Set Screen Percentage to about 67% for Quality, about 58% for
   Balanced, 50% for Performance, about 33% for Ultra Performance, or 1–100%
   for Custom (below 50%: use the overlay's Render scale Apply). Enable Temporal
   Upscaling below 100%, and save/apply settings. For DLAA, use 100% instead. Keep the user's
   finished `expeditionsromeBRANCHclaude` Release HDR addon enabled, but leave
   DevKit disabled for a clean performance comparison. Start a new game process
   rather than hot-loading the addon.
5. In ReShade **Add-ons**, open **Rome DLAA (experimental)**. The **AA mode
   (experimental)** selector remembers the last mode at launch. Choose the corresponding
   mode. Check its **active** status, an increasing **Successful AA frames**
   counter, and the active-input/output dimensions. The addon changes Screen
   Percentage only when you press Apply. Custom picks the closest NVIDIA
   quality mode; at exactly 100% it uses DLAA.
6. After at least 20 seconds enabled in one scene, capture the CPU/GPU timing
   readouts. Compare off/on FPS with the overlay closed too. GPU queries are
   polled without waiting; CPU/GPU times overlap and must not be summed.
   One-time pipeline/SDK initialization is excluded from the averages. Compare
   Off versus the selected mode at the same scale, then native Off/100% and
   DLAA/100%. First test Balanced/58% and Performance/50% separately. For Custom,
   retest 85% first with both Ultra and High (TAA Fast), then 71%, 75%, 99% and
   100%, including changing between them while enabled. Repeat representative
   low/high scales with High (TAA Fast) after Ultra. A scale or temporal-shader
   change recreates private textures/features and resets NVIDIA
   history; a brief first-frame hitch is possible. Quality itself still only
   accepts near-67% inputs, not 50%.
   Toggle the addon Off and back on before collecting fresh timing averages at
   a new Custom percentage; its averages otherwise span the earlier scales too.
   Compare while stationary, panning, zooming, talking, and entering or
   leaving the ship cutscene. Check character edges, ropes, thin geometry,
   moving characters, highlights, menus and UI. Test a resolution change too.
   Give the image a moment to settle after switching: the engine's temporal
   history is not forcibly cleared when returning to stock TAA.
7. If the status stays on stock TAA, looks wrong, or crashes, turn it off and
   send `ReShade.log` plus the exact displayed status and a screenshot. Do not
   recapture the old HDR-folder temporal probe. Returning to stock requires
   no rebuilt HDR mod; selecting Off or removing only this AA addon suffices.

Never install another DLSS injector alongside this prototype. The user has
confirmed DLAA activation and improved motion quality alongside the finished
**Release** HDR addon; broader scene/cutscene testing remains necessary. The
user's `ReShadeDLSSQualityTest.log` confirms successful Quality activation at
2573x1448 to 3840x2160 with no logged evaluation failures. The new Balanced,
Performance and Custom modes still need in-game motion/scene testing.
The new addon does not modify HDR shaders/settings, including
`expeditionsromeBRANCHclaude`. Save before testing; runtime scene quality remains
unverified for the additional modes.

The next three paragraphs describe the readback-only builds; the checked CPU
copy at the top supersedes their wait.

The first in-game build never reached NGX: its CPU-mirror safety check rejected
the entire device when UE4 created deferred work, even though the main TAA pass
was immediate. This build reads the exact bound constants at that immediate
dispatch instead. The current revision queues both exact CB snapshots before
stock TAA and maps them after the stock dispatch has been submitted, allowing
that work to overlap the wait. It still synchronizes with those GPU copies;
**the wait has not been removed**, and any FPS gain must be measured in game.
An eight-slot asynchronous timestamp ring separates stock TAA, input preparation,
NVIDIA evaluation, and merge/copy GPU intervals; it drops measurements rather
than waiting when full. CPU timings separately cover CB queue/completion and
addon submission. A frame-late readback is not a safe substitute for current
jitter, exposure and camera cuts. Two cached target SRVs accommodate temporal
ping-pong without recreating a view each frame.

The latest uncapped, DevKit-disabled native screenshots show 177 to 89 FPS in
the menu and 277 to 118 FPS on the ship. Native NVIDIA evaluation averages about
3.74 ms; stock TAA about 0.16–0.21 ms, preparation about 0.08 ms, and merge/copy
about 0.13 ms. CPU constants queue/wait averages 5.21–6.00 ms; addon submission
about 0.18–0.20 ms. CPU and GPU intervals overlap, so these are not additive
costs. The safe exact readback still waits: no claim is made that Quality removes
that synchronization or guarantees a net FPS gain. The shared diagnostic CPU
constant cache is not an execution-version-safe substitute for this readback.

The Quality screenshots show 190 to 133 FPS in the menu and 166 to 118 FPS in
the arena, assuming identical near-67% settings for each off/on pair. NVIDIA
evaluation averages about 2.09 ms, CPU constants queue/wait 1.80–2.21 ms,
and submission about 0.18 ms. This is not a comparison against native 100%
rendering. The modes update deliberately retains exact GPU readback: removing
its wait safely requires context-aware CPU upload/execution tracking, not stale
constants or an unchecked diagnostic CPU mirror. No wait-removal gain is claimed.

## Capture reduced-resolution inputs without changing HDR

The new **Capture upscaling inputs (15 seconds)** button belongs to this AA
addon; the old HDR-folder probe is not required. It is available with AA Off.
Selecting any active AA mode cancels a diagnostic capture. Capturing does not enable DLSS,
replace a shader, or change game rendering settings.

1. Keep output resolution fixed (currently 3840x2160), choose Ultra TAA, enable
   Temporal Upscaling, and set Screen Percentage near 67% (or 66% if the slider
   cannot select 67). Save/apply the game settings.
2. With AA Off, click the capture button. Move the camera during gameplay;
   wait 20 seconds before saving the log. The capture itself lasts 15 seconds,
   with bounded, nonblocking GPU readbacks and a two-second pending timeout.
3. Repeat at 50% with Temporal Upscaling on, then at 50% with it off. Keep these
   as separate captures; do not switch settings during one capture.
4. Close the game and send `ReShade.log`, naming each capture's settings. Restore
   100% before turning the current native-only DLAA mode back on.

The 220 files in the `new ones` dump are 110 shader pairs (78 PS, 30 VS, 2 CS),
all byte-identical to files already in the parent dump. The newly exercised
CS `0xCCB4A156` and `0xD8C07EEE` have the same external 27/130-vector CB and
t0-t4/u0 contract as the native variants. PS `0x1CC13002` and `0xAFD833AA` use the
different 24-vector pixel contract. PS `0x57192B01` is a potential later spatial
resampler. The capture now watches twelve compute/pixel temporal and spatial
targets, including the four AA permutations in the latest dump; none of the 110
original CSOs declares b13.

The `new ones 2` dump has 18 complete, new CSO/HLSL pairs: 13 PS, 2 CS and 3 VS.
All eighteen bytecodes are distinct from the earlier parent/`new ones` captures,
and their filename CRC32s match. Original bytecode disassembly declares no CB13.
The dump files are unchanged.

| New hash | Static classification | Addon handling |
|---|---|---|
| `0x4B43383D` CS | TAA Fast upsampling, lower-scale cached variant | Enabled with the existing compute input guards |
| `0xB266ECB6` CS | TAA Fast upsampling, higher-scale uncached variant | Enabled with the existing compute input guards |
| `0x3351BD21` PS | Fast pixel TAA | Diagnostic capture only; stock rendering |
| `0x6827D9DD` PS | Full-quality pixel TAA | Diagnostic capture only; stock rendering |
| Nine weighted-filter PS and three matching UV-offset VS | 6/9/18/27/28-tap filters, four with a second texture | Unchanged; bloom use needs runtime tracing |
| `0x84DA2764` PS | Directional spatial upscale/sharpen | Unchanged |
| `0xA4C19553` PS | RGB copy with zero alpha | Unchanged |

The two new compute variants share the original TAAU b0[27]/b1[130], t0-t4/u0,
active extent, jitter, pre-exposure and camera-reprojection contract. Their stock
filter/history weights differ. The two pixel variants instead use b0[24] and a
different UV/depth-neighborhood contract; their layouts are not interchangeable.
No new tonemapper, LUT builder, DOF or godray pass was identified in this batch.

The capture logs allocated versus active extents, resource/view formats, bound
CB ranges, dispatch or RTV/viewport metadata, exact CB values, and the exposure
texel when available. Shader dumps alone do not prove that a temporal output is
full-resolution. The four captures in `ReShadeDLSSTest.log` now prove:

| Game settings | Active input | Allocated input | Temporal output |
|---|---|---|---|
| 67%, Temporal Upscaling on (menu/load and gameplay) | 2573x1448 | 2576x1448 | CS `0xCCB4A156`, 3840x2160 |
| 50%, Temporal Upscaling on | 1920x1080 | 1920x1080 | CS `0xCCB4A156`, 3840x2160 |
| 50%, Temporal Upscaling off | 1920x1080 | 1920x1080 | Pixel TAA then spatial `0x57192B01` to 3840x2160 |

All active shaders produced four successful samples with no failed readbacks or
deferred temporal dispatches. Jitter matches active-input pixel dimensions;
pre-exposure is `b1[129].y = 1`, not the exposure texture's approximately 1.25.
`0xCCB4A156` was directly observed near 67% and at 50%. The current revision also
registers Ultra high-scale `0xD8C07EEE` and Fast low/high-scale `0x4B43383D` /
`0xB266ECB6`, whose matching external compute contracts were checked against
original bytecode. Actual activation at each quality/scale still needs the new
in-game tests; the overlay and configuration log now identify the active hash.
All pixel variants remain diagnostic-only.

The simultaneous-addon startup crash was independently reproduced without the
game: ordinary Debug STL iterator level 2 misread Release level-0 shared objects.
This target now uses `_ITERATOR_DEBUG_LEVEL=0` in every configuration and links
the matching NGX `nvsdk_ngx_s_dbg_iterator0.lib` in Debug. It keeps `/MTd` and
debug symbols; no global build presets or shared utility structures were changed.
Mixing it with ordinary iterator-2 Debug RenoDX addons is still unsupported.
Renaming addons to change load order cannot fix a shared-object ABI mismatch.

## Proven insertion point and safety limits

- Direct, immediate-context scene TAA `CS 0x29C140B2` and `CS 0x201C3D3D` are
  intercepted. Both are confirmed in the 85% runtime capture with reduced
  inputs and full-sized outputs; their hashes do not imply native resolution.
  Pixel TAA `0x8763A5F8` and the half-resolution DOF temporal
  pass remain stock; their layouts are different.
- Reduced-resolution modes intercept immediate scene TAAU compute variants
  `0xCCB4A156`, `0xD8C07EEE`, `0x4B43383D` and `0xB266ECB6`, only with a
  full-sized output. Adapter scale bands are 64–70% for Quality, 56–60%
  for Balanced, 50–52% for Performance, 32–35% for Ultra Performance and
  1–100% for Custom. Outside NVIDIA's reported range the feature is created
  at the active input size. Custom also accepts reduced inputs
  through `0x29C140B2`/`0x201C3D3D`; exact 100% selects native preparation and
  DLAA independently of shader identity. Zero-origin
  input/output rectangles and exact, four- or eight-pixel-rounded input allocations are
  required; the three padded columns in the captured 67% input are excluded.
  A temporal-shader identity or native/TAAU preparation-convention change at the same resolution also
  recreates the feature, rather than reusing history with different jitter math.
- Current scene `t1` is pre-tonemap RGBA16F; depth `t2` is reversed-Z
  `R32_FLOAT_X8X24`; packed object velocity `t3` is RG16_UNORM. Camera motion
  comes from live `b1[118..121]`; pixel jitter from live `b0[26].xy`.
- Both bound constant buffers are copied in full to reusable private staging
  buffers before stock TAA, then read at the bound D3D11.1 offsets after the
  dispatch has been submitted and the copies have completed (now the learning
  and fallback path; see the top). Buffer
  dimensions, device and bound ranges are checked. Deferred uploads that have
  already executed on the immediate context are supported; a TAA dispatch itself
  recorded on a deferred context remains unsupported. Native copies/maps do not
  change pipeline bindings, and active predication is refused.
  ReShade hooks a buffer's `GetDevice` to return its proxy, so device ownership
  checks compare the unwrapped native identity, not raw proxy pointer equality.
  The owning returned COM reference remains intact. A failed read now reports
  the exact buffer/range/allocation/map reason rather than a generic message.
- Only one full-screen native or supported upscaling view per presentation is supported. Source,
  output, depth, velocity, dispatch dimensions and constant-buffer layout are
  checked. Multi-swapchain, stereo, subviews and other temporal permutations are
  outside this prototype. The latest initialized DX11 swapchain supplies the
  expected dimensions.
- Without replacing (see the top), the original TAA dispatch runs once first. DLAA reads **pre-TAA** scene color
  and writes private RGBA16F. In DLSS, preparation and motion use active input
  dimensions, while NVIDIA output and merge use full output dimensions. Its RGB is merged with the original TAA alpha
  metadata and copied into the original result only after successful evaluation.
  This is deliberately slower than a finished replacement: original TAA is
  retained for the engine's history/alpha contract, not fed into DLAA.
- All native graphics state is restored through D3D11.1 context-state objects.
  Missing SDK/input/support or failed evaluation leaves the original output.
  Nonfinite SDK RGB falls back per pixel to stock RGB; finite HDR values are not
  clipped by the merge.
  Feature history resets on enable, camera-cut flag, skipped views and resize.
  Unsupported SDK scale/settings are recoverable: the next supported input
  can retry without changing the AA mode. Genuine initialization/evaluation
  failures remain latched until a reset, avoiding repeated expensive failures.
- No tone curve, LUT, gamma, gamut, UI brightness or HDR output changes occur.

Private embedded compute shaders follow CRC-style repository naming:
`0xB69D8215` prepares dense current-to-previous **pixel** motion and center depth;
`0xA3450ADB` merges RGB with stock alpha. Neither is registered as a game-shader
replacement. No dumped CSOs are stored in this source folder.
Reduced-input preparation reconstructs unjittered camera coordinates from input pixel centers by
subtracting the captured input-pixel jitter before the camera transform. Native
DLAA retains its original zero-offset preparation. `PixelJitter` reuses the former
padding at byte 72; the preparation CB remains 80 bytes. All modes separately
pass captured jitter to NGX evaluation.

## SDK and verification

Uses the existing public NVIDIA NGX SDK in `external/DLSS`, with this mod's own
project UUID and static-runtime-compatible libraries. No borrowed game/app ID,
Streamline interposer, Luma dependency, vendor edits or OTA update calls.
NGX creates its development cache in `%TEMP%\RenoDX_ExpeditionsRome_DLAA`.
The runtime is looked up next to the addon or the game (see the top section);
release packaging of NVIDIA's DLL is still to do.
The source license does not relicense NVIDIA's SDK/runtime. `Backend` is movable,
not copyable; the adapter serializes evaluation/reset, restores native state,
and releases features outside the Windows loader lock before addon unload.
The preset is the overlay's choice (NVIDIA default per mode, J, K, L or M);
auto-exposure is enabled with explicit pre-exposure. Driver-forced presets
remain outside the addon's control.

The focused Clang x64 Debug addon build passes. `tests/utility_shaders.cpp`
executes on D3D11 WARP and checks camera/object motion direction, nearest reverse-Z
depth selection, unchanged center depth, finite values, non-8-multiple bounds,
RGB/alpha merge, and restoration of compute/graphics/ranged-CB/predication state.
It also passes two signed fractional-jitter/projective reprojection cases,
excludes poisoned padding from 13-wide inputs in 16-wide allocations, and checks
every pixel of a separate 31x17 output's finite HDR RGB/stock-alpha merge.
The D3D11 debug layer is not installed here, so hazard diagnostics are unverified.
`tests/constant_readback.cpp` exercises exact GPU ordering, deferred uploads,
bound offsets/ranges, buffer reuse/resizing and unchanged state. The old
device-wide CPU-upload mirror was replaced by the checked CPU copy at the top.

`tests/performance.cpp` passes on the graphics card: independent GPU intervals exclude
interphase/CB-wait gaps, invalid samples are rejected, ring pressure drops
measurements, and partial captures/moves/device changes preserve safety and
pipeline state. `tests/addon_scheduling.cpp` invokes the actual addon post/finalize
callbacks on the graphics card: a rejected candidate releases its same-frame claim, a valid
later candidate retains it, and advanced Present, expired generation, or disabled
callbacks cancel pending snapshots without replacing newer state. It does not
attach ReShade or initialize NVIDIA. Quality coverage includes the captured
2573x1448 active / 2576x1448 allocation, wrong-scale and excessive-padding
rejection, and a mode change between pre/post callbacks.
`tests/temporal_capture_smoke.cpp` passes on the graphics card for all sixteen targets, each
individually queued with exact CB/exposure snapshots checked after source-buffer
reuse. It also checks duplicate suppression, the eight-pending-slot bound and reset/requeue;
the real ReShade presentation-driven asynchronous drain still needs the
in-game capture above when new permutations/settings are exercised. The user's
four current captures have now validated that drain with zero failed readbacks.

The split `Queue`/`Complete` path passed the existing actual-ReShade/NVIDIA
fixture: CB snapshots remained byte-exact after intervening GPU dispatch and
updates to those same buffers; a later read saw the new data. Cancellation and
duplicate-operation guards passed, as did NGX resize/reset and unsupported
device fallback. Device flags `0x21` are single-threaded and reject deferred
context creation, so that fixture does not claim deferred-replay coverage.
`tests/constant_readback_split.cpp` compiles, but its temporary executables
disappeared before execution; their cause is unconfirmed. No security settings
were changed. The successful actual-ReShade fixture is the runtime verification
for this scheduling change.

`tests/ngx_backend_smoke.cpp` passed on NVIDIA hardware: public SDK initialization,
native DLAA creation/evaluation, ownership moves, resize, reset/reinitialization,
invalid-input rejection and output readback. All RGB was finite; outside the
driver's DLSS indicator, the constant-color test had no differences greater than
32 half-float ULPs (maximum observed: 15). This is not a substitute for in-game
motion/scene-cut tests.
The extended backend smoke test also passed with the actual ReShade loader on
NVIDIA hardware: active 2573x1448 on a 2576x1448 allocation to 3840x2160,
1920x1080 to 3840x2160, and 960x540 to 1920x1080. Poisoned input padding did not
leak, all output RGB was finite, and native callers omitting output dimensions
remained compatible. Quality/native transitions, output resize, reset/move and
invalid dimensions/modes/aliases/device ownership were checked. These are
synthetic constant-color, zero-motion tests, not proof of in-game SR quality.
The unsupported WARP-device test also returns false and latches fallback without
per-frame initialization retries. A reproducible hardware smoke-test build
command is included at the top of its source file.

The current backend smoke test passed 26 synthetic scenarios on the NVIDIA GPU
under the real ReShade loader: Balanced around 58%, Performance at 50%, Custom
50/53/54/56/58/67/69/75/85/99/100%, ascending/descending scale and mode transitions, padding,
resize/reset/move, invalid-input recovery and unsupported-device fallback. SDK
Quality/Balanced/Performance each report a 1920x1080–3840x2160 supported range
at 4K on this installed runtime. Exact-native Custom creates DLAA. Feature
creation uses the SDK's returned optimal dimensions; evaluation passes the
actual active rectangle. Above-optimal Custom inputs were checked repeatedly
after reconfiguration. RGB remained finite, padded pixels did not leak, and
maximum constant-color error was 15 half-float ULPs outside the existing NVIDIA
driver indicator. This does not establish in-game motion quality or FPS.

The current scheduling fixture passes 37 named scale/layout cases plus existing
cancellation/ownership tests against the actual adapter callbacks. It covers
fixed-mode boundaries, Custom 50/58/67/80/85/99/100%, CB-derived native/reduced preparation,
aspect and padding checks, and nonfinite/fractional/zero-size rejection. It
also checks every integer Custom percentage from 50 through 100 with UE-style
four-pixel-rounded allocations for both Ultra and Fast shader identities (102
frames), using the captured `0x29C140B2`/`0x201C3D3D` high-scale identities,
plus the six-entry registration mapping. Twenty-four additional same-hash
100%/85% transitions verify that stale initial flags cannot override the CB-derived
preparation convention. It constructs frames directly.
`tests/addon_on_command.cpp` additionally passes 42 cases through the actual
pre/post/finalize callbacks with typed ReShade API mocks and real texture
bindings and CB snapshots. It reproduces 29/201 at 71/85/99/100%, verifies
mode-scale rejection and malformed-resource/CB/dispatch fallback, and checks
claim/runtime ownership. It does not initialize NVIDIA or intercept a game;
high-scale activation, motion quality and live transitions still need in-game
testing. The Clang x64 Debug addon target and
standalone actual-DLL attach/detach checks also pass; Release-compatible shared
registration was checked in both loading orders. No HDR source files changed.

The previous working Quality-only addon was preserved at
`%TEMP%\exprome_before_scaling_20261002\renodx-expeditionsrome_dlss.addon64`.
Close the game before restoring that file over the Debug build output if needed.

The working all-mode addon from before this Custom fix was preserved at
`%TEMP%\exprome_before_custom_fix_20261002\renodx-expeditionsrome_dlss.addon64`.
Close the game before restoring it over the Debug build output. Its SHA256 is
`64D07E7CFA5EAE8FB70324C75EB82FB5935EDB6B71750C6CEA1AE32DA0B78DF4`.

The working addon immediately before the high-scale detection fix was preserved
at `%TEMP%\exprome_before_high_scale_fix_20261002_268aa45b\renodx-expeditionsrome_dlss.addon64`.
Its SHA256 is `FFDD1397C18AE900F41476E46046B461C78817C9EAF56E7D802F5E3F2E7D0EAD`.
Close the game before restoring a backup over the Debug output.

Off-game startup tests also passed for the actual rebuilt Debug addon, alone
and with a Release shared-registration fixture in both loading orders. Attach
and detach balanced events, overlays, shader callbacks and addon registrations.
The current six AA plus twelve capture registrations total eighteen standalone,
or nineteen with the Release probe; all three fresh-process checks passed.
The host used minimal ReShade stubs, not the game or real HDR/DevKit addons;
fresh in-game validation is still required.

The proxy-aware readback fix also passed an isolated test with the actual
ReShade 6.8.0.2155 loader and game device flags `0x21`: two proxy-created
4096-byte CBs bound through the proxy context were read byte-exactly through
the native context, including the real hooked `GetDevice` behavior. Native NGX
evaluation with proxy-created textures also passed, including resize/reset and
unsupported-device fallback. No game or HDR addon was loaded for this test.

The NVIDIA DLSS information indicator may be enabled through the NVIDIA driver's
`ShowDlssIndicator=1024` setting on this machine; this produces SDK overlay pixels
in synthetic tests. The prototype does not change that registry preference.

References: [NVIDIA NGX/DLSS guide](https://github.com/NVIDIA/DLSS/blob/main/doc/DLSS_Programming_Guide_Release.pdf),
[D3D11 context-state restoration](https://learn.microsoft.com/en-us/windows/win32/api/d3d11_1/nf-d3d11_1-id3d11devicecontext1-swapdevicecontextstate).

## Below-50% engine-scale probe (restored; override not honored)

The addon still follows the engine's actual input scale. Its saved-percentage
control (see the top) needs a restart; there is no live engine control.
`tests/engine_scale_probe.ps1` prepares a fixed 33.333333% restart-required probe.
With explicit user approval, it was applied on 2026-10-02. Only the 50-byte
SystemSettings/ScreenPercentage addition was made; the original 979-byte file,
its attributes and a checksum manifest were preserved. GameUserSettings.ini
was unchanged. No addon rebuild or HDR modification was needed.

The retained recovery directory is
`C:\Users\arshi\AppData\Local\Temp\RenoDX_Rome_EngineScaleProbe_20261002_160649_80e36679cac7440ca2dcfab269bb4aec`.
Original Engine.ini SHA256: `065E61D348C59D0C3C327C87F817A3AB33937691EE021E06B7BFD5EFC1913A6E`.
Applied Engine.ini SHA256: `CDC0A5ACA9FB29FA9184ECDBE6F0CA58BDD82E993B18AB3EDBFC8457471E6C34`.

`ReShadeDLSS33test.log` generation 2 captured Fast TAA `0x201C3D3D`:
all four samples used active input **2727x1534** (allocation 2728x1536),
output **3840x2160**, and CB0[26].z **0.710156261920929**. The summary reports
2481 commands, four completed samples, zero failures and zero deferred readbacks.
Thus rendering stayed at about 71%, despite the Engine.ini 33.333333% override.
The log does not establish whether the game ignored or overrode that CVar;
below-50% rendering and Ultra Performance remain unproven. The menu label alone
is not the evidence for this conclusion.

The game reserialized blank lines around the newly appended SystemSettings
section. Its rewritten Engine.ini was preserved as `Engine.ini.game-rewritten`
in the recovery directory (SHA256
`BECAE37CF0D3450F8FAF95C28C543283D16B203C91B7144450669B0E2124291E`).
After verifying that no settings other than the probe differed from the original,
the probe section and its extra blank line were removed with the game closed.
The restored file matches the original SHA256 above exactly: 979 bytes,
attributes 32, no ScreenPercentage override. GameUserSettings.ini is also
unchanged (SHA256 `AB259986923AF7D9F0ED01517F664A2742CF44A118048820EB678065E4641DE1`).
No addon rebuild or HDR modification was made for this capture or rollback.

The probe script's Restore operation deliberately requires its exact applied
hash and refuses intervening edits. Review any differences and preserve a recovery
copy before manually removing only an owned probe; never force an unchecked
backup overwrite. Do not repeat this Engine.ini probe or modify another game
configuration file without approval for the new test.
The script's ten fixture scenarios cover exact UTF-8/UTF-16, BOM/newline/attribute round
trips, preserved settings, reapply/conflict rejection and game-running guards;
an edit injected during restore verification is also preserved and rejected.
They do not prove the shipping engine accepts the override.

## Saved Screen Percentage probe (33%; confirmed and restored)

With separate user approval on 2026-10-02, the game was closed and only
`ScreenPercentage=71` was changed to `ScreenPercentage=33` in
`C:\Users\arshi\AppData\Local\ExpeditionsRome\Saved\Config\WindowsNoEditor\GameUserSettings.ini`,
under `[/Script/ExpeditionsRome.RomeUserSettings]`. The integer spelling follows
the existing saved value; fractional parsing and limits at other percentages
have not been validated.
Byte comparison against the original confirms this is the only change: the
2664-byte file's UTF-8/CRLF format and attributes 32 are preserved. Fast TAA
(`sg.AntiAliasingQuality=2`), Temporal Upscaling on, dynamic resolution off,
3840x2160 output and `sg.ResolutionQuality=100.000000` are unchanged. Engine.ini
still matches the original hash in the restored probe section above. No HDR or
AA code/binary changes and no rebuild were needed.

The retained recovery directory is
`C:\Users\arshi\AppData\Local\Temp\RenoDX_Rome_SavedScaleProbe_20261002_163146_bb129ddf00e44305a302a68d5311796c`.
It contains the exact `GameUserSettings.ini.original` and `manifest.json`.
Original SHA256: `AB259986923AF7D9F0ED01517F664A2742CF44A118048820EB678065E4641DE1`.
Applied SHA256: `DD8ECA850CC7FB52DF5D279C2C847F778C72D9768CF2C93BEBBD4C2D2A578F32`.
Do not use `tests/engine_scale_probe.ps1` to restore this different probe.

`ReShade33Test.log` generation 2 confirms that the saved setting was honored:
Fast TAAU `0x4B43383D` used active input **1268x713**, input allocations
**1268x716** (four-pixel padding), and temporal output **3840x2160** in all
four samples. CB0[26].z is about **0.33020833**; output rect CB0[23] spans the
full output, and input origin CB0[24] is zero. The summary reports 3467 commands,
four completed samples, zero failures, eight CB readbacks and zero deferred
readbacks. Thus the game supports actual rendering below its menu's 50% minimum
through this saved setting. The menu label and blur were not the proof: the
captured active input was. Integer 33% does not produce exact 1280x720 at 4K.

The AA addon was Off for this capture. This was stock TAAU, not DLSS Ultra
Performance. This test proves a restart-based configuration path, not a live
engine CVar API. Below-50% DLSS creation is described at the top.

With the game closed, the unchanged applied file and original backup were
verified, and only `ScreenPercentage=33` was restored to `ScreenPercentage=71`.
The resulting file exactly matches the original SHA256 above: 2664 bytes,
attributes 32. Engine.ini also still matches its original SHA256. The manifest
now records Restored; the recovery copy remains available. No HDR files or AA
code/binaries changed, and no rebuild was needed for this probe or rollback.

## Next stage

Test replacing the TAA pass, the live render scale and Custom down to 10% in
game. What remains is mostly NVIDIA's evaluation, set by the preset.
Changing the SDK enum alone cannot reduce the game's rendering workload.
Simply changing the SDK quality enum is not a performance-upscaling implementation;
this adapter explicitly uses independent active render and full output extents.
Stock TAA/TAAU is retained until bypass can preserve permutation-specific
alpha/history and safe fallback.
No changes to the user's completed HDR shaders are planned.

## Sliders (2026-10-11)

Every graphics setting is a slider over its choices, showing the current one (as Ryse's options), with steps between
neighbouring choices: every whole number across small gaps (cascades 6 -> 10: 7, 8, 9), the 1-2-5 numbers across gaps
of more than 2x (draw distance 3 -> 20: 5, 10). Choices are saved by value in a new ReShade.ini section
("... Graphics Values"; "game" = the game's), so added steps never change a saved choice; the old index section is
not read (press a preset once).

## Optional (changes the look) (2026-10-11)

From ATN's old Engine.ini, in no preset (EXACT, the game's value or this one): r.AmbientOcclusionMaxQuality -100,
r.AOApplyToStaticIndirect 1, r.DistanceFieldShadowing 1, r.DistanceFieldAO 1 (both nothing without mesh distance
fields; r.GenerateMeshDistanceFields registers 0), r.ContactShadows 1 (registers 1), r.CapsuleShadows 1,
r.LensFlareQuality 3 (registers 2), r.SSR.MaxRoughness 1 (registers -1).

## Beyond MAX, tooltips (2026-10-11)

"Beyond MAX (+different AO)" (own line): Maximum plus the Optional group's values (AO highest quality -100, AO on
baked lighting, lens flare 3). r.SSR.MaxRoughness 1 moved into Maximum (Lighting and reflections). Removed from the
Optional group: distance field shadows / AO, contact and capsule shadows (the game has them at 1). Every setting has
a short tooltip.
v10: "AO on baked lighting" (r.AOApplyToStaticIndirect) removed (a stylistic double darkening, ATN); the preset is
"Beyond MAX" (Maximum + AO highest quality -100 + lens flare 3).
v11: presets Game's own / High / Ultra / Extreme / Insane (old Maximum) / Max (old Beyond MAX), one line. Every
preset sets every setting (KEEP: the game's) except the player's own (PLAYER_SETTINGS: volumetric fog's four, shaders
on load; Game's own resets them too), so no older choice stays. Max: every setting's best choice (HIGHER: highest,
LOWER: lowest, EXACT: Insane's value, else the optional one's): object detail 0.0001, grass 10, distant object
shadows 64 / 32, AO -100, lens flare 3. Checked by simulating every preset on every row.
v12: Reflections on rough surfaces (r.SSR.MaxRoughness 1) in Extreme, Insane and Max. Every preset, Game's own
included, sets every setting but shaders on load (NO_PRESET_SETTING, in no preset so it is never reset by accident);
volumetric fog gets the game's in every preset (Max's EXACT rule: Insane's value, else the optional ones' extra, else
the game's). Simulated: 50 of 51 settings set by each preset, every value a valid choice.
v16: less CPU. Constant mirror: until the TAA pass's constant buffers are watched, every map, update, copy, new and destroyed resource returns at once (no GetDesc, no lock).

v21 (ATN's batch): section headings as Ryse's DLSS overlay: DLSS lavender (its settings' text too), Graphics pink,
Advanced green.

v22 (ATN's batch, untested in game): the missing global illumination, from the engine itself: Optional (changes the
look) offers UE 4.23's screen-space global illumination (r.SSGI.Enable 1, off in the game), its quality (r.SSGI.Quality
1-4) and full resolution (r.SSGI.HalfRes 0); in no preset. Screen-space reflections were already there (r.SSR.Quality,
r.SSR.MaxRoughness). Contact shadows have no engine switch in 4.23 (a per-light setting); a screen-space shadows pass of
the addon's own is a follow-up.

v23 (ATN's batch, untested in game): **Frame generation (Experimental)** with DLAA / DLSS. NVIDIA's DLSS Frame Generation + Reflex through Streamline, Tales of Arise's (talesofarise_dlss/frame_generation.hpp,
ported from Phantom FX by Bustanity, MIT: PHANTOM_FX_LICENSE.txt), now shared: the game's swap chain is replaced by a
stand-in whose back buffer is copied into a D3D12 swap chain Streamline presents (DXGI's CreateSwapChain and
CreateSwapChainForHwnd hooked behind ReShade), DLSS's depth and motion copied each frame, the camera given per game.
Setup as Tales': copy `sl.interposer.dll`, `sl.common.dll`, `sl.dlss_g.dll`, `sl.reflex.dll`, `sl.pcl.dll` and
`nvngx_dlssg.dll` (Streamline SDK 2.14.16, `bin\x64`) next to the addon, tick **Frame generation (Experimental,
restart)** and restart the game; modes 2x-6x, Dynamic, Off (Reflex only), Reflex Boost. RTX 40 or newer, hardware
GPU scheduling, HDR10 or SDR output (no scRGB). The stand-in path is GPU-tested with fg_test (CreateSwapChain and, FG_HWND=1,
CreateSwapChainForHwnd); untested in this game. Camera from UE
4.23's View (Tales' 4.21 rows + 4: ViewToClipNoAA 32, ViewForward / Up / Right 56-58, WorldCameraOrigin 63,
ClipToPrevClip 118; reversed infinite depth, far = UE's world size). The HUD-less image after the tonemapper's ten
permutations (the HDR addon's t00-t09, through its swap chain shader); at sizes other than the back buffer's (DLSS
before the upscale) none: frame generation then runs without it.

v24 (ATN's batch 2, tested in game at the main menu, DLSS Balanced + FG): **Contact shadows (Experimental)**, a slider
in Graphics (Off, 0.1-10% of the screen; Max preset 3%, Game's own Off). Unreal's own: the game's sun light shader
(ps 0xC38C91CD, its deferred light draw with the light-rectangle vs 0x7C21DA11) already holds UE's contact shadow march
(ShadowRayCast, 8 steps toward the light), the game just gives its sun a ContactShadowLength of 0. Before that draw the
light's constants (ps b1, FDeferredLightUniformStruct, c1.z the length; positive: a share of the screen) are copied with
the length set (cs 0x7A1E0D43 in the addon's own context state, then CopyResource) and the copy is bound for the draw;
the game's binding comes back after it (contact_shadows.hpp). Only draws with that vertex shader and 144-256 bytes at
ps b1 (UE 4.23 draws only directional lights as a rectangle; the other passes with it bind the View there). Works at
DLSS below 100% (the march is in the render's own pixels). In game at 10%: shadows behind feet on the planks, under
a bag and in the grass; Off unchanged. The one-frame trace (`renodx_trace_now` next to the exe) also saves each traced
shader's bytecode to `tales_frame_trace_shaders` (when the DevKit keeps it).

v25: frame generation's frame rate limit, resize fix (frame_generation.hpp, shared with Tales, Ryse, Shogun 2):
- **Frame rate limit** (frame generation settings, 0-240 fps; ReShade.ini FrameGenerationFrameLimit): NVIDIA Reflex's
  cap for the rendered frames (frame generation multiplies them). A cap the game always reaches keeps the frame rate
  steady: less VRR flicker on OLED displays (ATN's Ryse flicker with frame generation: PresentMon at 2x showed even
  pacing, 11.6 ms between display changes with 0.66 ms deviation, so the flicker comes from the base rate's swings and
  hitches, which the cap smooths).
- Frame generation stays off for two presents after a resize: off and on in the same frame raced Present inside
  Streamline (its "repeated slDLSSGSetOptions" warning at every resize; the screen could keep showing old frames after
  the startup fullscreen switch).
- Debug: ReShade.ini FrameGenerationReflexSleep=0 skips Reflex's sleep after each present (its markers stay).

v26 (ATN's batch 3, untested in game; the helper GPU-tested): **Ray tracing (Experimental)**, a tree under the Contact
shadows slider. Needs an RTX GPU and the Total War helper (renodx-tw-dlaa64.exe, D3D12\D3D12Core.dll) next to the
addon; restart the game after turning on the first effect (ray_tracing.hpp, twattila/rt_core.hpp).
- The scene: Unreal 4.23's depth prepass into the scene depth, streamed out through the game's own vertex shaders (the
  shadow maps' and custom depth's other depth buffers stay out), in metres. Alpha-tested materials (a prepass pixel
  shader that discards and samples t0 at a texture coordinate: foliage, cloth, fences) stream out their UV too and are
  alpha-tested in the rays against t0's alpha; masks read another way stay out (tiled ones are in since 2026-12-22). Characters (bone indices, or
  the skin cache's vertex buffers) every frame. Checked offline on the game's dumped shaders (tools\expeditions\
  classify_test.cpp): masks found in TEXCOORD0, tiled masks left out (then), characters solid and skinned.
- Ray-traced sun shadows (since 2026-12-22 in place of the game's, see the fix round above; then): the darker of the game's (its whole-scene shadows faded to the static ones with distance, as
  its light shader does) and the rays', put into the light attenuation before the sun's deferred light draw: also past
  the shadow maps' range. The Contact shadows step aside while it runs (no double work). Shadow softness 0-3 degrees.
- Ray-traced ambient occlusion: the darker of the screen-space AO and the rays' (the sky and reflection pass reads it).
- Ray-traced light bounce: the sun's light bouncing off what it hits, traced (or path traced) from the scene right after
  the sun's light draw, resolved over frames and added times the diffuse colour (strength, rays, range).
- Ray-traced reflections: in place of the screen-space reflections (their draw is left out; needs them on in the game):
  the rays' light where they met a surface, the reflection captures and the sky for the rest. Samples 1-8.
- Path tracing: the light bounce's and the reflections' rays go on bouncing (bounces 1-4).

v27 (ATN's batch 4, untested in game; the helper GPU-tested): **Ambient occlusion at a quarter rate** (one pixel of each
2 x 2 traced a frame, in turn: a quarter of the rays). Less CPU work a frame (static meshes the scene holds only marked
drawn). helper21 (in the zip): the last zip's helper19 stalled each request (its partitioned TLAS, now off); ReSTIR GI
for Path Tracing (about a quarter of the noise).

v28 (ATN's batch 5, untested in game; the helper GPU-tested): helper22 (in the zip; bridge v11): ReSTIR GI v2
(compared with Embark Studios' kajiya, MIT / Apache 2.0, not copied: a light switched on or off shows within 3
frames), the partitioned TLAS fixed and on again.


### F1 helper lifetime repair (2026-11-09, GPT-6 Astra)

AddonUninit now shuts down the shared helper bridge after unregistering its users. The watcher exits before module unload; child process and IPC ownership are released. Shutdown drains outstanding GPU fence generations, with ordered CPU fence recovery only after confirmed helper exit. Failed launches clean up partial ownership and existing IPC sessions are not overwritten.

Offline checks: x86/x64 production-header tests cover process/thread cleanup, failure injection, 20 reloads with stable handle counts, and three interleaved D3D11/D3D12 WARP fence generations under normal completion and forced shutdown. No game was launched. Manually check helper-enabled unload/reload and device recreation, then repeat the reported battle. The original battle freeze is not proven fixed; unexpected mid-run helper failures remain audit F7.

v29 (2026-11-15 UE4 round, untested in game): the engine is UE 4.23 (the exe's build string `++UE4+Release-4.23-CL-0`;
earlier notes and comments said 4.26; the read slots stay). Screen-space global illumination is one row,
`r.SSGI.Quality` (Optional, Max preset 4, slider 1-4): this exe has no `r.SSGI.Enable` / `r.SSGI.HalfRes` (the two
rows never resolved); its registration default is 0 (off), the renderer draws it above 0 and clamps the quality to 1-4.
  The fast draw dispatch opt-in. The live cvars (engine_cvars.hpp, its UE_4_23 table: FindConsoleVariable 0xA0 + bool,
  AsVariable 9 / 10, Ref getters 15 / 16), engine_scale, constant_readback, performance, native_state, code_patch and
  constant_mirror are Tales of Arise's DLSS add-on's copies (one place for both games); log lines keep [Rome AA ...].

Fix round 2026-11-16 (untested in game): Bend Screen-Space Shadows and GT-VBGI on by default (ATN; rows saved off cleared
once, SettingsRevision 3); one GI method: r.SSGI.Quality 0 while GT-VBGI or the rays' light bounce / paths replace it (the
game's value back after); a saved DLSS becomes XeSS on Intel, else FSR; the sun's diffuse light (LightColor x View 129.y /
pi) into the rays' sun texture texel 2 (used once the helper is told it is given); Trace One Frame calls the tracer
directly; the jitter cycle counts only while Upscaling Details is shown; About credits GT-VBAO / GT-VBGI, Bend, SMAA /
CMAA2 / FidelityFX SSSR and Detours; Peak / Paper White / UI hidden under Output SDR. Then: page 1's first line "Use this
in-game setting: Brightness 40." (the game's display gamma is 1 + 0.03 x Brightness, its default 50 = 2.5; 40 = Unreal's
2.2, the LUT's gamma 1); Two Shadow Cascades Under Rays (Experimental, off: r.Shadow.CSM.MaxCascades at most 2 while the
rays' sun shadows run); test/tw_ue_patterns runs the add-on's byte patterns on the Shipping exe.

Path-Traced Ambient round 2026-11-16 (tpa_, untested in game): **Path-Traced Ambient** (with Path Tracing): Unreal's
sky light into the paths' sky (the helper's ambient cube, sun texels 3-8: the View's SkyIrradianceEnvironmentMap
c163-c169 at the six axes x SkyLightColor c162 x the light output scale c129.y, ray_tracing.hpp OnLightRectangle), and
its diffuse part out of the sky light passes skylight00-02 (6C9A1DD0, 62008428, 5E77BB26; shared.h ExrPathAmbient, a
1 x 1 switch at t120 while the paths bring it) so it is counted once; the subsurface / two-sided sky and every specular
term stay. The rays' AO is off under it (one AO method). Experimental and off (path_ambient_tested = false).
test/tw_vanilla_exact: ExpeditionsSky (off = the game's bytes), ExpeditionsSkyPaths (the switch on: only the diffuse
sky gone).

AO round 2026-11-16 (tpa_, untested in game): one AO method at present: GT-VBAO's constant 0 while the rays' AO or
Path-Traced Ambient runs (the row keeps its value); under GT-VBAO r.AmbientOcclusionLevels at most 1 (its lower levels
2491478D / A45907DE and their setups, 0.57 ms at 4K DLAA, feed only the levels' result GT-VBAO replaces; the one-level
pass ao01 BD381E21 has the same GT-VBAO as ao00). New **No Distance Field AO Under Ours (Experimental)** (off):
r.AOQuality 0 under GT-VBAO, the rays' AO or Path-Traced Ambient (DFAO 0.30 ms; skylight01 / 02 are the sky light
passes without it). The 8-bit targets before the tone mapper carry no HDR colour (SSAO levels, the screen shadow
mask, HZB): nothing to unclamp.

ATN 2026-11-16 23:0x ("Let's not stack the game's on top of ours"): the distance field AO is off whenever GT-VBAO,
the rays' AO or Path-Traced Ambient runs, always (the Experimental row is gone; r.AOQuality the game's value back
after).
