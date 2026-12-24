# A placed draw's material at a ray's hit, end to end (tests.cpp has the cells, the bars and the planted faults), over the real bridge with
# the real helper. amd64, on the card. -Step build: the add-on's shaders and the exe (the build queue's part). -Helper: the folder of a
# built recorder helper (dlaa_helper\build.ps1 with RENODX_TW_RECORDER_BUILD), copied beside the test. -Step run -Cells: names,
# comma-separated ("draws record": with the planted fault, which must fail), under the ticket the caller holds.
param([ValidateSet('build', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [string]$Helper = '',
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$Cells = 'draws,draws record,draws half,kept,kept ring,kept half,kept gone,grow,debug,refused,refused late,refused_first,refused_rays,refused_growth,refused_reset')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path "$out\embed" | Out-Null
if ($Step -eq 'build') {
  $ErrorActionPreference = 'Continue'
  Remove-Item "$out\embed\shaders.h" -ErrorAction SilentlyContinue
  foreach ($shader in @(@('hit_texture_decode', 'cs_5_0'), @('hit_texture_decode_array', 'cs_5_0'), @('hit_texture_hash', 'cs_5_0'), @('hit_texture_hash_unorm', 'cs_5_0'), @('rt_surface_constants', 'vs_4_0'))) {
    $name, $model = $shader
    & "$root\bin\fxc.exe" /nologo /T $model /E main /O3 /WX /Qstrip_reflect /Fh "$out\embed\$name.h" /Vn "__$name" "$root\src\games\twattila\$name.$model.hlsl" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $name" }
    Add-Content -Encoding ascii "$out\embed\shaders.h" "#include `"./$name.h`""
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  $include = @($root, $out, "$root\external\reshade", "$root\external\reshade\include", "$root\external\Detours\include", "$root\external\frozen\include", "$root\external\gtl\include") | ForEach-Object { '/I', $_ }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /DNOMINMAX /DWIN32=1 -Wno-missing-field-initializers @include "$PSScriptRoot\tests.cpp" /Fe:placed_materials.exe /link d3d11.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib advapi32.lib
  if ($LASTEXITCODE -ne 0) { throw 'compile failed' }
  exit 0
}
if ($Helper) { Copy-Item -Force "$Helper\renodx-tw-dlaa64.exe", "$Helper\*.dll" $out; if (Test-Path "$Helper\D3D12") { Copy-Item -Recurse -Force "$Helper\D3D12" $out } }
foreach ($cell in $Cells -split ',') {
  & "$out\placed_materials.exe" $GameShaders ($cell -split ' ')
  $planted = $cell -match ' '
  if (($LASTEXITCODE -ne 0) -ne $planted -or $LASTEXITCODE -gt 1) { "FAILED: $cell"; exit 1 }
}
'ALL PASSED'
