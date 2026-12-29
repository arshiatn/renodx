# Which tree is this far card (tests.cpp has the bars). amd64; the card for the read-backs, the hash and the game's own vertex shaders' text (a
# shared ticket around each program). -Dumps: folders made by export.py; -Packs: the player's packs with trees; -DumpPacks: those the game had
# loaded in the dumps, the one that wins last. The weather mod was off in both: with it given as loaded, its pictures rightly stand over the
# game's (as the game does with a mod that is on), and 51 and 61 of the dumps' pictures are nobody's. -Step build: shaders and exes only.
param([ValidateSet('build', 'run', 'all')][string]$Step = 'all', [Parameter(Mandatory)][string]$OutDir, [string[]]$Dumps = @(),
  [string[]]$Packs = @('C:\Program Files (x86)\Steam\steamapps\common\Total War Attila\data\terrain.pack', 'C:\Program Files (x86)\Steam\steamapps\common\Total War Attila\data\tdd_pack6_weather_v1.1.0.pack'),
  [string[]]$DumpPacks = @('C:\Program Files (x86)\Steam\steamapps\common\Total War Attila\data\terrain.pack'))
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
$faults = [ordered]@{ species = ''; picture_only = '/DRENODX_TW_TEST_TREE_PICTURE_ONLY'; no_seasons = '/DRENODX_TW_TEST_TREE_NO_SEASONS'; no_offset = '/DRENODX_TW_TEST_TREE_NO_OFFSET'; upright_only = '/DRENODX_TW_TEST_TREE_UPRIGHT_ONLY'; last_mod_wins = '/DRENODX_TW_TEST_TREE_LAST_MOD_WINS' }
New-Item -ItemType Directory -Force -Path "$out\embed" | Out-Null
if ($Step -ne 'run') {
  $ErrorActionPreference = 'Continue'
  foreach ($shader in @('hash', 'cs_5_0', 'hit_texture_hash.cs_5_0'), @('rt_plant_facts_branch', 'vs_4_0', 'rt_plant_facts_branch.vs_4_0'), @('rt_plant_facts_leaf', 'vs_4_0', 'rt_plant_facts_leaf.vs_4_0')) {
    & "$root\bin\fxc.exe" /nologo /T $shader[1] /E main /O3 /Fh "$out\embed\$($shader[0]).h" /Vn "__$($shader[0])" "$root\src\games\twattila\$($shader[2]).hlsl" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($shader[0])" }
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  $include = @($root, $out, "$root\external\reshade", "$root\external\reshade\include") | ForEach-Object { '/I', $_ }
  foreach ($exe in $faults.Keys) {
    $define = @($faults[$exe] | Where-Object { $_ })
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /DNOMINMAX /DWIN32=1 -Wno-missing-field-initializers @define @include "$PSScriptRoot\tests.cpp" "/Fo$out\$exe.obj" "/Fe:$out\$exe.exe" /link d3d11.lib dxgi.lib dxguid.lib user32.lib advapi32.lib
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $exe" }
  }
  if ($Step -eq 'build') { 'BUILT'; exit 0 }
}
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$bad = 0
# What the FAIL line of a planted fault's own check says ('species' is planted by its cell dump_slot_0): red elsewhere is not caught.
$says = @{ picture_only = 'the card of tree one from its mip'; last_mod_wins = 'of two mods with one picture the first'; upright_only = "where the game's own shader text puts them"
           no_seasons = 'trees named ('; no_offset = 'trees named ('; species = 'trees named (' }
# The cell, the exe, whether it must pass (a planted fault must not).
$cells = @(, @('species', $true, @('small', "$out\small"))) + @(, @('picture_only', $false, @('small', "$out\small_fault"))) + @(, @('last_mod_wins', $false, @('small', "$out\small_last"))) + @(, @('species', $true, @('hash'))) `
  + @(, @('species', $true, (@('packs') + $Packs))) + @(, @('species', $true, (@('facts') + $Packs))) + @(, @('upright_only', $false, (@('facts') + $Packs)))
foreach ($dump in $Dumps) {
  $cells += @(, @('species', $true, (@('dump', $dump) + $DumpPacks))) + @(, @('no_seasons', $false, (@('dump', $dump) + $DumpPacks))) + @(, @('no_offset', $false, (@('dump', $dump) + $DumpPacks))) `
    + @(, @('species', $false, (@('dump_slot_0', $dump) + $DumpPacks)))
}
foreach ($cell in $cells) {
  $lines = @(Invoke-OnCard -Exe "$out\$($cell[0]).exe" -Arguments $cell[2] -Minutes 3 -VramGb 1 -RamGb 2)
  $code = $LASTEXITCODE
  $lines
  $own = @($lines | Where-Object { "$_" -like '*FAIL *' -and "$_".Contains($says[$cell[0]]) }).Count -ne 0
  $right = $(if ($cell[1]) { $code -eq 0 } else { $code -eq 1 -and $own })
  "ROW $(if ($right) { 'PASS' } else { 'FAIL' }) $($cell[0]) $($cell[2][0]) $(if (-not $cell[1]) { '(planted fault: must fail)' })"
  if (-not $right) { $bad++ }
}
# With its own code: without one a caller's $LASTEXITCODE is the last program's, a planted fault that failed as it must.
if ($bad -eq 0) { 'ALL PASSED'; exit 0 } else { "$bad ROWS FAILED"; exit 1 }
