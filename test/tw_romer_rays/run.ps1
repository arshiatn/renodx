# Rome Remastered's ray tracing host on the GPU (tests.cpp) with the addon's own shaders (build\twromeremastered.include:
# build renodx-twromeremastered.addon64 first) and the game's forward PBR pixel shader 52170167 from the dump's DXBC
# (-Pbr; tools\tw\romeremastered\rr_dxbc, extracted from FeralShaders). The game is 64-bit: amd64 only.
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Pbr = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\romeremastered\rr_dxbc\0x52170167.ps_5_0.cso', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_romer_rays'
$testBuild = Join-Path $repairRoot 'build\tw_romer_rays_test'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\build\twromeremastered.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:romer_rays.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib dxgi.lib d3dcompiler.lib shell32.lib ole32.lib advapi32.lib
if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered rays test compile failed' }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\TestGpu.psm1') -Force
$gpu = Enter-TestGpu -Note 'tw_romer_rays (GPU)' -Lock $Lock -Warp:$Warp -NoLock:$NoLock
try {
  & (Join-Path $testBuild 'romer_rays.exe') $Pbr
  if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered rays test failed' }
} finally {
  Exit-TestGpu $gpu
}
