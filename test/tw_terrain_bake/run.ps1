# The terrain bake (tests.cpp): the game's terrain draws drawn again from above into the levels, and the join at the hits
# against the game's own picture, with the game's shaders, on the graphics card only. glue_tests.cpp: the add-on's part of it (the
# draws and shaders through RenoDX's hooks, the locks, the memory, a second device) without the game.
# -GameShaders / -ModShaders: the .cso folders of the vanilla and the TDD packs. -OutDir: where the test is built and run (ATN's
# antivirus-excluded test folder). -Include: a folder with a built add-on's embed\shaders.h (glue). -Size: the levels' texels.
# -Mode: all, bars (the bars and faults without the other joins), debug (the first frame under D3D11's debug layer), glue (with its
# planted twin after it), glue_in_flight (memory let go while the card may still read it).
# -Step build / run: the build queue's part (build_lock.py run -- ... -Step build) and the run of what it made.
# -Old: a tree of another commit (its src\games\twattila): with -Mode all its join and this tree's must give the same numbers.
# The run holds a shared ticket of tools/tw's GPU lock; -NoLock: the caller holds it.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$ModShaders = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs\twattila_tdd\cso'),
      [string]$Include = '',
      [ValidateSet(1024, 2048, 4096)][int]$Size = 2048, [ValidateSet('all', 'bars', 'debug', 'glue', 'glue_in_flight')][string]$Mode = 'all',
      [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [switch]$NoLock, [string]$Old = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$game = Join-Path $repairRoot 'src\games\twattila'
if (-not $Include) { $Include = Join-Path $repairRoot 'build\twattila.include' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir

# A copy of a file with planted faults: each text must be there once.
function Copy-Planted([string]$From, [string]$To, [string[][]]$Changes) {
  $text = [IO.File]::ReadAllText($From).Replace("`r`n", "`n")
  foreach ($change in $Changes) {
    if (($text.Split(@($change[0]), [StringSplitOptions]::None)).Count -ne 2) { throw "Planted fault: '$($change[0])' is not once in $From" }
    $text = $text.Replace($change[0], $change[1])
  }
  New-Item -ItemType Directory -Force -Path (Split-Path -Parent $To) | Out-Null
  [IO.File]::WriteAllText($To, $text)
}

if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  # The join as it first was: the TDD mod's far maps by the distance, vanilla's smooth snow edge, no form of its own for the pages'
  # empty places and no guard for a normal without a length.
  $planted = Join-Path $OutDir 'planted'
  $late = Join-Path $OutDir 'planted_late'
  $probe = 'test\tw_terrain_bake\join_probe.cs_5_0.hlsl'
  Copy-Planted (Join-Path $repairRoot $probe) (Join-Path $planted $probe) @()
  Copy-Planted (Join-Path $game 'dlaa_helper\rt_terrain_join.hlsli') (Join-Path $planted 'src\games\twattila\dlaa_helper\rt_terrain_join.hlsli') @(
    @("if (is_tdd) {`n        // The TDD mod's go by the depth", "if (false) {`n        // The TDD mod's go by the depth"),
    @('AddTerrainSnow(inputs, hit, is_tdd, material)', 'AddTerrainSnow(inputs, hit, false, material)'),
    @('(normal_square > 1e-12f ? material.normal / sqrt(normal_square) : float3(0.f, 1.f, 0.f))', '(material.normal / sqrt(normal_square))'),
    @("if (is_empty) {`n        // [OURS] This form binds no map", "if (false) {`n        // [OURS] This form binds no map"))
  # Another copy: the campaign's fog of war over the snow.
  Copy-Planted (Join-Path $repairRoot $probe) (Join-Path $late $probe) @()
  Copy-Planted (Join-Path $game 'dlaa_helper\rt_terrain_join.hlsli') (Join-Path $late 'src\games\twattila\dlaa_helper\rt_terrain_join.hlsli') @(
    @("  material.colour = AddTerrainShroud(inputs, hit, material.colour);`n", ''),
    @("  material.colour = saturate(material.colour);`n", "  material.colour = saturate(AddTerrainShroud(inputs, hit, material.colour));`n"))
  foreach ($copy in $planted, $late) {
    foreach ($file in 'rt_material_forms.h', 'dlaa_helper\rt_shroud.hlsli') { Copy-Planted (Join-Path $game $file) (Join-Path $copy "src\games\twattila\$file") @() }
  }
  foreach ($shader in @('rt_terrain_heights.cso', "$game\rt_terrain_heights.cs_5_0.hlsl", @()), @('join_probe.cso', "$repairRoot\$probe", @()),
                      @('join_probe_points.cso', "$repairRoot\$probe", @('/DPOINTS=1')), @('join_probe_planted.cso', "$planted\$probe", @()),
                      @('join_probe_late.cso', "$late\$probe", @()),
                      @('join_probe_points_planted.cso', "$planted\$probe", @('/DPOINTS=1')),
                      @('join_probe_square.cso', "$repairRoot\$probe", @('/DTERRAIN_TEST_LEVEL_BY_SQUARE=1')),
                      @('join_probe_points_square.cso', "$repairRoot\$probe", @('/DPOINTS=1', '/DTERRAIN_TEST_LEVEL_BY_SQUARE=1'))) {
    $defines = $shader[2]
    & fxc.exe /nologo /T cs_5_0 /E main /O3 @defines /Fo $shader[0] $shader[1]
    if ($LASTEXITCODE -ne 0) { throw "$($shader[0]) did not compile" }
  }
  # The other commit's join, this one's, and this one's with the far maps of an empty place left out by its distance. /Gis: with
  # rearranged sums equal ones could end a last bit apart where one of them stands behind a test.
  foreach ($tree in $(if ($Old -ne '') { 'pair_old', 'pair_new', 'pair_empty' })) {
    $changes = @()
    if ($tree -eq 'pair_empty') { $changes = @(, @('if (amount != 0.f || is_empty) {', 'if (amount != 0.f) {')) }
    $from = $(if ($tree -eq 'pair_old') { $Old } else { $repairRoot })
    Copy-Planted (Join-Path $repairRoot $probe) (Join-Path $OutDir "$tree\$probe") @()
    Copy-Planted (Join-Path $from 'src\games\twattila\dlaa_helper\rt_terrain_join.hlsli') (Join-Path $OutDir "$tree\src\games\twattila\dlaa_helper\rt_terrain_join.hlsli") $changes
    foreach ($points in $false, $true) {
      $defines = @('/DWHOLE_MATERIAL=1') + $(if ($points) { @('/DPOINTS=1') } else { @() })
      & fxc.exe /nologo /T cs_5_0 /E main /O3 /Gis @defines /Fo "$tree$(if ($points) { '_points' }).cso" (Join-Path $OutDir "$tree\$probe")
      if ($LASTEXITCODE -ne 0) { throw "$tree did not compile" }
    }
  }
  $clang = 'C:\Program Files\LLVM\bin\clang-cl.exe'
  $options = '--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1'
  $libraries = 'd3d11.lib', 'dxgi.lib', 'd3dcompiler.lib', 'dxguid.lib', 'user32.lib'
  & $clang @options "$PSScriptRoot\tests.cpp" /Fe:terrain_bake.exe /link /OPT:REF /OPT:ICF @libraries
  if ($LASTEXITCODE -ne 0) { throw 'The terrain bake test did not compile' }
  # The glue's faults: the hashes asked for under the lock, a shader's making waiting for that lock, the game's biased samplers left on,
  # the levels kept past their device, the new size made in the frame that let the old one go, callbacks with the setting off, the layers drawn with
  # the add-on's shader left bound, Sharper Ground's switch not heard at 1, the redraws under the game's predicate, the handles sent only for new textures, and those not counted as new where the slices or the frame after the levels went made them. (The program itself keeps a view of the old levels.)
  Copy-Planted (Join-Path $game 'rt_terrain_bake.hpp') (Join-Path $planted 'rt_terrain_bake.hpp') @(
    @("    const auto hash_of = [&]", "    const std::unique_lock planted_lock(internal::runtime.mutex);`n    const auto hash_of = [&]"),
    @("    const std::unique_lock lock(runtime.mutex);`n    if (runtime.size == 0) return;", '    if (runtime.size == 0) return;'),
    @("    const std::unique_lock lock(shader_places.mutex);`n    (is_vertex", "    const std::unique_lock planted_lock(runtime.mutex);`n    const std::unique_lock lock(shader_places.mutex);`n    (is_vertex"),
    @('is_biased = slots->tracking;', 'is_biased = false;'),
    @('const bool is_replaced = shader->pass', 'const bool is_replaced = false && shader->pass'),
    @('if (runtime.device == native) {', 'if (false) {'),
    @('if (runtime.freed_frame == runtime.frame) return;', ''),
    @('if (!internal::is_on.load(std::memory_order_relaxed)) return {};', ''),
    @('const PredicateOff draws_always(context);', ''),
    @('output.send_sums = !last_was_read || held_generation != runtime.generation;', 'static uint32_t sent = 0; output.send_sums = std::exchange(sent, runtime.generation) != runtime.generation;'),
    @('if (bake.slices != slices_before) {', 'if (false) {'),
    @("runtime.device = device.Get();`n            ++runtime.generation;", "runtime.device = device.Get();`n            runtime.generation = 1;"))
  Copy-Planted (Join-Path $game 'sharper_ground.hpp') (Join-Path $planted 'sharper_ground.hpp') @(, @('return row != 0.f;', 'return row > 1.f;'))
  $external = Join-Path $repairRoot 'external'
  $options += '/bigobj', '-Wno-deprecated-declarations', '/I', $repairRoot, '/I', $Include, '/I', $game, '/I', "$external\reshade"
  foreach ($library in 'frozen', 'Detours', 'gtl') { $options += '/I', "$external\$library\include" }
  $libraries += "$external\Detours\lib.X64\detours.lib", 'advapi32.lib', 'd3d12.lib'
  foreach ($glue in @('terrain_glue.exe', $game), @('terrain_glue_planted.exe', $planted)) {
    $headers = $glue[1].Replace('\', '/')
    & $clang @options "/DTERRAIN_BAKE_HEADER=<$headers/rt_terrain_bake.hpp>" "/DSHARPER_GROUND_HEADER=<$headers/sharper_ground.hpp>" "$PSScriptRoot\glue_tests.cpp" "/Fe:$($glue[0])" /link /OPT:REF /OPT:ICF @libraries
    if ($LASTEXITCODE -ne 0) { throw "$($glue[0]) did not compile" }
  }
  if ($Step -eq 'build') { exit 0 }
}
$record = $null
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
if (-not $NoLock) {
  Import-Module $lockModule -Force
  # Measured with the first frame: 2048 0.92 GiB, 4096 3.62 GiB: the small-job lane.
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_terrain_bake $Size $Mode (GPU)" -Kind $(if ($Mode -eq 'glue_in_flight') { 'exclusive' } else { 'shared' }) -SettleS 0 -NeedVramGb $(if ($Size -eq 4096) { 4 } else { 1.5 }) -NeedRamGb 1
}
$programs = @(switch ($Mode) {
  'glue' { @('terrain_glue.exe', 'glue'), @('terrain_glue_planted.exe', 'planted') }
  'glue_in_flight' { , @('terrain_glue.exe', 'in_flight') }
  default { , @('terrain_bake.exe', $Mode) }
})
try {
  $failed = $false
  foreach ($program in $programs) {
    & (Join-Path $OutDir $program[0]) $repairRoot $GameShaders $ModShaders $Size $OutDir $program[1] $(if ($Old -ne '') { 'pair' }) | Tee-Object -FilePath (Join-Path $OutDir "last_run_${Size}_$($program[1]).txt")
    $failed = $failed -or $LASTEXITCODE -ne 0
  }
  if ($failed) { throw 'The terrain bake test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
