# Path-Traced Torch Light's add-on half, part 1 (tests.cpp): src/games/twattila/torch_di.hpp with the add-on's two new
# shaders at 3840 x 2160, amd64. The run is on the GPU, under a shared ticket of tools\tw's GPU lock (-Lock: another lock
# file; -NoLock: the caller holds it), never on the software device.
# -Bin: the folder of cmd_Decompiler-1.3.16 (the game's point-light DXBC; default the repository's bin, a worktree
# without one: the main checkout's). -External: a checkout's external folder (ReShade's include; a worktree's
# submodules can be empty). -BuildOnly: compile, do not run. -Frame: a folder of frame_inputs.py (the real-frame gate too);
# with -Time <runs>: that frame's own passes timed instead, on the GPU, under an exclusive ticket (nothing else may run).
# The shaders are built as the add-on's CMake builds them (fxc /O3 /Qstrip_reflect, /Gec below shader model 5.1, the
# __SHADER_TARGET defines) and embedded as its embed_file does. The mutants: torch_di.hpp and the shaders with one line
# edited each (found exactly once, else the run stops), the C++ ones renamed into their own namespace so one program
# holds them all (design d_s8_1205.md [K-S12]: one run per test). Builds and logs into tools\tw\testbin\tw_torch_di\<worktree>.
param([string]$Bin = '', [string]$External = '', [string]$Lock = '', [switch]$NoLock, [switch]$BuildOnly, [string]$Frame = '',
      [int]$Time = 0)
$ErrorActionPreference = 'Stop'
if ($Time -gt 0 -and $Frame -eq '') { throw '-Time needs -Frame' }
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_torch_di'
$twattila = Join-Path $repairRoot 'src\games\twattila'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
$cso = Join-Path $Bin 'cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso'
if (-not (Test-Path -LiteralPath (Join-Path $cso '0x6426B042.ps_4_0.cso'))) { throw "no point-light DXBC in $cso (pass -Bin)" }
if ($External -eq '') { $External = Join-Path $repairRoot 'external' }
if (-not (Test-Path -LiteralPath (Join-Path $External 'reshade\include\reshade.hpp'))) { throw "no ReShade include in $External (pass -External)" }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$fxc = Join-Path $Bin 'fxc.exe'
if (-not (Test-Path -LiteralPath $fxc)) { $fxc = (Get-Command fxc.exe).Source }
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_torch_di'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
$embed = Join-Path $testBuild 'embed'
$mutants = Join-Path $testBuild 'mutants'
New-Item -ItemType Directory -Force -Path $embed, $mutants | Out-Null
Set-Location -LiteralPath $testBuild

# `text` with `anchor` replaced by `replacement`; the anchor must be there exactly once.
function Edit-Once([string]$Text, [string]$Anchor, [string]$Replacement, [string]$What) {
  $count = ([regex]::Matches($Text, [regex]::Escape($Anchor))).Count
  if ($count -ne 1) { throw "mutant $What`: its line '$Anchor' found $count times (want 1)" }
  return $Text.Replace($Anchor, $Replacement)
}
$utf8 = New-Object System.Text.UTF8Encoding $false

# The shaders: name, source, target; the mutants from an edited copy (includes made absolute).
$shaders = @(
  @{ Name = 'rt_light_surface'; Source = "$twattila\rt_light_surface.cs_5_0.hlsl"; Target = 'cs_5_0' },
  @{ Name = 'rt_di_composite'; Source = "$twattila\rt_di_composite.ps_5_0.hlsl"; Target = 'ps_5_0' },
  @{ Name = 'rt_di_composite_parts'; Source = "$twattila\rt_di_composite_parts.ps_5_0.hlsl"; Target = 'ps_5_0' },
  @{ Name = 'light_bounce_vs'; Source = "$twattila\light_bounce_vs.vs_5_0.hlsl"; Target = 'vs_5_0' },
  @{ Name = 'ref_pointlight00'; Source = "$twattila\shaders\pointlight00_0x6426B042.ps_4_1.hlsl"; Target = 'ps_4_1' },
  @{ Name = 'ref_pointlight01'; Source = "$twattila\shaders\pointlight01_0x90981DA1.ps_4_1.hlsl"; Target = 'ps_4_1' },
  @{ Name = 'di_probe'; Source = "$testRoot\di_probe.hlsl"; Target = 'cs_5_0' },
  @{ Name = 'light_vs'; Source = "$testRoot\light_vs.hlsl"; Target = 'vs_5_0' },
  @{ Name = 'layout_vs'; Source = "$testRoot\layout_vs.hlsl"; Target = 'vs_5_0' },
  @{ Name = 'stencil_fill_ps'; Source = "$testRoot\stencil_fill_ps.hlsl"; Target = 'ps_5_0' },
  @{ Name = 'night_lights'; Source = "$testRoot\night_lights.hlsl"; Target = 'cs_5_0' }
)
$shaderMutants = @(
  @{ Name = 'rt_light_surface_m3'; Of = 'rt_light_surface.cs_5_0.hlsl'; Target = 'cs_5_0'
     Anchor = 'return bytes.r | (bytes.g << 8u) | (bytes.b << 16u) | (bytes.a << 24u);'
     Edit = 'return bytes.b | (bytes.g << 8u) | (bytes.r << 16u) | (bytes.a << 24u);' },
  @{ Name = 'rt_light_surface_m70'; Of = 'rt_light_surface.cs_5_0.hlsl'; Target = 'cs_5_0'
     Anchor = 'MaterialIsSheet(stencil)'; Edit = '(stencil & 0x7Cu) == 0x70u' },
  @{ Name = 'rt_di_composite_m4'; Of = 'rt_di_composite.ps_5_0.hlsl'; Target = 'ps_5_0'
     Anchor = 'float4 main(float4 position : SV_Position) : SV_Target0 {'
     Edit = 'Texture2D<float4> s_ssao : register(t4); float4 main(float4 position : SV_Position) : SV_Target0 {'
     Anchor2 = 'di_light[0].Load(texel) + di_light[1].Load(texel)'
     Edit2 = 'di_light[0].Load(texel) * s_ssao.Load(texel).x + di_light[1].Load(texel)' },
  @{ Name = 'rt_di_composite_m5'; Of = 'rt_di_composite.ps_5_0.hlsl'; Target = 'ps_5_0'
     Anchor = 'di_light[0].Load(texel) + di_light[1].Load(texel)'; Edit = 'di_light[0].Load(texel)' },
  @{ Name = 'rt_di_composite_m7'; Of = 'rt_di_composite.ps_5_0.hlsl'; Target = 'ps_5_0'
     Anchor = 'di_light[0].Load(texel) + di_light[1].Load(texel)'; Edit = 'di_light[1].Load(texel)' },
  @{ Name = 'rt_di_composite_m9'; Of = 'rt_di_composite.ps_5_0.hlsl'; Target = 'ps_5_0'
     Anchor = 'const int3 texel = int3(position.xy, 0);'; Edit = 'const int3 texel = int3(position.xy + 1.f, 0);' },
  @{ Name = 'rt_di_composite_parts_m71'; Of = 'rt_di_composite_parts.ps_5_0.hlsl'; Target = 'ps_5_0'
     Anchor = ' * TwPointLightMatteColour(DiLightSurface(light_surface.Load(texel), 0.f))'; Edit = '' },
  @{ Name = 'rt_di_composite_parts_m72'; Of = 'rt_di_composite_parts.ps_5_0.hlsl'; Target = 'ps_5_0'
     Anchor = ' + di_light[1].Load(texel)'; Edit = '' }
)
foreach ($mutant in $shaderMutants) {
  $text = [IO.File]::ReadAllText((Join-Path $twattila $mutant.Of))
  $text = Edit-Once $text $mutant.Anchor $mutant.Edit $mutant.Name
  if ($mutant.Anchor2) { $text = Edit-Once $text $mutant.Anchor2 $mutant.Edit2 $mutant.Name }
  $text = $text.Replace('#include "./', '#include "' + ($twattila -replace '\\', '/') + '/')
  $source = Join-Path $mutants "$($mutant.Name).hlsl"
  [IO.File]::WriteAllText($source, $text, $utf8)
  $shaders += @{ Name = $mutant.Name; Source = $source; Target = $mutant.Target }
}
# The light mask's mutants (twins): rt_local_lights.hlsli with one line edited, pointlight00 on that copy; the code before (the
# place alone) is an edit of the shader's own line.
$include = [IO.File]::ReadAllText((Join-Path $twattila 'rt_local_lights.hlsli'))
foreach ($shared in @('rt_light_match.h', 'rt_light_table.h')) {
  $include = $include.Replace("#include `"./$shared`"", '#include "' + ($twattila -replace '\\', '/') + "/$shared`"")
}
$light = [IO.File]::ReadAllText((Join-Path $twattila 'shaders\pointlight00_0x6426B042.ps_4_1.hlsl'))
foreach ($shared in 'render_scale.hlsli', 'torch_march.hlsli') {
  $light = $light.Replace("#include `"../$shared`"", '#include "' + ($twattila -replace '\\', '/') + "/$shared`"")
}
$lightMutants = @(
  @{ Name = 'place'; What = 'M50 a light matched by its place alone, the code before'
     Anchor = 'bool RtLocalLightTraced(int2 render_pixel, float4 light, out float visibility) {'
     Edit = 'bool RtLocalLightTraced(int2 render_pixel, float4 light, out float visibility) { return RtLocalLightTraced(render_pixel, light.xyz, visibility);' },
  @{ Name = 'word'; What = 'M51 no rule for a DI pixel'
     Anchor = 'if (words == RT_LIGHT_WORDS_DI && pixel_word == 0u) return false;'; Edit = '' },
  @{ Name = 'reach'; What = 'M52 the reach not compared'
     Anchor = ' && abs(listed.w - light.w) <= RT_LIGHT_MATCH_REACH * max(listed.w, light.w)'; Edit = '' },
  @{ Name = 'steady'; What = 'M53 no tolerance for a flickering reach'
     Anchor = '<= RT_LIGHT_MATCH_REACH * max('; Edit = '<= 0.f * max(' },
  @{ Name = 'strict'; What = 'M54 no shadow for the unlisted one outside DI pixels'
     Anchor = 'own = placed;'; Edit = 'return false;' },
  @{ Name = 'ratio'; What = 'M55 the word 0 of a shadow ratio taken for a DI pixel'
     Anchor = 'if (words == RT_LIGHT_WORDS_DI && pixel_word == 0u) return false;'; Edit = 'if (pixel_word == 0u) return false;' },
  @{ Name = 'ssao'; What = 'M56 the SSAO kept in a frame that asked DI'
     Anchor = 'return ((rt_light_count.w & RT_LIGHT_WORDS_DI) != 0u) ? 1.f : ssao;'; Edit = 'return ssao;' }
)
$lightList = ''
foreach ($mutant in $lightMutants) {
  $folder = Join-Path $mutants $mutant.Name
  New-Item -ItemType Directory -Force -Path $folder | Out-Null
  [IO.File]::WriteAllText((Join-Path $folder 'rt_local_lights.hlsli'), (Edit-Once $include $mutant.Anchor $mutant.Edit $mutant.Name), $utf8)
  foreach ($shared in 'torch_falloff.hlsli', 'tw_point_light.hlsli', 'material_shine.hlsli', 'rr_specular.hlsli') {  # included by it
    Copy-Item -Force -LiteralPath (Join-Path $twattila $shared) -Destination $folder
  }
  $source = Join-Path $folder 'pointlight00.hlsl'
  [IO.File]::WriteAllText($source, (Edit-Once $light '#include "../rt_local_lights.hlsli"' '#include "./rt_local_lights.hlsli"' $mutant.Name), $utf8)
  $shaders += @{ Name = "ref_pointlight00_$($mutant.Name)"; Source = $source; Target = 'ps_4_1' }
  $lightList += " X($($mutant.Name), `"$($mutant.What)`")"
}
$night = [IO.File]::ReadAllText((Join-Path $testRoot 'night_lights.hlsl'))
foreach ($name in @('place', 'steady')) {
  $source = Join-Path $mutants "$name\night_lights.hlsl"
  [IO.File]::WriteAllText($source, (Edit-Once $night '#include "../../src/games/twattila/rt_local_lights.hlsli"' '#include "./rt_local_lights.hlsli"' 'night_lights'), $utf8)
  $shaders += @{ Name = "night_lights_$name"; Source = $source; Target = 'cs_5_0' }
}
$header = "#pragma once`n"
foreach ($shader in $shaders) {
  $object = Join-Path $embed "$($shader.Name).cso"
  $model = $shader.Target -replace '^[a-z]+_', ''
  $flags = @('/D', "__SHADER_TARGET_MAJOR=$($model[0])", '/D', "__SHADER_TARGET_MINOR=$($model[2])", '/Gec')
  & $fxc $shader.Source -T $shader.Target @flags /nologo /O3 /Qstrip_reflect -E main -Fo $object | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "fxc $($shader.Name) failed" }
  $bytes = [IO.File]::ReadAllBytes($object)
  $name = "__$($shader.Name)"
  $lines = New-Object System.Text.StringBuilder
  [void]$lines.Append("#pragma once`n#include <cstdint>`n#include <span>`ninline constexpr std::uint8_t ${name}_base[] = {")
  [void]$lines.Append(($bytes | ForEach-Object { [string]$_ }) -join ',')
  [void]$lines.Append("};`ninline constexpr std::span<const std::uint8_t> $name{${name}_base};`n")
  [IO.File]::WriteAllText((Join-Path $embed "$($shader.Name).h"), $lines.ToString(), $utf8)
  $header += "#include `"./$($shader.Name).h`"`n"
}
[IO.File]::WriteAllText((Join-Path $embed 'shaders.h'), $header, $utf8)

# torch_di.hpp's mutants: one line each, the copy in namespace twattila::torch_di_m<N>, its includes from the repository.
$core = [IO.File]::ReadAllText((Join-Path $twattila 'torch_di.hpp'))
$coreMutants = @(
  @{ N = 1; Anchor = '.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT'; Edit = '.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS' },
  @{ N = 6; Anchor = 'context->ClearUnorderedAccessViewFloat(di_light, ZERO.data());'; Edit = '' },
  @{ N = 8; Anchor = 'if (state.lowdef_frame != NO_FRAME && frame - state.lowdef_frame <= LOWDEF_FRAMES) return Refusal::LOWDEF;'; Edit = '' },
  @{ N = 13; Anchor = 'if (!due) return lights_back;'; Edit = '' },
  @{ N = 17; Anchor = 'context->CopyResource(objects.own_copy.Get(), checked.depth_stencil.Get());'; Edit = '' },
  @{ N = 18; Anchor = 'di_flags = 0u;'; Edit = 'di_flags = dlaa_bridge::RT_DI_LIGHTS;' },
  @{ N = 2; Anchor = 'const bool unorm8 = view_desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM || view_desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM;'
     Edit = 'const bool unorm8 = true;' },
  @{ N = 19; Anchor = '.DestBlend = D3D11_BLEND_ONE,'; Edit = '.DestBlend = D3D11_BLEND_ZERO,' },
  @{ N = 22; Anchor = 'if (objects.packed_size != std::array{draw.render_width, draw.render_height}) {'
     Edit = 'if (objects.packed_size == std::array<uint32_t, 2>{}) {' },
  @{ N = 23; Anchor = 'if (!draw.main_view) return false;'; Edit = '' },
  @{ N = 24; Anchor = 'if (state->composited_frame == draw.frame) return false;'; Edit = '' },
  @{ N = 25; Anchor = 'if (state->light_frame != draw.frame) {'; Edit = 'if (true) {' },
  @{ N = 26; Anchor = 'if (!slm && !draw.sun_end) return lights_back;'; Edit = '' },
  @{ N = 28; Anchor = '|| live_desc.ArraySize != 1 || live_desc.Width'; Edit = '|| live_desc.Width' },
  @{ N = 29; Anchor = ' && draw.stencil_copy_of == depth_resource.Get()'; Edit = '' },
  @{ N = 30; Anchor = 'copy_desc.Width == live_desc.Width && '; Edit = '' },
  @{ N = 31; Anchor = ' && copy_desc.Height == live_desc.Height'; Edit = '' },
  @{ N = 32; Anchor = ' || view_desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D'; Edit = '' },
  @{ N = 34; Anchor = 'if (sent && *di_flags != 0u) {'; Edit = 'if (*di_flags != 0u) {' },
  @{ N = 35; Anchor = 'if (!slm && !draw.sun_end) return lights_back;'; Edit = 'if (!slm && !draw.sun_end) return false;' },
  @{ N = 36; Anchor = 'context->OMSetRenderTargets(0, nullptr, nullptr);'; Edit = '' },
  @{ N = 37; Anchor = '        from_live = false;'; Edit = '' },
  @{ N = 38; Anchor = 'if (!due) return lights_back;'; Edit = 'if (!due) return false;' },
  @{ N = 39; Anchor = '(state.slm_frame == NO_FRAME || state.slm_frame + 1 != frame)'; Edit = '(state.slm_frame == NO_FRAME)' },
  # The sun in the torches' memory.
  @{ N = 63; Anchor = '      if (draw.asked) {'; Edit = '      if (true) {' },
  @{ N = 64; Anchor = 'if (first && draw.sun_checks) {'; Edit = 'if (false) {' },
  @{ N = 65; Anchor = 'context->ClearUnorderedAccessViewFloat(set.sun_share_uavs[0], NO_SHARE.data());'; Edit = '' },
  @{ N = 66; Anchor = 'state->sun_lowdef_frame = draw.frame;'; Edit = '' },
  @{ N = 67; Anchor = 'draw.channel_slot + slot'; Edit = 'slot' },
  @{ N = 68; Anchor = '(draw.sun_asked ? dlaa_bridge::RT_DI_SUN : 0u)'; Edit = '0u' },
  @{ N = 70; Anchor = '(parts ? dlaa_bridge::RT_DI_PARTS : 0u)'; Edit = '0u' },
  @{ N = 73; Anchor = 'context->PSSetShaderResources(DI_LIGHT_SLOT, view_count, game_views.data());'
     Edit = 'context->PSSetShaderResources(DI_LIGHT_SLOT, 2, game_views.data());' },
  @{ N = 69; Anchor = 'return state.checks_ok && state.sun_frame'; Edit = 'return state.sun_frame' }
)
# The state gate's: each line that puts a slot of the game's back, and each state of the composite's own, taken out.
$stateMutants = @(
  @{ N = 21; What = 'the compute UAV not put back'; Anchor = 'context->CSSetUnorderedAccessViews(0, 1, game_uav.GetAddressOf(), nullptr);' },
  @{ N = 33; What = 'the composite in the game''s rasterizer state'; Anchor = 'context->RSSetState(objects.rasterizer.Get());' },
  @{ N = 40; What = 'the compute views not put back'; Anchor = 'context->CSSetShaderResources(0, static_cast<UINT>(game_views.size()), game_views.data());' },
  @{ N = 41; What = 'the compute constants not put back'; Anchor = 'context->CSSetConstantBuffers(0, 1, game_constants.GetAddressOf());' },
  @{ N = 42; What = 'the compute shader not put back'; Anchor = 'context->CSSetShader(game_shader.Get(), nullptr, 0);' },
  @{ N = 43; What = 'the targets not put back'; Anchor = 'context->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), checked.depth_stencil_view.Get());' },
  @{ N = 44; What = 'the pixel views not put back'; Anchor = 'context->PSSetShaderResources(DI_LIGHT_SLOT, view_count, game_views.data());' },
  @{ N = 45; What = 'the pixel shader not put back'; Anchor = 'context->PSSetShader(game_pixel_shader.Get(), nullptr, 0);' },
  @{ N = 46; What = 'the blend state not put back'; Anchor = 'context->OMSetBlendState(game_blend.Get(), game_blend_factor.data(), game_sample_mask);' },
  @{ N = 47; What = 'the depth-stencil state not put back'; Anchor = 'context->OMSetDepthStencilState(game_depth_state.Get(), game_stencil_reference);' },
  @{ N = 48; What = 'the rasterizer state not put back'; Anchor = 'context->RSSetState(game_rasterizer.Get());' },
  @{ N = 49; What = 'the vertex shader not put back'; Anchor = 'context->VSSetShader(game_vertex_shader.Get(), nullptr, 0);' },
  @{ N = 57; What = 'the topology not put back'; Anchor = 'context->IASetPrimitiveTopology(game_topology);' },
  @{ N = 58; What = 'the input layout not put back'; Anchor = 'context->IASetInputLayout(game_layout.Get());' },
  @{ N = 59; What = 'the composite in the game''s topology'; Anchor = 'context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);' },
  @{ N = 60; What = 'the composite in the game''s depth-stencil state'; Anchor = 'context->OMSetDepthStencilState(objects.no_depth.Get(), 0);' },
  @{ N = 61; What = 'the composite in the game''s blend state'; Anchor = 'context->OMSetBlendState(objects.add.Get(), nullptr, 0xFFFFFFFF);' }
)
$mutantIncludes = "#pragma once`n"
$mutantList = '#define TORCH_DI_MUTANTS(X)'
$stateList = '#define STATE_MUTANTS(X)'
foreach ($mutant in $stateMutants) {
  $coreMutants += @{ N = $mutant.N; Anchor = $mutant.Anchor; Edit = '' }
  $stateList += " X(M$($mutant.N), `"$($mutant.What)`")"
}
foreach ($mutant in $coreMutants) {
  $text = Edit-Once $core $mutant.Anchor $mutant.Edit "M$($mutant.N)"
  $text = Edit-Once $text 'namespace twattila::torch_di {' "namespace twattila::torch_di_m$($mutant.N) {" "M$($mutant.N) namespace"
  $text = $text.Replace('"../../utils/', '"src/utils/').Replace('"./', '"src/games/twattila/')
  [IO.File]::WriteAllText((Join-Path $mutants "torch_di_m$($mutant.N).hpp"), $text, $utf8)
  $mutantIncludes += "#include `"torch_di_m$($mutant.N).hpp`"`n"
  $mutantList += " X(M$($mutant.N), torch_di_m$($mutant.N))"
}
# The pick's (light_stacks.hpp), as the core's.
$stacks = Edit-Once ([IO.File]::ReadAllText((Join-Path $twattila 'light_stacks.hpp'))) 'corner < 8;' 'corner < 1;' 'M62'
$stacks = $stacks.Replace('namespace twattila::light_stacks ', 'namespace twattila::light_stacks_m62 ').Replace('"./', '"src/games/twattila/')
[IO.File]::WriteAllText((Join-Path $mutants 'light_stacks_m62.hpp'), $stacks, $utf8)
$mutantIncludes += "#include `"light_stacks_m62.hpp`"`n"
[IO.File]::WriteAllText((Join-Path $mutants 'core_mutants.hpp'), "$mutantIncludes$mutantList`n$stateList`n#define LIGHT_MUTANTS(X)$lightList`n", $utf8)

& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 `
  -Wno-unused-variable /I $repairRoot /I $testBuild /I $mutants /I "$External\reshade" "$testRoot\tests.cpp" /Fe:torch_di.exe `
  /link d3d11.lib dxgi.lib user32.lib
if ($LASTEXITCODE -ne 0) { throw 'torch DI test compile failed' }
if ($BuildOnly) { return }

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = if ($Time -gt 0) {
    Enter-GpuLock -Script $PSCommandPath -Note 'tw_torch_di -Time (GPU)' -Kind exclusive -Lock $Lock
  } else {
    Enter-GpuLock -Script $PSCommandPath -Note 'tw_torch_di (GPU), about 70 s' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 7 -Lock $Lock
  }
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # Tee-Object -FilePath writes UTF-16 in PowerShell 5.1 (R-107): keep the lines, write them as UTF-8.
  & (Join-Path $testBuild 'torch_di.exe') $repairRoot $cso @(if ($Frame) { $Frame }) @(if ($Time -gt 0) { $Time }) | Tee-Object -Variable runLines
  $runLines | Set-Content -Encoding utf8 -LiteralPath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'torch DI test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
