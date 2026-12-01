# mods::shader's native D3D11 injection buffers (tests.cpp: PushNativeD3D11Injection on the GPU, ReShade's command list
# mocked). No game build needed. Run as x86 (Attila's) and amd64. -Timing: case 8 alone, in its own process (amd64
# only, its default). -OutDir: where the test exe goes (default testbin\tw_injection_buffers_<arch>, the maintainer's
# excluded folder). The run holds a shared ticket of tools/tw's GPU lock (-Timing: the whole lock; -Lock: another lock
# file; '' = the default gpu_job.lock ticket). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the
# caller already holds the GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [switch]$Timing, [string]$OutDir = '', [string]$Lock = '',
      [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
# Case 8 is the 64-bit port's gate: amd64 only (the default with -Timing).
if ($Timing) {
  if ($PSBoundParameters.ContainsKey('Architecture') -and $Architecture -ne 'amd64') { throw '-Timing runs on amd64 only' }
  $Architecture = 'amd64'
}
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repoRoot 'test\tw_injection_buffers'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_injection_buffers_$Architecture" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repoRoot /I "$repoRoot\external\reshade" /I "$repoRoot\external\frozen\include" /I "$repoRoot\external\gtl\include" /I "$repoRoot\external\Detours\include" "$testRoot\tests.cpp" /Fe:injection_buffers.exe /link /OPT:REF /OPT:ICF user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Injection buffers test compile failed' }
$mode = @(if ($Timing) { 'timing' })
$kind = if ($Timing) { 'exclusive' } else { 'shared' }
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_injection_buffers (GPU)' -Kind $kind -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'injection_buffers.exe') @mode
  if ($LASTEXITCODE -ne 0) { throw 'Injection buffers test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
