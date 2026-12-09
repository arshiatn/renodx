# FF-T1..T8 (R-152 F1a, d20_r152_f1a.md section 4): utils::windowing::ApplyFakeFullscreen against a counting window
# procedure on a desktop of its own (nothing shows on or takes focus from the user's screen). CPU only: no GPU lock.
# -Architecture: x86 and amd64 by default (the fake fullscreen's users are 32- and 64-bit TW games), each in its own
# dev shell. New code: every case passes in two runs with identical count lines (A/A; FF-T5's path is the scheduler's,
# so its line is left out of the comparison). -Base <rev>: the control, tests.cpp against <rev>'s src\utils (git
# archive into the build folder, first on the include path); tests.cpp --base requires exactly T2, T3, T4, T6 to fail
# and every case to show the base counts, else the test does not see the change. Exit 2 = SKIP-DESKTOP.
param([ValidateSet('x86', 'amd64')][string[]]$Architecture = @('x86', 'amd64'), [string]$Base = '')
$ErrorActionPreference = 'Stop'
if ($Architecture.Count -gt 1) {
  foreach ($arch in $Architecture) {
    $childArgs = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $PSCommandPath, '-Architecture', $arch)
    if ($Base -ne '') { $childArgs += @('-Base', $Base) }
    & powershell @childArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  }
  exit 0
}
$arch = $Architecture[0]
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repoRoot 'test\tw_fake_fullscreen'
$external = Join-Path $repoRoot 'external'
$suffix = if ($Base -eq '') { $arch } else { "${arch}_base" }
$testBuild = Join-Path $repoRoot "build\tw_fake_fullscreen_$suffix"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$sourceRoot = $repoRoot
$exeArgs = @()
if ($Base -ne '') {
  $sourceRoot = Join-Path $testBuild 'base'
  if (Test-Path -LiteralPath $sourceRoot) { Remove-Item -LiteralPath $sourceRoot -Recurse -Force }
  $zip = Join-Path $testBuild 'base_utils.zip'
  & git -C $repoRoot archive --format=zip -o $zip $Base src/utils
  if ($LASTEXITCODE -ne 0) { throw "git archive $Base src/utils failed" }
  Expand-Archive -LiteralPath $zip -DestinationPath $sourceRoot -Force
  $exeArgs = @('--base')
}
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $arch -HostArch amd64 -SkipAutomaticLocation | Out-Null
$triple = if ($arch -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=$triple /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 `
  /I $sourceRoot /I "$external\reshade" /I "$external\gtl\include" "$testRoot\tests.cpp" /Fe:fake_fullscreen.exe `
  /link /OPT:REF /OPT:ICF user32.lib
if ($LASTEXITCODE -ne 0) { throw "tw_fake_fullscreen $arch compile failed" }
$runs = if ($Base -eq '') { 2 } else { 1 }
$countLines = @()
for ($run = 1; $run -le $runs; ++$run) {
  $output = @(& (Join-Path $testBuild 'fake_fullscreen.exe') @exeArgs)
  $code = $LASTEXITCODE
  $output | ForEach-Object { "[$suffix run $run] $_" }
  if ($code -eq 2) { 'SKIP-DESKTOP'; exit 2 }
  if ($code -ne 0) { throw "tw_fake_fullscreen $suffix run $run failed (exit $code)" }
  $countLines += , ((@($output | Where-Object { $_ -like 'FF-T*' -and $_ -notlike 'FF-T5 *' })) -join "`n")
}
if ($runs -eq 2 -and $countLines[0] -ne $countLines[1]) { throw "tw_fake_fullscreen $arch A/A: the count lines differ between the runs" }
"tw_fake_fullscreen $suffix PASS"
