# Attila's soldier shadows under the rays (tests.cpp): the UnitDistances hook's index 16 in each state of Ray-Traced
# Shadows Only; Two Shadow Cascades Under Rays over the shadow setup's code in Attila's empire.retail.dll (Steam folder),
# then in Thrones of Britannia's where it is installed.
# Needs the Attila addon built in build32 (rt_scene.hpp includes its embedded shaders: build32\
# twattila.include). Run as x86 (the game's) and amd64. Part 8: Rome II's shadow cascades over its DLL where installed.
# -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_unit_shadows'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) "tw_unit_shadows_test_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$archBuild = Join-Path $repairRoot $(if ($Architecture -eq 'x86') { 'build32' } else { 'build' })  # this arch's build (R-910)
$detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
Assert-BuiltShaders $repairRoot "$archBuild\twattila.include"
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$archBuild\twattila.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:unit_shadows.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Unit shadows test compile failed' }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $testBuild 'unit_shadows.exe')
if ($LASTEXITCODE -ne 0) { throw 'Unit shadows test failed' }
# Thrones of Britannia (its shadow setup and Render the same code, its rows the same): parts 6 and 7 over its DLL too.
$thrones = 'C:\Games\Total War Saga Thrones of Britannia\empire.retail.dll'
if (Test-Path -LiteralPath $thrones) {
  Invoke-OnCard (Join-Path $testBuild 'unit_shadows.exe') $thrones
  if ($LASTEXITCODE -ne 0) { throw "Unit shadows test failed over Thrones' empire.retail.dll" }
}
