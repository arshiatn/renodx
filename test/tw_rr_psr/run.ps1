# The hand-over of what the mirrors show to Ray Reconstruction (tests.cpp), on the graphics card under a shared ticket of the maintainer's
# GPU lock where there is one: the test, then its six planted faults, each of which must fail at the check it names.
# -Bin: the folder of dxc.exe (the repository's bin; a worktree without one: the main checkout's). -Out: the programs' folder.
# -BuildOnly: the programs only; -RunOnly: the tests with the programs as they are (a build slot is not held while the run waits).
param([string]$Bin = '', [string]$Out = '', [switch]$BuildOnly, [switch]$RunOnly)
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
              @{ Name = 'rr_psr_water_sky_first'; Define = @(); Shader = 'MUTANT_WATER_SKY_FIRST'; Line = 'FAIL a sky in the water, R8G8B8A8_UNORM: ' },
              @{ Name = 'rr_psr_no_floor'; Define = @(); Shader = 'MUTANT_PSR_NO_FLOOR'; Line = 'FAIL the colour guides in R11G11B10_FLOAT' },
              @{ Name = 'rr_psr_frame_before'; Define = @('/DCONTROL_PSR_FRAME_BEFORE'); Line = 'FAIL the planes after them' },
              @{ Name = 'rr_psr_none_is_a_fault'; Define = @('/DCONTROL_PSR_NONE_IS_A_FAULT'); Line = 'FAIL the planes after them' })
if (-not $RunOnly) {
  # A program's own shader header, before anything else's.
  foreach ($program in $programs) {
    $made = New-Item -ItemType Directory -Force -Path (Join-Path $Out "$($program.Name)_shader")
    $shader = if ($program.Shader) { '-D', $program.Shader } else { @() }
    & (Join-Path $Bin 'dxc.exe') -nologo -T cs_6_0 -E main -O3 @shader -Fh (Join-Path $made 'rr_psr.h') -Vn RR_PSR (Join-Path $root 'src\games\twattila\dlaa_helper\rr_psr.hlsl') | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "rr_psr.hlsl compile failed ($($program.Name))" }
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  foreach ($program in $programs) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX @($program.Define) /I "$Out\$($program.Name)_shader" /I "$root\external\reshade" `
      "$PSScriptRoot\tests.cpp" "/Fe:$($program.Name).exe" "/Fo:$($program.Name).obj" /link d3d12.lib dxgi.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "Mirror guides test compile failed ($($program.Name))" }
  }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
foreach ($program in $programs) {
  "=== $($program.Name)"
  $lines = @(Invoke-OnCard (Join-Path $Out "$($program.Name).exe") -Minutes 2 -VramGb 1 -RamGb 1)
  $code = $LASTEXITCODE
  $lines
  if ($program.Line -eq '') {
    if ($code -ne 0) { throw 'Mirror guides test failed' }
  } elseif ($code -eq 0 -or -not @($lines | Where-Object { "$_".StartsWith($program.Line) }).Count) {
    throw "planted fault not seen: $($program.Name)"
  }
}
'MIRROR GUIDES: the hand-over PASS, all six planted faults seen'
$global:LASTEXITCODE = 0  # the last program's was its planted fault's
