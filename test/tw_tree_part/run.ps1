# The tree's one precompiled part (test\tw_precompiled.ps1, Get-TreePart), on a tree of six small headers in -Out: made once for tests that ask at the same moment, made
# anew after every change of a header that it holds, never a program with the old text; then readers.py: no test asks for it that may not. No card.
# Its compiles are small (.2 GB) and need the build queue as every compile. -Out: the build folder (test programs only in the maintainer's excluded folder).
param([string]$Out = (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_tree_part\$(Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))"), [string]$Include = '', [switch]$NoReaders)
$ErrorActionPreference = 'Stop'
$tree = Join-Path $Out 'tree'
if (Test-Path -LiteralPath $tree) { Remove-Item -Recurse -Force -LiteralPath $tree }
New-Item -ItemType Directory -Force -Path "$tree\test", "$tree\src\games\twattila", "$tree\src\utils", "$tree\inc\embed", "$tree\program" | Out-Null
Copy-Item -LiteralPath "$PSScriptRoot\..\tw_precompiled.ps1" -Destination "$tree\test"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
. "$tree\test\tw_precompiled.ps1"
$game = "$tree\src\games\twattila"
$core = "#pragma once`n#include <cstdio>`n#include <embed/shaders.h>`n#include `"../../utils/near.hpp`"`n#include `"./far.hpp`"`n#if defined(OWN_WORD)`n#include `"./own.hpp`"`n#endif`nnamespace a { inline int Core() { return Near() * 100 + Far() * 10 + SHADERS; } }`n"
[IO.File]::WriteAllText("$game\rt_core.hpp", $core)
[IO.File]::WriteAllText("$game\far.hpp", "#pragma once`n#include `"./deep.hpp`"`ninline int Far() { return Deep(); }`n")
[IO.File]::WriteAllText("$game\deep.hpp", "#pragma once`ninline int Deep() { return 1; }`n")
[IO.File]::WriteAllText("$game\own.hpp", "#pragma once`n#error the part reads what stands under an #if`n")
[IO.File]::WriteAllText("$tree\src\utils\near.hpp", "#pragma once`ninline int Near() { return 1; }`n")
[IO.File]::WriteAllText("$tree\inc\embed\shaders.h", "#pragma once`nconstexpr int SHADERS = 1;`n")
[IO.File]::WriteAllText("$tree\program\main.cpp", "#include `"src/games/twattila/rt_core.hpp`"`nint main() { std::printf(`"%d`", a::Core()); }`n")
$words = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '/I', $tree, '/I', "$tree\inc")
$script:failed = 0
$off = $env:BC_OFF
function Check([string]$Row, [bool]$Good, [string]$Said) { "$(if ($Good) { 'PASS' } else { ++$script:failed; 'FAIL' }) $Row`: $Said" }
# What the program over $Part says: its number, "red: <clang's first line>" for one that does not compile.
# The build tool in clang's place (BC_OFF) would answer from what it kept.
function Say([string[]]$Part, [string[]]$More = @()) {
  $ErrorActionPreference = 'Continue'
  $env:BC_OFF = '1'
  Remove-Item -LiteralPath "$tree\main.exe" -Force -ErrorAction SilentlyContinue
  $said = @(& 'C:\Program Files\LLVM\bin\clang-cl.exe' @words @More @Part "$tree\program\main.cpp" "/Fe$tree\main.exe" "/Fo$tree\main.obj" 2>&1 | ForEach-Object { "$_" })
  $env:BC_OFF = $off
  if ($LASTEXITCODE) { "red: $(@($said -match 'error')[0])" } else { & "$tree\main.exe" }
}
function Name([string[]]$Part) { Split-Path -Leaf (@($Part -like '/Fp*')[0]) }

# Four processes in the same second: one part, the same words for all.
[IO.File]::WriteAllText("$tree\ask.ps1", ". '$tree\test\tw_precompiled.ps1'; while ([DateTime]::UtcNow.Ticks -lt [long]`$args[0]) { Start-Sleep -Milliseconds 5 }; [IO.File]::WriteAllLines(`"$tree\asked_`$(`$args[1]).txt`", [string[]]@(Get-TreePart '$tree\inc'))")
$at = [DateTime]::UtcNow.AddSeconds(4).Ticks
$askers = @(1..4 | ForEach-Object { Start-Process -FilePath "$PSHOME\powershell.exe" -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$tree\ask.ps1`"", $at, $_ -NoNewWindow -PassThru -RedirectStandardOutput "$tree\asker_$_.txt" })
foreach ($asker in $askers) { $null = $asker.Handle; $asker.WaitForExit() }
$answers = @(1..4 | ForEach-Object { [IO.File]::ReadAllText("$tree\asked_$_.txt") })
$parts = @(Get-ChildItem -LiteralPath "$tree\build\tw_part" -Filter '*.pch')
Check 'four ask at once' (@($answers | Select-Object -Unique).Count -eq 1 -and $answers[0] -match '/Yu' -and $parts.Count -eq 1) "$(@($answers | Select-Object -Unique).Count) answer(s), $($parts.Count) part(s)"
$first = @(Get-TreePart "$tree\inc")
Check 'asked again: the same part' ((Name $first) -eq $parts[0].Name) (Name $first)
Check 'a program over it' ((Say $first) -eq '111') (Say $first)
Check 'the same program without it' ((Say @()) -eq '111') (Say @())

# Each kind of change: a new part and the new text; the old part's words then give a red program, not an old one.
$was = $first
foreach ($change in @('a header two steps down', "$game\deep.hpp", 'return 1;', 'return 2;', '121'), @('a header of src\utils', "$tree\src\utils\near.hpp", 'return 1;', 'return 3;', '321'), @('the shaders', "$tree\inc\embed\shaders.h", 'SHADERS = 1;', 'SHADERS = 5;', '325')) {
  $row, $file, $old, $new, $wanted = $change
  [IO.File]::WriteAllText($file, [IO.File]::ReadAllText($file).Replace($old, $new))
  $stale = Say $was
  Check "$row, the part from before" ($stale -like 'red:*has been modified since*') $stale
  $now = @(Get-TreePart "$tree\inc")
  $said = Say $now
  Check $row ($said -eq $wanted -and (Name $now) -ne (Name $was)) "$said, a new part: $((Name $now) -ne (Name $was))"
  $was = $now
}
# As long, and written in the second in which the part's own was: clang can not see it (it holds whole seconds).
$stood = [IO.File]::GetLastWriteTimeUtc("$game\deep.hpp")
[IO.File]::WriteAllText("$game\deep.hpp", [IO.File]::ReadAllText("$game\deep.hpp").Replace('return 2;', 'return 4;'))
[IO.File]::SetLastWriteTimeUtc("$game\deep.hpp", $stood.AddTicks($(if ($stood.Ticks % 10000000 -lt 5000000) { 1000 } else { -1000 })))
$blind = Say $was; $now = @(Get-TreePart "$tree\inc"); $said = Say $now
Check 'a change within one second' ($said -eq '345' -and (Name $now) -ne (Name $was)) "$said; over the part from before clang says: $blind"
$was = $now
[IO.File]::WriteAllText("$game\rt_core.hpp", $core.Replace('#include "./far.hpp"', "#include `"./far.hpp`"`n#include `"./more.hpp`""))
[IO.File]::WriteAllText("$game\more.hpp", "#pragma once`ninline int more = 0;`n")
$now = @(Get-TreePart "$tree\inc")
Check 'rt_core.hpp includes one header more' ((Name $now) -ne (Name $was) -and (Say $now) -eq '345') (Name $now)
$parts = @(Get-ChildItem -LiteralPath "$tree\build\tw_part" -Filter '*.pch')
Check 'the old parts are gone' ($parts.Count -eq 1) "$($parts.Count) part(s), $([math]::Round($parts[0].Length / 1MB, 1)) MB"

# A new header of the same name in a folder that clang looks at earlier: clang does not see it either.
[IO.File]::WriteAllText("$tree\inc\embed\shaders.h", "#pragma once`n#include <embed/one.h>`nconstexpr int SHADERS = ONE;`n")
[IO.File]::WriteAllText("$tree\inc\embed\one.h", "#pragma once`n#define ONE 5`n")
$now = @(Get-TreePart "$tree\inc")
New-Item -ItemType Directory -Path "$tree\embed" | Out-Null
[IO.File]::WriteAllText("$tree\embed\one.h", "#pragma once`n#define ONE 7`n")
$blind = Say $now; $now = @(Get-TreePart "$tree\inc"); $said = Say $now
Check 'a new header that is found first' ($said -eq '347') "$said; over the part from before clang says: $blind"
Check 'asked again beside it: the same part' ((Name @(Get-TreePart "$tree\inc")) -eq (Name $now)) (Name $now)
Remove-Item -LiteralPath "$tree\embed\one.h"
$now = @(Get-TreePart "$tree\inc")
Check 'and gone again' ((Say $now) -eq '345') (Name $now)

# It comes while the part is made, behind clang's look, with an old write time.
$list = @(Get-ChildItem -LiteralPath "$tree\build\tw_part" -Filter '*.txt')[0].FullName
[IO.File]::Delete($list)
$maker = ${function:New-PrecompiledPart}
function New-PrecompiledPart {
  & $maker @args
  if (-not [IO.File]::Exists("$tree\embed\one.h")) { [IO.File]::WriteAllText("$tree\embed\one.h", "#pragma once`n#define ONE 7`n"); [IO.File]::SetLastWriteTimeUtc("$tree\embed\one.h", [DateTime]'2026-01-01') }
}
$now = @(Get-TreePart "$tree\inc"); $said = Say $now
${function:New-PrecompiledPart} = $maker
Check 'it comes while the part is made' ($said -eq '347') $said
Remove-Item -LiteralPath "$tree\embed\one.h"
$now = @(Get-TreePart "$tree\inc")

# A list that a script from before the places wrote into this tree.
$old = @([IO.File]::ReadAllLines($list) | Where-Object { $_ -notlike '*|' })
$old[1] = $old[1].Substring($old[1].IndexOf('|') + 1)
[IO.File]::WriteAllLines($list, $old)
$was = $now; $now = @(Get-TreePart "$tree\inc")
Check 'a list without the places' ((Name $now) -ne (Name $was) -and @([IO.File]::ReadAllLines($list) -like '*\tree\embed\one.h|').Count -eq 1) (Name $now)

# A part of a test's own, made again in the same folder over the same text: the same bytes, so the build tool has its programs from the last run.
$own = @(New-PrecompiledPart '#include <cstdio>' "$tree\own" $words); $bytes = (Get-FileHash -LiteralPath "$tree\own.pch").Hash
Start-Sleep -Milliseconds 1100
$own = @(New-PrecompiledPart '#include <cstdio>' "$tree\own" $words)
Check 'a part of its own made again' ($bytes -eq (Get-FileHash -LiteralPath "$tree\own.pch").Hash) 'the same bytes'

# Its maker dies: the next one makes it.
[IO.File]::WriteAllText("$game\more.hpp", "#pragma once`ninline int more = 1;`n")
$dies = Start-Process -FilePath "$PSHOME\powershell.exe" -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$tree\ask.ps1`"", '0', '5' -NoNewWindow -PassThru -RedirectStandardOutput "$tree\asker_5.txt"
$list = @(Get-ChildItem -LiteralPath "$tree\build\tw_part" -Filter '*.txt')[0].FullName
$until = [DateTime]::UtcNow.AddSeconds(30)
while ([IO.File]::Exists($list) -and [DateTime]::UtcNow -lt $until) { Start-Sleep -Milliseconds 2 }  # it deletes the old list, then makes the part
$dies.Kill(); $dies.WaitForExit()
$left = [IO.File]::Exists($list)
$now = @(Get-TreePart "$tree\inc")
Check 'its maker dies half way' (-not $left -and (Say $now) -eq '345') "a list left behind: $left; $(Name $now)"

# What it can not do is a stop for a caller that says 'Continue' too, not a step over the compile with the exit code from before.
[IO.File]::WriteAllText("$game\more.hpp", "#pragma once`ninline int more = 22;`n")
[IO.File]::WriteAllText("$tree\go_on.ps1", ". '$tree\test\tw_precompiled.ps1'; `$held = [IO.File]::Open('$list', 'Open', 'Read', 'Read'); cmd /c 'exit 0'; `$ErrorActionPreference = 'Continue'; & cmd /c (Get-TreePart '$tree\inc') 'exit 7'; 'went on'; exit 0")
$goes = Start-Process -FilePath "$PSHOME\powershell.exe" -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$tree\go_on.ps1`"" -NoNewWindow -PassThru -RedirectStandardOutput "$tree\go_on.txt" -RedirectStandardError "$tree\go_on_err.txt"
$null = $goes.Handle; $goes.WaitForExit()
Check 'its list is held by another' ($goes.ExitCode -eq 1 -and [IO.File]::ReadAllText("$tree\go_on.txt") -notmatch 'went on') "exit $($goes.ExitCode)"
$now = @(Get-TreePart "$tree\inc")
[IO.File]::Delete((@($now -like '/Fp*')[0]).Substring(3))
$now = @(Get-TreePart "$tree\inc")
Check 'the part deleted, its list there' ((Say $now) -eq '345') (Name $now)

$once = $env:INCLUDE
$env:INCLUDE = "$once;$once"  # as after a second Launch-VsDevShell.ps1: a caller that starts a run.ps1 for each fault
$twice = @(Get-TreePart "$tree\inc")
Check 'the toolchain said twice: the same part' ((Name $twice) -eq (Name $now) -and (Say $twice) -eq '345') (Name $twice)
$env:INCLUDE = $once

# Who goes without it.
Check '-Changed deep.hpp' (@(Get-TreePart "$tree\inc" -Changed 'deep.hpp').Count -eq 0) 'no part for a program that changes a header of it'
Check '-Changed rt_core.hpp' (@(Get-TreePart "$tree\inc" -Changed 'rt_core.hpp').Count -eq $now.Count) 'the part for one that changes another'
$said = Say $now '/DOWN_WORD'
Check 'a macro that the part does not have' ($said -like 'red:*OWN_WORD*') $said
New-Item -ItemType Directory -Path "$tree\front" | Out-Null
Copy-Item -Recurse -LiteralPath "$tree\src" -Destination "$tree\front"
[IO.File]::WriteAllText("$tree\front\src\games\twattila\deep.hpp", "#pragma once`ninline int Deep() { return 9; }`n")
$words = @('/I', "$tree\front") + $words
$said = Say $now
Check 'a whole copy of the tree in front' ($said -like 'red:*redefinition*' -and (Say @()) -eq '395') "$said; without the part $(Say @())"

if (-not $NoReaders) {
  if (-not $Include) { $Include = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..").ProviderPath + '\build\twattila.include' }
  & python -I -X utf8 "$PSScriptRoot\readers.py" --include $Include
  if ($LASTEXITCODE) { ++$script:failed }
}
if ($script:failed) { "TREE PART: $($script:failed) FAILED"; exit 1 }
'TREE PART: PASS'
exit 0
