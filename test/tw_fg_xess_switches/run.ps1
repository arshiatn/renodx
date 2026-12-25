# XeSS Frame Generation's switches in the real helper (tests.cpp), Intel's DLLs replaced by a stand-in in -Out only.
# -Helper: a folder with renodx-tw-dlaa64.exe and nvngx_dlss.dll; -Control: one of a helper before these rules, every part of
# the test must fail on it. On the card, on a desktop of its own (no window on the screen).
param([Parameter(Mandatory)][string]$Helper, [Parameter(Mandatory)][string]$Out, [string]$Control = '', [switch]$NoBuild, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
# RENODX_TW_TEST_STEP=build: built, not run (no build slot is held while the run waits for its ticket); -NoBuild: run what is built.
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  $clang = 'C:\Program Files\LLVM\bin\clang-cl.exe'
  $common = '--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations'
  & $clang @common /LD /I "$root\build\downloads\xess\extracted\inc" "$PSScriptRoot\stand_in.cpp" "/Fo:$Out\stand_in.obj" "/Fe:$Out\stand_in.dll" /link dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'the stand-in did not compile' }
  & $clang @common /I $root /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fo:$Out\tests.obj" "/Fe:$Out\fg_xess_switches.exe" /link user32.lib d3d11.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'the test did not compile' }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { exit 0 }
. "$root\test\tw_run_on_card.ps1"
. "$root\test\tw_fault_run.ps1"
$codes = @{}
foreach ($run in @(@('new', $Helper), @('control', $Control))) {
  $name, $source = $run
  if ($source -eq '') { continue }
  $folder = "$Out\$name"
  New-Item -ItemType Directory -Force $folder | Out-Null
  foreach ($file in 'renodx-tw-dlaa64.exe', 'nvngx_dlss.dll') { Copy-Item -LiteralPath "$source\$file" $folder -Force }
  Copy-Item "$Out\fg_xess_switches.exe" $folder -Force
  Copy-Item "$Out\stand_in.dll" "$folder\libxess_fg.dll" -Force
  Copy-Item "$Out\stand_in.dll" "$folder\libxell.dll" -Force
  # Its exit code: a bit for each of its four parts that failed.
  Invoke-Fault $name { Invoke-OnCard -Exe "$folder\fg_xess_switches.exe" -Minutes 4 -VramGb 3 -RamGb 2 -NoLock:$NoLock } -IsFault ($name -eq 'control') -OtherVerdict { param($code) $code -in 0..15 }
  $codes[$name] = $LASTEXITCODE
}
if ($codes.new -ne 0) { "VERDICT FAIL: exit $($codes.new)"; exit 1 }
if ($Control -ne '' -and $codes.control -ne 15) { "VERDICT FAIL: the control must fail in all four parts (15), got $($codes.control)"; exit 1 }
'VERDICT PASS'
exit 0
