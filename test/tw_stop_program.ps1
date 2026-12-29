# Dot-sourced by the tests' run.ps1 (and by the shared files that start their programs): the end of a program past its time limit.

# Asks it to end, waits up to 15 s, then kills it: tools/tw's lab\soft_stop.py, the one place of that rule. The program looks
# between two requests to the card (tw_end_if_asked.hpp); one that does not is still ended. Without tools/tw: killed at once.
function Stop-CardProgram([Parameter(Mandatory)][Diagnostics.Process]$Process) {
  $ErrorActionPreference = 'Continue'
  $soft_stop = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\soft_stop.py'
  if (Test-Path -LiteralPath $soft_stop) { & python -I $soft_stop $Process.Id | Write-Host }
  if (-not $Process.HasExited) { try { $Process.Kill() } catch { Write-Host "$($Process.Id): $_" } }  # it can end in between
  $Process.WaitForExit()
}
