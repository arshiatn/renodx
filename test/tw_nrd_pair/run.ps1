# The pair's finishing pass as the helper calls it (tests.cpp): NVIDIA's NRD (build\downloads\nrd\NRD_94d2fa2_mix, as build.ps1's)
# through dlaa_helper/nrd_d3d12.hpp, under D3D12's debug layer; then each of $mutants, a changed copy of the header, and of
# $shaderMutants, of the shader of the torches' two parts, must fail in the row it names. None can hang the card: a list the debug layer says something against is not executed, the others read
# and write textures of the test's own. amd64.
# The runs hold a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it). Never on WARP.
# Then the header's test part (R-3741, tests.cpp), built with an empty rt_recorder_build.h: NVIDIA's validation picture, the half raw
# picture, each of $wrong, which must fail in the row it names, and the header without the picture's texture.
# -CompileOnly / -NoCompile: the programs alone (inside build_lock), then the runs. -NoMutants: the header as it is only.
# -Out: the folder of the programs.
param([string]$Bin = '', [string]$Nrd = '', [string]$Lock = '', [string]$Out = '', [switch]$NoLock, [switch]$NoMutants, [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$helper = Join-Path $root 'src\games\twattila\dlaa_helper'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Nrd -eq '') { $Nrd = Join-Path $root 'build\downloads\nrd\NRD_94d2fa2_mix' }
$testBuild = if ($Out -ne '') { $Out } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nrd_pair') (Split-Path -Leaf $root) }

# The line that must be said, how often the header says the text, what it says, what the mutant says.
$mutants = @(
  @('FAIL motion_kept: NRD''s first use', 1, "      if (screen_space && dispatch.resourcesNum == 1 && dispatch.resources[0].type == nrd::ResourceType::IN_MV) continue;`n", ""),  # as it was: NRD clears the frame's motion
  @('FAIL motion_kept: a restart', 1, 'if (screen_space && dispatch.resourcesNum == 1', 'if (!screen_space && dispatch.resourcesNum == 1'),  # the denoiser's own in place of the caller's
  @('FAIL history_cleared', 1, 'dispatch.resourcesNum == 1 && dispatch.resources[0].type == nrd::ResourceType::IN_MV', 'dispatch.resourcesNum == 1'),  # no clear at all
  @('FAIL restart_whole', 1, 'dispatch.resourcesNum == 1 && dispatch.resources[0].type == nrd::ResourceType::IN_MV', 'std::any_of(dispatch.resources, dispatch.resources + dispatch.resourcesNum, [](const auto& item) { return item.type == nrd::ResourceType::IN_MV && item.descriptorType == nrd::DescriptorType::STORAGE_TEXTURE; })'),  # the stabilization left out too
  @('FAIL debug:', 1, "    if (!ran) BindWithoutRun(list, slot);", ""),  # the heap and root signature of the caller stay
  @('FAIL refused_both:', 1, "    next_table_ = 0;`n    ID3D12DescriptorHeap*", "    ID3D12DescriptorHeap*"),  # 100 refusals write into the next slot
  @('FAIL refused_both:', 1, "    slot_ = slot;`n    next_table_ = 0;", "    next_table_ = 0;"),  # the last Run's slot
  @('FAIL refused_both:', 2, '(ran && denoised)', 'denoised'),  # the outputs of an older frame
  @('FAIL run_packed:', 1, '(strength > 0.f) ? 1.f / strength : 0.f', 'strength'),
  @('Assertion failed', 1, '((flags & PAIR_PATHS) == 0 || strength > 0.f)', 'strength > 0.f'),  # the torches alone at Strength 0
  @('FAIL refused_first:', 2, 'list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);', 'list->Dispatch((last_width_ + 7) / 8, (last_height_ + 7) / 8, 1);'),  # the last Run's rect
  @('FAIL refused_both:', 1, "    device_->CreateShaderResourceView(light_surface, &surface_view, Cpu(table + 3));`n    device_->CreateShaderResourceView(positions, &positions_view, Cpu(table + 4));", "    device_->CreateShaderResourceView(light_surface, &surface_view, Cpu(table + 4));`n    device_->CreateShaderResourceView(positions, &positions_view, Cpu(table + 3));"),
  @('FAIL debug:', 1, '{.Format = light_format, .ViewDimension', '{.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension'),  # R11G11B10 as the bounce's format
  @('FAIL refused_both:', 1, "uint64_t{table / (srv_count_ + uav_count_)} * constants_size_;`n    std::memcpy(constants_data_ + offset, &pair", "uint64_t{ran ? table / (srv_count_ + uav_count_) : 0u} * constants_size_;`n    std::memcpy(constants_data_ + offset, &pair")  # every slot's constants in the first one's place
  @('FAIL debug:', 1, '(parts ? light_format : DXGI_FORMAT_R16G16B16A16_FLOAT)', 'DXGI_FORMAT_R16G16B16A16_FLOAT'),  # the matte part as the bounce's format
  @('FAIL parts_matte:', 1, '(parts ? finish_parts_ : finish_)', 'finish_')  # the parts by the whole light's program
)
# The line that must be said, what rt_nrd_finish.hlsl says once, what the mutant says.
$shaderMutants = @(
  @('FAIL parts_shine:', 'shine = REBLUR_BackEnd_UnpackRadiance(denoised_shine[id.xy]).rgb * TwPointLightShineColour(surface);', 'shine = REBLUR_BackEnd_UnpackRadiance(denoised_shine[id.xy]).rgb;'),  # the shine without its colour
  @('FAIL parts_matte:', "if (surface.model == TW_POINT_LIGHT_SLM || surface.model == TW_POINT_LIGHT_SKIN) {`n      matte =", "{`n      matte =")  # light on what has no light model
)
# A wrong input of the validation picture, the line that must be said.
$wrong = @(
  @('pair_motion_sign', 'FAIL validation_motion'),
  @('pair_matrix_jitter', 'FAIL validation_magenta'),
  @('pair_depth_unit', 'FAIL validation_depth'),
  @('pair_no_history', 'FAIL validation_there')
)
$thresholdMix = "    common.isDisocclusionThresholdMixAvailable = threshold_mix != nullptr;`n"
$pictureTexture = "      Add(nrd::ResourceType::OUT_VALIDATION, DXGI_FORMAT_R8G8B8A8_UNORM);`n"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  & (Join-Path $Bin 'dxc.exe') -nologo -T cs_6_5 -E main -O3 -I "$Nrd\Shaders" -D NRD_FINISH_PAIR -Fo "$testBuild\finish_pair.cso" "$helper\rt_nrd_finish.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'rt_nrd_finish.hlsl NRD_FINISH_PAIR failed' }
  & (Join-Path $Bin 'dxc.exe') -nologo -T cs_6_5 -E main -O3 -I "$Nrd\Shaders" -D NRD_FINISH_PAIR -D NRD_FINISH_PARTS -Fo "$testBuild\finish_parts.cso" "$helper\rt_nrd_finish.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'rt_nrd_finish.hlsl NRD_FINISH_PARTS failed' }
  $finish = [IO.File]::ReadAllText((Join-Path $helper 'rt_nrd_finish.hlsl')).Replace("`r`n", "`n")
  for ($i = 0; $i -lt $shaderMutants.Count; ++$i) {
    $before = $shaderMutants[$i][1]
    if ($finish.Split([string[]]@($before), [StringSplitOptions]::None).Count -ne 2) { throw "rt_nrd_finish.hlsl must say once: $before" }
    [IO.File]::WriteAllText("$testBuild\finish_mutant_$i.hlsl", $finish.Replace($before, $shaderMutants[$i][2]))
    & (Join-Path $Bin 'dxc.exe') -nologo -T cs_6_5 -E main -O3 -I "$Nrd\Shaders" -I $helper -D NRD_FINISH_PAIR -D NRD_FINISH_PARTS -Fo "$testBuild\finish_mutant_$i.cso" "$testBuild\finish_mutant_$i.hlsl"
    if ($LASTEXITCODE -ne 0) { throw "rt_nrd_finish.hlsl mutant $i failed" }
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $text = [IO.File]::ReadAllText((Join-Path $helper 'nrd_d3d12.hpp')).Replace("`r`n", "`n")
  $builds = @(, @('nrd_pair', $text))
  for ($i = 0; $i -lt $mutants.Count; ++$i) {
    $before = $mutants[$i][2]
    if ($text.Split([string[]]@($before), [StringSplitOptions]::None).Count -ne $mutants[$i][1] + 1) { throw "nrd_d3d12.hpp must say $($mutants[$i][1]) times: $before" }
    $builds += , @("mutant_$i", $text.Replace($before, $mutants[$i][3]))
  }
  if ($text.Split([string[]]@($pictureTexture), [StringSplitOptions]::None).Count -ne 2) { throw 'nrd_d3d12.hpp must add the validation picture once' }
  $builds += , @('validation', $text)
  $builds += , @('validation_unwired', $text.Replace($pictureTexture, ''))
  if ($text.Split([string[]]@($thresholdMix), [StringSplitOptions]::None).Count -ne 2) { throw 'nrd_d3d12.hpp must tell NRD of the threshold''s texture once' }
  $builds += , @('validation_unmixed', $text.Replace($thresholdMix, ''))
  foreach ($build in $builds) {
    New-Item -ItemType Directory -Force -Path "$testBuild\$($build[0])" | Out-Null
    [IO.File]::WriteAllText("$testBuild\$($build[0])\nrd_d3d12.hpp", $build[1])
    if ($build[0].StartsWith('validation')) { Set-Content -Path "$testBuild\$($build[0])\rt_recorder_build.h" -Value '#pragma once' -Encoding ascii }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX -I "$testBuild\$($build[0])" -I $helper -I (Split-Path $PSScriptRoot) "-imsvc$Nrd\Include" "$PSScriptRoot\tests.cpp" "/Fe:$($build[0]).exe" /link d3d12.lib dxgi.lib dxguid.lib "$Nrd\_Bin\NRD.lib" "$Nrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib"
    if ($LASTEXITCODE -ne 0) { throw 'NRD pair test compile failed' }
  }
}
if ($CompileOnly) { return }

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The runs under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_nrd_pair (GPU)' -Kind shared -SettleS 0 -NeedVramGb 4 -NeedRamGb 3 -Lock $Lock
} else {
  "No $lockModule`: the runs without the lock."
}
try {
  & (Join-Path $testBuild 'nrd_pair.exe') "$testBuild\finish_pair.cso" "$testBuild\finish_parts.cso"
  if ($LASTEXITCODE -ne 0) { throw 'NRD pair test failed' }
  foreach ($arm in '', 'half') {
    & (Join-Path $testBuild 'validation.exe') "$testBuild\finish_pair.cso" "$testBuild\finish_parts.cso" $arm
    if ($LASTEXITCODE -ne 0) { throw "NRD validation picture: test failed $arm" }
  }
  if (-not $NoMutants) {
    foreach ($fault in $wrong + @(@('unwired', 'FAIL validation_there'), @('unmixed', 'FAIL validation_mix'))) {
      $said = @(if ($fault[0].StartsWith('un')) { & (Join-Path $testBuild "validation_$($fault[0]).exe") "$testBuild\finish_pair.cso" "$testBuild\finish_parts.cso" }
                else { & (Join-Path $testBuild 'validation.exe') "$testBuild\finish_pair.cso" "$testBuild\finish_parts.cso" $fault[0] })
      if ($LASTEXITCODE -eq 0 -or @($said | Where-Object { $_.Contains($fault[1]) }).Count -eq 0) {
        $said
        throw "NRD validation picture: $($fault[0]) not caught ($($fault[1]))"
      }
      "$($fault[0]): $(@($said | Where-Object { $_.StartsWith('FAIL ') }) -join '; ')"
    }
    $missed = 0
    $runs = @(for ($i = 0; $i -lt $mutants.Count; ++$i) { , @("mutant_$i.exe", 'finish_parts.cso', $mutants[$i][0], "$($mutants[$i][2]) -> $($mutants[$i][3])") }) +
      @(for ($i = 0; $i -lt $shaderMutants.Count; ++$i) { , @('nrd_pair.exe', "finish_mutant_$i.cso", $shaderMutants[$i][0], "$($shaderMutants[$i][1]) -> $($shaderMutants[$i][2])") })
    foreach ($run in $runs) {
      $said = @(& (Join-Path $testBuild $run[0]) "$testBuild\finish_pair.cso" "$testBuild\$($run[1])")
      if ($LASTEXITCODE -eq 0 -or @($said | Where-Object { $_.Contains($run[2]) }).Count -eq 0) {
        ++$missed
        "MUTANT NOT CAUGHT ($($run[2])): $($run[3])"
        $said
      }
    }
    "$($runs.Count) mutants, $missed not caught by their row"
    if ($missed -ne 0) { throw 'NRD pair: a mutant passed' }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
$global:LASTEXITCODE = 0
