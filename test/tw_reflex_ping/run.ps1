# PC Latency Stats' ping on the game's NVAPI path (tests.cpp; CPU only, its windows on a desktop of their own).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_reflex_ping_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$detours = "$repairRoot\external\Detours\lib.$(if ($Architecture -eq 'x86') { 'X86' } else { 'X64' })\detours.lib"
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:reflex_ping.exe /link /OPT:REF /OPT:ICF $detours user32.lib advapi32.lib d3d11.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Reflex ping test compile failed' }
foreach ($module in @(@{ Name = 'reflex_unload'; Define = '/DREFLEX_PINNED' }, @{ Name = 'reflex_unload_unpinned'; Define = '/DCONTROL_REFLEX_UNPINNED' })) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /LD /DNOMINMAX /DWIN32=1 $module.Define -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$PSScriptRoot\unload.cpp" "/Fe:$($module.Name).dll" /link /OPT:REF /OPT:ICF $detours user32.lib advapi32.lib d3d11.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Reflex ping module compile failed' }
}
& (Join-Path $testBuild 'reflex_ping.exe')
if ($LASTEXITCODE -ne 0) { throw 'Reflex ping test failed' }
