# Modded Auto Exposure's metering and Attila's points pass (tests.cpp) on the graphics card: one shared ticket of tools\tw's GPU
# lock (2 GB VRAM, 2 GB RAM) after everything is built, -NoLock: the caller holds it. The builds go through its build queue.
# -Faults: each planted fault too, in a mirror of the sources (the worktree is never written): the run must fail with a FAIL
# line of a bar it names.
# -GameCso: the game's shader (only read). -OutDir: where the programs are built and run (the maintainer's antivirus-excluded
# folder); else build\. RENODX_TW_TEST_STEP=build: built, not run.
param([string]$GameCso = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso\0x00016F65.ps_4_0.cso',
      [string]$OutDir = '', [switch]$Faults, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path $repairRoot 'build\tw_scene_exposure_test' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$buildLock = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\build_lock.py'
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & vswhere.exe -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
Set-Location -LiteralPath $OutDir

# The three shaders of `$Root`'s sources as CMakeLists.txt compiles them, into `$Folder`.
function Build-Shaders([string]$Root, [string]$Folder) {
  New-Item -ItemType Directory -Force -Path $Folder | Out-Null
  $source = Join-Path $Root 'src\games\twattila'
  foreach ($shader in @(@('exposure_histogram.cs_5_0.hlsl', 'cs_5_0', '5', 'exposure_histogram'), @('exposure_shown_white.cs_5_0.hlsl', 'cs_5_0', '5', 'exposure_shown_white'),
                        @('shaders\autoexposure00_0x00016F65.ps_4_0.hlsl', 'ps_4_0', '4', 'points'))) {
    & (Join-Path $repairRoot 'bin\fxc.exe') (Join-Path $source $shader[0]) /T $shader[1] /D "__SHADER_TARGET_MAJOR=$($shader[2])" /D __SHADER_TARGET_MINOR=0 `
      /Gec /nologo /O3 /Qstrip_reflect /E main /Fo (Join-Path $Folder "$($shader[3]).cso") | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$($shader[0]) did not compile" }
  }
}

function Build-Program([string]$Root, [string]$Exe) {
  $external = Join-Path $repairRoot 'external'
  & python -I -B $buildLock run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 `
    -Wno-deprecated-declarations /I $Root /I $repairRoot /I "$external\reshade" /I "$external\frozen\include" /I "$external\gtl\include" /I "$external\Detours\include" "$PSScriptRoot\tests.cpp" `
    "/Fo:$([IO.Path]::ChangeExtension($Exe, 'obj'))" "/Fe:$Exe" /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib user32.lib advapi32.lib | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "$Exe did not build" }
}

# The files' text replaced (exactly once), its replacement, the bars meant to see it.
$header = 'scene_exposure.hpp'
$points = 'shaders\autoexposure00_0x00016F65.ps_4_0.hlsl'
$faultList = @(
  @{ Name = 'share_to_the_end'; Bars = 'A1'; File = 'exposure_shown_white.cs_5_0.hlsl'; Old = '#define SHARE_HIGH 0.95f'; New = '#define SHARE_HIGH 1.0f' },
  @{ Name = 'share_from_the_start'; Bars = 'A1'; File = 'exposure_shown_white.cs_5_0.hlsl'; Old = '#define SHARE_LOW 0.80f'; New = '#define SHARE_LOW 0.0f' },
  @{ Name = 'donuts_own_range'; Bars = 'A2'; File = 'exposure_histogram.hlsli'; Old = "#define HISTOGRAM_MIN_LOG2 (-8.f)`n#define HISTOGRAM_STOPS 15.f"; New = "#define HISTOGRAM_MIN_LOG2 (-10.f)`n#define HISTOGRAM_STOPS 14.f" },
  @{ Name = 'mean_handed_over_as_it_is'; Bars = 'B1'; File = 'exposure_shown_white.cs_5_0.hlsl'; Old = '(light / pixels * (WHITE_POINT / exp2(EXPOSURE_BIAS)))'; New = '(light / pixels)' },
  # Wiring: the histogram not cleared; the drawn share dropped; the number in the maximum's place; the row not read.
  @{ Name = 'histogram_not_cleared'; Bars = 'A2 A6'; File = $header; Old = '  native->ClearUnorderedAccessViewUint(objects.histogram_uav.Get(), ZERO.data());'; New = '' },
  @{ Name = 'share_dropped'; Bars = 'A4'; File = $header; Old = '  native->CSSetConstantBuffers(12, 1, &share);'; New = '  share = nullptr; native->CSSetConstantBuffers(12, 1, &share);' },
  @{ Name = 'number_as_the_maximum'; Bars = 'B2'; File = $points; Old = '  r1.xy = r0.yz + -r0.zx;'
     New = "  if (AutoExposureHighlightProtection > 0.f && t_shown_white.Load(int3(0, 0, 0)) > 0.f) r0.y = min(r0.y, t_shown_white.Load(int3(0, 0, 0)));`n  r1.xy = r0.yz + -r0.zx;" },
  @{ Name = 'row_not_read'; Bars = 'B4'; File = $points; Old = 'if (AutoExposureHighlightProtection > 0.f && shown_white > 0.f)'; New = 'if (shown_white > 0.f)' }
)

$program = Join-Path $OutDir 'scene_exposure.exe'
Build-Shaders $repairRoot (Join-Path $OutDir 'cso')
Build-Program $repairRoot $program
$embedded = Join-Path $repairRoot 'build\twattila.include\embed'
if (Test-Path -LiteralPath $embedded) {
  foreach ($pair in @(@('exposure_histogram', 'exposure_histogram'), @('exposure_shown_white', 'exposure_shown_white'), @('points', '0x00016F65'))) {
    $ours = (Get-FileHash (Join-Path $OutDir "cso\$($pair[0]).cso")).Hash
    "$($pair[1]): the add-on's build has $(if ($ours -eq (Get-FileHash (Join-Path $embedded "$($pair[1]).cso")).Hash) { 'the same bytes' } else { throw "$($pair[1]) is not the add-on's: build it again" })"
  }
}
if ($Faults) {
  $mirror = Join-Path $OutDir 'fault_src'
  foreach ($folder in 'games\twattila', 'utils', 'shaders') {
    & robocopy (Join-Path $repairRoot "src\$folder") (Join-Path $mirror "src\$folder") *.h *.hpp *.hlsl *.hlsli /MIR /XD dlaa_helper /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
  }
  foreach ($fault in $faultList) {
    $file = Join-Path $mirror "src\games\twattila\$($fault.File)"
    $was = [IO.File]::ReadAllText($file)
    $text = $was.Replace("`r`n", "`n")
    if (([regex]::Matches($text, [regex]::Escape($fault.Old))).Count -ne 1) { throw "$($fault.Name): its text is not there exactly once" }
    [IO.File]::WriteAllText($file, $text.Replace($fault.Old, $fault.New))
    try {
      if ($fault.File -eq $header) { Build-Program $mirror (Join-Path $OutDir "$($fault.Name).exe") } else { Build-Shaders $mirror (Join-Path $OutDir "cso_$($fault.Name)") }
    } finally { [IO.File]::WriteAllText($file, $was) }
  }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { 'built, not run (RENODX_TW_TEST_STEP=build)'; exit 0 }

$failed = @()
$ticket = Enter-CardTicket 'tw_scene_exposure' 2 2 -NoLock:$NoLock
try {
  Invoke-OnCard $program @((Join-Path $OutDir 'cso'), $GameCso) -NoLock
  if ($LASTEXITCODE -ne 0) { $failed += "this tree: exit $LASTEXITCODE" }
  if ($Faults) {
    foreach ($fault in $faultList) {
      $exe = $program
      $folder = Join-Path $OutDir "cso_$($fault.Name)"
      if ($fault.File -eq $header) {
        $exe = Join-Path $OutDir "$($fault.Name).exe"
        $folder = Join-Path $OutDir 'cso'
      }
      $lines = @(Invoke-Fault $fault.Name { Invoke-OnCard $exe @($folder, $GameCso) -NoLock })
      $code = $LASTEXITCODE
      $seen = @($lines | Where-Object { $_ -match '^FAIL (\S+) ' -and ($fault.Bars -split ' ') -contains $Matches[1] })
      if ($code -ne 1 -or $seen.Count -eq 0) { $failed += "$($fault.Name): NOT SEEN by $($fault.Bars) (exit $code)"; $failed[-1] } else { "$($fault.Name): seen: $($seen[0])" }
    }
  }
} finally {
  if ($ticket) { Exit-GpuLock -Record $ticket | Out-Host }
}
if ($failed.Count) {
  $failed | ForEach-Object { "FAIL $_" }
  throw 'SCENE EXPOSURE: failed'
}
'SCENE EXPOSURE: ALL PASSED'
exit 0  # the last planted fault ended its program with an error, as it must
