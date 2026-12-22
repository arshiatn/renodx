# PC Latency Stats' ping and markers (tests.cpp: no draws, its windows on a desktop of their own; the marker cases make a D3D11 device).
# -Before: an older reflex.hpp, whose NVIDIA markers have to be today's and which P7 has to refuse (it sent none on another vendor's GPU).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$OutDir, [string]$Before, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_reflex_ping_$Architecture"
if ($OutDir) { $testBuild = $OutDir }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$detours = "$repairRoot\external\Detours\lib.$(if ($Architecture -eq 'x86') { 'X86' } else { 'X64' })\detours.lib"
$clang = if ($env:REFLEX_CLANG) { $env:REFLEX_CLANG } else { 'C:\Program Files\LLVM\bin\clang-cl.exe' }
$flags = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations', '/I', $repairRoot, '/I', "$repairRoot\external\reshade",
           '/I', "$repairRoot\external\frozen\include", '/I', "$repairRoot\external\Detours\include", '/I', "$repairRoot\external\gtl\include")
$libraries = @('/link', '/OPT:REF', '/OPT:ICF', $detours, 'user32.lib', 'advapi32.lib', 'd3d11.lib', 'dxgi.lib', 'dxguid.lib')
# One fault each, planted in a copy of reflex.hpp: old text, new text, ...
$source = [IO.File]::ReadAllText("$repairRoot\src\games\twattila\reflex.hpp").Replace("`r`n", "`n")
$faults = [ordered]@{
  marking_needs_nvapi   = @("    state.running = false;`n    if (wanted != 0) {", "    state.running = false;`n    state.marking = false;`n    if (wanted != 0) {")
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
  test_present_counts   = @('!std::exchange(state.in_present, false) || ', '')
  no_line_in_the_log    = @('if (marking && !dlaa_bridge::OnNvidia())', 'if (false)')
}
function Copy-Header([string]$text, [string]$name) {
  [IO.File]::WriteAllText("$testBuild\$name.hpp", $text.Replace('#include "./', '#include "src/games/twattila/').Replace('#include "../../', '#include "src/'))
}
if (-not $NoBuild) {
  & $clang @flags "$PSScriptRoot\tests.cpp" /Fe:reflex_ping.exe @libraries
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
    Copy-Header $text 'reflex_copy'
    & $clang @flags /I $testBuild /DREFLEX_COPY "$PSScriptRoot\tests.cpp" "/Fe:fault_$name.exe" @libraries
    if ($LASTEXITCODE -ne 0) { throw "fault ${name}: compile failed" }
  }
  if ($Before) {
    Copy-Header ([IO.File]::ReadAllText($Before)) 'reflex_copy'
    & $clang @flags /I $testBuild /DREFLEX_COPY /DREFLEX_BEFORE "$PSScriptRoot\tests.cpp" /Fe:reflex_before.exe @libraries
    if ($LASTEXITCODE -ne 0) { throw 'the older reflex.hpp: compile failed' }
  }
}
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
  $other = @($lines -match '^FAIL: P7').Count
  $nvidia = @($lines -match '^FAIL' -notmatch 'P7').Count
  $passed = @($lines -match '^PASS').Count
  $held = $other -eq 3 -and $nvidia -eq 0 -and $passed -ne 0
  "$(if ($held) { 'PASS' } else { 'FAIL' }): the older reflex.hpp: P7 refuses it ($other of 3); its NVIDIA markers are today's ($passed the same, $nvidia not)"
  if (-not $held) { $failed += 'the older reflex.hpp' }
}
if ($failed.Count) { throw "Reflex ping test failed: $($failed -join ', ')" }
'ALL PASSED, every fault caught'
