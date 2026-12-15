# R-1867 cost report (opus_r1867_check_1215.md section 3, unchanged by the amendment): Nsight GPU Trace of the harness, 4K,
# RR preset F (HARNESS_RR=6, nvngx_dlssd 310.9.16), HARNESS_DRAWN_GRASS=30 (900 patches), point lights, fog (shadows +
# lights), Light Bounce (paths), reflections and Path-Traced Ambient on. P1 Mega Geometry with HARNESS_DRAWN_GRASS_FLIP=1
# (900 / 899 patches: the layout changes every frame); P2 RENODX_TW_NO_CLUSTERS=1, steady. Per path A (base 66682DF3),
# B (fix 0CECE050), A' (base) interleaved: 6 runs, one exclusive GPU lock (timing runs alone), ngfx's own clocks setting
# (ns_trace_run.py: base clocks, below ATN's 2200 MHz curve; no clock lock of ours). Tables after the lock.
#   powershell -NoProfile -ExecutionPolicy Bypass -File cost_job.ps1
$ErrorActionPreference = 'Stop'
$tw = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw'
$nsight = Join-Path $tw 'nsight'
$root = 'D:\RenoDX_runs\r1867_1215'
$wt = 'D:\Dev\renodx\.claude\worktrees\r1867_1215'
$log = Join-Path $root "cost_$(Get-Date -Format 'yyyyMMdd_HHmmss').log"
function Say([string]$line) { $text = "$(Get-Date -Format 'HH:mm:ss') $line"; $text; [IO.File]::AppendAllText($log, "$text`r`n") }
$env:RENODX_TW_KEEP_FREE_GB = '50'

foreach ($arm in @('base', 'fix')) {
  $run = Join-Path $root "ns_$arm"
  New-Item -ItemType Directory -Force (Join-Path $run 'D3D12') | Out-Null
  Copy-Item (Join-Path $tw 'testbin\scratch\r1867_\bin\tw_rt_harness.exe') $run -Force
  Copy-Item 'D:\Dev\renodx\build\tw_rt_harness\D3D12\D3D12Core.dll' (Join-Path $run 'D3D12') -Force
  Copy-Item 'D:\Dev\renodx\build\tw_rt_harness\nvngx_dlss.dll' $run -Force
  Copy-Item 'C:\Users\arshi\Documents\Nvidia(myself)\streamline-sdk-v2.14.16\bin\x64\nvngx_dlssd.dll' $run -Force
  $helper = Join-Path $wt "build\tw_dlaa_helper_$arm"
  Copy-Item (Join-Path $helper 'renodx-tw-dlaa64.exe'), (Join-Path $helper '*.dll') $run -Force
  Say "pin $arm helper $((Get-FileHash (Join-Path $run 'renodx-tw-dlaa64.exe') -Algorithm SHA256).Hash.Substring(0, 8)) harness $((Get-FileHash (Join-Path $run 'tw_rt_harness.exe') -Algorithm SHA256).Hash.Substring(0, 8)) dlssd $((Get-FileHash (Join-Path $run 'nvngx_dlssd.dll') -Algorithm SHA256).Hash.Substring(0, 8))"
}

# ns_trace_run.py joins --env as "K=V; " pairs: the last value keeps "; ", so the last one is read with atoi.
$common = @('HARNESS_RR=6', 'HARNESS_PATH_BOUNCES=1', 'HARNESS_PATH_AMBIENT=5', 'RT_EXTRA_TRACE_FLAGS=131840')
$paths = @{ P1 = @('HARNESS_DRAWN_GRASS_FLIP=1'); P2 = @('RENODX_TW_NO_CLUSTERS=1') }
$traces = @()
Import-Module (Join-Path $tw 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'r1867_ cost report (6 Nsight GPU Traces, 4K, timing)' -Busy -BusyExclude $root
Say "lock: $record"
try {
  foreach ($path in @('P1', 'P2')) {
    foreach ($pair in @(@('A', 'base'), @('B', 'fix'), @('A2', 'base'))) {
      $tag, $arm = $pair
      $name = "r1867_${path}_$tag"
      $out = Join-Path $nsight "runs\$name"
      New-Item -ItemType Directory -Force $out | Out-Null
      $envs = $common + $paths[$path] + @('HARNESS_DRAWN_GRASS=30')
      $start = Get-Date
      $ErrorActionPreference = 'Continue'
      & python -I (Join-Path $nsight 'ns_trace_run.py') --run-dir (Join-Path $root "ns_$arm") --exe tw_rt_harness.exe --out $out --name $name `
        --frames 3000 --harness-args '1 4211' --submits 96 --warmup 6 --env @envs 2>&1 | ForEach-Object { [IO.File]::AppendAllText((Join-Path $out 'run.txt'), "$_`r`n") }
      $code = $LASTEXITCODE
      $ErrorActionPreference = 'Stop'
      Say "$name ($arm) exit $code in $([math]::Round(((Get-Date) - $start).TotalSeconds, 1)) s"
      $traces += , @($name, $arm, (Join-Path $out "$name.ngfx-gputrace"), $code)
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
  & python -I (Join-Path $nsight 'gpu_trace_table.py') $trace --helper-dir (Join-Path $wt "build\tw_dlaa_helper_$arm") --csv (Join-Path (Split-Path $trace) 'table.csv') 2>&1 |
    ForEach-Object { [IO.File]::AppendAllText((Join-Path (Split-Path $trace) 'table.txt'), "$_`r`n") }
  $ErrorActionPreference = 'Stop'
  Say "$name table exit ${LASTEXITCODE}: $((Get-Item $trace).Length / 1MB) MB trace"
}
Say 'done'
