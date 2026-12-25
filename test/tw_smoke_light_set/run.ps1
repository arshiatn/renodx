# Smoke Light's four arrays: when the add-on makes them and gives them back (tests.cpp). amd64, Attila 64's page. rt_scene.hpp includes
# the add-on's embedded shaders: build renodx-twattila first (build\twattila.include).
# -Step build (inside build_lock): the test, four mutants of the rule (rt_core.hpp StoresSmokeLight), one of the new arrays' clear
# (dlaa_bridge.hpp Prepare), one of the row's greying (rt_scene.hpp), one of the grass's capture (rt_core.hpp GrassMet) and one of the cards
# without swaying copies (GrassInEveryRay) in a copy of the headers.
# -Step run: the test on the graphics card (under 1 minute), the mutants' rules on the processor, each of which must fail, then the
# mutant without the clear on the card: its arrays must be missing from Windows' count, and nothing else may fail.
param([string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_smoke_light_set' }
$external = Join-Path $repairRoot 'external'
$mutants = [ordered]@{
  made_at_real = @(' && !settings.torch_real;', ';')
  none_at_games_look = @('!settings.torch_real;', '!settings.torch_di;')
  made_without_torches = @(' && settings.local_lights && !settings.torch_real;', ' && !settings.torch_real;')
  made_without_their_light = @('settings.light_glow > 0.f && settings.local_lights && !settings', 'settings.local_lights && !settings')
}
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
  foreach ($mutant in $mutants.GetEnumerator()) {
    $rule = 'return settings.smoke_light != 0 && settings.light_glow > 0.f && settings.local_lights && !settings.torch_real;'
    if (([regex]::Matches($text, [regex]::Escape($rule))).Count -ne 1) { throw 'The rule is not in rt_core.hpp exactly once' }
    $changed = $rule.Replace($mutant.Value[0], $mutant.Value[1])
    if ($changed -eq $rule) { throw "The mutant $($mutant.Key) changes nothing" }
    [IO.File]::WriteAllText($core, $text.Replace($rule, $changed))
    Build-Test $mutantRoot "mutant_$($mutant.Key).exe"
  }
  [IO.File]::WriteAllText($core, $text)
  $met = '         || (GrassInEveryRay(settings) && (settings.local_lights || settings.specular_occlusion));'
  if (([regex]::Matches($text, [regex]::Escape($met))).Count -ne 1) { throw 'GrassMet''s last line is not in rt_core.hpp exactly once' }
  [IO.File]::WriteAllText($core, $text.Replace($met, '         ;'))
  Build-Test $mutantRoot 'mutant_grass_left_out.exe'
  $compact = ' && settings.sway_range <= 0.f && dlaa_bridge::CompactState() != 0;'
  if (([regex]::Matches($text, [regex]::Escape($compact))).Count -ne 1) { throw 'GrassInEveryRay''s helper is not in rt_core.hpp exactly once' }
  [IO.File]::WriteAllText($core, $text.Replace($compact, ' && settings.sway_range <= 0.f;'))
  Build-Test $mutantRoot 'mutant_grass_still_copies.exe'
  [IO.File]::WriteAllText($core, $text)
  $bridge = Join-Path $mutantRoot 'src\games\twattila\dlaa_bridge.hpp'
  $text = [IO.File]::ReadAllText($bridge)
  $clear = 'context->ClearUnorderedAccessViewFloat(bridge.rt_volume_'
  if (([regex]::Matches($text, [regex]::Escape($clear))).Count -ne 2) { throw 'The clear is not in dlaa_bridge.hpp exactly twice' }
  [IO.File]::WriteAllText($bridge, $text.Replace($clear, "// $clear"))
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
Invoke-OnCard -Exe (Join-Path $Out 'smoke_light_set.exe') -Minutes 2 -VramGb 2 -RamGb 1
if ($LASTEXITCODE -ne 0) { throw 'smoke light set test failed' }
foreach ($mutant in $mutants.Keys) {
  $lines = @(& (Join-Path $Out "mutant_$mutant.exe") rules)
  if ($LASTEXITCODE -ne 1) { throw "The mutant $mutant did not fail (exit $LASTEXITCODE)" }
  "PASS fault, $($mutant): " + (@($lines | Where-Object { $_.StartsWith('FAIL') }) -join ' / ')
}
$lines = @(& (Join-Path $Out 'mutant_greyed_late.exe') rules)
$failed = @($lines | Where-Object { "$_".StartsWith('FAIL') })
if ($LASTEXITCODE -ne 1 -or $failed.Count -ne 1 -or -not $failed[0].StartsWith('FAIL 1 the row, Torch Light at Real')) { $lines; throw "The mutant greyed_late: not the row at Real alone (exit $LASTEXITCODE)" }
"PASS fault, greyed_late: $($failed[0])"
$lines = @(& (Join-Path $Out 'mutant_grass_left_out.exe') rules)
$failed = @($lines | Where-Object { "$_".StartsWith('FAIL') })
if ($LASTEXITCODE -ne 1 -or $failed.Count -ne 1 -or -not $failed[0].StartsWith('FAIL 1 grass, the torches alone, Every Ray')) { $lines; throw "The mutant grass_left_out: not the torches' row alone (exit $LASTEXITCODE)" }
"PASS fault, grass_left_out: $($failed[0])"
$lines = @(& (Join-Path $Out 'mutant_grass_still_copies.exe') rules)
$failed = @($lines | Where-Object { "$_".StartsWith('FAIL') })
if ($LASTEXITCODE -ne 1 -or $failed.Count -ne 1 -or -not $failed[0].StartsWith('FAIL 1 grass, Every Ray on a card without swaying copies')) { $lines; throw "The mutant grass_still_copies: not that card's row alone (exit $LASTEXITCODE)" }
"PASS fault, grass_still_copies: $($failed[0])"
$lines = @(Invoke-OnCard -Exe (Join-Path $Out 'mutant_not_cleared.exe') -Minutes 2 -VramGb 2 -RamGb 1)
$failed = @($lines | Where-Object { "$_".StartsWith('FAIL') })
if ($LASTEXITCODE -ne 1 -or $failed.Count -ne 1 -or -not $failed[0].StartsWith('FAIL 2 video memory')) { $lines; throw "The mutant not_cleared: not the memory's row alone (exit $LASTEXITCODE)" }
"PASS fault, not_cleared: $($failed[0])"
exit 0  # the last planted fault ended its program with an error, as it must
