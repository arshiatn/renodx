# GT-VBAO's Exact Depth Samples (tests.cpp): every shader with it, built against the builds before. The GPU, amd64.
# -Before: a folder of copies of the add-ons' embed folders before the change (<Before>\<game>\*.cso, the x86 ones from
# build32). Reads build\ and build32\ of this repository.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock). -Warp
# (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock.
param([string]$Before, [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_gtvbao_exact'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_gtvbao_exact'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot "$testRoot\tests.cpp" /Fe:gtvbao_exact.exe /link d3d11.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'GT-VBAO exact depth test compile failed' }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\TestGpu.psm1') -Force
$gpu = Enter-TestGpu -Note 'tw_gtvbao_exact (GPU)' -Lock $Lock -Warp:$Warp -NoLock:$NoLock
try {
  & (Join-Path $testBuild 'gtvbao_exact.exe') $repairRoot $Before | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'GT-VBAO exact depth test failed' }
} finally {
  Exit-TestGpu $gpu
}
