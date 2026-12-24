# Game's Own Mid Tones (R-2444): Attila's t00 to t10 on the graphics card, the row off against the code before it to the bit, the
# row on against the game's own formula (tests.cpp has the bars). Expected about 1 minute on the card, stopped after 3.
# -Before: a commit without the row that has every shader tests.cpp draws. -OutDir: where the test is built and run (else tools\tw\testbin, the maintainer's excluded
# folder). RENODX_TW_TEST_STEP=build: built, not run (no build slot is held while the run waits for its card ticket); -NoBuild:
# only the run. -NoLock: the caller holds the GPU lock.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$Before = '9677bf1e6', [string]$OutDir = '',
      [switch]$NoBuild, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OutDir) { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_mid_tones') (Split-Path -Leaf $repairRoot) }
$testBuild = Join-Path $OutDir "tw_mid_tones_$Architecture"
$beforeTree = Join-Path $testBuild 'before'
if (-not $NoBuild) {
  if (Test-Path -LiteralPath $beforeTree) { Remove-Item -LiteralPath $beforeTree -Recurse -Force -Confirm:$false }
  New-Item -ItemType Directory -Force -Path $beforeTree | Out-Null
  $archive = Join-Path $testBuild 'before.tar'
  & git -C $repairRoot archive --output=$archive $Before src/games/twattila src/shaders
  if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
  & (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $beforeTree
  if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  # Warnings come on stderr, which Windows PowerShell would turn into errors: the exit code decides.
  $ErrorActionPreference = 'Continue'
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-macro-redefined `
      /I $repairRoot "$PSScriptRoot\tests.cpp" /Fe:mid_tones.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'Mid tones test compile failed' }
  $ErrorActionPreference = 'Stop'
}
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $testBuild 'mid_tones.exe') @($repairRoot, $beforeTree) -Minutes 3 -VramGb 2 -RamGb 1.5 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Mid tones test failed' }
