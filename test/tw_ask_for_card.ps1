# Dot-sourced in place of tw_run_on_card.ps1 by a test whose program asks for the card itself.
. (Join-Path $PSScriptRoot 'tw_run_on_card.ps1')

# One program that asks for the card itself, for one group of its rows after another (tw_helper_lifetime\tests.cpp TakeCard, FreeCard): each group under a
# ticket of its own with its rows in the name and its own need, by which the lock learns what they take. What needs no card, its sums, its judging and its
# pauses, holds none. -Note: the test's name, before the rows'. -VramGb, -RamGb: where they are more than the program's own numbers. -Minutes counts without
# the waits for a ticket. Else as Invoke-OnCard. (Its lines come back at once, not at its end.)
function Invoke-AskingForCard {
  param([Parameter(Mandatory)][string]$Exe, [string[]]$Arguments = @(), [Parameter(Mandatory)][string]$Note, [double]$Minutes = 2, [double]$VramGb = 0, [double]$RamGb = 0, [switch]$NoLock)
  $name = [IO.Path]::GetFileNameWithoutExtension($Exe)
  $global:LASTEXITCODE = 0
  if ($env:RENODX_TW_TEST_STEP -eq 'build') { return "$name built, not run (RENODX_TW_TEST_STEP=build)" }
  $start = New-Object Diagnostics.ProcessStartInfo $Exe
  $start.Arguments = @($Arguments | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } }) -join ' '
  $start.WorkingDirectory = Split-Path $Exe
  $start.UseShellExecute = $false
  $start.RedirectStandardInput = $true
  $start.RedirectStandardOutput = $true
  $start.RedirectStandardError = $true
  $start.EnvironmentVariables['RENODX_TW_TEST_ASK_CARD'] = '1'
  $record = $null
  $held = New-Object Diagnostics.Stopwatch
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $process = [Diagnostics.Process]::Start($start)
  try {
    $errors = $process.StandardError.ReadToEndAsync()
    $ended = $true
    while ($true) {
      $line = $process.StandardOutput.ReadLineAsync()
      while (-not $line.Wait(1000) -and $ended) { $ended = $clock.Elapsed.TotalMinutes -lt $Minutes }
      if (-not $ended -or $null -eq $line.Result) { break }
      if ($line.Result -match '^-- the card: (.+) \| ([\d.]+) \| ([\d.]+)$') {
        $clock.Stop()
        $record = Enter-CardTicket "$Note $($Matches[1])" ([Math]::Max([double]$Matches[2], $VramGb)) ([Math]::Max([double]$Matches[3], $RamGb)) -NoLock:$NoLock
        $clock.Start()
        $held.Start()
        $process.StandardInput.WriteLine('it is yours')
      } elseif ($line.Result -eq '-- the card is free') {
        $held.Stop()
        if ($record) { Exit-GpuLock -Record $record }
        $record = $null
      } else {
        $line.Result
      }
    }
    if (-not $ended) { Stop-CardProgram $process }
    $process.WaitForExit()
    if ($errors.Result) { $errors.Result.TrimEnd() -split "`r?`n" }
    if (-not $ended) { throw "$name $Arguments stopped after $Minutes min" }
    "$name $Arguments`: exit $($process.ExitCode), $([math]::Round($clock.Elapsed.TotalSeconds, 1)) s, $([math]::Round($held.Elapsed.TotalSeconds, 1)) s of them with the card"
  } finally {
    if (-not $process.HasExited) { Stop-CardProgram $process }
    $process.WaitForExit()
    if ($record) { Exit-GpuLock -Record $record }
  }
  $global:LASTEXITCODE = $process.ExitCode  # after the lock's own programs
}
