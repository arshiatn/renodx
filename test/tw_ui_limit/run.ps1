# The interface's 0..1 limit (tests.cpp: what, the bars), on the graphics card. Three programs' runs: this tree's must pass; the
# planted faults must fail: `dot`, a copy of ui_limit.hpp that leaves the bit off dp3 (the brown shaders), and `list`, a copy of
# Warhammer II's addon.cpp with the first shader of its list taken out.
# -Step build: compiled alone, through the build queue; run: what is built, small shared tickets of the GPU lock (-NoLock: the caller holds it).
# -Dumps: the games' shader dumps. -OutDir: test programs only in the maintainer's excluded folders.
param([string]$OutDir = '', [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools 'testbin\tw_ui_limit' }
$games = Join-Path $repairRoot 'src\games'
$plantedGames = Join-Path $OutDir 'games'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -ne 'run') {
  Write-ChangedText (Join-Path $games 'twattila\ui_limit.hpp') (Join-Path $OutDir 'planted_ui_limit.hpp') 'tokens[at] |= SATURATE;' 'if (opcode != dxbc::OP_DP3) tokens[at] |= SATURATE;'
  $planted = [IO.File]::ReadAllText((Join-Path $OutDir 'planted_ui_limit.hpp'))
  [IO.File]::WriteAllText((Join-Path $OutDir 'planted_ui_limit.hpp'), $planted.Replace('#include "../../', '#include "src/').Replace('#include "./', '#include "src/games/twattila/'))
  foreach ($game in Get-ChildItem -LiteralPath $games -Directory | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'addon.cpp') }) {
    $text = [IO.File]::ReadAllText((Join-Path $game.FullName 'addon.cpp'))
    if (-not $text.Contains('UI_LIMIT_SHADERS = {')) { continue }
    if ($game.Name -eq 'twwarhammer2') {
      $changed = [regex]::new('(?s)(UI_LIMIT_SHADERS = \{.*?\n)\s+0x[0-9A-F]{8},[^\n]*\n').Replace($text, '$1', 1)
      if ($changed -eq $text) { throw 'twwarhammer2\addon.cpp changed: update run.ps1' }
      $text = $changed
    }
    New-Item -ItemType Directory -Force -Path (Join-Path $plantedGames $game.Name) | Out-Null
    [IO.File]::WriteAllText((Join-Path $plantedGames "$($game.Name)\addon.cpp"), $text)
  }
  $external = Join-Path $repairRoot 'external'
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  foreach ($build in 'ui_limit', 'ui_limit_dot') {
    $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations', '-Wno-unused-function',
               "/I$repairRoot", "/I$external\reshade", "/I$external\frozen\include", "/I$external\Detours\include", "/I$external\gtl\include")
    if ($build -eq 'ui_limit_dot') { $flags += "/I$OutDir", '/DUI_LIMIT_HEADER=<planted_ui_limit.hpp>' }
    & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags "$PSScriptRoot\tests.cpp" "/Fe:$build.exe" "/Fo:$build.obj" /link /OPT:REF /OPT:ICF `
      "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "$build did not build" }
  }
}
if ($Step -eq 'build') { return }
$table = Join-Path $PSScriptRoot 'shaders.tsv'
$failed = @()
# Name, program, folder of the addon.cpp files, the exit code and the fault its text must name.
foreach ($run in @(@('this tree', 'ui_limit', $games, 0, '^PASS \(0\)'),
                   @('planted: dot', 'ui_limit_dot', $games, 1, '^FAIL: .*\(sepia\): \d+ values off the game'),
                   @('planted: list', 'ui_limit', $plantedGames, 1, '^FAIL: twwarhammer2: [0-9A-F]{8} is not in its list once'))) {
  "== $($run[0])"
  $text = @(Invoke-OnCard (Join-Path $OutDir "$($run[1]).exe") @($run[2], $table, $Dumps) -Minutes 6 -VramGb 1 -RamGb 1 -NoLock:$NoLock)
  $code = $LASTEXITCODE
  if ($run[3] -eq 0) { $text } else { $text | Where-Object { $_ -match '^FAIL' } | Select-Object -First 8 }
  if ($code -ne $run[3] -or @($text | Where-Object { $_ -match $run[4] }).Count -eq 0) { $failed += "$($run[0]) (exit $code)" }
}
if ($failed.Count -ne 0) { throw "tw_ui_limit failed: $($failed -join '; ')" }
'TW UI LIMIT: PASS (this tree passes, both planted faults are found)'
$global:LASTEXITCODE = 0  # the last program was a planted fault, which ends with 1
