# B-DRY (d_f16_audit_1212 rev 4, section 3; written and run 12-12 14:3x by lane f16f_1212, rvf16s4 S5): rt_light_copy moved onto
# float_grid.hlsli's FloatGridRound must compile to the same code as its own form before (atn-mods b476fd828). The
# twattila shader and its Warhammer III / Pharaoh / Troy wrappers, with the build's flags (fxc /O3 /Gec, NDEBUG,
# __SHADER_TARGET_MAJOR / MINOR), disassembled (/Fc) without comments against the old source's.
# Bar (design rev 4 section 3's, written before any run): identical instructions, except an abs fxc may keep on the max(x, 0) input. CPU only.
# 12-12 15:0x (rvf16s5 S3): the listings are compared line by line in order with their counts, abs modifiers stripped
# from both (the 14:3x form dropped every differing line with an abs or a '|').
# Provenance (12-12 15:0x): the first diff was run by hand at 14:35 before this script and its bar text existed; the
#  bar is the design's (rev 4), and the 15:0x stricter run is the judged one.
# -Base: the commit holding the old source. -CMakeCache: another tree's (its FXC_BIN).
param([string]$Base = 'b476fd828', [string]$CMakeCache = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
         Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($CMakeCache) { $cache = $CMakeCache }
if (-not $cache) { throw 'No CMakeCache.txt: pass -CMakeCache (another tree''s)' }
$fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
$work = Join-Path ([System.IO.Path]::GetTempPath()) "tw_bdry_$PID"
New-Item -ItemType Directory -Force -Path $work | Out-Null
$disassemble = {
  param($source, $output)
  $ErrorActionPreference = 'Continue'
  & $fxc $source /T cs_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /E main /Fc $output 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "Compile failed: $source" }
  # Without comments, blank lines and abs modifiers (|x| -> x, the one difference the bar allows).
  @(Get-Content -LiteralPath $output | Where-Object { $_ -notmatch '^//' -and $_.Trim() -ne '' } | ForEach-Object { $_ -replace '\|([^|]+)\|', '$1' })
}
try {
  $old = Join-Path $work 'old.cs_5_0.hlsl'
  [System.IO.File]::WriteAllText($old, ((& git -C $repairRoot show "${Base}:src/games/twattila/rt_light_copy.cs_5_0.hlsl") -join "`n") + "`n")
  $reference = & $disassemble $old (Join-Path $work 'old.asm')
  $failed = @()
  foreach ($game in 'twattila', 'twwarhammer3', 'twpharaohdynasties', 'twtroy') {
    $new = & $disassemble (Join-Path $repairRoot "src\games\$game\rt_light_copy.cs_5_0.hlsl") (Join-Path $work "$game.asm")
    # The same instructions in the same order (line by line, case-sensitive), and the same count.
    $differing = @(0..([math]::Max($reference.Count, $new.Count) - 1) | Where-Object { -not ($reference[$_] -ceq $new[$_]) })
    "$game`: $($new.Count) lines (before: $($reference.Count)), $($differing.Count) differing (abs modifiers aside)"
    if ($new.Count -ne $reference.Count -or $differing.Count -ne 0) { $failed += $game }
  }
} finally {
  Remove-Item -LiteralPath $work -Recurse -Force
}
if ($failed.Count -ne 0) {
  "FAIL: $($failed -join ', ')"
  exit 1
}
'B-DRY: PASS'
exit 0
