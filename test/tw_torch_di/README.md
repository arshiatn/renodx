# tw_torch_di: Path-Traced Torch Light's add-on half, part 1 (W-S1, W3, W3b, C1)

`src/games/twattila/torch_di.hpp` (the light-draw core: the checks, the game's depth-stencil copy or an own one, the DI
clears, the pack, the DI request's flags, the composite) with the add-on's two new shaders, `rt_light_surface.cs_5_0.hlsl` (the pack) and
`rt_di_composite.ps_5_0.hlsl` (the composite), at 3840 x 2160. Design: `designs/d_s8_1205.md` Rev 3 (3.2-3.6, 5.3, 5.4,
5.9) and `d_s8_1205_census_fix.md`. The core takes the bridge's DI request as a callable; the host half (rt_core.hpp
`TorchDiLightDraw` / `Host::torch_di_ask`, dlaa_bridge.hpp `TraceDi` and the set's three textures, addon.cpp's light-draw
callback on the 40 light shaders, Attila 64 only) is not run by these tests: its gates are in game (S-S8, T-S8), its
handlers' pairs in `attach_pairs.py`.

Run on WARP (the gates): `powershell -File test\tw_torch_di\run.ps1 -Bin D:\Dev\renodx\bin -External
D:\Dev\renodx\external -Warp` (a worktree has neither: the main checkout's). Without `-Warp` the GPU run (information,
a shared ticket of the GPU lock). Builds with fxc (as the add-on's CMake: `/O3 /Qstrip_reflect`, `/Gec`, the
`__SHADER_TARGET` defines) and clang-cl into `tools\tw\testbin\tw_torch_di`, logs to `last_run.txt` there, exits 0 only
when every gate passes and every control fails.

- `attach_pairs.py`: `python -I test\tw_torch_di\attach_pairs.py src\games\twattila\addon.cpp`: every handler of this
  feature that the add-on registers when it attaches is taken back when it detaches; its controls take each take-back
  line out (each must fail).
- `frame_inputs.py`: a pass dump's frame (its first light draw, its ambient occlusion pass's depth copy) and the DI
  textures of a helper play (`output_<frame>_<index>_di.bin`) as the raw planes `run.ps1 -Frame <folder>` reads.
- `run.ps1 -Frame <folder> -Time <runs>`: no gate; that frame's own passes timed on the GPU (bars G1 and G2), at 3840 x
  2160 and 2560 x 1440, with the game's depth copy offered and without. An exclusive ticket: only while nothing else runs.
- `di_probe.hlsl`: the helper's DI stand-in for W3 (TwPointLight per light at the unpacked surface, visibility 1, the
  light's centre, SSAO 1; rt_di_shade.hlsl DiStore's rounding into R11G11B10); u2 counts the lights with a non-zero
  term per pixel (W3's per-pixel bar).
- `light_vs.hlsl`: the game point-light shaders' inputs over a full-screen triangle, one instance a light.

## Gates

| Id | What | Pass | Non-vacuity |
|---|---|---|---|
| table | `SLM_HIGHDEF_SHADERS` / `LOWDEF_SHADERS` against `test\tw_point_light\README.md`'s 40-variant table | equal (10 / 20) | the README rows parsed |
| lowdef | a lowdef draw in another view at frame 10 (AskRefusal) | no ask at 11-15, ask at 16-17 | both lists printed |
| W-S1 | the pack: BGRA8 channels 1-3 (random, 0 and 255), an R24G8 depth-stencil with a random 8-bit stencil bound as the light draw's (read-only-depth DSV, the depth plane at t3), copied by the core; rects 3840 x 2160 and 2560 x 1440 | every word = the CPU's; outside the rect untouched; the request carries `RT_DI_LIGHTS` | each stencil & 3 >= 1 M pixels (4K) / 0.5 M (1440p) |
| game copy | one State, 4 asked frames: the game's own copy of the bound depth-stencil offered (`LightDraw::stencil_copy`), a copy of another resource (other stencils), the good one again, one of half the width | every word = the CPU's from the bound depth-stencil; the own copy (`rt_di_depth_copy`) runs only in frames 2 and 4 | the offered textures hold other stencils (frame 2), half the texels (frame 4) |
| B-4 (`-Frame`) | a recorded night frame's light draw (channels, depth-stencil, SSAO, camera; the ambient occlusion pass's own depth copy offered), the DI textures the helper itself wrote, the composite into a cleared RGBA16F target | every pixel: the light added = DI[0] x the SSAO's bilinear sample + DI[1], <= 1 half-float ulp; the pack = the CPU's; no own depth copy | >= 10 000 torch pixels, both planes lit; the planes one pixel to the right and the planes swapped both fail (>= 1 % of the torch pixels past the bar) |
| W3 | pack -> `di_probe` -> composite against the game's slm + skinlm shaders (dump 0x6426B042 / 0x90981DA1) drawn with stencil EQUAL ref 1 / 3, instanced, added; one light (HDR), 8 lights (SDR); at a 50 % render against the add-on's builds (shaders/pointlight00 / 01: view_share's render share) | \|S8 - game\| <= (n + 2) ulp of R11G11B10 at the game value's binade, n = the pixel's lights with a non-zero term (max printed by n); `g_vpos_texel_offset` 0.25; b12 bound with the share before the callback (view_share's command-wide callback runs before the host's shader-hash one) | lit >= 10 % of the rect, slm and skinlm each >= 1 %; >= 100 SSAO values under lit slm pixels |
| W3b | frame 1 lit (fake helper); frame 2 asks, the helper lights nothing; frame 3 lit; frame 4 does not ask; over a base of 0.25 | frames 2 and 4 change no pixel | frame 1 lights >= 10 % |
| checks | one bad input each at an asked frame: an sRGB view at t1, no view at t2, a 2-mip channel, a 2-slice / 4x MSAA / D32 depth-stencil, render size 0 | no pack, the request with flags 0, `checks_ok` false, 1 failure, the log names that check | each case's input made (else setup fails) |
| state | an asked frame (pack, request, composite) with sentinels in the compute shader, t0-t3, u0, b0, the topology, blend factor + mask, stencil ref, PS t40-t41, b12 unbound | every slot value the same after | the composite changed the target; the request carried `RT_DI_LIGHTS` |
| size | one State packing 2560 x 1440, 3840 x 2160, 2560 x 1440 (the dispatch covers the draw's rect, so only a growing rect shows stale constants) | each rect = the CPU's, nothing outside it | three asked frames |
| guards | frame 1 draws another view's slm, the main view's skinlm, slm, a shadowed slm (0x593989DE), over a base of 0.25 | one request, at the skinlm; the base alone after it; the fake light added once at the end | the composite ran |
| C1 | frames 0-7 (A, A, B camera cut, C taller depth-stencil, C + a small t1, the same, C, D) with a fake helper, over a base of 0.25 | per frame (ask / request flags / pack / composite / checks / failures) = design 5.3 [D1]'s table; asks `01111001` | packed pixels change >= 50 % (1 -> 2, 2 -> 3); all 8 frames run |

## Controls (each must fail its gate)

| Id | Edit | Gate |
|---|---|---|
| M1 | torch_di.hpp: the own copy's view on the depth plane (`R24_UNORM_X8_TYPELESS`) | W-S1 |
| M3 | rt_light_surface: channels packed BGRA | W-S1 |
| M4 | rt_di_composite: no SSAO | W3 one light: >= 1 % of lit pixels R or G >= 10x the bar off |
| M5 | rt_di_composite: DI[0] / DI[1] swapped | W3 one light, as M4 |
| M9 | rt_di_composite: no `g_vpos_texel_offset` | W3 one light, as M4 |
| M7 | rt_di_composite: no render share on the SSAO | W3 50 %, as M4 |
| M20 | the test host binds no b12 before the callback (view_share's bind left out): fails exactly as M7, which proves the composite takes its share from b12 (that b12 holds the slm draw's share in the game is command_action's order, command-wide callbacks first) | W3 50 %, as M4 |
| M2 | torch_di.hpp: the 8-bit UNORM view test removed | checks: an sRGB view at t1 |
| M28 | torch_di.hpp: the depth-stencil's ArraySize test removed | checks: a 2-slice depth-stencil (the copy's view then fails: the log names the wrong check) |
| M29 | torch_di.hpp: the test that the offered copy was made from the bound depth-stencil removed | game copy |
| M30 | torch_di.hpp: the offered copy's width test removed | game copy |
| M21 | torch_di.hpp: the compute UAV not put back | state |
| M22 | torch_di.hpp: the pack's rect uploaded only once | size |
| M23 | torch_di.hpp: the main-view test removed | guards |
| M24 | torch_di.hpp: the once-a-frame composite test removed | guards |
| M25 | torch_di.hpp: the once-a-frame pack test removed | guards |
| M26 | torch_di.hpp: the slm test before the composite removed | guards |
| M6 | torch_di.hpp: the DI clear removed | W3b frame 2 |
| M13 | torch_di.hpp: the sent-request check before the composite removed | W3b frame 4 |
| M8 | torch_di.hpp: the lowdef rule removed | lowdef |
| M17 | torch_di.hpp: the own `CopyResource` removed | C1 |
| M18 | torch_di.hpp: the failed-checks branch sends `RT_DI_LIGHTS` | C1 frame 4 |
| M19 | torch_di.hpp: the composite's blend replaces (`DestBlend` ZERO) | C1 |
| frame 4 valid | C1 with frame 4's t1 left good (the design's [R8] control) | C1 |

The C++ mutants are run.ps1's copies of torch_di.hpp with that one line edited (found exactly once, else the run
stops), each renamed into its own namespace so one program runs them all; the shader mutants are the shader with that
line edited, embedded beside the add-on's.

## Deviations from the design (and why)

- Tests in their own folder, not in `test\tw_point_light`: that program is W1's 40-variant run (minutes on WARP); this
  one needs the add-on's embedded shaders and the core's mutants. It reads `tw_point_light`'s README table for the
  hash check.
- W-S1 fills the game's depth-stencil with initial data, not CopyResource from a staging texture: a depth-stencil
  resource may not be a copy's destination (D3D11.3 functional spec 5.6.3); the fill is read back and checked.
- C1's frame 3 binds a target of the taller depth-stencil's size (D3D11 binds a depth-stencil view only with render
  targets of its own dimensions); the render rect stays 3840 x 2160.
- W3 at 50 % compares against the add-on's builds of the two shaders (the game's bytes lack view_share's render share).
- The core saves and restores the compute state by hand, not with design 3.3's local RAII struct: there is no exit
  between the save and the restore. The state gate checks it.
- The state gate's input layout is null (the test's light vertex shader has no input) and the composite binds null:
  a dropped layout restore would not show. The test runs without the D3D11 debug layer.
