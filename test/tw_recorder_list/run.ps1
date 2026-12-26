# The recorder's command list is never left open by a reader that gives up (R-2349): extract.py's rule on rt_d3d12.hpp, then tests.cpp with
# the helper's own code, and once without the guard (it must fail). -Step build / run / both; the run takes the graphics card for a moment.
param([ValidateSet('build', 'run', 'both')][string]$Step = 'both', [string]$Out = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_recorder_list') (Split-Path -Leaf $repoRoot) }
if ($Step -ne 'run') {
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  python -I -B "$PSScriptRoot\extract.py" "$repoRoot\src\games\twattila\dlaa_helper\rt_d3d12.hpp" "$Out\recorder_list.inc"
  if ($LASTEXITCODE -ne 0) { throw 'a recorder list can be left open' }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  foreach ($build in @(@('tests', @()), @('without_guard', @('/DWITHOUT_GUARD')))) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /W4 /WX -Wno-missing-designated-field-initializers @($build[1]) `
      "/I$Out" "$PSScriptRoot\tests.cpp" "/Fo$Out\$($build[0]).obj" "/Fe$Out\$($build[0]).exe" /link d3d12.lib
    if ($LASTEXITCODE -ne 0) { throw "$($build[0]) did not compile" }
  }
}
if ($Step -ne 'build') {
  & "$Out\tests.exe"
  if ($LASTEXITCODE -ne 0) { 'FAIL tests'; exit 1 }
  '== without the guard: it must fail'
  & "$Out\without_guard.exe"
  if ($LASTEXITCODE -ne 1) { "FAIL the planted fault was not caught (exit $LASTEXITCODE)"; exit 1 }
  'PASS tw_recorder_list, its planted fault caught'
}
exit 0
