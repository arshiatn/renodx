# R-2019 (PA / PA2): screen_space_shadows.hpp's PatchAmbient site on every game's LIGHT_BOUNCE_DRAWS rows (tests.cpp): the
# bytes against -Base's (CPU), then the PA / PA2 rows and two controls drawn on the GPU at 3840 x 2160 (a shared
# ticket of tools\tw's GPU lock; -NoLock: the caller holds it. ATN 12-22: no graphics work on the processor).
# This tree's Patch / PatchAmbient (as ambient_patch), -Base's (as ambient_patch_base, from git) and this tree's view_share.hpp
# Reflect / Patch (as view_share_patch) are copied into the build folder's ambient_patch.h (the add-on's headers need
# ReShade's), -Base's addon.cpp of each game into base\<game>_addon.cpp.
# -Base: the commit before the fix (1e4fcebfe, atn-mods 12-18 with E-ID0). -OutDir: where the exe is built and run (an antivirus-
# excluded folder; default tools\tw\testbin\tw_ambient_sites\<worktree>). -BytesOnly: part 1 alone. -Part pa / shadowless: part 1
# with part 2 (PA / PA2) or part 3 (R-2042 G2) alone; bounce: part 4 (R-2385 W6: this tree's code with
# RENODX_TW_TRACED_GI_FORM too, as ambient_patch_traced_gi) after part 1; skins: part 5 (R-2591) after part 1.
# AMBIENT_SITES_HASH (tests.cpp): those rows' part 2, 4 and 5 draws.
# -Before: part 5's commit before its change (its Patch / PatchAmbient as ambient_patch_before, its tables in before\).
# -Fault <n>: a planted fault in a copy of this tree's Patch or of Attila's table (never in src): part 5 must fail at the bar named. 1 the
# 4 skins without a shadow with their lobe twice (B1); 2 the other 20 at their own shadow's end (B1); 3 the first read of the
# sun's colour without t49 (B2); 4 95A706E4 on the whole light (B4); 5 no t50 on the sun's colour (B5). Its own -OutDir.
# 6 to 8: in the copy with RENODX_TW_TRACED_GI_FORM alone, part 4 must fail on the skins: 6 the albedo the colour squared (B1); 7 the
# factor on the cube of the sky sheen too (B8); 8 the colour's components not those of the ambient (B1).
# -G2Base: part 1 alone against R-2019's merged code (-Base b937f713e unless given): only G2's rows may differ.
# -Step build: the headers, -Base's files and the exe alone (the build queue's part: build_lock.py run -- ... -Step build);
# -Step run: the exe -Step build made, run alone (no compile); default both.
param([string]$Base = '1e4fcebfe', [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [string]$OutDir = '', [switch]$BytesOnly,
      [switch]$NoLock, [ValidateSet('', 'pa', 'shadowless', 'bounce', 'skins')][string]$Part = '', [switch]$G2Base, [ValidateSet('both', 'build', 'run')][string]$Step = 'both',
      [string]$Before = '027ea2410', [ValidateRange(0, 8)][int]$Fault = 0)
if ($Fault -ne 0 -and -not $OutDir) { throw '-Fault needs its own -OutDir' }
if ($G2Base) {
  if (-not $PSBoundParameters.ContainsKey('Base')) { $Base = 'b937f713e' }
  $BytesOnly = $true
}
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ambient_sites'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ambient_sites') (Split-Path -Leaf $repairRoot) }
$baseFolder = Join-Path $testBuild 'base'
$beforeFolder = Join-Path $testBuild 'before'
$sourceRoot = if ($Fault -ne 0) { Join-Path $testBuild 'fault_src' } else { $repairRoot }  # whose tables the test reads
if ($Step -ne 'run') {
  New-Item -ItemType Directory -Force -Path $baseFolder, $beforeFolder | Out-Null
  $twattila = Join-Path $repairRoot 'src\games\twattila'
  $shadows = [IO.File]::ReadAllText((Join-Path $twattila 'screen_space_shadows.hpp'))
  $start = $shadows.IndexOf('inline std::vector<uint8_t> Patch(std::span<const uint8_t> code')
  $end = $shadows.IndexOf('struct LightObjects', $start)
  if ($start -lt 0 -or $end -lt 0) { throw 'screen_space_shadows.hpp changed: update run.ps1' }
  $slots = ($shadows -split "`r?`n" | Where-Object { $_ -match '^constexpr UINT \w+_SLOT' }) -join "`n"
  $sites = ([IO.File]::ReadAllLines((Join-Path $twattila 'light_bounce.hpp')) | Where-Object { $_ -match '^constexpr uint32_t AMBIENT_' }) -join "`n"
  $dxbc = (Join-Path $twattila 'dxbc.hpp') -replace '\\', '/'
  $patch = $shadows.Substring($start, $end - $start)
  $attila = [IO.File]::ReadAllText((Join-Path $twattila 'addon.cpp'))
  $traced = $patch
  if ($Fault -ge 6) {
    $swaps = @(switch ($Fault) {
      6 { 'const auto albedo = (metals ? divisor_read : colour);'
          'if (!metals) { factor.insert(factor.end(), {OP_MUL | (7u << 24), divisor[0], divisor[1], colour[0], colour[1], colour[0], colour[1]}); } const auto albedo = divisor_read;' }
      7 { '(!cube_site || sites.empty())'
          '(!cube_site || sites.size() < 2)'
          'sites.push_back({at + length, dest.index[0], mask, swizzle});'
          'sites.push_back({at + length, dest.index[0], mask, swizzle}); cube_at = 0; mads = 0; cube_reads = 0;'
          'sites.size() != ((cube_site || after_harmonics) ? 1u : final_sites)'
          'sites.size() != ((cube_site || after_harmonics) ? ((*foliage && final_sites == 0) ? 2u : 1u) : final_sites)' }
      8 { 'inputs.colour_swizzle |= ((colour.select >> (2 * index)) & 3) << (2 * component_of_ambient);'
          '' }
    })
    for ($at = 0; $at -lt $swaps.Count; $at += 2) {
      if ($traced.Split([string[]]@($swaps[$at]), [StringSplitOptions]::None).Count -ne 2) { throw "-Fault ${Fault}: its text is not there once: $($swaps[$at])" }
      $traced = $traced.Replace($swaps[$at], $swaps[$at + 1])
    }
  } elseif ($Fault -ne 0) {
    $inTable, $from, $to, $times = @(
      @($true, '.shadowless = true, .diffuse_rule = 1.f', '.shadowless = true, .shadowless_lobe_reads = 2, .diffuse_rule = 1.f', 4),
      @($true, '.whole_light = true, .diffuse_rule = 1.f', '.diffuse_rule = 1.f', 20),
      @($false, 'if (sun_colour && !fog_read && !no_light) {', 'if (sun_colour && sun_reads != 1 && !fog_read && !no_light) {', 1),
      @($true, '{.shader_hash = 0x95A706E4, .standard = true, .ao_slot = 5,', '{.shader_hash = 0x95A706E4, .standard = true, .ao_slot = 5, .whole_light = true,', 1),
      @($false, 'MINUS_ONE, MINUS_ONE, MINUS_ONE, MINUS_ONE,', '0u, 0u, 0u, 0u,', 1))[$Fault - 1]
    $text = if ($inTable) { $attila } else { $patch }
    if ($text.Split([string[]]@($from), [StringSplitOptions]::None).Count -ne $times + 1) { throw "-Fault ${Fault}: its text is not there $times time(s)" }
    if ($inTable) { $attila = $text.Replace($from, $to) } else { $patch = $text.Replace($from, $to) }
    $traced = $patch
  }
  if ($Fault -ne 0) {
    foreach ($game in 'twattila', 'twrome2', 'twthronesofbritannia', 'twtroy', 'twpharaohdynasties', 'twwarhammer', 'twwarhammer2', 'twwarhammer3') {
      $folder = Join-Path $sourceRoot "src\games\$game"
      New-Item -ItemType Directory -Force -Path $folder | Out-Null
      $addon = if ($game -eq 'twattila') { $attila } else { [IO.File]::ReadAllText((Join-Path $repairRoot "src\games\$game\addon.cpp")) }
      [IO.File]::WriteAllText((Join-Path $folder 'addon.cpp'), $addon)
    }
  }
  $header = "#pragma once`n#include `"$dxbc`"`nnamespace twattila::light_bounce {`n$sites`n}`n" +
            "namespace ambient_patch {`nusing namespace twattila;`n$slots`n$patch`n}  // namespace ambient_patch`n" +
            "#define RENODX_TW_TRACED_GI_FORM`nnamespace ambient_patch_traced_gi {`nusing namespace twattila;`n$slots`n$traced`n" +
            "}  // namespace ambient_patch_traced_gi`n#undef RENODX_TW_TRACED_GI_FORM`n"
  # view_share.hpp's Reflect / Patch (as view_share_patch; R-2019 SHOULD 1: the runtime patches the render scale first),
  # the span tw_overlay_reads\run.ps1 copies.
  $share = [IO.File]::ReadAllText((Join-Path $twattila 'view_share.hpp'))
  $shareStart = $share.IndexOf('constexpr uint32_t SLOT = 12;')
  $shareEnd = $share.IndexOf("// A shader's region read slots", $shareStart)
  if ($shareStart -lt 0 -or $shareEnd -lt 0) { throw 'view_share.hpp changed: update run.ps1' }
  $wholeNames = ($share -split "`r?`n" | Where-Object { $_ -match '^constexpr std::array<const char\*, \d+> (WHOLE|REFRACTION)_TEXTURES' }) -join "`n"
  if ($wholeNames -eq '') { throw 'view_share.hpp changed (WHOLE_TEXTURES): update run.ps1' }
  $header += "namespace view_share_patch {`nusing namespace twattila;`n$($share.Substring($shareStart, $shareEnd - $shareStart))`n" +
             "$wholeNames`n}  // namespace view_share_patch`n"
  Set-Location -LiteralPath $repairRoot
  foreach ($then in @('base', $Base, $baseFolder), @('before', $Before, $beforeFolder)) {
    $name, $commit, $folder = $then
    $old = (& git show "${commit}:src/games/twattila/screen_space_shadows.hpp") -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "git show $commit failed" }
    $oldStart = $old.IndexOf('inline std::vector<uint8_t> Patch(std::span<const uint8_t> code')
    $oldEnd = $old.IndexOf('struct LightObjects', $oldStart)
    if ($oldStart -lt 0 -or $oldEnd -lt 0) { throw "screen_space_shadows.hpp at $commit changed: update run.ps1" }
    $header += "namespace ambient_patch_$name {`nusing namespace twattila;`n$slots`n$($old.Substring($oldStart, $oldEnd - $oldStart))`n}  // namespace ambient_patch_$name`n"
    foreach ($game in 'twattila', 'twrome2', 'twthronesofbritannia', 'twtroy', 'twpharaohdynasties', 'twwarhammer', 'twwarhammer2', 'twwarhammer3') {
      $text = (& git show "${commit}:src/games/$game/addon.cpp") -join "`n"
      if ($LASTEXITCODE -ne 0) { throw "git show ${commit}:src/games/$game/addon.cpp failed" }
      [IO.File]::WriteAllText((Join-Path $folder "${game}_addon.cpp"), $text)
    }
  }
  [IO.File]::WriteAllText((Join-Path $testBuild 'ambient_patch.h'), $header)
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /D_CRT_SECURE_NO_WARNINGS "/I$testBuild" "$testRoot\tests.cpp" /Fe:ambient_sites.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'ambient sites test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
Set-Location -LiteralPath $testBuild
$record = $null
if (-not ($NoLock -or $BytesOnly)) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ambient_sites (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 3 -NeedRamGb 3
}
$callerDraws = $env:AMBIENT_SITES_DRAWS
$callerPart = $env:AMBIENT_SITES_PART
$callerG2Base = $env:AMBIENT_SITES_G2_BASE
try {
  if ($BytesOnly) { $env:AMBIENT_SITES_DRAWS = '0' }
  if ($G2Base) { $env:AMBIENT_SITES_G2_BASE = '1' }
  if ($Part) { $env:AMBIENT_SITES_PART = $Part }
  & (Join-Path $testBuild 'ambient_sites.exe') $sourceRoot $Dumps $baseFolder $beforeFolder
  if ($LASTEXITCODE -ne 0) { throw 'ambient sites test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
  $env:AMBIENT_SITES_DRAWS = $callerDraws
  $env:AMBIENT_SITES_PART = $callerPart
  $env:AMBIENT_SITES_G2_BASE = $callerG2Base
}
