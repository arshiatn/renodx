# The helper's log line about NVIDIA's driver settings for the game (tests.cpp; the driver is a fake one in it: no game, no
# device, no driver setting read or changed). Needs NVIDIA's NVAPI headers in build\downloads\nvapi (dlaa_helper\build.ps1's).
# -Step build: the exe alone (the build queue); -Step run: the exe made before. -OutDir: where it goes. -Fault: planted into a
# copy, the test must fail: swapped (On and Off of Threaded optimization), own_path (the running exe's settings instead of the
# game's), wiring (main.cpp asks for the helper's own path), session (a failed load leaves the session open).
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$OutDir = '',
      [ValidateSet('', 'swapped', 'own_path', 'wiring', 'session')][string]$Fault = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_driver_profile\$(Split-Path -Leaf $repoRoot)" }
if ($Fault -ne '') { $OutDir = Join-Path $OutDir $Fault }
$source = Join-Path $OutDir 'source'
$folder = Join-Path $source 'src\games\twattila\dlaa_helper'
New-Item -ItemType Directory -Force -Path $folder | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  # The fault's file, the text that stands there once, and what stands in its place.
  $faults = @{
    swapped = @('driver_profile.hpp', "_ENABLE) threaded_name = `"On`";`n      if (threaded == OGL_THREAD_CONTROL_DISABLE)",
                "_DISABLE) threaded_name = `"On`";`n      if (threaded == OGL_THREAD_CONTROL_ENABLE)")
    own_path = @('driver_profile.hpp', 'std::ranges::copy(path, name);', 'GetModuleFileNameW(nullptr, reinterpret_cast<wchar_t*>(name), NVAPI_UNICODE_STRING_MAX);')
    wiring = @('main.cpp', 'QueryFullProcessImageNameW(game, 0, path.data(), &length)', 'QueryFullProcessImageNameW(GetCurrentProcess(), 0, path.data(), &length)')
    session = @('driver_profile.hpp', '  NvAPI_DRS_DestroySession(session);', '  if (!line.empty()) NvAPI_DRS_DestroySession(session);')
  }
  foreach ($name in 'driver_profile.hpp', 'main.cpp') {
    $text = [IO.File]::ReadAllText((Join-Path $repoRoot "src\games\twattila\dlaa_helper\$name")).Replace("`r`n", "`n")
    if ($Fault -ne '' -and $faults[$Fault][0] -eq $name) {
      $right = $faults[$Fault][1]
      if ([regex]::Matches($text, [regex]::Escape($right)).Count -ne 1) { throw "'$right' is not in $name once" }
      $text = $text.Replace($right, $faults[$Fault][2])
    }
    [IO.File]::WriteAllText((Join-Path $folder $name), $text)
  }
  $nvapi = Join-Path $repoRoot 'build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e'
  if (-not (Test-Path -LiteralPath "$nvapi\nvapi.h")) { throw "No NVAPI headers in $nvapi" }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "-imsvc$nvapi" /I $source "$PSScriptRoot\tests.cpp" /Fe:driver_profile.exe /link /OPT:REF /OPT:ICF
  if ($LASTEXITCODE -ne 0) { throw 'Driver profile test compile failed' }
}
if ($Step -ne 'build') {
  # Whose settings: main.cpp gives the line the path of the game's process.
  $main = [IO.File]::ReadAllText((Join-Path $folder 'main.cpp'))
  if ($main -notmatch 'path\.resize\(QueryFullProcessImageNameW\(game, 0, path\.data\(\), &length\) != FALSE \? length : 0\);\s+try \{\s+std::thread\(\[path\] \{\s+try \{\s+if \(const std::string line = twattila::dlaa_helper::DriverProfileLine\(path\);') {
    throw "FAIL main.cpp does not ask for the game's own path"
  }
  "ok   main.cpp asks for the game's own path"
  & (Join-Path $OutDir 'driver_profile.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Driver profile test failed' }
}
