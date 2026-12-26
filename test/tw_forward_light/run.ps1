# Attila's forward shaders whose light is ours to give, each on the card with made-up inputs (tests.cpp's head: bar L0).
# -Programs: the folder of the shipped programs, HASH.cso; -Plant 1 to 6: a planted fault, the run must be red.
param([Parameter(Mandatory)][string]$Programs, [int]$Plant = 0, [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [int]$LimitS = 240,
      [string]$Out = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_forward_light') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$exe = Join-Path $Out 'forward_light.exe'
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  # The compiler's messages into compile.log (its warnings on stderr are no failure; its exit code is).
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:$exe /link d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
    ForEach-Object { "$_" } | Out-File (Join-Path $Out 'compile.log') -Encoding utf8
  $compiled = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  if ($compiled -ne 0) {
    Select-String -LiteralPath (Join-Path $Out 'compile.log') -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
    throw 'forward light test: compile failed (compile.log)'
  }
}
if ($Step -eq 'build') { exit 0 }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note "tw_forward_light (plant $Plant)" -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  $test = Start-Process -FilePath $exe -NoNewWindow -PassThru -ArgumentList "`"$Programs`"", $Plant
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
