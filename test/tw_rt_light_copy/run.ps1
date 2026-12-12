# rt_light_copy on the GPU (R-1808; tests.cpp: Warhammer III's, Pharaoh's and Troy's copy of the reflection pass's RGBA16F
# light into the R11G11B10F rt_light, at 3840 x 2160, every finite non-negative half per channel). Each game's
# rt_light_copy.cs_5_0.hlsl (all three include twattila's) is compiled from this tree with the build's flags (fxc cs_5_0,
# CMakeLists.txt's general fxc branch: __SHADER_TARGET_MAJOR / MINOR, NDEBUG, /Gec, /O3).
#
# Bars (set 12-11 before any data; never loosened):
#  B0 every stored channel = its input rounded to nearest even on the float11 / float10 grid (over-range: the largest
#     finite value, D3D11.3 3.2.2): 0 off.
#  B1 mean relative error over the inputs in the formats' normal range within 1e-4 per channel. CONTROL (added 12-11,
#     rv1808o / rv1808s): the stored values above the plain store's model (toward zero) by more than 0.002 mean relative
#     on every channel, which a truncating shader fails. POWER (a CPU-model check): that model's error below -0.002.
#  B2 inf stays inf; NaN, -1 and -0 store 0.
#  B3 A == A2: a second dispatch stores the same bytes; the three games' runs store the same bytes (one FNV-1a).
#  MUTANT: the plain store (twattila/rt_light_copy.cs_5_0.hlsl at 2d20e3cc3, before R-1808) must FAIL.
#  Exit 0 only with all of them.
#
# -OutDir: where the csos and the exe are built and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else
# build\. -CMakeCache: another tree's, for a worktree without a build (its FXC_BIN). amd64 only. -CompileOnly: build the
# csos and the exe, run nothing (the dry run). The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock
# file; '' = the default gpu_job.lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller
# already holds the GPU lock.
param([string]$OutDir = '', [string]$CMakeCache = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$CompileOnly)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_light_copy'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_rt_light_copy_test' }
New-Item -ItemType Directory -Force -Path (Join-Path $testBuild 'mutant') | Out-Null

$cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
         Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($CMakeCache) { $cache = $CMakeCache }
if (-not $cache) { throw 'No CMakeCache.txt: pass -CMakeCache (another tree''s)' }
$fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
$mutantSource = Join-Path $testBuild 'mutant\rt_light_copy.cs_5_0.hlsl'
$ErrorActionPreference = 'Continue'
$mutantText = & git -C $repairRoot show '2d20e3cc3:src/games/twattila/rt_light_copy.cs_5_0.hlsl'
$ErrorActionPreference = 'Stop'
if ($LASTEXITCODE -ne 0) { throw 'git show of the mutant failed' }
[System.IO.File]::WriteAllText($mutantSource, (($mutantText -join "`n") + "`n"))
$sources = [ordered]@{
  twwarhammer3 = Join-Path $repairRoot 'src\games\twwarhammer3\rt_light_copy.cs_5_0.hlsl'
  twpharaohdynasties = Join-Path $repairRoot 'src\games\twpharaohdynasties\rt_light_copy.cs_5_0.hlsl'
  twtroy = Join-Path $repairRoot 'src\games\twtroy\rt_light_copy.cs_5_0.hlsl'
  mutant = $mutantSource
}
foreach ($name in $sources.Keys) {
  $arguments = @($sources[$name], '/T', 'cs_5_0', '/D', '__SHADER_TARGET_MAJOR=5', '/D', '__SHADER_TARGET_MINOR=0', '/DNDEBUG',
                 '/Gec', '/nologo', '/O3', '/E', 'main', '/Fo', (Join-Path $testBuild "$name.cso"))
  # fxc's warnings go to stderr, which Windows PowerShell would turn into errors here.
  $ErrorActionPreference = 'Continue'
  & $fxc @arguments 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "Compile failed: $name" }
}

$ErrorActionPreference = 'Continue'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W3 `
    "$testRoot\tests.cpp" /Fe:rt_light_copy_gpu.exe /link d3d11.lib
if ($LASTEXITCODE -ne 0) { throw 'rt_light_copy GPU test compile failed' }
if ($CompileOnly) {
  "Built $testBuild\rt_light_copy_gpu.exe and its four csos (-CompileOnly: not run)."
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_light_copy (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
$failed = @()
try {
  $hashes = @{}
  foreach ($name in $sources.Keys) {
    "== $name"
    $output = @(& (Join-Path $testBuild 'rt_light_copy_gpu.exe') (Join-Path $testBuild "$name.cso"))
    $code = $LASTEXITCODE
    $output
    $hashes[$name] = ($output | Select-String -Pattern 'FNV-1a ([0-9a-f]+)').Matches | ForEach-Object { $_.Groups[1].Value }
    if ($name -eq 'mutant') {
      if ($code -eq 1) { 'MUTANT KILLED (the plain store fails)' } else { $failed += "mutant exit $code (expected 1)" }
    } elseif ($code -ne 0) {
      $failed += "$name exit $code"
    }
  }
  $games = @($sources.Keys | Where-Object { $_ -ne 'mutant' } | ForEach-Object { $hashes[$_] } | Select-Object -Unique)
  if ($games.Count -ne 1) { $failed += "B3: the games' runs stored different bytes ($($games -join ', '))" }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
if ($failed.Count -ne 0) {
  "FAIL: $($failed -join '; ')"
  exit 1
}
'rt_light_copy: ALL PASS (three games, mutant killed)'
exit 0
