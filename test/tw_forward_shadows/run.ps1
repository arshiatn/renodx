# G1's Patch tests on the game's bytes (tests.cpp; CPU only): W0, every Patch input of every add-on held to the golden
# rows (golden.tsv) of the tree before S2. screen_space_shadows.hpp's Patch / PatchAmbient are copied out of the tree into
# the build folder's ambient_patch.h (the add-on's headers need ReShade's), as test/tw_overlay_reads does.
# -Golden <commit>: golden.tsv from that commit's tree (its Patch, its lists and arguments; git archive, read only). A
# tree with S2 writes its rows with S2's parameter off (W0's "S2 off" bar: those are the tree before S2's), so a new
# Patch caller is goldened after the merge; the Thrones control still holds S2 on against them.
# -Out: the build folder (test programs only in the maintainer's excluded folders).
# -Draw: S2's site check and C3 (CPU) and the drawn bars (W1-W4, W2b, W3P, W8, W8T) on Attila's readers and its rows
# without a shadow of their own instead of W0, on the card (many small draws in one process under a shared ticket of the
# GPU queue; never on WARP: 35 to 38 minutes there);
# -SiteRows: site_rows.tsv (the G1 code lane's gen_forward_census.py: each reader's bytes, site and loaded set, both
# sets); -Packs: the shader census's packs (the bytes of the rows no dump holds); -All: every reader on every bar;
# -Rows <hash>,<hash>: those rows alone (a look at a row).
# -Fault <n>: a planted fault in the copy of Patch (never in src): the run must fail. 1 the fog's element 1 for 0; 2 the
# fog buffer's name misspelt; 3 no tint in a shader with a fog buffer; 5 the first read of the sun's colour kept for the
# fog's (1, 2, 3 and 5 with -Draw); 4 the fog's read also kept without the end site (W0). The whole light's (with -Draw): 6
# at the shadow's site too; 7 the comparisons kept as sites; 8 the shadow not on the sun's colour; 9 no SV_Position declared.
# The rule of each read's (with -Draw): 10 the fog's read not counted; 11 the floor and 1 - floor exchanged; 12 no square; 13
# the factors made before rT's mad; 14 the bare reads shadowed; 15 the right factors on the wrong reads; 16 the brightness
# read through the sails' filter; 17 that filter lost under a rule.
# -FoldTable: R-2041's judged table of each read's strength in the game's shadowed builds (C4), and each row's sibling.
# -Proof twins | chain (with -Draw, in the other bars' place; twins_and_chain.hpp): the builds with the game's shadows off
# against their shadowed siblings; the add-on's patches one on top of the other, its drawing in two tickets.
# -LimitS: the drawing is stopped after so many seconds (the wait for the card not counted).
# -Step build: the compile alone (under the build queue); -Step run: the test alone, compiled before; all (the default): both.
param([string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [string]$Golden = '', [switch]$Draw, [switch]$All,
      [string]$SiteRows = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\g1_code\site_rows.tsv'),
      [string]$Packs = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs'),
      [string]$FoldTable = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\night_1221\forward_census_b\fold_table.tsv'),
      [string]$Out = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_forward_shadows') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))),
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Rows = '',
      [ValidateSet('', 'twins', 'chain')][string]$Proof = '',
      [ValidateRange(0, 17)][int]$Fault = 0, [int]$LimitS = 600)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
trap { if ("$_" -like 'NOT JUDGED*') { Write-Host "$_"; exit 3 }; break }  # neither caught nor missed: the caller judges a -Fault run by its exit code
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_forward_shadows'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$sourceRoot = $repairRoot
if ($Golden -ne '') {
  $sourceRoot = Join-Path $Out 'golden_src'
  if (Test-Path -LiteralPath $sourceRoot) { Remove-Item -LiteralPath $sourceRoot -Recurse -Force -Confirm:$false }
  New-Item -ItemType Directory -Force -Path $sourceRoot | Out-Null
  $archive = Join-Path $Out 'golden_src.tar'
  & git -C $repairRoot archive --output=$archive $Golden src/games
  if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
  & (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $sourceRoot
  if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
  Remove-Item -LiteralPath $archive -Force -Confirm:$false
}
$twattila = Join-Path $sourceRoot 'src\games\twattila'
$shadows = [IO.File]::ReadAllText((Join-Path $twattila 'screen_space_shadows.hpp'))
$start = $shadows.IndexOf('inline std::vector<uint8_t> Patch(std::span<const uint8_t> code')
$end = $shadows.IndexOf('struct LightObjects', $start)
if ($start -lt 0 -or $end -lt 0) { throw 'screen_space_shadows.hpp changed: update run.ps1' }
$patch = $shadows.Substring($start, $end - $start)
if ($Fault -ne 0) {
  $from, $to = @(
    @('operand.index[0] == fog_slot && operand.index[1] == 0)', 'operand.index[0] == fog_slot && operand.index[1] == 1)'),
    @('named("fog_VS_PS")', 'named("fog_VS_P")'),
    @('if (sun_colour && !fog_read && !no_light) {', 'if (sun_colour && fog_slot == UINT32_MAX && !no_light) {'),
    @('if (end_site && read(binding + 4) == 0 && named("fog_VS_PS"))', 'if (read(binding + 4) == 0 && named("fog_VS_PS"))'),
    @('if (sun_colour && !fog_read && !no_light) {', 'if (sun_colour && std::exchange(fog_slot, UINT32_MAX) == UINT32_MAX && !no_light) {'),
    @('saturate_at = (shadowless ? 0 : atlas_saturate_at);', 'saturate_at = atlas_saturate_at;'),
    @('comparisons.clear();', ''),
    @('instruction(&load, OP_MUL, {masked(colour, 0b0111), swizzled(TYPE_TEMP, colour, XYZX), swizzled(TYPE_TEMP, temp, XXXX)});', ''),
    @('if (declare_position) {', 'if (!declare_position) {'),
    @('sun_reads += sun_colour ? 1 : 0;', 'sun_reads += (sun_colour && !fog_read) ? 1 : 0;'),
    @('std::bit_cast<uint32_t>(1.f - floor)}, {1u | (TYPE_IMMEDIATE << 12), std::bit_cast<uint32_t>(floor)}', 'std::bit_cast<uint32_t>(floor)}, {1u | (TYPE_IMMEDIATE << 12), std::bit_cast<uint32_t>(1.f - floor)}'),
    @('if (power == 2) {', 'if (power == 3) {'),
    @('tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(code_at), load.begin(), load.end());',
      'if (!factors.empty()) std::rotate(load.begin() + 50, load.begin() + 59, load.end()); tokens.insert(tokens.begin() + static_cast<ptrdiff_t>(code_at), load.begin(), load.end());'),
    @('size_t sun_reads = 0;', 'size_t sun_reads = 0; std::vector<std::pair<uint8_t, float>> shadowed(reads.begin(), reads.end()); for (auto& read : shadowed) { if (read.first == 0) read = {uint8_t{1}, 0.f}; } reads = shadowed;'),
    @('std::ranges::find(factors, reads[sun_reads - 1])', 'std::ranges::find(factors, reads[sun_reads % reads.size()])'),
    @('if (sun_colour && !fog_read && !no_light) {', 'if (sun_colour && !fog_read) {'),
    @('MINUS_ONE, MINUS_ONE, MINUS_ONE, MINUS_ONE,', '(reads.empty() ? MINUS_ONE : 0u), (reads.empty() ? MINUS_ONE : 0u), (reads.empty() ? MINUS_ONE : 0u), (reads.empty() ? MINUS_ONE : 0u),'))[$Fault - 1]
  if ($patch.Split([string[]]@($from), [StringSplitOptions]::None).Count -ne 2) { throw "-Fault ${Fault}: its line is not in Patch once" }
  $patch = $patch.Replace($from, $to)
}
# S2's and step 6's parameters in the tree's Patch, and step 6's rules (none before them: W0's golden rows alone).
$rules = ''
$forward = Join-Path $twattila 'forward_shadows.hpp'
if (Test-Path -LiteralPath $forward) {
  $rules = [IO.File]::ReadAllText($forward)
  $start = $rules.IndexOf('struct ReadRule {')
  $end = $rules.IndexOf('// After screen_space_shadows::Install and', [Math]::Max($start, 0))
  $rules = if ($start -ge 0 -and $end -ge 0) { $rules.Substring($start, $end - $start) } else { '' }
}
$endSite = $patch.Substring(0, 400) -match 'bool end_site' -and $rules -ne ''
if ($Step -ne 'run') {
  $slots = ($shadows -split "`r?`n" | Where-Object { $_ -match '^constexpr UINT \w+_SLOT' }) -join "`n"
  $harmonics = ([IO.File]::ReadAllLines((Join-Path $twattila 'light_bounce.hpp')) | Where-Object { $_ -match '^constexpr uint32_t AMBIENT_' }) -join "`n"
  $dxbc = (Join-Path $twattila 'dxbc.hpp') -replace '\\', '/'
  $header = "#pragma once`n#include <format>`n#include `"$dxbc`"`nnamespace twattila::light_bounce {`n$harmonics`n}`n" +
            "namespace ambient_patch {`nusing namespace twattila;`n$slots`n$patch`n}  // namespace ambient_patch`n"
  if ($endSite) {
    $sunRead = ($shadows -split "`r?`n" | Where-Object { $_ -match '^using SunRead = ' }) -join "`n"
    $battleWater = ([IO.File]::ReadAllLines($forward) | Where-Object { $_ -match '^constexpr std::array<uint32_t, \d+> BATTLE_WATER = \{.*\};' }) -join "`n"
    $header += "namespace twattila::screen_space_shadows {`n$sunRead`n}`nnamespace twattila::forward_shadows {`n$battleWater`n$rules`n}`n"
    # The chain's other patches and the add-on's tables for them: view_share.hpp's (as test/tw_overlay_reads takes it) with
    # RENDER_SCALE_READS' slots, water_effects.hpp's caustics with WATER_SHADERS.
    $between = {
      param([string]$text, [string]$from, [string]$to, [int]$tail)
      $cutStart = $text.IndexOf($from)
      $cutEnd = $text.IndexOf($to, [Math]::Max($cutStart, 0))
      if ($cutStart -lt 0 -or $cutEnd -lt 0) { throw "the tree changed ('$from'): update run.ps1" }
      $text.Substring($cutStart, $cutEnd + $tail - $cutStart)
    }
    $share = [IO.File]::ReadAllText((Join-Path $twattila 'view_share.hpp')) -replace "`r`n", "`n"
    $water = [IO.File]::ReadAllText((Join-Path $twattila 'water_effects.hpp')) -replace "`r`n", "`n"
    $addon = [IO.File]::ReadAllText((Join-Path $twattila 'addon.cpp')) -replace "`r`n", "`n"
    $wholeNames = ($share -split "`n" | Where-Object { $_ -match '^constexpr std::array<const char\*, \d+> WHOLE_TEXTURES' }) -join "`n"
    $regions = @([regex]::Matches((& $between $addon 'constexpr auto RENDER_SCALE_READS' '}});' 0), '\{\.shader_hash = (0x[0-9A-F]{8}), \.slots = (0b[01]+)') |
                 ForEach-Object { "{$($_.Groups[1].Value)u, $($_.Groups[2].Value)ull}" })
    $waterConstants = ($water -split "`n" | Where-Object { $_ -match '^constexpr (UINT|float) WATER_' }) -join "`n"
    $waterTable = (& $between $addon 'constexpr std::array<twattila::water_effects::WaterShader, ' "`n}};" 4) -replace 'twattila::water_effects::', '' -replace '\b(RIVER|SEA)_BEND', 'Bend::$1'
    $sharePatch = & $between $share 'constexpr uint32_t SLOT = 12;' "// A shader's region read slots" 0
    $waterTypes = & $between $water 'struct WaterOpacity {' "// The game's water shaders, read per game" 0
    $waterPatch = & $between $water 'inline std::vector<uint8_t> PatchWaterCaustics(' "`n}`n" 3
    if ($battleWater -eq '' -or $wholeNames -eq '' -or $regions.Count -ne 50) { throw 'BATTLE_WATER, WHOLE_TEXTURES or RENDER_SCALE_READS changed: update run.ps1' }
    $header += "namespace view_share_patch {`nusing namespace twattila;`n$sharePatch`n$wholeNames`n" +
               "constexpr std::array<std::pair<uint32_t, uint64_t>, $($regions.Count)> REGION_SLOTS = {{$($regions -join ', ')}};`n}  // namespace view_share_patch`n" +
               "namespace water_patch {`nusing namespace twattila;`n$waterConstants`n$waterTypes`n$waterPatch`n$waterTable`n}  // namespace water_patch`n"
    $grass = [IO.File]::ReadAllText((Join-Path $twattila 'grass_fade.hpp')) -replace "`r`n", "`n"
    $grassHashes = & $between $grass 'constexpr std::array<uint32_t, 13> HASHES' "`n};" 3
    $grassPatch = & $between $grass 'inline std::vector<uint8_t> Patch(' "`n}`n" 3
    $header += "#include <bit>`nnamespace grass_patch {`nusing namespace twattila;`nconstexpr UINT SLOT = 8;`n$grassHashes`n$grassPatch`n}  // namespace grass_patch`n"
  }
  [IO.File]::WriteAllText((Join-Path $Out 'ambient_patch.h'), $header)
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  $defines = @(if ($endSite) { '/DPATCH_END_SITE' })
  # The compiler's messages into compile.log (its warnings on stderr are no failure; its exit code is).
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 @defines "/I$Out" "$testRoot\tests.cpp" /Fe:forward_shadows.exe /link d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
    ForEach-Object { "$_" } | Out-File (Join-Path $Out 'compile.log') -Encoding utf8
  $compiled = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  if ($compiled -ne 0) {
    Select-String -LiteralPath (Join-Path $Out 'compile.log') -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
    throw 'forward shadows test compile failed (compile.log)'
  }
}
if ($Step -eq 'build') { return }
if (-not (Test-Path -LiteralPath (Join-Path $Out 'forward_shadows.exe'))) { throw "-Step run: no forward_shadows.exe in $Out (-Step build first)" }
if ($Draw) {
  if (-not $endSite) { throw '-Draw: this tree has no S2' }
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $scopes = if ($Proof -ne '') {
    if ($Rows -ne '') { "${Proof}:$Rows" } elseif ($Proof -eq 'chain') { 'chain:1/2', 'chain:2/2' } else { $Proof }
  } elseif ($Rows -ne '') { "rows:$Rows" } elseif ($All) { 'all' } else { 'design' }
  $code = 0
  foreach ($scope in $scopes) {
    $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_forward_shadows draws ($($scope.Split(':')[0]))" -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
    try {
      $started = Get-Date
      Invoke-Fault "-Fault $Fault, $scope" {
        $test = Start-Process -FilePath (Join-Path $Out 'forward_shadows.exe') -NoNewWindow -PassThru -ArgumentList @(
          @($sourceRoot, $Dumps, $SiteRows, 'draw', $scope, $Packs, $FoldTable) | ForEach-Object { "`"$_`"" })
        $null = $test.Handle  # its exit code is kept only with a handle taken while it runs
        if (-not $test.WaitForExit($LimitS * 1000)) {
          Stop-Process -Id $test.Id -Force -Confirm:$false
          throw "stopped after $LimitS s (-LimitS)"
        }
        $global:LASTEXITCODE = $test.ExitCode
      } -IsFault ($Fault -ne 0)
      $code = [Math]::Max($code, [Math]::Abs($LASTEXITCODE))
      Write-Host "$scope drawn in $([Math]::Round(((Get-Date) - $started).TotalSeconds, 1)) s"
    } finally {
      Exit-GpuLock -Record $record
    }
  }
  $global:LASTEXITCODE = $code
} else {
  Invoke-Fault "-Fault $Fault" { & (Join-Path $Out 'forward_shadows.exe') $sourceRoot $Dumps (Join-Path $testRoot 'golden.tsv') $(if ($Golden -ne '') { 'golden' } else { 'check' }) } -IsFault ($Fault -ne 0)
}
if ($LASTEXITCODE -ne 0) { throw 'forward shadows test failed' }
