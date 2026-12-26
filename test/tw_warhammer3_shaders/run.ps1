# Warhammer III's shaders against the game's on the GPU at 3840 x 2160 (tests.cpp): the rays' dynamic casters (03298FD5,
# 1C3500F0, 70F4C9F9), Reflection Quality's water march (EF6B7767 against ssr_game_march), Modded Auto Exposure, the sun mask's
# contact march off (E6BCBA8A, F09472EC), the point lights' shadows under the rays (the map per untraced light, the rays' per traced
# one), the resolve under the rays without the hits' mips (Skip the Game's Reflection Passes), the sun light builds without a
# shadow (76A707E5, F9F8CE80), the rays' cut-outs, the upscaler's optional inputs, the far trees' cards and, below 100% render scale,
# the waters' bed and the reads of the depth (below_100.hpp).
# -GameShaders: the folder of the game's dumped csos, only read. -Built: the add-on's compiled shaders
# (build\twwarhammer3.include\embed after a twwarhammer3 build). -OutDir: where the test exe is built and run (ATN's
# antivirus-excluded test folder, tools\tw\testbin); else build\.
# -Older: a folder with an older build's 0x89AF6FF5.cso (reflection00 before its one-occlusion fix): part 6's control.
# (Made from any later tree's reflection00 with commit b455152e2 undone and the line "if (rt_here) r0.x = 1.f;" out: part 13's control too.)
# With rr_extra_inputs.cso before 1bddaccb6 part 10's control, with rt_capture_far_tree*.cso before the lean part 11's: the three together.
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
# screen_space_shadows.hpp's Patch and PatchAmbient are copied out of this tree, and out of -Before (the commit before the sun builds
# without a shadow took the rays': a control), into the build folder's sun_patch.h (the add-on's header needs ReShade's); so is
# water_effects.hpp's PatchWaterScaleLine, which runs behind the battle waters' bend.
# -Part shadows: parts 4 and 8 to 12 alone; -Part reflections: 6, 7 and 13 alone (-Built needs 0x89AF6FF5.cso only). -Part motion: 14 and 15 alone, -Part below100: 16 alone (-Built is not read). -Step build: the exe alone (the build queue's part); -Step run: the exe it made.
# amd64 only (Warhammer III is 64-bit).
param([string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso', [string]$Built = '',
      [string]$Lock = '', [string]$OutDir = '', [string]$Older = '', [string]$Before = '1bddaccb6',
      [ValidateSet('', 'shadows', 'reflections', 'motion', 'below100')][string]$Part = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Built -eq '') { $Built = Join-Path $repairRoot 'build\twwarhammer3.include\embed' }
$testRoot = Join-Path $repairRoot 'test\tw_warhammer3_shaders'
$testBuild = if ($OutDir) { Join-Path $OutDir 'tw_warhammer3_shaders_amd64' } else { Join-Path $repairRoot 'build\tw_warhammer3_shaders_test_amd64' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $header = "#pragma once`n#include `"$((Join-Path $repairRoot 'src\games\twattila\dxbc.hpp') -replace '\\', '/')`"`n"
  $sites = ([IO.File]::ReadAllLines((Join-Path $repairRoot 'src\games\twattila\light_bounce.hpp')) | Where-Object { $_ -match '^constexpr uint32_t AMBIENT_' }) -join "`n"
  $header += "namespace twattila::light_bounce {`n$sites`n}`n"
  $old = (& git -C $repairRoot show "${Before}:src/games/twattila/screen_space_shadows.hpp") -join "`n"
  if ($LASTEXITCODE -ne 0) { throw "git show $Before failed" }
  foreach ($one in @(@('sun_patch', [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\screen_space_shadows.hpp'))), @('sun_patch_before', $old))) {
    $text = $one[1]
    $start = $text.IndexOf('inline std::vector<uint8_t> Patch(std::span<const uint8_t> code')
    $end = $text.IndexOf('struct LightObjects', $start)
    if ($start -lt 0 -or $end -lt 0) { throw 'screen_space_shadows.hpp changed: update run.ps1' }
    $slots = ($text -split "`r?`n" | Where-Object { $_ -match '^constexpr UINT \w+_SLOT' }) -join "`n"
    $header += "namespace $($one[0]) {`nusing namespace twattila;`n$slots`n$($text.Substring($start, $end - $start))`n}  // namespace $($one[0])`n"
  }
  $text = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\water_effects.hpp'))
  $start = $text.IndexOf('inline std::vector<uint8_t> PatchWaterScaleLine(')
  $end = $text.IndexOf("// The game's bytes as created", $start)
  if ($start -lt 0 -or $end -lt 0) { throw 'water_effects.hpp changed: update run.ps1' }
  $header += "namespace water_text {`nusing namespace twattila;`n$($text.Substring($start, $end - $start))`n}  // namespace water_text`n"
  [IO.File]::WriteAllText((Join-Path $testBuild 'sun_patch.h'), $header)
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations "/I$testBuild" "/I$repairRoot" "/I$repairRoot\external\reshade" "/I$repairRoot\external\frozen\include" "/I$repairRoot\external\Detours\include" "/I$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:warhammer3_shaders.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Warhammer III shader test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
Set-Location -LiteralPath $testBuild
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerPart = $env:WH3_SHADERS_PART
$env:WH3_SHADERS_PART = $Part
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # The queue goes by what a note's runs took so far: the one part has its own note, not the whole program's.
  $note = if ($Part -eq 'below100') { 'tw_warhammer3_shaders below 100 % (GPU)' } else { 'tw_warhammer3_shaders (GPU)' }
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note $note -Kind shared -SettleS 0 -NeedVramGb 4 -NeedRamGb 3 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # Also kept in last_run.txt (a failing run's lines survive a caller's pipeline).
  & (Join-Path $testBuild 'warhammer3_shaders.exe') $GameShaders $Built $repairRoot $(if ($Older) { $Older }) | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Warhammer III shader test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:WH3_SHADERS_PART = $callerPart
}
