# Rome Remastered's Gamma Correction row on the GPU (tests.cpp): the shaders before it (-Before: a git revision, default the
# base of the row's branch) and the working tree's, both compiled here with the build's flags. -BuildDir: where the test exe
# and the csos go (default build\tw_romer_gamma_test). The game is 64-bit: amd64 only.
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -NoLock: the caller already holds the GPU lock.
param([string]$Before = '14552e83a', [string]$BuildDir = '', [string]$Lock = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($BuildDir -eq '') { $BuildDir = Join-Path $repairRoot 'build\tw_romer_gamma_test' }
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $BuildDir
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$PSScriptRoot\tests.cpp" /Fe:romer_gamma.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered gamma test compile failed' }
$beforeRoot = Join-Path $BuildDir 'before'
New-Item -ItemType Directory -Force -Path $beforeRoot | Out-Null
& git -C $repairRoot archive --format=tar -o (Join-Path $BuildDir 'before.tar') $Before src/games/twromeremastered src/games/twattila src/shaders
if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
# Windows' own tar: Git's, first on a bash caller's path, takes C: for a host.
& "$env:SystemRoot\System32\tar.exe" -xf (Join-Path $BuildDir 'before.tar') -C $beforeRoot
if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
$game = 'src\games\twromeremastered'
$sources = @(Get-ChildItem -LiteralPath (Join-Path $repairRoot "$game\shaders") -Filter '*.hlsl' | Where-Object { $_.Name -match '^(t\d\d|cutscene00)_' } |
             ForEach-Object { "shaders\$($_.Name)" }) + 'swap_chain_proxy_pixel_shader.ps_5_x.hlsl'
# t00 first: part 3's.
$sources = @($sources | Sort-Object { $_ -notmatch 't00_' })
$names = foreach ($source in $sources) {
  $name = [IO.Path]::GetFileName($source).Split('.')[0]
  foreach ($side in @(@{ Root = $beforeRoot; Out = "${name}_before.cso" }, @{ Root = $repairRoot; Out = "${name}_after.cso" })) {
    # Its warnings go to stderr: not errors here (the exit code is).
    $ErrorActionPreference = 'Continue'
    & "$repairRoot\bin\fxc.exe" /nologo /T ps_5_0 /O3 /Qstrip_reflect /Fo (Join-Path $BuildDir $side.Out) (Join-Path $side.Root "$game\$source") 2>$null | Out-Null
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($side.Out)" }
  }
  $name
}
[IO.File]::WriteAllLines((Join-Path $BuildDir 'names.txt'), [string[]]$names)
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_romer_gamma (GPU)' -Kind shared -NeedVramGb 3 -NeedRamGb 3 -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $BuildDir 'romer_gamma.exe') $BuildDir | Tee-Object -FilePath (Join-Path $BuildDir 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Rome Remastered gamma test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
