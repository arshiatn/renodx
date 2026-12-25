# Screen-space shadows' extended march on the graphics card (tests.cpp: byte proofs against older shaders) with Attila's addon's shaders (build32\twattila.include: build
# renodx-twattila.addon32 first; amd64: build\twattila.include, addon64). First the shader bytes: the plain passes and Shogun 2's own Bend passes compiled from
# this tree and from fc24dbce (the last commit before round v42's phase D) with the build's flags must be the same, but
# sss_setup (its dispatch list moved into sss_dispatch.hlsli), whose output case 1 compares with fc24dbce's.
# Run as x86 and amd64; -Time times the rows at 4K instead of the cases (--time-only). -BlockSkipGpu: the block skip's times alone
# on the hardware GPU at 4K (this tree's Bend passes without the skips against them as shipped); it needs the gate id
# (-Gate). Both run under an exclusive ticket of tools/tw's GPU lock (the gate id, if any, in its note; the cases
# alone a shared one, tw_run_on_card.ps1's; -NoLock: the caller holds it). -GpuCases (amd64): the GPU cases alone on the hardware GPU at 4K (case 16, R-621's one writer a pixel;
# case 14's 4K form) under a shared ticket, with case 16's builds (r621_cso). -NearLight (amd64): case 17 alone (what casts
# near the sun's screen point: the far plane, NearLightShare) the same way, with its builds (near_cso, rebuilt planted faults
# among them); -Rim (amd64): case 19 alone (pixels without a ray, the dispatch list's builds list1_ to list3_); -WritesDiagnosis (amd64): case 14's 4K writes per word on 4 of its cases;
# -BlockSkip4K (amd64): case 14's 4K forms alone, the same way. -BlockSkipBefore4K (amd64): case 14 alone
# at 4K against 50ba8be34's, the same way.
# -OwnerGpu: R-621's speed gate alone (exclusive, -Gate): df50b413d's Bend forms (base_) against this tree's default
# (own_) and Precise (prc_). -Folder: a suffix for the build folder (a run beside another one's);
# -NotAfter HH:mm: no GPU start after then. -LightForms (amd64): case 18 alone (R-817 X0a: the torch light forms through
# OnLightDraw against the march before them, the cull field, the mutants) the same way as -GpuCases, with its builds
# (light_cso). -LightFormsTime (amd64): R-817 Step A's times (--light-forms-time) on case 18's builds, exclusive (-Gate);
# with -Shares R-861's untimed shares instead (--light-forms-time --shares).
# -DryRun: everything before the run (builds, proofs, case 15's old outputs, picks, rows), then its arguments and its row count.
# RENODX_TW_TEST_STEP=build: the builds and proofs alone, nothing on the card.
# R-834 (d_trim_r834_1206.md b.4): -BlockSkipGpu first runs --block-skip-picks (a shared ticket): every row's
# BendShader picks on the two sides, compared pointer by pointer (t2_picks.txt in the build folder); -BlockSkipPicks:
# that alone. Both write t2_bytes.tsv (HEAD, the timed passes' e2_cso bytes, the arch build's embeds the test includes;
# t2_includes.txt). -TrimRows (off by default; only with -BlockSkipGpu): the timed run takes only the rows
# t2_judge_1206.py's 'rows' mode lists from t2_picks.txt (--rows t2_rows.txt); any doubt there: all rows.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [switch]$Time, [switch]$BlockSkipGpu, [switch]$GpuCases, [switch]$NearLight, [switch]$Rim,
      [switch]$WritesDiagnosis, [switch]$BlockSkip4K, [switch]$LightForms, [switch]$LightFormsTime, [switch]$BlockSkipBefore4K, [switch]$OwnerGpu,
      [switch]$BlockSkipPicks, [switch]$TrimRows, [switch]$Shares, [switch]$DryRun, [string]$Gate = '', [string]$Folder = '', [string]$NotAfter = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
if (($BlockSkipGpu -or $OwnerGpu -or $LightFormsTime) -and $Gate -eq '') { throw '-BlockSkipGpu, -OwnerGpu and -LightFormsTime time on the hardware GPU: give the gate id (-Gate)' }
if ($LightFormsTime -and $Architecture -ne 'amd64') { throw '-LightFormsTime: amd64' }
if ($Shares -and -not $LightFormsTime) { throw '-Shares picks -LightFormsTime''s rows: give -LightFormsTime' }
if ($TrimRows -and -not $BlockSkipGpu) { throw '-TrimRows trims -BlockSkipGpu''s rows: give -BlockSkipGpu' }
$gpuTests = $GpuCases -or $NearLight -or $Rim -or $WritesDiagnosis -or $BlockSkip4K -or $LightForms -or $BlockSkipBefore4K
if ($gpuTests -and $Architecture -ne 'amd64') { throw '-GpuCases, -NearLight, -Rim, -WritesDiagnosis, -BlockSkip4K, -LightForms and -BlockSkipBefore4K read 4K maps: amd64' }
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_screen_space_shadows'
$testBuild = Join-Path $repairRoot "build\tw_screen_space_shadows_test_$Architecture$Folder"
$archBuild = Join-Path $repairRoot $(if ($Architecture -eq 'x86') { 'build32' } else { 'build' })  # this arch's build (R-910)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

$fxc = (Select-String -LiteralPath (Join-Path $archBuild 'CMakeCache.txt') -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
$before = Join-Path $testBuild 'before'
if (Test-Path -LiteralPath $before) { Remove-Item -LiteralPath $before -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $before | Out-Null
$archive = Join-Path $testBuild 'before.tar'
& git -C $repairRoot archive --output=$archive fc24dbce src/games/twattila src/games/twshogun2completeedition src/shaders
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $before
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
$shaders = @('twattila\sss_bend.cs_5_0', 'twattila\sss_setup.cs_5_0', 'twattila\sss_blur.cs_5_0', 'twattila\sss_depth.cs_5_0',
             'twattila\sss_depth_ms.cs_5_0', 'twattila\sss_debug.cs_5_0', 'twshogun2completeedition\shaders\sss00_0x34ECD06E.cs_5_0',
             'twshogun2completeedition\shaders\sss01_0x1B529672.cs_5_0', 'twshogun2completeedition\shaders\sss02_0x78E88E1D.cs_5_0')
$beforeShaders = Join-Path $testBuild 'before_cso'
$afterShaders = Join-Path $testBuild 'after_cso'
New-Item -ItemType Directory -Force -Path $beforeShaders, $afterShaders | Out-Null
$changed = @()
foreach ($shader in $shaders) {
  $name = (Split-Path -Leaf $shader) -replace '\.cs_5_0$', ''
  foreach ($side in @(@{ Root = (Join-Path $before 'src\games'); Out = $beforeShaders }, @{ Root = (Join-Path $repairRoot 'src\games'); Out = $afterShaders })) {
    & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect -Fo (Join-Path $side.Out "$name.cso") (Join-Path $side.Root "$shader.hlsl") | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $shader" }
  }
  $a = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $beforeShaders "$name.cso")).Hash
  $b = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $afterShaders "$name.cso")).Hash
  if ($a -ne $b) { $changed += $name }
}
Write-Host "Shader bytes changed since fc24dbce: $($changed -join ', ')"
# Shogun 2's extended passes (Softer Away from the Caster, Light Through Banners, Coloured Shadows; case 10): this tree's only,
# they are newer than fc24dbce.
foreach ($shader in @('sss_distance.cs_5_0', 'sss_distance_cascades.cs_5_0')) {
  $name = $shader -replace '\.cs_5_0$', ''
  & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect -Fo (Join-Path $afterShaders "$name.cso") (Join-Path $repairRoot "src\games\twshogun2completeedition\$shader.hlsl") | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: $shader" }
}
# sss_depth (and its MSAA form): the G-buffer's foliage mark (Warhammer III); its output against fc24dbce's too.
# Shogun 2's sss00-02: Bend's parameters as rows and Light Through Foliage (its shader_injection grew): case 8 compares their
# output at the rows' defaults with fc24dbce's.
# sss_bend: its plain march takes the counts in fours too (X27); case 1 compares it with fc24dbce's at 100% (counts in fours)
# to the bit, and below 100% against fc24dbce's with the odd counts (its CONTROL). O-SS5 (bend_sss_gpu.hlsli's screen steps)
# changes sss_bend's and sss00-02's bytes too: case 1 and case 8 hold them to the bit at 100% / Shogun 2's step 1.
# X30: sss_blur and sss_soft read the depth at infinity (t3); case 12 holds sss_blur against bc423ef9d's. The block skip
# and the FarFade skip (bend_sss_gpu.hlsli): case 14 compares sss_bend's output with 50ba8be34's.
# sss_setup's dispatch list has a pixel of room more than Bend's (case 19): case 1 takes list1_sss_setup (below).
# sss_debug: drawn at the display's size where the upscaler runs before the tone mapper (141aac04c).
$allowed = @('sss_setup', 'sss_depth', 'sss_depth_ms', 'sss_bend', 'sss_blur', 'sss_soft', 'sss_debug', 'sss00_0x34ECD06E', 'sss01_0x1B529672', 'sss02_0x78E88E1D')
if (($changed | Where-Object { $_ -notin $allowed }).Count -ne 0) { throw "Plain shader bytes changed: $($changed -join ', ')" }
# Case 14 (the block skip and the FarFade skip; sss_e2's case 11, rebased): the Bend passes as 50ba8be34 (the atn-mods
# tip it was rebased on) had them (old_) and from this tree (new_), Auto Thickness's without R-620's round the same bytes
# (both skips compiled out there; unround_: BEND_SSS_TEST_UNROUNDED); this tree's with both skips and the round compiled
# out (noskip_: BEND_SSS_NO_SKIP + UNROUNDED) 50ba8be34's bytes, every pass (Shogun 2's: this tree's own passes, whose
# cascades changed since, around 50ba8be34's march; so the 5c2c5042f line below);
# this tree's test builds: each pixel's writes summed with the skips (wnew_: BEND_SSS_TEST_WRITES, u7) and without
# (wref_), the skips counted (count_: BEND_SSS_TEST_COUNTERS), Rev 0's sign-blind block test (signed_), margins -1e-3
# (margin3_) and -0.25 (wmargin25_), every block skipped (skipall_, wskipall_), all with the block skip on every ray
# (BEND_SSS_TEST_SKIP_QUADS=0); the writes and the counts with the shipped rule (wk_, countk_: from BlockSkipQuads,
# shorter rays Bend's loop). The *_steps shaders (below 100%) take neither skip: their bytes stay 50ba8be34's.
$e2Before = Join-Path $testBuild 'before_50ba8be34'
if (Test-Path -LiteralPath $e2Before) { Remove-Item -LiteralPath $e2Before -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $e2Before | Out-Null
& git -C $repairRoot archive --output=$archive 50ba8be34 src/games/twattila src/games/twshogun2completeedition src/shaders
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $e2Before
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
# This tree's Shogun 2 passes around an older commit's march (bend_sss_gpu.hlsli alone from `$Older`'s tree).
$shogunAround = {
  param([string]$Older, [string]$Name)
  $root = Join-Path $testBuild $Name
  if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force -Confirm:$false }
  New-Item -ItemType Directory -Force -Path (Join-Path $root 'src\games\twattila') | Out-Null
  Copy-Item -LiteralPath (Join-Path $repairRoot 'src\shaders') -Destination (Join-Path $root 'src') -Recurse
  Copy-Item -LiteralPath (Join-Path $repairRoot 'src\games\twshogun2completeedition') -Destination (Join-Path $root 'src\games') -Recurse
  Copy-Item -Path (Join-Path $repairRoot 'src\games\twattila\*.h*') -Destination (Join-Path $root 'src\games\twattila')
  Copy-Item -LiteralPath (Join-Path $Older 'src\games\twattila\bend_sss_gpu.hlsli') -Destination (Join-Path $root 'src\games\twattila') -Force
  $root
}
$e2Shogun = & $shogunAround $e2Before 'shogun_50ba8be34'
$e2Shaders = Join-Path $testBuild 'e2_cso'
New-Item -ItemType Directory -Force -Path $e2Shaders | Out-Null
$bend = [ordered]@{
  'sss_bend' = 'twattila\sss_bend'; 'sss_bend_extended' = 'twattila\sss_bend_extended'; 'sss_bend_extended_find' = 'twattila\sss_bend_extended_find'
  'sss_bend_extended_auto' = 'twattila\sss_bend_extended_auto'; 'sss_bend_extended_auto_find' = 'twattila\sss_bend_extended_auto_find'
  's2_sss00' = 'twshogun2completeedition\shaders\sss00_0x34ECD06E'; 's2_sss01' = 'twshogun2completeedition\shaders\sss01_0x1B529672'
  's2_sss_foliage' = 'twshogun2completeedition\sss_foliage'; 's2_sss_foliage_cascades' = 'twshogun2completeedition\sss_foliage_cascades'
  's2_sss_distance' = 'twshogun2completeedition\sss_distance'; 's2_sss_distance_cascades' = 'twshogun2completeedition\sss_distance_cascades'
}
$skipping = @($bend.Keys | Where-Object { $_ -notlike '*_auto*' })
$attila = @('sss_bend', 'sss_bend_extended', 'sss_bend_extended_find')
$counters = @('/D', 'BEND_SSS_TEST_COUNTERS')
# R-620's round to the mask's nearest code (bend_sss_gpu.hlsli) left out: 50ba8be34's bytes.
$unrounded = @('/D', 'BEND_SSS_TEST_UNROUNDED')
$noSkip = @('/D', 'BEND_SSS_NO_SKIP') + $unrounded
# R-621's one writer a pixel (the yield) left out (the default forms have no `precise`): Bend's writes as before it, the
# bytes the checks below hold against the older commits; with it the far plane casting as in Bend's march and theirs (case 17:
# this tree's sky and backdrop cast nothing).
$farCasts = @('/D', 'BEND_SSS_TEST_FAR_CASTS')
$before621 = @('/D', 'BEND_SSS_ALL_WRITES') + $farCasts
$writes = @('/D', 'BEND_SSS_TEST_WRITES')
$everyRay = @('/D', 'BEND_SSS_TEST_SKIP_QUADS=0')
# Shogun 2 ships without the block skip (its sss.hlsli); the skip-logic builds below put it back in its passes.
$shogunSkip = @('/D', 'BEND_SSS_TEST_SHOGUN2_SKIP')
$builds = @(
  @{ Prefix = 'old_'; Root = $e2Before; Names = @($bend.Keys | Where-Object { $_ -notlike 's2_*' }); Defines = @() },
  @{ Prefix = 'old_'; Root = $e2Shogun; Names = @($bend.Keys | Where-Object { $_ -like 's2_*' }); Defines = @() },
  @{ Prefix = 'new_'; Root = $repairRoot; Names = $bend.Keys; Defines = @() },
  # Against old_: without R-620's round, which 50ba8be34 has not. An average halfway between two codes is the driver's
  # choice there (0.5: the RTX 5090 writes 127, a software device 128; D3D11 allows 0.6 ULP), not the skips'.
  # newf_: with the far plane casting too, as 50ba8be34's; newu_ beside new_ shows the round alone.
  @{ Prefix = 'newu_'; Root = $repairRoot; Names = $bend.Keys; Defines = $unrounded },
  @{ Prefix = 'newf_'; Root = $repairRoot; Names = $bend.Keys; Defines = $unrounded + $farCasts },
  @{ Prefix = 'noskip_'; Root = $repairRoot; Names = $bend.Keys; Defines = $noSkip + $before621 },
  @{ Prefix = 'unround_'; Root = $repairRoot; Names = @('sss_bend_extended_auto', 'sss_bend_extended_auto_find'); Defines = $unrounded + $before621 },
  # --block-skip-gpu's reference: both skips out, R-620's round in (the skips' times alone).
  @{ Prefix = 'ref_'; Root = $repairRoot; Names = $bend.Keys; Defines = @('/D', 'BEND_SSS_NO_SKIP') },
  @{ Prefix = 'wnew_'; Root = $repairRoot; Names = $skipping; Defines = $writes + $everyRay + $shogunSkip },
  @{ Prefix = 'wk_'; Root = $repairRoot; Names = $skipping; Defines = $writes + $shogunSkip },
  @{ Prefix = 'wref_'; Root = $repairRoot; Names = $skipping; Defines = $writes + $noSkip },
  # R-621: every writer's (the pixels the old passes' waves wrote twice: where they may vary run to run).
  @{ Prefix = 'wall_'; Root = $repairRoot; Names = $skipping; Defines = $writes + @('/D', 'BEND_SSS_ALL_WRITES') + $shogunSkip },
  @{ Prefix = 'wskipall_'; Root = $repairRoot; Names = $attila; Defines = $writes + $everyRay + @('/D', 'BEND_SSS_TEST_SKIP_ALL') },
  @{ Prefix = 'count_'; Root = $repairRoot; Names = $skipping; Defines = $counters + $everyRay + $shogunSkip },
  @{ Prefix = 'countk_'; Root = $repairRoot; Names = $skipping; Defines = $counters + $shogunSkip },
  @{ Prefix = 'signed_'; Root = $repairRoot; Names = $attila; Defines = $counters + $everyRay + @('/D', 'BEND_SSS_TEST_SIGNED') },
  @{ Prefix = 'margin3_'; Root = $repairRoot; Names = $attila; Defines = $counters + $everyRay + @('/D', 'BEND_SSS_TEST_MARGIN=-1e-3') },
  @{ Prefix = 'wmargin25_'; Root = $repairRoot; Names = $attila; Defines = $writes + $everyRay + @('/D', 'BEND_SSS_TEST_MARGIN=-0.25') },
  @{ Prefix = 'skipall_'; Root = $repairRoot; Names = $attila; Defines = $everyRay + @('/D', 'BEND_SSS_TEST_SKIP_ALL') }
)
foreach ($build in $builds) {
  foreach ($name in $build.Names) {
    $defines = $build.Defines
    & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect @defines -Fo (Join-Path $e2Shaders "$($build.Prefix)$name.cso") (Join-Path $build.Root "src\games\$($bend[$name]).cs_5_0.hlsl") | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($build.Prefix)$name" }
  }
}
# Case 14's smoothed occlusion under Softer Away from the Caster in the PCSS form (an add-on that embeds sss_soft_pcss):
# its reach is the pass's own taps, from its reach probe (test\tw_sss_pcss\sss_soft_reach.cs_5_0.hlsl, the add-on's flags).
if (Test-Path -LiteralPath (Join-Path $archBuild 'twattila.include\embed\sss_soft_pcss.h')) {
  & $fxc /nologo -T cs_5_0 -E reach /O3 /Qstrip_reflect /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /I (Join-Path $repairRoot 'src\games\twattila') `
    -Fo (Join-Path $e2Shaders 'sss_soft_reach.cso') (Join-Path $repairRoot 'test\tw_sss_pcss\sss_soft_reach.cs_5_0.hlsl') | Out-Null
  if ($LASTEXITCODE -ne 0) { throw 'fxc failed: sss_soft_reach' }
}
$sameBytes = { param($prefix, $name) (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $e2Shaders "old_$name.cso")).Hash -eq (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $e2Shaders "$prefix$name.cso")).Hash }
foreach ($name in @('sss_bend_extended_auto', 'sss_bend_extended_auto_find')) {
  if (-not (& $sameBytes 'unround_' $name)) { throw "Auto Thickness's bytes changed since 50ba8be34: $name" }
}
Write-Host 'Auto Thickness passes without the round (BEND_SSS_TEST_UNROUNDED) the same bytes as 50ba8be34'
foreach ($name in $bend.Keys) {
  if (-not (& $sameBytes 'noskip_' $name)) { throw "This tree's $name without the skips is not 50ba8be34's" }
}
Write-Host "Every Bend pass without the skips (BEND_SSS_NO_SKIP) the same bytes as 50ba8be34 ($($bend.Count))"
# S1's *_short tier (512 samples): without the skips 50ba8be34's bytes; the *_steps shaders of both tiers take neither
# skip: 50ba8be34's bytes without the round.
$tierShaders = @()
foreach ($name in @('sss_bend', 'sss_bend_extended', 'sss_bend_extended_auto', 'sss_bend_extended_find', 'sss_bend_extended_auto_find')) {
  $tierShaders += @(@{ Name = "${name}_short"; Defines = $noSkip + $before621 }, @{ Name = "${name}_steps"; Defines = $unrounded + $before621 },
                    @{ Name = "${name}_steps_short"; Defines = $unrounded + $before621 })
}
foreach ($shader in $tierShaders) {
  $outputs = @()
  foreach ($side in @(@{ Root = $e2Before; Prefix = 'old_'; Defines = @() }, @{ Root = $repairRoot; Prefix = 'tier_'; Defines = $shader.Defines })) {
    $defines = $side.Defines
    $out = Join-Path $e2Shaders "$($side.Prefix)$($shader.Name).cso"
    & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect @defines -Fo $out (Join-Path $side.Root "src\games\twattila\$($shader.Name).cs_5_0.hlsl") | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($side.Prefix)$($shader.Name)" }
    $outputs += (Get-FileHash -Algorithm SHA256 -LiteralPath $out).Hash
  }
  if ($outputs[0] -ne $outputs[1]) { throw "This tree's $($shader.Name) is not 50ba8be34's" }
}
Write-Host "The *_short passes without the skips and every *_steps pass without the round the same bytes as 50ba8be34 ($($tierShaders.Count))"
# The block skip's twins (*_noskip: BendShader's pick below each form's Length, screen_space_shadows.hpp) to the bit the
# forms they twin without the skips (BEND_SSS_NO_SKIP), every tier and Precise's; Shogun 2's passes (no skip, its
# sss.hlsli) as shipped (new_) ref_'s bytes.
$twins = @()
foreach ($name in @('sss_bend', 'sss_bend_extended', 'sss_bend_extended_find')) {
  $twins += @($name, "${name}_short", "${name}_precise", "${name}_short_precise")
}
foreach ($twin in $twins) {
  $outputs = @()
  foreach ($side in @(@{ Name = "${twin}_noskip"; Defines = @() }, @{ Name = $twin; Defines = @('/D', 'BEND_SSS_NO_SKIP') })) {
    $defines = $side.Defines
    $out = Join-Path $e2Shaders "twin_$($side.Name).cso"
    & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect @defines -Fo $out (Join-Path $repairRoot "src\games\twattila\$($side.Name).cs_5_0.hlsl") | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: twin $($side.Name)" }
    $outputs += (Get-FileHash -Algorithm SHA256 -LiteralPath $out).Hash
  }
  if ($outputs[0] -ne $outputs[1]) { throw "${twin}_noskip is not $twin without the skips" }
}
foreach ($name in @($bend.Keys | Where-Object { $_ -like 's2_*' })) {
  if ((Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $e2Shaders "new_$name.cso")).Hash -ne (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $e2Shaders "ref_$name.cso")).Hash) {
    throw "Shogun 2's $name as shipped is not without the skips"
  }
}
Write-Host "The block skip's twins (*_noskip) their forms without the skips ($($twins.Count)); Shogun 2's passes as shipped without them"
# R-834 b.4: the bytes manifest (the embeds the test includes are added after its build).
$head = (& git -C $repairRoot rev-parse HEAD)
$manifest = @("head`t$(if ($LASTEXITCODE -eq 0) { $head } else { 'ERROR' })")
foreach ($name in @('sss_bend', 'sss_bend_extended', 'sss_bend_extended_find', 's2_sss00', 's2_sss01')) {
  foreach ($prefix in @('new_', 'ref_')) {
    $manifest += "e2_cso`t$prefix$name.cso`t$((Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $e2Shaders "$prefix$name.cso")).Hash)"
  }
}
# sss_lights as f6408aa1 had it (before its repeat test read a light's position only where the scores match): case 9
# compares its output with today's, --time both.
$lightsBefore = Join-Path $testBuild 'before_f6408aa1'
if (Test-Path -LiteralPath $lightsBefore) { Remove-Item -LiteralPath $lightsBefore -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $lightsBefore | Out-Null
& git -C $repairRoot archive --output=$archive f6408aa1 src/games/twattila src/shaders
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $lightsBefore
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
& $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect -Fo (Join-Path $beforeShaders 'sss_lights_f6408aa1.cso') (Join-Path $lightsBefore 'src\games\twattila\sss_lights.cs_5_0.hlsl') | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'fxc failed: f6408aa1 sss_lights' }
# The dispatch list's builds (sss_dispatch.hlsli BEND_SSS_TEST_LIST): list1_ Bend's own list, which cases 1 and 9 hold against
# the older commits' and case 19 plants as a fault; list2_ without the pixel of room, list3_ without the cut. The lights' list1_
# with the older commits' score too.
$twattila = Join-Path $repairRoot 'src\games\twattila'
$oldScore = Join-Path $testBuild 'sss_lights_old_score.hlsl'
Write-LightsWithOldScore $twattila $oldScore
foreach ($list in 1, 2, 3) {
  foreach ($shader in @('sss_setup', 'sss_lights_reach')) {
    $source = if ($list -eq 1 -and $shader -eq 'sss_lights_reach') { $oldScore } else { Join-Path $twattila "$shader.cs_5_0.hlsl" }
    $defines = if ($source -eq $oldScore) { @('/I', $twattila, '/D', 'SSS_LIGHTS_REACH', '/D', 'SSS_LIGHTS_WHOLE_LIST') } else { @() }
    & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /D "BEND_SSS_TEST_LIST=$list" @defines `
      -Fo (Join-Path $beforeShaders "list${list}_$shader.cso") $source | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: list${list}_$shader" }
  }
}
# Case 11 (O-SS5): sss_bend and sss_bend_extended_find as bc423ef9d had them (before O-SS5: a sample a render pixel; control
# C and W1's today) and this tree's steps shaders (below 100%) with BEND_SSS_STEP_CONTROL 1, 2, 4, 5 (sss_bend_steps) and 3
# (the find variant): the W tests' CONTROLS.
$stepsBefore = Join-Path $testBuild 'before_bc423ef9d'
if (Test-Path -LiteralPath $stepsBefore) { Remove-Item -LiteralPath $stepsBefore -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $stepsBefore | Out-Null
& git -C $repairRoot archive --output=$archive bc423ef9d src/games/twattila src/shaders
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $stepsBefore
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
foreach ($shader in @('sss_bend', 'sss_bend_extended_find', 'sss_blur')) {
  & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect -Fo (Join-Path $beforeShaders "${shader}_bc423ef9d.cso") (Join-Path $stepsBefore "src\games\twattila\$shader.cs_5_0.hlsl") | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: bc423ef9d $shader" }
}
# apd_ O2 (round_notes designs\sss_aprime_cheaper.md, one shared screen grid): the 5 plain sss_bend* and Shogun 2's sss00-02
# must be 5c2c5042f's (today's A' merge) to the bit, this tree's without the skips (BEND_SSS_NO_SKIP: case 14 holds
# them); its 5 *_steps (today's A', every lane its own samples) go to case 11 (W12, W2-W8's today's A' numbers) and --time
# as *_steps_5c2c5042f.
$aprimeBefore = Join-Path $testBuild 'before_5c2c5042f'
if (Test-Path -LiteralPath $aprimeBefore) { Remove-Item -LiteralPath $aprimeBefore -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $aprimeBefore | Out-Null
& git -C $repairRoot archive --output=$archive 5c2c5042f src/games/twattila src/games/twshogun2completeedition src/shaders
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $aprimeBefore
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
$aprimeShogun = & $shogunAround $aprimeBefore 'shogun_5c2c5042f'
$plainChanged = @()
foreach ($shader in @('twattila\sss_bend', 'twattila\sss_bend_extended', 'twattila\sss_bend_extended_auto', 'twattila\sss_bend_extended_auto_find',
                      'twattila\sss_bend_extended_find', 'twshogun2completeedition\shaders\sss00_0x34ECD06E',
                      'twshogun2completeedition\shaders\sss01_0x1B529672', 'twshogun2completeedition\shaders\sss02_0x78E88E1D')) {
  $name = Split-Path -Leaf $shader
  $outputs = @()
  $older = if ($shader -like 'twshogun2*') { $aprimeShogun } else { $aprimeBefore }
  foreach ($side in @(@{ Root = (Join-Path $older 'src\games'); Out = (Join-Path $beforeShaders "${name}_5c2c5042f.cso"); Defines = @() },
                      @{ Root = (Join-Path $repairRoot 'src\games'); Out = (Join-Path $beforeShaders "${name}_noskip.cso"); Defines = $noSkip + $before621 })) {
    $defines = $side.Defines
    & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect @defines -Fo $side.Out (Join-Path $side.Root "$shader.cs_5_0.hlsl") | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $shader" }
    $outputs += (Get-FileHash -Algorithm SHA256 -LiteralPath $side.Out).Hash
  }
  if ($outputs[0] -ne $outputs[1]) { $plainChanged += $name }
}
if ($plainChanged.Count -ne 0) { throw "Plain shader bytes changed since 5c2c5042f: $($plainChanged -join ', ')" }
Write-Host 'Plain sss_bend* and Shogun 2 sss00-02 without the skips: 5c2c5042f''s bytes'
foreach ($shader in @('sss_bend_steps', 'sss_bend_extended_find_steps')) {
  & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect -Fo (Join-Path $beforeShaders "${shader}_5c2c5042f.cso") (Join-Path $aprimeBefore "src\games\twattila\$shader.cs_5_0.hlsl") | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: 5c2c5042f $shader" }
}
foreach ($control in @(@{ Shader = 'sss_bend'; Value = 1 }, @{ Shader = 'sss_bend'; Value = 2 }, @{ Shader = 'sss_bend_extended_find'; Value = 3 }, @{ Shader = 'sss_bend'; Value = 4 },
                       @{ Shader = 'sss_bend'; Value = 5 })) {
  & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect /D "BEND_SSS_STEP_CONTROL=$($control.Value)" -Fo (Join-Path $beforeShaders "$($control.Shader)_control$($control.Value).cso") (Join-Path $repairRoot "src\games\twattila\$($control.Shader)_steps.cs_5_0.hlsl") | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($control.Shader) control $($control.Value)" }
}
# R-621: the module's 12 Bend forms (sss_bend, sss_bend_extended, sss_bend_extended_find; the 1920 and 512 tiers; 100%
# and *_steps) and Shogun 2's sss00-02 with every writer's write (all_: BEND_SSS_ALL_WRITES): cases 1, 8 and 11 compare
# them with the pinned older shaders (racy writes alike). Case 16 (-GpuCases) adds the 12 forms as this tree ships them,
# the default (own_) and Precise (prc_: BEND_SSS_PRECISE_POSITIONS; both the embedded ones, checked), every writer's
# Precise (allp_), and the dispatch-writes builds (BEND_SSS_TEST_DISPATCH_WRITES) of each (dw_, dwp_, dwall_, dwallp_)
# and the two mutants (dwma_, dwmb_).
$r621Shaders = Join-Path $testBuild 'r621_cso'
New-Item -ItemType Directory -Force -Path $r621Shaders | Out-Null
# df50b413d (the commit before R-621): sss_upsample's byte line and -OwnerGpu's base_.
$upsampleBefore = Join-Path $testBuild 'before_df50b413d'
if (Test-Path -LiteralPath $upsampleBefore) { Remove-Item -LiteralPath $upsampleBefore -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $upsampleBefore | Out-Null
& git -C $repairRoot archive --output=$archive df50b413d src/games/twattila src/shaders
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $upsampleBefore
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
$allWrites = @('/D', 'BEND_SSS_ALL_WRITES')
$precise = @('/D', 'BEND_SSS_PRECISE_POSITIONS')
# The add-on's own build defines (the light forms need them).
$built = @('/D', '__SHADER_TARGET_MAJOR=5', '/D', '__SHADER_TARGET_MINOR=0', '/DNDEBUG', '/Gec')
# allu_: all_ without R-620's round and with the far plane casting, for the compares with commits older than them (case 1's
# fc24dbce, 11's W1; newf_'s reason).
$r621Builds = @(@{ Prefix = 'all_'; Defines = $allWrites }, @{ Prefix = 'allu_'; Defines = $allWrites + $unrounded + $farCasts })
if ($GpuCases) {
  $dispatchWrites = @('/D', 'BEND_SSS_TEST_DISPATCH_WRITES')
  $r621Builds += @(@{ Prefix = 'own_'; Defines = @() }, @{ Prefix = 'prc_'; Defines = $precise }, @{ Prefix = 'allp_'; Defines = $allWrites + $precise },
                   @{ Prefix = 'dw_'; Defines = $dispatchWrites }, @{ Prefix = 'dwp_'; Defines = $dispatchWrites + $precise },
                   @{ Prefix = 'dwall_'; Defines = $dispatchWrites + $allWrites }, @{ Prefix = 'dwallp_'; Defines = $dispatchWrites + $allWrites + $precise },
                   @{ Prefix = 'dwma_'; Defines = $dispatchWrites + @('/D', 'BEND_SSS_OWNER_MUTANT=1') },
                   @{ Prefix = 'dwmb_'; Defines = $dispatchWrites + @('/D', 'BEND_SSS_OWNER_MUTANT=2') })
}
if ($Rim) {
  # Case 19: the shipped forms, and every writer's writes counted per dispatch.
  $r621Builds += @(@{ Prefix = 'own_'; Defines = @() }, @{ Prefix = 'dwall_'; Defines = @('/D', 'BEND_SSS_TEST_DISPATCH_WRITES') + $allWrites })
}
if ($NearLight) {
  # Case 17's builds of the plain march (both tiers): NearLightShare 0.5 (s5) or 0 (s0), the far plane casting nothing (as
  # shipped) or as in Bend's march (casts_); nofade_: without FarFade (Shogun 2's: there the sky's compare alone keeps the sky
  # out); the planted faults, this tree's text with one place changed: near_plane_ (the sky's compare asks the near plane's
  # depth), no_border_ (what stands past FarFade.y casts again), sss_setup with the light's depth 1 (light1_). And the torch
  # forms, Softer's and the shipped setup.
  $nearShaders = Join-Path $testBuild 'near_cso'
  if (Test-Path -LiteralPath $nearShaders) { Remove-Item -LiteralPath $nearShaders -Recurse -Force -Confirm:$false }
  New-Item -ItemType Directory -Force -Path $nearShaders | Out-Null
  $noFade = @{ File = 'sss_bend.cs_5_0.hlsl'; Old = 'dp.FarFade = float2(0.4f, 0.6f);'; New = 'dp.FarFade = 0.f;' }
  $trees = @(
    @{ Name = 'nofade'; Changes = @($noFade) },
    @{ Name = 'near_plane'; Changes = @($noFade, @{ File = 'bend_sss_gpu.hlsli'; Old = 'if (abs(inParameters.FarDepthValue - depths.x) < 1e-7'; New = 'if (abs(inParameters.NearDepthValue - depths.x) < 1e-7' }) },
    @{ Name = 'no_border'; Changes = @(@{ File = 'bend_sss_gpu.hlsli'; Old = '&& inParameters.LightCoordinate.z - 1 > inParameters.FarFade.y * (inParameters.LightCoordinate.z - depths.x)))'; New = '&& false))' }) },
    @{ Name = 'light1'; Changes = @(@{ File = 'sss_setup.cs_5_0.hlsl'; Old = '(projection._m23 == 0) ? 0 : (projection._m22 / projection._m23)'; New = '1.f' }) }
  )
  $roots = @{ '' = $repairRoot }
  foreach ($tree in $trees) {
    $root = Join-Path $testBuild "planted_$($tree.Name)"
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force -Confirm:$false }
    New-Item -ItemType Directory -Force -Path (Join-Path $root 'src\games\twattila'), (Join-Path $root 'src\shaders') | Out-Null
    Copy-Item -Path (Join-Path $repairRoot 'src\games\twattila\*.h*') -Destination (Join-Path $root 'src\games\twattila')
    Copy-Item -Path (Join-Path $repairRoot 'src\shaders\*') -Destination (Join-Path $root 'src\shaders') -Recurse
    foreach ($change in $tree.Changes) {
      $file = Join-Path $root "src\games\twattila\$($change.File)"
      $text = [IO.File]::ReadAllText($file)
      if (($text.Length - $text.Replace($change.Old, '').Length) -ne $change.Old.Length) { throw "planted $($tree.Name): its text is not there once in $($change.File)" }
      [IO.File]::WriteAllText($file, $text.Replace($change.Old, $change.New))
    }
    $roots[$tree.Name] = $root
  }
  $share0 = @('/D', 'BEND_SSS_NEAR_LIGHT_SHARE=0')
  $nearBuilds = @()
  foreach ($tier in @('', '_short')) {
    $nearBuilds += @(
      @{ Out = "s5_sss_bend$tier"; Tree = ''; Shader = "sss_bend$tier"; Defines = @() }, @{ Out = "s0_sss_bend$tier"; Tree = ''; Shader = "sss_bend$tier"; Defines = $share0 },
      @{ Out = "casts_s5_sss_bend$tier"; Tree = ''; Shader = "sss_bend$tier"; Defines = $farCasts },
      @{ Out = "casts_s0_sss_bend$tier"; Tree = ''; Shader = "sss_bend$tier"; Defines = $farCasts + $share0 },
      @{ Out = "s5_sss_bend_steps$tier"; Tree = ''; Shader = "sss_bend_steps$tier"; Defines = @() },
      @{ Out = "casts_s5_sss_bend_steps$tier"; Tree = ''; Shader = "sss_bend_steps$tier"; Defines = $farCasts },
      @{ Out = "nofade_casts_s5_sss_bend$tier"; Tree = 'nofade'; Shader = "sss_bend$tier"; Defines = $farCasts },
      @{ Out = "nofade_s0_sss_bend$tier"; Tree = 'nofade'; Shader = "sss_bend$tier"; Defines = $share0 },
      @{ Out = "near_plane_s0_sss_bend$tier"; Tree = 'near_plane'; Shader = "sss_bend$tier"; Defines = $share0 },
      @{ Out = "no_border_s5_sss_bend$tier"; Tree = 'no_border'; Shader = "sss_bend$tier"; Defines = @() },
      @{ Out = "no_border_s0_sss_bend$tier"; Tree = 'no_border'; Shader = "sss_bend$tier"; Defines = $share0 },
      @{ Out = "s5_sss_bend_extended_find$tier"; Tree = ''; Shader = "sss_bend_extended_find$tier"; Defines = @() },
      @{ Out = "casts_s5_sss_bend_extended_find$tier"; Tree = ''; Shader = "sss_bend_extended_find$tier"; Defines = $farCasts },
      @{ Out = "s5_sss_bend_lights$tier"; Tree = ''; Shader = "sss_bend_lights$tier"; Defines = @() },
      @{ Out = "casts_s5_sss_bend_lights$tier"; Tree = ''; Shader = "sss_bend_lights$tier"; Defines = $farCasts })
  }
  $nearBuilds += @{ Out = 'light1_sss_setup'; Tree = 'light1'; Shader = 'sss_setup'; Defines = @() }
  foreach ($build in $nearBuilds) {
    $defines = $built + $build.Defines
    & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect @defines -Fo (Join-Path $nearShaders "$($build.Out).cso") (Join-Path $roots[$build.Tree] "src\games\twattila\$($build.Shader).cs_5_0.hlsl") | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: near_cso $($build.Out)" }
  }
}
if ($OwnerGpu) {
  # The speed gate (fxc spreads any `precise` over the march loops, kab2_1204): before R-621, the default (the march
  # loops df50b413d's) and Precise.
  $r621Builds += @(@{ Prefix = 'base_'; Root = $upsampleBefore; Defines = @() }, @{ Prefix = 'own_'; Defines = @() },
                   @{ Prefix = 'prc_'; Defines = $precise })
}
foreach ($build in $r621Builds) {
  $root = if ($build.Root) { $build.Root } else { $repairRoot }
  foreach ($form in @('sss_bend', 'sss_bend_extended', 'sss_bend_extended_find')) {
    foreach ($tier in @('', '_short', '_steps', '_steps_short')) {
      $defines = $build.Defines
      & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect @defines -Fo (Join-Path $r621Shaders "$($build.Prefix)$form$tier.cso") (Join-Path $root "src\games\twattila\$form$tier.cs_5_0.hlsl") | Out-Null
      if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($build.Prefix)$form$tier" }
    }
  }
}
foreach ($name in @('sss00_0x34ECD06E', 'sss01_0x1B529672', 'sss02_0x78E88E1D')) {
  & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect @before621 -Fo (Join-Path $r621Shaders "all_$name.cso") (Join-Path $repairRoot "src\games\twshogun2completeedition\shaders\$name.cs_5_0.hlsl") | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: all_$name" }
}
# sss_upsample's R8 occlusion takes R-620's round: without it (BEND_SSS_TEST_UNROUNDED) df50b413d's bytes; with it others.
# This tree's pass around sss_view.hlsli as before R-2826 (a213382b8 gave it NVIDIA's normal on purpose).
$upsampleNow = Join-Path $testBuild 'upsample_now'
if (Test-Path -LiteralPath $upsampleNow) { Remove-Item -LiteralPath $upsampleNow -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path (Join-Path $upsampleNow 'src\games\twattila\svgf') | Out-Null
Copy-Item -LiteralPath (Join-Path $repairRoot 'src\shaders') -Destination (Join-Path $upsampleNow 'src') -Recurse
Copy-Item -Path (Join-Path $repairRoot 'src\games\twattila\*.h*') -Destination (Join-Path $upsampleNow 'src\games\twattila')
Copy-Item -Path (Join-Path $repairRoot 'src\games\twattila\svgf\*.h*') -Destination (Join-Path $upsampleNow 'src\games\twattila\svgf')
& git -C $repairRoot archive --output=$archive 'a213382b8^' src/games/twattila/sss_view.hlsli
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $upsampleNow
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
$upsample = @()
foreach ($side in @(@{ Root = $upsampleBefore; Defines = @() }, @{ Root = $upsampleNow; Defines = $unrounded }, @{ Root = $upsampleNow; Defines = @() })) {
  $defines = $side.Defines
  $out = Join-Path $r621Shaders "upsample_$($upsample.Count).cso"
  & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect @defines -Fo $out (Join-Path $side.Root 'src\games\twattila\sss_upsample.cs_5_0.hlsl') | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: sss_upsample $($upsample.Count)" }
  $upsample += (Get-FileHash -Algorithm SHA256 -LiteralPath $out).Hash
}
if ($upsample[0] -ne $upsample[1] -or $upsample[0] -eq $upsample[2]) { throw "sss_upsample: unrounded not df50b413d's bytes, or the round compiled out" }
Write-Host 'sss_upsample without the round (BEND_SSS_TEST_UNROUNDED) the same bytes as df50b413d; with it other bytes'
# Case 15 (Resolution at Full; sss_e2's case 12, rebased): the module as 50ba8be34 (the atn-mods tip before the row) had
# it; these tests built on its headers (SSS_ROW_BEFORE) write their Full outputs next to the shaders (--resolution-dump)
# for this tree's to compare.
$rowBefore = Join-Path $testBuild 'before_row_50ba8be34'
if (Test-Path -LiteralPath $rowBefore) { Remove-Item -LiteralPath $rowBefore -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force -Path $rowBefore | Out-Null
& git -C $repairRoot archive --output=$archive 50ba8be34 src/games/twattila src/mods src/utils
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
& (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $rowBefore
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }

if ($LightForms -or $LightFormsTime) {
  # Case 18's builds (with $built): own_ the shipped light forms, np_ without the cull with the
  # groupshared past the rows read poisoned, npf_ that with L3's first-hit exit; the mutants on the four plain block-skip
  # forms (both tiers, 100% and *_steps); sss_lights_reach's mutants.
  $lightShaders = Join-Path $testBuild 'light_cso'
  New-Item -ItemType Directory -Force -Path $lightShaders | Out-Null
  $noCull = @('/D', 'BEND_SSS_TEST_NO_CULL', '/D', 'BEND_SSS_TEST_LDS_POISON')
  $allForms = Get-ChildItem (Join-Path $repairRoot 'src\games\twattila') -Filter 'sss_bend_lights*.cs_5_0.hlsl' | ForEach-Object { $_.Name -replace '\.cs_5_0\.hlsl$', '' }
  if ($allForms.Count -ne 20) { throw "expected 20 light forms, found $($allForms.Count)" }
  $mutantForms = @('sss_bend_lights', 'sss_bend_lights_short', 'sss_bend_lights_steps', 'sss_bend_lights_steps_short')
  $lightBuilds = @(@{ Prefix = 'own_'; Forms = $allForms; Defines = @() }, @{ Prefix = 'np_'; Forms = $allForms; Defines = $noCull },
                   @{ Prefix = 'npf_'; Forms = $allForms; Defines = $noCull + @('/D', 'BEND_SSS_LIGHT_FIRST_HIT') },
                   @{ Prefix = 'fh_'; Forms = $allForms; Defines = @('/D', 'BEND_SSS_LIGHT_FIRST_HIT') },
                   @{ Prefix = 'control_'; Forms = $mutantForms; Defines = @('/D', 'BEND_SSS_TEST_REACH_MARGIN=-0.5') },
                   @{ Prefix = 'm1_'; Forms = $mutantForms; Defines = @('/D', 'BEND_SSS_LIGHT_MUTANT=1') },
                   @{ Prefix = 'm2_'; Forms = $mutantForms; Defines = @('/D', 'BEND_SSS_LIGHT_MUTANT=2') },
                   @{ Prefix = 'm2b_'; Forms = $mutantForms; Defines = $noCull + @('/D', 'BEND_SSS_LIGHT_MUTANT=20') },
                   @{ Prefix = 'm3_'; Forms = $mutantForms; Defines = @('/D', 'BEND_SSS_LIGHT_MUTANT=3') },
                   @{ Prefix = 'm4_'; Forms = $mutantForms; Defines = @('/D', 'BEND_SSS_LIGHT_MUTANT=4') },
                   @{ Prefix = 'm6_'; Forms = $mutantForms; Defines = @('/D', 'BEND_SSS_LIGHT_FIRST_HIT', '/D', 'BEND_SSS_LIGHT_MUTANT=6') },
                   @{ Prefix = 'm8_'; Forms = $mutantForms; Defines = @('/D', 'LIGHT_CULL_DEPTH_ULPS=0') },
                   @{ Prefix = 'm5_'; Forms = @('sss_lights_reach'); Defines = @('/D', 'SSS_LIGHTS_REACH_MUTANT=5') },
                   @{ Prefix = 'm7_'; Forms = @('sss_lights_reach'); Defines = @('/D', 'SSS_LIGHTS_REACH_MUTANT=7') },
                   @{ Prefix = 'rule_'; Forms = @('sss_lights_reach'); Defines = @('/D', 'SSS_LIGHTS_TEST_CANDIDATE_RULE') })
  foreach ($build in $lightBuilds) {
    foreach ($form in $build.Forms) {
      $defines = $built + $build.Defines
      & $fxc /nologo -T cs_5_0 -E main /O3 /Qstrip_reflect @defines -Fo (Join-Path $lightShaders "$($build.Prefix)$form.cso") (Join-Path $repairRoot "src\games\twattila\$form.cs_5_0.hlsl") | Out-Null
      if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($build.Prefix)$form" }
    }
  }
  # The lit output's 40 point light shaders: the add-on's bytes (its embed) and the slots of their SSAO, point shadow
  # map and comparison sampler (-1: none), one line each in pointlights.txt.
  $slot = { param($text, $pattern) if ($text -match $pattern) { $Matches[1] } else { '-1' } }
  $pointLights = Get-ChildItem (Join-Path $repairRoot 'src\games\twattila\shaders') -Filter 'pointlight*.hlsl' | Sort-Object Name | ForEach-Object {
    $name = $_.Name -replace '\..*$', ''
    $hash = $_.Name -replace '^[^_]+_(0x[0-9A-Fa-f]{8})\..*$', '$1'
    Copy-Item -LiteralPath (Join-Path $archBuild "twattila.include\embed\$hash.cso") -Destination (Join-Path $lightShaders "$name.cso")
    $text = Get-Content -Raw -LiteralPath $_.FullName
    "$name $(& $slot $text 's_ssao\s*:\s*register\(t(\d+)\)') $(& $slot $text 'Texture2DArray\S*\s+\w+\s*:\s*register\(t(\d+)\)') $(& $slot $text 'SamplerComparisonState\s+\w+\s*:\s*register\(s(\d+)\)')"
  }
  if ($pointLights.Count -ne 40) { throw "expected 40 point light shaders, found $($pointLights.Count)" }
  Set-Content -LiteralPath (Join-Path $lightShaders 'pointlights.txt') -Value $pointLights -Encoding ascii
}
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
# The second exe's includes (/showIncludes, R-834 b.4: the arch build's embeds it reads go into t2_bytes.tsv).
foreach ($build in @(@{ Exe = 'screen_space_shadows_row_before.exe'; Extra = @('/DSSS_ROW_BEFORE', '/I', $rowBefore) },
                     @{ Exe = 'screen_space_shadows.exe'; Extra = @('/showIncludes') })) {
  $extra = $build.Extra
  $compiled = @(& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @extra /I $repairRoot /I "$archBuild\twattila.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" "/Fe:$($build.Exe)" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib | ForEach-Object { "$_" })
  $code = $LASTEXITCODE
  $includes = @($compiled | Where-Object { $_ -match '^Note: including file:\s*' } | ForEach-Object { ($_ -replace '^Note: including file:\s*', '').Trim() })
  $compiled | Where-Object { $_ -notmatch '^Note: including file:' } | Out-Host
  if ($code -ne 0) { throw "Screen-space shadows test compile failed: $($build.Exe)" }
  if ($build.Extra -contains '/showIncludes') {
    [IO.File]::WriteAllLines((Join-Path $testBuild 't2_includes.txt'), [string[]]@($includes | Sort-Object -Unique))
    $embeds = @($includes | Where-Object { $_ -like "$archBuild\twattila.include\*" } | Sort-Object -Unique)
    if (-not $embeds) { $manifest += "embeds`tNONE CAPTURED (unsure)" }
    foreach ($embed in $embeds) { $manifest += "embed`t$($embed.Substring($repairRoot.Length + 1))`t$((Get-FileHash -Algorithm SHA256 -LiteralPath $embed).Hash)" }
    [IO.File]::WriteAllLines((Join-Path $testBuild 't2_bytes.tsv'), [string[]]$manifest)
    Write-Host "t2_bytes.tsv: HEAD, $(@($manifest | Where-Object { $_ -like 'e2_cso*' }).Count) e2_cso passes, $($embeds.Count) embeds ($($includes.Count) includes)"
  }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { return }
Invoke-OnCard (Join-Path $testBuild 'screen_space_shadows_row_before.exe') @($beforeShaders, '--resolution-dump') -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw "50ba8be34's Full outputs (case 15) not written" }
$arguments = @($beforeShaders)
# R-834: the picks of every row before any timing; -TrimRows: the rows the judge lists from them.
if ($BlockSkipGpu -or $BlockSkipPicks) {
  $picks = @(Invoke-OnCard (Join-Path $testBuild 'screen_space_shadows.exe') @($beforeShaders, '--block-skip-picks') -NoLock:$NoLock | ForEach-Object { "$_" })
  $code = $LASTEXITCODE
  $picksFile = Join-Path $testBuild 't2_picks.txt'
  [IO.File]::WriteAllLines($picksFile, [string[]]$picks)
  $picks | Select-Object -Last 2 | Out-Host
  if ($code -ne 0) { throw "The block skip's picks (--block-skip-picks) failed: $picksFile" }
  if ($BlockSkipPicks) { return }
  if ($TrimRows) {
    $judge = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\ab_1204\t2_judge_1206.py'
    $rowsFile = Join-Path $testBuild 't2_rows.txt'
    if (Test-Path -LiteralPath $rowsFile) { Move-Item -LiteralPath $rowsFile "$rowsFile.$(Get-Date -Format 'yyyyMMdd_HHmmss').old" }
    $listed = @(& python -I -B $judge rows $picksFile $rowsFile --hpp (Join-Path $repairRoot 'src\games\twattila\screen_space_shadows.hpp') | ForEach-Object { "$_" })
    $listed | Out-Host
    if ($LASTEXITCODE -eq 0 -and (Test-Path -LiteralPath $rowsFile)) { $arguments += @('--block-skip-gpu', '--rows', $rowsFile) }
    else { Write-Host "-TrimRows: the judge's rows mode exit $LASTEXITCODE (unsure): every row" }
  }
}
# The timing alone under the GPU lock (the cases: a run without -Time).
if ($Time) { $arguments += '--time-only' }
if ($BlockSkipGpu -and $arguments.Count -eq 1) { $arguments += '--block-skip-gpu' }
if ($GpuCases) { $arguments += '--gpu-cases' }
if ($NearLight) { $arguments += '--near-light' }
if ($Rim) { $arguments += '--rim' }
if ($LightForms) { $arguments += '--light-forms-gpu' }
if ($LightFormsTime) { $arguments += '--light-forms-time' }
if ($Shares) { $arguments += '--shares' }
if ($WritesDiagnosis) { $arguments += '--writes-diagnosis' }
if ($BlockSkip4K) { $arguments += '--block-skip-4k' }
if ($BlockSkipBefore4K) { $arguments += '--block-skip-before-4k' }
if ($OwnerGpu) { $arguments += '--owner-gpu' }
if ($DryRun) {
  $rowCount = $(if ($arguments -contains '--rows') { @(Get-Content -LiteralPath $arguments[-1] | Where-Object { $_ }).Count } else { 'all' })
  Write-Host "DRY RUN: would run screen_space_shadows.exe $($arguments -join ' ') ($rowCount rows)"
  return
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
# -NotAfter: the lock's wait ends then (gpu_lock.py's timeout), so the GPU part never starts later.
$wait = @{}
if ($NotAfter -ne '') {
  $seconds = ([datetime]::ParseExact($NotAfter, 'HH:mm', $null) - (Get-Date)).TotalSeconds
  if ($seconds -le 0) { throw "Past -NotAfter $NotAfter`: no GPU start" }
  $wait.TimeoutS = $seconds
}
if ($gpuTests) {
  # A test, no timing: a shared ticket.
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_screen_space_shadows $Architecture $($arguments[1]) (GPU, 4K)" -Kind shared @wait
} elseif (($Time -or $BlockSkipGpu -or $OwnerGpu -or $LightFormsTime) -and (Test-Path -LiteralPath $lockModule)) {
  Import-Module $lockModule -Force
  # GPU timing runs alone.
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_screen_space_shadows gate '$Gate' $Architecture $($arguments[1..($arguments.Count - 1)] -join ' ') (GPU)" -Kind exclusive @wait
} elseif ($Time -or $BlockSkipGpu -or $OwnerGpu -or $LightFormsTime) {
  "No $lockModule`: the GPU timing without the lock."
} else {
  $record = Enter-CardTicket "tw_screen_space_shadows $Architecture" 2 3 -NoLock:$NoLock
}
$plain = $arguments.Count -eq 1
$limitMinutes = if ($plain) { 4 } else { 20 }
"tw_screen_space_shadows $Architecture`: $(if ($plain) { 'the cases, expected 1.5 min on the card' } else { "$($arguments[1..($arguments.Count - 1)] -join ' '), up to 10 min expected" }), stopped after $($limitMinutes * 60) s"
try {
  Invoke-OnCard (Join-Path $testBuild 'screen_space_shadows.exe') $arguments -Minutes $limitMinutes -NoLock
  if ($LASTEXITCODE -ne 0) { throw 'Screen-space shadows test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
