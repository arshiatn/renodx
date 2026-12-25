# OnMultiBounceDraw's conditions and the saved range's one-time move (tests.cpp; R-2385 W6): rt_scene.hpp on a D3D11 device, a few
# state calls, no draw. Needs a twattila build's include folder (the embedded shaders): -Include, by default
# build\twattila.include. The run holds a small shared ticket of tools\tw's GPU lock (-NoLock: the caller already holds it).
# -Step build / run: one half. -OutDir: where the program is built and run.
param([string[]]$Include = @(), [switch]$NoLock, [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$Include = @($Include | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Include.Count -eq 0) { $Include = @(Join-Path $repairRoot 'build\twattila.include') }
$external = Join-Path $repairRoot 'external'
if (-not (Get-ChildItem -LiteralPath (Join-Path $external 'reshade') -Force -ErrorAction SilentlyContinue)) { $external = 'D:\Dev\renodx\external' }
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_multi_bounce_ao') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -ne 'run') {
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $repairRoot $Include
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  $embed = @($Include | ForEach-Object { '/I'; $_ })
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O1 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot @embed /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:multi_bounce_ao.exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Multi-bounce AO test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_multi_bounce_ao (GPU, under 1 s)' -Kind 'shared' -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
try {
  & (Join-Path $OutDir 'multi_bounce_ao.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Multi-bounce AO test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
