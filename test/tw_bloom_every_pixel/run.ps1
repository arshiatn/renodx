# The bloom's bright pass over every pixel (tests.cpp) on the graphics card: one shared ticket of tools\tw's GPU lock (2 GB VRAM, 3 GB
# RAM) after everything is built, -NoLock: the caller holds it. The builds go through its build queue. Needs a twattila build's include
# folder (-Include, by default build\twattila.include).
# -Faults: each planted fault too, in a mirror of the sources (the worktree is never written): the run must fail with a FAIL line of a
# bar it names.
# -GameCso: the game's shrink (only read). -OutDir: where the programs are built and run (the maintainer's antivirus-excluded folder);
# else build\. RENODX_TW_TEST_STEP=build: built, not run.
param([string]$GameCso = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso\0x781681E4.ps_4_0.cso',
      [string]$OutDir = '', [string]$Include = '', [switch]$Faults, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path $repairRoot 'build\tw_bloom_every_pixel_test' }
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$buildLock = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\build_lock.py'
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & vswhere.exe -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
Set-Location -LiteralPath $OutDir

# The two builds of the bright pass of `$Root`'s sources as CMakeLists.txt compiles them, into `$Folder`.
function Build-Shaders([string]$Root, [string]$Folder) {
  New-Item -ItemType Directory -Force -Path $Folder | Out-Null
  $source = Join-Path $Root 'src\games\twattila'
  foreach ($shader in @(@('bloom_every_pixel.ps_4_0.hlsl', 'every_pixel'), @('shaders\bloom00_0xCB39FE73.ps_4_0.hlsl', 'shipped'))) {
    & (Join-Path $repairRoot 'bin\fxc.exe') (Join-Path $source $shader[0]) /T ps_4_0 /D __SHADER_TARGET_MAJOR=4 /D __SHADER_TARGET_MINOR=0 `
      /Gec /nologo /O3 /Qstrip_reflect /E main /Fo (Join-Path $Folder "$($shader[1]).cso") | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "$($shader[0]) did not compile" }
  }
}

function Build-Program([string]$Root, [string]$Exe) {
  $external = Join-Path $repairRoot 'external'
  & python -I -B $buildLock run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 `
    -Wno-deprecated-declarations /I $Root /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\gtl\include" `
    /I "$external\Detours\include" "$PSScriptRoot\tests.cpp" "/Fo:$([IO.Path]::ChangeExtension($Exe, 'obj'))" "/Fe:$Exe" `
    /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib user32.lib advapi32.lib | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "$Exe did not build" }
}

# The files' text replaced (exactly once), its replacement, the bars meant to see it.
$header = 'bloom_every_pixel.hpp'
$shader = 'shaders\bloom00_0xCB39FE73.ps_4_0.hlsl'
$bright = '        sum += covered.x * covered.y * BloomHighPassTap(float4(color, dot(color, float3(0.2126f, 0.7152f, 0.0722f))), r0.x);'
$covered = '        const float2 covered = min(float2(x, y) + 1.f, high) - max(float2(x, y), low);'
$faultList = @(
  # The mean first, the bright part behind it: small lamps are gone.
  @{ Name = 'mean_first'; Bars = 'L'; File = $shader; Old = $bright; New = '        sum += covered.x * covered.y * float4(color, 1.f);'
     Old2 = '    o0 = sum / (block.x * block.y);'
     New2 = '    sum /= block.x * block.y; o0 = BloomHighPassTap(float4(sum.rgb, dot(sum.rgb, float3(0.2126f, 0.7152f, 0.0722f))), r0.x);' },
  # Whole pixels, at most 16, as BloomHighPassAveraged takes them: at 4K one row in 19 is in no block.
  @{ Name = 'whole_pixels'; Bars = 'L P'; File = $shader; Old = $covered
     New = '        const float2 from = floor(low + 0.5f * block - 0.5f * min(round(block), 16.f) + 0.5f); const float2 covered = step(from, float2(x, y)) * step(float2(x, y), from + min(round(block), 16.f) - 1.f);' },
  @{ Name = 'alpha_as_luminance'; Bars = 'L E P'; File = $shader; Old = 'dot(color, float3(0.2126f, 0.7152f, 0.0722f))), r0.x);'; New = 't_scene.Load(int3(x, y, 0)).a), r0.x);' },
  @{ Name = 'below_no_light'; Bars = 'P'; File = $shader; Old = 'clamp(t_scene.Load(int3(x, y, 0)).rgb, 0.f, 65504.f)'; New = 'min(t_scene.Load(int3(x, y, 0)).rgb, 65504.f)' },
  @{ Name = 'endless'; Bars = 'P'; File = $shader; Old = 'clamp(t_scene.Load(int3(x, y, 0)).rgb, 0.f, 65504.f)'; New = 'max(t_scene.Load(int3(x, y, 0)).rgb, 0.f)' },
  @{ Name = 'drawn_part_not_read'; Bars = 'E'; File = $shader; Old = 'round(float2(scene_size) * FrameRenderShare())'; New = 'float2(scene_size)' },
  # Wiring: the share of whatever drew last; a stranger's picture taken; the game's view or constants not back; the switch always on.
  @{ Name = 'share_dropped'; Bars = 'E'; File = $header; Old = '    kept.share = view_share::internal::runtime.uploaded;'; New = '' },
  @{ Name = 'share_of_the_last_draw'; Bars = 'E'; File = $header; Old = '  view_share::internal::Bind(native, scene.share, reshade::api::pipeline_stage::pixel_shader);'
     New = '  view_share::internal::Bind(native, view_share::internal::runtime.uploaded, reshade::api::pipeline_stage::pixel_shader);' },
  @{ Name = 'any_picture'; Bars = 'W3'; File = $header; Old = '  if (read != scene.shrunk) scene.view.Reset();'; New = '' },
  @{ Name = 'view_not_back'; Bars = 'W1'; File = $header; Old = '            context->PSSetShaderResources(SCENE_SLOT, 1, bindings->view.GetAddressOf());'; New = '' },
  @{ Name = 'constants_not_back'; Bars = 'W1'; File = $header; Old = '            context->PSSetConstantBuffers(view_share::internal::SLOT, 1, bindings->constants.GetAddressOf());'; New = '' },
  @{ Name = 'always_on'; Bars = 'O'; File = $header; Old = "== 1 && value[0] == L'1';"; New = '<= 1;' }
)

$program = Join-Path $OutDir 'bloom_every_pixel.exe'
Build-Shaders $repairRoot (Join-Path $OutDir 'cso')
Build-Program $repairRoot $program
$embedded = Join-Path $Include 'embed'
foreach ($pair in @(@('every_pixel', 'bloom_every_pixel'), @('shipped', '0xCB39FE73'))) {
  $built = Join-Path $embedded "$($pair[1]).cso"
  if (-not (Test-Path -LiteralPath $built)) { throw "missing $built" }
  if ((Get-FileHash (Join-Path $OutDir "cso\$($pair[0]).cso")).Hash -ne (Get-FileHash $built).Hash) { throw "$($pair[1]) is not the add-on's: build it again" }
  "$($pair[1]): the add-on's build has the same bytes"
}
if ($Faults) {
  $mirror = Join-Path $OutDir 'fault_src'
  foreach ($folder in 'games\twattila', 'games\twrome2', 'mods', 'utils', 'shaders') {
    & robocopy (Join-Path $repairRoot "src\$folder") (Join-Path $mirror "src\$folder") *.h *.hpp *.hlsl *.hlsli /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
  }
  foreach ($fault in $faultList) {
    $file = Join-Path $mirror "src\games\twattila\$($fault.File)"
    $was = [IO.File]::ReadAllText($file)
    $text = $was.Replace("`r`n", "`n")
    foreach ($edit in @(@($fault.Old, $fault.New), @($fault.Old2, $fault.New2))) {
      if (-not $edit[0]) { continue }
      if (([regex]::Matches($text, [regex]::Escape($edit[0]))).Count -ne 1) { throw "$($fault.Name): its text is not there exactly once" }
      $text = $text.Replace($edit[0], $edit[1])
    }
    [IO.File]::WriteAllText($file, $text)
    try {
      if ($fault.File -eq $header) { Build-Program $mirror (Join-Path $OutDir "$($fault.Name).exe") } else { Build-Shaders $mirror (Join-Path $OutDir "cso_$($fault.Name)") }
    } finally { [IO.File]::WriteAllText($file, $was) }
  }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { 'built, not run (RENODX_TW_TEST_STEP=build)'; exit 0 }

$failed = @()
$ticket = Enter-CardTicket 'tw_bloom_every_pixel' 2 3 -NoLock:$NoLock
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
      $lines = @(Invoke-OnCard $exe @($folder, $GameCso) -NoLock)
      $code = $LASTEXITCODE
      $seen = @($lines | Where-Object { $_ -match '^FAIL (\S+) ' -and ($fault.Bars -split ' ') -contains $Matches[1] })
      if ($code -ne 1 -or $seen.Count -eq 0) { $failed += "$($fault.Name): NOT SEEN by $($fault.Bars) (exit $code)" } else { "$($fault.Name): seen: $($seen[0])" }
    }
  }
} finally {
  if ($ticket) { Exit-GpuLock -Record $ticket | Out-Host }
}
if ($failed.Count) {
  $failed | ForEach-Object { "FAIL $_" }
  throw 'BLOOM EVERY PIXEL: failed'
}
'BLOOM EVERY PIXEL: ALL PASSED'
exit 0  # the last planted fault ended its program with an error, as it must
