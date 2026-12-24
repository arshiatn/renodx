# Two copies of one mesh told apart by where they stand (tests.cpp), on the graphics card through rt_core.hpp's own capture and trace.
# Needs one add-on's compiled shader headers (-Shaders: a clip-space game's, build\rysesonofrome.include). -Tree: another tree whose
# src is tested (a planted fault); -Base: it has no Host::object_engine (its misses are told). -Marked: movers marked dynamic by the
# host. -OutDir: where the exe goes. The run holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller
# already holds it. -Step build / run: the one alone.
param([string]$Shaders = '', [string]$Tree = '', [switch]$Base, [switch]$Marked, [string]$OutDir = '', [string]$Step = 'both', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Tree -eq '') { $Tree = $root }
if ($Shaders -eq '') { $Shaders = Join-Path $root 'build\rysesonofrome.include' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_object_places_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $build
  $defines = @()
  if ($Base) { $defines = @('/DPLACES_BASE') }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @defines /I $Tree /I $root /I $Shaders /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:object_places.exe /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib shell32.lib ole32.lib version.lib
  if ($LASTEXITCODE -ne 0) { throw 'Object places test compile failed' }
}
if ($Step -ne 'build') {
  $arguments = @()
  if ($Marked) { $arguments = @('marked') }
  Invoke-OnCard -Exe (Join-Path $build 'object_places.exe') -Arguments $arguments -Minutes 1.5 -VramGb 2 -RamGb 2 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw 'Object places test failed' }
}
