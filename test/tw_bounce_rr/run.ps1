# The ray-traced Light Bounce's texel size under Ray Reconstruction (tests.cpp; d_rrb_1212 T4 (a)): on the CPU, no GPU, no
# lock. rt_scene.hpp includes the add-on's embedded shaders: build renodx-twattila first (build\twattila.include for amd64,
# build32\twattila.include for x86). Run as x86 and amd64. Seven runs: the gate table, the same with the look key
# (LightBounceResolutionUnderRR=1), and five mutants that must FAIL (a copy of the headers in the test
# folder, the repository untouched): the gate without its Ray Reconstruction term (forced on), and the gate on the
# evaluated state (dlaa_bridge's `reconstructing`, the design's rejected input); our Denoiser beside NRD's bounce, and it
# standing down for the screen-space trace too (light_bounce.hpp's DenoiserSmooths); the shared noise pattern under Ray Reconstruction.
# amd64: the gate table again as Attila 64 compiles it (its own size for the ray-traced bounce), and one planted fault of it: the render
# scale's steps off that size.
# -Include: another folder with embed\shaders.h, for a tree without a build of its own.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$Include = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_bounce_rr'
$external = Join-Path $repairRoot 'external'
if (-not (Get-ChildItem -LiteralPath (Join-Path $external 'reshade') -Force -ErrorAction SilentlyContinue)) { $external = 'D:\Dev\renodx\external' }
$embed = if ($Include) { $Include } else { Join-Path $repairRoot $(if ($Architecture -eq 'x86') { 'build32\twattila.include' } else { 'build\twattila.include' }) }
if (-not (Test-Path -LiteralPath (Join-Path $embed 'embed\shaders.h'))) { throw "No $embed\embed\shaders.h: build renodx-twattila ($Architecture) first" }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_rr_$Architecture"
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
function Build-Test([string]$SourceRoot, [string]$Exe, [string[]]$Form = @()) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @Form "--target=$triple" /nologo /std:c++20 /EHsc /O1 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $SourceRoot /I $embed /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" /Fe:$Exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "Light Bounce RR test compile failed ($Exe)" }
}
Build-Test $repairRoot 'bounce_rr.exe'
& (Join-Path $testBuild 'bounce_rr.exe')
if ($LASTEXITCODE -ne 0) { throw 'Light Bounce RR test failed' }
& (Join-Path $testBuild 'bounce_rr.exe') look
if ($LASTEXITCODE -ne 0) { throw 'Light Bounce RR test failed (look key)' }
$attila64 = @('/DRENODX_TW_TRACED_GI_FORM', '/DRT_LIGHT_LIST=1')
if ($Architecture -eq 'amd64') {
  Build-Test $repairRoot 'bounce_rr_attila64.exe' $attila64
  & (Join-Path $testBuild 'bounce_rr_attila64.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Light Bounce RR test failed (as Attila 64 compiles it)' }
  & (Join-Path $testBuild 'bounce_rr_attila64.exe') look
  if ($LASTEXITCODE -ne 0) { throw 'Light Bounce RR test failed (as Attila 64 compiles it, look key)' }
}
# The mutants: the headers' copy (src\games and src\utils, src\mods: the C++ headers rt_scene.hpp reaches), one line
# rewritten. Exactly one place must match, else the mutant tests nothing.
$gate = 'RayTracedLightBouncePerPixel(reconstructs || (unified_nrd && !pair_refused))'
$smooths = '!(rays && dlaa_bridge::bridge.nrd_bounce);'
$mutants = [ordered]@{
  forced_on = 'rt_scene.hpp', $gate, 'RayTracedLightBouncePerPixel(true)'
  evaluated = 'rt_scene.hpp', $gate, 'RayTracedLightBouncePerPixel(dlaa_bridge::bridge.reconstructing)'
  beside_nrd = 'light_bounce.hpp', $smooths, 'true;'
  screen_as_nrd = 'light_bounce.hpp', $smooths, '!dlaa_bridge::bridge.nrd_bounce;'
  shared_pattern = 'light_bounce.hpp', 'reconstructing ? -static_cast<float>(1u', 'reconstructing ? static_cast<float>(1u'
}
if ($Architecture -eq 'amd64') {
  $mutants.attila64_steps = 'light_bounce.hpp', 'PowerOfTwo((per_pixel ? 0.f : resolution), 3.f);', 'PowerOfTwo((per_pixel ? 0.f : (resolution - frame_history::EffectSteps())), 3.f);'
}
$mutantRoot = Join-Path $testBuild 'mutant'
foreach ($mutant in $mutants.GetEnumerator()) {
  if (Test-Path -LiteralPath $mutantRoot) { Remove-Item -LiteralPath $mutantRoot -Recurse -Force }
  foreach ($folder in 'src\games\twattila', 'src\games\twrome2', 'src\games\talesofarise_dlss', 'src\utils', 'src\mods') {
    & robocopy (Join-Path $repairRoot $folder) (Join-Path $mutantRoot $folder) *.hpp *.h /S /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
  }
  $file, $right, $wrong = $mutant.Value
  $header = Join-Path $mutantRoot "src\games\twattila\$file"
  $text = [IO.File]::ReadAllText($header)
  if (([regex]::Matches($text, [regex]::Escape($right))).Count -ne 1) { throw "'$right' is not in $file exactly once" }
  [IO.File]::WriteAllText($header, $text.Replace($right, $wrong))
  $exe = "bounce_rr_mutant_$($mutant.Key).exe"
  $form = @()
  if ($mutant.Key -like 'attila64*') { $form = $attila64 }
  Build-Test $mutantRoot $exe $form
  & (Join-Path $testBuild $exe) | Select-Object -Last 1
  $mutantExit = $LASTEXITCODE
  Remove-Item -LiteralPath $mutantRoot -Recurse -Force
  if ($mutantExit -ne 1) { throw "The mutant $($mutant.Key) did not FAIL (exit $mutantExit): the test does not see it" }
  "Mutant $($mutant.Key) failed as it must."
}
exit 0  # the last planted fault ended its program with an error, as it must
