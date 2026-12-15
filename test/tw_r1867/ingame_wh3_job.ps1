# R-1867 SHOULD 2 (review_r1867_fix_1215.md): do a real game's drawn grass keys repeat, so the drawn grass's BLAS versions
# refit? TW repacks its per-instance streams when it culls (dlaa_bridge.h), and a non-placed draw's key mixes the stream
# offsets. Attila has no drawn grass (d_r1867_1215.md section 1: its grass is placed rows), so this is WH3: one siege
# benchmark start (a scripted moving camera; WH3's grass A4527F25 is drawn, direct and indirect draws), RT sun shadows + AO
# on, RENODX_TW_NO_CLUSTERS=1 (every grass draw in the units, path (a), as on AMD / Intel; -Clusters: NVIDIA's Mega
# Geometry path (b), only first-sight draws), Record Ray Tracing Profile 30 s from second 20: tw_rt_profile_helper.csv's
# drawn_grass column (this branch's helper) counted.
# The installed add-on stays (WH3 v68, bridge v32; the helper answers v20..v35; its draw keys are HEAD's). This branch's
# helper and its omm-lib.dll go in for the start: a fresh backup right before, restored and hash-checked after (also on a
# failure). run_game.ps1 -Game wh3 does every WH3 pre / post step (wh3_common.ps1: ATN's files, the test ini, logs).
#   powershell -NoProfile -ExecutionPolicy Bypass -File ingame_wh3_job.ps1 [-HelperFolder <build folder>] [-HelperPin <sha8>] [-Clusters]
param([string]$HelperFolder = 'D:\Dev\renodx\.claude\worktrees\r1867_1215\build\tw_dlaa_helper_fix4', [string]$HelperPin = '40A57749',
      [switch]$Clusters)
$ErrorActionPreference = 'Stop'
$game = 'C:\Program Files (x86)\Steam\steamapps\common\Total War WARHAMMER III'
$label = 'r1867_dg_siege' + $(if ($Clusters) { '_mg' } else { '' })
$profileCsv = "C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\wh3_batch3\runs\$label\tw_rt_profile_helper.csv"
$files = @('renodx-tw-dlaa64.exe', 'omm-lib.dll')
$backup = "D:\RenoDX_runs\r1867_1215\wh3_backup_$(Get-Date -Format 'yyyyMMdd_HHmmss')"
$pin = (Get-FileHash (Join-Path $HelperFolder 'renodx-tw-dlaa64.exe')).Hash.Substring(0, 8)
if ($pin -ne $HelperPin) { "helper $pin is not ${HelperPin}: stop"; exit 3 }
if (Get-Process -Name 'Warhammer3', 'renodx-tw-dlaa64' -ErrorAction SilentlyContinue | Where-Object { $_.Threads.Count -gt 0 }) { 'a game or helper runs: stop'; exit 2 }
# Copy-Item -Force writes THROUGH a hard link into its master (round 2 review SHOULD 3): the game's files must be plain.
$links = & python -I -c 'import os, sys; print(max(os.stat(p).st_nlink for p in sys.argv[1:]))' @($files | ForEach-Object { Join-Path $game $_ })
if ([int]$links -ne 1) { "a game file to swap is a hard link ($links links): stop"; exit 3 }
New-Item -ItemType Directory $backup | Out-Null
$before = @{}
foreach ($file in $files) {
  Copy-Item (Join-Path $game $file) $backup
  $before[$file] = (Get-FileHash (Join-Path $game $file)).Hash
}
"backup $backup; helper $pin in for the start"
$started = Get-Date
try {
  foreach ($file in $files) { Copy-Item (Join-Path $HelperFolder $file) $game -Force }
  # In this process, as wh3_batch5\p7_r2.ps1 calls it (the start arguments' quotes stay whole; no native argument passing).
  $runArgs = @{ Game = 'wh3'; Benchmark = 'game_startup_mode battle_benchmark "script/benchmarks/siege_benchmark/siege_benchmark.xml"'
                FirstFrames = 120; Seconds = 64; Profile = 20; Ini = 'renodx-preset1:RayTracedSunShadows=1,renodx-preset1:RayTracedAmbientOcclusion=1' }
  if (-not $Clusters) { $runArgs.Env = 'RENODX_TW_NO_CLUSTERS=1' }
  $ErrorActionPreference = 'Continue'
  & 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\test_scripts\run_game.ps1' $label @runArgs
  $ErrorActionPreference = 'Stop'
} finally {
  # The helper quits with the game: its exe is free once it is gone.
  for ($waited = 0; $waited -lt 60 -and (Get-Process -Name 'renodx-tw-dlaa64' -ErrorAction SilentlyContinue | Where-Object { $_.Threads.Count -gt 0 }); $waited++) { Start-Sleep 1 }
  # Each file on its own: one failure never keeps the other from going back; every failure is named.
  $failed = @()
  foreach ($file in $files) {
    try {
      Copy-Item (Join-Path $backup $file) $game -Force -ErrorAction Stop
      if ((Get-FileHash (Join-Path $game $file)).Hash -ne $before[$file]) { $failed += "$file (hash differs)" }
    } catch { $failed += "$file ($($_.Exception.Message))" }
  }
  if ($failed) { "NOT RESTORED from ${backup}: $($failed -join '; ')"; exit 5 }
  'restored: ' + ($files -join ', ')
}
if (-not (Test-Path $profileCsv) -or (Get-Item $profileCsv).LastWriteTime -lt $started) { "INVALID $label`: no $profileCsv written by this start (the profile did not run)"; exit 4 }
# The verdict (r1867_ingame_check_1215.md "Reading it", set before data). Trace requests only: bounce / reflections lines
# have no scene; a trace not recorded leaves the field empty.
$rows = @(Import-Csv $profileCsv | Where-Object { $_.kind -eq 'trace' })
$problems = @()
if (-not $rows -or $rows[0].PSObject.Properties.Name -notcontains 'drawn_grass') { $problems += 'no trace row or no drawn_grass column' }
$words = @($rows | ForEach-Object { $_.drawn_grass } | Where-Object { $_ })
$odd = @($words | Where-Object { @('refitted', 'rebuilt', 'none') -notcontains $_ } | Select-Object -Unique)
if ($odd) { $problems += "words $($odd -join ', ')" }
$drawn = @($words | Where-Object { $_ -ne 'none' })
$rebuilt = @($drawn | Where-Object { $_ -eq 'rebuilt' }).Count
$clustered = @($rows | Where-Object { $_.clusters -and $_.clusters -ne '0' }).Count
if ($Clusters -and $clustered -eq 0) { $problems += 'no trace row with clusters (not path (b))' }
if (-not $Clusters -and $clustered -ne 0) { $problems += "$clustered trace rows with clusters (not path (a))" }
if (-not $Clusters -and $drawn.Count -lt 310) { $problems += "$($drawn.Count) traces with drawn grass (want >= 310)" }
$counts = $words | Group-Object | ForEach-Object { "$($_.Name) $($_.Count)" }
$line = "DRAWN GRASS $label`: $($words.Count) traces: $($counts -join ', '); rebuilt $rebuilt of $($drawn.Count) with drawn grass"
if ($problems) { "INVALID $line; $($problems -join '; ')"; exit 6 }
if ($Clusters) { "REPORT $line, of $($rows.Count) trace rows (path (b): first-sight draws only, no bar)"; exit 0 }
$share = 100.0 * $rebuilt / $drawn.Count
$sixths = @(0..5 | ForEach-Object {
    $part = @($drawn[[int][math]::Floor($drawn.Count * $_ / 6)..([int][math]::Floor($drawn.Count * ($_ + 1) / 6) - 1)])
    100.0 * @($part | Where-Object { $_ -eq 'rebuilt' }).Count / $part.Count })
$verdict = if ($share -ge 50) { 'CHURN' } elseif ($share -le 10 -and -not @($sixths | Where-Object { $_ -gt 10 })) { 'REPEAT' } else { 'REVIEW' }
"$verdict $line ($([math]::Round($share, 1)) %; by sixth $(($sixths | ForEach-Object { "$([math]::Round($_, 1))" }) -join ' / ') %)"
