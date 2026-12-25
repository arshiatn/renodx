# Rome Remastered's frame with the upscaler before the tone mapper (tests.cpp, its bars): the add-on's own hooks around the shaders the player
# runs, on the graphics card at 4K. Build the add-on first (build\twromeremastered.include). -GameShaders: the folder with the
# game's shaders (0x<HASH>.<target>.cso, from a dump of your own copy), -MoreShaders: another for what it lacks. -Out: where the program and its pictures go. -Source: another tree
# before this one (planted faults; -Planted: `<number>:<parts>` each, the program must fail with it). RENODX_TW_TEST_STEP: `build` or `run`.
param([Parameter(Mandatory)][string]$GameShaders, [Parameter(Mandatory)][string]$MoreShaders, [string]$Out = '', [string]$Source = '', [string[]]$Planted = @(), [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $Out) { $Out = Join-Path $root 'build\tw_romer_before_tm_test' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$program = Join-Path $Out 'romer_before_tm.exe'
Set-Location -LiteralPath $Out
if ($env:RENODX_TW_TEST_STEP -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  $first = if ($Source) { @('/I', $Source) } else { @() }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @first /I $root /I "$root\build\twromeremastered.include" /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" /I "$root\external\DLSS\include" "$PSScriptRoot\tests.cpp" "/Fo$Out\romer_before_tm.obj" "/Fe:$program" /link /OPT:REF /OPT:ICF advapi32.lib user32.lib d3d11.lib dxgi.lib d3dcompiler.lib "$root\external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw 'the test does not compile' }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { return }
$record = Enter-CardTicket 'tw_romer_before_tm' 4 3 -NoLock:$NoLock
$bad = @()
try {
  foreach ($one in $(if ($Planted.Count -ne 0) { $Planted } else { @('0') })) {
    $number, $parts = $one -split ':'
    $env:RENODX_TW_TEST_PLANTED = $number
    Invoke-Fault "planted fault $number" { Invoke-OnCard -Exe $program -Arguments (@("$root\build\twromeremastered.include\embed", $GameShaders, $MoreShaders, $Out) + @($parts -split ' ' | Where-Object { $_ })) -Minutes 2 -VramGb 4 -RamGb 3 -NoLock } -IsFault ($number -ne '0')
    if (($LASTEXITCODE -eq 0) -ne ($number -eq '0')) { $bad += $(if ($number -eq '0') { 'the frame' } else { "planted fault $number (not seen)" }); "FAILS: $($bad[-1])" }
  }
} finally {
  Remove-Item Env:\RENODX_TW_TEST_PLANTED -ErrorAction SilentlyContinue
  if ($record) { Exit-GpuLock -Record $record }
}
if ($bad.Count -ne 0) { throw "fails: $($bad -join ', ')" }
'PASS'
exit 0  # the last planted fault ended its program with an error, as it must
