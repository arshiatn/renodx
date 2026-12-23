# Ryse's Natural Skin Light against the game's skin blur on the graphics card (tests.cpp). -GameShaders: the folder with the
# game's 0x<hash>.ps_5_0.cso (only read). -OutDir: where the test's exe goes (default build\tw_ryse_skin_test). -Pictures:
# a folder for the made head's pictures; -Time: both forms' passes timed; -Ball: how far light spreads on a ball; -Arms: the forms
# of random points beside each other; each in
# place of the tests. Needs the add-on built; -Include: the folder with its built shader headers (default
# build\rysesonofrome.include). The run holds a
# shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller already holds it.
param([string]$GameShaders = '', [string]$Include = '', [string]$OutDir = '', [string]$Pictures = '', [switch]$Time, [switch]$Ball, [switch]$Arms, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($GameShaders -eq '') { $GameShaders = Join-Path $root 'bin\cmd_Decompiler-1.3.16\dump_shader_ryse' }
if ($Include -eq '') { $Include = Join-Path $root 'build\rysesonofrome.include' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_skin_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $build
& 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root /I $Include /I "$root\external\reshade" /I "$root\external\frozen\include" "$PSScriptRoot\tests.cpp" /Fe:ryse_skin.exe /link user32.lib advapi32.lib d3d11.lib d3dcompiler.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Ryse skin test compile failed' }
$arguments = @($root, $GameShaders)
if ($Time) { $arguments += '--time' } elseif ($Ball) { $arguments += '--ball' } elseif ($Arms) { $arguments += '--arms' } elseif ($Pictures -ne '') { $arguments += $Pictures }
Invoke-OnCard -Exe (Join-Path $build 'ryse_skin.exe') -Arguments $arguments -Minutes 2 -VramGb 1.5 -RamGb 2 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Ryse skin test failed' }
