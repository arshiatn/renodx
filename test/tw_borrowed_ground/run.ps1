# The ground's light that half see-through things borrow (tests.cpp's head: bars B1 to B7 and their planted faults), on the graphics card.
# -Dump: the game's shader files, 0xHASH.ps_5_0.cso. Needs a twattila build's include folder (the embedded shaders; the pass's own are
# compiled here from the tree): -Include, by default build\twattila.include. -Step build / run: one half (the build queue's part, the GPU lock's part).
param([string]$Dump = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [int]$LimitS = 240, [string]$Include = '',
      [string]$Out = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_borrowed_ground') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$exe = Join-Path $Out 'borrowed_ground.exe'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$external = Join-Path $repairRoot 'external'
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($Step -ne 'run') {
  . (Join-Path $PSScriptRoot '..\tw_tree_shaders.ps1')
  Write-TreeShaders (Join-Path $repairRoot 'src\games\twattila') $Include $Out (Get-BuildFxc $Include) 'borrowed_ground.cs_5_0', 'borrowed_ground_direct.cs_5_0', 'borrowed_light.ps_4_0'
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  # The compiler's messages into compile.log (its warnings on stderr are no failure; its exit code is).
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations "/I$Out" "/I$repairRoot" "/I$Include" "/I$external\reshade" "/I$external\frozen\include" "/I$external\Detours\include" "/I$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:$exe /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
    ForEach-Object { "$_" } | Out-File (Join-Path $Out 'compile.log') -Encoding utf8
  $compiled = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  if ($compiled -ne 0) {
    Select-String -LiteralPath (Join-Path $Out 'compile.log') -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
    throw 'borrowed ground test: compile failed (compile.log)'
  }
  & $exe $Dump compile  # the planted faults' shaders into the tests' shader cache, so none is compiled under the card's ticket
  if ($LASTEXITCODE -ne 0) { throw 'borrowed ground test: a planted fault has no place in the shader, or does not compile' }
}
if ($Step -eq 'build') { exit 0 }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_borrowed_ground' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  $test = Start-Process -FilePath $exe -NoNewWindow -PassThru -ArgumentList "`"$Dump`""
  $null = $test.Handle  # its exit code is kept only with a handle taken while it runs
  if (-not $test.WaitForExit($LimitS * 1000)) {
    Stop-Process -Id $test.Id -Force -Confirm:$false
    throw "stopped after $LimitS s (-LimitS)"
  }
  $code = $test.ExitCode
} finally {
  Exit-GpuLock -Record $record
}
exit $code
