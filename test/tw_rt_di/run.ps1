# Path-Traced Torch Light's RTXDI passes on the GPU (tests.cpp, PT DI gate W4): the initial picks from the tiles' lists,
# their weights and uniformity, the spatial reuse's membership (CONTROL: the members off must fail), the shading; each of
# R-2379's forms with mutants (di_probe.hlsl), and the paths' torch light against the sum over all lights. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Rtxdi: RTXDI-Library's root (build\downloads' extracted b67f61cd). -Out: the test program's folder (testbin\tw_rt_di).
# -CompileOnly / -NoCompile: the program alone (inside build_lock), then the run.
# -Beside: another repository (with this test's di_probe.hlsl), whose torch light's noise part 17 tells too.
#
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Out = '', [string]$Lock = '', [string]$Beside = '', [switch]$Warp, [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_di'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_di' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
if (-not $NoCompile) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "/I$Rtxdi\Include" "$testRoot\tests.cpp" "$Rtxdi\Source\RtxdiUtils.cpp" "$Rtxdi\Source\ReGIR.cpp" "$Rtxdi\Source\RISBufferSegmentAllocator.cpp" "$Rtxdi\Source\ReSTIRDI.cpp" /Fe:rt_di.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'DI test compile failed' }
}
if ($CompileOnly) { return }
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_di (GPU)' -Kind shared -NeedVramGb 4 -NeedRamGb 3 -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $Out 'rt_di.exe') $repairRoot $Bin "$Rtxdi\Include" @(if ($Beside -ne '') { $Beside }) | Tee-Object -FilePath (Join-Path $Out 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'DI test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
