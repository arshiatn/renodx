# The helper's rays on open surfaces and the sky (tests.cpp): specular occlusion and the reflections' share on an open or
# roofed ground, Path-Traced Ambient's sky on open surfaces, the fog's sky texels; the helper's own rt_path.cs_6_5.hlsl and
# rt_fog.cs_6_5.hlsl on the GPU. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Expect exact (default: the helper since its fixes) | now (the old helper's values hold, the exact ones fail: the bias seen).
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket). -Warp
# (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock.
param([string]$Bin = '', [ValidateSet('exact', 'now')][string]$Expect = 'exact', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_open_sky'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_open_sky'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:rt_open_sky.exe /link d3d12.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Open sky test compile failed' }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\TestGpu.psm1') -Force
$gpu = Enter-TestGpu -Note "tw_rt_open_sky $Expect (GPU)" -Lock $Lock -Warp:$Warp -NoLock:$NoLock
try {
  & (Join-Path $testBuild 'rt_open_sky.exe') $repairRoot $Bin $Expect | Tee-Object -FilePath (Join-Path $testBuild "last_run_$Expect.txt")
  if ($LASTEXITCODE -ne 0) { throw 'Open sky test failed' }
} finally {
  Exit-TestGpu $gpu
}
