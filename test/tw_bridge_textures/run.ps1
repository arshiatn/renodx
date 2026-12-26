# Every texture that the add-on shares with the helper, made with everything on at once (tests.cpp). amd64.
# -OutDir: where the programs go. -Sources: another checkout whose add-on is looked at in place of this one's; it runs without the planted faults.
# -Step build (inside build_lock): the row and the planted faults (plants.py) in a copy of the headers. -Step run: the row on the graphics card
# at 4K, then each planted fault at a small size (under 2 minutes, one shared ticket): it must fail by its own lines.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Sources = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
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
  # The program and, under the helper's name, its helper; what the compiler or lists.py says stands in build.txt.
  function Build-Row([string]$Tree, [string]$Name) {
    $folder = Join-Path $OutDir $Name
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    Set-Location -LiteralPath $folder
    Remove-Item -Path 'bridge_textures.exe', 'renodx-tw-dlaa64.exe', 'bridge_lists.h' -ErrorAction SilentlyContinue
    $ErrorActionPreference = 'Continue'
    & python @python "$PSScriptRoot\lists.py" $Tree 'bridge_lists.h' 2>&1 | ForEach-Object { "$_" } | Set-Content -LiteralPath 'build.txt' -Encoding utf8
    if ($LASTEXITCODE -ne 0) { return $false }
    # /DNDEBUG as in the players' builds: an assert of the bridge's would end the program before the row can say what is missing.
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O1 /MT /bigobj /DNDEBUG /DNOMINMAX /DWIN32=1 '-Wno-deprecated-declarations' /I $Tree /I $folder `
      /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:bridge_textures.exe /link /OPT:REF /OPT:ICF `
      "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib shell32.lib ole32.lib version.lib 2>&1 |
      ForEach-Object { "$_" } | Add-Content -LiteralPath 'build.txt' -Encoding utf8
    if ($LASTEXITCODE -ne 0) { return $false }
    Copy-Item -LiteralPath 'bridge_textures.exe' -Destination 'renodx-tw-dlaa64.exe' -Force
    return $true
  }
  if (-not (Build-Row $looked 'row')) { Get-Content -LiteralPath (Join-Path $OutDir 'row\build.txt'); throw 'Bridge textures: the row does not compile' }
  if ($plants.Count -ne 0) {
    $copy = Join-Path $OutDir 'planted_src'
    foreach ($folder in 'src\games\twattila', 'src\utils', 'src\mods') {
      & robocopy (Join-Path $root $folder) (Join-Path $copy $folder) *.hpp *.h /S /NFL /NDL /NJH /NJS /NP | Out-Null
      if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
    }
    foreach ($plant in $plants + $stops) {
      & python @python "$PSScriptRoot\plants.py" write $plant $root $copy
      if ($LASTEXITCODE -ne 0) { throw "Bridge textures: the planted fault $plant is not written" }
      $built = Build-Row $copy $plant
      if ($plant -in $stops) {
        if ($built) { throw "Bridge textures: the planted fault $plant compiles" }
        & python @python "$PSScriptRoot\plants.py" judge $plant (Join-Path $OutDir "$plant\build.txt")
        if ($LASTEXITCODE -ne 0) { throw "Bridge textures: the planted fault $plant" }
      } elseif (-not $built) {
        Get-Content -LiteralPath (Join-Path $OutDir "$plant\build.txt")
        throw "Bridge textures: the planted fault $plant does not compile"
      }
    }
    Remove-Item -LiteralPath $copy -Recurse -Force
  }
}
if ($Step -eq 'build') { exit 0 }  # the last one had to fail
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
