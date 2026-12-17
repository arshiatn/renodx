# Handoff (RenoDX, ATN's mods): live log

**How this file works (ATN 12-01 cleanup; weekly cleanups hcw_1210 (12-10) + hcw_1215 (12-15)):**
- THE plan = C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\round_notes\all_plans_1127.md (the ONE plan file; ATN 12-15: no other plan .md, the old
  ones start with 'ARCHIVED 12-15 (hcw_1215)' or 'DATA for ...'): every open task (section 0 rules, 10 / 10 (add) ATN questions incl. A-01..A-63, 11 HANDOFF
  audit items, 12 rows R-001..R-1900 incl. 12.13 / 12.14 = items the 12-10 / 12-15 cleanups recovered, 13 = the Fable queue). Work from the plan; this
  file is only the running log of the current round.
- History: HANDOFF_ARCHIVE_4.md = this file exactly as it was at 0853d2785 (12-10..12-15, 2,929 lines; 'H4 <line>' pointers) + at its end, from H4 2933,
  the 70 lines added 12-15 19:2x-19:5x (git 0853d2785..9c9e1896a); HANDOFF_ARCHIVE_3.md = this file at 5f0927b4d (12-01..12-10; 'H3 <line>');
  HANDOFF_ARCHIVE_2.md = this file at bf9fd581c (12-01; 'H <line>'); HANDOFF_ARCHIVE.md (11-15). Plan history: round_notes\all_plans_history.md (done
  rows), all_plans_rowhistory_1215.md + all_plans_rowhistory_1210.md (old row texts + stale blocks of the two cleanups), all_plans_history_1201.md.
- Audit that made this cut: tools\tw\testbin\scratch\hcw_1215\ (10 TSVs, compact\, hcw15_items.py, STATE_apply.md: every open item has a home);
  12-10: scratch\hcw_1210\; 12-01: scratch\hca_\.
- New hand-backs / decisions: append under 'Current round' below AND add / close the plan line, then commit + push.

## Current round (12-15 weekly cleanup, Ultra)

- [ ] 12-15 ~19:2x ATN (Ultra, no agent cap): "Let's finish these first then I tell you to continue the GPU plan": first the paused / stopped work
  and his list; the GPU plan, R-1878, the U3d implementer (R-1865), rrv-6 (R-970) and the game batches (R-1876 incl.) wait for his word (owner: coord).
- [x] IN FLIGHT 12-15 ~20:1x (owner: coord): R-907 part A MERGED atn-mods dc91ccff8 19:57 (left: branch / worktree deletes, links alone first;
  R-907); R-1863 OMM helper fix (Opus High on sdk_1214_helper -> helper 124, all four smoke parts rerun, code review, merge; M7 Tales rows + NIT #989
  before sdk_1214 -> atn-mods; R-1863); R-1867 ONE Opus xHigh check of the amendment (then apply, reruns, Nsight cost, merge; R-1867); ms35lmem
  Fable xHigh on the free API (R-1824 L5; then ONE Opus check; gates R-811); P14 NS-P14 (~30 GPU min; then the always-on fix cost to ATN; R-801);
  disk + unmerged inventory written (scratch\disk_1215\inventory.md; SAFE deletes = coord; ASK = R-1886).
- [x] NEXT (owner: coord): the independent checker (Opus xHigh, read only) + a fresh 'anything lost?' check of this cleanup, fixes from both
  (R-1879); the coord's held notes (scratch\hcw_1215\coord_pending_1215.md) go in after this commit.
- [ ] ATN's open questions (plan 10 (add) '12-15 cleanup' list): Discord v2 re-run pins (a) / (b), threads n = 2 / 3, R-1876 builds lane
  first or later (R-1876); merged branches mass delete (R-1882, list scratch\hcw_1215\merged_branches_1215.txt) + the never-merge /
  unmerged ones (R-1883); U3d dropped G6 code + 27 RR twins + W-G6a-i: keep or drop (R-1881); R-1849pt a1..a4 (R-1849); Rome II
  Hue Clip look (R-1887); disk ASK list (R-1886); R-954 Flush-off A/B (R-1890). Answered 12-15 19:39: Agility 1.621.0 OMM = (a)
  the helper fix (R-1863).
- [ ] The 12-15 cleanup moved every open item into the plan: 86 OPEN notes in 41 rows + 22 new rows R-1879..R-1900 (plan 12.14; ONE
  package each = R-1885, SmokeTransmittance = R-1880, r1862_1214 = R-1884); 87 rows compacted, 35 ticked, 81 done lines archived.

- [x] 12-15 20:2x HELD NOTES IN (scratch\hcw_1215\coord_pending_1215.md, now in their rows): R-907 MERGED dc91ccff8 + branches / worktree gone (R-907);
  R-1863 OMM fix c3b358311 + review APPROVE WITH NITS, finish round running (R-1863); R-1867 Opus check AMEND, rerun running (R-1867);
  P14 NS-P14 done, forest re-time next (R-801); disk SAFE 57.85 GB deleted + DLL hard links +339 GB C: / +56 GB D: (R-1886);
  Discord v3 redo n = 2 + five columns + legend, R-1876 builds running, batch ~01:00-02:00 on ATN's word (R-1876); ms35lmem Fable on
  the free API (R-1824). Memory: next free helper tag 125.
- [x] 12-15 20:2x cleanup CHECKS RUNNING (owner: coord): independent checker -> scratch\hcw_1215\hcw_check.md and fresh 'anything
  lost?' -> scratch\hcw_1215\fresh_check.md, both on frozen copies (after_*_e4cd.md); then fixes, then the full report to ATN (R-1879).

- [x] 12-15 20:2x DISCORD V3 PREPARED (texts_1215\discord_v3_1215.md + _main / _threads PNG + CSV; job discord_v2_1215\
  run_discord_v2_1215.ps1, dry run exit 0): 26 fresh starts (2 a cell, 3 for ctb c / d) ~131 min, 1.56 GB C:; 12-14 = drift
  check only (fresh range +- 2 sigma [OURS]); five new columns from existing logs (CPU ms, 0.1 % low, stutters > 2.5x median
  [OURS], peak RAM, load s), grouped + legend (messages 1,719 / 1,012 / 1,769 chars). d (12-14): HDR10 + CPU rows, NO ray
  tracing, no helper, DLSS off, zz_capture.addon64 loaded (test add-on players don't have). [x] a64_ab prep (Opus High):
  lb7ctbcw / lb7ctbdw WPR kinds for -WprVolley + d without zz_capture if no check needs it (R-1876). [ ] after the batch: zip
  of tables + legend + both replay files in Downloads; Sol / Caesar messages in Claude's own voice (R-1885).

- [x] 12-15 20:4x BATCH PREP (a64_ab not in git; backups .before_wprvolley_1215 / .before_sdr_1215): lb7ctbcw / lb7ctbdw WPR kinds
  (-WprVolley unblocked); zz_capture out of d (NoZz; idle cost < 1 us a frame, not d's 2.3 ms); d32 cell (both CCDs, n = 2) via the
  job's 'D32 CPU RULE SWITCH' block (test exe rule only -> All, schtasks End / Run CPUSetSetter per ATN 12-07, restore in finally +
  marker file); 31 starts ~168 min (33 / ~180 min with -WprVolley + 3.4 GB ETL on D:); PFXA control exists now (+SMK / REC ~18 min),
  CS1T / CS1P / CS1A blocked until CS1P. [x] d = the add-on's full SDR button setup (Rendering Mode SDR + preset + Output SDR, coord
  pick: Output SDR alone keeps nearly all HDR10 GPU work) being seeded (R-1876).
- [x] 12-15 20:3x CLEANUP CHECKER = FIX FIRST (scratch\hcw_1215\hcw_check.md; FIXED 21:1x, box below): MUST 1 R-1542 compact lost 'tpl step 19' + 'check
  R-1546's 3 tooling edits'; MUST 2 the 16 per-game ARCHIVED plans' prose 'not done / left / pending' lists unchecked (troy:217
  water clarity / caustics, wh1:258 Fog Strength, thrones:121 twins B pending) + the 5 C0-173 files -> one re-check row + ARCHIVED
  lines; SHOULD R-026 'nothing since v1'; NITs. Fix round after the fresh check (live-file edits, never a rebuild) (R-1879).
- [x] 12-15 21:1x CLEANUP FIX ROUND DONE (scratch\hcw_1215\fix_1215.md: one line per finding of hcw_check + fresh_check; plan_check
  1477 ids / the 2 old problems; plan diff vs .before_hcwfix2_1215 LOST 0): MUST 1 R-1542 OPEN (15) lt7 carry 6 (tbl2_names step 19
  never landed) + (16) R-1546's tooling (likely done, b11_judge.txt:48-50); MUST 2: the 16 archived per-game plans + 5 C0-173 files
  read line by line (398 items: 183 done, 75 homed, 43 moot, 97 open) -> R-1901..R-1915, headers reworded / ARCHIVED; fresh: recdi
  S-3 -> R-807, sun fog clip pair -> R-840 (33), R-1861 F2 + row text, R-846 (2), R-1623 Q1c-N5, R-828 H0, R-1874 GF8, R-1547
  T-GAIN, R-1602, R-969 / R-1819 void starts; SHOULD R-026; NITs. [ ] ATN Q R-1916 (won't-get features of the archived plans + WH3
  calls) goes into the full report to ATN (owner coord, R-1879).

- [x] 12-15 21:1x HELD NOTES 2 IN (scratch\hcw_1215\coord_pending_1215.md 'Held 20:46', now in their rows): helper MERGED helper_ab_1201
  28c665def, helper 125 BC36447C all smoke parts PASS, hab_merge_1213 junctions -> sdk_1214 externals (R-1863); R-1867 review APPROVE
  WITH NITS, fix round + 2-version BLAS running (R-1867); PFXA + CS1P staged, SDR seed done, batch 34 starts ~207 min + M7 b (R-1876);
  ms35lmem FAIL stands (Fable + Opus), ATN's pick (R-1824 / R-811). Memory: next free helper tag 126; free API ~$5.21 left.
- [ ] IN FLIGHT 12-15 21:1x (owner: coord): R-1867 fix round (R-1867); the full report to ATN (R-1879).

- [x] 12-15 21:2x P14 forest re-time alone = PASS (-0.084 ms; the first +0.089 ms REVIEW was contention); costs for ATN: T0nb +0.01 ms,
  city lmem +0.15 MB; merge on his ruling (R-801). ATN 21:2x: 'give me every question then I decide everything' -> one numbered
  list of every open ATN question (3 Opus readers, coord merge) (R-1879).

- [x] 12-15 22:0x ATN's question list SENT (scratch\hcw_1215\q\atn_questions_1215.md + merge_map.tsv: 381 reader lines -> 29 Q + Q30 (350
  merged branches), 75 looks after both plans, 198 closed by rules / earlier answers, 15 unsure); [ ] his answers -> rows (R-1879).
- [ ] R-1867 round 2 fdb5084dc: Fable xHigh cache-judge check (free API r1867cj) -> ONE Opus check; delta review; cost re-run; then
  test merge into helper_ab_1201. Next game batch: + WH3 drawn-grass key check (~2.5 min, designs\r1867_ingame_check_1215.md) (R-1867).

- [ ] 12-15 22:0x ATN is gaming: GPU jobs held. R-1867 cost job on 31987720 stopped at 22:05 = VOID (kept, r1867g_* + VOID.txt);
  ready on a quiet PC: cost_job.ps1 -FixHelper tw_dlaa_helper_fix3 -Scratch r1867g_ -Prefix r1867h_ -FirstSight -TimeoutS 240 (~4 GPU
  min + ~14 min tables, 1.4 GB C:), then cost_table.py ... r1867h_ (designs\r1867_fix_1215.md 9.8) (R-1867).

- [ ] 12-15 22:1x R-1867 round 2 delta review = APPROVE WITH NITS (designs\review_r1867_fix2_1215.md); round 3 (recorder used_frame,
  place_dlls try/finally, NITs) running before the held KAT + cost chain; owed: NIT 3's two HLSL comments (rt_scene.hlsli:239,
  rt_reference.cs_6_5.hlsl:294) in the next HLSL round (owner: coord) (R-1867).
- [x] 12-15 22:1x HARD-LINK SAFETY (review finding: PS 5.1 Copy-Item -Force writes THROUGH a link into the read-only master):
  memory note corrected; agent checks the 36 masters vs journal.tsv, finds risky stagers, guards them, adds
  disk_1215\hardlink\check_masters.py for every pre-batch check (owner: coord) (R-1886).

- [ ] 12-15 22:2x R-1867 round 3 DONE ab2f53d40 (pushed, not merged): helper fix4 40A57749 (0 warnings), CPU self-tests 48 / 48 + 12 / 12 +
  place_dlls safety 11 checks. READY on a quiet PC (one chain, ~7 GPU min + 14 CPU min, 1.4 GB): powershell -NoProfile -ExecutionPolicy
  Bypass -File D:\Dev\renodx\.claude\worktrees\r1867_1215\test\tw_r1867\gate_chain.ps1 (KATs, then cost if both judges clean); then the
  Fable cache-judge ruling (r1867cj) + ONE Opus check, then test merge into helper_ab_1201 (owner: coord) (R-1867).

- [x] 12-15 22:3x HARD-LINK SAFETY DONE (scratch\disk_1215\hardlink\safety_1215.md): 36 masters = journal sha256, read-only, 0 bad;
  20 job stagers guarded with hl_guard.py (backups .before_hlguard_1215); coord added Everyone DENY (WD,AD) on the 36 masters (tested
  first: -Force copies now fail, deletes / new links work; undo icacls /remove:d *S-1-1-0, list masters_acl_1215.txt). [ ] every game
  batch: python -I ...\disk_1215\hardlink\check_masters.py first (owner: coord) (R-1886).

- [ ] 12-15 23:3x R-1867 cache judge: Fable AMEND + Opus AMEND applied (87c8e2055, judge A5B5B52B, 26 / 26), diff check MATCH; post-data
  stricter C2 clause named to ATN. READY on a quiet PC: gate_chain.ps1 (KATs fix4 40A57749, then the cost gate; exit 0 = merge
  requirement holds), then test merge into helper_ab_1201 (owner: coord) (R-1867).

- [x] 12-16 00:3x ATN answered all 30 (scratch\hcw_1215\q\atn_answers_1216.md; recorded in the plan, q\answers_applied_1216.md; new rows
  R-1917..R-1922; Q8 rule in section 0 (add)); memory: API jobs capped at credit left minus $1, runner refuses -NoCap (ATN 12-16).
- [x] 12-16 00:3x R-1867 gate chain on fix4 PASSED (P1 -1.892 ms, P2 -0.566 ms, 8 / 8 gate rows); branch deletes DONE (358 origin /
  362 local, 0 errors; R-1921); NVIDIA + Sol drafts and the Q7 / Q10 / Q11 / Q14 / Q24 answers sent to ATN (R-1917, R-1918, R-1922).
- [x] 12-16 00:34 GAME BATCH STOPPED 00:38 on ATN's word (agents were running; reruns fresh, see below). Was: Discord v3 -WprVolley (34 starts + 2 WPR, ~3.6 h, pid 15756, run_20261216_003452),
  then R-1863 M7b Tales + R-1867 WH3 key check; after it: R-1867 merge (helper 126 + smoke), disk deletes per Q28 (R-1920), Discord
  zip + packages (R-1885), then the GPU plan (R-1878, R-1865, R-970) (R-1876).

- [x] 12-16 00:5x NVIDIA reports POSTED (NVIDIA/nvapi#33, NVIDIA-RTX/OMM#103, NVIDIA-RTX/SHARC#10, Streamline #86 comment); forum 5-7 wait
  for ATN's NVIDIA forum login in the browser pane (R-1917). Sol record fixed: only the 12-09 sort note reached Sol and he answered;
  v1 / crash log / 5 questions never sent -> a first send in Sol's package (R-1918). Q10 park, Q11 go / later / answered, Q14 picks,
  Q24 backup on the Desktop (R-1922 done).
- [ ] 12-16 00:5x NEXT (owner: coord): when the R-1878 + R-938 design agents hand back: check_masters, Discord v3 -WprVolley fresh (no agent
  during it), M7b Tales, R-1867 WH3 key check; then R-1867 merge (helper 126), P14 merge, disk deletes (R-1920), Discord zip + packages
  (R-1885); then the GPU plan: unified PT + PT DI + RT / PT first, parallel within the RAM floors (R-1876, R-1865).

- [ ] 12-16 00:58 GAME BATCH RERUN STARTED (owner: coord; ATN: no agent of any kind until it ends): Discord v3 -WprVolley, WMI pid
  29148, run_20261216_005840, ~219 min of starts (36 + SMK for PFXA / CS1P); check_masters 36 / 0 bad; R-1878 + R-938 designs done
  (D\d_r1878_1216.md, D\d_r938_1216.md; reviews after the batches); forum reports skipped (ATN). Then M7b Tales + R-1867 WH3 check.

- [ ] 12-16 01:0x ATN asleep; wants the report + ALL questions ready ~08:25 (owner: coord; one-shot check-in 08:07). Night order: the batch
  (to ~04:40) -> M7b Tales + R-1867 WH3 key check -> agents: R-1867 merge (helper 126 + smoke), P14 merge, disk deletes (R-1920),
  Discord zip, Sol first-send draft (R-1918), R-1878 / R-938 reviews, GPU plan unified PT + PT DI first (RAM floors). No PC restart.

- [x] 12-16 04:02 Discord v3 batch DONE (run_20261216_005840): 30 Discord starts + 2 WPR valid; SBD32_r1 INVALID (check bug: line d keeps
  logical 12-15, so -GameAffinity 0xFFFFFFFF read 0xFFFF0FFF) -> d32 skipped; PFXA refused (order bug: all gates first, F12 reads the
  newest smoke = CS1P's) -> R-1876 rows skipped; dv2_read crashed ($first clobbered $FIRST). Fixed (.before_fix_1216): d32 without
  -GameAffinity, gates per row, -OnlyCells; tables rebuilt (dv2_cells.tsv, 18 cells).
- [ ] 12-16 04:05 RERUN (owner: coord): -OnlyCells SBD32,CTBD32 + the 4 R-1876 rows, pid 36884, ~1 h 45 min; then M7b + R-1867 WH3 check.

- [x] 12-16 05:5x Game runs DONE: Discord v3 all valid after reruns (30 + 2 WPR + 4 d32 + 4 R-1876 controls; 4 script bugs fixed, one
  post-data validity change named to ATN; R-1876); zip Downloads\attila64_discord_v3_1216.zip. WH3 patched by Steam 12-09 (buildid
  27229048): R-1867 key check not run, new row R-1923. M7b Tales not run (needs computer-use grant = ATN awake).
- [ ] 12-16 05:5x AGENTS (owner: coord): helper merge R-1867 + P14 -> helper 126; U3d brief + judge (R-1865); S8 PT DI wiring (R-807);
  Fable checks of R-1878 / R-938; disk deletes R-1920. Report + all questions to ATN at 08:25 (check-in 08:07).

- [x] 12-16 07:0x Done since 05:5x: R-1878 J0 (PARTIAL: R-1856 FAIL words + fixB void, harness told RR an unapplied jitter; same mismatch in
  R-969 / R-970 harness plans) + rev 2 (36e264cd); R-938 rev 2.1 (a36c4bfa) + pre-trace (+0.15-0.18 ms in game, first hit); R-1815 design
  (b8e82c77); S8 key review (2 MUST, 9 SHOULD); rrv-6 stage 0 (R-970); U3d judge Fable check (9 MUST); new row R-1924 (gpu_trace Agility 621).
- [ ] 12-16 07:0x AGENTS (owner: coord): S8 fix round (R-807); Fable check R-1815; Fable delta check R-1878 rev 2 + harness switch / judge
  wrapper / dry run; Opus check of the U3d judge ruling (R-1865); rrv jitter check (R-970). Report to ATN 08:25.

- [x] 12-16 07:5x Night done: R-1878 rev 2.1 + correct-jitter harness + dry run ALL HOLD (part B waits for ATN); R-970 rrv-J0 rerun (judge
  re-anchor = ATN Q); R-938 rev 2.2; R-1815 rev 2 (both endings; ATN Q-A before code); S8 code done (b00b43c9c, reviews OK, builds + gates
  pass); U3d judge fix round 412efe38e (339 self-tests). Report + 33 questions sent to ATN: tools\tw\testbin\scratch\coord_1216\ATN_report_1216_0825.md.
- [ ] 12-16 07:5x OPEN (owner: coord): ATN's answers; U3d readings re-check + brief text edits (agent running); next game batch on ATN's word;
  helper 126 install at round end; D938 rev 2.2 B-1 text vs R-1815 9.0 cross-check.

- [x] 12-16 09:2x Since ATN's 'please continue': R-1815 (a) coded (r1815_1216, byte gate PASS, P-1 5 / 6 PASS, X1 mask = ATN Q 36); U9-0 bridge
  (u9_0_1216, review CHANGES, fix round running); U3d judge 021e1041b (398 tests); R-1876 analysis (ATN Q 34-35); R-938 rev 2.3; R-1815 rev 2.1.
- [ ] 12-16 09:2x U9-0 M4 (owner: U9-0 implementer, after the rebase onto R-1815 + R-938): factor the bridge's RAB_PathTrace copy of
  PathRadiance / LocalLight / TorchLight into shared pieces (tagged [OURS, temporary copy] until then); hybrid headers stay byte-equal.

### 12-16 09:4x coord: ATN's 09:3x answers in work

- [ ] Answers recorded: S\coord_1216\atn_answers_1216_0930.md; plan notes on 14 rows; U3d brief section 12 (864e7fc7). Owner: coord.
- [ ] GPU go sent: R-1878 part B / C / A (harness agent), R-970 judge re-anchor (copy of the judge, rrv-J0 anchors), R-1815 P-1 re-judge with the box-geometry mask + B-1..B-4 + add-on row removal on r1815_addon_1216. Owner: those agents.
- [ ] New agents: R-938 code on r938_1216 (from r1815_1216; GPU on my go), TOOL-1 gpu_trace -D3D12Dir, R-1876 masked L-3 + WPR pair batch step + ETL prune, Attila-only batch prep (S\batch_attila_1216, NOT started; ATN 09:3x later: in-game only what code / Nsight / refs cannot verify), Fable ruling on U3d step-2 items (then one Opus check). Owner: coord.
- [ ] U9-0 fix round done: origin/u9_0_1216 1fe17113f (M1-M4 + SHOULDs; H PASS; smoke runs). Rebase onto R-1815 + R-938 + M4 factoring + HitLight reads CacheReach: after both land. Owner: coord.
- [ ] Non-Attila in-game batches (A-29, R-1923, M7b) wait until the GPU + CPU plans are done (ATN 09:3x). Owner: coord.

### 12-16 10:4x coord: results, accidental stop, new rules

- [ ] ATN stopped every agent by accident ~10:24; five restarted as new agents from their files (R-1815 B-3 + rest, R-1878 2', Opus check of the U3d ruling, R-938 build, S8 census). Owner: coord.
- [ ] R-1878: Q10' YES-SS -> 6.4 + 2' + reset-96 + F-B1: patch lives in RR history (H3); ours' fixed 4-frame XOR breaks RR 3.5 but every official arm reads WORSE whole frame; F-B12 not default (R1878-4). PT-reference level check, then ATN's close / keep question. 19.4 GPU-min. Owner: coord.
- [ ] R-970: re-anchored (ED40D0B5 -> BB725252): route L + white route open; QE -> froxel. Owner: coord.
- [ ] Froxel research: newest Remix rebuilt its fog 2025-26; no NVIDIA SDK does fog. ATN: U6f goes ahead on the 2025+ Remix form, far fog = both arms. U6f design agent running. Owner: coord.
- [ ] ATN rules 12-16: designs = Opus writes + one Fable check + assumption dry run; GPU questions in Nsight (S8 timing -> Nsight); newest Remix only, SDK default first; batch trim. Remix audit, S8 Nsight design and batch trim agents running. Owner: coord.
- [ ] NVIDIA RTR papers: 156 read, 16 HIGH / 22 MED (S\coord_1216\nv_rtr_papers_1216.md); five deep reads running (splatting, tex LOD + hashed alpha, flicker metric, MCMC / conditional, samplers + LOD UVs). Owner: coord.
- [ ] R-1924 gpu_trace -D3D12Dir DONE; R-1876 follow-up DONE (J13 PASS, WPR pair step ready, 5.2 GB ETLs pruned). Owner: coord.

### 12-16 10:4x ATN: running agents finish; then deep reads + audits only

- [ ] ATN (10:4x, on a 90-min train): "let the current subagents keep working, save handoff and plan then and only work on the deep read and audits for now ... I can tell you later to continue the GPU plan later again". So: running agents finish their current step (R-1815 B-tests, R-938 build to 'ready for GPU', S8 census + batch trim, S8 Nsight design, U6f design, Opus check of the U3d ruling); NO new GPU-plan step starts (R-938 GPU tests, U9-0 rebase, R-1878 PT refs, U3d judge round, batch start) until ATN says. Work now: the five paper deep reads + the Remix audit, then one paper-to-plan map. Owner: coord.
- [ ] Open ATN questions: R-1878 PT refs first (~5 GPU-min) or close; batch start after trim; Q-S2-1 / Q-S2-2 after the Opus check. Owner: coord.

### 12-16 10:5x coord: U3d Opus check, MCMC deep read

- [ ] Opus check of the U3d step-2 ruling (designs\opus_u3d_step2_ruling_check_1216.md 58ce0bc8): 7 AGREE / 6 AMEND / 0 REJECT. New MUST N1 = code fix C4 (contact shade from the ray start on both sides) before any equivalence data; J-e MUST, kind-10 cell, converter FP16 step, [OURS] 30 texts. Waits for ATN's GPU-plan go. Owner: coord.
- [ ] ATN Q-S2-1 (module depth, pick a) / Q-S2-2 ([OURS] 30 ray start, pick a) asked 10:5x. Owner: ATN.
- [ ] Deep read MCMC / Conditional ReSTIR (S\coord_1216\deep_mcmc_conditional_1216.md): MCMC = LATER conditional U9n arm (T1-T3); Conditional = NO; RR boiling-filter note for the next U3d / U9n design round (R-1865). Owner: coord.
- [ ] Ray cones (LATER, look call for ATN) / hashed alpha (NO) deep read done; alpha-test 'gap' was wrong (RTXPT also reads mip 0). Owner: coord.
- [ ] R-1878 PT refs (3.9 GPU-min): whole frame F-B12 closest by 1.75 pp of ~19 %; near ground ours closest (0.1 % vs 1.1 %); the reference misses the feed's far light (ranges 10 m / 2 m). Pick: keep ours. ATN asked. Check other PT-ref judges for the same far-range blind spot. Owner: coord.
- [ ] Flicker metric TED = ADOPT as one shared reader (new bars + prints only); waits for ATN's ppd + frame-rate picks, the paper's units and CPU checks on the kept u0 frames. Volumetric papers: no change to U6f's method, edits sent to the U6f design agent. Owner: coord.
- [ ] Remix audit done (23 items, 0 old-over-SDK picks): U6f grid = Remix presets (Ultra 1/4 x 48), camera-cut reset, cap 2, 128-frame only -> sent to the U6f design agent; R-323 order-free matching when it un-parks; docs-page cites -> code lines. Owner: coord.
- [ ] Paper-to-plan map done (S\coord_1216\paper_plan_map_1216.md): 15 verdicts in pick order + sweep / audit notes on R-1835, R-1863, R-804, R-856, R-1865. ATN asked: flicker ppd + frame rate. Owner: coord.
- [ ] R-938 ready for GPU (5d871c432, B-H PASS, bars 3100B463, judge 143299A8, ~116 GPU-min); waits for ATN's GPU word. Owed: judge check (Fable + Opus), B-4 harness switches (merge gate), B-6 reader. Owner: coord.

### 12-16 11:1x ATN answers + R-1815 / S8 results

- [ ] ATN 11:1x: Multi-layer Splatting + hashed alpha PARKED for after the GPU plan; Q-S2-1 = (a) default + lower values for weaker PCs on every RT / PT row; Q-S2-2 = read first (agent running), (a) if the official start still leaks, tell ATN either way; R-1878 = (b) matched far-range ref first (agent resumed); flicker frame rate explained, rate + ppd open; batch start: ATN later. Owner: coord.
- [ ] R-1815 B-tests done (results file); ATN asked: forest +0.25 ms bounce pass (pick accept), reflections after RR switch + ~5 GPU-min (needs GPU word). Merge after answers. Owner: ATN, then coord.
- [ ] Batch NOT ready: Agility 619 in the helper stage vs helper 126's 621 -> fix agent running; S8 timing design 5cee87ce (N-DI old PASS void) -> Fable check running, then P0 / P2 / P1. Owner: coord.
- [ ] U6f design f9d81954 done (Remix presets, camera-cut reset, 128-frame); Fable check running, then the assumption dry run; ATN's U6f questions after the check. Owner: coord.
- [ ] ATN 11:1x: every plan in all_plans -> paper rows R-1925..R-1939 added as section 12.15 (NOW / GPU-plan slot / PARKED after GPU + CPU), 2.14 index + section 7 order line; R-955 suggested up into unified PT step 2; plan_check 1500 ids. Slots = suggestion, ATN to confirm. Owner: ATN.
- [ ] R-1878 (b): the far gap was the reference's light model, not range; same_route matches the far region; ours 8.4 % dark whole frame vs the matched reference. Test-row checks failed as written -> stopped; ATN asked: run the 3 arms (~1.5 GPU-min) with the 2 checks named as deviations. Owner: ATN.
- [ ] ATN 11:1x: R-1815 forest cost accepted (fix); reflection switch + after-RR measure go (R-1815 agent resumed), then coord merges; flicker ppd 66 + fixed 60 Hz (coord pick on ATN's screen data). Open: R-1878 arms on same_route, paper slots. Owner: coord / ATN.
- [ ] ATN 11:2x: R-1878 arms on same_route go (agent resumed); paper slots confirmed -> NOW rows started: R-1925 flicker reader (CPU), R-1927 text fixes; R-1926 waits for the next U3d round. Owner: coord.
- [ ] ATN 11:2x: running agents finish, then the Attila batch runs (no agents during it), then the GPU plan resumes. Owner: coord.
- [ ] R-1878 arms on the matched reference: F-B3 closest (-6.93 % vs ours -8.40 %), F-B12 / F-B1 farthest; F-B3 = look A/B (1.32x flicker); NEW R-1940 hybrid GI dark bias 7-10 % (GPU plan, after the batch). ATN asked. Owner: ATN.
- [x] R-1927 text fixes DONE (unified_pt, critic, nvg_report row 41, d_rrb, smoke design; Remix cites -> 2b11a1a code lines; stale facts). Owner: coord.
- [x] R-1941 Q-S2-2 A/B on ATN's two street recordings (ours vs NVIDIA's ray start: leak count + Nsight cost) after the batch; if official leaks: park + watch newer SDKs. Owner: coord.
- [x] R-1815 merged: helper_ab_1201 -> acc95e6da, atn-mods e4de5c7d0; branches + worktrees deleted. LEFT: ATN's look on the after-RR reflection clips (looks round). Owner: coord.
- [ ] S8 timing Fable check: 6 MUST (decision rule, G3 frames, recorder twin Agility, self-tests, tags); G3 likely ~0.4 ms vs 0.10 bar; S8 riders move to the next batch. R-1940 -> re-read R-1878's 4 arms after the fix (ATN 11:2x). Owner: coord.
- [ ] U6f Fable check: 7 MUST (visibility reuse not RTXDI's, cell-centre pick loses light, dark bias unstated, camera cut 1 frame late in game, depth offset units, equal time, lag bar unmeasurable) -> v3 text pass after the batch; U6f questions after v3. Owner: coord.
- [ ] R-1925 TED reader built (a24819fb), self-test PASS, print only: within-scene only (no adaptation), paper vs code alpha / beta mismatch, pair form not worst case; ATN asked: stimuli.mat download (230.8 MB), pair vs video cube; ColorVideoVDP (MIT, HDR-aware) as the next compare. Owner: ATN / coord.
- [ ] Batch run_20261216_114425: R1876 ok (42.0 min), PDCONF ok (56.7 min), CUT 4 rows exit 0 (18.4 min), then a FALSE safety stop 13:41: 48 WER 1001 'LiveKernelEvent' re-sends of OLD queued dumps (11-05..12-14) at 13:31:06; no new LiveKernelReports, no nvlddmkm / 4101, no App 1000. Guard-Why now skips a LiveKernelEvent whose dump predates the step (.before_wer, tested 48 -> 0 kept, new dump / game crash still stop). Rest restarted 13:46 as run_20261216_134642 (-From S4: S4, WATER, F16A6, S8CENSUS, S8SMOKE). After it: judge R1876 / PDCONF / CUT, stimuli.mat download (ATN yes), report. Owner: coord.
- [ ] Batch rest run_20261216_134642 DONE 14:37: S4 / WATER / F16A6 (judge PASS, A6 apply 0.2516 ms) / S8CENSUS / S8SMOKE all exit 0; end checks clean (pins, ATN's files, no game left). Judges running (12-16 14:4x): CPU timing (R1876, PDCONF, R-838 G-E1) -> S\coord_1216\batch_judge_1216\cpu_timing.md; CUT / S4 / WATER / F16A6 -Check players -> cut_s4_water_f16.md; S8 census + smoke -> s8.md. Owner: coord.
- [ ] GPU plan resumed (12-16 14:4x, ATN 11:2x 'after that we continue'): U3d step-2 code round (C4 / J-e / kind-10 / FP16 / [OURS] 30) on new branch u3d_c4_1216; U6f v3 + assumption dry run (d_u6f_1216_v3.md); R-938 judge check by Fable (fable_r938_judge_check_1216.md, Opus check after); R-938 B-4 harness switches + B-6 reader (+ rebase as r938b_1216); R-1940 bisect + R-1941 recording check (S\coord_1216\r1940_bisect). S8 design fixes M1-M6 wait for the S8 judge. Owner: coord.
- [ ] stimuli.mat downloaded (D:\RenoDX_refs\ted_stimuli_1216, sha 2d992bd5 as expected); MATLAB 7.3 / HDF5 needs h5py (pip) -> ATN asked. Owner: ATN.
- [ ] Judges DONE (15:0x, coord_1216\batch_judge_1216\): R1876 PASS (G-4 10.74 vs 12.41 ms/tick, G-5 2.30 vs 3.54; G-6 INVALID no c9c); PDCONF KP0 keep ON, HOFF stays ON (off arm decided slower), LOS1 stays Off; R-838 G-E1 UNJUDGED (no Ref split-off ABBA pair, no reader); CUT INVALID (runner bugs: lost keys, minimap click, G3 no campaign; G1 FAIL pending evidence) -> fix agent running (cut_fix.md); S4 PASS; WATER PASS; F16A6 PASS + players check OK; S8 census b-h PASS + smoke PASS but NOT mergeable (ATN [D2] day1 yes / no, 3 unjudged parts, Nsight G1-G3 owed; depth copy 0.076-0.083 ms vs G1 0.07). Owner: coord / ATN.
- [ ] E10 hand-over FAIL on 9 a64_ab starts = stale check (add-on turns hand-over on after the plugin's init line); fix queued to the CUT fix agent (one writer for a64_ab). Owner: coord.
- [ ] (15:1x: RE-PINNED to byte copies in D:\RenoDX_refs\golden_w3r_1216, entries 1 / 3 same, entry 2 recapture owed next game batch; words unchanged) W3R golden dump ab_runs\20261125_084234_AB DELETED 12-16 05:22-11:45 (not in Recycle Bin, no delete in this session's transcripts): every B-GOLD fails closed (blocks flips only). Agent tracing consumers / copies / re-pin (golden_w3r.md). Owner: coord.
- [ ] R1876 ETLs (3 files, 4.4 GB, D:\RenoDX_WPR\attila_wpr_20261216_1145/1202/1220*) KEPT until R-838's reader says it needs no ETL; then prune by exact name. F16A6 dump D:\RenoDX_runs\f16g_1213\dump_20261216_135800_A6 (1.8 GB) judged + checked: may go. Owner: coord.
- [ ] U3d code round landed (u3d_c4_1216 6e428bdd9, u9_0_1216 ff'd + pushed); judge author + job author running; then Fable delta check of the judge, re-pin, 7 builds, K job ~22 GPU-min. Owner: coord.
- [ ] NEXT Attila game batch (prep now, start on ATN word): CUT re-run (fixed runner, 4 starts ~21 min) + golden entry 2 recapture + S8 riders / B64P-s8drec (R-1919) + R-838 G-E1 off-arm ABBA pair + S8 night1 DI pixel count / paused dictl A/A pair if a reader exists; update the 4 a64_ab pins (a1169436 -> e5130d05 / dd8bef29) first. Owner: coord.
- [ ] 15:4x: R-1940 follow-up: S0 = harness hidden test solids (not game), arms on valid starts: ours stays default; spatial Basic fix r1940_basic_1216 54551a45c (+0.185 ms pass, reported to ATN), final 4-arm re-run + Balanced tooltip (r1940_tip_1216) running, then merge to helper_ab_1201; game-recording hidden-solid census running. R-938: Opus check done (5 AGREE / 4 AMEND), judge-fix round running (single writer; sun 30 [OURS] + twin-row mask for B-4). U3d: judge 419345b28 + job round done, Fable delta check running, then re-pin + K job. Owner: coord.
- [x] 16:0x: R-1940 DONE: Basic fix merged (helper_ab_1201 54551a45c, +0.185 ms pass, gain under Near +0.25 / +1.10 / +0.20 pp), tooltip merged (atn-mods c5f8476a2), game census found no hidden solids; R-1878 final: ours stays default. Owner: coord.
- [ ] F-B3 look A/B (R-1878; r1940_arms_* lab worktrees kept, 2.5 GB) in the looks round. Owner: ATN.
- [ ] 16:3x: R-938 GPU run STARTED 16:37 detached (pid 40540, run_r938_gpu_1216.ps1 on r938c_1216 0edc5dfd1 = r938b on helper 54551a45c; 17 builds re-pinned, byte gate only R-1940 headers; ~131.5 GPU-min + 8.4 if B-3 recheck, ~43 GB; B-7 skipped = BLOCKED, needs helper control build) -> progress r938_1216\gpu_run_1216\progress.log; judge after. U3d delta fix round (single writer) running: fixes + pre-pin reads + re-pin + K job. Owner: coord.
- [ ] 18:0x: R-1885 / R-1925 / R-1871 / R-039: ATN 12-16 evening asks DONE: h5py installed; TED switched to the paper constants (stimuli check PASS); Discord v3b zip (legend PNG); Sol + Caesar texts v2 + Sol zip (Downloads, measured plugin + new README + LICENSE + tables); Caesar F8 fixed + zip (Downloads, tags scrubbed); report S\coord_1216\atn_report_1216_eve.md sent. Waiting on ATN: 7 questions. Caesar send waits for the in-game F8 check. Owner: ATN / coord.
- [ ] 18:0x: R-1885 next Attila game batch adds Caesar F8 check (back up attila64\plugins\perffix64.dll, copy build\a1_f8\perffix64.dll, HDR start, F8, screenshot + log line "F8 panel ... ready over the game's frames", restore; plugin PerfFix rows off). Owner: coord.
- [ ] 18:0x: R-1865: U3d K job ran (k_run.md): B9 13 PASS / 1 FAIL eq est (bridge +1.7-2.7 % brighter than twin in kind 8 box tiles, seeds 8-15 same); root-cause agent running -> u3d_c4_1216\est_rootcause.md. Owner: coord.
- [ ] 16:5x: R-938 GPU run B2 stop root-caused (junction 4,416 < 10,000 floor); resumed pid 7832 -From B3 -Hold B2n; after it ends: apply the B-2 band ruling (fable_r938_b2_junction_1216 + Opus A1-A4), CPU re-judge B-2, then B-2n (~210 GPU-s). Owner: coord.
- [x] 18:1x: R-827 / R-970 / R-838 / R-1885 / R-1871: ATN answered the evening questions: all picks except Q4 (Sol / Caesar texts: still reading) and Q7 (next game batch: he tells). ATN plays games tonight from ~21-22h: then no GPU jobs, max 2 build / test agents, until he says done. Owner: coord.
- [ ] 18:1x: R-938 run after resume: B4 PASS; B6 INVALID (judge floor: 32-52 % of seen receivers with a non-zero C bounce, "grid read wrong?"); B1_rest INVALID only from n1 census over_fp16 on candidate_m2 (float32 statistic; Fable ruling running -> designs\fable_r938_n1_census_1216.md); c4 / c5 need MORE replicates (R 3). Finisher agent: B-2 band ruling, B-6 root cause, re-judges, GPU follow-ups before 21h. Owner: coord.
- [ ] 18:2x: R-1865: U9n MUST write Path-Traced Ambient own_sky (rt_path.hlsli:1961) or keep PathTraceTexel once its module host replaces it in the player frame (est_rootcause.md: else open-sky brightening beside occluders). Est fix (test-only lab kernel) + K re-run agent running. Owner: coord (U9n design).
- [ ] 18:4x: R-1885: ATN 18:3x: FrameBridge = just turn it off -> add-on writes upscaling=0 in Sol's settings.txt while our DLSS helper is installed (agent fb_off_1216 running; merge after review). Texts v3 (Sol 1880 / Caesar 1579 chars: no credit ask to Caesar; Caesar told our plugin already writes A1 over 7.7.1 and steps aside on other versions). Caesar zip credit line removed (sha d396f860); Sol zip README + crash section (sha d29be94a). Owner: coord.
- [ ] 18:4x: R-1885: keep the PDB of every shipped plugin / add-on build (crash dumps from players need it); measured build PDB: S\prediscord_1214\b1\final_3531359c\renodx_attila64.pdb. Owner: coord.
- [ ] 18:5x: R-1885: ATN 18:5x: the 12-07 crash goes in Sol's zip (crash_1.3.56: dump + log; 1.3.56, no PerfFix, no plugin; sound code Attila+36ff893, call chain via the PerfFix / Sound Guard spot) + a crash paragraph in Sol's text (v4, 1989 chars). Sol zip sha 00a4f760 (1,032,286 B). Copy-ready texts: Downloads\Sol_message_20261216.txt / Caesar_message_20261216.txt. ATN sends everything when back home (after his OK on the texts). Owner: ATN.
- [x] 18:5x: R-1926 DONE = conforms (boiling filter ON 0.2 = official ReSTIR GI default, RR-blind like NVIDIA's samples; U9n takes the whole ReSTIR PT RR set if its reservoirs become PT-shaped). ATN 18:5x: paper designs may be Fable xHigh writes + one Opus check + dry run. Owner: coord.
- [ ] 18:5x: R-938 finish round done (finish_1216.md): B-2 NAMED 14/16, B-2n NAMED 6/6, B-1 R4 done (INVALID only n1); n1 Opus check running; B-6 floor + B-7 spec Fable ruling running (designs\fable_r938_b6_b7_1216.md) then Opus check, then B-6 re-judge (reader) + B-7 build / run after ATN's games. Owner: coord.
- [x] 18:5x: R-1885: FrameBridge auto-off MERGED (fb_off_1216 5fa6f42d7 -> atn-mods 83ca9caf8; addon64 + addon32 + tw_start_files PASS; worktree, local + origin branch deleted). Open check (next game batch or S28 source): whether Sol's S28 start window rewrites settings.txt at start (worst case our write has no effect and the old warning shows). Owner: coord.
- [ ] 18:5x: R-1885: next Attila game batch adds a FrameBridge check: with our helper installed and upscaling=1, start once, confirm settings.txt reads upscaling=0 after the start and FrameBridge is off on the next start (does S28 rewrite settings.txt?). Owner: coord.
- [x] 18:5x: R-1865: U3d / U9-0 K job PASS after the est fix (u9_0_1216 + u3d_c4_1216 171636e2c, test-only lab kernel runs PathTraceTexel; B9 14 PASS / 0 FAIL; eq est 24/24, worst 0.39x; bars text-only post-data change 8EF8D4BE named to ATN; estfix_round.md). Owner: coord.
- [ ] 18:5x: R-1865: MUTANT_REPLAY_SEED also saturates the light class (95 paths; k_run.md 7.2): design question for the next U9 judge round (control word unaffected). Owner: coord.
- [ ] 18:5x: R-1865: bytes job probe builds still at 6e428bdd9: rebuild with -Only probe_u9_0,probe_mutpr,player_u9_0 before the bytes job runs on 171636e2c. Owner: coord.
- [ ] 18:5x: R-1865: R5: the whole U9-0 K job re-runs after the rebase onto hab with R-1815 + R-938 (R-938 waits for B-7 + ATN's B-3 call). Owner: coord.
- [x] 18:5x: R-938: n1 census ruling Opus check = APPROVE WITH AMENDMENTS (A1 guard 65488 not 65504: float32 rounding at one clipped frame; A2 NaN tests, candidate_mean never censused; A3 prose pins bars_gpu.md:24 + r938_ref_job.ps1:21, r1815_ref_job.ps1 stays unpinned; A4 byte-repeat sha list; A5 one-sided; A6 counts; designs\opus_r938_n1_census_check_1216.md). Single writer (Opus xHigh) applies ruling + A1-A6, CPU re-compare + judge, n1 R = 3 (~2.6 GPU-min) only before 20:40 -> S\r938_1216\n1_fix_1216.md. Owner: coord.
- [ ] 19:0x: R-1865: unified PT next steps planned (coord_1216\unified_next_1216.md): coord picks taken: R5 = rebase U9-0 onto hab 54551a45c with R-1815 only and merge first, R-938 rebases on top (one extra K job ~21 GPU-min later); U6f helper half owns rt_d3d12.hpp now, U9n after; U9n base = the rebased U9-0; no bytes job now; U6f ahead of its A000.7 slot. Owner: coord.
- [ ] 19:0x: R-1608: S1 U9n design delta (b_u3d_1215.md section 13: own_sky MUST + must-FAIL mutant, R-955 contract ref, R-1926 RR set, k_run 7.2 seed question, R-1928 hook, J8, base + writer order), Opus xHigh writer started; then Fable xHigh check + dry run -> coord_1216\u9n_delta_1216.md. Owner: coord.
- [ ] 19:0x: R-955: S2 design d_r955_1216.md (game motion vectors into RTXDI temporal for PT DI + U9n, one input contract, moving-content scenes shared with DIa), Opus xHigh writer started; then Fable check + dry run -> coord_1216\r955_design_1216.md. Owner: coord.
- [ ] 19:0x: R-1865: S5 brief b_u4u5_1216.md (U4a / U4c / U4d + U5a, bounded VNDF first commit), Opus xHigh writer started; then Fable check + dry run -> coord_1216\b_u4u5_1216_result.md. Owner: coord.
- [ ] 19:0x: R-1865: S3 U9-0 rebase onto hab 54551a45c (u9_0r_1216) + C2 (M4 factoring, per-function mutants): start after R-1941's verdict (official ray start may change [OURS] 30) and within the 2 build-agent cap while ATN plays; GPU (bytes ~15 + K ~21 GPU-min) only after ATN's done. Owner: coord.
- [x] 19:1x: R-938: n1 census fix DONE (r938_1216\n1_fix_1216.md): ref_compare FFBBF653 (--m2-f32 opt-in, guard 65488), bars 684C56E4, judge BE267889, job EEB86B7A, rule_pins AC63674E; self-tests 29 + 117 OK, flag-off byte-equal on 105 real compares; n1 R = 3 ran (116 GPU-s, A4 84 / 84 byte-equal); B-1 = exit 2 NUMBERS TO ATN (19 (a) PASS, 0 C closer; n1 face 15 T x0.970 vs C x0.843).
- [ ] 19:1x: R-938: to ATN with the B-3 call: (1) B-1 census check narrowed after data, in T's favour (ruling section 11); (2) model bar (b) miss on n1's contact ring (|T/SR_new - 1| 0.00228 > C's 0.00069 + noise 0.0002; T still nearer the reference x0.977 vs C x0.901); (3) 40-torch night spikes unmeasured by any RR row. Owner: coord -> ATN.
- [ ] 19:1x: R-1815: r1815_ref_job.ps1:44 still pins ref_compare BB8C2149 -> refuses until re-pinned to FFBBF653 (its 85 compares already pass the flag-off byte test). Re-pin with its next run. Owner: coord.
- [ ] 19:2x: R-1608: S1 phase 1 done: U9n delta = b_u3d_1215.md section 13 (file 909b2eab, section 2f18719e, backup 864e7fc7; coord_1216\u9n_delta_1216.md): own_sky written by the module's own first rays (~0 ms) + B16 / MUTANT_NO_OWN_SKY; replay seed on light paths expected (control now must break rcgt2 + light); new B17 + [OURS] 32 / 33; merge-1 GPU ~364 min (+27). NEXT: Fable xHigh check designs\fable_u9n_delta_1216.md, then S1 phase 2 (fixes + dry run A1-A15) via SendMessage: starts when fewer than 3 agents run (ATN 3 + 1 cap). Owner: coord.
- [x] 19:2x: R-1608: (SUPERSEDED 20:1x by the option-(d) line below) ATN Q-U9n-1 (Own Sky Rays with the NVIDIA module): (a) always NVIDIA's split, row inert; (b) follow the row (on = NVIDIA's split, off = sky through the reuse); (c) ignore the row. Pick (b). Owner: ATN.
- [x] 19:2x: R-1941 DONE (coord_1216\r1941_1216\result.md): official ray starts PARKED, ours (R-593 LeavingOrigin) stays: image-diff leak bar UNCLEAR on both recordings (only the bright-mark count trips; official arms 0.06-0.71 % darker), RTXPT start +0.173 ms on ctesiphon (reflections 10.146 -> 10.317), RTXDI +0.097; night1 both in noise. Escape count (furnace probe, reuse off): neither official start leaks in ATN's frames, both lose 0.17-0.32 % fewer paths than ours; leak only in the micron band at a wall foot (CPU rows). Q-S2-2 settled: [OURS] 30 stays, S3 needs no re-scope.
- [ ] 19:2x: R-1941: lab branch r1941_raystart_1216 f9ca1b56c (pushed, not merged; arms by LAB_RAY_START define), worktree D:\RenoDX_wt\r1941_raystart_1216 + builds C:\RenoDX_runs\r1941_1216\builds (2.0 GB): clean up (junctions first) once ATN has seen the result; keep traces + images. Owner: coord.
- [ ] 19:2x: R-1941: FYI to ATN: no leak in his frames, but the official start costs +0.17 ms on ctesiphon, so ours stays unless he wants NVIDIA's; optional look: ctesiphon tower-top lattices lose a few more paths with RTXPT. Owner: coord -> ATN.
- [ ] 19:2x: R-1865: SAVE (ATN 19:2x): running at save = U6f helper half, U6f harness rig, Fable B-6 / B-7 ruling, S2 R-955 design, S5 U4 / U5 brief; they finish, then nothing new until ATN's 23:00 word -> burst S\coord_1216\queue_2300_1216.md (A1 Fable U9n check ready now; A2 / A3 / B1 / B2 when their inputs hand back; C phase 2s; D paper designs R-1930 / R-1931 + R-1929 zero-cost check; E S3 code only on his yes). Open ATN items: Q-U9n-1 (pick b), R-938 B-1 numbers + B-3 call + 40-torch look, Sol / Caesar texts, next game batch. Owner: coord.
- [x] 19:3x: R-938: Fable B-6 / B-7 ruling written (designs\fable_r938_b6_b7_1216.md 82ED7FAC): B-6 90 % floor withdrawn (mis-specified with B-3's PT-Ambient-off words) -> light-free grid check (w > 0 where positions w > 0, |w - d| / d <= 1e-3, >= 99.9 %; all 12 dumps 100 %) + guards, reader-only re-judge; B-7 = HARNESS_3A_Z 5.85 short-strip rho statistic, arms T / C / K3A / M3A (side branch r938m_1216), ~4 GPU-min. NEXT: Opus xHigh check (queue_2300 B1) on ATN's 23:00 word; writer bases on bars 684C56E4 / judge BE267889. Scratch kept in r938_1216\b6b7_fable_1216. ATN later: B-6 change after the INVALID (named), optional sky-on info row (12 rows ~4 GPU-min). Owner: coord.
- [ ] 19:4x: R-955: S2 phase 1 done (designs\d_r955_1216.md; coord_1216\r955_design_1216.md): game motion already in the helper (motion_, rt_d3d12.hpp:1810) but only NRD reads it and no add-on sets RT_SCENE_TRACE_MOTION (R-1022's open hunk); contract ScreenMotion(pixel, world, game_motion) in rt_camera.hlsli (xy game's when the bit is set, else camera bit-exact; z camera's part [OURS-1]); DiMotion goes; one per-frame latch; no bridge bump. Shader half can start now (Opus xHigh); host half after U6f hands rt_d3d12.hpp back, before U9n's host half. ~330 agent-min, ~43 GPU-min (23 shared with DIa). DIa must move its previous-TLAS slot off t16 (RENDER_MOTION, R-1814) to t18 / root. NEXT: Fable check (queue A2) on ATN's 23:00 word. Owner: coord.
- [ ] 19:4x: R-955: (Q1 ANSWERED 19:4x, see next line) ATN Q1 depth part = camera's part (pick yes; only a unit nearer than ~4 m moving fast starts fresh, as today); Q2 no-MV routes (TAA / SMAA / CMAA2 / AA off / old setups) keep camera-only (pick yes); FYI: the add-on motion bit also turns on NRD motion (R-1022, untested in game): both checked in one game batch after S8 4b before the bit ships. Owner: ATN.
- [ ] 19:4x: R-955: ATN Q1 = the FULL form ("Idc how long it takes"): NVIDIA's RTXDI FullSample writes per-pixel motion.z = prevClipPos.w - clipPos.w from the previous transforms (GBufferHelpers.hlsli:57, read at :89; PT PSRUtils.hlsli:203). S2 phase 2 drops [OURS-1]: the add-on's motion shaders also write the depth change, new bridge version + old-setup rule, camera z only as the fallback where no game MV exists (Q2 pick stands). Owner: coord (S2 phase 2).
- [ ] 19:4x: R-1865: ATN 19:4x (usage 98 %): U6f helper half, U6f rig and S5 asked to stop at a save point (WIP commit + push / resume notes coord_1216\u6f_1216\resume_1216.md, rig_resume_1216.md, coord_1216\b_u4u5_1216_resume.md) unless nearly done; ATN may resume them on his Max account. Owner: coord.
- [ ] 19:4x: R-1865: S5 SAVED at a save point (phase 1 NOT done): designs\b_u4u5_1216.md 'DRAFT, stopped at section 8' (0-2 final, 3-7 dense notes, 8 bars outline, 9-13 notes); resume coord_1216\b_u4u5_1216_resume.md; papers D:\RenoDX_refs\bvndf_1216, so_frostbite_1216, so_gtao_1216 (SOURCE.txt each). Findings: arm (a) needs a new first_open texture (16.6 MB); U4a adds 12 PSOs (E 120 / 240 min); first_open + U4c's segment record need two writers (PathTraceTexel + the bridge's miss branch); NVIDIA's SO = lobe rays (arm b); bounded VNDF matters only where LobeDensity's absolute value is used. NEXT: resume phase 1 (same agent or fresh from the resume file), then Fable check A3. Owner: coord.
- [ ] 19:4x: R-1629: S5 F4: Reflection Reuse 'From ReSTIR GI' is silently off on the U9n route (rt_d3d12.hpp:5498; Own ReSTIR unaffected): every-setting rule -> fix with U9n (or tooltip if NVIDIA's module has no such reuse); tell ATN with the U9n questions. Owner: coord.
- [ ] 19:4x: R-970: ATN switched to his Max account, which stopped the U6f helper-half agent (no save note; worktree u6f_1216 clean at 414220c67, NOT pushed; judge coord_1216\u6f_1216\judge\u6f_judge.py 19:35). Resumed 19:4x with the save-point request withdrawn: push after every step, resume_1216.md kept current, no GPU past 20:50. Owner: coord.
- [ ] 19:4x: R-1865: BURST 7 + 1 (Max) started 19:4x: U6f helper half (resumed; GPU go: 10.2 jobs, bars freeze, smoke, stage 1), S3 U9-0 rebase + C2 (u9_0r_1216; bytes + K jobs itself after builds), S5 U4 / U5 brief (resumed to finish phase 1), Fable check U9n delta (designs\fable_u9n_delta_1216.md), Fable check R-955 (designs\fable_r955_1216.md, with ATN's full-form Q1), Opus check B-6 / B-7 (designs\opus_r938_b6_b7_check_1216.md), Fable R-1930 ray cones design (designs\d_r1930_1216.md); Sonnet shortcut audit of the open designs (coord_1216\shortcut_audit_1216.md). After these: 2 + 1. Owner: coord.
- [ ] 19:5x: R-1942: shortcut audit done (coord_1216\shortcut_audit_1216.md: ~27 REDO rows, ~18 CHECK): REDO rows sent to the running U9n / R-955 Fable checks, S5 and U6f; new rows R-1942 (unified_pt + DIa list), R-1943 (R-1815 sky NEE + real shade), R-1944 (R-938 grass-aware shadow rays), R-1945 (material ids + PSR -> U9n round). Design round for R-1942 when a slot frees (2 + 1). Owner: coord.
- [x] 19:5x: R-1941: (ANSWERED 19:5x: take NVIDIA's) ATN asked: switch to NVIDIA's ray start (RTXPT's, no leak in his frames, +0.17 ms on ctesiphon, night in noise) under official-first / no-shortcuts? Pick: yes. Owner: ATN.
- [ ] 19:5x: R-1941: ATN 19:5x: take NVIDIA's ray start -> RTXPT ComputeRayOrigin (world-space overload, TMin 0; PathTracerHelpers.hlsli:27-38) becomes the path continuation start on hab (code = r1941_raystart_1216 arm LAB_RAY_START=1 made default; byte gate with the old start as a lab define, smoke, Nsight cost on ctesiphon + night1 reported); U9n's junction paths come back (section 13 / Q-S2-2); S3 + R-938 rebase after it. Starts when ATN allows new agents. Owner: coord.
- [ ] 19:5x: R-1941: ATN asked to test both on his street recordings: already done by R-1941 (ctesiphon + night1, today's player, 4K; numbers in r1941_1216\result.md). The player has no RR pass, so a look A/B after RR is a game / looks-round item (R-840). Owner: coord -> ATN.
- [ ] 19:5x: R-1603: S5 phase 1 DONE: designs\b_u4u5_1216.md (eee07418, 603 lines; coord_1216\b_u4u5_1216_result.md): NVIDIA's lobe-ray SO (b) default, arms a / a2 / a3 (GTSO) measured only; bounded VNDF moves to U4a's 2nd commit; (c0) dropped; arm (c) balance-heuristic resampling MIS [G22]; new step U4r ports 'From ReSTIR GI' to the module's reservoirs (RTXDI unpack / replay + reconnection Jacobian); order U4a -> U4r -> U4c -> U4d -> U5a; U4a ~300 / 600 agent-min. NEXT: Fable check (designs\fable_b_u4u5_1216.md) + phase 2 (21 assumptions) when ATN allows agents. Owner: coord.
- [x] 19:5x: R-1603: (ANSWERED 20:4x: all three picks) ATN questions (picks): Q-U4-1 build comparison arms (a) NVIDIA AO form, (a2) Lagarde 2014, (a3) GTSO against the default lobe rays (b): yes; Q-U4-4 score E5 at 6 m (cheaper fix): no, stays at 10 m (today's look); Q-U5-2 NQ4 default = RTXDI's reconnection test (official), today's 0.09 as an arm: yes. Owner: ATN.
- [ ] 19:5x: R-1629: FIX found by S5: the twin route's 'From ReSTIR GI' has no reconnection Jacobian when the texel is not the pixel (rt_path.hlsli:3555-3600 at hab) -> add [G22 Eq. 52]'s Jacobian (fix, always on, cost reported). Owner: coord (reflections lane, when agents are allowed).
- [ ] 19:5x: R-1603: bounded VNDF also in the hybrid route + Tales of Arise's copy as their own step (audit row 56). Owner: coord.
- [ ] 20:0x: R-938: Opus check of the B-6 / B-7 ruling = APPROVE WITH AMENDMENTS A1-A10 (designs\opus_r938_b6_b7_check_1216.md 8F08EC8F): B-6 floor mis-specified (not a caught bug), grid check 100 % on all 12 dumps re-run, + A2 per-side 100 % clause; B-7 z 5.85 confirmed, A5 text fix (reuse = one-of-two RIS pick), A6 S6 from the shader's ray origin, A10 G-M compares the 206 headers. NEXT (when ATN allows agents): single writer applies ruling + A1-A10, B-6 re-judge by reader (0 GPU), B-7 switch + must-fail arm built and run (~4.3-5.7 GPU-min). Owner: coord.
- [ ] 20:0x: R-938: to ATN with the B-3 call: (1) B-6's check replaced after the INVALID (named); (2) A9: add the optional sky-on row under the every-setting rule (~4 GPU-min; pick yes); (3) a side black in every arm (open ground, PT Ambient off) makes that view INVALID: left as written (carving it out after data = loosening). Owner: ATN.
- [ ] 20:0x: R-955: Fable check = REWORK (designs\fable_r955_1216.md 82c6025d: 12 MUST / 11 SHOULD / 7 NIT; contract shape, xy space / sign / jitter and RTXDI's fallbacks hold). M1 full z: no game vertex shader change needed (they already output both clip positions with w); 7 add-on places + shared motion3 RGBA16F (FullSample layout), bridge v37, bit 128, t18; M2 Attila writes NO trace-time motion today (WriteTraceMotion needs runtime.scene_depth, set only at the sun light draws, after the AO-pass trace) -> the trace hands over its own depth (dry run confirms in ao_pass.hpp); M3 no-RT routes (TAA / SMAA / CMAA2 / off) need none: Q2 text wrong, not a shortcut; M4 two bits + two ship gates (R-955 vs NRD motion R-1022); M5 barrier; M7 reprojection gate R0; M8 writer table; M9 cost ~690 / 1380 agent-min, ~55 GPU-min; M10 'no bit without z' + one port row per other game; M12 DIa -> t19. NEXT: S2 phase 2 (fixes + dry run) when ATN allows agents. Owner: coord.
- [ ] 20:1x: R-1608: Fable check of the U9n delta = GO WITH CHANGES (designs\fable_u9n_delta_1216.md: 9 MUST / 10 SHOULD / 7 NIT, paste-ready text): new 13.13 for NVIDIA's ray start (junction paths back, [OURS] 30 withdrawn); motion z per pixel from previous transforms; B16 adds a rays-4 cell; [OURS] 28 PSR reason invalid (gate for U5b, NRD hit distance F's); [OURS] 23 F compares G-buffer material fields + gate; NvReorderThread not a shortcut (F sets it 0; U13 speed arm). GPU ~+31 min (368). NEXT: S1 phase 2 (fixes + dry run) when ATN allows agents. Owner: coord.
- [x] 20:1x: R-1608: (ANSWERED 20:4x: (d), the whole split) ATN Q-U9n-1 REVISED: options (a) / (b) take half of NVIDIA's split; F's other half is ReSTIR DI's environment light (F DI\GenerateInitialSamples.hlsl:42-50), which our PT DI returns 0 for (rt_rtxdi_bridge.hlsli:144-145). New option (d) = the whole split (sky out of the module + environment light in PT DI). Pick (d) (no-shortcuts rule). Owner: ATN.
- [ ] 20:1x: R-1946: primary-start leak test: the primary's first ray uses R-933's start (SurfaceOffset 3 mm + 1 mm per m), which R-1941 never moved; test NVIDIA's start at the depth-buffer point (incl. ATN's street recordings) before [OURS] 30 can go there. Owner: coord (when agents are allowed).
- [ ] 20:1x: R-1947: U9-0 identity bar (1e-5) FAILs by design on short segments once the bridge records the traced ray as F does (L InitialSamplingPathTracerContext.hlsli:98 vs HybridShift.hlsli:80-103): judge ruling (Fable xHigh + Opus check) on a per-path bound, named to ATN (restates a written bar). Owner: coord -> ATN.
- [ ] 20:1x: R-1945: + the traced hit's own geometry and material (F RAB_PathTracer.hlsli:227-235) from the U9n check. Owner: coord.
- [ ] 20:1x: R-1865: the U9n checker overwrote 6 files in the shared scratchpad\hab folder with 54551a45c's bytes (earlier contents unknown, probably the same commit): any agent reading scratchpad\hab re-extracts with git show. Owner: coord.
- [ ] 20:4x: R-1930: Fable ray-cone design DONE (designs\d_r1930_1216.md, coord_1216\r1930_design_1216.md): the helper samples one texture (alpha atlas, mip 0), so cones = which mip each ray's alpha test reads; official only in Remix (RTXPT + Falcor read mip 0) -> optional arm, default Off; ~15 agent-h, ~2.5 GPU-h. NEXT when ATN allows agents: Opus check, dry run U4 (mipped shared texture) / U5; its fallback bridge version must not be v36 (U6f) / v37 (R-955). Owner: coord.
- [ ] 20:4x: R-1930 / R-1948: ATN questions (picks): Q1 Off / Experimental until the looks round: yes; Q2 smooth vertex normals as their own row (R-1948), curvature arm after: yes; Q3 re-record three replays with the new add-on in the next game batch: yes. Owner: ATN.
- [ ] 20:4x: R-1865: 5-hour limit stopped U6f (ef0470862) + S3 (068d8a64b) ~20:26, app restarted; nothing lost (both pushed, diffs read, in scope). Running now: only S3 (ATN 20:4x: one agent at a time), U6f paused; nothing new until ATN says. U6f audit item 1 (particles read the cache with the normal) conflicts with his approved U6f Q1: ask him with the U6f report. Owner: coord.
- [ ] 20:4x: R-1865: SAVE, RESUME LIST (ATN 20:4x: one agent at a time, nothing new until he says). 1 S3 HANDED BACK 21:4x, NOT finished (u9_0r_1216 068d8a64b, coord_1216\u9_0r_1216\result.md): R-1951 GPU chain when the Attila launcher is closed, then R-1952 + R-1953, then merge. 2 PAUSED: U6f helper half (u6f_1216 ef0470862 pushed, clean; coord_1216\u6f_1216\resume_1216.md; CPU steps first: rt_d3d12.hpp host half, build; then smoke V36S / V36F, M6, stage 1). 3 NEXT on ATN's word: R-1941 NVIDIA ray start default on hab; R-938 writer (B-6 / B-7 ruling + A1-A10) + B-7 run ~5 GPU-min; S1 phase 2 (U9n: fable_u9n_delta_1216.md, Q-U9n-1 = (d)); S2 phase 2 (R-955: fable_r955_1216.md, full z); Fable check of b_u4u5_1216.md then S5 phase 2; Opus check of d_r1930_1216.md; R-1947 ruling; R-1946 leak test; R-1629 Jacobian fix; R-1942 design round (Fable xHigh writes, Opus xHigh check, dry run); R-1943 / R-1944 / R-1945; R-1950 settings audit + presets (the audit's read before the next setting values are frozen). Owner: coord.
- [ ] 20:5x: R-1950: ATN: audit all RT / PT settings (shipped + planned) against the newest NVIDIA SDKs + newest Remix, then build presets (Medium / Ultra ...) from NVIDIA's own tiers. Queued, starts on his agent word. Owner: coord.
- [ ] 21:5x: R-1951: U9-0 GPU verdicts: `powershell -NoProfile -ExecutionPolicy Bypass -File C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\u3d_jobs_1216\u9_0_chain.ps1 -Root D:\RenoDX_runs\u3d_u9_0r_chain_1216` detached, ~110 GPU-min. BLOCKED: gpu_lock refuses while ATN's launcher '64-bit Attila 1.3.61 - Mods' is open (his, never close it). Owner: coord.
- [ ] 21:5x: R-1865: NAMED TO ATN: S3's 'no player header moves' prediction failed (58 of 182 moved); the bars' list was filled after the data and the bytes job changed three times after data; no verdict yet. Owner: coord.
- [ ] 21:5x: R-1952: speed A/B (Nsight) of the 58 moved headers before u9_0r_1216 merges. Owner: coord.
- [ ] 21:5x: R-1953: Opus xHigh review of u9_0r_1216 incl. the post-data bar changes. Owner: coord (on ATN's agent word).
- [ ] 21:5x: R-1954: one light shadow ray for all (copies at rt_di_surface.hlsli:122/128, rt_lights.hlsli:40, rt_reference.hlsli:559, :625). Owner: GPU implementer (on ATN's agent word).
- [ ] 21:5x: R-1955: ATN question: own renodx_attila64.ini for Sol's plugin, still reading ReShade.ini (pick yes). Owner: ATN.
- [x] 21:5x (superseded 12-17 03:4x): R-1865: ATN plays games. 22:0x: ONE agent runs: Fable xHigh on the R-1942 design (text only). Everything else stays PAUSED as in the 20:4x RESUME LIST (nothing dropped). On his word: U9-0 GPU chain (R-1951) with the launcher closed, U6f alone (SendMessage a41685dc2e917d16a or a fresh agent from its resume file). Owner: coord.
- [ ] 21:5x: R-1942: ATN: Fable xHigh WRITES the unified PT + DIa redo design, one Opus xHigh check, then the dry run; U9-0 / U9n stay with Opus. STARTED 22:0x: designs\d_r1942_1216.md, saved after each of 10 items; brief.md + resume.md in coord_1216\r1942_1216\. If the weekly limit stops it: a fresh Fable agent with the same brief goes on from resume.md. Owner: coord.
- [ ] 12-17 03:4x: R-1865: ATN (Ultra, asleep, report + questions at 11:00): continue paused agents, run everything parallel, continue the GPU plan, keep RAM safe; game batch TODAY while he is at work, ONLY on his word (every agent hands back first). RUNNING: U9-0 GPU chain (R-1951; h_nrd paced PASS), Fable R-1942 (resumed), U6f (resumed, full steps), S1 phase 2 U9n (+R-1945), S2 phase 2 R-955, Fable check b_u4u5 (A3), Opus check R-1930, review U9-0 (R-1953), Fable ruling R-1947, R-1950 audit, R-938 writer + B-7, R-1941 default + R-1946, R-1629 fix, WARP R-977/978/979, R-960 + R-991, R-980 + R-1815 re-pin, R-1639, R-937, R-1613 NV2, Fable R-1931, R-1929 check. Rules S\coord_1217\common_1217.md; RAM alarm Monitor. Owner: coord.
- [ ] 12-17 03:4x: R-1865: NEXT when inputs land: S5 phase 2 (after the b_u4u5 check), Opus check of R-1947, Fable checks of R-1950 / R-1639 / R-1613, Opus check of R-1931, Fable re-check of R-955's fixes, U6f code review (B2), R-1952 speed A/B (after the bytes verdict), R-1954 (needs U9-0's LightReaches: after U9-0 merges), DIa E2 (after R-1942 item 5), R-955 shader half E8 (after S2), R-1943 code (after R-1942 item 1), R-1944 (after R-938 merges), R-1949 (needs R-1930's cones). Owner: coord.
- [x] 12-17 03:4x: R-1885: ATN SENT the Discord + Sol + Caesar packages (12-16 night). Wait for their answers. Owner: ATN (done).
- [x] 12-17 03:5x: R-980: E6 DONE: vMF_diffuse.nb at tools/refcode/vmf_diffuse_nb (sha afcf36f2, read-only, README 56df6c63: CC BY paper, file itself 'All Rights Reserved' -> local untracked reading copy only, never committed / zipped; design item 6 allows it); S2-0 can cite the path (R-851).; R-1815: re-pin DONE: r1815_ref_job.ps1:44 = ref_compare FFBBF653 (job 1ad6e142, backup 891ddaad), flag-off byte test 85 / 85 equal, dry run exit 0 (S/coord_1217/small_rows_result_1217.md 6488d4c8). Owner: coord.
- [x] 12-17 03:5x: R-960 / R-991 DONE, caps2_1217 merged into atn-mods (cfa16d48d, tests only), worktree + branches deleted. Owner: coord.
- [ ] 12-17 03:5x: R-1956: NEW bug: HEAD PsychoV35 turns far out-of-gamut bright pixels into negative greys (black); fix lane running (S\coord_1217\r1956_result_1217.md). Tell ATN in the 11:00 report. Owner: coord.
- [ ] 12-17 03:5x: R-991: ATN question (pick no for now): turn on Musa's human_gamut_conditioning (fixes T9, T7 at 13 / 15 slider sets; T8 still needs our D2; look change on ~3k saturated in-range pixels). Owner: ATN.
- [x] 12-17 03:5x: R-1953: review DONE (S/coord_1217/review_u9_0r_1217.md 453b4102): CHANGES, code right, test blockers: M1 R3 (b) can pass with a bridge copy (inputs differ before the bridge; fix MUTANT_BRIDGE_PROBE_ONLY; r3b PASS of the running chain void, K1 / identity / eq count); M2 H = FAIL under brief 5.1 (post-hoc list; 32 of 58 moved headers uncovered); M3 speed gate open (R-1952). The three post-data changes = legitimate test fixes. S1-S5. ATN Q1 keep shared form if W0 + W0-b + R-1952 pass (pick yes), Q2 accept the code read for the cache add's unjudgeable R3 (b) (pick yes). Fixes M1 / S1 / S4 / S5 / W0-b sent to the U9-0 implementer (resumed).; R-1952: RUNNING: Nsight A/B agent (bar from the review written before data) -> S/coord_1217/r1952_speed_1217.md Owner: coord.
- [ ] 12-17 03:5x: R-1953: U9-0 fixes owed before merge: M1 (MUTANT_BRIDGE_PROBE_ONLY + K r3b re-run), S1 / S4 / S5, W0-b bytes row (~4 GPU-min), H reported as FAIL (post-hoc), R-1952 speed gate; S2 / S3 go to R-938's rebase; LightReaches to rt_scene.hlsli own branch (with R-1954). Owner: U9-0 implementer (resumed) + coord.
- [ ] 12-17 03:5x: R-1953: ATN questions: Q1 keep U9-0's shared functions despite the failed header prediction if W0, W0-b and the speed gate pass (pick yes; only macros move no bytes, worse code); Q2 accept the code read for the cache add's R3 (b), which no probe frame can run (pick yes). Owner: ATN.
- [x] 12-17 04:0x: R-1639: design DONE (designs/d_r1639_1217.md ea7724e5): 'lowdef' = Attila's low-definition point-light technique (20 / 40 shaders clip at 1 after SSAO), not dim lights; dropping it = a shortcut (RTXDI never drops a light class); full form L0-L6 (lowdef bit, exact game SSAO plane, DiLight with the game's TwPointLight, composite without its own AO multiply, S8 fallback deleted); code after S8 merges + next bridge bump; L0c census + J3 into the next game batch; ATN Q1 AO multiply into the helper = NVIDIA's form (pick yes), Q2 build even if no player setting draws lowdef (pick yes). Fable check RUNNING -> designs/fable_r1639_1217.md Owner: coord.
- [ ] 12-17 04:0x: R-1639: ATN questions: Q1 PT DI weighs light picks with the game's AO in every pixel (AO multiply moves into the helper, NVIDIA's form; same speed predicted, slightly different noise) (pick yes); Q2 build lowdef support even if no player setting draws lowdef (pick yes). Owner: ATN.
- [ ] 12-17 04:0x: R-1639: next Attila game batch adds the L0c lowdef census line + J3 (d_r1639_1217.md); S8's 'row off with the game's SSAO off' rule still needs its every-setting answer. Owner: coord.
- [x] 12-17 04:0x: R-1629: + the U4 / U5 check's twin-route findings sent to the R-1629 agent (1/2 weights vs a FirstRange-limited reservoir; sky samples counted as met; official form FullSample PT/FinalShading.hlsl:50-75) Owner: coord.
- [ ] 12-17 04:1x: S5 / b_u4u5: Fable check DONE (designs\fable_b_u4u5_1216.md a4f3f033): GO WITH CHANGES (U4a c1-c2, U4c, U4d), REWORK 5.1 / 5.3 / 5.4 / 6 (first_open, GTSO, U4r); 10 MUST incl. M6 'one-draw bounded VNDF loses 3-6 % of samples, keep the redraw with the bounded sampler inside'. S5 phase 2 RUNNING (S\coord_1217\b_u4u5_ph2_1217.md); then one Opus check of the rewritten 5.4 + 6; U5a brief delta + check before U5a. Owner: coord.
- [ ] 12-17 04:1x: S5 / b_u4u5: ATN questions: Q1 bounded VNDF inside our redraw loop as the default, one draw as a measured arm (pick yes); Q2 GTSO as the paper's four-axis table + the exact five-axis table (16.8 MB) (pick both); Q3 only if dry-run row A25 finds a light-domain difference: U4r takes the module path's own light, RTXDI's form (pick yes). Owner: ATN.
- [x] 12-17 04:1x: R-1613: NV2 design DONE (designs/d_r1613_nv2_1217.md 4bba823f): NVIDIA's form = shadow rays 4-state, indirect 2-state; Part F = R-1822 shader half; player row Off / Bounce / + Reflections and SO / + Fog; grass never 2-state by one macro; truth arm X; bars + gates written; Nsight plan ~75 GPU-min (not run); dry run U1-U3 owed. Fable check RUNNING -> designs/fable_r1613_nv2_1217.md. ATN Q1 Bounce default if same picture + faster (pick yes), Q2 reflections step off by default (pick yes), Q3 collapsed-triangle row only if U2 says so (pick yes); look risks -> R-840 Owner: coord.
- [ ] 12-17 04:1x: R-1613: ATN questions (NV2 OMM 2-state for indirect rays): Q1 'Bounce' step default if the picture is the same and it is faster (pick yes); Q2 reflections step off by default (pick yes); Q3 collapsed-triangle (fences) row only if the dry run's U2 says it matters (pick yes). Look risks (leaf-edge bounce a little darker, fences solid for bounce rays, leaf edges in water reflections) -> R-840. Owner: ATN.
- [ ] 12-17 04:1x: R-1613: after the Fable check: dry run U1-U3; R-1822 shader half -> R-1613 Part F; unified_pt A3.3 delta after the verdict; N3 stays its own row. Owner: coord.
- [x] 12-17 04:1x: R-937 DONE: unified_pt A00.6a; the hybrid's Validate luminance cut is a dark-bias shortcut (no SDK has it); fires in 40.8 % of validated histories at 4K RR F; full form F1 -> R-1958. Owner: coord.
- [ ] 12-17 04:1x: R-1958: ATN questions: Q1 make F1 (RTXDI GI's form: no luminance cut, light changes settle within RTXDI's 30-frame age) the hybrid default after he sees the B1-B3 numbers (pick yes); Q2 RTXPT's varied age as an arm only (pick arm). Code after U9-0 merges. Owner: ATN, then coord.

## Working with ATN
- 12-16 19:5x ATN: after the running agents finish, NO new agent (no phase-2 resumes either) until he says (memory feedback_agent_cap_1205).
- 12-16 19:4x ATN: NO shortcuts: do it right from the start (full / official form) whatever the time or cost, for everything (memory feedback_no_shortcuts). Max account: burst 7 + 1 now, then 2 + 1 Sonnet until he lifts it. 19:4x: no 20:50 GPU stop; ATN says when he needs the PC, then we save everything.
- 12-16 19:3x ATN: Ultra NO agent cap again (19:0x 3 + 1 removed); nothing new until his ~23:00 word, then launch everything in queue_2300_1216.md.
- 12-16 19:2x ATN: NO new agents until his 23:00 word; the running ones finish. At his word: launch every ready row of S\coord_1216\queue_2300_1216.md at once (Fable / Opus checks, rulings, reviews, design text; code only on his yes; GPU only after he's done gaming) to use the weekly before the 24:00 reset. Else 3 + 1 (memory feedback_agent_cap_1205).
- 12-16 19:0x ATN: agent cap 3 + 1 Sonnet on the Ultra account too, once the 8 agents running at 19:0x finish (no new start until fewer than 3 run), until he lifts it (memory feedback_agent_cap_1205).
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
