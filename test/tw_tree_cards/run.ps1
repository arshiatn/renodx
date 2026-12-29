# Far trees' cards (tests.cpp and helper.cpp have the bars). amd64, the graphics card. -Packs: the player's packs with trees, the second one the weather mod's.
# -Step syntax: the kernels, and the sources read by the compiler without an exe (a minute); build: kernels and exes only; run: the first program with the debug layer on the smallest set, then every cell; helper: helper.cpp's cells
# with the helper of -Helper (a folder of dlaa_helper\build.ps1's with RENODX_TW_RECORDER_BUILD, its DLLs and D3D12\), copied beside the test.
param([ValidateSet('syntax', 'build', 'run', 'helper', 'all')][string]$Step = 'all', [Parameter(Mandatory)][string]$OutDir, [string]$Agility = 'D:\Dev\renodx\build\downloads\agility\1.621.0\extracted\build\native\bin\x64',
  [string[]]$Packs = @('C:\Program Files (x86)\Steam\steamapps\common\Total War Attila\data\terrain.pack', 'C:\Program Files (x86)\Steam\steamapps\common\Total War Attila\data\tdd_pack6_weather_v1.1.0.pack'),
  [string]$Helper = '')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
$sources = "$root\src\games\twattila\dlaa_helper"
$exes = [ordered]@{ tree_cards = ''; gone_read = '/DTEST_TREE_CARDS_GONE_READ'; whole_once = '/DTEST_TREE_CARDS_WHOLE_ONCE'; box_as_it_is = '/DTEST_TREE_CARDS_BOX_AS_IT_IS'; met_twice = '/DTEST_TREE_CARDS_MET_TWICE'; upright_only = '/DRENODX_TW_TEST_TREE_UPRIGHT_ONLY' }
New-Item -ItemType Directory -Force -Path "$out\embed", "$out\D3D12", "$out\h" | Out-Null
if ($Step -in 'syntax', 'build', 'all') {
  $ErrorActionPreference = 'Continue'
  foreach ($kernel in @('bake', 'TREE_CARD_BAKE', ''), @('bake_solid', 'TREE_CARD_BAKE_SOLID', 'TEST_SOLID_LEAVES'), @('bake_flag', 'TREE_CARD_BAKE_FLAG', 'TEST_NO_MICROMAP_FLAG'), @('bake_shade', 'TREE_CARD_BAKE_SHADE', 'TEST_SOLID_OCCLUSION'),
      @('bake_open', 'TREE_CARD_BAKE_OPEN', 'TEST_SOLID_LEAVES TEST_SOLID_OCCLUSION'), @('bake_met_twice', 'TREE_CARD_BAKE_MET_TWICE', 'TEST_OPEN_WHERE_MET_TWICE'),
      @('bake_weights', 'TREE_CARD_BAKE_WEIGHTS', 'TEST_CROWN_WEIGHTS_TURNED')) {
    $define = @(-split $kernel[2] | Where-Object { $_ } | ForEach-Object { '-D', $_ })  # -split '' is one empty word
    & "$root\bin\dxc.exe" -nologo -T cs_6_9 -E main -O3 -HV 2021 -enable-16bit-types @define -I "$sources\ommlod" -Fh "$out\embed\$($kernel[0]).h" -Vn $kernel[1] "$sources\tree_card_bake.hlsl"
    if ($LASTEXITCODE -ne 0) { throw "dxc failed: $($kernel[0])" }
  }
  # What the add-on's page writer embeds (hit_texture_pages.hpp), as test\tw_mask_rays makes it.
  Remove-Item "$out\embed\shaders.h" -ErrorAction SilentlyContinue
  foreach ($name in 'hit_texture_decode', 'hit_texture_decode_array', 'hit_texture_hash', 'hit_texture_hash_unorm') {
    & "$root\bin\fxc.exe" /nologo /T cs_5_0 /E main /O3 /WX /Qstrip_reflect /Fh "$out\embed\$name.h" /Vn "__$name" "$root\src\games\twattila\$name.cs_5_0.hlsl" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $name" }
    Add-Content -Encoding ascii "$out\embed\shaders.h" "#include `"./$name.h`""
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  $include = @("$root\include", $root, $out, "$root\external\reshade", "$root\external\reshade\include", "$root\external\Detours\include", "$root\external\frozen\include", "$root\external\gtl\include") | ForEach-Object { '/I', $_ }
  $clang = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/W3', '/DNOMINMAX', '/DWIN32=1', '-Wno-missing-field-initializers') + $include
  if ($Step -eq 'syntax') {
    $bad = 0
    foreach ($exe in $exes.Keys) {
      & 'C:\Program Files\LLVM\bin\clang-cl.exe' @clang /Zs @($exes[$exe] | Where-Object { $_ }) "$PSScriptRoot\tests.cpp"
      if ($LASTEXITCODE -ne 0) { "syntax failed: $exe"; $bad++ }
    }
    foreach ($source in "$PSScriptRoot\helper.cpp", "$sources\ommlod\ommlod_omm.cpp", "$sources\ommlod\ommlod_omm_bake.cpp") {
      & 'C:\Program Files\LLVM\bin\clang-cl.exe' @clang /Zs $source
      if ($LASTEXITCODE -ne 0) { "syntax failed: $source"; $bad++ }
    }
    if ($bad -ne 0) { exit 1 }
    'SYNTAX RIGHT'
    exit 0
  }
  foreach ($exe in $exes.Keys) {
    $define = @($exes[$exe] | Where-Object { $_ })
    New-Item -ItemType Directory -Force -Path "$out\$exe.obj" | Out-Null
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @clang @define "$PSScriptRoot\tests.cpp" `
      "$sources\ommlod\ommlod_omm.cpp" "$sources\ommlod\ommlod_omm_bake.cpp" "/Fo$out\$exe.obj\" "/Fe:$out\$exe.exe" /link d3d11.lib d3d12.lib dxgi.lib dxguid.lib user32.lib advapi32.lib
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $exe" }
  }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @clang "$PSScriptRoot\helper.cpp" "/Fo$out\h\" "/Fe:$out\h\helper.exe" /link d3d11.lib dxgi.lib dxguid.lib user32.lib advapi32.lib
  if ($LASTEXITCODE -ne 0) { throw 'compile failed: helper' }
  Copy-Item -Path "$Agility\D3D12Core.dll", "$Agility\d3d12SDKLayers.dll" -Destination "$out\D3D12" -Force
  if ($Step -eq 'build') { 'BUILT'; exit 0 }
}
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$ErrorActionPreference = 'Continue'
$bad = 0
# The cell, the exe, its arguments, what it must do: pass, fail (a planted fault: exit 1 and, in the fifth place, the line it must fail at), or tell
# (undefined). `debug` in the name: with the debug layer. The first cell of a step is its smallest: red, and nothing else runs.
$cells = @()
if ($Step -ne 'helper') {
  $cells += @(
    @('debug', 'tree_cards', @('life', '1'), 'pass'), @('stump', 'tree_cards', @('stump', '6'), 'pass'), @('bake', 'tree_cards', @('bake', '6'), 'pass'),
    @('bake others', 'tree_cards', @('bake', '6', 'others'), 'pass'), @('bake, seen before', 'tree_cards', @('bake', '6', 'seen'), 'tell'), @('life', 'tree_cards', @('life', '6'), 'pass'),
    @('solid leaves', 'tree_cards', @('bake', '4', 'fault=solid'), 'fail', 'cards and records like'), @('another picture', 'tree_cards', @('bake', '2', 'fault=picture'), 'fail', 'cards and records like'),
    @('leaves shade whole', 'tree_cards', @('bake', '2', 'fault=shade'), 'fail', 'whole light like'),
    @('bands one place off', 'tree_cards', @('bake', '3', 'fault=bands'), 'fail', 'crown value corner by corner'),
    @('crown weights turned', 'tree_cards', @('bake', '3', 'fault=weights'), 'fail', 'crown value corner by corner, each record'), @('READ for NONE', 'gone_read', @('life', '1'), 'fail', 'a card let go of: NONE at once'),
    @('leaves asked for once', 'whole_once', @('life', '1'), 'fail', 'leaves that go between the two passes'), @('the box unturned', 'box_as_it_is', @('bake', '1'), 'fail', 'card 0 stands square to y'),
    @('triangles met twice', 'met_twice', @('bake', '2'), 'fail', 'no ray meets a triangle twice'), @('triangles counted twice', 'met_twice', @('bake', '2'), 'fail', 'cards and records like'), @('upright places alone', 'upright_only', @('stump', '1'), 'fail', 'leaf triangles have an area'), @('no micromap flag', 'tree_cards', @('bake', '2', 'fault=flag'), 'tell'))
}
if ($Helper) {
  Copy-Item -Force "$Helper\renodx-tw-dlaa64.exe", "$Helper\*.dll" "$out\h"
  Copy-Item -Recurse -Force "$Helper\D3D12" "$out\h"
  $cells += @(
    @('debug scene', 'h\helper', @('scene'), 'pass'), @('debug picture a', 'h\helper', @('picture', 'a'), 'pass'), @('debug picture b', 'h\helper', @('picture', 'b'), 'pass'),
    @('debug picture block', 'h\helper', @('picture', 'block'), 'pass'), @('undrawn', 'h\helper', @('undrawn'), 'pass'),
    @('record', 'h\helper', @('record'), 'pass'),
    @('debug all parts', 'h\helper', @('all'), 'pass'), @('debug heaps not back', 'h\helper', @('all', 'fault=heaps'), 'fail', 'the debug layer has nothing to say'),
    @('states not told', 'h\helper', @('scene', 'fault=states'), 'fail', 'both states are NONE after'), @('cards swept', 'h\helper', @('undrawn', 'fault=sweep'), 'fail', "both trees' cards stand at the end"))
}
if ($cells.Count -eq 0) { throw '-Step helper needs -Helper' }
$first = $cells[0][0]
foreach ($cell in $cells) {
  $env:RENODX_TW_D3D12_DEBUG = $(if ($cell[0] -like 'debug*') { '1' } else { $null })
  $ours = $cell[1] -eq 'h\helper'
  $arguments = $cell[2]
  if (-not $ours) { $arguments = @($cell[2] | Where-Object { $_ -notlike 'fault=*' }) + $Packs + @($cell[2] | Where-Object { $_ -like 'fault=*' }) }
  $global:LASTEXITCODE = 0
  try { $lines = @(Invoke-OnCard -Exe "$out\$($cell[1]).exe" -Arguments $arguments -Minutes $(if ($cell[0] -eq 'record') { 9 } elseif ($ours) { 6 } else { 3 }) -VramGb $(if ($ours) { 5 } else { 2 }) -RamGb 3) } catch { $lines = @("$_"); $global:LASTEXITCODE = 9 }
  $code = $LASTEXITCODE
  $lines
  $right = ($cell[3] -eq 'pass' -and $code -eq 0) -or ($cell[3] -eq 'tell' -and $code -in 0, 1) -or ($cell[3] -eq 'fail' -and $code -eq 1 -and @($lines | Where-Object { $_ -like 'FAIL*' -and $_.Contains($cell[4]) }).Count -ne 0)
  "ROW $(if ($right) { 'PASS' } else { 'FAIL' }) $($cell[0]) (must $($cell[3]), exit $code)"
  if (-not $right) { $bad++ }
  if ($cell[0] -eq $first -and -not $right) { 'the first run failed: nothing else runs'; exit 1 }
}
if ($bad -eq 0) { 'ALL PASSED'; exit 0 } else { "$bad ROWS FAILED"; exit 1 }
