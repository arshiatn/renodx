# The shared pieces of the soldiers' corners. tests.cpp: their places, their list, when a buffer is written again or released, which draws the
# helper lets in, whether last frame's corners stand. shader_tests.cpp: the passes' own HLSL as C++ (rt_sway's lists, rt_own_skies against
# rt_skies). Each planted fault is found by its rule. No graphics card, no game build, seconds.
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
