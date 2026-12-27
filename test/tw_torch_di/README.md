# tw_torch_di: Path-Traced Torch Light's add-on half (W-S1, W3, W3b, C1, the light mask's match)

`src/games/twattila/torch_di.hpp` (the light-draw core: the checks, the stencil's source, the DI clears, the pack, the DI
request's flags, the composite, the answer "the game's lights back") with the add-on's two new shaders,
`rt_light_surface.cs_5_0.hlsl` (the pack) and `rt_di_composite.ps_5_0.hlsl` (the composite), and the point-light shaders' match of a
light against the traced ones (`rt_local_lights.hlsli` in `shaders/pointlight*`), and the light list's pick by whole stacks
(`light_stacks.hpp`), at 3840 x 2160. Design:
`designs/d_s8_1205.md` (3.2-3.6, 5.3, 5.4, 5.9). The core takes the bridge's DI request as a callable; the host half
(`torch_di_host.hpp`, rt_core.hpp `TorchDiLightDraw` / `Host::torch_di_ask`, anti_aliasing.hpp `DepthCopySource`) is
`test\tw_torch_di_host`'s, its place in the add-on `attach_pairs.py`'s.

Run: `powershell -ExecutionPolicy Bypass -File test\tw_torch_di\run.ps1 -Bin D:\Dev\renodx\bin -External
D:\Dev\renodx\external` (a worktree has neither: the main checkout's), on the GPU under a shared ticket of the GPU lock
(3 GB of video memory; 7 GB of RAM: its peak is 5.3 with `-Frame`; about 70 seconds). Builds with fxc (as the add-on's CMake: `/O3 /Qstrip_reflect`, `/Gec`, the
`__SHADER_TARGET` defines) and clang-cl into `tools\tw\testbin\tw_torch_di`, logs to `last_run.txt` there, exits 0 only
when every gate passes and every control fails.

- `attach_pairs.py`: `python -I test\tw_torch_di\attach_pairs.py src\games\twattila` (a tree with the host half wired):
  Install and Uninstall run on the 64-bit port alone, once, after the light draws' own hooks, and every handler is taken back;
  each of those lines taken out or moved must fail.
- `frame_inputs.py`: a pass dump's frame (its first light draw, its ambient occlusion pass's depth copy) and the DI
  textures of a helper play (`output_<frame>_<index>_di.bin`) as the raw planes `run.ps1 -Frame <folder>` reads.
- `night_lights.py`: the lights of that frame's light draw (its instances) and, for lists of 64 and 128, the records of the real
  include's light match with what it has to answer (`lights_<n>.bin` in the same folder); `night_lights.hlsl` runs them through
  `rt_local_lights.hlsli`. Needs only the pass dump: the bins are kept beside the frame's planes. 12000 tiles (13 s) give about
  600 DI pixels at 64 lights and 8800 at 128. A listed light of the tile counts as lit there: the test proves that DI and the
  game's draws share the lights, not the helper's DI passes.
- `run.ps1 -Frame <folder> -Time <runs>`: no gate; that frame's own passes timed on the GPU at 3840 x 2160 and
  2560 x 1440 in three arms taken in turn: the game's depth copy offered, our own copy, the live stencil
  (`LightDraw::live_stencil`). The row "all own passes" compares them. An exclusive ticket: only while nothing else runs.
- `di_probe.hlsl`: the helper's DI stand-in for W3 (TwPointLight per light at the unpacked surface, visibility 1, the
  light's centre, SSAO 1; rt_di_shade.hlsl DiStore's rounding into R11G11B10); u2 counts the lights with a non-zero
  term per pixel (W3's per-pixel bar).
- `light_vs.hlsl`: the game point-light shaders' inputs over a full-screen triangle, one instance a light. `layout_vs.hlsl`:
  the same with a real input layout (the state gate). `stencil_fill_ps.hlsl`: a depth-stencil drawn, not uploaded (the timing).

## Gates

| Id | What | Pass | Non-vacuity |
|---|---|---|---|
| table | `SLM_HIGHDEF_SHADERS` / `LOWDEF_SHADERS` against `test\tw_point_light\README.md`'s 40-variant table | equal (10 / 20) | the README rows parsed |
| lowdef | a lowdef draw in another view at frame 10 (AskRefusal) | no ask at 11-15, ask at 16-17 | both lists printed |
| W-S1 | the pack: BGRA8 channels 1-3 (random, 0 and 255), an R24G8 depth-stencil with a random 8-bit stencil bound as the light draw's (read-only-depth DSV, the depth plane at t3); rects 3840 x 2160 and 2560 x 1440; our own copy, and the live stencil | every word = the CPU's; outside the rect untouched; the request carries `RT_DI_LIGHTS` | each stencil & 3 >= 1 M pixels (4K) / 0.5 M (1440p) |
| game copy | one State, 9 asked frames: the game's own copy of the bound depth-stencil offered, a copy of another resource (other stencils), the good one again, one of half the width, of half the height, of another format, none with the live stencil's switch, that with an unordered access view on the output merger | every word = the CPU's from the bound depth-stencil; the own copy runs only where neither of the other two serves; the output merger's view still bound | the offered textures hold other stencils |
| B-4 (`-Frame`) | a recorded night frame's light draw (channels, depth-stencil, camera; the ambient occlusion pass's own depth copy offered; a random SSAO bound), the DI textures the helper itself wrote, the composite into a cleared RGBA16F target | every pixel: the light added = DI[0] + DI[1], <= 1 half-float ulp; the pack = the CPU's; no own depth copy | >= 10 000 torch pixels, both planes lit |
| night lights (`-Frame`) | the light match of the add-on's shaders for that frame's own lights (4815 instances), lists of 64 and 128 | DI pixels: DI's lights + the game's draws = every light once, within 1e-4; everywhere the draws' share of the pixel's light as worked out by `night_lights.py`, within 1e-4 (a share: at a light's rim the amount itself is float rounding) | >= 100 DI pixels; all light the same as `night_lights.py`'s within 1e-4 |
| light stacks (`-Frame`) | `light_stacks.hpp` PickWhole on 200 made-up sets (heaps of lights on its search cells' borders, both signs, one not a number), by place + reach and by place alone | the same lights, stack by stack, as comparing every light with every other | heaps of up to 9 |
| fire stacks (`-Frame`) | that night's lights again, 40 cameras 10 to 60 m from a burning house (the recorded view's nearest is 164 m away), flat ground 1 m under each fire (made up); the add-on's pick at lists of 32, 64 and 128, and at 32 with Torch and Fire Shadows from Path Tracing on too (b9's w 3) | every DI point: DI's lights + the game's draws = every light once, within 1e-4 | >= 10 000 DI points a list |
| twin lights | the add-on's pointlight00 with the mask and the list bound: a listed and an unlisted light at one place, both listed, a flickering reach, over pixel words 0, some bits, all bits, b9's words 0 / 1 / 2 | each draw = the draw with nothing bound x its expected share, bit for bit | the lights are there |
| W3 | pack -> `di_probe` -> composite against the game's slm + skinlm shaders (dump 0x6426B042 / 0x90981DA1, SSAO 1) drawn with stencil EQUAL ref 1 / 3, instanced, added; one light (HDR), 8 lights (SDR); at a 50 % render against the add-on's builds; a random SSAO bound at the composite's draw; each once more with the light asked in its two parts (`RT_DI_PARTS`, `rt_di_composite_parts`) | \|S8 - game\| <= (n + 2) ulp of R11G11B10 at the game value's binade, n = the pixel's lights with a non-zero term (max printed by n) | lit >= 10 % of the rect, slm and skinlm each >= 1 % |
| W3b | frame 1 lit (fake helper); frame 2 asks, the helper lights nothing; frame 3 lit; frame 4 does not ask; over a base of 0.25 | frames 2 and 4 change no pixel | frame 1 lights >= 10 % |
| checks | one bad input each at an asked frame: an sRGB view at t1, no view at t2, a 2-mip channel, a 4x MSAA channel, a 2-slice / 4x MSAA / D32 depth-stencil, render size 0 | no pack, the request with flags 0, `checks_ok` false, 1 failure, the log names that check, the game's lights back | each case's input made (else setup fails) |
| state | an asked frame (pack, request, composite) with sentinels in the compute shader, t0-t3, u0, b0, a real input layout, the topology, a culling and scissoring rasterizer, a blend state that replaces red alone, blend factor + mask, stencil ref, 2 targets, the viewport, PS t0-t4 and t40-t42; the stencil from each of the three sources, and once the light in its two parts | every slot the same after | the composite changed the target; the request carried `RT_DI_LIGHTS` |
| size | one State packing 2560 x 1440, 3840 x 2160, 2560 x 1440 (the dispatch covers the draw's rect, so only a growing rect shows stale constants) | each rect = the CPU's, nothing outside it | three asked frames |
| guards | frame 1 draws another view's slm, the main view's skinlm, slm, a shadowed slm (0x593989DE), over a base of 0.25 | one request, at the skinlm; the base alone after it; the fake light added once at the end | the composite ran |
| refused | a request answered false, at the skinlm or the slm draw; the next frame's answered | the game's lights back at that draw, no composite; the next frame lit by DI | the next frame |
| asks | main-view slm draws in frames 0-3, 8, 9, a skinlm one alone in 7 | asked only right after a frame with a slm draw | both answers |
| sun (torch_di.hpp OnSunDraw) | five frames from a fresh state: two sun draws with their channels at slots 8-10, the sun draws' end with real torches, a slm draw; the sun asked by SunAllowed; no torches, the game's, real ones | asks `01111`; one pack and one request a frame, at the first sun draw, with `RT_DI_LIGHTS` and `RT_DI_SUN`; the share cleared to -1, its colour to 0; the composite once, only where the torches were asked, at the slm draw or at the sun draws' end | the first frame asks nothing |
| sun asks | a low-definition sun draw in frame 3, a channel gone in 10, no main view in 12, a channel gone in 14 without the unified mode's trace | asks `01110000011010111` | both answers |
| two devices | frames on one device, then on a second one, first with the first one's set | the first one's objects let go (its reference count), that frame refused, the pack right on the second | the second device packs |
| C1 | frames 0-7 (A, A, B camera cut, C taller depth-stencil, C + a small t1, the same, C, D) with a fake helper, over a base of 0.25, the game's light drawn after each callback under a mask of 0 (nothing where the lights come back); our own copy, and the live stencil | per frame (ask / request flags / pack / composite / lights / checks / failures) = design 5.3 [D1]'s table; asks `01111001`; frame 4's light = the draw with nothing bound, bit for bit | packed pixels change >= 50 % (1 -> 2, 2 -> 3); all 8 frames run; the game's light lights >= 1 % of each |

## Controls (each must fail its gate)

| Id | Edit | Gate |
|---|---|---|
| M1 | torch_di.hpp: the stencil views on the depth plane (`R24_UNORM_X8_TYPELESS`) | W-S1 |
| M3 | rt_light_surface: channels packed BGRA | W-S1 |
| M36 | torch_di.hpp: the game's targets left on for the live stencil's pack | W-S1 |
| M4 | rt_di_composite: the SSAO back on DI[0] | W3 one light: >= 1 % of lit pixels R or G >= 10x the bar off; B-4 |
| M5, M7 | rt_di_composite: DI[0] alone; DI[1] alone | W3 one light, as M4 |
| M9 | rt_di_composite: one texel to the side | W3 one light, as M4 |
| planes | the DI planes one pixel to the right; DI[0] empty; DI[1] empty | B-4: >= 1 % of the torch pixels past the bar |
| M50 | the light match by place alone (the code before) | twin lights; night lights: >= 1 % of the DI pixels' light lost at 64 |
| M51-M55 | rt_local_lights.hlsli: no rule for a DI pixel; the reach not compared; no tolerance for a flickering reach; no shadow for the unlisted light outside DI pixels; a shadow ratio of 0 taken for a DI pixel | twin lights |
| M62 | light_stacks.hpp: a light's neighbours looked for in one search cell only | light stacks |
| the list cut anywhere | the best lights alone, a stack parted (the code before) | fire stacks, each list: the worst point loses >= 1 % of its light (100 times the gate's bar) |
| the stacks told by reach too | with both rows on, a stack by place + reach (as with one) | fire stacks: the same |
| M56 | rt_local_lights.hlsli: the SSAO kept in a frame that asked DI | twin lights |
| M2, M28, M32 | torch_di.hpp: the 8-bit UNORM test; the depth-stencil's ArraySize test; the channel view's kind test, each removed | checks: an sRGB view; a 2-slice depth-stencil; a 4x MSAA channel |
| M29, M30, M31, M37 | torch_di.hpp: the offered copy's source, width, height test; the output merger's unordered access views, each not tested | game copy |
| M21, M40-M49, M57, M58 | torch_di.hpp: one put-back line each taken out (compute UAV, views, constants, shader; targets; pixel views, pixel shader, blend, depth-stencil state, rasterizer, vertex shader, topology, input layout) | state |
| M33, M59-M61 | torch_di.hpp: the composite in the game's rasterizer, topology, depth-stencil, blend state | state |
| M22 | torch_di.hpp: the pack's rect uploaded only once | size |
| M23-M26 | torch_di.hpp: the main-view test, the once-a-frame composite, the once-a-frame pack, the slm test, each removed | guards |
| M34, M35, M38 | torch_di.hpp: the request's answer ignored; the refusal not told to the host (skinlm first, slm first) | refused |
| M25, M63, M65, M67, M68 | torch_di.hpp: a pack at every draw; the composite due with the sun alone asked; the share not cleared; the channels from the light draws' slots; the request without the sun | sun, no torches |
| M64, M66, M69 | torch_di.hpp: no checks where no sun was asked (a light draw would run them, by day there is none); no rule for low-definition sun draws; the checks' verdict not asked | sun asks |
| M39 | torch_di.hpp: asks go on after the last light draw | asks |
| M6, M13 | torch_di.hpp: the DI clear; the sent-request check before the composite, each removed | W3b frames 2, 4 |
| M8 | torch_di.hpp: the lowdef rule removed | lowdef |
| M17, M18, M19 | torch_di.hpp: the own `CopyResource` removed; the failed-checks branch sends `RT_DI_LIGHTS`; the composite's blend replaces | C1 |
| host | a host that leaves the mask on after a refusal | C1 frame 4 |
| frame 4 valid | C1 with frame 4's t1 left good (the design's [R8] control) | C1 |

The C++ mutants are run.ps1's copies of torch_di.hpp with that one line edited (found exactly once, else the run
stops), each renamed into its own namespace so one program runs them all; the shader mutants are the shader with that
line edited, embedded beside the add-on's. Without a control here: the test of another device's set and objects (its edit crashes
the program instead of failing a gate).

## Deviations from the design (and why)

- Tests in their own folder, not in `test\tw_point_light`: that program is W1's 40-variant run (minutes on WARP); this
  one needs the add-on's embedded shaders and the core's mutants. It reads `tw_point_light`'s README table for the
  hash check.
- W-S1 fills the game's depth-stencil with initial data, not CopyResource from a staging texture: a depth-stencil
  resource may not be a copy's destination (D3D11.3 functional spec 5.6.3); the fill is read back and checked.
- C1's frame 3 binds a target of the taller depth-stencil's size (D3D11 binds a depth-stencil view only with render
  targets of its own dimensions); the render rect stays 3840 x 2160.
- W3 at 50 % compares against the add-on's builds of the two shaders (the game's bytes lack view_share's render share).
- The core saves and restores the state by hand, not with design 3.3's local RAII struct: there is no exit between the save
  and the restore. The state gate checks it. The test runs without the D3D11 debug layer.
