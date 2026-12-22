# Shogun 2's rt_sun and upscale_inputs compute shaders on the GPU (tests.cpp): rt_sun with the 2026-11-14 data run's
# lighting buffers, upscale_inputs with a DLSS input capture (the DLSS addon's "Capture DLSS inputs": its folder holds
# shogun2_dlss_capture_0_*.bin; only read), or none: a made picture.
# -GameShaders: the folder of the game's dumped csos (0xFAAE535B, 0x03FB2979, 0xAC25DAB8, 0x8A00A1D4, 0xE3DA20D4 .vs_5_0.cso,
# 0x16ADFD60, 0x6B8954A6, 0x5487502A, 0xE73D4A5E, 0x9B9EC116, 0x892D56F9 .ps_5_0.cso: parts 5, 6, 8, 9, 10, 11; part 18: 0x5074655A,
# 0xC24D8705 .vs_5_0.cso with 0x91442562, 0x54F0069F .hs_5_0.cso and 0x94CEC8A9, 0x4FE62BBA .ds_5_0.cso; part 20: 0xBDFF60D4
# .vs_5_0.cso, 0x0FBCC65A .ps_5_0.cso), only read. -OutDir: where the test exe is built and run (ATN's antivirus-excluded
# test folder, tools\tw\testbin); else build\.
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
# amd64 only: TestWaters takes up to 3.8 GB at 3840 x 2160 (4.4 GB when a water is wrong and drawn again); past 8 GB it stops.
param([Parameter(Mandatory = $true)][string]$Capture, [ValidateSet('amd64')][string]$Architecture = 'amd64',
      [string]$Lock = '', [string]$GameShaders = '', [string]$OutDir = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_shogun2_shaders'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) "tw_shogun2_shaders_test_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:shogun2_shaders.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Shogun 2 shader test compile failed' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$callerLimit = $env:RENODX_TW_TEST_MAX_PRIVATE_GB
if (-not $callerLimit) { $env:RENODX_TW_TEST_MAX_PRIVATE_GB = '8' }
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_shogun2_shaders (GPU)' -Kind shared -SettleS 0 -NeedVramGb 4 -NeedRamGb 5 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # Also kept in last_run.txt (a failing run's lines survive a caller's pipeline).
  $arguments = @($repairRoot, $Capture)
  if ($GameShaders -ne '') { $arguments += $GameShaders }
  & (Join-Path $testBuild 'shogun2_shaders.exe') @arguments | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Shogun 2 shader test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
  $env:RENODX_TW_TEST_MAX_PRIVATE_GB = $callerLimit
}
