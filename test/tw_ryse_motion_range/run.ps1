# Ryse's motion blur range with the upscalers' motion past it, on the graphics card (tests.cpp). Needs the add-on built (the
# repository's build\rysesonofrome.include\embed\0x799A5EB8.cso) and -GameShaders: the folder with the game's
# 0x799A5EB8.ps_5_0.cso (only read). -OutDir: where the test's exe goes (default build\tw_ryse_motion_range_test). The run
# holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller already holds it.
param([string]$GameShaders = '', [int]$Width = 3840, [int]$Height = 2160, [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
Assert-BuiltShaders $root "$root\build\rysesonofrome.include"
if ($GameShaders -eq '') { $GameShaders = Join-Path $root 'bin\cmd_Decompiler-1.3.16\dump_shader_ryse' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_motion_range_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $build
& 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $root /I "$root\external\reshade" "$PSScriptRoot\tests.cpp" /Fe:ryse_motion_range.exe /link d3d11.lib d3dcompiler.lib dxgi.lib dxguid.lib user32.lib
if ($LASTEXITCODE -ne 0) { throw 'Ryse motion range test compile failed' }
Invoke-OnCard -Exe (Join-Path $build 'ryse_motion_range.exe') -Arguments @($root, "$Width", "$Height", $GameShaders) -Minutes 1 -VramGb 1 -RamGb 2 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Ryse motion range test failed' }
