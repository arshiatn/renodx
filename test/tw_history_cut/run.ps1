# CUT-T3 (tests.cpp, R-700): the add-on's own histories on a camera cut, the control (a history that ignores the flag)
# and two mutants, each of which must miss a bar. Run as x86 and amd64. CPU only (no GPU, no lock).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_history_cut'
$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
$vsRoot = & $vswhere -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_history_cut_$Architecture"  # the maintainer's excluded folder
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$flags = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/W4', '/I', $repairRoot)
& 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags "$testRoot\tests.cpp" /Fe:tw_history_cut.exe
if ($LASTEXITCODE -ne 0) { throw 'History cut test compile failed' }
& (Join-Path $testBuild 'tw_history_cut.exe')
if ($LASTEXITCODE -ne 0) { throw 'History cut test failed' }
# R-2941: every add-on with such a history asks for the cut under every anti-aliasing method.
& python -I -B (Join-Path $testRoot 'wiring.py') $repairRoot --faults
if ($LASTEXITCODE -ne 0) { throw 'An add-on does not ask for the camera cut' }
