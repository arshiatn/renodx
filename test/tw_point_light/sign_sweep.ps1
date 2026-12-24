# R-960 (O-DI6) sign sweep (sign_sweep.cpp): TwPointLight + Luminance, as DiTarget evaluates it, over the G-buffer byte
# range and the light geometry on D3D12, on the graphics card (tw_run_on_card.ps1's shared ticket;
# -NoLock: the caller holds it). amd64. -Bin: the folder of dxcompiler.dll and dxil.dll
# (the repository's bin; a worktree without one: the main checkout's). Builds with clang-cl into
# tools\tw\testbin\tw_point_light\<worktree> (or -OutDir), logs to sign_sweep_last.txt there (UTF-8); exit 0 only when every gate
# passes and every control fails.
param([string]$Bin = '', [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if (-not (Test-Path -LiteralPath (Join-Path $Bin 'dxcompiler.dll'))) { throw "no dxcompiler.dll in $Bin (pass -Bin)" }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_point_light') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot `
    (Join-Path $PSScriptRoot 'sign_sweep.cpp') /Fe:sign_sweep.exe /link d3d12.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'sign sweep compile failed' }
$lastRun = Join-Path $testBuild 'sign_sweep_last.txt'
Remove-Item -LiteralPath $lastRun -ErrorAction SilentlyContinue
'tw_point_light sign_sweep: expected 0.1 min on the card, stopped after 60 s'
Invoke-OnCard (Join-Path $testBuild 'sign_sweep.exe') @($repairRoot, $Bin) -Minutes 1 -NoLock:$NoLock | ForEach-Object { $_; Add-Content -Encoding utf8 -LiteralPath $lastRun -Value $_ }
if ($LASTEXITCODE -ne 0) { throw 'sign sweep failed' }
