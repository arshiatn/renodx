# lifetimes.exe (lifetimes.cpp, R-2520 L-8): the checker of a helper's life time log, and its self test: right logs pass,
# each fault is caught by its own rule. CPU only (no GPU, no lock). -Logs: logs to judge after it (README.md).
param([string[]]$Logs = @(), [string]$Build = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_scene_lifetimes') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))  # the maintainer's excluded folder
$ErrorActionPreference = 'Stop'
$paths = @($Logs | ForEach-Object { (Resolve-Path -LiteralPath $_).Path })
$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
$vsRoot = & $vswhere -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $Build | Out-Null
Set-Location -LiteralPath $Build
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W4 "$PSScriptRoot\lifetimes.cpp" /Fe:lifetimes.exe
if ($LASTEXITCODE -ne 0) { throw 'lifetimes compile failed' }
& (Join-Path $Build 'lifetimes.exe') --selftest
if ($LASTEXITCODE -ne 0) { throw 'lifetimes self test failed' }
if ($paths.Count -ne 0) {
  & (Join-Path $Build 'lifetimes.exe') @paths
  if ($LASTEXITCODE -ne 0) { throw 'A log breaks a rule' }
}
