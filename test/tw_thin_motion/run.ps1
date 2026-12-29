# Motion of thin moving things drawn wider, in the lab (tests.cpp has the arms and the bars). -Step build: the program into -Out, inside a build
# slot. -Step card: runs it there on the graphics card, untimed, under a shared ticket; -Dlls: a folder with NVIDIA's signed nvngx_dlss.dll.
param([ValidateSet('build', 'card')][string]$Step = 'card', [Parameter(Mandatory)][string]$Out, [string]$Dlls = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
if ($Step -eq 'build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $Out
  $includes = 'external\reshade', 'external\DLSS\include', 'external\frozen\include', 'external\gtl\include' | ForEach-Object { "/I$repoRoot\$_" }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS "/I$repoRoot" @includes "$PSScriptRoot\tests.cpp" /Fe:thin_motion.exe `
    /link /OPT:REF /OPT:ICF "$repoRoot\external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib" d3d11.lib d3dcompiler.lib dxgi.lib user32.lib advapi32.lib shell32.lib version.lib
  if ($LASTEXITCODE -ne 0) { throw 'thin motion test compile failed' }
  'BUILD OK'
  exit 0
}
if ($Dlls -ne '') { Copy-Item -LiteralPath (Join-Path $Dlls 'nvngx_dlss.dll') -Destination $Out -Force }
$env:RENODX_TW_TEST_NO_NEWER_MODELS = '1'
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
try {
  if (Test-Path -LiteralPath $lockModule) {
    Import-Module $lockModule -Force
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_thin_motion (GPU), untimed, about 2 min' -Kind shared -Busy -SettleS 0 -NeedVramGb 3 -NeedRamGb 1
  }
  Set-Location -LiteralPath $Out
  & (Join-Path $Out 'thin_motion.exe') $Out
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record | Out-Null }
}
"thin motion test: exit $code"
exit $code
