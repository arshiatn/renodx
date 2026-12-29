# Our shaders for see-through leaves and grass against the game's (tests.cpp has the cells and the bars). amd64, on the card.
# -Step build: the exe, our four shaders, and each planted fault's: one text of one shader changed. -Step run: ours (every bar), then each fault with its
# cell, which must fail (exit 1). Both folders of the games' shaders are only read. The run holds a shared ticket of tools\tw's GPU lock; -NoLock: the
# caller already holds it.
param([ValidateSet('build', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [switch]$NoLock,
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
  @{ Name = 'grass_burnt'; Cell = 'layer'; File = 'see_through_grass.ps_5_0.hlsl'; From = 'LayerOf(alpha, now, before)'; To = 'LayerOf(mixed, now, before)' }
)
if ($Step -eq 'build') {
  $fxc = Join-Path $root 'bin\fxc.exe'
  foreach ($fault in @(@{ Name = 'ours' }) + $Faults) {
    $folder = Join-Path $out $fault.Name
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    Get-ChildItem $source -Filter 'see_through_*.hlsl*' | ForEach-Object {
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
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /MT /O2 /DNOMINMAX "$PSScriptRoot\tests.cpp" '/Fe:see_through.exe' /link d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'compile failed: see_through.exe' }
  exit 0
}
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_see_through (GPU)' -Kind 'shared' -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
}
$bad = @()
try {
  & "$out\see_through.exe" 'all' $GameShaders $TddShaders "$out\ours"
  if ($LASTEXITCODE -ne 0) { $bad += "ours (exit $LASTEXITCODE)" }
  foreach ($fault in $Faults) {
    "FAULT $($fault.Name) (cell $($fault.Cell) must fail):"
    & "$out\see_through.exe" $fault.Cell $GameShaders $TddShaders "$out\$($fault.Name)" | Select-String 'FAIL'
    if ($LASTEXITCODE -ne 1) { $bad += "$($fault.Name) (exit $LASTEXITCODE)" }
  }
  "FAULT wrong_samplers (The Dawnless Days' leaves with the game's numbers; cell layer must fail):"
  & "$out\see_through.exe" 'layer' $GameShaders $TddShaders "$out\ours" 'wrong_samplers' | Select-String 'FAIL'
  if ($LASTEXITCODE -ne 1) { $bad += "wrong_samplers (exit $LASTEXITCODE)" }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($bad.Count) { "FAILED: $($bad -join ', ')"; exit 1 }
"ALL PASSED: every bar, and each of the $($Faults.Count + 1) planted faults caught"
exit 0
