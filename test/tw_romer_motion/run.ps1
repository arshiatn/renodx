# Rome Remastered's object motion on the GPU (tests.cpp) with the add-on's own shaders (build\twromeremastered.include: build
# renodx-twromeremastered.addon64 first) and the game's (-Shaders: the folder with its 0x<hash>.vs_5_0.cso, not in the
# repository). amd64 only. -Fault <name>: a planted fault (tests.cpp EDITS and Fault): the run must fail (exit 1).
# -Fault cost: no fault, what 5,500 soldiers cost at 4K, on a device without the debug layer. position_sums.py: the shaders' sums
# against the game's, on the processor.
# -CompileOnly / -RunOnly: one half (the build under the build lock, the run under a shared ticket of the GPU lock).
param([string]$Shaders = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\romeremastered\rr_dxbc'), [string]$Fault = '', [string]$Build = '',
      [switch]$CompileOnly, [switch]$RunOnly, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = if ($Build) { $Build } else { Join-Path $repairRoot 'build\tw_romer_motion_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$exe = Join-Path $testBuild 'romer_motion.exe'
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Push-Location -LiteralPath $testBuild
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\build\twromeremastered.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:$exe /link /OPT:REF /OPT:ICF advapi32.lib user32.lib d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib "$repairRoot\external\Detours\lib.X64\detours.lib"
    if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered motion test compile failed' }
  } finally { Pop-Location }
}
if ($CompileOnly) { exit 0 }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (-not $NoLock -and (Test-Path -LiteralPath $lockModule)) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_romer_motion (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 3
}
try {
  $words = @($Shaders, $repairRoot)
  if ($Fault) { $words += $Fault }
  & $exe @words
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
exit $code
