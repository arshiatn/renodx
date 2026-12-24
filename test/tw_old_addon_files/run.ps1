# An older file of an add-on next to the new one (tests.cpp: twattila/old_addon_files.hpp StandAside): the new one stays off and names
# it. Then two planted faults, which must fail: the versions not compared (two new files shut each other off), and the stem alone
# (Warhammer II's file shuts Warhammer I's off). Last, every add-on that shares twattila's headers asks with its own name before it
# attaches. CPU only: no game, no graphics card, no shaders. -OutDir: the build folder.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_old_addon_files_$Architecture") (Split-Path -Leaf $repairRoot) }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$header = Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\old_addon_files.hpp')
$builds = @(
  @{ Name = 'product'; Cut = '' },
  @{ Name = 'fault_versions'; Cut = '    if (version > own_version || (version == own_version && name_order > 0)) continue;' },
  @{ Name = 'fault_stem'; Cut = ' || std::iswalnum(name[stem.size()]) != 0' })
$triple = $(if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' })
foreach ($build in $builds) {
  $folder = Join-Path $OutDir $build.Name
  $place = Join-Path $folder 'src\games\twattila'
  New-Item -ItemType Directory -Force -Path $place | Out-Null
  if ($build.Cut -and -not $header.Contains($build.Cut)) { throw "$($build.Name): its text is not in the header" }
  Set-Content -LiteralPath (Join-Path $place 'old_addon_files.hpp') -Encoding utf8 -Value $(if ($build.Cut) { $header.Replace($build.Cut, '') } else { $header })
  Set-Location -LiteralPath $folder
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $folder /I $repairRoot /I "$repairRoot\src\games\twattila" `
    /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:old_addon_files.exe /link /OPT:REF /OPT:ICF user32.lib advapi32.lib
  if ($LASTEXITCODE -ne 0) { throw "$($build.Name) did not build" }
  $said = & (Join-Path $folder 'old_addon_files.exe')
  $failures = $LASTEXITCODE
  if (-not $build.Cut) {
    $said
    if ($failures -ne 0) { throw 'the old add-on files test failed' }
  } else {
    if ($failures -eq 0) { throw "$($build.Name) was not caught" }
    "PASS: $($build.Name) is caught ($(@($said)[-1]))"
  }
}
$asked = 0
foreach ($addon in Get-ChildItem -Path (Join-Path $repairRoot 'src\games\*\addon.cpp')) {
  $text = Get-Content -Raw -LiteralPath $addon.FullName
  $game = $addon.Directory.Name
  if ($game -ne 'twattila' -and $text -notmatch '#include "\.\./twattila/') { continue }
  $init = [regex]::Match($text, '(?s)bool AddonInit\(.*?\n\}').Value
  $ask = $init.IndexOf("StandAside(addon_module, L`"renodx-$game`", &settings)) return true;")
  if ($ask -lt 0 -or $ask -gt $init.IndexOf('AttachAddon(')) { throw "$game does not look for its older files before it attaches" }
  if ($text -notmatch '(?s)void AddonUninit\([^\n]*\n(?:(?!\n\}).)*settings::Use\(DLL_PROCESS_DETACH, &settings\);') { throw "$game keeps StandAside's page after the unload" }
  ++$asked
}
if ($asked -lt 16) { throw "only $asked add-ons looked at" }
"OLD ADD-ON FILES: PASS, both faults caught, $asked add-ons ask"
