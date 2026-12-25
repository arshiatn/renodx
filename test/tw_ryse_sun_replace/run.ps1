# Ryse's Rays Replace Shadow Maps on the graphics card (tests.cpp): the sun's shadow mask channels hold the rays' and the clouds'
# shadow alone, the rest the game's bytes. Needs the add-on built. -Include: the folder with its built shader headers (default
# build\rysesonofrome.include; an older build's: a planted fault). -OutDir: where the exe goes. -Before: the commit whose two pixel
# shaders are "today's" (before the sun through ears and leaves). The planted faults are the working tree's shaders with one line
# changed. The run holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the caller already holds it.
# -NoCompile: run what is built (never the card's queue in a build slot: RENODX_TW_TEST_STEP=build first).
param([string]$Include = '', [string]$OutDir = '', [string]$Before = '75e97ec2e', [switch]$NoLock, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $root 'build\rysesonofrome.include' }
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_sun_replace_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$shaders = Join-Path $build 'shaders'
if (-not $NoCompile) {
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $root $Include
  $game = 'src\games\rysesonofrome'
  function Build-Pair([string]$Name, [string]$Folder) {
    $out = Join-Path $shaders $Name
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    foreach ($file in '0x52C5E003', 'rt_sun_keep') {
      & "$root\bin\fxc.exe" /nologo /T ps_5_0 /O3 /Fo (Join-Path $out "$file.cso") (Join-Path $Folder "$file.ps_5_0.hlsl") | Out-Null
      if ($LASTEXITCODE -ne 0) { throw "$Name\$file did not compile" }
    }
  }
  $sources = Join-Path $build 'sources'
  New-Item -ItemType Directory -Force -Path $sources | Out-Null
  & git -C $root archive --format=tar -o "$sources\today.tar" $Before src/games/rysesonofrome/0x52C5E003.ps_5_0.hlsl src/games/rysesonofrome/rt_sun_keep.ps_5_0.hlsl
  if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
  & "$env:SystemRoot\System32\tar.exe" -xf "$sources\today.tar" -C $sources
  if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
  Build-Pair 'today' (Join-Path $sources $game)
  # name, file, the line's text, the fault's
  $faults = @(
    @('seventh_power', 'sun_through.hlsli', 'root.b - (red_4 * red_4)', 'root.b - (red_4 * red * red * red)'),
    @('edge_left_out', 'sun_through.hlsli', 'toward_sun.xyz) > 0.f', 'toward_sun.xyz) >= 0.f'),
    @('slots_swapped', 'sun_through.hlsli',
      "through_normals : register(t6);  // the G-buffer's: the normal, how much comes through (over 0.504)`nTexture2D<float4> through_colours : register(t7);",
      "through_normals : register(t7);`nTexture2D<float4> through_colours : register(t6);"),
    @('always_kept', 'sun_through.hlsli', 'return keeps_maps != 0.f && ', 'return '),
    @('leaves_kept', 'sun_through.hlsli', 'through == THROUGH_SKIN;', 'through != 0u;'),
    @('keep_pass_forgotten', 'rt_sun_keep.ps_5_0.hlsl', ' && !KeepsMap(SunThrough(pixel))', ''),
    @('contact_on_through', '0x52C5E003.ps_5_0.hlsl', '((through == 0u) ? ', '((through != 9u) ? '))
  foreach ($fault in $faults) {
    $name, $changed, $from, $to = $fault
    $folder = Join-Path $sources $name
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    foreach ($file in '0x52C5E003.ps_5_0.hlsl', 'rt_sun_keep.ps_5_0.hlsl', 'sun_through.hlsli') {
      $text = [IO.File]::ReadAllText((Join-Path $root "$game\$file")).Replace("`r`n", "`n")
      if ($file -eq $changed) {
        if ($text.IndexOf($from) -lt 0 -or $text.IndexOf($from) -ne $text.LastIndexOf($from)) { throw "fault $name`: its text is not there once" }
        $text = $text.Replace($from, $to)
      }
      [IO.File]::WriteAllText((Join-Path $folder $file), $text)
    }
    Build-Pair $name $folder
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $build
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root /I $Include /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:ryse_sun_replace.exe /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib shell32.lib ole32.lib version.lib
  if ($LASTEXITCODE -ne 0) { throw 'Ryse sun replace test compile failed' }
}
Invoke-OnCard -Exe (Join-Path $build 'ryse_sun_replace.exe') -Arguments @($shaders) -Minutes 3 -VramGb 3 -RamGb 3 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Ryse sun replace test failed' }
