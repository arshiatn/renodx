# twattila/ao_readers.hpp (tests.cpp): Pharaoh's building pools read the rays' AO at their t_ssao slot under Ray-Traced AO,
# the game's view back after each draw, the controls the game's; the pools' own bytes (the game's dump) sample t_ssao at
# the listed slots. On the GPU, amd64 (Pharaoh's). Needs build32\twattila.include (a renodx-twattila.addon32 build: rt_scene.hpp's
# embedded shaders).
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock
# (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Lock = '', [switch]$Warp, [switch]$NoLock, [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ao_readers'
$external = Join-Path $repairRoot 'external'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ao_readers'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\build32\twattila.include" /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" /Fe:ao_readers.exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'AO readers test compile failed' }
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ao_readers (GPU)' -Kind 'shared' -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'ao_readers.exe') (Join-Path $Dumps 'dump_shader_twpharaohdynasties_pack\cso')
  if ($LASTEXITCODE -ne 0) { throw 'AO readers test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
