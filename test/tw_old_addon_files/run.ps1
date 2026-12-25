# Older files of an add-on next to the new one (tests.cpp: twattila/old_addon_files.hpp Register and StandAside), in a folder that is
# gone through as ReShade does. Then four planted faults, which must fail in the cases named: StandAside for every older file (a new
# file beside an old plain one switches off, and ReShade refuses the old one: nothing runs), files ReShade does not load counted
# too, another game's file named (Warhammer II's beside Warhammer I's), and
# the entry left in the list of a ReShade without our ImGui version. Last, every add-on that shares twattila's headers
# registers and asks with its own name before it attaches, exports the one NAME, and never answers FALSE in DllMain when it is
# refused. CPU only: no game, no graphics card, no shaders. -OutDir: the build folder.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_old_addon_files_$Architecture") (Split-Path -Leaf $repairRoot) }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$header = Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\old_addon_files.hpp')
$builds = @(
  @{ Name = 'product'; Cut = '' },
  @{ Name = 'fault_every_old_file'; Cut = ' + L"_dlss"'; Fails = @('a new file with its version in the name, an old plain one', 'a second download, an old plain one', 'two new files, the newer first by name') },
  @{ Name = 'fault_not_loaded'; Cut = '    if (_wcsicmp(extension.c_str(), L".addon") != 0 && _wcsicmp(extension.c_str(), OWN_EXTENSION) != 0) continue;'; Fails = @("files that are not this add-on's") },
  @{ Name = 'fault_other_game'; Cut = ' || std::iswalnum(name[start.size()]) != 0'; Fails = @("refused, with files that are not this add-on's") },
  @{ Name = 'fault_left_listed'; Cut = '  reshade::unregister_addon(addon_module);'; Fails = @('a ReShade without our ImGui version') })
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
    foreach ($case in $build.Fails) {
      if (-not @($said | Where-Object { $_.StartsWith("FAIL: ${case}:") }).Count) { throw "$($build.Name) was not caught: $case" }
    }
    "PASS: $($build.Name) is caught ($(@($said)[-1]))"
  }
}
$asked = 0
foreach ($addon in Get-ChildItem -Path (Join-Path $repairRoot 'src\games\*\addon.cpp')) {
  $text = Get-Content -Raw -LiteralPath $addon.FullName
  $game = $addon.Directory.Name
  if ($game -ne 'twattila' -and $text -notmatch '#include "\.\./twattila/') { continue }
  $init = [regex]::Match($text, '(?s)bool AddonInit\(.*?\n\}').Value
  $register = $init.IndexOf("if (!twattila::old_addon_files::Register(addon_module, L`"renodx-$game`")) return false;")
  $ask = $init.IndexOf("StandAside(addon_module, L`"renodx-$game`", &settings)) return true;")
  if ($register -lt 0 -or $ask -lt $register -or $ask -gt $init.IndexOf('AttachAddon(')) { throw "$game does not look for its older files before it attaches" }
  if ($text -notmatch 'const char\* NAME = "RenoDX";') { throw "$game exports another NAME: ReShade starts it beside its older files" }
  if (-not $text.Contains('addon_registered = reshade::register_addon(h_module);')) { throw "$game answers FALSE in DllMain when ReShade refuses it" }
  if ($text -notmatch '(?s)void AddonUninit\([^\n]*\n(?:(?!\n\}).)*settings::Use\(DLL_PROCESS_DETACH, &settings\);') { throw "$game keeps StandAside's page after the unload" }
  ++$asked
}
if ($asked -lt 16) { throw "only $asked add-ons looked at" }
"OLD ADD-ON FILES: PASS, all four faults caught, $asked add-ons ask"
exit 0  # not the last planted fault's code
