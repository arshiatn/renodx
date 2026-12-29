# DLSS / XeSS Sharpness' NVSharpen pass against NVIDIA's shipped shader (tests.cpp; on the GPU, no window). -Architecture x86: as the
# 32-bit add-on compiles it. The compile goes
# through tools\tw's build queue, the run under a small shared ticket of its GPU lock (-NoLock: the caller holds it). Needs a
# twattila build's include folder (hdr_to_screen, the swap chain shaders): -Include, by default build\twattila.include.
# -Shaders: another folder with src\games\twattila's shaders (a planted fault's: it must fail).
param([string]$Include = '', [string]$Shaders = '', [switch]$NoLock, [ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Shaders -eq '') { $Shaders = Join-Path $repairRoot 'src\games\twattila' }
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nis_sharpen'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
# /LARGEADDRESSAWARE as the 32-bit games' own exes: the x86 run peaks at 1.6 GB, and in 2 GB of addresses it aborted at random.
& python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$(if ($Architecture -eq 'x86') { 'i686' } else { 'x86_64' })-pc-windows-msvc" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:nis_sharpen.exe /link /OPT:REF /OPT:ICF /LARGEADDRESSAWARE "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'NIS sharpen test compile failed' }
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_nis_sharpen (GPU)' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 2
}
try {
  & (Join-Path $testBuild 'nis_sharpen.exe') $Shaders
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($code -ne 0) { throw 'NIS sharpen test failed' }
