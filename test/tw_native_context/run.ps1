# The ray tracing's context lookup (tests.cpp): rt_core.hpp's NativeContext against v157's, the same answers and the cost
# a call; rt_scene.hpp's constant-buffer point lights (Rome II's), read and cost a call; the instanced light draws' lights in
# v160's order, to the bit, and the cost of a frame's sort; Trace's light pick against the old one, to the bit, and its
# cost; on the graphics card (a shared GPU ticket). Needs the Attila addon built in build32 (rt_scene.hpp includes its embedded shaders:
# build32\twattila.include; amd64: build\twattila.include). Run as x86 (the game's) and amd64. -OutDir: where the test program is built and run (test
# programs only in the maintainer's excluded folder: testbin by default).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86',
      [string]$OutDir = (Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_native_context_$Architecture") (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_native_context'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$archBuild = Join-Path $repairRoot $(if ($Architecture -eq 'x86') { 'build32' } else { 'build' })  # this arch's build (R-910)
$detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
Assert-BuiltShaders $repairRoot "$archBuild\twattila.include"
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$archBuild\twattila.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:native_context.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Native context test compile failed' }
$record = $null
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_native_context ($Architecture)" -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 1
}
try {
  & (Join-Path $OutDir 'native_context.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Native context test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
