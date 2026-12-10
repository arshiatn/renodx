# hgfix_1210 state (WIP, 2026-12-10 ~17:05)

Worktree D:\RenoDX_wt\hgfix_1210, branch hgfix_1210 from origin/hg_hab_1210 dd9eaf3e3. Junctions: external\* + build\downloads.
No code edited yet. Lane started 16:37.

## Root cause so far (evidence, not yet fixed)

- Streamline's minidump of the failed new R2 run (C:\ProgramData\NVIDIA\Streamline\renodx-tw-dlaa64\1796382719972106\sl-sha-b742680bf.dmp,
  copy in the scratchpad): access violation, "execute non-executable address 0x7ffa69fce490", called from
  nvngx_dlssg+0xdb0d = `call [nvngx_dlssg+0x71f150]` (the snippet's stored NGX logging callback; SDK 310.9.16 image matches).
- 0x7ffa69fce490 - 0x3e490 = 0x7ffa69f90000: RVA 0x3e490 of sl.common.dll 2.14.16 is `ngx::ngxLog` (the only user of the
  "[%s] %s" / "ngxLog" strings; source commonEntry.cpp:1236, registered at :1476 `info.LoggingInfo.LoggingCallback = ngx::ngxLog`).
  So nvngx_dlssg calls ngxLog of the FIRST sl.common load (base 0x7ffa69f90000); after slShutdown sl.common was unloaded
  (pluginManager.cpp:1211 FreeLibrary) and reloaded at 0x7ffa8a640000 -> stale pointer -> SL's handler -> eErrorExceptionHandler.
- nvngx_dlssg survives slShutdown after a removal (NGX Shutdown1, commonEntry.cpp:1740, does not unload it): a fresh session logs
  "[FrameGeneration] NGXInitLog:208 App logging hooks successfully initialized" (run_markers_base\sl.log:394); the base R2
  restart session does NOT (only SuperSampling re-inits, run_removal_base\sl.log:360/404) -> same surviving snippet in base too.
- Base passed by luck: sl.common came back at the same address there, so the stale callback still pointed at ngxLog.
  R-159's own device is not itself the bug; it only changed the address layout. The restart (slShutdown + slInit) is
  fragile in both.

## Fix candidates (next step: choose + implement in fg_d3d12.hpp Shutdown)

1. Keep sl.common.dll loaded across the restart (GetModuleHandleExW ref before shutdown_) so ngxLog keeps its address.
   Risk: SL_PLUGIN_DEFINE's s_init guard (sl.plugin/plugin.h:158) then skips slOnPluginLoad's re-init; sl.common's
   context (caps adapters released at commonEntry.cpp:1720 without nulling; getSystemCaps at :1958 in updateEmbeddedJSON,
   also skipped) is reused stale. Needs care / likely unsafe.
2. Other: find what holds nvngx_dlssg (sl.dlss_g's feature not released on the removed device?) and release it, or
   make the restart not need sl.common to move. To evaluate.

## Remaining checklist
- [ ] fix + build helper Release x64 0 warnings, check "RTXDI ... found" + nvapi_QueryInterface; pin exe hash
- [ ] WARP fg_initialization tests x86 + amd64 + reference
- [ ] GPU job: R2 base vs new + must-fail fg_presented > 0 AFTER reset on new + M arm unchanged; dry run; not run
- [ ] commit + push hgfix_1210; hand back
