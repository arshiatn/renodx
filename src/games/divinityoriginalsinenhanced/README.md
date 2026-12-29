# Divinity: Original Sin Enhanced Edition — RenoDX

**HDR for Divinity: Original Sin Enhanced Edition**

- Real HDR output: fire, spells, sun and snow keep their brightness instead of stopping at SDR white.
- Two looks: **HDR (Extended)** keeps the game's own look and carries it on above white. **HDR (PsychoV35)** (Recommended
  button) has smoother highlights and more settings. **SDR** is the game as it was.
- Every level keeps its own colors and contrast.
- **Hue Clip Emulation** and **Highlight Saturation Shift** keep fire yellow-orange and the sky blue-cyan as in SDR. Fire too
  pale? Lower Highlight Saturation Shift. Fire too yellow? Lower Hue Clip Emulation.
- **VFX Brightness**: make fire and torches, glows, spells, smoke, blood and light shafts brighter. 1 = the game's own.
- **Player Light Intensity** and **Local Light Intensity**: how much light your party, torches and lamps cast around them.
  Your party's light has its own row only while in-game Shadows and Light Shadows are on.
- **UI Off (Screenshots)** hides the interface until you turn it off again or start the game anew.
- **Peak**, **Paper White** (how bright the game is) and **UI** (how bright menus and text are) are separate.

## Next release: notes draft

- Changed: at the first start RenoDX turns off ReShade's own add-ons **Generic Depth** and **Effect Runtime Sync**, once, from the
  next game start on. RenoDX uses neither, and Generic Depth costs a little speed. ReShade effects that need depth (MXAO, ray-traced
  GI) need Generic Depth: turn it on again on ReShade's Add-ons page and restart; it then stays on. (Not run in game.)
- Changed: **DLSS Ray Reconstruction** is on by default (NVIDIA's Default) and runs only while something is ray-traced. A saved Off, the
  old default, goes on once; turn it off again if you liked that better. (Not run in game.)

**Setup:** turn on HDR in Windows and leave the game's Gamma Correction at its default. Peak follows your display by itself.
Without an HDR monitor the first start already gives the SDR picture.

The D3D11 game (`EoCApp.exe`, 64-bit). Build target `divinityoriginalsinenhanced` (amd64): the add-on and every shader are
built together, the shader-data layout (`shared.h`) is shared by all of them.

## The picture

One shader tone maps the game, 0x30A1D40D (`shaders/tonemap00_0x30A1D40D.ps_5_0.hlsl`, `tone_mapper.hlsli`): Hable's curve with the
level's A, B and D, gamma 2.2, the level's colour matrix and its pull toward a target colour, the game's fade.

| Rendering Mode | What it does |
| --- | --- |
| SDR | The game's own instructions, cut at 1 after the fade as its 8-bit target did. |
| HDR (Extended) | First start and Reset. The same curve carried on above its knee (UC2 Extended), Hue Clip Emulation and Highlight Saturation Shift, the grade, a Neutwo shoulder per channel from Paper White to Peak. Gray under mid gray is the game's in every level. |
| HDR (PsychoV35) | Recommended. Musa's PsychoV35 after the same pair, fitted to the level's curve each frame: mid gray, the slope there, the game's value 3 stops under it (Shadow Contrast) and Extended's at white (Highlight Contrast); the player's rows multiply that. Then the grade. |

- The grade is made for 0 to 1: it reads a copy scaled into that range by the largest channel (C-infinity roll-off, nothing under mid
  gray moves) and the same scale is undone after it.
- The pair (ShortFuse's): bright colors take the hue the game's per-channel curve gives them (90) and half of its paling (.50),
  from mid gray to white. Together they are the closest to the SDR picture: about 2 degrees of hue off, 22 without them.
  The hue's reference is not cut at 1: the cut makes the hue jump where all channels reach the curve's white.
- From the tone mapper to the swap chain's pass the frame is the game's own: gamma 2.2, 1 = Paper White. CombineUI (0x20163A55)
  brings the interface to UI's brightness; SMAA's edge search reads the picture cut at 1, so it finds the game's edges.
- The pictures after the tone mapper and the light shafts' own were RGBA8, the only places that cut a colour at 1. Each draw of the
  picture gets RGBA16F targets instead (view cloning, asked for by the draw, never by size); in Rendering Mode SDR the light shafts
  keep the game's. Copies into the game's 8-bit textures (a save's picture) are cut at 1.

## Page

- **HDR & Effects**: Peak (follows your display's own peak until you move it), Paper White, UI, Rendering Mode, Gamma Correction (On:
  gamma 2.2, which the game encodes with; Off: 2.0), Hue Clip Emulation and Highlight Saturation Shift (both HDR modes), PsychoV35's
  rows, Bloom, Vignette, Depth of Field, UI Off (Screenshots), the VFX Brightness rows, Player and Local Light Intensity, Sun Shadow
  Softness (Experimental: the PCSS light size x the row, Ultra shadows), Game's Screen-Space Reflections (Experimental, off, restart:
  see Engine facts), Output (Auto: HDR10 with Windows HDR on, else SDR; HDR10; scRGB; SDR), Trace One Frame
  (`tw_frame_trace.txt`). Time Each Pass (`divinity_pass_timing.txt`) is on **Graphics** under Ray Tracing Extra Options, More Options,
  with an upscaler on.
- **Reset to default** (HDR Extended), **Recommended** (HDR PsychoV35) and **SDR (monitors without HDR)** set the image rows and
  leave Peak, Paper White, UI and Output. Bloom is 1, with Recommended .25.
- The interface's own pictures, portraits and inventory are SDR and stay so. Videos play at the UI row's or the picture's brightness: which draw
  plays them is not known yet.

## VFX Brightness (`vfx_rows.hpp`, `vfx_patch.hpp`, `vfx_draws.hpp`)

323 of the game's pixel shaders in seven rows (and the four that add the lamps' light, in two rows of their own), each patched in its
own compiled code when a row first needs it: the effect's light times the row, before the height fog where the shader takes fog off
it; opacity, fog and the other targets stay. A row at 1 draws with the game's own shader. The particle shaders every effect
shares (0x93AEBB93, 0x9FCDCFED, 0xF1B70091, 0x7447EBA3) follow Fire & Torches when their texture is one of ten fire textures, known
by the CRC-32 of its bytes. Nine clamps that cut an effect's light at 1 with nothing after them that needs it (a blood ripple, a water
ward, a frost shard and others) are open in the HDR modes; the game's 117 others shape the look and stay. Brighter surfaces that glow (lava, crystals) also light the ray-traced bounce.

The game makes a new swap chain 2-4 times a start and at each window-mode change: `twattila/device_loss.hpp` lets the
last flip chain go first (`release_flip_chains_before_recreate`) and handles a removed device.

## Graphics (Settings Mode)

Needs renodx-tw-dlaa64.exe and its DLLs next to the add-on (the full download); without them the page says so.

- Anti-Aliasing: the game's FXAA / SMAA, or the helper's DLSS (as DLAA), FSR or XeSS at 100% (`upscaling.hpp`). The
  game has no jitter and no motion vectors: the main view's PerView (b12, a perspective at the display's size) is
  jittered as the game uploads it (Halton 2 / 3 over 8 frames, 32 under Ray Reconstruction), the depth comes from gBuffer1's linear depth (kept at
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
  their shade (the game's shadow map has the same hole and lights the hero there). Heroes' clothes, hair and skin have
  their small holes in the rays too. Only what the picture shows is in the scene: things beyond its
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
  colour through EnvBRDFApprox2, its sky values); it is told how bright things that glow are, and the light edge the
  game gives its characters, as NVIDIA's path tracer does. The RT/PT preset is Attila's. Global Illumination (Strength, off by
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
- Sun shadows under NRD (SIGMA) take the helper's blue noise, the tables of Heitz et al. 2019, as in Attila; the older
  gradient samples: ReShade.ini `[Total War] SigmaSunNoise=1` (the helper's section name in every game).
- Ray-Traced Light Bounce Resolution Half / Quarter under DLSS Ray Reconstruction trace Full (2026-12-13; built only, not
  run in game), as NVIDIA's Ray Reconstruction guide asks (a sample in every pixel) and as Attila's: Full's cost. Without
  Ray Reconstruction nothing changes. Half / Quarter stay for a look compare: ReShade.ini
  `[Total War] LightBounceResolutionUnderRR=1` (read once at the start). To check in game (not done yet): with Half,
  **Time Each Pass (One Frame)** shows the ray-traced Light Bounce's targets at the render size with Ray Reconstruction
  on, at half of it with Ray Reconstruction off, and at half of it under Ray Reconstruction with the look key set.

Balanced ReSTIR Light is Ray Traced by default (built only, not run in game): Path Tracing's ReSTIR GI uses RTXDI's ray
traced bias correction; Basic is faster, a little dark right beside objects. A row saved at an old default (Off, later
Basic) is cleared once; a saved Ray Traced stays. Not used with Ray Reconstruction. Ray Tracing Denoiser is unchanged (NRD).

Ray-Traced AO at Half Resolution (NVIDIA) (2026-12-18; built only, not run in game): Ray-Traced AO Rate has a third
value, Half Resolution (NVIDIA): NVIDIA's ray-traced AO (RTXPT), one ray for every 2 x 2 pixels (here from the
depth's surface directions for now), cleaned over neighbours and frames; it needs the new helper (older helpers
run it as Quarter). AO under Ray Reconstruction is removed: under Ray Reconstruction the AO always keeps Light
History, as in NVIDIA's samples; a saved REBLUR is ignored. Ray-Traced AO Range defaults to NVIDIA's 50 m (was
6 m; a row saved at 6 m is cleared once; 6 m and less stay on the row) and goes up to NVIDIA's 200 m (was 10 m;
older helpers stop at 100 m). With NRD, NVIDIA Reach (on by default) sets how far the rays look instead: 3 m plus a tenth
of the distance; the Range counts with it off, under Ray Reconstruction, at Half Resolution and with Faster AO. Path-Traced AO looks as far as
the Range for what blocks its sky (at most the Light Bounce's range).

## Tests (offline, on the graphics card)

- `test/tw_divinity1/run.ps1`: the compiled tone mapper's own instructions in plain arithmetic on every level's grade (110
  different ones): SDR the game's output, Extended's gray under mid gray, PsychoV35's shadows within 2.75 8-bit codes, the pair's
  hue and saturation, no jump along a ramp, every edge value within Peak; the patched effect shaders against the game's (gain 1 bit for
  bit, linear, opacity and other targets kept, the opened clamps); the fire textures; the tone mapper on the graphics card against
  the arithmetic. Each with a planted fault that must fail. `same_bytes.py`: every other game's shaders that share a file with
  this one, byte for byte against another tree.
- `test/tw_d1_rays/run.ps1`: the helper's inputs and the rays' replacements, the game's sun pass reading them: the motion
  and the rays' positions within 0.002 px, the colour's round trip, the guides against its own normal decode, the shadow
  mask and the AO (over the SSAO result, and at full size) giving its light, Path-Traced Ambient's sky texels against
  the pass's ambient facing each axis (1.2e-7), the pass from PerFrame without the ambient bit-equal to it from R1's
  zeroed, the bounce's apply against the pass's ambient (2.4e-7), under a denoiser its own texel at Full and the same
  spread as without one at Half; the scene's walls, trees, copies and moved things (`capture_tests.cpp`); the rays' sun and
  AO in its light with the in-game ones off (`switch_tests.cpp`); each with a control that must fail.
- `test/tw_d1_addon/run.ps1 -Addon <the built add-on> -OutDir <folder>`: the add-on under a real ReShade on the card: the light
  shafts' cut in Rendering Mode SDR, Local and Player Light Intensity, UI Off.
- `test/tw_d1_post/run.ps1`: the 7 other replaced passes Vanilla exact against the game's census bytes, each with a wrong copy
  that must fail. The PCSS sun shadows (0x8F114E47) also with R1 save
  T1's traced PerShadow / PerView (`pcss_r1_cb0.txt`, `pcss_r1_cb12.txt`; the cascades' projection, not in the trace,
  orthographic from their widths and far planes). Its output stays one value with them too: the harness's
  interpolants (not the game's view rays) put every pixel's receiver in front of the cascades, so the filter's branch
  is not reached on the card. Worked out in plain arithmetic instead, the game's listing against ours at Softness 1 over
  4000 made-up pixels (1105 in the penumbra): no difference; a tap 1 % off and a missing blocker bias are both found.
- `test/tw_d1_swapchain`, `test/tw_device_loss`, `test/tw_output_encoding`: the window's chains, device loss, Output.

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

- In the save the half-size SSAO targets were RGBA16F (in the menu RGBA8):
  DeferredSSAO (0x385DCF3C) writes unsaturated, its blurs (0x0524EF64, 0xB887004F) saturate, so the sun pass and the
  forward materials see the game's range at 16-bit precision. The G-buffer, the shadow mask and the UI layer stay RGBA8.
- Tone map (0x30A1D40D): the ColorMatrix is a saturation matrix with weights 0.3086 / 0.6094 / 0.0820 (save 1.1, menu
  1.14); Params A / B / D and PPHDRExposure's (min, max) are atmospheres.tsv's: the save's ThePrisonGardenOfStoneKing
  Sunny (A 0.22, B 0.18, D 0.2, exposure 1 / 1.5), the menu's Menuscreen_Cyseal (A 0.48, B 0.14, D 0.62, 0.85 / 1.5).
  Source / Target colour were white in both: a scene with coloured ones (the beach, Black Cove) is not traced yet.
- Fire 0xED93F883 (alpha blend): (texture x 0.5 + 0.5) x vertex colour, fogged; candles 0x93AEBB93 (additive): texture x
  vertex colour x Brightness x fades. Their and the lights' constants are not in R1's traces (the frame trace has them
  since this build).

## Credits

RenoDX, PsychoV, Hue Clip Emulation and Highlight Saturation Shift by ShortFuse. PsychoV35 is Musa's custom one. UC2 Extended by
Musa and Jon. Divinity: Original Sin Enhanced Edition by ATN.
