# The colour DLSS gets in Ryse, Rome Remastered and Warhammer III (tests.cpp, its bars): each game's own hooks and shaders on the
# graphics card. Build the three add-ons first (build\<game>.include); the games are 64-bit. -Out: where the programs go;
# -Source: another tree's src before this one's (planted faults).
param([string[]]$Games = @('ryse', 'rome', 'wh3'), [string]$Out = '', [string]$Source = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $Out) { $Out = Join-Path $root 'build\tw_linear_dlss_test' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$folders = @{ ryse = 'rysesonofrome'; rome = 'twromeremastered'; wh3 = 'twwarhammer3' }
$programs = @()
if ($env:RENODX_TW_TEST_STEP -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
}
Set-Location -LiteralPath $Out
foreach ($game in $Games) {
  $program = Join-Path $Out "linear_dlss_$game.exe"
  $programs += $program
  if ($env:RENODX_TW_TEST_STEP -eq 'run') { continue }
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $root "$root\build\$($folders[$game]).include"
  $first = if ($Source) { @('/I', $Source) } else { @() }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "/DGAME_$($game.ToUpper())" -Wno-deprecated-declarations @first /I $root /I "$root\build\$($folders[$game]).include" /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" /I "$root\external\DLSS\include" "$PSScriptRoot\tests.cpp" "/Fo$Out\linear_dlss_$game.obj" "/Fe:$program" /link /OPT:REF /OPT:ICF advapi32.lib user32.lib d3d11.lib dxgi.lib d3dcompiler.lib "$root\external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw "$game does not compile" }
}
$record = if ($env:RENODX_TW_TEST_STEP -ne 'build') { Enter-CardTicket 'tw_linear_dlss' 2 1 -NoLock:$NoLock }
$failed = 0
try {
  foreach ($program in $programs) {
    Invoke-OnCard -Exe $program -Minutes 1 -NoLock
    if ($LASTEXITCODE -ne 0) { $failed++ }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($failed -ne 0) { throw "$failed of $($programs.Count) games fail" }
