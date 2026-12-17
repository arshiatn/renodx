# R-1965's motion guard (tests.cpp): this tree's dxbc.hpp against -Base's (the CONTROL, the unguarded div), on WARP and the
# CPU. -Base: a commit (default: where this branch left origin/atn-mods). The exe in tools\tw\testbin\tw_motion_guard (the
# maintainer's excluded folder), the base's dxbc.hpp beside it as dxbc_base.hpp in namespace twattila::dxbc_base.
# The byte gate reads every .cso of the Total War dumps (bin\cmd_Decompiler-1.3.16\dump_shader_*_pack); the smoke compiles
# this tree's aa_dlaa_prepare.cs_5_0.hlsl. WARP at 3840 x 2160
# needs ~1 GB: the run stops below 7 GB free RAM (the GPU-job floor). -DryRun: build only, print the plan, exit 0.
param([string]$Base = '', [switch]$DryRun)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_motion_guard'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $repairRoot
if (-not $Base) {
  $Base = (& git merge-base HEAD origin/atn-mods)
  if ($LASTEXITCODE -ne 0) { throw 'git merge-base failed' }
}
$text = (& git show "${Base}:src/games/twattila/dxbc.hpp") -join "`n"
if ($LASTEXITCODE -ne 0) { throw "git show ${Base}:dxbc.hpp failed" }
$opening = 'namespace twattila::dxbc {'
if (([regex]::Matches($text, [regex]::Escape($opening))).Count -ne 1) { throw "the base's dxbc.hpp has no single '$opening'" }
[IO.File]::WriteAllText((Join-Path $testBuild 'dxbc_base.hpp'), $text.Replace($opening, 'namespace twattila::dxbc_base {'))
"base $Base"
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot /I $testBuild "$PSScriptRoot\tests.cpp" /Fe:motion_guard.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'motion guard test compile failed' }
$dumps = @(Get-ChildItem -LiteralPath 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16' -Directory -Filter 'dump_shader_*_pack' | ForEach-Object { $_.FullName })
if ($DryRun) {
  "DRY RUN: byte gate over $($dumps.Count) dumps, value rows A-E and the smoke (aa_dlaa_prepare, two bindings) x ps_4_0 / ps_4_1 / ps_5_0 on WARP at 3840 x 2160 (~2-5 CPU min, ~1 GB RAM, 0 GB written); exit 0"
  return
}
$free = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
if ($free -lt 7168) { throw "only $free MB free RAM (7168 needed)" }
"free RAM $free MB"
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = '1'
try {
  & (Join-Path $testBuild 'motion_guard.exe') (Join-Path $repairRoot 'src\games\twattila') @dumps
  if ($LASTEXITCODE -ne 0) { throw "motion guard test failed (exit $LASTEXITCODE)" }
} finally {
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
