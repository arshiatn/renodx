# tw_light_kinds: R-1639 W-L3

The helper's own decode of a light's bridge v38 kind word and of the light surface's w (designs/d_r1639_1217.md 3.2,
6.1 W-L3), compiled from the helper's includes (`dlaa_helper/rt_scene.hlsli`, `tw_point_light.hlsli`) by dxc cs_6_5
`-O3` and run on the graphics card, D3D12 (a small GPU ticket).

- `kinds_cs.hlsl`: lights 0..7 hold kinds 0..7; per light `LightLinear`, and with `W_L3_LOWDEF` `LightLowDef(light,
  model)` at slm and skinlm; with `W_L3_SURFACE` `TwSurfaceModel(w)` / `TwSurfaceSsao(w)` of tests.cpp's words.
- `tests.cpp`: builds the three forms one by one (a form that does not build is its gate's failure) and checks
  - falloff: `LightLinear` = bit 0 for kinds 0..7;
  - lowdef: `LightLowDef` = bit 1 at slm, bit 2 at skinlm;
  - surface: w = `(asuint(s) << 2) | model` decodes to the model and s bit for bit, models 0..3 x s in {0, the smallest
    denormal, 0.25, 0.5, 0.7, 1, 1.9999999}.
- Run: `powershell -File test\tw_light_kinds\run.ps1 -Bin D:\Dev\renodx\bin` (builds with clang-cl into
  `tools\tw\testbin\tw_light_kinds`, `-Out` for another folder); exit 0 only when every gate passes.

The controls are today's code: no `LightLowDef`, and the `w & 0xFFu` model read with no SSAO decode. (`LightLinear` reads bit 0
alone since the real lights' bit 3, 2026-12-22: its gate passes now.)

## Results (2026-12-17, dry run of R-1639)

- At hab 54551a45c (before R-1639's helper code): **NOT OK, as it must be** - the falloff decode builds and reads kinds
  3, 5 and 7 as smooth (the whole-byte compare); `LightLowDef` and `TwSurfaceModel` do not build.
- With design 3.2's decode in a scratch copy of the two includes (never committed): **ALL OK** (all 8 kinds, 8 x 2
  lowdef reads, 28 of 28 words).
- After R-1639's helper code this test must pass unchanged.
