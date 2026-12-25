# Rome Remastered's Lens Flare slider against the game's shader on the graphics card (tests.cpp; a shared ticket of tools/tw's GPU
# lock, -NoLock: the caller holds it). Build renodx-twromeremastered.addon64 first (its csos: build\twromeremastered.include\embed;
# -Embed: another build's). -GameCso: the game's shader from the decompiler's pack (only read). -OutDir: where the exe is built.
param([string]$GameCso = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twromeremastered_pack\cso\0xEE7CB359.ps_5_0.cso', [string]$Embed = '',
      [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Embed -eq '') { $Embed = Join-Path $repairRoot 'build\twromeremastered.include\embed' }
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_romer_flare_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot "$PSScriptRoot\tests.cpp" /Fe:romer_flare.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered lens flare test compile failed' }
Invoke-OnCard (Join-Path $testBuild 'romer_flare.exe') @($GameCso, (Join-Path $Embed '0xEE7CB359.cso')) -Minutes 2 -VramGb 2 -RamGb 2 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered lens flare test failed' }
