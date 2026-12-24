# Warhammer III's depth of field without noise on the card, against the game's own bytes and a plain sum (tests.cpp).
# -GameShaders: the game's dumped csos, only read. The planted faults: our shaders copied into the output folder, one value changed each.
# -Step shaders / build / run: the shaders alone (they need no build slot), all but the run, or the run alone. -Picture <raw RGBA32F>,<width>,<height>:
# also one picture under the game's blur and under ours. The verdict: PASS or FAIL as verdict.txt's first word.
param([string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso', [string]$OutDir = '',
      [ValidateSet('all', 'shaders', 'build', 'run')][string]$Step = 'all', [string]$Picture = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_wh3_dof') (Split-Path -Leaf (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$verdict = Join-Path $OutDir 'verdict.txt'
$exe = Join-Path $OutDir 'wh3_dof.exe'
$ours = Join-Path $OutDir 'ours'
$faults = Join-Path $OutDir 'faults'

# Old = New once in File; the bar that must see it.
$faultList = @(
  @{ Name = 'block_totals_left_out'; Bar = 'B1'; File = 'twattila\disc_blur.hlsli'; Old = 'if (crosses) span = table.Load(int3(block.x * DISC_COLUMNS + DISC_BLOCK, row, 0));'; New = 'if (crosses) span = 0.f;' }
  @{ Name = 'table_read_half_a_texel_off'; Bar = 'B1'; File = 'twattila\disc_blur.hlsli'; Old = 'part = offset - texel;'; New = 'part = offset - texel + 0.5f;' }
  @{ Name = 'coverage_not_divided'; Bar = 'B1'; File = 'twwarhammer3\shaders\dofbg00_0xC7EBC4DD.cs_5_0.hlsl'; Old = 'background.rgb / background.a'; New = 'background.rgb' }
  @{ Name = 'first_column_not_zero'; Bar = 'B1'; File = 'twattila\disc_table.hlsli'; Old = 'u_table[column] = 0.f;'; New = 'u_table[column] = 0.5f;' }
  @{ Name = 'radius_without_the_half'; Bar = 'B2'; File = 'twwarhammer3\dof_radius.hlsli'; Old = '0.5f * blur * output_size.y'; New = 'blur * output_size.y' }
  @{ Name = 'width_at_the_rows_middle'; Bar = 'B2'; File = 'twattila\disc_blur.hlsli'; Old = 'float3(1.f, 4.f, 1.f) / 6.f'; New = 'float3(0.f, 1.f, 0.f)' }
  @{ Name = 'size_not_rounded'; Bar = 'B6'; File = 'twwarhammer3\shaders\dof00_0x6307144B.cs_5_0.hlsl'; Old = 'round(image_size * render_scale)'; New = 'image_size * render_scale' }
)

function Compile([string]$Source, [string]$Out, [string[]]$Defines = @()) {
  $ErrorActionPreference = 'Continue'  # its warnings go to stderr
  $lines = & 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe' $Source -T cs_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG @Defines /Gec /nologo /O3 /Qstrip_reflect -E main -Fo $Out 2>&1
  if ($LASTEXITCODE -ne 0) { $lines | Out-Host; throw "fxc failed: $Source" }
}
function Compile-Ours([string]$Games, [string]$Out) {
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Compile "$Games\twwarhammer3\shaders\dof00_0x6307144B.cs_5_0.hlsl" "$Out\dof00.cso"
  Compile "$Games\twwarhammer3\shaders\dofbg00_0xC7EBC4DD.cs_5_0.hlsl" "$Out\dofbg00.cso"
  Compile "$Games\twwarhammer3\dof_any.cs_5_0.hlsl" "$Out\dof_any.cso"
  Compile "$Games\twwarhammer3\disc_table.cs_5_0.hlsl" "$Out\disc_table.cso"
}

if ($Step -ne 'run') {
  Set-Content -LiteralPath $verdict -Value 'FAIL not run' -Encoding ascii
  $games = Join-Path $repo 'src\games'
  $tree = "$($repo.Replace('\', '/'))/src"
  Compile-Ours $games $ours
  Compile "$PSScriptRoot\reference.cs_5_0.hlsl" "$ours\reference.cso"
  Compile "$PSScriptRoot\reference.cs_5_0.hlsl" "$ours\reference_masked.cso" @('/DMASKED')
  Compile "$PSScriptRoot\accumulate.cs_5_0.hlsl" "$ours\accumulate.cso"
  foreach ($fault in $faultList) {
    $copy = Join-Path $faults "$($fault.Name)\games"
    foreach ($file in 'twattila\disc_blur.hlsli', 'twattila\disc_table.hlsli', 'twwarhammer3\shared.h', 'twwarhammer3\dof_radius.hlsli', 'twwarhammer3\dof_any.cs_5_0.hlsl',
             'twwarhammer3\disc_table.cs_5_0.hlsl', 'twwarhammer3\shaders\dof00_0x6307144B.cs_5_0.hlsl', 'twwarhammer3\shaders\dofbg00_0xC7EBC4DD.cs_5_0.hlsl') {
      $text = [IO.File]::ReadAllText((Join-Path $games $file))
      $text = $text.Replace('"../../shaders/renodx.hlsl"', "`"$tree/shaders/renodx.hlsl`"").Replace('"../twattila/frame_gamma.hlsli"', "`"$tree/games/twattila/frame_gamma.hlsli`"")
      if ($file -eq $fault.File) {
        if (([regex]::Matches($text, [regex]::Escape($fault.Old))).Count -ne 1) { throw "$($fault.Name): its text is not in $file exactly once" }
        $text = $text.Replace($fault.Old, $fault.New)
      }
      New-Item -ItemType Directory -Force -Path (Split-Path (Join-Path $copy $file)) | Out-Null
      [IO.File]::WriteAllText((Join-Path $copy $file), $text)
    }
    Compile-Ours $copy (Join-Path $faults $fault.Name)
  }
  if ($Step -eq 'shaders') { 'shaders built'; exit 0 }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $PSScriptRoot /I "$repo\external\reshade" /I "$repo\external\frozen\include" /I "$repo\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib dxguid.lib user32.lib advapi32.lib
  if ($LASTEXITCODE -ne 0) { throw 'tests.cpp did not build' }
  'built'
}
if ($Step -ne 'build') {
  . (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
  $arguments = @($GameShaders, $ours, $faults) + @($faultList | ForEach-Object { $_.Name; $_.Bar })
  if ($Picture -ne '') { $arguments += @('picture') + @($Picture -split ',') + @($OutDir) }
  try {
    $lines = @(Invoke-OnCard -Exe $exe -Arguments $arguments -Minutes 3.5 -VramGb 1.5 -RamGb 1 -NoLock:$NoLock)
  } catch {
    Set-Content -LiteralPath $verdict -Value "FAIL $_" -Encoding ascii
    throw
  }
  $code = $LASTEXITCODE
  $lines
  $passed = $code -eq 0 -and $lines -contains 'ALL PASS (0 failures)' -and @($lines -match '^PASS B1 ').Count -eq 32 -and @($lines -match '^PASS B2 ').Count -eq 22 -and @($lines -match '^PASS fault ').Count -eq $faultList.Count
  Set-Content -LiteralPath $verdict -Value "$(if ($passed) { 'PASS' } else { 'FAIL' }) exit $code, $(@($lines -match '^PASS ').Count) bars held, $(@($lines -match '^FAIL ').Count) not" -Encoding ascii
  if (-not $passed) { throw 'WARHAMMER III DEPTH OF FIELD: failed' }
  'WARHAMMER III DEPTH OF FIELD: ALL PASSED'
}
