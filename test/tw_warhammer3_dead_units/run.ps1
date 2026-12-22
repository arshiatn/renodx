# Warhammer III's Dead Unit Detail on the game's own code (tests.cpp): the CPU alone, no game start, no GPU.
# -Exe: the installed game's exe, only read. -OutDir: where the test exe is built and run (ATN's antivirus-excluded test
# folder, tools\tw\testbin); else build\.
param([string]$Exe = 'C:\Program Files (x86)\Steam\steamapps\common\Total War WARHAMMER III\Warhammer3.exe', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_warhammer3_dead_units'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) 'tw_warhammer3_dead_units'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$detours = Join-Path $repairRoot 'external\Detours'
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:dead_units.exe /link /OPT:REF /OPT:ICF user32.lib "$detours\lib.X64\detours.lib"
if ($LASTEXITCODE -ne 0) { throw 'Dead units test compile failed' }
& (Join-Path $testBuild 'dead_units.exe') $Exe
if ($LASTEXITCODE -ne 0) { throw 'Dead units test failed' }
