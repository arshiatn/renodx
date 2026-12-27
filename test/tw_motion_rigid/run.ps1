# Rigid objects' motion by place and the word "known / not known" (tests.cpp: the bars), through object_motion.hpp and this
# tree's shader files, 3840 x 2160. Needs the game's shader dump (bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso,
# not in the repository; $Rope: the .cso and decompiled .hlsl of tests.cpp's ROPE_SHADERS). The exes in tools\tw\testbin\tw_motion_rigid\<worktree> (the maintainer's excluded folder): this tree's
# header, and a copy of it (or of the control's File) for each of $Controls with that one line changed, which runs its one part as a CONTROL.
# The GPU run holds a shared ticket of tools/tw's GPU lock (-Cost an exclusive one: timed draws, ruling V37); -NoLock:
# the caller holds the lock already. -Parts: only these (tests.cpp main, "word,old").
# Below 3 GB of free RAM it stops (peak: 2.0 GB, WARP, 12-22).
# -Step build: the exes alone (through the build queue), run: what is built. -Cost (ruling V34): only V27's cost arm, the part
# "cost" in this exe (the in-draw motion in R32G32_FLOAT) and in half_motion's (R16G16_FLOAT): untimed numbers, not a gate;
# for numbers to keep, run it in a quiet window (no agents).
# -SeaTake <a recording's folder with frame_29904 and frame_29905> -SeaMotion <file>: only the part "sea_p7" (sea.hpp), which writes the file for
# test\tw_game_draws\run.ps1 -Motion. -OutDir: where the exes are.
# -CardsTake <a "draws" take's folder with far soldiers in its first two frames>: only the part "cards_take" (cards.hpp).
# Part "provoking" (provoking.hpp) with RENODX_TW_TEST_LAYER=1 in the environment: on a debug device, its row "layer" too.
# -Base <commit>: only part "provoking_same" (provoking.hpp): what this tree calls and draws without the provoking index buffer against the same with that
# commit's object_motion.hpp and soldier_host.hpp, byte for byte; with it on every card the two must differ.
# -Faults: only these of $Controls (names, 'none': the test alone). The exes run side by side, at most -AtOnce, each with a ticket and a folder of its own.
param([switch]$NoLock, [switch]$Cost, [string]$SeaTake = '', [string]$SeaMotion = '', [string]$CardsTake = '', [string]$OutDir = '', [string]$Parts = 'all', [string]$Faults = 'all', [string]$Base = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [int]$AtOnce = 6)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_motion_rigid'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
if ($OutDir) { $testBuild = $OutDir }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$Rope = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\rope_net_shader'
$twattila = Join-Path $repairRoot 'src\games\twattila'
$Controls = @(
  @{ Name = 'eight_rings'; Part = 'rings'; From = 'constexpr size_t MOTION_RINGS = 64;'; To = 'constexpr size_t MOTION_RINGS = 8;' },
  @{ Name = 'no_camera'; Part = 'camera'; From = 'frame_history::KeepCamera(device, native, camera, std::addressof(objects.cameras[frame & 1]));'; To = '' },
  @{ Name = 'no_reread'; Part = 'word'; From = "note_camera(camera);`n        if (!host_view(camera, &view)) return false;"; To = 'note_camera(camera);' },
  @{ Name = 'half_motion'; Part = 'word'; From = 'drawn_motion_format = DXGI_FORMAT_R32G32_FLOAT;'; To = 'drawn_motion_format = DXGI_FORMAT_R16G16_FLOAT;' },
  @{ Name = 'redrawn_with_word'; Part = 'word'; From = 'if (!in_draw && has_word) {'; To = 'if (false) {' },
  @{ Name = 'replay_with_word'; Part = 'word'; From = '*draw_again = !has_word;'; To = '*draw_again = true;' },
  @{ Name = 'see_through_writes'; Part = 'word'; From = 'final_surface ? D3D11_COLOR_WRITE_ENABLE_ALL : 0'; To = 'true ? D3D11_COLOR_WRITE_ENABLE_ALL : 0' },
  @{ Name = 'equal_left_out'; Part = 'word'; From = ' || depth_desc.DepthFunc == D3D11_COMPARISON_EQUAL;'; To = ';' },
  @{ Name = 'see_through_redrawn'; Part = 'old'; From = 'if (!in_draw && !final_surface) {'; To = 'if (false) {' },
  @{ Name = 'see_through_unrecorded'; Part = 'old'; From = 'if (shader.kind != MotionKind::RIGID || !record) {'; To = 'if (true) {' },
  @{ Name = 'always_known'; Part = 'kinds'; From = '((has_word ? may_know : objects.previous_placements) ? 1u : 0u)'; To = '1u' },
  @{ Name = 'mixed_textures'; Part = 'kinds'; From = 'history_views = textures_now;'; To = '' },
  @{ Name = 'anchors_bound'; Part = 'kinds'; From = 'native->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, static_cast<UINT>(NO_CAPTURE.size()), NO_CAPTURE.data(), nullptr);'; To = '' },
  @{ Name = 'views_kept'; Part = 'kinds'; From = 'const bool set_views = captures || !std::ranges::equal('; To = 'const bool set_views = !std::ranges::equal(' },
  @{ Name = 'unit_tables_always'; Part = 'kinds'; From = 'shader.kind == MotionKind::UNIT && objects.unit_pixel_shader && !objects.bone_key_uavs[0]'; To = 'objects.unit_pixel_shader && !objects.bone_key_uavs[0]' },
  @{ Name = 'eye_kept_on_cut'; Part = 'grass'; From = '      constants.previous_eye = constants.eye;'; To = '' },
  @{ Name = 'push_missed'; Part = 'kept'; From = 'known.fetch_and(~slots, std::memory_order_relaxed);'; To = '' },
  @{ Name = 'all_stages_missed'; Part = 'kept'; From = '(stages & reshade::api::shader_stage::vertex) == 0'; To = 'stages != reshade::api::shader_stage::vertex' },
  @{ Name = 'uav_missed'; Part = 'kept'; From = "unordered_access_view) {`n    kept_views.store(0, std::memory_order_relaxed);"; To = 'unordered_access_view) {' },
  @{ Name = 'targets_missed'; Part = 'kept'; From = 'kept_views.store(0, std::memory_order_relaxed);  // a target'; To = '// a target' },
  @{ Name = 'unseen_known'; Part = 'kept'; From = '(set_views ? (known_views & ~view_slots) : (known_views | view_slots))'; To = '(known_views | view_slots)' },
  @{ Name = 'page_missed'; Part = 'kept'; From = '(known_views & 1u) != 0 && objects.last_animation_map'; To = '(known_views & 1u) != 0' },
  @{ Name = 'run_end_missed'; Part = 'kept'; From = '!bindings_kept.load(std::memory_order_relaxed) || state.objects.context != native'; To = 'state.objects.context != native' },
  @{ Name = 'context_missed'; Part = 'kept'; From = '!bindings_kept.load(std::memory_order_relaxed) || state.objects.context != native'; To = '!bindings_kept.load(std::memory_order_relaxed)' },
  @{ Name = 'present_missed'; Part = 'kept'; From = 'internal::ForgetKeptSlots();'; To = '' },
  @{ Name = 'present_views_missed'; Part = 'kept'; From = "  kept_views.store(0, std::memory_order_relaxed);`n  kept_buffers.store("; To = '  kept_buffers.store(' },
  @{ Name = 'many_missed'; Part = 'kept'; From = 'update.count >= 32u ? UINT32_MAX'; To = 'update.count >= 32u ? 0u' },
  @{ Name = 'push_not_registered'; Part = 'kept'; From = 'reshade::register_event<reshade::addon_event::push_descriptors>(internal::OnPushDescriptors);'; To = '' },
  @{ Name = 'effects_not_registered'; Part = 'kept'; From = 'reshade::register_event<reshade::addon_event::reshade_finish_effects>(internal::OnFinishEffects);'; To = '' },
  @{ Name = 'camera_made_anew'; Part = 'kept'; From = 'std::addressof(objects.cameras[frame & 1])'; To = '&objects.cameras[frame & 1]' },
  @{ Name = 'game_constants_lost'; Part = 'kept'; From = 'ID3D11Buffer* game_vs_constants = kept.vs_constants.Get();'; To = 'ID3D11Buffer* game_vs_constants = nullptr;' },
  @{ Name = 'game_camera_lost'; Part = 'kept'; From = '(CameraOurs(objects, bound_vs_camera) ? kept.vs_camera.Get() : bound_vs_camera)'; To = '(CameraOurs(objects, bound_vs_camera) ? nullptr : bound_vs_camera)' },
  @{ Name = 'game_views_lost'; Part = 'kept'; From = 'GameBinding(bound_views[slot], kept.our_views[slot], kept.motion_views[slot]);'; To = 'GameBinding(bound_views[slot], kept.our_views[slot], ComPtr<ID3D11ShaderResourceView>());' },
  @{ Name = 'geometry_left'; Part = 'soldier'; From = "  } else {`n    RestoreSoldierBindings(native);`n  }"; To = '  }' },
  @{ Name = 'geometry_not_restored'; Part = 'soldier'; From = "  RestoreSoldierBindings(native);`n  ComPtr<ID3D11PixelShader> pixel_shader;"; To = '  ComPtr<ID3D11PixelShader> pixel_shader;' },
  @{ Name = 'numbers_wrong_block'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'soldiers.draws.back().first_record * soldier_motion::RECORD_BYTES'; To = '0 * soldier_motion::RECORD_BYTES' },
  @{ Name = 'numbers_half'; Part = 'numbers'; Scene = 'by the vertex number, 16-bit motion asked for'; From = '(soldiers.shaders || objects.sea.pixels) ? DXGI_FORMAT_R32G32_FLOAT : drawn_motion_format'; To = 'false ? DXGI_FORMAT_R32G32_FLOAT : drawn_motion_format' },
  @{ Name = 'numbers_page_kept'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'soldier_motion::NotePageWritten(texture, &objects.soldiers.pages);'; To = '' },
  @{ Name = 'numbers_of_the_vertex'; Part = 'numbers'; Scene = 'behind a geometry shader'; From = '(by_triangle ? version.with_record : version.with_vertex_number).Get();'; To = 'version.with_vertex_number.Get();' },
  @{ Name = 'numbers_own_one_unsaid'; Part = 'numbers'; Scene = 'by SV_PrimitiveID'; From = 'const bool by_triangle = own_number || state.soldier.geometry_shader || order;'; To = 'const bool by_triangle = state.soldier.geometry_shader || order;' },
  @{ Name = 'numbers_every_card'; Part = 'numbers'; Scene = 'behind a geometry shader'; From = 'soldier_motion::PrimitiveId::OTHER_CARDS && !dlaa_bridge::OnNvidia()));'; To = 'soldier_motion::PrimitiveId::OTHER_CARDS));' },
  @{ Name = 'numbers_ring_map'; Part = 'numbers'; Scene = 'by the vertex number'; From = '(numbered ? 0u : mesh_key), ((has_word'; To = '(numbered ? soldiers.records.grown + static_cast<uint32_t>(soldiers.draws.size()) : mesh_key), ((has_word' },
  @{ Name = 'numbers_draws_kept'; Part = 'numbers'; Scene = 'by the vertex number'; From = "  soldiers.draws.clear();`n  soldiers.mesh_copies = {};`n"; To = '' },
  @{ Name = 'numbers_last_page_kept'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'objects.soldiers.last_page = soldier_motion::NO_SLOT;'; To = '' },
  @{ Name = 'numbers_last_page_old_way'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'objects.soldiers.last_page = soldier_motion::NO_SLOT;'; To = 'if (numbered) objects.soldiers.last_page = soldier_motion::NO_SLOT;' },
  @{ Name = 'numbers_pages_held'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'soldiers.pages.pages.clear();'; To = '' },
  @{ Name = 'fetch_layout_left'; Part = 'numbers'; Scene = 'behind NVIDIA''s fast geometry shader, the vertices read by the shader'; From = "    if (bound_input_layout != game_input_layout) {`n      native->IASetInputLayout(game_input_layout.Get());`n    }`n"; To = '' },
  @{ Name = 'fetch_layout_found_as_bound'; Part = 'numbers'; Scene = 'behind NVIDIA''s fast geometry shader, the vertices read by the shader'; From = 'game_input_layout = GameBinding(bound_input_layout.Get(), kept.our_input_layout, kept.input_layout);'; To = 'game_input_layout = bound_input_layout;' },
  @{ Name = 'fetch_layout_made_again'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'soldier_motion.hpp'; From = '&fetch.with_record, std::addressof(shaders->fetch_layout))'; To = '&fetch.with_record, &shaders->fetch_layout)' },
  @{ Name = 'order_layout_made_again'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'soldier_motion.hpp'; From = 'std::addressof(shaders->order_layout)'; To = '&shaders->order_layout' },
  @{ Name = 'present_waits_for_shaders'; Part = 'numbers'; Scene = 'the shaders'' jobs'; From = '(objects.soldiers.shaders && objects.soldiers.shaders->at_work != 0) || '; To = '' },
  @{ Name = 'present_waits_for_the_check'; Part = 'numbers'; Scene = 'the shaders'' jobs'; From = ' || provoking_index::internal::at_work != 0) return;'; To = ') return;' },
  @{ Name = 'refusal_waits_for_the_check'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'provoking_index.hpp'; From = '  if (internal::at_work == 0) {'; To = '  if (true) {' },
  @{ Name = 'refusal_never_frees'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'provoking_index.hpp'; From = "  if (cancelled && at_work == 0) {`n    Release();`n  }`n"; To = '' },
  @{ Name = 'stop_waits_for_shaders'; Part = 'numbers'; Scene = 'the shaders'' jobs'; File = 'fast_geometry_shader.hpp'; From = 'if (state.work && !state.work->done.load()) {'; To = 'if (false) {' },
  @{ Name = 'fetch_wrong_row'; Part = 'numbers'; Scene = 'behind NVIDIA''s fast geometry shader, the vertices read by the shader'; From = '.row_offset = row_offset, .first_instance'; To = '.row_offset = 0, .first_instance' },
  @{ Name = 'numbers_one_material'; Part = 'numbers'; Scene = 'by the vertex number'; From = '.material = fold(material)};'; To = '.material = 0};' },
  @{ Name = 'numbers_front_unread'; Part = 'numbers'; Scene = 'by the vertex number'; From = 'rasterizer_desc.FrontCounterClockwise == FALSE || '; To = 'true || ' },
  @{ Name = 'passes_no_swap'; Part = 'numbers'; Scene = 'the upscaler alone reads'; From = '    drawn.swap(resolved);'; To = '' },
  @{ Name = 'passes_sea_no_swap'; Part = 'numbers'; Scene = 'T-SEA with soldiers before and behind it, one reader at the end'; From = "    soldier_motion::RestoreComputeState(native, game);`n    swap_pairs();`n  }`n  return"; To = "    soldier_motion::RestoreComputeState(native, game);`n  }`n  return" },
  @{ Name = 'passes_no_keys'; Part = 'numbers'; Scene = 'by the plugin''s numbers, at 0.1 s a frame'; From = 'soldiers.keys.assign(keys.begin(), keys.end());'; To = '' },
  @{ Name = 'passes_keys_kept'; Part = 'numbers'; Scene = 'by the plugin''s numbers, none for the last frame, all at rest in it'; From = "  soldiers.keys.clear();`n  soldiers.moves.clear();`n"; To = '' },
  @{ Name = 'passes_mesh_written'; Part = 'numbers'; Scene = 'their mesh written before the reader'; From = '  Target(native.Get(), frame);'; To = '' },
  @{ Name = 'passes_waiting_left'; Part = 'numbers'; Scene = 'soldiers after Resolve, no reader until the last frame'; From = '  internal::LookUpSoldiers(native.Get());'; To = '' },
  @{ Name = 'passes_slots_left'; Part = 'numbers'; Scene = 'the upscaler alone reads'; From = "soldier_motion::RestoreComputeState(native, game);`n    if (FAILED"; To = 'if (FAILED' },
  @{ Name = 'passes_resolve_only'; Part = 'numbers'; Scene = 'a reader in the middle'; From = '  if (soldiers.passes && soldiers.frame == frame && soldiers.resolved_draws < soldiers.draws.size()) {'; To = '  if (soldiers.passes && soldiers.frame == frame && soldiers.resolved_draws == 0) {' },
  @{ Name = 'passes_any_form'; Part = 'numbers'; Scene = 'other triangles in five frames, by the vertex number'; From = 'if (refused && refused_by_geometry) {'; To = 'if (refused) {' },
  @{ Name = 'passes_all_by_geometry'; Part = 'numbers'; Scene = 'other triangles in five frames, behind a geometry shader, one shader locked'; From = 'std::ranges::any_of(soldiers.draws, &soldier_motion::Draw::by_geometry)'; To = 'std::ranges::all_of(soldiers.draws, &soldier_motion::Draw::by_geometry)' },
  @{ Name = 'passes_meshes_held'; Part = 'numbers'; Scene = 'the upscaler alone reads'; From = 'soldiers.passes->mesh_views.views.clear();'; To = '' },
  @{ Name = 'numbers_gone_unasked'; Part = 'numbers'; Scene = 'NVIDIA''s functions missing'; From = '!by_primitive_id && gone != nullptr && '; To = 'false && gone != nullptr && ' },
  @{ Name = 'numbers_vertex_first'; Part = 'numbers'; Scene = 'SV_PrimitiveID while NVIDIA''s shader has no answer'; From = 'if (state.shaders.soldiers->primitive_id_first && !own_number'; To = 'if (false && !own_number' },
  @{ Name = 'numbers_first_unsaid'; Part = 'numbers'; Scene = 'SV_PrimitiveID while NVIDIA''s shader has no answer'; From = "        own_number = true;`n"; To = '' },
  @{ Name = 'surface_wrong_normal'; Part = 'surface'; File = 'surface_export.hpp'; From = 'shader->normal_first + 2, shader->normal_first), shader->normal);'; To = 'shader->normal_first + 2, shader->normal_first), shader->albedo);' },
  @{ Name = 'surface_tdd_sm5_early'; Part = 'surface'; File = 'surface_export.hpp'; From = '.token = 1281,'; To = '.token = 1274,' },
  @{ Name = 'surface_tdd_sm41_early'; Part = 'surface'; File = 'surface_export.hpp'; From = '.token = 1267,'; To = '.token = 1260,' },
  @{ Name = 'surface_tdd_sm4_first'; Part = 'surface'; File = 'surface_export.hpp'; From = '.normal_first = 1,'; To = '.normal_first = 0,' },
  @{ Name = 'surface_not_cleared'; Part = 'surface'; From = 'native->ClearRenderTargetView(depth.Get(), NOT_DRAWN.data());'; To = '' },
  @{ Name = 'motion_not_cleared'; Part = 'surface'; From = '  internal::ClearMotion(native.Get(), &objects);'; To = '' },
  @{ Name = 'motion_cleared_late'; Part = 'surface'; From = "  if (!objects.motion_cleared) {`n    ClearMotion"; To = "  {`n    ClearMotion" },
  @{ Name = 'surface_always'; Part = 'surface'; From = 'surface = surface_targets.load(std::memory_order_relaxed) && '; To = 'surface = ' },
  @{ Name = 'surface_stays_bound'; Part = 'surface'; From = 'std::ranges::equal(surface_slots, state.in_draw.surface_slots)'; To = 'true' },
  @{ Name = 'surface_in_the_games'; Part = 'surface'; From = 'std::ranges::fill(surface_slots, nullptr);'; To = '' },
  @{ Name = 'surface_blended'; Part = 'surface'; From = 'return !target.BlendEnable && target.RenderTargetWriteMask'; To = 'return target.RenderTargetWriteMask' },
  @{ Name = 'scale_yes_past'; Part = 'scale'; From = '.campaign = frame_history::PlacementWord(frame_history::campaign_metre),'; To = '.campaign = (frame_history::PlacementWord(frame_history::campaign_metre) != 0 ? 1u : 0u),' },
  @{ Name = 'scale_yes_rigid'; Part = 'scale'; From = 'frame_history::PlacementWord(frame_history::campaign_metre), pass};'; To = '(frame_history::PlacementWord(frame_history::campaign_metre) != 0 ? 1u : 0u), pass};' },
  @{ Name = 'stands_unasked'; Part = 'standing'; From = 'frame_history::PlacementWord(frame_history::campaign_metre), pass};'; To = 'frame_history::PlacementWord(frame_history::campaign_metre), 1u};' },
  @{ Name = 'figure_drawn_at_the_maps'; Part = 'kinds'; From = 'shader.kind == MotionKind::UNIT ? frame_history::campaign_figure_metre : frame_history::campaign_metre'; To = 'frame_history::campaign_metre' },
  @{ Name = 'figure_recorded_at_the_maps'; Part = 'kinds'; From = 'campaign = frame_history::PlacementWord(frame_history::campaign_figure_metre);'; To = 'campaign = frame_history::PlacementWord(frame_history::campaign_metre);' },
  @{ Name = 'cards_table_late'; Part = 'cards'; File = 'soldier_passes.hpp'; From = 'passes->keys_frame == table.frame'; To = '(passes->keys_frame != 0 && passes->keys_frame + 1 >= table.frame)' },
  @{ Name = 'cards_no_depth_target'; Part = 'cards'; From = 'drawn_targets[dxbc::MOTION_DEPTH_TARGET] = objects.drawn_depth_rtv.Get();'; To = 'drawn_targets[dxbc::MOTION_DEPTH_TARGET] = nullptr;' },
  @{ Name = 'provoking_list_a_number_lost'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '0x731F, 0x7340'; To = '0x7320, 0x7340' },
  @{ Name = 'provoking_list_any_vendor'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'return gpu.vendor == AMD && std::ranges'; To = 'return std::ranges' },
  @{ Name = 'provoking_cards_raw_everywhere'; Part = 'provoking'; From = '(dlaa_bridge::OnNvidia() || provoking) && dynamic_views);'; To = 'dynamic_views);' },
  @{ Name = 'provoking_cards_key_unasked'; Part = 'provoking'; From = 'soldiers->provoking == soldier_motion::ProvokingIndex::LISTED_CARDS && '; To = '' },
  @{ Name = 'provoking_cards_fetch_row'; Part = 'provoking'; From = 'const bool asks_order = INDEXED && by_provoking'; To = 'const bool asks_order = INDEXED && fetch_vertices.load(std::memory_order_relaxed) && by_provoking' },
  @{ Name = 'provoking_cards_every_card'; Part = 'provoking'; File = 'soldier_host.hpp'; From = ' : soldier_motion::ProvokingIndex::LISTED_CARDS);'; To = ' : soldier_motion::ProvokingIndex::EVERY_CARD);' },
  @{ Name = 'provoking_device_once'; Part = 'provoking'; From = 'const dlaa_bridge::Gpu gpu = dlaa_bridge::ReadGpu(device);'; To = 'static const dlaa_bridge::Gpu gpu = dlaa_bridge::ReadGpu(device);' },
  @{ Name = 'provoking_again_refusal_lost'; Part = 'provoking'; File = 'provoking_index.hpp'; From = "  internal::state.refused = refused;`n"; To = '' },
  @{ Name = 'provoking_draws_refused_rows_unwritten'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '(mapped.pData) + (draw * DRAW_ROWS)'; To = '(mapped.pData)' },
  @{ Name = 'provoking_draws_refused_table_late'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '.order_offset = static_cast<UINT>(*range.order_place * VALUE_BYTES)}'; To = '.order_offset = static_cast<UINT>((*range.order_place + 1) * VALUE_BYTES)}' },
  @{ Name = 'provoking_draws_refused_pool_in_16_bits'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '(*range.index_place - draw.first_index) * VALUE_BYTES)'; To = '(*range.index_place - draw.first_index) * 2)' },
  @{ Name = 'provoking_draws_refused_place_lost'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '.index_offset = static_cast<UINT>((*range.index_place - draw.first_index) * VALUE_BYTES),'; To = '.index_offset = 0,' },
  @{ Name = 'provoking_draws_check_unasked'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '(!checking && state.check.phase != Phase::RIGHT)'; To = 'false' },
  @{ Name = 'provoking_draws_context_left'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'context1->SwapDeviceContextState(game_state.Get(), nullptr);'; To = '' },
  @{ Name = 'provoking_draws_as_in_a_twin'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'place = std::max(place, end);'; To = '' },
  @{ Name = 'provoking_draws_two_forms'; Part = 'provoking'; File = 'provoking_index.hpp'; From = "  // The place is at or behind the start in the game's buffer, so at or behind the draw's first index.`n"; To = "  static uint32_t found = 0;`n  if (!checking && ++found % 2 == 0) return std::nullopt;`n" },
  @{ Name = 'provoking_picture_no_table'; Part = 'provoking'; From = 'drawn_vertex_shader = fetch->with_order.Get();'; To = 'drawn_vertex_shader = fetch->with_record.Get();' },
  @{ Name = 'provoking_write_after_the_return'; Part = 'provoking'; From = "  provoking_index::Forget(reinterpret_cast<ID3D11Resource*>(resource), later);`n  const auto* buffer = reinterpret_cast<const ID3D11Resource*>(resource);`n  if (buffer == nullptr || (waiting_meshes.load(std::memory_order_relaxed) & MeshBit(buffer)) == 0) return;`n"; To = "  const auto* buffer = reinterpret_cast<const ID3D11Resource*>(resource);`n  if (buffer == nullptr || (waiting_meshes.load(std::memory_order_relaxed) & MeshBit(buffer)) == 0) return;`n  provoking_index::Forget(reinterpret_cast<ID3D11Resource*>(resource), later);`n" },
  @{ Name = 'provoking_write_first_range_alone'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '    range = (static_cast<ID3D11Resource*>(range->first.buffer) == buffer ? Drop(range, &gone) : std::next(range));'; To = "    if (static_cast<ID3D11Resource*>(range->first.buffer) == buffer) {`n      Drop(range, &gone);`n      break;`n    }`n    ++range;" },
  @{ Name = 'provoking_write_late_answer'; Part = 'provoking'; File = 'provoking_index.hpp'; From = ' || range->second.version != part.version'; To = '' },
  @{ Name = 'provoking_write_deferred_unheard'; Part = 'provoking'; From = 'reshade::register_event<reshade::addon_event::update_buffer_region_command>(internal::OnUpdateMeshCommand);'; To = '' },
  @{ Name = 'provoking_write_other_device_deaf'; Part = 'provoking'; From = "  if (provoking) {`n    provoking_index::Listen(true);"; To = "  {`n    provoking_index::Listen(provoking);" },
  @{ Name = 'provoking_back_before_the_record'; Part = 'provoking'; From = 'if (our_indices_bound) {'; To = 'if (false) {' },
  @{ Name = 'provoking_back_input_layout'; Part = 'provoking'; From = "  if (kept.our_index_buffer) {`n    internal::RestoreIndexBuffer(native);`n  }`n"; To = '' },
  @{ Name = 'provoking_back_readers'; Part = 'provoking'; File = 'vertex_fetch.hpp'; From = 'if (bound.buffer == nullptr || bound.buffer != order_indices'; To = 'if (true || bound.buffer != order_indices' },
  @{ Name = 'provoking_long_places_kept'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'state.pool.taken.erase(*range->second.index_place);'; To = '' },
  @{ Name = 'provoking_long_growth_slow'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '    pool->capacity = larger;'; To = "    pool->capacity = larger;`n    for (const auto start = std::chrono::steady_clock::now(); std::chrono::steady_clock::now() - start < std::chrono::microseconds(1500);) {}" },
  @{ Name = 'provoking_long_copy_slow'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'state.batches.push_back(std::move(batch));'; To = "state.batches.push_back(std::move(batch));`n    for (const auto start = std::chrono::steady_clock::now(); std::chrono::steady_clock::now() - start < std::chrono::microseconds(1500);) {}" },
  @{ Name = 'provoking_long_mirrored'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'std::array{c, a, b}'; To = 'std::array{a, c, b}' },
  @{ Name = 'provoking_kin_mirrored'; Part = 'provoking'; File = 'provoking_index.hpp'; From = '      range->second.indices = std::move(made);'; To = "      for (size_t at = 0; at < made.size(); at += 3) std::swap(made[at + 1], made[at + 2]);`n      range->second.indices = std::move(made);" },
  @{ Name = 'provoking_unknown_lost_unseen'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'Refuse(std::format("the picture check could not be read (0x{:08X})", static_cast<uint32_t>(result)));'; To = '' },
  @{ Name = 'provoking_unknown_indices_unseen'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'Refuse(std::format("the game''s indices could not be read (0x{:08X})", static_cast<uint32_t>(result)));'; To = '' },
  @{ Name = 'provoking_unknown_check_waits'; Part = 'provoking'; File = 'provoking_index.hpp'; From = 'Refuse("the picture check''s own indices were refused");'; To = '' }
)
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
  $programs = @(foreach ($control in $Controls) {
    $file = $(if ($control.File) { $control.File } else { 'object_motion.hpp' })
    $header = [IO.File]::ReadAllText((Join-Path $twattila $file)).Replace("`r`n", "`n")
    if (([regex]::Matches($header, [regex]::Escape($control.From))).Count -ne 1) { throw "$file has no single '$($control.From)'" }
    $changed = Join-Path $testBuild "$($control.Name)\src\games\twattila"
    New-Item -ItemType Directory -Force -Path $changed | Out-Null
    [IO.File]::WriteAllText((Join-Path $changed $file), $header.Replace($control.From, $control.To))
    # An object folder of its own: two are compiled at once.
    @{ Exe = 'C:\Program Files\LLVM\bin\clang-cl.exe'; Note = $control.Name; Folder = $testBuild
      Arguments = $flags + (New-Overlay -Name $control.Name -Files @{ $file = (Join-Path $changed $file) }) + $includes + $sources + @("/Fo$((Join-Path $testBuild $control.Name).Replace('\', '/'))/", "/Fe:motion_rigid_$($control.Name).exe") + $libraries }
  })
  if ($programs.Count -ne 0) {
    $index = 0
    Invoke-SideBySide -Runs $programs -AtOnce 2 -Minutes 15 -NoTicket | ForEach-Object {
      if ($_.Code -ne 0) { $_.Lines; throw "motion rigid control compile failed ($($programs[$index].Note))" }
      ++$index
    }
  }
}
if ($Step -eq 'build') { return }
$free = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
if ($free -lt 3072) { throw "only $free MB free RAM (3072 needed)" }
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
      foreach ($name in 'motion_rigid_base', 'motion_rigid', 'motion_rigid_provoking_cards_every_card') {
        $env:RENODX_TW_CALLS_FILE = Join-Path $testBuild "$name.calls.txt"
        & (Join-Path $testBuild "$name.exe") $twattila $dump provoking_same
        $exits += $LASTEXITCODE
        $calls[$name] = [IO.File]::ReadAllText($env:RENODX_TW_CALLS_FILE)
      }
      $env:RENODX_TW_CALLS_FILE = $null
      $same = $calls['motion_rigid'] -ceq $calls['motion_rigid_base']
      $caught = $calls['motion_rigid_provoking_cards_every_card'] -cne $calls['motion_rigid_base']
      "$(if ($same) { 'PASS' } else { 'FAIL' })  T-PROVOKING same: calls, bindings and pixels of $Base ($($calls['motion_rigid'].Length) characters)"
      "$(if ($caught) { 'PASS' } else { 'FAIL' })  CONTROL T-PROVOKING same: on every card must differ"
      if (-not $same -or -not $caught) { $exits += 1 }
    } elseif ($Cost) {
      & (Join-Path $testBuild 'motion_rigid.exe') $twattila $dump cost
      $exits = @($LASTEXITCODE)
      & (Join-Path $testBuild 'motion_rigid_half_motion.exe') $twattila $dump cost $Rope half_motion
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
  $shares = @(if ($Parts -eq 'all') { 'sea', 'numbers', '-sea,numbers' } else { $Parts })
  # A planted fault with a Scene draws that one of "numbers" alone, from the program's start; so does the right one, which must pass there.
  $runs = @($shares | ForEach-Object { @{ Exe = Join-Path $testBuild 'motion_rigid.exe'; Arguments = $twattila, $dump, $_, $Rope; Note = "tw_motion_rigid $_ (GPU)" } }) +
    @($Controls | Where-Object { $_.Scene } | ForEach-Object { $_.Scene } | Select-Object -Unique | ForEach-Object { @{ Exe = Join-Path $testBuild 'motion_rigid.exe'; Arguments = $twattila, $dump, 'numbers', $Rope, 'none', $_; Note = "tw_motion_rigid numbers: $_ (GPU)" } }) +
    @($Controls | ForEach-Object { @{ Exe = Join-Path $testBuild "motion_rigid_$($_.Name).exe"; Arguments = @($twattila, $dump, $_.Part, $Rope, $_.Name) + @($_.Scene | Where-Object { $_ }); Note = "tw_motion_rigid $($_.Name) (GPU)" } })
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
