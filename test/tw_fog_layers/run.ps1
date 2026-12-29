# Fog Strength on rivers, ropes, wakes and dust (twattila/fog_layers.hpp): tests.cpp and hooks.cpp say what each row asks. No game.
# -Step build: the programs, and those with every planted fault behind a switch (the build queue); -Step bytes: the rows without a card, with their faults; -Step run: the drawn rows and
# the hooks on the card (4K, one ticket each), with their faults. -Only: the faults named alone. -OutDir: the programs' folder.
param([ValidateSet('all', 'build', 'bytes', 'run')][string]$Step = 'all', [string[]]$Only = @(),
      [string]$OutDir = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_fog_layers') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))),
      [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16',
      [string]$Packs = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$layers = Join-Path $root 'src\games\twattila\fog_layers.hpp'
$game = "$Dumps\dump_shader_twattila_pack\cso;$Packs\twattila\cso"
$mod = "$Packs\twattila_tdd\cso"
$rope = "$Dumps\dump_shader_twattila_pack\cso\0xDF98CBDF.ps_4_0.cso"
if (-not (Test-Path -LiteralPath $rope)) { $rope = @(Get-ChildItem -LiteralPath "$Dumps\dump_shader_twattila_pack\cso", "$Packs\twattila\cso" -Filter '0xDF98CBDF.ps_*.cso')[0].FullName }
# Two rivers with their fog at b3 and b2, a rope, the wake, the dust, a 3D marker with a lookup behind its fog: what the drawn faults are asked on.
$few = '2E9F5935,52228234,DF98CBDF,0952BCA0,B7F72E2D,0124E91B'

# Each planted fault: its switch in a copy of fog_layers.hpp (tw_fault_switch.hpp), the step and the line that must be red.
$faults = @(
  @{ Name = 'river_left_out'; Drawn = '52228234:.* L2 .* L3 '; From = 'if (!std::ranges::binary_search(LAYERS, hash)) continue;'; To = 'if ((PLANTED(river_left_out) && hash == 0x52228234) || !std::ranges::binary_search(LAYERS, hash)) continue;' }
  @{ Name = 'height_fog'; Bytes = 'B2 .* stands behind|B1 .* is refused'; From = 'clear_distance_reads != 0 && behind == 0 &&'; To = '(clear_distance_reads == 0) == PLANTED(height_fog) && behind == 0 &&' }
  @{ Name = 'slot_3'; Bytes = 'B1 [0-9A-F]{8} is refused'; From = 'std::array<uint32_t, 2>{fog->slot, 2}'; To = 'std::array<uint32_t, 2>{PLANTED(slot_3) ? 3u : fog->slot, 2}' }
  # The share itself times the strength: the first and the last sum do nothing, the logarithm and the power are moves.
  @{ Name = 'share_times_strength'; Drawn = '2E9F5935:.* L3 .* L3b '; From = 'constexpr uint32_t ONE = 0x3F800000;'; To = 'const uint32_t ONE = (PLANTED(share_times_strength) ? 0u : 0x3F800000u);' }
  @{ With = 'share_times_strength'; From = 'constexpr uint32_t NEGATED = 0x41;'; To = 'const uint32_t NEGATED = (PLANTED(share_times_strength) ? 0x01u : 0x41u);' }
  @{ With = 'share_times_strength'; From = 'dxbc::OP_LOG | (5u << 24)'; To = '(PLANTED(share_times_strength) ? dxbc::OP_MOV : dxbc::OP_LOG) | (5u << 24)' }
  @{ With = 'share_times_strength'; From = 'dxbc::OP_EXP | (5u << 24)'; To = '(PLANTED(share_times_strength) ? dxbc::OP_MOV : dxbc::OP_EXP) | (5u << 24)' }
  @{ Name = 'no_choice'; Drawn = '2E9F5935:.* L1 '; From = '{from, own, dxbc::internal::ComponentOperand(TEMP, share_component), share_register}'
     To = '{from, own, PLANTED(no_choice) ? from : dxbc::internal::ComponentOperand(TEMP, share_component), PLANTED(no_choice) ? own : share_register}' }
  @{ Name = 'off_in_post'; Hooks = 'H2 left out'; From = 'return {.finalize_callback = [](Context& drawn, const void*) {'
     To = "renodx::utils::command_action::CallbackResult<Context> kept;`n  (PLANTED(off_in_post) ? kept.post_callback : kept.finalize_callback) = [](Context& drawn, const void*) {" }
  @{ With = 'off_in_post'; From = "SLOT, 1, &none);`n  }};"; To = "SLOT, 1, &none);`n  };`n  return kept;" }
  @{ Name = 'left_on'; Hooks = 'H1 strength 2'; From = 'if (drawn_native == nullptr) return;'; To = 'if (drawn_native == nullptr || PLANTED(left_on)) return;' }
  @{ Name = 'foreign_unseen'; Hooks = 'H4 a foreign buffer'; From = 'slot_free.store(!found &&'; To = 'slot_free.store(PLANTED(foreign_unseen) || !found &&' }
  @{ Name = 'deferred_says_free'; Hooks = 'H4b '; From = 'native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE'; To = '(PLANTED(deferred_says_free) || native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE)' }
  @{ Name = 'lock_at_draw'; Hooks = 'H8 .*: the lock is free'; From = '  native->PSSetConstantBuffers(SLOT, 1, buffer.GetAddressOf());'
     To = "  std::unique_lock held(runtime.mutex, std::defer_lock);`n  if (PLANTED(lock_at_draw)) held.lock();`n  native->PSSetConstantBuffers(SLOT, 1, buffer.GetAddressOf());" }
  @{ Name = 'lock_at_device_end'; Hooks = 'H8 the device goes: the lock is free'; From = '  internal::runtime.buffer.Swap(buffer);'; To = "  if (PLANTED(lock_at_device_end)) internal::runtime.buffer.Reset();`n  internal::runtime.buffer.Swap(buffer);" }
  @{ Name = 'no_indirect'; Hooks = 'H9 '; From = '| renodx::utils::command_action::COMMAND_TYPE_INDIRECT'; To = '| (PLANTED(no_indirect) ? 0u : renodx::utils::command_action::COMMAND_TYPE_INDIRECT)' }
)
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$bad = @()

if ($Step -in 'all', 'build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  $external = "$root\external"
  $text = [IO.File]::ReadAllText($layers).Replace("`r`n", "`n")
  foreach ($fault in $faults) {
    if ([regex]::Matches($text, [regex]::Escape($fault.From)).Count -ne 1) { throw "fog_layers.hpp has no single '$($fault.From)'" }
    $text = $text.Replace($fault.From, $fault.To)
  }
  [IO.File]::WriteAllText("$OutDir\fog_layers_planted.hpp", $text)
  $planted = @("/FI$PSScriptRoot\..\tw_fault_switch.hpp") + @(Get-OverlayWords $layers "$OutDir\fog_layers_planted.hpp")
  foreach ($program in @{ Source = 'tests.cpp'; Name = 'fog_layers'; More = @() }, @{ Source = 'tests.cpp'; Name = 'fog_layers_faults'; More = $planted },
                       @{ Source = 'hooks.cpp'; Name = 'fog_hooks'; More = @() }, @{ Source = 'hooks.cpp'; Name = 'fog_hooks_faults'; More = $planted }) {
    $more = $program.More
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @more /I $root /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\$($program.Source)" "/Fe:$($program.Name).exe" "/Fo:$($program.Name).obj" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { $bad += "$($program.Name) compile failed" }
  }
  if ($bad.Count -ne 0) { throw ($bad -join '; ') }
}
$faults = @($faults | Where-Object { $_.Name -and ($Only.Count -eq 0 -or $_.Name -in $Only) })

# One planted fault's run: red, at its own line.
function Test-Caught([string]$Name, [string[]]$Said, [int]$Code, [string]$Line) {
  if ($Code -eq 1 -and ($Said -match "^FAIL .*(?:$Line)")) { "caught: $Name`: $(@($Said -match "^FAIL .*(?:$Line)")[0])" } else { "NOT CAUGHT: $Name (exit $Code)"; $script:bad += $Name }
}
if ($Step -in 'all', 'bytes') {
  if ($Only.Count -eq 0) { & "$OutDir\fog_layers.exe" bytes $game $mod; if ($LASTEXITCODE -ne 0) { $bad += 'bytes' } }
  foreach ($fault in @($faults | Where-Object { $_.Bytes })) { $said = @(& "$OutDir\fog_layers_faults.exe" bytes $game $mod --planted $fault.Name); Test-Caught "$($fault.Name), bytes" $said $LASTEXITCODE $fault.Bytes }
}
if ($Step -in 'all', 'run') {
  if ($Only.Count -eq 0) {
    Invoke-OnCard "$OutDir\fog_hooks.exe" @($rope) -Minutes 2; if ($LASTEXITCODE -ne 0) { $bad += 'hooks' }
    Invoke-OnCard "$OutDir\fog_layers.exe" @('drawn', $game, $mod) -Minutes 15 -VramGb 10 -RamGb 4; if ($LASTEXITCODE -ne 0) { $bad += 'drawn' }
  }
  foreach ($fault in @($faults | Where-Object { $_.Hooks -or $_.Drawn })) {
    $words = @(if ($fault.Hooks) { $rope } else { 'drawn', $game, $mod, $few }) + '--planted', $fault.Name
    $said = @(Invoke-OnCard "$OutDir\$(if ($fault.Hooks) { 'fog_hooks_faults' } else { 'fog_layers_faults' }).exe" $words -Minutes 4 -VramGb 10 -RamGb 4)
    Test-Caught "$($fault.Name), card" $said $LASTEXITCODE "$($fault.Hooks)$($fault.Drawn)"
  }
}
if ($bad.Count -ne 0) { throw "fog layers: $($bad -join '; ')" }
"FOG LAYERS, $Step`: passed"
exit 0
