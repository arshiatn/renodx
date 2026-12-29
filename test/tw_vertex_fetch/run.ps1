# The soldiers' vertex shaders that load their inputs themselves (vertex_fetch.hpp) against the game's own and the TDD mod's, on the card (tests.cpp: the
# bars and planted faults). Never on the processor.
# -Shaders: the lists of tw_soldier_numbers (its shaders.py makes them; never in the repository), comma separated. -Scene: the recorded soldiers (scene2.bin).
# -Draws: the places of every soldier draw of five recorded battles (recorded_draws.py makes it from their traces; never in the repository either).
# -First: a short first run, one pixel shader a pattern, the debug layer on. -DebugLayer: every draw with it. -NoLock: the caller holds a ticket.
# -Parts old: the shaders of SoldierMotion=old, which the add-on does not patch: MISSES its bar (tests.cpp B-OLD), told, no gate.
# -Step build: the exe alone (through the build queue), run: what is built. -Parts bytes: no card at all.
# After the run the system's log must hold no reset of the card since its start; each list has 2 minutes.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Shaders = '', [string]$Scene = '', [string]$Draws = '', [string]$OutDir = '',
      [string]$Parts = 'bytes,out,real,pictures,recorded,back,ring,way,faults', [switch]$First, [switch]$DebugLayer, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_vertex_fetch') (Split-Path -Leaf $repoRoot) }
if ($Shaders -eq '') { $Shaders = ('shaders.bin', 'shaders_tdd.bin' | ForEach-Object { Join-Path $tools "testbin\tw_soldier_numbers\$_" }) -join ',' }
if ($Scene -eq '') { $Scene = Join-Path $tools 'testbin\scratch\coord_1218\night_1221\gpu_paper\two_draws\scene2.bin' }
if ($Draws -eq '') { $Draws = Join-Path $tools 'testbin\tw_vertex_fetch\recorded_draws.bin' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'vertex_fetch.exe'
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repoRoot "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'vertex fetch test compile failed' }
}
if ($Step -eq 'build') { return }
$lists = $Shaders.Split(',')
foreach ($file in $lists + $Scene + $Draws) { if (-not (Test-Path -LiteralPath $file)) { throw "missing: $file" } }
$arguments = @("`"$repoRoot\test\tw_soldier_numbers`"", "`"$Scene`"", $Parts, "`"draws=$Draws`"")
if ($First) { $arguments += 'pixels=1' }
if ($First -or $DebugLayer) { $arguments += 'debug' }
$record = $null
if (-not $NoLock -and $Parts -ne 'bytes') {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_vertex_fetch' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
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
if (-not $ended) { throw 'vertex fetch test: 2 minutes passed, stopped' }
if ($resets.Count -ne 0) { throw 'vertex fetch test: the card was reset' }
if ($failed.Count -ne 0) { throw "vertex fetch test failed: $($failed -join ', ')" }
'VERTEX FETCH: every row PASS'
