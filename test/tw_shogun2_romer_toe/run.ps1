# PsychoV35's toe against Vanilla below white in Shogun 2's and Rome Remastered's tone mappers on the GPU (tests.cpp):
# numbers for ATN, checks that the ramps reach the curves, and the V35 fit of Shogun 2's defaults (~45k draws:
# three Shogun 2 fits and Rome Remastered's, 1.5-3 min each). Build renodx-twshogun2completeedition.addon64 and
# renodx-twromeremastered.addon64 first (their csos: build\<game>.include\embed). -OutDir: where the test exe is built
# and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\. Both games are 64-bit: amd64 only.
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
# -Warp at 3840 x 2160 (R-631: every draw over the 4K screen) takes hours: the GPU run is the one to use.
param([string]$OutDir = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_shogun2_romer_toe'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_shogun2_romer_toe_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations -Wno-macro-redefined /I $repairRoot "$testRoot\tests.cpp" /Fe:shogun2_romer_toe.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Shogun 2 / Rome Remastered toe test compile failed' }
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
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_shogun2_romer_toe (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'shogun2_romer_toe.exe') (Join-Path $repairRoot 'build')
  if ($LASTEXITCODE -ne 0) { throw 'Shogun 2 / Rome Remastered toe test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
