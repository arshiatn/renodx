# NVIDIA's light tree over the frame's torches (tests.cpp, R-2574 step P1): the tree, its walk, the chances; every planted fault
# must be caught. amd64, on the graphics card under a shared ticket of tools/tw's GPU lock (seconds).
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Out: the test program's folder.
# -Step build (inside build_lock), then -Step run, so no build slot waits for the card; without it both.
param([string]$Bin = '', [string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repository = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repository 'bin' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_light_tree') (Split-Path -Leaf (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path) }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX (Join-Path $PSScriptRoot 'tests.cpp') /Fe:rt_light_tree.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'light tree test compile failed' }
}
if ($Step -eq 'build') { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard -Exe (Join-Path $Out 'rt_light_tree.exe') -Arguments @($repository, $Bin, $Out) -Minutes 2 -VramGb 1 -RamGb 1
if ($LASTEXITCODE -ne 0) { throw 'light tree test failed' }
