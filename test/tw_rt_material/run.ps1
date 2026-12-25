# The material at a ray hit (dlaa_helper\rt_material.hlsli, R-2386): its decode against the game's own G-buffer pixel shaders
# (decode_tests.cpp, D3D11) and its NVIDIA forms against RTXPT's and Donut's own functions (nvidia_tests.cpp, D3D12). amd64,
# always on the card, never on WARP, under a shared ticket of tools/tw's GPU lock (1 GB each, the least it takes; measured 0.3 GB).
# -OutDir: where the test exes are built and run (the maintainer's antivirus-excluded test folder, tools\tw\testbin). -Census:
# the shader census (packs\<set>\cso; only read). -GameShaders: the decompiler's dump of the game's shaders (only read; what it
# lacks is in the census's packs). -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxpt, -Donut: the maintainer's local copies
# (never in this repository).
# -Step build: the exes alone (the build queue's part: build_lock.py run -- ... -Step build); -Step run: what -Step build made;
# default both. -Parts: D the decode, N the NVIDIA forms. -Only: one writer's hash, with its differences.
# -LimitS: a part that runs longer on the card is stopped and fails.
# -Old: a tree of another commit (its src\games\twattila): the decode of its rt_material.hlsli and this tree's must be the same
# picture (B1), and the reads of both are counted (B3): the reads of layers whose factor is 0 went with one commit.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Census = '',
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [string]$Bin = '', [string]$Rtxpt = '', [string]$Donut = '',
      [string]$Parts = 'DN', [string]$Only = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [int]$LimitS = 240,
      [string]$Old = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repoRoot 'test\tw_rt_material'
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Census -eq '') { $Census = Join-Path $tools 'tw\testbin\scratch\coord_1218\shader_census' }
if ($Bin -eq '') { $Bin = Join-Path $repoRoot 'bin' }
if ($Rtxpt -eq '') { $Rtxpt = Join-Path $tools 'nvsdk\RTXPT' }
if ($Donut -eq '') { $Donut = Join-Path $tools 'nvsdk\newest_1221\Donut_rtxpt_pin' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  $includes = @('/I', $repoRoot, '/I', "$repoRoot\external\reshade", '/I', "$repoRoot\external\frozen\include", '/I', "$repoRoot\external\gtl\include", '/I', "$repoRoot\external\Detours\include")
  $libraries = @("$repoRoot\external\Detours\lib.X64\detours.lib", 'user32.lib', 'advapi32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib', 'dxguid.lib')
  foreach ($source in @(@('D', 'decode_tests.cpp', 'rt_material_decode.exe'), @('N', 'nvidia_tests.cpp', 'rt_material_nvidia.exe'))) {
    if ($Parts -notmatch $source[0]) { continue }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 /D_CRT_SECURE_NO_WARNINGS -Wno-deprecated-declarations @includes "$testRoot\$($source[1])" "/Fe:$($source[2])" /link /OPT:REF /OPT:ICF @libraries
    if ($LASTEXITCODE -ne 0) { throw "Hit material test compile failed: $($source[1])" }
  }
  if ($Parts -match 'D') {
    foreach ($kernel in 'decode', 'address') {
      & (Join-Path $Bin 'fxc.exe') /nologo /T cs_5_0 /E main /O3 /Fo "$kernel.cso" (Join-Path $testRoot "$kernel.hlsl")
      if ($LASTEXITCODE -ne 0) { throw "Hit material test shader failed: $kernel.hlsl" }
    }
    # B1's four builds of this decode.hlsl, each in a tree of its own: the other commit's shaders, this one's, and this one's with a
    # fault. /Gis: with rearranged sums equal ones could end a last bit apart where one of them stands behind a test.
    $faults = @{
      pair_formula = @('if (burn == 0.f) return colour;', 'if (burn < 0.02f) return colour;')
      pair_turned = @("if (burn != 0.f) burnt = MaterialColour(inputs, form, MATERIAL_MAP_BURNT, uv, hit.level);`n  MaterialDecoded decoded = (MaterialDecoded)0;`n  decoded.fade = 1.f;`n  decoded.fire_form",
                      "if (burn == 0.f) burnt = MaterialColour(inputs, form, MATERIAL_MAP_BURNT, uv, hit.level);`n  MaterialDecoded decoded = (MaterialDecoded)0;`n  decoded.fade = 1.f;`n  decoded.fire_form")
    }
    foreach ($tree in $(if ($Old -ne '') { 'pair_old', 'pair_new', 'pair_formula', 'pair_turned' })) {
      $from = Join-Path $(if ($tree -eq 'pair_old') { $Old } else { $repoRoot }) 'src\games\twattila'
      $to = Join-Path $OutDir "$tree\src\games\twattila"
      New-Item -ItemType Directory -Force -Path "$to\dlaa_helper", (Join-Path $OutDir "$tree\test\tw_rt_material") | Out-Null
      foreach ($file in 'material_shine.hlsli', 'rt_material_forms.h', 'dlaa_helper\rt_fire_weight.hlsli') { Copy-Item -LiteralPath "$from\$file" -Destination "$to\$file" }
      $text = [IO.File]::ReadAllText("$from\dlaa_helper\rt_material.hlsli").Replace("`r`n", "`n")
      if ($faults[$tree]) {
        if (($text.Split(@($faults[$tree][0]), [StringSplitOptions]::None)).Count -ne 2) { throw "Planted fault $tree`: its text is not there once" }
        $text = $text.Replace($faults[$tree][0], $faults[$tree][1])
      }
      [IO.File]::WriteAllText("$to\dlaa_helper\rt_material.hlsli", $text)
      Copy-Item -LiteralPath (Join-Path $testRoot 'decode.hlsl') -Destination (Join-Path $OutDir "$tree\test\tw_rt_material\decode.hlsl")
      & (Join-Path $Bin 'fxc.exe') /nologo /T cs_5_0 /E main /O3 /Gis /Fo "$tree.cso" (Join-Path $OutDir "$tree\test\tw_rt_material\decode.hlsl")
      if ($LASTEXITCODE -ne 0) { throw "Hit material test shader failed: $tree" }
    }
  }
  if ($Step -eq 'build') { exit 0 }
}
Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_material (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
function Invoke-Part([string]$Exe, [string[]]$Arguments, [string]$Output) {
  $process = Start-Process -FilePath (Join-Path $OutDir $Exe) -ArgumentList ($Arguments | ForEach-Object { "`"$_`"" }) -NoNewWindow -PassThru `
                           -RedirectStandardOutput (Join-Path $OutDir $Output)
  $null = $process.Handle  # else the exit code is lost
  $ended = $process.WaitForExit($LimitS * 1000)
  if (-not $ended) { $process.Kill() }
  Get-Content -LiteralPath (Join-Path $OutDir $Output) | Out-Host
  if (-not $ended) { "FAIL $Exe`: stopped after $LimitS s" | Out-Host }
  return $ended -and $process.ExitCode -eq 0
}
try {
  $failed = @()
  if ($Parts -match 'D') {
    $arguments = @((Join-Path $Census 'packs'), $GameShaders, (Join-Path $OutDir 'decode.cso'), (Join-Path $OutDir 'address.cso'))
    if ($Only -ne '' -or $Old -ne '') { $arguments += $(if ($Only -ne '') { $Only } else { '0' }) }
    if ($Old -ne '') { $arguments += $OutDir }
    if (-not (Invoke-Part 'rt_material_decode.exe' $arguments 'last_run_decode.txt')) { $failed += 'the decode' }
  }
  if ($Parts -match 'N') {
    if (-not (Invoke-Part 'rt_material_nvidia.exe' @($repoRoot, $Bin, $Rtxpt, "$Donut\include") 'last_run_nvidia.txt')) { $failed += 'the NVIDIA forms' }
  }
  if ($failed) { throw "Hit material test failed: $($failed -join ', ')" }
} finally {
  Exit-GpuLock -Record $record
}
