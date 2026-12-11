# tw_torch_di: Path-Traced Torch Light's add-on half, part 1 (W-S1, W3, W3b, C1)

`src/games/twattila/torch_di.hpp` (the light-draw core: the checks, the own depth-stencil copy, the DI clears, the pack,
the DI request's flags, the composite) with the add-on's two new shaders, `rt_light_surface.cs_5_0.hlsl` (the pack) and
`rt_di_composite.ps_5_0.hlsl` (the composite), at 3840 x 2160. Design: `designs/d_s8_1205.md` Rev 3 (3.2-3.6, 5.3, 5.4,
5.9) and `d_s8_1205_census_fix.md`. The host wiring (rt_core / rt_scene / dlaa_bridge.hpp / anti_aliasing / page /
addon.cpp) and the helper's DI request (S8-H) are not in part 1: the core takes the bridge's DI request as a callable.

Run on WARP (the gates): `powershell -File test\tw_torch_di\run.ps1 -Bin D:\Dev\renodx\bin -External
D:\Dev\renodx\external -Warp` (a worktree has neither: the main checkout's). Without `-Warp` the GPU run (information,
a shared ticket of the GPU lock). Builds with fxc (as the add-on's CMake: `/O3 /Qstrip_reflect`, `/Gec`, the
`__SHADER_TARGET` defines) and clang-cl into `tools\tw\testbin\tw_torch_di`, logs to `last_run.txt` there, exits 0 only
when every gate passes and every control fails.

- `di_probe.hlsl`: the helper's DI stand-in for W3 (TwPointLight per light at the unpacked surface, visibility 1, the
  light's centre, SSAO 1; rt_di_shade.hlsl DiStore's rounding into R11G11B10).
- `light_vs.hlsl`: the game point-light shaders' inputs over a full-screen triangle, one instance a light.

## Gates

| Id | What | Pass | Non-vacuity |
|---|---|---|---|
| table | `SLM_HIGHDEF_SHADERS` / `LOWDEF_SHADERS` against `test\tw_point_light\README.md`'s 40-variant table | equal (10 / 20) | the README rows parsed |
| lowdef | a lowdef draw in another view at frame 10 (AskRefusal) | no ask at 11-15, ask at 16-17 | both lists printed |
| W-S1 | the pack: BGRA8 channels 1-3 (random, 0 and 255), an R24G8 depth-stencil with a random 8-bit stencil bound as the light draw's (read-only-depth DSV, the depth plane at t3), copied by the core; rects 3840 x 2160 and 2560 x 1440 | every word = the CPU's; outside the rect untouched; the request carries `RT_DI_LIGHTS` | each stencil & 3 >= 1 M pixels (4K) / 0.5 M (1440p) |
| W3 | pack -> `di_probe` -> composite against the game's slm + skinlm shaders (dump 0x6426B042 / 0x90981DA1) drawn with stencil EQUAL ref 1 / 3, instanced, added; one light (HDR), 8 lights (SDR); at a 50 % render against the add-on's builds (shaders/pointlight00 / 01: view_share's render share) | \|S8 - game\| <= (n + 2) ulp of R11G11B10 at the game value's binade | lit >= 10 % of the rect; >= 100 SSAO values; both models lit |
| W3b | frame 1 lit (fake helper); frame 2 asks, the helper lights nothing; frame 3 lit; frame 4 does not ask | frames 2 and 4 change no pixel | frame 1 lights >= 10 % |
| C1 | frames 0-7 (A, A, B camera cut, C taller depth-stencil, C + a small t1, the same, C, D) with a fake helper | per frame (ask / request flags / pack / composite / checks / failures) = design 5.3 [D1]'s table; asks `01111001` | packed pixels change >= 50 % (1 -> 2, 2 -> 3); all 8 frames run |

## Controls (each must fail its gate)

| Id | Edit | Gate |
|---|---|---|
| M1 | torch_di.hpp: the own copy's view on the depth plane (`R24_UNORM_X8_TYPELESS`) | W-S1 |
| M2 | an sRGB view of channel 2 bound at t1 | W-S1 |
| M3 | rt_light_surface: channels packed BGRA | W-S1 |
| M4 | rt_di_composite: no SSAO | W3 one light: >= 1 % of lit pixels R or G >= 10x the bar off |
| M5 | rt_di_composite: DI[0] / DI[1] swapped | W3 one light, as M4 |
| M7 | rt_di_composite: no render share on the SSAO | W3 50 %, as M4 |
| M6 | torch_di.hpp: the DI clear removed | W3b frame 2 |
| M13 | torch_di.hpp: the sent-request check before the composite removed | W3b frame 4 |
| M8 | torch_di.hpp: the lowdef rule removed | lowdef |
| M17 | torch_di.hpp: the own `CopyResource` removed | C1 |
| M18 | torch_di.hpp: the failed-checks branch sends `RT_DI_LIGHTS` | C1 frame 4 |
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
