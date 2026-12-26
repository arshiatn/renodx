# RenoDX — Expeditions: Rome (UE4, DX11)

## Next release: notes draft

- Fixed: with **NVIDIA's NRD** as the denoiser, the ray-traced sun shadows and ambient occlusion follow the fine surface detail of
  the frame they are traced for, as in NVIDIA's own sample. (Not run in game.)
- Changed: Settings preset **Off** shows the game's own picture. The graphics rows stay as you set them.
- Changed: with DirectX 12 or Vulkan set in the game's Engine.ini (`DefaultGraphicsRHI`) the add-on stays off and says so in
  ReShade.log, as with the launch options: it is for Direct3D 11. Before, the game could freeze there. (Not run in game.)
- Fixed: **Peak** goes down to 100 nits: a display under 400 nits was set back to 400 at each start.
- Fixed: with the upscaler off and frame generation off, the video memory of the add-on's DLSS, FSR or XeSS is given back. Before,
  it stayed taken until the game was restarted. (Not run in game.)
- Changed: at the first start RenoDX turns off ReShade's own add-ons **Generic Depth** and **Effect Runtime Sync**, once, from the
  next game start on. RenoDX uses neither, and Generic Depth costs a little speed. ReShade effects that need depth (MXAO, ray-traced
  GI) need Generic Depth: turn it on again on ReShade's Add-ons page and restart; it then stays on. (Not run in game.)
- Fixed: with the game's FXAA at one of its higher qualities the whole picture ended at Paper White in HDR. Any other pass of the
  game behind the tone mapper keeps the bright light now, too. (Not run in game.)
- Changed: settings saved at an old standard value move to the new one once: Screen-Space Shadows, the Light Bounce (GT-VBGI),
  Auto Thickness, Texture LOD Bias on All Textures and NVIDIA Reflex on, Balanced ReSTIR Light Ray Traced, and Ray-Traced Shadow
  Softness. Set them again if you liked yours better (NVIDIA Reflex On + Boost too).
- Changed: **Balanced ReSTIR Light** is Ray Traced by default, with Reset and with **RT/PT**, as RTX Remix at its High and
  Ultra quality: bounce light right beside objects is no longer a little dark. A little heavier than Basic. A preset saved at
  Basic, the old default, takes it once; pick Basic again under Global Illumination's More Options if you want it. Off stays.
- Changed: without Ray Reconstruction and NRD, the ray-traced bounce light kept over frames follows NRD's test for the same
  surface: less trailing at edges, steadier ground seen flat; at Half and Quarter resolution it no longer slides.
- Changed: Ray Reconstruction's presets D and E are gone; a setting saved at one of them moves to NVIDIA's default.
- Changed: **DLSS Ray Reconstruction** is on by default (NVIDIA's Default) and runs only while something is ray-traced. A saved Off, the
  old default, goes on once; turn it off again if you liked that better. (Not run in game.)
- Changed: Reset and a first start give the traced Light Bounce Rays 1, Range 50 m, Resolution Full and Path Tracing Bounces 1.

RenoDX outputs HDR10/scRGB through a swap chain proxy. Keep the game's own HDR setting off.

**One add-on** (UE4 merge round, 2026-11-15): the former DLSS add-on (`renodx-expeditionsrome_dlss.addon64`: DLAA /
DLSS, the live render scale, frame generation, the live graphics settings and ray tracing) is part of this add-on
(`dlss_graphics.hpp`, its history in `README_DLSS.md`). Remove the old `renodx-expeditionsrome_dlss.addon64` from the
game folder (the install tool renames it aside).

Pages (Settings Mode, as Attila's): HDR & Effects (every HDR row: no Simple / Advanced any more), Graphics 1 of 2
(`twattila/graphics_page.hpp`: Anti-Aliasing and Upscaling with DLSS, FSR and XeSS and their modes, Ray Reconstruction,
Frame Generation and Reflex, the Reset / No RT/PT / RT/PT presets, Shadows, Ambient Occlusion with GT-VBAO, Global
Illumination, Reflections, Ray Tracing Extra Options; then Upscaling and Tools: Live Render Scale, Replace the Game's TAA
Pass, Upscaling Details, Trace One Frame, Capture Upscaling Inputs), Graphics 2 of 2 (the live cvar table,
`talesofarise_dlss/graphics_table.hpp`, with its presets and Contact Shadows under Shadow quality). The overlay's
`[Rome AA]` keys go into the page's once (`Migrate`, `[renodx] SettingsRevision 1`; a preset's own key is kept; preset E
becomes K; frame generation on: its multiplier, Reflex (+ Boost) and frame limit), the cvar choices stay in
`[Rome Graphics Values]`. Output's default is Auto. Ray-traced effects need an upscaler now (as on every page); leaf
opacity micromaps start off here.

Upscaling, Ray Reconstruction, frame generation and Reflex go through the TW helper (`renodx-tw-dlaa64.exe`,
`twattila/dlaa_bridge.hpp`, `twattila/frame_generation.hpp`, `twattila/reflex.hpp`; `talesofarise_dlss/upscaling.hpp` holds what the
bridge is asked for), as in the Total War games: the in-process NGX and Streamline code is gone (no NVIDIA DLL in the
add-on, no `nvsdk_ngx` link). The helper's DLSS has no inverted-depth flag, so the DLSS-inputs shader
(`0xB69D8215.cs_5_0.hlsl`) writes 1 - depth. FSR and XeSS get the forward projection (Unreal's reverse-Z turned around).
Without the helper next to the add-on (the HDR-only download) the add-on is HDR alone: the upscaling and ray tracing rows
show the full-download note, Anti-Aliasing stays at the game's TAA, nothing waits.

Tools as Attila's: the Upscaling Debug View (Motion Vectors: the merge shader `0xA3450ADB.cs_5_0.hlsl` draws the motion
and colour the upscaler got, before the tonemapper; it turns Replace the Game's TAA Pass off while shown), the Ray Tracing
Debug View and Scene test (drawn over the tonemapper's output, `twattila::rt_scene::OnTonemapDrawn`), Record Ray Tracing
Profile, Time Each Pass (`twattila/pass_timing.hpp`, `expeditionsrome_pass_timing.txt`). The rays' and paths' methods
read Experimental (no game run has shown them here yet).

Windows display scaling above 100%: "ExpeditionsRome-Win64-Shipping.exe" (`ExpeditionsRome\Binaries\Win64`) ->
Properties -> Compatibility -> Change high DPI settings -> Override high DPI scaling behavior, scaled by Application.
Without it the game renders at the scaled size (4K at 175%: 2194x1234). HDR works there since 2026-12-22 (Unreal rounds
its buffers up to 4 pixels, 2196x1236, which the add-on now takes for the picture's shape: 1366x768 too); DLSS, FSR and XeSS
start there too (built only, not run in game), at the smaller size.

Direct3D 11 only. With the launch option `-d3d12`, `-dx12`, `-vulkan` or `-opengl`, or with
`DefaultGraphicsRHI=DefaultGraphicsRHI_DX12` (or `_Vulkan`) in the game's Engine.ini, the add-on stays off and says so in
ReShade.log.

Broken pixels (2026-12-25; built, not run in game): one broken pixel could stay as a growing black or bright spot in Global
Illumination and reflections. Fixed.

## Rendering modes

| Mode | What it does |
|---|---|
| SDR | The game's native SDR tonemapper (UE4 Filmic) and LUT headroom. The original UNORM clipping stages are emulated, then the scene is scaled by Paper White. FP16 and original 10-bit LUT quantization are not identical. |
| HDR (UE Extended) | Default (v16). marat569's UE Filmic Extended from RenoDX UE Extended (`src/games/ue-extended`), ported at its defaults in `ue_extended.hlsli` (Tales of Arise's copy, shared since 2026-11-15): Pumbo's blue correction (0.6, exact inverse), film black clip 0, the film curve below mid gray and its mid-gray tangent above (no shoulder), blended 37.5% back to the curve (Blend Factor 50), the game's post grade (incl. fades), then a per-channel C-infinity shoulder in blue-corrected AP1 from the tone mapped mid gray to Peak. Brighter than SDR above mid gray (UE defaults: scene 1 -> 1.08 vs SDR 0.72). Kept: the game's gamma (cb0[27].y), which UE Extended leaves out. Optional grading sliders (v17: Exposure, Highlights, Shadows, Contrast, Saturation, Highlight Saturation) run PsychoV31 grading before the curve, on the mid gray anchor too; all at 1 they are skipped. Like RenoDX's UE Extended addon, always UE's film curve (also if a scene used UE's legacy tonemapper; v23, before: fell back to PsychoV31). Replaced the Pharaoh-style Extended (SDR-matched colors, v15 and older). |
| HDR (PsychoV31) | Replaces the game's tonemapper with PsychoV31, like Pharaoh: Dynasties' Psycho mode: only the artist's grading (white balance, color grading, fades) is kept, with PsychoV31's own contrast (1), shadows and colors, anchored on the game's mid gray. No film curve or ACES parts. |
| HDR (PsychoV35) | Recommended (2026-11-12). Musa's custom PsychoV35 (`twattila/psycho_test35.hlsli`, shared with Attila and WH3) with its own sliders (`v35_*`) and **Hue Clip Emulation** (`twattila/psycho35.hlsli`, `psycho35_settings.hpp`), anchored on the game curve's mid gray; Hue Clip Emulation (default 70) toward the hue of the game's SDR picture (its Expand Gamut included, for the hue alone): one strength for every colour before the curve, then the sky alone turned to the game's displayed hue after it (all the way from 50 on; fire follows the slider). Recommended (Deeper shadows): V35 Shadows 0. Hue Clip default from test/tw_psychov35 part 5 (WARP): its kind of stock curve on the scene, PsychoV35 right after, the OkLab hue error against the per-channel SDR clip where it clips; not measured on this game's own chain (UE's film curve). Built only, not run in game. |

**No Expand Gamut in HDR.** UE's Expand Gamut pushes saturated colors outside sRGB, made for the
film's SDR clip. In HDR nothing clips it, so it oversaturated both HDR modes (ATN, v15 test toggle);
UE Extended forces it to 0 as well. SDR keeps it.

PsychoV31 fallbacks: if V31 returns black (saturated blues; its source cage depending on how FXC compiles the shader), the pixel is redone target-only; if still black (its target solve at high contrast), the Extended result is used (its post grade then after the display mapping).

Like SDR on a 2.2 display, the sRGB output is decoded with gamma 2.2.

## Shaders

| File | Pass |
|---|---|
| `lut00_0x61F067B4` + `lutbuilder.hlsli` | CombineLUTs (32^3, upgraded to FP16). Builds the HDR LUT and tags it with alpha 1 for the tonemappers. Helpers and HDR in `lutbuilder.hlsli`. |
| `lut01`-`lut04` (`0x3938E429`, `0xDF7A41F2`, `0xB50332F4`, `0x50964B52`) | CombineLUTs that also blend 1-4 artist SDR LUT textures (post process volume Color Grading LUTs, weights `cb0[38..42].x`). HDR: the LUTs on the tone mapped color with UE Extended's adaptive D65 gamut compression around them; above 1 the color is divided by its max channel for the lookup (Ryse's chart method): hue kept, colors within 0-1 get the exact stock LUT. The LUTs' raised black removed as UE Extended (by marat569) does at its defaults (LUT Strength and Scaling 100%, Hue Preserving; `filmiclutbuilder.hlsli`). v26: the three LUT sliders removed (ATN: the game doesn't seem to use LUT textures), the stage fixed at those defaults (same code as Tales of Arise). Film grain and chromatic aberration stay in **Extra (Probably not used)**. |
| `t00`-`t09` + `tonemap.hlsli` | All 10 tonemapper permutations, one shared body: bloom (always), sharpen, vignette, chromatic aberration, film grain + jitter. Sliders (HDR): Bloom, Vignette, Sharpening (with CAS), Film Grain, Chromatic Aberration; no 8-bit dither in HDR. |
| `sharpen00_0x57737062` | FidelityFX CAS. Its float bit tricks are restored. In HDR there is no clip; sharpening fades out above paper white. |
| `godrays01_0x1E796BD3` | Light shaft bloom setup. Godrays slider. |
| `fog07_0xCDCA640F`, `fog08_0xBCD37CAF` | Height fog + volumetric fog composite (`fog08`: directional in-scattering variant). **Volumetric Fog (experimental)** slider, HDR only: scales the volumetric fog's density, transmittance^x and its in-scatter by the matching Beer-Lambert ratio; 0 removes it, height fog stays. Fog on translucent materials (particles, glass) is in their own shaders and stays; the fog's cost stays too (Engine.ini `r.VolumetricFog=0` is the cheaper off). |
| `fog09_0x6F6AF864` | `fog07` with the fog's colour from a cube map. |
| `ao00_0x31A1C68C`, `ao01_0xBD381E21` | The game's ambient occlusion, last level: GT-VBAO in its place. |
| `skylight00_0x6C9A1DD0`, `skylight01_0x62008428`, `skylight02_0x5E77BB26` | Sky light: its diffuse part left out while Path-Traced Ambient brings the sky. |
| `cutscene00_0xEDD3DA15` | Slate material for cutscene images. Stays SDR (no inverse tonemap), shown at Paper White instead of UI brightness. |
| `outline00_0x4DF6E0CF`, `outline01_0x84B3F0E5` | Stock outline/depth/stencil math; signed HDR color is preserved instead of clipped at zero. `outline01` is the same material with scene-texture UVs clamped to the view rect (render size differing from the buffer, e.g. below 100% render scale); found in the 2026-10-02 dump. |
| FXAA `0x8533AF0C`, `0xEB9439E9`, `0x93D6EB9C`, `0xB8015D48`, copies `0x75751BBD` / `0xE6551133` | Stock; they only switch their render target to the FP16 clone. |

Post-tonemap targets (B8G8R8A8 / R8G8B8A8 / R10G10B10A2 at back-buffer aspect)
use hot-swap FP16 clones. Targets written by the passes above switch to their
clone; behind the tone mapper, until the next present, so do the single target
of any other pass and the destination of a whole copy of the 16-bit frame
(`talesofarise/late_targets.hpp`). Passes with several targets (the G-buffer)
and copies of a region switch nothing.

UE4 caches D3D state, so the swap chain proxy restores it after its draw
(`swapchain_proxy_revert_state`). Without that, UI-only frames such as the
options menu lose alpha blending.

## Device and swap chain (ReShade.log of the 2026-11-15 data run)

64-bit. Three probe devices first (`D3D11CreateDevice` Flags 0x21 = single-threaded + BGRA, feature level 11_0; the
third on the Microsoft Basic Render Driver, skipped), the add-on loaded and unloaded with each; then the game's device:
Flags 0x20 (BGRA, not single-threaded), 11_0. One swap chain (`IDXGIFactory::CreateSwapChain`): flip discard (SwapEffect
4), 2 buffers, R10G10B10A2_UNORM at the display size, windowed, Flags 0x802 (mode switch, tearing). No exclusive
fullscreen (only `SetFullscreenState(FALSE)` at exit). After a GPU reset (`twattila/device_loss.hpp`) a blt request for
the same window is the game's fallback and stays as the game asked (SDR until a restart).

## Verification and remaining limits

2026-10-09 full dump (`all_shaders_`, 15,735 shaders): 10 tonemapper permutations (were 2) and 5 CombineLUTs
(0-4 SDR LUTs; were 1), all added. `0x74466640` (a 3D-LUT builder with its own `cb0[11]` and output-device switches) is
probably UE's HDR display-mapping LUT for UE's own HDR output, which the game doesn't use. The only video is `Rome_MainMenuLoading.mp4` (UE Media Framework: YUV matrix in a
constant buffer, then a UI texture at UI brightness). 4 motion blur filter permutations exist (none was drawn in the 2026-10-03 capture below).
Tested on D3D11 WARP against the stock CSOs (synthetic inputs, 6 constant sets): all tonemappers bit-exact in SDR,
HDR within the removed 8-bit dither; all 5 LUT builders equal in SDR (within 2.4e-7), HDR finite with the alpha tag,
and with identity LUT textures the LUT builders reproduce lut00 (within 2.6e-4).

2026-10-03 dump review (1,248 shaders, 403 new since the analysis): the only
tonemappers are still `t00`/`t01` and the only LUT builder `lut00` (searched by
their LUT constants in all disassembly). New: `outline01` (added), four
pixel-shader TAA permutations (Temporal Upscaling off path; the DLSS addon
leaves them to stock TAA) and more material/DOF shaders. No UE motion blur pass
(velocity flatten, tile max, gather or filter) exists in the dump; velocity is
read only by TAA, DOF temporal, SSR and distance-field AO. `outline01` was run
against its original CSO on D3D11 (Wine, 10,492 values): SDR identical; HDR
differs only in 1,068 negative channels the original clips to zero.
`fog07`/`fog08` vs their original CSOs on D3D11 (Wine, 3,072 pixels, point-sampled
volume): SDR (any strength) and HDR at 1 identical; HDR at 0 equals the original
with an empty volume; at 0.5 and 2 equals the original with each volume texel
scaled (within 2e-5). Not yet seen in game.

The 2026-10-01 audit fixed SDR clipping/dither scaling, the then Psycho contrast,
HDR fade ordering, signed HDR outline output, and duplicate shader
registrations. A focused Clang x64 Debug build passed. Native D3D11 synthetic
GPU tests checked the LUT and outline; see [AUDIT.md](AUDIT.md) for the fixture,
results and distinction between shader-math tests and in-game validation.

Each scene channel above approximately 43.705 addresses the last LUT cell. The
"LUT Highlight Range" option (wider LUT input domain) was removed on 2026-10-03:
it had no visible effect in game. Uncaptured permutations,
actual render-resource views, dynamic-resolution changes, videos, and full-game
UI/post-process coverage still need in-game testing. Godrays were reported
working in the menu by the user; other lighting paths are not yet confirmed.

v27: less CPU: debug logging (DEBUG_LEVEL_0) off.

v28 (ATN's batch, untested): Ambient Occlusion section: GT-VBAO (Game's / GT-VBAO, Radius, Strength, Thickness,
Quality, Directions; default Game's). The game's last AO level (UE 4.23 AmbientOcclusionPS with the lower levels
upsampled: ao00 0x31A1C68C, ao01 0xBD381E21; t0 scene depth, t1 G-buffer normal, View: TranslatedWorldToView cb1[12..14],
InvDeviceZToWorldZTransform cb1[61]) returns the visibility bitmask's result (talesofarise/ue_bitmask_ao.hlsli, shared with
Tales of Arise; Attila's twattila/bitmask.hlsli primitives) with the game's intensity, not its power. The depth texture's
place for a screen position comes from the interpolants' derivatives (works below 100% render scale). Noise moves every
frame (present), settled by the game's AO blur and TAA / DLSS. GT-VBGI and Bend's screen-space shadows came
on 2026-11-16 (`ue_effects.hpp`).

2026-11-15 shipped-shader carve (tools/nontw/shader_packs, uec_ round): no tonemapper, CombineLUTs or HDR permutation
beyond the registered ones. 14 unregistered fullscreen post shaders no dump has shown drawn: the editor's selection
outline (0x30AD0356, 0x600BADCC, 0xBB1E5908, 0xC3FD465B: stencil edges, gamma 2.2 round trip) and editor primitive
composite (0x13FA738D and its MSAA 0x4F6C822B / 0x50E9A3AE / 0xDED86114) are editor-only in UE 4.23 shipping builds;
the depth copy 0x76C3BF2B writes no colour. Three post materials read the scene and end in UE's max(0, x + c), which
clips signed HDR colours after the tonemapper as outline00 / 01 did before their fix (0x93E43D26; 0x07E055CF and its
viewport-clamped twin 0x1F128822: a luminance high-pass); 0x630E166D / 0xA7FF9EDD write a factor from depth and a mask
(no scene read). Those five stay stock and log their first draw with the target's format (8-bit: after the tonemapper,
they need outline00's treatment; 16-bit: before it, the clip is harmless).

Exact Depth Samples (shared round 2, 2026-11-17; built only, not run in game): Exact Depth Samples (Experimental, off)
under GT-VBAO: each sample takes the depth at its own place between pixels where the four around it lie on one plane
(twattila/bitmask.hlsli BitmaskPlaneDepth), so open ground seen at a low angle no longer shades itself; off the nearest
texel's depth as before. `tw_gtvbao_exact` (WARP, a flat view-space plane): ao00 / ao01 off the build before's bits; on
0.9647 -> 1.0000 mean.
