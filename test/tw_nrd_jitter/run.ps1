# NRD's cameraJitter in pictures (tests.cpp): NVIDIA's NRD (build\downloads\nrd\NRD_8f54396, as build.ps1's) through
# dlaa_helper/nrd_d3d12.hpp. The bars must hold with the header as it is; with the jitter turned at every caller's (the
# mutant, dlaa_helper's sign wrong) J2 must fail. amd64.
# The runs hold a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it). Never on WARP.
# -CompileOnly / -NoCompile: the programs alone (inside build_lock), then the runs. -Pictures: a folder for the shadows'
# pictures. -Out: the folder of the programs.
param([string]$Bin = '', [string]$Nrd = '', [string]$Lock = '', [string]$Pictures = '', [string]$Out = '', [switch]$NoLock, [switch]$NoMutants, [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$helper = Join-Path $root 'src\games\twattila\dlaa_helper'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Nrd -eq '') { $Nrd = Join-Path $root 'build\downloads\nrd\NRD_8f54396' }
$testBuild = if ($Out -ne '') { $Out } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nrd_jitter') (Split-Path -Leaf $root) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  $dxc = Join-Path $Bin 'dxc.exe'
  $shaders = @(
    @('scene', "$PSScriptRoot\scene.hlsl", @()),
    @('finish_sun', "$helper\rt_nrd_finish.hlsl", @('-D', 'NRD_FINISH_SUN', '-D', 'NRD_FINISH_VIEW_Z')),
    @('finish_ambient', "$helper\rt_nrd_finish.hlsl", @('-D', 'NRD_FINISH_AMBIENT', '-D', 'NRD_FINISH_VIEW_Z')))
  foreach ($shader in $shaders) {
    $defines = $shader[2]
    & $dxc -nologo -T cs_6_5 -E main -O3 -I "$Nrd\Shaders" @defines -Fo "$testBuild\$($shader[0]).cso" $shader[1]
    if ($LASTEXITCODE -ne 0) { throw "$($shader[0]) failed" }
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $text = [IO.File]::ReadAllText((Join-Path (Split-Path $helper) 'nrd_settings.hpp')).Replace("`r`n", "`n")
  $before = '(x_shear * 0.5f) + drawn_jitter[0]'
  if ($text.Split([string[]]@($before), [StringSplitOptions]::None).Count -ne 2) { throw "nrd_settings.hpp must say once: $before" }
  foreach ($build in @(@('nrd_jitter', $text), @('mutant', $text.Replace($before, '(x_shear * 0.5f) - drawn_jitter[0]')))) {
    New-Item -ItemType Directory -Force -Path "$testBuild\$($build[0])\dlaa_helper" | Out-Null
    Copy-Item -LiteralPath (Join-Path $helper 'nrd_d3d12.hpp') -Destination "$testBuild\$($build[0])\dlaa_helper" -Force
    [IO.File]::WriteAllText("$testBuild\$($build[0])\nrd_settings.hpp", $build[1])
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX -I "$testBuild\$($build[0])\dlaa_helper" -I $helper -I (Split-Path $PSScriptRoot) "-imsvc$Nrd\Include" "$PSScriptRoot\tests.cpp" "/Fe:$($build[0]).exe" /link d3d12.lib dxgi.lib dxguid.lib "$Nrd\_Bin\NRD.lib" "$Nrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib"
    if ($LASTEXITCODE -ne 0) { throw 'NRD jitter test compile failed' }
  }
}
if ($CompileOnly) { return }

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The runs under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_nrd_jitter (GPU, 720p)' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 1 -Lock $Lock
} else {
  "No $lockModule`: the runs without the lock."
}
try {
  if ($Pictures -ne '') { New-Item -ItemType Directory -Force -Path $Pictures | Out-Null }
  & (Join-Path $testBuild 'nrd_jitter.exe') $testBuild $Pictures
  $code = $LASTEXITCODE
  if (-not $NoMutants) {
    $said = @(Invoke-Fault 'the turned jitter' { & (Join-Path $testBuild 'mutant.exe') $testBuild })
    if ($LASTEXITCODE -ne 1 -or @($said | Where-Object { $_.StartsWith('FAIL J2') }).Count -eq 0) {
      $said
      throw 'NRD jitter: the turned jitter passed'
    }
    'The turned jitter fails J2, as it must.'
  }
  if ($code -ne 0) { throw 'NRD jitter test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
$global:LASTEXITCODE = 0
