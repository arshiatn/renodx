# Late light (src\games\twattila\late_light.hpp, R-2409 A4) on the card: tests.cpp's bars, then its planted faults.
# Needs a twattila build's include folder (the embedded shaders): -Include, by default build\twattila.include; the module's own
# shaders are compiled here from the tree. -Dumps: the game's shader files (0x<hash>.<target>.cso). -DumpsTdd: The Dawnless Days'.
# -Fxc: the shader compiler, by default the build's. -OutDir: where the programs are built and run.
# -Step build / run: one half (the build queue's part, the GPU lock's part). -Which bars / faults: one of the two programs.
# -Which ropes: the ropes' bars and six of their faults alone (by the bars' program).
# -Which waves: a river under Flatter Waves in full shadow alone, bars and faults (both programs; bars, faults and both play their half too).
# -Which time: the bars' program measures the card's time for the late draws and the mix; a number only with -Quiet (the card alone, no other work on the PC).
# faults is built with a changed copy of late_light.hpp (clang's file overlay; no file of this tree is written) whose places play
# a fault while tests.cpp asks for it.
# The run holds a shared ticket of tools\tw's GPU lock (small-job lane); never on the processor.
param([string]$Include = '', [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$DumpsTdd = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs\twattila_tdd\cso'), [string]$Fxc = '',
      [string]$OutDir = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [ValidateSet('both', 'bars', 'faults', 'time', 'ropes', 'waves')][string]$Which = 'both',
      [switch]$Quiet, [int]$LimitS = 480)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$twattila = Join-Path $repairRoot 'src\games\twattila'
$external = Join-Path $repairRoot 'external'
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_late_light') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path (Join-Path $OutDir 'embed') | Out-Null
$programs = @(if ($Which -ne 'faults') { 'bars' }) + @(if ($Which -in 'both', 'faults', 'waves') { 'faults' })

if ($Step -ne 'run') {
  # tests.cpp's thirteen rows of WATER_SHADERS; the seas' two region reads, and none of the others'.
  $addon = [IO.File]::ReadAllText((Join-Path $twattila 'addon.cpp')) -replace "`r`n", "`n"
  foreach ($row in '{.hash = 0x2E9F5935, .lighting_slot = 2, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND}',
                   '{.hash = 0xC9FBACCB, .lighting_slot = 2, .world_input = 3, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND}',
                   '{.hash = 0x2E69BF8E, .lighting_slot = 1, .world_input = 3, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND}',
                   '{.hash = 0x52228234, .lighting_slot = 1, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND}',
                   '{.hash = 0x5CB9A865, .lighting_slot = 1, .world_input = 1, .refraction_slot = 2, .bed_depth_slot = 3, .bend = RIVER_BEND}',
                   '{.hash = 0x197D701E, .lighting_slot = 1, .world_input = 3, .refraction_slot = 6, .caustics = false, .bed_depth_slot = 4, .sea_slot = 3, .bend = SEA_BEND}',
                   '{.hash = 0x2BD86A89, .lighting_slot = 2, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 3, .bend = SEA_BEND}',
                   '{.hash = 0x108F6C71, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = SEA_BEND}',
                   '{.hash = 0x301DB1B5, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2}',
                   '{.hash = 0x6583F5D8, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = SEA_BEND}',
                   '{.hash = 0x33758F15, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2}',
                   '{.hash = 0xBEFDC3F9, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2, .bend = SEA_BEND}',
                   '{.hash = 0x333ECE21, .lighting_slot = 1, .world_input = 2, .refraction_slot = 5, .bed_depth_slot = 3, .sea_slot = 2}') {
    if (-not $addon.Contains($row)) { throw "WATER_SHADERS changed: $row" }
  }
  foreach ($sea in '2BD86A89', '108F6C71', '301DB1B5', '6583F5D8', '33758F15', 'BEFDC3F9', '333ECE21') {
    if (-not $addon.Contains("{.shader_hash = 0x$sea, .slots = 0b11000000}")) { throw "RENDER_SCALE_READS changed: $sea" }
  }
  if ($addon -match 'shader_hash = 0x(2E9F5935|C9FBACCB|2E69BF8E|52228234|5CB9A865)') { throw 'RENDER_SCALE_READS has a water of tests.cpp now' }
  # Late light asks what the draw that runs has taken (T10): Far Water's callback stands before its own, both functions are handed over.
  $last = -1
  foreach ($text in 'twattila::water_builds::OnWaterBuild, {', 'twattila::late_light::Install({', '.waves = twattila::water_builds::DrawnWaves,', '.with_waves = twattila::water_builds::WithWaves,') {
    $at = $addon.IndexOf($text)
    if ($at -le $last) { throw "addon.cpp: not in its place: $text" }
    $last = $at
  }

  # What asks for the torches on what fades and hands their answer over stands in addon.cpp, which no program here holds.
  foreach ($words in '.torched = solid && twattila::rt_scene::internal::LateTorchesNow()', '.torches = (twattila::rt_scene::internal::LateTorchesNow() ? bridge.rt_late_torches.srv.Get() : nullptr)',
                     '.torches_target = bridge.rt_late_torches.uav.Get()') {
    if (-not $addon.Contains($words)) { throw "the late request's torches changed in addon.cpp: $words" }
  }

  if ($Fxc -eq '') { $Fxc = (Select-String -LiteralPath (Join-Path $repairRoot 'build\CMakeCache.txt') -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value }
  # The three committed geometry shaders are the source's.
  foreach ($surface in @('river', @()), @('plane', @('/D', 'LATE_PLANE=1')), @('sea', @('/D', 'LATE_SEA=1'))) {
    $name = "late_surface_$($surface[0])_gs"
    $fresh = Join-Path $OutDir "$name.h"
    & $Fxc (Join-Path $twattila 'late_surface.gs_5_0.hlsl') /T gs_5_0 /E main /O3 /Qstrip_reflect /nologo @($surface[1]) /Vn "__$name" /Fh $fresh | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$name`: fxc failed" }
    if (([IO.File]::ReadAllText($fresh) -replace "`r`n", "`n") -ne ([IO.File]::ReadAllText((Join-Path $twattila "$name.h")) -replace "`r`n", "`n")) { throw "$name.h is not late_surface.gs_5_0.hlsl's: see its head" }
  }
  # The module's pixel shaders beside the build's embedded ones, compiled as CMake's rule does.
  $embedded = "#pragma once`n#include <cstdint>`n#include <span>`n"
  foreach ($name in 'late_surface', 'late_not_drawn', 'late_unpack', 'late_combine') {
    $code = Join-Path $OutDir "$name.cso"
    & $Fxc (Join-Path $twattila "$name.ps_5_0.hlsl") /T ps_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /Gec /nologo /O3 /Qstrip_reflect /E main /Fo $code | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$name`: fxc failed" }
    $embedded += "#define __${name}_EMBED_FILE`ninline constexpr std::uint8_t __${name}_base[] = {$([IO.File]::ReadAllBytes($code) -join ', ')};`n" +
                 "inline constexpr std::span<const std::uint8_t> __${name}{__${name}_base};`n"
  }
  $embedded += "#include `"$(($Include -replace '\\', '/'))/embed/shaders.h`"`n"
  [IO.File]::WriteAllText((Join-Path $OutDir 'embed\shaders.h'), $embedded)

  $module = Join-Path $twattila 'late_light.hpp'
  $changed = Join-Path $OutDir 'late_light_planted.hpp'
  $text = [IO.File]::ReadAllText($module) -replace "`r`n", "`n"
  # R7 can not tell it from the full-screen draw: a solid group's surface is cleared at the present alone, never before a draw (Layer::surface).
  if ($text -match 'ClearRenderTargetView\(own\.surface') { throw 'late_light.hpp clears the surface of what fades right before a draw' }
  # Fault, its place (once in the file), what stands there in the copy.
  $places = @(
    @(1, 'if (!frame.shadows_only) return false;', 'if (!Planted(1) && !frame.shadows_only) return false;'),
    @(2, 'if (!frame.traced) return false;', 'if (!Planted(2) && !frame.traced) return false;'),
    @(3, 'if (!frame.occluded) return false;', 'if (!Planted(3) && !frame.occluded) return false;'),
    @(4, 'if (!group.solid && pixel_shader != CAMPAIGN_LAKE &&',
      'if (!Planted(4) && (!group.solid || Planted(43)) && (Planted(42) || pixel_shader != CAMPAIGN_LAKE) &&'),
    @(5, 'if (!frame_history::MainViewport(native)) return false;', 'if (!Planted(5) && !frame_history::MainViewport(native)) return false;'),
    @(6, 'textures.visibility == nullptr ||', '(!Planted(6) && textures.visibility == nullptr) ||'),
    @(7, 'if (light_desc.SampleDesc.Count != 1) return false;', 'if (!Planted(7) && light_desc.SampleDesc.Count != 1) return false;'),
    @(7, 'if (!objects.depth_view) return false;', 'if (!Planted(7) && !objects.depth_view) return false;'),
    @(8, 'if (!enabled) return false;', 'if (!Planted(8) && !enabled) return false;'),
    @(9, 'if (known == VERTEX_SHADERS.end()) return false;', 'if (!Planted(9) && known == VERTEX_SHADERS.end()) return false;'),
    @(9, 'head = known->head;', 'head = known != VERTEX_SHADERS.end() ? known->head : Head::RIVER;'),
    @(10, 'if (std::ranges::find(group.light_formats, light_desc.Format) == group.light_formats.end()) return false;', 'if (!Planted(10) && std::ranges::find(group.light_formats, light_desc.Format) == group.light_formats.end()) return false;'),
    @(11, 'if (light_desc.Width != depth_desc.Width || light_desc.Height != depth_desc.Height) return false;',
      'if (!Planted(11) && (light_desc.Width != depth_desc.Width || light_desc.Height != depth_desc.Height)) return false;'),
    @(12, 'if (depth_state_desc.DepthEnable == FALSE ||', 'if (!Planted(12) && depth_state_desc.DepthEnable == FALSE ||'),
    @(12, 'depth_state_desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ALL) return false;', '(!Planted(12) && depth_state_desc.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ALL)) return false;'),
    @(13, 'native->ClearUnorderedAccessViewFloat(textures.tint_target, NOT_TRACED.data());', 'if (!Planted(13)) native->ClearUnorderedAccessViewFloat(textures.tint_target, NOT_TRACED.data());'),
    @(14, "host.before_shared_writes(native);`n    if (group.solid) {", "if (!Planted(14)) host.before_shared_writes(native);`n    if (group.solid) {"),
    @(14, "host.before_shared_writes(native);`n  if (group.solid)", "if (!Planted(14)) host.before_shared_writes(native);`n  if (group.solid)"),
    @(15, 'if (resolved_frames[layer] == frame.number ||', 'if ((!Planted(15) && resolved_frames[layer] == frame.number) ||'),
    @(16, '} else if (report.blended != blended) {', '} else if (!Planted(16) && report.blended != blended) {'),
    @(17, 'if (light != internal::pending.light || depth != internal::pending.depth) {', 'if (Planted(17) || light != internal::pending.light || depth != internal::pending.depth) {'),
    @(18, '|| source == internal::pending.light.Get()) {', '|| (!Planted(18) && source == internal::pending.light.Get())) {'),
    @(21, 'if (light_desc.Width != textures.width || light_desc.Height != textures.height) return false;',
      'if (light_desc.Width != (Planted(21) ? frame.render_size[0] : textures.width) || light_desc.Height != textures.height) return false;'),
    @(22, 'native->OMSetDepthStencilState(depth_state.Get(), stencil_reference);', 'native->OMSetDepthStencilState(depth_state.Get(), Planted(22) ? 0 : stencil_reference);'),
    @(24, 'native->OMSetBlendState(blend.Get(), blend_factor.data(), sample_mask);', 'native->OMSetBlendState(blend.Get(), blend_factor.data(), Planted(24) ? UINT_MAX : sample_mask);'),
    @(25, '|| objects.width != light_desc.Width || objects.height != light_desc.Height) {', '|| (!Planted(25) && (objects.width != light_desc.Width || objects.height != light_desc.Height))) {'),
    @(26, 'inline void OnPresent() {', 'inline void OnPresent() { if (Planted(26)) return;'),
    @(27, 'native->GSSetShader(geometry_shader.Get(), nullptr, 0);', 'native->GSSetShader(Planted(27) ? nullptr : geometry_shader.Get(), nullptr, 0);'),
    @(28, 'if (objects.depth_copy) native->CopyResource(', 'if (objects.depth_copy && !Planted(28)) native->CopyResource('),
    @(29, 'native->PSSetShaderResources(OCCLUSION_SLOT, 1, objects.all_shadow.srv.GetAddressOf());', 'native->PSSetShaderResources(OCCLUSION_SLOT, 1, (Planted(29) ? drawn.shadow_views[0] : objects.all_shadow.srv).GetAddressOf());'),
    @(30, 'native->PSSetConstantBuffers(constants_slot, 1, constants.GetAddressOf());', 'if (!Planted(30)) native->PSSetConstantBuffers(constants_slot, 1, constants.GetAddressOf());'),
    @(19, 'const auto [whole_light, added] =', 'if (Planted(19) && group.solid && own.cleared.Get() != solid_surface[surface_export::DRAWN].target && pending.frame != frame.number) return false; const auto [whole_light, added] ='),
    @(46, 'native->PSSetShader(objects.not_drawn.Get(), nullptr, 0);', 'native->PSSetShader(Planted(46) ? nullptr : objects.not_drawn.Get(), nullptr, 0);'),
    @(47, '.bounce_strength = frame.bounce_strength}', '.bounce_strength = (Planted(47) ? 1.f : frame.bounce_strength)}'),
    @(51, 'if (own.cleared.Get() == drawn) continue;', 'if (Planted(51) || own.cleared.Get() == drawn) continue;'),
    @(52, 'if ((late.flags & TORCHES) != 0 && textures.torches_target != nullptr) {', 'if (!Planted(52) && (late.flags & TORCHES) != 0 && textures.torches_target != nullptr) {'),
    @(53, '((group.solid && textures.torches != nullptr) ? TORCHES : 0u)', '((group.solid && textures.torches != nullptr && !Planted(53)) ? TORCHES : 0u)'),
    @(54, 'textures.reflection, frame.environment, textures.torches};', 'textures.reflection, frame.environment, (Planted(54) ? nullptr : textures.torches)};'),
    @(55, 'Resolve(native, Trigger::DRAW);', 'if (!Planted(55)) Resolve(native, Trigger::DRAW);'),
    @(56, 'if (picture != pending.light) return;', 'if (!Planted(56) && picture != pending.light) return;'),
    @(57, 'if (!pixel_shader) return;', 'if (!Planted(57) && !pixel_shader) return;'),
    @(58, 'if (blend_desc.RenderTarget[0].RenderTargetWriteMask == 0) return;', 'if (!Planted(58) && blend_desc.RenderTarget[0].RenderTargetWriteMask == 0) return;'),
    @(59, '|| !GROUPS.at(pending.layer).solid) return;', '|| (!Planted(59) && !GROUPS.at(pending.layer).solid)) return;'),
    @(20, 'if (group.solid && (blended ||', 'if (group.solid && ((blended && !Planted(20)) ||'),
    @(41, 'resolved_frames[late.layer] = late.frame;', 'resolved_frames[late.layer] = late.frame; if (Planted(41)) resolved_frames.fill(late.frame);'),
    @(44, 'if (targets[0] && targets[1]) {', 'if (targets[0] && (targets[1] || Planted(44))) {'),
    @(45, '&& (!group.solid || blend_rules.SrcBlend != D3D11_BLEND_ONE ||', '&& (Planted(45) || (!group.solid && !Planted(48)) || blend_rules.SrcBlend != D3D11_BLEND_ONE ||'),
    @(50, 'blend_rules.DestBlend != D3D11_BLEND_ZERO ||', '(!Planted(50) && blend_rules.DestBlend != D3D11_BLEND_ZERO) ||'),
    @(49, "const particle_history::DrawState kept(native);`n        BindFullScreen(", "particle_history::DrawState kept(native); if (Planted(49)) kept.stencil_reference = 0;`n        BindFullScreen("),
    @(31, 'if (!frame.shadows_only || frame.textures.depth_target == nullptr ||', 'if (Planted(31)) {} else if (!frame.shadows_only || frame.textures.depth_target == nullptr ||'),
    @(34, '!frame.shadows_only || frame.textures.depth_target == nullptr || frame.textures.width', '(!Planted(34) && (!frame.shadows_only || frame.textures.depth_target == nullptr)) || frame.textures.width'),
    @(35, 'internal::reports[layer].frame + internal::UNUSED_FRAMES < frame.number)', 'internal::reports[layer].frame + internal::UNUSED_FRAMES < frame.number && !Planted(35))'),
    @(32, '.camera = frame.camera,', '.camera = (Planted(32) ? std::array<float, 3>{} : frame.camera),'),
    @(33, 'objects.surfaces.at(static_cast<size_t>(drawn.head))', 'objects.surfaces.at(Planted(33) ? 0 : static_cast<size_t>(drawn.head))'),
    @(36, 'if (!group.solid && depth_state_desc.StencilEnable != FALSE &&', 'if (!Planted(36) && !group.solid && depth_state_desc.StencilEnable != FALSE &&'),
    @(37, 'host.restore_bindings(native);', 'if (!Planted(37)) host.restore_bindings(native);'),
    @(38, 'depth_state_desc.StencilWriteMask = 0;', 'if (!Planted(38)) depth_state_desc.StencilWriteMask = 0;'),
    @(39, 'depth_state_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;', 'depth_state_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO; if (Planted(39)) depth_state_desc.DepthFunc = D3D11_COMPARISON_EQUAL;'),
    @(60, 'objects.whole_light.try_emplace({pixel_shader, waves});', 'objects.whole_light.try_emplace({pixel_shader, Planted(60) ? 0u : waves});'),
    @(40, 'if (!internal::GROUPS.at(internal::pending.layer).solid &&', 'if (!Planted(40) && !internal::GROUPS.at(internal::pending.layer).solid &&'),
    @(23, "`n  const particle_history::DrawState kept(native);",
      '  particle_history::DrawState kept(native); if (Planted(23) && kept.views[6] != nullptr) std::exchange(kept.views[6], nullptr)->Release();'))
  foreach ($place in $places) {
    if (($text.Length - $text.Replace($place[1], '').Length) -ne $place[1].Length) { throw "fault $($place[0]): its place in late_light.hpp changed" }
    $text = $text.Replace($place[1], $place[2])
  }
  [IO.File]::WriteAllText($changed, $text)
  $map = Join-Path $OutDir 'planted.yaml'
  [IO.File]::WriteAllText($map, (ConvertTo-Json -Depth 5 @{ version = 0; 'case-sensitive' = 'false'; 'use-external-names' = $false
                                                            roots = @(@{ name = $module; type = 'file'; 'external-contents' = $changed }) }))

  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  foreach ($program in $programs) {
    $extra = @(if ($program -eq 'faults') { '/DPLANTED'; '-Xclang'; '-ivfsoverlay'; '-Xclang'; $map })
    $log = Join-Path $OutDir "compile_$program.log"
    $ErrorActionPreference = 'Continue'
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @extra "/I$OutDir" "/I$repairRoot" "/I$Include" "/I$external\reshade" "/I$external\frozen\include" "/I$external\Detours\include" "/I$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fo$program.obj" "/Fe:late_light_$program.exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
      ForEach-Object { "$_" } | Out-File $log -Encoding utf8
    $compiled = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($compiled -ne 0) {
      Select-String -LiteralPath $log -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
      throw "$program`: compile failed ($log)"
    }
  }
  if ($Step -eq 'build') { exit 0 }
}

Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$failed = 0
$runs = @(foreach ($program in $programs) {
  if ($Which -ne 'waves') { , @($program, $(if ($Which -in 'time', 'ropes') { $Which } else { $program }), '') }
  if ($Which -notin 'time', 'ropes') { , @($program, 'waves', "_$program") }
})
foreach ($run in $runs) {
  $program, $mode, $end = $run
  $log = Join-Path $OutDir "$mode$end.log"
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_late_light $mode" -Kind $(if ($Quiet) { 'exclusive' } else { 'shared' }) -NeedVramGb 2 -NeedRamGb $(if ($program -eq 'faults') { 5 } else { 3 }) -SettleS 0
  try {
    $started = Get-Date
    $test = Start-Process -FilePath (Join-Path $OutDir "late_light_$program.exe") -NoNewWindow -PassThru -RedirectStandardOutput $log -ArgumentList "`"$Dumps;$DumpsTdd`"", "`"$twattila`"", $mode
    $null = $test.Handle  # its exit code is kept only with a handle taken while it runs
    if (-not $test.WaitForExit($LimitS * 1000)) {
      Stop-Process -Id $test.Id -Force -Confirm:$false
      throw "$mode`: stopped after $LimitS s (-LimitS)"
    }
    $failed += [Math]::Abs($test.ExitCode)
    $line = "$mode`: $([Math]::Round(((Get-Date) - $started).TotalSeconds, 1)) s on the card, exit code $($test.ExitCode)"
    $line
    Add-Content -LiteralPath $log -Value $line
  } finally {
    Exit-GpuLock -Record $record
  }
}
if ($failed -ne 0) { throw "tw_late_light failed ($OutDir)" }
