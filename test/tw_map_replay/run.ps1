# P0.d's map replay (render_mt track A, S3): builds map_replay_<arch>.exe (the replay, map_replay.cpp) and
# map_replay_tests_<arch>.exe (tests.cpp: the readers, the replay against a CPU model, parity with its controls, the
# wait locator; on the GPU), runs the tests, then the replay when -Replay has its arguments. No game build needed.
# Run as x86 (Attila) and amd64.
#   -OutDir: where the exes go (default testbin\tw_map_replay_<arch>, the maintainer's excluded folder).
#   -RingAdapter: a header that defines TW_MAP_REPLAY_RING_PLUGIN and tw_map_replay::RING_PLUGIN (S5's ring through
#     ring_seam.hpp), force-included into the replay: --plugin ring.
#   -Replay: the replay's arguments, e.g. -Replay '<W3m>\tw_map_trace.txt','--waits','<join_W3m.txt>',
#     '--frames','1-11','--runs','2','--gpu-ms','37.6'. -SkipTests: the replay only.
# The run holds a shared ticket of tools/tw's GPU lock (-Replay, timed: the whole lock; -Lock: another lock file; '' =
# the default gpu_job.lock ticket). -Warp (or RENODX_TW_TEST_WARP=1, or '--warp' in -Replay): on WARP (CPU), no lock.
# -NoLock: the caller already holds the GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [string]$OutDir = '', [string]$RingAdapter = '',
  [string[]]$Replay = @(), [switch]$SkipTests, [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repoRoot 'test\tw_map_replay'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_map_replay_$Architecture" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$flags = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations', '/I', $repoRoot)
$libraries = @('/link', '/OPT:REF', '/OPT:ICF', 'user32.lib', 'd3d11.lib', 'dxgi.lib', 'dxguid.lib', 'd3dcompiler.lib')
$adapter = @()
$adapterLibraries = @()
if ($RingAdapter -ne '') {
  # The ring's own headers (ReShade, Detours and the utils' dependencies) and libraries.
  $detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
  $adapter = @('/bigobj', '/I', "$repoRoot\external\reshade", '/I', "$repoRoot\external\frozen\include", '/I', "$repoRoot\external\gtl\include",
    '/I', "$repoRoot\external\Detours\include", '/FI', (Resolve-Path -LiteralPath $RingAdapter).Path)
  $adapterLibraries = @("$repoRoot\external\Detours\lib.$detoursArch\detours.lib", 'advapi32.lib')
}
& 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags @adapter "$testRoot\map_replay.cpp" "/Fe:map_replay_$Architecture.exe" @libraries @adapterLibraries
if ($LASTEXITCODE -ne 0) { throw 'Map replay compile failed' }
if (-not $SkipTests) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags "$testRoot\tests.cpp" "/Fe:map_replay_tests_$Architecture.exe" @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Map replay test compile failed' }
}
$kind = if ($Replay.Count -gt 0) { 'exclusive' } else { 'shared' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1' -or $Replay -contains '--warp'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_map_replay (GPU)' -Kind $kind -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  if (-not $SkipTests) {
    & (Join-Path $testBuild "map_replay_tests_$Architecture.exe")
    if ($LASTEXITCODE -ne 0) { throw 'Map replay tests failed' }
  }
  if ($Replay.Count -gt 0) {
    & (Join-Path $testBuild "map_replay_$Architecture.exe") @Replay
    if ($LASTEXITCODE -eq 2) { throw 'Map replay stopped (STOP line above)' }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
