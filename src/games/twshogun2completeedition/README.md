# RenoDX — Total War: SHOGUN 2 Complete Edition (DX11)

## Next release: notes draft

- Changed: **Smooth banner shadows** is gone: banners, sails and other cloth shade themselves in ray-traced sun shadows as everything else does, as in
  NVIDIA's own programs. Folds cast their shadow on the cloth again. (Not run in game.)
- Fixed: the foam at ships and shores was up to twice as strong as the game's. Greyed-out buttons and sepia pictures stop at the
  interface's white again. (Not run in game.)
- Fixed: with **NVIDIA's NRD** as the denoiser, the ray-traced sun shadows and ambient occlusion follow the fine surface detail of
  the frame they are traced for, as in NVIDIA's own sample. A surface turned away from the sun gets no sun ray, except where the
  game still lights it: leaves, and the sun's glint on things that face the sun. (Not run in game.)
- Fixed: **Peak** goes down to 100 nits: a display under 400 nits was set back to 400 at each start.
- Fixed: with the game's own DLSS, frame generation off and every ray-traced effect off, the video memory of the add-on's DLSS, FSR
  or XeSS is given back. Before, it stayed taken until the game was restarted. (Not run in game.)
- Changed: Settings preset **Off** shows the game's own picture. The graphics rows stay as you set them.
- Changed: at the first start RenoDX turns off ReShade's own add-ons **Generic Depth** and **Effect Runtime Sync**, once, from the
  next game start on. RenoDX uses neither, and Generic Depth costs a little speed. ReShade effects that need depth (MXAO, ray-traced
  GI) need Generic Depth: turn it on again on ReShade's Add-ons page and restart; it then stays on. (Not run in game.)
- Fixed: with the game's own **Anti-Aliasing** at **MLAA**, edges of bright things stopped at UI Brightness in HDR, and very
  strong colours could change along edges. (Not run in game.)
- Changed: with ray-traced reflections, **Ray Reconstruction** is told that the roughest surfaces, which get no reflection ray,
  have no reflection, as NVIDIA's own programs do; before, it was told one infinitely far away. (Not run in game.)
- Changed: settings saved at an old standard value move to the new one once: Auto Thickness, Texture LOD Bias on All
  Textures and NVIDIA Reflex on, NVIDIA's NRD as the denoiser, Ray-Traced Shadow Softness, the ambient occlusion's Temporal
  Smoothing and Denoiser. Set them again if you liked yours better.
- Removed: **Torch and fire light / shadows from path tracing** and **Torch Shadows Follow the Camera** (all experimental, off unless you
  turned them on). (Not run in game.)
- Removed: **Lean ReSTIR reuse**, **Near ReSTIR reuse**, **Bounce history check** and the Own ReSTIR step of **Reflection reuse**. NVIDIA's
  ReSTIR GI, already the default, does their work. On a card without room for it bounce light has more noise, and **Ray-traced GI rays**
  counts again. (Not run in game.)
- Changed: **Reflection reuse** saved at **Own ReSTIR** goes to Off. (Not run in game.)
- Changed: **GT-VBAO** ambient occlusion is cleaned up the way NVIDIA's own sample does it: **Temporal Smoothing** and
  **Denoiser** are on by default, without the fixed blur it always had. Both off: its plain result, with its noise. Under Ray
  Reconstruction at Full resolution neither runs, as NVIDIA asks. Temporal Edge Fix is gone: it belonged to the old smoothing.
  Its smoothing now follows moving soldiers, banners, grass and leaves by the game's own motion vectors, as NVIDIA's does; ships,
  sails and ropes too while DLSS or FSR runs. Thin moving things keep no old shadow. (Tested on an RTX 5090, not run in game.)
- Fixed: with ray tracing, the shadows and reflections of **sails, cloth and banners** wave with them; they stood still. The campaign
  map's flags keep theirs at every Units Ray Tracing Range. (Tested on an RTX 5090, not run in game.)
- Changed: **Steadier water reflections (Experimental)** (off by default) takes lone bright or dark dots out of calm water the way
  NVIDIA's denoiser does. (Not run in game.)
- Fixed: one broken pixel could stay as a growing black or bright spot (Global Illumination, reflections).
  (Not run in game.)

### Fault round (2026-12-22; built, shaders tested on an RTX 5090, not run in game)

What a player notices:

- HDR: torches, fires and the sun's light keep their brightness above white at the game's low lighting quality too
  (pointlight01, sunlight01, sunlight03 cut it to SDR white).
- HDR (Extended): white and everything below it look the same whatever **Peak Brightness** is; only what is brighter rolls off
  to Peak (before, a 400-nit display lost up to 16 % of white).
- Rendering Mode SDR on an SDR display follows the game's **Brightness** setting again.
- **Gamut Compression** works between 0 and 1 (it was nearly on or off).
- **Ray-traced sun shadows** now stand in for the game's shadow maps (**Rays replace shadow maps** on by default), and the
  soldiers, trees and objects they need cast them by default. Off: the darker of both, as before. On the campaign map it is always
  the darker of both: its ground is not in the rays yet.
- **Ray-traced water reflections** work on the sea (they never started there).
- With ray-traced sun shadows, roads, blood and other marks on the ground take the traced shadow too (they kept the game's shadow
  map, also where it had none).
- In the rays: ropes keep their shadow and follow the ship, soldiers and horses count as moving, objects half in the shroud are whole,
  leaves cast as full as they look, the campaign map's trees and flags cast from out of view and its flags' shadows wave with them, the
  second set of far trees faces the sun.
- **AMD and Intel**: render scale, the RenoDX helper's upscalers and frame generation work with the in-game Anti-Aliasing on FSR as
  on DLSS (the game offers DLSS on NVIDIA only). A red line in Anti-Aliasing and Upscaling says so while neither runs. Not tried in game yet.
- DLSS, FSR and XeSS: ships' hulls, banner plates and burning wrecks no longer smear when they move (they told no motion).
- One missed ray-traced frame no longer flashes: the last frame's ambient occlusion is kept instead of none.
- **DLSS preset** L by default, as in the other games; NVIDIA's own choice by render scale is in the list, the outdated E is gone.
  A saved K or E is cleared once; the ray rows above too. A saved L or M stays.
- **Ray Reconstruction**'s list is Off / NVIDIA's Default / F; a saved D or E becomes Default.
- **Radiance Cache Detail** 50 by default, as NVIDIA's RTX Remix (was 35); a saved value stays.
- **Texture LOD bias** also at 100 % (DLAA): sharper textures, as NVIDIA asks.
- DLSS at 100 %: the motion vectors are marked as render-sized and the camera jitter is NVIDIA's pattern (8 positions at 100 %), so fine
  detail settles better. Below 100 % DLSS and Ray Reconstruction get the light as it is, without a square root.
- **DLSS Square Root (Experimental)**, off, with the RenoDX helper's DLSS: gives presets L and M the light's square root to compare:
  steadier blacks, a little less fine detail. Off is NVIDIA's way. Reset turns it off.
- Ray Reconstruction gets NVIDIA's specular guide and sky values: metal, water and the sky's edge denoise better.
- **Sun shadow softness**: its grain stands still (DLSS smeared the moving one); it moves only under Ray Reconstruction.
- Rivers and lakes in battles fade to black at the map's edge as in the game; tilt-shift blur is right below 100 %.

Not to be fixed here: the campaign's crash on quitting (2026-11-14) is the game's own exit code (no add-on frame in it).

### AO under Ray Reconstruction removed (2026-12-18; built only, not run in game)

- Removed: **AO under Ray Reconstruction** (`RayTracedAoReblur`): under Ray Reconstruction the AO always keeps Light
  History, as in NVIDIA's samples (no NRD under Ray Reconstruction). A saved REBLUR is ignored.

### Radiance cache depth and Bounce history check (2026-12-15; built only, not run in game)

- New: **Radiance cache depth (Experimental)** (`RayTracedSharcDepth`; 2 / 3; default 2), with SHaRC radiance cache:
  3 passes SHaRC's learned light back one path step further (NVIDIA RTXPT's setting). In Attila's tests the same in
  early frames and mixed once settled; about 0.06 ms heavier at 4K on an RTX 5090. Needs the new helper; older helpers
  stay at 2.
- New: **Bounce history check (Experimental)** (`RayTracedBounceHistory`; Default / RTXDI / kajiya; default Default):
  how path tracing's bounce light checks what it kept from past frames. RTXDI skips the check (faster); kajiya
  refreshes it.

### Light Bounce under Ray Reconstruction (2026-12-13; built only, not run in game)

- Changed: **Ray-traced GI resolution** Half / Quarter under DLSS Ray Reconstruction trace Full, as NVIDIA's Ray
  Reconstruction guide asks (a sample in every pixel) and as Attila's: Full's cost. Without Ray Reconstruction nothing
  changes. Half / Quarter stay for a look compare: ReShade.ini `[Total War] LightBounceResolutionUnderRR=1` (read once
  at the start).
- To check in game (not done yet): with Half, **Time Each Pass (One Frame)** shows the ray-traced GI's targets at the
  render size with Ray Reconstruction on, at half of it with Ray Reconstruction off, and at half of it under Ray
  Reconstruction with the look key set.

### NRD's hit-distance AO and Faster AO (2026-12-11; built only, not run in game)

- Changed: NRD's AO (**Ray tracing denoiser** NRD, or REBLUR under Ray Reconstruction) reads each AO ray's hit
  distance, NVIDIA's input for it. Needs the new helper; older helpers keep the old AO.
- New: **Faster AO (Experimental)** (`RayTracedFasterAo`; Off / On; default Off): the old, cheaper AO input: up to 4 ms
  faster in forests, slightly darker on sides and under objects. Shown only while NRD's AO runs (not with Path-traced AO).

### NVIDIA's denoiser by default (2026-12-11; built only, not run in game)

- Changed: **Ray tracing denoiser** is NRD by default and after the Ray Tracing section's Reset (was Built-in), as in the
  other Total War games. A row saved at Built-in is cleared once.
- Changed: Path tracing's ReSTIR GI uses RTXDI's Basic bias correction (no row here). About 0.2 ms heavier.

### Open items G04 (2026-11-22; built only, not run in game)

- Changed: **PsychoV35's defaults follow the game's look**: Contrast 1.50, Shadows 1.07, Saturation 0.94, Highlight
  Contrast 0.80 (minimax-fitted on WARP against Rendering Mode SDR on the battle maps' film curve; the other V35 rows
  keep Musa's). Below white, PsychoV35 over the game's SDR: grey x2.53..x6.22 (0.05-1 nits) / x1.01..x2.29 (1-15 nits)
  before, x0.98..x1.04 / x0.96..x1.00 now; colour at equal lightness x0.78 before, x1.01 now. Highlights within 13.6 %
  of Musa's own at 1000 / 203 nits (20 % at 2500 / 275). Recommended and Reset apply it; rows you saved stay yours.
- Changed: **SDR-like** no longer sets V35 Contrast 1.3 (V35 already follows the game); its V31 contrast and
  saturation and the sooner roll-off stay.
- Changed: Recommended's **Video AutoHDR** 0.2 (was 0.25).
- Changed: **Auto Thickness** on by default in Ambient Occlusion and Global Illumination, no longer Experimental (ATN
  2026-11-22); saved 0s cleared once.
- Changed: **Ray-traced GI** defaults as the other games' RT/PT preset: 1 ray, full resolution, 50 m, 1 bounce (were 4
  rays, half, 10 m, 2 bounces).
- New: a reset icon on the **Custom** render scale slider.
- Cosmetic: log lines say [Shogun 2] (no longer [Shogun 2 DLSS]); the water and ocean shaders' -pi exact to the bit.
- Proof level B: the game's tone-map constants from data.pack (every battle map's curve), not traced in game.
- Proven offline: test/tw_shogun2_romer_toe (WARP, the add-on's 0xEF060C7C): the shipped values within 4.3 % of the
  game's SDR below 15 nits and the fit's best; CONTROLS Musa's own fails (521.9 %), HDR (Extended) the game's grey
  (0.00 %).
- Not yet: Fall of the Samurai's campaign map (bos_japan, data_fots.pack: slope 0.52 / 0.63 / 0.68 with their own toe
  and shoulder) keeps the battle maps' fit; there PsychoV35 sits off the game's SDR below 15 nits: winter x0.82..x1.12
  (Musa's own x1.38..x10.35), slope 0.63 x0.39..x0.70 (was x1.22..x5.10), slope 0.68 x0.22..x0.66 (was x1.11..x3.23). A
  per-map fit is next.

### Specular Occlusion with other rays (2026-11-18; built only, not run in game)

- Changed: **Ray-traced specular occlusion** works only with **Ray-traced reflections** on (here only they make the
  textures it is traced into: with other rays alone it did nothing); without them it is off and greyed out, the game's
  look as with the row off (alone it started the whole ray tracing for itself: in Attila ~3 ms of render CPU and the
  helper's scene build). With the reflections, and in the RT/PT preset: unchanged.
- Changed: **Ray-traced Global Illumination** counts only with the Global Illumination's strength above 0 (at 0 nothing
  reads its rays): with it alone at 0 no ray tracing runs. Same picture.
- With Specular Occlusion the only ray-traced row at launch the ray tracing isn't installed, as with every row off:
  restart after turning a ray-traced effect on, as the section says. The ray-traced GI row at strength 0 still installs
  it (inactive), so raising the strength later traces at once.

### Shared round 2 (2026-11-17; built only, not run in game)

- New: **Exact Depth Samples (Experimental, off)**, in the Ambient Occlusion section: each sample takes the depth at its own
  place between pixels (where the four pixels around it lie on one plane), so open ground seen at a low angle no longer
  shades itself. Off: the nearest pixel's depth, as before. `tw_gtvbao_exact` (WARP, a flat view-space plane): off the
  build before's bits; on 0.9865 -> 0.9994 mean (14251 values).
- Changed: the Ray Tracing presets **RT/PT**, **No RT/PT** and **Reset** also turn **Texture LOD bias on all
  textures** on (ATN: the LOD bias for everything on in every game; on by default already). The bias's level stays
  yours; the row set off by hand stays off until a preset is pressed.

### Next round (2026-11-16 tw3_; built only, not run in game)

- Fixed: one AO method for every surface: under Ray-traced AO the terrain decals, rain skirts, burning panels, rivers
  and terrain tiles (29 shaders read the game's SSAO, not only the sun draws) take the rays' AO too: it is copied into
  the game's SSAO target after the sun draw, and the game's line-sweep SSAO (sweep and collect) no longer runs under it
  (faster). Where the rays have no AO for a frame the target reads open (no occlusion), never the old frame's.
- Faster: under Ray-traced reflections the lit scene's copy into the reflections' radiance (cs50_preconvolve_copy) is
  left out too, as its HiZ, mip chains, march and blurs were (the rays' light replaces what it fed).
- Changed: Auto Thickness (Experimental) off by default in Ambient Occlusion and Global Illumination, as the other
  games.
- Fixed: changing the render scale or the DLSS preset releases the game's DLSS feature and its parameters through the
  game's own release before it is made again (they were left allocated each time).
- Fixed: Terrain detail gives the game's values back when the add-on unloads.
- Proven offline: test/tw_shogun2_shaders parts 21 (e) (the resolve doesn't read the radiance under the rays: 0 of 768
  apart; CONTROL without them 768) and 22 (the rays' AO into the game's target: 143 render pixels the traced value, 113
  others open; CONTROL a shifted copy 132 of 132 apart), test/tw_shogun2_tweaks parts 4-6 (the release pattern once,
  its holder the DLSS pass's; terrain detail off back to the game's values), tw_vanilla_exact Shogun2PS with
  highlight00, ssrcopy00, ribbon00, pointlight00 / 01 and sunlight00-03 exact, each control caught.
- Measured (test/tw_shogun2_romer_toe, 1000 / 203 nits): Recommended (PsychoV35) is x2.5 - 6.2 the SDR picture where
  SDR is under 1 nit and up to x2.3 at 1 - 15 nits (the game's film toe is steep; mid grey matched); the SDR-like
  preset x1.4 - 2.1 and up to x1.4. Not changed: ATN decides.
- In game: Ray-traced AO on in a battle with terrain decals (roads, scorch marks): decals darken in corners as the
  ground around them; Time Each Pass shows no ssao00 / ssao01 and no preconvolve copy under the rays.

### Fix round (2026-11-16; built only, not run in game)

- New: **Rays Replace Shadow Maps (Experimental, off)** under Ray-traced sun shadows: the sun's shadows from the rays
  alone, without the game's shadow maps and screen-space shadows (one sun-shadow method). Far soldiers and far trees need
  their shadow rows on; grass casts no contact shadows. The game still draws its shadow maps (no cost saved yet).
- New: **Torch Shadows Follow the Camera (Experimental, off)**, Attila's row, under Torch and fire shadows from path
  tracing.
- New: **Time Each Pass (One Frame)** under the anti-aliasing's More Options, as Attila's.
- Changed: **Lean ReSTIR Reuse on by default** (ATN): Attila's Nsight at 4K 2.72 -> 1.02 ms for the reuse, the same
  picture in the quality scorer. Path tracing SER's tooltip says what the tests found (since then: faster in forests, about the same elsewhere).
- Changed: RT/PT writes the one list every game's RT/PT writes (128 torch and fire shadow lights now) plus Shogun 2's
  own rows.
- Fixed: one AO method: GT-VBAO is off under Path-Traced AO too (it stayed on there), and comes back without the rays.
- Fixed: the reflections' resolve (ssrresolve00): one occlusion a term. The environment it takes off the scene is the one
  the sun draws added (the rays' AO in place of the game's there too); under Ray-traced specular occlusion the
  environment takes the rays' occlusion alone and the reflection's hit no AO on top (as Attila's and Thrones').
- Fixed: a saved helper DLSS is the helper's XeSS on Intel's GPUs, else FSR, off NVIDIA. NVIDIA Reflex shows on NVIDIA
  only; Frame rate limit with NVIDIA or XeSS frame generation, enabled with Reflex or frame generation on.
- Credits: Visibility Bitmask AO / GI (Therrien, Levesque and Gilet; GTAO; Mirko Salm; Ottosson), UE Extended by Marat.
- In game: Ray-traced specular occlusion on: shiny armour and metal no longer take the screen-space AO on top (brighter
  in creases). Rays Replace Shadow Maps on: every sun shadow from the rays (check far units and trees with their rows).
- Proven offline: test/tw_shogun2_shaders parts 13 (sun / AO in place, 0 of 1024 apart in sunlight00-03) and 21 (the
  resolve: unbound the game's, t41 = t_ssao, t46 the open environment, the hit without the AO; each with a CONTROL);
  test/tw_shogun2_tweaks part 4 (all 12 byte patterns once in empire.retail.x64.dll, at FindPattern's address; CONTROL
  a changed byte: none).
- Double work (costs need Time Each Pass in game): the cascades and sss00-02 run under Rays Replace Shadow Maps
  (nothing reads them in the sun draws then). (The line-sweep SSAO under the rays' AO and the reflections' preconvolve
  copy under the rays' reflections are left out since the next round, above.)

### Ray-Traced AO in place of the game's (2026-11-16; built only, not run in game)

- **Ray-Traced AO replaces the game's SSAO and GT-VBAO** (ATN: never on top of them): the four sun draws (sunlight00-03)
  take the traced visibility (t41) in place of their t_ssao while it is bound (rt_sun.hlsli RtInPlace), before the darker
  of the two (RtDarker); GT-VBAO isn't drawn while the Ray-Traced AO row is on (one AO method at present; a saved GT-VBAO
  comes back without it).
- In game: Ray-Traced AO: corners lighter than before; GT-VBAO and the game's SSAO unchanged without rays.

### One add-on (2026-11-15; built, not run in game)

**Players: delete `renodx-twshogun2completeedition_dlss.addon64` from the game folder.** The DLSS add-on is part of this
add-on now. Its options are on Settings Mode's Graphics 1 of 2 (Anti-Aliasing and Upscaling: the game's DLSS, its render
scale and preset, the helper's upscalers and frame generation, Reflex; Ambient Occlusion; Global Illumination; Ray
Tracing) and Graphics 2 of 2 (Graphics (Experimental): the game's options above its highest settings). With the old file
still there this add-on stays off, and its page and the log name the file to delete (twattila/old_addon_files.hpp). The Total War
installer (tools\tw\install\tw_install.py) renames it aside.

Saved settings carry over: at this build's first start, each key of ReShade.ini's `[Shogun 2 DLSS]` that the page has is
copied into `[renodx-preset1]`, `-preset2` and `-preset3` wherever that preset lacks it (the old add-on's settings held
for every preset); `[renodx] SettingsRevision=1` marks it done. The old section stays as it is. Every key, default and
preset value is the old add-on's (tools\tw\page_dump: s2m_compare.py). Settings Mode is HDR & Effects / Graphics 1 of 2 /
Graphics 2 of 2 as in the other Total War add-ons: no Simple / Advanced (every HDR row shows on HDR & Effects, the old
add-on's Advanced rows are under More Options). Without renodx-tw-dlaa64.exe (the HDR-only download) the helper's rows
(upscaler, Ray Reconstruction, frame generation) and the Ray Tracing section are hidden and off; the game's DLSS, render
scale, preset, Reflex, the AO, GI and the graphics options stay.

Code: the DLSS add-on's files are here (game_dlss, render_scale, object_velocity and its motion shaders, frame_trace, the
engine value hooks); its cross-add-on links (hdr_link, dlss_jitter) are gone: the evaluation calls upscaling::Evaluate
directly. Its README follows at the end of this file.

### AO depth-level recovery (F15, 2026-11-09, GPT-6 Astra; not run in game)

Failed depth-level texture/view creation now releases all partial views and retries at the same resolution after a one-second cooldown. Build: `cmake --build build --config Release --target renodx-twshogun2completeedition.addon64`. Manual check: use an AO mode that reads depth levels, change resolution/render scale, and verify stable AO; after a transient allocation failure, depth levels should recover without another resolution change. Failure injection and real D3D11 WARP readback results are in `docs/Attila-crash-audit-2026-11-08.md` at the repository root. No shader behavior was changed.

The 2026 Complete Edition ships its shaders' HLSL source and every compiled permutation in `data\shaders.pack`
(extracted without playing: `bin\cmd_Decompiler-1.3.16\dump_shader_shogun2_pack`, README there). The replacements are
written from that source: the 3Dmigoto decompile of the tonemap collapses swizzles (it loses the white clip and
the shoulder, like Troy's / Pharaoh's).

## The game's pipeline (hdr_to_screen.hlsl, MTB rewrite WAS-459 / WAS-1719)

Scene (FP16) + bloom -> XYZ x brightness^2 (auto exposure, camera fade) -> white balance (cg_color_temp, then to
6000 K) -> AP1 -> UE4's filmic curve (FilmToneMap: slope, toe, shoulder, black / white clip; per channel; its toe
point multiplies by slope through a comma operator, kept) -> 3-way color grading by luma -> D65 -> BT.709, saturate,
x g_brightness (1.2), gamma 1 / 2.2. Not Reinhard: `reinhard()` (Rome 2 / Attila / Warhammer's curve) is still in
the file, unused. Troy / Pharaoh use an ACES fit, Rome Remastered Hable.

The game's HDR (`g_hdr_display`, R10G10B10A2 swap chain): the SDR result, its luminance stretched linearly from mid
gray (Y 1 -> peak / scene nits), x scene nits, BT.2020, PQ. The UI (`ui_resolve`) is converted to PQ at the UI nits
and blended in PQ (semi-transparent UI much darker than in SDR). Peak, scene and UI nits are menu settings.

## The mod

The game turns its HDR on by itself on an HDR display (gfx_hdr in preferences.script.txt is set back to true;
the menu has only its two nits sliders). Not needed off: only hdr_to_screen and ui_resolve read g_hdr_display, both
replaced; the swap chain is RenoDX's. RenoDX swap chain proxy (FP16, HDR10 or scRGB), 8-bit / 10-bit targets at back-buffer aspect
upgraded to FP16. The tonemap writes gamma 2.2 x Paper White / UI, the UI stays the SDR copy (gamma 2.2, 1 = UI
white), the proxy decodes and scales by UI.

| Mode | Tonemap |
|---|---|
| SDR | Stock, at Paper White. |
| HDR (Extended) | Default (v3). marat569's UE Filmic Extended as in Expeditions: Rome / Tales of Arise, on the game's curve (no RRT or blue correction: the game has none): the curve below mid gray, its tangent at mid gray above, 37.5% back to the curve, the game's grading, then above Paper White a per-channel roll-off to Peak (AP1; until 2026-12-22 a shoulder from the curve's mid gray). Same as SDR up to about scene 0.5. v1-v2: the curve's shoulder asymptote raised to Peak (fire about 300 nits: too little). |
| HDR (PsychoV31) | PsychoV31 on the white-balanced scene, anchored on the curve's mid gray (0.087), its contrast x the curve's log-log slope there (1.40: the game's darker shadows; v1-v2 used 1, gray), then the game's grading. |
| HDR (PsychoV35) | Recommended (2026-11-12). Musa's custom PsychoV35 (`twattila/psycho_test35.hlsli`, shared with Attila and WH3) with its own sliders (`v35_*`) and **Hue Clip Emulation** (`twattila/psycho35.hlsli`, `psycho35_settings.hpp`), anchored as V31 on the curve's mid gray with each map's contrast; Hue Clip Emulation (default 70) toward the game's curve on each AP1 channel, clipped; the game's grading after it. Hue Clip default from test/tw_psychov35 part 5 (WARP): its kind of stock curve on the scene, PsychoV35 right after, the OkLab hue error against the per-channel SDR clip where it clips; not measured on this game's own chain (UE's film curve). Built only, not run in game. |

Both HDR modes: the game's gamma (menu Gamma / 10 = g_gamma_output, 2.0 by default) shown as SDR shows it, x^(2.2 /
gamma) below 1, its tangent above (v1-v2 left it out: HDR mid tones 25-35% brighter than SDR); the menu's Brightness
/ 10 (g_brightness) at 10 (x 1) in every mode on an HDR display since v4 (ATN: the menu's 5-20, 12 by default, is an exposure;
Exposure and Paper White replace it), Rendering Mode SDR on an SDR display takes the menu's; limit to Peak in BT.2020.

Extra (HDR, v4): Bloom (the tonemap's bloom target), Lens Flares (hdr_lenseflare's ghosts and lenseflare's sun flare
sprites), Vignette (lenseflare ps30_vignette, game option Vignette), Heat Haze (the tonemap's distortion offsets, game
option Distortion Effects), Depth of Field, Battle Fog, Sun. The game has no film grain, sharpening, motion
blur, god rays or chromatic aberration.

The game's constants (data.pack `*.lighting`, LZ4: `<TONE_MAPPING ... film_slope='0.88' film_toe='0.5'
film_shoulder='0.13'/'0.14' film_black_clip='0' film_white_clip='0.04'>`): with the toe's comma operator mid gray 0.18 ->
0.087 (UE4's correct curve: 0.18), so below white the image is about a stop darker than a UE game at the same Paper
White: mid gray about 17 nits at 203. The game's own HDR put its scene nits (300 by default) on the curve's output
without gamma or Brightness: mid gray about 26 nits. Paper White about 300 matches it.

| File | Shader |
|---|---|
| `tonemap00_0xEF060C7C` | hdr_to_screen ps30_main_high / _sm40 (with or without depth of field). |
| `tonemap01_0xBEDBEFD8` | The same with ENABLE_DISTORTION (distortion offsets, radial blur: its 10 taps read the same pixel, a game bug, kept). |
| `uiresolve00_0x3D56DB58` | ui_resolve ps40_copy: always the SDR copy. |
| `hdrflare00_0x3208750E` | hdr_lenseflare ps30_main_lense_flare: bloom x g_bloom_amount + 7 flare ghosts (its mip = texcoord.y, a game bug, kept). |
| `flare00`-`flare03` (`0xD6708726`, `0x5C6F73D3`, `0x7645BCB0`, `0xE23F06FF`) | lenseflare ps30_flare_0-3: the sun's flare sprites. `flare.hlsli`. |
| `vignette00_0x658E9237` | lenseflare ps30_vignette. |
| `doffocus00_0x77F0657A` | depthoffield.hlsl cs_compute_focal_depth (render scale: focus points in the viewport). |
| `dofblur00_0x6449D186`, `dofblur01_0x32876DB2`, `dofblur02_0x6531CCC3` | summedareatable.hlsl cs_blur_hashed / cs_masked_blur_hashed / cs_blur_hashed_unorm (render scale: radius x scale, taps inside the rendered part). `dofblur.hlsli`. |
| `ssrcopy00_0x962CEB71` | environment_specular_light ps40_copy (render scale: read at the pixel). |
| `highlight00_0x5EAD0FF6` | gbuffer_highlight ps_main (render scale: read at the pixel). |
| `sss00_0x34ECD06E`, `sss01_0x1B529672` | screen_space_shadows cs with / without the cascades (sun shadow mask: Bend screen-space shadows; render scale). `sss.hlsli`, `twattila/bend_sss_gpu.hlsli`. |
| `sss02_0x78E88E1D` | screen_space_shadows cs_passthrough (screen-space shadows off: cascades only), the game's half-pixel double offset fixed. `sss.hlsli`. |
| `ssrhiz00_0x97624E56`, `ssrray00_0x5C0AF498`, `ssrfilter00_0x13C66077`, `ssrfilter01_0x073A6CF3`, `ssrresolve00_0xF87ECE85` | the reflections' HiZ copy, raycast, hit blur x / y, resolve: SSR Resolution. `ssr.hlsli`. |
| `ssao00_0xA00FE3A3` | ssao_3k cs50_new_sweep (render scale: view positions over the viewport, far depth outside). |
| `pointlight00_0x5CBF4FB6`, `pointlight01_0x57139F8D` | pointlight ps30_main_highdef / lowdef (render scale: viewport from the camera). |
| `particlelight00_0x70CAA144` | particle_light ps30_main (render scale: viewport from the camera). |
| `ribbon00_0xA583B6F4` | particle_ribbon volumetric_ribbon_pixel_main (render scale: viewport from the camera). |
| `autoexposure00_0x8233E11F` | autoexposurecs cs_compute_tone_mapper_brightness (render scale: points and crosses in the rendered part). |
| `fog00_0xA61D2853`, `fog01_0x4355E897` | battlefog ps40_main_extinction / inscattering: HDR x Battle Fog (extinction ^ value, haze x value). |
| `sun00_0x3E33E81A` | sun ps30_main: HDR x Sun. |
| `video00_0x8BCB52BB` | sprite pixel_yuv (the videos, movies*.pack, drawn as UI): at Paper White instead of UI (as Pharaoh); HDR: Video AutoHDR + Video Dithering (as Ryse). |
| `tonemap.hlsli` | The shared tonemap. |

## Verification

Build `renodx-twshogun2completeedition.addon64` (x64). Offline, on the graphics card: `test/tw_shogun2_shaders` (the replaced
shaders against the game's own, the ray tracing's and DLSS's inputs), `test/tw_shogun2_scene` (what the rays' scene takes, the motion
of ships and wrecks, the traced sun in the game's shadow mask), `test/tw_shogun2_fsr` (the game's FSR taking the way of its DLSS), `test/tw_shogun2_romer_toe` (the tone mapper),
`test/tw_shogun2_tweaks` (the engine values). In game: ReShade.log names the replaced shaders; Rendering Mode SDR matches the
game without the mod; then menus, see-through panels, a land battle, a sea battle and the campaign map. Each round's own list
stands in its section.

## Render scale (with the DLSS addon, v5)

The DLSS addon draws the 3D passes into the top-left render scale of the full-size targets (twshogun2completeedition_dlss). Like
Warhammer 3's (its fixes: twwarhammer3 dof00 / dofbg00 / doffocus00), the depth of field counted in full-size texels
(Ultra Performance: 3x the blur, ATN) and its auto focus read depth outside the picture; the tonemap's distortion
texture is drawn with the 3D passes but was read at full-size coordinates (debug3: a black stroke ending at x 1280 =
the render width at 33%). The rendered fraction (SI.render_scale_x / y) is captured on the game's deferred light copy
(0x962CEB71) and battle fog (0xA61D2853, 0x4355E897), as a viewport over a back-buffer-size target, and reset to 1
after the tonemaps. The auto focus uses the camera's g_viewport_dimensions (the DLSS addon patches it).

## v6: render scale fixes (debug4), sliders

ATN at 33% (debug4): a small copy of the river in the sky (top left), extra shadows over the cascades' shadows, fire
glow smaller. Audit of a frame (tools\shogun2\scale_audit.py on debug3's trace) and the game's sources: the engine
mostly respects a viewport smaller than its targets (screen_size = the target, g_viewport_dimensions = the viewport,
patched by the DLSS addon), except:
- 0x962CEB71 (the reflections' copy onto the scene) and 0x5EAD0FF6 (highlights) read with the full-screen quad's 0-1
  texcoord: the whole full-size texture squeezed into the picture (the river copy = its reflections, none on the river).
- 0x34ECD06E (sun shadow mask): the game builds Bend's light coordinate and dispatches for the full-size screen; its
  rays marched full-size pixels over the rendered depth (wrong direction / length = the extra shadows). Rays stay in
  full-size pixels, read the depth in the rendered part, each rendered pixel written once (integer middle pixel).
  The dispatch list is the game's own (not read; Bend's published one rounds the light's pixel): with the sun just past the
  picture a line of pixels at its edge may stay without a ray while the sun stands there. Left so (the other games' list is
  ours and cured, R-2922).
- 0xA00FE3A3 (AO sweep): view positions from the screen UV (squeezed view). Now over the viewport; far depth outside.
- Point lights, particle lights (fire light), ribbons: the CPU's g_viewport_offset_scale stays full screen; the
  camera's viewport instead.
- 0x8233E11F (auto exposure): the focus crosses over the whole (stale) texture, like the depth of field's focus.
Checked and left: directional light, battle fog, water, motion vectors, HiZ, SSR resolve (viewport-aware), soft
particles (only depth), SSR raycast (rays past the rendered part meet the cleared far depth: a miss).
Sliders (HDR, Extra): Depth of Field (blur radius), Battle Fog (density and haze, its distance blur follows), Sun (disc);
Heat Haze renamed Distortion.

## v7: every permutation

Each fix covers every permutation the pack ships of that entry point (shader_names.txt: file, defines, entry point per
hash); v7 adds the screen-space shadows without cascades (0x1B529672) and the 8-bit hashed blur (0x6531CCC3). Static
scans of all 1350 decompiles: the only users of g_viewport_offset_scale are the fixed point / particle lights and
ribbons (volumetric particles and screen splats declare it unused); screen UV -> clip without the viewport only in
those and in soft particles / indicators (eye depth only: fine). Not fixed, engine references them but debug3 (max
settings) runs the newer ones: the old AO path (cs50_sweep / cs50_collect) and the summed-area-table DOF blurs
(cs_blur, cs_blur_unorm, cs_masked_blur, MTB's hashed blurs replace them). A trace at the lowest AO / DOF settings and
one on the campaign map show whether they run.
Videos (v7): sprite.hlsl pixel_yuv draws them into the UI target, so they followed UI brightness; now Paper White
(twpharaohdynasties cinematics00) and Video AutoHDR / Dithering (rysesonofrome video00; Recommended 0.25). The pack has
no sharpening, chromatic aberration or film grain (searched names and sources); TAA's Catmull-Rom history is its only
"sharpness".

## v8: Grass Fade (removed in v9)

ATN debug6 (also vanilla): where the grass ends, the band flickers when the camera moves. The grass's alpha cut-out and
its distance dissolve (rigidgrasscommon.hlsl: dissolve x dither >= 0.25, gone from 0.75 / inv_lod_distance, 75 m with
the shader's default 0.01) clip against a 64x64 dither fixed on screen (load_jitter), which DLSS / TAA cannot average.
v8 tried Grass Fade (the dither shifted by the camera jitter each frame): DLSS does not settle grass whose coverage changes
every frame (debug7, DLAA, paused: the grass smeared and flickered; ATN). Removed in v9.
The grass distance itself is the CPU's (scrub node grass_lod_distance / grass_feather_distance, grass_PS inv_lod_distance
+0x1a17133): not changed.

## v10: shadows with the screen-space shadows off, SSR resolution

ATN debug8 at 33%: screen-space shadows on fixed the rock; off, the rock's shadows broke while moving (AO on or off: the
same). Off, the game runs cs_passthrough (0x78E88E1D): ReadShadowMap(coords + 0.5), which adds 0.5 again: each pixel
got the cascades of its diagonal neighbour, from that neighbour's depth at its corner. Half a display pixel at full
size, 1.5 at 33% (acne on grazing rock). sss02 uses the pixel's own centre (also at full size: a game bug).
SSR (ATN: flickering at 33%): the game traces at half its render size (k_buffer_size = screen / 2, HiZ base level =
2x2 min); with the render scale that was 640x360 at 33%. Its buffers are half the display size, so at 50% or less the
render size fits: SSR Resolution Full (default) traces 1:1 (SSRFactor() 1 instead of 2 in the HiZ copy, raycast: 2x2
G-buffer gather, clip from pixel, k_buffer sizes, bound at the rendered part; filters' clamp; resolve's hit texture
coordinate x 2 / F). Above 50%: the game's.

## v11: Grass Distance Fade

The flicker where the grass ends (vanilla, debug6): the distance dissolve (1 - distance x inv_lod_distance) x a 64x64
dither fixed on screen < 0.25 is clipped, so moving the camera slides the grass under the pattern. v8's per-frame shift
let DLSS smear the grass (debug7). Stable (default): the dissolve's threshold is a hash per 0.5 m world cell (v2 =
world_position), so patches drop out at their own distance and stay put; the same uniform spread keeps the vanilla
fade. The blades' alpha test keeps the screen dither. Input declarations fixed to the game's widths (also ribbon00).

## v12: Extended user grading

HDR (Extended) sliders (Advanced, as rysesonofrome): Exposure, Highlights, Shadows, Contrast, Saturation / Purity,
Highlight Saturation: PsychoV31's grade (custom_psychograde_test31, mid gray 0.18) on the untonemapped scene before the
game's curve; all at 1: skipped (the game's look). Hue Correction (0-1, default 0 = the game's per-channel hue): after
the curve, toward the graded scene's hue (renodx Hue, OKLab), before the game's grading and the shoulder.

## v12 result (debug9), v13

ATN: rock shadows with SSS off fixed at every scale; SSR Full at 50% or less "phenomenal", above it (and at DLAA,
vanilla) still flickering; Grass Stable left square holes; a flowering bush unstable with jitter (even DLAA); shadows
look fatter at 33% (SSS off).
- Grass: v11 put the whole 25% that vanilla's dither drops up close into world cells (holes). v13 keeps the screen
  dither's constant 25% (dither >= 0.25) and gives only the distance part the cell value (0.25 m, 0.25-1): the game's
  density at every distance, stable band.
- SSR Full above 50%: SSRFactor() = render / min(render, display / 2) (1 to 2, non-integer): the half-display buffers
  filled (67%: 1920 instead of 1267 wide). HiZ copy: min of the 2x2 render texels from floor(texel x F); raycast gather
  from floor(texel x F), ceil(F) per axis. At 100% the game's (F 2); more there needs bigger buffers.
- Shadows at 33% (SSS off): one cascade lookup per render pixel (9x fewer than at 4K), rebuilt by DLSS over frames.
- Flowers: open (trace needed: which shader draws the bush).

## v13 result (debug10), v14

- Grass Distance Fade removed: ATN saw no real difference moving the camera (debug10); the grass popping in and its
  closer LODs are the CPU's (grass placement, scrub node grass_lod_distance), not the dither.
- Shadows thinner / with more holes below 100% (SSS on and off, debug9 / debug10): the DLSS addon's texture LOD bias
  also reached the shadow maps (the trees' leaves cut sharper alpha holes). DLSS v10: only in the main view.
- Flowers / tree leaves unstable with jitter (paused): motion vectors checked (rigidleaf_v3 0x09117812: the same
  jitter terms as the static path, prev wind time), leaves dissolve in texture space; open (alpha-tested petals and
  needles thinner than a pixel; preset L forced by the NVIDIA app; LOD bias Sharper).

## v15

SSR Resolution moved to the DLSS addon's overlay (graphics options there, ATN); this addon reads ReShade.ini
[Shogun 2 DLSS] SSRResolution every frame (OnPresent, default Full).

## v16: plant fade pattern stable with jitter

ATN (debug11, DLSS v12): flowers and leaves still flicker with jitter at any preset, LOD bias or particle mask. The trace
now lists every target: the leaves' motion vectors are written (G-buffer rt3, cleared each frame) and the engine adds
the jitter to the projection as the shaders expect (+0x19a42b4: x + jx w, y + jy w; g_camera_jitter from the same
camera fields at +0x1a92a85). What is jittered on screen: get_surface_colour's dissolve (a fading mesh, g_dissolve_enable,
clips by s_dissolve_map at the jittered clip position x screen_size / 64), used by rigidstandard ps30_gbuffer_alpha_test
(0xAECABA3F) and rigidvertexwind ps30_gbuffer (0x557A56D5), both in the flower and tree traces. dissolve00 / 01 look the
pattern up at SV_Position / 64 (the same texels as the game without jitter at full size). The forward variants
(0xED622011, 0xA406D4BE, 0xE16A1D78) never draw in the battle traces. Leaves (rigidleaf_v3), branches, tree billboards
and imposters dissolve in texture space, grass on the pixels: stable already.

## v17: Foliage Backlight

ATN (debug13, every setting maxed): the meadow is covered in white specks that flicker, only facing the sun (gone with
the sun behind the camera), SSR and SSS on or off alike. lighting.hlsl standard_lighting_model_directional_light gives
IS_FOLIAGE pixels the sun's backscattering: extinction plus Schlick phase inscattering (g 0.8, peaked toward the sun),
the inscattering with distance = 0.001 / max(0.1, dot(N, L)) x (dot(N, L) < 0): a step from 0 to full where a blade
turns away from the sun, so neighbouring blades flip between dark and bright. sunlight00-03 (directionallight.hlsl
ps30_main_highdef 0xED1BED93, used every battle frame; lowdef 0x5496DE73; overlay 0xC3E0E939 / 0xD5FDDE8F) scale the
sun's backscattering by Foliage Backlight (Extra, 0-2, 1 = the game's); the ambient backscattering is kept. Decompiles
recompiled against the originals: same signatures and constant reads (the decompiler compares the bool
g_use_spherical_harmonics instead of testing it; int / float casts around the spherical harmonics loop).

## v18: Foliage Sun Glints, Foliage Reflections

ATN: Foliage Backlight changes the trees' leaves (and a few leaves of the traced plant), not the meadow's specks: the
grass's normals face up, toward the sun, where the backscattering's inscattering is off. Next suspects, both on
IS_FOLIAGE pixels (flags & 128, decoded before them) in sunlight00-03: the sun's specular (get_reflectivity_dir_light x
sun_colour, added once at the end) x Foliage Sun Glints, and the environment reflectivity (get_reflectivity_env_light,
the probe's multiplier; SSR is a later pass) x Foliage Reflections. Extra, 0-2, 1 = the game's.

## v19: Foliage Sun Glints only, Highlight Hue Shift

ATN: Foliage Sun Glints at 0 removes the meadow's specks; Foliage Backlight and Foliage Reflections are right at 1:
both removed (sunlight00-03 keep only the sun's specular x Foliage Sun Glints on IS_FOLIAGE pixels).
Highlight Hue Shift (as Tales of Arise) in both HDR modes, Extended 0.30 and PsychoV31 0.24 by default: above mid gray,
fully from scene white, the hue moves toward the game's SDR image's (its curve and grading on the same input; OkLab,
brightness and chroma kept). Extended's Hue Correction is removed.
The DLSS addon's SSRResolution is read when the addon attaches and while ReShade's overlay is open (each read checks
ReShade.ini's file date) instead of at every present.

## v20: tree motion vectors, VFX brightness, SSR ray steps, shadow samples; Radial Blur removed

- Tree motion vectors (the flowering bushes, ATN debug14 / debug15): the tree format's vertex shaders
  (rigidleafcommon_v3 / rigidbranchcommon_v3) blend two instance transforms with half-precision bone weights:
  s = position.w x (weight0 + weight1) is not exactly 1. They draw the homogeneous (s p, s) (= p) and pass the previous
  position as (s p_prev, s); the pixel shaders read it with w = 1, s p_prev, off by (s - 1) p with p in world space
  (hundreds of meters). The DLSS addon's capture (paused): 10% of the pixels, all on trees, moved by up to 1000 px,
  signs per branch, the same every frame, so DLSS dropped the trees' history every frame (they flickered with jitter,
  and were still without it). treevelocity00-03 (rigidleaf_v3 0x09117812, rigidleafwet_v3 0xB670BCA1, rigidbranch_v3
  0x29EB778A, rigidbranchwet_v3 0x3A9E203D, ps30_gbuffer) read the previous position with its w. Decompile fixes: input
  widths, the flags compare (g_untextured, snow), -pi. Recompiled against the originals: same opcodes and constant
  reads, TEXCOORD7.w now read. Billboards and units compute theirs otherwise.
- Fire & Glow / Smoke & Dust Brightness (Extra, HDR, 0-10, 1 = the game's; as twpharaohdynasties' VFX boost):
  effects_overlay (0x3C9BC2F9, vfxoverlay00) composites the particles' buffers, the additive one (fire, sparks, glows)
  and the alpha-blended one (smoke, dust); the addon picks the slider from the draw's blend state (dest ONE: additive)
  into SI.vfx_brightness before the draw.
- SSR ray steps (the DLSS addon's SSRSteps): ssrray00's HiZ traversal gives up after 100 steps (then the probe is
  reflected): x 1 / 2 / 4.
- Shadow samples (SSSSamples): Bend's screen-space shadows reach SAMPLE_COUNT pixels, the game's 120 (at 4K half
  the 1080p reach) or 240. Both are compiled into sss00 / 01 (WriteScreenSpaceShadow's sample count is a literal at
  each call: unrolled, no indexed temporaries; a branch on the constant).
- Radial Blur slider removed (the game's effect as it is). Recommended: Foliage Sun Glints 0, Bloom 1.

## v21: finer VFX sliders (Extra (Experimental)), SSR / SSS further, hue defaults

ATN: the plants are fixed. VFX sliders move to "Extra (Experimental)", all named "VFX Brightness: ...", finer:
- Fire & Glow: the additive particles' own shaders (vfxglow00 particle.hlsl ps30_volumetric_particle 0x40744308,
  vfxglow01 particle_screen_splat 0xF70E8B73; recompiled against the originals: same signatures and constant reads,
  the spherical harmonics loop's int / float casts).
- Trails: ribbon00 (0xA583B6F4, drawn into the same additive buffer).
- Firelight: particlelight00 (0x70CAA144), the light particles cast on the scene.
- Smoke & Dust (brightness) and VFX Opacity: Smoke & Dust (ATN: black smoke did not change; it is dark, its look is
  its opacity): the effects overlay's smoke draw (blend one / source alpha: premultiplied colour and transmittance T):
  T^k (Beer-Lambert), colour x (1 - T^k) / (1 - T). The additive overlay draw is left alone.
Shadow samples to 960 (120 / 240 / 480 / 960, all compiled: 8263 instruction slots, unrolled, 4.3 KB groupshared),
SSR ray steps to 16x. Highlight Hue Shift defaults (ATN): Extended 0.45, PsychoV31 0.38.

## v22: banner motion vectors, projectile trails, glowing meshes, PsychoV31 highlights

- Banners and flags flickered while paused (ATN debug16, Ultra Performance: a near banner's motion vectors pointed
  300-590 px away, the same every frame; a far flag 1 px). cloth.hlsl is simulated on the CPU and passes the previous
  step's positions (prev_position); paused, the simulation stops but keeps the last step's, here a jump. clothvelocity00
  (vs30_main 0xBDFF60D4, written from the source; recompiled: same signatures) uses the current position while the
  scene's time stands still (time_in_sec == prev_time_in_sec, as paused).
- VFX Brightness: Trails now also scales projectiletrail.hlsl (0x03F58817: arrows, bullets, artillery; drawn into the
  scene, not the particle buffers; written from the source, the decompile merges its packed inputs; its distortion pass
  is left alone). Fire & Glow also scales rigidglowcolour / rigidglowtexture (0xBA0315BE / 0x546A3049: burning
  buildings' fire panels). Not reachable without a decompiled G-buffer shader: rigidburning's ember emissive.
- PsychoV31: its contrast x the curve's (1.40 at mid gray) also lifted its highlights by up to about a stop over the
  game's curve (+0.7 at 8x mid gray, +0.85 at 32x; ATN: overblown). V31's highlight contrast 0.86 brings them back to
  Extended's within 0.1 stop from mid gray to 128x (tools\shogun2\psycho_fit.py: V31's tonal grading against
  Extended); the shadows keep the game's contrast.

## v23: PsychoV31 with its own contrast again

ATN: no contrast match. PsychoV31's contrast is its own again (Contrast 1 = V31's), its highlight contrast 1: v22's
match of the game's curve (x 1.40 at mid gray) lifted the highlights and needed highlight contrast 0.86 against it.

## v24: Bloom without the flares, Cone Response Exponent, Firelight on point lights, Recommended without flares

- Bloom scaled the tonemap's whole bloom input, which hdr_lenseflare (hdrflare00) fills with the bloom and its lens
  flare ghosts: Bloom changed the flares too (ATN). Bloom now scales only the bloom there.
- Recommended: Lens Flares 0 (ATN: ghosts on every light).
- PsychoV31 Cone Response Exponent (as ruse's psychotm_test31): the tonal power is Contrast x the exponent and the
  purity is divided by Contrast, so Contrast keeps the saturation and the exponent changes it.
- VFX Brightness: Firelight also scales the deferred point lights (pointlight00 / 01: fires, explosions, torches,
  lanterns). The particles' own lights (particlelight00) are rare: 1 draw in debug16's burning scene, 23 point lights.
- VFX sliders in 0.1 steps.

## v25: shadow samples to 3840, SSR ray steps to 64x

ATN: Shadow samples up to 3840 (120 x 2^0-5), SSR ray steps up to 6400 (100 x 2^0-6). Bend's screen-space shadows
unrolled every sample count (960 and below: 8263 instruction slots); 3840 that way would be tens of thousands. Its loops
now run at the sample count given at run time, each depth read written to groupshared in the read loop (Bend kept 4
arrays of reads per thread for a second loop), the main samples 4 per iteration into the same 4 shadow values: Bend's
results, 463 instruction slots, 10 temps, groupshared 3968 floats (15.5 KB).

## v26: heat haze smooth below 100%, ATN's presets, SSR ray steps removed

- ATN debug17: a mosaic over a campfire with every VFX slider at 0: the heat haze (Extra: Distortion; the game's
  Distortion Effects). Its distortion texture is drawn at the render size; below 100% each texel covers a block of
  display pixels and the game's point sampler gave each block one offset. tonemap01 now reads it bilinearly there
  (at 100% the game's sample).
- Presets (ATN): Recommended = HDR (PsychoV31), Lens Flares 0, Foliage Sun Glints 0.15, Video AutoHDR 0.25, Highlight
  Hue Shift 0.25, VFX 2.5 / 2.0 / 1.8 / 2.0 / 1.0. Recommended (SDR-like Saturation) beside it: the same with Cone
  Response Exponent 1.20, Highlight Hue Shift 0.35, VFX 1.2 / 3.0 / 2.0 / 2.0 / 1.0. Reset on its own line below.
- Highlight Hue Shift defaults: Extended 0.20, PsychoV31 0.25.
- SSR ray steps removed (ATN: no visible or performance change): the game's 100 steps.

## v27: shadow stability, shorter tooltips

- ATN: some screen-space shadows flicker up close, also without the mods. The game uses Bend's defaults (surface
  thickness 0.005, bilinear threshold 0.02, shadow contrast 4: tweaks sss_* at +0xd4080..+0xd4320). Contrast 4 turns a
  depth match into full shadow within a quarter of the window, so shadows switch fully on / off between frames. Shadow
  stability (DLSS addon, ReShade.ini SSSStability): Steadier halves the contrast (Bend's other recommended value, 2),
  Steadiest also sets Bend's IgnoreEdgePixels (depth edges cast no shadow; thins some foliage shadows).
- "Recommended (SDR-like Saturation)" renamed "Recommended (Native-like Saturation/Contrast)".
- Tooltips shortened, for players.

## v28: heat haze steady below 100%, shadow softness, heat haze slider with the VFX

- ATN: below 100% the heat haze moves left and right and looks low quality. Its distortion texture is drawn in the 3D
  passes with DLSS's jitter, but tonemap01 applies it to DLSS's steady output: the haze moved by up to 1.5 display
  pixels every frame at 33%. The DLSS addon (v24) shares each evaluation's jitter (dlss_jitter.hpp, cross_addon);
  tonemap01 reads the texture where the pixel's scene point was drawn, with a cubic B-spline over the render-size
  texels (smooth at any scale). At 100% the game's read.
- Shadow softness (DLSS addon, ReShade.ini ShadowSoftness): the cascades' 3x3 filter replaced by a separable tent of
  radius 2.5 / 3.5 shadow-map texels (4 x 4 comparison gathers) for shimmering sun shadows with SSS off (and the
  cascades under SSS).
- The heat haze slider (heat_haze) moved to the VFX sliders: "VFX Distortion: Heat Haze".

## v29: VFX Brightness: Dim Fire & Glow

ATN: house fires reach Peak at Fire & Glow 1 while fire arrows, torches and other glows stay dark. All are the same
additive particle shader (their emissive strength is per effect; no effect data ships with the game, and house fires
are bright where many particles overlap), so the split is by brightness: the effects overlay's additive draw scales the
summed glow by 1 + (k - 1) p^2 / (y^2 + p^2), p = 2 scene-linear (x k when dim, x 1.04 at 10). Every VFX pixel shader
permutation in shaders.pack is covered (overlay, volumetric / splat / ribbon / light particles, projectile trails,
glow meshes, point lights, distortion via Heat Haze) except rigidburning / rigidburningpanel's ember emissive (G-buffer).

## v30: heat haze in the depth of field, VFX effect test, hue defaults

- ATN: haze stayed over burning houses at Heat Haze 0. With depth of field on, depthoffield.hlsl cs_coc_bokeh
  (0xB25F26C7 high / 0xB333A1B3 low) reads the scene through the distortion texture too (distort_pixel_index, whole
  pixels: only strong haze shows) and the blur passes write it over the scene before DLSS; the tonemap distorts it
  again. dofcoc00 / 01 (dofcoc.hlsli, written from the source) scale the offsets by Heat Haze and by the render scale
  (the offsets are screen UV, counted in full-size pixels: 1 / scale too strong below 100%).
- VFX Effect Test (Advanced, vfx_effects.hpp): ATN wants house fires apart from the other fires (Dim Fire & Glow brightens
  house fires too much). The volumetric / splat particles' effect constants (scripted_effect_info_constants_VS, b3 / b2:
  colors, emissive, animation; wind left out) hashed into an ID (CRC32) that stays the same between sessions, read at
  the game's Unmap of the buffer seen at a particle draw (read back once before that). Glow meshes: IDs 1 / 2. Hide one
  effect or show only it, previous / next effect on screen; the overlay shows its ID and emissive range. Texture IDs
  would not work: most fire draws share one 1024x1024 texture (debug16 trace).
- Highlight Hue Shift defaults (ATN): Extended 0.33, PsychoV31 0.42.

## v31: fire by effect, Distortion and Haze in Extra, one Recommended, shadow map stability

- ATN (v30 test): the haze over burning houses is gone. The haze slider is back in Extra: "Distortion and Haze".
- Fire & Glow per effect (ATN's VFX effect test IDs): burning houses 9FC96955, campfires FE957C04
  (vfx_effects.hpp). vfxglow00 / 01's draws take SI.vfx_glow_draw, set per draw from the effect: VFX Brightness:
  Burning Houses (default 1), Campfires (default 1, Recommended 5), Fire & Glow (the rest). The effect is looked up only
  in HDR when those sliders differ (or in the test). Glow mesh rigidglowcolour (burning buildings' fire panels) follows
  Burning Houses. Dim Fire & Glow removed.
- "Recommended (Native-like Saturation/Contrast)" removed (ATN); Recommended adds Campfires 5.
- Shadow map stability (DLSS addon v25, ReShade.ini ShadowMapStability): the cascades (SSS off, and under SSS) shadowed
  surfaces the sun grazes in patches (the filter reaches across the slope: acne that changes with the camera). The
  receiver moves along its normal (from the neighbouring pixels' positions) by half / all the filter radius in texels
  (1.5, or Shadow softness's 2.5 / 3.5) x sin(normal, sun), in each split's texel size.

## v32: steady effect IDs, effects set in the test, shadow softness removed

- ATN: the effect IDs changed when the camera brought more effects on screen. The constant buffer's mid colours and
  their offsets (the remaster's colour curve) are only set by effects that have one: the others keep the previous
  effect's values. The ID now hashes what every effect sets: start / end colours (c0-c3) and fade / thickness /
  emissive, animation, rotation (c16-c20). UpdateSubresource of a tracked buffer is read too (update_buffer_region,
  _command). v31's IDs (9FC96955, FE957C04) no longer apply.
- VFX Effect Test: "Set as Fire & Glow / Burning Houses / Campfires" for the selected effect, saved in ReShade.ini
  [Shogun 2 VFX effects] BurningHouses / Campfires (hex IDs; a key once written replaces that kind's defaults). Glow
  meshes too (default: rigidglowcolour as Burning Houses); glowmesh00 / 01 take SI.vfx_glow_draw.
- Recommended: Distortion and Haze 0.1, PsychoV31's default Highlight Hue Shift (0.42).
- Shadow softness removed (ATN); Shadow map stability's offset is half / all of the game's 3x3 radius (0.75 / 1.5
  texels).

## v33: ATN's effects as defaults, Big Fires, test hidden, banners while paused

- ATN's effect choices (VFX effect test, saved lists) are the defaults (vfx_effects.hpp DEFAULT_KINDS): Big Fires
  (burning buildings, castles, walls) = glow mesh 1, FC75D250, DCB6C2CB, FF972FE7; Campfires = 73B8E4C8.
  ReShade.ini [Shogun 2 VFX effects] BigFires / Campfires still replace them once written.
- "Burning Houses" renamed "Big Fires" (vfx_big_fire). Campfires 0-50 in whole steps. Recommended: Fire & Glow 5,
  Big Fires 1, Campfires 15.
- The VFX effect test's settings are commented out (addon.cpp, "VFX effect test (hidden)"): uncomment to use it again.
- Banners while paused (debug18): the cloth VS's "time stands still" check is now |time - prev time| < 1 ms. The paused
  banner still had 700-1000 render px of motion with v22's exact equality although the trace printed both times as
  98.3980 (its prev positions collapse toward a line: not the last simulation step). The DLSS addon's trace now prints
  the difference.

## v34: banners' motion vectors, the sea's overlay below 100%, SDR-like preset

- Banners while paused (debug19 capture: time - prev time exactly 0, so v33's check held, yet with the previous position
  = the current one the banner moved up to 33000 px): the cloth positions are homogeneous; the units' banners (UI,
  hidden with K) carry a w != 1, and the pixel shader's motion vector projects xyz with w = 1. clothvelocity00 divides
  the previous position (and the current one while paused) by w.
- Sea battles below 100% (ATN debug19 UP / DLAA): selection rings, firing arcs, wakes and bow waves showed at a third of
  their size in the top-left at 33%. They are drawn into the sea's colour overlay (indicator ps30_main_to_overlay
  0xC57C222D, seainteraction 0xC8375A74, wake 0x06701006), which ocean.hlsl reads at the sea's full-screen position
  (its decal projection), while the DLSS addon's render scale drew them into the overlay's top-left part. Their draws
  now use the whole target (callbacks, the game's shaders; the viewport restored after each).
- Preset "Recommended (SDR-like Contrast/Saturation)": Recommended with Cone Response Exponent 1.25 (ATN).

## v35: SDR output

- Output "SDR" for displays without HDR (or Windows HDR off): a 10-bit gamma 2.2 swap chain, white = the display's
  (Peak, Paper White and UI hidden). Rendering Mode SDR: the game's image, its Brightness setting too (since 2026-12-22); HDR (Extended): the game's curve with the
  Extended sliders (no room above white to extend into); HDR (PsychoV31): mapped to SDR within BT.709. Video AutoHDR
  off. Clipped per channel as the game.
- Output "Auto" (new default): scRGB when Windows HDR is on for the game's display, else SDR (checked at the first
  swap chain). A saved HDR10 / scRGB choice is kept.

## v36: less CPU

- ReShade's overlay was built every frame, closed too: the addon read the DLSS addon's options on the reshade_overlay
  event, and ReShade draws its overlay whenever an add-on has that event. Read now each frame while the overlay is open
  (reshade_open_overlay) and as it closes.
- VFX effect test bookkeeping (effects on screen, per draw and per frame) only once the test is used (it is hidden).
- Effect IDs: a buffer map / unmap takes a shared lock or none (the exclusive lock only for the effects' own buffers),
  a particle draw a shared lock once its buffer is known.
- Sea overlay: the render target is checked only when the viewport is smaller than the screen.
- Debug logging (DEBUG_LEVEL_0) off.

## v37: brighter sun, SDR-like preset

- Sun up to 20 (was 2). ATN debug20 (Sun 2, Peak 1000, Paper White 203): the disc flat at about 375 nits. Not a clip:
  the game's sun textures (models.pack rigidmodels\skybox\sundisk1.dds / sundisk_foggy.dds, DXT5) are an even white
  disc with a soft alpha edge, drawn into the 16-bit scene; its brightness only follows the slider (and the tone curve).
- Recommended (SDR-like Contrast/Saturation): Highlights 0.95, Cone Response Exponent 1.34, Highlight Roll-off 2 (ATN).

## v38: presets

- Recommended: Sun 2 (ATN). Recommended (SDR-like Contrast/Saturation): Cone Response Exponent 1.30 (ATN, was 1.34).

## v39: SSR ray steps back, wind-blown flags while paused

- SSR ray steps (the DLSS addon's SSRSteps, 100 x 2^0-6) back in ssrray00 (ATN: the reflections are on the sea in sea
  battles, where v26 had not tested them).
- ATN debug21 (paused, time - prev time 0): two big banners (camp / castle flags) flickered with motion vectors of
  80-1500 px. They are rigidtextureblendwind meshes (VS 0x40E181C2), not cloth: their previous position comes from the
  instance's previous matrix, which differs from the current one while paused (the game's shader also uses the current
  time for the previous wind). flagvelocity00: while paused the previous position is the current one.

## v40: menu figures, campaign overlay below 100%, SSR ray steps removed again

- Menu figures (clan leaders, generals: variantweightedvtf / rigidstandard ps30_main_ui, 0xF45347E8 / 0xA406D4BE)
  turned see-through (ATN debug22): the UI target is 8-bit in the game, upgraded to 16-bit here, and the first writes
  alpha 2 for lit pixels (and both colours above 1). Their output is clamped as the 8-bit target did. (Their other two
  permutations, variantrigid / variantweighted, already write 0-1.) Since 2026-12-24 only on a target the game made with 8 or 10
  bits (menu_figures.hpp): the game holds 0xA406D4BE's bytes a second time for see-through things in the scene, whose highlights
  a clamp would cut. Naval battles draw it into the interface's 8-bit target: clamped there as before.
- Campaign map below 100% (ATN debug22: roads moving with the camera, in the wrong place): the map overlay (roads,
  borders, rivers) is drawn into a 4800x2700 target at its full size for the whole view, but sunlight02 / 03 and the
  campaign water (waterplane campaign high / medium / ultra 0xF7103E54, low 0x630BA7A4) read it at the projected
  position x viewport / screen: the render size's part of it. That factor is divided out (at full size the game's).
- SSR ray steps removed again (ATN: no visible or performance change on the sea either).

## v41: the sea's reflections at the right edge below 100%, Fall of the Samurai's campaign map in PsychoV31

- ATN debug22 / 23 (99% and 50%): the distant sea's reflections turned bright along the right edge, ~32 render px at
  any scale (34 / 70 output px), only in the far-water band. ssrresolve00 reads the reflected colour from the scene's
  mip chain at a level by the ray's length (up to mip 5: 32 px texels); those mips also average the unrendered rest of
  the full-size texture. Below 100% the lookup stays half a texel of its coarsest mip inside the rendered part.
- Fall of the Samurai's campaign map (bos_japan) has a much flatter tone curve than every other map (film slope 0.52
  in winter, 0.63 / 0.68 spring / summer, shoulder 0.23-0.40; elsewhere 0.88 / 0.13-0.14): PsychoV31 (own contrast) showed
  it far brighter than SDR (debug22: SDR 88-nit snow at 235 nits, Extended 140). PsychoV31's response power now x the
  map's slope / 0.88 (like the cone exponent): the same on every 0.88 map.

## v42: PsychoV31 grading as in Tales of Arise, credits, Ko-fi

- PsychoV31: Highlight Contrast, Shadow Contrast, Flare (slider^5), Dechroma, Gamut Compression and Gamut Compression
  Mode (BT.709 / BT.2020 / Display P3; SDR output BT.709), Highlight Saturation Shift (the SDR image's saturation in
  the highlights, Highlight Hue Shift's weighting). After the hue shift and the game's gamma, colors outside the
  target are brought to its edge (FitToTargetGamut). Defaults: V31's own (1 / 1 / 0 / 0 / 1 / BT.2020 / 0).
  ShiftSaturationToward and FitToTargetGamut are at the end of psycho_test31.hlsli.
- About: credits (RenoDX and PsychoV31 by ShortFuse, Musa's custom PsychoV31; Bend Studio's screen-space shadows,
  Apache 2.0, license shipped as APACHE_LICENSE-2.0.txt), ATN's Ko-fi (Simple and Advanced).

## v43: a note above the fire sliders

- PsychoV31 and Extended: "Fire too pink, too orange or too pale? Change the settings below." above Highlight
  Saturation / Hue Shift (/ Saturation Shift), Highlight Saturation moved next to them (as Tales of Arise). ATN's
  defaults kept (hue shift 0.42 / 0.33).

## v44: Complete Edition names, in-game settings note, Nexus

- The folder and addon are now twshogun2completeedition (renodx-twshogun2completeedition.addon64): delete the old
  renodx-twshogun2.addon64. Settings are kept (ReShade.ini [renodx]).
- General: yellow note "Use these in-game settings: Gamma 22 and Brightness 10."
- About: NexusMods button next to ATN's Ko-fi; every section title green (settings.hpp default_section_tint).
- Not yet: the Visibility Bitmask AO (cs50_new_sweep / new_collect with the DLSS addon's render scale).

## v45: Highlight Hue Shift 0.46, Nexus label, AO trace

- PsychoV31 Highlight Hue Shift default 0.46 (ATN; Reset / Recommended too).
- "NexusMods (For RenoDX + DLSS)" (as Ryse).
- Debug (Advanced): AO pass counter and "Trace ambient occlusion" (the next frame's ssao_3k passes to ReShade.log), for
  the Visibility Bitmask AO with the render scale. Its settings will go into the DLSS addon's Graphics (ATN: every
  graphics option there).

## v46: Visibility Bitmask AO with the render scale

- The new SSAO's collect (ssao01_0x98BB1159, replaced): the game's collect, or the Visibility Bitmask AO over the
  render-scale viewport (camera_VS_PS inv_projection c26, viewport c38) with its own 5x5 depth-weighted denoise (the
  new path has no blur). Settings in the DLSS overlay (Ambient Occlusion).
- Debug section (AO counter and trace) removed.

## v47: AO radius to 10

- ReShade.ini AmbientOcclusionRadius clamped to 0.25 - 10 (the DLSS overlay's slider).

## v48: faster ambient occlusion, Quality

- Ambient occlusion faster and Quality: twwarhammer2/bitmask_ao.hlsli as the other Total War mods; the Quality from
  the DLSS overlay (ReShade.ini AmbientOcclusionQuality).

## v49: Light Bounce, AO Directions

- Ambient Occlusion Directions (2 / 4 / 8 slices around the view vector, default 4 as before; SI.ssao_directions):
  fewer is faster. From the DLSS overlay (ReShade.ini AmbientOcclusionDirections).
- Light Bounce (Experimental): twattila/light_bounce.hpp on sunlight00-03 (camera b0, G-buffer t7 / t9) with
  light_bounce.hlsli: spherical normals, albedo x (1 - metalness) x 0.96, unlit pixels (flag 1 clear) none; position
  from g_viewport_dimensions (the render size at any render scale). Settings from the DLSS overlay (ReShade.ini
  LightBounceStrength / Radius / Resolution / Quality / Directions).

## v50: Light Bounce Temporal Smoothing, Eighth, 16 directions

- Light Bounce Temporal Smoothing (ReShade.ini LightBounceTemporal), Resolution up to Eighth, Directions up to 16,
  from the DLSS overlay.

## v51: Game's ambient occlusion at its own cost

- Game's ambient occlusion costs what it did again: the replaced AO pass is the game's code only and the Visibility
  Bitmask is the addon's own 8 x 8 compute shader dispatched in its place (twwarhammer2/line_sweep_ao.hpp
  DispatchInstead, the addon's settings bound at b13). Before, one 1024-thread shader held both (fxc X4714: fewer
  threads in flight even for the game's path). Here in place of the collect (ao_bitmask_collect.cs_5_0.hlsl, tiles
  with a 2-pixel border).

## v52: AO Depth Levels, Light Bounce levels

- AO Depth Levels (ATN: Rome II's frame time spikes gone with them): twattila/depth_levels.hpp builds the AO's depth at
  1/2 to 1/32 (5 mips of R32G32_UINT, one compute dispatch a level, depth_levels.cs_5_0.hlsl: each texel one depth texel
  of its 2 x 2 in a rotated grid, its bits and coordinate) before the Visibility Bitmask pass and binds them at t41
  (twwarhammer2/line_sweep_ao.hpp OnCollect: the collect's t0, kept for DispatchInstead). A sample 8 x 2^n to 16 x 2^n
  depth texels away reads level n at that depth texel's own position (depth_levels.hlsli, BitmaskSampleLevel in
  bitmask.hlsli; as Scalable Ambient Obscurance). Same look; the far samples stay in the texture cache, so more
  Directions / Quality cost much less.
- Light Bounce levels: the prepared light and geometry with 5 more mips (twattila/light_bounce_levels.ps_5_0.hlsl after
  the prepare: light the mean of 2 x 2, geometry one of them in a rotated grid); the trace's far samples read them
  (BitmaskSampleLevel). Same look, cheaper at Full / Half resolution and large radii.

## v53: Light Bounce G-buffer reads

- Light Bounce: the G-buffer read through twattila/light_bounce_gbuffer.hlsli (MSAA builds for the games with MSAA;
  this one has none: unchanged).

## Zip v59 (2026-10-26): licence files

- APACHE_LICENSE-2.0.txt in the zip: the screen-space shadows are Bend Studio's (Apache 2.0, as shipped in the game's
  shaders.pack), changed by RenoDX (twattila/bend_sss_gpu.hlsli: the render scale); RENODX_LICENSE.txt as before.

## v60 (2026-10-26): contact-hardening sun shadows (PCSS), untested in game

- ATN: a licence-free PCSS. Percentage-closer soft shadows are R. Fernando's technique (NVIDIA, 2005, a public paper);
  `twattila/pcss.hlsli` (Shogun 2's `shaders/` until 2026-11-22) is written from the paper (RenoDX, MIT), no code
  from elsewhere. MIT / Apache code that would also have been usable: AMD GPUOpen ShadowFX (MIT, D3D11 HLSL, contact-hardening kernels), Bevy (MIT / Apache 2.0, WGSL),
  Filament (Apache 2.0).
- In the sun's shadow mask pass (sss.hlsli SampleShadowSplit, every cascade): in place of the game's 3x3 filter, the
  blockers' average depth within 24 texels (texels the game's comparison sampler finds in shadow: either depth
  direction), the penumbra the sun's size makes across the gap to the receiver (world units from the cascade's
  orthographic matrix), then a 24-sample comparison filter that wide (1-24 texels). Vogel disks turned per pixel (a
  still pattern since 2026-12-22; by the frame too only under Ray Reconstruction, shadow_noise_frame).
- DLSS addon: Shadows > "Sun shadow softness (PCSS, experimental)", 0-5 degrees (the real sun 0.5), 0 the game's filter
  (default; Graphics 2 of 2's two buttons set it back to 0). ReShade.ini SunShadowSoftness.
- GPU test (tools\shogun2\pcss_test.cpp, run on the src\games\twattila folder): fully shadowed and fully lit away
  from a caster's edge; penumbra 3 texels near the caster, 15 far from it; the same with reversed depth.

## v61: Remastered CE

- Remastered CE (JakeTheRipper's patch; installer looked at, not run: it needs the Steam CE executable) rebuilds two
  of the sun shadow mask compute shaders (its edge rejection and floating-banner exclusion): sss00 0x34ECD06E ->
  0x9147EB4E, sss01 0x1B529672 -> 0x7FA1D600. Both get this mod's (PCSS, stability, render scale) as on CE. Its
  other shader changes (particle and ribbon vertex shaders, blood decals, the grass source) are not ones this mod
  replaces. ReShade and the addons go into Remastered CE's own folder (CE\RemasteredCE, where its executable runs).


## v72 (2026-11-14): variantrigid out of view, dissolved leaves, reflection rows, coloured shadows (installed 07:50 with renodx-tw-dlaa64.exe helper112, not run in game; first install with the helper: NVIDIA DLLs 310.9.16, the game's 310.5.2 renamed aside)

- **Shadow casters out of view** (the same Experimental row, off) also takes variantrigid's shadow draws (B0E006EE: 10 draws,
  4 to 256 instances in the battle trace), placed by their instances' rows (v8-v10) as the rigid ones
  (rt_capture / rt_rows_cascade_variant), their rows every frame (they sway in the wind like banners: what carries them
  isn't known). The sway itself (under 2 cm) is left out.
- test/tw_shogun2_shaders part 10 for both: the capture and rows versions against the game's AC25DAB8 and B0E006EE.
- Out of view, a dissolved tree's leaves no longer cast (rt_capture_cascade_tree_leaves): left out where the leaves' pixel
  shader (A97EF2E0) drops every texel at every dissolve value (saturate(fade) x fade > 1 - 0.196, fade = 1 - v10.y). Its
  branches keep casting, as in the game (their shadow pixel shader reads no fade). Part 12: against the game's leaf shadow
  pass (its vertex and pixel shaders, an occlusion query) at 12 fades; control: the branches' version keeps them.
- **Reflection reuse** (Experimental, off: from ReSTIR GI with the ray-traced Global Illumination, or Own ReSTIR) and
  **Steadier water reflections** (Experimental, off): Attila's RT_REFLECTIONS_REUSE / _OWN / _STEADY (DLSS addon v64).
- Not done: far tree cards out of view (rigidtreebillboard 30C453EE): no rows path (each card turns to the shadow camera at
  its corners and takes its own atlas view from its facing: no shared mesh and mask), 38.8M indices x instances a frame;
  Softer Water Reflections (needs rt_water_plane's roughness and the water's positions).
- **Coloured shadows** (Experimental, off; with Light through leaves): sunlight through sails, banners and cloth takes their
  colour (Attila's RT_COLOURED_SHADOWS): the helper's filter at t50 for the sun draws with this frame's trace, every use of
  the sun's colour in sunlight00-03 multiplied by 1 - it (shaders/rt_sun.hlsli RtSunColour); the G-buffer guides written
  for it (the colour where the screen shows the cloth). Part 13 (WARP): in each of the four, the filter 1 gives exactly the
  picture of the sun colour 0, unbound the sun lights it; control: half the filter lies between.

## v71 (2026-11-14): cloth, sprite soldiers and trees out of view, Path-traced AO rows (built only, not run in game)

- **Shadow casters out of view** (the same Experimental row, off; DLSS addon v63) also takes the shadow pass's cloth (sails,
  banners: 8A00A1D4, 44 draws in the battle trace), sprite soldiers (E3DA20D4, 272 draws; only with Sprite Soldier
  Shadows on, cards turned to the sun as the game's shadow pass turns them) and trees' leaves and branches (5851CA62,
  6F20485E: 22 and 17 draws, 327K and 32K corners; swayed by the game's wind, leaves cut out by their diffuse alpha).
  Streamed out every frame in world space by their capture versions (rt_capture_cascade_cloth / imposter / tree: the
  game's corners and the UV of its mask test) through
  Pharaoh's outside-view geometry shader (twpharaohdynasties RT_LEAF): the triangles wholly outside the last frame's main
  view kept, cut out by the game's masks; the rest collapse (the main pass has them).
- Shared rt_core (opt-in, the other games unchanged): SceneShader::cascade_world, Host::cascade_world for one shader, its
  capture version in place of the game's vertex shader and its world positions into the captured buffer's world part in a
  clip-space game.
- test/tw_shogun2_shaders part 11: the capture versions against the game's four csos (world, UV), through the geometry shader
  with a main view (kept, collapsed) and a control (the view turned away keeps another set). The test's GPU lock is taken
  atomically now (made only where none exists, removed only while it is this run's).
- **Path-traced AO: Own Sky Rays** and **Steady Bounce Light** (Experimental, off; Attila's RT_PATH_SKY_APART /
  RT_PATH_KEPT_CUBE): the sky averaged from each pixel's own rays; the bounces' stand-in light from rt_sun's cube (texel 3
  w 1: the sun shaders' sky, texel 4 w 1: in the game's units).
- Still not done: units (140M indices x instances a frame, no rows), far tree cards (rigidtreebillboard 30C453EE: 39M) and
  variantrigid (B0E006EE: 13M), too many to stream out every frame; a fully dissolved tree (the leaves' fade) still casts.

## v70 (2026-11-14): rigid shadow casters out of view (built only, not run in game)

- **Shadow casters out of view** (Experimental, off; with ray-traced sun shadows; restart the game): buildings and rocks
  the main view culled but the shadow maps draw (rigidterrainblend vs30_shadow, AC25DAB8) join the ray-traced scene, as
  Warhammer III's: each mesh captured once in world space (rt_capture_cascade_rigid), its instances placed by their rows
  (rt_rows_cascade_rigid), those whose origin is in the main view left out (the main pass has them). Shogun 2 draws its
  shadow maps before its main view: they test against the last frame's (rt_core Host::cascade_last_view, opt-in).
- Not done: cloth and sprite soldiers' shadow draws (small, but not placed: streamed in the last frame's clip space they
  would shift with the camera), units (140M indices x instances a frame, no rows).
- test/tw_shogun2_shaders part 10: the capture and rows versions against the game's AC25DAB8.

## v69 (2026-11-14): rivers, lakes and the Ultra sea in the water reflections (built only, not run in game)

- **Ray-traced water reflections** (the row's new name; Experimental, off) also on the battles' rivers and lakes
  (waterplane high / medium / ultra, waterplane00) and the sea at water quality Ultra (ocean01). The water planes' draws
  are kept (their mesh, vertex shader and a copy of their g_world) and drawn again depth-only with the next frame's
  camera before the reflections; rt_water_plane takes the nearer of the sea's plane and them.
- test/tw_shogun2_shaders: rt_water_plane with a water mesh band (nearer: water; under the land: not), ocean01 and
  waterplane00 against the game's csos.
- Casters out of view (W7d) not made: the shadow pass comes before the main view, and its instanced draws are far too
  many to stream out every frame (rigid: 38M, 53M, 326M indices x instances in cascades 1-3; units 140M).

## v68 (2026-11-14): sea reflections, sun-facing sprite soldiers and far trees (built only, not run in game)

- **Ray-traced sea reflections** (Experimental, off; with ray-traced reflections): the sea (ocean, water quality High)
  is drawn after the reflections with no G-buffer of its own, so before them rt_water_plane puts its plane (its vertex
  shader's decal projection plane, from the last frame's draw) into a copy of the depth with the water's guides and a
  mask; the rays leave from it, the resolve keeps the environment under the sea, and the sea's pixel shader (ocean00)
  takes their reflection in place of the probes' / the sky's where they met something. Rivers and lakes (waterplane)
  keep the game's.
- **Sprite soldier shadows** (Experimental, off): the far soldiers' cards turn to the sun in the ray-traced scene
  (rt_capture_imposter; off: they face the camera, as before). **Far tree shadows** (Experimental, off): the far tree
  cards join the scene turned to the sun with the atlas view the sun sees (rt_capture_tree_billboard; the scene had
  left them out).
- Shared (twattila/rt_core.hpp): a scene_draw host's shader with a capture version streams out through it in clip
  space (Ryse and Expeditions give none: their path is as before).
- test/tw_shogun2_shaders parts 5-8: the captures against the game's csos (card, view, UV), rt_water_plane against
  the CPU, ocean00 against the game's (its five outputs the game's unless the rays are bound and flagged), controls.

## v67 (2026-11-14): Path-traced AO, Light Through Foliage, specular occlusion (built only, not run in game)

- **Path-traced AO** (Experimental, off; with path tracing and ray-traced GI): the paths bring the sky's light, the
  sun light draws get their lighting without the game's ambient (the cube and the harmonics' flag zero). Battles only:
  the campaign map keeps the game's ambient. rt_sun is Shogun 2's own: the paths' sky is the sun shaders' ambient
  (influence x cube + the rest x fudge x the world's harmonics at the camera's probe), texel 6 unstretched.
- **Light Through Foliage** (Experimental, 0): Bend's screen-space shadows let that share of the sun through what grass
  and leaves shadow (foliage_light.hpp: the depth copied with foliage negative, the passes' light-caster versions).
- **Ray-traced specular occlusion** (Experimental, off): the sky's reflection off where something stands over a surface
  (ssrresolve00).
- The ray-traced scene: cloth thin (sails, banners), the grass as grass. Fog shadows alone install the ray tracing.
- test/tw_shogun2_shaders: rt_sun against the three data run buffers with harmonics, sss_foliage_depth (WARP).

## v66 (2026-11-14): the helper's upscaler and frame generation, ray tracing rows (built only, not run in game)

- **Upscaler** (the DLSS addon's row, Experimental): the game's DLSS evaluation through renodx-tw-dlaa64.exe
  (upscaling.hpp): newer DLSS, **Ray Reconstruction** with the ray tracing, FSR or XeSS. The game's colour, depth and
  motion into the helper (upscale_inputs; the light as it is, a square root only with DLSS Square Root), its result into the game's DLSS
  output (upscale_output). Any frame the helper can't, the game's DLSS runs.
- **Frame generation** and **Reflex** (twattila/frame_generation.hpp, reflex.hpp; the helper presents, its HUD-less
  image after tonemap00 / 01), with either upscaler. Tales' in-process frame generation is gone from the DLSS addon.
- Ray tracing: rt_sun from lighting_VS_PS (the sun, its colour, the ambient cube: path tracing's sky), the Debug View
  after the tone mapper, a profile button; rows for AO rays, 32 / 64 / 128 torch lights, importance, steady, range,
  softness (RR), GI resolution (no Checkerboard), path bounces up to 2, leaf micromaps, GPU baking, fast leaves, NRD
  (with the helper's upscaler), SER, SHaRC, Rays a Pixel, log details, scene test.
- Bend's thickness, contrast, edge threshold and precision offset as rows (sss.hlsli; 0 the game's).
- **Ray-traced fog shadows** (Experimental, off): the battle fog's sun light (fog01) shaded along each ray by the
  helper's fog trace (twattila/rt_fog.hlsli, as Warhammer III); the sky's part of the fog as it was.
- **Upscaling Debug View**: the motion the helper's upscaler gets, over the picture (upscale_output).
- rt_sun: the paths' sun light in the game's units (sunlight00-03's x 1.90384671e-005; read with Path-Traced AO only).
  test/tw_shogun2_shaders checks rt_sun with the data run's lighting buffers, upscale_inputs with a DLSS capture and
  the Debug View on WARP.
- The helper starts only with a ray tracing row on at launch, Upscaler not the game's DLSS, or frame generation on.

## v65: wrong constants from the decompiler (built only, not run in game)

Checked against the game's own shaders (data\shaders.pack: bytecode and source):

- **Battle fog** (fog00, fog01): the bottom plane read the top one, so the ramp was off: full density up to a hard ceiling. Now
  it fades as in the game: thinner, no ceiling, on maps with height fog. Recheck Battle Fog in Recommended, it was set on the
  thicker fog.
- **Flags** (flagvelocity00): the previous position's wave used this frame's time, so flag waves had no motion vectors.
- **UI figures** (uifigure00, uifigure01): the same fog plane; uifigure01's dissolve and untextured flags read the unlit flag.
- **Campaign water** (campaignwater00, 01): the north edge's black border compared with the map's x limit.

## v64: batch 5 (untested in game; the helper GPU-tested)

- renodx-tw-dlaa64.exe **helper22** (in the zip; bridge v11, needs this addon): **ReSTIR GI v2** (compared with
  Embark Studios' kajiya, MIT / Apache 2.0, not copied): fireflies clamped, history only on a surface facing the same
  way, and every third frame the reused light is checked again: a light switched on or off shows within 3 frames
  (was about 20). **Partitioned TLAS** fixed (its update operations stalled the GPU after BLAS compaction) and on
  again.
- **Light Through Leaves** (off by default, with Ray-Traced Sun Shadows): leaves let a quarter of the sun through
  each, only where the rays are the shadow (past the game's own shadow maps).
- With Ray-traced point light shadows on, the point lights' light also reaches what the Light Bounce / Path
  Tracing meets off screen.

## v63: ray-traced reflections and point light shadows (untested in game; the helper GPU-tested)

- **Ray-traced reflections** (DLSS addon v56; needs the game's screen-space reflections on): in the reflections'
  resolve (ssrresolve00) the rays' light replaces the march's hit and the share of rays that met something its
  confidence; while they run, what only the march reads is left out too: the march (ssrray00), its blurs (ssrfilter00 /
  01), its HiZ (ssrhiz00 and its levels) and the scene's and hit buffer's mip chains. The helper's G-buffer
  guides come from the sun draw's G-buffer (rt_guides.cs: diffuse = colour x (1 - metallic) x 0.96, specular = 0.04
  toward the colour with metallic, the normal's spherical angles, roughness 1 - gloss); the resolve's lit scene is kept
  for the next frame's reflections and paths.
- **Ray-traced point light shadows**: the point lights the last frame drew (pointlight00 / 01), the 32 nearest and
  brightest, go to the helper with the frame's trace: a ray from each pixel within a light's reach toward it (it ends
  2 cm before the light); pointlight00 / 01 darken where it is blocked
  (twattila/rt_local_lights.hlsli, bridge v9).
- Path tracing also bounces the reflections' rays. Fix: path-traced rays that met what last frame saw took black light
  (no scene colour was kept).
- **Ray-traced AO at a quarter rate** (one pixel of each 2 x 2 traced a frame, in turn). Less CPU work a frame (static
  meshes the scene holds only marked drawn). helper21 (in the zip): the last zip's helper19 stalled each request (its
  partitioned TLAS, now off); ReSTIR GI for Path Tracing (about a quarter of the noise).

## v62: ray tracing (Experimental, untested in game; the helper GPU-tested)

- Settings in the DLSS addon's overlay ("Ray Tracing"; ReShade.ini [Shogun 2 DLSS] RayTraced* / PathTracing*), read
  here; restart after turning on the first effect. Needs an RTX GPU and the Total War helper (renodx-tw-dlaa64.exe,
  D3D12\D3D12Core.dll) next to the addons (ray_tracing.hpp, twattila/rt_core.hpp).
- The scene: every G-buffer draw of the main view (rt0-2, the add-on's RGBA16F copies of the game's 10- and 8-bit targets, and the depth) streamed out through the game's own
  vertex shaders (leaves alpha-tested against their diffuse alpha, units every frame), the camera from camera_VS_PS's
  uploads.
- At the frame's first sun light draw: the sun and the trace. Ray-traced sun shadows and ambient occlusion reach
  sunlight00-03 at t40 / t41 (shaders/rt_sun.hlsli): the darker of each and the game's shadow mask / AO.
- Ray-traced Global Illumination: the Light Bounce's (GT-VBGI's) trace through rays, path traced when on.


### F1 helper lifetime repair (2026-11-09, GPT-6 Astra)

AddonUninit now shuts down the shared helper bridge after unregistering its users. The watcher exits before module unload; child process and IPC ownership are released. Shutdown drains outstanding GPU fence generations, with ordered CPU fence recovery only after confirmed helper exit. Failed launches clean up partial ownership and existing IPC sessions are not overwritten.

Offline checks: x86/x64 production-header tests cover process/thread cleanup, failure injection, 20 reloads with stable handle counts, and three interleaved D3D11/D3D12 WARP fence generations under normal completion and forced shutdown. No game was launched. Manually check helper-enabled unload/reload and device recreation, then repeat the reported battle. The original battle freeze is not proven fixed; unexpected mid-run helper failures remain audit F7.

### Parity round (2026-11-14; built only, not run in game)

Shogun 2 against Attila's page row by row (parity table: tools/shogun2/pkg_1114/parity_1114.md: HAVE 43, DO NOW 23 of
which 8 done, NEEDS A TRACE 5, WON'T GET 13; the Path Tracing torch rows belong to another round and can be carried: PT GI
and torch shadows are here). What changed (all Experimental rows off; DLSS addon overlay, HDR addon reads ReShade.ini):

- Frame generation's HDR output follows the DLSS addon's HelperFrameGeneration (it read FrameGeneration, a key the
  overlay never writes) [1fabfb67].
- **Softer water reflections** (RayTracedWaterSoft): rt_water_plane's roughness 0.06 on the water, as Attila's; in RT/PT
  [3ffcf029].
- **Smooth banner shadows** (RayTracedSheetsUnselfed, in RT/PT), **Grass shadow range** (RayTracedGrassShadowRange, 0 m
  everywhere), **AO under Ray Reconstruction** (RayTracedAoReblur, shown with the helper upscaler and RR) [6a6ffdd2].
- **SSS hard shadow samples, fade-out samples, ignore edge pixels, sample along the ray, mirror screen edges** (SSSHardSamples,
  SSSFadeSamples, SSSIgnoreEdges, SSSAlongRay, SSSMirrorEdges): Bend's own parameters in sss.hlsli, Game's at 0 [b1121a30].
- **Shadow casters out of view** now takes far tree cards (30C453EE, with Far tree shadows: turned to the shadow camera per
  corner, their own atlas view), soldiers and horses (A22FA941: two bones from the animation map; 1.18M corners a battle
  frame in the four cascades: last night's 38.8M / 140M counted the instances twice) and rigidambientmapmesh_mtb
  (7B067623, naval) [6ba1b4e8]. The row is on in RT/PT, so RT/PT now carries them.

Test lines:
1. Battle, RT/PT: soldiers' and horses' shadows from behind the camera reach into view; turn the camera: no unit shadow
   pops at the screen edge. Frame time with Shadow casters out of view on and off.
2. Far tree shadows + Shadow casters out of view: far tree cards behind the camera cast; their shadows match the cards in
   view.
3. Naval battle, RT/PT: ship parts' shadows from out of view (7B067623); none misplaced.
4. Softer water reflections: river and lake reflections a little softer, no shimmer.
5. Smooth banner shadows: no blocky triangles on banners and sails; their shadows on the ground stay.
6. Grass shadow range 50 m: no grass shadows past it, frame time over fields.
7. AO under Ray Reconstruction REBLUR against Light History.
8. SSS rows at Game's: contact shadows as before; Hard samples 32, Fade-out 64, Along the ray, Mirror edges: what changes.
9. Frame generation on: HDR output right (paper white, UI) with the helper's frame generation.

Not done (what, why, smallest step):
- Smoke shadows and their rows: rt_scene's InstallSmokeShadows can't be included by Shogun's host; a game-side install of
  rt_core's smoke capture for 3D0BC5F1 / 40744308 (drawn in every trace).
- Naval sails, sail symbols and ropes out of view (4E3EE717, F7EDF855, A42F9EDE): world_matrix sails and camera-facing ropes
  need their own capture versions; rt_capture_cascade_sail tested against the csos.
- Other in-view-only casters (63E273F4, F6CBD06E, 124C85A5, EDCD8445, 1E0425DE, 18C15273): never drawn in the 12 traces
  (level B); a trace with very high trees, grass shadows, a siege with burning buildings, low unit detail.
- Torch and fire light in fog: fog01's replacement takes the sun alone; the local lights' term as Attila's fog.
- SSS softness, softer away from the caster, coloured, light through banners, debug view; SSS torch shadows (needs a night
  trace): Attila's SSS pipeline, one row at a time in sss.hlsli.
- AO temporal smoothing, edge fix, denoiser; water clarity and caustics; sky / fog smoothing and debanding; modded auto
  exposure (8233E11F is ours); indicator brightness; particle edges and smoothing; sharpening; gamma correction: each an
  Experimental port into Shogun's own replacement, WARP 0 apart at off.
- Engine rows: 9 of Attila's 45 names exist (rope distance, cloud cull, shadow split blend, shadow camera depth offset),
  read through a lea form the tweak reader doesn't parse; that reader first.
- Scale census: the 3 BUG (B) particles are fine below 100% (their uv takes the target's size, their NDC only feeds view
  depth); 10 unclear left (sun00, volumetric particle, particle light, TAA, indicator): WARP 33% against 100%.
- Settings matrix offline (GI, paths, RR, 50%, FG, Reset mid-battle): the harness's all_modes with Shogun's settings.

Page dump (tools/tw/page_dump/dump_s2.cpp, dump_s2d.cpp, dump_build_s2.py: both addons): before -> after only the nine new
rows (RayTracedWaterSoft, RayTracedSheetsUnselfed, RayTracedGrassShadowRange, RayTracedAoReblur, the five SSS rows), no
default or preset value changed. Against Attila (games_compare.py, "RT/PT (page-presets)"): after RT/PT only the per-game
rows differ, as before the round (AntiAliasingRayReconstruction, RayTracedAmbientOcclusion, RayTracedLightBounce,
SwapChainEncoding, hue_clip, peak_white_nits).

Checks: both addons build (x64); test/tw_shogun2_shaders PASS (WARP, the game's csos: far cards, units, 7B067623 added to
parts 10-11); test/tw_screen_space_shadows case 8 PASS (x86, the SSS rows at Game's 0 pixels apart); static_checks 0
findings. No shared code changed.

### Parity round 2 (2026-11-14; built only, not run in game)

The first round's DO NOW items, on atn-mods f37059a2 (table: tools/shogun2/pkg_1114/parity_1114.md, now HAVE 43, DO NOW 21 of
which 13 done, NEEDS A TRACE 6, WON'T GET 14). Experimental rows off, in Reset, not in RT/PT:

- **Shadow casters out of view** also takes ships' sails and sail symbols (A42F9EDE / F7EDF855: world_matrix, the diffuse
  mask) and ropes (4E3EE717) [0dbe2a0d].
- **Water clarity** and **Water caustics** (DLSS addon Graphics, Attila's keys): rivers and lakes in battles (waterplane00);
  Attila's caustics worked out per pixel [65225afd].
- **Modded Auto Exposure** (Extra (Experimental), Attila's key): the sun or a fire on a metering cross darkens the picture
  less; autoexposure00 caps each sample at the luminance NVIDIA's tone mapper (Donut) would show as white in this picture.
- **Unit/Building Indicator Brightness** (Extra (Experimental), some_indicators): indicator00-02 replaced, x the row in HDR
  [64bf817f].
- **Torch and fire light in fog** (DLSS addon, under Ray-traced fog shadows, RayTracedLightGlow): fog01 adds the lights'
  light along each ray at its sun colour's scale [1bab10a5].
- The campaign map's terrain overlay below 100%: its map positions used an NDC over the whole target (33% trace), now over
  the render part; at 100% the game's bits [54af5340]. The scale census's other 12 rows are settled by their bytes (OK or
  already render-scaled; TAA never runs below 100%).

Test lines:
1. Naval battle, Shadow casters out of view on: sails' and ropes' shadows from behind the camera; none misplaced.
2. Battle by a river, Water clarity 4 then Water caustics 1: clearer river, rippling light on the bed; no seams at the tiles.
3. Modded Auto Exposure on: pan across the sun and a burning building; the picture darkens less, highlights as bright.
4. Unit/Building Indicator Brightness 0.5 at night: rings and arcs dimmer; 1 as before.
5. Night battle with torches, fog shadows, point light shadows and Torch and fire light in fog 1: glow around torches in the
   fog, not too bright.
6. Campaign at 50% render scale: the map's region overlay sits on the map as at 100%.

Not done (what, why, smallest step):
- SSS Softness, Softer away from the caster, Coloured, Light through banners, Debug view: Attila's own SSS pipeline; Shogun's
  Bend runs inside the game's sss01 into its mask, so each is a new pass. Step: Debug view (keep sss01's u0, show it at
  tonemap01), then Softness as a depth-aware blur after sss01.
- Smoke shadows: no shared split needed (InstallSmokeShadows only fills rt_core's smoke statics); the work is a quad geometry
  shader for Shogun's particle vertex shader BEA3F2D4 (six indices an instance) tested against its cso.
- Particle edges and smoothing (WH2's particle_smoothing on vfxoverlay00), Sharpening (a CAS pass after the DLSS evaluate),
  AO temporal and denoise (ao_pass's temporal on Shogun's AO): each a new pass of its own.
- The 9 engine names: reached through a lea form the tweak reader doesn't parse; list their cross-references first.
- Sky smoothing and debanding: needs a screenshot of banding first (Shogun's sky cube is 1024 x 1024, read once).
- Gamma correction: won't get (the in-game Gamma already reaches every mode).

Page dump (page_s2_after2.txt): against the first round only the six new rows (RayTracedLightGlow, WaterClarity,
WaterCaustics, auto_exposure_highlight_protection, auto_exposure_highlight_headroom_stops, some_indicators). Against Attila
after RT/PT the first round's per-game rows plus RayTracedLightGlow and WaterCaustics (1 in Attila's RT/PT, left out here
untested).

Checks: both addons build (x64); test/tw_shogun2_shaders PASS with new parts 14 (auto exposure against the game's cso), 15
(the three indicators bit for bit), 16 (campaign overlay 33% against 100%), water rows in 8-9 and the naval casters in 11;
static_checks 0 findings. No shared code changed.

### Parity round 3 (2026-11-14; built only, not run in game)

- Shared step (built only, not run in game): Torch and fire light / shadows from path tracing and Faster smoke shadow build in the DLSS overlay (Experimental, off), read by the HDR add-on.

On atn-mods 16126f41, with ATN's rule for the round (every setting, not only the highest: a pass or quality level his
settings don't draw is still ported where its bytes prove it). Table: tools/shogun2/pkg_1114/parity_1114.md, now HAVE 45
(3 also DO NOW done), DO NOW 22 of which 17 done, NEEDS A TRACE 3, WON'T GET 14, not mine 1.

- **RT/PT as Attila's**: Torch and fire light in fog 1, Water caustics 1 (and Water clarity 1) in RAYS_PRESET; the rows stay
  Experimental and off by default. games_compare against Attila after RT/PT: only the per-game rows [d8c055e5].
- **Ray-traced smoke shadows** + **Smoke shadow quality** (Experimental, off; Attila's keys, RT/PT 1 / Ultra as Attila's):
  rt_core's particle capture with a quad geometry shader for the particles' vertex shader BEA3F2D4 (a quad an instance: one
  record from its first triangle), the lit draws those with 3D0BC5F1 [06e73078]. Its hook is now removed on Uninstall, and
  the screen splats (F3018626 with BE1EFFF5: clip space, no world position) are out of its list [993d6a0a].
- **Ray-Traced Water Reflections, Water clarity, Water caustics at every water quality**: the sea's low and medium (ocean02
  5487502A, ocean03 E73D4A5E) and the rivers' and lakes' low (waterplane01 892D56F9, drawn in the low trace) replaced as
  their high siblings; the caustics code shared by both water planes (shaders/water.hlsli) [48b168e7].
- **Shadow casters out of view** for what the data run never drew: burning buildings (124C85A5, placed as AC25DAB8),
  wind-swayed meshes (EDCD8445), soldiers drawn without the animation map (1E0425DE), grass with the in-game grass shadows
  on (F6CBD06E, masked) [2a7c2c95], and the other far tree cards (rigidtreebillboard_3k 63E273F4) [a9cc5307].
- **Engine values** (DLSS addon, Graphics, Experimental, Attila's keys): Plant Wind Sway, Rope Distance, Shadow Cascade Blend,
  Campaign Sun Camera Depth, Campaign Cloud Distance, each x the game's; a reader for Shogun's tweak form
  (twshogun2completeedition_dlss/tweak_objects.hpp: the value at object + 0xb8) [c8f33535].

Test lines:
1. RT/PT, then a night battle with torches in fog: Torch and fire light in fog on; the glow not too bright.
2. RT/PT, battle with burning buildings, Ray-traced smoke shadows on: the smoke dims the sun's light on the ground under it;
   no dark squares, no flicker; Smoke shadow quality Low / Maximum changes holes in thick smoke.
3. In-game water quality Low, then Medium: a sea battle and a river battle with Ray-traced water reflections on: the
   reflections as at High; Water clarity 4 / Water caustics 1 on the river as at High.
4. Shadow casters out of view on, a siege with burning buildings behind the camera: their shadows stay when the camera turns.
5. In-game grass shadows on, Shadow casters out of view on: grass shadows from behind the camera, no blocky squares.
6. In-game tree detail at its other setting (the 3k far cards): far tree shadows from behind the camera, not misplaced.
7. Engine values: Rope Distance 4 in a naval battle (ropes drawn farther), Plant Wind Sway 2 (grass and trees bend more),
   Shadow Cascade Blend 2 (softer seams between shadow distances), Campaign Cloud Distance 2 on the campaign map.

Not done (what, why, smallest step):
- SSS Softness and Softer away from the caster: Shogun's Bend writes the sun's mask inside the game's sss00 / sss01 with the
  cascades in it, so a blur after it would soften the cascades too, and Softer away needs Bend's hit distance (extended
  FindHit) out of that pass: bigger than the item. Step: a second UAV from sss.hlsli with Bend's occlusion alone (and its
  penumbra), then Attila's sss_soft on it before the cascades multiply in. Coloured, banner light and debug view after it.
- Particle edges and smoothing: WH2's particle_smoothing pass on the particle target that vfxoverlay00 (3C9BC2F9) reads,
  before it composites (a command_action on 3C9BC2F9, Experimental off).
- Sharpening: a CAS compute on a copy of the game's DLSS evaluate output (game_dlss.hpp's evaluate hook) or the helper's,
  Extra Sharpness as Attila's, off.
- AO temporal / denoise: Attila's ao_pass.hpp temporal on Shogun's AO output (ssao01 98BB1159's result, WH2's
  line_sweep_ao.hpp has no temporal path), off.
- Terrain out of view (18C15273): won't get: its pixel shader 5D425E22 writes z / w into a colour target, no cascade draw (the
  traces' shadow passes draw no terrain tile).
- TAA (86DEC3DF / B8BF0C82) below 100%: won't get: the render scale runs only with the game's DLSS, which the game runs in
  place of TAA (traces debug2: TAA jitters, DLSS not), so TAA never runs below 100%.

Page dump (page_s2_r3e.txt, against page_s2_after2.txt): new rows RayTracedSmokeShadows, RayTracedSmokeQuality,
GraphicsPlantSway, GraphicsRopeDistance, GraphicsShadowCascadeBlend, GraphicsCampaignSunCameraDepth, GraphicsCampaignClouds
and the engine values' status line (Advanced). Against Attila after RT/PT: only AntiAliasingRayReconstruction,
RayTracedAmbientOcclusion, RayTracedLightBounce, SwapChainEncoding, hue_clip and peak_white_nits (per game).

Checks: both addons build (x64); test/tw_shogun2_shaders PASS with part 17 (the quad shader), parts 8-9 for all six water
shaders, parts 10-11 for the five new casters; test/tw_shogun2_tweaks PASS (new: the reader on the game's DLL, read only,
against capstone's list). No shared code changed.

### Parity round 4 (2026-11-14; built only, not run in game)

On atn-mods b435a0e6, the parity round 2 brief (ledger tools/tw/parity/shogun2.tsv). Every new row Experimental and off.

- **GT-VBAO Temporal Smoothing, Temporal Edge Fix, Denoiser** (DLSS addon, Ambient Occlusion; Attila's keys ssao_temporal,
  ssao_edge_fix, ssao_denoise): twattila/ao_filter.hpp on the AO the sun light draws read (their t_ssao two slots below the
  G-buffer slot, the depth three above, camera_VS_PS copied into Attila's layout), as Warhammer II's; its noise moves each frame
  only with Temporal Smoothing on (ssao_frame 0: the noise as before). No shared code changed. (Replaced on 2026-12-23 by
  RTXPT's order: the collect draws with GTAO's 4 x 4 tile of 6 turns into the add-on's own target, ao_filter's denoise is the 4 x 4
  filter on it, its resolve the history and the upsample; the 5 x 5 mean and Temporal Edge Fix are gone. test/tw_shogun2_ao.)
- **Rarer objects in the rays** (DLSS addon, Ray Tracing; Attila's RayTracedUntracedCasters, 0 in Reset and RT/PT as
  Attila's): with the game's Tessellation on, rigid objects (rigidcommon vs30_displacement 5074655A) and the near terrain
  (terraintile vs30_infield_silouette_sm5 C24D8705) were left out of the rays (3-control-point patches); now their patches go
  in as the triangles they are (rt_core's patch_triangles, as Attila's 9AEE504E), without the rigid displacement (within
  20 m of the camera) and the near terrain's rounding of rough patches. The terrain's only where the vertex stage's b0 is the domain shader's
  camera (its vertex shader reads no constants). WARP part 18: 64 far patches each the game's VS + HS + DS corners bit for
  bit (CONTROLS: near rigid patches tessellate and move, rough terrain tessellates).
- **SSS softness, SSS debug view** (DLSS addon, screen-space shadows; Attila's ScreenSpaceShadowsSoftness Off / 1-3 px and
  ScreenSpaceShadowsDebugView Off / Shadows / Shadows + Screen Edge): Shogun's own Bend pass (sss00 / sss01, Remastered CE's)
  writes the sun's mask with the cascades in it. With either row on it gets screen_space_shadows.hpp's texture at u1:
  shaders/sss.hlsli's ReadShadowMap keeps the cascades (and the Screen Edge share) there and gives Bend 1, so the mask holds
  Bend's shadows alone; at the first sun light draw sss_soft_mask puts back the darker of the cascades and Bend's shadows,
  averaged over Softness on the same surface (Attila's sss_soft disc). The tone mappers show the mask's copy with the Debug
  View. Both off: nothing bound, the cascades as before. WARP part 19 (sss_soft_mask).
- **SSS softer away from the caster** (DLSS addon, screen-space shadows; Attila's ScreenSpaceShadowsDistanceSoftness, the
  sun's size in degrees): on the SSS split above, the pass's extended version (sss_distance / sss_distance_cascades: Bend's
  extended march with FindHit, as Light Through Foliage's light-caster versions are swapped in) writes each shadowed pixel's
  penumbra (Attila's sss_bend WriteExtended) and sss_soft_mask searches the penumbras that reach a pixel on its surface
  (Attila's sss_soft). WARP part 19: no penumbras the min bit for bit, 16 px penumbras smooth, never across a depth step.

Test lines:
1. Control, any battle at 100%: Temporal Smoothing, Denoiser, Rarer objects in the rays, SSS softness,
   SSS softer away from the caster, SSS debug view all Off: as the last build. Send ReShade.log.
2. Battle, in-game SSAO on, Ambient Occlusion GT-VBAO: Temporal Smoothing On (noise settles, no smearing while panning),
   then Denoiser On (smoother, no thin halos round units); ReShade.log has "[Shogun 2] AO filter: applied". Both are on by
   default since 2026-12-23.
3. Same battle at Render Scale 50%, Temporal Smoothing and Denoiser On: the AO in place (not shifted or stretched).
4. Battle with the in-game Tessellation on, RT/PT, Rarer objects in the rays On against Off (paused): tessellated rocks,
   walls and the near ground cast ray-traced shadows, no stray triangles; Log details: no "left out ... topology 35" lines.
   Decides whether RT/PT turns it on.
5. Battle, in-game SSS on: SSS debug view Shadows (black shadows on white, the whole screen), then Shadows + Screen Edge
   (red toward the screen's edge away from the sun); again at Render Scale 50%. Send a screenshot of each.
6. Same battle paused: SSS softness 3 px against Off: contact shadows' edges softer along the ground, no shadow bleeding
   onto units or walls in front, far shadow-map shadows unchanged; with Light through foliage 0.5 grass shadows stay lighter.
   Decides keeping the row and its default.
7. Same, SSS softer away from the caster 1.0 against 0: shadows sharp where soldiers' feet and walls meet the ground,
   softer toward their ends; no flicker while the camera moves. Decides its default (Attila's 0).

Not done (what, why, smallest step):
- SSS Light Through Banners, Coloured Shadows: need the banners' own depth for the extended pass's ThinDepth / ThinCasters;
  step: replay the cloth G-buffer draws (BDFF60D4) into a depth as Attila's InstallThin does (inside Attila's own SSS
  module, twattila/screen_space_shadows.hpp: an opt-in there or a Shogun copy), then their colour as Attila's WriteExtended.
- Full-Resolution Particle Edges, Smooth Half-Size Particles: need a trace of the reduced particle composite (a battle with
  burning buildings, Particle Resolution Half: vfxoverlay00 3C9BC2F9 with input_view_scale under 1; all 20 traced composites
  had 1).
- Sharpening, Extra Sharpness: won't get (Attila's TAA / SMAA T2x / CMAA2 rows; Shogun's AA is the game's and the helper's).
- Two Shadow Cascades Under Rays: not built (Attila's needs the rays' shadows alone, Shogun's default since 2026-12-22). Skip the Game's Shadow Map Work: the CPU round's (needs a WH3 data run).

Checks: both addons build (x64); test/tw_shogun2_shaders PASS x86 and amd64 with parts 18 (tessellated patches against the
game's VS + HS + DS) and 19 (sss_soft_mask); test/tw_shogun2_tweaks PASS; static_checks, scan_register clean. Page dump against
r2_shogun2_0: only ssao_temporal, ssao_edge_fix, ssao_denoise, RayTracedUntracedCasters, ScreenSpaceShadowsSoftness,
ScreenSpaceShadowsDistanceSoftness, ScreenSpaceShadowsDebugView. No shared file changed. The SSS split and Softer Away's
extended pass (sss.hlsli's ReadShadowMap / WriteExtended) are built, not run: only sss_soft_mask is WARP-tested.

### Parity round 5 (2026-11-14; built only, not run in game)

On atn-mods 898cf924, the parity round 3 brief (ledger tools/tw/parity/shogun2.tsv): round 4's two open lines.

- **Light through banners, Coloured shadows** (DLSS addon, screen-space shadows; Attila's ScreenSpaceShadowsBannerLight /
  ScreenSpaceShadowsColoured, Experimental, off, in no preset): the banners' cloth G-buffer draws (cloth vs30_main BDFF60D4 with
  ps30_main_gbuffer 0FBCC65A: 7-11 draws in the battle traces, before sss00, into the scene's depth) are drawn again into the
  banners' own depth (Attila's InstallThin, as screen_space_shadows.hpp's OnBannerDraw: sss_thin, less-equal, not written, depth
  bias -4), and the pass's extended version (sss_distance*, as Softer away swaps it in) takes those pixels as thin casters that
  keep the row's share of the sun. With Coloured shadows the pass also writes the banner's colour filter (Attila's sss_bend
  WriteExtended, from the G-buffer colour: the cloth draws' target 1, which is sss00's t1 and the sun draws' t8 in the traces,
  linear as the sun draws read it), bound at t50 for the sun light draws that read the pass's mask where the rays bound none
  (rt_sun.hlsli RtSunColour, as the rays' Coloured Shadows). A Shogun copy of Attila's replay: Shogun 2 doesn't use Attila's SSS
  module. Both rows off: nothing replayed or bound, the game's pass.

Test lines:
1. Control, any battle with the in-game SSS on: Light through banners 0, Coloured shadows Off: as the last build.
2. A battle with banners in the sun, SSS on, rays off, paused: Light through banners 0.35 against 0: the banners'
   screen-space shadows on the ground lighter, soldiers' and walls' as dark. Decides keeping the row and its default.
3. Same, Coloured shadows On: the light through a red banner reddish, no coloured patches where no banner's shadow is.
4. Same at Render Scale 50%, then with RT/PT (the rays' own banner colour wins where they trace the sun): no shift, no seams.

Checks: both addons build (x64); test/tw_shogun2_shaders part 20 PASS x86 and amd64 (the replay after the game's cloth draw,
its VS and G-buffer PS csos: 880 of 880 banner pixels matched, 0 of 626 a nearer cloth covers, 0 of 514 in the alpha-tested
hole; clothvelocity00 the game's depth bit for bit; CONTROL less without the bias: 0 matched); test/tw_screen_space_shadows case
9 PASS x86 and amd64 (sss_distance / _cascades on a red banner: occlusion 0.323 against 0.465 solid, filter 0 0.875 0.875, the
cascades' version the same; rows off the game's sss01 to the bit; CONTROLS: the banners' depth unbound 0.465, the filter's
target unbound 0); static_checks, scan_register clean. Page dump against p3_start: only ScreenSpaceShadowsBannerLight and
ScreenSpaceShadowsColoured. No shared file changed. The C++ replay and the t50 binding are built, not run (the replay's states
and the passes are WARP-tested, not the module).

## The DLSS add-on (its README until 2026-11-15, when it became part of this add-on)

The game's "DLSS" is DLAA only. empire.retail.x64.dll links NVIDIA's NGX SDK 3.10.4 (and FSR3, XeSS): the feature
is created with the display size as input and output (`PerfQualityValue` 5 = DLAA; +0x1abc6f0: Width / Height /
OutWidth / OutHeight from the object at +0x3457890, +0x10 / +0x14) and evaluated with the display size as render
subrect (pass +0x1ad1580, SDK helper NGX_D3D11_EVALUATE_DLSS_EXT +0x1abd950; MV scale -1 / 1). The engine has no
render resolution of its own (gfx_aa 5 / 6 / 7 = FSR / DLSS / XeSS as anti-aliasing; FSR3's render resolution helper
is never called). RE helpers: `tools\shogun2\sx.py`.

Plan (ATN, 2026-10-14: both):
1. Shared base (v1): hooks on the game's DLSS creation and evaluation (`game_dlss.hpp`, patterns), overlay status,
   one-frame trace (`frame_trace.hpp`: draws, dispatches, copies, DLSS evaluate; shogun2_frame_trace.txt).
2. Lower game resolution, 4K output: DLSS created with the display's size as output, the tonemap and UI composite
   drawn again at that size.
3. Render scale inside the display-size targets: the 3D passes' viewports scaled, DLSS's render subrect and jitter to
   match.

### v1 test

In-game Anti-aliasing: DLSS. The overlay tab "Shogun 2 DLSS" shows what the game created and passes each frame; press
"Trace one frame" in a battle and send shogun2_frame_trace.txt and ReShade.log.

### v1 result (debug1), v2

The hooks work (3840x2160 -> 3840x2160). The game passes jitter 0 to DLSS (camera +0x28 +0x394 / +0x398 x the
size x 0.5 / -0.5, +0x1ad1745). Frame order: shadows (4096), G-buffer (rt0-2 RGBA16F, the HDR add-on's upgrade, + D24S8 at 3840x2160),
lighting / screen-space compute (some at 1920x1080), fog, transparents, depth of field (compute), DLSS, bloom
(1920 / 960), auto exposure, tonemap + flares + vignette, UI into its own target (and unit cards at 237x237), UI
resolve: everything before DLSS is the 3D image, everything after it stays at the display size. The shaders already
tell screen size, viewport (size, origin) and render target size apart (camera.hlsl, the 3K engine's).
v2: the trace adds the camera constants (screen, viewport, origin, render target, jitter, previous jitter) per run of
draws and per dispatch.

### v2 result (debug2), v3: camera jitter for the game's DLSS

Traces with DLSS, TAA High and TAA: TAA jitters the camera (g_camera_jitter about 0.0002 in clip space), DLSS not
(0 everywhere, and 0 passed to DLSS). Camera constants: screen = viewport = render target = 3840x2160 in every pass.
The jitter (+0x199c4d0: 16-point table, 2 x offset / size, current +0x394, previous +0x39c of the camera) runs from the
frame setup only while a TAA object is active (+0x1a9100c: +0xdf8 / +0xe08 / +0xe18 with +0x60 and +0x18 set).
v3: while the game's DLSS ran since the last present, that condition's first test becomes a jump to the jitter (5
bytes, restored with any other anti-aliasing and on unload); overlay "Camera jitter" (ReShade.ini [Shogun 2 DLSS]
Jitter, on) and a debug "Jitter sign" (the jitter DLSS is told, X / Y flipped).

### v3 result, v4: render scale (experimental)

ATN: jitter on is clearly better, the game's sign is right. The game's 16-point jitter is enough for DLAA (NVIDIA:
8 x scale^-2 phases), not below it.
v4, overlay "Render scale (experimental)": 100% (DLAA) / 77% / 66.7% / 58% / 50% / 33.3% (ReShade.ini RenderScale).
- game_dlss.hpp: the game's feature handle (holder from the DLSS pass's "cmp [rip + holder], 0", +0x1ad159d) cleared on
  a change, so the pass creates it again: input = round(display x scale), output the display, PerfQualityValue
  immediate (CreateFeature +0x1aa) to the matching mode; evaluated with that render subrect and the jitter x scale (the
  game turns clip-space jitter into pixels with the display size). The jitter function (+0x199c4d0) is replaced while
  the scale is below 1 and DLSS runs: Halton (2, 3) in render pixels, max(16, ceil(8 / scale^2)) phases.
- render_scale.hpp: from present to the DLSS evaluation, viewports and scissors at the display size (or half) at 0, 0
  become the render size; camera constants mapped for writing (constant buffers of 704-1024 bytes, screen_size and
  g_viewport_dimensions both the display size) get g_viewport_dimensions = the render size before the unmap. Compute
  dispatches unchanged. Overlay: viewports scaled and camera constants patched in the last frame.
Known: an old feature is left at each scale change (NGX release not hooked).

### v4 result (debug3), v5

The render scale works: DLSS reports 1280x720 -> 3840x2160 at 33%, 25 viewports and 9 camera constants scaled per frame.
77% failed: DLSS refuses UltraQuality (the game tried to create it every frame); v5 uses Quality from 65% up.
The depth of field (3x too blurry at 33%), its auto focus and the tonemap's distortion lookup are fixed in the HDR
addon (twshogun2 v5, README "Render scale").

### v6: custom render scale

Render scale "Custom": 1-100% (ReShade.ini RenderScaleCustom), applied when the slider is let go (each new scale
recreates the game's DLSS; the old feature is left). DLSS mode: the same ratios (Quality from 65%, Ultra Performance
below 45%); below 33% DLSS may refuse it. The effects that broke at lower scales (river copy in the sky, extra
shadows, AO, fire light, auto exposure) are fixed in the HDR addon (twshogun2 v6).

### v6 result (debug5), v7: motion vectors, texture LOD bias

ATN: every scale below 100% (even 99%) flickers on grass; DLAA does not; textures look lower. The jitter is not it:
the game's own (+0x199c4d0) is the same formula as the addon's Halton (current from frame, previous from frame - 1,
2 x offset / size), its eval jitter reads the camera (+0x1ad174a: width x camera +0x394 x 0.5, height x +0x398 x
-0.5), and the motion vectors are viewport-aware (camera.hlsl convert_cs_velocity_to_pixel: g_viewport_dimensions;
debug5: every scaled pass sees the patched camera). The game creates DLSS with flags 1 (IsHDR; 0x41 with its auto
exposure flag, +0x1abc833 / +0x1abc84b): no MVLowRes, so below the display size DLSS read the motion vectors as
display-sized (wrong place and length). v7 sets MVLowRes while scaled (FLAGS_IMMEDIATES). Texture LOD bias (as Ryse):
Off / Matched / Sharper (default, NVIDIA's) / Sharpest, on the game's anisotropic samplers in the 3D span.
Draw distance, shadow and reflection ranges: no geometry shader reads the screen or viewport size (LOD is the CPU's);
the lower look was texture levels (bias) and the motion vectors. debug5 presets: Low / Medium / High / Very High at
33% run no unfixed path (old AO and summed-area-table DOF never run; Medium adds the low CoC pass, as the high one).

### v7 result, v8: the jitter in the inverse matrices

ATN: the motion vector fix works. Shadows at 33% (SSR / SSS off, debug6) are blurrier than with DLAA, with acne on
grazing rock. The shadow lookup does not depend on the resolution; the vertex shaders add no jitter (it is in the
projection). If the game's inverse matrices leave it out, every world position rebuilt from the depth (shadow mask,
lights, fog) sits at the unjittered pixel centre: no subpixel detail for DLSS and, at 33%, 3x the clip error (acne).
v8 checked each scaled camera upload (inv_projection x projection == the jitter's translation -> fold it in). debug7
log: "kept" (identity: the game's inverses already have the jitter). Removed in v9; the softer shadows / rock stripes at
33% have another cause (the game's pass reads the next pixel: sss02, HDR add-on v10).

### v10: texture LOD bias only in the main view

ATN (debug9 / debug10): shadows thinner and with more holes below 100%, with screen-space shadows on and off. The
texture LOD bias re-bound every anisotropic sampler in the 3D span, the shadow map passes too: the trees' alpha-tested
leaves were cut with much sharper mips (-2.6 at 33%, Sharper) into the shadow maps. Now only while the main view's
viewport is bound (render_scale::MainView: the last bound viewport is the display size, scaled).

### v11: DLSS presets, graphics options here

- DLSS preset (E, K, M default, L, as rysesonofrome_dlss; ReShade.ini Preset): the game's create sets every mode's
  DLSS.Hint.Render.Preset.* to 0 through NVSDK_NGX_Parameter_SetUI (+0x207fcc0, the call at create +0xc5); that
  setter is hooked and those hints get the chosen preset. A change recreates the feature (as a new scale).
- Graphics options (ATN: as Ryse / Expeditions / Tales): SSR resolution moved here (ReShade.ini SSRResolution); its
  shaders are the HDR addon's, which reads the value every frame.

### v12: Simple / Advanced, grass distance, LOD bias fix, leaf tests

- Overlay as rysesonofrome_dlss (ATN): Settings mode Simple (render scale, DLSS preset, texture LOD bias, then the
  Graphics sliders) / Advanced (ReShade.ini SettingsMode: camera jitter, jitter sign, particle mask, status, trace).
  Graphics options are sliders over named choices, as Ryse's game settings.
- Texture LOD bias (ATN, v11: shadows right, but many textures blurrier whatever the bias): the trace (debug10) has
  the shadow maps (1022 draws) right before the G-buffer, and the game skips PSSetSamplers when a slot already holds
  the sampler, so many materials kept the shadow pass's unbiased one. The game's pixel shader samplers are tracked per
  slot (immediate context) and bound again, as clones or as the game's, whenever the main view starts or ends
  (texture_lod_bias::OnBindViewports, registered after render_scale's).
- Grass distance (ATN: grass popping, LOD steps): the grass is a "Scrub Node" (constructor +0x1b06e00:
  grass_lod_distance = 450 at node +0xd0, an int; +0xd4 100.0). Its update (+0x1b15f20) draws the grass cells within
  that distance (box and squared distance) and the grass shader setup (+0x1b48f51) gives rigidgrass
  inv_lod_distance = 1 / it, which shrinks (vertex height) and thins (dissolve) the blades linearly from the camera
  toward it. grass_distance.hpp hooks the update and scales the value (Game, 1.5x, 2x, 3x, 4x; ReShade.ini
  GrassDistance). No separate grass mesh LOD was found: the near changes are that shrink / thinning, which this makes
  slower. (The engine's force_lod / enable_force_lod tweaks are terrain cells, debug_terrain_culling_v2.)
- Leaves and flowers flickering with jitter (debug10: MVs and dissolve looked right): two leaf-specific suspects.
  1. The game's DLSS pass (+0x1ad1580) gives DLSS FSR's reactive mask (render targets +0xe8, the same resource FSR
     gets as reactive at +0x1ad1a73) as pInIsParticleMask. It is the G-buffer's SV_Target4: rigidgrass writes its
     vertex alpha there, rigidleaf_v3 / rigidbranch_v3 declare it and never write it (undefined). Advanced: "DLSS
     particle mask" off passes none (ReShade.ini ParticleMask).
  2. Leaves write their own motion vectors (TAA_VELOCITY_PIXEL: motion_vectors.hlsl skips them) into SV_Target3; the
     trace only listed 3 render targets, so whether that target is bound was not seen. The trace now lists all 8, every
     render target clear and the masks DLSS gets.
- engine.hpp: the engine module and pattern search, shared by game_dlss.hpp and grass_distance.hpp.

### v13

ATN (debug11): grass distance fixes a lot of the grass pop-in; the particle mask off changes nothing (leaves: see the HDR
addon's v16). Grass distance up to 32x (14400 m: the squared distance still fits the game's int). The trace shows the
G-buffer's rt3 (motion vectors, cleared each frame) and rt4 (reactive mask, R8) bound for the leaves.

### v14: wind motion vectors, terrain detail

ATN (HDR v16 / DLSS v13): one flowering bush still flickers with jitter (paused; SSS on / off and maxed shadows the
same). debug9's pair: only the petals' edges change between frames, their insides do not: wrong motion, not shading.
- The leaves' motion vectors (rigidleaf_v3 vs30_main, DXBC: cb0[35].xxyy, so both times are used; the decompile
  hides it) move each vertex with the wind at time_in_sec and again at prev_time_in_sec / g_prev_wind_direction. The
  camera upload (+0x1a92700) takes them from the scene (+0xcb8 / +0xcbc), whose time update (+0x1a968e0, virtual
  slot 0x890) sets previous = time, time = new: the previous time is that of the last update, not of the last frame.
  Untested theory: paused the update stops, the swaying flowers keep one step of wind motion, and DLSS moves their
  edges every frame (stable without jitter: the same image every frame).
- render_scale.hpp (now at any scale, its map / unmap also while not scaling): the main camera's prev_time_in_sec is
  the last frame's main camera time_in_sec. Advanced: "Wind motion fix" (ReShade.ini WindMotion, on). The trace adds
  time / prev to the camera line.
- Terrain detail (experimental, ATN): the terrain cells' LOD grid (+0x1b4f697) adds the engine's debug tweak force_lod
  to each cell's base when enable_force_lod is set (read at +0x1b4f998): "Finest everywhere" sets them to 1 / 0
  (terrain_detail.hpp, ReShade.ini TerrainDetail). No tree or plant model LOD distance has been found yet
  (force_render_lod is a debug filter, variant_force_lod the units).

### v15: model detail distance; wind motion fix removed

ATN (debug12): the Wind motion fix changes nothing (removed; the trace showed time = prev while paused). Grass
distance 32x, yet grass and flowers still pop in and "get more" nearing them (white flower pixels in the distance).
- Every grass instance within the grass distance is placed (the update's cell body +0x1b0b7e0: squared distance, the
  terrain's grass map, then submitted); no thinning there.
- The clumps are rigid models with levels of detail in the file: battleterrain\vegetation\climate\default\grass\
  grass_hi / med / low.rigid_model_v2 (RMV2 v2): 3 levels, 25 / 50 / 100 m (index data 744 / 312 / 48 bytes). The
  loader (+0x1b375ca) stores each level's distance squared at LOD +0x70; SelectLod (+0x1b26470: the camera distance
  squared plus its zoom term, d2 + (fov - 70 deg) x d2 x rigid_fov_scale, against the levels') and its fade
  (+0x1b265b0) pick and blend them for rigid models, called from the rigid / scrub node code (+0x1b0fdfb ..
  +0x1b139ba).
- model_detail.hpp hooks both and divides the distance squared by scale^2 (Model detail distance: Game, 1.5x .. 16x;
  ReShade.ini ModelDetail). Rocks, props and buildings get it too. Buildings' small props at lower Building quality
  are hidden at prop_hide_distance (+0x1b4e960; not at the highest quality).
- Not found yet: trees (tree_mesh, TREE_LOD_LIST, billboards).
- warscape_rigid_lod_range_tables (db, by level count: 4 levels 200 / 400 / 750 m, 5 levels + 1500 m) and per-model
  warscape_rigid_lod_tables only cover battle buildings.

### v16: render sizes at the display's exact aspect; DLSS input capture

- ATN: custom scales flicker (99%), the presets do not. The game's motion vectors pass (motion_vectors.hlsl get_ws_pos)
  takes its aspect from g_viewport_dimensions (x x w): with each length rounded on its own (99%: 3802 x 2138, 1.77830
  against 1.77778) static pixels got up to about 0.6 px of motion toward the screen edges. Render sizes are now a
  whole number of the display's aspect units (width and height over their gcd: 16 x 9 at 3840 x 2160; RenderSize), so
  the aspect is exact: 33.3% / 50% / 66.7% unchanged, 58% 2224 x 1251, 77% 2960 x 1665, 99% 3808 x 2142. DLSS's
  jitter is converted with render / display instead of the scale.
- debug14 (Ultra Performance, paused): the flowering bush and the green bush (rigidleaf_v3, 0x09117812) and the tree
  trunks (rigidbranch_v3, 0x29EB778A) differ between two frames (correlation 0.91-0.98), stones and grass do not
  (0.999); no coherent shift. The tree shaders' motion vectors are the grass's code (their compiled vertex shaders use
  time_in_sec for both frames: no wind motion; the engine sets g_prev_wind_direction = g_wind_direction, +0x1b73ed6).
  Advanced "Capture DLSS inputs" saves what the next 4 evaluations get (color, motion vectors, depth: the render
  subrect, raw texels; shogun2_dlss_capture_*), and the trace writes the camera constants whenever they change (the
  buffer, a hash, the projection's jitter terms) to see whether the trees draw with their own.

### v17: the trees' motion vectors found; particle resolution; SSR ray steps, shadow samples

- debug15 capture (Ultra Performance, paused, tools\shogun2\capture_decode.py): about 10% of the pixels had motion
  vectors over 0.5 px (up to 1000 px), all on trees (the bushes, branches, trunks), the same in all 4 frames; grass and
  ground 0. The trace's camera constants were the same for every G-buffer draw (one hash). The game's tree shaders
  read their previous position with the wrong w: fixed in the HDR addon (v20). The particle mask test is removed (the
  game's mask is passed again).
- Particle resolution (particle_resolution.hpp, ReShade.ini ParticleResolution): ATN, below 100%: smoke around the
  camera at a burning house flickered, then sat on the screen in the wrong place until zooming out. The engine's VFX
  dynamic resolution (effects_overlay's input_view_scale) shrinks the particle passes' viewports while particles cover
  much of the screen; those viewports are neither the display size nor half of it, so the render scale kept them
  display-sized (particles about 3x too large, stretched from the corner). Its tweak vfx_enable_dynres (+0x1b2cbda,
  then scale 1) is off below 100%, and at 100% with "Full".
- SSR ray steps (SSRSteps: 100 x 1 / 2 / 4) and Shadow samples (SSSSamples: 120 / 240): written for the HDR addon.
- engine::RipTarget shared (terrain detail, particle resolution, the DLSS pass and preset hooks).

### v18: the particles' reduced resolution scaled; SSR to 16x, SSS to 960

ATN: Particle resolution Full (v17's smoke fix below 100%) costs 80 -> 30 fps in thick smoke, with no visible gain.
The VFX dynamic resolution is driven by GPU time (the effects view, vtable slot 22 +0x1b2cbd0: GPU timestamps, budget
33% of the frame, s from 0.3 to 1 in 0.01 steps per frame; its rect x s, truncated). Its viewports, scissors and camera
g_viewport_dimensions (int(display x s), the display's aspect) are now scaled to the same fraction of the render size
(render_scale.hpp ScaledParticleSize; unrounded viewports, as the effects overlay reads them back at s x the pixel).
Particle resolution is the game's by default at every scale again; Full turns vfx_enable_dynres off.
SSR ray steps up to 16x (1600), Shadow samples up to 8x (960).

### v19: particle resolution minimum

ATN: below 100% smoke is now in place but blurry. The VFX dynamic resolution's scale s steps down to a minimum of 0.3
(of the particles' full size, the render size) while the particles take more than 33% of the frame. That minimum is a
variable only that code reads (+0x2e7b744, found from its read at +0x1b2cd43): "Particle resolution minimum" (ReShade.ini
ParticleMinimum, replacing ParticleResolution) sets it to a share of the display (30% = the game's lowest at 100%, up to
100%), divided by the render scale and capped at 1 (s never goes above 1, the render size). Game: 0.3 as before.

### v20: particle resolution minimum by the render scale

ATN: v19's slider did not seem to do anything, and should follow the render scale itself. Its minimum is now 0.3 /
render scale (at most 1): the particles never get below the game's lowest share of the display (30%), at any scale. The
slider and ReShade.ini ParticleMinimum are gone. Advanced shows the particles' lowest scale last frame (of the render
size, from their viewports): 100% while the game keeps them full (no GPU-time pressure), so a raised minimum changes
nothing then.

### v21: shadow samples to 3840, SSR ray steps to 64x

Shadow samples: Game (120), 2x-32x (3840); SSR ray steps: Game (100), 2x-64x (6400). Both are the HDR addon's (v25).

### v22: graphics presets; SSR ray steps removed

Graphics: "Recommended (ATN's settings)" (SSR resolution Full, Shadow samples 4x, Terrain detail Finest everywhere, the
rest default) and "Reset" (all graphics options to their defaults). SSR ray steps removed (ATN: no visible or
performance change; ReShade.ini SSRSteps is no longer read).

### v23: shadow stability, shorter tooltips

Graphics: "Shadow stability (SSS)" (Game, Steadier (softer), Steadiest (softer, thinner); ReShade.ini SSSStability, read
by the HDR addon v27; in both presets at Game). Tooltips shortened.

### v24: jitter for the HDR addon, shadow softness

- dlss_jitter.hpp: each evaluation's jitter (InJitterOffset, render pixels; 0 while the game's DLSS does not run)
  shared with the HDR addon (cross_addon Shared), which un-jitters the heat haze's distortion texture (HDR v28).
- Graphics: "Shadow softness" (Game, Soft, Softer; ReShade.ini ShadowSoftness, HDR addon v28), in both presets at Game.

### v25: shadow map resolution and stability

- Shadow map resolution: the sun's cascades are 4096 x 4096 (x 4 splits) at the highest Shadows setting, x the engine
  tweak shadow_resolution_multiplier (ShadowMapView.cpp, read at +0x1a77c27 when the game creates the shadow map,
  +0x1a77b90: start-up or its Shadows option changed). Game / 2x / 3x / 4x (16384, D3D11's largest; R32: 4 GB).
  shadow_resolution.hpp sets it at device creation and when changed.
- Shadow map stability (HDR addon v31, ReShade.ini ShadowMapStability): normal offset for the cascades, SSS on or off.
- ATN asked for SSS-off shadow improvements: both work with SSS on too (its pass combines the cascades).

### v26: shadow softness removed, Recommended shadow stabilities

- Shadow softness removed (ATN: not needed with the others).
- Recommended (ATN's settings): Shadow stability (SSS) and Shadow map stability at Steadier.

### v27: particle resolution option, preset K

- Particle resolution (Graphics, ReShade.ini ParticleResolution): On (default, as v20: the particles' minimum follows
  the render scale) / Off (the game's 30% of the render size). Recommended (ATN's settings): Off.
- DLSS preset K by default (ATN: steadier at DLAA).
- Frame trace: the camera's time - prev time at full precision (debug18 banner).

### v28: particle resolution Off by default

- ATN: Particle resolution Off (the game's own scaling) by default and in Reset, as in Recommended.

### v29: less CPU

- The frame trace's draw, dispatch, clear and copy events are registered only for the traced frame (before: every draw
  went through them).
- The debug view's counts (viewports, camera constants, particle scale) are kept only while ReShade's overlay shows them.
- Texture LOD bias: the game's pixel shader samplers are recorded only while a bias can apply (render scale below 100%
  with the bias on), starting from the immediate context's current samplers; at 100% its sampler and viewport events
  return before any lock.
- Render scale: a buffer unmap takes the lock only while a camera buffer is mapped (before: every unmap).

### v30: SSR ray steps back

- SSR ray steps (ReShade.ini SSRSteps: Game (100), 2x-64x (6400); the HDR addon's ssrray00) back in Graphics after SSR
  resolution, Game in both presets (ATN: the reflections are on the sea in sea battles; v22 had tested on land).

### v31: SSR ray steps removed again

ATN: no visible or performance change in sea battles either (ReShade.ini SSRSteps no longer read).

### v32

- ATN's Ko-fi button after the graphics settings (the end of the Simple view).

### v33: Complete Edition names, Nexus

- The folder and addon are now twshogun2completeedition_dlss (renodx-twshogun2completeedition_dlss.addon64): delete
  the old renodx-twshogun2_dlss.addon64. ReShade.ini [Shogun 2 DLSS] is kept.
- A NexusMods button next to ATN's Ko-fi.

### v34: coloured headings, Nexus label

- Overlay headings (ATN): DLSS lavender (IM_COL32(0xB3, 0x9D, 0xDB)), Graphics pink (as the HDR addons' Graphics),
  About green.
- "NexusMods (For RenoDX + DLSS)".

### v35: Ambient Occlusion

- Overlay "Ambient Occlusion (Experimental, needs in-game SSAO)": Game's / Visibility Bitmask, Strength 1, Radius 1,
  Thickness 0.15 (ReShade.ini AmbientOcclusion*; the HDR addon reads them).

### v36: reset buttons, AO slider

- Every Graphics and Ambient Occlusion slider (and the custom render scale) has the HDR addons' reset button (gray at
  the default).
- Ambient occlusion: a slider (Game's / Visibility Bitmask) instead of a drop-down; Radius up to 10x.

### v37: unit distances

- Unit detail / animation / variety distances (unit_detail.hpp): UnitDistances (+0x3a33a0) fills the battle units'
  distances squared (shared pose, no variant, imposter, large imposter, feathered shared pose, facial animation); its
  result x the sliders squared, live.
- Shadow map resolution labels as numbers: 4096 (Game's) / 8192 / 12288 / 16384 (ATN).

### v38: shadow map resolution fixed

- ATN: every size above 4096 made the game quit, then start at 1920 x 1080 without DLSS. The game's video memory
  budget is ~1.8 GB on a 5090 (the "Max" it shows; most likely a ~30 GB budget wrapped at 32 bits), and with a bigger shadow map its
  render targets and textures did not fit it: TEXTURE_MANAGER::create_resource quits ("Insufficient video memory to
  run game, terminating"), and its next start takes the GPU database's defaults (boot.pack: RTX 5090 = Ultra at
  1920 x 1080). shadow_resolution.hpp now also sets the engine's force_total_video_memory (bytes, 32-bit; read
  +0x19da5d4) to 4 GB while the shadow map is bigger (0, the detected one, at 4096).
- 16384 removed: D3D11 cannot create its 4 GB texture array (E_OUTOFMEMORY on a 5090; 12288's 2.3 GB works).
- Check: Shadow map resolution 8192, restart, a battle at 4K with DLSS: no quit, the resolution and DLSS stay.

### v39: no forced video memory

- ATN: the game shows the 5090's 32 GB normally; the 1.8 GB appeared only after 16384. So 16384 alone failed (its
  texture array cannot be created) and its reset (1080p, TAA) stayed for the other sizes. v38's
  force_total_video_memory (4 GB) would have lowered the game's budget: removed. 16384 stays removed.
- Check: in-game 4K and DLSS set again, Shadow map resolution 8192 then 12288, each after a restart.

### v40: shadow map resolution 14336

- ATN: 8192 / 12288 work. The highest Shadows setting's size is written into the code as a constant (mov eax, size for
  both of its 4096 x multiplier reads, +0x1a77c27; the multiplier no longer used): 4096 (Game's) / 8192 / 12288 /
  14336. D3D11 on a 5090 makes the 4-cascade array up to 14336 in every depth format (16256 with 32-bit depth only,
  16383 / 16384 fail). Lower Shadows settings keep the game's sizes. The game's code is put back at unload.

### v41: shadow map back to 12288, AO Quality

- ATN: 14336 made the game start at 1080p again: removed (4096 / 8192 / 12288, still written as a constant).
- Ambient Occlusion Quality (Normal / High / Ultra) in the overlay, saved as AmbientOcclusionQuality for the HDR
  addon.

### v42: Light Bounce, AO Directions

- Overlay: Ambient Occlusion Directions (2 / 4 / 8) and a Light Bounce (Experimental) section (Strength, Radius,
  Resolution, Quality, Directions), saved to ReShade.ini for the HDR addon (v49).

### v43: AO and Light Bounce presets

- Overlay (ATN, as Attila): Ambient Occlusion and Light Bounce presets (Recommended, Recommended (heavier but looks
  better) with 4 AO directions, Reset), Attila's tooltips, Light Bounce Temporal Smoothing / Eighth / 16 directions,
  both titles light blue, two empty lines before them.

### v44: AO presets Thickness 0.11

- AO presets (ATN): Thickness 0.11 in both Recommended presets; a yellow line above them: "Prefer darker shading behind
  trees and objects? Pick a preset, then raise Thickness (e.g. 0.20)."

### v45: DLSS settings lavender

- As Ryse's DLSS overlay (ATN): the DLSS section's settings are drawn in its lavender, not only its heading.

### v50: ship, sail, rope and water motion vectors

ATN: does everything have motion vectors? The game writes its own velocity (G-buffer rt3, R16G16_FLOAT pixels:
gbuffer.hlsl calc_motion_vector) only for units, cloth, grass, leaves, branches, imposters and wind-blended rigid models
(TAA_VELOCITY_PIXEL); everything else gets the camera's from the depth (motion_vectors.hlsl), and water drawn after
that pass (waterplane, ocean: debug18's trace) keeps the motion of what is under it. The HDR upgrades (RGBA8 / RGB10A2
-> RGBA16F) never touch that float target.
- `object_velocity.hpp` uses Attila's object motion (`twattila/object_motion.hpp`, moved out of its anti-aliasing):
  ships, siege engines and other rigid models (rigidstandard 0x41913E64, rigidvertexwind 0x0798A33F: instance rows,
  matched with last frame's by a placement table; only the ones seen moving are drawn again), sails, sail symbols and
  ropes (0xD5EA871E, 0xB6498207, 0xAAEF741B: vertices the CPU moves, last frame's captured), the ocean and the water
  plane (0xC1BE6CEE, 0xC883761A: the camera's motion at their own depth). Their motion constants are copied on the GPU
  from the draw's camera (view_projection, prev_view_projection, prev_time_in_sec, viewport, both jitters).
- Before the game's DLSS runs, `velocity_merge.cs` writes that motion in the game's convention where it is the final
  surface (depth within 4e-6) into a copy of the game's motion vectors, which DLSS gets instead.
- Paused: nothing moves (placements, captured vertices and times stay), so no motion (the paused-trees issue was the
  game's own cloth / tree shaders, fixed in the HDR addon).
- Advanced > Debug: "Ship and water motion vectors" (ReShade.ini ObjectMotion, on).
- Tests (tools\tw\attila_motion): compare_test (rigid models, ocean: the motion shaders' clip positions = the game's),
  deformed_test (sails, sail symbols, ropes: any vertex layout now), velocity_test (camera copies + motion + merge =
  the game's calc_motion_vector, within half-float precision). Not tested in a sea battle.

### v51: PCSS setting, smaller motion target

- The object motion's target half the size (R32G32: the motion as two halves and the depth).
- Shadows: "Sun shadow softness (PCSS, experimental)" (0-5 degrees, 0 the game's; ReShade.ini SunShadowSoftness): the
  HDR addon's (v60) contact-hardening sun shadows.

### v52: Frame generation (Experimental), shared render-size and LOD bias code (untested in game)

- NVIDIA's DLSS Frame Generation + Reflex through Streamline, Tales of Arise's (talesofarise_dlss/frame_generation.hpp,
  ported from Phantom FX by Bustanity, MIT: PHANTOM_FX_LICENSE.txt), now shared: the game's swap chain is replaced by a
  stand-in whose back buffer is copied into a D3D12 swap chain Streamline presents (DXGI's CreateSwapChain and
  CreateSwapChainForHwnd hooked behind ReShade), DLSS's depth and motion copied each frame, the camera given per game.
  Setup as Tales': copy `sl.interposer.dll`, `sl.common.dll`, `sl.dlss_g.dll`, `sl.reflex.dll`, `sl.pcl.dll` and
  `nvngx_dlssg.dll` (Streamline SDK 2.14.16, `bin\x64`) next to the addon, tick **Frame generation (Experimental,
  restart)** and restart the game; modes 2x-6x, Dynamic, Off (Reflex only), Reflex Boost. RTX 40 or newer, hardware
  GPU scheduling, HDR10 or SDR output (no scRGB). The stand-in path is GPU-tested with fg_test (CreateSwapChain and, FG_HWND=1,
  CreateSwapChainForHwnd); untested in this game.
- Camera: the main view's camera_VS_PS as the game uploads it (render_scale.hpp's map / unmap hook keeps it in the 3D
  span: screen and viewport the display's), its matrices for row vectors (HLSL column-major registers transposed),
  the projection's jitter terms zeroed, last frame's view x projection for clip-to-previous-clip, near / far from
  camera_near_far, reversed depth detected from the projection; DLSS's depth, motion (with the game's MV scale: Inputs
  motion_scale) and jitter from the game's DLSS evaluation. HUD-less image after tonemap00 / 01 (the HDR addon's).
- The render size's aspect rounding (whole display-aspect units) and the texture LOD bias moved to twattila
  (frame_history.hpp AspectSize, texture_lod_bias.hpp with SetMainView) so the Total War games' DLSS uses them too;
  unchanged here.

### v53: Remastered CE, shared camera code

- Remastered CE runs a patched copy of the engine as RemasteredCE\CE.dll: the addon looked only for
  empire.retail.x64.dll (no hooks there: no DLSS changes, no detail distances). Now either; all 12 byte patterns are
  found unchanged in Remastered CE 0.1.20's patched engine (checked offline against its 99 patches). ReShade and the
  addons go into the RemasteredCE folder.
- Frame generation's camera from twattila/fg_camera.hpp (shared with Warhammer III); unchanged.

### v54: frame generation's frame rate limit, resize fix

- **Frame rate limit** (frame generation settings, 0-240 fps; ReShade.ini FrameGenerationFrameLimit): NVIDIA Reflex's
  cap for the rendered frames (frame generation multiplies them). A cap the game always reaches keeps the frame rate
  steady: less VRR flicker on OLED displays (ATN's Ryse flicker with frame generation: PresentMon at 2x showed even
  pacing, 11.6 ms between display changes with 0.66 ms deviation, so the flicker comes from the base rate's swings and
  hitches, which the cap smooths).
- Frame generation stays off for two presents after a resize: off and on in the same frame raced Present inside
  Streamline (its "repeated slDLSSGSetOptions" warning at every resize; the screen could keep showing old frames after
  the startup fullscreen switch).
- Debug: ReShade.ini FrameGenerationReflexSleep=0 skips Reflex's sleep after each present (its markers stay).


### v55: ray tracing settings

- "Ray Tracing (Experimental)" section: sun shadows (softness), ambient occlusion (range), Global Illumination through
  rays (rays, range) and path tracing (bounces), written to ReShade.ini for the HDR addon (v62), which traces them.

### v56: more ray tracing settings

- Ray-traced point light shadows, ray-traced reflections (samples 1-8), AO at a quarter rate; path tracing with the
  Global Illumination or the reflections (HDR addon v63).

### v57: Light through leaves

- Ray tracing: **Light through leaves** (with ray-traced sun shadows, HDR addon v64): leaves let a quarter of the
  sun through each where the rays are the shadow.

### v58 (2026-11-14): the helper's upscaler and frame generation (built only, not run in game)

- DLSS: **Upscaler (Experimental)**: the game's DLSS, or DLSS / FSR / XeSS in renodx-tw-dlaa64.exe through the HDR
  addon v66 (hdr_link.hpp: the evaluation handed over; the game's DLSS whenever it can't). **Ray Reconstruction** with
  the helper's DLSS (Attila's AntiAliasingRayReconstruction).
- **Frame generation (Experimental)**: off, 2x-6x, Dynamic, its method, HUD recomposition, preset, debug view;
  **NVIDIA Reflex**; Frame rate limit (FrameGenerationFrameLimit kept). The helper presents (the HDR addon's
  twattila/frame_generation.hpp) in place of Tales' frame generation (its FrameGeneration, FrameGenerationMultiplier
  and ReflexBoost keys no longer read).
- Texture LOD bias on all textures (Experimental, below 100%).
- Ray Tracing: the rows the HDR addon v66 reads (Attila's keys), extras shown with an effect on; Record Ray Tracing
  Profile through hdr_link.hpp. Graphics (Advanced): Bend's SSS thickness, contrast, edge threshold, precision offset.
- Ray Tracing presets: **RT/PT** (ATN's, Attila's: every effect, path tracing, the Global Illumination on, Ray
  Reconstruction F with the helper's DLSS), **No RT/PT (Recommended)** (every effect off, sliders kept), **Reset**.
- **Ray-traced fog shadows (Experimental)** (RayTracedFogShadows) and **Upscaling debug view** (UpscalingDebugView,
  with the helper's upscaler).

### v59 (2026-11-14): rows for the HDR addon v67 (built only, not run in game)

- Ray Tracing: **Path-traced AO (Experimental)** (RayTracedPathAmbient, under Path tracing), **Ray-traced specular
  occlusion (Experimental)** (RayTracedSpecularOcclusion); both in No RT/PT and Reset, not in RT/PT.
- Graphics (Advanced): **Light through foliage (Experimental)** (SSSFoliageLight, 0-1).

### v60 (2026-11-14): rows for the HDR addon v68 (built only, not run in game)

- Ray Tracing: **Sprite soldier shadows (Experimental)** (RayTracedSpriteShadows) and **Far tree shadows
  (Experimental)** (RayTracedFarTreeShadows) under the sun shadows, **Ray-traced sea reflections (Experimental)**
  (RayTracedWaterReflections) under the reflections; all three off, in Reset, not in RT/PT.

### v61 (2026-11-14): rows for the HDR addon v69 (built only, not run in game)

- **Ray-traced water reflections (Experimental)** (RayTracedWaterReflections; was Ray-traced sea reflections): the
  sea, rivers and lakes, water quality High or Ultra.

### v62 (2026-11-14): rows for the HDR addon v70 (built only, not run in game)

- Ray Tracing: **Shadow casters out of view (Experimental)** (RayTracedUnitsOutOfView) under the sun shadows; off, in
  Reset, not in RT/PT; a restart applies it.

### v63 (2026-11-14): the row's tooltip for the HDR addon v71 (built only, not run in game)

- **Shadow casters out of view (Experimental)**: its tooltip names trees, sails, banners and far soldiers too (HDR addon v71); the
  same key, still off, in Reset, not in RT/PT.
- Under Path-traced AO: **own sky rays** (RayTracedPathSkyApart) and **steady bounce light** (RayTracedPathKeptCube), both
  Experimental, off, in Reset, not in RT/PT.

### v65 (2026-11-14): RT/PT as Attila's ("shogun2 v73 dlss addon" beside the unchanged HDR addon v72, installed 10:45 with renodx-tw-dlaa64.exe helper112, not run in game)

- **RT/PT now matches Attila's preset** (ATN 2026-11-14): this section's rows at their defaults first, then Attila's values:
  coloured, sprite soldier and far tree shadows, Path-traced AO with own sky rays and steady bounce light, reflection reuse
  Own ReSTIR, water reflections and steadier water reflections, specular occlusion and leaf micromaps on, Global
  Illumination strength 1; of this game's own rows shadow casters out of view on (as Warhammer III's), ray-traced AO kept
  on (the HDR addon turns it off itself while Path-traced AO runs; the campaign keeps it). No RT/PT and Reset as before.

### v64 (2026-11-14): reflection rows and coloured shadows for the HDR addon v72 (installed 07:50 with renodx-tw-dlaa64.exe helper112, not run in game)

- Under the reflections: **Reflection reuse (Experimental)** (RayTracedReflectionReuse: Off, From ReSTIR GI, Own ReSTIR) and,
  under the water reflections, **Steadier water reflections (Experimental)** (RayTracedWaterSteady). Both off, in Reset,
  not in RT/PT.
- Under Light through leaves: **Coloured shadows (Experimental)** (RayTracedColouredShadows), off, in Reset, not in RT/PT.


#### F4/F8 sampler ownership (2026-11-09, GPT-6 Astra)
Sampler slots now own original COM references and are scoped to each device. References replaced in slot callbacks are released after unlocking. Duplicate sampler-init notifications preserve existing owned clones; teardown restores originals and clears each device cache. Final-release callbacks no longer acquire slot locks, and nested addon-callback suppression is preserved. WARP tests pass x86/x64 for originals surviving game release, clone identity preservation, two-device isolation, tracking restoration, per-device cleanup and shutdown. All 14 shared consumers built. No game run.

#### Parity round (2026-11-14; built only, not run in game)

New Experimental rows, off: Softer water reflections (RayTracedWaterSoft), Smooth banner shadows (RayTracedSheetsUnselfed),
Grass shadow range (RayTracedGrassShadowRange), AO under Ray Reconstruction (RayTracedAoReblur), and under Graphics' SSS
rows SSS hard shadow samples, fade-out samples, ignore edge pixels, sample along the ray, mirror screen edges. Shadow casters
out of view's tooltip names soldiers, horses and far trees (they cast from out of view now). RT/PT and Reset take the new
ray-tracing keys as Attila's. Details, test lines and what's not done: the HDR addon's README, same heading.

#### Parity round 2 (2026-11-14; built only, not run in game)

New Experimental rows, off: Water clarity and Water caustics (Graphics, Attila's WaterClarity / WaterCaustics), Torch and
fire light in fog (RayTracedLightGlow, under Ray-traced fog shadows; in Reset, not in RT/PT). Shadow casters out of view also
takes ships' sails and ropes. Details and test lines: the HDR addon's README, same heading.

#### Parity round 3 (2026-11-14; built only, not run in game)

RT/PT as Attila's (Torch and fire light in fog 1, Water caustics 1, Smoke shadows on at Ultra; the rows stay Experimental and
off by default). New Experimental rows: Ray-traced smoke shadows and Smoke shadow quality (Ray Tracing), and five engine
values under Graphics (Plant Wind Sway, Rope Distance, Shadow Cascade Blend, Campaign Sun Camera Depth, Campaign Cloud
Distance; Attila's keys, x the game's, back to 1 with Reset) through tweak_objects.hpp, Shogun's own tweak reader (tested by
test/tw_shogun2_tweaks on the game's DLL). Details and test lines: the HDR addon's README, same heading.

#### Parity round 4 (2026-11-14; built only, not run in game)

New Experimental rows, off: Temporal Smoothing, Temporal Edge Fix and Denoiser for GT-VBAO (Ambient Occlusion, Attila's
keys, in no preset), Rarer objects in the rays (Ray Tracing, Attila's RayTracedUntracedCasters, 0 in Reset and RT/PT),
SSS softness, SSS softer away from the caster and SSS debug view (screen-space shadows, Attila's
ScreenSpaceShadowsSoftness / DistanceSoftness / DebugView, in no preset).
Details and test lines: the HDR addon's README, same heading.

#### Parity round 5 (2026-11-14; built only, not run in game)

New Experimental rows, off, in no preset: Light through banners and Coloured shadows (screen-space shadows, Attila's
ScreenSpaceShadowsBannerLight / ScreenSpaceShadowsColoured). Details and test lines: the HDR addon's README, same heading.
