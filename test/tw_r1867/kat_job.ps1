# R-1867 rerun 12-15 (opus_r1867_amend_check_1215.md section 5): K1p' 4 runs, B2a 12 (+ up to 18 base), B2b 4 (+ up to
# 4 fix default), one job, one harness, under one shared GPU lock (correctness work, no timing). 4K, RR preset F (HARNESS_RR=6
# in B2; the KAT mode sets its own RR).
#   powershell -NoProfile -ExecutionPolicy Bypass -File kat_job.ps1 [-Only <name,...>] [-FixHelper <build folder> -FixPin <sha8>]
#     [-Scratch <testbin\scratch folder>]
# R-1867 fix round (12-15 21:0x): -FixHelper / -FixPin name a later fix build (run folder run_<its suffix>), judged by the
# frozen judge through judge_pinned.py (only its fix pin set to -FixPin); -Scratch names the staged harness's folder
# (r1867f_: HARNESS_DRAWN_GRASS_FLIP=3 added, every other mode as r1867_'s). KAT P2 (RENODX_TW_NO_CLUSTERS) runs after
# K1p's four, for K1' / K2-K6 on P2 (the drawn grass's versions and the units' BLAS both refit there).
# Run folders D:\RenoDX_runs\r1867_1215\run_base / run_fix (the staged harness, helpers base 66682DF3 / fix 0CECE050, D3D12Core
# and nvngx_dlss from build\tw_rt_harness, nvngx_dlssd 310.9.16 from the Streamline SDK). Outputs in
# D:\RenoDX_runs\r1867_1215\kat_<stamp>\: <run>.txt (harness stdout), <run>_helper.log, probe .rays / .hits, B2's .dig (digests
# only, no raw dumps), job.log (pins, judge sha, one line per run), judge.txt (the frozen judge's verdict).
# The extra runs come from the frozen judge's NEED lines (B2a (iii): 3 base runs at a time up to 12; B2b (2): 1 fix default
# run at a time up to 3).
# R-1867 fix round 2 (12-15 21:4x): -Cache (with -Scratch r1867g_, the KAT frames past G + 4) sets
# RENODX_TW_TEST_DRAWN_GRASS_RELEASE=8 in the KAT runs (logged as job.log's "release switch" line) and runs
# kat_r1867_cache_judge.py after the frozen judge (cache_judge.txt). Every staged file goes through place_dlls.py: the
# runtime DLLs are hard links to the read-only masters of the 12-15 dedupe where one exists, the rest copies, never a
# Copy-Item -Force onto a name that may be a link (it writes through into the master; round 2 review SHOULD 3).
param([string]$Only = '', [string]$FixHelper = 'tw_dlaa_helper_fix', [string]$FixPin = '0CECE050', [string]$Scratch = 'r1867_', [switch]$Cache)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$JudgeSha8 = '3E9AA3C0'
$tw = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw'
$scratch = Join-Path $tw "testbin\scratch\$Scratch"
$root = 'D:\RenoDX_runs\r1867_1215'
$wt = 'D:\Dev\renodx\.claude\worktrees\r1867_1215'
$judge = Join-Path $PSScriptRoot 'kat_r1867_judge.py'
$placeDlls = Join-Path $PSScriptRoot 'place_dlls.py'
$helpers = @{ base = '66682DF3'; fix = $FixPin.ToUpper() }
$folders = @{ base = 'tw_dlaa_helper_base'; fix = $FixHelper }
$runDirs = @{ base = 'run_base'; fix = 'run_' + ($FixHelper -replace '^tw_dlaa_helper_', '') }
# The frozen judge, or (another fix build) the frozen judge with its fix pin set to that build's.
$judgeArgs = if ($helpers.fix -eq '0CECE050') { @($judge) } else { @((Join-Path $PSScriptRoot 'judge_pinned.py'), $helpers.fix) }
$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$out = Join-Path $root "kat_$stamp"
New-Item -ItemType Directory -Force $out | Out-Null
$log = Join-Path $out 'job.log'
function Say([string]$line) { $text = "$(Get-Date -Format 'HH:mm:ss') $line"; $text; [IO.File]::AppendAllText($log, "$text`r`n") }

$sha = (Get-FileHash $judge -Algorithm SHA256).Hash.Substring(0, 8)
if ($sha -ne $JudgeSha8) { Say "judge $sha is not the frozen ${JudgeSha8}: stop"; exit 3 }
Say "judge $sha (frozen)"
foreach ($arm in @('base', 'fix')) {
  $run = Join-Path $root $runDirs[$arm]
  New-Item -ItemType Directory -Force (Join-Path $run 'D3D12') | Out-Null
  $helper = Join-Path $wt "build\$($folders[$arm])"
  & python -I $placeDlls (Join-Path $run 'D3D12') 'D:\Dev\renodx\build\tw_rt_harness\D3D12\D3D12Core.dll' | ForEach-Object { Say $_ }
  if ($LASTEXITCODE -ne 0) { Say "place_dlls.py failed: stop"; exit 3 }
  & python -I $placeDlls $run (Join-Path $scratch 'bin\tw_rt_harness.exe') (Join-Path $helper 'renodx-tw-dlaa64.exe') 'D:\Dev\renodx\build\tw_rt_harness\nvngx_dlss.dll' `
    'C:\Users\arshi\Documents\Nvidia(myself)\streamline-sdk-v2.14.16\bin\x64\nvngx_dlssd.dll' `
    @(Get-ChildItem (Join-Path $helper '*.dll') | ForEach-Object { $_.FullName }) | ForEach-Object { Say $_ }
  if ($LASTEXITCODE -ne 0) { Say "place_dlls.py failed: stop"; exit 3 }
  $hsha = (Get-FileHash (Join-Path $run 'renodx-tw-dlaa64.exe') -Algorithm SHA256).Hash.Substring(0, 8)
  Say "pin $arm helper $hsha harness $((Get-FileHash (Join-Path $run 'tw_rt_harness.exe') -Algorithm SHA256).Hash.Substring(0, 8)) dlssd $((Get-FileHash (Join-Path $run 'nvngx_dlssd.dll') -Algorithm SHA256).Hash.Substring(0, 8))"
  if ($hsha -ne $helpers[$arm]) { Say "$arm helper $hsha is not $($helpers[$arm]): stop"; exit 3 }
}

function B2([string]$name, [string]$arm, [string]$path, [bool]$grass) {
  $envs = @('HARNESS_FAR_CARDS=2', 'HARNESS_SMOKE_STRESS=64', 'HARNESS_RR=6', "HARNESS_FIRST_HIT=$out\$name", "HARNESS_DUMP=$out\$name", 'HARNESS_DUMP_DIGEST=1')
  $envs += $(if ($path -eq 'P1') { 'HARNESS_COMPACT_FIELD=2' } else { 'RENODX_TW_NO_CLUSTERS=1' })
  if (-not $grass) { $envs += 'HARNESS_NO_GRASS_CARD=1' }
  return , @($name, $arm, '8', $envs)
}

# name, arm, harness args, environment; in this order (K1p': base P1, fix P1, base + PTLAS, fix + PTLAS; B2a per path base,
# fix x3; B2b in B2a's job).
$runs = @(
  @('kat_base_P1', 'base', '', @("HARNESS_KAT_R1867=$out\kat_base_P1")),
  @('kat_fix_P1', 'fix', '', @("HARNESS_KAT_R1867=$out\kat_fix_P1")),
  @('kat_base_P1_ptlas', 'base', '', @("HARNESS_KAT_R1867=$out\kat_base_P1_ptlas", 'RENODX_TW_PTLAS=1')),
  @('kat_fix_P1_ptlas', 'fix', '', @("HARNESS_KAT_R1867=$out\kat_fix_P1_ptlas", 'RENODX_TW_PTLAS=1')),
  @('kat_base_P2', 'base', '', @("HARNESS_KAT_R1867=$out\kat_base_P2", 'RENODX_TW_NO_CLUSTERS=1')),
  @('kat_fix_P2', 'fix', '', @("HARNESS_KAT_R1867=$out\kat_fix_P2", 'RENODX_TW_NO_CLUSTERS=1'))
)
foreach ($path in @('P1', 'P2')) { foreach ($k in 1..3) { foreach ($arm in @('base', 'fix')) { $runs += , (B2 "b2a_${arm}_${path}_$k" $arm $path $false) } } }
foreach ($path in @('P1', 'P2')) { foreach ($arm in @('base', 'fix')) { $runs += , (B2 "b2b_${arm}_${path}_1" $arm $path $true) } }
if ($Only) { $wanted = Get-PartNames $Only ($runs | ForEach-Object { $_[0] }); $runs = @($runs | Where-Object { $wanted -contains $_[0] }) }
if ($Cache) {
  foreach ($r in $runs) { if ($r[0] -like 'kat_*') { $r[3] += 'RENODX_TW_TEST_DRAWN_GRASS_RELEASE=8' } }
  Say 'release switch RENODX_TW_TEST_DRAWN_GRASS_RELEASE=8 (the KAT runs)'
  Say "cache judge $((Get-FileHash (Join-Path $PSScriptRoot 'kat_r1867_cache_judge.py') -Algorithm SHA256).Hash.Substring(0, 8))"
}

function Run-One($r) {
  $name, $arm, $harness_args, $envs = $r
  $run = Join-Path $root $runDirs[$arm]
  $freeGb = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB
  while ($freeGb -lt 7) { Say "free RAM $([math]::Round($freeGb, 1)) GB < 7: waiting"; Start-Sleep 30; $freeGb = (Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory / 1MB }
  $psi = New-Object System.Diagnostics.ProcessStartInfo
  $psi.FileName = Join-Path $run 'tw_rt_harness.exe'
  $psi.Arguments = $harness_args
  $psi.WorkingDirectory = $run
  $psi.UseShellExecute = $false
  $psi.RedirectStandardOutput = $true
  $psi.RedirectStandardError = $true
  $psi.CreateNoWindow = $true
  foreach ($e in $envs) { $k, $v = $e -split '=', 2; $psi.EnvironmentVariables[$k] = $v }
  $helperLog = Join-Path $run 'renodx-tw-dlaa64.log'
  Remove-Item $helperLog -ErrorAction SilentlyContinue
  $start = Get-Date
  $p = [System.Diagnostics.Process]::Start($psi)
  $stdout = $p.StandardOutput.ReadToEndAsync()
  $stderr = $p.StandardError.ReadToEndAsync()
  if (-not $p.WaitForExit(300000)) {
    Say "$name TIMEOUT (300 s): killed"
    Stop-CardProgram $p  # its helper ends with it
  }
  [IO.File]::WriteAllText((Join-Path $out "$name.txt"), $stdout.Result + $stderr.Result)
  for ($i = 0; $i -lt 20 -and (Test-Path $helperLog); $i++) {
    try {
      $fs = [IO.File]::Open($helperLog, 'Open', 'Read', 'ReadWrite'); $sr = New-Object IO.StreamReader($fs)
      [IO.File]::WriteAllText((Join-Path $out "${name}_helper.log"), $sr.ReadToEnd()); $sr.Close(); break
    } catch { Start-Sleep 1 }
  }
  Say "$name exit $($p.ExitCode) in $([math]::Round(((Get-Date) - $start).TotalSeconds, 1)) s"
  Start-Sleep 2
}

Import-Module (Join-Path $tw 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note "r1867_ rerun K1p' + B2a + B2b ($($runs.Count) runs + NEEDs, 4K, no timing)" -Kind shared -NeedVramGb 10 -NeedRamGb 8
Say "lock: $record"
try {
  foreach ($r in $runs) { Run-One $r }
  if (-not $Only) {
    # The frozen judge's NEED lines: B2a extra base runs, then B2b extra fix default runs, until none is left.
    for ($round = 0; $round -lt 8; $round++) {
      $need = @(& python -I @judgeArgs $out | Where-Object { $_ -match '^NEED ' })
      if (-not $need) { break }
      foreach ($line in $need) {
        Say $line
        $null, $kind, $path, $count = $line -split ' '
        $arm = $kind.Split('_')[1]
        $prefix = "${kind}_${path}_"
        $have = @(Get-ChildItem $out | Where-Object { $_.Name -match "^$prefix\d+\.txt$" }).Count
        foreach ($k in ($have + 1)..($have + [int]$count)) { Run-One (B2 "$prefix$k" $arm $path ($kind -eq 'b2b_fix')) }
      }
    }
  }
} finally {
  Exit-GpuLock -Record $record
  Say 'lock released'
}
& python -I @judgeArgs $out | Tee-Object -FilePath (Join-Path $out 'judge.txt')
if ($Cache) { & python -I (Join-Path $PSScriptRoot 'kat_r1867_cache_judge.py') $helpers.fix $out | Tee-Object -FilePath (Join-Path $out 'cache_judge.txt') }
Say "done: $out"
