# The drawn triangles' normals of the frame before, as the helper keeps them (tests.cpp), against the real helper on the graphics card.
# -Step build | run | all. -SdkLayers: a d3d12SDKLayers.dll with its D3D12Core.dll beside it; the helper then runs under D3D12's debug layer, and every line of
# it is told (its count at the end; -Strict: the layer must be on and none may come but #989, the newest layer's advice to ask for capabilities by
# ID3D12Device16::CheckFeatureSupport1). Those are the helper's own 8 questions at its start (rt_d3d12.hpp), asked as NVIDIA asks them [NV: NVRHI 648f745
# src/d3d12/d3d12-device.cpp:247-252]; the Windows SDK's header the helper is built with does not have the newer call.
param(
  # A folder with a build.ps1 helper made with RENODX_TW_RECORDER_BUILD set, and its runtime DLLs: the test runs there.
  [Parameter(Mandatory)][string]$RealHelper,
  [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
  [string]$SdkLayers = '',
  [switch]$Strict,
  [switch]$NoLock
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$folder = (Resolve-Path -LiteralPath $RealHelper).Path
$exe = Join-Path $folder 'kept_normals.exe'
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Push-Location $folder
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $root /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib bcrypt.lib
    if ($LASTEXITCODE -ne 0) { throw 'tw_kept_normals compile failed' }
  } finally { Pop-Location }
}
if ($Step -eq 'build') { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$log = Join-Path $folder 'renodx-tw-dlaa64.log'
Remove-Item -LiteralPath $log -ErrorAction SilentlyContinue
if ($SdkLayers -ne '') {
  $sdk = Join-Path $folder 'D3D12'
  if (Test-Path -LiteralPath $sdk -PathType Leaf) { Remove-Item -LiteralPath $sdk }
  New-Item -ItemType Directory -Force -Path $sdk | Out-Null
  foreach ($dll in 'D3D12Core.dll', 'd3d12SDKLayers.dll') { Copy-Item -LiteralPath (Join-Path (Split-Path -Parent $SdkLayers) $dll) -Destination $sdk -Force }
  $env:RENODX_TW_D3D12_DEBUG = '1'
}
try {
  Invoke-OnCard $exe -Minutes 15 -VramGb 5 -RamGb 4 -NoLock:$NoLock
  $code = $LASTEXITCODE
} finally { Remove-Item Env:RENODX_TW_D3D12_DEBUG -ErrorAction SilentlyContinue }
if ($SdkLayers -ne '') {
  $said = @(Select-String -LiteralPath $log -Pattern '\] D3D12: ' | ForEach-Object { $_.Line })
  $said | Select-Object -Unique -First 40
  $layer_on = @(Select-String -LiteralPath $log -SimpleMatch 'D3D12 debug layer on').Count -ne 0
  "Debug layer on: $layer_on; its lines: $($said.Count)"
  if ($Strict -and -not $layer_on) { throw 'The debug layer was not on: its silence proves nothing' }
  if ($Strict -and @($said | Where-Object { $_ -notmatch 'WARNING #989: ID3D12Device::CheckFeatureSupport is superseded' }).Count -ne 0) { throw 'The debug layer spoke' }
}
if ($code -ne 0) { throw 'tw_kept_normals failed' }
$global:LASTEXITCODE = 0
