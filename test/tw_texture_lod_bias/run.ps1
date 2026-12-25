# Texture LOD Bias on the GPU (tests.cpp): the sample ops and the samplers the clones replace; part 3 the push_descriptors
# gate's 1,920 cases against the oracle (T-F1, d_r1592_1209). Run as x86 and amd64.
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket).
# -NoLock: the caller already holds the GPU lock.
# -Configuration Debug: /Od /MTd (std::array's bounds checks on). -Mutants: after the tree's test, part 3 alone on each arm,
# each its own build and process with the arm's copy of texture_lod_bias.hpp first on the include path: -Base <git ref>
# (the change's parent: must equal the oracle, 0 differing cases) and the mutants MU-F1a..d of the tree's header (each
# must differ in exactly its enumerated cases, 8 / 6 / 6 / 4, of the table's 1,920; without its GATE line only Debug's
# bounds-check fail fast counts as killed); then part 4 alone (the clones kept per slot): the base must pass it with this
# tree's digest and Report() line, and the mutants MU-M6*, each without one thing that ends a kept clone, must fail it. -OutDir: where the exes go.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [string]$Lock = '', [switch]$NoLock,
  [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release', [switch]$Mutants, [string]$Base = '', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_texture_lod_bias'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$suffix = if ($Configuration -eq 'Debug') { "${Architecture}_debug" } else { $Architecture }
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path $repairRoot "build\tw_texture_lod_bias_test_$suffix" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$configFlags = if ($Configuration -eq 'Debug') { @('/Od', '/MTd', '/D_DEBUG') } else { @('/O2', '/MT') }
$includes = @('/I', $repairRoot, '/I', "$repairRoot\external\reshade", '/I', "$repairRoot\external\frozen\include", '/I', "$repairRoot\external\Detours\include",
  '/I', "$repairRoot\external\gtl\include")
$libraries = @('user32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib')
# One build of tests.cpp; $first: a folder searched before the tree (an arm's src\games\twattila\texture_lod_bias.hpp).
function Build-Test([string]$exe, [string]$first) {
  $armIncludes = if ($first) { @('/I', $first) + $includes } else { $includes }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc @configFlags /DNOMINMAX /DWIN32=1 @armIncludes "$testRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF @libraries
  if ($LASTEXITCODE -ne 0) { throw "Texture LOD Bias test compile failed ($exe)" }
}
Build-Test 'texture_lod_bias.exe' ''
# The arms: the header text with its one relative include made repo-rooted (the copy lives outside src\).
$arms = [ordered]@{}
if ($Mutants) {
  $header = 'src/games/twattila/texture_lod_bias.hpp'
  $treeText = [System.IO.File]::ReadAllText((Join-Path $repairRoot $header)) -replace "`r`n", "`n"
  if ($Base) {
    $baseText = (& git -C $repairRoot show "${Base}:$header") -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "git show ${Base}:$header failed" }
    $arms['base'] = @{ Text = $baseText; Expect = 0 }
  }
  # MU-F1a..d (design 4, T-F1): the enumerated differing cases on the table are 8 / 6 / 6 / 4.
  $edits = [ordered]@{
    'MU-F1a' = @('update.binding >= internal::SLOTS || update.count', 'update.count', 8)
    'MU-F1b' = @("      || internal::tracking_devices.load(std::memory_order_relaxed) == 0u`n", '', 6)
    'MU-F1c' = @('update.binding >= internal::SLOTS || update.count > internal::SLOTS - update.binding', 'update.binding >= internal::SLOTS', 6)
    'MU-F1d' = @('update.binding >= internal::SLOTS || update.count > internal::SLOTS - update.binding', 'update.binding + update.count > internal::SLOTS', 4)
  }
  # Part 4 (R-2372 M6).
  $cloneEdits = [ordered]@{
    'MU-M6game' = @('kept.game != sampler || ', '')
    'MU-M6bias' = @(' || kept.bias != current_bias', '')
    'MU-M6replaced' = @("    if (previous.handle != 0u) {`n      clone_generation.fetch_add(1u, std::memory_order_release);`n", "    if (previous.handle != 0u) {`n")
    'MU-M6refused' = @("  if (!created) {`n    clone_generation.fetch_add(1u, std::memory_order_release);`n  }`n", '')
    'MU-M6trilinear' = @("!= biased) {`n    internal::clone_generation.fetch_add(1u, std::memory_order_release);`n", "!= biased) {`n")
    'MU-M6made' = @(".trilinear = trilinear});`n    internal::clone_generation.fetch_add(1u, std::memory_order_release);`n", ".trilinear = trilinear});`n")
    'MU-M6destroyed' = @("clone = biased_sampler.clone;`n    internal::clone_generation.fetch_add(1u, std::memory_order_release);`n", "clone = biased_sampler.clone;`n")
    'MU-M6list' = @('tracked != nullptr && tracked->commands == cmd_list', 'tracked != nullptr')
    'MU-M6device' = @('    internal::tracked_slots.store(nullptr, std::memory_order_relaxed);', '')
  }
  foreach ($name in $cloneEdits.Keys) {
    $edits[$name] = $cloneEdits[$name] + @(-1)
  }
  foreach ($name in $edits.Keys) {
    $from, $to, $enumerated = $edits[$name]
    $at = $treeText.IndexOf($from)
    if ($at -lt 0 -or $treeText.IndexOf($from, $at + 1) -ge 0) { throw "$name`: its text is not in the header exactly once" }
    $arms[$name] = @{ Text = $treeText.Remove($at, $from.Length).Insert($at, $to); Expect = $enumerated }
  }
  foreach ($name in $arms.Keys) {
    $text = $arms[$name].Text -replace '#include "../../utils/data.hpp"', '#include "src/utils/data.hpp"'
    $armRoot = Join-Path $testBuild "arm_$name"
    New-Item -ItemType Directory -Force -Path (Join-Path $armRoot 'src\games\twattila') | Out-Null
    [System.IO.File]::WriteAllText((Join-Path $armRoot $header), $text)
    Build-Test "texture_lod_bias_$name.exe" $armRoot
  }
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_texture_lod_bias (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild "texture_lod_bias.exe")
  if ($LASTEXITCODE -ne 0) { throw "Texture LOD Bias test failed" }
  $failed = @()
  $treeClones = @(& (Join-Path $testBuild 'texture_lod_bias.exe') clones | Where-Object { $_ -like 'CLONES *' })
  foreach ($name in $arms.Keys) {
    if ($arms[$name].Expect -le 0) {
      $lines = @(Invoke-Fault "$name (part 4)" { & (Join-Path $testBuild "texture_lod_bias_$name.exe") clones } -IsFault ($arms[$name].Expect -ne 0))
      $code = $LASTEXITCODE
      $lines | ForEach-Object { "  [$name] $_" }
      $clones = @($lines | Where-Object { $_ -like 'CLONES *' })
      $good = if ($arms[$name].Expect -eq 0) { $code -eq 0 -and "$clones" -eq "$treeClones" } else { $code -eq 1 -and $clones.Count -eq 2 }
      if (-not $good) { $failed += "$name (part 4)" }
      "$Architecture $Configuration $name, part 4: $(if (-not $good) { 'FAIL' } elseif ($code -eq 0) { 'PASS (the tree''s digest and line)' } else { 'killed' })"
      if ($arms[$name].Expect -lt 0) { continue }
    }
    # Its end by Debug's bounds check is judged below.
    $lines = @(Invoke-Fault $name { & (Join-Path $testBuild "texture_lod_bias_$name.exe") gate } -IsFault ($arms[$name].Expect -ne 0) -OtherVerdict { param($code) $Configuration -eq 'Debug' -and $code -eq -1073740791 })
    $code = $LASTEXITCODE
    $lines | ForEach-Object { "  [$name] $_" }
    $gate = $lines | Where-Object { $_ -match '^GATE cases (\d+) differ (\d+) faulted (\d+)$' } | Select-Object -Last 1
    $null = $gate -match '^GATE cases (\d+) differ (\d+) faulted (\d+)$'
    $expect = $arms[$name].Expect
    # Every arm runs the whole table (1,920 cases); a mutant must differ in exactly its enumerated cases. Without its GATE
    # line a mutant counts only in Debug and only by the std::array check's fail fast (0xC0000409), else it crashed.
    if ($gate -and $Matches[1] -ne '1920') {
      $verdict = "FAIL ($($Matches[1]) cases, not the table's 1920)"
      $failed += $name
    } elseif ($expect -eq 0) {
      if ($code -eq 0 -and $gate -and $Matches[2] -eq '0') { $verdict = "PASS ($($Matches[1]) cases, 0 differ)" } else { $verdict = 'FAIL'; $failed += $name }
    } elseif (-not $gate) {
      if ($Configuration -eq 'Debug' -and $code -eq -1073740791) {
        $verdict = "killed (the process ended without its GATE line, exit ${code}: Debug's bounds check)"
      } else {
        $verdict = "FAIL: crashed (no GATE line, exit $code)"
        $failed += $name
      }
    } elseif ([int]$Matches[2] -eq $expect) {
      $verdict = "killed: $($Matches[2]) of $($Matches[1]) cases differ ($($Matches[3]) faulted; enumerated $expect)"
    } else {
      $verdict = "FAIL: $($Matches[2]) cases differ, enumerated $expect"
      $failed += $name
    }
    "$Architecture $Configuration $name`: $verdict"
  }
  if ($failed) { throw "Texture LOD Bias arms failed: $($failed -join ', ')" }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
exit 0  # the last planted fault ended its program with an error, as it must
