# Builds renodx_attila64.dll (the 64-bit Attila loader's plugin for the Attila add-on; see main.cpp) into
# build\attila64_plugin (or -Out), with its sha256 beside it (renodx_attila64.dll.sha256, for a64_ab). It is not a CMake
# target (the repository's targets are addons): clang-cl for the Linux calling convention and guaranteed tail calls,
# kernel32 and the synch API set (WaitOnAddress: synchronization.lib, named in node_clears.hpp) only. The player puts
# it into the loader's plugins folder under exactly this name.
# -Test also builds the tests into -TestOut and runs them (patcher_test, tweaks_test, elf_sites_test, game_code_test,
# battle_step_test and node_clears_test with the DLL, battle_core_test, model_lods_test, trampoline_test,
# effect_guard_test, hand_over_test, list_warm_test and sound_guard_test on their own; elf_sites_test, game_code_test
# and the game-file parts of battle_step_test and node_clears_test with -Elf <the game's Linux executable>; without
# it, with a path that cannot be opened, or with the game's address range taken, those are SKIPPED and say so in the
# last line); the exit code is the number of failures. -Bench has game_code_test
# time its code instead of its long runs (every input of the half and of each of the sprite rows' lanes, about 15
# minutes on four threads): a -Bench run is no gate.
param([string]$Out = '', [switch]$Test, [string]$TestOut = '', [string]$Elf = '', [switch]$Bench)
$root = Resolve-Path "$PSScriptRoot\..\..\..\.."
if (-not $Out) { $Out = Join-Path $root "build\attila64_plugin" }
# Relative folders are taken from where the script was started, before any Set-Location.
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
if ($TestOut) { $TestOut = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($TestOut) }
New-Item -ItemType Directory -Force $Out | Out-Null
Set-Location $Out
# Any failed step ends the script with exit 1.
trap { break }
$clang = "C:\Program Files\LLVM\bin\clang-cl.exe"
$flags = @('/nologo', '-std:c++20', '/O2', '/MT', '/EHsc', '/DWIN32', '/D_WINDOWS', '-DNOMINMAX')
# The old DLL and its sidecar go first: a failed build leaves neither and fails the script.
Remove-Item "$Out\renodx_attila64.dll", "$Out\renodx_attila64.dll.sha256" -ErrorAction SilentlyContinue
if (Test-Path "$Out\renodx_attila64.dll") { throw "$Out\renodx_attila64.dll could not be deleted (still loaded?)" }
# /Brepro: no link time in the file; the tree's folder in the asserts' file names becomes "renodx"
# (-fmacro-prefix-map): the same sources give the same sha from any tree, and no build path is in a shipped DLL.
& $clang @flags "/clang:-fmacro-prefix-map=$root=renodx" /LD "$PSScriptRoot\main.cpp" "/Fe$Out\renodx_attila64.dll" `
  /link kernel32.lib /Brepro
if ($LASTEXITCODE -ne 0) { throw "renodx_attila64.dll failed to build (clang-cl exit $LASTEXITCODE)" }
# The tree's folder in neither narrow nor wide text (a wide string at either byte offset).
$dll_bytes = [IO.File]::ReadAllBytes("$Out\renodx_attila64.dll")
$texts = @([Text.Encoding]::UTF8.GetString($dll_bytes), [Text.Encoding]::Unicode.GetString($dll_bytes),
           [Text.Encoding]::Unicode.GetString($dll_bytes, 1, $dll_bytes.Length - 1))
if ($texts | Where-Object { $_.IndexOf("$root", [StringComparison]::OrdinalIgnoreCase) -ge 0 }) {
  Remove-Item "$Out\renodx_attila64.dll"
  throw "renodx_attila64.dll holds the build path $root"
}
# The sidecar a64_ab checks the copied DLL against: "<sha256>  <file name>".
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath "$Out\renodx_attila64.dll").Hash.ToLower()
[IO.File]::WriteAllText("$Out\renodx_attila64.dll.sha256", "$hash  renodx_attila64.dll`n")
if (-not $Test) { exit 0 }

if (-not $TestOut) { throw "-Test needs -TestOut <folder for the test executables>" }
New-Item -ItemType Directory -Force $TestOut | Out-Null
# The tests' intermediate files stay out of the DLL's folder.
Set-Location $TestOut
foreach ($name in @('patcher_test', 'tweaks_test', 'elf_sites_test', 'battle_core_test', 'model_lods_test',
                        'trampoline_test', 'game_code_test', 'effect_guard_test', 'hand_over_test',
                        'list_warm_test', 'sound_guard_test', 'battle_step_test', 'node_clears_test')) {
  Remove-Item "$TestOut\$name.exe" -ErrorAction SilentlyContinue
  # tweaks_test takes the C library as a DLL, as the loader exe does: the frame cap goes through that library's getenv.
  $test_flags = if ($name -eq 'tweaks_test') { $flags -replace '^/MT$', '/MD' } else { $flags }
  # list_warm_test without the optimizer: every load the hook's source asks for is then in the test's code, and one it
  # may not make ends the test even where the optimizer drops it as unused (an empty range's body).
  if ($name -eq 'list_warm_test') { $test_flags = $flags -replace '^/O2$', '/Od' }
  & $clang @test_flags "$PSScriptRoot\tests\$name.cpp" "/Fe$TestOut\$name.exe" /link kernel32.lib
  if ($LASTEXITCODE -ne 0) { throw "$name.exe failed to build (clang-cl exit $LASTEXITCODE)" }
}
# list_warm_test once more with the optimizer, as the DLL is built: its line checks then run on the compiler's own loop.
Remove-Item "$TestOut\list_warm_test_o2.exe" -ErrorAction SilentlyContinue
& $clang @flags "$PSScriptRoot\tests\list_warm_test.cpp" "/Fe$TestOut\list_warm_test_o2.exe" /link kernel32.lib
if ($LASTEXITCODE -ne 0) { throw "list_warm_test_o2.exe failed to build (clang-cl exit $LASTEXITCODE)" }
& "$TestOut\patcher_test.exe" "$Out\renodx_attila64.dll"
$failures = $LASTEXITCODE
# The engine values, the graphics route and the loader's frame cap; it removes the ReShade.ini and the note it wrote.
& "$TestOut\tweaks_test.exe" "$Out\renodx_attila64.dll"
$failures += $LASTEXITCODE
# The battle core's pick tables, and its live cases on this process's own CPU sets.
& "$TestOut\battle_core_test.exe"
$failures += $LASTEXITCODE
# The model LOD table of the grass and campaign tree rows, on fake models.
& "$TestOut\model_lods_test.exe"
$failures += $LASTEXITCODE
# The plugin's own trampoline for a site inside a function, on test beds that hold every register and flag.
& "$TestOut\trampoline_test.exe"
$failures += $LASTEXITCODE
# The parallel effects row: the loader's guards and the walk hook, on fake hooks and a fake effect table.
& "$TestOut\effect_guard_test.exe"
$failures += $LASTEXITCODE
# The hand-over row's 1000-tick line on scripted ticks and step stamps, and its hooks on fake game functions.
& "$TestOut\hand_over_test.exe"
$failures += $LASTEXITCODE
# The list warm row's hook on a fake write task: what it reads, the cache lines it prefetches, the task passed on.
& "$TestOut\list_warm_test.exe"
$failures += $LASTEXITCODE
& "$TestOut\list_warm_test_o2.exe"
$failures += $LASTEXITCODE
# The sound guard row's relay on a fake mix, and its check and step on a fake image at the game's addresses.
& "$TestOut\sound_guard_test.exe"
$failures += $LASTEXITCODE
# The square root step is the game code row's last write and nothing is put back after it (main.cpp): no line behind
# it may refuse that row, or its sites would stay written with the row out.
$main_text = [IO.File]::ReadAllText("$PSScriptRoot\main.cpp")
$sqrt_step = $main_text.IndexOf('// The last write of ROW_GAME_CODE: no later step may refuse the row.')
if ($sqrt_step -lt 0 -or $main_text.IndexOf('rows_refused |= RowBit(ROW_GAME_CODE)', $sqrt_step) -ge 0 `
    -or $main_text.IndexOf('rows_refused |= RowBit(ROW_GAME_CODE)') -lt 0) {
  'FAIL: main.cpp refuses the game code row behind its square root step (or the step''s comment is gone)'
  $failures += 1
}
# The tests on the game file exit with 77 when they did not run (tests\fake_loader.hpp EXIT_SKIPPED).
$elf_results = @()
foreach ($name in @('elf_sites_test', 'game_code_test')) {
  $elf_arguments = if ($Elf) { @("$Out\renodx_attila64.dll", $Elf) } else { @() }
  if ($Bench -and $Elf -and $name -eq 'game_code_test') { $elf_arguments += '-bench' }
  & "$TestOut\$name.exe" @elf_arguments
  $elf_results += if ($LASTEXITCODE -eq 77) { "$name SKIPPED" } else { "$name ran" }
  if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
}
# The battle step row against the game's pair resolver; the same 77 when its game-file part did not run.
& "$TestOut\battle_step_test.exe" "$Out\renodx_attila64.dll" $Elf
$step_result = if ($LASTEXITCODE -eq 77) { 'battle_step_test game file SKIPPED' } else { 'battle_step_test ran' }
if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
# The node clears row against the game's node clear, four processes: the whole test; the DLL after a start whose
# code check does not hold (the DLL starts once per process); a process with too few CPUs for the row's pool,
# the DLL's start in it too; the whole test once more on eight logical CPUs (a pool of two). The same 77 when the
# game-file part did not run; a hung case exits with 124.
$clears_skipped = $false
foreach ($variant in @('', 'stand-down', 'no-pool', 'pool-of-2')) {
  $clears_arguments = @("$Out\renodx_attila64.dll")
  if ($Elf) { $clears_arguments += $Elf }
  if ($Elf -and $variant) { $clears_arguments += $variant }
  # Without the game file there is one process: the others are parts of it.
  if ($variant -and -not $Elf) { continue }
  & "$TestOut\node_clears_test.exe" @clears_arguments
  if ($LASTEXITCODE -eq 77) { $clears_skipped = $true } else { $failures += $LASTEXITCODE }
}
$clears_result = if ($clears_skipped) { 'node_clears_test game file SKIPPED' } else { 'node_clears_test ran' }
"tests: $failures failure(s), $($elf_results -join ', '), $step_result, $clears_result"
exit $failures
