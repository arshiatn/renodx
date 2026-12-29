# Smoke Light's six arrays and two tables: when the add-on makes them and gives them back (tests.cpp). amd64, Attila 64's page. rt_scene.hpp includes
# the add-on's embedded shaders: build renodx-twattila first (build\twattila.include).
# -Step build (inside build_lock): the test, seven mutants of the rules (rt_core.hpp StoresSmokeLight, StoresSmokeSun, GrassMet, GrassInEveryRay), one of the new arrays' clear
# (dlaa_bridge.hpp Prepare) and one of the row's greying (rt_scene.hpp), each a changed copy of its header; what they all read is compiled once.
# -Step run: the test on the graphics card (under 1 minute), the mutants' rules on the processor, each of which must fail, then the
# mutant without the clear on the card: its arrays must be missing from Windows' count, and nothing else may fail.
# -Mutant <name>: the rules alone and this one mutant of them, on the processor.
param([string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Mutant = '')
# build_cache: side by side
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_smoke_light_set' }
$external = Join-Path $repairRoot 'external'
$torches = 'return settings.smoke_light != 0 && settings.light_glow > 0.f && settings.local_lights;'
$sun = 'return settings.sun_shadows || settings.fog_shadows || (settings.smoke_cards && SmokeInPaths(settings));'
$met = '         || (GrassInEveryRay(settings) && (settings.local_lights || settings.specular_occlusion));'
$every = 'return settings.grass_every_ray && settings.grass_sway && settings.sway_range <= 0.f && dlaa_bridge::CompactState() != 0;'
$mutants = [ordered]@{
  none_at_real = @($torches, 'settings.local_lights;', 'settings.local_lights && !settings.torch_real;')
  none_with_torch_paths = @($torches, 'settings.local_lights;', 'settings.local_lights && !settings.torch_di;')
  made_without_torches = @($torches, ' && settings.local_lights;', ';')
  made_without_their_light = @($torches, 'settings.light_glow > 0.f && settings.local_lights', 'settings.local_lights')
  no_sun_for_the_fog = @($sun, ' || settings.fog_shadows', '')
  grass_left_out = @($met, $met, '         ;')
  grass_still_copies = @($every, ' && dlaa_bridge::CompactState() != 0', '')
}
if ($Mutant -ne '' -and -not $mutants.Contains($Mutant)) { throw "No mutant $Mutant" }
if ($Step -ne 'run') {
  $embed = Join-Path $repairRoot 'build\twattila.include'
  if (-not (Test-Path -LiteralPath (Join-Path $embed 'embed\shaders.h'))) { throw "No $embed\embed\shaders.h: build renodx-twattila first" }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  $Out = (New-Item -ItemType Directory -Force -Path $Out).FullName
  Set-Location -LiteralPath $Out
  $twattila = Join-Path $repairRoot 'src\games\twattila'
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O1', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations') +
    @($repairRoot, $embed, "$external\reshade", "$external\frozen\include", "$external\Detours\include", "$external\gtl\include" | ForEach-Object { '/I', $_ })
  # What rt_core.hpp includes, without a header that a mutant changes or that includes one of those (dlaa_bridge.hpp). RT_LIGHT_LIST: as tests.cpp.
  $shared = @('#define RT_LIGHT_LIST 1', '#include <windows.h>', '#include <d3d11_4.h>', '#include <embed/shaders.h>', '#include "src/utils/command_action_fast.hpp"') + ('camera_cut.hpp', 'frame_history.hpp', 'frame_trace.hpp',
    'grass_picture.hpp', 'kept_casters.hpp', 'kept_lights.hpp', 'light_stacks.hpp', 'middle_grey.hpp', 'nvapi.hpp', 'object_places.hpp', 'pixel_coverage.hpp', 'rays_preset.hpp', 'rt_light_table.hpp', 'rt_material_forms.h', 'soldier_reach.hpp',
    'torch_pair.hpp', 'unreal_meshes.hpp' | ForEach-Object { "#include `"src/games/twattila/$_`"" })
  $once = @(New-PrecompiledPart $shared "$Out\part" $flags)
  function Build-Test([string]$Exe, [string[]]$Overlay = @()) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags @once @Overlay (Join-Path $PSScriptRoot 'tests.cpp') /Fe:$Exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "smoke light set compile failed ($Exe)" }
  }
  # The test with one place of one header changed, as mutant_`$Name`.exe.
  function Build-Mutant([string]$Name, [string]$Header, [string]$Old, [string]$New) {
    $changed = Join-Path $Out "$($Name)_$Header"
    Write-ChangedText (Join-Path $twattila $Header) $changed $Old $New
    Build-Test "mutant_$Name.exe" (Get-OverlayWords (Join-Path $twattila $Header) $changed)
  }
  Build-Test 'smoke_light_set.exe'
  foreach ($fault in $mutants.GetEnumerator()) {
    if ($Mutant -ne '' -and $fault.Key -ne $Mutant) { continue }
    $rule, $from, $to = $fault.Value
    $changed = $rule.Replace($from, $to)
    if ($changed -eq $rule) { throw "The mutant $($fault.Key) changes nothing" }
    Build-Mutant $fault.Key 'rt_core.hpp' $rule $changed
  }
  if ($Mutant -eq '') {
    $clear = 'if (initial_data == nullptr && texture != &bridge.rt_vertices) {'
    Build-Mutant 'not_cleared' 'dlaa_bridge.hpp' $clear 'if (initial_data == nullptr && texture != &bridge.rt_vertices && slices == 1) {'
    $greying = 'return feature_settings::Upscaling(*aa) && sliders->sun_shadows != 0.f && sliders->light_glow > 0.f;'
    Build-Mutant 'greyed_at_real' 'rt_scene.hpp' $greying $greying.Replace(';', ' && !internal::torch_real_wanted.load(std::memory_order_relaxed);')
  }
}
if ($Step -eq 'build') { return }
Copy-Item -LiteralPath (Join-Path $Out 'smoke_light_set.exe') -Destination (Join-Path $Out 'renodx-tw-dlaa64.exe') -Force  # the bridge's helper
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if ($Mutant -eq '') { Invoke-OnCard -Exe (Join-Path $Out 'smoke_light_set.exe') -Minutes 2 -VramGb 2 -RamGb 1 } else { & (Join-Path $Out 'smoke_light_set.exe') rules }
if ($LASTEXITCODE -ne 0) { throw 'smoke light set test failed' }
foreach ($fault in $mutants.Keys) {
  if ($Mutant -ne '' -and $fault -ne $Mutant) { continue }
  $lines = @(& (Join-Path $Out "mutant_$fault.exe") rules)
  if ($LASTEXITCODE -ne 1) { throw "The mutant $fault did not fail (exit $LASTEXITCODE)" }
  $row = @{ grass_left_out = 'FAIL 1 grass, the torches alone, Every Ray'; grass_still_copies = 'FAIL 1 grass, Every Ray on a card without swaying copies' }[$fault]
  $failed = @($lines | Where-Object { "$_".StartsWith('FAIL') })
  if ($row -and ($failed.Count -ne 1 -or -not $failed[0].StartsWith($row))) { $lines; throw "The mutant $($fault): not its own row alone" }
  "PASS fault, $($fault): " + (@($lines | Where-Object { $_.StartsWith('FAIL') }) -join ' / ')
}
if ($Mutant -ne '') { exit 0 }
$lines = @(& (Join-Path $Out 'mutant_greyed_at_real.exe') rules)
$failed = @($lines | Where-Object { "$_".StartsWith('FAIL') })
if ($LASTEXITCODE -ne 1 -or $failed.Count -ne 2 -or -not $failed[0].StartsWith('FAIL 1 the row, Torch Light at Real') -or -not $failed[1].StartsWith('FAIL 1 the row, Real chosen, but no Ray Reconstruction')) { $lines; throw "The mutant greyed_at_real: not the row at Real alone, with Ray Reconstruction and with NRD (exit $LASTEXITCODE)" }
"PASS fault, greyed_at_real: $($failed -join ' / ')"
$lines = @(Invoke-OnCard -Exe (Join-Path $Out 'mutant_not_cleared.exe') -Minutes 2 -VramGb 2 -RamGb 1)
$failed = @($lines | Where-Object { "$_".StartsWith('FAIL') })
if ($LASTEXITCODE -ne 1 -or $failed.Count -ne 1 -or -not $failed[0].StartsWith('FAIL 2 video memory')) { $lines; throw "The mutant not_cleared: not the memory's row alone (exit $LASTEXITCODE)" }
"PASS fault, not_cleared: $($failed[0])"
exit 0  # the last planted fault ended its program with an error, as it must
