# Ryse's tiled lighting shaders for more than 255 lights against the game's on the graphics card (tests.cpp), and their
# headers made again from the game's shaders (make_headers.py: the same bytes, or it fails). -Plain, -Sun, -NoReflections:
# the game's 0x897232B5, 0x488BF732 and 0xCDB59F36.cs_5_0.cso (only read). -OutDir: where the exe goes (default build\tw_ryse_tiled_lights_test).
# The run holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller already holds it.
param([string]$Plain = '', [string]$Sun = '', [string]$NoReflections = '', [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$decompiler = Join-Path $root 'bin\cmd_Decompiler-1.3.16'
if ($Plain -eq '') { $Plain = Join-Path $decompiler 'dump_shader_ryse\0x897232B5.cs_5_0.cso' }
if ($Sun -eq '') { $Sun = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\ryse\rym_shaders\hlsl\0x488BF732.cs_5_0.cso' }
if ($NoReflections -eq '') { $NoReflections = Join-Path $decompiler 'dump_shader_ryse\0xCDB59F36.cs_5_0.cso' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_tiled_lights_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
python -I (Join-Path $PSScriptRoot 'make_headers.py') (Join-Path $decompiler 'cmd_Decompiler.exe') (Join-Path $build 'headers') "0x897232B5=$Plain" "0x488BF732=$Sun"
if ($LASTEXITCODE -ne 0) { throw 'The headers are not the ones make_headers.py makes' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $build
& 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $root "$PSScriptRoot\tests.cpp" /Fe:ryse_tiled_lights.exe /link d3d11.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'Ryse tiled lights test compile failed' }
Invoke-OnCard -Exe (Join-Path $build 'ryse_tiled_lights.exe') -Arguments @($Plain, $Sun, $NoReflections) -Minutes 1 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Ryse tiled lights test failed' }
