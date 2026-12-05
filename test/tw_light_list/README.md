# tw_light_list: D-16's host build and W0 (D16-0)

The local lights' CPU path as the add-on runs it on the game's thread, transcribed (`tests.cpp`): rt_scene.hpp
`OnPointLightDraw`'s read block with the full read (`read(false)`: every record, no twin skipping), its NaN fallback
(the float sort) and key sort + unique, rt_core.hpp `AddLocalLights` (8,192, reach > 0) and `Trace`'s pick block (range
and shadows-only erase, the score, MSVC STL's `partial_sort`, the b9 constants, the reorder after an untaken call).
Built with the add-on's compiler and Release flags (clang-cl `/Ox /Ob2 /Ot /GF -flto`, no `/arch`), x64 and x86;
each call runs under the MXCSR the dump recorded. Design: `d_d16_1205.md` 3 (b), 3 (c), 6.1 (W0); the GPU side (W-A,
W-B, D16-A / D16-B) is not here yet.

- `run.ps1`: the self test (synthetic dumps of 3 scenes written in pass_dump's format; W0 must pass, a flipped b9 byte
  and a short read list must fail, M14 must be killed). It checks the reader, the pairing and the compares, not the
  transcription (its expected bytes come from the same functions).
- `run.ps1 -W0 'scene=<run folder>',...`: W0 over the game's dumps. Build the bitness of the dumps (manifest
  `pointer_bits`; another bitness is UNJUDGED).

## The dump lines (fixed names; the add-on writes them, this host reads them)

Only in a pass dump whose `RENODX_TW_PASS_DUMP_SITES` lists `rt.lights` (rt_core.hpp `DumpLights`; the site filter in
pass_dump.hpp keeps the events without host state). Values are the event's `values`, bytes its `bytes` (a copy's blob,
little endian, as in memory). Every event carries `rt.lights.frame` (the add-on's `runtime.frame`) except `trace`.

| Event | Where | Values | Bytes |
|---|---|---|---|
| `rt.lights.read` | rt_scene.hpp, at the frame's first traced light draw after the slot's Map (slot with copies only) | `frame`, `drawn_frames` (the ring's steps while the dump records: consecutive within a run), `ring` (slot), `mxcsr` (`_mm_getcsr()`), `full_reads` (twin retry frames left before the read), `order` (light_order 1 / 2), `left_out` (twin records left out) | `scale` (float, `host.local_light_scale`), `records` (the slot's bytes as mapped, `used` long), `copies` (8 uint32 a copy: offset, count, stride, layout slot, colour offset, position offset, flags (1 shadows_only, 2 streamed), falloff), `read` (the `LocalLight`s passed to `AddLocalLights`, 36 B each, the last 2 padding) |
| `rt.lights.pick` | rt_core.hpp `Trace`, the pick block, once a call | `frame`, `mxcsr`, `local_lights`, `candidates` (`lights_last` size at entry), `light_count`, `in_bounce`, `ratio` (the derived values), `tile_row`; when the block ran: `squared_falloff`, `count` | `camera` (3 floats), `range`, `glow` (floats); when the block ran: `picked` (16 B a light), `colours` (16 B), `kinds` (1 B), `b9` (257 float4, 4,112 B) |
| `rt.lights.trace` | rt_core.hpp `Trace`, after `TraceScene` | `traced` (0 / 1) | - |

The `copies` row count is the frame's light copies (`CopySubresourceRegion` calls of the light-drawing frame three
before); the profile's `light_copies` column holds the same number.

## W0 (CPU; 0 differences on 100 % of dumped frames and calls)

- **Read**: host(records, copies, scale, MXCSR) = the dumped `read`, 34 bytes a light (padding ignored). A difference on
  a frame with `left_out` > 0 is the twin-skipping read's finding: the design stops there (6.1).
- **Pick**: the calls of frame F, in order, from the host's `AddLocalLights` of frame F-1's read (none: empty), each with
  its dumped `traced` (an untaken call reorders `lights_last` for the next): `count`, `picked`, `colours`, `kinds`, `b9`
  byte-equal, and `candidates` equal to the host's list size. A frame whose calls need frame F-1 and lack it is
  UNJUDGED (counted).
- Every row prints its judged count; 0 judged is UNJUDGED, not PASS.
- **Counts** a scene: records, NaN in a position / NaN reach / reach not > 0, records with a denormal, equal-key runs
  with other bytes (and of them a falloff differing), frames over 8,192 unique, frames with twins left out, light copies
  a read, the MXCSR values at reads and picks (any not RNE without FTZ / DAZ is marked: a D16-B stop line).
- **M14** (the control): frame F's calls fed frame F-2's read (one frame late), judged only on frames where that input
  differs from F-1's; judged frames in at least 3 scenes, else UNJUDGED; caught on none = W0 INVALID.

## Dump runs (night batch; they wait for SPOI's site filter hunk)

`RENODX_TW_PASS_DUMP=<folder>`, `RENODX_TW_PASS_DUMP_SITES=rt.lights`, armed 240 consecutive frames a run
(`renodx_pass_dump_now` = `240 <label>`), 2 runs a scene, 4K, ATN's settings, Light Count 128 (one Attila run each at 32
and 64, one with Torch and Fire Shadows in the Light Bounce on). A dump run's `light_read_ms` is not judged (the dump
writes inside the timed read).
