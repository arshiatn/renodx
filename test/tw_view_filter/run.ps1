# The view filter (resource.hpp ViewFilterData, resource_upgrade.hpp GetResourceViewClone) against the locked lookup it
# skips (tests.cpp: its parts, each in a child process). partner.cpp: a second module built with the filter; old.cpp: an
# add-on built before it. Release (NDEBUG: the filter answers; debug builds always take the lookup). No GPU, no game
# build. Run as x86 (Attila, Rome II, Thrones) and amd64. -OutDir: where the exe and DLLs go.
# -Configuration Debug: /Od /MTd without NDEBUG (the filter never answers; GetResourceViewClone's asserts on; the
# workload destroys no view there, common.hpp DESTROY_VIEWS).
# -Root <folder>: a folder searched before the tree (its src\utils: a snapshot, the base tree's or a mutant's).
# -Part <name>: that part alone (its exit code). -Mutants: after the tree's run, the push part (T-F2a / T-F2b,
# d_r1592_1209) on each arm, each its own build: -Base <git ref> (the change's parent: T-F2a 0 differences, T-F2b fails
# there by design: no scan; and the cross-build compare: the base tree's oracle and gate logs equal the tree's, so run the
# tree with the push part) and the mutants MU-F2a..h of the tree's resource_upgrade.hpp (each must fail the part with a
# non-zero T-F2a or T-F2b line; MU-F2a / b / c / g in Release only). -Base must be a ref whose resource.hpp has the
# erase (R-430 F7): tests.cpp's erase parts need erase_block and use_resource_erase, so an older base does not compile.
# -Asan (amd64 Release, alone: not with -Part / -Mutants): the two pointer-form race parts under AddressSanitizer,
# process-heap allocations hooked (the shared maps' ProcessAllocator): a pointer form reading an erased node fails even
# when the heap hands its address back to the same handle. It replaces the normal run.
# -Step build: the tree's and every arm's modules, nothing run; -Step run: what was built, the same words.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [string]$OutDir = '', [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release',
  [string]$Root = '', [string]$Part = '', [switch]$Mutants, [string]$Base = '', [switch]$Asan, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
# build_cache: side by side
$ErrorActionPreference = 'Stop'
if ($Asan -and ($Architecture -ne 'amd64' -or $Configuration -ne 'Release' -or $Part -or $Mutants)) { throw '-Asan: amd64 Release only, without -Part / -Mutants' }
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repoRoot 'test\tw_view_filter'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$suffix = if ($Configuration -eq 'Debug') { "${Architecture}_debug" } else { $Architecture }
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path $repoRoot "build\tw_view_filter_test_$suffix" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$configFlags = if ($Configuration -eq 'Debug') { @('/Od', '/MTd', '/D_DEBUG') } else { @('/O2', '/MT', '/DNDEBUG') }
$includes = @('/I', $repoRoot, '/I', "$repoRoot\external\reshade", '/I', "$repoRoot\external\frozen\include", '/I', "$repoRoot\external\Detours\include",
  '/I', "$repoRoot\external\gtl\include")
$libraries = @('user32.lib', 'advapi32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib')
# The three modules into $folder, with $first (a folder holding src\utils) searched before the tree.
function Build-Test([string]$folder, [string]$first) {
  New-Item -ItemType Directory -Force -Path $folder | Out-Null
  $compile = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc') + $configFlags + @('/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations')
  $compile += if ($first) { @('/I', $first) + $includes } else { $includes }
  if ($Asan) {
    # The dynamic runtime is the one LLVM ships for clang-cl; it needs /MD and its DLL beside the exe.
    $compile = @($compile | ForEach-Object { if ($_ -eq '/MT') { '/MD' } else { $_ } }) + @('-fsanitize=address', '/Zi')
    Copy-Item -Force -Path 'C:\Program Files\LLVM\lib\clang\*\lib\windows\clang_rt.asan_dynamic-x86_64.dll' -Destination $folder
  }
  foreach ($module in @('partner', 'old')) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @compile /LD "$testRoot\$module.cpp" "/Fe:$folder\view_filter_${module}_$Architecture.dll" "/Fo:$folder\${module}.obj" /link /OPT:REF /OPT:ICF @libraries
    if ($LASTEXITCODE -ne 0) { throw "View filter $module compile failed ($folder)" }
  }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @compile "$testRoot\tests.cpp" "/Fe:$folder\view_filter_$Architecture.exe" "/Fo:$folder\tests.obj" /link /OPT:REF /OPT:ICF @libraries
  if ($LASTEXITCODE -ne 0) { throw "View filter test compile failed ($folder)" }
}
# The arms: src\utils copied (the base tree's from git, the tree's for the mutants), one edit each for a mutant.
$utils = 'src/utils'
$arms = [ordered]@{}
if ($Mutants -and $Base) { $arms['base'] = @() }
$scanTest = "if (view.handle == 0u`n        || utils::resource::ReadViewFilter(view.handle) == utils::resource::ViewFilterAnswer::SETTLED) {"
$scanAt = '// The view filter''s pre-scan'
# A settle test with one defect, inserted before the scan: phase / check / bit / OFF ignored. An edit's text must be in
# the header exactly once, or (a leading '*') at least once: every occurrence.
$settled = @'
inline bool MutantSettled(uint64_t handle) {
  const auto* filter = utils::resource::view_filter.data;
  const uint32_t index = utils::resource::ViewFilterIndex(handle);
  const bool bit_clear = (filter->enabled_bits[index / utils::resource::VIEW_FILTER_WORD_BITS].load() & (size_t{1u} << (index % utils::resource::VIEW_FILTER_WORD_BITS))) == 0u;
  const bool on = (filter->control.load() & utils::resource::VIEW_FILTER_OFF) == 0u;
  const bool phase_off = ((index ^ utils::resource::view_filter_phase.load(std::memory_order_relaxed)) % utils::resource::VIEW_FILTER_SELF_CHECK_FRAMES) != 0u;
  const bool check_off = !utils::resource::view_filter_check.load(std::memory_order_relaxed);
  return MUTANT_RULE;
}

'@
$mutantEdits = [ordered]@{
  'MU-F2a' = @(@($scanAt, ($settled -replace 'MUTANT_RULE', 'on && bit_clear && check_off') + $scanAt), @($scanTest, 'if (view.handle == 0u || MutantSettled(view.handle)) {'))
  'MU-F2b' = @(@($scanAt, ($settled -replace 'MUTANT_RULE', 'on && bit_clear && phase_off') + $scanAt), @($scanTest, 'if (view.handle == 0u || MutantSettled(view.handle)) {'))
  'MU-F2c' = @(@($scanAt, ($settled -replace 'MUTANT_RULE', 'on && phase_off && check_off') + $scanAt), @($scanTest, 'if (view.handle == 0u || MutantSettled(view.handle)) {'))
  'MU-F2d' = @(, @('*if (utils::resource::view_filter_reading.load(std::memory_order_acquire)) {', 'if (false) {'))
  'MU-F2e' = @(, @('ScanPushDescriptors<offsetof(reshade::api::sampler_with_resource_view, view),', 'ScanPushDescriptors<0u,'))
  'MU-F2f' = @(, @($scanTest, 'if (view.handle == 0u) return; if (utils::resource::ReadViewFilter(view.handle) == utils::resource::ViewFilterAnswer::SETTLED) {'))
  'MU-F2g' = @(@($scanAt, ($settled -replace 'MUTANT_RULE', 'bit_clear && phase_off && check_off') + $scanAt), @($scanTest, 'if (view.handle == 0u || MutantSettled(view.handle)) {'))
  'MU-F2h' = @(, @('return UpgradePushDescriptors(cmd_list, stages, layout, layout_param, update);', 'return UpgradePushDescriptors(cmd_list, stages, {0u}, layout_param, update);'))
}
# MU-F2a / b / c / g change the settle rule, which is NDEBUG only: Release arms (in Debug the tree never settles, so any
# rule would be killed there and prove nothing).
$releaseOnly = @('MU-F2a', 'MU-F2b', 'MU-F2c', 'MU-F2g')
foreach ($name in $(if ($Mutants) { $mutantEdits.Keys })) {
  if ($Configuration -eq 'Debug' -and $releaseOnly -contains $name) { "$Architecture $Configuration $name`: skipped (Release only: the settle rule is NDEBUG only)"; continue }
  $arms[$name] = $mutantEdits[$name]
}
if ($Step -ne 'run') {
  Build-Test $testBuild $Root
  foreach ($name in $arms.Keys) {
    $armRoot = Join-Path $testBuild "arm_$name"
    if (Test-Path -LiteralPath (Join-Path $armRoot $utils)) { Remove-Item -LiteralPath (Join-Path $armRoot $utils) -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $armRoot | Out-Null
    if ($name -eq 'base') {
      & git -C $repoRoot archive --format=tar -o (Join-Path $armRoot 'utils.tar') $Base $utils
      if ($LASTEXITCODE -ne 0) { throw "git archive $Base $utils failed" }
      # Windows' own tar: an MSYS tar on PATH reads 'C:' as a remote host.
      & (Join-Path $env:SystemRoot 'System32\tar.exe') -xf (Join-Path $armRoot 'utils.tar') -C $armRoot
      if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
    } else {
      # src first: into a missing destination Copy-Item would copy utils as 'src' itself.
      New-Item -ItemType Directory -Force -Path (Join-Path $armRoot 'src') | Out-Null
      Copy-Item -LiteralPath (Join-Path $repoRoot $utils) -Destination (Join-Path $armRoot 'src') -Recurse -Force
      $file = Join-Path $armRoot 'src\utils\resource_upgrade.hpp'
      $text = [System.IO.File]::ReadAllText($file) -replace "`r`n", "`n"
      foreach ($edit in $arms[$name]) {
        $from, $to = $edit
        # A leading '*': every occurrence (at least one).
        if ($from.StartsWith('*')) {
          $from = $from.Substring(1)
          if ($text.IndexOf($from) -lt 0) { throw "$name`: '$from' is not in resource_upgrade.hpp" }
          $text = $text.Replace($from, $to)
          continue
        }
        $at = $text.IndexOf($from)
        if ($at -lt 0 -or $text.IndexOf($from, $at + 1) -ge 0) { throw "$name`: '$from' is not in resource_upgrade.hpp exactly once" }
        $text = $text.Remove($at, $from.Length).Insert($at, $to)
      }
      [System.IO.File]::WriteAllText($file, $text)
    }
    Build-Test (Join-Path $testBuild "build_$name") $armRoot
  }
}
if ($Step -eq 'build') { return }
$exe = Join-Path $testBuild "view_filter_$Architecture.exe"
if ($Asan) {
  # Each part run directly: with RtlAllocateHeap hooked, the parent's CreateProcessW fails.
  $env:ASAN_OPTIONS = 'windows_hook_rtl_allocators=1:halt_on_error=1'
  foreach ($part in @('erase_pointer_form', 'erase_view_pointer_form')) {
    & $exe --part $part
    if ($LASTEXITCODE -ne 0) { throw "View filter ASan part $part failed" }
  }
  return
}
# The tree's push logs from an earlier run never reach the cross-build compare below.
Remove-Item -LiteralPath (Join-Path $testBuild 'push_oracle.log'), (Join-Path $testBuild 'push_candidate.log') -ErrorAction SilentlyContinue
if ($Part) {
  & $exe --part $Part
} else {
  & $exe
}
if ($LASTEXITCODE -ne 0) { throw 'View filter test failed' }
if (-not $Mutants) { exit 0 }

$results = @()
$failed = @()
foreach ($name in $arms.Keys) {
  $armBuild = Join-Path $testBuild "build_$name"
  $lines = @(& (Join-Path $armBuild "view_filter_$Architecture.exe") --part push)
  $code = $LASTEXITCODE
  $lines | Where-Object { $_ -match '^\s*(T-F2|differs|get_device|push:)' } | Select-Object -First 12 | ForEach-Object { "  [$name] $_" }
  $a = $lines | Where-Object { $_ -match '^T-F2a differ (\d+)' } | Select-Object -Last 1
  $differ = if ($a -match '^T-F2a differ (\d+)') { [int]$Matches[1] } else { -1 }
  $b = $lines | Where-Object { $_ -match '^T-F2b violations (\d+)' } | Select-Object -Last 1
  $violations = if ($b -match '^T-F2b violations (\d+)') { [int]$Matches[1] } else { -1 }
  if ($name -eq 'base') {
    $verdict = if ($differ -eq 0 -and $violations -gt 0) { "PASS (T-F2a 0 differences; T-F2b fails as it must without the scan: $violations)" } else { "FAIL (T-F2a $differ, T-F2b $violations, exit $code)" }
    if ($verdict -like 'FAIL*') { $failed += $name }
    # The design's oracle is the code at the change's parent: the base tree's own oracle arm must log what the tree's
    # oracle arm logged (byte for byte), and the base tree's gate what the tree's gate pushed (after the bar).
    $treeLogs = @('push_oracle.log', 'push_candidate.log') | ForEach-Object { Join-Path $testBuild $_ }
    $baseLogs = @('push_oracle.log', 'push_candidate.log') | ForEach-Object { Join-Path $armBuild $_ }
    if (@($treeLogs + $baseLogs | Where-Object { -not (Test-Path -LiteralPath $_) }).Count -ne 0) {
      $results += "$Architecture $Configuration cross-build: FAIL (the tree's run had no push part, or a log is missing)"
      $failed += 'cross-build'
    } else {
      $oracleSame = (Get-FileHash -LiteralPath $treeLogs[0]).Hash -eq (Get-FileHash -LiteralPath $baseLogs[0]).Hash
      $afterBar = { param($path) [System.IO.File]::ReadAllLines($path) | ForEach-Object { $_.Substring($_.IndexOf(' | ')) } }
      $treeAfter = & $afterBar $treeLogs[1]
      $baseAfter = & $afterBar $baseLogs[1]
      $candidateSame = ($treeAfter.Count -eq $baseAfter.Count) -and -not (Compare-Object $treeAfter $baseAfter -SyncWindow 0 -CaseSensitive)
      $results += "$Architecture $Configuration cross-build: oracle logs $(if ($oracleSame) { 'identical' } else { 'DIFFER' }), the gates' pushes after the bar $(if ($candidateSame) { "identical ($($treeAfter.Count) lines)" } else { 'DIFFER' })"
      if (-not ($oracleSame -and $candidateSame)) { $failed += 'cross-build' }
    }
  } elseif ($differ -lt 0 -or $violations -lt 0) {
    $verdict = "FAIL: crashed (a T-F2 line missing, exit $code)"
    $failed += $name
  } elseif ($code -ne 0 -and ($differ -gt 0 -or $violations -gt 0)) {
    $verdict = "killed (T-F2a differ $differ, T-F2b violations $violations, exit $code)"
  } else {
    $verdict = "NOT killed (T-F2a differ $differ, T-F2b violations $violations, exit $code)"
    $failed += $name
  }
  $results += "$Architecture $Configuration $name`: $verdict"
}
$results
if ($failed) { throw "View filter arms failed: $($failed -join ', ')" }
exit 0  # the last planted fault ended its program with an error, as it must
