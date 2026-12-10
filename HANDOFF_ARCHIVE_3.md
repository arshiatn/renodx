# Handoff (RenoDX, ATN's mods): live log

**How this file works (ATN 12-01 cleanup):**
- THE plan = C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\round_notes\all_plans_1127.md: every open task
  (sections 0-11 + section 12 'Recovered items' R-001..R-567, ATN questions in section 10 incl. A-01..A-63, rules in
  section 0). Work from the plan; this file is only the running log of the current round.
- History: HANDOFF_ARCHIVE_2.md = this file exactly as it was at commit bf9fd581c (12-01 ~09:20, 27,865 lines). Every
  'H <line>' pointer in the plan is a line of HANDOFF_ARCHIVE_2.md. Older history: HANDOFF_ARCHIVE.md (11-15).
- Audit that made this cut: tools\tw\testbin\scratch\hca_\ (TSVs, consolidated\, id_map.tsv: every audit row has a home).
- New hand-backs / decisions: append under 'Current round' below AND add / close the plan line, then commit + push.

## Current round (11-30 last ride -> 12-01 new pair, wave 0, cleanup) - verbatim from the old file

        - [ ] SAVE STATE (R-054 SHaRC, R-694, R-666 game batch, R-606 Fable CPU) 12-02 ~11:00 (weekly usage 4-5 %; ATN switches accounts). Nothing runs except SHaRC / game benches.
          [ ] U0b (12-02): [x] 1B reviewed; [x] plan side (kse_ delta 4 GO); [x] 1C bar ruled + reviewed: text u0c_decisions.md f999a6a4 (intrinsics, D3D11.3 bounds); [x] 1C round B: DXBC gate, timing done, coord ruling ARITH 0; [x] ATN: new 1C bar OK, if it fails ask ATN. [x] proof round + 1C review (GO WITH CHANGES, no MUST) [x] text round 17 f412f935 + delta 6 (round 18 wording running): INPUTS with double divide / root, 0 differ [x] guide step DONE + reviewed GO (text u0c_decisions.md 59c1e571, ATN approved F1 / told_offset); final build wa3 b110eba8 (VIEW behind FRAME_SHAS). [x] final build wa5 0d66c6c4; truths re-made; day1 SE bar failed vs the old design -> ATN 12-03: same-design reference (r13, 0.995-1.001, kerr_ delta8 GO) -> pinned, dry run 0 [x] U0b RAN 12-03: verdict BOILS (21 of 48 cell metrics; results_20261203_092442) [ ] rr_go = ATN's word after BOILS (c5 waits). r7-r13 stay until ATN's delete call.
          -> kse_ delta 3 -> coord repins -> truth runs -> dry run 0 -> U0b. Texts final: u0c_decisions.md 68f6702a, unified_pt.md bb182484 (v2.10).
          [ ] Cluster memory: nvcl_design.md 677be685 final, fallback C (ATN), builds after helper_ab_1201 merges.
          [x] SHaRC plays 12-02: d2, d4nr, d4, remake1_d4, refl_gated all PASS, 0 device losses; Nsight on 3 recordings: no cost difference (R-054 / R-695); [ ] R-695 noise compare + soak + ATN's look (Friday). U0b 1B timing done (GPU ~3 s vs CPU 42-56 s a run); R-143 XeSS had already run 11-27.
          [x] Game batch 12-02 (R-696): 14 starts clean (G-E1 RMMR ok); [x] Stage B ABBA ran but the split never turned on (PerfFix 7.7.1 -> R-697 / P7); [x] G0 part + soaks (R-698); P8 / P9 wait for Stage B + P7 + the P branch (T4 probe not staged); [x] S5 WPR: ATN imported the task; W3P capture ok, D1P invalid (loader's 10 s opening limit) -> R-699.
          [x] s2tw_ Shogun 2 test PASS 3c3c0f1dd on s2tw_1202; [ ] review -> merge. RR before / after tone map (O12): ATN looks at Attila's Denoise Before Tone Mapping row first.
          [x] ATN 12-02: Nsight base clock OK; SHaRC straight to 4.
        - [ ] Last ride: key the 16-edit patch g diff (untested), ATN Q1/Q5/Q8, P1 rehearsal, starts after batch 3 (batch 3 DONE 11-30)
          ATN 11-30 ~16:4x: EVERYTHING non-Fable on the SUBSCRIPTION (analysts too); Fable ONLY on the API credit (~$200):
          lcr critic + Fable designs + Fable Medium implementers. Prep STARTED 16:5x:
          22:0x ATN's other account: rlrg_ + tbl_ RESUMED; night agents gpuj_ (re-pin G6 / X20 to w7, G9 sharc_leaf, no-output
          catch), g1v2_ (G1 v2 + harness w8), warp_ (stages 0-4), rtrefl0_ (step 0 census), smokev0_ (V0), g3x_ (X04 / X11 +
          X48 table) STARTED 22:1x (rules coord_\rules_1130.md; GPU-lock runs by coord only).
          ATN 11-30 ~22:3x: NO NEW AGENTS after 23:30 (except the Sonnet final of patch g, which the captures need); running
          agents finish (never paused); then the last-ride captures ~00:30-01:00 on a quiet PC (TV stays on); after the bench as
          many parallel agents as the file rules allow. lrgfix_ (patch g fix round: rlrg_ GO WITH CHANGES, 2 MUST / 4 SHOULD) RUNNING.
          ATN 22:1x: cutoff moved to NOW (22:17): no new agents except the patch g Sonnet final; the batch starts as soon as
          patch g is applied and the running agents finish.
          lrgfix_ DONE 22:20 (handback scratch\lrgfix_\handback.md): apply_g2.py dc893f5f -> a64_ab_g2.ps1 86ccb451, 0 parse
          errors, M1 M2 S1-S4 N1 N2 N4 applied; old-line dry runs identical. P4 line: 'CacheAFFINITY' -> affinity left alone
          (run_rs_pkg_580efafe exe); helper exe has no rule (as planned). BLOCKER: F12 refuses every w3-path line until G
          (-Smoke -C2 with plugin 40583ab4 + exe 580efafe) runs -> G FIRST, then S0. Test copies (*_nof12, *_lrtest*, dry\)
          + 23 dry-run batch folders in ab_runs: delete on ATN's word. fsg2_ (Sonnet High final) STARTED 22:2x.
          fsg2_ GO (0 MUST / 0 SHOULD / 4 NIT; scratch\fsg2_\review.md). PATCH G LIVE 22:25: a64_ab.ps1 20a4e101 -> 86ccb451
          (apply_g2.py; backup a64_ab.ps1.bak_g2_20261130), parse 0, G dry run (-Smoke -ReShade -EnginePlugin -C2) exit 0.
          After S0: look for the 'LR: ...' line (LR-Gate pass path never ran live) and read log_timed.txt before S1.
          + 9 more *_AB_dryrun folders (fsg2_): delete on ATN's word.
          g3x_ DONE 22:2x (scratch\g3x_\design.md + handback.md, CPU only): X04 = per-object biases that cancel (left-edge
          box ring +1.44 % in 8/8 pairs, wall foot +0.49, boxes x4 -0.20 -> class net +0.09 %); X11 real but capped ~0.13-0.18 %
          (f16 drift, settles in 60 frames). Coord RULING 22:2x: (a) + (b) together, pre-registered BEFORE new data: X04 read on
          the box-ring mask (x04_box_mask.bin, sign +); floor = min(0.2 %, measured A/A floor) + all 8 pairs same sign; NEW seeds
          HARNESS_FRAME0 = 8000 + 1000k; G3 binaries unchanged (hashes re-checked). [ ] after the bench: scripter (Opus Medium)
          w3p2b_job.ps1 + w3p2b_verdict.py (design s3) -> key Opus xHigh -> Sonnet High -> one lock, ~4.5-6 GPU min, ~5.4 GB
          D:\RenoDX_refs\w3p2b. [x] ATN X48 22:5x: keep 1e-3 default, ADD 0.05 as a player option (ATN tests later).
          [ ] after the bench: X48 option (helper rt_path.hlsli BACK_FACING_COSINE / CONTROL_N_DOT_V_CLAMP + DLSS overlay row,
          all TW games with RT reflections), Opus xHigh + Sonnet High final; no look change at default.
          x48_ DONE 00:5x (scratch\x48_\handback.md): branch x48_1130 commit 4016660b8 (worktree agent-ac0ea89811f554a6a, from
          9f8188cc8). Row 'Grazing-Angle Reflections (Experimental)' key RayTracedReflectionGraze Off/On default Off (Graphics >
          Reflections, when RT reflections on); Shared::rt_reflection_flags in v33's unused padding (layout / VERSION unchanged);
          6 extra helper shaders with BACK_FACING_COSINE=0.05f (= G3's c005 arm), all-or-none, used only with flag + bridge >= 33;
          prior art RTXPT ShadingData.hlsli:222-224 (k = 0.05). DEFAULT PROOF: all 100 old shader headers byte-identical.
          Builds: helper 57d1e86d, test helper 112e75f7, build32 3 add-ons, x64 13 add-ons. Also reaches Tales / Expeditions /
          Divinity 2 via the shared function (not asked). Not run: page dumps, parity_check, harness, test/tw_*. fx48_ (Sonnet
          High final) RUNNING -> merge -> then Q5 census build + RT reflections step 1 (both wait for x48_ to land).
          fx48_ GO WITH CHANGES 01:1x (no MUST; default + bridge + fallback verified; Tales / Expeditions / Divinity 2 row works,
          keep). Coord: twins built LAZILY on first graze request (SHOULD 2), log on twin failure, run page_dump / parity /
          test/tw_* (SHOULD 1). x48_ fix round RUNNING.
          x48_ fix round DONE 00:3x: commit 5e092127c (rt_d3d12.hpp only): twins built lazily on the first graze request (all-or-
          none, retry after device loss), one failure log line, includes aligned; default headers byte-identical; helper 9629401c;
          page dumps SAME but the new row (a64 rows shift by one; s2 dump exe crashes 0xC0000005 in its buttons section since 11-25
          -> [ ] owner); parity: new key = one OPEN line each in Divinity 1 + Ryse ([ ] ledger lines from x48_ handback after
          merge); tests 13/13 PASS; static checks unchanged. fx48b_ (Sonnet check of the fix commit) RUNNING -> merge.
          fx48b_ DONE 00:2x (scratch\fx48b_\review.md): GO WITH CHANGES, no MUST; SHOULD 1 = the twin lambda copied init's
          pipeline lambda (DRY). Coord fix (uncommitted in the x48_ worktree): one private member MakePso (outside the RECORDER
          block) used by init (64 calls) and the graze twins (6); rebuild player + RECORDER/REFERENCE test helpers RUNNING ->
          headers check -> commit -> merge. NITs: first-On PSO hitch unmeasured (expect one hitch; 'made in N ms' later);
          after a twin failure only the 'off, builds failed' line; no suite covers rt_d3d12.hpp (first-On game run = the proof).
          tbl2_ DONE 00:1x (scratch\tbl2_\README_pass2.md): T0-T11 for LR1 / LR4 / LR3 / LR2 + deltas LR3->LR4, LR4->LR1 (CPU-set
          FLAG), query script; FOUND: PresentMon GPU busy wrong in PT-on WPR starts (S1 '65 ms' = ETL 39.6 ms, same as S0);
          0x7ff00000..0x7ff10000 leaf-only code ~10 % of main on maxed W3 = 'unattributed' (Sol's draw-list sort or PerfFix;
          [ ] ask the authors); LR1 battle clock jump (116 catch-up steps in one frame). 16 LAST-RIDE ANALYSTS lr01_..lr16_
          STARTED 00:3x (Opus xHigh, subscription; brief round_notes\attila64\lastride\lr_analyst_brief.md; out
          lastride\analysis\) -> Fable lcr critic + designs via ATN's PowerShell (API credit).
          X48 MERGED 00:4x: coord fix 0e6b4bc86 (MakePso member; player + RECORDER/REFERENCE helpers 0 warnings, 106 headers
          identical, player helper F9403589) -> Sonnet fx48c_ GO -> merge 20fd92a86 pushed. Parity ledger lines added (outside
          the repo): parity\divinity1.tsv line 69 key list + nontw\ryse\ryse.tsv 'RayTracedReflectionGraze SHARED STEP'.
          [ ] TEST (ATN, by eye, later): Graphics > Reflections > 'Grazing-Angle Reflections (Experimental)' On with RT
          reflections: expect ONE hitch on the first On (3 PSOs made), log line 'Grazing-Angle Reflections: on' (or 'off, its
          reflection builds failed'); look at water / wet floors at grazing angles vs Off. [ ] worktree agent-ac0ea89811f554a6a
          delete (links alone first) on ATN's word.
          AFTER-MERGE WAVE STARTED 00:4x: q5c_ (Q5 smoke census build, Opus xHigh, own worktree branch q5c_1201, no merge);
          g1c_ (G1 helper code C, Opus High, new branch scene__g1c from scene__1129 in a new worktree; GPU jobs keep
          scene__1129 / scene__g6_test); rr1_ (RT reflections step 1 design check, Opus xHigh, no code). Files: no overlap
          (rt_smoke* / rt_core.hpp vs rt_scene.hlsli; rr1_ read only).
          g1c_ DONE 00:5x (scratch\g1c_\handback.md): branch scene__g1c c8ef196dd (worktree .claude\worktrees\g1c_; links bin,
          external\*, build\downloads), no merge. TRACE_NEAREST_REACHING (65th..256th candidate, then one CULL_NON_OPAQUE
          re-trace + one Proceed()) at :139 / :164 / :210; :118 / TRACE_TESTED / TRACE_SURFACE_TESTED unchanged; [N6] fallback
          TAKEN (shared-loop shape changed rt_bounce.h: DXC did not fold) = own loop, marked deviation. Headers: fb vs shipped and
          fb_noc vs fb differ only in rt_trace.h / rt_trace_omm.h; exact + ctl65 byte-equal on 116. Helpers fb 4D164854, fb_noc
          8C5CBF41 (g1c_\b\<arm>\); g1v3_job needs no edit (-HelperFb / -HelperFbSha / -HelperFbNoc / -HelperFbNocSha);
          dry run exit 0 (81 runs, 5.94 GB). kg1c_ (Opus xHigh key) RUNNING -> [ ] Sonnet High -> [ ] w9 proof (~2 GPU min) +
          G1 v3 (~12 GPU min) after gpu_chain_1201.
          LR2 TABLES NOT YET: tbl2_ handed back while its tbl2_run.py (pid 21160) still parses LR2 (d1lr 4.38 GB; full parse
          started 00:40, waits whenever gpu_job.lock is held) -> analysts read LR2 from start logs only; [ ] after LR2_* tables
          land: one LR2 addendum pass (Opus xHigh) over the 16 analyses before the critic. Queries also wait on the GPU chain.
          lr15_ DONE 00:4x (lastride\analysis\lr15_streaming_io.md): in-battle IO ~0.03 ms/f main, <= 0.3 ms/f tasks = nothing
          to fix. (1) helper first request blocks main ~3.1 s at every PT-on battle start (known grs_first_frame; NEW: RR open
          1.6-1.7 s then RT 1.3-1.4 s serial; fix: open in the loading screen -3.1 s or side by side -1.3 s). (2) NEW, likely
          the 14-vs-12 CPU-SET CAUSE: the plugin's one-time 'render thread busy?' check 1 s after the battle-core reserve fell
          inside that 3.1 s block on S0 / S1 -> render core dropped ('render core: not used' only on those two) -> LR4 -> LR1
          deltas compare render core held vs not; PT players likely lose it too; fix: provisional check, re-check later (->
          lr05_ / coord; inferred, not logged). (3) battle load synchronous on main 12-24 s, never captured (fca G15): one WPR
          across the load with FileIO (ATN's profile has none). (4) NEW: failed file opens per battle load W3 +10.6k / D1
          +34.7k, est. 0.2-1.4 s: negative-lookup cache in Sol's open / stat shims. 2 NEW, 2 known.
          rr1_ DONE 01:0x (scratch\rr1_\step1.md): RT reflections STEP 1 DONE, no clash with unified PT v2.8. Picks: P1 flags in
          X48's rt_reflection_flags (WATER_LANE 2, LIGHT_PREVIOUS 4, SURFACES 8; NO bridge bump, v33 stays; helper gets a
          reflect_flags cbuffer word); P2 lane own history pair 12 B/px = 99.5 MB at 4K only with Softer Water (shared set
          impossible: rt_reflect_filter :56-58); P3 R13 route 1 + SURFACES position copy (copy -0.15..+0.30 ms 4K bounce off,
          +133 MB HISTORY_WATER in Softer Water cells); P4 lane re-runs Own ReSTIR on its texels. Rev-3 ERRORS fixed: P5 the
          radiance-cache fill moves to A (rt_d3d12.hpp:4526-4551) -> fill stamp; P6 no-light A reads last frame's DLAA colour
          (rt_path.hlsli:667-671) -> REFLECT_NO_COLOR bit. Addenda PASTED by coord into api_res_rtrefl\design.md (rev 4) +
          plan_1117\designs\unified_pt.md. Step 2 design-ready; BUILD waits ('ports wait' + decision 2; rebases on U5a's
          ReflectPixel, unified PT NOT STARTED). krr4_ (Opus xHigh key of rev 4) RUNNING. R1-R4 captures don't block.
          krr4_ DONE 02:2x (scratch\krr4_\review.md): GO WITH CHANGES, 3 MUST / 6 SHOULD / 6 NIT. P1 / P2 / P3 / P5 / P6 confirmed
          in code. M1 lane history pair goes stale at shorelines (ghosting) -> lane filter invalidates meta at non-lane pixels
          (~0.02 ms 4K), no lane history without Softer Water. M2 cache-fill rule unscoped -> can lock the bounce out / deadlock
          -> only the surfaces request changes it (leave the fill when light_frame_ + 1 == frame), drop light_fill_frame_ (also
          unified_pt.md:2973). M3 trace_taken_frame_ never bootstraps -> extra 0.15 ms copy every frame incl. Attila -> copy_kept
          via surfaces_frame_. S1 read new bits only on reflections requests from v33; S2 P4 re-run must not flip parity /
          stamps; S3 recorder rows; S4 history reset spelled out; S5 U5a / U5b reservoirs follow P4; S6 one H1 0 MB arm.
          NIT: unified_pt.md:840 VERSION 33 now -> mode bump v34. rr1_ RESUMED to fold all into rev 4b (coord pastes).
          rr1_ rev 4b DONE 03:2x (scratch\rr1_\step1_r4b.md): all 3 MUST + 6 SHOULD folded, none rejected (M1 meta (1, 0) at non-lane
          pixels; M2 A-only fill rule, light_fill_frame_ withdrawn, self-heals; M3 copy_kept via surfaces_frame_, trace_taken_frame_
          withdrawn, avoids +0.15 ms/f in every Light Bounce game incl. Attila; S4 same stamp; S6 H1 arm with shared_history_frame_).
          NEW: with the DLAA colour ruled out, Troy / Pharaoh with SSR off (before R2 / R3) + bounce off + water off have no light
          source for A -> A not made, the game's sky stays. 'Addendum 12-01 b' PASTED into api_res_rtrefl\design.md + unified_pt.md
          (A11.2: VERSION 33 at HEAD -> mode bump v34). Step 2 design-ready; build waits 'ports wait' + decision 2.
          lr10_ DONE 01:1x (lastride\analysis\lr10_buildings.md; LR2 cells 'pending', fill commands at the end): B1 NEW BUG: our
          ROW_GRASS hook sits at the shared rigid instance-add entry (0x33f3e00), so building / lite-building / prop / siege models
          also get model_lods::Scale x16 (Grass Detail Distance 4, default) - 32-bit OnDrawScrub same scope; CPU 0.11-0.13 ms/f
          task (W3 maxed), GPU / RT cost unknown; fix = hook the scrub's call site or a return-address filter (plugin, S, low
          risk) BUT buildings go back to the game's LOD distances = look change -> [ ] TELL ATN (bug fix vs look). B3 building
          display 0.15-0.20 task / ~0.02 main W3 (D1 OLD-2 ~4.0 task / 0.42 main): cache static instance lists (L, high risk)
          only if LR2 shows main waits. B2 known (track C / PK2R): D1 948 rigid G-buffer draws, est. 1.8-2.1 ms/f main PT on.
          B4 siege step logic ~0.74 D1 (OLD-2). B5 zone path / gate check 1.27-1.30 ms a step (-> lr01_). 4 NEW, 1 known.
          Note: delta LR4->LR1 FLAG.txt not written yet (tbl2_run still on LR2).
          lr10_ UPDATE 02:3x (LR2 tables landed 01:02): B1 on D1 = 1.56 ms/f task + 0.11 main (60 % of the grass hook's 2.58;
          explains 32-bit D1 grass hook 2.6x W3); hits every player at default Grass Detail Distance 4; D1 GPU-bound so fewer
          building triangles may be the bigger gain (game run). B3 D1 display task 3.93 / main 0.46. B2 D1 main 15.7 ms/f in d3d,
          9.9 of it Present blocking (GPU limit). Unattributed block on D1 4.2 % of main (2.0 ms/f), not building load.
          lr05_ DONE 02:3x (lastride\analysis\lr05_workers_pool.md; all 4 jobs, steady): A main sleeps on the soldier draw-list
          prepare 1.80 / 5.36 / 0 / 1.49 (LR1 / LR4 / LR3 / LR2; PK4-64 reopen MET in 3): arm ATTILA_PREPARE_HELPERS=7 (-1.8 LR4,
          -0.6 LR1), main helps the share-out (offer to Sol, up to -2.6 with 7 helpers), parallel push. B wake posts 2.05 / 2.63 /
          0.75 / 1.15 (C03-64 reopen MET): chained / tree / targeted wake, arm task_waits=fast (32-bit WU was +0.33 slower). X1 NEW
          = render core: battle_core.hpp:523-531 one busy check 1 s after a reserve; RenderOutcome logs once a session (:360); LR1
          cost up to -2.4 ms/f (ready +1.5, lock +0.9); LR2 keeps the core. C queue lock / join polling 0.2-1.3 (small). D Step
          Pieces First bar met LR4 (~3 % sim). E NEW worker oversubscription, no main cost. CROSS: a64_ab's B5 check wrongly marks
          all 6 starts INVALID (stale since the RenderCore default changed) -> added to pmd_'s patch h; PK8 Stage B v2's
          KEPT_OUT_THREADS assumption WRONG (soldier prepare = 1 task + 3 own pp_helper threads) -> [ ] Stage B designers must
          know. D1 GPU-bound 100 % of frames. 2 NEW + 2 cross, 4 known.
          lr08_ DONE 02:4x (lastride\analysis\lr08_memory.md; main ms/f LR1 / LR4 / LR3 / LR2): (1) NEW two parallel unit
          render-data bodies 0x354ca10 / 0x354cfe0: main copies 1.98 / 3.69 / 0 / 0.89, workers 26 / 44 / 0.1 / 11.5; -45 % LR4 ->
          LR1 (guess: written once per view, SkipShadowPass removes shadow views); fix: offline byte read first, then write once
          / in place, est. main -0.9..-1.9 LR1, -1.7..-3.5 LR4. (2) PK3 anim-texture fill 6.3 / 8.8 / 0 / 1.7 (unpark MET). (3)
          PK5-64 M2 sprite VB copy 1.45 / 0.40 / 1.61 / 0.38 (10.7 % of stock main; only the 6.3 split left). (4) NEW PT on moves
          main time to the sprite path (+2.04 LR4 -> LR1; cause unknown). (6) RAM pressure with PT on: commit 38.3 GB, helper RT
          open +8.7 GB in one step, load peak 42 GB, other processes 3,130 hard faults in LR1's window; game steady ~0. (8) leak
          now +21..31 MB/min (was +78..120 on 11-28). (9) 0x7ff00000 block main-only 6.48 / 8.55 / 0.004 / 2.03, no faults; NOT
          Sol's near-code pool / cover_frames / Sol's sort by the numbers. 32-bit M3 / M4 / M6 gone on 64-bit. Flags: D1 driver
          hard faults on nvgpucomp64.dll = shader compiles in battle (-> lr03_); D1 main ZwDelayExecution ~767k calls/s (->
          lr16_). 3 NEW, 5 known, 17 ruled out.
          lr03_ DONE 02:5x (lastride\analysis\lr03_d3d11_driver.md; LR1 / LR4 / LR3 / LR2 steady): (1) render core drop (= lr05_
          X1; S0b / S2 reserved ~9 s after the helper start and kept it): re-arm / postpone the check + log every drop, est.
          -1.7..-1.8 ms/f in affected sessions. (2) NEW in PK2R: Sol forgets all 96 texture slots on every render-target change
          (dx11_device.inc:2297-2299) then re-binds one per call: dx_resources_all 1.41 / 1.54 / 0.45 / 1.50 -> forget only
          unbound slots + bind ranges (offer to Sol), -0.1..-0.5. (3) bridge 3 Signal syncs 0.37 / 0 / 0 / 0.85: merge trace scene
          + bounce requests, -0.08..-0.14 LR1, -0.2..-0.3 LR2. (4) add-on PT capture inside the game's draws 3.91 / 1.20 / 0.64 /
          4.47 (-> lr14_ / lr11_). (5) NEW present-time Flush in SHARED src\mods\swapchain_v1.hpp:1333-1336 (0.06-0.14) = same
          as lr14_ item 7 -> skipping on D3D11 touches a shared upstream file -> [ ] ATN OK needed. (6) NEW dx_tex_update driver
          copy every frame ~0.2 (-> lr13_). (7) NEW Steam overlay present hook ~0.1 (settings). 6 NEW, 3 known.
          lr04_ DONE 03:0x (lastride\analysis\lr04_heap.md; LR1 / LR4 / LR3 / LR2): H1 game per-thread arena locked ~4 KB page
          refill: main ~2.0 / 1.7 / 0 / 1.2 (seen + hidden est.), tasks 19.8 / 16.9 / 0.2 / 10.6 (lock 64 % vs 1 % for the game's
          large-page family); H2 unlocked entries main 0.5 / 0.6; FCA A / A2 RE-OPENED (64-bit map's MOOT wrong for maxed W3):
          fix A1-64 bigger arena pages (16 -> 64 KB) plugin patch, main -0.6..-1.4 LR1, tasks -8..-12; risk medium-high (a missed
          page-size user = corruption). H3 NEW Sol's pthread_getspecific shim (TlsGetValue every call) main 0.27 / 0.51, tasks
          3.7 / 4.8 -> [ ] ATN: under the ETLS drop or not? H4 mimalloc (PerfFix author note). H5 main mutex sleep 0.89 LR1.
          TOOLING: tbl2_tables.py:39-40 counts every perffix! frame as heap -> T5 heap ~2x too high (~7x LR2 main) -> [ ] fix +
          re-run T5 (with pmd_'s T8 re-run). perffix!0x5000 = likely PerfFix's part cull (tasks 19.3, main 1.5; = lr11_ RVA
          0x5000); perffix!0x7000 = PerfFix's Present hook (LR2 10.1 = GPU-bound wait). LR2 (PT, 12 sets) ready ~0.05 -> LR1's
          0.83 goes with the 14 sets, not PT. 3 NEW, 2 known.
          lr06_ DONE 01:1x (lastride\analysis\lr06_locks_waits.md; ms/f LR1 / LR4 / LR3, ETW cost out, LR2 none): (1) main waits
          on one task thread's sort (Sol's fast_sort_range) 1.76 / 5.38 / 0 = PK4-64 reopen rule MET: parallel radix + main
          helps (ips2ra), est. -1.1..-1.3 LR1 / -3.2..-4.0 LR4. (2) main herd wake posts 2.05 / 2.63 / 0.76 (880-1275 wakes/f)
          = C03-64 reopen (c) MET LR1 / LR4: bounded spin in PK9's effect phase or fuse small effect types. (3) Sol's effect
          gate main ~1.0, tasks 10-14 ms/f (PK9 N1 / N2); NEW root cause: 13 threads writing ONE shared-lock word (contended
          path 6.1 ms/f on LR3 = 4.6x the work) -> per-thread reader slots (BRAVO / folly SharedMutex), est. -0.8..-0.95 main.
          (4) NEW, CONFIRMS lr15_: S0 / S1 logged 'render core: not used: render thread mostly idle' -> main shared CPUs 0-13
          with tasks: main ready 1.61 ms/f LR1 vs 0.14 / 0.01. (5) engine allocator mutex tasks 8-10 ms/f (-> lr04_). (6) NEW
          unnamed game spin elf!0x2defbb0 tasks 2.2-2.5. (7) task queue lock ~0.2-0.33 main (C03-64). FLAG NEW: the bench
          probe (renodx_a64probe) costs main 1.46 / 2.04 / 0.28 ms/f -> subtract like ETW cost (critic + verify bench must know).
          Private name queries refused (gpu_job.lock held by x20; not forced). 4 NEW, 5 known.
          lr12_ DONE 01:2x (lastride\analysis\lr12_terrain_water.md): terrain + water small (< 1 % of game CPU; main 0.22 / 0.32
          / 0.05 ms/f). (1) battle height query family (known map 2.P, parked): step 1.24 / 1.29 / 0.29 ms/f, tasks 2.4 / 3.5; NEW:
          13-16 % slower per step when maxed (memory-bound), 64 % of it outside the step (display / AI / projectiles); fix: offline
          micro-bench -> bit-exact SSE patch (Stage B contact mask) or the memo cache; est. +0.5..0.8 % steps/s, fps ~0. (2) NEW
          (-> lr14_): our PT terrain capture every frame, main est. 0.15-0.5 ms/f (W3 128 draws / 0.89 M SO indices, D1 161 /
          3.49 M): content-keyed BLAS reuse (risk: stale terrain, 10-28 black band). (3) terrain submit 0.1-0.25 main, no fix.
          (4) water callback ruled out. 1 known, 3 NEW; D1 = proxies (LR2 tables pending).
          lr13_ DONE 03:1x (lastride\analysis\lr13_effects.md; LR1 / LR4 / LR3 / LR2): A Sol's effect gate SRW per instance main
          1.04 / 1.03 / 0.88 / 0, tasks 13.7 / 12.1 / 9.9 (= lr06_ 3; count once); NEW A2: the gate shares its 64-byte line with the
          particle pool lock + 4 hook pointers -> one _Alignas(64) per lock (Sol). B visible particle sum on main 1.31 / 1.33 / 0.46
          / 0.49 (H24 unpark MET; one combined stub with PK9's walk hook at 0x32fbf60; hit / miss run decides). E D1 runs the effect
          update serially on main 2.63 (PK9 7.5 threshold re-tune AFTER A). C Sol's group-check hook 0.4 (C10). D NEW effect texture
          upload dx_tex_update ~0.2 flat (= lr03_ 6): live rows / skip unchanged. Plugin log says 'parallel effects mode Off' while
          Automatic is active (-> check). 2 NEW, 4 known.
          kg1c_ DONE 01:2x (scratch\kg1c_\review.md): GO WITH CHANGES, 0 MUST: loop / re-trace / OMM / call sites / lab arms /
          header proof (re-done with cmp) / job pins all hold; G1 v3 may run AS PINNED. SHOULD (comment-only, after the job,
          before merge, then 116 headers byte-equal to g1c_\b\fb): (1) rt_scene.hlsli :326-330 TRACE_NEAREST_PASSED comment
          now only NearestBlocker (:118); (2) smoke left in the units' BLAS (rt_d3d12.hpp :7974-7986, mask 1, never passes the
          alpha test) -> sun rays through >= 65 such particles pay 256 + one culled traversal (x8 on banner / Light Through
          Leaves layers): add to the :349-350 comment + the cost item. 3 NITs (:357, :364, :393). [ ] G1 v3 after
          gpu_chain_1201 (command in g1c_ handback) -> comment fixes -> Sonnet High -> merge decision.
          G1 v3 RAN -01:16 (exit 0, lock released; verdict exit 4 REVIEW, g1v3h_\g1v3\results_20261201_010641\verdict.txt):
          R1 / R2 REACHED; all A/A EQUAL; fb (cap 256 + culled re-trace) CLOSER to exact than shipped 'fixed' everywhere, mean
          |x - exact| bytes: r 8.31 -> 1.55, s005 soft 107.6 -> 9.8, s005 nrd 96.0 -> 9.9, s05 soft 86.7 -> 0.02, s05 nrd
          66.5 -> 0.09, rb ~120 -> 0.0015 (fb_noc 43.9) = the light leak is gone. D_rec / D_off all 8 buffers EQUAL (no change
          elsewhere). Speed: T0 2.73 vs 2.66 ms not slower; TR (dense-leaf stress) fb 18.32 vs fixed 12.88 ms = +5.44 SLOWER,
          vs uncapped exact 17.40 = +0.92 slower (exact has no bound in game, [N5]). [S5] :139 / :210 call cost untested.
          [ ] ATN decides (numbers + suggestion: fb = right picture with a bound, cost only on >= 65-leaf stacks). Meanwhile
          kg1c_ comment fixes + 116-header check + Sonnet High (no merge before ATN).
          lr09_ DONE 01:2x (lastride\analysis\lr09_vegetation.md; D1 = OLD-2 proxy): vegetation main 1.49 / 1.50 / 0.55 ms/f
          (LR1 / LR4 / LR3), all threads 10.2 / 9.8 / 2.6; task-side vegetation is NOT on main's wait chain on W3 (that chain =
          Sol's fast sort). V1 NEW far-tree billboards alone on main 0.58 / 0.57 / 0.32 (study first, est. -0.25..-0.45); V2
          (fca U2 class, 64-bit cost NEW) our grass draw hook re-checks LODs per instance 0.86 ms/f CPU -> skip for cell-loop
          calls, -0.35..-0.42 CPU, same picture, ~20 lines plugin, READY; V4 NEW grass / tree / billboard sorts 1.7 CPU W3, ~3.0
          D1 -> Sol's fast sort; V5 serial grass / tree lists on main 0.3 (-> render_mt); V6 grass per-instance append 0.8 CPU
          (study); V3 = lr10_ B1 seen from the grass side; V7 / V8 known. Plugin stub page 4.16 ms/f on workers (-> lr11_ / lr14_).
          lr02_ DONE 00:5x (lastride\analysis\lr02_render_thread.md; ms/f LR1 / LR4 / LR3, LR2 pending): N1 = the render-core
          drop (same as lr15_ / lr06_, bug fix, est. 1.5..4.5 on PT-on W3); K1 main waits on Sol's soldier-prepare chain
          1.81 / 5.38 / ~0 (PK4-64 line); N2 NEW render lists built serially on main, one view after another 4.80 / 7.65 /
          0.29 -> parallel per-view build, est. LR4 -3..-5, LR1 -2..-3 (L / high; engine patch or Sol offer); U1 page
          0x7ff00000 on main 6.48 / 8.55 / 0 (owner unproven); N3 NEW Sol's backend binds one SRV slot per call 1.34 / 1.45 /
          0.44 -> batch, -0.2..-0.4 (offer to Sol); K2 game submission 2.87 / 3.54 / 1.39 (PK2R line not met). 3 NEW, 4 known.
          All 16 analysts DONE; [ ] tbl2_ re-runs (LR1 tables running) -> LR2 addendum pass -> Fable jobs to ATN.
          jfx_ DONE 01:2x (scratch\jfx_\handback.md, shas jfx_\sha_old_new.tsv; backups *.bak_jfx_20261201): exit-code bug was
          in 3 shared places -> '$null = $p.Handle' in gq1_\refjob_common.ps1 (C4E59649 -> A9103864), trace_\refjob_common.ps1
          (C17F8604 -> E2C51BAB), x20_nv9_job.ps1 (770A98F9 -> A637065D, now X19 / G4 standard via path_common: helper log +
          4101 evidence, 60 s leftover-helper stop, hang stop, RAM >= 12 GB else exit 4, lock lines, stop = exit 2 / 6).
          scene_common (g1 / g1v3 / g6) already had it. Pins moved: jw2_common 39020FC4, g4_job ABC0C3A8, g8_job 5196D494,
          g4b_job 2F4437A5, w3p2b_job 62161C4B, g5_job 3A41E4E6, g10_job E54B9FBA (older sha quotes in this file are
          SUPERSEDED). PS 5.1 test: '' without, '3' with. 10 scripts parse; 12 dry runs exit 0, nothing on D:. Open: [ ]
          trace_\g5_registration.txt round-6 sha line; [ ] dsk_proof_job.ps1 must load path_common.ps1 before any rerun;
          [ ] x20 reruns need a fresh -Out (12-01 runs have no helper-log evidence). sjfx_ (Sonnet High) DONE 01:5x
          (scratch\sjfx_\review.md): GO, 0 MUST: 10 pins = Get-FileHash, backups = old shas, diffs only as stated, Handle
          line before WaitForExit (gq1_ :47, trace_ :52, x20 :135), x20 stops skip the verdict (exit 2 / 6), path_common pinned
          D560F851 like g4b, RAM check before the lock, lock only via Enter / Exit-GpuLock. Job scripts LIVE.
          g1f_ DONE 01:3x (scratch\g1f_\handback.md): kg1c_ 2 SHOULD + 3 NIT applied, comment-only (rt_scene.hlsli), commit
          c84bcbcb2 on scene__g1c (pushed, not merged); 116 / 116 headers byte-equal to g1c_\b\fb. G1 cost item [S5] + smoke:
          smoke left in the units' BLAS (mask 1, never passes the alpha test) pays the cap + one culled re-trace per sun ray
          through >= 65 particles, x8 on banner / Light Through Leaves layers; not measured by T0 / TR.
          sg1c_ (Sonnet High) DONE 01:5x (scratch\sg1c_\review.md): GO WITH CHANGES, 0 MUST; code correct (cap loop, legal
          re-trace with scene_ray_flags | CULL_NON_OPAQUE, call sites :118 PASSED / :139 :164 :210 REACHING, OMM as keyed);
          merge-tree vs atn-mods clean (tree 03124ae6). SHOULD: the branch also carries 3 unmerged scene__1129 commits:
          e8b125c6d (TRACE_NEAREST_PASSED = the G1 v3 'fixed' base), 28a142967 (TRACE_TESTED macro), 3c063119a (sun-spot
          turn -> white noise under RR = player-visible; G6 said KEEP IGN) -> [ ] at merge: take e8b125c6d + 28a142967 +
          c8ef196dd + c84bcbcb2, NOT 3c063119a's white-noise default (check its arms / comments separately). NIT: comment lines
          121-123 chars in rt_scene.hlsli (~:350-375) -> rewrap later (comment-only).
          Coord check: 3c063119a = X20 (sun-spot turn white noise under RR = ATN's 11-28 22:08 rule); G6's keep-IGN is the AO
          turn (AO_TURN_WHITE stays a lab arm) -> no clash, whole branch merges.
          [x] ATN 12-01 02:0x: 'Ship the G1 fallback' -> MERGED scene__g1c into atn-mods 82c6dc8b9 (pushed). ATN: measure in-game
          cost with Nsight (not a play test) -> [ ] g1n_: Nsight GPU Trace A/B shipped-before vs G1 on the leaf-heavy replays
          (GPU lock, after the Q5 census runs). No player toggle (bug fix = always on); a dev compare switch only on ATN's ask.
          [x] g1n_ DONE 04:1x (scratch\g1n_\handback.md): Nsight GPU Trace 4K, recorder replays of the 11-17 leaf recordings,
          PT row 0x5020031, A = fb8e96550 vs B = 82c6dc8b9, 8 traces / view ABBA+BAAB (5 preempted dropped). Trace pass
          forest 7.619 -> 7.627 (A/A 0.014), battle 2.613 -> 2.617 (0.016), city 2.617 -> 2.622 (0.004); frame totals in
          the 0.10-0.15 noise. VERDICT: in-game cost within noise (<= 0.3 %); harness +5.4 ms TR not seen in real views.
          Files 1.8 GB (scratch\g1n_ 1.1 GB + nsight\runs\g1n_* 0.68 GB = keep, Nsight traces).
          tbl2_ DONE 01:5x (scratch\tbl2_\handback.md): LR4 / LR3 re-run after the date fix (LR4 1004 / 1004 frames), T5
          perffix frames own owner (T5_perffix_cpu_roles.csv, module + RVA), deltas LR3->LR4 / LR4->LR1 all 5 windows with
          cpu_sets columns + FLAG.txt; class map 915 ELF functions, unknown 0.2 %; invalid frames 0-0.03 %. Findings: S1 GPU
          busy 65 ms = PresentMon artifact under WPR (queues 39.6 ms); page 0x7ff00000 main-only 10-12 % of main maxed W3 /
          4 % D1 (Sol's fast sort or PerfFix relocated loops -> authors); LR4 not a clean RT-off baseline (79.4 vs 68.1 ms,
          main 73.9 vs 64.3) + CPU-set mix; battle clock jump 108.3 -> 119.9 s in all 3 W3 jobs (replay); LR2 no probe steps
          in the window (runner ticks, ~1 s off); stack walks ~5 % of main (3.3 ms/f, subtract); add-on functions RVA only
          (LTO PDB). Disk 6.1 GB (D: 662 GB free). -> [ ] LR2 addendum pass lr2a_ (Opus xHigh) over lr15 / 06 / 12 / 09 / 14 /
          11 / 01 / 16 / 07, then the Fable jobs to ATN.
          q5c_ DONE 01:3x (scratch\q5c_\handback.md): branch q5c_1201 7bfba1ca2 (from e205655c4), no merge / push. New
          smoke_weather.hlsli (one shared SmokeWeather), census twin rt_smoke_census, rt_core.hpp env read at InstallScene, copy on
          'stream_particles || census', u2 counters, bindings restored, DO_NOT_WAIT read-back, one log line a census. Weight sums =
          two-word carry (2^-12 m^2; 64 B buffer vs 16+16 MB records). G0 byte-equal: Attila rt_smoke.h + smoke_map_list.h, Rome II
          smoke_map_list.h. Add-on amd64 ef2b6009 (61 warnings, none in new code). 3 declared deviations (3 #if blocks, emitters
          >= 512 split, bool + out slice). 23 min / 90. kq5c_ DONE 02:2x: GO, 0 MUST / 0 SHOULD, 8 NITs (scratch\kq5c_\review.md;
          unset inert, b3 / u2 restored, carry exact < 2^53, eligible == wanted exact, G0 re-proven incl. vs 11-17 embeds; note:
          'behaviours copied yes' = first particle draw's cb3 only, same assumption as smoke_map_list). fq5c_ DONE 03:1x: GO, no
          MUST / code SHOULD; reading SHOULDs for the runs: (1) census clock starts at the first present (menu) -> screenshot on the
          'Smoke census 1/12' line, not at 60 s; (2) sun texel invalid (night1?) -> eligible = wanted = 0 with 'copied yes': valid 0
          only if wanted > 0 or eligible-all > 0. q5r_ (Opus High) preparing the run job + verdict (dry run only) -> 3 runs (snow / fog / night1,
          RENODX_TW_SMOKE_CENSUS=60,12,10, ~12 GPU min, GPU lock, fresh backup).
          q5r_ DONE 01:4x (scratch\q5r_\handback.md): job q5_census_job.ps1 (037606611e9c4269, built from a64_ab pieces,
          last-ride run folder, q5c_ add-on staged for the start only, DLAA + RT sun + RT smoke, fresh 17-file backup + hash
          restore, F11 posted at 'Smoke census 1/12' [UNVERIFIED; fallback zz raw at s90]) + q5_verdict.py (403d77a4, self-test
          ALL PASSED). None of ATN's 9 replays is known snow / fog. Order: night1 (4dc93936) + fog stand-in Tiber
          stress_test_log2 (30489f71, weak: dry ground, distance haze) -> FIX if any valid frame has eligible weather; only if
          both all 0, Q5 CLOSED needs [ ] ATN: snow1.replay (winter, snow falling) + fog1.replay, ~1-2 min each. Dry runs exit 0
          (snow without replay exit 2). ~4.5 GPU min a start, ~60 MB a run on C:. Sonnet High sq5r_ review RUNNING (touches
          ATN's files; spawned 01:5x) -> then night1 + Tiber.
          sq5r_ (Sonnet High) DONE 02:1x (scratch\sq5r_\review.md): GO WITH CHANGES, 2 MUST (both in the finally): (1) a new
          folder in ATN's game folder (PerfFix / FrameBridge) -> Get-FileHash throws in the finally -> ATN's restore + lock
          release skipped (fix: -File snapshot like Snap-Top :985, Move-Item folders like :2840); (2) no finally step isolated
          under ErrorAction Stop + lock loop outside the try. SHOULD: RAM >= 12 GB check, removal retry + 20 s wait, early game
          exit = rc 3, no F11 post when GameWindow 0 + own-elevation check, verdict self-check only on 'copied yes' lines.
          Backup / restore hashes, own-pid kills, replay sha, env scope, F11 target, verdict logic OK. -> q5r_ folding ALL
          (resumed) -> dry runs -> Sonnet re-check -> night1 + Tiber.
          lr02_ final (LR2 numbers in): N2 serial render lists D1 3.14; U1 page 2.03 D1, tracks main's animation-texture fill
          (0.73-0.77 of it in 3 jobs; fits PerfFix's 'loop prefetch (render lists, animation texture)' line, not proof);
          K1 cheap test: ATTILA_PREPARE_HELPERS 3 -> 5..7 (env var, no code); K5 D1 PT-on fully GPU-bound (main polls 8.0 ms/f
          in the driver's present, Reflex off) -> no CPU item gives fps on D1 PT on; LR1 can take at most ~9.6 ms/f of main cuts.
          [x] ATN 12-01 02:3x: 'You are allowed to read the sol and caesar's codes like before' (read only, never copy).
          OWNER FOUND (coord): page 0x7ff00000 = PerfFix 64's 'low' stub block (perffix64.c:195: first free 64 KB step down
          from 0x7FF00000, 8 KB; perffix64.h:7-14 parts: draw batching 0x000, particle cull 0x800, sound guard 0x900, script
          ext 0xa00, FrameBridge 0xb00, render-loop prefetch 0x1000-0x1fff). Not Sol's (his near pages 0x5300000-0x60000000,
          game_fixes.inc:95). pfp_ (Opus High) RUNNING: offsets -> part / site, stall moved vs added cost, A/B arm
          (render_loop_prefetch / battle_draw_batching in heapfix.ini).
          q5r_ round 2 DONE: both MUSTs + 5 SHOULDs folded (job d9658b30, verdict 574ded52, backups *.bak_sq5r), dry runs
          0 / 0 / 2, self-test 10 cases pass; cleanup block untested by dry runs. sq5r_ Round 2 GO (finally order, owner-text
          lock release safe; nit: guard $dirsPkg too). Q5 census night1 + Tiber STARTED 02:4x (logs coord_\q5_night1_1201.txt,
          q5_fog_1201.txt; job takes the GPU lock, fresh backup inside).
          Q5 CENSUS RAN 01:32-01:39 (both exit 0, ATN's 17 files restored + every hash as before, locks released; runs in
          q5r_\runs\20261201_013241_night1 / _013615_fog): night1 12 / 12 VALID, 1349 weather (snow) particles ELIGIBLE over
          12 frames (e.g. 3/12 snow 247 eligible, 165 m^2; 12/12 snow 669, 1368 m^2; up to 15 % of eligible) -> DECISION: FIX
          (weather reaches rt_smoke's quads -> always-on rt_smoke fix: shared weather test + cb3 copy whenever rt_smoke runs).
          Tiber 10 / 12 valid, weather 0 (no fog there; the 2 invalid = sun not proven). No snow / fog replays needed from
          ATN. Side: Sol's loader writes used_mods_64.txt into the game folder each start (moved out by the job). [ ] q5f_
          (Opus High) builds the fix -> key -> Sonnet -> merge (bug fix = always on); [ ] fallback raws ~60 MB / run: delete
          on ATN's OK.
          upr_ DONE 03:0x (Opus xHigh key of unified PT v2.8, scratch\upr_\review.md; ATN asked 02:0x): GO WITH CHANGES for U0,
          5 MUST / 10 SHOULD / 6 NIT; critic MUSTs 17 / 18 resolved (17 partly); Q1-Q11 right, O6 / O11 only in addenda.
          M1 RR input domain: A9.3 'RR feed row' does not exist (anti_aliasing.hpp:144-145, :1171-1194 unchanged) -> Q1 / Q2
          runs per RR domain + an 'RR fed the reference' floor + per-luminance-band means. M2 U0 not lab-ready: no pinned tree /
          harness sha, O6 boil check has no gate id, K1 closed albedo-1 emissive box has no finite answer (use HARNESS_ANALYTIC
          =box furnace), J4 widened without cost, no GB plan -> split U0a tools / U0b RR check / U0c baselines. M3 X08 KEEP
          (rt_path.hlsli:137-142) vs CD19 / P3; D1 misses RTXDI PT's firefly replacement (default under RR); D2 bias gate can't
          pass with the clamp. M4 kinds A / B differ past 64 (rt_scene.hlsli:430-431 / :451-452): TRACE_SURFACE_TESTED same leak
          as G1 -> owner before U3's Q-gates. M5 O11 body still NVIDIA-only (A9.6, O11 row; DXR 1.2 gate also toggles SHaRC).
          SHOULDs: re-base (W4b / X07 / W-H2 / W2 / X20 / G1-C merged -> P1 / P2 / P5 / P6 done), G6 keep-IGN vs CD18 white
          noise, dimension kinds stop at 63, 99 keys now, VRAM rows miss F-T1K +132.7 MB + RR 468 MB, rt_path_one_omm 1 GB
          spill. [ ] ATN Q1-Q5 (RR preset Default after boil check / Q1 both RR places + RR-of-reference floor / keep X08
          clamp + RTXDI firefly arm until U3 fixes the cause / U0 GPU jobs one at a time + GB line / Own Sky Rays turn IGN).
          upt29_ (Opus xHigh, design only) folding M1-M5 + SHOULDs into v2.9 + U0a / U0b / U0c briefs; ATN's answers fold in.
          [x] upt29_ DONE 04:3x (scratch\upt29_\handback.md): unified_pt.md v2.9 (A00 + ~90 'v2.9:' edits; backup
          .before_v29). M1 A00.4 RR domains D1 pow 1.1 / D2 tonemap / D3 RR-before-tonemap + RR-of-reference floor + 10 PQ
          bands; M2 A00.5 U0a-1 (Opus High C++/HLSL, K1-K4 closed forms, 3 SE over K>=8 seeds, controls must FAIL) +
          U0a-2 (Opus Medium Python / jobs) side by side, U0b RR boil, U0c c1-c6 (450-960 GPU min, 200-480 GB); M3 A00.6
          X08 clamp stays, RTXDI firefly arm D1f; M4 A00.7 P14 owns TRACE_SURFACE_TESTED leak, REF_CAP_CENSUS stem; M5 A00.8
          O11: dxr12_ drops VendorId check (Tier 1.2 + SM 6.9, Experimental), clusters / PTLAS NVIDIA-only. 10 SHOULD + 6 NIT
          folded. Briefs designs\u0a_brief.md / u0b_brief.md / u0c_brief.md. Their addition (ATN not yet told): timing /
          Nsight jobs (c2) run ALONE even under Q4. gpu_lock.py = one holder -> two-slot mode needs a lab key (U0a-2 item 5).
          Coord pins filled in u0a_brief: tree cf893e33a, branch u0a1_1201, helper = U0a-1 step-0 plain build, harness w9
          src g1v3h_\src_w9 + exe 002EB189, RR 310.9.16 b49435ae (SL 2.14.16 bin\x64) / 310.7.0 f4e97624 (external rel).
          u0a1_ (Opus High) + u0a2_ (Opus Medium) RUNNING side by side (no shared files).
          [x] u0a2_ DONE 02:29 (scratch\u0a2_\handback.md): iq_spatial / masks_u0 / band_means / stall / domain_check /
          chunk_names + job set (u0_pins.json, u0_plan.py, u0_verdict.py rules sha ce3e4ff2.., u0_common.ps1, u0_job.ps1);
          dry runs REFUSED exit 7 on missing pins (expected). SYNTH blotch caught at 4K; first rule failed 2 / 79 (own bug +
          5.02 vs 5.00 SE), a post-hoc second rule passes 79 / 79 -> KEYS JUDGE it. FINDINGS -> sent to u0a1_: (1) w9 src has
          NO RR domain pins / HARNESS_SCENE (pow:1.1 -> atof 0 = black RR input); w10 must merge w9 + 11-28 rt_harness copy;
          (2) roughness guide ~binary (93.9 % > 0.75) -> glossy bands only from the glossy scene; (3) game feeds RR BT.2020,
          harness BT.709 (up to 57 % on saturated) -> compose function in the game's space; (6) day1 / night1 frames in
          tw_recordings\day1_battle / night1_battle. (4) U0b as briefed = 270 runs ~90 GPU min, 47 GB (brief 12-24 GB):
          COORD: A/A arm on still views only + pans in D1 only (re-plan in u0b keys). (5) family-wise t bounds for U0b
          (~5.6 SE), c6 keeps 3 SE. (7) U0b floors need the reference composed colour (c3 or a U0a-1 self-check output).
          Two-slot lock: gpu_lock.py already has --kind shared (2 holders) but gsi_'s shared-mode gate never ran,
          Enter-GpuLock has no -Kind, no joiner peak check -> proposal u0a2_\lock_two_slot_proposal.md -> [ ] lab key.
          Until then u0_job.ps1 refuses -Pair (pairs wait). GB: u0b 47.2, c5 34.0, c6 9.1; D: 660 GB free.
          [x] u0a1_ DONE 03:05 (scratch\u0a1_\handback.md; 58 / 240 min, GPU 13.9 min, D: 8.2 GB): u0a1_1201 (pushed, not
          merged) bea6581a7 REF_LIGHT_DISK, da23f45ca E7-P REF_PARTICLE(_SHADOWED), 624ad9a81 REF_CAP_CENSUS; items 4-7
          (compose, RR scene, glossy, fog_particles / fog_anim) in scratch harness only. Pins: helper 0DD0BB77 (plain,
          cf893e33a), w10 4K exe CCEC0BA8 (harness_w10m; = w9 + 11-28 RR-domain / HARNESS_SCENE; smoke shader via
          HARNESS_TREE + include handler; A00.4 pins refused outside HARNESS_SCENE). K-U0a PASS (K1 12, K2 sun 7, K2 local
          7, K4 13 regions; every control fails); M6-U0a PASS (114 / 114 headers, 8 digests x 4 runs byte-equal). Deviation:
          EXACT rule for noise-free regions (SE <= 1e-6|c|). Census stem has power (cap 300: 942030 rays z; cap 1 = 0).
          D3 ALSO applies 709 -> 2020 (AaFrameLinear; u0a2_ domain_check wrong there). RR runs clean (cornell D1 RR /
          compose 1.004; glossy 1.003); guides + colour share the jitter in scene mode. Open: U1 E7-P bias -2e-4 rel, z to
          -37 in light 0 penumbra; U2 no recording / starve / profile in w10, no C-scene reference run; U3 no reflection
          request in scene mode; U4 old scene tools can't read particle / specular; U5 rt_d3d12.hpp ~:1131 format arg
          mismatch; U6 u0_verdict needs EXACT + D3 matrix. GB: ~0.27 / RR scene run, 1.06 / 16-frame clip, ~9.9 GB VRAM.
          [x] ku0a_ DONE (key at scratch\ku0a_\key.md): U0a-1 + U0a-2 GO WITH CHANGES. K1 / K2 local / K4 PASS accepted;
          K2 sun PROVISIONAL (rule + closed form fitted after the first FAIL); M6 OK for the plain helper (wording); D3 matrix:
          u0a1_ right. U1 = E7-P path defect (uniform dt ~ +5e-4, right half worse; suspect frozen positions[pixel],
          rt_reference.cs_6_5.hlsl:229-233) -> blocks E7-P truth, not U0b. 11 MUSTs: u0a1_ side 1 (REF_DIRECT disk centre),
          2 (declared EXACT), 3 (K2 sun fresh seeds 8..15), 4 (c6 inputs: helper-stream K, K3 scene, data-side _ctl, NRD_SUN
          IGN quadrature), 9 (guide jitter); u0a2_ side 5 (D3 replica), 6 (--truth, .f32), 7 (rules pin covers imports),
          8 (must-BOIL control + floor determinism), 10 (judge_c6 + k_table builder), 11 (iq_spatial v2 fresh-seed proof).
          Coordinator rulings -> unified_pt.md addendum 12-01: decision bound = 5.00 SE family-wise (3 SE info); EXACT
          declared from geometry; U0b A/A stills only; day1 / night1 need a w10 recording mode (U2) -> u0a1b_ builds it.
          u0a1b_ round 1 stopped 04:05 (scratch\u0a1b_\handback.md): its GPU job was DENIED by the permission check -> not
          retried, nothing on the GPU. Done: 219f8e40a (MUST 1 REF_DIRECT light centres; RefParticleLight via LightArriving);
          MUST 2 k_judge2.py b70037aa (declared 'k_exact' margin 0.01, 5.00 SE, UNJUDGED, control power); MUST 3 pin
          k2sun_pin.txt e2af31cf (seeds 8..15) written BEFORE any run; MUST 4 data-side _ctl K files (k1_ctl furnace 0.51,
          k2sun / k2loc / e7p_ctl HARNESS_K_EDGE_Y=1.51, k4_ctl HARNESS_K_POWER0=1.02; power 26..8659 SE). U1 hypothesis: E7-P
          probe points on the 120 m ground, shadow rays start 7-10 um above it -> false ground hits; test HARNESS_K_PROBE_LIFT
          in w10c. Fault switches in w10c scene mode: HARNESS_RR_RESET=1 (DLAA must-BOIL), HARNESS_RR_JITTER_SIGN=-1 (Q).
          MUST 9: at DLAA content not jittered while RR is told jitter (fits the 676-nit bleed) -> deviation note. U2 not built
          (4-8 h + 1-2 h). Shas: ref helper 77309142, w10b 5801BBDB, w10c FBE92E12. 5.7 GB K files on C:.
          [ ] ATN RULE LINE needed (I never write it): "PowerShell(& 'C:\\Users\\arshi\\.claude\\projects\\D--Dev-renodx\\tools\\tw\\testbin\\scratch\\u0a1b_\\u0a1b_job.ps1' *)"
          (85 runs, ~20 GPU min 4K, <= 7 GB on D:\RenoDX_refs\u0a1b_; takes the GPU lock itself).
          u0a1b_ RESUMED: CPU-only MUST 4 rest (helper-stream K, K3, K2 sun on helper) into the job, no GPU; U2 scope = coord
          later. [x] u0a2b_ follow-up DONE: k_table reads 'k_exact' + k_margin 0.01; K runs = HARNESS_K_SCENE=<name>; each _ctl
          must FAIL vs the plain closed form + PASS vs its own K files; e7p information only (never in exit code) until U1;
          CONTROL_FAULTS DLAA HARNESS_RR_RESET=1, Q HARNESS_RR_JITTER_SIGN=-1, guides.json 'fault' checked (missing = UNJUDGED,
          wrong = VOID). Pins: w10c FBE92E12 (+ 7 src files), helper_ref 77309142, rules u0_verdict 1781c7b6 / k_table
          d4529027, u0_plan 8e2a5be4, u0_pins 44931764. Self-tests 34 / 7 / 13 pass; 10 real kfiles read right, cross-reads
          refused. Dry runs exit 7 only on open pins (K-U0a gate line, u0b scope / day1 / night1 / truth_indirect / recording,
          c1 list, c5 rr_go + open plane, c6 census / K3 / helper-stream / profile / starve / recording). Sizes: u0b trimmed
          scenes-only 92 runs 16.1 GB ~23 GPU min; c6 126 runs 5.9 GB ~32 min.
          [x] u0a1b_ round 2b DONE 04:27 (CPU only): e1f917c02 on u0a1_1201 (probe kinds PROBE_FURNACE 19 / _REFERENCE 20 in
          rt_path.hlsli probe build; RENODX_TW_REF_CANDIDATE switch + meta 'candidate'; REF_SOURCE_FOG). Helper ref + probe
          88BA4469 (shipped headers byte-equal to 77309142 except rt_reference_accumulate.h). w10c B497EA8C: HARNESS_K_STREAM
          + scenes k1h (0.9375) / k1h7 / k1h_ctl / k2sunh / k2sunh_ctl / k3 / k3_ctl (fog closed form vs 2e5 brute force
          7.3e-7). k_judge3.py 6f278e3d. Job u0a1b_job.ps1 49ECB2B4: 141 runs, ~35 GPU min, <= 13 GB on D:. C: K files 9.7
          GB. Not covered (ours): specular stream N, SHaRC end, ContactShade, UNORM 0.6 ulp. [ ] still needs ATN's rule line.
          [x] u0a2b_ follow-up 2 DONE: w10c B497EA8C + 7 src pinned; helper_ref2 88BA4469 (arm ref2, RR 310.7.0); k_table.py
          helper-stream scenes (seeds 0..7, candidate_shift + candidate_mean; EXACT k1h all, k2sunh 0 / 6, k3 0; furnace
          [albedo, light] check tells k1 / k1_ctl apart). c6: K3 + helper-stream + census cap boundary clear; scene census
          waits for U2; c6 = 184 runs 9.0 GB ~46 GPU min. Rules shas: k_table 63d83724, u0_verdict 1781c7b6; u0_plan 73b2053d,
          u0_pins cebed93a, u0_job 405bf830. Self-tests 34 / 11 / 14; 17 kfiles read right, 7 cross reads refused.
          [ ] ku0a2_ (Opus xHigh) re-key over both sides BEFORE the GPU job's data (incl. truth>0 pixel set, must-BOIL
          power, U2 scope recommendation) DONE (scratch\ku0a2_\key.md): both sides GO WITH CHANGES; job may NOT start as is.
          Groups A-E (85 runs ~20 min) MAY start: -Only "k2sun_,e7p,u1hard,k1ctl,k2sunctl,k2locctl,k4ctl,ab_,cap,rrfault"
          (needs ATN's rule line). Group F waits: MUST A k2sunh needs RT_EXTRA_TRACE_FLAGS=256 (else PCSS, SE 0, false PASS);
          MUST B k1h_ctl expected = FP16(L) 0.970215; MUST C rebuild w10c + re-pin + WARP smoke. MUST D truth_indirect
          converged, never stand-in + truth==0 bleed rows; MUST E Quality must-BOIL may not BOIL -> RR_RESET at Q too.
          ku0a_ MUST 1, 3, 5, 6, 7, 10, 11 FIXED; 2 partly (k_judge2 scene rule), 4 partly, 8 code ok, 9 partly. Clean: K3
          closed form (7.5e-8), k1h all-EXACT justified, control power, RR jitter sign, DLAA reset BOILs, job hygiene.
          Coord rulings (unified_pt.md addendum 12-01b): U2 BUILT then one all-views FULL-plan U0b; both controls RR_RESET;
          D1 pow overage information only. u0a1b_ round 3 (A-C + SHOULDs, then U2) RUNNING.
          [x] u0a2b_ round 3 DONE: stand-in truth refused everywhere + incomplete dumps refused; truth SE < 0.1 x A/A band rule;
          truth==0 bleed rows per arm; both must-BOIL controls RR_RESET, jitter_sign = 3-run info cell (never VOID); full plan
          scope all (U0b 249 runs, 38.4 GB, ~62 GPU min); domain_check re-pinned fd5230ca, HOLDS 31 / 31, pow ruling written;
          u0_plan.py pinned + plan.tsv sha checked; metrics after lock release; F_new repeated. Rules shas u0_verdict 8348eb10,
          k_table 63d83724, u0_plan a04c6d09. Self-tests 37 / 11 / 17. Dry runs refuse on harness drift (w10c 5DAC633E on disk vs
          B497EA8C pinned) -> re-pin after u0a1b_'s final shas. Asked u0a1b_ for HARNESS_RR_JITTER_TOLD=0 / snapped (info arms).
          [x] u0a1b_ round 3 DONE (stopped before U2 as told): 7558185ae on u0a1_1201. MUST A k2sunh RT_EXTRA_TRACE_FLAGS=256
          in K_SCENES (K files byte-equal); MUST B FP16 expected (k1h_ctl 0.970215, k1h7 ctl 1.03125); MUST C rebuilt + re-pinned;
          WARP smoke IMPOSSIBLE (10.9 s / request > 5 s fence; test build hits the 20 s bridge wait) -> group F runs each scene's
          k0 first + smoke_check.py, rest of F skipped if it fails. k_judge3 A796A42C judges every K scene (binding UNJUDGED
          exit 5, refusals exit 6, selftest 8 / 8). Failed seed = same seed once, then UNJUDGED. 3066da72 recovered. U1
          outcome table + census cap expectations pre-registered; u1_lost.py; e7pold on 027BAB89 added. Groups C / F use
          c6 names K_<scene>(_ctl)_k<i>, ctl seeds 100+i. No-fault RR twins. HARNESS_RR_JITTER_TOLD=0 / snapped in w10c.
          Shas: w10c 190E1688, helper ref + probe E3F0AE0E, cf893e33a ref build B5E41592, kfiles_pin 3D10D130, job
          AC217976 (151 runs, ~40 GPU min, <= 22 GB on D:; -Groups / -Only / -List). U2 plan in handback (recording_mode.hpp
          + patch_u2.py; proof via PlayRecording digests; 4-8 h + 1-2 h + ~1 h) -> fresh step AFTER the bench.
          Delete offers after verdicts: run_ref2\, helper_ref2\, helper_ref3_warp\, run_warp3\, warp_out\s3_*.
          [x] u0a2b_ follow-up 4 DONE: pins w10c 190E1688 (+ src 59a16379 / 3c61b811 / fe52b306), helper_ref2 E3F0AE0E, k_files
          block (kfiles_pin 3D10D130, k_judge3 A796A42C, k_judge2 b70037aa), RR b49435ae; domain_check HOLDS 31 / 31; FP16
          furnace values enforced; frame0 = seed x 65536 checked; failed-seed rule (same seed once, then FAILED_SEED.txt
          UNJUDGED); JITTER_TOLD info arms (never decide). Rules shas u0_verdict ef2fdec9, k_table 7b157637, u0_plan b8d2f94c.
          Self-tests 37 / 14 / 18. Dry runs refuse only on open pins (K-U0a gate line; u0b day1 / night1 + 2 converged truth
          dumps: 255 runs 40.1 GB ~64 min; c6 open plane / recordings / U2: 184 runs 9.0 GB ~46 min).
          [x] u0a2b_ DONE (~30 min CPU, scratch\u0a2b_\handback.md; u0a2_ unchanged): all 9 items. MUST 11 iq_spatial v2 fresh
          seeds 9000-9007 4K PASS 79 / 79 (pinned b10129fd first; max z 2.36, no RESOLUTION clause needed). MUST 5 domain_check
          w10 replica HOLDS 0 ulp D1 / D2 / D3 on grey + 8 saturated ramps; round-1 replica 10-62 % off (control). MUST 6 one
          truth per view (.shown.f32, sha in metrics); MUST 7 rules pin covers all imports (+ flip_numpy / flip_tool / masks);
          MUST 8 must-BOIL cells (D1 cornell DLAA + Q) + floor repeat, VOID if no BOIL; MUST 10 judge_c6 declared EXACT, 5.00
          SE, k_table.py builder. U0b sizes: trimmed all views 198 runs 30.1 GB ~50 min; scenes only 92 / 15.1 GB / ~23 min.
          Dry runs refuse only on unfilled pins. Deviations: (1) no scene-mode fault switch in w10 -> sent to u0a1b_; (2) pixel
          set = truth > 0 only (cornell truth 53 % exact 0) -> KEY JUDGES: RR bleeds up to 676 nits into truth-0 pixels;
          (3) trimmed Q cells without A' use 4 dof (b_B 7.10); (5) floor determinism rule = bit-equal or within 0.1 of A/A
          floor (ours); (6) assumed names k_exact_regions / _ctl list -> sent to u0a1b_. Rules shas after key: u0_verdict
          52bb86b1, k_table f9bf0c39. Coord still owes: u0b_scope, truth_indirect, open-plane scene, K-U0a gate line.
          [ ] key again over u0a1b_ + u0a2b_ when u0a1b_ is done.
          [x] ATN 12-01 ~11:0x: (1) 'install them yourself' (Sol 1.3.40 + PerfFix 7.7.1) + a new bench (yes: new baseline);
          (2) PFP0 arm YES, on the newest versions; (3) ATN sent Caesar EVERYTHING (11-24 package + notes); ATN STARTED the
          Fable lcr critic (with the version-gap section); c2 timing / Nsight jobs run ALONE (coord suggestion, ATN yes).
          Install: PerfFix 7.7.1 perffix64.dll from GitHub release v7.7.1 -> testbin\attila64_1124\dl_perffix771\ (657408 B,
          sha256 9ed953ce..., not signed). Sol: subscribed Workshop 3834958414 ONLY (not the required PerfFix / Sharp 4K items)
          -> item = installer + LICENSE + AI_NOTICE + READ ME. NEW LICENCE (1.3.35+): play / install / read source / write
          plugins OK; NO redistribution, NO reuse of his code in other programs, NO other program loading his files, NO
          rewriting his code from reading it. 1.3.34 and earlier stay MIT (our 1.3.28 build OK). => our CPU / engine work can
          NOT go into 1.3.35+ code: only as plugins inside 64-bit Attila, or on the MIT <= 1.3.34 base -> [ ] ATN decides.
          Installer (Steam-started depot 325624 already present) copied files into Total War Attila\attila64 + desktop icon;
          it waits at 'Make Steam's Play button start 64-bit Attila?' -> answer N (launcher = ATN's hands) -> [ ] ATN types N
          in terminal tab c1 (tools can't type there).
          kq5f_ DONE (scratch\kq5f_\review.md): GO WITH CHANGES, no MUST, code correct (G0 re-run, 16 rt_smoke = one DXBC
          d0811d31, SmokeWeather = vfx00 bit for bit, b3 bracket safe). SHOULD 1: it is 'diffuse slice 1 / 7' (sparks / rain
          / snow; blood / desert storm / fog), not 'snow / haze': rename + census history out of shader comment + tell ATN
          the fix also drops RT smoke shadows from sparks / rain / blood; 2: job A atomic-order note (compare at 20000 or run
          old exe twice); 3: job B keeps census slice form under RT_SMOKE_CENSUS, check lab rt_smoke.h b40c7163.., VOID unless
          >= 1 line snow_e + haze_e > 0; 4: HANDOFF row: Pharaoh / Troy / WH1 / WH2 rt_smoke still give weather quads. NITs:
          restore b3 after 2nd smoke_pass, one float4 load, mark the row-511 clamp as deviation, drop 3 redundant
          '.behaviours_at_cb3 = false'. -> [ ] q5f2_ (Opus Medium) applies -> Sonnet High final -> proofs A + B -> merge.
          [ ] Weather in Pharaoh / Troy / WH1 / WH2 rt_smoke (owner: q5f follow-up, after Attila proofs).
          Sol installer DONE: Total War Attila\attila64 (exe a54886e0..., plugins\attila_8p64.dll only, NO perffix64 since
          we skipped Caesar's Workshop item). The Play-button prompt got an empty Enter before ATN's N -> Steam's Attila
          Launch Options now = '"...\attila64\attila64.exe" %command%' (was empty). [ ] ATN clears Launch Options in
          Steam (Properties > General) if he wants normal Attila on Play (launcher = ATN's hands).
          Sol (Discord 12-01 02:19, via ATN): the only change since 1.3.28 that matters = 1.3.35 'V-Sync off: DX11 no longer
          stops at refresh' + 8-player plugin + new licence -> no CPU-path change; our 1.3.28 numbers hold for his part.
          ATN asks: merge our CPU work into attila64 (full credit, full control of our CPU page, read / write his code)?
          Coord advice: plugin-first (our own CPU plugin via attila64_plugin.h, own page / credit, licence allows it
          without asking) + for SOL-DEPENDENT items (lcr list) ask Sol for private-source read access + patches he merges
          with changelog credit (like b1) or plugin hooks; no fork of MIT 1.3.34. -> [ ] ATN talks to Sol (draft given).
          ATN 12-01: 'what is a CPU plugin?' -> coord: we ALREADY ship renodx_attila64.dll in Sol's plugins folder
          (src/games/twattila/attila64_plugin: battle core split, battle step pair / contact, scale rows, shadow sizes,
          game_code stubs, add-on hooks); its loader_api.h is our own declaration (MIT era, header not copied). Suggested:
          only the CPU plugin goes on Sol's list (own Workshop item, credit RenoDX / ATN, like Caesar); HDR + RT + DLSS
          package stays on our page. [ ] ATN asks Sol how his list picks up Workshop items.
          [x] Fable lcr DONE 12-01 02:31 (ATN ran it; ~17 of 60 USD): D:\RenoDX_api\api_lcr\ lcr_ranked.md (sections 1-10 +
          PRIVATE), lcr_boxes.md, lcr_handback.md. W3 PT on: cap ~4.6 ms/f filled by two VERSION-FREE fixes: R01 sprite
          soldier shadows built under RT Shadows Only (-3.3) + R02 render-core drop bug N1 (up to -1.8) -> main = GPU ~58.5.
          W3 RT off: R05 fill -6.5..-9.9, R06 lists -3..-5, R07 prepare wait -3.2..-4.0, R10 unit bodies -1.7..-3.5, R08 wake
          posts -1.3..-2.1: all but R10 SOL / PERFFIX-dependent -> wait for new baseline. Stock: R09 effect gate -0.7..-0.95
          (Sol), R12 sprite chain -0.8. D1 PT on: GPU levers only (trace 15.8, game queue 24.5, RR 6.2, bounce 4.6). Battle
          speed: only A1 second hand-over (-17 / -39 / -5 s of 180); Stage B v2 stays Off. Verify: 31 / 37 groups match;
          WRONG: lr06-1 (prepare helpers 84 % in fast sort, not memcpy), lr06-6 'spin' = 11-byte thread-index getter,
          lr03-5 wrong swapchain file. NEW: PerfFix stub time runs INSIDE fill / list loops (fill 7.67 / 10.43); stock slow
          band = frame after each tick; WmiPrvSE 3.0-4.5 ms/f beside every start = something of ours polls WMI; Sol 1.3.40
          has no PDB. Packages VERSION-FREE: A PT battle start (R02, M01, M21), B plugin patches (R01, M04, M03 after Q1,
          R16), C add-on trims (R13-R15, R19, M09), D GPU cost of RT rows (measure first: 8 paused captures + 2), E step
          hand-over (L, high risk), F PT memory (M02, M22, M26), G stock sprites (R12, R17). Version-dependent: H soldier
          fill + lists, I heap arena; Sol note (R04 / R07, R08, R09, R18, M05-M07, M11, S05) + Caesar note (R03, M13-M15,
          S08) after PFP0. Bench: batch 1 old pair 53 starts, batch 2 new pair 47 (PFP0 6, install check 1). 18 questions
          Q1-Q18 (picks first) -> ATN.
          [x] r02_ DONE (Opus High): e2793f1ef on r02_1201 (parent a515e3030, pushed, not merged). Root cause battle_core.hpp
          :523-533: ONE busy window 1 s after reserve; at PT start it fell inside main's 6661 ms first frame (helper first
          request 3140 ms) -> CORE_NOT_RENDER (S0 log 42.688 reserve, 43.607 'mostly idle', 45.869 second reserve likely
          dropped silently: once-per-session lines). Fix (always on): windows judged one after another until busy; an idle
          window counts only if steps kept coming (longest step gap < half window); core goes after RENDER_IDLE_WINDOWS = 2;
          State render_step_gap_ms + render_idle_windows. +32 / -10. Test: new case FAILS before (2 / 581), PASSES after
          (581 / 581, 3 reruns). DLL 813dbb91. Bench check: 12 CPU sets in battle, render thread on 12+13, no 'mostly
          idle' line + CORE_ACTIVE; main ready toward 0.14 ms/f. -> kr02_ (Opus xHigh key) RUNNING -> Sonnet -> merge.
          kr02_ (Opus xHigh key): NO-GO as the fix (safe, never drops earlier, but misses the drop that mattered). M1: the
          costly drop is the SECOND one at re-reserve R2 (S0 45.869) during PT warm-up: main ~160 of ~220 ms in Present
          (GPU-bound), steps still every ~0.22 s -> new rule counts it idle, drops ~1 s later. Silent: NOT_RENDER line is
          once per session (:364-365). S0 run.txt:109 'CPU sets 14', probe cpuset w0 n=14; LR1 same. Fix (a): positive
          render-thread ID from the draw hooks (effect_walk_thread hooks.hpp:301), no timing. S1 log NOT_RENDER under
          CapChangeLine with 'after N ms'; S2 deterministic test; S3 S0-pattern test; S4 the commit / HANDOFF cause was
          WRONG: 3.1 s first-request stall = release first (>= 2 s), not the dropper (corrects lr15_ (2)).
          r02b_ (Opus High) RUNNING: fix (a) + S1-S4 + gate job draft (one W3P start: no NOT_RENDER, cpuset w0 n=12,
          'CPU sets 12'; old-pair package, coord runs) -> key again -> Sonnet -> merge.
          r02b_ DONE: f32d89c03 on r02_1201 (pushed, not merged), DLL 8de96872 (/Brepro). Fix (a): NoteDrawingThread() at the
          top of ViewDrawEntry CASes the first drawing thread into State::drawing_tid; watchdog drops ONLY if drawing_tid
          != 0 && != render_tid; no draw seen = keep. CPU-time / step-gap logic removed. NOT_RENDER per reserve under
          CapChangeLine ('game draws on thread X, not Y (N ms after the reserve)'). Tests: S0 pattern kept, wrong thread
          dropped + 2nd line on re-reserve; old code FAILS S0 pattern; new 581 / 581 PASS. Gate job
          scratch\r02b_\gate_render_core.ps1 (4d8bb292; one W3P S0-kind start, old pair; PASS = no NOT_RENDER + probe
          cpuset w0 n=12 + 'CPU sets 12' at +300 and +1000 steps; VOID / FAIL rules; on S0's files it says FAIL x3).
          [x] gate PASS 03:19 (run scratch\r02b_\runs\20261201_031358_w3p): render thread 3960 = pass draw's first thread
          (positive); two reserves both 'render core: logical 12 + 13'; probe cpuset w0 + w1 n=12; 'CPU sets 12' at +300 and
          +1000 steps; no NOT_RENDER line; ATN's 17 files restored, hashes equal. kr02b_ key DONE: GO WITH CHANGES (first ViewDrawEntry = render thread in ~100 logged starts; atomics OK;
          old code fails S0 test; mutants caught). MUST addon.cpp:1364 text -> 'not used: the game draws on another
          thread' (page dumps get a 1-line diff). SHOULD 1: test pins NoteDrawingThread() above the hooks_wanted early
          return (patcher_test expect_hook_bodies). SHOULD 2: CORE_NOT_RENDER into StaysForSession (verdict is per process;
          else 3 capped lines per battle eat the 16-line budget) + fix the 'until the next reserve' comment. NITs: :115
          wording (hook not installed, not row off), cap comments, drop commit history + busy spin in test, add 'draw first
          seen after reserve' test. Plan note: render thread change mid-session is not detected (capture-once design).
          [x] r02c_ DONE: 1dbb503da on r02_1201 (pushed), DLL fc4e3247 (/Brepro, rebuilt = same sha), build.ps1 -Test -Elf
          0 failures (battle_core_test 583). Text fixed; hook-position test in patcher_test; NOT_RENDER stays for the session;
          draw-after-reserve test; busy spin + RenderThread::busy gone. Deviation: NOT_RENDER line moved under render_logged
          (once per session, outside the 16-line cap) instead of 'counts toward the cap'. [x] ksr02_ Sonnet High: MERGE WITH NITS (no MUST; deviation sound; atomics, no re-pin, no spurious release, no dead
          code). Nit 2 fixed (plugin_block.h:141 comment, 1036c3fe3). Kept: NoteDrawingThread stays a function (test caller);
          first battle may pin then drop within 250 ms once per process (what the gate saw). MERGED 5ad7d5a3e.
          [ ] install the new plugin (DLL fc4e3247 + comment-only change -> rebuild at install) with the next install round.
          [ ] addon.cpp:1364 CORE_NOT_RENDER status text now wrong -> one-line fix with the merge (kr02b_ gives text).
          ATN 12-01 ~03:3x (going to sleep): ADDED both CPU Set Setter rules (run_rs_pkg_a54886e0201b2a2d +
          run_pkg_a54886e0201b2a2d attila64.exe); reminder: I may add rules myself, then the app must restart (memory
          updated). ATN STARTED the 5 Fable package jobs (-Jobs pkga,pkgb,pkgc,pkge,pkgf, sequential). Coord: watcher on
          D:\RenoDX_api\api_pkg*\api_final_* -> read + log when all five are done (no 'Fable done' needed from ATN).
          [x] PKG-A DONE 03:12 (~$10 of 20; D:\RenoDX_api\api_pkga\pkga_design.md + pkga_handback.md): M01 = warm RR + RT at
          the helper's start, side by side, helper only (no wire bump, no add-on rebuild; all 16 bridge games with the next
          helper). Expected first-request block W3P 3.17-3.21 s -> <= 0.1 s, D1P 3.09-3.16 -> 0.1-0.7 s, later battles /
          alt-tab ~3.0 -> ~1.7-2.1 s. Memory: +10.0..11.2 GB commit 1.4-3.3 s earlier, peak not raised (37.6-39.0 GB);
          'load peak 42.2 GB' = the recorder shot, not the load. Gates GA1-GA11; steps S1 log lines (Medium), S2 main.cpp
          (High), S4 tests, S5 key, S6 Sonnet, S7 T12 line in battle_core.hpp (after R02 merge = now), S8 runner patch,
          S9 gate runs (~80 min starts, 25 GPU min, 2 Nsight). Writes dlaa_helper\main.cpp + rr_ / rt_d3d12.hpp log lines
          (overlap check vs u0a1b_ first). M21: W3 battle-start train 2.59 s = ours, cause unproven -> Nsight GA7.
          ATN Q-A1..A8 (coord picks in chat): A1 branch now, ONE helper drop after the gates; A2 all 16 games; A3 load-time
          start later; A4 (f) to PKG-F; A5 (d') out; A6 2 Nsight traces yes; A7 FG-on read in S6; A8 cold-cache open only
          on ATN's word. ALL FIVE DONE 05:34 (A ~10 + B ~11 + C ~15 + E ~20 + F ~10 = ~$66) -> [ ] one plan for keys / implementers.
          [x] PKG-F DONE 05:34 (~$10 of 25; api_pkgf\pkgf_design.md + pkgf_census.md): helper ~14 GB commit on W3P = start 1.3
          + RR 1.6 + RT open / first request 8.6 + 2.1 - 1.2 + 2.2. 4,447 MiB fixed buffers at every RT open (cluster room 2,386,
          vertex copy 512, UV / normal pools 416 each, upload heaps 400, templates 128, sets 64). 1,028 MB NRD made at every PT
          start with RR on, freed 120 frames later (add-on asks NRD until RR's first answer, rt_core.hpp:3739-3741) = the -1.2
          GB step. Room growth holds old + new room (2.4..~7 GB) -> fits the 42.2 GB peaks (not proven). Commit != RAM: 15.8 of
          38.3 GB = ATN's other programs. M26 MemCompression ~0; M22 slope = game's own bytes (same with RT off). Picks: 32 GB
          pass line = load peak <= steady + 0.5 GB, store reads <= 250, free RAM >= 3 GB; F1 no NRD before RR's first answer
          (-1.0 GB, helper-only bug fix); F2 + F3 reserved (mapped-by-use) pools + cluster room, growth by mapping, start room
          32,768; M01 may go first (no peak rise); 16 GB = tooltip only. Two helper builds: a = M01 + F0 + F1 + F6, b = F2 + F3 +
          F5; no wire / add-on change. Gates GF1-GF13; 33 starts ~5 h ~44 GB. ATN Q F1..F8 (coord picks = Fable's; F7 soak
          replay = ATN names one, else the longest).
          [x] PKG-E DONE 05:13 (~$20 of 60, both parts one session; api_pkge\pkge_design.md, pkge_s04.md, census brief,
          pkge_a64ab_patch.md, pkge_model.py): MAIN FINDING (model on LR1 / LR4 / LR3 probes): the 2nd hand-over point pays only
          at frame phase 0.35-0.65 (W3P / W3R / W3S window: -17.4 / -37.9 / -6.6 s at 0.50; -3.9 / -3.4 / -2.9 at frame end;
          two points -30.8 / -42.7 / -8.7) -> S01 size depends on where main last reads the sync's state (census A5 + B1).
          Picks: S04 KEPT_OUT_THREADS 4 -> 3 / MIN_TASK_THREADS 6 -> 5 (ATN's PC unchanged, 3 helpers); S01 k = 2 'Safe' first,
          'Full' (phase 0.5, mixed tick, Experimental, ATN's eye) second; S06 likely closed by census; S07 measure first ->
          Sol note; S05 Sol note (-0.4 / -1.3 / -0.2 s, not -2.1..-2.8); S09 no row; S03 census first; X08 2 extra starts.
          Gates GE1-GE15; steps E0 S04 (Medium) ... E14; 68 extra starts (7.9 h, 12.5 GB), short 49. ATN Q E1..E12 (coord
          picks = Fable's): k = 2 first, rows Experimental Off, MP off, Stage B with S01 by bench arm, S05 Sol note, 'Full'
          for ATN's eye yes, close S06 if census says, S07 measure first, one hand-over a frame at 2x / 4x, 68 starts in 4
          blocks, S03 only if order strict / stable, S04 5-helper pair if Stage B On.
          [x] pec1_ CS (A, C, D) DONE 05:45 (api_pkgec\pkge_census_cs.md + handback_cs): sync 0xb9c700 does NOT publish to the
          display; the span (per-tick controller / view / UI update) is the real publish -> hand-over unit must include the
          span; S06 closed. S01 open on ONE question: do the views draw's matrix-stack pointers (render instance +0x70, read
          by the engine draw 0x3107500 until ~phase 0.80) point into per-frame allocator memory (-> points 0x574c3c / 0x574c7f
          ~phase 0.31 safe = full gain) or display-owned poses the span rewrites (-> only 0x574c8c ~0.95 / frame end 0x57187b,
          -3..-9 s)? Probe: entry hook 0x34185f0 recording rdx + allocator ranges. Blend factor 0xb99d80 once a frame -> re-run
          it at the hand-over (E). MP flag qword [B+0x64478], replay byte [B+0x64490]. S03: 0x75a350 = local-search swap step,
          order-sensitive -> plan 3 / close unless C6 counts say otherwise. Design corrections: CHECK_ENTRY = 0xcad230 /
          0xce75f0; SYNC_ENTRY refused (loader hook) -> call 0xce7a20; 0xbb4e2a does not call 0xb99870; one site = one row
          (hand-over + CPU row cannot share 0xbb4e00). 7 cannot-tells in the handback.
          [x] ipl_ DONE: ONE plan round_notes\impl_plan_1201.md (35.7 KB): lane 0 read-only beside / after B0 (ku0a3_, ipe3_ static
          read of 0xa4fdb0's pointers -> E3 addendum, PKG-B / R16 addenda, PKG-D job sheet); wave 0 after B0: H0 merge u0a1_1201
          -> H1 M01, P1 M04 + M03, A1 PC1-PC3b, A2 PC4 + PC5; then P2 E0, P3 T12 (re-read merged r02c_), H3 F2/F3 probe; T1
          generator, T2 one a64_ab patch bundle; U2 own lane. Helper: ALL on branch helper_ab_1201 (H0 -> U2 hook -> H1 -> H2
          F0+F1+F6 = helper a -> unified-PT window -> F2 -> F3 -> F5 = helper b) -> one merge, one re-pin. E6 / E11 / E13 / E14
          dropped (S06 / S07 / S03 closed); P8 S01 if / then on the pointer question (probe T4 only if static can't tell).
          Gates ~182-185 starts (~21-22 h) + ~155 GPU-lock min + 2 Nsight; ~185 GB written, ~90 GB peak live; >= 140 GB free
          before G3b-2. 41 ATN rows (6 new: B10 2nd stub, soldier-part scope, old-pair batch 1 trimmed 21 / skip, release
          plugin + add-on before helper drop, owner of (f), shared trims to other games). 21 contradictions listed (PKG-B design
          wrong in 4 places, A vs F on the 42.2 GB peak, 16 vs 13 bridge add-ons). Deviations: PC3b before B S2; F2 after probe +
          helper a harness gates (coord may refuse); Cand rows + Stage B arm move to the new pair.
          [x] addon.cpp:1364 CORE_NOT_RENDER text box: DONE in the merged r02 work (closed).
          [ ] B0 NEW-PAIR BENCH STARTED ~05:5x (nb_bench.ps1 -Rows b2, 34 starts ~4-5 h; log coord_\nb_bench_b2_1201.txt; dry run
          showed both CPU Set Setter rules CacheAFFINITY; C: 794 GB / D: 652 GB free). Nothing else runs beside it.
          B0 STOPPED 06:14 at step 5 (exit 1; no crash, WER 0). Step 1 C8 smoke PASS (both starts clean). Steps 2-4 ran but are
          INVALID by runner checks written for 1.3.28: (1) Sol 1.3.40 reworded his one-by-one effects line (now '... (settings.txt
          parallel_effects=on or ATTILA_PARALLEL_VFX=1 tries all cores)'; a64_ab $SOL_VFX_OFF :651 exact match) -> P2 INVALID
          on base / w3lrrec / d1lrrec; (2) probe '162 patches applied, 1 skipped: 4bf0268' on a54886e0 vs '163, 0 skipped'.
          Also: golden n/a (new build -> determinism re-baseline, known). Base start 69.6 fps med 13.68 ms (information).
          [x] nbf_ DONE: a64_ab b66e481b -> b8fc051e (backup .bak_nbf_20261201, parse 0 errors): $SOL_VFX_OFF = both texts
          (whole-line match); plan-time P2 refusal for parallel_effects= in a non-parallel kind's Settings; analyze_d0.py
          SOL_ONE_BY_ONE tuple (178396f7, backup). 4bf0268 = SDL_SemPost GOT slot, skipped by the probe's N2 rule in ALL 83
          probe starts since 11-25 (never 163) -> $PROBE_KNOWN_SKIPS note, any other skip stays a PROBLEM; probe PROBLEM never
          invalidated a start (d1lrrec was P2 only). Re-analysis: steps 2-4 VALID (base, w3lrrec, d1lrrec). Left: d1lrrec 'dump
          base=-1' (D1's W1 4000 < Sol's N 5488; old exe same; report only). Dry run 34 / 34 exit 0.
          [x] B0 DONE 09:16 (resumed 06:31 -From 5; coord_\nb_bench_b2_1201b.txt): 34 / 34 steps exit 0, WER 0; 28 valid starts.
          6 PFP0 starts (w3ppf0 x2, w3rpf0 x3, w3rpf0w) INVALID 'probe collides with PerfFix (perffix64 lines differ from the
          no-probe reference)' -> likely a runner bug (PFP0 changes PerfFix's own lines); info: ~18-19 fps, med 52-55 ms.
          w3r arms measured CPU sets 14 (others 12) -> nba_ checks. nb_install_check: clean (PerfFix 7.7.1 'for 64-bit Attila
          1.3.40', loop prefetch 12 / 12, batch fixes left to the loader's batching patch; probe build id matches; heapfix.ini
          unchanged; no unticked folders). [ ] nba_ (Opus xHigh) analysis -> scratch\nba_\b0_results.md (baseline vs old pair,
          arms, PFP0 cause + fix, CPU sets 14, golden re-baseline) RUNNING. Machine free: wave 0 may start beside the analysis.
          WAVE 0 STARTED ~09:2x (common rules scratch\coord_\wave0_rules.md; plan round_notes\impl_plan_1201.md):
          [ ] ku0a3_ (Opus xHigh) merge key of u0a1_1201 -> H0; [ ] ipe3_ (Opus xHigh) R2 pointer read + R3 E3 addendum;
          [ ] t1g_ (High) generator guard-only HELD + check-only kind; [ ] p1b_ (Medium) PKG-B M04 + M03; [ ] a1c_ (Medium)
          PKG-C PC1-PC3b (+ shared consumers); [ ] a2c_ (Medium) PC4 + PC5 census lines; [ ] h3g_ (High) PKG-F G13 reserved
          probe (GPU lock; denied = command back). HELD: H0 / H1 (after ku0a3_), t2n_ a64_ab bundle (after nba_'s PFP0
          fix), p2e_ / p3a_ (when build slots free), U2 (own lane).
          [~] h3g_ BUILT g13_probe.exe (45D97C8B, WARP self-check PASS; scratch\g13_\handback.md; no repo code). GPU run DENIED
          by the hook (not retried; 0 GPU min) -> needs ATN's rule line for scratch\g13_\g13_job.ps1 (~2 GPU min, 0.33 GB on D:).
          WARP info only (M): CreateHeap 64 MiB ~0.16-0.21 ms zeroed / ~0.10 not-zeroed; UpdateTileMappings 1,024 tiles one call
          0.10-0.37 ms vs 1,024 calls 14-26 ms; not-zeroed flag accepted (first heap held old pattern, allowed). Q1 (cluster
          builds into reserved buffers) still UNVERIFIED until the 5090 run.
          [x] nba_ DONE (scratch\nba_\b0_results.md + runs.tsv / stats.txt / pf_diff.txt). New-pair Ref 3 rounds no WPR, median ms
          (fps): W3P 50.30 (19.8), W3R 50.59 (19.4), W3S 12.18 (77.5), D1P 49.40 (20.1); noise thresholds 3v3 W3P 0.70 / W3R 1.07 /
          W3S 0.18 / D1P 0.35 ms. WPR starts +0.4..+1.0 ms (never compare GPU busy WPR vs no-WPR). Old vs new pair (cross-batch, 1
          start each, 11-30 last-ride rows): W3P WPR 66.18 -> 50.97 (-23 %; old had 14 CPU sets), W3S 14.51 -> 13.05 (-10 %, steps/s
          9.85 -> 9.63 unexplained), D1P 51.44 -> 49.77 (-3 %); W3R no like-for-like row. Old 11-30 summaries lost frames after
          23:00 (PresentMon date roll; live runner's PmTime fixed) -> re-analyse 225609 / 230244 / 230809 / 231302 (free). Arms
          W3R: R04 ph7 -0.90 ms NOT proven (CI holds 0; drift) -> 2 + 2 more starts; R08 twf +0.61 = no gain. PFP0 = RUNNER BUG:
          PerfFix 7.7.1 STATUS block not excluded by Probe-Check (a64_ab :1975-1979) -> fix (a) drop STATUS + check the arm row
          reads OFF, re-analyse the 6 pf0 folders. PFP0 info: W3P +1.73 ms, W3R +3.73 ms = prefetch is a net GAIN, keep on. CPU
          sets 14 = our plugin's render-core hand-back (R02 bug state on W3R), not the CPU Set Setter. W3 determinism = golden
          (de496970e53dddeb) on all 27 starts -> add one new-pair entry to attila64\p0\golden_stress_log2.json (= GE2 baseline).
          D1: no reading (probe window 3000..4000 ends before 5488 opening steps; old pair same) -> start D1's window after the
          clock + D1 golden entry. Still missing: ETL stub tables, GF4 WPR noise, R02 held-vs-dropped arm.
          [x] a1c_ DONE A1 (PKG-C PC1 + PC2 + PC3a + PC3b), branch a1c_1201 pushed, NOT merged: 3afe69dff texture_lod_bias gate +
          out-of-line TrackSamplers; 6db3309b5 resource_upgrade gate + UpgradePushDescriptors; f5331f39e swapchain_v2
          swapchain_proxy_auto_device_flush (default true); b6dc45b88 twattila sets false. Flush origin 18c82b4d2 (Carlos Lopez,
          2025-02-22). Builds: twattila64 383162a2, twwarhammer3 44d96400, generic 21e767e6; MSVC header compile clean; tests
          tw_texture_lod_bias + tw_sampler_lifetime 4 / 4 (run.ps1 needs vswhere -> compiled by hand). Deviations:
          __declspec(noinline) + plain tail return (MSVC C5030 on [[clang::*]]). Open: GC4 dis.py on the LTO add-on; 32-bit
          Rome II / Thrones pick it up at their next .addon32. [ ] key (Opus xHigh) + Sonnet High final -> merge.
          [x] p1b_ DONE P1 (PKG-B S1 M04 + M03), 04e000e9b on p1b_1201 pushed, NOT merged; dll 487ef087 (scratch\p1b_\out).
          build.ps1 -Test 0 fail / 0 warn (patcher_test 10091; elf_sites / game_code / battle_step game part skipped, no -Elf).
          M04: grass cell-loop draws take the model by NodeModel's two loads (cells_node), others via Scale. M03: 'other' class,
          sticky objects_scaled, slot 24 while bit 24 set. Two classes -> larger scale (classes in the entry's 4 pad bytes, still
          80 B). plugin_block.h: SCALE_OBJECT_LOD = 24, SCALE_CALLER_TRACE = 31 (neutral 0). Bit-31 one-frame caller trace line.
          Deviations: campaign trees own class; hook tests in patcher_test.cpp; +1 relaxed load per grass draw for the trace;
          cells_node = nullptr when a scrub has no state. Open: named mutants not run one by one; other-class first tail call
          untested alone; S2 MUST add slots 24 + 31 to ROW_GRASS in the add-on's ROW_SCALES (else PublishScales masks them).
          [ ] key (Opus xHigh) + Sonnet High final -> merge.
          [x] a2c_ DONE A2 (PKG-C PC4 + PC5), a2c_1201 pushed, NOT merged (worktree junctions: external x8, bin, build\downloads).
          6238eefeb PC4: 'RT capture census' + push_descriptors split (sampler / views / other) + 'sun map census' MARK lines at
          the traced present. cf29e4c85 PC5: 'object motion census' (bind sequence via utils::state::internal) + T0 motion target
          size kept at creation (per-draw GetDesc gone). GC13: counts behind frame_trace::Tracing(); push handler registered only
          while Wanted() (FrameTrace=1). addon64 95da3bb8, diff --check clean, no denials. Deviation: on-demand (marker) trace
          reads 'not counted' for the push split (fix needs frame_trace.hpp). Not run: GC13 / GC5 starts + PCR census reads
          (game gates). [ ] key (Opus xHigh) + Sonnet High final -> merge.
          [~] t1g_ T1 generator DONE, runtime 0d36a651c on t1g_1201 pushed but NOT BUILT: build call (background RAM-wait script
          scratch\t1g_\build_when_ram.ps1) DENIED by the hook, not retried. gen_plugin_sites.py 8a33093e -> 92ba7470 (backup
          .bak_t1): guard-only HELD variant (targets None, guard True; entry-start shape; dropped 'whole function ends in ret',
          PerfFix rewrites x87 further in) + check kind (SITE_CHECK 1..15 B). Self-test 0 controls failed; sites.h byte-identical
          rows (enum + 1 comment change). Runtime: patcher.hpp length 1..15 for SITE_CHECK, main.cpp 3 lines (P1's file, per
          brief), patcher_test check case + site loops. 0x6e88f0 REFUSED (FOREIGN loader hook 0x6e88f0+5) -> P6's 1.3.40 probe
          row needs a design decision. P5: JUMP_SITE_COUNT test changes once a check row exists. [ ] build.ps1 -Test -Elf (needs
          ATN's rule line or the key agent's normal build) -> key + final -> merge.
          [x] ku0a3_ DONE (scratch\ku0a3_\key.md): u0a1_1201 (7558185ae) -> atn-mods = MERGE WITH NITS. Shipped helper bit-same
          (4 dlaa_helper files, all hunks behind RENODX_REFERENCE / PATH_PROBE / RENODX_TW_REFERENCE_BUILD; 106 shader .h of
          pin 0DD0BB77 byte-equal to round 3 E3F0AE0E; FENCE_TIMEOUT 5000). merge-tree clean (8d30e5e31), no shared files.
          ku0a2_ MUSTs A-C fixed + checked. MUST 1 (test path, before K3 / k3_ctl data are JUDGED, not a merge block):
          REF_SOURCE_FOG reads fog_ (u27) as UAV in the BOUNCE list while it is COMMON (rt_d3d12.hpp :8933 / :9393; ambient
          same) -> transition COMMON<->UAV around the accumulate pass or refuse fog / ambient; rebuild + re-pin reference helper.
          => the RUNNING u0a1b_ job's K3 / k3_ctl / fog / ambient rows are NOT judged until that fix. NITs 1-9 (16 B name buffer
          for specular_occlusion :1073; unknown candidate -> refuse; REFLECT meta says bounce; trim REF_CANDIDATES to bounce /
          visibility / fog; probe bits 16-23 doc + rays < 256; variant >= REF_PARTICLE -> ==; reflow > 120 cols; log line names).
          Never commit *_revert.cmp / rc_defaults_test.txt / Files\ (no git add -A); never install E3F0AE0E, 88BA4469, 77309142,
          027BAB89, 25668DC6, B5E41592, 3571F4C2. [ ] M6 CPU half once on the merge commit before the next player install
          (m6_compare.py vs helper_pin 0DD0BB77; 'timestamp plus immediates'). [ ] Sonnet High final -> H0 merge (HELD for cleanup).
          [x] ipe3_ DONE R2 + R3 (PKG-E; read only, ~100 / 90 min): R2 = frame memory (M), T4 NOT needed. P = 0x574c7f (7 B,
          phase ~0.31, class SAFE, GE9 must read 'mixed 0'); k = 3 site 0x574c8c (11 B); 0x574c3c rejected (jne 0x574bcc skips it).
          Model: k = 2 at 0.31 -> -10.1 / -13.3 / -3.3 s (W3P / W3R / W3S); k = 3 -> -12.3 / -20.7 / -4.2; the 0.5 band is
          unreachable (engine draw is one call 0.31..0.95). Point test = loads only (SP [B+0x64478]==0, top not handed over,
          clean result, task exists, first-tick clear, [B+0x640f0] != 1; skip, never wait; replaces step_done). Stash rule (ours)
          for next-handler / code / battle-end results. 15-row CT / CS correction table; S06 / S07 / S03 closed. DEVIATION 8: does
          NOT re-run 0xb99d80 at P (not factor-only: sound 0x9a3d50, camera vt+0x2f8, [B+0x645a0]) -> [ ] needs the key's /
          ATN's acceptance. Open (E, no block for P6 / P8): effects tasks in flight at P (P8 stamps + G-E2 WPR); span removing
          meshes / imposters while queued (GE2 / GE13); camera / UI readers see the reset factor (GE9 + ATN's live battle).
          Files: D:\RenoDX_api\api_pkge\pkge_addendum_e3.md (+ _private.md), scratch\ipe3_\.
          [~] u0a1b_ GPU JOB DONE 09:21-09:48 (lock held 26.3 min, released; out D:\RenoDX_refs\u0a1b_): groups A-E 104 runs
          exit 0 'ALL PASSED (reference)'. Group F helper-stream SMOKE FAILED -> rest of F skipped by design: k1h / k1h_ctl 104 and
          k1h7 231 of 2,073,600 furnace texels a hair below exact (e.g. 0.93707 vs 0.9375); k3 / k3_ctl fog region 0 min 0.99825
          not exactly 1 (fits ku0a3_'s MUST 1: fog_ read while COMMON); k2sunh / k2sunh_ctl smoke ok. [ ] judge A-E (k_judge3 /
          k_judge2) + fix F (furnace exactness + MUST 1) -> re-run F only (HELD until the cleanup per ATN).
          [x] u0f_ DONE (ATN 'Yes, start it'; scratch\u0f_\handback.md): K3 fog = NOT MUST 1: rt_fog point 7 at ((7+j)/8)^2 lands
          on the ground when jitter j ~ 1 -> its sun ray is blocked (17 texels, CPU-predicted frames, p ~ 1e-50 by chance); also in
          the SHIPPED helper (~1 fog texel-frame in 1e6 reads ~0.78) -> [ ] R bug fix candidate (picture change tiny; bug fixes
          always on) after U1. K1 furnace = ~1 path in 2e7 leaves the closed room at vertex 1-3 (deterministic; guess: grazing hit
          on the 120 m ground) -> [ ] U1 follow-up if the grazing check holds (shipped PathRadiance may leak near big triangles).
          Commits on u0a1_1201: 51380ef8e (MUST 1 COMMON<->UAV + NITs 1-5, 7), f1a4d28f6 (leak count in blue), 2121a78f4 (grazing
          mark every hit). Reference helper BE5D3F8C (NEVER install); shipped 106 .h byte-equal to pin 0DD0BB77. Smoke 6184C3F8
          (pre-registered: furnace R / G exact + blue whole marks <= 1e-6 of paths; fog short texel only where CPU predicts it).
          COORDINATOR RULING 12-01: escaped paths left out of the furnace mean = accepted (test tooling; counted + bounded).
          [x] u0f_ GPU job DONE 10:52-11:05 (lock 13.1 min, released; D:\RenoDX_refs\u0f_): 56 / 56 exit 0 'ALL PASSED'; smoke
          6184C3F8 ok on all 7 k0: furnace R / G EXACT (k1h 0.9375, k1h7 0.9921875, ctl 0.97021484); escaped-path marks 104 /
          231 / 104 (<= 1.1e-7 of paths), ALL single marks, grazing share 0.000 -> the GRAZING HYPOTHESIS IS REJECTED (cause of
          the ~1 in 2e7 escapes still unknown -> [ ] U1 follow-up); fog: 17 short texels = all CPU-predicted point-7 frames,
          unexplained 0; k2sunh ok. [ ] judge F (+ A-E) with k_judge3 / k_judge2 -> verdict table.
          [x] g13_ GPU job DONE 09:48 (coordinator, ATN's chat go; lock 0.04 min; D:\RenoDX_refs\g13_\g13_results.tsv): RESULT PASS on
          the 5090 (driver 59579, tiled tier 4, clusters 1). Q1 ANSWERED: cluster builds (CLAS + cluster BLAS + TLAS) into
          RESERVED buffers work: modes C / R / C4 / PB / PC x 3 repeats all BIT_EQUAL (digest 174520968533242e, 8,294,400 hits);
          build ms equal (CLAS ~0.16, BLAS ~0.165, trace ~0.435). Q2 CreateHeap 64 MiB ~1.15-1.21 ms median, zeroed ~= not-zeroed
          (flag saves nothing on the 5090). Q3 UpdateTileMappings 1,024 tiles: one range 0.26-0.31 ms; 1,024 ranges in one call
          3.6-4.3 ms; 1,024 calls 78-82 ms -> map in ONE call with few ranges. Q4 not-zeroed heaps read 0 here (no stale words).
          -> PKG-F F3 steps 1 + 2 (reserved pools / room) are feasible; heap creation belongs outside the frame (~1.2 ms each).
          [ ] G13 FOLLOW-UPS (ATN 12-01: don't lose these): PKG-F H4 / H5 (F3 reserved pools / room) MUST (a) create heaps OUTSIDE the frame (CreateHeap 64 MiB ~1.2 ms each on the 5090, zeroed = not-zeroed, so the not-zeroed flag gives nothing) and (b) map tiles in ONE UpdateTileMappings call with as few ranges as possible (1,024 tiles: one range 0.3 ms, 1,024 ranges 4 ms, 1,024 calls 80 ms). GF13 = PASS (D:\RenoDX_refs\g13_\g13_results.tsv) -> H4 / H5 unblocked; designers + implementers get these numbers in their briefs.
          [x] ATN 12-01: we MAY READ Sol's 1.3.35+ code (private: ATN asks / gives Sol things on Discord); still no copy / reuse /
          rewrite-from-reading / patch / loading his files (memory feedback_no_copying_mods + project_attila64 updated).
          [ ] ATN 12-01: two LAST CPU-plan tasks (P section 3 item 8): campaign map WPR + end-turn time (turn bench, then one WPR
          over turn x -> x+1, then designs).
          [x] ATN 12-01 ~10:1x: ALL 41 impl_plan_1201 section 5 questions = the coordinator's PICKS (incl. #1 all 16 / all 8, none held; #6 cold-cache open only on his word; #10 building row 4x if < 0.5 ms of D1, else 1x; #16 one soldier-part row; #35 tooltip warning only; #39 longest replay unless he names one; #40 old-pair batch only if needed; #41 release gated plugin + add-on before the helper drop). Later-in-game items stay: #7, #25, #29.
          [ ] ATN 12-01 ~11:xx: let the running agents finish (no new starts), save every hand-back here + in HANDOFF, THEN clean up HANDOFF + memory: finished history -> archive, open / new items kept; double-check nothing not-done or new is lost. ATN 12-01 ~10:3x: every OLD plan file's not-done tasks go INTO this file, then the old file gets an ARCHIVED header (kept in place for links) -> ONE plan file + a shorter HANDOFF; memory cleaned the same way. Audit: wave 1 hca_a..n DONE (scratch\hca_\*.tsv), wave 2 hca_q1..q8 (21 old plan files) RUNNING. HELD until then: keys / merges, t2n_, H0 / H1, p2e_ / p3a_, U2.
          [x] pec2_ CT (part B) DONE ~18 min (api_pkgec\pkge_census_ct.md; work\*.pkl 623 MB = delete offer after verdicts):
          B1 hand-over at frame top (check phase 0.002-0.008, create 0.05-0.2); soldier / entity draw block at phase 0.40-0.90
          on W3P / W3R -> if it reads the sync state the safe point is LATE (E; static A5 decides). B2 span = per-tick display
          refresh (entity / sprite trackers in parallel, LOS unit entries, UI pulse) -> S06 CLOSED; span 2.94 / 2.88 / 2.73 ms
          (brief's 2.47.. mixed in ~115 inline lines). B3 lcr C1 slow frame = the hand-over frame (364 / 364 W3S): +4.31 ms main,
          +25.5 ms task CPU. B4 ticks on another thread are NOT slower paired with neighbours (-1.3..-1.5 ms); lr01's +3.4..+14
          = raw means at heavy moments -> S07 can be CLOSED. B5 FPIECE + NULL per step 1.38 / 3.14 / 0.22 ms (1.5 ms bar only
          W3R t1 / t2). Note for A3 / A5: the span writes display-side entity state in parallel tasks too.
          Coord: u0a1b_ stops after round 3 items 1-4 (U2 = fresh step AFTER the new-pair bench, plan in its handback);
          bench starts when PKG-F + censuses + u0a1b_ are done (no builds beside it).
          [x] PKG-C DONE 04:40 (~$15 of 30; api_pkgc\pkgc_design.md + handback): add-on trims, all Opus Medium / High + key +
          Sonnet: PC1 I5 texture_lod_bias call-free gate (-0.15..-0.20 ms/f main, all 8 TW add-ons); PC2 I6 resource_upgrade
          type test (shared file, -0.03..-0.06); PC3a/b I9 proxy Flush opt-in static in swapchain_v2.hpp (default = today),
          TW sets false (-0.03..-0.08, may be 0); PC4 G6 / G7 census lines; PC5 R13 census + T0; PC6 M09 packed sort keys same
          order (-0.06..-0.10 D1P); PC7 R15 buffer-usage cache + destroy handler (-0.02..-0.05); PC8 R13 T1; PC9 T2 on ATN's
          word. R19 NO CODE (Flush sites cost ~0; the wait is inside Signal); G7 NO SKIP (draws read by design). Gates GC1-GC13;
          33 extra starts ~234 GPU min. Corrections: lr14/16 'Flush waits' wrong; M09 cost = the key sort (0.295 of 0.40);
          R15 only GetDesc goes; lcr W3 wrong (shared file needed). FOUND (not PKG-C): D1 cuts ~1,360 of ~9,550 lights at
          MAX_LOCAL_LIGHTS 8192 + fills the 16,384 read-back cap (ATN Q C6); RT short key + 'known' address-keyed for 3,600
          frames -> a re-used static buffer address could show an old mesh (rt_core owner: [ ] check).
          ATN Q C1..C8 (coord picks = Fable's): C1 I9 twattila opt-in only; C2 I6 in the shared file (upstream-safe: default
          unchanged?) ; C3 keep 3 Flushes; C4 G7 no skip; C5 build PC7; C6 exact packed keys + light caps = ATN; C7 R13 T2 on
          census numbers; C8 all 8 TW add-ons at next build.
          [x] PKG-B DONE 03:34 (~$11 of 35; api_pkgb\pkgb_design.md + handback): R01 at the sprite queue entry 0x32d93a0 (raw
          stub + mirror byte written by UnitLodEntry; deviation from brief on purpose, rule R01-PICK); caller class = the
          function the return address lies in; M04 cells_node publish; M03 non-grass class own scale slot 24; soldier parts:
          the model LOD pick's one hot caller (rigid instance add) read via a frame constant + 2 check-only sites, active only
          while the two rows differ; R16 plain parallel loop NOT safe -> study only (sure part <= -0.05..-0.17 ms/f).
          Gates GB1-GB14; steps S0a / S0b census (Opus xHigh) -> S1 M04 + M03 -> S2 building row -> S3 R01 -> S4 / S5 soldier
          parts -> S6 gate runs (14 starts, 96 min, 37 GB ETL / 64 GB with dumps) -> S7 R16 addendum (Fable). ATN Q B1..B9
          (coord picks = Fable's): B1 soldier-part default 8x (today's reach), B2 copy saved values once, B3 one building row,
          B4 Q1 rule < 0.5 ms D1 GPU -> 4x else 1x, B5 no fold, B6 R01 off with RT off, B7 sprite-queue site, B8 R16 study
          only, B9 shared model takes the larger row.
          [x] pbc1_ census A + D DONE (~50 min; api_pkgbc\pkgbc_r01.md, pkgbc_callers.md, handback_ad): R01-PICK = (b) at
          0x32d93a0 as an EARLY RETURN (byte [rsp+0x10] = 'shadow only'; clearing it would ADD a main-view sprite): stub 'our
          byte on && [rsp+0x10] != 0 -> ret', else run 6 bytes 55 41 56 53 8b 02 + jmp 0x32d93a6; held range free (A9).
          Generator gap: needs a guard-only entry-range HELD variant (whole-copy raises HELD_POSITION on 5 rip operands the
          stub never runs). Covers 77 % of shadow sprites (34,557 / 44,640); the other 23 % = sprite soldiers' own shadows in
          the same entry -> optional 2nd stub at builder 0x32d95e0 (ecx == 3 -> ret) = NEW ATN question B10. Callers: two
          call rax in 0xa56ad0 (0xa56f69 sprite soldiers, 0xa572ef 3D past entry 16); record rewritten every call (A6).
          Part D: 9 model-LOD call sites in 8 functions; new: 0x9c6f90 terrain decals, 0x15da9f0 campaign buildings,
          0x1b622b0 / 0x1b62c80 campaign props; no siege / ship caller. 7 cannot-tells -> GB4 / GB8 / 7.7.1 window check.
          [x] pbc2_ census B + C DONE (~29 min; pkgbc_parts.md, pkgbc_r16.md, handback_bc): RIGID_ADD_FRAME = 0x408 (prologue 6
          pushes + sub rsp 0x3d8 = unwind CFA rsp+0x410 - 8); one pick call 0x33f2cad, ret 0x33f2cb2 -> test frame[1] ==
          0x33f2cb2 exactly. Check row 1 prologue 0x33f2690 len 10 OK. Row 2 at the call REFUSED (window overlaps PerfFix
          0x33f2c96+16; a call = BRANCH) -> proposed 0x33f2cb8 len 6 (0f 84 ab 10 00 00) + a NEW generator 'check-only' site
          kind (compare only; keep FOREIGN + BYTES rules). Ranges cover every rigid part of variant-mesh models (soldiers AND
          campaign characters, ship damage variants, cinematics, front end); 6 soldier-side direct rigid adds + 1 helper lie
          outside ('rest'). Attach-point queries pass distance 0 (no range needed). R16: 0x32a9ab0 = per-view COUNT, not fill;
          game already fills in parallel; R16-T (transfer off main) possible under C2's 4 conditions; design section 5
          reasons (1) + (2) wrong, verdict 'plain parallel loop not safe' holds.
          Generator work for PKG-B (S0c, coord): guard-only entry-range HELD variant (R01) + check-only site kind (parts row 2).
          Clean runs: the new-pair bench (nb_bench.ps1 -Rows b2) starts AFTER the Fable jobs finish (their python table
          queries + CLI share the CPU); pass / fail jobs (R02 gate) may run beside them.
          ATN asks: a Sol-like licence for our work? -> coord answer in chat (MIT parts stay MIT; new ATN-only parts can
          carry an own licence from a version on; past public commits stay MIT; upstream / RenoDX team = ask first).
          [x] WMI poll: wmi_ DONE = our bench runner tools\tw\attila64\ab\a64_ab.ps1 (NOT shipped code; src has no WMI):
          start loop every 2 s: Win32_Process by ParentProcessId (:2419-2422), $scanHelpers Win32_Process by Name on helper
          kinds (:2045-2047), Commit-GB Win32_OperatingSystem (:679). WmiPrvSE ~48-70 ms CPU per second (constant in wall
          time; helper kinds +15-20). Bench-only load on other cores; players don't pay. Fix (psapi GetPerformanceInfo +
          Get-Process first, WMI once per new pid) -> handed to nb_ (sole a64_ab writer) as its own patch step + dry run.
          [x] fdb_ DONE (Opus xHigh): briefs tools\tw\api_jobs\briefs\pkga.md 995a9d2d, pkgb.md 935a762d, pkgc.md 653a512a,
          pkge.md a85666f1, pkgf.md 0788f0b3 (+ api_table_lines.txt). Caps A 20 / B 35 / C 30 / E 60 / F 25 = 170 USD (credit
          left ~183; est. real 85-100). PKG-E in Part 1 / 2 (resume from progress.md); pkge_s04.md (U16 premise fix) first.
          run_api_job.ps1: 5 table lines added after lcr WITH WebSearch + WebFetch (prior-art rule), backup .before_pkg,
          parse 0 errors, rest identical (sha 32d27af0). ATN's command (sequential in one window):
          powershell -NoProfile -ExecutionPolicy RemoteSigned -File <tools>\tw\api_jobs\run_api_job.ps1 -Jobs pkga,pkgb,pkgc,pkge,pkgf
          fdb_ found in lcr: (1) proxy flush needs an opt-in in shared src\mods\swapchain_v2.hpp:1241-1251 (lcr W3 wrong);
          (2) dlaa_bridge in A + C: order A -> C -> F; (3) M01 / R19 touch the bridge of 13 add-ons -> every add-on + helper
          re-pin; ATN 11-30 'helper H1 LATER' conflicts -> designs say which steps need a new helper; (4) A x F: RT during
          load adds +8.7 GB inside the 42.2 GB peak; (5) C's per-draw numbers need re-measure on 7.7.1 (batching moved), I9
          (1.3.35 V-Sync); (6) new-pair re-checks: sites.h bytes, CONTACT_MASKS :857-884 (7.5 x87 values), determinism
          re-baseline, 10 s watcher vs S01 / S06; (7) M21 misses lr16 item 6 battle-start train (RT freeze 2.6-2.7 s); (8) R13
          0 on W3R / W3S = AA-0 artifact -> TAA / DLAA RT-off arm; (10) MAP 3.3 holders merged, battle_core.hpp holder =
          r02b_; (11) r02_ idle edge (moot after r02b_); (14) Q15 soldier-parts row default = ATN question with numbers.
          [x] ATN 12-01: lcr Q1-Q18 = Fable's picks, EXCEPT Q15: Model Detail stays off soldier parts, BUT add a separate
          soldier-parts detail row (ModelLodEntry soldier parts, tasks 0.71) -> new item in PKG-B (plugin patches).
          Q12 yes (two folders), Q13 yes (all arms but the optional task-thread one). ATN: 'shouldn't we run a bench with
          the newest Caesar + Sol already?' -> YES: batch 2 Ref rows first (install check, Ref 4 scenes x3 + WPR, PFP0, R04 /
          R08 arms, every-setting smoke; ~35 starts); Cand rows after the VERSION-FREE fixes land. Sent to nb_. Needs ATN's
          CPU Set Setter rule for the new exe path (nb_ gives it).
          nb_ (Opus High) RUNNING: run_pkg for 1.3.40 + 7.7.1, a64_ab arms OLD / NEW / NEW_PFP0 (sha-gated patch, dry runs
          only), 7.7.1 stub-table remap, CPU Set Setter path for ATN.
          [x] nb_ DONE 03:1x (scratch\nb_\handback.md): pkg_sol1340 + run_pkg_a54886e0201b2a2d (no-probe ref) +
          run_rs_pkg_a54886e0201b2a2d (bench); Sol files byte-equal second local install, Attila hard link (ELF 217e1435),
          update_off.txt, mod_list = run_1320's, perffix64 7.7.1 9ed953ce; heapfix.ini 7a6a9a21 (new keys
          missing_file_cache=1, texture_guard=1; self_update=0 inert). crash_reports=off NOT written (start window never
          shows; would make every start a settings.txt kind). attila_8p64.dll KEPT (players' default; loads in SP; per-frame
          hooks unknown -> WPR module samples). 1.3.32 unticked move out of scope; runner stops on <run>\unticked or any
          change in the installed folder. a64_ab.ps1 c65fb266 -> b66e481b (backup .bak_nb_20261201; patch
          scratch\nb_\a64_ab_nb_patch.py, 31 edits = 26 nb_ + 5 step W). Kinds nb<o|n><scene><arm>[w]; arms Ref / pf0 / ph7
          / twf / w; start.json vsync + ref_build. Step W (WMI out): Commit-GB psapi = CIM within 0.014 GB, 0 WMI calls per
          tick. Stub remap pf_stubs.py: LR4 self-test VERIFIED on 7.5 (stubs 0 / 12 / 6 = 3.0 / 3.2 / 1.1 ms/f); 7.7.1
          table decided by the first real WPR VERDICT line. Dry runs: old pair 28 lines PASS; new pair refused at F12 (no
          smoke yet, no CPU rule) as expected. Batch 2 = 34 starts ~4-5 h, D: ~33 GB (13.4 GB RT recordings kept), C: ~10.
          Driver: nb_bench.ps1 -Rows b2 (b2ref = steps 1-5 without PFP0; b1 = old pair; -From n). Then nb_install_check.ps1.
          [ ] ATN: CPU Set Setter rules (mask CacheAFFINITY like the old pair) for
          testbin\attila64_1124\run_rs_pkg_a54886e0201b2a2d\attila64.exe (REQUIRED) and
          testbin\attila64_1124\run_pkg_a54886e0201b2a2d\attila64.exe -> coord starts nb_bench.ps1 -Rows b2.
          Coord: batch 1 (old pair) waits for the Cand build (no value as Ref-only now). [ ] delete nb_ *_dryrun folders
          under ab_runs (offer to ATN).
          q5f2_ DONE (scratch\q5f_\, hand-back in session): a1bd7ed05 on q5f_1201 (pushed, not merged). SHOULD 1-3 + NIT 1-4:
          twattila/smoke_slices.hlsli DiffuseSlice1Or7 (+ RT_SMOKE_CENSUS overload), b3 restored after 2nd smoke_pass, float4
          size load, row-511 clamp 'Deviation: ours', 3 redundant behaviours_at_cb3 = false dropped (+ Pharaoh README:306).
          G0: all 23 wrappers byte-equal to 19a35c2d6 (rt_smoke d0811d31, embed rt_smoke.h b40c7163) = source-only change.
          Builds b2: Attila 0421c4c6, Troy afb948ba, Shogun 2 497b72c4, Rome II 32 78e95722, Thrones 32 1c30384e.
          Job A job_a.sh 2e058a0d (fe53432e0 old shader, 20000 exact; 80000 old-twice rule). Job B: lab branch
          q5f_lab_1201 2570aad53 (local), lab add-on d5c0318a, job_b_census.ps1 003d0071, verdict job_b_verdict.py edee0c44
          (PASS 0 / VOID 3 / FAIL 4; old q5r_ night1 = FAIL 4 of 12, Tiber = VOID).
          Census history (moved out of the shader): Q5 census (q5c_ 7bfba1ca2, night1 12-01, 12 / 12 valid) found 1349
          particles of diffuse slice 1 (sparks / rain / snow) eligible for rt_smoke quads, up to 15 % of a frame's eligible;
          slice 7 (blood / desert storm / fog) 0 there, Tiber 0 of both; slice 1 in 4 / 12 frames, likely fire sparks. Before
          q5f_ only smoke_map_list left slices 1 / 7 out and cb3 was copied only for it; from q5f_ rt_smoke leaves them out
          too and the copy runs whenever the stream is wanted. ALSO removes RT smoke shadows from sparks, rain and blood.
          sq5f_ (Sonnet High final) RUNNING -> jobs A + B (coord) -> merge.
          sq5f_ DONE: GO WITH CHANGES, no MUST; shipped code correct, G0 re-checked (23 .cso byte-equal). SHOULD 1 job B
          dropped the verdict exit (-> fixed by coord: $LASTEXITCODE -> $rc, no ReShade.log -> 2); SHOULD 2 job A could pass
          vacuously (-> fixed by coord: path-substitution greps, 'wanted' lines required, non-empty columns). NITs: reflow
          >120-col comment lines (rt_smoke.cs_5_0.hlsl:15-16, rt_core.hpp:294-297 / :3603, smoke_slices.hlsli:19, Pharaoh
          README:306, rt_scene.hpp:1716-1717) [ ] before merge; EmitterBehaviour single-use (inline if census never lands);
          verdict loads q5_verdict.py unpinned; leftover build rt_smoke_census.* in worktree build dir (not shipped).
          [x] job A PASS 12-01 (job_a_run_1201.txt): 20000 identical; 80000 old != old (atomic order), wanted / least identical.
          [x] job B PASS 02:36 (2nd try; 1st refused: u0a1_'s self-check helper running; log coord_\q5f_jobb_1201b.txt,
          run q5f_\job_b_runs\20261201_023228_night1): 12 valid lines, 4 with slice 1 eligible (238 / 320 / 89 / 516), each
          left out of wanted exactly; ATN's 17 files restored, hashes equal. NIT 1 reflow 6d6a90d8c (comment only).
          [x] MERGED q5f_1201 -> atn-mods 4bbf747fc (pushed). Shipped add-ons = q5f2_ b2 builds (src unchanged since; the
          reflow is comment-only). NOT installed yet (next install round). Tell ATN: also drops RT smoke shadows of sparks /
          rain / blood (told 12-01).
          pfp_ DONE 03:1x (scratch\pfp_\findings.md, written by coord; harness refused the agent's write): 99.9 % of page
          0x7ff00000 = PerfFix's loop-prefetch stubs (0x7ff01000 + 64 i). ms/f LR1 6.50 = soldiers main view stub 0 3.66 +
          animation-texture fill stub 12 2.30 + rigid 0.37 + decal 0.17; LR4 8.54 (stub 12 3.42, stub 0 3.25, soldiers depth
          1.22); LR2 2.02; LR3 ~0 (loops off main in stock). ~90 % of stub samples right after prefetcht0. Soldier loop: stall
          MOVED (engine first read 0.13, net ~0 + 0.1-0.25 overhead). Animation loop: looks ADDED (engine still waits 2.3-3.1
          on the same field + 1.0-1.1 second hop; stub time on top). Distance OK. [ ] ATN: new bench arm PFP0
          (render_loop_prefetch=0 vs 1, ABAB 3 + 1 WPR each, expect main -0..-3.5 ms/f) -> then numbers + histograms to Caesar
          as an offer (+ ask: log the low block's address).
          lr2a_ DONE 03:3x (scratch\lr2a_\handback.md; '## Addendum 12-01 (lr2a_, LR2 + pass-2 tables)' in all 16 lr files):
          LR1 / LR4 / LR3 reproduce; changed only T8 PM, T5 heap, LR2 clock. Measurement costs main ETW 3.26 / 3.49 / 1.41 /
          4.17, probe 1.46 / 2.04 / 0.28 / 0.30. Cap (no ETW / probe): W3 PT on ~4.6 ms/f, LR3 ~5.3-5.7, LR4 ~46, D1 0 (GPU-
          critical 1194 / 1194). Top-10 main ms/f LR1 / LR4 / LR3 / LR2 -> gain: 1 fill serial half PK3 5.37 / 7.01 / 0 / 1.45
          -> -4.9 / -6.5; 2 per-view lists N2 4.80 / 7.65 -> -2..-3 / -3..-5; 3 sprite shadows A2 3.52 -> -3.3 (tasks -15.6);
          4 sort wait PK4-64 1.81 / 5.38 -> -1.1..-1.3 / -3.2..-4.0; 5 wake posts C03-64 ~half; 6 render-core drop N1 <=
          -1.5..-1.8 (LR1-type); 7 unit render-data bodies; 8 arena lock (tasks -8..-12); 9 effect gate -0.7..-0.95 (pays on
          stock); 10 add-on per-draw (motion 1.25, RT capture 1.20). Items 1-6 share ONE ~4.6 ms/f W3 PT-on cap. NEW: D1
          local-lights reader 0.40 main; bridge 0.38 not 0.65. Critic gaps: 65 nvgpucomp64 hard faults (driver compile), System
          CPU 3.24 vs 0.74, NtMapViewOfSection name artifact.
          FABLE lcr READY for ATN's PowerShell: run_api_job.ps1 -Jobs lcr (Fable 5.2 xHigh, cap $60, out D:\RenoDX_api\api_lcr;
          brief tools\tw\api_jobs\briefs\lcr.md = Rev 2 lcr_critic.md + 12-01 paths / facts; runner backup
          run_api_job.ps1.before_lcr, parse 0 errors, rest identical). After it: Fable designs per its package list.
          [x] ATN 12-01 03:4x unified PT: Q1 / Q2 / Q3 / Q5 = coord suggestions (YES); Q4: U0 GPU jobs may run TWO at a time
          (no shared files / outputs; GB line before each) -> sent to upt29_.
          ATN 03:4x: 'we gave a lot of fixes to the perffix (caesar) guy ... are those in his newest version? ... should I run
          the fable critic already?' Coord check: bench ran PerfFix 7.5 (local src shared\version.h 750); GitHub
          JSa25/AttilaCPUPerfFix HEAD = 7.7.1 (11-30; 7.7 'Rebuilt from scratch', 'works with the newest 64-bit Attila'; 7.6 /
          7.6.1 = Mod Manager). 7.7.1 64bit\src\passes.c: render-loop prefetch STILL 12 loops incl. 'anim' 0x3416D50 i+8 (= OUR
          11-15 note-1 site, which pfp_ finds looks ADDED on 64-bit) + soldiers i+4; main.c: no exit-crash PIN (our 11-24
          package item). pfv_ (Opus High, read only) RUNNING: every 11-15 / 11-24 item IN / NOT IN / CHANGED in 7.7.1 + what
          moves our numbers + a gap line -> folded into the lcr brief BEFORE ATN runs it (coord: hold lcr until then).
          ATN 03:5x: 'what about Sol's newest version?' Sol's public repo Sol-Invictus2/64-bit-Attila = 404 tonight, user repo
          list empty; PerfFix 7.7 says 'works with the newest 64-bit Attila'. Bench exe 580efafe = our sol_fixes_1128 build of
          1.3.28. sov_ (Opus High, read only) RUNNING: where Sol's newest lives, version, our fixes in it, what moves our CPU
          numbers -> also folded into the lcr brief.
          q5f_ DONE 04:0x (scratch\q5f_\handback.md): commit 19a35c2d6 on q5f_1201 (pushed, not merged; worktree q5f_).
          smoke_weather.hlsli (shared SmokeWeather), rt_smoke weather test after eligibility, cb3 copy whenever the stream is
          wanted, b3 bound for rt_smoke then the game's put back (FlushBatch way), behaviours_at_cb3 opt-in (Attila A7F257B5 +
          Thrones A3966664; Troy / Rome II / Shogun 2 had a stale slot -> zero now). G0: 7 smoke_map_list headers byte-equal,
          16 rt_smoke change to one DXBC (CB3 decl + test). Builds exit 0: Attila da98ea26, Troy 0b14a4e9, Shogun 2 5b5a3b51,
          Rome II 32 012c56c8, Thrones 32 dee370b0. Proof A = rt_smoke_room_test (WARP-able), B = census lab build on night1
          (GPU lock). kq5f_ (Opus xHigh key) RUNNING -> Sonnet -> A + B -> merge.
          sov_ DONE (scratch\sov_\findings.md, coord wrote it): Sol newest = 1.3.40 (Workshop 3834958414, 11-30), closed
          source, NEW LICENCE from 1.3.35 (LICENSE.txt only in the Workshop files; not on this PC). Bench 580efafe = plain
          1.3.28. All 4 sol_fixes_1124 fixes upstream since 1.3.27 + b1 in 1.3.29 (credited). Changelog: no CPU-path change;
          1.3.32 moves unticked PerfFix / Upscaling files (check our dxgi.dll layout); 1.3.35 no refresh stop with V-Sync off.
          pfv_ DONE (scratch\pfv_\findings.md, coord wrote it): PerfFix 7.7.1 has sort prefetch, anim prefetch, 32-bit exit
          pin, all-threads pause (32), key bytes, x87 watch, fisttp, gather; NOT: 64-bit exit pin, memwatch low-water
          (declined), shadow row, memfast, stub address in log. 7.7.1 on 64-bit: soldiers-depth prefetch dropped, soldier +
          rigid sorts / batching -> loader, +97 x87 blocks + 10 s watcher, one 64 KB stub arena (remap our stub table).
          Soldiers main i+4 + anim i+8 unchanged. Caesar note drafted (section 5) -> only via ATN.
          lcr brief: '## Version gap' added (VERSION-FREE / SOL- / PERFFIX-DEPENDENT per item; verify bench = old pair + new
          pair baselines, stub remap, PFP0, 1.3.32 moves). [ ] ATN: install Sol 1.3.40 + PerfFix 7.7.1, read LICENSE.txt;
          [ ] ATN: PFP0 arm yes / no; [ ] ATN: was the 11-24 package sent to Caesar? [ ] ATN: send the Caesar note?
          lr14_ DONE 01:3x (lastride\analysis\lr14_ours_rt_addon.md; ms/f LR1 / LR4 / LR3, LR2 = LR1 +-10 % est.): (1) object
          motion 1.25 / 0.04 / 0.03 (U1 / U1b, gate fired; AA cost, LR4 / LR3 ran AntiAliasing 0 -> LR4->LR1 delta = RT + AA). (2) RT
          capture 1.20 (0.45 us x 2,465 a frame; 41 % in d3d11; NEW fix: short-key lookup before the per-slot GetDesc dynamic test
          rt_core.hpp:1869 vs :1984 + per-buffer dynamic cache, -0.1..-0.35). (3) bridge Signal + Flush x3 0.65 (ABRG step 2; one
          shared Flush <= -0.16, GPU check). (4) NEW texture_lod_bias OnPushDescriptors 0.22 / 0.20 / 0.08, 98 % prologue: inline
          gate + noinline body / unregister when off, -0.15..-0.20, same picture, S. (7) NEW swapchain proxy auto_device_flush
          true (draw.hpp:41 -> render.hpp:889) = a Flush before Present in every job, 0.13: set false like devkit / device_proxy.
          (8) AF14 push_descriptors prologue 0.14. (10) plugin LOD hooks 1.48 / 1.45 / 0.03 on tasks (scale LOD tables once?).
          Low-risk same-picture set (4 + 7 + 8) ~0.2-0.35 ms/f every job. Probe 1.47 / 2.04 / 0.28 (= lr06_). 3 NEW, 7 known.
          lr11_ DONE 01:4x (lastride\analysis\lr11_soldiers.md; D1 est.): (1) BIG: sprite soldier shadows still BUILT ON THE CPU
          under Ray-Traced Shadows Only (known A2 but sized ~0.1-0.2, really ~20x): LR1 main -3.2 / task -15.6 ms/f, D1 est. main
          -0.9 / task -4..-6; ours: A1 sets unit shadow distance 0 -> every soldier gets a sprite shadow; we skip the draws on the
          GPU but the CPU builds them (1.07 M shadow-sprite indices vs 50-60 k main view, 95 %); A1 alone likely net NEGATIVE on CPU;
          fix: plugin keeps the per-soldier sprite-shadow flag clear while CastersSkipped, same picture, low risk. (2) anim-texture
          fill serial half on main 5.37 / 7.01 / ~0 / D1 1.86 (PK3 / C12 unpark line MET, est. -4.6 / -6.2; PerfFix prefetch site
          inside 0x3416de0: coordinate). (3) NEW: the 'unattributed' 0x7ff0xxxx page tracks the soldier fill + list loops (ratio
          1.40 / 1.46 in every third; main 6.48 / 8.55). (4) soldier instance-list loops on main 2.0-2.4 (C16 / PK2R unpark MET).
          (5) phase A census tasks 124 / 113 / 30 ms/f (~-1 main per 10 % cut). (6) stock sprite chain 4.63 = 31 % of stock main
          (NEW: parallel / direct-write vertex copy <= -0.8). PerfFix RVA 0x5000 16.5 ms/f on tasks maxed, no game caller (-> lr05_).
          3 NEW, 6 known.
          lr01_ DONE 01:5x (lastride\analysis\lr01_main_thread.md; D1 = run summaries only): (1) the battle step WAITS for main's
          once-a-frame check 33.3 / 42.2 / 8.5 ms a step = 45 / 61 / 13 s of the 180 s window (19 / 25 / 7 %), D1 ~0: this wait, not
          step work, is most of maxed W3's slow motion (without it ~95 % real time); fix A1 = a second hand-over point in main's
          frame (-17 / -39 / -5 s; high risk, design first); every 1 ms/f main saved on maxed ~ 2 s of battle window. (2) NEW BUG
          = lr15_ / lr06_: PK2P render core dropped by the 1-s busy check after a reserve; the drop is logged once a session (2nd
          drop silent, log still names the core) -> PK2P x1.034 lost on PT starts; fix: log every drop + re-check in battle (A/B
          needed: LR4 with the core waits 5.37 vs 1.79 at task joins). (3) PK8 Stage B v2 alone -3.5 / -2.2 / -6.7 s; with A1
          -24 / -46 / -13 s -> keep Off alone on maxed, pair with A1 / (6). (4) task wakes 2.2 / 2.8 / 0.8 ms/f (C03-64 reopen met).
          (5) Step Pieces First reopen met on LR4. (6) NEW create the next tick earlier (3.7 -> 0.8 ms: -1.8..-2.3 s, +2.4-2.9 s on
          A1). (7) ordering leaf 0x75a350 12.7 ms a step (bit-exact 2x: ~-4 s). (8) NEW tick on the LOS thread 5-24 % of steps,
          slower. (9) NEW: the 'catch-up steps' are 115 no-work ticks while the clock jumps (all 3 WPR starts); the game's real
          catch-up never runs, slow motion never made up; each makes one frame +36-69 ms (-> lr16_). 5 NEW, 4 known.
          lr16_ DONE 02:0x (lastride\analysis\lr16_frame_pacing.md): (1) NEW TOOLING BUG, blocks the verify bench: the PresentMon
          date parse in a64_ab.ps1:929 + bench_summary.py:55 drops rows with a 1-digit day / month -> S4's runner 13.40 fps used only
          132 s (full window 12.80 fps / 77.93 ms); S3 / S0b / S2 read 0 frames / NaN but valid = True; every bench 12-01..12-09
          reads EMPTY. pmd_ (Opus High: copy + sha-gated patch h + bench_summary fix + 0-frame start = INVALID + dry run on the 6
          starts + tbl2_ T8 join check) STARTED 02:0x; [ ] Sonnet -> apply -> LR4 / LR3 T8 re-run.
          pmd_ DONE 03:3x (scratch\pmd_\handback.md): PresentMon 2.6.0 writes '2026-12-1 0:00:00.013' (unpadded) -> \d{1,2};
          0-frame window-1 start -> valid False + note; B5 lives in analyze_d0.py (not a64_ab): default RenderCore On ->
          'not used' after the busy check = FLAG + CPU sets, never INVALID (a64_ab.ps1:512 / :555). Copies: a64_ab_h.ps1 c65fb266,
          bench_summary_h.py 5aecdbd9, analyze_d0_h.py d2ba5adb; apply_h.py check mode passes. DRY RUN (true numbers now): S0
          14.68 fps / 65.14 ms, S1 15.04 / 66.18, S4 12.80 / 77.93 (was 13.40 on 1776 of 3137 frames), S3 67.09 / 14.51 (was NaN),
          S0b 17.74 / 51.85, S2 19.50 / 51.42; B5 all valid (S0 / S1 + FLAG NOT_RENDER, 14 sets). tbl2_ T8 code fixed 00:15 ->
          LR4 (00:08) + LR3 T8 need a re-run (asked tbl2_, + T5 perffix class fix + deltas / FLAG.txt). Still affected, NOT
          patched (32-bit / old tools): constantinople_bench.ps1:1283, b3_check.ps1:92, heapfix\ab.py:36, ab_pf.py:55,
          cpu_runs\steps.py:49 -> [ ] patch when next used. fpmd_ (Sonnet High) GO WITH CHANGES -> round-2 fold -> re-check GO ->
          APPLIED 01:3x (apply_h.py, sha-gated, no runner live): a64_ab.ps1 86ccb451 -> c65fb266, bench_summary.py 90612c6d ->
          5aecdbd9, analyze_d0.py 3b8b2b14 -> a7dc66e6 (backups *.bak_h_20261201). (2) render-core drop: S0 / LR1
          only; S0 switched to 12 sets at window +67.6 s (mixed window). (3) NEW helper bridge requests each Signal + Flush + driver
          wait 0.376 ms/f LR1: batching -0.15..-0.25 (gate). (4) NEW D1 PT-on is GPU-bound: Present blocks 11-12.5 ms, 63 ms to
          screen; CPU items give no fps on D1; Reflex on by default would cut ~40-50 ms latency -> [ ] ATN decides (rule: Reflex +
          vsync + G-Sync already the recommendation). (5) W3 PT-on GPU idles median 9.5 ms a frame -> CPU gains > ~9.5 ms/f give no
          more fps there. Also: the D1 '5 s hitch' = zz_capture add-on (RENODX_CAPTURE_AT 70..140 s, ~100 ms each), a test hook;
          runner should mask +-1 s around its own markers; FG unmeasured. 5 NEW, 3 known.
          lr07_ DONE 02:1x (lastride\analysis\lr07_gpu_idle.md): (1) NEW: W3 PT on is near its GPU floor: game 39.63 + helper
          18.88 strictly serial = 58.51 ms floor; GPU idle ~6.3 ms/f net of ETW (~5 late) -> CPU-saving CAP per job: LR1 ~6 (5
          late), LR3 stock ~6, LR4 RT off ~49, D1 0. (2) NEW: the GAME's own GPU queue +11.45 ms/f with the RT / PT rows at W3
          maxed (LR4 28.18 -> LR1 39.63; at stock the rows save 2.5): unit capture for RT geometry = first suspect, unproven ->
          [ ] one paused 'Time Each Pass' A/B run splits it; up to 11.45 GPU on LR1, ~6 into the D1 frame if D1 matches 32-bit
          +6.2. (3) D1 PT on GPU-bound: frame 52.24 vs GPU 51.97 (game 25.22, helper 26.75: trace 15.79, bounce 4.60, RR 6.15).
          (4) render core (= lr15_). (5) GPU waits on game code, not submission: main in D3D calls 0.65 / 2.37 < C15's ~4 -> C15
          stays parked. (6) hand-off hops ~0.25-0.30 GPU: recommends CLOSING 'fewer hand-offs'; late-battle GPU growth W3 PT 32
          -> 46. 2 NEW, 8 known, 14 ruled out. Its xperf dumps in RenoDX_refs\lastride\query (LR1 239 MB, LR2 352, LR4 219, one
          0-byte) -> [ ] delete offer to ATN after the verdicts.
          gpuj_ DONE 22:3x (scratch\gpuj_\handback.md): G6 (g6_job 895AD67F, -Out g6_w7, prep_runs re-run) + X20 (x20_nv9_job
          770A98F9, -Out x20_nv9_w7 / x20_nv9d_w7) pinned to harness w7 E4F529B4, dry runs 0, -Out guards exit 7. Stop rule (exit 6
          on empty stdout / hang / script error) added to x19 2D6689AC, g4 E1C83938, j0 599DC2AC, x08 2CCD7167, osr2_hw D7750498,
          g6 (catch); stop_path_test 6/6. NOTE gpu_chain_1650.sh's install sha check (g6 D6436C78) now stops -> update before use.
          G9 NOT READY: g9_verdict.py:76-77 reads 'N micromaps' from rt_status, cut at 255 chars (dlaa_bridge.h:423) -> can never
          pass; bakes do happen (9 / 8 meshes, 0 failed). Coord pick: A (verdict reads <stem>.helper.log 'Leaf micromaps: N meshes
          baked', N >= 1, 0 failed), re-registered before a fresh run; no build. [ ] after the bench: A + key, then queue G9.
          Ready GPU-lock jobs after the bench (one at a time): G6 still / pan, X20 A-C / D, X19, G4, J3 hw (J0 / X08 re-judge only).
          g1v2_ DONE 22:2x (scratch\g1v2_\handback.md): harness w8 73CF85D2 (w7 + HARNESS_LEAF_STRESS_SOLID + certificate;
          w7 rebuild reproduces E4F529B4 but PE stamp); g1_job 2b159a39 (M1-M4, S1, PS 5.1 array fix), g1_verdict 6d8a8f57 (P1-P5,
          self-test 25/25), runs.txt 49bfa25c. WARP: switch-off w7 == w8, SOLID=0 control differs, certificate r 720 / s005 204 /
          s05 0. Dry runs 0. proof_w8.ps1 (9 runs, ~2 GPU min, 1.3 GB) STARTED 22:4x by coord before the batch; G1 v2 (42 runs,
          ~10 min, 3.76 GB) only on exit 0. Left: k1 S2 / S3 noted, k2 S6 not done, w8 not installed into pdi1_harness_src.
          w8 proof 22:22-22:23: PROVEN, 4 / 4 pairs EQUAL + A/A EQUAL (base soft / nrd self-tests '6 failed' in w7 and w8
          alike). G1 v2 job STARTED 22:2x (log g1v2_\g1_job_run.txt).
          G1 v2 RAN 22:24-22:28: VERDICT REVIEW (exit 4; scene_\g1\results_20261130_222331\verdict.txt), precheck + A/A + part A
          all as wanted, not slower (12.6 vs 13.6 ms). Shipped TRACE_NEAREST_PASSED vs old 65th-crossing control, mean |x - exact|
          bytes: r (leaves only, 9.4 % screen) 225.7 -> 8.3 CLOSER; s005 soft 104.5 -> 107.6 FARTHER, nrd 96.2 -> 96.0 SAME;
          s05 soft 3.7 -> 86.7, nrd 2.6 -> 66.9 FARTHER (0.7-1.4 % screen). = shipped fix LEAKS LIGHT through a solid behind
          >= 65 leaf crossings (always lighter). [x] ATN 22:4x: YES, design the fallback AFTER THE BENCH (at the
          cap: opaque-only continuation ray so solids still occlude; prior-art search first), then G1 v3 on the same scenes.
          warp_ DONE 22:3x (scratch\warp_\handback.md): ROOT CAUSE PROVEN = WARP bug (d3d10warp 10.0.26100.9818, public
          symbols): TLAS build reads every desc's BLAS box, never checks address 0 (spec allows null-BLAS instances, Raytracing.md
          :2179-2184); our placed TLAS zero-fills its tail (descs 9-11 of 12) -> AV at null+0x10. Helper is legal; players unaffected
          (confirm: stage 5 5090 arm ~1 GPU min after the bench). Fix options: F1 harness (no placements on WARP all-capture frames),
          F2 helper WARP-only, F3 newer WARP NuGet (download = ATN's call). Side: 24 helper dumps 0 bytes (once-flag, trace_);
          plain WARP self-checks never run frames 1+. OVERLAPS: WARP runs beside g1v2_ selfcheck / w8 proof / G1 v2 4K runs ->
          pictures byte-judged + A/A EQUAL (OK); G1 v2 timing row (not slower) may be disturbed -> re-check later. [ ] coord
          applies warp_'s HANDOFF corrections (handback section). [x] ATN: deletes 2.3 GB warp_ runs (keep both cdb.txt): deleted 12-08 on ATN's yes, the 3 cdb.txt kept as warp_\cdb_<run>.txt.
          LAST RIDE BATCH STARTED 22:3x (all agents finished): G (-Smoke -ReShade -EnginePlugin -C2) running, log coord_/lr_G_run.txt.
          G PASS 22:38 (ab_runs\20261130_223142_Smoke, smoke_pass True; plugin 40583ab4, 21 sites applied, clean exit, no WER;
          capture HDR p50 38 nits). S0 (-AB -Arms w3lrrec -ReShade -PerfFix -EnginePlugin -Probe full, dry run 0) STARTED 22:4x,
          log coord_\lr_S0_run.txt. (Coord slip 22:4x: one recursive file search under round_notes, stopped / failed at 120 s.)
          S0 DONE 22:47 (ab_runs\20261130_224137_AB, valid, no problem; recording D:\RenoDX_archive\recordings\a64_20261130_224137_AB):
          W3 maxed PT on: 14.7 fps, median 65.1 ms, p99 88.2, GPU busy 39.1 ms, steps/s 7.53, SLOW MOTION 96 %, window 238.8 s;
          golden same; record B 85 / 100 written; typeperf ran + stopped; recorder helper ready, 0.05 CPUs; probe's known 1 skip
          (4bf0268, as every batch today). log_timed: nothing unusual. S1 (w3lr -Wpr, dry run 0) STARTED 22:48, log coord_\lr_S1_run.txt.
          S1 DONE 22:54 (ab_runs\20261130_224836_AB, valid; ETL D:\RenoDX_WPR\attila_wpr_20261130_224836_AB_1_B64P-w3lr.etl 1.92 GB,
          WPR gate 100 % in front): 15.0 fps, med 66.2 ms, p99 87.5, GPU busy 65.2 ms (S0 39.1: look why in the tables), steps/s
          7.84, slow motion 95 %, golden same. LR-Gate pass path ran live ('LR: ... budget 1100 s'). S4 / S3 / S0b / S2 dry runs 0;
          chain coord_\lr_chain.ps1 (stops on first non-zero) STARTED 22:56.
          CAPTURES DONE 23:18, all valid, golden same (w3), WPR gate 100 %. ETLs in D:\RenoDX_WPR (attila_wpr_<batch>_1_<kind>.etl):
          S4 w3lr0 225609 1.85 GB: 13.4 fps, med 74.9, GPU 24.4 ms, steps/s 7.40, slow 96 % | S3 w3slr 230244 1.82 GB: steps/s 9.85,
          slow 66 % | S0b d1lrrec 230809 (recording): steps/s 9.13, slow 12 % | S2 d1lr 231302 4.38 GB: steps/s 9.99, slow 0 %;
          LR line live on S2 too. FLAGS for the tables: (1) CPU sets measured 14 (logical 0-13) on S0 / S1 but 12 (0-11) on
          S4 / S3 / S0b / S2 (same 'CacheAFFINITY' rule; cause unknown -> ATN) = S1 - S4 crosses a CPU-set change; (2) the
          runner's fps table reads NaN on S3 / S0b / S2 although presentmon.csv is there (16-20 MB) -> tables read the CSV;
          (3) chain logs are UTF-16 (coord_\lr_<S>_run.txt). [ ] N1' / N2' Nsight on S0 / S0b recordings; tbl_ pass 2; analysts.
          AFTER-BENCH WAVE STARTED 23:2x (table coord_\wave_1130b.md): nsl_ (N1' / N2' Nsight + WARP 5090 arm; the one GPU-lock
          agent), tbl2_ (tables pass 2), g9v_ (G9 verdict fix A + chain sha), w3p2b_ (X04 / X11 scripts), x48_ (0.05 option,
          worktree), g1fb_ (G1 solid fallback design), rrd_ (RT reflections design fixes), smk2_ (smoke trigger + V2 rule + Q5
          brief). Next after tbl2_: 16 analysts; after designs: keys; Fable lcr / designs via ATN's PowerShell.
          g9v_ DONE 23:2x (scratch\g9v_\handback.md): jw2_\g9\g9_verdict.py 884F9440 -> 4C392F55 (fix A, re-registered in the
          docstring 11-30; also an unreadable 'Leaf micromaps:' line = no verdict), self-test 16/16, 11-29 logs 72/72 pass the new
          check, g9_job -DryRun ready (job unchanged 747E9F49). Coord ACCEPTS the re-registration: [ ] queue G9 (~22 GPU min) after
          nsl_ releases the GPU. gpu_chain_1650.sh line 30 sha -> 895AD67F, BUT the chain still copies the w5 g6_job over w7 (line
          36), w5 harness / prep / -Out g6_w5 -> DO NOT RUN gpu_chain_1650.sh; run G6 by gpuj_'s direct commands.
          nsl_ DONE 23:4x (scratch\nsl_\handback.md, prereg.md): WARP 5090 arm CLEAN (arm exit 0, control's only FAIL = the
          expected placed check; no removal / TDR / WER) -> PLAYERS UNAFFECTED by the WARP null-BLAS bug. N1' / N2' (recorder helper
          e08dd2ff, the recordings' build): helper GPU ms a frame S0 14.5-14.6 (sun + AO 5.8, clusters 3.2, PT 0.9, reuse 0.6,
          input copies 1.4); S0b 23.1-23.4 (sun + AO 11.8-11.9, clusters 3.0, PT 2.4, reuse 1.6-1.8). Traces D:\RenoDX_refs\lastride\nsight\
          lr_n1_* / lr_n2_*. NEW: rt_path_one_omm spills to local memory (~1 GB a frame, all 4 views) -> [ ] fix item. No speed
          verdict (no gate id). G9 job STARTED 23:4x by coord (log coord_\g9_run_1130.txt).
          w3p2b_ DONE 23:4x (scratch\w3p2b_\handback.md): w3p2b_job.ps1 A25D224D + w3p2b_verdict.py E802695A, self-test 25 cases,
          dry run ready (5.42 GB, ~7 GPU min); replay on G3's data reproduces g3x_'s numbers (pipeline check only); pin tolerance
          2 -> 5 % (folder check only). kw3b_ (Opus xHigh key) STARTED -> Sonnet High -> one lock.
          kw3b_ GO WITH CHANGES 00:1x (scratch\kw3b_\review.md; 0 MUST): rules match the ruling, seeds really new, box mask exact.
          S1 cap self-test case, S2 pin rule files by sha, S3 exit codes (lock -> 6, -Out -> 4), NITs; pin tolerance back to 2 %.
          Fix round DONE 00:2x: job BBDC2444, verdict BBF51E1E, self-test 30 cases (+ no-cap mutant fails), dry run ready,
          exits 4 / 6 as asked. fw3b_ GO 00:4x (0 MUST / 0 SHOULD; no-cap mutant bites; rules untouched) -> run after G9.
          G9 RAN 23:28-23:53 (lock 24.2 min; log coord_/g9_run_1130.txt): VERDICT NO SLOWDOWN in every mode, OMM lib 1.12 vs
          1.10 (sharc_leaf / sharc_gpu_leaf / sky_ser_leaf / ser_rr_leaf, total + trace inside bars; positive control +41 %
          caught). -> OMM SDK 1.12 may be adopted (bake path unchanged speed). w3p2b job STARTED 01:2x (log coord_/w3p2b_run_1201.txt).
          w3p2b RAN 01:2x-01:3x: VERDICT PASS (exit 0): gated X04 (box ring) + X11 (ambient, reflection) controls CAUGHT, null
          checks clean; report-only rows reproduce G3 (whole contact +0.10 %, wall foot +0.49 %, x4 boxes -0.19 %, X11 rows / dark
          -0.18..-0.26 %). -> G3's two misses closed: the gate set is complete. proof_w9 STARTED 01:3x.
          proof_w9 RAN 00:04-00:05 12-01: PROVEN, w9 = w8 with the switch unset (4 / 4 + A/A EQUAL). (Coord time note: the
          '01:xx' stamps in the lines above since g1fb_ rev 2 are wrong guesses; real times were ~23:4x-00:0x.)
          GPU CHAIN STARTED 00:0x (coord_/gpu_chain_1201.ps1, log gpu_chain_1201.log, one lock at a time): G6 still, G6 pan,
          X20 A-C, X20 D, X19, G4, J3 hw (~2-3 h, ~46 GB on D:, 720 GB free).
          GPU CHAIN ALL DONE 01:05: X20 A-C exit 0 ALL PASSED (A, B); X20 D exit 0 (A/A EQUAL, no-flag control DIFFER, flag 4
          EQUAL incl. visibility / ambient / occlusion / reflection); X19 exit 1 'code reached, effect below the floor at 4K (the
          control READ nowhere; still a bug fix, on)', every run 'SOME FAILED (4)'; G4 exit 1: target PASS + 3a PASS 8/8 but
          CONTROL FAILED TO FAIL (stored light passes 6 of 8), X03 REPORT -6.02 % (within floor), lamp latent; J3 hw exit 0 'X26
          LIVE in day1 only (C1 / C2a / C3 at 4K)'. gv2_ (Opus xHigh, read only) reading X19 + G4 -> verdict + next step.
          G1 v3 STARTED 03:0x (first launch from bash failed exit 6: '*>' globbed; relaunched with '> 2>&1'; log
          coord_\gpu_G1v3_1201.txt).
          gv2_ DONE 03:4x (scratch\gv2_\handback.md): X19 exit 1 = REGISTERED rule 1 ('code reached, effect below the floor'), same
          as 11-29 G7 on the same pins (still runs fail 3 fixed-pixel self-checks, pan 4: LTL off / compact alpha / smoke pixel; not
          read by the verdict) -> CLOSE, X19 stays on as a spec fix. G4 CONTROL FAILED TO FAIL = identical to 11-29 (deterministic):
          the green > red check is a coin flip under ReSTIR GI's 1/2 mixing; 3a is PROVEN by G4b (11-29 17:32, red share 0.466 vs
          fix 0.079) and still holds (only X48 since, comment-only) -> take g4_job.ps1 out of every queue. COORD SLIP: X19 / G4 / J3
          hw re-ran already-judged jobs (~12 GPU min; gpuj_'s ready table did not mark them judged; J3 hw overwrote its 11-29 text
          outputs, numbers match). Tooling [ ]: harness exit codes never logged (PS 5.1 Start-Process -PassThru ExitCode null ->
          '$null = $p.Handle'); x20_nv9_job.ps1 below the X19 / G4 standard (no helper-log / 4101 evidence, no RAM check, no lock
          lines); X20 part C pan has no power (lag-1 autocorr 0.95) -> report rows only. NEW [ ] NRD reflections at the screen
          sides ~15 % darker than builtin (0.854 vs 0.990) and ~5x noisier across seeds -> NRD route owner.
          G6 still DONE 00:14 + G6 pan DONE 00:29 (both exit 0, verdict VALID; scene_\g6\results_still_20261201_000603 /
          results_pan_20261201_001416\verdict.txt): white noise for the turn (AO_TURN_WHITE) is NEVER better than shipped IGN
          after RR: torch / sun same (all |d| <= 3 SE, tiny); AO temporal noise worse with white (+8.9 SE still, +15.7 SE pan),
          AO edge mixed (-3.0 still, +5.8 pan); SKY worse with white (still edge +5.7 SE; pan edge 0.480 -> 0.629, +4.9 SE; pan
          bias -0.040 -> -0.057). V4 / V6 hold (RR uses the vectors). COORD READ: keep shipped IGN; the white arm stays a lab arm
          (numbers to ATN). Pan harness 'SOME FAILED' lines are the per-run self-checks the verdict already counts (valid).
          smk2_ DONE 23:5x (design.md addendum '11-30 b'; scratch\smk2_\handback.md): trigger reading = NET signed level mass error
          (max 0.719 % on V0 -> not met -> V1 runs NO two-word arm; binds every later census; V0 text fix: max abs 4.14 %). V2 rule =
          cumulative prefix-sum rounding (Knuth 1995 / Doerr 2004): exact totals, never negative, ~5 ALU / voxel; pre-registered CPU
          replica + WARP H2 + negative control. Q5: smoke_map strength is 0 under RT sun (addon.cpp:2241) -> the census switch must
          arm the behaviours copy itself; brief B3 (RENODX_TW_SMOKE_CENSUS, 64-bit, own worktree, ~45 min, 3 runs ~12 GPU min).
          [ ] Q5 census build (Opus xHigh) AFTER x48_ lands (possible addon.cpp overlap) -> Sonnet -> 3 runs. [ ] V2 builder copies B2.
          rrd_ DONE 23:5x: D:\RenoDX_api\api_res_rtrefl\design.md rev 3 (D4827163, 94 [r3] marks, s11 fixes, s12 'step 1 ready?';
          rev 2 backup scratch\rrd_\design_r2_backup.md). Rome II AO: add -rS before / +rS after the game's mad (E5d); flag home =
          bridge bits 30 / 31 or Shared field + new Paths uint; Softer Water: census gate NOT adopted (would bring back the deep-water
          history fault), 3 routes for step 1. STEP 1 READY after step 0b (no captures needed) -> sun0b_ (Opus High, Troy /
          Pharaoh sun_test regen) STARTED 23:5x. R1-R4 captures still needed for Rome II 2.5, Troy / Pharaoh SSR-off keep points,
          night torches. [x] sun0b_ step 0b DONE 23:45 (scratch\sun0b_\handback.md): generators were fine, only generated files stale
          (RENODX_REPO = removed worktree); Troy + Pharaoh regenerated, WARP ALL PASSED, results byte-identical to the last good
          runs; build_sun.sh -> testbin; Rome II sun_patch_code.h:3 / :8 stale too (step 3 reruns its generator). Old 11-13 / 11-14
          exe / obj in both sun_test folders: delete on ATN's word. [ ] step 1 (helper) after x48_ lands; 'Ports wait' (ATN 11-25)
          still applies to steps 2-8. night torches. [x] ATN decision 6 DECIDED 00:3x: Pharaoh MATCHES THE GAME'S env scale (site before the game's factor; ours plain would be 1.75x (0.57) / 1.5x (0.67)
          brighter than the game on mid-rough metal; or take the game's scale (site before the game's factor).
          g1fb_ DONE 00:0x (scratch\g1fb_\design.md): opaque-only continuation CANNOT fix the leak (s005 / s05 'solids' are
          alpha-passing leaf triangles, non-opaque). No prior art caps alpha candidates (ours). PICK option C at the 4
          TRACE_NEAREST_PASSED sites: far cap 256 when nothing committed (ours, deviation) + CULL_NON_OPAQUE re-trace (RTXDI
          GetConservativeVisibility); RR untouched; model: s005 0.264 -> 0.037, s05 -> ~0, r unchanged. G1 v3 pre-registered
          (+ scene rb = deviation; harness w9 HARNESS_LEAF_STRESS_ROOF; 81 runs ~12 GPU min, 6.3 GB). kg1fb_ (Opus xHigh key)
          STARTED -> implementers (code + 116-header check; w9 + proof; g1v3 job / verdict) -> GPU. Open for ATN later:
          TRACE_SURFACE_TESTED (paths / bounce / reflections w/o leaf micromaps) leaks the same way past 64.
          kg1fb_ GO WITH CHANGES 00:4x (scratch\kg1fb_\review.md, 2 MUST / 5 SHOULD): main finding confirmed; C spec-legal.
          Coord: NearestBlocker :118 (grass / NRD too) stays on shipped bounds; cost per call (THIN_HITS 8 x 257 worst);
          3b -> REVIEW reach rule; one Proceed() drain. g1fb_ rev 2 RUNNING. TRACE_SURFACE_TESTED = own item later.
          g1fb_ rev 2 DONE 01:0x (design.md rev 2, rev 1 = design_r1.md): C at :139 / :164 / :210 (:118 stays shipped), worst
          8 x (256 + 1 culled) per sun ray, ~2.8-3x on capped rays; :139 banners + :210 Light Through Leaves reach RR frames; R2
          reach rule ('A NOT REACHED' = REVIEW); one Proceed(); dv8 RTXDI deviation; holds with micromaps off (OMM Leaves off /
          no DXR 1.2). g1v3h_ (Opus High: harness w9 + WARP proof + g1v3_job / verdict) STARTED; helper code C after x48_ merges.
          [ ] boxes: TRACE_SURFACE_TESTED leak (own gate), NearestBlocker :118 on shipped bounds (note), Occluded's cap (wave 3).
          g1v3h_ DONE 01:3x (scratch\g1v3h_\handback.md): harness w9 4K 002EB189 (roof key 422; 421 = AO_RIBS), WARP: unset w8 ==
          w9, set r != rb; roof certificate 720 / 298 rays. WATCH: on WARP fixed leaks past the roof on 12.1 % of the box (R1 needs
          20 %) -> may be 'rb NOT REACHED' = REVIEW. g1v3_verdict 96AB6057 self-test 45/45; g1v3_job 062A579B (81 runs, 5.94 GB,
          helpers fb / fb_noc as pinned params, placeholder -> exit 7); proof_w9.ps1 DCEB15C6. Agent's open choices (coord checks
          with the G1 v3 key): no-differ tag = NOT REACHED; rb counts only when R1 reached; T0 SUN_SOFTNESS 0.5. [ ] proof_w9
          (~2 GPU min) after w3p2b; [ ] helper code C (after x48_ merge) -> keys -> G1 v3 (~12 GPU min).
          rtrefl0_ DONE 22:5x (scratch\rtrefl0_\census.md + capture_requests.md + handback.md; read only): forms Rome II CUBE
          (12 slm), Troy CUBE_ARRAY (4 slm + 4 skin), Pharaoh CUBE_ARRAY_MARCH (3 slm + 4 skin); t46 / t47 / t48 / cb10 free
          everywhere; register after anti_aliasing::Install, before light_bounce::Install. DESIGN FIXES: Rome II AO is a mad
          (sun = addend); 820C7A2D is a reflection view (never drawn); Troy + Pharaoh skin builds have the cube, Pharaoh's march;
          Troy no-shadow builds' coefficient = cb2[23].z; Pharaoh env scale = lerp(...) then skydome desat (site after it; read
          cb0[18].z live: 0.57 / 0.67 / 1.0); t48 unbound = roughness 0, not 'off'; helper path word has NO free bit (29-31 used)
          -> new Shared field (bridge word bits 30 / 31 free); Softer Water copy runs with bounce off (+2 x ~0.15 ms 4K) unless
          ordered; Troy sun_test stale (regenerate before step 1). [ ] design owner folds these in. [ ] captures R1 Rome II cube +
          light buffer, R2 / R3 Troy / Pharaoh SSR off, R4 night point lights (4K, < 1 GB each) after the last ride.
          - [ ] rlrg_ (Opus xHigh key of patch g vs the LIVE a64_ab 20a4e101, after patches h / i) RUNNING -> Sonnet final
          - [x] P1b: E64-pt (20261128_065848_Smoke) - attila64.exe presents on its one swapchain as in DLAA / RT (66,777 vs
                65,907); PresentMon filtered attila64.exe; T8 uses the game's presents
          - [x] tbl_ P1 DONE 11-30 22:1x (handback scratch\tbl_\handback_p1.md; README D:\RenoDX_refs\lastride\tables): W3E
                reproduces (memcpy 10.43 %, waits 0.277 ms; submission 6.11 % = p6c_'s known slip, verdict holds); lost events 0,
                CSwitch chains clean. MISSING in ATN's WPR profile: heap, VirtualAlloc, FileIO ops, frequency -> la4 / la8 / lc7
                from samples + hard faults + mem.csv (profile files are ATN's, not edited); typeperf (patch g E13) = only clock.
                No kernel symbols (Q5 open). ETW stack-walk cost on main 0.7-3.3 ms a frame (lower bound). 'Unknown' anon code
                8-14 % of main on OLD-E/1/2 -> T10 range rows needed in pass 2. Main waits reopen on OLD-1 / OLD-2 (7.2 / 3.7 ms).
                G9 (coord 22:1x): W3 maxed load peak s 180-200 (~91 ms) is outside WPR B 100..160 (78-83 ms); KEEP the
                pre-registered window (no patch g scope change before the batch); the peak is read from PresentMon / typeperf.
                [ ] pass 2 (T1-T11, T8 join, T10 owners, query script) after the captures. [ ] ATN: delete 0.52 GB lost_OLD-1.txt
                + ~1.1 GB extra start subfolders in D:\RenoDX_refs\lastride\starts? (on his word only)
          - [x] P5 disk: D: 763 GB free (job ~57 GB). P6: superseded by the PDB restage below (P3).
          - [x] P3 + P6 DONE 11-30 22:0x-22:1x (ATN: yes, PDB builds). No script edits: CL=/Z7, LINK=/DEBUG:FULL /OPT:REF
                /OPT:ICF /INCREMENTAL:NO (same /O2 code; plugin .text 0x27e36 = the non-PDB build). Plugin build\attila64_plugin
                40583ab4 + .pdb (= $EP_SRC + sidecar). Helpers from HEAD into build\tw_dlaa_helper_b1130 / b1130rec, staged:
                rt_stage plain 936cfbe6, recorder e08dd2ff, PDBs in rt_stage\pdb\ (old set moved to rt_stage_1128). Add-on:
                a3_smoke renodx-twattila.addon64 = build\Release af1894cb (11-29, no add-on source commit since) + pdb\
                (old stage copied to a3_smoke_prev_4bcb75cf). Sol's exe PDB: sol_fixes_1128\...\exe_fixes\attila64.pdb (580efafe).
                NOTE: new helper + add-on are first seen by the last ride's own smokes (w3lrrec / d1lrrec) and S0.
          - [ ] P4 CPU Set Setter line from patch g's dry run; CHECK box (H24, PK1-64 U1 / U2, PT rows, allocator line)

        - [ ] BUG-FIX WAVE 12-01 (ATN: 'Cannot we do them today?'): bf1_ R-042 Attila64 device never released -> uninit
          never runs; bf2_ R-200 WH1 / WH2 g02_ r1 (b4 keeps the last buffer) + r2 (destroy_device) + r3; bf3_ R-383 Tales
          alpha-mask factor + R-382 SSGI still dispatching under GT-VBGI; bf5_ R-466 V35 out-of-locus colours go black;
          bf6_ R-118 helper RR idle release 50-60 ms stall + shared fence +11.9 GB commit growth. All Opus High, own
          worktrees / branches, no merge; keys + Sonnet finals before merge; NEEDS A RUN lists to the coordinator.
          Not today: R-540 / R-560 (32-bit frozen), R-309 (after U2), R-117 / R-007 (root cause first), R-012 / R-221 /
          R-435 (CHECK only), R-037 (a note move). Next: R-259 D2 SupportTool dump (needs a run), R-061 AO normal fix.
          LOOK-RISK rows (12) = ATN judges in game; numbers / screenshots prepared when their runs come.
        - [~] bf1_ R-042 DONE c7a045652 on bf1_1201 (pushed, NOT merged; addon64 b0211251, warnings 61 = before): ReShade
          unloads add-ons only when the last D3D11 device is released; the port never releases it -> 'Add-ons are still
          loaded!' (ab_runs 20261201_091040_AB nbndlq ReShade.log). Lost: DetachAddon, dlaa_bridge::Shutdown, unregister.
          Harm none proven (helper ends by its kill-on-close job; E13 clean exit passed). Fix (64-bit only): Detours hook
          on ExitProcess (tw::native_hooks::Lifetime); on the frame thread runs AddonUninit before the real ExitProcess
          (before loader lock); other threads: one WARN, unchanged. [ ] NEEDS A RUN (one plain start + quit): log line
          '... the add-on unloads here', 'Unregistered add-on' before 'Exiting', no 'still loaded' warning, no hang /
          WER 1000. [ ] key (Opus xHigh) + Sonnet High final -> merge.
        - [~] bf6_ R-118 on bf6_1201 (pushed, NOT merged; only dlaa_helper main.cpp + rr_d3d12.hpp; helper exe ea3e9294,
          not byte-reproducible): (a) FIXED 93f75c61c: RR destructor (NGX Shutdown1 + D3D12 device) ran inside the DLSS
          answer (94-224 ms in logs) -> RayReconstruction12::Shutdown() on the loop (NGX not thread safe, DLSS guide
          5.2.4), object + device destroyed on a side thread, release_idle after the answer, 2 new timing log lines.
          (b) queued half FIXED 89f6c5ae4: rt_work.pending unbounded (harness has no Present) -> MAX_PENDING 16, then
          inline after rt_drain. (b) fence half (+11.9 GB, only under Nsight) NOT found: leads = Nsight bookkeeping of
          cross-process fence waits, or RR / NGX under Nsight. (c) dim texels: no clear bug -> stays with U0a / ref suite.
          Tests tw_gpu_completion + tw_helper_lifetime PASS (WARP; neither runs the request loop). [ ] NEEDS GPU RUNS:
          (1) HARNESS_RELEASE 4K with RR: longest answer < 25 ms (was 52-60) + removal / switching_removal / release_* /
          leaf_storm / fg_bridge_test; (2) A32 under Nsight 3 arms (default / SERIAL / SERIAL RR off) commit peak + 5 min
          no Nsight flat private bytes; (3) HARNESS_DUMP 0 / 288 changed vs atn-mods. [ ] key + Sonnet final -> merge.
        - [~] bf2_ R-200 on bf2_1201 (pushed, NOT merged; WH2 addon64 770b72a5, WH1 ea19348f; tw_psychov35 PASS x86 +
          amd64): r1 root cause = when our hook can't run, hdr_to_screen reads the game's b4 = WH2's `fog` cbuffer
          (density c0.x passes brightness==0, height read as burn) -> wrong per-map response. a4654ef06 (r1 + r2, bug
          fixes, always on): 32 B copy tagged WH2_TONE_MAPPING_COPY_TAG at c1.x, shader uses it only when tagged, else
          Musa's own; state under shared_mutex keeps its device, destroy_device releases only its copy, one warning on a
          failed create. dd703a040 r5 rename; be2f7d362 r6 test (untagged b4 = Musa's own bit for bit). r3 NOT done:
          design gives 2 options (0.25 knot / continuity fit) without a pick -> [ ] designer pick + WARP fits, would ship
          Experimental Off. r4 stays an ATN question. [ ] NEEDS A RUN: WH2 PsychoV35 fog battle at burn 0.05 / 0.1 (per-map
          look applies), SDR <-> V35 switch mid-battle, Alt+Enter / resolution change (no crash, no copy warning).
          [ ] key + Sonnet final -> merge.
        - [~] bf3_ on bf3_1201 (pushed, NOT merged; scratch\bf3_\handback.md; Tales addon64 EA36E7D8, Expeditions
          6786CF55 builds clean; tw_tales_unit 6 / 6 incl. new WARP atlas_scale 9 / 9, control 10-43 / 64 texels wrong).
          R-383 FIXED (bug fix, always on): helper SceneCoverage tested raw mask alpha, the game tests alpha x cbS[R].c vs
          0.3333. 3c262d8f6 [twattila] rt_core SceneShader::alpha_scale_* (atlas slice keyed by texture + bound register;
          rt_atlas multiplies; masks without a scale keep the old key = other games unchanged; SHARED rt_core.hpp -> merge
          care). 3fb3fae07 [talesofarise] SceneDraw reads UV / UV scale / opacity factor from MASKED_SHADERS (55 MASK
          shaders' registers match the dumps; NEVER left out, DITHER solid). [ ] 7 shaders (5EFDBB5F 757450FD B0B93022
          B4D98995 CFC69E83 DD01507D E5F8BD78) also multiply a 2nd saturated factor: not applied (in-process path skips it
          too) -> R follow-up. R-382 = NOT A BUG, no change: the 4 shaders are Bandai's scene-colour averages (fill light
          on faces turned from the sun, toon tint / rims), not a GI add; TOA_GAME_GI_SHARE already removes the GI add in all
          16 lighting + toon passes -> close R-382. [ ] NEEDS A RUN (RT in the Helper on): foliage / grass / fence
          cut-outs in sun shadows + AO match the in-process rays (leaves not fuller / thinner), no new 'left out' log
          lines. [ ] key + Sonnet final -> merge. (80 min vs 75 budget.)
        - [~] bf5_ R-466 on bf5_1201 50013395e (pushed, NOT merged; scratch\bf5_\handback.md, v35_model.py / repro.py /
          sweep.py). Cause: custom_psycho35_Response roll-off is identity at / under the anchor, so a NEGATIVE cone (beyond
          the locus) stays linear and grows while positive cones saturate at Peak -> response mean < 0 -> fit support 0
          -> grey under black (no NaN). Fix (bug fix, always on): a cone < 0 scales by the largest cone's roll-off gain
          (1 when no cone is above the anchor); bit-identical for all real colours (no cone < 0) and for cones <= mid grey;
          Contrast / Flare unchanged; upstream test35.hlsl untouched. Numpy sweep 16k colours: black pixels at >= 1/16 PW
          183342 -> 0; ramps never below 0.71 of peak so far; at <= 4x PW median luma +0.2 %, 852 px > 1 % darker, worst
          -22 % (deep beyond-locus blues). tw_psychov35 PASS amd64 + x86 (9a ours 0 / control 4132; ramp all-cones>0 diff
          vs 4b5099035 = 0; R.U.S.E. ps_3_0 slots 2082 / 2190 / 2212); test changed (9a expects lit, new beyond-locus ramp
          check, blue check now Contrast / Flare only). 17 builds pass (x64 14 + x86 3). [ ] NEEDS A RUN + ATN's EYE
          (PsychoV35 Recommended, HDR): black-hole glows now lit; deep saturated blues up to -22 % darker = ATN's call
          (LOOK-RISK row); normal content identical. [ ] key + Sonnet final -> merge.
        - [x] u0j_ DONE (scratch\u0j_\verdicts.md, out\; pins 304 / 304 ok). Two judge-input gaps (e7plift has no
          candidate files; F seeds 1-7 metas lack the k_stream key) -> reading 1 (k_judge3 as pinned) REFUSES those; reading
          2 (e7plift by pinned k_judge2; k_stream filled in memory only after the log's 'K SCENE' line proves it; k_judge3
          unchanged). A k2sun PASS (0 / 7, max |z| 0.69; provisional PASS confirmed). B (info till U1): e7p / e7pold /
          e7pswap FAIL 4 / 13 regions (7 / 14 / 21 / 28, z to -34.7); e7plift r2 PASS; U1 table row 1 = FIX RefOffset (light
          order not the bug). C controls pass own K files + CONTROL FAIL vs plain (e7p_ctl fails own 5 / 13, info); A/B
          pairs byte-equal. D census 4 / 4. E smoke PASS (must-BOIL control has power; DLAA none 0.078 vs Q none 0.025). F r2
          PASS all 7 (k1h / k1h7 exact, k2sunh 2.76, k3 2.99), controls CONTROL FAIL vs plain. No seed re-runs needed.
          COORDINATOR RULING 12-01: reading 2 RATIFIED (input-source fallbacks only, each proven by the run's own log; no
          threshold / rule change) + [ ] harness writes k_stream into NO_MASKS metas so later runs need no fallback.
          FURNACE ESCAPE LEAD (not proof): paths leave at the floor-wall junction: wall hit um above the 120 m ground, normal
          offset puts the origin ~2 um above the ground, ray heads down (58 / 67), misses the ground, leaves (61 / 104 within
          1e-5 m of a seam vs null 1-2 / 60). Same family as E7-P ground self-hits; SHIPPED PathRadiance likely leaks at wall
          feet. Prior art: Ray Tracing Gems ch. 6 (Waechter & Binder, self-intersection offset). -> U1 = RefOffset fix.
        - [x] hcp_ DONE (P cleanup, python -I verify all checks pass, nothing deleted): P 2234 -> 2010 lines (backup
          scratch\hca_\consolidated\all_plans_before_hcp.md). 30 skipped rows handled (62 old P lines edited; line 207's false
          [x] R02 install RE-OPENED, H 22219). New R-568..R-592 (12.1 watchdog read-failure test, PerfFix golden runs; 12.2
          X10 / X20 / REF_BREAK / P1 FSR metre / ContactShade 4K / O-HANG; 12.7 harness leftovers; 12.12 32-bit H1-H11 + battle
          clock) + 1 rule line (render_mt ON -> OFF driver trap). 259 lines moved verbatim to round_notes\all_plans_history_1201.md
          (blocks A-E, 0 open boxes, each with a pointer). 28 / 28 old plan files got the ARCHIVED 12-01 header. Memory:
          project_render_mt / project_roadmap / project_rome2_batch / project_tw_round -> memory\_archive\ (open items already in
          P). Verify: R-001..R-592 once each, A-01..A-63 present, id_map 816 / 816 destinations exist. [ ] Not settled: old
          'DONE 12-01 (proof col.):' prefixes in still-open text (old P 115-118, 156, 228, 560-569, 1164, 1554-1555), line 247
          'then V1; V2 copies B2' meaning, the D track (D2 -> T1b -> P1 -> G1) has no result line, R-555 per-item -> the
          done-check round. Delete offers kept: g11_ test, nsr_, g19_, Temp addon-cef401 (~2.2 GB), dis.py readers.
        - [x] hcq_ DONE (A-01..A-63 vs commits + two answer sheets the audit missed: decisions_for_atn.md 11-22 19:3x and
          atn_questions_1125.md rows 1-36): DONE 5 (A-03 / 17 / 24 / 32 / 54), ANSWERED 16, PARTLY 22, STILL OPEN 20. Folded
          into P section 10 (add) lossless (r644: 'Was:' keeps the old text; PARTLY = 'NOW ASK' reworded; ANSWERED rows with a
          task keep '[ ] task stays'). A-32 = GT-VBAO / GT-VBGI Auto Thickness ON (dfa 10), NOT the SSS one (never, 11-25).
          Same script: R-042 / R-118 / R-200 / R-383 / R-466 marked FIX BUILT (not merged), R-382 closed NOT A BUG, R-148 closed,
          R-145 -> R-593; new R-593 U1 RefOffset fix, R-594 rt_fog point 7 fix, R-595 k_stream in NO_MASKS metas, R-596 Tales
          2nd mask factor, R-597 keys / finals / merges of all unmerged 12-01 branches, R-598 tonight's bench checks.
        - [~] bf6_ GPU job STARTED 12-01 by the coordinator (bf6_job.ps1 read first: own-folder helpers only, Enter-GpuLock
          -Busy / finally Exit; 117 runs at 4K, ~55 GPU min, <= 15 GB D:\RenoDX_refs\bf6_; Nsight arms NOT in it) -> read
          summary.txt: T / A / F all PASSED / DONE, longest answer < 25 ms (base ~52-60), HARNESS_DUMP 0 CHANGED.
        - [ ] DONE-CHECK STARTED 12-01 (7 read-only Opus xHigh, brief scratch\dc_\brief.md, frozen plan scratch\dc_\P_frozen.md
          sha 373f1309): dc1_ P 1-747 + 837-1400 (0-11, 12.0, 12.1; A-lines skipped = hcq_), dc2_ 12.2, dc3_ 12.3-12.5, dc4_ /
          dc5_ 12.6 halves, dc6_ 12.7-12.9, dc7_ 12.10-12.12. DONE only with proof; replies = tables -> one checked apply script
          on the live plan (exact_old must match once) -> shorter lists for ATN. Plan NOT edited while they run.
        - [ ] KEYS STARTED 12-01 (read only, brief scratch\dc_\key_brief.md; Opus xHigh): kbf1_ bf1_1201, kbf2_ bf2_1201,
          kbf3_ bf3_1201, kbf5_ bf5_1201, kbf6_ bf6_1201, ka1c_ a1c_1201, ka2c_ a2c_1201, kp1b_ p1b_1201, kt1g_ t1g_1201 (may
          run its one build.ps1 -Test -Elf directly; denied = report). fu0a1_ (Sonnet High) FINAL of u0a1_1201 -> H0 merge.
          After each key: Sonnet High final; merge only after its NEEDS-A-RUN / GPU gate (R-597 / R-598).
        - [x] fu0a1_ (Sonnet High FINAL of u0a1_1201 2121a78f4) = MERGE: MUST 1 fixed (rt_d3d12.hpp:6368-6390 ambient_ / fog_
          COMMON -> UAV around the accumulate grid_pass, BOUNCE / REFLECTIONS request only; paths list set has neither; trace list
          returns both to COMMON :9393-9396). NITs 1-5, 7 done; left (no block): [ ] NIT 6 comment on the probe furnace-albedo
          byte + rays < 256 (:4487 / :5246), [ ] NIT 8 33 added lines > 120 cols (e.g. rt_path.hlsli:696), NIT 9 optional; new
          trivial: RENODX_TW_REF_CANDIDATE=\"\" now refuses (only unset = bounce). Shipped helper bit-same (all 73 rt_d3d12.hpp lines
          inside RENODX_REFERENCE, rt_path.hlsli inside PATH_PROBE; 106 .h of pin 0DD0BB77 byte-equal to helper_ref4). No file
          shared with bf6_1201 or the other open branches.
          => MERGED 12-01 6d6db3fb3 (H0; --no-ff; 4 files +239 / -34). [ ] M6 CPU half on 6d6db3fb3 before the next player
          install (R-498, not a gate). Plan edits queued for the dc_ apply: R-499 DONE 6d6db3fb3; NIT 6 / 8 -> R-597 tail.
        - [ ] u1o_ (Opus High) STARTED 12-01: R-593 U1 RefOffset / self-intersection fix (root cause first: W&B formula is
          already in RefOffset; reference + SHIPPED PathRadiance; prior art RTXPT / RTXDI / RTG ch. 6) on u1o_1201 from 6d6db3fb3;
          writes a GPU job script (E7-P K=8 + furnace escapes + shipped dump A/B) for the coordinator to run.
        - [ ] bf6_ job (running) first rows: T_release / release_rr / release_rr_on / release_nrd / release_smoke /
          rr_ao_reblur_release FAIL 1 each 'no memory kept by sets: 10..' AND the BASE helper fails the same (A_release_rr) ->
          not bf6_'s regression; [ ] cause of that check failing on atn-mods' helper too (harness w10c vs the check?). Others pass.
        - [ ] TOOLING (ATN 12-01 'why 55 min?'): GPU busy only ~36-44 % during a run, 0 % between runs (nvidia-smi 0.5 s);
          time = release tests waiting on the helper's 10 s idle timers by design + ~100 separate process starts (device, PSOs,
          BVH each) + writing / hashing ~12 GB raw 4K dumps on the CPU. Fix: all dump modes in ONE harness process, hash on the
          GPU / in-process, reuse a pinned base dump set instead of re-rendering the base, env-shortened idle timers for tests.
        - [x] ATN 12-01 ~11:4x: if Opus can't fix an issue after a real try -> ask ATN, he runs Fable (memory
          feedback_fable_review_end updated). ATN asked how to stop 'forgetting' done tasks without big cleanups (cleanup cost
          ~15 % weekly) -> coordinator proposal sent; waiting for his yes.
        - [x] kbf2_ KEY bf2_1201 (be2f7d362) = MERGE WITH NITS, merge only after its run (open gate). MUST none. Lock / device
          lifetime / tag (WH2T 0x57483254 at c1.x, 16 B copy at offset 0) / untagged = Musa's own bit for bit (WARP control has
          power, amd64 + x86 PASS) all checked. [ ] SHOULD 1: stronger run check = one-frame trace / Nsight at t01's draw: PS b4
          = our 32 B buffer, c0.xy = map brightness / burn (not 0), c1.x = tag; game's b4 rebound after; picture differs from
          Musa's own (+ SDR <-> V35 mid-battle no flash; exit / Alt+Enter / resolution: no crash, no copy warning). [ ] NITs:
          addon.cpp:484-488 success case first, :485 HRESULT in the warning, :452-453 rewrap < 120 cols, tests.cpp:1404-1412
          raw-bit compare (optional). Overlap: only bf5_1201 in test/tw_psychov35/tests.cpp, other hunks, merge-tree clean either
          order. [x] DELETE OFFER: scratch\bf2_\build_log.txt 3.46 GB (failed first build's log) after the verdict (ATN's word): deleted 12-08 on ATN's yes.
          Plan: NIT fixes + Sonnet final batched after all keys return (merges wait for tonight's runs anyway).
        - [x] kbf3_ KEY bf3_1201 (3fb3fae07) = MERGE WITH NITS, gated by its run. MUST none. Other games: same key ({texture,
          nullptr, 0, 0} = old texture-only key; alpha_scale_slot set only in Tales' SceneDraw) and same bytes (fxc dump: old
          code + one if_nz cb0[0].w block, skipped when component 0); only change = unordered -> std::map (eviction tie order,
          contents equal). [ ] SHOULD: rt_core.hpp:1609 slice keyed by material buffer -> one texture x many material instances
          = many slices (256 slices, 3600 frames) -> if the run shows near 256, apply the factor per capture or key by the
          factor's value. [ ] NITs: rt_core.hpp:2498 / :2500 braces; rt_atlas.cs_5_0.hlsl:29 'per texel'; :31 copy only the 4
          bytes of that component (dp4 lets inf / NaN in other components zero the slice); tests/atlas_scale.cpp:130 lock copy(0)
          == quantised raw alpha. Merge: overlap ONLY a2c_1201 in rt_core.hpp (one conflict at the Capture known-mesh block:
          keep both) -> merge a2c_ first, then bf3_ after its run. [ ] Run checks: build32 of one 32-bit rt_core user (Shogun 2 /
          R.U.S.E.); Tales RT in the Helper cut-outs match in-process; ~5 min densest foliage: 'atlas slices' well under 256 vs
          atn-mods; no new 'left out' lines.
        - [x] kbf6_ KEY bf6_1201 (89f6c5ae4) = MERGE WITH NITS, gated by runs. NGX calls all stay on the loop (DLSS guide 5.2.4
          checked), side thread = D3D12 releases only, joined at exit (main.cpp:1456); past MAX_PENDING nothing dropped (inline
          path). Control in the job: A_release_rr_on (base) FAILS 'longest answer 141.8 ms', T_release_rr_on (new) PASSES.
          [ ] SHOULD: one log line the first time pending hits MAX_PENDING (main.cpp:1298). [ ] NITs: 1 cap drains all 16
          (harness only); 2 braces main.cpp:801-803; 3 Lost() RR object released inline in release_idle (side-thread window vs
          MakeOwnDevice, main.cpp:984-986); 4 release_beside declared in release_idle + break :969; 5 rr_d3d12.hpp:237-240 call
          ReleaseFeature(). [ ] RUN: F_fg_new came back SLOW (1 phase < 15 fps) while F_fg_base DONE -> re-run base / new / base;
          slow phase on new only (esp. phase 2) = FIX FIRST. Rebuild + stamp the helper from the merge (EA3E9294 is on the old
          base). Merge order free (no shared files).
        - [ ] NEW (kbf6_ / bf6_ job): EVERY HARNESS_RELEASE run with ray tracing fails 'no memory kept by sets' on BOTH helpers
          (base A_release_rr 1042 -> 1839 -> 1934 MiB; new T_release 1042 -> 1616 -> 1711) -> atn-mods 431fb76dd or the w10c
          harness, not bf6_ -> plan line (R-600 queued), owner: next helper fix agent.
        - [x] kbf5_ KEY bf5_1201 (50013395e) = MERGE WITH NITS, only after ATN's eye. HLSL = model (217, 163, -36.1) ->
          (4.84, 4.99, -0.0259) both; sweep re-run exact; SDR fixed too (black 236364 -> 0); cannot go black at Recommended
          (proof); bit-identity holds. [ ] SHOULD 1 hue guard at every slider set (blue never above min(r, g); Gamut Compression
          1 lowest channel >= -1e-3 x Peak), tests.cpp:2153-2157 / :2209-2211; [ ] SHOULD 2 'black' = largest >= 0.25 x
          min(Peak, input max) (tests.cpp:2257-2263); [ ] SHOULD 3 OTHER SLIDERS STILL GO BLACK: Saturation 2 87676 / 1.09 M px,
          Shadow Contrast 0 82475, 0.5 35408 (every-setting rule -> plan line R-599 queued; not R-466's gate). NITs: rewrap
          tests.cpp:2078 / :2085, psycho_test35.hlsli:7; tests.cpp:2156 reuse within_peak; :176 comment. After bf2_ + bf5_ both in:
          run tw_psychov35 once on the merged tree (x86 + amd64). Scripts: coordinator scratchpad key_check.py / key_sliders.py.
        - [ ] DONE-CHECK hand-backs saved as TSVs (scratch\dc_\dc4_ / dc5_ / dc7_.tsv): dc4_ 88 boxes (DONE 2, DUP 26, PARTLY 14,
          UNCLEAR 1), dc5_ 89 (DONE 1, SUPERSEDED 1, DUP 13, PARTLY 11, UNCLEAR 1), dc7_ 78 (DONE 4, SUPERSEDED 1, DUP 6, PARTLY 3,
          UNCLEAR 1). Apply waits for dc1_ / dc2_ / dc3_ / dc6_.
        - [x] KEYS DONE 12-01 (all 9): kbf1_ bf1_ MERGE WITH NITS (gate: menu quit + battle quit log; SHOULD skip unload on
          crash exits via device_loss::unhandled_logged + build32; helper exit code is the job's, don't gate on it). ka1c_ a1c_
          MERGE WITH NITS (merge PC1-PC3a up to f5331f39e after GC4 dis.py; hold PC3b b6dc45b88 until GC9 + GC3; 32-bit clang-cl
          syntax check 0 errors; FLUSH ORIGIN CORRECTION: 001df2989 Carlos Lopez 2024-12-25 added it for every API, 18c82b4d2
          only removed it on D3D12 -> the a1c_ box above and b6dc45b88's message are wrong; merge message carries the fix).
          ka2c_ a2c_ FIX FIRST (MUST 1 census same_index_buffer / animation-map counted on wrong draws; MUST 2 build32 not run).
          kp1b_ p1b_ MERGE WITH NITS (no run gate; SHOULD lock-log, counter wording, objects_scaled first tail-call test, -Elf
          + build32; [ ] S2 item = A3 implementer: ROW_GRASS += slots 24 + 31 + building slider min >= 1; A3 must not ship a
          building default != grass until GB8). kt1g_ t1g_ BUILT (-Test -Elf exit 0, 9 / 9 test exes; dll e9e9c2ec) MERGE WITH
          NITS, no run gate; p1b_ first then t1g_; P5 brief: 4 test lines + a real SITE_CHECK control; P6 1.3.40 probe = NO
          sites.h row: LoaderHooked(FETCH_ENTRY) one log line (loader hook / game bytes / other), image_lo / hi computed once.
          (+ kbf2_ / kbf3_ / kbf5_ / kbf6_ above.) [ ] FIX ROUND next: 5 Opus Medium agents (scratch\dc_\fix_brief.md): p1b_ +
          t1g_, a2c_ + bf3_, a1c_ + bf1_, bf2_ + bf5_, bf6_ -> Sonnet High finals -> merges (no-gate ones now: p1b_, t1g_, a1c_
          PC1-PC3a; the rest after tonight's runs).
        - [x] DONE-CHECK APPLIED 12-01 (r652, backup scratch\dc_\all_plans_before_dc_apply.md): 182 / 182 rows applied, 0
          skipped (dc1_-dc7_ TSVs + queued edits; DUPLICATE targets all stay open, no cycles). Plan boxes [ ] 711 -> 589,
          [x] 136 -> 265. New R-599 (V35 other sliders still go black), R-600 (release check 'no memory kept by sets' fails on
          atn-mods' helper too). UNCLEAR left for the coordinator: R-008 / R-009 / R-010 (in Caesar's 11-24 package?), R-080,
          R-170, R-198, R-213, R-236 (Attila tooling filed under D1), R-330, R-535.
        - [x] ATN 12-01 ~12:xx ANSWERS (r654, P backup scratch\dc_\all_plans_before_r654.md): all picks taken except A-05 (keep
          the note), A-01 DONE (1.3.28 fix sent to Sol), A-11 ('untested on other CPUs'), A-43 / A-46 PARKED (after Attila + WH3
          incl. unified PT / after the CPU + GPU sections), A-53 closed (32-bit frozen, keep its files), A-62 v2.5.7 final for
          now. Closed: A-01 05 35 42 50 53 55 58 59 62. Tasks (open P lines): A-02 04 07 08 11 13 18 26 27 29 34 37 47 48 49 52 60.
          Deletes done: A-58 lookup L-e06ebb14db3b.json -> Recycle Bin; A-59 D:\Dev\renodx-ejob (10 junctions unlinked alone,
          worktree removed, ejob-fork kept). Rules: ONE TASK = ONE P LINE (R-602 plan_check.py), GPU JOBS KEEP THE GPU BUSY
          (R-601; u1o_ told), FABLE 5.2 HIGH FINDS / OPUS 5.5 FIXES (R-603 memgrow job + command given to ATN).
        - [x] bf6_ GPU JOB DONE 12-01 11:55 (summary D:\RenoDX_refs\bf6_\summary.txt, 15 GB): stall fixed (new longest answer
          0.1-3.8 ms vs base 69.5 / 141.8 ms FAIL); HARNESS_DUMP 392 outputs, 0 CHANGED, 5 NRD base not repeatable; release
          'no memory kept by sets' fails on both (R-600); F_fg new phase 1 10.8 fps vs base 17.5 (phase 2 30.5 vs 32.7).
          [ ] R-118: F_fg ABABA re-run on fx5_'s A2814715 STARTED (scratch\bf6_\bf6_fg_rerun.ps1, ~3 min) -> Sonnet final.
          [ ] R-118: delete offer D:\RenoDX_refs\bf6_ dumps (~15 GB) after the merge verdict (ATN's word).
        - [x] fx5_ bf6_1201 DONE 3a946924b (pushed, not merged): SHOULD one-time MAX_PENDING log line (main.cpp:1306-1324,
          flag :591), NITs braces :802-806, release_beside in release_idle :972-978, Lost() RR released inline :990-996,
          Shutdown() -> ReleaseFeature() rr_d3d12.hpp:236-237. Helper build_fix A2814715, WARP tw_gpu_completion +
          tw_helper_lifetime PASS. Not on a real GPU yet (= the F_fg re-run). R-118.
        - [x] fx3_ DONE 12-01 (R-597, R-042): a1c_1201 9a9799cde gate comment (resource_upgrade.hpp:3358, sits on the HELD PC3b
          b6dc45b88), tests.log 4 / 4 PASS (cause: NoDefaultCurrentDirectoryInExePath=1, run_tests.cmd now .\*.exe), LTO addon64
          06e81c58; GC4 by llvm-objdump on a /MAP relink (scratch\a1c_\gc4_dis.txt; tools\tw\dis.py does not exist): both
          OnPushDescriptors do no frame set-up before the first ret, tail calls are je / jb. bf1_1201 c7a800f99 no unload at a
          crash exit; addon64 eb2565b7, addon32 eca33168; stack-overflow exit still unloads.
        - [x] fx2_ DONE 12-01 (R-597, R-383): a2c_1201 1ca02e251 MUST 1 (raw index buffer compared under if (tabled), animation
          map only for UNIT) + MUST 2 (twrome2 / thrones addon32, twattila / wh3 addon64 build) + NITs; bf3_1201 95f0dad1c NITs,
          Tales tests 6 / 6, 32-bit check via twrome2.addon32 (Shogun 2 / R.U.S.E. have no 32-bit target). scratch\fx2_\build.cmd
          returns exit 0 on a failed configure: do not reuse.
        - [ ] FINALS (Sonnet High) STARTED 12-01 (R-597): fk3_ a1c_ + bf1_, fk2_ a2c_ + bf3_; fk for bf6_ after the F_fg verdict
          (R-118); p1b_ / t1g_ and bf2_ / bf5_ after fx1_ / fx4_.
        - [x] R-602 plan_check.py BUILT (tools\tw\round_notes\plan_check.py): new open HANDOFF boxes need an id in P, ids in code
          commit subjects must be closed, one line per id; --mark stores the base, --archive moves done lines weekly. CLEAN.
        - [x] MERGED 12-01 (R-597): a1c_ PC1 + PC2 + PC3a + the comment cherry-picked onto atn-mods (575b3a96f 957ee0f64 19f1b7131
          1176fc5c5; fk3_: GC4 evidence sound, the map puts both gates where disassembled, tail jumps valid); PC3b b6dc45b88 stays
          HELD (cherry-pick after GC9 + GC3). a2c_1201 merged eefabcd7e (fk2_: MUST 1 + 2 fixed, no run gate). Builds after
          both: twattila + twwarhammer3 addon64, twrome2 addon32 OK. Pushed.
        - [ ] fk3_ bf1_1201 MERGE WITH NITS (R-042), tonight's run checks: ReShade.log 'the game exits (code N) with its D3D11
          device: the add-on unloads here.' on the frame thread (not 'another thread', not 'exit hook could not be installed');
          'Unregistered add-on' before 'Exiting'; no 'Add-ons are still loaded!'; process gone in a few s, no WER 1000 /
          CrashDump; no new WARN / ERROR; menu quit AND battle quit. SHOULD overflow_unhandled -> fx6_ (running).
        - [ ] fk2_ bf3_1201 MERGE WITH NITS after its Tales run (R-383); conflict resolution in the plan line. New a2c_ NIT
          (census text denominators) -> fx6_ on a2c2_1201 (R-597).
        - [x] F_fg GATE PASS 12-01 (R-118): 6 fix vs 7 base runs interleaved, no phase under 15 fps, phase 2 -4 % not
          significant (U 8 > 6), no per-frame code changed. [ ] fk5_ Sonnet final bf6_ RUNNING -> merge -> rebuild + stamp helper.
        - [ ] u1o_ FIX BUILT (R-593): cause = triangle-size ray error (details in the plan line); u1o_job.ps1 (74518FCD, 55 runs,
          ~11 min, <= 4 GB D:\RenoDX_refs\u1o_) RUNNING; then key + Sonnet final. Delete offer after the verdict:
          scratch\u1o_\run_warp_* (~600 MB), warp_out, helper_base.
        - [x] fx4_ DONE 12-01 (R-200, R-466, R-599): bf2_1201 b88e3a077 NITs, WH2 addon64 7cdee447, tw_psychov35 amd64 + x86
          PASS; bf5_1201 448588773 SHOULD 1 + 2 + NITs (test + hlsli comment), control fails, ours 0, amd64 + x86 PASS; other
          sliders' under-black on edge inputs printed 'open' (12 cases) = R-599. [ ] fk4_ Sonnet final bf2_ + bf5_ RUNNING.
        - [x] MERGED bf6_1201 53d18dcea 12-01 (R-118): fk5_ MERGE WITH NITS (NGX on the loop, D3D12 releases beside and joined,
          Lost() RR inline, no double release; phase-2 fps: no per-frame path changed; cap never engaged in F_fg). Merged
          helper build check in scratch\bf6_\build_merged (running). [ ] Rebuild + stamp from atn-mods at the next install.
        - [x] fk4_ 12-01 (R-200, R-466): bf2_1201 + bf5_1201 MERGE WITH NITS, merge-tree clean (any order); gates: WH2 run
          trace (R-200), ATN's eye (R-466). NITs + bf5_ SHOULD (CHECK open <= 12) sent to fx6_ as fixes 3 + 4.
        - [ ] u1o_ GPU JOB 12-01 12:09-12:20 = NOT PASS (R-593): lost samples gone (0 short / 0 lost), dumps P4 PASS, furnace
          energy EXACT; but e7p seed 0 refused (no outputs), E7-P judge 6 / 13 + lift control 8 / 13 FAIL, furnace marks x2000
          (counting?), GPU busy line FormatError. u1o_ resumed to diagnose (read only on data) + give the same-seed re-run. Not
          merged. [ ] delete offer D:\RenoDX_refs\u1o_ (5.6 GB, over its 4 GB plan) after the verdict.
        - [x] fx6_ DONE 12-01 (R-042, R-200, R-466, R-597): bf1_ f2edcde07 overflow skip; a2c2_ 322dc3750 census text -> MERGED;
          bf2_ b41bd231a rewraps (shared_mutex kept: CXX_STYLE.md); bf5_ 1c5f99008 CHECK open <= 12. All built / tests PASS.
          bf1_ / bf2_ / bf3_ / bf5_ now wait only for tonight's runs + ATN's eye (R-598).
        - [x] fx1_ DONE 12-01 (R-597): p1b_1201 e21399f2b (S1 unlock before log, S2 counter -> second_class_joins, S3 tail-call
          test fails on the mutant, NITs; -Test -Elf 0 failures, 962 checks) + t1g_1201 43c601731 (SITE_CHECK test lines, NITs;
          937 checks). [ ] fk1_ Sonnet final RUNNING -> merge p1b_ then t1g_ (no run gate).
        - [x] MERGED 12-01 (R-597): p1b_1201 61f7badb1 (fk1_ MERGE: unlock before log, rename safe, S3 test kills the mutant)
          + t1g_1201 738ca6f33 (fk1_ MERGE WITH NITS: SITE_PATCH checks unchanged, CHECK added), patcher_test.cpp auto-merged.
          [x] combined plugin -Test -Elf build PASS 12-01 (15813 checks, 0 failures; all test exes ran) -> atn-mods pushed. A3 item -> R-604 (+ impl_plan A3 row).
        - [x] FABLE memgrow DONE 12-01 (R-603, ATN ran it, $10.68): R-600 = test bounds vs a D3D11 deferred-destruction
          backlog at 4K (no per-set leak); R-118 fence +11.9 GB = start-up + Nsight's 4.3 GB buffer, no growth; lead L1 183 MiB
          unproven. 8 denials (5 Bash outside its allow list, 3 WebSearch: not in the job's tools). [ ] fx7_ implements T1 +
          C3 + C2 switch + ns_trace_run.py logging + ml_job.ps1 (R-600, R-118); coordinator runs the job.
        - [ ] u1o_ ROUND 2 12-01 (R-593): 4cf4a349b fixes both round-1 regressions (reference shadow-start direction; leaving-
          ray back-up crossed the floor -> back up along the incoming ray); job re-run RUNNING (D:\RenoDX_refs\u1o_r2, ~12 min).
          GPU busy 6 % (one seed per start) -> R-605 harness multi-run mode. [ ] delete offer D:\RenoDX_refs\u1o_ (5.5 GB) after
          the round-2 verdict.
        - [x] PLUGIN combined -Test -Elf build of the p1b_ + t1g_ merges PASS, atn-mods pushed (R-597).
        - [ ] GAME BENCH gb1_ STARTED 12-01 12:4x (R-598; ATN: screen on): bf1_ quit logs, bf2_ WH2 fog trace, bf3_ Tales
          cut-outs + atlas slices, bf5_ look shots for ATN; waits for u1o_'s GPU lock. bf6_ dump_new + dump_base2 (7.7 GB) ->
          Recycle Bin on ATN's word (dump_base kept: u1o_ uses it).
        - [ ] u1o_ ROUND-2 JOB PASS 12-01 12:50 (R-593): P1-P4 PASS (0 lost samples in 16 / 16 seeds, furnace marks 0 / 0,
          dump A/B none over). Summary bug fixed (u1o_job.ps1:241). [ ] key ku1o_ (Opus xHigh) RUNNING -> Sonnet final ->
          merge. [x] D:\RenoDX_refs\u1o_ (round 1) recycled 12-01 on ATN's word (text kept: u1o_r1_text).
        - [ ] fx7_ DONE 12-01 (R-600, R-118): harness T1 + C3 (copy 26FE5C20), helper test switch ml1_1201 6f98a5aac,
          ns_trace_run.py logging, job ml_job.ps1 (9 arms) QUEUED behind gb1_'s GPU lock. [ ] verdicts -> port T1 + C3 to the
          master harness; gpu_trace.ps1 '2.5 GB/s' text = ATN's file (after N1 / N2).
        - [ ] FABLE CPU ENGINE JOBS READY 12-01 (R-606; ATN: engine code = Fable 5.2 Medium on his API credit): p4f (P4 R01
          + B10, then P5 soldier parts; cap $60) + p23f (P2 S04 + P3 T12 + R-568 test; cap $30), two PowerShell windows side
          by side, worktrees D:\RenoDX_wt\p4b_ / p23_. R4 addendum pkgb_addendum_s0c.md written. [ ] ATN runs them tonight.
        - [ ] ku1o_ DONE (R-593): u1o_1201 MERGE WITH NITS, no MUST, no run gate. [x] NIT round fx8_ 345f2e078 + coord ed8e9c47e (tested form kept: 106 / 106 headers byte-equal). [x] su1o_ MERGE WITH NITS -> MERGED f75270e45 12-01 (comment-only NITs left for the next writer).
        - [ ] RULE 12-01 (ATN): no WARP when the GPU can do it (memory feedback_fix_tooling_now). Sweep of the ~100 WARP
          test files = R-607: wgc_ DONE (scratch\wgc_\report.md, groups G0-G5); G0 wg0_ RUNNING (tw_device.hpp, warp.hpp, GpuLock -Kind shared, pilot tw_ao_upsample). [ ] ATN Q1-Q4.
        - [ ] CPU PLAN WAVE 1 (12-01, ATN at work): a3b_ (Opus Medium) = impl_plan A3 + R-604 on a3b_1201; h1m_ (Opus High) =
          H1 PKG-A M01 helper warm start on helper_ab_1201 (only helper-file holder until H7). Both: GPU tests, never WARP
          (R-607 rule). u1o_ merged helper build OK 7C330C92.
        - [x] gb1_ GAME BENCH DONE 12-01 (R-598, scratch\gb1_\report.md): bf1_ PASS -> MERGED fe6efc9d3. [ ] bf2_ PARTIAL
          (trace build with the 3 b4 hashes + one WH2 start). [ ] bf3_ NOT RUN (computer-use for Tales denied: ATN at home).
          [ ] bf5_ look shots for ATN's eye.
        - [ ] ATN 12-01 ~13:4x: R-607 Q1-Q4 = all picks. [x] R-608 ATN YES 12-01 evening -> [ ] apply: exclusive only for timing / Nsight / games,
          shared for correctness jobs = coord's proposal, waits for ATN's yes.
        - [x] MEMGROW JOB DONE 12-01 13:26 (D:\RenoDX_refs\fx7_ml): R-600 CLOSED (test expectation; T1 settle fixes it, leak
          control C2 fails as wanted); R-118 fence half = measuring artefact (flat after one Nsight step). [ ] R-609 L1
          CONFIRMED ~184 MiB per RT + RR set until exit -> ATN picks the route. [ ] fx10_ ports T1 + C3 to the master harness,
          then R-605 multi-run mode (same file, one writer). [ ] gpu_trace.ps1 comment text = ATN's.
        - [ ] a3b_ DONE 12-01 (R-604 / PKG-B S2): e8858d870 on a3b_1201 = building row (default 1x = grass) + LOD Caller
          Trace button + ROW_GRASS slots 24 / 31 + one-time copy; addon64 D3FACF21, F7 6 / 6 PASS. [x] ka3b_ key = FIX FIRST (test regex). [x] fx13_ 32352cb32 (tests PASS, real addon32 OK). [x] ka3s_ final -> MERGED 09d67249c (addon64 C19F08DA, addon32 656195F0).
          Sonnet -> build32 check -> merge. [ ] G1 / GB8 run checks.
        - [ ] wg0_ G0 DONE 12-01 (R-607): ce65dd4c0 on wgx0_1201; pilot tw_ao_upsample G arm on the 5090 = W arm (13 ok +
          CONTROLs equal). [x] exe timing G 0.201 / G2 0.198 / W 0.085 s (tiny test: device creation). [x] kwg0_ key = MERGE WITH NITS. [x] fx12_ 59471b67e (R1 G = W, torch_traced bit-exact on the 5090). [x] kwgs_ final MERGE WITH NITS. [x] fx15_ dc49a2066 -> G0 MERGED a3c8762fd. [ ] G1-G4 running (wg1_..wg4_, R-607). [ ] G5 after bf5_.
        - [ ] fx9_ DONE 12-01 (R-200 / bf2_): 63f084e5d; b4 trace NOT PROVEN (trace runs before our bind). [x] fx11_
          one-frame bind-time check + WH2 run = PROVEN f0f2025be (4 facts, DLAA ran on a matching helper). [x] kf2s_ final MERGE WITH NITS. [x] fx14_ NITs 36c06a62d -> bf2_1201 MERGED 12-01 (merged build below).
        - [ ] h1m_ DONE 12-01 (R-610 H1 / PKG-A M01): helper_ab_1201 47d6dd064 + 0f4894bfa, helper 8138B239; first request
          cold 1665 ms -> warm 118 ms, 46 real starts PASS. [x] kh1m_ key MERGE WITH NITS (4 SHOULD). [x] fx16_ 24ca9a09f (56 real starts PASS, warm 121 ms). [x] kh1s_ final OK for H2. [x] h2f_ H2 cd85362fc (57 real starts PASS; RR + NRD makes no NRD). [x] kh2_ FIX FIRST (2 MUST: soft shadows black on the 2nd set; soft-shadow recordings refused). [x] fx23_ 761fdb6ca (MUST 1 no bug, MUST 2 fixed, all harness arms pass at 4K). [x] kh2b_ re-key FIX FIRST: one new MUST (the resident's seeded resets turn into full reloads). [x] fx25_ 839dec46d (seeded resets stay resets; 8 harness arms pass at 4K). [x] fh2_ MERGE = H2 done (H3 GF13 passed earlier). [x] gla_ GL-a: GA4 PASS, GF10 PASS, GF9 FAIL one rule = R-648 (old, same on H1; own item). [x] h4_ H4 DONE 28bf681c7 (helper ADE288D6, bit-equal vs helper a, -1216 MB; R-652 / R-653 new) [x] kh4_ MERGE WITH NITS [x] fx36_ d7a0264c3 [x] coord GPU arms + GF9 (all PASS; R = harness timing race, R-656) [x] r656_ probe [x] fh4_ MERGE WITH NITS (no run had the D3D12 debug layer) [x] dl1_ layer ON: H4 clean (only #1328 buffer-state WARNING, not H4 = R-657) [x] R-654 gated_build.ps1 -Helper (12 GB floor) [x] r648_ 93274aba9 (cause proven: D3D11 deferred destruction; GF9 now within 0.3 GB except FSR +337 = R-648b) [x] coord GPU parts run PASS (all 6 parts, 0 FAIL) [x] kr648_ MERGE WITH NITS [x] fx35_ 4c3ddb8be [x] coord GF9 run (FSR +405 / +338 = R-648b) [x] fr648_ MERGE WITH NITS [x] MERGED into helper_ab_1201 55f3cb572 [x] ATN: free at once (early release kept) [x] fx37_ buffer states 4de67df33 (layer: 0 messages, R only its own removal INFO) [x] kfx37_ MERGE WITH NITS [x] ffx37_ MERGE WITH NITS = R-657 done on helper_ab_1201 (NITs = R-660). Fable p4m (p4b_ merge follow-ups) [x] ATN started -Jobs p4m [x] p4m hand-back (9 exes 0 failures, 7 / 7 mutants) [x] namemap port [x] fp4m_ MERGE WITH NITS -> p4b_1201 MERGED 7130b1cc1 [x] a7_ soldier part row 0ca255eb6 (default 1x, F7 9 / 9) [x] ka7_ MERGE WITH NITS [x] fa7_ db28b0f03 (F7 96 / 96, mutants killed) [x] fka7_ MERGE WITH NITS [x] MERGED 1a23e5f7c [x] mc11_ merged check PASS (F7 96 / 96) [x] R-663 build memory rule deadlock fixed (own process tree), r645_ + fx30b_ runs restarted [x] ATN: soldier row default keeps 1x [x] ATN: game runs batched after the CPU implementation (g1_ stopped before the game). [x] g1_ stopped, nothing installed, staging restored. [ ] G1 in the game batch (C8 smoke first). [ ] R-666 runner kinds for 5 G1 checks + attila64 entry in tw_install.py (T3). [x] p6b_ P6 brief + setup (worktree p6_, namemap copy, runner row). [x] ATN started -Jobs p6. [x] p6 job done (49 min, $16.88, tests + mutants pass). [x] kp6_ MERGE WITH NITS. [x] p6m Fable NIT brief + runner row ready. [x] ATN started -Jobs p6m (12-02 night). [x] p6m done (S1 + S2 + NITs, tests + 11 mutants). [x] P6 merged eb6c27047 + namemap rows ported. [x] t3_ T3 + R-666 bench tooling done (dry + synthetic only). [x] kt3_ USE WITH FIXES (W3_SET soldier key, S1 p6m-only). [x] t3f_ fixes + restage (plugin 3cbc558e with P6, add-on 63e95f60). [x] rs0 / rs1 rows. [x] st3_ USE: T3 ready for the game batch (helper rebuild needed before any install). [ ] A8 after the P branch. [x] R-667 gated_build stall stop (fix 15). [x] rc1_ fixed r645_'s build config (dev shell). [x] r645f_ fixed 3 test bugs, all 5 pass at 4K. [x] kr645_ MERGE WITH NITS. [x] r645n_ NIT round ee66f3066 (all pass at 4K). [x] fr645_ final -> MERGED 690f46386 (divinity1 FirstTile fix in the merge). [x] mc14_ merged check ALL PASS. [x] tt1_ test round done (R-662 / R-670 / R-671, all GPU PASS, mutant fails). [x] ktt1_ FIX FIRST (ruse_bridge hid a failed replay). [x] tt1_ merged cfcb57864 (R-662 / R-670 / R-671). [x] ae2_ R-642 + R-646 built (Off = game bytes; Pharaoh / Troy meter-fix rows). [x] kae2_ FIX FIRST (commit message, runtime replacement, Pharaoh SDR row). [x] ae2f_ merged 32c7a8715 (R-642 / R-646). [x] mcae2_ merged check PASS, worktree removed. [x] Old ae2_1202 branch deleted on the fork (ATN, 12-02). [x] Superseded proof runs u2_ / ku2_ / u2f_ / kh0u_ / h0u_ / h0f_ / h0g_ / igs_ deleted from D:\RenoDX_refs (ATN, 12-02; 469 GB free). [x] z5p_ R-644 port built (psychov35 part 3 fails on fp32 cancellation in the shader). [x] kz5p_ GO WITH FIXES (exact shader identity; DOF test variants were black). [x] z5f_ fixes in, psychov35 passes. [x] z5r_ mismatch not reproduced in 4.08M draws; diagnostics added. [x] R-644 merged dfa8f7a7e. [x] mcz5_ merged check PASS, worktree removed. [ ] psycho_test31.hlsli:1022-1026 has the same fp32 cancellation; fix when V31 is next touched (R-644). [ ] On the next Rome II tile mismatch read the new printout and root-cause it (R-644). [ ] R-670 unbuffered stdout in piped tests. [x] t2_ bench tools bundle (dry runs clean). [x] kt2_ review NO (trace mask anchor, memslope row spacing). [x] t2f_ fix round (a64_ab d9e0dfb7, masks + memslope fixed). [x] ft2_ final OK FOR THE GAME BATCH; T2 DONE (a64_ab c279afe7). [x] ATN: soak replay = the longest -> day1.replay. ATN asleep 12-01 ~23:1x: keep going through the plan, GPU first, CPU too. [x] r665_ rome2 hierarchical march = test scene fixed (73c07447e). [x] kr665_ MERGE WITH NITS (+ found: Rome II Reflection Quality above 4x does nothing on the hierarchical path). [x] r665n_ NITs + slider fix (0ff4275c9: Rome II Reflection Quality 8x / 16x work now). [x] R-665 merged 05e3ecd69. [ ] ATN: 8x-16x cost note. [x] wh2s_ WH2 ssr00 bit-exact + legacy fog + game-bytes part (R-637 / 638 / 640). [x] kwh2s_ MERGE WITH NITS. [x] wh2f_ 9b3903f3b (GPU + WARP PASS, part 35 guards fog / DoF). [x] part 35 mutant FAILS as it should. [x] WH2 merged d08163e75. [x] mc15_ merged check ALL PASS (R-665 + WH2). [x] u2_ unified PT U2 recording mode built + proven (day1 / night1 / sea1 bit-equal). [x] ku2_ GO WITH FIXES (compose double-counted the game's bounce, depth guide, jitter, checks). [x] u2f_ w10e fixes (all MUST proofs pass, Multi-Bounce was off). [x] su2_ GO for w10e. [x] u2f_ H0u spec v2 + w10f. [x] h0u_ H0u hook + w10g, 16-frame re-proof passes (seed map must be x 4097). [x] kh0u_ GO WITH FIXES (seed x 4097, new seed checks, scaled told jitter). [x] h0f_ fixes + w10h (found: DLAA recordings never upload guides). [x] h0g_ DLAA guides fixed, w10i (sea1 still fails the seed check). [x] igs_ per-seed noise design (all 6 seeds pass on 3 recordings). [x] sigs_ GO WITH CHANGES (lab builds only). [x] igi_ per-seed noise in (lab only; release bytes identical; all 6 seeds pass). [x] sh0u_ H0u chain READY (merges with H5 / H6 after GF7 / GF8). [x] u0f_ U0b inputs filled (both truth variants; budget ~118 GPU min). [x] u0c_ U0b decisions (CPU views to the GPU, same_route truth). [x] su0c_ final (D1-D8 GO WITH CHANGES). [x] u0c_ D0 v2 (GPU-built AS + RayQuery). [x] su0d_ Sonnet final (GO WITH CHANGES). [x] u0c_ round 3. [x] su0d_ delta check (GO). [ ] w10k 1A implementing, then 1B, 1C -> U0b full plan. [ ] M1 check in code, cornell D = 0 gap, RR specular inputs (H0u line). [ ] Harness per-pixel CPU loops to the GPU (R-672). [ ] U0 plan gaps: c5 truth, SE check in code, cornell GI (R-673). [x] shc_ SHaRC vs NVIDIA's sample (hang cause inferred, not proven). [x] shc_ source-check section, no bin link. [x] sshc_ final (GO WITH CHANGES). [x] shc_ fixes + lab build (no plays). [x] sshc_ delta (full morning set cleared). [x] shc_ F1-F6 + dry runs. [x] sshc_ re-check (morning set cleared). [x] shc_ fix A. [ ] hang arms with ATN awake (R-054). [ ] ATN: Nsight's default sets GPU clocks to base, keep or 'unaltered'? [x] unified PT v2.10 written (upt210_), suv_ final GO WITH CHANGES; [x] fixes; [x] suv_ delta; [x] v2.10 final (bb182484); [x] U12c 12-03: ATN chose fast trace default + 'TLAS Build' row (Fast Build option), u12c_1203 aa3f193fe, key MERGE WITH NITS; [x] U12c merged into helper_ab_1201 (0506184de, sku12c_ GO WITH NITS); [x] re-pin: tree + 6 helpers at the merge, u12c merged, U12c pin check passes (it was already in u0_plan.py); [x] U0c planning round 25 (c2 native list runnable; c1 list form, c3 / c4, c6 inputs open); [x] lab render scale (ATN route c) ef2ad2baa merged into helper_ab_1201 (keys MERGE WITH NITS / GO WITH NITS); [x] fix round 62f174fb2 merged (lab settle bug fixed, quarter flag proven, c2 warms); [x] c2 native + Q recorded (192 plays, A/A <= 0.2 %): DLSS Q costs 0.50-0.64 of native (trace / bounce / reflections ~0.46, scene build unchanged); [x] c2 Nsight per pass (Q / native 0.52-0.70 of all passes; scene build passes do not scale); [x] U0c c1 list form (name|args|env) + c1 list (232 modes) pinned, dry run holds; [ ] c1 run (try 1 12-04 stopped on its own deliberate removal row: u0se_ keyed the test-switch faults + final lines, kc1_ key, then re-run ~70 GPU min); [x] c6 inputs (w10k_, open_plane 3a9ebeff); [ ] c6 run (~55 GPU min); [x] plan triage T1-T6 + mrg_ (819 open boxes, 125 stale ticks with proof, tri_\MERGED.md 61 lanes); [ ] wave 1: 44 agents (28 lanes + 16 designs) running, review on top per lane, coord merges; 12-04 ~11:45: 30 hand-backs logged in all_plans (designs D-1..D-10, D-17, D-18, D-20, D-25 done), 12 keys running (11 designs + khc_), wave 1b started (13 Attila / helper lanes; ports parked), ATN 12-04 answers Q1-Q15 in all_plans (all ports + releases wait until the Attila GPU + CPU plans are done; Sol note after the CPU tests), cleanup verify cln_ running (deletes only after its table), c1 RUNNING since ~12:20 (u0se_ S1 kc1s_ GO WITH NITS, dry run exit 0; coord_\c1_run_r1093.txt), c6 next, then the shared GPU batch (tri_\ready_queue.md: 20 jobs ready); 12-04 ~13:00: keys done D-1 / 2 / 3 / 5 / 7 / 8 / 9 / 10 / 17 / 18 / 19 / 25 (all GO WITH CHANGES) -> fx*_1204 fix rounds + Sonnet finals (k2d7_ / k2d25_ running); code keys kac_ / khc_ MERGE WITH NITS (nit rounds running), kthc_ FIX FIRST (thc_ round 2), kar_ / khg_ / khf_ / kht_ / khn_ / ktw_ / kas_ / ktb_ / kag_ running; hab forward merge atn-mods -> helper_ab_1201 909bc57e5 (R-639 pairing); ATN 12-04: F1 + F3 WARP (NuGet 1.0.23 in D:\RenoDX_refs\warp_nuget_1023, R-708), RAM floor per build key (gated_build, tl_), correctness GPU jobs side by side on shared tickets (SHARED_MAX 2 -> 4 with VRAM needs, staged by tl_); [x] D: list A deleted on ATN's word (289.6 GB, D: 410 GB free); c3 / c4 after the S3 re-recordings, c5 after rr_go; [ ] TLAS Build row for Shogun 2 / Ryse / R.U.S.E. own RT pages (coord, their next port round); [x] harness step 1A built, not all green; [x] kw10k_ review (GO WITH CHANGES, 2 MUST); [x] w10k_ / u0c_ fixes; [x] kw10k_ delta 2 (GO); [x] u0c_ round 6 for 1B's stop; [x] su0d_ delta 6 (GO); [x] u0c_ round 8 (1B causes + guides rule); [x] su0d_ delta 7; [x] kerr_ review (shadow-flip rule was wrong, redone from Falcor's way); [x] u0c_ round 10 + re-checks (GO with changes); [ ] harness step 1B (w10k_, offset + proofs); [ ] D:\RenoDX_refs\w10k_\r3 (24 GB) kept until those are settled; [x] u0c_ decisions round 4; [x] su0d_ delta 4 (GO, freeze 75 approved); [x] u0c_ round 5; [x] su0d_ delta 5 (GO); [x] u0se_ truth-noise check code; [x] kse_ review (GO WITH CHANGES, 2 MUST); [x] u0se_ fixes; [x] kse_ delta 2 (2 older MUSTs); [ ] u0c_ guides rule -> u0se_ -> kse_ delta 3 -> repin; [ ] KEEP UNTIL THE U0b VERDICT: the 8 per-seed recording dumps and the D:\RenoDX_refs\w10k_ truths (nothing protects them from a clean-up); [ ] U0c: c6's CAP_ check must say NOT RECORDED when a CAP row has no run_meta.json, c5 lacks truth_spec checks; [x] nvg_ unified PT v2.9 vs NVIDIA's guides (2 MUST). [ ] upt210_ writes v2.10 -> Sonnet final. [ ] ATN: RR domain D1 or D3 (R-120). [x] NVIDIA guide gate: brief block, nv_guard.py, both port skills (R-675). [x] widened to every technique's official source (R-675). [x] cga_ audit (CPU-made RT data): 6 red flags -> R-677..R-682, cleanup R-683. [x] osa_ audit (AO, SSS, GI, upscalers, ...) -> red flags R-684..R-692 (+ R-143 XeSS input). [ ] RR specular input gap (R-684). [ ] Camera-cut reset (R-685). [ ] ATN: upscaler placement (R-686). [ ] Local lights GPU -> CPU -> GPU (R-677). [ ] WH3 terrain + grass count waits (R-678, R-679). [ ] Helper CLAS args, BLAS-address table, TLAS descs on the CPU (R-680, R-681, R-682). [x] sdkv_ SDK versions checked, newer ones downloaded. [ ] NRD master SIGMA fixes A/B; Streamline / DLSS headers: on sdku_1202 (7ae35a44f, not merged), key review GO WITH CHANGES (merge order: helper_ab_1201, U0b pins, then this; rr_old pin + LFS first). [x] H6's M_RR row re-run with RR open: PASS (R-693); [ ] tw_shogun2_tweaks does not compile: one-line fix edited, not run, waits for ATN's OK on the slot run (R-694); NVAPI R620 later (R-674). [x] nvcl_ NVIDIA implicit-destination CLAS memory design (350 -> 88 MiB at 1M, sizes queried, GPU time not measured). [x] snvcl_ final (GO WITH CHANGES, table confirmed). [x] nvcl_ round 2 + delta check (GO). [x] text fixes. [x] delta 3. [ ] implement after helper_ab_1201 merges (R-668). [ ] ATN: drop the apart fallback? (R-668). [ ] S3 re-recordings of day1 / night1 / sea1 in the game batch (R-644). [ ] ATN imports the S5 WPR task. [x] H5 done (563b9890a, all 4K arms PASS, start 426 MB vs 2514 MB). [x] kh5_ review NO (opening never ends) [x] h5f_ fix round ae7824cff (all arms PASS, 0 waits after the opening). [x] fh5_ final OK FOR GATES. [x] h5s_ post-opening arms + PTLAS check (d3d2c0828). [ ] GF7 / GF8 in the game batch. [x] H6 h6_ 1d4c72336 (30 arms PASS, -237 MB video). [x] kh6_ FIX FIRST (growth +2 ms: size uploads by the built run; test built growth). [x] h6f_ 4c048910a (templated growths = ref speed again). [x] h6f_ route (c) 19d32d390 (no slower growth, -238 MB). [x] sh6_ H6 READY. [ ] H5 + H6 merge after GF7 / GF8 (game batch). [ ] R-669 S2 arm gaps (PTLAS check, rebake lines, snapshot lab job). [ ] R-668 H5 follow-ups (per-BLAS mapping, Q-F4 notes). [x] rr9_ + hm1_ helper copies (0.9 GB) in the Recycle Bin (ATN OK). [x] fx23_ play dumps (5.9 GB) in the Recycle Bin. [x] ab2_ ABAB: H2 not slower (+8.7 % was batch noise). [ ] GA4 needs more alone samples (A/A 5.6 points); atn-mods at H7 after the gates.
        - [x] plan_check.py: an edited continuation line now takes its box's id from the box head above (false 'no id' twice 12-01).
        - [ ] fx10_ DONE 12-01 (R-611 / R-605): master harness has T1 + C3 (build 4B6009AD not run yet); u1o_ list as 4 lanes
          = 4.3 min at 18 % GPU busy vs 11.8 min at 7 %, bytes equal, verdict PASS. [x] fx17_ master GPU arm PASS (184 MiB a set confirmed; master :2204 include fix applied, A16AD638). [ ] harness lines merge + its build script's bridge path, bf6_ / u0 lanes,
          helper multi-set mode.
        - [ ] wg2_ G2 DONE 12-01 (R-607): bb0be092e, 19 / 21 tests on the GPU. [x] kwg2_ key MERGE WITH NITS. [x] fx18_ 6b2d7feee (runs PASS, x86 WARP crash 0 / 3). [x] kw2s_ final -> G2 MERGED 12-01. [x] rt_di + nrd_front PASS on the merged tree (5090). [ ] -NoLock for callers holding the lock (R-607). [ ] R-612 vmf_diffuse
          0.1 off = branch flip at a seam (5090 log 6 ulp; not visible, no shader uses it yet) + R-613 = the 5090's fp16 filter rounding (ours closer to exact): fixes proven. [x] vf1_ 87e7028b2 (both tests on the GPU, proofs PASS). [x] kvf1_ MERGE WITH NITS. [x] fx21_ ec7857123 (runs PASS). [x] kvf1s_ MERGE WITH NITS -> MERGED 12-01. [x] mc1v_ PASS (vmf, particle x86 + amd64, -Time exclusive ticket).
        - [ ] wg1_ G1 PARTIAL 12-01 (R-607): fd27ff0b3, 18 tests converted, 3 left on WARP (R-614 gtvbao_variants, R-615
          fg_initialization, R-616 d2_helper bar = ATN). [x] wg1b_ runs (all G = W; fg = UNORM tie, colour moves off it; d2_helper 2 bars for ATN). [x] kwg1_ MERGE WITH NITS. [x] fx22_ 6bcab6097 (fg 0.502 at 4K PASS on G + W). [x] kwg1s_ MERGE WITH NITS -> G1 MERGED 12-01 (R-615 done). [x] mc1_ merged check PASS (4 / 4). [ ] zb1_ Z1 4K batch.
        - [ ] wg4_ G4 PARTIAL 12-01 (R-607): e9ce6ee92, 13 converted (G = W), 6 left on WARP = R-617..R-622 (thrones_ssr,
          wh3 point shadows, wh auto exposure off, ue_sss_gi Bend 110 / 218, SSS penumbra writers, vanilla_exact). [x] kwg4_ MERGE WITH NITS. [x] fx19_ fixes 199f6c373 (runs PASS; SSS W11 58 % fails pre-existing). [x] kwg4s_ MERGE -> G4 MERGED 12-01. [x] mc4_ merged check PASS (4 / 4) ->
          key. [ ] gpu5_ analysis of every 5090 finding (R-614..R-622) -> fixes at the source.
        - [ ] wg3_ G3 PARTIAL 12-01 (R-607): bef3de8c3, 8 / 14 on the GPU; findings R-623 romer exposure (10-142 ulp), R-624
          AO blur clear-to-1, R-625 overlay mapping < 100 %, R-626 point_light (up to 26949 ulp); R-627 attila_builds method;
          R-628 pharaoh test no compile. [x] kwg3_ MERGE WITH NITS (R1 rome2_shaders real -Before blocks). [x] gpu5_ got R-623..R-626. [x] fx20_ 7c267b1b7 (R1 PASS G + W; R-629 Attila 44 rows). [x] kwg3s_ MERGE WITH NITS -> G3 MERGED 12-01. [x] mc3_ merged check PASS (3 / 3, two shared holders seen). [ ] R-630 gtvbao_exact real before.
        - [ ] ATN 12-01 evening: R-608 yes (done); R-609 CLOSED (rr9_: Windows' per-process counter artifact, the GPU frees it; R-632 harness reads adapter-wide = DONE hm1_: C3 = C1b +0, C2 leak still fails); R-631 every test
          at 4K, no small sizes (szc_ census; fg_initialization 4K in fx22_).
        - [ ] gpu5_ 12-01 causes R-614..R-626 (scratch\gpu5_\notes.md): groups A precise (R-617 PROVEN fix, R-626
          design), B UNORM / fp16 ties (R-615 / R-616 / R-620 / R-624), C races (R-619 the game's own, R-621 ours), D
          program order (R-614 / R-618 / R-623), E sampler weights (R-622, R-625?), F control (R-622). [ ] R-619 ATN
          (exposure 1.7x). [x] gpu5_ run2.ps1 skipped (ATN). [x] sr1_ R-617 8abbc9239 (A 0 on the 5090). [x] ksr1_ MERGE WITH NITS. [x] fx24_ NITs + R-634 994343904 (default run exits 0 on the 5090). [x] fsr1_ Sonnet MERGE WITH NITS -> MERGED sr1_1201. [x] mc5_ merged check PASS (builds, 18 / 18 csos, 5090 runs both games). [x] sr2_ R-633: WH1 SSR bit-exact on the 5090 after the select; WH2 656 -> 307 texels (R-637 left). [x] ksr2_ MERGE WITH NITS. [x] fx26_ 9a86a19b0 (csos byte-equal). [x] fsr2_ MERGE -> MERGED sr2_1201. [x] mc6_ merged check PASS (builds, csos, test, probe on the 5090). [ ] R-640 real A test part (after er1_). [ ] R-638 WH2 fog / dof same class. [x] ov1_ R-625 = the test's identity matrix puts reads on a texel edge; not ours, not visible. [ ] zb2_ applies the test fix. [ ] the rest by plan.
        - [ ] R-631 4K census done (66 tests: A 42 / B 27 / C 11): zb2_ / zb3_ / zb4_ batches running; [x] zb2_ 7b4faeb40 (7 tests at 4K, overlay_reads on the GPU; 4 fail only at 4K = R-649) [x] kzb2_ MERGE WITH NITS (R-649 = 4 test-method causes) [x] fx33_ b82806df9 (all kzb2_ items) [x] fzb2_ MERGE WITH NITS [x] 5090 run PASS -> MERGED 6e9c382e7 [x] mc10_ merged check PASS (8 tests, 7 run at 4K) [x] ATN: R-649d = 4096x2048; [x] t49_ R-649 b / c / d fixed, a partial (SMAA row + 7 PCSS rows open) [x] kt49_ MERGE WITH NITS (coord: S1 + S4 FIX FIRST) [x] ft49_ 082760138 (all items, mutants fail) [x] fft49_ MERGE WITH NITS [x] cb49_ combined PASS (D1 22 / 22, D2 8 / 8 at 0 on shipped bytes) [x] MERGED b6ed3f9d2 [x] mc13_ merged check PASS (6 tests; rome2 hierarchical CONTROL weak = R-665) [x] sh49_ 36fe19461 (all 3 causes proven, shipped bytes bit-exact) [x] ksh49_ MERGE WITH NITS [x] fsh49_ b39fe2978 (csos byte-identical) [x] fksh49_ MERGE [x] combined run PASS -> merged b6ed3f9d2; [x] zb3_ 97b3ff37a (colour charts + V35 fits at 4K, every tile checked) [x] kzb3_ FIX FIRST (a scaled bar hid our 0.16 px R.U.S.E. motion error = R-643) [x] fx29_ ae12d580e + c22804a74 (R-643 fixed at the source, 0.0079 px at 4K) [x] fzb3_ MERGE WITH NITS -> zb3_1201 MERGED [x] mc9_ merged check PASS (ruse addon64, bridge csos, tw_ruse_bridge 4K 0.16 of bar, rome2_thrones + troy_pharaoh v35 PASS; worktree removed) [x] zb1_ 9c5fb0ca5 (Z1 + d2_helper on the GPU, all pass at 4K) [x] kzb1_ FIX FIRST (runner lock MUST + 5 SHOULD) [x] fx28_ c599c349a (7 runs PASS at 4K; bounce_sh 145.9 -> 59.1 CPU-s) [x] fzb1_ MERGE WITH NITS -> zb1_1201 MERGED [x] r645_ adc3e387b (10 items coded, 3 tests compile) [ ] coord runs scratch\r645_\gpu_run.ps1 (2 add-ons + 5 tests at 4K) [ ] kr645_ key [x] R-641 confirmed: the driver folds the camera add / subtract or not (the game's shader, not ours) [x] zb4_ 746483f47 (15 tests at 4K, all pass but rt_open_sky = R-635) [x] kzb4_ MERGE WITH NITS (1 SHOULD: a dispatch over D3D12's limit) [x] fx27_ 22e27f633 (3 tests pass at 4K). [x] fzb4_ MERGE -> MERGED zb4_1201. [x] mc7_ merged check PASS (14 pass, rt_open_sky as before) [ ] R-636 Shogun 2 parts left; Z1 after G1, Z5 with
          the WARP moves; U (4 upstream tests) = ATN 12-01: not ours, leave them. gpu5_ run2: the retry was denied again by the hook; dropped (small sizes), its arms go into the 4K R-622 round and fx24_'s R-634 run. ATN 12-01: [x] gpu5_ run2 skipped for good (ATN at home: 'Yes, skip it'). d2_helper = GPU (ATN). R-619 = Experimental row, default Off (ATN) -> [x] er1_ 3f68fa2a7 (second shader when On; Off byte-identical) [x] ker1_ MERGE WITH NITS. [x] fx30_ stopped UNCOMMITTED (3f68fa2a7 = er1_'s own commit; coord mis-logged it) [x] fer1_ FIX FIRST (fx30_'s WIP covers every ker1_ item, Off csos byte-identical, no conflicts; just not committed, no GPU run) [x] fx30b_ checked fx30_'s diff (every item correct, csos 16 / 16 same; builds waited on the memory rule) [x] coord ran scratch\fx30b_\gpu_run.ps1 (2 h memory-rule wait = R-663; builds amd64 + x86 PASS, cso 0 of 16 differ, commit + push 76af0a4c1; test arms threw on a clang warning in-process) [x] rerun PASS (GPU + WARP) [x] fer1_ MERGE WITH NITS [x] MERGED 7affa4f57 [x] mc12_ merged check PASS. ATN 12-01: own scratch copies are deleted without asking once unused, after a double check each time: only that agent's own folder (no links, no reference / recording / ATN files), no plan / HANDOFF line, brief or process still uses it, Recycle Bin only. [ ] R-642 bind the game's own bytes when both AE rows are Off (after the merge). [ ] R-646 Pharaoh / Troy same race.        - [ ] gr_ round 12-01 evening (ATN: 'is there nothing else we can run?'; brief scratch\gr_\brief.md): gr1_ R-637 + R-638 WH2 shaders ([x] ca734cefa CPU side [ ] 5090 run queued), gr2_ R-635 + R-636 + R-628 tests ([x] 3 commits, compile PASS [x] kgr2_ MERGE WITH NITS after the GPU run [x] coord GPU run: open_sky + pharaoh PASS, shogun2 TestWaters FAIL 2 at 4K (ocean01 / 03) [x] fx32_ 40a54de7c (+ TestWaters probe) [x] gpu_run2 (open_sky bind check fails 'scene missing'; TestWaters 0 this run = not deterministic) [x] fx32_ f89e8a414 + gpu_run3 (open_sky PASS; TestWaters flips 2 / 7 = R-650) [x] r650_ cause = driver variant swap (R-641 class), test-method fix 6 / 6 PASS [x] fx34_ aceff6b47 (6 / 6 PASS at 4K) [x] fgr2_ MERGE WITH NITS -> gr2_1201 MERGED d439e90e6 (R-628 / R-635 / R-636 / R-650 done; NITs = R-655) [x] mc11_ merged check PASS (shogun2_shaders 2 / 2, rt_open_sky exact ALL PASSED, pharaoh amd64 + x86, 4K 5090)), gr3_ R-639 no NRD under RR ([x] 633c3ccdf, CPU test PASS [x] 4K GPU run PASS (RR: 0 NRD frames; controls right) [x] kgr3_ MERGE WITH NITS [x] fx31_ 8416890d2 [x] fgr3_ MERGE WITH NITS -> MERGED ba63ef4ad [x] mc8_ merged check PASS (setup rule fixed: no bin links, compiler exe paths) [x] rr7_ 7a9ebae25 (R-647; its worktree has a bin junction: unlink alone first) [x] krr7_ MERGE WITH NITS [x] frr7_ MERGE WITH NITS -> rr7_1201 MERGED; comment NIT -> next Ryse round). New rule (ATN, sub-agent cache = 5 min): no agent waits > ~4 min; busy GPU = hand back a ready gpu_run.ps1, one small agent runs them later. [ ] keys -> fixes -> finals -> merges.

### 12-08 noon: ATN's answers to Q1-Q61 (coord)
- ATN 12-08 ~11:45 answered all 61 (questions_1208.md): picks accepted except Q1 / 4 / 6+53 / 7 / 8 / 10-17 / 19 / 21 / 28 /
  37 / 40 / 41 / 45 (wave_1207.md section 3 'ANSWERED', plan notes via t_w851; new row R-1541 SHaRC player options).
  ATN's order: CPU plan -> extremely trimmed game batch -> plugin + Sol / Caesar texts, sent tonight; then the (new)
  Discord tables (Sol + PerfFix base, + plugin, + plugin + add-on).
- [x] R-841 timing run 12:15 VALID (D:\RenoDX_runs\r841c_1207\bench_time_20261208_121501).
- [x] Q30: D:\RenoDX_refs\g1_scene_v3 deleted (R-448 note, disk_1208_deleted.md).
- [ ] R-912 x87b_1208 brief (Opus xHigh) -> Fable critic -> Fable Medium (Q28 yes).
- [ ] R-765 tb8_1208: tonight's trimmed batch wrapper (P9 verdict, G5 core, x87 slot, (new) Discord arms).
- [ ] R-483 g27_1208: stage27 tests + traffic replay + review -> ATN's install steps (Q17).
- [ ] R-123 nvr_1208: NVIDIA reports #1 / #4 / #5 paste-ready (Q8).
- [ ] R-857 j26_1208 is O-GI6 (J26 PDF read, Q37); w8p_1208 plans the other answered questions into wave_1208.md.
- [ ] R-152 ATN: alt-tab hold time (coord pick 2 min + early release); R-576 ATN: hour for the hang window; R-817 ATN:
  Shadow Length (Q47); R-055 ATN: Aftermath --mode Global once (admin).

### 12-08 13:35: afternoon (coord)
- [x] R-023 MERGED atn-mods f9f4e49a9 (F7 5 / 5 PASS; the new case fails on the old add-on 612b0d22 as required).
- [x] R-887 / R-861 code MERGED atn-mods 11a361b51 by w8sss_1208; R-887 stays open for G3 (game-batch step, coord).
- [ ] R-861 ATN: Q56 (a) shipped as forms from L60 at 100 % with L1 on only; 58 % L60 was slower in 8 / 8 cells, so 58 %
  keeps 240. Ticks on ATN's OK.
- [x] R-765 tb8_1208 final: tonight_1208.ps1, x87 path 21 starts 123 min, fallback 16 starts 96 min; add-on 612b0d22
  pinned (D:\Dev\renodx\build\Release stays unbuilt until the batch ends).
- [ ] R-817 G1C blocked: d11_capture64 needs a -CameraPath input (owner: next tooling agent after w8har_1208).
- [ ] R-1543 new: stage_swap's $Tag hashtable folder names (owner: next tooling agent after w8har_1208).
- [ ] R-912 x87: Fable critic GO WITH 10 MUST -> designer fix round 1 running -> critic re-check -> Fable Medium code.
- [ ] R-801 / R-1537 / R-012 designs (w8des_1208) -> Sonnet High checks chk52 / chkg2 / chksnd running; sound branch
  is cut after x87_1208 merges.
- [ ] R-063 pan R pairs (d25p_job.ps1) running on a shared GPU ticket (coord_\d25p_gpu.sh).
- [ ] R-788 / R-114 / R-1539 w8hlp_1208 rebased onto hab f62c476c4, run 3 queued; merge only on judge exit 0.

### 12-08 evening (coord, ~17:45-18:35)
- ATN ~17:45: no game batch tonight; ONE extremely trimmed batch after the whole CPU plan = b11_1209.ps1 (b9p_1208:
  182 min, 218 with x1.2, <= 67 GB; blocked on the final merged build + a64_ab A1-A11); R-1542 settings confirmed;
  Sassanid legendary autosave (11 Oct) for the campaign steps; g27 gate installed by ATN, mode = enforce.
- ATN ~18:10 weekly limit 93 %; ~18:30: NO new subagents until ATN says the current ones are done, then max 6 (4-5 CPU +
  1-2 GPU); he switches account at the weekly reset. Launch queue: all_plans_1127.md R-1542 note 18:32.
- [x] X87T VALID (17:58-18:05): T-912 / T-913 / T-914 PASS (ours 2-3x faster); T-915 FAIL as written (floor 2.44 ns set
  by the fpatan pair; ours 1.1 ns faster) -> [ ] ATN rules (a) drop R-915's 3 sites or (b) fast-pair floor.
- [x] x87 C-1 MUST closed (C-1b: M9 / M10 FIRED); c3f prepared; [ ] lane P: sfi c4 bc8460bd9 / c5, x87i c3f, then c6 sqrt
  (design GO), c7 sound (design GO after re-check, 5 SHOULDs for the brief).
- [x] Study designs + Fable critics: R-1547 (critic running), R-1548 / R-1549 / R-1550 / R-1555 fix round 1 done (R-1550
  re-check GO after a coord one-line fix; three re-checks running), R-1552 allocator (critic running, Sonnet check FAIL 7
  bar issues), R-1554 critic GO WITH 5 MUST; joint slot order PROVISIONAL until c1547k.
- [x] R-1590 GPU-driven draws design READY (~380 h; soldier lists main -5..-8 ms/f); ATN: vegetation in game first, ask
  Caesar for his part-cull rule in the after-batch message, stage 3 yes. [ ] Fable critic on ATN's go.
- [x] R-801 R4r2 INVALID -> r801d: Reflection Reuse / Own act only at roughness 0.733-0.75 with the default lobe (3da5b3c78
  by design); squared lobe reaches them. [ ] R4r3. [x] R-045 UNJUDGED (V-b lifetime 1, clocks); [ ] settle re-run after
  d2rc4 merge, alone.
- [x] GPU queue w9gq_1208 ended 17:57: lanes byte-identical to sequential (392 / 392), GPU-busy bar FAIL 7 % (expected).
- [ ] foreign_sites.tsv: 5 PerfFix 7.7.1 sound rows (coord_\fs_sndk_m2.py) + x87 rows' low side 7-10 B late, after c1547k.
- [x] 19:00 lane x87_1208 FREE at ebb581a18 (pushed, not merged): c4 bc8460bd9 R-1545, c5 cb4a8e518 R-1544 (sfi), c3f
  fc4052c13 (reviews' fix list, mutants 6 / 6 killed), ebb581a18 R-915 removal on ATN's ruling; gates 0 failures; newest
  lane DLL 888e5592. [ ] R-912 / R-913 / R-914 in-game rider in b11, then merge. [x] R-915 closed (removed).
- [x] Re-checks: R-012 sound GO, R-1549 GO, R-1550 GO + R-1555 GO (one-line coord fixes), R-1548 2 MUST (kernel trace
  would fault; whole-row refusal) -> new row R-1596 per-site refusal; R-1547 critic GO WITH 6 MUST + the joint slot
  ruling (FORMS append-only in landing order); R-1552 critic GO WITH 4 MUST. [ ] fix rounds + Fable Medium code on ATN's go.
- [ ] Next launches wait for ATN's go (launch queue: all_plans_1127.md R-1542 note 18:32); no agent running at 19:00.
- [x] 19:05 ATN's new agent rule: this account does only Opus / Sonnet work (CPU plan first, GPU too); every Fable step
  waits for his account switch; max 2 Opus subagents at once, Sonnet extra only when needed; he says when the cap goes.
- [ ] 19:05 running: f1547_1208 (R-1547 fix round 1) + f1554_1208 (R-1554 fix round 1), Opus High. Next Opus slots:
  tool9_1208, b9p b11 touch-up, R4r3 (GPU), R-1552 fix round, R-1548 round 2 + R-1596, R-1595, merges, R-876, R-045.
- [x] 19:03 w9har_1208's leftover wait loop stopped (its verdict file never prints RESULT); stray 4.6 GB REPL output deleted.
- [x] 19:13 R-1554 FIX1 READY 5 / 5 MUST (f1554_1208, 7 min; d_r1554_1208.md 29539583). [ ] ATN: X-3 AVX2 or SSE2 on CPUs
  that split 256-bit ops (c10 waits), X-4 show SpriteRowsAvx2 or keep it hidden, S2 optional fps start -> [x] ATN ~19:20:
  AVX2 everywhere + key SHOWN (off = SSE2), fps pair yes (design 160e0590; b9p adds nbnw3s + nbnw3savx0). [ ] re-check after
  the account switch. [ ] 19:15 tool9_1208 running (a64_ab A1-A11 + SoundGuard / SpriteRowsAvx2 keys + avx0 arm).
- [x] 19:25 R-1547 FIX1 READY 6 / 6 MUST (f1547_1208, 22 min; d_c1547_1208.md 1ff09edf, RUN_ALL PASS, Sonnet's 8 issues
  fixed). [ ] re-check after the account switch. [x] 19:28 R-1548 FIX2 READY 2 / 2 MUST (e986b671; P3 waits for R-1596,
  P4 goes ahead). [ ] re-check after the switch. [ ] 19:30 running: tool9_1208 + r1596_1208 (R-1596 design, Opus xHigh).
- [x] 19:40 ATN: we MAY change Caesar's PerfFix code (in our plugin) and send him everything in a zip (memory fixed).
  New rows: [ ] R-1597 his floor / ceil blocks -> our AVX-512 form, [ ] R-1598 his 340 x87 chop blocks -> our SSE form
  (one design, Opus xHigh), [ ] R-1599 faster-form study (AVX-512 / AVX2 forms + one add-on key per instruction set),
  [ ] R-1600 the two loader-left render-list sorts (radix; Sol's code untouched). R-026's Caesar text changes after.
- [x] 19:40 TOOL9 READY 13 / 13 (a64_ab.ps1 dd98242a; dry runs only, old kinds byte-equal). [ ] b9p b11 touch-up running
  (J4 / SG1 / SG2 per d_sound 7, R-1554 pairs, campaign click + End Turn fallbacks) -> [x] 19:5x B11 TOUCH1 READY (205 /
  246 min, <= 77 GB, dry runs exit 0). [ ] A12 for tool9 (menu picture, -CampClick / -EndTurnClick; CAMPW blocked till
  then). [ ] -TipOffKeys list when the final build is known. Running: r1596_1208 + pfx_1208 (R-1597 / R-1598 design).
- [x] 19:57 R1596 READY (d_r1596_1208.md 98eda960): refusal by generated group (72 groups), the row stays in while one
  group is in; R-1548 P3 unblocked; lands as c8b; code Fable Medium 110 / 220; 3 ATN questions answered by coord picks
  (yes / before R-1548 / yes; ATN may overrule). [ ] critic after the account switch. [x] 20:0x TOOL9 A12 READY
  (1783a8b8; b11 dry run: campaign steps wait only on the final build). [ ] f1552_1208 (R-1552 fix round) + pfx running.
- [x] 20:10 ATN: 2 more subagents -> cap 4 Opus (no Fable yet). [ ] running: pfx_1208 (R-1597 / R-1598), f1552_1208
  (R-1552 fix round), r1599_1208 (R-1599 faster-form study), rk_1208 R4r3 (R-801 GPU test) -> [x] 20:11 R4R3 PASS (Squared
  Lobe: Reuse / Own reach roughness 0.3-0.75, P14 closer to the reference; default lobe only 0.733-0.75 -> ATN's look
  block R-840). [ ] r1600_1208 (R-1600 loader sorts study) running. [x] 20:2x R-1552 FIX1 READY 4 / 4 MUST (2e6fd866;
  re-check after the switch; ATN Q-A3 pool key shown or ini-only). [ ] alloc_1208 resumed for R-1595 v2 design.
- [x] 20:31 STOPPED for ATN's PC restart (the weekly limit had stopped them ~20:24): resume with SendMessage after the
  restart, cap 4 Opus, no Fable until the account switch: pfx_1208 a244d7a67a48cbe60 (R-1597 / R-1598, mid-census, scratch
  only), r1599_1208 a81bc20be0fbf39fa (R-1599, early scratch only), r1600_1208 ab3e092d0119ad7b9 (R-1600, nothing on disk),
  alloc_1208 ad735e3664d525d73 (R-1595 v2, nothing on disk). [x] ATN Q-A3: soldier pool key shown or ini-only (pick: shown) -> 12-09 ANSWERED: shown on the CPU page.
- [x] 12-09 01:0x ATN: "Soldier pool and basically everything that we add, should be visible in the CPU page of our
  addon." Q-A3 answered (d_r1552 8, sha b4dc577a); rule for every CPU key = R-1601 (CPU page audit; SpriteShadowBuild
  is the known hidden feature key; test arms stay ini-only, coord's reading). Auto compact 450k: User variable set to 45;
  [x] ATN ran the settings.json line (45, checked 01:07).
- [ ] 12-09 01:05 RESUMED (cap 4 Opus, no Fable): pfx_1208 a244d7a67a48cbe60 (R-1597 / R-1598), r1599_1208
  a81bc20be0fbf39fa (R-1599), r1600_1208 ab3e092d0119ad7b9 (R-1600), alloc_1208 ad735e3664d525d73 (R-1595 v2); each told
  the CPU-page rule.
- [x] 12-09 01:10 ATN: "You can run 4 more subagents now" -> cap 8 Opus (no Fable until the switch). [ ] 01:15 running
  (Opus High, from the launch queue): r876_1209 (R-876 tooling fix + 6 traces), mrg_1209 (merge census, d2rc4 merge,
  then R-045 settle alone), r1601_1209 (CPU page audit + SpriteShadowBuild setting, own branch), s1_1209 (R-1544 /
  R-1545 S-1 offline screen). Ids: coord_\agent_ids_1208.txt.
- [x] 01:13 PFX READY (pfx_1208, R-1597 / R-1598; d_pfx_1208.md 60e69904): AVX-512 form over his 2325 floor / ceil
  blocks (step -0.13 ms/f), SSE chop form over 328 chop blocks (workers -1.0..-1.4 ms/f), 0 slots, gate on his 7.7.1
  text, CPU-page rows 'Faster Engine Fix Conversions (restart)' + 'AVX-512 Game Code (restart)', code c16 Fable Medium
  after the switch. [x] pfx_1208s Sonnet High check: GO WITH 2 MUST (01:26). [ ] Fable critic after the switch. [x] ATN Q-P1..Q-P6 (01:20: 'Your picks for all 6 questions'):
  game's own blocks without PerfFix (pick later), two rows or one (two), census on the smoke start (yes), +1 key-off pair
  start (yes), 185 round-to-float blocks to R-1599 (yes), Caesar zip after the verdict (after).
- [x] 01:17 R1599 READY (r1599_1208; d_r1599_1208.md 5c3e979e): first set R-1554 AVX2 / R-1597 A1 / R-1598 K / R-1555
  AVX2; measure first M-1 sprite AVX-512VL, M-2 FMA maths kernels (cells written, Fable Medium prep builds the wrappers);
  17 no-go (every zmm form, F16C, BMI); keys GameCodeAvx2 (replaces SpriteRowsAvx2) + GameCodeAvx512, one cpu_isa.hpp
  reader in c10. [x] r1599_1208s Sonnet High check: GO WITH 0 MUST (11 SHOULD). [ ] Fable xHigh critic after the switch. [x] ATN Q-F1..Q-F4 (01:22 'All sounds good'; 256-bit AVX-512 runs on his 7950X3D; hidden only where unusable):
  fold SpriteRowsAvx2 into one AVX2 switch (pick yes), 256-bit AVX-512 forms only (yes), no SSE4.1 switch (no switch),
  hide switches on CPUs without the set (hide). [ ] d_pfx section 14 gets ATN's answers after pfx_1208s (coord).
  ATN asked if PFX needs a Fable critic: coord yes, after the switch.
- [x] 01:19 R-1595 V2 READY, small gain (alloc_1208; d_r1595_1208.md 3907fbcf): vegetation pool <= 0.19 ms/f gross,
  0.06-0.15 net (the ~0.6 was the whole shared pool); both censuses clean; the 4000 pool (0x31aa610, 0.79 ms/f, E
  0.52-0.62, no dispatch) = v3 candidate; option A entry hook 0 FORMS; own CPU-page key; code Fable Medium 95 / 190.
  [x] alloc_1208v2s Sonnet High check: GO WITH 3 MUST (ctor / dtor ranges, ELEM scan shape, VD-1 split); [ ] FIX1 after v3 (alloc_1208). [ ] Fable critic after the switch. [x] ATN Q-B1..Q-B3 (01:32 'Your picks sound great'): option A (pick A),
  v3 for the 4000 pool next (yes), default on once T-1595 shows a gain (yes).
- [x] 01:21 R-876 tooling fixed, NOT RUN (r876_1209; s1's bench held the PC): job 8 now on harness 7cd89216 (helper's
  rev, include handler) + the helper's shader tree; dry run exit 0. [ ] coord's waiter (bg brdbu9nrw) starts job 8 when
  the PC is quiet; judge verdict.txt on bars.md.
- [x] 01:22 R-1600 READY (r1600_1208; d_r1600_1208.md 443c08f3): Sol's soldier sort is already a stable radix (the
  -3..-5 ms/f premise was wrong); soldiers 6.9 of 7.8 ms/f G0 have no route without his code -> Sol note; rigid parts R5
  (4 call windows -> our stable sort, 0 FORMS, -0.25..-0.36 ms/f maxed) + R5b PerfFix's 3 lists (-0.3..-0.45); CPU row
  'Faster Object List Sort (restart)'; code c17 after c16. [x] r1600_1208s Sonnet High check: GO WITH 1 MUST (held range vs R-1596's generator). [ ] Fable critic
  after the switch. [x] ATN Q-S1..Q-S3 (01:30, picks; Sol text rewritten clear, Claude's voice): Sol note now (pick yes; text in r1600_1208\handback.md, pasted to ATN), R5 after
  c16 (yes), R5b in the same switch + commit (yes).
- [ ] 01:34 R-1602 NEW (the 4000 pool v3, ATN Q-B2): alloc_1208 resumed for its design (Opus xHigh, 45 / 90 min,
  designs\d_r1602_1209.md). [ ] d_r1595 + d_pfx section answers after their Sonnet checks (coord).
- [x] 01:27 R-1597 / R-1598 PFX FIX1 (pfx_1208 resumed; READY 01:50, 65346cde): MUST C-2 chop proof also scans pointers taken before
  the block (6 of 330 overlap; 326 or fewer), MUST C-1 17 his contact blocks not 18, 11 SHOULD (G-P bars to d_c1550
  8.3, R-1596 rows_refused vs the PFX row, chop pad bench, one AVX-512 check), 7 NIT; ATN's Q-P answers into section 14.
- [x] 01:30 ATN (on Max): after the running agents finish, max 2 subagents (Opus / Fable / Sonnet) + 1 Sonnet; Fable OK
  again; GPU-lock jobs freely; Ultra in the morning = no cap. Sol note rewritten: r1600_1208\sol_msg_1209_claude.txt.
- [x] 01:3x R-1601 DONE (r1601_1209 0bcb06edb, pushed own branch): CPU row 'Skip Sprite Shadow Builds (Experimental,
  restart)', default off; builds 64 + 32, F7 8 / 8. [x] mrg_1209 merged it (c546ec223; 64 + 32 builds, F7 8 / 8). [ ] NodeClears + ListWarm rows (plugin keys,
  next plugin round). [x] ATN Q-H1 (01:48): Battle Hand-over appears once we test it (nothing ships before we're done). [ ] look check before default on (R-840).
- [x] 01:3x R-1544 / R-1545 S-1 PASS (s1_1209): SR ours 2.96 vs game 5.62 ns (47 %), CC 1.77 vs 5.27 ns (66 %); cleared
  for b11. [x] quiet confirmation run 01:34-01:41 VALID: SR 47 %, CC 66 % again. [x] R-876 job 8 ran 01:28-01:34
  (bg brdbu9nrw): BAR FAIL x2 (below). [ ] R-1599 FIX1 queued for a free slot (0 MUST, 11 SHOULD + ATN's Q-F answers).
- [x] 01:34 R-876 BAR FAIL x2 (valid run, noise 0.10): NRD sun +1.273 ms whole frame (bar <= +0.3), NRD grass +3.913 ms
  (bar <= +0.3); bar unchanged. [ ] ATN told with numbers. [ ] Opus diagnosis of NRD's cost queued under the cap.
- [x] 01:33 R-1602 READY (alloc_1208 v3; d_r1602_1209.md c7bb5fa0): 4000 pool, rigid + decal, E 0.52-0.62 ms/f, entry
  hook 0x33937a0, 0 FORMS, order v1 -> v3 -> v2, code Fable Medium 120 / 240. [x] r1602s_1209 Sonnet check: GO WITH 3 MUST (same 3 holes as v2); [ ] fix with v2's FIX1 (alloc_1208, queued). [ ] Fable critic queued.
  [x] ATN Q-C1..Q-C3 (01:50 'Picks OK'): decal list too (pick yes), order v1, v3, v2 (yes), bars on W3R + an LR2 pair recorded (yes).
- [x] 01:37 Sol note corrected after r1600_1208s (the byte-repeat claim is unmeasured for soldier keys; guess now 20-50 %):
  r1600_1208\sol_msg_1209_claude.txt 1,602 chars (v1 kept). [x] ATN sent the corrected Sol note (01:48). Queue under the cap
  (2 any + 1 Sonnet): R-1599 FIX1, R-1595 v2 FIX1, R-1600 FIX1, NRD cost diagnosis (R-876), Fable critics.
- [x] 01:50 mrg_1209 DONE: merged d2rc3 + d2rc4 (R-852) + r1601 (R-1601) to atn-mods (tip c546ec223), gates pass; census
  in mrg_1209\census.md (b11-held, gate-held, ATN-held lists). R-045 settle UNJUDGED: GPU HELD AT BASE 2010 MHz (P0,
  perf-decrease API triggered; still at 01:47 idle, ~60 W; likely a leftover Nsight lock-to-base from R-876's traces).
  [x] ATN ran nvidia-smi -rgc / -rmc 01:54: NOT cleared (still P0 2010 idle; no Nsight / test process holds it). [x] ATN re-applied his Afterburner profile ~02:02: still 2010. [ ] ATN restarts the PC once gpudk_1209 + pfxk_1209 finish (no new agents meanwhile); after it: check idle clocks, then R-045 settle2 (R-876 needs no re-run: GPU Trace locks to base anyway, its A/A shows the overlap didn't matter), then the queue; ATN sends one message after the restart so coord resumes overnight. [ ] then R-045 settle2 + R-876 strict re-run (alone).
  [ ] g1_d2_job.ps1 re-pin to the merged replay exe (coord).
- [x] 01:50 PFX FIX1 READY (d_pfx_1208.md 65346cde): the real frame scan proves K on 155 of his chop blocks (not ~326);
  new K-S form for 184 more (bench-gated); c16 170 / 340. [ ] 01:55 Fable xHigh critics running under ATN's Max cap:
  gpudk_1209 (R-1590 GPU-driven draws) + pfxk_1209 (PFX); r1602s_1209 Sonnet check in the +1 slot.
- [x] 02:10 R-1590 GPUD CRITIC GO WITH 8 MUST (gpudk_1209; d_gpud_1208_critic.md 8faea7a4): GO for stage 0 + stage 1
  (grass + tree billboards); 27 game shaders read an instance id by SV_InstanceID (stage 3 / 1b / 3D trees break as
  written), compacted counts not on the CPU (object motion / RT capture need them), anim fill needs the soldier list;
  stage 3 E restated -2.5..-8; stage 0 split (0a census can ride b11). [ ] GPUD FIX1 + 0a census queued. [x] ATN 02:15: stage 3 order yes, stage 2 HOLD yes, PT default On if good without PT; upscalers: stage 3 must keep motion-vector / RT / anim counts (FIX1) and pass DLSS / RR tests before landing; effort 416-666 h.
- [x] 02:16 PFX CRITIC GO WITH 4 MUST (pfxk_1209; d_pfx_1208_critic.md d26be37e): no MUST changes a byte of A1 / K / K-S;
  15 chop rows keep his form (K 144, K-S 180, his 16); T-P2 / G-P bar fixes; one pins hash domain; R-1598's -1.0..-1.4
  ms/f headline waits for bench D-KS1. [ ] PFX FIX2 (Opus) queued. [ ] ATN Q-P7 (morning): show the 2 rows inactive
  without PerfFix 7.7.1 (pick: not in v1).
- [x] 02:20 Both Fable critics done; no agent or job running; ATN restarts the PC now (GPU held at base) and sends one
  message after it. RESUME LIST after the restart (cap: 2 any model + 1 Sonnet until ATN says Ultra): 1 idle-clock check,
  then R-045 settle2 alone (mrg_1209\r045_settle_job.ps1 -Results D:\RenoDX_runs\rk_1208\r045_settle2); 2 PFX FIX2
  (resume pfx_1208 a244d7a67a48cbe60); 3 GPUD FIX1 (new Opus xHigh); 4 R-1599 FIX1 (resume a81bc20be0fbf39fa); 5
  R-1595 v2 FIX1 + R-1602 fix (resume alloc ad735e3664d525d73); 6 R-1600 FIX1 (resume ab3e092d0119ad7b9); 7 NRD cost
  diagnosis (R-876); 8 Fable re-checks / critics: R-1547, R-1548, R-1554, R-1552, R-1596, R-1599, R-1595, R-1600,
  R-1602; then c6 sqrt / c7 sound / Fable Medium preps; 9 g1_d2_job.ps1 re-pin; 10 GPUD stage 0a census (rides b11).
- [x] 02:30 ATN restarted the PC (boot 02:18) and went to bed; idle clocks normal again (P8 1162 MHz, 24 W).
  [x] ATN Q-P7: without PerfFix 7.7.1 the 2 PerfFix CPU rows show inactive with a short 'Needs PerfFix 7.7.1.'
  tooltip (not hidden) -> PFX FIX2. [x] R-045 DONE: settle2 JUDGED, V-a2 holds 8 / 8, A/A floor ssr.build 2.48 %,
  ssr.resolve 1.44 %. [x] g1_d2_job.ps1 re-pinned to 5FEA9410 (R-852), dry run 6 / 6. [ ] R-852 G1 chain selftest +
  h0 running, then aa / cal / ssr alone (coord). [ ] Running: R-1597 PFX FIX2 (pfx_1208, Opus) + R-1590 GPUD FIX1
  (gpudf_1209, Opus xHigh). Queue: R-1599 FIX1, R-1595 v2 + R-1602 fix, R-1600 FIX1, R-876 NRD diagnosis, Fable
  critics (cap 2 any + 1 Sonnet).
- [x] 03:30 PFX FIX2 READY (d_pfx_1208.md e9bbadfc; Q-P7 written in: rows greyed + 'Needs PerfFix 7.7.1.').
  [ ] PFX Fable Medium code after R-1599 FIX1 agrees on SupportedIsa / cpu_isa.hpp (R-1599 FIX1 running).
  [x] R-876 NRD diagnosed (testbin\scratch\nrdd_1209\report.md): grass +3.9 ms = our NearestBlocker re-trace,
  not NRD; sun = REBLUR AO 0.92 ms + SIGMA ~+0.14. [ ] R-876 NRD fix round (Opus High) queued. [ ] ATN Q-N1: sun
  bar = SIGMA only, AO its own row (pick yes). [x] R-852 G1 on 5FEA9410: selftest PASS, h0 holds (re-capture items
  as known), CAL-AO FIRED (ratio 1.924, floor 0.55 %), cal's --case quoting fixed. [ ] ATN Q-G1: R-045's V-a2
  re-key + a timestamp-resolution term for G1 aa / ssr / settle (pick yes); aa / ssr UNJUDGED on validity only.
- [x] 04:30 FIX rounds READY: R-1599 (943562bd after sync), R-1600 (3e7b1888, held range via GPUD M8 masks, MIT
  1.3.28 credit), R-1595 v2 (417cd1d2) + R-1602 v3 (267c6a1d); PFX synced with R-1599 (52ca8966: is_enabled avx512f
  term, tooltip order, I-P7 / M-P23). R-1590 GPUD FIX1 (ab131d7d, form C: CPU decides, GPU builds, counts exact).
  [ ] Running: GPUD FIX2 (Sonnet check: 2 MUST live takeover arm + T-UPS control), Fable re-check R-1554 + R-1599
  (rk1554_1209), Sonnet re-check R-1595 / R-1602 (allocs2_1209). [ ] Queue: R-876 NRD fix round; Fable critics
  R-1547, R-1548, R-1552, R-1596 (+ R-1600's 7.4 sentence), R-1595, R-1600, R-1602, GPUD form C; PFX Fable Medium
  code after c10. [ ] ATN morning: Q-N1 (NRD sun bar = SIGMA only), Q-G1 (V-a2 re-key for G1 aa / ssr), QA (form C
  default), QB (failing frame resets DLSS / FG history).
- [x] 06:40 ATN answers, all coord picks: Q-N1 R-876 sun bar = SIGMA only, AO denoiser its own row + 0.3 ms budget;
  Q-G1 G1 aa / ssr / settle get R-045's V-a2 re-key + a timestamp-resolution term (new verdict file before runs);
  QA form C default (GPU culling = later per-class option); QB a failing frame resets DLSS / FG history.
- [x] 06:35 ATN on Ultra: NO agent cap; finish the CPU plan first, then the GPU plan. Wave 1 running: Fable critics
  R-1595 + R-1602, R-1600 + R-1596; re-checks R-1547, R-1552, R-1548, R-1590 form C, R-1554 / R-1599 / PFX closure;
  c6 sqrt code (sqrt_1209); R-852 G1 verdict v2 + reruns; R-876 NRD fix; planners cpuq_1209 / gpuq_1209 (launch
  queues). [x] R-1599 / R-1554 / PFX FIX2 READY (6c69739d / 43f31055 / 28aa5c1d). [x] R-1590 GPUD FIX2 (51122093).
  [ ] wave 2 from the planners' queues.
- [x] 07:15 fk7_1209 ISA closure re-check CLOSED (d_r1554_r1599_recheck2.md): R-1554 / R-1599 / PFX 4 / 4 MUST closed,
  no bar loosened; c10 prep, B-1 and B-FMA prep may start. [ ] coord: c10 brief + R2-S2 / S3 / S4 / S8, c12b brief
  creates cpu_isa.hpp under X-2 (R2-S1), c16c brief + R2-S7 composed row rule. [ ] r1599 author: R2-S5 / S6 into
  T-F2 / MF before B-FMA's data.
- [x] 07:25 ATN: re-checks of fix rounds now Opus xHigh + Sonnet High (running Fable ones finish); Fable = first
  engine-code critics + engine code. 07:55 usage limit hit. [x] fk5 R-1548 GO WITH 5 MUST (fix f1548_1209 running).
  [x] fk3 R-1547 GO WITH 3 MUST + X1. [x] planners cpuq_1209 / gpuq_1209 queues. CPU wave 2 running (rv2, rv2s,
  tool10, addq, utl2, stg, r1554p, f1548). [ ] coord: R-1547 fix round (Opus High). [ ] coord: GPU wave 2 from
  gpuq_1209 section 9. [ ] coord: plan rows for gpuq section 7 gaps. [ ] coord: tell r1554p when x87bench is free.
  [ ] ATN: cpuq Q1-Q10 + gpuq Q1-Q6.
- [x] 08:50 ATN (Ultra, no limit): picks OK: pools into b11 with key pairs, lane P split in two worktrees, GPU game
  steps ride b11 + ONE trimmed GPU batch after; b11 IS the batch -> trim it extremely; keep the GPU lock busy.
  Still his: Steam unattended (Q8), hang window 11:00, cpuq Q4-Q7 / Q9 / Q10, gpuq Q3-Q6, G1 warm-up lifetimes.
- [x] 09:15 in: G1 v2 (aa / ssr UNJUDGED, end-position warm-up effect), fk1 v2 / v3 2 MUST, fk2 R-1600 5 MUST + R-1596
  1 MUST, rv2s 1 MUST (-> c8), addq blocked -> keys ParallelNodeClears / ListWarm in c8, w9fix ruling = merge off.
  37 new plan rows R-1603..R-1639 (gpuq section 7 gaps). Running: fix rounds R-1547 / R-1548 / R-1552 + v2 / v3
  (alloc) / R-1600 (r1600) / R-1596; GPU wave 2 (14 agents: gp14, gu2, g117, d1558, g1537, g930, gref, g851, gop,
  g1557, gq1, gq2, grefl, g891); habm, addq, clsk; CPU rv2, tool10, utl2, stg, r1554p, c6, nrdfix, gpudk2.
  [ ] coord: ts_1204 -> atn-mods has a conflict (test files), merge by hand later. [ ] ATN: stale worktree
  .claude\worktrees\h1m_ holds local helper_ab_1201 (clean, since 12-06): remove it?
- [x] 07:00 (REAL clock; the HANDOFF / plan stamps 07:15 .. 09:25 above ran ahead, all were before 06:58). ATN ~06:55:
  no agent pauses > ~4 min (cold cache): agents hand back ready scripts, the coord runs them; before b11 every agent
  finishes first. ATN ~06:58: removed the stale h1m_ worktree (junctions first). In: R-1548 FIX3 (re-check pair
  running), GPUD re-check 5 MUST (FIX3 running), R-1557 camera spin cause + d11 fix (frame-pair pins need re-takes),
  R-478 script started by coord (shared). [ ] coord: apply d_c1549 sentences (f1548 :405-406 + f1547 X1) in one pass.
- [x] 07:10 GPU chain: coord_\gpu_chain_1209.ps1 runs coord_\gpu_queue_1209.txt (append-only, one .ps1 per line,
  'STOP' ends it; log gpu_chain_1209.log) in the background: R-886 traces (running, waits the lock), gq1 A2 + A3.
  R-478 run_r478.ps1 runs beside it (shared). Quiet CPU benches: coord_\quiet_bench_1209.txt (R-1554 B-1 first) for
  the first quiet window. In: R-1547 FIX2 (re-check pair running), R-1548 Sonnet CLOSED (Opus running), R-1554 prep
  READY. [ ] coord: run quiet_bench_1209.txt in a quiet window before c10.
- [x] 07:30 hab merges pushed (5391278be: R-752 closed, w1_thc, w9fix off); local hab fast-forwarded. clsk_1209:
  11 stale rows closed (R-681 / 682 / 103 / 704 / 691 / 065 / 030 / 841 / 849 / 769 / 757), R-664 / 406 / 032 moved to
  12.12, notes on R-1022 / 680 / 830 / 012 / 157 / 068. R-1596 FIX1 (re-check pair running); d_c1549 / d_c1550 /
  d_r1599 synced (dsync).
- [x] 07:50 tool10 READY (b11 131f0fb7 / a64_ab bbeab46b; default ~288 min, ~106 GB) -> trim11_1209 running (extreme
  trim + pools default on + GPU game steps; rest into b12_gpu_1209.ps1). R-1543 closed. Review group 2 done (Opus +
  Sonnet: 1 MUST, items in coord_\c8_items_1209.md). R-1547 Sonnet re-check CLOSED (Opus running). R-930 code pushed
  (g930_1209 8e6a267c2), rt_d3d12.hpp hunks wait nrdfix. [ ] coord: R-930 hunks + 9 traces after nrdfix merges.

- 12-09 07:30 (real clock) coord: R-1600 FIX2 7142da00 Sonnet re-check CLOSED (7 SHOULD -> c17 briefs, coord_\brief_carries_1209.md), Opus pending; R-1596 Sonnet CLOSED, Opus pending; R-1548 Opus re-check GO WITH 1 MUST -> fix 4 running, then Fable re-check (ATN 07:25 rule); GPUD FIX3 b0d5ef67 -> Opus + Sonnet re-checks running, 0a b11 start sent to trim11; utl2: R-1592 / R-1593 done 12-01, re-scoped to F1 / F2 (E -0.075..-0.10 ms/f), Fable critic + Sonnet check running; g1537 grc5 READY, job started; gu2: R-824 + R-796 pushed on w9u2_1208, r825_u2 started, m6_u2 on the GPU chain, K / TS / Q-U2 = ATN question; R-478 job stopped on the 55 GB memory guard at reflect_nrd -> run_r478b on the chain.

- 12-09 07:45 (real clock) coord: R-1596 design CLOSED by both re-checks (c8b items in brief_carries); pools v1 / v2 / v3 fixed (ba59f07a / 1258d3b2 / 8f7a8af0, keys SoldierPool / VegetationPool / SceneryPool) -> Opus + Sonnet re-checks; R-1547 Opus re-check 2 MUST -> fix 3 then Fable; GPUD Sonnet re-check 2 MUST (0a log line, T-UPS loosened: not signed off), Opus pending; utl2 Sonnet M1 rejected (W3 kinds are Attila); R-1558 design READY -> Sonnet check; g117 job running; P14 gates + probe bundle + NS-P14 on the GPU chain; R-958 closed; R-953 D3D11 RR = ATN question.

- 12-09 07:58 (real clock) coord: R-1548 FIX4 82eedc83 -> Fable re-check fk1548r4; d_c1549 dsync2 3c18c595 (label-order I-5 (e) + shared known-wrong start); d_c1547 :806 sentence sent to f1547 fix 3; pools Sonnet re-check CLOSED x3 (Opus pending); stg b11 stage script READY (trial merge clean, gates PASS; RigidPool -> SceneryPool sent to trim11); R-1574 DONE; R-1559 RTXPT = ATN question; R-1572 / R-1575 jobs queued by gref.

- 12-09 08:10 (real clock) coord: c6 sqrt DONE (sqrt_1209 6357158fc pushed, gate 0 / 0, 22 / 22 mutants, T-3 PASS; S-SQ timing on the quiet list) -> Opus + Sonnet code reviews; c7 sound (Fable Medium) running on sqrt_1209; R-1601 add-on rows DONE (addon_cpu_1209 50ea74ee3; F7 on the GPU chain); R-1600 Opus 2 MUST -> fix 3 then Fable; R-1547 FIX3 1a499514 -> Fable re-check; utils Fable critic 3 MUST -> fix 1 + S0 script; R-1558 Sonnet 3 MUST -> fix 1.

- 12-09 08:15 (real clock) coord: b11 trimmed (trim11): default 308.7 min / 109.3 GB with pools + 0a on (like for like the trim saves 41 min / 23 GB); cs1 pair / Discord d / CTB2 / LR2 rec off behind switches; b12_gpu_1209.ps1 written (86 min, all blocked); [ ] ATN Q3: R-1548 / R-1549 parts without the cs1 pair (coord pick: pair on, +18 min); [ ] gpud_census.py + pool_lock_rows.py owed before b11.

- 12-09 08:25 (real clock) coord: c6 Sonnet code review GO 0 MUST (B-2 list ratified: rule written before data; S2 / S5 sent to c7; other SHOULDs = c6 follow-up after c7); R-851 S3-d pushed (vmf3s_1207 a8e05a46c, WARP bars PASS), Attila half waits w1_cut, GPU smoke on the chain.

- 12-09 08:30 (real clock) coord: pools Opus re-check: 1 shared MUST (test fake returns to r14) + v2 deciding bar loosened vs ATN's Q-B3 (kept T-1595 live; [ ] ATN Q: judge v2 on SUM = T-1595 + lock rows? pick SUM) -> fix round fpool, then Fable; lane-A rows = 4 commits; pool_lock_rows.py = one contract, tool step before b11.

- 12-09 08:35 (real clock) coord: GPUD Opus re-check = same 2 MUST as Sonnet -> fix round 4 (FIX2's T-UPS bar stays live); [ ] ATN QC (T-UPS bar form, pick (b) 4 off + 4 on, every on > every off) + QD (drop DLAA / SR+FG modes, pick yes); then Fable.

- 12-09 08:40 (real clock) coord: R-1600 FIX3 3fd9d74a (both MUSTs + all SHOULDs, c17a split 70 + 160, clean-room folder c17a_brief) -> Fable re-check fk1600r3.

- 12-09 08:45 (real clock) coord: utils F1 / F2 FIX1 f34a37ba -> Opus + Sonnet re-checks; S0 table job (~54 min CPU) started.

- 12-09 08:50 (real clock) coord: R-891 4K step Q judged (scorer PASS 34 / 34, iq-atn PASS, SHaRC PASS but weak bar); [ ] ATN: iq-raw FAIL 0.576 (better than the 0.672-0.742 bar; pick: FAIL stands, one-sided bar later); steps B / R / P still in the running job (coord waiter).

- 12-09 07:50 (TRUE clock: the 08:15-08:50 stamps above were 07:25-07:44) coord: R-1548 design FINAL (Fable RK4 CLOSED 0 MUST; c9a / c9b items in brief_carries; analyzer = new row R-1640; c9a waits lane P1 after c8 + c8b); c6 Opus review GO 0 MUST (S-1 / S-2 -> c6 follow-up after c7, c7 told); utils Sonnet re-check 3 MUST (Opus pending -> fix 2 -> Fable); R-1572 E6 runs all INVALID by the pre-written ALL PASSED rule (same 5 env misses as pdi4c_; DI / bits 0.9998-1.0002, DROP 0) -> [ ] ATN question.

- 12-09 08:00 (true clock) coord: R-1537 grass census ran (10 plays clean): pinned reader INVALID on V12 only (flag echo is in the play log, not the helper log; echo present in all 10); labelled copy reads LOOK RISK (G1 + G2 CHANGED) -> look to ATN at R-840. R-1558 FIX1 d905a0ea (+ new finding: M must count every candidate; today's Own ReSTIR = new row R-1641) -> Opus + Sonnet re-checks. Pools v1 / v2 / v3 FIX READY (22b730ae / 7dab0e81 / 57d0996e) -> Fable re-check fkpool + tool plr_1209 (pool_lock_rows.py + b11 keys).

- 12-09 08:10 (true clock) coord: GPUD FIX4 ae638aef -> Fable re-check fkgpud4 + gpud_census.py tool gcen; R-1547 Fable re-check 1 MUST (MXCSR 0x0000 trap) -> fix 4 (+ lines-formula pick = d_c1547 :725-728); utils Opus re-check 4 MUST + Sonnet 3 -> fix 2 (+ s0_tables.py); S0 job stopped before it ran (no data read). [ ] ATN QC / QD still open.

- 12-09 08:20 (true clock) coord: R-825 / R-824 U2 check: every bar PASS but control C2 did not fail (D3D12 debug messages no longer reach the helper log since 12-07) -> new row R-1642, dbgmsg_1209 root-causing; D + C2 re-run after its fix. R-1575 coloured cube PASS (closed). R-1600 Fable re-check 1 MUST (sqrt pins vs the gap rule) -> fix 4; r1600_1208 dis_* / strings_1356_* deleted (clean room). R-1558 Sonnet re-check 1 MUST (Opus pending).

- 12-09 08:25 (true clock) coord: R-1547 FIX4 823ded70 (Fable MUST + SHOULDs + NITs + formula pick, no bar looser) -> Opus + Sonnet re-checks running.

- 12-09 08:30 (true clock) coord: pool_lock_rows.py READY (8 / 8 planted controls fail, dry runs reproduce the designs) + b11 / a64_ab pool lines; tbl2t_1209 teaches tbl2_names the trampoline ranges. Utils FIX2 cf7d0151 + s0_tables 41c286a7 -> Fable re-check fkutl2; S0 re-started (summary unread until it closes); coord ruling: no U0 start in b11 (ATN Q2: keyless rows ride J1).

- 12-09 08:35 (true clock) coord: R-1600 FIX4 20a143e1 (opt-in table reading keeps the sqrt pins; bars only tightened) -> Opus + Sonnet re-checks running; c17p on Fable Medium (engine code rule).

- 12-09 08:40 (true clock) coord: R-1642 root cause = R-721 (the bad-list switch stopped making an invalid call); fix dbgmsg_1209 8147116aa (refused 0-byte resource -> #597, WARP-proven); 4K proof running; then cherry-pick to w9u2_1208 + R-825 D / C2 re-run. Worktree D:\RenoDX_wt\dbgmsg_1209 has junctions (delete links first).

- 12-09 08:50 (true clock) coord: R-1547 Sonnet re-check CLOSED (Opus pending; SHOULDs in brief_carries). R-1558 Opus re-check FIX FIRST 6 MUST (output biased with multi-candidate reservoirs) + Sonnet 1 MUST -> fix 2 (Opus xHigh), then Fable. R-1641 closed: today's Own ReSTIR is a plain mean over met candidates (no bias of that kind).

- 12-09 08:19 (TRUE clock; the 08:20-08:50 HANDOFF / plan stamps above were 08:00-08:17) coord: R-1600 Sonnet re-check CLOSED (Opus pending); gpud_census.py READY (18 / 18) but Q1: Attila 64's context hooks never install, so 0a's camera hash / VB binds are empty -> sent to fkgpud4; R-1642 repro script broke (plumbing) -> dbgmsg fixing + re-running.

- 12-09 08:25 (true clock) coord: tbl2_names trampoline rows DONE (3 proofs PASS, after_b11.md). Pools Fable re-check GO WITH 3 MUST (text: objdump by address, real frame forms + PDB R check, shared-start rule) -> fix 5 running; plr resumed for the matching tool changes.

- 12-09 08:24 (true clock) coord: R-1547 design FINAL 823ded70 (Opus + Sonnet re-checks CLOSED; c12 brief items in brief_carries).

- 12-09 08:30 coord: R-1642 CLOSED (4K proof PASS, fix 8147116aa; cherry-pick + R-825 D / C2 re-run running). R-1590 GPUD Fable GO WITH 2 MUST (hooks never install on Attila 64; paused battle logs no steps) -> fix 5 + gcen tool fix, coord form (B). R-1592 utils Fable GO WITH 4 MUST (text) -> fix 3; S0 not re-run, summary unread. plr2 done cc397ad5.

- 12-09 08:32 coord: pools fix 5 READY (v1 d5e81143, v2 013559bc, v3 8999d0c1; aligned with pool_lock_rows.py cc397ad5) -> Opus xHigh + Sonnet High re-checks running.

- 12-09 08:36 coord: R-1592 utils fix 3 READY de5e133c (s0_tables_f3.py 6c95cc99 waits for the swap after S0) -> Opus xHigh + Sonnet High diff re-checks running.

- 12-09 08:38 coord: w9u2_1208 -> 654e35e32 (R-1642 fix). R-825 C2 + dbg_h PASS; dbg_f invalid (46 s RT warm-up, unified pipelines never ready) -> dbg_f re-run with the V bar. GPUD FIX5 READY 7bb4ccb3 -> Opus + Sonnet re-checks. Utils fix 3: Sonnet CLOSED, Opus pending.

- 12-09 08:40 coord: R-1600 design FINAL 20a143e1 (Opus + Sonnet re-checks CLOSED; c17a2 / c17p items + selftest timing in brief_carries).

- 12-09 08:43 coord: R-825 CLOSED (all bars PASS; R-1644 harness warm-up row). c7 sound guard DONE a51561eaa -> reviews rvc7o / rvc7s, c8 + SoundGuard add-on commit running. nrdfix DONE: sun SIGMA PASS, AO (R-1643) + grass FAIL; fixes 3 + 4 identical + faster -> default round, then hab merge. gcen tool 2a3c6dcf -> Sonnet review. Pools: Sonnet GO WITH 1 MUST (no-PDB route), Opus pending.

- 12-09 08:46 coord: R-1592 / R-1593 design FINAL 98296b99 (both diff re-checks CLOSED + coord text fix: item 8 = pass rule). GPUD FIX5: Sonnet CLOSED 0 MUST, Opus pending. Running: rvc7o / rvc7s, c8, sgaddon, rvgcen, nrdfix round 2, rkpool5o, rkgpud5o, f1558.

- 12-09 08:54 coord: pools fix 5: Opus CLOSED 0 MUST, Sonnet 1 MUST (no-PDB route not real) -> fix 6 (PDB route, frame-form check) + plr tool round, then Fable xHigh re-check. GPUD fix 5: Sonnet CLOSED, Opus 1 MUST (self-test only on hook=on) -> fix 6 + gcen tool round, then Fable xHigh re-check.

- 12-09 08:56 coord: R-1558 FIX2 READY 101f9ec2 (Lum-free target, resampling-weighted output) -> Fable xHigh re-check; coord picks Q7 accept + follow-up R-1645, Q8 keep 0 lmem. c7 Sonnet review GO 0 MUST (SHOULDs -> c8 with Opus's).

- 12-09 09:02 coord: SoundGuard CPU-page row f531029c0 (moving to a .Values key per the 12-09 ruling; c8 adds the plugin key). Pools FIX6 READY (80e00610 / 80b6472d / e9ab0fb5) + pool tool 240c21dc; CL-1 (plugin PDB build) in c8 = b11 blocker for pool arms; Fable re-check after renumbering. Census tool review GO 0 MUST -> gcen_1209c.

- 12-09 09:04 coord: c7 reviews GO (Opus 1 MUST = single-use test lambda) -> fixes ride c8. Pools tool 78b4ad8d (A/A on all three keys) -> Fable re-check fkpool2 running; GPUD Fable re-check fkgpud6 running.

- 12-09 09:10 coord: SoundGuard CPU-page row on [Attila64Plugin.Values] (addon_cpu_1209 8f7f30de9; install section never written). Census tool ea50d8d7 matches GPUD FIX6 (71 / 71) -> Sonnet review running.

- 12-09 09:29 coord: GPUD FIX6 Fable re-check CLOSED (0 MUST) -> final text pass + census tool polish running. R-1558 FIX2 Fable re-check: 3 MUST (output ratio biased when the lobe is partly connectable) -> fix 3 takes the linear output into W1 (R-1645 closes into it), then Opus + Sonnet re-check.

- 12-09 09:31 coord: GPUD design FINAL (FIX7 be2186a2). Pools FIX6 Fable re-check: 1 MUST x3 (the PDB build's .text test cannot pass: lld moves the IAT) -> /nodbgdirmerge on both builds + /PDBALTPATH; c8 told for CL-1; pools fix 7 + pool tool round running, then Opus + Sonnet re-check.

- 12-09 09:36 coord: GPUD census tool 6b86db46 matches the final design (89 / 89; FIX7b 7eb10240) -> Sonnet review. Pools fix 7 final (cb15e504 / ca9b7ea6 / 2ba11c34, tool 636f0e50 42 / 42) -> Opus xHigh + Sonnet High re-check running.

- 12-09 09:47 coord: nrdfix identity dumps IDENTICAL (both scenes) -> nrdfix_1209_rb e3f1730b1 merged into helper_ab_1201 (fast-forward, pushed); U2 post-nrdfix rebase running (--no-smoke). Pools fix 7 Sonnet re-check CLOSED 0 MUST; Opus running. g117: 5 arms missing (ngfx attach timeout + judge rows) -> fix + re-run script; R-117 V slower (+8.5 % / +9.7 % PT) goes to ATN.

- 12-09 09:50 coord: census tool review GO (0 MUST) -> last controls round + install at tools\tw. U2 rebase onto the nrdfix hab stopped at the sun move (expected; all 6 hab hunks have a home) -> move-redo agent mv799 + builds + W0; smoke goes to the GPU chain.

- 12-09 09:53 coord: g117 attach failures = ngfx's 30 s timeout on new builds' first launch -> ns_trace_run.py retries once (6 / 6 test); g117_rerun.ps1 (~6 GPU min) queued. GPU chain: m6_u2 skipped (slot / RAM; runs after the U2 rebase), chain_gop stopped on e6_base_a 10 failed tests -> gop_1209b root cause.

- 12-09 09:56 coord: pools designs CLOSED by both re-checks (0 MUST) -> final text + tool pass, no further re-check; c8 has the CL-1 notes (fallback link line, PDB not reproducible). R-1558 FIX3 READY (linear output, R-1645 in) -> Opus + Sonnet re-check. gop runner fixed (panned rows), chain_gop re-queued.

- 12-09 09:58 coord: GPUD census tool installed (tools\tw\gpud_census.py e5b5b64a, 96 / 96). U2 replayed onto the nrdfix hab: gu2_rb_1209 dfaa5e757 (sun move redone, W0 PASS) -> smoke queued in the GPU chain, then push + M6-U2.

- 12-09 10:00 coord: pools done on paper: designs FINAL (v1 b0ca1dae / v2 8ae54824 / v3 7b25a001, after_b11.md cca9f3a4), tool FINAL pool_lock_rows.py 4965ad08 (20 / 20 + 51 / 51) + tbl2_jobs.py TBL2_PLUGIN_PDB. Next: c8's CL-1, then b11's pool build.

- 12-09 10:10 coord: c8 DONE 2e8b4c00b (p1c8_1209, pushed): value keys ParallelNodeClears / ListWarm / SoundGuard, CL-1 PDB build landed (.text byte-equal test passes), PerfFix sound rows, review group 2; gate green 22,075 checks, all mutants killed. Coord gate re-run on the final build.ps1 + Opus / Sonnet code reviews running. R-039 item 2 (costs 4 sqrt sites) waits on the Opus review's advice. R-1558 fix 3: Sonnet 2 MUST, Opus pending. R-891 4K job ended (3 FAIL 9 OPEN 7 PASS) -> g891 reading rows.

- 12-09 10:12 coord: R-891 4K read: no helper defect. e5_so r64 / r128 FAIL = test setup -> R-1646; 6 OPEN = outliers only -> R-1647 locate test; 3 OPEN = R-096 K1 darkening by design (ATN's eye); iq-raw stays ATN's; R-1648 optional SHaRC bias check. g891 writes the R-1646 / R-1647 job scripts for the GPU chain.

- 12-09 10:14 coord: R-1558 FIX3 re-checks: Opus 5 MUST + Sonnet 2 MUST (linear output confirmed unbiased; open: rule 0 run proof, a's noise unjudged, 7f float tolerances, NO_CRITERIA control, Samples 2 / 4 unrun) -> fix 4 with coord rulings A-G, then a Fable xHigh re-check.

- 12-09 10:37 coord: c8 reviews: Opus GO 0 MUST, Sonnet 1 MUST (failure-path cleanup in build.ps1); gate re-run green on the final commit. c8b (Fable) started: c8 review fixes + R-039 items 1 / 2 (per-row widening, 3 sqrt sites drop) + R-1596. O-HANG job ready for ATN's 11:00 window (dry run + smoke OK). ATN's 24 questions sent at 10:30 with picks.

- 12-09 10:52 coord: O-HANG PASS 10:48 (control hung as it must; soak no reset; cpu wait 20.3 -> 5.6 ms) -> R-948 flip (wflip_1209). ATN's 24 answers recorded (t_w1110): Steam OK for b11 / GPU batch, trim extremely; last-ride recordings with every winning new row ON incl. the PerfFix changes for Caesar; R-1017 / R-1559 / R-1008 closed, R-861 ticked, R-953 parked; Battle Hand-over greyed (bho_1209). Swarm: los1555, pool1, r1551t, c1548p (Fable Medium); d1546 (Opus xHigh); r1556, utlc, wflip, nvapi620 (Opus High); g852 (Opus Medium); fk1558r3 (Fable xHigh) + c8b running. Benches wait for one quiet bench block. [ ] ATN: R-1643 accept 0.74 ms (pick yes); R-876 1b vs today's grass look.

- 12-09 11:16 coord: hand-backs: g852 (v3 warm-ups, re-run queued), bho b7ab6f2c4 (Hand-over greyed), wflip c9d989e3e + nvapi c92519774 (smokes queued), nsatt (Nsight commit guard: wait + retry; P14 re-run queued), fk1558r3 3 MUST -> fix 5. ATN 11:15: Fable rule stays; grass 1b ON + V row (nrdlook); NRD fix 5 / 6 go (nrdperf); every CPU item into b11 -> c12a / c13 / c11a started on parallel branches, merge train after c8b; in-game list R-840 + 3 items. [ ] ATN: R-1559 (a) private RTXPT copy edits?

- 12-09 11:57 coord: (stamps 11:15..11:44 in earlier entries ran ahead of the clock and were corrected in the plan by fix_stamps_1132.py.) Hand-backs: nrdlook d5e0ba995 (grass fix row On, V + J rows Off; chain queued; [ ] Nsight A/B script nrdlook_1209b before merge); los_1209 d27cf441a gate GREEN -> reviews rv1555o / rv1555s; f1546 FIX1 b89bb6ac -> re-checks rk1546o1 / rk1546s1; gref RTXPT cloned + configured, exe building, gq_rtxpt_1209 queued; U2 smoke PASS -> w9u2_1209rb pushed, m6_u2rb.ps1 ready for the quiet window. Disk: N1 control hit the C: disk stop (46.7 GB), N2 refused -> [ ] re-queue both after ATN confirms dsk_1209's delete list. Third Bitdefender quarantine = utlc before its safe-folder stop. [ ] ATN: delete list yes / no.

- 12-09 12:15 coord: ATN's yes: deleted 36 'safe' items (52.9 GB listed; r162h_1208 runs kept for its refs, a8s2_1207 worktree kept: untracked files) + the r162f / r162rc2 / r162h rest (25.3 GB; refs, traces and small text evidence kept); ATN also removed a game -> C: 170 GB free. C: had hit 44.7 GB at 12:02 and stopped 7 chain jobs -> re-queued (N1, N2, g852, wflip, nvapi620, nrdperf, nrdlook chain + gate). RTXPT run judged DROP but INVALID (ours failed its own furnace) -> gref_1209c. R-1546 fix round 2 (coord slot ruling), R-1558 waits rk1558s5, R-1555 Opus review running. [ ] 'check' items (82, 240 GB) stay until rows close.

- 12-09 12:40 coord: c8b DONE p1c8_1209 430684e02 (R-1596 refusal by group + c8 fixes; gate PASS, 10 mutants) -> reviews rvc8bo / rvc8bs; utlc DONE utl_1209 5dd9bc8f1 (R-1592 / R-1593 all tests PASS) -> rvutls APPROVE 0 MUST / 5 SHOULD, rvutlo running; R-1546 FIX2 37353446 -> Fable re-check fk1546r2; R-1558 fix 6 + R-1555 fix round running; R-891 CLOSED (N1 PASS, N2 located); RTXPT run 2 queued. New common-brief rule: the shared generator's selftest runs inside a build slot; the merge train regenerates sites.h once. [ ] merge train (los, pool, r1551, c12a, c13, c11a onto 430684e02) after the lanes + reviews land.

- 12-09 13:12 coord: reviews in: c11a cf735b901 READY AFTER 2 MUST (Linux-derived names in 2 comments, M-PBk / M-PBq run) -> fix round 1; c13 8599c022a GO 0 MUST (Opus) / b11-tooling MUST (Sonnet, mine) -> fix round 1, S-FM decides lock vs lock-free before merge; LOS c4b334b77 MERGE-READY -> final small fix round; pool1 874efc500 Sonnet 0 MUST / 7 SHOULD, Opus running; c12a reviews running. nrdlook: dumps 33 / 33 PASS but smoke refused (harness folder deleted in the approved cleanup) and gate vacuous (PT / reflections 0.000 ms both sides; frame +0.384 ms) -> sent back. RTXPT run 2 on the chain. ATN 12-09: GPU jobs + design run plans trimmed EXTREMELY (SSD writes = hard budget, both 990 PRO ~100 TB written); utils Debug bars accepted and fixed in the same round. [ ] quiet bench block once builds idle + chain empty; [ ] CPU-page rows GameCodeAvx2 / LineOfSightLanes / FatigueMemo / SoldierPool (merge-train owner); [ ] b11 a64_ab key rows with whole strings + FatigueMemo judge rule (coord).

- 12-09 13:53 coord: c8b fix 3ab3a01c7 -> rk8bo NOT READY (build.ps1 PDB prune would delete the kept 11-30 PDB 7ba94663) -> fix round 2 drops the prune (deleting saves no SSD wear); c13 fix 1b4734e1b MERGE-READY (both) -> small round 2; c11a fix 40cb7d2cd MERGE-READY (both) -> generator per-form pad round, merge after the --src selftest passes; c12a both reviews APPROVE -> fix round 1; pool1 both reviews PASS -> fix round 1 (test alignment log2 2); LOS final small round running; nrdlook: path tracing +0.053 ms/frame (+5.8%) slower with V / J code always compiled in -> compile-time variant fix (default = H3's shaders); M6-U2 trimmed to 6 rows (~1.5 GPU min, 0.14 GB) queued; R-1558 FIX7 trim -> re-check 6 MUST -> FIX8 (strict options; P2 stops after P1 for ATN). [ ] ATN after 15:30: R-1558 P2 cost after P1 numbers; RTXPT verdict; nrdlook result.

- 12-09 14:35 coord: utl_1209 MERGED -> atn-mods 2c7ffd967 (view-filter F2 + texture LOD bias F1, Debug passes); c8b fix round 2 78a097c38 (prune dropped, G-15c, M-11 / M-12 killed; G-9b relaxed after an unproven address-reuse failure) -> M-8 / M-10 re-run + delta re-checks rkd8lo / rkd8ls, then it is the merge-train base; LOS round 3 2244c64d6 (gate4 in slot 4) in the same delta re-checks; pool1 fix 297d8eada -> re-reviews rkpoolo / rkpools; c12a fix c970bfaa4 (DLL unchanged, 11 / 11 mutants) -> re-reviews rk12o / rk12s; c11a NIT commit gate running in slot 1 (auto-commits on green); R-1558 FIX9 3b57274d (exact half-step 6a floor, FLIP pinned, screen + P1 ~19.5-27 min / <= 1.25 GB) -> delta re-check rk1558o9; nrdlook rows off / on bit-identical, quiet speed gate left. Quiet window (builds idle, committed < 45 GB): m6_u2rb_trim.ps1, nrdlook_gate2_quiet.ps1, then the CPU bench block. [ ] ATN after 15:30: RTXPT verdict (DROP as replacement?); OK the exact half-step 6a floor; R-1558 P2 go after P1.

- 12-09 15:28 coord: MERGE TRAIN train_1209 (Opus High, D:\RenoDX_wt\train_1209, brief coord_\brief_train_1209.md): phase 1 4445b641a = c8b 78a097c38 + LOS 2244c64d6 + c13 4859c3d1a + carries (tests one at a time: shared ReShade.ini); phase 2 running (pool a6b932c74, c12a b3bd77baf, r1551 d9d727019, c11a 1eacff781 last); phase 3 = add-on CPU-page rows (GameCodeAvx2, LineOfSightLanes, FatigueMemo, SoldierPool) + one full gate + add-on build, then merge review, then atn-mods. All lanes passed Opus + Sonnet re-reviews (0 MUST); r1551 delta re-checks running. R-1558 design FINAL 90ec73d0 (code waits for ATN's 6a OK). Quiet GPU jobs (m6 trim, nrdlook gate2) refused at 15:22: available RAM 16 GB < 18 with 0 slots taken; cause mtkbtsvc (MediaTek Bluetooth service) holding 360,043 handles -> 7.2 GB kernel pool. [ ] ATN: restart mtkbtsvc or reboot (then re-queue the quiet jobs + the CPU bench block); RTXPT verdict; OK the 6a floor; R-1558 P2 after P1.

- 12-09 16:20 coord: MERGE TRAIN phase 2 LANDED train_1209 b136934e7 (pool, c12a, r1551 + round 2, c11a, test fixes, stlf + c11a tsvs folded, sites.h regenerated; pre-fold tests all 0 failures); final run on the tip + stlf-fold selftest running, then phase 3 (CPU-page rows + full gate + add-on build) -> merge review -> atn-mods. c12b_1209 STARTED (Fable Medium) on b136934e7 (B + C, I not built). SDK census DONE (gref_1209\sdk_census_1209.md): we differ from RTXPT in defaults (ReSTIR GI off under DLSS-RR, SHaRC as cache), not in calls -> R-810 / R-811 / new R-1649 (SHaRC size digest) / R-1650 (footprint A/B). R-1536 Opus review APPROVE 0 MUST -> fix round r1536f1 running; S1 -> R-1558 C1 / C2 brief. tw_rt_di case 0 = stale test expectation since 6fe10c148 (2 trace sites, one ray) -> test-only fix rtdi0_1209 running. [ ] ATN: admin restart of MTKBTSVC (schtasks rule) -> then re-queue quiet jobs + CPU bench block; close R-1559 (RTXPT).

- 12-09 16:24 coord: tw_rt_di case 0 fix MERGED into helper_ab_1201 1c226ce7e (GPU 4K ALL PASSED). sobol_1209 c82185680 done (CPU selftest PASS, byte gate 118 / 122); its GPU proof exited 6 (R-930's helper lifetime test held the box) -> re-queue after r930a hands back. R-1649 needs a SHaRC keys census readout in rt_d3d12.hpp (M) -> after R-930 lane A. R-942 + R-1565 reviews (Opus xHigh + Sonnet High) running.

- 12-09 16:31 coord: R-930 lane A follow-up done g930_1209 2016be092 (history widening, suites PASS); its quiet GPU job (~16 min alone) waits for the quiet window. R-907 DESIGN READY d_r907_1209.md (switch-on 12 -> 0 in the model) -> Fable FIRST critic running. SHaRC lane sharc_1209 (R-1564 scene reset + R-1649 census readout) running. R-942 Sonnet review: 1 MUST on the off-by-default path (NaN / -inf guard); R-1565 APPROVE; Opus review running, then one fix round. Sobol GPU proof re-queued. [ ] ATN: close R-1559 RTXPT (coord pick: yes, private cross-check only); [ ] ATN: open the ~1 s ambient fade-in row (coord pick: yes, after R-907); [ ] ATN: admin MTKBTSVC restart.

- 12-09 17:11 coord: ATN 'your picks please': R-1559 RTXPT CLOSED (private cross-check only), NEW R-1651 ambient fade-in row (after R-907). Sobol (R-1017) ALL GPU BARS PASS incl. REFLECT (7.2x less noise); delta re-checks running; merges with gref_1209. R-1536 stale + still re-proof PASS; only its quiet speed gate left. R-1564 SHaRC reset re-proof PASS (cache empty right after the reset); reviews APPROVE 0 MUST -> fix round. R-1649 KEEP 2^21 (3 % full, 0 overflow). R-942 + R-1565 fixed, READY (merge post-b11). R-907 design FIX round (held variant) running. Train: selftest_c still running, then phase 3. c12b on a generator copy. [ ] ATN: admin MTKBTSVC restart (blocks the quiet CPU bench block + R-930 / R-1536 quiet gates).

- 12-09 17:31 coord: ATN restarted MTKBTSVC (rule schtasks /run /tn RestartMTKBT is now mine). QUIET BLOCK queued on the GPU chain: 13 jobs via coord_\quiet_job.ps1 (waits for quiet, holds bench_hold.lock; take_slot.sh starts no build while it is < 45 min old); ~43 min once train phase 3 + c12b stop building. Train selftest_c PASS -> phase 3 running. R-1564 SHaRC proof v2 PASS (real trigger); Sobol READY. ATN 17:35: in-game batches wait for every agent to finish (benches only need quiet). Remaining CPU lane map (cpul_1209) running.

- 12-09 17:50 coord: train phase 3 DONE (train_1209 77b4df9e4: 4 CPU-page rows, gate 0/0, add-on x86 + amd64, mutants 7/7) -> merge review Opus xHigh + Sonnet High running, then merge into atn-mods (no shared files). R-1564 PASS v2 (debug layer split into its own error-only play) -> sharc_1209 MERGED into helper_ab_1201 = 8ef16fe94. R-907 Opus re-check FIX FIRST (1 MUST: lagged resolve class) -> pick B (that class keeps today's request, same picture) -> FIX2 running. c16a + lane T started (last CPU lanes before b11; R-1640 band <= 0.02 set before data). Quiet block still waiting: an orphaned `find /` held 7 M handles (paged pool 7.4 GB) -> killed; MTKBTSVC restarted (12.5k handles).

- 12-09 18:05 coord: ATN 18:03: FULL CPU set in ONE b11 batch (~08:15 12-10; c12c with an SSE4.1 gate). Started v3 (pool v3), cells2 (B-3 + S-H cells), brf2 (full-set briefs + schedule). Train reviews both FIX FIRST (same MUST: nullptr greyed tooltip crash on AVX2-less CPUs) -> one fix round + atn-mods merge-in + builds running. c9a DONE (7ffbba04b, gate pass, picks wait for B-2; qj08 re-pointed to the branch exe) -> reviews running. c16a READY -> qj15 queued. R-1546 section 13 (+0 page bytes slot) -> re-checks running. Quiet block still waits (slots + RAM).

- 12-09 18:26 coord: train_1209 MERGED into atn-mods (f0b2acc05) after both delta re-checks APPROVE. QUIET BLOCK RUNNING since 18:25 after tooling fixes: RAM floor 18 -> 15 GB (kernel-pool residue, reason in each script), bench_want.lock drains build slots while a quiet job waits, qj01 restarted on the new script, B-3 + S-H appended (qj16 / qj17). Done: c12b (c4e972301), c9a (7ffbba04b, picks after qj08), lane T (b11 27 starts / 202 min), cells2, brf2 briefs (b11 ~08:55 with G0b), R-907 FIX2. Running: c9b, v3, c11b prep, c17a1, R-907 part A + re-checks, c12b Opus review. ATN asked: scenery-sort campaign windows; cs1 pair on (+18 min).

- 12-09 18:27 coord: ATN PAUSE (Fable weekly 99 %, reset 00:00): NO new subagents and no resumed rounds until ATN says (~23:00). Running agents finish; the four Fable lanes (c9b, v3, c11b prep, c17a1) commit / push WIP and keep state files. Quiet block keeps running (scripts). The ordered start list for when the pause lifts is in the R-1542 row (coord 12-09 18:32): c10, c9a picks + fixes, c12b fixes + train phase 4, R-1546 code, c16b, c13 DR0 / c15 if their benches say so, reviews, c9c, c11b, c12c, v2, c17a2 / c17b, 512 / FMA preps, R-907 review; then G0, G0b, b11.

- 12-09 18:31 coord: ATN: Faster Scenery List Sort ON for all 7 windows (R-1600); cs1 pair IN b11 (+18 min). Fable limit hit ~18:38: v3, c11b prep, c17a1 stopped (resume with SendMessage after 00:00 once ATN lifts the pause). Quiet block: B-1 PASS (c10 go), R-1556 C wins (c15 go), c12a S-K4 FAIL (asked ATN: K off per bar?), LOS + pb3 gates now skip dead 0-thread test exes, LOS re-queued. c12b Opus review APPROVE (3 SHOULD).

- 12-09 19:20 coord: ATN: never disk E (C and D only; memory feedback_no_disk_e); R-930's run used E: once (ATN: let it finish), script now on D:. ATN: all K stay on + a b11 K pair. Quiet block done: R-930 FAIL (B2 +0.02-0.03 ms, B3 battle +117 MB: 64 lights = option only, numbers to ATN), c12b S-B / S-C PASS, S-FM PASS (c13 DR0 go), pfx decisions (c16b go), pool K 8 PASS, LOS recorded, R-1536 + nrdlook gates PASS -> merged into a temp hab worktree (compile check before push), B-3 FAIL (c9c to ATN), S-H FAIL (c12c to ATN), pb3 INVALID (c11a reads it). M6-U2 floor 18 -> 15 GB, re-queued. R-907 part A still running. No new subagents until ATN lifts the pause.

- 12-09 19:32 coord: ATN: c12c = H2 + H3 only (H1 tied the game in S-H; H2+H3 +0.78 ns). Brief brief_c12c_1209.md trimmed (3d905486), c12c stays on the after-pause start list, lands after c11b. Still open with ATN: c9c (B-3 FAIL) and R-930 as an off-by-default option.

- 12-09 19:51 coord: R-1536 + nrdlook merged into helper_ab_1201 and pushed (8e7c9d349; helper compiled clean, temp worktree removed). M6-U2rb trimmed PASS -> U2's gate complete on the old hab, but U2 now conflicts with hab 8e7c9d349 (rt_d3d12.hpp, rt_trace.cs_6_5.hlsl): an Opus High merge + W0 on the final tip after the pause (start list, R-799 / R-1542). ATN may restart the PC at a clean break (memory feedback_pc_restart_allowed).

- 12-09 20:06 coord: R-907 part A DONE (r907a_1209 0589a1d74 + 71153bf91, pushed): 19 add-ons build, WARP tests PASS, 36 / 36 mutants, GPU job PASS on the 5090 (amd64 + Ryse, x86). Reviews after the pause; merges after b11. GPU queue empty.

- 12-09 20:15 coord: ATN: U2 re-merge now (u2m_1209, Opus High, brief_u2m_1209.md), then max ONE subagent at a time (any model); Fable waits for the 00:00 reset. Coord queues u2m's smoke + M6 jobs, then merges U2 into hab.

- 12-09 20:35 coord: u2m DONE: U2 on hab 8e7c9d349 = gu2_rb2_1209 c36c9f8a6 (pushed), W0 PASS; smoke + M6 trimmed queued, merge into hab after both PASS. [ ] coord: re-pin w9hab_1208\smoke_ab.ps1 (harness deleted) before wflip / nvapi620 smoke. Next single agent: c9afx_1209 (Opus High): c9a S1-S5 + Sonnet S1-S2, pass-2 exes.

- 12-09 20:50 coord: U2 MERGED into helper_ab_1201 b52a838f2 (pushed): smoke 4 / 4 rows equal + M6-U2rb2 trimmed PASS on the new hab. helper_ab now = sharc + R-1536 + nrdlook + U2. c9afx_1209 still running.

- 12-09 21:16 coord: c9afx DONE (c9a_1209 3308d184c, 7 SHOULDs closed, gate 0 / 0, code bytes equal); c9a B-2 pass 2 queued as qj19 (quiet). Next single agent: c12bfx_1209 (Opus High): c12b S1-S3 + Sonnet S1-S2 + StlfPairArm K test key + KPAIR row text. Then train phase 4 (c12b + c9a + c10 when built).

- 12-09 21:35 coord: c9a pass 2 VALID (re-run; reader fixed): C2a -2.4 %, C2b -6.8 %, all parts -10.5 % at 64 MB (PASS); C1 alone a tie at 64 MB (-226 us at 512 MB) -> [ ] ATN: ship mask 7 or 6 (coord pick 6). c12bfx running.

- 12-09 21:55 coord: c12bfx DONE (c12b_1209 c38b96932: 5 SHOULDs + StlfPairArm K key + KPAIR row text, gate 0 / 0). Next single agent: rcfxo_1209 (Opus xHigh delta re-check of c9afx + c12bfx + KPAIR text). Then Sonnet re-check, R-907A reviews; train phase 4 after c10 + v3 (Fable, after 00:00) + ATN's c9a mask pick.

- 12-09 22:50 coord: rcfxo: c9afx + c12bfx APPROVE; KPAIR uses d_c1547 8.4's per-window bars. c9a part-1 bench re-run INVALID twice (64 MB arena swings 10-15 % even quiet); 512 MB: part 1 adds ~0.6 ms beside C2a + C2b. ATN: keep all three + a short b11 pair (CPAIR); combination-gap check YES -> gapc_1209 (Opus xHigh) running; next single agent: c9akey_1209 (brief_c9akey_1209.md, Opus High).

- 12-09 23:10 coord: gapc DONE (16 min, no builds): no combined bench needed; c9c P3 is not in c9a's loop (per-unit advance query, not the contact pass) -> stays unbuilt; c11b F1 + c9a P1 share a loop, covered by the b11 cs1 pair; S-SQ next to H2/H3 ~0. c12c builds as approved. Single agent now: c9akey_1209 (Opus High).

- 12-09 22:55 coord: c9akey DONE (c9a_1209 0007405be: ContactPrefetchPartsArm ini test key, gate 0 / 0, key read = the only code change; CPAIR row text ready, a tie passes, +1 start). Single agent now: rcfxs_1209 (Sonnet High blind re-check of c9afx + c9akey + c12bfx). Then R-907A reviews; Fable lanes after 00:00.

- 12-09 22:58 coord: ATN: after rcfxs_1209 NO new subagents until he says (memory feedback_keep_going_usage_limit). Start list saved in R-1542 (R-907A reviews, c10 + Fable resumes, train phase 4, ... b11). Scripts / GPU chain may still run; nothing queued.

- 12-09 23:10 coord: rcfxs_1209 (Sonnet High re-check) APPROVES c9afx, c9akey and c12bfx: MUST 0, SHOULD 0, NIT 10. c9a NIT 1 closed from pass 2's arena lines. The rest go to their train phase 4 hunks; the 40-min gen_stlf selftest runs before fold_c12b.py (R-1547). Last agent before ATN's pause: none running, nothing queued.

- 12-09 23:25 coord: ATN 23:15: 'Continue again with 2 subagents max' (pause lifted, memory updated). Running: rv907o_1209 (Opus xHigh, R-907 part A + c9akey delta) and rv907s_1209 (Sonnet High blind), briefs in coord_. Next free slot: c10 (Fable, after 00:00), then the saved R-1542 list.

- 12-09 23:37 coord: rv907s (Sonnet) APPROVES R-907 part A: 0 MUST, 2 SHOULD (run.ps1 KILLED on a build fail + Kills names unchecked; R11G11B10 readout steps vs the 10.6 bars). ATN 23:30: 2 extra Fable reviews (rvnrdf nrdlook merge, rvu2f U2 re-merge) used the last weekly Fable 1 % and stopped at the limit with nothing written; resume both by SendMessage after 00:00. rv907o (Opus) still running.

- 12-09 23:47 coord: rv907o (Opus xHigh) APPROVES R-907 part A (0 MUST, 2 SHOULD: readout precision = Sonnet S2, design 10.13 note) and c9akey (0 / 0 / 2 NIT). r907fx_1209 (Opus High) fix round started (brief_r907fx_1209.md); then the coord queues g1_r907fx_job.ps1 + a short delta re-check. Fable reviews resume 00:02; c10 next.

- [ ] 12-09 23:55 coord, AFTER ATN'S PC RESTART (owner: coord): 10 Opus / Sonnet reviews started 23:53 (rvnrdo/s, rvu2o/s, rvcelo/s, rvsmao/s, rvsmho/s; write-as-you-go coord_\review_<id>.md) + r907fx_1209 were cut by the restart. 1) read every review_rv*_1209.md, re-run only unfinished ones; 2) restart gpu_chain_1209.ps1 on gpu_queue_1209.txt (last job 87); 3) check D:\RenoDX_wt\r907a_1209 status / log before anything (finish r907fx in a new agent, never reset); 4) Fable rvnrdf / rvu2f dropped (covered); 5) saved start list (R-1542), c10 Fable first, max 2 agents unless ATN says. No work after 00:00 (ATN).

- [ ] 12-10 00:00 coord, AFTER THE RESTART (owner: coord; ATN's word): NO subagent cap any more; RE-RUN the 2 Fable reviews rvnrdf_1209 + rvu2f_1209 as fresh agents (same briefs; replaces 'drop them'). Ask ATN: c12c keeps H1 too? (rvcels: H1 latency tie, throughput 5.31 -> 1.94 ns, never slower). rvu2s APPROVE 0/0/1, rvcels 0/1/6 done.

- [ ] 12-10 00:20 coord, AFTER THE RESTART (owner: coord; ATN's word): c12c = H1 + H2 + H3 again ('Then let's go for it'): restore coord_\brief_c12c_1209.md from .before_h23 + a top note. No new agents before the restart (ATN). Done reviews: rvu2o / rvu2s / rvnrds / rvsmhs / rvsmas / rvcels (results in R-1542 + review files; wflip FIX FIRST).

- [ ] 12-10 00:40 coord (owner: coord): all 10 Opus / Sonnet reviews done (results in R-1542 / R-876 / R-799 / R-1547 / R-1548). FIX FIRST: wflip (R-948 placed counter) and nrdfix (R-876 lab-arm macro, one line). Fix rounds after the restart: helper (nrdfix MUST, SER-off greying, Grass Shadow Fix NRD gate, U2 scene row, NRD_lean fallback) and wflip; re-pin smoke_ab.ps1. Fable rvnrdf + rvu2f re-running (ATN 00:30). c12c brief = H1 + H2 + H3 (done). ATN restarts after the reviews.

- 12-10 01:05 coord: both Fable re-runs done. rvu2f APPROVE 0/0/3 (U2 merge: 3 of 3 APPROVE). rvnrdf APPROVE 0/3/4 (SER silently off; reflections' tail reach; SwapStem vs twins) + Tales hidden-key list lacks the 3 new rows; it disputes rvnrds' grass NRD gate (NearestBlocker returns without NRD_SUN): the helper fix round checks before changing. Every planned review is done; only r907fx still runs.

- [ ] 12-10 01:30 coord (owner: coord): r907fx done (0ace26f5b pushed; both SHOULDs + 10.13; all builds / WARP / 36 mutants pass; 65 min, over budget from a build-slot wait while ATN gamed). AFTER THE RESTART: queue r907a_1209\g1_r907fx_job.ps1 on the restarted GPU chain. Delta re-checks rc907fxo / rc907fxs running (write as you go; read their review files if the restart cuts them).

- [ ] 12-10 01:35 coord, AFTER THE RESTART (owner: coord): ATN stopped the 2 R-907 re-checks (rc907fxo / rc907fxs) for the restart: re-run both fresh (partial review files aside as .partial), then queue g1_r907fx_job.ps1 on the restarted GPU chain. Nothing was running at the restart. No agent cap ('then we can run everything').

- [ ] 12-10 02:10 coord (owner: coord): after the restart, ATN: CPU plan first (trimmed b11 ASAP), GPU when resources allow, no agent cap. GPU chain restarted on coord_\gpu_queue_1210.txt (fresh; job 1 = g1_r907fx_job.ps1). 14 agents running (briefs coord_\brief_*_1210.md + brief_restart_1210.md): c9b2, r1546, c12c, v3b, c17a1b, c11bp2, c10, c16b, c13dr0, tr4 (train phase 4), lt2 (lane T 2), rc907fxo / rc907fxs, smk. HELD for RAM: helper fix round (R-876 / R-799) + wflip fix (R-948). Old 1209 HANDOFF restart boxes are now covered by this line.

- 12-10 02:20 coord: c9b DONE (c9b_1209 7224df469, gate + selftest green); R-1546 / c12c told; c9b reviews rvc9bo / rvc9bs started.

- [ ] 12-10 03:10 coord (owner: coord): done since 02:20: c13dr0 (1865c68ce), smk (smoke_ab re-pinned, R-1019 smoke queued), R-907 re-checks both APPROVE (small fix round held for RAM), c9b reviews APPROVE (c9bfx running), c11b prep READY (PB12 bench held for a batched quiet window Q2 with v3). c17a1 cut before its gate: coord commits it when scratch\c17a1_1209\build\gate.log shows exit 0.

- [ ] 12-10 04:10 coord (owner: coord): ATN took the b11 trim (my picks; KP0 + SSE0 separate, G1C last). lt3_1210 applies it. 3 blind audits (Fable / Opus / Sonnet xHigh) check the CPU goals, what we missed and what the final censuses would miss; coord merges them for ATN.

- [ ] 12-10 01:45 coord (owner: coord): c17a1 done e1416117a (gate 0 failures, 1 real sort bug fixed); Opus + Sonnet reviews started. c9b fix round pushed edac6dfb3. NVAPI R620 smoke PASS (merge rides with the helper fix round). The 12-10 labels '02:10' .. '04:10' above ran ~2.5 h fast (real commit times 00:55 .. 01:37).

- [ ] 12-10 02:35 coord (owner: coord): 3 blind audits merged (coord_udit_merge_1210.md); ATN asked Q1-Q11. c17a1 reviews both APPROVE (SHOULDs -> c17a2). lt3 done (b11 48 / 360 min / 125 GB script). tpl_1210 (tbl2 probe-less census path) started.
- [ ] 12-10 02:35 coord (owner: coord): start c15 (R-1556) the moment R-1546 pushes; it was dropped from the restart list by mistake.
- [x] 12-10 02:35 coord (owner: coord): after ATN's Q1-Q11 answers, lt4_1210 applies them + keeps TIPW / TIPW2 / D1PW / D1PW2 full + -TwSet on campaign kinds + CETW cap.

- [ ] 12-10 02:55 coord (owner: coord): ATN took all picks Q1-Q11; End Turn = bottom-right button, pop-ups accepted near the middle or battles auto-resolved. lt4_1210 applies them (campaign clicks from the G0 rehearsal screenshots). tpl_1210 done (tbl2 probe-less census path, A/A identical, --ledger); tie-order follow-up running.

- [ ] 12-10 03:50 coord (owner: coord): ATN wants the missed items built BEFORE b11: designs started for soldier fill + lists (R-1653), unit render data (R-1654), heap arena (R-1655), particle sum (R-1656); measurement adds (R-1657) go to lane T round 5. Extra scene = ctesiphon_burning (arrow storm 1-2 min). c10 done d2ad3f36b (reviews + B-512S prep running); v3 done ef6b0e4f7 (reviews running, v2 after Sonnet's).
- [ ] 12-10 03:50 coord (owner: coord): next quiet window = PB12 + v3 S-1 / S-2 + c10 B-1 rerun + B-512S bench.

- [ ] 12-10 02:32 coord (owner: coord): CLOCK AGAIN: HANDOFF labels '02:35' / '02:55' / '03:50' above were real 01:54 / 02:06 / 02:18, and plan notes t_w1293 .. t_w1305 ('02:35' .. '04:35') ran ~1-2 h ahead; from now every label comes from `date`. Done since: c16b (a8fa8d5ab) + c10 + v3 + c17a1 all APPROVED; tr4 = train 9238773d8; R17 = no gain with Distortion off, design for Distortion-on players (critic running). Running: tr5 (phase 5a: c9b + c16b + c10), c16c, c17a2, v2, v3fx, lt4, 3 package designs, R-1546, c12c, phase-4 merge reviews, Q2 quiet benches.

- [ ] 12-10 02:44 coord (owner: coord): Q2 quiet benches ALL PASS (v3 S-1 / S-2, PB12 -> c11b may be built, B-512S -> c-512S go after c16c). R-1546 pushed gate-green 441c1bafb -> c11b + c15 + its 2 reviews started. c12c gated on c9b, rebase after c11b. lt4 done (PMC usable: ATN import line pending); CTB1 already = ctesiphon, lt5 removes R42X + adds R-1657 items. R10 design done (small gain, lab gate), critic running.

- [ ] 12-10 03:00 coord (owner: coord): ATN ~03:00: PMC task imported (Ready); R-033 = sea1.replay; sqrt arm IN GAME (c-SQ pair, coord pick); Fable use unchanged; old bugs + Step Pieces First NOW (R-1658 spf_1210, R-1659 leak_1210; restart crash = 32-bit, only a 64-bit restart check in SB). lt5 done: b11 59 starts / ~420 min. R-1546 both reviews APPROVE (test-only fix commit after selftest 2). Critics: R17 FIX FIRST (g17fx), R10 FIX FIRST (h10fx; unowned fill copy 0x34175e0 1.55 ms/f), R05 + PKG-I critics running. Helper fix round hfr_1210 started (GPU side). Train 5a hands back after its gate; 5b = own lane.

- [ ] 12-10 03:15 coord (owner: coord): ATN went to bed (~03:15), TV on. ATN's word: 'Whenever you finish the CPU stuffs, start the b11' -> b11 starts on coord's own call once the pre-b11 CPU code (c11b, c15, c16c, c17a2, v2, v3 follow-up, R-1546 test fix, train 5b / 6a / 6b, SQ0 control build, PKG-H / PKG-I / R17 / R10 / R-1660 code if ready) is merged, the final DLL is stamped, the G-1546 address file is re-frozen on it, and G0 + rehearsal give the End Turn positions. Fresh backups first; Steam OK; trim; Monitor the run. Admin-only steps (e.g. a heap-tracing task for R-1659) wait for ATN's morning. sea1 in the last ride only if b11 says so. Fable use unchanged (12-09 07:25 rule). Keep-awake requested (session_idle).

- [ ] 12-10 03:55 coord (owner: coord): overnight progress. DONE + pushed: R-1546 35ae3e400 (2 reviews APPROVE, selftest 2 PASS), c15 0f15f80bf (2^32 ALL PASS; reviews running; credit + MIT text in zips = add-on commit), v2 8754a2069 (37/37; reviews running), v3 2abf82005 (both re-checks APPROVE; small follow-up commit running), helper fix round hfr_1210 9b1885c59 (reviews running, GPU smoke queued). Train 5a = de92519d3 (c9b + c10 + c16b); 5b (R-1546 + c13dr0, then c16c / c15) running. Designs: R17 code r17c running, R10 code r10c running; R05 Pack Warm + PKG-I in Fable re-checks after round 2; SPF + fill copy (R-1660, after b11) + leak in fix rounds / re-checks. INCIDENT: a fix-round python edit truncated d_pkgh5_1210.md; recovered from the agent transcript (8e7966b1); file-safety rule added to brief_pkgdesign_1210.md. ATN morning Qs: SPF steps-vs-fps trade (pick Off + numbers), Q-I2 31-thread census start (pick no for now). Build slots are the bottleneck (reviews waited 36 min).

- [ ] 12-10 04:22 coord (owner: coord): reviews + design rounds. APPROVED (both reviews): v2 8754a2069 (test-only follow-up running, then train 6a), c15 0f15f80bf (zip blocker = CORE-MATH licence + About credit: lane c15lic running), helper hfr 9b1885c59 (fix round 2: whole-room copy on growth, row-test warning, smoke bars + WAIT_ON picture arm, Divinity builds). v3 follow-up 8bb01d795 READY for 6a (61 / 61). Train 5a green on origin; 5b running. B-FMA bench ready (~7 min, quiet window). Designs: PKG-I round 4 b015abae -> lane T lt6 + Fable re-check; Pack Warm round 3 b59b048f -> Opus + Sonnet re-checks (lane P after R10's helper); leak round 3 (soak cap: line b is slower, -Soak 24 or a cheaper valid window); fill copy fix 2 (trace site needs its own row / key / group, multiply modelled, MXCSR); SPF fix 2 63b1eb86 -> Fable re-check. Lane T round 6 lt6 started (R10 UCPY, R05 FW0 gate, PKG-I). ATN morning Qs: SPF test size (a 2 starts / b 20 starts 2.2 h / c 68 starts; pick a), fps-falls case (pick ask), Q-I2 (pick no).

- [ ] 12-10 05:52 coord (owner: coord): pre-b11 CPU code. READY for train 6b: v2 e4d1d4d30 + v3 8bb01d795 + r17c 76eb1aab9 + c15lic 957ad9cac went into 6a (6a merged to 0b881e640, detached checks running). Code DONE + in review: c11b 4877f417e (gate 0 fail, mutants 13 / 14), R10 r10c 8643204f1 / 570bc281d (gate 0 fail, mutants 33 / 34). c17a2 572924242 re-reviews both APPROVE -> tiny test + comment commit (gate running). c-512S gate running. Still coding: c16c x87 follow-up, PKG-I pkgic, Pack Warm lane P h5p (on R10's helper). Helper hfr merged to helper_ab_1201 (GPU smoke PASS); Divinity OS:EE + DOS2:DE add-on builds exit 0. Lane T round 7 carries in coord_/lt7_carries_1210.md (10 items). Then: quiet window (R10 lab, Pack Warm lab, B-FMA, v2 bench), G0 + rehearsal (PerfFixCensus=1), c16p pins, stamp, G-1546 re-freeze, backups, b11. ATN morning Qs unchanged: SPF test size (pick a), Q-I2 (pick no).

- [ ] 12-10 07:15 coord (owner: coord): train 6a GREEN + PUSHED (origin train_1209 0b881e640: v3, v2, c17a1, r17c, c15lic, Scenery / Vegetation Pool rows). Train 6b running (c17a2 aac7e7e14, c11b 4877f417e, c16c 91c7a46a5; R10 skipped). Quiet window qw_1210 07:06-07:14: R10 lab L-1 FAIL by 0.13 ns in 1 of 4 cells -> R10 PARKS (tell ATN); Pack Warm lab INVALID (model's cache flush did not run; lane P fixing the model; code APPROVED by both reviews); v2 bench PASS (1-thread cell void on A/A, ours below both game measures); PKG-I S-1 PASS (same 1-thread note); B-FMA INVALID on clock drift 3.6 % -> re-run next quiet window. PKG-I code done (1397b68e0, reviews running); c-512S follow-up running (AVX2-off rule, A/B/A gate time, fold recipe); c16c finding for c16p: a denormal touch in our init (crash only with the denormal exception unmasked). Next: 6c (c-512S, PKG-I, Pack Warm after its lab), lane T round 7, G0 + rehearsal, c16p pins, stamp, re-freeze, backups, b11.

- [ ] 12-10 08:51 coord (owner: coord): train 6b GREEN + PUSHED (origin train_1209 f1abc04d3: c17a2, c11b, c16c, r10c kept off; both reviews of the train's own changes APPROVE). Train 6c running (c-512S 3a387f928, PKG-I b70186cff, Pack Warm b693eb7f2 off by default, 6b review fixes). c12c being finished (lane c12c2_1210, Opus xHigh) -> train 6d = the b11 DLL. B-FMA re-run VALID: both FMA cores fail -> c-FMA not built. Pack Warm misses b11 (lab model vs design 4.1's 4 instances per record; G0 samples the game's line, PackWarmSample=2798). FABLE LIMIT used up until Dec 17: Fable slots on Opus xHigh (two takeovers done). Lane T round 7 done: b11 58 starts / ~435 min after drops + T1; P7 applied, other trims kept (ATN's asks / rules). Zombie test processes hold ~14 GB commit (reboot frees). Next: 6c push, c12c reviews, 6d, G0 + rehearsal (census + sample), c16p pins, control DLLs (SQ0, PBW), stamp, G-1546 re-freeze, backups, b11. ATN Qs: Fable reset now or Opus until Dec 17; SPF test size (pick a); Q-I2 (pick no).

- [ ] 12-10 09:50 coord (owner: coord): PAUSED for ATN's morning call. ATN 09:45: Fable-planned work WAITS for his Fable reset (he uses it later), no more Opus stand-ins; non-Fable GPU / CPU work may go on; whether the CPU path (6d -> G0 -> b11) goes on now is his call after the report. STATE when paused: c12c2 2fe70f071 DONE on Opus after the Fable limit (gate 0 fail, reviews rvc12c2o APPROVE 0/1/4 + rvc12c2s APPROVE MUST = fold list names the 6c conflicts, mutants 11 / 11; ask ATN keep or redo on Fable). Train 6d NOT started (recipe: merge c12c2 onto train ad078a6e1, keep-both conflicts cpu_isa.hpp / los_lanes_test.cpp:772 / elf_sites_test.cpp:971, page fit re-run (expect 0xe8b of 0xf40), git revert 710b56ff9 (PrefetchLines fold, untimed codegen change), regen + selftest + gate with tests in its own build dir (zombie lock) + add-ons + G-1546 diff; Opus High). Lane T lt7 DONE: lt7_1210\g0_job.ps1 beb5a89b (7 starts / 56 min / 3.9 GB), 6c staged (plugin 9c79ab5d; old stage gbo_1207\stage_backup_20261210_092832_g0_6c), b11_1209 b01d80cb (SMK after SOAKB). BLOCKER for every probe start: collide_d0.py A13 hits tests\soldier_pool_test.cpp:72-73 (LOCK_SLOT / UNLOCK_SLOT written into the test's fake image only; the DLL never touches them) -> coord fix: a file under tests\ = host test, '# info' line, no hit. Carries: rvc12c2s S1 no-SSE4.1 branch has no mutant (known-unkilled; static_asserts cover the bit); S2 b11 L-1 'granted < 13 of 13' or atan2_lrint off = STOP (tell lane T); NITs after b11 (stale comments main.cpp:202-204 + game_code.hpp:1826, 2 untested gated paths, FORMS filter run, 16-B align literal, cache-line kernels). GPU chain idle since 05:01 (queue empty). ATN Qs: CPU now or later; keep Opus-made c12c2 + takeovers; c16p (engine code, before b11) waits for Fable or Opus; SPF test size (pick a); Q-I2 (pick no).

- [ ] 12-10 10:15 coord, BEFORE ATN'S PC RESTART (owner: coord): ATN reboots now (frees the 14 GB the zombie test procs hold). ATN decided: Fable effort rule (re-checks + first critics Fable High, xHigh only risky designs, code Medium; one blind High-vs-xHigh test after his reset); Q-I2 NO; SPF test (a) 2 starts; 'chill': b11 may wait; his free weekly reset ends 23:00 tonight, Fable reset later. OPEN with ATN: do the Fable-planned work now on Opus (coord: Opus HIGH for engine code, Opus xHigh + Sonnet High code reviews, Fable review after the reset) or wait; CPU path go (6d -> G0 -> c16p -> control DLLs -> stamp -> re-freeze -> backups -> b11); GPU go (R-1558 reflection reuse code, R-907 merge + proof, R-1590 stage 0a, R-1593 tooling; builds / GPU jobs not during b11). AFTER THE RESTART: 1) CPU Set Setter: one instance, attila64 play-exe rule listed (added 10:14, backup .before_a64_20261210_101404); 2) collide_d0.py: files under tests\ = host test ('# info', no hit), then lane T's G0 dry run again; 3) nothing else was running (no agents; GPU chain idle, restart it only when jobs are queued); state of every lane = the 09:50 entry above.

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
