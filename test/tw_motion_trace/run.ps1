# The trace motion bit, RT_SCENE_TRACE_MOTION (tests.cpp: the bars), through the add-on's own anti_aliasing.hpp and
# dlaa_bridge.hpp, 3840 x 2160. Needs a twattila build's include folder (-Include, by default build\twattila.include). The
# exe in tools\tw\testbin\tw_motion_trace (the maintainer's excluded folder).
# The GPU run holds a shared ticket of tools/tw's GPU lock; -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock; -NoLock:
# the caller holds the lock already. Below 1.5 GB of free RAM it stops (peak: 0.9 GB, WARP, 12-21).
# -Step build: the exe alone (through the build queue), run: what is built.
param([string]$Include = '', [switch]$Warp, [switch]$NoLock, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
$testBuild = Join-Path $tools 'testbin\tw_motion_trace'
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "no shaders.h in $Include (build the twattila add-on first)" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $testBuild
  $external = Join-Path $repairRoot 'external'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 `
    -Wno-deprecated-declarations /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:motion_trace.exe `
    /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'motion trace test compile failed' }
}
if ($Step -eq 'build') { return }
$free = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
if ($free -lt 1536) { throw "only $free MB free RAM (1536 needed)" }
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_motion_trace (GPU)' -Kind shared -SettleS 0
}
try {
  & (Join-Path $testBuild 'motion_trace.exe')
  $exit = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
if ($exit -ne 0) { throw "motion trace test failed (exit $exit)" }
'MOTION TRACE: every row PASS'
