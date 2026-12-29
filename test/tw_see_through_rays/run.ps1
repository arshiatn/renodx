# The kernel of the see-through layers on small scenes of known light (tests.cpp has the cells and the bars); every planted fault must be caught.
# amd64, on the graphics card under a shared ticket of tools\tw's GPU lock.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Out: the test program's folder. RTXDI's shaders: build\downloads' extracted.
# -Step build (inside build_lock), then -Step run, so no build slot waits for the card.
param([string]$Bin = '', [Parameter(Mandatory)][string]$Out, [ValidateSet('build', 'run')][string]$Step = 'run')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Step -eq 'build') {
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX (Join-Path $PSScriptRoot 'tests.cpp') /Fe:see_through_rays.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'see-through rays: compile failed' }
  return
}
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $Out 'see_through_rays.exe') @($root, $Bin, (Join-Path $root 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd\Include'), $Out) -Minutes 9
if ($LASTEXITCODE -ne 0) { throw 'see-through rays: test failed' }
