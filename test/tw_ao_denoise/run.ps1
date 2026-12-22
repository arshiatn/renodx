# The ambient occlusion's noise, filter and history in NVIDIA's form (tests.cpp: B1-B3 and the raw pass's wiring) on the graphics
# card at 3840 x 2160 (tw_run_on_card.ps1's shared ticket; -NoLock: the caller holds it), with the arms' list (test_arms.py), the wrong arms that the tests must see (mutants.py) and the byte list
# (bytes.py, B6): every add-on shader that reaches a file changed since -Base is byte-equal, but for those named in
# $IntendedShaders (the AO passes of Attila, Thrones of Britannia and Rome II: NVIDIA's form, ruling_nr11.md) or by -Change;
# its controls compare the tree with itself. The arms are built here by arms.py with the add-on build's flags from their own commit's
# sources (arms_tree, made once by git archive), the shipped files from this tree, with the tests' own controls beside them.
# Everything in tools\tw\testbin\tw_ao_denoise (the maintainer's excluded folder) or -OutDir. About 2 GB of RAM.
# -Only <test>: one of tile steps white place window filter view intel signal settle line motion still moving body raw bias,
# nothing after it. -Base <commit>: default the branch's merge base (bytes.py); on a main branch, and where other lanes'
# shader changes came after it, name the commit before this change. -Change: shaders that differ on purpose since -Base.
param([string]$Only = '', [string]$Base = '', [string[]]$Change = @(), [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$IntendedShaders = @('twattila/ao_bitmask.ps_5_0.hlsl', 'twattila/ao_bitmask_sky.ps_5_0.hlsl', 'twattila/ao_bitmask_gtvb.ps_5_0.hlsl',
  'twattila/ao_bitmask_gtvb_sky.ps_5_0.hlsl', 'twattila/ao_denoise.ps_5_0.hlsl', 'twattila/ao_resolve.ps_5_0.hlsl', 'twattila/ao_upsample.ps_5_0.hlsl',
  'twthronesofbritannia/ao_bitmask.ps_5_0.hlsl', 'twthronesofbritannia/ao_denoise.ps_5_0.hlsl', 'twthronesofbritannia/ao_resolve.ps_5_0.hlsl',
  'twthronesofbritannia/ao_upsample.ps_5_0.hlsl', 'twrome2/ao_bitmask01.ps_5_0.hlsl', 'twrome2/ao_denoise01.ps_5_0.hlsl',
  'twrome2/ao_resolve01.ps_5_0.hlsl', 'twrome2/ao_upsample01.ps_5_0.hlsl') + $Change
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ao_denoise' }
$arms = Join-Path $testBuild 'arms'
$armsTree = Join-Path $testBuild 'arms_tree'
$fxc = Join-Path $repairRoot 'bin\fxc.exe'
if (-not (Test-Path -LiteralPath $fxc)) { $fxc = 'D:\Dev\renodx\bin\fxc.exe' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
& python -I -B (Join-Path $PSScriptRoot 'test_arms.py') --out (Join-Path $testBuild 'list')
if ($LASTEXITCODE -ne 0) { throw 'the arms'' list is wrong' }
& python -I -B (Join-Path $PSScriptRoot 'arms.py') --controls --out $arms --tree $armsTree --fxc $fxc
if ($LASTEXITCODE -ne 0) { throw 'the arms do not build' }

$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$exe = Join-Path $testBuild 'ao_denoise.exe'
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I $repairRoot (Join-Path $PSScriptRoot 'tests.cpp') "/Fe:$exe" /link d3d11.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'AO denoise test compile failed' }
$exeArguments = @($repairRoot, $arms, $armsTree)
if ($Only) { $exeArguments += $Only }
$mutants = @((Join-Path $PSScriptRoot 'mutants.py'), '--out', (Join-Path $testBuild 'mutants'), '--arms', $arms, '--tree', $armsTree, '--exe', $exe, '--fxc', $fxc)
if (-not $Only) {
  & python -I -B @mutants --step build
  if ($LASTEXITCODE -ne 0) { throw 'a wrong arm does not build' }
}
$built = $env:RENODX_TW_TEST_STEP -eq 'build'
$record = if (-not $built) { Enter-CardTicket 'tw_ao_denoise and its mutants' 3 7 -NoLock:$NoLock }
"tw_ao_denoise: expected $(if ($Only) { 1 } else { 3 }) min on the card, the test stopped after 180 s, each wrong arm after mutants.py's limit"
try {
  Invoke-OnCard $exe $exeArguments -Minutes 3 -NoLock
  if ($LASTEXITCODE -eq 2) { exit 2 }  # nothing ran: the program said why
  if ($LASTEXITCODE -ne 0) { throw "AO denoise test failed ($LASTEXITCODE)" }
  if (-not $Only -and -not $built) {
    & python -I -B @mutants --step run
    if ($LASTEXITCODE -ne 0) { throw 'a wrong arm passes its test' }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($Only) { return }

$bytes = Join-Path $PSScriptRoot 'bytes.py'
$gate = Join-Path $testBuild 'bytes'
$intended = "--change=$($IntendedShaders -join ',')"
& python -I -B $bytes "--base=$Base" --out $gate --fxc $fxc $intended
$compared = $LASTEXITCODE -ne 3
if ($compared -and $LASTEXITCODE -ne 0) { throw 'the byte list failed' }
foreach ($control in @('filter', 'dxc')) {
  & python -I -B $bytes --out "${gate}_control" --fxc $fxc --control $control
  if ($LASTEXITCODE -ne 0) { throw "the byte list did not see its control ($control)" }
}
if ($built) {
  'AO DENOISE: built; the tests did not run (RENODX_TW_TEST_STEP=build)'
} elseif ($compared) {
  'AO DENOISE: B1-B3, the raw pass, the mutants and the byte list PASS'
} else {
  'AO DENOISE: B1-B3, the raw pass and the mutants PASS; the byte list compared NOTHING (-Base)'
}
