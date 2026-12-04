# PT DI step 4a W1 (tests.cpp): src/games/twattila/tw_point_light.hlsli against Attila's 40 point-light shaders' own
# DXBC on WARP until R-626 (fxc, D3D11) and on D3D12 WARP (dxc). amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll and of cmd_Decompiler-1.3.16 (the repository's bin; a worktree
# without one: the main checkout's). -Cso: the dump's cso folder (default: Attila's under -Bin).
# WARP-only until R-626, so no GPU ticket: -Lock, -Warp and -NoLock are kept for callers and change nothing.
param([string]$Bin = '', [string]$Cso = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_point_light'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Cso -eq '') { $Cso = Join-Path $Bin 'cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso' }
if (-not (Test-Path -LiteralPath (Join-Path $Bin 'dxcompiler.dll'))) { throw "no dxcompiler.dll in $Bin (pass -Bin)" }
if (-not (Test-Path -LiteralPath (Join-Path $Cso '0x6426B042.ps_4_0.cso'))) { throw "no point-light DXBC in $Cso (pass -Cso)" }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_point_light'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:point_light.exe /link d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'point-light test compile failed' }
# Tee-Object -FilePath writes UTF-16 in PowerShell 5.1 (R-107): keep the lines, write them as UTF-8.
& (Join-Path $testBuild 'point_light.exe') $repairRoot $Cso $Bin | Tee-Object -Variable runLines
$runLines | Set-Content -Encoding utf8 -LiteralPath (Join-Path $testBuild 'last_run.txt')  # a cmdlet: $LASTEXITCODE stays the test's
if ($LASTEXITCODE -ne 0) { throw 'point-light test failed' }
