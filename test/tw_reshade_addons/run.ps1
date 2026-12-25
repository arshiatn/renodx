# twattila/reshade_addons.hpp against ReShade's own config code (tests.cpp; no device, no window), then six planted faults that
# must each fail. -OutDir: where the test is built and run (default: the maintainer's excluded test folder).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_reshade_addons'
$external = Join-Path $repairRoot 'external'
if (-not (Get-ChildItem -LiteralPath (Join-Path $external 'reshade') -Force -ErrorAction SilentlyContinue)) { $external = 'D:\Dev\renodx\external' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_reshade_addons_$Architecture") (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild

# ReShade's bodies, from GetBasePath to the last one before its device code.
$source = [IO.File]::ReadAllText("$external\reshade\source\addon.cpp")
$from = $source.IndexOf('void ReShadeGetBasePath(')
$to = $source.IndexOf('#include "d3d9/d3d9_impl_device.hpp"')
if ($from -lt 0 -or $to -lt $from) { throw "ReShade's addon.cpp has another form: read it again" }
[IO.File]::WriteAllText("$testBuild\reshade_addon_config.h", $source.Substring($from, $to - $from))

# tests.cpp spells ReShade's names and its key out: they have to be the ones ReShade's own loader compares.
$manager = [IO.File]::ReadAllText("$external\reshade\source\addon_manager.cpp")
foreach ($words in 'info.name = "Generic Depth";', 'info.name = "Effect Runtime Sync";', 'config.get("ADDON", "DisabledAddons", disabled_addons);') {
  if (-not $manager.Contains($words)) { throw "ReShade's addon_manager.cpp lacks '$words': read it again" }
}

# The header, and one copy a fault.
$header = [IO.File]::ReadAllText("$repairRoot\src\games\twattila\reshade_addons.hpp").Replace('"../../utils/', '"src/utils/')
$faults = [ordered]@{
  no_mark        = @('reshade::set_config_value(nullptr, section.c_str(), mark(name).c_str(), 1);', '')
  one_mark       = @('return "TurnedOffOnce " + std::string(name);', 'return std::string("TurnedOffOnce");')
  one_entry      = @('added.append(name).push_back(''\0'');', 'added.append(name).push_back('','');')
  overwrites     = @('listed += added;', 'listed = added;')
  twice          = @('if (std::ranges::find(entries, name) != entries.end()) continue;', '')
  read_only_file = @('} else if (GetLastError() != ERROR_FILE_NOT_FOUND) {', '} else if (false) {')
}
$headers = [ordered]@{ whole = $header }
foreach ($fault in $faults.Keys) {
  if (-not $header.Contains($faults[$fault][0])) { throw "Fault $fault has no place in the header" }
  $headers[$fault] = $header.Replace($faults[$fault][0], $faults[$fault][1])
}
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$options = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '/I', $repairRoot, '/I', $testBuild, '/I', "$external\reshade",
             '/I', "$external\reshade\include", '/I', "$external\reshade\deps\utfcpp\source", '/I', "$external\frozen\include", '/I', "$external\gtl\include")
& 'C:\Program Files\LLVM\bin\clang-cl.exe' @options /c "$testRoot\reshade_config.cpp" "$external\reshade\source\ini_file.cpp"
if ($LASTEXITCODE -ne 0) { throw "ReShade's config code does not compile" }
foreach ($name in $headers.Keys) {
  [IO.File]::WriteAllText("$testBuild\$name.hpp", $headers[$name])
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @options "/DTW_RESHADE_ADDONS_HEADER=<$name.hpp>" "$testRoot\tests.cpp" reshade_config.obj ini_file.obj "/Fo$name.obj" "/Fe:$name.exe" /link /OPT:REF /OPT:ICF user32.lib
  if ($LASTEXITCODE -ne 0) { throw "The test does not compile ($name)" }
  $said = & "$testBuild\$name.exe"
  $code = $LASTEXITCODE
  if ($name -eq 'whole') {
    $said
    if ($code -ne 0) { throw 'ReShade add-ons test failed' }
  } else {
    if ($code -ne 1) { throw "Fault $name was not seen (exit $code)" }
    "Fault $name seen: " + (@($said | Where-Object { $_ -like 'FAIL*' })[0])
  }
}
exit 0  # the last fault ended its program with an error, as it must
