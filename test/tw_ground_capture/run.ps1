# Attila's ground in the rays against the drawn one (tests.cpp), on the GPU through the add-on's own Capture. Needs the Attila add-on's
# embedded shaders (<Tree>\build\twattila.include, after renodx-twattila.addon64) and the game's own shaders (-Code: the pack dump).
# -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin).
# -Step build | run: the two parts alone (the build queue's part: build). The run holds a shared ticket of tools/tw's GPU lock.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Code = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [string]$Include = '',
      [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
$ErrorActionPreference = 'Stop'
$testRoot = $PSScriptRoot
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I $Include /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:ground_capture.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Ground capture test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ground_capture (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 1.5
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $OutDir 'ground_capture.exe') $Code (Join-Path $repairRoot 'src\games\twattila') | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Ground capture test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
