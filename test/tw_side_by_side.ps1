# Dot-sourced by the tests' run.ps1: a test's many runs of its programs (its parts, its planted faults) side by side.

# The runs of $Runs, each a table: Exe, Arguments, Note, and with -Minutes the most it may take. At most $AtOnce run at a time, each with a
# shared ticket of tools/tw's GPU lock of its own (its measured need), asked for when its turn comes and given back at its end. With -NoLock
# (the caller holds ONE ticket), and on a PC without the lock, they run one after the other. -NoTicket: side by side without any, for
# compilers in a build slot (at most two). A run's Folder: where it starts (default: its program's).
# RENODX_TW_TICKET_KEEP_S=<seconds>: a ticket goes from a run that ends to the next one that starts, until it is so old or no run is left for it;
# the others see what $AtOnce plays need all the time, and only the first run of each waits. Not set: every run has its own.
# Gives back a table a run, in the runs' order: Lines (both streams), Code, Seconds (without the wait for the ticket).
function Invoke-SideBySide {
  param([Parameter(Mandatory)][object[]]$Runs, [int]$AtOnce = 6, [double]$VramGb = 1, [double]$RamGb = 1, [double]$Minutes = 5, [string]$Script = $PSCommandPath, [string]$Lock = '', [switch]$NoLock, [switch]$NoTicket)
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  if ($NoTicket) {
    $lockModule = ''
  } elseif ($NoLock -or -not (Test-Path -LiteralPath $lockModule)) {
    $lockModule = ''
    $AtOnce = 1
  }
  # Left: the runs that have not started. Idle: the tickets between two runs, never more than Left: one that nobody took would keep an exclusive job
  # out for ever while a run of this row stands behind that job.
  $row = @{ Left = $Runs.Count; Idle = New-Object Collections.Stack }
  $one = {
    param($run, $lockModule, $script, $lock, $vram, $ram, $minutes, $row)
    $ErrorActionPreference = 'Stop'
    $ticket = $null
    if ($lockModule) {
      Import-Module $lockModule -Force
      [Threading.Monitor]::Enter($row)
      try {
        --$row.Left
        if ($row.Idle.Count) { $ticket = $row.Idle.Pop() }
      } finally { [Threading.Monitor]::Exit($row) }
      if (-not $ticket) {
        $keep = [double]"0$env:RENODX_TW_TICKET_KEEP_S"
        # A name of its own: what the lock learns of a job's memory and time goes by it. Each run's differs: two tickets of one process with one text are one to the lock.
        $note = if ($keep) { "$($run.Note) and more of its row" } else { $run.Note }
        $record = Enter-GpuLock -Script $script -Note $note -Kind shared -SettleS 0 -NeedVramGb $vram -NeedRamGb $ram -Lock $lock 2>$null
        $ticket = @{ Record = $record; Until = [datetime]::UtcNow.AddSeconds($keep) }
      }
    }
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
      if ($ticket) {
        [Threading.Monitor]::Enter($row)
        try {
          $kept = $ticket.Until -gt [datetime]::UtcNow -and $row.Idle.Count -lt $row.Left
          if ($kept) { $row.Idle.Push($ticket) }
        } finally { [Threading.Monitor]::Exit($row) }
        if (-not $kept) { Exit-GpuLock -Record $ticket.Record -Lock $lock 2>$null | Out-Null }
      }
    }
    $lines = @(($out.Result + $err.Result).TrimEnd() -split "`r?`n")
    if (-not $ended) { $lines += "stopped after $minutes min" }
    @{ Lines = $lines; Code = $(if ($ended) { $process.ExitCode } else { -1 }); Seconds = $clock.Elapsed.TotalSeconds }
  }
  $pool = [runspacefactory]::CreateRunspacePool(1, [Math]::Max($AtOnce, 1))
  $pool.Open()
  try {
    $begun = @(foreach ($run in $Runs) {
        $shell = [powershell]::Create()
        $shell.RunspacePool = $pool
        foreach ($argument in $one, $run, $lockModule, $Script, $Lock, $VramGb, $RamGb, $Minutes, $row) {
          if ($argument -is [scriptblock]) { $null = $shell.AddScript($argument.ToString()) } else { $null = $shell.AddArgument($argument) }
        }
        @{ Shell = $shell; Handle = $shell.BeginInvoke(); Note = $run.Note }
      })
    foreach ($each in $begun) {
      $answer = @($each.Shell.EndInvoke($each.Handle)) | Select-Object -Last 1
      if ($answer -isnot [hashtable]) { throw "$($each.Note): not run" }
      $answer
    }
  } finally {
    foreach ($each in $begun) { $each.Shell.Dispose() }
    $pool.Close()
    # A row that a failed run ended: the runs these were kept for never start.
    foreach ($ticket in $row.Idle) {
      Import-Module $lockModule
      Exit-GpuLock -Record $ticket.Record -Lock $Lock 2>$null | Out-Null
    }
  }
}
