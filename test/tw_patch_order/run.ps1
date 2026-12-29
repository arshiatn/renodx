# The order of the shader patches (tests.cpp): every pixel shader of the seven Total War games with a render scale, created through
# the add-on's create callbacks. games.h holds each add-on's own tables and its own install lines in their order, cut out of its
# addon.cpp. Two builds: this tree's (every game must pass) and `old`, whose view_share.hpp (clang's file overlay)
# takes the patched bytes' hash as before (the planted fault: every game must fail). Then the two builds' last bytes: in
# Attila the three battle rivers with Fog Strength and a row of the render scale differ, in the others the shaders with a region row behind the shadows' patch and the waters that Water Caustics now
# finds, no other. No card, no ticket. Needs a twattila.include with the add-on's embedded shaders (-Embed: another tree's).
# -Step build: the compile alone (under the build queue); -Step run: the test alone, compiled before; -Step syntax: tests.cpp's
# syntax alone; -Step header: games.h and the old headers alone; all (the default): build and run. -Out: the build folder (test programs only in the maintainer's excluded folders).
# -Dumps, -Packs: the shaders' bytes (the decompiler's dumps; the shader census's packs, for Attila).
param([string]$Out = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_patch_order') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))),
      [string]$Embed = '', [ValidateSet('all', 'build', 'run', 'syntax', 'header')][string]$Step = 'all',
      [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16',
      [string]$Packs = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_patch_order'
$external = Join-Path $repairRoot 'external'
if ($Embed -eq '') { $Embed = Join-Path $repairRoot 'build\twattila.include' }
# The shaders whose bytes the cure changes: the rows behind the shadows' patch, and Water Caustics' waters.
$changed = [ordered]@{ twattila = 3; twrome2 = 32 + 7; twthronesofbritannia = 26; twwarhammer = 19 + 1; twwarhammer2 = 31; twtroy = 12; twpharaohdynasties = 12 }
if ($Step -ne 'run') {
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  # The first text of $pattern in $text, for a table, a constant or a span an add-on may have or not.
  function Find-Text([string]$text, [string]$pattern) {
    $match = [regex]::Match($text, $pattern)
    if ($match.Success) { return $match.Value }
    return ''
  }
  $header = "#pragma once`nusing twattila::light_bounce::AMBIENT_AFTER_HARMONICS;`nusing twattila::light_bounce::AMBIENT_AFTER_HARMONICS_Z;`n" +
            "using twattila::light_bounce::AMBIENT_SECOND_CUBE;`nconstexpr bool ATTILA64 = true;`n"
  $list = ''
  foreach ($game in $changed.Keys) {
    $text = [IO.File]::ReadAllText((Join-Path $repairRoot "src\games\$game\addon.cpp")).Replace("`r`n", "`n")
    $header += "namespace game_$game {`n"
    if ($game -eq 'twattila') { $header += (Find-Text $text '(?s)struct ShaderTwin \{.*?(?=// Light Bounce \(twattila/light_bounce\.hpp\): directionallight)') }
    # The constants the tables read, then the tables.
    foreach ($constant in 'SEA_DEPTH_X', 'SEA_DEPTH_Y', 'CAMPAIGN_DEPTH_LITERAL', 'CAMPAIGN_DEPTH', 'SHADOWLESS_STANDARD', 'SHADOWLESS_SKIN', 'RIVER_BEND', 'SEA_BEND') {
      $header += (Find-Text $text "(?m)^constexpr [^\n]*\b$constant = [^\n]*;") + "`n"
    }
    foreach ($table in 'LIGHT_BOUNCE_DRAWS', 'RENDER_SCALE_READS', 'WATER_SHADERS', 'SHADOW_READER_SHADERS') {
      $found = Find-Text $text "(?m)^constexpr [^\n]*\b$table = (?:[^\n;]*;|(?s:.*?)^\}[^\n]*;)"
      if ($found -eq '' -and $table -ne 'SHADOW_READER_SHADERS') { throw "$game\addon.cpp changed ($table): update run.ps1" }
      $header += "$found`n"
    }
    $whole = $(if ($text.Contains('twattila::view_share::WHOLE_TEXTURES,')) { 'twattila::view_share::WHOLE_TEXTURES' } else { '{}' })
    $header += "inline void Install() {`n"
    $steps = [regex]::Matches($text, '(?m)^ +(?:twattila::fog_layers::Install\(\);|twattila::screen_space_shadows::(?:sun_colour_register = \d+;|Install\(LIGHT_BOUNCE_DRAWS\);|PatchForwardShadows\((?:SHADOW_READER_SHADERS|twattila::rt_scene::PARTICLE_SHADOW_READERS)[^\n;]*\);)|' +
             'twattila::view_share::Set(?:ViewportChains|TargetSizes)\([^\n;]*\);|twattila::anti_aliasing::Install\(LIGHT_BOUNCE_DRAWS|twattila::water_effects::water_shaders = WATER_SHADERS;|' +
             'renodx::utils::pipeline::RegisterOnCreateCallback\(twattila::water_effects::OnCreateWater\);|twattila::forward_shadows::Install\(\);)')
    $lines = @($steps | ForEach-Object { $_.Value.Trim() })
    if (@($lines | Where-Object { $_ -match 'screen_space_shadows::Install|anti_aliasing::Install' }).Count -ne 2) { throw "$game\addon.cpp changed (its installs): update run.ps1" }
    foreach ($line in $lines) {
      # The anti-aliasing's Install hands these three to view_share::Install.
      $header += '  ' + $(if ($line.StartsWith('twattila::anti_aliasing::Install')) { "twattila::view_share::Install(RENDER_SCALE_READS, {}, $whole);" } else { $line }) + "`n"
    }
    $header += "}`n}  // namespace game_$game`n"
    $water = $(if (($lines -join '') -match 'OnCreateWater') { 'true' } else { 'false' })
    $list += "    {.name = `"$game`", .install = game_${game}::Install, .waters = game_${game}::WATER_SHADERS, .caustics_at_creation = $water},`n"
  }
  $header += "struct Game {`n  std::string_view name;`n  void (*install)() = nullptr;`n  std::span<const twattila::water_effects::WaterShader> waters;`n" +
             "  bool caustics_at_creation = false;`n};`nconstexpr std::array<Game, $($changed.Count)> GAMES = {{`n$list}};`n"
  [IO.File]::WriteAllText((Join-Path $Out 'games.h'), $header)
  # `old`: the render scale's create callback takes the hash of the bytes it is handed.
  $viewShare = Join-Path $repairRoot 'src\games\twattila\view_share.hpp'
  $cure = '(known != runtime.repatched.end() ? known->second : renodx::utils::hash::ComputeCRC32(code.data(), code.size()))'
  Write-ChangedText $viewShare (Join-Path $Out 'old_view_share.hpp') $cure 'renodx::utils::hash::ComputeCRC32(code.data(), code.size())'
  # `unnamed`: Fog Strength's code is not handed on by the game's hash.
  $fogLayers = Join-Path $repairRoot 'src\games\twattila\fog_layers.hpp'
  Write-ChangedText $fogLayers (Join-Path $Out 'unnamed_fog_layers.hpp') 'view_share::Repatched(desc->code, after.data(), hash);' ''
  # `kept_ahead`: Fog Strength behind the surface's copy of the fog's share.
  Write-ChangedText $fogLayers (Join-Path $Out 'kept_ahead_fog_layers.hpp') '      behind = end;' ("      behind = end;`n      for (size_t next = end, step = 0; step < 2; ++step) {`n" +
    "        const bool copy = (tokens[next] & 0x7FF) == dxbc::OP_MOV;`n        next += dxbc::Length(tokens, next);`n        if (copy) behind = next;`n      }")
  # `by_patched`: the surface asked of the bytes with Fog Strength.
  $shadows = Join-Path $repairRoot 'src\games\twattila\screen_space_shadows.hpp'
  Write-ChangedText $shadows (Join-Path $Out 'by_patched_screen_space_shadows.hpp') 'const auto games = fog_layers::CodeBefore(code);' 'const auto games = code;'
  if ($Step -eq 'header') { return }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  $builds = $(if ($Step -eq 'syntax') { @('new') } else { @('new', 'old', 'unnamed', 'kept_ahead', 'by_patched') })
  foreach ($build in $builds) {
    $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations')
    if ($build -eq 'old') { $flags += Get-OverlayWords $viewShare (Join-Path $Out 'old_view_share.hpp') }
    if ($build -in 'unnamed', 'kept_ahead') { $flags += Get-OverlayWords $fogLayers (Join-Path $Out "${build}_fog_layers.hpp") }
    if ($build -eq 'by_patched') { $flags += Get-OverlayWords $shadows (Join-Path $Out 'by_patched_screen_space_shadows.hpp') }
    $flags += Get-TreePart $Embed
    $flags += "/I$repairRoot", "/I$Out", "/I$Embed", "/I$external\reshade", "/I$external\frozen\include", "/I$external\Detours\include", "/I$external\gtl\include", "$testRoot\tests.cpp"
    if ($Step -eq 'syntax') {
      $flags += '-fsyntax-only'
    } else {
      $flags += "/Fe:patch_order_$build.exe", "/Fo:patch_order_$build.obj", '/link', '/OPT:REF', '/OPT:ICF', "$external\Detours\lib.X64\detours.lib",
                'user32.lib', 'advapi32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib', 'dxguid.lib'
    }
    # The compiler's messages into its log (its warnings on stderr are no failure; its exit code is).
    $ErrorActionPreference = 'Continue'
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags 2>&1 | ForEach-Object { "$_" } | Out-File (Join-Path $Out "compile_$build.log") -Encoding utf8
    $compiled = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($compiled -ne 0) {
      Select-String -LiteralPath (Join-Path $Out "compile_$build.log") -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
      throw "patch order test compile failed (compile_$build.log)"
    }
  }
}
if ($Step -in 'build', 'syntax') { return }
$failed = @()
foreach ($game in $changed.Keys) {
  $folders = @("$Dumps\dump_shader_${game}_pack\cso")
  if ($game -eq 'twattila') { $folders += "$Packs\twattila\cso", "$Packs\twattila_tdd\cso" }
  $bytes = @{}
  foreach ($build in 'new', 'old') {
    $file = Join-Path $Out "bytes_${game}_$build.txt"
    $log = Join-Path $Out "log_${game}_$build.txt"
    if ($game -eq 'twattila') {
      $said = @(& (Join-Path $Out "patch_order_$build.exe") 'twattila-no_fog' $file @folders)
      if ($LASTEXITCODE -ne 0) { $said; $failed += "twattila without Fog Strength, $build build: exit $LASTEXITCODE" }
    }
    & (Join-Path $Out "patch_order_$build.exe") $game $file @folders | Out-File $log -Encoding utf8
    $code = $LASTEXITCODE
    # The new build passes; the old one's red is a failed row (1), not a crash or a run without a shader.
    $wanted = $(if ($build -eq 'new') { 0 } else { 1 })
    if ($code -ne $wanted) { $failed += "$game, $build build: exit $code instead of $wanted" }
    if ($build -eq 'new') {
      Get-Content -LiteralPath $log
    } else {
      "old build: $(@(Select-String -LiteralPath $log -Pattern '^FAIL: ').Count) FAIL lines shown, exit $code"
    }
    $bytes[$build] = [IO.File]::ReadAllLines($file)
  }
  $before = [Collections.Generic.HashSet[string]]::new([string[]]$bytes['old'])
  $differ = @($bytes['new'] | Where-Object { -not $before.Contains($_) }).Count
  "$game`: $($bytes['new'].Count) shaders, $differ with other bytes than before (bar $($changed[$game]))"
  if ($bytes['new'].Count -eq 0 -or $bytes['new'].Count -ne $bytes['old'].Count -or $differ -ne $changed[$game]) { $failed += "$game, the changed shaders" }
}
# Fog Strength's four planted faults: each red, at its own line.
$file = Join-Path $Out 'bytes_twattila_new.txt'
$folders = "$Dumps\dump_shader_twattila_pack\cso", "$Packs\twattila\cso", "$Packs\twattila_tdd\cso"
foreach ($fault in @{ Exe = 'new'; Game = 'twattila-fog_last'; Line = 'dark copy without Fog Strength' }, @{ Exe = 'unnamed'; Game = 'twattila'; Line = 'no longer known by the game''s hash' },
                  @{ Exe = 'kept_ahead'; Game = 'twattila'; Line = 'dark copy without the fog''s share' }, @{ Exe = 'by_patched'; Game = 'twattila'; Line = 'dark copy without the fog''s share' }) {
  Copy-Item -LiteralPath "$file.takes" -Destination (Join-Path $Out 'bytes_planted.txt.takes') -Force
  $said = @(& (Join-Path $Out "patch_order_$($fault.Exe).exe") $fault.Game (Join-Path $Out 'bytes_planted.txt') @folders)
  if ($LASTEXITCODE -eq 1 -and $said -match "^FAIL: .*$($fault.Line)") { "caught: $($fault.Game) by $($fault.Exe): $(@($said -match "^FAIL: .*$($fault.Line)")[0])" } else { $failed += "not caught: $($fault.Game) by $($fault.Exe)" }
}
if ($failed.Count -ne 0) { throw "patch order test failed ($($failed -join '; '))" }
'PATCH ORDER ALL PASSED'
exit 0  # not the old build's own exit code
