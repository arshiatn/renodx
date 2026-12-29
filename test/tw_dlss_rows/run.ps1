# The DLSS rows (tests.cpp), CPU only. Needs a twattila build's include folder (rt_scene.hpp's embedded shaders): -Include,
# by default build\twattila.include. The exe in tools\tw\testbin\tw_dlss_rows\<worktree>, or -OutDir. -Root: another tree's src (a
# planted fault's: it must fail). The control: graphics_page.hpp asking for the chosen shadows, not for the rays that run, beside its
# folder's own headers as in tw_saved_rows; it must fail in its one line. Shine Detail's row is addon.cpp's text; two more controls: the row on
# by default, and without its empty condition (a setting's own default shows it always), each caught at D19.
param([string]$Include = '', [string]$Root = '', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Root -eq '') { $Root = $repairRoot }
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_dlss_rows'
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path $testBuild (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$page = [IO.File]::ReadAllText((Join-Path $Root 'src\games\twattila\graphics_page.hpp'))
$running = 'return !rt_scene::SettingsOf(*b.rt, *b.aa, 1.f).sun_shadows || b.rays_multiply_maps'
if (-not $page.Contains($running)) { throw "the shadow maps' condition is not in graphics_page.hpp" }
$fault = Join-Path $testBuild 'fault_maps'
New-Item -ItemType Directory -Force -Path (Join-Path $fault 'src\games\twattila') | Out-Null
Copy-Item -Path (Join-Path $Root 'src\games\twattila\*.hpp') -Destination (Join-Path $fault 'src\games\twattila') -Force
[IO.File]::WriteAllText((Join-Path $fault 'src\games\twattila\graphics_page.hpp'), $page.Replace($running, 'return ShadowMethodOf(b) != SHADOW_RAYS || b.rays_multiply_maps'))
$addon = [IO.File]::ReadAllText((Join-Path $Root 'src\games\twattila\addon.cpp')).Replace("`r`n", "`n")
$row = [regex]::Matches($addon, '(?s)rr_inputs\.push_back\((new renodx::utils::settings::Setting\{\s*\.key = "RayReconstructionShineDetail".*?\n    \})\);')
if ($row.Count -ne 1) { throw "Shine Detail's row is not once in addon.cpp" }
$row = "static renodx::utils::settings::Setting* ShineDetailRow() { return $($row[0].Groups[1].Value); }`n"
$faults = @{ dlss_rows_shine_on = @('.default_value = 0.f,', '.default_value = 1.f,'); dlss_rows_shine_always = @('        .is_visible = nullptr,', '') }
[IO.File]::WriteAllText((Join-Path $testBuild 'shine_detail_row.inc'), $row)
foreach ($name in $faults.Keys) {
  if (-not $row.Contains($faults[$name][0])) { throw "$name`: its place is not in the row" }
  New-Item -ItemType Directory -Force -Path (Join-Path $testBuild $name) | Out-Null
  [IO.File]::WriteAllText((Join-Path $testBuild "$name\shine_detail_row.inc"), $row.Replace($faults[$name][0], $faults[$name][1]))
}
$builds = @(@{ Exe = 'dlss_rows'; Define = @('/I', $testBuild) }, @{ Exe = 'dlss_rows_chosen_maps'; Define = @('/I', $testBuild, '/I', $fault, '/I', (Join-Path $Root 'src\games\twattila')) })
$builds += @($faults.Keys | ForEach-Object { @{ Exe = $_; Define = @('/I', (Join-Path $testBuild $_)) } })
foreach ($build in $builds) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 @($build.Define) -Wno-deprecated-declarations /I $Root /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$($build.Exe).exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'DLSS rows test compile failed' }
}
& (Join-Path $testBuild 'dlss_rows.exe')
if ($LASTEXITCODE -ne 0) { throw 'DLSS rows test failed' }
$red = @(& (Join-Path $testBuild 'dlss_rows_chosen_maps.exe') | Select-String '^FAIL')
if ($red.Count -ne 1 -or "$($red[0])" -notmatch 'Shadow Map Size hidden') { throw "the control with the chosen shadows: $($red.Count) lines, not its own alone" }
'the control with the chosen shadows: caught at its line'
foreach ($name in $faults.Keys) {
  $red = @(& (Join-Path $testBuild "$name.exe") | Select-String '^FAIL')
  if ($red.Count -ne 1 -or "$($red[0])" -notmatch 'D19 Shine Detail') { throw "the control $name`: $($red.Count) lines, not its own alone" }
  "the control $name`: caught at its line"
}
exit 0  # the control ended its program with an error, as it must
