# MotionRecord's regression (f3-motion-test.cpp), x86, on the GPU.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock
# (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference='Stop'
& 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\Launch-VsDevShell.ps1' -Arch x86 -HostArch amd64 -SkipAutomaticLocation
$build = Join-Path $PSScriptRoot '../../build/astra_motion_test'
New-Item -ItemType Directory -Force -Path $build | Out-Null
Set-Location -LiteralPath $PSScriptRoot
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=i686-pc-windows-msvc /nologo /std:c++20 /EHsc /MT f3-motion-test.cpp "/Fe:$build/test.exe" "/Fo:$build/test.obj" /link d3d11.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Compile failed' }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\TestGpu.psm1') -Force
$gpu = Enter-TestGpu -Note 'tw_motion_record (GPU)' -Lock $Lock -Warp:$Warp -NoLock:$NoLock
try {
  & "$build/test.exe"
  if ($LASTEXITCODE -ne 0) { throw 'Motion record regression failed' }
} finally {
  Exit-TestGpu $gpu
}
