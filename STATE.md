# wh3so_1210 lane state (drop this file before merging)

Lane: R-954 WH3 terrain stream-output hang breadcrumbs. Branch wh3so_1210 from origin/atn-mods 98191e8f9.

## Facts found
- Terrain SO capture: src/games/twattila/rt_core.hpp ~2800-2960 (Capture, `shader.tessellated`), Flush workaround at line 2885.
- Count wait after the frame's terrain draws: rt_core.hpp ~3544-3560 (Flush + DONOTFLUSH spin, TERRAIN_COUNT_LIMIT 250 ms).
- Device removal logged by device_loss.hpp LogRemoved (line ~313), polled every 1 s by WatchLoop (non-single-threaded devices).
- Memory note: D3D11 fence Signal before draws cured the hang (acts as a flush) -> breadcrumbs use EVENT queries (no flush).

## Plan / checklist
- [ ] baseline build WH3 x64 (warning count)
- [ ] switches: RENODX_TW_SO_CRUMBS=1 (event-query crumbs), RENODX_TW_SO_FLUSH=0 (Flush off)
- [ ] build + hashes, default unchanged proof
- [ ] run script (arms A / B) + dry run, in tools/tw/test_scripts
- [ ] hand-back
