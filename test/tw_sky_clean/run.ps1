# Sky Debanding (twattila/sky_clean.hpp + its shaders) on the graphics card (tests.cpp). No game, no build needed.
# -Step build: the exe alone (the build queue); -Step run: the exe made before. -Plant: a fault in the header, its test must fail:
# no_restore (the game's compute bindings not put back: B7), no_writes (the game's writes not seen: B9), no_retry (a sky once without room
# is never asked about again: B6).
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [ValidateSet('', 'no_restore', 'no_writes', 'no_retry')][string]$Plant = '', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_sky_clean') (Split-Path -Leaf $repoRoot) }
$OutDir = Join-Path $OutDir $(if ($Plant -eq '') { 'as_is' } else { $Plant })
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $header = [IO.File]::ReadAllText((Join-Path $repoRoot 'src\games\twattila\sky_clean.hpp')).Replace("`r`n", "`n")
  $header = $header.Replace('#include "../../utils/', '#include "src/utils/').Replace('#include "./', '#include "src/games/twattila/')
  $faults = @{
    no_restore = "  const ComputeBindings<1, 1, 3> game_bindings(native);`n"
    no_writes = "    (*picture)->shown = {};`n    (*picture)->making = {};`n"
    no_retry = " && state.frame < picture->next_try"
  }
  if ($Plant -ne '') {
    if (-not $header.Contains($faults[$Plant])) { throw "The place of the planted fault $Plant changed" }
    $header = $header.Replace($faults[$Plant], '')
  }
  [IO.File]::WriteAllText((Join-Path $OutDir 'sky_clean_under_test.hpp'), $header)
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $OutDir /I $repoRoot /I "$repoRoot\external\reshade" /I "$repoRoot\external\frozen\include" /I "$repoRoot\external\gtl\include" /I "$repoRoot\external\Detours\include" "$PSScriptRoot\tests.cpp" /Fe:sky_clean.exe /link /OPT:REF /OPT:ICF "$repoRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Sky Debanding test compile failed' }
}
if ($Step -ne 'build') {
  . (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
  Invoke-OnCard (Join-Path $OutDir 'sky_clean.exe') $repoRoot -Minutes 3 -VramGb 2 -RamGb 2
  if ($LASTEXITCODE -ne 0) { throw 'Sky Debanding test failed' }
}
