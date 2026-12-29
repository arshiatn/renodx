# AMD Anti-Lag 2's calls against a made driver library (tests.cpp): no graphics card, no window, no game. 64-bit, as AMD's header.
# -Step build: the programs alone (each fault's headers in a folder of its own); -Step run: what was built.
param([string]$OutDir, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
# build_cache: side by side
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
if (-not $OutDir) { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_anti_lag_amd64\$(Split-Path -Leaf $repoRoot)" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
$clang = 'C:\Program Files\LLVM\bin\clang-cl.exe'
$flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '/DTWATTILA_ANTI_LAG', '-Wno-deprecated-declarations', '/I', $repoRoot, '/I', "$repoRoot\external\reshade",
           '/I', "$repoRoot\external\frozen\include", '/I', "$repoRoot\external\Detours\include", '/I', "$repoRoot\external\gtl\include")
$libraries = @('/link', '/OPT:REF', '/OPT:ICF', "$repoRoot\external\Detours\lib.X64\detours.lib", 'user32.lib', 'advapi32.lib', 'd3d11.lib', 'dxgi.lib', 'dxguid.lib')
$sources = @{}
foreach ($name in 'reflex', 'anti_lag') { $sources[$name] = [IO.File]::ReadAllText("$repoRoot\src\games\twattila\$name.hpp").Replace("`r`n", "`n") }
# One fault each, planted in copies of the two headers: file, old text, new text, ...
$waits = "    lock.unlock();`n    anti_lag::Wait();`n    lock.lock();`n"
$faults = [ordered]@{
  before_the_present    = @('reflex', $waits, '', 'reflex', "  Mark(RENDERSUBMIT_END);`n  Mark(PRESENT_START);`n", "  Mark(RENDERSUBMIT_END);`n  Mark(PRESENT_START);`n  anti_lag::Wait();`n")
  twice_a_frame         = @('reflex', $waits, "    lock.unlock();`n    anti_lag::Wait();`n    anti_lag::Wait();`n    lock.lock();`n")
  shown_on_a_refusal    = @('anti_lag', 'internal::available = (result == S_OK);', 'internal::available = true;')
  off_still_calls       = @('anti_lag', "  if (!on && !state.enabled) return;`n", '')
  beside_generation     = @('anti_lag', ' && !frame_generation::Presenting()', '')
  never_let_go          = @('reflex', "  internal::pinger.pinged_here = false;`n  anti_lag::Stop();`n", "  internal::pinger.pinged_here = false;`n")
  add_on_never_lets_go  = @('reflex', "  internal::StopPings();`n  anti_lag::Stop();`n", "  internal::StopPings();`n")
  every_card            = @('anti_lag', ' || dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) != 0x1002', '')
  every_game            = @('anti_lag', 'row < 0.f || ', '')
  limit_lost            = @('anti_lag', '(on ? frame_limit.load(std::memory_order_relaxed) : 0u)', '0u')
  goes_on_after_a_fault = @('anti_lag', "    internal::available = false;`n    state.enabled = false;`n    AMD::AntiLag2DX11::DeInitialize(&state.context);`n", '')
  test_present_counts   = @('reflex', '!std::exchange(state.in_present, false) || ', '')
}
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  & $clang @flags /LD "$PSScriptRoot\fake_amdxx64.cpp" /Fe:amdxx64.dll
  if ($LASTEXITCODE -ne 0) { throw 'Anti-Lag 2 test: the made library did not compile' }
  $once = @(New-PrecompiledPart @('windows.h', 'd3d11.h', 'include/reshade.hpp', 'src/utils/directx.hpp', 'src/utils/log.hpp', 'src/games/twattila/frame_generation.hpp', 'src/games/twattila/nvapi.hpp' | ForEach-Object { "#include <$_>" }) "$OutDir\part" $flags)
  & $clang @flags @once "$PSScriptRoot\tests.cpp" /Fe:anti_lag.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Anti-Lag 2 test compile failed' }
  foreach ($name in $faults.Keys) {
    $texts = $sources.Clone()
    for ($index = 0; $index -lt $faults[$name].Count; $index += 3) {
      $file, $old, $new = $faults[$name][$index..($index + 2)]
      if (($texts[$file].Length - $texts[$file].Replace($old, '').Length) -ne $old.Length) { throw "fault ${name}: its text is not in $file.hpp exactly once" }
      $texts[$file] = $texts[$file].Replace($old, $new)
    }
    New-Item -ItemType Directory -Force -Path "$OutDir\$name" | Out-Null
    foreach ($file in $texts.Keys) {
      $text = $texts[$file].Replace('#include "./anti_lag.hpp"', '#include "anti_lag_copy.hpp"').Replace('#include "./', '#include "src/games/twattila/').Replace('#include "../../', '#include "src/')
      [IO.File]::WriteAllText("$OutDir\$name\${file}_copy.hpp", $text)
    }
    & $clang @flags @once /I "$OutDir\$name" /DANTI_LAG_COPY "$PSScriptRoot\tests.cpp" "/Fe:fault_$name.exe" @libraries
    if ($LASTEXITCODE -ne 0) { throw "fault ${name}: compile failed" }
  }
}
if ($Step -eq 'build') { return }
$failed = @()
& "$OutDir\anti_lag.exe"
if ($LASTEXITCODE -ne 0) { $failed += 'the test' }
foreach ($name in $faults.Keys) {
  $lines = @(& "$OutDir\fault_$name.exe")
  $refusals = @($lines -match '^FAIL')
  $caught = $LASTEXITCODE -ne 0 -and $refusals.Count -ne 0
  "$(if ($caught) { 'CAUGHT' } else { 'MISSED' }): fault $name, $($refusals.Count) checks refuse it"
  $refusals | Select-Object -First 2 | ForEach-Object { "  $_" }
  if (-not $caught) { $failed += $name }
}
if ($failed.Count) { throw "Anti-Lag 2 test failed: $($failed -join ', ')" }
'ALL PASSED, every fault caught'
exit 0  # the last planted fault ended its program with an error, as it must
