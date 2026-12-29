# The soldiers' two numbers on the card, with the game's own shaders and then the TDD mod's (tests.cpp: the bars and controls). About 20 s on the card a
# list, 1 GB of video memory.
# -Shaders: the lists, comma separated, as shaders.hpp's Load reads them (default testbin\tw_soldier_numbers\shaders.bin and shaders_tdd.bin), made by
# shaders.py from the game's shader dump, data\blood.pack and the mod's pack; never in the repository.
# -First: the first run of a changed shader: the last pattern behind each of the 8 vertex shaders, the debug layer on, ALONE on the card (an exclusive ticket).
# -DebugLayer: every draw with it, its messages at the end. Else a shared ticket of tools/tw's GPU lock. -NoLock: the caller holds one. -Step build: the exe alone (through the build queue), run: what is built.
# After the run the system's log must hold no reset of the card since its start (nvlddmkm 13 / 153, Display 4101); the exe has 2 minutes.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Shaders = '', [string]$OutDir = '',
      [string]$Arms = 'again,trim,vertex,explicit,converted,forced,order,controls', [switch]$First, [switch]$DebugLayer, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_soldier_numbers') (Split-Path -Leaf $repoRoot) }
if ($Shaders -eq '') { $Shaders = ('shaders.bin', 'shaders_tdd.bin' | ForEach-Object { Join-Path $tools "testbin\tw_soldier_numbers\$_" }) -join ',' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'soldier_numbers.exe'
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repoRoot "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'soldier numbers test compile failed' }
}
if ($Step -eq 'build') { return }
$lists = $Shaders.Split(',')
foreach ($list in $lists) { if (-not (Test-Path -LiteralPath $list)) { throw "no list of the game's shaders at $list" } }
$arguments = @("`"$PSScriptRoot`"", $Arms)
if ($First) { $arguments += @('from=336', 'pairs=8', 'pixels=1', 'debug') }
if ($DebugLayer) { $arguments += 'debug' }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  if ($First) {
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_soldier_numbers (first run, alone)' -Kind exclusive -SettleS 0
  } else {
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_soldier_numbers' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 2
  }
}
try {
  $start = Get-Date
  $failed = @()
  foreach ($list in $lists) {
    "---- $list"
    $process = Start-Process -FilePath $exe -ArgumentList (@("`"$list`"") + $arguments) -NoNewWindow -PassThru
    $null = $process.Handle  # keeps the exit code readable
    $ended = $process.WaitForExit(120000)
    if (-not $ended) { Stop-CardProgram $process }
    if ($ended -and $process.ExitCode -ne 0) { $failed += "$list (exit $($process.ExitCode))" }
    if (-not $ended -or $process.ExitCode -gt 1) { break }  # a lost device: nothing more is drawn
  }
  $seconds = [Math]::Round(((Get-Date) - $start).TotalSeconds, 1)
  Start-Sleep -Seconds 2  # the driver's lines come late
  $resets = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; StartTime = $start } -ErrorAction SilentlyContinue |
      Where-Object { ($_.ProviderName -eq 'nvlddmkm' -and $_.Id -in 13, 14, 153) -or ($_.ProviderName -eq 'Display' -and $_.Id -eq 4101) })
  "$seconds s; resets of the card in the system's log since the start: $($resets.Count)"
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if (-not $ended) { throw 'soldier numbers test: 2 minutes passed, stopped' }
if ($resets.Count -ne 0) { throw 'soldier numbers test: the card was reset' }
if ($failed.Count -ne 0) { throw "soldier numbers test failed: $($failed -join ', ')" }
'SOLDIER NUMBERS: every row PASS'
