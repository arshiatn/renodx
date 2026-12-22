# NVIDIA's adaptive light sampling in the helper (tests.cpp, R-2536 step N1): NVIDIA's own passes in our order, the picks,
# the first surface; every planted fault must be caught. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxdi: RTXDI-Library's root. -Rtxpt: RTXPT 303b408's root, -Donut: the
# Donut e50042f4 it pins (both the maintainer's local copies, never in this repository). -Out: the test program's folder.
# On the graphics card, under a shared ticket of tools/tw's GPU lock (about 2 minutes).
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Rtxpt = '', [string]$Donut = '', [string]$Out = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Rtxpt -eq '') { $Rtxpt = Join-Path $tools 'nvsdk\RTXPT' }
if ($Donut -eq '') { $Donut = Join-Path $tools 'nvsdk\newest_1221\Donut_rtxpt_pin' }
if ($Out -eq '') { $Out = Join-Path $tools 'tw\testbin\tw_rt_neeat' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS "/I$Rtxpt\Rtxpt\Shaders" (Join-Path $PSScriptRoot 'tests.cpp') /Fe:rt_neeat.exe /link d3d12.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'NEE-AT test compile failed' }
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = $null
Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_neeat (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  & (Join-Path $Out 'rt_neeat.exe') $repairRoot $Bin "$Rtxdi\Include" $Rtxpt "$Donut\include" $Out | Tee-Object -FilePath (Join-Path $Out 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'NEE-AT test failed' }
} finally {
  Exit-GpuLock -Record $record
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
