# Rome Remastered's Correct Video Colors on the graphics card (tests.cpp, its bars): the shader the built add-on embeds, the one
# before the row (-Before: a git revision, default the base of the row's branch), the game's own bytes (-GameCso, only read)
# and the planted faults, each the working tree's shader with one text changed. Build renodx-twromeremastered.addon64 first.
# -OutDir: where the test exe and the csos go (default build\tw_romer_video_test). The game is 64-bit: amd64 only.
param([string]$Before = '75e97ec2e', [string]$GameCso = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twromeremastered_pack\cso\0x9F5860E1.ps_5_0.cso',
      [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OutDir) { $OutDir = Join-Path $root 'build\tw_romer_video_test' }
$trees = Join-Path $OutDir 'trees'
$game = 'src\games\twromeremastered'
$file = 'cutscene00_0x9F5860E1.ps_5_0.hlsl'
New-Item -ItemType Directory -Force -Path $trees | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
Set-Location -LiteralPath $OutDir
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root "$PSScriptRoot\tests.cpp" /Fe:romer_video.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered video test compile failed' }

# `$Source` compiled with the build's flags to <Name>.cso.
function Build-Shader([string]$Name, [string]$Source) {
  $ErrorActionPreference = 'Continue'  # its warnings go to stderr: the exit code counts
  & "$root\bin\fxc.exe" /nologo /T ps_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /O3 /Qstrip_reflect /E main /Fo (Join-Path $OutDir "$Name.cso") $Source 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: $Name" }
  Join-Path $OutDir "$Name.cso"
}

& git -C $root archive --format=tar -o (Join-Path $OutDir 'before.tar') $Before src/games/twromeremastered src/games/twattila src/shaders
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
# Windows' own tar: Git's, first on a bash caller's path, takes C: for a host.
& "$env:SystemRoot\System32\tar.exe" -xf (Join-Path $OutDir 'before.tar') -C $trees
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
$beforeCso = Build-Shader 'before' (Join-Path $trees "$game\shaders\$file")

$source = Join-Path $root "$game\shaders\$file"
$embedded = Join-Path $root 'build\twromeremastered.include\embed\0x9F5860E1.cso'
$afterCso = Build-Shader 'after' $source
if ((Get-FileHash $embedded).Hash -ne (Get-FileHash $afterCso).Hash) { throw "Build renodx-twromeremastered.addon64 again: $embedded is not the working tree's shader" }

$bt709 = 'float4(1.79274107f, 0.532909329f, 0.213248614f, 2.11240179f)'
$bt601 = 'float4(1.59602678f, 0.812967658f, 0.391762286f, 2.01723218f)'
$fullRange = 'float4(1.402f, 0.714136f, 0.344136f, 1.772f)'
$faults = [ordered]@{
  fault1_numbers_swapped   = @(@($bt709, 'NUMBERS'), @($bt601, $bt709), @('NUMBERS', $bt601))
  fault2_u_and_v_swapped   = @(@('t2.Sample(', 'PLANE('), @('t1.Sample(', 't2.Sample('), @('PLANE(', 't1.Sample('))
  fault3_size_of_u         = @(, @('t0.GetDimensions(', 't1.GetDimensions('))
  fault4_no_exception      = @(, @(' && !(video_size.x == 3840u && video_size.y == 1620u)', ''))
  fault5_wide_exception    = @(, @('(video_size.x == 3840u && video_size.y == 1620u)', '(video_size.x >= 3200u)'))
  fault6_height_left_out   = @(, @(' || video_size.y > 576u', ''))
  fault7_row_not_read      = @(, @('if (SI.video_bt709 != 0.f)', 'if (true)'))
  fault8_dead_in_hdr       = @(, @('if (SI.video_bt709 != 0.f)', 'if (SI.video_bt709 != 0.f && HDR < 1.f)'))
  fault9_black_kept        = @(, @('luma_black = 0.f;', ''))
  fault10_luma_gain_kept   = @(, @('luma_gain = 1.f;', ''))
  fault11_chroma_gain_kept = @(, @($fullRange, $bt601))
  fault12_any_width        = @(, @('video_size.x == 718u && ', ''))
  fault13_any_height       = @(, @(' && video_size.y == 320u', ''))
}
$text = [IO.File]::ReadAllText($source)
$faultCsos = foreach ($name in $faults.Keys) {
  $changed = $text.Replace('#include "../', "#include `"$($root.Replace('\', '/'))/$($game.Replace('\', '/'))/")
  foreach ($change in $faults[$name]) {
    if ($changed.Split([string[]]@($change[0]), 'None').Count -ne 2) { throw "${name}: '$($change[0])' is not there once" }
    $changed = $changed.Replace($change[0], $change[1])
  }
  [IO.File]::WriteAllText((Join-Path $OutDir "$name.hlsl"), $changed)
  Build-Shader $name (Join-Path $OutDir "$name.hlsl")
}
Invoke-OnCard (Join-Path $OutDir 'romer_video.exe') (@($beforeCso, $afterCso, $GameCso) + $faultCsos) -Minutes 2 -VramGb 3 -RamGb 3 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered video test failed' }
