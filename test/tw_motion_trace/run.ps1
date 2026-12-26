# The trace motion bit, RT_SCENE_TRACE_MOTION (tests.cpp: the bars), through the add-on's own anti_aliasing.hpp and
# dlaa_bridge.hpp, 3840 x 2160. Needs a twattila build's include folder (-Include, by default build\twattila.include). The
# exe in tools\tw\testbin\tw_motion_trace\<worktree> (the maintainer's excluded folder).
# The GPU run holds a shared ticket of tools/tw's GPU lock; -NoLock:
# the caller holds the lock already. Below 1.5 GB of free RAM it stops (peak: 0.9 GB, WARP, 12-21).
# -Step build: the exes alone (through the build queue), run: what is built. The second one is T9's planted fault: this tree's
# object_motion.hpp without its way back from targets of four channels to two, laid over the tree's own; it must fail T9 alone.
param([string]$Include = '', [switch]$NoLock, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
$testBuild = Join-Path $tools 'testbin\tw_motion_trace'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "no shaders.h in $Include (build the twattila add-on first)" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $testBuild
  $external = Join-Path $repairRoot 'external'
  $twattila = Join-Path $repairRoot 'src\games\twattila'
  $header = [IO.File]::ReadAllText((Join-Path $twattila 'object_motion.hpp'))
  $wayBack = 'if (drawn_format != DXGI_FORMAT_R32G32B32A32_FLOAT && drawn_format != DXGI_FORMAT_R16G16B16A16_FLOAT) return false;'
  if (([regex]::Matches($header, [regex]::Escape($wayBack))).Count -ne 1) { throw "object_motion.hpp has no single '$wayBack'" }
  $changed = Join-Path $testBuild 'no_way_back.object_motion.hpp'
  [IO.File]::WriteAllText($changed, $header.Replace($wayBack, 'return false;'))
  $overlay = Join-Path $testBuild 'no_way_back.overlay.json'
  [IO.File]::WriteAllText($overlay, '{"version":0,"case-sensitive":"false","roots":[{"name":"' + $twattila.Replace('\', '/') +
    '","type":"directory","contents":[{"name":"object_motion.hpp","type":"file","external-contents":"' + $changed.Replace('\', '/') + '"}]}]}')
  foreach ($program in @{ Name = 'motion_trace'; Overlay = @() }, @{ Name = 'motion_trace_no_way_back'; Overlay = @('-Xclang', '-ivfsoverlay', '-Xclang', $overlay) }) {
    $overlayFlags = $program.Overlay
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 `
      -Wno-deprecated-declarations @overlayFlags /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" `
      /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$($program.Name).exe" `
      /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "$($program.Name) compile failed" }
  }
}
if ($Step -eq 'build') { return }
$free = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
if ($free -lt 1536) { throw "only $free MB free RAM (1536 needed)" }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_motion_trace (GPU)' -Kind shared -SettleS 0
}
try {
  & (Join-Path $testBuild 'motion_trace.exe')
  $exit = $LASTEXITCODE
  'PLANTED FAULT, no way back to two channels:'
  $said = @(& (Join-Path $testBuild 'motion_trace_no_way_back.exe'))
  $faultExit = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
$failed = @($said | Where-Object { $_ -match '^FAIL .*line \d+:' })
@($said | Where-Object { $_ -match '^T9|^FAIL|^PASS' }) | ForEach-Object { "  fault: $_" }
if ($exit -ne 0) { throw "motion trace test failed (exit $exit)" }
if ($faultExit -ne 1 -or $failed.Count -ne 2 -or @($failed | Where-Object { $_ -notmatch '^FAIL T9 line' }).Count -ne 0) { throw "the planted fault must fail T9's two refusals and nothing else (exit $faultExit)" }
'MOTION TRACE: every row PASS'
