# Attila's materials at ray hits (tests.cpp): the names' roles against the shader census, and the captures' values versions
# against the game's own vertex shaders, on the GPU; then the one-frame log's text (log_tests.cpp) and the game's own materials (truth_tests.cpp). amd64 (hit materials are the
# 64-bit add-on's).
# -OutDir: where the test exe is built and run (the maintainer's antivirus-excluded test folder, tools\tw\testbin). -Census:
# the shader census (census_twattila.jsonl, census_twattila_tdd.jsonl, packs\<set>\cso; only read). -GameShaders: the decompiler's dump of the game's
# shaders (only read; what it lacks is in the census's packs). -Parts: R and V tests.cpp's, B the log, P the truth.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock). -NoLock: the
# caller already holds the GPU lock. Always on the card, never on WARP.
# -Step build: the exe alone (the build queue's part: build_lock.py run -- ... -Step build); -Step run: the exe -Step build
# made, run alone; default both.
# -GameData: the game's data folder: its packs' meshes are V1m's corners (real_corners.py; only read).
# -LimitS: a part that runs longer on the card is stopped and fails (each took under two minutes on 12-22, the wait for the card apart).
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Census = '',
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [string]$Lock = '', [switch]$NoLock,
      [string]$GameData = 'C:\Program Files (x86)\Steam\steamapps\common\Total War Attila\data',
      [string]$Parts = 'RVBP', [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [int]$LimitS = 180)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$names = Get-PartNames $Parts 'R', 'V', 'B', 'P'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repoRoot 'test\tw_hit_materials'
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Census -eq '') { $Census = Join-Path $tools 'testbin\scratch\coord_1218\shader_census' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  $includes = @('/I', $repoRoot, '/I', "$repoRoot\external\reshade", '/I', "$repoRoot\external\frozen\include", '/I', "$repoRoot\external\gtl\include", '/I', "$repoRoot\external\Detours\include")
  $libraries = @("$repoRoot\external\Detours\lib.X64\detours.lib", 'user32.lib', 'advapi32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib', 'dxguid.lib')
  foreach ($source in @(@('tests.cpp', 'hit_materials.exe'), @('log_tests.cpp', 'hit_materials_log.exe'), @('truth_tests.cpp', 'hit_materials_truth.exe'))) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @includes "$testRoot\$($source[0])" "/Fe:$($source[1])" /link /OPT:REF /OPT:ICF @libraries
    if ($LASTEXITCODE -ne 0) { throw "Hit materials test compile failed: $($source[0])" }
  }
  if ($Step -eq 'build') { exit 0 }
}
& python -I (Join-Path $testRoot 'census_places.py') $Census (Join-Path $OutDir 'census_places.tsv')
if ($LASTEXITCODE -ne 0) { throw 'census_places.py failed' }
if ($names -contains 'V' -and -not (Test-Path -LiteralPath (Join-Path $OutDir 'real_corners.bin'))) {
  & python -I (Join-Path $testRoot 'real_corners.py') $tools $GameData (Join-Path $OutDir 'real_corners.bin')
  if ($LASTEXITCODE -ne 0) { throw 'real_corners.py failed' }
}
$lockModule = Join-Path $tools 'lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = ''
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  # V4's texture: 1 GB.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_hit_materials (GPU)' -Kind shared -SettleS 0 -Lock $Lock -NeedVramGb 2 -NeedRamGb 2
} else {
  "No $lockModule`: the GPU run without the lock."
}
function Invoke-Part([string]$Exe, [string[]]$Arguments, [string]$Output) {
  $process = Start-Process -FilePath (Join-Path $OutDir $Exe) -ArgumentList ($Arguments | ForEach-Object { "`"$_`"" }) -NoNewWindow -PassThru `
                           -RedirectStandardOutput (Join-Path $OutDir $Output)
  $null = $process.Handle  # else the exit code is lost
  $ended = $process.WaitForExit($LimitS * 1000)
  if (-not $ended) { $process.Kill() }
  Get-Content -LiteralPath (Join-Path $OutDir $Output) | Out-Host
  if (-not $ended) { "FAIL $Exe`: stopped after $LimitS s" | Out-Host }
  return $ended -and $process.ExitCode -eq 0
}
try {
  $failed = @()
  $packs = Join-Path $Census 'packs'
  $values = ($names | Where-Object { $_ -in 'R', 'V' }) -join ''
  if ($values) {
    if (-not (Invoke-Part 'hit_materials.exe' @($repoRoot, $packs, (Join-Path $OutDir 'census_places.tsv'), $GameShaders, (Join-Path $OutDir 'real_corners.bin'), $values) 'last_run.txt')) { $failed += 'hit materials' }
  }
  if ($names -contains 'B') {
    if (-not (Invoke-Part 'hit_materials_log.exe' @($repoRoot, $GameShaders) 'last_run_log.txt')) { $failed += 'the log' }
  }
  if ($names -contains 'P') {
    if (-not (Invoke-Part 'hit_materials_truth.exe' @($packs, $GameShaders) 'last_run_truth.txt')) { $failed += 'the truth path' }
  }
  if ($failed) { throw "Hit materials test failed: $($failed -join ', ')" }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
