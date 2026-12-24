# Far trees' cards (tests.cpp has the bars). amd64, the graphics card. -Packs: the player's packs with trees, the second one the weather mod's.
# -Step build: kernels and exes only; run: the first program with the debug layer on the smallest set, then every cell.
param([ValidateSet('build', 'run', 'all')][string]$Step = 'all', [Parameter(Mandatory)][string]$OutDir, [string]$Agility = 'D:\Dev\renodx\build\downloads\agility\1.621.0\extracted\build\native\bin\x64',
  [string[]]$Packs = @('C:\Program Files (x86)\Steam\steamapps\common\Total War Attila\data\terrain.pack', 'C:\Program Files (x86)\Steam\steamapps\common\Total War Attila\data\tdd_pack6_weather_v1.1.0.pack'))
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
$helper = "$root\src\games\twattila\dlaa_helper"
$exes = [ordered]@{ tree_cards = ''; gone_read = '/DTEST_TREE_CARDS_GONE_READ'; upright_only = '/DRENODX_TW_TEST_TREE_UPRIGHT_ONLY' }
New-Item -ItemType Directory -Force -Path "$out\embed", "$out\D3D12" | Out-Null
if ($Step -ne 'run') {
  $ErrorActionPreference = 'Continue'
  foreach ($kernel in @('bake', 'TREE_CARD_BAKE', ''), @('bake_solid', 'TREE_CARD_BAKE_SOLID', 'TEST_SOLID_LEAVES'), @('bake_flag', 'TREE_CARD_BAKE_FLAG', 'TEST_NO_MICROMAP_FLAG'), @('bake_shade', 'TREE_CARD_BAKE_SHADE', 'TEST_SOLID_OCCLUSION')) {
    $define = @(if ($kernel[2]) { '-D', $kernel[2] })
    & "$root\bin\dxc.exe" -nologo -T cs_6_9 -E main -O3 -HV 2021 -enable-16bit-types @define -I "$helper\ommlod" -Fh "$out\embed\$($kernel[0]).h" -Vn $kernel[1] "$helper\tree_card_bake.hlsl"
    if ($LASTEXITCODE -ne 0) { throw "dxc failed: $($kernel[0])" }
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  $include = @("$root\include", $root, $out, "$root\external\reshade", "$root\external\reshade\include") | ForEach-Object { '/I', $_ }
  foreach ($exe in $exes.Keys) {
    $define = @($exes[$exe] | Where-Object { $_ })
    New-Item -ItemType Directory -Force -Path "$out\$exe.obj" | Out-Null
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /DNOMINMAX /DWIN32=1 -Wno-missing-field-initializers @define @include "$PSScriptRoot\tests.cpp" `
      "$helper\ommlod\ommlod_omm.cpp" "$helper\ommlod\ommlod_omm_bake.cpp" "/Fo$out\$exe.obj\" "/Fe:$out\$exe.exe" /link d3d11.lib d3d12.lib dxgi.lib dxguid.lib user32.lib advapi32.lib
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $exe" }
  }
  Copy-Item -Path "$Agility\D3D12Core.dll", "$Agility\d3d12SDKLayers.dll" -Destination "$out\D3D12" -Force
  if ($Step -eq 'build') { 'BUILT'; exit 0 }
}
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$bad = 0
# The cell, the exe, its arguments, what it must do: pass, fail (a planted fault), or tell (undefined or without a bar). The first with the debug layer.
$cells = @(
  @('debug', 'tree_cards', @('life', '1'), 'pass'), @('stump', 'tree_cards', @('stump', '6'), 'pass'), @('bake', 'tree_cards', @('bake', '6'), 'pass'), @('life', 'tree_cards', @('life', '6'), 'pass'),
  @('solid leaves', 'tree_cards', @('bake', '4', 'fault=solid'), 'fail'), @('another picture', 'tree_cards', @('bake', '2', 'fault=picture'), 'fail'), @('READ for NONE', 'gone_read', @('life', '1'), 'fail'),
  @('upright places alone', 'upright_only', @('stump', '1'), 'fail'), @('no micromap flag', 'tree_cards', @('bake', '2', 'fault=flag'), 'tell'), @('leaves shade whole', 'tree_cards', @('bake', '2', 'fault=shade'), 'tell'))
foreach ($cell in $cells) {
  $env:RENODX_TW_D3D12_DEBUG = $(if ($cell[0] -eq 'debug') { '1' } else { $null })
  $faults = @($cell[2] | Where-Object { $_ -like 'fault=*' })
  Invoke-OnCard -Exe "$out\$($cell[1]).exe" -Arguments (@($cell[2] | Where-Object { $_ -notlike 'fault=*' }) + $Packs + $faults) -Minutes 3 -VramGb 2 -RamGb 3
  $code = $LASTEXITCODE
  $right = ($cell[3] -eq 'pass' -and $code -eq 0) -or ($cell[3] -eq 'fail' -and $code -eq 1) -or ($cell[3] -eq 'tell' -and $code -in 0, 1)
  "ROW $(if ($right) { 'PASS' } else { 'FAIL' }) $($cell[0]) (must $($cell[3]), exit $code)"
  if (-not $right) { $bad++ }
  if ($cell[0] -eq 'debug' -and -not $right) { 'the first run failed: nothing else runs'; exit 1 }
}
if ($bad -eq 0) { 'ALL PASSED'; exit 0 } else { "$bad ROWS FAILED"; exit 1 }
