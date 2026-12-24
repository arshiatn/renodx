# Builds renodx_attila64.dll (the 64-bit Attila loader's plugin for the Attila add-on; see main.cpp) into
# build\attila64_plugin (or -Out), with its sha256 beside it (renodx_attila64.dll.sha256, for a64_ab) and its PDB
# (renodx_attila64.pdb; the build fails when the debug options change the DLL outside its debug record's section;
# the PDB of the build before stays in the folder under its GUID, read with llvm-pdbutil beside clang-cl; this script
# deletes none of those copies, old ones are deleted by hand). It is not a CMake
# target (the repository's targets are addons): clang-cl for the Linux calling convention and guaranteed tail calls,
# kernel32 and the synch API set (WaitOnAddress: synchronization.lib, named in node_clears.hpp) only. The player puts
# it into the loader's plugins folder under exactly this name.
# -Test also builds the tests into -TestOut and runs them (patcher_test, tweaks_test, elf_sites_test, game_code_test,
# battle_step_test, node_clears_test and soldier_pool_test with the DLL, battle_core_test, model_lods_test,
# trampoline_test, effect_guard_test, hand_over_test, list_warm_test, unit_copy_test, sound_guard_test, light_id_test,
# camera_cut_test and soldier_id_test on their own, failed_check_test with the DLL and a copy built without failed_check.hpp, its control
# (-TestOut's control folder);
# elf_sites_test, game_code_test, pose_multiply_test, perffix_blocks_test, fatigue_memo_test and the game-file parts of
# battle_step_test, node_clears_test, soldier_pool_test, soldier_runs_test, particle_ahead_test and step_pieces_test
# (no DLL), effect_calls_test, formation_sort_test, steady_shadows_test and soldiers_out_of_view_test (with their forms' part
# always), early_sort_test,
# pack_rows_test, pack_window_test, path_count_test, draw_walk_test and battle_wait_test
# with -Elf <the game's Linux executable>; without it, with a path that cannot be opened, or with the game's address range
# taken, those are SKIPPED and say so in the last line, one failure more when -Elf was given); the exit code is the number
# of failures. -Bench has
# game_code_test time its code instead of its long runs (every input of the half and of each of the sprite rows'
# lanes, about 15 minutes on four threads) and soldier_pool_test time the game's allocator against the pool's
# (about 3 minutes, alone on a quiet PC): a -Bench run is no gate. It also builds the contact bench's exes
# (battle_step_bench*.exe) and runs none of them.
# -WaitCount: a lab build whose log counts how often the main thread's waits get past their pauses (wait_count.hpp), into
# a folder of its own; never a player's DLL.
param([string]$Out = '', [switch]$Test, [string]$TestOut = '', [string]$Elf = '', [switch]$Bench, [switch]$WaitCount)
$root = Resolve-Path "$PSScriptRoot\..\..\..\.."
if (-not $Out) { $Out = Join-Path $root "build\attila64_plugin$(if ($WaitCount) { '_wait_count' })" }
# Relative folders are taken from where the script was started, before any Set-Location.
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
if ($TestOut) { $TestOut = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($TestOut) }
New-Item -ItemType Directory -Force $Out | Out-Null
Set-Location $Out
# Any failed step ends the script with exit 1.
trap { break }
$clang = "C:\Program Files\LLVM\bin\clang-cl.exe"
$flags = @('/nologo', '-std:c++20', '/O2', '/MT', '/EHsc', '/DWIN32', '/D_WINDOWS', '-DNOMINMAX')
if ($WaitCount) { $flags += '-DATTILA64_WAIT_COUNT' }
# The old DLL and its sidecar go first: a failed build leaves neither, nor a PDB, an object file or the reference
# folder (the finally below), and fails the script.
Remove-Item "$Out\renodx_attila64.dll", "$Out\renodx_attila64.dll.sha256" -ErrorAction SilentlyContinue
if (Test-Path "$Out\renodx_attila64.dll") { throw "$Out\renodx_attila64.dll could not be deleted (still loaded?)" }
# The PDB of the build before may be the only symbols of a DLL that ran under a profiler: it is kept under its GUID
# (renodx_attila64_<guid>.pdb; a profile names its module's PDB by that GUID) before this build takes its name.
if (Test-Path "$Out\renodx_attila64.pdb") {
  $old_guid = (& "$(Split-Path $clang)\llvm-pdbutil.exe" dump --summary "$Out\renodx_attila64.pdb" |
    Select-String 'GUID: \{([0-9A-Fa-f-]+)\}').Matches
  if (-not $old_guid) { throw "$Out\renodx_attila64.pdb: no GUID read, so it is not replaced (move it away by hand)" }
  $kept_pdb = "$Out\renodx_attila64_$($old_guid[0].Groups[1].Value.ToLower()).pdb"
  if (-not (Test-Path $kept_pdb)) { Copy-Item "$Out\renodx_attila64.pdb" $kept_pdb }
  Remove-Item "$Out\renodx_attila64.pdb"
}
# /Brepro: no link time in the file; the tree's folder in the asserts' file names becomes "renodx"
# (-fmacro-prefix-map): the same sources give the same sha from any tree, and no build path is in a shipped DLL.
$dll_flags = $flags + @("/clang:-fmacro-prefix-map=$root=renodx", '/LD', "$PSScriptRoot\main.cpp")
# A PE file's bytes, its header's offset and its section table: per section the name, the size and address in memory,
# the place and size in the file, and the table row as text with .cvinfo's two sizes (in memory, in the file) left out.
function Read-PeFile([string]$path) {
  $bytes = [IO.File]::ReadAllBytes($path)
  $header = [BitConverter]::ToInt32($bytes, 0x3c)
  $first_row = $header + 24 + [BitConverter]::ToUInt16($bytes, $header + 20)
  $file = @{ Bytes = $bytes; Header = $header; Sections = @() }
  for ($index = 0; $index -lt [BitConverter]::ToUInt16($bytes, $header + 6); $index++) {
    $row = $first_row + 40 * $index
    $name = [Text.Encoding]::ASCII.GetString($bytes, $row, 8).TrimEnd([char]0)
    $row_bytes = [byte[]]$bytes[$row..($row + 39)]
    if ($name -eq '.cvinfo') { foreach ($size_byte in (8..11 + 16..19)) { $row_bytes[$size_byte] = 0 } }
    $file.Sections += @{
      Name = $name; Size = [BitConverter]::ToUInt32($bytes, $row + 8)
      Address = [BitConverter]::ToUInt32($bytes, $row + 12); FileSize = [BitConverter]::ToUInt32($bytes, $row + 16)
      Place = [BitConverter]::ToUInt32($bytes, $row + 20); Row = [BitConverter]::ToString($row_bytes) }
  }
  $file
}
$dll_checked = $false
try {
  # The DLL with its PDB beside it (renodx_attila64.pdb, for a profile's symbols; it is not shipped). /Z7 and /DEBUG
  # with /OPT:REF /OPT:ICF named (/DEBUG alone turns both off). /nodbgdirmerge: the linker's debug directory (with
  # /Brepro there is one without /DEBUG too) gets a section of its own, .cvinfo, in place of a spot in .rdata in front
  # of other data, so the PDB's record moves nothing the code reaches. The PDB and the DLL's record of it are the same
  # from any tree and folder too: the tree and the working folder as "renodx", no compiler command line in the debug
  # info, a fixed object name (the compiler's own is a random temporary one), the PDB's bare file name in the DLL,
  # and bare output names (the PDB keeps the linker's command line; the working folder is -Out). That is what this
  # machine's builds show; the same-sha promise above is the reference build's only (the DLL holds a hash of its
  # PDB, which also keeps the linker's library folders). The PDB is never shipped and goes into no zip.
  & $clang @dll_flags /Z7 "/clang:-fdebug-prefix-map=$root=renodx" '/clang:-fdebug-compilation-dir=renodx' `
    '/clang:-gno-codeview-command-line' '/Forenodx_attila64.obj' '/Ferenodx_attila64.dll' `
    /link kernel32.lib /Brepro /nodbgdirmerge /DEBUG /OPT:REF /OPT:ICF /PDB:renodx_attila64.pdb `
    /PDBALTPATH:renodx_attila64.pdb /PDBSOURCEPATH:renodx
  if ($LASTEXITCODE -ne 0) { throw "renodx_attila64.dll failed to build (clang-cl exit $LASTEXITCODE)" }
  # The debug options must not change the DLL: the same sources once more without them (the reference build), and
  # the two files compared: the same section table but for .cvinfo's two sizes, and every section but .cvinfo
  # byte-equal (the code, and the data a code-only compare would not see).
  # -Out holds the PDB build: the DLL that is staged and shipped, the one with the CodeView entry. The reference build
  # goes to -Out's ref folder, is for this comparison only and is deleted after it.
  New-Item -ItemType Directory -Force "$Out\ref" | Out-Null
  Set-Location "$Out\ref"
  & $clang @dll_flags "/Fe$Out\ref\renodx_attila64.dll" /link kernel32.lib /Brepro /nodbgdirmerge
  if ($LASTEXITCODE -ne 0) { throw "the DLL without debug options failed to build (clang-cl exit $LASTEXITCODE)" }
  Set-Location $Out
  $with_pdb = Read-PeFile "$Out\renodx_attila64.dll"
  $without_pdb = Read-PeFile "$Out\ref\renodx_attila64.dll"
  # A reference build without a .cvinfo section fails here too. Not coded, because this toolchain's reference has
  # the section: linking the reference with the PDB build's line without /Z7.
  if ((($with_pdb.Sections | ForEach-Object { $_.Row }) -join ' ') `
      -ne (($without_pdb.Sections | ForEach-Object { $_.Row }) -join ' ')) {
    $with_pdb.Sections + $without_pdb.Sections | ForEach-Object { "$($_.Name) $($_.Row)" }
    throw 'the debug options change the section table (the PDB build''s rows, then the reference build''s)'
  }
  # The rows are equal, so each section has one place and size in both files.
  $sha256 = [Security.Cryptography.SHA256]::Create()
  $compared_bytes = 0
  foreach ($section in ($with_pdb.Sections | Where-Object { $_.Name -ne '.cvinfo' })) {
    $compared_bytes += $section.FileSize
    if ([BitConverter]::ToString($sha256.ComputeHash($with_pdb.Bytes, $section.Place, $section.FileSize)) `
        -eq [BitConverter]::ToString($sha256.ComputeHash($without_pdb.Bytes, $section.Place, $section.FileSize))) {
      continue
    }
    for ($offset = 0; $offset -lt $section.FileSize; $offset++) {
      if ($with_pdb.Bytes[$section.Place + $offset] -ne $without_pdb.Bytes[$section.Place + $offset]) {
        throw "the debug options change the DLL at $($section.Name)+0x$($offset.ToString('x'))"
      }
    }
  }
  # The DLL names its PDB: a CodeView entry (type 2) in the debug directory (data directory 6 of a PE32+ header), whose
  # record is RSDS, the PDB's GUID and age, and the PDB's bare file name.
  $debug_address = [BitConverter]::ToUInt32($with_pdb.Bytes, $with_pdb.Header + 24 + 112 + 8 * 6)
  $debug_bytes = [BitConverter]::ToUInt32($with_pdb.Bytes, $with_pdb.Header + 24 + 112 + 8 * 6 + 4)
  $debug_section = $with_pdb.Sections |
    Where-Object { $debug_address -ge $_.Address -and $debug_address -lt $_.Address + $_.Size }
  $pdb_record = -1
  for ($entry = 0; $debug_section -and $entry -lt $debug_bytes; $entry += 28) {
    $row = $debug_section.Place + ($debug_address - $debug_section.Address) + $entry
    $record = [BitConverter]::ToUInt32($with_pdb.Bytes, $row + 24)
    $record_end = $record + [BitConverter]::ToUInt32($with_pdb.Bytes, $row + 16)
    if ([BitConverter]::ToUInt32($with_pdb.Bytes, $row + 12) -eq 2 `
        -and [Text.Encoding]::ASCII.GetString($with_pdb.Bytes, $record, 4) -eq 'RSDS' `
        -and [Text.Encoding]::ASCII.GetString($with_pdb.Bytes, $record + 24, $record_end - $record - 24) `
             -eq "renodx_attila64.pdb`0") {
      $pdb_record = $record
    }
  }
  if ($pdb_record -lt 0 -or -not (Test-Path "$Out\renodx_attila64.pdb")) {
    throw 'renodx_attila64.dll has no CodeView entry that names renodx_attila64.pdb, or the PDB is not there'
  }
  # The tree's folder in neither narrow nor wide text (a wide string at either byte offset).
  $texts = @([Text.Encoding]::UTF8.GetString($with_pdb.Bytes), [Text.Encoding]::Unicode.GetString($with_pdb.Bytes),
             [Text.Encoding]::Unicode.GetString($with_pdb.Bytes, 1, $with_pdb.Bytes.Length - 1))
  if ($texts | Where-Object { $_.IndexOf("$root", [StringComparison]::OrdinalIgnoreCase) -ge 0 }) {
    throw "renodx_attila64.dll holds the build path $root"
  }
  $code = $with_pdb.Sections | Where-Object { $_.Name -eq '.text' }
  "code unchanged by the debug options: $($code.Size) bytes of .text byte-equal, section table equal but for " +
    ".cvinfo's sizes; every section but .cvinfo byte-equal ($compared_bytes bytes)"
  'pdb sha256 ' + (Get-FileHash -Algorithm SHA256 -LiteralPath "$Out\renodx_attila64.pdb").Hash.ToLower()
  # What a profile's module record and the batch's staging name the PDB by.
  'pdb guid ' + ([Guid]::new([byte[]]$with_pdb.Bytes[($pdb_record + 4)..($pdb_record + 19)])).ToString('B').ToUpper() +
    ' age ' + [BitConverter]::ToUInt32($with_pdb.Bytes, $pdb_record + 20)
  'reference dll sha256 ' + (Get-FileHash -Algorithm SHA256 -LiteralPath "$Out\ref\renodx_attila64.dll").Hash.ToLower()
  '.text sha256 ' + [BitConverter]::ToString($sha256.ComputeHash($with_pdb.Bytes, $code.Place, $code.Size)).Replace(
    '-', '').ToLower()
  $dll_checked = $true
} finally {
  # On every way out: the reference folder and the object file (it holds the debug info) go; a build that failed one
  # of the checks above leaves no DLL and no PDB either. The working folder first: a folder in use cannot be deleted.
  Set-Location $Out
  Remove-Item -Recurse -Force "$Out\ref" -ErrorAction SilentlyContinue
  Remove-Item "$Out\renodx_attila64.obj" -ErrorAction SilentlyContinue
  if (-not $dll_checked) {
    Remove-Item "$Out\renodx_attila64.dll", "$Out\renodx_attila64.pdb" -ErrorAction SilentlyContinue
    # A file that could not be deleted (still loaded?) is a DLL or PDB that failed a check: say so, loudly.
    foreach ($left in @("$Out\renodx_attila64.dll", "$Out\renodx_attila64.pdb")) {
      if (Test-Path $left) { Write-Host "FAILED BUILD LEFT IN PLACE, DO NOT USE: $left could not be deleted" }
    }
  }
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
                        'trampoline_test', 'game_code_test', 'los_lanes_test', 'pose_multiply_test', 'effect_guard_test', 'hand_over_test',
                        'list_warm_test', 'unit_copy_test', 'soldier_runs_test', 'sound_guard_test', 'light_id_test', 'camera_cut_test', 'soldier_id_test',
                        'particle_ahead_test', 'effect_calls_test', 'formation_sort_test', 'steady_shadows_test', 'soldiers_out_of_view_test', 'early_sort_test', 'pack_rows_test', 'pack_window_test', 'path_count_test',
                        'draw_walk_test', 'battle_wait_test', 'step_pieces_test', 'battle_step_test',
                        'node_clears_test',
                        'fatigue_memo_test', 'soldier_pool_test', 'perffix_blocks_test', 'failed_check_test')) {
  Remove-Item "$TestOut\$name.exe" -ErrorAction SilentlyContinue
  # tweaks_test takes the C library as a DLL, as the loader exe does: the frame cap goes through that library's getenv.
  $test_flags = if ($name -eq 'tweaks_test') { $flags -replace '^/MT$', '/MD' } else { $flags }
  # list_warm_test without the optimizer: every load the hook's source asks for is then in the test's code, and one it
  # may not make ends the test even where the optimizer drops it as unused (an empty range's body).
  # unit_copy_test the same: a load of a pointer its task may not follow is then in the test's code.
  if ($name -in @('list_warm_test', 'unit_copy_test')) { $test_flags = $flags -replace '^/O2$', '/Od' }
  & $clang @test_flags "$PSScriptRoot\tests\$name.cpp" "/Fe$TestOut\$name.exe" /link kernel32.lib
  if ($LASTEXITCODE -ne 0) { throw "$name.exe failed to build (clang-cl exit $LASTEXITCODE)" }
}
# list_warm_test once more with the optimizer, as the DLL is built: its line checks then run on the compiler's own loop.
# unit_copy_test too: its byte checks then run on the copies the compiler expanded.
foreach ($name in @('list_warm_test', 'unit_copy_test')) {
  Remove-Item "$TestOut\${name}_o2.exe" -ErrorAction SilentlyContinue
  & $clang @flags "$PSScriptRoot\tests\$name.cpp" "/Fe$TestOut\${name}_o2.exe" /link kernel32.lib
  if ($LASTEXITCODE -ne 0) { throw "${name}_o2.exe failed to build (clang-cl exit $LASTEXITCODE)" }
}
# failed_check_test's control: the DLL with the C library's own assert and ends (CONTROL_CHECK_BOX), its PDB beside it.
New-Item -ItemType Directory -Force "$TestOut\control" | Out-Null
& $clang @flags /LD /Z7 '-DCONTROL_CHECK_BOX' "$PSScriptRoot\main.cpp" "/Fo$TestOut\control\renodx_attila64.obj" `
  "/Fe$TestOut\control\renodx_attila64.dll" /link kernel32.lib /DEBUG /OPT:REF /OPT:ICF
if ($LASTEXITCODE -ne 0) { throw "failed_check_test's control DLL failed to build (clang-cl exit $LASTEXITCODE)" }
# -Bench: the contact bench's exes too (battle_step_test.cpp built with CONTACT_BENCH), with the DLL's flags: the screen
# pass's (distances and parts at run time), then one per confirm cell (the shipped distances; the cell's parts, C3 the
# parts that ship). None is run here: the bench's runner times them alone on a quiet PC.
if ($Bench) {
  foreach ($cell in @(@('', '-DCONTACT_BENCH_KNOBS'), @('_C0', '-DCONTACT_BENCH_PARTS=0'),
                      @('_C1', '-DCONTACT_BENCH_PARTS=1'), @('_C2a', '-DCONTACT_BENCH_PARTS=2'),
                      @('_C2b', '-DCONTACT_BENCH_PARTS=4'), @('_C3', '-DCONTACT_BENCH_PARTS=7'))) {
    $bench_exe = "$TestOut\battle_step_bench$($cell[0]).exe"
    Remove-Item $bench_exe -ErrorAction SilentlyContinue
    & $clang @flags '-DCONTACT_BENCH' $cell[1] "$PSScriptRoot\tests\battle_step_test.cpp" "/Fe$bench_exe" /link kernel32.lib
    if ($LASTEXITCODE -ne 0) { throw "$bench_exe failed to build (clang-cl exit $LASTEXITCODE)" }
  }
  # The soldier pack's, as it ships and with read prefetches for the words that are written.
  foreach ($cell in @(@('', '-DPACK_ROWS_BENCH'), @('_read', '-DPACK_ROWS_READ_PREFETCH'))) {
    $bench_exe = "$TestOut\pack_rows_bench$($cell[0]).exe"
    Remove-Item $bench_exe -ErrorAction SilentlyContinue
    & $clang @flags $cell[1] "$PSScriptRoot\tests\pack_rows_bench.cpp" "/Fe$bench_exe" /link kernel32.lib
    if ($LASTEXITCODE -ne 0) { throw "$bench_exe failed to build (clang-cl exit $LASTEXITCODE)" }
  }
}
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
# The unit copy row's two hooks on fake write tasks: the ring bytes against the game's loop, the tasks passed on, the
# look-ahead prefetch and the test key's checked tasks.
& "$TestOut\unit_copy_test.exe"
$failures += $LASTEXITCODE
& "$TestOut\unit_copy_test_o2.exe"
$failures += $LASTEXITCODE
# The sound guard row's relay on a fake mix, and its check and step on a fake image at the game's addresses.
& "$TestOut\sound_guard_test.exe"
$failures += $LASTEXITCODE
# The light identity row's four hooks on fake submits, and its test arm's window file in -TestOut.
& "$TestOut\light_id_test.exe"
$failures += $LASTEXITCODE
# The camera cut row's hook on made-up camera changes: an event in each frame that jumps, in no other.
& "$TestOut\camera_cut_test.exe"
$failures += $LASTEXITCODE
# The soldier identity row's two hooks and its hand-over around a stand-in for the game's parallel loop (10,000
# soldiers, 16 threads, 600 frames), its key on the CPU against its key in a shader (graphics card), and its test arm's file in
# -TestOut.
& "$TestOut\soldier_id_test.exe"
$failures += $LASTEXITCODE
# A failed check of the DLL's and its C library's ends: the log line, the dump, the exit code, the end in time and no
# window, in child processes on a desktop of the test's own; the control's box is seen there, never on the screen.
& "$TestOut\failed_check_test.exe" "$Out\renodx_attila64.dll" "$TestOut\control\renodx_attila64.dll"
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
# memo-last-taker: the fatigue memo's step is the last taker of the loader's page in init (main.cpp: a full page then
# costs only the memo, and its on line's bytes left are the page's). From the step's comment to the block's READY
# store: its own hook call (through any pointer to the loader's table) and no other request, no module's Install. A
# step that lands in front of the comment keeps this true. fatigue_memo_test's count of the requests ahead of the
# memo is the second guard: a taker behind the step fails its loader-page cases.
$memo_step = $main_text.IndexOf('// The fatigue memo (fatigue_memo.hpp), a piece of its own behind the game code row')
$memo_end = if ($memo_step -ge 0) { $main_text.IndexOf('block.status.store(STATUS_READY', $memo_step) } else { -1 }
$memo_text = if ($memo_end -ge 0) { $main_text.Substring($memo_step, $memo_end - $memo_step) } else { '' }
if ($memo_end -lt 0 -or ([regex]::Matches($memo_text, '->hook\(')).Count -ne 1 `
    -or $memo_text -match 'code_near_game\(|Install\(') {
  'FAIL: memo-last-taker: main.cpp takes loader memory behind the fatigue memo''s step (or the step''s comment is gone)'
  $failures += 1
}
# The tests on the game file exit with 77 when they did not run (tests\fake_loader.hpp EXIT_SKIPPED).
$elf_results = @()
foreach ($name in @('elf_sites_test', 'game_code_test', 'los_lanes_test', 'pose_multiply_test', 'fatigue_memo_test',
                    'perffix_blocks_test')) {
  $elf_arguments = if ($Elf) { @("$Out\renodx_attila64.dll", $Elf) } else { @() }
  if ($Bench -and $Elf -and $name -eq 'game_code_test') { $elf_arguments += '-bench' }
  & "$TestOut\$name.exe" @elf_arguments
  $elf_results += if ($LASTEXITCODE -eq 77) { "$name SKIPPED" } else { "$name ran" }
  if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
}
# The soldier runs row on the game's own two draw loops: random chunks once as the game runs them and once through the
# hooks, on up to 13 threads; the same 77. (@() around the whole if: an if's one-element array comes out as the text
# itself, which @runs_arguments would pass letter by letter.)
$runs_arguments = @(if ($Elf) { $Elf })
& "$TestOut\soldier_runs_test.exe" @runs_arguments
$elf_results += if ($LASTEXITCODE -eq 77) { 'soldier_runs_test game file SKIPPED' } else { 'soldier_runs_test ran' }
if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
# The particle sums counted ahead against the game's own sum, on made-up effects, with the thread held back, two closers
# and busy threads beside it; the same 77.
& "$TestOut\particle_ahead_test.exe" @runs_arguments
$elf_results += if ($LASTEXITCODE -eq 77) { 'particle_ahead_test SKIPPED' } else { 'particle_ahead_test ran' }
if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
# The effect update's two calls on the game's own walk, updates, particle maker and add, with 14 threads; then the DLL's
# start by key and by what differs in the game (its VARIANTS), once per process; the same 77.
$calls_skipped = $false
foreach ($variant in @('', 'on', 'keys-on', 'keys-0', 'add-0', 'limit-0', 'limit-0-times', 'limit-2', 'limit-most',
                       'limit-1', 'limit-past', 'limit-minus', 'add-minus', 'row-off', 'add-foreign', 'add-window',
                       'add-code', 'add-reader', 'add-word', 'type-foreign', 'type-code', 'add-late', 'type-late', 'sites-late')) {
  if ($variant -and -not $Elf) { continue }
  $call_arguments = @(if ($Elf) { $Elf })
  if ($variant) { $call_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  & "$TestOut\effect_calls_test.exe" @call_arguments
  if ($LASTEXITCODE -eq 77) { $calls_skipped = $true } else { $failures += $LASTEXITCODE }
}
$elf_results += if ($calls_skipped) { 'effect_calls_test SKIPPED' } else { 'effect_calls_test ran' }
# The formation sort against the game's own function on random units, then the DLL's start with the row's value key, once
# per process: without it, the check mode, 0, and a byte of the game's swap step changed between init and the start.
if ($Elf) {
  foreach ($variant in @('', 'on', 'check', 'key-0', 'foreign')) {
    $sort_arguments = @($Elf)
    if ($variant) { $sort_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
    & "$TestOut\formation_sort_test.exe" @sort_arguments
    if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
    if ($LASTEXITCODE -eq 77) {
      $elf_results += "$("formation_sort_test $variant".Trim()) SKIPPED"
    } elseif (-not $variant) {
      $elf_results += 'formation_sort_test ran'
    }
  }
} else { $elf_results += 'formation_sort_test SKIPPED' }
# The steady sun shadow maps: the form alone, then a caster's shadow length by the game's own loop, then with the game's own per-frame function of its shadow view, then the DLL
# once per case of the keys, files and code its start can find (the test's DLL_CASES).
$steady_skipped = $false
foreach ($variant in @('', 'first-start', 'first-start-rays', 'no-addon', 'zero-steady', 'zero-not-steady', 'size-1', 'size-2',
                       'size-game', 'size-past', 'not-dx11', 'row-off', 'code', 'site', 'code-late', 'loader-refresh', 'widths', 'length-code', 'length-site')) {
  if ($variant -and -not $Elf) { continue }
  $steady_arguments = @(if ($Elf) { $Elf })
  if ($variant) { $steady_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  & "$TestOut\steady_shadows_test.exe" @steady_arguments
  if ($LASTEXITCODE -eq 77) { $steady_skipped = $true } else { $failures += $LASTEXITCODE }
}
$elf_results += if ($steady_skipped) { 'steady_shadows_test game file SKIPPED' } else { 'steady_shadows_test ran' }
# Soldiers Out of View: how the reach shrinks and grows, then the game's own question on made soldiers, then the DLL once per
# case (the test's DLL_CASES).
$soldiers_skipped = $false
foreach ($variant in @('', 'on', 'row-off', 'code', 'site', 'fade-site', 'code-late')) {
  if ($variant -and -not $Elf) { continue }
  $soldiers_arguments = @(if ($Elf) { $Elf })
  if ($variant) { $soldiers_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  & "$TestOut\soldiers_out_of_view_test.exe" @soldiers_arguments
  if ($LASTEXITCODE -eq 77) { $soldiers_skipped = $true } else { $failures += $LASTEXITCODE }
}
$elf_results += if ($soldiers_skipped) { 'soldiers_out_of_view_test game file SKIPPED' } else { 'soldiers_out_of_view_test ran' }
# The early soldier sort on the game's own pass, node update, join, reset, free and sort, on made-up soldiers: the
# hooks alone, then the DLL once per case of its key, its code checks and its hooks; the same 77.
$early_skipped = $false
foreach ($variant in @('', 'on', 'no-key', 'check', 'off', 'code', 'late', 'site', 'hook', 'row')) {
  $early_arguments = @(if ($Elf) { $Elf })
  if ($variant -and -not $Elf) { continue }
  if ($variant) { $early_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  & "$TestOut\early_sort_test.exe" @early_arguments
  if ($LASTEXITCODE -eq 77) { $early_skipped = $true } else { $failures += $LASTEXITCODE }
}
$elf_results += if ($early_skipped) { 'early_sort_test SKIPPED' } else { 'early_sort_test ran' }
# The soldier pack against the game's own function on random soldiers (without the game file against a copy of its loop,
# exit 77), then the DLL's start with the row's key, once per process: on without the node clears row and with it, without
# a key, the check mode, without the game code row, a foreign byte in the game's record push, and the key at 0.
foreach ($variant in @('', 'on', 'both', 'no-key', 'check', 'plain', 'foreign', 'key-0')) {
  $pack_arguments = @(if ($Elf) { $Elf })
  if ($variant) { $pack_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  if ($variant -and -not $Elf) { continue }
  & "$TestOut\pack_rows_test.exe" @pack_arguments
  if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
  if (-not $variant -or $LASTEXITCODE -eq 77) {
    $elf_results += if ($LASTEXITCODE -eq 77) { "$("pack_rows_test $variant".Trim()) game file SKIPPED" } else { 'pack_rows_test ran' }
  }
}
# The drawn lists, the flagged pack, the refused texture and the picking lists on the game's own code, then the DLL's
# start, once per process: without a key, each of the two keys at 0, the pack's hook refused, the view draw's hook out,
# and the pack's code changed between init and the start; then every mix of the two keys with each part of the plugin out,
# each in a process of its own with a time limit.
foreach ($variant in @('', 'on', 'drawn-0', 'picking-0', 'row-out', 'pass-out', 'changed', 'mixes')) {
  $window_arguments = @(if ($Elf) { $Elf })
  if ($variant) { $window_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  if ($variant -and -not $Elf) { continue }
  & "$TestOut\pack_window_test.exe" @window_arguments
  if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
  if (-not $variant -or $LASTEXITCODE -eq 77) {
    $elf_results += if ($LASTEXITCODE -eq 77) { "$("pack_window_test $variant".Trim()) SKIPPED" } else { 'pack_window_test ran' }
  }
}
# The path count against the game's own search on made-up maps (without the game file its counts alone, exit 77), then the
# DLL's start and one End Turn, once per process: with the test key, without it, and with a foreign byte in the code.
foreach ($variant in @('', 'on', 'off', 'foreign')) {
  $count_arguments = @(if ($Elf) { $Elf })
  if ($variant) { $count_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  if ($variant -and -not $Elf) { continue }
  & "$TestOut\path_count_test.exe" @count_arguments
  if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
  if (-not $variant -or $LASTEXITCODE -eq 77) {
    $elf_results += if ($LASTEXITCODE -eq 77) { "$("path_count_test $variant".Trim()) game file SKIPPED" } else { 'path_count_test ran' }
  }
}
# The soldier walk's prefetch stub and the part copy's stub against the game's own code, then the DLL's placement of both,
# a process per case; the same 77.
$walk_skipped = $false
foreach ($variant in @('', 'on', 'off', 'no-key', 'plain', 'no-avx', 'loop-changed', 'copy-changed', 'site-taken')) {
  $walk_arguments = @(if ($Elf) { $Elf })
  if ($Elf -and $variant) { $walk_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  if ($variant -and -not $Elf) { continue }
  & "$TestOut\draw_walk_test.exe" @walk_arguments
  if ($LASTEXITCODE -eq 77) { $walk_skipped = $true } else { $failures += $LASTEXITCODE }
}
$elf_results += if ($walk_skipped) { 'draw_walk_test SKIPPED' } else { 'draw_walk_test ran' }
# The barricade search's stub and the three early fetches against the game's own code, then the DLL's placement of them, a
# process per case; the same 77.
$wait_skipped = $false
foreach ($variant in @('', 'on', 'off', 'no-key', 'changed', 'site-taken')) {
  if ($variant -and -not $Elf) { continue }
  $wait_arguments = @(if ($Elf) { $Elf })
  if ($variant) { $wait_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  & "$TestOut\battle_wait_test.exe" @wait_arguments
  if ($LASTEXITCODE -eq 77) { $wait_skipped = $true } else { $failures += $LASTEXITCODE }
}
$elf_results += if ($wait_skipped) { 'battle_wait_test SKIPPED' } else { 'battle_wait_test ran' }
# The step pieces row on the game's own task queue, wait loop and task threads, then the DLL's start with the row's keys, a
# process per case; the same 77 when a game-file part did not run.
$pieces_skipped = $false
foreach ($variant in @('', 'on', 'none', 'key-0', 'out', 'check', 'changed', 'hooked', 'start')) {
  if ($variant -and -not $Elf) { continue }
  $pieces_arguments = @(if ($Elf) { $Elf })
  if ($variant) { $pieces_arguments += @('dll', "$Out\renodx_attila64.dll", $variant) }
  & "$TestOut\step_pieces_test.exe" @pieces_arguments
  if ($LASTEXITCODE -eq 77) { $pieces_skipped = $true } else { $failures += $LASTEXITCODE }
}
$elf_results += if ($pieces_skipped) { 'step_pieces_test game file SKIPPED' } else { 'step_pieces_test ran' }
# The battle step row against the game's pair resolver; the same 77 when its game-file part did not run.
& "$TestOut\battle_step_test.exe" "$Out\renodx_attila64.dll" $Elf
$step_result = if ($LASTEXITCODE -eq 77) { 'battle_step_test game file SKIPPED' } else { 'battle_step_test ran' }
if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
# The node clears row against the game's node clear, five processes: the whole test; the DLL after a start whose
# code check does not hold (the DLL starts once per process); a process with too few CPUs for the row's pool,
# the DLL's start in it too; the whole test once more on eight logical CPUs (a pool of two); the DLL's start with the
# add-on's value key ParallelNodeClears=0. The same 77 when the game-file part did not run; a hung case exits with 124.
$clears_skipped = $false
foreach ($variant in @('', 'stand-down', 'no-pool', 'pool-of-2', 'key-0')) {
  $clears_arguments = @("$Out\renodx_attila64.dll")
  if ($Elf) { $clears_arguments += $Elf }
  if ($Elf -and $variant) { $clears_arguments += $variant }
  # Without the game file there is one process: the others are parts of it.
  if ($variant -and -not $Elf) { continue }
  & "$TestOut\node_clears_test.exe" @clears_arguments
  if ($LASTEXITCODE -eq 77) { $clears_skipped = $true } else { $failures += $LASTEXITCODE }
}
$clears_result = if ($clears_skipped) { 'node_clears_test game file SKIPPED' } else { 'node_clears_test ran' }
# The soldier pool, the scenery pool and the vegetation pool against the game's allocators of soldier, rigid, decal
# and vegetation draw items; the same 77 when its game-file part did not run, 124 for a hung case. With -Bench its
# timing arms run instead of its cases. Its DLL copies (one per case, dll_cases) are deleted after the run.
$pool_arguments = @("$Out\renodx_attila64.dll")
if ($Elf) { $pool_arguments += $Elf }
if ($Bench) { $pool_arguments += '-bench' }
& "$TestOut\soldier_pool_test.exe" @pool_arguments
$pool_result = if ($LASTEXITCODE -eq 77) { 'soldier_pool_test game file SKIPPED' } else { 'soldier_pool_test ran' }
if ($LASTEXITCODE -ne 77) { $failures += $LASTEXITCODE }
Remove-Item -Recurse -Force "$TestOut\dll_cases" -ErrorAction SilentlyContinue
# Asked to run on the game file and not run is no pass.
if ($Elf -and "$elf_results $step_result $clears_result $pool_result" -match 'SKIPPED') { $failures += 1 }
"tests: $failures failure(s), $($elf_results -join ', '), $step_result, $clears_result, $pool_result"
exit $failures
