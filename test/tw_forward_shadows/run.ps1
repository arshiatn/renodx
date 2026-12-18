# G1's Patch tests on the game's bytes (tests.cpp; CPU only): W0, every Patch input of every add-on held to the golden
# rows (golden.tsv) of the tree before S2. screen_space_shadows.hpp's Patch / PatchAmbient are copied out of the tree into
# the build folder's ambient_patch.h (the add-on's headers need ReShade's), as test/tw_overlay_reads does.
# -Golden <commit>: golden.tsv from that commit's tree (its Patch, its lists and arguments; git archive, read only). A
# tree with S2 writes its rows with S2's parameter off (W0's "S2 off" bar: those are the tree before S2's), so a new
# Patch caller is goldened after the merge; the Thrones control still holds S2 on against them.
# -Out: the build folder (test programs only in the maintainer's excluded folders).
# -Warp: S2's site check (CPU) and its WARP bars (W1-W4, W2b) on Attila's readers instead of W0 (no GPU lock: WARP);
# -SiteRows: site_rows.tsv (the G1 code lane's gen_forward_census.py: each reader's bytes, site and loaded set, both
# sets); -All: every reader on WARP; -Rows <hash>,<hash>: those rows alone on WARP (a look at a row).
# -Step build: the compile alone (under the build queue); -Step run: the test alone, compiled before (WARP under the GPU
# lock); all (the default): both.
param([string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [string]$Golden = '', [switch]$Warp, [switch]$All,
      [string]$SiteRows = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\g1_code\site_rows.tsv'),
      [string]$Out = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_forward_shadows'),
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Rows = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_forward_shadows'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$sourceRoot = $repairRoot
if ($Golden -ne '') {
  $sourceRoot = Join-Path $Out 'golden_src'
  if (Test-Path -LiteralPath $sourceRoot) { Remove-Item -LiteralPath $sourceRoot -Recurse -Force -Confirm:$false }
  New-Item -ItemType Directory -Force -Path $sourceRoot | Out-Null
  $archive = Join-Path $Out 'golden_src.tar'
  & git -C $repairRoot archive --output=$archive $Golden src/games
  if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
  & (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $sourceRoot
  if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
  Remove-Item -LiteralPath $archive -Force -Confirm:$false
}
$twattila = Join-Path $sourceRoot 'src\games\twattila'
$shadows = [IO.File]::ReadAllText((Join-Path $twattila 'screen_space_shadows.hpp'))
$start = $shadows.IndexOf('inline std::vector<uint8_t> Patch(std::span<const uint8_t> code')
$end = $shadows.IndexOf('struct LightObjects', $start)
if ($start -lt 0 -or $end -lt 0) { throw 'screen_space_shadows.hpp changed: update run.ps1' }
# S2's parameter in the tree's Patch (none before S2).
$endSite = $shadows.Substring($start, 400) -match 'bool end_site'
if ($Step -ne 'run') {
  $slots = ($shadows -split "`r?`n" | Where-Object { $_ -match '^constexpr UINT \w+_SLOT' }) -join "`n"
  $harmonics = ([IO.File]::ReadAllLines((Join-Path $twattila 'light_bounce.hpp')) | Where-Object { $_ -match '^constexpr uint32_t AMBIENT_' }) -join "`n"
  $dxbc = (Join-Path $twattila 'dxbc.hpp') -replace '\\', '/'
  $header = "#pragma once`n#include <format>`n#include `"$dxbc`"`nnamespace twattila::light_bounce {`n$harmonics`n}`n" +
            "namespace ambient_patch {`nusing namespace twattila;`n$slots`n$($shadows.Substring($start, $end - $start))`n}  // namespace ambient_patch`n"
  [IO.File]::WriteAllText((Join-Path $Out 'ambient_patch.h'), $header)
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  $defines = @(if ($endSite) { '/DPATCH_END_SITE' })
  # The compiler's messages into compile.log (its warnings on stderr are no failure; its exit code is).
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 @defines "/I$Out" "$testRoot\tests.cpp" /Fe:forward_shadows.exe /link d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
    ForEach-Object { "$_" } | Out-File (Join-Path $Out 'compile.log') -Encoding utf8
  $compiled = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  if ($compiled -ne 0) {
    Select-String -LiteralPath (Join-Path $Out 'compile.log') -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
    throw 'forward shadows test compile failed (compile.log)'
  }
}
if ($Step -eq 'build') { return }
if (-not (Test-Path -LiteralPath (Join-Path $Out 'forward_shadows.exe'))) { throw "-Step run: no forward_shadows.exe in $Out (-Step build first)" }
if ($Warp) {
  if (-not $endSite) { throw '-Warp: this tree has no S2' }
  & (Join-Path $Out 'forward_shadows.exe') $sourceRoot $Dumps $SiteRows warp $(if ($Rows -ne '') { "rows:$Rows" } elseif ($All) { 'all' } else { 'design' })
} else {
  & (Join-Path $Out 'forward_shadows.exe') $sourceRoot $Dumps (Join-Path $testRoot 'golden.tsv') $(if ($Golden -ne '') { 'golden' } else { 'check' })
}
if ($LASTEXITCODE -ne 0) { throw 'forward shadows test failed' }
