# The unified mode's ReSTIR PT module's settings and shared functions (tests.cpp: the gates): the settings on the CPU, the
# rest on the graphics card, under the maintainer's shared GPU lock where there is one, a ticket a part, at most -AtOnce at a time. Four programs: the tests
# (their shaders are kept: test\tw_shader_cache.hpp), CONTROL_PT_PARAMS_NONRR's, PICTURE_ODD's (part odd) and PICTURE_LARGE's
# (shine_large: its light at 1280 x 720, run with the part shine).
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Rtxdi: RTXDI-Library's root (build\downloads' extracted b67f61cd). -Agility: the folder of the Agility SDK's D3D12Core.dll,
# which the _omm form of the leaves with holes needs (without it Windows' own D3D12, and that form is not run). -Out: the
# programs' folder. -Hard: the most seconds the card may take for a part (sky took 250 to 358, shine over 600 beside other work). -Parts: some of the card's parts (a,b; default $every). -BuildOnly: the programs only (in a build slot); -NoBuild: the tests with the programs as they are (so no build
# slot waits for the card). -Other: another tree whose initial pass gives the same light (parts level, sky_same and sky_slots).
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Agility = '', [string]$Out = '', [int]$Hard = 1800, [string[]]$Parts = @(), [switch]$BuildOnly, [switch]$NoBuild, [int]$AtOnce = 6, [string]$Other = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$every = 'module', 'temporal', 'spatial', 'light', 'uncovered', 'still', 'holes', 'nearing', 'sky', 'nrd', 'shine', 'dark', 'hits', 'slots', 'lights', 'level', 'leaf', 'water', 'haze', 'sky_pick', 'sky_kept', 'sky_same', 'sky_slots', 'sky_slots_kept', 'sky_slots_same', 'odd'
$Parts = if ($Parts) { Get-PartNames $Parts $every } else { $every }
$Parts = @($Parts | ForEach-Object { $_; if ($_ -eq 'shine') { 'shine_large' } })
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Agility -eq '') { $Agility = Join-Path $repairRoot 'build\downloads\agility\1.621.0\extracted\build\native\bin\x64' }
if ($Other -ne '') { $Other = (Resolve-Path -LiteralPath $Other).Path }
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_pt') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
if (-not $NoBuild) {
  if (Test-Path -LiteralPath "$Agility\D3D12Core.dll") {
    New-Item -ItemType Directory -Force -Path (Join-Path $Out 'D3D12') | Out-Null
    Copy-Item -Path "$Agility\*.dll" -Destination (Join-Path $Out 'D3D12') -Force
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  foreach ($program in @(@('rt_pt', @()), @('rt_pt_control', @('/DCONTROL_PT_PARAMS_NONRR')), @('rt_pt_odd', @('/DPICTURE_ODD')), @('rt_pt_large', @('/DPICTURE_LARGE')))) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS @($program[1]) `
      -Wno-invalid-offsetof "-imsvc$Rtxdi\Include" "$PSScriptRoot\tests.cpp" "$Rtxdi\Source\ReSTIRPT.cpp" "$Rtxdi\Source\RtxdiUtils.cpp" `
      "/Fe:$($program[0]).exe" /link d3d12.lib dxgi.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "ReSTIR PT module test compile failed ($($program[0]))" }
  }
}
if ($BuildOnly) { return }
foreach ($program in 'rt_pt', 'rt_pt_control') {
  "=== $program, settings"
  & (Join-Path $Out "$program.exe") $repairRoot $Bin "$Rtxdi\Include" settings | Tee-Object -FilePath (Join-Path $Out "$program.txt")
  if ($LASTEXITCODE -ne 0) { throw "ReSTIR PT module test failed ($program)" }
}
'=== rt_pt on the graphics card'
. (Join-Path $PSScriptRoot '..\tw_side_by_side.ps1')
$runs = @($Parts | ForEach-Object { $part = $_; @{ Exe = Join-Path $Out $(switch ($_) { 'odd' { 'rt_pt_odd.exe' } 'shine_large' { 'rt_pt_large.exe' } default { 'rt_pt.exe' } }); Arguments = @($repairRoot, $Bin, "$Rtxdi\Include", $_) + @($Other | Where-Object { $_ -and $part -in 'level', 'sky_same', 'sky_slots' }); Note = "tw_rt_pt $_ (GPU), limit $Hard s" } })
$index = 0
Invoke-SideBySide -Runs $runs -AtOnce $AtOnce -VramGb 2 -RamGb 2 -Minutes ($Hard / 60) -Script $PSCommandPath | ForEach-Object {
  $part = $Parts[$index++]
  $_.Lines | Tee-Object -FilePath (Join-Path $Out "rt_pt_$part.txt")
  "($part`: $([int]$_.Seconds) s)"
  if ($_.Code -ne 0) { throw "ReSTIR PT module test failed ($part)" }
}
$open = @(Select-String -LiteralPath ($Parts | ForEach-Object { Join-Path $Out "rt_pt_$_.txt" }) -Pattern '^FAIL \(open').Count
"RT PT: every counted gate PASS$(if ($open) { "; $open open FAIL above, not counted: each line says why" })"
