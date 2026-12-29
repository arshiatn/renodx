param(
  # A folder with build.ps1's renodx-tw-dlaa64.exe and its runtime DLLs, frame generation's too (Streamline's
  # sl.interposer.dll, sl.common.dll, sl.dlss_g.dll, sl.reflex.dll, sl.pcl.dll and nvngx_dlssg.dll).
  [string]$RealHelper = '',
  # Frame generation on and off this often beside DLSS, then as often beside Ray Reconstruction (at least 2: the first
  # apart).
  [ValidateRange(2, 50)][int]$Cycles = 6,
  # Compile fg_bridge_test.exe only (no GPU; again after a bridge change). A run without it compiles only when there is no
  # exe yet, so a GPU job can use one built before it.
  [switch]$BuildOnly,
  # Where fg_bridge_test.exe and its output go (default: this tree's build\tw_fg_memory). A folder the antivirus excludes
  # keeps it from stopping the compile or the test (12-20: the default folder's build vanished with no output).
  [string]$BuildDir = ''
)
# Frame generation's memory over on / off cycles at 3840 x 2160 (1533, R-609's 11-03 "FG beside DLSS / RR +64 MiB per FG
# set"): the helper's per-process counter (\GPU Process Memory(pid_*)) against the whole GPU's (\GPU Adapter Memory). The
# per-process counter keeps a shared texture that two devices in one process opened until the process ends, though the
# GPU frees it (rr9_ 12-01: +183 MiB per RT + RR set, +63.8 per FG / FSR / D3D11 DLSS set): growth on the counter alone
# is that, growth on the adapter too is memory held. FAIL (exit 1, R-2496): an off phase more than 80 MiB of the whole GPU
# above the kind's first one (before frame generation), or more than 5 MiB more a cycle. Drives tools\tw\fg_child\fg_bridge_test.cpp, built here against this
# tree's bridge. The adapter counts every process: run it alone, on a quiet PC.
$ErrorActionPreference = 'Stop'
$env:RENODX_TW_TEST_NO_NEWER_MODELS = '1'  # no newer models from NVIDIA between two runs (the helper it starts)
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$fgChild = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\fg_child'
$build = if ($BuildDir) { $BuildDir } else { Join-Path $repairRoot 'build\tw_fg_memory' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
if ($BuildOnly -or -not (Test-Path -LiteralPath (Join-Path $build 'fg_bridge_test.exe'))) {
  # Its includes point at D:\Dev\renodx's bridge and a relative rt_harness path: this tree's bridge, the harness's absolute;
  # and the add-on's NAME, which utils/settings.hpp reads (as tests.cpp has it).
  $source = Get-Content -Raw -LiteralPath (Join-Path $fgChild 'fg_bridge_test.cpp')
  $memoryHeader = (Join-Path $fgChild '..\rt_harness\gpu_process_memory.hpp') -replace '\\', '/'
  $source = $source.Replace('"D:/Dev/renodx/src/games/twattila/dlaa_bridge.hpp"', '"src/games/twattila/dlaa_bridge.hpp"').Replace('"../rt_harness/gpu_process_memory.hpp"', "`"$memoryHeader`"")
  $source += "`nextern `"C`" __declspec(dllexport) const char* const NAME = `"TW FG memory test`";`n"
  Set-Content -LiteralPath (Join-Path $build 'fg_bridge_test.cpp') -Value $source -Encoding utf8
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $build
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" fg_bridge_test.cpp /Fe:fg_bridge_test.exe /link /OPT:REF /OPT:ICF user32.lib advapi32.lib d3d11.lib dxgi.lib pdh.lib psapi.lib
  if ($LASTEXITCODE -ne 0) { throw 'fg_bridge_test compile failed' }
}
if ($BuildOnly) { return }

# A trailing backslash (tab completion) would give "$realRoot\*" two and match no helper path.
$realRoot = (Resolve-Path -LiteralPath $RealHelper).Path.TrimEnd('\')
foreach ($file in 'renodx-tw-dlaa64.exe', 'sl.interposer.dll', 'sl.common.dll', 'sl.dlss_g.dll', 'sl.reflex.dll', 'sl.pcl.dll', 'nvngx_dlssg.dll') {
  if (-not (Test-Path -LiteralPath (Join-Path $realRoot $file))) { "INVALID: no $file in $realRoot"; exit 2 }
}
Copy-Item -LiteralPath (Join-Path $build 'fg_bridge_test.exe') -Destination $realRoot -Force
# Phases (fg_bridge_test's backend,output,multiplier,width,height,seconds,letters): DLSS each frame (e) or Ray
# Reconstruction with the guides (g); frame generation on 8 s, then off 26 s (its idle release after 10 s and, in a
# second step, 20 s); each kind starts with 26 s off, its base.
$phases = foreach ($letters in 'e', 'g') {
  "d,h,0,3840,2160,26,$letters"
  foreach ($cycle in 1..$Cycles) { "d,h,2,3840,2160,8,$letters"; "d,h,0,3840,2160,26,$letters" }
}
$output = Join-Path $build 'fg_memory.out.txt'
$adapter = @((New-Object Diagnostics.PerformanceCounterCategory 'GPU Adapter Memory').GetInstanceNames() |
    ForEach-Object { New-Object Diagnostics.PerformanceCounter 'GPU Adapter Memory', 'Dedicated Usage', $_, $true })
$test = Start-Process -FilePath (Join-Path $realRoot 'fg_bridge_test.exe') -ArgumentList $phases -WorkingDirectory $realRoot -PassThru -RedirectStandardOutput $output
$null = $test.Handle
$clock = [Diagnostics.Stopwatch]::StartNew()
$samples = New-Object Collections.Generic.List[object]
$ends = New-Object Collections.Generic.List[object]
$helperCounters = @()
try {
  while (-not $test.HasExited) {
    Start-Sleep -Milliseconds 250
    if (-not $helperCounters) {
      $helper = Get-Process renodx-tw-dlaa64 -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$realRoot\*" } | Select-Object -First 1
      if ($helper) {
        $helperCounters = @((New-Object Diagnostics.PerformanceCounterCategory 'GPU Process Memory').GetInstanceNames() | Where-Object { $_ -like "pid_$($helper.Id)_*" } |
            ForEach-Object { New-Object Diagnostics.PerformanceCounter 'GPU Process Memory', 'Dedicated Usage', $_, $true })
      }
    }
    # A helper that ended or was started again (new pid) throws from its old counters: -1 here, looked up again next sample.
    $helperMemory = -1
    if ($helperCounters) {
      try { $helperMemory = ($helperCounters | ForEach-Object { $_.NextValue() } | Measure-Object -Sum).Sum / 1MB } catch { $helperCounters = @() }
    }
    $samples.Add([pscustomobject]@{ At = $clock.Elapsed.TotalSeconds; Adapter = ($adapter | ForEach-Object { $_.NextValue() } | Measure-Object -Sum).Sum / 1MB; Helper = $helperMemory })
    # A phase's line is printed right after it ends (fg_bridge_test's output is unbuffered).
    $lines = @(Get-Content -LiteralPath $output -ErrorAction SilentlyContinue | Where-Object { $_ -match '^t=' })
    while ($ends.Count -lt $lines.Count) { $ends.Add([pscustomobject]@{ At = $clock.Elapsed.TotalSeconds; Line = $lines[$ends.Count] }) }
  }
} finally {
  if (-not $test.HasExited) { Stop-Process -Id $test.Id -Force -ErrorAction SilentlyContinue; $test.WaitForExit() }
  Get-Process renodx-tw-dlaa64 -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$realRoot\*" } | Stop-Process -Force -ErrorAction SilentlyContinue
  Remove-Item -LiteralPath (Join-Path $realRoot 'fg_bridge_test.exe') -Force -ErrorAction SilentlyContinue
}
$test.WaitForExit()
$text = @(Get-Content -LiteralPath $output)
$text | Where-Object { $_ -match '^(t=|   memory:|   fg_presented:|   focus:|DONE|SLOW|Prepare failed)' }
# INVALID (exit 2): the data cannot carry a verdict. Frame generation must have generated in every on phase: presents
# answered, no failure, and at least 2 frames presented per rendered frame (its next fg_presented line). DLSS-G presents
# generated frames only while the test's window is the foreground window: an on phase whose window lost the foreground
# on any frame (its next focus line) is no data either, with that reason.
$invalid = New-Object Collections.Generic.List[string]
if ($test.ExitCode -ne 0) { $invalid.Add("fg_bridge_test exit $($test.ExitCode)") }
if ($ends.Count -ne $phases.Count) { 'INVALID: fg_bridge_test ended after {0} of {1} phases (exit {2})' -f $ends.Count, $phases.Count, $test.ExitCode; exit 2 }
# The phase lines from the finished output: a line seen in the loop can be cut (read while it was being written).
$phaseLines = @(for ($at = 0; $at -lt $text.Count; ++$at) { if ($text[$at] -match '^t=') { $at } })
for ($index = 0; $index -lt $phases.Count; ++$index) {
  if ($phases[$index] -notlike 'd,h,2,*') { continue }
  $at = $phaseLines[$index]
  $presented = @($text[($at + 1)..($text.Count - 1)] | Where-Object { $_ -match '^   fg_presented: (\d+) ' } | Select-Object -First 1)
  if ($text[$at] -notmatch ' answered +([1-9]\d*) .* failed 0 ' -or -not $presented -or [int]($presented[0] -replace '^   fg_presented: (\d+) .*$', '$1') -lt 2) {
    $invalid.Add("phase $($index + 1) ($($phases[$index])) generated no frames: $($text[$at].Trim()) / $presented")
  }
  $focus = @($text[($at + 1)..($text.Count - 1)] | Where-Object { $_ -match '^   focus: \d+ of \d+ ' } | Select-Object -First 1)
  if (-not $focus -or $focus[0] -notmatch '^   focus: (\d+) of (\d+) ' -or $Matches[1] -ne $Matches[2]) {
    $invalid.Add("phase $($index + 1) ($($phases[$index])) had no focus (frame generation needs the window in the foreground): $(if ($focus) { $focus -join '' } else { 'no focus line: build\tw_fg_memory\fg_bridge_test.exe predates the focus check, run fg_memory.ps1 -BuildOnly' })".TrimEnd())
  }
}
# Each phase's memory: the median of the samples 3.5 s to 0.75 s before its line was seen (settled, still inside it).
$median = { param($values) $sorted = @($values | Sort-Object); if ($sorted.Count) { $sorted[[int][Math]::Floor($sorted.Count / 2)] } else { [double]::NaN } }
$rows = for ($index = 0; $index -lt $phases.Count; ++$index) {
  $window = @($samples | Where-Object { $_.At -ge $ends[$index].At - 3.5 -and $_.At -le $ends[$index].At - 0.75 })
  $row = [pscustomobject]@{ Phase = $phases[$index]; Adapter = (& $median $window.Adapter); Helper = (& $median $window.Helper) }
  # The verdict reads the off phases: an empty window (NaN) or a sample without the helper's counter (-1) is no data.
  if ($phases[$index] -like 'd,h,0,*' -and (-not $window.Count -or @($window | Where-Object { $_.Helper -lt 0 -or [double]::IsNaN($_.Adapter) }).Count)) {
    $invalid.Add("phase $($index + 1) ($($phases[$index])) has no complete memory samples ($($window.Count) in its window)")
  }
  $row
}
$rows | ForEach-Object { '{0,-26} whole GPU {1,7:N0} MiB, helper counter {2,7:N0} MiB' -f $_.Phase, $_.Adapter, $_.Helper }
# How long each release's steps held up the game's next request (the helper's own lines, the last ones of its log).
Get-Content -LiteralPath (Join-Path $realRoot 'renodx-tw-dlaa64.log') | Where-Object { $_ -match 'Frame generation off for 10 s: ' } | Select-Object -Last (2 * $Cycles)
if ($invalid.Count) { $invalid | ForEach-Object { "INVALID: $_" }; exit 2 }
$failed = $false
foreach ($kind in @(@{ Letters = 'e'; Name = 'beside DLSS' }, @{ Letters = 'g'; Name = 'beside Ray Reconstruction' })) {
  $off = @($rows | Where-Object { $_.Phase -eq "d,h,0,3840,2160,26,$($kind.Letters)" })
  # The first cycle apart: what Streamline itself keeps from its first start on.
  'Frame generation {0}, the first on / off: helper counter {1:+0;-0} MiB, whole GPU {2:+0;-0} MiB' -f $kind.Name, ($off[1].Helper - $off[0].Helper), ($off[1].Adapter - $off[0].Adapter)
  $adapterRise = ($off[-1].Adapter - $off[1].Adapter) / ($Cycles - 1)
  $helperRise = ($off[-1].Helper - $off[1].Helper) / ($Cycles - 1)
  # rr9_'s reading: the counter's signature (63.8 MiB) with the adapter within its noise (16 MiB over the run).
  $reading = if ($adapterRise * ($Cycles - 1) -gt 16) { 'the GPU keeps it: memory held (a helper cause: to HC)' }
             elseif ($helperRise -gt 32) { 'the per-process counter only: the GPU frees it (R-609 artifact)' }
             else { 'no growth' }
  'Frame generation {0}, {1} more on / off cycles: helper counter {2:+0.0;-0.0} MiB a cycle, whole GPU {3:+0.0;-0.0} MiB a cycle: {4}' -f $kind.Name, ($Cycles - 1), $helperRise, $adapterRise, $reading
  $most = ($off | Select-Object -Skip 1 | Measure-Object -Property Adapter -Maximum).Maximum - $off[0].Adapter
  $passed = $most -le 80 -and $adapterRise -le 5
  if (-not $passed) { $failed = $true }
  '{0}: frame generation {1} off, whole GPU at most {2:+0;-0} MiB above the level before it (bar 80), {3:+0.0;-0.0} MiB a cycle (bar 5)' -f $(if ($passed) { 'PASS' } else { 'FAIL' }), $kind.Name, $most, $adapterRise
}
if ($failed) { exit 1 }
'PASS: frame generation generated in every on phase, the memory data is complete, it goes back after off'
