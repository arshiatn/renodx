# A game's DirectX 12 mode under the add-on (tests.cpp as d3d12_mode.exe beside ReShade as dxgi.dll), on the graphics card:
#   d3d11_plain, d3d12_plain        ReShade alone: the game's own pictures and swap chain
#   d3d11, d3d12                    with -Addon (Warhammer's, or -Game's; its rays' shadows and Two Shadow Cascades Under Rays on; Fog, Indicators
#                                   and Vignette at half)
#   d3d12_start                     the same up to the pipelines, nothing sent to the card: an add-on that puts its constants into the
#                                   game's root signatures resets the graphics card at its first draw, so d3d12 then does not run
#   d3d11_trace, d3d12_trace        with the file renodx_trace_now beside the exe: the add-on traces a frame in Direct3D 11; in DirectX 12,
#                                   whose lists are never sent here, it leaves the file and traces nothing
#   d3d11_before, d3d12_before      with -Control, the same add-on without d3d11_alone::Configure and its API checks. In d3d12 one
#                                   tone mapper alone, nothing sent to the card
# Without -Control, and for -Game twwarhammer2, twwarhammer3, twtroy, twpharaohdynasties (its shaders, waters and the readers of the particle layer):
# PASS: d3d12 = d3d12_plain in every picture, its chain left RGBA8, its root signatures the game's; CONTROL: in d3d11 the same add-on makes an HDR chain and other
# pictures. Warhammer's cascades too (the test's setup bytes are its): 4 in d3d12 and, without the last session's answer that rays
# shadow the sun, in d3d11_unanswered; 2 in d3d11.
# PASS: d3d12 = d3d12_plain in every picture, its chain left RGBA8, its root signatures the game's, 4 cascades; d3d11 = d3d11_before in every picture, its chain
# an HDR one, some pictures not the game's, 2 cascades, the light meter's fix drawn. CONTROL: d3d12_before must fail that.
# -Dump: the game's .cso folder (only read). -SkipBuild: the exe built before. RENODX_TW_TEST_STEP=build: the exe alone.
# -TraceAlone: the two trace arms and their rows alone.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Addon = '', [string]$Control = '',
      [ValidateSet('twwarhammer', 'twwarhammer2', 'twwarhammer3', 'twtroy', 'twpharaohdynasties')][string]$Game = 'twwarhammer',
      [string]$Dump = '', [switch]$SkipBuild, [switch]$TraceAlone, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
if ($Dump -eq '') { $Dump = "D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_${Game}_pack\cso" }
# Hooked beside the replaced pixel shaders: a water, a sun, the particle layer's readers; then the light meter's compute shader.
# Warhammer III's: object motion's five kinds, the particles' two, a sun, the campaign's; then the depth of field's compute shader.
$hooked, $meterHash = @{
  twwarhammer = @('0x44B4A2F0', '0x230F2241'), '0x96BCFCBB'
  twwarhammer2 = @('0x8686041E', '0x060623DD'), '0xA50883CE'
  twwarhammer3 = @('0x989BED69', '0xD409F9B5', '0x1B631922', '0x1405BFB4', '0x00203461', '0xA759AD5D', '0x43606BB8', '0x9EAD8951', '0x2F565F7A'), '0x2A0D335C'
  twtroy = @('0x50583F38', '0x0EFE48EB', '0x56D3757C', '0x0C12E608', '0xB18957BA', '0x36D6DB61', '0x510F88E4', '0x6A0A3F5D', '0x34E339A1'), '0xF9B80B32'
  twpharaohdynasties = @('0x4CA0D9CC', '0x24FD1318', '0x979C5DD9', '0x976C1C74', '0x3C41551E', '0x3348243E', '0xE6643826', '0x5237C183', '0xB2CE170B'), '0xBAF987B3'
}[$Game]
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$exe = Join-Path $OutDir 'bin\d3d12_mode.exe'
if (-not $SkipBuild) {
  New-Item -ItemType Directory -Force -Path (Split-Path $exe) | Out-Null
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Push-Location -LiteralPath (Split-Path $exe)
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repoRoot /I "$repoRoot\external\reshade" /I "$repoRoot\external\frozen\include" /I "$repoRoot\external\Detours\include" /I "$repoRoot\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /SECTION:.twsetup,ERW "$repoRoot\external\Detours\lib.X64\detours.lib" d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib user32.lib advapi32.lib
    if ($LASTEXITCODE -ne 0) { throw 'd3d12_mode.exe compile failed' }
  } finally { Pop-Location }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { 'd3d12_mode built, not run'; exit 0 }

$reshade = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\reshade_suites\reshade680_amd64\ReShade64.dll'
# The game's pixel shaders that the add-on replaces and the hooked ones.
$shaders = @($hooked | ForEach-Object { @(Get-ChildItem -LiteralPath $Dump -Filter "$_.ps_*.cso")[0].FullName })
$shaders += @(Get-ChildItem -LiteralPath (Join-Path $repoRoot "src\games\$Game\shaders") -Filter '*.ps_*.hlsl' | ForEach-Object {
  if ($_.Name -notmatch '_(0x[0-9A-F]{8})\.') { throw "no hash in $($_.Name)" }
  $code = @(Get-ChildItem -LiteralPath $Dump -Filter "$($Matches[1]).ps_*.cso")
  if ($code.Count -eq 0) { throw "$($Matches[1]) is not in $Dump" }
  $code[0].FullName })
$shaders = @($shaders | Select-Object -Unique)
$meter = @(Get-ChildItem -LiteralPath $Dump -Filter "$meterHash.cs_*.cso")[0].FullName
$toneMapper = Join-Path $Dump '0xD275C403.ps_4_0.cso'
$arms = [ordered]@{
  d3d11_plain = @('', 'd3d11', $meter, $shaders); d3d12_plain = @('', 'd3d12', $meter, $shaders)
  d3d11 = @($Addon, 'd3d11', $meter, $shaders); d3d12_start = @($Addon, 'd3d12_start', $meter, $shaders)
  d3d12 = @($Addon, 'd3d12', $meter, $shaders)
  d3d11_trace = @($Addon, 'd3d11_trace', $meter, @($shaders[0])); d3d12_trace = @($Addon, 'd3d12_trace', $meter, @($shaders[0]))
  d3d11_before = @($Control, 'd3d11', $meter, $shaders); d3d12_before = @($Control, 'd3d12_start', 'none', @($toneMapper))
}
$controlled = $Game -eq 'twwarhammer' -and $Control -ne ''
if (-not $controlled) {
  $arms.Remove('d3d11_before'); $arms.Remove('d3d12_before')
  if ($Game -eq 'twwarhammer') { $arms.d3d11_unanswered = @($Addon, 'd3d11', 'none', @($toneMapper)) }
}
if ($TraceAlone) { @($arms.Keys | Where-Object { $_ -notlike '*_trace' }) | ForEach-Object { $arms.Remove($_) } }
$insertLine = 'mods::shader::OnCreatePipelineLayout(will insert'
$results = @{}
foreach ($name in $arms.Keys) {
  if ($name -eq 'd3d12' -and ($results.d3d12_start.exit -ne 0 -or $results.d3d12_start.log.Contains($insertLine))) {
    '  d3d12: not run: its start failed, or the add-on puts its constants into the game''s root signatures'
    $results[$name] = @{ exit = 1; pictures = @{}; cascades = @{}; log = $results.d3d12_start.log }
    continue
  }
  $library, $api, $dispatched, $drawn = $arms[$name]
  $dir = Join-Path $OutDir "run\$name"
  if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
  New-Item -ItemType Directory -Force -Path $dir | Out-Null
  Copy-Item -LiteralPath $exe -Destination $dir
  Copy-Item -LiteralPath $reshade -Destination (Join-Path $dir 'dxgi.dll')
  if ($library -ne '') { Copy-Item -LiteralPath $library -Destination (Join-Path $dir "renodx-$Game.addon64") }
  $rows = if ($Game -eq 'twwarhammer3') { 'VfxParticleSmoothing=1', 'RayReconstructionParticleLayer=1' }  # its particle hooks' switches
  @('[ADDON]', 'DisabledAddons=', '[GENERAL]', 'EffectSearchPaths=', 'TextureSearchPaths=', 'PresetPath=.\ReShadePreset.ini', '[OVERLAY]', 'TutorialProgress=4',
    '[renodx]', 'SwapChainEncoding=0', "RaysShadowTheSun=$([int]($name -ne 'd3d11_unanswered'))", '[renodx-preset1]', 'tonemapper=3', 'peak_white_nits=1000', 'diffuse_white_nits=203', 'graphics_white_nits=203',
    'fog_strength=0.5', 'some_indicators=0.5', 'vignette=0.5',  # sliders off their 1, where these shaders draw the game's own picture
    'RayTracedShadowCascades=1', 'RayTracedSunShadows=1', 'RayTracedSkipCascades=1', 'AntiAliasing=5', 'auto_exposure_meter_fix=1') + $rows |
    Set-Content -LiteralPath (Join-Path $dir 'ReShade.ini') -Encoding ascii
  if ($name -like '*_trace') { New-Item -ItemType File -Path (Join-Path $dir 'renodx_trace_now') | Out-Null }
  $lines = @(try { Invoke-OnCard (Join-Path $dir 'd3d12_mode.exe') (@($api, $dispatched) + $drawn) -Minutes 2 -VramGb 1 -RamGb 1.5 -NoLock:$NoLock } catch { "$_" })
  $exit = $LASTEXITCODE
  $log = Join-Path $dir 'ReShade.log'
  $result = @{ exit = $exit; pictures = @{}; cascades = @{}; log = $(if (Test-Path -LiteralPath $log) { [IO.File]::ReadAllText($log) } else { '' }) }
  foreach ($line in $lines) {
    if ($line -match '^picture (\S+) (\S+) (\d+)') { $result.pictures[$Matches[1]] = $Matches[2]; $result.lit += [int]([int]$Matches[3] -gt 0) }
    if ($line -match '^cascades (\w+) (\d+)') { $result.cascades[$Matches[1]] = [int]$Matches[2] }
    if ($line -match '^chain (\d+)') { $result.chain = [int]$Matches[1] }
    if ($line -match '^FAIL') { "  ${name}: $line" }
  }
  $result.asked = Test-Path -LiteralPath (Join-Path $dir 'renodx_trace_now')
  $result.traced = Test-Path -LiteralPath (Join-Path $dir 'tw_frame_trace.txt')
  $results[$name] = $result
  "${name}: exit $exit, chain format $($result.chain), cascades $($result.cascades.start) / $($result.cascades.end), $($result.pictures.Count) pictures, $($result.lit) not black"
}

$failed = 0
function Test-Row([string]$Text, [bool]$Good) { if (-not $Good) { $script:failed++ }; "$(if ($Good) { 'PASS' } else { 'FAIL' }) $Text" }
# The pictures of two runs: [equal, of the first run's].
function Get-Equal($Left, $Right) { @(@($Left.pictures.Keys | Where-Object { $Left.pictures[$_] -eq $Right.pictures[$_] }).Count, $Left.pictures.Count) }
$trace12, $trace11 = $results.d3d12_trace, $results.d3d11_trace
Test-Row "d3d12: a frame trace asked for takes nothing: exit $($trace12.exit), file left $($trace12.asked), traced $($trace12.traced)" ($trace12.exit -eq 0 -and $trace12.asked -and -not $trace12.traced)
Test-Row "CONTROL d3d11: the same file is taken: exit $($trace11.exit), file left $($trace11.asked), traced $($trace11.traced)" ($trace11.exit -eq 0 -and -not $trace11.asked -and $trace11.traced)
if ($TraceAlone) { "D3D12 MODE ${Game} trace: $failed FAILED"; exit [int]($failed -ne 0) }
$RGBA8 = 28
$meterLine = "First run: the luma statistics' Exposure Meter Fix"
$new12, $new11, $plain12, $plain11, $old12, $old11 = 'd3d12', 'd3d11', 'd3d12_plain', 'd3d11_plain', 'd3d12_before', 'd3d11_before' | ForEach-Object { $results[$_] }
$equal, $count = Get-Equal $new12 $plain12
Test-Row "d3d12: $equal of $count pictures the game's, exit $($new12.exit)" ($new12.exit -eq 0 -and $plain12.exit -eq 0 -and $count -eq $shaders.Count -and $equal -eq $count)
Test-Row "d3d12: the swap chain stays as the game asked, format $($new12.chain)" ($new12.chain -eq $RGBA8 -and $new12.log.Contains('ShouldModifySwapchain(Abort from ignored device api'))
Test-Row "d3d12: the root signatures stay the game's" (-not $new12.log.Contains($insertLine) -and $new12.log.Contains('mods::shader::OnInitDevice(Abort from ignored device api'))
if (-not $controlled) {
  $own, $count = Get-Equal $new11 $plain11
  Test-Row "CONTROL d3d11: the add-on at work: chain format $($new11.chain), $($count - $own) of $count pictures not the game's, exit $($new11.exit)" ($new11.exit -eq 0 -and $new11.chain -ne $RGBA8 -and $count -eq $shaders.Count -and ($count - $own) -ge 10)
  if ($Game -eq 'twwarhammer') {
    $unanswered = $results.d3d11_unanswered
    Test-Row "cascades: d3d12 $($new12.cascades.start) / $($new12.cascades.end), d3d11 $($new11.cascades.start) / $($new11.cascades.end), without the answer $($unanswered.cascades.start) / $($unanswered.cascades.end)" (
      $new12.cascades.start -eq 4 -and $new12.cascades.end -eq 4 -and $new11.cascades.start -eq 2 -and $new11.cascades.end -eq 2 -and $unanswered.cascades.start -eq 4 -and $unanswered.cascades.end -eq 4)
  }
  if ($failed) { "D3D12 MODE ${Game}: $failed FAILED"; exit 1 }
  "D3D12 MODE ${Game}: ALL PASS"
  exit 0
}
Test-Row "d3d12: the game's 4 cascades ($($new12.cascades.start), $($new12.cascades.end)), its own light meter" ($new12.cascades.start -eq 4 -and $new12.cascades.end -eq 4 -and -not $new12.log.Contains($meterLine))
$equal, $count = Get-Equal $new11 $old11
$own, $null = Get-Equal $new11 $plain11
Test-Row "d3d11: $equal of $count pictures as before the change, $($count - $own) not the game's, exit $($new11.exit)" ($new11.exit -eq 0 -and $old11.exit -eq 0 -and $count -eq $shaders.Count -and $equal -eq $count -and ($count - $own) -ge 10)
Test-Row "d3d11: the HDR swap chain as before, format $($new11.chain); the light meter's fix drawn" ($new11.chain -ne $RGBA8 -and $new11.chain -eq $old11.chain -and $new11.log.Contains($meterLine))
Test-Row "d3d11: 2 cascades under the rays ($($new11.cascades.start), $($new11.cascades.end))" ($new11.cascades.start -eq 2 -and $new11.cascades.end -eq 2)
Test-Row "CONTROL d3d12 before the change is caught: chain format $($old12.chain), cascades $($old12.cascades.start), constants put into the root signature" (
  ($old12.chain -ne $RGBA8) -and $old12.cascades.start -eq 2 -and $old12.log.Contains($insertLine))
if ($failed) { "D3D12 MODE: $failed FAILED"; exit 1 }
'D3D12 MODE: ALL PASS'
exit 0
