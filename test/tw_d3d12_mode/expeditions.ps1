# Expeditions: Rome's add-on under ReShade in d3d12_mode.exe (run.ps1 builds it), a player's Engine.ini standing in for the game's
# (LOCALAPPDATA of the program alone). Nothing is sent to the card in the Direct3D 12 arms.
#   ini_dx12, ini_vulkan   that renderer in the ini: the add-on stands off, the swap chain and the root signatures the game's
#   ini_but_dx11           DirectX 12 in the ini and -dx11 on the command line, in Direct3D 11: it attaches
#   ini_dx11               Direct3D 11 in the ini: it attaches
#   net                    a Direct3D 12 device that nothing names: it attaches, and the swap chain and the root signatures stay the game's
# -Planted: an add-on without the ini's lines and without d3d11_alone::Configure: ini_dx12 and net must both fail (exit 0 then).
param([Parameter(Mandatory)][string]$Addon, [Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$OutDir, [switch]$Planted,
      [string]$Shader = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer_pack\cso\0xD275C403.ps_4_0.cso')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$reshade = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\reshade_suites\reshade680_amd64\ReShade64.dll'
$failed = @()
# Its name, the ini's renderer, the device, a folder's name on the command line, whether the add-on stands off.
$arms = @(@('ini_dx12', 'DX12', 'd3d12_start', 'plain', $true), @('ini_vulkan', 'Vulkan', 'd3d12_start', 'plain', $true),
  @('ini_but_dx11', 'DX12', 'd3d11', 'x-dx11', $false), @('ini_dx11', 'DX11', 'd3d11', 'plain', $false), @('net', 'DX11', 'd3d12_start', 'plain', $false))
foreach ($arm in $arms) {
  $name, $renderer, $api, $folder, $off = $arm
  if ($Planted -and $name -notin 'ini_dx12', 'net') { continue }
  $dir = Join-Path $OutDir $name
  if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
  $config = Join-Path $dir 'local\ExpeditionsRome\Saved\Config\WindowsNoEditor'
  New-Item -ItemType Directory -Force -Path (Join-Path $dir $folder), $config | Out-Null
  @('[Core.System]', 'Paths=../../../Engine/Content', '', '[/Script/WindowsTargetPlatform.WindowsTargetSettings]', "DefaultGraphicsRHI=DefaultGraphicsRHI_$renderer") |
    Set-Content -LiteralPath (Join-Path $config 'Engine.ini') -Encoding ascii
  Copy-Item -LiteralPath $Exe -Destination (Join-Path $dir 'd3d12_mode.exe')
  Copy-Item -LiteralPath $reshade -Destination (Join-Path $dir 'dxgi.dll')
  Copy-Item -LiteralPath $Addon -Destination (Join-Path $dir 'renodx-expeditionsrome.addon64')
  $code = Join-Path $dir "$folder\0xD275C403.ps_4_0.cso"
  Copy-Item -LiteralPath $Shader -Destination $code
  @('[ADDON]', 'DisabledAddons=', '[GENERAL]', 'EffectSearchPaths=', 'TextureSearchPaths=', 'PresetPath=.\ReShadePreset.ini', '[OVERLAY]', 'TutorialProgress=4', '[renodx]', 'SwapChainEncoding=0') |
    Set-Content -LiteralPath (Join-Path $dir 'ReShade.ini') -Encoding ascii
  $local = $env:LOCALAPPDATA
  $env:LOCALAPPDATA = Join-Path $dir 'local'
  try { $lines = @(try { Invoke-OnCard (Join-Path $dir 'd3d12_mode.exe') @($api, 'none', $code) -Minutes 2 -VramGb 1 -RamGb 1.5 } catch { "$_" }) } finally { $env:LOCALAPPDATA = $local }
  $exit = $LASTEXITCODE
  $log = [IO.File]::ReadAllText((Join-Path $dir 'ReShade.log'))
  $stands = $log.Contains("[Rome] Off: DirectX 12 or Vulkan is set in the game's Engine.ini")
  $inserts = $log.Contains('mods::shader::OnCreatePipelineLayout(will insert')
  $refuses = $log.Contains('mods::shader::OnInitDevice(Abort from ignored device api')
  $chain = @($lines | Where-Object { $_ -match '^chain' }) -join ''
  $games = $chain -eq 'chain 28' -and -not $inserts
  $good = $exit -eq 0 -and $stands -eq $off -and $(if ($off) { $games } elseif ($api -eq 'd3d11') { $chain -ne 'chain 28' } else { $games -and $refuses })
  if (-not $good) { $failed += $name }
  "$(if ($good) { 'PASS' } else { 'FAIL' }) Expeditions ${name}: exit $exit, stands off $stands, constants put in $inserts, $chain"
}
if ($Planted) { "PLANTED: failed $failed"; exit [int]("$failed" -ne 'ini_dx12 net') }
"EXPEDITIONS: $($failed.Count) FAILED"
exit $failed.Count
