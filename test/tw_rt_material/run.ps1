# The material at a ray hit (dlaa_helper\rt_material.hlsli, R-2386): its decode against the game's own G-buffer pixel shaders
# (decode_tests.cpp, D3D11) and its NVIDIA forms against RTXPT's and Donut's own functions (nvidia_tests.cpp, D3D12). amd64,
# always on the card, never on WARP, under a shared ticket of tools/tw's GPU lock (1 GB each, the least it takes; measured 0.3 GB).
# -OutDir: where the test exes are built and run (the maintainer's antivirus-excluded test folder, tools\tw\testbin). -Census:
# the shader census (packs\<set>\cso; only read). -GameShaders: the decompiler's dump of the game's shaders (only read; what it
# lacks is in the census's packs). -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxpt, -Donut: the maintainer's local copies
# (never in this repository).
# -Step build: the exes alone (the build queue's part: build_lock.py run -- ... -Step build); -Step run: what -Step build made;
# default both. -Parts: D the decode, N the NVIDIA forms, and L9 again over a copy of the shaders where a tree's leaf is as thick as the
# alpha that cuts it, which must fail. -Only: one writer's hash, with its differences.
# -Old, -New <folders>: two source trees (the parts B1 and B3); -PairFault: a fault planted in the new one's copy (burn, turned), which must fail.
# -LimitS: a part that runs longer on the card is stopped and fails.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Census = '',
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [string]$Bin = '', [string]$Rtxpt = '', [string]$Donut = '',
      [string]$Parts = 'DN', [string]$Only = '', [string]$Old = '', [string]$New = '', [ValidateSet('', 'burn', 'turned')][string]$PairFault = '',
      [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [int]$LimitS = 240)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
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
    # D10's control: the fog of war's factor before the snow.
    $copy = Join-Path $OutDir 'planted_early'
    foreach ($folder in 'src\games\twattila', 'test\tw_rt_material') { New-Item -ItemType Directory -Force -Path (Join-Path $copy $folder) | Out-Null }
    foreach ($file in 'src\games\twattila\rt_material_forms.h', 'test\tw_rt_material\decode.hlsl') { Copy-Item -Force (Join-Path $repoRoot $file) (Join-Path $copy $file) }
    Copy-Item -Recurse -Force (Join-Path $repoRoot 'src\games\twattila\dlaa_helper') (Join-Path $copy 'src\games\twattila')
    Copy-Item -Force (Join-Path $repoRoot 'src\games\twattila\*.hlsli') (Join-Path $copy 'src\games\twattila')
    $path = Join-Path $copy 'src\games\twattila\dlaa_helper\rt_material.hlsli'
    $text = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
    $factor = "  colour = MaterialShroud(inputs, form, frame, hit.place, colour);"
    $snow = "  if ((form & MATERIAL_SNOW) != 0u && hit.instance[1].w > 0.f && frame.snow > 0.f) {`n"
    foreach ($piece in $factor, $snow) { if ($text.Split([string[]]@($piece), 'None').Count -ne 2) { throw "not once in rt_material.hlsli: $piece" } }
    [IO.File]::WriteAllText($path, $text.Replace($factor, '').Replace($snow, "$factor`n$snow"))
    & (Join-Path $Bin 'fxc.exe') /nologo /T cs_5_0 /E main /O3 /Fo 'decode_early.cso' (Join-Path $copy 'test\tw_rt_material\decode.hlsl')
    if ($LASTEXITCODE -ne 0) { throw 'Hit material test shader failed: the factor before the snow' }
  }
  if ($Old) {
    # Without rearranged sums: a test between two equal ones may end them a last bit apart.
    if (-not $New) { $New = $repoRoot }
    foreach ($tree in @(@($Old, 'old'), @($New, 'new'))) {
      $copy = Join-Path $OutDir "pair_$($tree[1])$PairFault"
      foreach ($folder in 'src\games\twattila', 'test\tw_rt_material') { New-Item -ItemType Directory -Force -Path (Join-Path $copy $folder) | Out-Null }
      foreach ($file in 'src\games\twattila\rt_material_forms.h', 'test\tw_rt_material\decode.hlsl') { Copy-Item -Force (Join-Path $tree[0] $file) (Join-Path $copy $file) }
      Copy-Item -Recurse -Force (Join-Path $tree[0] 'src\games\twattila\dlaa_helper') (Join-Path $copy 'src\games\twattila')
      Copy-Item -Force (Join-Path $tree[0] 'src\games\twattila\*.hlsli') (Join-Path $copy 'src\games\twattila')
      # The number of reads, which an older decode.hlsl keeps to itself.
      $kernel = Join-Path $copy 'test\tw_rt_material\decode.hlsl'
      $text = [IO.File]::ReadAllText($kernel).Replace("`r`n", "`n")
      if (-not $text.Contains('float(counts[0]);')) { $text = $text.Replace("  } else if (levels) {`n", "  } else if (levels) {`n    result.normal.x = float(counts[0]);`n") }
      if (-not $text.Contains('float(counts[0]);')) { throw "no levels in $kernel" }
      [IO.File]::WriteAllText($kernel, $text)
      if ($tree[1] -eq 'new' -and $PairFault) {
        $path = Join-Path $copy 'src\games\twattila\dlaa_helper\rt_material.hlsli'
        $text = [IO.File]::ReadAllText($path)
        # Under .02 it counts as not burning; the burnt map is read where nothing burns, and not where it does.
        $changed = $(if ($PairFault -eq 'burn') { $text.Replace('(burn != 0.f)', '(burn >= 0.02f)').Replace('(burn == 0.f) return', '(burn < 0.02f) return') } else { $text.Replace('(burn != 0.f)', '(burn == 0.f)') })
        if ($changed -eq $text) { throw 'no test of the burn in rt_material.hlsli' }
        [IO.File]::WriteAllText($path, $changed)
      }
      & (Join-Path $Bin 'fxc.exe') /nologo /T cs_5_0 /E main /O3 /Gis /Fo "decode_$($tree[1])$PairFault.cso" $kernel
      if ($LASTEXITCODE -ne 0) { throw "Hit material test shader failed: $($tree[1])" }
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
  if (-not $ended) { Stop-CardProgram $process }
  Get-Content -LiteralPath (Join-Path $OutDir $Output) | Out-Host
  if (-not $ended) { "FAIL $Exe`: stopped after $LimitS s" | Out-Host }
  return $ended -and $process.ExitCode -eq 0
}
try {
  $failed = @()
  if ($Parts -match 'D') {
    $arguments = @((Join-Path $Census 'packs'), $GameShaders, (Join-Path $OutDir 'decode.cso'), (Join-Path $OutDir 'address.cso'), (Join-Path $OutDir 'decode_early.cso'))
    if ($Only -ne '' -or $Old) { $arguments += $(if ($Only -ne '') { $Only } else { '0' }) }
    if ($Old) { $arguments += (Join-Path $OutDir "decode_old$PairFault.cso"), (Join-Path $OutDir "decode_new$PairFault.cso") }
    if (-not (Invoke-Part 'rt_material_decode.exe' $arguments 'last_run_decode.txt')) { $failed += 'the decode' }
  }
  if ($Parts -match 'N') {
    if (-not (Invoke-Part 'rt_material_nvidia.exe' @($repoRoot, $Bin, $Rtxpt, "$Donut\include") 'last_run_nvidia.txt')) { $failed += 'the NVIDIA forms' }
  }
  if ($Parts -match 'N') {
    $planted = Join-Path $OutDir 'planted_leaf'
    foreach ($folder in 'src\games\twattila', 'test\tw_rt_material') { New-Item -ItemType Directory -Force -Path (Join-Path $planted $folder) | Out-Null }
    Copy-Item -Force (Join-Path $repoRoot 'src\games\twattila\*.h'), (Join-Path $repoRoot 'src\games\twattila\*.hlsli') (Join-Path $planted 'src\games\twattila')
    Copy-Item -Recurse -Force (Join-Path $repoRoot 'src\games\twattila\dlaa_helper') (Join-Path $planted 'src\games\twattila')
    Copy-Item -Force (Join-Path $testRoot 'nvidia.hlsl') (Join-Path $planted 'test\tw_rt_material')
    $path = Join-Path $planted 'src\games\twattila\dlaa_helper\rt_material.hlsli'
    $text = [IO.File]::ReadAllText($path)
    $changed = $text.Replace('decoded.opacity = leaf ? MaterialLeafAlpha(inputs, hit, uv) : 1.f;', 'decoded.opacity = diffuse.a;')
    if ($changed -eq $text) { throw 'no thickness of a leaf in rt_material.hlsli' }
    [IO.File]::WriteAllText($path, $changed)
    $green = Invoke-Part 'rt_material_nvidia.exe' @($planted, $Bin, $Rtxpt, "$Donut\include", 'leaf') 'last_run_planted.txt'
    if ($green -or -not (Select-String -LiteralPath (Join-Path $OutDir 'last_run_planted.txt') -Pattern '^FAIL L9 a leaf' -Quiet)) { $failed += 'the planted leaf, which L9 must see' }
  }
  if ($failed) { throw "Hit material test failed: $($failed -join ', ')" }
} finally {
  Exit-GpuLock -Record $record
}
