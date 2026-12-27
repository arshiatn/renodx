# Smoke Light's six arrays and two tables: when the add-on makes them and gives them back (tests.cpp). amd64, Attila 64's page. rt_scene.hpp includes
# the add-on's embedded shaders: build renodx-twattila first (build\twattila.include).
# -Step build (inside build_lock): the test, five mutants of the rules (rt_core.hpp StoresSmokeLight, StoresSmokeSun), one of the new arrays' clear
# (dlaa_bridge.hpp Prepare) and one of the row's greying (rt_scene.hpp) in a copy of the headers.
# -Step run: the test on the graphics card (under 1 minute), the mutants' rules on the processor, each of which must fail, then the
# mutant without the clear on the card: its arrays must be missing from Windows' count, and nothing else may fail.
# -Mutant <name>: the rules alone and this one mutant of them, on the processor.
param([string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Mutant = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_smoke_light_set' }
$external = Join-Path $repairRoot 'external'
$torches = 'return settings.smoke_light != 0 && settings.light_glow > 0.f && settings.local_lights && !settings.torch_real;'
$sun = 'return settings.sun_shadows || settings.fog_shadows || (settings.smoke_cards && SmokeInPaths(settings));'
$mutants = [ordered]@{
  made_at_real = @($torches, ' && !settings.torch_real;', ';')
  none_at_games_look = @($torches, '!settings.torch_real;', '!settings.torch_di;')
  made_without_torches = @($torches, ' && settings.local_lights && !settings.torch_real;', ' && !settings.torch_real;')
  made_without_their_light = @($torches, 'settings.light_glow > 0.f && settings.local_lights && !settings', 'settings.local_lights && !settings')
  no_sun_for_the_fog = @($sun, ' || settings.fog_shadows', '')
}
if ($Mutant -ne '' -and -not $mutants.Contains($Mutant)) { throw "No mutant $Mutant" }
if ($Step -ne 'run') {
  $embed = Join-Path $repairRoot 'build\twattila.include'
  if (-not (Test-Path -LiteralPath (Join-Path $embed 'embed\shaders.h'))) { throw "No $embed\embed\shaders.h: build renodx-twattila first" }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  function Build-Test([string]$SourceRoot, [string]$Exe) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O1 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $SourceRoot /I $embed /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" (Join-Path $PSScriptRoot 'tests.cpp') /Fe:$Exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "smoke light set compile failed ($Exe)" }
  }
  Build-Test $repairRoot 'smoke_light_set.exe'
  Copy-Item -LiteralPath 'smoke_light_set.exe' -Destination 'renodx-tw-dlaa64.exe' -Force
  $mutantRoot = Join-Path $Out 'mutant'
  foreach ($folder in 'src\games\twattila', 'src\games\twrome2', 'src\games\talesofarise_dlss', 'src\utils', 'src\mods') {
    & robocopy (Join-Path $repairRoot $folder) (Join-Path $mutantRoot $folder) *.hpp *.h /S /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
  }
  $core = Join-Path $mutantRoot 'src\games\twattila\rt_core.hpp'
  $text = [IO.File]::ReadAllText($core)
  foreach ($fault in $mutants.GetEnumerator()) {
    if ($Mutant -ne '' -and $fault.Key -ne $Mutant) { continue }
    $rule, $from, $to = $fault.Value
    if (([regex]::Matches($text, [regex]::Escape($rule))).Count -ne 1) { throw "The rule of $($fault.Key) is not in rt_core.hpp exactly once" }
    $changed = $rule.Replace($from, $to)
    if ($changed -eq $rule) { throw "The mutant $($fault.Key) changes nothing" }
    [IO.File]::WriteAllText($core, $text.Replace($rule, $changed))
    Build-Test $mutantRoot "mutant_$($fault.Key).exe"
  }
  if ($Mutant -ne '') {
    Remove-Item -LiteralPath $mutantRoot -Recurse -Force
    if ($Step -eq 'build') { return }
  }
}
if ($Step -ne 'run' -and $Mutant -eq '') {
  [IO.File]::WriteAllText($core, $text)
  $bridge = Join-Path $mutantRoot 'src\games\twattila\dlaa_bridge.hpp'
  $text = [IO.File]::ReadAllText($bridge)
  $clear = 'if (initial_data == nullptr && texture != &bridge.rt_vertices) {'
  if (([regex]::Matches($text, [regex]::Escape($clear))).Count -ne 1) { throw 'The clear is not in dlaa_bridge.hpp exactly once' }
  [IO.File]::WriteAllText($bridge, $text.Replace($clear, 'if (initial_data == nullptr && texture != &bridge.rt_vertices && slices == 1) {'))
  Build-Test $mutantRoot 'mutant_not_cleared.exe'
  [IO.File]::WriteAllText($bridge, $text)
  $page = Join-Path $mutantRoot 'src\games\twattila\rt_scene.hpp'
  $text = [IO.File]::ReadAllText($page)
  $greying = '!internal::torch_real_wanted.load(std::memory_order_relaxed)'
  if (([regex]::Matches($text, [regex]::Escape($greying))).Count -ne 1) { throw 'The greying is not in rt_scene.hpp exactly once' }
  [IO.File]::WriteAllText($page, $text.Replace($greying, '!internal::TorchReal()'))
  Build-Test $mutantRoot 'mutant_greyed_late.exe'
  Remove-Item -LiteralPath $mutantRoot -Recurse -Force
}
if ($Step -eq 'build') { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if ($Mutant -eq '') { Invoke-OnCard -Exe (Join-Path $Out 'smoke_light_set.exe') -Minutes 2 -VramGb 2 -RamGb 1 } else { & (Join-Path $Out 'smoke_light_set.exe') rules }
if ($LASTEXITCODE -ne 0) { throw 'smoke light set test failed' }
foreach ($fault in $mutants.Keys) {
  if ($Mutant -ne '' -and $fault -ne $Mutant) { continue }
  $lines = @(& (Join-Path $Out "mutant_$fault.exe") rules)
  if ($LASTEXITCODE -ne 1) { throw "The mutant $fault did not fail (exit $LASTEXITCODE)" }
  "PASS fault, $($fault): " + (@($lines | Where-Object { $_.StartsWith('FAIL') }) -join ' / ')
}
if ($Mutant -ne '') { exit 0 }
$lines = @(& (Join-Path $Out 'mutant_greyed_late.exe') rules)
$failed = @($lines | Where-Object { "$_".StartsWith('FAIL') })
if ($LASTEXITCODE -ne 1 -or $failed.Count -ne 1 -or -not $failed[0].StartsWith('FAIL 1 the row, Torch Light at Real')) { $lines; throw "The mutant greyed_late: not the row at Real alone (exit $LASTEXITCODE)" }
"PASS fault, greyed_late: $($failed[0])"
$lines = @(Invoke-OnCard -Exe (Join-Path $Out 'mutant_not_cleared.exe') -Minutes 2 -VramGb 2 -RamGb 1)
$failed = @($lines | Where-Object { "$_".StartsWith('FAIL') })
if ($LASTEXITCODE -ne 1 -or $failed.Count -ne 1 -or -not $failed[0].StartsWith('FAIL 2 video memory')) { $lines; throw "The mutant not_cleared: not the memory's row alone (exit $LASTEXITCODE)" }
"PASS fault, not_cleared: $($failed[0])"
exit 0  # the last planted fault ended its program with an error, as it must
