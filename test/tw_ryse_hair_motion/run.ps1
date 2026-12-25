# The blended hair's motion for the upscalers, on the graphics card (tests.cpp; strands.cpp: the near, view-aligned hair). -GameShaders: the folder with the game's csos
# (only read). -OldShader: 0x52594501.ps_5_0.hlsl from before the hair, for the bit for bit comparison. -Faults: also the planted
# faults, each of which must fail. -OutDir: where the exes go (default build\tw_ryse_hair_motion_test). The runs hold shared
# tickets of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller already holds it.
param([string]$GameShaders = '', [string]$OldShader = '', [string]$OutDir = '', [string]$Fxc = '', [switch]$Faults, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($GameShaders -eq '') { $GameShaders = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\shader_packs\ryse\cso' }
if ($Fxc -eq '') { $Fxc = Join-Path $root 'bin\fxc.exe' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_hair_motion_test' }
$source = Join-Path $root 'src\games\rysesonofrome'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation

# Each fault: the file it spoils, what goes, what comes.
$header = 'hair_motion.hpp'
$shader = 'hair_motion.hlsli'
$prepare = '0x52594501.ps_5_0.hlsl'
$difference = '(previous.xy / previous.w) - (current.xy / current.w)'
$plans = [ordered]@{
  clean = $null
  game_target = @($header, 'context->OMSetRenderTargets(static_cast<UINT>(ours.size()), ours.data(), depth_view.Get());', '')
  shader_left = @($header, 'context->PSSetShader(game_shader.Get(), nullptr, 0);', '')
  depth_state_left = @($header, 'context->OMSetDepthStencilState(game_depth_state.Get(), stencil_reference);', '')
  blend_left = @($header, 'context->OMSetBlendState(game_blend.Get(), blend_factor.data(), sample_mask);', '')
  targets_left = @($header, 'context->OMSetRenderTargets(static_cast<UINT>(game_targets.size()), game_targets.data(), depth_view.Get());', '')
  no_depth_test = @($header, 'depth_desc.StencilWriteMask = 0;', 'depth_desc.DepthEnable = FALSE;')
  depth_written = @($header, 'depth_desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;', '')
  not_cleared = @($header, 'context->ClearRenderTargetView(hair->depth.rtv.Get(), NO_HAIR.data());', '')
  no_alpha_limit = @($shader, 'alpha < HAIR_CUTOFF || ', '')
  zoom_left_out = @($prepare, 'motion += (current_uv + motion - 0.5f) * (Zoom - 1.f);', '')
  sign = @($shader, $difference, '(current.xy / current.w) - (previous.xy / previous.w)')
  pixel_place = @($shader, $difference, '(previous.xy / previous.w) - (position.xy / float2(3840.f, 2160.f))')
}
$strands = 'clean', 'sign', 'pixel_place'  # run with strands.cpp too
if (-not $Faults) { $plans = [ordered]@{ clean = $null } }
foreach ($name in $plans.Keys) {
  $folder = Join-Path $build $name
  $tree = Join-Path $folder 'tree\src\games\rysesonofrome'
  New-Item -ItemType Directory -Force -Path $tree | Out-Null
  foreach ($file in $header, $shader, 'camera_zoom.hpp', $prepare, '0x52594507.ps_5_0.hlsl', '0x52594508.ps_5_0.hlsl') {
    $text = [IO.File]::ReadAllText((Join-Path $source $file))
    if ($plans[$name] -and $plans[$name][0] -eq $file) {
      if (($text.Split([string[]]@($plans[$name][1]), 'None')).Count -ne 2) { throw "${name}: its line is not there once" }
      $text = $text.Replace($plans[$name][1], $plans[$name][2])
    }
    [IO.File]::WriteAllText((Join-Path $tree $file), $text)
  }
  foreach ($code in '0x52594501', '0x52594507', '0x52594508') {
    & $Fxc /nologo /T ps_5_0 /E main /O3 "/Fo$folder\$code.cso" "$tree\$code.ps_5_0.hlsl" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "$name $code failed to compile" }
  }
  if ($OldShader -ne '') {
    & $Fxc /nologo /T ps_5_0 /E main /O3 "/Fo$folder\old_0x52594501.cso" $OldShader | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'the old shader failed to compile' }
  }
  Push-Location -LiteralPath $folder
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /O2 /MT /W3 -Wno-deprecated-declarations /DNOMINMAX /DWIN32=1 /I "$folder\tree" "$PSScriptRoot\tests.cpp" /Fe:ryse_hair_motion.exe /link d3d11.lib d3dcompiler.lib dxgi.lib dxguid.lib user32.lib
  $code = $LASTEXITCODE
  if ($code -eq 0 -and $strands -contains $name) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /O2 /MT /W3 -Wno-deprecated-declarations /DNOMINMAX /DWIN32=1 /I "$folder\tree" "$PSScriptRoot\strands.cpp" /Fe:ryse_hair_strands.exe /link d3d11.lib dxgi.lib dxguid.lib user32.lib
    $code = $LASTEXITCODE
  }
  Pop-Location
  if ($code -ne 0) { throw "$name failed to compile" }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { return "built: $($plans.Keys -join ', ')" }

$record = Enter-CardTicket 'ryse_hair_motion' 2 2 -NoLock:$NoLock
$wrong = 0
try {
  $runs = @(foreach ($name in $plans.Keys) {
      if ($name -ne 'pixel_place') { ,@($name, $name, 'ryse_hair_motion', '') }  # the cards cannot tell it
      if ($strands -contains $name) { ,@("${name}, strands", $name, 'ryse_hair_strands', '') }
    })
  if ($Faults) { $runs += ,@('no_last_bones', 'clean', 'ryse_hair_motion', '--no-last-bones'); $runs += ,@('no_zoom', 'clean', 'ryse_hair_motion', '--no-zoom'); $runs += ,@('taa_last_projection', 'clean', 'ryse_hair_motion', '--taa-last-projection') }
  foreach ($run in $runs) {
    $label, $name, $exe, $option = $run
    $folder = Join-Path $build $name
    $arguments = @($GameShaders, $folder)
    if ($option -ne '') { $arguments += $option }
    $output = Invoke-Fault "FAULT $label" { Invoke-OnCard -Exe (Join-Path $folder "$exe.exe") -Arguments $arguments -Minutes 2 -NoLock } -IsFault ($name -ne 'clean' -or $option -ne '')
    $code = $LASTEXITCODE
    if ($name -eq 'clean' -and $option -eq '') {
      $output
      if ($code -ne 0) { $wrong++ }
    } else {
      $checks = @($output | Select-String '^FAIL line \d+' | ForEach-Object { $_.Matches[0].Value } | Sort-Object -Unique) -join ', '
      "FAULT ${label}: $(if ($code -eq 1) { 'fails, as it must' } else { "exit $code, WRONG" }); $checks"
      if ($code -ne 1) { $wrong++ }
    }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($wrong -ne 0) { throw "Ryse hair motion test failed ($wrong)" }
exit 0  # the last planted fault ended its program with an error, as it must
