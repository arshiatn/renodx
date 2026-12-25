# The sun through cloth under NRD's SIGMA (tests.cpp, R-2916): the helper's trace, front and finish on the graphics card at 4K, with
# NRD (build\downloads\nrd\NRD_8f54396, as build.ps1's). Its planted fault, NRD-Sample's own form, is an arm of the one run. amd64.
# Then -Part skin: the sun's rays on skin turned from the sun, its planted faults arms of that run too (both parts by default).
# The run holds a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it).
# -CompileOnly / -NoCompile: the programs alone (inside build_lock), then the run. -Pictures: a folder for the pictures.
# -Out: the folder of the programs, one a worktree by default.
param([string]$Bin = '', [string]$Nrd = '', [string]$Lock = '', [string]$Pictures = '', [string]$Out = '', [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile,
      [ValidateSet('both', 'cloth', 'skin')][string]$Part = 'both')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$helper = Join-Path $root 'src\games\twattila\dlaa_helper'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Nrd -eq '') { $Nrd = Join-Path $root 'build\downloads\nrd\NRD_8f54396' }
$testBuild = if ($Out -ne '') { $Out } else { Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_cloth_sigma\$(Split-Path -Leaf $root)" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  # The two shaders with a fault each for the part skin: changed copies, their other files the helper's own.
  $planted = Join-Path $testBuild 'planted'
  New-Item -ItemType Directory -Force -Path $planted | Out-Null
  foreach ($fault in @(@('rt_sun_pixel.hlsli', 'fmod(guide.a, NO_SHINE_MARK) < GUIDE_SKIN', 'fmod(guide.a, NO_SHINE_MARK) < 3.f'), @('rt_nrd_front.hlsl', '(normal, roughness, NrdMaterialId(guide_texel.a))', '(normal, roughness, guide_texel.a)'))) {
    $text = [IO.File]::ReadAllText("$helper\$($fault[0])")
    if ($text.Split([string[]]@($fault[1]), [StringSplitOptions]::None).Count -ne 2) { throw "$($fault[0]) must say once: $($fault[1])" }
    [IO.File]::WriteAllText("$planted\$($fault[0])", $text.Replace($fault[1], $fault[2]))
  }
  Copy-Item -LiteralPath "$helper\rt_trace.cs_6_5.hlsl" -Destination $planted -Force
  # The mark of no shine taken for skin, in a folder of its own (the same file's second fault).
  $marked = Join-Path $testBuild 'planted_mark'
  New-Item -ItemType Directory -Force -Path $marked | Out-Null
  [IO.File]::WriteAllText("$marked\rt_sun_pixel.hlsli", [IO.File]::ReadAllText("$helper\rt_sun_pixel.hlsli").Replace('fmod(guide.a, NO_SHINE_MARK) < GUIDE_SKIN', 'guide.a < GUIDE_SKIN'))
  Copy-Item -LiteralPath "$helper\rt_trace.cs_6_5.hlsl" -Destination $marked -Force
  $shaders = @(
    @('truth', "$PSScriptRoot\truth.hlsl", @()),
    @('trace', "$helper\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE')),
    @('trace_lit', "$helper\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-D', 'CONTROL_CLOTH_LIT')),
    @('trace_white', "$helper\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-D', 'CONTROL_SIGMA_WHITE')),
    @('trace_skin_fault', "$planted\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('trace_mark_fault', "$marked\rt_trace.cs_6_5.hlsl", @('-D', 'NRD_AO_HIT_DISTANCE', '-I', $helper)),
    @('front', "$helper\rt_nrd_front.hlsl", @('-D', 'NRD_FRONT_SUN')),
    @('front_skin_fault', "$planted\rt_nrd_front.hlsl", @('-D', 'NRD_FRONT_SUN', '-I', $helper)),
    @('finish', "$helper\rt_nrd_finish.hlsl", @('-D', 'NRD_FINISH_SUN', '-D', 'NRD_FINISH_VIEW_Z')))
  foreach ($shader in $shaders) {
    $defines = $shader[2]
    & (Join-Path $Bin 'dxc.exe') -nologo -T cs_6_5 -E main -O3 -I "$Nrd\Shaders" @defines -Fo "$testBuild\$($shader[0]).cso" $shader[1]
    if ($LASTEXITCODE -ne 0) { throw "$($shader[0]) failed" }
  }
  # SIGMA's sun-disk masks as rt_d3d12.hpp uploads them, the four slices its cycle reads: R the 128 x 128 one, G the 64 x 64 one tiled.
  Add-Type -AssemblyName PresentationCore
  $read = {
    param([string]$name, [int]$size)
    $stream = [IO.File]::OpenRead("$helper\blue_noise\$name.png")
    try {
      $bytes = [byte[]]::new($size * $size)
      [System.Windows.Media.Imaging.PngBitmapDecoder]::new($stream, 'PreservePixelFormat', 'OnLoad').Frames[0].CopyPixels($bytes, $size, 0)
      , $bytes
    } finally { $stream.Dispose() }
  }
  $mask = [byte[]]::new(128 * 128 * 4 * 2)
  foreach ($z in 0..3) {
    $large = & $read "bn_2Dx1D_128x128x64_$z" 128
    $small = & $read "bn_2Dx1D_$z" 64
    for ($texel = 0; $texel -lt 128 * 128; ++$texel) {
      $at = ($z * 128 * 128 + $texel) * 2
      $mask[$at] = $large[$texel]
      $mask[$at + 1] = $small[((($texel -shr 7) -band 63) * 64) + ($texel -band 63)]
    }
  }
  [IO.File]::WriteAllBytes("$testBuild\mask.bin", $mask)
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX -I $helper -I (Split-Path $PSScriptRoot) "-imsvc$Nrd\Include" "$PSScriptRoot\tests.cpp" "/Fe:cloth_sigma.exe" /link d3d12.lib dxgi.lib dxguid.lib "$Nrd\_Bin\NRD.lib" "$Nrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib"
  if ($LASTEXITCODE -ne 0) { throw 'Cloth under SIGMA: test compile failed' }
}
if ($CompileOnly) { return }

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_cloth_sigma (GPU, 4K)' -Kind shared -SettleS 0 -NeedVramGb 4 -NeedRamGb 2 -Lock $Lock
} else {
  "No $lockModule`: the run without the lock."
}
try {
  if ($Pictures -ne '') { New-Item -ItemType Directory -Force -Path $Pictures | Out-Null }
  if ($Part -ne 'skin') {
    & (Join-Path $testBuild 'cloth_sigma.exe') $testBuild $Bin $Pictures
    if ($LASTEXITCODE -ne 0) { throw 'Cloth under SIGMA: test failed' }
  }
  if ($Part -ne 'cloth') {
    & (Join-Path $testBuild 'cloth_sigma.exe') $testBuild $Bin skin
    if ($LASTEXITCODE -ne 0) { throw 'Skin turned from the sun under SIGMA: test failed' }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
