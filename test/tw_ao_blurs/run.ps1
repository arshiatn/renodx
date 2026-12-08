# The game's AO blurs of white give 1 (or the fp16 step below, R-624) on the GPU at 3840 x 2160 (tests.cpp): the proof
# rt_scene.hpp's OnAmbientBlurDraw rests on, the games' dumped csos (only read): Attila, Thrones of Britannia, Rome II.
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ao_blurs'
$dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ao_blurs_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:ao_blurs.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'AO blurs test compile failed' }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\TestGpu.psm1') -Force
$gpu = Enter-TestGpu -Note "tw_ao_blurs $Architecture (GPU)" -Lock $Lock -Warp:$Warp -NoLock:$NoLock
try {
  & (Join-Path $testBuild 'ao_blurs.exe') "$dumps\dump_shader_twattila_pack\cso" B4026AF2 6203C824 "$dumps\dump_shader_twthronesofbritannia_pack\cso" B4026AF2 6203C824 "$dumps\dump_shader_twrome2_pack\cso" 41894C1F 7DDD84A3 | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'AO blurs test failed' }
} finally {
  Exit-TestGpu $gpu
}
