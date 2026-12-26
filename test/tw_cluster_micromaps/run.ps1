# Do rays read the leaf masks (opacity micromaps) of clusters made from templates, as all grass has them (tests.cpp)? Three steps:
#   -Step build    the shaders and the program (in a build slot)
#   -Step tables   each planted fault changes answers: no graphics card
#   -Step card     ten small runs, about 2 s each: both NVAPI options with D3D12's debug layer, both without, six planted faults that must
#                  be caught; after the first that does not end well nothing further is run. One shared ticket of the maintainer's GPU lock.
#                  -Alone: the very first run has the card to itself (a new driver, a changed build of the structures).
# Without -Step: all three. -Bin: the folder of dxc.exe, dxcompiler.dll and dxil.dll; -Downloads: build\downloads (NVAPI R620 and the
# Agility SDK 1.621.0): a worktree without them: the main checkout's. -Out: the programs' folder.
param([ValidateSet('', 'build', 'tables', 'card')][string]$Step = '', [switch]$Alone, [string]$Bin = '', [string]$Downloads = '', [string]$Out = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repoRoot 'bin' }
if ($Downloads -eq '') { $Downloads = Join-Path $repoRoot 'build\downloads' }
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_cluster_micromaps') (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path (Join-Path $Out 'D3D12') | Out-Null
$program = Join-Path $Out 'cluster_micromaps.exe'

if ($Step -in '', 'build') {
  $nvapi = Join-Path $Downloads 'nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e'
  foreach ($option in 1, 2) {
    foreach ($kernel in @(@('rays_69', 'cs_6_9', @('-D', 'OPACITY_MICROMAPS')), @('rays_65', 'cs_6_5', @()), @('rays_66', 'cs_6_6', @()))) {
      & (Join-Path $Bin 'dxc.exe') -nologo -T $kernel[1] -E main -O3 @($kernel[2]) -D "OPTION=$option" -Fo (Join-Path $Out "$($kernel[0])_$option.cso") (Join-Path $PSScriptRoot 'rays.hlsl')
      if ($LASTEXITCODE -ne 0) { throw "Cluster micromaps: shader compile failed ($($kernel[0]))" }
    }
  }
  foreach ($file in 'D3D12Core.dll', 'd3d12SDKLayers.dll') {
    Copy-Item -LiteralPath (Join-Path $Downloads "agility\1.621.0\extracted\build\native\bin\x64\$file") -Destination (Join-Path $Out 'D3D12') -Force
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W4 -Wno-missing-designated-field-initializers /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS "-imsvc$nvapi" `
    (Join-Path $PSScriptRoot 'tests.cpp') "/Fe:$program" /link d3d12.lib dxgi.lib dxguid.lib advapi32.lib user32.lib (Join-Path $nvapi 'amd64\nvapi64.lib')
  if ($LASTEXITCODE -ne 0) { throw 'Cluster micromaps: test compile failed' }
  'BUILD OK'
}

if ($Step -in '', 'tables') {
  & $program tables
  if ($LASTEXITCODE -ne 0) { throw 'Cluster micromaps: a planted fault changes nothing' }
}

if ($Step -in '', 'card') {
  . (Join-Path $PSScriptRoot '..\tw_side_by_side.ps1')
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  $hasLock = Test-Path -LiteralPath $lockModule
  if ($hasLock) { Import-Module $lockModule -Force }
  $failed = ''
  $script:record = $null
  # One program, its lines on screen and in <name>.txt; $true when it ended well, with the debug layer: and that had nothing to say.
  $run = {
    param([string]$name, [string[]]$words, [bool]$layer)
    if ($layer) { $env:RENODX_TW_D3D12_DEBUG = '1' } else { Remove-Item Env:RENODX_TW_D3D12_DEBUG -ErrorAction SilentlyContinue }
    $answer = @(Invoke-SideBySide -Runs @(@{ Exe = $program; Arguments = @($Bin, $Out) + $words; Note = $name }) -NoLock -Minutes 1)[0]
    [IO.File]::WriteAllLines((Join-Path $Out "$name.txt"), [string[]]$answer.Lines)
    Write-Host "=== $name (exit $($answer.Code), $([int]$answer.Seconds) s)"
    $answer.Lines | ForEach-Object { Write-Host $_ }
    $answer.Code -eq 0 -and (-not $layer -or @($answer.Lines -match "^D3D12's debug layer: \d+ messages, 0 of them").Count -eq 1)
  }
  try {
    if ($hasLock) {
      $script:record = if ($Alone) {
        Enter-GpuLock -Script $PSCommandPath -Note 'tw_cluster_micromaps, the first run alone, 2 s' -SettleS 0 2>$null
      } else {
        Enter-GpuLock -Script $PSCommandPath -Note 'tw_cluster_micromaps, 10 small runs, about 20 s' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1 2>$null
      }
    }
    $all = @(@('layer_1', @('1'), $true), @('layer_2', @('2'), $true), @('plain_1', @('1'), $false), @('plain_2', @('2'), $false)) +
      @(foreach ($plant in 'mask', 'late', 'turned', 'bare', 'dropped', 'loose') { , @("plant_$plant", @('1', $plant), $false) })
    foreach ($each in $all) {
      if ($Alone -and $hasLock -and $each[0] -eq 'layer_2') {
        Exit-GpuLock -Record $script:record 2>$null | Out-Null
        $script:record = $null
        $script:record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_cluster_micromaps, 9 small runs, about 20 s' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1 2>$null
      }
      # After the first that does not end well nothing further runs: the card may be lost.
      if (-not (& $run $each[0] $each[1] $each[2])) {
        $failed = $each[0]
        break
      }
    }
  } finally {
    Remove-Item Env:RENODX_TW_D3D12_DEBUG -ErrorAction SilentlyContinue
    if ($script:record) { Exit-GpuLock -Record $script:record 2>$null | Out-Null }
  }
  if ($failed) { throw "Cluster micromaps test failed: $failed; the runs behind it were left out" }
  'Cluster micromaps: PASS (both options, with and without the debug layer; 6 planted faults caught)'
}
