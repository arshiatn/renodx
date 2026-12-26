# R-690's G3 (tests.cpp): twattila/ssr_resolve.cs from this tree on 64 frames of a 4K water view made on the GPU.
# -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\.
# g3_numbers.tsv / g3_frames.tsv beside the exe. The run holds a shared ticket of tools/tw's GPU lock (-Lock: another
# lock file). -NoLock: the caller already holds the GPU lock. -Edge: the bars EDGE alone (seconds). -Step build / run: the program alone, the
# runs of a built one alone.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$OutDir = '', [string]$Lock = '',
      [switch]$NoLock, [switch]$Edge, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ssr_resolve'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) "tw_ssr_resolve_test_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 `
    "$testRoot\tests.cpp" /Fe:ssr_resolve.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'SSR resolve test compile failed' }
}
if ($Step -eq 'build') { return }
Set-Location -LiteralPath $testBuild
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ssr_resolve G3 (GPU)' -Kind shared -NeedVramGb 4 -NeedRamGb 3 -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'ssr_resolve.exe') $repairRoot @(if ($Edge) { 'edge' }) | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'SSR resolve test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
