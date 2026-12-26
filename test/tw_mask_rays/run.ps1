# The helper's alpha test and micromaps on the game's own masks (tests.cpp has the bars), over the real bridge with the real helper.
# amd64, on the card, 3840 x 2160. -Step build: shaders and exe (the build queue's part), -Helper: the folder of a built helper
# (dlaa_helper\build.ps1), copied beside the test. -Step run -Cells: names, comma-separated ("ramp fault": with the planted fault; "solid unjudged": a recorder's helper), under the ticket the caller holds.
param([ValidateSet('build', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [string]$Helper = '', [string]$Cells = 'gpu,cpu,moving,below,still,ramp,rewrite,waiting,grass,hundred,late,start,idle,solid')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path "$out\embed" | Out-Null
if ($Step -eq 'build') {
  $ErrorActionPreference = 'Continue'
  Remove-Item "$out\embed\shaders.h" -ErrorAction SilentlyContinue
  foreach ($name in 'hit_texture_decode', 'hit_texture_decode_array', 'hit_texture_hash', 'hit_texture_hash_unorm') {
    & "$root\bin\fxc.exe" /nologo /T cs_5_0 /E main /O3 /WX /Qstrip_reflect /Fh "$out\embed\$name.h" /Vn "__$name" "$root\src\games\twattila\$name.cs_5_0.hlsl" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $name" }
    Add-Content -Encoding ascii "$out\embed\shaders.h" "#include `"./$name.h`""
  }
  # Attila's grass capture, and the same without its nearest halves (cell grass's planted fault).
  $game = "$root\src\games\twattila"
  $define = '#define RT_CAPTURE_UV_NEAREST'
  $grass = Get-Content -Raw "$game\rt_capture_grass_sm4.vs_4_0.hlsl"
  if (-not $grass.Contains($define)) { throw 'the grass capture names no nearest halves' }
  Set-Content -Encoding ascii "$out\embed\grass_fault.hlsl" $grass.Replace($define, '')
  foreach ($made in @('grass', "$game\rt_capture_grass_sm4.vs_4_0.hlsl"), @('grass_fault', "$out\embed\grass_fault.hlsl")) {
    & "$root\bin\fxc.exe" /nologo /T vs_4_0 /E main /O3 /Qstrip_reflect /I $game /Fh "$out\embed\$($made[0]).h" /Vn "__$($made[0])" $made[1] | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($made[0])" }
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  $include = @($root, $out, "$root\external\reshade", "$root\external\reshade\include", "$root\external\Detours\include", "$root\external\frozen\include", "$root\external\gtl\include") | ForEach-Object { '/I', $_ }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /DNOMINMAX /DWIN32=1 -Wno-missing-field-initializers @include "$PSScriptRoot\tests.cpp" /Fe:mask_rays.exe /link d3d11.lib dxgi.lib dxguid.lib user32.lib advapi32.lib
  if ($LASTEXITCODE -ne 0) { throw 'compile failed' }
  exit 0
}
if ($Helper) { Copy-Item -Force "$Helper\renodx-tw-dlaa64.exe", "$Helper\*.dll" $out; if (Test-Path "$Helper\D3D12") { Copy-Item -Recurse -Force "$Helper\D3D12" $out } }
foreach ($cell in $Cells -split ',') {
  & "$out\mask_rays.exe" ($cell -split ' ')
  if ($LASTEXITCODE -ne 0) { "FAILED: $cell"; exit 1 }
}
'ALL PASSED'
