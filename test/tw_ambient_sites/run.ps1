# R-2019 (PA / PA2): screen_space_shadows.hpp's PatchAmbient site on every game's LIGHT_BOUNCE_DRAWS rows (tests.cpp): the
# bytes against -Base's (CPU), then the PA / PA2 rows and two controls drawn on the GPU at 3840 x 2160 (a shared
# ticket of tools\tw's GPU lock; -NoLock: the caller holds it. ATN 12-22: no graphics work on the processor).
# This tree's Patch / PatchAmbient (as ambient_patch), -Base's (as ambient_patch_base, from git) and this tree's view_share.hpp
# Reflect / Patch (as view_share_patch) are copied into the build folder's ambient_patch.h (the add-on's headers need
# ReShade's), -Base's addon.cpp of each game into base\<game>_addon.cpp.
# -Base: the commit before the fix (1e4fcebfe, atn-mods 12-18 with E-ID0). -OutDir: where the exe is built and run (an antivirus-
# excluded folder; default tools\tw\testbin\tw_ambient_sites). -BytesOnly: part 1 alone. -Part pa / shadowless: part 1
# with part 2 (PA / PA2) or part 3 (R-2042 G2) alone; bounce: part 4 (R-2385 W6: this tree's code with
# RENODX_TW_TRACED_GI_FORM too, as ambient_patch_traced_gi) after part 1. AMBIENT_SITES_HASH (tests.cpp): those rows' part 2 draws.
# -G2Base: part 1 alone against R-2019's merged code (-Base b937f713e unless given): only G2's rows may differ.
# -Step build: the headers, -Base's files and the exe alone (the build queue's part: build_lock.py run -- ... -Step build);
# -Step run: the exe -Step build made, run alone (no compile); default both.
param([string]$Base = '1e4fcebfe', [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [string]$OutDir = '', [switch]$BytesOnly,
      [switch]$NoLock, [ValidateSet('', 'pa', 'shadowless', 'bounce')][string]$Part = '', [switch]$G2Base, [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
if ($G2Base) {
  if (-not $PSBoundParameters.ContainsKey('Base')) { $Base = 'b937f713e' }
  $BytesOnly = $true
}
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ambient_sites'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ambient_sites' }
$baseFolder = Join-Path $testBuild 'base'
if ($Step -ne 'run') {
  New-Item -ItemType Directory -Force -Path $baseFolder | Out-Null
  $twattila = Join-Path $repairRoot 'src\games\twattila'
  $shadows = [IO.File]::ReadAllText((Join-Path $twattila 'screen_space_shadows.hpp'))
  $start = $shadows.IndexOf('inline std::vector<uint8_t> Patch(std::span<const uint8_t> code')
  $end = $shadows.IndexOf('struct LightObjects', $start)
  if ($start -lt 0 -or $end -lt 0) { throw 'screen_space_shadows.hpp changed: update run.ps1' }
  $slots = ($shadows -split "`r?`n" | Where-Object { $_ -match '^constexpr UINT \w+_SLOT' }) -join "`n"
  $sites = ([IO.File]::ReadAllLines((Join-Path $twattila 'light_bounce.hpp')) | Where-Object { $_ -match '^constexpr uint32_t AMBIENT_' }) -join "`n"
  $dxbc = (Join-Path $twattila 'dxbc.hpp') -replace '\\', '/'
  $patch = $shadows.Substring($start, $end - $start)
  $header = "#pragma once`n#include `"$dxbc`"`nnamespace twattila::light_bounce {`n$sites`n}`n" +
            "namespace ambient_patch {`nusing namespace twattila;`n$slots`n$patch`n}  // namespace ambient_patch`n" +
            "#define RENODX_TW_TRACED_GI_FORM`nnamespace ambient_patch_traced_gi {`nusing namespace twattila;`n$slots`n$patch`n" +
            "}  // namespace ambient_patch_traced_gi`n#undef RENODX_TW_TRACED_GI_FORM`n"
  # view_share.hpp's Reflect / Patch (as view_share_patch; R-2019 SHOULD 1: the runtime patches the render scale first),
  # the span tw_overlay_reads\run.ps1 copies.
  $share = [IO.File]::ReadAllText((Join-Path $twattila 'view_share.hpp'))
  $shareStart = $share.IndexOf('constexpr uint32_t SLOT = 12;')
  $shareEnd = $share.IndexOf("// A shader's region read slots", $shareStart)
  if ($shareStart -lt 0 -or $shareEnd -lt 0) { throw 'view_share.hpp changed: update run.ps1' }
  $wholeNames = ($share -split "`r?`n" | Where-Object { $_ -match '^constexpr std::array<const char\*, \d+> WHOLE_TEXTURES' }) -join "`n"
  if ($wholeNames -eq '') { throw 'view_share.hpp changed (WHOLE_TEXTURES): update run.ps1' }
  $header += "namespace view_share_patch {`nusing namespace twattila;`n$($share.Substring($shareStart, $shareEnd - $shareStart))`n" +
             "$wholeNames`n}  // namespace view_share_patch`n"
  Set-Location -LiteralPath $repairRoot
  $old = (& git show "${Base}:src/games/twattila/screen_space_shadows.hpp") -join "`n"
  if ($LASTEXITCODE -ne 0) { throw "git show $Base failed" }
  $oldStart = $old.IndexOf('inline std::vector<uint8_t> Patch(std::span<const uint8_t> code')
  $oldEnd = $old.IndexOf('struct LightObjects', $oldStart)
  if ($oldStart -lt 0 -or $oldEnd -lt 0) { throw "screen_space_shadows.hpp at $Base changed: update run.ps1" }
  $header += "namespace ambient_patch_base {`nusing namespace twattila;`n$slots`n$($old.Substring($oldStart, $oldEnd - $oldStart))`n}  // namespace ambient_patch_base`n"
  [IO.File]::WriteAllText((Join-Path $testBuild 'ambient_patch.h'), $header)
  foreach ($game in 'twattila', 'twrome2', 'twthronesofbritannia', 'twtroy', 'twpharaohdynasties', 'twwarhammer', 'twwarhammer2', 'twwarhammer3') {
    $text = (& git show "${Base}:src/games/$game/addon.cpp") -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "git show ${Base}:src/games/$game/addon.cpp failed" }
    [IO.File]::WriteAllText((Join-Path $baseFolder "${game}_addon.cpp"), $text)
  }
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /D_CRT_SECURE_NO_WARNINGS "/I$testBuild" "$testRoot\tests.cpp" /Fe:ambient_sites.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'ambient sites test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
Set-Location -LiteralPath $testBuild
$callerWarp = $env:RENODX_TW_TEST_WARP
$record = $null
if (-not ($NoLock -or $BytesOnly)) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ambient_sites (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 3 -NeedRamGb 3
}
$callerDraws = $env:AMBIENT_SITES_DRAWS
$callerPart = $env:AMBIENT_SITES_PART
$callerG2Base = $env:AMBIENT_SITES_G2_BASE
try {
  $env:RENODX_TW_TEST_WARP = '0'
  if ($BytesOnly) { $env:AMBIENT_SITES_DRAWS = '0' }
  if ($G2Base) { $env:AMBIENT_SITES_G2_BASE = '1' }
  if ($Part) { $env:AMBIENT_SITES_PART = $Part }
  & (Join-Path $testBuild 'ambient_sites.exe') $repairRoot $Dumps $baseFolder
  if ($LASTEXITCODE -eq 2) { exit 2 }  # nothing ran: the program said why
  if ($LASTEXITCODE -ne 0) { throw 'ambient sites test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
  $env:RENODX_TW_TEST_WARP = $callerWarp
  $env:AMBIENT_SITES_DRAWS = $callerDraws
  $env:AMBIENT_SITES_PART = $callerPart
  $env:AMBIENT_SITES_G2_BASE = $callerG2Base
}
