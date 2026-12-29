# Ropes in the rays as crossed strips (tests.cpp has the cells and the bars); every planted fault must be caught. amd64, on the graphics card
# under a shared ticket of tools\tw's GPU lock.
# -Library: NVIDIA's RTXCR-Geometry-Library (NVIDIA RTX SDKs License: compiled against, nothing of it is in this repository). Without it the
# corners' cell is SKIPPED and the test does not pass.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Out: the test program's folder.
# -Step build (inside build_lock), then -Step run, so no build slot waits for the card.
param([string]$Bin = '', [Parameter(Mandatory)][string]$Out, [string]$Library = '', [ValidateSet('build', 'run')][string]$Step = 'run')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Library -eq '') { $Library = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nvsdk\newest_1221\RTXCR-Geometry-Library' }
if ($Step -eq 'build') {
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  $with = if (Test-Path -LiteralPath "$Library\include\CurveTessellation.h") { @('/DRTXCR_GEOMETRY', "-imsvc$Library\include") } else { @() }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX -I "$root\src\games\twattila\dlaa_helper" @with (Join-Path $PSScriptRoot 'tests.cpp') /Fe:rope_strips.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'rope strips: compile failed' }
  return
}
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $Out 'rope_strips.exe') @($root, $Bin, $Out) -Minutes 4
if ($LASTEXITCODE -ne 0) { throw 'rope strips: test failed' }
