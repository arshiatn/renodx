# Whether what stands in a test's output folder was built from the sources as they are now (a run.ps1's -CompileOnly and
# -RunOnly, dot-sourced): Save-SourceStamp after the last compile step, Assert-SourceStamp before a run without one.

# One line a file: its SHA-256 and its path, for `Files` and everything they include ("..." only; `IncludeFolders` as /I).
function Get-SourceLines([string[]]$Files, [string[]]$IncludeFolders) {
  $seen = @{}
  $open = New-Object System.Collections.Generic.Queue[string]
  foreach ($file in $Files) { $open.Enqueue((Resolve-Path -LiteralPath $file).Path) }
  while ($open.Count -gt 0) {
    $file = $open.Dequeue()
    if ($seen.ContainsKey($file)) { continue }
    $seen[$file] = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash
    foreach ($match in [regex]::Matches([System.IO.File]::ReadAllText($file), '(?m)^[ \t]*#[ \t]*include[ \t]+"([^"]+)"')) {
      foreach ($folder in @(Split-Path -Parent $file) + $IncludeFolders) {
        $child = [System.IO.Path]::GetFullPath((Join-Path $folder $match.Groups[1].Value))
        if (Test-Path -LiteralPath $child) {
          $open.Enqueue($child)
          break
        }
      }
    }
  }
  $seen.Keys | Sort-Object | ForEach-Object { "$($seen[$_]) $_" }
}
function Save-SourceStamp([string]$Stamp, [string[]]$Files, [string[]]$IncludeFolders) {
  [System.IO.File]::WriteAllLines($Stamp, [string[]](Get-SourceLines $Files $IncludeFolders))
}
function Assert-SourceStamp([string]$Stamp, [string[]]$Files, [string[]]$IncludeFolders) {
  if (-not (Test-Path -LiteralPath $Stamp)) { throw "-RunOnly: no finished build ($Stamp is not there)" }
  $apart = Compare-Object ([System.IO.File]::ReadAllLines($Stamp)) @(Get-SourceLines $Files $IncludeFolders)
  if ($apart) { throw "-RunOnly: built from other sources, compile again:`n$(($apart.InputObject | ForEach-Object { $_.Substring(65) } | Sort-Object -Unique) -join "`n")" }
}
