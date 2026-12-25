# Ryse's Torch and Lamp Shadows on the graphics card (tests.cpp): the add-on's own header and pass with the game's lighting and
# caster shaders and the helper's own lamp rays (helper_rays.hpp; bin\dxcompiler.dll). Only read: -Dumps (0x897232B5.cs_5_0.cso), -Sun (0x488BF732.cs_5_0.cso), -Packs (every shader of the game's
# packs). -OutDir: where the exe goes (default build\tw_ryse_torch_shadows_test). -Time: only the pass's GPU time. The run
# holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller already holds it. -Step build (the build queue's
# part) and -Step run: one half. -Step score: the pick's score alone, of this tree's torch_shadows.hpp and of copies of it with one
# term wrong (each must fail); no card.
param([string]$Dumps = '', [string]$Sun = '', [string]$Packs = '', [string]$OutDir = '', [switch]$Time, [switch]$NoLock,
      [ValidateSet('all', 'build', 'run', 'score')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$nonTw = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw'
if ($Dumps -eq '') { $Dumps = Join-Path $root 'bin\cmd_Decompiler-1.3.16\dump_shader_ryse' }
if ($Sun -eq '') { $Sun = Join-Path $nonTw 'ryse\rym_shaders\hlsl\0x488BF732.cs_5_0.cso' }
if ($Packs -eq '') { $Packs = Join-Path $nonTw 'shader_packs\ryse\cso' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_torch_shadows_test' }
New-Item -ItemType Directory -Force -Path (Join-Path $build 'embed') | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
if ($Step -ne 'run') {
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $build
# The add-on's embed\shaders.h with the two shaders the header needs.
& fxc.exe /nologo /T ps_5_0 /E main /O3 /Vn torch_shadows_apply_code /Fh embed\torch_shadows_apply_code.h "$root\src\games\rysesonofrome\torch_shadows_apply.ps_5_0.hlsl"
if ($LASTEXITCODE -ne 0) { throw 'torch_shadows_apply.ps_5_0.hlsl compile failed' }
& fxc.exe /nologo /T vs_5_0 /E main /O3 /Vn full_screen_code /Fh embed\full_screen_code.h "$root\src\games\rysesonofrome\0x52C5E002.vs_5_0.hlsl"
if ($LASTEXITCODE -ne 0) { throw '0x52C5E002.vs_5_0.hlsl compile failed' }
@'
#pragma once
#include <windows.h>

#include <cstdint>
#include <span>

#include "./full_screen_code.h"
#include "./torch_shadows_apply_code.h"
inline const std::span<const std::uint8_t> __0x52C5E002{full_screen_code};
inline const std::span<const std::uint8_t> __torch_shadows_apply{torch_shadows_apply_code};
'@ | Set-Content -LiteralPath 'embed\shaders.h' -Encoding ascii
$compile = {
  param([string]$Exe, [string[]]$Options)
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @Options `
    /I $build /I $root /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" `
    "$PSScriptRoot\tests.cpp" "/Fe:$Exe" /link /OPT:REF /OPT:ICF `
    user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "Ryse torch shadows test compile failed: $Exe" }
}
if ($Step -ne 'score') { & $compile 'ryse_torch_shadows.exe' @('/O2') }
if ($Step -eq 'build') { exit 0 }
# The header's copy stands before the tree's in the include order; its own includes are the tree's.
$header = 'src\games\rysesonofrome\torch_shadows.hpp'
$faults = [ordered]@{
  'brightest_channel' = @('(lamp.colour[0] * 0.2126f) + (lamp.colour[1] * 0.7152f) + (lamp.colour[2] * 0.0722f)', '(std::max)({lamp.colour[0], lamp.colour[1], lamp.colour[2]})')
  'least_1_metre' = @('std::max((x * x) + (y * y) + (z * z), 0.01f)', 'std::max((x * x) + (y * y) + (z * z), 1.f)')
  'behind_as_ahead' = @('std::lerp(BEHIND_CAMERA_PENALTY, 1.f, in_front)', '1.f')
  'buffer_10_metres' = @('BEHIND_CAMERA_BUFFER = 20.f', 'BEHIND_CAMERA_BUFFER = 10.f')
  'forward_turned' = @('(forward_depth + BEHIND_CAMERA_BUFFER)', '(BEHIND_CAMERA_BUFFER - forward_depth)')
}
& $compile 'score.exe' @('/Od')
& '.\score.exe' score
if ($LASTEXITCODE -ne 0) { throw 'Ryse torch shadows: the score failed' }
foreach ($fault in $faults.Keys) {
  New-Item -ItemType Directory -Force -Path (Split-Path -Parent "$build\$fault\$header") | Out-Null
  Write-ChangedText "$root\$header" "$build\$fault\$header" $faults[$fault][0] $faults[$fault][1]
  & $compile "score_$fault.exe" @('/Od', '/I', "$build\$fault", '/I', "$root\src\games\rysesonofrome")
  $printed = @(& ".\score_$fault.exe" score)
  if ($LASTEXITCODE -ne 1) { throw "Ryse torch shadows: the planted fault $fault was not caught (exit $LASTEXITCODE)" }
  "planted $fault`: caught, $($printed -match 'picks of one')"
}
if ($Step -eq 'score') { exit 0 }
}
Set-Location -LiteralPath $build
$arguments = @($root, $Dumps, $Sun, $Packs)
if ($Time) { $arguments += 'time' }
Invoke-OnCard -Exe (Join-Path $build 'ryse_torch_shadows.exe') -Arguments $arguments -Minutes 3 -VramGb 2 -RamGb 2 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Ryse torch shadows test failed' }
