# The guides before the trace in the games besides Attila (tests.cpp, R-3049): T1 the request's flag, cut out of rt_core.hpp, on the processor; T2 the
# sun light of Warhammer III and Shogun 2 by the games' own shaders against our guides on the graphics card. amd64.
# What the games' frames do (this frame's guides, not the last one's) is tested in tw_d1_rays, tw_d2_helper and tw_tales_unit.
# The games' shaders stay out of the repo: -Warhammer3, -Shogun2 name the folders of their .cso files (cut from the games' own packs).
# -Step build (inside build_lock), run; neither: both. The run holds a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it).
param([string]$OutDir = '', [ValidateSet('', 'build', 'run')][string]$Step = '', [string]$Lock = '', [switch]$NoLock,
      [string]$Warhammer3 = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso',
      [string]$Shogun2 = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_shogun2_pack\cso')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools "testbin\tw_early_guides\$(Split-Path -Leaf $root)" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'early_guides.exe'
if ($Step -ne 'run') {
  # T1's expression as rt_core.hpp has it, and the form before R-3049.
  $line = @([regex]::Matches([IO.File]::ReadAllText("$root\src\games\twattila\rt_core.hpp"), '(?m)^\s*\| (\(.*RT_SCENE_AO_GUIDES : 0u\))\s*$'))
  if ($line.Count -ne 1) { throw "rt_core.hpp sets RT_SCENE_AO_GUIDES on $($line.Count) lines, not one" }
  $before = '(((runtime.settings.ambient_half || (nrd && host.trace_guides != nullptr)) && host.guides_written()) ? dlaa_bridge::RT_SCENE_AO_GUIDES : 0u)'
  [IO.File]::WriteAllText("$OutDir\flag.inl", "uint32_t Now(bool nrd) { constexpr bool built_in_soft_sun = false; constexpr bool torches_from_tiles = false; return $($line[0].Groups[1].Value); }`nuint32_t Before(bool nrd) { return $before; }`n")
  # The guides, and each with a fault: changed copies, their other files the add-on's own.
  $guides = @(
    @{ Name = 'rr_guides'; Folder = 'twwarhammer3'; Bits = 'lit_behind ? GUIDE_LIT_BEHIND : GUIDE_GLINT'; Behind = 'lit_behind ? GUIDE_LIT_BEHIND : 0.f'; Flags = 'uint(round(material.a * 255.f))'; Colour = 'uint(round(colour.a * 255.f))' },
    @{ Name = 'rt_guides'; Folder = 'twshogun2completeedition'; Bits = 'foliage ? GUIDE_LIT_BEHIND : GUIDE_GLINT'; Behind = 'foliage ? GUIDE_LIT_BEHIND : 0.f'; Flags = 'uint(round(constants.a * 255.f))'; Colour = 'uint(round(gbuffer_colour[id.xy].a * 255.f))' })
  foreach ($guide in $guides) {
    $folder = "$root\src\games\$($guide.Folder)"
    $text = [IO.File]::ReadAllText("$folder\$($guide.Name).cs_5_0.hlsl")
    $forms = @(@('', '', ''), @('_no_glint', $guide.Bits, $guide.Behind), @('_no_foliage', $guide.Bits, 'GUIDE_GLINT'), @('_colour_flags', $guide.Flags, $guide.Colour))
    foreach ($form in $forms) {
      $source = "$OutDir\$($guide.Name)$($form[0]).hlsl"
      if ($form[1] -ne '' -and $text.Split([string[]]@($form[1]), [StringSplitOptions]::None).Count -ne 2) { throw "$($guide.Name) must say once: $($form[1])" }
      [IO.File]::WriteAllText($source, $(if ($form[1] -ne '') { $text.Replace($form[1], $form[2]) } else { $text }))
      & (Join-Path $root 'bin\fxc.exe') /nologo /T cs_5_0 /E main /O3 /Gec /I $folder /Fo "$OutDir\$($guide.Name)$($form[0]).cso" $source | Out-Host
      if ($LASTEXITCODE -ne 0) { throw "$($guide.Name)$($form[0]) did not compile" }
    }
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $OutDir "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link d3d11.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tw_early_guides: compile failed' }
  & $exe flag
  if ($LASTEXITCODE -ne 0) { throw 'tw_early_guides: T1 failed' }
}
if ($Step -ne 'build') {
  foreach ($folder in $Warhammer3, $Shogun2) { if (-not (Test-Path -LiteralPath $folder)) { throw "The game's shaders are not at $folder" } }
  $record = $null
  if (-not $NoLock) {
    Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_early_guides (GPU)' -Kind shared -SettleS 0 -Lock $Lock -NeedVramGb 1 -NeedRamGb 1
  }
  try {
    & $exe light $OutDir $Warhammer3 $Shogun2
    if ($LASTEXITCODE -ne 0) { throw 'tw_early_guides: T2 failed' }
  } finally {
    if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  }
}
exit 0
