# The hand-over of what the mirrors show to Ray Reconstruction (tests.cpp), on the graphics card under a shared ticket of the maintainer's
# GPU lock where there is one: the test, then its planted faults, each of which must fail at every check it names.
# -Bin: the folder of dxc.exe (the repository's bin; a worktree without one: the main checkout's). -Out: the programs' folder.
# -BuildOnly: the programs only; -RunOnly: the tests with the programs as they are (a build slot is not held while the run waits).
# -Helper <folder>: instead of those the fog and Shine Detail through that folder's renodx-tw-dlaa64.exe (helper.cpp), which needs nvngx_dlssd.dll beside it;
# with a test build of it (rt_recorder_build.h there) Ray Reconstruction's inputs as files too (rr_pictures.hpp), then with each of $wrong, which
# must fail at the line it names. A helper built with RENODX_TW_CONTROL_DEFINES=CONTROL_RR_PICTURES_BEFORE writes what the evaluation was
# meant to get: this script must fail with it.
# -NoLock: the caller holds the card's ticket.
param([string]$Bin = '', [string]$Out = '', [string]$Helper = '', [switch]$BuildOnly, [switch]$RunOnly, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rr_psr') (Split-Path -Leaf $root) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
$programs = @(@{ Name = 'rr_psr'; Define = @(); Line = '' },
              @{ Name = 'rr_psr_water_kept'; Define = @(); Shader = 'MUTANT_WATER_KEPT'; Line = "FAIL the water's third layer, R8G8B8A8_UNORM: " },
              @{ Name = 'rr_psr_water_turned'; Define = @(); Shader = 'MUTANT_WATER_COLOURS_TURNED'; Line = "FAIL the water's third layer, R8G8B8A8_UNORM: " },
              @{ Name = 'rr_psr_water_waves_smooth'; Define = @(); Shader = 'MUTANT_WATER_WAVES_SMOOTH'; Line = "FAIL the water's third layer, R8G8B8A8_UNORM: " },
              @{ Name = 'rr_psr_water_sky_first'; Define = @(); Shader = 'MUTANT_WATER_SKY_FIRST'; Line = 'FAIL a sky in the water, R8G8B8A8_UNORM: ' },
              @{ Name = 'rr_psr_solid_sky_left'; Define = @(); Shader = 'MUTANT_SOLID_SKY_LEFT'; Line = 'FAIL a sky in a mirror on land, R8G8B8A8_UNORM: ', 'FAIL a sky in a mirror on land, R11G11B10_FLOAT: ' },
              @{ Name = 'rr_psr_no_floor'; Define = @(); Shader = 'MUTANT_PSR_NO_FLOOR'; Line = 'FAIL the colour guides in R11G11B10_FLOAT' },
              @{ Name = 'rr_psr_frame_before'; Define = @('/DCONTROL_PSR_FRAME_BEFORE'); Line = 'FAIL the planes after them' },
              @{ Name = 'rr_psr_none_is_a_fault'; Define = @('/DCONTROL_PSR_NONE_IS_A_FAULT'); Line = 'FAIL the planes after them' },
              @{ Name = 'rr_psr_fog_first'; Define = @('/DCONTROL_FOG_FIRST'); Line = "FAIL the fog over the water's shine at .2 left, R11G11B10_FLOAT: ", "FAIL Shine Detail over the water's shine at .2 left, R11G11B10_FLOAT: " },
              @{ Name = 'rr_psr_fog_twice'; Define = @('/DCONTROL_FOG_TWICE'); Line = 'FAIL the fog over what nothing is painted on, R11G11B10_FLOAT: ', 'FAIL Shine Detail over what nothing is painted on, R11G11B10_FLOAT: ' },
              @{ Name = 'rr_psr_fog_needs_paths'; Define = @('/DCONTROL_FOG_NEEDS_PATHS'); Line = 'FAIL a frame without paths, the fog over what nothing is painted on, R11G11B10_FLOAT: ',
                 'FAIL a frame without paths, Shine Detail over what nothing is painted on, R11G11B10_FLOAT: ' },
              @{ Name = 'rr_psr_shine_alpha'; Define = @(); Line = 'FAIL Shine Detail at five roughnesses, R11G11B10_FLOAT: ', 'FAIL Shine Detail at five roughnesses, R8G8B8A8_UNORM: '
                 Old = 't_roughness[id.xy] + 0.1f'; New = 't_roughness[id.xy] * t_roughness[id.xy] + 0.1f' },
              @{ Name = 'rr_psr_shine_no_end'; Define = @(); Line = 'FAIL Shine Detail at five roughnesses, R11G11B10_FLOAT: '
                 Old = 'shine = saturate(shine * ('; New = 'shine = (shine * (' },
              @{ Name = 'rr_psr_shine_end_last'; Define = @(); Line = 'FAIL Shine Detail under the fog over what nothing is painted on, R11G11B10_FLOAT: '
                 Old = 'shine *= left;'; New = 'shine = saturate(specular_albedo[id.xy].rgb * (factored ? 0.15f * pow(1.f / (t_roughness[id.xy] + 0.1f), 1.5f) : 1.f) * left);' },
              @{ Name = 'rr_psr_shine_needs_fog'; Define = @(); Line = 'FAIL Shine Detail at five roughnesses, R11G11B10_FLOAT: ', 'FAIL Shine Detail over what nothing is painted on, R11G11B10_FLOAT: '
                 Old = 'roughness_size.x != 0u;'; New = 'roughness_size.x != 0u && t_sun[uint2(BATTLE_FOG_TEXEL + 2u, 0)].w == BATTLE_FOG_MARK;' })
$last = Join-Path $root 'src\games\twattila\aa_rr_guides_last.cs_5_0.hlsl'
if (-not $RunOnly) {
  # A program's own shader header, before anything else's.
  & (Join-Path $Bin 'fxc.exe') /nologo /T cs_5_0 /E main /O3 /Fh (Join-Path $Out 'addon_last_guides.h') /Vn ADDON_LAST_GUIDES $last | Out-Null
  if ($LASTEXITCODE -ne 0) { throw 'aa_rr_guides_last.cs_5_0.hlsl compile failed (cs_5_0)' }
  foreach ($program in $programs) {
    $made = New-Item -ItemType Directory -Force -Path (Join-Path $Out "$($program.Name)_shader")
    $shader = if ($program.Shader) { '-D', $program.Shader } else { @() }
    & (Join-Path $Bin 'dxc.exe') -nologo -T cs_6_0 -E main -O3 @shader -Fh (Join-Path $made 'rr_psr.h') -Vn RR_PSR (Join-Path $root 'src\games\twattila\dlaa_helper\rr_psr.hlsl') | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "rr_psr.hlsl compile failed ($($program.Name))" }
    $source = $last
    if ($program.Old) {
      # A fault in that shader's text, there once; its include stands beside the original.
      $text = [IO.File]::ReadAllText($last)
      if ($text.Split([string[]]@($program.Old), [StringSplitOptions]::None).Count -ne 2) { throw "$($program.Name): its place is not once in aa_rr_guides_last.cs_5_0.hlsl" }
      $source = Join-Path $made 'aa_rr_guides_last.cs_5_0.hlsl'
      [IO.File]::WriteAllText($source, $text.Replace($program.Old, $program.New))
    }
    & (Join-Path $Bin 'dxc.exe') -nologo -T cs_6_0 -E main -O3 -D RR_LAST_GUIDES_ROOT -I (Split-Path -Parent $last) -Fh (Join-Path $made 'rr_last_guides.h') -Vn RR_LAST_GUIDES $source | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'aa_rr_guides_last.cs_5_0.hlsl compile failed' }
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  foreach ($program in $programs) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX @($program.Define) /I "$Out\$($program.Name)_shader" /I "$root\external\reshade" `
      "$PSScriptRoot\tests.cpp" "/Fe:$($program.Name).exe" "/Fo:$($program.Name).obj" /link d3d12.lib dxgi.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "Mirror guides test compile failed ($($program.Name))" }
  }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $Out /I $root /I "$root\external\reshade" /I "$root\external\frozen\include" `
    /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\helper.cpp" /Fe:fog_guides_helper.exe /Fo:fog_guides_helper.obj /link /OPT:REF /OPT:ICF user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'helper.cpp compile failed' }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if ($Helper -ne '') {
  $there = Join-Path (Resolve-Path -LiteralPath $Helper).Path 'fog_guides_helper.exe'
  Copy-Item -LiteralPath (Join-Path $Out 'fog_guides_helper.exe') -Destination $there -Force
  Invoke-OnCard $there -Minutes 6 -VramGb 3 -RamGb 3 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw 'The fog and Shine Detail through the helper: failed' }
  'MIRROR GUIDES: the fog and Shine Detail through the helper PASS'
  if (Test-Path -LiteralPath (Join-Path (Split-Path $there) 'rt_recorder_build.h')) {
    Invoke-OnCard $there -Arguments pictures -Minutes 6 -VramGb 3 -RamGb 3 -NoLock:$NoLock
    if ($LASTEXITCODE -ne 0) { throw "Ray Reconstruction's pictures: failed" }
    $wrong = @(@('albedos_swapped', 'FAIL picture a, diffuse_albedo: '), @('motion_sign', 'FAIL picture a, its numbers: '))
    foreach ($fault in $wrong) {
      $lines = @(Invoke-OnCard $there -Arguments pictures, $fault[0] -Minutes 6 -VramGb 3 -RamGb 3 -NoLock:$NoLock)
      if ($LASTEXITCODE -eq 0 -or -not @($lines | Where-Object { "$_".StartsWith($fault[1]) }).Count) {
        $lines
        throw "planted fault not seen: $($fault[0])"
      }
      @($lines | Where-Object { "$_".StartsWith('FAIL') })
    }
    "RAY RECONSTRUCTION'S PICTURES: PASS, both wrong inputs seen"
  }
  return
}
foreach ($program in $programs) {
  "=== $($program.Name)"
  $lines = @(Invoke-OnCard (Join-Path $Out "$($program.Name).exe") -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock)
  $code = $LASTEXITCODE
  $lines
  if ($program.Line -eq '') {
    if ($code -ne 0) { throw 'Mirror guides test failed' }
  } else {
    foreach ($line in $program.Line) {
      if ($code -eq 0 -or -not @($lines | Where-Object { "$_".StartsWith($line) }).Count) { throw "planted fault not seen: $($program.Name): $line" }
    }
  }
}
'MIRROR GUIDES: the hand-over, the fog and Shine Detail PASS, all planted faults seen'
$global:LASTEXITCODE = 0  # the last program's was its planted fault's
