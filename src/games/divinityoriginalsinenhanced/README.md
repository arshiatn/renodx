# Divinity: Original Sin Enhanced Edition — RenoDX

HDR for the D3D11 game (`EoCApp.exe`, 64-bit). Build target `divinityoriginalsinenhanced` (amd64): rebuild the add-on
and every shader together, the shader-data layout (`shared.h`) is shared by all of them.

## Next release: notes draft

- Changed: at the first start RenoDX turns off ReShade's own add-ons **Generic Depth** and **Effect Runtime Sync**, once, from the
  next game start on. RenoDX uses neither, and Generic Depth costs a little speed. ReShade effects that need depth (MXAO, ray-traced
  GI) need Generic Depth: turn it on again on ReShade's Add-ons page and restart; it then stays on. (Not run in game.)

## Rendering modes

| Value | Menu name | What it does |
| --- | --- | --- |
| 0 | SDR (Native) | The game's own curve, grade and fade. |
| 1 | HDR (UC2 Extended / PsychoV30) | The earlier mode: UC2 Extended with Musa's PsychoV30 (`twattila/psycho_test30.hlsli`, one copy with Divinity 2 and Attila). |
| 2 | HDR (UC2 Extended / Pragmap) | The earlier mode with Pragmap's fire / candle boosts. |
| 3 | HDR (Extended) | Default and Reset. The game's curve extended past white, then the game's grade once after it (`GradeAfterCurve`: a colour past white graded at its brightest channel's 1 and scaled back; Smooth Grade Shoulder (Experimental, off): a smooth shoulder from 0.8 instead, up to 0.033 OkLab near white), Hue Clip Emulation 70. |
| 4 | HDR (PsychoV35) | Recommended. Musa's PsychoV35 on the game's mid gray, then the grade. |

With Output SDR every HDR mode fits the picture into the display's range instead of clipping bright parts: HDR (Extended)
is then the game's own curve (Hue Clip Emulation has nothing to do there).

## Presets

All four keep Peak, Paper White, UI, Settings Mode and Output (SDR also sets Output SDR).

- **Recommended**: HDR (PsychoV35) with less bloom.
- **Reset**: every image row at its default, HDR (Extended).
- **SDR (monitors without HDR)**: SDR (Native) and Output SDR (restart if it was HDR).
- **PsychoV30 (earlier Recommended)**: HDR (UC2 Extended / PsychoV30) with less bloom and the brazier / candle boosts.

## Rows

- General: Peak (follows your display's own peak until you move it, also when Windows HDR comes on later; hidden with
  Output SDR), Paper White, UI, Rendering Mode. Page 1 says to keep the game's Gamma Correction at 1: no shader of
  the game reads it (its value goes to a renderer method as 1 / value; the tone map encodes a fixed 1 / 2.2).
- Extended: Hue Clip Emulation. PsychoV30 / Pragmap rows only in their modes (Advanced).
- Extra: Bloom, VFX Brightness (Experimental, 1 the game's, HDR; restart after first moving it from 1: the effects'
  colour x the row, `vfx_brightness.hpp`: 244 unlit effect shaders patched as the game creates them, the slider minus 1
  at cb7.x on their draws, the add-on's fire and particle shaders by shared.h; the effects that read the scene's colour
  (refraction, heat haze, shields, water: 21) and those lit by the sun's shadows and SSAO (effect surfaces: 49) are
  left out), Ground Marker Brightness (1 the game's, HDR, the same restart; the 14 marker shaders, target / range / selection /
  perception, at cb7.y; the lists from the census by `test/tw_d1_vfx/vfx_hashes.py`), Vignette, Godrays. Game-Specific: UI, Player Light Intensity (lights with shadows: point and spot
  shadow passes), Local Light Intensity (lights without), Sun Shadow Softness (Experimental: the PCSS light size x
  the row, Ultra shadows), Smooth Grade Shoulder (Experimental, off; Extended and PsychoV35), Game's Screen-Space
  Reflections (Experimental, off, restart: writes the settings object's SSR byte at swap chain creation, see Engine
  facts; only in the exe those addresses were read from).
- Output (restart): Auto (default: HDR10 with Windows HDR on, else SDR), HDR10, scRGB, SDR. Decided again at every
  new swap chain (`twattila/output_encoding.hpp`).
- Tools (Advanced): Trace One Frame (`tw_frame_trace.txt`), Time Each Pass (One Frame) (`divinity_pass_timing.txt`).

The game makes a new swap chain 2-4 times a start and at each window-mode change: `twattila/device_loss.hpp` lets the
last flip chain go first (`release_flip_chains_before_recreate`) and handles a removed device. LightVolume's SMAA
passes and the scene's float targets are upgraded with view cloning and the hot swap.

## Graphics (Settings Mode)

Needs renodx-tw-dlaa64.exe and its DLLs next to the add-on (the full download); without them the page says so.

- Anti-Aliasing: the game's FXAA / SMAA, or the helper's DLSS (as DLAA), FSR or XeSS at 100% (`upscaling.hpp`). The
  game has no jitter and no motion vectors: the main view's PerView (b12, a perspective at the display's size) is
  jittered as the game uploads it (Halton 2 / 3 over 8 frames), the depth comes from gBuffer1's linear depth (kept at
  the sun pass 0xCCCB7253) and the camera's motion from that depth and both frames' cameras (`d1_upscale_inputs`). At
  the tone mapper's draw its Base goes through the upscaler and the result is written back into it
  (`d1_upscale_output`): fog of war, outlines and the UI stay the game's. Every upscaler and Ray
  Reconstruction get the scene's light as it is, NVIDIA's form before a tone mapper; DLSS Square Root (Experimental, off)
  gives presets L and M its square root instead: steadier blacks, a little less fine detail. Frame generation takes the
  back buffer before CombineUI as its HUD-less image; Reflex for the game's presents. The in-game anti-aliasing must be
  off. While an upscaler runs, the ground, walls and characters use sharper texture levels (Texture LOD Bias, Sharper by
  default: NVIDIA's -1 at DLAA; Off is the game's own). A camera that jumps (a portal, a character on the other side of
  the map) starts the upscaler's history again: no smear of the old view.
- Ray tracing (Experimental, restart after turning the first effect on; `ray_tracing.hpp`): a host of the Total War
  helper's rt_core. Every G-buffer draw goes into the scene every frame, where it stands now (alpha-tested materials
  with their cut-out). Walls that open around a hidden hero stay whole for the rays for now: the hero behind them stands in
  their shade (the game's shadow map has the same hole and lights the hero there). Heroes' clothes, hair and skin are
  solid for the rays for now, without their small holes. Only what the picture shows is in the scene: things beyond its
  edge cast no ray-traced shadow yet (the game's shadow map has them). The frame is traced at DownsampleDepth
  (0xEB741AE5: the G-buffer done, before SSAO and the shadow casters; else at the shadow filter or the sun pass).
  Ray-Traced Shadows replace the sun's shadow filter
  (CascadedPCSS / Unfiltered / VSM are left out; `d1_rt_shadow` writes the mask the sun pass and the forward materials
  read); Skip the Game's Shadow Maps (Experimental, off) leaves out every draw into the sun's shadow atlas while the
  frame was traced before them (R1 T1: 705 draws, 0.331 ms of GPU; the atlas's only reader in R1's traces is the filter
  the rays replace). Ray-Traced AO replaces the SSAO result: the sun pass reads it at full size, the forward materials
  through SSAO's half-size texture (`d1_rt_ambient`). With in-game Shadows or SSAO off both still work
  (`game_switches.hpp`): the sun pass gets the rays' own textures and a copy of its constants with the switches on for its
  draw; the surfaces drawn after it (water, glass, effects) then stay without them. In-game Shadows off is read from
  graphicSettings.lsx (the game writes it at Apply): with in-game Shadows on, a level whose sun casts no shadow keeps
  its look; with it off the rays give those levels one too (caves, mines, the tutorial, character creation). In-game
  SSAO the same, for a level without AO of its own. Skip the Game's SSAO (Experimental,
  off; after the page's last section until the page has a place for it) leaves DeferredSSAO and its two blurs out while
  the frame was traced before them (R1 T1: 0.086 ms of GPU; their result has no reader before the sun pass, which draws
  the rays' AO over all of it). Ray Reconstruction gets the G-buffer guides (`d1_rt_guides`, NVIDIA's form: the specular
  colour through EnvBRDFApprox2, its sky values). The RT/PT preset is Attila's. Global Illumination (Strength, off by
  default; the rays' One Bounce or the paths' ReSTIR GI, Experimental): before DeferredFog (0xEDA7F8A1) the scene, lit
  by the sun and every local light, is prepared, traced, resolved over frames (Expeditions' `rt_bounce_prepare` /
  `rt_bounce_resolve`; under Ray Reconstruction and NRD this frame alone, and at Full no filter of ours over it) and
  added to it times each pixel's diffuse colour (`d1_rt_bounce_apply`, gBuffer3 as the sun pass's ambient takes it).
  Path-Traced Ambient (Experimental, off, left out of RT/PT): the sun pass's sky and ground ambient (PerFrame b13)
  become the paths' sky (`d1_rt_sky`, the bridge's sun texels 3-8); once the paths have learned the game's light the sun
  pass draws with that ambient zeroed (a PerFrame copy at b13, the game's bound again after) and SSAO is skipped, its
  result open (1): the paths bring the sky's light and its shade. The forward surfaces (blood, ooze, fire, electrified)
  keep the game's ambient. The paths' sky is the helper's six-colour cube: exact facing the six axes, up to |sky -
  ground| / 8 off between them (R1: 0.094 of 0.81 in blue at 30 degrees above the horizon). Not yet: reflections.
- Sun shadows under NRD (SIGMA) take the helper's new default, NVIDIA Falcor's blue-noise masks, as in Attila; the older
  gradient samples: ReShade.ini `[Total War] SigmaSunNoise=1` (the helper's section name in every game).
- Ray-Traced Light Bounce Resolution Half / Quarter under DLSS Ray Reconstruction trace Full (2026-12-13; built only, not
  run in game), as NVIDIA's Ray Reconstruction guide asks (a sample in every pixel) and as Attila's: Full's cost. Without
  Ray Reconstruction nothing changes. Half / Quarter stay for a look compare: ReShade.ini
  `[Total War] LightBounceResolutionUnderRR=1` (read once at the start). To check in game (not done yet): with Half,
  **Time Each Pass (One Frame)** shows the ray-traced Light Bounce's targets at the render size with Ray Reconstruction
  on, at half of it with Ray Reconstruction off, and at half of it under Ray Reconstruction with the look key set.

Balanced ReSTIR Light Basic by default (2026-12-11; built only, not run in game): Balanced ReSTIR Light
(Experimental) is now Basic by default: Path Tracing's ReSTIR GI uses RTXDI's Basic bias correction. About 0.2 ms heavier.
A row saved at Off is cleared once; a saved Raytraced stays. Ray Tracing Denoiser is unchanged (NRD by default).

Ray-Traced AO at Half Resolution (NVIDIA) (2026-12-18; built only, not run in game): Ray-Traced AO Rate has a third
value, Half Resolution (NVIDIA): NVIDIA's ray-traced AO (RTXPT), one ray for every 2 x 2 pixels (here from the
depth's surface directions for now), cleaned over neighbours and frames; it needs the new helper (older helpers
run it as Quarter). AO under Ray Reconstruction is removed: under Ray Reconstruction the AO always keeps Light
History, as in NVIDIA's samples; a saved REBLUR is ignored. Ray-Traced AO Range defaults to NVIDIA's 50 m (was
6 m; a row saved at 6 m is cleared once; 6 m and less stay on the row) and goes up to NVIDIA's 200 m (was 10 m;
older helpers stop at 100 m). Path-Traced AO looks as far for what blocks its sky (at most the Light Bounce's
range).

## Tests (offline, on the graphics card)

- `test/tw_divinity1/run.ps1`: the tone map 0x30A1D40D against the game's bytes: SDR (Native) exact, Extended and
  PsychoV35 on the game's mid gray (control: mode 1's curve on a curve), Smooth Grade Shoulder on (slope, the stock
  below 0.8) with a hard-knee control, the row off bit-equal to the tone map before it (a6762afab^; control: the row on);
  Output SDR: Extended within 1 / 255 of the game's bytes, every HDR mode's grey rising up to the game's white 11.2.
  Pragmap's colours follow Paper White (control: the tone map before, the same picture at every Paper White).
  Output scRGB: SDR (Native) through the swap chain's shader within one step of the game's 8-bit target, Paper White its
  white; Extended and PsychoV35 the same light in scRGB as in HDR10, none past Peak.
  Part 7, the V35 fit: PsychoV35's Contrast / Shadows / Saturation / Highlight Contrast minimax-fitted to the game's
  SDR below white (grey 0.05 - 1 and 1 - 15 nits, OkLab chroma at equal lightness 1 - 30 nits) with R1's traced save
  constants (level A), PsychoV35's highlights kept within 15 % at 1000 / 203 (20 % at 2500 / 275). A fit within 5 %
  would ship as shared.h DIVINITY_V35_* (Reset and Recommended start from them); none reaches it, so they stay Musa's
  own (1). WARP: the best 1.29 / 1.42 / 0.76 / 0.81 misses by 20.6 % (10 % guard 28.9 %, 20 % guard 22.2 %); with
  Shadow Contrast (below mid gray only) as a fifth, seeded from the four's best, 1.27 / 1.44 / 0.78 / 0.81 / 1.15
  misses by 18.3 % (10 % guard 16.0 %, 20 % guard 17.1 %; grey 0.05 - 1 nits x0.82..x1.18 and chroma 1 - 30 nits x0.83); Musa's
  own misses by 148.4 % (grey x2.07..x2.48 at 0.05 - 1 nits, x1.13..x2.01 at 1 - 15 nits, chroma x0.86 at 1 - 30
  nits); the menu's Musa's own x3.28..x6.85 / x1.14..x2.96. Controls: Musa's own must miss by over 5 %, Extended is
  the game's grey (0.00 %).
- `test/tw_d1_rays/run.ps1`: the helper's inputs and the rays' replacements, the game's sun pass reading them: the motion
  and the rays' positions within 0.002 px, the colour's round trip, the guides against its own normal decode, the shadow
  mask and the AO (over the SSAO result, and at full size) giving its light, Path-Traced Ambient's sky texels against
  the pass's ambient facing each axis (1.2e-7), the pass from PerFrame without the ambient bit-equal to it from R1's
  zeroed, the bounce's apply against the pass's ambient (2.4e-7), under a denoiser its own texel at Full and the same
  spread as without one at Half; the scene's walls, trees, copies and moved things (`capture_tests.cpp`); the rays' sun and
  AO in its light with the in-game ones off (`switch_tests.cpp`); each with a control that must fail.
- `test/tw_d1_post/run.ps1`: 21 replaced passes Vanilla exact against the game's census bytes, each with a wrong copy
  that must fail; the light rows at 2 give twice the game's light. The PCSS sun shadows (0x8F114E47) also with R1 save
  T1's traced PerShadow / PerView (`pcss_r1_cb0.txt`, `pcss_r1_cb12.txt`; the cascades' projection, not in the trace,
  orthographic from their widths and far planes). Its output stays one value with them too: the harness's
  interpolants (not the game's view rays) put every pixel's receiver in front of the cascades, so the filter's branch
  is still not reached offline (the game's vertex shader and a traced GBuffer1 would be needed).
- `test/tw_d1_vfx/run.ps1`: VFX and Ground Marker Brightness's patch on each of the 258 effect / marker shaders' census
  bytes: the program the game's plus its row's brightness (D3DDisassemble), and on WARP the game's bits with cb7
  unbound, both rows at 1 and the other row alone at 2, rgb x 2 with its own row alone at 2; controls: a pixel drawn,
  the colour changed at 2.
- `test/tw_d1_swapchain`, `test/tw_device_loss`, `test/tw_output_encoding`: the window's chains, device loss, Output.
- `test/tw_psychov30_nan/run.ps1`: PsychoV30's NaN / infinity guards live against a copy without them.

The census (`tools/nontw/divinity1/census`, the game's shaders from its .pak files and exe) stays outside the repo.

## Engine facts (static reads of EoCApp.exe)

The Steam exe, 21,605,888 bytes, SHA-256 f7c759e7...33d88, ASLR on (addresses at its image base 0x140000000).

- Screen-space reflections: `SSREnabled` in graphicSettings.lsx does nothing. The key is built as a FixedString
  (0x1407989C2), but the lsx loader (0x1407E2D40...: MotionBlurEnabled into the settings object's byte 0x4C,
  SSAOEnabled 0x4D, ShadowsEnabled 0x4F) and the saver (0x1407E2141...: the same keys) skip it, so the lsx the game
  writes at exit should lose the line (a run keeping that lsx confirms it). The settings object (pointer at 0x1412E3E30, built at 0x1407E34C0 / 0x14085E96E: dword
  0x01000101 at 0x4C) keeps byte 0x4E, SSR, at 0. The renderer reads that byte at its start (0x1408225F8) and in its
  settings apply (0x140820990, vtable slot 0x141064570). On a change it creates SSR (0x140820040) or releases it
  (0x14081FEB0). So SSR can only be turned on by writing that byte in the game's memory (the Game's Screen-Space
  Reflections row).

## Frame facts (R1's traces: the menu and the Act 2 / 3 save)

- Upgraded RGBA8 targets: the tone map's and EoCFog's outputs, SMAA's edges and weights (each read only by a replaced,
  Vanilla-exact pass) and the back buffer. In the save the half-size SSAO targets were RGBA16F (in the menu RGBA8):
  DeferredSSAO (0x385DCF3C) writes unsaturated, its blurs (0x0524EF64, 0xB887004F) saturate, so the sun pass and the
  forward materials see the game's range at 16-bit precision. The G-buffer, the shadow mask and the UI layer stay RGBA8.
- Clamps: the 9 census candidates did not draw in R0 or R1. The 7 material emissive clamps are authored in the
  material graphs, bloom 0x921AE8C3's saturate is in its source, DOF 0x95B9D5E8 saturates only its CoC: the
  developers' look, left as it is.
- Tone map (0x30A1D40D): the ColorMatrix is a saturation matrix with weights 0.3086 / 0.6094 / 0.0820 (save 1.1, menu
  1.14); Params A / B / D and PPHDRExposure's (min, max) are atmospheres.tsv's: the save's ThePrisonGardenOfStoneKing
  Sunny (A 0.22, B 0.18, D 0.2, exposure 1 / 1.5), the menu's Menuscreen_Cyseal (A 0.48, B 0.14, D 0.62, 0.85 / 1.5).
  Source / Target colour were white in both: a scene with coloured ones (the beach, Black Cove) is not traced yet.
- Fire 0xED93F883 (alpha blend): (texture x 0.5 + 0.5) x vertex colour, fogged; candles 0x93AEBB93 (additive): texture x
  vertex colour x Brightness x fades. Their and the lights' constants are not in R1's traces (the frame trace has them
  since this build).

## Credits

RenoDX, PsychoV30, PsychoV35 and Hue Clip Emulation by ShortFuse. This mod uses Musa's custom PsychoV30 and
PsychoV35. UC2 Extended by Musa and DabVeed. Divinity: Original Sin Enhanced Edition by ATN.
