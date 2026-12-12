# float_grid on the GPU (gpu.cpp, probe.cs_5_0.hlsl; d_f16_audit_1212 amendment 12-12 14:4x, lane f16f_1212, after
# rvf16o2 M1 / rvf16s4 MUST 1 and S6), compiled from this tree with the build's flags (fxc /O3 /Gec, NDEBUG,
# __SHADER_TARGET_MAJOR / MINOR).
#
# Bars (written 12-12 14:3x before any data; first run WARP 14:37):
#  G1 F32TOF16: every probed f32tof16 output equals toward zero (D3D11.3 22.13.2), and the nearest-even model misses
#     >= 1 (else the probe cannot tell them apart: FAIL). If outputs miss toward zero, the device's pin is not the
#     truncation D2's g / zonal fix assumes: UNJUDGED (exit 3), and tw_bounce_history_round's CONTROL on o2_g / o3 is
#     read with that in mind.
#  G2 SPECIALS: FloatGridRound on NaN, inf, over-range and the tested ties == the model, f16 / float11 / float10: 0 off.
#  Exit 0 only with both.
# Provenance (amendment 12-12 15:0x, lane f16f_1212, after fqf16 SHOULD 1 / rvf16s5 S2): the 14:3x amendment's text was
#  last saved 14:43 and committed 14:47, after the WARP runs at 14:37-14:39, so "written before" cannot be checked from
#  git or file times. Those WARP rows are information; the 5090 rows (queue 7, f16f_gpu2 / f16f_gpu3) are the judged
#  ones. No bar was loosened.
#
# -OutDir: where the cso and the exe are built and run (tools\tw\testbin's subfolder); else build\tw_float_grid_test.
# -CMakeCache: another tree's (its FXC_BIN). amd64 only. -CompileOnly: build, run nothing. -Warp (or
# RENODX_TW_TEST_WARP=1): on WARP, no lock. Else a shared ticket of tools\tw's GPU lock (-Lock); -NoLock: the caller's.
param([string]$OutDir = '', [string]$CMakeCache = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$CompileOnly)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_float_grid'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_float_grid_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

$cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
         Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($CMakeCache) { $cache = $CMakeCache }
if (-not $cache) { throw 'No CMakeCache.txt: pass -CMakeCache (another tree''s)' }
$fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
$cso = Join-Path $testBuild 'probe.cso'
$ErrorActionPreference = 'Continue'
& $fxc (Join-Path $testRoot 'probe.cs_5_0.hlsl') /T cs_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /E main /Fo $cso 2>$null | Out-Null
$ErrorActionPreference = 'Stop'
if ($LASTEXITCODE -ne 0) { throw 'Compile failed: probe.cs_5_0.hlsl' }

$ErrorActionPreference = 'Continue'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W3 `
    "$testRoot\gpu.cpp" /Fe:float_grid_gpu.exe /link d3d11.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'float_grid GPU test compile failed' }
if ($CompileOnly) {
  "Built $testBuild\float_grid_gpu.exe and probe.cso (-CompileOnly: not run)."
  exit 0
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_float_grid (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $output = @(& (Join-Path $testBuild 'float_grid_gpu.exe') $cso)
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
$output | ForEach-Object { "  $_" }
if ($code -ne 0) {
  "FAIL: setup failure (exit $code)"
  exit 1
}
$probe = ($output | Select-String -Pattern '^F32TOF16 inputs (\d+) toward_zero (\d+) nearest (\d+)').Matches[0].Groups
$specials = ($output | Select-String -Pattern '^SPECIALS values (\d+) off (\d+)').Matches[0].Groups
$failed = @()
$unjudged = @()
if ([int]$specials[2].Value -ne 0) { $failed += "G2 SPECIALS $($specials[2].Value) off" }
if ([int]$probe[3].Value -eq [int]$probe[1].Value) { $failed += 'G1 the nearest model matches every probe (no power)' }
if ([int]$probe[2].Value -ne [int]$probe[1].Value) {
  $unjudged += "G1 f32tof16 is not toward zero here ($($probe[2].Value) of $($probe[1].Value); nearest $($probe[3].Value))"
} else {
  "G1: f32tof16 rounds toward zero ($($probe[2].Value) of $($probe[1].Value); nearest even matches $($probe[3].Value))"
}
if ($failed.Count -ne 0) {
  "FAIL: $($failed -join '; ')"
  exit 1
}
if ($unjudged.Count -ne 0) {
  "UNJUDGED: $($unjudged -join '; ')"
  exit 3
}
'float_grid GPU: ALL PASS (G1, G2)'
exit 0
