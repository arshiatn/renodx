# Our ambient occlusion where the game draws none, and the cut-outs without a shadow pass (tests.cpp: what each line holds and its
# bar), with Attila's own addon.cpp rows, on the graphics card (about a minute).
# Needs an embedded shaders' folder of a renodx-twattila.addon64 build (-Include; build\twattila.include), two recorded frames
# (frames.py, from -Recordings) and the dumped shaders (-Dumps: the game's packs', blood.pack's, The Dawnless Days'; names.tsv beside
# the folder). -Tree: another tree's src (the one before the change: it has to fail).
# -Fault: one place changed in a copy of the tree ($faults below, one build each): the test has to fail in the line named there. The two of
# addon.cpp are read from its text at the run, so -Step run with the tree's own build does for them.
# -Game twrome2 or twthronesofbritannia: that add-on's builds and rows (-Include: its build's folder) on the same recorded frames;
# -Revision: that commit's addon.cpp text (the one before the change: it has to fail).
# -Part one_mask: one_mask.hpp's rows instead (one march for GT-VBAO and the Light Bounce), Attila alone; its -Include must have that march's
# shaders (light_bounce_trace_mask); no dumps read. Its faults are those from "late" on, each with the rows it needs alone.
# -Step build | run | all. The run holds a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it).
param([ValidateSet('twattila', 'twrome2', 'twthronesofbritannia')][string]$Game = 'twattila', [string]$Revision = '', [string]$Tree = '', [string]$Include = '', [string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock,
  [string]$Recordings = 'D:\Dev\d11_dumps', [ValidateSet('', 'one_mask')][string]$Part = '',
  [ValidateSet('', 'viewport', 'open', 'slot', 'torch', 'cut_out', 'half_reader', 'left', 'left_look', 'late', 'pass', 'bypass', 'blurs', 'missed', 'stencil', 'marks', 'noted', 'look', 'small', 'view', 'white', 'freed', 'radius', 'objects', 'noise', 'msaa', 'cut', 'switched', 'own_look', 'bound_twice')][string]$Fault = '',
  [string[]]$Dumps = @('D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\thrones\attila_blood_cso'),
    (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs\twattila_tdd\cso')))
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$external = Join-Path $repo 'external'
if (-not $Tree) { $Tree = $repo }
if (-not $Include) { $Include = Join-Path $repo "build\$Game.include" }
# Test programs only in the maintainer's excluded folder, one a worktree.
if (-not $Out) { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\tw_ao_at_sun') (Split-Path -Leaf $repo); if ($Game -ne 'twattila') { $Out = "${Out}_$Game" } }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$faults = @{
  # Another view's sun draw takes ours.
  viewport = @{ File = 'ao_at_sun.hpp'; Old = '(?s)  if \(game_viewport_count == 0 .*?\n  \}\r?\n'; New = ''; Fails = "T6 (another view's viewport|a view beside the corner)" }
  # Nothing bound at the slot: no open AO in its place under the rays' AO.
  open = @{ File = 'rt_scene.hpp'; Old = 'if \(!game_ao && !objects\.open_ao\) \{'; New = 'if (false) {'; Fails = "T3 the rays' AO at \d+ %, nothing at the slot" }
  # Ours left at the slot after the sun draw.
  slot = @{ File = 'ao_at_sun.hpp'; Old = '(?s)    renodx::utils::command_action::Register\(\s*internal::OnSunDrawSlot,.*?&draw\);\r?\n'; New = ''; Fails = 'T14' }
  # A torch in the readers' list.
  torch = @{ File = 'addon.cpp'; Old = '\{\.shader_hash = 0x485F33D7, \.ao_slot = 7\},'; New = '{.shader_hash = 0x6426B042, .ao_slot = 4},'; Fails = 'T14' }
  # One of The Dawnless Days' cut-outs not listed.
  cut_out = @{ File = 'addon.cpp'; Old = '0x0056B78C, '; New = ''; Fails = "T13 the dump's \d+ rigid" }
  # The half-size reflection pass below 100 % left out of the readers.
  half_reader = @{ File = 'ao_readers.hpp'; Old = 'MainOrHalfViewport\(native\)'; New = 'MainViewport(native)'; Fails = 'T10 the environment pass at half size' }
  # The trace left to the sun draws: ours stays at the slot where the game's pass ran; the torches' Game's Look keeps the pass's picture.
  left = @{ File = 'ao_at_sun.hpp'; Old = 'if \(!rt_scene::internal::active\.load\(std::memory_order_relaxed\) && \(GamePassHasIt\(\) \|\| !runtime\.wanted\)\) return \{\};'
    New = 'if (GamePassHasIt() || (!runtime.wanted && !rt_scene::internal::active.load(std::memory_order_relaxed))) return {};'; Fails = 'T17 the trace left' }
  left_look = @{ File = 'rt_scene.hpp'; Old = 'open_share = runtime\.objects\.combined_srv;'; New = ''; Fails = "T17 a torch under the Game's Look" }

  # one_mask: the open share of the frame before.
  late = @{ Part = 'one_mask'; Rows = 'pictures'; File = 'ao_at_sun.hpp'; Old = 'runtime\.drawn = light_bounce::TraceBefore\(native, draw, objects\.target\.Get\(\)\);'
    New = 'static std::array<ComPtr<ID3D11Texture2D>, 2> late; ComPtr<ID3D11Device> of; native->GetDevice(of.GetAddressOf()); D3D11_TEXTURE2D_DESC as = {}; objects.texture->GetDesc(&as); for (auto& one : late) { if (!one) of->CreateTexture2D(&as, nullptr, one.GetAddressOf()); } runtime.drawn = light_bounce::TraceBefore(native, draw, objects.target.Get()); native->CopyResource(late[0].Get(), objects.texture.Get()); native->CopyResource(objects.texture.Get(), late[1].Get()); std::swap(late[0], late[1]);'
    Fails = 'O2 ' }
  # The sun draw asks only whether the game's pass ran.
  pass = @{ Part = 'one_mask'; Rows = 'pictures'; File = 'ao_at_sun.hpp'; Old = 'return runtime\.game_pass_ran && !light_bounce::SharesMask\(\);'; New = 'return runtime.game_pass_ran;'; Fails = 'O1 ' }
  # The pass left out by its first hook: the rays' hook behind it never runs.
  bypass = @{ Part = 'one_mask'; Rows = 'pictures'; File = 'ao_pass.hpp'; Old = '(runtime\.open_frame = internal::runtime\.frame;\r?\n\s+)return \{\};'; New = '$1return {.bypass = true};'; Fails = 'O7 ' }
  # The blurs of a small view's pass white, as the main one's.
  blurs = @{ Part = 'one_mask'; Rows = 'small'; File = 'ao_pass.hpp'; Old = '  runtime\.open_frame = UINT64_MAX;  // the blurs after it are of this pass\r?\n'; New = ''; Fails = "O5 \w+: a small view's" }
  # No march before the sun draws, never refused.
  missed = @{ Part = 'one_mask'; Rows = 'alone'; File = 'light_bounce.hpp'; Old = 'refusal->refused = refusal->refused \|\| refusal->missed >= 2u;'; New = ''; Fails = 'O11 ' }
  # Plants: the march's planes without the stencil; the marks not asked for.
  stencil = @{ Part = 'one_mask'; Rows = 'plants'; File = 'light_bounce.hpp'; Old = 'inputs\[FRAMES_VIEW\] = stencil;'; New = 'inputs[FRAMES_VIEW] = nullptr;'; Fails = 'O6 \w+: \d+ of the prepared' }
  marks = @{ Part = 'one_mask'; Rows = 'plants'; File = 'light_bounce.hpp'; Old = 'material_id::SetMarks\(material_id::MARKS_HISTORY, true\);'; New = ''; Fails = 'O6 \w+: under Ray' }
  # The open share not told as this frame's GT-VBAO; a torch's Game's Look without it; its view not kept.
  noted = @{ Part = 'one_mask'; Rows = 'pictures'; File = 'ao_at_sun.hpp'; Old = 'ao_pass::NoteOurs\(objects\.texture\.Get\(\), objects\.view\.Get\(\), view_size\);'; New = ''; Fails = 'O(3|10) ' }
  look = @{ Part = 'one_mask'; Rows = 'pictures'; File = 'rt_scene.hpp'; Old = 'open_share = \(left_white \? ao_pass::GtvbaoView\(native\) : nullptr\);'; New = 'open_share = nullptr;'; Fails = 'O3 \w+, SSAO on: a torch' }
  # That picture also where the game's own is not white.
  own_look = @{ Part = 'one_mask'; Rows = 'pictures'; File = 'rt_scene.hpp'; Old = 'open_share = \(left_white \? ao_pass::GtvbaoView\(native\) : nullptr\);'; New = 'open_share = ao_pass::GtvbaoView(native);'; Fails = 'O3 \w+, SSAO (off|switched off in a battle): a torch' }
  view = @{ Part = 'one_mask'; Rows = 'pictures'; File = 'ao_pass.hpp'; Old = 'runtime\.ao_picture = picture_view;'; New = ''; Fails = 'O3 ' }
  # At 100 % a small view's pass white too; the torches ask for the last pass, not the main view's.
  small = @{ Part = 'one_mask'; Rows = 'small'; File = 'ao_pass.hpp'; Old = 'if \(viewport\.Width == static_cast<float>\(view_size\[0\]\) && viewport\.Height == static_cast<float>\(view_size\[1\]\)\) \{'; New = '{'; Fails = "O5 \w+: a small view's" }
  white = @{ Part = 'one_mask'; Rows = 'small'; File = 'ao_pass.hpp'; Old = 'return internal::runtime\.white_frame == internal::runtime\.frame;'; New = 'return internal::runtime.open_frame == internal::runtime.frame;'; Fails = 'O5 \w+: the main view' }
  # The mask alone: its memory given back each present with the Light Bounce off; the bounce's saved radius; the bounce's own textures; one
  # noise for every frame under Ray Reconstruction at Full.
  freed = @{ Part = 'one_mask'; Rows = 'pictures'; File = 'light_bounce.hpp'; Old = 'const bool beside_bounce = settings\.strength > 0\.f && !runtime\.rays;'; New = '$0 if (settings.strength <= 0.f) runtime.mask = {};'; Fails = 'O4 alone' }
  radius = @{ Part = 'one_mask'; Rows = 'alone'; File = 'light_bounce.hpp'; Old = '\.radius = \(beside_bounce \? settings\.radius : \(rows\.radius \* runtime\.sliders\.units_per_metre\)\),'; New = '.radius = settings.radius,'; Fails = 'O8 ' }
  objects = @{ Part = 'one_mask'; Rows = 'pictures'; File = 'light_bounce.hpp'; Old = 'auto& objects = \(mask \? runtime\.mask : runtime\.objects\);'; New = 'auto& objects = runtime.objects;'; Fails = 'O(4|9) alone' }
  noise = @{ Part = 'one_mask'; Rows = 'alone'; File = 'light_bounce.hpp'; Old = '\.frame = \(white \? white_noise : \('; New = '.frame = (false ? white_noise : ('; Fails = 'O12 alone: under Ray Reconstruction at Full' }
  # The game's MSAA forgotten when a row changes; the history kept through a camera cut.
  msaa = @{ Part = 'one_mask'; Rows = 'alone'; File = 'light_bounce.hpp'; Old = '\r?\n\s+\|\| runtime\.mask_light\[3\] > 1u;'; New = ';'; Fails = 'O11 alone: another row while' }
  cut = @{ Part = 'one_mask'; Rows = 'alone'; File = 'light_bounce.hpp'; Old = '(// In both of the frame''s marches\.\r?\n)\s+settings\.history = 0\.f;'; New = '$1'; Fails = 'O14 ' }
  # A texture read and written in one draw: the debug layer's word alone.
  bound_twice = @{ Part = 'one_mask'; Rows = 'small'; File = 'light_bounce.hpp'; Old = 'inputs\[OPEN_SLOT - VIEWS_SLOT\] = objects->traced_open\.srv\.Get\(\);'; New = 'inputs[OPEN_SLOT - VIEWS_SLOT] = objects->history_open[index].srv.Get();'; Fails = 'O13 the D3D11 debug layer' }
  # Switched off in a battle, the march's textures stay.
  switched = @{ Part = 'one_mask'; Rows = 'switch'; File = 'light_bounce.hpp'; Old = '&& objects\.form == form\r?\n'; New = "&& (objects.form == form || objects.form == Form::SHARED)`n"; Fails = 'O15 shared: switched off' }
}
if (($Fault -or $Part) -and $Game -ne 'twattila') { throw 'tw_ao_at_sun: the faults and -Part are for Attila alone' }
if ($Fault -and "$($faults[$Fault].Part)" -ne $Part) { throw "tw_ao_at_sun: the fault '$Fault' is of -Part '$($faults[$Fault].Part)'" }
if ($Fault) {
  $copy = Join-Path $Out "tree_$Fault"
  foreach ($folder in 'src\games\twattila', 'src\shaders', 'src\utils', 'src\mods', 'test\tw_particle_history') {
    New-Item -ItemType Directory -Force -Path (Join-Path $copy $folder) | Out-Null
    Copy-Item -Path (Join-Path $Tree "$folder\*") -Destination (Join-Path $copy $folder) -Recurse -Force
  }
  $file = Join-Path $copy "src\games\twattila\$($faults[$Fault].File)"
  $text = [IO.File]::ReadAllText($file)
  if ([regex]::Matches($text, $faults[$Fault].Old).Count -ne 1) { throw "tw_ao_at_sun: the fault's place in $file" }
  [IO.File]::WriteAllText($file, [regex]::Replace($text, $faults[$Fault].Old, $faults[$Fault].New))
  $Tree = $copy
}
$exe = Join-Path $Out $(if ($Part) { "$Part$Fault.exe" } else { 'ao_at_sun.exe' })
$defines = @(switch ($Game) { 'twattila' { '/DRENODX_TW_TRACED_GI_FORM' } 'twrome2' { '/DAO_GAME_ROME2' } 'twthronesofbritannia' { '/DAO_GAME_THRONES' } })
if ($Part) {
  $defines += '/DAO_ONE_MASK'
  $Dumps = @(if ($Fault) { $faults[$Fault].Rows })
}
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Push-Location -LiteralPath $Out
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 @defines -Wno-deprecated-declarations /I $Tree /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw 'tw_ao_at_sun: compile failed' }
  } finally {
    Pop-Location
  }
}
if ($Step -eq 'build') { return }
& python -I -B (Join-Path $PSScriptRoot 'frames.py') $Recordings (Join-Path $Out 'frames') | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'tw_ao_at_sun: no recorded frames' }
$addon = Join-Path $Tree "src\games\$Game\addon.cpp"
if ($Revision) {
  $sources = Join-Path $Out "src_$Revision"
  New-Item -ItemType Directory -Force -Path $sources | Out-Null
  & git -C $repo archive --format=tar -o "$sources.tar" $Revision "src/games/$Game/addon.cpp"
  if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
  & "$env:SystemRoot\System32\tar.exe" -xf "$sources.tar" -C $sources
  if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
  $addon = Join-Path $sources "src\games\$Game\addon.cpp"
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (-not $NoLock) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ao_at_sun (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 4 -NeedRamGb 5
}
try {
  $lines = @(& $exe (Join-Path $Out 'frames\frames.txt') $addon @Dumps)
  $code = $LASTEXITCODE
  $lines
  if ($Fault) {
    $seen = @($lines -match "^FAIL $($faults[$Fault].Fails)").Count
    if ($code -eq 0 -or $seen -eq 0) { throw "tw_ao_at_sun: the fault '$Fault' was not seen" }
    "the fault '$Fault' was seen: $seen lines"
  } elseif ($code -ne 0) {
    throw 'tw_ao_at_sun: failed'
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
exit 0  # the last planted fault ended its program with an error, as it must
