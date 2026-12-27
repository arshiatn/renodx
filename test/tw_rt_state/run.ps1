# The ray tracing core's bindings, lists, locks and rows (tests.cpp: S07 of 12-19), on a D3D11 device. Needs a twattila
# build's include folder (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include.
# The run holds a shared ticket of tools\tw's GPU lock; -NoLock:
# the caller already holds it. Its CONTROLS (parts 10 to 13): this tree's headers with texts of rt_core.hpp changed ($Controls: From,
# To, ...), unoptimised, three compiled at once; Cases: the cases of part 11 that must fail. -NoControls: without them; -Small: part 11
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
  @{ Name = 'first_draw'; Texts = @('runtime.main_view_frame == runtime.frame && !runtime.address_space_capture) {', '!runtime.address_space_capture) {') },
  @{ Name = 'chain'; Texts = @('runtime.main_view_frame == runtime.frame && !runtime.address_space_capture) {', 'runtime.main_view_frame == runtime.frame) {') },
  @{ Name = 'cascades'; Texts = @('!cascade_draw && !cascade_captures && host.main_view', '!cascade_draw && host.main_view') },
  @{ Name = 'keep_untold'; Texts = @('host.scene_draw != nullptr || std::ranges::any_of(shaders, [](const SceneShader& shader) { return !shader.cascade_keep.empty(); });', 'host.scene_draw != nullptr;') },
  @{ Name = 'scene_draw_untold'; Texts = @('host.scene_draw != nullptr || std::ranges::any_of(shaders, [](const SceneShader& shader) { return !shader.cascade_keep.empty(); });', 'std::ranges::any_of(shaders, [](const SceneShader& shader) { return !shader.cascade_keep.empty(); });') },
  # Part 12.
  @{ Name = 'uv_index'; Part = 'uv_copy'; Texts = @('((block * MaskTransform::MAX_REGISTERS) + index) * 16);', '(block * MaskTransform::MAX_REGISTERS) * 16);') },
  @{ Name = 'uv_stride'; Part = 'uv_copy'; Texts = @('((block * MaskTransform::MAX_REGISTERS) + index) * 16);', '(block + index) * 16);') },
  @{ Name = 'uv_one_buffer'; Part = 'uv_copy'; Texts = @('const auto& [buffer, bytes] = material_registers[index];', 'const auto& [buffer, bytes] = material_registers[0];') },
  @{ Name = 'uv_entry_first'; Part = 'uv_copy'; Texts = @(
    "  if (uv_scaled) {`n    const size_t block =", "  if (uv_scaled) {`n    if (!world_uv) runtime.uv_scales.emplace_back(*shader.mask_transform, next_vertex, texels);`n    const size_t block =",
    "  } else if (uv_scaled) {`n    runtime.uv_scales.emplace_back(*shader.mask_transform, next_vertex, texels);`n  }", "  }") },
  # Part 13.
  @{ Name = 'drop_left_out'; Part = 'exchange'; Texts = @("  runtime.traced_frame = UINT64_MAX;`n  runtime.occlusion_frame = UINT64_MAX;`n  objects.traced_ambient.Reset();", '') },
  @{ Name = 'drop_untold'; Part = 'exchange'; Texts = @("  objects.occlusion_uav.Reset();`n  internal::PublishAmbientReplaced();", '  objects.occlusion_uav.Reset();') },
  @{ Name = 'ended_wait_kept'; Part = 'exchange'; Texts = @('  if (runtime.uncounted_frame + 1 < runtime.traced_frame + 1) {', '  if (false) {') },
  @{ Name = 'running_wait_lost'; Part = 'exchange'; Texts = @('  if (runtime.uncounted_frame + 1 < runtime.traced_frame + 1) {', '  if (true) {') },
  @{ Name = 'blurs_left_out'; Part = 'exchange'; Texts = @("in that frame.`n  dlaa_bridge::bridge.nrd_ambient = false;", 'in that frame.') },
  @{ Name = 'combined_at_inputs'; Part = 'exchange'; File = 'rt_scene.hpp'; Texts = @(': std::array<UINT, 2>{dlaa_bridge::bridge.width, dlaa_bridge::bridge.height});', ': std::array<UINT, 2>{dlaa_bridge::bridge.input_width, dlaa_bridge::bridge.input_height});') },
  # Part 14.
  @{ Name = 'light_never_told'; Part = 'light'; Texts = @('const bool light_missing = runtime.settings.reflections && light_buffer != nullptr && !light_copied;', 'const bool light_missing = false;') },
  @{ Name = 'light_none_told'; Part = 'light'; Texts = @('const bool light_missing = runtime.settings.reflections && light_buffer != nullptr && !light_copied;', 'const bool light_missing = runtime.settings.reflections && !light_copied;') },
  # Part 11. A build may hold several faults where each reaches cases of its own.
  # d, a: today's order (R-2512), no set for a draw left out; k: a draw's numbers counted twice.
  @{ Name = 'set_after_share_twice'; Cases = 'adk'; Texts = @(
    'if (set_state != SET_NOT_YET || clip_captures || geometry_capture', 'if (dynamic || clip_captures || geometry_capture',
    'runtime.scene.Count(scene_kind, answer, set_state, sum);', 'sum.Add(sum); runtime.scene.Count(scene_kind, answer, set_state, sum);') },
  # b: the captured vertices moved on by the corners; k: the reason of the last full share; n: a frame's counts kept while not counting.
  @{ Name = 'advances_last_share'; Cases = 'bkn'; Texts = @(
    '  runtime.scene = {};', '  if (runtime.timed) runtime.scene = {};',
    'copy_corners(&mesh, runtime.captured_vertices);', 'copy_corners(&mesh, runtime.captured_vertices); runtime.captured_vertices += arguments.index_count;',
    'full_share = static_cast<size_t>(std::ranges::find(full, true) - full.begin());', 'for (size_t share = 0; share < full.size(); ++share) { if (full[share]) full_share = share; }') },
  # c: the corners copied after the next draw; k: the triangles before the instance count; o: the mean over every frame.
  @{ Name = 'copy_late_one_instance'; Cases = 'cko'; Texts = @(
    'log_scene("a frame", costs.scene, costs.scene_frames);', 'log_scene("a frame", costs.scene, costs.frames);',
    'static bool clip_captures = false;', 'static std::function<void()> late_copy; static bool clip_captures = false;',
    'copy_corners(&mesh, runtime.captured_vertices);', 'late_copy = [native, late = &mesh, first = runtime.captured_vertices, count = arguments.index_count] { const D3D11_BUFFER_DESC desc = {.ByteWidth = count * 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ}; runtime.objects.device->CreateBuffer(&desc, nullptr, late->corners.ReleaseAndGetAddressOf()); const D3D11_BOX range = {first * 16, 0, 0, (first + count) * 16, 1, 1}; native->CopySubresourceRegion(late->corners.Get(), 0, 0, 0, 0, runtime.objects.captured.Get(), 0, &range); };',
    '  next_vertex += texels + build_texels + row_texels;', '  if (late_copy) std::exchange(late_copy, nullptr)(); next_vertex += texels + build_texels + row_texels;',
    'sum.triangles = (placed ? block_triangles : triangles);', 'sum.triangles = (placed ? block_triangles : triangles / draw_instances);') },
  # e: 16 new meshes a frame at most, as before 12-25; f: a set without its corners after 30 frames; j: sprite soldiers in the units' share; m: the
  # frames counted from the set's making.
  @{ Name = 'no_limits'; Cases = 'efjm'; Texts = @(
    '      PrepareClusterSet(native, set_key, compact_indices.Get(), index_format, index_offset, arguments.first_index, arguments.index_count, true);',
    '      static std::pair<uint64_t, uint32_t> begun = {}; if (begun.first != runtime.frame) begun = {runtime.frame, 0u}; if (!runtime.cluster_meshes.contains(set_key) && begun.second++ >= 16u) return; PrepareClusterSet(native, set_key, compact_indices.Get(), index_format, index_offset, arguments.first_index, arguments.index_count, true);',
    '(corners_only || runtime.frame < mesh.copied_frame + CORNER_FRAMES)', 'runtime.frame < mesh.copied_frame + CORNER_FRAMES',
    '!shader.tessellated && !shader.sun_facing;', '!shader.tessellated;',
    'mesh.making = std::async(', 'mesh.first_frame = runtime.frame; mesh.making = std::async(') },
  # i: a draw counted by moving the captured vertices on; k: a mesh that never gets a set taken for one without a set yet; l: a swaying
  # copy past its share taken for one that is in.
  @{ Name = 'counts_move'; Cases = 'ikl'; Texts = @(
    'runtime.scene.Count(scene_kind, answer, set_state, sum);', 'runtime.scene.Count(scene_kind, answer, set_state, sum); runtime.captured_vertices += 3;',
    ' && !(mesh != runtime.cluster_meshes.end() && (mesh->second.failed || runtime.frame < mesh->second.ask_frame) && mesh->second.rewritten_frame == 0)) {', ') {',
    'sway_answer = MISSING_TREE_SHARE;', 'sway_answer = SCENE_IN;') },
  # q: the first pose read after the sort, which moves the triangles and not their corners.
  @{ Name = 'pose_after_sort'; Cases = 'q'; Texts = @('    std::vector<std::array<float, 3>> positions;', '    dlaa_bridge::SortTriangles(indices, corners); std::vector<std::array<float, 3>> positions;',
    "      dlaa_bridge::SortTriangles(indices, corners);`n      made.set", '      made.set') },
  # p: a mesh's set told apart by its index range alone, a still mesh by its mask's view alone.
  @{ Name = 'set_any_mask'; Cases = 'p'; Texts = @('      set_key = (set_key ^ mask_key) * 1099511628211ull;', '', '        mix(mask_key);', '') },
  # r: each pass's draw of a tile in again; s: the cards' corners not counted; t: the card's texture input left empty; u: the share of the
  # whole texture.
  @{ Name = 'passes_again'; Cases = 'rstu'; Texts = @(
    'if (drawn_in_pass <= runtime.pass_mesh_captures[pass_mesh]) {', 'if (false) {',
    'runtime.capture_corners += triangles * 3;', '',
    'native->VSSetShaderResources(shader.sun_slot, 1, game_sun_slot_view.GetAddressOf());', 'ID3D11ShaderResourceView* no_view = nullptr; native->VSSetShaderResources(shader.sun_slot, 1, &no_view);',
    '(world_captures ? WORLD_BASE : MAX_DYNAMIC_VERTICES) / 4 * 3', 'MAX_DYNAMIC_VERTICES / 4 * 3') },
  # s: each share half of what the cards leave, also while all of it fits.
  @{ Name = 'room_halved'; Cases = 's'; Texts = @('std::max(shared_corners / 2, shared_corners - std::min(other_asked, shared_corners))', 'shared_corners / 2') },
  # r: a pass's second place of a tile taken for its first (a hole in the ground).
  @{ Name = 'place_lost'; Cases = 'r'; Texts = @('const uint32_t drawn_in_pass = ++runtime.pass_mesh_draws[pass_draw];', 'const uint32_t drawn_in_pass = 1;') },
  # v: no winding told from the other, so nothing goes.
  @{ Name = 'one_winding'; Cases = 'v'; File = 'dlaa_bridge.hpp'; Texts = @('const bool odd = ((key[0] > key[1]) != (key[0] > key[2])) != (key[1] > key[2]);', 'const bool odd = false;') },
  # w: the bytes from one vertex further.
  @{ Name = 'next_vertex'; Cases = 'w'; Texts = @('const int64_t first = int64_t{grass->offset} +', 'const int64_t first = int64_t{grass->offset} + grass->stride +') },
  # w to z: the captured UV's halves cut off by the check alone, so every mesh is refused; w: a tie to the even half.
  @{ Name = 'halves_cut_off'; Cases = 'wxyz'; Texts = @('std::bit_cast<uint32_t>(value) + 0x1000u;', 'std::bit_cast<uint32_t>(value);') },
  @{ Name = 'halves_to_even'; Cases = 'w'; Texts = @('std::bit_cast<uint32_t>(value) + 0x1000u;', 'std::bit_cast<uint32_t>(value) + 0x0FFFu + ((std::bit_cast<uint32_t>(value) >> 13) & 1u);') },
  # w: grass in a dynamic buffer taken for a placed mesh; a write into grass's vertices not heard.
  @{ Name = 'dynamic_placed'; Cases = 'w'; Texts = @('dynamic = dynamic || buffer_desc.Usage == D3D11_USAGE_DYNAMIC;', '') },
  @{ Name = 'vertices_unwatched'; Cases = 'w'; Texts = @('watch(grass->buffer);', '') },
  # x: the still copy left as it was captured first.
  @{ Name = 'still_twice'; Cases = 'x'; Texts = @('      place = !corners_wanted && !once_wanted;', '      place = !corners_wanted;') },
  # y: the mesh's other draws rest in the frame that captures it once more.
  @{ Name = 'others_rest'; Cases = 'y'; Texts = @(' && !runtime.captured_keys.contains(key)) {', ') {') },
  # z: only what may sway gets its list of kept triangles; a helper without compact draws is given them.
  @{ Name = 'sways_uncompact'; Cases = 'z'; Texts = @('      blocks = dlaa_bridge::CompactState() != 0', '      blocks = true') },
  @{ Name = 'still_not_once'; Cases = 'z'; Texts = @(' && (dlaa_bridge::CompactState() != 0 || (shader.grass && placed));', ' && dlaa_bridge::CompactState() != 0;') },
  # v, w: the corners left behind when their triangles go, so the sort takes others'.
  @{ Name = 'corners_left'; Cases = 'vw'; File = 'dlaa_bridge.hpp'; Texts = @('      (*corners)[kept + corner] = (*corners)[at + corner];', '') },
  # r: the passes not told apart by what they draw into.
  @{ Name = 'one_pass'; Cases = 'r'; Texts = @(
    'for (const uint64_t value : {uint64_t{reinterpret_cast<uintptr_t>(colour_target.Get())}, uint64_t{reinterpret_cast<uintptr_t>(depth_target.Get())}}) {', 'for (const uint64_t value : {uint64_t{1}}) {') }
  # A: a room for swaying trunks past what the others leave.
  @{ Name = 'trunks_take_all'; Cases = 'lA'; Texts = @('MAX_TRUNK_VERTICES = 2u << 20;', 'MAX_TRUNK_VERTICES = 30u << 20;') },
  # B: a draw joins without a look at its things; its corners taken for its triangles.
  @{ Name = 'things_unasked'; Cases = 'B'; Texts = @('  if (joined != nullptr && joined->instances != captured_things) {', '  if (false) {') },
  @{ Name = 'thing_by_corners'; Cases = 'B'; Texts = @('? (triangles / draw_instances)', '? (triangles / draw_instances + (strip ? 2 : 0))') },
  # C: the whole draw a thing; E: no end to the captures of one size.
  @{ Name = 'draw_a_thing'; Cases = 'CE'; Texts = @('? (triangles / draw_instances)', '? triangles', 'THING_CAPTURES = dlaa_bridge::RT_CAPTURES - 192;', 'THING_CAPTURES = dlaa_bridge::RT_CAPTURES;') },
  # D: what has more triangles than a cluster in a row, as before; E: past the end a rope joins a capture that goes on telling its own size.
  @{ Name = 'over_85_size_stays'; Cases = 'DE'; Texts = @('&& triangles / draw_instances <= UINT16_MAX)', '&& triangles / draw_instances <= 85)',
    'if (joined != nullptr && joined->instances != captured_things) {', 'if (joined != nullptr && joined->instances != captured_things && !mixed) {') },
  # E: the last frame's other captures keep no room.
  @{ Name = 'others_unasked'; Cases = 'E'; Texts = @('runtime.size_captures + runtime.other_captures + (runtime.other_captures / 8) >= dlaa_bridge::RT_CAPTURES;', 'false;') }
)
if ($Small) { $Controls = @($Controls | Where-Object { $_.Cases }) }
if ($Exchange) { $Controls = @($Controls | Where-Object { $_.Part -eq 'exchange' }) }
if ($Only) { $Controls = @($Controls | Where-Object { $_.Name -in $Only }) }
if ($NoControls) { $Controls = @() }
$twattila = Join-Path $repairRoot 'src\games\twattila'
# The tree's exe, then each control's: its own copy of the folder's headers first (rt_scene.hpp includes rt_core.hpp beside it).
$compiles = @()
$toCompile = @(@{ Name = '' }) + $Controls
if ($NoCompile) { $toCompile = @() }
foreach ($control in $toCompile) {
  $includes = @('/I', $repairRoot, '/I', $twattila, '/I', $Include, '/I', "$external\reshade", '/I', "$external\frozen\include", '/I', "$external\Detours\include", '/I', "$external\gtl\include")
  $exe = 'rt_state.exe'
  $optimise = '/O2'
  if ($control.Name) {
    $file = if ($control.File) { $control.File } else { 'rt_core.hpp' }
    $header = [IO.File]::ReadAllText((Join-Path $twattila $file)).Replace("`r`n", "`n")
    $wrong = $header
    for ($text = 0; $text -lt $control.Texts.Count; $text += 2) {
      if (([regex]::Matches($header, [regex]::Escape($control.Texts[$text]))).Count -ne 1) { throw "$file has no single '$($control.Texts[$text])'" }
      $wrong = $wrong.Replace($control.Texts[$text], $control.Texts[$text + 1])
    }
    $arm = Join-Path $testBuild $control.Name
    $changed = Join-Path $arm 'src\games\twattila'
    New-Item -ItemType Directory -Force -Path $changed | Out-Null
    Copy-Item -Path (Join-Path $twattila '*.hpp') -Destination $changed -Force
    [IO.File]::WriteAllText((Join-Path $changed $file), $wrong)
    $includes = @('/I', $arm) + $includes
    $exe = "rt_state_$($control.Name).exe"
    $optimise = '/Od'
  }
  while (@($compiles | Where-Object { -not $_.Process.HasExited }).Count -ge 3) { Start-Sleep -Milliseconds 200 }
  $arguments = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc', $optimise, '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations') + $includes +
      @("$PSScriptRoot\tests.cpp", "/Fo:$exe.obj", "/Fe:$exe", '/link', '/OPT:REF', '/OPT:ICF', "$external\Detours\$detours\detours.lib", 'user32.lib', 'advapi32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib', 'dxguid.lib')
  $process = Start-Process -FilePath 'C:\Program Files\LLVM\bin\clang-cl.exe' -ArgumentList @($arguments | ForEach-Object { "`"$_`"" }) -WorkingDirectory $testBuild -NoNewWindow -PassThru `
      -RedirectStandardOutput "$exe.out.txt" -RedirectStandardError "$exe.err.txt"
  $null = $process.Handle  # kept, so ExitCode can be read after its end
  $compiles += @{ Exe = $exe; Process = $process }
}
foreach ($compile in $compiles) {
  $compile.Process.WaitForExit()
  if ($compile.Process.ExitCode -ne 0) {
    Get-Content -LiteralPath "$($compile.Exe).out.txt", "$($compile.Exe).err.txt" | Select-String -Pattern 'error' | Select-Object -First 20
    throw "Ray tracing state test compile failed ($($compile.Exe))"
  }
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
      & (Join-Path $testBuild "rt_state_$($control.Name).exe") small $control.Cases
    } else {
      $part = if ($control.Part) { $control.Part } else { 'left_out' }
      "CONTROL $($control.Name) (its part, $part, must differ):"
      & (Join-Path $testBuild "rt_state_$($control.Name).exe") $part control
    }
    if ($LASTEXITCODE -ne 0) { throw "Ray tracing state control failed ($($control.Name))" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
