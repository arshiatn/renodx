# Where sss_upsample puts the low march's shadow (tests.cpp) on the graphics card: seconds, less than 1 GB, under a shared ticket
# of tools\tw's GPU lock (-NoLock: the caller holds it). -OutDir: the exe's folder (default tools\tw\testbin\tw_sss_upsample_place\
# <worktree>, the maintainer's excluded folder). -Step build (the build queue's part) and -Step run: one half.
param([string]$OutDir = '', [switch]$NoLock, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_sss_upsample_place') (Split-Path -Leaf $root) }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:sss_upsample_place.exe /link d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tw_sss_upsample_place: compile failed' }
}
if ($Step -eq 'build') { return }
Invoke-OnCard (Join-Path $OutDir 'sss_upsample_place.exe') @($root) -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw "tw_sss_upsample_place failed (exit $LASTEXITCODE)" }
