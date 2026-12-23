# Dot-sourced by the tests' run.ps1: what a parameter that picks parts, arms, cases or controls was given.
# `powershell -File run.ps1 -Parts a,b` hands over the ONE text "a,b", also to a [string[]] parameter: without this no part is
# called that, nothing runs and the script passes.

# The names, split at commas; where every one of $Known is a single letter or digit, also written together ("24").
# An unknown name (upper and lower case count), or no name: an error with the known ones. It ends the whole script and one that
# started it with & too (`exit` would let that one go on); powershell -File gives exit code 1.
function Get-PartNames([string[]]$Asked, [string[]]$Known) {
  $names = @($Asked -split $(if ($Known | Where-Object { $_.Length -ne 1 }) { ',' } else { ',|' }) | ForEach-Object { $_.Trim() } | Where-Object { $_ })
  $wrong = @($names | Where-Object { $Known -cnotcontains $_ })
  if ($wrong.Count -ne 0 -or $names.Count -eq 0) {
    throw "NOTHING RAN: $(if ($wrong.Count -ne 0) { "unknown '$($wrong -join "' '")'" } else { 'no name given' }); known: $($Known -join ' ')"
  }
  $names
}
