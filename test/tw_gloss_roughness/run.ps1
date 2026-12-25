# One roughness for the gloss of Attila's G-buffer (rr_specular.hlsli GlossRoughness, R-3030; tests.cpp: its bars and what must
# fail). amd64, on the card (never WARP) under a shared ticket of tools\tw's GPU lock (1 GB each, the least it takes).
# -OutDir: where the test is built and run (the maintainer's antivirus-excluded test folder, tools\tw\testbin). -Bin: the folder
# of dxcompiler.dll and dxil.dll. -Step build: the program alone (inside build_lock.py run); run: what it made; default both.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Bin = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:gloss_roughness.exe /link d3d12.lib dxgi.lib dxguid.lib bcrypt.lib
  if ($LASTEXITCODE -ne 0) { throw 'tests.cpp did not build' }
  if ($Step -eq 'build') { exit 0 }
}
Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_gloss_roughness (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
try {
  & (Join-Path $OutDir 'gloss_roughness.exe') $root $Bin | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
  $code = $LASTEXITCODE
} finally {
  Exit-GpuLock -Record $record
}
if ($code -ne 0) { throw "Gloss roughness: failed ($code)" }
'Gloss roughness: passed'
