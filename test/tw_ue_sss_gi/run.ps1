# Bend's screen-space shadows and GT-VBGI on the Unreal games (tests.cpp) on the graphics card, a shared ticket of
# tools/tw's GPU lock a run (-NoLock: the caller holds it).
# Once with Expeditions: Rome's embedded shaders (build\expeditionsrome.include)
# and once with Tales of Arise's (build\talesofarise.include, with Bandai's dumped contact shadows: the main checkout's
# bin\cmd_Decompiler-1.3.16\dump_shaders_tales_of_arise\0x95802ADA.ps_5_0.cso), each at 384 x 216 and at 3840 x 2160
# (UE_SSS_4K, Bend's case). Build both addons (amd64) first. The test programs go to -Out (the agents' excluded test folder).
param([string]$Out = (Join-Path 'C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ue_sss_gi' (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))), [switch]$NoLock)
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
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $repairRoot "$repairRoot\build\$($game.Name).include"
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 $game.Define `
    -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\build\$($game.Name).include" /I "$repairRoot\external\reshade" `
    /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" `
    "$testRoot\tests.cpp" "/Fe:ue_sss_gi_$($game.Name).exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw "compile failed: $($game.Name)" }
}
$failed = $false
. (Join-Path $repairRoot 'test\tw_run_on_card.ps1')
try {
  foreach ($game in $games) {
    foreach ($size in '384 x 216', '3840 x 2160') {
      if ($size -eq '3840 x 2160') { $env:UE_SSS_4K = '1' } else { Remove-Item Env:\UE_SSS_4K -ErrorAction SilentlyContinue }
      Write-Host "== $($game.Name) $size"
      Invoke-OnCard (Join-Path $Out "ue_sss_gi_$($game.Name).exe") $game.Arguments -Minutes 2 -VramGb 2 -RamGb 3 -NoLock:$NoLock
      if ($LASTEXITCODE -ne 0) { $failed = $true }
    }
  }
} finally {
  Remove-Item Env:\UE_SSS_4K -ErrorAction SilentlyContinue
}
if ($failed) { throw 'UE screen-space shadows / GT-VBGI tests failed' }
