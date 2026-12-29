# The ray tracing core's bindings, lists, locks and rows (tests.cpp: S07 of 12-19), on a D3D11 device. Needs a twattila
# build's include folder (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include.
# The run holds a shared ticket of tools\tw's GPU lock; -NoLock:
# the caller already holds it. Its CONTROLS (parts 10 to 13): one program, unoptimised, of this tree's headers with every fault of $Controls
# written into them behind a switch (tw_fault_switch.hpp; Texts: From, To, ...; With: another fault's texts hold this one's switch too), started once a
# fault with --planted <name>; Cases: the cases of part 11 that must fail. -NoControls: without them; -Small: part 11
# and its controls alone; -Exchange: part 13 and its controls alone; -Only: those controls (by name) of them; -CompileOnly, then -NoCompile: the exes, then their run (the GPU never waited for in a build slot).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$Include = '', [switch]$NoLock, [switch]$NoControls, [switch]$Small, [switch]$CompileOnly, [switch]$NoCompile, [string[]]$Only = @(), [switch]$Exchange)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$triple = if ($Architecture -eq 'amd64') { 'x86_64-pc-windows-msvc' } else { 'i686-pc-windows-msvc' }
$detours = if ($Architecture -eq 'amd64') { 'lib.X64' } else { 'lib.X86' }
# Test programs only in the maintainer's excluded folder, one a worktree: two lanes may build this test at once.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_state_$Architecture"
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$Controls = @(
  @{ Name = 'first_draw'; Texts = @('runtime.main_view_frame == runtime.frame && !runtime.address_space_capture) {', '(PLANTED(first_draw) || runtime.main_view_frame == runtime.frame) && (PLANTED(chain) || !runtime.address_space_capture)) {') },
  @{ Name = 'chain'; With = 'first_draw' },
  @{ Name = 'cascades'; Texts = @('!cascade_draw && !cascade_captures && host.main_view', '!cascade_draw && (PLANTED(cascades) || !cascade_captures) && host.main_view') },
  @{ Name = 'keep_untold'; Texts = @('host.scene_draw != nullptr || std::ranges::any_of(shaders, [](const SceneShader& shader) { return !shader.cascade_keep.empty(); });', '(!PLANTED(scene_draw_untold) && host.scene_draw != nullptr) || (!PLANTED(keep_untold) && std::ranges::any_of(shaders, [](const SceneShader& shader) { return !shader.cascade_keep.empty(); }));') },
  @{ Name = 'scene_draw_untold'; With = 'keep_untold' },
  # Part 12.
  @{ Name = 'uv_index'; Part = 'uv_copy'; Texts = @('((block * MaskTransform::MAX_REGISTERS) + index) * 16);', '((PLANTED(uv_stride) ? block : (block * MaskTransform::MAX_REGISTERS)) + (PLANTED(uv_index) ? 0 : index)) * 16);') },
  @{ Name = 'uv_stride'; Part = 'uv_copy'; With = 'uv_index' },
  @{ Name = 'uv_one_buffer'; Part = 'uv_copy'; Texts = @('const auto& [buffer, bytes] = material_registers[index];', 'const auto& [buffer, bytes] = material_registers[PLANTED(uv_one_buffer) ? 0 : index];') },
  @{ Name = 'uv_entry_first'; Part = 'uv_copy'; Texts = @(
    "  if (uv_scaled) {`n    const size_t block =", "  if (uv_scaled) {`n    if (PLANTED(uv_entry_first) && !world_uv) runtime.uv_scales.emplace_back(*shader.mask_transform, next_vertex, texels);`n    const size_t block =",
    "  } else if (uv_scaled) {`n    runtime.uv_scales.emplace_back(*shader.mask_transform, next_vertex, texels);`n  }", "  } else if (uv_scaled && !PLANTED(uv_entry_first)) {`n    runtime.uv_scales.emplace_back(*shader.mask_transform, next_vertex, texels);`n  }") },
  # Part 13.
  @{ Name = 'drop_left_out'; Part = 'exchange'; Texts = @("  runtime.traced_frame = UINT64_MAX;`n  runtime.occlusion_frame = UINT64_MAX;`n  objects.traced_ambient.Reset();", "  if (!PLANTED(drop_left_out)) {`n    runtime.traced_frame = UINT64_MAX;`n    runtime.occlusion_frame = UINT64_MAX;`n    objects.traced_ambient.Reset();`n  }") },
  @{ Name = 'drop_untold'; Part = 'exchange'; Texts = @("  objects.occlusion_uav.Reset();`n  internal::PublishAmbientReplaced();", "  objects.occlusion_uav.Reset();`n  if (!PLANTED(drop_untold)) internal::PublishAmbientReplaced();") },
  @{ Name = 'ended_wait_kept'; Part = 'exchange'; Texts = @('  if (runtime.uncounted_frame + 1 < runtime.traced_frame + 1) {', '  if (!PLANTED(ended_wait_kept) && (PLANTED(running_wait_lost) || runtime.uncounted_frame + 1 < runtime.traced_frame + 1)) {') },
  @{ Name = 'running_wait_lost'; Part = 'exchange'; With = 'ended_wait_kept' },
  @{ Name = 'blurs_left_out'; Part = 'exchange'; Texts = @("in that frame.`n  dlaa_bridge::bridge.nrd_ambient = false;", "in that frame.`n  if (!PLANTED(blurs_left_out)) dlaa_bridge::bridge.nrd_ambient = false;") },
  @{ Name = 'combined_at_inputs'; Part = 'exchange'; File = 'rt_scene.hpp'; Texts = @(': std::array<UINT, 2>{dlaa_bridge::bridge.width, dlaa_bridge::bridge.height});', ': std::array<UINT, 2>{(PLANTED(combined_at_inputs) ? dlaa_bridge::bridge.input_width : dlaa_bridge::bridge.width), (PLANTED(combined_at_inputs) ? dlaa_bridge::bridge.input_height : dlaa_bridge::bridge.height)});') },
  # Part 14.
  @{ Name = 'light_never_told'; Part = 'light'; Texts = @('const bool light_missing = runtime.settings.reflections && light_buffer != nullptr && !light_copied;', 'const bool light_missing = !PLANTED(light_never_told) && runtime.settings.reflections && (PLANTED(light_none_told) || light_buffer != nullptr) && !light_copied;') }
  @{ Name = 'light_none_told'; Part = 'light'; With = 'light_never_told' }
  # Part 11. A switch may put in several faults where each reaches cases of its own.
  # d, a: today's order (R-2512), no set for a draw left out; k: a draw's numbers counted twice.
  @{ Name = 'set_after_share_twice'; Cases = 'adk'; Texts = @(
    'if (set_state != SET_NOT_YET || clip_captures || geometry_capture', 'if ((PLANTED(set_after_share_twice) ? dynamic : set_state != SET_NOT_YET) || clip_captures || geometry_capture',
    'runtime.scene.Count(scene_kind, answer, set_state, sum);', "if (PLANTED(set_after_share_twice)) sum.Add(sum);`n    runtime.scene.Count(scene_kind, answer, set_state, sum);`n    if (PLANTED(counts_move)) runtime.captured_vertices += 3;") },
  # b: the captured vertices moved on by the corners; k: the reason of the last full share; n: a frame's counts kept while not counting.
  @{ Name = 'advances_last_share'; Cases = 'bkn'; Texts = @(
    '  runtime.scene = {};', '  if (!PLANTED(advances_last_share) || runtime.timed) runtime.scene = {};',
    'copy_corners(&mesh, runtime.captured_vertices);', "if (PLANTED(copy_late_one_instance)) {`n        late_copy = [native, late = &mesh, first = runtime.captured_vertices, count = arguments.index_count] { const D3D11_BUFFER_DESC desc = {.ByteWidth = count * 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ}; runtime.objects.device->CreateBuffer(&desc, nullptr, late->corners.ReleaseAndGetAddressOf()); const D3D11_BOX range = {first * 16, 0, 0, (first + count) * 16, 1, 1}; native->CopySubresourceRegion(late->corners.Get(), 0, 0, 0, 0, runtime.objects.captured.Get(), 0, &range); };`n      } else {`n        copy_corners(&mesh, runtime.captured_vertices);`n      }`n      if (PLANTED(advances_last_share)) runtime.captured_vertices += arguments.index_count;",
    'full_share = static_cast<size_t>(std::ranges::find(full, true) - full.begin());', "if (PLANTED(advances_last_share)) {`n        for (size_t share = 0; share < full.size(); ++share) { if (full[share]) full_share = share; }`n      } else {`n        full_share = static_cast<size_t>(std::ranges::find(full, true) - full.begin());`n      }") },
  # c: the corners copied after the next draw; k: the triangles before the instance count; o: the mean over every frame.
  @{ Name = 'copy_late_one_instance'; Cases = 'cko'; Texts = @(
    'log_scene("a frame", costs.scene, costs.scene_frames);', 'log_scene("a frame", costs.scene, (PLANTED(copy_late_one_instance) ? costs.frames : costs.scene_frames));',
    'static bool clip_captures = false;', 'static std::function<void()> late_copy; static bool clip_captures = false;',
    '  next_vertex += texels + build_texels + row_texels;', '  if (late_copy) std::exchange(late_copy, nullptr)(); next_vertex += texels + build_texels + row_texels;',
    'sum.triangles = (placed ? block_triangles : triangles);', 'sum.triangles = (placed ? block_triangles : (PLANTED(copy_late_one_instance) ? triangles / draw_instances : triangles));') },
  # e: 16 new meshes a frame at most, as before 12-25; f: a set without its corners after 30 frames; j: sprite soldiers in the units' share; m: the
  # frames counted from the set's making.
  @{ Name = 'no_limits'; Cases = 'efjm'; Texts = @(
    '      PrepareClusterSet(native, set_key, compact_indices.Get(), index_format, index_offset, arguments.first_index, arguments.index_count, true);', "      static std::pair<uint64_t, uint32_t> begun = {};`n      if (PLANTED(no_limits)) {`n        if (begun.first != runtime.frame) begun = {runtime.frame, 0u};`n        if (!runtime.cluster_meshes.contains(set_key) && begun.second++ >= 16u) return;`n      }`n      PrepareClusterSet(native, set_key, compact_indices.Get(), index_format, index_offset, arguments.first_index, arguments.index_count, true);",
    '(corners_only || runtime.frame < mesh.copied_frame + CORNER_FRAMES)', '((corners_only && !PLANTED(no_limits)) || runtime.frame < mesh.copied_frame + CORNER_FRAMES)',
    '!shader.tessellated && !shader.sun_facing;', '!shader.tessellated && (PLANTED(no_limits) || !shader.sun_facing);',
    'mesh.making = std::async(', "if (PLANTED(no_limits)) mesh.first_frame = runtime.frame;`n    mesh.making = std::async(") },
  # i: a draw counted by moving the captured vertices on; k: a mesh that never gets a set taken for one without a set yet; l: a swaying
  # copy past its share taken for one that is in.
  @{ Name = 'counts_move'; Cases = 'ikl'; Texts = @(
    ' && !(mesh != runtime.cluster_meshes.end() && (mesh->second.failed || runtime.frame < mesh->second.ask_frame) && mesh->second.rewritten_frame == 0)) {', ' && (PLANTED(counts_move) || !(mesh != runtime.cluster_meshes.end() && (mesh->second.failed || runtime.frame < mesh->second.ask_frame) && mesh->second.rewritten_frame == 0))) {',
    'sway_answer = MISSING_TREE_SHARE;', 'sway_answer = (PLANTED(counts_move) ? SCENE_IN : MISSING_TREE_SHARE);') },
  # q: the first pose read after the sort, which moves the triangles and not their corners.
  @{ Name = 'pose_after_sort'; Cases = 'q'; Texts = @(
    '    std::vector<std::array<float, 3>> positions;', "    if (PLANTED(pose_after_sort)) dlaa_bridge::SortTriangles(indices, corners);`n      std::vector<std::array<float, 3>> positions;",
    "      dlaa_bridge::SortTriangles(indices, corners);`n      made.set", "      if (!PLANTED(pose_after_sort)) dlaa_bridge::SortTriangles(indices, corners);`n      made.set") },
  # p: a mesh's set told apart by its index range alone, a still mesh by its mask's view alone.
  @{ Name = 'set_any_mask'; Cases = 'p'; Texts = @(
    '      set_key = (set_key ^ mask_key) * 1099511628211ull;', '      if (!PLANTED(set_any_mask)) set_key = (set_key ^ mask_key) * 1099511628211ull;',
    '        mix(mask_key);', '        if (!PLANTED(set_any_mask)) mix(mask_key);') },
  # r: each pass's draw of a tile in again; s: the cards' corners not counted; t: the card's texture input left empty; u: the share of the
  # whole texture.
  @{ Name = 'passes_again'; Cases = 'rstu'; Texts = @(
    'if (drawn_in_pass <= runtime.pass_mesh_captures[pass_mesh]) {', 'if (!PLANTED(passes_again) && drawn_in_pass <= runtime.pass_mesh_captures[pass_mesh]) {',
    'runtime.capture_corners += triangles * 3;', 'if (!PLANTED(passes_again)) runtime.capture_corners += triangles * 3;',
    'native->VSSetShaderResources(shader.sun_slot, 1, game_sun_slot_view.GetAddressOf());', "if (PLANTED(passes_again)) {`n          ID3D11ShaderResourceView* no_view = nullptr; native->VSSetShaderResources(shader.sun_slot, 1, &no_view);`n        } else {`n          native->VSSetShaderResources(shader.sun_slot, 1, game_sun_slot_view.GetAddressOf());`n        }",
    '(world_captures ? WORLD_BASE : MAX_DYNAMIC_VERTICES) / 4 * 3', '(world_captures && !PLANTED(passes_again) ? WORLD_BASE : MAX_DYNAMIC_VERTICES) / 4 * 3') },
  # s: each share half of what the cards leave, also while all of it fits.
  @{ Name = 'room_halved'; Cases = 's'; Texts = @('std::max(shared_corners / 2, shared_corners - std::min(other_asked, shared_corners))', '(PLANTED(room_halved) ? shared_corners / 2 : std::max(shared_corners / 2, shared_corners - std::min(other_asked, shared_corners)))') },
  # r: a pass's second place of a tile taken for its first (a hole in the ground).
  @{ Name = 'place_lost'; Cases = 'r'; Texts = @('const uint32_t drawn_in_pass = ++runtime.pass_mesh_draws[pass_draw];', 'const uint32_t drawn_in_pass = (PLANTED(place_lost) ? 1u : ++runtime.pass_mesh_draws[pass_draw]);') },
  # v: no winding told from the other, so nothing goes.
  @{ Name = 'one_winding'; Cases = 'v'; File = 'dlaa_bridge.hpp'; Texts = @('const bool odd = ((key[0] > key[1]) != (key[0] > key[2])) != (key[1] > key[2]);', 'const bool odd = !PLANTED(one_winding) && (((key[0] > key[1]) != (key[0] > key[2])) != (key[1] > key[2]));') },
  # w: the bytes from one vertex further.
  @{ Name = 'next_vertex'; Cases = 'w'; Texts = @('const int64_t first = int64_t{grass->offset} +', 'const int64_t first = int64_t{grass->offset} + (PLANTED(next_vertex) ? grass->stride : 0u) +') },
  # w to z: the captured UV's halves cut off by the check alone, so every mesh is refused; w: a tie to the even half.
  @{ Name = 'halves_cut_off'; Cases = 'wxyz'; Texts = @('std::bit_cast<uint32_t>(value) + 0x1000u;', 'std::bit_cast<uint32_t>(value) + (PLANTED(halves_cut_off) ? 0u : (PLANTED(halves_to_even) ? 0x0FFFu + ((std::bit_cast<uint32_t>(value) >> 13) & 1u) : 0x1000u));') },
  @{ Name = 'halves_to_even'; Cases = 'w'; With = 'halves_cut_off' },
  # w: grass in a dynamic buffer taken for a placed mesh; a write into grass's vertices not heard.
  @{ Name = 'dynamic_placed'; Cases = 'w'; Texts = @('dynamic = dynamic || buffer_desc.Usage == D3D11_USAGE_DYNAMIC;', 'if (!PLANTED(dynamic_placed)) dynamic = dynamic || buffer_desc.Usage == D3D11_USAGE_DYNAMIC;') },
  @{ Name = 'vertices_unwatched'; Cases = 'w'; Texts = @('watch(grass->buffer);', 'if (!PLANTED(vertices_unwatched)) watch(grass->buffer);') },
  # x: the still copy left as it was captured first.
  @{ Name = 'still_twice'; Cases = 'x'; Texts = @('      place = !corners_wanted && !once_wanted;', '      place = !corners_wanted && (PLANTED(still_twice) || !once_wanted);') },
  # y: the mesh's other draws rest in the frame that captures it once more.
  @{ Name = 'others_rest'; Cases = 'y'; Texts = @(' && !in_turn && !runtime.captured_keys.contains(key)) {', ' && !in_turn && (PLANTED(others_rest) || !runtime.captured_keys.contains(key))) {') },
  # z: only what may sway gets its list of kept triangles; a helper without compact draws is given them.
  @{ Name = 'sways_uncompact'; Cases = 'z'; Texts = @('      blocks = dlaa_bridge::CompactState() != 0', '      blocks = (PLANTED(sways_uncompact) || dlaa_bridge::CompactState() != 0)') },
  @{ Name = 'still_not_once'; Cases = 'z'; Texts = @(' && (dlaa_bridge::CompactState() != 0 || (shader.grass && placed));', ' && (dlaa_bridge::CompactState() != 0 || (!PLANTED(still_not_once) && shader.grass && placed));') },
  # v, w: the corners left behind when their triangles go, so the sort takes others'.
  @{ Name = 'corners_left'; Cases = 'vw'; File = 'dlaa_bridge.hpp'; Texts = @('      (*corners)[kept + corner] = (*corners)[at + corner];', '      if (!PLANTED(corners_left)) (*corners)[kept + corner] = (*corners)[at + corner];') },
  # r: the passes not told apart by what they draw into.
  @{ Name = 'one_pass'; Cases = 'r'; Texts = @('for (const uint64_t value : {uint64_t{reinterpret_cast<uintptr_t>(colour_target.Get())}, uint64_t{reinterpret_cast<uintptr_t>(depth_target.Get())}}) {', 'for (const uint64_t value : {uint64_t{PLANTED(one_pass) ? uintptr_t{1} : reinterpret_cast<uintptr_t>(colour_target.Get())}, uint64_t{PLANTED(one_pass) ? uintptr_t{1} : reinterpret_cast<uintptr_t>(depth_target.Get())}}) {') }
  # A: a room for swaying trunks past what the others leave.
  @{ Name = 'trunks_take_all'; Cases = 'lA'; Texts = @('runtime.trunk_vertices + block_texels > MAX_TRUNK_VERTICES', 'runtime.trunk_vertices + block_texels > (PLANTED(trunks_take_all) ? 30u << 20 : MAX_TRUNK_VERTICES)') }
  # B: a draw joins without a look at its things; its corners taken for its triangles.
  @{ Name = 'things_unasked'; Cases = 'B'; Texts = @('  if (joined != nullptr && joined->instances != captured_things) {', '  if (!PLANTED(things_unasked) && joined != nullptr && joined->instances != captured_things && !(PLANTED(over_85_size_stays) && mixed)) {') }
  @{ Name = 'thing_by_corners'; Cases = 'B'; Texts = @('? (triangles / draw_instances)', '? (PLANTED(draw_a_thing) ? triangles : triangles / draw_instances + (PLANTED(thing_by_corners) && strip ? 2 : 0))') }
  # C: the whole draw a thing; E: no end to the captures of one size (the test's own bar keeps the number).
  @{ Name = 'draw_a_thing'; Cases = 'CE'; Texts = @('runtime.captures.size() >= THING_CAPTURES', 'runtime.captures.size() >= (PLANTED(draw_a_thing) ? size_t{dlaa_bridge::RT_CAPTURES} : THING_CAPTURES)') }
  # D: what has more triangles than a cluster in a row, as before; E: past the end a rope joins a capture that goes on telling its own size.
  @{ Name = 'over_85_size_stays'; Cases = 'DE'; Texts = @('&& triangles / draw_instances <= UINT16_MAX)', '&& triangles / draw_instances <= (PLANTED(over_85_size_stays) ? 85u : UINT16_MAX))') }
  # E: the last frame's other captures keep no room.
  # F: a record's number + 1; a shadow map's draw asked; draws joined whatever their records.
  @{ Name = 'body_number_on'; Cases = 'F'; Texts = @('bodies->back() = body.first;', 'bodies->back() = body.first + (PLANTED(body_number_on) ? 1u : 0u);') }
  @{ Name = 'body_of_a_cascade'; Cases = 'F'; Texts = @('if ((dynamic || placed) && !cascade_draw && bodies_wanted', 'if ((dynamic || placed) && (PLANTED(body_of_a_cascade) || !cascade_draw) && bodies_wanted') }
  @{ Name = 'bodies_joined'; Cases = 'F'; Texts = @('&& first_body == (last_body == dlaa_bridge::RT_NO_BODY ? last_body : last_body + last->instances)) {', '&& (PLANTED(bodies_joined) || first_body == (last_body == dlaa_bridge::RT_NO_BODY ? last_body : last_body + last->instances))) {') }
  @{ Name = 'others_unasked'; Cases = 'E'; Texts = @('runtime.size_captures + runtime.other_captures + (runtime.other_captures / 8) >= dlaa_bridge::RT_CAPTURES;', '(!PLANTED(others_unasked) && runtime.size_captures + runtime.other_captures + (runtime.other_captures / 8) >= dlaa_bridge::RT_CAPTURES);') }
)
$switches = @($Controls | Where-Object { $_.Texts })
if ($Small) { $Controls = @($Controls | Where-Object { $_.Cases }) }
if ($Exchange) { $Controls = @($Controls | Where-Object { $_.Part -eq 'exchange' }) }
if ($Only) {  # powershell -File hands a list over as one word
  $Only = @($Only -split ',')
  $unknown = @($Only | Where-Object { $_ -notin $Controls.Name })
  if ($unknown) { throw "no planted fault here: $($unknown -join ', ')" }
  $Controls = @($Controls | Where-Object { $_.Name -in $Only })
}
if ($NoControls) { $Controls = @() }
$twattila = Join-Path $repairRoot 'src\games\twattila'
# The tree's exe, then the faults': its own copy of the folder's headers first (rt_scene.hpp includes rt_core.hpp beside it). One after the other: each
# takes over 4 GB.
$programs = @('rt_state')
if ($Controls.Count -ne 0) { $programs += 'rt_state_faults' }
if ($NoCompile) { $programs = @() }
foreach ($program in $programs) {
  $includes = @('/I', $repairRoot, '/I', $twattila, '/I', $Include, '/I', "$external\reshade", '/I', "$external\frozen\include", '/I', "$external\Detours\include", '/I', "$external\gtl\include")
  $optimise = @('/O2')
  if ($program -eq 'rt_state_faults') {
    $arm = Join-Path $testBuild 'faults'
    $changed = Join-Path $arm 'src\games\twattila'
    New-Item -ItemType Directory -Force -Path $changed | Out-Null
    Copy-Item -Path (Join-Path $twattila '*.hpp') -Destination $changed -Force
    $all = ''
    foreach ($group in $switches | Group-Object { if ($_.File) { $_.File } else { 'rt_core.hpp' } }) {
      $header = [IO.File]::ReadAllText((Join-Path $twattila $group.Name)).Replace("`r`n", "`n")
      $planted = $header
      foreach ($control in $group.Group) {
        for ($text = 0; $text -lt $control.Texts.Count; $text += 2) {
          # Once in the tree's header, and still once behind the switches before it: none may stand in another's text.
          foreach ($in in $header, $planted) {
            if (([regex]::Matches($in, [regex]::Escape($control.Texts[$text]))).Count -ne 1) { throw "$($group.Name) has no single '$($control.Texts[$text])' ($($control.Name))" }
          }
          $planted = $planted.Replace($control.Texts[$text], $control.Texts[$text + 1])
          $all += $control.Texts[$text + 1]
        }
      }
      [IO.File]::WriteAllText((Join-Path $changed $group.Name), $planted)
    }
    foreach ($control in $Controls) { if (-not $all.Contains("PLANTED($($control.Name))")) { throw "no switch for $($control.Name)" } }
    $includes = @('/I', $arm) + $includes
    $optimise = @('/Od', "/FI$PSScriptRoot\..\tw_fault_switch.hpp")
  }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc @optimise /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @includes "$PSScriptRoot\tests.cpp" "/Fo:$program.obj" "/Fe:$program.exe" /link /OPT:REF /OPT:ICF "$external\Detours\$detours\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "Ray tracing state test compile failed ($program)" }
}
if ($CompileOnly) { return }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_state (GPU)' -Kind 'shared' -NeedVramGb 3 -NeedRamGb 1 -SettleS 0
}
try {
  if (-not $Small) {
    & (Join-Path $testBuild 'rt_state.exe') exchange
    if ($LASTEXITCODE -ne 0) { throw 'Ray tracing state test failed (part 13)' }
    & (Join-Path $testBuild 'rt_state.exe') exchange held
    if ($LASTEXITCODE -ne 0) { throw 'Ray tracing state control failed (the locks in the wrong order)' }
  }
  if ($Small) { & (Join-Path $testBuild 'rt_state.exe') small } elseif (-not $Exchange) { & (Join-Path $testBuild 'rt_state.exe') }
  if ($LASTEXITCODE -ne 0) { throw 'Ray tracing state test failed' }
  foreach ($control in $Controls) {
    if ($control.Cases) {
      "CONTROL $($control.Name) (its cases $($control.Cases) must fail):"
      & (Join-Path $testBuild 'rt_state_faults.exe') small $control.Cases --planted $control.Name
    } else {
      $part = if ($control.Part) { $control.Part } else { 'left_out' }
      "CONTROL $($control.Name) (its part, $part, must differ):"
      & (Join-Path $testBuild 'rt_state_faults.exe') $part control --planted $control.Name
    }
    if ($LASTEXITCODE -ne 0) { throw "Ray tracing state control failed ($($control.Name))" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
