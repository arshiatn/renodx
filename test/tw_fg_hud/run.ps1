# The HUD's own opacity as DLSS Frame Generation's UI alpha, through NGX itself (tests.cpp has the bars). amd64, no window. Expected about 1 minute on the
# card, stopped after 5. -Runtime: the folder of nvngx_dlssg.dll. -OutDir: where the program is built and run. -BuildOnly / -RunOnly: one half (a build
# slot is not held while the run waits for its ticket). -Text: the cells with text on the panel alone. Exit 16: NGX made no frame generation here (its code is said).
param([string]$OutDir = '', [string]$Runtime = '', [switch]$BuildOnly, [switch]$RunOnly, [switch]$Text)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$sdk = Join-Path $repairRoot 'external\DLSS'
if ($Runtime -eq '') { $Runtime = Join-Path $sdk 'lib\Windows_x86_64\rel' }
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = $(if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_fg_hud') (Split-Path -Leaf $repairRoot) })
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I "$sdk\include" "$PSScriptRoot\tests.cpp" /Fe:fg_hud.exe `
      /link /OPT:REF /OPT:ICF "$sdk\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib" user32.lib advapi32.lib shell32.lib version.lib d3d12.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'FG HUD test compile failed' }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $testBuild 'fg_hud.exe') (@($repairRoot, (Resolve-Path -LiteralPath $Runtime).Path) + @('text' | Where-Object { $Text })) -Minutes 5 -VramGb 4 -RamGb 3
exit $LASTEXITCODE
