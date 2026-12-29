# Torch and Fire Shadows "All": each torch's short shadow (tests.cpp: what, the bars), on the graphics card at 4K.
# -Step build: the shaders (this tree's from the add-on's build, 6483bf7c1's, the planted faults') and the test, compiled through the build
# queue; run: what is built, under a ticket of the GPU lock (-NoLock: the caller holds it).
# -Include: the add-on's built shader headers (by default this tree's build\twattila.include).
param([string]$Include = '', [string]$OutDir = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [double]$Minutes = 5, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools 'testbin\tw_torch_march' }
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$cso = Join-Path $OutDir 'cso'
$exe = Join-Path $OutDir 'torch_march.exe'
if ($Step -ne 'run') {
  New-Item -ItemType Directory -Force -Path $cso | Out-Null
  $OutDir = (Resolve-Path -LiteralPath $OutDir).Path
  $twattila = Join-Path $repairRoot 'src\games\twattila'
  $fxc = Join-Path $repairRoot 'bin\fxc.exe'
  $lights = @(Get-ChildItem -LiteralPath (Join-Path $twattila 'shaders') -Filter 'pointlight0?_0x*.hlsl' | Where-Object { $_.Name -match '^pointlight0[0-7]_' } | Sort-Object Name)
  if ($lights.Count -ne 8) { throw "expected the 8 light shaders without shadow maps, found $($lights.Count)" }
  $names = @()
  # `$File` with the add-on's flags, as `$Name`.
  function Build-Shader([string]$File, [string]$Name) {
    $target = $File -replace '^.*\.([a-z]s_\d_\d)\.hlsl$', '$1'
    & $fxc /nologo /T $target /E main /O3 /Qstrip_reflect "/D__SHADER_TARGET_MAJOR=$($target[3])" "/D__SHADER_TARGET_MINOR=$($target[5])" /DNDEBUG /Gec /Fo (Join-Path $cso "$Name.cso") $File | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $Name ($File)" }
  }
  # As they were before the march.
  $before = Join-Path $OutDir 'before'
  New-Item -ItemType Directory -Force -Path $before | Out-Null
  $archive = Join-Path $OutDir 'before.tar'
  & git -C $repairRoot archive --output=$archive 6483bf7c1 src/games/twattila src/shaders
  if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
  & (Join-Path $env:SystemRoot 'System32\tar.exe') -xf $archive -C $before
  if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
  for ($index = 0; $index -lt 8; ++$index) {
    $hash = $lights[$index].Name -replace '^[^_]+_(0x[0-9A-F]{8})\..*$', '$1'
    Copy-Item -LiteralPath (Join-Path $Include "embed\$hash.cso") -Destination (Join-Path $cso "own_$index.cso")
    Build-Shader (Join-Path $before "src\games\twattila\shaders\$($lights[$index].Name -replace 'ps_4_1', 'ps_4_0')") "base_$index"
    $names += @("own_$index", "base_$index")
  }
  # The planted faults: this tree's text with one place changed (tests.cpp names them by letter).
  $march = 'torch_march.hlsli'
  $slm = "shaders\$($lights[0].Name)"
  $skin = "shaders\$($lights[1].Name)"
  $faults = @(
    @{ Letter = 'A'; File = $march; Old = 'float2(smoothed, nearest)'; New = 'float2(nearest, nearest)' },
    @{ Letter = 'B'; File = $march; Old = '(farther * 1.000002f) + grain < ray_depth'; New = '(farther * 1.000002f) < ray_depth' },
    @{ Letter = 'C'; File = $march; Old = '(floor(place) + 1.f) * g_screen_size.zw);'; New = '(floor(place) + 1.f) * g_screen_size.zw).wzyx;' },
    @{ Letter = 'D'; File = $march; Old = 'visibility = saturate((behind / thickness * 2.f) - 1.f);'; New = 'visibility = 0.f;' },
    @{ Letter = 'E'; File = $march; Old = 'min(LENGTH * rt_light_real.w,'; New = 'min(LENGTH,'; Old2 = 'THICKNESS * rt_light_real.w;'; New2 = 'THICKNESS;' },
    @{ Letter = 'F'; File = $march; Old = 'DrawRenderShare() * g_viewport_offset_scale.zw'; New = 'g_viewport_offset_scale.zw' },
    @{ Letter = 'G'; File = 'rt_local_lights.hlsli'; Old = 'if (rt_light_real.w > 0.f && rt_light_colours[index].w != 0.f) continue;'; New = '' },
    @{ Letter = 'H'; File = 'sss_lights.cs_5_0.hlsl'; Old = 't_rw_lights[LIST_LIGHTS + 1u + light].w = 1.f;'; New = ''; Shader = 'sss_lights_reach.cs_5_0.hlsl'; Name = 'H_pick' },
    @{ Letter = 'I'; File = $slm; Old = 'if (!real_listed && any('; New = 'if (any(' },
    @{ Letter = 'J'; File = $march; Old = ' && (rt_light_real.z <= 0.f || distance(light_position, camera_position) <= rt_light_real.z)'; New = '' },
    @{ Letter = 'K'; File = $skin; Old = 'real_facing > 0.f && '; New = ''; Shader = $skin; Name = 'K_1' },
    @{ Letter = 'L'; File = $march; Old = 'min(LENGTH * rt_light_real.w, length(to_light))'; New = 'LENGTH * rt_light_real.w' },
    @{ Letter = 'M'; File = $march; Old = 'ray *= min(1.f, min(edge.x, min(edge.y, edge.z)));'; New = '' },
    @{ Letter = 'N'; File = $march; Old = 'const float2 place = clamp('; New = 'const float2 place = (';
      Old2 = ', view_first + 0.5f, view_first + view_size - 0.5f) - 0.5f;'; New2 = ') - 0.5f;' },
    @{ Letter = 'O'; File = $march; Old = '(end.w >= 0.f) ? 1.f : -1.f'; New = '1.f' },
    @{ Letter = 'P'; File = $march; Old = 'g_viewport_offset_scale.xy / g_screen_size.zw'; New = 'float2(0.f, 0.f)' }
  )
  foreach ($fault in $faults) {
    $root = Join-Path $OutDir "mut\$($fault.Letter)"
    $planted = Join-Path $root 'src\games\twattila'
    New-Item -ItemType Directory -Force -Path (Join-Path $planted 'shaders'), (Join-Path $root 'src\shaders') | Out-Null
    Copy-Item -Path (Join-Path $twattila '*.h*') -Destination $planted
    Copy-Item -Path (Join-Path $twattila 'shaders\pointlight0*.hlsl') -Destination (Join-Path $planted 'shaders')
    Copy-Item -Path (Join-Path $repairRoot 'src\shaders\*') -Destination (Join-Path $root 'src\shaders') -Recurse -Force
    Write-ChangedText (Join-Path $twattila $fault.File) (Join-Path $planted $fault.File) $fault.Old $fault.New
    if ($fault.Old2) { Write-ChangedText (Join-Path $planted $fault.File) (Join-Path $planted $fault.File) $fault.Old2 $fault.New2 }
    $name = if ($fault.Name) { $fault.Name } else { "$($fault.Letter)_0" }
    Build-Shader (Join-Path $planted $(if ($fault.Shader) { $fault.Shader } else { $slm })) $name
    if ($name -ne 'H_pick') { $names += $name }
  }
  [IO.File]::WriteAllLines((Join-Path $cso 'pixel_shaders.txt'), [string[]]$names)
  # Faults Q and R, in the add-on's own code: the light draw's code twice more, in namespaces of their own, the game's predicate not put
  # back (Q) or left on (R). Their includes left out: tests.cpp has them from the add-on's.
  $lightDraws = Join-Path $OutDir 'mut\Q'
  New-Item -ItemType Directory -Force -Path $lightDraws | Out-Null
  foreach ($form in @(@('put_back', 'native->SetPredication(nullptr, FALSE);'), @('left_on', ''))) {
    $name = "screen_space_lights_$($form[0])"
    $lightDraw = Join-Path $lightDraws "$name.hpp"
    Write-ChangedText (Join-Path $twattila 'screen_space_lights.hpp') $lightDraw 'const PredicateOff predicate_off(native);' $form[1]
    Write-ChangedText $lightDraw $lightDraw 'namespace twattila::screen_space_lights {' "namespace twattila::$name {"
    [IO.File]::WriteAllText($lightDraw, ([IO.File]::ReadAllText($lightDraw) -replace '(?m)^#include .*$', ''))
  }
  $external = Join-Path $repairRoot 'external'
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 -Wno-deprecated-declarations -Wno-unused-function /I $repairRoot /I $Include /I $lightDraws /I "$external\reshade" /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF `
    advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'tw_torch_march did not build' }
}
if ($Step -eq 'build') { return }
Invoke-OnCard $exe @($cso) -Minutes $Minutes -VramGb 3 -RamGb 2 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'tw_torch_march failed' }
