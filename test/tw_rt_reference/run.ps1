# The reference build's samplers (tests.cpp: rt_reference.hlsli's random numbers, disk, cosine directions, basis, visible
# normals with their G2 / G1 weight, Sobol points) on the GPU against their closed forms. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Dump: a folder for each sampler's inputs and outputs (tools/tw/reference/xcheck reads them).
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
# -BuildOnly / -RunOnly: one half (a build slot is not held while the run waits for its ticket).
param([string]$Bin = '', [string]$Dump = '', [string]$Lock = '', [switch]$NoLock, [switch]$BuildOnly, [switch]$RunOnly)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_reference'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_reference'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Dump -ne '') { New-Item -ItemType Directory -Force -Path $Dump | Out-Null }
Set-Location -LiteralPath $testBuild
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:rt_reference.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Reference sampler test compile failed' }
}
if ($BuildOnly) { return }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_reference (GPU)' -Kind shared -NeedVramGb 2 -NeedRamGb 3 -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $arguments = @($repairRoot, $Bin)
  if ($Dump -ne '') { $arguments += $Dump }
  & (Join-Path $testBuild 'rt_reference.exe') @arguments | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Reference sampler test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
