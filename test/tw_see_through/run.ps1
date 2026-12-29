# Our shaders for see-through leaves and grass against the game's (tests.cpp has the cells and the bars). amd64, on the card.
# -Which shaders: tests.cpp; pass: pass.cpp, the add-on's code around the game's draws; both. sides: sides.cpp alone, the rasterizer's side of a triangle and the rays'.
# -Step build: the exe, our four shaders, and each planted fault's: one text of one shader changed. -Step run: ours (every bar), then each fault with its
# cell, which must fail (exit 1). Both folders of the games' shaders are only read. The run holds a shared ticket of tools\tw's GPU lock; -NoLock: the
# caller already holds it.
param([ValidateSet('build', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [switch]$NoLock,
      [ValidateSet('shaders', 'pass', 'both', 'sides')][string]$Which = 'both',
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$TddShaders = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs\twattila_tdd\cso'))
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
$source = Join-Path $root 'src\games\twattila'
$Shaders = @('lay', 'lay_intel', 'leaf', 'grass')
$Faults = @(
  # The mix's own side for the let-through; a pixel without a list laid all the same; equal depths change places; the answer laid where a draw is missing in the rays.
  @{ Name = 'let_through'; Cell = 'lay'; File = 'see_through_lay.hlsli'; From = '1.f - answer.a)'; To = 'answer.a)' },
  @{ Name = 'let_through_intel'; Cell = 'intel'; File = 'see_through_lay.hlsli'; From = '1.f - answer.a)'; To = 'answer.a)' },
  @{ Name = 'no_discard'; Cell = 'lay'; File = 'see_through_lay.ps_5_0.hlsl'; From = '  if (next == LIST_END) discard;'; To = '' },
  @{ Name = 'equal_depths'; Cell = 'lay'; File = 'see_through_lay.ps_5_0.hlsl'; From = '(here.y >> 8) >= (nearer.y >> 8)'; To = '(here.y >> 8) > (nearer.y >> 8)' },
  @{ Name = 'left_out'; Cell = 'lay'; File = 'see_through_lay.hlsli'; From = ' && layer.y == 0.f'; To = '' },
  # The leaves: without their bias, without the hole where the alpha rounds to 0, without the near distance; the test before the shader.
  @{ Name = 'no_bias'; Cell = 'layer'; File = 'see_through_leaf.ps_5_0.hlsl'; From = '-0.87f'; To = '0.f' },
  @{ Name = 'zero_alpha'; Cell = 'layer'; File = 'see_through_layer.hlsli'; From = '  if (floor(saturate(alpha) * 255.f + 0.5f) == 0.f) discard;'; To = '' },
  @{ Name = 'no_range'; Cell = 'layer'; File = 'see_through_leaf.ps_5_0.hlsl'; From = '  if (distance(world.xyz, camera_position) < nearest) discard;'; To = '' },
  @{ Name = 'early_depth'; Cell = 'depth'; File = 'see_through_leaf.ps_5_0.hlsl'; From = 'Layer main('; To = "[earlydepthstencil]`nLayer main(" },
  @{ Name = 'zero_alpha_depth'; Cell = 'depth'; File = 'see_through_layer.hlsli'; From = '  if (floor(saturate(alpha) * 255.f + 0.5f) == 0.f) discard;'; To = '' },
  # Grass: with the leaves' bias, its normal turned, without its cut, its alpha burnt.
  @{ Name = 'grass_bias'; Cell = 'layer'; File = 'see_through_grass.ps_5_0.hlsl'; From = 'colour_map.Sample(colour_sampler, uv).a'; To = 'colour_map.SampleBias(colour_sampler, uv, -0.87f).a' },
  @{ Name = 'grass_turned'; Cell = 'layer'; File = 'see_through_grass.ps_5_0.hlsl'; From = 'cross(ddx_coarse(world.xyz), ddy_coarse(world.xyz))'; To = 'cross(ddy_coarse(world.xyz), ddx_coarse(world.xyz))' },
  @{ Name = 'grass_cut'; Cell = 'layer'; File = 'see_through_grass.ps_5_0.hlsl'; From = 'min(eaten, mixed - 0.5f)'; To = 'eaten' },
  @{ Name = 'grass_burnt'; Cell = 'layer'; File = 'see_through_grass.ps_5_0.hlsl'; From = 'LayerOf(alpha, now, before)'; To = 'LayerOf(mixed, now, before)' },
  # At a ray's hit: burn mixed into the alpha; the finest level's alpha; the leaves behind the cut of the solid ones; grass without its cut, without the test edge-on.
  @{ Name = 'hit_burnt'; Cell = 'hits'; File = 'rt_material.hlsli'; From = "hit.level).a;  // not"; To = "hit.level).a * (1.f - burn);  // not" },
  @{ Name = 'hit_finest'; Cell = 'hits'; File = 'rt_material.hlsli'; From = "hit.level).a;  // not"; To = "MATERIAL_FINEST).a;  // not" },
  @{ Name = 'hit_solid_cut'; Cell = 'hits'; File = 'rt_material.hlsli'; From = 'decoded.layer_left = 0.5f - (fade * saturate(pattern + fade));'; To = 'decoded.layer_left = decoded.alpha - 0.5f;' },
  @{ Name = 'hit_grass_whole'; Cell = 'hits'; File = 'rt_material.hlsli'; From = 'decoded.layer_left = min(mixed * pattern - (0.01f + burn * burn), mixed - 0.5f);'; To = 'decoded.layer_left = 1.f;' },
  @{ Name = 'hit_grass_finest'; Cell = 'hits'; File = 'rt_material.hlsli'; From = 'decoded.layer_left = min(mixed * pattern - (0.01f + burn * burn), mixed - 0.5f);'; To = 'decoded.layer_left = decoded.alpha - 0.5f;' },
  @{ Name = 'hit_edge_on'; Cell = 'hits'; File = 'rt_material.hlsli'; From = 'return saturate(2.f * abs(dot(face, ray))) - '; To = 'return 2.f - ' }
)
# The pass around the game's draws (pass.cpp), with this tree's headers and with a copy of them in which each planted fault waits for its name.
$PassFaults = @(
  # The game's lists behind our draw: their counter from 0 on, or not bound any more.
  @{ Name = 'count_0'; Cell = 'draws'; File = 'object_motion.hpp'; From = '        KEEP_COUNTS.data());'; To = '        (PLANTED(count_0) ? std::array<UINT, D3D11_PS_CS_UAV_REGISTER_COUNT>{} : KEEP_COUNTS).data());' },
  @{ Name = 'views_lost'; Cell = 'draws'; File = 'object_motion.hpp'; From = '    if (first_output_view == game_output_views.size()) {'; To = '    if (PLANTED(views_lost) || first_output_view == game_output_views.size()) {' },
  @{ Name = 'camera_left'; Cell = 'draws'; File = 'object_motion.hpp'; From = "  if (layer) {`n    native->VSSetConstantBuffers(CAMERA_SLOT"; To = "  if (layer && !PLANTED(camera_left)) {`n    native->VSSetConstantBuffers(CAMERA_SLOT" },
  # Before the rays' capture of the same draw has said whether they have it.
  @{ Name = 'too_early'; Cell = 'draws'; File = 'object_motion.hpp'; From = 'if (by_past.load(std::memory_order_relaxed)) return {.finalize_callback'; To = 'if (!PLANTED(too_early) && by_past.load(std::memory_order_relaxed)) return {.finalize_callback' },
  @{ Name = 'samplers_left'; Cell = 'draws'; From = "inline void EndDraw(ID3D11DeviceContext* native) {`n  native->PSSetSamplers("; To = "inline void EndDraw(ID3D11DeviceContext* native) {`n  if (!PLANTED(samplers_left)) native->PSSetSamplers(" },
  @{ Name = 'range_left'; Cell = 'draws'; From = 'SetBuffer(native, RANGE_SLOT, kept_draw.range);'; To = 'if (!PLANTED(range_left)) SetBuffer(native, RANGE_SLOT, kept_draw.range);' },
  # The last leaf drawn in place of the nearest; last frame's depth; past the game's stencil test.
  @{ Name = 'far_leaf'; Cell = 'draws'; From = '(written ? D3D11_DEPTH_WRITE_MASK_ALL'; To = '(written && !PLANTED(far_leaf) ? D3D11_DEPTH_WRITE_MASK_ALL' },
  @{ Name = 'old_depth'; Cell = 'draws'; From = 'native->CopyResource(objects.depth.Get(), depth.Get());'; To = 'if (!PLANTED(old_depth) || last_report.draws == 0) native->CopyResource(objects.depth.Get(), depth.Get()); last_report.draws = 1;' },
  @{ Name = 'no_stencil'; Cell = 'draws'; From = 'desc.StencilWriteMask = 0;'; To = 'desc.StencilWriteMask = 0; if (PLANTED(no_stencil)) desc.StencilEnable = FALSE;' },
  # What the rays don't have: taken for a layer; not marked behind a nearer one.
  @{ Name = 'left_out_taken'; Cell = 'left'; From = 'const bool in_rays = host.in_rays();'; To = 'const bool in_rays = host.in_rays() || PLANTED(left_out_taken);' },
  @{ Name = 'left_out_hidden'; Cell = 'left'; From = '(in_rays ? objects.depth_view.Get() : draw.depth)'; To = '((in_rays || PLANTED(left_out_hidden)) ? objects.depth_view.Get() : draw.depth)' },
  # A part of a buffer taken for all of it.
  @{ Name = 'range_whole'; Cell = 'range'; From = '  if (!bound.buffer || (bound.first == 0'; To = '  if (PLANTED(range_whole) || !bound.buffer || (bound.first == 0' },
  # The laying pass: our views left bound; laid by every pass of the frame; into a target without light above 1.
  @{ Name = 'lay_views_left'; Cell = 'lay'; From = "  native->PSSetShader(kept_lay.shader.Get(), nullptr, 0);`n  native->PSSetShaderResources("; To = "  native->PSSetShader(kept_lay.shader.Get(), nullptr, 0);`n  if (!PLANTED(lay_views_left)) native->PSSetShaderResources(" },
  @{ Name = 'laid_twice'; Cell = 'lay'; From = 'last_report = std::exchange(group, {}).report;'; To = 'last_report = (PLANTED(laid_twice) ? group : std::exchange(group, {})).report;' },
  @{ Name = 'any_target'; Cell = 'lay'; From = 'const bool holds_light = '; To = 'const bool holds_light = PLANTED(any_target) || ' },
  @{ Name = 'any_size'; Cell = 'life'; From = 'return size.Width == now.Width && size.Height == now.Height'; To = 'return (PLANTED(any_size) || (size.Width == now.Width && size.Height == now.Height))' },
  @{ Name = 'kept_for_good'; Cell = 'life'; From = 'if (internal::objects.device && internal::last_used'; To = 'if (!PLANTED(kept_for_good) && internal::objects.device && internal::last_used' },
  # The helper's request: over textures it may still read; with the layers' depth; the compute stage left as ours; no answer laid all the same;
  # the game's depth held past its frame.
  @{ Name = 'no_wait'; Cell = 'ask'; From = '    host.before_shared_writes(native);'; To = '    if (!PLANTED(no_wait)) host.before_shared_writes(native);' },
  @{ Name = 'layers_depth'; Cell = 'ask'; From = 'native->CopyResource(objects.scene_depth.Get(), scene_depth.Get());'; To = 'native->CopyResource(objects.scene_depth.Get(), PLANTED(layers_depth) ? objects.depth.Get() : scene_depth.Get());' },
  @{ Name = 'compute_left'; Cell = 'ask'; From = 'native->CSSetShader(game_shader.Get(), nullptr, 0);'; To = 'if (!PLANTED(compute_left)) native->CSSetShader(game_shader.Get(), nullptr, 0);' },
  @{ Name = 'laid_unanswered'; Cell = 'ask'; From = 'answer = (host.trace(native) ? textures.answer : nullptr);'; To = 'answer = ((host.trace(native) || PLANTED(laid_unanswered)) ? textures.answer : nullptr);' },
  @{ Name = 'depth_held'; Cell = 'ask'; From = "  ++internal::frame;`n  internal::group = {};"; To = "  ++internal::frame;`n  if (PLANTED(depth_held)) { const auto held = internal::group.depth; internal::group = {}; internal::group.depth = held; } else internal::group = {};" }
)
$SidesFaults = @('mirror', 'front', 'cull')
# What the FAIL line of a fault's own check says: a run that is red elsewhere has not caught it.
$Says = @{
  let_through = 'an answer is laid where the rays may'; let_through_intel = 'an answer is laid where the rays may'; no_discard = 'an answer is laid where the rays may'
  equal_depths = 'an answer is laid where the rays may'; left_out = 'an answer is laid where the rays may'
  no_bias = 'own pixels and alpha ('; zero_alpha = 'own pixels and alpha ('; no_range = 'own pixels and alpha ('; wrong_samplers = 'own pixels and alpha ('
  early_depth = 'the one behind is the nearest layer'; zero_alpha_depth = 'the one behind is the nearest layer'
  grass_bias = 'own pixels and alpha ('; grass_turned = 'own pixels and alpha ('; grass_cut = 'own pixels and alpha ('; grass_burnt = 'own pixels and alpha ('
  hit_burnt = "at a ray's hit"; hit_finest = "at a ray's hit"; hit_solid_cut = "at a ray's hit"; hit_grass_whole = "at a ray's hit"; hit_grass_finest = "at a ray's hit"; hit_edge_on = "at a ray's hit"
  count_0 = "the game's lists and their counter"; views_lost = 'back behind every draw'; camera_left = 'back behind every draw'; samplers_left = 'back behind every draw'
  range_left = 'back behind every draw'; lay_views_left = 'back behind every draw'; compute_left = 'back behind every draw'; too_early = "behind the rays' capture"
  far_leaf = "the nearest layer's alpha and motion"; old_depth = "the nearest layer's alpha and motion"; no_stencil = "the nearest layer's alpha and motion"
  left_out_taken = 'the middle one not in the rays'; left_out_hidden = 'the middle one not in the rays'; range_whole = "Days' near distance"
  laid_twice = 'one group, one lay'; any_target = 'a target without light above 1'; any_size = 'another size'; kept_for_good = '600 frames without a draw'
  no_wait = 'behind the wait for the last use'; layers_depth = "asked with the game's depth"; laid_unanswered = "no answer: the game's bytes"; depth_held = 'let go at the present'
  mirror = 'drawn and not met'; front = 'drawn and not met'; cull = 'drawn and not met'
}
# '' when the run of the fault `$Name`, whose lines and exit code these are, is red at its own check; else what is wrong.
function Get-NotCaught([string]$Name, [object[]]$Lines, [int]$Code) {
  if ($Code -ne 1) { return "$Name (exit $Code)" }
  if (@($Lines | Where-Object { "$_" -like 'FAIL *' -and "$_".Contains($Says[$Name]) }).Count -eq 0) { return "$Name (not at its own check)" }
}
if ($Step -eq 'build' -and $Which -eq 'sides') {
  New-Item -ItemType Directory -Force -Path $out | Out-Null
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /MT /O2 /DNOMINMAX "/I$root" "$PSScriptRoot\sides.cpp" '/Fe:sides.exe' /link d3d11.lib d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
  exit $LASTEXITCODE
}
if ($Step -eq 'build') {
  $fxc = Join-Path $root 'bin\fxc.exe'
  foreach ($fault in @(@{ Name = 'ours' }) + @(if ($Which -ne 'pass') { $Faults })) {
    $folder = Join-Path $out $fault.Name
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    @(Get-ChildItem $source -Filter 'see_through_*.hlsl*') + @(Get-Item (Join-Path $source 'dlaa_helper\rt_material.hlsli')) | ForEach-Object {
      $text = [IO.File]::ReadAllText($_.FullName).Replace("`r`n", "`n")
      if ($fault.File -eq $_.Name) {
        if ([regex]::Matches($text, [regex]::Escape($fault.From)).Count -ne 1) { throw "$($_.Name) has no single '$($fault.From)'" }
        $text = $text.Replace($fault.From, $fault.To)
      }
      [IO.File]::WriteAllText((Join-Path $folder $_.Name), $text)
    }
    foreach ($shader in $Shaders) {
      $log = & $fxc /nologo /T ps_5_0 /E main /O3 /Fo "$folder\$shader.cso" "$folder\see_through_$shader.ps_5_0.hlsl"
      if ($LASTEXITCODE -ne 0) { $log; throw "fxc failed: $($fault.Name) $shader" }
    }
    # What a hit takes, through this folder's rt_material.hlsli; its own includes stay the helper's.
    if ($fault.Name -eq 'ours' -or $fault.Cell -eq 'hits') {
      $text = [IO.File]::ReadAllText("$folder\rt_material.hlsli") -replace '#include "\./', ('#include "' + $source.Replace('\', '/') + '/dlaa_helper/') -replace '#include "\.\./', ('#include "' + $source.Replace('\', '/') + '/')
      [IO.File]::WriteAllText("$folder\rt_material.hlsli", $text)
      foreach ($entry in 'leaf', 'grass') {
        $log = & $fxc /nologo /T ps_5_0 /E $entry /O3 /D SEE_THROUGH /I $folder /Fo "$folder\hits_$entry.cso" "$PSScriptRoot\hits.hlsl"
        if ($LASTEXITCODE -ne 0) { $log; throw "fxc failed: $($fault.Name) hits_$entry" }
      }
    }
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  if ($Which -ne 'pass') {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /MT /O2 /DNOMINMAX "$PSScriptRoot\tests.cpp" '/Fe:see_through.exe' /link d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw 'compile failed: see_through.exe' }
  }
  if ($Which -ne 'shaders') {
    # What the add-on's build embeds.
    New-Item -ItemType Directory -Force -Path (Join-Path $out 'embed') | Out-Null
    $embedded = "#pragma once`n#include <cstdint>`n#include <span>`n"
    foreach ($shader in $Shaders) {
      $embedded += "inline constexpr std::uint8_t __see_through_${shader}_code[] = {$([IO.File]::ReadAllBytes((Join-Path $out "ours\$shader.cso")) -join ', ')};`n" +
                   "inline constexpr std::span<const std::uint8_t> __see_through_$shader{__see_through_${shader}_code};`n"
    }
    $log = & $fxc /nologo /T cs_5_0 /E main /O3 /Fo "$out\ours\ask.cso" (Join-Path $source 'see_through_ask.cs_5_0.hlsl')
    if ($LASTEXITCODE -ne 0) { $log; throw 'fxc failed: ask' }
    $embedded += "inline constexpr std::uint8_t __see_through_ask_code[] = {$([IO.File]::ReadAllBytes((Join-Path $out 'ours\ask.cso')) -join ', ')};`n" +
                 "inline constexpr std::span<const std::uint8_t> __see_through_ask{__see_through_ask_code};`n"
    [IO.File]::WriteAllText((Join-Path $out 'embed\shaders.h'), $embedded)
    $entries = foreach ($file in 'object_motion.hpp', 'see_through.hpp') {
      $text = [IO.File]::ReadAllText((Join-Path $source $file)).Replace("`r`n", "`n")
      foreach ($fault in @($PassFaults | Where-Object { ($_.File, 'see_through.hpp' | Where-Object { $_ } | Select-Object -First 1) -eq $file })) {
        if ([regex]::Matches($text, [regex]::Escape($fault.From)).Count -ne 1) { throw "$file has no single place of $($fault.Name)" }
        $text = $text.Replace($fault.From, $fault.To)
      }
      $changed = Join-Path $out "planted_$file"
      [IO.File]::WriteAllText($changed, $text)
      '{"name":"' + $file + '","type":"file","external-contents":"' + $changed.Replace('\', '/') + '"}'
    }
    $overlay = Join-Path $out 'planted.json'
    [IO.File]::WriteAllText($overlay, '{"version":0,"case-sensitive":"false","use-external-names":false,"roots":[{"name":"' + $source.Replace('\', '/') + '","type":"directory","contents":[' + ($entries -join ',') + ']}]}')
    $external = Join-Path $root 'external'
    $includes = @("/I$out", "/I$root", "/I$external\reshade", "/I$external\frozen\include", "/I$external\Detours\include", "/I$external\gtl\include", "/I$external\json\include", "/I$external\meshoptimizer\src")
    foreach ($program in @(, @('pass', @())) + @(, @('pass_faults', @("/FI$PSScriptRoot\..\tw_fault_switch.hpp", '-Xclang', '-ivfsoverlay', '-Xclang', $overlay)))) {
      $name, $extra = $program
      & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /MT /O2 /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @extra @includes "$PSScriptRoot\pass.cpp" "$external\meshoptimizer\src\indexgenerator.cpp" "/Fe:$name.exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib advapi32.lib shell32.lib ole32.lib dbghelp.lib
      if ($LASTEXITCODE -ne 0) { throw "compile failed: $name.exe" }
    }
  }
  exit 0
}
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_see_through $Which (GPU)" -Kind 'shared' -NeedVramGb 2 -NeedRamGb 2 -SettleS 0
}
$bad = @()
try {
  if ($Which -eq 'sides') {
    & "$out\sides.exe" (Join-Path $root 'bin') $root
    if ($LASTEXITCODE -ne 0) { $bad += "sides (exit $LASTEXITCODE)" }
    foreach ($fault in $SidesFaults) {
      "FAULT $fault (must fail):"
      $lines = @(& "$out\sides.exe" (Join-Path $root 'bin') $root --planted $fault)
      $lines | Select-Object -Last 1
      $bad += @(Get-NotCaught $fault $lines $LASTEXITCODE)
    }
  }
  if ($Which -in 'pass', 'both') {
    & "$out\pass.exe" 'all' $GameShaders $TddShaders
    if ($LASTEXITCODE -ne 0) { $bad += "pass (exit $LASTEXITCODE)" }
    & "$out\pass.exe" 'ask' $GameShaders $TddShaders
    if ($LASTEXITCODE -ne 0) { $bad += "ask (exit $LASTEXITCODE)" }
    foreach ($fault in $PassFaults) {
      "FAULT $($fault.Name) (cell $($fault.Cell) must fail):"
      & "$out\pass_faults.exe" $fault.Cell $GameShaders $TddShaders --planted $fault.Name | Select-String 'FAIL' | Tee-Object -Variable lines
      $bad += @(Get-NotCaught $fault.Name $lines $LASTEXITCODE)
    }
  }
  if ($Which -in 'shaders', 'both') {
  & "$out\see_through.exe" 'all' $GameShaders $TddShaders "$out\ours"
  if ($LASTEXITCODE -ne 0) { $bad += "ours (exit $LASTEXITCODE)" }
  foreach ($fault in $Faults) {
    "FAULT $($fault.Name) (cell $($fault.Cell) must fail):"
    & "$out\see_through.exe" $fault.Cell $GameShaders $TddShaders "$out\$($fault.Name)" | Select-String 'FAIL' | Tee-Object -Variable lines
    $bad += @(Get-NotCaught $fault.Name $lines $LASTEXITCODE)
  }
  "FAULT wrong_samplers (The Dawnless Days' leaves with the game's numbers; cell layer must fail):"
  & "$out\see_through.exe" 'layer' $GameShaders $TddShaders "$out\ours" 'wrong_samplers' | Select-String 'FAIL' | Tee-Object -Variable lines
  $bad += @(Get-NotCaught 'wrong_samplers' $lines $LASTEXITCODE)
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($bad.Count) { "FAILED: $($bad -join ', ')"; exit 1 }
"ALL PASSED: every bar, and each of the $(@(if ($Which -in 'shaders', 'both') { $Faults.Count + 1 }) + @(if ($Which -in 'pass', 'both') { $PassFaults.Count }) + @(if ($Which -eq 'sides') { $SidesFaults.Count }) | Measure-Object -Sum | ForEach-Object Sum) planted faults caught"
exit 0
