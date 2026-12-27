# PC Latency Stats' ping and markers (tests.cpp: no draws, its windows on a desktop of their own; the marker cases make a D3D11 device).
# -Before: the reflex.hpp before R-2759 (a ping read first carried the next frame's number): each check of such a ping has to refuse it, no other.
# -Step build: the programs alone (each fault's header in a folder of its own); -Step run (or -NoBuild): what was built.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$OutDir, [string]$Before, [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoBuild)
# build_cache: side by side
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_reflex_ping_$Architecture"
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
if ($OutDir) { $testBuild = $OutDir }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$detours = "$repairRoot\external\Detours\lib.$(if ($Architecture -eq 'x86') { 'X86' } else { 'X64' })\detours.lib"
$clang = if ($env:REFLEX_CLANG) { $env:REFLEX_CLANG } else { 'C:\Program Files\LLVM\bin\clang-cl.exe' }
$flags = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations', '/I', $repairRoot, '/I', "$repairRoot\external\reshade",
           '/I', "$repairRoot\external\frozen\include", '/I', "$repairRoot\external\Detours\include", '/I', "$repairRoot\external\gtl\include")
$libraries = @('/link', '/OPT:REF', '/OPT:ICF', $detours, 'user32.lib', 'advapi32.lib', 'd3d11.lib', 'dxgi.lib', 'dxguid.lib')
# One fault each, planted in a copy of reflex.hpp of its own: old text, new text, ...
$source = [IO.File]::ReadAllText("$repairRoot\src\games\twattila\reflex.hpp").Replace("`r`n", "`n")
$faults = [ordered]@{
  marking_needs_nvapi   = @("    state.running = false;`n    if (wanted != 0 ||", "    state.running = false;`n    state.marking = false;`n    if (wanted != 0 ||")
  late_flash            = @('if (pinger.active && (message', 'if ((message', "    internal::pinger.clicked = false;`n    internal::pinger.pinged", "    internal::pinger.pinged")
  flash_to_old_driver   = @(' || (type == TRIGGER_FLASH && !state.driver_flash)', '')
  flash_after_the_start = @("  if (pinger.clicked.exchange(false)) {`n    Mark(TRIGGER_FLASH);`n  }`n  Mark(RENDERSUBMIT_START);`n", "  Mark(RENDERSUBMIT_START);`n  if (pinger.clicked.exchange(false)) {`n    Mark(TRIGGER_FLASH);`n  }`n")
  flash_every_frame     = @('pinger.clicked.exchange(false)', 'pinger.clicked.load()')
  driver_when_refused   = @('if (!state.running || state.set_latency_marker == nullptr', 'if (state.set_latency_marker == nullptr')
  sleep_when_refused    = @('if (state.running && state.sleep != nullptr)', 'if (state.sleep != nullptr)')
  no_double_click       = @(' || message == WM_LBUTTONDBLCLK', '')
  silent_beside_xess    = @('!(presenting && backend == dlaa_bridge::FG_BACKEND_DLSS)', '!paced')
  fsr_counts_as_paced   = @('presenting && backend != dlaa_bridge::FG_BACKEND_FSR', 'presenting')
  switch_not_seen       = @(' && marking == state.marking', '')
  driver_beside_xell    = @('(result == 0 && !paced)', '(result == 0)')
  number_from_before    = @("    ++state.frame;`n    if (marking", '    if (marking')
  ping_from_before      = @("    internal::pinger.pinged = false;`n", '')
  own_ping_from_before  = @("    internal::pinger.pinged_here = false;`n", '')
  ping_to_the_next      = @('if (GetCurrentThreadId() == pinger.present_thread)', 'if (false)')
  ping_thread_not_asked = @('if (GetCurrentThreadId() == pinger.present_thread)', 'if (true)')
  late_ping_not_taken   = @('const bool pinged_late = pinger.pinged_here.exchange(false);', 'const bool pinged_late = false;')
  test_present_counts   = @('!std::exchange(state.in_present, false) || ', '')
  limit_needs_reflex    = @('const uint32_t wanted_limit = ((paced || !dlaa_bridge::OnNvidia()) ? 0u : frame_limit);', 'const uint32_t wanted_limit = (wanted != 0 ? frame_limit : 0u);')
  pings_behind          = @(' && GetForegroundWindow() == window)', ')')
  pings_without_a_tool  = @('pinger.wanted && pinger.active && window', 'pinger.active && window')
  pings_not_running     = @('pinger.wanted && pinger.active && window', 'pinger.wanted && window')
  no_line_in_the_log    = @('if (marking && !dlaa_bridge::OnNvidia())', 'if (false)')
}
# `$text` as reflex_copy.hpp in the folder `$name`, for /DREFLEX_COPY.
function Copy-Header([string]$text, [string]$name) {
  New-Item -ItemType Directory -Force -Path "$testBuild\$name" | Out-Null
  [IO.File]::WriteAllText("$testBuild\$name\reflex_copy.hpp", $text.Replace('#include "./', '#include "src/games/twattila/').Replace('#include "../../', '#include "src/'))
}
if (-not $NoBuild -and $Step -ne 'run') {
  # What reflex.hpp includes, without TraceLoggingProvider.h: tests.cpp sets its hooks before that one.
  $once = @(New-PrecompiledPart @('windows.h', 'd3d11.h', 'include/reshade.hpp', 'src/utils/directx.hpp', 'src/utils/log.hpp', 'src/games/twattila/frame_generation.hpp', 'src/games/twattila/nvapi.hpp' | ForEach-Object { "#include <$_>" }) "$testBuild\part" $flags)
  & $clang @flags @once "$PSScriptRoot\tests.cpp" /Fe:reflex_ping.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Reflex ping test compile failed' }
  foreach ($module in @(@{ Name = 'reflex_unload'; Define = '/DREFLEX_PINNED' }, @{ Name = 'reflex_unload_unpinned'; Define = '/DCONTROL_REFLEX_UNPINNED' })) {
    & $clang @flags /LD $module.Define "$PSScriptRoot\unload.cpp" "/Fe:$($module.Name).dll" @libraries
    if ($LASTEXITCODE -ne 0) { throw 'Reflex ping module compile failed' }
  }
  foreach ($name in $faults.Keys) {
    $text = $source
    for ($index = 0; $index -lt $faults[$name].Count; $index += 2) {
      $old = $faults[$name][$index]
      if (($text.Length - $text.Replace($old, '').Length) -ne $old.Length) { throw "fault ${name}: its text is not in reflex.hpp exactly once" }
      $text = $text.Replace($old, $faults[$name][$index + 1])
    }
    Copy-Header $text $name
    # The sender's faults (pings_*) are P3's, which the marker cases do not have.
    $defines = @('/DREFLEX_COPY') + @(if ($name -like 'pings_*') { '/DREFLEX_COPY_WINDOWS' })
    & $clang @flags @once /I "$testBuild\$name" @defines "$PSScriptRoot\tests.cpp" "/Fe:fault_$name.exe" @libraries
    if ($LASTEXITCODE -ne 0) { throw "fault ${name}: compile failed" }
  }
  if ($Before) {
    Copy-Header ([IO.File]::ReadAllText($Before)) 'before'
    & $clang @flags @once /I "$testBuild\before" /DREFLEX_COPY "$PSScriptRoot\tests.cpp" /Fe:reflex_before.exe @libraries
    if ($LASTEXITCODE -ne 0) { throw 'the older reflex.hpp: compile failed' }
  }
}
if ($Step -eq 'build') { return }
$failed = @()
& "$testBuild\reflex_ping.exe"
if ($LASTEXITCODE -ne 0) { $failed += 'the test' }
foreach ($name in $faults.Keys) {
  $lines = @(& "$testBuild\fault_$name.exe")
  $refusals = @($lines -match '^FAIL')
  $caught = $LASTEXITCODE -ne 0 -and $refusals.Count -ne 0
  "$(if ($caught) { 'CAUGHT' } else { 'MISSED' }): fault $name, $($refusals.Count) checks refuse it"
  $refusals | Select-Object -First 2 | ForEach-Object { "  $_" }
  if (-not $caught) { $failed += $name }
}
if ($Before) {
  $lines = @(& "$testBuild\reflex_before.exe")
  $read_first = @($lines -match '^(PASS|FAIL): .*a ping read first')
  $refused = @($read_first -match '^FAIL').Count
  $others = @($lines -match '^FAIL' -notmatch 'a ping read first').Count
  $passed = @($lines -match '^PASS').Count
  $held = $refused -ne 0 -and $refused -eq $read_first.Count -and $others -eq 0 -and $passed -ne 0
  "$(if ($held) { 'PASS' } else { 'FAIL' }): the older reflex.hpp: $refused of $($read_first.Count) checks of a ping read first refuse it, $others others do; $passed pass"
  if (-not $held) { $failed += 'the older reflex.hpp' }
}
if ($failed.Count) { throw "Reflex ping test failed: $($failed -join ', ')" }
'ALL PASSED, every fault caught'
exit 0  # the last planted fault ended its program with an error, as it must
