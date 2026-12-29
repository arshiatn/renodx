# The shared pieces of the soldiers' corners. tests.cpp: their places, their list, when a buffer is written again or released, which draws the
# helper lets in, whether last frame's corners stand. shader_tests.cpp: the passes' own HLSL as C++ (rt_sway's lists, rt_own_skies against
# rt_skies). Each planted fault is found by its rule, those of FAULTS in a copy of rt_pieces.hpp. No graphics card, no game build, a minute.
# -Out: the build folder (test programs only in the maintainer's excluded folder).
# -Device: device_tests.cpp too, on the real Direct3D 11 device (a card job): the word on a new device, buffers behind the places.
param([string]$Out = '', [switch]$Device)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_pieces') (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Out
& python -I "$PSScriptRoot\shaders.py" $repoRoot (Join-Path $Out 'shaders.inc')
if ($LASTEXITCODE -ne 0) { throw 'Shared pieces: the shaders'' text could not be read' }
$programs = @(@{ Source = 'tests.cpp'; Name = 'rt_pieces' }, @{ Source = 'shader_tests.cpp'; Name = 'rt_pieces_shaders' })
if ($Device) { $programs += @{ Source = 'device_tests.cpp'; Name = 'rt_pieces_device' } }
foreach ($program in $programs) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++latest /EHsc /O2 /MT /W4 /DNOMINMAX -Wno-missing-designated-field-initializers "/I$repoRoot" "/I$Out" "$PSScriptRoot\$($program.Source)" "/Fe:$($program.Name).exe"
  if ($LASTEXITCODE -ne 0) { throw "Shared pieces test compile failed: $($program.Source)" }
  & (Join-Path $Out "$($program.Name).exe")
  if ($LASTEXITCODE -ne 0) { throw "Shared pieces test failed: $($program.Source)" }
}
# Planted in the header itself: tests.cpp has to say `Finds` of each.
$FAULTS = @(
  @{ Name = 'turn_at_first_piece'; Text = 'return made != 0 && made >='; Fault = 'return made != 0 && 1000 >='; Finds = 'FAIL a half made second set' },
  @{ Name = 'wrong_set_goes'; Text = 'if (pieces_[place].set != read_set_)'; Fault = 'if (pieces_[place].set == read_set_)'; Finds = 'FAIL one set again behind a turn' },
  @{ Name = 'goes_before_first_turn'; Text = 'if (pieces_[place].set != read_set_)'; Fault = 'if (pieces_[place].set == set_)'; Finds = 'FAIL one set again before the first turn' },
  @{ Name = 'read_set_not_noted'; Text = 'read_set_ = set_;'; Fault = ''; Finds = 'FAIL 300 battles, two sets come and go' })
$header = 'src\games\twattila\rt_pieces.hpp'
$text = [IO.File]::ReadAllText((Join-Path $repoRoot $header))
foreach ($fault in $FAULTS) {
  if ($text.Split([string[]]@($fault.Text), [StringSplitOptions]::None).Count -ne 2) { throw "Planted fault $($fault.Name): its line is not there once" }
  $copy = Join-Path $Out "faults\$($fault.Name)"
  New-Item -ItemType Directory -Force -Path (Split-Path (Join-Path $copy $header)) | Out-Null
  [IO.File]::WriteAllText((Join-Path $copy $header), $text.Replace($fault.Text, $fault.Fault).Replace('"./dlaa_bridge.h"', '"src/games/twattila/dlaa_bridge.h"'))
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++latest /EHsc /O2 /MT /DNOMINMAX -Wno-missing-designated-field-initializers "/I$copy" "/I$repoRoot" "/I$Out" "$PSScriptRoot\tests.cpp" "/Fe:$($fault.Name).exe"
  if ($LASTEXITCODE -ne 0) { throw "Planted fault $($fault.Name) does not compile" }
  $said = & (Join-Path $Out "$($fault.Name).exe")
  $code = $LASTEXITCODE
  $said | Where-Object { $_ -like 'FAIL ?*' } | ForEach-Object { "$($fault.Name): $_" }
  if ($code -eq 0 -or -not ($said | Where-Object { $_.StartsWith($fault.Finds) })) { throw "Planted fault $($fault.Name): NOT FOUND" }
}
"PASS: $($FAULTS.Count) of $($FAULTS.Count) planted faults of the header found"
