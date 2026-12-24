# Sharper Ground (tests.cpp): the ground's layer boxes with the new mix left out against the game's shader, and with it against the
# published formula, on the graphics card only, with the planted faults.
# -GameShaders / -ModShaders: the .cso folders of the vanilla and the TDD packs (only read). -OutDir: where the test is built and
# run (ATN's antivirus-excluded test folder). -Step build: the build queue's part (build_lock.py run -- ... -Step build), -Step run:
# the run of what it made. The run holds a shared ticket of tools/tw's GPU lock; -NoLock: the caller holds it.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$ModShaders = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs\twattila_tdd\cso'),
      [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$game = Join-Path $repoRoot 'src\games\twattila'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  function Invoke-Fxc([string]$To, [string]$From, [string]$Target, [string]$Entry, [string[]]$Defines) {
    & fxc.exe /nologo /T $Target /E $Entry /O3 @Defines /Fo $To $From
    if ($LASTEXITCODE -ne 0) { throw "$To did not compile" }
  }
  Invoke-Fxc 'vs.cso' "$PSScriptRoot\passes.hlsl" 'vs_5_0' 'vs_main' @()
  Invoke-Fxc 'read_color.cso' "$PSScriptRoot\passes.hlsl" 'ps_5_0' 'read_color_main' @()
  Invoke-Fxc 'read_normal.cso' "$PSScriptRoot\passes.hlsl" 'ps_5_0' 'read_normal_main' @()
  $sources = 'ground_blend00_0x60A41D54.ps_5_0.hlsl', 'ground_blend01_0x9AE10D4F.ps_5_0.hlsl'
  foreach ($source in $sources) {
    $hash = $source.Substring($source.IndexOf('0x') + 2, 8)
    Invoke-Fxc "new_$hash.cso" "$game\shaders\$source" 'ps_5_0' 'main' @()
    Invoke-Fxc "off_$hash.cso" "$game\shaders\$source" 'ps_5_0' 'main' @('/DGROUND_BLEND_GAME=1')
  }
  Invoke-Fxc 'levels.cso' "$game\shaders\$($sources[0])" 'ps_5_0' 'main' @('/DGROUND_BLEND_TEST_LEVELS=1')
  # The planted faults, in the blend's file or in the shader's (Main): each text must be there once. Game: with the new mix left out.
  $faults = @(
    @{ Name = 'each_weight_alone'; Blend = @(, @('(powers[band - 1u][picture][layer] / power_sums[band - 1u])', 'saturate((weights[picture][layer] / weight_sum - 0.5f) * exp2(max(5.f - band - ground_level, 0.f)) + 0.5f)')) },
    @{ Name = 'no_finest_mip'; Blend = @(, @('max(levels + read_bias, 0.f)', '(levels + read_bias)')) },
    @{ Name = 'lod_for_level'; Blend = @(, @('exp2(level - size_step[layer] - levels[layer])', 'exp2(level - size_step[layer] - levels[layer] - read_bias)')) },
    @{ Name = 'normal_as_color'; Main = @(, @('normal_levels, 0.f, true', 'normal_levels, COLOR_READ_BIAS, true')) },
    @{ Name = 'normal_by_color_sampler'; Main = @(, @('BlendGround(t_normal_array, s_normal_array_s', 'BlendGround(t_normal_array, s_diffuse_array_s')) },
    @{ Name = 'no_sum'; Blend = @(, @('blended = weight_sum * clamp(', 'blended = clamp(')) },
    @{ Name = 'level_by_number'; Blend = @(@('pictures.SampleGrad(', 'pictures.SampleLevel('), @('layers.uv_ddx[layer] * scale, layers.uv_ddy[layer] * scale)', 'level - size_step[layer])')) },
    @{ Name = 'query_3_off'; Levels = $true; Blend = @(, @('layers.uv[layer]), GROUND_LEAST_LEVEL);', 'layers.uv[layer]), GROUND_LEAST_LEVEL) + 3.f;')) },
    @{ Name = 'own_power'; Blend = @(@('if (band == last_sharp) {', 'if (true) {'), @('const float exponent = exp2(GROUND_BANDS - ground_level - band);', 'const float4 exponent = exp2(max(GROUND_BANDS - finest - size_step - band, 0.f));')) },
    @{ Name = 'late_places'; Levels = $true; Main = @(, @('layers.uv[i] = world.xz / layers.size[i];', 'layers.uv[i] = has_weight[i] * (world.xz / layers.size[i]);')) },
    @{ Name = 'no_size_step'; Blend = @(, @('const float4 size_step = GroundSizeSteps(layers.size);', 'const float4 size_step = 0.f;')) },
    @{ Name = 'no_climate'; Game = $true; Main = @(, @('g_climate_change_index * g_array_section_sizes.x', '0.f')) },
    @{ Name = 'short_hole_loop'; Main = @(, @('level < 11.f', 'level < 9.f')) },
    @{ Name = 'no_hole_loop'; Main = @(, @('level < 11.f', 'level < 0.f')) })
  foreach ($fault in $faults) {
    $folder = Join-Path $OutDir "planted\$($fault.Name)"
    New-Item -ItemType Directory -Force -Path "$folder\shaders" | Out-Null
    foreach ($file in @{ Path = 'ground_blend.hlsli'; Changes = $fault.Blend }, @{ Path = "shaders\$($sources[0])"; Changes = $fault.Main }) {
      $text = [IO.File]::ReadAllText((Join-Path $game $file.Path)).Replace("`r`n", "`n")
      foreach ($change in $file.Changes) {
        if ($text.Split(@($change[0]), [StringSplitOptions]::None).Count -ne 2) { throw "Planted fault $($fault.Name): its text is not there once" }
        $text = $text.Replace($change[0], $change[1])
      }
      [IO.File]::WriteAllText((Join-Path $folder $file.Path), $text)
    }
    Invoke-Fxc "fault_$($fault.Name).cso" "$folder\shaders\$($sources[0])" 'ps_5_0' 'main' @(if ($fault.Game) { '/DGROUND_BLEND_GAME=1' })
    if ($fault.Levels) { Invoke-Fxc "fault_$($fault.Name)_levels.cso" "$folder\shaders\$($sources[0])" 'ps_5_0' 'main' @('/DGROUND_BLEND_TEST_LEVELS=1') }
  }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:ground_blend.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'The ground blend test did not compile' }
  if ($Step -eq 'build') { exit 0 }
}
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ground_blend (GPU), under 1 min' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 3
}
try {
  & (Join-Path $OutDir 'ground_blend.exe') (Join-Path $GameShaders '0x60A41D54.ps_4_0.cso') (Join-Path $ModShaders '0x9AE10D4F.ps_4_0.cso') $OutDir | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'The ground blend test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record | Out-Null }
}
