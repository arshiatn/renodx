# The unified mode's ReSTIR PT module's settings and shared functions (tests.cpp: the gates), on the CPU and WARP (no GPU
# lock). Two programs: the tests and CONTROL_PT_PARAMS_NONRR's.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Rtxdi: RTXDI-Library's root (build\downloads' extracted b67f61cd). -Out: the programs' folder.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Out = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
# Test programs only in the maintainer's excluded folder.
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_pt' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
Set-Location -LiteralPath $Out
foreach ($program in @(@('rt_pt', @()), @('rt_pt_control', @('/DCONTROL_PT_PARAMS_NONRR')))) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS @($program[1]) `
    -Wno-invalid-offsetof "-imsvc$Rtxdi\Include" "$PSScriptRoot\tests.cpp" "$Rtxdi\Source\ReSTIRPT.cpp" "$Rtxdi\Source\RtxdiUtils.cpp" `
    "/Fe:$($program[0]).exe" /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "ReSTIR PT module test compile failed ($($program[0]))" }
}
foreach ($program in 'rt_pt', 'rt_pt_control') {
  "=== $program"
  & (Join-Path $Out "$program.exe") $repairRoot $Bin "$Rtxdi\Include" | Tee-Object -FilePath (Join-Path $Out "$program.txt")
  if ($LASTEXITCODE -ne 0) { throw "ReSTIR PT module test failed ($program)" }
}
'RT PT: every gate PASS'
