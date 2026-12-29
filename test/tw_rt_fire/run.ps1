# Fires as lights in the helper (tests.cpp, R-2386 step S6, T8 (a)-(b3)): the fire passes' list through NVIDIA's own passes and
# light sampler against known answers, the fire formula against the game's own shaders; every planted fault must be caught.
# amd64, on the graphics card, under a shared ticket of tools/tw's GPU lock.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxdi, -Rtxpt, -Donut: as tw_rt_neeat's (the maintainer's local copies,
# never in this repository). -Truth: the folder of R-2386's planted tables (s0\planted_ground_*.tsv, rev5\planted_corner_*.tsv).
# -Shaders, -ModShaders: the game's own compiled shaders and its TDD mod's. -DebugLayer: with D3D12's debug layer.
# -Maps: a folder with the game's fire map and burning materials' colour maps (fire.rgba, colour_*.rgba); without it part (m) is left out.
# -Recorded: a folder with recorded battles' burning meshes and lamps (part (s); 29713.bin, 31465.bin, 32237.bin, 31379.bin); without it that part is left out.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Rtxpt = '', [string]$Donut = '', [string]$Truth = '', [string]$Shaders = '', [string]$ModShaders = '',
      [string]$Out = '', [string]$Maps = '', [string]$Recorded = '', [switch]$DebugLayer, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
$notes = Join-Path $tools 'tw\testbin\scratch\coord_1218'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Rtxpt -eq '') { $Rtxpt = Join-Path $tools 'nvsdk\RTXPT' }
if ($Donut -eq '') { $Donut = Join-Path $tools 'nvsdk\newest_1221\Donut_rtxpt_pin' }
if ($Truth -eq '') { $Truth = Join-Path $notes 'night_1221\r2386' }
if ($Shaders -eq '') { $Shaders = Join-Path $repairRoot 'bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack' }
if ($ModShaders -eq '') { $ModShaders = Join-Path $notes 'shader_census\packs\twattila_tdd\cso' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'tw\testbin\tw_rt_fire') (Split-Path -Leaf $repairRoot) }
if ($Step -ne 'run') {
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS "/I$Rtxpt\Rtxpt\Shaders" (Join-Path $PSScriptRoot 'tests.cpp') /Fe:rt_fire.exe /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'fire lights test compile failed' }
}
if ($Step -eq 'build' -or $env:RENODX_TW_TEST_COMPILE_ONLY -eq '1') { return }
$layer = @(if ($DebugLayer) { 'debug' } else { 'plain' })
if ($Maps -ne '' -or $Recorded -ne '') { $layer += $(if ($Maps -ne '') { $Maps } else { '-' }) }
if ($Recorded -ne '') { $layer += $Recorded }
Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_fire (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  & (Join-Path $Out 'rt_fire.exe') $repairRoot $Bin "$Rtxdi\Include" $Rtxpt "$Donut\include" $Out $Truth $Shaders $ModShaders @layer | Tee-Object -FilePath (Join-Path $Out 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'fire lights test failed' }
} finally {
  Exit-GpuLock -Record $record
}
