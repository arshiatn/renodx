# Directional Light Bounce's V1 (tests.cpp: shg_ design 8, items 1-6, items 7 and 8). On the GPU, amd64 only: the shaders are the same on
# x86, and item 1 reads the x86 builds' (build32) shaders too.
# -Before: a folder of copies of the add-ons' embed folders before the change (<Before>\<game>\*.cso, the x86 ones from
# build32); item 1 and t only (items 2-8 run without it). Item 1 reads build\ and build32\ of this repository.
# -Items: which items (e.g. 24; all: 12345678; t alone: the passes' time). The run holds a shared ticket of tools/tw's GPU
# lock (t: the whole lock; -Lock: another lock file; '' = the default gpu_job.lock ticket).
# -Step build / run: one half (the build queue's part, the GPU lock's part).
# -NoLock: the caller already holds the GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Before, [string]$Items = '12345678', [string]$Lock = '', [switch]$NoLock,
      [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_bounce_sh'
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_sh'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:bounce_sh.exe /link d3d11.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Directional Light Bounce test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
$kind = if ($Items -eq 't') { 'exclusive' } else { 'shared' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # One 4K scene at a time (tests.cpp FreeReleased). The note is a new one: the lock knows a job's need by its script and note, and
  # under the old note it took 57 GB.
  $need = if ($Items -eq 't') { @{} } else { @{ NeedVramGb = 4; NeedRamGb = 3 } }
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_bounce_sh, one scene at a time (GPU)' -Kind $kind -SettleS 0 -Lock $Lock @need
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
}
