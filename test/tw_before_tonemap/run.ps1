# The upscaler before the tone mapper (tests.cpp: design d4_upscale's bars B1-B17 and the review pair's, R1; B18-B21; W1-W13: the picture before particles, R-203; F1-F6: FSR's masks, R-2671).
# Static bars here: the addon registers the scene's readers after the particles' layer (B1c), its table is tests.cpp's.
# -Mutants: each mutant applied to a mirror of this tree's src folders in the test folder (the worktree is never
# written), built and run: it must fail with a FAIL line naming one of its Kills bars, else NOT KILLED; one that does
# not build is BUILD FAILED; either fails the run. -Only M1,M2,...: those alone.
# Needs a twattila build's include folder (-Include, by default build\twattila.include). The programs in -OutDir (by
# default the maintainer's excluded folder tools\tw\testbin\tw_before_tonemap\<worktree>). On the GPU at 3840 x 2160, each run
# under its own shared ticket of tools\tw's GPU lock (2 GB VRAM, 2 GB RAM); -NoLock: the caller holds it.
# Each build goes through tools\tw's build queue (lab\build_lock.py) and holds no ticket.
# -Step build: every program of the other switches, nothing run (under one hold of the build queue: build_lock.py run -- this);
# -Step run: those programs.
param([string]$Include = '', [string]$OutDir = '', [string]$Lock = '', [switch]$NoLock, [switch]$Mutants, [string[]]$Only = @(),
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_before_tonemap') (Split-Path -Leaf $repairRoot) }
$external = Join-Path $repairRoot 'external'
if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "missing $Include\embed\shaders.h" }

# B1c: the last of the callbacks on the luma pass, so the particles' layer is in the scene first.
$addon = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\addon.cpp'))
$layer = $addon.IndexOf('twattila::particle_layer::Install(')
$readers = $addon.IndexOf('twattila::anti_aliasing::InstallSceneReaders(')
if ($layer -lt 0 -or $readers -lt $layer) { throw 'B1c static bar: InstallSceneReaders does not come after particle_layer::Install' }
$tableForms = @('{.shader_hash = 0x781681E4, .scene_slot = 0},', '{.shader_hash = 0x8BF6B657, .scene_slot = 1, .tone_mapper = true, .points_slot = 0},',
                '{.shader_hash = 0x95398068, .scene_slot = 0, .tone_mapper = true, .constant_points = true},',
                '{.shader_hash = 0x6E20B0EF, .scene_slot = 0, .tone_mapper = true, .constant_points = true},',
                'SCENE_POINTS_SHADERS = WithTwins<0>(std::array<uint32_t, 1>{0x00016F65});',
                'SCENE_LATE_DRAWS = WithTwins<0>(std::array<uint32_t, 12>{', '0x0124E91B, ', '.late_draws = SCENE_LATE_DRAWS}')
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
function Build-Test([string]$Root, [string]$Exe) {
  if ($Step -eq 'run') { return [int](-not (Test-Path -LiteralPath $Exe)) }
  if (Test-Path -LiteralPath $Exe) { Remove-Item -LiteralPath $Exe -Force }
  & python -I -B $buildLock run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 -Wno-deprecated-declarations /I $Root /I $repairRoot /I $Include /I "$external\reshade" `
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

$exe = Join-Path $OutDir 'before_tonemap.exe'
if ((Build-Test $repairRoot $exe) -ne 0) { throw 'tests.cpp did not build' }

# The mutants: the text of anti_aliasing.hpp replaced (exactly once), its replacement, the bars meant to kill it.
$mutantList = @(
  @{ Name = 'M1'; Kills = 'B1'; Old = '          context->PSSetShaderResources(replaced.scene_slot, 1, runtime.reader_view.GetAddressOf());'; New = '          ;' },
  @{ Name = 'M2'; Kills = 'B1'; Old = '    view_share::internal::Bind(native, {1.f, 1.f, 1.f, 1.f},'; New = '    view_share::internal::Bind(native, {0.5f, 0.5f, 0.5f, 0.5f},' },
  @{ Name = 'M3'; Kills = 'B1d'; Old = '  if (!runtime.scene_replaced || runtime.scene.Get() != scene.Get()) return false;'; New = '  if (!runtime.scene_replaced) return false;' },
  @{ Name = 'M4'; Kills = 'B1d'; Old = '    if (!MainViewTexture(target.Get(), &desc) || !IsRgba16(desc.Format)) return false;'; New = '    ;' },
  @{ Name = 'M5'; Kills = 'B4'; Old = '  if (runtime.scene_replaced || !runtime.scene_scaled) return;'; New = '  return;' },
  @{ Name = 'M6'; Kills = 'B4'; Old = '  const TaaConstants taa = {.jitter = {runtime.jitter[0], -runtime.jitter[1]}};'; New = '  const TaaConstants taa = {.jitter = {-runtime.jitter[0], runtime.jitter[1]}};' },
  @{ Name = 'M7'; Kills = 'B5 B1'; Old = '  if (runtime.scene_scaled) RestoreGameViewportsAndScissors(native);'; New = '  ;' },
  @{ Name = 'M8'; Kills = 'B8'; Old = '  return runtime.points[0].frame == runtime.frame ? runtime.points[1] : runtime.points[0];'; New = '  return runtime.points[1];' },
  @{ Name = 'M9'; Kills = 'B9'; Old = '      wanted = {(*sizes)[*settings.dlss_mode].width, (*sizes)[*settings.dlss_mode].height};'; New = '      ;' },
  @{ Name = 'M10'; Kills = 'B11'; Old = '    if (choice != 0 && runtime.display_width != 0 && (upscaled || runtime.render_width < runtime.display_width)) {'
     New = '    if (choice != 0 && runtime.display_width != 0 && runtime.render_width < runtime.display_width) {' },
  @{ Name = 'M11'; Kills = 'B12'; Old = '!continued || input_changed,'; New = '!continued,' },
  # R-972: the engine's word left out of the frame's flag; the frame's number a frame behind.
  @{ Name = 'M48'; Kills = 'B12c'; Old = '  camera_cut::frame_cut.store(cut, std::memory_order_relaxed);'; New = '  camera_cut::frame_cut.store(measure.cut, std::memory_order_relaxed);' },
  @{ Name = 'M49'; Kills = 'B12c'; Old = 'camera_cut::frame_number.store(static_cast<uint32_t>(runtime.frame),'; New = 'camera_cut::frame_number.store(static_cast<uint32_t>(runtime.frame - 1),' },
  @{ Name = 'M12'; Kills = 'B15 B8'; Old = '  if (seen && runtime.scene_waits) {'; New = '  if (false) {' },
  # R-2647: both features' sizes asked for; one count of the answers without sizes for both.
  @{ Name = 'M29'; Kills = 'B15c'; Old = 'dlaa_bridge::AskRenderSizes(native, 1u << NgxSizesFeature(runtime.settings));'; New = 'dlaa_bridge::AskRenderSizes(native, 3u);' },
  @{ Name = 'M30'; Kills = 'B15d'; Old = '++runtime.size_asks[NgxSizesFeature(runtime.settings)] == NGX_SIZE_ASKS)'
     New = '(++runtime.size_asks[0], ++runtime.size_asks[1]) == NGX_SIZE_ASKS)' },
  # What the menus tell: DLSS and Ray Reconstruction swapped; object motion once the helper runs, before a set.
  @{ Name = 'M31'; Kills = 'B15e'; Old = '(settings.ray_reconstruction ? 0u : dlaa_bridge::WARM_DLSS)'; New = '(settings.ray_reconstruction ? dlaa_bridge::WARM_DLSS : 0u)' },
  @{ Name = 'M32'; Kills = 'B15f'; Old = '(Upscales(settings.method) && dlaa_bridge::bridge.width != 0));'; New = '(Upscales(settings.method) && dlaa_bridge::bridge.started));' },
  @{ Name = 'M13'; Kills = 'B14'; Old = '        if (view != 0 && view != 3) internal::DrawDebugView(native, target.Get());'; New = '        ;' },
  # The scene path through BT.2020 (prepare's matrix, finish's inverse: the round trip alone hides it).
  @{ Name = 'M14'; Kills = 'B6'; Old = '(scene_linear ? DLAA_FEED_SCENE_LIGHT : (input.square_root ? 1.f : 0.f))'; New = '(scene_linear ? 0.f : (input.square_root ? 1.f : 0.f))' },
  @{ Name = 'M15'; Kills = 'B2'; Old = '    if (runtime.objects.late_scene_draws && !reader.tone_mapper) return false;'; New = '    ;' },
  # Every ask counted, and never again from 0.
  @{ Name = 'M16'; Kills = 'B4b'; Old = '      if (!dlaa_bridge::Opening() && !dlaa_bridge::NgxRenderSizes(NgxSizesFeature(runtime.settings), display)'; New = '      if (!dlaa_bridge::NgxRenderSizes(NgxSizesFeature(runtime.settings), display)' },
  @{ Name = 'M17'; Kills = 'B4b'; Old = 'std::exchange(runtime.sizes_asked_of, asked_of) != asked_of) {'; New = 'false) {' },
  # The inputs at the render size (R-2535).
  @{ Name = 'S10'; Arguments = 'S'; Kills = 'S1'; Old = "    runtime.input_size = {wanted[0], wanted[1]};`n"; New = "    runtime.input_size = {display_size[0], display_size[1]};`n" },
  @{ Name = 'S11'; Arguments = 'S'; Kills = 'S1'; File = 'dlaa_bridge.hpp'; Old = "&shared.rt_fog, (input_width + 3) / 4, (input_height + 3) / 4)"; New = "&shared.rt_fog, (width + 3) / 4, (height + 3) / 4)" },
  @{ Name = 'S12'; Arguments = 'S'; Kills = 'S1'; File = 'dlaa_bridge.hpp'; Old = "bridge.rt_light_tile_row = (ray_tracing ? input_height : 0u);"; New = "bridge.rt_light_tile_row = (ray_tracing ? height : 0u);" },
  @{ Name = 'S13'; Arguments = 'S'; Kills = 'S1'; File = 'dlaa_bridge.hpp'; Old = "return make(format, texture, shared_handle, width, height, nullptr, 1, D3D11_BIND_RENDER_TARGET)"; New = "return make(format, texture, shared_handle, 0, 0, nullptr, 1, D3D11_BIND_RENDER_TARGET)" },
  @{ Name = 'S14'; Arguments = 'S'; Kills = 'S2 S6'; Old = "  } else if (set_stands && !ready) {`n    runtime.input_size"; New = "  } else if (false) {`n    runtime.input_size" },
  @{ Name = 'S15'; Arguments = 'S'; Kills = 'S4'; File = 'dlaa_bridge.hpp'; Old = "bridge.fg_hudless_rtv, bridge.reconstructing, bridge.reconstruction_answered);"; New = "bridge.fg_hudless_rtv);" },
  @{ Name = 'S16'; Arguments = 'S'; Kills = 'S5'; File = 'dlaa_bridge.hpp'; Old = "    let_go(&ID3D11DeviceContext::PSGetShaderResources, &ID3D11DeviceContext::PSSetShaderResources);`n"; New = "" },
  @{ Name = 'S17'; Arguments = 'S'; Kills = 'S6'; Old = "`n                    && runtime.held_frames < internal::NGX_SIZE_ASKS;"; New = ";" },
  @{ Name = 'S18'; Arguments = 'S'; Kills = 'S7'; Old = "      if (scene_linear) return;`n    }`n    const bool joined"; New = "    }`n    const bool joined" },
  @{ Name = 'S19'; Arguments = 'S'; Kills = 'S7'; Old = "      if (scene_linear) return;`n    }`n    const bool joined"; New = "      return;`n    }`n    const bool joined" },
  @{ Name = 'S20'; Arguments = 'S'; Kills = 'S8'; File = 'dlaa_bridge.hpp'; Old = "std::array{width, height, input_width, input_height} && GetTickCount64()"; New = "std::array{width, height, bridge.texture_failed_size[2], bridge.texture_failed_size[3]} && GetTickCount64()" },
  @{ Name = 'S24'; Arguments = 'S'; Kills = 'S8'; File = 'dlaa_bridge.hpp'; Old = "    bridge.status = std::format(`"{} Not enough video memory"; New = "    const std::string unsaid = std::format(`"{} Not enough video memory" },
  @{ Name = 'S21'; Arguments = 'S'; Kills = 'S3'; File = 'dlaa_bridge.hpp'; Old = "      context->ClearUnorderedAccessViewUint(texture->uav.Get(), ZERO.data());`n"; New = "      context->ClearUnorderedAccessViewUint(texture->uav.Get(), std::array<UINT, 4>{1, 1, 1, 1}.data());`n" },
  @{ Name = 'S22'; Arguments = 'S'; Kills = 'S3'; File = 'dlaa_bridge.hpp'; Old = "    bridge.reset_next[PRESENT_FRAME] = true;`n  }`n  bridge.width = width;"; New = "  }`n  bridge.width = width;" },
  @{ Name = 'S23'; Arguments = 'S'; Kills = 'S3'; File = 'dlaa_bridge.hpp'; Old = "    bridge.reset_next[PRESENT_FRAME] = true;`n  }`n  bridge.width = width;"; New = "    bridge.reset_next = {true, true, true};`n  }`n  bridge.width = width;" },
  # The inputs' size left out of the set's test; a mode named where none helps; the set that stands not asked for its device and fence.
  @{ Name = 'S25'; Arguments = 'S'; Kills = 'S1'; File = 'dlaa_bridge.hpp'; Old = " && bridge.input_width == input_width`n      && bridge.input_height == input_height && bridge.guides"; New = " && bridge.guides" },
  @{ Name = 'S26'; Arguments = 'S'; Kills = 'S8'; File = 'dlaa_bridge.hpp'; Old = '(follows_mode ? ": pick a lower Upscaling Mode" : "")'; New = '": pick a lower Upscaling Mode"' },
  @{ Name = 'S27'; Arguments = 'S'; Kills = 'S9b'; Old = "`n                        && (!bridge.fence || bridge.fence->GetCompletedValue() != UINT64_MAX);"; New = ";" },
  @{ Name = 'S28'; Arguments = 'S'; Kills = 'S9b'; Old = " && bridge.device == device5`n                        && (!bridge.fence"; New = "`n                        && (!bridge.fence" },
  @{ Name = 'M18'; Kills = 'B8b'; Old = '    if (runtime.points[0].frame != runtime.frame && points_desc.Width == 1 && points_desc.Height == 1) {'; New = '    if (false) {' },
  @{ Name = 'M19'; Kills = 'B16'; Old = '  const bool later = (runtime.applied_frame == runtime.frame && !own_draw);'; New = '  const bool later = (runtime.applied_frame == runtime.frame);' },
  # DLSS Sharpness on the tone mapper's own output (12-21's place), after the HUD-less image, twice; DLSS Input: the frame's
  # gamma taken off t00's light at Linear, the choice not read; the exposure by the asked preset, not the one that runs.
  @{ Name = 'M23'; Kills = 'B19'; Old = "  if (later) {`n    // DLSS's result"; New = "  if (!later) {`n    // DLSS's result" },
  @{ Name = 'M24'; Kills = 'B19'; Old = "  if (later) {`n    // DLSS's result"; New = "  if (later) {`n    frame_generation::KeepOutput(native, target.Get());`n    // DLSS's result" },
  @{ Name = 'M25'; Kills = 'B19'; Old = 'runtime.sharpened_frame != runtime.frame && '; New = '' },
  @{ Name = 'M26'; Kills = 'B20'; Old = '(method == Method::DLAA && !runtime.settings.tone_mapped_root)'; New = '(false)' },
  @{ Name = 'M27'; Kills = 'B20'; Old = 'method == Method::DLAA, runtime.settings.tone_mapped_root),'; New = 'method == Method::DLAA, true),' },
  @{ Name = 'M28'; Kills = 'B8c'; Old = '&& upscaler_feed::NamedPreset(settings.dlaa_preset, settings.render_scale) == upscaler_feed::PRESET_K));'; New = '&& settings.dlaa_preset == upscaler_feed::PRESET_K));' },
  # The inverse without the jitter the depth was drawn with; last frame's rows from its own eye.
  @{ Name = 'M21'; Kills = 'B18'; Old = '  const auto inverse = Inverse(std::span<const double, 16>(jittered));'; New = '  const auto inverse = Inverse(std::span<const double, 16>(rows));' },
  @{ Name = 'M22'; Kills = 'B18'; Old = "= frame_history::Stored(frame_history::RowsFromEye(previous.view_projection, camera.position)),`n  };"; New = "= frame_history::Stored(frame_history::RowsFromEye(previous.view_projection, previous.position)),`n  };" },
  # The dump without the upscaler's motion.
  @{ Name = 'M54'; Kills = 'B21'; Old = '      pass_dump::Resource(native, "aa.motion", dlaa_bridge::bridge.motion.texture.Get());'; New = '      ;' },
  @{ Name = 'M20'; Kills = 'R1'; Old = "  reflex::internal::OnFrameCall(device);`n  if (!camera_watched.load(std::memory_order_relaxed) || access"; New = '  if (!camera_watched.load(std::memory_order_relaxed) || access' },
  # The picture before particles: always asked of the helper; the clouds and the sun left out, or drawn twice; copied where it is
  # read; once for all frames; any frame's and any scene's; the display's rectangle; the game's target not put back; draws into
  # other targets, or into a part of the view; every preset; after the tone mapper; after a late draw; Ray Reconstruction refused.
  @{ Name = 'M45'; Arguments = 'W'; Kills = 'W1'; Old = '      (runtime.color_before_asked ? (1u << dlaa_bridge::RR_EXTRA_COLOR_BEFORE) : 0u),'; New = '      (1u << dlaa_bridge::RR_EXTRA_COLOR_BEFORE),' },
  @{ Name = 'M46'; Arguments = 'W'; Kills = 'W2'; Old = '      frame_history::DrawAgain(native, drawn.arguments);'; New = '      ;' },
  @{ Name = 'M47'; Arguments = 'W'; Kills = 'W2'; Old = '      frame_history::DrawAgain(native, drawn.arguments);'; New = '      frame_history::DrawAgain(native, drawn.arguments);frame_history::DrawAgain(native, drawn.arguments);' },
  @{ Name = 'M33'; Arguments = 'W'; Kills = 'W3 W6'; Old = "    if (color_before) {`n      bind("; New = "    if (color_before) {`n      native->CopyResource(before.texture.Get(), target);`n      bind(" },
  @{ Name = 'M34'; Arguments = 'W'; Kills = 'W4'; Old = '    native->CopySubresourceRegion(copy.texture.Get(), 0, 0, 0, 0, scene.Get(), 0, &box);'; New = '    static bool copied = false; if (!std::exchange(copied, true)) native->CopySubresourceRegion(copy.texture.Get(), 0, 0, 0, 0, scene.Get(), 0, &box);' },
  @{ Name = 'M35'; Arguments = 'W'; Kills = 'W5'; Old = "&& before.frame == runtime.frame`n                              && before.source.Get() == target;"; New = "&& before.srv;`n" },
  @{ Name = 'M36'; Arguments = 'W'; Kills = 'W7'; Old = "box = {.right = runtime.render_width, .bottom = runtime.render_height, .back = 1};`n    native->CopySubresourceRegion(copy."; New = "box = {.right = desc.Width, .bottom = desc.Height, .back = 1};`n    native->CopySubresourceRegion(copy." },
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
  # Wiring: the tone mapper's scale not handed over.
  @{ Name = 'M53'; Arguments = 'F'; Kills = 'F1'; Old = '            (difference ? exposure.srv.Get() : nullptr)},'; New = '            nullptr},' }
)
if ($Only) { $Only = Get-PartNames $Only @(@($mutantList.Name) + 'factor' + 'white') }

$lockModule = Join-Path $tools 'lab\GpuLock.psm1'
if ($NoLock) {
  'The GPU runs under the caller''s lock (-NoLock).'
} else {
  Import-Module $lockModule -Force
}
$failed = @()
if ($Step -ne 'build') { $run = Invoke-Test $exe }
if ($Step -ne 'build' -and ($run.Code -ne 0 -or -not ($run.Lines -contains 'BEFORE TONE MAPPING: ALL PASSED'))) { $failed += "this tree's run: exit $($run.Code)" }

if ($Mutants) {
  # FSR's masks: the shader's own faults (tests.cpp: the reactive mask at factor 1; the pictures not cut at white).
  foreach ($fault in 'factor', 'white') {
    if ($Step -eq 'build' -or ($Only -and $Only -notcontains $fault)) { continue }
    $faultRun = Invoke-Test $exe @('F', $fault, (Join-Path $repairRoot 'src\games\twattila'))
    if (@($faultRun.Lines | Where-Object { $_ -match '^FAIL F1 line' }).Count -eq 0) { $failed += "${fault}: NOT KILLED (by F1)" } else { "${fault}: killed by F1" }
  }
  $mirror = Join-Path $OutDir 'mutant_src'
  foreach ($mutant in $mutantList) {
    if ($Only -and $Only -notcontains $mutant.Name) { continue }
    foreach ($folder in 'games\twattila', 'utils', 'shaders', 'mods') {
      & robocopy (Join-Path $repairRoot "src\$folder") (Join-Path $mirror "src\$folder") /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
      if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
    }
    $file = Join-Path $mirror "src\games\twattila\$(if ($mutant.File) { $mutant.File } else { 'anti_aliasing.hpp' })"
    $text = [IO.File]::ReadAllText($file).Replace("`r`n", "`n")
    if (([regex]::Matches($text, [regex]::Escape($mutant.Old))).Count -ne 1) { $failed += "$($mutant.Name): its text is not there exactly once"; continue }
    [IO.File]::WriteAllText($file, $text.Replace($mutant.Old, $mutant.New))
    $mutantExe = Join-Path $OutDir "before_tonemap_$($mutant.Name).exe"
    if ((Build-Test $mirror $mutantExe) -ne 0) { $failed += "$($mutant.Name): BUILD FAILED"; continue }
    if ($Step -eq 'build') { continue }
    $mutantRun = Invoke-Test $mutantExe @($mutant.Arguments | Where-Object { $_ })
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
