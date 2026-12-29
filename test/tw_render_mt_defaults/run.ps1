# The render_mt rows' shipped defaults (src/games/twattila/addon.cpp) against the end batch's defaults table (eba_ rev 2,
# section 6, ATN 2026-11-24): each row's default, its binding's start value and whether players see it; the add-on built
# with Threaded Draw Recording; the saved values cleared once; the worker pool's spin and the animation schedule. Reads the
# source only (nothing is built or run).
# -Source: another addon.cpp (a mutation check).
param([string]$Source = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Source -eq '') { $Source = Join-Path $repairRoot 'src\games\twattila\addon.cpp' }
$text = [System.IO.File]::ReadAllText($Source).Replace("`r`n", "`n")
$failures = [System.Collections.Generic.List[string]]::new()
function Check([bool]$ok, [string]$what) {
  if ($ok) { "ok   $what" } else { "FAIL $what"; $failures.Add($what) }
}
# The text from `start` to the line that closes it (`end`); empty when `start` is missing.
function Block([string]$start, [string]$end) {
  $at = $text.IndexOf($start, [StringComparison]::Ordinal)
  if ($at -lt 0) { return '' }
  return $text.Substring($at, $text.IndexOf($end, $at, [StringComparison]::Ordinal) - $at)
}
function Read-Source([string]$name) { [System.IO.File]::ReadAllText((Join-Path $repairRoot "src\games\twattila\$name")) }

# Built with Threaded Draw Recording (its rows, Parallel Instance Fill's and Fill With Draw Recording's), before any include.
$define = $text.IndexOf("`n#define TWATTILA_DRAW_RECORDING 1", [StringComparison]::Ordinal)
Check ($define -ge 0 -and $define -lt $text.IndexOf("`n#include", [StringComparison]::Ordinal)) 'TWATTILA_DRAW_RECORDING defined before the includes'

# Key, default, binding, its start value (both as addon.cpp writes them), shown to players.
$rows = @(
  @('DrawRecordingStage', '6.f', 'draw_recording_stage_row', '6.f', $true),
  @('DrawRecordingFamilies', '255.f', 'draw_recording_families_row', '255.f', $false),
  @('AnimationRowsWorkers', '1.f', 'animation_rows_row', '1.f', $true),
  @('ParallelInstanceFill', '0.f', 'instance_fill_row', '0.f', $false),
  @('FillWithDrawRecording', '0.f', 'fill_fold_row', '0.f', $false),
  @('ParallelEffectUpdate', '0.f', 'effect_update_row', '0.f', $true),
  @('ParallelEffectSpawns', '0.f', 'effect_spawns_row', '0.f', $false),
  @('CachedParticleCount', '0.f', 'particle_count_row', 'PARTICLE_COUNT_ROW_DEFAULT', $false),
  @('WorkerThreads', '1.f', 'worker_threads_row', '4.f', $true),
  @('KeepRenderCoreFree', 'KEEP_RENDER_CORE_DEFAULT', 'keep_render_core_row', 'KEEP_RENDER_CORE_DEFAULT', $true),
  @('FasterJobWakeUps', '0.f', 'job_wakeups_row', '0.f', $true),
  @('FasterRenderLists', '1.f', 'render_lists_row', '1.f', $true),
  @('FasterEffectPrefetch', '0.f', 'effect_prefetch_row', '0.f', $true),
  @('FasterEmitterPrefetch', '0.f', 'emitter_prefetch_row', '0.f', $true),
  @('FasterParticlePrefetch', '0.f', 'particle_prefetch_row', '0.f', $true),
  @('FasterSweepPrefetch', '0.f', 'sweep_prefetch_row', '0.f', $true),
  @('FewerConstantUploads', '(ATTILA64 ? 1.f : 0.f)', 'fewer_constant_uploads_row', '(ATTILA64 ? 1.f : 0.f)', $true),
  @('FewerDriverWaits', '0.f', 'fewer_driver_waits_row', '0.f', $true)
)
$hidden = '.is_visible = [] { return false; },'
foreach ($row in $rows) {
  $key, $default, $binding, $start, $shown = $row
  $block = Block ".key = `"$key`"," "`n      },"
  if ($block -eq '') { Check $false "$key declared"; continue }
  Check ($block -match "\.binding = &$binding,") "$key binds $binding"
  Check ($block.Contains(".default_value = $default,")) "$key default $default"
  Check ($block.Contains($hidden) -ne $shown) "$key $(if ($shown) { 'shown' } else { 'hidden' })"
  Check ($text -match "(?m)^float $binding = $([regex]::Escape($start));") "$binding starts at $start"
}
# The stage's 7 labels (6, the default, is the last one).
$stage = Block '.key = "DrawRecordingStage",' "`n      },"
Check ($stage.Contains('.labels = {"Off", "Test 1", "Test 2", "Test 3", "Test 4", "One Worker", "On"},')) 'DrawRecordingStage labels, On at 6'
# WorkerThreads' index 1 is 4 threads.
Check ($text -match '\.labels = \{"2", "4", "6", "8", "12", "16"\},') 'WorkerThreads index 1 = 4 threads'
# Animation Rows on Workers: Off / On only (Check through RENODX_TW_ANIMATION_CHECK).
$animation = Block '.key = "AnimationRowsWorkers",' "`n      },"
Check ($animation -match '\.labels = \{"Off", "On"\},' -and -not $animation.Contains('"Check"')) 'AnimationRowsWorkers labels Off / On'
# The four loop groups: on, hidden, all through DrawRecordingGroupRow.
$helper = Block 'DrawRecordingGroupRow(const char* key' "`n}`n"
Check ($helper -match '\.default_value = 1\.f,') 'draw recording groups default 1'
Check ($helper.Contains($hidden)) 'draw recording groups hidden'
Check ($text -match '(?m)^std::array<float, 4> draw_recording_group_rows = \{1\.f, 1\.f, 1\.f, 1\.f\};') 'draw recording groups start at 1'
foreach ($group in 'DepthA', 'ColourA', 'DepthB', 'ColourB') {
  Check ($text.Contains("DrawRecordingGroupRow(`"DrawRecording$group`",")) "DrawRecording$group declared"
}
# Values saved by older versions go once: revision 1's rows as they were; revision 2 every row above whose default changed
# or that is hidden.
Check ($text.Contains('twattila::graphics_page::ClearSavedRows(1, {"RayTracingDenoiser", "ScreenSpaceShadowsBannerLight", "ScreenSpaceShadowsColoured"});')) 'revision 1 rows unchanged'
$revision = Block 'twattila::graphics_page::ClearSavedRows(2, {' '});'
foreach ($key in 'DrawRecordingStage', 'DrawRecordingDepthA', 'DrawRecordingColourA', 'DrawRecordingDepthB', 'DrawRecordingColourB',
         'DrawRecordingFamilies', 'AnimationRowsWorkers', 'ParallelInstanceFill', 'FillWithDrawRecording', 'ParallelEffectSpawns',
         'CachedParticleCount') {
  Check ($revision.Contains("`"$key`"")) "$key cleared once at revision 2"
}
# RENODX_TW_POOL_SPIN_US unset: 3 us.
Check ((Read-Source 'worker_pool.hpp') -match 'constexpr uint32_t DEFAULT_SPIN_US = 3;') 'pool spin 3 us'
# Faster Game CPU Code (graphics_page.hpp's row, addon.cpp's binding) on; RENODX_TW_ANIMATION_SCHEDULE unset: stream.
Check ((Read-Source 'graphics_page.hpp') -match '(?s)\.key = "FasterGameCpuCode",.{0,200}?\.default_value = 1\.f,' -and $text -match '(?m)^float engine_code_row = 1\.f;') 'FasterGameCpuCode default 1'
# Faster Unit Data Copy: the row, its binding and the plugin's own default for a missing key agree (0 until its bar).
Check ($text -match '(?s)\.key = "UnitCopy",\s+\.binding = &unit_copy_row,\s+\.default_value = 0\.f,' -and $text -match '(?m)^float unit_copy_row = 0\.f;' -and (Read-Source 'attila64_plugin\plugin_block.h') -match '(?m)^inline constexpr int UNIT_COPY_DEFAULT = 0;\r?$') 'UnitCopy default 0 (row, binding, plugin key)'
Check ((Read-Source 'animation_rows.hpp').Contains('(text == "bulk" ? Schedule::BULK : Schedule::STREAM)')) 'animation schedule stream unless bulk'
# FCA item 1 (a bug fix, no row): the CPUs the game may use (the bench's env, else cpu_sets::Update every present), the pool's
# room from BudgetWorkers (none below 8 CPUs), every pool user's stage gated by it (L1 in its three places, C's worker stages
# before SiteGroups, the fill, the fold, B3b) and the count passed to the pool last.
Check ($text.Contains('const uint32_t game_cpus = game_cpus_env.value_or(twattila::cpu_sets::Update(!ATTILA64 && keep_render_core_row != 0.f, GAME_THREAD_MODULES));')) 'game_cpus: the env, else cpu_sets::Update (Keep Render Core Free never on the 64-bit port)'
Check ($text.Contains('const bool pool_room = (twattila::worker_pool::BudgetWorkers(game_cpus) != 0);')) 'pool_room from BudgetWorkers(game_cpus)'
Check ($text.Contains('const bool effect_update_on = (pool_room && effect_update_row != 0.f);') -and $text.Contains('bool pool_in_use = effect_update_on;') `
       -and $text.Contains('.effect_update = effect_update_on,') -and $text.Contains('twattila::effect_update::Update(effect_update_on,')) 'L1 gated by pool_room (pool, engine code, its Update)'
$gate = $text.IndexOf('if (recording_wakes_workers && !pool_room) {', [StringComparison]::Ordinal)
Check ($gate -ge 0 -and $gate -lt $text.IndexOf('recording_groups = twattila::draw_recording::SiteGroups(', [StringComparison]::Ordinal) `
       -and $text.Contains('pool_in_use |= (recording_wakes_workers && pool_room);')) 'C''s worker stages gated by pool_room before SiteGroups'
Check ($text.Contains('instance_fill_on = (pool_room && instance_fill_row != 0.f);')) 'instance fill gated by pool_room'
Check ($text.Contains('fill_fold_on = (pool_room && fill_fold_row != 0.f);')) 'fill fold gated by pool_room'
Check ($text.Contains('((animation_rows_row == 0.f || !pool_room)')) 'animation rows gated by pool_room'
Check ($text -match '\.env_generation = env_generation,\s+\.game_cpus = game_cpus\}\);') 'the pool gets .game_cpus = game_cpus, last'
# PK1-64 (the 64-bit port only): Fewer Driver Waits hidden there, its ring in the 32-bit game alone; Fewer Constant Uploads on there, alone
# moved to the CPU page's section CPU, its saved Off cleared once under the port's own revision key, and its once-line.
Check ($text.Contains('{.match = "FewerDriverWaits"},')) 'FewerDriverWaits in GAME_CODE_ROWS (hidden on the port)'
Check ($text -match 'if constexpr \(!ATTILA64\) \{\n    //[^\n]*\n    if \(queue->get_device\(\)->get_api\(\) == reshade::api::device_api::d3d11\) \{\n(?:      [^\n]*\n)+?      twattila::buffer_pool::Update\(context, fewer_driver_waits_row != 0\.f, traced\);\n' `
       -and $text -match 'if constexpr \(!ATTILA64\) \{\n    //[^\n]*\n    twattila::buffer_pool::Use\(\);\n  \}' `
       -and [regex]::Matches($text, 'buffer_pool::(Use|Update)\(').Count -eq 2) 'FewerDriverWaits: its ring in the 32-bit game alone'
Check ($text.Contains('const auto moved = std::ranges::find(settings, "FewerConstantUploads", &renodx::utils::settings::Setting::key);') `
       -and -not $text.Contains('{"FewerConstantUploads", "FewerDriverWaits"}') `
       -and -not ($text -match '"FewerDriverWaits"[^\n]*&renodx::utils::settings::Setting::key')) 'FewerConstantUploads alone moved to section CPU on the port (no find of FewerDriverWaits)'
$fcu = Block '.key = "FewerConstantUploads",' "`n      },"
Check ($fcu.Contains('.label = (ATTILA64 ? "Fewer Constant Uploads (restart)" : "Fewer Constant Uploads (Experimental)"),')) 'FewerConstantUploads label: (restart) on the port, (Experimental) on 32-bit'
Check ($fcu.Contains('.section = "Graphics (Experimental)",')) 'FewerConstantUploads 32-bit section Graphics (Experimental) unchanged'
Check ($text -match 'if constexpr \(ATTILA64\) \{\s*twattila::graphics_page::ClearSavedRows\(1, \{"FewerConstantUploads"\}, "Attila64SettingsRevision"\);') 'FewerConstantUploads cleared once on the port (Attila64SettingsRevision 1)'
$port_clear = $text.IndexOf('ClearSavedRows(1, {"FewerConstantUploads"}, "Attila64SettingsRevision");', [StringComparison]::Ordinal)
# The port's revision 2 (the 11-28 batch's defaults): every 64-bit preset saved 0 for both rows, right after revision 1.
Check ($text -match 'ClearSavedRows\(1, \{"FewerConstantUploads"\}, "Attila64SettingsRevision"\);\s*twattila::graphics_page::ClearSavedRows\(2, \{"EffectsOnAllCores", "KeepRenderCoreFree"\}, "Attila64SettingsRevision"\);') 'EffectsOnAllCores + KeepRenderCoreFree cleared once on the port (Attila64SettingsRevision 2)'
# The port's revisions 3 (Building Model Detail Distance from Grass Detail Distance) and 4 (Soldier Part Detail Distance
# from Model Detail Distance): each source copied into its new row while the key is below it and the row not saved yet,
# then the key written (4), all before settings::Use.
$rev3 = $text.IndexOf('"Attila64SettingsRevision", saved) || saved < 4) {', [StringComparison]::Ordinal)
$rev3_copy = $text.IndexOf('std::tuple{3, "GraphicsGrassDistance", "GraphicsBuildingModelDetail"},', [StringComparison]::Ordinal)
$rev4_copy = $text.IndexOf('std::tuple{4, "GraphicsObjectDetail", "GraphicsSoldierPartDetail"},', [StringComparison]::Ordinal)
$rev3_write = $text.IndexOf('reshade::set_config_value(nullptr, global.c_str(), "Attila64SettingsRevision", 4);', [StringComparison]::Ordinal)
# Each revision copied only while the saved key is below it (the skip after both tuples, before the key's write).
$revision_skip = if ($rev4_copy -ge 0) { $text.IndexOf('if (saved >= revision) continue;', $rev4_copy, [StringComparison]::Ordinal) } else { -1 }
Check ($rev3 -ge 0 -and $rev3 -lt $rev3_copy -and $rev3_copy -lt $rev4_copy -and $rev4_copy -lt $revision_skip -and $revision_skip -lt $rev3_write `
       -and $rev3_write -lt $text.IndexOf('renodx::utils::settings::Use(DLL_PROCESS_ATTACH', [StringComparison]::Ordinal)) 'Grass / Model Detail Distance copied once (Attila64SettingsRevision 3 / 4) before settings::Use'
# The port's revisions 5 (Skip the Game's Shadow Map Work on), 6 (Faster Fatigue Lookups on, R-1590), 7 (Battle
# Hand-over on, R-1866) and 8 (Ray Reconstruction Before Tone Mapping on, R-2016): a saved Off cleared once each, after
# revisions 3 / 4 (ClearSavedRows raises the key they test); then 9 (Rarer Objects in the Rays) and 10 (Back-Face Rejection), and 13
# (NVIDIA's forms as defaults, whose cells tw_unified_paths runs), 14 (Torch and Fire Shadow Softness), 17 (Torch Light in
# Path-Traced GI: a saved Off alone), 18 (Ray-Traced Specular Occlusion: a saved On alone) and 19 (Torch Light: a saved Game's
# Look alone), the port's last before settings::Use, with Path-Traced Torch Light's own (a saved Off alone), the battle rows' (On since the plugin's defaults are) and
# Reflection Rays' own (AMD's Quarter: a saved Every Pixel alone) behind them.
$rev5 = $text.IndexOf('twattila::graphics_page::ClearSavedRows(5, {"RayTracedSkipShadowPass"}, "Attila64SettingsRevision");', [StringComparison]::Ordinal)
Check ($rev3_write -ge 0 -and $rev5 -gt $rev3_write `
       -and $text -match 'ClearSavedRows\(5, \{"RayTracedSkipShadowPass"\}, "Attila64SettingsRevision"\);\s*twattila::graphics_page::ClearSavedRows\(6, \{"FatigueMemo"\}, "Attila64SettingsRevision"\);\s*twattila::graphics_page::ClearSavedRows\(7, \{"BattleHandOver"\}, "Attila64SettingsRevision"\);\s*twattila::graphics_page::ClearSavedRows\(8, \{"RayReconstructionBeforeToneMap"\}, "Attila64SettingsRevision"\);\s*twattila::graphics_page::ClearSavedRows\(9, \{"RayTracedUntracedCasters"\}, "Attila64SettingsRevision"\);\s*twattila::graphics_page::ClearSavedRows\(10, \{"light_bounce_backface"\}, "Attila64SettingsRevision"\);\s*// 13, NVIDIA.s forms as defaults:' `
       -and $text -match '(?s)set_config_value\(nullptr, global\.c_str\(\), "Attila64SettingsRevision", 13\);\s*\}\s*twattila::graphics_page::ClearSavedRows\(14, \{"RayTracedLightSoftness"\}, "Attila64SettingsRevision", .{0,300}?\}\);\s*// A saved Off is the old default.s[^\n]*\n\s*twattila::graphics_page::ClearSavedRows\(17, \{"RayTracedPathTorchLight"\}, "Attila64SettingsRevision", .{0,200}?"RayTracedPathTorchLight", saved\) && saved != 0\.f;\s*\}\);\s*// On in every ray-traced preset until[^\n]*\n\s*twattila::graphics_page::ClearSavedRows\(18, \{"RayTracedSpecularOcclusion"\}, "Attila64SettingsRevision", .{0,200}?saved != 1\.f;\s*\}\);\s*// A saved Game.s Look[^\n]*\n\s*twattila::graphics_page::ClearSavedRows\(19, \{"RayTracedTorchLight"\}, "Attila64SettingsRevision", .{0,200}?saved != 1\.f;\s*\}\);\s*// Light Through Leaves was[^\n]*\n\s*twattila::graphics_page::ClearSavedRows\(1, \{"RayTracedLeafLight"\}, "LeafLightRevision"\);\s*// On by default since NVIDIA.s torch light[^\n]*\n\s*twattila::graphics_page::ClearSavedRows\(1, \{"RayTracedTorchDi"\}, "TorchLightRevision", .{0,200}?"RayTracedTorchDi", saved\) && saved != 0\.f;\s*\}\);\s*// On by default since they were measured.{0,250}?twattila::graphics_page::ClearSavedRows\(1, \{"SoldiersAhead", "CachedParticleCount", "StepPiecesFirst"\}, "BattleRowsRevision"\);\s*twattila::graphics_page::ClearSavedRows\(2, \{"PackRows", "EarlySoldierSort", "PartCopyWide"\}, "BattleRowsRevision"\);\s*// Reflection Rays at AMD.s own default[^\n]*\n\s*twattila::graphics_page::ClearSavedRows\(1, \{"ssr_rays"\}, "ReflectionRaysRevision", .{0,200}?"ssr_rays", saved\) && saved != 0\.f;\s*\}\);\s*\}\s*twattila::display_peak::LoadOwner\(\);\s*renodx::utils::settings::Use\(DLL_PROCESS_ATTACH') 'RayTracedSkipShadowPass (Attila64SettingsRevision 5), FatigueMemo (6), BattleHandOver (7), RayReconstructionBeforeToneMap (8), 9 and 10, then 13, 14, 17, 18 and 19, Path-Traced Torch Light, the battle rows and Reflection Rays once on the port, after 3 / 4, before settings::Use'
Check ($port_clear -ge 0 -and $port_clear -lt $text.IndexOf('renodx::utils::settings::Use(DLL_PROCESS_ATTACH', [StringComparison]::Ordinal)) 'the port clear before settings::Use'
Check ($text.Contains('renodx::utils::log::i("[Total War] Fewer Constant Uploads: on.");')) 'Fewer Constant Uploads once-line'
Check ($text.Contains("`n    fewer_constant_uploads_logged = false;`n")) 'Fewer Constant Uploads once-flag reset at detach'
# PK5-64 P5-5 (the 64-bit port only): Faster Game CPU Code is the engine plugin's game code row, moved to the CPU page's
# section CPU with its port label, shown while the plugin offers the row, its restart note after it, and its value
# mirrored for the next start; the 32-bit row as before.
Check ($text.Contains('GAME_CODE = twattila::attila64_plugin::ROW_GAME_CODE,')) 'PluginRow::GAME_CODE = ROW_GAME_CODE'
Check ($text.Contains('{.match = "FasterGameCpuCode", .plugin_row = PluginRow::GAME_CODE},')) 'FasterGameCpuCode in GAME_CODE_ROWS with PluginRow::GAME_CODE'
$gc = Block 'const auto game_code = std::ranges::find(settings, "FasterGameCpuCode", &renodx::utils::settings::Setting::key);' "`n                    });"
Check ($gc.Contains('game_code_row->label = "Faster Game CPU Code (restart)";') -and $gc.Contains('game_code_row->section = CPU_SECTION;') `
       -and $gc.Contains('game_code_row->is_visible = [] { return GameCodeRowShown(PluginRow::GAME_CODE); };') `
       -and $gc.Contains('.label = RESTART_NOW,') -and $gc.Contains('return row->is_visible() && twattila::attila64_plugin_link::GameCodePending();')) 'FasterGameCpuCode on the CPU page: (restart) label, shown by its row, restart note'
Check ($gc.Contains("game_code_row->tooltip = `"Faster versions of some of the game's own CPU code, same results. Many rows below need it.\n`"`n                             `"+ Less CPU time in big battles. - Patches the game's code: if the game crashes, try it Off.`";")) 'FasterGameCpuCode port tooltip (what it does, then + and -)'
Check ($text -match 'MirrorRestartValues\(loader_frame_cap_row != 0\.f, static_cast<int>\(shadow_map_size\),\s+SteadyShadowMaps\(rt_settings\), engine_code_row != 0\.f\);') 'FasterGameCpuCode mirrored for the next start'
Check ((Read-Source 'graphics_page.hpp') -match '(?s)\.key = "FasterGameCpuCode",.{0,300}?\.label = "Faster Game CPU Code",') 'FasterGameCpuCode 32-bit label unchanged'
# R-038 (the 64-bit port only): the big battle fix is the engine plugin's animation pages row, a row and key of its own
# after the 32-bit row (which stays hidden on the port), its count mirrored for the next start, its restart note
# after it.
Check ($text.Contains('ANIM_PAGES = twattila::attila64_plugin::ROW_ANIM_PAGES,')) 'PluginRow::ANIM_PAGES = ROW_ANIM_PAGES'
Check ($text.Contains('{.match = "GraphicsAnimationPages", .plugin_row = PluginRow::ANIM_PAGES},') `
       -and $text.Contains("{.match = `"GraphicsBigBattleFix`"},`n")) 'GraphicsAnimationPages in GAME_CODE_ROWS with PluginRow::ANIM_PAGES, GraphicsBigBattleFix still hidden on the port'
Check ($text -match '(?s)animation_pages_choice =\s+std::clamp\(static_cast<int>\(animation_pages_row\), 0,.{0,120}?MirrorAnimationPages\(ANIMATION_PAGE_COUNTS\[animation_pages_choice\]\);') 'the animation pages row''s count mirrored for the next start'
Check ($text.Contains('constexpr std::array<int, 4> ANIMATION_PAGE_COUNTS = {0, 16, 32, 64};') `
       -and $text.Contains('.labels = {"Game''s", "16", "32", "64"},') -and $text.Contains('{"GraphicsAnimationPages", 0.f},')) 'GraphicsAnimationPages: Game''s / 16 / 32 / 64, default Game''s, in the Graphics defaults'
Check ($text.Contains('&& twattila::attila64_plugin_link::AnimationPagesPending();')) 'GraphicsAnimationPages restart note'
# PK2P P1a (the 64-bit port only): Keep Render Core Free is the engine plugin's render core, its default the plugin's
# CORE_RENDER bit (32-bit: 0, off; the port: on, PK2P W5), moved to the CPU page after Keep Battle Core Free, shown
# since its A/B measured it (RENDER_CORE_ROW_MEASURED true, the 11-28 batch), hidden while the plugin built no render
# part, the toggle also with RenderCore=0; its bit written by the link's Update; the 32-bit row as before.
Check ($text.Contains('constexpr float KEEP_RENDER_CORE_DEFAULT = ((ATTILA64 && twattila::attila64_plugin_link::RENDER_CORE_DEFAULT) ? 1.f : 0.f);')) 'KeepRenderCoreFree default: the plugin''s CORE_RENDER bit on the port, 0 on 32-bit'
Check ((Read-Source 'attila64_plugin_link.hpp') -match '(?s)inline constexpr bool RENDER_CORE_DEFAULT =\s+\(attila64_plugin::CORE_WANTED_DEFAULT & attila64_plugin::CORE_RENDER\) != 0;') 'RENDER_CORE_DEFAULT from CORE_WANTED_DEFAULT & CORE_RENDER'
Check ($text -match '(?m)^constexpr bool RENDER_CORE_ROW_MEASURED = true;') 'RENDER_CORE_ROW_MEASURED true (the port row shown since its A/B)'
Check ((Read-Source 'attila64_plugin\plugin_block.h') -match 'inline constexpr uint32_t CORE_WANTED_DEFAULT =\s+CORE_BATTLE \| CORE_RENDER \| CORE_STEP \| CORE_SPLIT \| CORE_HAND_OVER_POINT;') 'CORE_WANTED_DEFAULT: battle core, render core, battle step, contact split, hand-over point'
Check ($text.Contains('{.match = "KeepRenderCoreFree", .plugin_row = PluginRow::CPU_PLACEMENT},')) 'KeepRenderCoreFree in GAME_CODE_ROWS with PluginRow::CPU_PLACEMENT'
$rc = Block 'const auto render_core = std::ranges::find(settings, "KeepRenderCoreFree", &renodx::utils::settings::Setting::key);' "`n        });"
Check ($rc.Contains('render_core_row->label = "Keep Render Core Free";') -and $rc.Contains('render_core_row->section = CPU_SECTION;') `
       -and $rc.Contains('return render_core_shown() && render_core_state() != plugin::CORE_OFF_INI;') `
       -and $rc.Contains('.is_visible = render_core_shown,')) 'KeepRenderCoreFree on the CPU page: port label, toggle hidden with RenderCore=0, its status line'
Check ($text.Contains('return RENDER_CORE_ROW_MEASURED && GameCodeRowShown(PluginRow::CPU_PLACEMENT) && render_core_state() != 0;')) 'KeepRenderCoreFree shown only measured, the CPU row offered and the render part built'
$battle = $text.IndexOf('.key = "KeepBattleCoreFree",', [StringComparison]::Ordinal)
$render = $text.IndexOf('const auto render_core = std::ranges::find(settings, "KeepRenderCoreFree"', [StringComparison]::Ordinal)
Check ($battle -ge 0 -and $render -gt $battle -and $render -lt $text.IndexOf('const auto moved = std::ranges::find(settings, "FewerConstantUploads"', [StringComparison]::Ordinal)) 'KeepRenderCoreFree after Keep Battle Core Free, before Fewer Constant Uploads'
Check ($text.Contains('(RENDER_CORE_ROW_MEASURED ? keep_render_core_row != 0.f : twattila::attila64_plugin_link::RENDER_CORE_DEFAULT),')) 'KeepRenderCoreFree written to the plugin (link Update) only once measured'
# Faster Battle Step (PK8 Stage A, the port only): shown since the 11-28 batch (S-C passed), its default the plugin's.
Check ($text -match '(?m)^constexpr bool BATTLE_STEP_ROW_MEASURED = true;') 'BATTLE_STEP_ROW_MEASURED true (the row shown since S-C)'
# Effects on All Cores (PK9, the port only): Automatic by default (ATN 11-28), one constant for the binding and the row.
Check ($text -match '(?m)^constexpr float EFFECTS_ON_ALL_CORES_DEFAULT = 1\.f;' -and $text -match '(?m)^float effects_on_all_cores_row = EFFECTS_ON_ALL_CORES_DEFAULT;') 'EffectsOnAllCores starts at EFFECTS_ON_ALL_CORES_DEFAULT = 1 (Automatic)'
$eac = Block '.key = "EffectsOnAllCores",' "`n    });"
Check ($eac.Contains('.binding = &effects_on_all_cores_row,') -and $eac.Contains('.default_value = EFFECTS_ON_ALL_CORES_DEFAULT,') `
       -and $eac.Contains('.label = "Effects on All Cores",')) 'EffectsOnAllCores default EFFECTS_ON_ALL_CORES_DEFAULT, label without (Experimental)'
# Multithreaded Collisions (PK8 Stage B 14): shown since the 12-06 batch (G-E1), its default the plugin's (On, ATN 12-06); no CORE_SPLIT write while hidden.
Check ($text -match '(?m)^constexpr bool CONTACT_SPLIT_ROW_MEASURED = true;' -and $text.Contains('constexpr float MULTITHREADED_COLLISIONS_DEFAULT = (twattila::attila64_plugin_link::CONTACT_SPLIT_DEFAULT ? 1.f : 0.f);') -and $text -match '(?m)^float multithreaded_collisions_row = MULTITHREADED_COLLISIONS_DEFAULT;') 'MultithreadedCollisions shown, starts at the plugin default'
Check ($text -match '(?s)\.key = "MultithreadedCollisions",.{0,200}?\.default_value = MULTITHREADED_COLLISIONS_DEFAULT,\s+\.label = "Multithreaded Collisions",') 'MultithreadedCollisions default the plugin''s, label without (Experimental)'
Check ($text.Contains('(CONTACT_SPLIT_ROW_MEASURED ? std::optional<bool>(multithreaded_collisions_row != 0.f) : std::nullopt),')) 'MultithreadedCollisions written to the plugin (link Update) only once measured'
# Battle Hand-over (P8, the port only): shown since the 12-14 batch (R-1866, ATN 12-15), its default the plugin's (On);
# its row in KNOWN_ROWS once measured (the mask goes with the flag); no CORE_HAND_OVER_POINT write while not measured.
$link = Read-Source 'attila64_plugin_link.hpp'
Check ($link -match '(?m)^inline constexpr bool HAND_OVER_ROW_MEASURED = true;' -and $link.Contains('~(HAND_OVER_ROW_MEASURED ? 0u : plugin::RowBit(plugin::ROW_HAND_OVER))')) 'HAND_OVER_ROW_MEASURED true in the link; the hand-over row masked out of KNOWN_ROWS only while not measured'
Check ($link -match '(?s)inline constexpr bool HAND_OVER_DEFAULT =\s+\(attila64_plugin::CORE_WANTED_DEFAULT & attila64_plugin::CORE_HAND_OVER_POINT\) != 0;') 'HAND_OVER_DEFAULT from CORE_WANTED_DEFAULT & CORE_HAND_OVER_POINT'
Check ($text.Contains('constexpr float BATTLE_HAND_OVER_DEFAULT = (twattila::attila64_plugin_link::HAND_OVER_DEFAULT ? 1.f : 0.f);') -and $text -match '(?m)^float battle_hand_over_row = BATTLE_HAND_OVER_DEFAULT;') 'BattleHandOver starts at the plugin default'
$hon = Block '.key = "BattleHandOver",' "`n    });"
Check ($hon.Contains('.binding = &battle_hand_over_row,') -and $hon.Contains('.default_value = BATTLE_HAND_OVER_DEFAULT,') `
       -and $hon.Contains('.measured = twattila::attila64_plugin_link::HAND_OVER_ROW_MEASURED,') `
       -and $hon.Contains(".tooltip = `"Hands a finished battle step to the frame sooner. Single player only.\n`"`n                   `"+ Faster big battles, about the same frame times. - Experimental: report crashes.`",")) 'BattleHandOver row: binding, default the plugin''s, measured flag, player tooltip'
Check ($text -match '\(twattila::attila64_plugin_link::HAND_OVER_ROW_MEASURED \? std::optional<bool>\(battle_hand_over_row != 0\.f\)\s+: std::nullopt\),\s+SteadyShadowMaps\(rt_settings\)\);') 'BattleHandOver written to the plugin (link Update) only once measured'
# Sound Guard (R-012, d_sound_1208, the port only): a fix, on by default ([Attila64Plugin.Values] SoundGuard, absent = on); its
# row masked out of KNOWN_ROWS (a refusal raises no note); the add-on never names the install section (coord ruling 12-09).
Check ($link -match '(?s)inline constexpr uint32_t KNOWN_ROWS = [^;]*~plugin::RowBit\(plugin::ROW_SOUND_GUARD\)[^;]*;') 'the sound guard row out of KNOWN_ROWS'
Check ($link.Contains('inline constexpr auto SOUND_GUARD_KEY = Narrow(plugin::INI_SOUND_GUARD);') -and $link -match '\{\.restart_switch = RestartSwitch::SOUND_GUARD,\s+\.name = SOUND_GUARD_KEY\.data\(\), \.row = plugin::ROW_SOUND_GUARD, \.absent = 1\},') 'SoundGuard mirrored as its [Attila64Plugin.Values] key, absent = on'
Check (-not ($link -match 'plugin::INI_SECTION\b|ROW_INI_KEYS') -and -not ($text -match 'attila64_plugin::INI_SECTION\b|ROW_INI_KEYS|"Attila64Plugin"')) 'the add-on never names the install section or the install keys'
Check ($text -match '(?m)^float sound_guard_row = 1\.f;' -and $text -match '(?s)\.key = "SoundGuard",\s+\.binding = &sound_guard_row,\s+\.default_value = 1\.f,') 'SoundGuard starts On (default 1)'
# The game code row's pieces on the CPU page (the port only): each row's key, binding, plugin row and restart switch, its
# binding mirrored to that switch, one default for the binding and the row taken from the plugin's own constant, and its
# grey-out (every piece greys while Faster Game CPU Code is off).
# Key, binding, the add-on's default constant, RestartSwitch, the plugin's default constant, the row's is_enabled text.
$pieces = @(
  @('GameCodeAvx2', 'game_code_avx2_row', 'AVX2_GAME_CODE_DEFAULT', 'GAME_CODE_AVX2', 'GAME_CODE_AVX2_DEFAULT', 'return avx2_usable && game_code_on(); },'),
  @('LineOfSightLanes', 'los_lanes_row', 'FASTER_LINE_OF_SIGHT_DEFAULT', 'LOS_LANES', 'LOS_LANES_DEFAULT', 'return avx2_usable && game_code_on() && game_code_avx2_row != 0.f;'),
  @('FatigueMemo', 'fatigue_memo_row', 'FASTER_FATIGUE_LOOKUPS_DEFAULT', 'FATIGUE_MEMO', 'FATIGUE_MEMO_DEFAULT', '.is_enabled = game_code_on,'),
  @('SoldierPool', 'soldier_pool_row', 'FASTER_SOLDIER_POOL_DEFAULT', 'SOLDIER_POOL', 'SOLDIER_POOL_DEFAULT', '.is_enabled = game_code_on,'),
  @('SqrtInPlace', 'sqrt_in_place_row', 'FASTER_SQUARE_ROOTS_DEFAULT', 'SQRT_IN_PLACE', 'SQRT_IN_PLACE_DEFAULT', '.is_enabled = game_code_on,'),
  @('HasItemsOnce', 'has_items_row', 'FEWER_DRAW_LIST_WRITES_DEFAULT', 'HAS_ITEMS', 'HAS_ITEMS_DEFAULT', '.is_enabled = game_code_on,'),
  @('BillboardFlagAhead', 'flag_ahead_row', 'FASTER_BILLBOARD_COUNT_DEFAULT', 'FLAG_AHEAD', 'FLAG_AHEAD_DEFAULT', '.is_enabled = game_code_on,'))
$blockText = Read-Source 'attila64_plugin\plugin_block.h'
$pluginText = Read-Source 'attila64_plugin\main.cpp'
# Load Soldiers Ahead, Cached Particle Count, Battle Step First, Soldier Pack on Several Cores, Early Soldier Sort and Faster
# Soldier Part Copy on since they were measured in the game (R-1542), Pack Only Drawn Soldiers and Skip Mouse Picking Lists
# since they were built (the same picture): the plugin's default 1, the add-on's binding and row from
# it, what a missing key means the same.
foreach ($row in @(@('SoldiersAhead', 'soldiers_ahead_row', 'SOLDIERS_AHEAD_DEFAULT', 'SOLDIERS_AHEAD_DEFAULT'),
                   @('CachedParticleCount', 'particle_count_row', 'PARTICLE_COUNT_ROW_DEFAULT', 'CACHED_PARTICLE_COUNT_DEFAULT'),
                   @('StepPiecesFirst', 'step_pieces_row', 'STEP_PIECES_ROW_DEFAULT', 'STEP_PIECES_FIRST_DEFAULT'),
                   @('PackRows', 'soldier_pack_row', 'SOLDIER_PACK_DEFAULT', 'PACK_ROWS_DEFAULT'),
                   @('PackDrawnOnly', 'pack_drawn_only_row', 'PACK_DRAWN_ONLY_ROW_DEFAULT', 'PACK_DRAWN_ONLY_DEFAULT'),
                   @('PickingLists', 'picking_lists_row', 'PICKING_LISTS_ROW_DEFAULT', 'PICKING_LISTS_DEFAULT'),
                   @('EarlySoldierSort', 'early_soldier_sort_row', 'EARLY_SOLDIER_SORT_ROW_DEFAULT', 'EARLY_SOLDIER_SORT_DEFAULT'),
                   @('PartCopyWide', 'part_copy_row', 'PART_COPY_DEFAULT', 'PART_COPY_DEFAULT'))) {
  $key, $binding, $default, $pluginDefault = $row
  Check ($blockText -match "(?m)^inline constexpr int $pluginDefault = 1;\r?$" -and $pluginText -match ", $pluginDefault\)( != 0|; \w+ == 0\))" -and $link.Contains(".absent = plugin::$pluginDefault}")) "$key on in the plugin, also without its key"
  Check ($text -match "(?m)^float $binding = $default;" -and $text -match "(?s)add_switch_row\(\{\s+\.key = `"$key`",\s+\.binding = &$binding,\s+\.default_value = $default,") "$key's binding and row start at $default"
  # The constant itself is the plugin's: another one's (or a plain 0) would turn the feature off from the second start on.
  Check ($text -match "(?m)^constexpr float $default =\s+\((\(ATTILA64 && )?twattila::attila64_plugin::$pluginDefault != 0\)? \? 1\.f : 0\.f\);") "$key's $default is the plugin's $pluginDefault"
}
# Every switch the add-on writes for the next start: from the binding of the row that names it (a wrong one would turn the
# row's feature off from the second start on, the row still On), under the key and with the default the plugin reads.
$rowBindings = @{}
foreach ($match in [regex]::Matches($text, '(?s)\.binding = &(\w+),(?:(?!\.binding = ).)*?\.restart_switch = twattila::attila64_plugin_link::RestartSwitch::(\w+),')) {
  $rowBindings[$match.Groups[2].Value] = $match.Groups[1].Value
}
$mirrored = @{}
foreach ($match in [regex]::Matches($text, 'RestartSwitch::(\w+),\s+(\w+) != 0\.f\);')) { $mirrored[$match.Groups[1].Value] = $match.Groups[2].Value }
$switchKeys = [regex]::Matches($link, '\{\.restart_switch = RestartSwitch::(\w+),\s+\.name = (\w+)\.data\(\),\s+\.row = plugin::\w+,\s+\.absent = (?:plugin::)?(\w+)[,}]')
Check ($switchKeys.Count -eq [regex]::Matches($link, '\{\.restart_switch = ').Count -and $switchKeys.Count -eq $mirrored.Count) "every one of the $($switchKeys.Count) restart switches mirrored"
foreach ($match in $switchKeys) {
  $switch, $keyName, $absent = $match.Groups[1..3].Value
  $iniName = [regex]::Match($link, "constexpr auto $keyName = Narrow\(plugin::(\w+)\);").Groups[1].Value
  Check ($mirrored[$switch] -and $mirrored[$switch] -eq $rowBindings[$switch]) "RestartSwitch::$switch written from its own row's binding, $($rowBindings[$switch])"
  Check ($iniName -and $pluginText -match "\b$iniName, $absent\b") "RestartSwitch::$switch written under the plugin's $iniName, no key = $absent in both"
}
foreach ($piece in $pieces) {
  $key, $binding, $default, $switch, $pluginDefault, $enabled = $piece
  $row = Block ".key = ""$key""," "`n    });"
  Check ($row.Contains(".binding = &$binding,") -and $row.Contains(".default_value = $default,") `
         -and $row.Contains('.plugin_row = PluginRow::GAME_CODE,') `
         -and $row.Contains(".restart_switch = twattila::attila64_plugin_link::RestartSwitch::$switch,")) "$key row: binding, default $default, the game code row, RestartSwitch::$switch"
  Check ($row.Contains($enabled)) "$key row greyed by: $enabled"
  Check ($text.Contains("constexpr float $default = (twattila::attila64_plugin::$pluginDefault != 0 ? 1.f : 0.f);") `
         -and $text -match "(?m)^float $binding = $default;") "$key starts at $default, the plugin's $pluginDefault"
  Check ($text -match "RestartSwitch::$switch,\s+$binding != 0\.f\);") "$key's binding mirrored to RestartSwitch::$switch"
  # The key the add-on writes is the one the plugin reads: the same name, both in the values section.
  $plugin_key = [regex]::Match($blockText, "(?s)wchar_t (INI_\w+)\[\] = L""$key"";\s+inline constexpr int $pluginDefault = ").Groups[1].Value
  Check ($plugin_key -and $pluginText.Contains("$plugin_key, $pluginDefault") -and -not $pluginText.Contains(" ini_int($plugin_key")) "$key read by the plugin from the values section, with its $pluginDefault"
}
# Faster Engine Fix Conversions writes the rounding form A1 alone: hidden without AVX-512F, greyed where Windows keeps it
# off, without PerfFix 7.7.1, or while Faster Game CPU Code or AVX-512 Game Code is off.
$perffixBlocks = Block '.key = "PerfFixBlocks",' "`n    });"
Check ($text.Contains('const cpu_isa::IsaRow perffix_row = perffix_module::PerfFixRowFor(avx512f_row, perffix_state);') `
       -and $perffixBlocks.Contains('.isa_row = perffix_row,') `
       -and $perffixBlocks.Contains('return usable && game_code_on() && game_code_avx512_row != 0.f;')) 'PerfFixBlocks row: the AVX-512F row''s rule, greyed while Faster Game CPU Code or AVX-512 Game Code is off'
# Collision Prefetch (R-1548, the port only): the contact split row's ContactPrefetch key, its default the plugin's, greyed
# while Multithreaded Collisions is off.
$prefetch = Block '.key = "ContactPrefetch",' "`n    });"
Check ($prefetch.Contains('.binding = &contact_prefetch_row,') -and $prefetch.Contains('.default_value = COLLISION_PREFETCH_DEFAULT,') `
       -and $prefetch.Contains('.plugin_row = PluginRow::CONTACT_SPLIT,') `
       -and $prefetch.Contains('.restart_switch = twattila::attila64_plugin_link::RestartSwitch::CONTACT_PREFETCH,') `
       -and $prefetch.Contains('.is_enabled = [] { return multithreaded_collisions_row != 0.f; },')) 'ContactPrefetch row: binding, default, the contact split row, RestartSwitch::CONTACT_PREFETCH, greyed without Multithreaded Collisions'
Check ($text.Contains('constexpr float COLLISION_PREFETCH_DEFAULT = (twattila::attila64_plugin::CONTACT_PREFETCH_DEFAULT != 0 ? 1.f : 0.f);') `
       -and $text -match '(?m)^float contact_prefetch_row = COLLISION_PREFETCH_DEFAULT;' -and $text -match 'RestartSwitch::CONTACT_PREFETCH,\s+contact_prefetch_row != 0\.f\);') 'ContactPrefetch starts at the plugin''s CONTACT_PREFETCH_DEFAULT, mirrored to RestartSwitch::CONTACT_PREFETCH'
Check ($link -match '\{\.restart_switch = RestartSwitch::CONTACT_PREFETCH,\s+\.name = CONTACT_PREFETCH_KEY\.data\(\), \.row = plugin::ROW_CONTACT_SPLIT, \.absent = plugin::CONTACT_PREFETCH_DEFAULT\},') 'ContactPrefetch mirrored by the contact split row, absent = the plugin''s default'
# An instruction set row's tooltip: its IsaRow's only where it has one (none without the CPU bit: the row is hidden; a
# null text would end ConfigureAddon on such a CPU).
Check ($text -match '\.tooltip = \(\(row\.isa_row\.greyed_tooltip != nullptr\) \? row\.isa_row\.greyed_tooltip : row\.tooltip\),') 'an instruction set row takes its IsaRow''s greyed tooltip only when it has one'
Check ((Read-Source 'addon.cpp') -match '(?s)\.key = "KeepRenderCoreFree",.{0,300}?\.label = "Keep Render Core Free \(Experimental\)",\s+\.section = "Graphics \(Experimental\)",') 'KeepRenderCoreFree 32-bit label and section unchanged'
Check ((Read-Source 'worker_pool.hpp') -match 'constexpr uint32_t MIN_GAME_CPUS = 8;') 'MIN_GAME_CPUS 8'
# Automatic L1 (inside its row, which stays Off above): parallel from 20000 effect instances, serial below 16000, never below
# 256; the bench env RENODX_TW_L1_UNITS read again at the pool's env generation.
$effect = Read-Source 'effect_update.hpp'
Check ($effect.Contains('constexpr UnitRule SHIPPED_UNIT_RULE = {MIN_ROUND_UNITS, 20000, 16000};') -and $effect -match 'constexpr uint32_t MIN_ROUND_UNITS = 256;' `
       -and $effect.Contains('static UnitRule unit_rule = SHIPPED_UNIT_RULE;')) 'L1 rule 256 / 20000 / 16000'
Check ($text.Contains('twattila::effect_update::Update(effect_update_on, effect_spawns_row != 0.f, env_generation);')) 'L1 gets the env generation'
# PK3 S1 (R-496): clang-cl reads `_mm_prefetch`'s hint as a locality (the SDK's _MM_HINT_T0 = prefetcht2), so PrefetchRead's
# clang branch names the level itself and no file that includes prefetch.hpp calls `_mm_prefetch` or names an _MM_HINT_T.
# tw_engine_code's 23zi checks PrefetchRead's bytes only.
Check ((Read-Source 'prefetch.hpp').Replace("`r`n", "`n") -match '#if defined\(__clang__\)\n  __builtin_prefetch\(address, 0, 3\);\n#else') 'PrefetchRead''s clang branch: __builtin_prefetch(address, 0, 3)'
$prefetchUsers = Get-ChildItem -LiteralPath (Join-Path $repairRoot 'src\games\twattila') -Recurse -File -Include '*.hpp', '*.cpp', '*.h', '*.inc' |
  Where-Object { [System.IO.File]::ReadAllText($_.FullName) -match '#include "[./]*prefetch\.hpp"' }
Check (($prefetchUsers | ForEach-Object Name) -contains 'animation_rows.hpp') 'animation_rows.hpp includes prefetch.hpp'
foreach ($user in $prefetchUsers) {
  $userText = [System.IO.File]::ReadAllText($user.FullName)
  Check (-not ($userText.Contains('_mm_prefetch(') -or $userText.Contains('_MM_HINT_T'))) "$($user.Name) (includes prefetch.hpp): no _mm_prefetch( / _MM_HINT_T"
}

if ($failures.Count -ne 0) { throw "render_mt defaults: $($failures.Count) mismatch(es)" }
'render_mt defaults: all match'
