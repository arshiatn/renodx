# R-991 (O-CO5, guard G4's first step): tests.cpp part 9a (PsychoV35's edge set, v35_edges.hlsl) on Musa's unmodified
# customtest35 copy, twattila/psycho_test35.hlsli as commit $Musa added it (his first file, only its include path
# changed; the src/shaders library it includes is unchanged since), under this tree's ApplyPsychoV35 wrapper
# (psycho35.hlsli), whose call gains Musa's own clip_point default (100) and human_gamut_conditioning:
#   m1: human_gamut_conditioning true (the row); m0: false (the add-on's call before 0e543e1c: the CONTROL, must fail).
# Each runs as part 9a's -Before side against this tree's PsychoV35 (D1-D3) as "ours" (must stay at 0 failures).
# Test-only: the add-on's files are not changed. On the graphics card (tw_run_on_card.ps1's shared ticket; -NoLock: the caller holds it), amd64. -CMakeCache: the build tree whose fxc
# to use (a worktree without a build: the main checkout's). Logs to tools\tw\testbin\musa_edges\last_run.txt (UTF-8), or in -OutDir.
param([string]$Musa = '58170a0ff', [string]$CMakeCache = '', [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_psychov35'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\musa_edges') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
         Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($CMakeCache) { $cache = $CMakeCache }
if (-not $cache) { throw 'no CMakeCache.txt (pass -CMakeCache)' }
$fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value

# Musa's tree: this tree's Attila folder and its includes, psycho_test35.hlsli from $Musa.
$musaTree = Join-Path $testBuild 'musa'
if (Test-Path -LiteralPath $musaTree) { Remove-Item -LiteralPath $musaTree -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $musaTree | Out-Null
$archive = Join-Path $testBuild 'tree.tar'
& git -C $repairRoot archive --output=$archive HEAD src/games/twattila src/shaders src/mods src/utils
if ($LASTEXITCODE -ne 0) { throw 'git archive HEAD failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $musaTree
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
& git -C $repairRoot archive --output=$archive $Musa src/games/twattila/psycho_test35.hlsli
if ($LASTEXITCODE -ne 0) { throw "git archive $Musa failed" }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $musaTree
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
$wrapper = Join-Path $musaTree 'src\games\twattila\psycho35.hlsli'
$text = [IO.File]::ReadAllText($wrapper)
$call = '1.f + 0.5f * SI.v35_roll_off);'
if (([regex]::Matches($text, [regex]::Escape($call))).Count -ne 1) { throw "psycho35.hlsli: the call's end '$call' is not there once" }
[IO.File]::WriteAllText($wrapper, $text.Replace($call, '1.f + 0.5f * SI.v35_roll_off, 100.f, MUSA_HUMAN_GAMUT_CONDITIONING != 0);'))

# v35_edges.hlsl with the build's flags (run.ps1's part 9 line): ours, m0, m1.
$ErrorActionPreference = 'Continue'
foreach ($side in @(@{ Root = $repairRoot; Out = 'ours'; Define = '0' }, @{ Root = $musaTree; Out = 'm0'; Define = '0' },
                    @{ Root = $musaTree; Out = 'm1'; Define = '1' })) {
  $out = Join-Path $testBuild $side.Out
  New-Item -ItemType Directory -Force -Path $out | Out-Null
  & $fxc (Join-Path $testRoot 'v35_edges.hlsl') /T cs_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 `
      /D "MUSA_HUMAN_GAMUT_CONDITIONING=$($side.Define)" /E main /I (Join-Path $side.Root 'src\games\twattila') `
      /Fo (Join-Path $out 'v35_edges.cso') 2>$null | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: v35_edges.hlsl ($($side.Out))" }
}
$ErrorActionPreference = 'Stop'

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$ErrorActionPreference = 'Continue'
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 `
    -Wno-macro-redefined /I $repairRoot "$testRoot\tests.cpp" /Fe:psychov35_edges.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib 2>$null
if ($LASTEXITCODE -ne 0) { throw 'PsychoV35 test compile failed' }
$ErrorActionPreference = 'Stop'
$lastRun = Join-Path $testBuild 'last_run.txt'
Remove-Item -LiteralPath $lastRun -ErrorAction SilentlyContinue
$exitCodes = @()
'tw_psychov35 musa_edges: expected 0.2 min on the card, each of its two runs stopped after 60 s'
$record = if ($env:RENODX_TW_TEST_STEP -ne 'build') { Enter-CardTicket 'tw_psychov35 musa_edges' 1 2 -NoLock:$NoLock }
try {
  foreach ($arm in @('m1', 'm0')) {
    "=== $arm (part 9a's CONTROL column = Musa's copy, human_gamut_conditioning $(if ($arm -eq 'm1') { 'true' } else { 'false' }))" |
        ForEach-Object { $_; Add-Content -Encoding utf8 -LiteralPath $lastRun -Value $_ }
    Invoke-OnCard (Join-Path $testBuild 'psychov35_edges.exe') @((Join-Path $testBuild $arm), (Join-Path $testBuild 'ours'), '--edges') -Minutes 1 -RamGb 2 -NoLock |
        ForEach-Object { $_; Add-Content -Encoding utf8 -LiteralPath $lastRun -Value $_ }
    $exitCodes += "$arm $LASTEXITCODE"
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
"exit codes: $($exitCodes -join ', ')" | ForEach-Object { $_; Add-Content -Encoding utf8 -LiteralPath $lastRun -Value $_ }
