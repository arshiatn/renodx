# Troy's and Pharaoh's baked far shadow map under the rays (tests.cpp), on the graphics card. Needs a game's include folder with
# rt_scene.hpp's embedded shaders: -Include, by default build\twtroy.include (the renodx-twtroy build's). The PLANTED FAULTS: this tree's
# headers with one text changed each; Parts: the parts that must fail with it, no other. -NoLock: the caller holds the GPU lock.
# -CompileOnly, then -NoCompile: the programs, then their runs (no build slot held while a run waits for its ticket).
param([string]$Include = '', [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $root 'build\twtroy.include' }
$out = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_far_shadow\$(Split-Path -Leaf $root)"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$faults = @(
  @{ Name = 'far_shadow'; Parts = '' },
  # The finalize as it was, by the shader's slot: s1 left empty after a draw that kept the game's.
  @{ Name = 'by_slot'; Parts = '1'; File = 'sun_replace_maps.hpp'; From = 'if (drawn_state.baked_replaced) {'; To = 'if (drawn_shader.baked_sampler_slot != UINT_MAX) {' },
  # The finalize asks again: the answer may have changed.
  @{ Name = 'asks_again'; Parts = '1'; File = 'sun_replace_maps.hpp'; From = 'if (drawn_state.baked_replaced) {'; To = 'if (drawn_shader.baked_sampler_slot != UINT_MAX && (baked_held == nullptr || baked_held())) {' },
  # Every square's ground taken every frame, as before.
  @{ Name = 'every_square'; Parts = '2'; File = 'rt_core.hpp'; From = 'if (square < runtime.last_ground_square) return;'; To = '' },
  @{ Name = 'any_square'; Parts = '3'; File = 'rt_core.hpp'; From = 'runtime.ground_square == 4'; To = 'runtime.ground_square != 0' },
  @{ Name = 'any_width'; Parts = '3'; File = 'rt_core.hpp'; From = 'runtime.ground_square == 4 && runtime.ground_map_width >= smallest_map'; To = 'runtime.ground_square == 4' },
  @{ Name = 'no_far_trees'; Parts = '3'; File = 'rt_core.hpp'; From = 'campaign_frames.load(std::memory_order_relaxed) != 0 && runtime.settings.far_tree_shadows'; To = 'campaign_frames.load(std::memory_order_relaxed) != 0' }
)
if (-not $NoCompile) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  $headers = Join-Path $root 'src\games\twattila'
  foreach ($fault in $faults) {
    $includes = @('/I', $root, '/I', $headers, '/I', $Include, '/I', "$root\external\reshade", '/I', "$root\external\frozen\include", '/I', "$root\external\Detours\include", '/I', "$root\external\gtl\include")
    $optimise = '/O2'
    if ($fault.File) {
      $header = [IO.File]::ReadAllText((Join-Path $headers $fault.File)).Replace("`r`n", "`n")
      if (([regex]::Matches($header, [regex]::Escape($fault.From))).Count -ne 1) { throw "$($fault.File) has no single '$($fault.From)'" }
      $changed = Join-Path $out "$($fault.Name)\src\games\twattila"
      New-Item -ItemType Directory -Force -Path $changed | Out-Null
      Copy-Item -Path (Join-Path $headers '*.hpp') -Destination $changed -Force
      [IO.File]::WriteAllText((Join-Path $changed $fault.File), $header.Replace($fault.From, $fault.To))
      $includes = @('/I', (Join-Path $out $fault.Name)) + $includes
      $optimise = '/Od'
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc $optimise /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @includes "$PSScriptRoot\tests.cpp" "/Fo:$($fault.Name).obj" "/Fe:$($fault.Name).exe" /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "Far shadow test compile failed ($($fault.Name))" }
  }
}
if ($CompileOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
foreach ($fault in $faults) {
  if ($fault.Parts) { "PLANTED FAULT $($fault.Name) (part $($fault.Parts) must fail):" }
  Invoke-OnCard -Exe (Join-Path $out "$($fault.Name).exe") -Arguments @($fault.Parts | Where-Object { $_ }) -Minutes 2 -VramGb 3 -RamGb 2 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw "Far shadow test failed ($($fault.Name))" }
}
