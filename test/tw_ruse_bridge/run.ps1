# R.U.S.E.'s D3D9 bridge on the GPU (tests.cpp: H1 the shared textures, INTZ, the 10-bit round trip, the motion and the
# jitter; H2 the helper's anti-aliasing through Evaluate) and its Scene Replay (replay.cpp, -Replay: H3 on the GPU,
# first under the D3D11 debug layer, then without, each against the game's vs_3_0 in tools\nontw\ruse\scripts\ru_replay_check.py's SM3 interpreter). Build
# renodx-ruse.addon64 first (its shaders in build\ruse.include) and, for H2, the helper (src\games\twattila\dlaa_helper\
# build.ps1, or -Helper: its folder's exe and DLLs are copied beside the test, NVIDIA's from -Ngx where it has none;
# without the helper H2 is skipped). Each GPU job holds a ticket of tools/tw's GPU lock (gpu_lock.py): the bridge run
# the whole lock (its frame generation is paced; -Shared: a shared one, for a run without the helper), -Replay and -V35 a shared one. -Lock: another lock file ('' =
# the default gpu_job.lock ticket); -NoLock: the caller already holds the GPU lock (an exclusive ticket for the bridge
# run: a shared one lets a second GPU job run beside its frame-generation pacing). -Census: the census cso folder (the
# ground VS 0xF01502EA); -Upscaler dlss / fsr / xess for H2, -AntiAliasing H2 alone; -CompileOnly builds the exes alone,
# -RunOnly runs them as built (no build slot held while a run waits for the GPU). -V35: the V35 fit (v35_fit.cpp) alone.
# -Scale: the game's Render size reduction (scale.cpp) alone, on a plain device or, -Pure, on one with the game's flags;
# -Options: the writes to Option.ini (option_ini.cpp) alone, no GPU. -Light: the ground light added as light (bounce_sum.cpp)
# with its planted faults, no helper: seconds under a shared ticket. -Sprites: the sprites under the rays' light
# (sprites.cpp), likewise. -Motion: the units' own motion (motion.cpp), likewise. -Fences: GPU Sync's hand-overs (fences.cpp), likewise.
# -Camera: the rays' and the replay's camera (camera.cpp), numbers alone, no GPU. -Fault: the test built over the add-on's headers with one line
# broken, it must fail (replaced, sky, twice, basic, bare: with -AntiAliasing, tests.cpp 12d and 12e; maps, camera, starts, flag: likewise, 12, 5, 12 and 12; binding, row, register: with -Light, h;
# back, unlit, levels, gate, samples: with -Sprites, s5, s7, s2, s8, s6; held: likewise, after the reset;
# swapped, shift, raster, bones, ghost, inverse, game_rows, walk, blended, reach: with -Motion, 14b; other_camera, lost: 14d; rounded, hoard, half: with -Camera, 15a and 15c, 15b, 15d; refused: with -Fences, 16e;
# every name that starts with cut_: with -Cut, 12f, the row in the list below). -Cut: the cut-outs in the rays (tests.cpp 12f) alone. -RenderWidth: the bridge run's scene at that width under the 3840 x 2160 back buffer. The game is 64-bit: amd64 only.
param(
  [string]$Census = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\nontw\ruse\census\cso',
  [string]$Helper = '',
  [string]$Ngx = 'C:\Users\arshi\Documents\Nvidia(myself)\streamline-sdk-v2.14.16\bin\x64',
  [ValidateSet('dlss', 'fsr', 'xess')][string]$Upscaler = 'dlss',
  # -AntiAliasing's DLSS preset (N: NVIDIA's own choice); L and M darken a flat bright area by themselves below 100 %.
  [ValidateSet('K', 'M', 'L', 'N')][string]$Preset = 'L',
  [switch]$Replay,
  # H2's anti-aliasing and rays alone (tests 1 to 5, 7 and 12): a shared ticket, no frame generation.
  [switch]$AntiAliasing,
  [switch]$CompileOnly,
  [switch]$RunOnly,
  [switch]$Scale,
  [switch]$Pure,
  [switch]$Options,
  [switch]$Light,
  [switch]$Sprites,
  [switch]$Motion,
  [switch]$Fences,
  [switch]$Camera,
  [switch]$Cut,
  # With -Cut: the CPU's steps alone, solid beside cut out (a quiet PC, no bar).
  [switch]$Bench,
  [ValidateSet('', 'replaced', 'sky', 'twice', 'bare', 'binding', 'row', 'register', 'back', 'unlit', 'levels', 'gate', 'maps', 'camera', 'samples', 'basic', 'swapped', 'shift', 'raster', 'bones', 'ghost', 'inverse', 'game_rows', 'walk', 'blended', 'reach', 'other_camera', 'lost', 'rounded', 'hoard', 'half', 'held', 'starts', 'flag', 'refused',
      'cut_block', 'cut_limit', 'cut_factor', 'cut_hash', 'cut_serial', 'cut_slot', 'cut_constants', 'cut_limit_look', 'cut_object', 'cut_uv_look',
      'cut_one', 'cut_every_one', 'cut_cell', 'cut_swapped', 'cut_release', 'cut_sampler', 'cut_refill')][string]$Fault = '',
  # A multiple of 256 (scene.hpp SCENE_SCALE), 0 for the back buffer's.
  [int]$RenderWidth = 0,
  # The V35 fit (v35_fit.cpp) alone: no add-on build needed (the post compiled here).
  [switch]$V35,
  # The GPU lock: -Lock another lock file, -NoLock under the caller's.
  [string]$Lock = '',
  [switch]$NoLock,
  # The bridge run under a shared ticket: only without the helper (nothing paced or timed then).
  [switch]$Shared,
  # Test exes go to the folder Bitdefender leaves alone (tools\tw\testbin).
  [string]$Build = (Join-Path 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ruse_bridge' (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot))))
)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ruse_bridge'
$testBuild = $Build
$scripts = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\nontw\ruse\scripts'
if ($Helper -eq '') { $Helper = Join-Path $repairRoot 'build\tw_dlaa_helper' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
Set-Location -LiteralPath $testBuild
# One GPU job under a gpu_lock.py ticket of tools/tw's GPU lock (R-671; -Lock: another lock file, -NoLock: the caller
# already holds it, gpu_lock.py has no re-entry). Shared for correctness runs (up to 2 holders); exclusive for the
# bridge run: test 8 paces 300 frame-generation presents at ~60 a second over a topmost window and fails on refused or
# missing presents (presented >= 280, refused 0), and test 12 times the CPU steps, so a second GPU job must not run
# beside it. -SettleS 0 only for shared: the settle re-checks against takers that skip the queue. Each job checks its
# own exit code: after it, Exit-GpuLock's release (python) overwrites $LASTEXITCODE.
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
function Invoke-GpuJob([string]$Note, [ValidateSet('exclusive', 'shared')][string]$Kind, [scriptblock]$Job, [double]$NeedVramGb = 0, [double]$NeedRamGb = 0) {
  $record = $null
  if ($NoLock) {
    'The GPU run under the caller''s lock (-NoLock).'
  } elseif (Test-Path -LiteralPath $lockModule) {
    Import-Module $lockModule -Force
    $settle = @{}
    if ($Kind -eq 'shared') { $settle = @{ SettleS = 0; NeedVramGb = 4; NeedRamGb = 3 } }
    if ($NeedVramGb -gt 0) { $settle.NeedVramGb = $NeedVramGb; $settle.NeedRamGb = $NeedRamGb }
    $record = Enter-GpuLock -Script $PSCommandPath -Note $Note -Kind $Kind -Lock $Lock @settle
  } else {
    "No $lockModule`: the GPU run without the lock."
  }
  try {
    & $Job
  } finally {
    if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  }
}

if ($V35) {
  # The final post as ps_5_0 with the build's flags (/Gec takes its D3D9 sampler2D / COLOR syntax), as test/tw_psychov35
  # (its warnings on stderr are no failure: the exit code is).
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe' (Join-Path $repairRoot 'src\games\ruse\shaders\postprocess00_0x232EB5DF.ps_3_0.hlsl') `
      /T ps_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /E main /Fo (Join-Path $testBuild 'ruse_post.cso') 2>$null | Out-Null
  if ($LASTEXITCODE -ne 0) { throw 'fxc failed: R.U.S.E. post' }
  $ErrorActionPreference = 'Stop'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-macro-redefined `
      /I $repairRoot (Join-Path $testRoot 'v35_fit.cpp') /Fe:ruse_v35_fit.exe /link /OPT:REF /OPT:ICF advapi32.lib d3d11.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'R.U.S.E. v35_fit.cpp compile failed' }
  $fit = {
    & (Join-Path $testBuild 'ruse_v35_fit.exe') $testBuild
    if ($LASTEXITCODE -ne 0) { throw 'R.U.S.E. V35 fit failed' }
  }
  Invoke-GpuJob 'tw_ruse_bridge V35 (GPU)' shared $fit
  return
}
$tests = @(@('tests.cpp', 'ruse_bridge.exe'), @('replay.cpp', 'ruse_replay.exe'))
if ($Scale) { $tests = @(, @('scale.cpp', 'ruse_scale.exe')) }
if ($Options) { $tests = @(, @('option_ini.cpp', 'ruse_option_ini.exe')) }
if ($Light) { $tests = @(, @('bounce_sum.cpp', 'ruse_bounce_sum.exe')) }
if ($Sprites) { $tests = @(, @('sprites.cpp', 'ruse_sprites.exe')) }
if ($Motion) { $tests = @(, @('motion.cpp', 'ruse_motion.exe')) }
if ($Fences) { $tests = @(, @('fences.cpp', 'ruse_fences.exe')) }
if ($Camera) { $tests = @(, @('camera.cpp', 'ruse_camera.exe')) }
$suffix = ''
$faultInclude = @()
if ($Fault) {
  $suffix = "_$Fault"
  $tests = @(, $(switch ($Fault) {
        { $_ -in 'replaced', 'sky', 'twice', 'bare', 'maps', 'camera', 'basic', 'starts', 'flag' } { @('tests.cpp', "ruse_bridge_$Fault.exe") }
        { $_ -like 'cut_*' } { @('tests.cpp', "ruse_bridge_$Fault.exe") }
        { $_ -in 'binding', 'row', 'register' } { @('bounce_sum.cpp', "ruse_bounce_sum_$Fault.exe") }
        { $_ -in 'swapped', 'shift', 'raster', 'bones', 'ghost', 'inverse', 'game_rows', 'walk', 'blended', 'reach', 'other_camera', 'lost' } { @('motion.cpp', "ruse_motion_$Fault.exe") }
        { $_ -in 'rounded', 'hoard', 'half' } { @('camera.cpp', "ruse_camera_$Fault.exe") }
        'refused' { @('fences.cpp', 'ruse_fences_refused.exe') }
        default { @('sprites.cpp', "ruse_sprites_$Fault.exe") }
      }))
}
if ($RunOnly) { $tests = @() }
if ($Fault -and -not $RunOnly) {
  # The add-on's headers with the line broken, before the tree's in the search order; what they include beside themselves, by the path from the root.
  $from, $to = switch ($Fault) {
    'replaced' { '(replaced ? 1u : 0u)', '0u' }
    'sky' { 'cube[3] = 2.f;', 'cube[3] = 0.f;' }
    'twice' { 'cube[3] = 2.f;', 'cube[3] = 1.f;' }
    'bare' { 'const bool layer = hands_normal && ', 'const bool layer = false && hands_normal && ' }
    'binding' { "  if (LightTexel()) {`n    BindTexel(host, 14", "  if (state.bounce) {`n    BindTexel(host, 14" }
    'row' { 'if (state.flat_light != 0.f) {', 'if (state.flat_light != 0.f && state.traced_bounce != 2) {' }
    'back' { '  if (sprites.bound && !sprite) {', '  if (false) {' }
    'unlit' { '(state.sprites.good && Listed(SPRITE_LIGHT_SHADERS, pixel_shader))', 'Listed(SPRITE_LIGHT_SHADERS, pixel_shader)' }
    'levels' { 'const bool levels = sprites.good && (', 'const bool levels = false && (' }
    'gate' { 'const bool layer = hands_normal && ', 'const bool layer = SceneWanted() && hands_normal && ' }
    'samples' { '!sprites.failed && atlas.MultiSampleType == D3DMULTISAMPLE_NONE;', '!sprites.failed;' }
    'basic' { "      .reuse_balanced = 2,`n", '' }
    'register' { '(found->register_index * 4), 3, state.ambient_colour', '(found->register_index * 3), 3, state.ambient_colour' }
    'maps' { 'state.replace_maps != 0.f && state.objects) {', 'state.replace_maps != 0.f) {' }
    'swapped' { "const UINT now = redraw.first;`n      const UINT before = redraw.first + redraw.window;", "const UINT before = redraw.first;`n      const UINT now = redraw.first + redraw.window;" }
    'shift' { '{.TopLeftX = 0.5f, .TopLeftY = 0.5f, ', '{' }
    'raster' { 'bridge::JitteredRows(camera.scene_rows, bridge::DrawnJitter())', 'camera.scene_rows' }
    'bones' { 'const float* matrix = matrix_of(draw, constants);', 'const float* matrix = draw.skinned ? constants.data() + draw.constants : matrix_of(draw, constants);' }
    'ghost' { 'if (draw.identity != 0 && past_of_identity.try_emplace(draw.identity, pasts.size()).second) {', "if (draw.identity != 0) {`n      past_of_identity.try_emplace(draw.identity, pasts.size());" }
    { $_ -in 'inverse', 'rounded' } { 'state.scene_rows_frame == state.frame && SameCamera(state.scene_rows, *inverse) &&', 'false &&' }
    'held' { "  if (host != nullptr) {`n    CloseSpriteLayers(host);", "  if (false) {`n    CloseSpriteLayers(host);" }
    'hoard' { '(placement.frame == placement.made_frame ? PLACE_STILL_FRAMES : PLACE_RELEASE_FRAMES)', 'PLACE_RELEASE_FRAMES' }
    'half' { ' - (shift[0] * values[0]) - (shift[1] * values[1])', '' }
    'starts' { 'camera.pixel_offsets = bridge::PixelOffsets(inverse, eye, shift);', '' }
    'flag' { '? POSITIONS_FROM_EYE :', '? 0u :' }
    'refused' { "    StopGpuSync(host, context, refused);`n  }`n  WaitHost(host);", "  }`n  WaitHost(host);" }
    'game_rows' { 'rows_frame != UINT32_MAX && rows_frame + 1 == state.frame &&', 'false &&' }
    'other_camera' { '<= 0.01)) return false;', '<= 1e30)) return false;' }
    'lost' { 'state.motion_objects = {};', 'state.motion_objects = {.failed = state.motion_objects.failed};' }
    # One walk in draw order: each draw its equal, else the nearest of its mesh not taken yet.
    'walk' { "    if (same == past_of_identity.end()) {`n", @'
    if (same == past_of_identity.end() || pasts[same->second].taken) {
      Past* nearest = nullptr;
      double nearest_distance = MATCH_REACH;
      for (Past& candidate : pasts) {
        if (candidate.taken || candidate.draw->mesh_key != draw.mesh_key || draw.shader->model < 0) continue;
        const float* now = state.constants.data() + draw.constants + (draw.shader->model * 4);
        const float* then = state.previous_constants.data() + candidate.draw->constants + (draw.shader->model * 4);
        const double distance = std::hypot(double{now[3]} - then[3], double{now[7]} - then[7], double{now[11]} - then[11]);
        if (distance > nearest_distance) continue;
        nearest = &candidate;
        nearest_distance = distance;
      }
      if (nearest != nullptr) {
        nearest->taken = true;
        units.push_back({.draw = &draw, .past = nearest->draw});
        continue;
      }

'@.Replace("`r`n", "`n") }
    'blended' { '(state.blended && !(state.motion && shader->model >= 0))', 'state.blended' }
    'reach' { 'constexpr double MATCH_REACH = 1000.0;', 'constexpr double MATCH_REACH = 5000.0;' }
    'camera' { '(camera_frame == state.frame ? 0 : ', '(false ? 0 : ' }
    # 12f's, each with the rows that must break.
    'cut_block' { 'if (state.rays && !recorded.see_through && !FindCutOut(&recorded)) {', 'if (false) {' }  # a, as before R-2689
    'cut_limit' { 'std::ceil(reference / factor)', '(reference / 4.f)' }  # b
    'cut_factor' { 'std::ceil(reference / factor)', 'reference' }  # q
    'cut_hash' { '{.hash = version.hash, .capture_shader', '{.hash = draw.shader->hash, .capture_shader' }  # e or a
    'cut_serial' { 'Mix(&look, draw.mask->serial);', '' }  # f
    'cut_slot' { 'GetMask((pixels->slot == 0) ? ', 'GetMask(true ? ' }  # j
    'cut_constants' { '(std::max(Version(recorded).registers, shader->registers) * 4));', '(shader->registers * 4));' }  # a
    'cut_limit_look' { 'Mix(&look, draw.limit->key);', '' }  # q
    'cut_object' { '.mesh = (placement != nullptr ? placement->object : 0u)', '.mesh = 0u' }  # f
    'cut_uv_look' { 'if ((version.place_constants >> (index / 4) & 1) != 0) Mix(&look, ', 'if (false) Mix(&look, ' }  # r
    'cut_one' { 'cells.kind != Cells::Kind::ONE)', 'cells.kind == Cells::Kind::MIXED)' }  # s2
    'cut_every_one' { 'GetCells(draw).kind == Cells::Kind::MIXED', 'GetCells(draw).kind != Cells::Kind::ONE' }  # s1
    'cut_cell' { 'return made->cell == cell;', 'return true;' }  # t2
    'cut_swapped' { "  if (swapped) {`n", "  if (false) {`n" }  # u
    'cut_release' { 'if (draw.cut_out == nullptr) continue;', 'continue;' }  # o
    'cut_sampler' { 'context->PSSetSamplers(0, 1, sampler.GetAddressOf());', '' }  # h
    'cut_refill' { 'ForgetMasks(dest.handle);', '' }  # f
  }
  $faultRoot = Join-Path $testBuild "fault_$Fault"
  $headers = @('ruse\ray_tracing.hpp', 'ruse\bridge.hpp', 'ruse\bridge_replay.hpp')
  if ($Fault -eq 'flag') { $headers += 'twattila\rt_core.hpp' }  # of the shared headers R.U.S.E. takes, no other includes it
  $places = 0
  foreach ($header in $headers) {
    $game = Split-Path $header
    New-Item -ItemType Directory -Force -Path (Join-Path $faultRoot "src\games\$game") | Out-Null
    $source = [System.IO.File]::ReadAllText((Join-Path $repairRoot "src\games\$header")).Replace("`r`n", "`n")
    $places += $source.Split([string[]]@($from), [System.StringSplitOptions]::None).Count - 1
    $source = $source.Replace($from, $to).Replace('#include "../../', '#include "src/').Replace('#include "../', '#include "src/games/').Replace('#include "./', "#include `"src/games/$game/")
    [System.IO.File]::WriteAllText((Join-Path $faultRoot "src\games\$header"), $source)
  }
  if ($places -ne 1) { throw "The planted fault's line is in the add-on's headers $places times, not once: $from" }
  $faultInclude = @('/I', $faultRoot)
}
$renderSize = @()
if ($RenderWidth -gt 0) { $renderSize = @("/DRUSE_TEST_RENDER_WIDTH=$RenderWidth") }
foreach ($test in $tests) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 @renderSize -Wno-deprecated-declarations -Wno-unused-command-line-argument @faultInclude /I $repairRoot /I "$repairRoot\build\ruse.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" /I "$repairRoot\external\minhook\include" (Join-Path $testRoot $test[0]) "$repairRoot\external\minhook\src\buffer.c" "$repairRoot\external\minhook\src\hook.c" "$repairRoot\external\minhook\src\trampoline.c" "$repairRoot\external\minhook\src\hde\hde64.c" "/Fe:$($test[1])" /link /OPT:REF /OPT:ICF advapi32.lib user32.lib gdi32.lib d3d9.lib d3d11.lib dxgi.lib d3dcompiler.lib opengl32.lib "$repairRoot\external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw "R.U.S.E. $($test[0]) compile failed" }
}
if ($CompileOnly) { return }
if ($Options) {
  & (Join-Path $testBuild 'ruse_option_ini.exe') $testBuild
  if ($LASTEXITCODE -ne 0) { throw 'R.U.S.E. Option.ini test failed' }
  return
}

if ($Camera) {
  & (Join-Path $testBuild "ruse_camera$suffix.exe")
  if ($LASTEXITCODE -ne 0) { throw ('R.U.S.E. camera test failed (exit 0x{0:X8})' -f $LASTEXITCODE) }
  return
}

if ($Fences) {
  Invoke-GpuJob 'tw_ruse_bridge GPU Sync hand-overs (seconds)' shared {
    & (Join-Path $testBuild "ruse_fences$suffix.exe")
    if ($LASTEXITCODE -ne 0) { throw ('R.U.S.E. GPU Sync test failed (exit 0x{0:X8})' -f $LASTEXITCODE) }
  } -NeedVramGb 1.5 -NeedRamGb 1
  return
}

if ($Light) {
  # The planted faults' shaders from the generator, whose closed form must see each of them.
  $made = Join-Path $testBuild 'light'
  # Not $fault: that is the parameter $Fault, whose set holds none of these.
  foreach ($planted in @('albedo', '0x02D5FDC4'), @('haze', '0x0653874F')) {
    & py -I (Join-Path $scripts 'ru_scene_patches.py') (Split-Path $Census) (Join-Path $repairRoot 'src\games\ruse') $made `
        '--only=GROUND_LIGHT_SHADERS,GROUND_LIGHT_GUIDE_SHADERS' "--hashes=$($planted[1])" "--fault=$($planted[0])"
    if ($LASTEXITCODE -ne 0) { throw "The generator's proof passes the planted fault $($planted[0])" }
  }
  Invoke-GpuJob 'tw_ruse_bridge ground light as light (seconds)' shared {
    & (Join-Path $testBuild "ruse_bounce_sum$suffix.exe") $Census $made
    if ($LASTEXITCODE -ne 0) { throw ('R.U.S.E. ground light test failed (exit 0x{0:X8})' -f $LASTEXITCODE) }
  } -NeedVramGb 1.5 -NeedRamGb 1.5
  return
}

if ($Sprites) {
  # The planted faults' shaders from the generator, whose own proof must see each of them.
  $made = Join-Path $testBuild 'sprites'
  foreach ($planted in 'albedo', 'alpha', 'half', 'rows', 'side') {
    & py -I (Join-Path $scripts 'ru_scene_patches.py') (Split-Path $Census) (Join-Path $repairRoot 'src\games\ruse') $made `
        '--only=UNIT_NORMAL_SHADERS,SPRITE_ATLAS_SHADERS,SPRITE_LIGHT_SHADERS' "--fault=$planted"
    if ($LASTEXITCODE -ne 0) { throw "The generator's proof passes the planted fault $planted" }
  }
  Invoke-GpuJob 'tw_ruse_bridge sprites under the rays'' light' shared {
    & (Join-Path $testBuild "ruse_sprites$suffix.exe") $Census $made
    if ($LASTEXITCODE -ne 0) { throw ('R.U.S.E. sprites test failed (exit 0x{0:X8})' -f $LASTEXITCODE) }
  } -NeedVramGb 3 -NeedRamGb 2
  return
}

if ($Motion) {
  Invoke-GpuJob 'tw_ruse_bridge motion of units' shared {
    & (Join-Path $testBuild "ruse_motion$suffix.exe") $Census
    if ($LASTEXITCODE -ne 0) { throw ('R.U.S.E. motion test failed (exit 0x{0:X8})' -f $LASTEXITCODE) }
  } -NeedVramGb 3 -NeedRamGb 2
  return
}

if ($Replay) {
  $cases = Join-Path $testBuild 'replay_cases.bin'
  $described = Join-Path $testBuild 'replay_cases.json'
  & py -I (Join-Path $scripts 'ru_replay_check.py') prepare $cases $described
  if ($LASTEXITCODE -ne 0) { throw 'H3 cases not made' }
  foreach ($driver in 'debug', 'gpu') {
    $positions = Join-Path $testBuild "replay_$driver.bin"
    # An earlier run's positions never pass: the check reads only what this run wrote.
    Remove-Item -LiteralPath $positions -Force -ErrorAction SilentlyContinue
    $run = {
      & (Join-Path $testBuild 'ruse_replay.exe') $cases $positions $driver
      if ($LASTEXITCODE -ne 0) { throw "H3 replay on $driver failed (exit $LASTEXITCODE)" }
    }
    Invoke-GpuJob "tw_ruse_bridge H3 replay ($driver)" shared $run -NeedVramGb 1 -NeedRamGb 1
    & py -I (Join-Path $scripts 'ru_replay_check.py') check $described $positions
    if ($LASTEXITCODE -ne 0) { throw "H3 on $driver failed" }
  }
  return
}
# H2 runs on this tree's helper alone: without one in -Helper, an older run's copy beside the test goes (H2 skipped),
# deleted only inside tools\tw\testbin (a -Build elsewhere may hold a real helper: the run stops instead).
$staleHelper = Join-Path $testBuild 'renodx-tw-dlaa64.exe'
$helperGiven = Test-Path -LiteralPath (Join-Path $Helper 'renodx-tw-dlaa64.exe')
if (-not $helperGiven -and (Test-Path -LiteralPath $staleHelper)) {
  $testbin = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\testbin\'
  $buildFull = [System.IO.Path]::GetFullPath($testBuild).TrimEnd('\') + '\'
  if (-not $buildFull.StartsWith($testbin, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "No helper in $Helper and an older one in $testBuild (outside testbin, not deleted): pass -Helper."
  }
  "No helper in $Helper`: the older copy beside the test removed (H2 skipped)."
  Remove-Item -LiteralPath $staleHelper -Force
}
# D3D12: the Agility SDK's folder, which the helper looks for beside itself.
foreach ($folder in '.', 'D3D12') {
  $target = Join-Path $testBuild $folder
  foreach ($file in Get-ChildItem -LiteralPath (Join-Path $Helper $folder) -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -in '.exe', '.dll' }) {
    $there = Get-Item -LiteralPath (Join-Path $target $file.Name) -ErrorAction SilentlyContinue
    # The last run's copy: its helper may still be closing and hold the file.
    if ($there -and $there.Length -eq $file.Length -and $there.LastWriteTimeUtc -eq $file.LastWriteTimeUtc) { continue }
    New-Item -ItemType Directory -Force -Path $target | Out-Null
    Copy-Item -LiteralPath $file.FullName -Destination $target -Force
  }
}
if (Test-Path -LiteralPath (Join-Path $testBuild 'renodx-tw-dlaa64.exe')) {
  foreach ($name in 'nvngx_dlss.dll', 'nvngx_dlssd.dll', 'nvngx_dlssg.dll', 'sl.interposer.dll', 'sl.common.dll', 'sl.dlss_g.dll', 'sl.reflex.dll', 'sl.pcl.dll') {
    if (-not (Test-Path -LiteralPath (Join-Path $Helper $name))) { Copy-Item -LiteralPath (Join-Path $Ngx $name) -Destination $testBuild -Force }
  }
}
if ($Scale) {
  $device = if ($Pure) { 'pure' } else { 'plain' }
  Invoke-GpuJob "tw_ruse_bridge Render size reduction ($device, $Upscaler)" shared {
    & (Join-Path $testBuild 'ruse_scale.exe') $Census $Upscaler $device
    if ($LASTEXITCODE -ne 0) { throw ('R.U.S.E. scale test failed (exit 0x{0:X8})' -f $LASTEXITCODE) }
  }
  return
}
if ($Cut) {
  Invoke-GpuJob "tw_ruse_bridge cut-outs in the rays (GPU) $Fault" shared {
    & (Join-Path $testBuild "ruse_bridge$suffix.exe") $Census $Upscaler cut $(if ($Bench) { 'bench' } elseif ($Fault) { 'short' } else { 'long' })
    if ($LASTEXITCODE -ne 0) { throw ('R.U.S.E. cut-outs test failed (exit 0x{0:X8})' -f $LASTEXITCODE) }
  } -NeedVramGb 10 -NeedRamGb 6
  return
}
if ($AntiAliasing) {
  # The rays at 3840 x 2160 (12, 12b, 12d) beside the anti-aliasing: a guess with room, not measured.
  Invoke-GpuJob 'tw_ruse_bridge H2 anti-aliasing and rays (GPU)' shared {
    & (Join-Path $testBuild "ruse_bridge$suffix.exe") $Census $Upscaler aa $Preset
    if ($LASTEXITCODE -ne 0) { throw ('R.U.S.E. anti-aliasing test failed (exit 0x{0:X8})' -f $LASTEXITCODE) }
  } -NeedVramGb 10 -NeedRamGb 6
  return
}
$bridge = {
  & (Join-Path $testBuild 'ruse_bridge.exe') $Census $Upscaler
  if ($LASTEXITCODE -ne 0) { throw ('R.U.S.E. bridge test failed (exit 0x{0:X8})' -f $LASTEXITCODE) }
}
if ($Shared) {
  if (Test-Path -LiteralPath (Join-Path $testBuild 'renodx-tw-dlaa64.exe')) { throw '-Shared runs without the helper: pass a -Helper folder without one.' }
  Invoke-GpuJob 'tw_ruse_bridge (GPU, no helper)' shared $bridge -NeedVramGb 4 -NeedRamGb 4
} else {
  Invoke-GpuJob 'tw_ruse_bridge (GPU, FG paced)' exclusive $bridge
}
