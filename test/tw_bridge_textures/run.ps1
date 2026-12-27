# Every texture that the add-on shares with the helper, made with everything on at once (tests.cpp). amd64.
# -OutDir: where the programs go. -Sources: another checkout whose add-on is looked at in place of this one's; it runs without the planted faults.
# -Step build (inside build_lock): the row and the planted faults (plants.py), each with changed copies of the bridge's two files. -Step run: the row on the graphics card
# at 4K, then each planted fault at a small size (under 2 minutes, one shared ticket): it must fail by its own lines.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Sources = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
# build_cache: side by side
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$looked = $(if ($Sources -eq '') { $root } else { (Resolve-Path -LiteralPath $Sources).Path })
$OutDir = [IO.Path]::GetFullPath($OutDir)
$python = @('-I', '-B', '-X', 'utf8')
$plants = @($(if ($Sources -eq '') { & python @python "$PSScriptRoot\plants.py" names }))
$stops = @($(if ($Sources -eq '') { & python @python "$PSScriptRoot\plants.py" stops }))
if ($Sources -eq '' -and ($plants.Count -eq 0 -or $stops.Count -eq 0)) { throw 'Bridge textures: no planted faults' }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  # /DNDEBUG as in the players' builds: an assert of the bridge's would end the program before the row can say what is missing.
  $words = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O1', '/MT', '/bigobj', '/DNDEBUG', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations') +
    @($looked, "$root\external\reshade", "$root\external\frozen\include", "$root\external\Detours\include", "$root\external\gtl\include" | ForEach-Object { '/I', $_ })
  # What dlaa_bridge.hpp includes, without the bridge's own two files, compiled once.
  New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
  $once = @(if ($plants.Count -ne 0) { New-PrecompiledPart '#include <windows.h>', '#include <d3d11_4.h>', '#include <d3d12.h>', '#include "src/utils/vtable.hpp"', '#include "src/games/twattila/frame_trace.hpp"' "$OutDir\part" $words })
  # The program in the folder `$Name`. `$Planted`: the bridge's two files below that folder take the place of `$Tree`'s. `$Stops`: one that must not
  # compile is only looked at (/Zs), at once: such a call does not wait for the others. What lists.py and that look say stands in build.txt.
  function Build-Row([string]$Tree, [string]$Name, [switch]$Planted, [switch]$Stops) {
    $folder = Join-Path $OutDir $Name
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    Set-Location -LiteralPath $folder
    Remove-Item -Path 'bridge_textures.exe', 'renodx-tw-dlaa64.exe', 'bridge_lists.h' -ErrorAction SilentlyContinue
    $ErrorActionPreference = 'Continue'
    & python @python "$PSScriptRoot\lists.py" $(if ($Planted) { $folder } else { $Tree }) 'bridge_lists.h' 2>&1 | ForEach-Object { "$_" } | Set-Content -LiteralPath 'build.txt' -Encoding utf8
    if ($LASTEXITCODE -ne 0) { return $false }
    $overlay = @(if ($Planted) { foreach ($file in 'dlaa_bridge.hpp', 'dlaa_bridge.h') { Get-OverlayWords "$Tree\src\games\twattila\$file" "$folder\src\games\twattila\$file" } })
    if ($Stops) {
      & 'C:\Program Files\LLVM\bin\clang-cl.exe' @words @once @overlay /I $folder /Zs "$PSScriptRoot\tests.cpp" 2>&1 | ForEach-Object { "$_" } | Add-Content -LiteralPath 'build.txt' -Encoding utf8
      return ($LASTEXITCODE -eq 0)
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @words @once @overlay /I $folder "$PSScriptRoot\tests.cpp" /Fe:bridge_textures.exe /link /OPT:REF /OPT:ICF `
      "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib shell32.lib ole32.lib version.lib 2>&1 |
      ForEach-Object { "$_" } | Out-Host
    return ($LASTEXITCODE -eq 0)
  }
  if (-not (Build-Row $looked 'row')) { Get-Content -LiteralPath (Join-Path $OutDir 'row\build.txt'); throw 'Bridge textures: the row does not compile' }
  if ($plants.Count -ne 0) {
    foreach ($plant in $plants + $stops) {
      New-Item -ItemType Directory -Force -Path (Join-Path $OutDir "$plant\src\games\twattila") | Out-Null
      & python @python "$PSScriptRoot\plants.py" write $plant $root (Join-Path $OutDir $plant)
      if ($LASTEXITCODE -ne 0) { throw "Bridge textures: the planted fault $plant is not written" }
      $built = Build-Row $root $plant -Planted -Stops:($plant -in $stops)
      if ($plant -in $stops) {
        if ($built) { throw "Bridge textures: the planted fault $plant compiles" }
        & python @python "$PSScriptRoot\plants.py" judge $plant (Join-Path $OutDir "$plant\build.txt")
        if ($LASTEXITCODE -ne 0) { throw "Bridge textures: the planted fault $plant" }
      } elseif (-not $built) {
        Get-Content -LiteralPath (Join-Path $OutDir "$plant\build.txt")
        throw "Bridge textures: the planted fault $plant does not compile"
      }
    }
  }
}
if ($Step -eq 'build') { exit 0 }  # the last one had to fail
foreach ($name in @('row') + $plants) { Copy-Item -LiteralPath (Join-Path $OutDir "$name\bridge_textures.exe") -Destination (Join-Path $OutDir "$name\renodx-tw-dlaa64.exe") -Force }  # each program's helper
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$failed = @()
$ticket = Enter-CardTicket 'bridge_textures' 4 1
try {
  Invoke-OnCard -Exe (Join-Path $OutDir 'row\bridge_textures.exe') -Minutes 2 -NoLock
  if ($LASTEXITCODE -ne 0) { $failed += 'the row' }
  foreach ($plant in $plants) {
    Invoke-OnCard -Exe (Join-Path $OutDir "$plant\bridge_textures.exe") -Arguments small -Minutes 1 -NoLock | Out-Null
    & python @python "$PSScriptRoot\plants.py" judge $plant (Join-Path $OutDir "$plant\bridge_textures.last_run.txt")
    if ($LASTEXITCODE -ne 0) { $failed += $plant }
  }
} finally {
  if ($ticket) { Exit-GpuLock -Record $ticket }
}
if ($failed.Count -ne 0) { "Bridge textures: failed: $($failed -join ', ')"; exit 1 }
'Bridge textures: PASS'
exit 0
