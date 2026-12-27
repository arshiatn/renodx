# AGENTS: tests

Scope: test programs in `test/`. How to build and run them: [README.md](README.md).

## NVIDIA's rooms first

A test asks for the right light with somebody else's room, picture and bar, so that a mistake of ours can't hide in its own yardstick.

1. Light, shine, mirror, glass, sky, filter or reuse: take a room, a picture and a bar from NVIDIA's or Khronos' test sets and name it in the test's first lines: `NVIDIA room: ...`.
2. None fits: the first lines say which were looked at and why not. A reviewer reports a missing line as a MUST.
3. Own rooms, bars and exact pictures only for a game's data, our wiring, settings and crashes, as small as possible.

Sets: RTXPT-Assets with RTXPT's `Testing/RegressionTesting-*` (its older `Support/tests` can't run with 1.9.0), RTXDI-Assets, NRD-Sample's scenes, Khronos' glTF-Sample-Assets with the finished pictures of glTF-Render-Fidelity-Generator, NVIDIA's vk_gltf_renderer for an independent long picture.

- An old test goes only in the commit that shows the new one catching the same planted faults. A fault that NVIDIA's bar misses keeps its old row.
- Never make NVIDIA's bar tighter or looser to fit a result.
