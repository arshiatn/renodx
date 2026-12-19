# Total War: WARHAMMER's sun light shaders (the game's bytes from a shader dump: its cso folder, only read), WH1's rt_sun,
# the ambient patch and the SSR resolve replacement on WARP, parts 25, 34 (the resolves on the game's bytes) and 35
# (WH2's legacy fog and DoF CoC on the game's bytes) on the GPU (tests.cpp). screen_space_shadows.hpp's
# Patch and PatchAmbient are copied out of this tree into the build folder's ambient_patch.h (the add-on's header needs ReShade's;
# water_effects.hpp's WaterShader and PatchWaterCaustics too, as water_patch; view_share.hpp's Reflect and Patch as
# view_share_patch), and out of -Before (the commit before Warhammer's AMBIENT_AFTER_HARMONICS_Z) for the other games' bytes.
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock ticket).
# -Warp (or RENODX_TW_TEST_WARP=1): parts 25's, 34's and 35's GPU runs on WARP too, no lock (25's race CONTROL and
# 34's bare-subtraction CONTROL are then not judged: WARP's race is the same every run, and WARP rounds that
# subtraction as the game's). -NoLock: the caller already holds the GPU lock. -OutDir: where the test exe is built and
# run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\. -Parts: the parts to run, a comma list of
# their numbers (tests.cpp's WARHAMMER_SHADERS_PARTS, e.g. '5'); '' = all.
param([Parameter(Mandatory = $true)][string]$Dump, [ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$Lock = '',
      [string]$Before = 'df1aff82', [string]$Wh2Dump = '', [string]$PharaohDump = '', [string]$TroyDump = '', [string]$OutDir = '',
      [switch]$Warp, [switch]$NoLock, [ValidatePattern('^(\d+(,\d+)*)?$')][string]$Parts = '')
# Warhammer II's, Pharaoh's and Troy's dumps (part 25's A50883CE, BAF987B3, F9B80B32): by default the folders next to $Dump.
if ($Wh2Dump -eq '') { $Wh2Dump = $Dump -replace 'twwarhammer_pack', 'twwarhammer2_pack' }
if ($PharaohDump -eq '') { $PharaohDump = $Dump -replace 'twwarhammer_pack', 'twpharaohdynasties_pack' }
if ($TroyDump -eq '') { $TroyDump = $Dump -replace 'twwarhammer_pack', 'twtroy_pack' }
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_warhammer_shaders'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) "tw_warhammer_shaders_test_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$shadows = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\screen_space_shadows.hpp'))
$start = $shadows.IndexOf('inline std::vector<uint8_t> Patch(std::span<const uint8_t> code')
$end = $shadows.IndexOf('struct LightObjects', $start)
if ($start -lt 0 -or $end -lt 0) { throw 'screen_space_shadows.hpp changed: update run.ps1' }
$slots = ($shadows -split "`r?`n" | Where-Object { $_ -match '^constexpr UINT \w+_SLOT' }) -join "`n"
$harmonics = ([IO.File]::ReadAllLines((Join-Path $repairRoot 'src\games\twattila\light_bounce.hpp')) | Where-Object { $_ -match '^constexpr uint32_t AMBIENT_' }) -join "`n"
$dxbc = (Join-Path $repairRoot 'src\games\twattila\dxbc.hpp') -replace '\\', '/'
$header = "#pragma once`n#include `"$dxbc`"`nnamespace twattila::light_bounce {`n$harmonics`n}`n" +
          "namespace ambient_patch {`nusing namespace twattila;`n$slots`n$($shadows.Substring($start, $end - $start))`n}  // namespace ambient_patch`n"
# The same functions at $Before (the other games' bytes must stay the same).
$old = (& git -C $repairRoot show "${Before}:src/games/twattila/screen_space_shadows.hpp") -join "`n"
if ($LASTEXITCODE -ne 0) { throw "git show $Before failed" }
$oldStart = $old.IndexOf('inline std::vector<uint8_t> Patch(std::span<const uint8_t> code')
$oldEnd = $old.IndexOf('struct LightObjects', $oldStart)
$header += "namespace ambient_patch_before {`nusing namespace twattila;`n$slots`n$($old.Substring($oldStart, $oldEnd - $oldStart))`n}  // namespace ambient_patch_before`n"
$water = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\water_effects.hpp'))
$typesStart = $water.IndexOf('struct WaterOpacity {')
$typesEnd = $water.IndexOf("// The game's water shaders, read per game", $typesStart)
$patchStart = $water.IndexOf('inline std::vector<uint8_t> PatchWaterCaustics(')
$patchEnd = $water.IndexOf("`n}", $patchStart)
if ($typesStart -lt 0 -or $typesEnd -lt 0 -or $patchStart -lt 0 -or $patchEnd -lt 0) { throw 'water_effects.hpp changed: update run.ps1' }
$causticsConstants = ($water -split "`r?`n" | Where-Object { $_ -match '^constexpr (UINT|float) WATER_CAUSTICS_(SLOT|TILE)' }) -join "`n"
$header += "namespace water_patch {`nusing namespace twattila;`n$causticsConstants`n$($water.Substring($typesStart, $typesEnd - $typesStart))`n" +
           "$($water.Substring($patchStart, $patchEnd + 2 - $patchStart))`n}  // namespace water_patch`n"
# grass_height.hpp's shader table and Patch (Grass Height Distance, part 18), as grass_patch.
$grass = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twwarhammer\grass_height.hpp'))
$grassTableStart = $grass.IndexOf('struct GrassShader {')
$grassTableEnd = $grass.IndexOf('namespace internal {', $grassTableStart)
$grassPatchStart = $grass.IndexOf('inline std::vector<uint8_t> Patch(')
$grassPatchEnd = $grass.IndexOf('inline bool OnCreatePipeline(', $grassPatchStart)
if ($grassTableStart -lt 0 -or $grassTableEnd -lt 0 -or $grassPatchStart -lt 0 -or $grassPatchEnd -lt 0) { throw 'grass_height.hpp changed: update run.ps1' }
$header += "namespace grass_patch {`n$($grass.Substring($grassTableStart, $grassTableEnd - $grassTableStart))`n" +
           "$($grass.Substring($grassPatchStart, $grassPatchEnd - $grassPatchStart))`n}  // namespace grass_patch`n"
# view_share.hpp's Reflect and Patch (the render scale's bytecode patch: the raycast 021D7515 at 50%, part 24), as view_share_patch.
$share = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\view_share.hpp'))
$shareStart = $share.IndexOf('constexpr uint32_t SLOT = 12;')
$shareEnd = $share.IndexOf("// A shader's region read slots", $shareStart)
if ($shareStart -lt 0 -or $shareEnd -lt 0) { throw 'view_share.hpp changed: update run.ps1' }
$header += "namespace view_share_patch {`nusing namespace twattila;`n$($share.Substring($shareStart, $shareEnd - $shareStart))`n}  // namespace view_share_patch`n"
# modded_auto_exposure.hpp's LumaStatsCode (the add-on's luma statistics choice, R-642; part 25), as luma_select.
$exposure = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twwarhammer2\modded_auto_exposure.hpp')) -replace "`r`n", "`n"
$selectStart = $exposure.IndexOf('inline std::span<const uint8_t> LumaStatsCode(')
$selectEnd = $exposure.IndexOf("`n}`n", $selectStart)
if ($selectStart -lt 0 -or $selectEnd -lt 0) { throw 'modded_auto_exposure.hpp changed: update run.ps1' }
$header += "namespace luma_select {`n$($exposure.Substring($selectStart, $selectEnd + 2 - $selectStart))`n}  // namespace luma_select`n"
[IO.File]::WriteAllText((Join-Path $testBuild 'ambient_patch.h'), $header)
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
# /LARGEADDRESSAWARE: parts 34 / 35's 3840 x 2160 runs peak at ~2.9 GB on WARP; an x86 exe without it has 2 GB and
# crashed there (0xC0000005 after part 33's line).
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "/I$testBuild" "$testRoot\tests.cpp" /Fe:warhammer_shaders.exe /link /OPT:REF /OPT:ICF /LARGEADDRESSAWARE d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'WH1 shader test compile failed' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$callerParts = $env:WARHAMMER_SHADERS_PARTS
$env:WARHAMMER_SHADERS_PARTS = $Parts
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_warhammer_shaders (GPU)' -Kind 'shared' -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'warhammer_shaders.exe') $repairRoot $Dump $Wh2Dump $PharaohDump $TroyDump
  if ($LASTEXITCODE -ne 0) { throw 'WH1 shader test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
  $env:WARHAMMER_SHADERS_PARTS = $callerParts
}
