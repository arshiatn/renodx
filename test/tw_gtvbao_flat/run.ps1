# GT-VBAO on flat ground over a pitch sweep (tests.cpp): on the GPU, R.U.S.E.'s ground_vbao.cs_5_0.hlsl by default or the
# -Shader given (a fix's copy, or its control); -ExactDepth 1: its options.y (Exact Depth Samples).
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock
# (gpu_lock.py has no re-entry: it would wait on itself).
# Rough Diffuse (R-851 S3, tests.cpp's head): -Lobe the S3-FLAT probe of twattila/bitmask.hlsli; -LobeShader the -Shader
# (R.U.S.E.'s by default) with BITMASK_DIFFUSE_ROUGHNESS defined as r against the pass as built (options.z 0), at 4K.
param([string]$Shader = '', [string]$ExactDepth = '0', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$Lobe,
      [switch]$LobeShader)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_gtvbao_flat'
if ($Shader -eq '') { $Shader = Join-Path $repairRoot 'src\games\ruse\ground_vbao.cs_5_0.hlsl' }
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_gtvbao_flat'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:gtvbao_flat.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'GT-VBAO flat ground test compile failed' }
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_gtvbao_flat (GPU)' -Kind 'shared' -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $arguments = @($Shader, $ExactDepth)
  if ($Lobe) { $arguments = @('--lobe', $repairRoot) }
  if ($LobeShader) { $arguments = @('--lobe-shader', $Shader) }
  & (Join-Path $testBuild 'gtvbao_flat.exe') @arguments | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'GT-VBAO flat ground test failed (the control)' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
