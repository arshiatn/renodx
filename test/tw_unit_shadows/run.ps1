# Attila's soldier shadows under the rays (tests.cpp): the UnitDistances hook's index 16 in each state of Ray-Traced
# Shadows Only; Two Shadow Cascades Under Rays over the shadow setup's code in Attila's empire.retail.dll (Steam folder),
# then in Thrones of Britannia's where it is installed.
# Needs the Attila addon built in build32 (rt_scene.hpp includes its embedded shaders: build32\
# twattila.include). Run as x86 (the game's) and amd64. Part 8: Rome II's shadow cascades over its DLL where installed.
# -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\.
# -Step build (a build slot) / run (the card's ticket): one half; both without it. -Fault learned: what was learned of the shadow draws kept over a
# new sun map (clang's file overlay; no file of this tree is written): the test has to fail.
# -Include: the embedded shaders of another Attila build. -Fault: part 3c's planted faults, in a mirror of src in the test folder, each
# must fail at a line of 3b, 3c or 5b: `sun` (the sun's draw not noted without the helper, as before), `msaa` (the game's MSAA not
# asked), `drawn` (the rays' sun shadows count only while the map's casters are skipped), `map` (only while the map is known), `rows`, `frames` (under the game's MSAA the
# rows still ask for rays, for generated frames).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [string]$OutDir = '', [string]$Include = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both',
      [ValidateSet('', 'learned', 'sun', 'msaa', 'drawn', 'map', 'rows', 'frames')][string]$Fault = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_unit_shadows'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) "tw_unit_shadows_test_$Architecture$(if ($Fault) { "_$Fault" })"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$archBuild = Join-Path $repairRoot $(if ($Architecture -eq 'x86') { 'build32' } else { 'build' })  # this arch's build (R-910)
if ($Include -eq '') { $Include = "$archBuild\twattila.include" }
$detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
# The planted faults of -Fault sun .. frames: file, its text, the fault's text, the line that has to fail (both halves read it).
$name, $before, $after, $killedBy = @{
  sun = @('rt_scene.hpp', '  runtime.sun_drawn_frame = runtime.frame;', '', 'rays_shadow_the_sun|RaysShadowTheSun')
  msaa = @('rt_scene.hpp', '  if (game_msaa) return false;', '', 'rays_shadow_the_sun|RaysShadowTheSun')
  drawn = @('rt_scene.hpp', '  if (runtime.settings.sun_shadows && !runtime.masks_wait &&', '  if (runtime.settings.shadows_only && !runtime.masks_wait &&', 'answer_drawn')
  map = @('rt_scene.hpp', '  if (runtime.settings.sun_shadows && !runtime.masks_wait &&', '  if (internal::shadow_map.load(std::memory_order_relaxed) != 0 && !runtime.masks_wait &&', 'answer_after')
  rows = @('rt_scene.hpp', '  const bool dlaa = feature_settings::Upscaling(aa) && !dlaa_bridge::RaysRefused();', '  const bool dlaa = aa_rows.method >= 5.f;', 'rays_wanted')
  frames = @('feature_settings.hpp', '.frame_generation = (anti_aliasing::GameMsaa()        ? 0u', '.frame_generation = (false                             ? 0u', 'generated_wanted')
}[$Fault]
if ($Step -ne 'run') {
$overlay = @()
if ($Fault -eq 'learned') {
  $source = Join-Path $repairRoot 'src\games\twattila\shadow_pass.hpp'
  $text = [IO.File]::ReadAllText($source)
  $from = 'std::exchange(internal::learned_map, map) != map) {'
  if (([regex]::Matches($text, [regex]::Escape($from))).Count -ne 1) { throw 'the fault''s text is not in shadow_pass.hpp once' }
  [IO.File]::WriteAllText("$testBuild\shadow_pass.hpp", $text.Replace($from, 'std::exchange(internal::learned_map, map) != map && false) {'))
  [IO.File]::WriteAllText("$testBuild\fault.yaml", (ConvertTo-Json @{ version = 0; 'case-sensitive' = 'false'; 'use-external-names' = $false
    roots = @(@{ name = $source; type = 'file'; 'external-contents' = "$testBuild\shadow_pass.hpp" }) } -Depth 5))
  $overlay = @('-Xclang', '-ivfsoverlay', '-Xclang', "$testBuild\fault.yaml")
}
$sourceRoot = $repairRoot
if ($Fault -and $Fault -ne 'learned') {
  $sourceRoot = Join-Path $testBuild 'fault_src'
  foreach ($folder in 'src\games\twattila', 'src\games\twrome2', 'src\utils', 'src\shaders', 'src\mods', 'src\templates') {
    & robocopy (Join-Path $repairRoot $folder) (Join-Path $sourceRoot $folder) /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
  }
  $file = Join-Path $sourceRoot "src\games\twattila\$name"
  $text = [IO.File]::ReadAllText($file)
  if (([regex]::Matches($text, [regex]::Escape($before))).Count -ne 1) { throw "fault $Fault`: its text is not there exactly once" }
  [IO.File]::WriteAllText($file, $text.Replace($before, $after))
}
& 'C:\Program Files\LLVM\bin\clang-cl.exe' @overlay "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $sourceRoot /I $repairRoot /I $Include /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:unit_shadows.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Unit shadows test compile failed' }
}
if ($Step -eq 'build') { exit 0 }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if ($Fault -eq 'learned') {
  $lines = @(Invoke-OnCard (Join-Path $testBuild 'unit_shadows.exe')); $lines
  if ($LASTEXITCODE -eq 0 -or -not @($lines | Where-Object { $_ -match 'FAIL line \d+: pass::kinds\[5\]\.sun_only == 16 && !pass::kinds\[5\]\.mixed' }).Count) { throw 'planted fault not caught' }
  'planted fault: caught'; exit 0
}
if ($Fault) {
  if (-not $killedBy) { throw "fault $Fault`: no line named that it has to fail at" }
  $lines = @(Invoke-OnCard (Join-Path $testBuild 'unit_shadows.exe'))
  if ($env:RENODX_TW_TEST_STEP -eq 'build') { return $lines }
  $lines | Where-Object { $_ -match '^FAIL|^3c' }
  # Its own CHECK alone: the line that names what it breaks.
  if (@($lines | Where-Object { $_ -match "^FAIL.*($killedBy)" }).Count -eq 0) { throw "fault $Fault`: NOT KILLED" }
  "fault $Fault`: killed"
  exit 0  # not the faulty program's own exit code
}
Invoke-OnCard (Join-Path $testBuild 'unit_shadows.exe')
if ($LASTEXITCODE -ne 0) { throw 'Unit shadows test failed' }
# Thrones of Britannia (its shadow setup and Render the same code, its rows the same): parts 6 and 7 over its DLL too.
$thrones = 'C:\Games\Total War Saga Thrones of Britannia\empire.retail.dll'
if (Test-Path -LiteralPath $thrones) {
  Invoke-OnCard (Join-Path $testBuild 'unit_shadows.exe') $thrones
  if ($LASTEXITCODE -ne 0) { throw "Unit shadows test failed over Thrones' empire.retail.dll" }
}
