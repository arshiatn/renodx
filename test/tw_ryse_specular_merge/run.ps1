# Ryse's ray-traced specular occlusion merged into the game's screen-space reflections, through the tiled lighting's use
# of them, on the GPU (tests.cpp). Needs the add-on built (the repository's build\rysesonofrome.include\embed\
# rt_specular_merge.cso). -OutDir: where the test exe goes (default build\tw_ryse_specular_merge_test_<arch>).
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$OutDir = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ryse_specular_merge'
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path $repairRoot "build\tw_ryse_specular_merge_test_$Architecture" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot "$testRoot\tests.cpp" /Fe:ryse_specular_merge.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'Ryse specular merge test compile failed' }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\TestGpu.psm1') -Force
$gpu = Enter-TestGpu -Note 'tw_ryse_specular_merge (GPU)' -Lock $Lock -Warp:$Warp -NoLock:$NoLock
try {
  & (Join-Path $testBuild 'ryse_specular_merge.exe') $repairRoot | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Ryse specular merge test failed' }
} finally {
  Exit-TestGpu $gpu
}
