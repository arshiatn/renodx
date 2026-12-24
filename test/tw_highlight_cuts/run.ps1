# Bright light the game cuts at 1, Rome Remastered's upscaler and Warhammer III's geomantic web, on the graphics card (tests.cpp,
# its bars): the working tree's shaders, the games' own bytes (-RomeCso, -WarhammerCso, only read) and the planted faults, each
# the working tree's shader with a text or two changed. -OutDir: where the test exe and the csos go (default build\tw_highlight_cuts).
param([string]$RomeCso = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\night_1221\shader_map\sets\romeremastered\cso',
      [string]$WarhammerCso = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso', [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OutDir) { $OutDir = Join-Path $root 'build\tw_highlight_cuts' }
$shaders = Join-Path $OutDir 'shaders'
if (Test-Path -LiteralPath $shaders) { Remove-Item -LiteralPath $shaders -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $shaders | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
Set-Location -LiteralPath $OutDir
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root "$PSScriptRoot\tests.cpp" /Fe:highlight_cuts.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'highlight cuts test compile failed' }

# `$Text` compiled with the build's flags to <Name>.cso.
function Build-Shader([string]$Name, [string]$Text) {
  $source = Join-Path $shaders "$Name.hlsl"
  [IO.File]::WriteAllText($source, $Text)
  $ErrorActionPreference = 'Continue'  # its warnings go to stderr: the exit code counts
  & "$root\bin\fxc.exe" /nologo /T ps_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /O3 /Qstrip_reflect /E main /Fo (Join-Path $shaders "$Name.cso") $source 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: $Name" }
}

$slashed = $root.Replace('\', '/')
$rome = "$root\src\games\twromeremastered"
$cas = [IO.File]::ReadAllText("$rome\cas.hlsli").Replace('#include "./shared.h"', "#include `"$slashed/src/games/twromeremastered/shared.h`"")
$casFaults = [ordered]@{
  fault1_peak_is_one       = @('/ SI.graphics_white_nits).xxx;', '* 0.f + 1.f).xxx;')
  fault2_peak_not_put_back = @('weight + 2.f))) * peak;', 'weight + 2.f)));')
  fault3_gamma_kept_in_hdr = @('return HDR < 0.5f || SI.swap_chain_encoding == 2.f;', 'return true;')
  fault4_matrix_left_out   = @('renodx::color::bt2020::from::BT709(DecodeFrame(color))', 'DecodeFrame(color)', 'renodx::color::bt709::from::BT2020(color)', 'color')
  fault5_cut_in_bt709      = @('BT709(DecodeFrame(color))', 'BT709(saturate(DecodeFrame(color) * rcp_peak) / rcp_peak)')
  fault6_input_not_cut     = @('color = saturate(color * rcp_peak);', 'color = color * rcp_peak;')
  fault7_output_not_cut    = @('saturate(sum * (rcp_weight * (-rcp_weight * weight + 2.f)))', '(sum * (rcp_weight * (-rcp_weight * weight + 2.f)))')
  fault8_light_in_sdr      = @('return HDR < 0.5f || SI.swap_chain_encoding == 2.f;', 'return false;')
  fault9_paper_white       = @('SI.peak_white_nits : max', 'SI.diffuse_white_nits : max')
}
foreach ($shader in @(@('3C19543E', 'upscale00_0x3C19543E.ps_5_0.hlsl'), @('F27A8C95', 'upscale01_0xF27A8C95.ps_5_0.hlsl'))) {
  $text = [IO.File]::ReadAllText("$rome\shaders\$($shader[1])")
  if (-not $text.Contains('#include "../cas.hlsli"')) { throw "$($shader[1]) does not include cas.hlsli" }
  $text = $text.Replace('#include "../cas.hlsli"', $cas)
  Build-Shader "$($shader[0])_ours" $text
  foreach ($name in $casFaults.Keys) {
    $change = $casFaults[$name]
    $fault = $text
    for ($i = 0; $i -lt $change.Count; $i += 2) {
      if ($fault.Split([string[]]@($change[$i]), 'None').Count -ne 2) { throw "${name}: '$($change[$i])' is not there once" }
      $fault = $fault.Replace($change[$i], $change[$i + 1])
    }
    Build-Shader "$($shader[0])_$name" $fault
  }
  [IO.File]::Copy("$RomeCso\0x$($shader[0]).ps_5_0.cso", "$shaders\$($shader[0])_game.cso")
}
$web = [IO.File]::ReadAllText("$root\src\games\twwarhammer3\shaders\campaignweb00_0xB84E91DC.ps_5_0.hlsl")
Build-Shader 'B84E91DC_ours' $web
$webFaults = [ordered]@{
  fault1_half_a_turn      = @('mask_uv + float2(0.f, 0.5f)', 'mask_uv')
  fault2_ends_swapped     = @('v13.y * (material.sp_colour_END', 'v13.x * (material.sp_colour_END')
  fault3_material_offset  = @('v10.x + g_material_offset', 'v10.x')
  fault4_negatives_kept   = @('max(material.sp_Global_mask_ON * (global_mask * web - web) + web, 0.f);', 'abs(material.sp_Global_mask_ON * (global_mask * web - web) + web);')
  fault5_viewport_origin  = @('v0.xy - g_viewport_origin', 'v0.xy')
}
foreach ($name in $webFaults.Keys) {
  $change = $webFaults[$name]
  if ($web.Split([string[]]@($change[0]), 'None').Count -ne 2) { throw "${name}: '$($change[0])' is not there once" }
  Build-Shader "B84E91DC_$name" $web.Replace($change[0], $change[1])
}
[IO.File]::Copy("$WarhammerCso\0xB84E91DC.ps_5_0.cso", "$shaders\B84E91DC_game.cso")
Invoke-OnCard (Join-Path $OutDir 'highlight_cuts.exe') @($shaders) -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'highlight cuts test failed' }
exit 0
