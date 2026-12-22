# Attila's Fog in Reflections, its curve and its numbers (tests.cpp, R-2417 part A): bars B0 to B3 and the planted faults. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Weathers: a table of the game's .environment files' fog values, -GameShader:
# the game's own 0xA6A0F887.ps_4_0.cso (both the maintainer's local copies, never in this repository). -Out: the program's folder.
# On the graphics card, under a shared ticket of tools/tw's GPU lock. -Step build (inside build_lock), then -Step run, so no
# build slot waits for the card; without it both.
param([string]$Bin = 'D:\Dev\renodx\bin', [string]$Weathers = '', [string]$GameShader = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso\0xA6A0F887.ps_4_0.cso',
      [string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Weathers -eq '') { $Weathers = Join-Path $tools 'testbin\scratch\coord_1218\night_1221\design_recheck_10\env_fog.tsv' }
if ($Out -eq '') { $Out = Join-Path $tools 'testbin\tw_battle_fog' }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  # battlefog00 as the add-on compiles it (its constants' names kept: the test sets Fog Strength by name).
  & 'D:\Dev\renodx\bin\fxc.exe' (Join-Path $repairRoot 'src\games\twattila\shaders\battlefog00_0xA6A0F887.ps_4_0.hlsl') /nologo /T ps_4_0 /E main /O3 /Gec `
    /D __SHADER_TARGET_MAJOR=4 /D __SHADER_TARGET_MINOR=0 /Fo battlefog00.cso | Out-Null
  if ($LASTEXITCODE -ne 0) { throw 'battlefog00 did not compile' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS (Join-Path $PSScriptRoot 'tests.cpp') /Fe:battle_fog.exe /link d3d11.lib d3d12.lib d3dcompiler.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'battle fog test compile failed' }
}
if ($Step -eq 'build') { return }
if ($env:RENODX_TW_TEST_WARP -eq '1') { throw 'not on WARP: this test runs on the graphics card' }
Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_battle_fog (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  $arguments = @($repairRoot, $Bin, $Weathers, $GameShader, $Out) | ForEach-Object { "`"$_`"" }
  $log = Join-Path $Out 'last_run.txt'
  $test = Start-Process -FilePath (Join-Path $Out 'battle_fog.exe') -ArgumentList $arguments -NoNewWindow -PassThru -RedirectStandardOutput $log
  $null = $test.Handle
  $stopped = -not $test.WaitForExit(120000)
  if ($stopped) { $test.Kill() }
  Get-Content -LiteralPath $log
  if ($stopped) { throw 'battle fog test stopped after 2 minutes' }
  if ($test.ExitCode -ne 0) { throw 'battle fog test failed' }
} finally {
  Exit-GpuLock -Record $record
}
