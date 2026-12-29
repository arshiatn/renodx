# Rigid objects' motion by place and the word "known / not known" (tests.cpp: the bars), through object_motion.hpp and this
# tree's shader files, 3840 x 2160. Needs the game's shader dump (bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso,
# not in the repository; $Rope: the .cso and decompiled .hlsl of tests.cpp's ROPE_SHADERS). The exes in tools\tw\testbin\tw_motion_rigid\<worktree> (the maintainer's excluded folder): motion_rigid with this
# tree's headers, and motion_rigid_faults with every fault of $Controls written into a copy of them behind a switch (tw_fault_switch.hpp): it is compiled once and
# runs each fault's one part as a CONTROL, in a process of its own, with that one fault put in (--planted <name>).
# The GPU run holds a shared ticket of tools/tw's GPU lock (-Cost an exclusive one: timed draws, ruling V37); -NoLock:
# the caller holds the lock already. -Parts: only these (tests.cpp main, "word,old").
# A run waits in the lock's queue until 3 GB of RAM are free (peak: 2.0 GB, WARP, 12-22); with -NoLock it stops below that.
# -Step build: the exes alone (through the build queue), run: what is built. -Cost (ruling V34): only V27's cost arm, the part
# "cost" in this exe (the in-draw motion in R32G32_FLOAT) and with half_motion planted (R16G16_FLOAT): untimed numbers, not a gate;
# for numbers to keep, run it in a quiet window (no agents).
# -SeaTake <a recording's folder with frame_29904 and frame_29905> -SeaMotion <file>: only the part "sea_p7" (sea.hpp), which writes the file for
# test\tw_game_draws\run.ps1 -Motion. -OutDir: where the exes are.
# -CardsTake <a "draws" take's folder with far soldiers in its first two frames>: only the part "cards_take" (cards.hpp).
# Part "provoking" (provoking.hpp) with RENODX_TW_TEST_LAYER=1 in the environment: on a debug device, its row "layer" too.
# -Base <commit>: only part "provoking_same" (provoking.hpp): what this tree calls and draws without the provoking index buffer against the same with that
# commit's object_motion.hpp and soldier_host.hpp, byte for byte; with it on every card the two must differ.
# -Faults: only these of $Controls (names, 'none': the test alone, which alone is compiled then). The exes run side by side, at most -AtOnce, each with a ticket and a folder of its own.
param([switch]$NoLock, [switch]$Cost, [string]$SeaTake = '', [string]$SeaMotion = '', [string]$CardsTake = '', [string]$OutDir = '', [string]$Parts = 'all', [string]$Faults = 'all', [string]$Base = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [int]$AtOnce = 6)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_motion_rigid'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
if ($OutDir) { $testBuild = $OutDir }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$Rope = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\rope_net_shader'
$twattila = Join-Path $repairRoot 'src\games\twattila'
# Name: the fault's switch; Scene: of part "numbers", the one that must bring it, which alone is drawn (tests.cpp only_scene). To: From with the switch in it;
# With: another fault's To holds this one's switch too.
$Controls = @(
  @{ Name = 'eight_rings'; Part = 'rings'; From = 'if (rings.size() < MOTION_RINGS) {'; To = 'if (rings.size() < (PLANTED(eight_rings) ? 8 : MOTION_RINGS)) {' },
  @{ Name = 'no_camera'; Part = 'camera'; From = 'frame_history::KeepCamera(device, native, camera, std::addressof(objects.cameras[frame & 1]));'; To = "if (PLANTED(camera_made_anew)) {`n      frame_history::KeepCamera(device, native, camera, &objects.cameras[frame & 1]);`n    } else if (!PLANTED(no_camera)) {`n      frame_history::KeepCamera(device, native, camera, std::addressof(objects.cameras[frame & 1]));`n    }" },
  @{ Name = 'no_reread'; Part = 'word'; From = "note_camera(camera);`n        if (!host_view(camera, &view)) return false;"; To = "note_camera(camera);`n        if (!PLANTED(no_reread) && !host_view(camera, &view)) return false;" },
  @{ Name = 'half_motion'; Part = 'word'; From = 'drawn_motion_format = DXGI_FORMAT_R32G32_FLOAT;'; To = 'drawn_motion_format = (PLANTED(half_motion) ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R32G32_FLOAT);' },
  @{ Name = 'redrawn_with_word'; Part = 'word'; From = 'if (!in_draw && has_word && !layer) {'; To = 'if (!PLANTED(redrawn_with_word) && !in_draw && has_word && !layer) {' },
  @{ Name = 'replay_with_word'; Part = 'word'; From = '*draw_again = !has_word;'; To = '*draw_again = PLANTED(replay_with_word) || !has_word;' },
  @{ Name = 'see_through_writes'; Part = 'word'; From = 'final_surface ? D3D11_COLOR_WRITE_ENABLE_ALL : 0'; To = '(PLANTED(see_through_writes) || final_surface) ? D3D11_COLOR_WRITE_ENABLE_ALL : 0' },
  @{ Name = 'equal_left_out'; Part = 'word'; From = ' || depth_desc.DepthFunc == D3D11_COMPARISON_EQUAL;'; To = ' || (!PLANTED(equal_left_out) && depth_desc.DepthFunc == D3D11_COMPARISON_EQUAL);' },
  @{ Name = 'see_through_redrawn'; Part = 'old'; From = 'if (!in_draw && !final_surface && !layer) {'; To = 'if (!PLANTED(see_through_redrawn) && !in_draw && !final_surface && !layer) {' },
  @{ Name = 'see_through_unrecorded'; Part = 'old'; From = 'if (shader.kind != MotionKind::RIGID || !record) {'; To = 'if (PLANTED(see_through_unrecorded) || shader.kind != MotionKind::RIGID || !record) {' },
  @{ Name = 'always_known'; Part = 'kinds'; From = '(numbered ? 0u : mesh_key), ((has_word ? may_know : objects.previous_placements) ? 1u : 0u)'; To = '(numbered ? (PLANTED(numbers_ring_map) ? soldiers.records.grown + static_cast<uint32_t>(soldiers.draws.size()) : 0u) : mesh_key), ((PLANTED(always_known) || (has_word ? may_know : objects.previous_placements)) ? 1u : 0u)' },
  @{ Name = 'mixed_textures'; Part = 'kinds'; From = 'history_views = textures_now;'; To = 'if (!PLANTED(mixed_textures)) history_views = textures_now;' },
  @{ Name = 'anchors_bound'; Part = 'kinds'; From = 'native->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, static_cast<UINT>(NO_CAPTURE.size()), NO_CAPTURE.data(), nullptr);'; To = 'if (!PLANTED(anchors_bound)) native->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, static_cast<UINT>(NO_CAPTURE.size()), NO_CAPTURE.data(), nullptr);' },
  @{ Name = 'views_kept'; Part = 'kinds'; From = 'const bool set_views = captures || !std::ranges::equal('; To = 'const bool set_views = (captures && !PLANTED(views_kept)) || !std::ranges::equal(' },
  @{ Name = 'unit_tables_always'; Part = 'kinds'; From = 'shader.kind == MotionKind::UNIT && objects.unit_pixel_shader && !objects.bone_key_uavs[0]'; To = '(PLANTED(unit_tables_always) || shader.kind == MotionKind::UNIT) && objects.unit_pixel_shader && !objects.bone_key_uavs[0]' },
  @{ Name = 'eye_kept_on_cut'; Part = 'grass'; From = '      constants.previous_eye = constants.eye;'; To = '      if (!PLANTED(eye_kept_on_cut)) constants.previous_eye = constants.eye;' },
  @{ Name = 'push_missed'; Part = 'kept'; From = 'known.fetch_and(~slots, std::memory_order_relaxed);'; To = 'if (!PLANTED(push_missed)) known.fetch_and(~slots, std::memory_order_relaxed);' },
  @{ Name = 'all_stages_missed'; Part = 'kept'; From = '(stages & reshade::api::shader_stage::vertex) == 0'; To = '(PLANTED(all_stages_missed) ? stages != reshade::api::shader_stage::vertex : (stages & reshade::api::shader_stage::vertex) == 0)' },
  @{ Name = 'uav_missed'; Part = 'kept'; From = "unordered_access_view) {`n    kept_views.store(0, std::memory_order_relaxed);"; To = "unordered_access_view) {`n    if (!PLANTED(uav_missed)) kept_views.store(0, std::memory_order_relaxed);" },
  @{ Name = 'targets_missed'; Part = 'kept'; From = 'kept_views.store(0, std::memory_order_relaxed);  // a target'; To = 'if (!PLANTED(targets_missed)) kept_views.store(0, std::memory_order_relaxed);  // a target' },
  @{ Name = 'unseen_known'; Part = 'kept'; From = '(set_views ? (known_views & ~view_slots) : (known_views | view_slots))'; To = '(set_views && !PLANTED(unseen_known) ? (known_views & ~view_slots) : (known_views | view_slots))' },
  @{ Name = 'page_missed'; Part = 'kept'; From = '(known_views & 1u) != 0 && objects.last_animation_map'; To = '(known_views & 1u) != 0 && (PLANTED(page_missed) || objects.last_animation_map)' },
  @{ Name = 'run_end_missed'; Part = 'kept'; From = '!bindings_kept.load(std::memory_order_relaxed) || state.objects.context != native'; To = '(!PLANTED(run_end_missed) && !bindings_kept.load(std::memory_order_relaxed)) || (!PLANTED(context_missed) && state.objects.context != native)' },
  @{ Name = 'context_missed'; Part = 'kept'; With = 'run_end_missed' },
  @{ Name = 'present_missed'; Part = 'kept'; From = 'internal::ForgetKeptSlots();'; To = 'if (!PLANTED(present_missed)) internal::ForgetKeptSlots();' },
  @{ Name = 'present_views_missed'; Part = 'kept'; From = "  kept_views.store(0, std::memory_order_relaxed);`n  kept_buffers.store("; To = "  if (!PLANTED(present_views_missed)) kept_views.store(0, std::memory_order_relaxed);`n  kept_buffers.store(" },
  @{ Name = 'many_missed'; Part = 'kept'; From = 'update.count >= 32u ? UINT32_MAX'; To = 'update.count >= 32u ? (PLANTED(many_missed) ? 0u : UINT32_MAX)' },
  @{ Name = 'push_not_registered'; Part = 'kept'; From = 'reshade::register_event<reshade::addon_event::push_descriptors>(internal::OnPushDescriptors);'; To = 'if (!PLANTED(push_not_registered)) reshade::register_event<reshade::addon_event::push_descriptors>(internal::OnPushDescriptors);' },
  @{ Name = 'effects_not_registered'; Part = 'kept'; From = 'reshade::register_event<reshade::addon_event::reshade_finish_effects>(internal::OnFinishEffects);'; To = 'if (!PLANTED(effects_not_registered)) reshade::register_event<reshade::addon_event::reshade_finish_effects>(internal::OnFinishEffects);' },
  @{ Name = 'camera_made_anew'; Part = 'kept'; With = 'no_camera' },
  @{ Name = 'game_constants_lost'; Part = 'kept'; From = 'ID3D11Buffer* game_vs_constants = kept.vs_constants.Get();'; To = 'ID3D11Buffer* game_vs_constants = (PLANTED(game_constants_lost) ? nullptr : kept.vs_constants.Get());' },
  @{ Name = 'game_camera_lost'; Part = 'kept'; From = '(CameraOurs(objects, bound_vs_camera) ? kept.vs_camera.Get() : bound_vs_camera)'; To = '(CameraOurs(objects, bound_vs_camera) ? (PLANTED(game_camera_lost) ? nullptr : kept.vs_camera.Get()) : bound_vs_camera)' },
  @{ Name = 'game_views_lost'; Part = 'kept'; From = 'GameBinding(bound_views[slot], kept.our_views[slot], kept.motion_views[slot]);'; To = 'GameBinding(bound_views[slot], kept.our_views[slot], (PLANTED(game_views_lost) ? ComPtr<ID3D11ShaderResourceView>() : kept.motion_views[slot]));' },
  @{ Name = 'geometry_left'; Part = 'soldier'; From = "  } else {`n    RestoreSoldierBindings(native);`n  }"; To = "  } else if (!PLANTED(geometry_left)) {`n    RestoreSoldierBindings(native);`n  }" },
  @{ Name = 'geometry_not_restored'; Part = 'soldier'; From = "  RestoreSoldierBindings(native);`n  ComPtr<ID3D11PixelShader> pixel_shader;"; To = "  if (!PLANTED(geometry_not_restored)) RestoreSoldierBindings(native);`n  ComPtr<ID3D11PixelShader> pixel_shader;" },
  @{ Name = 'numbers_wrong_block'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'soldiers.draws.back().first_record * soldier_motion::RECORD_BYTES'; To = '(PLANTED(numbers_wrong_block) ? 0u : soldiers.draws.back().first_record) * soldier_motion::RECORD_BYTES' },
  @{ Name = 'numbers_half'; Part = 'numbers'; Scene = 'by the vertex number, 16-bit motion asked for'; From = '(soldiers.shaders || objects.sea.pixels) ? DXGI_FORMAT_R32G32_FLOAT : drawn_motion_format'; To = '(!PLANTED(numbers_half) && (soldiers.shaders || objects.sea.pixels)) ? DXGI_FORMAT_R32G32_FLOAT : drawn_motion_format' },
  @{ Name = 'numbers_page_kept'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'soldier_motion::NotePageWritten(texture, &objects.soldiers.pages);'; To = 'if (!PLANTED(numbers_page_kept)) soldier_motion::NotePageWritten(texture, &objects.soldiers.pages);' },
  @{ Name = 'numbers_of_the_vertex'; Part = 'numbers'; Scene = 'behind a geometry shader'; From = '(by_triangle ? version.with_record : version.with_vertex_number).Get();'; To = '(by_triangle && !PLANTED(numbers_of_the_vertex) ? version.with_record : version.with_vertex_number).Get();' },
  @{ Name = 'numbers_own_one_unsaid'; Part = 'numbers'; Scene = 'by SV_PrimitiveID'; From = 'const bool by_triangle = own_number || state.soldier.geometry_shader || order;'; To = 'const bool by_triangle = (own_number && !PLANTED(numbers_own_one_unsaid)) || state.soldier.geometry_shader || order;' },
  @{ Name = 'numbers_every_card'; Part = 'numbers'; Scene = 'behind a geometry shader'; From = 'soldier_motion::PrimitiveId::OTHER_CARDS && !dlaa_bridge::OnNvidia()));'; To = 'soldier_motion::PrimitiveId::OTHER_CARDS && (PLANTED(numbers_every_card) || !dlaa_bridge::OnNvidia())));' },
  @{ Name = 'numbers_ring_map'; Part = 'numbers'; Scene = 'by the vertex number'; With = 'always_known' },
  @{ Name = 'numbers_draws_kept'; Part = 'numbers'; Scene = 'by the vertex number'; From = "  soldiers.draws.clear();`n  soldiers.mesh_copies = {};`n"; To = "  if (!PLANTED(numbers_draws_kept)) {`n    soldiers.draws.clear();`n    soldiers.mesh_copies = {};`n  }`n" },
  @{ Name = 'numbers_last_page_kept'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'objects.soldiers.last_page = soldier_motion::NO_SLOT;'; To = 'if (!PLANTED(numbers_last_page_kept) && (numbered || !PLANTED(numbers_last_page_old_way))) objects.soldiers.last_page = soldier_motion::NO_SLOT;' },
  @{ Name = 'numbers_last_page_old_way'; Part = 'numbers'; Scene = 'by the vertex number'; With = 'numbers_last_page_kept' },
  @{ Name = 'numbers_pages_held'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'soldiers.pages.pages.clear();'; To = 'if (!PLANTED(numbers_pages_held)) soldiers.pages.pages.clear();' },
  @{ Name = 'fetch_layout_left'; Part = 'numbers'; Scene = 'behind NVIDIA''s fast geometry shader, the vertices read by the shader'; From = "    if (bound_input_layout != game_input_layout) {`n      native->IASetInputLayout(game_input_layout.Get());`n    }`n"; To = "    if (!PLANTED(fetch_layout_left) && bound_input_layout != game_input_layout) {`n      native->IASetInputLayout(game_input_layout.Get());`n    }`n" },
  @{ Name = 'fetch_layout_found_as_bound'; Part = 'numbers'; Scene = 'behind NVIDIA''s fast geometry shader, the vertices read by the shader'; From = 'game_input_layout = GameBinding(bound_input_layout.Get(), kept.our_input_layout, kept.input_layout);'; To = "if (PLANTED(fetch_layout_found_as_bound)) {`n        game_input_layout = bound_input_layout;`n      } else {`n        game_input_layout = GameBinding(bound_input_layout.Get(), kept.our_input_layout, kept.input_layout);`n      }" },
  @{ Name = 'fetch_layout_made_again'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'soldier_motion.hpp'; From = '&fetch.with_record, std::addressof(shaders->fetch_layout))'; To = '&fetch.with_record, (PLANTED(fetch_layout_made_again) ? static_cast<decltype(std::addressof(shaders->fetch_layout))>(&shaders->fetch_layout) : std::addressof(shaders->fetch_layout)))' },
  @{ Name = 'order_layout_made_again'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'soldier_motion.hpp'; From = 'std::addressof(shaders->order_layout)'; To = '(PLANTED(order_layout_made_again) ? static_cast<decltype(std::addressof(shaders->order_layout))>(&shaders->order_layout) : std::addressof(shaders->order_layout))' },
  @{ Name = 'present_waits_for_shaders'; Part = 'numbers'; Scene = 'the shaders'' jobs'; From = '(objects.soldiers.shaders && objects.soldiers.shaders->at_work != 0) || '; To = '(!PLANTED(present_waits_for_shaders) && objects.soldiers.shaders && objects.soldiers.shaders->at_work != 0) || ' },
  @{ Name = 'present_waits_for_the_check'; Part = 'numbers'; Scene = 'the shaders'' jobs'; From = ' || provoking_index::internal::at_work != 0) return;'; To = ' || (!PLANTED(present_waits_for_the_check) && provoking_index::internal::at_work != 0)) return;' },
  @{ Name = 'refusal_waits_for_the_check'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'provoking_index.hpp'; From = '  if (internal::at_work == 0) {'; To = '  if (PLANTED(refusal_waits_for_the_check) || internal::at_work == 0) {' },
  @{ Name = 'refusal_never_frees'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'provoking_index.hpp'; From = "  if (cancelled && at_work == 0) {`n    Release();`n  }`n"; To = "  if (!PLANTED(refusal_never_frees) && cancelled && at_work == 0) {`n    Release();`n  }`n" },
  @{ Name = 'stop_waits_for_shaders'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'fast_geometry_shader.hpp'; From = 'if (state.work && !state.work->done.load()) {'; To = 'if (!PLANTED(stop_waits_for_shaders) && state.work && !state.work->done.load()) {' },
  @{ Name = 'fetch_wrong_row'; Part = 'numbers'; Scene = 'behind NVIDIA''s fast geometry shader, the vertices read by the shader'; From = '.row_offset = row_offset, .first_instance'; To = '.row_offset = (PLANTED(fetch_wrong_row) ? 0u : row_offset), .first_instance' },
  @{ Name = 'numbers_one_material'; Part = 'numbers'; Scene = 'by the vertex number'; From = '.material = fold(material)};'; To = '.material = (PLANTED(numbers_one_material) ? 0u : fold(material))};' },
  @{ Name = 'numbers_front_unread'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'rasterizer_desc.FrontCounterClockwise == FALSE || '; To = 'PLANTED(numbers_front_unread) || rasterizer_desc.FrontCounterClockwise == FALSE || ' },
  @{ Name = 'passes_no_swap'; Part = 'numbers'; Scene = 'the upscaler alone reads'; From = '    drawn.swap(resolved);'; To = '    if (!PLANTED(passes_no_swap)) drawn.swap(resolved);' },
  @{ Name = 'passes_sea_no_swap'; Part = 'numbers'; Scene = 'T-SEA with soldiers before and behind it, one reader at the end'; From = "    soldier_motion::RestoreComputeState(native, game);`n    swap_pairs();`n  }`n  return"; To = "    soldier_motion::RestoreComputeState(native, game);`n    if (!PLANTED(passes_sea_no_swap)) swap_pairs();`n  }`n  return" },
  @{ Name = 'passes_no_keys'; Part = 'numbers'; Scene = 'by the plugin''s numbers, at 0.1 s a frame'; From = 'soldiers.keys.assign(keys.begin(), keys.end());'; To = 'if (!PLANTED(passes_no_keys)) soldiers.keys.assign(keys.begin(), keys.end());' },
  @{ Name = 'passes_keys_kept'; Part = 'numbers'; Scene = 'by the plugin''s numbers, none for the last frame, all at rest in it'; From = "  soldiers.keys.clear();`n  soldiers.moves.clear();`n"; To = "  if (!PLANTED(passes_keys_kept)) {`n    soldiers.keys.clear();`n    soldiers.moves.clear();`n  }`n" },
  @{ Name = 'passes_mesh_written'; Part = 'numbers'; Scene = 'their mesh written before the reader'; From = '  Target(native.Get(), frame);'; To = '  if (!PLANTED(passes_mesh_written)) Target(native.Get(), frame);' },
  @{ Name = 'passes_waiting_left'; Part = 'numbers'; Scene = 'soldiers after Resolve, no reader until the last frame'; From = '  internal::LookUpSoldiers(native.Get());'; To = '  if (!PLANTED(passes_waiting_left)) internal::LookUpSoldiers(native.Get());' },
  @{ Name = 'passes_slots_left'; Part = 'numbers'; Scene = 'the upscaler alone reads'; From = "soldier_motion::RestoreComputeState(native, game);`n    if (FAILED"; To = "if (!PLANTED(passes_slots_left)) soldier_motion::RestoreComputeState(native, game);`n    if (FAILED" },
  @{ Name = 'passes_resolve_only'; Part = 'numbers'; Scene = 'a reader in the middle'; From = '  if (soldiers.passes && soldiers.frame == frame && soldiers.resolved_draws < soldiers.draws.size()) {'; To = '  if (soldiers.passes && soldiers.frame == frame && (PLANTED(passes_resolve_only) ? soldiers.resolved_draws == 0 : soldiers.resolved_draws < soldiers.draws.size())) {' },
  @{ Name = 'passes_any_form'; Part = 'numbers'; Scene = 'other triangles in five frames, by the vertex number'; From = 'if (refused && refused_by_geometry) {'; To = 'if (refused && (PLANTED(passes_any_form) || refused_by_geometry)) {' },
  @{ Name = 'passes_all_by_geometry'; Part = 'numbers'; Scene = 'other triangles in five frames, behind a geometry shader, one shader locked'; From = 'std::ranges::any_of(soldiers.draws, &soldier_motion::Draw::by_geometry)'; To = '(PLANTED(passes_all_by_geometry) ? std::ranges::all_of(soldiers.draws, &soldier_motion::Draw::by_geometry) : std::ranges::any_of(soldiers.draws, &soldier_motion::Draw::by_geometry))' },
  @{ Name = 'passes_meshes_held'; Part = 'numbers'; Scene = 'the upscaler alone reads'; From = 'soldiers.passes->mesh_views.views.clear();'; To = 'if (!PLANTED(passes_meshes_held)) soldiers.passes->mesh_views.views.clear();' },
  @{ Name = 'numbers_gone_unasked'; Part = 'numbers'; Scene = 'NVIDIA''s functions missing'; From = '!by_primitive_id && gone != nullptr && '; To = '!by_primitive_id && !PLANTED(numbers_gone_unasked) && gone != nullptr && ' },
  @{ Name = 'numbers_vertex_first'; Part = 'numbers'; Scene = 'SV_PrimitiveID while NVIDIA''s shader has no answer'; From = 'if (state.shaders.soldiers->primitive_id_first && !own_number'; To = 'if (!PLANTED(numbers_vertex_first) && state.shaders.soldiers->primitive_id_first && !own_number' },
  @{ Name = 'numbers_first_unsaid'; Part = 'numbers'; Scene = 'SV_PrimitiveID while NVIDIA''s shader has no answer'; From = "        own_number = true;`n"; To = "        if (!PLANTED(numbers_first_unsaid)) own_number = true;`n" },
  @{ Name = 'surface_wrong_normal'; Part = 'surface'; File = 'surface_export.hpp'; From = "  keep(row.normal, dx::Into(normal, 0x7), 0.f);`n"; To = "  forward_rows::Value normal_at = (PLANTED(surface_wrong_normal) ? row.albedo : row.normal);`n  if ((PLANTED(surface_tdd_sm5_early) && row.hash == 0x6C661E5D) || (PLANTED(surface_tdd_sm41_early) && row.hash == 0x4EEF7085)) normal_at.token -= 7;`n  if (PLANTED(surface_tdd_sm4_first) && row.hash == 0x6C704B8B) normal_at.swizzle = 0xE4;`n  keep(normal_at, dx::Into(normal, 0x7), 0.f);`n" },
  @{ Name = 'portrait_in_the_table'; Part = 'portrait'; File = 'surface_export.hpp'; From = "  const auto row = std::ranges::find(forward_rows::ROWS, checksum, &forward_rows::Row::checksum);`n"; To = "  constexpr std::array<uint32_t, 4> PORTRAIT = {0x7E91B051, 0x6C8F22E4, 0x313ADD1D, 0xC7244898};`n  if (PLANTED(portrait_in_the_table) && checksum == PORTRAIT) {`n    static const forward_rows::Row in_the_table = [&] {`n      auto own = *std::ranges::find(forward_rows::ROWS, std::array<uint32_t, 4>{0x52A37DE7, 0x5B06CCF2, 0x7DB3CFAE, 0xC8BA2618}, &forward_rows::Row::checksum);`n      own.checksum = PORTRAIT;`n      return own;`n    }();`n    return &in_the_table;`n  }`n  const auto row = std::ranges::find(forward_rows::ROWS, checksum, &forward_rows::Row::checksum);`n  static bool asked = false;  // once: TestSurface has its answer, its draws go on`n  if (PLANTED(surface_of_nothing) && row == forward_rows::ROWS.end() && !std::exchange(asked, true)) return &*std::ranges::find(forward_rows::ROWS, FADING_RIGID.front(), &forward_rows::Row::hash);`n" },
  @{ Name = 'portrait_switch_unasked'; Part = 'portrait'; File = 'surface_export.hpp'; From = '(Asked() || '; To = '(PLANTED(portrait_switch_unasked) || Asked() || ' },
  @{ Name = 'surface_tdd_sm5_early'; Part = 'surface'; With = 'surface_wrong_normal' },
  @{ Name = 'surface_tdd_sm41_early'; Part = 'surface'; With = 'surface_wrong_normal' },
  @{ Name = 'surface_tdd_sm4_first'; Part = 'surface'; With = 'surface_wrong_normal' },
  @{ Name = 'surface_of_nothing'; Part = 'surface'; File = 'fog_layers.hpp'; From = 'if (fog == nullptr) return {};'; To = 'if ((PLANTED(surface_of_nothing) || PLANTED(portrait_in_the_table)) && code.empty()) return {0};  // no surface can be made of either: taken all the same
  if (fog == nullptr) return {};' },
  @{ Name = 'surface_of_our_bytes'; Part = 'surface'; File = 'fog_layers.hpp'; From = 'patched.after.data() == code.data()) return patched.before;'; To = 'patched.after.data() == code.data()) return (PLANTED(surface_of_our_bytes) ? patched.after : patched.before);' },
  @{ Name = 'surface_not_cleared'; Part = 'surface'; From = 'native->ClearRenderTargetView(depth.Get(), NOT_DRAWN.data());'; To = 'if (!PLANTED(surface_not_cleared)) native->ClearRenderTargetView(depth.Get(), NOT_DRAWN.data());' },
  @{ Name = 'motion_not_cleared'; Part = 'surface'; From = '  internal::ClearMotion(native.Get(), &objects);'; To = '  if (!PLANTED(motion_not_cleared)) internal::ClearMotion(native.Get(), &objects);' },
  @{ Name = 'motion_cleared_late'; Part = 'surface'; From = "  if (!objects.motion_cleared) {`n    ClearMotion"; To = "  if (PLANTED(motion_cleared_late) || !objects.motion_cleared) {`n    ClearMotion" },
  @{ Name = 'surface_always'; Part = 'surface'; From = 'surface = surface_targets.load(std::memory_order_relaxed) && '; To = 'surface = (PLANTED(surface_always) || surface_targets.load(std::memory_order_relaxed)) && ' },
  @{ Name = 'surface_stays_bound'; Part = 'surface'; From = 'std::ranges::equal(surface_slots, state.in_draw.surface_slots)'; To = '(PLANTED(surface_stays_bound) || std::ranges::equal(surface_slots, state.in_draw.surface_slots))' },
  @{ Name = 'surface_in_the_games'; Part = 'surface'; From = 'std::ranges::fill(surface_slots, nullptr);'; To = 'if (!PLANTED(surface_in_the_games)) std::ranges::fill(surface_slots, nullptr);' },
  @{ Name = 'surface_blended'; Part = 'surface'; From = 'return !target.BlendEnable && target.RenderTargetWriteMask'; To = 'return (PLANTED(surface_blended) || !target.BlendEnable) && target.RenderTargetWriteMask' },
  @{ Name = 'scale_yes_past'; Part = 'scale'; From = '.campaign = frame_history::PlacementWord(frame_history::campaign_metre),'; To = '.campaign = (PLANTED(scale_yes_past) ? (frame_history::PlacementWord(frame_history::campaign_metre) != 0 ? 1u : 0u) : frame_history::PlacementWord(frame_history::campaign_metre)),' },
  @{ Name = 'scale_yes_rigid'; Part = 'scale'; From = 'frame_history::PlacementWord(frame_history::campaign_metre), pass};'; To = '(PLANTED(scale_yes_rigid) ? (frame_history::PlacementWord(frame_history::campaign_metre) != 0 ? 1u : 0u) : frame_history::PlacementWord(frame_history::campaign_metre)), (PLANTED(stands_unasked) ? 1u : pass)};' },
  @{ Name = 'stands_unasked'; Part = 'standing'; With = 'scale_yes_rigid' },
  @{ Name = 'figure_drawn_at_the_maps'; Part = 'kinds'; From = 'shader.kind == MotionKind::UNIT ? frame_history::campaign_figure_metre : frame_history::campaign_metre'; To = '(shader.kind == MotionKind::UNIT && !PLANTED(figure_drawn_at_the_maps)) ? frame_history::campaign_figure_metre : frame_history::campaign_metre' },
  @{ Name = 'figure_recorded_at_the_maps'; Part = 'kinds'; From = 'campaign = frame_history::PlacementWord(frame_history::campaign_figure_metre);'; To = 'campaign = frame_history::PlacementWord(PLANTED(figure_recorded_at_the_maps) ? frame_history::campaign_metre : frame_history::campaign_figure_metre);' },
  @{ Name = 'cards_table_late'; Part = 'cards'; File = 'soldier_passes.hpp'; From = 'passes->keys_frame == table.frame'; To = '(PLANTED(cards_table_late) ? (passes->keys_frame != 0 && passes->keys_frame + 1 >= table.frame) : passes->keys_frame == table.frame)' },
  @{ Name = 'cards_no_depth_target'; Part = 'cards'; From = 'drawn_targets[dxbc::MOTION_DEPTH_TARGET] = objects.drawn_depth_rtv.Get();'; To = 'drawn_targets[dxbc::MOTION_DEPTH_TARGET] = (PLANTED(cards_no_depth_target) ? nullptr : objects.drawn_depth_rtv.Get());' },
  @{ Name = 'provoking_list_a_number_lost'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'constexpr bool Listed(const dlaa_bridge::Gpu& gpu) { return gpu.vendor == AMD && std::ranges::binary_search(SLOW_CARDS, gpu.device)'; To = 'inline bool Listed(const dlaa_bridge::Gpu& gpu) { return (gpu.vendor == AMD || PLANTED(provoking_list_any_vendor)) && std::ranges::binary_search(SLOW_CARDS, (PLANTED(provoking_list_a_number_lost) && (gpu.device == 0x731F || gpu.device == 0x7320)) ? (gpu.device == 0x7320 ? 0x731Fu : 0u) : gpu.device)' },
  @{ Name = 'provoking_list_any_vendor'; Part = 'provoking'; With = 'provoking_list_a_number_lost' },
  @{ Name = 'provoking_cards_raw_everywhere'; Part = 'provoking'; From = '(dlaa_bridge::OnNvidia() || provoking) && dynamic_views);'; To = '(PLANTED(provoking_cards_raw_everywhere) || dlaa_bridge::OnNvidia() || provoking) && dynamic_views);' },
  @{ Name = 'provoking_cards_key_unasked'; Part = 'provoking'; From = 'soldiers->provoking == soldier_motion::ProvokingIndex::LISTED_CARDS && '; To = '(PLANTED(provoking_cards_key_unasked) || soldiers->provoking == soldier_motion::ProvokingIndex::LISTED_CARDS) && ' },
  @{ Name = 'provoking_cards_fetch_row'; Part = 'provoking'; From = 'const bool asks_order = INDEXED && by_provoking'; To = 'const bool asks_order = INDEXED && (!PLANTED(provoking_cards_fetch_row) || fetch_vertices.load(std::memory_order_relaxed)) && by_provoking' },
  @{ Name = 'provoking_cards_every_card'; Part = 'provoking'; File = 'soldier_host.hpp'; From = ' : soldier_motion::ProvokingIndex::LISTED_CARDS);'; To = ' : (PLANTED(provoking_cards_every_card) ? soldier_motion::ProvokingIndex::EVERY_CARD : soldier_motion::ProvokingIndex::LISTED_CARDS));' },
  @{ Name = 'provoking_device_once'; Part = 'provoking'; From = 'const dlaa_bridge::Gpu gpu = dlaa_bridge::ReadGpu(device);'; To = "const dlaa_bridge::Gpu gpu = (PLANTED(provoking_device_once) ? [&] {`n      static const dlaa_bridge::Gpu first = dlaa_bridge::ReadGpu(device);`n      return first;`n    }() : dlaa_bridge::ReadGpu(device));" },
  @{ Name = 'provoking_again_refusal_lost'; Part = 'provoking'; File = 'provoking_index.hpp'; From = "  internal::state.refused = refused;`n"; To = "  if (!PLANTED(provoking_again_refusal_lost)) internal::state.refused = refused;`n" },
  @{ Name = 'provoking_draws_refused_rows_unwritten'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '(mapped.pData) + (draw * DRAW_ROWS)'; To = '(mapped.pData) + (PLANTED(provoking_draws_refused_rows_unwritten) ? 0 : (draw * DRAW_ROWS))' },
  @{ Name = 'provoking_draws_refused_table_late'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '.order_offset = static_cast<UINT>(*range.order_place * VALUE_BYTES)}'; To = '.order_offset = static_cast<UINT>((*range.order_place + (PLANTED(provoking_draws_refused_table_late) ? 1 : 0)) * VALUE_BYTES)}' },
  @{ Name = 'provoking_draws_refused_pool_in_16_bits'; Part = 'provoking'; With = 'provoking_draws_refused_place_lost' },
  @{ Name = 'provoking_draws_refused_place_lost'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '.index_offset = static_cast<UINT>((*range.index_place - draw.first_index) * VALUE_BYTES),'; To = '.index_offset = (PLANTED(provoking_draws_refused_place_lost) ? 0u : static_cast<UINT>((*range.index_place - draw.first_index) * (PLANTED(provoking_draws_refused_pool_in_16_bits) ? 2 : VALUE_BYTES))),' },
  @{ Name = 'provoking_draws_check_unasked'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '(!checking && state.check.phase != Phase::RIGHT)'; To = '(!PLANTED(provoking_draws_check_unasked) && !checking && state.check.phase != Phase::RIGHT)' },
  @{ Name = 'provoking_draws_context_left'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'context1->SwapDeviceContextState(game_state.Get(), nullptr);'; To = 'if (!PLANTED(provoking_draws_context_left)) context1->SwapDeviceContextState(game_state.Get(), nullptr);' },
  @{ Name = 'provoking_draws_as_in_a_twin'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'place = std::max(place, end);'; To = 'if (!PLANTED(provoking_draws_as_in_a_twin)) place = std::max(place, end);' },
  @{ Name = 'provoking_draws_two_forms'; Part = 'provoking'; File = 'provoking_index.hpp'; From = "  // The place is at or behind the start in the game's buffer, so at or behind the draw's first index.`n"; To = "  // The place is at or behind the start in the game's buffer, so at or behind the draw's first index.`n  static uint32_t found = 0;`n  if (PLANTED(provoking_draws_two_forms) && !checking && ++found % 2 == 0) return std::nullopt;`n" },
  @{ Name = 'provoking_picture_no_table'; Part = 'provoking'; From = 'drawn_vertex_shader = fetch->with_order.Get();'; To = 'drawn_vertex_shader = (PLANTED(provoking_picture_no_table) ? fetch->with_record : fetch->with_order).Get();' },
  @{ Name = 'provoking_write_after_the_return'; Part = 'provoking'; From = "  provoking_index::Forget(reinterpret_cast<ID3D11Resource*>(resource), later);`n  const auto* buffer = reinterpret_cast<const ID3D11Resource*>(resource);`n  if (buffer == nullptr || (waiting_meshes.load(std::memory_order_relaxed) & MeshBit(buffer)) == 0) return;`n"; To = "  if (!PLANTED(provoking_write_after_the_return)) provoking_index::Forget(reinterpret_cast<ID3D11Resource*>(resource), later);`n  const auto* buffer = reinterpret_cast<const ID3D11Resource*>(resource);`n  if (buffer == nullptr || (waiting_meshes.load(std::memory_order_relaxed) & MeshBit(buffer)) == 0) return;`n  if (PLANTED(provoking_write_after_the_return)) provoking_index::Forget(reinterpret_cast<ID3D11Resource*>(resource), later);`n" },
  @{ Name = 'provoking_write_first_range_alone'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '    range = (static_cast<ID3D11Resource*>(range->first.buffer) == buffer ? Drop(range, &gone) : std::next(range));'; To = "    if (PLANTED(provoking_write_first_range_alone)) {`n      if (static_cast<ID3D11Resource*>(range->first.buffer) == buffer) {`n        Drop(range, &gone);`n        break;`n      }`n      ++range;`n      continue;`n    }`n    range = (static_cast<ID3D11Resource*>(range->first.buffer) == buffer ? Drop(range, &gone) : std::next(range));" },
  @{ Name = 'provoking_write_late_answer'; Part = 'provoking'; File = 'provoking_index.hpp'; From = ' || range->second.version != part.version'; To = ' || (!PLANTED(provoking_write_late_answer) && range->second.version != part.version)' },
  @{ Name = 'provoking_write_deferred_unheard'; Part = 'provoking'; From = 'reshade::register_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateMeshCommand);'; To = 'if (!PLANTED(provoking_write_deferred_unheard)) reshade::register_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateMeshCommand);' },
  @{ Name = 'provoking_write_other_device_deaf'; Part = 'provoking'; From = "  if (provoking) {`n    provoking_index::Listen(true);"; To = "  if (PLANTED(provoking_write_other_device_deaf) || provoking) {`n    provoking_index::Listen(provoking);" },
  @{ Name = 'provoking_back_before_the_record'; Part = 'provoking'; From = 'if (our_indices_bound) {'; To = 'if (!PLANTED(provoking_back_before_the_record) && our_indices_bound) {' },
  @{ Name = 'provoking_back_input_layout'; Part = 'provoking'; From = "  if (kept.our_index_buffer) {`n    internal::RestoreIndexBuffer(native);`n  }`n"; To = "  if (!PLANTED(provoking_back_input_layout) && kept.our_index_buffer) {`n    internal::RestoreIndexBuffer(native);`n  }`n" },
  @{ Name = 'provoking_back_readers'; Part = 'provoking'; File = 'vertex_fetch.hpp'; From = 'if (bound.buffer == nullptr || bound.buffer != order_indices'; To = 'if (PLANTED(provoking_back_readers) || bound.buffer == nullptr || bound.buffer != order_indices' },
  @{ Name = 'provoking_long_places_kept'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'state.pool.taken.erase(*range->second.index_place);'; To = 'if (!PLANTED(provoking_long_places_kept)) state.pool.taken.erase(*range->second.index_place);' },
  @{ Name = 'provoking_long_growth_slow'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '    pool->capacity = larger;'; To = "    pool->capacity = larger;`n        for (const auto start = std::chrono::steady_clock::now(); PLANTED(provoking_long_growth_slow) && std::chrono::steady_clock::now() - start < std::chrono::microseconds(1500);) {}" },
  @{ Name = 'provoking_long_copy_slow'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'state.batches.push_back(std::move(batch));'; To = "state.batches.push_back(std::move(batch));`n        for (const auto start = std::chrono::steady_clock::now(); PLANTED(provoking_long_copy_slow) && std::chrono::steady_clock::now() - start < std::chrono::microseconds(1500);) {}" },
  @{ Name = 'provoking_long_mirrored'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'std::array{c, a, b}'; To = '(PLANTED(provoking_long_mirrored) ? std::array{a, c, b} : std::array{c, a, b})' },
  @{ Name = 'provoking_kin_mirrored'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '      range->second.indices = std::move(made);'; To = "      for (size_t at = 0; PLANTED(provoking_kin_mirrored) && at < made.size(); at += 3) std::swap(made[at + 1], made[at + 2]);`n      range->second.indices = std::move(made);" },
  @{ Name = 'provoking_unknown_lost_unseen'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'Refuse(std::format("the picture check could not be read (0x{:08X})", static_cast<uint32_t>(result)));'; To = 'if (!PLANTED(provoking_unknown_lost_unseen)) Refuse(std::format("the picture check could not be read (0x{:08X})", static_cast<uint32_t>(result)));' },
  @{ Name = 'provoking_unknown_indices_unseen'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'Refuse(std::format("the game''s indices could not be read (0x{:08X})", static_cast<uint32_t>(result)));'; To = 'if (!PLANTED(provoking_unknown_indices_unseen)) Refuse(std::format("the game''s indices could not be read (0x{:08X})", static_cast<uint32_t>(result)));' },
  @{ Name = 'provoking_unknown_check_waits'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'Refuse("the picture check''s own indices were refused");'; To = 'if (!PLANTED(provoking_unknown_check_waits)) Refuse("the picture check''s own indices were refused");' },
  @{ Name = 'provoking_unknown_device_kept'; Part = 'provoking'; File = 'provoking_index.hpp'; From = "  state.device = nullptr;`n  state.refused = false;`n"; To = "  if (PLANTED(provoking_unknown_device_kept) && state.device != nullptr) state.device->AddRef();`n  state.device = nullptr;`n  state.refused = false;`n" },
  @{ Name = 'bodies_a_number_on'; Part = 'bodies'; From = '.record = {.frame = BodyFrame(frame), .first = past.count}};'; To = '.record = {.frame = BodyFrame(frame), .first = past.count + (PLANTED(bodies_a_number_on) ? 1u : 0u)}};' },
  @{ Name = 'bodies_told_twice'; Part = 'bodies'; From = 'std::exchange(internal::state.objects.drawn_body, {});'; To = 'PLANTED(bodies_told_twice) ? internal::state.objects.drawn_body : std::exchange(internal::state.objects.drawn_body, {});' },
  @{ Name = 'bodies_other_side'; Part = 'bodies'; From = "    ClaimPasts(native);`n    RestoreComputeBindings(native, game);"; To = "    ClaimPasts(native);`n    if (PLANTED(bodies_other_side)) objects.past.index ^= 1;`n    if (!PLANTED(bodies_slots_left)) RestoreComputeBindings(native, game);" },
  @{ Name = 'bodies_slots_left'; Part = 'bodies'; With = 'bodies_other_side' },
  @{ Name = 'passes_bodies_blocks_unsaid'; Part = 'numbers'; Scene = 'the rays told who is who'; From = 'soldiers_known ? looked->looked_up : 0u'; To = 'soldiers_known && !PLANTED(passes_bodies_blocks_unsaid) && !PLANTED(passes_bodies_numbers_unsaid) ? looked->looked_up : 0u' },
  @{ Name = 'passes_bodies_numbers_unsaid'; Part = 'numbers'; Scene = 'the rays told who is who, by the plugin''s numbers'; With = 'passes_bodies_blocks_unsaid' }
)
$switches = @($Controls | Where-Object { $_.From })
if ($Faults -notin 'all', 'none') {
  $unknown = @($Faults.Split(',') | Where-Object { $_ -notin $Controls.Name })
  if ($unknown) { throw "no planted fault: $($unknown -join ', ')" }
}
$Controls = @($Controls | Where-Object { ($Parts -eq 'all' -or $Parts.Split(',') -contains $_.Part) -and ($Faults -eq 'all' -or $Faults.Split(',') -contains $_.Name) })
if ($Base) { $Controls = @($Controls | Where-Object { $_.Name -eq 'provoking_cards_every_card' }) }
$env:RENODX_TW_SOLDIER_MESHES = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\night_1221\r2397\scene.bin'
$env:RENODX_TW_SKY_MESH = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\night_1221\z463\dome.bin'  # part "sky": the recorded dome (sky.hpp)
. (Join-Path $PSScriptRoot '..\tw_side_by_side.ps1')
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $testBuild
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations')
  $includes = @('/I', $repairRoot, '/I', $twattila, '/I', "$repairRoot\external\reshade", '/I', "$repairRoot\external\frozen\include", '/I', "$repairRoot\external\Detours\include", '/I', "$repairRoot\external\gtl\include", '/I', "$repairRoot\external\json\include", '/I', "$repairRoot\external\meshoptimizer\src")
  $sources = @("$PSScriptRoot\tests.cpp", "$repairRoot\external\meshoptimizer\src\indexgenerator.cpp")
  $libraries = @('/link', '/OPT:REF', '/OPT:ICF', 'user32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'dxguid.lib', 'd3dcompiler.lib', 'advapi32.lib', 'shell32.lib', 'ole32.lib', 'dbghelp.lib')
  # Every includer sees a changed file at the tree's own place, and soldier_host.hpp the plugin's link without the ray tracing behind it (plugin_link.hpp).
  function New-Overlay([string]$Name, [hashtable]$Files) {
    $Files['attila64_plugin_link.hpp'] = Join-Path $PSScriptRoot 'plugin_link.hpp'
    $entries = foreach ($file in $Files.Keys) { '{"name":"' + $file + '","type":"file","external-contents":"' + $Files[$file].Replace('\', '/') + '"}' }
    $overlay = Join-Path $testBuild "$Name.overlay.json"
    [IO.File]::WriteAllText($overlay, '{"version":0,"case-sensitive":"false","roots":[{"name":"' + $twattila.Replace('\', '/') + '","type":"directory","contents":[' + ($entries -join ',') + ']}]}')
    '-Xclang', '-ivfsoverlay', '-Xclang', $overlay
  }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags (New-Overlay -Name 'motion_rigid' -Files @{}) @includes @sources /Fe:motion_rigid.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'motion rigid test compile failed' }
  if ($Base) {
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    $files = @{}
    New-Item -ItemType Directory -Force -Path (Join-Path $testBuild 'base') | Out-Null
    foreach ($file in 'object_motion.hpp', 'soldier_host.hpp') {
      $files[$file] = Join-Path $testBuild "base\$file"
      $text = (& git -C $repairRoot show "${Base}:src/games/twattila/$file") -join "`n"
      if ($LASTEXITCODE -ne 0) { throw "no $file in $Base" }
      [IO.File]::WriteAllText($files[$file], "$text`n")
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags /DMOTION_RIGID_BASE (New-Overlay -Name 'base' -Files $files) @includes @sources /Fe:motion_rigid_base.exe @libraries
    if ($LASTEXITCODE -ne 0) { throw "motion rigid compile with $Base failed" }
  }
  if ($Controls.Count -ne 0) {
    # Every fault of the list, whatever -Faults names: one program for all.
    $files = @{}
    $changed = Join-Path $testBuild 'faults\src\games\twattila'
    New-Item -ItemType Directory -Force -Path $changed | Out-Null
    foreach ($group in $switches | Group-Object { if ($_.File) { $_.File } else { 'object_motion.hpp' } }) {
      $header = [IO.File]::ReadAllText((Join-Path $twattila $group.Name)).Replace("`r`n", "`n")
      $planted = $header
      foreach ($control in $group.Group) {
        # Once in the tree's header, and still once behind the switches before it: none may stand in another's text.
        foreach ($text in $header, $planted) {
          if (([regex]::Matches($text, [regex]::Escape($control.From))).Count -ne 1) { throw "$($group.Name) has no single '$($control.From)' ($($control.Name))" }
        }
        $planted = $planted.Replace($control.From, $control.To)
      }
      $files[$group.Name] = Join-Path $changed $group.Name
      [IO.File]::WriteAllText($files[$group.Name], $planted)
    }
    $texts = ($switches | ForEach-Object { $_.To }) -join "`n"
    foreach ($control in $Controls) { if (-not $texts.Contains("PLANTED($($control.Name))")) { throw "no switch for $($control.Name)" } }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags "/FI$PSScriptRoot\..\tw_fault_switch.hpp" (New-Overlay -Name 'faults' -Files $files) @includes @sources /Fe:motion_rigid_faults.exe @libraries
    if ($LASTEXITCODE -ne 0) { throw 'motion rigid compile with the planted faults failed' }
  }
}
if ($Step -eq 'build') { return }
if ($NoLock) {
  $free = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
  if ($free -lt 3072) { throw "only $free MB free RAM (3072 needed)" }
}
$dump = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso'
if ($Cost -or $SeaTake -or $CardsTake -or $Base) {
  $record = $null
  if (-not $NoLock) {
    Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_motion_rigid (GPU)' -Kind $(if ($Cost) { 'exclusive' } else { 'shared' }) -SettleS 0 -NeedVramGb 3 -NeedRamGb 3
  }
  try {
    if ($Base) {
      $exits = @()
      $calls = @{}
      foreach ($name in 'motion_rigid_base', 'motion_rigid', 'motion_rigid_faults') {
        $env:RENODX_TW_CALLS_FILE = Join-Path $testBuild "$name.calls.txt"
        $fault = @(if ($name -eq 'motion_rigid_faults') { '--planted', 'provoking_cards_every_card' })
        & (Join-Path $testBuild "$name.exe") $twattila $dump provoking_same @fault
        $exits += $LASTEXITCODE
        $calls[$name] = [IO.File]::ReadAllText($env:RENODX_TW_CALLS_FILE)
      }
      $env:RENODX_TW_CALLS_FILE = $null
      $same = $calls['motion_rigid'] -ceq $calls['motion_rigid_base']
      $caught = $calls['motion_rigid_faults'] -cne $calls['motion_rigid_base']
      "$(if ($same) { 'PASS' } else { 'FAIL' })  T-PROVOKING same: calls, bindings and pixels of $Base ($($calls['motion_rigid'].Length) characters)"
      "$(if ($caught) { 'PASS' } else { 'FAIL' })  CONTROL T-PROVOKING same: on every card must differ"
      if (-not $same -or -not $caught) { $exits += 1 }
    } elseif ($Cost) {
      & (Join-Path $testBuild 'motion_rigid.exe') $twattila $dump cost
      $exits = @($LASTEXITCODE)
      & (Join-Path $testBuild 'motion_rigid_faults.exe') $twattila $dump cost $Rope half_motion --planted half_motion
      $exits += $LASTEXITCODE
    } elseif ($SeaTake) {
      & (Join-Path $testBuild 'motion_rigid.exe') $twattila $dump sea_p7 $SeaTake $SeaMotion
      $exits = @($LASTEXITCODE)
    } else {
      & (Join-Path $testBuild 'motion_rigid.exe') $twattila $dump cards_take $CardsTake
      $exits = @($LASTEXITCODE)
    }
  } finally {
    if ($record) { Exit-GpuLock -Record $record }
  }
} else {
  # The whole in three runs: the two longest parts, and all but these.
  # A planted fault with a Scene draws that one of "numbers" alone, from the program's start; so does the same program without a fault, which must pass there.
  $shares = @(if ($Parts -eq 'all') { 'sea', 'numbers', '-sea,numbers' } else { $Parts })
  $runs = @($shares | ForEach-Object { @{ Exe = Join-Path $testBuild 'motion_rigid.exe'; Arguments = $twattila, $dump, $_, $Rope; Note = "tw_motion_rigid $_ (GPU)" } }) +
    @($Controls | Where-Object { $_.Scene } | ForEach-Object { $_.Scene } | Select-Object -Unique | ForEach-Object { @{ Exe = Join-Path $testBuild 'motion_rigid_faults.exe'; Arguments = $twattila, $dump, 'numbers', $Rope, 'none', $_; Note = "tw_motion_rigid numbers: $_ (GPU)" } }) +
    @($Controls | ForEach-Object { @{ Exe = Join-Path $testBuild 'motion_rigid_faults.exe'; Arguments = @($twattila, $dump, $_.Part, $Rope, $_.Name) + @($_.Scene | Where-Object { $_ }) + @('--planted', $_.Name); Note = "tw_motion_rigid $($_.Name) (GPU)" } })
  # Each run's program in a folder of its own: what one writes beside itself (renodx-soldier-numbers.txt, dumped) is not another's.
  foreach ($at in 0..($runs.Count - 1)) {
    $program = $runs[$at].Exe
    $own = Join-Path $testBuild "run\$at"
    New-Item -ItemType Directory -Force -Path $own | Out-Null
    $runs[$at].Exe = Join-Path $own (Split-Path -Leaf $program)
    if (Test-Path -LiteralPath $runs[$at].Exe) { Remove-Item -LiteralPath $runs[$at].Exe }
    New-Item -ItemType HardLink -Path $runs[$at].Exe -Target $program | Out-Null
  }
  $exits = @()
  Invoke-SideBySide -Runs $runs -AtOnce $AtOnce -VramGb 3 -RamGb 3 -Minutes 30 -Script $PSCommandPath -NoLock:$NoLock | ForEach-Object {
    $_.Lines
    $exits += $_.Code
  }
}
if (($exits | Where-Object { $_ -ne 0 }).Count -ne 0) { throw "motion rigid test failed (exits $($exits -join ', '))" }
"MOTION RIGID: every row of parts '$Parts' PASS"
