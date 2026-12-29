# The game's other builds of Attila's replaced shaders against the game's dumped bytes on the GPU at 3840 x 2160 (tests.cpp): the lit particles
# (particle_vfx_main: vfx00 / vfx01 and every other build twattila/shaders replaces: rows off bit for bit with fog off and on,
# VFX Brightness affine, the rays' sun on smoke (t49) as every shadow test failing, Particle Resolution's half-size layer) and
# the battle fog (battlefog00 and its MSAA build battlefog01: rows at the game's bit for bit, Fog Strength, Fog & Sky
# Smoothing), the rays' captures of draws no trace has shown, and the particles' Shader Model 4 vertex shader against its 5's,
# with CONTROLS.
# -Game: twattila (default) or twthronesofbritannia (its wrappers of every vfx build, of both fog builds and of the captures;
# the same game bytes): every build and the captures must be there.
# -GameShaders: the game's dumped csos (default the game's pack), only read. -Built: the add-on's compiled shaders (default
# build32\<game>.include\embed after a renodx-<game>.addon32 build). -VfxBrightness / -FogStrength: their floats in b13
# (default the game's shared.h: Attila 14 / 88, Thrones 89 / 71). -SmokeTorch: Stronger Torch Light on Smoke's (Attila's shared.h
# alone; -1: none). -TorchOnly: part L alone (one torch on the smoke). -FogOnly: part W alone (the fog before a puff). -SlidersOnly: part V alone
# (VFX Brightness by the effect's picture; it needs the lit particles' csos and effect_sheets.cso alone). -Old: a folder with the csos from before
# the picture lists, for V4's second half. -Faults: parts W and V with each of their planted faults, a shader of this tree's sources built with one
# text changed (fxc of the Windows SDK, or -Fxc): the build it is planted in must fail (with -Step build they are only built); -FogOnly or
# -SlidersOnly with it: that part's alone. -Step build / run: one half. -OutDir: where the test exe is built and run (ATN's
# antivirus-excluded test folder, tools\tw\testbin); else build\. An amd64 exe (the GPU reads the game's 32-bit bytes the same;
# 4K draws need more than a 32-bit address space).
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
param([string]$Game = 'twattila', [string]$GameShaders = '', [string]$Built = '', [int]$VfxBrightness = -1, [int]$FogStrength = -2, [int]$SmokeTorch = -2,
      [switch]$TorchOnly, [switch]$FogOnly, [switch]$SlidersOnly, [string]$Old = '', [switch]$Faults, [string]$Fxc = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [string]$OutDir = '', [string]$Lock = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$attila = ($Game -eq 'twattila')
if ($GameShaders -eq '') { $GameShaders = "D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_${Game}_pack\cso" }
if ($Built -eq '') { $Built = Join-Path $repairRoot "build32\$Game.include\embed" }
if ($VfxBrightness -lt 0) { $VfxBrightness = if ($attila) { 14 } else { 89 } }
if ($FogStrength -eq -2) { $FogStrength = if ($attila) { 88 } else { 71 } }
if ($SmokeTorch -eq -2) { $SmokeTorch = if ($attila) { 119 } else { -1 } }
$testRoot = Join-Path $repairRoot 'test\tw_attila_builds'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) 'tw_attila_builds_test_amd64'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:attila_builds.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Attila builds test compile failed' }
}
# The part, a line of V that must stay green ('': none), a part of the build's name in tests.cpp that no other build has, its shader, the file and its
# text (once in it), what stands there instead (more pairs may follow). Each of W's still reads the store's ages
# (t46): without them the test turns the shader away before it measures anything.
$planted = @(
  @('W', '', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'rt_smoke_light.hlsli', 'float3 torches = SmokeStoredColour(light);', 'float3 torches = light;'),
  @('W', '', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'rt_smoke_fog.hlsli', '((1.f - beyond) * asfloat(rt_light_count.y))', '(1.f - beyond)'),
  @('W', '', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'rt_smoke_light.hlsli', '(((rt_fog_state.x & 8u) != 0u) ? light.xy : float2(light.w, SmokeStoredSamples(at).y))', 'float2(light.w, SmokeStoredSamples(at).y)'),
  @('W', '', 'vfx01 ps_main', 'vfx01_0xF5379F78.ps_5_0.hlsl', 'shaders\vfx01_0xF5379F78.ps_5_0.hlsl', '(1.5f * r2.x)', '1.5f'),
  @('W', '', 'high quality, gather 4.1', 'vfx00gather41_0xF5F73B79.ps_4_1.hlsl', 'shaders\vfx00gather41_0xF5F73B79.ps_4_1.hlsl', 'r0.yzw *= lerp(FOG_KEEPS_SKY, 1.f, fog_light.w);', 'r0.yzw *= 1.f;'),
  @('W', '', 'pcf, sm_5_0', 'vfx00pcf_0x905429B6.ps_5_0.hlsl', 'shaders\vfx00pcf_0x905429B6.ps_5_0.hlsl', 'const float4 fog_light = SmokeFogBefore(v4.xyz, v0.xy);', 'const float4 fog_light = float4(SmokeFogBefore(v4.xyz, v0.xy).rgb, 1.f);'),
  # The walk's own strength shows only where the light differs from place to place: tw_smoke_light's part 20.
  @('W', '', 'fetch4, sm_5_0', 'vfx00fetch4_0xDF0F041A.ps_5_0.hlsl', 'shaders\vfx00fetch4_0xDF0F041A.ps_5_0.hlsl', 'FogOfStrength(r0.x, SI.fog_strength)', 'FogOfStrength(r0.x, 1.f)'),
  # Part V's: its line that must be red, and one that must stay green.
  @('V1', '', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'effect_sheets.hlsli', 'SHEET_BAR = 16.f', 'SHEET_BAR = 0.f'),
  @('V1', '', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'effect_sheets.cs_5_0.hlsl', 'firstbithigh(max(width, 16u)) - 4u', 'firstbithigh(max(width, 16u)) - 3u'),
  @('V1', '', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'effect_sheets.cs_5_0.hlsl', 'found.x |= 1u << bit;', 'found.x = (found.x == 0u) ? (1u << bit) : found.x;'),
  @('V2', 'V4', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'vfx_slider.hlsli', '(g_spark_sheets[at.x][at.y] & bit) != 0u', 'behaviour.y == 1u', '(g_haze_sheets[at.x][at.y] & bit) != 0u', 'behaviour.y == 7u'),
  @('V2', 'V1', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'vfx_slider.hlsli', 'uint4 g_spark_sheets[16]', 'uint4 g_other_sheets[16]', 'uint4 g_haze_sheets[16]', 'uint4 g_spark_sheets[16]', 'uint4 g_other_sheets[16]', 'uint4 g_haze_sheets[16]'),
  @('V2', 'V1', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'vfx_slider.hlsli', '(behaviour.y >> 5u) & 3u', '(behaviour.y >> 5u) & 1u'),
  @('V3', 'V2', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'vfx_slider.hlsli', '(behaviour.x & 0x00020000u) == 0u', 'false'),
  @('V2', 'V4', 'high quality, pcf, sm_5_0', 'vfx00pcf_0x905429B6.ps_5_0.hlsl', 'shaders\vfx00pcf_0x905429B6.ps_5_0.hlsl', 'VfxSliderOf(behaviour_mask[v2.x])', '(((behaviour_mask[v2.x].x & 0x00020000u) == 0u) ? VfxBaseBrightness : (behaviour_mask[v2.x].y == 1u) ? VfxSnowBrightness : (behaviour_mask[v2.x].y == 7u) ? VfxWeatherBrightness : VfxBaseBrightness)'),
  @('V2', 'V4', 'high quality, pcf, sm_4_0', 'vfx00pcf_0x2F66954B.ps_4_0.hlsl', 'shaders\vfx00pcf_0x905429B6.ps_5_0.hlsl', 'VfxSliderOf(behaviour_mask[v2.x])', '(((behaviour_mask[v2.x].x & 0x00020000u) == 0u) ? VfxBaseBrightness : (behaviour_mask[v2.x].y == 1u) ? VfxSnowBrightness : (behaviour_mask[v2.x].y == 7u) ? VfxWeatherBrightness : VfxBaseBrightness)'),
  @('V2', 'V1', 'vfx00 high quality', 'vfx00_0xACE33D5D.ps_5_0.hlsl', 'vfx_slider.hlsli', 'register(b7)', 'register(b11)')
)
$faultParts = @(if (-not $SlidersOnly) { 'W' }) + @(if (-not $FogOnly) { 'V1', 'V2', 'V3' })
if ($Faults -and $Step -ne 'run') {
  if ($Fxc -eq '') { $Fxc = (Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\fxc.exe' | Sort-Object FullName | Select-Object -Last 1).FullName }
  $utf8 = New-Object System.Text.UTF8Encoding $false
  for ($index = 0; $index -lt $planted.Count; ++$index) {
    if ($planted[$index][0] -notin $faultParts) { continue }
    $part, $green, $build, $shader, $file, $texts = $planted[$index]
    $copy = Join-Path $testBuild "f$index"
    if (Test-Path -LiteralPath $copy) { Remove-Item -LiteralPath $copy -Recurse -Force }
    foreach ($folder in 'src\games\twattila', 'src\games\twattila\shaders') {
      New-Item -ItemType Directory -Force -Path (Join-Path $copy $folder) | Out-Null
      Get-ChildItem -LiteralPath (Join-Path $repairRoot $folder) -File | Where-Object { $_.Extension -in '.hlsl', '.hlsli', '.h' } | Copy-Item -Destination (Join-Path $copy $folder)
    }
    Copy-Item -LiteralPath (Join-Path $repairRoot 'src\shaders') -Destination (Join-Path $copy 'src') -Recurse
    $path = Join-Path $copy "src\games\twattila\$file"
    $text = [IO.File]::ReadAllText($path)
    for ($pair = 0; $pair -lt $texts.Count; $pair += 2) {
      if (([regex]::Matches($text, [regex]::Escape($texts[$pair]))).Count -ne 1) { throw "part $part's fault $index`: its text is not once in $file" }
      $text = $text.Replace($texts[$pair], $texts[$pair + 1])
    }
    [IO.File]::WriteAllText($path, $text, $utf8)
    if (-not ($shader -match '_(0x[0-9A-F]{8})\.(ps_(\d)_(\d))\.')) { throw "no target in $shader" }
    & $Fxc (Join-Path $copy "src\games\twattila\shaders\$shader") -T $Matches[2] /D "__SHADER_TARGET_MAJOR=$($Matches[3])" /D "__SHADER_TARGET_MINOR=$($Matches[4])" /Gec /nologo /O3 /Qstrip_reflect -E main -Fo (Join-Path $copy "$($Matches[1]).cso") | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "part $part's fault $index did not compile" }
    if ($part -eq 'W') {
      Copy-Item -LiteralPath (Join-Path $Built '0xA6A0F887.cso') -Destination $copy
    } else {
      & $Fxc (Join-Path $copy 'src\games\twattila\effect_sheets.cs_5_0.hlsl') -T cs_5_0 /nologo /O3 /Qstrip_reflect -E main -Fo (Join-Path $copy 'effect_sheets.cso') | Out-Null
      if ($LASTEXITCODE -ne 0) { throw "part $part's fault $index`: the pass did not compile" }
    }
  }
}
if ($Step -eq 'build') { return }
if ($TorchOnly) { $env:RENODX_TW_TEST_TORCH = '1' }
if ($FogOnly -or ($Faults -and -not $SlidersOnly)) { $env:RENODX_TW_TEST_FOG = '1' }
if ($SlidersOnly) { $env:RENODX_TW_TEST_SLIDERS = '1' }
if ($Old) { $env:RENODX_TW_TEST_OLD = $Old }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_attila_builds $Game (GPU)" -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 4 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # Also kept in last_run_<game>.txt (a failing run's lines survive a caller's pipeline).
  Invoke-OnCard -Exe (Join-Path $testBuild 'attila_builds.exe') -Arguments @($GameShaders, $Built, $VfxBrightness, $FogStrength, $SmokeTorch, 'all') -Minutes 20 -NoLock | Tee-Object -FilePath (Join-Path $testBuild "last_run_$Game.txt")
  if ($LASTEXITCODE -ne 0) { throw 'Attila builds test failed' }
  if ($Faults -and -not $FogOnly -and -not $SlidersOnly) {
    # Part V without a fault too: a part that is red anyway would look caught.
    $env:RENODX_TW_TEST_FOG = $null
    $env:RENODX_TW_TEST_SLIDERS = '1'
    Invoke-OnCard -Exe (Join-Path $testBuild 'attila_builds.exe') -Arguments @($GameShaders, $Built, $VfxBrightness, $FogStrength, $SmokeTorch, 'all') -Minutes 20 -NoLock
    if ($LASTEXITCODE -ne 0) { throw 'Attila builds test failed (part V)' }
  }
  for ($index = 0; $Faults -and $index -lt $planted.Count; ++$index) {
    $part, $green, $build, $shader, $file, $texts = $planted[$index]
    if ($part -notin $faultParts) { continue }
    $env:RENODX_TW_TEST_FOG = if ($part -eq 'W') { '1' } else { $null }
    $env:RENODX_TW_TEST_SLIDERS = if ($part -eq 'W') { $null } else { '1' }
    $env:RENODX_TW_TEST_OLD = $null
    $env:RENODX_TW_TEST_ONLY = $build
    $lines = Invoke-OnCard -Exe (Join-Path $testBuild 'attila_builds.exe') -Arguments @($GameShaders, (Join-Path $testBuild "f$index"), $VfxBrightness, $FogStrength, $SmokeTorch, 'builds') -Minutes 5 -NoLock
    $lines | Set-Content -LiteralPath (Join-Path $testBuild "last_fault_$index.txt")
    # Caught: the part ran in this one build and is red (V: its own line, and the other one green).
    $caught = $LASTEXITCODE -eq 1
    if ($part -eq 'W') {
      $caught = $caught -and ($lines -match '^  W2 ').Count -eq 1 -and ($lines -match '^FAIL: 0 of 1 ').Count -eq 1
    } else {
      $caught = $caught -and ($lines -match "^  $part FAILED: ").Count -eq 1 -and (-not $green -or ($lines -match "^  $green PASSED: ").Count -eq 1)
    }
    "$(if ($caught) { 'CAUGHT' } else { 'NOT CAUGHT' }) part $part, fault $index in $file`: $($texts[1])"
    if (-not $caught) { throw "part $part does not see fault $index" }
  }
} finally {
  $env:RENODX_TW_TEST_TORCH = $null
  $env:RENODX_TW_TEST_FOG = $null
  $env:RENODX_TW_TEST_SLIDERS = $null
  $env:RENODX_TW_TEST_OLD = $null
  $env:RENODX_TW_TEST_ONLY = $null
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
