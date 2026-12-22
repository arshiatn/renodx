# The helper's scene data passes (tests.cpp): what rt_scene_data.cs_6_5.hlsl and rt_compact.cs_6_5.hlsl write against a CPU
# model, byte for byte, on the GPU. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Other: another tree's src\games\twattila\dlaa_helper, whose two kernels must write the same.
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket). -Warp
# (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock. -Alone: an exclusive ticket and
# D3D12's debug layer (the first run of changed ray tracing builds). -NoRays: without part 7, the ray tracing builds.
# -CompileOnly, then -NoCompile: the exe, then its run.
param([string]$Bin = '', [string]$Other = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$Alone, [switch]$NoRays, [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_scene_data_stores'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_scene_data_stores'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:scene_data_stores.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Scene data test compile failed' }
}
if ($CompileOnly) { return }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$callerDebug = $env:RENODX_TW_TEST_DEBUG_LAYER
$callerNoRays = $env:RENODX_TW_TEST_NO_RAYS
if ($Alone) { $env:RENODX_TW_TEST_DEBUG_LAYER = '1' }
if ($NoRays) { $env:RENODX_TW_TEST_NO_RAYS = '1' }
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $kind = if ($Alone) { @{ Kind = 'exclusive' } } else { @{ Kind = 'shared'; NeedVramGb = 3; NeedRamGb = 1 } }
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_scene_data_stores (GPU)' @kind -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $arguments = @($repairRoot, $Bin) + @($Other | Where-Object { $_ })
  & (Join-Path $testBuild 'scene_data_stores.exe') @arguments | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Scene data test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
  $env:RENODX_TW_TEST_DEBUG_LAYER = $callerDebug
  $env:RENODX_TW_TEST_NO_RAYS = $callerNoRays
}
