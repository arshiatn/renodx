# Pharaoh's and Troy's soldiers' and branches' cut-outs in the rays (tests.cpp) on the games' own bytes, on the graphics card.
# -Game: pharaoh or troy. -GameShaders: the folder of the game's dumped csos (only read). -Include: the folder with the add-on's built
# shader headers (default build\<add-on>.include). -OutDir: where the exe goes. -CompileOnly / -RunOnly: one of the two steps (compile
# inside the build queue, run outside it). The run holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the
# caller already holds it.
param([ValidateSet('pharaoh', 'troy')][string]$Game = 'pharaoh', [string]$GameShaders = '', [string]$Include = '', [string]$OutDir = '',
  [switch]$CompileOnly, [switch]$RunOnly, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$name = if ($Game -eq 'troy') { 'twtroy' } else { 'twpharaohdynasties' }
if ($Include -eq '') { $Include = Join-Path $root "build\$name.include" }
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
Assert-BuiltShaders $root $Include
if ($GameShaders -eq '') { $GameShaders = "D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_${name}_pack\cso" }
# Test programs only in the maintainer's excluded folder, one a worktree.
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_cut_outs') (Split-Path -Leaf $root) }
New-Item -ItemType Directory -Force -Path $build | Out-Null
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $build
  $define = if ($Game -eq 'troy') { '/DTROY' } else { '/DPHARAOH' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 $define -Wno-deprecated-declarations /I $root /I $Include /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:cut_outs_$Game.exe" "/Fo:cut_outs_$Game.obj" /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Cut-outs test compile failed' }
}
if ($CompileOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard -Exe (Join-Path $build "cut_outs_$Game.exe") -Arguments @($GameShaders, (Join-Path $Include 'embed')) -Minutes 1 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Cut-outs test failed' }
