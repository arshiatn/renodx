# Path-Traced (ReSTIR PT)'s requests and rows, the add-on half (tests.cpp, R-2411), amd64.
# Needs a twattila build's include folder (the add-on's embedded shaders): -Include, by default build\twattila.include.
# The headers it tests are copied with each mutant's line edited in place (found exactly once, else the run stops): the line as
# it ships unless tw_unified_mutant names that mutant, so one program holds them all.
# Two programs: unified_paths.exe as the other games share the headers, unified_paths_attila64.exe with RENODX_TW_TRACED_GI_FORM and RT_LIGHT_LIST; in
# the second addon.cpp's own chain of 64-bit settings revisions runs, cut out of the file (attila64_revisions.hpp),
# and its lines of the traced light's strength (attila64_strength.hpp).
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
  @{ N = 1; Gate = 0; File = 'rt_core.hpp'; What = 'the route left out'; Anchor = '(dlaa_bridge::RT_DI_UNIFIED | dlaa_bridge::RT_DI_UNIFIED_RR)'
     Edit = '(dlaa_bridge::RT_DI_UNIFIED | (tw_unified_mutant != 1 ? dlaa_bridge::RT_DI_UNIFIED_RR : 0u))' },
  @{ N = 2; Gate = 0; File = 'rt_core.hpp'; What = 'a cut told only with the mode or the torches'; Anchor = '| (camera_cut::untold_cut'
     Edit = '| ((di_ask || unified_ask || tw_unified_mutant != 2) && camera_cut::untold_cut' },
  @{ N = 3; Gate = 2; File = 'rt_core.hpp'; What = 'the 150 frames left in'; Anchor = '(runtime.path_frames >= PATH_AMBIENT_FRAMES || sky_starts);'
     Edit = '(runtime.path_frames >= PATH_AMBIENT_FRAMES || (sky_starts && tw_unified_mutant != 3));' },
  @{ N = 4; Gate = 2; File = 'rt_core.hpp'; What = 'the sky without the game''s cube'; Anchor = '(runtime.settings.path_kept_cube || runtime.settings.unified)'
     Edit = '(runtime.settings.path_kept_cube || (tw_unified_mutant == 28 ? sky_given : (runtime.settings.unified && tw_unified_mutant != 4)))' },
  @{ N = 5; Gate = 2; File = 'rt_core.hpp'; What = 'the sky in the first frame'; Anchor = '(runtime.sun_frame == runtime.frame && shows_last)'
     Edit = '(runtime.sun_frame == runtime.frame && (shows_last || tw_unified_mutant == 5))' },
  @{ N = 6; Gate = 2; File = 'rt_core.hpp'; What = 'after a gap the sky on top of the game''s'; Anchor = '(runtime.path_ambient_on && runtime.path_frames != 0)'
     Edit = '(runtime.path_ambient_on && (runtime.path_frames != 0 || tw_unified_mutant == 6))' },
  @{ N = 7; Gate = 2; File = 'rt_core.hpp'; What = 'the bounce asks without its frame''s trace'; Anchor = '| ((runtime.unified_ask_frame == runtime.frame || bounce_pt_ask)'
     Edit = '| ((runtime.unified_ask_frame == runtime.frame || bounce_pt_ask || tw_unified_mutant == 7)' },
  @{ N = 8; Gate = 2; File = 'rt_core.hpp'; What = 'asked without Ray Reconstruction running'
     Anchor = 'runtime.settings.path_tracing && dlaa_bridge::bridge.reconstructing && !dlaa_bridge::bridge.nrd_ask_bounce;'
     Edit = 'runtime.settings.path_tracing && (dlaa_bridge::bridge.reconstructing || tw_unified_mutant == 8) && !dlaa_bridge::bridge.nrd_ask_bounce;' },
  @{ N = 9; Gate = 2; File = 'rt_core.hpp'; What = 'the quality left out'; Anchor = '(runtime.settings.unified_quality <<'
     Edit = '((tw_unified_mutant == 9 ? 0u : runtime.settings.unified_quality) <<' },
  @{ N = 10; Gate = 1; File = 'rt_scene.hpp'; What = 'the bounce''s torch light left as set'; Anchor = '!TorchDiOn(sliders, ray_reconstruction) && !restir_pt,'
     Edit = '!TorchDiOn(sliders, ray_reconstruction) && (!restir_pt || tw_unified_mutant == 10),' },
  @{ N = 11; Gate = 1; File = 'rt_scene.hpp'; What = 'the bounce''s torch shadows left as set'; Anchor = 'sliders.light_ratio != 0.f && !restir_pt,'
     Edit = 'sliders.light_ratio != 0.f && (!restir_pt || tw_unified_mutant == 11),' },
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
  # Gate 23: lines Attila 64 has not.
  @{ N = 22; Gate = 23; File = 'graphics_page.hpp'; What = 'ReSTIR PT taken for leaving the paths'; Anchor = '== AO_PATHS && method < GI_FIRST_PATHS;'
     Edit = '== AO_PATHS && (tw_unified_mutant == 22 ? method != GI_PATHS : method < GI_FIRST_PATHS);' },
  @{ N = 23; Gate = 23; File = 'graphics_page.hpp'; What = 'another ambient occlusion method keeps ReSTIR PT'; Anchor = 'if (b.unified && method != AO_PATHS)'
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
  @{ N = 66; Gate = 5; File = 'rt_core.hpp'; What = 'SHaRC''s cache filled for nobody'; Anchor = '(runtime.settings.reflections || !runtime.unified_runs)'
     Edit = '(runtime.settings.reflections || !runtime.unified_runs || tw_unified_mutant == 66)' },
  @{ N = 30; Gate = 21; File = 'graphics_page.hpp'; What = 'Steady Bounce Light without its own greying'; Anchor = 'return feature_settings::Upscaling(*b.aa) && not_unified();'
     Edit = 'return (feature_settings::Upscaling(*b.aa) || tw_unified_mutant == 30) && not_unified();' },
  @{ N = 31; Gate = 7; File = 'rt_scene.hpp'; What = 'reordering greyed by a row that does not run'; Anchor = '!SettingsOf(*sliders, *aa, 1.f).path_short_range'
     Edit = '(tw_unified_mutant == 31 ? sliders->path_short_range == 0.f : !SettingsOf(*sliders, *aa, 1.f).path_short_range)' },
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
     Edit = '((runtime.settings.reuse_balanced == 2 && tw_unified_mutant != 34) ? dlaa_bridge::RT_PATH_REUSE_BALANCED_RAYTRACED' },
  @{ N = 35; Gate = 10; File = 'rt_core.hpp'; What = 'real water asked at the game''s mirror'; Anchor = '(runtime.settings.river_real_water ? dlaa_bridge::RT_SCENE_RIVER_REAL_WATER'
     Edit = '((runtime.settings.river_real_water || tw_unified_mutant == 35) ? dlaa_bridge::RT_SCENE_RIVER_REAL_WATER' },
  @{ N = 36; Gate = 10; File = 'graphics_page.hpp'; What = 'the river row with a helper that does not read it'; Anchor = 'if (b.river_mirror) {'
     Edit = 'if (b.river_mirror || tw_unified_mutant == 36) {' },
  @{ N = 37; Gate = 10; File = 'rt_scene.hpp'; What = 'the river row without effect'; Anchor = '.river_real_water = sliders.river_mirror != 0.f,'
     Edit = '.river_real_water = sliders.river_mirror != 0.f && tw_unified_mutant != 37,' },
  @{ N = 38; Gate = 10; File = 'rt_core.hpp'; What = 'a neighbour''s bit raised with the river''s'; Anchor = 'tw_unified_mutant == 35) ? dlaa_bridge::RT_SCENE_RIVER_REAL_WATER'
     Edit = 'tw_unified_mutant == 35) ? (tw_unified_mutant == 38 ? 4096u : 0u) | dlaa_bridge::RT_SCENE_RIVER_REAL_WATER' },
  @{ N = 39; Gate = 10; File = 'graphics_page.hpp'; What = 'the river row''s names swapped'; Anchor = '.labels = {"Game''s (15%)", "Real Water (2%)"},'
     Edit = '.labels = (tw_unified_mutant == 39 ? std::vector<std::string>{"Real Water (2%)", "Game''s (15%)"} : std::vector<std::string>{"Game''s (15%)", "Real Water (2%)"}),' },
  @{ N = 40; Gate = 10; File = 'graphics_page.hpp'; What = 'the river row at another slider'; Anchor = '.binding = &b.rt->river_mirror,'
     Edit = '.binding = (tw_unified_mutant == 40 ? &b.rt->sharc : &b.rt->river_mirror),' },
  @{ N = 41; Gate = 11; File = 'rt_scene.hpp'; What = 'NVIDIA Reach clickable at Half Resolution'; Anchor = '&& sliders->ambient_quarter != 2.f && '
     Edit = '&& (sliders->ambient_quarter != 2.f || tw_unified_mutant == 41) && ' },
  @{ N = 42; Gate = 11; File = 'rt_scene.hpp'; What = 'NVIDIA Reach clickable with Faster AO'; Anchor = 'sliders->faster_ao == 0.f'
     Edit = '(sliders->faster_ao == 0.f || tw_unified_mutant == 42)' },
  @{ N = 53; Gate = 12; File = 'rt_core.hpp'; What = 'the samples shared under Ray Reconstruction'; Anchor = '(shares ? dlaa_bridge::RT_PATH_REUSE : 0u)'
     Edit = '((shares || tw_unified_mutant == 53) ? dlaa_bridge::RT_PATH_REUSE : 0u)' },
  @{ N = 44; Gate = 12; File = 'rt_core.hpp'; What = 'nothing shared without Ray Reconstruction'
     Anchor = 'return !reconstructed || unified || settings.lights_in_bounce || settings.light_ratio || (settings.reflections && settings.reflection_reuse);'
     Edit = 'return (!reconstructed && tw_unified_mutant != 44) || (unified && tw_unified_mutant != 45) || (settings.lights_in_bounce && tw_unified_mutant != 46) || (settings.light_ratio && tw_unified_mutant != 47) || ((settings.reflections || tw_unified_mutant == 49) && settings.reflection_reuse && tw_unified_mutant != 48);' },
  # 45 to 49: their edit is mutant 44's line.
  @{ N = 45; Gate = 12; File = 'rt_core.hpp'; What = 'ReSTIR PT without its reuse'; Anchor = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {'
     Edit = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {' },
  @{ N = 46; Gate = 12; File = 'rt_core.hpp'; What = 'the torches in the bounce without the shared samples'; Anchor = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {'
     Edit = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {' },
  @{ N = 47; Gate = 12; File = 'rt_core.hpp'; What = 'the torches'' shadows without them'; Anchor = 'inline bool SharesSamples(const Settings& settings, bool reconstructed, bool unified) {'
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
  # Gates 13, 14 and 16: Attila 64's program alone; 15: the other games'.
  @{ N = 55; Gate = 16; File = 'rt_core.hpp'; What = 'the row''s own sky rays with nothing shared'; Anchor = 'own_sky_rays = runtime.settings.path_sky_apart && shares;'
     Edit = 'own_sky_rays = runtime.settings.path_sky_apart && (shares || tw_unified_mutant == 55);' },
  @{ N = 56; Gate = 13; File = 'rt_scene.hpp'; What = 'the cache''s row at the other games'' default'; Anchor = '.default_value = SHARC_DEFAULT,'
     Edit = '.default_value = (tw_unified_mutant == 56 ? 0.f : SHARC_DEFAULT),' },
  @{ N = 57; Gate = 13; File = 'rt_scene.hpp'; What = 'the ambient rays'' row at the other games'' default'; Anchor = '.default_value = AMBIENT_RAYS_DEFAULT,'
     Edit = '.default_value = (tw_unified_mutant == 57 ? 2.f : AMBIENT_RAYS_DEFAULT),' },
  @{ N = 58; Gate = 13; File = 'rt_scene.hpp'; What = 'the slider starts with the cache off'; Anchor = 'float sharc = SHARC_DEFAULT;'
     Edit = 'float sharc = (tw_unified_mutant == 58 ? 0.f : SHARC_DEFAULT);' },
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
  # 71 is also T15's way to the words before the cure.
  @{ N = 71; Gate = 17; File = 'rt_scene.hpp'; What = 'the torches only with Ray-Traced Shadows'; Anchor = '(PATH_TORCHES_ALONE && settings.path_tracing && settings.path_torch_light)'
     Edit = '(tw_unified_mutant != 71 && PATH_TORCHES_ALONE && settings.path_tracing && settings.path_torch_light)' },
  @{ N = 72; Gate = 17; File = 'rt_core.hpp'; What = 'the torches read, their list thrown away'; Anchor = '(settings.local_lights ? settings.all_lights : settings.lights_collected);'
     Edit = '(settings.local_lights ? settings.all_lights : (settings.lights_collected && tw_unified_mutant != 72));' },
  # Gates 19 and 20: Attila 64's program alone. 80, 83, 84: the sky's rule; 81, 82, 85 to 87: who reads it (WIRING).
  @{ N = 80; Gate = 19; File = 'rt_core.hpp'; What = 'the 150 frames left in but for ReSTIR PT'; Anchor = 'const bool sky_given = runtime.settings.path_ambient;'
     Edit = 'const bool sky_given = (tw_unified_mutant == 80 ? UnifiedAsked() : runtime.settings.path_ambient);' },
  @{ N = 81; Gate = 19; File = 'rt_scene.hpp'; What = 'Rays keeps the game''s flat ambient'; Anchor = 'return PathsTraced(sliders);'
     Edit = 'return tw_unified_mutant == 81 ? sliders.light_bounce == 2.f : PathsTraced(sliders);' },
  @{ N = 82; Gate = 19; File = 'rt_scene.hpp'; What = 'the sky without the game''s cube'; Anchor = '.path_kept_cube = true,'
     Edit = '.path_kept_cube = (tw_unified_mutant != 82),' },
  @{ N = 83; Gate = 19; File = 'rt_core.hpp'; What = 'the game''s ambient kept beside the sky'; Anchor = 'runtime.paths_replace = runtime.path_ambient_on && !hold;'
     Edit = 'runtime.paths_replace = runtime.path_ambient_on && (!hold || tw_unified_mutant == 84) && tw_unified_mutant != 83;' },
  # 84's edit is mutant 83's line.
  @{ N = 84; Gate = 19; File = 'rt_core.hpp'; What = 'the game''s ambient out before the sky is on screen'; Anchor = '(!hold || tw_unified_mutant == 84)'
     Edit = '(!hold || tw_unified_mutant == 84)' },
  @{ N = 85; Gate = 19; File = 'rt_scene.hpp'; What = 'the player''s ambient occlusion on top of the sky'; Anchor = '.ambient_occlusion = sliders.ambient_occlusion != 0.f && dlaa && !path_ambient,'
     Edit = '.ambient_occlusion = sliders.ambient_occlusion != 0.f && dlaa && (!path_ambient || tw_unified_mutant == 85),' },
  @{ N = 86; Gate = 20; File = 'graphics_page.hpp'; What = 'the slider clickable while nothing reads it'; Anchor = 'return AoMethodOf(b) != AO_PATHS; };'
     Edit = 'return AoMethodOf(b) != AO_PATHS || tw_unified_mutant == 86; };' },
  @{ N = 87; Gate = 20; File = 'graphics_page.hpp'; What = 'the slider greyed where no ray runs'; Anchor = 'if (brings_sky && feature_settings::Upscaling(*b.aa) && !screen_space_shadows::AmbientNotAsExpected()) return AO_PATHS;'
     Edit = 'if (brings_sky && (feature_settings::Upscaling(*b.aa) || tw_unified_mutant == 87) && (!screen_space_shadows::AmbientNotAsExpected() || tw_unified_mutant == 88)) return AO_PATHS;' },
  # 88's edit is mutant 87's line.
  @{ N = 88; Gate = 20; File = 'graphics_page.hpp'; What = 'the slider greyed where the game''s ambient stays'; Anchor = '(!screen_space_shadows::AmbientNotAsExpected() || tw_unified_mutant == 88)'
     Edit = '(!screen_space_shadows::AmbientNotAsExpected() || tw_unified_mutant == 88)' },
  @{ N = 89; Gate = 20; File = 'addon.cpp strength'; What = 'a saved Strength on the traced light'; Anchor = 'bounce_sliders.strength = 1.f;'
     Edit = 'bounce_sliders.strength = (tw_unified_mutant == 89 ? bounce_sliders.strength : 1.f);' },
  # Gate 22: 91 to 94 say something in Attila 64's program alone (AttilaOnly).
  @{ N = 91; Gate = 22; AttilaOnly = $true; File = 'rt_core.hpp'; What = 'the one ray''s samples shared for NRD'; Anchor = 'const bool shares = !runtime.settings.path_one_ray'
     Edit = 'const bool shares = (!runtime.settings.path_one_ray || tw_unified_mutant == 91)' },
  @{ N = 92; Gate = 22; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'a saved ReSTIR PT starts under Rays'; Anchor = 'const bool unified = sliders.light_bounce == 2.f &&'
     Edit = 'const bool unified = (sliders.light_bounce == 2.f || tw_unified_mutant == 92) &&' },
  @{ N = 93; Gate = 22; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'Path Tracing''s Bounces sent for the one ray'; Anchor = '(one_ray ? 0u : '
     Edit = '((one_ray && tw_unified_mutant != 93) ? 0u : ' },
  @{ N = 94; Gate = 22; AttilaOnly = $true; File = 'rt_scene.hpp'; What = 'no lamp at the one ray''s hit'; Anchor = '.path_torch_light = sliders.path_torch_light != 0.f || one_ray,'
     Edit = '.path_torch_light = sliders.path_torch_light != 0.f || (one_ray && tw_unified_mutant != 94),' },
  @{ N = 95; Gate = 6; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'an ambient occlusion method ends the saved ReSTIR PT'; Anchor = "  Values values;`n#else"
     Edit = "  Values values;`n  if (tw_unified_mutant == 95 && b.unified && method != AO_PATHS) values.emplace_back(`"PathTracedUnified`", 0.f);`n#else" },
  @{ N = 96; Gate = 20; AttilaOnly = $true; File = 'graphics_page.hpp'; What = 'Own Sky Rays shown under Rays'; Anchor = 'AoMethodOf(b) == AO_PATHS && path_gi();'
     Edit = 'AoMethodOf(b) == AO_PATHS && (path_gi() || tw_unified_mutant == 96);' },
  # Gates 24 and 25: Attila 64's program alone. 97: who reads the list (WIRING).
  @{ N = 97; Gate = 24; File = 'rt_core.hpp'; What = 'the torches'' list goes out as the smoke''s'; Anchor = '.lights_for_smoke = !ListedWhole(runtime.settings),'
     Edit = '.lights_for_smoke = (tw_unified_mutant == 97 ? !runtime.settings.all_lights : !ListedWhole(runtime.settings)),' },
  @{ N = 98; Gate = 24; File = 'rt_scene.hpp'; What = 'the row Half stays Half'; Anchor = 'RayTracedLightBouncePerPixel(aa->ray_reconstruction) || settings.bounce_pt_full);'
     Edit = 'RayTracedLightBouncePerPixel(aa->ray_reconstruction) || (settings.bounce_pt_full && tw_unified_mutant != 98));' },
  @{ N = 99; Gate = 24; File = 'rt_core.hpp'; What = 'its sky by rays of its own'; Anchor = '&& !bounce_pt && (own_sky_rays'
     Edit = '&& (!bounce_pt || tw_unified_mutant == 99) && (own_sky_rays' },
  @{ N = 100; Gate = 24; File = 'rt_scene.hpp'; What = 'the row runs under Ray Reconstruction'; Anchor = 'sliders.bounce_pt == 1.f && sliders.denoiser != 0.f && !ray_reconstruction)'
     Edit = 'sliders.bounce_pt == 1.f && sliders.denoiser != 0.f && (!ray_reconstruction || tw_unified_mutant == 100))' },
  @{ N = 151; Gate = 24; File = 'rt_core.hpp'; What = 'ReSTIR PT announced only behind its first bounce'; Anchor = '(runtime.settings.bounce_pt ? dlaa_bridge::RT_DI_UNIFIED_EXPECTED : 0u)'
     Edit = '((runtime.settings.bounce_pt && (tw_unified_mutant != 151 || runtime.bounce_pt_ask_frame != UINT64_MAX)) ? dlaa_bridge::RT_DI_UNIFIED_EXPECTED : 0u)' },
  @{ N = 101; Gate = 25; File = 'rt_scene.hpp'; What = 'no way back'; Anchor = 'bounce_pt && internal::bounce_pt_full.load(std::memory_order_relaxed);'
     Edit = 'bounce_pt && (internal::bounce_pt_full.load(std::memory_order_relaxed) || tw_unified_mutant == 101);' },
  @{ N = 102; Gate = 25; File = 'rt_core.hpp'; What = 'room again, and nobody asks'; Anchor = '} else if (runtime.bounce_pt_short && !runtime.unified_no_room) {'
     Edit = '} else if (runtime.bounce_pt_short && !runtime.unified_no_room && tw_unified_mutant != 102) {' },
  @{ N = 103; Gate = 25; File = 'rt_core.hpp'; What = 'refused by time taken for want of room'; Anchor = 'runtime.bounce_pt_short = runtime.unified_no_room;'
     Edit = 'runtime.bounce_pt_short = runtime.unified_no_room || tw_unified_mutant == 103;' },
  # 142 to 145: unified_nrd_1225's.
  @{ N = 146; Gate = 25; File = 'rt_core.hpp'; What = 'a menu''s time taken for the helper''s'; Anchor = '} else if (now - runtime.bounce_pt_tick > 1000) {'
     Edit = '} else if (now - runtime.bounce_pt_tick > 1000 && tw_unified_mutant != 146) {' },
  # Gate 26: Attila 64's program alone.
  @{ N = 104; Gate = 26; File = 'rt_core.hpp'; What = 'once asked, asked under every denoiser'; Anchor = '((counts && runtime.settings.bounce_pt) ? runtime.frame : UINT64_MAX);'
     Edit = '((counts && (runtime.settings.bounce_pt || (tw_unified_mutant == 104 && runtime.bounce_pt_ask_frame != UINT64_MAX))) ? runtime.frame : UINT64_MAX);' },
  # 110 to 112: the row ReSTIR PT with NRD (113 to 115: kept for its default).
  @{ N = 110; Gate = 5; File = 'rt_core.hpp'; What = 'the page silent about the Light Bounce alone'; Anchor = '&& !asked(runtime.bounce_pt_ask_frame)) return'
     Edit = '&& (!asked(runtime.bounce_pt_ask_frame) || tw_unified_mutant == 110)) return' },
  @{ N = 111; Gate = 7; File = 'graphics_page.hpp'; What = 'ReSTIR GI''s rows shown while ReSTIR PT runs with NRD'; Anchor = 'return unified_on() || rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).bounce_pt_full; };'
     Edit = 'return unified_on() || (tw_unified_mutant == 112 ? rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).bounce_pt : (tw_unified_mutant != 111 && rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).bounce_pt_full)); };' },
  # 112's edit is mutant 111's line.
  @{ N = 112; Gate = 7; File = 'graphics_page.hpp'; What = 'its rows kept after a refusal'; Anchor = '(tw_unified_mutant == 112 ? '
     Edit = '(tw_unified_mutant == 112 ? ' },
  @{ N = 141; Gate = 7; File = 'graphics_page.hpp'; What = 'Path Tracing Quality gone after a refusal'; Anchor = 'return unified_on() || bounce_asks(); }'
     Edit = 'return unified_on() || (bounce_asks() && (tw_unified_mutant != 141 || rt_scene::internal::bounce_pt_full.load())); }' }
)
$utf8 = New-Object System.Text.UTF8Encoding $false
function Edit-Lines([string]$text, [string]$file) {
  foreach ($mutant in $mutants) {
    if ($mutant.File -ne $file) { continue }
    $count = ([regex]::Matches($text, [regex]::Escape($mutant.Anchor))).Count
    if ($count -ne 1) { throw "mutant $($mutant.N): its line in $file found $count times (want 1): $($mutant.Anchor)" }
    $text = $text.Replace($mutant.Anchor, $mutant.Edit)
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
$last = $addon.IndexOf("  }`n`n  renodx::utils::settings::Use(DLL_PROCESS_ATTACH", [StringComparison]::Ordinal)
if ($first -lt 0 -or $last -le $first) { throw 'addon.cpp: the chain of Attila64SettingsRevision not found' }
$chain = $addon.Substring($first, $last - $first)
$numbers = [regex]::Matches($chain, 'ClearSavedRows\((\d+), \{[^}]*\}, "Attila64SettingsRevision"|"Attila64SettingsRevision", (\d+)\);') | ForEach-Object { $_.Groups[1].Value + $_.Groups[2].Value }
[IO.File]::WriteAllText((Join-Path $testBuild 'attila64_revisions.hpp'), (Edit-Lines $chain 'addon.cpp'), $utf8)
# The lines that give the traced light its strength, and the one that hands it on.
$first = $addon.IndexOf('  if (bounce_sliders.strength > 0.f && ', [StringComparison]::Ordinal)
$last = if ($first -lt 0) { -1 } else { $addon.IndexOf("`n  }`n", $first, [StringComparison]::Ordinal) }
if ($last -lt 0 -or -not $addon.Substring($last).StartsWith("`n  }`n#endif`n  twattila::light_bounce::Update(swapchain, bounce_sliders);", [StringComparison]::Ordinal)) { throw 'addon.cpp: the strength of the traced light not found' }
[IO.File]::WriteAllText((Join-Path $testBuild 'attila64_strength.hpp'), (Edit-Lines $addon.Substring($first, $last - $first + 5) 'addon.cpp strength'), $utf8)
$list = ($mutants | ForEach-Object { "X($($_.N), $($_.Gate), `"$($_.What)`", $(([bool]$_.AttilaOnly).ToString().ToLower()))" }) -join ' '
[IO.File]::WriteAllText((Join-Path $testBuild 'mutants.hpp'), "#pragma once`ninline int tw_unified_mutant = 0;`n#define UNIFIED_MUTANTS(X) $list`ninline constexpr int ATTILA64_REVISIONS[] = {$($numbers -join ', ')};`n", $utf8)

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
