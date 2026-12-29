# Are the helper's root signatures packed by the D3D12 core that made the device, and what does its ray pipeline ask for (tests.cpp)? Two steps:
#   -Step build    the test, six planted faults and the lab word's own rows (in a build slot)
#   -Step card     eight programs, under 1 s each: they make a device and send it no work. One shared ticket of the maintainer's GPU lock.
# Without -Step: both. -Core: the Agility SDK 1.621.0's D3D12Core.dll. -Bin: dxc.exe's folder. -Out: the programs' folder.
param([ValidateSet('', 'build', 'card')][string]$Step = '', [string]$Out = '', [string]$Bin = '',
      [string]$Core = 'D:\Dev\renodx\build\downloads\agility\1.621.0\extracted\build\native\bin\x64\D3D12Core.dll')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$helper = Join-Path $repoRoot 'src\games\twattila\dlaa_helper'
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_root_signature') (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path (Join-Path $Out 'D3D12') | Out-Null

if ($Bin -eq '') { $Bin = Join-Path $repoRoot 'bin' }

# Each fault: its file, the text it changes there, the text in its place, the rows that must be red. No file: a lab word of the product's.
$query = 'if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(core.GetAddressOf())))) {'
$export = 'D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, packed.ReleaseAndGetAddressOf(), words.ReleaseAndGetAddressOf())'
$create = 'result = device->CreateRootSignature('
$last = 'if (FAILED(result) && why != nullptr) {'
$plants = [ordered]@{
  export_first = @('root_signature.hpp', $query, "result = $export;`n  $query", @('R3', 'R4'))
  fallback = @('root_signature.hpp', '  if (SUCCEEDED(result)) {', "  if (FAILED(result)) result = $export;`n  if (SUCCEEDED(result)) {", @('R6'))
  no_words = @('root_signature.hpp', $last, 'if (false && why != nullptr) {', @('R5', 'R6'))
  other_device = @('root_signature.hpp', $create, 'result = other_device->CreateRootSignature(', @('R3'))
  place_back = @('fg_d3d12.hpp', 'MakeRootSignature(device_.Get(), root_desc, ui_signature_.GetAddressOf(), &why)',
    'D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), nullptr)', @('R7'))
  pipeline_flag = @('', '/DCONTROL_PIPELINE_MICROMAPS', '', @('P1'))
}

if ($Step -in '', 'build') {
  if (-not (Test-Path -LiteralPath (Join-Path $Out 'D3D12\D3D12Core.dll'))) { Copy-Item -LiteralPath $Core -Destination (Join-Path $Out 'D3D12') }
  & (Join-Path $Bin 'dxc.exe') -nologo -T lib_6_5 -Fo (Join-Path $Out 'ray_generation.cso') (Join-Path $PSScriptRoot 'ray_generation.hlsl')
  if ($LASTEXITCODE -ne 0) { throw 'Root signature test: ray_generation.hlsl failed' }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $Out
  $compile = {
    param([string]$name, [string]$headers, [string[]]$words)
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W4 -Wno-missing-designated-field-initializers /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS @words "/I$headers" `
      (Join-Path $PSScriptRoot 'tests.cpp') "/Fe:$name.exe" "/Fo:$name.obj" /link d3d12.lib d3dcompiler.lib dxgi.lib
    if ($LASTEXITCODE -ne 0) { throw "Root signature test compile failed ($name)" }
  }
  & $compile 'plain' $helper @()
  & $compile 'both_ways' $helper @('/DCONTROL_ROOT_SIGNATURE_BOTH_WAYS')
  foreach ($name in $plants.Keys) {
    $file, $from, $to, $null = $plants[$name]
    if ($file -eq '') {
      & $compile "plant_$name" $helper @($from)
      continue
    }
    $folder = Join-Path $Out "plant_$name"
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    Get-ChildItem -LiteralPath $helper -File | Where-Object Extension -in '.hpp', '.cpp', '.h' | Copy-Item -Destination $folder -Force
    $text = [IO.File]::ReadAllText((Join-Path $helper $file))
    if ([regex]::Matches($text, [regex]::Escape($from)).Count -ne 1) { throw "the planted fault $name does not find its text once in $file" }
    [IO.File]::WriteAllText((Join-Path $folder $file), $text.Replace($from, $to))
    & $compile "plant_$name" $folder @()
  }
  'BUILD OK'
}

if ($Step -in '', 'card') {
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  $hasLock = Test-Path -LiteralPath $lockModule
  $record = $null
  $wrong = @()
  try {
    if ($hasLock) {
      Import-Module $lockModule -Force
      $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_root_signature, devices only, about 5 s' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1 2>$null
    }
    foreach ($name in @('plain', 'both_ways') + @($plants.Keys | ForEach-Object { "plant_$_" })) {
      $planted = $name -like 'plant_*'
      $sources = if ($planted -and $plants[$name.Substring(6)][0] -ne '') { Join-Path $Out $name } else { $helper }
      $lines = @(& (Join-Path $Out "$name.exe") $sources (Join-Path $Out 'ray_generation.cso'))
      $code = $LASTEXITCODE
      "=== $name (exit $code)"
      $lines
      if ($planted) {
        $rows = $plants[$name.Substring(6)][3]
        $caught = $code -eq 1 -and @($rows | Where-Object { -not ($lines -match "^FAIL $_ ") }).Count -eq 0
      } else {
        $caught = $code -eq 0 -and @($lines -match '^PASS').Count -eq 1
      }
      if (-not $caught) { $wrong += $name }
    }
  } finally {
    if ($record) { Exit-GpuLock -Record $record 2>$null | Out-Null }
  }
  if ($wrong.Count -ne 0) { throw "Root signature test failed: $($wrong -join ', ')" }
  "Root signatures: PASS ($($plants.Count) planted faults caught, the lab word's own too)"
}
