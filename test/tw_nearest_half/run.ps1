# The helper's nearest half-precision value (tests.cpp, R-2408 step W0a) on the graphics card, under a shared ticket of
# tools/tw's GPU lock (tw_run_on_card.ps1). amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Out: the test program's folder. -List: another program's values and
# results to compare with (tests.cpp). RENODX_TW_TEST_STEP=build: built, not run. -NoBuild: run what is built.
param([string]$Bin = '', [string]$Out = '', [string]$List = '', [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nearest_half') (Split-Path -Leaf $repairRoot) }
$exe = Join-Path $Out 'rt_nearest_half.exe'
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS (Join-Path $PSScriptRoot 'tests.cpp') "/Fe:$exe" /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Nearest half test compile failed' }
}
$arguments = @($repairRoot, $Bin)
if ($List -ne '') { $arguments += $List }
Invoke-OnCard -Exe $exe -Arguments $arguments -Minutes 1
if ($LASTEXITCODE -ne 0) { throw 'Nearest half test failed' }
