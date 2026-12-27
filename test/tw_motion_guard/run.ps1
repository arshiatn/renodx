# The twattila add-on's motion guards (tests.cpp) on the graphics card and the CPU, this tree against pinned parents:
# - the in-draw path (R-1965, dxbc.hpp) against $DrawBase's dxbc.hpp (R-1965's parent: the unguarded div), copied beside
#   the exe as dxbc_base.hpp in namespace twattila::dxbc_base;
# - the camera and redraw paths (R-1969, aa_dlaa_prepare.cs_5_0.hlsl, motion.hlsli) against $PathBase's twattila folder
#   (R-1969's parent: R-872's max(w, 1e-6)), extracted into base_src beside the exe;
# - our TAA's camera reprojection (R-1973, aa_taa_resolve.cs_5_0.hlsl) against $TaaBase's twattila folder (R-1973's
#   parent: both divides unguarded), extracted into taa_base_src.
# Byte gate H first (R-1969's, its base moved to each change's parent: R-1969's run against 86de0f28d passed with its four
# shaders, S\coord_1217\r1969\run_2.log; R-1973's against d40a14e07 with aa_taa_resolve; the join of atn-mods and the helper
# branch, R-2348, against its atn-mods parent with rt_debug; lane S04-upscale's against 52651d034; the motion lane's first
# step, R-2322a M8, against 535bd2a47; now the draws' own view depth, R-2381, and the far soldiers' cards, R-2654, against the join before both,
# a6d1fa785; now the grass's place seen from last frame's eye and the thing turned half round, against f6a6bdb4a, the last commit in front of both,
# which has the campaign map's own scale in every shader that looks places up; now the view depth's change in the motion's third
# channel, R-2381, against the joined road in front of it, 6483bf7c1, which has both and R-2992's prepare pass): every add-on shader the build
# compiles (src\games\<add-on>\**\<name>.<p|c|v>s_<major>_<minor>.hlsl, CMakeLists.txt build_shader_target) whose
# includes reach an HLSL file changed since $GateBase, compiled by bin\fxc.exe with the build's Release flags from this
# tree and from $GateBase's files: the ones whose bytes differ are exactly those named in $IntendedShaders, every one of
# them (in every add-on that has it); every other one is byte-equal; every compile succeeds in both. dxc's shaders (the
# helper's) are counted and left to the helper's own byte check. A shader $GateBase does not have has no bytes to compare:
# it must be named in $NewShaders; one whose base side cannot compile, in $NoBaseShaders. A later change moves $GateBase to
# its own parent and updates the lists.
# The gate's scope is the motion lane's files ($GateFiles): on a joined tree another lane's HLSL changes are this tree's text
# on both sides (named in the gate's line), so only the motion lane's show. The base side compiles from a mirror of what
# its own includes reach ($GateBase's text for the scope's changed files, this tree's for the rest): a file whose include
# moved elsewhere (lane S03's hdr_to_screen.hlsli, 12-20) is followed where the base has it, and a shader that reaches a
# changed file in either tree is a unit.
# The exe in tools\tw\testbin\tw_motion_guard\<worktree> (the maintainer's excluded folder) or -OutDir, run under tw_run_on_card.ps1's
# shared ticket (-NoLock: the caller holds it). The dxbc byte gate reads every .cso of
# the Total War dumps (bin\cmd_Decompiler-1.3.16\dump_shader_*_pack). 2.1 GB of RAM at its peak, all
# processes (12-22): the run stops below 3.5 GB free RAM. The past hosts' row (ruling V31) and its control print
# before the build.
# -Step build (through tools\tw\lab\build_lock.py): the build, byte gate H and the past hosts; -Step run: the rows of the last
# build that passed them (no build slot is held while they wait for the card); all: both.
# RENODX_TW_TEST_PARTS=<digits>: some of the rows alone; the verdict names them.
# -DryRun: build, list byte gate H's shaders, print the plan, exit 0.
param([ValidateSet('build', 'run', 'all')][string]$Step = 'all', [switch]$DryRun, [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)  # git show's bytes as they are
$DrawBase = 'fac8913cf'
$PathBase = '86de0f28d'
$TaaBase = 'd40a14e07'
$GateBase = '6483bf7c1'
# Every draw's motion with last frame's record (MotionBefore's third number), the battle sea's and the soldiers' passes.
# The rigid things drawn again: the campaign map's sky dome (motion_past.hlsli MotionPastRigidPlacement, 2a2f3aa54).
$IntendedShaders = @(
  'motion_draw_branch_sm3_past.vs_4_0.hlsl', 'motion_draw_branch_sm41_past.vs_4_1.hlsl', 'motion_draw_branch_sm5_past.vs_5_0.hlsl',
  'motion_draw_cloth_sm3_past.vs_4_0.hlsl', 'motion_draw_cloth_sm41_past.vs_4_1.hlsl', 'motion_draw_grass00_past.vs_5_0.hlsl', 'motion_draw_grass01_past.vs_4_0.hlsl',
  'motion_draw_imposter_sm3_past.vs_4_0.hlsl', 'motion_draw_imposter_sm41_past.vs_4_1.hlsl', 'motion_draw_leaf_sm3_past.vs_4_0.hlsl',
  'motion_draw_leaf_sm41_past.vs_4_1.hlsl', 'motion_draw_leaf_sm5_past.vs_5_0.hlsl', 'motion_draw_ocean_coast_past.vs_4_0.hlsl',
  'motion_draw_ocean_deep_past.vs_4_0.hlsl', 'motion_draw_ocean_past.vs_4_0.hlsl', 'motion_draw_ocean_sea.vs_4_0.hlsl', 'motion_draw_ocean_shallow_sm3_past.vs_4_0.hlsl',
  'motion_draw_ocean_shallow_sm4_past.vs_4_0.hlsl', 'motion_draw_ocean_tdd_past.vs_4_0.hlsl', 'motion_draw_ocean_tdd_sea.vs_4_0.hlsl',
  'motion_draw_rigid_blend_sm3_past.vs_4_0.hlsl', 'motion_draw_rigid_blend_wind_sm3_past.vs_4_0.hlsl', 'motion_draw_rigid_sm3_past.vs_4_0.hlsl',
  'motion_draw_rigid_sm41_past.vs_4_1.hlsl', 'motion_draw_rope_sm3_past.vs_4_0.hlsl', 'motion_draw_sail_sm3_past.vs_4_0.hlsl', 'motion_draw_sail_sm41_past.vs_4_1.hlsl',
  'motion_draw_sail_symbol_sm3_past.vs_4_0.hlsl', 'motion_draw_sail_symbol_sm41_past.vs_4_1.hlsl', 'motion_draw_unit_4_bones_dismember_sm3_past.vs_4_0.hlsl',
  'motion_draw_unit_4_bones_dismember_sm41_past.vs_4_1.hlsl', 'motion_draw_unit_4_bones_sm3_past.vs_4_0.hlsl', 'motion_draw_unit_4_bones_sm41_past.vs_4_1.hlsl',
  'motion_draw_unit_dismember_sm3_past.vs_4_0.hlsl', 'motion_draw_unit_dismember_sm41_past.vs_4_1.hlsl', 'motion_draw_unit_sm3_past.vs_4_0.hlsl',
  'motion_draw_unit_sm41_past.vs_4_1.hlsl', 'motion_sea_pixels.cs_5_0.hlsl', 'soldier_pixels.cs_5_0.hlsl', 'soldier_pixels_depth.cs_5_0.hlsl',
  'motion_rigid_sm3_past.vs_4_0.hlsl', 'motion_rigid_sm41_past.vs_4_1.hlsl', 'motion_rigid_blend_sm3_past.vs_4_0.hlsl', 'motion_rigid_blend_wind_sm3_past.vs_4_0.hlsl'
)
# Attila's alone: a pixel of the sky's depth is a direction (TW_AA_SKY_AT_INFINITY, f0dda7ef3; the other games define it 0, so theirs stay equal).
$IntendedAttila = @('aa_dlaa_prepare.cs_5_0.hlsl')
# No comparable base: none.
$NoBaseShaders = @()
# The motion lane's files: its shaders, the debug view, the soldiers' passes, and DLSS's prepare pass (its twin alone reads the third channel).
$GateFiles = '^src/games/twattila/(motion[^/]*|aa_dlaa_finish\.cs_5_0|aa_dlaa_prepare[^/]*|soldier_pixels[^/]*)\.hlsli?$'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_motion_guard') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $repairRoot
$baseRoot = Join-Path $testBuild 'base_src'
$taaBaseRoot = Join-Path $testBuild 'taa_base_src'
# Without Divinity 2's: its patches changed after $DrawBase (b54a4609b), so its rows here fail for every tree since.
$dumps = @(Get-ChildItem -LiteralPath 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16' -Directory -Filter 'dump_shader_*_pack' | Where-Object { $_.Name -notmatch 'divinity' } | ForEach-Object { $_.FullName })
# Attila's blood pack and The Dawnless Days: shaders the main dump lacks.
$dumps += @('twattila', 'twattila_tdd' | ForEach-Object { "$env:USERPROFILE\.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs\$_\cso" })
$builtStamp = Join-Path $testBuild 'gates_passed.txt'  # written when byte gate H and the past hosts passed on this build
$rows = if ($env:RENODX_TW_TEST_PARTS) { "the rows of parts $env:RENODX_TW_TEST_PARTS ALONE (RENODX_TW_TEST_PARTS)" } else { 'every row' }

# The rows, on the card; the exit code of the first program that failed in $LASTEXITCODE.
function Invoke-Rows {
  $folders = @($repairRoot, $baseRoot, $taaBaseRoot) | ForEach-Object { Join-Path $_ 'src\games\twattila' }
  $env:RENODX_TW_TEST_MAX_PRIVATE_GB = '6'  # past it the exe stops (it took 33 GB before 12-22)
  # The dxbc byte gate (part 0) is the processor's, 28,613 shaders: its time is the PC's load (3.9 min beside 14 builds on 12-24,
  # and nothing left for the rows of one 4-minute program). So it runs apart and the rows' limit starts with their own program.
  $asked = $env:RENODX_TW_TEST_PARTS
  try {
    foreach ($parts in $(if ($asked) { $asked } else { '0', '123456' })) {
      $minutes = $(if ($parts.Contains('0')) { 15 } else { 4 })
      "tw_motion_guard: parts $parts, stopped after $minutes min"
      $env:RENODX_TW_TEST_PARTS = $parts
      Invoke-OnCard (Join-Path $testBuild 'motion_guard.exe') ($folders + $dumps) -Minutes $minutes -VramGb 3 -RamGb 3 -NoLock:$NoLock
      if ($LASTEXITCODE -ne 0) { break }
    }
  } finally {
    $env:RENODX_TW_TEST_PARTS = $asked
  }
}

if ($Step -eq 'run') {
  if (-not (Test-Path -LiteralPath $builtStamp)) { throw "no build in $testBuild that passed byte gate H and the past hosts: -Step build first" }
  Invoke-Rows
  if ($LASTEXITCODE -ne 0) { throw "motion guard test failed (exe exit $LASTEXITCODE)" }
  "MOTION GUARD: $rows PASS (byte gate H and the past hosts passed with the build of $(Get-Content -Raw -LiteralPath $builtStamp))"
  return
}
if (Test-Path -LiteralPath $builtStamp) { Remove-Item -LiteralPath $builtStamp -Force -Confirm:$false }
$NewShaders = @('aa_dlaa_prepare_depth.cs_5_0.hlsl')
$text = (& git -C $repairRoot show "${DrawBase}:src/games/twattila/dxbc.hpp") -join "`n"
if ($LASTEXITCODE -ne 0) { throw "git show ${DrawBase}:dxbc.hpp failed" }
$opening = 'namespace twattila::dxbc {'
if (([regex]::Matches($text, [regex]::Escape($opening))).Count -ne 1) { throw "the base's dxbc.hpp has no single '$opening'" }
[IO.File]::WriteAllText((Join-Path $testBuild 'dxbc_base.hpp'), $text.Replace($opening, 'namespace twattila::dxbc_base {'))
"in-draw base $DrawBase, camera / redraw base $PathBase, TAA base $TaaBase, byte gate H base $GateBase"

# Byte gate H: the include graph of every HLSL file under src (an include resolves from its file's folder).
$includePattern = [regex]'(?m)^\s*#\s*include\s+"([^"]+)"'
$includes = @{}
foreach ($file in Get-ChildItem -LiteralPath (Join-Path $repairRoot 'src') -Recurse -File -Include '*.hlsl', '*.hlsli', '*.h') {
  $includes[$file.FullName] = @($includePattern.Matches([IO.File]::ReadAllText($file.FullName)) |
    ForEach-Object { [IO.Path]::GetFullPath((Join-Path $file.DirectoryName $_.Groups[1].Value)) })
}
$changed = @{}
$others = [Collections.Generic.List[string]]::new()  # other lanes' (a joined tree)
foreach ($path in @(& git -C $repairRoot diff --name-only $GateBase -- src | Where-Object { $_ -match '\.hlsli?$' })) {
  if ($path -notmatch $GateFiles) { $others.Add($path); continue }
  $changed[[IO.Path]::GetFullPath((Join-Path $repairRoot $path))] = $path
}
if ($LASTEXITCODE -ne 0 -or -not $changed.Count) { throw "no HLSL file of the motion lane changed since $GateBase" }
$added = @(& git -C $repairRoot diff --name-only --diff-filter=A $GateBase -- src | Where-Object { $_ -match $GateFiles })
# The base side's include graph: $GateBase's text where the scope changed a file (the scope's added files are not there), this
# tree's elsewhere.
$baseTexts = @{}
$baseIncludes = @{}
foreach ($path in $changed.Keys) {
  if ($added -contains $changed[$path]) { continue }
  $baseTexts[$path] = (& git -C $repairRoot show "${GateBase}:$($changed[$path])") -join "`n"
  if ($LASTEXITCODE -ne 0) { throw "git show ${GateBase}:$($changed[$path]) failed" }
  $folder = Split-Path -Parent $path
  $baseIncludes[$path] = @($includePattern.Matches($baseTexts[$path]) | ForEach-Object { [IO.Path]::GetFullPath((Join-Path $folder $_.Groups[1].Value)) })
}
# Every file `start` reaches in this tree or (-Base) in $GateBase's. An include of a file the side does not have sits in an #if
# the compiles skip (CMAA2.hlsl's macro file): a needed one fails that side's compile below.
function Get-IncludeClosure([string]$start, [switch]$Base) {
  $closure = @{ $start = $true }
  $queue = [Collections.Generic.Queue[string]]::new()
  $queue.Enqueue($start)
  while ($queue.Count) {
    $from = $queue.Dequeue()
    foreach ($included in @($(if ($Base -and $baseIncludes.ContainsKey($from)) { $baseIncludes[$from] } else { $includes[$from] }))) {
      if (-not $included -or $closure.ContainsKey($included)) { continue }
      if (-not $(if ($Base -and $changed.ContainsKey($included)) { $baseTexts.ContainsKey($included) } else { Test-Path -LiteralPath $included })) { continue }
      $closure[$included] = $true
      $queue.Enqueue($included)
    }
  }
  return $closure
}
$addedShaders = @($added | Where-Object { $_ -match '\.hlsl$' } | ForEach-Object { Split-Path -Leaf $_ } | Sort-Object -Unique)
if (Compare-Object $addedShaders $NewShaders) { throw "new shaders since ${GateBase}: $($addedShaders -join ', '); named: $($NewShaders -join ', ')" }
$units = [Collections.Generic.List[object]]::new()
$mirrored = @{}
$dxcShaders = 0
foreach ($file in $includes.Keys) {
  $name = Split-Path -Leaf $file
  if ($name -notmatch '\.([pcv]s)_(\d)_(\d|x)\.hlsl$' -or (Split-Path -Leaf (Split-Path -Parent $file)).StartsWith('.')) { continue }
  if ($NewShaders -contains $name) { continue }
  $stage, $major, $minor = $Matches[1], $Matches[2], $Matches[3]
  $closure = Get-IncludeClosure $file
  $baseClosure = Get-IncludeClosure $file -Base
  if (-not @(@($closure.Keys) + @($baseClosure.Keys) | Where-Object { $changed.ContainsKey($_) }).Count) { continue }
  if ([int]$major -ge 6 -or $minor -eq 'x') { ++$dxcShaders; continue }
  $units.Add([pscustomobject]@{ File = $file; Target = "${stage}_${major}_${minor}"; Major = $major; Minor = $minor })
  foreach ($path in $baseClosure.Keys) { $mirrored[$path] = $true }
}
$addons = @($units | ForEach-Object { ($_.File.Substring($repairRoot.Length + 1) -split '\\')[2] } | Sort-Object -Unique)
"byte gate H: $($units.Count) shaders in $($addons.Count) add-ons reach the $($changed.Count) changed files ($(@($changed.Values) -join ', ')); $dxcShaders dxc shaders do too, not compiled here; the base side's mirror $($mirrored.Count) files, $(@($mirrored.Keys | Where-Object { $baseTexts.ContainsKey($_) }).Count) of them ${GateBase}'s"
"  other lanes' HLSL changes, this tree's on both sides: $(if ($others.Count) { $others -join ', ' } else { 'none' })"

# Past hosts (ruling V31): an add-on whose Install sets past_compute_shader names the _past twin of every motion shader that has
# one, so what ships is what tw_motion_rigid compiles (V22's key, the capture's draw slot, is in motion_capture_past alone).
# CONTROL: today's capture line (addon.cpp `.capture_pixel_shader = __motion_capture,`) must be found.
function Get-PastHostSlips([string]$addon, [string]$folder) {
  $stems = @(Get-ChildItem -LiteralPath $folder -File -Filter '*.hlsl' | ForEach-Object { $_.Name -replace '\.\w+_\d_\w\.hlsl$', '' })
  return @([regex]::Matches($addon, '\b__(motion_\w+)') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique |
    Where-Object { -not $_.EndsWith('_past') -and $stems -contains "$($_)_past" })
}
$pastHosts = 0
$slips = [Collections.Generic.List[string]]::new()
foreach ($addon in Get-ChildItem -Path (Join-Path $repairRoot 'src\games\*\addon.cpp') -File) {
  $addonText = [IO.File]::ReadAllText($addon.FullName)
  if ($addonText -notmatch '\.past_compute_shader\s*=') { continue }
  ++$pastHosts
  Get-PastHostSlips $addonText $addon.DirectoryName | ForEach-Object { $slips.Add("$(Split-Path -Leaf $addon.DirectoryName) __$_") }
}
$attilaAddon = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\addon.cpp'))
$todaysLine = $attilaAddon.Replace('.capture_pixel_shader = __motion_capture_past,', '.capture_pixel_shader = __motion_capture,')
$hostsRight = $pastHosts -ne 0 -and -not $slips.Count
$controlFound = (Get-PastHostSlips $todaysLine (Join-Path $repairRoot 'src\games\twattila')) -contains 'motion_capture'
$pastPassed = $hostsRight -and $controlFound
"  $(if ($hostsRight) { 'PASS' } else { 'FAIL' }) past hosts: $pastHosts add-on(s) with past_compute_shader, names without their _past twin: $(if ($slips.Count) { $slips -join ', ' } else { 'none' })"
"  $(if ($controlFound) { 'PASS' } else { 'FAIL' }) CONTROL past hosts: today's capture line (__motion_capture) must be found"
$fxc = Join-Path $repairRoot 'bin\fxc.exe'
if (-not (Test-Path -LiteralPath $fxc)) { throw "no $fxc" }

$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot /I $testBuild "$PSScriptRoot\tests.cpp" /Fe:motion_guard.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'motion guard test compile failed' }
if ($DryRun) {
  $units | ForEach-Object { "  $($_.File.Substring($repairRoot.Length + 1)) ($($_.Target))" }
  "DRY RUN: byte gate H ($($units.Count) shaders x 2 fxc compiles), the dxbc byte gate over $($dumps.Count) dumps, R-1965's rows A-E and smoke x ps_4_0 / ps_4_1 / ps_5_0, R-1969's camera rows A-E (3 shaders x 2 bindings), redraw rows A-E (3 shaders) and redraw smoke (3 shaders x 4 rows x 2 bindings), R-1973's TAA rows T-A..T-F (5 shaders), ramp rows and smoke (6 cases x 3 frames x 2 chains) on the graphics card at 3840 x 2160 (~5-10 CPU min, ~2 GB RAM, < 0.1 GB written); exit 0"
  return
}
$free = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
if ($free -lt 3584) { throw "only $free MB free RAM (3584 needed)" }
"free RAM $free MB"

# Byte gate H's base side: every file its shaders reach there, from $GateBase where the scope changed it, else this tree's.
$gateSource = Join-Path $testBuild 'gate_src'
$gateRoot = Join-Path $testBuild 'gate_cso'
foreach ($folder in @($gateSource, $gateRoot, $baseRoot, $taaBaseRoot)) {
  if (Test-Path -LiteralPath $folder) { Remove-Item -LiteralPath $folder -Recurse -Force }
}
foreach ($path in $mirrored.Keys) {
  $copy = Join-Path $gateSource $path.Substring($repairRoot.Length + 1)
  New-Item -ItemType Directory -Force -Path (Split-Path -Parent $copy) | Out-Null
  if ($baseTexts.ContainsKey($path)) {
    [IO.File]::WriteAllText($copy, $baseTexts[$path] + "`n")
  } else {
    Copy-Item -LiteralPath $path -Destination $copy
  }
}
# The rows' CONTROL folders: each base's twattila folder as it was (the shaders include their own folder's files alone).
foreach ($base in @(@{ Root = $baseRoot; Commit = $PathBase }, @{ Root = $taaBaseRoot; Commit = $TaaBase })) {
  $archive = "$($base.Root).tar"
  & git -C $repairRoot archive --format=tar -o $archive $base.Commit -- src/games/twattila
  if ($LASTEXITCODE -ne 0) { throw "git archive $($base.Commit) failed" }
  New-Item -ItemType Directory -Force -Path $base.Root | Out-Null
  & "$env:SystemRoot\System32\tar.exe" -xf $archive -C $base.Root
  if ($LASTEXITCODE -ne 0) { throw "tar of $archive failed" }
  Remove-Item -LiteralPath $archive
}

# Six fxc compiles at a time (CMakeLists.txt's flags: /D __SHADER_TARGET_MAJOR / MINOR, /DNDEBUG, /Gec below 5_1).
$compiles = [Collections.Generic.List[object]]::new()
foreach ($unit in $units) {
  $relative = $unit.File.Substring($repairRoot.Length + 1)
  foreach ($side in @('tree', 'base')) {
    $source = if ($side -eq 'tree') { $unit.File } else { Join-Path $gateSource $relative }
    $out = Join-Path $gateRoot "$side\$($relative -replace '\\', '__').cso"
    $flags = "/D __SHADER_TARGET_MAJOR=$($unit.Major) /D __SHADER_TARGET_MINOR=$($unit.Minor) /DNDEBUG"
    if ([int]$unit.Major -lt 5 -or $unit.Minor -eq '0') { $flags += ' /Gec' }
    $compiles.Add([pscustomobject]@{ Unit = $unit; Side = $side; Out = $out; Arguments = "`"$source`" -T $($unit.Target) $flags /nologo /O3 /Qstrip_reflect -E main -Fo `"$out`"" })
  }
}
New-Item -ItemType Directory -Force -Path (Join-Path $gateRoot 'tree'), (Join-Path $gateRoot 'base') | Out-Null
$running = [Collections.Generic.List[object]]::new()
$failedCompiles = [Collections.Generic.List[string]]::new()
$noBase = [Collections.Generic.List[string]]::new()  # $NoBaseShaders whose base side failed for its reason
$next = 0
while ($next -lt $compiles.Count -or $running.Count) {
  while ($running.Count -lt 6 -and $next -lt $compiles.Count) {
    $start = [Diagnostics.ProcessStartInfo]::new($fxc, $compiles[$next].Arguments)
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $process = [Diagnostics.Process]::Start($start)
    $running.Add([pscustomobject]@{ Process = $process; Compile = $compiles[$next]; Output = $process.StandardOutput.ReadToEndAsync(); Errors = $process.StandardError.ReadToEndAsync() })
    ++$next
  }
  foreach ($job in @($running)) {
    if (-not $job.Process.HasExited) { continue }
    $job.Process.WaitForExit()
    if ($job.Process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $job.Compile.Out)) {
      $failedFile = $job.Compile.Unit.File.Substring($repairRoot.Length + 1)
      if ($job.Compile.Side -eq 'base' -and $NoBaseShaders -contains $failedFile -and $job.Errors.Result -match "undeclared identifier 'MOTION_KNOWN'") {
        $noBase.Add($failedFile)
      } else {
        $failedCompiles.Add("$($job.Compile.Side) $($job.Compile.Unit.File): $($job.Errors.Result.Trim())")
      }
    }
    [void]$running.Remove($job)
  }
  Start-Sleep -Milliseconds 50
}
$differ = @()
$equal = 0
foreach ($unit in $units) {
  $flat = $unit.File.Substring($repairRoot.Length + 1) -replace '\\', '__'
  $treeOut, $baseOut = (Join-Path $gateRoot "tree\$flat.cso"), (Join-Path $gateRoot "base\$flat.cso")
  if (-not (Test-Path -LiteralPath $treeOut) -or -not (Test-Path -LiteralPath $baseOut)) { continue }
  $treeBytes, $baseBytes = [IO.File]::ReadAllBytes($treeOut), [IO.File]::ReadAllBytes($baseOut)
  if ($treeBytes.Length -eq $baseBytes.Length -and [Linq.Enumerable]::SequenceEqual([byte[]]$treeBytes, [byte[]]$baseBytes)) {
    ++$equal
  } else {
    $differ += $unit
  }
}
$intended = @($units | Where-Object { $IntendedShaders -contains (Split-Path -Leaf $_.File) -or ($_.File -like '*\src\games\twattila\*' -and $IntendedAttila -contains (Split-Path -Leaf $_.File)) })
$unintended = @($differ | Where-Object { $intended -notcontains $_ })
$unchanged = @($intended | Where-Object { $differ -notcontains $_ })
$staleNoBase = @($NoBaseShaders | Where-Object { $noBase -notcontains $_ })
$failedCompiles | ForEach-Object { "  compile FAIL $_" }
$noBase | ForEach-Object { "  no comparable base (MOTION_KNOWN): $_" }
$staleNoBase | ForEach-Object { "  FAIL named without a comparable base, but its base side compiles or it reaches no changed file: $_" }
$differ | ForEach-Object { "  differs: $($_.File.Substring($repairRoot.Length + 1))" }
$unintended | ForEach-Object { "  FAIL unintended change: $($_.File.Substring($repairRoot.Length + 1))" }
$unchanged | ForEach-Object { "  FAIL intended but byte-equal: $($_.File.Substring($repairRoot.Length + 1))" }
$gatePassed = -not $failedCompiles.Count -and $intended.Count -and -not $unintended.Count -and -not $unchanged.Count -and -not $staleNoBase.Count
"  $(if ($gatePassed) { 'PASS' } else { 'FAIL' }) byte gate H: $($units.Count) shaders, $($differ.Count) differ (intended $($intended.Count)), $equal byte-equal, $($noBase.Count) without a comparable base (named $($NoBaseShaders.Count)), $($failedCompiles.Count) compiles failed"
Remove-Item -LiteralPath $gateRoot -Recurse -Force

$gates = "byte gate H $(if ($gatePassed) { 'PASS' } else { 'FAIL' }), past hosts $(if ($pastPassed) { 'PASS' } else { 'FAIL' })"
if ($gatePassed -and $pastPassed) { [IO.File]::WriteAllText($builtStamp, "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $(& git -C $repairRoot rev-parse --short=9 HEAD)") }
if ($Step -eq 'build' -or $env:RENODX_TW_TEST_STEP -eq 'build') {
  if (-not $gatePassed -or -not $pastPassed) { throw "motion guard test failed ($gates)" }
  "MOTION GUARD: $gates; the rows did not run (-Step run)"
  return
}
Invoke-Rows
if ($LASTEXITCODE -ne 0 -or -not $gatePassed -or -not $pastPassed) { throw "motion guard test failed (exe exit $LASTEXITCODE, $gates)" }
"MOTION GUARD: $gates, $rows PASS"
