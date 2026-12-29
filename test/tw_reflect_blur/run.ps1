# R-2538 H1 (tests.cpp): Attila's three reflection blur shaders (twattila\shaders\reflections_blur_*) against the game's own
# bytecode on the GPU at 3840 x 2160, full and half size, and the sky cube's copy (rt_environment_copy). Each is compiled from
# this tree with the build's flags (CMakeLists.txt's fxc branch).
# Bars (the brief's H1, written before any data; never loosened), target R32G32B32A32_FLOAT:
#  B1 no whole reflections bound (b10.y 0, or nothing bound at all): the game's bytes at every pixel.
#  B2 b10.y 1: a pixel the rays traced = t47 x the factor the game's own shader gives there on a flat reflection of 1, within
#     1/1024 relative (the first pass, X: t47 itself); a cut pixel (t47 0, 0, 0, 1) exactly 0; every other pixel (no mark;
#     water, traced from its own surface or not: ruled 12-25, before this row's run) the game's bytes. At half size that factor is taken with no occlusion (the
#     pass's o1.y 1 everywhere): no neighbour's stands on the rays' light.
#  B3 g_flags 4, 8 or 16: the game's bytes under the same flags; 2: as B2.
#  B4 the cube's copy: R11G11B10F's every texel exactly (NaN 0), BC1 within the format's own decode tolerance (D3D11.3
#     19.5.2), the texels past a smaller cube's side untouched; its alpha 0, 1 or, for seen_kind 2, the cover's own texel of the
#     same face, within a step of a half float. The cube the game's fog reads (R-2417), 1024, 1 and 100 a side, at 256 into slices
#     6 to 11: the mean of the texel's block, or the smaller cube's texel there, within a half float's step; slices 0 to 5 untouched.
#  B5 b10.y 1, water while its own reflections are off, a reflection of 1 with holes of 0, 0, 0 in the other surfaces (the cut
#     pixels and the sky): 1 (Y: x the game's factor) at every pixel of that water within 1/1024, however many holes its taps
#     meet; every other pixel without the mark the game's bytes. Too few pixels where the game's own taps meet one = a fail.
#  B6 (R-2757) t47 with the mark at 2 (the light holds its material) in half of the traced tiles: that light's own bytes there, no
#     factor (the first pass, X: 0, no light for the taps of the water beside it, 12-25), with b10.z 0, 1 and 2, the water's own
#     reflections on and off; every other pixel as with marks of 1, the water over marked ground too while they are off; b10.y's bit 2 alone (Squared Lobe behind the split): the
#     game's bytes. b10.z 2 on a flat reflection of 1: the game's factor within 1/1024 at every pixel.
#  B7 (R-2757, H8) the guides (aa_rr_guides_models) with g_shine_marks 1 (NVIDIA's) and 2 (the game's look): water -1; every other
#     pixel's fourth channel today's + 8 exactly where, for 1, reflectance or (off the skin) the specular colour is 0 in all channels,
#     for 2, the game's own second blur (0x81D33CEF, no occlusion) gives a reflection of 1 nothing in all channels; the normals
#     unchanged; with 0 today's. The F0 texture: (reflectance x the colour, on skin x 1) ^ (1 / 2.2) within 1/255, alpha 1 on water alone.
#  B8 (commit 1 of the roughness limit, RTX Remix's 1 % rule) B7's bars on dull surfaces (reflectance 0 to 24 / 255, some sky) with g_shine_marks 3 and 4
#     besides: + 8 also where, for 3, the larger of the specular albedo and of the Fresnel at the view is at most 0.01, for 4 the shine's share of the
#     reflectance is under 0.005, both by a formula written apart in the test, a pixel within 0.2 % of the limit left out (at most 1 % of them); never on
#     the sky or water; skin with a black mask keeps its ray where it shines. Every other guide (both albedos, F0, roughness, hit distance), in B7 too,
#     byte for byte what the shader without the two rules writes. NVIDIA room: none (tools\nvsdk\nv_rooms has light and pictures, no G-buffer of a game).
#  A half-size texel stands for the render pixel its reflection was made for (reflection_pixel.hlsli, 12-22).
#  CONTROLS, each must fail: one tap weight x 1.01 (each shader); the half-size X's mark and light read at pixel 2t + 1; the half-size Y without its Fresnel, and with the occlusion
#  on the rays' light; each Y's traced light without the factor; b10.y, g_flags, the mark, the water flag and the holes ignored
#  (each shader); B6 (each shader): the mark of 2 asked after b10.z 2, its form's number the centre's, b10.y read without its bits,
#  the game's factor (X: the light itself, not 0) on the light that holds its material, and the mark taken on water that keeps the game's own; the copy with one face for all, without its side test, with an alpha of always 1, and with the first face's cover in all, the fog's cube without its block, with the block's first texel alone,
#  over the reflections' own slices, and refused when it is smaller; B7: red alone, F0 in place of the
#  specular colour under the game's look, F0 without its power, water's alpha left 0, a sheet without its mark; B8: the specular albedo
#  asked alone, a limit of 0.001, a Fresnel that ends at 1, alpha in place of the roughness, a share of 0.05, the matte colour not squared, the specular albedo
#  0 where faint, F0 read twice (told, not judged: the driver's rounding), skin asked for NVIDIA's 1 alone, the sky marked, water's -1 with 1 alone.
# -OutDir: where the csos and the exe are built and run (tools\tw\testbin...); else build\. -Fxc / -ClangCl: the compilers (the
# build cache's). -GameShaders: the game's dumped csos, only read. -CompileOnly: build, run nothing; -RunOnly: run what stands in
# -OutDir (so no build slot is held while the run waits for the GPU), refused if a source changed since. The run holds a shared
# ticket of the GPU lock. Never on WARP: the bar is the card's bytes.
param([string]$OutDir = '', [string]$Fxc = 'D:\Dev\renodx\bin\fxc.exe', [string]$ClangCl = 'C:\Program Files\LLVM\bin\clang-cl.exe',
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$Lock = '', [switch]$NoLock, [switch]$CompileOnly, [switch]$RunOnly)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$twattila = Join-Path $repairRoot 'src\games\twattila'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_reflect_blur_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
. (Join-Path $PSScriptRoot '..\source_stamp.ps1')
$stamp = Join-Path $testBuild 'sources.txt'
$sources = @($PSCommandPath, (Join-Path $PSScriptRoot 'tests.cpp'), (Join-Path $twattila 'rt_environment_copy.cs_5_0.hlsl'), (Join-Path $twattila 'reflection_pixel.hlsli')) +
    ('aa_rr_guides.cs_5_0.hlsl', 'aa_rr_guides_models.cs_5_0.hlsl', 'material_id.hlsli', 'rr_specular.hlsli', 'rt_reflection.hlsli', 'rt_reflection_blur.hlsli' | ForEach-Object { Join-Path $twattila $_ }) +
    (Get-ChildItem -LiteralPath (Join-Path $twattila 'shaders') -Filter 'reflections_blur_*.hlsl').FullName

if ($RunOnly) {
  Assert-SourceStamp $stamp $sources
} else {
Remove-Item -LiteralPath $stamp -ErrorAction SilentlyContinue
function Build-Shader([string]$Name, [string]$Target, [string]$Text) {
  $source = Join-Path $testBuild "$Name.hlsl"
  [System.IO.File]::WriteAllText($source, $Text)
  $arguments = @($source, '/T', $Target, '/I', $twattila, '/I', (Join-Path $twattila 'shaders'), '/D',
                 "__SHADER_TARGET_MAJOR=$($Target[3])", '/D', '__SHADER_TARGET_MINOR=0', '/DNDEBUG', '/Gec', '/nologo', '/O3',
                 '/Qstrip_reflect', '/E', 'main', '/Fo', (Join-Path $testBuild "$Name.cso"))
  # fxc's warnings go to stderr, which Windows PowerShell would turn into errors here.
  $ErrorActionPreference = 'Continue'
  $log = & $Fxc @arguments 2>&1
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "Compile failed: $Name`n$($log -join "`n")" }
}
# A planted fault: the text must be there exactly once.
function Edit-Once([string]$Text, [string]$Old, [string]$New) {
  if ($Text.Split([string[]]@($Old), 'None').Count -ne 2) { throw "Not there exactly once: $Old" }
  $Text.Replace($Old, $New)
}
$read = { param($path) [System.IO.File]::ReadAllText($path).Replace("`r`n", "`n") }
$blurInclude = & $read (Join-Path $twattila 'rt_reflection_blur.hlsli')
$includeLine = '#include "../rt_reflection_blur.hlsli"'
$inPass = @{
  unwhole = @('(rt_reflection_flags.y & 1u) == 0u || ', '')
  flags = @(' || RtWholeBarred(pass_flags)', '')
  water = @('& 4u) != 0u', '& 4u) == 8u')
  mark = @('RtTracedHere(render_pixel, 0.f) ? RT_BLUR_NONE : RT_BLUR_GAME', 'RT_BLUR_NONE')
  empty = @('return RT_BLUR_LIT;', 'return RT_BLUR_GAME;')
  material_late = @('(rt_reflection_flags.y & 1u) != 0u && !RtWholeBarred(pass_flags) && t_rt_reflection', 'rt_reflection_flags.z != 2u && (rt_reflection_flags.y & 1u) != 0u && !RtWholeBarred(pass_flags) && t_rt_reflection')
  material_centre = @('RT_BLUR_MATERIAL = 4u;', 'RT_BLUR_MATERIAL = 3u;')
  material_water = @(' && !games_water', '')
  material_split = @('(rt_reflection_flags.y & 1u) != 0u && !RtWholeBarred(pass_flags) && t_rt_reflection', 'rt_reflection_flags.y != 0u && !RtWholeBarred(pass_flags) && t_rt_reflection')
}
$blurs = [ordered]@{
  x = @{ file = 'reflections_blur_x_0xAEA114D4'; own = @{ corner = @('ReflectionPixel(uint2(v0.xy), g_buffers_scale, g_viewport_dimensions.xy)', 'v0.xy / g_buffers_scale')
                                                          material_factor = @('o0.xyz = 0.f;', 'o0.xyz = t_rt_reflection.Load(int3(rt_pixel, 0)).rgb;') } }
  y = @{ file = 'reflections_blur_y_0xEAF8F13B'; own = @{ factor = @('.rgb * (r3.yyy * r2.xyz)', '.rgb')
                                                       material_factor = @('Load(int3(v0.xy, 0)).rgb;', 'Load(int3(v0.xy, 0)).rgb * (r3.yyy * r2.xyz);') } }
  y_half = @{ file = 'reflections_blur_y_half_0x81D33CEF'
              own = @{ fresnel = @('r0.x = r3.y * r0.x;', 'r0.x = r3.y;')
                       occlusion = @("    r3.y = 1.f;`n", '')
                       factor = @('o0.xyz = r3.xzw * r0.xyz;', 'o0.xyz = (rt_blur == RT_BLUR_NONE) ? r3.xzw : (r3.xzw * r0.xyz);')
                       material_factor = @('rt_blur == RT_BLUR_MATERIAL', 'false') } }
}
foreach ($blur in $blurs.Keys) {
  $text = & $read (Join-Path $twattila "shaders\$($blurs[$blur].file).ps_4_0.hlsl")
  Build-Shader $blur 'ps_4_0' $text
  Build-Shader "$blur.weight" 'ps_4_0' (Edit-Once $text '{0.05f, 0.09f, 0.12f, 0.15f, 0.16f' '{0.05f, 0.09f, 0.12f, 0.1515f, 0.16f')
  foreach ($fault in $blurs[$blur].own.Keys) {
    Build-Shader "$blur.$fault" 'ps_4_0' (Edit-Once $text $blurs[$blur].own[$fault][0] $blurs[$blur].own[$fault][1])
  }
  foreach ($fault in $inPass.Keys) {
    $faulty = Edit-Once $blurInclude $inPass[$fault][0] $inPass[$fault][1]
    Build-Shader "$blur.$fault" 'ps_4_0' (Edit-Once $text $includeLine $faulty)
  }
}
$copy = & $read (Join-Path $twattila 'rt_environment_copy.cs_5_0.hlsl')
Build-Shader 'copy' 'cs_5_0' $copy
Build-Shader 'copy.face' 'cs_5_0' (Edit-Once $copy 'id.z, 0)).rgb' '0, 0)).rgb')
Build-Shader 'copy.seen_one' 'cs_5_0' (Edit-Once $copy '(seen_kind == 2u) ? seen.Load(int4(id, 0)) : float(seen_kind)' '1.f')
Build-Shader 'copy.seen_face' 'cs_5_0' (Edit-Once $copy 'seen.Load(int4(id, 0))' 'seen.Load(int4(id.xy, 0, 0))')
Build-Shader 'copy.side' 'cs_5_0' (Edit-Once $copy 'if (any(id.xy >= side)) return;' '')
Build-Shader 'copy.block' 'cs_5_0' (Edit-Once $copy 'block = max(from / side, 1u);' 'block = 1u;')
Build-Shader 'copy.first' 'cs_5_0' (Edit-Once $copy 'uint2(texel % block, texel / block)' '0u')
Build-Shader 'copy.slice' 'cs_5_0' (Edit-Once $copy 'first_slice + id.z' 'id.z')
Build-Shader 'copy.small' 'cs_5_0' (Edit-Once $copy 'if (any(id.xy >= side)) return;' 'if (any(id.xy >= side) || (cube_side != 0u && cube_side < side)) return;')
$models = & $read (Join-Path $twattila 'aa_rr_guides_models.cs_5_0.hlsl')
$guides = & $read (Join-Path $twattila 'aa_rr_guides.cs_5_0.hlsl')
Build-Shader 'guides' 'cs_5_0' $models
$guideFaults = [ordered]@{
  red = @('any(material.rgb > 0.f)', 'any(material.rrr > 0.f)')
  f0 = @('(skin && g_shine_marks != SHINE_MARKS_GAME)', 'skin')
  gamma = @('pow(max(colour.a, 0.f), 1.f / 2.2f) * pow(max(skin ? (float3)1.f : material.rgb, 0.f), 1.f / 2.2f)', 'f0')
  water = @('water ? 1.f : 0.f);', '0.f);')
  sheet = @('(MaterialIsSheet(game_stencil[id.xy].g) ? GUIDE_SHEET : 0.f) + ', '')
  plain = @('(!shines || faint)', '!shines')  # no fault: B7's and B8's own measure of the other guides
  faint_albedo = @('max(shine, fresnel) <= 0.01f', 'shine <= 0.01f')
  faint_limit = @('max(shine, fresnel) <= 0.01f', 'max(shine, fresnel) <= 0.001f')
  faint_far = @('(saturate((50.f * colour.a) * tint.g) - head_on)', '(1.f - head_on)')
  faint_alpha = @('const float shine = dot(specular, luminance);', 'const float shine = dot(RrSpecularAlbedo(colour.a * tint, linear_roughness * linear_roughness, n_dot_v), luminance);')
  share_limit = @('0.005f * (shine', '0.05f * (shine')
  share_matte = @('dot(diffuse, luminance)', 'dot(colour.rgb, luminance)')
  albedo_dark = @('(shine + dot(diffuse, luminance)));', "(shine + dot(diffuse, luminance)));`n  if (faint) specular_albedo[id.xy] = 0.f;")
  f0_twice = @('colour.a * dot(tint, luminance)', 'dot(f0, luminance)')
  skin = @('(skin && g_shine_marks != SHINE_MARKS_GAME)', '(skin && g_shine_marks == 1u)')
  sky = @('!sky && (!shines', '(!shines')
  water_left = @('(g_shine_marks != 0u && water)', '(g_shine_marks == 1u && water)')
}
foreach ($fault in $guideFaults.Keys) {
  Build-Shader "guides.$fault" 'cs_5_0' (Edit-Once $models '#include "./aa_rr_guides.cs_5_0.hlsl"' (Edit-Once $guides $guideFaults[$fault][0] $guideFaults[$fault][1]))
}

$ErrorActionPreference = 'Continue'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $testBuild
& $ClangCl --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W3 (Join-Path $PSScriptRoot 'tests.cpp') `
    /Fe:reflect_blur.exe /link d3d11.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'tw_reflect_blur compile failed' }
Save-SourceStamp $stamp $sources
}
if ($CompileOnly) {
  "Built $testBuild\reflect_blur.exe and its csos (-CompileOnly: not run)."
  exit 0
}
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_reflect_blur (GPU)' -Kind shared -SettleS 0 -Lock $Lock -NeedVramGb 3 -NeedRamGb 2
}
try {
  & (Join-Path $testBuild 'reflect_blur.exe') $GameShaders $testBuild | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
exit $code
