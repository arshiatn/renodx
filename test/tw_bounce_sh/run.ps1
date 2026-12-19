# Directional Light Bounce's V1 (tests.cpp: shg_ design 8, items 1-6, and item 7). On the GPU, amd64 only: the shaders are the same on
# x86, and item 1 reads the x86 builds' (build32) shaders too.
# -Before: a folder of copies of the add-ons' embed folders before the change (<Before>\<game>\*.cso, the x86 ones from
# build32); item 1 and t only (items 2-7 run without it). Item 1 reads build\ and build32\ of this repository.
# -Items: which items (e.g. 24; all: 1234567; t alone: the passes' time). The run holds a shared ticket of tools/tw's GPU
# lock (t: the whole lock; -Lock: another lock file; '' = the default gpu_job.lock ticket). -Warp (or
# RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock; impractical at 3840 x 2160 (WARP draws item 4's 252 chains on the
# CPU). -NoLock: the caller already holds the GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Before, [string]$Items = '1234567', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_bounce_sh'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_sh'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:bounce_sh.exe /link d3d11.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Directional Light Bounce test compile failed' }
$kind = if ($Items -eq 't') { 'exclusive' } else { 'shared' }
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_bounce_sh (GPU)' -Kind $kind -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # PowerShell 5.1 drops an empty argument to a native program (the items then read as the build before): '-' for none.
  $beforeArgument = if ($Before) { $Before } else { '-' }
  & (Join-Path $testBuild 'bounce_sh.exe') $repairRoot $beforeArgument $Items |
    Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw "Directional Light Bounce test failed (exit $LASTEXITCODE)" }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
