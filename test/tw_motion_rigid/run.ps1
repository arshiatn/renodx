# Rigid objects' motion by place and the word "known / not known" (tests.cpp: the bars), through object_motion.hpp and this
# tree's shader files, 3840 x 2160. Needs the game's shader dump (bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso,
# not in the repository; $Rope: 0xDF98CBDF.ps_5_0's .cso and decompiled .hlsl, a shader the dump has not). The exes in tools\tw\testbin\tw_motion_rigid\<worktree> (the maintainer's excluded folder): this tree's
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
# -Faults: only these of $Controls (names, 'none': the test alone). The exes run side by side, at most -AtOnce, each with a ticket of its own.
param([switch]$NoLock, [switch]$Cost, [string]$SeaTake = '', [string]$SeaMotion = '', [string]$CardsTake = '', [string]$OutDir = '', [string]$Parts = 'all', [string]$Faults = 'all', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [int]$AtOnce = 6)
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
  @{ Name = 'always_known'; Part = 'kinds'; From = '((has_word ? may_know : objects.previous_placements) ? 1u : 0u)'; To = '1u' },
  @{ Name = 'mixed_textures'; Part = 'kinds'; From = 'history_views = textures_now;'; To = '' },
  @{ Name = 'anchors_bound'; Part = 'kinds'; From = 'native->OMSetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, static_cast<UINT>(NO_CAPTURE.size()), NO_CAPTURE.data(), nullptr);'; To = '' },
  @{ Name = 'views_kept'; Part = 'kinds'; From = 'const bool set_views = captures || !std::ranges::equal('; To = 'const bool set_views = !std::ranges::equal(' },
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
  @{ Name = 'numbers_wrong_block'; Part = 'numbers'; From = 'soldiers.draws.back().first_record * soldier_motion::RECORD_BYTES'; To = '0 * soldier_motion::RECORD_BYTES' },
  @{ Name = 'numbers_half'; Part = 'numbers'; From = '(soldiers.shaders || objects.sea.pixels) ? DXGI_FORMAT_R32G32_FLOAT : drawn_motion_format'; To = 'false ? DXGI_FORMAT_R32G32_FLOAT : drawn_motion_format' },
  @{ Name = 'numbers_page_kept'; Part = 'numbers'; From = 'soldier_motion::NotePageWritten(texture, &objects.soldiers.pages);'; To = '' },
  @{ Name = 'numbers_of_the_vertex'; Part = 'numbers'; From = '(by_triangle ? version.with_record : version.with_vertex_number).Get();'; To = 'version.with_vertex_number.Get();' },
  @{ Name = 'numbers_own_one_unsaid'; Part = 'numbers'; From = 'const bool by_triangle = own_number || state.soldier.geometry_shader;'; To = 'const bool by_triangle = state.soldier.geometry_shader != nullptr;' },
  @{ Name = 'numbers_every_card'; Part = 'numbers'; From = 'soldier_motion::PrimitiveId::OTHER_CARDS && !dlaa_bridge::OnNvidia());'; To = 'soldier_motion::PrimitiveId::OTHER_CARDS);' },
  @{ Name = 'numbers_ring_map'; Part = 'numbers'; From = '(numbered ? 0u : mesh_key), ((has_word'; To = '(numbered ? soldiers.records.grown + static_cast<uint32_t>(soldiers.draws.size()) : mesh_key), ((has_word' },
  @{ Name = 'numbers_draws_kept'; Part = 'numbers'; From = "  soldiers.draws.clear();`n  soldiers.mesh_copies = {};`n"; To = '' },
  @{ Name = 'numbers_last_page_kept'; Part = 'numbers'; From = 'objects.soldiers.last_page = soldier_motion::NO_SLOT;'; To = '' },
  @{ Name = 'numbers_last_page_old_way'; Part = 'numbers'; From = 'objects.soldiers.last_page = soldier_motion::NO_SLOT;'; To = 'if (numbered) objects.soldiers.last_page = soldier_motion::NO_SLOT;' },
  @{ Name = 'numbers_pages_held'; Part = 'numbers'; From = 'soldiers.pages.pages.clear();'; To = '' },
  @{ Name = 'fetch_layout_left'; Part = 'numbers'; From = "    if (bound_input_layout != game_input_layout) {`n      native->IASetInputLayout(game_input_layout.Get());`n    }`n"; To = '' },
  @{ Name = 'fetch_layout_found_as_bound'; Part = 'numbers'; From = 'game_input_layout = GameBinding(bound_input_layout.Get(), kept.our_input_layout, kept.input_layout);'; To = 'game_input_layout = bound_input_layout;' },
  @{ Name = 'fetch_wrong_row'; Part = 'numbers'; From = '.row_offset = row_offset, .first_instance'; To = '.row_offset = 0, .first_instance' },
  @{ Name = 'numbers_one_material'; Part = 'numbers'; From = '.material = fold(material)};'; To = '.material = 0};' },
  @{ Name = 'numbers_front_unread'; Part = 'numbers'; From = 'rasterizer_desc.FrontCounterClockwise == FALSE || '; To = 'true || ' },
  @{ Name = 'passes_no_swap'; Part = 'numbers'; From = '    drawn.swap(resolved);'; To = '' },
  @{ Name = 'passes_sea_no_swap'; Part = 'numbers'; From = "    soldier_motion::RestoreComputeState(native, game);`n    swap_pairs();`n  }`n  return"; To = "    soldier_motion::RestoreComputeState(native, game);`n  }`n  return" },
  @{ Name = 'passes_no_keys'; Part = 'numbers'; From = 'soldiers.keys.assign(keys.begin(), keys.end());'; To = '' },
  @{ Name = 'passes_keys_kept'; Part = 'numbers'; From = "  soldiers.keys.clear();`n  soldiers.moves.clear();`n"; To = '' },
  @{ Name = 'passes_mesh_written'; Part = 'numbers'; From = '  Target(native.Get(), frame);'; To = '' },
  @{ Name = 'passes_waiting_left'; Part = 'numbers'; From = '  internal::LookUpSoldiers(native.Get());'; To = '' },
  @{ Name = 'passes_slots_left'; Part = 'numbers'; From = "soldier_motion::RestoreComputeState(native, game);`n    if (FAILED"; To = 'if (FAILED' },
  @{ Name = 'passes_resolve_only'; Part = 'numbers'; From = '  if (soldiers.passes && soldiers.frame == frame && soldiers.resolved_draws < soldiers.draws.size()) {'; To = '  if (soldiers.passes && soldiers.frame == frame && soldiers.resolved_draws == 0) {' },
  @{ Name = 'passes_any_form'; Part = 'numbers'; From = 'if (refused && refused_by_geometry) {'; To = 'if (refused) {' },
  @{ Name = 'passes_all_by_geometry'; Part = 'numbers'; From = 'std::ranges::any_of(soldiers.draws, &soldier_motion::Draw::by_geometry)'; To = 'std::ranges::all_of(soldiers.draws, &soldier_motion::Draw::by_geometry)' },
  @{ Name = 'passes_meshes_held'; Part = 'numbers'; From = 'soldiers.passes->mesh_views.views.clear();'; To = '' },
  @{ Name = 'numbers_gone_unasked'; Part = 'numbers'; From = '!by_primitive_id && gone != nullptr && '; To = 'false && gone != nullptr && ' },
  @{ Name = 'numbers_vertex_first'; Part = 'numbers'; From = 'if (state.shaders.soldiers->primitive_id_first && !own_number'; To = 'if (false && !own_number' },
  @{ Name = 'numbers_first_unsaid'; Part = 'numbers'; From = "        own_number = true;`n"; To = '' },
  @{ Name = 'surface_wrong_normal'; Part = 'surface'; File = 'surface_export.hpp'; From = 'move(NORMAL, 0x7, colour, shader->normal);'; To = 'move(NORMAL, 0x7, colour, shader->albedo);' },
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
  @{ Name = 'cards_no_depth_target'; Part = 'cards'; From = 'drawn_targets[dxbc::MOTION_DEPTH_TARGET] = objects.drawn_depth_rtv.Get();'; To = 'drawn_targets[dxbc::MOTION_DEPTH_TARGET] = nullptr;' }
)
if ($Faults -notin 'all', 'none') {
  $unknown = @($Faults.Split(',') | Where-Object { $_ -notin $Controls.Name })
  if ($unknown) { throw "no planted fault: $($unknown -join ', ')" }
}
$Controls = @($Controls | Where-Object { ($Parts -eq 'all' -or $Parts.Split(',') -contains $_.Part) -and ($Faults -eq 'all' -or $Faults.Split(',') -contains $_.Name) })
. (Join-Path $PSScriptRoot '..\tw_side_by_side.ps1')
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $testBuild
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations')
  $includes = @('/I', $repairRoot, '/I', $twattila, '/I', "$repairRoot\external\reshade", '/I', "$repairRoot\external\frozen\include", '/I', "$repairRoot\external\Detours\include", '/I', "$repairRoot\external\gtl\include", '/I', "$repairRoot\external\json\include")
  $libraries = @('/link', '/OPT:REF', '/OPT:ICF', 'user32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib', 'advapi32.lib')
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags @includes "$PSScriptRoot\tests.cpp" /Fe:motion_rigid.exe @libraries
  if ($LASTEXITCODE -ne 0) { throw 'motion rigid test compile failed' }
  $programs = @(foreach ($control in $Controls) {
    $file = $(if ($control.File) { $control.File } else { 'object_motion.hpp' })
    $header = [IO.File]::ReadAllText((Join-Path $twattila $file)).Replace("`r`n", "`n")
    if (([regex]::Matches($header, [regex]::Escape($control.From))).Count -ne 1) { throw "$file has no single '$($control.From)'" }
    $changed = Join-Path $testBuild "$($control.Name)\src\games\twattila"
    New-Item -ItemType Directory -Force -Path $changed | Out-Null
    Copy-Item -LiteralPath (Join-Path $twattila 'object_motion.hpp') -Destination $changed -Force  # it includes a changed file beside it
    [IO.File]::WriteAllText((Join-Path $changed $file), $header.Replace($control.From, $control.To))
    # An object file of its own: two are compiled at once.
    @{ Exe = 'C:\Program Files\LLVM\bin\clang-cl.exe'; Note = $control.Name; Folder = $testBuild
      Arguments = $flags + @('/I', (Join-Path $testBuild $control.Name)) + $includes + @("$PSScriptRoot\tests.cpp", "/Fo$(Join-Path $testBuild $control.Name)\tests.obj", "/Fe:motion_rigid_$($control.Name).exe") + $libraries }
  })
  $index = 0
  Invoke-SideBySide -Runs $programs -AtOnce 2 -Minutes 15 -NoTicket | ForEach-Object {
    if ($_.Code -ne 0) { $_.Lines; throw "motion rigid control compile failed ($($programs[$index].Note))" }
    ++$index
  }
}
if ($Step -eq 'build') { return }
$free = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
if ($free -lt 3072) { throw "only $free MB free RAM (3072 needed)" }
$dump = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso'
if ($Cost -or $SeaTake -or $CardsTake) {
  $record = $null
  if (-not $NoLock) {
    Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_motion_rigid (GPU)' -Kind $(if ($Cost) { 'exclusive' } else { 'shared' }) -SettleS 0 -NeedVramGb 3 -NeedRamGb 3
  }
  try {
    if ($Cost) {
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
  $runs = @($shares | ForEach-Object { @{ Exe = Join-Path $testBuild 'motion_rigid.exe'; Arguments = $twattila, $dump, $_, $Rope; Note = "tw_motion_rigid $_ (GPU)" } }) +
    @($Controls | ForEach-Object { @{ Exe = Join-Path $testBuild "motion_rigid_$($_.Name).exe"; Arguments = $twattila, $dump, $_.Part, $Rope, $_.Name; Note = "tw_motion_rigid $($_.Name) (GPU)" } })
  $exits = @()
  Invoke-SideBySide -Runs $runs -AtOnce $AtOnce -VramGb 3 -RamGb 3 -Minutes 30 -Script $PSCommandPath -NoLock:$NoLock | ForEach-Object {
    $_.Lines
    $exits += $_.Code
  }
}
if (($exits | Where-Object { $_ -ne 0 }).Count -ne 0) { throw "motion rigid test failed (exits $($exits -join ', '))" }
"MOTION RIGID: every row of parts '$Parts' PASS"
