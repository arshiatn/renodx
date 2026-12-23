# Dead Unit Detail of Warhammer and Warhammer II on the games' own code (tests.cpp). No graphics card, no game start: the programs'
# files are only read. A game that is not installed is left out, with a line; none installed is a failure.
# -OutDir: where the test exe is built and run (the maintainer's excluded folder, tools\tw\testbin, by default).
param([string]$Warhammer = 'C:\Program Files\Epic Games\TWWarhammer\Warhammer.exe',
      [string]$Warhammer2 = 'C:\Program Files (x86)\Steam\steamapps\common\Total War WARHAMMER II\Warhammer2.exe', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_dead_units') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & vswhere.exe -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$exe = Join-Path $testBuild 'dead_units.exe'
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations -Wno-register /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" (Join-Path $PSScriptRoot 'tests.cpp') "/Fe:$exe" /link "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib
if ($LASTEXITCODE -ne 0) { throw 'dead units test compile failed' }
if ($env:RENODX_TW_TEST_STEP -eq 'build') { return }
$ran = 0
$failed = 0
foreach ($game in @(@('wh1', $Warhammer), @('wh2', $Warhammer2))) {
  if (-not (Test-Path -LiteralPath $game[1])) { "$($game[0]): not installed, left out ($($game[1]))"; continue }
  ++$ran
  & $exe $game[0] $game[1] | Tee-Object -FilePath (Join-Path $testBuild "$($game[0]).last_run.txt")
  if ($LASTEXITCODE -ne 0) { ++$failed }
}
if ($ran -eq 0 -or $failed -ne 0) { throw "dead units: $failed of $ran games failed" }
