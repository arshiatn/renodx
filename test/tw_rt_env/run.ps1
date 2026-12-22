# The paths' environment map (tests.cpp, R-2383): the helper's own rt_env_bake.hlsl, rt_env.hlsli and
# bc6u_compress.hlsl on the GPU, their bars and mutants. amd64.
# -BuildOnly: compile, no run; -NoBuild: run the -Out folder's exe. Two calls, so that no build slot waits for the GPU.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin). -Out: the test program's folder (testbin\tw_rt_env).
# The run is the graphics card's: about one minute alone, two beside other jobs. -Lock: a shared ticket of tools/tw's GPU lock while
# the exe runs (another lock file; '' = the default gpu_job.lock ticket). -NoLock: the caller already holds the GPU lock.
# -Warp (or RENODX_TW_TEST_WARP=1): on the processor, no lock; many times slower, never for a verdict.
param([string]$Bin = '', [string]$Out = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$BuildOnly, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_env'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
# Test programs only in the maintainer's excluded folder.
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_env' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:rt_env.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Environment map test compile failed' }
}
if ($BuildOnly) { return }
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_env (GPU)' -Kind shared -SettleS 0 -Lock $Lock -NeedVramGb 3 -NeedRamGb 1
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $name = if ($Warp) { 'last_run_warp.txt' } else { 'last_run_gpu.txt' }
  & (Join-Path $Out 'rt_env.exe') $repairRoot $Bin | Tee-Object -FilePath (Join-Path $Out $name)
  if ($LASTEXITCODE -ne 0) { throw "Environment map test failed (exit $LASTEXITCODE)" }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
