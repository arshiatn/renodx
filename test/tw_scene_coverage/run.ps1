# twattila/rt_core.hpp's scene_draw hosts' masked draws (tests.cpp): SceneCoverage with Host::leaf_cutoff and
# Host::mask_uv_scales, ClassifyCoverage, Tales' rt_vertices, on the graphics card with the real rt_core.
# -Include: the folder with the built shader headers of renodx-talesofarise.addon64 (default build\talesofarise.include).
# -DumpFolder / -Table: Tales' dumped masked prepass shaders and the scanner's table (part 6). -Cards: a list of game pixel
# shaders to draw as cards (part 7, alone). -Samplers: a folder of dumped pixel shaders (part 9, alone). -OutDir: where the exe goes. -CompileOnly / -RunOnly: one of the two steps (compile
# inside the build queue, run outside it). The run holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock:
# the caller already holds it.
param([string]$Include = '', [string]$DumpFolder = '', [string]$Table = '', [string]$Cards = '', [string]$Samplers = '', [string]$OutDir = '', [switch]$CompileOnly,
  [switch]$RunOnly, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $root 'build\talesofarise.include' }
# Test programs only in the maintainer's excluded folder, one a worktree.
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_scene_coverage') (Split-Path -Leaf $root) }
New-Item -ItemType Directory -Force -Path $build | Out-Null
if (-not $RunOnly) {
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $root $Include
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $build
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root /I $Include /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:scene_coverage.exe /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Scene coverage test compile failed' }
}
if ($CompileOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$arguments = @($root)
if ($DumpFolder -ne '') { $arguments += @($DumpFolder, $Table) }
if ($Cards -ne '') { $arguments += @('--cards', $Cards) }
if ($Samplers -ne '') { $arguments += @('--samplers', $Samplers) }
Invoke-OnCard -Exe (Join-Path $build 'scene_coverage.exe') -Arguments $arguments -Minutes $(if ($Cards -ne '') { 4 } else { 1 }) -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Scene coverage test failed' }
