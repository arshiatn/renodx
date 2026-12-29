# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock
# ticket). -NoLock: the caller already holds the GPU lock.
# -Root: another tree's src (a mutant's: it must fail); -OutDir: where the test is built and run. -BuildOnly / -RunOnly:
# one half (a build slot is not held while the run waits for its ticket). -Stuck: the exe's planted wait without an end.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [string]$Lock = '', [switch]$NoLock,
      [string]$Root = '', [string]$OutDir = '', [switch]$BuildOnly, [switch]$RunOnly, [switch]$Stuck)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Root -eq '') { $Root = $repairRoot }
$testRoot = Join-Path $repairRoot 'test\tw_fg_initialization'
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path $repairRoot "build\astra_fg_init_test_$Architecture" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $Root /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:fg_recovery.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'FG initialization regression compile failed' }
}
if ($BuildOnly) { return }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_fg_initialization (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 3 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild "fg_recovery.exe") $Root $(if ($Stuck) { 'stuck' })
  if ($LASTEXITCODE -ne 0) { throw "FG initialization regression failed" }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}

