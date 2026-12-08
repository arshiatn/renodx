# twattila/rt_debug.cs_5_0.hlsl's Point Light Shadows view on the light mask's ratio and bit words (tests.cpp), on the GPU: the
# shader compiled from this tree (-Tree another one, e.g. an older commit's export, with -Old for its CONTROL).
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Lock = '', [string]$Tree = '', [switch]$Old, [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_debug_view'
if ($Tree -eq '') { $Tree = $repairRoot }
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_debug_view'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:rt_debug_view.exe /link /OPT:REF d3d11.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'rt debug view test compile failed' }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\TestGpu.psm1') -Force
$gpu = Enter-TestGpu -Note 'tw_rt_debug_view (GPU)' -Lock $Lock -Warp:$Warp -NoLock:$NoLock
try {
  if ($Old) { & (Join-Path $testBuild 'rt_debug_view.exe') $Tree old } else { & (Join-Path $testBuild 'rt_debug_view.exe') $Tree }
  if ($LASTEXITCODE -ne 0) { throw 'rt debug view test failed' }
} finally {
  Exit-TestGpu $gpu
}
