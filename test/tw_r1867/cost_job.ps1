# R-1867 cost report (opus_r1867_check_1215.md section 3, unchanged by the amendment): Nsight GPU Trace of the harness, 4K,
# RR preset F (HARNESS_RR=6, nvngx_dlssd 310.9.16), HARNESS_DRAWN_GRASS=30 (900 patches), point lights, fog (shadows +
# lights), Light Bounce (paths), reflections and Path-Traced Ambient on. P1 Mega Geometry with HARNESS_DRAWN_GRASS_FLIP=1
# (900 / 899 patches: the layout changes every frame); P2 RENODX_TW_NO_CLUSTERS=1, steady. Per path A (base 66682DF3),
# B (fix 0CECE050), A' (base) interleaved: 6 runs, one exclusive GPU lock (timing runs alone), ngfx's own clocks setting
# (ns_trace_run.py: base clocks, below ATN's 2200 MHz curve; no clock lock of ours). Tables after the lock.
#   powershell -NoProfile -ExecutionPolicy Bypass -File cost_job.ps1 [-FixHelper <build folder> -Scratch <testbin\scratch
#     folder> -Prefix <trace name prefix> -FirstSight -MemoryOld <build folder>] [-TimeoutS <s>]
# R-1867 fix round (12-15 21:0x): -FixHelper / -Scratch as kat_job.ps1's; -Prefix names the traces (<prefix>_<P>_<arm>,
# never over an older run's). -FirstSight adds P1's B3 (the fix, HARNESS_DRAWN_GRASS_FLIP=3: three layouts in turn, so the
# drawn grass's two BLAS versions never hold the frame's and every frame rebuilds; reported, not gated) between B and A'.
# -MemoryOld <the one-version fix build> adds the memory runs after the traces, under the same lock: P1 FLIP=1 without
# Nsight (ns_trace_run.py --plain), old fix, fix, old fix, with nvidia-smi's adapter-wide memory.used every 250 ms (MiB).
# -TimeoutS: the most the lock is waited for (0: no limit); not taken = exit 5, nothing run.
param([string]$FixHelper = 'tw_dlaa_helper_fix', [string]$Scratch = 'r1867_', [string]$Prefix = 'r1867', [switch]$FirstSight,
      [string]$MemoryOld = '', [double]$TimeoutS = 0)
$ErrorActionPreference = 'Stop'
$tw = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw'
$nsight = Join-Path $tw 'nsight'
$root = 'D:\RenoDX_runs\r1867_1215'
$wt = 'D:\Dev\renodx\.claude\worktrees\r1867_1215'
$log = Join-Path $root "cost_$(Get-Date -Format 'yyyyMMdd_HHmmss').log"
function Say([string]$line) { $text = "$(Get-Date -Format 'HH:mm:ss') $line"; $text; [IO.File]::AppendAllText($log, "$text`r`n") }
$env:RENODX_TW_KEEP_FREE_GB = '50'

$folders = @{ base = 'tw_dlaa_helper_base'; fix = $FixHelper }
$placeDlls = Join-Path $PSScriptRoot 'place_dlls.py'
if ($MemoryOld) { $folders.old = $MemoryOld }
$runDirs = @{}
foreach ($arm in $folders.Keys) {
  $runDirs[$arm] = Join-Path $root ('ns_' + ($folders[$arm] -replace '^tw_dlaa_helper_', ''))
  $run = $runDirs[$arm]
  New-Item -ItemType Directory -Force (Join-Path $run 'D3D12') | Out-Null
  $helper = Join-Path $wt "build\$($folders[$arm])"
  # Every staged file through place_dlls.py: the runtime DLLs as hard links to the read-only masters of the 12-15 dedupe
  # where one exists, the rest copies; never Copy-Item -Force onto a name that may be a link (round 2 review SHOULD 3).
  & python -I $placeDlls (Join-Path $run 'D3D12') 'D:\Dev\renodx\build\tw_rt_harness\D3D12\D3D12Core.dll' | ForEach-Object { Say $_ }
  if ($LASTEXITCODE -ne 0) { Say "place_dlls.py failed: stop"; exit 3 }
  & python -I $placeDlls $run (Join-Path $tw "testbin\scratch\$Scratch\bin\tw_rt_harness.exe") (Join-Path $helper 'renodx-tw-dlaa64.exe') `
    'D:\Dev\renodx\build\tw_rt_harness\nvngx_dlss.dll' 'C:\Users\arshi\Documents\Nvidia(myself)\streamline-sdk-v2.14.16\bin\x64\nvngx_dlssd.dll' `
    @(Get-ChildItem (Join-Path $helper '*.dll') | ForEach-Object { $_.FullName }) | ForEach-Object { Say $_ }
  if ($LASTEXITCODE -ne 0) { Say "place_dlls.py failed: stop"; exit 3 }
  Say "pin $arm helper $((Get-FileHash (Join-Path $run 'renodx-tw-dlaa64.exe') -Algorithm SHA256).Hash.Substring(0, 8)) harness $((Get-FileHash (Join-Path $run 'tw_rt_harness.exe') -Algorithm SHA256).Hash.Substring(0, 8)) dlssd $((Get-FileHash (Join-Path $run 'nvngx_dlssd.dll') -Algorithm SHA256).Hash.Substring(0, 8))"
}

# ns_trace_run.py joins --env as "K=V; " pairs: the last value keeps "; ", so the last one is read with atoi.
$common = @('HARNESS_RR=6', 'HARNESS_PATH_BOUNCES=1', 'HARNESS_PATH_AMBIENT=5', 'RT_EXTRA_TRACE_FLAGS=131840')
$paths = @{ P1 = @('HARNESS_DRAWN_GRASS_FLIP=1'); P2 = @('RENODX_TW_NO_CLUSTERS=1') }
# tag, arm, the path's environment replaced (B3: three layouts).
$p1 = @(@('A', 'base', $null), @('B', 'fix', $null))
if ($FirstSight) { $p1 += , @('B3', 'fix', @('HARNESS_DRAWN_GRASS_FLIP=3')) }
$p1 += , @('A2', 'base', $null)
$arms = @{ P1 = $p1; P2 = @(@('A', 'base', $null), @('B', 'fix', $null), @('A2', 'base', $null)) }
$traces = @()
Import-Module (Join-Path $tw 'lab\GpuLock.psm1') -Force
try {
  $record = Enter-GpuLock -Script $PSCommandPath -Note "$Prefix cost report (Nsight GPU Traces, 4K, timing)" -Busy -BusyExclude $root -TimeoutS $TimeoutS
} catch {
  Say "GPU lock not taken within $TimeoutS s: nothing run ($($_.Exception.Message))"
  exit 5
}
Say "lock: $record"
try {
  foreach ($path in @('P1', 'P2')) {
    foreach ($arm_row in $arms[$path]) {
      $tag, $arm, $pathEnv = $arm_row
      $name = "${Prefix}_${path}_$tag"
      $out = Join-Path $nsight "runs\$name"
      New-Item -ItemType Directory -Force $out | Out-Null
      $envs = $common + $(if ($pathEnv) { $pathEnv } else { $paths[$path] }) + @('HARNESS_DRAWN_GRASS=30')
      $start = Get-Date
      $ErrorActionPreference = 'Continue'
      & python -I (Join-Path $nsight 'ns_trace_run.py') --run-dir $runDirs[$arm] --exe tw_rt_harness.exe --out $out --name $name `
        --frames 3000 --harness-args '1 4211' --submits 96 --warmup 6 --env @envs 2>&1 | ForEach-Object { [IO.File]::AppendAllText((Join-Path $out 'run.txt'), "$_`r`n") }
      $code = $LASTEXITCODE
      $ErrorActionPreference = 'Stop'
      Say "$name ($arm) exit $code in $([math]::Round(((Get-Date) - $start).TotalSeconds, 1)) s"
      $traces += , @($name, $arm, (Join-Path $out "$name.ngfx-gputrace"), $code)
    }
  }
  if ($MemoryOld) {
    # Adapter-wide memory (never the per-process counter: it keeps shared textures), the old one-version fix against this
    # fix, the same P1 FLIP=1 scene without Nsight.
    $memory = Join-Path $root "mem_$(Get-Date -Format 'yyyyMMdd_HHmmss')"
    New-Item -ItemType Directory -Force $memory | Out-Null
    foreach ($arm_row in @(@('old1', 'old'), @('fix', 'fix'), @('old2', 'old'))) {
      $tag, $arm = $arm_row
      $samples = Join-Path $memory "$tag.csv"
      $smi = Start-Process nvidia-smi -ArgumentList '--query-gpu=timestamp,memory.used', '--format=csv,noheader,nounits', '-lms', '250' `
        -RedirectStandardOutput $samples -WindowStyle Hidden -PassThru
      Start-Sleep -Seconds 3  # the idle line before the launch
      $envs = $common + $paths.P1 + @('HARNESS_DRAWN_GRASS=30')
      $ErrorActionPreference = 'Continue'
      & python -I (Join-Path $nsight 'ns_trace_run.py') --run-dir $runDirs[$arm] --exe tw_rt_harness.exe --out $memory --name $tag `
        --frames 3000 --harness-args '1 4211' --plain 16 --env @envs 2>&1 | ForEach-Object { [IO.File]::AppendAllText((Join-Path $memory 'run.txt'), "$_`r`n") }
      $code = $LASTEXITCODE
      $ErrorActionPreference = 'Stop'
      Start-Sleep -Seconds 3  # the idle line after the end
      Stop-Process -Id $smi.Id -Force -ErrorAction SilentlyContinue
      Say "memory $tag ($arm) exit $code"
    }
  }
} finally {
  Exit-GpuLock -Record $record
  Say 'lock released'
}
foreach ($t in $traces) {
  $name, $arm, $trace, $code = $t
  if ($code -ne 0 -or -not (Test-Path $trace)) { Say "${name}: no table (exit $code)"; continue }
  $ErrorActionPreference = 'Continue'
  & python -I (Join-Path $nsight 'gpu_trace_table.py') $trace --helper-dir (Join-Path $wt "build\$($folders[$arm])") --csv (Join-Path (Split-Path $trace) 'table.csv') 2>&1 |
    ForEach-Object { [IO.File]::AppendAllText((Join-Path (Split-Path $trace) 'table.txt'), "$_`r`n") }
  $ErrorActionPreference = 'Stop'
  Say "$name table exit ${LASTEXITCODE}: $((Get-Item $trace).Length / 1MB) MB trace"
}
Say 'done'
