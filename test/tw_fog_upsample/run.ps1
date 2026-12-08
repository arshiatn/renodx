# twattila/rt_fog.hlsli's depth-aware upsample of the ray-traced fog (tests.cpp), on the GPU: the shader compiled from this tree.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock
# (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_fog_upsample'
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_fog_upsample'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:fog_upsample.exe /link /OPT:REF d3d11.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'fog upsample test compile failed' }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\TestGpu.psm1') -Force
$gpu = Enter-TestGpu -Note 'tw_fog_upsample (GPU)' -Lock $Lock -Warp:$Warp -NoLock:$NoLock
try {
  & (Join-Path $testBuild 'fog_upsample.exe') $repairRoot
  if ($LASTEXITCODE -ne 0) { throw 'fog upsample test failed' }
} finally {
  Exit-TestGpu $gpu
}
