# RT/PT Quality (tests.cpp, R-3238), CPU only, amd64, as Attila 64 compiles the page.
# Needs a twattila build's include folder (the add-on's embedded shaders): -Include, by default build\twattila.include.
# The headers it tests are copied with each mutant's line edited in place (found exactly once, else the run stops): the line as
# it ships unless tw_level_mutant names that mutant, so one program holds them all. -OutDir: the program's folder.
param([string]$Include = '', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
$twattila = Join-Path $repairRoot 'src\games\twattila'
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_quality_levels') (Split-Path -Leaf $repairRoot) }
$copies = Join-Path $testBuild 'copies\src\games\twattila'
New-Item -ItemType Directory -Force -Path $copies | Out-Null

# The add-on's own lines: the row in 64-bit Attila, the rule at the present once the card's maker is read, and after a change of slot; Water
# Caustics' default, its row, RT/PT's value and the form that it is.
$addon = [IO.File]::ReadAllText((Join-Path $twattila 'addon.cpp')).Replace("`r`n", "`n")
foreach ($line in '.quality_levels = ATTILA64,',
  "swapchain->get_device()->get_native()));`n  twattila::graphics_page::RunLevelRule();`n",
  "nullptr, [] {`n    twattila::display_peak::OnPresetChanged();`n    twattila::graphics_page::level_state.rule_due = true;`n  });",
  "`nconstexpr float WATER_CAUSTICS_DEFAULT = (ATTILA64 ? 1.f : 0.5f);`n",
  "      .key = `"WaterCaustics`",`n      .binding = &twattila::water_effects::water_caustics,`n      .default_value = WATER_CAUSTICS_DEFAULT,`n",
  '.water_caustics_preset = WATER_CAUSTICS_DEFAULT});', 'twattila::water_effects::light_from_waves = ATTILA64;') {
  if (([regex]::Matches($addon, [regex]::Escape($line))).Count -ne 1) { throw "addon.cpp: not found once: $line" }
}

# N: the mutant's number; Gate: the index in tests.cpp's GATES that has to fail, or a constant of tests.cpp for it; Edit: the line as it ships unless mutant N runs.
$mutants = @(
  # The faults of 1, 26, 52, 54, 55, 57, 61, 64 and 65 are in tests.cpp's tables; this line is any one of its file.
  @{ N = 1; Gate = 0; File = 'rays_preset.hpp'; What = 'a key misspelt'; Anchor = 'enum QualityLevel : int {'; Edit = 'enum QualityLevel : int {' },
  @{ N = 2; Gate = 2; File = 'graphics_page.hpp'; What = 'Effects at Output Resolution left off'; Anchor = 'if (level == LEVEL_HIGH) {'
     Edit = 'if (level == LEVEL_HIGH && tw_level_mutant != 2) {' },
  @{ N = 3; Gate = 1; File = 'graphics_page.hpp'; What = 'Medium always offered'; Anchor = 'if (LevelsDiffer(b, LEVEL_MEDIUM, LEVEL_HIGH))'
     Edit = 'if (LevelsDiffer(b, LEVEL_MEDIUM, LEVEL_HIGH) || tw_level_mutant == 3)' },
  @{ N = 4; Gate = 3; File = 'graphics_page.hpp'; What = 'a row left out of the match'; Anchor = '(level != LEVEL_LOW && (row.key == REFLECTIONS_ROW || row.key == CAUSTICS_ROW)) || setting->GetValue() == row.values[level - 1];'
     Edit = '(level != LEVEL_LOW && ((row.key == REFLECTIONS_ROW && tw_level_mutant != 20) || (row.key == CAUSTICS_ROW && tw_level_mutant != 47))) || (row.key == "PathTracingBounces" && tw_level_mutant == 4) || setting->GetValue() == row.values[level - 1];' },
  # 47's edit is mutant 4's line.
  @{ N = 47; Gate = 3; File = 'graphics_page.hpp'; What = 'the caustics held above Low'; Anchor = 'static LevelState level_state;'; Edit = 'static LevelState level_state;' },
  # 20's edit is mutant 4's line.
  @{ N = 20; Gate = 3; File = 'graphics_page.hpp'; What = 'the reflections'' method held above Low'; Anchor = 'inline bool FitsLevel('; Edit = 'inline bool FitsLevel(' },
  @{ N = 5; Gate = 3; File = 'graphics_page.hpp'; What = 'the card not asked'; Anchor = 'return !dlaa_bridge::OnNvidia() || setting->GetValue() != 0.f;'
     Edit = 'return (!dlaa_bridge::OnNvidia() && tw_level_mutant != 5) || setting->GetValue() != 0.f;' },
  @{ N = 6; Gate = 2; File = 'graphics_page.hpp'; What = 'Ray Reconstruction written on another maker''s card'; Anchor = 'if (dlaa_bridge::OnNvidia() && b.aa->ray_reconstruction == 0.f) {'
     Edit = 'if ((dlaa_bridge::OnNvidia() || tw_level_mutant == 6) && (b.aa->ray_reconstruction == 0.f || tw_level_mutant == 53)) {' },
  # 53's edit is mutant 6's line.
  @{ N = 53; Gate = 2; File = 'graphics_page.hpp'; What = 'a level writes over the player''s model'; Anchor = 'inline void WriteLevel('; Edit = 'inline void WriteLevel(' },
  @{ N = 7; Gate = 4; File = 'graphics_page.hpp'; What = 'the table''s number not compared'; Anchor = 'level_state.table < static_cast<float>(newest.number)) {'
     Edit = '(level_state.table < static_cast<float>(newest.number) || tw_level_mutant == 7)) {' },
  @{ N = 8; Gate = 4; File = 'graphics_page.hpp'; What = 'held against the new table instead of its own'; Anchor = 'FitsLevel(*written_with, level)) {'
     Edit = 'FitsLevel((tw_level_mutant == 8 ? newest : *written_with), level)) {' },
  @{ N = 9; Gate = 4; File = 'graphics_page.hpp'; What = 'the rule before the card''s maker is known'; Anchor = '|| dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) == 0'
     Edit = '|| (dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) == 0 && tw_level_mutant != 9)' },
  @{ N = 10; Gate = 3; File = 'graphics_page.hpp'; What = 'Custom saved as the level'; Anchor = "if (current == LEVEL_NONE) {`n"
     Edit = "if (current == LEVEL_NONE) {`n if (tw_level_mutant == 10) level_state.chosen = 0.f;`n" },
  @{ N = 11; Gate = 4; File = 'graphics_page.hpp'; What = 'no number written when nothing fits'; Anchor = '} else if (own == &newest || level_state.table == 0.f) {'
     Edit = '} else if (own == &newest || (level_state.table == 0.f && tw_level_mutant != 11)) {' },
  @{ N = 12; Gate = 2; File = 'graphics_page.hpp'; What = 'Low writes DLSS Preset'; Anchor = 'values.emplace_back(LEVEL_KEY, static_cast<float>(level));'
     Edit = 'if (tw_level_mutant == 12 && level == LEVEL_LOW) values.emplace_back("AntiAliasingDlaaPreset", 3.f); if (tw_level_mutant == 76) values.emplace_back("RayTracedTorchDi", 1.f); values.emplace_back(LEVEL_KEY, static_cast<float>(level));' },
  # 76's edit is mutant 12's line.
  @{ N = 76; Gate = 2; File = 'graphics_page.hpp'; What = 'a level turns Path-Traced Torch Light on again'; Anchor = 'inline bool LevelsDiffer('; Edit = 'inline bool LevelsDiffer(' },
  @{ N = 13; Gate = 1; File = 'graphics_page.hpp'; What = 'what acts asked of today''s state'; Anchor = 'const bool reconstructs = dlaa_bridge::OnNvidia() && b.aa->method == 5.f'
     Edit = 'const bool reconstructs = dlaa_bridge::OnNvidia() && b.aa->method == 5.f && (tw_level_mutant != 13 || b.aa->ray_reconstruction != 0.f)' },
  @{ N = 16; Gate = 6; File = 'graphics_page.hpp'; What = 'a script''s word that writes no row'; Anchor = 'if (const int level = static_cast<int>(chosen->GetValue()); level >= LEVEL_LOW'
     Edit = 'if (const int level = static_cast<int>(chosen->GetValue()); tw_level_mutant != 16 && level >= LEVEL_LOW' },
  @{ N = 17; Gate = 4; File = 'graphics_page.hpp'; What = 'a joined row written over the file''s own'; Anchor = '|| !reshade::get_config_value(nullptr, renodx::utils::settings::GetCurrentPresetName().c_str(), std::string(row.key)'
     Edit = '|| tw_level_mutant == 17 || !reshade::get_config_value(nullptr, renodx::utils::settings::GetCurrentPresetName().c_str(), std::string(row.key)' },
  @{ N = 18; Gate = 4; File = 'graphics_page.hpp'; What = 'the rule in slot Off'; Anchor = '|| renodx::utils::settings::IsPresetOff()) {'
     Edit = '|| (renodx::utils::settings::IsPresetOff() && tw_level_mutant != 18)) {' },
  @{ N = 19; Gate = 4; File = 'graphics_page.hpp'; What = 'sun shadows alone taken for RT/PT'
     Anchor = "&& ShadowMethodOf(b) == SHADOW_RAYS && AoMethodOf(b) == AO_PATHS && GiMethodOf(b) == GI_PATHS`n        && ReflectionMethodOf(b) == REFLECTION_RAYS) {"
     Edit = '&& (tw_level_mutant == 19 || (ShadowMethodOf(b) == SHADOW_RAYS && AoMethodOf(b) == AO_PATHS && GiMethodOf(b) == GI_PATHS && ReflectionMethodOf(b) == REFLECTION_RAYS))) {' },
  @{ N = 21; Gate = 4; File = 'graphics_page.hpp'; What = 'the rule in every frame'; Anchor = 'level_state.rule_due = false;'
     Edit = 'level_state.rule_due = (tw_level_mutant == 21);' },
  @{ N = 22; Gate = 2; File = 'graphics_page.hpp'; What = 'the reflections left on the screen after Low'; Anchor = "} else if (leaves_low) {`n        if (level_state.took_reflections != 0.f) {"
     Edit = "} else if (leaves_low && tw_level_mutant != 22) {`n        if (level_state.took_reflections != 0.f) {" },
  @{ N = 23; Gate = 4; File = 'graphics_page.hpp'; What = 'a level without its table''s number'
     Anchor = 'values.emplace_back(LEVEL_TABLE_KEY, static_cast<float>(LEVEL_TABLES.front().number));'
     Edit = 'if (tw_level_mutant != 23) values.emplace_back(LEVEL_TABLE_KEY, static_cast<float>(LEVEL_TABLES.front().number));' },
  @{ N = 24; Gate = 1; File = 'graphics_page.hpp'; What = 'the row live with nothing ray-traced'; Anchor = 'return ray_traced() || level_state.took_reflections != 0.f; };'
     Edit = 'return ray_traced() || level_state.took_reflections != 0.f || tw_level_mutant == 24 || (tw_level_mutant == 36 && level_state.Chosen() == LEVEL_LOW); };' },
  @{ N = 25; Gate = 0; File = 'rt_scene.hpp'; What = 'a saved 0 read as 1 bounce'; Anchor = "which holds these bounces already.`",`n          .min = 0.f,"
     Edit = "which holds these bounces already.`",`n          .min = (tw_level_mutant == 25 ? 1.f : 0.f)," },
  @{ N = 26; Gate = 4; File = 'rays_preset.hpp'; What = 'an RT/PT saved before the levels not known'; Anchor = 'struct LevelTable {'; Edit = 'struct LevelTable {' },
  @{ N = 27; Gate = 1; File = 'graphics_page.hpp'; What = 'the light cache''s row taken to act without the cache'; Anchor = 'rt_scene::SHARC_READY && b.rt->sharc != 0.f'
     Edit = 'rt_scene::SHARC_READY && (b.rt->sharc != 0.f || tw_level_mutant == 27)' },
  @{ N = 28; Gate = 1; File = 'graphics_page.hpp'; What = 'or to do nothing under ReSTIR PT without traced reflections'; Anchor = 'if (key == "RayTracedSharcUpdates") {'
     Edit = 'if (key == "RayTracedSharcUpdates" && (tw_level_mutant != 28 || !restir_pt || (rays_reflect && level != LEVEL_LOW))) {' },
  @{ N = 39; Gate = 1; File = 'graphics_page.hpp'; What = 'or to do nothing under Rays'; Anchor = 'return gi >= GI_FIRST_PATHS && '
     Edit = 'return gi >= (tw_level_mutant == 39 ? GI_PATHS : GI_FIRST_PATHS) && ' },
  @{ N = 29; Gate = 3; File = 'graphics_page.hpp'; What = 'a row that does nothing asked without a level'; Anchor = 'FitsRow(row, level) || !RowActs(b, row.key, level);'
     Edit = 'FitsRow(row, level) || (tw_level_mutant != 29 && !RowActs(b, row.key, level));' },
  @{ N = 30; Gate = 0; File = 'rt_scene.hpp'; What = 'the two numbers of records turned round'; Anchor = 'std::array{32768u, 65536u, 0u}'
     Edit = 'std::array{(tw_level_mutant == 30 ? 65536u : 32768u), (tw_level_mutant == 30 ? 32768u : 65536u), 0u}' },
  @{ N = 35; Gate = 3; File = 'graphics_page.hpp'; What = 'reflections turned on that Low never took'; Anchor = 'if (level_state.took_reflections != 0.f) {'
     Edit = 'if (level_state.took_reflections != 0.f || tw_level_mutant == 35) {' },
  # 36's edit is mutant 24's line.
  @{ N = 36; Gate = 3; File = 'graphics_page.hpp'; What = 'the row live at a Low that took nothing'; Anchor = 'inline int CurrentLevel('; Edit = 'inline int CurrentLevel(' },
  @{ N = 37; Gate = 5; File = 'graphics_page.hpp'; What = 'Torch Light Quality live under Ray Reconstruction'; Anchor = 'b.rt->torch_di != 0.f && !reconstructs);'
     Edit = 'b.rt->torch_di != 0.f && (!reconstructs || tw_level_mutant == 37));' },
  @{ N = 69; Gate = 5; File = 'graphics_page.hpp'; What = 'Torch Lists live where RTXDI picks the torches'; Anchor = '&& !TorchQualityActs(b, reconstructs, restir_pt);'
     Edit = '&& (tw_level_mutant == 69 || !TorchQualityActs(b, reconstructs, restir_pt));' },
  @{ N = 68; Gate = 3; File = 'graphics_page.hpp'; What = 'NRD Exact Light unseen without a level'; Anchor = 'if (key == "RayTracedNrdExact") {'
     Edit = 'if (key == "RayTracedNrdExact" && tw_level_mutant != 68) {' },
  @{ N = 62; Gate = 'TORCH_GATE'; File = 'rt_scene.hpp'; What = 'the row''s numbers from the time it had three steps'
     Anchor = 'static_cast<uint32_t>(std::clamp(static_cast<int>(sliders.torch_quality), 0, 4))'
     Edit = '(tw_level_mutant == 62 ? std::array{0u, 3u, 4u}[std::clamp(static_cast<int>(sliders.torch_quality), 0, 2)] : static_cast<uint32_t>(std::clamp(static_cast<int>(sliders.torch_quality), 0, 4)))' },
  @{ N = 63; Gate = 'TORCH_GATE'; File = 'graphics_page.hpp'; What = 'Fast and Medium by each other''s names'; Anchor = '.labels = {"Standard", "Fast", "Medium", "Unbiased", "Ultra"},'
     Edit = '.labels = {"Standard", (tw_level_mutant == 63 ? "Medium" : "Fast"), (tw_level_mutant == 63 ? "Fast" : "Medium"), "Unbiased", "Ultra"},' },
  @{ N = 64; Gate = 0; File = 'rays_preset.hpp'; What = 'Ultra''s torches at a step of the time the row had three'; Anchor = 'struct LevelRow {'; Edit = 'struct LevelRow {' },
  @{ N = 65; Gate = 'TORCH_GATE'; File = 'rays_preset.hpp'; What = 'the torches'' step not in the saved file'; Anchor = 'struct LevelRow {'; Edit = 'struct LevelRow {' },
  @{ N = 31; Gate = 3; File = 'graphics_page.hpp'; What = 'the places made anew under a held mouse'; Anchor = 'if (!held) {'
     Edit = 'if (!held || tw_level_mutant == 31 || (tw_level_mutant == 32 && std::ranges::find(places, current) == places.end())) {' },
  # 32's edit is mutant 31's line.
  @{ N = 32; Gate = 3; File = 'graphics_page.hpp'; What = 'or once something else changed the rows'; Anchor = 'inline std::vector<int> OfferedLevels('; Edit = 'inline std::vector<int> OfferedLevels(' },
  @{ N = 33; Gate = 4; File = 'graphics_page.hpp'; What = 'a row that stood before it joined taken for the player''s'; Anchor = '|| (row.stood && setting->IsUsingDefault())'
     Edit = '|| (row.stood && tw_level_mutant != 33 && (setting->IsUsingDefault() || tw_level_mutant == 34))' },
  @{ N = 38; Gate = 1; File = 'rt_scene.hpp'; What = 'the page''s question told as the player''s choice'
     Anchor = 'const bool ray_reconstruction = feature_settings::Reconstructing(aa);'
     Edit = 'const bool ray_reconstruction = (tw_level_mutant == 38 ? feature_settings::AaSettings(aa).ray_reconstruction : feature_settings::Reconstructing(aa));' },
  # 34's edit is mutant 33's line.
  @{ N = 34; Gate = 4; File = 'graphics_page.hpp'; What = 'such a row moved by hand and written over'; Anchor = 'inline void RunLevelRule() {'; Edit = 'inline void RunLevelRule() {' },
  # defaults_1226 (12-26).
  @{ N = 40; Gate = 2; File = 'graphics_page.hpp'; What = 'caustics given back that Low never took'; Anchor = 'if (level_state.took_caustics != 0.f && FitsRow(row, LEVEL_LOW)) {'
     Edit = 'if ((level_state.took_caustics != 0.f || tw_level_mutant == 40) && (FitsRow(row, LEVEL_LOW) || tw_level_mutant == 58)) {' },
  # 58's edit is mutant 40's line.
  @{ N = 58; Gate = 2; File = 'graphics_page.hpp'; What = 'caustics given back over a strength set by hand'; Anchor = 'inline bool TorchQualityActs('; Edit = 'inline bool TorchQualityActs(' },
  @{ N = 41; Gate = 2; File = 'graphics_page.hpp'; What = 'RT/PT writes over the player''s model'; Anchor = 'if (nvidia() && b.aa->ray_reconstruction == 0.f) renodx'
     Edit = 'if (nvidia() && (b.aa->ray_reconstruction == 0.f || tw_level_mutant == 41)) renodx' },
  @{ N = 42; Gate = 7; File = 'feature_settings.hpp'; What = 'Ray Reconstruction off for a new player'; Anchor = ".default_value = 1.f,`n        .label = `"Ray Reconstruction (Experimental)`","
     Edit = ".default_value = (tw_level_mutant == 42 ? 0.f : 1.f),`n        .label = `"Ray Reconstruction (Experimental)`"," },
  @{ N = 43; Gate = 7; File = 'graphics_page.hpp'; What = 'its saved Off left there'; Anchor = 'ClearSavedRows(2, {"AntiAliasingRayReconstruction"}'
     Edit = 'if (tw_level_mutant != 43) ClearSavedRows(2, {"AntiAliasingRayReconstruction"}' },
  @{ N = 44; Gate = 7; File = 'graphics_page.hpp'; What = 'a saved F cleared with it'; Anchor = '"AntiAliasingRayReconstruction", saved) && saved != 0.f;'
     Edit = '"AntiAliasingRayReconstruction", saved) && saved != 0.f && tw_level_mutant != 44;' },
  @{ N = 45; Gate = 4; File = 'graphics_page.hpp'; What = 'a saved RT/PT held up by the caustics'; Anchor = '|| (row.key == CAUSTICS_ROW && level != LEVEL_LOW)'
     Edit = '|| (row.key == CAUSTICS_ROW && level != LEVEL_LOW && tw_level_mutant != 45)' },
  @{ N = 46; Gate = 2; File = 'graphics_page.hpp'; What = 'the caustics back at RT/PT''s 1'; Anchor = 'values.emplace_back(row.key, level_state.took_caustics);'
     Edit = 'values.emplace_back(row.key, ((tw_level_mutant == 46 || (tw_level_mutant == 40 && level_state.took_caustics == 0.f)) ? 1.f : level_state.took_caustics));' },
  @{ N = 48; Gate = 1; File = 'graphics_page.hpp'; What = 'Low offered for the caustics alone'; Anchor = 'return key == "PathTracedUnifiedQuality" && restir_pt;'
     Edit = 'return (tw_level_mutant == 48 && key == CAUSTICS_ROW) || (key == "PathTracedUnifiedQuality" && restir_pt);' },
  @{ N = 49; Gate = 7; File = 'addon.cpp'; What = 'the caustics'' old default left there'; Anchor = 'twattila::graphics_page::ClearSavedRows(2, {"WaterCaustics"}'
     Edit = 'if (tw_level_mutant != 49) twattila::graphics_page::ClearSavedRows(2, {"WaterCaustics"}' },
  @{ N = 50; Gate = 8; File = 'rt_scene.hpp'; What = 'Ray Reconstruction without rays'; Anchor = 'aa->ray_reconstruction && aa->ray_tracing && !internal::CheapFogAlone(settings);'
     Edit = 'aa->ray_reconstruction && (aa->ray_tracing || tw_level_mutant == 50) && !internal::CheapFogAlone(settings);' },
  @{ N = 51; Gate = 8; File = 'feature_settings.hpp'; What = 'DLSS''s modes by the sizes of a model that rests'; Anchor = '(dlaa_bridge::bridge.reconstructing ? dlaa_bridge::RENDER_SIZES_RR'
     Edit = '((dlaa_bridge::bridge.reconstructing || (tw_level_mutant == 51 && Reconstructing(sliders))) ? dlaa_bridge::RENDER_SIZES_RR' },
  # low_level_1226 (12-26); 62 to 65 are the torches' (torch_light_quality_1226).
  @{ N = 52; Gate = 0; File = 'rays_preset.hpp'; What = 'Low switches Ray Reconstruction off'; Anchor = 'enum QualityLevel : int {'; Edit = 'enum QualityLevel : int {' },
  @{ N = 54; Gate = 0; File = 'rays_preset.hpp'; What = 'Low without the half-size bounce'; Anchor = 'enum QualityLevel : int {'; Edit = 'enum QualityLevel : int {' },
  @{ N = 55; Gate = 0; File = 'rays_preset.hpp'; What = 'Low with High''s sharing'; Anchor = 'enum QualityLevel : int {'; Edit = 'enum QualityLevel : int {' },
  @{ N = 57; Gate = 0; File = 'rays_preset.hpp'; What = 'Low writes Effects at Output Resolution off'; Anchor = 'enum QualityLevel : int {'; Edit = 'enum QualityLevel : int {' },
  @{ N = 61; Gate = 0; File = 'rays_preset.hpp'; What = 'Low writes the torches'' row'; Anchor = 'enum QualityLevel : int {'; Edit = 'enum QualityLevel : int {' },
  @{ N = 56; Gate = 9; File = 'light_bounce.hpp'; What = 'the render scale''s steps off the bounce''s size again'; Anchor = 'internal::PowerOfTwo((per_pixel ? 0.f : resolution), 3.f);'
     Edit = 'internal::PowerOfTwo((per_pixel ? 0.f : (resolution - (tw_level_mutant == 56 ? frame_history::EffectSteps() : 0.f))), 3.f);' },
  @{ N = 66; Gate = 9; File = 'rt_scene.hpp'; What = 'a refused Ray Reconstruction taken for one that runs'; Anchor = 'const bool reconstructs = aa->ray_reconstruction && !dlaa_bridge::bridge.rr_refused;'
     Edit = 'const bool reconstructs = aa->ray_reconstruction && (!dlaa_bridge::bridge.rr_refused || tw_level_mutant == 66);' },
  @{ N = 59; Gate = 10; File = 'graphics_page.hpp'; What = 'Auto one level off'; Anchor = 'if (const int level = card_level(); level != LEVEL_NONE) {'
     Edit = 'if (int level = card_level(); level != LEVEL_NONE) { if (tw_level_mutant == 59) level = (level % LEVEL_ULTRA) + 1;' },
  @{ N = 60; Gate = 10; File = 'graphics_page.hpp'; What = 'Auto live before the helper''s word'; Anchor = 'return (found <= dlaa_bridge::RT_VOLUME_ULTRA) ? static_cast<int>(found) : LEVEL_NONE;'
     Edit = 'return (tw_level_mutant == 60 && found == 0u) ? LEVEL_LOW : ((found <= dlaa_bridge::RT_VOLUME_ULTRA || tw_level_mutant == 67) ? static_cast<int>(found) : LEVEL_NONE);' },
  # 67's edit is mutant 60's line.
  @{ N = 67; Gate = 10; File = 'graphics_page.hpp'; What = 'Auto live at a word that is no level'; Anchor = 'inline bool RowActs('; Edit = 'inline bool RowActs(' },
  # 62 to 65 and 71 to 73 are other branches'.
  @{ N = 77; Gate = 12; File = 'rt_scene.hpp'; What = 'a saved Off of Balanced ReSTIR Light left'; Anchor = 'graphics_page::ClearGoneStep("RayTracedReuseBalanced", 0.f);'
     Edit = 'if (tw_level_mutant != 77) graphics_page::ClearGoneStep("RayTracedReuseBalanced", (tw_level_mutant == 70 ? 1.f : 0.f));' },
  # 70's edit is mutant 77's line.
  @{ N = 70; Gate = 12; File = 'rt_scene.hpp'; What = 'its Basic cleared, Low''s and Medium''s of AMD'; Anchor = 'graphics_page::ClearGoneStep("RayTracedReflectionReuse", 2.f);'
     Edit = 'graphics_page::ClearGoneStep("RayTracedReflectionReuse", 2.f);' },
  @{ N = 74; Gate = 11; File = 'rt_scene.hpp'; What = 'the reflections'' occlusion traced though no path brings the sky'; Anchor = 'settings.specular_occlusion = path_ambient && !(settings.reflections && settings.reflection_squared_lobe);'
     Edit = 'settings.specular_occlusion = (path_ambient || tw_level_mutant == 74) && !(settings.reflections && settings.reflection_squared_lobe && tw_level_mutant != 75);' },
  # 75's edit is mutant 74's line.
  @{ N = 75; Gate = 11; File = 'rt_scene.hpp'; What = 'or beside the rays'' whole reflections'; Anchor = 'tw_level_mutant != 75'; Edit = 'tw_level_mutant != 75' }
)
$utf8 = New-Object System.Text.UTF8Encoding $false
function Edit-Lines([string]$text, [string]$file) {
  foreach ($mutant in $mutants) {
    if ($mutant.File -ne $file) { continue }
    $found = ([regex]::Matches($text, [regex]::Escape($mutant.Anchor))).Count
    if ($found -ne 1) { throw "mutant $($mutant.N): its line in $file found $found times (want 1): $($mutant.Anchor)" }
    $text = $text.Replace($mutant.Anchor, $mutant.Edit)
  }
  return $text
}
foreach ($file in Get-ChildItem -LiteralPath $twattila -File | Where-Object { $_.Extension -in '.hpp', '.h' }) {
  $text = Edit-Lines ([IO.File]::ReadAllText($file.FullName).Replace("`r`n", "`n")) $file.Name
  if ($file.Name -eq 'rays_preset.hpp') {
    # The tables as a list the test can change.
    $list = 'inline constexpr std::array LEVEL_TABLES = '
    $end = "}  // namespace twattila::graphics_page`n"
    if (([regex]::Matches($text, [regex]::Escape($list))).Count -ne 1 -or -not $text.EndsWith($end)) { throw 'rays_preset.hpp: the tables not found once' }
    $text = $text.Replace($list, 'inline constexpr std::array SHIPPED_LEVEL_TABLES = ')
    $text = $text.Substring(0, $text.Length - $end.Length) + "inline std::vector<LevelTable> LEVEL_TABLES(SHIPPED_LEVEL_TABLES.begin(), SHIPPED_LEVEL_TABLES.end());`n`n$end"
  }
  # The copies' includes: the headers beside them, everything else from the repository.
  $text = $text.Replace('#include "../../../external/', '#include "external/').Replace('#include "../../', '#include "src/').Replace('#include "../', '#include "src/games/')
  $text = [regex]::Replace($text, '#include "\./([^"/]+/)', '#include "src/games/twattila/$1')
  $copy = Join-Path $copies $file.Name
  if (-not (Test-Path -LiteralPath $copy) -or [IO.File]::ReadAllText($copy) -cne $text) { [IO.File]::WriteAllText($copy, $text, $utf8) }
}
# The add-on's clears of Water Caustics saved at an old default, both, as a function's body.
$first = $addon.IndexOf('  twattila::graphics_page::ClearSavedRows(1, {"WaterCaustics"}, "WaterCausticsRevision"', [StringComparison]::Ordinal)
$last = $addon.IndexOf("  if constexpr (ATTILA64) {`n    twattila::graphics_page::ClearSavedRows(1, {`"FewerConstantUploads`"}", [StringComparison]::Ordinal)
if ($first -lt 0 -or $last -le $first) { throw 'addon.cpp: the clears of Water Caustics not found' }
[IO.File]::WriteAllText((Join-Path $testBuild 'caustics_rows.hpp'), (Edit-Lines $addon.Substring($first, $last - $first) 'addon.cpp'), $utf8)
$list = ($mutants | ForEach-Object { "X($($_.N), $($_.Gate), `"$($_.What)`")" }) -join ' '
[IO.File]::WriteAllText((Join-Path $testBuild 'mutants.hpp'), "#pragma once`ninline int tw_level_mutant = 0;`nconstexpr float WATER_CAUSTICS_DEFAULT = 1.f;`n#define LEVEL_MUTANTS(X) $list`n", $utf8)

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' /DRENODX_TW_TRACED_GI_FORM /DRT_LIGHT_LIST=1 --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations -Wno-deprecated-enum-float-conversion /FImutants.hpp /I $testBuild /I "$testBuild\copies" /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:quality_levels.exe /Fo:quality_levels.obj /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Quality levels test compile failed' }
& (Join-Path $testBuild 'quality_levels.exe')
if ($LASTEXITCODE -ne 0) { throw 'Quality levels test failed' }
