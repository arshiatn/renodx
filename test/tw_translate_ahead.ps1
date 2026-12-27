# Dot-sourced by the tests' run.ps1 at the end of their build step (in the build slot, no card): each test program walks through its parts
# with RENODX_TW_TRANSLATE_AHEAD set (tw_translate_ahead.hpp: on no device at all, so it is a build like any other), so that its shaders are kept when the run on the card asks for them.
. (Join-Path $PSScriptRoot 'tw_side_by_side.ps1')

# $Runs as Invoke-SideBySide's, each in an empty folder of its own below $Folder (what it writes there is no result and goes away), with links
# to the folders of $Folder named in $Beside. All it said stands in $Folder\ahead_<note>.txt. It judges nothing and never fails the build: a walk
# that ends early, or leaves a part early, says so and leaves the rest to the run on the card. -AtOnce: a compiler takes about 700 MB.
function Invoke-TranslateAhead {
  param([Parameter(Mandatory)][object[]]$Runs, [Parameter(Mandatory)][string]$Folder, [string[]]$Beside = @(), [int]$AtOnce = 4, [double]$Minutes = 20)
  $AHEAD_EXIT = 77  # tw_translate_ahead.hpp's
  $all = Join-Path $Folder 'ahead'
  $number = 0
  $walks = @(foreach ($run in $Runs) {
      $own = Join-Path $all ([string]$number++)
      New-Item -ItemType Directory -Force -Path $own | Out-Null
      foreach ($name in $Beside) {
        if (-not (Test-Path -LiteralPath "$own\$name")) { New-Item -ItemType Junction -Path "$own\$name" -Target (Join-Path $Folder $name) | Out-Null }
      }
      @{ Exe = $run.Exe; Arguments = $run.Arguments; Note = $run.Note; Folder = $own }
    })
  $env:RENODX_TW_TRANSLATE_AHEAD = '1'
  try {
    $number = 0
    Invoke-SideBySide -Runs $walks -AtOnce $AtOnce -Minutes $Minutes -NoTicket | ForEach-Object {
      $note = $walks[$number++].Note
      Set-Content -LiteralPath (Join-Path $Folder "ahead_$($note -replace '\W', '_').txt") -Value $_.Lines -Encoding utf8
      $said = @($_.Lines | Where-Object { $_ -like 'ahead: *' }) -join '; '
      if ($_.Code -ne $AHEAD_EXIT) { $said = "NOT TO THE END (exit $($_.Code)), the rest is translated on the card: $said; the last line before: $(@($_.Lines | Where-Object { $_ -notlike 'ahead: *' })[-1])" }
      "$note`: $said, $([int]$_.Seconds) s"
    }
  } finally {
    $env:RENODX_TW_TRANSLATE_AHEAD = $null
    foreach ($walk in $walks) {
      foreach ($name in $Beside) { [IO.Directory]::Delete("$($walk.Folder)\$name") }  # the link alone
    }
    Remove-Item -LiteralPath $all -Recurse -Force -ErrorAction SilentlyContinue
    $global:LASTEXITCODE = 0
  }
}
