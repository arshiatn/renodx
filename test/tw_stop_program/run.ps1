# What ends the tests' programs past their time limit (tw_stop_program.ps1, tw_end_if_asked.hpp and the three shared starters): a program that
# listens ends by itself between two requests, one that does not is still ended, one that is done in time keeps its own end.
# No graphics card; about a minute. Needs tools/tw's lab\soft_stop.py (without it a program is killed at once: not judged).
param([string]$Out = (Join-Path $env:TEMP 'renodx_tw_stop_program'), [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_ask_for_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_side_by_side.ps1')
$soft_stop = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\soft_stop.py'
if (-not (Test-Path -LiteralPath $soft_stop)) { throw "no $soft_stop" }
New-Item -ItemType Directory -Force $Out | Out-Null
$exe = Join-Path $Out 'stop_program.exe'
if (-not $NoBuild) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 (Join-Path $PSScriptRoot 'tests.cpp') "/Fo$Out\tests.obj" "/Fe:$exe" | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'the test does not compile' }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { return }
$failed = 0
function Assert-That([string]$What, [bool]$Right, [string]$Found) {
  if ($Right) { "ok   $What ($Found)" } else { "FAIL $What ($Found)"; ++$script:failed }
}
# One program, stopped by $Stop 1 s after its start: its end and how long the stop took.
function Invoke-Stopped([string]$Kind, [scriptblock]$Stop) {
  $text = Join-Path $Out "$Kind.txt"
  $process = Start-Process -FilePath $exe -ArgumentList $Kind -NoNewWindow -PassThru -RedirectStandardOutput $text
  $null = $process.Handle
  Start-Sleep -Milliseconds 500
  $clock = [Diagnostics.Stopwatch]::StartNew()
  & $Stop $process
  $seconds = $clock.Elapsed.TotalSeconds
  $gone = $process.WaitForExit(5000)
  [pscustomobject]@{ Gone = $gone; Code = $process.ExitCode; Seconds = $seconds; Text = (Get-Content -LiteralPath $text) -join ' | '; Said = "exit $($process.ExitCode), $([math]::Round($seconds, 1)) s" }
}
$by_door = { param($process) Stop-CardProgram $process }

$run = Invoke-Stopped 'listens' $by_door
Assert-That 'a program that listens ends by itself, its last request waited for' ($run.Gone -and $run.Code -eq 124 -and $run.Seconds -lt 5 -and $run.Text -match 'waited for the last request \| Ended between two requests') "$($run.Said): $($run.Text)"
$run = Invoke-Stopped 'deaf' $by_door
Assert-That 'one that does not listen is ended after 15 s' ($run.Gone -and $run.Code -eq 1 -and $run.Seconds -ge 14.9 -and $run.Seconds -lt 25) $run.Said
$run = Invoke-Stopped 'ends' $by_door
Assert-That 'one that is done meanwhile keeps its own end' ($run.Gone -and $run.Code -eq 0 -and $run.Text -match 'done') $run.Said
# The planted fault: the wait left out. The listening program must not get to its own end.
$run = Invoke-Stopped 'listens' { param($process) & python -I $soft_stop --wait 0 $process.Id | Out-Null }
Assert-That 'planted fault: without the wait the program that listens is killed, seen by its exit code' ($run.Gone -and $run.Code -ne 124) $run.Said

# The three shared starters, each with a limit that passes. (Their programs hold no ticket: -NoLock.)
$starters = [ordered]@{
  'tw_run_on_card.ps1' = { Invoke-OnCard $exe -Arguments 'listens' -Minutes 0.02 -NoLock }
  'tw_ask_for_card.ps1' = { Invoke-AskingForCard $exe -Arguments 'listens' -Note 'tw_stop_program' -Minutes 0.02 -NoLock }
  'tw_side_by_side.ps1' = { (Invoke-SideBySide @(@{ Exe = $exe; Arguments = 'listens'; Note = 'tw_stop_program' }) -Minutes 0.02 -NoLock).Lines }
}
foreach ($starter in $starters.Keys) {
  $lines = @()
  $clock = [Diagnostics.Stopwatch]::StartNew()
  try { & $starters[$starter] | ForEach-Object { $lines += "$_" } } catch { $lines += "$_" }
  $text = $lines -join ' | '
  $here = @(Get-Process stop_program -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe }).Count
  # (tw_ask_for_card.ps1 reads its program's lines only up to the limit.)
  $told = $starter -eq 'tw_ask_for_card.ps1' -or $text -match 'Ended between two requests'
  Assert-That "$starter asks first" ($told -and $text -match 'stopped after' -and $here -eq 0 -and $clock.Elapsed.TotalSeconds -lt 12) "$([math]::Round($clock.Elapsed.TotalSeconds, 1)) s: $text"
}

# A tree: a shell that would start one program after the other is ended first, and what it has started is asked.
$again = Join-Path $Out 'again.ps1'
"1..5 | ForEach-Object { & '$exe' listens | Out-File -Append -Encoding ascii '$Out\again.txt' }" | Out-File -Encoding ascii $again
Remove-Item -LiteralPath "$Out\again.txt" -ErrorAction SilentlyContinue
$shell = Start-Process powershell -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$again`"" -NoNewWindow -PassThru
$null = $shell.Handle
$until = (Get-Date).AddSeconds(20)
while (-not (Get-Process stop_program -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe }) -and (Get-Date) -lt $until) { Start-Sleep -Milliseconds 100 }
Start-Sleep -Milliseconds 300
$said = @(& python -I $soft_stop --tree $shell.Id) -join ' | '
$code = $LASTEXITCODE
Start-Sleep -Milliseconds 500
$here = @(Get-Process stop_program -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe }).Count
Assert-That 'a tree: its shell is ended, its program ends by itself, no next one starts' ($code -eq 0 -and $shell.HasExited -and $here -eq 0 -and $said -match 'ended by itself' -and $said -notmatch 'did not listen') "$here left: $said"
if ($failed) { throw "$failed checks failed" }
'ALL PASSED'
