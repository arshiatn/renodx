# Warhammer III's frame below 100% with the upscaler before the tone mapper (tests.cpp, its bars): the whole add-on's own hooks around
# the shaders the player runs, on the graphics card at 4K. Build the add-on first (build\twwarhammer3.include). -GameShaders: the
# folder with the game's shaders (0x<HASH>.<target>.cso, from a dump of your own copy). -Old: a folder with the two changed shaders
# of the build before (0x<HASH>.cso), for the part `old`. -Out: where the program and its pictures go. -Source: another tree before
# this one (planted faults; -Planted: `<number>:<parts>[:<bars>]` each, the program must fail with it, at each of these bars; another build
# of a shader for it: <PlantedShaders>\<number>\0x<HASH>.cso). -Donut: NVIDIA Donut's folder, for the part `donut`. -Runs: these parts alone.
# -Base: built around the tree before DLSS Before Depth of Field (-Source; its three shaders: -BaseShaders), only prints the part `s0`.
# RENODX_TW_TEST_STEP: `build` or `run`.
param([Parameter(Mandatory)][string]$GameShaders, [string]$Old = '', [string]$Out = '', [string]$Source = '', [string[]]$Planted = @(), [string]$PlantedShaders = '', [string]$Donut = '',
      [string[]]$Runs = @(), [switch]$Base, [string]$BaseShaders = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $Out) { $Out = Join-Path $root 'build\tw_wh3_before_tm_test' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$program = Join-Path $Out 'wh3_before_tm.exe'
Set-Location -LiteralPath $Out
if ($env:RENODX_TW_TEST_STEP -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  $first = @(if ($Source) { '/I', $Source }) + @(if ($Base) { '/DRENODX_TW_TEST_BASE=1' })
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /bigobj /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @first /I $root /I "$root\build\twwarhammer3.include" /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" /I "$root\external\DLSS\include" "$PSScriptRoot\tests.cpp" "/Fo$Out\wh3_before_tm.obj" "/Fe:$program" /link /OPT:REF /OPT:ICF advapi32.lib user32.lib shell32.lib ole32.lib gdi32.lib version.lib d3d11.lib dxgi.lib dxguid.lib d3dcompiler.lib "$root\external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw 'the test does not compile' }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { return }
$record = Enter-CardTicket 'tw_wh3_before_tm' 6 5 -NoLock:$NoLock
$bad = @()
$list = if ($Base) { @('0:s0') } elseif ($Planted.Count -ne 0) { $Planted } elseif ($Runs.Count -ne 0) { @($Runs | ForEach-Object { "0:$_" }) } else {
  @('0:0 1 2 3', '0:4 5 6 7', '0:window stop inputs rows', '0:s0 place handed end', '0:blur flags', '0:edge') + @(if ($Donut) { '0:donut' }) + @(if ($Old) { '0:old' })
}
$env:RENODX_TW_TEST_DONUT = $Donut
try {
  foreach ($one in $list) {
    $number, $parts, $bars = $one -split ':'
    $shaders = if ($Base) { $BaseShaders } elseif ($PlantedShaders) { Join-Path $PlantedShaders $number } else { '' }
    if ($shaders -and (Test-Path -LiteralPath $shaders)) { $env:RENODX_TW_TEST_SHADERS = $shaders } else { Remove-Item Env:\RENODX_TW_TEST_SHADERS -ErrorAction SilentlyContinue }
    "RUN $one"
    $env:RENODX_TW_TEST_PLANTED = $number
    $arguments = @($GameShaders, $Out) + @($parts -split ' ' | Where-Object { $_ })
    if ($parts -eq 'old') { $arguments += $Old }
    Invoke-OnCard -Exe $program -Arguments $arguments -Minutes 3 -VramGb 6 -RamGb 5 -NoLock | Tee-Object -Variable lines
    if (($LASTEXITCODE -eq 0) -ne ($number -eq '0')) { $bad += $(if ($number -eq '0') { "the frame ($parts)" } else { "planted fault $number (not seen)" }) }
    foreach ($bar in @("$bars" -split ' ' | Where-Object { $_ })) {
      if (-not (@($lines) -match "^FAIL $bar line ")) { $bad += "planted fault $number (not seen by $bar)" }
    }
  }
} finally {
  Remove-Item Env:\RENODX_TW_TEST_PLANTED, Env:\RENODX_TW_TEST_SHADERS, Env:\RENODX_TW_TEST_DONUT -ErrorAction SilentlyContinue
  if ($record) { Exit-GpuLock -Record $record }
}
if ($bad.Count -ne 0) { throw "fails: $($bad -join ', ')" }
'PASS'
