# The Ray Tracing Denoiser row and AMD FSR Ray Regeneration's answers in the add-on (tests.cpp, R-2413), CPU only, amd64.
# Needs a twattila build's include folder (the add-on's embedded shaders): -Include, by default build\twattila.include.
# The headers it tests are copied with each mutant's line edited in place (found exactly once, else the run stops): the line as
# it ships unless tw_row_mutant names that mutant, so one program holds them all. -OutDir: the program's folder.
param([string]$Include = '', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
$twattila = Join-Path $repairRoot 'src\games\twattila'
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_denoiser_row') (Split-Path -Leaf $repairRoot) }
$copies = Join-Path $testBuild 'copies\src\games\twattila'
New-Item -ItemType Directory -Force -Path (Join-Path $copies 'dlaa_helper') | Out-Null

# N: the mutant's number; Gate: the index in tests.cpp's GATES that has to fail; Edit: the line as it ships unless mutant N runs.
$mutants = @(
  @{ N = 1; Gate = 0; File = 'graphics_page.hpp'; What = 'both rows shown'; Anchor = '!denoised() && !ray_regeneration::Offered(); }'
     Edit = '!denoised() && (tw_row_mutant == 1 || !ray_regeneration::Offered()); }' },
  @{ N = 2; Gate = 0; File = 'graphics_page.hpp'; What = 'the row shown on a card that can not run it'; Anchor = '!denoised() && ray_regeneration::Offered(); }'
     Edit = '!denoised() && (tw_row_mutant == 2 || ray_regeneration::Offered()); }' },
  @{ N = 3; Gate = 0; File = 'graphics_page.hpp'; What = 'the grass row greyed at AMD''s'; Anchor = '.is_enabled = [b, denoised] { return b.rt->sun_softness > 0.f'
     Edit = '.is_enabled = [b, denoised, denoiser] { return (tw_row_mutant != 3 || denoiser() == ray_regeneration::DENOISER_NRD) && b.rt->sun_softness > 0.f' },
  @{ N = 4; Gate = 0; File = 'ray_regeneration.hpp'; What = 'the hidden row read'; Anchor = 'Offered() ? amd : every_card'
     Edit = '(Offered() && tw_row_mutant != 4) ? amd : every_card' },
  @{ N = 5; Gate = 1; File = 'ray_regeneration.hpp'; What = 'the key on every card'; Anchor = 'load(std::memory_order_relaxed) != AMD_VENDOR) return;'
     Edit = 'load(std::memory_order_relaxed) != AMD_VENDOR && tw_row_mutant != 5) return;' },
  @{ N = 6; Gate = 2; File = 'ray_regeneration.hpp'; What = 'the saved choice not read'; Anchor = 'row->ReadFromConfig(renodx::utils::settings::GetCurrentPresetName())->Write();'
     Edit = '(tw_row_mutant == 6 ? row->Set(row->default_value) : row->ReadFromConfig(renodx::utils::settings::GetCurrentPresetName()))->Write();' },
  @{ N = 7; Gate = 2; File = 'ray_regeneration.hpp'; What = 'the saved choice read in every frame'; Anchor = 'if (row->key.empty()) {'
     Edit = 'if (row->key.empty() || tw_row_mutant == 7) {' },
  @{ N = 8; Gate = 3; File = 'rt_scene.hpp'; What = 'AMD''s not asked for before the helper''s answer'; Anchor = '&& static_cast<int>(sliders.denoiser_fsr) == ray_regeneration::DENOISER_RAY_REGENERATION,'
     Edit = '&& static_cast<int>(sliders.denoiser_fsr) == ray_regeneration::DENOISER_RAY_REGENERATION && (tw_row_mutant != 8 || ray_regeneration::Offered()),' },
  @{ N = 9; Gate = 3; File = 'rt_scene.hpp'; What = 'AMD''s asked for on every card'; Anchor = 'dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) == ray_regeneration::AMD_VENDOR'
     Edit = '(dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) == ray_regeneration::AMD_VENDOR || tw_row_mutant == 9)' },
  @{ N = 10; Gate = 3; File = 'rt_scene.hpp'; What = 'no NRD beside AMD''s'; Anchor = '.nrd = ray_regeneration::Chosen(sliders.denoiser, sliders.denoiser_fsr) != ray_regeneration::DENOISER_BUILT_IN,'
     Edit = '.nrd = (tw_row_mutant == 10 ? ray_regeneration::Chosen(sliders.denoiser, sliders.denoiser_fsr) == ray_regeneration::DENOISER_NRD : ray_regeneration::Chosen(sliders.denoiser, sliders.denoiser_fsr) != ray_regeneration::DENOISER_BUILT_IN),' },
  @{ N = 11; Gate = 4; File = 'graphics_page.hpp'; What = 'the buttons bring AMD''s back'; Anchor = 'page_defaults.emplace_back("SharperGround", 0.f);'
     Edit = 'page_defaults.emplace_back("SharperGround", 0.f); if (tw_row_mutant == 11) page_defaults.emplace_back(ray_regeneration::KEY, 2.f);' },
  @{ N = 12; Gate = 5; File = 'ray_regeneration.hpp'; What = 'AMD''s never chosen again'; Anchor = 'if (!stopped || said || '
     Edit = 'if (!stopped || (said && tw_row_mutant != 12) || ' },
  @{ N = 13; Gate = 5; File = 'ray_regeneration.hpp'; What = 'one preset alone at NRD'; Anchor = '    row->WriteToConfig(renodx::utils::settings::global_name + suffix);'
     Edit = '    if (tw_row_mutant != 13) row->WriteToConfig(renodx::utils::settings::global_name + suffix);' },
  @{ N = 14; Gate = 5; File = 'ray_regeneration.hpp'; What = 'a helper that ends for a fresh one counted'; Anchor = 'exit_code == dlaa_bridge::HELPER_EXIT_RESTART);'
     Edit = 'exit_code == dlaa_bridge::HELPER_EXIT_RESTART && tw_row_mutant != 14);' },
  @{ N = 15; Gate = 5; File = 'ray_regeneration.hpp'; What = 'a living helper inside AMD''s code counted'; Anchor = '&& bridge.watchdog.failed.load()'
     Edit = '&& (bridge.watchdog.failed.load() || tw_row_mutant == 15)' },
  @{ N = 16; Gate = 5; File = 'ray_regeneration.hpp'; What = 'any end counted'; Anchor = 'const bool ended_inside = (answer & dlaa_bridge::RT_DI_OK_RAY_REGENERATION_INSIDE) != 0u'
     Edit = 'const bool ended_inside = ((answer & dlaa_bridge::RT_DI_OK_RAY_REGENERATION_INSIDE) != 0u || tw_row_mutant == 16)' },
  @{ N = 17; Gate = 6; File = 'rt_core.hpp'; What = 'AMD''s Light Bounce without the guides'; Anchor = '(settings.path_tracing || settings.ray_regeneration)'
     Edit = '(settings.path_tracing || (settings.ray_regeneration && tw_row_mutant != 17))' },
  @{ N = 18; Gate = 7; File = 'dlaa_bridge.hpp'; What = 'a stuck helper''s stop wiped'; Anchor = '!bridge.watchdog.failed.load() && WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT;'
     Edit = '(!bridge.watchdog.failed.load() || tw_row_mutant == 18) && (WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT || tw_row_mutant == 19);' },
  # 19's edit is mutant 18's line.
  @{ N = 19; Gate = 7; File = 'dlaa_bridge.hpp'; What = 'a gone helper''s stop wiped'; Anchor = 'const bool runs = bridge.process != nullptr'
     Edit = 'const bool runs = bridge.process != nullptr' },
  @{ N = 20; Gate = 7; File = 'dlaa_bridge.hpp'; What = 'the add-on''s end counted as a stop'; Anchor = '} else if (runs) {'
     Edit = '} else if (runs && tw_row_mutant != 20) {' },
  @{ N = 21; Gate = 7; File = 'dlaa_helper\rrg_marker.hpp'; What = 'an end inside not written'; Anchor = 'Overwrite(path, offsetof(RrgMarkerFile, faulted),'
     Edit = 'if (tw_row_mutant != 21) Overwrite(path, offsetof(RrgMarkerFile, faulted),' },
  @{ N = 22; Gate = 7; File = 'dlaa_helper\rrg_marker.hpp'; What = 'another file written into'; Anchor = '&& done == sizeof(marker) && marker.magic == MAGIC) {'
     Edit = '&& done == sizeof(marker) && (marker.magic == MAGIC || tw_row_mutant == 22)) {' },
  @{ N = 23; Gate = 0; File = 'graphics_page.hpp'; What = 'the rows go by what is chosen'; Anchor = 'const auto denoised = [] { return dlaa_bridge::bridge.reconstructing; };'
     Edit = 'const auto denoised = [b] { return (tw_row_mutant == 23) ? feature_settings::Reconstructing(*b.aa) : dlaa_bridge::bridge.reconstructing; };' },
  @{ N = 24; Gate = 0; File = 'graphics_page.hpp'; What = 'NRD Exact Light shown beside AMD''s denoiser'; Anchor = 'denoiser() == ray_regeneration::DENOISER_NRD && (gi_traced()'
     Edit = '(denoiser() == ray_regeneration::DENOISER_NRD || tw_row_mutant == 24) && (gi_traced()' },
  @{ N = 25; Gate = 3; File = 'rt_scene.hpp'; What = 'NRD Exact Light asked without NRD'; Anchor = '.nrd_exact = sliders.nrd_exact != 0.f && NrdChosen(sliders) &&'
     Edit = '.nrd_exact = sliders.nrd_exact != 0.f && (NrdChosen(sliders) || tw_row_mutant == 25) &&' },
  @{ N = 26; Gate = 3; File = 'rt_scene.hpp'; What = 'NRD Exact Light asked under Ray Reconstruction'; Anchor = '(!ray_reconstruction || dlaa_bridge::bridge.rr_refused),'
     Edit = '(!ray_reconstruction || (dlaa_bridge::bridge.rr_refused && tw_row_mutant != 27) || tw_row_mutant == 26),' },
  # 27's edit is mutant 26's line.
  @{ N = 27; Gate = 3; File = 'rt_scene.hpp'; What = 'NRD Exact Light left out where Ray Reconstruction was refused'; Anchor = '.nrd_exact = sliders.nrd_exact'; Edit = '.nrd_exact = sliders.nrd_exact' },
  @{ N = 28; Gate = 3; File = 'rt_core.hpp'; What = 'the torches without NVIDIA''s NRD where another cleans the rest'; Anchor = 'torch_pair_wanted.store(settings.torch_di &&'
     Edit = 'torch_pair_wanted.store((settings.nrd || tw_row_mutant != 28) && settings.torch_di &&' },
  @{ N = 29; Gate = 3; File = 'rt_scene.hpp'; What = 'ReSTIR PT kept from the players of AMD''s denoiser'; Anchor = '!= ray_regeneration::DENOISER_BUILT_IN;'
     Edit = '!= ray_regeneration::DENOISER_BUILT_IN && (tw_row_mutant != 29 || NrdChosen(sliders));' },
  @{ N = 30; Gate = 0; File = 'graphics_page.hpp'; What = 'ReSTIR PT said to need NRD'; Anchor = '"up to 3 GB more video memory, and Ray Reconstruction or a Ray Tracing Denoiser other than Built-in, which\n"'
     Edit = '"" + std::string(tw_row_mutant == 30 ? "up to 3 GB more video memory, and Ray Reconstruction or Ray Tracing Denoiser at NRD, which\n" : "up to 3 GB more video memory, and Ray Reconstruction or a Ray Tracing Denoiser other than Built-in, which\n") +' }
)
$utf8 = New-Object System.Text.UTF8Encoding $false
$files = @(Get-ChildItem -LiteralPath $twattila -File | Where-Object { $_.Extension -in '.hpp', '.h' } | ForEach-Object { $_.Name }) + 'dlaa_helper\rrg_marker.hpp'
foreach ($file in $files) {
  $text = [IO.File]::ReadAllText((Join-Path $twattila $file)).Replace("`r`n", "`n")
  foreach ($mutant in $mutants) {
    if ($mutant.File -ne $file) { continue }
    $found = ([regex]::Matches($text, [regex]::Escape($mutant.Anchor))).Count
    if ($found -ne 1) { throw "mutant $($mutant.N): its line in $file found $found times (want 1): $($mutant.Anchor)" }
    $text = $text.Replace($mutant.Anchor, $mutant.Edit)
  }
  # The copies' includes: the headers beside them, everything else from the repository.
  $text = $text.Replace('#include "../../../external/', '#include "external/').Replace('#include "../../', '#include "src/').Replace('#include "../', '#include "src/games/')
  $text = [regex]::Replace($text, '#include "\./([^"/]+/)', '#include "src/games/twattila/$1')
  $copy = Join-Path $copies $file
  if (-not (Test-Path -LiteralPath $copy) -or [IO.File]::ReadAllText($copy) -cne $text) { [IO.File]::WriteAllText($copy, $text, $utf8) }
}
$list = ($mutants | ForEach-Object { "X($($_.N), $($_.Gate), `"$($_.What)`")" }) -join ' '
[IO.File]::WriteAllText((Join-Path $testBuild 'mutants.hpp'), "#pragma once`ninline int tw_row_mutant = 0;`n#define ROW_MUTANTS(X) $list`n", $utf8)

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /FImutants.hpp /I $testBuild /I "$testBuild\copies" /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:denoiser_row.exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Denoiser row test compile failed' }
& (Join-Path $testBuild 'denoiser_row.exe')
if ($LASTEXITCODE -ne 0) { throw 'Denoiser row test failed' }
