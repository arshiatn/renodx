# CUT-T1 (tests.cpp): camera_cut::Test's cases, mutants, control, A/A and cost. Run as x86 and amd64. CPU only (no GPU,
# no lock): the header has no D3D. -Replay <camera_cut.tsv> [-MoveLimit <units>]: recompute a game run's
# RENODX_TW_TEST_CAMERA_CUT=log: file instead (bit for bit at the header's limit; distributions per fps band).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$Replay = '', [string]$MoveLimit = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_camera_cut'
$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
$vsRoot = & $vswhere -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_camera_cut_$Architecture"  # the maintainer's excluded folder
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$flags = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/W4', '/I', $repairRoot)
& 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags "$testRoot\tests.cpp" /Fe:tw_camera_cut.exe
if ($LASTEXITCODE -ne 0) { throw 'Camera cut test compile failed' }
$exe = Join-Path $testBuild 'tw_camera_cut.exe'
if ($Replay) {
  if ($MoveLimit) { & $exe replay $Replay $MoveLimit } else { & $exe replay $Replay }
} else {
  & $exe
}
if ($LASTEXITCODE -ne 0) { throw 'Camera cut test failed' }
