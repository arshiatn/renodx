# twattila aa.hlsli AaFrameGamma22 (tests.cpp): DLAA's and CMAA2's passes at the frame's gamma, their built csos against
# the builds before the change. On the GPU, amd64 (the csos are the same for x86). -Before / -After: embed folders, comma-
# separated, in pairs, e.g. -Before <copy of build32\twattila.include\embed before> -After build32\twattila.include\embed.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock
# (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Before, [string]$After, [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$befores = @($Before -split ',')
$afters = @($After -split ',')
$ErrorActionPreference = 'Stop'
if ($befores.Count -eq 0 -or $befores.Count -ne $afters.Count) { throw 'Give -Before and -After folders in pairs' }
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_aa_frame_gamma'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_aa_frame_gamma'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:aa_frame_gamma.exe /link d3d11.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'AA frame gamma test compile failed' }
$arguments = for ($i = 0; $i -lt $befores.Count; ++$i) { $befores[$i]; $afters[$i] }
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_aa_frame_gamma (GPU)' -Kind 'shared' -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'aa_frame_gamma.exe') @arguments
  if ($LASTEXITCODE -ne 0) { throw 'AA frame gamma test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
