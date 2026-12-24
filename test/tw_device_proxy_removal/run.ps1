# utils/device_proxy.hpp's removed-device path on the graphics card (tests.cpp: a D3D11On12 proxy device over the test's own
# D3D12 device, removed by ID3D12Device5::RemoveDevice: no GPU work, no hang, no driver reset), attached through
# mods::swapchain v2. One process per removal site (resize, test, present; d3d9: present with the game on Direct3D 9, its
# handoff copy's references counted; test not run without tearing support,
# RENODX_TW_TEST_NO_TEARING=1 runs as such a PC), one after another, each ended after a minute at most (seconds normally).
# No game build. Run as x86 and amd64.
# The runs hold a shared ticket of tools/tw's GPU lock. -NoLock: the caller already holds it. -BuildOnly / -RunOnly: one half
# (a build slot is not held while the run waits for its ticket). -Include: a folder searched before the repository (a
# changed copy of src\utils and src\mods, to see a check fail).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [switch]$NoLock, [switch]$BuildOnly, [switch]$RunOnly, [string]$Include = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_device_proxy_removal'
$external = Join-Path $repairRoot 'external'
if (-not (Get-ChildItem -LiteralPath (Join-Path $external 'reshade') -Force -ErrorAction SilentlyContinue)) { $external = 'D:\Dev\renodx\external' }
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_device_proxy_removal_$Architecture"
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  $changed = @(if ($Include) { '/I'; $Include })
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNDEBUG /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @changed /I $repairRoot /I $testRoot /I "$external\reshade" /I "$external\reshade\include" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" /Fe:device_proxy_removal.exe /link /OPT:REF /OPT:ICF user32.lib d3d9.lib d3d11.lib d3d12.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'Device proxy removal test compile failed' }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$record = Enter-CardTicket 'tw_device_proxy_removal: its own device removed, no GPU work' 1 1 -NoLock:$NoLock
try {
  foreach ($mode in 'resize', 'test', 'present', 'd3d9') {
    Write-Output "== $mode"
    Invoke-OnCard (Join-Path $testBuild 'device_proxy_removal.exe') $mode -Minutes 1 -NoLock
    # 3: test not run (no tearing support: the proxy never TESTs there).
    if ($LASTEXITCODE -eq 3 -and $mode -eq 'test') { continue }
    if ($LASTEXITCODE -ne 0) { throw "Device proxy removal test failed ($mode)" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
