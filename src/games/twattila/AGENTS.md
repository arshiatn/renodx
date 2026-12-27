# AGENTS: Attila and the shared Total War code

Scope: `src/games/twattila`: Attila's add-on, and code that other game folders include (`#include "../twattila/..."`; grep before you change a file). Porting and features: the `tw-port-checklist` skill.

## Skip these when you work on 64-bit

Written for the 32-bit games; Attila 64 compiles next to nothing of them (`#if !defined(_WIN64)`). Kept for the 32-bit add-ons: do not move or refactor them.

- `engine_code.hpp` (Rome II and Thrones include it too), `draw_recording.hpp`, `draw_recording_sites.hpp`, `effect_update.hpp`, `effect_update_sites.hpp`, `animation_rows.hpp`, `instance_fill.hpp`, `pending_sweep.hpp`, most of `worker_pool.hpp`.
- `buffer_pool.hpp` and the part of `context_hooks.hpp` that serves it: compiled in Attila 64, never switched on there.

## Where things stand

- `dlaa_bridge.h`: the block that the add-on (writer) and the helper (reader) share. `dlaa_bridge.hpp`: the add-on's side of it.
- `rt_core.hpp`: the add-on's half of the ray tracing. `dlaa_helper/`: the helper program (`main.cpp`; `rt_d3d12.hpp` = its ray tracing, class `RtScene12`; kernels `rt_*.hlsl`, `rt_path.hlsli`; `build.ps1`).
- Test code inside the helper: blocks of `RENODX_RECORDER` (recorder, player; `rt_d3d12.hpp`, `main.cpp`) and `RENODX_REFERENCE` (reference run; `rt_d3d12.hpp`), with `rt_recording.h`, `rt_recording_layout.h`, `rt_uses.h`, `rt_serve.h`. A player's helper holds none of it: skip it when you look for a player's fault.
- `psycho_test30.hlsli`, `psycho_test31.hlsli`, `psycho_test35.hlsli`: the one copy for all games that use them.

## Lists that a new feature is written into

Most merge clashes come from here. Search these names, a forgotten one leaks a handle or keeps an old texture:

- `dlaa_bridge.h`: version comments and `VERSION`, end of `Shared`, `SharedBytes`, the asserts below it.
- `dlaa_bridge.hpp`: `PrepareOptions`, `Bridge`, `SharedSet`, `Publish`, `Prepare`, the resets in `Release` and `Prepare`.
- `dlaa_helper/main.cpp`: `keep`. `rt_core.hpp`: `GameMemory`.
- `dlaa_helper/rt_d3d12.hpp`: `enum Descriptor` and its asserts, `WriteNullPathDescriptors`, `Open`, `Close`, `UseNames`, `PLAYER_HANDLES`; for a kernel also the `*_KERNELS` lists and `build.ps1`.
- `addon.cpp`: `AttachAddon` (revision of the saved settings). `test/tw_bridge_bits`: `layout.py`, `layout.cpp`, `bits.py`.
- `test/tw_bridge_textures` makes a set with every option on and is red when a texture is missing. A new switch is on there by itself; an option that is no switch gets its values in `Values` (`everything.hpp`). D3D11 shares no format of two 32-bit channels: take four.
- A texture of the set that can't be made: the log line ends with `unmade` (`Prepare`: its format, size and error). A game's own status line takes `dlaa_bridge::StatusText()`: the helper's status knows nothing of a missing set.

## Rules for parallel branches

- Bridge version, flag bits, registers, settings revision and kernel names are given out before a branch starts, never picked at the merge.
- Add at your own place in a list; leave the neighbours' lines and blank lines alone.
- `enum Descriptor`: after an entry that stands for several views, the next one starts at its end (`NEXT = X + COUNT`). Otherwise two views share a slot, and git does not see it.
- The paths' flag word (`PATH_*` in `rt_d3d12.hpp` and `rt_path.hlsli`) is full, some bits have a second meaning by request, and `bits.py` does not check it: a new flag needs a second word.
- Splitting a file does not lower clashes by itself: git joins lines, not files.
