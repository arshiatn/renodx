# The paths' environment map (tests.cpp, R-2383): the helper's own rt_env_bake.hlsl and rt_env.hlsli on the GPU, their bars
# and mutants. amd64.
# -Expect known (default): E-1 may fail where the exe proves that no environment map can pass it, and on S5, which the fit
# misses (exit 3); every other bar must hold. -Expect all: E-1 too.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin). -Out: the test program's folder (testbin\tw_rt_env).
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket). -Warp
# (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock.
param([ValidateSet('known', 'all')][string]$Expect = 'known', [string]$Bin = '', [string]$Out = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_env'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_env' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:rt_env.exe /link d3d12.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Environment map test compile failed' }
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_env (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $name = if ($Warp) { 'last_run_warp.txt' } else { 'last_run_gpu.txt' }
  & (Join-Path $Out 'rt_env.exe') $repairRoot $Bin | Tee-Object -FilePath (Join-Path $Out $name)
  if ($LASTEXITCODE -ne 0 -and -not ($LASTEXITCODE -eq 3 -and $Expect -eq 'known')) { throw "Environment map test failed (exit $LASTEXITCODE)" }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
