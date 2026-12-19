# The ray tracing core's bindings, lists, locks and rows (tests.cpp: S07 of 12-19), on a D3D11 device. Needs a twattila
# build's include folder (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include.
# The run holds a shared ticket of tools\tw's GPU lock; -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock; -NoLock:
# the caller already holds it.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$Include = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$triple = if ($Architecture -eq 'amd64') { 'x86_64-pc-windows-msvc' } else { 'i686-pc-windows-msvc' }
$detours = if ($Architecture -eq 'amd64') { 'lib.X64' } else { 'lib.X86' }
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_state_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:rt_state.exe /link /OPT:REF /OPT:ICF "$external\Detours\$detours\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Ray tracing state test compile failed' }
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
if ($Warp -or $env:RENODX_TW_TEST_WARP -eq '1') {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_state (GPU)' -Kind 'shared' -SettleS 0
}
try {
  & (Join-Path $testBuild 'rt_state.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Ray tracing state test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
