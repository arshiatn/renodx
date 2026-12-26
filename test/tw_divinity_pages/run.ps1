# The settings pages of both Divinity games (tests.cpp): Peak's rule, Divinity 1's preset buttons and rows. No game, no graphics
# card. Needs both add-ons built once (build\<game>.include). -OutDir: the build folder.
param([string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OutDir) { $OutDir = Join-Path $repoRoot 'build\tw_divinity_pages_test' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $OutDir
$external = Join-Path $repoRoot 'external'
$failed = @()
# Divinity 1's addon.cpp with the planted fault of part 3; its own headers are found next to the product's (/I).
$ask = '!sdr_by_auto && '
$addon = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\games\divinityoriginalsinenhanced\addon.cpp')
if (-not $addon.Contains($ask)) { throw "part 3's planted fault: its text is not in addon.cpp" }
$fault = Join-Path $OutDir 'fault'
New-Item -ItemType Directory -Force -Path (Join-Path $fault 'src\games\divinityoriginalsinenhanced') | Out-Null
Set-Content -LiteralPath (Join-Path $fault 'src\games\divinityoriginalsinenhanced\addon.cpp') -Value $addon.Replace($ask, '') -Encoding utf8
foreach ($build in @(@{ Game = 1; Exe = 'pages1'; First = @() }, @{ Game = 2; Exe = 'pages2'; First = @() },
    @{ Game = 1; Exe = 'pages1_fault'; First = @('/I', $fault, '/I', "$repoRoot\src\games\divinityoriginalsinenhanced") })) {
  $game = $build.Game
  $name = @('divinityoriginalsinenhanced', 'divinity2originalsindefinitive')[$game - 1]
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /Od /MT /bigobj /DNOMINMAX /DWIN32 /D_WINDOWS "/DDIVINITY=$game" "/D$($name)_EXPORTS" -Wno-everything @($build.First) /I $repoRoot /I "$repoRoot\build\$name.include" /I "$repoRoot\src\games" /imsvc "$external\Detours\include" /imsvc "$external\json\include" /imsvc "$external\frozen\include" /imsvc "$external\gtl\include" /imsvc "$external\reshade" /imsvc "$external\minhook\include" "$PSScriptRoot\tests.cpp" "/Fe:$($build.Exe).exe" "/Fo:$($build.Exe).obj" /link /SUBSYSTEM:CONSOLE d3d11.lib dxgi.lib d3dcompiler.lib user32.lib advapi32.lib ole32.lib shell32.lib version.lib dxguid.lib psapi.lib gdi32.lib "$external\Detours\lib.X64\detours.lib" "$repoRoot\build\external\minhook\Release\minhook.x64.lib"
  if ($LASTEXITCODE -ne 0) { throw "the pages' test compile failed: $name" }
  if ($build.First) {
    & ".\$($build.Exe).exe" auto
    if ($LASTEXITCODE -eq 0) { $failed += "the planted fault of part 3 was not caught" }
    continue
  }
  & ".\$($build.Exe).exe"
  if ($LASTEXITCODE -ne 0) { $failed += $name }
  if ($game -eq 2) { continue }
  foreach ($chosen in 'player', 'auto', 'hdr') {
    & ".\$($build.Exe).exe" $chosen
    if ($LASTEXITCODE -ne 0) { $failed += "$name, v1.05's rows ($chosen)" }
  }
}
if ($failed) { throw "the pages' test failed: $($failed -join ', ')" }
'Divinity pages test: PASS'
