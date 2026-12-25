# Warhammer III's spell waves, capture flags and campaign banners: their motion through the add-on's own code (twwarhammer3/placed_motion.hpp)
# on the card at 3840 x 2160, against the game's own vertex shaders (tests.cpp: the bars and the planted faults).
# -GameShaders: the game's dumped csos, only read. -Step shaders / build / run: the shaders alone (they need no build slot), the exe with them,
# or the run alone. The verdict: PASS or FAIL as verdict.txt's first word.
param([string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso', [string]$OutDir = '',
      [ValidateSet('all', 'shaders', 'build', 'run')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_wh3_placed_motion') (Split-Path -Leaf $repo) }
$embed = Join-Path $OutDir 'include\embed'
New-Item -ItemType Directory -Force -Path $embed | Out-Null
$verdict = Join-Path $OutDir 'verdict.txt'
$exe = Join-Path $OutDir 'wh3_placed_motion.exe'

if ($Step -in 'all', 'shaders', 'build') {
  Set-Content -LiteralPath $verdict -Value 'FAIL not run' -Encoding ascii
  $game = Join-Path $repo 'src\games\twwarhammer3'
  # The planted input shader: the motion drawn again is taken without the depth's match.
  $fault = Join-Path $OutDir 'fault\games\twwarhammer3'
  New-Item -ItemType Directory -Force -Path $fault | Out-Null
  $final = [IO.File]::ReadAllText((Join-Path $game 'motion_final.hlsli'))
  $match = 'MotionDepthMatches(MotionTexelDepth(redrawn), depth)'
  if (([regex]::Matches($final, [regex]::Escape($match))).Count -ne 1) { throw 'motion_final.hlsli has no single depth match: update run.ps1' }
  $tree = $repo.Replace('\', '/')
  foreach ($file in 'motion_final.hlsli', 'dlss_inputs.cs_5_0.hlsl') {
    $text = [IO.File]::ReadAllText((Join-Path $game $file)).Replace($match, 'true')
    $text = [regex]::Replace($text, '#include "((?!\./motion_final|motion_final)[^"]+)"', { param($found) "#include `"$tree/src/games/twwarhammer3/$($found.Groups[1].Value)`"" })
    [IO.File]::WriteAllText((Join-Path $fault $file), $text)
  }
  $sources = @(foreach ($name in 'motion_rigid_tidecall.vs_5_0', 'motion_rigid_capture_flag.vs_5_0', 'motion_rigid_texture_blend.vs_5_0', 'motion_record_rigid_tidecall.vs_5_0',
                 'motion_record_rigid_placed.vs_5_0', 'motion_wind.ps_5_0', 'motion_rigid.cs_5_0', 'dlss_inputs.cs_5_0', 'dlss_scaled_inputs.cs_5_0') {
    @{ Name = $name.Split('.')[0]; Target = $name.Split('.')[1]; File = Join-Path $game "$name.hlsl" }
  }) + @(@{ Name = 'dlss_inputs_no_match'; Target = 'cs_5_0'; File = Join-Path $fault 'dlss_inputs.cs_5_0.hlsl' })
  # The planted motion shaders: the motion files of both folders with one text changed, by its name behind theirs.
  $motion = @('motion_rigid_tidecall.vs_5_0', 'motion_rigid_capture_flag.vs_5_0', 'motion_rigid_texture_blend.vs_5_0', 'motion_rigid.cs_5_0')
  foreach ($plant in @(@{ Name = 'reach'; File = 'twwarhammer3\motion.hlsli'; From = '#define MOTION_PLACEMENT_REACH 3.f'; To = ''; Shaders = $motion },
                       @{ Name = 'turn'; File = 'twwarhammer3\motion.hlsli'; From = '#define MOTION_OWN_TURN'; To = ''; Shaders = $motion },
                       @{ Name = 'width'; File = 'twattila\motion.hlsli'; From = 'distance_squared < nearest * 0.99f || (distance_squared <= nearest * 1.01f && pose_apart < nearest_pose)'
                          To = 'distance_squared < nearest || (distance_squared == nearest && pose_apart < nearest_pose)'; Shaders = $motion },
                       @{ Name = 'sign'; File = 'twattila\motion_rigid.cs_5_0.hlsl'; From = '(turn ^ (turn >> 16))'; To = 'turn'; Shaders = @('motion_rigid.cs_5_0') })) {
    $root = Join-Path $OutDir "plant_$($plant.Name)\games"
    foreach ($copy in @(@{ Folder = 'twwarhammer3'; Files = 'motion*.hls*', 'placement_table.h' }, @{ Folder = 'twattila'; Files = 'motion.hlsli', 'motion_rigid.cs_5_0.hlsl' })) {
      New-Item -ItemType Directory -Force -Path (Join-Path $root $copy.Folder) | Out-Null
      foreach ($files in $copy.Files) { Copy-Item -Path (Join-Path $repo "src\games\$($copy.Folder)\$files") -Destination (Join-Path $root $copy.Folder) -Force }
    }
    $text = [IO.File]::ReadAllText((Join-Path $root $plant.File))
    if (([regex]::Matches($text, [regex]::Escape($plant.From))).Count -ne 1) { throw "$($plant.File) has not '$($plant.From)' once: update run.ps1" }
    [IO.File]::WriteAllText((Join-Path $root $plant.File), $text.Replace($plant.From, $plant.To))
    $sources += foreach ($name in $plant.Shaders) {
      @{ Name = "$($name.Split('.')[0])_$($plant.Name)"; Target = $name.Split('.')[1]; File = Join-Path $root "twwarhammer3\$name.hlsl" }
    }
  }
  $header = "#pragma once`n"
  foreach ($source in $sources) {
    $ErrorActionPreference = 'Continue'  # its warnings go to stderr
    $lines = & 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe' $source.File -T $source.Target /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 -E main /Vn "__$($source.Name)" /Fh (Join-Path $embed "$($source.Name).h") 2>&1
    if ($LASTEXITCODE -ne 0) { $lines | Out-Host; throw "fxc failed: $($source.File)" }
    $ErrorActionPreference = 'Stop'
    $header += "#include `"$($source.Name).h`"`n"
  }
  [IO.File]::WriteAllText((Join-Path $embed 'shaders.h'), $header)
  if ($Step -eq 'shaders') { 'shaders built'; exit 0 }
}
if ($Step -in 'all', 'build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I "$OutDir\include" /I $repo /I "$repo\external\reshade" /I "$repo\external\frozen\include" /I "$repo\external\Detours\include" /I "$repo\external\gtl\include" /I "$repo\external\json\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF "$repo\external\Detours\lib.X64\detours.lib" user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib advapi32.lib
  if ($LASTEXITCODE -ne 0) { throw 'tests.cpp did not build' }
  'built'
}
if ($Step -in 'all', 'run') {
  . (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
  try {
    $lines = @(Invoke-OnCard -Exe $exe -Arguments @($GameShaders) -Minutes 3.5 -VramGb 2 -RamGb 2 -NoLock:$NoLock)
  } catch {
    Set-Content -LiteralPath $verdict -Value "FAIL $_" -Encoding ascii
    throw
  }
  $code = $LASTEXITCODE
  $lines
  $passed = $code -eq 0 -and $lines -contains 'ALL PASS (0 failures)' -and @($lines -match '^PASS PLANTED ').Count -eq 19 -and @($lines -match '^PASS ').Count -eq 29
  Set-Content -LiteralPath $verdict -Value "$(if ($passed) { 'PASS' } else { 'FAIL' }) exit $code, $(@($lines -match '^PASS ').Count) arms as they must be, $(@($lines -match '^FAIL ').Count) not" -Encoding ascii
  if (-not $passed) { throw 'WARHAMMER III PLACED MOTION: failed' }
  'WARHAMMER III PLACED MOTION: ALL PASSED'
}
