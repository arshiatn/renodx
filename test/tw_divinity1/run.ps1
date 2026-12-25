# Divinity: Original Sin EE's HDR part without the game (README of the add-on; tone_mapper.py, vfx.py, card.py, tests.cpp).
# The game's data stay out of the repo: -Census its compiled shaders (0x<hash>.ps_5_0.cso), -Grades every level's grade
# (atmospheres_lsf.tsv, read from the game's packs), -Textures a list of its fire textures ("<start level> <dds file>" lines;
# '' = not checked). -Fxc: the compiler. -OutDir: the build and work folder. -Build: only the C++ part's compile. -NoBuild: an
# earlier compile's exe. The card's part holds a shared ticket of tools/tw's GPU lock around its draws alone.
param([string]$Census = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\divinity1\census\cso'),
      [Parameter(Mandatory = $true)][string]$Grades, [string]$Textures = '', [string]$Fxc = '', [string]$OutDir = '',
      [switch]$Build, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OutDir) { $OutDir = Join-Path $repoRoot 'build\tw_divinity1_test' }
if (-not $Fxc) { $Fxc = Join-Path $repoRoot 'bin\fxc.exe' }
New-Item -ItemType Directory -Force -Path $OutDir, "$OutDir\patched" | Out-Null
$exe = Join-Path $OutDir 'tests.exe'
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  $includes = @('/I', $repoRoot, '/I', "$repoRoot\external\reshade", '/I', "$repoRoot\external\frozen\include", '/I', "$repoRoot\external\Detours\include",
    '/I', "$repoRoot\external\gtl\include")
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNDEBUG /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @includes "$PSScriptRoot\tests.cpp" "/Fe:$exe" "/Fo:$OutDir\tests.obj" /link /OPT:REF /OPT:ICF user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Divinity 1 HDR test compile failed' }
}
if ($Build) { return }

$failed = @()
function Invoke-Part([string]$name, [scriptblock]$part) {
  "== $name"
  & $part
  if ($LASTEXITCODE -ne 0) { $script:failed += $name }
}
$listing = Join-Path $OutDir 'game_30A1D40D.asm'
& $Fxc /nologo /dumpbin /Lx (Join-Path $Census '0x30A1D40D.ps_5_0.cso') /Fc $listing | Out-Null
Invoke-Part 'tone mapper' { & python -I "$PSScriptRoot\tone_mapper.py" $Fxc $listing $Grades "$OutDir\tone_mapper" }
Invoke-Part 'effects: patch' { & $exe patch $Census "$OutDir\patched" }
Invoke-Part 'effects: gain and clamps' { & python -I "$PSScriptRoot\vfx.py" $Fxc $Census "$OutDir\patched" "$OutDir\vfx" }
if ($Textures) { Invoke-Part 'fire textures' { & $exe textures $Textures } }
Invoke-Part 'card: cases' { & python -I "$PSScriptRoot\card.py" write $Fxc $Grades "$OutDir\card" }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_divinity1 tone mapper draws (seconds)' -Kind shared -SettleS 0
}
try {
  Invoke-Part 'card: draws' { & $exe card "$OutDir\card\tonemap.cso" "$OutDir\card\cases.bin" "$OutDir\card\results.bin" }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
Invoke-Part 'card' { & python -I "$PSScriptRoot\card.py" compare $Fxc $Grades "$OutDir\card" }
if ($failed) { throw "Divinity 1 HDR tests failed: $($failed -join ', ')" }
'Divinity 1 HDR tests: PASS'
