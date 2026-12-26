# twattila/rt_core.hpp's kept Light Bounce (tests.cpp: R-052, d_r052_1207 and its fix round r052c_1207) and its held one
# (R-907, d_r907_1209 section 10; tests_ryse.cpp: Ryse's caller): the static bars (B7, R-907's pins, the helper's
# PATH_KEEP_LIGHT pinned to dlaa_bridge.h's PATH_KEEP_LIGHT_FRAMES), then the tests on the GPU at 4K under a SHARED ticket
# of tools\tw's GPU lock: bounce_kept.exe once without RENODX_TW_BOUNCE_STEP (parts 1-2 on the
# player's path, P4 skipped) and once with it (P4, the readout), the rest with it. -Mutants: each mutant
# applied to a copy of src in the test folder (the worktree is never written), its static bars and its exe's run; each
# must fail with a FAIL line naming one of its Kills bars (the tests' CHECKs and the static bars name theirs), else NOT
# KILLED; one that does not build is BUILD FAILED; either fails the run. -Only M1,M2,...: those mutants alone (chunks:
# the src copy, about 70 MB, is mirrored by robocopy: only changed files written after the first run; each mutant's exe
# deleted after its run). The controls C1 (does not build) and C2 (M24 meant
# for P3 alone) run only when -Only names them, and each must fail the run.
# Needs a twattila build's include folder (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include
# (the x64 build's; the x86 test takes the same byte arrays); and for tests_ryse.exe (amd64 only) Ryse's, -RyseInclude,
# by default build\rysesonofrome.include. Test programs only in the maintainer's excluded folder, one a worktree.
# -DebugLayer: the D3D11 debug layer (its corruptions, errors and warnings fail the run). Every run fails on a display
# driver event in the System log (nvlddmkm, Display 4101) while its test program ran, which the program cannot see.
# RENODX_TW_TEST_STEP=build: built, not run; then -SkipBuild with the same arguments: run, not built (a build slot is not
# held while the run waits for its ticket).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$Include = '', [string]$RyseInclude = '',
      [switch]$Mutants, [string[]]$Only = @(), [switch]$DebugLayer, [string]$OutDir = '', [switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($RyseInclude -eq '') { $RyseInclude = Join-Path $repairRoot 'build\rysesonofrome.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_kept_$Architecture") (Split-Path -Leaf $repairRoot) }
$testRoot = Join-Path $repairRoot 'test\tw_bounce_kept'
$external = Join-Path $repairRoot 'external'
$ryse = ($Architecture -eq 'amd64')

# B7 and R-907's pins: the static bars over a source root (the worktree, or a mutant's copy). Returns the failed bars' lines.
function Test-StaticBars([string]$Root) {
  $games = Join-Path $Root 'src\games'
  $code = { param($file) @(Get-Content -LiteralPath $file | Where-Object { $_ -notmatch '^\s*//' }) }
  $count = { param($lines, $pattern) @($lines | Where-Object { $_ -match $pattern }).Count }
  $failed = @()
  $headers = @(Get-ChildItem -Path (Join-Path $games 'twattila'), (Join-Path $games 'rysesonofrome'), (Join-Path $games 'twshogun2completeedition') -Filter *.hpp)
  $old = ($headers | ForEach-Object { & $count (& $code $_.FullName) 'bounced_frame \+ 1' } | Measure-Object -Sum).Sum
  if ($old -ne 0) { $failed += "B7 'bounced_frame + 1' lines: $old (want 0)" }
  $core = & $code (Join-Path $games 'twattila\rt_core.hpp')
  if ((& $count $core 'applied_bounce_frame \+ 1 >=') -ne 1) { $failed += "B7 'applied_bounce_frame + 1 >=' lines: want 1" }
  $lately = & $count $core 'RaysBounceLately\(\)'
  if ($lately -ne 4) { $failed += "B7 'RaysBounceLately()' lines: $lately (want 4: its definition, Update's answer, Trace, the kept bounce without the sky)" }
  if ((& $count $core 'HELD_AFTER_SKY_FRAMES = 15;') -ne 1) { $failed += "R-907 'HELD_AFTER_SKY_FRAMES = 15;' lines: want 1" }
  foreach ($file in 'twattila\rt_core.hpp', 'twattila\light_bounce.hpp', 'rysesonofrome\light_bounce.hpp') {
    $held = & $count (& $code (Join-Path $games $file)) 'bool\* held'
    if ($held -ne 1) { $failed += "R-907 $file 'bool* held' lines: $held (want 1)" }
  }
  foreach ($file in 'twattila\light_bounce.hpp', 'rysesonofrome\light_bounce.hpp') {
    $lines = & $code (Join-Path $games $file)
    $field = & $count $lines 'bool traced_rays = false;'
    $reset = & $count $lines '^\s*objects\.traced_rays = false;'
    $argument = & $count $lines 'objects\.traced_rays, &held(\);|,)'
    $assignment = & $count $lines '^\s*objects\.traced_rays = rays;'
    # Attila's others: Shown()'s one-texel read of NRD's bounce, DenoiserSmooths, the held bounce's (held_rays), the block normal's, the
    # leaf rule's marks and the one mask's march before the sun draw (never rays).
    $known = $(if ($file -like 'twattila*') { 10 } else { 4 })
    if (@($field, $reset, $argument, $assignment | Where-Object { $_ -ne 1 }).Count -ne 0 -or (& $count $lines 'traced_rays') -ne $known) {
      $failed += "B7 $file traced_rays: field $field, reset $reset, argument $argument, assignment $assignment (want 1 each, $known lines)"
    }
  }
  # The readout's tile (r907fx2): light_bounce.hpp STEP_TILE = the shader's STEP_THREADS x STEP_TEXELS.
  $stepTile = [regex]::Match((Get-Content -LiteralPath (Join-Path $games 'twattila\light_bounce.hpp') -Raw), 'constexpr UINT STEP_TILE = (\d+);')
  $stepShader = Get-Content -LiteralPath (Join-Path $games 'twattila\light_bounce_step.cs_5_0.hlsl') -Raw
  $stepThreads = [regex]::Match($stepShader, '#define STEP_THREADS (\d+)')
  $stepTexels = [regex]::Match($stepShader, '#define STEP_TEXELS (\d+)')
  if (-not ($stepTile.Success -and $stepThreads.Success -and $stepTexels.Success) -or
      [int]$stepTile.Groups[1].Value -ne [int]$stepThreads.Groups[1].Value * [int]$stepTexels.Groups[1].Value) {
    $failed += "R-907 step tile: STEP_TILE $($stepTile.Groups[1].Value), the shader's $($stepThreads.Groups[1].Value) x $($stepTexels.Groups[1].Value) (want equal)"
  }
  # The step's roundings: STEP_RELATIVE's count = STEP_TEXELS^2 adds in a thread + log2(STEP_THREADS^2) tree levels
  # (an 8 x 8 split keeps STEP_TILE 64 but rounds 70 times).
  $stepRelative = [regex]::Match((Get-Content -LiteralPath (Join-Path $games 'twattila\light_bounce.hpp') -Raw), 'constexpr double STEP_RELATIVE = (\d+)\.0 / 16777216\.0;')
  if ($stepThreads.Success -and $stepTexels.Success) {
    $groupThreads = [int]$stepThreads.Groups[1].Value * [int]$stepThreads.Groups[1].Value
    $levels = [Math]::Log($groupThreads, 2)
    $roundings = [int]$stepTexels.Groups[1].Value * [int]$stepTexels.Groups[1].Value + $levels
    if (-not $stepRelative.Success -or $levels -ne [Math]::Floor($levels) -or [int]$stepRelative.Groups[1].Value -ne $roundings) {
      $failed += "R-907 step roundings: STEP_RELATIVE $($stepRelative.Groups[1].Value) x 2^-24, the shader's $($stepTexels.Groups[1].Value)^2 + log2($groupThreads) = $roundings (want equal)"
    }
  }
  $shown = & $count (& $code (Join-Path $games 'rysesonofrome\light_bounce.hpp')) 'history_shown'
  if ($shown -ne 4) { $failed += "R-907 Ryse history_shown lines: $shown (want 4: field, reset, input, set)" }
  if ((& $count (& $code (Join-Path $games 'twattila\rt_scene.hpp')) '\|\| !PathsReplaceAmbient\(\)\) return \{\};') -ne 1) {
    $failed += "B7 OnPathAmbientDraw's PathsReplaceAmbient(): want 1"
  }
  # SHOULD 2: the add-on's keep ends within the helper's learned-light keep, one value (dlaa_bridge.h) for both.
  $bridge = Get-Content -LiteralPath (Join-Path $games 'twattila\dlaa_bridge.h') -Raw
  $match = [regex]::Match($bridge, 'constexpr uint32_t PATH_KEEP_LIGHT_FRAMES = (\d+);')
  $helper = & $code (Join-Path $games 'twattila\dlaa_helper\rt_d3d12.hpp')
  $keeps = @($helper | ForEach-Object { [regex]::Matches($_, 'path_ambient_frame_ \+ (\d+) >= frame') } | ForEach-Object { $_.Groups[1].Value })
  if (-not $match.Success -or $keeps.Count -ne 3 -or @($keeps | Where-Object { $_ -ne $match.Groups[1].Value }).Count -ne 0) {
    $failed += "helper pin: PATH_KEEP_LIGHT_FRAMES $($match.Groups[1].Value), the helper's keeps: $($keeps -join ', ') (want 3: the own sky's history, the light kept, its age; each that value)"
  }
  # R-1652: the games whose own passes call TraceLightBounce (tests.cpp part 7 plays their two orders).
  $once = { param($file, $lines, $texts) foreach ($text in $texts) { $found = & $count $lines ([regex]::Escape($text)); if ($found -ne 1) { "S7 $file '$text' lines: $found (want 1)" } } }
  foreach ($game in 'divinity2originalsindefinitive', 'divinityoriginalsinenhanced') {
    $lines = & $code (Join-Path $games "$game\ray_tracing.hpp")
    $failed += @(& $once $game $lines @('bounce.traced_rays, &held)', 'bounce.resolved[shown]', 'bounce.resolved_positions[shown]', '(history_continues ? 1.f : 0.f)', '(held ? previous : current)',
                                       'history_stands && paths_sky == bounce.paths_sky', 'bounce.traced_rays = false;'))
    if ((& $count $lines 'PathsBringSky') -ne 0) { $failed += "S7 $game PathsBringSky: want none" }
  }
  $lines = & $code (Join-Path $games 'expeditionsrome\ray_tracing.hpp')
  $failed += @(& $once 'expeditionsrome' $lines @('(history_continues ? 1.f : 0.f)', 'paths_sky = runtime.path_ambient_on', 'state.resolved_index = current',
                                                'state.resolved_frame + 1 == frame && paths_sky == state.resolved_sky'))
  $sky = @($lines | Select-String -SimpleMatch 'paths_sky = runtime.path_ambient_on' | ForEach-Object { $_.LineNumber })
  $resolve = @($lines | Select-String -SimpleMatch 'state.resolved_index = current' | ForEach-Object { $_.LineNumber })
  if ($sky.Count -ne 1 -or $resolve.Count -ne 1 -or $sky[0] -ge $resolve[0]) { $failed += 'S7 expeditionsrome: the paths'' sky is asked for before the resolve' }
  return $failed
}

$static = @(Test-StaticBars $repairRoot)
if ($static.Count -ne 0) { $static | ForEach-Object { Write-Host "FAIL $_" }; throw 'Bounce kept static bars failed' }
Write-Host 'B7 static bars, R-907 pins and the helper pin: ok'

$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
# `$Source`: tests.cpp (twattila's embedded shaders) or tests_ryse.cpp (Ryse's).
function Build-Test([string]$Root, [string]$Source, [string]$Exe) {
  $embed = if ($Source -eq 'tests_ryse.cpp') { $RyseInclude } else { $Include }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 `
    -Wno-deprecated-declarations /I $Root /I $repairRoot /I $embed /I "$external\reshade" /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\$Source" "/Fe:$Exe" /link /OPT:REF /OPT:ICF `
    "$external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib | Out-Host
  return $LASTEXITCODE
}

# The mutants (r052c_1207 fix round 4.4; R-907 d_r907_1209 10.4; recheck2: M35 presents counted in place of calls, M36
# the request's sky tidied to paths_replace): file, the text
# replaced (exactly once; Old2 / New2 a second place), its replacement, its exe (Ryse: tests_ryse), the bars meant to kill it.
$mutantList = @(
  @{ Name = 'M1'; File = 'twattila\rt_core.hpp'; Kills = 'B1 B2'
     Old = 'runtime.path_ambient_on && internal::RaysBounceLately();'
     New = 'runtime.path_ambient_on && runtime.bounced_frame != UINT64_MAX && runtime.bounced_frame + 1 >= runtime.frame;' },
  @{ Name = 'M2'; File = 'twattila\rt_core.hpp'; Kills = 'B1 B2 B3 B4'
     Old = "    if (runtime.frame - runtime.bounced_frame <= PATHS_KEPT_FRAMES) {`n      runtime.applied_bounce_frame = runtime.frame;`n    }"
     New = "    if (runtime.frame - runtime.bounced_frame <= PATHS_KEPT_FRAMES) {`n    }" },
  @{ Name = 'M3'; File = 'twattila\rt_core.hpp'; Kills = 'B2'; Old = '!traced_kept || (!replacing && !torches_dark && !plain) ||'; New = '!traced_kept ||' },
  @{ Name = 'M4'; File = 'twattila\rt_core.hpp'; Kills = 'B2'; Old = '!traced_kept || (!replacing && !torches_dark && !plain) ||'; New = '(!replacing && !torches_dark && !plain) ||' },
  @{ Name = 'M5'; File = 'twattila\rt_core.hpp'; Kills = 'B2 B4'
     Old = 'if (runtime.frame - runtime.bounced_frame <= PATHS_KEPT_FRAMES) {'; New = 'if (true) {' },
  @{ Name = 'M6'; File = 'twattila\rt_core.hpp'; Kills = 'B1 B2 B4'
     Old = 'runtime.frame - runtime.bounced_frame <= PATHS_KEPT_FRAMES'; New = 'runtime.frame - runtime.bounced_frame < PATHS_KEPT_FRAMES' },
  @{ Name = 'M8'; File = 'twattila\rt_core.hpp'; Kills = 'B7'
     Old = '&& runtime.settings.path_tracing && RaysBounceLately();'; New = '&& runtime.settings.path_tracing && runtime.bounced_frame + 1 == runtime.frame;' },
  @{ Name = 'M9b'; File = 'twattila\rt_core.hpp'; Kills = 'B5 B8'
     Old = "internal::RaysBounceLately();`n  internal::PublishAmbientReplaced();"; New = 'internal::RaysBounceLately();' },
  @{ Name = 'M9c'; File = 'twattila\rt_core.hpp'; Kills = 'B8'; Old = "!hold;`n  PublishAmbientReplaced();"; New = '!hold;' },
  @{ Name = 'M10'; File = 'twattila\light_bounce.hpp'; Kills = 'P2 B7'
     Old = "  objects.traced_rays = false;`n  objects.light_desc = light_desc;"; New = '  objects.light_desc = light_desc;' },
  @{ Name = 'M11'; File = 'twattila\rt_core.hpp'; Kills = 'B9'
     Old = "      runtime.applied_bounce_frame = runtime.frame;`n    }"; New = "      runtime.applied_bounce_frame = runtime.frame;`n      runtime.bounced_frame = runtime.frame;`n    }" },
  @{ Name = 'M12'; File = 'twattila\rt_core.hpp'; Kills = 'B2 B3'; Old = ' || runtime.bounce_size != std::array{width, height}'; New = '' },
  @{ Name = 'M13'; File = 'twattila\rt_core.hpp'; Kills = 'B2 B3'; Old = ' || runtime.bounce_scale != scale) {'; New = ') {' },
  @{ Name = 'M14'; File = 'twattila\light_bounce.hpp'; Kills = 'P2'; Old = 'objects.traced_rays = rays;'; New = 'objects.traced_rays = true;' },
  @{ Name = 'M15'; File = 'twattila\rt_core.hpp'; Kills = 'B1 B2 B10'
     Old = 'return runtime.applied_bounce_frame != UINT64_MAX && runtime.applied_bounce_frame + 1 >= runtime.frame;'
     New = 'return runtime.bounced_frame != UINT64_MAX && runtime.bounced_frame + 1 >= runtime.frame;' },
  @{ Name = 'M16'; File = 'twattila\rt_core.hpp'; Kills = 'R1 R3 B7'
     Old = 'return runtime.paths_replace;'; New = 'return runtime.settings.path_ambient && runtime.path_ambient_on && RaysBounceLately();' },
  @{ Name = 'M17'; File = 'twattila\rt_core.hpp'; Kills = 'H1 R1 R3'
     Old = 'const bool hold = shows_last && '; New = 'const bool hold = can_hold && ' },
  @{ Name = 'M18'; File = 'twattila\rt_core.hpp'; Kills = 'H1 R3'
     Old = 'const bool history_stands = (held != nullptr && *held);'; New = 'const bool history_stands = (held != nullptr);' },
  @{ Name = 'M19'; File = 'twattila\rt_core.hpp'; Kills = 'H1 R1'
     Old = 'const bool can_hold = history_stands && runtime.bounce_call_frame + 1 == runtime.frame'; New = 'const bool can_hold = history_stands' },
  @{ Name = 'M20'; File = 'twattila\rt_core.hpp'; Kills = 'H1 R1'
     Old = "`n                        && runtime.bounce_call_layout == layout && "; New = "`n                        && " },
  @{ Name = 'M21'; File = 'twattila\rt_core.hpp'; Kills = 'H1'
     Old = 'runtime.plain_resolves = 0;  // its bounce brought'; New = '// its bounce brought' },
  # R-2433 (part 1d): the torches' frame not kept; kept with no trace of this frame; with the shadows alone in the bounce; its
  # sky counted though the bounce had none.
  @{ Name = 'M42'; File = 'twattila\rt_core.hpp'; Kills = 'T1'
     Old = '(!replacing && !torches_dark && !plain)'; New = '(!replacing && !plain)' },
  @{ Name = 'M43'; File = 'twattila\rt_core.hpp'; Kills = 'T2'
     Old = 'torches_dark = runtime.traced_frame == runtime.frame && runtime.lights_in_bounce == 1;'; New = 'torches_dark = runtime.lights_in_bounce == 1;' },
  @{ Name = 'M44'; File = 'twattila\rt_core.hpp'; Kills = 'T2'
     Old = 'runtime.lights_in_bounce == 1;'; New = 'runtime.lights_in_bounce != 0;' },
  @{ Name = 'M45'; File = 'twattila\rt_core.hpp'; Kills = 'T4'
     Old = "    if (replacing) {`n      runtime.plain_resolves = 0;  // its bounce brought the paths' sky`n    }"; New = '    runtime.plain_resolves = 0;' },
  @{ Name = 'M22'; File = 'twattila\rt_core.hpp'; Kills = 'H1 R3'
     Old = "  if (runtime.path_ambient_on) {`n    runtime.plain_resolves = 0;`n  }`n"; New = '' },
  @{ Name = 'M23'; File = 'twattila\rt_core.hpp'; Kills = 'R1 R3'
     Old = 'runtime.paths_replace = runtime.path_ambient_on && !hold;'; New = 'runtime.paths_replace = runtime.path_ambient_on;' },
  @{ Name = 'M24'; File = 'twattila\rt_core.hpp'; Kills = 'H1'; Old = 'HELD_AFTER_SKY_FRAMES = 15;'; New = 'HELD_AFTER_SKY_FRAMES = 14;' },
  @{ Name = 'M25'; File = 'twattila\rt_core.hpp'; Kills = 'H1'; Old = 'HELD_AFTER_SKY_FRAMES = 15;'; New = 'HELD_AFTER_SKY_FRAMES = 16;' },
  @{ Name = 'M26'; File = 'twattila\rt_core.hpp'; Kills = 'B4'
     Old = "  runtime.paths_replace = runtime.settings.path_ambient && runtime.path_ambient_on && internal::RaysBounceLately();`n  internal::PublishAmbientReplaced();`n"
     New = "  internal::PublishAmbientReplaced();`n"
     Old2 = '  if (const uint32_t device = dlaa_bridge::RayTracingDevice(); device != runtime.helper_device) {'
     New2 = "  runtime.paths_replace = runtime.settings.path_ambient && runtime.path_ambient_on && internal::RaysBounceLately();`n  if (const uint32_t device = dlaa_bridge::RayTracingDevice(); device != runtime.helper_device) {" },
  @{ Name = 'M27'; File = 'twattila\light_bounce.hpp'; Kills = 'P2'
     Old = 'const size_t shown_index = (shows_held ? (objects.history_index ^ 1) : objects.history_index);'; New = 'const size_t shown_index = objects.history_index;' },
  @{ Name = 'M28'; File = 'twattila\light_bounce.hpp'; Kills = 'P2'; Old = "        runtime.settings.texel_centre = objects.held_texel_centre;`n"; New = '' },
  @{ Name = 'M29'; File = 'twattila\light_bounce.hpp'; Kills = 'P2'
     Old = "const bool smoothed = internal::DenoiserSmooths() && objects.denoised.srv`n                          && !(objects.traced_frame == objects.held_frame && objects.traced_frame != runtime.frame);"
     New = 'const bool smoothed = internal::DenoiserSmooths() && objects.denoised.srv;' },
  @{ Name = 'M30'; File = 'twattila\light_bounce.hpp'; Kills = 'P2'
     Old = 'const bool shown_sh = (shows_held ? objects.held_sh : objects.sh_traced);'; New = 'const bool shown_sh = objects.sh_traced;' },
  @{ Name = 'M31'; File = 'twattila\light_bounce.hpp'; Kills = 'P2'; Old = 'bool held = (objects.traced_frame != UINT64_MAX && '; New = 'bool held = (' },
  @{ Name = 'M32'; File = 'rysesonofrome\light_bounce.hpp'; Exe = 'tests_ryse.cpp'; Kills = 'P3'
     Old = 'const size_t shown_index = (shows_held ? previous_index : objects.history_index);'; New = 'const size_t shown_index = objects.history_index;' },
  @{ Name = 'M33'; File = 'rysesonofrome\light_bounce.hpp'; Exe = 'tests_ryse.cpp'; Kills = 'P3'
     Old = "    settings.texel_centre = shown_texel_centre;`n"; New = '' },
  @{ Name = 'M34'; File = 'rysesonofrome\light_bounce.hpp'; Exe = 'tests_ryse.cpp'; Kills = 'P3 R-907'
     Old = "  objects.history_shown = true;`n"; New = '' },
  @{ Name = 'M35'; File = 'twattila\rt_core.hpp'; Kills = 'H1'  # S20 / S21: +1567, +1665
     Old = '++runtime.plain_resolves;'; New = 'runtime.plain_resolves += runtime.frame - runtime.bounce_call_frame;' },
  @{ Name = 'M36'; File = 'twattila\rt_core.hpp'; Kills = 'R2 R5'
     Old = '(runtime.path_ambient_on ? dlaa_bridge::RT_PATH_AMBIENT : 0u)'; New = '(runtime.paths_replace ? dlaa_bridge::RT_PATH_AMBIENT : 0u)' },
  # r907fx2: the `smoothed` fix reverted to its 8c7fc18b1 form (F+1 alone): P2's frame-18 draw (F+2) shows `denoised`.
  @{ Name = 'M37'; File = 'twattila\light_bounce.hpp'; Kills = 'P2'
     Old = "`n                          && !(objects.traced_frame == objects.held_frame && objects.traced_frame != runtime.frame);"
     New = '&& !(objects.held_frame + 1 == runtime.frame && objects.traced_frame != runtime.frame);' },
  @{ Name = 'M38'; File = 'twattila\light_bounce.hpp'; Kills = 'R-907'; Old = 'constexpr UINT STEP_TILE = 64;'; New = 'constexpr UINT STEP_TILE = 32;' },
  # fq1798 S2: the held frame with the Denoiser and Directional both on (P2's call 22) smooths the shown SH, not its resolve's.
  @{ Name = 'M39'; File = 'twattila\light_bounce.hpp'; Kills = 'P2'
     Old = 'const internal::ShTargets& smoothed_sh = (shows_held ? previous_sh : resolved_sh);'; New = 'const internal::ShTargets& smoothed_sh = resolved_sh;' },
  # rv907fx2o NIT 3: an 8 x 8 split keeps STEP_TILE 64 (the tile bar passes) but rounds 64 + 6 times, not STEP_RELATIVE's 24.
  @{ Name = 'M40'; File = 'twattila\light_bounce_step.cs_5_0.hlsl'; Kills = 'R-907'
     Old = '#define STEP_THREADS 16'; New = '#define STEP_THREADS 8'; Old2 = '#define STEP_TEXELS 4'; New2 = '#define STEP_TEXELS 8' },
  # 12-22: the bounce resolved at every pixel (NRD's SH mode) gone with the denoiser: `traced` is older than the last bounce.
  @{ Name = 'M41'; File = 'twattila\rt_core.hpp'; Kills = 'B11'; Old = "      runtime.bounce_size = {};`n"; New = '' },
  # Directional Light Bounce's block normal: asked of the rays' hook, which the game never takes out; and given to the rays too.
  @{ Name = 'M46'; File = 'twattila\light_bounce.hpp'; Kills = 'P6'
     Old = '(objects.directional && !objects.traced_rays)'; New = '(objects.directional && ray_traced == nullptr)' },
  @{ Name = 'M47'; File = 'twattila\light_bounce.hpp'; Kills = 'P6'
     Old = '(objects.directional && !objects.traced_rays)'; New = 'objects.directional' },
  # R-1652: a held bounce shows the frame before's resolve in both Divinity games; Expeditions' average starts again with the sky.
  @{ Name = 'M48'; File = 'divinity2originalsindefinitive\ray_tracing.hpp'; Kills = 'S7'; Old = 'bounce.resolved[shown]'; New = 'bounce.resolved[current]' },
  @{ Name = 'M49'; File = 'divinityoriginalsinenhanced\ray_tracing.hpp'; Kills = 'S7'; Old = 'bounce.resolved[shown]'; New = 'bounce.resolved[current]' },
  @{ Name = 'M50'; File = 'expeditionsrome\ray_tracing.hpp'; Kills = 'S7'; Old = '(history_continues ? 1.f : 0.f)'; New = '(state.resolved_frame + 1 == frame ? 1.f : 0.f)' },
  @{ Name = 'M51'; File = 'expeditionsrome\ray_tracing.hpp'; Kills = 'S7'; Old = ' && paths_sky == state.resolved_sky'; New = '' },
  # The hold after a miss where the caller's history forgets the rays' bounce in one frame: not under Ray Reconstruction, not where the
  # caller says so, and one frame too late or too early.
  @{ Name = 'M52'; File = 'twattila\rt_core.hpp'; Kills = 'N1'; Old = 'bridge.reconstructing || draw.forgets_rays || '; New = 'draw.forgets_rays || ' },
  @{ Name = 'M53'; File = 'twattila\rt_core.hpp'; Kills = 'N1'; Old = 'bridge.reconstructing || draw.forgets_rays || '; New = 'bridge.reconstructing || ' },
  @{ Name = 'M54'; File = 'twattila\rt_core.hpp'; Kills = 'N1'; Old = '(forgets_rays ? 1u : HELD_AFTER_SKY_FRAMES)'; New = '(forgets_rays ? 2u : HELD_AFTER_SKY_FRAMES)' },
  @{ Name = 'M55'; File = 'twattila\rt_core.hpp'; Kills = 'N1'; Old = '(forgets_rays ? 1u : HELD_AFTER_SKY_FRAMES)'; New = '(forgets_rays ? 0u : HELD_AFTER_SKY_FRAMES)' },
  # A missed bounce not kept in a frame whose draws took the game's sky out already: no sky at all.
  @{ Name = 'M56'; File = 'twattila\rt_core.hpp'; Kills = 'N2'; Old = '(!replacing && !torches_dark && !plain)'; New = '(replacing && !torches_dark && !plain)' },
  # A camera cut: the old view's bounce could be shown once more.
  @{ Name = 'M57'; File = 'twattila\light_bounce.hpp'; Kills = 'P2'
     Old = 'UINT64_MAX && !camera_cut::frame_cut.load(std::memory_order_relaxed));'; New = 'UINT64_MAX);' },
  # NRD's bounce resolved at every pixel, behind the stand-in: the bounce from before the misses shown again; the held frame's own bounce not
  # taken, so that a miss right after it shows an older one; that new bounce shown at once, with the game's sky.
  @{ Name = 'M58'; File = 'twattila\rt_core.hpp'; Kills = 'N1'; Old = 'from_history = resolved && !traced_kept;'; New = 'from_history = false;' },
  @{ Name = 'M59'; File = 'twattila\rt_core.hpp'; Kills = 'N3'; Old = '} else if (!hold || from_history) {'; New = '} else if (!hold) {' },
  @{ Name = 'M60'; File = 'twattila\rt_core.hpp'; Kills = 'N1'; Old = 'runtime.bounce_resolved && runtime.held_history_frame != runtime.frame'; New = 'runtime.bounce_resolved' },
  # What M58's hold stands on: the caller's history from before the resolved bounces not emptied when the stand-in takes over.
  @{ Name = 'M61'; File = 'twattila\light_bounce.hpp'; Kills = 'P8'; Old = 'if (was_resolved && !objects.resolved_bounce && !nrd) {'; New = 'if (false) {' },
  # A camera cut whose own bounce is missed: the old view's last bounce kept.
  @{ Name = 'M62'; File = 'twattila\rt_core.hpp'; Kills = 'C1'
     Old = '&& !camera_cut::frame_cut.load(std::memory_order_relaxed);'; New = '&& true;' },
  # A miss while the paths bring no sky: the last bounce not kept; kept with the sky in it, or with the torches the game lights; kept in the
  # frame whose request was to bring the sky; kept as the row goes off.
  @{ Name = 'M63'; File = 'twattila\rt_core.hpp'; Kills = 'Q1 B2'; Old = 'runtime.settings.light_bounce && runtime.bounced_plain && '; New = 'false && ' },
  @{ Name = 'M64'; File = 'twattila\rt_core.hpp'; Kills = 'Q1'; Old = 'runtime.bounced_plain = !runtime.path_ambient_on && '; New = 'runtime.bounced_plain = ' },
  @{ Name = 'M65'; File = 'twattila\rt_core.hpp'; Kills = 'T2'
     Old = 'runtime.bounced_plain = !runtime.path_ambient_on && runtime.lights_in_bounce != 1;'; New = 'runtime.bounced_plain = !runtime.path_ambient_on;' },
  @{ Name = 'M66'; File = 'twattila\rt_core.hpp'; Kills = 'B2'
     Old = 'runtime.bounced_plain && !runtime.path_ambient_on && RaysBounceLately();'; New = 'runtime.bounced_plain && RaysBounceLately();' },
  @{ Name = 'M67'; File = 'twattila\rt_core.hpp'; Kills = 'Q1'; Old = 'runtime.settings.light_bounce && runtime.bounced_plain && '; New = 'runtime.bounced_plain && ' },
  # The controls (only by -Only; each must fail the run): C1 does not build (BUILD FAILED), C2 dies on H1 alone (NOT KILLED).
  @{ Name = 'C1'; File = 'twattila\light_bounce.hpp'; Kills = 'P4'; Control = $true
     Old = 'constexpr uint32_t STEP_WINDOWS = 4;'; New = 'constexpr uint32_t STEP_WINDOWS = ;' },
  @{ Name = 'C2'; File = 'twattila\rt_core.hpp'; Kills = 'P3'; Control = $true; Old = 'HELD_AFTER_SKY_FRAMES = 15;'; New = 'HELD_AFTER_SKY_FRAMES = 14;' }
)
if ($Only.Count -ne 0) {
  $Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
  $unknown = @($Only | Where-Object { $_ -notin $mutantList.Name })
  if ($unknown.Count -ne 0) { throw "-Only: no mutant $($unknown -join ', ')" }
  $mutantList = @($mutantList | Where-Object { $_.Name -in $Only })
} else {
  $mutantList = @($mutantList | Where-Object { -not $_.Control })
}

# Each run: its exe, RENODX_TW_BOUNCE_STEP ('' = unset) and, for the test runs, a line its output must carry.
$testExe = Join-Path $OutDir 'bounce_kept.exe'
$plan = Join-Path $OutDir 'runs.xml'
if ($SkipBuild) {
  $runs = @(Import-Clixml -LiteralPath $plan)
} else {
  $runs = @(@{ Name = 'test'; Exe = $testExe; Static = @(); Step = ''; Expect = 'Part 4: skipped' },
            @{ Name = 'test'; Exe = $testExe; Static = @(); Step = '1'; Expect = "Part 4: the readout's frame" })
  if ((Build-Test $repairRoot 'tests.cpp' $testExe) -ne 0) { throw 'Bounce kept test compile failed' }
  if ($ryse) {
    $runs += @{ Name = 'test'; Exe = (Join-Path $OutDir 'bounce_kept_ryse.exe'); Static = @(); Step = '1'; Expect = 'BOUNCE KEPT RYSE PASS' }
    if ((Build-Test $repairRoot 'tests_ryse.cpp' $runs[2].Exe) -ne 0) { throw 'Bounce kept Ryse test compile failed' }
  }
  if ($Mutants) {
    $copy = Join-Path $OutDir 'mutant_root'
    # Mirrored (a file left mutated by a cut run differs in size or time, so robocopy writes it back); exit 8+ = failed.
    & robocopy (Join-Path $repairRoot 'src') (Join-Path $copy 'src') /MIR /XJ /R:1 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Host
    if ($LASTEXITCODE -ge 8) { throw "mutant src mirror failed (robocopy $LASTEXITCODE)" }
    foreach ($mutant in $mutantList) {
      $source = if ($mutant.Exe) { $mutant.Exe } else { 'tests.cpp' }
      if ($source -eq 'tests_ryse.cpp' -and -not $ryse) { continue }
      $file = Join-Path $copy "src\games\$($mutant.File)"
      $original = [IO.File]::ReadAllText($file)
      $text = $original.Replace("`r`n", "`n")
      foreach ($edit in @(@($mutant.Old, $mutant.New), @($mutant.Old2, $mutant.New2))) {
        if ($null -eq $edit[0]) { continue }
        $found = ([regex]::Matches($text, [regex]::Escape($edit[0]))).Count
        if ($found -ne 1) { throw "mutant $($mutant.Name): its text found $found times in $($mutant.File)" }
        $text = $text.Replace($edit[0], $edit[1])
      }
      [IO.File]::WriteAllText($file, $text)
      try {
        $exe = Join-Path $OutDir "bounce_kept_$($mutant.Name).exe"
        $static = @(Test-StaticBars $copy)
        $built = Build-Test $copy $source $exe
        $runs += @{ Name = $mutant.Name; Exe = $(if ($built -eq 0) { $exe } else { '' }); Static = $static; Kills = $mutant.Kills; Step = '1' }
      } finally {
        [IO.File]::WriteAllText($file, $original)
      }
    }
  }
  $runs | Export-Clixml -LiteralPath $plan
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { Write-Host 'BOUNCE KEPT built, not run (RENODX_TW_TEST_STEP=build)'; return }

Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note "tw_bounce_kept tests ($Architecture)" -Kind shared -NeedVramGb 3 -NeedRamGb 3
if ($DebugLayer) { $env:RENODX_TW_TEST_DEBUG = '1' }
$failed = $false
try {
  foreach ($run in $runs) {
    Write-Host "== $($run.Name) $(if ($run.Exe) { Split-Path -Leaf $run.Exe }) (RENODX_TW_BOUNCE_STEP '$($run.Step)')"
    $code = 1
    $output = @()
    if ($run.Exe) {
      if ($run.Step) { $env:RENODX_TW_BOUNCE_STEP = $run.Step } else { Remove-Item Env:\RENODX_TW_BOUNCE_STEP -ErrorAction SilentlyContinue }
      $started = Get-Date
      $output = @(& $run.Exe)
      $code = $LASTEXITCODE
      $output | Out-Host
      if ($run.Name -ne 'test') { Remove-Item -LiteralPath $run.Exe -ErrorAction SilentlyContinue }
      Start-Sleep -Seconds 2  # the driver's event written after the program ended
      $driver = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; StartTime = $started.AddSeconds(-1) } -ErrorAction SilentlyContinue |
                  Where-Object { $_.ProviderName -eq 'nvlddmkm' -or ($_.ProviderName -eq 'Display' -and $_.Id -eq 4101) })
      $driver | ForEach-Object { Write-Host "FAIL display driver event $($_.ProviderName) $($_.Id) at $($_.TimeCreated.ToString('HH:mm:ss.fff')): $(($_.Properties | ForEach-Object { $_.Value }) -join ' | ')" }
      if ($driver.Count -ne 0) { $code = 1; if ($run.Name -ne 'test') { $failed = $true } }
    }
    $run.Static | ForEach-Object { Write-Host "FAIL $_" }
    # The bars its FAIL lines name: the tests' "FAIL <bar> line N" and the static bars' first word.
    $named = @(@($output) + @($run.Static | ForEach-Object { "FAIL $_" }) | ForEach-Object { if ("$_" -match '^FAIL (\S+)') { $Matches[1] } })
    $meant = @("$($run.Kills)" -split '\s+' | Where-Object { $_ })
    if ($run.Name -eq 'test') {
      if ($code -ne 0) { $failed = $true }
      if (-not ($output -match [regex]::Escape($run.Expect))) { Write-Host "FAIL test: no '$($run.Expect)' line"; $failed = $true }
    } elseif (-not $run.Exe) {
      Write-Host "MUTANT $($run.Name) BUILD FAILED (not killed; meant for $($run.Kills))"
      $failed = $true
    } elseif ($code -eq 0 -and $run.Static.Count -eq 0) {
      Write-Host "MUTANT $($run.Name) SURVIVED (meant for $($run.Kills))"
      $failed = $true
    } elseif (@($named | Where-Object { $_ -in $meant }).Count -eq 0) {
      Write-Host "MUTANT $($run.Name) NOT KILLED by name (exit $code; its FAIL lines name $(($named | Select-Object -Unique) -join ' '), meant for $($run.Kills))"
      $failed = $true
    } else {
      Write-Host "MUTANT $($run.Name) KILLED (exit $code, static bars failed $($run.Static.Count); named $((@($named | Where-Object { $_ -in $meant }) | Select-Object -Unique) -join ' '); meant for $($run.Kills))"
    }
  }
} finally {
  Remove-Item Env:\RENODX_TW_TEST_DEBUG, Env:\RENODX_TW_BOUNCE_STEP -ErrorAction SilentlyContinue
  Exit-GpuLock -Record $record
}
if ($failed) { throw 'Bounce kept tests failed' }
$tests = @($runs | Where-Object { $_.Name -eq 'test' }).Count
Write-Host "BOUNCE KEPT $Architecture PASS ($tests test runs)$(if ($Mutants) { ", $($runs.Count - $tests) mutants killed" })"
