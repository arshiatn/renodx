# Divinity: Original Sin EE's replaced passes besides the tone map, Vanilla exact on the GPU (tests.cpp): each add-on shader
# compiled with the build's flags against the game's own bytes, and a wrong copy of it that must fail. The game's bytes
# stay out of the repo: -Census names the d1_ census's cso folder (written from Data\EngineShaders.pak, Materials.pak
# and the exe's run-time HLSL). amd64 (the game is 64-bit).
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock).
# -NoLock: the caller already holds the GPU lock. -Fxc: the compiler (default: the one of build\CMakeCache.txt).
param([string]$Census = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\divinity1\census\cso'),
      [string]$Lock = '', [switch]$NoLock, [string]$Fxc = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_d1_post'
$testBuild = Join-Path $repairRoot 'build\tw_d1_post_test_amd64'
$shaders = Join-Path $repairRoot 'src\games\divinityoriginalsinenhanced\shaders'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if (-not (Test-Path -LiteralPath $Census)) { throw "The census's shaders are not at $Census (-Census)" }

# post: after the tone map (UNORM targets in the game), pre: before it (float targets).
$passes = [ordered]@{
  '88B0D842' = 'pre'; '629F6276' = 'pre'; '25539638' = 'pre'; 'B7FC46C3' = 'pre'
  'DDBCD866' = 'post'; '20163A55' = 'post'; '8F114E47' = 'post'
}
# The build's flags (CMakeLists.txt): fxc, shader model 5.0, NDEBUG, /Gec, /O3, /Qstrip_reflect.
if (-not $Fxc) { $Fxc = (Select-String -LiteralPath (Join-Path $repairRoot 'build\CMakeCache.txt') -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value }
$manifest = @()
foreach ($hash in $passes.Keys) {
  $game = Join-Path $Census "0x$hash.ps_5_0.cso"
  if (-not (Test-Path -LiteralPath $game)) { throw "No game shader 0x$hash in $Census" }
  $source = Get-ChildItem -LiteralPath $shaders -Filter "*0x$hash.ps_5_0.hlsl" | Select-Object -First 1
  if ($null -eq $source) { throw "No add-on shader 0x$hash" }
  # The wrong copy: the output * 0.99 + 0.004 at the end of main (its last return's value, else o0.x before that return). A file
  # that only includes the pass (SMAA's edges): of the included text.
  $text = Get-Content -LiteralPath $source.FullName -Raw
  if ($text -match '^#include "\.\./(\w+\.hlsli)"\s*$') { $text = Get-Content -LiteralPath (Join-Path $shaders "..\$($Matches[1])") -Raw }
  $at = $text.LastIndexOf('return')
  $end = $text.IndexOf(';', $at)
  $value = $text.Substring($at + 6, $end - $at - 6).Trim()
  $wrong = if ($value) { "return ($value) * 0.99f + 0.004f" } else { 'o0.x = o0.x * 0.99 + 0.004; return' }
  $mutantSource = Join-Path $testBuild "mutant_0x$hash.ps_5_0.hlsl"
  Set-Content -LiteralPath $mutantSource -Value ($text.Substring(0, $at) + $wrong + $text.Substring($end)) -NoNewline -Encoding ascii
  $addon = Join-Path $testBuild "addon_0x$hash.cso"
  $mutant = Join-Path $testBuild "mutant_0x$hash.cso"
  # fxc's warnings go to stderr: not errors here (the exit code is). The wrong copy's includes resolve from the shader folder.
  $ErrorActionPreference = 'Continue'
  & $fxc $source.FullName /T ps_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /Qstrip_reflect /E main /Fo $addon 2>$null | Out-Null
  $addonExit = $LASTEXITCODE
  & $fxc $mutantSource /T ps_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /Qstrip_reflect /E main /I $shaders /Fo $mutant 2>$null | Out-Null
  $mutantExit = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  if ($addonExit -ne 0) { throw "fxc failed: $($source.Name)" }
  if ($mutantExit -ne 0) { throw "fxc failed: the wrong copy of $($source.Name)" }
  # The PCSS sun shadows: R1 save T1's traced b0 / b12 (pcss_r1_cb0.txt: its 64 traced floats, then the two cascades'
  # projections, which the trace does not hold: world to atlas, from the traced views, the slices' widths and far planes); the cascade atlas (Shadow,
  # t1) at its traced size (b0's ShadowProperties 1, 2, 0, 2048), the traced camera's rays (noise in their place: every pixel
  # outside the sun's map, lit). SMAA's edges: the game searched 8-bit pictures, ours the uncut ones (cut).
  $row = if ($hash -eq '25539638' -or $hash -eq 'B7FC46C3') { ' cut' } elseif ($hash -eq '8F114E47') { " soft camera cb0=$testRoot\pcss_r1_cb0.txt cb12=$testRoot\pcss_r1_cb12.txt t1=2048x2048" } else { '' }
  $manifest += "$hash $($passes[$hash]) $game $addon $mutant$row"
}
$manifestPath = Join-Path $testBuild 'manifest.txt'
Set-Content -LiteralPath $manifestPath -Value $manifest -Encoding ascii

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot "$testRoot\tests.cpp" /Fe:d1_post.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Divinity 1 post passes test compile failed' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_d1_post (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'd1_post.exe') $manifestPath
  if ($LASTEXITCODE -ne 0) { throw 'Divinity 1 post passes test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
