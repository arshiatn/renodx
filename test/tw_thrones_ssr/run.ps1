# The environment_specular_light replacements (twattila/shaders/ssr00-07: Shader Model 5, 4 / 4.1 and the game's MSAA;
# Thrones of Britannia's include them) against the game's shaders on the GPU (tests.cpp): 100% the game's, 50% bit for
# bit 100% in the view's part, CONTROLS the game's at 50% and SSR Quality 2; ssr00 / ssr01 with Ray-Traced Specular
# Occlusion: one occlusion a reflection. -Game: twthronesofbritannia (default) or twattila (the same game bytes, each
# add-on's build and settings). -GameShaders: the folder of the game's dumped csos, only read; default the game's pack.
# -Built: the add-on's compiled shaders (default build32\<game>.include\embed after a renodx-<game>.addon32 build).
# -Older: an older build's compiled shaders, part F's CONTROL (else the game's). -OutDir: where the test exe is built
# and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\. amd64 at 3840 x 2160 (R-631; the games are
# 32-bit, the shaders the same either way).
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket).
# -NoLock: the caller already holds the GPU lock.
# -Reference: the build before Sharp Ray-Traced Reflections (part H: the row off must give its bits; default
# tools\tw\testbin\tw1_1116\older_<game>, built before 40271c78a). -Today: the build before Path-Traced Reflection
# Occlusion (part I: its strength 1 must give its bits; default tools\tw\testbin\tw1_1116\today_<game>).
# Memory (peak private bytes, 12-04): GPU 11.7 GB (Attila's, up at ssr02; + 0.13 GB for B's all-1 stencil):
# RENODX_TW_TEST_MAX_PRIVATE_GB=14, when_ram 15; WARP 12.5 GB (Attila's jumps 10.55 -> 12.52 at the first MSAA pair,
# Thrones' stayed 10.43): the cap 16 (the default), when_ram 16. Never the 8 GB the other GPU tests run under.
# -Whole: part R alone (tests.cpp; -Game twattila), Attila's whole ray-traced reflections: its shaders and planted faults are
# compiled here from this tree with the build's flags, no add-on build is read. -CompileOnly / -RunOnly: build without
# running, run what stands in -OutDir (so no build slot is held while the run waits for the GPU). -Fxc / -ClangCl: the
# compilers (the build cache's). On the GPU 17 s, peak private bytes 7.3 GB (12-22).
# -Multisampled: the game's MSAA builds alone (parts E and M; -Game twattila), compiled here from this tree as -Whole's are.
# -Fault: the same with one place changed ($faults below): it has to fail in the lines named there and in no other.
param([string]$Game = 'twthronesofbritannia', [string]$GameShaders = '', [string]$Built = '', [string]$Older = '', [string]$OutDir = '',
      [string]$Lock = '', [string]$Reference = '', [string]$Today = '', [switch]$NoLock,
      [switch]$Whole, [switch]$Multisampled, [ValidateSet('', 'place', 'order', 'twice')][string]$Fault = '', [switch]$CompileOnly, [switch]$RunOnly, [string]$Fxc = 'D:\Dev\renodx\bin\fxc.exe',
      [string]$ClangCl = 'C:\Program Files\LLVM\bin\clang-cl.exe')
# SSR Quality's, Effects at Output Resolution's, Sharp Ray-Traced Reflections' and the reflections' occlusion floats in b13
# (the game's shared.h).
$settings = if ($Game -eq 'twattila') { @(56, 84, 102, 103) } else { @(41, 67, 92, 93) }
$ErrorActionPreference = 'Stop'
if ($Whole -and $Game -ne 'twattila') { throw '-Whole: only Attila has the whole reflections (-Game twattila)' }
if ($Fault) { $Multisampled = $true }
if ($Multisampled -and ($Whole -or $Game -ne 'twattila')) { throw '-Multisampled, -Fault: Attila''s, a run of their own (-Game twattila, no -Whole)' }
# Each place stands once in ssr06 and once in ssr07.
$faults = @{
  # The AO read at the reflection's own pixel, not at the render pixel.
  place = @{ Old = 'RtOccludedEnvironment(v0.xy / g_buffers_scale, r2.xyz)'; New = 'RtOccludedEnvironment(v0.xy, r2.xyz)'; Fails = 'g_buffers_scale 0\.5: M \(a\)'; Lines = 4 }
  # The AO on the reflection after the march, what was met too.
  order = @{ Old = "  if (((int)r3.y & 4) == 0) r2.xyz = RtOccludedEnvironment(v0.xy / g_buffers_scale, r2.xyz);`n"; New = ''
             Then = "  r0.z = (int)r3.y & 4;`n"; Before = "  if (((int)r3.y & 4) == 0) o0.xyz = RtOccludedEnvironment(v0.xy / g_buffers_scale, o0.xyz);`n"
             Fails = 'M \(b\)'; Lines = 8 }
  # The game's AO on the reflection as well.
  twice = @{ Old = @{ ssr06 = ' && !environment_occluded'; ssr07 = ' || environment_occluded' }; New = ''; Fails = 'M \(e\)'; Lines = 8 }
}
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($GameShaders -eq '') { $GameShaders = "D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_${Game}_pack\cso" }
if ($Built -eq '') { $Built = Join-Path $repairRoot "build32\$Game.include\embed" }
$twTools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Reference -eq '') { $Reference = Join-Path $twTools "testbin\tw1_1116\older_$Game" }
if ($Today -eq '') { $Today = Join-Path $twTools "testbin\tw1_1116\today_$Game" }
$testRoot = Join-Path $repairRoot 'test\tw_thrones_ssr'
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) 'tw_thrones_ssr_test_amd64'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
# The shaders compiled here.
$ownShaders = Join-Path $testBuild $(if ($Whole) { 'whole' } else { "msaa$Fault" })
if ($Multisampled) { $Built = $ownShaders }
$twattila = Join-Path $repairRoot 'src\games\twattila'
# -RunOnly takes only a build of the sources as they are now (the exe's, with -Whole also part R's shaders').
. (Join-Path $PSScriptRoot '..\source_stamp.ps1')
$stamp = Join-Path $testBuild $(if ($Whole) { 'sources_whole.txt' } elseif ($Multisampled) { "sources_msaa$Fault.txt" } else { 'sources.txt' })
$sources = @($PSCommandPath, (Join-Path $testRoot 'tests.cpp'))
if ($Whole) {
  $sources += (Get-ChildItem -Path (Join-Path $twattila 'shaders\*') -Include 'reflections_blur_*.hlsl', 'ssr0[0-5]_*.hlsl').FullName + ('reflection_pixel.hlsli', 'rt_reflection.hlsli', 'rt_reflection_blur.hlsli', 'rr_specular.hlsli' | ForEach-Object { Join-Path $twattila $_ })
}
if ($Multisampled) {
  $sources += (Get-ChildItem -Path (Join-Path $twattila 'shaders\*') -Include 'ssr0[67]_*.hlsl').FullName
}
if ($RunOnly) { Assert-SourceStamp $stamp $sources } else { Remove-Item -LiteralPath $stamp -ErrorAction SilentlyContinue }
if (($Whole -or $Multisampled) -and -not $RunOnly) {
  New-Item -ItemType Directory -Force -Path $ownShaders | Out-Null
  function Build-Shader([string]$Name, [string]$Target, [string]$Text) {
    $source = Join-Path $ownShaders "$Name.hlsl"
    [System.IO.File]::WriteAllText($source, $Text)
    $shaderArguments = @($source, '/T', $Target, '/I', $twattila, '/I', (Join-Path $twattila 'shaders'), '/D', "__SHADER_TARGET_MAJOR=$($Target[3])",
                         '/D', "__SHADER_TARGET_MINOR=$($Target[5])", '/DNDEBUG', '/Gec', '/nologo', '/O3', '/Qstrip_reflect', '/E', 'main',
                         '/Fo', (Join-Path $ownShaders "$Name.cso"))
    # fxc's warnings go to stderr, which Windows PowerShell would turn into errors here.
    $ErrorActionPreference = 'Continue'
    $log = & $Fxc @shaderArguments 2>&1
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -ne 0) { throw "Compile failed: $Name`n$($log -join "`n")" }
  }
  $reflectionInclude = [System.IO.File]::ReadAllText((Join-Path $twattila 'rt_reflection.hlsli')).Replace("`r`n", "`n")
  foreach ($part in 'if (traced.a > RT_MATERIAL_MARK) return 0.f;', '(rt_reflection_flags.y & 2u) != 0u') {
    if ($reflectionInclude.Split([string[]]@($part), 'None').Count -ne 2) { throw "Not there exactly once in rt_reflection.hlsli: $part" }
  }
}
if ($Multisampled -and -not $RunOnly) {
  foreach ($file in @(@('ssr06', '0x5724C43A', '0x1469E169'), @('ssr07', '0x42F48C08', '0x97F6C9FC'))) {
    $text = [System.IO.File]::ReadAllText((Join-Path $twattila "shaders\$($file[0])_$($file[1]).ps_5_0.hlsl")).Replace("`r`n", "`n")
    if ($Fault) {
      $change = $faults[$Fault]
      $old = if ($change.Old -is [string]) { $change.Old } else { $change.Old[$file[0]] }
      foreach ($place in @($old, $change.Then) -ne $null) {
        if ($text.Split([string[]]@($place), 'None').Count -ne 2) { throw "Not there exactly once in $($file[0]): $place" }
      }
      $text = $text.Replace($old, $change.New)
      if ($change.Then) { $text = $text.Replace($change.Then, $change.Before + $change.Then) }
    }
    # The game's Shader Model 4.1 build is the same file.
    Build-Shader $file[1] 'ps_5_0' $text
    Build-Shader $file[2] 'ps_4_1' $text
  }
}
if ($Whole -and -not $RunOnly) {
  # Each: the text that must be there exactly once, and what the variant has in its place.
  $variants = [ordered]@{
    limit = @('RtTracedHere(rt_pixel, r0.y)', 'r0.y <= RT_REFLECTION_ROUGH_LIMIT')
    mark = @('RtTracedHere(rt_pixel, r0.y)', 'true')
    unwhole = @('RtTracedHere(rt_pixel, r0.y)', 't_rt_reflection.Load(int3(rt_pixel, 0)).a > 0.5f')
    flags = @(' && !RtWholeBarred(g_flags)', '')
    material = @('#include "../rt_reflection.hlsli"', $reflectionInclude.Replace('if (traced.a > RT_MATERIAL_MARK) return 0.f;', ''))
    gloss = @('#include "../rt_reflection.hlsli"', $reflectionInclude.Replace('(rt_reflection_flags.y & 2u) != 0u', 'false'))
    today = @('#include "../shared.h"', "#include `"../shared.h`"`n#undef RENODX_ATTILA_REFLECT")
  }
  foreach ($file in @('ssr00_0x66006BEA', 'ssr01_0x47D75349')) {
    $name = $file.Split('_')[0]
    $text = [System.IO.File]::ReadAllText((Join-Path $twattila "shaders\$file.ps_5_0.hlsl")).Replace("`r`n", "`n")
    Build-Shader $name 'ps_5_0' $text
    foreach ($variant in $variants.Keys) {
      $old, $new = $variants[$variant]
      if ($text.Split([string[]]@($old), 'None').Count -ne 2) { throw "Not there exactly once in $file`: $old" }
      Build-Shader "$name.$variant" 'ps_5_0' $text.Replace($old, $new)
    }
  }
  # The game's Shader Model 4.1 and 4.0 builds of the two (R1 to R3 and R5): the files, and ssr00's / ssr01's "today" there.
  foreach ($file in @('ssr02_0x485F33D7.ps_4_1', 'ssr03_0x0AC579F6.ps_4_1', 'ssr04_0x8E734BAA.ps_4_0', 'ssr05_0xC8BD2B2F.ps_4_0')) {
    $name = $file.Split('_')[0]
    $text = [System.IO.File]::ReadAllText((Join-Path $twattila "shaders\$file.hlsl")).Replace("`r`n", "`n")
    Build-Shader $name $file.Split('.')[1] $text
    $include = '#include "./ssr0([01])_0x[0-9A-F]{8}\.ps_5_0\.hlsl"'
    if ([regex]::Matches($text, $include).Count -ne 1) { throw "$file does not include ssr00 or ssr01 once" }
    $source = "ssr0$([regex]::Match($text, $include).Groups[1].Value)"
    Build-Shader "$name.today" $file.Split('.')[1] ([System.IO.File]::ReadAllText((Join-Path $ownShaders "$source.today.hlsl")))
  }
  $blurInclude = [System.IO.File]::ReadAllText((Join-Path $twattila 'rt_reflection_blur.hlsli')).Replace("`r`n", "`n")
  foreach ($blur in @(@('x', 'x_0xAEA114D4'), @('y', 'y_0xEAF8F13B'), @('y_half', 'y_half_0x81D33CEF'))) {
    $text = [System.IO.File]::ReadAllText((Join-Path $twattila "shaders\reflections_blur_$($blur[1]).ps_4_0.hlsl")).Replace("`r`n", "`n")
    Build-Shader $blur[0] 'ps_4_0' $text
    # The pixels without light left in the taps; the rays' light read as if the view filled the texture; the occlusion on it.
    $plants = @(@('empty', '#include "../rt_reflection_blur.hlsli"', $blurInclude.Replace('return RT_BLUR_LIT;', 'return RT_BLUR_GAME;')),
                @('share', 'rt_reflection.Load(int3(', 'rt_reflection.Load(int3(2.f * '))
    if ($blur[0] -eq 'y_half') { $plants += , @('occlusion', "    r3.y = 1.f;`n", '') }
    if ($blur[0] -eq 'x') { $plants += , @('material', 'o0.xyz = 0.f;', 'o0.xyz = t_rt_reflection.Load(int3(rt_pixel, 0)).rgb;') }
    if ($blur[0] -ne 'x') { $plants += , @('ground', '#include "../rt_reflection_blur.hlsli"', $blurInclude.Replace(' && !games_water', '')) }
    foreach ($plant in $plants) {
      $faulty = $text.Replace($plant[1], $plant[2])
      if ($faulty -eq $text -or ($plant[0] -in 'empty', 'ground' -and $plant[2] -eq $blurInclude)) { throw "Not there: $($blur[0]) $($plant[0])" }
      Build-Shader "$($blur[0]).$($plant[0])" 'ps_4_0' $faulty
    }
  }
}
if (-not $RunOnly) {
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& $ClangCl --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$testRoot\tests.cpp" /Fe:thrones_ssr.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Thrones SSR test compile failed' }
Save-SourceStamp $stamp $sources
}
if ($CompileOnly) {
  "Built $testBuild\thrones_ssr.exe (-CompileOnly: not run)."
  exit 0
}
# Also kept in last_run.txt (a failing run's lines survive a caller's pipeline).
$arguments = @($GameShaders, $Built, $settings[0], $settings[1], $settings[2], $settings[3])
$arguments += $(if ($Older -ne '') { $Older } else { '-' })
$arguments += @($Reference, $Today)
if ($Whole) { $arguments += $ownShaders }
if ($Multisampled) { $arguments += @('-', 'msaa') }
$lockModule = Join-Path $twTools 'lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $need = if ($Whole) { @{ NeedVramGb = 6; NeedRamGb = 8 } } else { @{ NeedVramGb = 8; NeedRamGb = 13 } }
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_thrones_ssr (GPU)' -Kind shared -SettleS 0 -Lock $Lock @need
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'thrones_ssr.exe') @arguments | Tee-Object -FilePath (Join-Path $testBuild "last_run_$Game.txt") | Tee-Object -Variable lines
  $code = $LASTEXITCODE
  if ($Fault) {
    # The lines but the last one, the verdict.
    $failed = @($lines -match '^FAIL' -notmatch '^FAIL \(B a smoke bar')
    $seen = @($failed -match $faults[$Fault].Fails).Count
    if ($code -eq 0 -or $seen -ne $faults[$Fault].Lines -or $failed.Count -ne $seen) {
      throw "The fault '$Fault': $seen of $($faults[$Fault].Lines) lines failed as they must, $($failed.Count - $seen) others"
    }
    "The fault '$Fault' was seen: $seen lines, no other"
  } elseif ($code -ne 0) {
    throw 'Thrones SSR test failed'
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
exit 0  # a planted fault ended its program with an error, as it must
