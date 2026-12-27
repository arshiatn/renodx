# The textures that several of NRD's denoisers hold together (tests.cpp): NVIDIA's NRD (build\downloads\nrd\NRD_8f54396, as build.ps1's) through
# dlaa_helper/nrd_d3d12.hpp, under D3D12's debug layer; then each of $mutants, a changed copy of the header, and each of $faults, the caller's
# wiring or what the test itself makes alike, must fail in the row they name. None can hang the card: a list the debug layer says something against is not executed, the others read and
# write textures of the test's own. amd64.
# The runs hold a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it). Never on WARP.
# -CompileOnly / -NoCompile: the programs alone (inside build_lock), then the runs. -NoMutants: the header as it is only.
# -Out: the folder of the programs.
param([string]$Bin = '', [string]$Nrd = '', [string]$Lock = '', [string]$Out = '', [switch]$NoLock, [switch]$NoMutants, [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$helper = Join-Path $root 'src\games\twattila\dlaa_helper'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Nrd -eq '') { $Nrd = Join-Path $root 'build\downloads\nrd\NRD_8f54396' }
$testBuild = if ($Out -ne '') { $Out } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nrd_shared') (Split-Path -Leaf $root) }

# The header without its clear for SIGMA: NVIDIA's own passes alone.
$before = @(1, 'const bool stabilizes = keeps_history && clear_ != UINT32_MAX;', 'const bool stabilizes = false;')
# The start of the line that must be said, how often the header says the text, what it says, what the mutant says.
$mutants = @(
  @('FAIL ', 1, 'shared ? Nrd12Texture::Use::INPUT : Nrd12Texture::Use::ALONE', 'Nrd12Texture::Use::INPUT'),  # the outputs shared too
  @('FAIL ', 1, 'Nrd12Texture::Use::ALONE, &permanent_)', 'Nrd12Texture::Use::WORKING, &permanent_)'),  # a history from the pool
  @('FAIL ', 1, ' && std::ranges::find(held, texture) == held.end()', ''),  # one texture twice in a denoiser
  @('FAIL ', 1, 'texture->format == format && ', ''),
  @('FAIL ', 1, ' && texture->size == size', ''),
  @('FAIL ', 1, 'texture) == held.end()) return texture;', 'texture) == held.end()) return std::make_shared<Nrd12Texture>(*texture);'),  # a state of each one's own
  @('FAIL filled ', 1, "    if (stabilizes) {`n", "    if (false) {`n"),  # no clear
  @('FAIL filled ', 1, 'SIGMA_DATA_2 = 1;', 'SIGMA_DATA_2 = 0;'),  # the wiring: the other penumbra cleared
  @('FAIL bytes ', 1, 'textures[index].downsampleFactor, use);', 'textures[index].downsampleFactor, (textures[index].downsampleFactor == 1) ? use : Nrd12Texture::Use::ALONE);')  # the tiles each one's own
)
$faults = @(@('ambient_shares', 'FAIL shared '), @('occlusion_beside', 'FAIL shared '), @('late_beside', 'FAIL shared '), @('history_left', 'FAIL filled '))
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  [IO.File]::WriteAllText("$testBuild\empty.hlsl", "[numthreads(8, 8, 1)] void main() {}`n")
  & (Join-Path $Bin 'dxc.exe') -nologo -T cs_6_5 -E main -Fo "$testBuild\empty.cso" "$testBuild\empty.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'the empty finishing pass failed' }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $text = [IO.File]::ReadAllText((Join-Path $helper 'nrd_d3d12.hpp')).Replace("`r`n", "`n")
  $builds = @(, @('nrd_shared', $text))
  $changed = @(, @('before', $before))
  for ($i = 0; $i -lt $mutants.Count -and -not $NoMutants; ++$i) { $changed += , @("mutant_$i", $mutants[$i][1..3]) }
  foreach ($one in $changed) {
    $count, $old, $new = $one[1]
    if ($text.Split([string[]]@($old), [StringSplitOptions]::None).Count -ne $count + 1) { throw "nrd_d3d12.hpp must say $count times: $old" }
    $builds += , @($one[0], $text.Replace($old, $new))
  }
  foreach ($build in $builds) {
    New-Item -ItemType Directory -Force -Path "$testBuild\$($build[0])" | Out-Null
    [IO.File]::WriteAllText("$testBuild\$($build[0])\nrd_d3d12.hpp", $build[1])
    [IO.File]::WriteAllText("$testBuild\$($build[0])\rt_recorder_build.h", '')  # Nrd12::whole_history
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX -I "$testBuild\$($build[0])" -I $helper -I (Split-Path $PSScriptRoot) "-imsvc$Nrd\Include" "$PSScriptRoot\tests.cpp" "/Fe:$($build[0]).exe" /link d3d12.lib dxgi.lib dxguid.lib "$Nrd\_Bin\NRD.lib" "$Nrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib"
    if ($LASTEXITCODE -ne 0) { throw 'NRD shared textures test compile failed' }
  }
}
if ($CompileOnly) { return }

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The runs under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_nrd_shared (GPU)' -Kind shared -SettleS 0 -NeedVramGb 5 -NeedRamGb 3 -Lock $Lock
} else {
  "No $lockModule`: the runs without the lock."
}
try {
  & (Join-Path $testBuild 'before.exe') "$testBuild\empty.cso" "write=$testBuild\before.bin"
  if ($LASTEXITCODE -ne 0) { throw 'NRD shared textures: the header of before failed' }
  & (Join-Path $testBuild 'nrd_shared.exe') "$testBuild\empty.cso" "before=$testBuild\before.bin"
  $failed = $LASTEXITCODE -ne 0
  if (-not $NoMutants) {
    $missed = 0
    $rows = @()
    for ($i = 0; $i -lt $mutants.Count; ++$i) { $rows += , @("mutant_$i.exe", '', $mutants[$i][0], "$($mutants[$i][2]) -> $($mutants[$i][3])") }
    foreach ($fault in $faults) { $rows += , @('nrd_shared.exe', "fault=$($fault[0])", $fault[1], $fault[0]) }
    foreach ($row in $rows) {
      $said = @(& (Join-Path $testBuild $row[0]) "$testBuild\empty.cso" $row[1])
      $told = @($said | Where-Object { "$_".StartsWith($row[2]) -and -not "$_".StartsWith('FAIL setup') -and -not "$_".StartsWith('FAIL line') })
      if ($LASTEXITCODE -eq 0 -or $told.Count -eq 0) {
        ++$missed
        "MUTANT NOT CAUGHT ($($row[2])): $($row[3])"
        $said
      } else {
        "caught: $($row[3])`n    $($told[0])"
      }
    }
    "$($rows.Count) mutants, $missed not caught by their row"
    if ($missed -ne 0) { throw 'NRD shared textures: a mutant passed' }
  }
  if ($failed) { throw 'NRD shared textures test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
$global:LASTEXITCODE = 0
