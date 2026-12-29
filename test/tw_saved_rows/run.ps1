# Saved rows moved once to a list's new places (tests.cpp: settings_pages.hpp MoveSavedRayReconstruction), and Rarer Objects in the Rays on once
# (rarer_rows.cpp; its control without the clear must fail), and the rows Attila's released versions saved (released_rows.cpp, for the 64-bit
# Attila and for the other games; its control: rt_scene.hpp without Smoke Shadow Quality's second clear, and settings_pages.hpp that keeps
# Own ReSTIR and clears the rest, must fail in both rows, and in Balanced ReSTIR Light's without the clear of its Off; released_rows_back: the rows that left the 64-bit Attila are there again;
# released_rows_start: Light Through Banners and Softer Water Reflections start at their old values; each must fail in exactly those rows, and in
# Ray-Traced AO Rate's: the first without the line that turns its place into the rays' number, the second with that number as its default's place; the first
# also in Balanced ReSTIR Light's: its list without the empty first name). addon_rows.py: the add-ons' own text. CPU only.
# -Include: the embedded shaders of a twattila build (build\twattila.include).
# The compile goes through tools\tw's build queue (lab\build_lock.py). The exe in tools\tw\testbin\tw_saved_rows\<worktree>.
param([string]$Include = '', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
$external = Join-Path $repairRoot 'external'
$testBuild = $(if ($OutDir) { $OutDir } else { Join-Path (Join-Path $tools 'testbin\tw_saved_rows') (Split-Path -Leaf $repairRoot) })
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed'))) { throw "no embedded shaders in $Include (build twattila first, or -Include)" }
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
# The control's headers: this folder's own beside a rt_scene.hpp and a settings_pages.hpp with the faults, which graphics_page.hpp includes by ./ as well (a second one
# from the product's folder would not compile); what they include from elsewhere is found from the product's folder (/I).
$scene = (Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\rt_scene.hpp')) -replace "`r`n", "`n"
$clear = [regex]::Match($scene, '(?s)    graphics_page::ClearSavedRows\(2, \{"RayTracedSmokeQuality"\}.*?\n    \}\);\n').Value
if ($clear -eq '') { throw "Smoke Shadow Quality's second clear is not in rt_scene.hpp" }
$offClear = [regex]::Match($scene, '(?s)  graphics_page::ClearGoneStep\("RayTracedReuseBalanced", 0\.f\);.*?"RayTracedReflectionReuse", 2\.f\);[^\n]*\n').Value
$steps = '.labels = {"", "Basic", "Ray Traced"},'
if ($offClear -eq '' -or -not $scene.Contains($steps)) { throw "Balanced ReSTIR Light's clear or its steps are not in rt_scene.hpp" }
$pages = (Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\settings_pages.hpp')) -replace "`r`n", "`n"
$kept = '"RayTracedReflectionReuse", saved) && saved != 2.f;'
if (-not $pages.Contains($kept)) { throw "Reflection Reuse's clear is not in settings_pages.hpp" }
$fault = Join-Path $testBuild 'fault_clear'
New-Item -ItemType Directory -Force -Path (Join-Path $fault 'src\games\twattila') | Out-Null
Copy-Item -Path (Join-Path $repairRoot 'src\games\twattila\*.hpp') -Destination (Join-Path $fault 'src\games\twattila') -Force
Set-Content -LiteralPath (Join-Path $fault 'src\games\twattila\rt_scene.hpp') -Value $scene.Replace($clear, '').Replace($offClear, '') -Encoding utf8
Set-Content -LiteralPath (Join-Path $fault 'src\games\twattila\settings_pages.hpp') -Value $pages.Replace($kept, $kept.Replace('!=', '==')) -Encoding utf8
$sliders = Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\feature_settings.hpp')
$gone = '#if !defined(RENODX_TW_TRACED_GI_FORM)'
$start = '  float banner_light = 0.f;'
$waterStart = '  float water_soft = 0.f;'
if (-not $sliders.Contains($gone) -or -not $sliders.Contains($start)) { throw 'the gone rows of feature_settings.hpp are not found' }
if (-not $scene.Contains($waterStart)) { throw 'the start value of Softer Water Reflections is not in rt_scene.hpp' }
# The rows of rt_scene.hpp and graphics_page.hpp by their keys: those files leave more than rows out of the 64-bit Attila.
$graphics = (Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\graphics_page.hpp')) -replace "`r`n", "`n"
$goneRays = 'RayTracedWaterSoft', 'RayTracedPathShortRange', 'RayTracedGrassShadowRange', 'RayTracedSpecularOcclusion'
$goneRows = 4 + @($goneRays).Count
$lighting = (Get-Content -Raw -LiteralPath (Join-Path $repairRoot 'src\games\twattila\lighting_settings.hpp')) -replace "`r`n", "`n"
$exactGone = "#if defined(RENODX_TW_TRACED_GI_FORM)`n  constexpr bool AO_EXACT_DEPTH = false;"
if (-not $lighting.Contains($exactGone)) { throw 'the gone row of lighting_settings.hpp is not found' }
$place = "          .parse = [](float place) { return (place != 0.f) ? 2.f : 0.f; },`n"
$rate = "          .default_value = 1.f,`n          .label = `"Ray-Traced AO Rate`","
if (-not $scene.Contains($place) -or -not $scene.Contains($rate)) { throw 'the two places of Ray-Traced AO Rate are not found' }
$sceneBack = $scene.Replace($place, '').Replace($steps, $steps.Replace('"", ', ''))
$graphicsBack = $graphics
foreach ($key in $goneRays) {
  $made = '(?m)^#if !defined\(RENODX_TW_TRACED_GI_FORM\)[^\n]*(?=\n[^\n]*new [^\n]*\{\n\s*\.key = "' + $key + '")'
  $taken = '(?m)^#if !defined\(RENODX_TW_TRACED_GI_FORM\)[^\n]*(?=\n\s*page\.Take\(\{\.match = "' + $key + '")'
  if ([regex]::Matches($sceneBack, $made).Count + [regex]::Matches($graphicsBack, $made).Count -ne 1) { throw "the gone row $key is not found once" }
  $sceneBack = [regex]::Replace($sceneBack, $made, '#if 1')
  $graphicsBack = [regex]::Replace([regex]::Replace($graphicsBack, $made, '#if 1'), $taken, '#if 1')
}
foreach ($plant in @(@{ Name = 'fault_back'; Text = $sliders.Replace($gone, '#if 1'); Scene = $sceneBack; Graphics = $graphicsBack; Lighting = $lighting.Replace($exactGone, $exactGone.Replace('#if defined(RENODX_TW_TRACED_GI_FORM)', '#if 0')) },
    @{ Name = 'fault_start'; Text = $sliders.Replace($start, '  float banner_light = 0.35f;'); Scene = $scene.Replace($waterStart, '  float water_soft = 1.f;').Replace($rate, $rate.Replace('1.f', 'AMBIENT_RATE_DEFAULT')); Graphics = $graphics; Lighting = $lighting })) {
  $folder = Join-Path $testBuild "$($plant.Name)\src\games\twattila"
  New-Item -ItemType Directory -Force -Path $folder | Out-Null
  Copy-Item -Path (Join-Path $repairRoot 'src\games\twattila\*.hpp') -Destination $folder -Force
  Set-Content -LiteralPath (Join-Path $folder 'feature_settings.hpp') -Value $plant.Text -Encoding utf8
  Set-Content -LiteralPath (Join-Path $folder 'rt_scene.hpp') -Value $plant.Scene -Encoding utf8
  Set-Content -LiteralPath (Join-Path $folder 'graphics_page.hpp') -Value $plant.Graphics -Encoding utf8
  Set-Content -LiteralPath (Join-Path $folder 'lighting_settings.hpp') -Value $plant.Lighting -Encoding utf8
}
foreach ($build in @(@{ Exe = 'saved_rows'; Source = 'tests.cpp'; Define = @() }, @{ Exe = 'rarer_rows'; Source = 'rarer_rows.cpp'; Define = @() },
    @{ Exe = 'rarer_rows_no_clear'; Source = 'rarer_rows.cpp'; Define = @('/DFAULT_NO_CLEAR') },
    @{ Exe = 'rarer_rows_late_default'; Source = 'rarer_rows.cpp'; Define = @('/DFAULT_LATE_DEFAULT') },
    @{ Exe = 'released_rows'; Source = 'released_rows.cpp'; Define = @('/DTRACED_GI_FORM') }, @{ Exe = 'released_rows_others'; Source = 'released_rows.cpp'; Define = @() },
    @{ Exe = 'released_rows_back'; Source = 'released_rows.cpp'; Define = @('/DTRACED_GI_FORM', '/I', (Join-Path $testBuild 'fault_back'), '/I', "$repairRoot\src\games\twattila") },
    @{ Exe = 'released_rows_start'; Source = 'released_rows.cpp'; Define = @('/DTRACED_GI_FORM', '/I', (Join-Path $testBuild 'fault_start'), '/I', "$repairRoot\src\games\twattila") },
    @{ Exe = 'released_rows_no_clear'; Source = 'released_rows.cpp'; Define = @('/DTRACED_GI_FORM', '/I', $fault, '/I', "$repairRoot\src\games\twattila") })) {
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc `
    /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 @($build.Define) -Wno-deprecated-declarations /I $repairRoot /I $Include /I "$external\reshade" `
    /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\$($build.Source)" "/Fe:$($build.Exe).exe" `
    /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "$($build.Source) did not build" }
}
foreach ($exe in 'saved_rows', 'rarer_rows', 'released_rows', 'released_rows_others') {
  & (Join-Path $testBuild "$exe.exe")
  if ($LASTEXITCODE -ne 0) { throw "$exe failed" }
}
& (Join-Path $testBuild 'rarer_rows_no_clear.exe') | Select-Object -Last 1
if ($LASTEXITCODE -eq 0) { throw 'the control rarer_rows_no_clear passed' }
$released = @(& (Join-Path $testBuild 'released_rows_no_clear.exe'))
$released | Select-Object -Last 1
foreach ($row in 'RayTracedSmokeQuality', 'RayTracedReflectionReuse', 'RayTracedReuseBalanced') {
  if (@($released | Select-String "^FAIL: $row ").Count -eq 0) { throw "the control released_rows_no_clear: $row passed" }
}
if (@($released | Select-String '^FAIL: RayTracedReflectionReuse .*, saved by an older build').Count -eq 0) { throw 'the control released_rows_no_clear: a gone step of Reflection Reuse saved again passed' }
foreach ($control in @(@{ Exe = 'released_rows_back'; Rows = $goneRows; Rate = 6; Balanced = 11 }, @{ Exe = 'released_rows_start'; Rows = 2; Rate = 3; Balanced = 0 })) {
  $red = @(& (Join-Path $testBuild "$($control.Exe).exe") | Select-String '^FAIL')
  $own = @($red | Select-String ' is gone: ').Count
  $rates = @($red | Select-String '^FAIL: RayTracedAOQuarter ').Count
  $balanced = @($red | Select-String '^FAIL: RayTracedReuseBalanced ').Count
  if ($red.Count -ne $control.Rows + $control.Rate + $control.Balanced -or $own -ne $control.Rows -or $rates -ne $control.Rate -or $balanced -ne $control.Balanced) {
    throw "the control $($control.Exe): $($red.Count) red lines, $own of gone rows, not $($control.Rows), $rates of the AO's rate, not $($control.Rate), $balanced of Balanced ReSTIR Light, not $($control.Balanced)"
  }
  "the control $($control.Exe): $own gone rows, $rates lines of the AO's rate and $balanced of Balanced ReSTIR Light caught"
}
& python -I -B (Join-Path $PSScriptRoot 'addon_rows.py')
if ($LASTEXITCODE -ne 0) { throw 'addon_rows.py failed' }
$late = @(& (Join-Path $testBuild 'rarer_rows_late_default.exe') | Select-String '^FAIL: 64-bit, (Reset|No RT/PT \(Recommended\)|RT/PT) turns it on').Count
if ($late -ne 3) { throw "the control with the late default: $late of 3 buttons caught" }
'SAVED ROWS: every test PASS, the controls caught'
exit 0  # the last planted fault ended its program with an error, as it must
