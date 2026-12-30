# The unified mode's ReSTIR PT module's settings and shared functions (tests.cpp: the gates): the settings on the CPU, the
# rest on the graphics card, under the maintainer's shared GPU lock where there is one, a ticket a part, at most -AtOnce at a time. Four programs: the tests
# (their shaders are kept: test\tw_shader_cache.hpp), CONTROL_PT_PARAMS_NONRR's, PICTURE_ODD's (part odd) and PICTURE_LARGE's
# (shine_large: its light at 1280 x 720, run with the part shine).
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Rtxdi: RTXDI-Library's root (build\downloads' extracted b67f61cd). -Agility: the folder of the Agility SDK's D3D12Core.dll,
# which the _omm form of the leaves with holes needs (without it Windows' own D3D12, and that form is not run). -Out: the
# programs' folder. -Hard: the most seconds the card may take for a part (hits takes 1,800, sky_kept 900). -Parts: some of the card's parts (a,b; default $every). -BuildOnly: the programs and their shaders (in a build slot: tw_translate_ahead.ps1); -NoBuild: the tests with the programs as they are (so no build
# slot waits for the card). -Other: another tree whose initial pass gives the same light (parts level, sky_same and sky_slots: the road before the picked sky), or whose passes know no sheet (part sheets; sheets_hybrid: the hybrid's) or no waves of far water (part water_waves).
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Agility = '', [string]$Out = '', [int]$Hard = 3600, [string[]]$Parts = @(), [switch]$BuildOnly, [switch]$NoBuild, [int]$AtOnce = 6, [string]$Other = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$every = 'module', 'temporal', 'spatial', 'light', 'uncovered', 'still', 'holes', 'nearing', 'sky', 'overhang', 'nrd', 'shine', 'plants', 'sheets', 'sheets_hybrid', 'dark', 'hits', 'caustics', 'mirror_sky', 'slots', 'lights', 'level', 'leaf', 'water', 'water_smoke', 'water_waves', 'water_way', 'water_bent', 'haze', 'smoke', 'two_slots', 'forms', 'cells', 'sky_pick', 'sky_tiles', 'sky_kept', 'sky_same', 'sky_slots', 'sky_slots_kept', 'sky_slots_same', 'faces', 'odd'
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
  # The words the helper gives the water's pass, by its own lines (water.hpp): their struct, the bits they name and the block that fills them;
  # the line of the smoke or of far water's waves left out where a planted fault says so.
  $helper = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\dlaa_helper\rt_d3d12.hpp')).Replace("`r`n", "`n")
  function Get-HelperText([string]$first, [string]$last) {
    $at = $helper.IndexOf($first, [StringComparison]::Ordinal)
    if ($at -lt 0 -or $helper.IndexOf($first, $at + 1, [StringComparison]::Ordinal) -ge 0) { throw "rt_d3d12.hpp: not found once: $first" }
    $end = $helper.IndexOf($last, $at, [StringComparison]::Ordinal)
    if ($end -lt 0) { throw "rt_d3d12.hpp: no end of $first" }
    $helper.Substring($at, $end - $at + $last.Length)
  }
  $bits = 'PATH_REFLECT_FOG', 'PATH_LOCAL_LIGHTS', 'LIGHTS_IN_PATHS', 'LIGHTS_REGIR', 'LIGHTS_WATER_LOBE' | ForEach-Object { Get-HelperText "static constexpr uint32_t $_ = " ';' }
  $words = (Get-HelperText 'PathConstants water_words = pt_words_;' 'std::memcpy(slot.paths_data + PATHS_BYTES, &water_words').Replace('std::memcpy(slot.paths_data + PATHS_BYTES, &water_words', '')
  $smoke = 'water_words.smoke_store = constants.smoke_store;'
  $waves = 'water_words.lights_in_bounce |= constants.lights_in_bounce & LIGHTS_WATER_LOBE;'
  foreach ($line in $smoke, $waves) { if (([regex]::Matches($words, [regex]::Escape($line))).Count -ne 1) { throw "rt_d3d12.hpp, the water's words: not found once: $line" } }
  $header = "#pragma once`n#include <array>`n#include <cstdint>`nnamespace tw_rt_pt::host {`n$($bits -join "`n")`n$(Get-HelperText 'struct PathConstants {' "`n  };")`n" +
            "inline PathConstants WaterWords(const PathConstants& pt_words_, const PathConstants& constants, bool torches, bool torch_light, bool regir, bool smoke_left_out, bool waves_left_out) {`n" +
            "$($words.Replace($smoke, "if (!smoke_left_out) $smoke").Replace($waves, "if (!waves_left_out) $waves"))`nreturn water_words;`n}`n}  // namespace tw_rt_pt::host`n"
  [IO.File]::WriteAllText((Join-Path $Out 'helper_water_words.hpp'), $header, (New-Object System.Text.UTF8Encoding $false))
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  foreach ($program in @(@('rt_pt', @()), @('rt_pt_control', @('/DCONTROL_PT_PARAMS_NONRR')), @('rt_pt_odd', @('/DPICTURE_ODD')), @('rt_pt_large', @('/DPICTURE_LARGE')))) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS @($program[1]) `
      -Wno-invalid-offsetof "-imsvc$Rtxdi\Include" /I $Out "$PSScriptRoot\tests.cpp" "$Rtxdi\Source\ReSTIRPT.cpp" "$Rtxdi\Source\RtxdiUtils.cpp" `
      "/Fe:$($program[0]).exe" /link d3d12.lib dxgi.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "ReSTIR PT module test compile failed ($($program[0]))" }
  }
}
$exeOf = { param($part) Join-Path $Out $(switch ($part) { 'odd' { 'rt_pt_odd.exe' } 'shine_large' { 'rt_pt_large.exe' } default { "rt_pt_$part.exe" } }) }
# A part's program under a name of its own (the same file): the driver keeps what it made by the program's file name, and two of one name side by side lose it (tw_pipelines_ahead.hpp).
foreach ($part in $Parts | Where-Object { $_ -notin 'odd', 'shine_large' }) {
  $exe = & $exeOf $part
  if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
  $null = New-Item -ItemType HardLink -Path $exe -Target (Join-Path $Out 'rt_pt.exe')
}
$argumentsOf = { param($part) @($repairRoot, $Bin, "$Rtxdi\Include", $part) + @($Other | Where-Object { $_ -and $part -in 'level', 'sheets', 'sheets_hybrid', 'sky_same', 'sky_slots', 'water_waves' }) }
if ($BuildOnly) {
  . (Join-Path $PSScriptRoot '..\tw_translate_ahead.ps1')
  Invoke-TranslateAhead -Folder $Out -Runs @($Parts | ForEach-Object { @{ Exe = & $exeOf $_; Arguments = & $argumentsOf $_; Note = $_ } })
  return
}
foreach ($program in 'rt_pt', 'rt_pt_control') {
  "=== $program, settings"
  & (Join-Path $Out "$program.exe") $repairRoot $Bin "$Rtxdi\Include" settings | Tee-Object -FilePath (Join-Path $Out "$program.txt")
  if ($LASTEXITCODE -ne 0) { throw "ReSTIR PT module test failed ($program)" }
}
'=== rt_pt on the graphics card'
. (Join-Path $PSScriptRoot '..\tw_side_by_side.ps1')
$runs = @($Parts | ForEach-Object { @{ Exe = & $exeOf $_; Arguments = & $argumentsOf $_; Note = "tw_rt_pt $_ (GPU), limit $Hard s" } })
$index = 0
Invoke-SideBySide -Runs $runs -AtOnce $AtOnce -VramGb 2 -RamGb 2 -Minutes ($Hard / 60) -Script $PSCommandPath | ForEach-Object {
  $part = $Parts[$index++]
  $_.Lines | Tee-Object -FilePath (Join-Path $Out "rt_pt_$part.txt")
  "($part`: $([int]$_.Seconds) s)"
  if ($_.Code -ne 0) { throw "ReSTIR PT module test failed ($part)" }
}
$open = @(Select-String -LiteralPath ($Parts | ForEach-Object { Join-Path $Out "rt_pt_$_.txt" }) -Pattern '^FAIL \(open').Count
"RT PT: every counted gate PASS$(if ($open) { "; $open open FAIL above, not counted: each line says why" })"
