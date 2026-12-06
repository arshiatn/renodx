# Bend's screen-space shadows and GT-VBGI on the Unreal games (tests.cpp), the ONE RULE (ATN 12-04): on WARP, the byte
# gate (R-620's exact 4K counts), then on the hardware GPU under a shared ticket of tools/tw's GPU lock, info + smoke bars
# (-Warp: WARP alone). Once with Expeditions: Rome's embedded shaders (build\expeditionsrome.include)
# and once with Tales of Arise's (build\talesofarise.include, with Bandai's dumped contact shadows: the main checkout's
# bin\cmd_Decompiler-1.3.16\dump_shaders_tales_of_arise\0x95802ADA.ps_5_0.cso), each at 384 x 216 and at 3840 x 2160
# (UE_SSS_4K, Bend's case). Build both addons (amd64) first. The test programs go to -Out (the agents' excluded test folder).
param([string]$Out = 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ue_sss_gi', [switch]$Warp)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ue_sss_gi'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Out
# The dump lives in the main checkout's bin (a worktree has none).
$mainRoot = Split-Path -Parent (& git -C $repairRoot rev-parse --path-format=absolute --git-common-dir)
$games = @(@{ Name = 'expeditionsrome'; Define = '/DUE_GAME_ROME'; Arguments = @() },
           @{ Name = 'talesofarise'; Define = '/DUE_GAME_TALES'; Arguments = @((Join-Path $mainRoot 'bin\cmd_Decompiler-1.3.16\dump_shaders_tales_of_arise\0x95802ADA.ps_5_0.cso')) })
foreach ($game in $games) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 $game.Define `
    -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\build\$($game.Name).include" /I "$repairRoot\external\reshade" `
    /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" `
    "$testRoot\tests.cpp" "/Fe:ue_sss_gi_$($game.Name).exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw "compile failed: $($game.Name)" }
}
$failed = $false
$env:UE_SSS_WARP = '1'
foreach ($game in $games) {
  foreach ($size in '384 x 216', '3840 x 2160') {
    if ($size -eq '3840 x 2160') { $env:UE_SSS_4K = '1' } else { Remove-Item Env:\UE_SSS_4K -ErrorAction SilentlyContinue }
    # WARP's 4K occlusion (33 MB a game) for the GPU run's code-128 bar, deleted at the end.
    $env:UE_SSS_DUMP = if ($size -eq '3840 x 2160') { Join-Path $Out "$($game.Name)_warp_4k.f32" } else { '' }
    Write-Host "== $($game.Name) $size, WARP (gate)"
    & (Join-Path $Out "ue_sss_gi_$($game.Name).exe") @($game.Arguments)
    if ($LASTEXITCODE -ne 0) { $failed = $true }
  }
}
Remove-Item Env:\UE_SSS_4K, Env:\UE_SSS_WARP, Env:\UE_SSS_DUMP -ErrorAction SilentlyContinue
if (-not $Warp) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ue_sss_gi tests' -Kind shared
}
try {
  foreach ($game in $(if ($Warp) { @() } else { $games })) {
    foreach ($size in '384 x 216', '3840 x 2160') {
      if ($size -eq '3840 x 2160') { $env:UE_SSS_4K = '1' } else { Remove-Item Env:\UE_SSS_4K -ErrorAction SilentlyContinue }
      $env:UE_SSS_REFERENCE = if ($size -eq '3840 x 2160') { Join-Path $Out "$($game.Name)_warp_4k.f32" } else { '' }
      Write-Host "== $($game.Name) $size, GPU (info + smoke)"
      & (Join-Path $Out "ue_sss_gi_$($game.Name).exe") @($game.Arguments)
      if ($LASTEXITCODE -ne 0) { $failed = $true }
    }
  }
} finally {
  Remove-Item Env:\UE_SSS_4K, Env:\UE_SSS_WARP, Env:\UE_SSS_REFERENCE -ErrorAction SilentlyContinue
  Remove-Item (Join-Path $Out '*_warp_4k.f32') -ErrorAction SilentlyContinue
  if (-not $Warp) { Exit-GpuLock -Record $record }
}
if ($failed) { throw 'UE screen-space shadows / GT-VBGI tests failed' }
