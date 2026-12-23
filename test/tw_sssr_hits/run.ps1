# The screen-space reflections' hits (tests.cpp, X26) on the GPU: the shader compiled from this tree's twattila/ssr_march.hlsli
# twice (today's, and AMD's valid_hit as the control). -OutDir: where the test exe is built and run (ATN's
# antivirus-excluded test folder, tools\tw\testbin); else build\.
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself). -Base <another tree's root>: also R-088's byte
# proofs (the march and twattila/ssr_resolve.cs equal to that tree's to the bit; tests.cpp). -G1: R-690's G1 / G2 sweep
# (tests.cpp; g1_numbers.tsv beside the exe). -Units: the campaign map's scale and NVIDIA's two hit rules (tests.cpp;
# units_numbers.tsv). -Whole: the thickness of AMD's whole march (tests.cpp; whole_numbers.tsv). -BuildOnly: no run; -SkipBuild: the built exe.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$OutDir = '', [string]$Lock = '',
      [switch]$NoLock, [string]$Base = '', [switch]$G1, [switch]$Units, [switch]$Whole, [switch]$BuildOnly, [switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_sssr_hits'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) "tw_sssr_hits_test_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if (-not $SkipBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:sssr_hits.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'SSSR hits test compile failed' }
}
if ($BuildOnly) { return }
Set-Location -LiteralPath $testBuild
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_sssr_hits (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 2 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $exeArgs = @($repairRoot) + @(if ($Base) { (Resolve-Path -LiteralPath $Base).Path }) + @(if ($G1) { '--g1' }) + @(if ($Units) { '--units' }) + @(if ($Whole) { '--whole' })
  & (Join-Path $testBuild 'sssr_hits.exe') @exeArgs | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'SSSR hits test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
