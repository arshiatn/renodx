# Broken pixels (not a number, infinite) in the shaders that would keep them (tests.cpp) on the graphics card: seconds, less than 1 GB, under a shared ticket
# of tools\tw's GPU lock (-NoLock: the caller holds it). -OutDir: the exe's folder (default tools\tw\testbin\tw_broken_pixel\
# <worktree>, the maintainer's excluded folder). -Step build (the build queue's part) and -Step run: one half. -Bin: the folder of dxcompiler.dll and dxil.dll (default the
# repository's bin).
param([string]$OutDir = '', [string]$Bin = '', [switch]$NoLock, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_broken_pixel') (Split-Path -Leaf $root) }
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:broken_pixel.exe /link d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tw_broken_pixel: compile failed' }
}
if ($Step -eq 'build') { return }
Invoke-OnCard (Join-Path $OutDir 'broken_pixel.exe') @($root, $Bin, $OutDir) -Minutes 3 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw "tw_broken_pixel failed (exit $LASTEXITCODE)" }
