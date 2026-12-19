# R-1867 round 3 gate chain (12-15): the final build's KATs, then its cost job, for a quiet PC (no game, no other GPU job).
# 1. kat_job.ps1 -Cache (shared GPU lock, 4K, correctness): the frozen judge via judge_pinned.py and the cache judge
#    (pinned: $CacheJudgeSha8, the version Opus diff-checked; another one refuses before any run).
# 2. Only when both judges show 0 FAIL and 0 INVALID: cost_job.ps1 -FirstSight (exclusive GPU lock, 4K, timing alone; the
#    lock waited for up to -TimeoutS, else nothing runs), then cost_table.py into D:\RenoDX_runs\r1867_1215\<prefix>table.txt.
#   powershell -NoProfile -ExecutionPolicy Bypass -File gate_chain.ps1 [-FixHelper <build folder>] [-FixPin <sha8>]
#     [-Prefix <new trace prefix>] [-TimeoutS <s>]
# Merge requirement (r1867_fix_1215.md 10.3, MUST 2): both steps on the fix build, step 1 at SUMMARY 0 FAIL, 0 INVALID
# for both judges and step 2's table passing the unchanged gate (P1 and P2 scene build B <= A + max(0.10 ms, 2 sigma),
# total B <= A + 2 sigma; cost_table.py's gate column).
# Log: D:\RenoDX_runs\r1867_1215\chain_<stamp>.log (UTF-8). Exit 0 = both steps ran and all 8 gate rows PASS, 1 = a
# judge not clean (no cost job), 2 = cost_table.py failed, not 8 gate rows (P1 and P2, 4 each) or a gate row FAILs (no
# merge), 3 = refused (no pin, the cache judge not the pinned one, the prefix taken, the lock not free), 4 = no KAT folder.
param([string]$FixHelper = 'tw_dlaa_helper_fix4', [string]$FixPin = '40A57749', [string]$Prefix = 'r1867h_', [double]$TimeoutS = 240)
$ErrorActionPreference = 'Stop'
$CacheJudgeSha8 = 'A5B5B52B'
$root = 'D:\RenoDX_runs\r1867_1215'
$runs = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\nsight\runs'
$log = Join-Path $root "chain_$(Get-Date -Format 'yyyyMMdd_HHmmss').log"
function Say([string]$line) { $text = "$(Get-Date -Format 'HH:mm:ss') $line"; $text; [IO.File]::AppendAllText($log, "$text`r`n") }
function Step([string]$script, [hashtable]$arguments) {
  $ErrorActionPreference = 'Continue'
  & (Join-Path $PSScriptRoot $script) @arguments | ForEach-Object { [IO.File]::AppendAllText($log, "$_`r`n") }
  $code = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  return $code
}
if (-not $FixPin) { Say 'no -FixPin: stop'; exit 3 }
$cacheSha = (Get-FileHash (Join-Path $PSScriptRoot 'kat_r1867_cache_judge.py') -Algorithm SHA256).Hash.Substring(0, 8)
if ($cacheSha -ne $CacheJudgeSha8) { Say "cache judge $cacheSha is not the pinned ${CacheJudgeSha8}: stop"; exit 3 }
if (Get-ChildItem $runs -Directory | Where-Object { $_.Name -like "${Prefix}_*" }) { Say "traces named $Prefix exist: pick a new -Prefix"; exit 3 }
$started = Get-Date
Say "KATs: $FixHelper $FixPin"
$code = Step 'kat_job.ps1' @{ FixHelper = $FixHelper; FixPin = $FixPin; Scratch = 'r1867g_'; Cache = $true }
$kat = Get-ChildItem $root -Directory | Where-Object { $_.Name -like 'kat_*' -and $_.CreationTime -ge $started } | Sort-Object CreationTime | Select-Object -Last 1
if (-not $kat) { Say "kat_job.ps1 exit ${code}: no KAT folder"; exit 4 }
$frozen = @(Get-Content (Join-Path $kat.FullName 'judge.txt') -ErrorAction SilentlyContinue | Where-Object { $_ -like 'SUMMARY *' }) | Select-Object -Last 1
$cache = @(Get-Content (Join-Path $kat.FullName 'cache_judge.txt') -ErrorAction SilentlyContinue | Where-Object { $_ -like 'SUMMARY *' }) | Select-Object -Last 1
Say "$($kat.Name): frozen judge '$frozen'; cache judge '$cache'"
if ($frozen -notlike 'SUMMARY 0 FAIL, 0 INVALID,*' -or $cache -notlike 'SUMMARY 0 FAIL, 0 INVALID,*') { Say 'a judge is not clean: no cost job'; exit 1 }
Say "cost job: $Prefix (exclusive lock, waited for up to $TimeoutS s)"
$code = Step 'cost_job.ps1' @{ FixHelper = $FixHelper; Scratch = 'r1867g_'; Prefix = $Prefix; FirstSight = $true; TimeoutS = $TimeoutS }
if ($code -eq 5) { Say 'cost_job.ps1: the exclusive lock was not free in time, nothing ran (exit 5)'; exit 3 }
$table = Join-Path $root "${Prefix}table.txt"
& python -I (Join-Path $PSScriptRoot 'cost_table.py') $runs $Prefix | Out-File -Encoding utf8 $table
$tableCode = $LASTEXITCODE
$gate = @(Get-Content $table | Where-Object { $_ -match '\s(PASS|FAIL)\b' })
$gate | ForEach-Object { Say $_ }
Say "done: $($kat.FullName), $table"
if ($tableCode -ne 0 -or $gate.Count -ne 8 -or ($gate -match '\sFAIL\b')) { Say "cost gate: $(@($gate -match '\sFAIL\b').Count) FAIL of $($gate.Count) rows: no merge (MUST 2)"; exit 2 }
Say "cost gate: $($gate.Count) rows PASS; with step 1 clean, the merge requirement holds"
