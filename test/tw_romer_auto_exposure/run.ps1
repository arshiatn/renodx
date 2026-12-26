# Rome Remastered's auto exposures (6A1D2178 in battle, 957AC07D on the campaign map) against the add-on's on the graphics card (tests.cpp;
# a shared ticket of tools/tw's GPU lock, -NoLock: the caller holds it): off the game's
# bytes' output to the bit, the walk as read from the assembly, Modded Auto Exposure's capped mean, each with a CONTROL.
# Build renodx-twromeremastered.addon64 first (its cso: build\twromeremastered.include\embed). -GameCsos: the game's shaders
# from the decompiler's pack (only read). -Embed: another build's csos. -OutDir: where the test exe is built and run (ATN's antivirus-excluded test
# folder, tools\tw\testbin); else build\. The game is 64-bit: amd64 only.
param([string]$GameCsos = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twromeremastered_pack\cso', [string]$Embed = '',
      [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_romer_auto_exposure'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_romer_auto_exposure_test' }
if ($Embed -eq '') { $Embed = Join-Path $repairRoot 'build\twromeremastered.include\embed' }
$addonCso = Join-Path $Embed '0x957AC07D.cso'
if (-not (Test-Path -LiteralPath $addonCso)) { throw "Build renodx-twromeremastered.addon64 first: $addonCso missing" }
if ((Get-Item -LiteralPath $addonCso).LastWriteTime -lt (Get-Item -LiteralPath (Join-Path $repairRoot 'src\games\twromeremastered\shared.h')).LastWriteTime) { throw "Build renodx-twromeremastered.addon64 again: $addonCso is older than shared.h" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot "$testRoot\tests.cpp" /Fe:romer_auto_exposure.exe /link /OPT:REF /OPT:ICF d3d11.lib
if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered auto exposure test compile failed' }
Invoke-OnCard (Join-Path $testBuild 'romer_auto_exposure.exe') @($GameCsos, $Embed) -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered auto exposure test failed' }
