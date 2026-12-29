# torch_room.exe (tests.cpp): the room that the sun asks for in the torches' memory (R-2545), and when their shading shares the matte light with the
# shine (R-2386). CPU only (no GPU, no lock).
# The helper's own lines are cut out of rt_d3d12.hpp (each head found exactly once, to its closing brace), each planted fault's line edited in
# place: as it ships unless tw_room_fault names the fault. -Build: the program's folder.
param([string]$Build = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_torch_room') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))))  # the maintainer's excluded folder
$ErrorActionPreference = 'Stop'
$source = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\..\src\games\twattila\dlaa_helper\rt_d3d12.hpp')).Replace("`r`n", "`n")
function Copy-Body([string]$Head) {
  $count = ([regex]::Matches($source, [regex]::Escape("`n$Head"))).Count
  if ($count -ne 1) { throw "$count times (want 1): $Head" }
  $start = $source.IndexOf("`n$Head") + 1
  $indent = [regex]::Match($Head, '^ *').Value
  $tail = [regex]::new("`n$indent\};?`n").Match($source, $start)
  if (-not $tail.Success) { throw "no end: $Head" }
  $source.Substring($start, $tail.Index + $tail.Length - $start)
}
$members = (@('  struct MemoryRefusal {', '  [[nodiscard]] uint64_t DiMissingBytes(', '  [[nodiscard]] uint64_t TorchCellsBytes() const {', '  [[nodiscard]] uint64_t DiRoomToTake(',
  '  bool EnsureTorchCells(uint32_t frame) {') | ForEach-Object { Copy-Body $_ }) -join ''
$question = Copy-Body '    if (const uint64_t sun_bytes = (sun_asked ? DiMissingBytes('
$faults = @(
  @{ N = 1; Anchor = 'if (di_reservoirs_ && di_pages_.held != pages)'; Edit = 'if (tw_room_fault != 1 && di_reservoirs_ && di_pages_.held != pages)' },
  @{ N = 2; Anchor = 'if (sun) bytes += TorchCellsBytes();'; Edit = 'if (sun && tw_room_fault != 2) bytes += TorchCellsBytes();' },
  @{ N = 3; Anchor = 'if (torch_cells_refusal_.Waits(bytes, frame)) return false;'; Edit = 'if (tw_room_fault != 3 && torch_cells_refusal_.Waits(bytes, frame)) return false;' },
  @{ N = 4; Anchor = "    torch_cells_refusal_ = {};`n    return true;"; Edit = "    if (tw_room_fault != 4) torch_cells_refusal_ = {};`n    return true;" },
  @{ N = 5; Anchor = '* 8)) return refused();'; Edit = '* 8)) return tw_room_fault == 5 ? false : refused();' },
  @{ N = 6; Anchor = 'if (tw_room_fault != 1 && di_reservoirs_ && di_pages_.held != pages)'; Edit = 'if (tw_room_fault != 1 && di_reservoirs_ && (tw_room_fault == 6 || di_pages_.held != pages))' }  # behind fault 1's own edit
)
foreach ($fault in $faults) {
  $count = ([regex]::Matches($members, [regex]::Escape($fault.Anchor))).Count
  if ($count -ne 1) { throw "fault $($fault.N): its line found $count times (want 1): $($fault.Anchor)" }
  $members = $members.Replace($fault.Anchor, $fault.Edit)
}
# The rule for the shares, one fault for each of its terms.
$rule = [regex]::Match($source, '(?s)\n +\.matte_shares = (.+?),\n')
if (-not $rule.Success) { throw 'no rule for matte_shares' }
$shares = $rule.Groups[1].Value
$terms = @('di_shade_shares_pipeline_', '!neeat', '!di_nrd_asked', '(shared.rt_di_flags & dlaa_bridge::RT_DI_UNIFIED) != 0', 'pt_frame_ != UINT32_MAX', 'pt_frame_ + 1 == frame', 'pt_lobes_',
  'lobe_weight_', '(lights_all || di_sun)')
for ($term = 0; $term -lt $terms.Count; $term++) {
  $count = ([regex]::Matches($shares, [regex]::Escape($terms[$term]))).Count
  if ($count -ne 1) { throw "a term of matte_shares found $count times (want 1): $($terms[$term])" }
  $shares = $shares.Replace($terms[$term], "(tw_room_fault == $($term + 7) || ($($terms[$term])))")
}
if ($shares.Split('&').Count -ne 2 * $terms.Count) { throw "matte_shares has another count of terms than $($terms.Count)" }
$choice = [regex]::Match($source, '(?s)\n        ID3D12PipelineState\* shade = di_shade_pipeline_\.Get\(\);\n(.+?)#endif\n')
if (-not $choice.Success) { throw 'no choice of the shading' }
New-Item -ItemType Directory -Force -Path $Build | Out-Null
$utf8 = New-Object System.Text.UTF8Encoding $false
[IO.File]::WriteAllText((Join-Path $Build 'torch_room_members.inc'), $members, $utf8)
[IO.File]::WriteAllText((Join-Path $Build 'torch_room_question.inc'), $question, $utf8)
[IO.File]::WriteAllText((Join-Path $Build 'torch_room_shares.inc'), $shares, $utf8)
[IO.File]::WriteAllText((Join-Path $Build 'torch_room_choice.inc'), "$($choice.Value)", $utf8)
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Build
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W4 /I $Build "$PSScriptRoot\tests.cpp" /Fe:torch_room.exe
if ($LASTEXITCODE -ne 0) { throw 'torch_room compile failed' }
& (Join-Path $Build 'torch_room.exe')
if ($LASTEXITCODE -ne 0) { throw 'torch_room failed' }
exit 0
