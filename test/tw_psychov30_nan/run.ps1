# PsychoV30's NaN / infinity guards on the GPU (tests.cpp): twattila/psycho_test30.hlsli compiled with the build's flags as
# shipped and without its guards (the control). amd64.
# Then Attila's V30 / V31 / V35 (attila.cpp): this tree's shaders beside the base's, the same headers without shared.h's
# `#define isnan` (fxc's own isnan).
# The exe runs hold a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_psychov30_nan'
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_psychov30_nan'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

# The build's flags (CMakeLists.txt): fxc, shader model 5.0, NDEBUG, /Gec, /O3, /Qstrip_reflect.
$fxc = Join-Path $repairRoot 'bin\fxc.exe'
$ours = Join-Path $testBuild 'v30.cso'
$control = Join-Path $testBuild 'v30_no_guards.cso'
$oursGuards = Join-Path $testBuild 'guards.cso'
$controlGuards = Join-Path $testBuild 'guards_no_guards.cso'
foreach ($build in @(@($ours, 'main', @()), @($control, 'main', @('/D', 'NO_GUARDS')),
                     @($oursGuards, 'guards', @()), @($controlGuards, 'guards', @('/D', 'NO_GUARDS')))) {
  # fxc's warnings go to stderr: not errors here (the exit code is).
  $ErrorActionPreference = 'Continue'
  & $fxc (Join-Path $testRoot 'v30.hlsl') /T cs_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /Qstrip_reflect @($build[2]) /E $build[1] /Fo $build[0] 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: v30.hlsl ($($build[0]))" }
}

# Attila's: one source, the headers of this tree or of the base (/I).
$baseRoot = Join-Path $testBuild 'base_src'
New-Item -ItemType Directory -Force -Path (Join-Path $baseRoot 'src\games') | Out-Null
Copy-Item -LiteralPath (Join-Path $repairRoot 'src\shaders') -Destination (Join-Path $baseRoot 'src') -Recurse -Force
Copy-Item -LiteralPath (Join-Path $repairRoot 'src\games\twattila') -Destination (Join-Path $baseRoot 'src\games') -Recurse -Force
$baseShared = Join-Path $baseRoot 'src\games\twattila\shared.h'
$sharedText = [IO.File]::ReadAllText($baseShared)
$isnanLine = [regex]'(?m)^#define isnan\(x\) renodx::math::IsNaN\(x\)\r?\n'
if ($isnanLine.Matches($sharedText).Count -ne 1) { throw 'twattila/shared.h: not one "#define isnan" line, no base to compare with' }
[IO.File]::WriteAllText($baseShared, $isnanLine.Replace($sharedText, ''))
foreach ($side in @(@('tree', $repairRoot), @('base', $baseRoot))) {
  $folder = Join-Path $testBuild $side[0]
  New-Item -ItemType Directory -Force -Path $folder | Out-Null
  foreach ($shader in @(@('curve', 'ps_4_0'), @('curve', 'ps_5_0'), @('screen', 'ps_4_0'), @('screen', 'ps_5_0'), @('triangle_vs', 'vs_5_0'))) {
    $entry, $target = $shader
    $out = Join-Path $folder $(if ($entry -eq 'triangle_vs') { 'triangle_vs.cso' } else { "$entry.$target.cso" })
    $ErrorActionPreference = 'Continue'
    & $fxc (Join-Path $testRoot 'attila.hlsl') /T $target /I $side[1] /D "__SHADER_TARGET_MAJOR=$($target[3])" /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /Qstrip_reflect /E $entry /Fo $out 2>$null | Out-Null
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: attila.hlsl $entry $target ($($side[0]))" }
  }
}

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:psychov30_nan.exe /link /OPT:REF /OPT:ICF d3d11.lib
if ($LASTEXITCODE -ne 0) { throw 'PsychoV30 NaN test compile failed' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\attila.cpp" /Fe:attila.exe /link /OPT:REF /OPT:ICF d3d11.lib
if ($LASTEXITCODE -ne 0) { throw 'Attila NaN test compile failed' }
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
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_psychov30_nan (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'psychov30_nan.exe') $ours $control $oursGuards $controlGuards
  if ($LASTEXITCODE -ne 0) { throw 'PsychoV30 NaN test failed' }
  & (Join-Path $testBuild 'attila.exe') (Join-Path $testBuild 'tree') (Join-Path $testBuild 'base')
  if ($LASTEXITCODE -ne 0) { throw 'Attila NaN test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
