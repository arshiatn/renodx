# Attila's grass and tree LOD scaling (tests.cpp): graphics_hooks.hpp's ScaleModelLods (OnDrawScrub, OnDrawTree) against
# v157's one-model cache: the same distances after every call, and the cost a call. Needs the Attila addon built in build32
# (graphics_hooks.hpp includes object_motion.hpp's embedded shaders: build32\twattila.include; amd64: build\twattila.include). Run as x86 (the game's)
# and amd64.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_scrub_lods'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $repairRoot "build\tw_scrub_lods_test_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$archBuild = Join-Path $repairRoot $(if ($Architecture -eq 'x86') { 'build32' } else { 'build' })  # this arch's build (R-910)
$detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' (Get-TreePart "$archBuild\twattila.include" $Architecture) "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$archBuild\twattila.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:scrub_lods.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Scrub LOD test compile failed' }
& (Join-Path $testBuild 'scrub_lods.exe')
if ($LASTEXITCODE -ne 0) { throw 'Scrub LOD test failed' }
