# NVIDIA's ray tracing validation in the helper (dlaa_helper\rt_validation.hpp): plays recordings on the graphics card with it, untimed, and
# judges their logs (judge.py). It looks at structure builds and at DispatchRays, never at ray queries. Clusters' arguments: NVIDIA says so
# [NV: RTXMG DEBUGGING.md:41], driver 595.79 is silent about them; judge.py says which holds for the driver that played. A run without a
# message means something only beside its planted faults, so the first recording is also played with those.
# -Helper: the folder of a recorder build (RENODX_TW_RECORDER_BUILD=1, build.ps1) with D3D12\ beside it. -Recordings: recording folders, a ;
# between two. -Base: the folder of such a build of the code before a change: the play without the switch must give its bytes.
# -Out: the plays' folder. -Hard: the most seconds a play. A play that ended well with the same helper, recording and driver is not repeated (its
# played.txt); -JudgeOnly plays none; -Only: the rows to play, a comma between two, the others stay as they were played.
# Never beside a timing, a GPU Trace, Aftermath or D3D12's GPU-based validation.
param([string]$Helper, [string]$Recordings, [string]$Base = '', [string]$Out = '', [int]$Hard = 300, [double]$NeedVramGb = 17, [double]$NeedRamGb = 14,
      [switch]$JudgeOnly, [string]$Only = '')
$ErrorActionPreference = 'Stop'
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ray_validation' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$on = @{ RENODX_TW_RT_VALIDATION = '1' }
# D3D12's debug layer watches the planted builds' first run.
$rows = @(
  @{ Name = 'layer_blas'; Words = $on + @{ RENODX_TW_TEST_RT_FAULT = 'blas'; RENODX_TW_D3D12_DEBUG = '1' } }
  @{ Name = 'layer_clas'; Words = $on + @{ RENODX_TW_TEST_RT_FAULT = 'clas'; RENODX_TW_D3D12_DEBUG = '1' } }
  @{ Name = 'on'; Words = $on }
  @{ Name = 'blas'; Words = $on + @{ RENODX_TW_TEST_RT_FAULT = 'blas' } }
  @{ Name = 'clas'; Words = $on + @{ RENODX_TW_TEST_RT_FAULT = 'clas' } }
  @{ Name = 'blas_off'; Words = @{ RENODX_TW_TEST_RT_FAULT = 'blas' } }
  @{ Name = 'late'; Words = @{ RENODX_TW_RT_VALIDATION = 'late' } }
  @{ Name = 'off'; Words = @{} }
)
if ($Base -ne '') {
  $rows += @{ Name = 'base'; Words = @{}; Helper = $Base }
  $rows += @{ Name = 'base2'; Words = @{}; Helper = $Base }
}
$folders = @($Recordings -split ';' | Where-Object { $_ })
foreach ($row in $rows) { $row.Recording = $folders[0] }
for ($i = 1; $i -lt $folders.Count; ++$i) { $rows += @{ Name = "on_$i"; Words = $on; Recording = $folders[$i] } }
$asked = @($Only -split ',' | Where-Object { $_ })
if ($unknown = @($asked | Where-Object { $_ -notin $rows.Name })) { throw "no such row: $unknown" }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$locked = Test-Path -LiteralPath $lockModule
$driver = "$(nvidia-smi.exe --query-gpu=driver_version --format=csv,noheader | Select-Object -First 1)".Trim()
if ($driver -notmatch '^\d+\.\d+$') { throw "nvidia-smi names no driver: $driver" }
if ($locked) { Import-Module $lockModule -Force }
foreach ($row in $(if ($JudgeOnly) { @() } elseif ($asked) { $rows | Where-Object { $_.Name -in $asked } } else { $rows })) {
  $dump = Join-Path $Out $row.Name
  $folder = $(if ($row.Helper) { $row.Helper } else { $Helper })
  $played = "$((Get-FileHash -LiteralPath "$folder\renodx-tw-dlaa64.exe" -Algorithm SHA256).Hash) $($row.Recording) driver $driver"
  if ((Test-Path -LiteralPath "$dump\played.txt") -and (Get-Content -LiteralPath "$dump\played.txt" -TotalCount 1) -eq $played) { "$($row.Name): there already"; continue }
  if (Test-Path -LiteralPath $dump) { Remove-Item -LiteralPath $dump -Recurse -Force }
  New-Item -ItemType Directory -Force -Path $dump | Out-Null
  $words = $row.Words + @{ RENODX_TW_PLAY_OUTPUTS = 'hash'; RENODX_TW_PLAY_FRAME_OFFSET = '0' }
  $record = $null
  if ($locked) {
    $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_ray_validation $($row.Name) (GPU), untimed, limit $Hard s" -Kind shared -Busy -SettleS 0 `
      -TimeoutS 50000 -NeedVramGb $NeedVramGb -NeedRamGb $NeedRamGb
  }
  try {
    if (Get-Process attila64, Attila -ErrorAction SilentlyContinue | Where-Object { $_.Path -notmatch 'testbin' }) { throw 'a game runs: not played' }
    foreach ($word in $words.Keys) { [Environment]::SetEnvironmentVariable($word, $words[$word]) }
    $process = Start-Process -FilePath "$folder\renodx-tw-dlaa64.exe" -WorkingDirectory $folder -ArgumentList '0', 'play', "`"$($row.Recording)`"", "`"$dump`"", '--no-dred' `
      -NoNewWindow -PassThru -RedirectStandardOutput "$dump\out.txt" -RedirectStandardError "$dump\err.txt"
    $null = $process.Handle  # its exit code stays readable
    if (-not $process.WaitForExit($Hard * 1000)) {
      $process.Kill()
      throw "$($row.Name): over $Hard s, stopped"
    }
    "$($row.Name): exit $($process.ExitCode)"
    # A lost card (the player: exit 1, or no complete.txt) or a crash at the scene's end stops the whole test: the next play could reset the
    # card under other jobs again.
    if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath "$dump\complete.txt")) { throw "$($row.Name): exit $($process.ExitCode), not played to its end: its log says why" }
    Set-Content -LiteralPath "$dump\played.txt" -Value $played -Encoding utf8
  } finally {
    foreach ($word in $words.Keys) { [Environment]::SetEnvironmentVariable($word, $null) }
    if ($record) { Exit-GpuLock -Record $record | Out-Null }
  }
}
& python -I -B -X utf8 "$PSScriptRoot\judge.py" $Out $folders.Count $(if ($Base -ne '') { 'base' })
if ($LASTEXITCODE -ne 0) { throw 'ray validation test failed' }
