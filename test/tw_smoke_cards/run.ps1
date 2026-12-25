# The smoke map's particles as the game's own cards (tests.cpp, its head says what it checks) on the graphics card.
# Needs a twattila build's include folder (the embedded shaders): -Include, by default build\twattila.include.
# -Dumps: the game's shader files (0x<hash>.<target>.cso). -OutDir: where the programs are built and run.
# -Step build / run: one half (the build queue's part, the card's). -NoLock: the caller holds the ticket.
# The second program is built with a changed copy of rt_core.hpp (clang's file overlay; no file of this tree is written) whose
# places play a fault while tests.cpp asks for it.
param([string]$Include = '', [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [string]$OutDir = '',
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$twattila = Join-Path $repairRoot 'src\games\twattila'
$external = Join-Path $repairRoot 'external'
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_smoke_cards' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

if ($Step -ne 'run') {
  $module = Join-Path $twattila 'rt_core.hpp'
  $changed = Join-Path $OutDir 'rt_core_planted.hpp'
  $text = [IO.File]::ReadAllText($module) -replace "`r`n", "`n"
  # Fault, its place (once in the file), what stands there in the copy.
  $places = @(
    @(1, 'offsets = {offset, offset};', 'offsets = {offset, (Planted(1) ? 0u : offset)};'),
    @(2, 'native->PSGetShaderResources(lit_shader->diffuse, 1,', 'native->PSGetShaderResources((Planted(2) && lit_shader->hash == 0xF9D9D3FB ? 4 : lit_shader->diffuse), 1,'),
    @(3, 'if (!buffers || output_code.empty()', 'if (!buffers || output_code.empty() || (Planted(3) && with_cards && index == 1)'),
    @(4, "round puffs.`");`n      make_outputs();", "round puffs.`");`n      if (!Planted(4)) make_outputs();"),
    @(5, 'if (first_draw && pictures && behaviours_copied) {', 'if (first_draw && pictures && (behaviours_copied || Planted(5))) {'),
    @(6, '        // Round puffs for all of this frame:', "        if (Planted(6)) return;`n        // Round puffs for all of this frame:"))
  foreach ($place in $places) {
    if (($text.Length - $text.Replace($place[1], '').Length) -ne $place[1].Length) { throw "fault $($place[0]): its place in rt_core.hpp changed" }
    $text = $text.Replace($place[1], $place[2])
  }
  [IO.File]::WriteAllText($changed, $text)
  $map = Join-Path $OutDir 'planted.yaml'
  [IO.File]::WriteAllText($map, (ConvertTo-Json -Depth 5 @{ version = 0; 'case-sensitive' = 'false'; 'use-external-names' = $false
                                                            roots = @(@{ name = $module; type = 'file'; 'external-contents' = $changed }) }))
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  foreach ($program in 'bars', 'faults') {
    $extra = @(if ($program -eq 'faults') { '/DPLANTED'; '-Xclang'; '-ivfsoverlay'; '-Xclang'; $map })
    $log = Join-Path $OutDir "compile_$program.log"
    $ErrorActionPreference = 'Continue'
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++latest /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @extra "/I$repairRoot" "/I$Include" "/I$external\reshade" "/I$external\frozen\include" "/I$external\Detours\include" "/I$external\gtl\include" "/I$external\json\include" "$PSScriptRoot\tests.cpp" "/Fo$program.obj" "/Fe:smoke_cards_$program.exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 |
      ForEach-Object { "$_" } | Out-File $log -Encoding utf8
    $compiled = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($compiled -ne 0) {
      Select-String -LiteralPath $log -Pattern 'error' | Select-Object -First 20 | ForEach-Object { $_.Line }
      throw "$program`: compile failed ($log)"
    }
    "$program built"
  }
  if ($Step -eq 'build') { exit 0 }
}

. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$failed = 0
foreach ($run in @('bars', @('stream', 'inputs', 'geometry')), @('faults', @('faults'))) {
  Invoke-Fault "the $($run[0])" { Invoke-OnCard -Exe (Join-Path $OutDir "smoke_cards_$($run[0]).exe") -Arguments (@($Dumps, $twattila) + $run[1]) -Minutes 2 -VramGb 1 -RamGb 2 -NoLock:$NoLock } -IsFault ($run[0] -eq 'faults')
  $failed += [Math]::Abs($LASTEXITCODE)
}
if ($failed -ne 0) { throw "tw_smoke_cards failed ($OutDir)" }
