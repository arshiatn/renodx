# The D3D11 / D3D12 checks of this folder that need no ReShade (d3d11_tests.cpp, cpu_readable_tests.cpp) on the graphics
# card under a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1; -NoLock: the caller holds it). CMake and CTest
# build and run the same two programs without a ticket. -OutDir: another folder for the programs. -DebugLayer: d3d11_tests
# with the D3D11 debug layer, its messages printed. -Include: a folder searched before the repository (a changed copy of
# src\utils, to see a check fail). -RunOnly: the programs built before (with RENODX_TW_TEST_STEP=build), so that no build
# slot is held while they wait for their ticket.
param([string]$OutDir = '', [string]$Include = '', [switch]$DebugLayer, [switch]$NoLock, [switch]$RunOnly)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\resource_upgrade_transfer') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
}
Set-Location -LiteralPath $testBuild
$includes = @($Include, $repairRoot, "$repairRoot\external\reshade", "$repairRoot\external\gtl\include", "$repairRoot\external\frozen\include") |
  Where-Object { $_ } | ForEach-Object { '/I'; $_ }
$ErrorActionPreference = 'Continue'
foreach ($name in $(if ($RunOnly) { @() } else { 'd3d11_tests', 'cpu_readable_tests' })) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /DWIN32_LEAN_AND_MEAN -Wno-deprecated-declarations `
      @includes (Join-Path $PSScriptRoot "$name.cpp") "/Fe:$name.exe" /link d3d11.lib d3d12.lib d3dcompiler.lib dxgi.lib version.lib 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw "$name compile failed" }
}
'resource_upgrade_transfer: expected 0.8 min on the card, d3d11_tests stopped after 2 min, cpu_readable_tests after 1'
$failed = @()
Invoke-OnCard (Join-Path $testBuild 'd3d11_tests.exe') $(if ($DebugLayer) { @('--debug-layer') } else { @() }) -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { $failed += "d3d11_tests (exit $LASTEXITCODE)" }
Invoke-OnCard (Join-Path $testBuild 'cpu_readable_tests.exe') -Minutes 1 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { $failed += "cpu_readable_tests (exit $LASTEXITCODE)" }
if ($failed) { throw "resource_upgrade_transfer failed: $($failed -join ', ')" }
