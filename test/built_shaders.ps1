# Whether an add-on build's shader folder (build\<game>.include) holds this tree's shaders: a run.ps1 asks, dot-sourced, before its
# test takes a .cso or a header from there. An edited shader without a new add-on build would be tested in its old form.
# ninja can't say it: with the build's globs (CONFIGURE_DEPENDS) every dry run stops at "Re-running CMake".

# -Root: this tree. -Include: <game>.include folders, their embed folder or a file there, also another tree's build or a link.
# Every shader of the game must stand there, no older than its source and what that includes (ninja's own rule), and that text
# must be this tree's. Includes are found as src\analyze_shader_deps.cpp finds them: quoted, beside the file, no .hpp.
# Only named, not judged: a folder made by hand (no CMakeCache.txt beside it), and all of them with RENODX_TW_OTHER_SHADERS=1
# (another build's shaders on purpose).
function Assert-BuiltShaders([string]$Root, [string[]]$Include) {
  $here = [IO.Path]::GetFullPath($Root).TrimEnd('\')
  foreach ($path in $Include) {
    if (-not (Test-Path -LiteralPath $path)) { throw "${path}: not there, build the add-on first" }
    $folder = [IO.Path]::GetFullPath($path).TrimEnd('\')
    while ($folder -and $folder -notlike '*.include') { $folder = Split-Path -Parent $folder }
    if ($folder) {
      $link = Get-Item -LiteralPath $folder -Force
      if ($link.LinkType) { $folder = [IO.Path]::GetFullPath([IO.Path]::Combine((Split-Path -Parent $folder), @($link.Target)[0])).TrimEnd('\') }
    }
    $cache = if ($folder) { Join-Path (Split-Path -Parent $folder) 'CMakeCache.txt' }
    if ($env:RENODX_TW_OTHER_SHADERS -eq '1' -or -not $cache -or -not (Test-Path -LiteralPath $cache)) {
      Write-Host "NOT CHECKED: whether the shaders in $path are this tree's"
      continue
    }
    $game = [IO.Path]::GetFileNameWithoutExtension($folder)
    $from = [IO.Path]::GetFullPath([regex]::Match([IO.File]::ReadAllText($cache), '(?m)^CMAKE_HOME_DIRECTORY:INTERNAL=(.*?)\r?$').Groups[1].Value).TrimEnd('\')
    $wrong = New-Object System.Collections.Generic.List[string]
    $known = New-Object System.Collections.Generic.HashSet[string] ([StringComparer]::OrdinalIgnoreCase)
    $files = @{}  # a file of the build's tree: when it was written, whether this tree has the same text, what it includes
    foreach ($tree in @($from, $here) | Select-Object -Unique) {
      if (-not (Test-Path -LiteralPath "$tree\src\games\$game")) { throw "${folder}: no src\games\$game in $tree" }
      foreach ($source in Get-ChildItem -LiteralPath "$tree\src\games\$game" -Recurse -File -Filter '*.hlsl') {
        if ($source.Directory.Name -like '.*' -or $source.Name -notmatch '^(.*)\.[pcv]s_\d_[\dx]\.hlsl$') { continue }
        $stem = if ($Matches[1] -match '0x[0-9A-Fa-f]{8}$') { $Matches[0] } else { $Matches[1] }
        $is_new = $known.Add($source.FullName.Substring($tree.Length))
        if ($tree -ne $from) {
          if ($is_new) { $wrong.Add("$($source.Name): not in $from") }
          continue
        }
        $newest = [datetime]::MinValue
        $apart = ''
        $seen = New-Object System.Collections.Generic.HashSet[string] ([StringComparer]::OrdinalIgnoreCase)
        $open = New-Object System.Collections.Generic.Stack[string]
        $open.Push($source.FullName)
        while ($open.Count -gt 0) {
          $file = $open.Pop()
          if (-not $seen.Add($file)) { continue }
          if (-not $files.ContainsKey($file)) {
            $text = [IO.File]::ReadAllText($file)
            $twin = $here + $file.Substring($from.Length)
            $files[$file] = @{
              Written = [IO.File]::GetLastWriteTimeUtc($file)
              Same = $from -eq $here -or ([IO.File]::Exists($twin) -and [IO.File]::ReadAllText($twin).Replace("`r`n", "`n") -ceq $text.Replace("`r`n", "`n"))
              Includes = @(foreach ($match in [regex]::Matches($text, '(?m)^[ \t]*#[ \t]*include[ \t]+"([^"]+)"')) {
                $child = [IO.Path]::GetFullPath([IO.Path]::Combine((Split-Path -Parent $file), $match.Groups[1].Value))
                if ($child -notlike '*.hpp' -and [IO.File]::Exists($child)) { $child }
              })
            }
          }
          if ($files[$file].Written -gt $newest) { $newest = $files[$file].Written }
          if (-not $files[$file].Same) { $apart = Split-Path -Leaf $file }
          foreach ($child in $files[$file].Includes) { $open.Push($child) }
        }
        if ($apart) { $wrong.Add("$($source.Name): built from another $apart") }
        foreach ($suffix in $(if ($source.Name -like '*_5_x.hlsl') { '_dx11', '_dx12' } else { '' })) {
          $built = "$folder\embed\$stem$suffix"
          if (-not [IO.File]::Exists("$built.cso") -or -not [IO.File]::Exists("$built.h")) {
            $wrong.Add("$($source.Name): not built")
          } elseif ([IO.File]::GetLastWriteTimeUtc("$built.cso") -lt $newest -or [IO.File]::GetLastWriteTimeUtc("$built.h") -lt [IO.File]::GetLastWriteTimeUtc("$built.cso")) {
            $wrong.Add("$($source.Name): built before its source was last written")
          }
        }
      }
    }
    if ($known.Count -eq 0) { $wrong.Add('no shader at all') }
    if ($wrong.Count) {
      throw "${folder}: not this tree's shaders, build renodx-$game again ($($wrong.Count) files):`n$(($wrong | Select-Object -First 8) -join "`n")"
    }
  }
}
