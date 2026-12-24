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
foreach ($game in 1, 2) {
  $name = @('divinityoriginalsinenhanced', 'divinity2originalsindefinitive')[$game - 1]
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /Od /MT /bigobj /DNOMINMAX /DWIN32 /D_WINDOWS "/DDIVINITY=$game" "/D$($name)_EXPORTS" -Wno-everything /I $repoRoot /I "$repoRoot\build\$name.include" /I "$repoRoot\src\games" /imsvc "$external\Detours\include" /imsvc "$external\json\include" /imsvc "$external\frozen\include" /imsvc "$external\gtl\include" /imsvc "$external\reshade" /imsvc "$external\minhook\include" "$PSScriptRoot\tests.cpp" "/Fe:pages$game.exe" "/Fo:pages$game.obj" /link /SUBSYSTEM:CONSOLE d3d11.lib dxgi.lib d3dcompiler.lib user32.lib advapi32.lib ole32.lib shell32.lib version.lib dxguid.lib psapi.lib gdi32.lib "$external\Detours\lib.X64\detours.lib" "$repoRoot\build\external\minhook\Release\minhook.x64.lib"
  if ($LASTEXITCODE -ne 0) { throw "the pages' test compile failed: $name" }
  & ".\pages$game.exe"
  if ($LASTEXITCODE -ne 0) { $failed += $name }
}
if ($failed) { throw "the pages' test failed: $($failed -join ', ')" }
'Divinity pages test: PASS'
