# Attila's sss_bend against Bend's header as Creative Assembly ships it in Total War: SHOGUN 2 (tests.cpp, R-978): on the
# graphics card at 3840 x 2160 (tw_run_on_card.ps1's shared ticket; -NoLock: the caller holds it). -OutDir: another folder for its files. -Pack: Shogun 2's data\shaders.pack (read only); the header is taken out of it
# unchanged into the test's folder (the game's file: never committed).
param([string]$Pack = 'D:\Games\Total War SHOGUN 2 Complete Edition\data\shaders.pack', [string]$OutDir = '',
      [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_bend_source'
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bend_source') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
# The pack stores the header as plain text: from '#ifndef BEND_SSS_GPU_H' to the NUL after it.
$bytes = [IO.File]::ReadAllBytes($Pack)
$text = [Text.Encoding]::GetEncoding(28591).GetString($bytes)
$start = $text.IndexOf('#ifndef BEND_SSS_GPU_H')
if ($start -lt 0) { throw "no bend_sss_gpu.h text in $Pack" }
$end = $text.IndexOf([char]0, $start)
$header = Join-Path $testBuild 'ca_bend_sss_gpu.h'
[IO.File]::WriteAllBytes($header, $bytes[$start..($end - 1)])
"CA's header: $($end - $start) bytes from $Pack at $start"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$ErrorActionPreference = 'Continue'
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:bend_source.exe /link d3d11.lib d3dcompiler.lib dxguid.lib dxgi.lib 2>&1 | ForEach-Object { "$_" }
if ($LASTEXITCODE -ne 0) { throw 'Bend source test compile failed' }
'tw_bend_source: expected 0.1 min on the card, stopped after 60 s'
Invoke-OnCard (Join-Path $testBuild 'bend_source.exe') @($repairRoot, $header) -Minutes 1 -VramGb 2 -RamGb 2 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw "Bend source test failed (exit $LASTEXITCODE)" }
