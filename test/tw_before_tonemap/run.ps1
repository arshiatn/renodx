# The upscaler before the tone mapper (tests.cpp: design d4_upscale's bars B1-B17 and the review pair's, R1; B18-B22; W1-W17: the picture before particles, R-203, R-2783; F1-F6: FSR's masks, R-2671).
# R3, R4: Rome II's table of readers (its addon.cpp's own hashes) and exposure shader, `before_tonemap.exe R <the folder with src>`.
# Static bars here: the addon registers the scene's readers after the particles' layer (B1c), its table is tests.cpp's.
# -Mutants: each mutant applied to a mirror of this tree's src folders in the test folder (the worktree is never
# written), built and run: it must fail with a FAIL line naming one of its Kills bars, else NOT KILLED; one that does
# not build is BUILD FAILED; either fails the run. -Only M1,M2,...: those alone.
# Needs a twattila build's include folder (-Include, by default build\twattila.include). The programs in -OutDir (by
# default the maintainer's excluded folder tools\tw\testbin\tw_before_tonemap\<worktree>). On the GPU at 3840 x 2160, each run
# under its own shared ticket of tools\tw's GPU lock (3 GB VRAM, 2 GB RAM); -NoLock: the caller holds it.
# Each build goes through tools\tw's build queue (lab\build_lock.py) and holds no ticket.
# -Light <game folders, comma-separated>: bars G1 and G2 alone, the place after the tone mapper, each game with its own built
# passes (build\<game>.include) and the lines of its Update() that say what the frame is. Planted faults, each its bar must name.
# A game whose place after the tone mapper is the display's encoding (its encoded_frame line: Rome II) has bar R5 in their place;
# planted: that line gone.
# G1: a game's linear_frame line gone; that line for the HDR modes alone; a game whose passes are compiled for light, with
# passes that are not (twwarhammer's). G2, in the first game: the header's hook for the frame's first draw taken at every draw.
# -Thrones: bars T1-T4 alone, Thrones of Britannia's tables and its two Install lines cut from its addon.cpp, with planted faults in
# that text: the upscaler's hooks registered before the particles' layer (T2), t00's points looked for at slot 1 (T3); and in the sun's
# rays' shader: no render share, the share without the hold at the picture's edge (T4). -Dumps: the folder with the shipped shaders (only read).
# -Step build: every program of the other switches, nothing run (under one hold of the build queue: build_lock.py run -- this);
# -Step run: those programs.
param([string]$Include = '', [string]$OutDir = '', [string]$Lock = '', [switch]$NoLock, [switch]$Mutants, [string[]]$Only = @(), [string]$Light = '', [switch]$Thrones,
      [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16',
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_before_tonemap') (Split-Path -Leaf $repairRoot) }
$external = Join-Path $repairRoot 'external'
if (-not $Light -and -not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "missing $Include\embed\shaders.h" }

# B1c: the last of the callbacks on the luma pass, so the particles' layer is in the scene first.
$addon = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\addon.cpp'))
$layer = $addon.IndexOf('twattila::particle_layer::Install(')
$readers = $addon.IndexOf('twattila::anti_aliasing::InstallSceneReaders(')
if ($layer -lt 0 -or $readers -lt $layer) { throw 'B1c static bar: InstallSceneReaders does not come after particle_layer::Install' }
$tableForms = @('{.shader_hash = 0x781681E4, .scene_slot = 0},', '{.shader_hash = 0x8BF6B657, .scene_slot = 1, .tone_mapper = true, .points_slot = 0},',
                '{.shader_hash = 0x95398068, .scene_slot = 0, .tone_mapper = true, .constant_points = true},',
                '{.shader_hash = 0x6E20B0EF, .scene_slot = 0, .tone_mapper = true, .constant_points = true},',
                'SCENE_POINTS_SHADERS = WithTwins<0>(std::array<uint32_t, 1>{0x00016F65});',
                'SCENE_LATE_DRAWS = WithTwins<3>(std::array<uint32_t, 12>{', '0x0124E91B, ', '.late_draws = SCENE_LATE_DRAWS}')
foreach ($form in $tableForms) { if (-not $addon.Contains($form)) { throw "the addon's table is not the test's: $form" } }
'B1c static bar, the readers'' table: ok'
# W10: the picture before particles is copied with fog shadows off too: its own hooks at the fog, after the fog shadows' (they
# light the fog's draw first) and before the particles' layer.
$fogShadows = $addon.IndexOf('twattila::rt_scene::InstallFogShadows(')
$before = $addon.IndexOf('twattila::anti_aliasing::InstallColorBefore(')
if ($fogShadows -lt 0 -or $before -lt $fogShadows -or $layer -lt $before) { throw 'W10 static bar: InstallColorBefore is not between InstallFogShadows and particle_layer::Install' }
'W10 static bar: ok'

$buildLock = Join-Path $tools 'lab\build_lock.py'
if (-not (Test-Path -LiteralPath $buildLock)) { throw "missing $buildLock" }

$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir

# `$Root`: the src folders' root first (its src\games\twattila\anti_aliasing.hpp), then this tree (the test's headers).
function Build-Test([string]$Root, [string]$Exe, [string[]]$Defines = @()) {
  if ($Step -eq 'run') { return [int](-not (Test-Path -LiteralPath $Exe)) }
  if (Test-Path -LiteralPath $Exe) { Remove-Item -LiteralPath $Exe -Force }
  & python -I -B $buildLock run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 @Defines -Wno-deprecated-declarations /I $Root /I $repairRoot /I $Include /I "$external\reshade" `
    /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$Exe" `
    /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib `
    d3dcompiler.lib dxguid.lib | Out-Host
  return $LASTEXITCODE
}

# A program's run (`W`: the picture before particles' bars alone): its output lines (also shown) and exit code.
function Invoke-Test([string]$Exe, [string[]]$Arguments = @()) {
  $record = $null
  if (-not $NoLock) { $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_before_tonemap (GPU)' -Kind shared -NeedVramGb 3 -NeedRamGb 2 -SettleS 0 -Lock $Lock }
  try {
    $lines = @(& $Exe @Arguments 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
  } finally {
    if ($record) { Exit-GpuLock -Record $record -Lock $Lock | Out-Host }
  }
  $lines | Out-Host
  return @{ Lines = $lines; Code = $code }
}

# This tree's src folders in -OutDir with one fault: `Old`, there exactly once, is `New` (`File`: beside anti_aliasing.hpp, or it).
# The mirror's path; empty: the text is not there exactly once.
function New-FaultyMirror([hashtable]$Fault) {
  $mirror = Join-Path $OutDir 'mutant_src'
  foreach ($folder in 'games\twattila', 'utils', 'shaders', 'mods') {
    & robocopy (Join-Path $repairRoot "src\$folder") (Join-Path $mirror "src\$folder") /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
  }
  $file = Join-Path $mirror "src\games\twattila\$(if ($Fault.File) { $Fault.File } else { 'anti_aliasing.hpp' })"
  $text = [IO.File]::ReadAllText($file).Replace("`r`n", "`n")
  if (([regex]::Matches($text, [regex]::Escape($Fault.Old))).Count -ne 1) { return '' }
  [IO.File]::WriteAllText($file, $text.Replace($Fault.Old, $Fault.New))
  return $mirror
}

if ($Thrones) {
  if (-not $NoLock) { Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force }
  $shipped = Join-Path $Dumps 'dump_shader_twthronesofbritannia_pack\cso\0x6DF94874.ps_4_0.cso'
  if (-not (Test-Path -LiteralPath $shipped)) { throw "missing $shipped" }
  $sunRays = Join-Path $repairRoot 'src\games\twthronesofbritannia\shaders\godrays00_0x6DF94874.ps_4_0.hlsl'
  $source = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twthronesofbritannia\addon.cpp')).Replace("`r`n", "`n")
  $tables = @(foreach ($name in 'PARTICLE_LAYER_READERS', 'RENDER_SCALE_READS', 'SCENE_READERS', 'SCENE_POINTS_SHADERS', 'SCENE_LATE_DRAWS') {
    $table = [regex]::Match($source, "(?s)constexpr std::array<[^>]*> $name = \{.*?\};\n")
    if (-not $table.Success) { throw "Thrones' $name is not in its addon.cpp" }
    $table.Value
  }) -join "`n"
  $install = @([regex]::Matches($source, '(?s)\n  twattila::(particle_layer::Install|anti_aliasing::InstallSceneReaders)\(.*?\);') | ForEach-Object { $_.Value.Replace('twattila::rt_scene::', '') })
  if ($install.Count -ne 2 -or -not $source.Contains('AaSliders aa_sliders = {.dlss_input = 0.f};') -or -not $source.Contains('.has_dlss_input = true,')) {
    throw 'T1 static bar: Thrones does not install its layer and its scene readers once each, with DLSS Input at Before and its row'
  }
  $failed = @()
  foreach ($planted in @{ Name = '' }, @{ Name = 'order'; Kills = 'T2' }, @{ Name = 'points'; Kills = 'T3'; Old = '.points_slot = 0}'; New = '.points_slot = 1}' }) {
    $name = "thrones$(if ($planted.Name) { "_$($planted.Name)" })"
    $folder = Join-Path $OutDir $name
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    $text = $tables
    if ($planted.Old) {
      if (([regex]::Matches($text, [regex]::Escape($planted.Old))).Count -ne 1) { $failed += "$name`: its text is not there exactly once"; continue }
      $text = $text.Replace($planted.Old, $planted.New)
    }
    [IO.File]::WriteAllText((Join-Path $folder 'thrones_tables.inc'), $text)
    [IO.File]::WriteAllText((Join-Path $folder 'thrones_install.inc'), "$($(if ($planted.Name -eq 'order') { $install[1], $install[0] } else { $install }) -join '')`n")
    $thronesExe = Join-Path $folder 'thrones.exe'
    if ((Build-Test $repairRoot $thronesExe @('/DTW_THRONES', "/I$folder")) -ne 0) { $failed += "$name`: BUILD FAILED"; continue }
    if ($Step -eq 'build') { continue }
    $thronesRun = Invoke-Test $thronesExe @('W', $shipped, $sunRays)
    if ($planted.Name) {
      if (@($thronesRun.Lines | Where-Object { $_ -match "^FAIL $($planted.Kills) line" }).Count -eq 0) { $failed += "$name`: NOT KILLED (by $($planted.Kills))" } else { "$name`: killed by $($planted.Kills)" }
    } elseif ($thronesRun.Code -ne 0 -or -not ($thronesRun.Lines -contains 'BEFORE TONE MAPPING: ALL PASSED')) { $failed += "$name`: exit $($thronesRun.Code)" }
  }
  $place = 'RenderShareUv(to_pixel + sun_position.xy, depth_size)'
  foreach ($fault in @{ Name = 'rays'; New = 'to_pixel + sun_position.xy' }, @{ Name = 'edge'; New = '(to_pixel + sun_position.xy) * FrameRenderShare()' }) {
    if ($Step -eq 'build') { continue }
    $faultRun = Invoke-Test (Join-Path $OutDir 'thrones\thrones.exe') @('W', $shipped, $sunRays, $place, $fault.New)
    $lines = @($faultRun.Lines | Where-Object { $_ -match '^FAIL ' })
    if ($lines.Count -eq 0 -or @($lines | Where-Object { $_ -notmatch '^FAIL T4 line' }).Count) { $failed += "thrones_$($fault.Name): NOT KILLED (by T4 alone)" } else { "thrones_$($fault.Name): killed by T4" }
  }
  if ($failed.Count) {
    $failed | ForEach-Object { "FAIL $_" }
    throw 'THRONES: failed'
  }
  $(if ($Step -eq 'build') { 'THRONES: ALL BUILT' } else { 'THRONES: ALL PASSED' })
  return
}

if ($Light) {
  if (-not $NoLock) { Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force }
  $failed = @()
  $games = @($Light -split ',')
  $twiceAsked = $false  # G2's fault: once, in the first game that has the bar
  foreach ($game in $games) {
    $source = [IO.File]::ReadAllText((Join-Path $repairRoot "src\games\$game\addon.cpp"))
    $update = [regex]::Match($source, '(?s)auto aa_settings = twattila::feature_settings::AaSettings\(aa_sliders\);(.*?)twattila::anti_aliasing::Update\(swapchain, aa_settings\);')
    if (-not $update.Success) { throw "$game`: its Update() has no anti-aliasing settings" }
    $lines = @([regex]::Matches($update.Groups[1].Value, '(?m)^\s*aa_settings\.(frame_gamma|linear_frame|encoded_frame) = [^;]*;') | ForEach-Object { $_.Value.Trim() })
    $compiled = [IO.File]::ReadAllText((Join-Path $repairRoot "src\games\$game\aa_dlaa_prepare.cs_5_0.hlsl")).Contains('#define TW_AA_FRAME_LINEAR 1')
    $encoded = [bool]($lines -match 'encoded_frame = true')
    $twice = -not $encoded -and -not $twiceAsked
    if ($twice) { $twiceAsked = $true }
    foreach ($planted in @('', 'planted') + @(if (-not $compiled -and -not $encoded) { 'hdr_alone' }) + @(if ($twice) { 'twice' })) {
      $name = "$game$(if ($planted) { "_$planted" })"
      $kills = $(if ($planted -eq 'twice') { 'G2' } elseif ($encoded) { 'R5' } else { 'G1' })
      $folder = Join-Path $OutDir $name
      New-Item -ItemType Directory -Force -Path $folder | Out-Null
      $Include = Join-Path $repairRoot "build\$(if ($planted -eq 'planted' -and $compiled) { 'twwarhammer' } else { $game }).include"
      if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "missing $Include\embed\shaders.h" }
      $used = $lines
      if ($planted -eq 'planted') { $used = @($lines | Where-Object { $_ -notmatch $(if ($encoded) { 'encoded_frame' } else { 'linear_frame' }) }) }
      if ($planted -eq 'hdr_alone') { $used = @($lines | ForEach-Object { $_ -replace 'linear_frame = .*', 'linear_frame = IsHDRMode();' }) }
      if ($kills -eq 'G1' -and $planted -and -not $compiled -and -not (Compare-Object $lines $used)) { $failed += "$name`: its fault is the game's own text"; continue }
      [IO.File]::WriteAllLines((Join-Path $folder 'frame_light_lines.inc'), [string[]]$used)
      "$name`: $($used -join ' ')$(if ($compiled) { ' (passes compiled for light)' })"
      $lightExe = Join-Path $folder 'frame_light.exe'
      $root = $repairRoot
      if ($planted -eq 'twice' -and $Step -ne 'run') {
        $root = New-FaultyMirror @{ Old = '  } else if (first_draw) {'; New = '  } else {' }
        if (-not $root) { $failed += "$name`: its text is not there exactly once"; continue }
      }
      if ((Build-Test $root $lightExe @('/DTW_FRAME_LIGHT', "/DTW_FRAME_LINEAR_PASSES=$([int]$compiled)", "/DTW_FRAME_ENCODED=$([int]$encoded)", "/DTW_FRAME_SDR_LIGHT=$([int]($game -match '^(twwarhammer2?|twattila|twthronesofbritannia)$'))", "/I$folder")) -ne 0) { $failed += "$name`: BUILD FAILED"; continue }
      if ($Step -eq 'build') { continue }
      $lightRun = Invoke-Test $lightExe
      if ($planted) {
        if (@($lightRun.Lines | Where-Object { $_ -match "^FAIL $kills line" }).Count -eq 0) { $failed += "$name`: NOT KILLED (by $kills)" } else { "$name`: killed by $kills" }
      } elseif ($lightRun.Code -ne 0 -or -not ($lightRun.Lines -contains 'BEFORE TONE MAPPING: ALL PASSED')) { $failed += "$name`: exit $($lightRun.Code)" }
    }
  }
  if ($failed.Count) {
    $failed | ForEach-Object { "FAIL $_" }
    throw 'FRAME LIGHT: failed'
  }
  $(if ($Step -eq 'build') { 'FRAME LIGHT: ALL BUILT' } else { 'FRAME LIGHT: ALL PASSED' })
  return
}

$exe = Join-Path $OutDir 'before_tonemap.exe'
if ((Build-Test $repairRoot $exe) -ne 0) { throw 'tests.cpp did not build' }

# The mutants: the text of anti_aliasing.hpp (or of `File` beside it) replaced (exactly once), its replacement, the bars meant to kill it.
$mutantList = @(
  @{ Name = 'M1'; Kills = 'B1'; Old = '          context->PSSetShaderResources(replaced.scene_slot, 1, runtime.reader_view.GetAddressOf());'; New = '          ;' },
  @{ Name = 'M2'; Kills = 'B1'; Old = '    view_share::internal::Bind(native, {1.f, 1.f, 1.f, 1.f},'; New = '    view_share::internal::Bind(native, {0.5f, 0.5f, 0.5f, 0.5f},' },
  @{ Name = 'M3'; Kills = 'B1d'; Old = '  if (!runtime.scene_replaced || runtime.scene.Get() != scene.Get()) return false;'; New = '  if (!runtime.scene_replaced) return false;' },
  @{ Name = 'M4'; Kills = 'B1d'; Old = '    if (!MainViewTexture(target.Get(), &desc) || !(IsRgba16(desc.Format) || desc.Format == scene_readers.tone_mapper_format)) return false;'; New = '    ;' },
  @{ Name = 'M5'; Kills = 'B4'; Old = '  if (runtime.scene_replaced || !runtime.scene_scaled) return;'; New = '  return;' },
  @{ Name = 'M6'; Kills = 'B4'; Old = '  const TaaConstants taa = {.jitter = {runtime.jitter[0], -runtime.jitter[1]}};'; New = '  const TaaConstants taa = {.jitter = {-runtime.jitter[0], runtime.jitter[1]}};' },
  @{ Name = 'M7'; Kills = 'B5 B1'; Old = '  if (runtime.scene_scaled) RestoreGameViewportsAndScissors(native);'; New = '  ;' },
  @{ Name = 'M8'; Kills = 'B8'; Old = '  return runtime.points[0].frame == runtime.frame ? runtime.points[1] : runtime.points[0];'; New = '  return runtime.points[1];' },
  @{ Name = 'M9'; Kills = 'B9'; Old = '      wanted = {(*sizes)[*settings.dlss_mode].width, (*sizes)[*settings.dlss_mode].height};'; New = '      ;' },
  @{ Name = 'M10'; Kills = 'B11'; Old = '    if (choice != 0 && runtime.display_width != 0 && (upscaled || runtime.render_width < runtime.display_width)) {'
     New = '    if (choice != 0 && runtime.display_width != 0 && runtime.render_width < runtime.display_width) {' },
  @{ Name = 'M11'; Kills = 'B12'; Old = '!continued || input_changed,'; New = '!continued,' },
  # R-2322a N5: the frame's gamma left out of what starts the history again; the setting's in place of the one that is read.
  @{ Name = 'G1'; Kills = 'B12d'; Old = "      .frame_gamma = (scene_linear ? 0.f : frame_gamma),`n"; New = '' },
  @{ Name = 'G2'; Kills = 'B12d'; Old = '      .frame_gamma = (scene_linear ? 0.f : frame_gamma),'; New = '      .frame_gamma = runtime.settings.frame_gamma,' },
  # R-972: the engine's word left out of the frame's flag; the frame's number a frame behind.
  @{ Name = 'M48'; Kills = 'B12c'; Old = '  camera_cut::frame_cut.store(cut, std::memory_order_relaxed);'; New = '  camera_cut::frame_cut.store(measure.cut, std::memory_order_relaxed);' },
  @{ Name = 'M49'; Kills = 'B12c'; Old = 'camera_cut::frame_number.store(static_cast<uint32_t>(runtime.frame),'; New = 'camera_cut::frame_number.store(static_cast<uint32_t>(runtime.frame - 1),' },
  @{ Name = 'M12'; Kills = 'B15 B8'; Old = '  if (seen && runtime.scene_waits) {'; New = '  if (false) {' },
  # R-2647: both features' sizes asked for; one count of the answers without sizes for both.
  @{ Name = 'M29'; Kills = 'B15c'; Old = 'dlaa_bridge::AskRenderSizes(native, 1u << NgxSizesFeature(runtime.settings));'; New = 'dlaa_bridge::AskRenderSizes(native, 3u);' },
  @{ Name = 'M30'; Kills = 'B15d'; Old = '++runtime.size_asks[NgxSizesFeature(runtime.settings)] == NGX_SIZE_ASKS)'
     New = '(++runtime.size_asks[0], ++runtime.size_asks[1]) == NGX_SIZE_ASKS)' },
  # What the menus tell: with Ray Reconstruction on, not DLSS (switching back then starts its runtime in the battle); object motion once the helper runs, before a set.
  @{ Name = 'M31'; Kills = 'B15e'; Old = 'features = dlaa_bridge::WARM_DLSS |'; New = 'features = (settings.ray_reconstruction ? 0u : dlaa_bridge::WARM_DLSS) |' },
  @{ Name = 'M32'; Kills = 'B15f'; Old = '(Upscales(settings.method) && dlaa_bridge::bridge.width != 0));'; New = '(Upscales(settings.method) && dlaa_bridge::bridge.started));' },
  @{ Name = 'M13'; Kills = 'B14'; Old = '      if (view != 0 && view != 3) internal::DrawDebugView(native, target.Get());'; New = '      ;' },
  # The scene path through BT.2020 (prepare's matrix, finish's inverse: the round trip alone hides it).
  @{ Name = 'M14'; Kills = 'B6'; Old = '(scene_linear ? DLAA_FEED_SCENE_LIGHT : (input.square_root ? 1.f : 0.f))'; New = '(scene_linear ? 0.f : (input.square_root ? 1.f : 0.f))' },
  @{ Name = 'M15'; Kills = 'B2'; Old = '    if (runtime.objects.late_scene_draws && !reader.tone_mapper) return false;'; New = '    ;' },
  # Every ask counted, and never again from 0.
  @{ Name = 'M16'; Kills = 'B4b'; Old = '      if (!dlaa_bridge::Opening() && !dlaa_bridge::NgxRenderSizes(NgxSizesFeature(runtime.settings), display)'; New = '      if (!dlaa_bridge::NgxRenderSizes(NgxSizesFeature(runtime.settings), display)' },
  @{ Name = 'M17'; Kills = 'B4b'; Old = 'std::exchange(runtime.sizes_asked_of, asked_of) != asked_of) {'; New = 'false) {' },
  # The inputs at the render size (R-2535).
  @{ Name = 'S10'; Arguments = 'SIZES'; Kills = 'S1'; Old = "    runtime.input_size = {wanted[0], wanted[1]};`n"; New = "    runtime.input_size = {display_size[0], display_size[1]};`n" },
  @{ Name = 'S11'; Arguments = 'SIZES'; Kills = 'S1'; File = 'dlaa_bridge.hpp'; Old = "&shared.rt_fog, (input_width + 3) / 4, (input_height + 3) / 4)"; New = "&shared.rt_fog, (width + 3) / 4, (height + 3) / 4)" },
  @{ Name = 'S12'; Arguments = 'SIZES'; Kills = 'S1'; File = 'dlaa_bridge.hpp'; Old = "bridge.rt_light_tile_row = (ray_tracing ? input_height : 0u);"; New = "bridge.rt_light_tile_row = (ray_tracing ? height : 0u);" },
  @{ Name = 'S13'; Arguments = 'SIZES'; Kills = 'S1'; File = 'dlaa_bridge.hpp'; Old = "return make(format, texture, shared_handle, width, height, nullptr, 1, D3D11_BIND_RENDER_TARGET)"; New = "return make(format, texture, shared_handle, 0, 0, nullptr, 1, D3D11_BIND_RENDER_TARGET)" },
  @{ Name = 'S14'; Arguments = 'SIZES'; Kills = 'S2'; Old = "  } else if (set_stands && !ready) {`n    runtime.input_size"; New = "  } else if (false) {`n    runtime.input_size" },
  @{ Name = 'S15'; Arguments = 'SIZES'; Kills = 'S4'; File = 'dlaa_bridge.hpp'; Old = "bridge.fg_hudless_rtv, bridge.reconstructing, bridge.reconstruction_answered);"; New = "bridge.fg_hudless_rtv);" },
  @{ Name = 'S16'; Arguments = 'SIZES'; Kills = 'S5'; File = 'dlaa_bridge.hpp'; Old = "    let_go(&ID3D11DeviceContext::PSGetShaderResources, &ID3D11DeviceContext::PSSetShaderResources);`n"; New = "" },
  @{ Name = 'S17'; Arguments = 'SIZES'; Kills = 'S6'; Old = "`n                    && runtime.held_frames < internal::NGX_SIZE_ASKS;"; New = ";" },
  @{ Name = 'S18'; Arguments = 'SIZES'; Kills = 'S7'; Old = "      if (scene_linear) return;`n    }`n    const bool joined"; New = "    }`n    const bool joined" },
  @{ Name = 'S19'; Arguments = 'SIZES'; Kills = 'S7'; Old = "      if (scene_linear) return;`n    }`n    const bool joined"; New = "      return;`n    }`n    const bool joined" },
  @{ Name = 'S20'; Arguments = 'SIZES'; Kills = 'S8'; File = 'dlaa_bridge.hpp'; Old = ".input_size = {input_width, input_height},"; New = ".input_size = {}," },
  @{ Name = 'S24'; Arguments = 'SIZES'; Kills = 'S8'; File = 'dlaa_bridge.hpp'; Old = "      bridge.status = std::format(`"DLAA: not enough video memory"; New = "      const std::string unsaid = std::format(`"DLAA: not enough video memory" },
  @{ Name = 'S21'; Arguments = 'SIZES'; Kills = 'S3'; File = 'dlaa_bridge.hpp'; Old = "      context->ClearUnorderedAccessViewUint(texture->uav.Get(), ZERO.data());`n"; New = "      context->ClearUnorderedAccessViewUint(texture->uav.Get(), std::array<UINT, 4>{1, 1, 1, 1}.data());`n" },
  @{ Name = 'S22'; Arguments = 'SIZES'; Kills = 'S3'; File = 'dlaa_bridge.hpp'; Old = "    bridge.reset_next[PRESENT_FRAME] = true;`n  }`n  bridge.width = width;"; New = "  }`n  bridge.width = width;" },
  @{ Name = 'S23'; Arguments = 'SIZES'; Kills = 'S3'; File = 'dlaa_bridge.hpp'; Old = "    bridge.reset_next[PRESENT_FRAME] = true;`n  }`n  bridge.width = width;"; New = "    bridge.reset_next = {true, true, true};`n  }`n  bridge.width = width;" },
  # The inputs' size left out of the set's test; a mode named where none helps; the set that stands not asked for its device and fence.
  @{ Name = 'S25'; Arguments = 'SIZES'; Kills = 'S1'; File = 'dlaa_bridge.hpp'; Old = " && bridge.input_width == input_width`n      && bridge.input_height == input_height && bridge.guides"; New = " && bridge.guides" },
  @{ Name = 'S26'; Arguments = 'SIZES'; Kills = 'S8'; File = 'dlaa_bridge.hpp'; Old = '(follows_mode ? ": pick a lower Upscaling Mode" : "")'; New = '": pick a lower Upscaling Mode"' },
  @{ Name = 'S27'; Arguments = 'SIZES'; Kills = 'S9b'; Old = "`n                        && (!bridge.fence || bridge.fence->GetCompletedValue() != UINT64_MAX);"; New = ";" },
  @{ Name = 'S28'; Arguments = 'SIZES'; Kills = 'S9b'; Old = " && bridge.device == device5`n                        && (!bridge.fence"; New = "`n                        && (!bridge.fence" },
  @{ Name = 'M18'; Kills = 'B8b'; Old = '    if (runtime.points[0].frame != runtime.frame && points_desc.Width == 1 && points_desc.Height == 1) {'; New = '    if (false) {' },
  @{ Name = 'M19'; Kills = 'B16'; Old = '  const bool later = (runtime.applied_frame == runtime.frame && !own_draw && rgba16);'; New = '  const bool later = (runtime.applied_frame == runtime.frame && rgba16);' },
  # DLSS / XeSS Sharpness on the tone mapper's own output (12-21's place), after the HUD-less image, twice; DLSS Input: the frame's
  # gamma taken off t00's light at Linear, the choice not read; the exposure by the asked preset, not the one that runs.
  @{ Name = 'M23'; Kills = 'B19'; Old = "  if (later) {`n    // DLSS's result"; New = "  if (!later) {`n    // DLSS's result" },
  @{ Name = 'M24'; Kills = 'B19'; Old = "  if (later) {`n    // DLSS's result"; New = "  if (later) {`n    frame_generation::KeepOutput(native, target.Get());`n    // DLSS's result" },
  @{ Name = 'M25'; Kills = 'B19'; Old = 'runtime.sharpened_frame != runtime.frame && '; New = '' },
  # XeSS left out; FSR, which brings its own, sharpened twice.
  @{ Name = 'M92'; Kills = 'B19'; Old = 'return method == Method::DLAA || method == Method::XESS;'; New = 'return method == Method::DLAA;' },
  @{ Name = 'M93'; Kills = 'B19'; Old = 'return method == Method::DLAA || method == Method::XESS;'; New = 'return Upscales(method);' },
  @{ Name = 'M26'; Kills = 'B20'; Old = '(method == Method::DLAA && !runtime.settings.tone_mapped_root && !runtime.settings.encoded_frame)'; New = '(false)' },
  @{ Name = 'M27'; Kills = 'B20'; Old = 'method == Method::DLAA, runtime.settings.tone_mapped_root),'; New = 'method == Method::DLAA, true),' },
  @{ Name = 'M28'; Kills = 'B8c'; Old = '&& upscaler_feed::NamedPreset(settings.dlaa_preset, settings.render_scale) == upscaler_feed::PRESET_K));'; New = '&& settings.dlaa_preset == upscaler_feed::PRESET_K));' },
  # The inverse without the jitter the depth was drawn with; last frame's rows from its own eye.
  @{ Name = 'M21'; Kills = 'B18'; Old = '  const auto inverse = Inverse(std::span<const double, 16>(jittered));'; New = '  const auto inverse = Inverse(std::span<const double, 16>(rows));' },
  @{ Name = 'M22'; Kills = 'B18'; Old = "= frame_history::Stored(frame_history::RowsFromEye(previous.view_projection, camera.position)),`n  };"; New = "= frame_history::Stored(frame_history::RowsFromEye(previous.view_projection, previous.position)),`n  };" },
  # The dump without the upscaler's motion.
  @{ Name = 'M54'; Kills = 'B21'; Old = '      pass_dump::Resource(native, "aa.motion", dlaa_bridge::bridge.motion.texture.Get());'; New = '      ;' },
  @{ Name = 'M20'; Kills = 'R1'; Old = "  reflex::internal::OnFrameCall(device);`n  if (!camera_watched.load(std::memory_order_relaxed) || access"; New = '  if (!camera_watched.load(std::memory_order_relaxed) || access' },
  # The interface's draw ends no frame's 3D part; XeSS a third rounded down; no stretch after the tone mapper; an upscaler's copy made
  # with the rest; storage tried every frame; the viewport not put back; a device's end under Off passed over.
  @{ Name = 'M70'; Kills = 'B28'; Old = "  scaling.store(false);`n  main_view.store(false, std::memory_order_relaxed);`n  runtime.scene_end_frame = runtime.frame;"; New = "  return {};`n  runtime.scene_end_frame = runtime.frame;" },
  @{ Name = 'M71'; Kills = 'B23'; Old = 'render_scale * 3.f > 0.999f'; New = 'render_scale * 3.f > 9.f' },
  @{ Name = 'M72'; Kills = 'B24'; Old = 'if (scaled && runtime.upscaled_frame != runtime.frame && (desc.BindFlags'; New = 'if (false && (desc.BindFlags' },
  @{ Name = 'M73'; Kills = 'B25'; Old = "      (Upscales(method)`n       || texture("; New = "      (false`n       || texture(" },
  @{ Name = 'M74'; Kills = 'B26'; Old = 'if (objects.again.Waits(runtime.frame)) return false;'; New = ';' },
  @{ Name = 'M75'; Kills = 'B26'; Old = '  if (scaled) internal::RestoreGameViewportsAndScissors(native);'; New = '  ;' },
  @{ Name = 'M76'; Kills = 'B27'; Old = '    if (own == nullptr) {'; New = '    if (false) {' },
  # A call on the context under view_share's lock again: at a draw, at a present.
  @{ Name = 'M90'; Kills = 'B29'; File = 'view_share.hpp'; Old = '    native->UpdateSubresource(constants.Get(), 0, nullptr, values.data(), 0, 0);'; New = '    const std::unique_lock held(runtime.mutex); native->UpdateSubresource(constants.Get(), 0, nullptr, values.data(), 0, 0);' },
  @{ Name = 'M91'; Kills = 'B29'; File = 'view_share.hpp'; Old = '  lock.unlock();  // as in Bind'; New = '  ;' },
  # The picture before particles: always asked of the helper; the clouds and the sun left out, or drawn twice; made where it is
  # read; once for all frames; any frame's and any scene's; the display's rectangle; the game's target not put back; draws into
  # other targets, or into a part of the view; every preset; after the tone mapper; after a late draw; Ray Reconstruction refused.
  @{ Name = 'M45'; Arguments = 'W'; Kills = 'W1'; Old = '      (runtime.color_before_asked ? (1u << dlaa_bridge::RR_EXTRA_COLOR_BEFORE) : 0u),'; New = '      (1u << dlaa_bridge::RR_EXTRA_COLOR_BEFORE),' },
  @{ Name = 'M46'; Arguments = 'W'; Kills = 'W2'; Old = '      frame_history::DrawAgain(native, drawn.arguments);'; New = '      ;' },
  @{ Name = 'M47'; Arguments = 'W'; Kills = 'W2'; Old = '      frame_history::DrawAgain(native, drawn.arguments);'; New = '      frame_history::DrawAgain(native, drawn.arguments);frame_history::DrawAgain(native, drawn.arguments);' },
  @{ Name = 'M33'; Arguments = 'W'; Kills = 'W3 W6'; Old = "    if (color_before) {`n      if ("; New = "    if (color_before) {`n      bind(objects.dlaa_prepare.Get(), {frame_view}, {dlaa_bridge::bridge.rr_extra_textures[dlaa_bridge::RR_EXTRA_COLOR_BEFORE].uav.Get()});`n      native->Dispatch((input_width + 7) / 8, (input_height + 7) / 8, 1);`n      bind(nullptr, {}, {});`n      if (" },
  @{ Name = 'M34'; Arguments = 'W'; Kills = 'W4'; Old = '        native->Dispatch((runtime.render_width + 7) / 8, (runtime.render_height + 7) / 8, 1);'; New = '        static bool drawn_once = false; if (!std::exchange(drawn_once, true)) native->Dispatch((runtime.render_width + 7) / 8, (runtime.render_height + 7) / 8, 1);' },
  @{ Name = 'M35'; Arguments = 'W'; Kills = 'W5'; Old = "&& before.frame == runtime.frame`n                              && before.source.Get() == target`n                              && before.texture == dlaa_bridge::bridge.rr_extra_textures[dlaa_bridge::RR_EXTRA_COLOR_BEFORE].texture;"; New = "&& before.texture;`n" },
  @{ Name = 'M36'; Arguments = 'W'; Kills = 'W7'; Old = '        native->Dispatch((runtime.render_width + 7) / 8, (runtime.render_height + 7) / 8, 1);'; New = '        settings.metrics = Metrics(desc.Width, desc.Height); UploadSettings(native, settings); native->Dispatch((desc.Width + 7) / 8, (desc.Height + 7) / 8, 1);' },
  @{ Name = 'M37'; Arguments = 'W'; Kills = 'W8'; Old = "      native->OMSetRenderTargets(1, target.GetAddressOf(), depth.Get());`n    }};"; New = "    }};`n" },
  @{ Name = 'M38'; Arguments = 'W'; Kills = 'W9'; Old = '      if (BoundLitScene(native, &target, &depth) != copy.source) return;'; New = '      BoundLitScene(native, &target, &depth);' },
  @{ Name = 'M39'; Arguments = 'W'; Kills = 'W9'; Old = "  if (!alone || count == 0 || viewport.TopLeftX != 0.f || viewport.TopLeftY != 0.f`n      || viewport.Width != static_cast<float>(runtime.render_width) || viewport.Height != static_cast<float>(runtime.render_height)) {"; New = "  if (!alone) {`n" },
  @{ Name = 'M40'; Arguments = 'W'; Kills = 'W10'; Old = "`n                               && std::ranges::find(COLOR_BEFORE_PRESETS, settings.ray_reconstruction_preset) != COLOR_BEFORE_PRESETS.end();"; New = ";`n" },
  @{ Name = 'M41'; Arguments = 'W'; Kills = 'W10'; Old = " && settings.ray_reconstruction && before_tone_map`n                               && !runtime.objects.late_scene_draws`n"; New = " && settings.ray_reconstruction`n                               && !runtime.objects.late_scene_draws`n" },
  @{ Name = 'M42'; Arguments = 'W'; Kills = 'W11'; Old = " && settings.ray_reconstruction && before_tone_map`n                               && !runtime.objects.late_scene_draws`n"; New = " && settings.ray_reconstruction && before_tone_map`n                               `n" },
  @{ Name = 'M43'; Arguments = 'W'; Kills = 'W12'; Old = '(runtime.color_before_asked && !dlaa_bridge::bridge.rr_refused)'; New = 'runtime.color_before_asked' },
  @{ Name = 'M44'; Arguments = 'W'; Kills = 'W12'; Old = " && settings.ray_reconstruction && before_tone_map`n                               && !runtime.objects.late_scene_draws`n"; New = " && settings.ray_reconstruction && before_tone_map`n                               && !runtime.objects.late_scene_draws && !dlaa_bridge::bridge.rr_refused`n" }
  # FSR's masks: the cover kept from the frame before; none out of the particles' layer; the game's blend not put back.
  @{ Name = 'M50'; Arguments = 'F'; Kills = 'F2'; Old = '  if (cover.rtv && cover.frame != runtime.frame) {'; New = '  if (cover.rtv && cover.frame == UINT64_MAX) {' },
  @{ Name = 'M51'; Arguments = 'F'; Kills = 'F3'; Old = '  return internal::FrameCover(native);'; New = '  return nullptr;' },
  @{ Name = 'M52'; Arguments = 'F'; Kills = 'W8'; Old = '    context->OMSetBlendState(put_back.blend.Get(), put_back.blend_factor.data(), put_back.sample_mask);'; New = '    ;' },
  # The other games' needs (S1-S8). Wiring: the tone mapper's format in RGBA16's place, or not asked at its draw; the texture not
  # compared behind the tone mapper; its share 1; a compute reader's view not put back; b1 whatever the table says; the Debug View
  # over the narrow target; the luma pass at the camera's share over the result. Formula: SceneReaderShare turned round.
  @{ Name = 'M60'; Arguments = 'S'; Kills = 'S1'; Old = '  if (!rgba16 && !(before_tone_map && desc.Format == internal::scene_readers.tone_mapper_format)) {'; New = '  if (before_tone_map ? (desc.Format != internal::scene_readers.tone_mapper_format) : !rgba16) {' },
  @{ Name = 'M61'; Arguments = 'S'; Kills = 'S1'; Old = '  if (!rgba16 && !(before_tone_map && desc.Format == internal::scene_readers.tone_mapper_format)) {'; New = '  if (!rgba16) {' },
  @{ Name = 'M62'; Arguments = 'S'; Kills = 'S2'; Old = '  if (!runtime.scene_replaced || runtime.scene.Get() != scene.Get()) return false;'; New = '  if (!runtime.scene_replaced || (!reader.behind_tone_mapper && runtime.scene.Get() != scene.Get())) return false;' },
  @{ Name = 'M63'; Arguments = 'S'; Kills = 'S3'; Old = '  if (runtime.scene_scaled && reader.behind_tone_mapper) {'; New = '  if (false) {' },
  @{ Name = 'M64'; Arguments = 'S'; Kills = 'S4'; Old = '          context->CSSetShaderResources(replaced.scene_slot, 1, runtime.reader_view.GetAddressOf());'; New = '          ;' },
  @{ Name = 'M65'; Arguments = 'S'; Kills = 'S5b'; Old = '    native->PSGetConstantBuffers(reader.constant_points_slot, 1, constants.GetAddressOf());'; New = '    native->PSGetConstantBuffers(1, 1, constants.GetAddressOf());' },
  @{ Name = 'M66'; Arguments = 'S'; Kills = 'S6'; Old = '    if (rgba16 && runtime.upscaled_frame == runtime.frame && runtime.debug_view_frame != runtime.frame) {'; New = '    if (runtime.upscaled_frame == runtime.frame && runtime.debug_view_frame != runtime.frame) {' },
  @{ Name = 'M67'; Arguments = 'S'; Kills = 'S7'; File = 'render_scale.hlsli'; Old = '  return all(g_render_scale == 1.f) ? float2(1.f, 1.f) : camera_share;'; New = '  return camera_share;' },
  @{ Name = 'M68'; Arguments = 'S'; Kills = 'S7b'; File = 'render_scale.hlsli'; Old = '  return all(g_render_scale == 1.f) ? float2(1.f, 1.f) : camera_share;'; New = '  return all(g_render_scale == 1.f) ? camera_share : float2(1.f, 1.f);' },
  @{ Name = 'M69'; Arguments = 'S'; Kills = 'S2'; Old = '    if (reader.behind_tone_mapper) return false;'; New = '    ;' },
  # Wiring: the tone mapper's scale not handed over.
  @{ Name = 'M53'; Arguments = 'F'; Kills = 'F1'; Old = '            (difference ? exposure.srv.Get() : nullptr)},'; New = '            nullptr},' },
  # Ray Reconstruction's limit (R-2992): on DLSS too; on a refused one's stand-in; the grey asked for by the torches alone; the
  # picture before what is see-through uncut.
  @{ Name = 'M55'; Arguments = 'L'; Kills = 'B22'; Old = '      .reconstruction = {((reconstruct && !dlaa_bridge::bridge.rr_refused)'; New = '      .reconstruction = {((true)' },
  @{ Name = 'M56'; Arguments = 'L'; Kills = 'B22'; Old = '      .reconstruction = {((reconstruct && !dlaa_bridge::bridge.rr_refused)'; New = '      .reconstruction = {((reconstruct)' },
  @{ Name = 'M57'; Arguments = 'L'; Kills = 'B22'; Old = '&& (settings.middle_grey || (settings.ray_reconstruction && !dlaa_bridge::bridge.rr_refused));'; New = '&& settings.middle_grey;' },
  @{ Name = 'M58'; Arguments = 'W'; Kills = 'W14'; Old = '      if (settings.reconstruction[0] != 0.f) {'; New = '      if (false) {' },
  # The picture before in the shared texture (R-2783). Wiring: its limit at the fog already, under the clouds and the sun; the settings
  # not written there (last frame's: its limit); a frame evaluated with a set that the fog did not draw into; the narrow format without a wait. Formula: the
  # narrow format for the RGBA16F scene too; for the colour alone.
  @{ Name = 'M80'; Arguments = 'W'; Kills = 'W14'; Old = '      settings.reconstruction = {};  // its limit comes last, with the frame''s own grey (Apply)'; New = '      ;' },
  @{ Name = 'M81'; Arguments = 'W'; Kills = 'W14'; Old = "      UploadSettings(native, settings);`n      dlaa_bridge::BeforeSharedWrites(native);"; New = "      dlaa_bridge::BeforeSharedWrites(native);" },
  @{ Name = 'M82'; Arguments = 'W'; Kills = 'W16 W15'; Old = "      if (scene_linear) return;`n    }`n    const bool joined"; New = "    }`n    const bool joined" },
  @{ Name = 'M83'; Arguments = 'W'; Kills = 'W15'; Old = '.color_format = (runtime.narrow_scene_frames == UPLOAD_FRAMES ? '; New = '.color_format = (runtime.narrow_scene_frames != 0 ? ' },
  @{ Name = 'M84'; Arguments = 'W'; Kills = 'W2'; Old = '.color_format = (runtime.narrow_scene_frames == UPLOAD_FRAMES ? '; New = '.color_format = (true ? ' },
  @{ Name = 'M85'; Arguments = 'W'; Kills = 'W2'; File = 'dlaa_bridge.hpp'; Old = '{DXGI_FORMAT_R16G16B16A16_FLOAT, options.color_format, DXGI_FORMAT_R16_FLOAT}'; New = '{DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16_FLOAT}' },
  # No wait for Light Bounce's twin; none for the torches'; the wait where no twin comes; an older set's picture kept after the present.
  @{ Name = 'M86'; Arguments = 'W'; Kills = 'W15'; Old = 'settings.torch_di || light_bounce::internal::twin_coming.load(std::memory_order_relaxed)'; New = 'settings.torch_di' },
  @{ Name = 'M87'; Arguments = 'W'; Kills = 'W15'; Old = 'settings.torch_di || light_bounce::internal::twin_coming.load(std::memory_order_relaxed)'; New = 'light_bounce::internal::twin_coming.load(std::memory_order_relaxed)' },
  @{ Name = 'M88'; Arguments = 'W'; Kills = 'W15'; Old = 'settings.torch_di || light_bounce::internal::twin_coming.load(std::memory_order_relaxed)'; New = 'true' },
  @{ Name = 'M89'; Arguments = 'W'; Kills = 'W16'; Old = '    runtime.objects.color_before = {};  // an older set''s shared picture: not kept until the next fog'; New = '    ;' }
)
# The shaders' own faults (tests.cpp FAULTS): FSR's masks, the reactive one at factor 1, the pictures not cut at white; Ray
# Reconstruction's limit by the luminance, and without the clamp that an infinite channel needs.
$shaderFaults = @(
  @{ Name = 'factor'; Part = 'F'; Kills = 'F1' },
  @{ Name = 'white'; Part = 'F'; Kills = 'F1' },
  @{ Name = 'luminance'; Part = 'L'; Kills = 'B22' },
  @{ Name = 'infinite'; Part = 'L'; Kills = 'B22' }
)
if ($Only) { $Only = Get-PartNames $Only @(@($mutantList.Name) + @($shaderFaults.Name) + 'ring' + 'points' + 'drawn') }

$lockModule = Join-Path $tools 'lab\GpuLock.psm1'
if ($NoLock) {
  'The GPU runs under the caller''s lock (-NoLock).'
} else {
  Import-Module $lockModule -Force
}
$failed = @()
foreach ($arguments in @(), @('S', $repairRoot), @('R', $repairRoot)) {
  if ($Step -eq 'build') { continue }
  $run = Invoke-Test $exe $arguments
  if ($run.Code -ne 0 -or -not ($run.Lines -contains 'BEFORE TONE MAPPING: ALL PASSED')) { $failed += "this tree's run $arguments`: exit $($run.Code)" }
}

if ($Mutants) {
  foreach ($fault in $shaderFaults) {
    if ($Step -eq 'build' -or ($Only -and $Only -notcontains $fault.Name)) { continue }
    $faultRun = Invoke-Test $exe @($fault.Part, $fault.Name, (Join-Path $repairRoot 'src\games\twattila'))
    if (@($faultRun.Lines | Where-Object { $_ -match "^FAIL $($fault.Kills) line" }).Count -eq 0) { $failed += "$($fault.Name): NOT KILLED (by $($fault.Kills))" } else { "$($fault.Name): killed by $($fault.Kills)" }
  }
  # Rome II's: the selection ring missing among its late draws (R4); the exposure from Attila's half of the points (R3); the tone
  # mapper's draw hooked as hdr_to_screen's (R4b).
  foreach ($fault in @{ Name = 'ring'; Kills = 'R4' }, @{ Name = 'points'; Kills = 'R3' }, @{ Name = 'drawn'; Kills = 'R4b' }) {
    if ($Step -eq 'build' -or ($Only -and $Only -notcontains $fault.Name)) { continue }
    $faultRun = Invoke-Test $exe @('R', $repairRoot, $fault.Name)
    if (@($faultRun.Lines | Where-Object { $_ -match "^FAIL $($fault.Kills) line" }).Count -eq 0) { $failed += "$($fault.Name): NOT KILLED (by $($fault.Kills))" } else { "$($fault.Name): killed by $($fault.Kills)" }
  }
  foreach ($mutant in $mutantList) {
    if ($Only -and $Only -notcontains $mutant.Name) { continue }
    $mirror = New-FaultyMirror $mutant
    if (-not $mirror) { $failed += "$($mutant.Name): its text is not there exactly once"; continue }
    $mutantExe = Join-Path $OutDir "before_tonemap_$($mutant.Name).exe"
    if ((Build-Test $mirror $mutantExe) -ne 0) { $failed += "$($mutant.Name): BUILD FAILED"; continue }
    if ($Step -eq 'build') { continue }
    $mutantRun = Invoke-Test $mutantExe @($(if ($mutant.Arguments -eq 'S') { 'S', $mirror } else { $mutant.Arguments }) | Where-Object { $_ })
    $kills = @($mutant.Kills -split ' ')
    $killed = @($mutantRun.Lines | Where-Object { $_ -match '^FAIL (\S+) line' -and $kills -contains $Matches[1] }).Count
    Remove-Item -LiteralPath $mutantExe -Force
    if ($mutantRun.Code -eq 0 -or $killed -eq 0) { $failed += "$($mutant.Name): NOT KILLED (by $($mutant.Kills))" } else { "$($mutant.Name): killed by $($mutant.Kills)" }
  }
}
if ($failed.Count) {
  $failed | ForEach-Object { "FAIL $_" }
  throw 'BEFORE TONE MAPPING: failed'
}
$(if ($Step -eq 'build') { 'BEFORE TONE MAPPING: ALL BUILT' } else { 'BEFORE TONE MAPPING: ALL PASSED' })
exit 0  # the last planted fault ended its program with an error, as it must
