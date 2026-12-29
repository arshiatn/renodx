# SDR Dithering (twattila/output_dither.hlsli) in Pharaoh's swap chain proxy shader on the graphics card (tests.cpp). No game.
# -Step build: the exe alone (the build queue); -Step run: the exe made before.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_sdr_dither') (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
# Pharaoh's shader before the change.
$before = Join-Path $OutDir 'before.hlsl'
$text = & git -C $repoRoot show 03c8c8e3f:src/games/twpharaohdynasties/swap_chain_proxy_pixel_shader.ps_5_x.hlsl
if ($LASTEXITCODE -ne 0) { throw 'The shader before the change was not found' }
[IO.File]::WriteAllLines($before, $text)
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repoRoot "$PSScriptRoot\tests.cpp" /Fe:sdr_dither.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'SDR Dithering test compile failed' }
}
if ($Step -ne 'build') {
  . (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
  Invoke-OnCard (Join-Path $OutDir 'sdr_dither.exe') $repoRoot, $before -Minutes 3 -VramGb 3 -RamGb 3
  if ($LASTEXITCODE -ne 0) { throw 'SDR Dithering test failed' }
}
