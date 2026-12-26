# tw_light_kinds: the kind byte of a light

The helper's own decode of a light's kind byte (`dlaa_helper/rt_scene.hlsli`), compiled from the helper's include by dxc
cs_6_5 `-O3` and run on the graphics card, D3D12 (a small GPU ticket).

- `kinds_cs.hlsl`: lights 0..15 hold kinds 0..15; per light `LightLinear` and `LightReal`.
- `tests.cpp` checks `LightLinear` = bit 0 and `LightReal` = bit 3 for all 16 kinds. Control: the whole byte compared, as until
  2026-12-22, reads 3, 5, .. 15 wrong.
- Run: `powershell -File test\tw_light_kinds\run.ps1 -Bin D:\Dev\renodx\bin` (builds with clang-cl into
  `tools\tw\testbin\tw_light_kinds`, `-Out` for another folder); exit 0 only when every gate passes.

Until 2026-12-25 it also asked for `LightLowDef` and for the light surface's w (`TwSurfaceModel`, `TwSurfaceSsao`). R-1639, which
was to bring them, is closed without them: the 64-bit game draws no low-detail light, and torch light carries no ambient
occlusion.
