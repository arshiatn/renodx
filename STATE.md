# wh3so_1210 lane state (drop this file before merging)

Lane: R-954 WH3 terrain stream-output hang breadcrumbs. Branch wh3so_1210 from origin/atn-mods 98191e8f9.

## Facts found
- Terrain SO capture: src/games/twattila/rt_core.hpp Capture (`shader.tessellated`); the Flush workaround was line 2885 at 98191e8f9 (now 2946).
- Count wait after the frame's terrain draws: rt_core.hpp Trace (Flush + DONOTFLUSH spin, TERRAIN_COUNT_LIMIT 250 ms).
- Device removal logged by device_loss.hpp LogRemoved, polled every 1 s by WatchLoop.
- B8b (wh3_batch3/reports/B8b.md): fence Signal crumbs cured the hang (Signal submits the batch) -> crumbs here are EVENT queries.

## Checklist
- [x] baseline build WH3 x64: 61 warnings (TU)
- [x] switches RENODX_TW_SO_CRUMBS=1, RENODX_TW_SO_FLUSH=0 (commit 2b0ed33ad)
- [x] builds: WH3 x64 bd6a13e3, attila64 b5d61bed, rome2 x86 aa97cfe7; TU warnings 61 / 62, none in changed files
- [x] run script tools/tw/test_scripts/wh3so_1210_hang.ps1 + dry run (A/B/C) clean; test add-on + helper122 in tools/tw/wh3so_1210/bin
- [ ] coordinator runs the script in ATN's window (no game started by this lane)
