# R-1994 A1's kept G-buffer and trace-point guides (tests.cpp: its bars K1-K4, T2-T5 (T3b, T3c), G1, G2, L1-L3, E1, E3, N1, S1, S2, R1; R1's and E3's static bars here).
# Builds tests.cpp twice:
# against this tree (TW_TRACE_GUIDES_NEW: every part; then once more in "control" mode, C5) and against -Base, the base's
# src folders (git archive of R-1994 A1's base: src\games\twattila, src\utils, src\shaders, src\mods), part T5 alone.
# T5: the new build's "T5 frame k" lines equal the base's (Ray-Traced AO off: the bytes as before); C5: the control
# run's frame 3 line differs from the base's and its other five equal (else T5 does not discriminate: FAIL).
# And once with RENODX_TW_SKIN_STENCIL, Rome II's and Thrones' form of the host code (material_id.hpp), over Thrones' own
# aa_rr_guides: every bar but N1, T5's lines not compared.
# -Mutants: each mutant applied to a mirror of this tree's src folders in the test folder (the worktree is never
# written), built and run: it must fail with a FAIL line naming one of its Kills bars, else NOT KILLED; one that does
# not build is BUILD FAILED; either fails the run. -Only M1,M2,...: those alone.
# Needs a twattila build's include folder (-Include, by default build\twattila.include). The programs in -OutDir (by
# default the maintainer's excluded folder tools\tw\testbin\tw_trace_guides\<worktree>). On the GPU at 3840 x 2160, each run
# under its own shared ticket of tools\tw's GPU lock (3 GB VRAM, 3 GB RAM); -NoLock: the caller holds it.
# Each build goes through tools\tw's build queue (lab\build_lock.py: one build on the PC at a time; at once inside a
# queue hold) and holds no ticket.
# -Step build: the bars without the card and every program, the mutants' too; -Step run: those programs on the card, nothing is built
# (no ticket waits for the build queue); -Step all: both.
param([string]$Base = '', [string]$Include = '', [string]$OutDir = '', [string]$Lock = '', [switch]$NoLock,
      [switch]$Mutants, [string[]]$Only = @(), [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Base -eq '') { $Base = Join-Path $tools 'testbin\scratch\coord_1218\r1994_a1\base_src' }
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_trace_guides') (Split-Path -Leaf $repairRoot) }
$external = Join-Path $repairRoot 'external'
foreach ($path in @((Join-Path $Base 'src\games\twattila\anti_aliasing.hpp'), (Join-Path $Include 'embed\shaders.h'))) {
  if (-not (Test-Path -LiteralPath $path)) { throw "missing $path" }
}
# R1's static bar (R-1994 H1 read MUST-1): rt_core.hpp sets RT_SCENE_AO_GUIDES on one line, with Half, the rays' AO that spreads round them, NRD, Built-in's soft sun, the torches' tiles or the sun through cloth (a host that
# writes the guides at the trace or before it) and this frame's guides.
$core = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\rt_core.hpp'))
$flagLines = @([regex]::Matches($core, '(?m)^.*RT_SCENE_AO_GUIDES.*$') | ForEach-Object { $_.Value })
$flagForm = '((runtime.settings.ambient_half || AoTakesNormal(runtime.settings, reconstructed) || nrd || built_in_soft_sun || torches_from_tiles || runtime.settings.sun_through_sheets) && (host.trace_guides != nullptr || host.guides_before_trace) && host.guides_written()) ? dlaa_bridge::RT_SCENE_AO_GUIDES : 0u'
if ($flagLines.Count -ne 1 -or -not $flagLines[0].Contains($flagForm)) { throw "R1 static bar: rt_core.hpp's RT_SCENE_AO_GUIDES lines $($flagLines.Count) (want 1: $flagForm)" }
'R1 static bar: ok'
# E3's: the exposure meter's own hook in both games asks for the rewrite, before anything of its two rows.
foreach ($meter in @(@('twwarhammer', '0x96BCFCBB'), @('twwarhammer2', '0xA50883CE'))) {
  $addon = [IO.File]::ReadAllText((Join-Path $repairRoot "src\games\$($meter[0])\addon.cpp"))
  $hook = [regex]::Match($addon, "(?s)custom_shaders\[$($meter[1])\]\.on_draw = \[\]\(auto\* cmd_list\) \{(.*?)IsModdedAutoExposureEnabled")
  if (-not $hook.Success -or -not $hook.Groups[1].Value.Contains('twattila::anti_aliasing::RewriteReconstructionGuides(native);')) { throw "E3 static bar: $($meter[0])'s exposure meter does not write the guides again" }
}
'E3 static bar: ok'

$buildLock = Join-Path $tools 'lab\build_lock.py'
if (-not (Test-Path -LiteralPath $buildLock)) { throw "missing $buildLock" }

$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir

# `$Root`: the src folders' root first (its src\games\twattila\anti_aliasing.hpp), then this tree (the test's headers).
# `$Embed`: a folder whose embed\shaders.h goes before the add-on's (Write-Embed). `$Skin`: Rome II's and Thrones' form.
function Build-Test([string]$Root, [string]$Exe, [bool]$New, [string]$Embed = $Root, [bool]$Skin = $false) {
  $define = @(if ($New) { '/DTW_TRACE_GUIDES_NEW=1' } else { '/DTW_TRACE_GUIDES_BASE=1' })
  if ($Skin) { $define += '/DRENODX_TW_SKIN_STENCIL=1' }
  & python -I -B $buildLock run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 $define -Wno-deprecated-declarations /I $Embed /I $Root /I $repairRoot /I $Include /I "$external\reshade" `
    /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$Exe" `
    /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib `
    d3dcompiler.lib dxguid.lib | Out-Host
  return $LASTEXITCODE
}

# $Folder\embed\shaders.h: the add-on's embedded shaders with $Shader, compiled from $Source, before them: its own header then sees
# its guard set. False: it did not compile.
function Write-Embed([string]$Folder, [string]$Shader, [string]$Source) {
  $embed = Join-Path $Folder 'embed'
  New-Item -ItemType Directory -Force -Path $embed | Out-Null
  & (Join-Path $repairRoot 'bin\fxc.exe') /nologo /T cs_5_0 /E main /O3 /Fo "$embed\$Shader.cso" $Source | Out-Host
  if ($LASTEXITCODE -ne 0) { return $false }
  [IO.File]::WriteAllText((Join-Path $embed 'shaders.h'), @"
#pragma once
#include <cstdint>
#include <span>
#define __${Shader}_EMBED_FILE
inline constexpr std::uint8_t __${Shader}_base[] = { $([IO.File]::ReadAllBytes("$embed\$Shader.cso") -join ',') };
inline constexpr std::span<const std::uint8_t> __${Shader}{__${Shader}_base};
#include "$($Include.Replace('\', '/'))/embed/shaders.h"
"@)
  return $true
}

# A program's run: its output lines (also shown) and exit code.
function Invoke-Test([string]$Exe, [string[]]$Arguments) {
  $record = $null
  if (-not $NoLock) { $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_trace_guides (GPU)' -Kind shared -NeedVramGb 3 -NeedRamGb 3 -SettleS 0 -Lock $Lock }
  try {
    $lines = @(& $Exe @Arguments 2>&1 | ForEach-Object { "$_" })
    $code = $LASTEXITCODE
  } finally {
    if ($record) { Exit-GpuLock -Record $record -Lock $Lock | Out-Host }
  }
  $lines | Out-Host
  return @{ Lines = $lines; Code = $code }
}

$newExe = Join-Path $OutDir 'trace_guides.exe'
$baseExe = Join-Path $OutDir 'trace_guides_base.exe'
$skinExe = Join-Path $OutDir 'trace_guides_skin.exe'
$skinRoot = Join-Path $OutDir 'skin'
if ($Step -ne 'run') {
  Get-ChildItem -LiteralPath $OutDir -Filter 'trace_guides*.exe' | Remove-Item -Force  # what does not build now is not run from before
  if ((Build-Test $repairRoot $newExe $true) -ne 0) { throw 'tests.cpp did not build (this tree)' }
  if ((Build-Test $Base $baseExe $false) -ne 0) { throw 'tests.cpp did not build (the base)' }
  $skinShader = Join-Path $repairRoot 'src\games\twthronesofbritannia\aa_rr_guides.cs_5_0.hlsl'
  if (-not (Write-Embed $skinRoot 'aa_rr_guides' $skinShader)) { throw "Thrones' aa_rr_guides did not compile" }
  if ((Build-Test $repairRoot $skinExe $true $skinRoot $true) -ne 0) { throw 'tests.cpp did not build (RENODX_TW_SKIN_STENCIL)' }
}

# The mutants: file under src\games\twattila, the text replaced (exactly once), its replacement, the bars meant to kill it.
$mutantList = @(
  @{ Name = 'M1'; File = 'anti_aliasing.hpp'; Kills = 'K2'
     Old = '    if (!is_main_view || desc.SampleDesc.Count != 1) return {};'
     New = '    if (!is_main_view || desc.SampleDesc.Count != 1 || !temporal) return {};' },
  @{ Name = 'M2'; File = 'anti_aliasing.hpp'; Kills = 'T4'
     Old = '|| objects.sun_guides_frame == runtime.frame || !objects.rr_guides || !bridge.guides) {'
     New = '|| objects.guides_frame == runtime.frame || !objects.rr_guides || !bridge.guides) {' },
  @{ Name = 'M3'; File = 'anti_aliasing.hpp'; Kills = 'T3'; Old = '  if (!same_view && !from_copy) {'; New = '  if (false) {' },
  @{ Name = 'M4'; File = 'anti_aliasing.hpp'; Kills = 'T3'
     Old = "  internal::depth_copy.store(0, std::memory_order_relaxed);`n  // What ran last frame:"; New = '  // What ran last frame:' },
  @{ Name = 'M5'; File = 'dlaa_bridge.hpp'; Kills = 'R1'; Old = "    shared->rt_di_flags = request.di_flags;`n"
     New = "    shared->rt_di_flags = request.di_flags;`n    shared->rt_guides = 0;`n" },
  @{ Name = 'M6'; File = 'anti_aliasing.hpp'; Kills = 'K4 T2'; Old = '  if (runtime.gbuffer_frame + 1 != runtime.frame) {'; New = '  if (true) {' },
  @{ Name = 'M7'; File = 'anti_aliasing.hpp'; Kills = 'G1'
     Old = '  WriteGuides(native, {control_view.Get(), runtime.guides_gbuffer[1].Get()'
     New = '  WriteGuides(native, {runtime.guides_gbuffer[0].Get(), runtime.guides_gbuffer[1].Get()' },
  # The A1 + H1 Opus check's M2: the same view only after this frame's keep (A1's first form); the sun light draws'
  # write skipped after a trace before the keep.
  @{ Name = 'M8'; File = 'anti_aliasing.hpp'; Kills = 'T3c'
     Old = 'const bool same_view = runtime.gbuffer_frame + 1 >= runtime.frame && depth_texture == kept;'
     New = 'const bool same_view = runtime.gbuffer_frame == runtime.frame && depth_texture == kept;' },
  @{ Name = 'M9'; File = 'anti_aliasing.hpp'; Kills = 'T3c'; Old = '  if (same_view && kept_this_frame) {'; New = '  if (same_view) {' },
  # The stencil read while the game has it as its target; the sun light draws' stencil at the reflection pass, before its water.
  @{ Name = 'M10'; File = 'anti_aliasing.hpp'; Kills = 'L1'; Old = "  const OutputsOff outputs_off(native);`n  std::array<ID3D11ShaderResourceView*, MODEL_VIEWS> game_model_views = {};"
     New = '  std::array<ID3D11ShaderResourceView*, MODEL_VIEWS> game_model_views = {};' },
  @{ Name = 'M11'; File = 'anti_aliasing.hpp'; Kills = 'L3'
     Old = '      material_id::Stencil(runtime.objects.device.Get(), runtime.guides_gbuffer[3].Get()),'
     New = @'
[&]() -> ID3D11ShaderResourceView* {
  static ComPtr<ID3D11Texture2D> first;
  static ComPtr<ID3D11ShaderResourceView> first_view;
  if (ID3D11ShaderResourceView* const now = material_id::Stencil(runtime.objects.device.Get(), runtime.guides_gbuffer[3].Get());
      runtime.objects.sun_guides_frame != runtime.frame) {
    D3D11_TEXTURE2D_DESC desc = {};
    material_id::state.depth->GetDesc(&desc);
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
    now->GetDesc(&view_desc);
    runtime.objects.device->CreateTexture2D(&desc, nullptr, first.ReleaseAndGetAddressOf());
    native->CopyResource(first.Get(), material_id::state.depth.Get());
    runtime.objects.device->CreateShaderResourceView(first.Get(), &view_desc, first_view.ReleaseAndGetAddressOf());
  }
  return first_view.Get();
}(),
'@ },
  # The lighting models at the sun draw with anti_aliasing's own device, which the first 3D frame has not got yet.
  @{ Name = 'M12'; File = 'anti_aliasing.hpp'; Kills = 'N1'; Old = 'material_id::Write(native, device.Get(), '
     New = 'material_id::Write(native, runtime.objects.device.Get(), ' },
  # The mark left bound after its draw: the next solid is a plant.
  @{ Name = 'M13'; File = 'material_id.hpp'; Kills = 'S1'; Old = 'marked_reference & ~MARK_SHEET'; New = 'marked_reference' },
  # Without the grass' own 0x40, which a sheet's mark holds too: the grass' reference comes back as 1.
  @{ Name = 'M13b'; File = 'material_id.hpp'; Kills = 'S1'; Old = '& MARK_SHEET));'; New = '& 0x30));' },
  # A branch's mark over the grass' own 0x40: a sheet's.
  @{ Name = 'M13c'; File = 'material_id.hpp'; Kills = 'S1'; Old = '((mark == MARK_STRAND_ONE_SIDED) ? (reference & ~(MARK_SHEET ^ mark)) : reference) | mark'; New = 'reference | mark' },
  # A mark in the four bits the game's reflections ask for 1.
  @{ Name = 'M14'; File = 'material_id.hpp'; Kills = 'S1'; Old = 'constexpr UINT MARK_UNIT = 0x20;'; New = 'constexpr UINT MARK_UNIT = 0x28;' },
  # A flag's mark on every draw of its shader; and on none out of a written buffer.
  @{ Name = 'M14b'; File = 'material_id.hpp'; Kills = 'S2'; Old = 'if (buffer.Usage != D3D11_USAGE_DYNAMIC) return {};'; New = '' },
  @{ Name = 'M14c'; File = 'material_id.hpp'; Kills = 'S1'; Old = 'if (buffer.Usage != D3D11_USAGE_DYNAMIC) return {};'; New = 'if (buffer.Usage == D3D11_USAGE_DYNAMIC) return {};' },
  # The guides without the skin bit: the sun's rays then skip skin turned away. Shader: the build that is made anew of the changed text.
  @{ Name = 'M15'; File = 'aa_rr_guides.cs_5_0.hlsl'; Kills = 'L1 S1'; Shader = 'aa_rr_guides_models'; Old = ' + (sun_lit_skin ? GUIDE_LIT_BEHIND : 0.f)'; New = '' },
  # All skin marked, that without light too; and the guides without the sun.
  @{ Name = 'M16'; File = 'aa_rr_guides.cs_5_0.hlsl'; Kills = 'L1'; Shader = 'aa_rr_guides_models'; Old = 'g_camera_position, 1.f) > 0.f;'; New = 'g_camera_position, 1.f) >= 0.f;' },
  @{ Name = 'M17'; File = 'anti_aliasing.hpp'; Kills = 'L1'; Old = ', dlaa_bridge::bridge.rt_sun.srv.Get()};'; New = ', nullptr};' },
  # The guides over the whole display; its digests too.
  @{ Name = 'M18'; File = 'anti_aliasing.hpp'; Kills = 'G2'
     Old = "  native->Dispatch((runtime.render_width + 7) / 8, (runtime.render_height + 7) / 8, 1);`n  native->CSSetShader(game_shader.Get(), nullptr, 0);`n  native->CSSetConstantBuffers(0, CONSTANTS"
     New = "  native->Dispatch((bridge.width + 7) / 8, (bridge.height + 7) / 8, 1);`n  native->CSSetShader(game_shader.Get(), nullptr, 0);`n  native->CSSetConstantBuffers(0, CONSTANTS" },
  @{ Name = 'M19'; File = 'anti_aliasing.hpp'; Kills = 'G2'; Old = 'const UINT rows = std::min(desc.Height, runtime.render_height);'; New = 'const UINT rows = desc.Height;' },
  # A branch or a unit marked for Back-Face Rejection; a sail whose unit's row came first left without its cloth's mark.
  @{ Name = 'M20'; File = 'material_id.hpp'; Kills = 'S3'; Old = '  if (wanted == MARKS_BACKFACE && mark != MARK_STRAND) return {};'; New = '' },
  @{ Name = 'M21'; File = 'material_id.hpp'; Kills = 'S1 S3'; Old = '(reference & mark) == mark'; New = '(reference & mark) != 0' },
  # A ship's inside (255) taken for skin; and for a plant.
  @{ Name = 'M22'; File = 'aa_rr_guides.cs_5_0.hlsl'; Kills = 'L1'; Shader = 'aa_rr_guides_models'; Old = 'skin = model == 3u;'; New = 'skin = (model & 3u) == 3u;' },
  @{ Name = 'M23'; File = 'material_id.hlsli'; Kills = 'L1'; Shader = 'aa_rr_guides_models'; Old = '  if ((stencil & 0x0Cu) != 0u) return 0.f;'; New = '' },
  # Inside a ship's body: skin written again by a stencil one less; and its mask read as water.
  @{ Name = 'M24'; File = 'anti_aliasing.hpp'; Kills = 'L3'; Old = '    late_layers = WATER_ALONE;'; New = '    late_layers = 0;' },
  @{ Name = 'M25'; File = 'aa_rr_guides.cs_5_0.hlsl'; Kills = 'L3'; Shader = 'aa_rr_guides_models'; Old = 'model <= 1u'; New = '!skin' },
  # What glows: Ray Reconstruction's own guide not bound; bound for G-1's scratch textures too.
  @{ Name = 'M26'; File = 'anti_aliasing.hpp'; Kills = 'E1'; Old = '    guides[6] = bridge.rr_diffuse_albedo.uav.Get();'; New = '' },
  @{ Name = 'M27'; File = 'anti_aliasing.hpp'; Kills = 'E1'
     Old = "  } else if (drawn_depth == nullptr && bridge.rr_diffuse_albedo.uav) {`n"; New = "  }`n  if (drawn_depth == nullptr && bridge.rr_diffuse_albedo.uav) {`n" },
  # Rome II's and Thrones' form: no stencil bound, no sun bound, the old depth texture held.
  @{ Name = 'M28'; File = 'anti_aliasing.hpp'; Kills = 'L1'; Skin = $true
     Old = '      material_id::Stencil(runtime.objects.device.Get(), runtime.guides_gbuffer[3].Get()),'; New = '      nullptr,' },
  @{ Name = 'M29'; File = 'anti_aliasing.hpp'; Kills = 'L1'; Skin = $true; Old = ', dlaa_bridge::bridge.rt_sun.srv.Get()};'; New = ', nullptr};' },
  @{ Name = 'M30'; File = 'anti_aliasing.hpp'; Kills = 'K4'; Skin = $true
     Old = "    material_id::state = {};  // else a resize's old depth texture stays held`n"; New = '' },
  # Warhammer I and II's water: not written again; without the wait for the helper's reads; without Ray Reconstruction too.
  @{ Name = 'M31'; File = 'anti_aliasing.hpp'; Kills = 'E3'; Old = "    if (!internal::runtime.settings.ray_reconstruction) return;`n  }`n  RewriteSunGuides(native);`n"; New = "  }`n" },
  @{ Name = 'M32'; File = 'anti_aliasing.hpp'; Kills = 'E3b'
     Old = "  dlaa_bridge::BeforeSharedWrites(native);`n  internal::WriteGuides(native, {runtime.guides_gbuffer[0].Get()"; New = '  internal::WriteGuides(native, {runtime.guides_gbuffer[0].Get()' },
  @{ Name = 'M33'; File = 'anti_aliasing.hpp'; Kills = 'E3'; Old = "    if (!internal::runtime.settings.ray_reconstruction) return;`n  }`n  RewriteSunGuides"; New = "  }`n  RewriteSunGuides" }
)
if ($Only) { $Only = Get-PartNames $Only $mutantList.Name }

$failed = @()
if ($Mutants -and $Step -ne 'run') {
  $mirror = Join-Path $OutDir 'mutant_src'
  foreach ($mutant in $mutantList) {
    if ($Only -and $Only -notcontains $mutant.Name) { continue }
    foreach ($folder in 'games\twattila', 'utils', 'shaders', 'mods') {
      & robocopy (Join-Path $repairRoot "src\$folder") (Join-Path $mirror "src\$folder") /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
      if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
    }
    $file = Join-Path $mirror "src\games\twattila\$($mutant.File)"
    $text = [IO.File]::ReadAllText($file)
    $old, $new = $mutant.Old, $mutant.New
    if (-not $text.Contains($old) -and $text.Contains($old.Replace("`n", "`r`n"))) { $old, $new = $old.Replace("`n", "`r`n"), $new.Replace("`n", "`r`n") }
    if (([regex]::Matches($text, [regex]::Escape($old))).Count -ne 1) { $failed += "$($mutant.Name): its text is not there exactly once"; continue }
    [IO.File]::WriteAllText($file, $text.Replace($old, $new))
    $embed = Join-Path $mirror 'embed'
    if (Test-Path -LiteralPath $embed) { Remove-Item -LiteralPath $embed -Recurse -Force -Confirm:$false }
    if ($mutant.Shader -and -not (Write-Embed $mirror $mutant.Shader (Join-Path $mirror "src\games\twattila\$($mutant.Shader).cs_5_0.hlsl"))) {
      $failed += "$($mutant.Name): its shader did not compile"
      continue
    }
    $exe = Join-Path $OutDir "trace_guides_$($mutant.Name).exe"
    if ((Build-Test $mirror $exe $true $(if ($mutant.Skin) { $skinRoot } else { $mirror }) ([bool]$mutant.Skin)) -ne 0) { $failed += "$($mutant.Name): BUILD FAILED" }
  }
}
if ($Step -eq 'build') {
  if ($failed.Count) {
    $failed | ForEach-Object { "FAIL $_" }
    throw 'TRACE GUIDES: a mutant did not build'
  }
  'TRACE GUIDES: built'
  exit 0
}

$lockModule = Join-Path $tools 'lab\GpuLock.psm1'
if ($NoLock) {
  'The GPU runs under the caller''s lock (-NoLock).'
} else {
  Import-Module $lockModule -Force
}
$new = Invoke-Test $newExe @()
$controlRun = Invoke-Test $newExe @('control')
$baseRun = Invoke-Test $baseExe @()
$skinRun = Invoke-Test $skinExe @()
if ($new.Code -ne 0) { $failed += "this tree's run: exit $($new.Code)" }
if ($controlRun.Code -ne 0) { $failed += "the control run: exit $($controlRun.Code)" }
if ($baseRun.Code -ne 0) { $failed += "the base's run: exit $($baseRun.Code)" }
if ($skinRun.Code -ne 0) { $failed += "the run of Rome II's and Thrones' form: exit $($skinRun.Code)" }
$t5 = { param($run) @($run.Lines | Where-Object { $_ -match '^T5 frame \d' }) }
$newT5, $controlT5, $baseT5 = (& $t5 $new), (& $t5 $controlRun), (& $t5 $baseRun)
if ($baseT5.Count -ne 6 -or $newT5.Count -ne 6 -or $controlT5.Count -ne 6) {
  $failed += "T5 lines: new $($newT5.Count), control $($controlT5.Count), base $($baseT5.Count) (want 6 each)"
} else {
  $equal = @(0..5 | Where-Object { $newT5[$_] -eq $baseT5[$_] }).Count
  $controlEqual = @(0..5 | Where-Object { $controlT5[$_] -eq $baseT5[$_] })
  "T5: $equal of 6 lines equal to the base's; C5: lines equal to the base's: $(($controlEqual | ForEach-Object { $_ + 1 }) -join ', ')"
  if ($equal -ne 6) { $failed += 'T5: the off path differs from the base' }
  if ($controlEqual.Count -ne 5 -or $controlEqual -contains 2) { $failed += 'C5: the control does not discriminate' }
}

if ($Mutants) {
  foreach ($mutant in $mutantList) {
    if ($Only -and $Only -notcontains $mutant.Name) { continue }
    $exe = Join-Path $OutDir "trace_guides_$($mutant.Name).exe"
    if (-not (Test-Path -LiteralPath $exe)) {
      if ($Step -eq 'run') { $failed += "$($mutant.Name): BUILD FAILED (no program)" }  # else the build has said why
      continue
    }
    $run = Invoke-Test $exe @()
    $kills = @($mutant.Kills -split ' ')
    $killed = @($run.Lines | Where-Object { $_ -match '^FAIL (\S+) line' -and $kills -contains $Matches[1] }).Count
    if ($run.Code -eq 0 -or $killed -eq 0) { $failed += "$($mutant.Name): NOT KILLED (by $($mutant.Kills))" } else { "$($mutant.Name): killed by $($mutant.Kills)" }
  }
}
if ($failed.Count) {
  $failed | ForEach-Object { "FAIL $_" }
  throw 'TRACE GUIDES: failed'
}
'TRACE GUIDES: ALL PASSED (this tree, the control, the base, the form of Rome II and Thrones; T5 equal, C5 discriminates)'
exit 0  # the last planted fault ended its program with an error, as it must
