# Dot-sourced by the tests' run.ps1: a test's many runs of its programs (its parts, its planted faults) side by side.

. (Join-Path $PSScriptRoot 'tw_fault_run.ps1')

# The runs of $Runs, each a table: Exe, Arguments, Note, and with -Minutes the most it may take. At most $AtOnce run at a time, each with a
# shared ticket of tools/tw's GPU lock of its own (its measured need), asked for when its turn comes and given back at its end. With -NoLock
# (the caller holds ONE ticket), and on a PC without the lock, they run one after the other. -NoTicket: side by side without any, for
# compilers in a build slot (at most two). A run's Folder: where it starts (default: its program's). A run's IsFault: a planted fault's program; an end that is
# no verdict (tw_fault_run.ps1) is repeated once, one that was stopped is not.
# Gives back a table a run, in the runs' order: Lines (both streams), Code, Seconds (without the wait for the ticket), Began, NoVerdict (a planted fault's: why
# its last run judged nothing either; '' for a verdict).
function Invoke-SideBySide {
  param([Parameter(Mandatory)][object[]]$Runs, [int]$AtOnce = 6, [double]$VramGb = 1, [double]$RamGb = 1, [double]$Minutes = 5, [string]$Script = $PSCommandPath, [string]$Lock = '', [switch]$NoLock, [switch]$NoTicket)
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  if ($NoTicket) {
    $lockModule = ''
  } elseif ($NoLock -or -not (Test-Path -LiteralPath $lockModule)) {
    $lockModule = ''
    $AtOnce = 1
  }
  $one = {
    param($run, $lockModule, $script, $lock, $vram, $ram, $minutes)
    $ErrorActionPreference = 'Stop'
    $record = $null
    if ($lockModule) {
      Import-Module $lockModule -Force
      $record = Enter-GpuLock -Script $script -Note $run.Note -Kind shared -SettleS 0 -NeedVramGb $vram -NeedRamGb $ram -Lock $lock 2>$null
    }
    $began = Get-Date
    $clock = [Diagnostics.Stopwatch]::StartNew()
    try {
      $start = New-Object Diagnostics.ProcessStartInfo $run.Exe
      $start.Arguments = (@($run.Arguments) | ForEach-Object { if ($_ -match '\s' -or $_ -eq '') { "`"$_`"" } else { $_ } }) -join ' '
      $start.WorkingDirectory = if ($run.Folder) { $run.Folder } else { Split-Path $run.Exe }
      $start.UseShellExecute = $false
      $start.CreateNoWindow = $true
      $start.RedirectStandardOutput = $true
      $start.RedirectStandardError = $true
      $process = [Diagnostics.Process]::Start($start)
      $out, $err = $process.StandardOutput.ReadToEndAsync(), $process.StandardError.ReadToEndAsync()
      $ended = $process.WaitForExit([int]($minutes * 60000))
      if (-not $ended) { $process.Kill() }
      $process.WaitForExit()
    } finally {
      if ($record) { Exit-GpuLock -Record $record -Lock $lock 2>$null | Out-Null }
    }
    $lines = @(($out.Result + $err.Result).TrimEnd() -split "`r?`n")
    if (-not $ended) { $lines += "stopped after $minutes min" }
    @{ Lines = $lines; Code = $(if ($ended) { $process.ExitCode } else { -1 }); Seconds = $clock.Elapsed.TotalSeconds; Began = $began }
  }
  $pool = [runspacefactory]::CreateRunspacePool(1, [Math]::Max($AtOnce, 1))
  $pool.Open()
  try {
    $begun = @(foreach ($run in $Runs) {
        $shell = [powershell]::Create()
        $shell.RunspacePool = $pool
        foreach ($argument in $one, $run, $lockModule, $Script, $Lock, $VramGb, $RamGb, $Minutes) {
          if ($argument -is [scriptblock]) { $null = $shell.AddScript($argument.ToString()) } else { $null = $shell.AddArgument($argument) }
        }
        @{ Shell = $shell; Handle = $shell.BeginInvoke(); Note = $run.Note; Run = $run }
      })
    $answers = @(foreach ($each in $begun) {
        $answer = @($each.Shell.EndInvoke($each.Handle)) | Select-Object -Last 1
        if ($answer -isnot [hashtable]) { throw "$($each.Note): not run" }
        $answer
      })
  } finally {
    foreach ($each in $begun) { $each.Shell.Dispose() }
    $pool.Close()
  }
  # The driver's event may come a moment after the program's end.
  $judge = {
    $answer.NoVerdict = Get-NoVerdict $answer.Code $answer.Lines
    if ($answer.NoVerdict -eq '' -and (Test-CardReset $answer.Began $answer.Began.AddSeconds($answer.Seconds + 2))) { $answer.NoVerdict = 'the graphics card was reset while it ran' }
  }
  # The repeats when all have ended: a program that had no memory gets it.
  for ($index = 0; $index -lt $begun.Count; ++$index) {
    $answer, $run = $answers[$index], $begun[$index].Run
    if ($run.IsFault) {
      . $judge
      if ($answer.NoVerdict -ne '' -and $answer.Code -ne -1 -and (Wait-FaultAgain $run.Note $answer.NoVerdict $answer.Began)) {
        $again = @{} + $run
        $again.IsFault = $false
        $answer = Invoke-SideBySide -Runs $again -VramGb $VramGb -RamGb $RamGb -Minutes $Minutes -Script $Script -Lock $Lock -NoLock:$NoLock -NoTicket:$NoTicket
        . $judge
      }
    }
    $answer
  }
}
