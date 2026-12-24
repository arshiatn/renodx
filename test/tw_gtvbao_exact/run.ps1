# GT-VBAO's Exact Depth Samples (tests.cpp): every shader with it, built against the builds before. The GPU, amd64.
# -Before: a folder of copies of the add-ons' embed folders before the change (<Before>\<game>\*.cso, the x86 ones from
# build32). Reads build\ and build32\ of this repository.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock).
# -NoLock: the caller already holds the GPU lock.
# -UnitsBase <commit before the campaign map's scale>: tests.cpp's --units part alone (the 13 Total War passes, compiled here by
# units.py from that commit and from this tree; no add-on build), on the card. -OutDir: another folder than testbin's.
# -ShareBase <commit before the view's share>: tests.cpp's --share part alone (the line-sweep passes below 100 % render scale), as -UnitsBase.
# -Fxc: the compiler (a cached one). RENODX_TW_TEST_STEP=build (with -UnitsBase / -ShareBase): compiled, not run;
# then -SkipBuild: run, not compiled (a build slot is not held while the run waits for its ticket).
param([string]$Before, [string]$Lock = '', [switch]$NoLock, [string]$UnitsBase = '', [string]$ShareBase = '', [string]$OutDir = '', [string]$Fxc = '', [switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_gtvbao_exact'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_gtvbao_exact') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $SkipBuild) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot "$testRoot\tests.cpp" /Fe:gtvbao_exact.exe /link d3d11.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'GT-VBAO exact depth test compile failed' }
}
if ($ShareBase) {
  . (Join-Path $repairRoot 'test\tw_run_on_card.ps1')
  if (-not $Fxc) { $Fxc = 'D:\Dev\renodx\bin\fxc.exe' }
  if (-not $SkipBuild) {
    & python -I -B (Join-Path $testRoot 'units.py') --share --base $ShareBase --out (Join-Path $testBuild 'share') --fxc $Fxc
    if ($LASTEXITCODE -ne 0) { throw 'a line-sweep GT-VBAO pass does not compile' }
  }
  Invoke-OnCard (Join-Path $testBuild 'gtvbao_exact.exe') @('--share', (Join-Path $testBuild 'share\before'), (Join-Path $testBuild 'share\after')) -Minutes 4 -VramGb 3 -RamGb 3 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw 'GT-VBAO below 100 % render scale failed' }
  return
}
if ($UnitsBase) {
  . (Join-Path $repairRoot 'test\tw_run_on_card.ps1')
  if (-not $Fxc) { $Fxc = 'D:\Dev\renodx\bin\fxc.exe' }
  if (-not $SkipBuild) {
    & python -I -B (Join-Path $testRoot 'units.py') --base $UnitsBase --out (Join-Path $testBuild 'units') --fxc $Fxc
    if ($LASTEXITCODE -ne 0) { throw 'a GT-VBAO pass does not compile' }
  }
  Invoke-OnCard (Join-Path $testBuild 'gtvbao_exact.exe') @('--units', (Join-Path $testBuild 'units\before'), (Join-Path $testBuild 'units\after')) -Minutes 4 -VramGb 3 -RamGb 4 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw 'the campaign map''s scale in GT-VBAO failed' }
  return
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_gtvbao_exact (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'gtvbao_exact.exe') $repairRoot $Before | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'GT-VBAO exact depth test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
