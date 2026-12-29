# Grass Fades Out's test (tests.cpp: bars and planted faults). -Step build (inside tools\tw's build_lock.py), then run (it takes its card ticket).
# -OutDir: the test program's folder.
param([string]$OutDir = '', [ValidateSet('build', 'run')][string]$Step = 'run')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$helper = Join-Path $repairRoot 'src\games\twattila\dlaa_helper'
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_grass_fade\$(Split-Path -Leaf $repairRoot)" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -eq 'build') {
  $words = foreach ($caller in @(@{ File = 'rt_place.cs_6_5.hlsl'; Name = 'STILL_COPY_STAYS'; Of = 'position' }, @{ File = 'rt_compact.cs_6_5.hlsl'; Name = 'SWAYING_COPY_STAYS'; Of = 'origin' })) {
    $asked = [regex]::Matches([IO.File]::ReadAllText((Join-Path $helper $caller.File)), "GrassInRange\($($caller.Of), [^;\r\n]*?sway_flags\)")
    if ($asked.Count -ne 1) { throw "$($caller.File) asks GrassInRange of $($caller.Of) $($asked.Count) times, not once" }
    "#define $($caller.Name) $($asked[0].Value)"
  }
  [IO.File]::WriteAllText((Join-Path $OutDir 'callers.hlsli'), ($words -join "`n") + "`n")
  Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'fade.hlsl'), (Join-Path $helper 'rt_sway.hlsli'), (Join-Path $helper 'rt_place_key.hlsli') -Destination $OutDir -Force
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX (Join-Path $PSScriptRoot 'tests.cpp') /Fe:grass_fade.exe /link d3d11.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'grass fade test compile failed' }
  return
}
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard -Exe (Join-Path $OutDir 'grass_fade.exe') -Arguments @($OutDir) -Minutes 3 -VramGb 1 -RamGb 1
if ($LASTEXITCODE -ne 0) { throw 'grass fade test failed' }
