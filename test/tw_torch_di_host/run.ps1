# Path-Traced Torch Light's host half (tests.cpp): the light draws' callbacks, the asks and what is bound, frame by frame, amd64.
# Needs a twattila build's include folder (the add-on's embedded shaders): -Include, by default build\twattila.include.
# -External: a checkout's external folder (a worktree's submodules can be empty). -BuildOnly: compile, do not run.
# -OutDir: the program's folder (two runs beside each other); -Out: the same, its older name.
# The headers it tests are copied with each mutant's line edited in place (found exactly once, else the run stops): the line as
# it ships unless tw_host_mutant names that mutant, so one program holds them all.
# The run is on the GPU, under a shared ticket of tools\tw's GPU lock (-NoLock: the caller already holds it), never on the
# software device.
param([string]$Include = '', [string]$External = '', [switch]$NoLock, [switch]$BuildOnly, [Alias('Out')][string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($External -eq '') { $External = Join-Path $repairRoot 'external' }
$twattila = Join-Path $repairRoot 'src\games\twattila'
# Test programs only in the maintainer's excluded folder, one a worktree; -OutDir: another folder there, so that two runs of one tree do not meet.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_torch_di_host'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
if ($OutDir -ne '') { $testBuild = $OutDir }
$copies = Join-Path $testBuild 'copies\src\games\twattila'
New-Item -ItemType Directory -Force -Path $copies | Out-Null

# N: the mutant's number; Gate: the index in tests.cpp's GATES that has to fail; $n in Edit: the line as it ships unless mutant n runs.
$mutants = @(
  @{ N = 1; Gate = 13; File = 'anti_aliasing.hpp'; What = 'a copy over the game''s depth copy not seen'
     Anchor = '} else if (dest.handle == depth_copy.load(std::memory_order_relaxed)) {'
     Edit = '} else if (dest.handle == depth_copy.load(std::memory_order_relaxed) && tw_host_mutant != 1) {' },
  @{ N = 2; Gate = 0; File = 'anti_aliasing.hpp'; What = 'any texture taken for the depth copy'
     Anchor = 'if (copy == nullptr || reinterpret_cast<uintptr_t>(copy) != internal::depth_copy.load(std::memory_order_relaxed)) return nullptr;'
     Edit = 'if (copy == nullptr || (reinterpret_cast<uintptr_t>(copy) != internal::depth_copy.load(std::memory_order_relaxed) && tw_host_mutant != 2)) return nullptr;' },
  @{ N = 3; Gate = 6; File = 'rt_core.hpp'; What = 'b9 without the DI bit'; Anchor = '((di_ask ? 2u : 0u) |'
     Edit = '(((di_ask && tw_host_mutant != 3) ? 2u : 0u) |' },
  @{ N = 5; Gate = 2; File = 'rt_core.hpp'; What = 'the trace request without the flag'; Anchor = '.di_flags = ((di_ask || sun_ask || last_torch) ? (dlaa_bridge::RT_DI_LIGHTS |'
     Edit = '.di_flags = ((((di_ask || sun_ask) && tw_host_mutant != 5) || last_torch) ? (dlaa_bridge::RT_DI_LIGHTS |' },
  @{ N = 6; Gate = 5; File = 'rt_core.hpp'; What = 'a refused trace counted as asked'; Anchor = 'runtime.di_frame = ((counts && di_ask) ?'
     Edit = 'runtime.di_frame = (((counts || tw_host_mutant == 6) && di_ask) ?' },
  @{ N = 7; Gate = 3; File = 'rt_core.hpp'; What = 'the later light draws of a refused frame bound'
     Anchor = 'const bool given_back = runtime.lights_back_frame == runtime.frame;'
     Edit = 'const bool given_back = runtime.lights_back_frame == runtime.frame && tw_host_mutant != 7;' },
  @{ N = 8; Gate = 4; File = 'rt_core.hpp'; What = 'the refused draw''s mask left bound'
     Anchor = "    if (at_light_draw) {`n      UnbindLocalLights(native);"
     Edit = "    if (at_light_draw) {`n      if (tw_host_mutant != 8) UnbindLocalLights(native);" },
  @{ N = 9; Gate = 4; File = 'rt_core.hpp'; What = 'the refused frame not noted'; Anchor = '    runtime.lights_back_frame = runtime.frame;'
     Edit = '    if (tw_host_mutant != 9) runtime.lights_back_frame = runtime.frame;' },
  @{ N = 10; Gate = 9; File = 'rt_core.hpp'; What = 'a feature ended after the ask: the lights not given back'; Anchor = 'bool lights_back = asked;'
     Edit = 'bool lights_back = asked && tw_host_mutant != 10;' },
  @{ N = 11; Gate = 9; File = 'rt_core.hpp'; What = 'a feature ended after the ask: the draw left alone'; Anchor = 'if (!on && !asked) return false;'
     Edit = 'if (!on && (!asked || tw_host_mutant == 11)) return false;' },
  @{ N = 12; Gate = 12; File = 'rt_core.hpp'; What = 'a deferred context taken'
     Anchor = "auto* native = internal::NativeContext(cmd_list);`n  if (native == nullptr) return on;"
     Edit = "auto* native = (tw_host_mutant == 12) ? reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native()) : internal::NativeContext(cmd_list);`n  if (native == nullptr) return on;" },
  @{ N = 13; Gate = 2; File = 'rt_core.hpp'; What = 'the trace''s depth not handed on'; Anchor = 'light, runtime.trace_depth.Get(),'
     Edit = 'light, (tw_host_mutant == 13 ? nullptr : runtime.trace_depth.Get()),' },
  @{ N = 14; Gate = 2; File = 'torch_di_host.hpp'; What = 'the copy named its own source'; Anchor = '.stencil_copy_of = anti_aliasing::DepthCopySource(trace_depth)'
     Edit = '.stencil_copy_of = (tw_host_mutant == 14 ? trace_depth : anti_aliasing::DepthCopySource(trace_depth))' },
  @{ N = 15; Gate = 10; File = 'torch_di_host.hpp'; What = 'off: the light draws'' state kept'; Anchor = 'if (internal::state.objects.device != nullptr) {'
     Edit = 'if (internal::state.objects.device != nullptr && tw_host_mutant != 15) {' },
  @{ N = 16; Gate = 11; File = 'torch_di_host.hpp'; What = 'another device''s end taken for ours'; Anchor = 'if (internal::state.objects.device == native) {'
     Edit = 'if (internal::state.objects.device == native || tw_host_mutant == 16) {' },
  @{ N = 17; Gate = 11; File = 'torch_di_host.hpp'; What = 'another API''s device end taken for ours'
     Anchor = 'if (device->get_api() != reshade::api::device_api::d3d11) return;'
     Edit = 'if (device->get_api() != reshade::api::device_api::d3d11 && tw_host_mutant != 17) return;' },
  @{ N = 18; Gate = 2; File = 'torch_di_host.hpp'; What = 'a request without an ask'; Anchor = '.asked = asked,'; Edit = '.asked = asked || tw_host_mutant == 18,' },
  @{ N = 19; Gate = 7; File = 'torch_di_host.hpp'; What = 'any view taken for the main one'; Anchor = 'draw.main_view = frame_history::MainViewport(native);'
     Edit = 'draw.main_view = frame_history::MainViewport(native) || tw_host_mutant == 19;' },
  @{ N = 20; Gate = 8; File = 'torch_di_host.hpp'; What = 'an ask after a low-detail draw'; Anchor = "(logged once).`");`n      }`n      return false;"
     Edit = "(logged once).`");`n      }`n      return tw_host_mutant == 20;" },
  @{ N = 21; Gate = 2; File = 'torch_di_host.hpp'; What = 'the request''s width the height'; Anchor = '.width = draw.render_width, .height'
     Edit = '.width = (tw_host_mutant == 21 ? draw.render_height : draw.render_width), .height' },
  @{ N = 22; Gate = 2; File = 'torch_di_host.hpp'; What = 'the light request without its flag'; Anchor = '.di_flags = di_flags}'
     Edit = '.di_flags = (tw_host_mutant == 22 ? 0u : di_flags)}' },
  @{ N = 23; Gate = 2; File = 'torch_di_host.hpp'; What = 'the light request of another frame'; Anchor = '{.frame = static_cast<uint32_t>(draw.frame),'
     Edit = '{.frame = static_cast<uint32_t>(draw.frame) + (tw_host_mutant == 23 ? 1u : 0u),' },
  @{ N = 24; Gate = 2; File = 'torch_di_host.hpp'; What = 'the draw''s shader not named'; Anchor = 'draw.shader_hash = shader_hash;'
     Edit = 'draw.shader_hash = (tw_host_mutant == 24 ? 0u : shader_hash);' },
  @{ N = 25; Gate = 10; File = 'rt_core.hpp'; What = 'an ask with the row off'; Anchor = 'di_ask = (count != 0 || (torch_real && listed)) && runtime.settings.torch_di &&'
     Edit = 'di_ask = (count != 0 || (torch_real && listed && tw_host_mutant != 43)) && (runtime.settings.torch_di || tw_host_mutant == 25) &&' },
  @{ N = 26; Gate = 10; File = 'rt_core.hpp'; What = 'an ask without Ray Reconstruction'
     Anchor = "TorchesDenoised() && dlaa_bridge::bridge.options.torch_di`n             && host.torch_di_ask"
     Edit = "(TorchesDenoised() || tw_host_mutant == 26) && (dlaa_bridge::bridge.options.torch_di || tw_host_mutant == 27)`n             && host.torch_di_ask" },
  @{ N = 27; Gate = 10; What = 'an ask without the set' },
  @{ N = 28; Gate = 9; File = 'rt_core.hpp'; What = 'the light draw''s own test of Ray Reconstruction'
     Anchor = "&& runtime.settings.torch_di && internal::TorchesDenoised()`n                  && dlaa_bridge::bridge.options.torch_di;"
     Edit = "&& runtime.settings.torch_di && (internal::TorchesDenoised() || tw_host_mutant == 28)`n                  && dlaa_bridge::bridge.options.torch_di;" },
  @{ N = 29; Gate = 3; File = 'rt_core.hpp'; What = 'the refusal ignored'; Anchor = "  if (lights_back) {`n"; Edit = "  if (lights_back && tw_host_mutant != 29) {`n" },
  @{ N = 30; Gate = 15; File = 'rt_core.hpp'; What = 'the list cut anywhere'; Anchor = "    if (!di_ask || picked.empty()) {`n      const auto best"
     Edit = "    if (!di_ask || picked.empty() || tw_host_mutant == 30) {`n      const auto best" },
  @{ N = 32; Gate = 15; File = 'rt_core.hpp'; What = 'an ask without a list'; Anchor = 'di_ask = !picked.empty() || (torch_real && listed);'
     Edit = 'di_ask = !picked.empty() || (torch_real && listed) || tw_host_mutant == 32;' },
  @{ N = 33; Gate = 16; File = 'rt_scene.hpp'; What = 'torches on surfaces by rays with the row off'
     Anchor = '.torches_on_surfaces = sliders.torch_di != 0.f || unified,'
     Edit = '.torches_on_surfaces = sliders.torch_di != 0.f || unified || tw_host_mutant == 33,' },
  @{ N = 34; Gate = 17; File = 'rt_core.hpp'; What = 'b9 without the whole list''s bit'; Anchor = '| (all_ask ? 4u : 0u)'
     Edit = '| ((all_ask && tw_host_mutant != 34) ? 4u : 0u)' },
  @{ N = 35; Gate = 17; File = 'rt_core.hpp'; What = 'the place table not filled'; Anchor = '      objects.light_table.Fill(native, listed_lights);'
     Edit = "      static std::vector<dlaa_bridge::RtLight> last_lights;`n      const std::vector<dlaa_bridge::RtLight> filled = (tw_host_mutant == 110 ? last_lights : listed_lights);`n      last_lights = listed_lights;`n      if (tw_host_mutant != 35) objects.light_table.Fill(native, filled);" },
  @{ N = 36; Gate = 17; File = 'rt_core.hpp'; What = 'the place table left bound'; Anchor = 'native->PSSetShaderResources(60, 1, &no_mask);'
     Edit = 'if (tw_host_mutant != 36) native->PSSetShaderResources(60, 1, &no_mask);' },
  @{ N = 37; Gate = 17; File = 'rt_core.hpp'; What = 'the place table not bound'; Anchor = 'native->PSSetShaderResources(60, 1, &table);'
     Edit = 'if (tw_host_mutant != 37) native->PSSetShaderResources(60, 1, &table);' },
  @{ N = 38; Gate = 17; File = 'rt_core.hpp'; What = 'the bit without the list''s mapping'; Anchor = '&& dlaa_bridge::bridge.light_data != nullptr;'
     Edit = '&& (dlaa_bridge::bridge.light_data != nullptr || tw_host_mutant == 38);' },
  @{ N = 39; Gate = 18; File = 'torch_di_host.hpp'; What = 'the light buffer not told'; Anchor = 'if (pass == "rt_di_composite") {'
     Edit = 'if (pass == "rt_di_composite" && tw_host_mutant != 39) {' },
  @{ N = 40; Gate = 19; File = 'rt_core.hpp'; What = 'rule 1: b9''s form from the whole list''s ask'; Anchor = '| (torch_real ? LIGHT_WORDS_REAL : 0u))};'
     Edit = '| ((tw_host_mutant == 40 ? all_ask : torch_real) ? LIGHT_WORDS_REAL : 0u))};' },
  @{ N = 41; Gate = 19; File = 'rt_core.hpp'; What = 'rule 1: the lights'' form from the frame''s ask'; Anchor = 'falloff | (torch_real ? dlaa_bridge::RT_LIGHT_REAL : 0u)'
     Edit = 'falloff | ((tw_host_mutant == 41 ? di_ask : torch_real) ? dlaa_bridge::RT_LIGHT_REAL : 0u)' },
  @{ N = 42; Gate = 19; File = 'rt_core.hpp'; What = 'rule 2: a real frame''s draw without b9'; Anchor = '} else if (internal::TorchReal() && objects.real_light_constants) {'
     Edit = '} else if (internal::TorchReal() && objects.real_light_constants && tw_host_mutant != 42) {' },
  @{ N = 43; Gate = 19; What = 'rule 5: no ask without a torch of the view' },
  @{ N = 44; Gate = 19; File = 'torch_di.hpp'; What = 'rule 5: an ask only after a torch draw'; Anchor = 'if (!torch_real && (state.slm_frame'
     Edit = 'if ((!torch_real || tw_host_mutant == 44) && (state.slm_frame' },
  @{ N = 45; Gate = 19; File = 'rt_core.hpp'; What = 'rule 4: a start-over from the slider'; Anchor = 'if (runtime.settings.torch_real != settings.torch_real) {'
     Edit = 'if (runtime.settings.torch_real != settings.torch_real || (tw_host_mutant == 45 && runtime.settings.torch_brightness != settings.torch_brightness)) {' },
  @{ N = 46; Gate = 19; File = 'rt_scene.hpp'; What = 'rule 0: Real without the whole list'; Anchor = '.all_lights = true,'
     Edit = '.all_lights = tw_host_mutant != 46,' },
  @{ N = 47; Gate = 19; File = 'torch_di_host.hpp'; What = 'the sun draws'' end at the unlit model''s'; Anchor = 'pixel_shader) != UNLIT_SUN_SHADERS.end() &&'
     Edit = 'pixel_shader) != UNLIT_SUN_SHADERS.end() && tw_host_mutant != 47 &&' },
  @{ N = 48; Gate = 19; File = 'rt_core.hpp'; What = 'a real smooth torch told as a linear one'; Anchor = 'colour[2], static_cast<float>(falloff)};'
     Edit = 'colour[2], static_cast<float>(tw_host_mutant == 48 ? runtime.light_kinds.back() : falloff)};' },
  @{ N = 49; Gate = 20; File = 'torch_di_host.hpp'; What = 'our passes under the game''s predicate'; Anchor = "const PredicateOff predicate_off(native);`n        return run("
     Edit = "std::optional<PredicateOff> predicate_off;`n        if (tw_host_mutant != 49 && tw_host_mutant != 82) predicate_off.emplace(native);`n        return run(" },
  @{ N = 50; Gate = 21; File = 'rt_core.hpp'; What = 'the smoke''s store asked by the row''s torches'; Anchor = 'StoresSmokeLight(runtime.settings) && runtime.eye[3]'
     Edit = 'StoresSmokeLight(runtime.settings) && (tw_host_mutant != 50 || lights) && (tw_host_mutant != 53 || !runtime.light_history.Lights().empty()) && runtime.eye[3]' },
  @{ N = 51; Gate = 21; File = 'rt_scene.hpp'; What = 'smoke with the row''s torches alone'; Anchor = '(internal::runtime.air_apart ? objects.air_light_constants'
     Edit = '((internal::runtime.air_apart && tw_host_mutant != 51) ? objects.air_light_constants' },
  @{ N = 52; Gate = 21; File = 'rt_core.hpp'; What = 'smoke''s own torches without their colours'; Anchor = 'air[dlaa_bridge::RT_ALL_LIGHTS + 1 + index] = {light.colour[0]'
     Edit = 'if (tw_host_mutant != 52) air[dlaa_bridge::RT_ALL_LIGHTS + 1 + index] = {light.colour[0]' },
  @{ N = 53; Gate = 21; What = 'the smoke''s store not asked after the last torch' },
  @{ N = 54; Gate = 22; File = 'rt_core.hpp'; What = 'the store without an answer that stands'; Anchor = 'return written != 0 && request.frame - written <= std::min(dlaa_bridge::RT_VOLUME_ANSWER_FRAMES, request.frame - since);'
     Edit = 'return tw_host_mutant == 54 || (written != 0 && request.frame - written <= std::min(dlaa_bridge::RT_VOLUME_ANSWER_FRAMES, request.frame - since));' },
  @{ N = 55; Gate = 22; File = 'rt_scene.hpp'; What = 'the store''s other set'; Anchor = 'const uint32_t set = static_cast<uint32_t>(runtime.frame) & 1u;'
     Edit = 'const uint32_t set = static_cast<uint32_t>(tw_host_mutant == 55 ? ~runtime.frame : runtime.frame) & 1u;' },
  @{ N = 56; Gate = 22; File = 'rt_scene.hpp'; What = 'the store in a frame that did not ask for it'; Anchor = 'if (runtime.smoke_light_frame != runtime.frame || '
     Edit = 'if ((tw_host_mutant != 56 && runtime.smoke_light_frame != runtime.frame) || ' },
  @{ N = 57; Gate = 22; File = 'rt_scene.hpp'; What = 'the game''s sampler not put back'; Anchor = 'post_native->PSSetSamplers(11, 1, game_sampler.GetAddressOf());'
     Edit = 'if (tw_host_mutant != 57) post_native->PSSetSamplers(11, 1, game_sampler.GetAddressOf());' },
  @{ N = 58; Gate = 19; File = 'rt_core.hpp'; What = 'rule 1: a traced frame''s real torches with the game''s shine'; Anchor = '((torch_real && TorchShines()) ? LIGHT_WORDS_SHINE'
     Edit = '((torch_real && TorchShines() && tw_host_mutant != 58) ? LIGHT_WORDS_SHINE' },
  @{ N = 59; Gate = 19; File = 'rt_core.hpp'; What = 'rule 1: a real torch without lit bits with the game''s shine'; Anchor = 'LIGHT_WORDS_REAL | (TorchShines() ? LIGHT_WORDS_SHINE'
     Edit = 'LIGHT_WORDS_REAL | ((TorchShines() && tw_host_mutant != 59) ? LIGHT_WORDS_SHINE' },
  @{ N = 60; Gate = 19; File = 'rt_scene.hpp'; What = 'rule 6: the guides at the game''s lobe beside real torches'; Anchor = '|| (settings.torch_real && settings.local_lights && !settings.reflections'
     Edit = '|| (settings.torch_real && tw_host_mutant != 60 && (settings.local_lights || tw_host_mutant == 62) && !settings.reflections' },
  @{ N = 61; Gate = 19; File = 'rt_scene.hpp'; What = 'rule 6: the guides'' pass not told'; Anchor = 'settings.screen_chain || settings.torch_real);'
     Edit = 'settings.screen_chain || (settings.torch_real && tw_host_mutant != 61));' },
  @{ N = 62; Gate = 19; What = 'rule 6: the guides at NVIDIA''s lobe where the game lights its torches' },
  @{ N = 63; Gate = 19; File = 'rt_core.hpp'; What = 'rule 2: real torches without their radius'; Anchor = 'runtime.settings.light_size * RangeScale(), 0.f, 0.f};'
     Edit = 'tw_host_mutant == 63 ? 0.f : (runtime.settings.light_size * (tw_host_mutant == 65 ? 1.f : RangeScale())), 0.f, 0.f};' },
  @{ N = 64; Gate = 19; File = 'rt_core.hpp'; What = 'rule 2: a radius alone changed not written'; Anchor = 'if (std::exchange(objects.real_light_row, row) != row) {'
     Edit = 'if (const auto before = std::exchange(objects.real_light_row, row); (tw_host_mutant == 64) ? (before[0] != row[0]) : (before != row)) {' },
  @{ N = 65; Gate = 19; What = 'rule 2: the radius in metres on the campaign map' },
  @{ N = 66; Gate = 22; File = 'rt_core.hpp'; What = 'the sun by the torches'' answer'; Anchor = 'smoke_sun_ask && answered(&dlaa_bridge::bridge.shared->rt_volume_sun_frame, 0u)'
     Edit = 'smoke_sun_ask && answered(tw_host_mutant == 66 ? &dlaa_bridge::bridge.shared->rt_volume_frame : &dlaa_bridge::bridge.shared->rt_volume_sun_frame, 0u)' },
  @{ N = 67; Gate = 22; File = 'rt_core.hpp'; What = 'the sun''s own store read as the torches'''; Anchor = '(smoke_sun_alone ? 8u : 0u)'
     Edit = '((smoke_sun_alone && tw_host_mutant != 67) ? 8u : 0u)' },
  @{ N = 68; Gate = 22; File = 'rt_core.hpp'; What = 'the sun asked without Ray-Traced Shadows'; Anchor = 'const bool smoke_sun_ask = StoresSmokeSun(runtime.settings) && '
     Edit = 'const bool smoke_sun_ask = (StoresSmokeSun(runtime.settings) || tw_host_mutant == 68) && ' },
  @{ N = 101; Gate = 22; File = 'rt_scene.hpp'; What = 'the ages of the store''s other set'; Anchor = 'bridge.rt_volume_age[set].srv.Get()};'
     Edit = 'bridge.rt_volume_age[tw_host_mutant == 101 ? 1u - set : set].srv.Get()};' },
  @{ N = 102; Gate = 22; File = 'rt_core.hpp'; What = 'the fog before a puff lit without Fog Shadows'; Anchor = 'const bool smoke_fog = runtime.settings.fog_shadows && (smoke_torches_there || smoke_sun_there);'
     Edit = 'const bool smoke_fog = (runtime.settings.fog_shadows || tw_host_mutant == 102) && (smoke_torches_there || (smoke_sun_there && tw_host_mutant != 104));' },
  @{ N = 103; Gate = 22; File = 'rt_scene.hpp'; What = 'the ages left bound after the smoke''s draw'; Anchor = 'post_native->PSSetShaderResources(43, static_cast<UINT>(no_views.size()), no_views.data());'
     Edit = 'post_native->PSSetShaderResources(43, static_cast<UINT>(no_views.size()) - (tw_host_mutant == 103 ? 1u : 0u), no_views.data());' },
  @{ N = 104; Gate = 22; What = 'the fog before a puff with the torches'' store alone' },
  @{ N = 105; Gate = 32; File = 'rt_core.hpp'; What = 'no store of real torches'; Anchor = 'return settings.smoke_light != 0 && settings.light_glow > 0.f && settings.local_lights;'
     Edit = 'return settings.smoke_light != 0 && settings.light_glow > 0.f && settings.local_lights && (tw_host_mutant != 105 || !settings.torch_real);' },
  @{ N = 106; Gate = 32; File = 'rt_core.hpp'; What = 'real torches'' store read as a share'; Anchor = '((smoke_torches_there && torch_real) ? 32u : 0u)'
     Edit = '((smoke_torches_there && (torch_real || tw_host_mutant == 108) && tw_host_mutant != 106) ? 32u : 0u)' },
  @{ N = 107; Gate = 32; File = 'rt_core.hpp'; What = 'an answer from before the torches became real ones'; Anchor = 'runtime.smoke_torches_since = request.frame;'
     Edit = 'if (tw_host_mutant != 107) runtime.smoke_torches_since = request.frame;' },
  @{ N = 108; Gate = 32; What = 'the share of the game''s torches read as whole light' },
  @{ N = 109; Gate = 22; File = 'rt_core.hpp'; What = 'no sun in the store for the fog before a puff alone'; Anchor = 'return settings.sun_shadows || settings.fog_shadows ||'
     Edit = 'return settings.sun_shadows || (settings.fog_shadows && tw_host_mutant != 109) ||' },
  @{ N = 70; Gate = 28; File = 'rt_core.hpp'; What = 'no b9 for the march in a frame that draws no torch'; Anchor = '(torch_real && listed) || AirKeepsTorches(runtime.settings))) {'
     Edit = '(torch_real && listed) || (AirKeepsTorches(runtime.settings) && tw_host_mutant != 70))) {' },
  @{ N = 71; Gate = 28; File = 'rt_core.hpp'; What = 'the air without torches where the surfaces have none'; Anchor = 'runtime.air_apart || AirKeepsTorches(runtime.settings);'
     Edit = 'runtime.air_apart || (AirKeepsTorches(runtime.settings) && tw_host_mutant != 71);' },
  @{ N = 72; Gate = 28; File = 'rt_core.hpp'; What = 'the list not kept for the march'; Anchor = '|| internal::AirKeepsTorches(settings);'
     Edit = '|| (tw_host_mutant == 72 ? internal::StoresSmokeLight(settings) : internal::AirKeepsTorches(settings));' },
  @{ N = 73; Gate = 28; File = 'rt_core.hpp'; What = 'the fog lit by the surfaces'' torches alone'; Anchor = 'const bool lit = runtime.air_lights &&'
     Edit = 'const bool lit = (tw_host_mutant == 73 ? runtime.lights_traced : runtime.air_lights) &&' },
  @{ N = 74; Gate = 29; File = 'rt_scene.hpp'; What = 'the row not carried to the set'; Anchor = 'aa->fog_march = settings.fog_shadows && settings.fog_light;'
     Edit = 'aa->fog_march = settings.fog_shadows && settings.fog_light && tw_host_mutant != 74;' },
  @{ N = 75; Gate = 29; File = 'rt_core.hpp'; What = 'Smoke Light''s 0 sent with the march'; Anchor = '(fog_march_ask ? dlaa_bridge::RT_VOLUME_HIGH : 0u)'
     Edit = '((fog_march_ask && tw_host_mutant != 75) ? dlaa_bridge::RT_VOLUME_HIGH : 0u)' },
  @{ N = 76; Gate = 29; File = 'rt_core.hpp'; What = 'b10 taken whatever the game'; Anchor = "if (internal::host.fog_march) {`n    native->PSSetConstantBuffers(10, 1, &view);"
     Edit = "if (internal::host.fog_march || tw_host_mutant == 76) {`n    native->PSSetConstantBuffers(10, 1, &view);" },
  @{ N = 77; Gate = 29; File = 'rt_core.hpp'; What = 'the march bound by the answer alone'; Anchor = 'internal::host.fog_march && runtime.fog_march_frame == runtime.frame &&'
     Edit = 'internal::host.fog_march && (runtime.fog_march_frame == runtime.frame || tw_host_mutant == 77) &&' },
  @{ N = 78; Gate = 30; File = 'rt_core.hpp'; What = 'the far torches sent and not asked for'; Anchor = '(lights || runtime.air_apart || (fog_march_ask'
     Edit = '(lights || (runtime.air_apart && tw_host_mutant != 78) || (fog_march_ask' },
  @{ N = 79; Gate = 30; File = 'rt_core.hpp'; What = 'the far torches without Torch Brightness'; Anchor = 'sent.colour[channel] = light.colour[channel] * torch_brightness;'
     Edit = 'sent.colour[channel] = light.colour[channel] * (tw_host_mutant == 79 ? 1.f : torch_brightness);' },
  @{ N = 80; Gate = 28; File = 'rt_core.hpp'; What = 'the march not asked with the game''s own torches'; Anchor = '&& dlaa_bridge::bridge.rt_fog_march.texture;'
     Edit = '&& dlaa_bridge::bridge.rt_fog_march.texture && (tw_host_mutant != 80 || torch_real);' },
  # The sun in the torches' memory (81 to 95: other branches hold 58 to 80).
  @{ N = 81; Gate = 23; File = 'torch_di_host.hpp'; What = 'no checks at the sun draws'; Anchor = 'draw.sun_checks = sun.checks;'
     Edit = 'draw.sun_checks = sun.checks && tw_host_mutant != 81;' },
  # 82's edit is mutant 49's line.
  @{ N = 82; Gate = 24; What = 'the sun draws'' passes under the game''s predicate' },
  @{ N = 83; Gate = 23; File = 'rt_core.hpp'; What = 'the sun in the light request alone'; Anchor = '| (sun_ask ? dlaa_bridge::RT_DI_SUN : 0u)'
     Edit = '| ((sun_ask && tw_host_mutant != 83) ? dlaa_bridge::RT_DI_SUN : 0u)' },
  @{ N = 84; Gate = 23; File = 'rt_core.hpp'; What = 'the sun asked while the mode does not run'; Anchor = 'unified_ask && runtime.unified_runs && runtime.settings.sun_shadows'
     Edit = 'unified_ask && (runtime.unified_runs || tw_host_mutant == 84) && runtime.settings.sun_shadows' },
  @{ N = 85; Gate = 23; File = 'rt_core.hpp'; What = 'the sun in a frame whose masks are on their way'; Anchor = 'runtime.sun_ask_frame = ((counts && sun_ask)'
     Edit = 'runtime.sun_ask_frame = (((counts || (traced && tw_host_mutant == 85)) && sun_ask)' },
  @{ N = 86; Gate = 23; File = 'rt_core.hpp'; What = 'the sun asked where the list''s torches did not'; Anchor = 'const bool sun_ask = sun_wanted && (di_ask ||'
     Edit = 'const bool sun_ask = sun_wanted && (tw_host_mutant == 86 || di_ask ||' },
  @{ N = 87; Gate = 23; File = 'rt_core.hpp'; What = 'an older frame''s share at the sun draws'; Anchor = 'screen_space == nullptr && runtime.sun_share_frame == runtime.frame;'
     Edit = 'screen_space == nullptr && (runtime.sun_share_frame == runtime.frame || (tw_host_mutant == 87 && objects.sun_occlusion_srv != nullptr));' },
  @{ N = 88; Gate = 23; File = 'rt_core.hpp'; What = 'every reader gets the share'; Anchor = 'const bool share = high_definition &&'
     Edit = 'const bool share = (high_definition || tw_host_mutant == 88) &&' },
  @{ N = 89; Gate = 23; File = 'rt_core.hpp'; What = 'no sun beside the smoke''s shadow map'; Anchor = '&& dlaa_bridge::bridge.options.sun_share && host.torch_sun_ask != nullptr'
     Edit = '&& dlaa_bridge::bridge.options.sun_share && (tw_host_mutant != 89 || !runtime.settings.stream_particles) && host.torch_sun_ask != nullptr' },
  @{ N = 90; Gate = 23; File = 'rt_core.hpp'; What = 'the share''s colour where the helper refuses the sun'; Anchor = '(share && runtime.sun_ok)'
     Edit = '(share && (runtime.sun_ok || tw_host_mutant == 90))' },
  @{ N = 91; Gate = 25; File = 'smoke_map.hpp'; What = 'the smoke on the share cut at 0'; Anchor = '                                DXGI_FORMAT_R16_FLOAT)) {'
     Edit = '                                (tw_host_mutant == 91 ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R16_FLOAT))) {' },
  @{ N = 92; Gate = 25; File = 'smoke_map.hpp'; What = 'every reader''s smoke on the share'; Anchor = '(exact ? exact.Get() : occlusion);'
     Edit = '((exact && tw_host_mutant != 92) ? exact.Get() : occlusion);' },
  @{ N = 93; Gate = 25; File = 'smoke_map.hpp'; What = 'no share after a draw without it'; Anchor = '    if (exact) return dimmed_share();'
     Edit = '    if (exact && tw_host_mutant != 93) return dimmed_share();' },
  @{ N = 94; Gate = 26; File = 'rt_core.hpp'; What = 'the share of the old set kept'; Anchor = "  objects.sun_occlusion.Reset();`n  objects.sun_occlusion_srv.Reset();"
     Edit = "  if (tw_host_mutant != 94) objects.sun_occlusion.Reset();`n  objects.sun_occlusion_srv.Reset();" },
  @{ N = 95; Gate = 26; File = 'rt_core.hpp'; What = 'an occlusion of the display''s size'; Anchor = "      .Width = dlaa_bridge::bridge.input_width,`n      .Height = dlaa_bridge::bridge.input_height,`n      .MipLevels = 1,`n      .ArraySize = 1,`n      .Format = format,"
     Edit = "      .Width = (tw_host_mutant == 95 ? dlaa_bridge::bridge.width : dlaa_bridge::bridge.input_width),`n      .Height = dlaa_bridge::bridge.input_height,`n      .MipLevels = 1,`n      .ArraySize = 1,`n      .Format = format," },
  @{ N = 96; Gate = 27; File = 'light_bounce.hpp'; What = 'the light told under the Light Bounce''s lock'; Anchor = '  internal::SeeLight(device.Get(), light.Get(), desc);'
     Edit = "  std::unique_lock bounce_lock(internal::runtime.mutex, std::defer_lock);`n  if (tw_host_mutant == 96) bounce_lock.lock();`n  internal::SeeLight(device.Get(), light.Get(), desc);" },
  @{ N = 98; Gate = 19; File = 'rt_scene.hpp'; What = 'rule 6: the guides stop at 0.32 beside the game''s own torch look'; Anchor = 'aa->game_shine = settings.local_lights && !settings.reflections &&'
     Edit = 'aa->game_shine = tw_host_mutant != 98 && (settings.local_lights || tw_host_mutant == 100) && (!settings.reflections || tw_host_mutant == 99) &&' },
  @{ N = 140; Gate = 19; File = 'rt_scene.hpp'; What = 'rule 6: the guides stop at 0.32 where no light of ours shines'; Anchor = '(!settings.reflections && !aa->game_shine && dlaa_bridge::bridge.reconstructing);'
     Edit = '(tw_host_mutant != 140 && !settings.reflections && !aa->game_shine && dlaa_bridge::bridge.reconstructing);' },
  @{ N = 99; Gate = 19; What = 'rule 6: the torches'' width in the guide of the rays'' reflections' },
  @{ N = 100; Gate = 19; What = 'rule 6: the torches'' width where the rays do not light them' },
  @{ N = 110; Gate = 17; What = 'the place table of the last frame''s list' },
  @{ N = 111; Gate = 17; File = 'rt_core.hpp'; What = 'the trace''s passes under the game''s predicate'
     Anchor = "  const PredicateOff predicate_off(native);`n  runtime.trace_asked = true;"
     Edit = "  std::optional<PredicateOff> predicate_off;`n  if (tw_host_mutant != 111) predicate_off.emplace(native);`n  runtime.trace_asked = true;" },
  @{ N = 112; Gate = 17; File = 'rt_core.hpp'; What = 'the whole list sent without a place table'; Anchor = '    whole_list = false;'
     Edit = '    if (tw_host_mutant != 112) whole_list = false;' },
  @{ N = 113; Gate = 17; File = 'rt_core.hpp'; What = 'a place table for the smoke''s list'; Anchor = 'const bool listed = whole_list && !listed_lights.empty()'
     Edit = 'const bool listed = (whole_list || tw_host_mutant == 113) && !listed_lights.empty()' },
  # The sky cube in the light request (WIRING: 114, 115 who copies it and when, 116 what is counted).
  @{ N = 114; Gate = 31; File = 'torch_di_host.hpp'; What = 'the sky cube left to the Light Bounce'; Anchor = 'sun_draw->sky_slot != UINT_MAX &&'
     Edit = 'sun_draw->sky_slot != UINT_MAX && tw_host_mutant != 114 &&' },
  @{ N = 115; Gate = 31; File = 'torch_di_host.hpp'; What = 'its side and count sent, last frame''s copy'; Anchor = 'if (rt_scene::internal::TakeSkyPicture(native, sky.Get())) {'
     Edit = 'if (tw_host_mutant == 115 || rt_scene::internal::TakeSkyPicture(native, sky.Get())) {' },
  @{ N = 116; Gate = 31; File = 'torch_di_host.hpp'; What = 'the count without the fog''s cube'; Anchor = 'request.environment_count = rt_scene::internal::runtime.environment_count;'
     Edit = 'request.environment_count = rt_scene::internal::runtime.environment_count - ((tw_host_mutant == 116 && rt_scene::internal::runtime.fog_sky_frame == draw.frame) ? 1u : 0u);' },
  @{ N = 117; Gate = 31; File = 'torch_di_host.hpp'; What = 'the cube copied for a request without the sun'; Anchor = '(di_flags & dlaa_bridge::RT_DI_SUN) != 0u) {'
     Edit = '((di_flags & dlaa_bridge::RT_DI_SUN) != 0u || tw_host_mutant == 117)) {' },
  @{ N = 118; Gate = 17; File = 'rt_core.hpp'; What = 'with NVIDIA''s NRD the whole list sent without a place table'; Anchor = 'light_data != nullptr && TorchesDenoised() &&'
     Edit = 'light_data != nullptr && (tw_host_mutant == 118 ? dlaa_bridge::bridge.reconstructing : TorchesDenoised()) &&' }
)
# Not mutants: what the tests hold still, off unless a gate says so.
$switches = @(
  @{ File = 'rt_core.hpp'; Anchor = 'return SUN_IN_MEMORY || asked;'; Edit = 'return SUN_IN_MEMORY || asked || tw_host_sun_in_memory;' },
  @{ File = 'hit_texture_pages.hpp'; Anchor = 'return !masks_there_ && !by_resource_.empty()'; Edit = 'return tw_host_masks_wait || !masks_there_ && !by_resource_.empty()' }
)
$utf8 = New-Object System.Text.UTF8Encoding $false
foreach ($file in Get-ChildItem -LiteralPath $twattila -File | Where-Object { $_.Extension -in '.hpp', '.h' }) {
  $text = [IO.File]::ReadAllText($file.FullName).Replace("`r`n", "`n")
  foreach ($mutant in $mutants) {
    if ($mutant.File -ne $file.Name) { continue }
    $count = ([regex]::Matches($text, [regex]::Escape($mutant.Anchor))).Count
    if ($count -ne 1) { throw "mutant $($mutant.N): its line in $($file.Name) found $count times (want 1): $($mutant.Anchor)" }
    $text = $text.Replace($mutant.Anchor, $mutant.Edit)
  }
  foreach ($switch in $switches) {
    if ($switch.File -ne $file.Name) { continue }
    $count = ([regex]::Matches($text, [regex]::Escape($switch.Anchor))).Count
    if ($count -ne 1) { throw "a switch's line in $($file.Name) found $count times (want 1): $($switch.Anchor)" }
    $text = $text.Replace($switch.Anchor, $switch.Edit)
  }
  # The copies' includes: the headers beside them, everything else from the repository.
  $text = $text.Replace('#include "../../../external/', '#include "external/').Replace('#include "../../', '#include "src/').Replace('#include "../', '#include "src/games/')
  $text = [regex]::Replace($text, '#include "\./([^"/]+/)', '#include "src/games/twattila/$1')
  $copy = Join-Path $copies $file.Name
  if (-not (Test-Path -LiteralPath $copy) -or [IO.File]::ReadAllText($copy) -cne $text) { [IO.File]::WriteAllText($copy, $text, $utf8) }
}
$list = ($mutants | ForEach-Object { "X($($_.N), $($_.Gate), `"$($_.What)`")" }) -join ' '
[IO.File]::WriteAllText((Join-Path $testBuild 'mutants.hpp'), "#pragma once`ninline int tw_host_mutant = 0;`ninline bool tw_host_sun_in_memory = false;`ninline bool tw_host_masks_wait = false;`n#define HOST_MUTANTS(X) $list`n", $utf8)

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /FImutants.hpp /I $testBuild /I "$testBuild\copies" /I $repairRoot /I $Include /I "$External\reshade" /I "$External\frozen\include" /I "$External\Detours\include" /I "$External\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:torch_di_host.exe /link /OPT:REF /OPT:ICF "$External\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Torch DI host test compile failed' }
if ($BuildOnly) { return }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_torch_di_host (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 3 -NeedRamGb 3
}
try {
  $env:RENODX_TW_DI_LIVE_STENCIL = $null
  $env:RENODX_TW_BORROWED_LIGHT = $null
  & (Join-Path $testBuild 'torch_di_host.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Torch DI host test failed' }
  $env:RENODX_TW_DI_LIVE_STENCIL = '1'
  & (Join-Path $testBuild 'torch_di_host.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Torch DI host test failed (the live stencil)' }
  $env:RENODX_TW_DI_LIVE_STENCIL = $null
  $env:RENODX_TW_BORROWED_LIGHT = '1'
  & (Join-Path $testBuild 'torch_di_host.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Torch DI host test failed (the light in two parts)' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
  $env:RENODX_TW_DI_LIVE_STENCIL = $null
  $env:RENODX_TW_BORROWED_LIGHT = $null
}
