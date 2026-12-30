# Path-Traced (ReSTIR PT)'s requests and rows, the add-on half (tests.cpp, R-2411), amd64.
# Needs a twattila build's include folder (the add-on's embedded shaders): -Include, by default build\twattila.include.
# The headers it tests are copied with each mutant's line edited in place (found exactly once, else the run stops): the line as
# it ships unless tw_unified_mutant names that mutant, so one program holds them all.
# Two programs: unified_paths.exe as the other games share the headers, unified_paths_attila64.exe with RENODX_TW_TRACED_GI_FORM and RT_LIGHT_LIST; in
# the second addon.cpp's own chain of 64-bit settings revisions runs, cut out of the file (attila64_revisions.hpp),
# and its lines of the traced light's strength (attila64_strength.hpp), of the water's guide (attila64_water_guide.hpp) and of when the
# haze's row is not grey (attila64_haze_row.hpp).
# Both hold the helper's lines that say who meets the smoke (helper_smoke.hpp) and its list of ReSTIR PT's kernels (helper_kernels.hpp).
# The run is on the GPU, under a shared ticket of tools\tw's GPU lock (-NoLock: the caller already holds it), never on the
# software device. -BuildOnly: compile, do not run. -OutDir: the program's folder (two runs beside each other).
param([string]$Include = '', [switch]$NoLock, [switch]$BuildOnly, [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
$twattila = Join-Path $repairRoot 'src\games\twattila'
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_unified_paths') (Split-Path -Leaf $repairRoot) }
$copies = Join-Path $testBuild 'copies\src\games\twattila'
New-Item -ItemType Directory -Force -Path $copies | Out-Null

# N: the mutant's number; Gate: the index in tests.cpp's GATES that has to fail; Edit: the line as it ships unless mutant N runs.
$mutants = @(
  @{ N = 1; Gate = 0; File = 'rt_core.hpp'; What = 'the route left out'; Anchor = '(dlaa_bridge::bridge.reconstructing ? dlaa_bridge::RT_DI_UNIFIED_RR : 0u)'
     Edit = '((dlaa_bridge::bridge.reconstructing && tw_unified_mutant != 1) ? dlaa_bridge::RT_DI_UNIFIED_RR : 0u)' },
  @{ N = 2; Gate = 0; File = 'rt_core.hpp'; What = 'a cut told only with the mode or the torches'; Anchor = '| (camera_cut::untold_cut.load(std::memory_order_relaxed) ? dlaa_bridge::RT_DI_RESET'
     Edit = '| ((di_ask || unified_ask || tw_unified_mutant != 2) && camera_cut::untold_cut.load(std::memory_order_relaxed) ? dlaa_bridge::RT_DI_RESET' },
  @{ N = 169; Gate = 0; File = 'rt_core.hpp'; What = 'the cut not told to the frame''s other requests'; Anchor = 'camera_cut::untold_cut.load(std::memory_order_relaxed) ? dlaa_bridge::RT_SCENE_RESET'
     Edit = '(camera_cut::untold_cut.load(std::memory_order_relaxed) && tw_unified_mutant != 169) ? dlaa_bridge::RT_SCENE_RESET' },
  @{ N = 332; Gate = 0; File = 'rt_core.hpp'; What = 'Torch Lists told to the mode, whose torches RTXDI picks'; Anchor = '((runtime.settings.unified && (unified_ask || UnifiedExpected()))'
     Edit = '((runtime.settings.unified && (unified_ask || UnifiedExpected()) && tw_unified_mutant != 332)' },
  @{ N = 3; Gate = 2; File = 'rt_core.hpp'; What = 'the 150 frames left in'; Anchor = '(runtime.path_frames >= PATH_AMBIENT_FRAMES || sky_starts);'
     Edit = '(runtime.path_frames >= PATH_AMBIENT_FRAMES || (sky_starts && tw_unified_mutant != 3));' },
  @{ N = 4; Gate = 2; File = 'rt_core.hpp'; What = 'the sky without the game''s cube'; Anchor = '(runtime.settings.path_kept_cube || runtime.settings.unified)'
     Edit = '(runtime.settings.path_kept_cube || (tw_unified_mutant == 28 ? sky_given : (runtime.settings.unified && tw_unified_mutant != 4)))' },
  @{ N = 5; Gate = 2; File = 'rt_core.hpp'; What = 'the sky in the first frame'; Anchor = '(runtime.sun_frame == runtime.frame && shows_last)'
     Edit = '(runtime.sun_frame == runtime.frame && (shows_last || tw_unified_mutant == 5))' },
  @{ N = 6; Gate = 2; File = 'rt_core.hpp'; What = 'after a gap the sky on top of the game''s'; Anchor = '(runtime.path_ambient_on && runtime.path_frames != 0)'
     Edit = '(runtime.path_ambient_on && (runtime.path_frames != 0 || tw_unified_mutant == 6))' },
  @{ N = 347; Gate = 2; File = 'rt_core.hpp'; What = 'Path Tracing without Caustics not told'; Anchor = '(runtime.settings.no_caustics ? dlaa_bridge::RT_RESTIR_NO_CAUSTICS'
     Edit = '((runtime.settings.no_caustics && tw_unified_mutant != 347) ? dlaa_bridge::RT_RESTIR_NO_CAUSTICS' },
  @{ N = 363; Gate = 1; File = 'rt_scene.hpp'; What = 'water bent at Medium too'; Anchor = '(sliders.unified_quality >= 2.f)'
     Edit = '(sliders.unified_quality >= (tw_unified_mutant == 363 ? 1.f : 2.f))' },
  @{ N = 358; Gate = 1; File = 'rt_scene.hpp'; What = 'Light Reuse in New Areas on at Medium too'; Anchor = '(sliders.unified_quality < 1.f)'
     Edit = '(sliders.unified_quality < (tw_unified_mutant == 358 ? 2.f : 1.f))' },
  @{ N = 359; Gate = 2; File = 'rt_core.hpp'; What = 'Light Reuse in New Areas not told'; Anchor = '(runtime.settings.pt_fallback ? dlaa_bridge::RT_RESTIR_PT_FALLBACK'
     Edit = '((runtime.settings.pt_fallback && tw_unified_mutant != 359) ? dlaa_bridge::RT_RESTIR_PT_FALLBACK' },
  @{ N = 361; Gate = 2; File = 'rt_core.hpp'; What = 'Water in Bounced Light not told'; Anchor = '(runtime.settings.water_bent ? dlaa_bridge::RT_RESTIR_WATER_BENT'
     Edit = '((runtime.settings.water_bent && tw_unified_mutant != 361) ? dlaa_bridge::RT_RESTIR_WATER_BENT' },
  @{ N = 348; Gate = 2; File = 'rt_core.hpp'; What = 'Bounced Light Distance not told'; Anchor = '.camera_range = runtime.settings.bounce_camera_range * RangeScale(),'
     Edit = '.camera_range = (tw_unified_mutant == 348 ? 0.f : runtime.settings.bounce_camera_range * RangeScale()),' },
  @{ N = 351; Gate = 16; AttilaOnly = $true; File = 'rt_core.hpp'; What = 'fewer paths than pixels with shared samples'
     Anchor = '((runtime.settings.preset_paths && !shares) ?'
     Edit = '((runtime.settings.preset_paths && (tw_unified_mutant == 351 || !shares)) ?' },
  @{ N = 352; Gate = 1; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'Fewer Rays by DLSS Mode asked for the Rays step'; Anchor = 'sliders.paths_by_dlss != 0.f && ray_reconstruction && !one_ray &&'
     Edit = 'sliders.paths_by_dlss != 0.f && ray_reconstruction && (tw_unified_mutant == 352 || !one_ray) &&' },
  @{ N = 349; Gate = 34; File = 'graphics_page.hpp'; What = 'Bounced Light Distance shown in ReSTIR PT'; Anchor = 'return path_gi() && ray_reconstruction() && !restir_pt_on(); };'
     Edit = 'return path_gi() && ray_reconstruction() && (tw_unified_mutant == 349 || !restir_pt_on()); };'; AttilaOnly = $true },
  @{ N = 7; Gate = 2; File = 'rt_core.hpp'; What = 'the bounce asks without its frame''s trace'; Anchor = '| ((runtime.unified_ask_frame == runtime.frame || bounce_pt_ask)'
     Edit = '| ((runtime.unified_ask_frame == runtime.frame || bounce_pt_ask || tw_unified_mutant == 7)' },
  @{ N = 8; Gate = 2; File = 'rt_core.hpp'; What = 'asked without a denoiser running'
     Anchor = '!bridge.nrd_ask_bounce : (bridge.nrd_ask_bounce && !PairRefused())'
     Edit = '!bridge.nrd_ask_bounce : ((bridge.nrd_ask_bounce || tw_unified_mutant == 8) && (!PairRefused() || tw_unified_mutant == 127))' },
  @{ N = 127; Gate = 29; File = 'torch_pair.hpp'; What = 'asked although the helper has no denoiser for the pair'; Anchor = 'constexpr TorchLight AfterBounce('
     Edit = 'constexpr TorchLight AfterBounce(' },  # 127's edit is mutant 8's line
  @{ N = 9; Gate = 2; File = 'rt_core.hpp'; What = 'the quality left out'; Anchor = '(runtime.settings.unified_quality <<'
     Edit = '((tw_unified_mutant == 9 ? 0u : runtime.settings.unified_quality) <<' },
  @{ N = 12; Gate = 1; File = 'rt_scene.hpp'; What = 'Short Ray Light Fix left as set'; Anchor = 'sliders.path_short_range != 0.f && !restir_pt,'
     Edit = 'sliders.path_short_range != 0.f && (!restir_pt || tw_unified_mutant == 12),' },
  @{ N = 13; Gate = 1; File = 'rt_scene.hpp'; What = 'the torches left as set'; Anchor = '.torch_di = sliders.torch_di != 0.f || unified,'
     Edit = '.torch_di = sliders.torch_di != 0.f || (unified && tw_unified_mutant != 13),' },
  @{ N = 14; Gate = 1; File = 'rt_scene.hpp'; What = 'the reflections read reservoirs nobody wrote'; Anchor = 'sliders.light_bounce == 2.f && !restir_pt,'
     Edit = 'sliders.light_bounce == 2.f && (!restir_pt || tw_unified_mutant == 14),' },
  @{ N = 15; Gate = 1; File = 'rt_scene.hpp'; What = 'the row''s place sent as the bridge''s value'; Anchor = 'std::array<uint32_t, 3>{1u, 0u, 2u}['
     Edit = 'std::array<uint32_t, 3>{(tw_unified_mutant == 15 ? 0u : 1u), (tw_unified_mutant == 15 ? 1u : 0u), 2u}[' },
  @{ N = 16; Gate = 1; File = 'rt_scene.hpp'; What = 'on with a helper that has none'; Anchor = 'return internal::unified_installed && sliders.unified'
     Edit = 'return (internal::unified_installed || tw_unified_mutant == 16) && sliders.unified' },
  @{ N = 17; Gate = 3; File = 'rt_scene.hpp'; What = 'the cut not told at the ambient occlusion pass'
     Anchor = "if (frame_history::MainViewport(native)) {`n      anti_aliasing::NoteMainCamera(camera.Get());"
     Edit = 'if (tw_unified_mutant != 17 && frame_history::MainViewport(native)) { anti_aliasing::NoteMainCamera(camera.Get());' },
  @{ N = 18; Gate = 4; File = 'rt_scene.hpp'; What = 'the cut not told at the sun draw'; Anchor = "draw.camera_slot, 1, camera.GetAddressOf());`n    anti_aliasing::NoteMainCamera(camera.Get());"
     Edit = 'draw.camera_slot, 1, camera.GetAddressOf()); if (tw_unified_mutant != 18) anti_aliasing::NoteMainCamera(camera.Get());' },
  @{ N = 19; Gate = 3; File = 'rt_core.hpp'; What = 'a told cut told again'; Anchor = 'camera_cut::untold_cut.store(!counts, std::memory_order_relaxed);'
     Edit = 'if (tw_unified_mutant != 19) camera_cut::untold_cut.store(!counts && tw_unified_mutant != 43, std::memory_order_relaxed);' },
  @{ N = 20; Gate = 3; File = 'rt_core.hpp'; What = 'the cut told in every frame'; Anchor = 'camera_cut::untold_cut.load(std::memory_order_relaxed) ? dlaa_bridge::RT_DI_RESET'
     Edit = '(camera_cut::untold_cut.load(std::memory_order_relaxed) || tw_unified_mutant == 20) ? dlaa_bridge::RT_DI_RESET' },
  @{ N = 43; Gate = 3; File = 'rt_core.hpp'; What = 'a refused trace takes the cut'; Anchor = "if (traced) {`n    if (tw_unified_mutant != 19)"
     Edit = "if (traced || tw_unified_mutant == 43) {`n    if (tw_unified_mutant != 19)" },
  @{ N = 21; Gate = 5; File = 'rt_core.hpp'; What = 'any answer taken for ReSTIR PT''s'; Anchor = "dlaa_bridge::RT_DI_OK_UNIFIED_PATHS) != 0u;"
     Edit = "dlaa_bridge::RT_DI_OK_UNIFIED_PATHS) != 0u || tw_unified_mutant == 21;" },
  @{ N = 55; Gate = 5; File = 'rt_core.hpp'; What = 'too little video memory not said'; Anchor = 'if (runtime.unified_no_room) return'
     Edit = 'if (runtime.unified_no_room && tw_unified_mutant != 55) return' },
  @{ N = 56; Gate = 5; File = 'rt_core.hpp'; What = 'the pause after a GPU reset not said'; Anchor = 'if (runtime.unified_paused) return'
     Edit = 'if (runtime.unified_paused && tw_unified_mutant != 56) return' },
  # Gate 28: lines Attila 64 has not.
  @{ N = 22; Gate = 28; File = 'graphics_page.hpp'; What = 'ReSTIR PT taken for leaving the paths'; Anchor = '== AO_PATHS && method < GI_FIRST_PATHS;'
     Edit = '== AO_PATHS && (tw_unified_mutant == 22 ? method != GI_PATHS : method < GI_FIRST_PATHS);' },
  @{ N = 23; Gate = 28; File = 'graphics_page.hpp'; What = 'another ambient occlusion method keeps ReSTIR PT'; Anchor = 'if (b.unified && method != AO_PATHS)'
     Edit = 'if (b.unified && method != AO_PATHS && tw_unified_mutant != 23)' },
  @{ N = 24; Gate = 6; File = 'graphics_page.hpp'; What = 'a tracer value past the paths'; Anchor = 'std::min<int>(method, GI_PATHS) - GI_GTVBGI'
     Edit = 'std::min<int>(method, tw_unified_mutant == 24 ? GI_UNIFIED : GI_PATHS) - GI_GTVBGI' },
  @{ N = 25; Gate = 6; File = 'graphics_page.hpp'; What = 'the place in every game'; Anchor = '(method == GI_PATHS && b.unified && '
     Edit = '(method == GI_PATHS && (b.unified || tw_unified_mutant == 25) && ' },
  @{ N = 26; Gate = 7; File = 'graphics_page.hpp'; What = 'the rows not taken over'; Anchor = 'return GiMethodOf(b) == GI_UNIFIED && rt_scene::UnifiedOn('
     Edit = 'return tw_unified_mutant != 26 && GiMethodOf(b) == GI_UNIFIED && rt_scene::UnifiedOn(' },
  @{ N = 27; Gate = 7; File = 'graphics_page.hpp'; What = 'the other paths'' Bounces in the mode'; Anchor = '"PathTracingBounces", .section = section, .shown = unless_restir_pt(path_gi),'
     Edit = '"PathTracingBounces", .section = section, .shown = [path_gi, restir_pt_on] { return path_gi() && (tw_unified_mutant == 27 || !restir_pt_on()); },' },
  @{ N = 65; Gate = 1; File = 'rt_scene.hpp'; What = 'the mode''s own Bounces not sent'; Anchor = '.path_bounces = restir_pt ? '
     Edit = '.path_bounces = (restir_pt && tw_unified_mutant != 65) ? ' },
  @{ N = 66; Gate = 5; File = 'rt_core.hpp'; What = 'the colours off the screen forgotten in ReSTIR PT without reflections'; Anchor = '(runtime.settings.sharc ? dlaa_bridge::RT_PATH_SHARC : 0u)'
     Edit = '((runtime.settings.sharc && (tw_unified_mutant != 66 || runtime.settings.reflections || !runtime.unified_runs)) ? dlaa_bridge::RT_PATH_SHARC : 0u)' },
  @{ N = 30; Gate = 26; File = 'graphics_page.hpp'; What = 'Steady Bounce Light without its own greying'; Anchor = 'return feature_settings::Upscaling(*b.aa) && not_unified();'
     Edit = 'return (feature_settings::Upscaling(*b.aa) || tw_unified_mutant == 30) && not_unified();' },
  @{ N = 31; Gate = 7; File = 'rt_scene.hpp'; What = 'reordering greyed by Short Ray Light Fix'; Anchor = 'return PathsTraced(*sliders) && feature_settings::Upscaling(*aa);'
     Edit = 'return PathsTraced(*sliders) && feature_settings::Upscaling(*aa) && (tw_unified_mutant != 31 || sliders->path_short_range == 0.f) && (tw_unified_mutant != 98 || sliders->unified == 0.f || sliders->sharc != 0.f);' },
  # 98's edit is mutant 31's line.
  @{ N = 98; Gate = 7; File = 'rt_scene.hpp'; What = 'reordering greyed in the mode without SHaRC'; Anchor = '(tw_unified_mutant != 98 || sliders->unified == 0.f || sliders->sharc != 0.f)'
     Edit = '(tw_unified_mutant != 98 || sliders->unified == 0.f || sliders->sharc != 0.f)' },
  @{ N = 32; Gate = 5; File = 'rt_core.hpp'; What = 'the late line in every frame'; Anchor = 'if (!runtime.unified_late_logged && GetTickCount64()'
     Edit = 'if ((!runtime.unified_late_logged || tw_unified_mutant == 32) && GetTickCount64()' },
  # 28's edit is mutant 4's line.
  @{ N = 28; Gate = 8; File = 'rt_core.hpp'; What = 'the learned light in a frame without Ray Reconstruction'; Anchor = 'const bool sky_given = UnifiedAsked();'
     Edit = 'const bool sky_given = UnifiedAsked();' },
  @{ N = 29; Gate = 8; File = 'rt_core.hpp'; What = 'the mode''s frames counted as learned'; Anchor = 'if (sky_given && runtime.path_frames > 1) {'
     Edit = 'if (sky_given && runtime.path_frames > 1 && tw_unified_mutant != 29) {' },
  @{ N = 33; Gate = 9; File = 'graphics_page.hpp'; What = 'the RT/PT button at Basic'; Anchor = 'renodx::utils::settings::UpdateSettings(changes);'
     Edit = 'auto values = changes; if (tw_unified_mutant == 33) { for (auto& [key, value] : values) { if (key == "RayTracedReuseBalanced") value = 1.f; } } renodx::utils::settings::UpdateSettings(values);' },
  @{ N = 34; Gate = 9; File = 'rt_core.hpp'; What = 'Ray Traced asked as Basic'; Anchor = '((runtime.settings.reuse_balanced == 2) ? dlaa_bridge::RT_PATH_REUSE_BALANCED_RAYTRACED'
     Edit = '(((runtime.settings.reuse_balanced == 2 && tw_unified_mutant != 34) || tw_unified_mutant == 282) ? dlaa_bridge::RT_PATH_REUSE_BALANCED_RAYTRACED' },
  @{ N = 35; Gate = 10; File = 'rt_core.hpp'; What = 'real water asked at the game''s mirror'; Anchor = '(runtime.settings.river_real_water ? dlaa_bridge::RT_SCENE_RIVER_REAL_WATER'
     Edit = '((runtime.settings.river_real_water || tw_unified_mutant == 35) ? dlaa_bridge::RT_SCENE_RIVER_REAL_WATER' },
  @{ N = 272; Gate = 10; File = 'rt_core.hpp'; What = 'NRD Exact Light''s bit sent while it is off'; Anchor = '(runtime.settings.nrd_exact ? dlaa_bridge::RT_SCENE_NRD_EXACT'
     Edit = '((runtime.settings.nrd_exact || tw_unified_mutant == 272) ? dlaa_bridge::RT_SCENE_NRD_EXACT' },
  @{ N = 273; Gate = 15; File = 'graphics_page.hpp'; What = 'NRD Exact Light''s row in every game'; Anchor = 'if (b.nrd_exact) {'
     Edit = 'if (b.nrd_exact || tw_unified_mutant == 273) {' },
  @{ N = 36; Gate = 10; File = 'graphics_page.hpp'; What = 'the river row with a helper that does not read it'; Anchor = 'if (b.river_mirror) {'
     Edit = 'if (b.river_mirror || tw_unified_mutant == 36) {' },
  @{ N = 37; Gate = 10; File = 'rt_scene.hpp'; What = 'the river row without effect'; Anchor = '.river_real_water = sliders.river_mirror != 0.f,'
     Edit = '.river_real_water = sliders.river_mirror != 0.f && tw_unified_mutant != 37,' },
  @{ N = 38; Gate = 10; File = 'rt_core.hpp'; What = 'a neighbour''s bit raised with the river''s'; Anchor = 'tw_unified_mutant == 35) ? dlaa_bridge::RT_SCENE_RIVER_REAL_WATER'
     Edit = 'tw_unified_mutant == 35) ? (tw_unified_mutant == 38 ? 4096u : 0u) | dlaa_bridge::RT_SCENE_RIVER_REAL_WATER' },
  @{ N = 39; Gate = 10; File = 'graphics_page.hpp'; What = 'the river row''s names swapped'; Anchor = '.labels = {"Game''s (15%%)", "Real Water (2%%)"},'
     Edit = '.labels = (tw_unified_mutant == 39 ? std::vector<std::string>{"Real Water (2%%)", "Game''s (15%%)"} : std::vector<std::string>{"Game''s (15%%)", "Real Water (2%%)"}),' },
  @{ N = 40; Gate = 10; File = 'graphics_page.hpp'; What = 'the river row at another slider'; Anchor = '.binding = &b.rt->river_mirror,'
     Edit = '.binding = (tw_unified_mutant == 40 ? &b.rt->sharc : &b.rt->river_mirror),' },
  @{ N = 41; Gate = 11; File = 'rt_scene.hpp'; What = 'NVIDIA Reach clickable at Half Resolution'; Anchor = '&& sliders->ambient_quarter != 2.f && '
     Edit = '&& (sliders->ambient_quarter != 2.f || tw_unified_mutant == 41) && ' },
  @{ N = 42; Gate = 11; File = 'rt_scene.hpp'; What = 'NVIDIA Reach clickable with Faster AO'; Anchor = 'sliders->faster_ao == 0.f'
     Edit = '(sliders->faster_ao == 0.f || tw_unified_mutant == 42)' },
  @{ N = 53; Gate = 12; File = 'rt_core.hpp'; What = 'the samples shared under Ray Reconstruction'; Anchor = '(shares ? dlaa_bridge::RT_PATH_REUSE : 0u)'
     Edit = '((shares || tw_unified_mutant == 53) ? dlaa_bridge::RT_PATH_REUSE : 0u)' },
  @{ N = 44; Gate = 12; File = 'rt_core.hpp'; What = 'nothing shared without Ray Reconstruction'
     Anchor = 'return !reconstructed || unified || (settings.reflections && settings.reflection_reuse);'
     Edit = 'return tw_unified_mutant == 285 || (!reconstructed && tw_unified_mutant != 44) || (unified && tw_unified_mutant != 45) || ((settings.reflections || tw_unified_mutant == 49) && settings.reflection_reuse && tw_unified_mutant != 48);' },
  # 45, 48, 49: their edit is mutant 44's line.
  @{ N = 45; Gate = 12; File = 'rt_core.hpp'; What = 'ReSTIR PT without its reuse'; Anchor = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {'
     Edit = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {' },
  @{ N = 48; Gate = 12; File = 'rt_core.hpp'; What = 'the reflections without them'; Anchor = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {'
     Edit = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {' },
  @{ N = 49; Gate = 12; File = 'rt_core.hpp'; What = 'shared for reflections that are off'; Anchor = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {'
     Edit = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {' },
  @{ N = 51; Gate = 12; File = 'rt_core.hpp'; What = 'a set''s first frame shares'; Anchor = 'SharesSamples(runtime.settings, ReconstructionExpected(runtime.settings),'
     Edit = 'SharesSamples(runtime.settings, (tw_unified_mutant == 51 ? dlaa_bridge::bridge.reconstructing : ReconstructionExpected(runtime.settings)),' },
  @{ N = 52; Gate = 9; File = 'rt_scene.hpp'; What = 'the sharing''s rows clickable under Ray Reconstruction'; Anchor = 'SharesSamples(asked, asked.ray_reconstruction && !dlaa_bridge::bridge.rr_refused, asked.unified)'
     Edit = 'SharesSamples(asked, asked.ray_reconstruction && !dlaa_bridge::bridge.rr_refused && tw_unified_mutant != 52, asked.unified)' },
  @{ N = 54; Gate = 12; File = 'dlaa_bridge.hpp'; What = 'a missed evaluation leaves its answer standing'; Anchor = 'bridge.reconstruction_answered = evaluated;'
     Edit = 'bridge.reconstruction_answered = (tw_unified_mutant == 54 && bridge.reconstruction_answered) || evaluated;' },
  @{ N = 70; Gate = 12; File = 'rt_core.hpp'; What = 'a set''s first frame under Ray Reconstruction makes a denoiser for the sun'; Anchor = '((reconstructed && !dlaa_bridge::bridge.reconstructing) ? 0.f : runtime.settings.sun_softness)'
     Edit = '((reconstructed && !dlaa_bridge::bridge.reconstructing && tw_unified_mutant != 70) ? 0.f : runtime.settings.sun_softness)' },
  # Gates 13, 14 and 16: Attila 64's program alone; 15: the other games'.
  @{ N = 113; Gate = 13; File = 'rt_scene.hpp'; What = 'the cache''s row at the other games'' default'; Anchor = '.default_value = SHARC_DEFAULT,'
     Edit = '.default_value = (tw_unified_mutant == 113 ? 0.f : SHARC_DEFAULT),' },
  @{ N = 57; Gate = 13; File = 'rt_scene.hpp'; What = 'the ambient rays'' row at the other games'' default'; Anchor = '.default_value = AMBIENT_RAYS_DEFAULT,'
     Edit = '.default_value = (tw_unified_mutant == 57 ? 2.f : AMBIENT_RAYS_DEFAULT),' },
  @{ N = 58; Gate = 13; File = 'rt_scene.hpp'; What = 'the slider starts with the cache off'; Anchor = 'float sharc = SHARC_DEFAULT;'
     Edit = 'float sharc = (tw_unified_mutant == 58 ? 0.f : SHARC_DEFAULT);' },
  @{ N = 353; Gate = 13; File = 'rt_scene.hpp'; What = 'the records of Radiance Cache Updates kept under RTXPT''s form'; Anchor = '.sharc_records = (sharc_form == 0) ?'
     Edit = '.sharc_records = (sharc_form == 0 || (tw_unified_mutant == 353 && sharc_form == 2)) ?' },
  @{ N = 345; Gate = 13; File = 'rt_scene.hpp'; What = 'RTXPT''s form at depth 2'; Anchor = 'std::array{sliders.sharc_depth != 0.f, false, true}[sharc_form]'
     Edit = 'std::array{sliders.sharc_depth != 0.f, false, tw_unified_mutant != 345}[sharc_form]' },
  @{ N = 346; Gate = 13; File = 'rt_core.hpp'; What = 'the form not sent with the bounce'; Anchor = '(runtime.settings.sharc ? (runtime.settings.sharc_form <<'
     Edit = '((runtime.settings.sharc && tw_unified_mutant != 346) ? (runtime.settings.sharc_form <<' },
  @{ N = 59; Gate = 15; File = 'rt_scene.hpp'; What = 'half resolution in the other games too'; Anchor = '.default_value = AMBIENT_RATE_DEFAULT,'
     Edit = '.default_value = (tw_unified_mutant == 59 ? 2.f : AMBIENT_RATE_DEFAULT),' },
  @{ N = 60; Gate = 14; File = 'addon.cpp'; What = 'the cache''s detail forgotten'; Anchor = 'if (at_old(key, old_value)) {'
     Edit = 'if (at_old(key, old_value) && !(tw_unified_mutant == 60 && std::string_view(key) == "RayTracedSharcDetail")) {' },
  @{ N = 61; Gate = 14; File = 'addon.cpp'; What = 'one half of the ambient pair enough'; Anchor = 'if (old_rays && old_size) {'
     Edit = 'if (tw_unified_mutant == 61 ? (old_rays || old_size) : (old_rays && old_size)) {' },
  @{ N = 62; Gate = 14; File = 'addon.cpp'; What = 'a missing half not written down'; Anchor = '} else if (old_size) {'
     Edit = '} else if (old_size && tw_unified_mutant != 62) {' },
  @{ N = 63; Gate = 14; File = 'addon.cpp'; What = 'this block''s number below its neighbour''s'; Anchor = 'saved) || saved < 13) {'
     Edit = 'saved) || saved < (tw_unified_mutant == 63 ? 10 : 13)) {' },
  @{ N = 64; Gate = 14; File = 'addon.cpp'; What = 'a saved 4 of Light Bounce Rays left'; Anchor = 'std::pair{"RayTracedLightBounceRays", 4.f}'
     Edit = 'std::pair{"RayTracedLightBounceRays", (tw_unified_mutant == 64 ? -1.f : 4.f)}' },
  # 65 and 66: another branch's.
  @{ N = 67; Gate = 13; File = 'rt_scene.hpp'; What = 'a first start without the torches on what a path meets'; Anchor = 'float path_torch_light = PATH_TORCH_LIGHT_DEFAULT;'
     Edit = 'float path_torch_light = (tw_unified_mutant == 67 ? 0.f : PATH_TORCH_LIGHT_DEFAULT);' },
  @{ N = 68; Gate = 13; File = 'rt_core.hpp'; What = 'the torches'' row not sent with the bounce'; Anchor = '((runtime.settings.path_torch_light || internal::TorchReal()) ?'
     Edit = '(((runtime.settings.path_torch_light && tw_unified_mutant != 68) || internal::TorchReal()) ?' },
  @{ N = 69; Gate = 14; File = 'addon.cpp'; What = 'the torches'' old Off left'; Anchor = '"RayTracedPathTorchLight", saved) && saved != 0.f;'
     Edit = '"RayTracedPathTorchLight", saved) && (saved != 0.f || tw_unified_mutant == 69);' },
  @{ N = 81; Gate = 1; File = 'rt_scene.hpp'; What = 'whole reflections ask ReSTIR GI''s samples'; Anchor = '.reflection_reuse = !internal::WholeReflections() && '
     Edit = '.reflection_reuse = (!internal::WholeReflections() || tw_unified_mutant == 81 || tw_unified_mutant == 84) && ' },
  @{ N = 83; Gate = 1; File = 'rt_scene.hpp'; What = 'Far Water From Waves without whole reflections'; Anchor = 'const bool far_water = internal::WholeReflections() && '
     Edit = 'const bool far_water = (internal::WholeReflections() || tw_unified_mutant == 83) && (!unified || tw_unified_mutant != 344) && ' },
  # 344's edit is mutant 83's line, as 84's is 81's.
  @{ N = 344; Gate = 1; File = 'rt_scene.hpp'; What = 'Far Water rests with ReSTIR PT'; Anchor = '.flat_water = far_water && '; Edit = '.flat_water = far_water && ' },
  # 84's edit is mutant 81's line.
  @{ N = 84; Gate = 9; File = 'rt_scene.hpp'; What = 'the bounce shares its samples for whole reflections'; Anchor = '.far_water = far_water,'; Edit = '.far_water = far_water,' },
  @{ N = 90; Gate = 11; File = 'graphics_page.hpp'; What = 'Faster AO there at Half Resolution'; Anchor = 'b.rt->ambient_quarter != 2.f && '
     Edit = '(b.rt->ambient_quarter != 2.f || tw_unified_mutant == 90) && ' },
  @{ N = 91; Gate = 7; File = 'graphics_page.hpp'; What = 'the torches'' look hidden in the mode without ray-traced shadows'
     Anchor = 'return (rays() && b.rt->local_lights != 0.f) || unified_on();'
     Edit = 'return (rays() && b.rt->local_lights != 0.f) || (unified_on() && tw_unified_mutant != 91);' },
  @{ N = 92; Gate = 7; File = 'graphics_page.hpp'; What = 'their glow hidden there'; Anchor = 'return rays() || unified_on();'
     Edit = 'return rays() || (unified_on() && tw_unified_mutant != 92);' },
  @{ N = 94; Gate = 7; File = 'graphics_page.hpp'; What = 'the torches in the paths clickable at Real'
     Anchor = 'return not_unified() && !rt_scene::internal::torch_real_wanted.load(std::memory_order_relaxed);'
     Edit = 'return not_unified() && (tw_unified_mutant == 94 || !rt_scene::internal::torch_real_wanted.load(std::memory_order_relaxed));' },
  @{ N = 97; Gate = 7; File = 'graphics_page.hpp'; What = 'the torches'' size greyed in the mode without ray-traced shadows'
     Anchor = '[torches_work, torch_di_on, torch_size_read] { return torches_work() && (torch_di_on() || torch_size_read()); }'
     Edit = '[b, torches_work, torch_di_on, torch_size_read] { return torches_work() && (torch_di_on() || torch_size_read()) && (tw_unified_mutant != 97 || b.rt->sun_shadows != 0.f); }'; AttilaOnly = $true },
  @{ N = 310; Gate = 7; File = 'graphics_page.hpp'; What = 'their size greyed though the paths meet them'; Anchor = 'return (settings.path_tracing && settings.path_torch_light) || rt'
     Edit = 'return (settings.path_tracing && settings.path_torch_light && tw_unified_mutant != 310) || rt'; AttilaOnly = $true },
  @{ N = 311; Gate = 7; File = 'graphics_page.hpp'; What = 'or the fog takes them'; Anchor = '|| rt_scene::internal::MarchesTorches(settings);'
     Edit = '|| (rt_scene::internal::MarchesTorches(settings) && tw_unified_mutant != 311);'; AttilaOnly = $true },
  @{ N = 319; Gate = 7; File = 'graphics_page.hpp'; What = 'their size clickable at a Light Bounce of 0 %, where no path meets them'; Anchor = "[settings_now] {`n      const rt_scene::Settings settings = settings_now();"
     Edit = "[b, settings_now] {`n      const rt_scene::Settings settings = (tw_unified_mutant == 319 ? rt_scene::SettingsOf(*b.rt, *b.aa, 1.f) : settings_now());"; AttilaOnly = $true },
  @{ N = 314; Gate = 7; File = 'graphics_page.hpp'; What = 'the older torch shadows'' lines in More Options alone'
     Anchor = "[b, rays, torches_work, unified_on] {`n                        return rays() && b.rt->local_lights != 0.f &&"
     Edit = "[b, rays, more_lights, torches_work, unified_on] {`n                        return (tw_unified_mutant == 314 ? more_lights() : (rays() && b.rt->local_lights != 0.f)) &&"; AttilaOnly = $true },
  @{ N = 316; Gate = 7; File = 'rt_scene.hpp'; What = 'more rays said for the torches'' own shadows'; Anchor = '"The sun''s shadows take the extra rays with Ray Reconstruction or at Softness 0."'
     Edit = '(tw_unified_mutant == 316 ? "The torches'' and fires'' shadows take the extra rays, the sun''s too." : "The sun''s shadows take the extra rays with Ray Reconstruction or at Softness 0.")'; AttilaOnly = $true },
  @{ N = 317; Gate = 7; File = 'rt_scene.hpp'; What = 'Smoke Light said to rest with real torches'; Anchor = '"Ultra needs up to 1.2 GB of video memory at 4K."'
     Edit = '"Ultra needs up to 1.2 GB of video memory at 4K." + std::string(tw_unified_mutant == 317 ? "\nRests while Torch Light is at Real." : "")'; AttilaOnly = $true },
  @{ N = 96; Gate = 17; File = 'light_bounce.hpp'; What = 'noise that stands still under Ray Reconstruction'
     Anchor = '(dlaa_bridge::bridge.reconstructing ? -static_cast<float>(1u'; Edit = '((dlaa_bridge::bridge.reconstructing && tw_unified_mutant != 96) ? -static_cast<float>(1u' },
  @{ N = 100; Gate = 18; File = 'rt_core.hpp'; What = 'AMD''s denoiser not asked for'; Anchor = '(runtime.settings.ray_regeneration ? dlaa_bridge::RT_SCENE_RAY_REGENERATION : 0u)'
     Edit = '((runtime.settings.ray_regeneration && tw_unified_mutant != 100) || tw_unified_mutant == 101 ? dlaa_bridge::RT_SCENE_RAY_REGENERATION : 0u)' },
  # 101's edit is mutant 100's line.
  @{ N = 101; Gate = 18; File = 'rt_core.hpp'; What = 'AMD''s denoiser asked for at NRD'; Anchor = '.lobe_guide = runtime.settings.ray_regeneration &&'
     Edit = '.lobe_guide = runtime.settings.ray_regeneration && tw_unified_mutant != 102 &&' },
  @{ N = 102; Gate = 18; File = 'dlaa_bridge.hpp'; What = 'the guides'' roughness not said without the reflections'; Anchor = 'if (request.lobe_guide) {'
     Edit = 'if (request.lobe_guide) {' },
  @{ N = 103; Gate = 18; File = 'rt_core.hpp'; What = 'the row''s frame left out of the present'; Anchor = '  ray_regeneration::Update();'
     Edit = '  if (tw_unified_mutant != 103) ray_regeneration::Update();' },
  # 104 is also T17's way to the words before the cure.
  @{ N = 104; Gate = 19; File = 'rt_scene.hpp'; What = 'the torches only with Ray-Traced Shadows'; Anchor = '(PATH_TORCHES_ALONE && settings.path_tracing && settings.path_torch_light)'
     Edit = '(tw_unified_mutant != 104 && PATH_TORCHES_ALONE && settings.path_tracing && settings.path_torch_light)' },
  @{ N = 292; Gate = 19; File = 'rt_scene.hpp'; What = 'a saved range row still cuts the torches'; Anchor = '      .light_range = 0.f,'
     Edit = '      .light_range = (tw_unified_mutant == 292 ? sliders.light_range : 0.f),'; AttilaOnly = $true },
  @{ N = 293; Gate = 19; File = 'rt_scene.hpp'; What = 'a saved Steady Torch Shadows still sent'; Anchor = "#if !defined(RT_LIGHT_LIST)`n      .light_importance"
     Edit = "#if defined(RT_LIGHT_LIST)`n      .light_steady = tw_unified_mutant == 293 && sliders.light_steady != 0.f,`n#endif`n#if !defined(RT_LIGHT_LIST)`n      .light_importance"; AttilaOnly = $true },
  @{ N = 294; Gate = 19; File = 'rt_scene.hpp'; What = 'Off keeps the mod''s own torch shadows'; Anchor = '.torches_on_surfaces = sliders.torch_di != 0.f ||'
     Edit = '.torches_on_surfaces = tw_unified_mutant == 294 || sliders.torch_di != 0.f ||'; AttilaOnly = $true },
  @{ N = 295; Gate = 19; File = 'rt_scene.hpp'; What = 'Off takes the torches from fog and smoke too'; Anchor = '.local_lights = (sliders.local_lights != 0.f && sliders.sun_shadows != 0.f && dlaa) || unified,'
     Edit = '.local_lights = (sliders.local_lights != 0.f && sliders.sun_shadows != 0.f && dlaa && (sliders.torch_di != 0.f || tw_unified_mutant != 295)) || unified,'; AttilaOnly = $true },
  @{ N = 337; Gate = 7; File = 'rt_core.hpp'; What = 'the older torch shadows said to stand in while Ray Reconstruction runs'; Anchor = '!internal::ReconstructionExpected(runtime.settings) && internal::PairRefused();'
     Edit = '(!internal::ReconstructionExpected(runtime.settings) || tw_unified_mutant == 337) && internal::PairRefused();'; AttilaOnly = $true },
  @{ N = 261; Gate = 19; File = 'rt_core.hpp'; What = 'the whole list said to be the smoke''s alone'; Anchor = '.lights_for_smoke = !whole_list,'
     Edit = '.lights_for_smoke = !whole_list || tw_unified_mutant == 261 || (tw_unified_mutant == 130 && runtime.settings.bounce_pt),'; AttilaOnly = $true },
  @{ N = 315; Gate = 19; File = 'rt_core.hpp'; What = 'the whole list with Ray Reconstruction alone'; Anchor = 'bool whole_list = ListedWhole(runtime.settings);'
     Edit = 'bool whole_list = ListedWhole(runtime.settings) && (tw_unified_mutant != 315 || dlaa_bridge::bridge.reconstructing);'; AttilaOnly = $true },
  @{ N = 105; Gate = 19; File = 'rt_core.hpp'; What = 'the torches read, their list thrown away'; Anchor = '(settings.local_lights ? settings.all_lights : settings.lights_collected);'
     Edit = '(settings.local_lights ? settings.all_lights : (settings.lights_collected && tw_unified_mutant != 105));' },
  @{ N = 106; Gate = 14; File = 'addon.cpp'; What = 'a saved Specular Occlusion left'; Anchor = '{"RayTracedSpecularOcclusion", "PathTracedReflectionOcclusion"}, "ReflectionOcclusionRevision");'
     Edit = '{(tw_unified_mutant == 106 ? "None" : "RayTracedSpecularOcclusion"), (tw_unified_mutant == 306 ? "None" : "PathTracedReflectionOcclusion")}, "ReflectionOcclusionRevision");' },
  # 306's edit is mutant 106's line.
  @{ N = 306; Gate = 14; File = 'addon.cpp'; What = 'a saved Path-Traced Reflection Occlusion left'; Anchor = '(tw_unified_mutant == 306 ? '; Edit = '(tw_unified_mutant == 306 ? ' },
  @{ N = 107; Gate = 21; File = 'rt_core.hpp'; What = 'the ground''s normals kept on water that was not traced'; Anchor = 'bridge.normals_bent && runtime.water_traced;'
     Edit = 'bridge.normals_bent && (runtime.water_traced || tw_unified_mutant == 107);' },
  @{ N = 108; Gate = 21; File = 'rt_core.hpp'; What = 'whole behind guides without their lobe and marks'; Anchor = 'environment_side != 0 && runtime.settings.reflection_squared_lobe && internal::host.guides_written();'
     Edit = 'environment_side != 0 && (runtime.settings.reflection_squared_lobe || tw_unified_mutant == 108) && internal::host.guides_written();' },
  @{ N = 109; Gate = 21; File = 'rt_core.hpp'; What = 'the marks kept after a frame without a cube'; Anchor = 'internal::whole_ready.store(environment_side != 0, std::memory_order_relaxed);'
     Edit = 'internal::whole_ready.store(environment_side != 0 || tw_unified_mutant == 109, std::memory_order_relaxed);' },
  @{ N = 110; Gate = 21; File = 'rt_core.hpp'; What = 'the helper''s refusal not read'; Anchor = '(bridge.shared->rt_nrd_off & dlaa_bridge::RT_NRD_OFF_REFLECT_WHOLE) != 0'
     Edit = '(bridge.shared->rt_nrd_off & dlaa_bridge::RT_NRD_OFF_REFLECT_WHOLE) != 0 && tw_unified_mutant != 110' },
  @{ N = 111; Gate = 21; File = 'rt_core.hpp'; What = 'the refusal said in every frame'; Anchor = 'if (missing != std::exchange(runtime.whole_missing, missing) && !missing.empty()) {'
     Edit = 'if ((missing != std::exchange(runtime.whole_missing, missing) || tw_unified_mutant == 111) && !missing.empty()) {' },
  # Gates 22 and 23: Attila 64's program alone.
  @{ N = 124; Gate = 22; File = 'rt_core.hpp'; What = 'the range without the map''s scale'; Anchor = '.range = runtime.settings.light_bounce_range * RangeScale(),'
     Edit = '.range = runtime.settings.light_bounce_range * (tw_unified_mutant == 124 ? 1.f : RangeScale()),' },
  @{ N = 125; Gate = 22; File = 'rt_scene.hpp'; What = 'the range a step off'; Anchor = 'LIGHT_RANGE_METRES[std::clamp(static_cast<int>(sliders.unified_range), 0, 3)]'
     Edit = 'LIGHT_RANGE_METRES[std::clamp(static_cast<int>(sliders.unified_range) + (tw_unified_mutant == 125 ? 1 : 0), 0, 3)]' },
  @{ N = 99; Gate = 23; File = 'graphics_page.hpp'; What = 'the Range row in ReSTIR PT alone'; Anchor = 'return unified_on() || gi_traced(); };'
     Edit = 'return unified_on() || (gi_traced() && tw_unified_mutant != 99); };' },
  # Gates 24 and 25: Attila 64's program alone. 80, 116, 117: the sky's rule; 114, 115, 85 to 87: who reads it (WIRING).
  @{ N = 80; Gate = 24; File = 'rt_core.hpp'; What = 'the 150 frames left in but for ReSTIR PT'; Anchor = 'const bool sky_given = runtime.settings.path_ambient;'
     Edit = 'const bool sky_given = (tw_unified_mutant == 80 ? UnifiedAsked() : runtime.settings.path_ambient);' },
  @{ N = 114; Gate = 24; File = 'rt_scene.hpp'; What = 'Rays keeps the game''s flat ambient'; Anchor = 'return PathsTraced(sliders);'
     Edit = 'return tw_unified_mutant == 114 ? sliders.light_bounce == 2.f : PathsTraced(sliders);' },
  @{ N = 115; Gate = 24; File = 'rt_scene.hpp'; What = 'the sky without the game''s cube'; Anchor = '.path_kept_cube = true,'
     Edit = '.path_kept_cube = (tw_unified_mutant != 115),' },
  @{ N = 116; Gate = 24; File = 'rt_core.hpp'; What = 'the game''s ambient kept beside the sky'; Anchor = 'runtime.paths_replace = runtime.path_ambient_on && !hold;'
     Edit = 'runtime.paths_replace = runtime.path_ambient_on && (!hold || tw_unified_mutant == 117) && tw_unified_mutant != 116;' },
  # 117's edit is mutant 116's line.
  @{ N = 117; Gate = 24; File = 'rt_core.hpp'; What = 'the game''s ambient out before the sky is on screen'; Anchor = '(!hold || tw_unified_mutant == 117)'
     Edit = '(!hold || tw_unified_mutant == 117)' },
  @{ N = 85; Gate = 24; File = 'rt_scene.hpp'; What = 'the player''s ambient occlusion on top of the sky'; Anchor = '.ambient_occlusion = sliders.ambient_occlusion != 0.f && dlaa && !path_ambient,'
     Edit = '.ambient_occlusion = sliders.ambient_occlusion != 0.f && dlaa && (!path_ambient || tw_unified_mutant == 85),' },
  @{ N = 86; Gate = 25; File = 'graphics_page.hpp'; What = 'the slider clickable while nothing reads it'; Anchor = 'return AoMethodOf(b) != AO_PATHS; };'
     Edit = 'return AoMethodOf(b) != AO_PATHS || tw_unified_mutant == 86; };' },
  @{ N = 87; Gate = 25; File = 'graphics_page.hpp'; What = 'the slider greyed where no ray runs'; Anchor = 'if (brings_sky && feature_settings::Upscaling(*b.aa) && !screen_space_shadows::AmbientNotAsExpected()) return AO_PATHS;'
     Edit = 'if (brings_sky && (feature_settings::Upscaling(*b.aa) || tw_unified_mutant == 87) && (!screen_space_shadows::AmbientNotAsExpected() || tw_unified_mutant == 88)) return AO_PATHS;' },
  # 88's edit is mutant 87's line.
  @{ N = 88; Gate = 25; File = 'graphics_page.hpp'; What = 'the slider greyed where the game''s ambient stays'; Anchor = '(!screen_space_shadows::AmbientNotAsExpected() || tw_unified_mutant == 88)'
     Edit = '(!screen_space_shadows::AmbientNotAsExpected() || tw_unified_mutant == 88)' },
  @{ N = 89; Gate = 25; File = 'addon.cpp strength'; What = 'a saved Strength on the traced light'; Anchor = 'bounce_sliders.strength = 1.f;'
     Edit = 'bounce_sliders.strength = (tw_unified_mutant == 89 ? bounce_sliders.strength : 1.f);' },
  # Gate 27: 118 to 121 say something in Attila 64's program alone (AttilaOnly).
  @{ N = 118; Gate = 27; AttilaOnly = $true; File = 'rt_core.hpp'; What = 'the one ray''s samples shared for NRD'; Anchor = 'const bool shares = !runtime.settings.path_one_ray'
     Edit = 'const bool shares = (!runtime.settings.path_one_ray || tw_unified_mutant == 118)' },
  @{ N = 119; Gate = 27; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'a saved ReSTIR PT starts under Rays'; Anchor = 'const bool unified = sliders.light_bounce == 2.f &&'
     Edit = 'const bool unified = (sliders.light_bounce == 2.f || tw_unified_mutant == 119) &&' },
  @{ N = 120; Gate = 27; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'Path Tracing''s Bounces sent for the one ray'; Anchor = '(one_ray ? 0u : '
     Edit = '((one_ray && tw_unified_mutant != 120) ? 0u : ' },
  @{ N = 121; Gate = 27; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'no lamp at the one ray''s hit'; Anchor = '.path_torch_light = sliders.path_torch_light != 0.f || one_ray || unified,'
     Edit = '.path_torch_light = sliders.path_torch_light != 0.f || (one_ray && tw_unified_mutant != 121) || (unified && tw_unified_mutant != 216),' },
  # 216's edit is mutant 121's line.
  @{ N = 216; Gate = 1; File = 'rt_scene.hpp'; What = 'a saved Off of the paths'' torch light left as set'; Anchor = '(unified && tw_unified_mutant != 216)'
     Edit = '(unified && tw_unified_mutant != 216)' },
  @{ N = 165; Gate = 27; AttilaOnly = $true; File = 'rt_core.hpp'; What = 'Path Tracing at 0 Bounces taken for the one ray'; Anchor = '(runtime.settings.path_one_ray ? dlaa_bridge::RT_RESTIR_ONE_RAY : 0u)'
     Edit = '((tw_unified_mutant == 165 ? runtime.settings.path_bounces == 0 : runtime.settings.path_one_ray) ? dlaa_bridge::RT_RESTIR_ONE_RAY : 0u)' },
  @{ N = 122; Gate = 6; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'an ambient occlusion method ends the saved ReSTIR PT'; Anchor = "  Values values;`n#else"
     Edit = "  Values values;`n  if (tw_unified_mutant == 122 && b.unified && method != AO_PATHS) values.emplace_back(`"PathTracedUnified`", 0.f);`n#else" },
  @{ N = 126; Gate = 14; File = 'addon.cpp'; What = 'the torches'' old Game''s Look left'; Anchor = '"RayTracedTorchLight", saved) && saved != 1.f;'
     Edit = '"RayTracedTorchLight", saved) && (saved != 1.f || tw_unified_mutant == 126);' },
  @{ N = 162; Gate = 0; File = 'rt_core.hpp'; What = 'Torch Light Quality left out'; Anchor = '(runtime.settings.torch_quality <<'
     Edit = '((tw_unified_mutant == 162 ? 0u : runtime.settings.torch_quality) <<' },
  @{ N = 160; Gate = 21; File = 'rt_core.hpp'; What = 'the reflections'' bounces ended at 2 as before'; Anchor = '(runtime.settings.unified || runtime.settings.bounce_pt_full) ? 2u : 4u) : 0u,'
     Edit = '(((runtime.settings.unified || runtime.settings.bounce_pt_full) && tw_unified_mutant != 161) || tw_unified_mutant == 160) ? 2u : 4u) : 0u,' },
  # 161's edit is mutant 160's line.
  @{ N = 161; Gate = 21; File = 'rt_core.hpp'; What = 'ReSTIR PT''s third bounce in the reflections too'; Anchor = 'const dlaa_bridge::ReflectRequest request = {'
     Edit = 'const dlaa_bridge::ReflectRequest request = {' },
  # The torches with NRD (R-2412).
  @{ N = 71; Gate = 29; File = 'torch_pair.hpp'; What = 'a held frame shows the torches twice'; Anchor = 'return bounce.tried ? TorchLight::GAME : TorchLight::OWN;'
     Edit = 'return (bounce.tried && tw_unified_mutant != 71) ? TorchLight::GAME : TorchLight::OWN;' },
  @{ N = 72; Gate = 29; File = 'rt_core.hpp'; What = 'a kept bounce with the torches where the game lights them'; Anchor = '|| !torches_once || runtime.bounce_size'
     Edit = '|| (!torches_once && tw_unified_mutant != 72) || runtime.bounce_size' },
  @{ N = 73; Gate = 29; File = 'rt_core.hpp'; What = 'the torches sent before a bounce at half size'; Anchor = '!= runtime.frame && scale == 1'
     Edit = '!= runtime.frame && (scale == 1 || tw_unified_mutant == 73)' },
  @{ N = 74; Gate = 29; File = 'torch_pair.hpp'; What = 'a missed bounce shows a shine nobody wrote'; Anchor = '(bounce.sent ? bounce.answered : !bounce.tried)'
     Edit = '(bounce.sent ? (bounce.answered || tw_unified_mutant == 74) : !bounce.tried)' },
  @{ N = 75; Gate = 1; File = 'rt_scene.hpp'; What = 'one gate left on Ray Reconstruction'; Anchor = 'path_ambient && HelperDenoises(sliders, ray_reconstruction);'
     Edit = 'path_ambient && (tw_unified_mutant == 75 ? ray_reconstruction : HelperDenoises(sliders, ray_reconstruction));' },
  @{ N = 76; Gate = 29; File = 'rt_core.hpp'; What = 'the Strength not sent'; Anchor = '.strength = draw.strength,'
     Edit = '.strength = (tw_unified_mutant == 76 ? 1.f : draw.strength),' },
  @{ N = 77; Gate = 29; File = 'rt_core.hpp'; What = 'the trace without NRD''s flag'; Anchor = '(di_nrd ? dlaa_bridge::RT_DI_NRD : 0u)'
     Edit = '((di_nrd && tw_unified_mutant != 77) ? dlaa_bridge::RT_DI_NRD : 0u)' },
  @{ N = 78; Gate = 29; File = 'rt_core.hpp'; What = 'a missed trace leaves the frame without a sky'; Anchor = 'if (!torches_once && replacing) {'
     Edit = 'if (!torches_once && replacing && tw_unified_mutant != 78) {' },
  @{ N = 79; Gate = 29; File = 'rt_scene.hpp'; What = 'the first sun draw of a missed trace without a sky'; Anchor = 'camera.Get()) && (runtime.bounce_summed ||'
     Edit = 'camera.Get()) && tw_unified_mutant != 79 && (runtime.bounce_summed ||' },
  @{ N = 128; Gate = 29; File = 'rt_core.hpp'; What = 'a refused denoiser not said on the page'; Anchor = 'bridge.nrd_ask_bounce && internal::PairRefused()) {'
     Edit = 'bridge.nrd_ask_bounce && internal::PairRefused() && tw_unified_mutant != 128) {' },
  @{ N = 129; Gate = 29; File = 'rt_core.hpp'; What = 'the frame after a missed trace has the sky twice'; Anchor = 'if (!torches_once) {'
     Edit = 'if (!torches_once && tw_unified_mutant != 129) {' },
  @{ N = 142; Gate = 29; File = 'rt_core.hpp'; What = 'a raw bounce taken for cleaned because ReSTIR PT runs'; Anchor = '(nrd_off & dlaa_bridge::RT_NRD_OFF_BOUNCE) == 0;'
     Edit = '((nrd_off & (tw_unified_mutant == 143 ? dlaa_bridge::RT_NRD_OFF_PAIR : dlaa_bridge::RT_NRD_OFF_BOUNCE)) == 0 || (runtime.unified_runs && tw_unified_mutant == 142));' },
  # 143's edit is mutant 142's line.
  @{ N = 143; Gate = 29; File = 'rt_core.hpp'; What = 'the answer of the wrong denoiser read'; Anchor = '(tw_unified_mutant == 143 ? dlaa_bridge::RT_NRD_OFF_PAIR : dlaa_bridge::RT_NRD_OFF_BOUNCE)'
     Edit = '(tw_unified_mutant == 143 ? dlaa_bridge::RT_NRD_OFF_PAIR : dlaa_bridge::RT_NRD_OFF_BOUNCE)' },
  @{ N = 144; Gate = 29; File = 'rt_scene.hpp'; What = 'ReSTIR GI at every pixel in the refused mode''s place'; Anchor = 'unified_nrd && !pair_refused && internal::bounce_pt_full.load(std::memory_order_relaxed);'
     Edit = '(unified_nrd && tw_unified_mutant != 145 && (!pair_refused || tw_unified_mutant == 144) && (internal::bounce_pt_full.load(std::memory_order_relaxed) || tw_unified_mutant == 209));' },
  # 145's edit is mutant 144's line.
  @{ N = 145; Gate = 29; File = 'rt_scene.hpp'; What = 'the mode with NRD at the row''s resolution'; Anchor = '(unified_nrd && tw_unified_mutant != 145'
     Edit = '(unified_nrd && tw_unified_mutant != 145' },
  # ReSTIR PT's own room (R-2412). 209's edit is mutant 144's line.
  @{ N = 207; Gate = 29; File = 'rt_core.hpp'; What = 'ReSTIR GI at every pixel while ReSTIR PT has no room in the whole mode'; Anchor = '|| (unified_ask && !dlaa_bridge::bridge.reconstructing);'
     Edit = '|| (unified_ask && !dlaa_bridge::bridge.reconstructing && tw_unified_mutant != 207);' },
  @{ N = 208; Gate = 29; File = 'rt_core.hpp'; What = 'the whole mode''s requests at every pixel not counted'; Anchor = '(bounce_pt || (runtime.unified_ask_frame == runtime.frame && '
     Edit = '(bounce_pt || (tw_unified_mutant != 208 && runtime.unified_ask_frame == runtime.frame && ' },
  @{ N = 209; Gate = 29; File = 'rt_scene.hpp'; What = 'WIRING: the resolution does not hear of that refusal'; Anchor = '|| tw_unified_mutant == 209)'; Edit = '|| tw_unified_mutant == 209)' },
  @{ N = 210; Gate = 29; File = 'rt_core.hpp'; What = 'the whole mode given up by time'; Anchor = '(runtime.settings.bounce_pt && now >= runtime.bounce_pt_until)'
     Edit = '((runtime.settings.bounce_pt || tw_unified_mutant == 210) && now >= runtime.bounce_pt_until)' },
  # The last torch's leaving (R-2760).
  @{ N = 258; Gate = 14; File = 'addon.cpp'; What = 'a saved Path-Traced Torch Light at On cleared too'; Anchor = '"RayTracedTorchDi", saved) && saved != 0.f;'
     Edit = '"RayTracedTorchDi", saved) && (saved != 0.f || tw_unified_mutant == 259) && tw_unified_mutant != 258;'; AttilaOnly = $true },
  @{ N = 259; Gate = 14; File = 'addon.cpp'; What = 'its old default Off left there'; Anchor = '(saved != 0.f || tw_unified_mutant == 259)'
     Edit = '(saved != 0.f || tw_unified_mutant == 259)'; AttilaOnly = $true },
  @{ N = 260; Gate = 7; File = 'graphics_page.hpp'; What = 'Path-Traced Torch Light grey without Ray Reconstruction'; Anchor = '[torches_work, unified_on] { return torches_work() && !unified_on(); },'
     Edit = '[b, torches_work, unified_on] { return torches_work() && !unified_on() && (tw_unified_mutant != 260 || feature_settings::Reconstructing(*b.aa)); },' },
  @{ N = 253; Gate = 29; File = 'rt_core.hpp'; What = 'the torches without NVIDIA''s NRD at Built-in'; Anchor = 'torch_pair_wanted.store(settings.torch_di && settings.local_lights'
     Edit = 'torch_pair_wanted.store((settings.nrd || tw_unified_mutant != 253) && settings.torch_di && settings.local_lights' },
  @{ N = 254; Gate = 29; File = 'rt_core.hpp'; What = 'NRD asked for them before Ray Reconstruction has answered'; Anchor = '&& !internal::ReconstructionExpected(settings) && !internal::PairRefused(),'
     Edit = '&& (!internal::ReconstructionExpected(settings) || tw_unified_mutant == 254) && (!internal::PairRefused() || tw_unified_mutant == 255),' },
  @{ N = 255; Gate = 29; File = 'rt_core.hpp'; What = 'asked although the helper has no denoiser for them'; Anchor = '(!internal::PairRefused() || tw_unified_mutant == 255)'
     Edit = '(!internal::PairRefused() || tw_unified_mutant == 255)' },
  @{ N = 256; Gate = 29; File = 'rt_core.hpp'; What = 'NRD''s flag in the trace alone'; Anchor = 'request.di_flags |= dlaa_bridge::RT_DI_NRD |'
     Edit = 'request.di_flags |= (tw_unified_mutant == 256 ? 0u : dlaa_bridge::RT_DI_NRD) |' },
  @{ N = 153; Gate = 29; File = 'rt_core.hpp'; What = 'the last torch''s leaving not told'; Anchor = 'const bool last_torch = !di_ask && !lights && '
     Edit = 'const bool last_torch = tw_unified_mutant != 153 && !di_ask && (!lights || tw_unified_mutant == 155) && ' },
  @{ N = 154; Gate = 29; File = 'rt_core.hpp'; What = 'told in every frame after it'; Anchor = '(last_torch ? UINT64_MAX : runtime.di_nrd_frame)'
     Edit = '((last_torch && tw_unified_mutant != 154) ? UINT64_MAX : runtime.di_nrd_frame)' },
  # 155's edit is mutant 153's line.
  @{ N = 155; Gate = 29; File = 'rt_core.hpp'; What = 'told while a refused torch is in view'; Anchor = '(!lights || tw_unified_mutant == 155)'
     Edit = '(!lights || tw_unified_mutant == 155)' },
  @{ N = 156; Gate = 29; File = 'rt_core.hpp'; What = 'told where no request goes before the bounce'; Anchor = '&& runtime.settings.light_bounce && runtime.bounce_scale == 1;'
     Edit = '&& runtime.settings.light_bounce && (runtime.bounce_scale == 1 || tw_unified_mutant == 156);' },
  @{ N = 157; Gate = 29; File = 'rt_core.hpp'; What = 'the game''s torch draws take that frame''s mask'; Anchor = 'runtime.lights_traced = counts && lights_asked;'
     Edit = 'runtime.lights_traced = counts && (lights_asked || (last_torch && tw_unified_mutant == 157));' },
  @{ N = 166; Gate = 29; File = 'rt_core.hpp'; What = 'not told while a torch out of the view is listed'; Anchor = '!(listed && (torch_real || runtime.air_apart))'
     Edit = '!(tw_unified_mutant == 166 ? !runtime.light_history.Lights().empty() : (listed && ((torch_real && tw_unified_mutant != 168) || (runtime.air_apart && tw_unified_mutant != 167))))' },
  # The edits of 167 and 168 are mutant 166's line.
  @{ N = 167; Gate = 29; File = 'rt_core.hpp'; What = 'told beside a torch past the range row in the view'; Anchor = '(runtime.air_apart && tw_unified_mutant != 167)'
     Edit = '(runtime.air_apart && tw_unified_mutant != 167)' },
  @{ N = 168; Gate = 29; File = 'rt_core.hpp'; What = 'told while real torches light the view from outside'; Anchor = '(torch_real && tw_unified_mutant != 168)'
     Edit = '(torch_real && tw_unified_mutant != 168)' },
  @{ N = 320; Gate = 29; File = 'rt_core.hpp'; What = 'real torches'' first frame without a cut'; Anchor = 'if (runtime.settings.torch_real != settings.torch_real) {'
     Edit = 'if (runtime.settings.torch_real != settings.torch_real && tw_unified_mutant != 320) {' },
  # Gates 30 and 31: Attila 64's program alone. 130: who reads the list (WIRING).
  # 130's edit is mutant 261's line.
  @{ N = 130; Gate = 30; File = 'rt_core.hpp'; What = 'the torches'' list goes out as the smoke''s'; Anchor = '(tw_unified_mutant == 130 && runtime.settings.bounce_pt)'
     Edit = '(tw_unified_mutant == 130 && runtime.settings.bounce_pt)' },
  @{ N = 131; Gate = 30; File = 'rt_scene.hpp'; What = 'the row Half stays Half'; Anchor = ' || settings.bounce_pt_full);'
     Edit = ' || (settings.bounce_pt_full && tw_unified_mutant != 131));' },
  @{ N = 133; Gate = 30; File = 'rt_scene.hpp'; What = 'the row runs under Ray Reconstruction'; Anchor = 'sliders.bounce_pt == 1.f && NrdChosen(sliders) && !ray_reconstruction)'
     Edit = 'sliders.bounce_pt == 1.f && (tw_unified_mutant == 152 ? HelperDenoises(sliders, false) : NrdChosen(sliders)) && (!ray_reconstruction || tw_unified_mutant == 133))' },
  @{ N = 262; Gate = 30; File = 'rt_scene.hpp'; What = 'ReSTIR PT kept from the players of AMD''s denoiser'; Anchor = '!= ray_regeneration::DENOISER_BUILT_IN;'
     Edit = '!= ray_regeneration::DENOISER_BUILT_IN && (tw_unified_mutant != 262 || NrdChosen(sliders));' },
  # 152's edit is mutant 133's line.
  @{ N = 152; Gate = 30; File = 'rt_scene.hpp'; What = 'the row runs beside AMD''s own denoiser'; Anchor = '(tw_unified_mutant == 152 ? '
     Edit = '(tw_unified_mutant == 152 ? ' },
  @{ N = 151; Gate = 30; File = 'rt_core.hpp'; What = 'ReSTIR PT announced only behind its first bounce'; Anchor = 'return runtime.settings.bounce_pt'
     Edit = 'return (runtime.settings.bounce_pt && (tw_unified_mutant != 151 || runtime.bounce_pt_ask_frame != UINT64_MAX))' },
  # The whole mode in a set's first trace (R-2987).
  @{ N = 197; Gate = 0; File = 'rt_core.hpp'; What = 'the whole mode not announced before Ray Reconstruction has answered'; Anchor = '|| (runtime.settings.unified && runtime.settings.path_tracing && !dlaa_bridge::bridge.reconstruction_answered && '
     Edit = '|| (tw_unified_mutant != 197 && runtime.settings.unified && (runtime.settings.path_tracing || tw_unified_mutant == 199) && (!dlaa_bridge::bridge.reconstruction_answered || tw_unified_mutant == 198) && ' },
  # 198's and 199's edit is mutant 197's line.
  @{ N = 198; Gate = 0; File = 'rt_core.hpp'; What = 'still announced once it is asked'; Anchor = '|| tw_unified_mutant == 198)'; Edit = '|| tw_unified_mutant == 198)' },
  @{ N = 199; Gate = 0; File = 'rt_core.hpp'; What = 'announced without path tracing'; Anchor = '|| tw_unified_mutant == 199)'; Edit = '|| tw_unified_mutant == 199)' },
  @{ N = 134; Gate = 31; File = 'rt_scene.hpp'; What = 'no way back'; Anchor = 'bounce_pt && internal::bounce_pt_full.load(std::memory_order_relaxed);'
     Edit = 'bounce_pt && (internal::bounce_pt_full.load(std::memory_order_relaxed) || tw_unified_mutant == 134);' },
  @{ N = 135; Gate = 31; File = 'rt_core.hpp'; What = 'room again, and nobody asks'; Anchor = '(runtime.bounce_pt_short && !runtime.unified_no_room)'
     Edit = '(runtime.bounce_pt_short && !runtime.unified_no_room && tw_unified_mutant != 135)' },
  # Its pipelines late, or never (R-3474).
  @{ N = 217; Gate = 31; File = 'rt_core.hpp'; What = 'its pipelines came late, and nobody asks'; Anchor = '(runtime.bounce_pt_late && made)'
     Edit = '(runtime.bounce_pt_late && made && tw_unified_mutant != 217)' },
  @{ N = 218; Gate = 31; File = 'rt_core.hpp'; What = 'refused with its pipelines there, and asked again without end'; Anchor = 'runtime.bounce_pt_late = !runtime.unified_no_room && !made;'
     Edit = 'runtime.bounce_pt_late = !runtime.unified_no_room && (!made || tw_unified_mutant == 218);' },
  @{ N = 219; Gate = 29; File = 'rt_core.hpp'; What = 'the whole mode at every pixel though its pipelines never come'; Anchor = 'if (runtime.unified_paused || runtime.unified_never) {'
     Edit = 'if (runtime.unified_paused || (runtime.unified_never && tw_unified_mutant != 219)) {' },
  @{ N = 220; Gate = 31; File = 'rt_core.hpp'; What = 'a new helper''s pipelines not heard of'; Anchor = 'runtime.bounce_pt_late = true;'
     Edit = 'runtime.bounce_pt_late = tw_unified_mutant != 220;' },
  @{ N = 221; Gate = 5; File = 'rt_core.hpp'; What = 'the page says getting ready though it never will be'; Anchor = '(!runtime.unified_never && GetTickCount64() < runtime.unified_ready_tick)'
     Edit = '((!runtime.unified_never || tw_unified_mutant == 221) && GetTickCount64() < runtime.unified_ready_tick)' },
  @{ N = 136; Gate = 31; File = 'rt_core.hpp'; What = 'refused by time taken for want of room'; Anchor = 'runtime.bounce_pt_short = runtime.unified_no_room;'
     Edit = 'runtime.bounce_pt_short = runtime.unified_no_room || tw_unified_mutant == 136;' },
  @{ N = 146; Gate = 31; File = 'rt_core.hpp'; What = 'a menu''s time taken for the helper''s'; Anchor = '} else if (now - runtime.bounce_pt_tick > 1000) {'
     Edit = '} else if (now - runtime.bounce_pt_tick > 1000 && tw_unified_mutant != 146) {' },
  # Gate 32: Attila 64's program alone.
  @{ N = 137; Gate = 32; File = 'rt_core.hpp'; What = 'once asked, asked under every denoiser'; Anchor = '((counts && runtime.settings.bounce_pt) ? runtime.frame : UINT64_MAX);'
     Edit = '((counts && (runtime.settings.bounce_pt || (tw_unified_mutant == 137 && runtime.bounce_pt_ask_frame != UINT64_MAX))) ? runtime.frame : UINT64_MAX);' },
  # 138 to 140: the row ReSTIR PT with NRD.
  @{ N = 138; Gate = 5; File = 'rt_core.hpp'; What = 'the page silent about the Light Bounce alone'; Anchor = '&& !asked(runtime.bounce_pt_ask_frame)) return'
     Edit = '&& (!asked(runtime.bounce_pt_ask_frame) || tw_unified_mutant == 138)) return' },
  @{ N = 139; Gate = 7; File = 'graphics_page.hpp'; What = 'ReSTIR GI''s rows shown while ReSTIR PT runs with NRD'; Anchor = 'return unified_on() || rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).bounce_pt_full; };'
     Edit = 'return unified_on() || (tw_unified_mutant == 140 ? rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).bounce_pt : (tw_unified_mutant != 139 && rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).bounce_pt_full)); };' },
  # 140's edit is mutant 139's line.
  @{ N = 140; Gate = 7; File = 'graphics_page.hpp'; What = 'its rows kept after a refusal'; Anchor = '(tw_unified_mutant == 140 ? '
     Edit = '(tw_unified_mutant == 140 ? ' },
  @{ N = 141; Gate = 7; File = 'graphics_page.hpp'; What = 'Path Tracing Quality gone after a refusal'; Anchor = 'return unified_on() || bounce_asks(); }'
     Edit = 'return unified_on() || (bounce_asks() && (tw_unified_mutant != 141 || rt_scene::internal::bounce_pt_full.load())); }' },
  @{ N = 215; Gate = 14; File = 'addon.cpp'; What = 'the leaves'' hidden switch left, 1 percent'; Anchor = '{"RayTracedLeafLight"}, "LeafLightRevision");'
     Edit = '{(tw_unified_mutant == 215 ? "None" : "RayTracedLeafLight")}, "LeafLightRevision");' },
  # Gates 33 and 34: Attila 64's program alone. The bounce's request for the shine (R-2060): 170 to 172 are what the helper asks for (WIRING).
  @{ N = 170; Gate = 33; File = 'rt_core.hpp'; What = 'the shine asked with one of its two bits'; Anchor = '(dlaa_bridge::RT_SHINE_IN_PATHS | (runtime.settings.reflection_material ?'
     Edit = '((tw_unified_mutant == 170 ? dlaa_bridge::RT_REFLECTION_UNIFIED : dlaa_bridge::RT_SHINE_IN_PATHS) | ((runtime.settings.reflection_material || tw_unified_mutant == 192) ?' },
  @{ N = 171; Gate = 33; File = 'rt_core.hpp'; What = 'without the cube''s side'; Anchor = '.environment_size = sky_sent ? runtime.environment_side : (haze ? runtime.fog_sky_size : 0u),'
     Edit = '.environment_size = (sky_sent && tw_unified_mutant != (shine ? 171 : 205)) ? runtime.environment_side : ((haze && tw_unified_mutant != 222) ? runtime.fog_sky_size : 0u),' },
  @{ N = 172; Gate = 33; File = 'rt_core.hpp'; What = 'without the count of its copies'; Anchor = '.environment_count = (sky_sent || haze) ? runtime.environment_count : 0u,'
     Edit = '.environment_count = ((sky_sent && tw_unified_mutant != 172) || (haze && !sky_sent && tw_unified_mutant != 223)) ? runtime.environment_count : 0u,' },
  @{ N = 173; Gate = 33; File = 'rt_core.hpp'; What = 'asked behind reflections that were not whole'; Anchor = 'const bool whole_stands = runtime.reflect_whole && runtime.reflected_frame + 1 >= runtime.frame && bridge.specular_f0.texture'
     Edit = 'const bool whole_stands = (runtime.reflect_whole || tw_unified_mutant == 173) && (runtime.reflected_frame + 1 >= runtime.frame || tw_unified_mutant == 174) && (bridge.specular_f0.texture || tw_unified_mutant == 175)' },
  # 174 and 175: their edit is mutant 173's line.
  @{ N = 174; Gate = 33; File = 'rt_core.hpp'; What = 'asked though last frame had no reflection pass'; Anchor = 'const bool shine = runtime.settings.reflections_unified'
     Edit = 'const bool shine = runtime.settings.reflections_unified' },
  @{ N = 175; Gate = 33; File = 'rt_core.hpp'; What = 'asked without the F0'; Anchor = 'const bool shine = runtime.settings.reflections_unified'
     Edit = 'const bool shine = runtime.settings.reflections_unified' },
  @{ N = 176; Gate = 33; File = 'rt_core.hpp'; What = 'asked by a host whose guide has another unit'; Anchor = '&& host.lobe_roughness_guide && host.guides_written();'
     Edit = '&& (host.lobe_roughness_guide || tw_unified_mutant == 176) && (host.guides_written() || tw_unified_mutant == 177);' },
  # 177's edit is mutant 176's line.
  @{ N = 177; Gate = 33; File = 'rt_core.hpp'; What = 'asked without the guides'; Anchor = '(host.guides_written() || tw_unified_mutant == 177);'
     Edit = '(host.guides_written() || tw_unified_mutant == 177);' },
  @{ N = 178; Gate = 33; File = 'rt_core.hpp'; What = 'Ray Reconstruction goes on over the row''s change'; Anchor = 'if (runtime.settings.reflections_unified != settings.reflections_unified) {'
     Edit = 'if ((runtime.settings.reflections_unified != settings.reflections_unified && tw_unified_mutant != 178) || (settings.reflections_unified && tw_unified_mutant == 179)) {' },
  # 179's edit is mutant 178's line.
  @{ N = 179; Gate = 33; File = 'rt_core.hpp'; What = 'and starts again in every frame'; Anchor = '(settings.reflections_unified && tw_unified_mutant == 179)'
     Edit = '(settings.reflections_unified && tw_unified_mutant == 179)' },
  @{ N = 180; Gate = 33; File = 'rt_scene.hpp'; What = 'Softer Water left as set'; Anchor = 'sliders.water_reflections != 0.f && dlaa && !reflections_unified,'
     Edit = 'sliders.water_reflections != 0.f && dlaa && (!reflections_unified || tw_unified_mutant == 180),' },
  @{ N = 181; Gate = 33; File = 'rt_scene.hpp'; What = 'Steadier Water left as set'; Anchor = '.water_steady = sliders.water_steady != 0.f && !reflections_unified,'
     Edit = '.water_steady = sliders.water_steady != 0.f && (!reflections_unified || tw_unified_mutant == 181),' },
  @{ N = 182; Gate = 33; File = 'rt_scene.hpp'; What = 'Grazing-Angle Reflections left as set'; Anchor = '.reflection_graze = sliders.reflection_graze != 0.f && !reflections_unified,'
     Edit = '.reflection_graze = sliders.reflection_graze != 0.f && (!reflections_unified || tw_unified_mutant == 182),' },
  @{ N = 183; Gate = 33; File = 'rt_scene.hpp'; What = 'the Samples left as set'; Anchor = '.reflection_samples = reflections_unified ? 1u :'
     Edit = '.reflection_samples = (reflections_unified && tw_unified_mutant != 183) ? 1u :' },
  @{ N = 184; Gate = 33; File = 'rt_core.hpp'; What = 'the haze with a cube of another side'
     Anchor = 'const bool haze = runtime.settings.reflection_fog && runtime.fog_sky_size != 0 && (!sky_sent || runtime.fog_sky_size == runtime.environment_side)'
     Edit = 'const bool haze = (shine || tw_unified_mutant != 191) && (runtime.settings.reflection_fog || tw_unified_mutant == 193) && (runtime.fog_sky_size != 0 || tw_unified_mutant == 224) && (!sky_sent || runtime.fog_sky_size == (tw_unified_mutant == 237 ? side_before : runtime.environment_side) || tw_unified_mutant == 184 || (tw_unified_mutant == 232 && sky_picture)) && (!sky_picture || tw_unified_mutant != 233)' },
  @{ N = 185; Gate = 33; File = 'rt_core.hpp'; What = 'the fog''s cube copied, its count not raised'; Anchor = "runtime.fog_sky_size = side;`n    ++runtime.environment_count;"
     Edit = "runtime.fog_sky_size = side;`n    runtime.environment_count += (tw_unified_mutant != 185 ? 1u : 0u);" },
  @{ N = 186; Gate = 33; File = 'rt_core.hpp'; What = 'the haze of a fog drawn long ago'; Anchor = '&& runtime.fog_sky_frame + 1 >= runtime.frame && runtime.fog_sky_drawn_frame + 1 >= runtime.frame;'
     Edit = '&& ((runtime.fog_sky_frame + 1 >= runtime.frame && (runtime.fog_sky_drawn_frame + 1 >= runtime.frame || tw_unified_mutant == 245)) || tw_unified_mutant == 186 || (tw_unified_mutant == 231 && sky_picture));' },
  @{ N = 187; Gate = 33; File = 'rt_scene.hpp'; What = 'on with AMD''s denoiser, which cleans the reflections'' own rays'; Anchor = '(ray_reconstruction || (NrdChosen(sliders) && sliders.reflection_material == 0.f)) && sliders.reflections != 0.f'
     Edit = '(ray_reconstruction || ((NrdChosen(sliders) || tw_unified_mutant == 187) && tw_unified_mutant != 354 && (sliders.reflection_material == 0.f || tw_unified_mutant == 355))) && sliders.reflections != 0.f' },
  # 354's and 355's edits are mutant 187's line.
  @{ N = 354; Gate = 33; File = 'rt_scene.hpp'; What = 'NRD gets no shine'; Anchor = '&& tw_unified_mutant != 354 &&'; Edit = '&& tw_unified_mutant != 354 &&' },
  @{ N = 355; Gate = 33; File = 'rt_scene.hpp'; What = 'NRD at the game''s look too, whose shine has no colour'; Anchor = '|| tw_unified_mutant == 355)'; Edit = '|| tw_unified_mutant == 355)' },
  @{ N = 356; Gate = 33; File = 'rt_core.hpp'; What = 'the shine asked for Ray Reconstruction alone'; Anchor = '(bridge.reconstructing || (bridge.nrd_ask_bounce && runtime.settings.reflection_material));'
     Edit = '(bridge.reconstructing || (bridge.nrd_ask_bounce && runtime.settings.reflection_material && tw_unified_mutant != 356));' },
  @{ N = 188; Gate = 33; File = 'rt_scene.hpp'; What = 'Own Pass does nothing'; Anchor = '&& sliders.unified_reflections == 0.f && internal::WholeReflections();'
     Edit = '&& (sliders.unified_reflections == 0.f || tw_unified_mutant == 188) && internal::WholeReflections();' },
  @{ N = 189; Gate = 33; File = 'rt_core.hpp'; What = 'the plants and the cloth not marked for the paths'; Anchor = '|| (settings.path_tracing && settings.light_bounce) || (settings.torch_di && settings.local_lights)'
     Edit = '|| (settings.path_tracing && settings.light_bounce && tw_unified_mutant != 189 && (tw_unified_mutant != 269 || settings.unified || settings.bounce_pt)) || (settings.torch_di && settings.local_lights && tw_unified_mutant != 270)' },
  # 269's edit is mutant 189's line.
  @{ N = 269; Gate = 33; File = 'rt_core.hpp'; What = 'the cloth not marked for ReSTIR GI''s paths under Ray Reconstruction'; Anchor = 'tw_unified_mutant != 269 || '
     Edit = 'tw_unified_mutant != 269 || ' },
  @{ N = 270; Gate = 33; File = 'rt_core.hpp'; What = 'the cloth not marked for the torches'' memory alone'; Anchor = 'tw_unified_mutant != 270'
     Edit = 'tw_unified_mutant != 270' },
  @{ N = 271; Gate = 33; File = 'rt_core.hpp'; What = 'no guides for the torches'' memory where every pixel picks from the whole list'; Anchor = 'return settings.torch_di && settings.local_lights; }'
     Edit = 'return settings.torch_di && settings.local_lights && (tw_unified_mutant != 271 || !ListedWhole(settings)); }' },
  @{ N = 190; Gate = 33; File = 'addon.cpp water'; What = 'another guide than NVIDIA''s on the water'; Anchor = 'aa_settings.water_guide = twattila::anti_aliasing::WATER_GUIDE_NVIDIA'
     Edit = 'aa_settings.water_guide = (tw_unified_mutant != 190 ? twattila::anti_aliasing::WATER_GUIDE_NVIDIA : twattila::anti_aliasing::WATER_GUIDE_CONSTANT)' },
  # 191, 193 and 224: their edit is mutant 184's line; 192's is 170's, 222's 171's, 223's 172's.
  @{ N = 191; Gate = 33; File = 'rt_core.hpp'; What = 'no haze on the matte paths alone'; Anchor = '(shine || tw_unified_mutant != 191)'
     Edit = '(shine || tw_unified_mutant != 191)' },
  @{ N = 192; Gate = 33; File = 'rt_core.hpp'; What = 'NVIDIA''s material at Game''s Look'; Anchor = '(runtime.settings.reflection_material || tw_unified_mutant == 192)'
     Edit = '(runtime.settings.reflection_material || tw_unified_mutant == 192)' },
  @{ N = 267; Gate = 21; File = 'rt_scene.hpp'; What = 'faint reflections skipped with the game''s look'; Anchor = '(settings.reflection_material ? NVIDIA_MARKS[settings.reflection_faint] : anti_aliasing::SHINE_MARKS_GAME)'
     Edit = '((settings.reflection_material || (tw_unified_mutant == 267 && settings.reflection_faint != 0u)) ? NVIDIA_MARKS[tw_unified_mutant == 268 ? 0u : settings.reflection_faint] : anti_aliasing::SHINE_MARKS_GAME)' },
  # 268's edit is mutant 267's line.
  @{ N = 268; Gate = 21; File = 'rt_scene.hpp'; What = 'Skip Faint Reflections does nothing'; Anchor = '[tw_unified_mutant == 268 ? 0u : settings.reflection_faint]'
     Edit = '[tw_unified_mutant == 268 ? 0u : settings.reflection_faint]' },
  @{ N = 193; Gate = 33; File = 'rt_core.hpp'; What = 'the haze with its row off'; Anchor = '(runtime.settings.reflection_fog || tw_unified_mutant == 193)'
     Edit = '(runtime.settings.reflection_fog || tw_unified_mutant == 193)' },
  @{ N = 194; Gate = 34; File = 'graphics_page.hpp'; What = 'rows the shared paths never read'; Anchor = 'return rays() && !rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).reflections_unified; };'
     Edit = 'return rays() && (tw_unified_mutant == 194 || !rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).reflections_unified); };' },
  @{ N = 195; Gate = 34; File = 'graphics_page.hpp'; What = 'the row with NRD at the game''s look'; Anchor = 'return unified_on() && (ray_reconstruction() || (rt_scene::NrdChosen(*b.rt) && b.rt->reflection_material == 0.f)) && ReflectionMethodOf(b) == REFLECTION_RAYS'
     Edit = 'return unified_on() && (ray_reconstruction() || (rt_scene::NrdChosen(*b.rt) && (b.rt->reflection_material == 0.f || tw_unified_mutant == 195) && tw_unified_mutant != 357)) && (ReflectionMethodOf(b) == REFLECTION_RAYS || tw_unified_mutant == 196)' },
  # 357's edit is mutant 195's line.
  @{ N = 357; Gate = 34; File = 'graphics_page.hpp'; What = 'no row with NRD'; Anchor = '&& tw_unified_mutant != 357)'; Edit = '&& tw_unified_mutant != 357)' },
  @{ N = 298; Gate = 34; File = 'graphics_page.hpp'; What = 'Steadier Water shown where the whole reflections never read it'; Anchor = '(!rt_scene::internal::WholeReflections() || (!denoised() && denoiser() == ray_regeneration::DENOISER_BUILT_IN));'
     Edit = '(tw_unified_mutant == 298 || !rt_scene::internal::WholeReflections() || (!denoised() && denoiser() == ray_regeneration::DENOISER_BUILT_IN));' },
  @{ N = 299; Gate = 7; File = 'graphics_page.hpp'; What = 'Rays a Pixel for Ray-Traced AO where the paths bring the sky'; Anchor = 'return extra_rays() && rays_settings().ambient_occlusion; }'
     Edit = 'return extra_rays() && (rays_settings().ambient_occlusion || tw_unified_mutant == 299); }' },
  @{ N = 300; Gate = 7; File = 'graphics_page.hpp'; What = 'Rays a Pixel for Reflections where ReSTIR PT makes them'; Anchor = 'return b.has_reflections && extra_rays() && !rays_settings().reflections_unified; }'
     Edit = 'return b.has_reflections && extra_rays() && (!rays_settings().reflections_unified || tw_unified_mutant == 300) && (tw_unified_mutant != 301 || b.rt->reflections != 0.f); }' },
  @{ N = 301; Gate = 7; File = 'graphics_page.hpp'; What = 'the same gone with the reflections off'; Anchor = '(tw_unified_mutant != 301 || b.rt->reflections != 0.f)'
     Edit = '(tw_unified_mutant != 301 || b.rt->reflections != 0.f)' },  # 301's edit is mutant 300's line
  @{ N = 302; Gate = 7; File = 'graphics_page.hpp'; What = 'Rays a Pixel for Global Illumination with ReSTIR PT'; Anchor = 'return extra_rays() && rays_settings().light_bounce && !restir_pt_on(); }'
     Edit = 'return extra_rays() && rays_settings().light_bounce && (!restir_pt_on() || tw_unified_mutant == 302); }' },
  @{ N = 303; Gate = 7; File = 'graphics_page.hpp'; What = 'those rows by a saved method at Strength 0'; Anchor = 'return rt_scene::SettingsOf(*b.rt, *b.aa, *b.light_bounce_strength); }'
     Edit = 'return rt_scene::SettingsOf(*b.rt, *b.aa, (tw_unified_mutant == 303 ? 1.f : *b.light_bounce_strength)); }' },
  @{ N = 304; Gate = 7; File = 'graphics_page.hpp'; AttilaOnly = $true; What = 'Fast MSAA by the temporal methods'' own look at the game''s MSAA'; Anchor = '(light_bounce::internal::light_with_samples.load(std::memory_order_relaxed) != nullptr'
     Edit = '(tw_unified_mutant == 304 ? anti_aliasing::GameMsaa() : light_bounce::internal::light_with_samples.load(std::memory_order_relaxed) != nullptr' },
  @{ N = 305; Gate = 7; File = 'rt_scene.hpp'; What = 'the leaves'' micromaps grey with the reflections alone'; Anchor = "sliders->light_bounce != 0.f || sliders->reflections != 0.f);`n          },`n          .is_visible = leaves_in_scene"
     Edit = "sliders->light_bounce != 0.f || (sliders->reflections != 0.f && tw_unified_mutant != 305));`n          },`n          .is_visible = leaves_in_scene" },
  @{ N = 307; Gate = 7; File = 'graphics_page.hpp'; What = 'Shader Execution Reordering shown by the micromaps'' bit'; Anchor = 'unless_refused(dlaa_bridge::RT_DI_OK_NO_SORTING, more_paths)'
     Edit = '[its_own = unless_refused(dlaa_bridge::RT_DI_OK_NO_SORTING, more_paths), other = unless_refused(dlaa_bridge::RT_DI_OK_NO_MICROMAPS, more_paths)] { return tw_unified_mutant == 307 ? other() : its_own(); }' },
  @{ N = 308; Gate = 7; File = 'graphics_page.hpp'; What = 'the micromaps shown where the card has none'; Anchor = 'unless_refused(dlaa_bridge::RT_DI_OK_NO_MICROMAPS, more_rt_rows)'
     Edit = '[its_own = unless_refused(dlaa_bridge::RT_DI_OK_NO_MICROMAPS, more_rt_rows), more_rt_rows] { return tw_unified_mutant == 308 ? more_rt_rows() : its_own(); }' },
  @{ N = 309; Gate = 7; File = 'graphics_page.hpp'; What = 'Fast Leaf Shadows shown without micromaps'; Anchor = '"RayTracedFastLeafShadows", .section = section, .shown = more_micromaps,'
     Edit = '"RayTracedFastLeafShadows", .section = section, .shown = [more_micromaps, more_rt_rows] { return tw_unified_mutant == 309 ? more_rt_rows() : more_micromaps(); },' },
  @{ N = 330; Gate = 7; File = 'rt_scene.hpp'; What = 'a saved Off of the micromaps counts where the card has none'; Anchor = '|| dlaa_bridge::CardRefuses(dlaa_bridge::RT_DI_OK_NO_MICROMAPS),'
     Edit = '|| (tw_unified_mutant != 330 && dlaa_bridge::CardRefuses(dlaa_bridge::RT_DI_OK_NO_MICROMAPS)),' },
  # 196's edit is mutant 195's line.
  @{ N = 196; Gate = 34; File = 'graphics_page.hpp'; What = 'the row with the reflections off'; Anchor = '(ReflectionMethodOf(b) == REFLECTION_RAYS || tw_unified_mutant == 196)'
     Edit = '(ReflectionMethodOf(b) == REFLECTION_RAYS || tw_unified_mutant == 196)' },
  # Gates 35 and 36: the helper's own lines, both kinds of the WIRING.
  @{ N = 211; Gate = 35; File = 'rt_d3d12.hpp smoke'; What = 'ReSTIR PT''s own paths left out of those that meet the smoke'; Anchor = 'smoke_rays = path_traced || '
     Edit = 'smoke_rays = (path_traced && !(tw_unified_mutant == 211 && pt_asked && (!pt_hybrid || (pt_frame_ != UINT32_MAX && pt_frame_ + 1 >= frame)))) || ' },
  @{ N = 212; Gate = 35; File = 'rt_d3d12.hpp smoke'; What = 'nobody asks the next trace for the smoke'; Anchor = 'smoke_rays_frame_ = frame;'
     Edit = 'smoke_rays_frame_ = (tw_unified_mutant == 212 ? UINT32_MAX : frame);' },
  @{ N = 213; Gate = 36; File = 'rt_d3d12.hpp kernels'; What = 'the last pass without its build for micromaps'; Anchor = '.code_omm = RT_PT_FINAL_OMM}'
     Edit = '.code_omm = (tw_unified_mutant == 213 ? std::span<const uint8_t>() : std::span<const uint8_t>(RT_PT_FINAL_OMM))}' },
  # The haze on the matte paths alone: 222 and 223 are what the helper asks for (WIRING).
  @{ N = 222; Gate = 33; File = 'rt_core.hpp'; What = 'the haze alone without its cube''s side'; Anchor = '(haze && tw_unified_mutant != 222)'
     Edit = '(haze && tw_unified_mutant != 222)' },
  @{ N = 223; Gate = 33; File = 'rt_core.hpp'; What = 'the haze alone without the count of its copies'; Anchor = '(haze && !sky_sent && tw_unified_mutant != 223)'
     Edit = '(haze && !sky_sent && tw_unified_mutant != 223)' },
  @{ N = 224; Gate = 33; File = 'rt_core.hpp'; What = 'the haze without a cube'; Anchor = '(runtime.fog_sky_size != 0 || tw_unified_mutant == 224)'
     Edit = '(runtime.fog_sky_size != 0 || tw_unified_mutant == 224)' },
  @{ N = 225; Gate = 33; File = 'rt_core.hpp'; What = 'its bit with the reflections alone'; Anchor = '| (haze ? dlaa_bridge::RT_REFLECTIONS_FOG : 0u)'
     Edit = '| ((haze && (runtime.settings.reflections || tw_unified_mutant != 225)) ? dlaa_bridge::RT_REFLECTIONS_FOG : 0u)' },
  @{ N = 226; Gate = 33; File = 'rt_scene.hpp'; What = 'no room for the fog''s cube without the reflections'; Anchor = '(aa->whole_reflections || (settings.light_bounce && settings.reflection_fog));'
     Edit = '(aa->whole_reflections || (settings.light_bounce && (settings.reflection_fog || tw_unified_mutant == 227) && tw_unified_mutant != 226 && tw_unified_mutant != 230));' },
  @{ N = 227; Gate = 33; File = 'rt_scene.hpp'; What = 'room for it with the row off'; Anchor = '(settings.reflection_fog || tw_unified_mutant == 227)'
     Edit = '(settings.reflection_fog || tw_unified_mutant == 227)' },
  @{ N = 228; Gate = 34; File = 'graphics_page.hpp'; What = 'the haze''s row gone with the reflections'; Anchor = 'return rays_or_screen() || (b.unified && gi_traced());'
     Edit = 'return rays_or_screen() || (b.unified && gi_traced() && tw_unified_mutant != 228);' },
  @{ N = 290; Gate = 34; File = 'graphics_page.hpp'; What = 'the haze''s row not there with the screen''s reflections alone'; Anchor = '(b.has_amd_reflections && ReflectionMethodOf(b) != REFLECTION_GAME); };'
     Edit = '(b.has_amd_reflections && ReflectionMethodOf(b) != REFLECTION_GAME && tw_unified_mutant != 290); };' },
  @{ N = 291; Gate = 34; File = 'addon.cpp haze'; What = 'it grey with them alone'; Anchor = '|| shader_injection.ssr_hierarchical != 0.f;'
     Edit = '|| (shader_injection.ssr_hierarchical != 0.f && tw_unified_mutant != 291);' },
  @{ N = 229; Gate = 34; File = 'addon.cpp haze'; What = 'it grey without them'; Anchor = '|| rt_sliders.light_bounce != 0.f)'
     Edit = '|| (rt_sliders.light_bounce != 0.f && tw_unified_mutant != 229))' }
  # Gate 37: Attila 64's program alone (Sky Light). 201, 204: who brings the sky's picture (WIRING).
  @{ N = 200; Gate = 37; File = 'rt_core.hpp'; What = 'NVIDIA''s sky asked without a picture'; Anchor = 'CopySkyCube(native, sky) != 0 && runtime.environment_hdr;'
     Edit = '((tw_unified_mutant == 201 ? (dlaa_bridge::bridge.rt_environment.frame + 1 >= runtime.frame ? runtime.environment_side : 0u) : CopySkyCube(native, sky)) != 0 || tw_unified_mutant == 200) && (runtime.environment_hdr || tw_unified_mutant == 214);' }
  # 201's edit is mutant 200's line.
  @{ N = 201; Gate = 37; File = 'rt_core.hpp'; What = 'the sky''s picture from the reflection pass, not from the sun draw'; Anchor = '((tw_unified_mutant == 201 ? '
     Edit = '((tw_unified_mutant == 201 ? ' }
  @{ N = 202; Gate = 37; File = 'rt_core.hpp'; What = 'the campaign map''s picture of another place taken for its sky'
     Anchor = 'runtime.path_ambient_on && frame_history::campaign_frames.load(std::memory_order_relaxed) == 0'
     Edit = 'runtime.path_ambient_on && (frame_history::campaign_frames.load(std::memory_order_relaxed) == 0 || tw_unified_mutant == 202 || (tw_unified_mutant == 234 && CopySkyCube(native, sky) == UINT32_MAX))' }
  # 234's edit is mutant 202's line: it copies the cube and still says no.
  @{ N = 234; Gate = 37; File = 'rt_core.hpp'; What = 'the campaign map''s cube copied with nobody to read it'; Anchor = '(tw_unified_mutant == 234 && '
     Edit = '(tw_unified_mutant == 234 && ' }
  # The campaign map's cube, 1024 a side. 236: the side told to the helper (WIRING).
  @{ N = 235; Gate = 37; File = 'rt_core.hpp'; What = 'a room too small for the campaign map''s cube'; Anchor = 'side > dlaa_bridge::RT_ENVIRONMENT_SIZE'
     Edit = 'side > (tw_unified_mutant == 235 ? 512u : dlaa_bridge::RT_ENVIRONMENT_SIZE)' }
  @{ N = 236; Gate = 37; File = 'rt_core.hpp'; What = 'a corner of the campaign map''s cube asked for'; Anchor = '.environment_size = (whole ? environment_side : 0u),'
     Edit = '.environment_size = (whole ? (tw_unified_mutant == 236 ? std::min(environment_side, 512u) : environment_side) : 0u),' }
  @{ N = 203; Gate = 37; File = 'graphics_page.hpp'; What = 'the row shown where nothing reads it'; Anchor = "`"NVIDIA's`"},`n        .is_enabled = upscaling,`n        .is_visible = range_shown,"
     Edit = "`"NVIDIA's`"},`n        .is_enabled = upscaling,`n        .is_visible = [range_shown] { return range_shown() || tw_unified_mutant == 203; }," }
  @{ N = 204; Gate = 37; File = 'rt_scene.hpp'; What = 'no textures for the picture without the reflections'; Anchor = 'aa->sky_picture = settings.sky_picture;'
     Edit = 'aa->sky_picture = settings.sky_picture && tw_unified_mutant != 204;' }
  @{ N = 205; Gate = 37; File = 'rt_core.hpp'; What = 'the cube''s side not sent'; Anchor = '(sky_sent && tw_unified_mutant != (shine ? 171 : 205))'  # its edit is mutant 171's line
     Edit = '(sky_sent && tw_unified_mutant != (shine ? 171 : 205))' }
  # 214's edit is mutant 200's line.
  @{ N = 214; Gate = 37; File = 'rt_core.hpp'; What = 'a cube of 8 bits a colour taken for light'; Anchor = '(runtime.environment_hdr || tw_unified_mutant == 214)'
     Edit = '(runtime.environment_hdr || tw_unified_mutant == 214)' }
  # Gate 38: Attila 64's program alone (the fog in that sky). 230's edit is mutant 226's line, 231's 186's, 232's and 233's 184's.
  @{ N = 230; Gate = 38; File = 'rt_scene.hpp'; What = 'room for the fog''s cube with the reflections alone'; Anchor = '&& tw_unified_mutant != 230)'
     Edit = '&& tw_unified_mutant != 230)' }
  @{ N = 231; Gate = 38; File = 'rt_core.hpp'; What = 'the fog of a fog drawn long ago'; Anchor = '(tw_unified_mutant == 231 && sky_picture)'
     Edit = '(tw_unified_mutant == 231 && sky_picture)' }
  @{ N = 232; Gate = 38; File = 'rt_core.hpp'; What = 'the fog''s cube at another side than the sky''s'; Anchor = '(tw_unified_mutant == 232 && sky_picture)'
     Edit = '(tw_unified_mutant == 232 && sky_picture)' }
  @{ N = 233; Gate = 38; File = 'rt_core.hpp'; What = 'no fog beside that sky'; Anchor = '(!sky_picture || tw_unified_mutant != 233)'
     Edit = '(!sky_picture || tw_unified_mutant != 233)' }
  # 237 (WIRING): the haze asked before the sun draw's copy. Its question stands in mutant 184's line.
  @{ N = 237; Gate = 38; File = 'rt_core.hpp'; What = 'the fog''s cube held against the side of last frame''s sky'; Anchor = 'const bool sky_picture = TakeSkyPicture('
     Edit = 'const uint32_t side_before = runtime.environment_side; const bool sky_picture = TakeSkyPicture(' }
  # 244 (WIRING): the fog's cube left to the fog's draw, behind the sky's copy. 245's edit is mutant 186's line.
  @{ N = 244; Gate = 38; File = 'rt_core.hpp'; What = 'the fog''s cube not copied with the sky''s'; Anchor = 'if (fog_drawn && bridge.options.fog_sky && objects.fog_sky_faces) {'
     Edit = 'if (fog_drawn && bridge.options.fog_sky && objects.fog_sky_faces && tw_unified_mutant != 244) {' }
  @{ N = 245; Gate = 38; File = 'rt_core.hpp'; What = 'the age of the cube''s copy taken for that of the fog''s draw'; Anchor = '|| tw_unified_mutant == 245)'
     Edit = '|| tw_unified_mutant == 245)' }
  # Gate 39: Attila 64's program alone has the lines.
  @{ N = 240; Gate = 39; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'the rays before the game''s decals'; Anchor = 'traces_here = !internal::TraceReadsNormals('
     Edit = 'traces_here = tw_unified_mutant == 240 ? true : tw_unified_mutant == 241 ? false : !internal::TraceReadsNormals(' },
  @{ N = 350; Gate = 39; AttilaOnly = $true; File = 'rt_core.hpp'; What = 'the guides not told for the AO at every pixel'; Anchor = '(((runtime.settings.ambient_half || AoTakesNormal(runtime.settings, reconstructed) ||'
     Edit = '(((runtime.settings.ambient_half || (tw_unified_mutant != 350 && AoTakesNormal(runtime.settings, reconstructed)) ||' },
  # 241's edit is mutant 240's line.
  @{ N = 241; Gate = 39; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'rays that read no normal left to the sun draw too'; Anchor = 'tw_unified_mutant == 241 ? false : '
     Edit = 'tw_unified_mutant == 241 ? false : ' },
  @{ N = 242; Gate = 39; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'the last frame''s AO over the pass''s picture'; Anchor = '(!traces_here || internal::TracedAmbient() == nullptr)'
     Edit = '((!traces_here && tw_unified_mutant != 242) || internal::TracedAmbient() == nullptr)' }
  # Cloth (Coloured Shadows).
  @{ N = 251; Gate = 1; File = 'rt_scene.hpp'; What = 'the sun straight through cloth beside the paths'' glow'; Anchor = '&& !(PathsTraced(sliders) && bounce),'
     Edit = '&& (tw_unified_mutant == 251 || !(PathsTraced(sliders) && bounce)),' }
  @{ N = 252; Gate = 7; File = 'graphics_page.hpp'; What = 'its row clickable where paths run'; Anchor = 'b.rt->sun_shadows != 0.f && !settings_now().path_tracing;'
     Edit = 'b.rt->sun_shadows != 0.f && (tw_unified_mutant == 252 || !(tw_unified_mutant == 318 ? rt_scene::PathsTraced(*b.rt) : settings_now().path_tracing));' },
  # 318's edit is mutant 252's line.
  @{ N = 318; Gate = 7; File = 'graphics_page.hpp'; What = 'its row grey at a Light Bounce of 0 %, where it acts'; Anchor = 'tw_unified_mutant == 318 ? rt_scene::PathsTraced'
     Edit = 'tw_unified_mutant == 318 ? rt_scene::PathsTraced' }
  @{ N = 333; Gate = 7; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'Torch Lists awake where Ray Reconstruction was refused'
     Anchor = 'return TorchListsAct(b, ray_reconstruction() && !dlaa_bridge::bridge.rr_refused, unified_on());'
     Edit = 'return TorchListsAct(b, ray_reconstruction() && (tw_unified_mutant == 333 || !dlaa_bridge::bridge.rr_refused), unified_on());' },
  @{ N = 331; Gate = 7; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'Keep Last Frame''s Scene grey where Ray Reconstruction was refused'
     Anchor = '.is_enabled = [b, ray_reconstruction, unified_on] { return TorchQualityActs(b, ray_reconstruction() && !dlaa_bridge::bridge.rr_refused, unified_on()); },'
     Edit = '.is_enabled = [b, ray_reconstruction, unified_on] { return TorchQualityActs(b, ray_reconstruction() && (tw_unified_mutant == 331 || !dlaa_bridge::bridge.rr_refused), unified_on()); },' },
  @{ N = 263; Gate = 40; File = 'graphics_page.hpp'; What = 'the limit''s row under the shared paths'; Anchor = '.match = "RayTracedReflectionLimit", .section = section, .shown = own_rays'
     Edit = '.match = "RayTracedReflectionLimit", .section = section, .shown = [rays, own_rays] { return (tw_unified_mutant == 263) ? rays() : own_rays(); }' }
  @{ N = 264; Gate = 40; File = 'rt_scene.hpp'; What = 'the limit sent under the shared paths'; Anchor = '.reflection_limit = (reflections_unified ||'
     Edit = '.reflection_limit = ((reflections_unified && tw_unified_mutant != 264) ||' }
  @{ N = 265; Gate = 40; File = 'rt_core.hpp'; What = 'the bounce''s limit at the game''s look'; Anchor = '&& runtime.settings.reflection_squared_lobe && runtime.settings.reflection_material)'
     Edit = '&& runtime.settings.reflection_squared_lobe && (runtime.settings.reflection_material || tw_unified_mutant == 265))' }
  @{ N = 266; Gate = 40; File = 'rt_scene.hpp'; What = 'the tester''s limit left out'; Anchor = '((sliders.reflection_limit_test > 0.f) ?'
     Edit = '((sliders.reflection_limit_test > 0.f && tw_unified_mutant != 266) ?' }
  # Gate 41 (WIRING): the words of the one reuse, and its row's steps.
  @{ N = 279; Gate = 41; File = 'rt_core.hpp'; What = 'Near no longer asked: helpers of bridge 109 and before take their older reuse'; Anchor = '| dlaa_bridge::RT_PATH_REUSE_NEAR |'
     Edit = '| (tw_unified_mutant == 279 ? 0u : dlaa_bridge::RT_PATH_REUSE_NEAR) |' }
  @{ N = 280; Gate = 41; File = 'rt_core.hpp'; What = 'Lean no longer asked'; Anchor = '| dlaa_bridge::RT_PATH_REUSE_LEAN |'
     Edit = '| (tw_unified_mutant == 280 ? 0u : dlaa_bridge::RT_PATH_REUSE_LEAN) |' }
  @{ N = 281; Gate = 41; File = 'rt_core.hpp'; What = 'Balanced no longer asked'; Anchor = "| dlaa_bridge::RT_PATH_REUSE_BALANCED`n"
     Edit = "| (tw_unified_mutant == 281 ? 0u : dlaa_bridge::RT_PATH_REUSE_BALANCED)`n" }
  # 282's edit is mutant 34's line, 285's mutant 44's.
  @{ N = 282; Gate = 41; File = 'rt_core.hpp'; What = 'Basic asks for Ray Traced'; Anchor = '((runtime.settings.reuse_balanced == 2'; Edit = '((runtime.settings.reuse_balanced == 2' }
  @{ N = 283; Gate = 41; File = 'rt_scene.hpp'; What = 'the place of the step that is gone closed: a saved Basic reads Ray Traced'; Anchor = '.labels = {"", "Basic", "Ray Traced"},'
     Edit = '.labels = (tw_unified_mutant == 283 ? std::vector<std::string>{"Basic", "Ray Traced"} : std::vector<std::string>{"", "Basic", "Ray Traced"}),' }
  @{ N = 284; Gate = 9; File = 'rt_scene.hpp'; What = 'a 0 taken as it is'; Anchor = 'static_cast<uint32_t>(std::clamp(sliders.reuse_balanced, 1.f, 2.f))'
     Edit = 'static_cast<uint32_t>(std::clamp(sliders.reuse_balanced, (tw_unified_mutant == 284 ? 0.f : 1.f), 2.f))' }
  @{ N = 285; Gate = 41; File = 'rt_core.hpp'; What = 'the samples shared under Ray Reconstruction for nobody'; Anchor = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {'
     Edit = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {' }
  # Gate 42 (WIRING): which hosts get the paths' torch rows.
  @{ N = 278; Gate = 42; File = 'graphics_page.hpp'; What = 'the torch rows of the paths in every game with ray tracing'
     Anchor = 'if (b.path_torches) {'
     Edit = 'if (b.path_torches || (b.rt != nullptr && tw_unified_mutant == 278)) {' }
  # Gate 43: Attila 64's program alone (the sun through cloth). 324 is the wiring's: in the game's own shadow map cloth shadows its other side.
  @{ N = 321; Gate = 43; File = 'rt_core.hpp'; What = 'the cloth not marked for the sun alone'; Anchor = '|| settings.sun_through_sheets);'
     Edit = '|| (settings.sun_through_sheets && tw_unified_mutant != 321));' }
  @{ N = 322; Gate = 43; File = 'rt_core.hpp'; What = 'the guides made for it only after the trace'; Anchor = "|| settings.sun_through_sheets`n"
     Edit = "|| (settings.sun_through_sheets && tw_unified_mutant != 322)`n" }
  @{ N = 323; Gate = 43; File = 'rt_core.hpp'; What = 'the trace not told that they stand'; Anchor = 'torches_from_tiles || runtime.settings.sun_through_sheets)'
     Edit = 'torches_from_tiles || (runtime.settings.sun_through_sheets && tw_unified_mutant != 323))' }
  @{ N = 324; Gate = 43; File = 'rt_core.hpp'; What = 'asked while the game''s own shadow map is drawn'; Anchor = '&& runtime.occlusion_frame + 1 >= runtime.frame && host.guides_written()) ?'
     Edit = '&& (runtime.occlusion_frame + 1 >= runtime.frame || tw_unified_mutant == 324) && host.guides_written()) ?' }
  @{ N = 325; Gate = 43; File = 'rt_core.hpp'; What = 'asked while the picture waits for the cut-outs'' masks'; Anchor = 'runtime.settings.sun_through_sheets && !runtime.masks_wait'
     Edit = 'runtime.settings.sun_through_sheets && (!runtime.masks_wait || tw_unified_mutant == 325)' }
  @{ N = 326; Gate = 43; File = 'rt_scene.hpp'; What = 'asked though a sun shader has no split'; Anchor = '&& screen_space_shadows::SheetsSplit();'
     Edit = '&& (screen_space_shadows::SheetsSplit() || tw_unified_mutant == 326);' }
  # 327 to 329, 334 to 336: with paths the split stands without the straight colour.
  @{ N = 327; Gate = 43; File = 'rt_scene.hpp'; What = 'the split of the cloth seen hangs on Coloured Shadows'; Anchor = 'settings.sun_through_sheets = settings.shadows_only &&'
     Edit = 'settings.sun_through_sheets = (settings.coloured_shadows || tw_unified_mutant != 327) && settings.shadows_only &&' }
  @{ N = 328; Gate = 43; File = 'rt_scene.hpp'; What = 'the memory''s sun without a texture for it'; Anchor = 'aa->sun_share && (settings.coloured_shadows || settings.sun_through_sheets);'
     Edit = 'aa->sun_share && (settings.coloured_shadows || (settings.sun_through_sheets && tw_unified_mutant != 328));' }
  @{ N = 329; Gate = 43; File = 'rt_core.hpp'; What = 'nothing at the game''s draw with paths'; Anchor = 'if ((runtime.settings.coloured_shadows || runtime.settings.sun_through_sheets) &&'
     Edit = 'if ((runtime.settings.coloured_shadows || (runtime.settings.sun_through_sheets && tw_unified_mutant != 329)) &&' }
  @{ N = 334; Gate = 43; File = 'addon.cpp tint'; What = 'no texture made for it with paths'; Anchor = '|| rt_settings.sun_through_sheets;'
     Edit = '|| (rt_settings.sun_through_sheets && tw_unified_mutant != 334);' }
  @{ N = 335; Gate = 43; File = 'rt_core.hpp'; What = 'asked while the casters of a map just made are drawn'; Anchor = '((shadow_map.load(std::memory_order_relaxed) != 0 && runtime.map_named_frame != runtime.frame)'
     Edit = '(tw_unified_mutant == 335 || (shadow_map.load(std::memory_order_relaxed) != 0 && (runtime.map_named_frame != runtime.frame || tw_unified_mutant == 336))' }
  # 336's edit is mutant 335's line.
  @{ N = 336; Gate = 43; File = 'rt_core.hpp'; What = 'the same in the frame whose sun draw names it'; Anchor = '|| tw_unified_mutant == 336)'
     Edit = '|| tw_unified_mutant == 336)' }
  # The graphics card's memory on the page.
  @{ N = 338; Gate = 44; File = 'dlaa_bridge.hpp'; What = 'an evaluation reads the helper''s word on the memory'; Anchor = 'internal::ReadMemory(false);'
     Edit = 'internal::ReadMemory(tw_unified_mutant == 338);' },
  @{ N = 339; Gate = 44; File = 'dlaa_bridge.hpp'; What = 'the helper''s word stands for ten seconds'; Anchor = 'bridge.short_memory.Found(now, 1000);'
     Edit = 'bridge.short_memory.Found(now, (tw_unified_mutant == 339 ? ShortMemory::WINDOW_MS : 1000));' },
  @{ N = 340; Gate = 44; File = 'dlaa_bridge.hpp'; What = 'the cause read at the word''s end alone'; Anchor = 'word.find(RAYS_OFF_MEMORY) != std::string_view::npos'
     Edit = '(tw_unified_mutant == 340 ? word.ends_with(RAYS_OFF_MEMORY) : word.find(RAYS_OFF_MEMORY) != std::string_view::npos)' },
  @{ N = 341; Gate = 44; File = 'graphics_page.hpp'; What = 'a small card told to lower its rows'; Anchor = 'return dlaa_bridge::MemoryShort() && !(ray_traced() && dlaa_bridge::LowMemory());'
     Edit = 'return dlaa_bridge::MemoryShort() && (tw_unified_mutant == 341 || !(ray_traced() && dlaa_bridge::LowMemory()));' },
  @{ N = 342; Gate = 44; File = 'dlaa_bridge.hpp'; What = 'rays off latched'; Anchor = 'bridge.rays_off.store(word.starts_with(RAYS_OFF), std::memory_order_relaxed);'
     Edit = 'if (tw_unified_mutant != 342 || word.starts_with(RAYS_OFF)) bridge.rays_off.store(word.starts_with(RAYS_OFF), std::memory_order_relaxed);' },
  @{ N = 343; Gate = 44; File = 'dlaa_bridge.hpp'; What = 'a picture the card has not used yet called one without room'; Anchor = 'if (places[index] == DXGI_RESIDENCY_RESIDENT_IN_SHARED_MEMORY) {'
     Edit = 'if (tw_unified_mutant == 343 ? places[index] != DXGI_RESIDENCY_FULLY_RESIDENT : places[index] == DXGI_RESIDENCY_RESIDENT_IN_SHARED_MEMORY) {' }
  # Gate 45: Attila 64's program alone (Hit Materials' row). 247's edit makes its 5 s 60 ms in every copy: a gate runs once a fault.
  @{ N = 246; Gate = 45; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'the materials'' row where nothing reads them'; Anchor = 'const auto more_hits = [more_rt_rows, gi_traced, reflections_are] { return more_rt_rows() && ('
     Edit = 'const auto more_hits = [more_rt_rows, gi_traced, reflections_are] { return more_rt_rows() && (tw_unified_mutant == 246 || ' }
  @{ N = 247; Gate = 45; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'their note at once'; Anchor = 'now - since >= std::chrono::seconds(5)'
     Edit = 'now - since >= std::chrono::milliseconds(tw_unified_mutant == 247 ? 0 : 60)' }
  @{ N = 248; Gate = 45; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'the leaves'' light without the materials'; Anchor = '{ return *b.rays_hit_materials != 0.f && more_hits(); }'
     Edit = '{ return (tw_unified_mutant == 248 || *b.rays_hit_materials != 0.f) && more_hits(); }' }
  @{ N = 362; Gate = 45; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'Water in Bounced Light without the materials'; Anchor = '(GiMethodOf(b) >= GI_FIRST_PATHS || reflections_are(REFLECTION_RAYS)()) && *b.rays_hit_materials != 0.f;'
     Edit = '(GiMethodOf(b) >= GI_FIRST_PATHS + (tw_unified_mutant == 360 ? 1 : 0) || reflections_are(REFLECTION_RAYS)()) && (tw_unified_mutant == 362 || *b.rays_hit_materials != 0.f);' }
  # 360's edit is 362's line. In Attila 64, which alone has the row, One Bounce's ray is a path's and meets water too.
  @{ N = 360; Gate = 45; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'Water in Bounced Light gone where One Bounce is traced'; Anchor = '(tw_unified_mutant == 360 ?'; Edit = '(tw_unified_mutant == 360 ?' }
  @{ N = 249; Gate = 45; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'their note with the row off'; Anchor = 'const bool refused = *b.rays_hit_materials != 0.f && dlaa_bridge::RefusesHitMaterials();'
     Edit = 'const bool refused = (tw_unified_mutant == 249 || *b.rays_hit_materials != 0.f) && dlaa_bridge::RefusesHitMaterials();' }
)
# More Options opens as ImGui draws it: the copies' take the test's switch (closed, as they start, unless a gate opens them).
$openedByTest = 'more_shadows', 'more_rt', 'more_aa', 'more_gi'
$utf8 = New-Object System.Text.UTF8Encoding $false
function Edit-Lines([string]$text, [string]$file) {
  foreach ($mutant in $mutants) {
    if ($mutant.File -ne $file) { continue }
    $count = ([regex]::Matches($text, [regex]::Escape($mutant.Anchor))).Count
    if ($count -ne 1) { throw "mutant $($mutant.N): its line in $file found $count times (want 1): $($mutant.Anchor)" }
    $text = $text.Replace($mutant.Anchor, $mutant.Edit)
  }
  if ($file -eq 'graphics_page.hpp') {
    foreach ($name in $openedByTest) {
      $line = "static bool $name = false;"
      if (([regex]::Matches($text, [regex]::Escape($line))).Count -ne 1) { throw "graphics_page.hpp: not found once: $line" }
      $text = $text.Replace($line, "static bool& $name = tw_more_options_open;")
    }
  }
  return $text
}
foreach ($file in Get-ChildItem -LiteralPath $twattila -File | Where-Object { $_.Extension -in '.hpp', '.h' }) {
  $text = Edit-Lines ([IO.File]::ReadAllText($file.FullName).Replace("`r`n", "`n")) $file.Name
  # The copies' includes: the headers beside them, everything else from the repository.
  $text = $text.Replace('#include "../../../external/', '#include "external/').Replace('#include "../../', '#include "src/').Replace('#include "../', '#include "src/games/')
  $text = [regex]::Replace($text, '#include "\./([^"/]+/)', '#include "src/games/twattila/$1')
  $copy = Join-Path $copies $file.Name
  if (-not (Test-Path -LiteralPath $copy) -or [IO.File]::ReadAllText($copy) -cne $text) { [IO.File]::WriteAllText($copy, $text, $utf8) }
}
# The 64-bit add-on's revisions, from its first one to the settings' load, and their numbers in the chain's order.
$addon = [IO.File]::ReadAllText((Join-Path $twattila 'addon.cpp')).Replace("`r`n", "`n")
$first = $addon.IndexOf('    twattila::graphics_page::ClearSavedRows(1, {"FewerConstantUploads"}, "Attila64SettingsRevision");', [StringComparison]::Ordinal)
$last = $addon.IndexOf("  }`n`n  twattila::display_peak::LoadOwner();`n  renodx::utils::settings::Use(DLL_PROCESS_ATTACH", [StringComparison]::Ordinal)
if ($first -lt 0 -or $last -le $first) { throw 'addon.cpp: the chain of Attila64SettingsRevision not found' }
$chain = $addon.Substring($first, $last - $first)
$numbers = [regex]::Matches($chain, 'ClearSavedRows\((\d+), \{[^}]*\}, "Attila64SettingsRevision"|"Attila64SettingsRevision", (\d+)\);') | ForEach-Object { $_.Groups[1].Value + $_.Groups[2].Value }
[IO.File]::WriteAllText((Join-Path $testBuild 'attila64_revisions.hpp'), (Edit-Lines $chain 'addon.cpp'), $utf8)
# The lines that give the traced light its strength, and the one that hands it on.
$first = $addon.IndexOf('  if (bounce_sliders.strength > 0.f && ', [StringComparison]::Ordinal)
$last = if ($first -lt 0) { -1 } else { $addon.IndexOf("`n  }`n", $first, [StringComparison]::Ordinal) }
if ($last -lt 0 -or -not $addon.Substring($last).StartsWith("`n  }`n#endif`n  twattila::light_bounce::Update(swapchain, bounce_sliders);", [StringComparison]::Ordinal)) { throw 'addon.cpp: the strength of the traced light not found' }
[IO.File]::WriteAllText((Join-Path $testBuild 'attila64_strength.hpp'), (Edit-Lines $addon.Substring($first, $last - $first + 5) 'addon.cpp strength'), $utf8)
# The line that gives the water's guide.
$first = $addon.IndexOf('    aa_settings.water_guide = ', [StringComparison]::Ordinal)
if ($first -lt 0) { throw 'addon.cpp: the water''s guide not found' }
[IO.File]::WriteAllText((Join-Path $testBuild 'attila64_water_guide.hpp'), (Edit-Lines $addon.Substring($first, $addon.IndexOf(';', $first) - $first + 1) 'addon.cpp water'), $utf8)
# The line that asks for the texture of the sun's filter.
$first = $addon.IndexOf('    aa_settings.tint = ', [StringComparison]::Ordinal)
if ($first -lt 0) { throw 'addon.cpp: the texture of the sun''s filter not found' }
[IO.File]::WriteAllText((Join-Path $testBuild 'attila64_tint.hpp'), (Edit-Lines $addon.Substring($first, $addon.IndexOf(';', $first) - $first + 1) 'addon.cpp tint'), $utf8)
# The helper's lines that say who meets the smoke and which trace makes its boxes, and ReSTIR PT's kernels as the recorder build lists them, with the
# list of build.ps1: those that trace have a build for micromaps too.
$helper = [IO.File]::ReadAllText((Join-Path $twattila 'dlaa_helper\rt_d3d12.hpp')).Replace("`r`n", "`n")
function Cut-Once([string]$from, [string]$to) {
  if (([regex]::Matches($helper, [regex]::Escape($from))).Count -ne 1) { throw "rt_d3d12.hpp: not found once: $from" }
  $first = $helper.IndexOf($from, [StringComparison]::Ordinal)
  return $helper.Substring($first, $helper.IndexOf($to, $first, [StringComparison]::Ordinal) - $first) + $to
}
$smoke = (Cut-Once 'bool SmokeRaysAsked(uint32_t frame) const {' '}') + "`nbool Asks() {`n  " + (Cut-Once 'const bool smoke_rays = ' ';') + "`n  " + (Cut-Once 'if (smoke_rays) {' "`n      }") + "`n  return smoke_rays;`n}`n"
[IO.File]::WriteAllText((Join-Path $testBuild 'helper_smoke.hpp'), (Edit-Lines $smoke 'rt_d3d12.hpp smoke'), $utf8)
$kernels = Cut-Once 'PT_KERNELS = {{' '}};'
$codes = [regex]::Matches($kernels, '\bRT_PT_\w+') | ForEach-Object { $_.Value } | Sort-Object -Unique | ForEach-Object { "constexpr uint8_t $_[1] = {};" }
$build = [IO.File]::ReadAllText((Join-Path $twattila 'dlaa_helper\build.ps1'))
$traced = @([regex]::Matches($build, "@\('rt_pt_\w+', '[^']*', '(rt_pt_\w+)', \`$(true|false)\)") | ForEach-Object { "{`"$($_.Groups[1].Value)`", $($_.Groups[2].Value)}" })
$bodies = [regex]::Match($build, 'foreach \(\$pass in @\((@\(.*\))\)\) \{').Groups[1].Value
$traced += @([regex]::Matches($bodies, "@\('(rt_pt_\w+)', '(\w*)', \`$(true|false)\)") | ForEach-Object { "{`"$($_.Groups[1].Value)$(if ($_.Groups[2].Value) { '_matched' })_bodies`", $($_.Groups[3].Value)}" })
$rows = ([regex]::Matches($kernels, '\{\.stem = ')).Count
[IO.File]::WriteAllText((Join-Path $testBuild 'helper_kernels.hpp'), "#define RENODX_PT_REUSE_TESTS 1`n$($codes -join "`n")`n// Made by each call: a planted fault is chosen while the program runs.`nstatic std::array<UnifiedKernel, $rows> PtKernels() {`n  const std::array<UnifiedKernel, $rows> $(Edit-Lines $kernels 'rt_d3d12.hpp kernels')`n  return PT_KERNELS;`n}`ninline const std::map<std::string_view, bool> TRACED = {$($traced -join ', ')};`n", $utf8)
# The line that says when the haze's row is not grey.
$first = $addon.IndexOf('.key = "RayTracedReflectionFog",', [StringComparison]::Ordinal)
$first = if ($first -lt 0) { -1 } else { $addon.IndexOf('return ', $addon.IndexOf('.is_enabled = [] { ', $first, [StringComparison]::Ordinal), [StringComparison]::Ordinal) }
if ($first -lt 0) { throw 'addon.cpp: the haze''s row not found' }
[IO.File]::WriteAllText((Join-Path $testBuild 'attila64_haze_row.hpp'), (Edit-Lines $addon.Substring($first, $addon.IndexOf(';', $first) - $first + 1) 'addon.cpp haze'), $utf8)
$list = ($mutants | ForEach-Object { "X($($_.N), $($_.Gate), `"$($_.What)`", $(([bool]$_.AttilaOnly).ToString().ToLower()))" }) -join ' '
[IO.File]::WriteAllText((Join-Path $testBuild 'mutants.hpp'), "#pragma once`ninline int tw_unified_mutant = 0;`ninline bool tw_more_options_open = false;`n#define UNIFIED_MUTANTS(X) $list`ninline constexpr int ATTILA64_REVISIONS[] = {$($numbers -join ', ')};`n", $utf8)

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
foreach ($program in @{ Name = 'unified_paths'; Form = @() }, @{ Name = 'unified_paths_attila64'; Form = @('/DRENODX_TW_TRACED_GI_FORM', '/DRT_LIGHT_LIST=1') }) {
  $form = $program.Form
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @form --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /FImutants.hpp /I $testBuild /I "$testBuild\copies" /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:"$($program.Name).exe" /Fo:"$($program.Name).obj" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "ReSTIR PT request test compile failed: $($program.Name)" }
}
if ($BuildOnly) { return }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_unified_paths (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
try {
  $wrong = @()
  foreach ($name in 'unified_paths', 'unified_paths_attila64') {
    "== $name"
    & (Join-Path $testBuild "$name.exe")
    if ($LASTEXITCODE -ne 0) { $wrong += $name }
  }
  if ($wrong.Count -ne 0) { throw "ReSTIR PT request test failed: $($wrong -join ', ')" }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
