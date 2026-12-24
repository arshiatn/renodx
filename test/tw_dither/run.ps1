# NVIDIA's static dither where Attila's shaders use it (tests.cpp) on the graphics card, under a shared ticket of tools/tw's GPU lock
# (tw_run_on_card.ps1). amd64. -Out: the test program's folder. RENODX_TW_TEST_STEP=build: built, not run. -NoBuild: run what is built.
param([string]$Out = '', [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_dither') (Split-Path -Leaf $repairRoot) }
$exe = Join-Path $Out 'tw_dither.exe'
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I $repairRoot (Join-Path $PSScriptRoot 'tests.cpp') "/Fe:$exe" /link d3d11.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'Dither test compile failed' }
}
Invoke-OnCard -Exe $exe -Arguments @($repairRoot) -Minutes 1
if ($LASTEXITCODE -ne 0) { throw 'Dither test failed' }
