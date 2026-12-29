# NVIDIA's screen-space reflections in Attila (R-2815 S1; tests.cpp: its bars P0-P3, P5, P6 and what must fail).
# Needs a twattila build's include folder (-Include, by default build\twattila.include), NVIDIA's RTXPT and its Donut
# (-Rtxpt, -Donut: reference.py compiles her march and blur from them; nothing of hers is kept but the compiled shaders in
# -OutDir) and the game's own shaders (-GameShaders, the pack's .cso dump; never in the repository). 3840 x 2160, on the card
# under a shared ticket of tools\tw's GPU lock (never WARP); -NoLock: the caller holds it. -BuildOnly, then -NoBuild: apart. -Time: no bars, the passes' cost.
# -Skies: a folder with saved skies of the game (cube_day.npy, _night, _sea, _siege; never in the repository) for S1 to S3; without it our own sky alone.
# Two programs: the test, and the same with the hosts' faults (planted.exe: copies of battle_fog.hpp, sky_filter.hpp and ssr_nvidia.hpp with
# tw_fault_switch.hpp's PLANTED; never in src), of which every one has to be caught at its own bar.
param([string]$Include = '', [string]$OutDir = '', [string]$Rtxpt = '', [string]$Donut = '', [string]$Skies = '',
  [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [switch]$Time, [switch]$NoLock, [switch]$NoBuild, [switch]$BuildOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Include -eq '') { $Include = Join-Path $root 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'tw\testbin\tw_ssr_nvidia') (Split-Path -Leaf $root) }
if ($Rtxpt -eq '') { $Rtxpt = Join-Path $tools 'nvsdk\RTXPT\Rtxpt' }
if ($Donut -eq '') { $Donut = Join-Path $tools 'nvsdk\newest_1221\Donut_rtxpt_pin\include' }
$external = Join-Path $root 'external'
$buildLock = Join-Path $tools 'tw\lab\build_lock.py'
foreach ($path in @((Join-Path $Include 'embed\ssr_nvidia.h'), (Join-Path $Rtxpt 'Shaders\IntroSample\SSRPasses.hlsl'), $buildLock, $GameShaders)) {
  if (-not (Test-Path -LiteralPath $path)) { throw "missing $path" }
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'ssr_nvidia.exe'
$plantedExe = Join-Path $OutDir 'planted.exe'
# name, file, the text found once there, what stands there instead, the bar that has to fail (H: haze_host, the others: sky_host)
$faults = @(
  @('plain_cube', 'battle_fog.hpp', '           && SUCCEEDED(device->CreateShaderResourceView(cube.Get(), &sky_desc, objects.views.sky.GetAddressOf()));',
    '           && SUCCEEDED(device->CreateShaderResourceView(cube.Get(), PLANTED(plain_cube) ? &game_desc : &sky_desc, objects.views.sky.GetAddressOf()));', 'H1 the view'),
  @('first_level', 'battle_fog.hpp', '.MostDetailedMip = game_desc.TextureCube.MostDetailedMip,', '.MostDetailedMip = PLANTED(first_level) ? 0u : game_desc.TextureCube.MostDetailedMip,', 'H1 through the hooks'),
  @('every_draw', 'battle_fog.hpp', 'if (!runtime.wanted || runtime.written) return {};', 'if (!runtime.wanted || (runtime.written && !PLANTED(every_draw))) return {};', 'H4 '),
  @('kept', 'battle_fog.hpp', 'if (!runtime.written || !wanted) {', 'if ((!runtime.written && !PLANTED(kept)) || !wanted) {', 'H2 '),
  @('strength', 'battle_fog.hpp', 'strength = {runtime.strength};', 'strength = {PLANTED(strength) ? 1.f : runtime.strength};', 'H6 '),
  @('asked_always', 'battle_fog.hpp', 'if (objects.again.Waits(runtime.frame)) return {};', 'if (objects.again.Waits(runtime.frame) && !PLANTED(asked_always)) return {};', 'H7 '),
  @('another_waits', 'battle_fog.hpp', 'if (objects.refused_sky != 0 && objects.refused_sky != sky_address) {', 'if (objects.refused_sky != 0 && objects.refused_sky != sky_address && !PLANTED(another_waits)) {', 'H7 another cube'),
  @('update_unasked', 'sky_filter.hpp', '  reshade::register_event<reshade::addon_event::update_texture_region_command>(internal::OnUpdateTextureCommand);',
    '  if (!PLANTED(update_unasked)) reshade::register_event<reshade::addon_event::update_texture_region_command>(internal::OnUpdateTextureCommand);', 'S8 a cube filled'),
  @('built_left', 'ssr_nvidia.hpp', '      runtime.built = false;  // an earlier view''s', '      if (!PLANTED(built_left)) runtime.built = false;  // an earlier view''s', 'S8 a frame''s second view'),
  @('buffers_left', 'ssr_nvidia.hpp', '      for (UINT index = 0; index < kept.pass_constants.size(); ++index) {', '      for (UINT index = 0; index < kept.pass_constants.size() && !PLANTED(buffers_left); ++index) {', 'P11 '),
  @('plain_levels', 'sky_filter.hpp', 'constexpr UINT PLAIN_LEVELS = 6;', 'static const struct { operator UINT() const { return PLANTED(plain_levels) ? 8u : 6u; } } PLAIN_LEVELS{};', 'S3 the host'),
  @('no_build', 'sky_filter.hpp', '&& state.draws == draws)', '&& (state.draws == draws || PLANTED(no_build)))', 'S8 a sky drawn'),
  @('same_cube', 'sky_filter.hpp', '&& state.cube == resource &&', '&& state.cube && (state.cube == resource || PLANTED(same_cube)) &&', 'S8 a new cube'),
  @('slot_left', 'ssr_nvidia.hpp', '  native->PSSetShaderResources(internal::SKY_SLOT, 1, runtime.game_sky_slot.GetAddressOf());',
    '  if (!PLANTED(slot_left)) native->PSSetShaderResources(internal::SKY_SLOT, 1, runtime.game_sky_slot.GetAddressOf());', 'S8 the game''s bindings'),
  @('eight_views', 'ssr_nvidia.hpp', 'const ComputeBindings<MARCH_VIEWS, 4, 2> game_bindings(native);',
    "std::unique_ptr<ComputeBindings<MARCH_VIEWS, 4, 2>> all;`n  std::unique_ptr<ComputeBindings<8, 4, 2>> eight;`n  if (PLANTED(eight_views)) { eight = std::make_unique<ComputeBindings<8, 4, 2>>(native); } else { all = std::make_unique<ComputeBindings<MARCH_VIEWS, 4, 2>>(native); }", 'H4 '))
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I (Join-Path $PSScriptRoot 'reference.py') $Rtxpt $Donut $OutDir | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'the reference did not compile' }
  $faultRoot = Join-Path $OutDir 'fault_src'
  New-Item -ItemType Directory -Force -Path (Join-Path $faultRoot 'src\games\twattila') | Out-Null
  foreach ($name in 'battle_fog.hpp', 'sky_filter.hpp', 'ssr_nvidia.hpp') {
    $text = [IO.File]::ReadAllText((Join-Path $root "src\games\twattila\$name")).Replace("`r`n", "`n")
    foreach ($fault in @($faults | Where-Object { $_[1] -eq $name })) {
      if ($text.Split([string[]]@($fault[2]), [StringSplitOptions]::None).Count -ne 2) { throw "the line of the fault $($fault[0]) is not once in $name" }
      $text = $text.Replace($fault[2], $fault[3])
    }
    $text = $text.Replace('#pragma once', "#pragma once`n#include <memory>").Replace('#include "./', '#include "src/games/twattila/').Replace('#include "../../', '#include "src/')
    [IO.File]::WriteAllText((Join-Path $faultRoot "src\games\twattila\$name"), $text)
  }
  foreach ($program in @($exe, @()), @($plantedExe, @("/I$faultRoot", '/FI', "$root\test\tw_fault_switch.hpp"))) {
    $front = $program[1]
    & python -I -B $buildLock run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj `
      /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @front /I $root /I $Include /I "$external\reshade" `
      /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$($program[0])" `
      /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib `
      d3dcompiler.lib dxguid.lib | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "tests.cpp did not build ($($program[0]))" }
  }
}
if ($BuildOnly) { exit 0 }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ssr_nvidia (GPU)' -Kind shared -SettleS 0 -NeedVramGb 5 -NeedRamGb 8
}
try {
  $mode = @(if ($Time) { 'time' } elseif ($Skies) { 'skies', $Skies })
  & $exe $root $OutDir $GameShaders @mode | Tee-Object -FilePath (Join-Path $OutDir $(if ($Time) { 'last_time.txt' } else { 'last_run.txt' }))
  $code = $LASTEXITCODE
  if (-not $Time) {
    foreach ($fault in $faults) {
      $said = @(& $plantedExe $root $OutDir $GameShaders $(if ($fault[4][0] -eq 'H') { 'haze_host' } else { 'sky_host' }) --planted $fault[0])
      $caught = @($said -match "^FAIL $($fault[4])").Count -gt 0
      if (-not $caught) { ++$code }
      "$(if ($caught) { 'PASS' } else { 'FAIL' }) planted $($fault[0]): $(@($said -match '^FAIL') -join ' | ')" | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt') -Append
    }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($code -ne 0) { throw "SSR NVIDIA: failed ($code)" }
'SSR NVIDIA: passed'
