# D3's R11G11B10F stores on the GPU (d_f16_audit_1212 rev 4, R-1624; tests.cpp): the Light Bounce prepare (Attila's
# light_bounce_prepare.ps_5_0.hlsl), its levels (light_bounce_levels.ps_5_0.hlsl), Divinity 2's rt_bounce_prepare and
# R.U.S.E.'s rt_bounce_light, compiled from this tree with the build's flags (fxc, CMakeLists.txt's general branch:
# __SHADER_TARGET_MAJOR / MINOR, NDEBUG, /Gec, /O3), each three ways: as built, with CONTROL_LIGHT_GRID_RAW (today's
# plain store) and the MUTANT (float_grid.hlsli's FloatGridRound rounding half up, a copy of the shader sources).
#
# Bars (written 12-12 13:3x by lane f16i_1212, before any data; never loosened):
#  B0 every kind as built stores each r / g / b input (every float11 / float10 code, midpoint and the f32 values either
#     side of it; the levels 1/64 of a step either side) as nearest even on its grid: 0 off.
#  B1 CONTROL: the CONTROL_LIGHT_GRID_RAW build of every kind matches the toward-zero model (0 off), else B0 is UNJUDGED
#     on that device (the store would not be the truncation D3 fixes).
#  B2 identity: on grid-valued input alone (every code) the built and the CONTROL builds store the same bytes (FNV-1a).
#  B3 MUTANT: the half-up build misses the nearest-even model on >= 1 channel value, and only on exact ties.
#  Exit 0 only with all of them. (B-DRY, rt_light_copy: test\tw_rt_light_copy\run.ps1, unchanged.)
#
# -OutDir: where the csos and the exe are built and run (tools\tw\testbin's subfolder: ATN's antivirus-excluded test
# folder); else build\tw_light_grid_round_test. -CMakeCache: another tree's (its FXC_BIN). amd64 only. -CompileOnly: build
# the csos and the exe, run nothing (the dry run). -Warp (or RENODX_TW_TEST_WARP=1): on WARP, no lock. Else the run holds
# a shared ticket of tools\tw's GPU lock (-Lock: another lock file); -NoLock: the caller holds it.
param([string]$OutDir = '', [string]$CMakeCache = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$CompileOnly)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_light_grid_round'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_light_grid_round_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

$cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
         Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($CMakeCache) { $cache = $CMakeCache }
if (-not $cache) { throw 'No CMakeCache.txt: pass -CMakeCache (another tree''s)' }
$fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value

# The mutant's sources: the three folders' shader files with FloatGridRound rounding half up.
$mutantRoot = Join-Path $testBuild 'mutant'
foreach ($folder in 'twattila', 'divinity2originalsindefinitive', 'ruse') {
  $to = Join-Path $mutantRoot "src\games\$folder"
  New-Item -ItemType Directory -Force -Path $to | Out-Null
  Get-ChildItem -LiteralPath (Join-Path $repairRoot "src\games\$folder") -File |
    Where-Object { $_.Extension -in '.hlsl', '.hlsli', '.h' } | Copy-Item -Destination $to -Force
}
$gridPath = Join-Path $mutantRoot 'src\games\twattila\float_grid.hlsli'
$grid = [System.IO.File]::ReadAllText($gridPath)
# Exact half up: the scaled value is exact in f32, so its fraction is too (floor(x + 0.5) would round x + 0.5 first).
$halfUp = $grid.Replace('? round(v * asfloat(0x7F000000u - asuint(ulp))) * ulp',
                        '? (floor(v * asfloat(0x7F000000u - asuint(ulp))) + ((frac(v * asfloat(0x7F000000u - asuint(ulp))) >= 0.5f) ? 1.f : 0.f)) * ulp')
if ($halfUp -eq $grid) { throw 'The mutant edit did not apply (float_grid.hlsli changed?)' }
[System.IO.File]::WriteAllText($gridPath, $halfUp)

$kinds = [ordered]@{
  prepare = @{ file = 'twattila\light_bounce_prepare.ps_5_0.hlsl'; target = 'ps_5_0' }
  levels = @{ file = 'twattila\light_bounce_levels.ps_5_0.hlsl'; target = 'ps_5_0' }
  rt_bounce_prepare = @{ file = 'divinity2originalsindefinitive\rt_bounce_prepare.ps_5_0.hlsl'; target = 'ps_5_0' }
  ruse = @{ file = 'ruse\rt_bounce_light.cs_5_0.hlsl'; target = 'cs_5_0' }
}
$arms = [ordered]@{
  built = @{ root = $repairRoot; defines = @() }
  control = @{ root = $repairRoot; defines = @('/D', 'CONTROL_LIGHT_GRID_RAW') }
  mutant = @{ root = $mutantRoot; defines = @() }
}
$compile = {
  param($source, $target, $defines, $output)
  $arguments = @($source, '/T', $target, '/D', "__SHADER_TARGET_MAJOR=$($target[3])", '/D', "__SHADER_TARGET_MINOR=$($target[5])",
                 '/DNDEBUG') + $defines + @('/Gec', '/nologo', '/O3', '/E', 'main', '/Fo', $output)
  # fxc's warnings go to stderr, which Windows PowerShell would turn into errors here.
  $ErrorActionPreference = 'Continue'
  & $fxc @arguments 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "Compile failed: $source ($($defines -join ' '))" }
}
& $compile (Join-Path $repairRoot 'src\games\twattila\light_bounce_vs.vs_5_0.hlsl') 'vs_5_0' @() (Join-Path $testBuild 'vs.cso')
foreach ($kind in $kinds.Keys) {
  foreach ($arm in $arms.Keys) {
    & $compile (Join-Path $arms[$arm].root "src\games\$($kinds[$kind].file)") $kinds[$kind].target $arms[$arm].defines (Join-Path $testBuild "$kind.$arm.cso")
  }
}

$ErrorActionPreference = 'Continue'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W3 `
    "$testRoot\tests.cpp" /Fe:light_grid_round_gpu.exe /link d3d11.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'light_grid_round GPU test compile failed' }
if ($CompileOnly) {
  "Built $testBuild\light_grid_round_gpu.exe and its $($kinds.Count * $arms.Count + 1) csos (-CompileOnly: not run)."
  exit 0
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_light_grid_round (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
$failed = @()
$unjudged = @()
$exe = Join-Path $testBuild 'light_grid_round_gpu.exe'
$vs = Join-Path $testBuild 'vs.cso'
$run = {
  param($kind, $arm, $model, $set)
  $output = @(& $exe $kind (Join-Path $testBuild "$kind.$arm.cso") $vs $model $set)
  $code = $LASTEXITCODE
  $output | ForEach-Object { "  $_" }
  if ($code -eq 2) { $script:failed += "$kind $arm $model $set setup failure" }
  @{ code = $code
     hash = ($output | Select-String -Pattern 'FNV-1a ([0-9a-f]+)').Matches | ForEach-Object { $_.Groups[1].Value }
     results = @($output | Select-String -Pattern '^RESULT (\w) off (\d+) ties_off (\d+)' | ForEach-Object {
       @{ off = [long]$_.Matches[0].Groups[2].Value; ties = [long]$_.Matches[0].Groups[3].Value } }) }
}
try {
  foreach ($kind in $kinds.Keys) {
    "== $kind"
    $b0 = & $run $kind 'built' 'nearest' 'all'
    if ($b0.code -ne 0) { $failed += "B0 $kind" }
    $b1 = & $run $kind 'control' 'truncated' 'all'
    if ($b1.code -ne 0) { $unjudged += "B1 $kind (the CONTROL build does not truncate)" }
    $gridBuilt = & $run $kind 'built' 'nearest' 'grid'
    $gridControl = & $run $kind 'control' 'nearest' 'grid'
    if (-not $gridBuilt.hash -or $gridBuilt.hash -ne $gridControl.hash) { $failed += "B2 $kind ($($gridBuilt.hash) vs $($gridControl.hash))" }
    $b3 = & $run $kind 'mutant' 'nearest' 'all'
    $off = ($b3.results | ForEach-Object { $_.off } | Measure-Object -Sum).Sum
    $tiesOff = ($b3.results | ForEach-Object { $_.ties } | Measure-Object -Sum).Sum
    if ($off -ge 1 -and $off -eq $tiesOff) { "  MUTANT KILLED ($off tie values off, none else)" } else { $failed += "B3 $kind (mutant off $off, on ties $tiesOff)" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
if ($failed.Count -ne 0) {
  "FAIL: $($failed -join '; ')"
  exit 1
}
if ($unjudged.Count -ne 0) {
  "UNJUDGED: $($unjudged -join '; ')"
  exit 3
}
'light_grid_round: ALL PASS (B0-B3, four kinds)'
exit 0
