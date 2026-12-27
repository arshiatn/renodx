# Dot-sourced by the tests' run.ps1: what many programs read alike, compiled once (clang-cl's /Yc and /Yu).

# `$Lines` (a source's first lines: #define, #include) as a precompiled part `$Out`.pch. `$Flags`: the programs' own words (defines, folders, /O), all of
# them. Gives back the words that a program over it adds. No header that a fault changes may come in with `$Lines`: clang refuses such a program
# ("has been modified since the precompiled header was built"). Not `$Out`.obj: clang writes the part's code into each program too, and with both the
# linker finds every plain function twice. `$Out`.d: the files that the part holds, for the build tool and for Get-TreePart: no program over it names them.
function New-PrecompiledPart([Parameter(Mandatory)][string[]]$Lines, [Parameter(Mandatory)][string]$Out, [Parameter(Mandatory)][string[]]$Flags) {
  $ErrorActionPreference = 'Continue'  # a warning on clang's second stream is no error
  # Written only when it is another text: the part holds their times, and the build tool has the programs of the same part (its bytes) from the last run.
  foreach ($text in @(".hpp", (($Lines -join "`r`n") + "`r`n")), @(".cpp", '')) {
    if (-not [IO.File]::Exists("$Out$($text[0])") -or [IO.File]::ReadAllText("$Out$($text[0])") -cne $text[1]) { [IO.File]::WriteAllText("$Out$($text[0])", $text[1]) }
  }
  $over = @("/FI$Out.hpp", "/Fp$Out.pch")
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @Flags @over "/Yc$Out.hpp" /c "$Out.cpp" "/Fo$Out.obj" '-clang:-MD' "-clang:-MF$Out.d" | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "the part $(Split-Path -Leaf $Out) does not compile" }
  $over + "/Yu$Out.hpp"
}

# The one part of this tree for every test that reads rt_core.hpp: what that header includes, not itself (most faults change it), for one -Include folder (its
# embed\shaders.h is most of it) and one architecture. Gives back the words that a program over it adds; the program says the words of $flags below, in any
# order: clang refuses another /O, /EH, /std or -D (-Werror=clang-cl-pch: it only warns of a new -D). Ask after Launch-VsDevShell.ps1.
# The first test that asks makes it, others that ask meanwhile wait for it (a mutex). It lies in the tree's build\tw_part and ends with the tree. Every call
# looks at each file it holds (size and write time to 100 ns; clang looks at whole seconds): one is another, and the part is made anew under a new name,
# the old one deleted. A header changed after the call: clang refuses the program.
# -Changed: the headers (names) that this program reads in another text: nothing comes back when the part holds one of them.
# Who may ask: test\tw_tree_part\readers.py.
function Get-TreePart([Parameter(Mandatory)][string]$Include, [ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string[]]$Changed = @()) {
  $ErrorActionPreference = 'Stop'  # whatever the test's own: no program without an answer
  trap { throw "the tree's part: $_" }  # a failure of .NET's own lets a caller with 'Continue' go on, with the last exit code and the exe from before
  $tree = (Resolve-Path -LiteralPath "$PSScriptRoot\..").ProviderPath
  $Include = (Resolve-Path -LiteralPath $Include).ProviderPath
  $folders = @($tree, $Include, "$tree\external\reshade", "$tree\external\frozen\include", "$tree\external\Detours\include", "$tree\external\gtl\include")
  $flags = @("--target=$(if ($Architecture -eq 'x86') { 'i686' } else { 'x86_64' })-pc-windows-msvc", '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations') + @($folders | ForEach-Object { '/I', $_ })
  $depth = 0  # of #if: what stands in one is each program's own
  $lines = @(foreach ($line in [IO.File]::ReadAllLines("$tree\src\games\twattila\rt_core.hpp")) {
    if ($line -match '^namespace') { break }
    if ($line -match '^\s*#\s*if') { ++$depth } elseif ($line -match '^\s*#\s*endif') { --$depth }
    elseif (-not $depth -and $line -match '^#include (<.+>)') { "#include $($Matches[1])" }
    elseif (-not $depth -and $line -match '^#include "(.+)"') { "#include `"src/games/twattila/$($Matches[1])`"" }
  })
  $made_of = (@('with the places', (Get-Item -LiteralPath 'C:\Program Files\LLVM\bin\clang-cl.exe').LastWriteTimeUtc.Ticks) + $flags + $lines) -join '|'  # 'with the places': a list of this script's form from before has none
  $toolchain = @("$env:INCLUDE".Split(';') | Select-Object -Unique) -join ';'  # every Launch-VsDevShell.ps1 in one process writes its folders in front once more
  $sha = [Security.Cryptography.SHA256]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes("$tree|$Include|$toolchain".ToLowerInvariant()))
  $folder = (New-Item -ItemType Directory -Force -Path "$tree\build\tw_part").FullName
  $name = "${Architecture}_$([BitConverter]::ToString($sha, 0, 6).Replace('-', ''))"
  $list = "$folder\$name.txt"  # the words for a program, what it is made of, then every file as it was read
  $as_it_is = { param($path) $file = New-Object IO.FileInfo $path; "$path|$(if ($file.Exists) { "$($file.Length)|$($file.LastWriteTimeUtc.Ticks)" })" }
  $mutex = New-Object Threading.Mutex $false, "Local\tw_part_$name"
  try { $null = $mutex.WaitOne() } catch { if ($_.Exception.GetBaseException() -isnot [Threading.AbandonedMutexException]) { throw } }  # its maker died: ours now, and without its list the part does not count
  try {
    $same = [IO.File]::Exists($list)
    if ($same) {
      $kept = [IO.File]::ReadAllLines($list)
      $same = $kept[1] -eq $made_of -and [IO.File]::Exists([regex]::Match($kept[0], '(?<=/Fp)[^\t]+').Value)  # -eq: a tree's path in another case is the same tree
      for ($i = 2; $same -and $i -lt $kept.Count; ++$i) { $same = $kept[$i] -ceq (& $as_it_is $kept[$i].Split('|')[0]) }
      if (-not $same) { [IO.File]::Delete($list) }
    }
    for ($try = 1; -not $same; ++$try) {
      $begun = [DateTime]::UtcNow.Ticks
      $part = "$folder\${name}_$begun"
      $words = @(New-PrecompiledPart $lines $part $flags) + '-Werror=clang-cl-pch'
      # make's form: `target: file file \`, a blank in a name as `\ `. Without the toolchain's own files: their folders are in $env:INCLUDE.
      $files = @(([IO.File]::ReadAllText("$part.d") -replace '\\\r?\n', ' ') -split '(?<!\\)\s+' | Select-Object -Skip 1 | ForEach-Object { $_.Replace('\ ', ' ') } | Where-Object { $_ -and $_ -notlike '*\Program Files*' -and $_ -notlike "$part.*" })
      if ($files.Count -lt $lines.Count / 2 -or @($files | Where-Object { -not [IO.File]::Exists($_) }).Count) { throw "the part's list can not be read: $($files.Count) files, the first $($files[0])" }
      # A new header that clang would now find before one of these, in a folder that is looked at earlier: clang does not see it, so these places have to stay empty.
      $before = @(foreach ($file in $files) {
        $full = [IO.Path]::GetFullPath($file)
        for ($i = 1; $i -lt $folders.Count; ++$i) {
          if ($full.StartsWith("$($folders[$i])\", 'OrdinalIgnoreCase')) { foreach ($earlier in $folders[0..($i - 1)]) { $earlier + $full.Substring($folders[$i].Length) } }
        }
      })
      $kept = @(($words -join "`t"), $made_of) + @($files + $before | ForEach-Object { & $as_it_is $_ })  # before the look at the times: a later change is another line at the next call
      # The folders too: a header put in place of another can bring an old write time with it (a hard link of the build cache). A place that was filled while clang ran
      # counts as a change.
      $there = @($files + $before | Where-Object { [IO.File]::Exists($_) })
      $same = -not @($there + @($there | Split-Path | Select-Object -Unique) | Where-Object { [IO.File]::GetLastWriteTimeUtc($_).Ticks -ge $begun }).Count
      if (-not $same) { if ($try -eq 3) { throw 'the headers change while the part is made' }; continue }
      [IO.File]::WriteAllLines("$list.new", $kept)
      [IO.File]::Move("$list.new", $list)
      Get-ChildItem -LiteralPath $folder -Filter "${name}_*" | Where-Object { $_.FullName -notlike "$part.*" } | Remove-Item -Force -ErrorAction SilentlyContinue  # one that a compiler reads now stays until the next time
    }
    foreach ($header in $Changed) { if (@($kept -like "*\$header|*").Count) { "the tree's part holds $header, changed here: this program goes without it" | Out-Host; return } }
    $kept[0].Split("`t")
  } finally {
    $mutex.ReleaseMutex()
    $mutex.Dispose()
  }
}
