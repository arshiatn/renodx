# Handoff (RenoDX, ATN's mods): live log

**How this file works (ATN 12-01 cleanup; 12-10 weekly cleanup hcw_1210):**
- THE plan = C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\round_notes\all_plans_1127.md (the ONE plan file): every open task (section 0
  rules, 10 / 10 (add) ATN questions incl. A-01..A-63, 11 HANDOFF audit items, 12 rows R-001..R-1782 incl. 12.13 = items the 12-10 cleanup recovered,
  13 = the Fable queue). Work from the plan; this file is only the running log of the current round.
- History: HANDOFF_ARCHIVE_3.md = this file exactly as it was at 5f0927b4d (12-01..12-10, 1,965 lines; 'H3 <line>' pointers); HANDOFF_ARCHIVE_2.md =
  this file at bf9fd581c (12-01, 27,865 lines; 'H <line>' pointers); HANDOFF_ARCHIVE.md (11-15). Plan history: round_notes\all_plans_history.md (done
  rows), all_plans_rowhistory_1210.md (old row texts + stale blocks of the 12-10 cleanup), all_plans_history_1201.md.
- Audit that made this cut: tools\tw\testbin\scratch\hcw_1210\ (10 TSVs, compact\, STATE_apply.md: every open item has a home); 12-01: scratch\hca_\.
- New hand-backs / decisions: append under 'Current round' below AND add / close the plan line, then commit + push.

## Current round (12-10 weekly cleanup -> b11)

- [ ] 12-10 ~10:50 ATN (owner: coord): b11 is POSTPONED until the Fable reviews of the b11-path rows in plan section 13 (R-1783, R-1784, R-1785, R-1786, R-1787) are done after ATN's
  Fable reset AND ATN says 'run b11'. Meanwhile as many GPU + CPU items in parallel as resources allow, ONE Opus xHigh merger per wave (merge backlog
  R-1782). ~11:00: ONE plan file only: the Fable queue lives in plan section 13 (coord_\fable_queue_1210.md is a pointer now); the implementations that
  remain wait for Fable Medium (c16p R-1597 / R-1598, SPF R-1658, leak R-1659, fill copy R-1660, Pack Warm redo R-1653, PrefetchLines fold R-1548).
  b11 = R-1542 (its compact row carries the same note).
- [ ] b11 path state at the 12-10 09:50 pause (H3 1949; owner: coord, lane T for G0 / b11; R-1542): c12c2 2fe70f071 DONE on Opus (gate 0 fail,
  rvc12c2o APPROVE 0/1/4 + rvc12c2s APPROVE, mutants 11 / 11; Fable High review = R-1783; carries = R-1666). Train 6d NOT started (R-1547 / R-1548;
  recipe: merge c12c2 onto train ad078a6e1, keep-both conflicts cpu_isa.hpp / los_lanes_test.cpp:772 / elf_sites_test.cpp:971, page fit re-run
  (expect 0xe8b of 0xf40), git revert 710b56ff9 (PrefetchLines fold), regen + selftest + gate with tests in their own build dir + add-ons + G-1546
  diff; Opus High). Lane T lt7 DONE: lt7_1210\g0_job.ps1 beb5a89b (7 starts / 56 min / 3.9 GB), 6c staged (plugin 9c79ab5d), b11_1209 b01d80cb.
  Then: G0 + rehearsal (census + sample, PerfFixCensus=1) -> c16p pins (Fable Medium, R-1786) -> control DLLs (SQ0 = revert 6357158fc, PBW) -> stamp
  -> G-1546 re-freeze (R-1546) -> backups -> b11 on ATN's word.
- [ ] BLOCKER for every probe start (owner: coord): collide_d0.py A13 hits tests\soldier_pool_test.cpp:72-73 -> files under tests\ = host test
  ('# info', no hit), then lane T's G0 dry run again (R-1667).
- [ ] after ATN's 12-10 PC restart (owner: coord): CPU Set Setter one instance with the attila64 play-exe rule; GPU chain restarts only when jobs
  are queued (R-1668).
- [ ] GPU items now (ATN ~10:50 'as many GPU + CPU items in parallel as resources allow'; owner: coord; builds / GPU jobs not during b11):
  R-1558 Reflection Reuse C1-C3 code, R-907 merge + proof, R-1590 stage 0a, R-1593 tooling.
- [ ] merges (owner: ONE Opus xHigh merger per wave): merge backlog R-1782 (branch / sha / gate per item) + helper_ab_1201 -> atn-mods R-1682 +
  PC3b R-1661 (HELD for GC9 + GC3).
- [ ] open ATN questions (owner: ATN; listed in plan 10 (add) under '12-10 cleanup'): R-1664, R-1665, R-1669, R-1681, R-1712, R-1732, R-1734, R-1745, R-1747, R-1753, R-1754; plus the A- rows still open in 10 (add).
- [ ] the 12-10 audit's H-only open items are plan rows now (12.13: R-1661..R-1782; delete offers = R-1689, installs = R-1735); work them from the plan,
  no boxes here (the plan is THE task list).

## Working with ATN
- Very short answers, short code comments. Deliver changed files as a zip in `C:\Users\arshi\Downloads` (game folder
  at the zip root). Never push upstream. ATN tests in game and sends `ReShade.log` (next to `Ryse.exe`).
- Read `docs/CXX_STYLE.md` before C++ edits (designated initializers, local lambdas, no single-use helpers).
- Build: `cmake --build --preset clang-x64-release --target renodx-rysesonofrome.addon64` (HDR) /
  `renodx-rysesonofrome_dlss.addon64` (DLSS). Bin64 holds symlinks to `build/Release` (`0renodx-rysesonofrome`,
  `1renodx-rysesonofrome_dlss`, `2renodx-devkit`).
- If the build can't write the addon (game or zombie `Ryse.exe` running), rename the old file aside and rebuild.
- Shell heredocs eat backslashes (`\0`, `\\`): write edit scripts with the Write tool, then run them with python.

## Ryse reverse-engineering facts
Moved to HANDOFF_ARCHIVE.md, "### Reverse-engineering facts (Ryse.exe, base 0x137000000, RVAs)" (RVAs, cvars,
jitter; standing facts for the RYSE MERGE round), under "## Ryse DLSS addon" in the original order.
