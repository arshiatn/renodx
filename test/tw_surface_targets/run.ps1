# What stands writes its own view depth beside the game's targets (tests.cpp: what, the bars), on the graphics card.
# -Step build: compiled alone, through the build queue; run: what is built, a ticket of the GPU lock each (-NoLock: the caller holds it):
# every listed shader (-Shaders: folders of .cso files), the binding, and each of -Frames ("draws" frames of the pass dump, as one text
# "<folder>,<folder>"; -Rounds 2: each made twice, for what needs last frame's), about 2 minutes a frame at 4K.
# -Include: the add-on's built shader headers (by default this tree's build\twattila.include).
param([string]$Include = '', [string]$OutDir = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string[]]$Frames = @(), [string[]]$Shaders = @(),
      [int]$Rounds = 1, [string]$Places = '', [double]$Minutes = 6, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$Frames = @($Frames -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$Shaders = @($Shaders -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools 'testbin\tw_surface_targets' }
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($Shaders.Count -eq 0) {
  $packs = Join-Path $tools 'testbin\scratch\coord_1218\shader_census\packs'
  $Shaders = @('D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', "$packs\twattila\cso", "$packs\twattila_tdd\cso")
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'surface_targets.exe'
if ($Step -ne 'run') {
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $repairRoot $Include
  if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "missing $Include\embed\shaders.h: build the add-on first, or -Include" }
  # The add-on's own table of moving vertex shaders.
  $addon = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\addon.cpp')) -replace "`r`n", "`n"
  $table = [regex]::Match($addon, '(?s)std::array<twattila::anti_aliasing::MotionShader, (\d+)>(\{\{\n.*?\n\}\})\);')
  if (-not $table.Success) { throw 'addon.cpp has no MOTION_SHADERS table' }
  [IO.File]::WriteAllText((Join-Path $OutDir 'motion_rows.inc'), "constexpr std::array<om::MotionShader, $($table.Groups[1].Value)> MOTION_ROWS = $($table.Groups[2].Value);`n")
  $external = Join-Path $repairRoot 'external'
  $nvapi = Join-Path $repairRoot 'build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e'
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 /DBEND_SSS_RACE_SLOTS=16 -Wno-deprecated-declarations -Wno-unused-function /I $repairRoot /I $OutDir /I $Include /I "$external\reshade" /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" /I "$external\json\include" /I $nvapi "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF `
    advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib (Join-Path $nvapi 'amd64\nvapi64.lib') "$external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw 'tw_surface_targets did not build' }
}
if ($Step -eq 'build') { return }
$failed = 0
Invoke-OnCard $exe (@('--patch') + $Shaders) -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock
$failed += [int]($LASTEXITCODE -ne 0)
Invoke-OnCard $exe @('--binding') -Minutes 1 -VramGb 1 -RamGb 1 -NoLock:$NoLock
$failed += [int]($LASTEXITCODE -ne 0)
foreach ($frame in $Frames) {
  $arguments = @('--frame', $frame, '--rounds', "$Rounds")
  if ($Places -ne '') { $arguments += @('--places', "$Places\$(Split-Path -Leaf $frame)") }
  Invoke-OnCard $exe $arguments -Minutes $Minutes -VramGb 8 -RamGb 5 -NoLock:$NoLock
  $failed += [int]($LASTEXITCODE -ne 0)
}
if ($failed -ne 0) { throw "tw_surface_targets failed ($failed of $(2 + $Frames.Count) runs)" }
"TW SURFACE TARGETS: PASS ($(2 + $Frames.Count) runs)"
