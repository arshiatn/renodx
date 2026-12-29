# GT-VBAO's per-sample math variants (tests.cpp): Attila's AO pass at BITMASK_VARIANT 0-3 on the GPU at 3840 x 2160,
# V0's bytes against -Base's bitmask.hlsli / bitmask_ssao.hlsli / depth_levels.hlsli (git), PNGs and the variants' .cso into -Png.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
# -Direction: tests.cpp --direction instead (the pass's surface direction against NVIDIA's own text; -Base isn't used).
# -Flat: tests.cpp --flat instead (open ground, a wall and a kerb under NVIDIA's bias; -Base isn't used).
# -LimitMinutes: the program is asked to end after it.
# -OutDir: where the program is built and run. -Step build / run: one half (the build queue's part, the GPU lock's part).
param([string]$Base = 'atn-mods', [string]$Png = '', [string]$Lock = '', [switch]$NoLock, [switch]$Direction, [switch]$Flat, [string]$OutDir = '',
      [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [double]$LimitMinutes = 10)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_gtvbao_variants'
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_gtvbao_variants') (Split-Path -Leaf $repairRoot) }
$mode = @(if ($Direction) { '--direction' } elseif ($Flat) { '--flat' })
if ($Png -eq '') { $Png = Join-Path $testBuild 'png' }
$baseCopies = Join-Path $testBuild 'base'
New-Item -ItemType Directory -Force -Path $baseCopies | Out-Null
Set-Location -LiteralPath $repairRoot
foreach ($file in @('bitmask.hlsli', 'bitmask_ssao.hlsli', 'depth_levels.hlsli')) {
  $text = (& git show "${Base}:src/games/twattila/$file") -join "`n"
  if ($LASTEXITCODE -ne 0) { throw "git show $Base $file failed" }
  [IO.File]::WriteAllText((Join-Path $baseCopies $file), $text + "`n")
}
if ($Step -ne 'run') {
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  # PowerShell 5.1 turns a native tool's stderr (clang-cl's warnings, the test's messages) into errors under 'Stop':
  # judge clang-cl and the test by their exit codes alone.
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT `
    /DNOMINMAX /DWIN32=1 "/I$repairRoot" "$testRoot\tests.cpp" /Fe:gtvbao_variants.exe `
    /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib dxguid.lib 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'GT-VBAO variants test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
$ErrorActionPreference = 'Stop'
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_gtvbao_variants (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 2 -NeedRamGb 3 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $ErrorActionPreference = 'Continue'
  Invoke-OnCard (Join-Path $testBuild 'gtvbao_variants.exe') (@($repairRoot, $baseCopies, $Png) + $mode) -Minutes $LimitMinutes -NoLock |
    Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'GT-VBAO variants test failed' }
} finally {
  $ErrorActionPreference = 'Stop'
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
