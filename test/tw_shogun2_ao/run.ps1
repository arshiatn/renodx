# Shogun 2's GT-VBAO: noise tile, filter and history against NVIDIA's RTXPT (tests.cpp). On the graphics card, amd64.
# -Include: a renodx-twshogun2completeedition.addon64 build's folder (the embedded shaders' names; the tested ones are compiled by the
# test). -Rtxpt: the SDK's Rtxpt folder. -OutDir: where the program is built and run. -Step build / run: one half.
param([string]$OutDir = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [string]$Include = '', [string]$Rtxpt = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$external = Join-Path $repairRoot 'external'
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twshogun2completeedition.include' }
if ($Rtxpt -eq '') { $Rtxpt = Join-Path $tools 'nvsdk\RTXPT\Rtxpt' }
# Test programs only in the maintainer's excluded folder.
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $tools 'tw\testbin\tw_shogun2_ao') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $repairRoot $Include
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $ErrorActionPreference = 'Continue'  # clang-cl's warnings are no errors: its exit code alone
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 /D_CRT_SECURE_NO_WARNINGS -Wno-deprecated-declarations /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:shogun2_ao.exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'Shogun 2 ambient occlusion test compile failed' }
  $ErrorActionPreference = 'Stop'
  if ($Step -eq 'build') { exit 0 }
}
Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_shogun2_ao (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 2 -NeedRamGb 3
try {
  & (Join-Path $testBuild 'shogun2_ao.exe') $repairRoot $Rtxpt
  if ($LASTEXITCODE -ne 0) { throw 'Shogun 2 ambient occlusion test failed' }
} finally {
  Exit-GpuLock -Record $record
}
