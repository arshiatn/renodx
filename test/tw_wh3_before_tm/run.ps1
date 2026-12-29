# Warhammer III's frame below 100% with the upscaler before the tone mapper (tests.cpp, its bars): the whole add-on's own hooks around
# the shaders the player runs, on the graphics card at 4K. Build the add-on first (build\twwarhammer3.include). -GameShaders: the
# folder with the game's shaders (0x<HASH>.<target>.cso, from a dump of your own copy). -Old: a folder with the two changed shaders
# of the build before (0x<HASH>.cso), for the part `old`. -Out: where the program and its pictures go. -Source: another tree before
# this one (planted faults; -Planted: `<number>:<parts>` each, the program must fail with it). RENODX_TW_TEST_STEP: `build` or `run`.
# -Mutants: all of plant.py's faults in a copy of src, each red at its own bar (the frame as it is runs without it).
param([Parameter(Mandatory)][string]$GameShaders, [string]$Old = '', [string]$Out = '', [string]$Source = '', [string[]]$Planted = @(), [switch]$Mutants, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $Out) { $Out = Join-Path $root 'build\tw_wh3_before_tm_test' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$program = Join-Path $Out 'wh3_before_tm.exe'
Set-Location -LiteralPath $root  # not $Out: the compiler cache's key names the folder, and each -Out would be another program
if ($Mutants) {
  $Source = Join-Path $Out 'planted'
  if ($env:RENODX_TW_TEST_STEP -ne 'run') {
    & python -I -B "$PSScriptRoot\plant.py" $root $Source
    if ($LASTEXITCODE -ne 0) { throw 'plant.py: a fault finds no place in this tree' }
  }
  $Planted = [IO.File]::ReadAllLines("$Source\planted.txt")
}
if ($env:RENODX_TW_TEST_STEP -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  # The add-on's __TIME__ and __DATE__ from a fixed clock, or no build of it could be kept in the shared compiler cache.
  $clock = $env:SOURCE_DATE_EPOCH
  $env:SOURCE_DATE_EPOCH = '1767225600'
  $first = if ($Source) { @('/I', $Source) } else { @() }
  # /STACK: past the optimiser (tests.cpp) dlaa_bridge.hpp's Start keeps a whole Shared (1.1 MB) on the stack, more than Windows' 1 MB.
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /bigobj /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @first /I $root /I "$root\build\twwarhammer3.include" /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" /I "$root\external\DLSS\include" "$PSScriptRoot\tests.cpp" "/Fo$Out\wh3_before_tm.obj" "/Fe:$program" /link /STACK:8388608 /OPT:REF /OPT:ICF advapi32.lib user32.lib shell32.lib ole32.lib gdi32.lib version.lib d3d11.lib dxgi.lib dxguid.lib d3dcompiler.lib "$root\external\Detours\lib.X64\detours.lib"
  $env:SOURCE_DATE_EPOCH = $clock
  if ($LASTEXITCODE -ne 0) { throw 'the test does not compile' }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { return }
$record = Enter-CardTicket 'tw_wh3_before_tm' 6 5 -NoLock:$NoLock
$bad = @()
$runs = if ($Planted.Count -ne 0) { $Planted } else { @('0:0 1 2 3', '0:4 5 6 7', '0:window stop inputs rows', '0:guide', '0:water') + $(if ($Old) { @("0:old") }) }
try {
  foreach ($one in $runs) {
    $number, $parts, $bar = $one -split ':'
    # Some faults are another build of a shader.
    if ($Mutants) { $env:RENODX_TW_TEST_SHADERS = if (Test-Path -LiteralPath "$Source\shaders_$number") { "$Source\shaders_$number" } else { $null } }
    $env:RENODX_TW_TEST_PLANTED = $number
    $arguments = @($GameShaders, $Out) + @($parts -split ' ' | Where-Object { $_ })
    if ($parts -eq 'old') { $arguments += $Old }
    Invoke-OnCard -Exe $program -Arguments $arguments -Minutes 1.5 -VramGb 6 -RamGb 5 -NoLock
    if (($LASTEXITCODE -eq 0) -ne ($number -eq '0')) { $bad += $(if ($number -eq '0') { "the frame ($parts)" } else { "planted fault $number (not seen)" }) }
    elseif ($bar -and -not (Select-String -LiteralPath "$Out\wh3_before_tm.last_run.txt" -Pattern "^FAIL $bar " -CaseSensitive -Quiet)) { $bad += "planted fault $number (NOT CAUGHT by its own bar $bar)" }
  }
} finally {
  Remove-Item Env:\RENODX_TW_TEST_PLANTED, Env:\RENODX_TW_TEST_SHADERS -ErrorAction SilentlyContinue
  if ($record) { Exit-GpuLock -Record $record }
}
if ($bad.Count -ne 0) { throw "fails: $($bad -join ', ')" }
'PASS'
exit 0  # the last planted fault ended its program with an error, as it must
